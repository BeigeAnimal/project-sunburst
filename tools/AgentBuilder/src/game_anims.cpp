#include "game_anims.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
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

#include "miniz.h"

namespace agent_builder {

namespace {

namespace fs = std::filesystem;

inline uint16_t RdU16BE(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

inline uint32_t RdU32BE(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

inline uint32_t RdU32LE(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline float RdF32BE(const uint8_t* p) {
  const uint32_t u = RdU32BE(p);
  float f = 0.0f;
  std::memcpy(&f, &u, sizeof(f));
  return f;
}

float HalfToFloat(uint16_t h) {
  const uint32_t sign = (static_cast<uint32_t>(h & 0x8000u)) << 16;
  const uint32_t exp = (h >> 10) & 0x1Fu;
  const uint32_t mant = h & 0x03FFu;
  uint32_t out = 0u;
  if (exp == 0u) {
    if (mant == 0u) {
      out = sign;
    } else {
      uint32_t m = mant;
      int32_t e = -14;
      while ((m & 0x0400u) == 0u) {
        m <<= 1;
        --e;
      }
      m &= 0x03FFu;
      out = sign | (static_cast<uint32_t>(e + 127) << 23) | (m << 13);
    }
  } else if (exp == 31u) {
    out = sign | 0x7F800000u | (mant << 13);
  } else {
    out = sign | ((exp + 112u) << 23) | (mant << 13);
  }
  float f = 0.0f;
  std::memcpy(&f, &out, sizeof(f));
  return f;
}

inline float RdF16BE(const uint8_t* p) {
  return HalfToFloat(RdU16BE(p));
}

void QuatNormalize(float q[4]) {
  const float l2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
  if (std::isfinite(l2) && l2 > 1e-12f) {
    const float inv = 1.0f / std::sqrt(l2);
    q[0] *= inv; q[1] *= inv; q[2] *= inv; q[3] *= inv;
  } else {
    q[0] = 0.0f; q[1] = 0.0f; q[2] = 0.0f; q[3] = 1.0f;
  }
}

void QuatMul(const float a[4], const float b[4], float out[4]) {
  const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
  const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
  out[0] = aw * bx + ax * bw + ay * bz - az * by;
  out[1] = aw * by - ax * bz + ay * bw + az * bx;
  out[2] = aw * bz + ax * by - ay * bx + az * bw;
  out[3] = aw * bw - ax * bx - ay * by - az * bz;
}

void QuatRotateVec(const float q[4], const float v[3], float out[3]) {
  const float qv[4] = {v[0], v[1], v[2], 0.0f};
  const float qc[4] = {-q[0], -q[1], -q[2], q[3]};
  float t[4], r[4];
  QuatMul(q, qv, t);
  QuatMul(t, qc, r);
  out[0] = r[0]; out[1] = r[1]; out[2] = r[2];
}

void QuatSlerp(const float a[4], const float b_in[4], float t, float out[4]) {
  float b[4] = {b_in[0], b_in[1], b_in[2], b_in[3]};
  float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (dot < 0.0f) {
    dot = -dot;
    b[0] = -b[0]; b[1] = -b[1]; b[2] = -b[2]; b[3] = -b[3];
  }
  if (dot > 0.9995f) {
    for (int i = 0; i < 4; ++i) out[i] = a[i] + t * (b[i] - a[i]);
    QuatNormalize(out);
    return;
  }
  const float theta_0 = std::acos(std::clamp(dot, -1.0f, 1.0f));
  const float theta = theta_0 * t;
  const float sin_theta = std::sin(theta);
  const float sin_theta_0 = std::sin(theta_0);
  const float s0 = std::cos(theta) - dot * sin_theta / sin_theta_0;
  const float s1 = sin_theta / sin_theta_0;
  for (int i = 0; i < 4; ++i) out[i] = s0 * a[i] + s1 * b[i];
  QuatNormalize(out);
}

// Builds a row-major row-vector 4x4 matrix matching R(q) * v + t (so row3 = t, cols = R * basis).
void BuildRowVectorMatrix(const float q[4], const float t[3], float m[16]) {
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  const float xx = x * x, yy = y * y, zz = z * z;
  const float xy = x * y, xz = x * z, yz = y * z;
  const float wx = w * x, wy = w * y, wz = w * z;
  // Standard column-vector rotation matrix R:
  const float r00 = 1.0f - 2.0f * (yy + zz), r01 = 2.0f * (xy - wz),        r02 = 2.0f * (xz + wy);
  const float r10 = 2.0f * (xy + wz),        r11 = 1.0f - 2.0f * (xx + zz), r12 = 2.0f * (yz - wx);
  const float r20 = 2.0f * (xz - wy),        r21 = 2.0f * (yz + wx),        r22 = 1.0f - 2.0f * (xx + yy);
  // Transpose into row-vector layout (v * M):
  m[0] = r00; m[1] = r10; m[2] = r20;  m[3] = 0.0f;
  m[4] = r01; m[5] = r11; m[6] = r21;  m[7] = 0.0f;
  m[8] = r02; m[9] = r12; m[10] = r22; m[11] = 0.0f;
  m[12] = t[0]; m[13] = t[1]; m[14] = t[2]; m[15] = 1.0f;
}

void Mul4x4(const float a[16], const float b[16], float out[16]) {
  float r[16]{};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      float s = 0.0f;
      for (int k = 0; k < 4; ++k) s += a[i * 4 + k] * b[k * 4 + j];
      r[i * 4 + j] = s;
    }
  }
  std::memcpy(out, r, sizeof(r));
}

bool ExtractNamedPayload(const uint8_t* dff, size_t dff_size, size_t name_pos, size_t name_len,
                         const uint8_t*& out_ptr, uint32_t& out_size) {
  size_t p = name_pos + name_len + 1u + 16u;  // NUL + 16-byte GUID
  if (p + 4u > dff_size) return false;
  const uint32_t ext_len = RdU32LE(dff + p);
  if (ext_len > 65536u || p + 4u + ext_len + 14u > dff_size) return false;
  p += 4u + ext_len + 10u;
  const uint32_t sz = RdU32LE(dff + p);
  p += 4u;
  if (sz == 0u || sz > 4u * 1024u * 1024u || p + sz > dff_size) return false;
  out_ptr = dff + p;
  out_size = sz;
  return true;
}

const uint8_t* FindBytes(const uint8_t* hay, size_t hay_len, const char* needle, size_t start_off,
                         size_t& out_pos) {
  const size_t nlen = std::strlen(needle);
  if (nlen == 0 || start_off + nlen > hay_len) return nullptr;
  const uint8_t* found = std::search(hay + start_off, hay + hay_len, needle, needle + nlen);
  if (found == hay + hay_len) return nullptr;
  out_pos = static_cast<size_t>(found - hay);
  return found;
}

struct CuratedAnimDef {
  const char* asset_name;
  const char* label;
};

constexpr CuratedAnimDef kCuratedAnims[] = {
    {"MP1_CA001_001_BasePose", "Base Pose"},
    {"MP1_CA002_001_RdyStnd", "Ready Stand"},
    {"MP1_CA113_001_IdleA", "Idle A"},
    {"MP1_CA113_004_IdleB", "Idle B"},
    {"MP1_CA113_006_IdleC", "Idle C"},
    {"MP1_CA004_001_Wlk_Fwd", "Walk Fwd"},
    {"MP1_CA004_005_Wlk_L", "Walk Left"},
    {"MP1_CA004_002_Wlk_R", "Walk Right"},
    {"MP1_CA005_001_Run_Fwd", "Run Fwd"},
    {"MP1_CA006_001_Sprint", "Sprint"},
    {"MP1_SEG023_201_Cr", "Crouch"},
    {"MP1_SEG020_201_Jmp_Fwd_Lnch", "Jump Launch"},
    {"MP1_SEG020_204_Jmp_Fwd_Fall", "Jump Fall"},
    {"MP1_CA007_007_Jmp_Lnd", "Jump Land"},
    {"MP1_BTH054_201_AR_Aim", "AR Aim"},
    {"MP1_BTH054_202_AR_Fire", "AR Fire"},
    {"MP1_BTH054_204_AR_Reload", "AR Reload"},
    {"MP1_BTH600_201_H2H_1", "Melee 1"},
    {"MP1_BTH021_001_WingSuit_Glide", "WingSuit Glide"},
};

std::string CleanAnimDisplayName(const std::string& asset_name) {
  std::string s = asset_name;
  if (s.rfind("MP1_", 0) == 0) s = s.substr(4);
  std::replace(s.begin(), s.end(), '_', ' ');
  return s;
}

bool ParseBPanim(const uint8_t* data, uint32_t size, const std::string& asset_name,
                 GameAnimClip& out) {
  if (size < 20u) return false;
  const float duration = RdF32BE(data + 0x00);
  const uint8_t flags = data[0x06];
  const uint8_t bone_count = data[0x07];
  const uint32_t root_off = RdU32BE(data + 0x08);
  const uint32_t bone_tbl_off = RdU32BE(data + 0x0C);
  const uint32_t num_root_tracks = RdU32BE(data + 0x10);
  if (flags != 4u || bone_count != kChamp1BoneCount) return false;
  if (static_cast<uint64_t>(root_off) + static_cast<uint64_t>(num_root_tracks) * 8ull > size ||
      static_cast<uint64_t>(bone_tbl_off) + static_cast<uint64_t>(kChamp1BoneCount) * 4ull > size) {
    return false;
  }

  GameAnimClip clip{};
  clip.asset_name = asset_name;
  clip.display_name = CleanAnimDisplayName(asset_name);
  clip.duration = std::isfinite(duration) && duration > 0.0f ? duration : 0.0f;

  for (uint32_t ti = 0u; ti < num_root_tracks; ++ti) {
    const uint8_t* tr = data + root_off + ti * 8u;
    const uint16_t bidx = RdU16BE(tr + 0);
    const uint16_t kcnt = RdU16BE(tr + 2);
    const uint32_t koff = RdU32BE(tr + 4);
    if (bidx >= kChamp1BoneCount || koff + static_cast<uint64_t>(kcnt) * 8u > size) return false;
    auto& dst = clip.pos_keys[bidx];
    dst.resize(kcnt);
    for (uint16_t k = 0; k < kcnt; ++k) {
      const uint8_t* kp = data + koff + static_cast<size_t>(k) * 8u;
      dst[k].v[0] = RdF16BE(kp + 0);
      dst[k].v[1] = RdF16BE(kp + 2);
      dst[k].v[2] = RdF16BE(kp + 4);
      dst[k].t = RdF16BE(kp + 6);
      if (!std::isfinite(dst[k].v[0]) || !std::isfinite(dst[k].v[1]) ||
          !std::isfinite(dst[k].v[2]) || !std::isfinite(dst[k].t)) {
        return false;
      }
    }
  }

  uint32_t offs[kChamp1BoneCount]{};
  for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
    offs[b] = RdU32BE(data + bone_tbl_off + b * 4u);
    if (offs[b] >= size) return false;
    if (b > 0u && offs[b] <= offs[b - 1u]) return false;
  }

  for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
    const uint32_t end_off = (b + 1u < kChamp1BoneCount) ? offs[b + 1u] : size;
    const uint32_t span = end_off - offs[b];
    const uint32_t kcnt = span / 10u;
    if (kcnt == 0u) return false;
    auto& dst = clip.rot_keys[b];
    dst.resize(kcnt);
    for (uint32_t k = 0u; k < kcnt; ++k) {
      const uint8_t* kp = data + offs[b] + static_cast<size_t>(k) * 10u;
      dst[k].q[0] = RdF16BE(kp + 0);
      dst[k].q[1] = RdF16BE(kp + 2);
      dst[k].q[2] = RdF16BE(kp + 4);
      dst[k].q[3] = RdF16BE(kp + 6);
      dst[k].t = RdF16BE(kp + 8);
      if (!std::isfinite(dst[k].q[0]) || !std::isfinite(dst[k].q[1]) ||
          !std::isfinite(dst[k].q[2]) || !std::isfinite(dst[k].q[3]) ||
          !std::isfinite(dst[k].t)) {
        return false;
      }
      QuatNormalize(dst[k].q);
    }
  }

  out = std::move(clip);
  return true;
}

void SampleQuatTrack(const std::vector<AnimQuatKey>& keys, float t, float out_q[4]) {
  if (keys.empty()) {
    out_q[0] = 0.0f; out_q[1] = 0.0f; out_q[2] = 0.0f; out_q[3] = 1.0f;
    return;
  }
  if (keys.size() == 1u || t <= keys.front().t) {
    std::memcpy(out_q, keys.front().q, 4u * sizeof(float));
    return;
  }
  if (t >= keys.back().t) {
    std::memcpy(out_q, keys.back().q, 4u * sizeof(float));
    return;
  }
  size_t hi = 1u;
  while (hi < keys.size() && keys[hi].t < t) ++hi;
  const auto& k0 = keys[hi - 1u];
  const auto& k1 = keys[hi];
  const float dt = k1.t - k0.t;
  const float alpha = dt > 1e-6f ? std::clamp((t - k0.t) / dt, 0.0f, 1.0f) : 0.0f;
  QuatSlerp(k0.q, k1.q, alpha, out_q);
}

void SampleVecTrack(const std::vector<AnimVecKey>& keys, float t, float out_v[3]) {
  if (keys.size() == 1u || t <= keys.front().t) {
    std::memcpy(out_v, keys.front().v, 3u * sizeof(float));
    return;
  }
  if (t >= keys.back().t) {
    std::memcpy(out_v, keys.back().v, 3u * sizeof(float));
    return;
  }
  size_t hi = 1u;
  while (hi < keys.size() && keys[hi].t < t) ++hi;
  const auto& k0 = keys[hi - 1u];
  const auto& k1 = keys[hi];
  const float dt = k1.t - k0.t;
  const float alpha = dt > 1e-6f ? std::clamp((t - k0.t) / dt, 0.0f, 1.0f) : 0.0f;
  for (int i = 0; i < 3; ++i) out_v[i] = k0.v[i] + alpha * (k1.v[i] - k0.v[i]);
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

}  // namespace

bool GameAnimLibrary::AutoLoad(std::string& out_status) {
  std::vector<fs::path> candidates;
  wchar_t* env_dir = nullptr;
  size_t env_len = 0;
  if (_wdupenv_s(&env_dir, &env_len, L"CD2_GAME_DIR") == 0 && env_dir) {
    candidates.push_back(fs::path(env_dir) / L"Global.dff");
    std::free(env_dir);
  }

  wchar_t exe_buf[MAX_PATH * 2]{};
  if (GetModuleFileNameW(nullptr, exe_buf, static_cast<DWORD>(std::size(exe_buf))) > 0) {
    fs::path p = fs::path(exe_buf).parent_path();
    for (int i = 0; i < 6; ++i) {
      candidates.push_back(p / L"game" / L"Global.dff");
      candidates.push_back(p / L"Global.dff");
      if (!p.has_parent_path() || p == p.parent_path()) break;
      p = p.parent_path();
    }
  }

  std::error_code ec;
  fs::path cwd = fs::current_path(ec);
  if (!ec) {
    for (int i = 0; i < 4; ++i) {
      candidates.push_back(cwd / L"game" / L"Global.dff");
      candidates.push_back(cwd / L"Global.dff");
      if (!cwd.has_parent_path() || cwd == cwd.parent_path()) break;
      cwd = cwd.parent_path();
    }
  }

  for (const auto& cand : candidates) {
    std::error_code fe;
    if (fs::exists(cand, fe) && fs::is_regular_file(cand, fe)) {
      std::string err;
      if (LoadFromGlobalDff(PathToUtf8(cand), err)) {
        out_status = "Loaded " + std::to_string(clips_.size()) +
                     " in-game animations from Global.dff.";
        return true;
      }
      out_status = err;
      return false;
    }
  }
  out_status = "game/Global.dff not found (only A-Pose / T-Pose available).";
  return false;
}

bool GameAnimLibrary::LoadFromGlobalDff(const std::string& dff_path, std::string& out_error) {
  std::ifstream ifs(Utf8ToPath(dff_path), std::ios::binary | std::ios::ate);
  if (!ifs.is_open()) {
    out_error = "cannot open Global.dff: " + dff_path;
    return false;
  }
  const auto sz = ifs.tellg();
  if (sz <= 0 || static_cast<uint64_t>(sz) > 256ull * 1024ull * 1024ull) {
    out_error = "Global.dff size out of bounds";
    return false;
  }
  std::vector<uint8_t> comp(static_cast<size_t>(sz));
  ifs.seekg(0, std::ios::beg);
  if (!ifs.read(reinterpret_cast<char*>(comp.data()), sz)) {
    out_error = "failed reading Global.dff";
    return false;
  }

  size_t raw_size = 0;
  void* raw_ptr = tinfl_decompress_mem_to_heap(comp.data(), comp.size(), &raw_size,
                                                TINFL_FLAG_PARSE_ZLIB_HEADER);
  comp.clear();
  comp.shrink_to_fit();
  if (!raw_ptr || raw_size == 0) {
    if (raw_ptr) mz_free(raw_ptr);
    out_error = "failed decompressing Global.dff";
    return false;
  }
  struct HeapGuard {
    void* p;
    ~HeapGuard() { if (p) mz_free(p); }
  } guard{raw_ptr};
  const auto* dff = static_cast<const uint8_t*>(raw_ptr);

  // 1. Parse CHAMP1L5_Body.BASE_B_PANIM for canonical local rest offsets.
  const char* kBaseName = "CHAMP1L5_Body.BASE_B_PANIM";
  size_t base_pos = 0;
  if (!FindBytes(dff, raw_size, kBaseName, 0, base_pos)) {
    out_error = "CHAMP1L5_Body.BASE_B_PANIM not found in Global.dff";
    return false;
  }
  const uint8_t* base_payload = nullptr;
  uint32_t base_sz = 0u;
  if (!ExtractNamedPayload(dff, raw_size, base_pos, std::strlen(kBaseName), base_payload, base_sz) ||
      base_sz < 0x10u + kChamp1BoneCount * 4u) {
    out_error = "invalid CHAMP1L5_Body.BASE_B_PANIM payload";
    return false;
  }
  if (RdU32BE(base_payload) != kChamp1BoneCount) {
    out_error = "BASE_B_PANIM bone count mismatch";
    return false;
  }
  for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
    const uint32_t boff = RdU32BE(base_payload + 0x10u + b * 4u);
    if (static_cast<uint64_t>(boff) + 32ull > base_sz) {
      out_error = "BASE_B_PANIM bone offset out of bounds";
      return false;
    }
    for (int k = 0; k < 4; ++k) base_local_q_[b][k] = RdF32BE(base_payload + boff + k * 4u);
    for (int k = 0; k < 3; ++k) base_local_pos_[b][k] = RdF32BE(base_payload + boff + 16u + k * 4u);
  }

  // 2. Scan all MP1_*.B_PANIM player agent animations.
  std::vector<GameAnimClip> parsed;
  std::unordered_set<std::string> seen;
  const char* kExt = ".B_PANIM";
  const size_t ext_len = std::strlen(kExt);
  size_t cursor = 0u;
  while (cursor + 12u < raw_size) {
    size_t pos = 0u;
    if (!FindBytes(dff, raw_size, kExt, cursor, pos)) break;
    cursor = pos + ext_len;
    // Must be NUL-terminated right after ".B_PANIM".
    if (pos + ext_len >= raw_size || dff[pos + ext_len] != 0u) continue;
    size_t start = pos;
    while (start > 0u && pos - start < 96u) {
      const uint8_t ch = dff[start - 1u];
      const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                      (ch >= '0' && ch <= '9') || ch == '_';
      if (!ok) break;
      --start;
    }
    if (pos - start < 5u) continue;
    const std::string asset_name(reinterpret_cast<const char*>(dff + start), pos - start);
    if (asset_name.rfind("MP1_", 0) != 0) continue;
    if (!seen.insert(asset_name).second) continue;

    const uint8_t* payload = nullptr;
    uint32_t psz = 0u;
    if (!ExtractNamedPayload(dff, raw_size, start, (pos - start) + ext_len, payload, psz)) {
      continue;
    }
    GameAnimClip clip{};
    if (ParseBPanim(payload, psz, asset_name, clip)) {
      parsed.push_back(std::move(clip));
    }
  }

  if (parsed.empty()) {
    out_error = "no valid MP1_*.B_PANIM clips found in Global.dff";
    return false;
  }

  std::sort(parsed.begin(), parsed.end(),
            [](const GameAnimClip& a, const GameAnimClip& b) { return a.asset_name < b.asset_name; });

  std::vector<int> curated;
  for (const auto& def : kCuratedAnims) {
    for (size_t i = 0; i < parsed.size(); ++i) {
      if (parsed[i].asset_name == def.asset_name) {
        parsed[i].display_name = def.label;
        parsed[i].curated = true;
        curated.push_back(static_cast<int>(i));
        break;
      }
    }
  }

  clips_ = std::move(parsed);
  curated_indices_ = std::move(curated);
  source_path_ = dff_path;
  loaded_ = true;
  return true;
}

bool GameAnimLibrary::EvaluateClip(int clip_index, float time_sec,
                                   float out_pal[kChamp1BoneCount * 12],
                                   float out_joint_pos[kChamp1BoneCount * 3]) const {
  if (!loaded_ || clip_index < 0 || clip_index >= static_cast<int>(clips_.size())) return false;
  const auto& clip = clips_[clip_index];
  float t = 0.0f;
  if (clip.duration > 1e-4f) {
    t = std::fmod(std::max(0.0f, time_sec), clip.duration);
  }

  float wq[kChamp1BoneCount][4]{};
  float wp[kChamp1BoneCount][3]{};
  for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
    float lq[4]{0.0f, 0.0f, 0.0f, 1.0f};
    if (!clip.rot_keys[b].empty()) {
      SampleQuatTrack(clip.rot_keys[b], t, lq);
    } else {
      std::memcpy(lq, base_local_q_[b], 4u * sizeof(float));
    }

    float lp[3]{base_local_pos_[b][0], base_local_pos_[b][1], base_local_pos_[b][2]};
    if (!clip.pos_keys[b].empty()) {
      SampleVecTrack(clip.pos_keys[b], t, lp);
      if (b == 0u) {
        // Keep root horizontal travel in-place on the preview grid while preserving height.
        lp[0] = base_local_pos_[0][0];
        lp[2] = base_local_pos_[0][2];
      }
    }

    const int32_t p = kChamp1Bones[b].parent;
    if (p < 0) {
      std::memcpy(wq[b], lq, 4u * sizeof(float));
      std::memcpy(wp[b], lp, 3u * sizeof(float));
    } else {
      float rv[3]{};
      QuatRotateVec(wq[p], lp, rv);
      for (int k = 0; k < 3; ++k) wp[b][k] = wp[p][k] + rv[k];
      QuatMul(wq[p], lq, wq[b]);
      QuatNormalize(wq[b]);
    }

    out_joint_pos[b * 3 + 0] = wp[b][0];
    out_joint_pos[b * 3 + 1] = wp[b][1];
    out_joint_pos[b * 3 + 2] = wp[b][2];

    float model_now[16]{};
    float skin[16]{};
    BuildRowVectorMatrix(wq[b], wp[b], model_now);
    Mul4x4(kChamp1Bones[b].inv_bind, model_now, skin);

    // Transpose row-vector skin matrix into 3x4 row-major layout expected by kMeshVsHlsl.
    float* dst = out_pal + b * 12u;
    dst[0] = skin[0]; dst[1] = skin[4]; dst[2] = skin[8];   dst[3] = skin[12];
    dst[4] = skin[1]; dst[5] = skin[5]; dst[6] = skin[9];   dst[7] = skin[13];
    dst[8] = skin[2]; dst[9] = skin[6]; dst[10] = skin[10]; dst[11] = skin[14];
  }
  return true;
}

}  // namespace agent_builder
