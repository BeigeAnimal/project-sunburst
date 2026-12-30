#include "renderer/aa_pass.h"
#include "renderer/shader_cache.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>

#include "cd2_log.h"

#if defined(CRACKDOWN2_HAS_DLSS) && CRACKDOWN2_HAS_DLSS
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_defs.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_d3d.h>
#include <nvsdk_ngx_params.h>
#endif

#if defined(CRACKDOWN2_HAS_XESS) && CRACKDOWN2_HAS_XESS
#include <xess/xess_d3d12.h>
#endif

namespace crackdown2::renderer {

namespace {

#if defined(CRACKDOWN2_HAS_XESS) && CRACKDOWN2_HAS_XESS
struct XessApi {
  decltype(&xessGetVersion) get_version = nullptr;
  decltype(&xessSetLoggingCallback) set_logging_callback = nullptr;
  decltype(&xessIsOptimalDriver) is_optimal_driver = nullptr;
  decltype(&xessDestroyContext) destroy_context = nullptr;
  decltype(&xessD3D12CreateContext) d3d12_create_context = nullptr;
  decltype(&xessD3D12Init) d3d12_init = nullptr;
  decltype(&xessD3D12Execute) d3d12_execute = nullptr;

  void Reset() { *this = XessApi{}; }
  bool Complete() const {
    return destroy_context && d3d12_create_context && d3d12_init && d3d12_execute;
  }
};

XessApi g_xess_api;

void XessLogCallback(const char* message, xess_logging_level_t level) {
  if (!message) return;
  if (level >= XESS_LOGGING_LEVEL_ERROR) {
    REXLOG_WARN("XeSS [ERR]: {}", message);
  } else if (level >= XESS_LOGGING_LEVEL_WARNING) {
    REXLOG_WARN("XeSS [WARN]: {}", message);
  } else if (level >= XESS_LOGGING_LEVEL_INFO) {
    REXLOG_INFO("XeSS: {}", message);
  }
}
#endif

// Fullscreen triangle VS shared by FXAA, SMAA (all 3 passes), and DLAA MV/Depth pass.
const char* kFullscreenVs = R"HLSL(
struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = uv;
    return o;
}
)HLSL";

// FXAA 3.11 Quality (12-step edge search + subpixel blending)
const char* kFxaaPs = R"HLSL(
Texture2D<float4> g_Tex0 : register(t0);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;      // xy = invSize, zw = size
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

float FxaaLuma(float3 rgb) {
    return dot(rgb, float3(0.299, 0.587, 0.114));
}

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float2 rcp = g_Params.xy;
    float4 rgbyM = g_Tex0.SampleLevel(g_Linear, uv, 0);
    float lumaM  = FxaaLuma(rgbyM.rgb);
    float lumaN  = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2( 0.0, -1.0) * rcp, 0).rgb);
    float lumaS  = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2( 0.0,  1.0) * rcp, 0).rgb);
    float lumaW  = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2(-1.0,  0.0) * rcp, 0).rgb);
    float lumaE  = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2( 1.0,  0.0) * rcp, 0).rgb);

    float rangeMin = min(lumaM, min(min(lumaN, lumaS), min(lumaW, lumaE)));
    float rangeMax = max(lumaM, max(max(lumaN, lumaS), max(lumaW, lumaE)));
    float range = rangeMax - rangeMin;
    if (range < max(0.0312, rangeMax * 0.125)) {
        return rgbyM;
    }

    float lumaNW = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2(-1.0, -1.0) * rcp, 0).rgb);
    float lumaNE = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2( 1.0, -1.0) * rcp, 0).rgb);
    float lumaSW = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2(-1.0,  1.0) * rcp, 0).rgb);
    float lumaSE = FxaaLuma(g_Tex0.SampleLevel(g_Linear, uv + float2( 1.0,  1.0) * rcp, 0).rgb);

    float lumaNS = lumaN + lumaS;
    float lumaWE = lumaW + lumaE;
    float subpixRcpRange = 1.0 / range;
    float subpixNSWE = lumaNS + lumaWE;
    float edgeHorz1 = (-2.0 * lumaM) + lumaNS;
    float edgeVert1 = (-2.0 * lumaM) + lumaWE;

    float lumaNESE = lumaNE + lumaSE;
    float lumaNWNE = lumaNW + lumaNE;
    float edgeHorz2 = (-2.0 * lumaE) + lumaNESE;
    float edgeVert2 = (-2.0 * lumaN) + lumaNWNE;

    float lumaNWSW = lumaNW + lumaSW;
    float lumaSWSE = lumaSW + lumaSE;
    float edgeHorz4 = (abs(edgeHorz1) * 2.0) + abs(edgeHorz2);
    float edgeVert4 = (abs(edgeVert1) * 2.0) + abs(edgeVert2);
    float edgeHorz3 = (-2.0 * lumaW) + lumaNWSW;
    float edgeVert3 = (-2.0 * lumaS) + lumaSWSE;
    float edgeHorz = abs(edgeHorz3) + edgeHorz4;
    float edgeVert = abs(edgeVert3) + edgeVert4;

    float subpixNWSWNESE = lumaNWSW + lumaNESE;
    float lengthSign = rcp.x;
    bool horzSpan = edgeHorz >= edgeVert;
    float subpixA = subpixNSWE * 2.0 + subpixNWSWNESE;

    if (!horzSpan) lumaN = lumaW;
    if (!horzSpan) lumaS = lumaE;
    if (horzSpan) lengthSign = rcp.y;
    float subpixB = (subpixA * (1.0 / 12.0)) - lumaM;

    float gradientN = lumaN - lumaM;
    float gradientS = lumaS - lumaM;
    float lumaNN = lumaN + lumaM;
    float lumaSS = lumaS + lumaM;
    bool pairN = abs(gradientN) >= abs(gradientS);
    float gradient = max(abs(gradientN), abs(gradientS));
    if (pairN) lengthSign = -lengthSign;
    float subpixC = saturate(abs(subpixB) * subpixRcpRange);

    float2 posB = uv;
    float2 offNP = horzSpan ? float2(rcp.x, 0.0) : float2(0.0, rcp.y);
    if (!horzSpan) posB.x += lengthSign * 0.5;
    if (horzSpan)  posB.y += lengthSign * 0.5;

    float2 posN = posB - offNP;
    float2 posP = posB + offNP;
    float subpixD = ((-2.0) * subpixC) + 3.0;
    float lumaEndN = FxaaLuma(g_Tex0.SampleLevel(g_Linear, posN, 0).rgb);
    float subpixE = subpixC * subpixC;
    float lumaEndP = FxaaLuma(g_Tex0.SampleLevel(g_Linear, posP, 0).rgb);
    if (!pairN) lumaNN = lumaSS;
    float gradientScaled = gradient * 0.25;
    float lumaMM = lumaM - lumaNN * 0.5;
    float subpixF = subpixD * subpixE;
    bool lumaMLTZero = lumaMM < 0.0;

    lumaEndN -= lumaNN * 0.5;
    lumaEndP -= lumaNN * 0.5;
    bool doneN = abs(lumaEndN) >= gradientScaled;
    bool doneP = abs(lumaEndP) >= gradientScaled;
    if (!doneN) posN -= offNP;
    if (!doneP) posP += offNP;

    static const float kSteps[10] = { 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 2.0, 4.0, 8.0 };
    [unroll]
    for (int i = 0; i < 10; ++i) {
        if (doneN && doneP) break;
        if (!doneN) lumaEndN = FxaaLuma(g_Tex0.SampleLevel(g_Linear, posN, 0).rgb) - lumaNN * 0.5;
        if (!doneP) lumaEndP = FxaaLuma(g_Tex0.SampleLevel(g_Linear, posP, 0).rgb) - lumaNN * 0.5;
        doneN = abs(lumaEndN) >= gradientScaled;
        doneP = abs(lumaEndP) >= gradientScaled;
        if (!doneN) posN -= offNP * kSteps[i];
        if (!doneP) posP += offNP * kSteps[i];
    }

    float dstN = horzSpan ? (uv.x - posN.x) : (uv.y - posN.y);
    float dstP = horzSpan ? (posP.x - uv.x) : (posP.y - uv.y);
    bool goodSpanN = (lumaEndN < 0.0) != lumaMLTZero;
    float spanLength = dstP + dstN;
    bool goodSpanP = (lumaEndP < 0.0) != lumaMLTZero;
    float spanLengthRcp = 1.0 / max(spanLength, 1e-6);

    bool directionN = dstN < dstP;
    float dst = min(dstN, dstP);
    bool goodSpan = directionN ? goodSpanN : goodSpanP;
    float subpixG = subpixF * subpixF;
    float pixelOffset = (dst * (-spanLengthRcp)) + 0.5;
    float subpixH = subpixG * 0.75;

    float pixelOffsetGood = goodSpan ? pixelOffset : 0.0;
    float pixelOffsetSubpix = max(pixelOffsetGood, subpixH);
    if (!horzSpan) uv.x += pixelOffsetSubpix * lengthSign;
    if (horzSpan)  uv.y += pixelOffsetSubpix * lengthSign;
    return float4(g_Tex0.SampleLevel(g_Linear, uv, 0).rgb, rgbyM.a);
}
)HLSL";

// SMAA Pass 1: Color Edge Detection -> R8G8_UNORM (r = left edge, g = top edge)
const char* kSmaaEdgePs = R"HLSL(
Texture2D<float4> g_Tex0 : register(t0);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

float2 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    const float kThreshold = 0.08;
    float2 rcp = g_Params.xy;
    float3 C  = g_Tex0.SampleLevel(g_Point, uv, 0).rgb;
    float3 L  = g_Tex0.SampleLevel(g_Point, uv + float2(-1.0,  0.0) * rcp, 0).rgb;
    float3 T  = g_Tex0.SampleLevel(g_Point, uv + float2( 0.0, -1.0) * rcp, 0).rgb;

    float3 dL = abs(C - L);
    float3 dT = abs(C - T);
    float2 delta = float2(max(max(dL.r, dL.g), dL.b), max(max(dT.r, dT.g), dT.b));
    float2 edges = step(kThreshold, delta);
    if (dot(edges, float2(1.0, 1.0)) == 0.0) {
        return float2(0.0, 0.0);
    }

    float3 R  = g_Tex0.SampleLevel(g_Point, uv + float2( 1.0,  0.0) * rcp, 0).rgb;
    float3 B  = g_Tex0.SampleLevel(g_Point, uv + float2( 0.0,  1.0) * rcp, 0).rgb;
    float3 LL = g_Tex0.SampleLevel(g_Point, uv + float2(-2.0,  0.0) * rcp, 0).rgb;
    float3 TT = g_Tex0.SampleLevel(g_Point, uv + float2( 0.0, -2.0) * rcp, 0).rgb;

    float3 dR  = abs(C - R);
    float3 dB  = abs(C - B);
    float3 dLL = abs(L - LL);
    float3 dTT = abs(T - TT);

    float maxDelta = max(max(delta.x, delta.y),
                         max(max(max(dR.r, dR.g), dR.b), max(max(dB.r, dB.g), dB.b)));
    maxDelta = max(maxDelta, max(max(max(dLL.r, dLL.g), dLL.b), max(max(dTT.r, dTT.g), dTT.b)));

    // Local contrast adaptation (prevents over-blurring soft gradients)
    edges *= step(maxDelta, 2.0 * delta);
    return edges;
}
)HLSL";

// SMAA Pass 2: Blending Weight Calculation -> R8G8B8A8_UNORM (r=top, g=bottom, b=left, a=right)
const char* kSmaaWeightPs = R"HLSL(
Texture2D<float4> g_Edges : register(t0);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

// Analytic SMAA trapezoidal coverage area for segment of total length (d1 + d2) at offset d1,
// given crossing-edge presence flags at left/top end (e1) and right/bottom end (e2) in {-1, 0, +1}.
float2 SmaaArea(float d1, float d2, float e1, float e2) {
    float total = max(d1 + d2, 1.0);
    // Linear ramp y(x) across the span from endpoint offsets y1 to y2:
    // e == +1 means crossing edge on positive side (+0.5); e == -1 means negative side (-0.5).
    float y1 = e1 * 0.5;
    float y2 = e2 * 0.5;
    if (abs(y1) < 1e-4 && abs(y2) < 1e-4) return float2(0.0, 0.0);

    float t0 = d1 / total;
    float t1 = (d1 + 1.0) / total;
    float h0 = lerp(y1, y2, t0);
    float h1 = lerp(y1, y2, t1);

    float areaPos = 0.0;
    float areaNeg = 0.0;
    if (h0 >= 0.0 && h1 >= 0.0) {
        areaPos = 0.5 * (h0 + h1);
    } else if (h0 <= 0.0 && h1 <= 0.0) {
        areaNeg = -0.5 * (h0 + h1);
    } else {
        float tc = abs(h0) / max(abs(h0) + abs(h1), 1e-5);
        if (h0 > 0.0) {
            areaPos = 0.5 * h0 * tc;
            areaNeg = 0.5 * (-h1) * (1.0 - tc);
        } else {
            areaNeg = 0.5 * (-h0) * tc;
            areaPos = 0.5 * h1 * (1.0 - tc);
        }
    }
    return saturate(float2(areaPos, areaNeg));
}

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float2 rcp = g_Params.xy;
    float2 e = g_Edges.SampleLevel(g_Point, uv, 0).rg;
    float4 weights = float4(0.0, 0.0, 0.0, 0.0);
    static const int kMaxSteps = 16;

    // Horizontal edge (top of pixel: e.g > 0) -> compute vertical blend weights (top, bottom)
    if (e.g > 0.5) {
        float dLeft = 0.0;
        [unroll]
        for (int i = 1; i <= kMaxSteps; ++i) {
            if (g_Edges.SampleLevel(g_Point, uv + float2(-float(i), 0.0) * rcp, 0).g < 0.5) break;
            dLeft = float(i);
        }
        float dRight = 0.0;
        [unroll]
        for (int i = 1; i <= kMaxSteps; ++i) {
            if (g_Edges.SampleLevel(g_Point, uv + float2(float(i), 0.0) * rcp, 0).g < 0.5) break;
            dRight = float(i);
        }
        float eLeftTop  = g_Edges.SampleLevel(g_Point, uv + float2(-dLeft, -1.0) * rcp, 0).r;
        float eLeftBot  = g_Edges.SampleLevel(g_Point, uv + float2(-dLeft,  0.0) * rcp, 0).r;
        float eRightTop = g_Edges.SampleLevel(g_Point, uv + float2(dRight + 1.0, -1.0) * rcp, 0).r;
        float eRightBot = g_Edges.SampleLevel(g_Point, uv + float2(dRight + 1.0,  0.0) * rcp, 0).r;
        float e1 = (eLeftBot > 0.5 ? 1.0 : 0.0) - (eLeftTop > 0.5 ? 1.0 : 0.0);
        float e2 = (eRightBot > 0.5 ? 1.0 : 0.0) - (eRightTop > 0.5 ? 1.0 : 0.0);
        weights.rg = SmaaArea(dLeft, dRight + 1.0, e1, e2);
    }

    // Vertical edge (left of pixel: e.r > 0) -> compute horizontal blend weights (left, right)
    if (e.r > 0.5) {
        float dUp = 0.0;
        [unroll]
        for (int i = 1; i <= kMaxSteps; ++i) {
            if (g_Edges.SampleLevel(g_Point, uv + float2(0.0, -float(i)) * rcp, 0).r < 0.5) break;
            dUp = float(i);
        }
        float dDown = 0.0;
        [unroll]
        for (int i = 1; i <= kMaxSteps; ++i) {
            if (g_Edges.SampleLevel(g_Point, uv + float2(0.0, float(i)) * rcp, 0).r < 0.5) break;
            dDown = float(i);
        }
        float eUpLeft    = g_Edges.SampleLevel(g_Point, uv + float2(-1.0, -dUp) * rcp, 0).g;
        float eUpRight   = g_Edges.SampleLevel(g_Point, uv + float2( 0.0, -dUp) * rcp, 0).g;
        float eDownLeft  = g_Edges.SampleLevel(g_Point, uv + float2(-1.0, dDown + 1.0) * rcp, 0).g;
        float eDownRight = g_Edges.SampleLevel(g_Point, uv + float2( 0.0, dDown + 1.0) * rcp, 0).g;
        float e1 = (eUpRight > 0.5 ? 1.0 : 0.0) - (eUpLeft > 0.5 ? 1.0 : 0.0);
        float e2 = (eDownRight > 0.5 ? 1.0 : 0.0) - (eDownLeft > 0.5 ? 1.0 : 0.0);
        weights.ba = SmaaArea(dUp, dDown + 1.0, e1, e2);
    }

    return weights;
}
)HLSL";

// SMAA Pass 3: Neighborhood Blending -> R8G8B8A8_UNORM
const char* kSmaaBlendPs = R"HLSL(
Texture2D<float4> g_Color   : register(t0);
Texture2D<float4> g_Weights : register(t1);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float2 rcp = g_Params.xy;
    float4 a;
    a.x = g_Weights.SampleLevel(g_Point, uv + float2(1.0, 0.0) * rcp, 0).a; // right
    a.y = g_Weights.SampleLevel(g_Point, uv + float2(0.0, 1.0) * rcp, 0).g; // bottom
    a.wz = g_Weights.SampleLevel(g_Point, uv, 0).xz;                        // top (z), left (w)

    if (dot(a, float4(1.0, 1.0, 1.0, 1.0)) < 1e-5) {
        return g_Color.SampleLevel(g_Point, uv, 0);
    }

    bool horiz = max(a.x, a.z) > max(a.y, a.w);
    float4 blendingOffset = float4(0.0, a.y, 0.0, a.w);
    float2 blendingWeight = a.yw;
    if (horiz) {
        blendingOffset = float4(a.x, 0.0, a.z, 0.0);
        blendingWeight = a.xz;
    }
    blendingWeight /= max(dot(blendingWeight, float2(1.0, 1.0)), 1e-5);

    float4 c1 = g_Color.SampleLevel(g_Linear, uv + blendingOffset.xy * rcp, 0);
    float4 c2 = g_Color.SampleLevel(g_Linear, uv - blendingOffset.zw * rcp, 0);
    return blendingWeight.x * c1 + blendingWeight.y * c2;
}
)HLSL";

// DLAA helper pass: synthesizes pixel-space camera reprojection motion vectors (SV_Target0:
// R16G16_FLOAT) and copies single-plane R32_FLOAT depth (SV_Target1: R32_FLOAT).
const char* kMotionVectorDepthPs = R"HLSL(
Texture2D<float4> g_Depth : register(t0);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;      // xy = invSize, z = width, w = height (neg width = no valid depth/reproj)
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

struct PSOut {
    float2 mv    : SV_Target0;
    float  depth : SV_Target1;
};

PSOut main(float4 pos : SV_Position, float2 uv : TEXCOORD0) {
    PSOut o;
    if (g_Params.z <= 0.0) {
        o.mv = float2(0.0, 0.0);
        o.depth = 0.0;
        return o;
    }
    float d = g_Depth.SampleLevel(g_Point, uv, 0).r;
    o.depth = d;
    if (d <= 0.0 || d >= 1.0) {
        o.mv = float2(0.0, 0.0);
        return o;
    }
    float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, d, 1.0);
    float4 prevClip = float4(
        dot(g_MatRow0, clip),
        dot(g_MatRow1, clip),
        dot(g_MatRow2, clip),
        dot(g_MatRow3, clip));
    if (abs(prevClip.w) < 1e-6) {
        o.mv = float2(0.0, 0.0);
        return o;
    }
    float2 prevNdc = prevClip.xy / prevClip.w;
    float2 prevUv = float2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);
    // NVIDIA DLSS convention: motion vector points from current pixel to previous pixel in pixels.
    float2 mv = (prevUv - uv) * g_Params.zw;
    if (any(isnan(mv)) || any(isinf(mv))) mv = float2(0.0, 0.0);
    o.mv = clamp(mv, -512.0, 512.0);
    return o;
}
)HLSL";

// FSRAA helper pass: 1-RT variant synthesizing pixel-space motion vectors only (R16G16_FLOAT).
const char* kMotionVectorOnlyPs = R"HLSL(
Texture2D<float4> g_Depth : register(t0);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;      // xy = invSize, z = width, w = height (neg width = no valid depth/reproj)
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

float2 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    if (g_Params.z <= 0.0) return float2(0.0, 0.0);
    float d = g_Depth.SampleLevel(g_Point, uv, 0).r;
    if (d <= 0.0 || d >= 1.0) return float2(0.0, 0.0);
    float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, d, 1.0);
    float4 prevClip = float4(
        dot(g_MatRow0, clip),
        dot(g_MatRow1, clip),
        dot(g_MatRow2, clip),
        dot(g_MatRow3, clip));
    if (abs(prevClip.w) < 1e-6) return float2(0.0, 0.0);
    float2 prevNdc = prevClip.xy / prevClip.w;
    float2 prevUv = float2(prevNdc.x * 0.5 + 0.5, 0.5 - prevNdc.y * 0.5);
    float2 mv = (prevUv - uv) * g_Params.zw;
    if (any(isnan(mv)) || any(isinf(mv))) mv = float2(0.0, 0.0);
    return clamp(mv, -512.0, 512.0);
}
)HLSL";

// FSRAA (FidelityFX FSR Native AA) Pass 1: Temporal Resolve with 5-tap Catmull-Rom bicubic
// history reprojection and 3x3 YCoCg variance-clipping AABB clamp to prevent ghosting.
const char* kFsraaResolvePs = R"HLSL(
Texture2D<float4> g_Color   : register(t0);
Texture2D<float4> g_History : register(t1);
Texture2D<float4> g_MV      : register(t2);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;   // xy = invSize, z = reset (1.0 = reset history), w = jitterLen
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

float3 RgbToYCoCg(float3 c) {
    return float3(
         0.25 * c.r + 0.5 * c.g + 0.25 * c.b,
         0.50 * c.r             - 0.50 * c.b,
        -0.25 * c.r + 0.5 * c.g - 0.25 * c.b);
}

float3 YCoCgToRgb(float3 ycc) {
    float tmp = ycc.x - ycc.z;
    return saturate(float3(tmp + ycc.y, ycc.x + ycc.z, tmp - ycc.y));
}

// 5-tap Catmull-Rom bicubic filter for sharp temporal history sampling.
float3 SampleHistoryCatmullRom(float2 uv, float2 invSize) {
    float2 texSize = 1.0 / invSize;
    float2 samplePos = uv * texSize;
    float2 texPos1 = floor(samplePos - 0.5) + 0.5;
    float2 f = samplePos - texPos1;
    float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    float2 w3 = f * f * (-0.5 + 0.5 * f);
    float2 w12 = w1 + w2;
    float2 offset12 = w2 / max(w12, 1e-5);
    float2 tc0  = (texPos1 - 1.0) * invSize;
    float2 tc3  = (texPos1 + 2.0) * invSize;
    float2 tc12 = (texPos1 + offset12) * invSize;

    float3 result = 0.0;
    result += g_History.SampleLevel(g_Linear, float2(tc12.x, tc0.y),  0).rgb * (w12.x * w0.y);
    result += g_History.SampleLevel(g_Linear, float2(tc0.x,  tc12.y), 0).rgb * (w0.x  * w12.y);
    result += g_History.SampleLevel(g_Linear, float2(tc12.x, tc12.y), 0).rgb * (w12.x * w12.y);
    result += g_History.SampleLevel(g_Linear, float2(tc3.x,  tc12.y), 0).rgb * (w3.x  * w12.y);
    result += g_History.SampleLevel(g_Linear, float2(tc12.x, tc3.y),  0).rgb * (w12.x * w3.y);
    float wSum = (w12.x * w0.y) + (w0.x * w12.y) + (w12.x * w12.y) + (w3.x * w12.y) + (w12.x * w3.y);
    return saturate(result / max(wSum, 1e-5));
}

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float4 cur = g_Color.SampleLevel(g_Point, uv, 0);
    if (g_Params.z > 0.5) return cur;

    float2 invSize = g_Params.xy;
    float2 mvPix = g_MV.SampleLevel(g_Point, uv, 0).xy;
    float2 prevUv = uv + mvPix * invSize;
    if (any(prevUv < 0.0) || any(prevUv > 1.0)) return cur;

    // 3x3 neighborhood YCoCg variance clipping (FSR2/TAA anti-ghosting).
    // Reuse the already-fetched center sample `cur` instead of sampling (0, 0) twice.
    float3 curYcc = RgbToYCoCg(cur.rgb);
    float3 m1 = curYcc;
    float3 m2 = curYcc * curYcc;
    float3 minC = curYcc;
    float3 maxC = curYcc;
    [unroll]
    for (int dy = -1; dy <= 1; ++dy) {
        [unroll]
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            float3 s = RgbToYCoCg(g_Color.SampleLevel(g_Point, uv + float2(dx, dy) * invSize, 0).rgb);
            m1 += s;
            m2 += s * s;
            minC = min(minC, s);
            maxC = max(maxC, s);
        }
    }
    float3 mean = m1 / 9.0;
    float3 sigma = sqrt(max(m2 / 9.0 - mean * mean, 0.0));
    float gamma = 1.25;
    float3 boxMin = max(minC, mean - gamma * sigma);
    float3 boxMax = min(maxC, mean + gamma * sigma);

    float3 histRgb = SampleHistoryCatmullRom(prevUv, invSize);
    float3 histYcc = clamp(RgbToYCoCg(histRgb), boxMin, boxMax);
    float3 clippedHist = YCoCgToRgb(histYcc);

    // Adaptive blend weight: tight accumulation when static, faster response on motion.
    float mvLen = length(mvPix);
    float alpha = lerp(0.08, 0.35, saturate(mvLen * 0.08));
    float3 outRgb = lerp(clippedHist, cur.rgb, alpha);
    return float4(outRgb, cur.a);
}
)HLSL";

// FSRAA Pass 2: AMD FidelityFX RCAS (Robust Contrast-Adaptive Sharpening).
const char* kFsraaRcasPs = R"HLSL(
Texture2D<float4> g_Color : register(t0);
SamplerState g_Linear : register(s0);
SamplerState g_Point  : register(s1);
cbuffer AAConsts : register(b0) {
    float4 g_Params;   // xy = invSize, z = sharpness (0.0..1.0)
    float4 g_MatRow0;
    float4 g_MatRow1;
    float4 g_MatRow2;
    float4 g_MatRow3;
};

float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float2 invSize = g_Params.xy;
    float4 e = g_Color.SampleLevel(g_Point, uv, 0);
    float3 b = g_Color.SampleLevel(g_Point, uv + float2( 0.0, -invSize.y), 0).rgb;
    float3 d = g_Color.SampleLevel(g_Point, uv + float2(-invSize.x,  0.0), 0).rgb;
    float3 f = g_Color.SampleLevel(g_Point, uv + float2( invSize.x,  0.0), 0).rgb;
    float3 h = g_Color.SampleLevel(g_Point, uv + float2( 0.0,  invSize.y), 0).rgb;

    float3 minRGB = min(min(min(b, d), min(f, h)), e.rgb);
    float3 maxRGB = max(max(max(b, d), max(f, h)), e.rgb);

    // RCAS adaptive lobe weight (clamped to prevent ringing on high-contrast comic outlines).
    float3 hitMin = minRGB / max(4.0 * maxRGB, 1e-5);
    float3 hitMax = (1.0 - maxRGB) / max(4.0 * minRGB - 4.0, -1e-5);
    float3 lobeRGB = max(-hitMin, hitMax);
    float lobe = max(-0.1875, min(max(lobeRGB.r, max(lobeRGB.g, lobeRGB.b)), 0.0)) * g_Params.z;

    float3 outRgb = (lobe * (b + d + f + h) + e.rgb) / (4.0 * lobe + 1.0);
    return float4(saturate(outRgb), e.a);
}
)HLSL";

struct AAConstants {
  float params[4];
  float mat[16];
};

float HaltonSeq(uint32_t index, uint32_t base) {
  float f = 1.0f;
  float r = 0.0f;
  uint32_t i = index;
  while (i > 0) {
    f /= static_cast<float>(base);
    r += f * static_cast<float>(i % base);
    i /= base;
  }
  return r;
}

ComPtr<ID3D12PipelineState> CreateFullscreenPso(ID3D12Device* dev, ID3D12RootSignature* rs,
                                                const std::vector<uint8_t>& vs,
                                                const std::vector<uint8_t>& ps,
                                                const DXGI_FORMAT* rtv_fmts, uint32_t num_rts) {
  if (vs.empty() || ps.empty()) return nullptr;
  D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
  desc.pRootSignature = rs;
  desc.VS = {vs.data(), vs.size()};
  desc.PS = {ps.data(), ps.size()};
  desc.SampleMask = UINT_MAX;
  desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  desc.NumRenderTargets = num_rts;
  for (uint32_t i = 0; i < num_rts; ++i) {
    desc.RTVFormats[i] = rtv_fmts[i];
    desc.BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  }
  desc.SampleDesc.Count = 1;
  desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  ComPtr<ID3D12PipelineState> out;
  if (FAILED(dev->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&out)))) return nullptr;
  return out;
}

}  // namespace

AAPass::~AAPass() { Shutdown(); }

void AAPass::ComputeHaltonJitter(uint64_t frame_index, float& out_x, float& out_y) {
  const uint32_t phase = static_cast<uint32_t>(frame_index % 16ull) + 1u;
  out_x = HaltonSeq(phase, 2u) - 0.5f;
  out_y = HaltonSeq(phase, 3u) - 0.5f;
}

void AAPass::ReleaseDlaaFeature() {
#if defined(CRACKDOWN2_HAS_DLSS) && CRACKDOWN2_HAS_DLSS
  if (dlss_handle_) {
    NVSDK_NGX_D3D12_ReleaseFeature(dlss_handle_);
    dlss_handle_ = nullptr;
  }
#endif
  dlss_w_ = 0;
  dlss_h_ = 0;
}

void AAPass::ReleaseXessContext() {
  xess_initialized_ = false;
  xess_w_ = 0;
  xess_h_ = 0;
}

void AAPass::ReleaseTargets() {
  ReleaseDlaaFeature();
  ReleaseXessContext();
  auto& backend = D3D12Backend::Instance();
  auto release_tex = [&](ComPtr<ID3D12Resource>& r, D3D12_RESOURCE_STATES& st) {
    if (r) backend.TrackFrameResource(std::move(r));
    st = D3D12_RESOURCE_STATE_COMMON;
  };
  release_tex(aa_output_, aa_output_state_);
  aa_output_has_uav_ = false;
  release_tex(sharp_output_, sharp_output_state_);
  release_tex(smaa_edges_, smaa_edges_state_);
  release_tex(smaa_weights_, smaa_weights_state_);
  release_tex(mv_tex_, mv_tex_state_);
  release_tex(dlaa_depth_tex_, dlaa_depth_state_);
  release_tex(fsraa_hist_[0], fsraa_hist_state_[0]);
  release_tex(fsraa_hist_[1], fsraa_hist_state_[1]);
  fsraa_hist_valid_ = false;
  cur_width_ = 0;
  cur_height_ = 0;
}

void AAPass::Shutdown() {
  ReleaseTargets();
#if defined(CRACKDOWN2_HAS_DLSS) && CRACKDOWN2_HAS_DLSS
  if (ngx_params_) {
    NVSDK_NGX_D3D12_DestroyParameters(ngx_params_);
    ngx_params_ = nullptr;
  }
  if (ngx_available_) {
    auto& backend = D3D12Backend::Instance();
    if (backend.device()) {
      NVSDK_NGX_D3D12_Shutdown1(backend.device());
    }
    ngx_available_ = false;
  }
#endif
  ngx_init_attempted_ = false;
#if defined(CRACKDOWN2_HAS_XESS) && CRACKDOWN2_HAS_XESS
  if (xess_ctx_ && g_xess_api.destroy_context) {
    g_xess_api.destroy_context(xess_ctx_);
    xess_ctx_ = nullptr;
  }
  if (xess_module_) {
    FreeLibrary(reinterpret_cast<HMODULE>(xess_module_));
    xess_module_ = nullptr;
  }
  g_xess_api.Reset();
#endif
  xess_available_ = false;
  xess_init_attempted_ = false;
  xess_fallback_logged_ = false;
  fxaa_pso_.Reset();
  smaa_edge_pso_.Reset();
  smaa_weight_pso_.Reset();
  smaa_blend_pso_.Reset();
  mv_depth_pso_.Reset();
  mv_only_pso_.Reset();
  fsraa_resolve_pso_.Reset();
  fsraa_rcas_pso_.Reset();
  root_sig_.Reset();
  fs_vs_bc_.clear();
  root_sig_ready_ = false;
}

bool AAPass::EnsureRootSigAndSamplers() {
  if (root_sig_ready_) return true;
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();
  if (!dev) return false;

  D3D12_DESCRIPTOR_RANGE r_t0{};
  r_t0.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  r_t0.NumDescriptors = 1;
  r_t0.BaseShaderRegister = 0;

  D3D12_DESCRIPTOR_RANGE r_t1{};
  r_t1.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  r_t1.NumDescriptors = 1;
  r_t1.BaseShaderRegister = 1;

  D3D12_DESCRIPTOR_RANGE r_t2{};
  r_t2.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  r_t2.NumDescriptors = 1;
  r_t2.BaseShaderRegister = 2;

  D3D12_DESCRIPTOR_RANGE r_s0{};
  r_s0.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  r_s0.NumDescriptors = 1;
  r_s0.BaseShaderRegister = 0;

  D3D12_DESCRIPTOR_RANGE r_s1{};
  r_s1.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  r_s1.NumDescriptors = 1;
  r_s1.BaseShaderRegister = 1;

  D3D12_ROOT_PARAMETER rp[6]{};
  rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  rp[0].DescriptorTable = {1, &r_t0};
  rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  rp[1].DescriptorTable = {1, &r_t1};
  rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  rp[2].DescriptorTable = {1, &r_s0};
  rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  rp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  rp[3].DescriptorTable = {1, &r_s1};
  rp[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  rp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  rp[4].Constants = {0, 0, 20};
  rp[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  rp[5].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  rp[5].DescriptorTable = {1, &r_t2};
  rp[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

  D3D12_ROOT_SIGNATURE_DESC rsd{};
  rsd.NumParameters = 6;
  rsd.pParameters = rp;
  ComPtr<ID3DBlob> sig, err;
  if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &err)) ||
      FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                                      IID_PPV_ARGS(&root_sig_)))) {
    REXLOG_ERROR("AAPass: failed to create root signature");
    return false;
  }

  fs_vs_bc_ = ShaderCache::Instance().CompileHlsl(kFullscreenVs, false);
  if (fs_vs_bc_.empty()) {
    REXLOG_ERROR("AAPass: failed to compile fullscreen VS");
    return false;
  }

  if (!linear_sampler_.valid()) {
    linear_sampler_ = backend.AllocateSampler();
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.MaxLOD = D3D12_FLOAT32_MAX;
    dev->CreateSampler(&sd, linear_sampler_.cpu);
  }
  if (!point_sampler_.valid()) {
    point_sampler_ = backend.AllocateSampler();
    D3D12_SAMPLER_DESC sd{};
    sd.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sd.MaxLOD = D3D12_FLOAT32_MAX;
    dev->CreateSampler(&sd, point_sampler_.cpu);
  }

  root_sig_ready_ = true;
  return true;
}

bool AAPass::EnsureFxaaPipeline() {
  if (fxaa_pso_) return true;
  if (!EnsureRootSigAndSamplers()) return false;
  const DXGI_FORMAT fmt_rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
  auto fxaa_ps = ShaderCache::Instance().CompileHlsl(kFxaaPs, true);
  fxaa_pso_ = CreateFullscreenPso(D3D12Backend::Instance().device(), root_sig_.Get(), fs_vs_bc_,
                                  fxaa_ps, &fmt_rgba8, 1);
  if (!fxaa_pso_) REXLOG_ERROR("AAPass: failed to compile FXAA PSO");
  return fxaa_pso_ != nullptr;
}

bool AAPass::EnsureSmaaPipelines() {
  if (smaa_edge_pso_ && smaa_weight_pso_ && smaa_blend_pso_) return true;
  if (!EnsureRootSigAndSamplers()) return false;
  auto& sc = ShaderCache::Instance();
  ID3D12Device* dev = D3D12Backend::Instance().device();
  const DXGI_FORMAT fmt_rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
  const DXGI_FORMAT fmt_rg8 = DXGI_FORMAT_R8G8_UNORM;
  if (!smaa_edge_pso_) {
    smaa_edge_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                         sc.CompileHlsl(kSmaaEdgePs, true), &fmt_rg8, 1);
  }
  if (!smaa_weight_pso_) {
    smaa_weight_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                           sc.CompileHlsl(kSmaaWeightPs, true), &fmt_rgba8, 1);
  }
  if (!smaa_blend_pso_) {
    smaa_blend_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                          sc.CompileHlsl(kSmaaBlendPs, true), &fmt_rgba8, 1);
  }
  if (!smaa_edge_pso_ || !smaa_weight_pso_ || !smaa_blend_pso_) {
    REXLOG_ERROR("AAPass: failed to compile SMAA PSOs ({}/{}/{})",
                 smaa_edge_pso_ != nullptr, smaa_weight_pso_ != nullptr, smaa_blend_pso_ != nullptr);
    return false;
  }
  return true;
}

bool AAPass::EnsureMvPipelines() {
  if (mv_depth_pso_ && mv_only_pso_) return true;
  if (!EnsureRootSigAndSamplers()) return false;
  auto& sc = ShaderCache::Instance();
  ID3D12Device* dev = D3D12Backend::Instance().device();
  const DXGI_FORMAT fmt_rg16f = DXGI_FORMAT_R16G16_FLOAT;
  const DXGI_FORMAT fmts_mv[2] = {DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32_FLOAT};
  if (!mv_depth_pso_) {
    mv_depth_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                        sc.CompileHlsl(kMotionVectorDepthPs, true), fmts_mv, 2);
  }
  if (!mv_only_pso_) {
    mv_only_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                       sc.CompileHlsl(kMotionVectorOnlyPs, true), &fmt_rg16f, 1);
  }
  if (!mv_depth_pso_ || !mv_only_pso_) {
    REXLOG_ERROR("AAPass: failed to compile MV PSOs ({}/{})",
                 mv_depth_pso_ != nullptr, mv_only_pso_ != nullptr);
    return false;
  }
  return true;
}

bool AAPass::EnsureFsraaPipelines() {
  if (fsraa_resolve_pso_ && fsraa_rcas_pso_) return true;
  if (!EnsureRootSigAndSamplers()) return false;
  auto& sc = ShaderCache::Instance();
  ID3D12Device* dev = D3D12Backend::Instance().device();
  const DXGI_FORMAT fmt_rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
  if (!fsraa_resolve_pso_) {
    fsraa_resolve_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                             sc.CompileHlsl(kFsraaResolvePs, true), &fmt_rgba8, 1);
  }
  if (!fsraa_rcas_pso_) {
    fsraa_rcas_pso_ = CreateFullscreenPso(dev, root_sig_.Get(), fs_vs_bc_,
                                          sc.CompileHlsl(kFsraaRcasPs, true), &fmt_rgba8, 1);
  }
  if (!fsraa_resolve_pso_ || !fsraa_rcas_pso_) {
    REXLOG_ERROR("AAPass: failed to compile FSRAA PSOs ({}/{})",
                 fsraa_resolve_pso_ != nullptr, fsraa_rcas_pso_ != nullptr);
    return false;
  }
  return true;
}

bool AAPass::EnsureRcasPipeline() {
  if (fsraa_rcas_pso_) return true;
  if (!EnsureRootSigAndSamplers()) return false;
  const DXGI_FORMAT fmt_rgba8 = DXGI_FORMAT_R8G8B8A8_UNORM;
  fsraa_rcas_pso_ = CreateFullscreenPso(D3D12Backend::Instance().device(), root_sig_.Get(),
                                        fs_vs_bc_,
                                        ShaderCache::Instance().CompileHlsl(kFsraaRcasPs, true),
                                        &fmt_rgba8, 1);
  if (!fsraa_rcas_pso_) REXLOG_ERROR("AAPass: failed to compile RCAS PSO");
  return fsraa_rcas_pso_ != nullptr;
}

bool AAPass::EnsureTargets(uint32_t width, uint32_t height, bool need_smaa, bool need_mv,
                           bool need_dlaa_depth, bool need_fsraa, bool need_sharp, bool need_uav) {
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();
  if (!dev || width == 0 || height == 0) return false;

  if (cur_width_ != width || cur_height_ != height) {
    // Only release NGX DLAA feature here if GPU is idle (no open command list).
    if (!backend.frame_open()) {
      ReleaseTargets();
    } else {
      auto release_tex = [&](ComPtr<ID3D12Resource>& r, D3D12_RESOURCE_STATES& st) {
        if (r) backend.TrackFrameResource(std::move(r));
        st = D3D12_RESOURCE_STATE_COMMON;
      };
      release_tex(aa_output_, aa_output_state_);
      aa_output_has_uav_ = false;
      release_tex(sharp_output_, sharp_output_state_);
      release_tex(smaa_edges_, smaa_edges_state_);
      release_tex(smaa_weights_, smaa_weights_state_);
      release_tex(mv_tex_, mv_tex_state_);
      release_tex(dlaa_depth_tex_, dlaa_depth_state_);
      release_tex(fsraa_hist_[0], fsraa_hist_state_[0]);
      release_tex(fsraa_hist_[1], fsraa_hist_state_[1]);
      fsraa_hist_valid_ = false;
    }
    cur_width_ = width;
    cur_height_ = height;
  }

  auto make_tex = [&](ComPtr<ID3D12Resource>& res, D3D12_RESOURCE_STATES& state,
                      DescriptorHandle& rtv, DescriptorHandle* srv, DXGI_FORMAT fmt,
                      D3D12_RESOURCE_FLAGS flags) -> bool {
    if (res) return true;
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = width;
    rd.Height = height;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = fmt;
    rd.SampleDesc.Count = 1;
    rd.Flags = flags;
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                            D3D12_RESOURCE_STATE_COMMON, nullptr,
                                            IID_PPV_ARGS(&res)))) {
      return false;
    }
    state = D3D12_RESOURCE_STATE_COMMON;
    if (!rtv.valid()) rtv = backend.AllocateRtv();
    dev->CreateRenderTargetView(res.Get(), nullptr, rtv.cpu);
    if (srv) {
      if (!srv->valid()) *srv = backend.AllocateSrv();
      D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
      srvd.Format = fmt;
      srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
      srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
      srvd.Texture2D.MipLevels = 1;
      dev->CreateShaderResourceView(res.Get(), &srvd, srv->cpu);
    }
    return true;
  };

  if (need_uav && aa_output_ && !aa_output_has_uav_) {
    backend.TrackFrameResource(std::move(aa_output_));
    aa_output_state_ = D3D12_RESOURCE_STATE_COMMON;
  }
  const D3D12_RESOURCE_FLAGS aa_out_flags =
      D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET |
      (need_uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE);
  const bool creating_aa_out = (aa_output_ == nullptr);
  if (!make_tex(aa_output_, aa_output_state_, aa_output_rtv_, &aa_output_srv_,
                DXGI_FORMAT_R8G8B8A8_UNORM, aa_out_flags)) {
    return false;
  }
  if (creating_aa_out) {
    aa_output_has_uav_ = need_uav;
  }

  if (need_sharp) {
    if (!make_tex(sharp_output_, sharp_output_state_, sharp_output_rtv_, &sharp_output_srv_,
                  DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
      return false;
    }
  }

  if (need_smaa) {
    if (!make_tex(smaa_edges_, smaa_edges_state_, smaa_edges_rtv_, &smaa_edges_srv_,
                  DXGI_FORMAT_R8G8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
      return false;
    }
    if (!make_tex(smaa_weights_, smaa_weights_state_, smaa_weights_rtv_, &smaa_weights_srv_,
                  DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
      return false;
    }
  }

  if (need_mv) {
    if (!make_tex(mv_tex_, mv_tex_state_, mv_tex_rtv_, &mv_tex_srv_, DXGI_FORMAT_R16G16_FLOAT,
                  D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
      return false;
    }
  }

  if (need_dlaa_depth) {
    if (!make_tex(dlaa_depth_tex_, dlaa_depth_state_, dlaa_depth_rtv_, nullptr,
                  DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
      return false;
    }
  }

  if (need_fsraa) {
    for (int i = 0; i < 2; ++i) {
      if (!make_tex(fsraa_hist_[i], fsraa_hist_state_[i], fsraa_hist_rtv_[i], &fsraa_hist_srv_[i],
                    DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
        return false;
      }
    }
  }

  return true;
}

bool AAPass::EnsureNgxInitialized() {
  if (ngx_init_attempted_) return ngx_available_;
  ngx_init_attempted_ = true;

#if defined(CRACKDOWN2_HAS_DLSS) && CRACKDOWN2_HAS_DLSS
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();
  if (!dev) return false;

  // Use exe directory as NGX data path so nvngx_dlss.dll placed next to crackdown2.exe is found.
  wchar_t exe_dir[MAX_PATH]{};
  DWORD len = GetModuleFileNameW(nullptr, exe_dir, MAX_PATH);
  if (len > 0 && len < MAX_PATH) {
    for (DWORD i = len; i > 0; --i) {
      if (exe_dir[i - 1] == L'\\' || exe_dir[i - 1] == L'/') {
        exe_dir[i - 1] = L'\0';
        break;
      }
    }
  } else {
    wcscpy_s(exe_dir, L".");
  }

  const wchar_t* search_paths[1] = {exe_dir};
  NVSDK_NGX_FeatureCommonInfo common_info{};
  common_info.PathListInfo.Path = search_paths;
  common_info.PathListInfo.Length = 1;

  // Standard custom-engine NGX initialization with a deterministic project GUID.
  static constexpr const char* kProjectId = "c2a8b140-4d53-08bc-9e21-7a6b4c3d2e1f";
  NVSDK_NGX_Result res = NVSDK_NGX_D3D12_Init_with_ProjectID(
      kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", exe_dir, dev, &common_info,
      NVSDK_NGX_Version_API);
  if (NVSDK_NGX_FAILED(res)) {
    REXLOG_WARN("AAPass: NVIDIA NGX D3D12 init failed (0x{:08X}); DLAA unavailable on this GPU/driver",
                static_cast<uint32_t>(res));
    return false;
  }

  res = NVSDK_NGX_D3D12_GetCapabilityParameters(&ngx_params_);
  if (NVSDK_NGX_FAILED(res) || !ngx_params_) {
    REXLOG_WARN("AAPass: NVIDIA NGX GetCapabilityParameters failed (0x{:08X})",
                static_cast<uint32_t>(res));
    NVSDK_NGX_D3D12_Shutdown1(dev);
    return false;
  }

  int dlss_avail = 0;
  res = ngx_params_->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &dlss_avail);
  if (NVSDK_NGX_FAILED(res) || !dlss_avail) {
    REXLOG_WARN("AAPass: NVIDIA DLSS/DLAA not supported on this GPU (avail={})", dlss_avail);
    NVSDK_NGX_D3D12_DestroyParameters(ngx_params_);
    ngx_params_ = nullptr;
    NVSDK_NGX_D3D12_Shutdown1(dev);
    return false;
  }

  ngx_available_ = true;
  REXLOG_INFO("AAPass: NVIDIA RTX DLAA (NGX SuperSampling) initialized successfully");
  return true;
#else
  return false;
#endif
}

bool AAPass::IsDlaaAvailable() { return EnsureNgxInitialized(); }

bool AAPass::EnsureDlaaFeature(ReplayCmdList* /*cmd*/, uint32_t width, uint32_t height) {
#if defined(CRACKDOWN2_HAS_DLSS) && CRACKDOWN2_HAS_DLSS
  if (!EnsureNgxInitialized() || !ngx_params_) return false;
  if (dlss_handle_ && dlss_w_ == width && dlss_h_ == height) return true;

  if (dlss_handle_) {
    // Never destroy an active NGX feature mid-frame while a previous frame may still reference it.
    if (D3D12Backend::Instance().frame_open()) return false;
    ReleaseDlaaFeature();
  }

  NVSDK_NGX_DLSS_Create_Params cp{};
  cp.Feature.InWidth = width;
  cp.Feature.InHeight = height;
  cp.Feature.InTargetWidth = width;
  cp.Feature.InTargetHeight = height;
  cp.Feature.InPerfQualityValue = NVSDK_NGX_PerfQuality_Value_DLAA;
  cp.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes |
                            NVSDK_NGX_DLSS_Feature_Flags_DepthInverted |
                            NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;

  auto& backend = D3D12Backend::Instance();
  NVSDK_NGX_Result res = NVSDK_NGX_Result_Fail;
  backend.SubmitCallback([&](ID3D12GraphicsCommandList* raw_cmd) {
    res = NGX_D3D12_CREATE_DLSS_EXT(raw_cmd, 1, 1, &dlss_handle_, ngx_params_, &cp);
  });
  backend.DrainRenderThread();
  if (NVSDK_NGX_FAILED(res) || !dlss_handle_) {
    REXLOG_WARN("AAPass: NGX_D3D12_CREATE_DLSS_EXT failed for {}x{} (0x{:08X})", width, height,
                static_cast<uint32_t>(res));
    dlss_handle_ = nullptr;
    return false;
  }
  dlss_w_ = width;
  dlss_h_ = height;
  REXLOG_INFO("AAPass: created NVIDIA DLAA feature ({}x{})", width, height);
  return true;
#else
  (void)width;
  (void)height;
  return false;
#endif
}

void AAPass::RunFxaa(ReplayCmdList* cmd, const AAPassInputs& inputs) {
  auto& backend = D3D12Backend::Instance();
  backend.TransitionResource(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
  aa_output_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;

  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());
  cmd->SetPipelineState(fxaa_pso_.Get());
  cmd->OMSetRenderTargets(1, &aa_output_rtv_.cpu, FALSE, nullptr);

  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(inputs.width),
                    static_cast<float>(inputs.height), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(inputs.width), static_cast<LONG>(inputs.height)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);

  AAConstants cb{};
  cb.params[0] = 1.0f / static_cast<float>(inputs.width);
  cb.params[1] = 1.0f / static_cast<float>(inputs.height);
  cb.params[2] = static_cast<float>(inputs.width);
  cb.params[3] = static_cast<float>(inputs.height);

  cmd->SetGraphicsRootDescriptorTable(0, inputs.color_srv.gpu);
  cmd->SetGraphicsRootDescriptorTable(2, linear_sampler_.gpu);
  cmd->SetGraphicsRootDescriptorTable(3, point_sampler_.gpu);
  cmd->SetGraphicsRoot32BitConstants(4, 4, cb.params, 0);
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cmd->DrawInstanced(3, 1, 0, 0);

  backend.TransitionResource(aa_output_.Get(), aa_output_state_,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  aa_output_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

void AAPass::RunSmaa(ReplayCmdList* cmd, const AAPassInputs& inputs) {
  auto& backend = D3D12Backend::Instance();
  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());

  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(inputs.width),
                    static_cast<float>(inputs.height), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(inputs.width), static_cast<LONG>(inputs.height)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);

  AAConstants cb{};
  cb.params[0] = 1.0f / static_cast<float>(inputs.width);
  cb.params[1] = 1.0f / static_cast<float>(inputs.height);
  cb.params[2] = static_cast<float>(inputs.width);
  cb.params[3] = static_cast<float>(inputs.height);

  auto emit_barriers = [&](std::initializer_list<D3D12_RESOURCE_BARRIER> list) {
    if (list.size() == 0) return;
    D3D12_RESOURCE_BARRIER buf[4]{};
    UINT n = 0;
    for (const auto& b : list) {
      if (b.Transition.StateBefore != b.Transition.StateAfter) buf[n++] = b;
    }
    if (n > 0) cmd->ResourceBarrier(n, buf);
  };
  auto make_bar = [](ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return b;
  };

  cmd->SetGraphicsRootDescriptorTable(2, linear_sampler_.gpu);
  cmd->SetGraphicsRootDescriptorTable(3, point_sampler_.gpu);
  cmd->SetGraphicsRoot32BitConstants(4, 4, cb.params, 0);
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  // Pass 1: Edge Detection
  backend.TransitionResource(smaa_edges_.Get(), smaa_edges_state_,
                             D3D12_RESOURCE_STATE_RENDER_TARGET);
  smaa_edges_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
  cmd->OMSetRenderTargets(1, &smaa_edges_rtv_.cpu, FALSE, nullptr);
  cmd->SetPipelineState(smaa_edge_pso_.Get());
  cmd->SetGraphicsRootDescriptorTable(0, inputs.color_srv.gpu);
  cmd->DrawInstanced(3, 1, 0, 0);

  // Pass 2: Blending Weight Calculation
  emit_barriers({
      make_bar(smaa_edges_.Get(), smaa_edges_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
      make_bar(smaa_weights_.Get(), smaa_weights_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
  });
  smaa_edges_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  smaa_weights_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
  cmd->OMSetRenderTargets(1, &smaa_weights_rtv_.cpu, FALSE, nullptr);
  cmd->SetPipelineState(smaa_weight_pso_.Get());
  cmd->SetGraphicsRootDescriptorTable(0, smaa_edges_srv_.gpu);
  cmd->DrawInstanced(3, 1, 0, 0);

  // Pass 3: Neighborhood Blending
  emit_barriers({
      make_bar(smaa_weights_.Get(), smaa_weights_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
      make_bar(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
  });
  smaa_weights_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  aa_output_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
  cmd->OMSetRenderTargets(1, &aa_output_rtv_.cpu, FALSE, nullptr);
  cmd->SetPipelineState(smaa_blend_pso_.Get());
  cmd->SetGraphicsRootDescriptorTable(0, inputs.color_srv.gpu);
  cmd->SetGraphicsRootDescriptorTable(1, smaa_weights_srv_.gpu);
  cmd->DrawInstanced(3, 1, 0, 0);
  backend.TransitionResource(aa_output_.Get(), aa_output_state_,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  aa_output_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

bool AAPass::RunDlaa(ReplayCmdList* cmd, const AAPassInputs& inputs) {
#if defined(CRACKDOWN2_HAS_DLSS) && CRACKDOWN2_HAS_DLSS
  if (!EnsureDlaaFeature(cmd, inputs.width, inputs.height)) {
    return false;
  }
  if (!EnsureTargets(inputs.width, inputs.height, false, true, true, false, false, true)) {
    return false;
  }

  auto& backend = D3D12Backend::Instance();
  auto make_bar = [](ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return b;
  };
  auto emit_barriers = [&](std::initializer_list<D3D12_RESOURCE_BARRIER> list) {
    D3D12_RESOURCE_BARRIER buf[4]{};
    UINT n = 0;
    for (const auto& b : list) {
      if (b.Transition.StateBefore != b.Transition.StateAfter) buf[n++] = b;
    }
    if (n > 0) cmd->ResourceBarrier(n, buf);
  };

  // Pass 1: Synthesize pixel-space motion vectors + clean single-plane R32_FLOAT depth.
  emit_barriers({
      make_bar(mv_tex_.Get(), mv_tex_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
      make_bar(dlaa_depth_tex_.Get(), dlaa_depth_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
  });
  mv_tex_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
  dlaa_depth_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;

  const bool has_depth = (inputs.depth_res != nullptr && inputs.depth_srv.valid() &&
                          inputs.has_valid_reproj);
  if (!has_depth) {
    static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    cmd->ClearRenderTargetView(mv_tex_rtv_.cpu, kZero, 0, nullptr);
    cmd->ClearRenderTargetView(dlaa_depth_rtv_.cpu, kZero, 0, nullptr);
  } else {
    backend.SetDescriptorHeapsIfChanged();
    cmd->SetGraphicsRootSignature(root_sig_.Get());
    cmd->SetPipelineState(mv_depth_pso_.Get());

    D3D12_CPU_DESCRIPTOR_HANDLE rtvs[2] = {mv_tex_rtv_.cpu, dlaa_depth_rtv_.cpu};
    cmd->OMSetRenderTargets(2, rtvs, FALSE, nullptr);

    D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(inputs.width),
                      static_cast<float>(inputs.height), 0.0f, 1.0f};
    D3D12_RECT sc{0, 0, static_cast<LONG>(inputs.width), static_cast<LONG>(inputs.height)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);

    AAConstants cb{};
    cb.params[0] = 1.0f / static_cast<float>(inputs.width);
    cb.params[1] = 1.0f / static_cast<float>(inputs.height);
    cb.params[2] = static_cast<float>(inputs.width);
    cb.params[3] = static_cast<float>(inputs.height);
    std::memcpy(cb.mat, inputs.cur_to_prev_clip, sizeof(cb.mat));

    cmd->SetGraphicsRootDescriptorTable(0, inputs.depth_srv.gpu);
    cmd->SetGraphicsRootDescriptorTable(2, linear_sampler_.gpu);
    cmd->SetGraphicsRootDescriptorTable(3, point_sampler_.gpu);
    cmd->SetGraphicsRoot32BitConstants(4, 20, &cb, 0);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(3, 1, 0, 0);
  }

  // Transition inputs to NON_PIXEL_SHADER_RESOURCE (DLSS runs on compute) and output to UAV.
  backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAaMvEnd);
  emit_barriers({
      make_bar(mv_tex_.Get(), mv_tex_state_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
      make_bar(dlaa_depth_tex_.Get(), dlaa_depth_state_,
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
      make_bar(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
      make_bar(inputs.color_res, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
  });
  mv_tex_state_ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  dlaa_depth_state_ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  aa_output_state_ = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

  NVSDK_NGX_D3D12_DLSS_Eval_Params ep{};
  ep.Feature.pInColor = inputs.color_res;
  ep.Feature.pInOutput = aa_output_.Get();
  ep.Feature.InSharpness = 0.0f;
  ep.pInDepth = dlaa_depth_tex_.Get();
  ep.pInMotionVectors = mv_tex_.Get();
  ep.InJitterOffsetX = has_depth ? inputs.jitter_x : 0.0f;
  ep.InJitterOffsetY = has_depth ? inputs.jitter_y : 0.0f;
  ep.InMVScaleX = 1.0f;
  ep.InMVScaleY = 1.0f;
  ep.InReset = (inputs.reset_history || !has_depth) ? 1 : 0;
  ep.InRenderSubrectDimensions.Width = inputs.width;
  ep.InRenderSubrectDimensions.Height = inputs.height;

  auto* dlss_handle = dlss_handle_;
  auto* ngx_params = ngx_params_;
  const bool inline_cb = backend.IsOnReplayWorker() || !backend.render_thread_enabled();
  bool eval_ok = true;
  if (inline_cb) {
    eval_ok = false;
    backend.SubmitCallback([dlss_handle, ngx_params, ep, &eval_ok](ID3D12GraphicsCommandList* raw_cmd) {
      NVSDK_NGX_D3D12_DLSS_Eval_Params eval_params = ep;
      NVSDK_NGX_Result res =
          NGX_D3D12_EVALUATE_DLSS_EXT(raw_cmd, dlss_handle, ngx_params, &eval_params);
      D3D12Backend::Instance().InvalidateDescriptorHeaps();
      if (NVSDK_NGX_FAILED(res)) {
        static int s_dlss_warn = 0;
        if (s_dlss_warn < 5) {
          ++s_dlss_warn;
          REXLOG_WARN("AAPass: NGX_D3D12_EVALUATE_DLSS_EXT failed (0x{:08X})",
                      static_cast<uint32_t>(res));
        }
      } else {
        eval_ok = true;
      }
    });
  } else {
    backend.SubmitCallback([dlss_handle, ngx_params, ep](ID3D12GraphicsCommandList* raw_cmd) {
      NVSDK_NGX_D3D12_DLSS_Eval_Params eval_params = ep;
      NVSDK_NGX_Result res =
          NGX_D3D12_EVALUATE_DLSS_EXT(raw_cmd, dlss_handle, ngx_params, &eval_params);
      D3D12Backend::Instance().InvalidateDescriptorHeaps();
      if (NVSDK_NGX_FAILED(res)) {
        static int s_dlss_warn = 0;
        if (s_dlss_warn < 5) {
          ++s_dlss_warn;
          REXLOG_WARN("AAPass: NGX_D3D12_EVALUATE_DLSS_EXT failed (0x{:08X})",
                      static_cast<uint32_t>(res));
        }
      }
    });
  }
  backend.InvalidateDescriptorHeaps();
  emit_barriers({
      make_bar(inputs.color_res, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
      make_bar(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
  });
  aa_output_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  return eval_ok;
#else
  (void)cmd;
  (void)inputs;
  return false;
#endif
}

void AAPass::RunFsraa(ReplayCmdList* cmd, const AAPassInputs& inputs) {
  auto& backend = D3D12Backend::Instance();
  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());

  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(inputs.width),
                    static_cast<float>(inputs.height), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(inputs.width), static_cast<LONG>(inputs.height)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);
  cmd->SetGraphicsRootDescriptorTable(2, linear_sampler_.gpu);
  cmd->SetGraphicsRootDescriptorTable(3, point_sampler_.gpu);
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

  auto make_bar = [](ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return b;
  };
  auto emit_barriers = [&](std::initializer_list<D3D12_RESOURCE_BARRIER> list) {
    D3D12_RESOURCE_BARRIER buf[4]{};
    UINT n = 0;
    for (const auto& b : list) {
      if (b.Transition.StateBefore != b.Transition.StateAfter) buf[n++] = b;
    }
    if (n > 0) cmd->ResourceBarrier(n, buf);
  };

  const bool has_depth = (inputs.depth_res != nullptr && inputs.depth_srv.valid() &&
                          inputs.has_valid_reproj);
  const uint32_t prev_idx = fsraa_hist_idx_;
  const uint32_t cur_idx = prev_idx ^ 1u;
  const bool reset = inputs.reset_history || !fsraa_hist_valid_ || !has_depth;

  AAConstants cb{};
  cb.params[0] = 1.0f / static_cast<float>(inputs.width);
  cb.params[1] = 1.0f / static_cast<float>(inputs.height);

  // Pass 1: Synthesize pixel-space camera-reprojection motion vectors (1-RT mv_tex_ only).
  // Skipped entirely on history reset frames since Pass 2 returns `cur` directly.
  if (!reset) {
    backend.TransitionResource(mv_tex_.Get(), mv_tex_state_, D3D12_RESOURCE_STATE_RENDER_TARGET);
    mv_tex_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;

    cmd->OMSetRenderTargets(1, &mv_tex_rtv_.cpu, FALSE, nullptr);
    cmd->SetPipelineState(mv_only_pso_.Get());

    cb.params[2] = static_cast<float>(inputs.width);
    cb.params[3] = static_cast<float>(inputs.height);
    std::memcpy(cb.mat, inputs.cur_to_prev_clip, sizeof(cb.mat));
    cmd->SetGraphicsRootDescriptorTable(0, inputs.depth_srv.gpu);
    cmd->SetGraphicsRoot32BitConstants(4, 20, &cb, 0);
    cmd->DrawInstanced(3, 1, 0, 0);

    emit_barriers({
        make_bar(mv_tex_.Get(), mv_tex_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        make_bar(fsraa_hist_[prev_idx].Get(), fsraa_hist_state_[prev_idx],
                 D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
        make_bar(fsraa_hist_[cur_idx].Get(), fsraa_hist_state_[cur_idx],
                 D3D12_RESOURCE_STATE_RENDER_TARGET),
    });
    mv_tex_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    fsraa_hist_state_[prev_idx] = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    fsraa_hist_state_[cur_idx] = D3D12_RESOURCE_STATE_RENDER_TARGET;
  } else {
    backend.TransitionResource(fsraa_hist_[cur_idx].Get(), fsraa_hist_state_[cur_idx],
                               D3D12_RESOURCE_STATE_RENDER_TARGET);
    fsraa_hist_state_[cur_idx] = D3D12_RESOURCE_STATE_RENDER_TARGET;
  }

  // Pass 2: FSRAA Temporal Resolve -> fsraa_hist_[cur_idx]
  cmd->OMSetRenderTargets(1, &fsraa_hist_rtv_[cur_idx].cpu, FALSE, nullptr);
  cmd->SetPipelineState(fsraa_resolve_pso_.Get());
  cb.params[2] = reset ? 1.0f : 0.0f;
  cb.params[3] = 0.0f;
  cmd->SetGraphicsRootDescriptorTable(0, inputs.color_srv.gpu);
  cmd->SetGraphicsRootDescriptorTable(1, reset ? inputs.color_srv.gpu : fsraa_hist_srv_[prev_idx].gpu);
  cmd->SetGraphicsRootDescriptorTable(5, reset ? inputs.color_srv.gpu : mv_tex_srv_.gpu);
  cmd->SetGraphicsRoot32BitConstants(4, 4, cb.params, 0);
  cmd->DrawInstanced(3, 1, 0, 0);

  // Pass 3: FidelityFX RCAS sharpening (fsraa_hist_[cur_idx] -> aa_output_)
  emit_barriers({
      make_bar(fsraa_hist_[cur_idx].Get(), fsraa_hist_state_[cur_idx],
               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
      make_bar(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
  });
  fsraa_hist_state_[cur_idx] = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  aa_output_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
  fsraa_hist_idx_ = cur_idx;
  fsraa_hist_valid_ = true;

  cmd->OMSetRenderTargets(1, &aa_output_rtv_.cpu, FALSE, nullptr);
  cmd->SetPipelineState(fsraa_rcas_pso_.Get());
  cb.params[2] = std::clamp(inputs.sharpness, 0.0f, 1.0f);  // User RCAS sharpness (0 = neutral)
  cb.params[3] = 0.0f;
  cmd->SetGraphicsRootDescriptorTable(0, fsraa_hist_srv_[cur_idx].gpu);
  cmd->SetGraphicsRoot32BitConstants(4, 4, cb.params, 0);
  cmd->DrawInstanced(3, 1, 0, 0);

  backend.TransitionResource(aa_output_.Get(), aa_output_state_,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  aa_output_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

bool AAPass::IsXessAvailable() { return EnsureXessInitialized(); }

bool AAPass::EnsureXessInitialized() {
  if (xess_init_attempted_) return xess_available_;
  xess_init_attempted_ = true;

#if defined(CRACKDOWN2_HAS_XESS) && CRACKDOWN2_HAS_XESS
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();
  if (!dev) return false;

  // Prefer libxess.dll next to ProjectSunburst-Game.exe, then fall back to the default search path.
  wchar_t dll_path[MAX_PATH]{};
  HMODULE mod = nullptr;
  DWORD len = GetModuleFileNameW(nullptr, dll_path, MAX_PATH);
  if (len > 0 && len < MAX_PATH) {
    for (DWORD i = len; i > 0; --i) {
      if (dll_path[i - 1] == L'\\' || dll_path[i - 1] == L'/') {
        dll_path[i] = L'\0';
        break;
      }
    }
    wcscat_s(dll_path, L"libxess.dll");
    mod = LoadLibraryW(dll_path);
  }
  if (!mod) {
    mod = LoadLibraryW(L"libxess.dll");
  }
  if (!mod) {
    REXLOG_WARN("AAPass: libxess.dll not found; Intel XeSS AA unavailable (err={})",
                GetLastError());
    return false;
  }

  auto load_sym = [&](auto& fn, const char* name) {
    using Fn = std::remove_reference_t<decltype(fn)>;
    fn = reinterpret_cast<Fn>(GetProcAddress(mod, name));
  };
  g_xess_api.Reset();
  load_sym(g_xess_api.get_version, "xessGetVersion");
  load_sym(g_xess_api.set_logging_callback, "xessSetLoggingCallback");
  load_sym(g_xess_api.is_optimal_driver, "xessIsOptimalDriver");
  load_sym(g_xess_api.destroy_context, "xessDestroyContext");
  load_sym(g_xess_api.d3d12_create_context, "xessD3D12CreateContext");
  load_sym(g_xess_api.d3d12_init, "xessD3D12Init");
  load_sym(g_xess_api.d3d12_execute, "xessD3D12Execute");
  if (!g_xess_api.Complete()) {
    REXLOG_WARN("AAPass: libxess.dll is missing required D3D12 exports; Intel XeSS AA unavailable");
    FreeLibrary(mod);
    g_xess_api.Reset();
    return false;
  }

  xess_context_handle_t ctx = nullptr;
  xess_result_t res = g_xess_api.d3d12_create_context(dev, &ctx);
  if (res < XESS_RESULT_SUCCESS || !ctx) {
    REXLOG_WARN("AAPass: xessD3D12CreateContext failed ({}); Intel XeSS AA unavailable on this GPU/driver",
                static_cast<int>(res));
    FreeLibrary(mod);
    g_xess_api.Reset();
    return false;
  }

  if (g_xess_api.set_logging_callback) {
    g_xess_api.set_logging_callback(ctx, XESS_LOGGING_LEVEL_WARNING, &XessLogCallback);
  }
  if (g_xess_api.is_optimal_driver) {
    xess_result_t drv = g_xess_api.is_optimal_driver(ctx);
    if (drv == XESS_RESULT_WARNING_OLD_DRIVER) {
      REXLOG_WARN("AAPass: outdated GPU driver reported by Intel XeSS; newer driver recommended");
    }
  }

  xess_version_t ver{};
  if (g_xess_api.get_version && g_xess_api.get_version(&ver) >= XESS_RESULT_SUCCESS) {
    REXLOG_INFO("AAPass: Intel XeSS Native AA initialized (SDK {}.{}.{})",
                ver.major, ver.minor, ver.patch);
  } else {
    REXLOG_INFO("AAPass: Intel XeSS Native AA initialized");
  }

  xess_module_ = mod;
  xess_ctx_ = ctx;
  xess_available_ = true;
  return true;
#else
  return false;
#endif
}

bool AAPass::EnsureXessFeature(uint32_t width, uint32_t height) {
#if defined(CRACKDOWN2_HAS_XESS) && CRACKDOWN2_HAS_XESS
  if (!EnsureXessInitialized() || !xess_ctx_) return false;
  if (xess_initialized_ && xess_w_ == width && xess_h_ == height) return true;

  if (xess_initialized_) {
    // Never re-initialize an active XeSS context while an in-flight frame may still reference it.
    if (D3D12Backend::Instance().frame_open()) return false;
    xess_initialized_ = false;
  }

  xess_d3d12_init_params_t init_params{};
  init_params.outputResolution.x = width;
  init_params.outputResolution.y = height;
  init_params.qualitySetting = XESS_QUALITY_SETTING_AA;
  // Crackdown 2 uses inverted depth and the pre-HUD resolved buffer is LDR R8G8B8A8_UNORM.
  // Per Intel's guide, leave auto-exposure off for LDR inputs and pass exposureScale = 1.0f.
  // Leaving HIGH_RES_MV off lets XeSS perform depth-aware motion-vector dilation internally.
  init_params.initFlags = XESS_INIT_FLAG_INVERTED_DEPTH | XESS_INIT_FLAG_LDR_INPUT_COLOR;

  xess_result_t res = g_xess_api.d3d12_init(xess_ctx_, &init_params);
  if (res < XESS_RESULT_SUCCESS) {
    REXLOG_WARN("AAPass: xessD3D12Init (AA, {}x{}) failed ({})", width, height,
                static_cast<int>(res));
    return false;
  }

  xess_w_ = width;
  xess_h_ = height;
  xess_initialized_ = true;
  REXLOG_INFO("AAPass: initialized Intel XeSS Native AA ({}x{})", width, height);
  return true;
#else
  (void)width;
  (void)height;
  return false;
#endif
}

bool AAPass::RunXess(ReplayCmdList* cmd, const AAPassInputs& inputs) {
#if defined(CRACKDOWN2_HAS_XESS) && CRACKDOWN2_HAS_XESS
  if (!EnsureXessFeature(inputs.width, inputs.height)) {
    return false;
  }
  if (!EnsureTargets(inputs.width, inputs.height, false, true, true, false, false, true)) {
    return false;
  }

  auto& backend = D3D12Backend::Instance();
  auto make_bar = [](ID3D12Resource* r, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    return b;
  };
  auto emit_barriers = [&](std::initializer_list<D3D12_RESOURCE_BARRIER> list) {
    D3D12_RESOURCE_BARRIER buf[4]{};
    UINT n = 0;
    for (const auto& b : list) {
      if (b.Transition.StateBefore != b.Transition.StateAfter) buf[n++] = b;
    }
    if (n > 0) cmd->ResourceBarrier(n, buf);
  };

  // Pass 1: Synthesize pixel-space camera reprojection motion vectors + clean R32_FLOAT depth.
  emit_barriers({
      make_bar(mv_tex_.Get(), mv_tex_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
      make_bar(dlaa_depth_tex_.Get(), dlaa_depth_state_, D3D12_RESOURCE_STATE_RENDER_TARGET),
  });
  mv_tex_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;
  dlaa_depth_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;

  const bool has_depth = (inputs.depth_res != nullptr && inputs.depth_srv.valid() &&
                          inputs.has_valid_reproj);
  if (!has_depth) {
    static constexpr float kZero[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    cmd->ClearRenderTargetView(mv_tex_rtv_.cpu, kZero, 0, nullptr);
    cmd->ClearRenderTargetView(dlaa_depth_rtv_.cpu, kZero, 0, nullptr);
  } else {
    backend.SetDescriptorHeapsIfChanged();
    cmd->SetGraphicsRootSignature(root_sig_.Get());
    cmd->SetPipelineState(mv_depth_pso_.Get());

    D3D12_CPU_DESCRIPTOR_HANDLE rtvs[2] = {mv_tex_rtv_.cpu, dlaa_depth_rtv_.cpu};
    cmd->OMSetRenderTargets(2, rtvs, FALSE, nullptr);

    D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(inputs.width),
                      static_cast<float>(inputs.height), 0.0f, 1.0f};
    D3D12_RECT sc{0, 0, static_cast<LONG>(inputs.width), static_cast<LONG>(inputs.height)};
    cmd->RSSetViewports(1, &vp);
    cmd->RSSetScissorRects(1, &sc);

    AAConstants cb{};
    cb.params[0] = 1.0f / static_cast<float>(inputs.width);
    cb.params[1] = 1.0f / static_cast<float>(inputs.height);
    cb.params[2] = static_cast<float>(inputs.width);
    cb.params[3] = static_cast<float>(inputs.height);
    std::memcpy(cb.mat, inputs.cur_to_prev_clip, sizeof(cb.mat));

    cmd->SetGraphicsRootDescriptorTable(0, inputs.depth_srv.gpu);
    cmd->SetGraphicsRootDescriptorTable(2, linear_sampler_.gpu);
    cmd->SetGraphicsRootDescriptorTable(3, point_sampler_.gpu);
    cmd->SetGraphicsRoot32BitConstants(4, 20, &cb, 0);
    cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmd->DrawInstanced(3, 1, 0, 0);
  }

  // Transition inputs to NON_PIXEL_SHADER_RESOURCE and output to UNORDERED_ACCESS for XeSS.
  emit_barriers({
      make_bar(mv_tex_.Get(), mv_tex_state_, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
      make_bar(dlaa_depth_tex_.Get(), dlaa_depth_state_,
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
      make_bar(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
      make_bar(inputs.color_res, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
  });
  mv_tex_state_ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  dlaa_depth_state_ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  aa_output_state_ = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

  xess_d3d12_execute_params_t ep{};
  ep.pColorTexture = inputs.color_res;
  ep.pVelocityTexture = mv_tex_.Get();
  ep.pDepthTexture = dlaa_depth_tex_.Get();
  ep.pOutputTexture = aa_output_.Get();
  ep.jitterOffsetX = has_depth ? inputs.jitter_x : 0.0f;
  ep.jitterOffsetY = has_depth ? inputs.jitter_y : 0.0f;
  ep.exposureScale = 1.0f;
  ep.resetHistory = (inputs.reset_history || !has_depth) ? 1u : 0u;
  ep.inputWidth = inputs.width;
  ep.inputHeight = inputs.height;

  auto* xess_ctx = xess_ctx_;
  const bool inline_cb = backend.IsOnReplayWorker() || !backend.render_thread_enabled();
  bool eval_ok = true;
  if (inline_cb) {
    eval_ok = false;
    backend.SubmitCallback([xess_ctx, ep, &eval_ok](ID3D12GraphicsCommandList* raw_cmd) {
      xess_d3d12_execute_params_t exec_params = ep;
      xess_result_t res = g_xess_api.d3d12_execute(xess_ctx, raw_cmd, &exec_params);
      D3D12Backend::Instance().InvalidateDescriptorHeaps();
      if (res < XESS_RESULT_SUCCESS) {
        static int s_xess_warn = 0;
        if (s_xess_warn < 5) {
          ++s_xess_warn;
          REXLOG_WARN("AAPass: xessD3D12Execute failed ({})", static_cast<int>(res));
        }
      } else {
        eval_ok = true;
      }
    });
  } else {
    backend.SubmitCallback([xess_ctx, ep](ID3D12GraphicsCommandList* raw_cmd) {
      xess_d3d12_execute_params_t exec_params = ep;
      xess_result_t res = g_xess_api.d3d12_execute(xess_ctx, raw_cmd, &exec_params);
      D3D12Backend::Instance().InvalidateDescriptorHeaps();
      if (res < XESS_RESULT_SUCCESS) {
        static int s_xess_warn = 0;
        if (s_xess_warn < 5) {
          ++s_xess_warn;
          REXLOG_WARN("AAPass: xessD3D12Execute failed ({})", static_cast<int>(res));
        }
      }
    });
  }
  backend.InvalidateDescriptorHeaps();
  emit_barriers({
      make_bar(inputs.color_res, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
      make_bar(aa_output_.Get(), aa_output_state_, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE),
  });
  aa_output_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  return eval_ok;
#else
  (void)cmd;
  (void)inputs;
  return false;
#endif
}

void AAPass::RunRcas(ReplayCmdList* cmd, DescriptorHandle src_srv, uint32_t width,
                     uint32_t height, float sharpness) {
  auto& backend = D3D12Backend::Instance();
  backend.TransitionResource(sharp_output_.Get(), sharp_output_state_,
                             D3D12_RESOURCE_STATE_RENDER_TARGET);
  sharp_output_state_ = D3D12_RESOURCE_STATE_RENDER_TARGET;

  backend.SetDescriptorHeapsIfChanged();
  cmd->SetGraphicsRootSignature(root_sig_.Get());
  cmd->SetPipelineState(fsraa_rcas_pso_.Get());
  cmd->OMSetRenderTargets(1, &sharp_output_rtv_.cpu, FALSE, nullptr);

  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);

  AAConstants cb{};
  cb.params[0] = 1.0f / static_cast<float>(width);
  cb.params[1] = 1.0f / static_cast<float>(height);
  cb.params[2] = std::clamp(sharpness, 0.0f, 1.0f);
  cb.params[3] = 0.0f;

  cmd->SetGraphicsRootDescriptorTable(0, src_srv.gpu);
  cmd->SetGraphicsRootDescriptorTable(2, linear_sampler_.gpu);
  cmd->SetGraphicsRootDescriptorTable(3, point_sampler_.gpu);
  cmd->SetGraphicsRoot32BitConstants(4, 4, cb.params, 0);
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cmd->DrawInstanced(3, 1, 0, 0);

  backend.TransitionResource(sharp_output_.Get(), sharp_output_state_,
                             D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
  sharp_output_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
}

DescriptorHandle AAPass::ApplySharpness(ID3D12Resource* color_res, DescriptorHandle color_srv,
                                        uint32_t width, uint32_t height, float sharpness,
                                        ID3D12Resource** out_res) {
  if (out_res) *out_res = nullptr;
  if (sharpness <= 0.001f || !color_res || !color_srv.valid() || width == 0 || height == 0) {
    return {};
  }
  if (!EnsureRcasPipeline()) return {};
  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();
  if (!cmd) return {};
  if (!EnsureTargets(width, height, false, false, false, false, true, false)) return {};

  RunRcas(cmd, color_srv, width, height, sharpness);
  if (out_res) *out_res = sharp_output_.Get();
  return sharp_output_srv_;
}

DescriptorHandle AAPass::Apply(AntiAliasingMode mode, const AAPassInputs& inputs,
                               ID3D12Resource** out_res) {
  if (out_res) *out_res = nullptr;
  if (mode == AntiAliasingMode::kOff || !inputs.color_res || !inputs.color_srv.valid() ||
      inputs.width == 0 || inputs.height == 0) {
    return {};
  }
  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();
  if (!cmd) return {};

  const bool want_fsraa = (mode == AntiAliasingMode::kFsraa);
  const bool want_smaa = (mode == AntiAliasingMode::kSmaa);
  const bool want_uav = (mode == AntiAliasingMode::kDlaa || mode == AntiAliasingMode::kXessAa);
  const bool want_sharp = (!want_fsraa && inputs.sharpness > 0.001f);
  switch (mode) {
    case AntiAliasingMode::kFxaa:
      if (!EnsureFxaaPipeline()) return {};
      break;
    case AntiAliasingMode::kSmaa:
      if (!EnsureSmaaPipelines()) return {};
      break;
    case AntiAliasingMode::kDlaa:
    case AntiAliasingMode::kXessAa:
      if (!EnsureMvPipelines()) return {};
      break;
    case AntiAliasingMode::kFsraa:
      if (!EnsureMvPipelines() || !EnsureFsraaPipelines()) return {};
      break;
    default:
      return {};
  }
  if (want_sharp && !EnsureRcasPipeline()) return {};
  if (!EnsureTargets(inputs.width, inputs.height, want_smaa, want_fsraa, false, want_fsraa,
                     want_sharp, want_uav)) {
    return {};
  }

  auto finish = [&]() {
    if (want_sharp) {
      RunRcas(cmd, aa_output_srv_, inputs.width, inputs.height, inputs.sharpness);
      if (out_res) *out_res = sharp_output_.Get();
      return sharp_output_srv_;
    }
    if (out_res) *out_res = aa_output_.Get();
    return aa_output_srv_;
  };

  switch (mode) {
    case AntiAliasingMode::kFxaa:
      RunFxaa(cmd, inputs);
      return finish();
    case AntiAliasingMode::kSmaa:
      RunSmaa(cmd, inputs);
      return finish();
    case AntiAliasingMode::kDlaa:
      if (RunDlaa(cmd, inputs)) {
        return finish();
      }
      if (!ngx_available_) {
        if (!dlaa_fallback_logged_) {
          dlaa_fallback_logged_ = true;
          REXLOG_WARN("AAPass: DLAA unavailable on this GPU/driver; falling back to SMAA");
        }
        if (!EnsureSmaaPipelines() ||
            !EnsureTargets(inputs.width, inputs.height, true, false, false, false, false, false)) {
          return {};
        }
        RunSmaa(cmd, inputs);
        return finish();
      }
      return {};
    case AntiAliasingMode::kFsraa:
      RunFsraa(cmd, inputs);
      return finish();
    case AntiAliasingMode::kXessAa:
      if (RunXess(cmd, inputs)) {
        return finish();
      }
      if (!xess_available_) {
        if (!xess_fallback_logged_) {
          xess_fallback_logged_ = true;
          REXLOG_WARN("AAPass: Intel XeSS AA unavailable on this GPU/driver; falling back to SMAA");
        }
        if (!EnsureSmaaPipelines() ||
            !EnsureTargets(inputs.width, inputs.height, true, false, false, false, false, false)) {
          return {};
        }
        RunSmaa(cmd, inputs);
        return finish();
      }
      return {};
    default:
      return {};
  }
}

}  // namespace crackdown2::renderer
