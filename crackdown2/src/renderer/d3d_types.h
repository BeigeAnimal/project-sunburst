#pragma once

// Xbox 360 D3D9x (Xenos) guest structures, enums, and DXGI/D3D12 format translators.
// All guest memory fields on Xbox 360 are big-endian (rex::be<T> / manual bswap).

#include <cstdint>
#include <d3d12.h>
#include <dxgi1_4.h>

#include <rex/memory/mapped_ptr.h>

namespace crackdown2::renderer {

inline uint16_t BSwap16(uint16_t v) { return static_cast<uint16_t>((v >> 8) | (v << 8)); }
inline uint32_t BSwap32(uint32_t v) {
  return ((v & 0x000000FFu) << 24) | ((v & 0x0000FF00u) << 8) |
         ((v & 0x00FF0000u) >> 8) | ((v & 0xFF000000u) >> 24);
}
inline float BSwapFloat(uint32_t raw_be) {
  uint32_t le = BSwap32(raw_be);
  float f = 0.0f;
  __builtin_memcpy(&f, &le, sizeof(f));
  return f;
}

inline uint32_t GuestVirtOffset(uint32_t guest_addr) {
  // Delegate to SDK's PhysicalHostOffset: in SDK v0.14.0 Windows maps the 0xE0000000
  // +0x1000 offset directly via placeholders (REX_PHYSICAL_OFFSET_IN_CODE=0), whereas
  // >4KB page hosts (e.g. macOS arm64) apply +0x1000 in code.
  return rex::memory::detail::PhysicalHostOffset(guest_addr);
}

inline const uint8_t* GuestVirtPtr(const uint8_t* guest_base, uint32_t guest_addr) {
  return guest_base + static_cast<uint64_t>(guest_addr) + GuestVirtOffset(guest_addr);
}

inline uint8_t* GuestVirtPtr(uint8_t* guest_base, uint32_t guest_addr) {
  return guest_base + static_cast<uint64_t>(guest_addr) + GuestVirtOffset(guest_addr);
}

inline const uint8_t* GuestGpuPtr(const uint8_t* guest_base, const uint8_t* phys_base,
                                  uint32_t addr, bool force_virtual = false) {
  if (!force_virtual && phys_base) {
    if (addr < 0x20000000u) {
      return phys_base + addr;
    }
    // Physical alias views (sdk/src/kernel/memory.cpp kViewRanges):
    // 0xA0000000..0xDFFFFFFF -> phys + 0; 0xE0000000..0xFFFFFFFF -> phys + 0x1000.
    if (addr >= 0xA0000000u && addr < 0xE0000000u) {
      return phys_base + (addr & 0x1FFFFFFFu);
    }
    if (addr >= 0xE0000000u && addr < 0xFFFEFFFFu) {
      return phys_base + (addr & 0x1FFFFFFFu) + 0x1000u;
    }
  }
  return GuestVirtPtr(guest_base, addr);
}

inline uint32_t ReadBE32(const uint8_t* base, uint32_t guest_addr) {
  uint32_t v = 0;
  __builtin_memcpy(&v, GuestVirtPtr(base, guest_addr), sizeof(v));
  return BSwap32(v);
}

inline float ReadBEFloat(const uint8_t* base, uint32_t guest_addr) {
  uint32_t le = ReadBE32(base, guest_addr);
  float f = 0.0f;
  __builtin_memcpy(&f, &le, sizeof(f));
  return f;
}

inline uint16_t ReadBE16(const uint8_t* base, uint32_t guest_addr) {
  uint16_t v = 0;
  __builtin_memcpy(&v, GuestVirtPtr(base, guest_addr), sizeof(v));
  return BSwap16(v);
}

inline void WriteBE32(uint8_t* base, uint32_t guest_addr, uint32_t v) {
  uint32_t be = BSwap32(v);
  __builtin_memcpy(GuestVirtPtr(base, guest_addr), &be, sizeof(be));
}

inline void WriteBE16(uint8_t* base, uint32_t guest_addr, uint16_t v) {
  uint16_t be = BSwap16(v);
  __builtin_memcpy(GuestVirtPtr(base, guest_addr), &be, sizeof(be));
}

// Xbox 360 D3DRESOURCETYPE (stored in low 4 bits of D3DResource::Common)
enum D3DResourceType : uint32_t {
  D3DRTYPE_NONE = 0,
  D3DRTYPE_VERTEXBUFFER = 1,
  D3DRTYPE_INDEXBUFFER = 2,
  D3DRTYPE_TEXTURE = 3,
  D3DRTYPE_SURFACE = 4,
  D3DRTYPE_VERTEXDECLARATION = 5,
  D3DRTYPE_VERTEXSHADER = 6,
  D3DRTYPE_PIXELSHADER = 7,
  D3DRTYPE_CONSTANTBUFFER = 8,
  D3DRTYPE_COMMANDBUFFER = 9,
};

// Xbox 360 D3DPRIMITIVETYPE
enum D3DPrimitiveType : uint32_t {
  D3DPT_POINTLIST = 1,
  D3DPT_LINELIST = 2,
  D3DPT_LINESTRIP = 3,
  D3DPT_TRIANGLELIST = 4,
  D3DPT_TRIANGLEFAN = 5,
  D3DPT_TRIANGLESTRIP = 6,
  D3DPT_RECTLIST = 8,
  D3DPT_QUADLIST = 13,
};

// Xbox 360 GPUTEXTUREFORMAT (bits 0..5 of D3DFORMAT)
enum GpuTextureFormat : uint32_t {
  GPUTEXTUREFORMAT_1_REVERSE = 0,
  GPUTEXTUREFORMAT_1 = 1,
  GPUTEXTUREFORMAT_8 = 2,
  GPUTEXTUREFORMAT_1_5_5_5 = 3,
  GPUTEXTUREFORMAT_5_6_5 = 4,
  GPUTEXTUREFORMAT_6_5_5 = 5,
  GPUTEXTUREFORMAT_8_8_8_8 = 6,
  GPUTEXTUREFORMAT_2_10_10_10 = 7,
  GPUTEXTUREFORMAT_8_A = 8,
  GPUTEXTUREFORMAT_8_B = 9,
  GPUTEXTUREFORMAT_8_8 = 10,
  GPUTEXTUREFORMAT_Cr_Y1_Cb_Y0_REP = 11,
  GPUTEXTUREFORMAT_Y1_Cr_Y0_Cb_REP = 12,
  GPUTEXTUREFORMAT_16_16_EDRAM = 13,
  GPUTEXTUREFORMAT_8_8_8_8_A = 14,
  GPUTEXTUREFORMAT_4_4_4_4 = 15,
  GPUTEXTUREFORMAT_10_11_11 = 16,
  GPUTEXTUREFORMAT_11_11_10 = 17,
  GPUTEXTUREFORMAT_DXT1 = 18,
  GPUTEXTUREFORMAT_DXT2_3 = 19,
  GPUTEXTUREFORMAT_DXT4_5 = 20,
  GPUTEXTUREFORMAT_16_16_16_16_EDRAM = 21,
  GPUTEXTUREFORMAT_24_8 = 22,
  GPUTEXTUREFORMAT_24_8_FLOAT = 23,
  GPUTEXTUREFORMAT_16 = 24,
  GPUTEXTUREFORMAT_16_16 = 25,
  GPUTEXTUREFORMAT_16_16_16_16 = 26,
  GPUTEXTUREFORMAT_16_EXPAND = 27,
  GPUTEXTUREFORMAT_16_16_EXPAND = 28,
  GPUTEXTUREFORMAT_16_16_16_16_EXPAND = 29,
  GPUTEXTUREFORMAT_16_FLOAT = 30,
  GPUTEXTUREFORMAT_16_16_FLOAT = 31,
  GPUTEXTUREFORMAT_16_16_16_16_FLOAT = 32,
  GPUTEXTUREFORMAT_32 = 33,
  GPUTEXTUREFORMAT_32_32 = 34,
  GPUTEXTUREFORMAT_32_32_32_32 = 35,
  GPUTEXTUREFORMAT_32_FLOAT = 36,
  GPUTEXTUREFORMAT_32_32_FLOAT = 37,
  GPUTEXTUREFORMAT_32_32_32_32_FLOAT = 38,
  GPUTEXTUREFORMAT_32_AS_8 = 39,
  GPUTEXTUREFORMAT_32_AS_8_8 = 40,
  GPUTEXTUREFORMAT_16_MPEG = 41,
  GPUTEXTUREFORMAT_16_16_MPEG = 42,
  GPUTEXTUREFORMAT_8_INTERLACED = 43,
  GPUTEXTUREFORMAT_32_AS_8_INTERLACED = 44,
  GPUTEXTUREFORMAT_32_AS_8_8_INTERLACED = 45,
  GPUTEXTUREFORMAT_16_INTERLACED = 46,
  GPUTEXTUREFORMAT_16_MPEG_INTERLACED = 47,
  GPUTEXTUREFORMAT_16_16_MPEG_INTERLACED = 48,
  GPUTEXTUREFORMAT_DXN = 49,
  GPUTEXTUREFORMAT_8_8_8_8_AS_16_16_16_16 = 50,
  GPUTEXTUREFORMAT_DXT1_AS_16_16_16_16 = 51,
  GPUTEXTUREFORMAT_DXT2_3_AS_16_16_16_16 = 52,
  GPUTEXTUREFORMAT_DXT4_5_AS_16_16_16_16 = 53,
  GPUTEXTUREFORMAT_2_10_10_10_AS_16_16_16_16 = 54,
  GPUTEXTUREFORMAT_10_11_11_AS_16_16_16_16 = 55,
  GPUTEXTUREFORMAT_11_11_10_AS_16_16_16_16 = 56,
  GPUTEXTUREFORMAT_32_32_32_FLOAT = 57,
  GPUTEXTUREFORMAT_DXT3A = 58,
  GPUTEXTUREFORMAT_DXT5A = 59,
  GPUTEXTUREFORMAT_CTX1 = 60,
  GPUTEXTUREFORMAT_DXT3A_AS_1_1_1_1 = 61,
  GPUTEXTUREFORMAT_8_8_8_8_GAMMA_EDRAM = 62,
  GPUTEXTUREFORMAT_2_10_10_10_FLOAT_EDRAM = 63,
};

// Xbox 360 D3DDECLTYPE (bits 0..5 = format, plus sign/normalize flags in high bits)
enum D3DDeclUsage : uint8_t {
  D3DDECLUSAGE_POSITION = 0,
  D3DDECLUSAGE_BLENDWEIGHT = 1,
  D3DDECLUSAGE_BLENDINDICES = 2,
  D3DDECLUSAGE_NORMAL = 3,
  D3DDECLUSAGE_PSIZE = 4,
  D3DDECLUSAGE_TEXCOORD = 5,
  D3DDECLUSAGE_TANGENT = 6,
  D3DDECLUSAGE_BINORMAL = 7,
  D3DDECLUSAGE_TESSFACTOR = 8,
  D3DDECLUSAGE_POSITIONT = 9,
  D3DDECLUSAGE_COLOR = 10,
  D3DDECLUSAGE_FOG = 11,
  D3DDECLUSAGE_DEPTH = 12,
  D3DDECLUSAGE_SAMPLE = 13,
};

// Clear flags (Xbox 360 D3D9x d3d9types.h, verified from sub_82924708 & sub_829238A0: 0x3F = all)
constexpr uint32_t D3DCLEAR_TARGET = 0x00000001u;
constexpr uint32_t D3DCLEAR_TARGET0 = 0x00000001u;
constexpr uint32_t D3DCLEAR_TARGET1 = 0x00000002u;
constexpr uint32_t D3DCLEAR_TARGET2 = 0x00000004u;
constexpr uint32_t D3DCLEAR_TARGET3 = 0x00000008u;
constexpr uint32_t D3DCLEAR_ZBUFFER = 0x00000010u;
constexpr uint32_t D3DCLEAR_STENCIL = 0x00000020u;

// Resolve flags (verified from Crackdown 2 d3d9ltcg: 0x300 = CLEARRENDERTARGET | CLEARDEPTHSTENCIL)
constexpr uint32_t D3DRESOLVE_RENDERTARGET0 = 0x00000000u;
constexpr uint32_t D3DRESOLVE_RENDERTARGET1 = 0x00000001u;
constexpr uint32_t D3DRESOLVE_RENDERTARGET2 = 0x00000002u;
constexpr uint32_t D3DRESOLVE_RENDERTARGET3 = 0x00000003u;
constexpr uint32_t D3DRESOLVE_DEPTHSTENCIL = 0x00000004u;
constexpr uint32_t D3DRESOLVE_CLEARRENDERTARGET = 0x00000100u;
constexpr uint32_t D3DRESOLVE_CLEARDEPTHSTENCIL = 0x00000200u;

// Known Crackdown 2 CDevice shadow-state offsets (verified from d3d9ltcg.lib disassembly)
namespace CDeviceOffset {
constexpr uint32_t kSize = 24448;
constexpr uint32_t kRingPtr = 48;
constexpr uint32_t kRingWriteLimit = 52;
constexpr uint32_t kRingLimit = 56;
constexpr uint32_t kRefCount = 60;
constexpr uint32_t kRenderStateSetters = 64;      // 101 entries
constexpr uint32_t kSamplerStateSetters = 468;    // 20 entries
constexpr uint32_t kRenderStateGetters = 548;     // 101 entries
constexpr uint32_t kSamplerStateGetters = 952;    // 20 entries
constexpr uint32_t kFetchConstants = 1152;        // 20 slots x 24 bytes
constexpr uint32_t kVsConstants = 120 * 16;       // 256 float4s
constexpr uint32_t kPsConstants = 376 * 16;       // 224 float4s
constexpr uint32_t kVsBoolConstants = 10112;      // 4 uint32s (bools 0..127)
constexpr uint32_t kPsBoolConstants = 10128;      // 4 uint32s (bools 128..255)
constexpr uint32_t kRbColorMask = 10460;
constexpr uint32_t kRbBlendRed = 10464;
constexpr uint32_t kRbBlendGreen = 10468;
constexpr uint32_t kRbBlendBlue = 10472;
constexpr uint32_t kRbBlendAlpha = 10476;
constexpr uint32_t kRbStencilRefMaskBf = 10492;
constexpr uint32_t kRbStencilRefMask = 10496;
constexpr uint32_t kRbAlphaRef = 10500;
constexpr uint32_t kRbDepthControl = 10548;
constexpr uint32_t kRbColorControl = 10552;       // legacy alias for kRbBlendControl0
constexpr uint32_t kRbBlendControl0 = 10552;
constexpr uint32_t kRbColorControlReg = 10556;    // actual RB_COLORCONTROL (alpha test)
constexpr uint32_t kPaSuScModeCntl = 10568;
constexpr uint32_t kPaClVteCntl = 10572;          // bit 0 = viewport transform enable
constexpr uint32_t kRbBlendControl1 = 10584;
constexpr uint32_t kRbBlendControl2 = 10588;
constexpr uint32_t kRbBlendControl3 = 10592;
constexpr uint32_t kPaSuPolyOffsetFrontScale = 10696;
constexpr uint32_t kPaSuPolyOffsetFrontOffset = 10700;
constexpr uint32_t kPaSuPolyOffsetFrontClamp = 10712;
constexpr uint32_t kCompletedFencePtr = 10896;
constexpr uint32_t kPendingFence = 10908;
constexpr uint32_t kVertexDecl = 11992;
constexpr uint32_t kBlendControl = 12024;
constexpr uint32_t kAlphaBlendEnable = 12028;
constexpr uint32_t kScissorTestEnable = 12032;
constexpr uint32_t kColorWriteEnable0 = 12036;
constexpr uint32_t kColorWriteEnable1 = 12040;
constexpr uint32_t kColorWriteEnable2 = 12044;
constexpr uint32_t kColorWriteEnable3 = 12048;
constexpr uint32_t kIndexBuffer = 12612;
constexpr uint32_t kRenderTarget0 = 12616;
constexpr uint32_t kDepthStencil = 12632;
constexpr uint32_t kStreamSource0 = 12636;
constexpr uint32_t kTexture0 = 12720;
constexpr uint32_t kViewportX = 12824;
constexpr uint32_t kViewportY = 12828;
constexpr uint32_t kViewportWidth = 12832;
constexpr uint32_t kViewportHeight = 12836;
constexpr uint32_t kViewportMinZ = 12840;
constexpr uint32_t kViewportMaxZ = 12844;
constexpr uint32_t kScissorLeft = 12852;
constexpr uint32_t kScissorTop = 12856;
constexpr uint32_t kScissorRight = 12860;
constexpr uint32_t kScissorBottom = 12864;
constexpr uint32_t kPixelShader = 12868;
constexpr uint32_t kVertexShader = 12872;
constexpr uint32_t kTileCount = 12924;
constexpr uint32_t kTileUnionWidth = 13356;
constexpr uint32_t kTileUnionHeight = 13360;
constexpr uint32_t kRingAltPtr = 13580;
constexpr uint32_t kRingAltLimit = 13584;
constexpr uint32_t kRingAltBase = 13652;
}  // namespace CDeviceOffset

struct VertexElementDesc {
  uint16_t stream = 0;
  uint16_t offset = 0;
  uint32_t type = 0;
  uint8_t method = 0;
  uint8_t usage = 0;
  uint8_t usage_index = 0;
};

struct ViewportState {
  float x = 0.0f;
  float y = 0.0f;
  float width = 1280.0f;
  float height = 720.0f;
  float min_z = 0.0f;
  float max_z = 1.0f;
};

struct ScissorRectState {
  int32_t left = 0;
  int32_t top = 0;
  int32_t right = 1280;
  int32_t bottom = 720;
  bool enabled = false;
};

inline DXGI_FORMAT XenosTextureFormatToDXGI(uint32_t d3d_or_gpu_fmt, bool is_depth = false) {
  uint32_t gpu_fmt = d3d_or_gpu_fmt & 0x3Fu;
  if (is_depth) {
    switch (gpu_fmt) {
      case GPUTEXTUREFORMAT_24_8:
      case GPUTEXTUREFORMAT_24_8_FLOAT:
        return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
      case GPUTEXTUREFORMAT_32_FLOAT:
        return DXGI_FORMAT_D32_FLOAT;
      default:
        return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    }
  }
  switch (gpu_fmt) {
    case GPUTEXTUREFORMAT_8:
    case GPUTEXTUREFORMAT_8_A:
    case GPUTEXTUREFORMAT_8_B:
      return DXGI_FORMAT_R8_UNORM;
    case GPUTEXTUREFORMAT_1_5_5_5:
      return DXGI_FORMAT_B5G5R5A1_UNORM;
    case GPUTEXTUREFORMAT_5_6_5:
      return DXGI_FORMAT_B5G6R5_UNORM;
    case GPUTEXTUREFORMAT_4_4_4_4:
      return DXGI_FORMAT_B4G4R4A4_UNORM;
    case GPUTEXTUREFORMAT_8_8:
      return DXGI_FORMAT_R8G8_UNORM;
    case GPUTEXTUREFORMAT_8_8_8_8:
    case GPUTEXTUREFORMAT_8_8_8_8_A:
    case GPUTEXTUREFORMAT_8_8_8_8_GAMMA_EDRAM:
    case GPUTEXTUREFORMAT_8_8_8_8_AS_16_16_16_16:
      return DXGI_FORMAT_R8G8B8A8_UNORM;
    case GPUTEXTUREFORMAT_2_10_10_10:
    case GPUTEXTUREFORMAT_2_10_10_10_AS_16_16_16_16:
      return DXGI_FORMAT_R10G10B10A2_UNORM;
    case GPUTEXTUREFORMAT_2_10_10_10_FLOAT_EDRAM:
    case GPUTEXTUREFORMAT_16_16_16_16_EDRAM:
      return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case GPUTEXTUREFORMAT_16_16_EDRAM:
      return DXGI_FORMAT_R16G16_FLOAT;
    case GPUTEXTUREFORMAT_10_11_11:
    case GPUTEXTUREFORMAT_11_11_10:
    case GPUTEXTUREFORMAT_10_11_11_AS_16_16_16_16:
    case GPUTEXTUREFORMAT_11_11_10_AS_16_16_16_16:
      return DXGI_FORMAT_R11G11B10_FLOAT;
    case GPUTEXTUREFORMAT_DXT1:
    case GPUTEXTUREFORMAT_DXT1_AS_16_16_16_16:
      return DXGI_FORMAT_BC1_UNORM;
    case GPUTEXTUREFORMAT_DXT2_3:
    case GPUTEXTUREFORMAT_DXT2_3_AS_16_16_16_16:
      return DXGI_FORMAT_BC2_UNORM;
    case GPUTEXTUREFORMAT_DXT4_5:
    case GPUTEXTUREFORMAT_DXT4_5_AS_16_16_16_16:
      return DXGI_FORMAT_BC3_UNORM;
    case GPUTEXTUREFORMAT_DXT5A:
      return DXGI_FORMAT_BC4_UNORM;
    case GPUTEXTUREFORMAT_DXT3A:
      return DXGI_FORMAT_R8_UNORM;
    case GPUTEXTUREFORMAT_CTX1:
      return DXGI_FORMAT_R8G8_UNORM;
    case GPUTEXTUREFORMAT_DXT3A_AS_1_1_1_1:
      return DXGI_FORMAT_R8G8B8A8_UNORM;
    case GPUTEXTUREFORMAT_DXN:
      return DXGI_FORMAT_BC5_UNORM;
    case GPUTEXTUREFORMAT_16:
    case GPUTEXTUREFORMAT_16_EXPAND:
      return DXGI_FORMAT_R16_UNORM;
    case GPUTEXTUREFORMAT_16_16:
    case GPUTEXTUREFORMAT_16_16_EXPAND:
      return DXGI_FORMAT_R16G16_UNORM;
    case GPUTEXTUREFORMAT_16_16_16_16:
    case GPUTEXTUREFORMAT_16_16_16_16_EXPAND:
      return DXGI_FORMAT_R16G16B16A16_UNORM;
    case GPUTEXTUREFORMAT_16_FLOAT:
      return DXGI_FORMAT_R16_FLOAT;
    case GPUTEXTUREFORMAT_16_16_FLOAT:
      return DXGI_FORMAT_R16G16_FLOAT;
    case GPUTEXTUREFORMAT_16_16_16_16_FLOAT:
      return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case GPUTEXTUREFORMAT_32_FLOAT:
      return DXGI_FORMAT_R32_FLOAT;
    case GPUTEXTUREFORMAT_32_32_FLOAT:
      return DXGI_FORMAT_R32G32_FLOAT;
    case GPUTEXTUREFORMAT_32_32_32_FLOAT:
      return DXGI_FORMAT_R32G32B32_FLOAT;
    case GPUTEXTUREFORMAT_32_32_32_32_FLOAT:
      return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case GPUTEXTUREFORMAT_24_8:
    case GPUTEXTUREFORMAT_24_8_FLOAT:
      return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    default:
      return DXGI_FORMAT_R8G8B8A8_UNORM;
  }
}

inline D3D12_SHADER_COMPONENT_MAPPING XenosSwizzleComponent(uint32_t s) {
  switch (s & 7u) {
    case 0: return D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0;
    case 1: return D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1;
    case 2: return D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2;
    case 3: return D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_3;
    case 4: return D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_0;
    case 5: return D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1;
    default: return D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0;
  }
}

inline uint32_t XenosD3DFormatToComponentMapping(uint32_t d3d_format) {
  // Xbox 360 D3DFORMAT swizzle bits: X=18..20, Y=21..23, Z=24..26, W=27..29.
  // If high bits are 0 (raw GPUTEXTUREFORMAT passed), use sensible defaults.
  if ((d3d_format & 0x3FFC0000u) == 0) {
    uint32_t gpu_fmt = d3d_format & 0x3Fu;
    if (gpu_fmt == GPUTEXTUREFORMAT_8 || gpu_fmt == GPUTEXTUREFORMAT_8_A ||
        gpu_fmt == GPUTEXTUREFORMAT_8_B) {
      return D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 0, 0, 5);  // (L, L, L, 1)
    }
    return D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  }
  const uint32_t sx = (d3d_format >> 18) & 7u;
  const uint32_t sy = (d3d_format >> 21) & 7u;
  const uint32_t sz = (d3d_format >> 24) & 7u;
  const uint32_t sw = (d3d_format >> 27) & 7u;
  return D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
      XenosSwizzleComponent(sx), XenosSwizzleComponent(sy),
      XenosSwizzleComponent(sz), XenosSwizzleComponent(sw));
}

inline uint32_t XenosFetchDw3ToComponentMapping(uint32_t dw3, bool single_channel = false) {
  auto map = [&](uint32_t s) -> D3D12_SHADER_COMPONENT_MAPPING {
    s &= 7u;
    if (single_channel && s <= 3u) return D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0;
    return XenosSwizzleComponent(s);
  };
  const uint32_t sx = (dw3 >> 1) & 7u;
  const uint32_t sy = (dw3 >> 4) & 7u;
  const uint32_t sz = (dw3 >> 7) & 7u;
  const uint32_t sw = (dw3 >> 10) & 7u;
  return D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(map(sx), map(sy), map(sz), map(sw));
}

inline bool XenosDeclTypeNeedsIntToFloatExpand(uint32_t decl_type, uint8_t usage = 0) {
  if (usage == D3DDECLUSAGE_BLENDINDICES) return false;  // XenosRecomp expects uint4 BLENDINDICES
  const uint32_t fmt = decl_type & 0x3Fu;
  const bool is_signed = (decl_type & 0x100u) != 0;
  const bool is_int = (decl_type & 0x200u) != 0;
  // D3D12 has no R10G10B10A2_SNORM, and D3DDECLTYPE_UDEC3N (0x002A2087) swizzles W=1.0
  // (bits 19..21 == 5) while the vertex buffer's 2-bit A2 field is 0 — without CPU expansion,
  // R10G10B10A2_UNORM supplies W=0.0, zeroing out world translation & oPos.w in shadow casters.
  if (fmt == GPUTEXTUREFORMAT_2_10_10_10) {
    const uint32_t w_swz = (decl_type >> 19) & 7u;
    if (is_signed || is_int || w_swz == 5u || w_swz == 4u) return true;
  }
  // Xbox 360 HEND3N/UHEND3N (10_11_11, Z10_Y11_X11) and DHEN3N/UDHEN3N (11_11_10, Z11_Y11_X10)
  // are fixed-point normalized integer formats, NOT IEEE R11G11B10_FLOAT — expand to float4 on CPU.
  if (fmt == GPUTEXTUREFORMAT_10_11_11 || fmt == GPUTEXTUREFORMAT_11_11_10) {
    return true;
  }
  if (!is_int) return false;
  return fmt == GPUTEXTUREFORMAT_16_16 || fmt == GPUTEXTUREFORMAT_16_16_16_16 ||
         fmt == GPUTEXTUREFORMAT_8_8_8_8;
}

inline uint32_t XenosDeclTypeByteSize(uint32_t decl_type) {
  const uint32_t fmt = decl_type & 0x3Fu;
  switch (fmt) {
    case GPUTEXTUREFORMAT_32_FLOAT:
    case GPUTEXTUREFORMAT_16_16:
    case GPUTEXTUREFORMAT_16_16_FLOAT:
    case GPUTEXTUREFORMAT_8_8_8_8:
    case GPUTEXTUREFORMAT_2_10_10_10:
    case GPUTEXTUREFORMAT_10_11_11:
    case GPUTEXTUREFORMAT_11_11_10:
      return 4;
    case GPUTEXTUREFORMAT_32_32_FLOAT:
    case GPUTEXTUREFORMAT_16_16_16_16:
    case GPUTEXTUREFORMAT_16_16_16_16_FLOAT:
      return 8;
    case GPUTEXTUREFORMAT_32_32_32_FLOAT:
      return 12;
    case GPUTEXTUREFORMAT_32_32_32_32_FLOAT:
      return 16;
    default:
      return 4;
  }
}

inline DXGI_FORMAT XenosDeclTypeToDXGI(uint32_t decl_type, uint8_t usage = 0) {
  // Xbox 360 D3DDECLTYPE bitfields:
  //   bits 0..5: GPUTEXTUREFORMAT
  //   bits 6..7: GPUENDIAN (1=8IN16, 2=8IN32)
  //   bit 8 (0x100): SIGNED (0=unsigned, 1=signed)
  //   bit 9 (0x200): NUMFORMAT (0=fraction/normalized, 1=integer/unnormalized)
  const uint32_t fmt = decl_type & 0x3Fu;
  const bool is_signed = (decl_type & 0x100u) != 0;
  const bool is_int = (decl_type & 0x200u) != 0;
  if (usage == D3DDECLUSAGE_BLENDINDICES) {
    switch (fmt) {
      case GPUTEXTUREFORMAT_8_8_8_8: return DXGI_FORMAT_R8G8B8A8_UINT;
      case GPUTEXTUREFORMAT_16_16: return DXGI_FORMAT_R16G16_UINT;
      case GPUTEXTUREFORMAT_16_16_16_16: return DXGI_FORMAT_R16G16B16A16_UINT;
      default: return DXGI_FORMAT_R8G8B8A8_UINT;
    }
  }
  switch (fmt) {
    case GPUTEXTUREFORMAT_32_FLOAT:
      return DXGI_FORMAT_R32_FLOAT;
    case GPUTEXTUREFORMAT_32_32_FLOAT:
      return DXGI_FORMAT_R32G32_FLOAT;
    case GPUTEXTUREFORMAT_32_32_32_FLOAT:
      return DXGI_FORMAT_R32G32B32_FLOAT;
    case GPUTEXTUREFORMAT_32_32_32_32_FLOAT:
      return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case GPUTEXTUREFORMAT_16_16_FLOAT:
      return DXGI_FORMAT_R16G16_FLOAT;
    case GPUTEXTUREFORMAT_16_16_16_16_FLOAT:
      return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case GPUTEXTUREFORMAT_16_16:
      if (is_int) return DXGI_FORMAT_R32G32_FLOAT;  // CPU-expanded int16 -> float2
      return is_signed ? DXGI_FORMAT_R16G16_SNORM : DXGI_FORMAT_R16G16_UNORM;
    case GPUTEXTUREFORMAT_16_16_16_16:
      if (is_int) return DXGI_FORMAT_R32G32B32A32_FLOAT;  // CPU-expanded int16 -> float4
      return is_signed ? DXGI_FORMAT_R16G16B16A16_SNORM : DXGI_FORMAT_R16G16B16A16_UNORM;
    case GPUTEXTUREFORMAT_8_8_8_8:
      if (is_int) return DXGI_FORMAT_R32G32B32A32_FLOAT;  // CPU-expanded uint8/int8 -> float4
      // D3DDECLTYPE_D3DCOLOR = 0x00182886 -> BGRA after CopySwap32
      if (!is_signed && decl_type == 0x00182886u) {
        return DXGI_FORMAT_B8G8R8A8_UNORM;
      }
      return is_signed ? DXGI_FORMAT_R8G8B8A8_SNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    case GPUTEXTUREFORMAT_2_10_10_10: {
      const uint32_t w_swz = (decl_type >> 19) & 7u;
      if (is_signed || is_int || w_swz == 5u || w_swz == 4u) return DXGI_FORMAT_R32G32B32A32_FLOAT;
      return DXGI_FORMAT_R10G10B10A2_UNORM;
    }
    case GPUTEXTUREFORMAT_10_11_11:
    case GPUTEXTUREFORMAT_11_11_10:
      return DXGI_FORMAT_R32G32B32A32_FLOAT;
    default:
      return DXGI_FORMAT_R32G32B32A32_FLOAT;
  }
}

inline const char* XenosDeclUsageToSemantic(uint8_t usage) {
  switch (usage) {
    case D3DDECLUSAGE_POSITION:
      return "POSITION";
    case D3DDECLUSAGE_POSITIONT:
      return "POSITIONT";
    case D3DDECLUSAGE_BLENDWEIGHT:
      return "BLENDWEIGHT";
    case D3DDECLUSAGE_BLENDINDICES:
      return "BLENDINDICES";
    case D3DDECLUSAGE_NORMAL:
      return "NORMAL";
    case D3DDECLUSAGE_PSIZE:
      return "PSIZE";
    case D3DDECLUSAGE_TEXCOORD:
      return "TEXCOORD";
    case D3DDECLUSAGE_TANGENT:
      return "TANGENT";
    case D3DDECLUSAGE_BINORMAL:
      return "BINORMAL";
    case D3DDECLUSAGE_TESSFACTOR:
      return "TESSFACTOR";
    case D3DDECLUSAGE_COLOR:
      return "COLOR";
    case D3DDECLUSAGE_FOG:
      return "FOG";
    case D3DDECLUSAGE_DEPTH:
      return "DEPTH";
    case D3DDECLUSAGE_SAMPLE:
      return "SAMPLE";
    default:
      return "TEXCOORD";
  }
}

inline D3D_PRIMITIVE_TOPOLOGY XenosPrimTypeToTopology(uint32_t prim_type) {
  switch (prim_type) {
    case D3DPT_POINTLIST:
      return D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
    case D3DPT_LINELIST:
      return D3D_PRIMITIVE_TOPOLOGY_LINELIST;
    case D3DPT_LINESTRIP:
      return D3D_PRIMITIVE_TOPOLOGY_LINESTRIP;
    case D3DPT_TRIANGLELIST:
    case D3DPT_TRIANGLEFAN:
    case D3DPT_QUADLIST:
    case D3DPT_RECTLIST:
      return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    case D3DPT_TRIANGLESTRIP:
      return D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    default:
      return D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
  }
}

inline D3D12_PRIMITIVE_TOPOLOGY_TYPE XenosPrimTypeToTopologyType(uint32_t prim_type) {
  switch (prim_type) {
    case D3DPT_POINTLIST:
      return D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    case D3DPT_LINELIST:
    case D3DPT_LINESTRIP:
      return D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
    default:
      return D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  }
}

inline D3D12_BLEND XenosBlendToD3D12(uint32_t blend) {
  switch (blend & 0x1Fu) {
    case 0: return D3D12_BLEND_ZERO;
    case 1: return D3D12_BLEND_ONE;
    case 4: return D3D12_BLEND_SRC_COLOR;
    case 5: return D3D12_BLEND_INV_SRC_COLOR;
    case 6: return D3D12_BLEND_SRC_ALPHA;
    case 7: return D3D12_BLEND_INV_SRC_ALPHA;
    case 8: return D3D12_BLEND_DEST_COLOR;
    case 9: return D3D12_BLEND_INV_DEST_COLOR;
    case 10: return D3D12_BLEND_DEST_ALPHA;
    case 11: return D3D12_BLEND_INV_DEST_ALPHA;
    case 12: return D3D12_BLEND_BLEND_FACTOR;
    case 13: return D3D12_BLEND_INV_BLEND_FACTOR;
    case 14: return D3D12_BLEND_BLEND_FACTOR;
    case 15: return D3D12_BLEND_INV_BLEND_FACTOR;
    case 16: return D3D12_BLEND_SRC_ALPHA_SAT;
    default: return D3D12_BLEND_ONE;
  }
}

inline D3D12_BLEND XenosBlendToD3D12Alpha(uint32_t blend) {
  D3D12_BLEND b = XenosBlendToD3D12(blend);
  switch (b) {
    case D3D12_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
    case D3D12_BLEND_INV_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
    case D3D12_BLEND_DEST_COLOR: return D3D12_BLEND_DEST_ALPHA;
    case D3D12_BLEND_INV_DEST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
    default: return b;
  }
}

inline D3D12_BLEND_OP XenosBlendOpToD3D12(uint32_t op) {
  switch (op & 0x7u) {
    case 0: return D3D12_BLEND_OP_ADD;
    case 1: return D3D12_BLEND_OP_SUBTRACT;
    case 2: return D3D12_BLEND_OP_MIN;
    case 3: return D3D12_BLEND_OP_MAX;
    case 4: return D3D12_BLEND_OP_REV_SUBTRACT;
    default: return D3D12_BLEND_OP_ADD;
  }
}

}  // namespace crackdown2::renderer
