#include "agent_project.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <unordered_map>
#include <unordered_set>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>

#include <nlohmann/json.hpp>

#include "miniz.h"

namespace agent_builder {

namespace {

namespace fs = std::filesystem;

constexpr uint32_t kMagicCd2m = 0x4D324443u;  // "CD2M"
constexpr uint32_t kMagicCd2b = 0x42324443u;  // "CD2B"

inline void WrU16(std::vector<uint8_t>& v, uint16_t x) {
  v.push_back(static_cast<uint8_t>(x & 0xFFu));
  v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
}

inline void WrU32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFFu));
}

inline void WrU64(std::vector<uint8_t>& v, uint64_t x) {
  for (int i = 0; i < 8; ++i) v.push_back(static_cast<uint8_t>((x >> (i * 8)) & 0xFFu));
}

inline void WrF32(std::vector<uint8_t>& v, float f) {
  uint32_t u = 0;
  std::memcpy(&u, &f, 4);
  WrU32(v, u);
}

inline void Align16(std::vector<uint8_t>& v) {
  while ((v.size() & 15u) != 0u) v.push_back(0u);
}

std::string PathToUtf8(const fs::path& p) {
  const std::wstring& w = p.native();
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(n > 0 ? n - 1 : 0, '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
  return out;
}

fs::path Utf8ToPath(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring out(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
  return fs::path(std::move(out));
}

std::string ToLowerAsciiStr(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string MakeUniquePathKey(const std::string& prefix, const std::string& stem,
                              const std::string& ext,
                              std::unordered_set<std::string>& used_lower) {
  std::string trimmed = stem.size() > 140u ? stem.substr(0, 140u) : stem;
  std::string candidate = prefix + trimmed + ext;
  std::string low = ToLowerAsciiStr(candidate);
  if (used_lower.insert(low).second) return candidate;
  for (uint32_t n = 2u; n < 10000u; ++n) {
    const std::string suf = "_" + std::to_string(n);
    std::string base = trimmed.size() + suf.size() > 140u
                           ? trimmed.substr(0, 140u - suf.size())
                           : trimmed;
    candidate = prefix + base + suf + ext;
    low = ToLowerAsciiStr(candidate);
    if (used_lower.insert(low).second) return candidate;
  }
  return prefix + "item_" + std::to_string(used_lower.size()) + ext;
}

std::string MakeSafeId(const std::string& raw, const std::string& fallback) {
  std::string out;
  for (unsigned char c : raw) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
      out.push_back(static_cast<char>(std::tolower(c)));
    } else if (c == ' ' || c == '-' || c == '.') {
      if (!out.empty() && out.back() != '_') out.push_back('_');
    }
  }
  while (!out.empty() && out.back() == '_') out.pop_back();
  return out.empty() ? fallback : out;
}

RgbaImage MakeSolidRgba(const float rgba[4]) {
  RgbaImage img{};
  img.width = 4u;
  img.height = 4u;
  img.pixels.resize(4u * 4u * 4u);
  const uint8_t r = static_cast<uint8_t>(std::clamp<int>(std::lround(rgba[0] * 255.0f), 0, 255));
  const uint8_t g = static_cast<uint8_t>(std::clamp<int>(std::lround(rgba[1] * 255.0f), 0, 255));
  const uint8_t b = static_cast<uint8_t>(std::clamp<int>(std::lround(rgba[2] * 255.0f), 0, 255));
  const uint8_t a = static_cast<uint8_t>(std::clamp<int>(std::lround(rgba[3] * 255.0f), 0, 255));
  for (size_t i = 0; i < img.pixels.size(); i += 4u) {
    img.pixels[i + 0] = r;
    img.pixels[i + 1] = g;
    img.pixels[i + 2] = b;
    img.pixels[i + 3] = a;
  }
  return img;
}

void TryLoadRefTexture(const ImportedTextureRef& ref, RgbaImage& out_img, std::string& out_path) {
  if (ref.has_embedded && !ref.embedded_image.pixels.empty()) {
    out_img = ref.embedded_image;
    out_path = "[embedded] " + ref.path;
    return;
  }
  if (!ref.path.empty()) {
    std::string err;
    RgbaImage img{};
    if (LoadImageRgba(ref.path, img, err)) {
      out_img = std::move(img);
      out_path = ref.path;
    } else {
      out_path = ref.path;
    }
  }
}

constexpr uint16_t kCd2mFlagU16Indices = 1u << 1;
constexpr uint16_t kCd2mFlagU8BoneIndices = 1u << 2;
constexpr uint16_t kCd2mFlagRecomputeTangents = 1u << 3;
constexpr uint16_t kCd2mFlagDeltaIndices = 1u << 4;
constexpr uint16_t kCd2mFlagUvQ16 = 1u << 5;

void OctEncodeNormal(const float n_in[3], int16_t out[2]) {
  float nx = n_in[0];
  float ny = n_in[1];
  float nz = n_in[2];
  const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
  if (!std::isfinite(len) || len < 1e-6f) {
    nx = 0.0f;
    ny = 1.0f;
    nz = 0.0f;
  } else {
    nx /= len;
    ny /= len;
    nz /= len;
  }
  const float l1 = std::fabs(nx) + std::fabs(ny) + std::fabs(nz);
  float ox = nx / l1;
  float oy = ny / l1;
  if (nz < 0.0f) {
    const float px = ox;
    const float py = oy;
    ox = (1.0f - std::fabs(py)) * (px >= 0.0f ? 1.0f : -1.0f);
    oy = (1.0f - std::fabs(px)) * (py >= 0.0f ? 1.0f : -1.0f);
  }
  out[0] = static_cast<int16_t>(std::clamp<long>(std::lround(ox * 32767.0f), -32767, 32767));
  out[1] = static_cast<int16_t>(std::clamp<long>(std::lround(oy * 32767.0f), -32767, 32767));
}

std::vector<uint8_t> BuildCd2mBytes(const ImportedMesh& raw_mesh, const BakedMeshCache& baked,
                                    uint32_t total_bone_count,
                                    const std::unordered_map<int32_t, uint32_t>* mat_remap,
                                    uint32_t& out_crc32) {
  const uint32_t vcount = static_cast<uint32_t>(baked.verts.size());
  const uint32_t icount = static_cast<uint32_t>(raw_mesh.indices.size());
  const uint32_t scount = static_cast<uint32_t>(raw_mesh.submeshes.size());
  const uint32_t eff_bcount = std::max<uint32_t>(kChamp1BoneCount, total_bone_count);

  const bool u16_idx = (vcount <= 65535u);
  bool u8_bones = (eff_bcount <= 256u);
  float uv_min[2] = {1e30f, 1e30f};
  float uv_max[2] = {-1e30f, -1e30f};
  bool uv_finite = true;
  for (const auto& v : baked.verts) {
    if (u8_bones) {
      for (int j = 0; j < 4; ++j) {
        if (v.bone_indices[j] >= 256u) {
          u8_bones = false;
          break;
        }
      }
    }
    for (int k = 0; k < 2; ++k) {
      if (!std::isfinite(v.uv0[k])) {
        uv_finite = false;
      } else {
        uv_min[k] = std::min(uv_min[k], v.uv0[k]);
        uv_max[k] = std::max(uv_max[k], v.uv0[k]);
      }
    }
  }
  const float uv_span_u = uv_finite ? (uv_max[0] - uv_min[0]) : 999.0f;
  const float uv_span_v = uv_finite ? (uv_max[1] - uv_min[1]) : 999.0f;
  const bool uv_q16 = uv_finite && uv_span_u >= 0.0f && uv_span_v >= 0.0f &&
                      uv_span_u <= 2.0f && uv_span_v <= 2.0f;

  uint16_t flags = kCd2mFlagRecomputeTangents | kCd2mFlagDeltaIndices;
  if (u16_idx) flags |= kCd2mFlagU16Indices;
  if (u8_bones) flags |= kCd2mFlagU8BoneIndices;
  if (uv_q16) flags |= kCd2mFlagUvQ16;

  // Build SoA byte-plane vertex payload (lossless resolution, sub-0.02 mm pos, ~0.003 deg norm).
  const size_t n = baked.verts.size();
  const size_t vb_bytes = (uv_q16 ? 16u : 0u) +
                          n * (6u + 4u + (uv_q16 ? 4u : 8u) + (u8_bones ? 4u : 8u) + 4u);
  std::vector<uint8_t> vb(vb_bytes, 0u);
  size_t cursor = 0u;
  if (uv_q16) {
    std::memcpy(vb.data() + 0, &uv_min[0], 4);
    std::memcpy(vb.data() + 4, &uv_min[1], 4);
    std::memcpy(vb.data() + 8, &uv_max[0], 4);
    std::memcpy(vb.data() + 12, &uv_max[1], 4);
    cursor = 16u;
  }

  float pos_span[3]{};
  for (int k = 0; k < 3; ++k) pos_span[k] = baked.bbox_max[k] - baked.bbox_min[k];

  uint8_t* px0 = vb.data() + cursor;
  uint8_t* px1 = px0 + n;
  uint8_t* py0 = px1 + n;
  uint8_t* py1 = py0 + n;
  uint8_t* pz0 = py1 + n;
  uint8_t* pz1 = pz0 + n;
  cursor += n * 6u;

  uint8_t* nx0 = vb.data() + cursor;
  uint8_t* nx1 = nx0 + n;
  uint8_t* ny0 = nx1 + n;
  uint8_t* ny1 = ny0 + n;
  cursor += n * 4u;

  uint8_t* uv_base = vb.data() + cursor;
  cursor += n * (uv_q16 ? 4u : 8u);

  uint8_t* bi_base = vb.data() + cursor;
  cursor += n * (u8_bones ? 4u : 8u);

  uint8_t* bw_base = vb.data() + cursor;
  cursor += n * 4u;

  for (size_t i = 0; i < n; ++i) {
    const auto& v = baked.verts[i];
    uint16_t qp[3]{};
    for (int k = 0; k < 3; ++k) {
      if (std::isfinite(v.pos[k]) && pos_span[k] > 1e-8f) {
        const float t = std::clamp((v.pos[k] - baked.bbox_min[k]) / pos_span[k], 0.0f, 1.0f);
        qp[k] = static_cast<uint16_t>(std::clamp<long>(std::lround(t * 65535.0f), 0, 65535));
      }
    }
    px0[i] = static_cast<uint8_t>(qp[0] & 0xFFu);
    px1[i] = static_cast<uint8_t>((qp[0] >> 8) & 0xFFu);
    py0[i] = static_cast<uint8_t>(qp[1] & 0xFFu);
    py1[i] = static_cast<uint8_t>((qp[1] >> 8) & 0xFFu);
    pz0[i] = static_cast<uint8_t>(qp[2] & 0xFFu);
    pz1[i] = static_cast<uint8_t>((qp[2] >> 8) & 0xFFu);

    int16_t oct[2]{};
    OctEncodeNormal(v.norm, oct);
    const uint16_t ox = static_cast<uint16_t>(oct[0]);
    const uint16_t oy = static_cast<uint16_t>(oct[1]);
    nx0[i] = static_cast<uint8_t>(ox & 0xFFu);
    nx1[i] = static_cast<uint8_t>((ox >> 8) & 0xFFu);
    ny0[i] = static_cast<uint8_t>(oy & 0xFFu);
    ny1[i] = static_cast<uint8_t>((oy >> 8) & 0xFFu);

    if (uv_q16) {
      const float tu = (uv_span_u > 1e-8f)
                           ? std::clamp((v.uv0[0] - uv_min[0]) / uv_span_u, 0.0f, 1.0f)
                           : 0.0f;
      const float tv = (uv_span_v > 1e-8f)
                           ? std::clamp((v.uv0[1] - uv_min[1]) / uv_span_v, 0.0f, 1.0f)
                           : 0.0f;
      const uint16_t qu = static_cast<uint16_t>(std::clamp<long>(std::lround(tu * 65535.0f), 0, 65535));
      const uint16_t qv = static_cast<uint16_t>(std::clamp<long>(std::lround(tv * 65535.0f), 0, 65535));
      uv_base[0 * n + i] = static_cast<uint8_t>(qu & 0xFFu);
      uv_base[1 * n + i] = static_cast<uint8_t>((qu >> 8) & 0xFFu);
      uv_base[2 * n + i] = static_cast<uint8_t>(qv & 0xFFu);
      uv_base[3 * n + i] = static_cast<uint8_t>((qv >> 8) & 0xFFu);
    } else {
      uint32_t ub[2]{};
      std::memcpy(&ub[0], &v.uv0[0], 4);
      std::memcpy(&ub[1], &v.uv0[1], 4);
      for (int k = 0; k < 4; ++k) {
        uv_base[static_cast<size_t>(k) * n + i] = static_cast<uint8_t>((ub[0] >> (k * 8)) & 0xFFu);
        uv_base[static_cast<size_t>(k + 4) * n + i] =
            static_cast<uint8_t>((ub[1] >> (k * 8)) & 0xFFu);
      }
    }

    if (u8_bones) {
      for (int j = 0; j < 4; ++j) {
        bi_base[static_cast<size_t>(j) * n + i] = static_cast<uint8_t>(v.bone_indices[j] & 0xFFu);
      }
    } else {
      for (int j = 0; j < 4; ++j) {
        bi_base[static_cast<size_t>(j * 2 + 0) * n + i] =
            static_cast<uint8_t>(v.bone_indices[j] & 0xFFu);
        bi_base[static_cast<size_t>(j * 2 + 1) * n + i] =
            static_cast<uint8_t>((v.bone_indices[j] >> 8) & 0xFFu);
      }
    }

    for (int j = 0; j < 4; ++j) {
      bw_base[static_cast<size_t>(j) * n + i] = v.bone_weights[j];
    }
  }

  // Build zigzag-delta, byte-plane transposed index buffer.
  const size_t idx_width = u16_idx ? 2u : 4u;
  const size_t ib_bytes = static_cast<size_t>(icount) * idx_width;
  std::vector<uint8_t> ib(ib_bytes, 0u);
  if (u16_idx) {
    uint16_t prev = 0u;
    for (size_t i = 0; i < icount; ++i) {
      const uint16_t cur = static_cast<uint16_t>(raw_mesh.indices[i]);
      const uint16_t u = static_cast<uint16_t>(cur - prev);
      prev = cur;
      const uint16_t zz = static_cast<uint16_t>((u << 1) ^ static_cast<uint16_t>(0u - (u >> 15)));
      ib[i] = static_cast<uint8_t>(zz & 0xFFu);
      ib[icount + i] = static_cast<uint8_t>((zz >> 8) & 0xFFu);
    }
  } else {
    uint32_t prev = 0u;
    for (size_t i = 0; i < icount; ++i) {
      const uint32_t cur = raw_mesh.indices[i];
      const uint32_t u = cur - prev;
      prev = cur;
      const uint32_t zz = (u << 1) ^ (0u - (u >> 31));
      for (size_t b = 0; b < 4u; ++b) {
        ib[b * icount + i] = static_cast<uint8_t>((zz >> (b * 8)) & 0xFFu);
      }
    }
  }

  const uint32_t vb_off = 80u;
  const uint32_t ib_off = (vb_off + static_cast<uint32_t>(vb_bytes) + 15u) & ~15u;
  const uint32_t sm_off = (ib_off + static_cast<uint32_t>(ib_bytes) + 15u) & ~15u;

  mz_ulong crc = mz_crc32(MZ_CRC32_INIT, vb.data(), vb.size());
  crc = mz_crc32(crc, ib.data(), ib.size());
  out_crc32 = static_cast<uint32_t>(crc);

  std::vector<uint8_t> out;
  out.reserve(sm_off + scount * 48u);
  WrU32(out, kMagicCd2m);
  WrU16(out, 2u);     // version 2 (compact SoA)
  WrU16(out, flags);
  WrU32(out, vcount);
  WrU32(out, static_cast<uint32_t>(vb_bytes));
  WrU32(out, icount);
  WrU32(out, scount);
  WrU32(out, eff_bcount);
  WrU32(out, vb_off);
  WrU32(out, ib_off);
  WrU32(out, sm_off);
  WrU32(out, static_cast<uint32_t>(ib_bytes));
  WrU32(out, out_crc32);
  for (int i = 0; i < 3; ++i) WrF32(out, baked.bbox_min[i]);
  for (int i = 0; i < 3; ++i) WrF32(out, baked.bbox_max[i]);
  WrU64(out, 0ull);  // reserved0

  out.insert(out.end(), vb.begin(), vb.end());
  Align16(out);
  out.insert(out.end(), ib.begin(), ib.end());
  Align16(out);

  for (size_t i = 0; i < raw_mesh.submeshes.size(); ++i) {
    const auto& sm = raw_mesh.submeshes[i];
    const int32_t gmat_raw =
        i < baked.submesh_global_mat.size() ? std::max(0, baked.submesh_global_mat[i]) : 0;
    uint32_t out_mat = static_cast<uint32_t>(gmat_raw);
    if (mat_remap) {
      if (auto mit = mat_remap->find(gmat_raw); mit != mat_remap->end()) {
        out_mat = mit->second;
      } else {
        out_mat = 0u;
      }
    }
    float bmin[3] = {1e30f, 1e30f, 1e30f};
    float bmax[3] = {-1e30f, -1e30f, -1e30f};
    const size_t i0 = std::min<size_t>(sm.index_start, raw_mesh.indices.size());
    const size_t i1 = std::min<size_t>(i0 + sm.index_count, raw_mesh.indices.size());
    bool any_v = false;
    for (size_t ii = i0; ii < i1; ++ii) {
      const uint32_t vi = raw_mesh.indices[ii];
      if (vi >= baked.verts.size()) continue;
      const auto& p = baked.verts[vi].pos;
      for (int k = 0; k < 3; ++k) {
        if (std::isfinite(p[k])) {
          bmin[k] = std::min(bmin[k], p[k]);
          bmax[k] = std::max(bmax[k], p[k]);
        }
      }
      any_v = true;
    }
    if (!any_v) {
      std::memcpy(bmin, baked.bbox_min, sizeof(bmin));
      std::memcpy(bmax, baked.bbox_max, sizeof(bmax));
    }
    WrU32(out, sm.index_start);
    WrU32(out, sm.index_count);
    WrU32(out, out_mat);
    WrU32(out, 0u);
    for (int k = 0; k < 3; ++k) WrF32(out, bmin[k]);
    for (int k = 0; k < 3; ++k) WrF32(out, bmax[k]);
    WrU64(out, 0ull);
  }
  return out;
}

std::vector<uint8_t> BuildCd2bBytes(const BakedMeshCache& baked, uint32_t mesh_crc32) {
  uint32_t total_deltas = 0u;
  for (const auto& mt : baked.morphs) total_deltas += static_cast<uint32_t>(mt.deltas.size());
  const uint32_t tcount = static_cast<uint32_t>(baked.morphs.size());
  const uint32_t t_off = 32u;
  const uint32_t d_off = (t_off + tcount * 48u + 15u) & ~15u;

  std::vector<uint8_t> out;
  out.reserve(d_off + total_deltas * 28u);
  WrU32(out, kMagicCd2b);
  WrU16(out, 1u);
  WrU16(out, 0u);  // flags (no dtang)
  WrU32(out, static_cast<uint32_t>(baked.verts.size()));
  WrU32(out, mesh_crc32);
  WrU32(out, tcount);
  WrU32(out, t_off);
  WrU32(out, d_off);
  WrU32(out, total_deltas);

  uint32_t dcursor = 0u;
  for (const auto& mt : baked.morphs) {
    WrU32(out, mt.target_id);
    WrU32(out, dcursor);
    WrU32(out, static_cast<uint32_t>(mt.deltas.size()));
    WrF32(out, mt.default_weight);
    char nm[32]{};
    std::strncpy(nm, mt.name.c_str(), 31);
    out.insert(out.end(), reinterpret_cast<const uint8_t*>(nm),
               reinterpret_cast<const uint8_t*>(nm) + 32);
    dcursor += static_cast<uint32_t>(mt.deltas.size());
  }
  Align16(out);
  for (const auto& mt : baked.morphs) {
    for (const auto& dl : mt.deltas) {
      WrU32(out, dl.vertex_index);
      for (int k = 0; k < 3; ++k) WrF32(out, dl.dpos[k]);
      for (int k = 0; k < 3; ++k) WrF32(out, dl.dnorm[k]);
    }
  }
  return out;
}

const char* AlphaModeStr(int m) {
  if (m == 1) return "mask";
  if (m == 2) return "blend";
  return "opaque";
}

const char* TintPolicyStr(int t) {
  if (t == 1) return "mask_r";
  if (t == 2) return "override_argb";
  return "none";
}

const char* EvolutionModeStr(int e) {
  if (e == 0) return "multi_mesh";
  if (e == 1) return "blend_shapes";
  return "mixed";
}

constexpr uint32_t kP2pMaxArchiveBytes = 12u * 1024u * 1024u;
constexpr uint32_t kP2pMaxEntries = 256u;
constexpr uint32_t kP2pMaxVertsPerMesh = 400000u;
constexpr uint32_t kP2pMaxTrisPerMesh = 250000u;
constexpr uint32_t kP2pMaxMorphTargets = 64u;
constexpr uint32_t kP2pMaxDeltasPerMorph = 500000u;
constexpr uint32_t kP2pMaxTexDim = 4096u;

inline void WrBe32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back(static_cast<uint8_t>((x >> 24) & 0xFFu));
  v.push_back(static_cast<uint8_t>((x >> 16) & 0xFFu));
  v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
  v.push_back(static_cast<uint8_t>(x & 0xFFu));
}

void WritePngChunk(std::vector<uint8_t>& out, const char tag[4], const uint8_t* data, size_t len) {
  WrBe32(out, static_cast<uint32_t>(len));
  const size_t tag_off = out.size();
  out.insert(out.end(), tag, tag + 4);
  if (len > 0 && data) out.insert(out.end(), data, data + len);
  const mz_ulong crc = mz_crc32(MZ_CRC32_INIT, out.data() + tag_off, 4u + len);
  WrBe32(out, static_cast<uint32_t>(crc));
}

void CollectExportSets(const AgentProject& proj, bool only_referenced_meshes,
                       std::vector<std::pair<size_t, size_t>>& out_meshes,
                       std::unordered_set<int32_t>& out_mats) {
  out_meshes.clear();
  out_mats.clear();
  std::unordered_set<uint64_t> seen_meshes;
  if (only_referenced_meshes) {
    for (uint32_t t = 0; t < 5u; ++t) {
      for (const auto& p : proj.levels[t].parts) {
        if (p.source_idx < 0 || p.source_idx >= static_cast<int>(proj.sources.size())) continue;
        const auto& src = proj.sources[p.source_idx];
        if (p.mesh_idx < 0 || p.mesh_idx >= static_cast<int>(src.data.meshes.size())) continue;
        const uint64_t key =
            (static_cast<uint64_t>(p.source_idx) << 32) | static_cast<uint64_t>(p.mesh_idx);
        if (seen_meshes.insert(key).second) {
          out_meshes.emplace_back(static_cast<size_t>(p.source_idx),
                                  static_cast<size_t>(p.mesh_idx));
        }
      }
    }
  }
  if (out_meshes.empty()) {
    for (size_t si = 0; si < proj.sources.size(); ++si) {
      for (size_t mi = 0; mi < proj.sources[si].data.meshes.size(); ++mi) {
        out_meshes.emplace_back(si, mi);
      }
    }
  }
  for (const auto& [si, mi] : out_meshes) {
    if (si >= proj.sources.size()) continue;
    const auto& src = proj.sources[si];
    if (mi >= src.baked_meshes.size()) continue;
    for (int32_t gm : src.baked_meshes[mi].submesh_global_mat) {
      if (gm >= 0 && gm < static_cast<int32_t>(proj.materials.size())) out_mats.insert(gm);
    }
  }
  if (out_mats.empty() && !proj.materials.empty()) {
    out_mats.insert(0);
  }
}

uint64_t EstimateDdsChainBytes(uint32_t max_dim, uint32_t bpp_block_bytes) {
  const uint32_t bw = std::max(1u, (max_dim + 3u) / 4u);
  const uint32_t bh = std::max(1u, (max_dim + 3u) / 4u);
  const uint64_t top = static_cast<uint64_t>(bw) * bh * bpp_block_bytes;
  return 148u + (top * 4u) / 3u;
}

bool ExportCd2AgentSinglePass(const AgentProject& proj, const std::string& out_path,
                              uint32_t max_dim, TexQuality quality,
                              bool only_referenced_meshes, bool include_unused_morphs,
                              bool enforce_p2p_limits, bool force_allow_p2p,
                              bool used_compact_p2p, ExportReport& report, std::string& err) {
  mz_zip_archive zip{};
  if (!mz_zip_writer_init_heap(&zip, 0, 64 * 1024)) {
    err = "failed initializing zip writer";
    return false;
  }
  struct ZipGuard {
    mz_zip_archive* z;
    ~ZipGuard() { mz_zip_writer_end(z); }
  } guard{&zip};

  uint32_t entry_count = 0u;
  std::unordered_set<std::string> used_zpaths_lower;
  auto add_entry = [&](const std::string& name, const std::vector<uint8_t>& bytes) -> bool {
    if (entry_count + 1u > kP2pMaxEntries) {
      err = "export exceeds " + std::to_string(kP2pMaxEntries) + " archive entries";
      return false;
    }
    const std::string low = ToLowerAsciiStr(name);
    if (used_zpaths_lower.count(low) == 0u) used_zpaths_lower.insert(low);
    if (!mz_zip_writer_add_mem(&zip, name.c_str(), bytes.data(), bytes.size(),
                               MZ_BEST_COMPRESSION)) {
      err = "failed adding zip entry: " + name;
      return false;
    }
    ++entry_count;
    return true;
  };

  std::vector<std::pair<size_t, size_t>> export_meshes;
  std::unordered_set<int32_t> export_mats;
  CollectExportSets(proj, only_referenced_meshes, export_meshes, export_mats);

  {
    std::unordered_set<size_t> bendy_sources;
    for (const auto& [si, mi] : export_meshes) {
      if (si < proj.sources.size() && !proj.sources[si].bendy_bones.empty()) {
        bendy_sources.insert(si);
      }
    }
    if (bendy_sources.size() > 1u) {
      err = "Multiple exported FBX sources define Bendy Bones; only one source with Bendy Bones can be exported in a single bundle.";
      return false;
    }
  }

  for (const auto& [si, mi] : export_meshes) {
    if (si >= proj.sources.size() || mi >= proj.sources[si].data.meshes.size() ||
        mi >= proj.sources[si].baked_meshes.size()) {
      err = "internal export error: invalid mesh index";
      return false;
    }
    const auto& rm = proj.sources[si].data.meshes[mi];
    const auto& bm = proj.sources[si].baked_meshes[mi];
    if (bm.verts.empty() || rm.indices.empty() || (rm.indices.size() % 3u) != 0u ||
        rm.submeshes.empty() || rm.submeshes.size() > 128u) {
      err = "mesh '" + rm.display_name + "' has invalid counts (v=" +
            std::to_string(bm.verts.size()) + ", i=" + std::to_string(rm.indices.size()) +
            ", s=" + std::to_string(rm.submeshes.size()) + ")";
      return false;
    }
    if (bm.verts.size() > kP2pMaxVertsPerMesh) {
      err = "mesh '" + rm.display_name + "' exceeds cap of " +
            std::to_string(kP2pMaxVertsPerMesh) + " vertices (" +
            std::to_string(bm.verts.size()) + ")";
      return false;
    }
    if (rm.indices.size() / 3u > kP2pMaxTrisPerMesh) {
      err = "mesh '" + rm.display_name + "' exceeds cap of " +
            std::to_string(kP2pMaxTrisPerMesh) + " triangles (" +
            std::to_string(rm.indices.size() / 3u) + ")";
      return false;
    }
    if (enforce_p2p_limits) {
      if (max_dim > kP2pMaxTexDim) max_dim = kP2pMaxTexDim;
      if (bm.morphs.size() > kP2pMaxMorphTargets && include_unused_morphs) {
        err = "mesh '" + rm.display_name + "' exceeds cap of " +
              std::to_string(kP2pMaxMorphTargets) + " morph targets (" +
              std::to_string(bm.morphs.size()) + ")";
        return false;
      }
      uint64_t total_deltas = 0u;
      for (const auto& mt : bm.morphs) total_deltas += mt.deltas.size();
      if (total_deltas > kP2pMaxDeltasPerMorph && include_unused_morphs) {
        err = "mesh '" + rm.display_name + "' exceeds cap of " +
              std::to_string(kP2pMaxDeltasPerMorph) + " morph deltas (" +
              std::to_string(total_deltas) + ")";
        return false;
      }
    }
  }

  // 1. Textures (DX10 BCn DDS with full mips, content-addressed deduplication).
  nlohmann::json mat_json = nlohmann::json::array();
  std::unordered_map<std::string, std::string> tex_hash_to_zpath;
  std::unordered_map<int32_t, uint32_t> global_to_export_mat;
  std::unordered_set<std::string> used_mat_ids_lower;
  uint32_t tex_count = 0u;
  for (size_t mi = 0; mi < proj.materials.size(); ++mi) {
    if (only_referenced_meshes &&
        export_mats.find(static_cast<int32_t>(mi)) == export_mats.end()) {
      continue;
    }
    const auto& m = proj.materials[mi];
    std::string base = MakeSafeId(m.id, "mat_" + std::to_string(mi));
    if (base.size() > 120u) base.resize(120u);
    {
      std::string candidate = base;
      uint32_t suffix_n = 2u;
      while (!used_mat_ids_lower.insert(ToLowerAsciiStr(candidate)).second) {
        const std::string suf = "_" + std::to_string(suffix_n++);
        candidate = (base.size() + suf.size() > 120u ? base.substr(0, 120u - suf.size()) : base) + suf;
      }
      base = std::move(candidate);
    }
    global_to_export_mat[static_cast<int32_t>(mi)] = static_cast<uint32_t>(mat_json.size());
    nlohmann::json mj;
    mj["id"] = base;
    mj["alpha_mode"] = AlphaModeStr(m.alpha_mode);
    mj["alpha_cutoff"] = m.alpha_cutoff;
    mj["alpha_scale"] = m.alpha_scale;
    mj["double_sided"] = m.double_sided;
    mj["emissive_intensity"] = m.emissive_intensity;
    mj["emissive_tint_with_agent"] = m.emissive_tint_with_agent;
    mj["tint_policy"] = TintPolicyStr(m.tint_policy);
    mj["shading_mode"] = (m.shading_mode == 1) ? "toon" : "standard";
    mj["shadow_color"] = {m.shadow_color[0], m.shadow_color[1], m.shadow_color[2]};
    mj["shadow_threshold"] = m.shadow_threshold;
    mj["shadow_softness"] = m.shadow_softness;
    mj["rim_color"] = {m.rim_color[0], m.rim_color[1], m.rim_color[2]};
    mj["rim_strength"] = m.rim_strength;
    mj["rim_power"] = m.rim_power;
    mj["spec_strength"] = m.spec_strength;
    mj["spec_smoothness"] = m.spec_smoothness;
    mj["outline_enable"] = m.outline_enable;
    mj["outline_width"] = m.outline_width;
    mj["outline_color"] = {m.outline_color[0], m.outline_color[1], m.outline_color[2]};

    auto encode_slot = [&](const char* key, const RgbaImage& img, TexUsage usage,
                           const std::string& suffix, bool fallback_solid) -> bool {
      const RgbaImage* use_img = &img;
      RgbaImage solid{};
      bool using_fallback = false;
      if (use_img->pixels.empty()) {
        if (!fallback_solid) {
          mj[key] = nullptr;
          return true;
        }
        solid = MakeSolidRgba(m.fallback_color);
        use_img = &solid;
        using_fallback = true;
      }
      EncodedDds dds{};
      const bool alpha_transp = !using_fallback && (usage == TexUsage::kAlbedo) && m.alpha_is_transparency;
      const bool inv_alpha = !using_fallback && (usage == TexUsage::kAlbedo) && m.invert_alpha;
      if (!EncodeRgbaToDdsDx10(*use_img, usage, max_dim, quality, m.flip_normal_y, dds, err,
                               alpha_transp, inv_alpha)) {
        return false;
      }
      std::string tex_hash;
      if (ComputeSha256Hex(dds.bytes.data(), dds.bytes.size(), tex_hash)) {
        if (auto it = tex_hash_to_zpath.find(tex_hash); it != tex_hash_to_zpath.end()) {
          mj[key] = it->second;
          return true;
        }
      }
      const std::string zpath =
          MakeUniquePathKey("textures/", base + "_" + suffix, ".dds", used_zpaths_lower);
      if (!add_entry(zpath, dds.bytes)) return false;
      if (!tex_hash.empty()) tex_hash_to_zpath.emplace(tex_hash, zpath);
      mj[key] = zpath;
      ++tex_count;
      return true;
    };

    if (!encode_slot("albedo", m.albedo_img, TexUsage::kAlbedo, "albedo", true) ||
        !encode_slot("normal", m.normal_img, TexUsage::kNormal, "normal", false) ||
        !encode_slot("mask", m.mask_img, TexUsage::kMask, "mask", false) ||
        !encode_slot("emissive", m.emissive_img, TexUsage::kEmissive, "emissive", false)) {
      return false;
    }
    mat_json.push_back(std::move(mj));
  }

  // 2. Meshes & Morphs (content-addressed deduplication).
  nlohmann::json mesh_json = nlohmann::json::array();
  std::unordered_map<uint64_t, std::string> emitted_mesh_id;
  std::unordered_map<std::string, std::string> mesh_hash_to_zpath;
  std::unordered_map<std::string, std::string> morph_hash_to_zpath;
  uint32_t mesh_count = 0u;
  uint32_t morph_count = 0u;
  std::unordered_set<std::string> used_mesh_ids_lower;

  for (const auto& [si, mi] : export_meshes) {
    const auto& src = proj.sources[si];
    const auto& rm = src.data.meshes[mi];
    const auto& bm = src.baked_meshes[mi];
    const uint64_t key = (static_cast<uint64_t>(si) << 32) | static_cast<uint64_t>(mi);
    std::string mid =
        "s" + std::to_string(si) + "_" + MakeSafeId(rm.id, "mesh_" + std::to_string(mi));
    if (mid.size() > 120u) mid.resize(120u);
    {
      std::string candidate = mid;
      uint32_t suffix_n = 2u;
      while (!used_mesh_ids_lower.insert(ToLowerAsciiStr(candidate)).second) {
        const std::string suf = "_" + std::to_string(suffix_n++);
        candidate = (mid.size() + suf.size() > 120u ? mid.substr(0, 120u - suf.size()) : mid) + suf;
      }
      mid = std::move(candidate);
    }
    emitted_mesh_id[key] = mid;

    uint32_t crc = 0u;
    const uint32_t bcount =
        kChamp1BoneCount + static_cast<uint32_t>(src.bendy_bones.size());
    const auto cd2m = BuildCd2mBytes(rm, bm, bcount, &global_to_export_mat, crc);
    std::string mpath = MakeUniquePathKey("meshes/", mid, ".cd2mesh", used_zpaths_lower);
    std::string mhash;
    if (ComputeSha256Hex(cd2m.data(), cd2m.size(), mhash)) {
      if (auto it = mesh_hash_to_zpath.find(mhash); it != mesh_hash_to_zpath.end()) {
        mpath = it->second;
      } else {
        if (!add_entry(mpath, cd2m)) return false;
        mesh_hash_to_zpath.emplace(mhash, mpath);
        ++mesh_count;
      }
    } else {
      if (!add_entry(mpath, cd2m)) return false;
      ++mesh_count;
    }

    nlohmann::json mj;
    mj["id"] = mid;
    mj["path"] = mpath;
    if (!bm.morphs.empty()) {
      std::unordered_set<uint32_t> used_ids;
      if (!include_unused_morphs) {
        for (uint32_t t = 0; t < 5u; ++t) {
          for (const auto& p : proj.levels[t].parts) {
            if (p.source_idx != static_cast<int>(si) || p.mesh_idx != static_cast<int>(mi)) continue;
            for (const auto& w : p.morph_weights) {
              if (std::fabs(w.weight) > 1e-4f) used_ids.insert(w.target_id);
            }
          }
        }
      }
      BakedMeshCache exp_bm{};
      exp_bm.verts = bm.verts;
      for (const auto& mt : bm.morphs) {
        if (include_unused_morphs || used_ids.count(mt.target_id) > 0u) {
          exp_bm.morphs.push_back(mt);
        }
      }
      if (!exp_bm.morphs.empty()) {
        constexpr uint32_t kLocalMaxMorphs = 64u;
        constexpr uint64_t kLocalMaxDeltas = 500000u;
        uint64_t total_deltas = 0u;
        for (const auto& mt : exp_bm.morphs) total_deltas += mt.deltas.size();
        if (exp_bm.morphs.size() > kLocalMaxMorphs || total_deltas > kLocalMaxDeltas) {
          err = "mesh '" + rm.display_name + "' morphs exceed game cap (" +
                std::to_string(exp_bm.morphs.size()) + "/64 targets, " +
                std::to_string(total_deltas) + "/500000 deltas)";
          return false;
        }
        const auto cd2b = BuildCd2bBytes(exp_bm, crc);
        std::string bpath = MakeUniquePathKey("morphs/", mid, ".cd2morph", used_zpaths_lower);
        std::string bhash;
        if (ComputeSha256Hex(cd2b.data(), cd2b.size(), bhash)) {
          if (auto it = morph_hash_to_zpath.find(bhash); it != morph_hash_to_zpath.end()) {
            bpath = it->second;
          } else {
            if (!add_entry(bpath, cd2b)) return false;
            morph_hash_to_zpath.emplace(bhash, bpath);
            ++morph_count;
          }
        } else {
          if (!add_entry(bpath, cd2b)) return false;
          ++morph_count;
        }
        mj["morphs"] = bpath;
      }
    }
    mesh_json.push_back(std::move(mj));
  }

  // 3. Levels 1..5
  nlohmann::json levels_json = nlohmann::json::array();
  for (uint32_t t = 0; t < 5u; ++t) {
    nlohmann::json lj;
    lj["tier"] = t + 1u;
    lj["parts"] = nlohmann::json::array();
    for (const auto& p : proj.levels[t].parts) {
      const uint64_t key =
          (static_cast<uint64_t>(p.source_idx) << 32) | static_cast<uint64_t>(p.mesh_idx);
      auto it = emitted_mesh_id.find(key);
      if (it == emitted_mesh_id.end()) continue;
      nlohmann::json pj;
      pj["mesh_id"] = it->second;
      pj["slot"] = p.slot;
      pj["visible"] = p.visible;
      pj["morph_weights"] = nlohmann::json::array();
      for (const auto& w : p.morph_weights) {
        pj["morph_weights"].push_back({{"target_id", w.target_id}, {"weight", w.weight}});
      }
      lj["parts"].push_back(std::move(pj));
    }
    levels_json.push_back(std::move(lj));
  }

  // 4. Optional thumbnail.png (256x256 sRGB RGBA PNG).
  bool has_thumbnail = false;
  if (!proj.thumbnail_img.pixels.empty() && proj.thumbnail_img.width > 0u &&
      proj.thumbnail_img.height > 0u) {
    const RgbaImage thumb = MakeThumbnail256(proj.thumbnail_img);
    std::vector<uint8_t> png_bytes;
    if (!EncodePngRgba(thumb, png_bytes, err)) return false;
    if (!add_entry("thumbnail.png", png_bytes)) return false;
    has_thumbnail = true;
  }

  // 5. manifest.json
  char argb_buf[16];
  std::snprintf(argb_buf, sizeof(argb_buf), "%08X", proj.fallback_argb);
  const int cidx = std::clamp(proj.fallback_color_id, 0, 3);
  nlohmann::json manifest;
  manifest["schema_version"] = 1;
  manifest["uuid"] = proj.uuid.empty() ? GenerateUuidV4() : proj.uuid;
  manifest["display_name"] = proj.display_name.empty() ? "Custom Agent" : proj.display_name;
  manifest["author"] = proj.author;
  manifest["version"] = proj.version.empty() ? "1.0.0" : proj.version;
  manifest["description"] = proj.description;
  if (has_thumbnail) manifest["thumbnail"] = "thumbnail.png";
  manifest["fallback"] = {
      {"head_id", std::clamp(proj.fallback_head_id, 0, 3)},
      {"color_id", cidx},
      {"color_guid", kVanillaColors[cidx].guid},
      {"argb", argb_buf},
  };
  manifest["rig"] = {
      {"skeleton_ref", "champ1_54"},
      {"coordinate_system", "rh_y_up_z_fwd_meters"},
      {"inherit_game_scale", proj.inherit_game_scale},
      {"scale_override", proj.scale_override},
      {"extra_bones", nlohmann::json::array()},
  };
  if (proj.preserve_proportions) {
    const FbxSourceEntry* rig_src = nullptr;
    for (const auto& [si, mi] : export_meshes) {
      if (si < proj.sources.size() && proj.sources[si].has_baked_joints) {
        rig_src = &proj.sources[si];
        break;
      }
    }
    if (rig_src) {
      nlohmann::json bp = nlohmann::json::array();
      for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
        bp.push_back({rig_src->baked_joint_pos[b * 3u + 0],
                      rig_src->baked_joint_pos[b * 3u + 1],
                      rig_src->baked_joint_pos[b * 3u + 2]});
      }
      manifest["rig"]["bone_positions"] = std::move(bp);
    }
  }
  {
    const FbxSourceEntry* bendy_src = nullptr;
    for (const auto& [si, mi] : export_meshes) {
      if (si < proj.sources.size() && !proj.sources[si].bendy_bones.empty()) {
        bendy_src = &proj.sources[si];
        break;
      }
    }
    if (bendy_src && !proj.bendy_profiles.empty()) {
      nlohmann::json bp_arr = nlohmann::json::array();
      for (const auto& pr : proj.bendy_profiles) {
        bp_arr.push_back({
            {"name", pr.name},
            {"enabled", pr.enabled},
            {"pull", pr.pull},
            {"spring", pr.spring},
            {"damping", pr.damping},
            {"immobile", pr.immobile},
            {"gravity", pr.gravity},
            {"max_angle_deg", pr.max_angle_deg},
            {"max_radius", pr.max_radius},
            {"wind_strength", pr.wind_strength},
            {"collide_head", pr.collide_head},
            {"collide_chest", pr.collide_chest},
            {"collide_hips", pr.collide_hips},
            {"collide_padding", pr.collide_padding},
        });
      }
      nlohmann::json eb_arr = nlohmann::json::array();
      for (const auto& eb : bendy_src->bendy_bones) {
        eb_arr.push_back({
            {"bone_idx", eb.bone_idx},
            {"parent_bone_idx", eb.parent_bone_idx},
            {"profile_idx", eb.profile_idx},
            {"name", eb.name},
            {"rest_pos", {eb.rest_pos[0], eb.rest_pos[1], eb.rest_pos[2]}},
            {"tip_pos", {eb.tip_pos[0], eb.tip_pos[1], eb.tip_pos[2]}},
            {"seg_len", eb.seg_len},
            {"is_root", eb.is_root},
        });
      }
      manifest["rig"]["bendy_profiles"] = std::move(bp_arr);
      manifest["rig"]["extra_bones"] = std::move(eb_arr);
    }
  }
  manifest["evolution"] = {
      {"mode", EvolutionModeStr(proj.evolution_mode)},
      {"driver", "armor_lv"},
      {"morph_transition_sec", std::clamp(proj.morph_transition_sec, 0.0f, 5.0f)},
  };
  manifest["meshes"] = std::move(mesh_json);
  manifest["materials"] = std::move(mat_json);
  manifest["levels"] = std::move(levels_json);
  manifest["co_op"] = {
      {"allow_p2p_share", force_allow_p2p ? true : proj.allow_p2p_share},
      {"p2p_variant", nullptr},
  };

  const std::string mstr = manifest.dump(2);
  std::vector<uint8_t> mbytes(mstr.begin(), mstr.end());
  if (!add_entry("manifest.json", mbytes)) return false;

  void* zip_buf = nullptr;
  size_t zip_size = 0;
  if (!mz_zip_writer_finalize_heap_archive(&zip, &zip_buf, &zip_size)) {
    err = "failed finalizing zip archive";
    return false;
  }

  std::string sha;
  if (!ComputeSha256Hex(static_cast<const uint8_t*>(zip_buf), zip_size, sha)) {
    mz_free(zip_buf);
    err = "failed computing SHA-256";
    return false;
  }

  report.output_path = out_path;
  report.sha256_hex = sha;
  report.archive_bytes = static_cast<uint64_t>(zip_size);
  report.fits_p2p_cap = report.archive_bytes <= report.p2p_cap_bytes;
  report.used_compact_p2p = used_compact_p2p;
  report.has_thumbnail = has_thumbnail;
  report.used_tex_dim = max_dim;
  report.mesh_count = mesh_count;
  report.morph_file_count = morph_count;
  report.texture_count = tex_count;

  // Store finished zip only if caller wants it written (skip writing intermediate retry buffer).
  if (!out_path.empty()) {
    std::error_code ec;
    const fs::path dst = Utf8ToPath(out_path);
    if (dst.has_parent_path()) fs::create_directories(dst.parent_path(), ec);
    std::ofstream ofs(dst, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
      mz_free(zip_buf);
      err = "failed writing output file: " + out_path;
      return false;
    }
    ofs.write(reinterpret_cast<const char*>(zip_buf), static_cast<std::streamsize>(zip_size));
    const bool ok = ofs.good();
    mz_free(zip_buf);
    if (!ok) {
      err = "disk write error: " + out_path;
      return false;
    }
  } else {
    mz_free(zip_buf);
  }
  return true;
}

}  // namespace

RgbaImage MakeThumbnail256(const RgbaImage& src) {
  if (src.width == 0u || src.height == 0u || src.pixels.empty()) return {};
  const uint32_t side = std::min(src.width, src.height);
  const uint32_t sx0 = (src.width - side) / 2u;
  const uint32_t sy0 = (src.height - side) / 2u;
  RgbaImage cropped{};
  cropped.width = side;
  cropped.height = side;
  cropped.pixels.resize(static_cast<size_t>(side) * side * 4u);
  for (uint32_t y = 0; y < side; ++y) {
    const uint8_t* sp = src.pixels.data() + (static_cast<size_t>(sy0 + y) * src.width + sx0) * 4u;
    uint8_t* dp = cropped.pixels.data() + static_cast<size_t>(y) * side * 4u;
    std::memcpy(dp, sp, static_cast<size_t>(side) * 4u);
  }
  if (side == 256u) return cropped;
  return ResizeImage(cropped, 256u, 256u, /*is_srgb=*/true, /*is_normal=*/false);
}

bool EncodePngRgba(const RgbaImage& img, std::vector<uint8_t>& out_png, std::string& err) {
  if (img.width == 0u || img.height == 0u ||
      img.pixels.size() < static_cast<size_t>(img.width) * img.height * 4u) {
    err = "invalid image for PNG encode";
    return false;
  }
  const size_t row_bytes = static_cast<size_t>(img.width) * 4u;
  std::vector<uint8_t> raw(static_cast<size_t>(img.height) * (1u + row_bytes));
  for (uint32_t y = 0; y < img.height; ++y) {
    uint8_t* dst = raw.data() + static_cast<size_t>(y) * (1u + row_bytes);
    dst[0] = 0u;  // filter type: None
    std::memcpy(dst + 1u, img.pixels.data() + static_cast<size_t>(y) * row_bytes, row_bytes);
  }

  mz_ulong zlen = mz_compressBound(static_cast<mz_ulong>(raw.size()));
  std::vector<uint8_t> zbuf(zlen);
  const int zrc = mz_compress2(zbuf.data(), &zlen, raw.data(),
                               static_cast<mz_ulong>(raw.size()), MZ_BEST_COMPRESSION);
  if (zrc != MZ_OK) {
    err = "zlib compress failed for PNG";
    return false;
  }

  out_png.clear();
  out_png.reserve(static_cast<size_t>(zlen) + 64u);
  static const uint8_t kSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  out_png.insert(out_png.end(), kSig, kSig + 8);

  std::vector<uint8_t> ihdr;
  WrBe32(ihdr, img.width);
  WrBe32(ihdr, img.height);
  ihdr.push_back(8u);  // bit depth
  ihdr.push_back(6u);  // color type RGBA
  ihdr.push_back(0u);  // compression
  ihdr.push_back(0u);  // filter
  ihdr.push_back(0u);  // interlace
  WritePngChunk(out_png, "IHDR", ihdr.data(), ihdr.size());
  WritePngChunk(out_png, "IDAT", zbuf.data(), static_cast<size_t>(zlen));
  WritePngChunk(out_png, "IEND", nullptr, 0u);
  return true;
}

bool WritePngFile(const std::string& path, const RgbaImage& img, std::string& err) {
  std::vector<uint8_t> png;
  if (!EncodePngRgba(img, png, err)) return false;
  std::error_code ec;
  const fs::path dst = Utf8ToPath(path);
  if (dst.has_parent_path()) fs::create_directories(dst.parent_path(), ec);
  std::ofstream ofs(dst, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) {
    err = "failed writing PNG: " + path;
    return false;
  }
  ofs.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  if (!ofs.good()) {
    err = "disk write error: " + path;
    return false;
  }
  return true;
}

bool LoadProjectThumbnail(AgentProject& proj, const std::string& path, std::string& err) {
  if (path.empty()) {
    ClearProjectThumbnail(proj);
    return true;
  }
  RgbaImage raw{};
  if (!LoadImageRgba(path, raw, err)) return false;
  proj.thumbnail_img = MakeThumbnail256(raw);
  proj.thumbnail_path = path;
  return true;
}

void ClearProjectThumbnail(AgentProject& proj) {
  proj.thumbnail_path.clear();
  proj.thumbnail_img = {};
}

void ApplyCompactP2pPreset(AgentProject& proj) {
  proj.tex_max_dim = 512;
  proj.tex_quality = 1;  // Balanced
  proj.allow_p2p_share = true;
}

P2pBudgetCheck CheckP2pReadiness(const AgentProject& proj, bool compact_mode) {
  P2pBudgetCheck c{};
  std::vector<std::pair<size_t, size_t>> export_meshes;
  std::unordered_set<int32_t> export_mats;
  CollectExportSets(proj, compact_mode, export_meshes, export_mats);

  c.mesh_count = static_cast<uint32_t>(export_meshes.size());
  c.mat_count = static_cast<uint32_t>(compact_mode ? export_mats.size() : proj.materials.size());
  uint64_t geom_uncomp = 0u;
  uint32_t morph_files = 0u;
  for (const auto& [si, mi] : export_meshes) {
    const auto& rm = proj.sources[si].data.meshes[mi];
    const auto& bm = proj.sources[si].baked_meshes[mi];
    const uint32_t vc = static_cast<uint32_t>(bm.verts.size());
    const uint32_t tc = static_cast<uint32_t>(rm.indices.size() / 3u);
    uint32_t mc = 0u;
    uint32_t dc = 0u;
    if (!bm.morphs.empty()) {
      std::unordered_set<uint32_t> used_ids;
      if (compact_mode) {
        for (uint32_t t = 0; t < 5u; ++t) {
          for (const auto& p : proj.levels[t].parts) {
            if (p.source_idx != static_cast<int>(si) || p.mesh_idx != static_cast<int>(mi)) continue;
            for (const auto& w : p.morph_weights) {
              if (std::fabs(w.weight) > 1e-4f) used_ids.insert(w.target_id);
            }
          }
        }
      }
      for (const auto& mt : bm.morphs) {
        if (!compact_mode || used_ids.count(mt.target_id) > 0u) {
          ++mc;
          dc += static_cast<uint32_t>(mt.deltas.size());
        }
      }
    }
    c.max_verts = std::max(c.max_verts, vc);
    c.max_tris = std::max(c.max_tris, tc);
    c.max_morphs = std::max(c.max_morphs, mc);
    c.max_deltas = std::max(c.max_deltas, dc);
    const uint32_t est_vbytes = (vc <= 65535u) ? 22u : 26u;
    const uint32_t est_ibytes = (vc <= 65535u) ? 2u : 4u;
    geom_uncomp += static_cast<uint64_t>(vc) * est_vbytes +
                   static_cast<uint64_t>(rm.indices.size()) * est_ibytes;
    if (mc > 0u) {
      ++morph_files;
      geom_uncomp += static_cast<uint64_t>(dc) * 40u;
    }
    if (vc > kP2pMaxVertsPerMesh) {
      c.ok = false;
      c.warnings.push_back(rm.display_name + ": " + std::to_string(vc) + " verts > " +
                           std::to_string(kP2pMaxVertsPerMesh) + " P2P cap");
    }
    if (tc > kP2pMaxTrisPerMesh) {
      c.ok = false;
      c.warnings.push_back(rm.display_name + ": " + std::to_string(tc) + " tris > " +
                           std::to_string(kP2pMaxTrisPerMesh) + " P2P cap");
    }
    if (mc > kP2pMaxMorphTargets) {
      c.ok = false;
      c.warnings.push_back(rm.display_name + ": " + std::to_string(mc) + " morphs > " +
                           std::to_string(kP2pMaxMorphTargets) + " P2P cap");
    }
    if (dc > kP2pMaxDeltasPerMorph) {
      c.ok = false;
      c.warnings.push_back(rm.display_name + ": " + std::to_string(dc) + " morph deltas > " +
                           std::to_string(kP2pMaxDeltasPerMorph) + " P2P cap");
    }
  }

  const uint32_t eff_dim = compact_mode
                               ? static_cast<uint32_t>(std::min(std::clamp(proj.tex_max_dim, 64, 4096), 512))
                               : static_cast<uint32_t>(std::clamp(proj.tex_max_dim, 64, 4096));
  if (!compact_mode && eff_dim > kP2pMaxTexDim) {
    c.ok = false;
    c.warnings.push_back("Max texture dim " + std::to_string(eff_dim) + " > " +
                         std::to_string(kP2pMaxTexDim) + " P2P cap");
  }

  uint64_t tex_uncomp = 0u;
  for (size_t mi = 0; mi < proj.materials.size(); ++mi) {
    if (compact_mode && export_mats.find(static_cast<int32_t>(mi)) == export_mats.end()) continue;
    const auto& m = proj.materials[mi];
    auto add_tex = [&](const RgbaImage& img, bool fallback, uint32_t bpp) {
      if (img.pixels.empty() && !fallback) return;
      const uint32_t src_max = img.pixels.empty() ? 4u : std::max(img.width, img.height);
      const uint32_t d = std::min(eff_dim, std::max(4u, src_max));
      tex_uncomp += EstimateDdsChainBytes(d, bpp);
      ++c.tex_count_est;
    };
    add_tex(m.albedo_img, true, 16u);
    add_tex(m.normal_img, false, 16u);
    add_tex(m.mask_img, false, 8u);
    add_tex(m.emissive_img, false, 16u);
  }

  const uint32_t est_entries = c.mesh_count + morph_files + c.tex_count_est +
                               (proj.thumbnail_img.pixels.empty() ? 1u : 2u);
  if (est_entries > kP2pMaxEntries) {
    c.ok = false;
    c.warnings.push_back("Estimated entries " + std::to_string(est_entries) + " > " +
                         std::to_string(kP2pMaxEntries) + " P2P cap");
  }

  // Rough DEFLATE estimate (~0.38x compact SoA v2 geometry, ~0.72x BCn DDS) + thumbnail/manifest.
  c.est_archive_bytes = static_cast<uint64_t>(geom_uncomp * 0.38) +
                        static_cast<uint64_t>(tex_uncomp * 0.72) +
                        (proj.thumbnail_img.pixels.empty() ? 4096u : 45000u);
  if (c.est_archive_bytes > kP2pMaxArchiveBytes) {
    c.warnings.push_back("Estimated size exceeds 12 MiB; try Compact P2P (512/256)");
  }
  return c;
}

std::string GenerateUuidV4() {
  std::random_device rd;
  uint8_t b[16];
  for (uint8_t& x : b) x = static_cast<uint8_t>(rd() & 0xFFu);
  b[6] = static_cast<uint8_t>((b[6] & 0x0Fu) | 0x40u);
  b[8] = static_cast<uint8_t>((b[8] & 0x3Fu) | 0x80u);
  char buf[40];
  std::snprintf(buf, sizeof(buf),
                "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
                b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
  return buf;
}

void InitEmptyProject(AgentProject& proj) {
  proj = AgentProject{};
  proj.uuid = GenerateUuidV4();
  for (uint32_t i = 0; i < 5u; ++i) proj.levels[i].tier = i + 1u;
}

bool ComputeSha256Hex(const uint8_t* data, size_t size, std::string& out_hex) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
  uint8_t hash[32]{};
  const NTSTATUS st = BCryptHash(alg, nullptr, 0, const_cast<PUCHAR>(data),
                                 static_cast<ULONG>(size), hash, 32);
  BCryptCloseAlgorithmProvider(alg, 0);
  if (st != 0) return false;
  static constexpr char kHex[] = "0123456789abcdef";
  out_hex.resize(64);
  for (size_t i = 0; i < 32; ++i) {
    out_hex[i * 2 + 0] = kHex[(hash[i] >> 4) & 0xF];
    out_hex[i * 2 + 1] = kHex[hash[i] & 0xF];
  }
  return true;
}

void RebakeAllMeshes(AgentProject& proj) {
  const bool has_manual_leg =
      std::fabs(proj.manual_pose_align.leg_spread_deg) > 1e-4f ||
      std::fabs(proj.manual_pose_align.leg_pitch_deg) > 1e-4f ||
      std::fabs(proj.manual_pose_align.knee_bend_deg) > 1e-4f;
  const bool should_ground =
      proj.retarget_limb_lengths || proj.retarget_legs_to_champ1 || has_manual_leg ||
      proj.retarget_spine_length ||
      std::fabs(proj.manual_pose_align.spine_length_scale - 1.0f) > 1e-4f;
  for (auto& src : proj.sources) {
    src.baked_meshes.resize(src.data.meshes.size());
    src.has_baked_joints = false;
    src.bendy_bones.clear();
    src.extra_bone_map.clear();

    // Precompute retarget matrices & preserved Bendy Bones (only roots + descendants assigned in profiles).
    if (!src.data.bones.empty()) {
      const float rad = proj.import_yaw_deg * (3.14159265358979323846f / 180.0f);
      const float cy = std::cos(rad), sy = std::sin(rad);
      std::vector<SourceBoneInfo> tb = src.data.bones;
      for (auto& b : tb) {
        const float bx = b.model_pos[0] * proj.import_scale;
        const float by = b.model_pos[1] * proj.import_scale;
        const float bz = b.model_pos[2] * proj.import_scale;
        b.model_pos[0] = bx * cy + bz * sy + proj.import_offset[0];
        b.model_pos[1] = by + proj.import_offset[1];
        b.model_pos[2] = -bx * sy + bz * cy + proj.import_offset[2];
      }
      const bool has_manual =
          std::fabs(proj.manual_pose_align.spine_length_scale - 1.0f) > 1e-4f ||
          std::fabs(proj.manual_pose_align.arm_spread_deg) > 1e-4f ||
          std::fabs(proj.manual_pose_align.arm_pitch_deg) > 1e-4f ||
          std::fabs(proj.manual_pose_align.leg_spread_deg) > 1e-4f ||
          std::fabs(proj.manual_pose_align.leg_pitch_deg) > 1e-4f ||
          std::fabs(proj.manual_pose_align.knee_bend_deg) > 1e-4f ||
          std::fabs(proj.manual_pose_align.foot_yaw_deg) > 1e-4f;
      const bool do_ret =
          proj.retarget_arms_to_champ1 || proj.retarget_legs_to_champ1 ||
          proj.retarget_limb_lengths || proj.retarget_spine_length || has_manual;
      float ret_pm[kChamp1BoneCount * 16]{};
      float ret_nm[kChamp1BoneCount * 16]{};
      ComputeLimbRetargetMatrices(
          src.data.bones, tb, src.data.bone_map,
          do_ret ? proj.retarget_arms_to_champ1 : false,
          do_ret ? proj.retarget_limb_lengths : false,
          ret_pm, ret_nm, nullptr,
          do_ret ? proj.retarget_legs_to_champ1 : false,
          do_ret ? &proj.manual_pose_align : nullptr,
          do_ret ? proj.retarget_spine_length : false,
          src.baked_joint_pos);
      src.has_baked_joints = true;
      if (!proj.bendy_profiles.empty()) {
        CompileBendyBones(src.data.bones, src.data.bone_map, tb, ret_pm, proj.bendy_profiles,
                          src.bendy_bones, src.extra_bone_map);
      }
    }

    float src_min_y = 1e9f;
    float raw_min_y = 1e9f;
    for (size_t mi = 0; mi < src.data.meshes.size(); ++mi) {
      const auto& rm = src.data.meshes[mi];
      if (!rm.raw_vertices.empty()) raw_min_y = std::min(raw_min_y, rm.bbox_min[1]);
      auto& bm = src.baked_meshes[mi];
      BakeImportedMesh(rm, src.data.bones, src.data.bone_map, proj.import_scale,
                       proj.import_yaw_deg, proj.import_offset, bm.verts, bm.bbox_min,
                       bm.bbox_max, &bm.morphs, proj.retarget_arms_to_champ1,
                       proj.retarget_limb_lengths, &bm.limb_report,
                       proj.retarget_legs_to_champ1, &proj.manual_pose_align,
                       proj.retarget_spine_length, nullptr,
                       src.extra_bone_map.empty() ? nullptr : &src.extra_bone_map);
      if (!bm.verts.empty()) src_min_y = std::min(src_min_y, bm.bbox_min[1]);
      bm.submesh_global_mat.resize(rm.submeshes.size());
      for (size_t si = 0; si < rm.submeshes.size(); ++si) {
        const int32_t lm = rm.submeshes[si].local_material_idx;
        bm.submesh_global_mat[si] =
            (lm >= 0 && lm < static_cast<int32_t>(src.local_to_global_mat.size()))
                ? src.local_to_global_mat[lm]
                : 0;
      }
    }
    // Re-ground all meshes in the source together by one unified delta so multi-mesh
    // avatars (separate head/hair/body/clothes meshes) never split apart at the neck,
    // while preserving explicit user Position Offset Y relative to raw_min_y * scale.
    const float target_min_y =
        (raw_min_y < 1e8f) ? (raw_min_y * proj.import_scale + proj.import_offset[1]) : 0.0f;
    const float ground_dy = (should_ground && src_min_y < 1e8f) ? (target_min_y - src_min_y) : 0.0f;
    const bool apply_ground = (std::fabs(ground_dy) > 1e-3f && std::fabs(ground_dy) < 0.8f);
    if (apply_ground && src.has_baked_joints) {
      for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
        src.baked_joint_pos[b * 3u + 1u] += ground_dy;
      }
      for (auto& eb : src.bendy_bones) {
        eb.rest_pos[1] += ground_dy;
        eb.tip_pos[1] += ground_dy;
      }
    }
    for (size_t mi = 0; mi < src.data.meshes.size(); ++mi) {
      const auto& rm = src.data.meshes[mi];
      auto& bm = src.baked_meshes[mi];
      if (apply_ground && !bm.verts.empty()) {
        for (auto& bv : bm.verts) bv.pos[1] += ground_dy;
        bm.bbox_min[1] += ground_dy;
        bm.bbox_max[1] += ground_dy;
      }
      mz_ulong crc = mz_crc32(MZ_CRC32_INIT,
                              reinterpret_cast<const unsigned char*>(bm.verts.data()),
                              bm.verts.size() * sizeof(BakedVertex));
      crc = mz_crc32(crc, reinterpret_cast<const unsigned char*>(rm.indices.data()),
                     rm.indices.size() * sizeof(uint32_t));
      bm.crc32 = static_cast<uint32_t>(crc);
    }
  }
}

void AutoFitToChamp1(AgentProject& proj) {
  if (proj.sources.empty()) return;
  const auto& src = proj.sources[0];
  float min_y = 1e9f, max_y = -1e9f;
  float min_x = 1e9f, max_x = -1e9f;
  for (const auto& rm : src.data.meshes) {
    min_y = std::min(min_y, rm.bbox_min[1]);
    max_y = std::max(max_y, rm.bbox_max[1]);
    min_x = std::min(min_x, rm.bbox_min[0]);
    max_x = std::max(max_x, rm.bbox_max[0]);
  }
  if (min_y >= max_y) return;

  // Prefer Head bone height vs ground so tall ears/hair/horns don't shrink the body.
  float head_y = -1.0f;
  float foot_z_sum = 0.0f;
  int foot_n = 0;
  for (size_t i = 0; i < src.data.bones.size() && i < src.data.bone_map.src_to_champ1.size(); ++i) {
    const int32_t c = src.data.bone_map.src_to_champ1[i];
    if (c == 34) head_y = src.data.bones[i].model_pos[1];
    if (c == 4 || c == 9) {
      foot_z_sum += src.data.bones[i].model_pos[2];
      ++foot_n;
    }
  }
  float scale = 1.0f;
  if (head_y > min_y + 0.1f) {
    scale = kChamp1Bones[34].model_pos[1] / (head_y - min_y);
  } else {
    scale = 1.83f / (max_y - min_y);
  }
  proj.import_scale = std::clamp(scale, 0.001f, 100.0f);
  proj.import_offset[0] = -0.5f * (min_x + max_x) * proj.import_scale;
  proj.import_offset[1] = -min_y * proj.import_scale;
  proj.import_offset[2] = 0.0f;
  (void)foot_z_sum;
  (void)foot_n;
  RebakeAllMeshes(proj);
}

void AssignDefaultsToEmptyLevels(AgentProject& proj) {
  if (proj.sources.empty()) return;
  for (uint32_t t = 0; t < 5u; ++t) {
    if (!proj.levels[t].parts.empty()) continue;
    // Map tier 0..4 across available sources cleanly (or reuse source 0 if single FBX).
    const int sidx = (proj.sources.size() == 1u)
                         ? 0
                         : static_cast<int>(std::min<size_t>(
                               proj.sources.size() - 1u,
                               (t * proj.sources.size()) / 5u));
    for (size_t mi = 0; mi < proj.sources[sidx].data.meshes.size(); ++mi) {
      LevelPartEntry p{};
      p.source_idx = sidx;
      p.mesh_idx = static_cast<int>(mi);
      p.slot = "body";
      p.visible = true;
      proj.levels[t].parts.push_back(std::move(p));
    }
  }
}

void AutoInferEvolutionMode(AgentProject& proj) {
  bool any_morph = false;
  for (const auto& s : proj.sources) {
    for (const auto& m : s.data.meshes) {
      if (!m.morphs.empty()) any_morph = true;
    }
  }
  if (proj.sources.size() <= 1u && any_morph) proj.evolution_mode = 1;       // blend_shapes
  else if (!any_morph) proj.evolution_mode = 0;                               // multi_mesh
  else proj.evolution_mode = 2;                                               // mixed
}

bool AddFbxSource(AgentProject& proj, const std::string& fbx_path, std::string& err) {
  ImportedFbx imported{};
  if (!ImportFbxFile(fbx_path, imported, err)) return false;

  FbxSourceEntry entry{};
  entry.data = std::move(imported);
  entry.local_to_global_mat.resize(entry.data.materials.size(), 0);

  for (size_t i = 0; i < entry.data.materials.size(); ++i) {
    const auto& im = entry.data.materials[i];
    // Deduplicate identical material names across multi-FBX level imports.
    int found = -1;
    const std::string mat_id = MakeSafeId(im.name, "mat_" + std::to_string(proj.materials.size()));
    for (size_t g = 0; g < proj.materials.size(); ++g) {
      if (proj.materials[g].id == mat_id) {
        found = static_cast<int>(g);
        break;
      }
    }
    if (found >= 0) {
      entry.local_to_global_mat[i] = found;
      continue;
    }

    ProjectMaterial pm{};
    pm.id = mat_id;
    pm.display_name = im.name;
    std::memcpy(pm.fallback_color, im.diffuse_color, sizeof(pm.fallback_color));
    pm.double_sided = im.double_sided;
    pm.alpha_mode = im.alpha_mask ? 1 : 0;
    TryLoadRefTexture(im.albedo, pm.albedo_img, pm.albedo_path);
    TryLoadRefTexture(im.normal, pm.normal_img, pm.normal_path);
    TryLoadRefTexture(im.mask, pm.mask_img, pm.mask_path);
    TryLoadRefTexture(im.emissive, pm.emissive_img, pm.emissive_path);
    entry.local_to_global_mat[i] = static_cast<int32_t>(proj.materials.size());
    proj.materials.push_back(std::move(pm));
  }

  proj.sources.push_back(std::move(entry));
  if (proj.display_name == "My Custom Agent" && proj.sources.size() == 1u) {
    proj.display_name = proj.sources[0].data.display_name;
  }
  RebakeAllMeshes(proj);
  AssignDefaultsToEmptyLevels(proj);
  AutoInferEvolutionMode(proj);
  return true;
}

void RemoveFbxSource(AgentProject& proj, int source_idx) {
  if (source_idx < 0 || source_idx >= static_cast<int>(proj.sources.size())) return;
  proj.sources.erase(proj.sources.begin() + source_idx);
  for (uint32_t t = 0; t < 5u; ++t) {
    auto& parts = proj.levels[t].parts;
    parts.erase(std::remove_if(parts.begin(), parts.end(),
                               [&](const LevelPartEntry& p) { return p.source_idx == source_idx; }),
                parts.end());
    for (auto& p : parts) {
      if (p.source_idx > source_idx) --p.source_idx;
    }
  }
  AutoInferEvolutionMode(proj);
}

bool ReloadMaterialTexture(ProjectMaterial& mat, TexUsage usage, const std::string& path,
                           std::string& err) {
  RgbaImage* target_img = &mat.albedo_img;
  std::string* target_path = &mat.albedo_path;
  switch (usage) {
    case TexUsage::kAlbedo: target_img = &mat.albedo_img; target_path = &mat.albedo_path; break;
    case TexUsage::kNormal: target_img = &mat.normal_img; target_path = &mat.normal_path; break;
    case TexUsage::kMask: target_img = &mat.mask_img; target_path = &mat.mask_path; break;
    case TexUsage::kEmissive: target_img = &mat.emissive_img; target_path = &mat.emissive_path; break;
  }
  if (path.empty()) {
    *target_img = RgbaImage{};
    target_path->clear();
    return true;
  }
  RgbaImage loaded{};
  if (!LoadImageRgba(path, loaded, err)) return false;
  *target_img = std::move(loaded);
  *target_path = path;
  return true;
}

static nlohmann::json BuildProjectJson(const AgentProject& proj,
                                       const std::string& save_thumb_path) {
  nlohmann::json j;
  j["format"] = "agentbuilder_project_v1";
  j["uuid"] = proj.uuid;
  j["display_name"] = proj.display_name;
  j["author"] = proj.author;
  j["version"] = proj.version;
  j["description"] = proj.description;
  j["fallback_head_id"] = proj.fallback_head_id;
  j["fallback_color_id"] = proj.fallback_color_id;
  char argb[16];
  std::snprintf(argb, sizeof(argb), "%08X", proj.fallback_argb);
  j["fallback_argb"] = argb;
  j["inherit_game_scale"] = proj.inherit_game_scale;
  j["scale_override"] = proj.scale_override;
  j["import_scale"] = proj.import_scale;
  j["import_yaw_deg"] = proj.import_yaw_deg;
  j["import_offset"] = {proj.import_offset[0], proj.import_offset[1], proj.import_offset[2]};
  j["preserve_proportions"] = proj.preserve_proportions;
  j["retarget_arms_to_champ1"] = proj.retarget_arms_to_champ1;
  j["retarget_legs_to_champ1"] = proj.retarget_legs_to_champ1;
  j["retarget_limb_lengths"] = proj.retarget_limb_lengths;
  j["retarget_spine_length"] = proj.retarget_spine_length;
  j["align_spine_length_scale"] = proj.manual_pose_align.spine_length_scale;
  j["align_arm_spread_deg"] = proj.manual_pose_align.arm_spread_deg;
  j["align_arm_pitch_deg"] = proj.manual_pose_align.arm_pitch_deg;
  j["align_leg_spread_deg"] = proj.manual_pose_align.leg_spread_deg;
  j["align_leg_pitch_deg"] = proj.manual_pose_align.leg_pitch_deg;
  j["align_knee_bend_deg"] = proj.manual_pose_align.knee_bend_deg;
  j["align_foot_yaw_deg"] = proj.manual_pose_align.foot_yaw_deg;
  j["evolution_mode"] = proj.evolution_mode;
  j["morph_transition_sec"] = proj.morph_transition_sec;
  j["tex_max_dim"] = proj.tex_max_dim;
  j["tex_quality"] = proj.tex_quality;
  j["allow_p2p_share"] = proj.allow_p2p_share;
  j["include_unused_morphs"] = proj.include_unused_morphs;
  j["thumbnail_path"] = save_thumb_path;

  j["sources"] = nlohmann::json::array();
  for (const auto& s : proj.sources) {
    nlohmann::json sj;
    sj["path"] = s.data.path;
    sj["fold_twist_bones"] = s.data.bone_map.fold_twist_bones;
    sj["fold_fingers_to_hand"] = s.data.bone_map.fold_fingers_to_hand;
    sj["protect_root_and_prop"] = s.data.bone_map.protect_root_and_prop;
    sj["bone_map"] = s.data.bone_map.src_to_champ1;
    j["sources"].push_back(std::move(sj));
  }

  j["materials"] = nlohmann::json::array();
  for (const auto& m : proj.materials) {
    nlohmann::json mj;
    mj["id"] = m.id;
    mj["display_name"] = m.display_name;
    mj["albedo_path"] = m.albedo_path;
    mj["normal_path"] = m.normal_path;
    mj["mask_path"] = m.mask_path;
    mj["emissive_path"] = m.emissive_path;
    mj["alpha_is_transparency"] = m.alpha_is_transparency;
    mj["invert_alpha"] = m.invert_alpha;
    mj["alpha_mode"] = m.alpha_mode;
    mj["alpha_cutoff"] = m.alpha_cutoff;
    mj["alpha_scale"] = m.alpha_scale;
    mj["double_sided"] = m.double_sided;
    mj["emissive_intensity"] = m.emissive_intensity;
    mj["emissive_tint_with_agent"] = m.emissive_tint_with_agent;
    mj["tint_policy"] = m.tint_policy;
    mj["flip_normal_y"] = m.flip_normal_y;
    mj["shading_mode"] = m.shading_mode;
    mj["shadow_color"] = {m.shadow_color[0], m.shadow_color[1], m.shadow_color[2]};
    mj["shadow_threshold"] = m.shadow_threshold;
    mj["shadow_softness"] = m.shadow_softness;
    mj["rim_color"] = {m.rim_color[0], m.rim_color[1], m.rim_color[2]};
    mj["rim_strength"] = m.rim_strength;
    mj["rim_power"] = m.rim_power;
    mj["spec_strength"] = m.spec_strength;
    mj["spec_smoothness"] = m.spec_smoothness;
    mj["outline_enable"] = m.outline_enable;
    mj["outline_width"] = m.outline_width;
    mj["outline_color"] = {m.outline_color[0], m.outline_color[1], m.outline_color[2]};
    j["materials"].push_back(std::move(mj));
  }

  j["bendy_profiles"] = nlohmann::json::array();
  for (const auto& bp : proj.bendy_profiles) {
    j["bendy_profiles"].push_back({
        {"name", bp.name},
        {"enabled", bp.enabled},
        {"root_bones", bp.root_bones},
        {"ignore_bones", bp.ignore_bones},
        {"ignore_other_roots", bp.ignore_other_roots},
        {"pull", bp.pull},
        {"spring", bp.spring},
        {"damping", bp.damping},
        {"immobile", bp.immobile},
        {"gravity", bp.gravity},
        {"max_angle_deg", bp.max_angle_deg},
        {"max_radius", bp.max_radius},
        {"wind_strength", bp.wind_strength},
        {"collide_head", bp.collide_head},
        {"collide_chest", bp.collide_chest},
        {"collide_hips", bp.collide_hips},
        {"collide_padding", bp.collide_padding},
    });
  }

  j["levels"] = nlohmann::json::array();
  for (uint32_t t = 0; t < 5u; ++t) {
    nlohmann::json lj;
    lj["tier"] = t + 1u;
    lj["parts"] = nlohmann::json::array();
    for (const auto& p : proj.levels[t].parts) {
      nlohmann::json pj;
      pj["source_idx"] = p.source_idx;
      pj["mesh_idx"] = p.mesh_idx;
      pj["slot"] = p.slot;
      pj["visible"] = p.visible;
      pj["morph_weights"] = nlohmann::json::array();
      for (const auto& w : p.morph_weights) {
        pj["morph_weights"].push_back({{"target_id", w.target_id}, {"weight", w.weight}});
      }
      lj["parts"].push_back(std::move(pj));
    }
    j["levels"].push_back(std::move(lj));
  }
  return j;
}

std::string ComputeProjectFingerprint(const AgentProject& proj) {
  std::string fp = BuildProjectJson(proj, proj.thumbnail_path).dump();
  uint64_t h = 14695981039346656037ull;
  for (uint8_t b : proj.thumbnail_img.pixels) {
    h ^= b;
    h *= 1099511628211ull;
  }
  char tail[64];
  std::snprintf(tail, sizeof(tail), "|%ux%u:%016llX", proj.thumbnail_img.width,
                proj.thumbnail_img.height, static_cast<unsigned long long>(h));
  fp += tail;
  return fp;
}

bool SaveAgentProject(const AgentProject& proj, const std::string& path, std::string& err) {
  std::string save_thumb_path = proj.thumbnail_path;
  const fs::path p = Utf8ToPath(path);
  std::error_code ec;
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  if (save_thumb_path == "[viewport]" && !proj.thumbnail_img.pixels.empty()) {
    const fs::path sidecar = p.parent_path() / (PathToUtf8(p.stem()) + "_thumb.png");
    const std::string sidecar_u8 = PathToUtf8(sidecar);
    std::string terr;
    if (WritePngFile(sidecar_u8, proj.thumbnail_img, terr)) {
      save_thumb_path = sidecar_u8;
    } else {
      save_thumb_path.clear();
    }
  }
  const nlohmann::json j = BuildProjectJson(proj, save_thumb_path);

  std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) {
    err = "failed opening project file for write: " + path;
    return false;
  }
  try {
    ofs << j.dump(2);
  } catch (const nlohmann::json::exception& ex) {
    err = std::string("failed serializing project JSON: ") + ex.what();
    return false;
  }
  return ofs.good();
}

bool LoadAgentProject(const std::string& path, AgentProject& proj, std::string& err) {
  std::ifstream ifs(Utf8ToPath(path), std::ios::binary);
  if (!ifs.is_open()) {
    err = "cannot open project file: " + path;
    return false;
  }
  nlohmann::json j = nlohmann::json::parse(ifs, nullptr, false);
  if (j.is_discarded() || !j.is_object()) {
    err = "invalid project JSON: " + path;
    return false;
  }

  AgentProject np{};
  try {
  InitEmptyProject(np);
  const fs::path proj_dir = Utf8ToPath(path).parent_path();
  auto resolve_rel = [&](const std::string& raw) -> std::string {
    if (raw.empty() || raw == "[viewport]" || raw.rfind("[embedded]", 0) == 0) return raw;
    const fs::path rp = Utf8ToPath(raw);
    if (rp.is_relative() && !proj_dir.empty()) {
      return PathToUtf8((proj_dir / rp).lexically_normal());
    }
    return raw;
  };
  np.uuid = j.value("uuid", np.uuid);
  np.display_name = j.value("display_name", np.display_name);
  np.author = j.value("author", "");
  np.version = j.value("version", "1.0.0");
  np.description = j.value("description", "");
  np.fallback_head_id = std::clamp(j.value("fallback_head_id", 0), 0, 3);
  np.fallback_color_id = std::clamp(j.value("fallback_color_id", 0), 0, 3);
  np.fallback_argb =
      static_cast<uint32_t>(std::strtoul(j.value("fallback_argb", "FF273B61").c_str(), nullptr, 16));
  np.inherit_game_scale = j.value("inherit_game_scale", true);
  np.scale_override = j.value("scale_override", 1.0f);
  np.import_scale = j.value("import_scale", 1.0f);
  np.import_yaw_deg = j.value("import_yaw_deg", 0.0f);
  if (j.contains("import_offset") && j["import_offset"].is_array() &&
      j["import_offset"].size() == 3) {
    for (int i = 0; i < 3; ++i) np.import_offset[i] = j["import_offset"][i].get<float>();
  }
  np.preserve_proportions = j.value("preserve_proportions", true);
  np.retarget_arms_to_champ1 = j.value("retarget_arms_to_champ1", true);
  np.retarget_legs_to_champ1 = j.value("retarget_legs_to_champ1", true);
  np.retarget_limb_lengths = j.value("retarget_limb_lengths", false);
  np.retarget_spine_length = j.value("retarget_spine_length", false);
  np.manual_pose_align.spine_length_scale = j.value("align_spine_length_scale", 1.0f);
  np.manual_pose_align.arm_spread_deg = j.value("align_arm_spread_deg", 0.0f);
  np.manual_pose_align.arm_pitch_deg = j.value("align_arm_pitch_deg", 0.0f);
  np.manual_pose_align.leg_spread_deg = j.value("align_leg_spread_deg", 0.0f);
  np.manual_pose_align.leg_pitch_deg = j.value("align_leg_pitch_deg", 0.0f);
  np.manual_pose_align.knee_bend_deg = j.value("align_knee_bend_deg", 0.0f);
  np.manual_pose_align.foot_yaw_deg = j.value("align_foot_yaw_deg", 0.0f);
  np.evolution_mode = j.value("evolution_mode", 2);
  np.morph_transition_sec = j.value("morph_transition_sec", 0.35f);
  np.tex_max_dim = j.value("tex_max_dim", 1024);
  np.tex_quality = j.value("tex_quality", 1);
  np.allow_p2p_share = j.value("allow_p2p_share", true);
  np.include_unused_morphs = j.value("include_unused_morphs", false);
  {
    const std::string tp = resolve_rel(j.value("thumbnail_path", ""));
    if (!tp.empty() && tp != "[viewport]") {
      std::string terr;
      LoadProjectThumbnail(np, tp, terr);
    }
  }

  if (j.contains("sources") && j["sources"].is_array()) {
    for (const auto& sj : j["sources"]) {
      const std::string sp = resolve_rel(sj.value("path", ""));
      if (sp.empty()) continue;
      if (!AddFbxSource(np, sp, err)) return false;
      auto& bm = np.sources.back().data.bone_map;
      bm.fold_twist_bones = sj.value("fold_twist_bones", true);
      bm.fold_fingers_to_hand = sj.value("fold_fingers_to_hand", true);
      bm.protect_root_and_prop = sj.value("protect_root_and_prop", true);
      if (sj.contains("bone_map") && sj["bone_map"].is_array()) {
        const auto& arr = sj["bone_map"];
        for (size_t i = 0; i < arr.size() && i < bm.src_to_champ1.size(); ++i) {
          if (arr[i].is_number_integer()) {
            const int32_t v = arr[i].get<int32_t>();
            bm.src_to_champ1[i] =
                (v >= 0 && v < static_cast<int32_t>(kChamp1BoneCount)) ? v : -1;
          }
        }
      }
    }
  }

  if (j.contains("materials") && j["materials"].is_array()) {
    for (const auto& mj : j["materials"]) {
      const std::string mid = mj.value("id", "");
      for (auto& pm : np.materials) {
        if (pm.id != mid) continue;
        pm.display_name = mj.value("display_name", pm.display_name);
        pm.alpha_mode = std::clamp(mj.value("alpha_mode", pm.alpha_mode), 0, 2);
        pm.alpha_cutoff = mj.value("alpha_cutoff", pm.alpha_cutoff);
        pm.alpha_scale = mj.value("alpha_scale", pm.alpha_scale);
        pm.double_sided = mj.value("double_sided", pm.double_sided);
        pm.emissive_intensity = mj.value("emissive_intensity", pm.emissive_intensity);
        pm.emissive_tint_with_agent = mj.value("emissive_tint_with_agent", pm.emissive_tint_with_agent);
        pm.tint_policy = std::clamp(mj.value("tint_policy", pm.tint_policy), 0, 2);
        pm.flip_normal_y = mj.value("flip_normal_y", pm.flip_normal_y);
        if (mj.contains("alpha_is_transparency")) {
          const auto& ait = mj["alpha_is_transparency"];
          if (ait.is_boolean()) {
            pm.alpha_is_transparency = ait.get<bool>();
          } else if (ait.is_array() && !ait.empty() && ait[0].is_boolean()) {
            pm.alpha_is_transparency = ait[0].get<bool>();
          }
        }
        pm.invert_alpha = mj.value("invert_alpha", pm.invert_alpha);
        pm.shading_mode = std::clamp(mj.value("shading_mode", pm.shading_mode), 0, 1);
        auto load_rgb = [&](const char* key, float dst[3]) {
          if (mj.contains(key) && mj[key].is_array() && mj[key].size() >= 3u) {
            for (size_t c = 0; c < 3u; ++c) {
              if (mj[key][c].is_number()) dst[c] = mj[key][c].get<float>();
            }
          }
        };
        load_rgb("shadow_color", pm.shadow_color);
        pm.shadow_threshold = mj.value("shadow_threshold", pm.shadow_threshold);
        pm.shadow_softness = mj.value("shadow_softness", pm.shadow_softness);
        load_rgb("rim_color", pm.rim_color);
        pm.rim_strength = mj.value("rim_strength", pm.rim_strength);
        pm.rim_power = mj.value("rim_power", pm.rim_power);
        pm.spec_strength = mj.value("spec_strength", pm.spec_strength);
        pm.spec_smoothness = mj.value("spec_smoothness", pm.spec_smoothness);
        pm.outline_enable = mj.value("outline_enable", pm.outline_enable);
        pm.outline_width = mj.value("outline_width", pm.outline_width);
        load_rgb("outline_color", pm.outline_color);
        std::string tex_err;
        auto try_override = [&](const char* key, TexUsage u) {
          const std::string tp = resolve_rel(mj.value(key, ""));
          if (!tp.empty() && tp.rfind("[embedded]", 0) != 0) {
            ReloadMaterialTexture(pm, u, tp, tex_err);
          }
        };
        try_override("albedo_path", TexUsage::kAlbedo);
        try_override("normal_path", TexUsage::kNormal);
        try_override("mask_path", TexUsage::kMask);
        try_override("emissive_path", TexUsage::kEmissive);
      }
    }
  }

  if (j.contains("levels") && j["levels"].is_array()) {
    for (uint32_t t = 0; t < 5u; ++t) np.levels[t].parts.clear();
    for (const auto& lj : j["levels"]) {
      const uint32_t tier = lj.value("tier", 0u);
      if (tier < 1u || tier > 5u) continue;
      if (!lj.contains("parts") || !lj["parts"].is_array()) continue;
      for (const auto& pj : lj["parts"]) {
        LevelPartEntry pe{};
        pe.source_idx = pj.value("source_idx", 0);
        pe.mesh_idx = pj.value("mesh_idx", 0);
        pe.slot = pj.value("slot", "body");
        pe.visible = pj.value("visible", true);
        if (pj.contains("morph_weights") && pj["morph_weights"].is_array()) {
          for (const auto& wj : pj["morph_weights"]) {
            pe.morph_weights.push_back(
                LevelMorphWeight{wj.value("target_id", 0u), wj.value("weight", 0.0f)});
          }
        }
        np.levels[tier - 1u].parts.push_back(std::move(pe));
      }
    }
  }

  if (j.contains("bendy_profiles") && j["bendy_profiles"].is_array()) {
    for (const auto& bj : j["bendy_profiles"]) {
      BendyProfile bp{};
      bp.name = bj.value("name", "Profile");
      bp.enabled = bj.value("enabled", true);
      if (bj.contains("root_bones") && bj["root_bones"].is_array()) {
        for (const auto& r : bj["root_bones"]) {
          if (r.is_string()) bp.root_bones.push_back(r.get<std::string>());
        }
      }
      if (bj.contains("ignore_bones") && bj["ignore_bones"].is_array()) {
        for (const auto& ig : bj["ignore_bones"]) {
          if (ig.is_string()) bp.ignore_bones.push_back(ig.get<std::string>());
        }
      }
      bp.ignore_other_roots = bj.value("ignore_other_roots", true);
      bp.pull = bj.value("pull", 0.25f);
      bp.spring = bj.value("spring", 0.35f);
      bp.damping = bj.value("damping", 0.22f);
      bp.immobile = bj.value("immobile", 0.20f);
      bp.gravity = bj.value("gravity", 0.15f);
      bp.max_angle_deg = bj.value("max_angle_deg", 55.0f);
      bp.max_radius = bj.value("max_radius", 0.0f);
      bp.wind_strength = bj.value("wind_strength", 0.0f);
      bp.collide_head = bj.value("collide_head", false);
      bp.collide_chest = bj.value("collide_chest", false);
      bp.collide_hips = bj.value("collide_hips", false);
      bp.collide_padding = bj.value("collide_padding", 0.04f);
      np.bendy_profiles.push_back(std::move(bp));
    }
  }

  } catch (const nlohmann::json::exception& ex) {
    err = std::string("invalid project JSON field: ") + ex.what();
    return false;
  }

  RebakeAllMeshes(np);
  proj = std::move(np);
  return true;
}

bool ExportCd2AgentBundle(const AgentProject& proj, const std::string& out_path,
                          ExportReport& report, std::string& err,
                          const ExportOptions* opts) {
  if (proj.sources.empty()) {
    err = "add at least one FBX source before exporting";
    return false;
  }

  const bool compact = opts && opts->compact_p2p;
  const bool only_ref = compact || !opts || opts->only_referenced_meshes;
  const bool include_unused_morphs =
      !compact && ((opts && opts->include_unused_morphs) || proj.include_unused_morphs);
  const bool enforce = compact || (opts && opts->enforce_p2p_limits);

  int dim = std::clamp(proj.tex_max_dim, 64, 4096);
  if (compact) dim = std::min(dim, 512);
  if (opts && opts->override_max_dim > 0) dim = std::clamp(opts->override_max_dim, 64, 4096);

  int qual_i = std::clamp(proj.tex_quality, 0, 2);
  if (compact) qual_i = std::min(qual_i, 1);  // Balanced cap for faster/compact P2P encode
  if (opts && opts->override_quality >= 0) qual_i = std::clamp(opts->override_quality, 0, 2);

  ExportReport tmp{};
  const bool try_retry_256 = compact && dim > 256;
  if (try_retry_256) {
    // Pass 1: probe at requested compact dim without writing disk yet if we might retry at 256.
    if (!ExportCd2AgentSinglePass(proj, "", static_cast<uint32_t>(dim),
                                  static_cast<TexQuality>(qual_i), only_ref,
                                  include_unused_morphs, enforce, false, compact, tmp, err)) {
      return false;
    }
    if (!tmp.fits_p2p_cap) {
      dim = 256;
    }
  }

  if (!ExportCd2AgentSinglePass(proj, out_path, static_cast<uint32_t>(dim),
                                static_cast<TexQuality>(qual_i), only_ref,
                                include_unused_morphs, enforce, false, compact, report, err)) {
    return false;
  }

  char tag[64];
  if (!report.fits_p2p_cap) {
    std::snprintf(tag, sizeof(tag), "OVER 12 MiB P2P CAP");
  } else if (compact) {
    std::snprintf(tag, sizeof(tag), "P2P COMPACT %u", report.used_tex_dim);
  } else {
    std::snprintf(tag, sizeof(tag), "P2P OK");
  }
  char sum[288];
  std::snprintf(sum, sizeof(sum),
                "Exported %.2f MiB (%u mesh, %u morph, %u tex%s)  SHA-256: %.12s  [%s]",
                static_cast<double>(report.archive_bytes) / (1024.0 * 1024.0), report.mesh_count,
                report.morph_file_count, report.texture_count,
                report.has_thumbnail ? ", thumb" : "", report.sha256_hex.c_str(), tag);
  report.summary = sum;
  return true;
}

}  // namespace agent_builder
