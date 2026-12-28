#include "texture_converter.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#ifdef _WIN32
#include <windows.h>
#endif

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "bc7enc.h"
#define RGBCX_USE_SMALLER_TABLES 1
#define RGBCX_IMPLEMENTATION
#include "rgbcx.h"

namespace agent_builder {

namespace {

constexpr uint32_t kDdsMagic = 0x20534444u;
constexpr uint32_t kFourCcDx10 = 0x30315844u;
constexpr uint32_t kDxgiR8G8B8A8Unorm = 28u;
constexpr uint32_t kDxgiR8G8B8A8UnormSrgb = 29u;
constexpr uint32_t kDxgiBc4Unorm = 80u;
constexpr uint32_t kDxgiBc5Unorm = 83u;
constexpr uint32_t kDxgiBc7Unorm = 98u;
constexpr uint32_t kDxgiBc7UnormSrgb = 99u;

std::once_flag g_enc_init_flag;

inline float SrgbToLin(uint8_t c) {
  return std::pow(static_cast<float>(c) / 255.0f, 2.2f);
}

inline uint8_t LinToSrgb(float v) {
  v = std::clamp(v, 0.0f, 1.0f);
  return static_cast<uint8_t>(std::lround(std::pow(v, 1.0f / 2.2f) * 255.0f));
}

inline void WrU32(std::vector<uint8_t>& out, uint32_t v) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
}

inline uint32_t RdU32(const uint8_t* p) {
  uint32_t v = 0;
  std::memcpy(&v, p, 4);
  return v;
}

bool TryDecodeSimpleDds(const uint8_t* bytes, size_t size, const std::string& label, RgbaImage& out) {
  if (size < 128u || RdU32(bytes) != kDdsMagic || RdU32(bytes + 4u) != 124u) return false;
  const uint32_t dw_flags = RdU32(bytes + 8u);
  const uint32_t h = RdU32(bytes + 12u);
  const uint32_t w = RdU32(bytes + 16u);
  const uint32_t pitch_or_lin = RdU32(bytes + 20u);
  if (w == 0u || h == 0u || w > 8192u || h > 8192u) return false;
  const uint32_t pf_flags = RdU32(bytes + 80u);
  const uint32_t fourcc = RdU32(bytes + 84u);
  const uint32_t bpp = RdU32(bytes + 88u);
  const uint32_t rmask = RdU32(bytes + 92u);
  const uint32_t gmask = RdU32(bytes + 96u);
  const uint32_t bmask = RdU32(bytes + 100u);
  const uint32_t amask = RdU32(bytes + 104u);
  size_t off = 128u;
  uint32_t dxgi = 0u;
  if (fourcc == kFourCcDx10) {
    if (size < 148u) return false;
    dxgi = RdU32(bytes + 128u);
    off = 148u;
  }
  const size_t min_row = static_cast<size_t>(w) * 4u;
  const size_t row_pitch =
      ((dw_flags & 0x8u /*DDSD_PITCH*/) != 0u && pitch_or_lin >= min_row) ? pitch_or_lin : min_row;
  if (off + row_pitch * static_cast<size_t>(h) > size) return false;
  if (dxgi == kDxgiR8G8B8A8Unorm || dxgi == kDxgiR8G8B8A8UnormSrgb) {
    out.width = w;
    out.height = h;
    out.source_path = label;
    out.pixels.resize(min_row * static_cast<size_t>(h));
    for (uint32_t y = 0; y < h; ++y) {
      std::memcpy(out.pixels.data() + y * min_row, bytes + off + y * row_pitch, min_row);
    }
    return true;
  }
  if (fourcc == 0u && (pf_flags & 0x40u /*DDPF_RGB*/) != 0u && bpp == 32u) {
    const bool is_rgba = (rmask == 0x000000FFu && gmask == 0x0000FF00u && bmask == 0x00FF0000u &&
                          (amask == 0xFF000000u || amask == 0u));
    const bool is_bgra = (rmask == 0x00FF0000u && gmask == 0x0000FF00u && bmask == 0x000000FFu &&
                          (amask == 0xFF000000u || amask == 0u));
    if (!is_rgba && !is_bgra) return false;
    out.width = w;
    out.height = h;
    out.source_path = label;
    out.pixels.resize(min_row * static_cast<size_t>(h));
    for (uint32_t y = 0; y < h; ++y) {
      const uint8_t* sr = bytes + off + y * row_pitch;
      uint8_t* dr = out.pixels.data() + y * min_row;
      for (uint32_t x = 0; x < w; ++x) {
        const uint8_t c0 = sr[x * 4u + 0u];
        const uint8_t c1 = sr[x * 4u + 1u];
        const uint8_t c2 = sr[x * 4u + 2u];
        const uint8_t c3 = (amask == 0u) ? 255u : sr[x * 4u + 3u];
        dr[x * 4u + 0u] = is_bgra ? c2 : c0;
        dr[x * 4u + 1u] = c1;
        dr[x * 4u + 2u] = is_bgra ? c0 : c2;
        dr[x * 4u + 3u] = c3;
      }
    }
    return true;
  }
  return false;
}

RgbaImage Downsample2x(const RgbaImage& src, bool is_srgb, bool is_normal,
                       bool alpha_is_transparency) {
  const uint32_t dw = std::max(1u, src.width / 2u);
  const uint32_t dh = std::max(1u, src.height / 2u);
  RgbaImage dst{};
  dst.width = dw;
  dst.height = dh;
  dst.pixels.resize(static_cast<size_t>(dw) * dh * 4u);

  for (uint32_t y = 0; y < dh; ++y) {
    for (uint32_t x = 0; x < dw; ++x) {
      float acc[4]{};
      float wsum = 0.0f;
      int cnt = 0;
      float unwt_rgb[3]{};
      for (uint32_t dy = 0; dy < 2u; ++dy) {
        for (uint32_t dx = 0; dx < 2u; ++dx) {
          const uint32_t sx = std::min(src.width - 1u, x * 2u + dx);
          const uint32_t sy = std::min(src.height - 1u, y * 2u + dy);
          const uint8_t* p = src.pixels.data() + (static_cast<size_t>(sy) * src.width + sx) * 4u;
          const float a = p[3] / 255.0f;
          if (is_normal) {
            acc[0] += (p[0] / 255.0f) * 2.0f - 1.0f;
            acc[1] += (p[1] / 255.0f) * 2.0f - 1.0f;
            acc[2] += (p[2] / 255.0f) * 2.0f - 1.0f;
            acc[3] += a;
          } else if (is_srgb) {
            const float r = SrgbToLin(p[0]);
            const float g = SrgbToLin(p[1]);
            const float b = SrgbToLin(p[2]);
            unwt_rgb[0] += r;
            unwt_rgb[1] += g;
            unwt_rgb[2] += b;
            const float w = alpha_is_transparency ? a : 1.0f;
            acc[0] += r * w;
            acc[1] += g * w;
            acc[2] += b * w;
            acc[3] += a;
            wsum += w;
          } else {
            const float r = p[0] / 255.0f;
            const float g = p[1] / 255.0f;
            const float b = p[2] / 255.0f;
            unwt_rgb[0] += r;
            unwt_rgb[1] += g;
            unwt_rgb[2] += b;
            const float w = alpha_is_transparency ? a : 1.0f;
            acc[0] += r * w;
            acc[1] += g * w;
            acc[2] += b * w;
            acc[3] += a;
            wsum += w;
          }
          ++cnt;
        }
      }
      uint8_t* o = dst.pixels.data() + (static_cast<size_t>(y) * dw + x) * 4u;
      if (is_normal) {
        const float len = std::sqrt(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);
        const float inv = len > 1e-6f ? (1.0f / len) : 0.0f;
        const float nx = len > 1e-6f ? acc[0] * inv : 0.0f;
        const float ny = len > 1e-6f ? acc[1] * inv : 0.0f;
        const float nz = len > 1e-6f ? acc[2] * inv : 1.0f;
        o[0] = static_cast<uint8_t>(std::clamp<int>(std::lround((nx * 0.5f + 0.5f) * 255.0f), 0, 255));
        o[1] = static_cast<uint8_t>(std::clamp<int>(std::lround((ny * 0.5f + 0.5f) * 255.0f), 0, 255));
        o[2] = static_cast<uint8_t>(std::clamp<int>(std::lround((nz * 0.5f + 0.5f) * 255.0f), 0, 255));
        o[3] = 255u;
      } else if (is_srgb) {
        const float inv_c = 1.0f / static_cast<float>(cnt);
        const bool use_w = alpha_is_transparency && wsum > 1e-6f;
        const float inv_rgb = use_w ? (1.0f / wsum) : inv_c;
        const float* rgb = use_w ? acc : unwt_rgb;
        o[0] = LinToSrgb(rgb[0] * inv_rgb);
        o[1] = LinToSrgb(rgb[1] * inv_rgb);
        o[2] = LinToSrgb(rgb[2] * inv_rgb);
        o[3] = static_cast<uint8_t>(std::clamp<int>(std::lround(acc[3] * inv_c * 255.0f), 0, 255));
      } else {
        const float inv_c = 1.0f / static_cast<float>(cnt);
        const bool use_w = alpha_is_transparency && wsum > 1e-6f;
        const float inv_rgb = use_w ? (1.0f / wsum) : inv_c;
        const float* rgb = use_w ? acc : unwt_rgb;
        for (int c = 0; c < 3; ++c) {
          o[c] = static_cast<uint8_t>(std::clamp<int>(std::lround(rgb[c] * inv_rgb * 255.0f), 0, 255));
        }
        o[3] = static_cast<uint8_t>(std::clamp<int>(std::lround(acc[3] * inv_c * 255.0f), 0, 255));
      }
    }
  }
  return dst;
}

void WriteDdsDx10Header(std::vector<uint8_t>& out, uint32_t w, uint32_t h, uint32_t mips,
                        uint32_t dxgi_fmt, uint32_t top_pitch_or_linear) {
  out.clear();
  out.reserve(148u + top_pitch_or_linear);
  WrU32(out, kDdsMagic);
  WrU32(out, 124u);  // dwSize
  // DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT | DDSD_MIPMAPCOUNT | DDSD_LINEARSIZE
  WrU32(out, 0x1u | 0x2u | 0x4u | 0x1000u | 0x20000u | 0x80000u);
  WrU32(out, h);
  WrU32(out, w);
  WrU32(out, top_pitch_or_linear);
  WrU32(out, 0u);     // dwDepth
  WrU32(out, mips);
  for (int i = 0; i < 11; ++i) WrU32(out, 0u);
  // DDS_PIXELFORMAT (32 bytes)
  WrU32(out, 32u);
  WrU32(out, 0x4u);   // DDPF_FOURCC
  WrU32(out, kFourCcDx10);
  WrU32(out, 0u); WrU32(out, 0u); WrU32(out, 0u); WrU32(out, 0u); WrU32(out, 0u);
  // dwCaps 1..4 + dwReserved2
  WrU32(out, 0x1000u | (mips > 1u ? 0x400008u : 0u));
  WrU32(out, 0u); WrU32(out, 0u); WrU32(out, 0u); WrU32(out, 0u);
  // DDS_HEADER_DXT10 (20 bytes)
  WrU32(out, dxgi_fmt);
  WrU32(out, 3u);     // D3D10_RESOURCE_DIMENSION_TEXTURE2D
  WrU32(out, 0u);
  WrU32(out, 1u);     // arraySize
  WrU32(out, 0u);
}

void ExtractBlock4x4(const RgbaImage& img, uint32_t bx, uint32_t by, uint8_t block[64]) {
  for (uint32_t py = 0; py < 4u; ++py) {
    const uint32_t sy = std::min(img.height - 1u, by * 4u + py);
    for (uint32_t px = 0; px < 4u; ++px) {
      const uint32_t sx = std::min(img.width - 1u, bx * 4u + px);
      const uint8_t* src = img.pixels.data() + (static_cast<size_t>(sy) * img.width + sx) * 4u;
      std::memcpy(block + (py * 4u + px) * 4u, src, 4u);
    }
  }
}

}  // namespace

void InitTextureEncoders() {
  std::call_once(g_enc_init_flag, []() {
    bc7enc_compress_block_init();
    rgbcx::init(rgbcx::bc1_approx_mode::cBC1Ideal);
  });
}

bool LoadImageRgbaFromMemory(const uint8_t* data, size_t size, const std::string& label,
                             RgbaImage& out, std::string& err) {
  if (!data || size == 0u) {
    err = "empty image buffer: " + label;
    return false;
  }
  if (TryDecodeSimpleDds(data, size, label, out)) return true;
  int w = 0, h = 0, comp = 0;
  stbi_uc* px = stbi_load_from_memory(data, static_cast<int>(size), &w, &h, &comp, 4);
  if (!px || w <= 0 || h <= 0) {
    err = std::string("failed decoding image '") + label + "': " +
          (stbi_failure_reason() ? stbi_failure_reason() : "unsupported format");
    return false;
  }
  out.width = static_cast<uint32_t>(w);
  out.height = static_cast<uint32_t>(h);
  out.source_path = label;
  out.pixels.assign(px, px + static_cast<size_t>(w) * h * 4u);
  stbi_image_free(px);
  return true;
}

bool LoadImageRgba(const std::string& path, RgbaImage& out, std::string& err) {
#ifdef _WIN32
  std::filesystem::path fspath;
  if (!path.empty()) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (n > 1) {
      std::wstring w(static_cast<size_t>(n - 1), L'\0');
      MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, w.data(), n);
      fspath = std::filesystem::path(std::move(w));
    }
  }
  if (fspath.empty()) {
    err = "cannot open image: " + path;
    return false;
  }
  std::ifstream ifs(fspath, std::ios::binary | std::ios::ate);
#else
  std::ifstream ifs(path, std::ios::binary | std::ios::ate);
#endif
  if (!ifs.is_open()) {
    err = "cannot open image: " + path;
    return false;
  }
  const auto sz = ifs.tellg();
  if (sz <= 0) {
    err = "empty image file: " + path;
    return false;
  }
  constexpr uint64_t kMaxImageFileBytes = 256ull * 1024ull * 1024ull;
  if (static_cast<uint64_t>(sz) > kMaxImageFileBytes) {
    err = "image file too large (>256 MB): " + path;
    return false;
  }
  std::vector<uint8_t> raw(static_cast<size_t>(sz));
  ifs.seekg(0, std::ios::beg);
  if (!ifs.read(reinterpret_cast<char*>(raw.data()), sz)) {
    err = "failed reading image file: " + path;
    return false;
  }
  return LoadImageRgbaFromMemory(raw.data(), raw.size(), path, out, err);
}

bool ApplyAlphaIsTransparency(RgbaImage& img, bool is_srgb, bool is_normal) {
  const uint32_t w = img.width;
  const uint32_t h = img.height;
  const size_t total = static_cast<size_t>(w) * h;
  if (w == 0u || h == 0u || img.pixels.size() < total * 4u) return false;

  bool any_opaque = false;
  bool any_zero = false;
  for (size_t i = 0; i < total; ++i) {
    if (img.pixels[i * 4u + 3u] > 0u) any_opaque = true;
    else any_zero = true;
    if (any_opaque && any_zero) break;
  }
  if (!any_opaque || !any_zero) return false;

  std::vector<uint8_t> filled(total, 0u);
  std::vector<uint8_t> queued(total, 0u);
  for (size_t i = 0; i < total; ++i) {
    if (img.pixels[i * 4u + 3u] > 0u) filled[i] = 1u;
  }

  auto try_queue = [&](uint32_t x, uint32_t y, std::vector<size_t>& dst_q) {
    const size_t idx = static_cast<size_t>(y) * w + x;
    if (!filled[idx] && !queued[idx]) {
      queued[idx] = 1u;
      dst_q.push_back(idx);
    }
  };

  std::vector<size_t> frontier;
  for (uint32_t y = 0; y < h; ++y) {
    const uint32_t y0 = (y > 0u) ? (y - 1u) : 0u;
    const uint32_t y1 = std::min(h - 1u, y + 1u);
    for (uint32_t x = 0; x < w; ++x) {
      const size_t idx = static_cast<size_t>(y) * w + x;
      if (filled[idx]) continue;
      const uint32_t x0 = (x > 0u) ? (x - 1u) : 0u;
      const uint32_t x1 = std::min(w - 1u, x + 1u);
      bool touches = false;
      for (uint32_t ny = y0; ny <= y1 && !touches; ++ny) {
        for (uint32_t nx = x0; nx <= x1; ++nx) {
          if (filled[static_cast<size_t>(ny) * w + nx]) {
            touches = true;
            break;
          }
        }
      }
      if (touches) {
        queued[idx] = 1u;
        frontier.push_back(idx);
      }
    }
  }

  bool modified = false;
  constexpr int kMaxDilationPasses = 8;
  std::vector<uint8_t> new_rgb;
  std::vector<size_t> next_frontier;
  for (int pass = 0; pass < kMaxDilationPasses && !frontier.empty(); ++pass) {
    new_rgb.resize(frontier.size() * 3u);
    next_frontier.clear();
    for (size_t fi = 0; fi < frontier.size(); ++fi) {
      const size_t idx = frontier[fi];
      const uint32_t x = static_cast<uint32_t>(idx % w);
      const uint32_t y = static_cast<uint32_t>(idx / w);
      const uint32_t x0 = (x > 0u) ? (x - 1u) : 0u;
      const uint32_t x1 = std::min(w - 1u, x + 1u);
      const uint32_t y0 = (y > 0u) ? (y - 1u) : 0u;
      const uint32_t y1 = std::min(h - 1u, y + 1u);
      float acc[3]{};
      int cnt = 0;
      for (uint32_t ny = y0; ny <= y1; ++ny) {
        for (uint32_t nx = x0; nx <= x1; ++nx) {
          const size_t nidx = static_cast<size_t>(ny) * w + nx;
          if (!filled[nidx]) continue;
          const uint8_t* p = img.pixels.data() + nidx * 4u;
          if (is_normal) {
            acc[0] += (p[0] / 255.0f) * 2.0f - 1.0f;
            acc[1] += (p[1] / 255.0f) * 2.0f - 1.0f;
            acc[2] += (p[2] / 255.0f) * 2.0f - 1.0f;
          } else if (is_srgb) {
            acc[0] += SrgbToLin(p[0]);
            acc[1] += SrgbToLin(p[1]);
            acc[2] += SrgbToLin(p[2]);
          } else {
            acc[0] += p[0] / 255.0f;
            acc[1] += p[1] / 255.0f;
            acc[2] += p[2] / 255.0f;
          }
          ++cnt;
        }
      }
      if (cnt > 0) {
        if (is_normal) {
          const float len = std::sqrt(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);
          const float inv = len > 1e-6f ? (1.0f / len) : 0.0f;
          const float nx = len > 1e-6f ? acc[0] * inv : 0.0f;
          const float ny = len > 1e-6f ? acc[1] * inv : 0.0f;
          const float nz = len > 1e-6f ? acc[2] * inv : 1.0f;
          new_rgb[fi * 3u + 0u] = static_cast<uint8_t>(std::clamp<int>(std::lround((nx * 0.5f + 0.5f) * 255.0f), 0, 255));
          new_rgb[fi * 3u + 1u] = static_cast<uint8_t>(std::clamp<int>(std::lround((ny * 0.5f + 0.5f) * 255.0f), 0, 255));
          new_rgb[fi * 3u + 2u] = static_cast<uint8_t>(std::clamp<int>(std::lround((nz * 0.5f + 0.5f) * 255.0f), 0, 255));
        } else if (is_srgb) {
          const float inv = 1.0f / static_cast<float>(cnt);
          new_rgb[fi * 3u + 0u] = LinToSrgb(acc[0] * inv);
          new_rgb[fi * 3u + 1u] = LinToSrgb(acc[1] * inv);
          new_rgb[fi * 3u + 2u] = LinToSrgb(acc[2] * inv);
        } else {
          const float inv = 1.0f / static_cast<float>(cnt);
          for (int c = 0; c < 3; ++c) {
            new_rgb[fi * 3u + c] = static_cast<uint8_t>(std::clamp<int>(std::lround(acc[c] * inv * 255.0f), 0, 255));
          }
        }
      }
    }
    for (size_t fi = 0; fi < frontier.size(); ++fi) {
      const size_t idx = frontier[fi];
      uint8_t* o = img.pixels.data() + idx * 4u;
      o[0] = new_rgb[fi * 3u + 0u];
      o[1] = new_rgb[fi * 3u + 1u];
      o[2] = new_rgb[fi * 3u + 2u];
      filled[idx] = 1u;
      modified = true;
    }
    if (pass + 1 < kMaxDilationPasses) {
      for (size_t idx : frontier) {
        const uint32_t x = static_cast<uint32_t>(idx % w);
        const uint32_t y = static_cast<uint32_t>(idx / w);
        const uint32_t x0 = (x > 0u) ? (x - 1u) : 0u;
        const uint32_t x1 = std::min(w - 1u, x + 1u);
        const uint32_t y0 = (y > 0u) ? (y - 1u) : 0u;
        const uint32_t y1 = std::min(h - 1u, y + 1u);
        for (uint32_t ny = y0; ny <= y1; ++ny) {
          for (uint32_t nx = x0; nx <= x1; ++nx) {
            try_queue(nx, ny, next_frontier);
          }
        }
      }
    }
    frontier.swap(next_frontier);
  }
  return modified;
}

RgbaImage ResizeImage(const RgbaImage& src, uint32_t dst_w, uint32_t dst_h, bool is_srgb,
                      bool is_normal, bool alpha_is_transparency) {
  dst_w = std::max(1u, dst_w);
  dst_h = std::max(1u, dst_h);
  if (src.width == dst_w && src.height == dst_h) return src;

  RgbaImage dst{};
  dst.width = dst_w;
  dst.height = dst_h;
  dst.source_path = src.source_path;
  dst.pixels.resize(static_cast<size_t>(dst_w) * dst_h * 4u);

  const float sx_scale = static_cast<float>(src.width) / static_cast<float>(dst_w);
  const float sy_scale = static_cast<float>(src.height) / static_cast<float>(dst_h);
  for (uint32_t y = 0; y < dst_h; ++y) {
    const float fy = (static_cast<float>(y) + 0.5f) * sy_scale - 0.5f;
    const int y0 = std::clamp(static_cast<int>(std::floor(fy)), 0, static_cast<int>(src.height - 1));
    const int y1 = std::min(y0 + 1, static_cast<int>(src.height - 1));
    const float ty = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
    for (uint32_t x = 0; x < dst_w; ++x) {
      const float fx = (static_cast<float>(x) + 0.5f) * sx_scale - 0.5f;
      const int x0 = std::clamp(static_cast<int>(std::floor(fx)), 0, static_cast<int>(src.width - 1));
      const int x1 = std::min(x0 + 1, static_cast<int>(src.width - 1));
      const float tx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);

      const uint8_t* p00 = src.pixels.data() + (static_cast<size_t>(y0) * src.width + x0) * 4u;
      const uint8_t* p10 = src.pixels.data() + (static_cast<size_t>(y0) * src.width + x1) * 4u;
      const uint8_t* p01 = src.pixels.data() + (static_cast<size_t>(y1) * src.width + x0) * 4u;
      const uint8_t* p11 = src.pixels.data() + (static_cast<size_t>(y1) * src.width + x1) * 4u;
      const uint8_t* ps[4] = {p00, p10, p01, p11};
      const float bw[4] = {(1.0f - tx) * (1.0f - ty), tx * (1.0f - ty),
                           (1.0f - tx) * ty, tx * ty};

      float v[4]{};
      const bool weight_rgb = alpha_is_transparency && !is_normal;
      float w_rgb_sum = 0.0f;
      float unwt_rgb[3]{};
      for (int i = 0; i < 4; ++i) {
        const float a = ps[i][3] / 255.0f;
        const float w = bw[i];
        const float w_rgb = weight_rgb ? (w * a) : w;
        w_rgb_sum += w_rgb;
        v[3] += w * a;
        for (int c = 0; c < 3; ++c) {
          const float sv = (is_srgb) ? SrgbToLin(ps[i][c]) : (ps[i][c] / 255.0f);
          unwt_rgb[c] += w * sv;
          v[c] += w_rgb * sv;
        }
      }
      if (weight_rgb) {
        if (w_rgb_sum > 1e-6f) {
          for (int c = 0; c < 3; ++c) v[c] /= w_rgb_sum;
        } else {
          for (int c = 0; c < 3; ++c) v[c] = unwt_rgb[c];
        }
      }
      uint8_t* o = dst.pixels.data() + (static_cast<size_t>(y) * dst_w + x) * 4u;
      if (is_normal) {
        float nx = v[0] * 2.0f - 1.0f;
        float ny = v[1] * 2.0f - 1.0f;
        float nz = v[2] * 2.0f - 1.0f;
        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len > 1e-6f) { nx /= len; ny /= len; nz /= len; }
        else { nx = 0.0f; ny = 0.0f; nz = 1.0f; }
        o[0] = static_cast<uint8_t>(std::clamp<int>(std::lround((nx * 0.5f + 0.5f) * 255.0f), 0, 255));
        o[1] = static_cast<uint8_t>(std::clamp<int>(std::lround((ny * 0.5f + 0.5f) * 255.0f), 0, 255));
        o[2] = static_cast<uint8_t>(std::clamp<int>(std::lround((nz * 0.5f + 0.5f) * 255.0f), 0, 255));
        o[3] = 255u;
      } else if (is_srgb) {
        o[0] = LinToSrgb(v[0]);
        o[1] = LinToSrgb(v[1]);
        o[2] = LinToSrgb(v[2]);
        o[3] = static_cast<uint8_t>(std::clamp<int>(std::lround(v[3] * 255.0f), 0, 255));
      } else {
        for (int c = 0; c < 4; ++c) {
          o[c] = static_cast<uint8_t>(std::clamp<int>(std::lround(v[c] * 255.0f), 0, 255));
        }
      }
    }
  }
  return dst;
}

bool HasAlphaZeroAndOpaque(const RgbaImage& img) {
  const size_t total = static_cast<size_t>(img.width) * img.height;
  if (img.width == 0u || img.height == 0u || img.pixels.size() < total * 4u) return false;
  bool any_opaque = false;
  bool any_zero = false;
  for (size_t i = 0; i < total; ++i) {
    if (img.pixels[i * 4u + 3u] > 0u) any_opaque = true;
    else any_zero = true;
    if (any_opaque && any_zero) return true;
  }
  return false;
}

bool EncodeRgbaToDdsDx10(const RgbaImage& src, TexUsage usage, uint32_t max_dim,
                         TexQuality quality, bool flip_normal_y, EncodedDds& out,
                         std::string& err, bool alpha_is_transparency, bool invert_alpha) {
  if (src.width == 0u || src.height == 0u || src.pixels.size() < static_cast<size_t>(src.width) * src.height * 4u) {
    err = "invalid source image";
    return false;
  }
  InitTextureEncoders();

  const bool is_srgb = (usage == TexUsage::kAlbedo || usage == TexUsage::kEmissive);
  const bool is_normal = (usage == TexUsage::kNormal);

  RgbaImage working{};
  const RgbaImage* use_src = &src;
  const bool need_dilate = alpha_is_transparency && (invert_alpha || HasAlphaZeroAndOpaque(src));
  if (invert_alpha || need_dilate) {
    working = src;
    if (invert_alpha) {
      for (size_t i = 3u; i < working.pixels.size(); i += 4u) {
        working.pixels[i] = static_cast<uint8_t>(255u - working.pixels[i]);
      }
    }
    if (alpha_is_transparency) {
      ApplyAlphaIsTransparency(working, is_srgb, is_normal);
    }
    use_src = &working;
  }

  // Clamp longest edge to max_dim preserving aspect ratio (minimum 4x4 for BCn friendliness).
  uint32_t tw = use_src->width;
  uint32_t th = use_src->height;
  const uint32_t longest = std::max(tw, th);
  if (max_dim > 0u && longest > max_dim) {
    const float sc = static_cast<float>(max_dim) / static_cast<float>(longest);
    tw = std::max(4u, static_cast<uint32_t>(std::lround(tw * sc)));
    th = std::max(4u, static_cast<uint32_t>(std::lround(th * sc)));
  }
  // Ensure multiples of 4 for clean BCn blocks.
  tw = std::max(4u, (tw + 3u) & ~3u);
  th = std::max(4u, (th + 3u) & ~3u);

  // Chain 2x box downsamples when shrinking >2x so fine cutout/detail pixels aren't skipped.
  RgbaImage staged{};
  const RgbaImage* resize_src = use_src;
  while (resize_src->width / 2u >= tw && resize_src->height / 2u >= th) {
    staged = Downsample2x(*resize_src, is_srgb, is_normal, alpha_is_transparency);
    resize_src = &staged;
  }
  RgbaImage base = ResizeImage(*resize_src, tw, th, is_srgb, is_normal, alpha_is_transparency);
  if (is_normal && flip_normal_y) {
    for (size_t i = 0; i < base.pixels.size(); i += 4u) {
      base.pixels[i + 1u] = static_cast<uint8_t>(255u - base.pixels[i + 1u]);
    }
  }

  std::vector<RgbaImage> mips;
  mips.push_back(std::move(base));
  while (mips.back().width > 1u || mips.back().height > 1u) {
    mips.push_back(Downsample2x(mips.back(), is_srgb, is_normal, alpha_is_transparency));
  }

  uint32_t dxgi_fmt = kDxgiBc7UnormSrgb;
  uint32_t block_bytes = 16u;
  if (usage == TexUsage::kNormal) {
    dxgi_fmt = kDxgiBc5Unorm;
    block_bytes = 16u;
  } else if (usage == TexUsage::kMask) {
    dxgi_fmt = kDxgiBc4Unorm;
    block_bytes = 8u;
  } else {
    dxgi_fmt = kDxgiBc7UnormSrgb;
    block_bytes = 16u;
  }

  const uint32_t top_bw = std::max(1u, (tw + 3u) / 4u);
  const uint32_t top_bh = std::max(1u, (th + 3u) / 4u);
  WriteDdsDx10Header(out.bytes, tw, th, static_cast<uint32_t>(mips.size()), dxgi_fmt,
                     top_bw * top_bh * block_bytes);

  bc7enc_compress_block_params bc7p{};
  bc7enc_compress_block_params_init(&bc7p);
  if (is_srgb) {
    bc7enc_compress_block_params_init_perceptual_weights(&bc7p);
  } else {
    bc7enc_compress_block_params_init_linear_weights(&bc7p);
  }
  if (quality == TexQuality::kFast) {
    bc7p.m_max_partitions_mode = 0;
    bc7p.m_uber_level = 0;
    bc7p.m_try_least_squares = BC7ENC_FALSE;
  } else if (quality == TexQuality::kBalanced) {
    bc7p.m_max_partitions_mode = 16;
    bc7p.m_uber_level = 0;
  } else {
    bc7p.m_max_partitions_mode = BC7ENC_MAX_PARTITIONS1;
    bc7p.m_uber_level = 1;
  }

  for (const auto& mip : mips) {
    const uint32_t bw = std::max(1u, (mip.width + 3u) / 4u);
    const uint32_t bh = std::max(1u, (mip.height + 3u) / 4u);
    const size_t base_off = out.bytes.size();
    out.bytes.resize(base_off + static_cast<size_t>(bw) * bh * block_bytes);
    uint8_t* dst = out.bytes.data() + base_off;
    uint8_t block[64]{};
    for (uint32_t by = 0; by < bh; ++by) {
      for (uint32_t bx = 0; bx < bw; ++bx) {
        ExtractBlock4x4(mip, bx, by, block);
        uint8_t* out_blk = dst + (static_cast<size_t>(by) * bw + bx) * block_bytes;
        if (dxgi_fmt == kDxgiBc4Unorm) {
          rgbcx::encode_bc4(out_blk, block, 4u);
        } else if (dxgi_fmt == kDxgiBc5Unorm) {
          rgbcx::encode_bc5(out_blk, block, 0u, 1u, 4u);
        } else {
          bc7enc_compress_block(out_blk, block, &bc7p);
        }
      }
    }
  }

  out.width = tw;
  out.height = th;
  out.mip_count = static_cast<uint32_t>(mips.size());
  out.dxgi_format = dxgi_fmt;
  return true;
}

}  // namespace agent_builder
