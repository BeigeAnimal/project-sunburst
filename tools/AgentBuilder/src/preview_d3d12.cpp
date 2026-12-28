#include "preview_d3d12.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <d3dcompiler.h>

namespace agent_builder {

namespace {

struct alignas(256) MeshCB {
  float view_proj[16];
  float bone_rows[kMaxTotalBones * 3 * 4];
  float tint_color[4];
  float params[4];        // x=tint_policy, y=emissive_intensity, z=alpha_cutoff, w=has_normal
  float params2[4];       // x=alpha_mode, y=has_emissive, z=has_mask, w=wireframe_tint
  float cam_pos[4];       // xyz=camera eye, w=shading_mode (0=standard, 1=toon)
  float toon_params[4];   // x=shadow_threshold, y=shadow_softness, z=rim_strength, w=rim_power
  float toon_shadow[4];   // rgb=shadow tint (linear), a=alpha_scale
  float toon_rim[4];      // rgb=rim tint (linear)
  float toon_spec[4];     // x=spec_strength, y=spec_smoothness, z=is_outline, w=outline_width
  float outline_color[4]; // rgb=outline color (linear), a=emissive_tint_with_agent
};

struct alignas(256) LineCB {
  float view_proj[16];
};

const char* kMeshVsHlsl = R"HLSL(
cbuffer MeshCB : register(b0) {
    float4 g_ViewProj[4];
    float4 g_BoneRows[1536];
    float4 g_TintColor;
    float4 g_Params;
    float4 g_Params2;
    float4 g_CamPos;
    float4 g_ToonParams;
    float4 g_ToonShadow;
    float4 g_ToonRim;
    float4 g_ToonSpec;
    float4 g_OutlineColor;
};

struct VSIn {
    float3 pos     : POSITION;
    float3 norm    : NORMAL;
    float4 tang    : TANGENT;
    float2 uv0     : TEXCOORD0;
    uint4  indices : BLENDINDICES;
    float4 weights : BLENDWEIGHT;
};

struct VSOut {
    float4 pos       : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldNorm : TEXCOORD1;
    float4 worldTang : TEXCOORD2;
    float2 uv0       : TEXCOORD3;
};

VSOut main(VSIn v) {
    float4 p4 = float4(v.pos, 1.0);
    float3 sp = float3(0, 0, 0);
    float3 sn = float3(0, 0, 0);
    float3 st = float3(0, 0, 0);
    float wsum = v.weights.x + v.weights.y + v.weights.z + v.weights.w;
    if (wsum > 1e-4) {
        float4 nw = v.weights / wsum;
        [unroll]
        for (int i = 0; i < 4; ++i) {
            float w = nw[i];
            if (w > 0.0) {
                uint bi = min(v.indices[i], 511u) * 3u;
                float4 r0 = g_BoneRows[bi + 0u];
                float4 r1 = g_BoneRows[bi + 1u];
                float4 r2 = g_BoneRows[bi + 2u];
                sp += w * float3(dot(r0, p4), dot(r1, p4), dot(r2, p4));
                sn += w * float3(dot(r0.xyz, v.norm), dot(r1.xyz, v.norm), dot(r2.xyz, v.norm));
                st += w * float3(dot(r0.xyz, v.tang.xyz), dot(r1.xyz, v.tang.xyz), dot(r2.xyz, v.tang.xyz));
            }
        }
    } else {
        sp = v.pos;
        sn = v.norm;
        st = v.tang.xyz;
    }

    float3 nDir = normalize(sn + float3(0, 1e-5, 0));
    if (g_ToonSpec.z > 0.5) {
        sp += nDir * g_ToonSpec.w;
    }
    float4 wp = float4(sp, 1.0);
    VSOut o;
    o.pos = float4(dot(g_ViewProj[0], wp), dot(g_ViewProj[1], wp), dot(g_ViewProj[2], wp), dot(g_ViewProj[3], wp));
    o.worldPos = sp;
    o.worldNorm = nDir;
    o.worldTang = float4(normalize(st + float3(1e-5, 0, 0)), v.tang.w);
    o.uv0 = v.uv0;
    return o;
}
)HLSL";

const char* kMeshPsHlsl = R"HLSL(
cbuffer MeshCB : register(b0) {
    float4 g_ViewProj[4];
    float4 g_BoneRows[1536];
    float4 g_TintColor;
    float4 g_Params;
    float4 g_Params2;
    float4 g_CamPos;
    float4 g_ToonParams;
    float4 g_ToonShadow;
    float4 g_ToonRim;
    float4 g_ToonSpec;
    float4 g_OutlineColor;
};

Texture2D<float4> g_Albedo   : register(t0);
Texture2D<float4> g_Normal   : register(t1);
Texture2D<float4> g_Mask     : register(t2);
Texture2D<float4> g_Emissive : register(t3);
SamplerState g_Samp : register(s0);

struct PSIn {
    float4 pos       : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldNorm : TEXCOORD1;
    float4 worldTang : TEXCOORD2;
    float2 uv0       : TEXCOORD3;
};

float4 main(PSIn p, bool isFrontFace : SV_IsFrontFace) : SV_Target {
    if (g_Params2.w > 0.5) return float4(0.35, 0.78, 1.0, 1.0);
    float4 albSample = g_Albedo.Sample(g_Samp, p.uv0);
    float alphaMode = g_Params2.x;
    if (alphaMode > 0.5 && alphaMode < 1.5) clip(albSample.a - g_Params.z);
    if (g_ToonSpec.z > 0.5) {
        float3 oc = pow(max(g_OutlineColor.rgb, 0.0), 1.0 / 2.2);
        return float4(saturate(oc), 1.0);
    }
    float outA = (alphaMode > 1.5) ? saturate(albSample.a * g_ToonShadow.a * g_TintColor.a) : g_TintColor.a;
    if (alphaMode > 1.5) clip(outA - 0.004);

    float3 N = normalize(p.worldNorm);
    if (!isFrontFace) N = -N;
    if (g_Params.w > 0.5) {
        float3 T = normalize(p.worldTang.xyz - N * dot(N, p.worldTang.xyz) + float3(1e-5, 0, 0));
        float3 B = normalize(cross(N, T)) * (p.worldTang.w < 0.0 ? -1.0 : 1.0);
        float2 nxy = g_Normal.Sample(g_Samp, p.uv0).xy * 2.0 - 1.0;
        float nz = sqrt(saturate(1.0 - dot(nxy, nxy)));
        N = normalize(T * nxy.x + B * (-nxy.y) + N * nz);
    }

    float3 albedo = albSample.rgb;
    float3 mask = g_Mask.Sample(g_Samp, p.uv0).rgb;
    float tp = g_Params.x;
    if (tp > 0.5 && tp < 1.5) albedo = lerp(albedo, albedo * g_TintColor.rgb, saturate(mask.r));
    else if (tp >= 1.5) albedo *= g_TintColor.rgb;

    float3 emis = float3(0, 0, 0);
    if (g_Params2.y > 0.5) {
        float3 emTex = g_Emissive.Sample(g_Samp, p.uv0).rgb;
        if (g_OutlineColor.w > 0.5) {
            float emMag = max(emTex.r, max(emTex.g, emTex.b));
            emTex = emMag * g_TintColor.rgb;
        }
        emis = emTex * g_Params.y;
    }

    const float kSceneExposure = 0.45;
    float3 Lkey = normalize(float3(0.45, 0.78, 0.43));
    float3 Lfill = normalize(float3(-0.62, 0.28, -0.73));
    float3 color = float3(0, 0, 0);
    if (g_CamPos.w > 0.5) {
        float3 toCam = g_CamPos.xyz - p.worldPos;
        float3 V = dot(toCam, toCam) > 1e-6 ? normalize(toCam) : normalize(float3(0.0, 0.15, 1.0));
        float halfL = dot(N, Lkey) * 0.5 + 0.5;
        float soft = max(g_ToonParams.y, 0.005);
        float shade = smoothstep(g_ToonParams.x - soft, g_ToonParams.x + soft, halfL);
        float fillBand = smoothstep(0.42, 0.58, dot(N, Lfill) * 0.5 + 0.5) * 0.12;
        float3 litTint = lerp(g_ToonShadow.rgb, float3(1.0, 1.0, 1.0), saturate(shade + fillBand));

        float3 H = normalize(Lkey + V);
        float ndh = saturate(dot(N, H));
        float specPow = exp2(2.0 + g_ToonSpec.y * 8.0);
        float specBand = smoothstep(0.35, 0.45, pow(ndh, specPow)) * g_ToonSpec.x * (0.25 + 0.75 * shade);

        float fresnel = pow(1.0 - saturate(dot(N, V)), max(g_ToonParams.w, 1.0));
        float rimMask = smoothstep(0.35, 0.65, fresnel) * (0.35 + 0.65 * saturate(halfL));
        float3 rim = g_ToonRim.rgb * rimMask * g_ToonParams.z;

        color = (albedo * litTint + specBand + rim) * kSceneExposure + emis;
    } else {
        float ndlKey = saturate(dot(N, Lkey));
        float ndlFill = saturate(dot(N, Lfill));
        float hemi = N.y * 0.5 + 0.5;
        float3 ambient = lerp(float3(0.14, 0.16, 0.20), float3(0.46, 0.52, 0.62), hemi);
        float3 lighting = ambient + ndlKey * float3(1.05, 1.00, 0.92) + ndlFill * float3(0.28, 0.34, 0.44);
        float3 spec = pow(saturate(ndlKey), 24.0) * float3(0.28, 0.30, 0.34);
        color = (albedo * lighting + spec) * kSceneExposure + emis;
    }

    color = pow(max(color, 0.0), 1.0 / 2.2);
    return float4(saturate(color), outA);
}
)HLSL";

const char* kLineVsHlsl = R"HLSL(
cbuffer LineCB : register(b0) { float4 g_ViewProj[4]; };
struct VSIn { float3 pos : POSITION; float4 col : COLOR; };
struct VSOut { float4 pos : SV_Position; float4 col : COLOR; };
VSOut main(VSIn v) {
    VSOut o;
    float4 wp = float4(v.pos, 1.0);
    o.pos = float4(dot(g_ViewProj[0], wp), dot(g_ViewProj[1], wp), dot(g_ViewProj[2], wp), dot(g_ViewProj[3], wp));
    o.col = v.col;
    return o;
}
)HLSL";

const char* kLinePsHlsl = R"HLSL(
struct VSOut { float4 pos : SV_Position; float4 col : COLOR; };
float4 main(VSOut p) : SV_Target { return p.col; }
)HLSL";

void Barrier(ID3D12GraphicsCommandList* cmd, ID3D12Resource* res,
             D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
  if (!cmd || !res || before == after) return;
  D3D12_RESOURCE_BARRIER b{};
  b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  b.Transition.pResource = res;
  b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  b.Transition.StateBefore = before;
  b.Transition.StateAfter = after;
  cmd->ResourceBarrier(1, &b);
}

void BuildViewProjRowMajor(const PreviewCamera& cam, float aspect, float out_vp[16]) {
  const float cp = std::cos(cam.pitch_rad);
  const float sp = std::sin(cam.pitch_rad);
  const float cy = std::cos(cam.yaw_rad);
  const float sy = std::sin(cam.yaw_rad);
  const float ex = cam.target[0] + cam.distance * cp * sy;
  const float ey = cam.target[1] + cam.distance * sp;
  const float ez = cam.target[2] + cam.distance * cp * cy;

  // RH LookAt (+Z fwd convention matches CHAMP1 facing +Z towards camera when yaw ~ 0).
  float fx = cam.target[0] - ex, fy = cam.target[1] - ey, fz = cam.target[2] - ez;
  const float fl = std::sqrt(fx * fx + fy * fy + fz * fz);
  if (fl > 1e-6f) { fx /= fl; fy /= fl; fz /= fl; }
  float rx = fy * 0.0f - fz * 1.0f;
  float ry = fz * 0.0f - fx * 0.0f;
  float rz = fx * 1.0f - fy * 0.0f;
  const float rl = std::sqrt(rx * rx + ry * ry + rz * rz);
  if (rl > 1e-6f) { rx /= rl; ry /= rl; rz /= rl; }
  const float ux = ry * fz - rz * fy;
  const float uy = rz * fx - rx * fz;
  const float uz = rx * fy - ry * fx;

  const float view[16] = {
      rx, ry, rz, -(rx * ex + ry * ey + rz * ez),
      ux, uy, uz, -(ux * ex + uy * ey + uz * ez),
      -fx, -fy, -fz, (fx * ex + fy * ey + fz * ez),
      0.0f, 0.0f, 0.0f, 1.0f,
  };

  const float fov_y = 45.0f * (3.14159265f / 180.0f);
  const float f = 1.0f / std::tan(fov_y * 0.5f);
  const float zn = 0.05f, zf = 100.0f;
  const float proj[16] = {
      f / std::max(aspect, 0.1f), 0.0f, 0.0f, 0.0f,
      0.0f, f, 0.0f, 0.0f,
      0.0f, 0.0f, zf / (zn - zf), (zf * zn) / (zn - zf),
      0.0f, 0.0f, -1.0f, 0.0f,
  };

  // out_vp = proj * view (row-major, HLSL uses dot(row, worldPos)).
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      float sum = 0.0f;
      for (int k = 0; k < 4; ++k) sum += proj[r * 4 + k] * view[k * 4 + c];
      out_vp[r * 4 + c] = sum;
    }
  }
}

void Norm3(float v[3]) {
  const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

bool CompileHlsl(const char* src, const char* target, ComPtr<ID3DBlob>& out, std::string& err) {
  ComPtr<ID3DBlob> msg;
  const HRESULT hr = D3DCompile(src, std::strlen(src), nullptr, nullptr, nullptr, "main", target,
                                D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &out, &msg);
  if (FAILED(hr)) {
    err = msg ? std::string(static_cast<const char*>(msg->GetBufferPointer()),
                            msg->GetBufferSize())
              : "D3DCompile failed";
    return false;
  }
  return true;
}

bool CreateDefaultBuf(ID3D12Device* dev, uint64_t bytes, ComPtr<ID3D12Resource>& out) {
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  rd.Width = bytes;
  rd.Height = 1;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.SampleDesc.Count = 1;
  rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  return SUCCEEDED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                  D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                  IID_PPV_ARGS(&out)));
}

void AppendOrientedBox(std::vector<BakedVertex>& verts, std::vector<uint32_t>& idx,
                       const float a[3], const float b[3], float half_w, float half_d,
                       uint16_t bone_idx) {
  float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
  float len = std::sqrt(dx * dx + dy * dy + dz * dz);
  if (len < 1e-4f) return;
  const float ux = dx / len, uy = dy / len, uz = dz / len;
  // Pick orthogonal right vector
  float rx = 0.0f, ry = 0.0f, rz = 1.0f;
  if (std::fabs(uz) > 0.9f) { rx = 1.0f; ry = 0.0f; rz = 0.0f; }
  float sx = uy * rz - uz * ry, sy = uz * rx - ux * rz, sz = ux * ry - uy * rx;
  const float sl = std::sqrt(sx * sx + sy * sy + sz * sz);
  if (sl < 1e-5f) return;
  sx /= sl; sy /= sl; sz /= sl;
  const float fx = sy * uz - sz * uy, fy = sz * ux - sx * uz, fz = sx * uy - sy * ux;

  auto corner = [&](const float p[3], float sw, float fd, float out[3]) {
    out[0] = p[0] + sx * sw + fx * fd;
    out[1] = p[1] + sy * sw + fy * fd;
    out[2] = p[2] + sz * sw + fz * fd;
  };

  float c[8][3];
  corner(a, -half_w, -half_d, c[0]);
  corner(a,  half_w, -half_d, c[1]);
  corner(a,  half_w,  half_d, c[2]);
  corner(a, -half_w,  half_d, c[3]);
  corner(b, -half_w, -half_d, c[4]);
  corner(b,  half_w, -half_d, c[5]);
  corner(b,  half_w,  half_d, c[6]);
  corner(b, -half_w,  half_d, c[7]);

  static const int kFaces[6][4] = {
      {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6},
      {3, 0, 4, 7}, {4, 5, 6, 7}, {3, 2, 1, 0},
  };
  for (int fi = 0; fi < 6; ++fi) {
    const float* p0 = c[kFaces[fi][0]];
    const float* p1 = c[kFaces[fi][1]];
    const float* p2 = c[kFaces[fi][2]];
    const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
    const float e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
    float nx = e1[1] * e2[2] - e1[2] * e2[1];
    float ny = e1[2] * e2[0] - e1[0] * e2[2];
    float nz = e1[0] * e2[1] - e1[1] * e2[0];
    const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
    const uint32_t base = static_cast<uint32_t>(verts.size());
    for (int k = 0; k < 4; ++k) {
      BakedVertex v{};
      const float* p = c[kFaces[fi][k]];
      v.pos[0] = p[0]; v.pos[1] = p[1]; v.pos[2] = p[2];
      v.norm[0] = nx; v.norm[1] = ny; v.norm[2] = nz;
      v.tang[0] = 1.0f; v.tang[3] = 1.0f;
      v.uv0[0] = (k == 1 || k == 2) ? 1.0f : 0.0f;
      v.uv0[1] = (k >= 2) ? 1.0f : 0.0f;
      v.bone_indices[0] = bone_idx;
      v.bone_weights[0] = 255u;
      verts.push_back(v);
    }
    idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
    idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
  }
}

}  // namespace

bool D3D12PreviewApp::Initialize(HWND hwnd, uint32_t width, uint32_t height, std::string& err) {
  swap_w_ = std::max(width, 64u);
  swap_h_ = std::max(height, 64u);

  ComPtr<IDXGIFactory4> fac;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&fac)))) {
    err = "CreateDXGIFactory1 failed";
    return false;
  }
  if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) {
    err = "D3D12CreateDevice failed";
    return false;
  }

  D3D12_COMMAND_QUEUE_DESC qd{};
  qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  if (FAILED(device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_)))) {
    err = "CreateCommandQueue failed";
    return false;
  }

  DXGI_SWAP_CHAIN_DESC1 scd{};
  scd.Width = swap_w_;
  scd.Height = swap_h_;
  scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  scd.BufferCount = kNumFrames;
  scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  scd.SampleDesc.Count = 1;
  ComPtr<IDXGISwapChain1> sc1;
  if (FAILED(fac->CreateSwapChainForHwnd(queue_.Get(), hwnd, &scd, nullptr, nullptr, &sc1))) {
    err = "CreateSwapChainForHwnd failed";
    return false;
  }
  sc1.As(&swapchain_);
  frame_index_ = swapchain_->GetCurrentBackBufferIndex();

  D3D12_DESCRIPTOR_HEAP_DESC hd{};
  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
  hd.NumDescriptors = kNumFrames + 2u;
  device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&rtv_heap_));
  rtv_inc_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
  hd.NumDescriptors = 2u;
  device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&dsv_heap_));

  hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
  hd.NumDescriptors = kMaxSrvs;
  hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
  device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&srv_heap_));
  srv_inc_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

  auto rtv_base = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
  for (uint32_t i = 0; i < kNumFrames; ++i) {
    swapchain_->GetBuffer(i, IID_PPV_ARGS(&backbuffers_[i]));
    bb_rtvs_[i].ptr = rtv_base.ptr + static_cast<SIZE_T>(i) * rtv_inc_;
    device_->CreateRenderTargetView(backbuffers_[i].Get(), nullptr, bb_rtvs_[i]);
    device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocators_[i]));

    D3D12_HEAP_PROPERTIES uhp{};
    uhp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC urd{};
    urd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    urd.Width = kUploadSize;
    urd.Height = 1;
    urd.DepthOrArraySize = 1;
    urd.MipLevels = 1;
    urd.SampleDesc.Count = 1;
    urd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    device_->CreateCommittedResource(&uhp, D3D12_HEAP_FLAG_NONE, &urd,
                                     D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                     IID_PPV_ARGS(&upload_bufs_[i]));
    void* mapped = nullptr;
    upload_bufs_[i]->Map(0, nullptr, &mapped);
    upload_ptrs_[i] = static_cast<uint8_t*>(mapped);
  }
  preview_rtv_.ptr = rtv_base.ptr + static_cast<SIZE_T>(kNumFrames) * rtv_inc_;
  preview_dsv_ = dsv_heap_->GetCPUDescriptorHandleForHeapStart();

  device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocators_[0].Get(), nullptr,
                             IID_PPV_ARGS(&cmd_list_));
  cmd_list_->Close();
  device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
  fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  return CreatePipeline(err);
}

bool D3D12PreviewApp::AllocSrv(D3D12_CPU_DESCRIPTOR_HANDLE& out_cpu,
                               D3D12_GPU_DESCRIPTOR_HANDLE& out_gpu) {
  uint32_t idx = UINT32_MAX;
  if (!free_srvs_.empty()) {
    idx = free_srvs_.back();
    free_srvs_.pop_back();
  } else if (next_srv_ < kMaxSrvs) {
    idx = next_srv_++;
  } else {
    return false;
  }
  out_cpu.ptr = srv_heap_->GetCPUDescriptorHandleForHeapStart().ptr +
                static_cast<SIZE_T>(idx) * srv_inc_;
  out_gpu.ptr = srv_heap_->GetGPUDescriptorHandleForHeapStart().ptr +
                static_cast<UINT64>(idx) * srv_inc_;
  return true;
}

void D3D12PreviewApp::FreeSrv(D3D12_CPU_DESCRIPTOR_HANDLE cpu) {
  const auto base = srv_heap_->GetCPUDescriptorHandleForHeapStart().ptr;
  if (cpu.ptr < base) return;
  const uint32_t idx = static_cast<uint32_t>((cpu.ptr - base) / srv_inc_);
  if (idx < kMaxSrvs) free_srvs_.push_back(idx);
}

bool D3D12PreviewApp::AllocUpload(size_t bytes, size_t align, void*& out_cpu,
                                  D3D12_GPU_VIRTUAL_ADDRESS& out_gpu, size_t& out_offset) {
  const size_t mask = align - 1u;
  const size_t aligned = (upload_cursor_ + mask) & ~mask;
  if (aligned + bytes > kUploadSize) return false;
  out_offset = aligned;
  out_cpu = upload_ptrs_[frame_index_] + aligned;
  out_gpu = upload_bufs_[frame_index_]->GetGPUVirtualAddress() + aligned;
  upload_cursor_ = aligned + bytes;
  return true;
}

bool D3D12PreviewApp::CreatePipeline(std::string& err) {
  // Mesh root signature: b0 CBV + 4 SRV descriptor tables (t0..t3) + static sampler s0.
  D3D12_DESCRIPTOR_RANGE ranges[4]{};
  D3D12_ROOT_PARAMETER params[5]{};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
  params[0].Descriptor.ShaderRegister = 0;
  params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  for (uint32_t i = 0; i < 4u; ++i) {
    ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[i].NumDescriptors = 1;
    ranges[i].BaseShaderRegister = i;
    params[1u + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1u + i].DescriptorTable.NumDescriptorRanges = 1;
    params[1u + i].DescriptorTable.pDescriptorRanges = &ranges[i];
    params[1u + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  }
  D3D12_STATIC_SAMPLER_DESC samp{};
  samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
  samp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  samp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  samp.MaxAnisotropy = 4;
  samp.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
  samp.MaxLOD = D3D12_FLOAT32_MAX;
  samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  D3D12_ROOT_SIGNATURE_DESC rsd{};
  rsd.NumParameters = 5;
  rsd.pParameters = params;
  rsd.NumStaticSamplers = 1;
  rsd.pStaticSamplers = &samp;
  rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
  ComPtr<ID3DBlob> sig, serr;
  if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &serr))) {
    err = "SerializeRootSignature (mesh) failed";
    return false;
  }
  device_->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                               IID_PPV_ARGS(&mesh_rs_));

  if (!CompileHlsl(kMeshVsHlsl, "vs_5_0", mesh_vs_, err) ||
      !CompileHlsl(kMeshPsHlsl, "ps_5_0", mesh_ps_, err)) {
    return false;
  }

  // Line root signature & PSOs (grid + skeleton overlay).
  D3D12_ROOT_PARAMETER lp{};
  lp.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
  lp.Descriptor.ShaderRegister = 0;
  lp.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
  D3D12_ROOT_SIGNATURE_DESC lrsd{};
  lrsd.NumParameters = 1;
  lrsd.pParameters = &lp;
  lrsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
  sig.Reset(); serr.Reset();
  if (FAILED(D3D12SerializeRootSignature(&lrsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &serr))) {
    err = "SerializeRootSignature (line) failed";
    return false;
  }
  device_->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                               IID_PPV_ARGS(&line_rs_));

  ComPtr<ID3DBlob> lvs, lps;
  if (!CompileHlsl(kLineVsHlsl, "vs_5_0", lvs, err) ||
      !CompileHlsl(kLinePsHlsl, "ps_5_0", lps, err)) {
    return false;
  }
  D3D12_INPUT_ELEMENT_DESC llayout[2]{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
  };
  D3D12_GRAPHICS_PIPELINE_STATE_DESC lpso{};
  lpso.pRootSignature = line_rs_.Get();
  lpso.VS = {lvs->GetBufferPointer(), lvs->GetBufferSize()};
  lpso.PS = {lps->GetBufferPointer(), lps->GetBufferSize()};
  lpso.InputLayout = {llayout, 2};
  lpso.SampleMask = UINT_MAX;
  lpso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  lpso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  lpso.RasterizerState.DepthClipEnable = TRUE;
  lpso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  lpso.BlendState.RenderTarget[0].BlendEnable = TRUE;
  lpso.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
  lpso.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
  lpso.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
  lpso.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ZERO;
  lpso.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
  lpso.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
  lpso.DepthStencilState.DepthEnable = TRUE;
  lpso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
  lpso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
  lpso.NumRenderTargets = 1;
  lpso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
  lpso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
  lpso.SampleDesc.Count = 1;
  lpso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
  device_->CreateGraphicsPipelineState(&lpso, IID_PPV_ARGS(&line_pso_depth_));

  lpso.DepthStencilState.DepthEnable = FALSE;
  device_->CreateGraphicsPipelineState(&lpso, IID_PPV_ARGS(&line_pso_overlay_));
  return true;
}

ID3D12PipelineState* D3D12PreviewApp::GetMeshPso(const PsoKey& k) {
  if (auto it = mesh_psos_.find(k); it != mesh_psos_.end()) return it->second.Get();

  D3D12_INPUT_ELEMENT_DESC layout[6]{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(BakedVertex, pos),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(BakedVertex, norm),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(BakedVertex, tang),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(BakedVertex, uv0),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, offsetof(BakedVertex, bone_indices),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
      {"BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(BakedVertex, bone_weights),
       D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
  };
  D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
  pso.pRootSignature = mesh_rs_.Get();
  pso.VS = {mesh_vs_->GetBufferPointer(), mesh_vs_->GetBufferSize()};
  pso.PS = {mesh_ps_->GetBufferPointer(), mesh_ps_->GetBufferSize()};
  pso.InputLayout = {layout, 6};
  pso.SampleMask = UINT_MAX;
  pso.RasterizerState.FillMode = k.wireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
  pso.RasterizerState.CullMode =
      k.outline ? D3D12_CULL_MODE_FRONT
                : (k.double_sided || k.wireframe ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK);
  pso.RasterizerState.FrontCounterClockwise = TRUE;
  pso.RasterizerState.DepthClipEnable = TRUE;
  pso.DepthStencilState.DepthEnable = TRUE;
  pso.DepthStencilState.DepthWriteMask =
      (k.alpha_mode == 2 && !k.outline) ? D3D12_DEPTH_WRITE_MASK_ZERO : D3D12_DEPTH_WRITE_MASK_ALL;
  pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
  pso.NumRenderTargets = 1;
  pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
  pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
  pso.SampleDesc.Count = 1;
  pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  auto& rt = pso.BlendState.RenderTarget[0];
  rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  if (k.alpha_mode == 2 && !k.outline) {
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D12_BLEND_ZERO;
    rt.DestBlendAlpha = D3D12_BLEND_ONE;
    rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
  }
  ComPtr<ID3D12PipelineState> out;
  device_->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&out));
  ID3D12PipelineState* raw = out.Get();
  mesh_psos_.emplace(k, std::move(out));
  return raw;
}

bool D3D12PreviewApp::EnsurePreviewRt(uint32_t w, uint32_t h) {
  w = std::clamp(w, 64u, 4096u);
  h = std::clamp(h, 64u, 4096u);
  if (preview_rt_ && preview_w_ == w && preview_h_ == h) return true;
  WaitForGpu();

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
  rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
  D3D12_CLEAR_VALUE cv{};
  cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  cv.Color[0] = 0.08f; cv.Color[1] = 0.10f; cv.Color[2] = 0.14f; cv.Color[3] = 1.0f;

  ComPtr<ID3D12Resource> new_rt;
  if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                              D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv,
                                              IID_PPV_ARGS(&new_rt)))) {
    return false;
  }

  rd.Format = DXGI_FORMAT_D32_FLOAT;
  rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
  cv.Format = DXGI_FORMAT_D32_FLOAT;
  cv.DepthStencil.Depth = 1.0f;
  ComPtr<ID3D12Resource> new_ds;
  if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                              D3D12_RESOURCE_STATE_DEPTH_WRITE, &cv,
                                              IID_PPV_ARGS(&new_ds)))) {
    return false;
  }

  preview_rt_ = std::move(new_rt);
  preview_ds_ = std::move(new_ds);
  preview_w_ = w;
  preview_h_ = h;
  device_->CreateRenderTargetView(preview_rt_.Get(), nullptr, preview_rtv_);

  if (!preview_srv_.valid()) {
    AllocSrv(preview_srv_.cpu, preview_srv_.gpu);
    preview_srv_.index = 0;
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
  sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  sd.Texture2D.MipLevels = 1;
  device_->CreateShaderResourceView(preview_rt_.Get(), &sd, preview_srv_.cpu);
  device_->CreateDepthStencilView(preview_ds_.Get(), nullptr, preview_dsv_);
  return true;
}

void D3D12PreviewApp::FreeTex(GpuTex& t) {
  if (t.srv.valid()) {
    FreeSrv(t.srv.cpu);
    t.srv = {};
  }
  if (t.ui_srv.valid()) {
    FreeSrv(t.ui_srv.cpu);
    t.ui_srv = {};
  }
  t.res.Reset();
}

void D3D12PreviewApp::RetireResource(ComPtr<ID3D12Resource>& res) {
  if (res) {
    retired_res_[frame_index_].push_back(std::move(res));
    res.Reset();
  }
}

void D3D12PreviewApp::RetireTex(GpuTex& t) {
  if (t.srv.valid()) {
    retired_srvs_[frame_index_].push_back(t.srv.cpu);
    t.srv = {};
  }
  if (t.ui_srv.valid()) {
    retired_srvs_[frame_index_].push_back(t.ui_srv.cpu);
    t.ui_srv = {};
  }
  RetireResource(t.res);
}

void D3D12PreviewApp::DrainRetired(uint32_t slot) {
  if (slot >= kNumFrames) return;
  for (auto cpu : retired_srvs_[slot]) FreeSrv(cpu);
  retired_srvs_[slot].clear();
  retired_res_[slot].clear();
}

void D3D12PreviewApp::UploadTextureRgba(ID3D12GraphicsCommandList* cmd, const RgbaImage& img,
                                        bool is_srgb, bool flip_y, GpuTex& dst, bool is_normal,
                                        bool alpha_is_transparency, bool invert_alpha) {
  RetireTex(dst);
  if (img.width == 0u || img.height == 0u || img.pixels.empty() ||
      img.pixels.size() < static_cast<size_t>(img.width) * img.height * 4u) return;

  RgbaImage working{};
  const RgbaImage* use_img = &img;
  if (invert_alpha || alpha_is_transparency) {
    working = img;
    bool changed = false;
    if (invert_alpha) {
      for (size_t i = 3u; i < working.pixels.size(); i += 4u) {
        working.pixels[i] = static_cast<uint8_t>(255u - working.pixels[i]);
      }
      changed = true;
    }
    if (alpha_is_transparency && ApplyAlphaIsTransparency(working, is_srgb, is_normal)) {
      changed = true;
    }
    if (changed) use_img = &working;
  }

  // Cap preview upload size at 1024px so multiple 4K source textures never overflow the upload ring.
  // Full-resolution source images remain untouched in ProjectMaterial for export.
  constexpr uint32_t kPreviewMaxTexDim = 1024u;
  RgbaImage resized{};
  if (use_img->width > kPreviewMaxTexDim || use_img->height > kPreviewMaxTexDim) {
    const float sc = static_cast<float>(kPreviewMaxTexDim) /
                     static_cast<float>(std::max(use_img->width, use_img->height));
    const uint32_t nw = std::max(1u, static_cast<uint32_t>(std::lround(use_img->width * sc)));
    const uint32_t nh = std::max(1u, static_cast<uint32_t>(std::lround(use_img->height * sc)));
    resized = ResizeImage(*use_img, nw, nh, is_srgb, is_normal, alpha_is_transparency);
    use_img = &resized;
  }

  const DXGI_FORMAT srv_fmt = is_srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
  const DXGI_FORMAT res_fmt = is_srgb ? DXGI_FORMAT_R8G8B8A8_TYPELESS : DXGI_FORMAT_R8G8B8A8_UNORM;
  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
  rd.Width = use_img->width;
  rd.Height = use_img->height;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.Format = res_fmt;
  rd.SampleDesc.Count = 1;
  if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                              IID_PPV_ARGS(&dst.res)))) {
    return;
  }

  const size_t row_pitch = (static_cast<size_t>(use_img->width) * 4u + 255u) & ~255u;
  const size_t total = row_pitch * use_img->height;
  void* cpu = nullptr;
  D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
  size_t off = 0;
  if (!AllocUpload(total, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, cpu, gpu, off)) {
    dst.res.Reset();
    return;
  }
  auto* d = static_cast<uint8_t*>(cpu);
  for (uint32_t y = 0; y < use_img->height; ++y) {
    uint8_t* row = d + y * row_pitch;
    const uint8_t* src = use_img->pixels.data() + static_cast<size_t>(y) * use_img->width * 4u;
    std::memcpy(row, src, static_cast<size_t>(use_img->width) * 4u);
    if (flip_y) {
      for (uint32_t x = 0; x < use_img->width; ++x) row[x * 4u + 1u] = static_cast<uint8_t>(255u - row[x * 4u + 1u]);
    }
  }

  D3D12_TEXTURE_COPY_LOCATION dl{}, sl{};
  dl.pResource = dst.res.Get();
  dl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  sl.pResource = upload_bufs_[frame_index_].Get();
  sl.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  sl.PlacedFootprint.Offset = off;
  sl.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sl.PlacedFootprint.Footprint.Width = use_img->width;
  sl.PlacedFootprint.Footprint.Height = use_img->height;
  sl.PlacedFootprint.Footprint.Depth = 1;
  sl.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(row_pitch);
  cmd->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
  Barrier(cmd, dst.res.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

  if (AllocSrv(dst.srv.cpu, dst.srv.gpu)) {
    dst.srv.index = 0;
    D3D12_SHADER_RESOURCE_VIEW_DESC sd{};
    sd.Format = srv_fmt;
    sd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sd.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(dst.res.Get(), &sd, dst.srv.cpu);
  }
  if (is_srgb && AllocSrv(dst.ui_srv.cpu, dst.ui_srv.gpu)) {
    dst.ui_srv.index = 0;
    D3D12_SHADER_RESOURCE_VIEW_DESC usd{};
    usd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    usd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    usd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    usd.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(dst.res.Get(), &usd, dst.ui_srv.cpu);
  }
}

void D3D12PreviewApp::SetThumbnailImage(const RgbaImage& img) {
  pending_thumb_ = img;
  thumb_dirty_ = true;
  clear_thumb_ = false;
}

void D3D12PreviewApp::ClearThumbnailImage() {
  pending_thumb_.reset();
  thumb_dirty_ = false;
  clear_thumb_ = true;
}

bool D3D12PreviewApp::CapturePreviewRgba(RgbaImage& out_img, std::string& err) {
  if (!device_ || !queue_ || !preview_rt_ || preview_w_ == 0u || preview_h_ == 0u) {
    err = "viewport is not ready yet";
    return false;
  }
  WaitForGpu();

  const size_t row_pitch = (static_cast<size_t>(preview_w_) * 4u + 255u) & ~255u;
  const size_t total_bytes = row_pitch * preview_h_;

  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_READBACK;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  rd.Width = total_bytes;
  rd.Height = 1;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.SampleDesc.Count = 1;
  rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  ComPtr<ID3D12Resource> rb;
  if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                              D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                              IID_PPV_ARGS(&rb)))) {
    err = "failed creating readback buffer";
    return false;
  }

  ComPtr<ID3D12CommandAllocator> alloc;
  ComPtr<ID3D12GraphicsCommandList> cl;
  if (FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) ||
      FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr,
                                        IID_PPV_ARGS(&cl)))) {
    err = "failed creating readback command list";
    return false;
  }

  Barrier(cl.Get(), preview_rt_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
          D3D12_RESOURCE_STATE_COPY_SOURCE);
  D3D12_TEXTURE_COPY_LOCATION dl{}, sl{};
  dl.pResource = rb.Get();
  dl.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  dl.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  dl.PlacedFootprint.Footprint.Width = preview_w_;
  dl.PlacedFootprint.Footprint.Height = preview_h_;
  dl.PlacedFootprint.Footprint.Depth = 1;
  dl.PlacedFootprint.Footprint.RowPitch = static_cast<UINT>(row_pitch);
  sl.pResource = preview_rt_.Get();
  sl.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  cl->CopyTextureRegion(&dl, 0, 0, 0, &sl, nullptr);
  Barrier(cl.Get(), preview_rt_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  cl->Close();

  ID3D12CommandList* lists[1] = {cl.Get()};
  queue_->ExecuteCommandLists(1, lists);
  WaitForGpu();

  void* mapped = nullptr;
  D3D12_RANGE range{0, total_bytes};
  if (FAILED(rb->Map(0, &range, &mapped))) {
    err = "failed mapping readback buffer";
    return false;
  }
  out_img.width = preview_w_;
  out_img.height = preview_h_;
  out_img.pixels.resize(static_cast<size_t>(preview_w_) * preview_h_ * 4u);
  const auto* src = static_cast<const uint8_t*>(mapped);
  for (uint32_t y = 0; y < preview_h_; ++y) {
    std::memcpy(out_img.pixels.data() + static_cast<size_t>(y) * preview_w_ * 4u,
                src + static_cast<size_t>(y) * row_pitch,
                static_cast<size_t>(preview_w_) * 4u);
  }
  D3D12_RANGE wr{0, 0};
  rb->Unmap(0, &wr);
  return true;
}

void D3D12PreviewApp::SyncProjectAssets(ID3D12GraphicsCommandList* cmd, const AgentProject& proj) {
  if (clear_thumb_) {
    RetireTex(thumbnail_tex_);
    clear_thumb_ = false;
  } else if (thumb_dirty_ && pending_thumb_.has_value()) {
    // ImGui renders into a UNORM swapchain without sRGB re-encoding, so upload
    // already-sRGB thumbnail pixels as UNORM to avoid double gamma darkening.
    UploadTextureRgba(cmd, *pending_thumb_, false, false, thumbnail_tex_);
    pending_thumb_.reset();
    thumb_dirty_ = false;
  }
  if (!defs_ready_) {
    auto mk = [&](uint8_t r, uint8_t g, uint8_t b, uint8_t a, bool srgb, GpuTex& out) {
      RgbaImage img{};
      img.width = 4; img.height = 4;
      img.pixels.resize(4 * 4 * 4);
      for (size_t i = 0; i < img.pixels.size(); i += 4) {
        img.pixels[i + 0] = r; img.pixels[i + 1] = g; img.pixels[i + 2] = b; img.pixels[i + 3] = a;
      }
      UploadTextureRgba(cmd, img, srgb, false, out);
    };
    mk(255, 255, 255, 255, true, def_white_);
    mk(0, 0, 0, 255, false, def_black_);
    mk(128, 128, 255, 255, false, def_normal_);
    defs_ready_ = true;
  }

  if (!ref_ready_) {
    // Build stylized low-poly CHAMP1 54-bone scale reference mannequin (~1.83m tall, feet at y=0).
    std::vector<BakedVertex> rv;
    std::vector<uint32_t> ri;
    auto seg = [&](int b0, int b1, float w, float d, int owner) {
      AppendOrientedBox(rv, ri, kChamp1Bones[b0].model_pos, kChamp1Bones[b1].model_pos, w, d,
                        static_cast<uint16_t>(owner));
    };
    seg(1, 12, 0.145f, 0.105f, 1);    // Pelvis
    seg(12, 13, 0.140f, 0.105f, 12);  // Lower spine
    seg(13, 14, 0.165f, 0.120f, 13);  // Upper spine
    const float sh_top[3] = {0.0f, 1.49f, -0.02f};
    AppendOrientedBox(rv, ri, kChamp1Bones[14].model_pos, sh_top, 0.215f, 0.130f, 14);  // Chest/shoulders
    seg(33, 34, 0.055f, 0.055f, 33);  // Neck
    const float head_top[3] = {0.0f, 1.83f, -0.015f};
    AppendOrientedBox(rv, ri, kChamp1Bones[34].model_pos, head_top, 0.095f, 0.110f, 34);  // Head to 1.83m
    // Arms
    seg(15, 16, 0.055f, 0.055f, 15);
    seg(16, 17, 0.058f, 0.058f, 16);
    seg(17, 19, 0.048f, 0.048f, 17);
    seg(19, 26, 0.045f, 0.028f, 19);
    seg(35, 36, 0.055f, 0.055f, 35);
    seg(36, 37, 0.058f, 0.058f, 36);
    seg(37, 39, 0.048f, 0.048f, 37);
    seg(39, 47, 0.045f, 0.028f, 39);
    // Legs & feet
    seg(2, 3, 0.082f, 0.086f, 2);
    seg(3, 4, 0.062f, 0.066f, 3);
    seg(4, 5, 0.055f, 0.036f, 4);
    seg(7, 8, 0.082f, 0.086f, 7);
    seg(8, 9, 0.062f, 0.066f, 8);
    seg(9, 10, 0.055f, 0.036f, 9);

    const size_t vb_bytes = rv.size() * sizeof(BakedVertex);
    const size_t ib_bytes = ri.size() * sizeof(uint32_t);
    void* vcpu = nullptr; void* icpu = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS vgpu = 0, igpu = 0;
    size_t voff = 0, ioff = 0;
    if (CreateDefaultBuf(device_.Get(), vb_bytes, ref_agent_mesh_.vb) &&
        CreateDefaultBuf(device_.Get(), ib_bytes, ref_agent_mesh_.ib) &&
        AllocUpload(vb_bytes, 16u, vcpu, vgpu, voff) &&
        AllocUpload(ib_bytes, 16u, icpu, igpu, ioff)) {
      std::memcpy(vcpu, rv.data(), vb_bytes);
      std::memcpy(icpu, ri.data(), ib_bytes);
      cmd->CopyBufferRegion(ref_agent_mesh_.vb.Get(), 0, upload_bufs_[frame_index_].Get(), voff, vb_bytes);
      cmd->CopyBufferRegion(ref_agent_mesh_.ib.Get(), 0, upload_bufs_[frame_index_].Get(), ioff, ib_bytes);
      Barrier(cmd, ref_agent_mesh_.vb.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
              D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
      Barrier(cmd, ref_agent_mesh_.ib.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
              D3D12_RESOURCE_STATE_INDEX_BUFFER);
      ref_agent_mesh_.vbv = {ref_agent_mesh_.vb->GetGPUVirtualAddress(), static_cast<UINT>(vb_bytes),
                             static_cast<UINT>(sizeof(BakedVertex))};
      ref_agent_mesh_.ibv = {ref_agent_mesh_.ib->GetGPUVirtualAddress(), static_cast<UINT>(ib_bytes),
                             DXGI_FORMAT_R32_UINT};
      ref_agent_mesh_.morphed_cpu.resize(ri.size());  // reuse size field to hold index count
      ref_agent_mesh_.ready = true;
    }

    // Create translucent ghost PSO (no depth write) + beside PSO (with depth write).
    D3D12_INPUT_ELEMENT_DESC layout[6]{
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(BakedVertex, pos), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(BakedVertex, norm), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(BakedVertex, tang), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(BakedVertex, uv0), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, offsetof(BakedVertex, bone_indices), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(BakedVertex, bone_weights), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = mesh_rs_.Get();
    pso.VS = {mesh_vs_->GetBufferPointer(), mesh_vs_->GetBufferSize()};
    pso.PS = {mesh_ps_->GetBufferPointer(), mesh_ps_->GetBufferSize()};
    pso.InputLayout = {layout, 6};
    pso.SampleMask = UINT_MAX;
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    pso.RasterizerState.FrontCounterClockwise = FALSE;  // our oriented box winding is CW outward
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.DepthStencilState.DepthEnable = TRUE;
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    pso.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    pso.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    pso.SampleDesc.Count = 1;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    auto& rt = pso.BlendState.RenderTarget[0];
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    device_->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&ref_pso_overlay_));
    pso.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    device_->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&ref_pso_beside_));
    ref_ready_ = ref_agent_mesh_.ready && ref_pso_overlay_ && ref_pso_beside_;
  }

  if (textures_dirty_) {
    for (auto& ms : gpu_mats_) {
      RetireTex(ms.albedo);
      RetireTex(ms.normal);
      RetireTex(ms.mask);
      RetireTex(ms.emissive);
    }
    gpu_mats_.clear();
    gpu_mats_.resize(proj.materials.size());
    for (size_t i = 0; i < proj.materials.size(); ++i) {
      const auto& pm = proj.materials[i];
      if (!pm.albedo_img.pixels.empty()) {
        UploadTextureRgba(cmd, pm.albedo_img, true, false, gpu_mats_[i].albedo, false,
                          pm.alpha_is_transparency, pm.invert_alpha);
      } else {
        RgbaImage solid{};
        solid.width = 4; solid.height = 4;
        solid.pixels.resize(64);
        for (size_t p = 0; p < 64; p += 4) {
          solid.pixels[p + 0] = static_cast<uint8_t>(std::clamp<int>(std::lround(pm.fallback_color[0] * 255.0f), 0, 255));
          solid.pixels[p + 1] = static_cast<uint8_t>(std::clamp<int>(std::lround(pm.fallback_color[1] * 255.0f), 0, 255));
          solid.pixels[p + 2] = static_cast<uint8_t>(std::clamp<int>(std::lround(pm.fallback_color[2] * 255.0f), 0, 255));
          solid.pixels[p + 3] = 255;
        }
        UploadTextureRgba(cmd, solid, true, false, gpu_mats_[i].albedo);
      }
      if (!pm.normal_img.pixels.empty()) {
        UploadTextureRgba(cmd, pm.normal_img, false, pm.flip_normal_y, gpu_mats_[i].normal, true);
      }
      if (!pm.mask_img.pixels.empty()) {
        UploadTextureRgba(cmd, pm.mask_img, false, false, gpu_mats_[i].mask);
      }
      if (!pm.emissive_img.pixels.empty()) {
        UploadTextureRgba(cmd, pm.emissive_img, true, false, gpu_mats_[i].emissive);
      }
    }
    textures_dirty_ = false;
  }

  if (meshes_dirty_) {
    for (auto& src_meshes : gpu_meshes_) {
      for (auto& gm : src_meshes) {
        RetireResource(gm.vb);
        RetireResource(gm.ib);
      }
    }
    gpu_meshes_.clear();
    gpu_meshes_.resize(proj.sources.size());
    for (size_t si = 0; si < proj.sources.size(); ++si) {
      const auto& src = proj.sources[si];
      gpu_meshes_[si].resize(src.data.meshes.size());
      for (size_t mi = 0; mi < src.data.meshes.size(); ++mi) {
        const auto& rm = src.data.meshes[mi];
        const auto& bm = src.baked_meshes[mi];
        auto& gm = gpu_meshes_[si][mi];
        if (bm.verts.empty() || rm.indices.empty()) continue;

        const size_t vb_bytes = bm.verts.size() * sizeof(BakedVertex);
        const size_t ib_bytes = rm.indices.size() * sizeof(uint32_t);
        if (!CreateDefaultBuf(device_.Get(), vb_bytes, gm.vb) ||
            !CreateDefaultBuf(device_.Get(), ib_bytes, gm.ib)) {
          continue;
        }
        void* vcpu = nullptr; void* icpu = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS vgpu = 0, igpu = 0;
        size_t voff = 0, ioff = 0;
        if (!AllocUpload(vb_bytes, 16u, vcpu, vgpu, voff) ||
            !AllocUpload(ib_bytes, 16u, icpu, igpu, ioff)) {
          gm.vb.Reset();
          gm.ib.Reset();
          continue;
        }
        std::memcpy(vcpu, bm.verts.data(), vb_bytes);
        std::memcpy(icpu, rm.indices.data(), ib_bytes);
        cmd->CopyBufferRegion(gm.vb.Get(), 0, upload_bufs_[frame_index_].Get(), voff, vb_bytes);
        cmd->CopyBufferRegion(gm.ib.Get(), 0, upload_bufs_[frame_index_].Get(), ioff, ib_bytes);
        Barrier(cmd, gm.vb.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        Barrier(cmd, gm.ib.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_INDEX_BUFFER);
        gm.vbv = {gm.vb->GetGPUVirtualAddress(), static_cast<UINT>(vb_bytes),
                  static_cast<UINT>(sizeof(BakedVertex))};
        gm.ibv = {gm.ib->GetGPUVirtualAddress(), static_cast<UINT>(ib_bytes), DXGI_FORMAT_R32_UINT};
        gm.ready = true;
      }
    }
    meshes_dirty_ = false;
  }
}

void D3D12PreviewApp::DrawLineList(ID3D12GraphicsCommandList* cmd, const float view_proj[16],
                                   const float* verts_xyz_rgba, uint32_t vertex_count,
                                   bool depth_test) {
  if (vertex_count < 2u) return;
  const size_t vb_bytes = static_cast<size_t>(vertex_count) * 7u * sizeof(float);
  void* vcpu = nullptr; void* cbcpu = nullptr;
  D3D12_GPU_VIRTUAL_ADDRESS vgpu = 0, cbgpu = 0;
  size_t voff = 0, cboff = 0;
  if (!AllocUpload(vb_bytes, 16u, vcpu, vgpu, voff) ||
      !AllocUpload(sizeof(LineCB), 256u, cbcpu, cbgpu, cboff)) {
    return;
  }
  std::memcpy(vcpu, verts_xyz_rgba, vb_bytes);
  LineCB cb{};
  std::memcpy(cb.view_proj, view_proj, sizeof(cb.view_proj));
  std::memcpy(cbcpu, &cb, sizeof(cb));

  cmd->SetGraphicsRootSignature(line_rs_.Get());
  cmd->SetPipelineState(depth_test ? line_pso_depth_.Get() : line_pso_overlay_.Get());
  cmd->SetGraphicsRootConstantBufferView(0, cbgpu);
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
  D3D12_VERTEX_BUFFER_VIEW vbv{vgpu, static_cast<UINT>(vb_bytes), 7u * sizeof(float)};
  cmd->IASetVertexBuffers(0, 1, &vbv);
  cmd->DrawInstanced(vertex_count, 1, 0, 0);
}

void D3D12PreviewApp::BeginFrame() {
  const uint64_t wait_val = fence_vals_[frame_index_];
  if (fence_->GetCompletedValue() < wait_val) {
    fence_->SetEventOnCompletion(wait_val, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
  }
  allocators_[frame_index_]->Reset();
  DrainRetired(frame_index_);
  cmd_list_->Reset(allocators_[frame_index_].Get(), nullptr);
  ResetUploadRing();
}

D3D12_GPU_DESCRIPTOR_HANDLE D3D12PreviewApp::RenderPreview(const AgentProject& proj,
                                                           const PreviewOptions& opts,
                                                           const PreviewCamera& cam,
                                                           uint32_t vp_w, uint32_t vp_h,
                                                           float time_sec, float dt_sec) {
  EnsurePreviewRt(vp_w, vp_h);
  ID3D12GraphicsCommandList* cmd = cmd_list_.Get();
  ID3D12DescriptorHeap* heaps[1] = {srv_heap_.Get()};
  cmd->SetDescriptorHeaps(1, heaps);

  SyncProjectAssets(cmd, proj);

  Barrier(cmd, preview_rt_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
          D3D12_RESOURCE_STATE_RENDER_TARGET);
  const float clear_col[4] = {opts.bg_color[0], opts.bg_color[1], opts.bg_color[2], 1.0f};
  cmd->ClearRenderTargetView(preview_rtv_, clear_col, 0, nullptr);
  cmd->ClearDepthStencilView(preview_dsv_, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
  cmd->OMSetRenderTargets(1, &preview_rtv_, FALSE, &preview_dsv_);

  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(preview_w_), static_cast<float>(preview_h_), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(preview_w_), static_cast<LONG>(preview_h_)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);

  float view_proj[16]{};
  BuildViewProjRowMajor(cam, static_cast<float>(preview_w_) / static_cast<float>(preview_h_), view_proj);

  // 1. Floor grid
  if (opts.show_grid) {
    std::vector<float> lines;
    auto push_line = [&](float x0, float y0, float z0, float x1, float y1, float z1,
                         float r, float g, float b, float a) {
      float v[14] = {x0, y0, z0, r, g, b, a, x1, y1, z1, r, g, b, a};
      lines.insert(lines.end(), v, v + 14);
    };
    for (int i = -4; i <= 4; ++i) {
      const float p = static_cast<float>(i) * 0.5f;
      if (i == 0) {
        push_line(p, 0.0f, -2.0f, p, 0.0f, 2.0f, 0.25f, 0.45f, 0.85f, 0.7f);  // Z axis
        push_line(-2.0f, 0.0f, p, 2.0f, 0.0f, p, 0.85f, 0.30f, 0.30f, 0.7f);  // X axis
      } else {
        push_line(p, 0.0f, -2.0f, p, 0.0f, 2.0f, 0.22f, 0.26f, 0.34f, 0.45f);
        push_line(-2.0f, 0.0f, p, 2.0f, 0.0f, p, 0.22f, 0.26f, 0.34f, 0.45f);
      }
    }
    DrawLineList(cmd, view_proj, lines.data(), static_cast<uint32_t>(lines.size() / 7u), true);
  }

  // 2. Compute live preview pose palette & joint positions (keeping raw CHAMP1 palette for ref mannequin).
  float bone_pal[kChamp1BoneCount * 12]{};
  float joint_pos[kChamp1BoneCount * 3]{};
  if (opts.pose != PreviewPose::kGameAnim || !opts.game_anims ||
      !opts.game_anims->EvaluateClip(opts.game_anim_index, time_sec, bone_pal, joint_pos)) {
    ComputePreviewBonePalette(opts.pose == PreviewPose::kGameAnim ? PreviewPose::kAPose : opts.pose,
                              time_sec, bone_pal, joint_pos);
  }
  const int tier = std::clamp(opts.active_tier, 0, 4);
  const auto& lvl_parts = proj.levels[tier].parts;
  float avatar_pal[kMaxTotalBones * 12]{};
  for (uint32_t bi = 0u; bi < kMaxTotalBones; ++bi) {
    float* dst = avatar_pal + bi * 12u;
    dst[0] = 1.0f; dst[5] = 1.0f; dst[10] = 1.0f;
  }
  float avatar_joint_pos[kChamp1BoneCount * 3]{};
  std::memcpy(avatar_pal, bone_pal, sizeof(bone_pal));
  std::memcpy(avatar_joint_pos, joint_pos, sizeof(avatar_joint_pos));
  const FbxSourceEntry* active_src = nullptr;
  for (const auto& part : lvl_parts) {
    if (part.source_idx >= 0 && part.source_idx < static_cast<int>(proj.sources.size())) {
      active_src = &proj.sources[part.source_idx];
      break;
    }
  }
  if (proj.preserve_proportions && active_src && active_src->has_baked_joints) {
    RetargetPaletteToAvatarRest(bone_pal, active_src->baked_joint_pos,
                                avatar_pal, avatar_joint_pos);
  }
  std::vector<float> bendy_anchors, bendy_tips;
  if (active_src && !active_src->bendy_bones.empty()) {
    StepBendyBones(proj.bendy_profiles, active_src->bendy_bones, bendy_sim_,
                   opts.bendy_sim_enabled ? dt_sec : 0.0f,
                   avatar_joint_pos, avatar_pal, &bendy_anchors, &bendy_tips,
                   (proj.preserve_proportions && active_src->has_baked_joints)
                       ? active_src->baked_joint_pos
                       : nullptr);
  }

  // 3. Draw active level meshes
  cmd->SetGraphicsRootSignature(mesh_rs_.Get());
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  const float cam_cp = std::cos(cam.pitch_rad);
  const float cam_sp = std::sin(cam.pitch_rad);
  const float cam_cy = std::cos(cam.yaw_rad);
  const float cam_sy = std::sin(cam.yaw_rad);
  const float cam_eye[3] = {
      cam.target[0] + cam.distance * cam_cp * cam_sy,
      cam.target[1] + cam.distance * cam_sp,
      cam.target[2] + cam.distance * cam_cp * cam_cy,
  };

  // Pre-build active vertex buffer views once per part (handles live morph preview without triple uploads).
  std::vector<D3D12_VERTEX_BUFFER_VIEW> part_vbvs(lvl_parts.size());
  for (size_t pi = 0; pi < lvl_parts.size(); ++pi) {
    const auto& part = lvl_parts[pi];
    if (!part.visible) continue;
    if (part.source_idx < 0 || part.source_idx >= static_cast<int>(proj.sources.size()) ||
        part.source_idx >= static_cast<int>(gpu_meshes_.size())) continue;
    const auto& src = proj.sources[part.source_idx];
    if (part.mesh_idx < 0 || part.mesh_idx >= static_cast<int>(src.data.meshes.size()) ||
        part.mesh_idx >= static_cast<int>(gpu_meshes_[part.source_idx].size())) continue;
    const auto& bm = src.baked_meshes[part.mesh_idx];
    auto& gm = gpu_meshes_[part.source_idx][part.mesh_idx];
    if (!gm.ready) continue;

    D3D12_VERTEX_BUFFER_VIEW active_vbv = gm.vbv;
    bool any_morph_w = false;
    std::vector<float> active_weights(bm.morphs.size(), 0.0f);
    for (size_t ti = 0; ti < bm.morphs.size(); ++ti) {
      float w = 0.0f;
      if (opts.override_morphs) {
        const uint64_t key = (static_cast<uint64_t>(part.source_idx) << 32) |
                             (static_cast<uint64_t>(part.mesh_idx) << 16) |
                             static_cast<uint64_t>(bm.morphs[ti].target_id);
        if (auto it = opts.morph_overrides.find(key); it != opts.morph_overrides.end()) {
          w = it->second;
        }
      } else {
        for (const auto& mw : part.morph_weights) {
          if (mw.target_id == bm.morphs[ti].target_id) {
            w = mw.weight;
            break;
          }
        }
      }
      active_weights[ti] = std::clamp(w, 0.0f, 1.0f);
      if (active_weights[ti] > 1e-4f) any_morph_w = true;
    }

    if (any_morph_w) {
      gm.morphed_cpu = bm.verts;
      for (size_t ti = 0; ti < bm.morphs.size(); ++ti) {
        const float w = active_weights[ti];
        if (w <= 1e-4f) continue;
        for (const auto& dl : bm.morphs[ti].deltas) {
          if (dl.vertex_index >= gm.morphed_cpu.size()) continue;
          auto& v = gm.morphed_cpu[dl.vertex_index];
          v.pos[0] += w * dl.dpos[0];
          v.pos[1] += w * dl.dpos[1];
          v.pos[2] += w * dl.dpos[2];
          v.norm[0] += w * dl.dnorm[0];
          v.norm[1] += w * dl.dnorm[1];
          v.norm[2] += w * dl.dnorm[2];
        }
      }
      for (auto& v : gm.morphed_cpu) Norm3(v.norm);
      const size_t vb_bytes = gm.morphed_cpu.size() * sizeof(BakedVertex);
      void* vcpu = nullptr;
      D3D12_GPU_VIRTUAL_ADDRESS vgpu = 0;
      size_t voff = 0;
      if (AllocUpload(vb_bytes, 16u, vcpu, vgpu, voff)) {
        std::memcpy(vcpu, gm.morphed_cpu.data(), vb_bytes);
        active_vbv = {vgpu, static_cast<UINT>(vb_bytes), static_cast<UINT>(sizeof(BakedVertex))};
      }
    }
    part_vbvs[pi] = active_vbv;
  }

  // Three passes: 0=opaque/cutout, 1=toon outlines, 2=transparent (depth write disabled).
  for (int dp = 0; dp < 3; ++dp) {
    if (dp == 1 && opts.wireframe) continue;
    for (size_t pi = 0; pi < lvl_parts.size(); ++pi) {
      const auto& part = lvl_parts[pi];
      if (!part.visible) continue;
      if (part.source_idx < 0 || part.source_idx >= static_cast<int>(proj.sources.size()) ||
          part.source_idx >= static_cast<int>(gpu_meshes_.size())) continue;
      const auto& src = proj.sources[part.source_idx];
      if (part.mesh_idx < 0 || part.mesh_idx >= static_cast<int>(src.data.meshes.size()) ||
          part.mesh_idx >= static_cast<int>(gpu_meshes_[part.source_idx].size())) continue;
      const auto& rm = src.data.meshes[part.mesh_idx];
      const auto& bm = src.baked_meshes[part.mesh_idx];
      auto& gm = gpu_meshes_[part.source_idx][part.mesh_idx];
      if (!gm.ready) continue;

      cmd->IASetVertexBuffers(0, 1, &part_vbvs[pi]);
      cmd->IASetIndexBuffer(&gm.ibv);

      for (size_t si = 0; si < rm.submeshes.size(); ++si) {
        const auto& sm = rm.submeshes[si];
        if (sm.index_count == 0u) continue;
        const int32_t gmat = bm.submesh_global_mat[si];
        if (gmat < 0 || gmat >= static_cast<int32_t>(proj.materials.size()) ||
            gmat >= static_cast<int32_t>(gpu_mats_.size())) continue;
        const auto& pm = proj.materials[gmat];
        const auto& gm_tex = gpu_mats_[gmat];
        const bool is_blend = (pm.alpha_mode == 2);
        const bool is_outline =
            (pm.shading_mode == 1 && pm.outline_enable && pm.outline_width > 1e-5f && !is_blend);
        if (dp == 0 && is_blend) continue;
        if (dp == 1 && !is_outline) continue;
        if (dp == 2 && !is_blend) continue;
        const bool draw_outline = (dp == 1);

        PsoKey pk{static_cast<uint8_t>(draw_outline ? 0 : pm.alpha_mode),
                  static_cast<uint8_t>(!draw_outline && pm.double_sided ? 1 : 0),
                  static_cast<uint8_t>(opts.wireframe ? 1 : 0),
                  static_cast<uint8_t>(draw_outline ? 1 : 0)};
        ID3D12PipelineState* pso = GetMeshPso(pk);
        if (!pso) continue;
        cmd->SetPipelineState(pso);

        void* cbcpu = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS cbgpu = 0;
        size_t cboff = 0;
        if (!AllocUpload(sizeof(MeshCB), 256u, cbcpu, cbgpu, cboff)) continue;
        MeshCB cb{};
        std::memcpy(cb.view_proj, view_proj, sizeof(cb.view_proj));
        std::memcpy(cb.bone_rows, avatar_pal, sizeof(avatar_pal));
        cb.tint_color[0] = std::pow(opts.tint_rgb[0], 2.2f);
        cb.tint_color[1] = std::pow(opts.tint_rgb[1], 2.2f);
        cb.tint_color[2] = std::pow(opts.tint_rgb[2], 2.2f);
        cb.tint_color[3] = 1.0f;
        cb.params[0] = static_cast<float>(pm.tint_policy);
        cb.params[1] = pm.emissive_intensity;
        cb.params[2] = pm.alpha_cutoff;
        cb.params[3] = gm_tex.normal.srv.valid() ? 1.0f : 0.0f;
        cb.params2[0] = static_cast<float>(pm.alpha_mode);
        cb.params2[1] = gm_tex.emissive.srv.valid() ? 1.0f : 0.0f;
        cb.params2[2] = gm_tex.mask.srv.valid() ? 1.0f : 0.0f;
        cb.params2[3] = opts.wireframe ? 1.0f : 0.0f;
        cb.cam_pos[0] = cam_eye[0];
        cb.cam_pos[1] = cam_eye[1];
        cb.cam_pos[2] = cam_eye[2];
        cb.cam_pos[3] = static_cast<float>(pm.shading_mode);
        cb.toon_params[0] = pm.shadow_threshold;
        cb.toon_params[1] = pm.shadow_softness;
        cb.toon_params[2] = pm.rim_strength;
        cb.toon_params[3] = pm.rim_power;
        cb.toon_shadow[0] = std::pow(std::max(pm.shadow_color[0], 0.0f), 2.2f);
        cb.toon_shadow[1] = std::pow(std::max(pm.shadow_color[1], 0.0f), 2.2f);
        cb.toon_shadow[2] = std::pow(std::max(pm.shadow_color[2], 0.0f), 2.2f);
        cb.toon_shadow[3] = pm.alpha_scale;
        cb.toon_rim[0] = std::pow(std::max(pm.rim_color[0], 0.0f), 2.2f);
        cb.toon_rim[1] = std::pow(std::max(pm.rim_color[1], 0.0f), 2.2f);
        cb.toon_rim[2] = std::pow(std::max(pm.rim_color[2], 0.0f), 2.2f);
        cb.toon_spec[0] = pm.spec_strength;
        cb.toon_spec[1] = pm.spec_smoothness;
        cb.toon_spec[2] = draw_outline ? 1.0f : 0.0f;
        cb.toon_spec[3] = pm.outline_width;
        cb.outline_color[0] = std::pow(std::max(pm.outline_color[0], 0.0f), 2.2f);
        cb.outline_color[1] = std::pow(std::max(pm.outline_color[1], 0.0f), 2.2f);
        cb.outline_color[2] = std::pow(std::max(pm.outline_color[2], 0.0f), 2.2f);
        cb.outline_color[3] = pm.emissive_tint_with_agent ? 1.0f : 0.0f;
        std::memcpy(cbcpu, &cb, sizeof(cb));

        cmd->SetGraphicsRootConstantBufferView(0, cbgpu);
        cmd->SetGraphicsRootDescriptorTable(1, gm_tex.albedo.srv.valid() ? gm_tex.albedo.srv.gpu : def_white_.srv.gpu);
        cmd->SetGraphicsRootDescriptorTable(2, gm_tex.normal.srv.valid() ? gm_tex.normal.srv.gpu : def_normal_.srv.gpu);
        cmd->SetGraphicsRootDescriptorTable(3, gm_tex.mask.srv.valid() ? gm_tex.mask.srv.gpu : def_black_.srv.gpu);
        cmd->SetGraphicsRootDescriptorTable(4, gm_tex.emissive.srv.valid() ? gm_tex.emissive.srv.gpu : def_black_.srv.gpu);
        cmd->DrawIndexedInstanced(sm.index_count, 1, sm.index_start, 0, 0);
      }
    }
  }

  // 3b. Optional default CHAMP1 scale reference mannequin (1.83m, lockstep pose).
  if (opts.ref_agent_mode != 0 && ref_agent_mesh_.ready) {
    const bool beside = (opts.ref_agent_mode == 2);
    ID3D12PipelineState* rpso = beside ? ref_pso_beside_.Get() : ref_pso_overlay_.Get();
    if (rpso) {
      float ref_pal[kChamp1BoneCount * 12]{};
      std::memcpy(ref_pal, bone_pal, sizeof(ref_pal));
      const float ox = beside ? -0.95f : 0.0f;
      if (ox != 0.0f) {
        for (uint32_t bi = 0; bi < kChamp1BoneCount; ++bi) ref_pal[bi * 12u + 3u] += ox;
      }
      void* cbcpu = nullptr;
      D3D12_GPU_VIRTUAL_ADDRESS cbgpu = 0;
      size_t cboff = 0;
      if (AllocUpload(sizeof(MeshCB), 256u, cbcpu, cbgpu, cboff)) {
        MeshCB cb{};
        std::memcpy(cb.view_proj, view_proj, sizeof(cb.view_proj));
        std::memcpy(cb.bone_rows, ref_pal, sizeof(ref_pal));
        cb.tint_color[0] = 0.25f;
        cb.tint_color[1] = 0.72f;
        cb.tint_color[2] = 1.0f;
        cb.tint_color[3] = beside ? 0.62f : 0.28f;
        cb.params[0] = 3.0f;  // Override tint color
        cb.params[1] = 0.0f;
        cb.params[2] = 0.5f;
        cb.params[3] = 0.0f;
        std::memcpy(cbcpu, &cb, sizeof(cb));
        cmd->SetPipelineState(rpso);
        cmd->IASetVertexBuffers(0, 1, &ref_agent_mesh_.vbv);
        cmd->IASetIndexBuffer(&ref_agent_mesh_.ibv);
        cmd->SetGraphicsRootConstantBufferView(0, cbgpu);
        cmd->SetGraphicsRootDescriptorTable(1, def_white_.srv.gpu);
        cmd->SetGraphicsRootDescriptorTable(2, def_normal_.srv.gpu);
        cmd->SetGraphicsRootDescriptorTable(3, def_black_.srv.gpu);
        cmd->SetGraphicsRootDescriptorTable(4, def_black_.srv.gpu);
        cmd->DrawIndexedInstanced(static_cast<UINT>(ref_agent_mesh_.morphed_cpu.size()), 1, 0, 0, 0);
      }
      // Subtle 1.83m reference height line.
      const float x0 = beside ? (ox - 0.35f) : -0.45f;
      const float x1 = beside ? (ox + 0.35f) : 0.45f;
      const float hline[28] = {
          x0, 1.83f, 0.0f, 0.35f, 0.85f, 1.0f, 0.80f,
          x1, 1.83f, 0.0f, 0.35f, 0.85f, 1.0f, 0.80f,
          x0, 0.00f, 0.0f, 0.35f, 0.85f, 1.0f, 0.55f,
          x1, 0.00f, 0.0f, 0.35f, 0.85f, 1.0f, 0.55f,
      };
      DrawLineList(cmd, view_proj, hline, 4u, true);
    }
  }

  // 4. CHAMP1 54-bone skeleton overlay (+ optional selected bone highlight)
  if (opts.show_skeleton ||
      (opts.highlight_champ1_bone >= 0 &&
       opts.highlight_champ1_bone < static_cast<int>(kChamp1BoneCount))) {
    std::vector<float> blines;
    auto push_seg = [&](const float a[3], const float b[3], float r, float g, float bl, float al) {
      float v[14] = {a[0], a[1], a[2], r, g, bl, al, b[0], b[1], b[2], r, g, bl, al};
      blines.insert(blines.end(), v, v + 14);
    };
    if (opts.show_skeleton) {
      for (uint32_t i = 0; i < kChamp1BoneCount; ++i) {
        const int32_t p = kChamp1Bones[i].parent;
        const float* jp = avatar_joint_pos + i * 3;
        if (p >= 0) {
          const bool is_prop = (i == 40u);
          push_seg(avatar_joint_pos + p * 3, jp, is_prop ? 1.0f : 0.25f, is_prop ? 0.85f : 0.90f,
                   is_prop ? 0.2f : 1.0f, 0.95f);
        }
        const float d = 0.012f;
        const float px[3] = {jp[0] - d, jp[1], jp[2]}, px2[3] = {jp[0] + d, jp[1], jp[2]};
        const float py[3] = {jp[0], jp[1] - d, jp[2]}, py2[3] = {jp[0], jp[1] + d, jp[2]};
        push_seg(px, px2, 1.0f, 0.95f, 0.45f, 0.9f);
        push_seg(py, py2, 1.0f, 0.95f, 0.45f, 0.9f);
      }
    }
    if (opts.highlight_champ1_bone >= 0 &&
        opts.highlight_champ1_bone < static_cast<int>(kChamp1BoneCount)) {
      const uint32_t hi = static_cast<uint32_t>(opts.highlight_champ1_bone);
      const float* jp = avatar_joint_pos + hi * 3;
      const int32_t p = kChamp1Bones[hi].parent;
      if (p >= 0) {
        const float* pp = avatar_joint_pos + p * 3;
        for (int k = -1; k <= 1; ++k) {
          const float o = static_cast<float>(k) * 0.004f;
          const float a[3] = {pp[0] + o, pp[1], pp[2]};
          const float b[3] = {jp[0] + o, jp[1], jp[2]};
          push_seg(a, b, 1.0f, 0.82f, 0.12f, 1.0f);
        }
      }
      const float d = 0.036f;
      const float px[3] = {jp[0] - d, jp[1], jp[2]}, px2[3] = {jp[0] + d, jp[1], jp[2]};
      const float py[3] = {jp[0], jp[1] - d, jp[2]}, py2[3] = {jp[0], jp[1] + d, jp[2]};
      const float pz[3] = {jp[0], jp[1], jp[2] - d}, pz2[3] = {jp[0], jp[1], jp[2] + d};
      push_seg(px, px2, 1.0f, 0.90f, 0.15f, 1.0f);
      push_seg(py, py2, 1.0f, 0.90f, 0.15f, 1.0f);
      push_seg(pz, pz2, 1.0f, 0.90f, 0.15f, 1.0f);
    }
    DrawLineList(cmd, view_proj, blines.data(), static_cast<uint32_t>(blines.size() / 7u), false);
  }

  // 4b. Bendy Bone live chains overlay (when on Bendy tab or toggled on).
  if (opts.show_bendy_bones && active_src && !active_src->bendy_bones.empty() &&
      bendy_anchors.size() == active_src->bendy_bones.size() * 3u &&
      bendy_tips.size() == active_src->bendy_bones.size() * 3u) {
    std::vector<float> lines;
    auto push_seg = [&](const float a[3], const float b[3], float r, float g, float bl, float al) {
      float v[14] = {a[0], a[1], a[2], r, g, bl, al, b[0], b[1], b[2], r, g, bl, al};
      lines.insert(lines.end(), v, v + 14);
    };
    for (size_t i = 0; i < active_src->bendy_bones.size(); ++i) {
      const auto& eb = active_src->bendy_bones[i];
      const bool sel = (eb.profile_idx == opts.selected_bendy_profile);
      const float* a = bendy_anchors.data() + i * 3u;
      const float* b = bendy_tips.data() + i * 3u;
      const float cr = sel ? 1.0f : 0.72f;
      const float cg = sel ? 0.28f : 0.20f;
      const float cb = sel ? 0.92f : 0.65f;
      push_seg(a, b, cr, cg, cb, sel ? 1.0f : 0.75f);
      const float d = eb.is_root ? (sel ? 0.024f : 0.016f) : (sel ? 0.012f : 0.008f);
      const float rr = eb.is_root ? 1.0f : cr;
      const float rg = eb.is_root ? 0.75f : cg;
      const float rb = eb.is_root ? 0.15f : cb;
      const float px[3] = {a[0] - d, a[1], a[2]}, px2[3] = {a[0] + d, a[1], a[2]};
      const float py[3] = {a[0], a[1] - d, a[2]}, py2[3] = {a[0], a[1] + d, a[2]};
      const float pz[3] = {a[0], a[1], a[2] - d}, pz2[3] = {a[0], a[1], a[2] + d};
      push_seg(px, px2, rr, rg, rb, 0.95f);
      push_seg(py, py2, rr, rg, rb, 0.95f);
      push_seg(pz, pz2, rr, rg, rb, 0.95f);
    }
    if (!lines.empty()) {
      DrawLineList(cmd, view_proj, lines.data(), static_cast<uint32_t>(lines.size() / 7u), false);
    }
  }

  Barrier(cmd, preview_rt_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
          D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  return preview_srv_.gpu;
}

void D3D12PreviewApp::EndFrameAndPresent(ID3D12GraphicsCommandList* cmd) {
  Barrier(cmd, backbuffers_[frame_index_].Get(), D3D12_RESOURCE_STATE_PRESENT,
          D3D12_RESOURCE_STATE_RENDER_TARGET);
  const float bg[4] = {0.086f, 0.090f, 0.122f, 1.0f};
  cmd->ClearRenderTargetView(bb_rtvs_[frame_index_], bg, 0, nullptr);
  cmd->OMSetRenderTargets(1, &bb_rtvs_[frame_index_], FALSE, nullptr);
  ID3D12DescriptorHeap* heaps[1] = {srv_heap_.Get()};
  cmd->SetDescriptorHeaps(1, heaps);
  // Caller renders ImGui draw data, then calls PresentFrame().
  (void)cmd;
}

void D3D12PreviewApp::PresentFrame() {
  ID3D12GraphicsCommandList* cmd = cmd_list_.Get();
  Barrier(cmd, backbuffers_[frame_index_].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
          D3D12_RESOURCE_STATE_PRESENT);
  cmd->Close();
  ID3D12CommandList* lists[1] = {cmd};
  queue_->ExecuteCommandLists(1, lists);
  swapchain_->Present(1, 0);
  const uint64_t sig = next_fence_++;
  queue_->Signal(fence_.Get(), sig);
  fence_vals_[frame_index_] = sig;
  frame_index_ = swapchain_->GetCurrentBackBufferIndex();
}

void D3D12PreviewApp::ResizeSwapchain(uint32_t width, uint32_t height) {
  if (width == 0 || height == 0 || !swapchain_) return;
  if (width == swap_w_ && height == swap_h_) return;
  WaitForGpu();
  for (uint32_t i = 0; i < kNumFrames; ++i) backbuffers_[i].Reset();
  const HRESULT hr =
      swapchain_->ResizeBuffers(kNumFrames, width, height, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
  if (FAILED(hr)) return;
  swap_w_ = width;
  swap_h_ = height;
  frame_index_ = swapchain_->GetCurrentBackBufferIndex();
  auto base = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
  for (uint32_t i = 0; i < kNumFrames; ++i) {
    if (SUCCEEDED(swapchain_->GetBuffer(i, IID_PPV_ARGS(&backbuffers_[i])))) {
      bb_rtvs_[i].ptr = base.ptr + static_cast<SIZE_T>(i) * rtv_inc_;
      device_->CreateRenderTargetView(backbuffers_[i].Get(), nullptr, bb_rtvs_[i]);
    }
  }
}

void D3D12PreviewApp::WaitForGpu() {
  if (!queue_ || !fence_) return;
  const uint64_t val = next_fence_++;
  queue_->Signal(fence_.Get(), val);
  if (fence_->GetCompletedValue() < val) {
    fence_->SetEventOnCompletion(val, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
  }
}

D3D12_GPU_DESCRIPTOR_HANDLE D3D12PreviewApp::GetMaterialTexGpuHandle(int mat_idx,
                                                                     TexUsage usage) const {
  if (textures_dirty_ || mat_idx < 0 || mat_idx >= static_cast<int>(gpu_mats_.size())) {
    return D3D12_GPU_DESCRIPTOR_HANDLE{0};
  }
  const auto& ms = gpu_mats_[mat_idx];
  const GpuTex* tex = &ms.albedo;
  switch (usage) {
    case TexUsage::kAlbedo: tex = &ms.albedo; break;
    case TexUsage::kNormal: tex = &ms.normal; break;
    case TexUsage::kMask: tex = &ms.mask; break;
    case TexUsage::kEmissive: tex = &ms.emissive; break;
  }
  if (tex->ui_srv.valid()) return tex->ui_srv.gpu;
  return tex->srv.valid() ? tex->srv.gpu : D3D12_GPU_DESCRIPTOR_HANDLE{0};
}

void D3D12PreviewApp::Shutdown() {
  WaitForGpu();
  for (uint32_t i = 0; i < kNumFrames; ++i) DrainRetired(i);
  for (auto& ms : gpu_mats_) {
    FreeTex(ms.albedo);
    FreeTex(ms.normal);
    FreeTex(ms.mask);
    FreeTex(ms.emissive);
  }
  gpu_mats_.clear();
  gpu_meshes_.clear();
  ref_agent_mesh_.vb.Reset();
  ref_agent_mesh_.ib.Reset();
  ref_pso_overlay_.Reset();
  ref_pso_beside_.Reset();
  FreeTex(def_white_);
  FreeTex(def_black_);
  FreeTex(def_normal_);
  FreeTex(thumbnail_tex_);
  preview_rt_.Reset();
  preview_ds_.Reset();
  if (fence_event_) { CloseHandle(fence_event_); fence_event_ = nullptr; }
  for (uint32_t i = 0; i < kNumFrames; ++i) {
    if (upload_bufs_[i]) upload_bufs_[i]->Unmap(0, nullptr);
    upload_bufs_[i].Reset();
    backbuffers_[i].Reset();
    allocators_[i].Reset();
  }
  cmd_list_.Reset();
  fence_.Reset();
  swapchain_.Reset();
  queue_.Reset();
  device_.Reset();
}

}  // namespace agent_builder
