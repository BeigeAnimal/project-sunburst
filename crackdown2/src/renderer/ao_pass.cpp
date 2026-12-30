#include "renderer/ao_pass.h"
#include "renderer/shader_cache.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "cd2_log.h"

namespace crackdown2::renderer {

namespace {

bool AoNoHalfDepthEnv() {
#if defined(_WIN32)
  char* val = nullptr;
  size_t len = 0;
  bool off = false;
  if (_dupenv_s(&val, &len, "CD2_AO_NO_HALFDEPTH") == 0 && val) {
    off = (val[0] == '1');
    std::free(val);
  }
  return off;
#else
  const char* val = std::getenv("CD2_AO_NO_HALFDEPTH");
  return val && val[0] == '1';
#endif
}

// Root signature layout:
//   [0] Root 32-bit constants (b0, 12 uints / floats):
//       inv_w, inv_h, tan_half_fov_x, tan_half_fov_y,
//       proj_p23, proj_p22_over_p32, param0 (radius / blur_dx), param1 (intensity / blur_dy),
//       param2 (bias / sharpness), param3 (power), proj_offset_x, proj_offset_y
//   [1..4] Descriptor tables: 4 SRVs (t0, t1, t2, t3) — all shaders use .Load() / .GetDimensions()
struct AORootConstants {
  float inv_w;
  float inv_h;
  float tan_half_fov_x;
  float tan_half_fov_y;
  float proj_p23;
  float proj_p22_over_p32;
  float param0;
  float param1;
  float param2;
  float param3;
  float proj_offset_x;
  float proj_offset_y;
};

static const char* kAOCommonHeader = R"HLSL(
cbuffer AOParams : register(b0) {
  float2 g_InvSize;
  float2 g_TanHalfFov;
  float  g_ProjP23;
  float  g_ProjP22OverP32;
  float  g_Param0;
  float  g_Param1;
  float  g_Param2;
  float  g_Param3;
  float2 g_ProjOffset;
};
Texture2D<float4> g_Tex0 : register(t0);
Texture2D<float4> g_Tex1 : register(t1);
Texture2D<float4> g_Tex2 : register(t2);
Texture2D<float>  g_Tex3 : register(t3);

struct VSOut {
  float4 pos : SV_Position;
  float2 uv  : TEXCOORD0;
};

float LinearizeDepth(float d) {
  // Crackdown 2 uses reversed-Z (sky = 0.0, near = 1.0).
  float denom = max(d - g_ProjP22OverP32, 1e-6);
  return clamp(g_ProjP23 / denom, 0.1, 2000.0);
}

float3 ReconstructViewPos(float2 uv, float linearZ) {
  float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - g_ProjOffset;
  return float3(ndc * g_TanHalfFov * linearZ, linearZ);
}

// Fetch view-space position at an exact integer depth texel, pairing the loaded depth
// with its exact texel-center UV so half-res point sampling never hits integer texel
// boundaries (which otherwise causes periodic mod-45 horizontal normal/AO banding).
float3 FetchViewPosTexel(int2 pix, int2 dims, float2 invDims, out float rawZ) {
  int2 cpix = clamp(pix, int2(0, 0), dims - 1);
#if USE_HALF_DEPTH
  rawZ = g_Tex0.Load(int3(cpix, 0)).r;
  float2 uv = (float2(cpix) + 0.5) * invDims;
  return ReconstructViewPos(uv, max(rawZ, 0.1));
#else
  rawZ = g_Tex0.Load(int3(cpix, 0)).r;
  float2 uv = (float2(cpix) + 0.5) * invDims;
  return ReconstructViewPos(uv, LinearizeDepth(rawZ));
#endif
}

bool TryFetchViewPosUV(float2 uv, int2 dims, float2 invDims, out float3 outPos) {
  int2 cpix = clamp(int2(floor(uv * float2(dims))), int2(0, 0), dims - 1);
#if USE_HALF_DEPTH
  float linZ = g_Tex0.Load(int3(cpix, 0)).r;
  if (linZ <= 0.0) {
    outPos = float3(0.0, 0.0, 0.0);
    return false;
  }
  float2 tuv = (float2(cpix) + 0.5) * invDims;
  outPos = ReconstructViewPos(tuv, linZ);
  return true;
#else
  float rawD = g_Tex0.Load(int3(cpix, 0)).r;
  if (rawD <= 1e-5) {
    outPos = float3(0.0, 0.0, 0.0);
    return false;
  }
  float2 tuv = (float2(cpix) + 0.5) * invDims;
  outPos = ReconstructViewPos(tuv, LinearizeDepth(rawD));
  return true;
#endif
}

// Edge-preserving view-space normal reconstruction at exact +-1 full-res depth texels
// (picks minimum depth-delta neighbor on each axis so silhouettes never produce dark halos).
float3 ReconstructNormalTexel(int2 pix, int2 dims, float2 invDims, float3 P) {
  float dL, dR, dT, dB;
  float3 pL = FetchViewPosTexel(pix + int2(-1, 0), dims, invDims, dL);
  float3 pR = FetchViewPosTexel(pix + int2( 1, 0), dims, invDims, dR);
  float3 pT = FetchViewPosTexel(pix + int2(0, -1), dims, invDims, dT);
  float3 pB = FetchViewPosTexel(pix + int2(0,  1), dims, invDims, dB);

  float3 ddx1 = pR - P;
  float3 ddx2 = P - pL;
  float3 dx = (abs(ddx1.z) < abs(ddx2.z)) ? ddx1 : ddx2;

  float3 ddy1 = P - pT;
  float3 ddy2 = pB - P;
  float3 dy = (abs(ddy1.z) < abs(ddy2.z)) ? ddy1 : ddy2;

  // Scale tangents by resolution/depth and unit-normalize each before cross() so len2
  // stays in [0, 1] across all resolutions (480p..4K+) and close camera distances instead
  // of underflowing (~Z^4 / res^4, which fell back to (0,0,-1) and darkened nearby objects).
  float invZ = 1.0 / max(P.z, 0.05);
  dx *= float(dims.x) * invZ;
  dy *= float(dims.y) * invZ;
  dx *= rsqrt(max(dot(dx, dx), 1e-12));
  dy *= rsqrt(max(dot(dy, dy), 1e-12));

  float3 n = cross(dx, dy);
  float len2 = dot(n, n);
  return (len2 > 1e-6) ? (n * rsqrt(len2)) : float3(0.0, 0.0, -1.0);
}

// Interleaved gradient noise (Jorge Jimenez) for low-discrepancy per-pixel rotation.
float InterleavedGradientNoise(float2 pix) {
  return frac(52.9829189 * frac(dot(pix, float2(0.06711056, 0.00583715))));
}

float DistanceFade(float linearZ) {
  return 1.0 - smoothstep(65.0, 120.0, linearZ);
}
)HLSL";

static const char* kAOFsVsHlsl = R"HLSL(
struct VSOut {
  float4 pos : SV_Position;
  float2 uv  : TEXCOORD0;
};
VSOut main(uint id : SV_VertexID) {
  VSOut o;
  float2 p = float2((id == 1) ? 3.0 : -1.0, (id == 2) ? -3.0 : 1.0);
  o.pos = float4(p, 0.0, 1.0);
  o.uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
  return o;
}
)HLSL";

// Pass 0: Downsample & pre-linearize full-res D32S8 depth into compact half-res R32_FLOAT
// (3.6 MB @ 1440p, fits in RTX 3070 L2 cache, eliminates 37x LinearizeDepth divisions per pixel).
static const char* kDepthDownsamplePsBody = R"HLSL(
float main(VSOut inp) : SV_Target {
  uint dw, dh;
  g_Tex0.GetDimensions(dw, dh);
  int2 dims = int2(dw, dh);
  int2 cPix = clamp(int2(inp.pos.xy) * 2, int2(0, 0), dims - 1);
  float rawD = g_Tex0.Load(int3(cPix, 0)).r;
  if (rawD <= 1e-5) return 0.0;
  return LinearizeDepth(rawD);
}
)HLSL";

// 1. Classic Screen-Space Ambient Occlusion (SSAO): 16-tap rotated Vogel-disk hemisphere.
static const char* kSsaoPsBody = R"HLSL(
float4 main(VSOut inp) : SV_Target {
  uint dw, dh;
  g_Tex0.GetDimensions(dw, dh);
  int2 dims = int2(dw, dh);
  float2 invDims = 1.0 / float2(dims);
#if USE_HALF_DEPTH
  int2 cPix = clamp(int2(inp.pos.xy), int2(0, 0), dims - 1);
  float rawD;
  float3 P = FetchViewPosTexel(cPix, dims, invDims, rawD);
  if (rawD <= 0.0 || P.z > 120.0) return float4(1.0, 1.0, 1.0, 1.0);
#else
  int2 cPix = clamp(int2(inp.pos.xy) * 2, int2(0, 0), dims - 1);
  float rawD;
  float3 P = FetchViewPosTexel(cPix, dims, invDims, rawD);
  if (rawD <= 1e-5 || P.z > 120.0) return float4(1.0, 1.0, 1.0, 1.0);
#endif

  float3 N = ReconstructNormalTexel(cPix, dims, invDims, P);
  float2 centerUV = (float2(cPix) + 0.5) * invDims;
  float radius = g_Param0;
  float intensity = g_Param1;
  float bias = g_Param2;

  // Screen-space radius in UV units (clamped to avoid cache thrash on very close geometry).
  float2 screenR = clamp((radius / (P.z * g_TanHalfFov)) * 0.5, g_InvSize * 2.0, float2(0.06, 0.06));
  float angle0 = InterleavedGradientNoise(inp.pos.xy) * 6.2831853;

  float occ = 0.0;
  float s0, c0;
  sincos(angle0, s0, c0);
  // Golden angle = 2.39996323 rad.
  const float gc = -0.73736888;
  const float gs =  0.67549029;
  float ca = c0;
  float sa = s0;
  [unroll]
  for (int i = 0; i < 16; ++i) {
    float t = (float(i) + 0.5) / 16.0;
    float r = sqrt(t);
    float2 offset = float2(ca, sa) * r * screenR;
    float nextC = ca * gc - sa * gs;
    float nextS = sa * gc + ca * gs;
    ca = nextC;
    sa = nextS;
    float2 suv = centerUV + offset;
    if (any(suv < 0.0) || any(suv > 1.0)) continue;

    float3 S;
    if (!TryFetchViewPosUV(suv, dims, invDims, S)) continue;

    float3 v = S - P;
    float dist = length(v);
    if (dist > 1e-4 && dist < radius) {
      float ndotv = dot(N, v / dist);
      float rangeCheck = 1.0 - smoothstep(radius * 0.5, radius, dist);
      occ += saturate(ndotv - bias) * rangeCheck;
    }
  }

  float ao = 1.0 - saturate((occ / 16.0) * intensity * DistanceFade(P.z));
  ao = pow(saturate(ao), g_Param3);
  return float4(ao, ao, ao, 1.0);
}
)HLSL";

// 2. AMD FidelityFX CACAO-inspired Adaptive Multi-Layer AO:
//    4-ring x 4-direction adaptive importance-sampled hemisphere with CACAO quadratic falloff
//    and detail-layer contact weighting.
static const char* kCacaoPsBody = R"HLSL(
float4 main(VSOut inp) : SV_Target {
  uint dw, dh;
  g_Tex0.GetDimensions(dw, dh);
  int2 dims = int2(dw, dh);
  float2 invDims = 1.0 / float2(dims);
#if USE_HALF_DEPTH
  int2 cPix = clamp(int2(inp.pos.xy), int2(0, 0), dims - 1);
  float rawD;
  float3 P = FetchViewPosTexel(cPix, dims, invDims, rawD);
  if (rawD <= 0.0 || P.z > 120.0) return float4(1.0, 1.0, 1.0, 1.0);
#else
  int2 cPix = clamp(int2(inp.pos.xy) * 2, int2(0, 0), dims - 1);
  float rawD;
  float3 P = FetchViewPosTexel(cPix, dims, invDims, rawD);
  if (rawD <= 1e-5 || P.z > 120.0) return float4(1.0, 1.0, 1.0, 1.0);
#endif

  float3 N = ReconstructNormalTexel(cPix, dims, invDims, P);
  float2 centerUV = (float2(cPix) + 0.5) * invDims;
  float radius = g_Param0;
  float intensity = g_Param1;
  float bias = g_Param2;

  // CACAO uses a slightly larger world radius paired with a tight quadratic falloff + near detail layer.
  float2 screenR = clamp((radius / (P.z * g_TanHalfFov)) * 0.5, g_InvSize * 3.0, float2(0.08, 0.08));
  float noise = InterleavedGradientNoise(inp.pos.xy);
  float baseAngle = noise * 1.5707963; // 90 deg sector rotation
  float invR2 = 1.0 / (radius * radius);

  // Adaptive tap distribution: 4 directions x 3 concentric layers (12 paired = 24 symmetric taps).
  static const float kRadii[3] = { 0.18, 0.48, 0.88 };
  static const float kWeights[3] = { 1.35, 1.0, 0.70 };

  float occSum = 0.0;
  float wSum = 0.0;

  float s0, c0;
  sincos(baseAngle, s0, c0);
  const float kInvSqrt2 = 0.70710678;
  float ca = c0;
  float sa = s0;

  [unroll]
  for (int d = 0; d < 4; ++d) {
    float2 dir = float2(ca, sa);
    float nextC = (ca - sa) * kInvSqrt2; // +45 deg step (covers 180 deg with +- pairs)
    float nextS = (sa + ca) * kInvSqrt2;
    ca = nextC;
    sa = nextS;

    [unroll]
    for (int r = 0; r < 3; ++r) {
      float jitter = frac(noise * 7.31 + float(d * 3 + r) * 0.6180339);
      float rad = (kRadii[r] + (jitter - 0.5) * 0.12) * 1.0;
      float2 stepUV = dir * rad * screenR;
      float w = kWeights[r];

      // Symmetric pair (+stepUV and -stepUV) cancels linear depth-slope bias like ASSAO/CACAO.
      [unroll]
      for (int sgn = -1; sgn <= 1; sgn += 2) {
        float2 suv = centerUV + stepUV * float(sgn);
        if (any(suv < 0.0) || any(suv > 1.0)) continue;
        float3 S;
        if (!TryFetchViewPosUV(suv, dims, invDims, S)) continue;

        float3 v = S - P;
        float d2 = dot(v, v);
        if (d2 > 1e-6 && d2 < radius * radius) {
          float invD = rsqrt(d2);
          float ndotv = dot(N, v * invD);
          float falloff = saturate(1.0 - d2 * invR2);
          // CACAO quadratic falloff gives tight contact darkening with smooth outer fade.
          occSum += saturate(ndotv - bias) * (falloff * falloff) * w;
        }
      }
      wSum += 2.0 * w;
    }
  }

  float rawOcc = (wSum > 0.0) ? (occSum / wSum) : 0.0;
  float ao = 1.0 - saturate(rawOcc * intensity * DistanceFade(P.z));
  ao = pow(saturate(ao), g_Param3);
  return float4(ao, ao, ao, 1.0);
}
)HLSL";

// 3. NVIDIA HBAO+ (Horizon-Based Ambient Occlusion+):
//    8 azimuth directions x 4 horizon-marching steps (32 taps) integrating exact horizon elevation
//    sin(H) - sin(T) with distance attenuation.
static const char* kHbaoPsBody = R"HLSL(
float4 main(VSOut inp) : SV_Target {
  uint dw, dh;
  g_Tex0.GetDimensions(dw, dh);
  int2 dims = int2(dw, dh);
  float2 invDims = 1.0 / float2(dims);
#if USE_HALF_DEPTH
  int2 cPix = clamp(int2(inp.pos.xy), int2(0, 0), dims - 1);
  float rawD;
  float3 P = FetchViewPosTexel(cPix, dims, invDims, rawD);
  if (rawD <= 0.0 || P.z > 120.0) return float4(1.0, 1.0, 1.0, 1.0);
#else
  int2 cPix = clamp(int2(inp.pos.xy) * 2, int2(0, 0), dims - 1);
  float rawD;
  float3 P = FetchViewPosTexel(cPix, dims, invDims, rawD);
  if (rawD <= 1e-5 || P.z > 120.0) return float4(1.0, 1.0, 1.0, 1.0);
#endif

  float3 N = ReconstructNormalTexel(cPix, dims, invDims, P);
  float2 centerUV = (float2(cPix) + 0.5) * invDims;
  float radius = g_Param0;
  float intensity = g_Param1;
  float bias = g_Param2;

  float2 screenR = clamp((radius / (P.z * g_TanHalfFov)) * 0.5, g_InvSize * 4.0, float2(0.09, 0.09));
  float noise = InterleavedGradientNoise(inp.pos.xy);
  float angle0 = noise * 0.78539816; // 45 deg jitter for 8 directions
  float invR2 = 1.0 / (radius * radius);

  float totalAO = 0.0;
  float s0, c0;
  sincos(angle0, s0, c0);
  const float kInvSqrt2 = 0.70710678;
  float ca = c0;
  float sa = s0;

  [unroll]
  for (int d = 0; d < 8; ++d) {
    float2 dir = float2(ca, sa);
    float nextC = (ca - sa) * kInvSqrt2; // 8 evenly spaced directions (45 deg steps)
    float nextS = (sa + ca) * kInvSqrt2;
    ca = nextC;
    sa = nextS;

    // March 4 steps outward along this azimuth, tracking highest horizon elevation.
    float maxSinH = bias;
    float rayAO = 0.0;
    float stepJitter = frac(noise * 13.37 + float(d) * 0.381966);

    [unroll]
    for (int s = 0; s < 4; ++s) {
      float fracStep = (float(s) + 0.25 + 0.75 * stepJitter) * 0.25;
      float2 suv = centerUV + dir * (fracStep * screenR);
      if (any(suv < 0.0) || any(suv > 1.0)) break;

      float3 S;
      if (!TryFetchViewPosUV(suv, dims, invDims, S)) continue;

      float3 v = S - P;
      float d2 = dot(v, v);
      if (d2 > 1e-6 && d2 < radius * radius) {
        float invD = rsqrt(d2);
        float sinH = dot(N, v * invD);
        if (sinH > maxSinH) {
          float falloff = saturate(1.0 - d2 * invR2);
          rayAO += (sinH - maxSinH) * falloff;
          maxSinH = sinH;
        }
      }
    }
    totalAO += rayAO;
  }

  float occ = (totalAO / 8.0) * intensity * DistanceFade(P.z);
  float ao = pow(saturate(1.0 - occ), g_Param3);
  return float4(ao, ao, ao, 1.0);
}
)HLSL";

// Separable depth-aware bilateral blur (9-tap H or V) to remove AO noise while preserving sharp edges.
static const char* kBlurPsBody = R"HLSL(
float4 main(VSOut inp) : SV_Target {
  uint dw, dh, aw, ah;
  g_Tex0.GetDimensions(dw, dh);
  g_Tex1.GetDimensions(aw, ah);
  int2 depthDims = int2(dw, dh);
  int2 aoDims = int2(aw, ah);
  int2 aoPix = clamp(int2(inp.pos.xy), int2(0, 0), aoDims - 1);
#if USE_HALF_DEPTH
  float centerZ = g_Tex0.Load(int3(aoPix, 0)).r;
  float centerAO = g_Tex1.Load(int3(aoPix, 0)).r;
  if (centerZ <= 0.0) return float4(1.0, 1.0, 1.0, 1.0);
#else
  int2 depthPix = clamp(aoPix * 2, int2(0, 0), depthDims - 1);
  float centerD = g_Tex0.Load(int3(depthPix, 0)).r;
  float centerAO = g_Tex1.Load(int3(aoPix, 0)).r;
  if (centerD <= 1e-5) return float4(1.0, 1.0, 1.0, 1.0);
  float centerZ = LinearizeDepth(centerD);
#endif
  int2 stepDir = int2(int(round(g_Param0)), int(round(g_Param1)));
  float sharpness = g_Param2;
  float depthScale = -sharpness / max(centerZ, 0.25);

  static const float kGauss[5] = { 0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216 };

  float aoSum = centerAO * kGauss[0];
  float wSum = kGauss[0];

  [unroll]
  for (int i = 1; i <= 4; ++i) {
    [unroll]
    for (int sgn = -1; sgn <= 1; sgn += 2) {
      int2 sAoPix = clamp(aoPix + stepDir * (i * sgn), int2(0, 0), aoDims - 1);
#if USE_HALF_DEPTH
      float sz = g_Tex0.Load(int3(sAoPix, 0)).r;
      if (sz <= 0.0) continue;
#else
      int2 sDepthPix = clamp(sAoPix * 2, int2(0, 0), depthDims - 1);
      float sd = g_Tex0.Load(int3(sDepthPix, 0)).r;
      if (sd <= 1e-5) continue;
      float sz = LinearizeDepth(sd);
#endif
      float wDepth = exp(abs(sz - centerZ) * depthScale);
      float w = kGauss[i] * wDepth;
      aoSum += g_Tex1.Load(int3(sAoPix, 0)).r * w;
      wSum += w;
    }
  }

  float ao = (wSum > 1e-5) ? (aoSum / wSum) : centerAO;
  return float4(ao, ao, ao, 1.0);
}
)HLSL";

// Depth-aware joint bilateral upsample + luminance-aware AO composite:
// Upsamples half-res blurred AO (t1) using exact matching full-res depth (t2) to keep edges
// razor-sharp, then multiplies scene color (t0) while preserving bright emissives.
static const char* kCompositePsBody = R"HLSL(
float4 main(VSOut inp) : SV_Target {
  uint fw, fh, aw, ah;
  g_Tex2.GetDimensions(fw, fh);
  g_Tex1.GetDimensions(aw, ah);
  int2 fullDims = int2(fw, fh);
  int2 aoDims = int2(aw, ah);
  int2 fullPix = clamp(int2(inp.pos.xy), int2(0, 0), fullDims - 1);

  float4 col = g_Tex0.Load(int3(fullPix, 0));
  float centerD = g_Tex2.Load(int3(fullPix, 0)).r;
  if (centerD <= 1e-5) return col;

  float centerZ = LinearizeDepth(centerD);
  float sharpness = g_Param2;
  float depthScale = -sharpness / max(centerZ, 0.25);

  // Half-res AO texel (ax, ay) was evaluated at exact full-res depth pixel (2*ax, 2*ay).
  float2 f = float2(fullPix) * 0.5;
  int2 baseAo = int2(floor(f));
  float2 fracW = saturate(f - float2(baseAo));

  int2 aoCoords[4] = {
    clamp(baseAo + int2(0, 0), int2(0, 0), aoDims - 1),
    clamp(baseAo + int2(1, 0), int2(0, 0), aoDims - 1),
    clamp(baseAo + int2(0, 1), int2(0, 0), aoDims - 1),
    clamp(baseAo + int2(1, 1), int2(0, 0), aoDims - 1)
  };
  float bw[4] = {
    (1.0 - fracW.x) * (1.0 - fracW.y),
    fracW.x * (1.0 - fracW.y),
    (1.0 - fracW.x) * fracW.y,
    fracW.x * fracW.y
  };

  float aoSum = 0.0;
  float wSum = 0.0;
  [unroll]
  for (int i = 0; i < 4; ++i) {
#if USE_HALF_DEPTH
    float sz = g_Tex3.Load(int3(aoCoords[i], 0)).r;
    sz = (sz > 0.0) ? sz : 2000.0;
#else
    int2 dPix = clamp(aoCoords[i] * 2, int2(0, 0), fullDims - 1);
    float sd = g_Tex2.Load(int3(dPix, 0)).r;
    float sz = (sd > 1e-5) ? LinearizeDepth(sd) : 2000.0;
#endif
    float w = bw[i] * exp(abs(sz - centerZ) * depthScale);
    aoSum += g_Tex1.Load(int3(aoCoords[i], 0)).r * w;
    wSum += w;
  }

  float ao = (wSum > 1e-5) ? (aoSum / wSum) : g_Tex1.Load(int3(aoCoords[0], 0)).r;
  float luma = dot(col.rgb, float3(0.299, 0.587, 0.114));
  // Preserve bright emissive elements (orbs, lights) while darkening crevices/ledges.
  float emissiveKeep = smoothstep(0.82, 0.99, luma);
  float finalAO = lerp(ao, 1.0, emissiveKeep * 0.75);
  return float4(col.rgb * finalAO, col.a);
}
)HLSL";

}  // namespace

AOPass::~AOPass() { Shutdown(); }

void AOPass::Shutdown() {
  ReleaseTargets();
  depth_ds_pso_.Reset();
  ssao_pso_.Reset();
  cacao_pso_.Reset();
  hbao_pso_.Reset();
  blur_pso_.Reset();
  composite_pso_.Reset();
  root_sig_.Reset();
  fs_vs_bc_.clear();
  root_sig_ready_ = false;
}

void AOPass::ReleaseTargets() {
  auto& backend = D3D12Backend::Instance();
  auto release_tex = [&](ComPtr<ID3D12Resource>& r, D3D12_RESOURCE_STATES& st) {
    if (r) {
      if (backend.IsInitialized()) {
        backend.TrackFrameResource(std::move(r));
      } else {
        r.Reset();
      }
    }
    st = D3D12_RESOURCE_STATE_COMMON;
  };
  release_tex(ao_depth_, ao_depth_state_);
  release_tex(ao_raw_, ao_raw_state_);
  release_tex(ao_blur_tmp_, ao_blur_tmp_state_);
  release_tex(color_out_, color_out_state_);
  cur_width_ = 0;
  cur_height_ = 0;
  ao_width_ = 0;
  ao_height_ = 0;
}

bool AOPass::EnsurePipelines(AmbientOcclusionMode mode) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized()) return false;
  ID3D12Device* dev = backend.device();
  auto& sc = ShaderCache::Instance();

  if (!root_sig_ready_) {
    use_half_depth_ = !AoNoHalfDepthEnv();
    // Root signature: 12 32-bit constants (b0), 4 SRV tables (t0, t1, t2, t3).
    // All AO shaders use .Load()/.GetDimensions(), so no samplers are needed.
    D3D12_DESCRIPTOR_RANGE srv_range0{};
    srv_range0.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srv_range0.NumDescriptors = 1;
    srv_range0.BaseShaderRegister = 0;

    D3D12_DESCRIPTOR_RANGE srv_range1{};
    srv_range1.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srv_range1.NumDescriptors = 1;
    srv_range1.BaseShaderRegister = 1;

    D3D12_DESCRIPTOR_RANGE srv_range2{};
    srv_range2.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srv_range2.NumDescriptors = 1;
    srv_range2.BaseShaderRegister = 2;

    D3D12_DESCRIPTOR_RANGE srv_range3{};
    srv_range3.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srv_range3.NumDescriptors = 1;
    srv_range3.BaseShaderRegister = 3;

    D3D12_ROOT_PARAMETER params[5]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.Num32BitValues = sizeof(AORootConstants) / 4;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srv_range0;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &srv_range1;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[3].DescriptorTable.NumDescriptorRanges = 1;
    params[3].DescriptorTable.pDescriptorRanges = &srv_range2;
    params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    params[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[4].DescriptorTable.NumDescriptorRanges = 1;
    params[4].DescriptorTable.pDescriptorRanges = &srv_range3;
    params[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rs_desc{};
    rs_desc.NumParameters = 5;
    rs_desc.pParameters = params;
    rs_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;

    ComPtr<ID3DBlob> sig_blob, err_blob;
    HRESULT hr = D3D12SerializeRootSignature(&rs_desc, D3D_ROOT_SIGNATURE_VERSION_1,
                                             &sig_blob, &err_blob);
    if (FAILED(hr)) {
      REXLOG_ERROR("AOPass: D3D12SerializeRootSignature failed 0x{:08X}", static_cast<uint32_t>(hr));
      return false;
    }
    hr = dev->CreateRootSignature(0, sig_blob->GetBufferPointer(), sig_blob->GetBufferSize(),
                                  IID_PPV_ARGS(&root_sig_));
    if (FAILED(hr)) {
      REXLOG_ERROR("AOPass: CreateRootSignature failed 0x{:08X}", static_cast<uint32_t>(hr));
      return false;
    }

    fs_vs_bc_ = sc.CompileHlsl(kAOFsVsHlsl, false);
    if (fs_vs_bc_.empty()) {
      REXLOG_ERROR("AOPass: failed to compile fullscreen VS");
      return false;
    }
    root_sig_ready_ = true;
  }

  auto MakePso = [&](const char* body, const char* dbg_name, DXGI_FORMAT rt_fmt,
                     ComPtr<ID3D12PipelineState>& out_pso) -> bool {
    if (out_pso) return true;
    std::string full_src = std::string(use_half_depth_ ? "#define USE_HALF_DEPTH 1\n"
                                                       : "#define USE_HALF_DEPTH 0\n") +
                           kAOCommonHeader + body;
    auto ps_bc = sc.CompileHlsl(full_src, true);
    if (ps_bc.empty()) {
      REXLOG_ERROR("AOPass: failed to compile {}", dbg_name);
      return false;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root_sig_.Get();
    desc.VS = {fs_vs_bc_.data(), fs_vs_bc_.size()};
    desc.PS = {ps_bc.data(), ps_bc.size()};
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = rt_fmt;
    desc.SampleDesc.Count = 1;
    HRESULT phr = dev->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&out_pso));
    if (FAILED(phr)) {
      REXLOG_ERROR("AOPass: CreateGraphicsPipelineState({}) failed 0x{:08X}", dbg_name,
                   static_cast<uint32_t>(phr));
      return false;
    }
    REXLOG_INFO("AOPass: initialized D3D12 pipeline {}", dbg_name);
    return true;
  };

  if (use_half_depth_) {
    if (!MakePso(kDepthDownsamplePsBody, "ao_depth_ds_ps", DXGI_FORMAT_R32_FLOAT, depth_ds_pso_))
      return false;
  }
  if (!MakePso(kBlurPsBody, "ao_blur_ps", DXGI_FORMAT_R8_UNORM, blur_pso_)) return false;
  if (!MakePso(kCompositePsBody, "ao_composite_ps", DXGI_FORMAT_R8G8B8A8_UNORM, composite_pso_))
    return false;
  switch (mode) {
    case AmbientOcclusionMode::kSsao:
      return MakePso(kSsaoPsBody, "ao_ssao_ps", DXGI_FORMAT_R8_UNORM, ssao_pso_);
    case AmbientOcclusionMode::kCacao:
      return MakePso(kCacaoPsBody, "ao_cacao_ps", DXGI_FORMAT_R8_UNORM, cacao_pso_);
    case AmbientOcclusionMode::kHbaoPlus:
      return MakePso(kHbaoPsBody, "ao_hbao_ps", DXGI_FORMAT_R8_UNORM, hbao_pso_);
    default:
      return false;
  }
}

bool AOPass::EnsureTargets(uint32_t width, uint32_t height) {
  if (width == 0 || height == 0) return false;
  if (cur_width_ == width && cur_height_ == height && ao_raw_ && ao_blur_tmp_ && color_out_ &&
      (!use_half_depth_ || ao_depth_)) {
    return true;
  }
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();

  ReleaseTargets();

  const uint32_t ao_w = std::max(1u, (width + 1u) / 2u);
  const uint32_t ao_h = std::max(1u, (height + 1u) / 2u);

  auto MakeTex = [&](uint32_t tw, uint32_t th, DXGI_FORMAT fmt, ComPtr<ID3D12Resource>& res,
                     D3D12_RESOURCE_STATES& state, DescriptorHandle& rtv,
                     DescriptorHandle& srv) -> bool {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = tw;
    rd.Height = th;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = fmt;
    rd.SampleDesc.Count = 1;
    rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    HRESULT hr = dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                              D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                              IID_PPV_ARGS(&res));
    if (FAILED(hr)) return false;
    state = D3D12_RESOURCE_STATE_RENDER_TARGET;
    if (!rtv.valid()) rtv = backend.AllocateRtv();
    dev->CreateRenderTargetView(res.Get(), nullptr, rtv.cpu);
    if (!srv.valid()) srv = backend.AllocateSrv();
    D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = fmt;
    srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvd.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(res.Get(), &srvd, srv.cpu);
    return true;
  };

  if (use_half_depth_) {
    if (!MakeTex(ao_w, ao_h, DXGI_FORMAT_R32_FLOAT, ao_depth_, ao_depth_state_,
                 ao_depth_rtv_, ao_depth_srv_))
      return false;
  }
  if (!MakeTex(ao_w, ao_h, DXGI_FORMAT_R8_UNORM, ao_raw_, ao_raw_state_, ao_raw_rtv_, ao_raw_srv_))
    return false;
  if (!MakeTex(ao_w, ao_h, DXGI_FORMAT_R8_UNORM, ao_blur_tmp_, ao_blur_tmp_state_,
               ao_blur_tmp_rtv_, ao_blur_tmp_srv_))
    return false;
  if (!MakeTex(width, height, DXGI_FORMAT_R8G8B8A8_UNORM, color_out_, color_out_state_,
               color_out_rtv_, color_out_srv_))
    return false;

  cur_width_ = width;
  cur_height_ = height;
  ao_width_ = ao_w;
  ao_height_ = ao_h;
  return true;
}

DescriptorHandle AOPass::Apply(AmbientOcclusionMode mode, const AOPassInputs& inputs,
                               ID3D12Resource** out_color_res) {
  if (out_color_res) *out_color_res = nullptr;
  if (mode == AmbientOcclusionMode::kOff) return {};
  if (!inputs.color_res || !inputs.color_srv.valid() || !inputs.depth_res ||
      !inputs.depth_srv.valid() || inputs.width == 0 || inputs.height == 0) {
    return {};
  }
  if (!EnsurePipelines(mode)) return {};
  if (!EnsureTargets(inputs.width, inputs.height)) return {};

  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();

  auto Trans = [&](ID3D12Resource* res, D3D12_RESOURCE_STATES& cur, D3D12_RESOURCE_STATES dst) {
    if (cur != dst) {
      backend.TransitionResource(res, cur, dst);
      cur = dst;
    }
  };
  auto Trans2 = [&](ID3D12Resource* r0, D3D12_RESOURCE_STATES& s0, D3D12_RESOURCE_STATES d0,
                    ID3D12Resource* r1, D3D12_RESOURCE_STATES& s1, D3D12_RESOURCE_STATES d1) {
    D3D12_RESOURCE_BARRIER barriers[2]{};
    UINT count = 0;
    if (s0 != d0) {
      barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      barriers[count].Transition.pResource = r0;
      barriers[count].Transition.StateBefore = s0;
      barriers[count].Transition.StateAfter = d0;
      barriers[count].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
      s0 = d0;
      ++count;
    }
    if (s1 != d1) {
      barriers[count].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      barriers[count].Transition.pResource = r1;
      barriers[count].Transition.StateBefore = s1;
      barriers[count].Transition.StateAfter = d1;
      barriers[count].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
      s1 = d1;
      ++count;
    }
    if (count > 0) {
      backend.GpuProfAddBarrierCall(count);
      cmd->ResourceBarrier(count, barriers);
    }
  };

  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());

  // Passes 1..3 run at half resolution (ao_width_ x ao_height_) for 4-6x lower GPU cost and
  // better depth cache locality; Pass 4 performs a depth-aware joint bilateral upsample to full res.
  D3D12_VIEWPORT ao_vp{0.0f, 0.0f, static_cast<float>(ao_width_), static_cast<float>(ao_height_),
                       0.0f, 1.0f};
  D3D12_RECT ao_sc{0, 0, static_cast<LONG>(ao_width_), static_cast<LONG>(ao_height_)};
  cmd->RSSetViewports(1, &ao_vp);
  cmd->RSSetScissorRects(1, &ao_sc);
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  AORootConstants rc{};
  rc.inv_w = 1.0f / static_cast<float>(ao_width_);
  rc.inv_h = 1.0f / static_cast<float>(ao_height_);
  rc.tan_half_fov_x = inputs.tan_half_fov_x;
  rc.tan_half_fov_y = inputs.tan_half_fov_y;
  rc.proj_p23 = inputs.proj_p23;
  rc.proj_p22_over_p32 = inputs.proj_p22_over_p32;
  rc.proj_offset_x = inputs.proj_offset_x;
  rc.proj_offset_y = inputs.proj_offset_y;

  // Pass 1: Compute raw AO into ao_raw_.
  ID3D12PipelineState* ao_pso = ssao_pso_.Get();
  float blur_sharpness = 45.0f;
  switch (mode) {
    case AmbientOcclusionMode::kSsao:
      ao_pso = ssao_pso_.Get();
      rc.param0 = 0.75f;  // world radius (meters)
      rc.param1 = 1.45f;  // intensity
      rc.param2 = 0.06f;  // normal bias
      rc.param3 = 1.15f;  // power
      blur_sharpness = 40.0f;
      break;
    case AmbientOcclusionMode::kCacao:
      ao_pso = cacao_pso_.Get();
      rc.param0 = 1.05f;  // world radius (meters)
      rc.param1 = 1.85f;  // intensity (compensated for quadratic falloff)
      rc.param2 = 0.05f;  // normal bias
      rc.param3 = 1.25f;  // power
      blur_sharpness = 60.0f;
      break;
    case AmbientOcclusionMode::kHbaoPlus:
      ao_pso = hbao_pso_.Get();
      rc.param0 = 1.20f;  // world radius (meters)
      rc.param1 = 1.65f;  // intensity
      rc.param2 = 0.08f;  // tangent angle bias
      rc.param3 = 1.30f;  // power
      blur_sharpness = 55.0f;
      break;
    default:
      return {};
  }

  if (use_half_depth_) {
    Trans2(ao_depth_.Get(), ao_depth_state_, D3D12_RESOURCE_STATE_RENDER_TARGET,
           ao_raw_.Get(), ao_raw_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
    cmd->OMSetRenderTargets(1, &ao_depth_rtv_.cpu, FALSE, nullptr);
    cmd->SetPipelineState(depth_ds_pso_.Get());
    cmd->SetGraphicsRoot32BitConstants(0, sizeof(AORootConstants) / 4, &rc, 0);
    cmd->SetGraphicsRootDescriptorTable(1, inputs.depth_srv.gpu);
    cmd->DrawInstanced(3, 1, 0, 0);

    Trans(ao_depth_.Get(), ao_depth_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd->OMSetRenderTargets(1, &ao_raw_rtv_.cpu, FALSE, nullptr);
    cmd->SetPipelineState(ao_pso);
    cmd->SetGraphicsRootDescriptorTable(1, ao_depth_srv_.gpu);
    cmd->DrawInstanced(3, 1, 0, 0);
  } else {
    Trans(ao_raw_.Get(), ao_raw_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
    cmd->OMSetRenderTargets(1, &ao_raw_rtv_.cpu, FALSE, nullptr);
    cmd->SetPipelineState(ao_pso);
    cmd->SetGraphicsRoot32BitConstants(0, sizeof(AORootConstants) / 4, &rc, 0);
    cmd->SetGraphicsRootDescriptorTable(1, inputs.depth_srv.gpu);
    cmd->DrawInstanced(3, 1, 0, 0);
  }

  // Pass 2: Horizontal bilateral blur (ao_raw_ -> ao_blur_tmp_).
  Trans2(ao_raw_.Get(), ao_raw_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
         ao_blur_tmp_.Get(), ao_blur_tmp_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
  const float blur_h_params[3] = {1.0f, 0.0f, blur_sharpness};
  cmd->OMSetRenderTargets(1, &ao_blur_tmp_rtv_.cpu, FALSE, nullptr);
  cmd->SetPipelineState(blur_pso_.Get());
  cmd->SetGraphicsRoot32BitConstants(0, 3, blur_h_params, 6);
  cmd->SetGraphicsRootDescriptorTable(2, ao_raw_srv_.gpu);
  cmd->DrawInstanced(3, 1, 0, 0);

  // Pass 3: Vertical bilateral blur (ao_blur_tmp_ -> ao_raw_).
  Trans2(ao_blur_tmp_.Get(), ao_blur_tmp_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
         ao_raw_.Get(), ao_raw_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
  const float blur_v_params[2] = {0.0f, 1.0f};
  cmd->OMSetRenderTargets(1, &ao_raw_rtv_.cpu, FALSE, nullptr);
  cmd->SetGraphicsRoot32BitConstants(0, 2, blur_v_params, 6);
  cmd->SetGraphicsRootDescriptorTable(2, ao_blur_tmp_srv_.gpu);
  cmd->DrawInstanced(3, 1, 0, 0);

  // Pass 4: Full-res joint bilateral upsample + composite onto scene color.
  D3D12_VIEWPORT full_vp{0.0f, 0.0f, static_cast<float>(inputs.width),
                         static_cast<float>(inputs.height), 0.0f, 1.0f};
  D3D12_RECT full_sc{0, 0, static_cast<LONG>(inputs.width), static_cast<LONG>(inputs.height)};
  cmd->RSSetViewports(1, &full_vp);
  cmd->RSSetScissorRects(1, &full_sc);
  Trans2(ao_raw_.Get(), ao_raw_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
         color_out_.Get(), color_out_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
  cmd->OMSetRenderTargets(1, &color_out_rtv_.cpu, FALSE, nullptr);
  cmd->SetPipelineState(composite_pso_.Get());
  cmd->SetGraphicsRootDescriptorTable(1, inputs.color_srv.gpu);
  cmd->SetGraphicsRootDescriptorTable(2, ao_raw_srv_.gpu);
  cmd->SetGraphicsRootDescriptorTable(3, inputs.depth_srv.gpu);
  if (use_half_depth_) {
    cmd->SetGraphicsRootDescriptorTable(4, ao_depth_srv_.gpu);
  }
  cmd->DrawInstanced(3, 1, 0, 0);

  Trans(color_out_.Get(), color_out_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  if (out_color_res) *out_color_res = color_out_.Get();
  return color_out_srv_;
}

}  // namespace crackdown2::renderer
