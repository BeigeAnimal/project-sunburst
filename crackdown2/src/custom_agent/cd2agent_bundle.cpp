#include "custom_agent/cd2agent_bundle.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_set>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <nlohmann/json.hpp>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#include "miniz.c"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace crackdown2::custom_agent {

namespace {

std::filesystem::path Utf8ToPath(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring out(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
  return std::filesystem::path(std::move(out));
}

constexpr uint32_t kMagicCd2m = 0x4D324443u;  // "CD2M"
constexpr uint32_t kMagicCd2b = 0x42324443u;  // "CD2B"
constexpr uint32_t kMagicCd2c = 0x43324443u;  // "CD2C" (sealed cache)
constexpr uint32_t kMagicDds = 0x20534444u;   // "DDS "
constexpr uint32_t kFourCcDx10 = 0x30315844u; // "DX10"

constexpr uint16_t kCd2mFlagU16Indices = 1u << 1;
constexpr uint16_t kCd2mFlagU8BoneIndices = 1u << 2;
constexpr uint16_t kCd2mFlagRecomputeTangents = 1u << 3;
constexpr uint16_t kCd2mFlagDeltaIndices = 1u << 4;
constexpr uint16_t kCd2mFlagUvQ16 = 1u << 5;

void OctDecodeNormal(int16_t q0, int16_t q1, float out[3]) {
  float ox = std::clamp(static_cast<float>(q0) / 32767.0f, -1.0f, 1.0f);
  float oy = std::clamp(static_cast<float>(q1) / 32767.0f, -1.0f, 1.0f);
  const float oz = 1.0f - std::fabs(ox) - std::fabs(oy);
  if (oz < 0.0f) {
    const float px = ox;
    const float py = oy;
    ox = (1.0f - std::fabs(py)) * (px >= 0.0f ? 1.0f : -1.0f);
    oy = (1.0f - std::fabs(px)) * (py >= 0.0f ? 1.0f : -1.0f);
  }
  const float len = std::sqrt(ox * ox + oy * oy + oz * oz);
  if (len > 1e-6f) {
    out[0] = ox / len;
    out[1] = oy / len;
    out[2] = oz / len;
  } else {
    out[0] = 0.0f;
    out[1] = 1.0f;
    out[2] = 0.0f;
  }
}

void RecomputeMeshTangents(std::vector<Cd2Vertex>& verts, const std::vector<uint32_t>& indices) {
  auto norm3 = [](float v[3]) {
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f) {
      v[0] /= len;
      v[1] /= len;
      v[2] /= len;
    }
  };
  std::vector<float> tan1(verts.size() * 3u, 0.0f);
  std::vector<float> tan2(verts.size() * 3u, 0.0f);
  for (size_t i = 0; i + 2 < indices.size(); i += 3u) {
    const uint32_t i0 = indices[i + 0u];
    const uint32_t i1 = indices[i + 1u];
    const uint32_t i2 = indices[i + 2u];
    const auto& v0 = verts[i0];
    const auto& v1 = verts[i1];
    const auto& v2 = verts[i2];
    const float x1 = v1.pos[0] - v0.pos[0];
    const float y1 = v1.pos[1] - v0.pos[1];
    const float z1 = v1.pos[2] - v0.pos[2];
    const float x2 = v2.pos[0] - v0.pos[0];
    const float y2 = v2.pos[1] - v0.pos[1];
    const float z2 = v2.pos[2] - v0.pos[2];
    const float s1 = v1.uv0[0] - v0.uv0[0];
    const float t1 = v1.uv0[1] - v0.uv0[1];
    const float s2 = v2.uv0[0] - v0.uv0[0];
    const float t2 = v2.uv0[1] - v0.uv0[1];
    const float denom = s1 * t2 - s2 * t1;
    if (std::fabs(denom) < 1e-8f) continue;
    const float r = 1.0f / denom;
    const float tx = (t2 * x1 - t1 * x2) * r;
    const float ty = (t2 * y1 - t1 * y2) * r;
    const float tz = (t2 * z1 - t1 * z2) * r;
    const float bx = (s1 * x2 - s2 * x1) * r;
    const float by = (s1 * y2 - s2 * y1) * r;
    const float bz = (s1 * z2 - s2 * z1) * r;
    const uint32_t tri[3] = {i0, i1, i2};
    for (uint32_t idx : tri) {
      tan1[idx * 3u + 0u] += tx;
      tan1[idx * 3u + 1u] += ty;
      tan1[idx * 3u + 2u] += tz;
      tan2[idx * 3u + 0u] += bx;
      tan2[idx * 3u + 1u] += by;
      tan2[idx * 3u + 2u] += bz;
    }
  }
  for (size_t i = 0; i < verts.size(); ++i) {
    float n[3] = {verts[i].norm[0], verts[i].norm[1], verts[i].norm[2]};
    norm3(n);
    verts[i].norm[0] = n[0];
    verts[i].norm[1] = n[1];
    verts[i].norm[2] = n[2];
    const float* t = &tan1[i * 3u];
    const float ndott = n[0] * t[0] + n[1] * t[1] + n[2] * t[2];
    float ot[3] = {t[0] - n[0] * ndott, t[1] - n[1] * ndott, t[2] - n[2] * ndott};
    const float tlen = std::sqrt(ot[0] * ot[0] + ot[1] * ot[1] + ot[2] * ot[2]);
    if (tlen < 1e-6f) {
      if (std::fabs(n[1]) < 0.9f) {
        ot[0] = n[2];
        ot[1] = 0.0f;
        ot[2] = -n[0];
      } else {
        ot[0] = 1.0f;
        ot[1] = 0.0f;
        ot[2] = 0.0f;
      }
      const float dt = n[0] * ot[0] + n[1] * ot[1] + n[2] * ot[2];
      ot[0] -= n[0] * dt;
      ot[1] -= n[1] * dt;
      ot[2] -= n[2] * dt;
      norm3(ot);
      verts[i].tang[0] = ot[0];
      verts[i].tang[1] = ot[1];
      verts[i].tang[2] = ot[2];
      verts[i].tang[3] = 1.0f;
    } else {
      ot[0] /= tlen;
      ot[1] /= tlen;
      ot[2] /= tlen;
      const float cx = n[1] * ot[2] - n[2] * ot[1];
      const float cy = n[2] * ot[0] - n[0] * ot[2];
      const float cz = n[0] * ot[1] - n[1] * ot[0];
      const float* b = &tan2[i * 3u];
      verts[i].tang[0] = ot[0];
      verts[i].tang[1] = ot[1];
      verts[i].tang[2] = ot[2];
      verts[i].tang[3] = (cx * b[0] + cy * b[1] + cz * b[2]) < 0.0f ? -1.0f : 1.0f;
    }
  }
}

inline uint16_t RdU16(const uint8_t* p) {
  uint16_t v = 0;
  std::memcpy(&v, p, 2);
  return v;
}

inline uint32_t RdU32(const uint8_t* p) {
  uint32_t v = 0;
  std::memcpy(&v, p, 4);
  return v;
}

inline float RdF32(const uint8_t* p) {
  float v = 0.0f;
  std::memcpy(&v, p, 4);
  return v;
}

struct BundleLimits {
  uint32_t max_archive_bytes;
  uint32_t max_uncomp_bytes;
  uint32_t max_entries;
  uint32_t max_verts;
  uint32_t max_tris;
  uint32_t max_morphs;
  uint32_t max_deltas;
  uint32_t max_tex_dim;
};

constexpr BundleLimits kLocalLimits{
    kMaxLocalArchiveBytes, kMaxLocalUncompBytes, kMaxLocalEntries, kMaxVerticesPerMesh,
    kMaxTrisPerMesh,       kMaxMorphTargets,     kMaxDeltasPerMorph, kMaxTextureDim,
};
constexpr BundleLimits kP2pLimits{
    kMaxP2pArchiveBytes, kMaxP2pUncompBytes, kMaxP2pEntries, kMaxP2pVerticesPerMesh,
    kMaxP2pTrisPerMesh,  kMaxP2pMorphTargets, kMaxP2pDeltasPerMorph, kMaxP2pTextureDim,
};

bool ComputeSha256Hex(const std::vector<uint8_t>& data, std::string& out_hex) {
  uint8_t hash[32]{};
  if (!ComputeSha256Raw(data.data(), data.size(), hash)) return false;
  out_hex = BytesToHexLower(hash, sizeof(hash));
  return true;
}

bool IsSafeArchivePath(const std::string& raw) {
  if (raw.empty() || raw.size() > 240) return false;
  if (raw.front() == '/' || raw.front() == '\\') return false;
  if (raw.find(':') != std::string::npos) return false;
  if (raw.find('\\') != std::string::npos) return false;
  if (raw.find('\0') != std::string::npos) return false;
  size_t pos = 0;
  while (pos < raw.size()) {
    size_t slash = raw.find('/', pos);
    std::string_view part =
        slash == std::string::npos ? std::string_view(raw).substr(pos)
                                   : std::string_view(raw).substr(pos, slash - pos);
    if (part == "..") return false;
    if (slash == std::string::npos) break;
    pos = slash + 1;
  }
  return true;
}

bool ExtractEntryBytes(mz_zip_archive& zip, int index, std::vector<uint8_t>& out,
                       uint64_t& running_total, uint32_t max_uncomp, std::string& err) {
  mz_zip_archive_file_stat st{};
  if (!mz_zip_reader_file_stat(&zip, index, &st)) {
    err = "failed to stat zip entry";
    return false;
  }
  if (st.m_uncomp_size > max_uncomp || running_total + st.m_uncomp_size > max_uncomp) {
    err = "archive exceeds decompressed size limit";
    return false;
  }
  out.resize(static_cast<size_t>(st.m_uncomp_size));
  if (st.m_uncomp_size > 0 &&
      !mz_zip_reader_extract_to_mem(&zip, index, out.data(), out.size(), 0)) {
    err = std::string("failed to extract entry: ") + st.m_filename;
    return false;
  }
  running_total += st.m_uncomp_size;
  return true;
}

bool ParseCd2Mesh(const std::string& id, const std::vector<uint8_t>& bytes,
                  const BundleLimits& limits, Cd2MeshData& out, std::string& err) {
  if (bytes.size() < 80) {
    err = "cd2mesh truncated header: " + id;
    return false;
  }
  const uint8_t* p = bytes.data();
  const uint16_t version = RdU16(p + 0x04);
  if (RdU32(p + 0x00) != kMagicCd2m || (version != 1u && version != 2u)) {
    err = "cd2mesh bad magic/version: " + id;
    return false;
  }
  const uint16_t flags = RdU16(p + 0x06);
  if ((flags & 1u) != 0u) {
    err = "cd2mesh HAS_8_WEIGHTS not supported: " + id;
    return false;
  }
  const uint32_t vcount = RdU32(p + 0x08);
  const uint32_t f_0c = RdU32(p + 0x0C);
  const uint32_t icount = RdU32(p + 0x10);
  const uint32_t scount = RdU32(p + 0x14);
  const uint32_t bcount = RdU32(p + 0x18);
  const uint32_t vb_off = RdU32(p + 0x1C);
  const uint32_t ib_off = RdU32(p + 0x20);
  const uint32_t sm_off = RdU32(p + 0x24);
  const uint32_t f_28 = RdU32(p + 0x28);
  const uint32_t expected_crc = RdU32(p + 0x2C);

  if (vcount == 0 || vcount > limits.max_verts || icount == 0 || (icount % 3u) != 0u ||
      (icount / 3u) > limits.max_tris || scount == 0 || scount > 128u || bcount == 0 ||
      bcount > kMaxTotalBones) {
    err = "cd2mesh counts out of range: " + id + " (v=" + std::to_string(vcount) + "/" +
          std::to_string(limits.max_verts) + ", t=" + std::to_string(icount / 3u) + "/" +
          std::to_string(limits.max_tris) + ", s=" + std::to_string(scount) +
          ", b=" + std::to_string(bcount) + "/" + std::to_string(kMaxTotalBones) + ")";
    return false;
  }
  const uint64_t sm_bytes = static_cast<uint64_t>(scount) * 48u;

  out.id = id;
  out.bone_count = bcount;
  out.mesh_crc32 = expected_crc;
  for (int i = 0; i < 3; ++i) {
    out.bbox_min[i] = RdF32(p + 0x30 + i * 4);
    out.bbox_max[i] = RdF32(p + 0x3C + i * 4);
  }

  if (version == 1u) {
    if (f_0c != sizeof(Cd2Vertex)) {
      err = "cd2mesh v1 stride mismatch: " + id;
      return false;
    }
    const uint64_t vb_bytes = static_cast<uint64_t>(vcount) * f_0c;
    const uint64_t ib_bytes = static_cast<uint64_t>(icount) * sizeof(uint32_t);
    if (vb_off < 80u || static_cast<uint64_t>(vb_off) + vb_bytes > bytes.size() ||
        static_cast<uint64_t>(ib_off) + ib_bytes > bytes.size() ||
        static_cast<uint64_t>(sm_off) + sm_bytes > bytes.size()) {
      err = "cd2mesh section out of bounds: " + id;
      return false;
    }
    mz_ulong crc = mz_crc32(MZ_CRC32_INIT, p + vb_off, static_cast<size_t>(vb_bytes));
    crc = mz_crc32(crc, p + ib_off, static_cast<size_t>(ib_bytes));
    if (static_cast<uint32_t>(crc) != expected_crc) {
      err = "cd2mesh CRC32 mismatch: " + id;
      return false;
    }
    out.vertices.resize(vcount);
    std::memcpy(out.vertices.data(), p + vb_off, static_cast<size_t>(vb_bytes));
    out.indices.resize(icount);
    std::memcpy(out.indices.data(), p + ib_off, static_cast<size_t>(ib_bytes));
  } else {
    const bool u16_idx = (flags & kCd2mFlagU16Indices) != 0u;
    const bool u8_bones = (flags & kCd2mFlagU8BoneIndices) != 0u;
    const bool delta_idx = (flags & kCd2mFlagDeltaIndices) != 0u;
    const bool uv_q16 = (flags & kCd2mFlagUvQ16) != 0u;
    const bool recompute_tang = (flags & kCd2mFlagRecomputeTangents) != 0u;
    if (!delta_idx || !recompute_tang) {
      err = "cd2mesh v2 unsupported flag combination: " + id;
      return false;
    }
    const uint64_t exp_vb =
        (uv_q16 ? 16ull : 0ull) +
        static_cast<uint64_t>(vcount) * (6ull + 4ull + (uv_q16 ? 4ull : 8ull) +
                                         (u8_bones ? 4ull : 8ull) + 4ull);
    const uint64_t exp_ib = static_cast<uint64_t>(icount) * (u16_idx ? 2ull : 4ull);
    if (f_0c != exp_vb || f_28 != exp_ib || vb_off < 80u ||
        static_cast<uint64_t>(vb_off) + exp_vb > bytes.size() ||
        static_cast<uint64_t>(ib_off) + exp_ib > bytes.size() ||
        static_cast<uint64_t>(sm_off) + sm_bytes > bytes.size()) {
      err = "cd2mesh v2 section out of bounds: " + id;
      return false;
    }
    mz_ulong crc = mz_crc32(MZ_CRC32_INIT, p + vb_off, static_cast<size_t>(exp_vb));
    crc = mz_crc32(crc, p + ib_off, static_cast<size_t>(exp_ib));
    if (static_cast<uint32_t>(crc) != expected_crc) {
      err = "cd2mesh v2 CRC32 mismatch: " + id;
      return false;
    }

    const size_t n = vcount;
    const uint8_t* vb = p + vb_off;
    size_t cursor = 0u;
    float uv_min[2]{}, uv_max[2]{}, uv_span[2]{};
    if (uv_q16) {
      uv_min[0] = RdF32(vb + 0);
      uv_min[1] = RdF32(vb + 4);
      uv_max[0] = RdF32(vb + 8);
      uv_max[1] = RdF32(vb + 12);
      uv_span[0] = uv_max[0] - uv_min[0];
      uv_span[1] = uv_max[1] - uv_min[1];
      cursor = 16u;
    }
    const float pos_span[3] = {out.bbox_max[0] - out.bbox_min[0],
                               out.bbox_max[1] - out.bbox_min[1],
                               out.bbox_max[2] - out.bbox_min[2]};
    const uint8_t* px0 = vb + cursor;
    const uint8_t* px1 = px0 + n;
    const uint8_t* py0 = px1 + n;
    const uint8_t* py1 = py0 + n;
    const uint8_t* pz0 = py1 + n;
    const uint8_t* pz1 = pz0 + n;
    cursor += n * 6u;

    const uint8_t* nx0 = vb + cursor;
    const uint8_t* nx1 = nx0 + n;
    const uint8_t* ny0 = nx1 + n;
    const uint8_t* ny1 = ny0 + n;
    cursor += n * 4u;

    const uint8_t* uv_base = vb + cursor;
    cursor += n * (uv_q16 ? 4u : 8u);

    const uint8_t* bi_base = vb + cursor;
    cursor += n * (u8_bones ? 4u : 8u);

    const uint8_t* bw_base = vb + cursor;

    out.vertices.resize(n);
    for (size_t i = 0; i < n; ++i) {
      auto& v = out.vertices[i];
      const uint16_t qx = static_cast<uint16_t>(px0[i] | (static_cast<uint16_t>(px1[i]) << 8));
      const uint16_t qy = static_cast<uint16_t>(py0[i] | (static_cast<uint16_t>(py1[i]) << 8));
      const uint16_t qz = static_cast<uint16_t>(pz0[i] | (static_cast<uint16_t>(pz1[i]) << 8));
      v.pos[0] = out.bbox_min[0] + (static_cast<float>(qx) / 65535.0f) * pos_span[0];
      v.pos[1] = out.bbox_min[1] + (static_cast<float>(qy) / 65535.0f) * pos_span[1];
      v.pos[2] = out.bbox_min[2] + (static_cast<float>(qz) / 65535.0f) * pos_span[2];

      const int16_t ox = static_cast<int16_t>(
          static_cast<uint16_t>(nx0[i] | (static_cast<uint16_t>(nx1[i]) << 8)));
      const int16_t oy = static_cast<int16_t>(
          static_cast<uint16_t>(ny0[i] | (static_cast<uint16_t>(ny1[i]) << 8)));
      OctDecodeNormal(ox, oy, v.norm);

      if (uv_q16) {
        const uint16_t qu = static_cast<uint16_t>(
            uv_base[0 * n + i] | (static_cast<uint16_t>(uv_base[1 * n + i]) << 8));
        const uint16_t qv = static_cast<uint16_t>(
            uv_base[2 * n + i] | (static_cast<uint16_t>(uv_base[3 * n + i]) << 8));
        v.uv0[0] = uv_min[0] + (static_cast<float>(qu) / 65535.0f) * uv_span[0];
        v.uv0[1] = uv_min[1] + (static_cast<float>(qv) / 65535.0f) * uv_span[1];
      } else {
        uint32_t ub[2]{};
        for (int k = 0; k < 4; ++k) {
          ub[0] |= static_cast<uint32_t>(uv_base[static_cast<size_t>(k) * n + i]) << (k * 8);
          ub[1] |= static_cast<uint32_t>(uv_base[static_cast<size_t>(k + 4) * n + i]) << (k * 8);
        }
        std::memcpy(&v.uv0[0], &ub[0], 4);
        std::memcpy(&v.uv0[1], &ub[1], 4);
      }

      if (u8_bones) {
        for (int j = 0; j < 4; ++j) v.bone_indices[j] = bi_base[static_cast<size_t>(j) * n + i];
      } else {
        for (int j = 0; j < 4; ++j) {
          const uint8_t lo = bi_base[static_cast<size_t>(j * 2 + 0) * n + i];
          const uint8_t hi = bi_base[static_cast<size_t>(j * 2 + 1) * n + i];
          v.bone_indices[j] = static_cast<uint16_t>(lo | (static_cast<uint16_t>(hi) << 8));
        }
      }
      for (int j = 0; j < 4; ++j) v.bone_weights[j] = bw_base[static_cast<size_t>(j) * n + i];
      v.tang[0] = 1.0f;
      v.tang[1] = 0.0f;
      v.tang[2] = 0.0f;
      v.tang[3] = 1.0f;
      v.reserved = 0u;
    }

    const uint8_t* ib = p + ib_off;
    out.indices.resize(icount);
    if (u16_idx) {
      uint16_t prev = 0u;
      for (size_t i = 0; i < icount; ++i) {
        const uint16_t zz = static_cast<uint16_t>(ib[i] | (static_cast<uint16_t>(ib[icount + i]) << 8));
        const uint16_t u = static_cast<uint16_t>((zz >> 1) ^ static_cast<uint16_t>(0u - (zz & 1u)));
        prev = static_cast<uint16_t>(prev + u);
        out.indices[i] = prev;
      }
    } else {
      uint32_t prev = 0u;
      for (size_t i = 0; i < icount; ++i) {
        uint32_t zz = 0u;
        for (size_t b = 0; b < 4u; ++b) {
          zz |= static_cast<uint32_t>(ib[b * icount + i]) << (b * 8);
        }
        const uint32_t u = (zz >> 1) ^ (0u - (zz & 1u));
        prev += u;
        out.indices[i] = prev;
      }
    }
  }

  for (const auto& v : out.vertices) {
    for (int j = 0; j < 4; ++j) {
      if (v.bone_weights[j] > 0 && v.bone_indices[j] >= bcount) {
        err = "cd2mesh bone index out of range: " + id;
        return false;
      }
    }
  }
  for (uint32_t idx : out.indices) {
    if (idx >= vcount) {
      err = "cd2mesh vertex index out of range: " + id;
      return false;
    }
  }
  if (version == 2u) {
    RecomputeMeshTangents(out.vertices, out.indices);
  }

  out.submeshes.resize(scount);
  for (uint32_t i = 0; i < scount; ++i) {
    const uint8_t* s = p + sm_off + static_cast<size_t>(i) * 48u;
    auto& sm = out.submeshes[i];
    sm.index_start = RdU32(s + 0x00);
    sm.index_count = RdU32(s + 0x04);
    sm.material_index = RdU32(s + 0x08);
    sm.flags = RdU32(s + 0x0C);
    for (int k = 0; k < 3; ++k) {
      sm.bbox_min[k] = RdF32(s + 0x10 + k * 4);
      sm.bbox_max[k] = RdF32(s + 0x1C + k * 4);
    }
    if (static_cast<uint64_t>(sm.index_start) + sm.index_count > icount) {
      err = "cd2mesh submesh index range out of bounds: " + id;
      return false;
    }
  }
  return true;
}

bool ParseCd2Morph(const std::string& path, const std::vector<uint8_t>& bytes,
                   const Cd2MeshData& mesh, const BundleLimits& limits, Cd2MorphSet& out,
                   std::string& err) {
  if (bytes.size() < 32) {
    err = "cd2morph truncated header: " + path;
    return false;
  }
  const uint8_t* p = bytes.data();
  if (RdU32(p + 0x00) != kMagicCd2b || RdU16(p + 0x04) != 1u) {
    err = "cd2morph bad magic/version: " + path;
    return false;
  }
  const uint16_t flags = RdU16(p + 0x06);
  const bool has_dtang = (flags & 1u) != 0u;
  const uint32_t target_vc = RdU32(p + 0x08);
  const uint32_t target_crc = RdU32(p + 0x0C);
  const uint32_t tcount = RdU32(p + 0x10);
  const uint32_t t_off = RdU32(p + 0x14);
  const uint32_t d_off = RdU32(p + 0x18);
  const uint32_t dcount = RdU32(p + 0x1C);
  const uint32_t dstride = has_dtang ? 40u : 28u;

  if (target_vc != mesh.vertices.size() || target_crc != mesh.mesh_crc32) {
    err = "cd2morph topology/CRC mismatch against mesh " + mesh.id;
    return false;
  }
  if (tcount > limits.max_morphs || dcount > limits.max_deltas) {
    err = "cd2morph target/delta counts exceed limit: " + path;
    return false;
  }
  if (static_cast<uint64_t>(t_off) + static_cast<uint64_t>(tcount) * 48u > bytes.size() ||
      static_cast<uint64_t>(d_off) + static_cast<uint64_t>(dcount) * dstride > bytes.size()) {
    err = "cd2morph section out of bounds: " + path;
    return false;
  }

  out.vertex_count = target_vc;
  out.mesh_crc32 = target_crc;
  out.has_dtang = has_dtang;
  out.targets.resize(tcount);
  for (uint32_t i = 0; i < tcount; ++i) {
    const uint8_t* t = p + t_off + static_cast<size_t>(i) * 48u;
    auto& dst = out.targets[i];
    dst.target_id = RdU32(t + 0x00);
    dst.delta_start = RdU32(t + 0x04);
    dst.delta_count = RdU32(t + 0x08);
    dst.default_weight = RdF32(t + 0x0C);
    char nm[33]{};
    std::memcpy(nm, t + 0x10, 32);
    dst.name = nm;
    if (static_cast<uint64_t>(dst.delta_start) + dst.delta_count > dcount) {
      err = "cd2morph target delta range out of bounds: " + path;
      return false;
    }
  }
  out.deltas.resize(dcount);
  for (uint32_t i = 0; i < dcount; ++i) {
    const uint8_t* d = p + d_off + static_cast<size_t>(i) * dstride;
    auto& dst = out.deltas[i];
    dst.vertex_index = RdU32(d + 0x00);
    if (dst.vertex_index >= target_vc) {
      err = "cd2morph delta vertex_index out of range: " + path;
      return false;
    }
    for (int k = 0; k < 3; ++k) {
      dst.dpos[k] = RdF32(d + 0x04 + k * 4);
      dst.dnorm[k] = RdF32(d + 0x10 + k * 4);
      dst.dtang[k] = has_dtang ? RdF32(d + 0x1C + k * 4) : 0.0f;
    }
  }
  return true;
}

bool FormatPitchInfo(DXGI_FORMAT fmt, uint32_t w, uint32_t h, uint32_t& row_pitch,
                     uint32_t& slice_pitch) {
  switch (fmt) {
    case DXGI_FORMAT_BC4_UNORM:
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB: {
      const uint32_t bw = std::max(1u, (w + 3u) / 4u);
      const uint32_t bh = std::max(1u, (h + 3u) / 4u);
      row_pitch = bw * 8u;
      slice_pitch = row_pitch * bh;
      return true;
    }
    case DXGI_FORMAT_BC5_UNORM:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB: {
      const uint32_t bw = std::max(1u, (w + 3u) / 4u);
      const uint32_t bh = std::max(1u, (h + 3u) / 4u);
      row_pitch = bw * 16u;
      slice_pitch = row_pitch * bh;
      return true;
    }
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: {
      row_pitch = w * 4u;
      slice_pitch = row_pitch * h;
      return true;
    }
    default:
      return false;
  }
}

bool ParseDdsDx10(const std::string& path, const std::vector<uint8_t>& bytes,
                  const BundleLimits& limits, DdsTextureData& out, std::string& err) {
  if (bytes.size() < 148) {
    err = "dds too small for DX10 header: " + path;
    return false;
  }
  const uint8_t* p = bytes.data();
  if (RdU32(p) != kMagicDds || RdU32(p + 4) != 124u || RdU32(p + 84) != kFourCcDx10) {
    err = "dds requires DX10 extended header: " + path;
    return false;
  }
  const uint32_t height = RdU32(p + 12);
  const uint32_t width = RdU32(p + 16);
  const uint32_t mips = std::max(1u, RdU32(p + 28));
  const auto fmt = static_cast<DXGI_FORMAT>(RdU32(p + 128));
  if (width == 0 || height == 0 || width > limits.max_tex_dim || height > limits.max_tex_dim ||
      mips > 14u) {
    err = "dds dimensions/mips out of range: " + path;
    return false;
  }
  out.path = path;
  out.width = width;
  out.height = height;
  out.mip_count = mips;
  out.format = fmt;
  out.mips.clear();
  out.mips.reserve(mips);

  uint64_t offset = 0;
  uint32_t mw = width;
  uint32_t mh = height;
  for (uint32_t i = 0; i < mips; ++i) {
    uint32_t rp = 0, sp = 0;
    if (!FormatPitchInfo(fmt, mw, mh, rp, sp)) {
      err = "dds unsupported DXGI format in " + path;
      return false;
    }
    if (148ull + offset + sp > bytes.size()) {
      err = "dds pixel payload truncated: " + path;
      return false;
    }
    out.mips.push_back(DdsMipLevel{mw, mh, rp, sp, static_cast<uint32_t>(offset)});
    offset += sp;
    mw = std::max(1u, mw / 2u);
    mh = std::max(1u, mh / 2u);
  }
  out.pixels.assign(bytes.begin() + 148, bytes.begin() + 148 + static_cast<ptrdiff_t>(offset));
  return true;
}

AlphaMode ParseAlphaMode(const std::string& s) {
  if (s == "mask") return AlphaMode::kMask;
  if (s == "blend") return AlphaMode::kBlend;
  return AlphaMode::kOpaque;
}

TintPolicy ParseTintPolicy(const std::string& s) {
  if (s == "mask_r") return TintPolicy::kMaskR;
  if (s == "override_argb") return TintPolicy::kOverrideArgb;
  return TintPolicy::kNone;
}

}  // namespace

bool ComputeSha256Raw(const uint8_t* data, size_t size, uint8_t out_hash[32]) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;
  NTSTATUS st = BCryptHash(alg, nullptr, 0, const_cast<PUCHAR>(data), static_cast<ULONG>(size),
                           out_hash, 32);
  BCryptCloseAlgorithmProvider(alg, 0);
  return st == 0;
}

std::string BytesToHexLower(const uint8_t* data, size_t size) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.resize(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out[i * 2 + 0] = kHex[(data[i] >> 4) & 0xF];
    out[i * 2 + 1] = kHex[data[i] & 0xF];
  }
  return out;
}

bool HexToSha256Bytes(const std::string& hex, uint8_t out_hash[32]) {
  if (hex.size() != 64) return false;
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < 32; ++i) {
    int hi = nib(hex[i * 2]);
    int lo = nib(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    out_hash[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  return true;
}

bool DecodePngRgbaFromMemory(const std::vector<uint8_t>& png_bytes, uint32_t& out_w,
                             uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
  out_w = 0;
  out_h = 0;
  out_rgba.clear();
  if (png_bytes.empty() || png_bytes.size() > 4u * 1024u * 1024u) return false;

  thread_local bool t_com_init = false;
  if (!t_com_init) {
    const HRESULT chr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(chr) || chr == RPC_E_CHANGED_MODE) t_com_init = true;
  }

  using Microsoft::WRL::ComPtr;
  ComPtr<IWICImagingFactory> factory;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory))) ||
      !factory) {
    return false;
  }

  ComPtr<IWICStream> stream;
  if (FAILED(factory->CreateStream(&stream)) || !stream) return false;
  if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(png_bytes.data()),
                                          static_cast<DWORD>(png_bytes.size())))) {
    return false;
  }

  ComPtr<IWICBitmapDecoder> decoder;
  if (FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr,
                                              WICDecodeMetadataCacheOnDemand, &decoder)) ||
      !decoder) {
    return false;
  }

  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(decoder->GetFrame(0, &frame)) || !frame) return false;

  ComPtr<IWICFormatConverter> conv;
  if (FAILED(factory->CreateFormatConverter(&conv)) || !conv) return false;
  if (FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                              nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
    return false;
  }

  UINT w = 0, h = 0;
  if (FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0 || w > 512u || h > 512u) return false;

  const UINT stride = w * 4u;
  out_rgba.resize(static_cast<size_t>(stride) * h);
  if (FAILED(conv->CopyPixels(nullptr, stride, static_cast<UINT>(out_rgba.size()),
                              out_rgba.data()))) {
    out_rgba.clear();
    return false;
  }
  out_w = w;
  out_h = h;
  return true;
}

bool LoadCd2AgentSummary(const std::string& path, Cd2AgentSummary& out_summary,
                         std::string& out_error) {
  std::ifstream ifs(Utf8ToPath(path), std::ios::binary | std::ios::ate);
  if (!ifs.is_open()) {
    out_error = "cannot open bundle: " + path;
    return false;
  }
  const auto sz = ifs.tellg();
  if (sz <= 0 || static_cast<uint64_t>(sz) > kMaxLocalArchiveBytes) {
    out_error = "bundle size out of bounds";
    return false;
  }
  std::vector<uint8_t> archive(static_cast<size_t>(sz));
  ifs.seekg(0, std::ios::beg);
  if (!ifs.read(reinterpret_cast<char*>(archive.data()), sz)) {
    out_error = "failed reading bundle bytes";
    return false;
  }

  Cd2AgentSummary s{};
  s.path = path;
  s.file_size = static_cast<uint64_t>(sz);
  if (!ComputeSha256Hex(archive, s.sha256_hex)) {
    out_error = "failed computing SHA-256";
    return false;
  }

  mz_zip_archive zip{};
  if (!mz_zip_reader_init_mem(&zip, archive.data(), archive.size(), 0)) {
    out_error = "invalid zip archive";
    return false;
  }
  struct ZipGuard {
    mz_zip_archive* z;
    ~ZipGuard() { mz_zip_reader_end(z); }
  } guard{&zip};

  const mz_uint num_files = mz_zip_reader_get_num_files(&zip);
  if (num_files == 0 || num_files > kMaxLocalEntries) {
    out_error = "zip entry count out of range";
    return false;
  }

  int manifest_idx = -1;
  int default_thumb_idx = -1;
  std::unordered_map<std::string, int> entry_indices;
  std::unordered_set<std::string> lower_seen;
  for (mz_uint i = 0; i < num_files; ++i) {
    mz_zip_archive_file_stat st{};
    if (!mz_zip_reader_file_stat(&zip, i, &st)) {
      out_error = "failed to read zip stat";
      return false;
    }
    if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
    std::string nm = st.m_filename;
    if (!IsSafeArchivePath(nm)) {
      out_error = "unsafe path in archive: " + nm;
      return false;
    }
    std::string low = nm;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!lower_seen.insert(low).second) {
      out_error = "duplicate path in archive: " + nm;
      return false;
    }
    entry_indices.emplace(nm, static_cast<int>(i));
    if (nm == "manifest.json") manifest_idx = static_cast<int>(i);
    if (low == "thumbnail.png") default_thumb_idx = static_cast<int>(i);
  }
  if (manifest_idx < 0) {
    out_error = "missing manifest.json";
    return false;
  }

  uint64_t total_uncomp = 0;
  std::vector<uint8_t> manifest_bytes;
  if (!ExtractEntryBytes(zip, manifest_idx, manifest_bytes, total_uncomp, kMaxLocalUncompBytes,
                         out_error)) {
    return false;
  }

  nlohmann::json j = nlohmann::json::parse(manifest_bytes.begin(), manifest_bytes.end(), nullptr,
                                           false);
  if (j.is_discarded() || !j.is_object()) {
    out_error = "invalid manifest.json";
    return false;
  }
  try {
    if (j.value("schema_version", 0) != 1) {
      out_error = "unsupported schema_version";
      return false;
    }
    s.uuid = j.value("uuid", "");
    s.display_name = j.value("display_name", "Custom Agent");
    s.author = j.value("author", "");
    s.version = j.value("version", "1.0.0");
    if (j.contains("fallback") && j["fallback"].is_object()) {
      const auto& fb = j["fallback"];
      s.fallback_head_id = static_cast<uint8_t>(std::clamp<int>(fb.value("head_id", 0), 0, 3));
      s.fallback_color_id = static_cast<uint8_t>(std::clamp<int>(fb.value("color_id", 0), 0, 3));
      std::string argb_s = fb.value("argb", "FF273B61");
      s.fallback_argb = static_cast<uint32_t>(std::strtoul(argb_s.c_str(), nullptr, 16));
    }
    if (j.contains("evolution") && j["evolution"].is_object()) {
      s.evolution_mode = j["evolution"].value("mode", "mixed");
    }
    if (j.contains("co_op") && j["co_op"].is_object()) {
      s.allow_p2p_share = j["co_op"].value("allow_p2p_share", true);
    }
    int thumb_idx = default_thumb_idx;
    if (j.contains("thumbnail") && j["thumbnail"].is_string()) {
      const std::string tp = j["thumbnail"].get<std::string>();
      if (!tp.empty() && IsSafeArchivePath(tp)) {
        auto it = entry_indices.find(tp);
        if (it != entry_indices.end()) thumb_idx = it->second;
      }
    }
    if (thumb_idx >= 0) {
      std::vector<uint8_t> thumb_bytes;
      std::string thumb_err;
      uint64_t thumb_total = total_uncomp;
      if (ExtractEntryBytes(zip, thumb_idx, thumb_bytes, thumb_total,
                            total_uncomp + 4u * 1024u * 1024u, thumb_err)) {
        DecodePngRgbaFromMemory(thumb_bytes, s.thumb_width, s.thumb_height, s.thumb_rgba);
      }
    }
  } catch (const nlohmann::json::exception& ex) {
    out_error = std::string("invalid manifest.json field: ") + ex.what();
    return false;
  }
  out_summary = std::move(s);
  return true;
}

bool LoadCd2AgentBundle(const std::string& path, Cd2AgentBundle& out_bundle, std::string& out_error,
                        bool p2p_mode) {
  const BundleLimits& limits = p2p_mode ? kP2pLimits : kLocalLimits;
  std::ifstream ifs(Utf8ToPath(path), std::ios::binary | std::ios::ate);
  if (!ifs.is_open()) {
    out_error = "cannot open bundle: " + path;
    return false;
  }
  const auto sz = ifs.tellg();
  if (sz <= 0 || static_cast<uint64_t>(sz) > limits.max_archive_bytes) {
    out_error = "bundle size out of bounds";
    return false;
  }
  std::vector<uint8_t> archive(static_cast<size_t>(sz));
  ifs.seekg(0, std::ios::beg);
  if (!ifs.read(reinterpret_cast<char*>(archive.data()), sz)) {
    out_error = "failed reading bundle bytes";
    return false;
  }
  return LoadCd2AgentBundleFromMemory(archive.data(), archive.size(), path, out_bundle, out_error,
                                      p2p_mode);
}

bool LoadCd2AgentBundleFromMemory(const uint8_t* data, size_t size, const std::string& source_path,
                                  Cd2AgentBundle& out_bundle, std::string& out_error,
                                  bool p2p_mode) {
  const BundleLimits& limits = p2p_mode ? kP2pLimits : kLocalLimits;
  if (!data || size == 0u || size > limits.max_archive_bytes) {
    out_error = "bundle size out of bounds";
    return false;
  }
  if (size >= 4u && RdU32(data) == kMagicCd2c) {
    out_error = "sealed cache file cannot be opened directly";
    return false;
  }

  Cd2AgentBundle b{};
  b.source_path = source_path;
  uint8_t hash[32]{};
  if (!ComputeSha256Raw(data, size, hash)) {
    out_error = "failed computing SHA-256";
    return false;
  }
  b.sha256_hex = BytesToHexLower(hash, sizeof(hash));

  mz_zip_archive zip{};
  if (!mz_zip_reader_init_mem(&zip, data, size, 0)) {
    out_error = "invalid zip archive";
    return false;
  }
  struct ZipGuard {
    mz_zip_archive* z;
    ~ZipGuard() { mz_zip_reader_end(z); }
  } guard{&zip};

  const mz_uint num_files = mz_zip_reader_get_num_files(&zip);
  if (num_files == 0 || num_files > limits.max_entries) {
    out_error = "zip entry count out of range";
    return false;
  }

  std::unordered_map<std::string, int> entry_map;
  std::unordered_set<std::string> lower_seen;
  for (mz_uint i = 0; i < num_files; ++i) {
    mz_zip_archive_file_stat st{};
    if (!mz_zip_reader_file_stat(&zip, i, &st)) {
      out_error = "failed to read zip stat";
      return false;
    }
    if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
    std::string nm = st.m_filename;
    if (!IsSafeArchivePath(nm)) {
      out_error = "unsafe path in archive: " + nm;
      return false;
    }
    std::string low = nm;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!lower_seen.insert(low).second) {
      out_error = "duplicate path in archive: " + nm;
      return false;
    }
    entry_map[nm] = static_cast<int>(i);
  }

  auto find_entry = [&](const std::string& name) -> int {
    auto it = entry_map.find(name);
    return it == entry_map.end() ? -1 : it->second;
  };

  uint64_t total_uncomp = 0;
  const int manifest_idx = find_entry("manifest.json");
  if (manifest_idx < 0) {
    out_error = "missing manifest.json";
    return false;
  }
  std::vector<uint8_t> manifest_bytes;
  if (!ExtractEntryBytes(zip, manifest_idx, manifest_bytes, total_uncomp, limits.max_uncomp_bytes,
                         out_error)) {
    return false;
  }

  nlohmann::json j = nlohmann::json::parse(manifest_bytes.begin(), manifest_bytes.end(), nullptr,
                                           false);
  if (j.is_discarded() || !j.is_object()) {
    out_error = "invalid manifest.json";
    return false;
  }
  try {
  if (j.value("schema_version", 0) != 1) {
    out_error = "unsupported schema_version";
    return false;
  }
  b.uuid = j.value("uuid", "");
  b.display_name = j.value("display_name", "Custom Agent");
  b.author = j.value("author", "");
  b.version = j.value("version", "1.0.0");

  if (j.contains("fallback") && j["fallback"].is_object()) {
    const auto& fb = j["fallback"];
    b.fallback_head_id = static_cast<uint8_t>(std::clamp<int>(fb.value("head_id", 0), 0, 3));
    b.fallback_color_id = static_cast<uint8_t>(std::clamp<int>(fb.value("color_id", 0), 0, 3));
    b.fallback_color_guid = fb.value("color_guid", "");
    std::string argb_s = fb.value("argb", "FF273B61");
    b.fallback_argb = static_cast<uint32_t>(std::strtoul(argb_s.c_str(), nullptr, 16));
  }
  if (j.contains("rig") && j["rig"].is_object()) {
    const auto& rg = j["rig"];
    b.inherit_game_scale = rg.value("inherit_game_scale", true);
    b.scale_override = rg.value("scale_override", 1.0f);
    if (rg.contains("bone_positions") && rg["bone_positions"].is_array() &&
        rg["bone_positions"].size() == kCanonicalBoneCount) {
      bool valid_bp = true;
      for (uint32_t bi = 0u; bi < kCanonicalBoneCount && valid_bp; ++bi) {
        const auto& entry = rg["bone_positions"][bi];
        if (!entry.is_array() || entry.size() != 3u) { valid_bp = false; break; }
        for (int k = 0; k < 3; ++k) {
          if (!entry[k].is_number()) { valid_bp = false; break; }
          const float v = entry[k].get<float>();
          if (!std::isfinite(v) || std::fabs(v) > 10.0f) { valid_bp = false; break; }
          b.rest_bone_pos[bi * 3u + k] = v;
        }
      }
      b.has_rest_bone_pos = valid_bp;
    }
    if (rg.contains("bendy_profiles") && rg["bendy_profiles"].is_array() &&
        rg["bendy_profiles"].size() <= 64u) {
      for (const auto& bj : rg["bendy_profiles"]) {
        if (!bj.is_object()) continue;
        BendyProfileDef pr{};
        pr.enabled = bj.value("enabled", true);
        pr.pull = std::clamp(bj.value("pull", 0.25f), 0.0f, 1.0f);
        pr.spring = std::clamp(bj.value("spring", 0.35f), 0.0f, 1.0f);
        pr.damping = std::clamp(bj.value("damping", 0.22f), 0.0f, 1.0f);
        pr.immobile = std::clamp(bj.value("immobile", 0.20f), 0.0f, 1.0f);
        pr.gravity = std::clamp(bj.value("gravity", 0.15f), -1.0f, 1.0f);
        pr.max_angle_deg = std::clamp(bj.value("max_angle_deg", 55.0f), 0.0f, 175.0f);
        pr.max_radius = std::clamp(bj.value("max_radius", 0.0f), 0.0f, 0.5f);
        pr.wind_strength = std::clamp(bj.value("wind_strength", 0.0f), 0.0f, 1.0f);
        pr.collide_head = bj.value("collide_head", false);
        pr.collide_chest = bj.value("collide_chest", false);
        pr.collide_hips = bj.value("collide_hips", false);
        pr.collide_padding = std::clamp(bj.value("collide_padding", 0.04f), 0.0f, 0.25f);
        b.bendy_profiles.push_back(pr);
      }
    }
    if (rg.contains("extra_bones") && rg["extra_bones"].is_array() &&
        !b.bendy_profiles.empty()) {
      for (const auto& ej : rg["extra_bones"]) {
        if (b.extra_bones.size() >= kMaxExtraBones) break;
        if (!ej.is_object()) continue;
        const uint32_t bi = ej.value("bone_idx", 0u);
        const uint32_t pi = ej.value("parent_bone_idx", 0u);
        const int32_t prof = ej.value("profile_idx", 0);
        if (bi < kCanonicalBoneCount || bi >= kMaxTotalBones || pi >= bi) continue;
        if (prof < 0 || prof >= static_cast<int32_t>(b.bendy_profiles.size())) continue;
        if (!ej.contains("rest_pos") || !ej["rest_pos"].is_array() || ej["rest_pos"].size() != 3u ||
            !ej.contains("tip_pos") || !ej["tip_pos"].is_array() || ej["tip_pos"].size() != 3u) {
          continue;
        }
        ExtraBoneDef eb{};
        eb.bone_idx = static_cast<uint16_t>(bi);
        eb.parent_bone_idx = static_cast<uint16_t>(pi);
        eb.profile_idx = prof;
        eb.is_root = ej.value("is_root", false);
        bool finite_ok = true;
        for (int k = 0; k < 3; ++k) {
          if (!ej["rest_pos"][k].is_number() || !ej["tip_pos"][k].is_number()) {
            finite_ok = false; break;
          }
          eb.rest_pos[k] = ej["rest_pos"][k].get<float>();
          eb.tip_pos[k] = ej["tip_pos"][k].get<float>();
          if (!std::isfinite(eb.rest_pos[k]) || !std::isfinite(eb.tip_pos[k]) ||
              std::fabs(eb.rest_pos[k]) > 10.0f || std::fabs(eb.tip_pos[k]) > 10.0f) {
            finite_ok = false; break;
          }
        }
        if (!finite_ok) continue;
        const float dx = eb.tip_pos[0] - eb.rest_pos[0];
        const float dy = eb.tip_pos[1] - eb.rest_pos[1];
        const float dz = eb.tip_pos[2] - eb.rest_pos[2];
        eb.seg_len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!std::isfinite(eb.seg_len) || eb.seg_len < 1e-3f) eb.seg_len = 0.06f;
        b.extra_bones.push_back(eb);
      }
    }
  }
  if (j.contains("evolution") && j["evolution"].is_object()) {
    const auto& ev = j["evolution"];
    b.morph_transition_sec = std::clamp(ev.value("morph_transition_sec", 0.35f), 0.0f, 5.0f);
    b.evolution_driver = ev.value("driver", "armor_lv");
  }
  if (j.contains("co_op") && j["co_op"].is_object()) {
    b.allow_p2p_share = j["co_op"].value("allow_p2p_share", true);
  }

  auto load_tex = [&](const std::string& tpath) -> bool {
    if (tpath.empty() || b.textures.contains(tpath)) return true;
    int ti = find_entry(tpath);
    if (ti < 0) {
      out_error = "missing texture: " + tpath;
      return false;
    }
    std::vector<uint8_t> tbytes;
    if (!ExtractEntryBytes(zip, ti, tbytes, total_uncomp, limits.max_uncomp_bytes, out_error)) {
      return false;
    }
    DdsTextureData tex{};
    if (!ParseDdsDx10(tpath, tbytes, limits, tex, out_error)) return false;
    b.textures.emplace(tpath, std::move(tex));
    return true;
  };

  if (j.contains("materials") && j["materials"].is_array()) {
    for (const auto& mj : j["materials"]) {
      MaterialDef m{};
      m.id = mj.value("id", "");
      if (mj.contains("albedo") && mj["albedo"].is_string()) m.albedo_path = mj["albedo"].get<std::string>();
      if (mj.contains("normal") && mj["normal"].is_string()) m.normal_path = mj["normal"].get<std::string>();
      if (mj.contains("mask") && mj["mask"].is_string()) m.mask_path = mj["mask"].get<std::string>();
      if (mj.contains("emissive") && mj["emissive"].is_string()) m.emissive_path = mj["emissive"].get<std::string>();
      m.alpha_mode = ParseAlphaMode(mj.value("alpha_mode", "opaque"));
      m.alpha_cutoff = std::clamp(mj.value("alpha_cutoff", 0.5f), 0.0f, 1.0f);
      m.alpha_scale = std::clamp(mj.value("alpha_scale", 1.0f), 0.0f, 1.0f);
      m.double_sided = mj.value("double_sided", false);
      m.emissive_intensity = std::clamp(mj.value("emissive_intensity", 1.0f), 0.0f, 10.0f);
      if (!std::isfinite(m.emissive_intensity)) m.emissive_intensity = 1.0f;
      m.emissive_tint_with_agent = mj.value("emissive_tint_with_agent", false);
      m.tint_policy = ParseTintPolicy(mj.value("tint_policy", "none"));
      const std::string sm = mj.value("shading_mode", "standard");
      m.shading_mode = (sm == "toon" || sm == "cel") ? ShadingMode::kToon : ShadingMode::kStandard;
      auto read_rgb = [&](const char* key, float dst[3]) {
        if (mj.contains(key) && mj[key].is_array() && mj[key].size() >= 3u) {
          for (size_t c = 0; c < 3u; ++c) {
            if (mj[key][c].is_number()) dst[c] = std::clamp(mj[key][c].get<float>(), 0.0f, 2.0f);
          }
        }
      };
      read_rgb("shadow_color", m.shadow_color);
      m.shadow_threshold = std::clamp(mj.value("shadow_threshold", 0.50f), 0.0f, 1.0f);
      m.shadow_softness = std::clamp(mj.value("shadow_softness", 0.08f), 0.005f, 0.5f);
      read_rgb("rim_color", m.rim_color);
      m.rim_strength = std::clamp(mj.value("rim_strength", 0.05f), 0.0f, 2.0f);
      m.rim_power = std::clamp(mj.value("rim_power", 4.0f), 1.0f, 16.0f);
      m.spec_strength = std::clamp(mj.value("spec_strength", 0.01f), 0.0f, 2.0f);
      m.spec_smoothness = std::clamp(mj.value("spec_smoothness", 0.50f), 0.05f, 0.99f);
      m.outline_enable = mj.value("outline_enable", false);
      m.outline_width = std::clamp(mj.value("outline_width", 0.0025f), 0.0f, 0.02f);
      read_rgb("outline_color", m.outline_color);
      if (!load_tex(m.albedo_path) || !load_tex(m.normal_path) || !load_tex(m.mask_path) ||
          !load_tex(m.emissive_path)) {
        return false;
      }
      b.materials.push_back(std::move(m));
    }
  }

  if (!j.contains("meshes") || !j["meshes"].is_array() || j["meshes"].empty()) {
    out_error = "manifest missing meshes array";
    return false;
  }
  for (const auto& mj : j["meshes"]) {
    const std::string id = mj.value("id", "");
    const std::string mpath = mj.value("path", "");
    const int mi = find_entry(mpath);
    if (id.empty() || mi < 0) {
      out_error = "missing mesh entry: " + mpath;
      return false;
    }
    std::vector<uint8_t> mbytes;
    if (!ExtractEntryBytes(zip, mi, mbytes, total_uncomp, limits.max_uncomp_bytes, out_error)) {
      return false;
    }
    Cd2MeshData md{};
    if (!ParseCd2Mesh(id, mbytes, limits, md, out_error)) return false;
    for (const auto& sm : md.submeshes) {
      if (sm.material_index >= b.materials.size()) {
        out_error = "submesh material_index out of range in " + id;
        return false;
      }
    }
    if (mj.contains("morphs") && mj["morphs"].is_string()) {
      const std::string bpath = mj["morphs"].get<std::string>();
      if (!bpath.empty()) {
        const int bi = find_entry(bpath);
        if (bi < 0) {
          out_error = "missing morph entry: " + bpath;
          return false;
        }
        std::vector<uint8_t> bbytes;
        if (!ExtractEntryBytes(zip, bi, bbytes, total_uncomp, limits.max_uncomp_bytes, out_error)) {
          return false;
        }
        if (!ParseCd2Morph(bpath, bbytes, md, limits, md.morphs, out_error)) return false;
        md.has_morphs = true;
      }
    }
    b.mesh_index_by_id[id] = static_cast<uint32_t>(b.meshes.size());
    b.meshes.push_back(std::move(md));
  }

  for (uint32_t i = 0; i < 5u; ++i) b.levels[i].tier = i + 1u;
  if (j.contains("levels") && j["levels"].is_array()) {
    for (const auto& lj : j["levels"]) {
      const uint32_t tier = lj.value("tier", 0u);
      if (tier < 1u || tier > 5u) continue;
      auto& lvl = b.levels[tier - 1u];
      lvl.parts.clear();
      if (lj.contains("parts") && lj["parts"].is_array()) {
        for (const auto& pj : lj["parts"]) {
          LevelPartDef pd{};
          pd.mesh_id = pj.value("mesh_id", "");
          pd.slot = pj.value("slot", "body");
          pd.visible = pj.value("visible", true);
          if (!b.mesh_index_by_id.contains(pd.mesh_id)) {
            out_error = "level references unknown mesh_id: " + pd.mesh_id;
            return false;
          }
          if (pj.contains("morph_weights") && pj["morph_weights"].is_array()) {
            for (const auto& wj : pj["morph_weights"]) {
              pd.morph_weights.push_back(
                  MorphWeightDef{wj.value("target_id", 0u), wj.value("weight", 0.0f)});
            }
          }
          lvl.parts.push_back(std::move(pd));
        }
      }
    }
  }

  } catch (const nlohmann::json::exception& ex) {
    out_error = std::string("invalid manifest.json field: ") + ex.what();
    return false;
  }

  out_bundle = std::move(b);
  return true;
}

}  // namespace crackdown2::custom_agent
