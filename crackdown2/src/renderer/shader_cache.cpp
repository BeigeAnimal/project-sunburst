#include "renderer/shader_cache.h"

#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <unordered_set>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <objidl.h>
#include "pch.h"

#include "cd2_log.h"

// Pull in XenosRecomp's ShaderRecompiler & DxcCompiler declarations.
#include "dxc_compiler.h"
#include "shader_recompiler.h"

namespace crackdown2::renderer {

struct ShaderCache::DxcState {
  DxcCompiler compiler;
};

namespace {
bool ShaderPerfLogEnabled() {
  static const bool enabled = []() {
#if defined(_WIN32)
    char* val = nullptr;
    size_t len = 0;
    bool on = false;
    if (_dupenv_s(&val, &len, "CD2_PERF_LOG") == 0 && val) {
      on = (val[0] == '1');
      std::free(val);
    }
    return on;
#else
    const char* val = std::getenv("CD2_PERF_LOG");
    return val && val[0] == '1';
#endif
  }();
  return enabled;
}

uint32_t BSwap32Local(uint32_t v) {
  return ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) |
         ((v & 0x00FF0000u) >> 8) | ((v & 0xFF000000u) >> 24);
}

// Compute the exact byte size of an Xbox 360 Xenos shader container header so we can
// hash the entire container deterministically.
uint32_t EstimateXenosShaderSize(const uint8_t* data, uint32_t max_bytes) {
  if (!data || max_bytes < 32) return 0;
  // Standard Xenos shader container (ShaderContainer):
  //   +0: flags/version, +4: virtualSize, +8: physicalSize (big-endian)
  uint32_t w0 = 0, w1 = 0, w2 = 0;
  std::memcpy(&w0, data + 0, 4);
  std::memcpy(&w1, data + 4, 4);
  std::memcpy(&w2, data + 8, 4);
  uint32_t virt_size = BSwap32Local(w1);
  uint32_t phys_size = BSwap32Local(w2);
  uint32_t total = virt_size + phys_size;
  if (total >= 32 && total <= max_bytes) return total;
  // Fallback bounded hash size
  return std::min<uint32_t>(max_bytes, 4096u);
}

// Compute the 256-byte-aligned size of VertexShaderConstants (b0) / PixelShaderConstants (b1)
// actually accessed by this HLSL shader. Falls back conservatively to full size (4096 / 3584)
// whenever relative indexing (a0/aL) or named packoffset constants are used.
uint32_t ComputeMaxConstBytesFromHlsl(const std::string& hlsl, bool is_pixel) {
  const uint32_t max_regs = is_pixel ? 224u : 256u;
  const uint32_t full_bytes = max_regs * 16u;
  const char* cb_name = is_pixel ? "cbuffer PixelShaderConstants" : "cbuffer VertexShaderConstants";
  const size_t cb_pos = hlsl.find(cb_name);
  if (cb_pos == std::string::npos) return full_bytes;
  const size_t cb_end = hlsl.find("};", cb_pos);
  if (cb_end == std::string::npos) return full_bytes;
  if (hlsl.find("float4 g_C[", cb_pos) >= cb_end) return full_bytes;

  const size_t main_pos = hlsl.find("void main(", cb_end);
  if (main_pos == std::string::npos) return full_bytes;

  bool found_any = false;
  uint32_t max_idx = 0;
  size_t p = main_pos;
  while ((p = hlsl.find("g_C", p)) != std::string::npos) {
    if (p > 0) {
      const unsigned char prev = static_cast<unsigned char>(hlsl[p - 1]);
      if (std::isalnum(prev) || prev == '_') {
        p += 3;
        continue;
      }
    }
    if (p + 3 >= hlsl.size()) break;
    const char open = hlsl[p + 3];
    if (open != '(' && open != '[') {
      p += 3;
      continue;
    }
    const char close = (open == '(') ? ')' : ']';
    const size_t end = hlsl.find(close, p + 4);
    if (end == std::string::npos) return full_bytes;
    uint32_t val = 0;
    bool has_digit = false;
    for (size_t i = p + 4; i < end; ++i) {
      const char ch = hlsl[i];
      if (ch == ' ' || ch == '\t') continue;
      if (ch >= '0' && ch <= '9') {
        has_digit = true;
        val = val * 10u + static_cast<uint32_t>(ch - '0');
        if (val >= max_regs) return full_bytes;
      } else {
        // Dynamic/relative indexing (e.g. a0, aL, 28 + a0) -> need full constant buffer.
        return full_bytes;
      }
    }
    if (!has_digit) return full_bytes;
    found_any = true;
    if (val > max_idx) max_idx = val;
    p = end + 1;
  }
  if (!found_any) return 256u;
  const uint32_t bytes = (((max_idx + 1u) * 16u) + 255u) & ~255u;
  return std::clamp(bytes, 256u, full_bytes);
}

// Full DXIL shader_common.h matching thirdparty/XenosRecomp/XenosRecomp/shader_common.h
// with REBLUE_RECOMP support and g_SpecConstants() defined inline for direct vs_6_0 / ps_6_0.
const char* kCrackdown2ShaderCommonHlsl = R"HLSL(
#define SPEC_CONSTANT_R11G11B10_NORMAL  (1 << 0)
#define SPEC_CONSTANT_ALPHA_TEST        (1 << 1)
#define SPEC_CONSTANT_CLAMP_7E3         (1 << 2)
#define FLT_MIN asfloat(0xff7fffff)
#define FLT_MAX asfloat(0x7f7fffff)

#define DEFINE_SHARED_CONSTANTS() \
    uint4 g_BooleansArr[2] : packoffset(c16); \
    uint g_SwappedTexcoords : packoffset(c18.x); \
    float2 g_HalfPixelOffset : packoffset(c18.y); \
    float g_AlphaThreshold : packoffset(c18.w); \
    uint g_SwappedNormals : packoffset(c19.x); \
    uint g_SwappedBinormals : packoffset(c19.y); \
    uint g_SwappedTangents : packoffset(c19.z); \
    uint g_SwappedBlendWeights : packoffset(c19.w); \
    uint g_SwappedPositions : packoffset(c20.x); \
    uint g_SintTexcoords : packoffset(c20.y); \
    float g_ShadowPcfScale : packoffset(c20.z); \
    float2 g_PixelScaleInv : packoffset(c21.z); \
    uint g_ScaledFetchSlots : packoffset(c22.x); \
    float2 g_FetchScale : packoffset(c22.y); \
    uint g_ViewportDisable : packoffset(c27.x); \
    float2 g_InvRtSize : packoffset(c27.y); \
    uint g_SpecFlags : packoffset(c27.w);

#define g_Booleans(i) (g_BooleansArr[(i) / 4][(i) % 4])
#define BOOL_BIT(n) ((g_Booleans((n) / 32u) & (1u << ((n) & 31u))) != 0)
#define FETCH_OFFSET_SCALE(slot) (((g_ScaledFetchSlots >> (slot)) & 1u) != 0 ? g_FetchScale : float2(1.0, 1.0))
#define g_SpecConstants() (g_SpecFlags)
#define g_ShadowComparisonSlots 0u
#define g_ShadowNearIndex 0u
#define g_ShadowNearBand 0.0f
#define g_ShadowNearUV float4(0.0, 0.0, 0.0, 0.0)
#define g_ShadowNearDepth float2(1.0, 0.0)

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
Texture3D<float4> g_Texture3DDescriptorHeap[] : register(t0, space1);
TextureCube<float4> g_TextureCubeDescriptorHeap[] : register(t0, space2);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space3);

uint2 getTexture2DDimensions(Texture2D<float4> texture)
{
    uint2 dimensions;
    texture.GetDimensions(dimensions.x, dimensions.y);
    return dimensions;
}

float4 applyFetchBias(float4 v, uint samplerDescriptorIndex)
{
    if ((samplerDescriptorIndex & 0x80000000u) != 0u) v.xyz = v.xyz * 2.0 - 1.0;
    if ((samplerDescriptorIndex & 0x40000000u) != 0u) v.w = v.w * 2.0 - 1.0;
    return v;
}

float4 tfetch2D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    uint2 dims = getTexture2DDimensions(texture);
    if ((samplerDescriptorIndex & 0x20000000u) != 0u)
        texCoord.y *= (484.0 / 720.0);
    return applyFetchBias(texture.Sample(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], texCoord + offset / dims), samplerDescriptorIndex);
}

float4 tfetch1D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float texCoord)
{
    return tfetch2D(resourceDescriptorIndex, samplerDescriptorIndex, float2(texCoord, 0.5), float2(0.0, 0.0));
}

float4 tfetch2DDenorm(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    uint2 dims = getTexture2DDimensions(texture);
    return tfetch2D(resourceDescriptorIndex, samplerDescriptorIndex, texCoord / float2(dims), offset);
}

float4 tfetch1DDenorm(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float texCoord)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    uint2 dims = getTexture2DDimensions(texture);
    return tfetch2D(resourceDescriptorIndex, samplerDescriptorIndex, float2(texCoord / float(dims.x), 0.5), float2(0.0, 0.0));
}

#define s0_Texture1DDescriptorIndex s0_Texture2DDescriptorIndex
#define s1_Texture1DDescriptorIndex s1_Texture2DDescriptorIndex
#define s2_Texture1DDescriptorIndex s2_Texture2DDescriptorIndex
#define s3_Texture1DDescriptorIndex s3_Texture2DDescriptorIndex
#define s4_Texture1DDescriptorIndex s4_Texture2DDescriptorIndex
#define s5_Texture1DDescriptorIndex s5_Texture2DDescriptorIndex
#define s6_Texture1DDescriptorIndex s6_Texture2DDescriptorIndex
#define s7_Texture1DDescriptorIndex s7_Texture2DDescriptorIndex
#define s8_Texture1DDescriptorIndex s8_Texture2DDescriptorIndex
#define s9_Texture1DDescriptorIndex s9_Texture2DDescriptorIndex
#define s10_Texture1DDescriptorIndex s10_Texture2DDescriptorIndex
#define s11_Texture1DDescriptorIndex s11_Texture2DDescriptorIndex
#define s12_Texture1DDescriptorIndex s12_Texture2DDescriptorIndex
#define s13_Texture1DDescriptorIndex s13_Texture2DDescriptorIndex
#define s14_Texture1DDescriptorIndex s14_Texture2DDescriptorIndex
#define s15_Texture1DDescriptorIndex s15_Texture2DDescriptorIndex
#define s16_Texture1DDescriptorIndex s16_Texture2DDescriptorIndex
#define s17_Texture1DDescriptorIndex s17_Texture2DDescriptorIndex
#define s18_Texture1DDescriptorIndex s18_Texture2DDescriptorIndex
#define s19_Texture1DDescriptorIndex s19_Texture2DDescriptorIndex

float2 getWeights2D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    return select(isnan(texCoord), 0.0, frac(texCoord * getTexture2DDimensions(texture) + offset - 0.5));
}

float shadowCmp2D(uint resourceDescriptorIndex, float2 texCoord, float ref)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    int2 dimensions = int2(getTexture2DDimensions(texture));
    float2 coord = texCoord * dimensions - 0.5;
    float2 weights = frac(coord);
    int2 base = int2(floor(coord));
    int2 c0 = clamp(base, int2(0, 0), dimensions - 1);
    int2 c1 = clamp(base + 1, int2(0, 0), dimensions - 1);
    float4 taps = float4(
        texture.Load(int3(c0, 0)).x,
        texture.Load(int3(c1.x, c0.y, 0)).x,
        texture.Load(int3(c0.x, c1.y, 0)).x,
        texture.Load(int3(c1, 0)).x) > ref;
    return lerp(lerp(taps.x, taps.y, weights.x), lerp(taps.z, taps.w, weights.x), weights.y);
}

float shadowCmp2D(uint resourceDescriptorIndex, float2 texCoord, float ref, bool hardware)
{
    return shadowCmp2D(resourceDescriptorIndex, texCoord, ref);
}

struct ShadowFilterState
{
    uint nearIndex;
    float nearBand;
    float4 nearUV;
    float2 nearDepth;
};

ShadowFilterState makeShadowFilterState(uint nearIndex, float nearBand, float4 nearUV, float2 nearDepth)
{
    ShadowFilterState state = (ShadowFilterState)0;
    state.nearIndex = nearIndex;
    state.nearBand = nearBand;
    state.nearUV = nearUV;
    state.nearDepth = nearDepth;
    return state;
}

float shadowFilterTap(uint index, float2 taps[8], uint tapCount, uint tap, float ref, bool hardware, inout ShadowFilterState state)
{
    return shadowCmp2D(index, taps[tap], ref, hardware);
}

float shadowCmp2DRevZ(uint resourceDescriptorIndex, float2 texCoord, float ref)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    int2 dimensions = int2(getTexture2DDimensions(texture));
    float2 coord = texCoord * dimensions - 0.5;
    float2 weights = frac(coord);
    int2 base = int2(floor(coord));
    int2 p00 = base;
    int2 p10 = base + int2(1, 0);
    int2 p01 = base + int2(0, 1);
    int2 p11 = base + int2(1, 1);
    float d00 = (p00.x >= 0 && p00.y >= 0 && p00.x < dimensions.x && p00.y < dimensions.y) ? texture.Load(int3(p00, 0)).x : 0.0;
    float d10 = (p10.x >= 0 && p10.y >= 0 && p10.x < dimensions.x && p10.y < dimensions.y) ? texture.Load(int3(p10, 0)).x : 0.0;
    float d01 = (p01.x >= 0 && p01.y >= 0 && p01.x < dimensions.x && p01.y < dimensions.y) ? texture.Load(int3(p01, 0)).x : 0.0;
    float d11 = (p11.x >= 0 && p11.y >= 0 && p11.x < dimensions.x && p11.y < dimensions.y) ? texture.Load(int3(p11, 0)).x : 0.0;
    float4 taps = float4(ref > d00, ref > d10, ref > d01, ref > d11);
    return lerp(lerp(taps.x, taps.y, weights.x), lerp(taps.z, taps.w, weights.x), weights.y);
}

float w0(float a) { return (1.0f / 6.0f) * (a * (a * (-a + 3.0f) - 3.0f) + 1.0f); }
float w1(float a) { return (1.0f / 6.0f) * (a * a * (3.0f * a - 6.0f) + 4.0f); }
float w2(float a) { return (1.0f / 6.0f) * (a * (a * (-3.0f * a + 3.0f) + 3.0f) + 1.0f); }
float w3(float a) { return (1.0f / 6.0f) * (a * a * a); }
float g0(float a) { return w0(a) + w1(a); }
float g1(float a) { return w2(a) + w3(a); }
float h0(float a) { return -1.0f + w1(a) / (w0(a) + w1(a)) + 0.5f; }
float h1(float a) { return 1.0f + w3(a) / (w2(a) + w3(a)) + 0.5f; }

float4 tfetch2DBicubic(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    SamplerState samplerState = g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu];
    uint2 dimensions = getTexture2DDimensions(texture);
    float x = texCoord.x * dimensions.x + offset.x - 0.5f;
    float y = texCoord.y * dimensions.y + offset.y - 0.5f;
    float px = floor(x);
    float py = floor(y);
    float fx = x - px;
    float fy = y - py;
    float g0x = g0(fx), g1x = g1(fx), h0x = h0(fx), h1x = h1(fx), h0y = h0(fy), h1y = h1(fy);
    float4 v = g0(fy) * (g0x * texture.Sample(samplerState, float2(px + h0x, py + h0y) / float2(dimensions)) +
                         g1x * texture.Sample(samplerState, float2(px + h1x, py + h0y) / float2(dimensions))) +
               g1(fy) * (g0x * texture.Sample(samplerState, float2(px + h0x, py + h1y) / float2(dimensions)) +
                         g1x * texture.Sample(samplerState, float2(px + h1x, py + h1y) / float2(dimensions)));
    return applyFetchBias(v, samplerDescriptorIndex);
}

float4 tfetch3D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float3 texCoord)
{
    return applyFetchBias(g_Texture3DDescriptorHeap[resourceDescriptorIndex].Sample(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], texCoord), samplerDescriptorIndex);
}

struct CubeMapData
{
    float3 cubeMapDirections[9];
    uint cubeMapIndex;
};

float4 tfetchCube(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float3 texCoord, inout CubeMapData cubeMapData)
{
    return applyFetchBias(g_TextureCubeDescriptorHeap[resourceDescriptorIndex].Sample(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], cubeMapData.cubeMapDirections[texCoord.z]), samplerDescriptorIndex);
}

float4 tfetchR11G11B10(float4 value)
{
    return value;
}

float4 swapFloats(uint swappedMask, float4 value, uint semanticIndex)
{
    return (swappedMask & (1u << semanticIndex)) != 0 ? value.yxwz : value;
}

float4 sintTexcoord(uint mask, float4 value, uint semanticIndex)
{
    if ((mask & (1u << semanticIndex)) != 0)
    {
        int4 si = (int4(asuint(value)) << 16) >> 16;
        return float4(si);
    }
    return value;
}

float4 tfetchTexcoord(uint swappedTexcoords, float4 value, uint semanticIndex)
{
    return (swappedTexcoords & (1u << semanticIndex)) != 0 ? value.yxwz : value;
}

float4 cube(float4 value, inout CubeMapData cubeMapData)
{
    uint index = cubeMapData.cubeMapIndex;
    cubeMapData.cubeMapDirections[index] = value.xyz;
    ++cubeMapData.cubeMapIndex;
    return float4(0.0, 0.0, 0.0, index);
}

float4 dst(float4 src0, float4 src1)
{
    float4 dest;
    dest.x = 1.0;
    dest.y = src0.y * src1.y;
    dest.z = src0.z;
    dest.w = src1.w;
    return dest;
}

float4 max4(float4 src0)
{
    return max(max(src0.x, src0.y), max(src0.z, src0.w));
}

float2 getPixelCoord(uint resourceDescriptorIndex, float2 texCoord)
{
    return getTexture2DDimensions(g_Texture2DDescriptorHeap[resourceDescriptorIndex]) * texCoord;
}

float computeMipLevel(float2 pixelCoord)
{
    float2 dx = ddx(pixelCoord);
    float2 dy = ddy(pixelCoord);
    float deltaMaxSqr = max(dot(dx, dx), dot(dy, dy));
    return max(0.0, 0.5 * log2(deltaMaxSqr));
}
)HLSL";
// Programmable vertex fetch (vfetch) helper injected ONLY into vertex shaders that
// compute custom vertex/instance/ring-buffer indices in ALU registers before vfetch.
// Loads the required words in a single 4-stream branch per attribute and avoids stack allocas
// so DXIL stays compact and PSO compilation/loading stays fast.
const char* kProgrammableVFetchHlsl = R"HLSL(
cbuffer VFetchConstants : register(b3, space4)
{
    uint4 g_VFetchDesc[16];
    uint4 g_VFetchStreamBase;
};
ByteAddressBuffer g_VbStream0 : register(t0, space5);
ByteAddressBuffer g_VbStream1 : register(t1, space5);
ByteAddressBuffer g_VbStream2 : register(t2, space5);
ByteAddressBuffer g_VbStream3 : register(t3, space5);

uint4 VFetchLoadWords(uint stream, uint addr, uint needBytes)
{
    uint4 r = uint4(0u, 0u, 0u, 0u);
    if (stream == 0u) {
        r.x = g_VbStream0.Load(addr);
        if (needBytes >= 8u) r.y = g_VbStream0.Load(addr + 4u);
        if (needBytes >= 12u) r.z = g_VbStream0.Load(addr + 8u);
        if (needBytes >= 16u) r.w = g_VbStream0.Load(addr + 12u);
    } else if (stream == 1u) {
        r.x = g_VbStream1.Load(addr);
        if (needBytes >= 8u) r.y = g_VbStream1.Load(addr + 4u);
        if (needBytes >= 12u) r.z = g_VbStream1.Load(addr + 8u);
        if (needBytes >= 16u) r.w = g_VbStream1.Load(addr + 12u);
    } else if (stream == 2u) {
        r.x = g_VbStream2.Load(addr);
        if (needBytes >= 8u) r.y = g_VbStream2.Load(addr + 4u);
        if (needBytes >= 12u) r.z = g_VbStream2.Load(addr + 8u);
        if (needBytes >= 16u) r.w = g_VbStream2.Load(addr + 12u);
    } else {
        r.x = g_VbStream3.Load(addr);
        if (needBytes >= 8u) r.y = g_VbStream3.Load(addr + 4u);
        if (needBytes >= 12u) r.z = g_VbStream3.Load(addr + 8u);
        if (needBytes >= 16u) r.w = g_VbStream3.Load(addr + 12u);
    }
    return r;
}

float VFetchPick(float4 r, uint s)
{
    return (s == 0u) ? r.x : (s == 1u) ? r.y : (s == 2u) ? r.z : (s == 3u) ? r.w : (s == 4u) ? 0.0 : 1.0;
}

float4 VFetchAttr(uint slot, float idxF, bool isRounded)
{
    uint4 d = g_VFetchDesc[slot];
    uint declType = d.x;
    uint stream = d.y & 0xFu;
    uint byteOffset = d.y >> 4;
    uint stride = d.z;
    uint bufBytes = d.w;
    if (stride == 0u || bufBytes < 4u) return float4(0.0, 0.0, 0.0, 1.0);
    uint idx = (idxF < 0.0) ? 0u : (isRounded ? uint(floor(idxF + 0.5)) : uint(floor(idxF + 1e-4)));
    uint rawAddr = idx * stride + byteOffset;
    uint baseBytes = (stream == 0u) ? g_VFetchStreamBase.x
                   : (stream == 1u) ? g_VFetchStreamBase.y
                   : (stream == 2u) ? g_VFetchStreamBase.z
                   : g_VFetchStreamBase.w;
    if (rawAddr < baseBytes) return float4(0.0, 0.0, 0.0, 1.0);
    uint addr = rawAddr - baseBytes;
    uint fmt = declType & 0x3Fu;
    uint need = (fmt == 38u) ? 16u : (fmt == 57u) ? 12u
              : (fmt == 37u || fmt == 32u || fmt == 26u) ? 8u : 4u;
    if (addr + need > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
    uint4 w = VFetchLoadWords(stream, addr, need);
    bool isSigned = (declType & 0x100u) != 0u;
    bool isInt = (declType & 0x200u) != 0u;

    if (fmt == 36u) return float4(asfloat(w.x), 0.0, 0.0, 1.0);
    if (fmt == 37u) return float4(asfloat(w.xy), 0.0, 1.0);
    if (fmt == 57u) return float4(asfloat(w.xyz), 1.0);
    if (fmt == 38u) return asfloat(w);
    if (fmt == 31u || fmt == 32u) {
        float2 lo = float2(f16tof32(w.x >> 16), f16tof32(w.x & 0xFFFFu));
        return (fmt == 31u)
            ? float4(lo, 0.0, 1.0)
            : float4(lo, f16tof32(w.y >> 16), f16tof32(w.y & 0xFFFFu));
    }
    if (fmt == 25u || fmt == 26u) {
        float4 v;
        if (isSigned) {
            v = float4(int(w.x) >> 16, int(w.x << 16) >> 16,
                       int(w.y) >> 16, int(w.y << 16) >> 16);
            if (!isInt) v = max(v / 32767.0, -1.0);
        } else {
            v = float4(w.x >> 16, w.x & 0xFFFFu, w.y >> 16, w.y & 0xFFFFu);
            if (!isInt) v = v / 65535.0;
        }
        return (fmt == 25u) ? float4(v.xy, 0.0, 1.0) : v;
    }
    if (fmt == 6u) {
        uint ww = w.x;
        if (((declType >> 6) & 3u) == 0u) {
            ww = ((ww & 0xFFu) << 24) | ((ww & 0xFF00u) << 8) | ((ww >> 8) & 0xFF00u) | ((ww >> 24) & 0xFFu);
        }
        float4 raw;
        if (isSigned) {
            raw = float4(int(ww << 24) >> 24, int(ww << 16) >> 24,
                         int(ww << 8) >> 24, int(ww) >> 24);
            if (!isInt) raw = max(raw / 127.0, -1.0);
        } else {
            raw = float4(ww & 0xFFu, (ww >> 8) & 0xFFu, (ww >> 16) & 0xFFu, (ww >> 24) & 0xFFu);
            if (!isInt) raw = raw / 255.0;
        }
        if ((declType & 0x003FFC00u) == 0u) return raw;
        return float4(VFetchPick(raw, (declType >> 10) & 7u),
                      VFetchPick(raw, (declType >> 13) & 7u),
                      VFetchPick(raw, (declType >> 16) & 7u),
                      VFetchPick(raw, (declType >> 19) & 7u));
    }
    if (fmt == 7u) {
        uint ww = w.x;
        if (isSigned) {
            float4 v = float4(int(ww << 22) >> 22, int(ww << 12) >> 22,
                              int(ww << 2) >> 22, int(ww) >> 30);
            return isInt ? v : max(float4(v.xyz / 511.0, v.w), -1.0);
        } else {
            float4 v = float4(ww & 0x3FFu, (ww >> 10) & 0x3FFu,
                              (ww >> 20) & 0x3FFu, (ww >> 30) & 0x3u);
            return isInt ? v : float4(v.xyz / 1023.0, v.w / 3.0);
        }
    }
    if (fmt == 17u) {
        uint ww = w.x;
        if (isSigned) {
            float3 v = float3(int(ww << 21) >> 21, int(ww << 10) >> 21, int(ww) >> 22);
            return float4(max(float3(v.x / 1023.0, v.y / 1023.0, v.z / 511.0), -1.0), 1.0);
        } else {
            return float4(float(ww & 0x7FFu) / 2047.0,
                          float((ww >> 11) & 0x7FFu) / 2047.0,
                          float((ww >> 22) & 0x3FFu) / 1023.0, 1.0);
        }
    }
    if (fmt == 16u) {
        uint ww = w.x;
        if (isSigned) {
            float3 v = float3(int(ww << 22) >> 22, int(ww << 11) >> 21, int(ww) >> 21);
            return float4(max(float3(v.x / 511.0, v.y / 1023.0, v.z / 1023.0), -1.0), 1.0);
        } else {
            return float4(float(ww & 0x3FFu) / 1023.0,
                          float((ww >> 10) & 0x7FFu) / 2047.0,
                          float((ww >> 21) & 0x7FFu) / 2047.0, 1.0);
        }
    }
    return float4(asfloat(w.x), 0.0, 0.0, 1.0);
}
)HLSL";

void InspectVFetchSlots(const uint8_t* shader_data, uint32_t size,
                        std::vector<VFetchSlot>* out_slots, bool& out_programmable) {
  if (out_slots) out_slots->clear();
  out_programmable = false;
  if (!shader_data || size < sizeof(ShaderContainer)) return;
  const auto* sc = reinterpret_cast<const ShaderContainer*>(shader_data);
  const uint32_t flags = sc->flags.get();
  if ((flags & 0xFFFFFF00u) != 0x102A1100u) return;
  if ((flags & 0x1u) == 0) return;  // pixel shader
  const uint32_t sh_off = sc->shaderOffset.get();
  const uint32_t virt_size = sc->virtualSize.get();
  if (sh_off == 0 || sh_off + sizeof(VertexShader) > size || virt_size > size) return;
  const auto* vs = reinterpret_cast<const VertexShader*>(shader_data + sh_off);
  const uint32_t elem_count = vs->vertexElementCount.get();
  const uint32_t field18 = vs->field18.get();
  const uint32_t phys_off = vs->physicalOffset.get();
  if (elem_count == 0 || elem_count > 16u) return;
  if (sh_off + sizeof(VertexShader) + (field18 + elem_count) * 4u > size) return;
  const uint32_t code_base = virt_size + phys_off;
  if (code_base >= size) return;
  const auto* code = reinterpret_cast<const be<uint32_t>*>(shader_data + code_base);
  const uint32_t code_dwords = (size - code_base) / 4u;

  if (out_slots) out_slots->reserve(elem_count);
  for (uint32_t i = 0; i < elem_count; ++i) {
    union {
      VertexElement ve;
      uint32_t raw;
    };
    raw = vs->vertexElementsAndInterpolators[field18 + i].get();
    VFetchSlot slot{};
    slot.usage = static_cast<uint8_t>(ve.usage);
    slot.usage_index = static_cast<uint8_t>(ve.usageIndex);
    const uint32_t addr = static_cast<uint32_t>(ve.address);
    if (addr * 3u + 3u <= code_dwords) {
      union {
        VertexFetchInstruction vf;
        struct {
          uint32_t c0;
          uint32_t c1;
          uint32_t c2;
        };
      };
      c0 = code[addr * 3u + 0u].get();
      c1 = code[addr * 3u + 1u].get();
      c2 = code[addr * 3u + 2u].get();
      if (vf.opcode == FetchOpcode::VertexFetch) {
        slot.src_reg = static_cast<uint8_t>(vf.srcRegister);
        slot.src_swz = static_cast<uint8_t>(vf.srcSwizzle);
        slot.is_rounded = (vf.isIndexRounded != 0);
        if (slot.src_reg != 0 || slot.src_swz != 0) {
          out_programmable = true;
          if (!out_slots) return;
        }
      }
    }
    if (out_slots) out_slots->push_back(slot);
  }
}

// Fix Xenos same-packet vector-write / scalar-read ALU hazards without modifying XenosRecomp.
// On Xenos hardware, vector and scalar slots in the same AluInstruction read registers in parallel.
// XenosRecomp emits `rD.mask = <vec>;` immediately followed by `[p0 = ...;] ps = <scalar>;`, so if
// the scalar slot reads a channel of rD written by the vector slot of the SAME packet, it sees the
// overwritten value instead of the pre-packet value (e.g. clobbering screen UVs in shadow shaders).
uint32_t FixSamePacketAluHazards(const uint8_t* shader_data, uint32_t size, std::string& hlsl) {
  if (!shader_data || size < sizeof(ShaderContainer)) return 0;
  const auto* sc = reinterpret_cast<const ShaderContainer*>(shader_data);
  const uint32_t flags = sc->flags.get();
  if ((flags & 0xFFFFFF00u) != 0x102A1100u) return 0;
  const uint32_t sh_off = sc->shaderOffset.get();
  const uint32_t virt_size = sc->virtualSize.get();
  if (sh_off == 0 || sh_off + sizeof(Shader) > size || virt_size > size) return 0;
  const auto* sh = reinterpret_cast<const Shader*>(shader_data + sh_off);
  const uint32_t phys_off = sh->physicalOffset.get();
  const uint32_t code_size = sh->size.get();
  if (phys_off > size || virt_size > size - phys_off) return 0;
  const uint32_t code_base = virt_size + phys_off;
  if (code_base >= size || code_size < 12u) return 0;
  const uint32_t avail_bytes = std::min(code_size, size - code_base);
  const uint32_t code_dwords = avail_bytes / 4u;
  const auto* code = reinterpret_cast<const be<uint32_t>*>(shader_data + code_base);

  // Pass 1: find where the CF table ends (minimum Exec* instruction address * 12 bytes).
  uint32_t cf_end_bytes = avail_bytes;
  for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
    const uint32_t w0 = code[off_dw + 0u].get();
    const uint32_t w1 = code[off_dw + 1u].get();
    const uint32_t w2 = code[off_dw + 2u].get();
    union {
      ControlFlowInstruction cf[2];
      struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
    };
    static_assert(sizeof(ControlFlowInstruction) == 8);
    c0 = w0;
    c1 = w1 & 0xFFFFu;
    c2 = (w1 >> 16) | (w2 << 16);
    c3 = w2 >> 16;
    for (int ci = 0; ci < 2; ++ci) {
      uint32_t addr = 0;
      switch (cf[ci].opcode) {
        case ControlFlowOpcode::Exec:
        case ControlFlowOpcode::ExecEnd:
          addr = cf[ci].exec.address;
          break;
        case ControlFlowOpcode::CondExec:
        case ControlFlowOpcode::CondExecEnd:
        case ControlFlowOpcode::CondExecPredClean:
        case ControlFlowOpcode::CondExecPredCleanEnd:
          addr = cf[ci].condExec.address;
          break;
        case ControlFlowOpcode::CondExecPred:
        case ControlFlowOpcode::CondExecPredEnd:
          addr = cf[ci].condExecPred.address;
          break;
        default:
          break;
      }
      if (addr != 0 && addr * 12u < cf_end_bytes) {
        cf_end_bytes = addr * 12u;
      }
    }
  }

  struct AluPkt {
    bool has_vec_gpr = false;
    bool has_scalar = false;
    bool is_hazard = false;
    uint8_t vec_reg = 0;
    uint8_t vec_mask = 0;
  };
  std::vector<AluPkt> pkts;
  bool any_hazard = false;

  // Pass 2: walk all Exec* blocks in exact CF order to collect ALU packets and identify hazards.
  for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
    const uint32_t w0 = code[off_dw + 0u].get();
    const uint32_t w1 = code[off_dw + 1u].get();
    const uint32_t w2 = code[off_dw + 2u].get();
    union {
      ControlFlowInstruction cf[2];
      struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
    };
    c0 = w0;
    c1 = w1 & 0xFFFFu;
    c2 = (w1 >> 16) | (w2 << 16);
    c3 = w2 >> 16;
    for (int ci = 0; ci < 2; ++ci) {
      uint32_t address = 0, count = 0, sequence = 0;
      switch (cf[ci].opcode) {
        case ControlFlowOpcode::Exec:
        case ControlFlowOpcode::ExecEnd:
          address = cf[ci].exec.address;
          count = cf[ci].exec.count;
          sequence = cf[ci].exec.sequence;
          break;
        case ControlFlowOpcode::CondExec:
        case ControlFlowOpcode::CondExecEnd:
        case ControlFlowOpcode::CondExecPredClean:
        case ControlFlowOpcode::CondExecPredCleanEnd:
          address = cf[ci].condExec.address;
          count = cf[ci].condExec.count;
          sequence = cf[ci].condExec.sequence;
          break;
        case ControlFlowOpcode::CondExecPred:
        case ControlFlowOpcode::CondExecPredEnd:
          address = cf[ci].condExecPred.address;
          count = cf[ci].condExecPred.count;
          sequence = cf[ci].condExecPred.sequence;
          break;
        default:
          continue;
      }
      for (uint32_t k = 0; k < count; ++k) {
        const bool is_fetch = (sequence & 1u) != 0;
        sequence >>= 2;
        const uint32_t dw = (address + k) * 3u;
        if (is_fetch || dw + 3u > code_dwords) continue;
        union {
          AluInstruction alu;
          uint32_t raw[3];
        };
        raw[0] = code[dw + 0u].get();
        raw[1] = code[dw + 1u].get();
        raw[2] = code[dw + 2u].get();

        AluPkt p{};
        p.has_vec_gpr = (!alu.exportData && alu.vectorWriteMask != 0);
        p.has_scalar = (alu.scalarOpcode != AluScalarOpcode::RetainPrev);
        p.vec_reg = static_cast<uint8_t>(alu.vectorDest);
        p.vec_mask = static_cast<uint8_t>(alu.vectorWriteMask);

        if (p.has_vec_gpr && p.has_scalar) {
          const auto sop = alu.scalarOpcode;
          if (sop >= AluScalarOpcode::Mulsc0 && sop <= AluScalarOpcode::Subsc1) {
            const uint32_t sreg = (static_cast<uint32_t>(sop) & 1u) | (alu.src3Select << 1) |
                                  (alu.src3Swizzle & 0x3Cu);
            const uint32_t c1_ch = alu.src3Swizzle & 3u;
            if (sreg == p.vec_reg && ((p.vec_mask >> c1_ch) & 1u)) p.is_hazard = true;
          } else if (sop != AluScalarOpcode::SetpClr && alu.src3Select) {
            const uint32_t sreg = alu.src3Register & 0x3Fu;
            if (sreg == p.vec_reg) {
              const uint32_t c0_ch = ((alu.src3Swizzle >> 6) + 3u) & 3u;
              const uint32_t c1_ch = alu.src3Swizzle & 3u;
              const bool uses_s1 =
                  (sop == AluScalarOpcode::Adds || sop == AluScalarOpcode::Muls ||
                   sop == AluScalarOpcode::Maxs || sop == AluScalarOpcode::Mins ||
                   sop == AluScalarOpcode::Seqs || sop == AluScalarOpcode::Sgts ||
                   sop == AluScalarOpcode::Sges || sop == AluScalarOpcode::Snes ||
                   sop == AluScalarOpcode::Subs);
              if (((p.vec_mask >> c0_ch) & 1u) || (uses_s1 && ((p.vec_mask >> c1_ch) & 1u))) {
                p.is_hazard = true;
              }
            }
          }
        }
        if (p.is_hazard) any_hazard = true;
        pkts.push_back(p);
      }
    }
  }
  if (!any_hazard) return 0;

  // Pass 3: split HLSL into lines and lockstep-match each AluPkt inside void main().
  std::vector<std::string> lines;
  lines.reserve(1024);
  size_t pos = 0;
  while (pos < hlsl.size()) {
    size_t nl = hlsl.find('\n', pos);
    if (nl == std::string::npos) {
      lines.push_back(hlsl.substr(pos));
      break;
    }
    lines.push_back(hlsl.substr(pos, nl - pos));
    pos = nl + 1;
  }

  size_t cur = 0;
  while (cur < lines.size() && lines[cur].find("void main(") == std::string::npos) ++cur;
  while (cur < lines.size() && lines[cur].find("float ps = 0.0;") == std::string::npos) ++cur;
  if (cur < lines.size()) ++cur;

  auto TrimTabs = [](const std::string& s) -> std::string_view {
    size_t i = 0;
    while (i < s.size() && (s[i] == '\t' || s[i] == ' ')) ++i;
    return std::string_view(s).substr(i);
  };
  auto LeadingIndent = [](const std::string& s) -> std::string {
    size_t i = 0;
    while (i < s.size() && (s[i] == '\t' || s[i] == ' ')) ++i;
    return s.substr(0, i);
  };
  auto ReplaceRegToken = [](std::string& line, const std::string& from, const std::string& to) {
    size_t p = line.find(from);
    while (p != std::string::npos) {
      const bool left_ok = (p == 0 || (!std::isalnum(static_cast<unsigned char>(line[p - 1])) &&
                                       line[p - 1] != '_'));
      if (left_ok) {
        line.replace(p, from.size(), to);
        p += to.size();
      } else {
        p += 1;
      }
      p = line.find(from, p);
    }
  };

  static constexpr char kSwz[4] = {'x', 'y', 'z', 'w'};
  uint32_t fixed_count = 0;

  for (const auto& pkt : pkts) {
    size_t vec_line = std::string::npos;
    if (pkt.has_vec_gpr) {
      std::string mask_s;
      for (int c = 0; c < 4; ++c) {
        if ((pkt.vec_mask >> c) & 1u) mask_s.push_back(kSwz[c]);
      }
      const std::string prefix = "r" + std::to_string(pkt.vec_reg) + "." + mask_s + " = ";
      // Search forward from cur; skip non-matching lines (e.g. tfetch, control flow, exports).
      size_t scan = cur;
      while (scan < lines.size()) {
        std::string_view t = TrimTabs(lines[scan]);
        if (t.rfind(prefix, 0) == 0) {
          vec_line = scan;
          cur = scan + 1;
          break;
        }
        ++scan;
      }
    }
    size_t ps_line = std::string::npos;
    if (pkt.has_scalar) {
      size_t scan = cur;
      while (scan < lines.size()) {
        std::string_view t = TrimTabs(lines[scan]);
        if (t.rfind("ps = ", 0) == 0) {
          ps_line = scan;
          cur = scan + 1;
          break;
        }
        ++scan;
      }
    }

    if (pkt.is_hazard && vec_line != std::string::npos && ps_line != std::string::npos &&
        ps_line > vec_line && (ps_line - vec_line) <= 2u) {
      const std::string ind = LeadingIndent(lines[vec_line]);
      if (ind == LeadingIndent(lines[ps_line])) {
        const std::string tmp = "_alu_h" + std::to_string(fixed_count);
        const std::string from_tok = "r" + std::to_string(pkt.vec_reg) + ".";
        const std::string to_tok = tmp + ".";
        // Patch optional `p0 = ...;` between vec_line and ps_line
        if (ps_line == vec_line + 2u && TrimTabs(lines[vec_line + 1u]).rfind("p0 = ", 0) == 0) {
          ReplaceRegToken(lines[vec_line + 1u], from_tok, to_tok);
        }
        // Patch `ps = ...;`
        ReplaceRegToken(lines[ps_line], from_tok, to_tok);
        // Patch optional `a0 = ...;` right after ps_line (MaxAs / MaxAsf)
        if (ps_line + 1u < lines.size() &&
            TrimTabs(lines[ps_line + 1u]).rfind("a0 = ", 0) == 0 &&
            LeadingIndent(lines[ps_line + 1u]) == ind) {
          ReplaceRegToken(lines[ps_line + 1u], from_tok, to_tok);
        }
        // Insert snapshot right before vec_line
        lines.insert(lines.begin() + static_cast<ptrdiff_t>(vec_line),
                     ind + "float4 " + tmp + " = r" + std::to_string(pkt.vec_reg) + ";");
        ++cur;
        ++fixed_count;
      }
    }
  }

  if (fixed_count > 0) {
    std::string rebuilt;
    rebuilt.reserve(hlsl.size() + fixed_count * 64u);
    for (size_t i = 0; i < lines.size(); ++i) {
      rebuilt += lines[i];
      if (i + 1 < lines.size()) rebuilt += '\n';
    }
    hlsl = std::move(rebuilt);
  }
  return fixed_count;
}

// Fix Xenos unnormalized texture fetches (TextureFetchInstruction::texCoordDenorm == 1) without
// modifying XenosRecomp. Particle vertex shaders (smoke, explosions, stomp) sample curve LUTs
// via VTF with texCoordDenorm=1; XenosRecomp emits normalized tfetch2D/tfetch1D which wraps.
uint32_t FixDenormTexFetches(const uint8_t* shader_data, uint32_t size, std::string& hlsl) {
  if (!shader_data || size < sizeof(ShaderContainer)) return 0;
  const auto* sc = reinterpret_cast<const ShaderContainer*>(shader_data);
  if ((sc->flags.get() & 0xFFFFFF00u) != 0x102A1100u) return 0;
  const uint32_t sh_off = sc->shaderOffset.get();
  const uint32_t virt_size = sc->virtualSize.get();
  if (sh_off == 0 || sh_off + sizeof(Shader) > size || virt_size > size) return 0;
  const auto* sh = reinterpret_cast<const Shader*>(shader_data + sh_off);
  const uint32_t phys_off = sh->physicalOffset.get();
  const uint32_t code_size = sh->size.get();
  if (phys_off > size || virt_size > size - phys_off) return 0;
  const uint32_t code_base = virt_size + phys_off;
  if (code_base >= size || code_size < 12u) return 0;
  const uint32_t avail_bytes = std::min(code_size, size - code_base);
  const uint32_t code_dwords = avail_bytes / 4u;
  const auto* code = reinterpret_cast<const be<uint32_t>*>(shader_data + code_base);

  uint32_t cf_end_bytes = avail_bytes;
  for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
    const uint32_t w0 = code[off_dw + 0u].get();
    const uint32_t w1 = code[off_dw + 1u].get();
    const uint32_t w2 = code[off_dw + 2u].get();
    union {
      ControlFlowInstruction cf[2];
      struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
    };
    c0 = w0;
    c1 = w1 & 0xFFFFu;
    c2 = (w1 >> 16) | (w2 << 16);
    c3 = w2 >> 16;
    for (int ci = 0; ci < 2; ++ci) {
      uint32_t addr = 0;
      switch (cf[ci].opcode) {
        case ControlFlowOpcode::Exec:
        case ControlFlowOpcode::ExecEnd:
          addr = cf[ci].exec.address;
          break;
        case ControlFlowOpcode::CondExec:
        case ControlFlowOpcode::CondExecEnd:
        case ControlFlowOpcode::CondExecPredClean:
        case ControlFlowOpcode::CondExecPredCleanEnd:
          addr = cf[ci].condExec.address;
          break;
        case ControlFlowOpcode::CondExecPred:
        case ControlFlowOpcode::CondExecPredEnd:
          addr = cf[ci].condExecPred.address;
          break;
        default:
          break;
      }
      if (addr != 0 && addr * 12u < cf_end_bytes) cf_end_bytes = addr * 12u;
    }
  }

  std::vector<bool> denorm_flags;
  bool any_denorm = false;
  for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
    const uint32_t w0 = code[off_dw + 0u].get();
    const uint32_t w1 = code[off_dw + 1u].get();
    const uint32_t w2 = code[off_dw + 2u].get();
    union {
      ControlFlowInstruction cf[2];
      struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
    };
    c0 = w0;
    c1 = w1 & 0xFFFFu;
    c2 = (w1 >> 16) | (w2 << 16);
    c3 = w2 >> 16;
    for (int ci = 0; ci < 2; ++ci) {
      uint32_t address = 0, count = 0, sequence = 0;
      switch (cf[ci].opcode) {
        case ControlFlowOpcode::Exec:
        case ControlFlowOpcode::ExecEnd:
          address = cf[ci].exec.address;
          count = cf[ci].exec.count;
          sequence = cf[ci].exec.sequence;
          break;
        case ControlFlowOpcode::CondExec:
        case ControlFlowOpcode::CondExecEnd:
        case ControlFlowOpcode::CondExecPredClean:
        case ControlFlowOpcode::CondExecPredCleanEnd:
          address = cf[ci].condExec.address;
          count = cf[ci].condExec.count;
          sequence = cf[ci].condExec.sequence;
          break;
        case ControlFlowOpcode::CondExecPred:
        case ControlFlowOpcode::CondExecPredEnd:
          address = cf[ci].condExecPred.address;
          count = cf[ci].condExecPred.count;
          sequence = cf[ci].condExecPred.sequence;
          break;
        default:
          continue;
      }
      for (uint32_t k = 0; k < count; ++k) {
        const bool is_fetch = (sequence & 1u) != 0;
        sequence >>= 2;
        const uint32_t dw = (address + k) * 3u;
        if (!is_fetch || dw + 3u > code_dwords) continue;
        union {
          TextureFetchInstruction tf;
          uint32_t raw[3];
        };
        raw[0] = code[dw + 0u].get();
        raw[1] = code[dw + 1u].get();
        raw[2] = code[dw + 2u].get();
        if (tf.opcode == FetchOpcode::TextureFetch) {
          const bool d = (tf.texCoordDenorm != 0);
          denorm_flags.push_back(d);
          if (d) any_denorm = true;
        }
      }
    }
  }
  if (!any_denorm) return 0;

  const size_t main_pos = hlsl.find("void main(");
  if (main_pos == std::string::npos) return 0;
  size_t pos = hlsl.find('{', main_pos);
  if (pos == std::string::npos) return 0;

  uint32_t fixed = 0;
  size_t idx = 0;
  while (idx < denorm_flags.size()) {
    const size_t p = hlsl.find("= tfetch", pos);
    if (p == std::string::npos) break;
    const size_t fn_start = p + 2;
    const size_t paren = hlsl.find('(', fn_start);
    if (paren == std::string::npos) break;
    const std::string_view fn(hlsl.data() + fn_start, paren - fn_start);
    if (fn == "tfetch1D" || fn == "tfetch2D" || fn == "tfetch3D" || fn == "tfetchCube") {
      if (denorm_flags[idx]) {
        if (fn == "tfetch2D") {
          hlsl.replace(fn_start, fn.size(), "tfetch2DDenorm");
          ++fixed;
        } else if (fn == "tfetch1D") {
          hlsl.replace(fn_start, fn.size(), "tfetch1DDenorm");
          ++fixed;
        }
      }
      ++idx;
    }
    pos = paren + 1;
  }
  return fixed;
}

// Strip invalid empty-swizzle fetch lines emitted by XenosRecomp when all 4 lanes of a vfetch or
// tfetch destination swizzle are Zero/One/Keep (e.g. `r6. = swapFloats(g_SwappedPositions, iPosition0, 0).;`).
// Any constant 0.0/1.0 lane writes are emitted separately on following lines by printDstSwizzle01().
uint32_t StripEmptySwizzleFetches(std::string& hlsl) {
  if (hlsl.find(". = ") == std::string::npos) return 0;
  uint32_t stripped = 0;
  std::string out;
  out.reserve(hlsl.size());
  size_t pos = 0;
  while (pos < hlsl.size()) {
    const size_t nl = hlsl.find('\n', pos);
    const size_t line_end = (nl == std::string::npos) ? hlsl.size() : (nl + 1);
    const std::string_view line(hlsl.data() + pos, line_end - pos);
    size_t s = 0;
    while (s < line.size() && (line[s] == ' ' || line[s] == '\t')) ++s;
    size_t e = line.size();
    while (e > s && (line[e - 1] == '\n' || line[e - 1] == '\r' || line[e - 1] == ' ' ||
                     line[e - 1] == '\t')) {
      --e;
    }
    bool match = false;
    if (e - s >= 7 && line[s] == 'r') {
      size_t p = s + 1;
      while (p < e && line[p] >= '0' && line[p] <= '9') ++p;
      if (p > s + 1 && p + 6 <= e && line.compare(p, 4, ". = ") == 0 &&
          line.compare(e - 2, 2, ".;") == 0) {
        match = true;
      }
    }
    if (match) {
      ++stripped;
    } else {
      out.append(line.data(), line.size());
    }
    pos = line_end;
  }
  if (stripped > 0) hlsl = std::move(out);
  return stripped;
}

// Fix Xenos per-constant-slot relative addressing (`const0Relative` vs `const1Relative`) without
// modifying XenosRecomp. In Xenos ALU microcode, an instruction can read up to two constant slots
// in `(src1, src2, src3)` order: `const0Relative` controls the 1st constant slot and
// `const1Relative` controls the 2nd. XenosRecomp applies `const0Relative` to EVERY constant
// operand in the packet, corrupting mixed relative+absolute ALU ops such as VFX volumetric/billboard
// box shaders (`g_C(16 + a0).xxxx * g_C(4).xyzw` emitted as `g_C(16 + a0).xxxx * g_C(4 + a0).xyzw`)
// and causing massive vertex explosions.
uint32_t FixAluRelativeConstants(const uint8_t* shader_data, uint32_t size, std::string& hlsl) {
  if (!shader_data || size < sizeof(ShaderContainer)) return 0;
  const auto* sc = reinterpret_cast<const ShaderContainer*>(shader_data);
  if ((sc->flags.get() & 0xFFFFFF00u) != 0x102A1100u) return 0;
  const uint32_t sh_off = sc->shaderOffset.get();
  const uint32_t virt_size = sc->virtualSize.get();
  if (sh_off == 0 || sh_off + sizeof(Shader) > size || virt_size > size) return 0;
  const auto* sh = reinterpret_cast<const Shader*>(shader_data + sh_off);
  const uint32_t phys_off = sh->physicalOffset.get();
  const uint32_t code_size = sh->size.get();
  if (phys_off > size || virt_size > size - phys_off) return 0;
  const uint32_t code_base = virt_size + phys_off;
  if (code_base >= size || code_size < 12u) return 0;
  const uint32_t avail_bytes = std::min(code_size, size - code_base);
  const uint32_t code_dwords = avail_bytes / 4u;
  const auto* code = reinterpret_cast<const be<uint32_t>*>(shader_data + code_base);

  uint32_t cf_end_bytes = avail_bytes;
  for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
    const uint32_t w0 = code[off_dw + 0u].get();
    const uint32_t w1 = code[off_dw + 1u].get();
    const uint32_t w2 = code[off_dw + 2u].get();
    union {
      ControlFlowInstruction cf[2];
      struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
    };
    c0 = w0;
    c1 = w1 & 0xFFFFu;
    c2 = (w1 >> 16) | (w2 << 16);
    c3 = w2 >> 16;
    for (int ci = 0; ci < 2; ++ci) {
      uint32_t addr = 0;
      switch (cf[ci].opcode) {
        case ControlFlowOpcode::Exec:
        case ControlFlowOpcode::ExecEnd:
          addr = cf[ci].exec.address;
          break;
        case ControlFlowOpcode::CondExec:
        case ControlFlowOpcode::CondExecEnd:
        case ControlFlowOpcode::CondExecPredClean:
        case ControlFlowOpcode::CondExecPredCleanEnd:
          addr = cf[ci].condExec.address;
          break;
        case ControlFlowOpcode::CondExecPred:
        case ControlFlowOpcode::CondExecPredEnd:
          addr = cf[ci].condExecPred.address;
          break;
        default:
          break;
      }
      if (addr != 0 && addr * 12u < cf_end_bytes) cf_end_bytes = addr * 12u;
    }
  }

  struct AluRelPkt {
    bool is_vec_setp = false;
    bool is_vec_maxa = false;
    bool has_vec_stmt = false;
    bool vec_export = false;
    uint8_t vec_reg = 0;
    uint8_t vec_mask = 0;
    bool has_sca_stmt = false;
    bool sca_is_setp = false;
    bool sca_is_maxa = false;
    bool want_rel = false;
    bool use_a0 = false;
    int8_t patch_vec_setp_ord = -1;
    int8_t patch_vec_const_ord = -1;
    bool patch_sca_all_const = false;
  };
  std::vector<AluRelPkt> pkts;
  bool any_mismatch = false;

  for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
    const uint32_t w0 = code[off_dw + 0u].get();
    const uint32_t w1 = code[off_dw + 1u].get();
    const uint32_t w2 = code[off_dw + 2u].get();
    union {
      ControlFlowInstruction cf[2];
      struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
    };
    c0 = w0;
    c1 = w1 & 0xFFFFu;
    c2 = (w1 >> 16) | (w2 << 16);
    c3 = w2 >> 16;
    for (int ci = 0; ci < 2; ++ci) {
      uint32_t address = 0, count = 0, sequence = 0;
      switch (cf[ci].opcode) {
        case ControlFlowOpcode::Exec:
        case ControlFlowOpcode::ExecEnd:
          address = cf[ci].exec.address;
          count = cf[ci].exec.count;
          sequence = cf[ci].exec.sequence;
          break;
        case ControlFlowOpcode::CondExec:
        case ControlFlowOpcode::CondExecEnd:
        case ControlFlowOpcode::CondExecPredClean:
        case ControlFlowOpcode::CondExecPredCleanEnd:
          address = cf[ci].condExec.address;
          count = cf[ci].condExec.count;
          sequence = cf[ci].condExec.sequence;
          break;
        case ControlFlowOpcode::CondExecPred:
        case ControlFlowOpcode::CondExecPredEnd:
          address = cf[ci].condExecPred.address;
          count = cf[ci].condExecPred.count;
          sequence = cf[ci].condExecPred.sequence;
          break;
        default:
          continue;
      }
      for (uint32_t k = 0; k < count; ++k) {
        const bool is_fetch = (sequence & 1u) != 0;
        sequence >>= 2;
        const uint32_t dw = (address + k) * 3u;
        if (is_fetch || dw + 3u > code_dwords) continue;
        union {
          AluInstruction alu;
          uint32_t raw[3];
        };
        raw[0] = code[dw + 0u].get();
        raw[1] = code[dw + 1u].get();
        raw[2] = code[dw + 2u].get();

        uint8_t vec_mask = static_cast<uint8_t>(alu.vectorWriteMask);
        if (alu.exportData) vec_mask &= ~static_cast<uint8_t>(alu.scalarWriteMask);

        const auto vop = alu.vectorOpcode;
        const auto sop = alu.scalarOpcode;
        AluRelPkt p{};
        p.is_vec_setp = (vop >= AluVectorOpcode::SetpEqPush && vop <= AluVectorOpcode::SetpGePush);
        p.is_vec_maxa = (vop >= AluVectorOpcode::MaxA);
        p.has_vec_stmt = (vec_mask != 0);
        p.vec_export = (alu.exportData != 0);
        p.vec_reg = static_cast<uint8_t>(alu.vectorDest);
        p.vec_mask = vec_mask;
        p.has_sca_stmt = (sop != AluScalarOpcode::RetainPrev);
        p.sca_is_setp = (sop >= AluScalarOpcode::SetpEq && sop <= AluScalarOpcode::SetpRstr);
        p.sca_is_maxa = (sop == AluScalarOpcode::MaxAs || sop == AluScalarOpcode::MaxAsf);

        const bool c0_rel = (alu.const0Relative != 0);
        const bool c1_rel = (alu.const1Relative != 0);
        if (c0_rel != c1_rel) {
          const bool vec_1op = (vop == AluVectorOpcode::Frc || vop == AluVectorOpcode::Trunc ||
                                vop == AluVectorOpcode::Floor || vop == AluVectorOpcode::Cube ||
                                vop == AluVectorOpcode::Max4);
          const bool vec_3op = (vop == AluVectorOpcode::Mad || vop == AluVectorOpcode::CndEq ||
                                vop == AluVectorOpcode::CndGe || vop == AluVectorOpcode::CndGt ||
                                vop == AluVectorOpcode::Dp2Add);
          const bool vec_reads = p.has_vec_stmt || p.is_vec_setp || p.is_vec_maxa;
          const bool sca_is_const_op =
              (sop >= AluScalarOpcode::Mulsc0 && sop <= AluScalarOpcode::Subsc1);
          const bool sca_uses_src3 = p.has_sca_stmt && (sop != AluScalarOpcode::SetpClr);

          const bool src1_is_const =
              vec_reads && (vop != AluVectorOpcode::Cube) && !alu.src1Select;
          const bool src2_is_const =
              (p.has_vec_stmt || p.is_vec_setp) && !vec_1op && !alu.src2Select;
          const bool src3_vec_is_const = p.has_vec_stmt && vec_3op && !alu.src3Select;
          const bool src3_sca_is_const = sca_uses_src3 && (sca_is_const_op || !alu.src3Select);
          const bool src3_is_const = src3_vec_is_const || src3_sca_is_const;

          int next_slot = 0;
          const int s1_slot = src1_is_const ? next_slot++ : -1;
          const int s2_slot = src2_is_const ? next_slot++ : -1;
          const int s3_slot = src3_is_const ? next_slot++ : -1;
          (void)s1_slot;

          if (s2_slot == 1 || s3_slot >= 1) {
            p.want_rel = c1_rel;
            p.use_a0 = (alu.constAddressRegisterRelative != 0);
            if (s2_slot == 1) {
              if (p.is_vec_setp) {
                p.patch_vec_setp_ord = 1;
              } else if (p.has_vec_stmt) {
                p.patch_vec_const_ord = 1;
              }
            }
            if (s3_slot >= 1) {
              if (src3_vec_is_const && p.has_vec_stmt && !p.is_vec_setp) {
                p.patch_vec_const_ord =
                    static_cast<int8_t>((src1_is_const ? 1 : 0) + (src2_is_const ? 1 : 0));
              }
              if (src3_sca_is_const) {
                p.patch_sca_all_const = true;
              }
            }
            if (p.patch_vec_setp_ord >= 0 || p.patch_vec_const_ord >= 0 || p.patch_sca_all_const) {
              any_mismatch = true;
            }
          }
        }
        pkts.push_back(p);
      }
    }
  }
  if (!any_mismatch) return 0;

  std::vector<std::string> lines;
  lines.reserve(1024);
  size_t pos = 0;
  while (pos < hlsl.size()) {
    size_t nl = hlsl.find('\n', pos);
    if (nl == std::string::npos) {
      lines.push_back(hlsl.substr(pos));
      break;
    }
    lines.push_back(hlsl.substr(pos, nl - pos));
    pos = nl + 1;
  }

  size_t cur = 0;
  while (cur < lines.size() && lines[cur].find("void main(") == std::string::npos) ++cur;
  while (cur < lines.size() && lines[cur].find("float ps = 0.0;") == std::string::npos) ++cur;
  if (cur < lines.size()) ++cur;

  auto TrimTabs = [](const std::string& s) -> std::string_view {
    size_t i = 0;
    while (i < s.size() && (s[i] == '\t' || s[i] == ' ')) ++i;
    return std::string_view(s).substr(i);
  };

  auto PatchConstInRhs = [](std::string& line, int target_ord, bool all_consts, bool want_rel,
                            bool use_a0) -> uint32_t {
    const size_t eq = line.find(" = ");
    if (eq == std::string::npos) return 0;
    const char* want_suffix = use_a0 ? " + a0" : " + aL";
    int const_ord = 0;
    uint32_t patched = 0;
    size_t i = eq + 3;
    while (i < line.size()) {
      const unsigned char ch = static_cast<unsigned char>(line[i]);
      if (!(std::isalpha(ch) || ch == '_')) {
        ++i;
        continue;
      }
      const size_t id_start = i;
      while (i < line.size() &&
             (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_')) {
        ++i;
      }
      const std::string_view id(line.data() + id_start, i - id_start);

      // Case 1: Indexed constant array `<name>(<digits>[ + a0| + aL]).`
      if (i < line.size() && line[i] == '(') {
        size_t j = i + 1;
        const size_t dig_start = j;
        while (j < line.size() && std::isdigit(static_cast<unsigned char>(line[j]))) ++j;
        if (j > dig_start) {
          size_t rel_start = j;
          bool has_rel = false;
          if (j + 5 <= line.size() &&
              (line.compare(j, 5, " + a0") == 0 || line.compare(j, 5, " + aL") == 0)) {
            has_rel = true;
            j += 5;
          }
          if (j + 1 < line.size() && line[j] == ')' && line[j + 1] == '.') {
            if (all_consts || const_ord == target_ord) {
              if (!want_rel && has_rel) {
                line.erase(rel_start, 5);
                j -= 5;
                ++patched;
              } else if (want_rel && !has_rel) {
                line.insert(rel_start, want_suffix);
                j += 5;
                ++patched;
              }
            }
            ++const_ord;
            i = j + 2;
            continue;
          }
        }
        continue;
      }

      // Case 2: Non-indexed operand `<ident>.` (GPR `rN.` skipped; literal `cN.` or scalar
      // named constant counts toward const_ord so target_ord stays aligned).
      if (i < line.size() && line[i] == '.') {
        bool is_gpr = false;
        if (id.size() >= 2 && id[0] == 'r') {
          is_gpr = true;
          for (size_t k = 1; k < id.size(); ++k) {
            if (!std::isdigit(static_cast<unsigned char>(id[k]))) {
              is_gpr = false;
              break;
            }
          }
        }
        if (!is_gpr && id != "ps" && id != "p0" && id != "a0" && id != "aL" &&
            id != "cubeMapData") {
          ++const_ord;
        }
        ++i;
      }
    }
    return patched;
  };

  static constexpr char kSwz[4] = {'x', 'y', 'z', 'w'};
  uint32_t fixed_count = 0;

  for (const auto& pkt : pkts) {
    if (pkt.is_vec_setp) {
      size_t scan = cur;
      while (scan < lines.size()) {
        if (TrimTabs(lines[scan]).rfind("p0 = ", 0) == 0) {
          if (pkt.patch_vec_setp_ord >= 0) {
            fixed_count += PatchConstInRhs(lines[scan], pkt.patch_vec_setp_ord, false,
                                           pkt.want_rel, pkt.use_a0);
          }
          cur = scan + 1;
          break;
        }
        ++scan;
      }
    } else if (pkt.is_vec_maxa) {
      size_t scan = cur;
      while (scan < lines.size()) {
        if (TrimTabs(lines[scan]).rfind("a0 = ", 0) == 0) {
          cur = scan + 1;
          break;
        }
        ++scan;
      }
    }

    if (pkt.has_vec_stmt) {
      std::string mask_s;
      for (int c = 0; c < 4; ++c) {
        if ((pkt.vec_mask >> c) & 1u) mask_s.push_back(kSwz[c]);
      }
      const std::string gpr_prefix = "r" + std::to_string(pkt.vec_reg) + "." + mask_s + " = ";
      const std::string exp_suffix = "." + mask_s + " = ";
      size_t scan = cur;
      while (scan < lines.size()) {
        const std::string_view t = TrimTabs(lines[scan]);
        bool matched = false;
        if (!pkt.vec_export) {
          matched = (t.rfind(gpr_prefix, 0) == 0);
        } else if (!t.empty() && t[0] == 'o') {
          const size_t dot = t.find('.');
          if (dot != std::string_view::npos && dot > 1 &&
              t.substr(dot).rfind(exp_suffix, 0) == 0) {
            matched = true;
          }
        }
        if (matched) {
          if (pkt.patch_vec_const_ord >= 0) {
            fixed_count += PatchConstInRhs(lines[scan], pkt.patch_vec_const_ord, false,
                                           pkt.want_rel, pkt.use_a0);
          }
          cur = scan + 1;
          break;
        }
        ++scan;
      }
    }

    if (pkt.has_sca_stmt) {
      if (pkt.sca_is_setp) {
        size_t scan = cur;
        while (scan < lines.size()) {
          if (TrimTabs(lines[scan]).rfind("p0 = ", 0) == 0) {
            if (pkt.patch_sca_all_const) {
              fixed_count += PatchConstInRhs(lines[scan], -1, true, pkt.want_rel, pkt.use_a0);
            }
            cur = scan + 1;
            break;
          }
          ++scan;
        }
      }
      {
        size_t scan = cur;
        while (scan < lines.size()) {
          if (TrimTabs(lines[scan]).rfind("ps = ", 0) == 0) {
            if (pkt.patch_sca_all_const) {
              fixed_count += PatchConstInRhs(lines[scan], -1, true, pkt.want_rel, pkt.use_a0);
            }
            cur = scan + 1;
            break;
          }
          ++scan;
        }
      }
      if (pkt.sca_is_maxa) {
        size_t scan = cur;
        while (scan < lines.size()) {
          if (TrimTabs(lines[scan]).rfind("a0 = ", 0) == 0) {
            if (pkt.patch_sca_all_const) {
              fixed_count += PatchConstInRhs(lines[scan], -1, true, pkt.want_rel, pkt.use_a0);
            }
            cur = scan + 1;
            break;
          }
          ++scan;
        }
      }
    }
  }

  if (fixed_count > 0) {
    std::string rebuilt;
    rebuilt.reserve(hlsl.size() + fixed_count * 8u);
    for (size_t i = 0; i < lines.size(); ++i) {
      rebuilt += lines[i];
      if (i + 1 < lines.size()) rebuilt += '\n';
    }
    hlsl = std::move(rebuilt);
  }
  return fixed_count;
}

const char* UsageToXenosVarPrefix(uint8_t usage) {
  switch (usage) {
    case 0: return "Position";
    case 1: return "BlendWeight";
    case 2: return "BlendIndices";
    case 3: return "Normal";
    case 4: return "PointSize";
    case 5: return "TexCoord";
    case 6: return "Tangent";
    case 7: return "Binormal";
    case 8: return "TessFactor";
    case 9: return "PositionT";
    case 10: return "Color";
    case 11: return "Fog";
    case 12: return "Depth";
    case 13: return "Sample";
    default: return "TexCoord";
  }
}
}  // namespace

ShaderCache& ShaderCache::Instance() {
  static ShaderCache instance;
  return instance;
}

ShaderCache::~ShaderCache() { Shutdown(); }

void ShaderCache::Initialize(const std::filesystem::path& cache_dir) {
  std::lock_guard<std::mutex> lock(cache_mutex_);
  cache_dir_ = cache_dir / "native_shaders";
  std::error_code ec;
  std::filesystem::create_directories(cache_dir_, ec);
  // Invalidate stale cached DXIL/HLSL whenever shader translation patches change.
  static constexpr uint32_t kShaderCacheVersion = 10;
  const auto ver_path = cache_dir_ / "cache_version.txt";
  uint32_t disk_ver = 0;
  {
    std::ifstream vf(ver_path);
    if (vf.is_open()) vf >> disk_ver;
  }
  if (disk_ver != kShaderCacheVersion) {
    uint32_t removed = 0;
    for (const auto& entry : std::filesystem::directory_iterator(cache_dir_, ec)) {
      if (!entry.is_regular_file()) continue;
      const auto ext = entry.path().extension().string();
      const auto fname = entry.path().filename();
      if (ext == ".dxil" || ext == ".hlsl" || ext == ".meta" || fname == "pso_library.bin" ||
          fname == "pso_manifest.bin" || fname == "precompile_skip.txt") {
        std::filesystem::remove(entry.path(), ec);
        ++removed;
      }
    }
    std::ofstream vf(ver_path, std::ios::trunc);
    if (vf.is_open()) vf << kShaderCacheVersion << "\n";
    REXLOG_INFO("ShaderCache: upgraded cache version {} -> {} (cleared {} stale files)",
                disk_ver, kShaderCacheVersion, removed);
  }
  shader_common_include_ = BuildShaderCommonInclude();
  REXLOG_INFO("ShaderCache: initialized (cache_dir={})", cache_dir_.string());
}

void ShaderCache::Shutdown() {
  {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    cache_.clear();
  }
  {
    std::lock_guard<std::mutex> lock(dxc_mutex_);
    dxc_.reset();
  }
}

void ShaderCache::EnsureDxcInitialized() {
  if (!dxc_) {
    dxc_ = std::make_unique<DxcState>();
  }
}

std::string ShaderCache::BuildShaderCommonInclude() const {
  return std::string(kCrackdown2ShaderCommonHlsl);
}

namespace {
constexpr uint32_t kShaderMetaMagic = 0x314D4443u;    // "CDM1"
constexpr uint32_t kShaderMetaMagicV2 = 0x324D4443u;  // "CDM2"
constexpr uint32_t kShaderMetaMagicV3 = 0x334D4443u;  // "CDM3"
constexpr uint32_t kShaderMetaMagicV4 = 0x344D4443u;  // "CDM4"
constexpr uint32_t kShaderMetaMagicV5 = 0x354D4443u;  // "CDM5"
constexpr uint32_t kShaderMetaMagicV6 = 0x364D4443u;  // "CDM6"

int SwzCharToComp(char c) {
  switch (c) {
    case 'x': return 0;
    case 'y': return 1;
    case 'z': return 2;
    case 'w': return 3;
    default: return -1;
  }
}

bool ParseUnsignedIntAt(const std::string& s, size_t& pos, uint32_t& out) {
  if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return false;
  uint32_t v = 0;
  while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
    v = v * 10u + static_cast<uint32_t>(s[pos] - '0');
    ++pos;
  }
  out = v;
  return true;
}

bool ParseRegRef(const std::string& expr, size_t start, size_t& end_pos, uint32_t& out_reg,
                 std::string& out_swz) {
  size_t p = start;
  while (p < expr.size() && (expr[p] == ' ' || expr[p] == '\t')) ++p;
  if (p >= expr.size() || expr[p] != 'r') return false;
  ++p;
  uint32_t reg = 0;
  if (!ParseUnsignedIntAt(expr, p, reg) || reg >= 32u) return false;
  if (p >= expr.size() || expr[p] != '.') return false;
  ++p;
  size_t swz_start = p;
  while (p < expr.size() && SwzCharToComp(expr[p]) >= 0) ++p;
  if (p == swz_start || (p - swz_start) > 4u) return false;
  out_reg = reg;
  out_swz = expr.substr(swz_start, p - swz_start);
  end_pos = p;
  return true;
}

bool ParseConstScaleRef(const std::string& expr, size_t start, size_t& end_pos,
                        const float lit_c[4][4], const bool lit_valid[4][4], bool& out_is_lit,
                        uint32_t& out_reg, std::string& out_swz) {
  size_t p = start;
  while (p < expr.size() && (expr[p] == ' ' || expr[p] == '\t')) ++p;
  if (expr.compare(p, 4, "g_C(") == 0) {
    p += 4;
    uint32_t reg = 0;
    if (!ParseUnsignedIntAt(expr, p, reg) || reg >= 256u) return false;
    if (p + 1 >= expr.size() || expr[p] != ')' || expr[p + 1] != '.') return false;
    p += 2;
    const size_t swz_start = p;
    while (p < expr.size() && SwzCharToComp(expr[p]) >= 0) ++p;
    if (p == swz_start || (p - swz_start) > 4u) return false;
    out_is_lit = false;
    out_reg = reg;
    out_swz = expr.substr(swz_start, p - swz_start);
    end_pos = p;
    return true;
  }
  if (p < expr.size() && expr[p] == 'c') {
    ++p;
    uint32_t reg = 0;
    if (!ParseUnsignedIntAt(expr, p, reg) || reg < 252u || reg > 255u) return false;
    if (p >= expr.size() || expr[p] != '.') return false;
    ++p;
    const size_t swz_start = p;
    while (p < expr.size() && SwzCharToComp(expr[p]) >= 0) ++p;
    if (p == swz_start || (p - swz_start) > 4u) return false;
    for (size_t k = swz_start; k < p; ++k) {
      const int comp = SwzCharToComp(expr[k]);
      if (comp < 0 || !lit_valid[reg - 252u][comp]) {
        return false;
      }
    }
    out_is_lit = true;
    out_reg = reg - 252u;
    out_swz = expr.substr(swz_start, p - swz_start);
    end_pos = p;
    return true;
  }
  return false;
}

// Statically detect straight-line VFetchAttr(slot, scale * float(iVertexID)) bounds so
// particle/quad/instanced programmable-vfetch shaders only upload the vertices they read.
void AnalyzeVFetchIndexBoundsFromHlsl(const std::string& hlsl, uint32_t slot_count,
                                      std::vector<VFetchIndexBound>& out_bounds) {
  out_bounds.assign(slot_count, VFetchIndexBound{});
  if (slot_count == 0) return;

  const size_t main_pos = hlsl.find("void main(");
  if (main_pos == std::string::npos) return;
  const size_t r0_pos =
      hlsl.find("float4 r0 = float4(float(iVertexID), 0.0, 0.0, 0.0);", main_pos);
  if (r0_pos == std::string::npos) return;

  // Parse literal float4 c252..c255 declarations emitted by XenosRecomp before r0.
  float lit_c[4][4]{};
  bool lit_valid[4][4]{};
  {
    const std::string prelude = hlsl.substr(main_pos, r0_pos - main_pos);
    for (uint32_t ci = 0; ci < 4u; ++ci) {
      char tag[24];
      std::snprintf(tag, sizeof(tag), "float4 c%u = float4(", 252u + ci);
      size_t p = prelude.find(tag);
      if (p == std::string::npos) continue;
      p += std::strlen(tag);
      for (uint32_t comp = 0; comp < 4u; ++comp) {
        size_t af = prelude.find("asfloat(0x", p);
        if (af == std::string::npos) break;
        af += 10;
        uint32_t bits = 0;
        size_t digits = 0;
        while (af < prelude.size() && digits < 8u) {
          const char ch = prelude[af];
          uint32_t d = 0;
          if (ch >= '0' && ch <= '9') d = static_cast<uint32_t>(ch - '0');
          else if (ch >= 'a' && ch <= 'f') d = static_cast<uint32_t>(ch - 'a' + 10);
          else if (ch >= 'A' && ch <= 'F') d = static_cast<uint32_t>(ch - 'A' + 10);
          else break;
          bits = (bits << 4) | d;
          ++af;
          ++digits;
        }
        if (digits > 0 && af < prelude.size() && prelude[af] == 'u') {
          float fv = 0.0f;
          std::memcpy(&fv, &bits, 4);
          lit_c[ci][comp] = fv;
          lit_valid[ci][comp] = true;
        }
        p = af;
      }
    }
  }

  VFetchIndexBound reg_bound[32][4]{};
  bool is_vid[32][4]{};
  bool is_vid_biased[32][4]{};
  bool is_vid_half[32][4]{};
  bool is_frac[32][4]{};
  bool is_floor_scaled[32][4]{};
  int16_t rcp_w_reg[32][4]{};
  int16_t div_w_reg[32][4]{};
  int16_t rib_reg[32][4]{};
  int16_t rib_mul_y_reg[32][4]{};
  int16_t rib_base_reg[32][4]{};
  int16_t neg_cap_reg[32][4]{};
  int16_t wrap_sub_reg[32][4]{};
  std::string wrap_sub_src[32][4]{};
  int16_t wrap_ge_reg[32][4]{};
  std::string wrap_ge_src[32][4]{};
  int16_t wrapped_mod_reg[32][4]{};
  for (int r = 0; r < 32; ++r) {
    for (int c = 0; c < 4; ++c) {
      rcp_w_reg[r][c] = -1;
      div_w_reg[r][c] = -1;
      rib_reg[r][c] = -1;
      rib_mul_y_reg[r][c] = -1;
      rib_base_reg[r][c] = -1;
      neg_cap_reg[r][c] = -1;
      wrap_sub_reg[r][c] = -1;
      wrap_ge_reg[r][c] = -1;
      wrapped_mod_reg[r][c] = -1;
    }
  }
  is_vid[0][0] = true;
  VFetchIndexBound ps_bound{};
  bool ps_is_vid = false;
  bool ps_is_vid_biased = false;
  bool ps_is_vid_half = false;
  bool ps_is_frac = false;
  bool ps_is_floor_scaled = false;
  int16_t ps_rcp_w_reg = -1;
  int16_t ps_rib_reg = -1;
  int16_t ps_rib_base_reg = -1;
  int16_t ps_neg_cap_reg = -1;
  std::vector<uint8_t> slot_state(slot_count, 0u);  // 0=unseen, 1=set, 2=conflicting

  auto trim_ws = [](std::string& s) {
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    size_t j = s.size();
    while (j > i && (s[j - 1] == ' ' || s[j - 1] == '\t')) --j;
    s = s.substr(i, j - i);
  };
  auto SameBound = [](const VFetchIndexBound& a, const VFetchIndexBound& b) -> bool {
    return a.mode == b.mode && a.const_comp == b.const_comp && a.const_reg == b.const_reg &&
           a.literal_scale == b.literal_scale && a.bias_reg == b.bias_reg &&
           a.bias_comp == b.bias_comp && a.bound_flags == b.bound_flags &&
           a.literal_bias == b.literal_bias;
  };
  auto ParseFracUnaryExpr = [&](const std::string& rhs, size_t lhs_lanes) -> bool {
    if (lhs_lanes != 1u) return false;
    if (rhs.compare(0, 5, "frac(") != 0 || rhs.back() != ')') return false;
    std::string inner = rhs.substr(5, rhs.size() - 6);
    trim_ws(inner);
    size_t end_p = 0;
    uint32_t reg = 0;
    std::string swz;
    return ParseRegRef(inner, 0, end_p, reg, swz) && end_p == inner.size() && swz.size() == 1u;
  };
  auto ParseFracAffineExpr = [&](const std::string& rhs, size_t lhs_lanes,
                                 VFetchIndexBound out_lane[4]) -> bool {
    if (lhs_lanes != 1u) return false;
    const size_t plus = rhs.find('+');
    if (plus == std::string::npos || rhs.find('+', plus + 1) != std::string::npos) return false;
    if (rhs.find('-') != std::string::npos) return false;
    std::string t0 = rhs.substr(0, plus);
    std::string t1 = rhs.substr(plus + 1);
    trim_ws(t0);
    trim_ws(t1);
    auto MatchFracScaled = [&](const std::string& term, bool& a_lit, uint32_t& a_reg,
                               int& a_comp) -> bool {
      const size_t star = term.find('*');
      if (star == std::string::npos || term.find('*', star + 1) != std::string::npos) return false;
      std::string p0 = term.substr(0, star);
      std::string p1 = term.substr(star + 1);
      trim_ws(p0);
      trim_ws(p1);
      size_t end_r = 0, end_c = 0;
      uint32_t rr = 0, cr = 0;
      std::string rswz, cswz;
      bool lit = false;
      if (ParseRegRef(p0, 0, end_r, rr, rswz) && end_r == p0.size() &&
          ParseConstScaleRef(p1, 0, end_c, lit_c, lit_valid, lit, cr, cswz) &&
          end_c == p1.size()) {
      } else if (ParseConstScaleRef(p0, 0, end_c, lit_c, lit_valid, lit, cr, cswz) &&
                 end_c == p0.size() && ParseRegRef(p1, 0, end_r, rr, rswz) &&
                 end_r == p1.size()) {
      } else {
        return false;
      }
      if (rswz.size() != 1u || cswz.size() != 1u) return false;
      const int rc = SwzCharToComp(rswz[0]);
      const int cc = SwzCharToComp(cswz[0]);
      if (rc < 0 || cc < 0 || !is_frac[rr][rc]) return false;
      a_lit = lit;
      a_reg = cr;
      a_comp = cc;
      return true;
    };
    auto MatchConstScalar = [&](const std::string& term, bool& b_lit, uint32_t& b_reg,
                                int& b_comp) -> bool {
      size_t end_c = 0;
      uint32_t cr = 0;
      std::string cswz;
      bool lit = false;
      if (!ParseConstScaleRef(term, 0, end_c, lit_c, lit_valid, lit, cr, cswz) ||
          end_c != term.size() || cswz.size() != 1u) {
        return false;
      }
      const int cc = SwzCharToComp(cswz[0]);
      if (cc < 0) return false;
      b_lit = lit;
      b_reg = cr;
      b_comp = cc;
      return true;
    };
    bool a_lit = false, b_lit = false;
    uint32_t a_reg = 0, b_reg = 0;
    int a_comp = 0, b_comp = 0;
    if (!((MatchFracScaled(t0, a_lit, a_reg, a_comp) &&
           MatchConstScalar(t1, b_lit, b_reg, b_comp)) ||
          (MatchConstScalar(t0, b_lit, b_reg, b_comp) &&
           MatchFracScaled(t1, a_lit, a_reg, a_comp)))) {
      return false;
    }
    VFetchIndexBound bd{};
    bd.mode = 3u;
    if (a_lit) {
      const float av = lit_c[a_reg][a_comp];
      if (!std::isfinite(av) || av < 0.0f || av > 1024.0f) return false;
      bd.bound_flags |= 1u;
      bd.literal_scale = av;
    } else {
      bd.const_reg = static_cast<uint16_t>(a_reg);
      bd.const_comp = static_cast<uint8_t>(a_comp);
    }
    if (b_lit) {
      const float bv = lit_c[b_reg][b_comp];
      if (!std::isfinite(bv) || bv < 0.0f || bv > 1024.0f) return false;
      bd.bound_flags |= 2u;
      bd.literal_bias = bv;
    } else {
      bd.bias_reg = static_cast<uint16_t>(b_reg);
      bd.bias_comp = static_cast<uint8_t>(b_comp);
    }
    out_lane[0] = bd;
    return true;
  };
  auto ParseVidPlusSmallLitExpr = [&](const std::string& rhs, size_t lhs_lanes,
                                      bool& out_is_half) -> bool {
    out_is_half = false;
    if (lhs_lanes != 1u) return false;
    const size_t plus = rhs.find('+');
    if (plus == std::string::npos || rhs.find('+', plus + 1) != std::string::npos) return false;
    if (rhs.find('-') != std::string::npos || rhs.find('*') != std::string::npos) return false;
    std::string t0 = rhs.substr(0, plus);
    std::string t1 = rhs.substr(plus + 1);
    trim_ws(t0);
    trim_ws(t1);
    auto MatchVidAndLit = [&](const std::string& vr, const std::string& lr) -> bool {
      size_t end_r = 0, end_c = 0;
      uint32_t rr = 0, cr = 0;
      std::string rswz, cswz;
      bool lit = false;
      if (!ParseRegRef(vr, 0, end_r, rr, rswz) || end_r != vr.size() || rswz.size() != 1u) {
        return false;
      }
      const int rc = SwzCharToComp(rswz[0]);
      if (rc < 0 || !is_vid[rr][rc]) return false;
      if (!ParseConstScaleRef(lr, 0, end_c, lit_c, lit_valid, lit, cr, cswz) ||
          end_c != lr.size() || !lit || cswz.size() != 1u) {
        return false;
      }
      const int cc = SwzCharToComp(cswz[0]);
      if (cc < 0) return false;
      const float cv = lit_c[cr][cc];
      if (cv == 0.5f) out_is_half = true;
      return std::isfinite(cv) && cv >= 0.0f && cv <= 1.0f;
    };
    return MatchVidAndLit(t0, t1) || MatchVidAndLit(t1, t0);
  };
  auto ParseSingleReg = [&](std::string expr, uint32_t& out_r, int& out_c) -> bool {
    trim_ws(expr);
    size_t ep = 0;
    std::string swz;
    if (!ParseRegRef(expr, 0, ep, out_r, swz) || ep != expr.size() || swz.size() != 1u) {
      return false;
    }
    out_c = SwzCharToComp(swz[0]);
    return out_c >= 0;
  };
  auto ParseConstComp = [&](std::string expr, uint32_t& out_r, int& out_c) -> bool {
    trim_ws(expr);
    size_t ep = 0;
    bool is_lit = false;
    std::string swz;
    if (!ParseConstScaleRef(expr, 0, ep, lit_c, lit_valid, is_lit, out_r, swz) ||
        ep != expr.size() || is_lit || swz.size() != 1u) {
      return false;
    }
    out_c = SwzCharToComp(swz[0]);
    return out_c >= 0;
  };
  auto CanonicalReg = [](uint32_t r, int c) -> std::string {
    static constexpr char kSwz[4] = {'x', 'y', 'z', 'w'};
    return "r" + std::to_string(r) + "." + kSwz[c];
  };
  auto ParseFloorScaledExpr = [&](const std::string& rhs, size_t lhs_lanes,
                                  VFetchIndexBound out_lane[4]) -> bool {
    if (lhs_lanes != 1u) return false;
    size_t open_len = 0;
    if (rhs.compare(0, 6, "floor(") == 0) {
      open_len = 6;
    } else if (rhs.compare(0, 6, "trunc(") == 0) {
      open_len = 6;
    } else {
      return false;
    }
    if (rhs.back() != ')') return false;
    std::string inner = rhs.substr(open_len, rhs.size() - open_len - 1);
    trim_ws(inner);
    size_t end_p = 0;
    uint32_t rr = 0;
    std::string rswz;
    if (!ParseRegRef(inner, 0, end_p, rr, rswz) || end_p != inner.size() || rswz.size() != 1u) {
      return false;
    }
    const int rc = SwzCharToComp(rswz[0]);
    if (rc < 0) return false;
    const auto& bd = reg_bound[rr][rc];
    if (bd.mode != 1u && bd.mode != 2u) return false;
    out_lane[0] = bd;
    return true;
  };
  auto ParseModRemainderExpr = [&](const std::string& rhs, size_t lhs_lanes,
                                   VFetchIndexBound out_lane[4]) -> bool {
    if (lhs_lanes != 1u) return false;
    const size_t plus = rhs.find('+');
    if (plus == std::string::npos || rhs.find('+', plus + 1) != std::string::npos) return false;
    std::string t0 = rhs.substr(0, plus);
    std::string t1 = rhs.substr(plus + 1);
    trim_ws(t0);
    trim_ws(t1);
    auto MatchNegFloorMulMod = [&](const std::string& mul_term, const std::string& vid_term) -> bool {
      size_t end_v = 0;
      uint32_t vr = 0;
      std::string vswz;
      if (!ParseRegRef(vid_term, 0, end_v, vr, vswz) || end_v != vid_term.size() ||
          vswz.size() != 1u) {
        return false;
      }
      const int vc = SwzCharToComp(vswz[0]);
      if (vc < 0 || !is_vid[vr][vc]) return false;
      if (mul_term.empty() || mul_term[0] != '-') return false;
      std::string rest = mul_term.substr(1);
      trim_ws(rest);
      const size_t star = rest.find('*');
      if (star == std::string::npos || rest.find('*', star + 1) != std::string::npos) return false;
      std::string p0 = rest.substr(0, star);
      std::string p1 = rest.substr(star + 1);
      trim_ws(p0);
      trim_ws(p1);
      size_t end_f = 0, end_m = 0;
      uint32_t fr = 0, mr = 0;
      std::string fswz, mswz;
      bool mlit = false;
      if (ParseRegRef(p0, 0, end_f, fr, fswz) && end_f == p0.size() &&
          ParseConstScaleRef(p1, 0, end_m, lit_c, lit_valid, mlit, mr, mswz) &&
          end_m == p1.size()) {
      } else if (ParseConstScaleRef(p0, 0, end_m, lit_c, lit_valid, mlit, mr, mswz) &&
                 end_m == p0.size() && ParseRegRef(p1, 0, end_f, fr, fswz) &&
                 end_f == p1.size()) {
      } else {
        return false;
      }
      if (fswz.size() != 1u || mswz.size() != 1u) return false;
      const int fc = SwzCharToComp(fswz[0]);
      const int mc = SwzCharToComp(mswz[0]);
      if (fc < 0 || mc < 0 || !is_floor_scaled[fr][fc]) return false;
      VFetchIndexBound bd{};
      bd.mode = 3u;
      bd.bound_flags = 2u;
      bd.literal_bias = 0.0f;
      if (mlit) {
        const float mv = lit_c[mr][mc];
        if (!std::isfinite(mv) || mv < 1.0f || mv > 65536.0f) return false;
        bd.bound_flags |= 1u;
        bd.literal_scale = mv;
      } else {
        bd.const_reg = static_cast<uint16_t>(mr);
        bd.const_comp = static_cast<uint8_t>(mc);
      }
      out_lane[0] = bd;
      return true;
    };
    return MatchNegFloorMulMod(t0, t1) || MatchNegFloorMulMod(t1, t0);
  };
  auto ParseMulScaleExpr = [&](const std::string& rhs, size_t lhs_lanes,
                               VFetchIndexBound out_lane[4]) -> bool {
    const size_t star = rhs.find('*');
    if (star == std::string::npos || rhs.find('*', star + 1) != std::string::npos) return false;
    if (rhs.find('+') != std::string::npos || rhs.find('-') != std::string::npos ||
        (rhs.find('(') != std::string::npos && rhs.find("g_C(") == std::string::npos)) {
      return false;
    }
    std::string a = rhs.substr(0, star);
    std::string b = rhs.substr(star + 1);
    auto trim = [](std::string& s) {
      size_t i = 0;
      while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
      size_t j = s.size();
      while (j > i && (s[j - 1] == ' ' || s[j - 1] == '\t')) --j;
      s = s.substr(i, j - i);
    };
    trim(a);
    trim(b);
    size_t end_a = 0, end_b = 0;
    uint32_t r_reg = 0, c_reg = 0;
    std::string r_swz, c_swz;
    bool is_lit = false;
    bool ok = false;
    if (ParseRegRef(a, 0, end_a, r_reg, r_swz) && end_a == a.size() &&
        ParseConstScaleRef(b, 0, end_b, lit_c, lit_valid, is_lit, c_reg, c_swz) &&
        end_b == b.size()) {
      ok = true;
    } else if (ParseConstScaleRef(a, 0, end_a, lit_c, lit_valid, is_lit, c_reg, c_swz) &&
               end_a == a.size() && ParseRegRef(b, 0, end_b, r_reg, r_swz) &&
               end_b == b.size()) {
      ok = true;
    }
    if (!ok || r_swz.size() != lhs_lanes || c_swz.size() != lhs_lanes) return false;
    for (size_t i = 0; i < lhs_lanes; ++i) {
      const int rc = SwzCharToComp(r_swz[i]);
      const int cc = SwzCharToComp(c_swz[i]);
      if (rc < 0 || cc < 0 || !(is_vid[r_reg][rc] || is_vid_biased[r_reg][rc])) return false;
      VFetchIndexBound bd{};
      if (is_lit) {
        const float sc = lit_c[c_reg][cc];
        if (sc > 0.0f && sc <= 1.0f) {
          bd.mode = 1u;
          bd.literal_scale = sc;
        }
      } else {
        bd.mode = 2u;
        bd.const_reg = static_cast<uint16_t>(c_reg);
        bd.const_comp = static_cast<uint8_t>(cc);
      }
      out_lane[i] = bd;
    }
    return true;
  };

  size_t line_start = hlsl.find('\n', r0_pos);
  if (line_start == std::string::npos) return;
  ++line_start;
  size_t rest_pos = line_start;
  while (line_start < hlsl.size()) {
    size_t line_end = hlsl.find('\n', line_start);
    if (line_end == std::string::npos) line_end = hlsl.size();
    rest_pos = line_start;
    std::string line = hlsl.substr(line_start, line_end - line_start);
    line_start = (line_end < hlsl.size()) ? (line_end + 1) : hlsl.size();

    size_t p = 0;
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t' || line[p] == '\r')) ++p;
    if (p >= line.size()) continue;
    if (line.compare(p, 2, "if") == 0 || line.compare(p, 3, "for") == 0 ||
        line.compare(p, 5, "while") == 0 || line.compare(p, 4, "loop") == 0 ||
        line.compare(p, 6, "switch") == 0 || line.compare(p, 2, "do") == 0 ||
        line[p] == '{' || line[p] == '}' || line.compare(p, 6, "return") == 0) {
      break;
    }
    if (line.compare(p, 7, "float4 ") == 0 || line.compare(p, 6, "float ") == 0 ||
        line.compare(p, 4, "int ") == 0 || line.compare(p, 5, "bool ") == 0) {
      continue;
    }

    // Check any VFetchAttr calls on this line before updating destination register state.
    size_t vp = p;
    while ((vp = line.find("VFetchAttr(", vp)) != std::string::npos) {
      size_t q = vp + 11;
      uint32_t slot = 0;
      if (ParseUnsignedIntAt(line, q, slot) && slot < slot_count) {
        if (q < line.size() && line[q] == 'u') ++q;
        if (q < line.size() && line[q] == ',') {
          ++q;
          size_t reg_end = 0;
          uint32_t ir = 0;
          std::string iswz;
          VFetchIndexBound bd{};
          if (ParseRegRef(line, q, reg_end, ir, iswz) && iswz.size() == 1u) {
            const int ic = SwzCharToComp(iswz[0]);
            if (ic >= 0) {
              bd = reg_bound[ir][ic];
              if (bd.mode == 0u && is_vid[ir][ic]) {
                bd.mode = 4u;
              }
            }
          }
          if (slot_state[slot] == 0u) {
            out_bounds[slot] = bd;
            slot_state[slot] = 1u;
          } else if (slot_state[slot] == 1u && !SameBound(out_bounds[slot], bd)) {
            out_bounds[slot] = VFetchIndexBound{};
            slot_state[slot] = 2u;
          }
        }
      }
      vp += 11;
    }

    const size_t eq = line.find('=', p);
    const size_t semi = line.find(';', p);
    if (eq == std::string::npos || semi == std::string::npos || eq > semi) continue;
    std::string rhs = line.substr(eq + 1, semi - (eq + 1));
    {
      size_t i = 0;
      while (i < rhs.size() && (rhs[i] == ' ' || rhs[i] == '\t')) ++i;
      size_t j = rhs.size();
      while (j > i && (rhs[j - 1] == ' ' || rhs[j - 1] == '\t')) --j;
      rhs = rhs.substr(i, j - i);
    }

    if (line.compare(p, 3, "ps ") == 0 || line.compare(p, 3, "ps=") == 0) {
      VFetchIndexBound lane[4]{};
      ps_is_vid = false;
      ps_is_vid_biased = false;
      ps_is_vid_half = false;
      ps_is_frac = false;
      ps_is_floor_scaled = false;
      ps_rcp_w_reg = -1;
      ps_rib_reg = -1;
      ps_rib_base_reg = -1;
      ps_neg_cap_reg = -1;
      if (rhs.compare(0, 10, "clamp(rcp(") == 0) {
        const size_t cp = rhs.find("),", 10);
        if (cp != std::string::npos) {
          uint32_t cr = 0;
          int cc = -1;
          if (ParseConstComp(rhs.substr(10, cp - 10), cr, cc) && cc == 3) {
            ps_rcp_w_reg = static_cast<int16_t>(cr);
          }
        }
      } else if (rhs.compare(0, 6, "trunc(") == 0 && rhs.back() == ')') {
        std::string inner = rhs.substr(6, rhs.size() - 7);
        trim_ws(inner);
        uint32_t rr = 0, cr = 0;
        int rc = -1, cc = -1;
        if (inner.size() > 1 && inner[0] == '-' &&
            ParseConstComp(inner.substr(1), cr, cc) && cc == 1) {
          ps_neg_cap_reg = static_cast<int16_t>(cr);
        } else if (ParseSingleReg(inner, rr, rc) && div_w_reg[rr][rc] >= 0) {
          ps_rib_reg = div_w_reg[rr][rc];
        } else if (ParseFloorScaledExpr(rhs, 1u, lane)) {
          ps_bound = lane[0];
          ps_is_floor_scaled = true;
        }
      }
      if (ps_rcp_w_reg < 0 && ps_rib_reg < 0 && ps_neg_cap_reg < 0 && !ps_is_floor_scaled) {
        bool is_half = false;
        if (ParseMulScaleExpr(rhs, 1u, lane)) {
          ps_bound = lane[0];
        } else if (ParseFracAffineExpr(rhs, 1u, lane)) {
          ps_bound = lane[0];
        } else if (ParseModRemainderExpr(rhs, 1u, lane)) {
          ps_bound = lane[0];
        } else if (ParseFloorScaledExpr(rhs, 1u, lane)) {
          ps_bound = lane[0];
          ps_is_floor_scaled = true;
        } else if (ParseVidPlusSmallLitExpr(rhs, 1u, is_half)) {
          ps_bound = VFetchIndexBound{};
          ps_is_vid_biased = true;
          ps_is_vid_half = is_half;
        } else if (ParseFracUnaryExpr(rhs, 1u)) {
          ps_bound = VFetchIndexBound{};
          ps_is_frac = true;
        } else {
          ps_bound = VFetchIndexBound{};
        }
      } else {
        ps_bound = VFetchIndexBound{};
      }
      continue;
    }

    size_t lhs_end = 0;
    uint32_t dst_reg = 0;
    std::string dst_swz;
    if (ParseRegRef(line, p, lhs_end, dst_reg, dst_swz)) {
      VFetchIndexBound lane[4]{};
      bool lane_vid[4]{};
      bool lane_vid_biased[4]{};
      bool lane_vid_half[4]{};
      bool lane_frac[4]{};
      bool lane_floor_scaled[4]{};
      int16_t lane_rcp_w[4] = {-1, -1, -1, -1};
      int16_t lane_div_w[4] = {-1, -1, -1, -1};
      int16_t lane_rib[4] = {-1, -1, -1, -1};
      int16_t lane_rib_mul_y[4] = {-1, -1, -1, -1};
      int16_t lane_rib_base[4] = {-1, -1, -1, -1};
      int16_t lane_neg_cap[4] = {-1, -1, -1, -1};
      int16_t lane_wrap_sub[4] = {-1, -1, -1, -1};
      std::string lane_wrap_sub_src[4]{};
      int16_t lane_wrap_ge[4] = {-1, -1, -1, -1};
      std::string lane_wrap_ge_src[4]{};
      int16_t lane_wrapped_mod[4] = {-1, -1, -1, -1};
      bool is_half = false;
      bool matched_ribbon = false;
      if (dst_swz.size() == 1u && rhs == "ps") {
        lane[0] = ps_bound;
        lane_vid[0] = ps_is_vid;
        lane_vid_biased[0] = ps_is_vid_biased;
        lane_vid_half[0] = ps_is_vid_half;
        lane_frac[0] = ps_is_frac;
        lane_floor_scaled[0] = ps_is_floor_scaled;
        lane_rcp_w[0] = ps_rcp_w_reg;
        lane_rib[0] = ps_rib_reg;
        lane_rib_base[0] = ps_rib_base_reg;
        lane_neg_cap[0] = ps_neg_cap_reg;
        matched_ribbon = (ps_rcp_w_reg >= 0 || ps_rib_reg >= 0 || ps_rib_base_reg >= 0 ||
                          ps_neg_cap_reg >= 0 || ps_is_vid_half);
      } else if (rhs.compare(0, 6, "trunc(") == 0 && rhs.back() == ')') {
        size_t rend = 0;
        uint32_t rr = 0;
        std::string rswz;
        std::string inner = rhs.substr(6, rhs.size() - 7);
        trim_ws(inner);
        if (ParseRegRef(inner, 0, rend, rr, rswz) && rend == inner.size() &&
            rswz.size() == dst_swz.size()) {
          for (size_t i = 0; i < dst_swz.size(); ++i) {
            const int rc = SwzCharToComp(rswz[i]);
            if (rc >= 0 && rib_mul_y_reg[rr][rc] >= 0) {
              lane_rib_base[i] = rib_mul_y_reg[rr][rc];
              matched_ribbon = true;
            } else if (rc >= 0 && div_w_reg[rr][rc] >= 0) {
              lane_rib[i] = div_w_reg[rr][rc];
              matched_ribbon = true;
            }
          }
          if (dst_swz.size() == 1u && !matched_ribbon && ParseFloorScaledExpr(rhs, 1u, lane)) {
            lane_floor_scaled[0] = true;
          }
        }
      } else if (rhs.compare(0, 7, "select(") == 0 && rhs.back() == ')') {
        const size_t c1 = rhs.find(',', 7);
        const size_t c2 = (c1 != std::string::npos) ? rhs.find(',', c1 + 1) : std::string::npos;
        if (dst_swz.size() == 1u && c1 != std::string::npos && c2 != std::string::npos) {
          std::string cond = rhs.substr(7, c1 - 7);
          std::string fv = rhs.substr(c1 + 1, c2 - c1 - 1);
          std::string tv = rhs.substr(c2 + 1, rhs.size() - c2 - 2);
          trim_ws(cond);
          trim_ws(fv);
          trim_ws(tv);
          const size_t eq0 = cond.find("== 0.0");
          uint32_t cr = 0, fr = 0, tr = 0;
          int cc = -1, fc = -1, tc = -1;
          if (eq0 != std::string::npos && ParseSingleReg(cond.substr(0, eq0), cr, cc) &&
              ParseSingleReg(fv, fr, fc) && ParseSingleReg(tv, tr, tc)) {
            const std::string fcanon = CanonicalReg(fr, fc);
            if (wrap_ge_reg[cr][cc] >= 0 && wrap_ge_src[cr][cc] == fcanon &&
                wrap_sub_reg[tr][tc] == wrap_ge_reg[cr][cc] && wrap_sub_src[tr][tc] == fcanon) {
              lane_wrapped_mod[0] = wrap_ge_reg[cr][cc];
              matched_ribbon = true;
            }
          }
        }
      } else {
        const size_t ge_pos = rhs.find(">=");
        const size_t star_pos = rhs.find('*');
        const size_t plus_pos = rhs.find('+');
        if (dst_swz.size() == 1u && ge_pos != std::string::npos) {
          uint32_t rr = 0, cr = 0;
          int rc = -1, cc = -1;
          if (ParseSingleReg(rhs.substr(0, ge_pos), rr, rc) &&
              ParseConstComp(rhs.substr(ge_pos + 2), cr, cc) && cc == 1) {
            lane_wrap_ge[0] = static_cast<int16_t>(cr);
            lane_wrap_ge_src[0] = CanonicalReg(rr, rc);
            matched_ribbon = true;
          }
        } else if (star_pos != std::string::npos && plus_pos == std::string::npos &&
                   rhs.find('-') == std::string::npos) {
          std::string a = rhs.substr(0, star_pos);
          std::string b = rhs.substr(star_pos + 1);
          trim_ws(a);
          trim_ws(b);
          uint32_t ar = 0, br = 0;
          int ac = -1, bc = -1;
          size_t ea = 0, eb = 0;
          std::string aswz, bswz;
          bool is_lit = false;
          if (dst_swz.size() == 1u && ParseSingleReg(a, ar, ac) && ParseSingleReg(b, br, bc)) {
            if (is_vid_half[ar][ac] && rcp_w_reg[br][bc] >= 0) {
              lane_div_w[0] = rcp_w_reg[br][bc];
              matched_ribbon = true;
            } else if (is_vid_half[br][bc] && rcp_w_reg[ar][ac] >= 0) {
              lane_div_w[0] = rcp_w_reg[ar][ac];
              matched_ribbon = true;
            }
          } else if (ParseRegRef(a, 0, ea, ar, aswz) && ea == a.size() &&
                     ParseConstScaleRef(b, 0, eb, lit_c, lit_valid, is_lit, br, bswz) &&
                     eb == b.size() && !is_lit && aswz.size() == dst_swz.size() &&
                     bswz.size() == dst_swz.size()) {
            for (size_t i = 0; i < dst_swz.size(); ++i) {
              const int rc = SwzCharToComp(aswz[i]);
              const int cc = SwzCharToComp(bswz[i]);
              if (rc >= 0 && cc == 1 && rib_reg[ar][rc] == static_cast<int16_t>(br)) {
                lane_rib_mul_y[i] = static_cast<int16_t>(br);
                matched_ribbon = true;
              }
            }
          }
        } else if (dst_swz.size() == 1u && plus_pos != std::string::npos &&
                   rhs.find('+', plus_pos + 1) == std::string::npos &&
                   rhs.find('-') == std::string::npos && star_pos == std::string::npos) {
          std::string a = rhs.substr(0, plus_pos);
          std::string b = rhs.substr(plus_pos + 1);
          trim_ws(a);
          trim_ws(b);
          uint32_t ar = 0, br = 0;
          int ac = -1, bc = -1;
          if (ParseSingleReg(a, ar, ac) && ParseSingleReg(b, br, bc)) {
            if (neg_cap_reg[br][bc] >= 0) {
              lane_wrap_sub[0] = neg_cap_reg[br][bc];
              lane_wrap_sub_src[0] = CanonicalReg(ar, ac);
              matched_ribbon = true;
            } else if (neg_cap_reg[ar][ac] >= 0) {
              lane_wrap_sub[0] = neg_cap_reg[ar][ac];
              lane_wrap_sub_src[0] = CanonicalReg(br, bc);
              matched_ribbon = true;
            } else if ((rib_base_reg[ar][ac] >= 0 &&
                        wrapped_mod_reg[br][bc] == rib_base_reg[ar][ac]) ||
                       (rib_base_reg[br][bc] >= 0 &&
                        wrapped_mod_reg[ar][ac] == rib_base_reg[br][bc])) {
              const int16_t rreg =
                  (rib_base_reg[ar][ac] >= 0) ? rib_base_reg[ar][ac] : rib_base_reg[br][bc];
              lane[0].mode = 5u;
              lane[0].const_reg = static_cast<uint16_t>(rreg);
              matched_ribbon = true;
            }
          }
        }
      }
      if (!matched_ribbon) {
        if (ParseMulScaleExpr(rhs, dst_swz.size(), lane)) {
          // populated
        } else if (ParseFracAffineExpr(rhs, dst_swz.size(), lane)) {
          // populated
        } else if (ParseModRemainderExpr(rhs, dst_swz.size(), lane)) {
          // populated
        } else if (ParseFloorScaledExpr(rhs, dst_swz.size(), lane)) {
          lane_floor_scaled[0] = true;
        } else if (ParseVidPlusSmallLitExpr(rhs, dst_swz.size(), is_half)) {
          lane_vid_biased[0] = true;
          lane_vid_half[0] = is_half;
        } else if (ParseFracUnaryExpr(rhs, dst_swz.size())) {
          lane_frac[0] = true;
        } else {
          size_t rend = 0;
          uint32_t rr = 0;
          std::string rswz;
          if (ParseRegRef(rhs, 0, rend, rr, rswz) && rend == rhs.size() &&
              rswz.size() == dst_swz.size()) {
            for (size_t i = 0; i < dst_swz.size(); ++i) {
              const int rc = SwzCharToComp(rswz[i]);
              if (rc >= 0) {
                lane[i] = reg_bound[rr][rc];
                lane_vid[i] = is_vid[rr][rc];
                lane_vid_biased[i] = is_vid_biased[rr][rc];
                lane_vid_half[i] = is_vid_half[rr][rc];
                lane_frac[i] = is_frac[rr][rc];
                lane_floor_scaled[i] = is_floor_scaled[rr][rc];
                lane_rcp_w[i] = rcp_w_reg[rr][rc];
                lane_div_w[i] = div_w_reg[rr][rc];
                lane_rib[i] = rib_reg[rr][rc];
                lane_rib_mul_y[i] = rib_mul_y_reg[rr][rc];
                lane_rib_base[i] = rib_base_reg[rr][rc];
                lane_neg_cap[i] = neg_cap_reg[rr][rc];
                lane_wrap_sub[i] = wrap_sub_reg[rr][rc];
                lane_wrap_sub_src[i] = wrap_sub_src[rr][rc];
                lane_wrap_ge[i] = wrap_ge_reg[rr][rc];
                lane_wrap_ge_src[i] = wrap_ge_src[rr][rc];
                lane_wrapped_mod[i] = wrapped_mod_reg[rr][rc];
              }
            }
          }
        }
      }
      for (size_t i = 0; i < dst_swz.size(); ++i) {
        const int dc = SwzCharToComp(dst_swz[i]);
        if (dc >= 0) {
          reg_bound[dst_reg][dc] = lane[i];
          is_vid[dst_reg][dc] = lane_vid[i];
          is_vid_biased[dst_reg][dc] = lane_vid_biased[i];
          is_vid_half[dst_reg][dc] = lane_vid_half[i];
          is_frac[dst_reg][dc] = lane_frac[i];
          is_floor_scaled[dst_reg][dc] = lane_floor_scaled[i];
          rcp_w_reg[dst_reg][dc] = lane_rcp_w[i];
          div_w_reg[dst_reg][dc] = lane_div_w[i];
          rib_reg[dst_reg][dc] = lane_rib[i];
          rib_mul_y_reg[dst_reg][dc] = lane_rib_mul_y[i];
          rib_base_reg[dst_reg][dc] = lane_rib_base[i];
          neg_cap_reg[dst_reg][dc] = lane_neg_cap[i];
          wrap_sub_reg[dst_reg][dc] = lane_wrap_sub[i];
          wrap_sub_src[dst_reg][dc] = lane_wrap_sub_src[i];
          wrap_ge_reg[dst_reg][dc] = lane_wrap_ge[i];
          wrap_ge_src[dst_reg][dc] = lane_wrap_ge_src[i];
          wrapped_mod_reg[dst_reg][dc] = lane_wrapped_mod[i];
        }
      }
    }
  }

  // Conservatively clear any slot referenced again after the straight-line prelude.
  size_t tp = rest_pos;
  while ((tp = hlsl.find("VFetchAttr(", tp)) != std::string::npos) {
    size_t q = tp + 11;
    uint32_t slot = 0;
    if (ParseUnsignedIntAt(hlsl, q, slot) && slot < slot_count) {
      out_bounds[slot] = VFetchIndexBound{};
    }
    tp += 11;
  }
}

void ParseDxilIsg1Inputs(const std::vector<uint8_t>& dxil, std::vector<Isg1Input>& out) {
  out.clear();
  if (dxil.size() < 36 || std::memcmp(dxil.data(), "DXBC", 4) != 0) return;
  uint32_t chunk_count = 0;
  std::memcpy(&chunk_count, dxil.data() + 28, 4);
  for (uint32_t ci = 0; ci < chunk_count && 32u + (ci + 1u) * 4u <= dxil.size(); ++ci) {
    uint32_t off = 0;
    std::memcpy(&off, dxil.data() + 32u + ci * 4u, 4);
    if (off > dxil.size() || dxil.size() - off < 16u) continue;
    if (std::memcmp(dxil.data() + off, "ISG1", 4) != 0) continue;
    uint32_t chunk_sz = 0;
    std::memcpy(&chunk_sz, dxil.data() + off + 4u, 4);
    if (chunk_sz < 8u || chunk_sz > dxil.size() - (off + 8u)) break;
    const uint8_t* isg = dxil.data() + off + 8u;
    uint32_t elem_count = 0;
    std::memcpy(&elem_count, isg, 4);
    const uint32_t max_elems = (chunk_sz - 8u) / 32u;
    elem_count = std::min(elem_count, max_elems);
    out.reserve(elem_count);
    for (uint32_t ei = 0; ei < elem_count; ++ei) {
      const uint8_t* rec = isg + 8u + ei * 32u;
      uint32_t name_off = 0, sem_idx = 0, sv_type = 0, comp_type = 0;
      std::memcpy(&name_off, rec + 4u, 4);
      std::memcpy(&sem_idx, rec + 8u, 4);
      std::memcpy(&sv_type, rec + 12u, 4);
      std::memcpy(&comp_type, rec + 16u, 4);
      if (sv_type != 0 || name_off >= chunk_sz) continue;
      const char* raw_name = reinterpret_cast<const char*>(isg + name_off);
      const size_t max_len = chunk_sz - name_off;
      size_t len = 0;
      while (len < max_len && raw_name[len] != '\0') ++len;
      out.push_back(Isg1Input{std::string(raw_name, len), sem_idx, comp_type});
    }
    break;
  }
}

void WriteShaderMeta(const std::filesystem::path& dxil_path, uint32_t max_const_bytes,
                     const std::vector<VFetchIndexBound>& bounds) {
  auto meta_path = dxil_path;
  meta_path.replace_extension(".meta");
  std::ofstream mofs(meta_path, std::ios::binary | std::ios::trunc);
  if (mofs.is_open()) {
    const uint32_t count = static_cast<uint32_t>(std::min<size_t>(bounds.size(), 16u));
    const uint32_t words[3] = {kShaderMetaMagicV6, max_const_bytes, count};
    mofs.write(reinterpret_cast<const char*>(words), sizeof(words));
    if (count > 0) {
      mofs.write(reinterpret_cast<const char*>(bounds.data()), count * sizeof(VFetchIndexBound));
    }
  }
}

bool ReadShaderMeta(const std::filesystem::path& dxil_path, uint32_t& out_max_const_bytes,
                    bool expect_vfetch_bounds, uint32_t slot_count,
                    std::vector<VFetchIndexBound>& out_bounds) {
  auto meta_path = dxil_path;
  meta_path.replace_extension(".meta");
  std::ifstream mifs(meta_path, std::ios::binary);
  if (!mifs.is_open()) return false;
  uint32_t words[2]{};
  if (!mifs.read(reinterpret_cast<char*>(words), sizeof(words))) return false;
  if (words[1] < 256u || words[1] > 4096u || (words[1] & 255u) != 0u) return false;
  if (words[0] == kShaderMetaMagic || words[0] == kShaderMetaMagicV2 ||
      words[0] == kShaderMetaMagicV3 || words[0] == kShaderMetaMagicV4 ||
      words[0] == kShaderMetaMagicV5) {
    if (expect_vfetch_bounds) return false;  // Upgrade vfetch .meta once from cached .hlsl
    out_max_const_bytes = words[1];
    return true;
  }
  if (words[0] != kShaderMetaMagicV6) return false;
  uint32_t count = 0;
  if (!mifs.read(reinterpret_cast<char*>(&count), sizeof(count))) return false;
  if (count > 16u) return false;
  if (expect_vfetch_bounds && count != std::min<uint32_t>(slot_count, 16u)) return false;
  out_bounds.resize(count);
  if (count > 0 && !mifs.read(reinterpret_cast<char*>(out_bounds.data()),
                              count * sizeof(VFetchIndexBound))) {
    out_bounds.clear();
    return false;
  }
  out_max_const_bytes = words[1];
  return true;
}
}  // namespace

bool ShaderCache::LoadCachedDxilByHash(uint64_t hash, bool is_pixel,
                                       std::vector<uint8_t>& out_dxil) {
  out_dxil.clear();
  {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    auto it = cache_.find(hash);
    if (it != cache_.end() && it->second && !it->second->dxil.empty()) {
      out_dxil = it->second->dxil;
      return true;
    }
  }
  if (cache_dir_.empty()) return false;
  char name[48];
  std::snprintf(name, sizeof(name), "%016llx_%s.dxil",
                static_cast<unsigned long long>(hash), is_pixel ? "ps" : "vs");
  const auto disk_path = cache_dir_ / name;
  std::ifstream ifs(disk_path, std::ios::binary | std::ios::ate);
  if (!ifs.is_open()) return false;
  const auto fsize = ifs.tellg();
  if (fsize <= 0 || fsize > 64 * 1024 * 1024) return false;
  out_dxil.resize(static_cast<size_t>(fsize));
  ifs.seekg(0);
  if (!ifs.read(reinterpret_cast<char*>(out_dxil.data()), fsize)) {
    out_dxil.clear();
    return false;
  }
  return true;
}

std::vector<uint8_t> ShaderCache::CompileHlsl(const std::string& hlsl_source, bool is_pixel) {
  std::filesystem::path disk_path;
  if (!cache_dir_.empty()) {
    const uint64_t hash =
        XXH3_64bits(hlsl_source.data(), hlsl_source.size()) ^
        (is_pixel ? 0x484C534C5F505331ull : 0x484C534C5F565331ull);
    char name[64];
    std::snprintf(name, sizeof(name), "hlsl_%016llx_%s.dxil",
                  static_cast<unsigned long long>(hash), is_pixel ? "ps" : "vs");
    disk_path = cache_dir_ / name;
    std::ifstream ifs(disk_path, std::ios::binary | std::ios::ate);
    if (ifs.is_open()) {
      const auto fsize = ifs.tellg();
      if (fsize > 0) {
        std::vector<uint8_t> cached(static_cast<size_t>(fsize));
        ifs.seekg(0);
        if (ifs.read(reinterpret_cast<char*>(cached.data()), fsize)) {
          return cached;
        }
      }
    }
  }
  std::lock_guard<std::mutex> lock(dxc_mutex_);
  EnsureDxcInitialized();
  IDxcBlob* blob = dxc_->compiler.compile(hlsl_source, is_pixel, false, false);
  std::vector<uint8_t> out;
  if (blob) {
    const auto* ptr = static_cast<const uint8_t*>(blob->GetBufferPointer());
    out.assign(ptr, ptr + blob->GetBufferSize());
    blob->Release();
    if (!disk_path.empty() && !out.empty()) {
      std::ofstream ofs(disk_path, std::ios::binary | std::ios::trunc);
      if (ofs.is_open()) {
        ofs.write(reinterpret_cast<const char*>(out.data()),
                  static_cast<std::streamsize>(out.size()));
      }
    }
  }
  return out;
}

namespace {
#if defined(_WIN32)
bool SafeRecompileXenos(ShaderRecompiler* recompiler, const uint8_t* ptr,
                        const char* include_data, size_t include_size,
                        unsigned long* out_code) {
  __try {
    recompiler->recompile(ptr, std::string_view(include_data, include_size));
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    if (out_code) *out_code = GetExceptionCode();
    return false;
  }
}
#endif
}  // namespace

std::shared_ptr<CompiledShader> ShaderCache::GetOrCompileXenosShader(const uint8_t* shader_data,
                                                                     uint32_t max_bytes,
                                                                     bool is_pixel) {
  return CompileXenosShaderImpl(shader_data, max_bytes, is_pixel, nullptr);
}

std::shared_ptr<CompiledShader> ShaderCache::CompileXenosShaderImpl(const uint8_t* shader_data,
                                                                    uint32_t max_bytes,
                                                                    bool is_pixel,
                                                                    void* external_dxc) {
  if (!shader_data || max_bytes < 32) return nullptr;

  const uint32_t size = EstimateXenosShaderSize(shader_data, max_bytes);
  std::vector<VFetchSlot> vfetch_slots;
  bool uses_prog_vfetch = false;
  if (!is_pixel) {
    InspectVFetchSlots(shader_data, size, &vfetch_slots, uses_prog_vfetch);
  }
  const uint64_t hash = XXH3_64bits(shader_data, size) ^
                        (is_pixel ? 0x50535F5245424C4Bull
                                  : (uses_prog_vfetch ? 0x56535F5245425C4Aull : 0x56535F5245424C47ull));

  {
    std::lock_guard<std::mutex> lock(cache_mutex_);
    auto it = cache_.find(hash);
    if (it != cache_.end()) return it->second;
  }

  auto result = std::make_shared<CompiledShader>();
  result->hash = hash;
  result->is_pixel = is_pixel;
  result->uses_programmable_vfetch = uses_prog_vfetch;
  result->max_const_bytes = is_pixel ? (224u * 16u) : (256u * 16u);
  result->vfetch_slots = std::move(vfetch_slots);

  // Check on-disk DXIL cache
  std::filesystem::path disk_path;
  if (!cache_dir_.empty()) {
    char name[48];
    std::snprintf(name, sizeof(name), "%016llx_%s.dxil",
                  static_cast<unsigned long long>(hash), is_pixel ? "ps" : "vs");
    disk_path = cache_dir_ / name;
    std::ifstream ifs(disk_path, std::ios::binary | std::ios::ate);
    if (ifs.is_open()) {
      auto fsize = ifs.tellg();
      if (fsize > 0) {
        result->dxil.resize(static_cast<size_t>(fsize));
        ifs.seekg(0);
        ifs.read(reinterpret_cast<char*>(result->dxil.data()), fsize);
        if (!is_pixel && !uses_prog_vfetch) {
          ParseDxilIsg1Inputs(result->dxil, result->isg1_inputs);
        }
        // Prefer tiny .meta sidecar for max_const_bytes + vfetch index bounds; fall back to .hlsl once and write .meta.
        const uint32_t vf_slot_count =
            static_cast<uint32_t>(std::min<size_t>(result->vfetch_slots.size(), 16u));
        if (!ReadShaderMeta(disk_path, result->max_const_bytes, uses_prog_vfetch, vf_slot_count,
                            result->vfetch_bounds)) {
          auto hlsl_path = disk_path;
          hlsl_path.replace_extension(".hlsl");
          std::ifstream hifs(hlsl_path, std::ios::binary | std::ios::ate);
          if (hifs.is_open()) {
            auto hsize = hifs.tellg();
            if (hsize > 0) {
              std::string hlsl_src(static_cast<size_t>(hsize), '\0');
              hifs.seekg(0);
              hifs.read(hlsl_src.data(), hsize);
              result->max_const_bytes = ComputeMaxConstBytesFromHlsl(hlsl_src, is_pixel);
              if (uses_prog_vfetch) {
                AnalyzeVFetchIndexBoundsFromHlsl(hlsl_src, vf_slot_count, result->vfetch_bounds);
              }
              WriteShaderMeta(disk_path, result->max_const_bytes, result->vfetch_bounds);
            }
          }
        }
        std::lock_guard<std::mutex> lock(cache_mutex_);
        cache_[hash] = result;
        return result;
      }
    }
  }

  // Translate Xbox 360 Xenos microcode -> HLSL via XenosRecomp, then compile to DXIL via DXC
  const auto diag_sh_t0 =
      external_dxc ? std::chrono::steady_clock::time_point{} : std::chrono::steady_clock::now();
  double diag_dxc_ms = 0.0;
  double diag_disk_ms = 0.0;
  try {
    // If a shader has a stripped constant table (constantTableOffset == 0), synthesize a
    // ConstantTableContainer with a single Float4 array `g_C[0..min_def_reg-1]` covering
    // all non-literal registers so XenosRecomp preserves relative `a0` / `aL` indexing
    // (critical for skinned 3D meshes!) while keeping definitionTable literals local.
    std::vector<uint8_t> patched_buf;
    const uint8_t* recompile_ptr = shader_data;
    bool synthesized_g_c = false;
    uint32_t synth_max_regs = is_pixel ? 224u : 256u;
    if (size >= 36) {
      uint32_t w_flags = 0, w_ctab = 0, w_dt = 0;
      std::memcpy(&w_flags, shader_data + 0, 4);
      std::memcpy(&w_ctab, shader_data + 16, 4);
      std::memcpy(&w_dt, shader_data + 20, 4);
      const uint32_t flags = BSwap32Local(w_flags);
      const uint32_t ctab_off = BSwap32Local(w_ctab);
      const uint32_t dt_off = BSwap32Local(w_dt);
      const bool hdr_is_pixel = (flags & 0x1u) == 0;
      synth_max_regs = hdr_is_pixel ? 224u : 256u;
      if ((flags & 0xFFFF0000u) == 0x102A0000u && (ctab_off == 0 || ctab_off >= size)) {
        uint32_t min_def_reg = synth_max_regs;
        if (dt_off != 0 && dt_off + 24u <= size) {
          uint32_t cur = dt_off + 20u;  // DefinitionTable::definitions[]
          while (cur + 8u <= size) {
            uint32_t w0 = 0;
            std::memcpy(&w0, shader_data + cur, 4);
            if (w0 == 0) break;
            uint32_t reg_idx = (BSwap32Local(w0) >> 16) & 0xFFFFu;
            if (hdr_is_pixel && reg_idx >= 256u) reg_idx -= 256u;
            if (reg_idx < min_def_reg) min_def_reg = reg_idx;
            cur += 8u;
          }
        }
        if (min_def_reg < 2u) min_def_reg = 2u;

        patched_buf.resize(size + 64u, 0);
        std::memcpy(patched_buf.data(), shader_data, size);
        auto WriteBE32Buf = [&](uint32_t off, uint32_t val) {
          uint32_t be = BSwap32Local(val);
          std::memcpy(patched_buf.data() + off, &be, 4);
        };
        auto WriteBE16Buf = [&](uint32_t off, uint16_t val) {
          uint16_t be = static_cast<uint16_t>((val >> 8) | (val << 8));
          std::memcpy(patched_buf.data() + off, &be, 2);
        };
        WriteBE32Buf(16u, size);
        WriteBE32Buf(size + 0u, 60u);   // ConstantTableContainer::size
        WriteBE32Buf(size + 4u, 28u);   // ConstantTable::size
        WriteBE32Buf(size + 16u, 1u);   // ConstantTable::constants = 1
        WriteBE32Buf(size + 20u, 28u);  // ConstantTable::constantInfo offset
        // ConstantInfo at constantTableData + 28 == size + 32
        WriteBE32Buf(size + 32u, 48u);  // ConstantInfo::name offset ("g_C\0")
        WriteBE16Buf(size + 36u, 2u);   // RegisterSet::Float4
        WriteBE16Buf(size + 38u, 0u);   // registerIndex = 0
        WriteBE16Buf(size + 40u, static_cast<uint16_t>(min_def_reg));  // registerCount
        // Name string at constantTableData + 48 == size + 52
        std::memcpy(patched_buf.data() + size + 52u, "g_C", 4);
        recompile_ptr = patched_buf.data();
        synthesized_g_c = true;
      }

      // Guard XenosRecomp against DefinitionTables missing a second null terminator (or with
      // non-standard/out-of-bounds Int4 entries) that otherwise read past sh_off into the
      // Shader header and trigger bad_alloc or memcpy AVs (e.g. VS 2EA5E4B5F39785B9).
      if ((flags & 0xFFFF0000u) == 0x102A0000u && dt_off != 0 && dt_off + 24u <= size) {
        auto ReadBE32Src = [&](uint32_t off) -> uint32_t {
          uint32_t w = 0;
          std::memcpy(&w, shader_data + off, 4);
          return BSwap32Local(w);
        };
        const uint32_t virt_sz = ReadBE32Src(4u);
        const uint32_t phys_sz = ReadBE32Src(8u);
        const uint32_t sh_off = ReadBE32Src(24u);
        const uint32_t dt_end =
            (sh_off > dt_off && sh_off <= size) ? sh_off : std::min(virt_sz, size);

        bool dt_corrupt = false;
        uint32_t cur = dt_off + 20u;
        bool saw_f4_term = false;
        while (cur + 4u <= dt_end) {
          const uint32_t w0 = ReadBE32Src(cur);
          if (w0 == 0) {
            saw_f4_term = true;
            cur += 4u;
            break;
          }
          if (cur + 8u > dt_end) {
            dt_corrupt = true;
            break;
          }
          const uint32_t w1 = ReadBE32Src(cur + 4u);
          const uint32_t f4_cnt = w0 & 0xFFFFu;
          const uint32_t f4_regs = (f4_cnt + 3u) / 4u;
          if (f4_cnt == 0 || f4_regs > 256u || w1 > phys_sz || f4_regs * 16u > phys_sz - w1) {
            dt_corrupt = true;
            break;
          }
          cur += 8u;
        }
        if (!saw_f4_term) dt_corrupt = true;

        if (!dt_corrupt) {
          bool saw_i4_term = false;
          while (cur + 4u <= dt_end) {
            const uint32_t w0 = ReadBE32Src(cur);
            if (w0 == 0) {
              saw_i4_term = true;
              break;
            }
            const uint32_t i4_reg = (w0 >> 16) & 0xFFFFu;
            const uint32_t i4_cnt = w0 & 0xFFFFu;
            if (i4_reg < 8992u || i4_cnt == 0 || i4_cnt > 32u ||
                cur + 8u + i4_cnt * 4u > dt_end) {
              dt_corrupt = true;
              break;
            }
            cur += 8u + i4_cnt * 4u;
          }
          if (!saw_i4_term) dt_corrupt = true;
        }

        if (dt_corrupt) {
          std::vector<uint32_t> clean_f4_words;
          uint32_t rcur = dt_off + 20u;
          while (rcur + 8u <= dt_end) {
            const uint32_t w0 = ReadBE32Src(rcur);
            if (w0 == 0) break;
            const uint32_t w1 = ReadBE32Src(rcur + 4u);
            const uint32_t f4_cnt = w0 & 0xFFFFu;
            const uint32_t f4_regs = (f4_cnt + 3u) / 4u;
            if (f4_cnt == 0 || f4_regs > 256u || w1 > phys_sz || f4_regs * 16u > phys_sz - w1) {
              break;
            }
            clean_f4_words.push_back(w0);
            clean_f4_words.push_back(w1);
            rcur += 8u;
          }
          if (patched_buf.empty()) {
            patched_buf.assign(shader_data, shader_data + size);
          }
          const uint32_t new_dt_off = static_cast<uint32_t>(patched_buf.size());
          const uint32_t new_dt_bytes =
              20u + static_cast<uint32_t>(clean_f4_words.size()) * 4u + 16u;
          patched_buf.resize(new_dt_off + new_dt_bytes, 0);
          auto WriteBE32P = [&](uint32_t off, uint32_t val) {
            uint32_t be = BSwap32Local(val);
            std::memcpy(patched_buf.data() + off, &be, 4);
          };
          WriteBE32P(20u, new_dt_off);
          WriteBE32P(new_dt_off + 16u, new_dt_bytes - 20u);
          for (size_t wi = 0; wi < clean_f4_words.size(); ++wi) {
            WriteBE32P(new_dt_off + 20u + static_cast<uint32_t>(wi) * 4u, clean_f4_words[wi]);
          }
          // Remaining 16 bytes are zero -> clean null terminators for Float4, Int4, Bool.
          recompile_ptr = patched_buf.data();
          REXLOG_INFO("ShaderCache: repaired DefinitionTable on {} {:016X} (kept {} Float4 defs)",
                      hdr_is_pixel ? "PS" : "VS", hash, clean_f4_words.size() / 2);
        }
      }

      // Guard XenosRecomp against unsupported ALU export destinations (e.g. VSPointSize=63,
      // memexport 32..37, or undeclared interpolators >= interpolatorCount). In Release builds,
      // XenosRecomp's `interpolators.find(instr.vectorDest)` asserts and dereferences end(),
      // crashing with a NULL-source memcpy ACCESS_VIOLATION.
      if ((flags & 0xFFFF0000u) == 0x102A0000u) {
        auto ReadBE32Cur = [&](uint32_t off) -> uint32_t {
          uint32_t w = 0;
          std::memcpy(&w, recompile_ptr + off, 4);
          return BSwap32Local(w);
        };
        const uint32_t cur_size = patched_buf.empty() ? size : static_cast<uint32_t>(patched_buf.size());
        const uint32_t virt_sz = ReadBE32Cur(4u);
        const uint32_t sh_off = ReadBE32Cur(24u);
        if (sh_off != 0 && sh_off + 24u <= cur_size) {
          const uint32_t sh_phys_off = ReadBE32Cur(sh_off + 0u);
          const uint32_t sh_code_sz = ReadBE32Cur(sh_off + 4u);
          const uint32_t interp_info = ReadBE32Cur(sh_off + 20u);
          const uint32_t interp_count = (interp_info >> 5) & 0x1Fu;
          const uint32_t code_off = virt_sz + sh_phys_off;
          if (sh_code_sz >= 12u && code_off <= cur_size && sh_code_sz <= cur_size - code_off) {
            const uint32_t code_dwords = sh_code_sz / 4u;
            uint32_t cf_end_bytes = sh_code_sz;
            for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
              const uint32_t w0 = ReadBE32Cur(code_off + (off_dw + 0u) * 4u);
              const uint32_t w1 = ReadBE32Cur(code_off + (off_dw + 1u) * 4u);
              const uint32_t w2 = ReadBE32Cur(code_off + (off_dw + 2u) * 4u);
              union {
                ControlFlowInstruction cf[2];
                struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
              };
              c0 = w0;
              c1 = w1 & 0xFFFFu;
              c2 = (w1 >> 16) | (w2 << 16);
              c3 = w2 >> 16;
              for (int ci = 0; ci < 2; ++ci) {
                uint32_t addr = 0;
                switch (cf[ci].opcode) {
                  case ControlFlowOpcode::Exec:
                  case ControlFlowOpcode::ExecEnd:
                    addr = cf[ci].exec.address;
                    break;
                  case ControlFlowOpcode::CondExec:
                  case ControlFlowOpcode::CondExecEnd:
                  case ControlFlowOpcode::CondExecPredClean:
                  case ControlFlowOpcode::CondExecPredCleanEnd:
                    addr = cf[ci].condExec.address;
                    break;
                  case ControlFlowOpcode::CondExecPred:
                  case ControlFlowOpcode::CondExecPredEnd:
                    addr = cf[ci].condExecPred.address;
                    break;
                  default:
                    break;
                }
                if (addr != 0 && addr * 12u < cf_end_bytes) cf_end_bytes = addr * 12u;
              }
            }

            uint32_t stripped = 0;
            uint32_t last_dest = 0;
            for (uint32_t off_dw = 0; off_dw * 4u < cf_end_bytes && off_dw + 3u <= code_dwords; off_dw += 3u) {
              const uint32_t w0 = ReadBE32Cur(code_off + (off_dw + 0u) * 4u);
              const uint32_t w1 = ReadBE32Cur(code_off + (off_dw + 1u) * 4u);
              const uint32_t w2 = ReadBE32Cur(code_off + (off_dw + 2u) * 4u);
              union {
                ControlFlowInstruction cf[2];
                struct { uint32_t c0; uint32_t c1; uint32_t c2; uint32_t c3; };
              };
              c0 = w0;
              c1 = w1 & 0xFFFFu;
              c2 = (w1 >> 16) | (w2 << 16);
              c3 = w2 >> 16;
              for (int ci = 0; ci < 2; ++ci) {
                uint32_t address = 0, count = 0, sequence = 0;
                switch (cf[ci].opcode) {
                  case ControlFlowOpcode::Exec:
                  case ControlFlowOpcode::ExecEnd:
                    address = cf[ci].exec.address;
                    count = cf[ci].exec.count;
                    sequence = cf[ci].exec.sequence;
                    break;
                  case ControlFlowOpcode::CondExec:
                  case ControlFlowOpcode::CondExecEnd:
                  case ControlFlowOpcode::CondExecPredClean:
                  case ControlFlowOpcode::CondExecPredCleanEnd:
                    address = cf[ci].condExec.address;
                    count = cf[ci].condExec.count;
                    sequence = cf[ci].condExec.sequence;
                    break;
                  case ControlFlowOpcode::CondExecPred:
                  case ControlFlowOpcode::CondExecPredEnd:
                    address = cf[ci].condExecPred.address;
                    count = cf[ci].condExecPred.count;
                    sequence = cf[ci].condExecPred.sequence;
                    break;
                  default:
                    continue;
                }
                if (count > 0 && (address >= code_dwords / 3u || count > (code_dwords / 3u) - address)) {
                  REXLOG_WARN(
                      "ShaderCache: skipping {} {:016X} with out-of-bounds CF exec (addr={} count={} max_insts={})",
                      hdr_is_pixel ? "PS" : "VS", hash, address, count, code_dwords / 3u);
                  std::lock_guard<std::mutex> lock(cache_mutex_);
                  cache_[hash] = result;
                  return result;
                }
                for (uint32_t k = 0; k < count; ++k) {
                  const bool is_fetch = (sequence & 1u) != 0;
                  sequence >>= 2;
                  const uint32_t dw = (address + k) * 3u;
                  if (is_fetch || dw + 3u > code_dwords) continue;
                  union {
                    AluInstruction alu;
                    uint32_t raw[3];
                  };
                  raw[0] = ReadBE32Cur(code_off + (dw + 0u) * 4u);
                  raw[1] = ReadBE32Cur(code_off + (dw + 1u) * 4u);
                  raw[2] = ReadBE32Cur(code_off + (dw + 2u) * 4u);
                  if (!alu.exportData) continue;
                  const uint32_t dest = alu.vectorDest;
                  const bool valid = hdr_is_pixel
                      ? (dest <= 3u || dest == 61u)
                      : (dest == 62u || dest < interp_count);
                  if (!valid) {
                    if (patched_buf.empty()) {
                      patched_buf.assign(shader_data, shader_data + size);
                      recompile_ptr = patched_buf.data();
                    }
                    alu.exportData = 0;
                    alu.vectorWriteMask = 0;
                    alu.scalarWriteMask = 0;
                    const uint32_t be0 = BSwap32Local(raw[0]);
                    std::memcpy(patched_buf.data() + code_off + (dw + 0u) * 4u, &be0, 4);
                    ++stripped;
                    last_dest = dest;
                  }
                }
              }
            }
            if (stripped > 0) {
              REXLOG_INFO("ShaderCache: stripped {} unsupported export(s) (last dest={}, interp_count={}) in {} {:016X}",
                          stripped, last_dest, interp_count, hdr_is_pixel ? "PS" : "VS", hash);
            }
          }
        }
      }
    }

    ShaderRecompiler recompiler;
#if defined(_WIN32)
    unsigned long seh_code = 0;
    if (!SafeRecompileXenos(&recompiler, recompile_ptr,
                            shader_common_include_.data(), shader_common_include_.size(),
                            &seh_code)) {
      REXLOG_WARN("ShaderCache: XenosRecomp SEH fault 0x{:08X} on {} shader {:016X} (skipping)",
                  seh_code, is_pixel ? "PS" : "VS", hash);
      std::lock_guard<std::mutex> lock(cache_mutex_);
      cache_[hash] = result;
      return result;
    }
#else
    recompiler.recompile(recompile_ptr, shader_common_include_);
#endif
    if (!recompiler.out.empty()) {
      std::string hlsl = std::move(recompiler.out);
      const bool actual_is_pixel =
          hlsl.find("[shader(\"pixel\")]") != std::string::npos;
      result->is_pixel = actual_is_pixel;
      const uint32_t recompile_size =
          patched_buf.empty() ? size : static_cast<uint32_t>(patched_buf.size());
      const uint32_t rel_const_fixes =
          FixAluRelativeConstants(recompile_ptr, recompile_size, hlsl);
      if (rel_const_fixes > 0) {
        REXLOG_INFO("ShaderCache: fixed {} ALU relative-constant operand(s) in {} {:016X}",
                    rel_const_fixes, actual_is_pixel ? "PS" : "VS", hash);
      }
      const uint32_t alu_hazards = FixSamePacketAluHazards(shader_data, size, hlsl);
      if (alu_hazards > 0) {
        REXLOG_INFO("ShaderCache: fixed {} same-packet ALU hazard(s) in {} {:016X}",
                    alu_hazards, actual_is_pixel ? "PS" : "VS", hash);
      }
      const uint32_t denorm_fetches = FixDenormTexFetches(shader_data, size, hlsl);
      if (denorm_fetches > 0) {
        REXLOG_INFO("ShaderCache: fixed {} denorm texture fetch(es) in {} {:016X}",
                    denorm_fetches, actual_is_pixel ? "PS" : "VS", hash);
      }
      const uint32_t empty_swz = StripEmptySwizzleFetches(hlsl);
      if (empty_swz > 0) {
        REXLOG_INFO("ShaderCache: stripped {} empty-swizzle fetch(es) in {} {:016X}",
                    empty_swz, actual_is_pixel ? "PS" : "VS", hash);
      }

      // Programmable vertex fetch rewrite for instanced / ring-buffer vertex shaders
      // (where vfetch reads from an ALU-computed register like r2.x or r0.y instead of raw SV_VertexID).
      if (!actual_is_pixel && result->uses_programmable_vfetch && !result->vfetch_slots.empty()) {
        static constexpr char kSwz[4] = {'x', 'y', 'z', 'w'};
        const size_t mp = hlsl.find("void main(");
        if (mp != std::string::npos) {
          const size_t bp = hlsl.find('{', mp);
          const size_t rp = (bp != std::string::npos) ? hlsl.rfind(')', bp) : std::string::npos;
          if (bp != std::string::npos && rp != std::string::npos && rp > mp + 9) {
            std::string body = hlsl.substr(bp + 1);
            std::string params = hlsl.substr(mp + 10, rp - (mp + 10));
            for (size_t si = 0; si < result->vfetch_slots.size() && si < 16u; ++si) {
              const auto& slot = result->vfetch_slots[si];
              const std::string iname =
                  std::string("i") + UsageToXenosVarPrefix(slot.usage) +
                  std::to_string(slot.usage_index);
              // Remove parameter line containing `iname` from void main(...)
              size_t pp = params.find(iname);
              while (pp != std::string::npos) {
                const bool lok = (pp == 0 || (!std::isalnum(static_cast<unsigned char>(params[pp - 1])) &&
                                              params[pp - 1] != '_'));
                const size_t pe = pp + iname.size();
                const bool rok = (pe >= params.size() ||
                                  (!std::isalnum(static_cast<unsigned char>(params[pe])) &&
                                   params[pe] != '_'));
                if (lok && rok) {
                  size_t line_start = params.rfind('\n', pp);
                  line_start = (line_start == std::string::npos) ? 0 : line_start + 1;
                  size_t line_end = params.find('\n', pe);
                  line_end = (line_end == std::string::npos) ? params.size() : line_end + 1;
                  params.erase(line_start, line_end - line_start);
                  break;
                }
                pp = params.find(iname, pp + 1);
              }
              // Replace whole-word `iname` in shader body with VFetchAttr(slot, r<reg>.<swz>, isRounded)
              std::string call = "VFetchAttr(" + std::to_string(si) + "u, r" +
                                 std::to_string(slot.src_reg) + "." + kSwz[slot.src_swz & 3u] +
                                 (slot.is_rounded ? ", true)" : ", false)");
              if (slot.usage == 2) {
                call = "uint4(" + call + ")";
              }
              size_t bp_pos = body.find(iname);
              while (bp_pos != std::string::npos) {
                const bool lok = (bp_pos == 0 || (!std::isalnum(static_cast<unsigned char>(body[bp_pos - 1])) &&
                                                  body[bp_pos - 1] != '_'));
                const size_t be = bp_pos + iname.size();
                const bool rok = (be >= body.size() ||
                                  (!std::isalnum(static_cast<unsigned char>(body[be])) &&
                                   body[be] != '_'));
                if (lok && rok) {
                  body.replace(bp_pos, iname.size(), call);
                  bp_pos += call.size();
                } else {
                  bp_pos += 1;
                }
                bp_pos = body.find(iname, bp_pos);
              }
            }
            hlsl = hlsl.substr(0, mp + 10) + params + hlsl.substr(rp, bp + 1 - rp) + body;
            // Inject VFetchConstants + g_VbStream0..3 + VFetchAttr before [shader("vertex")] / void main
            size_t ins = hlsl.find("#ifndef __spirv__\n[shader(\"vertex\")]");
            if (ins == std::string::npos) ins = hlsl.find("void main(");
            if (ins != std::string::npos) {
              hlsl.insert(ins, std::string(kProgrammableVFetchHlsl) + "\n");
            }
            REXLOG_INFO("ShaderCache: programmable vfetch VS {:016X} ({} slots)", hash,
                        result->vfetch_slots.size());
          }
        }
      }

      // Vertex shaders (vs_6_0) have no screen-space derivatives, so DXIL rejects Texture.Sample().
      // Rewrite tfetch2D / tfetch3D / tfetchCube to SampleLevel(..., 0.0) in vertex shaders.
      if (!actual_is_pixel) {
        auto ReplaceFirst = [&](std::string_view from, std::string_view to) {
          const size_t pos = hlsl.find(from);
          if (pos != std::string::npos) {
            hlsl.replace(pos, from.size(), to);
          }
        };
        ReplaceFirst(
            "texture.Sample(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], texCoord + offset / dims)",
            "texture.SampleLevel(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], texCoord + offset / dims, 0.0)");
        ReplaceFirst(
            "g_Texture3DDescriptorHeap[resourceDescriptorIndex].Sample(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], texCoord)",
            "g_Texture3DDescriptorHeap[resourceDescriptorIndex].SampleLevel(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], texCoord, 0.0)");
        ReplaceFirst(
            "g_TextureCubeDescriptorHeap[resourceDescriptorIndex].Sample(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], cubeMapData.cubeMapDirections[texCoord.z])",
            "g_TextureCubeDescriptorHeap[resourceDescriptorIndex].SampleLevel(g_SamplerDescriptorHeap[samplerDescriptorIndex & 0x1FFFFFFFu], cubeMapData.cubeMapDirections[texCoord.z], 0.0)");
      }

      // Expand synthesized `float4 g_C[N] : packoffset(c0);` to full cbuffer capacity so
      // XenosRecomp's `#define g_C(INDEX) select((INDEX) < 256, g_C[min(INDEX, 255)], 0.0)`
      // is always in-bounds for DXC.
      if (synthesized_g_c) {
        const size_t gc_pos = hlsl.find("float4 g_C[");
        if (gc_pos != std::string::npos) {
          const size_t rb = hlsl.find(']', gc_pos);
          if (rb != std::string::npos) {
            hlsl.replace(gc_pos, rb - gc_pos + 1,
                         "float4 g_C[" + std::to_string(synth_max_regs) + "]");
          }
        }
      }

      // Inject vertex texture fetch samplers s16..s19 (D3DVERTEXTEXTURESAMPLER0..3) into
      // SharedConstants at c23..c26 so VTF vertex shaders compile cleanly.
      {
        const size_t dsc_pos = hlsl.find("DEFINE_SHARED_CONSTANTS();");
        if (dsc_pos != std::string::npos) {
          static constexpr char kSwz[4] = {'x', 'y', 'z', 'w'};
          std::string vtf_inject;
          for (uint32_t vi = 0; vi < 4; ++vi) {
            const uint32_t s = 16u + vi;
            const char sw = kSwz[vi];
            vtf_inject += "\tuint s" + std::to_string(s) +
                          "_Texture2DDescriptorIndex : packoffset(c23." + sw + ");\n";
            vtf_inject += "\tuint s" + std::to_string(s) +
                          "_Texture3DDescriptorIndex : packoffset(c24." + sw + ");\n";
            vtf_inject += "\tuint s" + std::to_string(s) +
                          "_TextureCubeDescriptorIndex : packoffset(c25." + sw + ");\n";
            vtf_inject += "\tuint s" + std::to_string(s) +
                          "_SamplerDescriptorIndex : packoffset(c26." + sw + ");\n";
          }
          hlsl.insert(dsc_pos, vtf_inject);
        }
      }

      // Post-process minor DXIL strictness quirks without modifying XenosRecomp:
      // 1) Inject any c0..c255 referenced in shader body but missing from cbuffer.
      const size_t cb_pos = hlsl.find(actual_is_pixel ? "cbuffer PixelShaderConstants"
                                                      : "cbuffer VertexShaderConstants");
      if (cb_pos != std::string::npos) {
        const size_t cb_brace = hlsl.find('{', cb_pos);
        const size_t main_start = hlsl.find("void main(");
        if (cb_brace != std::string::npos && main_start != std::string::npos) {
          std::string cb_inject;
          std::string define_inject;
          const std::string_view header(hlsl.data(), main_start);
          const std::string_view body(hlsl.data() + main_start, hlsl.size() - main_start);
          const int max_c = actual_is_pixel ? 224 : 256;
          bool used_c[256]{};
          for (size_t i = 0; i < body.size(); ++i) {
            if (body[i] != 'c') continue;
            if (i > 0 && (std::isalnum(static_cast<unsigned char>(body[i - 1])) ||
                          body[i - 1] == '_')) {
              continue;
            }
            size_t j = i + 1;
            if (j >= body.size() || !std::isdigit(static_cast<unsigned char>(body[j]))) continue;
            int val = 0;
            while (j < body.size() && std::isdigit(static_cast<unsigned char>(body[j]))) {
              val = val * 10 + (body[j] - '0');
              if (val >= max_c) break;
              ++j;
            }
            if (val < max_c && j < body.size() && body[j] == '.') used_c[val] = true;
          }
          for (int c = 0; c < max_c; ++c) {
            if (!used_c[c]) continue;
            std::string name = "c" + std::to_string(c);
            std::string decl_tok = "float4 " + name + " ";
            std::string decl_tok2 = "float4 " + name + ";";
            if (header.find(decl_tok) == std::string_view::npos &&
                header.find(decl_tok2) == std::string_view::npos &&
                body.find(decl_tok) == std::string_view::npos) {
              if (synthesized_g_c) {
                define_inject += "#define " + name + " g_C[" + std::to_string(c) + "]\n";
              } else {
                cb_inject += "\n\tfloat4 " + name + " : packoffset(" + name + ");\n";
              }
            }
          }
          if (!define_inject.empty()) {
            hlsl.insert(main_start, define_inject + "\n");
          }
          if (!cb_inject.empty()) {
            hlsl.insert(cb_brace + 1, cb_inject);
          }
        }
      }

      // 2) Inject missing VS outputs / PS inputs (e.g., oNormal0/oTangent0/oBinormal0 & matching
      //    iNormal0/iTangent0/iBinormal0 interpolators omitted by XenosRecomp's fixed table),
      //    initialize oDepth = 0.0 and injected VS outputs, and declare any missing i0..i31 / r0..r63.
      const size_t main_pos = hlsl.find("void main(");
      if (main_pos != std::string::npos) {
        size_t brace_pos = hlsl.find('{', main_pos);
        size_t rparen_pos = (brace_pos != std::string::npos) ? hlsl.rfind(')', brace_pos) : std::string::npos;
        if (rparen_pos != std::string::npos && rparen_pos > main_pos + 9 && brace_pos != std::string::npos) {
          auto HasToken = [](std::string_view haystack, std::string_view tok) {
            size_t p = haystack.find(tok);
            while (p != std::string_view::npos) {
              const bool left_ok = (p == 0 || (!std::isalnum(static_cast<unsigned char>(haystack[p - 1])) &&
                                               haystack[p - 1] != '_'));
              const size_t end = p + tok.size();
              const bool right_ok = (end >= haystack.size() ||
                                     (!std::isalnum(static_cast<unsigned char>(haystack[end])) &&
                                      haystack[end] != '_'));
              if (left_ok && right_ok) return true;
              p = haystack.find(tok, p + 1);
            }
            return false;
          };

          const std::string_view orig_params(hlsl.data() + main_pos + 10,
                                             rparen_pos - (main_pos + 10));
          const std::string_view orig_body(hlsl.data() + brace_pos + 1,
                                           hlsl.size() - (brace_pos + 1));
          std::string param_inject;
          std::string inject;
          bool params_nonempty = orig_params.find_first_not_of(" \t\r\n") != std::string_view::npos;

          struct SemanticSpec {
            const char* var_prefix;
            const char* semantic;
            int max_idx;
          };
          const SemanticSpec specs[] = {
              {"Normal", "NORMAL", 4},     {"Tangent", "TANGENT", 4},
              {"Binormal", "BINORMAL", 4}, {"TexCoord", "TEXCOORD", 16},
              {"Color", "COLOR", 4},       {"Fog", "FOG", 2},
              {"PointSize", "PSIZE", 2},   {"Position", "POSITION", 4},
          };

          if (!actual_is_pixel) {
            // On Xbox 360 Xenos, r0.x is initialized by hardware to float(SV_VertexID)
            // (used by particle/ribbon shaders to expand quads via vertex_id % 4).
            if (orig_params.find("SV_VertexID") == std::string_view::npos) {
              param_inject += (params_nonempty ? ",\n\t" : "\n\t");
              param_inject += "in uint iVertexID : SV_VertexID";
              params_nonempty = true;
            }
            // Vertex shader: declare any referenced o<Usage><Idx> as an out parameter + zero-init
            for (const auto& sp : specs) {
              for (int idx = 0; idx < sp.max_idx; ++idx) {
                std::string oname = std::string("o") + sp.var_prefix + std::to_string(idx);
                if (HasToken(orig_body, oname) && !HasToken(orig_params, oname)) {
                  param_inject += (params_nonempty ? ",\n\t" : "\n\t");
                  param_inject += "out float4 " + oname + " : " + sp.semantic + std::to_string(idx);
                  params_nonempty = true;
                  inject += "\n\t" + oname + " = 0.0;\n";
                }
                std::string iname = std::string("i") + sp.var_prefix + std::to_string(idx);
                if (HasToken(orig_body, iname) && !HasToken(orig_params, iname)) {
                  inject += "\n\tfloat4 " + iname + " = float4(0.0, 0.0, 0.0, 1.0);\n";
                }
              }
            }
          } else {
            // Pixel shader: declare any referenced i<Usage><Idx> as an in parameter so it links
            // directly with the VS output semantic!
            for (const auto& sp : specs) {
              for (int idx = 0; idx < sp.max_idx; ++idx) {
                std::string iname = std::string("i") + sp.var_prefix + std::to_string(idx);
                if (HasToken(orig_body, iname) && !HasToken(orig_params, iname)) {
                  param_inject += (params_nonempty ? ",\n\t" : "\n\t");
                  param_inject += "in float4 " + iname + " : " + sp.semantic + std::to_string(idx);
                  params_nonempty = true;
                }
              }
            }
          }

          if (hlsl.find("out float oDepth : SV_Depth") != std::string::npos) {
            inject += "\n\toDepth = 0.0;\n";
          }
          bool used_i[32]{};
          bool used_r[64]{};
          for (size_t i = 0; i < orig_body.size(); ++i) {
            const char ch = orig_body[i];
            if (ch != 'i' && ch != 'r') continue;
            if (i > 0 && (std::isalnum(static_cast<unsigned char>(orig_body[i - 1])) ||
                          orig_body[i - 1] == '_')) {
              continue;
            }
            size_t j = i + 1;
            if (j >= orig_body.size() || !std::isdigit(static_cast<unsigned char>(orig_body[j]))) {
              continue;
            }
            const int limit = (ch == 'i') ? 32 : 64;
            int val = 0;
            while (j < orig_body.size() && std::isdigit(static_cast<unsigned char>(orig_body[j]))) {
              val = val * 10 + (orig_body[j] - '0');
              if (val >= limit) break;
              ++j;
            }
            if (val < limit && j < orig_body.size() && orig_body[j] == '.') {
              if (ch == 'i') used_i[val] = true;
              else used_r[val] = true;
            }
          }
          for (int idx = 0; idx < 32; ++idx) {
            if (!used_i[idx]) continue;
            std::string decl = "int4 i" + std::to_string(idx);
            if (orig_body.find(decl) == std::string_view::npos) {
              inject += "\n\tint4 i" + std::to_string(idx) + " = int4(1, 0, 1, 0);\n";
            }
          }
          for (int r = 0; r < 64; ++r) {
            if (!used_r[r]) continue;
            std::string name = "r" + std::to_string(r);
            std::string decl_tok = "float4 " + name + " ";
            std::string decl_tok2 = "float4 " + name + "=";
            if (orig_body.find(decl_tok) == std::string_view::npos &&
                orig_body.find(decl_tok2) == std::string_view::npos) {
              inject += "\n\tfloat4 " + name + " = 0.0;\n";
            }
          }
          // Insert body first (higher offset) so param insertion offset remains valid!
          if (!inject.empty()) {
            hlsl.insert(brace_pos + 1, inject);
          }
          if (!param_inject.empty()) {
            size_t insert_pos = rparen_pos;
            // In D3D12, VS output register # must match PS input register #.
            // XenosRecomp declares SV_IsFrontFace at the end of PS main(...); inserting new
            // PS interpolators AFTER SV_IsFrontFace shifts their register # by +1 vs VS!
            // Insert BEFORE SV_IsFrontFace (right before its preceding comma) so registers align.
            if (actual_is_pixel) {
              const size_t ff_pos = hlsl.find("SV_IsFrontFace", main_pos);
              if (ff_pos != std::string::npos && ff_pos < rparen_pos) {
                const size_t comma_pos = hlsl.rfind(',', ff_pos);
                if (comma_pos != std::string::npos && comma_pos > main_pos + 9) {
                  insert_pos = comma_pos;
                }
              }
            }
            hlsl.insert(insert_pos, param_inject);
          }
        }
      }

      // 3) Vertex shader: initialize r0.x = float(iVertexID) (Xenos hardware vertex index)
      //    and epilogue for D3DRS_VIEWPORTENABLE == FALSE (PA_CL_VTE_CNTL bit 0 == 0)
      //    converting screen-space pixel coords -> D3D12 clip-space NDC [-1..1].
      if (!actual_is_pixel) {
        const size_t mp_r0 = hlsl.find("void main(");
        const size_t r0_pos = (mp_r0 != std::string::npos) ? hlsl.find("float4 r0 = 0.0;", mp_r0) : std::string::npos;
        if (r0_pos != std::string::npos) {
          hlsl.replace(r0_pos, 16, "float4 r0 = float4(float(iVertexID), 0.0, 0.0, 0.0);");
        }
        const std::string vp_fix =
            "\n\tif (g_ViewportDisable != 0u) {\n"
            "\t\toPos.x = ((oPos.x + 0.5) * g_InvRtSize.x) * 2.0 - 1.0;\n"
            "\t\toPos.y = 1.0 - ((oPos.y + 0.5) * g_InvRtSize.y) * 2.0;\n"
            "\t\toPos.w = 1.0;\n"
            "\t}\n";
        const std::string hpo = "oPos.xy += g_HalfPixelOffset * oPos.w;";
        const size_t hpo_pos = hlsl.find(hpo);
        if (hpo_pos != std::string::npos) {
          hlsl.insert(hpo_pos + hpo.size(), vp_fix);
        } else {
          const size_t ret_pos = hlsl.rfind("return;");
          if (ret_pos != std::string::npos) {
            hlsl.insert(ret_pos, vp_fix);
          }
        }
      }

      // Support all 8 Xenos/D3D9 alpha-test comparison functions (encoded in g_SpecFlags bits 3..5)
      // because inverted-alpha VFX shaders (oC0.w = 1 - alpha) use D3DCMP_LESS / D3DCMP_LESSEQUAL.
      if (actual_is_pixel) {
        const std::string old_clip = "clip(oC0.w - g_AlphaThreshold);";
        const size_t cpos = hlsl.find(old_clip);
        if (cpos != std::string::npos) {
          hlsl.replace(
              cpos, old_clip.size(),
              "{ uint af = (g_SpecConstants() >> 3u) & 7u; float a = oC0.w, t = g_AlphaThreshold; "
              "bool ap = (af == 1u) ? (a < t) : (af == 2u) ? (abs(a - t) < (0.5 / 255.0)) : "
              "(af == 3u) ? (a <= t) : (af == 4u) ? (a > t) : "
              "(af == 5u) ? (abs(a - t) >= (0.5 / 255.0)) : (af == 6u) ? (a >= t) : (af == 7u); "
              "if (!ap) discard; }");
        }
      }

      // Crackdown 2's deferred point-light VS/PS pair packs 24-bit RGB into oTexCoord0.w via
      // (R*65536 + G*256 + B) * 2^-24 and unpacks via frac(iTexCoord0.w * float3(1, 65536, 256)).
      // On D3D12, a -1 ULP perspective-interpolation rounding error on a pure red light (G=0, B=0)
      // borrows across all 16 lower bits and wraps frac() to G=1, B=1 (turning red into cyan
      // depending on camera angle/aiming). Pass the unpacked float3 RGB in unused oTexCoord15.xyz.
      if (!actual_is_pixel && hlsl.find("asfloat(0x33800000u)") != std::string::npos) {
        const std::string vs_pat = "r4.yzw = floor(r1.ywz);";
        const size_t vp = hlsl.find(vs_pat);
        if (vp != std::string::npos && hlsl.find("oTexCoord0.w = ps;") != std::string::npos) {
          hlsl.insert(vp + vs_pat.size(),
                      "\n\toTexCoord15 = float4(r4.z, r4.y, r4.w, 255.0) * (1.0 / 255.0);");
        }
      }
      if (actual_is_pixel && hlsl.find("r0.yzw = r0.www * c254.xyz;") != std::string::npos) {
        const std::string ps_pat = "r1.xyz = frac(r0.wyz);";
        const size_t pp = hlsl.find(ps_pat);
        if (pp != std::string::npos) {
          hlsl.replace(pp, ps_pat.size(), "r1.xyz = iTexCoord15.xzy;");
        }
      }

      // Crackdown 2's interior-mapped building window PS (371ca489f6b3bcaf_ps, 89131862c313f586_ps)
      // passes flat per-window UNORM8 vertex color (iColor0) in iTexCoord6 (r6) and integer
      // room-palette index in iTexCoord0.z (r0.z). On D3D12 GPUs, -1 ULP perspective-interpolation
      // rounding turns exact multiples like r6.x = 51/255 (100 * r6.x = 20.0) into 19.999999 so
      // frac(100 * r6.x) wraps from 0.0 to 0.999999 and trunc(frac * 10 + 1e-3) indexes g_C(74)
      // instead of g_C(64) (causing salt-and-pepper speckles and diagonal-triangle blind/shutter
      // corruption), and similarly turns r0.z = 16.0 into 15.999999. Snap r6 back to exact UNORM8
      // and bias trunc() inputs by +1e-3 before a0 indexing.
      if (actual_is_pixel && hlsl.find("g_C(64 + a0)") != std::string::npos) {
        const std::string r6_pat = "float4 r6 = iTexCoord6;";
        const size_t r6_pos = hlsl.find(r6_pat);
        if (r6_pos != std::string::npos) {
          hlsl.replace(r6_pos, r6_pat.size(),
                       "float4 r6 = round(iTexCoord6 * 255.0) * (1.0 / 255.0);");
        }
      }
      if (actual_is_pixel && hlsl.find("a0 = (int)clamp(floor(") != std::string::npos) {
        size_t tp = hlsl.find("trunc(");
        while (tp != std::string::npos) {
          const size_t cp = hlsl.find(')', tp + 6);
          if (cp == std::string::npos) break;
          const std::string inner = hlsl.substr(tp + 6, cp - (tp + 6));
          const std::string rep = "trunc((" + inner + ") + 1e-3)";
          hlsl.replace(tp, (cp + 1) - tp, rep);
          tp = hlsl.find("trunc(", tp + rep.size());
        }
      }

      // Crackdown 2's cascaded sun-shadow projection PS (bb174878770ad9fa_ps) uses fixed Xbox
      // 1024x1024 Poisson PCF radii (g_C(9).xy = 3.0/1024, 1.5/1024) with 8 point-sampled shadow
      // atlas fetches. At 2x/3x/4x shadow resolution, unscaled g_C(9).xy spreads 8 point taps
      // across 12-24 texels causing blurry, banded/streaked shadows. Scale the PCF radius by
      // g_ShadowPcfScale (1 / shadow_scale) and upgrade the 8 point fetches to 2x2 bilinear PCF.
      if (actual_is_pixel && hlsl.find("g_C(32 + a0)") != std::string::npos) {
        const std::string pcf_pat = "r0.z = select(r0.x > 0.0, g_C(9).y, g_C(9).x);";
        const size_t pcf_pos = hlsl.find(pcf_pat);
        if (pcf_pos != std::string::npos) {
          hlsl.replace(pcf_pos, pcf_pat.size(),
                       "r0.z = select(r0.x > 0.0, g_C(9).y, g_C(9).x) * g_ShadowPcfScale;");
        }
        const std::string fetch_start =
            "r3.x = tfetch2D(s1_Texture2DDescriptorIndex, s1_SamplerDescriptorIndex, r3.xy, float2(0, 0)).x;";
        const std::string cmp_end = "r3.xyzw = r4.zzzz > r3.xyzw;";
        const size_t fs_pos = hlsl.find(fetch_start);
        const size_t ce_pos = (fs_pos != std::string::npos) ? hlsl.find(cmp_end, fs_pos) : std::string::npos;
        if (fs_pos != std::string::npos && ce_pos != std::string::npos) {
          const std::string pcf_block =
              "float4 _s3 = float4(\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r3.xy, r4.z),\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r6.yw, r4.z),\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r3.zw, r4.z),\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r6.xz, r4.z));\n"
              "\t\tfloat4 _s1 = float4(\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r1.xw, r4.z),\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r1.zy, r4.z),\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r5.xy, r4.z),\n"
              "\t\t\tshadowCmp2DRevZ(s1_Texture2DDescriptorIndex, r5.zw, r4.z));\n"
              "\t\tr3 = _s3;\n"
              "\t\tr1 = _s1;";
          hlsl.replace(fs_pos, (ce_pos + cmp_end.size()) - fs_pos, pcf_block);
        }
      }

      // Crackdown 2 Agent armor PS (49c0b2919c24389f / af7341880fcbc50e) adds the tiled s10
      // "sparkle" detail normal map (BC1 UNORM, avg (0.5, 0.5, 1.0)) to the tangent-space normal
      // for its iridescent sheen term. Without a [0,1] -> [-1,1] expansion the +0.5 tangent tilt
      // flips direction across the mirrored-UV centerline (T.w = +-1), producing a hard bright /
      // dark seam down the chest/back. Expand s10 to signed when the fetch isn't already biased.
      if (actual_is_pixel && hlsl.find("s13_TextureCubeDescriptorIndex") != std::string::npos) {
        const std::string s10_pat =
            " = tfetch2D(s10_Texture2DDescriptorIndex, s10_SamplerDescriptorIndex, r1.zw, float2(0, 0)).";
        const size_t sp = hlsl.find(s10_pat);
        if (sp != std::string::npos) {
          const size_t ls = hlsl.rfind('\n', sp);
          const size_t le = hlsl.find('\n', sp);
          if (ls != std::string::npos && le != std::string::npos) {
            std::string dst = hlsl.substr(ls + 1, sp - (ls + 1));
            const size_t ds = dst.find_first_not_of(" \t");
            if (ds != std::string::npos) dst = dst.substr(ds);
            if (!dst.empty() && dst.find(' ') == std::string::npos) {
              hlsl.insert(le + 1, "\tif ((s10_SamplerDescriptorIndex & 0x80000000u) == 0u) " + dst +
                                      " = " + dst + " * 2.0 - 1.0;\n");
            }
          }
        }
      }

      // Crackdown 2's half-res normal/depth restore PS (c8311aa01a80bbbb_ps) samples the tiled
      // full-res normal G-buffer (s0) with iTexCoord0.xy and the full-screen depth buffer (s1)
      // with iTexCoord0.zw. When the engine restores Tile 1 in a single full-tile draw,
      // iTexCoord0.y is tile-local [0..240/484], whereas sub-rect 64x64 restores pass global
      // screen_y/484.0. In both paths iTexCoord0.w is exact global screen_y/720.0 (matching s1).
      // When bit 29 is set (sampling the stitched full-screen base resource), use r0.xw directly
      // without the 484/720 rescale so Tile 1 never copies Tile 0's sky/building normals.
      if (actual_is_pixel && hlsl.find("out float oDepth : SV_Depth") != std::string::npos) {
        const std::string s0_pat =
            "r1.xyzw = tfetch2D(s0_Texture2DDescriptorIndex, s0_SamplerDescriptorIndex, r0.xy, float2(0, 0)).xyzw;";
        const std::string s1_pat =
            "r0.x = tfetch2D(s1_Texture2DDescriptorIndex, s1_SamplerDescriptorIndex, r0.zw, float2(0, 0)).x;";
        const size_t s0_pos = hlsl.find(s0_pat);
        if (s0_pos != std::string::npos && hlsl.find(s1_pat, s0_pos) != std::string::npos) {
          hlsl.replace(
              s0_pos, s0_pat.size(),
              "r1.xyzw = tfetch2D(s0_Texture2DDescriptorIndex, "
              "(s0_SamplerDescriptorIndex & 0xDFFFFFFFu), "
              "((s0_SamplerDescriptorIndex & 0x20000000u) != 0u) ? r0.xw : r0.xy, "
              "float2(0, 0)).xyzw;");
          REXLOG_INFO("ShaderCache: patched stitched Tile 1 normal UV in restore PS {:016X}", hash);
        }
      }

      // On Xbox 360 2_10_10_10_FLOAT_EDRAM (7e3 unsigned HDR + 2-bit UNORM alpha), RGB is
      // non-negative and alpha is clamped to [0, 1] before blending. On D3D12 R16G16B16A16_FLOAT,
      // unclamped oC0.w > 1.0 makes INV_SRC_ALPHA (1 - src.a) negative and turns bright cores
      // (like bullet tracers) pitch black. Clamp oC0 when SPEC_CONSTANT_CLAMP_7E3 is active.
      if (actual_is_pixel && hlsl.find("out float4 oC0 : SV_Target0") != std::string::npos) {
        const size_t ret_pos = hlsl.rfind("return;");
        if (ret_pos != std::string::npos) {
          hlsl.insert(ret_pos,
                      "\n\t[branch] if (g_SpecConstants() & SPEC_CONSTANT_CLAMP_7E3) "
                      "{ oC0.xyz = select(isnan(oC0.xyz), 0.0, clamp(oC0.xyz, 0.0, 31.875)); "
                      "oC0.w = select(isnan(oC0.w), 0.0, saturate(oC0.w)); }\n\t");
        }
      }

      // Capture final void main(...) parameter signature for PSO diagnostics
      {
        const size_t mp = hlsl.find("void main(");
        const size_t bp = (mp != std::string::npos) ? hlsl.find('{', mp) : std::string::npos;
        if (mp != std::string::npos && bp != std::string::npos && bp > mp) {
          std::string sig = hlsl.substr(mp, bp - mp);
          for (char& ch : sig) {
            if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
          }
          result->main_sig = std::move(sig);
        }
      }

      result->max_const_bytes = ComputeMaxConstBytesFromHlsl(hlsl, actual_is_pixel);
      if (uses_prog_vfetch) {
        const uint32_t vf_slot_count =
            static_cast<uint32_t>(std::min<size_t>(result->vfetch_slots.size(), 16u));
        AnalyzeVFetchIndexBoundsFromHlsl(hlsl, vf_slot_count, result->vfetch_bounds);
      }

      IDxcBlob* blob = nullptr;
      const auto diag_dxc_t0 =
          external_dxc ? std::chrono::steady_clock::time_point{} : std::chrono::steady_clock::now();
      if (external_dxc) {
        blob = static_cast<DxcCompiler*>(external_dxc)->compile(hlsl, actual_is_pixel, false, false);
      } else {
        std::lock_guard<std::mutex> lock(dxc_mutex_);
        EnsureDxcInitialized();
        blob = dxc_->compiler.compile(hlsl, actual_is_pixel, false, false);
        diag_dxc_ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - diag_dxc_t0)
                          .count();
      }
      if (blob) {
        const auto* ptr = static_cast<const uint8_t*>(blob->GetBufferPointer());
        result->dxil.assign(ptr, ptr + blob->GetBufferSize());
        blob->Release();
        if (!actual_is_pixel && !result->uses_programmable_vfetch) {
          ParseDxilIsg1Inputs(result->dxil, result->isg1_inputs);
        }

        if (!disk_path.empty()) {
          const auto diag_disk_t0 = external_dxc ? std::chrono::steady_clock::time_point{}
                                                 : std::chrono::steady_clock::now();
          std::ofstream ofs(disk_path, std::ios::binary | std::ios::trunc);
          if (ofs.is_open()) {
            ofs.write(reinterpret_cast<const char*>(result->dxil.data()),
                      static_cast<std::streamsize>(result->dxil.size()));
          }
          WriteShaderMeta(disk_path, result->max_const_bytes, result->vfetch_bounds);
          auto hlsl_path = disk_path;
          hlsl_path.replace_extension(".hlsl");
          std::ofstream hofs(hlsl_path, std::ios::binary | std::ios::trunc);
          if (hofs.is_open()) {
            hofs.write(hlsl.data(), static_cast<std::streamsize>(hlsl.size()));
          }
          if (!external_dxc) {
            diag_disk_ms = std::chrono::duration<double, std::milli>(
                               std::chrono::steady_clock::now() - diag_disk_t0)
                               .count();
          }
        }
        if (!external_dxc && ShaderPerfLogEnabled()) {
          const double total_ms = std::chrono::duration<double, std::milli>(
                                      std::chrono::steady_clock::now() - diag_sh_t0)
                                      .count();
          REXLOG_INFO(
              "STUTTER shader_compile: {} {:016X} total={:.1f}ms (dxc={:.1f}ms disk={:.1f}ms vfetch={})",
              actual_is_pixel ? "PS" : "VS", hash, total_ms, diag_dxc_ms, diag_disk_ms,
              uses_prog_vfetch ? 1 : 0);
        }
      } else {
        std::lock_guard<std::mutex> lock(dxc_mutex_);
        EnsureDxcInitialized();
        static std::atomic<int> s_err_logged{0};
        const int err_idx = s_err_logged.fetch_add(1, std::memory_order_relaxed);
        if (err_idx < 8) {
          uint32_t hdr[7]{};
          if (max_bytes >= 28) {
            for (int i = 0; i < 7; ++i) {
              uint32_t w = 0;
              std::memcpy(&w, shader_data + i * 4, 4);
              hdr[i] = BSwap32Local(w);
            }
          }
          // Re-run via IDxcCompiler3 to capture the exact DXC error message into the log
          DxcBuffer src{hlsl.c_str(), hlsl.size(), 0};
          const wchar_t* args[] = {actual_is_pixel ? L"-T ps_6_0" : L"-T vs_6_0", L"-HV 2021",
                                   L"-all-resources-bound", L"-Wno-ignored-attributes"};
          IDxcResult* res = nullptr;
          if (SUCCEEDED(dxc_->compiler.dxcCompiler->Compile(&src, args, 4, nullptr, IID_PPV_ARGS(&res))) && res) {
            if (res->HasOutput(DXC_OUT_ERRORS)) {
              IDxcBlobUtf8* errs = nullptr;
              if (SUCCEEDED(res->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errs), nullptr)) && errs) {
                REXLOG_WARN(
                    "ShaderCache: DXC error ({}) for {} {:016X} (size={} flags=0x{:08X} virt={} phys={} ctab=0x{:X} sh=0x{:X}):\n{}",
                    external_dxc ? "precompile" : "runtime", actual_is_pixel ? "PS" : "VS", hash,
                    size, hdr[0], hdr[1], hdr[2], hdr[4], hdr[6], errs->GetStringPointer());
                errs->Release();
              }
            }
            res->Release();
          }
        } else if (!external_dxc) {
          REXLOG_WARN("ShaderCache: DXC compile failed for {} shader {:016X}",
                      actual_is_pixel ? "PS" : "VS", hash);
        }
      }
    }
  } catch (const std::exception& e) {
    uint32_t hdr[7]{};
    if (max_bytes >= 28) {
      for (int i = 0; i < 7; ++i) {
        uint32_t w = 0;
        std::memcpy(&w, shader_data + i * 4, 4);
        hdr[i] = BSwap32Local(w);
      }
    }
    uint32_t dtw[10]{};
    const uint32_t dt_o = hdr[5];
    if (dt_o + 40u <= max_bytes) {
      for (int i = 0; i < 10; ++i) {
        uint32_t w = 0;
        std::memcpy(&w, shader_data + dt_o + i * 4, 4);
        dtw[i] = BSwap32Local(w);
      }
    }
    REXLOG_WARN(
        "ShaderCache: XenosRecomp exception on {} shader {:016X}: {} "
        "(flags=0x{:08X} virt={} phys={} ctab=0x{:X} def=0x{:X} sh=0x{:X} "
        "dtw=[{:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X}])",
        is_pixel ? "PS" : "VS", hash, e.what(), hdr[0], hdr[1], hdr[2], hdr[4], hdr[5], hdr[6],
        dtw[0], dtw[1], dtw[2], dtw[3], dtw[4], dtw[5], dtw[6], dtw[7], dtw[8], dtw[9]);
  } catch (...) {
    REXLOG_WARN("ShaderCache: XenosRecomp exception on {} shader {:016X}",
                is_pixel ? "PS" : "VS", hash);
  }

  std::lock_guard<std::mutex> lock(cache_mutex_);
  cache_[hash] = result;
  return result;
}

namespace {

struct PrecompileJob {
  std::vector<uint8_t> data;
  bool is_pixel = false;
  uint64_t hash = 0;
};

struct PrecompileUiState {
  std::atomic<bool> cancelled{false};
  HWND label = nullptr;
  HWND bar = nullptr;
  HWND cancel_btn = nullptr;
};

constexpr int kCancelBtnId = 1001;

LRESULT CALLBACK PrecompileWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  auto* st = reinterpret_cast<PrecompileUiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  switch (msg) {
    case WM_COMMAND:
      if (LOWORD(wp) == kCancelBtnId && st) {
        st->cancelled.store(true, std::memory_order_release);
        if (st->cancel_btn) EnableWindow(st->cancel_btn, FALSE);
        return 0;
      }
      break;
    case WM_CLOSE:
      if (st) {
        st->cancelled.store(true, std::memory_order_release);
        if (st->cancel_btn) EnableWindow(st->cancel_btn, FALSE);
      }
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

inline uint32_t ReadBE32Ptr(const uint8_t* p) {
  uint32_t w = 0;
  std::memcpy(&w, p, 4);
  return BSwap32Local(w);
}

void EnqueueXenosShader(const uint8_t* sptr, uint32_t total, bool is_pixel,
                        const std::unordered_set<uint64_t>& cached_ps_hashes,
                        const std::unordered_set<uint64_t>& cached_vs_hashes,
                        std::unordered_set<uint64_t>& seen_hashes,
                        std::vector<PrecompileJob>& out_missing,
                        uint32_t& out_already_cached) {
  bool uses_prog_vfetch = false;
  if (!is_pixel) {
    InspectVFetchSlots(sptr, total, nullptr, uses_prog_vfetch);
  }
  const uint64_t hash = XXH3_64bits(sptr, total) ^
                        (is_pixel ? 0x50535F5245424C4Bull
                                  : (uses_prog_vfetch ? 0x56535F5245425C4Aull
                                                      : 0x56535F5245424C47ull));
  if (!seen_hashes.insert(hash).second) return;
  const auto& cached_set = is_pixel ? cached_ps_hashes : cached_vs_hashes;
  if (cached_set.find(hash) != cached_set.end()) {
    ++out_already_cached;
  } else {
    PrecompileJob job;
    job.data.assign(sptr, sptr + total);
    job.is_pixel = is_pixel;
    job.hash = hash;
    out_missing.push_back(std::move(job));
  }
}

void ScanBufferForXenosShaders(const uint8_t* buf, size_t len,
                               const std::unordered_set<uint64_t>& cached_ps_hashes,
                               const std::unordered_set<uint64_t>& cached_vs_hashes,
                               std::unordered_set<uint64_t>& seen_hashes,
                               std::vector<PrecompileJob>& out_missing,
                               uint32_t& out_already_cached) {
  if (!buf || len < 36) return;
  for (size_t i = 0; i + 32 <= len; i += 4) {
    if (buf[i] != 0x10 || buf[i + 1] != 0x2A || buf[i + 2] != 0x11) continue;
    const uint8_t kind = buf[i + 3];
    const bool is_pixel = (kind & 0x1u) == 0;
    // ShaderContainer layout: +4 = virtualSize, +8 = physicalSize, +24 = shaderOffset
    const uint32_t virt_sz = ReadBE32Ptr(buf + i + 4);
    const uint32_t phys_sz = ReadBE32Ptr(buf + i + 8);
    const uint32_t sh_off = ReadBE32Ptr(buf + i + 24);
    const uint32_t total = phys_sz + virt_sz;
    if (virt_sz < 32u || phys_sz < 12u || total > 256u * 1024u || i + total > len ||
        sh_off == 0 || sh_off >= virt_sz) {
      continue;
    }
    EnqueueXenosShader(buf + i, total, is_pixel, cached_ps_hashes, cached_vs_hashes,
                       seen_hashes, out_missing, out_already_cached);
  }
}

bool ReadWholeFile(const std::filesystem::path& path, std::vector<uint8_t>& out_buf) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) return false;
  const auto fsz = std::filesystem::file_size(path, ec);
  if (ec || fsz < 36 || fsz > 64u * 1024u * 1024u) return false;
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs.is_open()) return false;
  out_buf.resize(static_cast<size_t>(fsz));
  ifs.read(reinterpret_cast<char*>(out_buf.data()), static_cast<std::streamsize>(fsz));
  return static_cast<bool>(ifs);
}

// Crackdown 2 .spk / RTWUberShader.bin packs store virtual shader headers and physical microcode
// in separate sections: [16-byte header: vs_count, ps_count, virt_len, phys_len]
//   [vs_count * 12B table] [ps_count * 12B table] [virt pool (+0x368 VS / +0x28 PS)] [phys pool].
// Reassemble each entry as [virt_sz][phys_sz] to match NativeD3DDevice::GetOrDiscoverShader().
void ScanSpkFileForXenosShaders(const std::filesystem::path& path,
                                const std::unordered_set<uint64_t>& cached_ps_hashes,
                                const std::unordered_set<uint64_t>& cached_vs_hashes,
                                std::unordered_set<uint64_t>& seen_hashes,
                                std::vector<PrecompileJob>& out_missing,
                                uint32_t& out_already_cached) {
  std::vector<uint8_t> buf;
  if (!ReadWholeFile(path, buf)) return;
  const size_t fsz = buf.size();
  const uint32_t vs_n = ReadBE32Ptr(buf.data() + 0);
  const uint32_t ps_n = ReadBE32Ptr(buf.data() + 4);
  const uint32_t virt_len = ReadBE32Ptr(buf.data() + 8);
  const uint32_t phys_len = ReadBE32Ptr(buf.data() + 12);
  const uint64_t tbl_bytes = (static_cast<uint64_t>(vs_n) + static_cast<uint64_t>(ps_n)) * 12ull;
  if (16ull + virt_len + phys_len == fsz && tbl_bytes <= virt_len) {
    const size_t vs_tbl = 16;
    const size_t ps_tbl = vs_tbl + static_cast<size_t>(vs_n) * 12;
    const size_t data_start = ps_tbl + static_cast<size_t>(ps_n) * 12;
    const size_t phys_base = 16 + static_cast<size_t>(virt_len);
    std::vector<uint8_t> combined;
    uint32_t found = 0;

    auto ScanTable = [&](size_t tbl_off, uint32_t count, bool is_pixel) {
      const size_t vbase = data_start + (is_pixel ? 40u : 872u);  // D3DPixelShader=0x28, D3DVertexShader=0x368
      for (uint32_t i = 0; i < count; ++i) {
        const size_t e = tbl_off + static_cast<size_t>(i) * 12;
        const uint32_t voff = ReadBE32Ptr(buf.data() + e + 4);
        const uint32_t poff = ReadBE32Ptr(buf.data() + e + 8);
        if (voff == 0xFFFFFFFFu) continue;
        const size_t va = vbase + static_cast<size_t>(voff);
        if (va + 32 > phys_base) continue;
        const uint32_t flags = ReadBE32Ptr(buf.data() + va);
        if ((flags & 0xFFFF0000u) != 0x102A0000u) continue;
        const uint32_t virt_sz = ReadBE32Ptr(buf.data() + va + 4);
        const uint32_t phys_sz = ReadBE32Ptr(buf.data() + va + 8);
        const uint32_t sh_off = ReadBE32Ptr(buf.data() + va + 24);
        if (virt_sz < 32u || virt_sz > 256u * 1024u || phys_sz < 12u || phys_sz > 256u * 1024u ||
            sh_off == 0 || sh_off >= virt_sz) {
          continue;
        }
        if (va + virt_sz > phys_base || phys_base + static_cast<size_t>(poff) + phys_sz > fsz) {
          continue;
        }
        combined.resize(static_cast<size_t>(virt_sz) + phys_sz);
        std::memcpy(combined.data(), buf.data() + va, virt_sz);
        std::memcpy(combined.data() + virt_sz, buf.data() + phys_base + poff, phys_sz);
        EnqueueXenosShader(combined.data(), static_cast<uint32_t>(combined.size()),
                           (flags & 1u) == 0, cached_ps_hashes, cached_vs_hashes,
                           seen_hashes, out_missing, out_already_cached);
        ++found;
      }
    };
    ScanTable(vs_tbl, vs_n, false);
    ScanTable(ps_tbl, ps_n, true);
    if (found > 0) return;
  }
  ScanBufferForXenosShaders(buf.data(), buf.size(), cached_ps_hashes, cached_vs_hashes,
                            seen_hashes, out_missing, out_already_cached);
}

// Crackdown 2 boundshaders.bsh format: ['BSH\x01', map_count, shader_count, virt_len, phys_len]
//   [map_count * 12B map] [shader_count * (virt_off, phys_off)] [virt pool (+0x368)] [phys pool].
void ScanBshFileForXenosShaders(const std::filesystem::path& path,
                                const std::unordered_set<uint64_t>& cached_ps_hashes,
                                const std::unordered_set<uint64_t>& cached_vs_hashes,
                                std::unordered_set<uint64_t>& seen_hashes,
                                std::vector<PrecompileJob>& out_missing,
                                uint32_t& out_already_cached) {
  std::vector<uint8_t> buf;
  if (!ReadWholeFile(path, buf)) return;
  const size_t fsz = buf.size();
  if (std::memcmp(buf.data(), "BSH\x01", 4) != 0) return;
  const uint32_t map_n = ReadBE32Ptr(buf.data() + 4);
  const uint32_t sh_n = ReadBE32Ptr(buf.data() + 8);
  const uint32_t virt_len = ReadBE32Ptr(buf.data() + 12);
  const uint32_t phys_len = ReadBE32Ptr(buf.data() + 16);
  const uint64_t tbl2 = 20ull + static_cast<uint64_t>(map_n) * 12ull;
  const uint64_t tbl2_end = tbl2 + static_cast<uint64_t>(sh_n) * 8ull;
  if (tbl2_end + virt_len + phys_len != fsz) return;
  const size_t vbase = static_cast<size_t>(tbl2_end) + 872u;
  const size_t phys_base = static_cast<size_t>(tbl2_end) + virt_len;
  std::vector<uint8_t> combined;
  for (uint32_t i = 0; i < sh_n; ++i) {
    const size_t e = static_cast<size_t>(tbl2) + static_cast<size_t>(i) * 8;
    const uint32_t voff = ReadBE32Ptr(buf.data() + e + 0);
    const uint32_t poff = ReadBE32Ptr(buf.data() + e + 4);
    const size_t va = vbase + static_cast<size_t>(voff);
    if (va + 32 > phys_base) continue;
    const uint32_t flags = ReadBE32Ptr(buf.data() + va);
    if ((flags & 0xFFFF0000u) != 0x102A0000u) continue;
    const uint32_t virt_sz = ReadBE32Ptr(buf.data() + va + 4);
    const uint32_t phys_sz = ReadBE32Ptr(buf.data() + va + 8);
    const uint32_t sh_off = ReadBE32Ptr(buf.data() + va + 24);
    if (virt_sz < 32u || virt_sz > 256u * 1024u || phys_sz < 12u || phys_sz > 256u * 1024u ||
        sh_off == 0 || sh_off >= virt_sz) {
      continue;
    }
    if (va + virt_sz > phys_base || phys_base + static_cast<size_t>(poff) + phys_sz > fsz) {
      continue;
    }
    combined.resize(static_cast<size_t>(virt_sz) + phys_sz);
    std::memcpy(combined.data(), buf.data() + va, virt_sz);
    std::memcpy(combined.data() + virt_sz, buf.data() + phys_base + poff, phys_sz);
    EnqueueXenosShader(combined.data(), static_cast<uint32_t>(combined.size()),
                       (flags & 1u) == 0, cached_ps_hashes, cached_vs_hashes,
                       seen_hashes, out_missing, out_already_cached);
  }
}

}  // namespace

void ShaderCache::RunStartupPrecompilePrompt(void* parent_hwnd,
                                             const std::filesystem::path& game_data_root,
                                             const std::filesystem::path& user_data_root,
                                             const uint8_t* xex_base,
                                             uint32_t xex_size) {
  std::vector<PrecompileJob> missing;
  std::unordered_set<uint64_t> seen_hashes;
  std::unordered_set<uint64_t> cached_ps_hashes;
  std::unordered_set<uint64_t> cached_vs_hashes;
  uint32_t already_cached = 0;

  // Build an in-memory index of existing non-empty .dxil cache files in one directory pass
  // instead of issuing thousands of per-shader stat/file_size syscalls during scanning.
  if (!cache_dir_.empty()) {
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(cache_dir_, ec)) {
      if (!entry.is_regular_file(ec)) continue;
      if (entry.file_size(ec) == 0 || ec) continue;
      const std::string fname = entry.path().filename().string();
      const bool is_ps = fname.size() == 24 && fname.ends_with("_ps.dxil");
      const bool is_vs = fname.size() == 24 && fname.ends_with("_vs.dxil");
      if (is_ps || is_vs) {
        uint64_t h = 0;
        bool ok = true;
        for (size_t k = 0; k < 16; ++k) {
          const char c = fname[k];
          uint64_t d = 0;
          if (c >= '0' && c <= '9') d = static_cast<uint64_t>(c - '0');
          else if (c >= 'a' && c <= 'f') d = static_cast<uint64_t>(c - 'a' + 10);
          else if (c >= 'A' && c <= 'F') d = static_cast<uint64_t>(c - 'A' + 10);
          else {
            ok = false;
            break;
          }
          h = (h << 4) | d;
        }
        if (ok) (is_ps ? cached_ps_hashes : cached_vs_hashes).insert(h);
      }
    }
  }

  // Load previously failed precompile hashes so we don't re-prompt for uncompilable shaders every launch.
  // Bump kPrecompileSkipHeader when translator fixes make previously skipped shaders compilable,
  // so existing machines retry them without wiping already-compiled .dxil or PSO caches.
  static constexpr const char* kPrecompileSkipHeader = "#skip_v1";
  const auto skip_path = cache_dir_.empty() ? std::filesystem::path() : (cache_dir_ / "precompile_skip.txt");
  if (!skip_path.empty()) {
    std::error_code ec;
    if (std::filesystem::exists(skip_path, ec)) {
      std::ifstream sifs(skip_path);
      std::string line;
      bool valid_ver = false;
      if (std::getline(sifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        valid_ver = (line == kPrecompileSkipHeader);
      }
      if (!valid_ver) {
        sifs.close();
        std::filesystem::remove(skip_path, ec);
        REXLOG_INFO("ShaderCache: cleared stale precompile_skip.txt to retry previously failed shaders");
      } else {
        while (std::getline(sifs, line)) {
          if (!line.empty() && line.back() == '\r') line.pop_back();
          if (!line.empty()) {
            try {
              seen_hashes.insert(std::stoull(line, nullptr, 16));
            } catch (...) {
            }
          }
        }
      }
    }
  }

  if (!game_data_root.empty()) {
    ScanSpkFileForXenosShaders(game_data_root / "vfx_shaders.spk", cached_ps_hashes,
                               cached_vs_hashes, seen_hashes, missing, already_cached);
    ScanSpkFileForXenosShaders(game_data_root / "ScreenRenderer" / "RTWUberShader.bin",
                               cached_ps_hashes, cached_vs_hashes, seen_hashes, missing,
                               already_cached);
    ScanBshFileForXenosShaders(game_data_root / "boundshaders.bsh", cached_ps_hashes,
                               cached_vs_hashes, seen_hashes, missing, already_cached);
  }
  if (!game_data_root.empty()) {
    std::error_code ec;
    auto gr = game_data_root.lexically_normal();
    if (gr.filename().empty()) gr = gr.parent_path();
    const auto local_dlc = gr.parent_path() / "dlc";
    if (std::filesystem::is_directory(local_dlc, ec)) {
      for (const auto& entry : std::filesystem::recursive_directory_iterator(
               local_dlc, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".spk") {
          ScanSpkFileForXenosShaders(entry.path(), cached_ps_hashes, cached_vs_hashes, seen_hashes,
                                     missing, already_cached);
        }
      }
    }
  }
  if (!user_data_root.empty()) {
    std::error_code ec;
    const auto dlc_root = user_data_root / "0000000000000000";
    if (std::filesystem::is_directory(dlc_root, ec)) {
      for (const auto& entry : std::filesystem::recursive_directory_iterator(
               dlc_root, std::filesystem::directory_options::skip_permission_denied, ec)) {
        if (entry.is_regular_file(ec) && entry.path().extension() == ".spk") {
          ScanSpkFileForXenosShaders(entry.path(), cached_ps_hashes, cached_vs_hashes, seen_hashes,
                                     missing, already_cached);
        }
      }
    }
  }
  if (xex_base && xex_size >= 64u) {
    // Walk committed readable regions of the loaded guest XEX image safely.
    size_t off = 0;
    while (off < xex_size) {
      MEMORY_BASIC_INFORMATION mbi{};
      if (!VirtualQuery(xex_base + off, &mbi, sizeof(mbi)) || mbi.RegionSize == 0) break;
      const size_t reg_end = static_cast<size_t>(
          reinterpret_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize - xex_base);
      const size_t chunk_end = std::min<size_t>(reg_end, xex_size);
      const DWORD prot = mbi.Protect & 0xFFu;
      const bool readable = (mbi.State == MEM_COMMIT) &&
                            !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                            (prot == PAGE_READONLY || prot == PAGE_READWRITE ||
                             prot == PAGE_EXECUTE_READ || prot == PAGE_EXECUTE_READWRITE ||
                             prot == PAGE_WRITECOPY || prot == PAGE_EXECUTE_WRITECOPY);
      if (readable && chunk_end > off) {
        ScanBufferForXenosShaders(xex_base + off, chunk_end - off, cached_ps_hashes,
                                  cached_vs_hashes, seen_hashes, missing, already_cached);
      }
      if (chunk_end <= off) break;
      off = chunk_end;
    }
  }

  REXLOG_INFO("ShaderCache: startup scan found {} uncompiled shaders ({} already cached)",
              missing.size(), already_cached);
  if (missing.empty()) return;

  wchar_t prompt[320];
  std::swprintf(
      prompt, sizeof(prompt) / sizeof(prompt[0]),
      L"Found %zu uncompiled shaders (%u already cached).\n\n"
      L"Pre-compile shaders now to reduce gameplay stutter?\n"
      L"(Takes a few seconds; you can skip or cancel at any time.)",
      missing.size(), already_cached);
  const int choice = MessageBoxW(
      static_cast<HWND>(parent_hwnd), prompt, L"Crackdown 2 - Shader Pre-Compilation",
      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON1 | MB_SETFOREGROUND);
  if (choice != IDYES) {
    REXLOG_INFO("ShaderCache: user skipped startup shader pre-compilation");
    return;
  }

  INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS};
  InitCommonControlsEx(&icc);

  static const wchar_t* kWndClass = L"CD2ShaderPrecompileWnd";
  HINSTANCE hinst = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = PrecompileWndProc;
  wc.hInstance = hinst;
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = kWndClass;
  RegisterClassExW(&wc);

  const int win_w = 460;
  const int win_h = 155;
  const int sx = (GetSystemMetrics(SM_CXSCREEN) - win_w) / 2;
  const int sy = (GetSystemMetrics(SM_CYSCREEN) - win_h) / 2;
  PrecompileUiState ui;
  HWND hwnd = CreateWindowExW(
      WS_EX_TOPMOST, kWndClass, L"Crackdown 2 - Pre-compiling Shaders",
      WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, sx, sy, win_w, win_h,
      static_cast<HWND>(parent_hwnd), nullptr, hinst, nullptr);

  HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
  if (hwnd) {
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&ui));
    ui.label = CreateWindowExW(0, L"STATIC", L"Preparing shader compiler...",
                               WS_CHILD | WS_VISIBLE | SS_LEFT, 16, 16, win_w - 48, 22, hwnd,
                               nullptr, hinst, nullptr);
    ui.bar = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                             16, 46, win_w - 48, 24, hwnd, nullptr, hinst, nullptr);
    ui.cancel_btn = CreateWindowExW(0, L"BUTTON", L"Skip / Cancel",
                                    WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                    win_w - 136, 82, 104, 28, hwnd,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCancelBtnId)),
                                    hinst, nullptr);
    if (font) {
      if (ui.label) SendMessageW(ui.label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
      if (ui.cancel_btn) SendMessageW(ui.cancel_btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    if (ui.bar) {
      SendMessageW(ui.bar, PBM_SETRANGE32, 0, static_cast<LPARAM>(missing.size()));
      SendMessageW(ui.bar, PBM_SETPOS, 0, 0);
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
  }

  const auto t0 = std::chrono::steady_clock::now();
  const size_t total = missing.size();
  std::atomic<size_t> next_idx{0};
  std::atomic<size_t> done_count{0};
  std::atomic<size_t> ok_count{0};
  const unsigned int num_threads =
      std::clamp<unsigned int>(std::thread::hardware_concurrency(), 1u, 8u);

  std::vector<uint64_t> failed_hashes;
  std::mutex failed_mutex;
  std::vector<std::thread> workers;
  workers.reserve(num_threads);
  for (unsigned int ti = 0; ti < num_threads; ++ti) {
    workers.emplace_back([&]() {
      DxcCompiler local_dxc;
      while (!ui.cancelled.load(std::memory_order_acquire)) {
        const size_t idx = next_idx.fetch_add(1, std::memory_order_relaxed);
        if (idx >= total) break;
        const auto& job = missing[idx];
        auto sh = CompileXenosShaderImpl(job.data.data(), static_cast<uint32_t>(job.data.size()),
                                         job.is_pixel, &local_dxc);
        if (sh && sh->valid()) {
          ok_count.fetch_add(1, std::memory_order_relaxed);
        } else {
          std::lock_guard<std::mutex> lock(failed_mutex);
          failed_hashes.push_back(job.hash);
        }
        done_count.fetch_add(1, std::memory_order_release);
      }
    });
  }

  size_t last_shown = SIZE_MAX;
  while (true) {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    const size_t done = done_count.load(std::memory_order_acquire);
    if (done != last_shown && hwnd) {
      last_shown = done;
      const int pct = total ? static_cast<int>((done * 100u) / total) : 100;
      wchar_t status[128];
      std::swprintf(status, sizeof(status) / sizeof(status[0]),
                    L"Pre-compiling shaders: %zu / %zu (%d%%) [%u threads]",
                    done, total, pct, num_threads);
      if (ui.label) SetWindowTextW(ui.label, status);
      if (ui.bar) SendMessageW(ui.bar, PBM_SETPOS, static_cast<WPARAM>(done), 0);
    }
    if (done >= total || ui.cancelled.load(std::memory_order_acquire)) break;
    Sleep(16);
  }

  for (auto& w : workers) {
    if (w.joinable()) w.join();
  }
  if (!skip_path.empty() && !failed_hashes.empty()) {
    std::error_code ec;
    const bool need_hdr = !std::filesystem::exists(skip_path, ec) ||
                          std::filesystem::file_size(skip_path, ec) == 0u;
    std::ofstream sofs(skip_path, std::ios::app);
    if (sofs.is_open()) {
      if (need_hdr) sofs << kPrecompileSkipHeader << "\n";
      for (uint64_t fh : failed_hashes) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%016llx\n", static_cast<unsigned long long>(fh));
        sofs << buf;
      }
    }
  }
  if (hwnd) {
    DestroyWindow(hwnd);
  }

  const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
  REXLOG_INFO("ShaderCache: startup pre-compilation {} ({}/{} ok in {:.1f}s across {} threads)",
              ui.cancelled.load() ? "cancelled" : "complete", ok_count.load(), total,
              elapsed_ms / 1000.0, num_threads);
}

}  // namespace crackdown2::renderer
