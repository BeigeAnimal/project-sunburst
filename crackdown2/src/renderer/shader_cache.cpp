#include "renderer/shader_cache.h"

#include <atomic>
#include <cctype>
#include <chrono>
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
uint32_t BSwap32Local(uint32_t v) {
  return ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) |
         ((v & 0x00FF0000u) >> 8) | ((v & 0xFF000000u) >> 24);
}

// Compute the exact byte size of an Xbox 360 Xenos shader container header so we can
// hash the entire container deterministically.
uint32_t EstimateXenosShaderSize(const uint8_t* data, uint32_t max_bytes) {
  if (!data || max_bytes < 32) return 0;
  // Standard Xenos shader container (ShaderContainerHeader):
  //   +0: flags/version, +4: physicalSize, +8: virtualSize (big-endian)
  uint32_t w0 = 0, w1 = 0, w2 = 0;
  std::memcpy(&w0, data + 0, 4);
  std::memcpy(&w1, data + 4, 4);
  std::memcpy(&w2, data + 8, 4);
  uint32_t phys_size = BSwap32Local(w1);
  uint32_t virt_size = BSwap32Local(w2);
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
const char* kProgrammableVFetchHlsl = R"HLSL(
cbuffer VFetchConstants : register(b3, space4)
{
    uint4 g_VFetchDesc[16];
};
ByteAddressBuffer g_VbStream0 : register(t0, space5);
ByteAddressBuffer g_VbStream1 : register(t1, space5);
ByteAddressBuffer g_VbStream2 : register(t2, space5);
ByteAddressBuffer g_VbStream3 : register(t3, space5);

uint VFetchLoadU32(uint stream, uint addr)
{
    if (stream == 0u) return g_VbStream0.Load(addr);
    if (stream == 1u) return g_VbStream1.Load(addr);
    if (stream == 2u) return g_VbStream2.Load(addr);
    return g_VbStream3.Load(addr);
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
    uint addr = idx * stride + byteOffset;
    if (addr + 4u > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
    uint fmt = declType & 0x3Fu;
    bool isSigned = (declType & 0x100u) != 0u;
    bool isInt = (declType & 0x200u) != 0u;

    if (fmt == 36u) {
        return float4(asfloat(VFetchLoadU32(stream, addr)), 0.0, 0.0, 1.0);
    }
    if (fmt == 37u) {
        if (addr + 8u > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
        return float4(asfloat(VFetchLoadU32(stream, addr)),
                      asfloat(VFetchLoadU32(stream, addr + 4u)), 0.0, 1.0);
    }
    if (fmt == 57u) {
        if (addr + 12u > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
        return float4(asfloat(VFetchLoadU32(stream, addr)),
                      asfloat(VFetchLoadU32(stream, addr + 4u)),
                      asfloat(VFetchLoadU32(stream, addr + 8u)), 1.0);
    }
    if (fmt == 38u) {
        if (addr + 16u > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
        return float4(asfloat(VFetchLoadU32(stream, addr)),
                      asfloat(VFetchLoadU32(stream, addr + 4u)),
                      asfloat(VFetchLoadU32(stream, addr + 8u)),
                      asfloat(VFetchLoadU32(stream, addr + 12u)));
    }
    if (fmt == 31u) {
        uint w = VFetchLoadU32(stream, addr);
        return float4(f16tof32(w >> 16), f16tof32(w & 0xFFFFu), 0.0, 1.0);
    }
    if (fmt == 32u) {
        if (addr + 8u > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
        uint w0 = VFetchLoadU32(stream, addr);
        uint w1 = VFetchLoadU32(stream, addr + 4u);
        return float4(f16tof32(w0 >> 16), f16tof32(w0 & 0xFFFFu),
                      f16tof32(w1 >> 16), f16tof32(w1 & 0xFFFFu));
    }
    if (fmt == 25u) {
        uint w = VFetchLoadU32(stream, addr);
        if (isSigned) {
            float x = float(int(w) >> 16);
            float y = float(int(w << 16) >> 16);
            return isInt ? float4(x, y, 0.0, 1.0)
                         : float4(max(x / 32767.0, -1.0), max(y / 32767.0, -1.0), 0.0, 1.0);
        } else {
            float x = float(w >> 16);
            float y = float(w & 0xFFFFu);
            return isInt ? float4(x, y, 0.0, 1.0)
                         : float4(x / 65535.0, y / 65535.0, 0.0, 1.0);
        }
    }
    if (fmt == 26u) {
        if (addr + 8u > bufBytes) return float4(0.0, 0.0, 0.0, 1.0);
        uint w0 = VFetchLoadU32(stream, addr);
        uint w1 = VFetchLoadU32(stream, addr + 4u);
        if (isSigned) {
            float4 v = float4(int(w0) >> 16, int(w0 << 16) >> 16,
                              int(w1) >> 16, int(w1 << 16) >> 16);
            return isInt ? v : max(v / 32767.0, -1.0);
        } else {
            float4 v = float4(w0 >> 16, w0 & 0xFFFFu, w1 >> 16, w1 & 0xFFFFu);
            return isInt ? v : (v / 65535.0);
        }
    }
    if (fmt == 6u) {
        uint w = VFetchLoadU32(stream, addr);
        uint end = (declType >> 6) & 3u;
        if (end == 0u) {
            w = ((w & 0xFFu) << 24) | ((w & 0xFF00u) << 8) | ((w >> 8) & 0xFF00u) | ((w >> 24) & 0xFFu);
        }
        float4 raw;
        if (isSigned) {
            raw = float4(int(w << 24) >> 24, int(w << 16) >> 24,
                         int(w << 8) >> 24, int(w) >> 24);
            if (!isInt) raw = max(raw / 127.0, -1.0);
        } else {
            raw = float4(w & 0xFFu, (w >> 8) & 0xFFu, (w >> 16) & 0xFFu, (w >> 24) & 0xFFu);
            if (!isInt) raw = raw / 255.0;
        }
        uint sx = (declType >> 10) & 7u;
        uint sy = (declType >> 13) & 7u;
        uint sz = (declType >> 16) & 7u;
        uint sw = (declType >> 19) & 7u;
        if ((declType & 0x003FFC00u) == 0u) return raw;
        float vals[6] = { raw.x, raw.y, raw.z, raw.w, 0.0, 1.0 };
        return float4(vals[min(sx, 5u)], vals[min(sy, 5u)], vals[min(sz, 5u)], vals[min(sw, 5u)]);
    }
    if (fmt == 7u) {
        uint w = VFetchLoadU32(stream, addr);
        if (isSigned) {
            float x = float(int(w << 22) >> 22);
            float y = float(int(w << 12) >> 22);
            float z = float(int(w << 2) >> 22);
            float ww = float(int(w) >> 30);
            return isInt ? float4(x, y, z, ww)
                         : float4(max(x / 511.0, -1.0), max(y / 511.0, -1.0),
                                  max(z / 511.0, -1.0), max(ww, -1.0));
        } else {
            float x = float(w & 0x3FFu);
            float y = float((w >> 10) & 0x3FFu);
            float z = float((w >> 20) & 0x3FFu);
            float ww = float((w >> 30) & 0x3u);
            return isInt ? float4(x, y, z, ww)
                         : float4(x / 1023.0, y / 1023.0, z / 1023.0, ww / 3.0);
        }
    }
    if (fmt == 17u) {
        uint w = VFetchLoadU32(stream, addr);
        if (isSigned) {
            float x = float(int(w << 21) >> 21) / 1023.0;
            float y = float(int(w << 10) >> 21) / 1023.0;
            float z = float(int(w) >> 22) / 511.0;
            return float4(max(x, -1.0), max(y, -1.0), max(z, -1.0), 1.0);
        } else {
            return float4(float(w & 0x7FFu) / 2047.0,
                          float((w >> 11) & 0x7FFu) / 2047.0,
                          float((w >> 22) & 0x3FFu) / 1023.0, 1.0);
        }
    }
    if (fmt == 16u) {
        uint w = VFetchLoadU32(stream, addr);
        if (isSigned) {
            float x = float(int(w << 22) >> 22) / 511.0;
            float y = float(int(w << 11) >> 21) / 1023.0;
            float z = float(int(w) >> 21) / 1023.0;
            return float4(max(x, -1.0), max(y, -1.0), max(z, -1.0), 1.0);
        } else {
            return float4(float(w & 0x3FFu) / 1023.0,
                          float((w >> 10) & 0x7FFu) / 2047.0,
                          float((w >> 21) & 0x7FFu) / 2047.0, 1.0);
        }
    }
    return float4(asfloat(VFetchLoadU32(stream, addr)), 0.0, 0.0, 1.0);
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
  static constexpr uint32_t kShaderCacheVersion = 6;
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
      if (ext == ".dxil" || ext == ".hlsl" || entry.path().filename() == "pso_library.bin") {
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

std::vector<uint8_t> ShaderCache::CompileHlsl(const std::string& hlsl_source, bool is_pixel) {
  std::lock_guard<std::mutex> lock(dxc_mutex_);
  EnsureDxcInitialized();
  IDxcBlob* blob = dxc_->compiler.compile(hlsl_source, is_pixel, false, false);
  std::vector<uint8_t> out;
  if (blob) {
    const auto* ptr = static_cast<const uint8_t*>(blob->GetBufferPointer());
    out.assign(ptr, ptr + blob->GetBufferSize());
    blob->Release();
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
                                  : (uses_prog_vfetch ? 0x56535F5245425C49ull : 0x56535F5245424C47ull));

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
        // Inspect sibling cached .hlsl (if present) to trim constant buffer uploads without
        // bumping the shader cache version.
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
          }
        }
        std::lock_guard<std::mutex> lock(cache_mutex_);
        cache_[hash] = result;
        return result;
      }
    }
  }

  // Translate Xbox 360 Xenos microcode -> HLSL via XenosRecomp, then compile to DXIL via DXC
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

      IDxcBlob* blob = nullptr;
      if (external_dxc) {
        blob = static_cast<DxcCompiler*>(external_dxc)->compile(hlsl, actual_is_pixel, false, false);
      } else {
        std::lock_guard<std::mutex> lock(dxc_mutex_);
        EnsureDxcInitialized();
        blob = dxc_->compiler.compile(hlsl, actual_is_pixel, false, false);
      }
      if (blob) {
        const auto* ptr = static_cast<const uint8_t*>(blob->GetBufferPointer());
        result->dxil.assign(ptr, ptr + blob->GetBufferSize());
        blob->Release();

        if (!disk_path.empty()) {
          std::ofstream ofs(disk_path, std::ios::binary | std::ios::trunc);
          if (ofs.is_open()) {
            ofs.write(reinterpret_cast<const char*>(result->dxil.data()),
                      static_cast<std::streamsize>(result->dxil.size()));
          }
          auto hlsl_path = disk_path;
          hlsl_path.replace_extension(".hlsl");
          std::ofstream hofs(hlsl_path, std::ios::binary | std::ios::trunc);
          if (hofs.is_open()) {
            hofs.write(hlsl.data(), static_cast<std::streamsize>(hlsl.size()));
          }
        }
      } else if (!external_dxc) {
        std::lock_guard<std::mutex> lock(dxc_mutex_);
        EnsureDxcInitialized();
        static int s_err_logged = 0;
        if (s_err_logged < 3) {
          ++s_err_logged;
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
                    "ShaderCache: DXC error for {} {:016X} (size={} flags=0x{:08X} virt={} phys={} ctab=0x{:X} sh=0x{:X}):\n{}",
                    actual_is_pixel ? "PS" : "VS", hash, size, hdr[0], hdr[1], hdr[2], hdr[4],
                    hdr[6], errs->GetStringPointer());
                errs->Release();
              }
            }
            res->Release();
          }
        } else {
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
    if (kind != 0x00 && kind != 0x01) continue;
    const bool is_pixel = (kind == 0x00);

    uint32_t w_phys = 0, w_virt = 0, w_sh = 0;
    std::memcpy(&w_phys, buf + i + 4, 4);
    std::memcpy(&w_virt, buf + i + 8, 4);
    std::memcpy(&w_sh, buf + i + 24, 4);
    const uint32_t phys_sz = BSwap32Local(w_phys);
    const uint32_t virt_sz = BSwap32Local(w_virt);
    const uint32_t sh_off = BSwap32Local(w_sh);
    const uint32_t total = phys_sz + virt_sz;
    if (virt_sz < 32u || phys_sz < 12u || total > 256u * 1024u || i + total > len ||
        sh_off == 0 || sh_off >= virt_sz) {
      continue;
    }

    const uint8_t* sptr = buf + i;
    bool uses_prog_vfetch = false;
    if (!is_pixel) {
      InspectVFetchSlots(sptr, total, nullptr, uses_prog_vfetch);
    }
    const uint64_t hash = XXH3_64bits(sptr, total) ^
                          (is_pixel ? 0x50535F5245424C4Bull
                                    : (uses_prog_vfetch ? 0x56535F5245425C49ull
                                                        : 0x56535F5245424C47ull));
    if (!seen_hashes.insert(hash).second) continue;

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
}

void ScanFileForXenosShaders(const std::filesystem::path& path,
                             const std::unordered_set<uint64_t>& cached_ps_hashes,
                             const std::unordered_set<uint64_t>& cached_vs_hashes,
                             std::unordered_set<uint64_t>& seen_hashes,
                             std::vector<PrecompileJob>& out_missing,
                             uint32_t& out_already_cached) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) return;
  const auto fsz = std::filesystem::file_size(path, ec);
  if (ec || fsz < 36 || fsz > 64u * 1024u * 1024u) return;
  std::ifstream ifs(path, std::ios::binary);
  if (!ifs.is_open()) return;
  std::vector<uint8_t> buf(static_cast<size_t>(fsz));
  ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(fsz));
  if (!ifs) return;
  ScanBufferForXenosShaders(buf.data(), buf.size(), cached_ps_hashes, cached_vs_hashes,
                            seen_hashes, out_missing, out_already_cached);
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
  const auto skip_path = cache_dir_.empty() ? std::filesystem::path() : (cache_dir_ / "precompile_skip.txt");
  if (!skip_path.empty()) {
    std::ifstream sifs(skip_path);
    std::string line;
    while (std::getline(sifs, line)) {
      if (!line.empty()) {
        try {
          seen_hashes.insert(std::stoull(line, nullptr, 16));
        } catch (...) {
        }
      }
    }
  }

  if (!game_data_root.empty()) {
    ScanFileForXenosShaders(game_data_root / "vfx_shaders.spk", cached_ps_hashes, cached_vs_hashes,
                            seen_hashes, missing, already_cached);
    ScanFileForXenosShaders(game_data_root / "ScreenRenderer" / "RTWUberShader.bin",
                            cached_ps_hashes, cached_vs_hashes, seen_hashes, missing,
                            already_cached);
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
          ScanFileForXenosShaders(entry.path(), cached_ps_hashes, cached_vs_hashes, seen_hashes,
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
          ScanFileForXenosShaders(entry.path(), cached_ps_hashes, cached_vs_hashes, seen_hashes,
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
    std::ofstream sofs(skip_path, std::ios::app);
    if (sofs.is_open()) {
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
