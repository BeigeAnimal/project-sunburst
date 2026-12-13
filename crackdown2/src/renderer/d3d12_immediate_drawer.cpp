#include "renderer/d3d12_immediate_drawer.h"

#include <cstring>

#include <rex/logging/macros.h>

#include "renderer/shader_cache.h"

namespace crackdown2::renderer {

namespace {

class D3D12ImmediateTexture final : public rex::ui::ImmediateTexture {
 public:
  D3D12ImmediateTexture(uint32_t w, uint32_t h, ComPtr<ID3D12Resource> res,
                        DescriptorHandle srv, rex::ui::ImmediateTextureFilter filter,
                        bool repeated)
      : rex::ui::ImmediateTexture(w, h),
        resource_(std::move(res)),
        srv_(srv),
        filter_(filter),
        repeated_(repeated) {}

  ~D3D12ImmediateTexture() override {
    if (srv_.valid()) {
      D3D12Backend::Instance().FreeSrv(srv_.index);
    }
  }

  const DescriptorHandle& srv() const { return srv_; }
  rex::ui::ImmediateTextureFilter filter() const { return filter_; }
  bool repeated() const { return repeated_; }

 private:
  ComPtr<ID3D12Resource> resource_;
  DescriptorHandle srv_;
  rex::ui::ImmediateTextureFilter filter_;
  bool repeated_;
};

const char* kUiVertexShaderHlsl = R"HLSL(
cbuffer UiConstants : register(b0) {
    float2 g_Scale;
    float2 g_Pad;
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
    o.pos = float4(v.pos.x * g_Scale.x - 1.0, 1.0 - v.pos.y * g_Scale.y, 0.0, 1.0);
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
  if (default_white_srv_.valid()) {
    D3D12Backend::Instance().FreeSrv(default_white_srv_.index);
  }
}

bool D3D12ImmediateDrawer::EnsurePipeline() {
  if (pipeline_ready_) return true;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized()) return false;
  ID3D12Device* dev = backend.device();

  // Root signature:
  //   0: 4x 32-bit root constants (b0)
  //   1: SRV descriptor table (t0, 1 descriptor)
  //   2: Sampler descriptor table (s0, 1 descriptor)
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
      {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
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

  pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
  if (FAILED(dev->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pso_lines_)))) return false;

  // Create 4 static sampler descriptors
  auto make_samp = [&](D3D12_FILTER filter, D3D12_TEXTURE_ADDRESS_MODE addr) {
    DescriptorHandle h = backend.AllocateSampler();
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = filter;
    sd.AddressU = addr;
    sd.AddressV = addr;
    sd.AddressW = addr;
    sd.MaxLOD = D3D12_FLOAT32_MAX;
    dev->CreateSampler(&sd, h.cpu);
    return h;
  };
  sampler_linear_clamp_ = make_samp(D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
  sampler_linear_wrap_ = make_samp(D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP);
  sampler_point_clamp_ = make_samp(D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP);
  sampler_point_wrap_ = make_samp(D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_WRAP);

  // Create 1x1 white fallback texture
  const uint8_t white[4] = {255, 255, 255, 255};
  {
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
        backend.cmd_list()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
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
  }

  pipeline_ready_ = true;
  return true;
}

std::unique_ptr<rex::ui::ImmediateTexture> D3D12ImmediateDrawer::CreateTexture(
    uint32_t width, uint32_t height, rex::ui::ImmediateTextureFilter filter,
    bool is_repeated, const uint8_t* data) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open() || width == 0 || height == 0 || !data) {
    return nullptr;
  }

  ID3D12Device* dev = backend.device();
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rd.Width = width;
  rd.Height = height;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  rd.SampleDesc.Count = 1;

  ComPtr<ID3D12Resource> tex;
  if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                          D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                          IID_PPV_ARGS(&tex)))) {
    return nullptr;
  }

  const uint32_t row_pitch = (width * 4u + 255u) & ~255u;
  const uint32_t upload_bytes = row_pitch * height;
  auto up = backend.AllocateUpload(upload_bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
  if (!up.cpu_ptr) return nullptr;

  auto* dst_bytes = static_cast<uint8_t*>(up.cpu_ptr);
  for (uint32_t y = 0; y < height; ++y) {
    std::memcpy(dst_bytes + y * row_pitch, data + y * width * 4u, width * 4u);
  }

  D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
  dst.pResource = tex.Get();
  dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  src.pResource = up.buffer;
  src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  src.PlacedFootprint.Offset = up.offset;
  src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  src.PlacedFootprint.Footprint.Width = width;
  src.PlacedFootprint.Footprint.Height = height;
  src.PlacedFootprint.Footprint.Depth = 1;
  src.PlacedFootprint.Footprint.RowPitch = row_pitch;

  backend.cmd_list()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  backend.TransitionResource(tex.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

  DescriptorHandle srv = backend.AllocateSrv();
  D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
  srvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srvd.Texture2D.MipLevels = 1;
  dev->CreateShaderResourceView(tex.Get(), &srvd, srv.cpu);

  return std::make_unique<D3D12ImmediateTexture>(width, height, std::move(tex), srv, filter,
                                                 is_repeated);
}

void D3D12ImmediateDrawer::Begin(rex::ui::UIDrawContext& ui_draw_context,
                                 float coordinate_space_width,
                                 float coordinate_space_height) {
  rex::ui::ImmediateDrawer::Begin(ui_draw_context, coordinate_space_width, coordinate_space_height);
  if (!EnsurePipeline()) return;

  float w = coordinate_space_width > 0.0f ? coordinate_space_width
                                          : static_cast<float>(ui_draw_context.render_target_width());
  float h = coordinate_space_height > 0.0f ? coordinate_space_height
                                           : static_cast<float>(ui_draw_context.render_target_height());
  proj_scale_x_ = (w > 0.0f) ? (2.0f / w) : 0.0f;
  proj_scale_y_ = (h > 0.0f) ? (2.0f / h) : 0.0f;

  auto& backend = D3D12Backend::Instance();
  ID3D12GraphicsCommandList* cmd = backend.cmd_list();
  ID3D12DescriptorHeap* heaps[2] = {backend.srv_heap(), backend.sampler_heap()};
  cmd->SetDescriptorHeaps(2, heaps);
  cmd->SetGraphicsRootSignature(root_sig_.Get());
  float c[4] = {proj_scale_x_, proj_scale_y_, 0.0f, 0.0f};
  cmd->SetGraphicsRoot32BitConstants(0, 4, c, 0);
}

void D3D12ImmediateDrawer::BeginDrawBatch(const rex::ui::ImmediateDrawBatch& batch) {
  batch_has_indices_ = false;
  if (!pipeline_ready_ || !batch.vertices || batch.vertex_count <= 0) return;

  auto& backend = D3D12Backend::Instance();
  ID3D12GraphicsCommandList* cmd = backend.cmd_list();

  const uint32_t vb_bytes = static_cast<uint32_t>(batch.vertex_count) * sizeof(rex::ui::ImmediateVertex);
  auto vb = backend.AllocateUpload(vb_bytes, 16);
  if (!vb.cpu_ptr) return;
  std::memcpy(vb.cpu_ptr, batch.vertices, vb_bytes);

  D3D12_VERTEX_BUFFER_VIEW vbv{};
  vbv.BufferLocation = vb.gpu_addr;
  vbv.SizeInBytes = vb_bytes;
  vbv.StrideInBytes = sizeof(rex::ui::ImmediateVertex);
  cmd->IASetVertexBuffers(0, 1, &vbv);

  if (batch.indices && batch.index_count > 0) {
    const uint32_t ib_bytes = static_cast<uint32_t>(batch.index_count) * sizeof(uint16_t);
    auto ib = backend.AllocateUpload(ib_bytes, 16);
    if (ib.cpu_ptr) {
      std::memcpy(ib.cpu_ptr, batch.indices, ib_bytes);
      D3D12_INDEX_BUFFER_VIEW ibv{};
      ibv.BufferLocation = ib.gpu_addr;
      ibv.SizeInBytes = ib_bytes;
      ibv.Format = DXGI_FORMAT_R16_UINT;
      cmd->IASetIndexBuffer(&ibv);
      batch_has_indices_ = true;
    }
  }
}

void D3D12ImmediateDrawer::Draw(const rex::ui::ImmediateDraw& draw) {
  if (!pipeline_ready_ || draw.count <= 0) return;

  auto& backend = D3D12Backend::Instance();
  ID3D12GraphicsCommandList* cmd = backend.cmd_list();

  if (draw.scissor) {
    uint32_t l = 0, t = 0, w = 0, h = 0;
    if (!ScissorToRenderTarget(draw, l, t, w, h)) return;
    D3D12_RECT rect{static_cast<LONG>(l), static_cast<LONG>(t),
                    static_cast<LONG>(l + w), static_cast<LONG>(t + h)};
    cmd->RSSetScissorRects(1, &rect);
  } else {
    D3D12_RECT rect{0, 0, static_cast<LONG>(backend.width()), static_cast<LONG>(backend.height())};
    cmd->RSSetScissorRects(1, &rect);
  }

  if (draw.primitive_type == rex::ui::ImmediatePrimitiveType::kLines) {
    cmd->SetPipelineState(pso_lines_.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
  } else {
    cmd->SetPipelineState(pso_triangles_.Get());
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  }

  DescriptorHandle srv = default_white_srv_;
  DescriptorHandle samp = sampler_linear_clamp_;
  if (draw.texture) {
    auto* tex = static_cast<D3D12ImmediateTexture*>(draw.texture);
    if (tex->srv().valid()) srv = tex->srv();
    bool linear = tex->filter() == rex::ui::ImmediateTextureFilter::kLinear;
    if (linear) {
      samp = tex->repeated() ? sampler_linear_wrap_ : sampler_linear_clamp_;
    } else {
      samp = tex->repeated() ? sampler_point_wrap_ : sampler_point_clamp_;
    }
  }

  if (srv.valid()) cmd->SetGraphicsRootDescriptorTable(1, srv.gpu);
  if (samp.valid()) cmd->SetGraphicsRootDescriptorTable(2, samp.gpu);

  if (batch_has_indices_) {
    cmd->DrawIndexedInstanced(static_cast<UINT>(draw.count), 1,
                              static_cast<UINT>(draw.index_offset),
                              static_cast<INT>(draw.base_vertex), 0);
  } else {
    cmd->DrawInstanced(static_cast<UINT>(draw.count), 1, static_cast<UINT>(draw.base_vertex), 0);
  }
}

void D3D12ImmediateDrawer::EndDrawBatch() { batch_has_indices_ = false; }

void D3D12ImmediateDrawer::End() { rex::ui::ImmediateDrawer::End(); }

}  // namespace crackdown2::renderer
