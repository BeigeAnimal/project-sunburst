#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace agent_builder {

enum class TexUsage : int {
  kAlbedo = 0,
  kNormal = 1,
  kMask = 2,
  kEmissive = 3,
};

enum class TexQuality : int {
  kFast = 0,
  kBalanced = 1,
  kHigh = 2,
};

struct RgbaImage {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> pixels;  // RGBA8
  std::string source_path;
};

struct EncodedDds {
  std::vector<uint8_t> bytes;  // full DDS file with DX10 extended header + mips
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t mip_count = 0;
  uint32_t dxgi_format = 0;
};

// Loads PNG/TGA/JPG/BMP/PSD/HDR (stb_image) or uncompressed/DX10 DDS into RGBA8 (for preview).
bool LoadImageRgba(const std::string& path, RgbaImage& out, std::string& err);
bool LoadImageRgbaFromMemory(const uint8_t* data, size_t size, const std::string& label,
                             RgbaImage& out, std::string& err);

// Encodes an RGBA8 image into a DX10-header DDS with full mip chain down to 1x1:
//   kAlbedo / kEmissive -> BC7_UNORM_SRGB
//   kNormal             -> BC5_UNORM (optional flip_normal_y for OpenGL -> DirectX)
//   kMask               -> BC4_UNORM
bool EncodeRgbaToDdsDx10(const RgbaImage& src, TexUsage usage, uint32_t max_dim,
                         TexQuality quality, bool flip_normal_y, EncodedDds& out,
                         std::string& err, bool alpha_is_transparency = false,
                         bool invert_alpha = false);

// Helper to ensure encoders are initialized once before calling EncodeRgbaToDdsDx10.
void InitTextureEncoders();

// Bleeds neighboring opaque RGB into fully transparent (A=0) pixels to prevent edge halos.
// Returns true if any pixels were modified.
bool ApplyAlphaIsTransparency(RgbaImage& img, bool is_srgb, bool is_normal);

// Helper for preview resizing (simple bilinear / box downsample).
RgbaImage ResizeImage(const RgbaImage& src, uint32_t dst_w, uint32_t dst_h, bool is_srgb,
                      bool is_normal, bool alpha_is_transparency = false);

}  // namespace agent_builder
