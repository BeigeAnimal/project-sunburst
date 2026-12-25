#include "renderer/d3d12_immediate_drawer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "cd2_log.h"
#include "mouse_menu.h"
#include "prompt_glyphs.h"
#include "renderer/shader_cache.h"

namespace crackdown2::renderer {

namespace {

const char* kUiVertexShaderHlsl = R"HLSL(
cbuffer UiConstants : register(b0) {
    float2 g_Scale;
    float2 g_Offset;
};
struct VSIn {
    float2 pos : POSITION;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};
VSOut main(VSIn v) {
    VSOut o;
    float2 p = v.pos - g_Offset;
    o.pos = float4(p.x * g_Scale.x - 1.0, 1.0 - p.y * g_Scale.y, 0.0, 1.0);
    o.uv = v.uv;
    o.col = v.col;
    return o;
}
)HLSL";

const char* kUiPixelShaderHlsl = R"HLSL(
Texture2D<float4> g_Tex : register(t0);
SamplerState g_Samp : register(s0);
struct PSIn {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
    float4 col : COLOR0;
};
float4 main(PSIn p) : SV_Target {
    return p.col * g_Tex.Sample(g_Samp, p.uv);
}
)HLSL";

}  // namespace

D3D12ImmediateDrawer::~D3D12ImmediateDrawer() {
  StopGlyphWorker();
  auto& backend = D3D12Backend::Instance();
  std::lock_guard<std::mutex> lock(tex_mutex_);
  for (auto& [id, tex] : textures_) {
    if (tex && tex->srv.valid()) {
      backend.FreeSrv(tex->srv.index);
    }
  }
  textures_.clear();
  for (auto& r : retired_textures_) {
    if (r.tex && r.tex->srv.valid()) {
      backend.FreeSrv(r.tex->srv.index);
    }
  }
  retired_textures_.clear();
  if (default_white_srv_.valid()) {
    backend.FreeSrv(default_white_srv_.index);
  }
}

bool D3D12ImmediateDrawer::EnsurePipeline() {
  if (pipeline_ready_) return true;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized()) return false;
  ID3D12Device* dev = backend.device();

  D3D12_DESCRIPTOR_RANGE1 srv_range{};
  srv_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  srv_range.NumDescriptors = 1;
  srv_range.BaseShaderRegister = 0;

  D3D12_DESCRIPTOR_RANGE1 samp_range{};
  samp_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  samp_range.NumDescriptors = 1;
  samp_range.BaseShaderRegister = 0;

  D3D12_ROOT_PARAMETER1 params[3]{};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  params[0].Constants.ShaderRegister = 0;
  params[0].Constants.Num32BitValues = 4;
  params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

  params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[1].DescriptorTable.NumDescriptorRanges = 1;
  params[1].DescriptorTable.pDescriptorRanges = &srv_range;
  params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[2].DescriptorTable.NumDescriptorRanges = 1;
  params[2].DescriptorTable.pDescriptorRanges = &samp_range;
  params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  D3D12_VERSIONED_ROOT_SIGNATURE_DESC rsd{};
  rsd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
  rsd.Desc_1_1.NumParameters = 3;
  rsd.Desc_1_1.pParameters = params;
  rsd.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

  ComPtr<ID3DBlob> sig, err;
  if (FAILED(D3D12SerializeVersionedRootSignature(&rsd, &sig, &err))) return false;
  if (FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                                      IID_PPV_ARGS(&root_sig_)))) {
    return false;
  }

  auto vs_dxil = ShaderCache::Instance().CompileHlsl(kUiVertexShaderHlsl, false);
  auto ps_dxil = ShaderCache::Instance().CompileHlsl(kUiPixelShaderHlsl, true);
  if (vs_dxil.empty() || ps_dxil.empty()) {
    REXLOG_ERROR("D3D12ImmediateDrawer: failed to compile UI shaders");
    return false;
  }

  D3D12_INPUT_ELEMENT_DESC layout[3]{
      {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ImDrawVert, pos),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ImDrawVert, uv),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(ImDrawVert, col),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
  };

  D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
  pso.pRootSignature = root_sig_.Get();
  pso.VS = {vs_dxil.data(), vs_dxil.size()};
  pso.PS = {ps_dxil.data(), ps_dxil.size()};
  pso.InputLayout = {layout, 3};
  pso.SampleMask = UINT_MAX;
  pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  pso.RasterizerState.DepthClipEnable = TRUE;
  pso.BlendState.RenderTarget[0].BlendEnable = TRUE;
  pso.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
  pso.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
  pso.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
  pso.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
  pso.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
  pso.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
  pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  pso.NumRenderTargets = 1;
  pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
  pso.SampleDesc.Count = 1;
  pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  if (FAILED(dev->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pso_triangles_)))) return false;

  sampler_linear_clamp_ = backend.AllocateSampler();
  D3D12_SAMPLER_DESC sd{};
  sd.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
  sd.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sd.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  sd.MaxLOD = D3D12_FLOAT32_MAX;
  dev->CreateSampler(&sd, sampler_linear_clamp_.cpu);

  const uint8_t white[4] = {255, 255, 255, 255};
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rd.Width = 1;
  rd.Height = 1;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  rd.SampleDesc.Count = 1;
  if (SUCCEEDED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                             D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                             IID_PPV_ARGS(&default_white_tex_)))) {
    auto up = backend.AllocateUpload(256, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    if (up.cpu_ptr && backend.frame_open()) {
      std::memcpy(up.cpu_ptr, white, 4);
      D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
      dst.pResource = default_white_tex_.Get();
      dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      src.pResource = up.buffer;
      src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      src.PlacedFootprint.Offset = up.offset;
      src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
      src.PlacedFootprint.Footprint.Width = 1;
      src.PlacedFootprint.Footprint.Height = 1;
      src.PlacedFootprint.Footprint.Depth = 1;
      src.PlacedFootprint.Footprint.RowPitch = 256;
      backend.cmd()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
      backend.TransitionResource(default_white_tex_.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                 D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    default_white_srv_ = backend.AllocateSrv();
    D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvd.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(default_white_tex_.Get(), &srvd, default_white_srv_.cpu);
  }

  pipeline_ready_ = true;
  return true;
}

ImTextureID D3D12ImmediateDrawer::CreateTexture(uint32_t width, uint32_t height,
                                                const uint8_t* rgba) {
  if (width == 0 || height == 0 || !rgba) return ImTextureID_Invalid;
  auto tex = std::make_unique<OverlayTexture>();
  tex->width = width;
  tex->height = height;
  const size_t bytes = static_cast<size_t>(width) * height * 4u;
  tex->pending_rgba.assign(rgba, rgba + bytes);

  std::lock_guard<std::mutex> lock(tex_mutex_);
  const ImTextureID id = static_cast<ImTextureID>(next_tex_id_++);
  textures_.emplace(id, std::move(tex));
  pending_upload_ids_.push_back(id);
  return id;
}

void D3D12ImmediateDrawer::DestroyTexture(ImTextureID texture) {
  if (texture == ImTextureID_Invalid) return;
  std::lock_guard<std::mutex> lock(tex_mutex_);
  pending_destroy_ids_.push_back(texture);
}

void D3D12ImmediateDrawer::UploadTextureOnRenderThread(OverlayTexture& tex) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open() || tex.pending_rgba.empty()) return;

  ID3D12Device* dev = backend.device();
  const uint32_t w = tex.width;
  const uint32_t h = tex.height;
  const uint32_t row_pitch = (w * 4u + 255u) & ~255u;
  const uint32_t upload_bytes = row_pitch * h;
  auto up = backend.AllocateUpload(upload_bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
  if (!up.cpu_ptr) return;

  if (!tex.resource) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = w;
    rd.Height = h;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    rd.SampleDesc.Count = 1;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                            IID_PPV_ARGS(&tex.resource)))) {
      return;
    }
    tex.srv = backend.AllocateSrv();
    D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvd.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(tex.resource.Get(), &srvd, tex.srv.cpu);
  } else {
    backend.TransitionResource(tex.resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                               D3D12_RESOURCE_STATE_COPY_DEST);
  }

  auto* dst_bytes = static_cast<uint8_t*>(up.cpu_ptr);
  const uint8_t* src_bytes = tex.pending_rgba.data();
  const uint32_t src_row_bytes = w * 4u;
  if (src_row_bytes == row_pitch) {
    std::memcpy(dst_bytes, src_bytes, static_cast<size_t>(src_row_bytes) * h);
  } else {
    for (uint32_t y = 0; y < h; ++y) {
      std::memcpy(dst_bytes + static_cast<size_t>(y) * row_pitch,
                  src_bytes + static_cast<size_t>(y) * src_row_bytes, src_row_bytes);
    }
  }

  D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
  dst.pResource = tex.resource.Get();
  dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  src.pResource = up.buffer;
  src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  src.PlacedFootprint.Offset = up.offset;
  src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  src.PlacedFootprint.Footprint.Width = w;
  src.PlacedFootprint.Footprint.Height = h;
  src.PlacedFootprint.Footprint.Depth = 1;
  src.PlacedFootprint.Footprint.RowPitch = row_pitch;

  backend.cmd()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  backend.TransitionResource(tex.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

  tex.pending_rgba.clear();
  tex.pending_rgba.shrink_to_fit();
  tex.uploaded = true;
}

void D3D12ImmediateDrawer::ProcessPendingTextureOps() {
  auto& backend = D3D12Backend::Instance();
  std::lock_guard<std::mutex> lock(tex_mutex_);

  for (ImTextureID id : pending_destroy_ids_) {
    auto it = textures_.find(id);
    if (it != textures_.end()) {
      retired_textures_.push_back({overlay_frame_, std::move(it->second)});
      textures_.erase(it);
    }
  }
  pending_destroy_ids_.clear();

  while (!retired_textures_.empty() &&
         overlay_frame_ >= retired_textures_.front().retire_frame + 4) {
    auto& r = retired_textures_.front();
    if (r.tex && r.tex->srv.valid()) {
      backend.FreeSrv(r.tex->srv.index);
    }
    retired_textures_.pop_front();
  }

  if (!pending_upload_ids_.empty()) {
    size_t write_idx = 0;
    for (size_t i = 0; i < pending_upload_ids_.size(); ++i) {
      const ImTextureID id = pending_upload_ids_[i];
      auto it = textures_.find(id);
      if (it == textures_.end() || !it->second || it->second->pending_rgba.empty()) continue;
      UploadTextureOnRenderThread(*it->second);
      if (!it->second->pending_rgba.empty()) {
        pending_upload_ids_[write_idx++] = id;
      }
    }
    pending_upload_ids_.resize(write_idx);
  }
}

void D3D12ImmediateDrawer::ProcessImGuiTextureUpdates(ImDrawData& draw_data) {
  if (!draw_data.Textures) return;
  for (ImTextureData* tex_data : *draw_data.Textures) {
    if (!tex_data) continue;
    if (tex_data->Status == ImTextureStatus_WantCreate) {
      const uint32_t w = static_cast<uint32_t>(tex_data->Width);
      const uint32_t h = static_cast<uint32_t>(tex_data->Height);
      const uint8_t* pixels = static_cast<const uint8_t*>(tex_data->GetPixels());
      if (w > 0 && h > 0 && pixels) {
        ImTextureID id = ImTextureID_Invalid;
        if (tex_data->Format == ImTextureFormat_Alpha8) {
          auto tex = std::make_unique<OverlayTexture>();
          tex->width = w;
          tex->height = h;
          const size_t px_count = static_cast<size_t>(w) * h;
          tex->pending_rgba.resize(px_count * 4u);
          uint8_t* out = tex->pending_rgba.data();
          for (size_t i = 0; i < px_count; ++i) {
            out[i * 4 + 0] = 255;
            out[i * 4 + 1] = 255;
            out[i * 4 + 2] = 255;
            out[i * 4 + 3] = pixels[i];
          }
          std::lock_guard<std::mutex> lock(tex_mutex_);
          id = static_cast<ImTextureID>(next_tex_id_++);
          textures_.emplace(id, std::move(tex));
          pending_upload_ids_.push_back(id);
        } else {
          id = CreateTexture(w, h, pixels);
        }
        tex_data->SetTexID(id);
        tex_data->SetStatus(ImTextureStatus_OK);
      }
    } else if (tex_data->Status == ImTextureStatus_WantUpdates) {
      const ImTextureID id = tex_data->GetTexID();
      const uint32_t w = static_cast<uint32_t>(tex_data->Width);
      const uint32_t h = static_cast<uint32_t>(tex_data->Height);
      const uint8_t* pixels = static_cast<const uint8_t*>(tex_data->GetPixels());
      if (id != ImTextureID_Invalid && w > 0 && h > 0 && pixels) {
        std::lock_guard<std::mutex> lock(tex_mutex_);
        auto it = textures_.find(id);
        if (it != textures_.end() && it->second) {
          if (it->second->width != w || it->second->height != h) {
            // Dimension changed: retire old resource and recreate.
            auto old = std::move(it->second);
            retired_textures_.push_back({overlay_frame_, std::move(old)});
            it->second = std::make_unique<OverlayTexture>();
            it->second->width = w;
            it->second->height = h;
          }
          if (tex_data->Format == ImTextureFormat_Alpha8) {
            it->second->pending_rgba.resize(static_cast<size_t>(w) * h * 4u);
            for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
              it->second->pending_rgba[i * 4 + 0] = 255;
              it->second->pending_rgba[i * 4 + 1] = 255;
              it->second->pending_rgba[i * 4 + 2] = 255;
              it->second->pending_rgba[i * 4 + 3] = pixels[i];
            }
          } else {
            const size_t bytes = static_cast<size_t>(w) * h * 4u;
            it->second->pending_rgba.assign(pixels, pixels + bytes);
          }
          pending_upload_ids_.push_back(id);
        }
        tex_data->SetStatus(ImTextureStatus_OK);
      }
    } else if (tex_data->Status == ImTextureStatus_WantDestroy && tex_data->UnusedFrames > 0) {
      DestroyTexture(tex_data->GetTexID());
      tex_data->SetTexID(ImTextureID_Invalid);
      tex_data->SetStatus(ImTextureStatus_Destroyed);
    }
  }
}

void D3D12ImmediateDrawer::RenderOverlays(ImDrawData& draw_data) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open()) return;
  if (!EnsurePipeline()) return;

  ++overlay_frame_;
  ProcessImGuiTextureUpdates(draw_data);
  ProcessPendingTextureOps();

  const float rt_w = static_cast<float>(backend.width());
  const float rt_h = static_cast<float>(backend.height());
  if (draw_data.DisplaySize.x <= 0.0f || draw_data.DisplaySize.y <= 0.0f ||
      rt_w <= 0.0f || rt_h <= 0.0f || draw_data.CmdListsCount <= 0) {
    return;
  }

  ReplayCmdList* cmd = backend.cmd();
  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());
  cmd->SetPipelineState(pso_triangles_.Get());
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  D3D12_VIEWPORT vp{};
  vp.TopLeftX = 0.0f;
  vp.TopLeftY = 0.0f;
  vp.Width = rt_w;
  vp.Height = rt_h;
  vp.MinDepth = 0.0f;
  vp.MaxDepth = 1.0f;
  cmd->RSSetViewports(1, &vp);

  const float scale_x = 2.0f / draw_data.DisplaySize.x;
  const float scale_y = 2.0f / draw_data.DisplaySize.y;
  const float constants[4] = {scale_x, scale_y, draw_data.DisplayPos.x, draw_data.DisplayPos.y};
  cmd->SetGraphicsRoot32BitConstants(0, 4, constants, 0);
  if (sampler_linear_clamp_.valid()) {
    cmd->SetGraphicsRootDescriptorTable(2, sampler_linear_clamp_.gpu);
  }

  // sdk/src/ui/imgui_host.cpp sets io.DisplaySize = physical / content_scale without updating
  // io.DisplayFramebufferScale (left at 1.0). Derive clip scale from the actual viewport-to-
  // DisplaySize ratio so scissor rects match the ortho vertex transform under Windows DPI scaling.
  const ImVec2 clip_off = draw_data.DisplayPos;
  const ImVec2 clip_scale(rt_w / draw_data.DisplaySize.x, rt_h / draw_data.DisplaySize.y);

  std::lock_guard<std::mutex> lock(tex_mutex_);
  for (int n = 0; n < draw_data.CmdListsCount; ++n) {
    const ImDrawList* list = draw_data.CmdLists[n];
    if (!list || list->VtxBuffer.Size <= 0 || list->IdxBuffer.Size <= 0) continue;

    const uint32_t vb_bytes = static_cast<uint32_t>(list->VtxBuffer.Size) * sizeof(ImDrawVert);
    const uint32_t ib_bytes = static_cast<uint32_t>(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
    auto vb = backend.AllocateUpload(vb_bytes, 16);
    auto ib = backend.AllocateUpload(ib_bytes, 16);
    if (!vb.cpu_ptr || !ib.cpu_ptr) continue;

    std::memcpy(vb.cpu_ptr, list->VtxBuffer.Data, vb_bytes);
    std::memcpy(ib.cpu_ptr, list->IdxBuffer.Data, ib_bytes);

    D3D12_VERTEX_BUFFER_VIEW vbv{};
    vbv.BufferLocation = vb.gpu_addr;
    vbv.SizeInBytes = vb_bytes;
    vbv.StrideInBytes = sizeof(ImDrawVert);
    cmd->IASetVertexBuffers(0, 1, &vbv);

    D3D12_INDEX_BUFFER_VIEW ibv{};
    ibv.BufferLocation = ib.gpu_addr;
    ibv.SizeInBytes = ib_bytes;
    ibv.Format = (sizeof(ImDrawIdx) == 2) ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
    cmd->IASetIndexBuffer(&ibv);

    ImTextureID last_tex_id = ImTextureID_Invalid;
    bool has_last_tex = false;
    DescriptorHandle last_srv{};
    uint64_t last_srv_gpu = 0;
    D3D12_RECT last_rect{};
    bool has_last_rect = false;

    for (int i = 0; i < list->CmdBuffer.Size; ++i) {
      const ImDrawCmd& pcmd = list->CmdBuffer[i];
      if (pcmd.UserCallback) {
        if (pcmd.UserCallback != ImDrawCallback_ResetRenderState) {
          pcmd.UserCallback(list, &pcmd);
        }
        has_last_tex = false;
        last_srv_gpu = 0;
        has_last_rect = false;
        continue;
      }

      const float x1 =
          std::clamp(std::floor((pcmd.ClipRect.x - clip_off.x) * clip_scale.x), 0.0f, rt_w);
      const float y1 =
          std::clamp(std::floor((pcmd.ClipRect.y - clip_off.y) * clip_scale.y), 0.0f, rt_h);
      const float x2 =
          std::clamp(std::ceil((pcmd.ClipRect.z - clip_off.x) * clip_scale.x), 0.0f, rt_w);
      const float y2 =
          std::clamp(std::ceil((pcmd.ClipRect.w - clip_off.y) * clip_scale.y), 0.0f, rt_h);
      if (x2 <= x1 || y2 <= y1) continue;

      D3D12_RECT rect{static_cast<LONG>(x1), static_cast<LONG>(y1),
                      static_cast<LONG>(x2), static_cast<LONG>(y2)};
      if (!has_last_rect || rect.left != last_rect.left || rect.top != last_rect.top ||
          rect.right != last_rect.right || rect.bottom != last_rect.bottom) {
        cmd->RSSetScissorRects(1, &rect);
        last_rect = rect;
        has_last_rect = true;
      }

      const ImTextureID tex_id = pcmd.GetTexID();
      DescriptorHandle srv = last_srv;
      if (!has_last_tex || tex_id != last_tex_id) {
        srv = default_white_srv_;
        if (tex_id != ImTextureID_Invalid) {
          auto it = textures_.find(tex_id);
          if (it != textures_.end() && it->second && it->second->srv.valid()) {
            srv = it->second->srv;
          }
        }
        last_tex_id = tex_id;
        last_srv = srv;
        has_last_tex = true;
      }
      if (srv.valid() && srv.gpu.ptr != last_srv_gpu) {
        cmd->SetGraphicsRootDescriptorTable(1, srv.gpu);
        last_srv_gpu = srv.gpu.ptr;
      }

      cmd->DrawIndexedInstanced(pcmd.ElemCount, 1, pcmd.IdxOffset,
                                static_cast<INT>(pcmd.VtxOffset), 0);
    }
  }
}

namespace {

inline ImU32 RgbaU32(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  return static_cast<ImU32>(r) | (static_cast<ImU32>(g) << 8) |
         (static_cast<ImU32>(b) << 16) | (static_cast<ImU32>(a) << 24);
}

inline ImU32 LerpColor(uint8_t r0, uint8_t g0, uint8_t b0, uint8_t a0,
                       uint8_t r1, uint8_t g1, uint8_t b1, uint8_t a1, float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  const auto lerp = [t](uint8_t u, uint8_t v) -> uint8_t {
    return static_cast<uint8_t>(std::lround(static_cast<float>(u) +
                                            (static_cast<float>(v) - static_cast<float>(u)) * t));
  };
  return RgbaU32(lerp(r0, r1), lerp(g0, g1), lerp(b0, b1), lerp(a0, a1));
}

struct CursorMeshBuilder {
  static constexpr size_t kMaxVerts = 64;
  static constexpr size_t kMaxIndices = 96;
  std::array<ImDrawVert, kMaxVerts> verts{};
  std::array<ImDrawIdx, kMaxIndices> indices{};
  size_t vert_count = 0;
  size_t index_count = 0;

  void AddTri(float x0, float y0, float x1, float y1, float x2, float y2, ImU32 col) {
    if (vert_count + 3 > kMaxVerts || index_count + 3 > kMaxIndices) return;
    const ImDrawIdx base = static_cast<ImDrawIdx>(vert_count);
    verts[vert_count++] = {{x0, y0}, {0.5f, 0.5f}, col};
    verts[vert_count++] = {{x1, y1}, {0.5f, 0.5f}, col};
    verts[vert_count++] = {{x2, y2}, {0.5f, 0.5f}, col};
    indices[index_count++] = base + 0;
    indices[index_count++] = base + 1;
    indices[index_count++] = base + 2;
  }

  void AddQuad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
               ImU32 col) {
    if (vert_count + 4 > kMaxVerts || index_count + 6 > kMaxIndices) return;
    const ImDrawIdx base = static_cast<ImDrawIdx>(vert_count);
    verts[vert_count++] = {{x0, y0}, {0.5f, 0.5f}, col};
    verts[vert_count++] = {{x1, y1}, {0.5f, 0.5f}, col};
    verts[vert_count++] = {{x2, y2}, {0.5f, 0.5f}, col};
    verts[vert_count++] = {{x3, y3}, {0.5f, 0.5f}, col};
    indices[index_count++] = base + 0;
    indices[index_count++] = base + 1;
    indices[index_count++] = base + 2;
    indices[index_count++] = base + 0;
    indices[index_count++] = base + 2;
    indices[index_count++] = base + 3;
  }

  void AddRect(float x, float y, float w, float h, ImU32 col) {
    AddQuad(x, y, x + w, y, x + w, y + h, x, y + h, col);
  }

  void AddSegment(float x0, float y0, float x1, float y1, float half_w, ImU32 col) {
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-4f) return;
    const float nx = (-dy / len) * half_w;
    const float ny = (dx / len) * half_w;
    AddQuad(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, col);
  }

  // Draws an Agency-style corner bracket (matches Crackdown 2's tlLock/trLock/blLock/brLock).
  void AddCornerBracket(float cx, float cy, float dx_sign, float dy_sign, float arm, float thick,
                        ImU32 col) {
    // Horizontal arm from corner inward
    const float hx0 = cx;
    const float hx1 = cx - dx_sign * arm;
    const float hy0 = cy;
    const float hy1 = cy - dy_sign * thick;
    AddRect(std::min(hx0, hx1), std::min(hy0, hy1), std::fabs(hx1 - hx0), std::fabs(hy1 - hy0), col);
    // Vertical arm from corner inward
    const float vx0 = cx;
    const float vx1 = cx - dx_sign * thick;
    const float vy0 = cy;
    const float vy1 = cy - dy_sign * arm;
    AddRect(std::min(vx0, vx1), std::min(vy0, vy1), std::fabs(vx1 - vx0), std::fabs(vy1 - vy0), col);
  }
};

}  // namespace

bool D3D12ImmediateDrawer::RenderPromptGroupInScene(uint32_t group_id,
                                                    D3D12_CPU_DESCRIPTOR_HANDLE rtv,
                                                    uint32_t rt_w, uint32_t rt_h) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open() || !pipeline_ready_) return false;
  if (rt_w == 0 || rt_h == 0) return false;

  prompt_quads_.clear();
  crackdown2::PromptGlyphs::Instance().CollectGroupQuads(group_id, rt_w, rt_h, false,
                                                         prompt_quads_);
  if (prompt_quads_.empty()) return false;

  prompt_tex_ids_.resize(prompt_quads_.size());
  bool all_ready = true;
  {
    std::lock_guard<std::mutex> lock(tex_mutex_);
    for (size_t i = 0; i < prompt_quads_.size(); ++i) {
      const auto& q = prompt_quads_[i];
      prompt_tex_ids_[i] = ImTextureID_Invalid;
      if (!q.filename || !q.filename[0]) continue;
      auto cit = glyph_tex_cache_.find(std::string_view(q.filename));
      if (cit == glyph_tex_cache_.end()) {
        all_ready = false;
        break;
      }
      auto tit = textures_.find(cit->second);
      if (tit == textures_.end() || !tit->second || !tit->second->uploaded ||
          !tit->second->srv.valid()) {
        all_ready = false;
        break;
      }
      prompt_tex_ids_[i] = cit->second;
    }
  }
  if (!all_ready) return false;

  backend.cmd()->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
  return DrawPromptQuadList(rt_w, rt_h);
}

void D3D12ImmediateDrawer::EnsureGlyphWorkerStarted() {
  if (glyph_worker_started_) return;
  glyph_worker_started_ = true;
  glyph_worker_stop_ = false;
  glyph_worker_ = std::thread([this]() { GlyphWorkerLoop(); });
}

void D3D12ImmediateDrawer::StopGlyphWorker() {
  if (!glyph_worker_started_) return;
  {
    std::lock_guard<std::mutex> lock(glyph_io_mutex_);
    glyph_worker_stop_ = true;
    glyph_decode_queue_.clear();
  }
  glyph_io_cv_.notify_all();
  if (glyph_worker_.joinable()) {
    glyph_worker_.join();
  }
  glyph_worker_started_ = false;
}

void D3D12ImmediateDrawer::GlyphWorkerLoop() {
  for (;;) {
    GlyphDecodeRequest req;
    {
      std::unique_lock<std::mutex> lock(glyph_io_mutex_);
      glyph_io_cv_.wait(lock, [this]() { return glyph_worker_stop_ || !glyph_decode_queue_.empty(); });
      if (glyph_worker_stop_) break;
      req = std::move(glyph_decode_queue_.front());
      glyph_decode_queue_.pop_front();
    }
    GlyphDecodeResult res;
    res.key = std::move(req.key);
    res.ok = crackdown2::PromptGlyphs::LoadPngRgba(req.path, res.width, res.height, res.rgba);
    {
      std::lock_guard<std::mutex> lock(glyph_io_mutex_);
      if (!glyph_worker_stop_) {
        glyph_decode_results_.push_back(std::move(res));
      }
    }
  }
}

bool D3D12ImmediateDrawer::RenderPromptGlyphs() {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open()) return false;

  const uint32_t rt_w = backend.width();
  const uint32_t rt_h = backend.height();
  if (rt_w == 0 || rt_h == 0) return false;

  prompt_quads_.clear();
  crackdown2::PromptGlyphs::Instance().CollectRenderQuads(rt_w, rt_h, prompt_quads_);
  if (prompt_quads_.empty()) return false;

  if (!EnsurePipeline()) return false;

  // Drain any asynchronously decoded Kenney PNGs completed by the background worker.
  bool any_new_tex = false;
  std::vector<GlyphDecodeResult> ready_results;
  {
    std::lock_guard<std::mutex> lock(glyph_io_mutex_);
    if (!glyph_decode_results_.empty()) {
      ready_results.swap(glyph_decode_results_);
    }
  }
  for (auto& res : ready_results) {
    glyph_inflight_cache_.erase(res.key);
    if (res.ok) {
      const ImTextureID id = CreateTexture(res.width, res.height, res.rgba.data());
      glyph_tex_cache_.emplace(res.key, id);
      any_new_tex = true;
      REXLOG_INFO("PromptGlyphs: loaded '{}' ({}x{})", res.key, res.width, res.height);
    } else {
      glyph_missing_cache_.insert(std::move(res.key));
    }
  }

  // Enqueue any newly requested Kenney PNGs onto the background worker (zero render-thread I/O).
  prompt_tex_ids_.resize(prompt_quads_.size());
  bool queued_any = false;
  for (size_t i = 0; i < prompt_quads_.size(); ++i) {
    const auto& q = prompt_quads_[i];
    prompt_tex_ids_[i] = ImTextureID_Invalid;
    if (!q.filename || !q.filename[0]) continue;
    const std::string_view key_sv(q.filename);
    if (auto cit = glyph_tex_cache_.find(key_sv); cit != glyph_tex_cache_.end()) {
      prompt_tex_ids_[i] = cit->second;
      continue;
    }
    if (glyph_missing_cache_.find(key_sv) != glyph_missing_cache_.end() ||
        glyph_inflight_cache_.find(key_sv) != glyph_inflight_cache_.end()) {
      continue;
    }
    std::string key(key_sv);
    const auto path = crackdown2::PromptGlyphs::Instance().ResolveGlyphPath(q.filename);
    glyph_inflight_cache_.insert(key);
    EnsureGlyphWorkerStarted();
    {
      std::lock_guard<std::mutex> lock(glyph_io_mutex_);
      glyph_decode_queue_.push_back({std::move(key), path});
    }
    queued_any = true;
  }
  if (queued_any) {
    glyph_io_cv_.notify_one();
  }

  ++overlay_frame_;
  if (any_new_tex || !pending_upload_ids_.empty() || !pending_destroy_ids_.empty() ||
      !retired_textures_.empty()) {
    ProcessPendingTextureOps();
  }

  return DrawPromptQuadList(rt_w, rt_h);
}

bool D3D12ImmediateDrawer::DrawPromptQuadList(uint32_t rt_w, uint32_t rt_h) {
  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();
  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());
  cmd->SetPipelineState(pso_triangles_.Get());
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(rt_w), static_cast<float>(rt_h), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(rt_w), static_cast<LONG>(rt_h)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);

  const float constants[4] = {2.0f / static_cast<float>(rt_w), 2.0f / static_cast<float>(rt_h),
                              0.0f, 0.0f};
  cmd->SetGraphicsRoot32BitConstants(0, 4, constants, 0);
  if (sampler_linear_clamp_.valid()) {
    cmd->SetGraphicsRootDescriptorTable(2, sampler_linear_clamp_.gpu);
  }

  const float ui_scale = std::clamp(static_cast<float>(rt_h) / 720.0f, 0.75f, 3.0f);
  const float sh_off = 1.15f * ui_scale;

  static constexpr std::array<ImDrawIdx, 36> kGlyphIndices = {
      0,  1,  2,  0,  2,  3,   4,  5,  6,  4,  6,  7,   8,  9,  10, 8,  10, 11,
      12, 13, 14, 12, 14, 15,  16, 17, 18, 16, 18, 19,  20, 21, 22, 20, 22, 23,
  };

  auto emit_quad = [](ImDrawVert* out, float cx, float cy, float half, ImU32 col) {
    out[0] = {{cx - half, cy - half}, {0.0f, 0.0f}, col};
    out[1] = {{cx + half, cy - half}, {1.0f, 0.0f}, col};
    out[2] = {{cx + half, cy + half}, {1.0f, 1.0f}, col};
    out[3] = {{cx - half, cy + half}, {0.0f, 1.0f}, col};
  };

  auto emit_tri = [](ImDrawVert* out, float x0, float y0, float x1, float y1, float x2, float y2,
                     ImU32 col) {
    out[0] = {{x0, y0}, {0.5f, 0.5f}, col};
    out[1] = {{x1, y1}, {0.5f, 0.5f}, col};
    out[2] = {{x2, y2}, {0.5f, 0.5f}, col};
  };

  // Subtle dark shadow + 4-way outline halo behind each crisp white Kenney outline PNG so prompts
  // remain readable over both dark menus and bright Pacific City sky/buildings.
  std::lock_guard<std::mutex> lock(tex_mutex_);
  constexpr uint32_t kVertsPerPrompt = 24u;
  constexpr uint32_t kBytesPerPrompt = kVertsPerPrompt * sizeof(ImDrawVert);
  uint32_t max_prompts = 0u;
  for (const auto& q : prompt_quads_) {
    max_prompts += 1u;
    if (q.opaque_backing) max_prompts += 1u;
    if (q.arrow_side != 0) max_prompts += 3u;
  }
  if (max_prompts == 0u) return true;
  auto vb = backend.AllocateUpload(max_prompts * kBytesPerPrompt, 16);
  auto ib = backend.AllocateUpload(static_cast<uint32_t>(sizeof(kGlyphIndices)), 16);
  if (!vb.cpu_ptr || !ib.cpu_ptr) return true;

  std::memcpy(ib.cpu_ptr, kGlyphIndices.data(), sizeof(kGlyphIndices));
  auto* vb_verts = static_cast<ImDrawVert*>(vb.cpu_ptr);

  D3D12_VERTEX_BUFFER_VIEW vbv{vb.gpu_addr, max_prompts * kBytesPerPrompt, sizeof(ImDrawVert)};
  D3D12_INDEX_BUFFER_VIEW ibv{ib.gpu_addr, static_cast<UINT>(sizeof(kGlyphIndices)),
                              (sizeof(ImDrawIdx) == 2) ? DXGI_FORMAT_R16_UINT
                                                       : DXGI_FORMAT_R32_UINT};
  cmd->IASetVertexBuffers(0, 1, &vbv);
  cmd->IASetIndexBuffer(&ibv);

  uint32_t emit_idx = 0;
  uint64_t last_srv_gpu = 0;
  for (size_t i = 0; i < prompt_quads_.size(); ++i) {
    const ImTextureID tex_id = prompt_tex_ids_[i];
    if (tex_id == ImTextureID_Invalid) continue;
    auto tit = textures_.find(tex_id);
    if (tit == textures_.end() || !tit->second || !tit->second->srv.valid()) continue;

    const auto& q = prompt_quads_[i];
    const float half = q.size * 0.5f;
    const uint32_t alpha = (q.tint_rgba >> 24) & 0xFFu;
    const ImU32 drop_col =
        RgbaU32(0, 0, 0, static_cast<uint8_t>((alpha * 165u) / 255u));
    if (q.opaque_backing && default_white_srv_.valid()) {
      // Cover baked Scaleform icons (e.g. Pause Menu LS circles) with a clean header-matched box.
      const ImU32 back_col = RgbaU32(8, 10, 22, static_cast<uint8_t>(alpha));
      const float back_half = half * 1.03f;
      ImDrawVert* bdst = vb_verts + static_cast<size_t>(emit_idx) * kVertsPerPrompt;
      emit_quad(bdst, q.x, q.y, back_half, back_col);
      if (default_white_srv_.gpu.ptr != last_srv_gpu) {
        cmd->SetGraphicsRootDescriptorTable(1, default_white_srv_.gpu);
        last_srv_gpu = default_white_srv_.gpu.ptr;
      }
      cmd->DrawIndexedInstanced(6, 1, 0, static_cast<INT>(emit_idx * kVertsPerPrompt), 0);
      ++emit_idx;
    }
    if (q.arrow_side != 0 && default_white_srv_.valid()) {
      const float dir = static_cast<float>(q.arrow_side);
      const ImU32 back_col = RgbaU32(8, 10, 22, static_cast<uint8_t>(alpha));
      if (default_white_srv_.gpu.ptr != last_srv_gpu) {
        cmd->SetGraphicsRootDescriptorTable(1, default_white_srv_.gpu);
        last_srv_gpu = default_white_srv_.gpu.ptr;
      }
      // 1. Dark header-matched triangle covering the old baked grey outline arrow.
      {
        const float bx = q.x + dir * (q.size * 0.62f);
        const float tx = q.x + dir * (q.size * 1.15f);
        const float hh = q.size * 0.41f;
        ImDrawVert* adst = vb_verts + static_cast<size_t>(emit_idx) * kVertsPerPrompt;
        emit_tri(adst, bx, q.y - hh, tx, q.y, bx, q.y + hh, back_col);
        cmd->DrawIndexedInstanced(3, 1, 0, static_cast<INT>(emit_idx * kVertsPerPrompt), 0);
        ++emit_idx;
      }
      // 2. Drop shadow matching the keycap shadow.
      {
        const float ox = sh_off * 0.9f;
        const float oy = sh_off * 1.15f;
        const float bx = q.x + dir * (q.size * 0.67f) + ox;
        const float tx = q.x + dir * (q.size * 1.07f) + ox;
        const float hh = q.size * 0.34f;
        ImDrawVert* adst = vb_verts + static_cast<size_t>(emit_idx) * kVertsPerPrompt;
        emit_tri(adst, bx, q.y + oy - hh, tx, q.y + oy, bx, q.y + oy + hh, drop_col);
        cmd->DrawIndexedInstanced(3, 1, 0, static_cast<INT>(emit_idx * kVertsPerPrompt), 0);
        ++emit_idx;
      }
      // 3. Matching solid tinted arrow triangle.
      {
        const float bx = q.x + dir * (q.size * 0.67f);
        const float tx = q.x + dir * (q.size * 1.07f);
        const float hh = q.size * 0.34f;
        ImDrawVert* adst = vb_verts + static_cast<size_t>(emit_idx) * kVertsPerPrompt;
        emit_tri(adst, bx, q.y - hh, tx, q.y, bx, q.y + hh, static_cast<ImU32>(q.tint_rgba));
        cmd->DrawIndexedInstanced(3, 1, 0, static_cast<INT>(emit_idx * kVertsPerPrompt), 0);
        ++emit_idx;
      }
    }
    const ImU32 halo_col =
        RgbaU32(0, 0, 0, static_cast<uint8_t>((alpha * 115u) / 255u));

    ImDrawVert* dst = vb_verts + static_cast<size_t>(emit_idx) * kVertsPerPrompt;
    emit_quad(dst + 0, q.x - sh_off, q.y, half, halo_col);
    emit_quad(dst + 4, q.x + sh_off, q.y, half, halo_col);
    emit_quad(dst + 8, q.x, q.y - sh_off, half, halo_col);
    emit_quad(dst + 12, q.x, q.y + sh_off, half, halo_col);
    emit_quad(dst + 16, q.x + sh_off * 0.9f, q.y + sh_off * 1.15f, half, drop_col);
    emit_quad(dst + 20, q.x, q.y, half, static_cast<ImU32>(q.tint_rgba));

    const uint64_t srv_ptr = tit->second->srv.gpu.ptr;
    if (srv_ptr != last_srv_gpu) {
      cmd->SetGraphicsRootDescriptorTable(1, tit->second->srv.gpu);
      last_srv_gpu = srv_ptr;
    }
    cmd->DrawIndexedInstanced(static_cast<UINT>(kGlyphIndices.size()), 1, 0,
                              static_cast<INT>(emit_idx * kVertsPerPrompt), 0);
    ++emit_idx;
  }
  return true;
}

void D3D12ImmediateDrawer::RenderCustomCursor(bool state_already_bound) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open()) return;

  const uint32_t rt_w = backend.width();
  const uint32_t rt_h = backend.height();
  if (rt_w == 0 || rt_h == 0) return;

  const auto state = crackdown2::MouseMenu::Instance().GetCursorRenderState(rt_w, rt_h);
  if (!state.visible) return;

  if (!EnsurePipeline() || !default_white_srv_.valid()) return;

  // Scale cleanly across 480p / 720p / 1080p / 1440p / 4K while staying razor-sharp.
  const float base_scale = std::clamp(static_cast<float>(rt_h) / 720.0f, 0.85f, 2.6f);
  const float click_recoil = state.lmb_down ? 0.91f : (1.0f - 0.06f * state.click_pulse);
  const float s = base_scale * click_recoil;
  const float cx = state.x;
  const float cy = state.y;

  // Clean white Crackdown 3-style tactical pointer with subtle dark backing for contrast.
  const float hb = state.hover_blend;
  const ImU32 fg_col = RgbaU32(255, 255, 255, 255);
  const ImU32 frame_col = LerpColor(240, 244, 248, 255, 255, 255, 255, 255, hb);
  const ImU32 shadow_col = RgbaU32(0, 0, 0, 170);

  CursorMeshBuilder mesh;

  if (state.mode == crackdown2::CursorVisualMode::kMapPan) {
    // Minimal 4-way white pan reticle while dragging the Pacific City map.
    const float r_in = 5.5f * base_scale;
    const float r_out = 12.0f * base_scale;
    const float half_b = 3.8f * base_scale;
    const float sh = 1.2f * base_scale;

    auto draw_pan_arrows = [&](float ox, float oy, ImU32 col) {
      mesh.AddTri(cx + ox, cy + oy - r_out, cx + ox - half_b, cy + oy - r_in,
                  cx + ox + half_b, cy + oy - r_in, col);
      mesh.AddTri(cx + ox, cy + oy + r_out, cx + ox + half_b, cy + oy + r_in,
                  cx + ox - half_b, cy + oy + r_in, col);
      mesh.AddTri(cx + ox - r_out, cy + oy, cx + ox - r_in, cy + oy + half_b,
                  cx + ox - r_in, cy + oy - half_b, col);
      mesh.AddTri(cx + ox + r_out, cy + oy, cx + ox + r_in, cy + oy - half_b,
                  cx + ox + r_in, cy + oy + half_b, col);
      const float dr = 2.6f * base_scale;
      mesh.AddQuad(cx + ox, cy + oy - dr, cx + ox + dr, cy + oy,
                   cx + ox, cy + oy + dr, cx + ox - dr, cy + oy, col);
    };
    draw_pan_arrows(sh, sh, shadow_col);
    draw_pan_arrows(0.0f, 0.0f, fg_col);
  } else {
    // Simple Crackdown 3-style cursor (hotspot at exact (0, 0) tip):
    //   - Solid white inner triangle
    //   - Open outer white chevron/frame with clean non-overlapping mitered joints
    auto pt = [&](float lx, float ly, float ox = 0.0f, float oy = 0.0f) -> ImVec2 {
      return {cx + lx * s + ox, cy + ly * s + oy};
    };

    const ImVec2 h2 = pt(11.85f, 15.66f);  // bottom-left inward hook end
    const ImVec2 o2 = pt(9.6f, 18.2f);     // bottom-left corner
    const ImVec2 o0 = pt(0.0f, 0.0f);      // exact click hotspot tip
    const ImVec2 o1 = pt(19.0f, 7.6f);     // top-right corner
    const ImVec2 h1 = pt(16.75f, 10.14f);  // top-right inward hook end

    // Solid inner triangle floating inside the open frame.
    const ImVec2 i0 = pt(5.4f, 5.0f);
    const ImVec2 i1 = pt(14.4f, 9.0f);
    const ImVec2 i2 = pt(10.6f, 14.0f);

    const float stroke_hw = 0.9f * base_scale;
    const float shadow_hw = 1.75f * base_scale;
    const float sx = 0.8f * base_scale;
    const float sy = 1.0f * base_scale;

    // Builds a single continuous mitered polyline ribbon with zero overlapping quads (no bright
    // double-blended dots at corners).
    auto draw_open_frame = [&](float hw, float ox, float oy, ImU32 col) {
      const ImVec2 p[5] = {
          {h2.x + ox, h2.y + oy},
          {o2.x + ox, o2.y + oy},
          {o0.x + ox, o0.y + oy},
          {o1.x + ox, o1.y + oy},
          {h1.x + ox, h1.y + oy},
      };
      auto seg_normal = [](const ImVec2& a, const ImVec2& b) -> ImVec2 {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float len = std::sqrt(dx * dx + dy * dy);
        if (len < 1e-4f) return {0.0f, 0.0f};
        // Outward normal for clockwise traversal h2 -> o2 -> o0 -> o1 -> h1
        return {-dy / len, dx / len};
      };
      ImVec2 n[4];
      for (int i = 0; i < 4; ++i) n[i] = seg_normal(p[i], p[i + 1]);

      ImVec2 outer[5], inner[5];
      outer[0] = {p[0].x + n[0].x * hw, p[0].y + n[0].y * hw};
      inner[0] = {p[0].x - n[0].x * hw, p[0].y - n[0].y * hw};
      outer[4] = {p[4].x + n[3].x * hw, p[4].y + n[3].y * hw};
      inner[4] = {p[4].x - n[3].x * hw, p[4].y - n[3].y * hw};
      for (int i = 1; i <= 3; ++i) {
        const float bx = n[i - 1].x + n[i].x;
        const float by = n[i - 1].y + n[i].y;
        const float blen = std::sqrt(bx * bx + by * by);
        if (blen < 1e-4f) {
          outer[i] = {p[i].x + n[i].x * hw, p[i].y + n[i].y * hw};
          inner[i] = {p[i].x - n[i].x * hw, p[i].y - n[i].y * hw};
        } else {
          const float mx = bx / blen;
          const float my = by / blen;
          const float denom = std::max(mx * n[i].x + my * n[i].y, 0.34f);
          const float ml = std::min(hw / denom, hw * 3.0f);
          outer[i] = {p[i].x + mx * ml, p[i].y + my * ml};
          inner[i] = {p[i].x - mx * ml, p[i].y - my * ml};
        }
      }
      for (int i = 0; i < 4; ++i) {
        mesh.AddQuad(outer[i].x, outer[i].y, outer[i + 1].x, outer[i + 1].y,
                     inner[i + 1].x, inner[i + 1].y, inner[i].x, inner[i].y, col);
      }
    };

    // 1. Dark backing shadow for readability on bright backgrounds
    draw_open_frame(shadow_hw, sx * 0.5f, sy * 0.5f, shadow_col);
    mesh.AddTri(i0.x + sx * 0.5f, i0.y + sy * 0.5f, i1.x + sx * 0.5f, i1.y + sy * 0.5f,
                i2.x + sx * 0.5f, i2.y + sy * 0.5f, shadow_col);

    // 2. Crisp white outer open frame
    draw_open_frame(stroke_hw, 0.0f, 0.0f, frame_col);

    // 3. Crisp white solid inner triangle
    mesh.AddTri(i0.x, i0.y, i1.x, i1.y, i2.x, i2.y, fg_col);
  }

  if (mesh.vert_count == 0 || mesh.index_count == 0) return;

  const uint32_t vb_bytes = static_cast<uint32_t>(mesh.vert_count * sizeof(ImDrawVert));
  const uint32_t ib_bytes = static_cast<uint32_t>(mesh.index_count * sizeof(ImDrawIdx));
  auto vb = backend.AllocateUpload(vb_bytes, 16);
  auto ib = backend.AllocateUpload(ib_bytes, 16);
  if (!vb.cpu_ptr || !ib.cpu_ptr) return;

  std::memcpy(vb.cpu_ptr, mesh.verts.data(), vb_bytes);
  std::memcpy(ib.cpu_ptr, mesh.indices.data(), ib_bytes);

  ReplayCmdList* cmd = backend.cmd();
  if (!state_already_bound) {
    backend.SetDescriptorHeapsIfChanged();
    cmd->SetGraphicsRootSignature(root_sig_.Get());
    cmd->SetPipelineState(pso_triangles_.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(rt_w), static_cast<float>(rt_h), 0.0f, 1.0f};
    D3D12_RECT sc{0, 0, static_cast<LONG>(rt_w), static_cast<LONG>(rt_h)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);

    const float constants[4] = {2.0f / static_cast<float>(rt_w), 2.0f / static_cast<float>(rt_h),
                                0.0f, 0.0f};
    cmd->SetGraphicsRoot32BitConstants(0, 4, constants, 0);
    if (sampler_linear_clamp_.valid()) {
      cmd->SetGraphicsRootDescriptorTable(2, sampler_linear_clamp_.gpu);
    }
  }
  cmd->SetGraphicsRootDescriptorTable(1, default_white_srv_.gpu);

  D3D12_VERTEX_BUFFER_VIEW vbv{vb.gpu_addr, vb_bytes, sizeof(ImDrawVert)};
  D3D12_INDEX_BUFFER_VIEW ibv{ib.gpu_addr, ib_bytes,
                              (sizeof(ImDrawIdx) == 2) ? DXGI_FORMAT_R16_UINT
                                                       : DXGI_FORMAT_R32_UINT};
  cmd->IASetVertexBuffers(0, 1, &vbv);
  cmd->IASetIndexBuffer(&ibv);
  cmd->DrawIndexedInstanced(static_cast<UINT>(mesh.index_count), 1, 0, 0, 0);
}

}  // namespace crackdown2::renderer
