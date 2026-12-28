#include "bone_mapper.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace agent_builder {

namespace {

std::string NormalizeBoneName(const std::string& raw) {
  std::string s = raw;
  // Strip common namespaces/prefixes before colon or dot.
  if (auto pos = s.rfind(':'); pos != std::string::npos && pos + 1 < s.size()) {
    s = s.substr(pos + 1);
  }
  if (auto pos = s.rfind('|'); pos != std::string::npos && pos + 1 < s.size()) {
    s = s.substr(pos + 1);
  }

  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    if (c == ' ' || c == '-' || c == '.' || c == '_') continue;
    out.push_back(static_cast<char>(std::tolower(c)));
  }

  auto strip_prefix = [&](const char* pfx) {
    const size_t n = std::strlen(pfx);
    if (out.size() > n && out.rfind(pfx, 0) == 0) out = out.substr(n);
  };
  strip_prefix("valvebipedbip01");
  strip_prefix("valvebiped");
  strip_prefix("mixamorig");
  strip_prefix("bip001");
  strip_prefix("bip01");
  strip_prefix("def");
  strip_prefix("j");
  strip_prefix("bone");
  return out;
}

int DetectSide(const std::string& raw, std::string& out_base) {
  // Returns -1 = unknown, 0 = left, 1 = right.
  std::string n = raw;
  if (auto pos = n.rfind(':'); pos != std::string::npos && pos + 1 < n.size()) {
    n = n.substr(pos + 1);
  }
  for (char& c : n) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    if (c == '-' || c == '.' || c == ' ') c = '_';
  }
  auto strip_ns = [&](const char* pfx) {
    const size_t len = std::strlen(pfx);
    if (n.size() > len && n.rfind(pfx, 0) == 0) n = n.substr(len);
  };
  strip_ns("valvebiped_bip01_");
  strip_ns("valvebiped_");
  strip_ns("mixamorig_");
  strip_ns("bip001_");
  strip_ns("bip01_");
  strip_ns("def_");
  strip_ns("org_");
  strip_ns("mch_");
  strip_ns("j_");

  int side = -1;
  if (n.rfind("left_", 0) == 0) {
    side = 0;
    n = n.substr(5);
  } else if (n.rfind("right_", 0) == 0) {
    side = 1;
    n = n.substr(6);
  } else if (n.rfind("l_", 0) == 0) {
    side = 0;
    n = n.substr(2);
  } else if (n.rfind("r_", 0) == 0) {
    side = 1;
    n = n.substr(2);
  } else if (n.size() > 2 && n.substr(n.size() - 2) == "_l") {
    side = 0;
    n = n.substr(0, n.size() - 2);
  } else if (n.size() > 2 && n.substr(n.size() - 2) == "_r") {
    side = 1;
    n = n.substr(0, n.size() - 2);
  } else if (n.size() > 5 && n.substr(n.size() - 5) == "_left") {
    side = 0;
    n = n.substr(0, n.size() - 5);
  } else if (n.size() > 6 && n.substr(n.size() - 6) == "_right") {
    side = 1;
    n = n.substr(0, n.size() - 6);
  } else if (n.rfind("left", 0) == 0 && n.size() > 4) {
    side = 0;
    n = n.substr(4);
  } else if (n.rfind("right", 0) == 0 && n.size() > 5) {
    side = 1;
    n = n.substr(5);
  }

  std::string compact;
  for (char c : n) {
    if (c != '_') compact.push_back(c);
  }
  if (side < 0) {
    if (compact.size() > 4 && compact.substr(compact.size() - 4) == "left") {
      side = 0;
      compact = compact.substr(0, compact.size() - 4);
    } else if (compact.size() > 5 && compact.substr(compact.size() - 5) == "right") {
      side = 1;
      compact = compact.substr(0, compact.size() - 5);
    }
  }
  out_base = compact;
  return side;
}

int32_t MatchExactChamp1(const std::string& raw) {
  const std::string n = NormalizeBoneName(raw);
  for (uint32_t i = 0; i < kChamp1BoneCount; ++i) {
    if (n == NormalizeBoneName(kChamp1Bones[i].label)) return static_cast<int32_t>(i);
  }
  return -1;
}

int32_t MatchHeuristicNonFinger(const std::string& raw) {
  if (int32_t exact = MatchExactChamp1(raw); exact >= 0) {
    // Reject exact finger matches in pass 1 so pass 2 enforces hand-hierarchy checks.
    const bool is_finger = (exact >= 20 && exact <= 31) || (exact >= 41 && exact <= 52);
    if (!is_finger) return exact;
  }

  std::string base;
  const int side = DetectSide(raw, base);
  const std::string full = NormalizeBoneName(raw);

  // Center / axial bones.
  if (side < 0) {
    if (full == "root" || full == "armature" || full == "hipsroot" || full == "master") return 0;
    if (full == "pelvis" || full == "hips" || full == "hip" || full == "cog" ||
        full == "waistroot" || base == "pelvis" || base == "hips")
      return 1;
    if (full == "spine" || full == "spine1" || full == "spine01" || full == "abdomen" ||
        full == "waist" || full == "lowerback")
      return 12;
    if (full == "spine2" || full == "spine02" || full == "abdomen2" || full == "midspine" ||
        full == "upperwaist")
      return 13;
    if (full == "spine3" || full == "spine03" || full == "chest" || full == "upperchest" ||
        full == "torso" || full == "ribcage" || full == "spine4")
      return 14;
    if (full == "neck" || full == "neck1" || full == "neck01") return 33;
    if (full == "head" || full == "head1" || full == "headtop") return 34;
    return -1;
  }

  const bool L = (side == 0);
  auto lr = [&](int32_t l_idx, int32_t r_idx) { return L ? l_idx : r_idx; };

  // Legs
  if (base == "thigh" || base == "upleg" || base == "upperleg" || base == "hip" || base == "leg1")
    return lr(2, 7);
  if (base == "thightwist" || base == "uplegtwist" || base == "thighroll" || base == "thightwist01")
    return lr(6, 11);
  if (base == "calf" || base == "leg" || base == "shin" || base == "knee" || base == "lowerleg")
    return lr(3, 8);
  if (base == "foot" || base == "ankle") return lr(4, 9);
  if (base == "toe" || base == "toebase" || base == "toes" || base == "ball") return lr(5, 10);

  // Arms
  if (base == "clavicle" || base == "shoulder" || base == "collar" || base == "scapula")
    return lr(15, 35);
  if (base == "upperarm" || base == "arm" || base == "uparm" || base == "bicep")
    return lr(16, 36);
  if (base == "upperarmtwist" || base == "upperarmtwist01" || base == "armtwist" ||
      base == "upperarmroll")
    return lr(32, 53);
  if (base == "forearm" || base == "lowerarm" || base == "elbow" || base == "lowarm")
    return lr(17, 37);
  if (base == "forearmtwist" || base == "lowerarmtwist" || base == "forearmtwist01" ||
      base == "forearmroll" || base == "wristtwist")
    return lr(18, 38);
  if (base == "hand" || base == "wrist") return lr(19, 39);
  if (base == "handprop" || base == "weapon" || base == "prop") return L ? -1 : 40;
  return -1;
}

int32_t MatchHeuristicFinger(const std::string& raw) {
  if (int32_t exact = MatchExactChamp1(raw); exact >= 0) {
    if ((exact >= 20 && exact <= 31) || (exact >= 41 && exact <= 52)) return exact;
  }
  std::string base;
  const int side = DetectSide(raw, base);
  if (side < 0) return -1;
  // Never map toe-named bones to fingers.
  if (base.find("toe") != std::string::npos || base.find("foot") != std::string::npos ||
      base.find("paw") != std::string::npos || base.find("claw") != std::string::npos) {
    return -1;
  }
  const bool L = (side == 0);
  auto lr = [&](int32_t l_idx, int32_t r_idx) { return L ? l_idx : r_idx; };

  auto match_finger = [&](const char* name, int32_t l1, int32_t r1) -> int32_t {
    const size_t n = std::strlen(name);
    if (base.rfind(name, 0) != 0) return -1;
    const std::string rest = base.substr(n);
    int seg = 1;
    if (rest == "1" || rest == "01" || rest == "metacarpal" || rest == "proximal" || rest == "")
      seg = 1;
    else if (rest == "2" || rest == "02" || rest == "intermediate" || rest == "middle")
      seg = 2;
    else if (rest == "3" || rest == "03" || rest == "distal" || rest == "tip")
      seg = 3;
    else if (rest == "4" || rest == "04")
      seg = 3;
    else
      return -1;
    return lr(l1 + seg - 1, r1 + seg - 1);
  };

  if (auto idx = match_finger("thumb", 20, 41); idx >= 0) return idx;
  if (auto idx = match_finger("handthumb", 20, 41); idx >= 0) return idx;
  if (auto idx = match_finger("index", 23, 44); idx >= 0) return idx;
  if (auto idx = match_finger("handindex", 23, 44); idx >= 0) return idx;
  if (auto idx = match_finger("middle", 26, 47); idx >= 0) return idx;
  if (auto idx = match_finger("handmiddle", 26, 47); idx >= 0) return idx;
  if (auto idx = match_finger("ringpinky", 29, 50); idx >= 0) return idx;
  if (auto idx = match_finger("ring", 29, 50); idx >= 0) return idx;
  if (auto idx = match_finger("handring", 29, 50); idx >= 0) return idx;
  if (auto idx = match_finger("pinky", 29, 50); idx >= 0) return idx;
  if (auto idx = match_finger("handpinky", 29, 50); idx >= 0) return idx;
  if (auto idx = match_finger("little", 29, 50); idx >= 0) return idx;
  return -1;
}

bool IsFingerBone(int32_t c) { return (c >= 20 && c <= 31) || (c >= 41 && c <= 52); }
bool IsLegBone(int32_t c) { return (c >= 2 && c <= 11); }

int32_t FindMappedAncestorOfType(int32_t src_bone, const std::vector<SourceBoneInfo>& src_bones,
                                 const std::vector<int32_t>& mapping,
                                 bool (*pred)(int32_t)) {
  int32_t cur = (src_bone >= 0 && src_bone < static_cast<int32_t>(src_bones.size()))
                    ? src_bones[src_bone].parent
                    : -1;
  for (int guard = 0; guard < 128 && cur >= 0 && cur < static_cast<int32_t>(src_bones.size());
       ++guard) {
    if (cur < static_cast<int32_t>(mapping.size()) && pred(mapping[cur])) {
      return mapping[cur];
    }
    cur = src_bones[cur].parent;
  }
  return -1;
}

bool IsLeftHandBone(int32_t c) { return c == 19; }
bool IsRightHandBone(int32_t c) { return c == 39; }
bool IsAnyHandBone(int32_t c) { return c == 19 || c == 39; }
bool IsAnyLegBone(int32_t c) { return IsLegBone(c); }

int32_t FoldTwistAndProtected(int32_t idx, const BoneMap& map) {
  if (idx < 0 || idx >= static_cast<int32_t>(kChamp1BoneCount)) return 1;
  if (map.fold_twist_bones) {
    switch (idx) {
      case 6: return 2;    // LeftThighTwist -> LeftThigh
      case 11: return 7;   // RightThighTwist -> RightThigh
      case 18: return 17;  // LeftForearmTwist -> LeftForearm
      case 32: return 16;  // LeftUpperArmTwist -> LeftUpperArm
      case 38: return 37;  // RightForearmTwist -> RightForearm
      case 53: return 36;  // RightUpperArmTwist -> RightUpperArm
      default: break;
    }
  }
  if (map.fold_fingers_to_hand) {
    if (idx >= 20 && idx <= 31) return 19;  // Left fingers -> LeftHand
    if (idx >= 41 && idx <= 52) return 39;  // Right fingers -> RightHand
  }
  if (map.protect_root_and_prop) {
    if (idx == 0) return 1;    // Root -> Pelvis
    if (idx == 40) return 39;  // RightHandProp -> RightHand
  }
  return idx;
}

// 4x4 row-major row-vector helpers (v' = v * M).
void Mul4x4(const float a[16], const float b[16], float out[16]) {
  float r[16]{};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      float sum = 0.0f;
      for (int k = 0; k < 4; ++k) sum += a[i * 4 + k] * b[k * 4 + j];
      r[i * 4 + j] = sum;
    }
  }
  std::memcpy(out, r, sizeof(r));
}

void Identity4(float m[16]) {
  std::memset(m, 0, 16 * sizeof(float));
  m[0] = m[5] = m[10] = m[15] = 1.0f;
}

void MakeRotX(float rad, float m[16]) {
  Identity4(m);
  const float c = std::cos(rad);
  const float s = std::sin(rad);
  m[5] = c;  m[6] = s;
  m[9] = -s; m[10] = c;
}

void MakeRotY(float rad, float m[16]) {
  Identity4(m);
  const float c = std::cos(rad);
  const float s = std::sin(rad);
  m[0] = c; m[2] = -s;
  m[8] = s; m[10] = c;
}

void MakeRotZ(float rad, float m[16]) {
  Identity4(m);
  const float c = std::cos(rad);
  const float s = std::sin(rad);
  m[0] = c;  m[1] = s;
  m[4] = -s; m[5] = c;
}

void MakePivotRot(const float pivot[3], const float rot[16], float out[16]) {
  float t1[16], t2[16], tmp[16];
  Identity4(t1);
  t1[12] = -pivot[0]; t1[13] = -pivot[1]; t1[14] = -pivot[2];
  Identity4(t2);
  t2[12] = pivot[0];  t2[13] = pivot[1];  t2[14] = pivot[2];
  Mul4x4(t1, rot, tmp);
  Mul4x4(tmp, t2, out);
}

// Builds a row-vector 4x4 rotation matrix mapping unit vector `from` -> `to`.
void MakeRotFromTo(const float from[3], const float to[3], float out[16]) {
  Identity4(out);
  float fl = std::sqrt(from[0] * from[0] + from[1] * from[1] + from[2] * from[2]);
  float tl = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
  if (fl < 1e-6f || tl < 1e-6f) return;
  const float ax = from[0] / fl, ay = from[1] / fl, az = from[2] / fl;
  const float bx = to[0] / tl, by = to[1] / tl, bz = to[2] / tl;
  const float dot = std::clamp(ax * bx + ay * by + az * bz, -1.0f, 1.0f);
  if (dot > 0.9999f) return;
  float kx = ay * bz - az * by;
  float ky = az * bx - ax * bz;
  float kz = ax * by - ay * bx;
  float kl = std::sqrt(kx * kx + ky * ky + kz * kz);
  if (kl < 1e-6f) {
    // 180 deg flip around an axis guaranteed orthogonal to `a`
    const float rx = (std::fabs(az) > 0.9f) ? 1.0f : 0.0f;
    const float ry = 0.0f;
    const float rz = (std::fabs(az) > 0.9f) ? 0.0f : 1.0f;
    kx = ay * rz - az * ry;
    ky = az * rx - ax * rz;
    kz = ax * ry - ay * rx;
    kl = std::sqrt(kx * kx + ky * ky + kz * kz);
    if (kl < 1e-6f) return;
  }
  kx /= kl; ky /= kl; kz /= kl;
  const float angle = std::acos(dot);
  const float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
  // Rodrigues matrix transposed for row-vector convention (v' = v * M).
  const float r00 = t * kx * kx + c,      r01 = t * kx * ky - s * kz, r02 = t * kx * kz + s * ky;
  const float r10 = t * kx * ky + s * kz, r11 = t * ky * ky + c,      r12 = t * ky * kz - s * kx;
  const float r20 = t * kx * kz - s * ky, r21 = t * ky * kz + s * kx, r22 = t * kz * kz + c;
  out[0] = r00; out[1] = r10; out[2] = r20;
  out[4] = r01; out[5] = r11; out[6] = r21;
  out[8] = r02; out[9] = r12; out[10] = r22;
}

// Builds a symmetric row-vector 4x4 matrix scaling strictly along unit axis `axis` by `k` (1.0 perp).
void MakeAxisScale(const float axis[3], float k, float out[16]) {
  Identity4(out);
  const float len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
  if (len < 1e-6f || std::fabs(k - 1.0f) < 1e-4f) return;
  const float x = axis[0] / len, y = axis[1] / len, z = axis[2] / len;
  const float d = k - 1.0f;
  out[0] = 1.0f + d * x * x; out[1] = d * x * y;        out[2] = d * x * z;
  out[4] = d * y * x;        out[5] = 1.0f + d * y * y; out[6] = d * y * z;
  out[8] = d * z * x;        out[9] = d * z * y;        out[10] = 1.0f + d * z * z;
}

void MakePivotTransform(const float pivot[3], const float mat3[16], float out[16]) {
  MakePivotRot(pivot, mat3, out);
}

void MakeTranslation(float tx, float ty, float tz, float out[16]) {
  Identity4(out);
  out[12] = tx; out[13] = ty; out[14] = tz;
}

float Dist3(const float a[3], const float b[3]) {
  const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}  // namespace

BoneMap AutoMapBones(const std::vector<SourceBoneInfo>& src_bones) {
  BoneMap map{};
  map.src_to_champ1.assign(src_bones.size(), -1);

  // Pass 1: Non-finger body, head, arm, hand, leg, foot, and toe bones.
  bool any_hand = false;
  float pelvis_y = 0.9f;
  for (size_t i = 0; i < src_bones.size(); ++i) {
    const int32_t m = MatchHeuristicNonFinger(src_bones[i].name);
    map.src_to_champ1[i] = m;
    if (m == 19 || m == 39) any_hand = true;
    if (m == 1) pelvis_y = src_bones[i].model_pos[1];
  }

  // Pass 2: Finger bones — ONLY map if under a matching Hand ancestor and NEVER under a leg/foot.
  for (size_t i = 0; i < src_bones.size(); ++i) {
    if (map.src_to_champ1[i] >= 0) continue;
    const int32_t f = MatchHeuristicFinger(src_bones[i].name);
    if (f < 0) continue;
    const int32_t leg_anc =
        FindMappedAncestorOfType(static_cast<int32_t>(i), src_bones, map.src_to_champ1, IsAnyLegBone);
    if (leg_anc >= 0) continue;  // Foot/toe bone named "little"/"thumb"/"index" -> fold into foot!
    if (any_hand) {
      const bool want_left = (f >= 20 && f <= 31);
      const int32_t hand_anc = FindMappedAncestorOfType(
          static_cast<int32_t>(i), src_bones, map.src_to_champ1,
          want_left ? IsLeftHandBone : IsRightHandBone);
      if (hand_anc < 0) continue;
    } else if (src_bones[i].model_pos[1] < pelvis_y * 0.45f) {
      continue;
    }
    map.src_to_champ1[i] = f;
  }
  return map;
}

std::vector<BoneMapWarning> AuditBoneMap(const std::vector<SourceBoneInfo>& src_bones,
                                         const BoneMap& map) {
  std::vector<BoneMapWarning> out;
  for (size_t i = 0; i < src_bones.size() && i < map.src_to_champ1.size(); ++i) {
    const int32_t c = map.src_to_champ1[i];
    if (c < 0 || c >= static_cast<int32_t>(kChamp1BoneCount)) continue;
    if (IsFingerBone(c) || c == 19 || c == 39) {
      const int32_t leg_anc = FindMappedAncestorOfType(
          static_cast<int32_t>(i), src_bones, map.src_to_champ1, IsAnyLegBone);
      if (leg_anc >= 0) {
        out.push_back(BoneMapWarning{
            static_cast<int32_t>(i), c,
            "under " + std::string(kChamp1Bones[leg_anc].label) + " (likely a toe bone!)"});
        continue;
      }
    }
    if (IsFingerBone(c)) {
      const bool want_left = (c >= 20 && c <= 31);
      const int32_t hand_anc = FindMappedAncestorOfType(
          static_cast<int32_t>(i), src_bones, map.src_to_champ1, IsAnyHandBone);
      if (hand_anc >= 0 && ((want_left && hand_anc == 39) || (!want_left && hand_anc == 19))) {
        out.push_back(BoneMapWarning{
            static_cast<int32_t>(i), c,
            "mapped to opposite side of " + std::string(kChamp1Bones[hand_anc].label)});
      }
    }
  }
  return out;
}

void ComputeLimbRetargetMatrices(const std::vector<SourceBoneInfo>& src_bones,
                                 const std::vector<SourceBoneInfo>& transformed_bones,
                                 const BoneMap& map, bool retarget_arm_pose,
                                 bool retarget_limb_lengths,
                                 float out_pos_mats[kChamp1BoneCount * 16],
                                 float out_nrm_mats[kChamp1BoneCount * 16],
                                 LimbRetargetReport* out_report,
                                 bool retarget_leg_pose,
                                 const ManualPoseAlign* manual_align,
                                 bool retarget_spine_length,
                                 float out_joint_pos[kChamp1BoneCount * 3]) {
  constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
  const ManualPoseAlign align = manual_align ? *manual_align : ManualPoseAlign{};
  for (uint32_t i = 0; i < kChamp1BoneCount; ++i) {
    Identity4(out_pos_mats + i * 16u);
    Identity4(out_nrm_mats + i * 16u);
  }
  if (out_report) *out_report = LimbRetargetReport{};
  auto find_src = [&](int32_t champ1) -> int32_t {
    for (size_t i = 0; i < src_bones.size() && i < map.src_to_champ1.size(); ++i) {
      if (map.src_to_champ1[i] == champ1) return static_cast<int32_t>(i);
    }
    return -1;
  };
  auto xf_pt = [](const float p[3], const float m[16], float out[3]) {
    out[0] = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
    out[1] = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
    out[2] = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
  };
  auto xf_dir = [](const float d[3], const float m[16], float out[3]) {
    out[0] = d[0] * m[0] + d[1] * m[4] + d[2] * m[8];
    out[1] = d[0] * m[1] + d[1] * m[5] + d[2] * m[9];
    out[2] = d[0] * m[2] + d[1] * m[6] + d[2] * m[10];
  };
  auto set_pair = [&](int32_t idx, const float pm[16], const float nm[16]) {
    if (idx < 0) return;
    std::memcpy(out_pos_mats + idx * 16, pm, 16 * sizeof(float));
    std::memcpy(out_nrm_mats + idx * 16, nm, 16 * sizeof(float));
  };

  // Optional vertical spine/torso length scaling (preserves X/Z girth, head/face, and arm shapes).
  std::vector<SourceBoneInfo> work_bones = transformed_bones;
  float k_spine = 1.0f;
  float dy_clav_l = 0.0f;
  float dy_clav_r = 0.0f;
  {
    const int32_t s_sp1 = find_src(12);
    const int32_t s_pel = find_src(1);
    const int32_t s_base = (s_sp1 >= 0) ? s_sp1 : s_pel;
    const int32_t c_base = (s_sp1 >= 0) ? 12 : 1;
    const int32_t s_nk = find_src(33);
    const int32_t s_hd = find_src(34);
    const int32_t s_top = (s_nk >= 0) ? s_nk : s_hd;
    const int32_t c_top = (s_nk >= 0) ? 33 : 34;
    if (s_base >= 0 && s_top >= 0) {
      const float y_base = transformed_bones[s_base].model_pos[1];
      const float y_top = transformed_bones[s_top].model_pos[1];
      const float src_len = y_top - y_base;
      const float champ_len = kChamp1Bones[c_top].model_pos[1] - kChamp1Bones[c_base].model_pos[1];
      float mul = std::clamp(align.spine_length_scale, 0.55f, 1.50f);
      if (retarget_spine_length && src_len > 0.05f) {
        mul *= (champ_len / src_len);
      }
      if (std::fabs(mul - 1.0f) > 0.005f && src_len > 0.05f) {
        k_spine = std::clamp(mul, 0.55f, 1.50f);
        const float dy_top = src_len * (k_spine - 1.0f);
        float sp_pm[16], sp_nm[16], top_pm[16], id_nm[16];
        Identity4(sp_pm);
        Identity4(sp_nm);
        sp_pm[5] = k_spine;
        sp_pm[13] = y_base * (1.0f - k_spine);
        sp_nm[5] = 1.0f / k_spine;
        set_pair(12, sp_pm, sp_nm);
        set_pair(13, sp_pm, sp_nm);
        set_pair(14, sp_pm, sp_nm);

        MakeTranslation(0.0f, dy_top, 0.0f, top_pm);
        Identity4(id_nm);
        set_pair(33, top_pm, id_nm);
        set_pair(34, top_pm, id_nm);

        auto side_dy = [&](int32_t c_clav, int32_t c_ua) -> float {
          const int32_t sc = find_src(c_clav);
          const int32_t su = find_src(c_ua);
          const float y_ref = (sc >= 0) ? transformed_bones[sc].model_pos[1]
                                        : ((su >= 0) ? transformed_bones[su].model_pos[1] : y_top);
          const float y_c = std::clamp(y_ref, y_base, y_top);
          return (y_c - y_base) * (k_spine - 1.0f);
        };
        dy_clav_l = side_dy(15, 16);
        dy_clav_r = side_dy(35, 36);
        float cl_pm[16], cr_pm[16];
        MakeTranslation(0.0f, dy_clav_l, 0.0f, cl_pm);
        MakeTranslation(0.0f, dy_clav_r, 0.0f, cr_pm);
        set_pair(15, cl_pm, id_nm);
        set_pair(35, cr_pm, id_nm);

        // Shift arm chains in work_bones so arm pose/length retargeting pivots at the shifted shoulder.
        auto shift_side = [&](int32_t c_ua, int32_t c_fa, int32_t c_hd, float dy) {
          for (int32_t cb : {c_ua, c_fa, c_hd}) {
            const int32_t sb = find_src(cb);
            if (sb >= 0) work_bones[sb].model_pos[1] += dy;
          }
        };
        shift_side(16, 17, 19, dy_clav_l);
        shift_side(36, 37, 39, dy_clav_r);
      }
      if (out_report) out_report->spine = {src_len > 0.05f, src_len, champ_len, k_spine};
    }
  }

  auto apply_arm = [&](int32_t c_upper, int32_t c_upper_twist, int32_t c_fore,
                       int32_t c_fore_twist, int32_t c_hand, int32_t c_f_first,
                       int32_t c_f_last, int32_t c_prop, float side_sign, float pre_dy,
                       LimbLengthMetrics* rep_u, LimbLengthMetrics* rep_f) {
    const int32_t su = find_src(c_upper);
    const int32_t sf = find_src(c_fore);
    const int32_t sh = find_src(c_hand);
    if (su < 0 || sf < 0) return;

    const float* pu = work_bones[su].model_pos;
    const float* pf = work_bones[sf].model_pos;
    const float cur_u[3] = {pf[0] - pu[0], pf[1] - pu[1], pf[2] - pu[2]};
    const float len_su = Dist3(pu, pf);
    const float len_cu = Dist3(kChamp1Bones[c_upper].model_pos, kChamp1Bones[c_fore].model_pos);
    float ku = 1.0f;
    if (retarget_limb_lengths && len_su > 1e-3f) {
      const float ratio = len_cu / len_su;
      if (std::fabs(ratio - 1.0f) > 0.02f) ku = std::clamp(ratio, 0.65f, 1.55f);
    }
    if (rep_u) *rep_u = {true, len_su, len_cu, ku};

    float su_mat[16], nu_mat[16], ru_mat[16];
    MakeAxisScale(cur_u, ku, su_mat);
    MakeAxisScale(cur_u, 1.0f / ku, nu_mat);
    Identity4(ru_mat);
    if (retarget_arm_pose) {
      const float tgt_u[3] = {
          kChamp1Bones[c_fore].model_pos[0] - kChamp1Bones[c_upper].model_pos[0],
          kChamp1Bones[c_fore].model_pos[1] - kChamp1Bones[c_upper].model_pos[1],
          kChamp1Bones[c_fore].model_pos[2] - kChamp1Bones[c_upper].model_pos[2]};
      MakeRotFromTo(cur_u, tgt_u, ru_mat);
    }
    if (std::fabs(align.arm_spread_deg) > 1e-4f || std::fabs(align.arm_pitch_deg) > 1e-4f) {
      float rz[16], rx[16], rm[16], rtmp[16];
      MakeRotZ(side_sign * align.arm_spread_deg * kDegToRad, rz);
      MakeRotX(-align.arm_pitch_deg * kDegToRad, rx);
      Mul4x4(rz, rx, rm);
      Mul4x4(ru_mat, rm, rtmp);
      std::memcpy(ru_mat, rtmp, sizeof(ru_mat));
    }
    float comb_u[16], ncomb_u[16], mu[16], nmu[16];
    Mul4x4(su_mat, ru_mat, comb_u);
    Mul4x4(nu_mat, ru_mat, ncomb_u);
    MakePivotTransform(pu, comb_u, mu);
    MakePivotTransform(pu, ncomb_u, nmu);

    // Rigid arm-hand rotation starts from ru_mat (no axial squash/stretch on hands/fingers).
    float r_total[16];
    std::memcpy(r_total, ru_mat, sizeof(r_total));
    float mf[16], nmf[16], mh[16], nmh[16];
    std::memcpy(mf, mu, sizeof(mf));
    std::memcpy(nmf, nmu, sizeof(nmf));
    float wf[3]{};
    xf_pt(pf, mu, wf);

    if (sh >= 0) {
      const float* ph = work_bones[sh].model_pos;
      const float cf[3] = {ph[0] - pf[0], ph[1] - pf[1], ph[2] - pf[2]};
      const float len_sf = Dist3(pf, ph);
      const float len_cf = Dist3(kChamp1Bones[c_fore].model_pos, kChamp1Bones[c_hand].model_pos);
      float kf = 1.0f;
      if (retarget_limb_lengths && len_sf > 1e-3f) {
        const float ratio = len_cf / len_sf;
        if (std::fabs(ratio - 1.0f) > 0.02f) kf = std::clamp(ratio, 0.65f, 1.55f);
      }
      if (rep_f) *rep_f = {true, len_sf, len_cf, kf};

      float sf_mat[16], nf_mat[16], rf_mat[16];
      MakeAxisScale(cf, kf, sf_mat);
      MakeAxisScale(cf, 1.0f / kf, nf_mat);
      Identity4(rf_mat);
      if (retarget_arm_pose) {
        const float tgt_f[3] = {
            kChamp1Bones[c_hand].model_pos[0] - kChamp1Bones[c_fore].model_pos[0],
            kChamp1Bones[c_hand].model_pos[1] - kChamp1Bones[c_fore].model_pos[1],
            kChamp1Bones[c_hand].model_pos[2] - kChamp1Bones[c_fore].model_pos[2]};
        float wcf_rot[3]{};
        xf_dir(cf, ru_mat, wcf_rot);
        MakeRotFromTo(wcf_rot, tgt_f, rf_mat);
      }
      Mul4x4(ru_mat, rf_mat, r_total);

      // Build mf directly from pf -> wf (never multiplying mu's ku into forearm length!).
      float t_to_o[16], t_to_wf[16], comb_f[16], ncomb_f[16], tmp[16];
      MakeTranslation(-pf[0], -pf[1], -pf[2], t_to_o);
      MakeTranslation(wf[0], wf[1], wf[2], t_to_wf);
      Mul4x4(sf_mat, r_total, comb_f);
      Mul4x4(nf_mat, r_total, ncomb_f);
      Mul4x4(t_to_o, comb_f, tmp);
      Mul4x4(tmp, t_to_wf, mf);
      std::memcpy(nmf, ncomb_f, sizeof(nmf));

      // Compute rigid hand matrix carrying original S_h straight to W_h with zero stretch.
      float wh[3]{};
      xf_pt(ph, mf, wh);
      float t_to_wh[16];
      MakeTranslation(-ph[0], -ph[1], -ph[2], t_to_o);
      MakeTranslation(wh[0], wh[1], wh[2], t_to_wh);
      Mul4x4(t_to_o, r_total, tmp);
      Mul4x4(tmp, t_to_wh, mh);
      std::memcpy(nmh, r_total, sizeof(nmh));
    } else {
      std::memcpy(mh, mf, sizeof(mh));
      std::memcpy(nmh, nmf, sizeof(nmh));
    }

    // Compose spine vertical shift before arm pivot transform (keeps shoulders glued to chest).
    if (std::fabs(pre_dy) > 1e-6f) {
      float pre[16], tmp[16];
      MakeTranslation(0.0f, pre_dy, 0.0f, pre);
      Mul4x4(pre, mu, tmp); std::memcpy(mu, tmp, sizeof(mu));
      Mul4x4(pre, mf, tmp); std::memcpy(mf, tmp, sizeof(mf));
      Mul4x4(pre, mh, tmp); std::memcpy(mh, tmp, sizeof(mh));
    }

    set_pair(c_upper, mu, nmu);
    set_pair(c_upper_twist, mu, nmu);
    set_pair(c_fore, mf, nmf);
    set_pair(c_fore_twist, mf, nmf);
    set_pair(c_hand, mh, nmh);
    set_pair(c_prop, mh, nmh);
    for (int32_t fi = c_f_first; fi <= c_f_last; ++fi) set_pair(fi, mh, nmh);
  };

  auto apply_leg = [&](int32_t c_thigh, int32_t c_thigh_twist, int32_t c_calf,
                       int32_t c_foot, int32_t c_toe, float side_sign,
                       LimbLengthMetrics* rep_t, LimbLengthMetrics* rep_c) {
    const int32_t st = find_src(c_thigh);
    const int32_t sc = find_src(c_calf);
    const int32_t sf = find_src(c_foot);
    if (st < 0 || sc < 0) return;

    const float* pt = transformed_bones[st].model_pos;
    const float* pc = transformed_bones[sc].model_pos;
    const float cur_t[3] = {pc[0] - pt[0], pc[1] - pt[1], pc[2] - pt[2]};
    const float len_st = Dist3(pt, pc);
    const float len_ct = Dist3(kChamp1Bones[c_thigh].model_pos, kChamp1Bones[c_calf].model_pos);
    float kt = 1.0f;
    if (retarget_limb_lengths && len_st > 1e-3f) {
      const float ratio = len_ct / len_st;
      if (std::fabs(ratio - 1.0f) > 0.02f) kt = std::clamp(ratio, 0.70f, 1.45f);
    }
    if (rep_t) *rep_t = {true, len_st, len_ct, kt};

    float st_mat[16], nt_mat[16], rt_mat[16];
    MakeAxisScale(cur_t, kt, st_mat);
    MakeAxisScale(cur_t, 1.0f / kt, nt_mat);
    Identity4(rt_mat);
    if (retarget_leg_pose) {
      const float tgt_t[3] = {
          kChamp1Bones[c_calf].model_pos[0] - kChamp1Bones[c_thigh].model_pos[0],
          kChamp1Bones[c_calf].model_pos[1] - kChamp1Bones[c_thigh].model_pos[1],
          kChamp1Bones[c_calf].model_pos[2] - kChamp1Bones[c_thigh].model_pos[2]};
      MakeRotFromTo(cur_t, tgt_t, rt_mat);
    }
    if (std::fabs(align.leg_spread_deg) > 1e-4f || std::fabs(align.leg_pitch_deg) > 1e-4f) {
      float rz[16], rx[16], rm[16], rtmp[16];
      MakeRotZ(side_sign * align.leg_spread_deg * kDegToRad, rz);
      MakeRotX(-align.leg_pitch_deg * kDegToRad, rx);
      Mul4x4(rz, rx, rm);
      Mul4x4(rt_mat, rm, rtmp);
      std::memcpy(rt_mat, rtmp, sizeof(rt_mat));
    }
    float comb_t[16], ncomb_t[16], mt[16], nmt[16];
    Mul4x4(st_mat, rt_mat, comb_t);
    Mul4x4(nt_mat, rt_mat, ncomb_t);
    MakePivotTransform(pt, comb_t, mt);
    MakePivotTransform(pt, ncomb_t, nmt);

    float mc[16], nmc[16], mft[16], nmft[16];
    std::memcpy(mc, mt, sizeof(mc));
    std::memcpy(nmc, nmt, sizeof(nmc));
    Identity4(mft);
    Identity4(nmft);

    if (sf >= 0) {
      const float* pf = transformed_bones[sf].model_pos;
      const float cur_c[3] = {pf[0] - pc[0], pf[1] - pc[1], pf[2] - pc[2]};
      const float len_sc = Dist3(pc, pf);
      const float len_cc = Dist3(kChamp1Bones[c_calf].model_pos, kChamp1Bones[c_foot].model_pos);
      float kc = 1.0f;
      if (retarget_limb_lengths && len_sc > 1e-3f) {
        const float ratio = len_cc / len_sc;
        if (std::fabs(ratio - 1.0f) > 0.02f) kc = std::clamp(ratio, 0.70f, 1.45f);
      }
      if (rep_c) *rep_c = {true, len_sc, len_cc, kc};

      float wc[3]{};
      xf_pt(pc, mt, wc);
      float rc_mat[16], r_total[16];
      Identity4(rc_mat);
      if (retarget_leg_pose) {
        const float tgt_c[3] = {
            kChamp1Bones[c_foot].model_pos[0] - kChamp1Bones[c_calf].model_pos[0],
            kChamp1Bones[c_foot].model_pos[1] - kChamp1Bones[c_calf].model_pos[1],
            kChamp1Bones[c_foot].model_pos[2] - kChamp1Bones[c_calf].model_pos[2]};
        float wcc_rot[3]{};
        xf_dir(cur_c, rt_mat, wcc_rot);
        MakeRotFromTo(wcc_rot, tgt_c, rc_mat);
      }
      if (std::fabs(align.knee_bend_deg) > 1e-4f) {
        float rx[16], rtmp[16];
        MakeRotX(align.knee_bend_deg * kDegToRad, rx);
        Mul4x4(rc_mat, rx, rtmp);
        std::memcpy(rc_mat, rtmp, sizeof(rc_mat));
      }
      Mul4x4(rt_mat, rc_mat, r_total);

      // Build mc directly from pc -> wc (never multiplying mt's kt into calf length!).
      float sc_mat[16], nc_mat[16], comb_c[16], ncomb_c[16], t_to_o[16], t_to_wc[16], tmp[16];
      MakeAxisScale(cur_c, kc, sc_mat);
      MakeAxisScale(cur_c, 1.0f / kc, nc_mat);
      Mul4x4(sc_mat, r_total, comb_c);
      Mul4x4(nc_mat, r_total, ncomb_c);
      MakeTranslation(-pc[0], -pc[1], -pc[2], t_to_o);
      MakeTranslation(wc[0], wc[1], wc[2], t_to_wc);
      Mul4x4(t_to_o, comb_c, tmp);
      Mul4x4(tmp, t_to_wc, mc);
      std::memcpy(nmc, ncomb_c, sizeof(nmc));

      // Keep feet flat on the floor: only apply horizontal yaw (auto toe-out + manual toe-out)
      // around the transformed ankle pivot wf, never pitching soles into the ground.
      float wf[3]{};
      xf_pt(pf, mc, wf);
      float foot_yaw_rad = side_sign * align.foot_yaw_deg * kDegToRad;
      if (retarget_leg_pose && c_toe >= 0) {
        const float dx = kChamp1Bones[c_toe].model_pos[0] - kChamp1Bones[c_foot].model_pos[0];
        const float dz = kChamp1Bones[c_toe].model_pos[2] - kChamp1Bones[c_foot].model_pos[2];
        if (std::fabs(dx) + std::fabs(dz) > 1e-4f) {
          float dyaw = std::atan2(dx, dz);
          const int32_t s_toe = find_src(c_toe);
          if (s_toe >= 0) {
            const float sdx = transformed_bones[s_toe].model_pos[0] - pf[0];
            const float sdz = transformed_bones[s_toe].model_pos[2] - pf[2];
            if (std::fabs(sdx) + std::fabs(sdz) > 1e-4f) {
              dyaw -= std::atan2(sdx, sdz);
              while (dyaw > 3.14159265f) dyaw -= 6.2831853f;
              while (dyaw < -3.14159265f) dyaw += 6.2831853f;
            }
          }
          foot_yaw_rad += dyaw;
        }
      }
      if (std::fabs(foot_yaw_rad) > 1e-4f) {
        float ry[16], t_to_wf[16];
        MakeRotY(foot_yaw_rad, ry);
        MakeTranslation(-pf[0], -pf[1], -pf[2], t_to_o);
        MakeTranslation(wf[0], wf[1], wf[2], t_to_wf);
        Mul4x4(t_to_o, ry, tmp);
        Mul4x4(tmp, t_to_wf, mft);
        std::memcpy(nmft, ry, sizeof(nmft));
      } else {
        MakeTranslation(wf[0] - pf[0], wf[1] - pf[1], wf[2] - pf[2], mft);
      }
    }

    auto set_pair = [&](int32_t idx, const float pm[16], const float nm[16]) {
      if (idx < 0) return;
      std::memcpy(out_pos_mats + idx * 16, pm, 16 * sizeof(float));
      std::memcpy(out_nrm_mats + idx * 16, nm, 16 * sizeof(float));
    };
    set_pair(c_thigh, mt, nmt);
    set_pair(c_thigh_twist, mt, nmt);
    set_pair(c_calf, mc, nmc);
    set_pair(c_foot, mft, nmft);
    set_pair(c_toe, mft, nmft);
  };

  LimbRetargetReport* r = out_report;
  apply_arm(16, 32, 17, 18, 19, 20, 31, -1, 1.0f, dy_clav_l, r ? &r->l_upper_arm : nullptr, r ? &r->l_forearm : nullptr);
  apply_arm(36, 53, 37, 38, 39, 41, 52, 40, -1.0f, dy_clav_r, r ? &r->r_upper_arm : nullptr, r ? &r->r_forearm : nullptr);
  apply_leg(2, 6, 3, 4, 5, 1.0f, r ? &r->l_thigh : nullptr, r ? &r->l_calf : nullptr);
  apply_leg(7, 11, 8, 9, 10, -1.0f, r ? &r->r_thigh : nullptr, r ? &r->r_calf : nullptr);

  if (out_joint_pos) {
    bool mapped[kChamp1BoneCount]{};
    for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
      if (b == 0u) {
        out_joint_pos[0] = 0.0f;
        out_joint_pos[1] = 0.0f;
        out_joint_pos[2] = 0.0f;
        mapped[0] = true;
        continue;
      }
      const int32_t sb = find_src(static_cast<int32_t>(b));
      if (sb >= 0) {
        xf_pt(transformed_bones[sb].model_pos, out_pos_mats + b * 16u, out_joint_pos + b * 3u);
        mapped[b] = true;
      }
    }
    // Fill unmapped intermediate/leaf bones cleanly in topological order.
    for (uint32_t b = 1u; b < kChamp1BoneCount; ++b) {
      if (mapped[b]) continue;
      const int32_t p = kChamp1Bones[b].parent;
      if (b == 13u && mapped[12] && mapped[14]) {
        for (int k = 0; k < 3; ++k) {
          out_joint_pos[13u * 3u + k] =
              0.5f * (out_joint_pos[12u * 3u + k] + out_joint_pos[14u * 3u + k]);
        }
      } else if (b == 6u || b == 11u || b == 18u || b == 32u || b == 38u || b == 53u) {
        std::memcpy(out_joint_pos + b * 3u, out_joint_pos + p * 3u, 3u * sizeof(float));
      } else {
        for (int k = 0; k < 3; ++k) {
          out_joint_pos[b * 3u + k] =
              out_joint_pos[p * 3u + k] +
              (kChamp1Bones[b].model_pos[k] - kChamp1Bones[p].model_pos[k]);
        }
      }
      mapped[b] = true;
    }
  }
}

void RetargetPaletteToAvatarRest(const float champ_pal[kChamp1BoneCount * 12],
                                 const float avatar_rest_pos[kChamp1BoneCount * 3],
                                 float out_pal[kChamp1BoneCount * 12],
                                 float out_joint_pos[kChamp1BoneCount * 3]) {
  auto mul_r = [](const float* m, const float v[3], float out[3]) {
    out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2];
    out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6];
    out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10];
  };
  auto mul_rt = [](const float* m, const float v[3], float out[3]) {
    out[0] = v[0] * m[0] + v[1] * m[1] + v[2] * m[2] + m[3];
    out[1] = v[0] * m[4] + v[1] * m[5] + v[2] * m[6] + m[7];
    out[2] = v[0] * m[8] + v[1] * m[9] + v[2] * m[10] + m[11];
  };

  float w_now[kChamp1BoneCount][3]{};
  // Scale Pelvis animation displacement by avatar leg height (avoids inflating high-Hips rigs).
  const float leg_ref_y = 0.5f * (avatar_rest_pos[2 * 3 + 1] + avatar_rest_pos[7 * 3 + 1]);
  const float champ_pelv_y = kChamp1Bones[1].model_pos[1];
  const float dp_scale =
      (champ_pelv_y > 0.1f && leg_ref_y > 0.1f) ? std::clamp(leg_ref_y / champ_pelv_y, 0.5f, 1.5f) : 1.0f;

  // kChamp1Bones satisfies parent < index for all 54 bones (topological order).
  for (uint32_t b = 0u; b < kChamp1BoneCount; ++b) {
    const float* m = champ_pal + b * 12u;
    const float* p_av = avatar_rest_pos + b * 3u;
    if (b == 0u) {
      mul_rt(m, p_av, w_now[0]);
    } else if (b == 1u) {
      const float* m0 = champ_pal;
      float c_now[3]{}, c_pred[3]{}, av_pred[3]{};
      mul_rt(m, kChamp1Bones[1].model_pos, c_now);
      mul_rt(m0, kChamp1Bones[1].model_pos, c_pred);
      mul_rt(m0, p_av, av_pred);
      for (int k = 0; k < 3; ++k) w_now[1][k] = av_pred[k] + (c_now[k] - c_pred[k]) * dp_scale;
    } else {
      const int32_t p = kChamp1Bones[b].parent;
      const float* pp_av = avatar_rest_pos + p * 3u;
      const float d[3] = {p_av[0] - pp_av[0], p_av[1] - pp_av[1], p_av[2] - pp_av[2]};
      float rd[3]{};
      mul_r(champ_pal + p * 12u, d, rd);
      for (int k = 0; k < 3; ++k) w_now[b][k] = w_now[p][k] + rd[k];
    }

    if (out_joint_pos) {
      out_joint_pos[b * 3u + 0] = w_now[b][0];
      out_joint_pos[b * 3u + 1] = w_now[b][1];
      out_joint_pos[b * 3u + 2] = w_now[b][2];
    }

    float r_piv[3]{};
    mul_r(m, p_av, r_piv);
    float* dst = out_pal + b * 12u;
    dst[0] = m[0]; dst[1] = m[1]; dst[2] = m[2];   dst[3] = w_now[b][0] - r_piv[0];
    dst[4] = m[4]; dst[5] = m[5]; dst[6] = m[6];   dst[7] = w_now[b][1] - r_piv[1];
    dst[8] = m[8]; dst[9] = m[9]; dst[10] = m[10]; dst[11] = w_now[b][2] - r_piv[2];
  }
}

int32_t ResolveBoneToChamp1(int32_t src_bone, const std::vector<SourceBoneInfo>& src_bones,
                            const BoneMap& map,
                            const std::unordered_map<int32_t, uint16_t>* extra_bone_map) {
  if (src_bones.empty()) return 1;
  int32_t cur = src_bone;
  for (int guard = 0; guard < 128 && cur >= 0 && cur < static_cast<int32_t>(src_bones.size());
       ++guard) {
    if (extra_bone_map) {
      if (auto it = extra_bone_map->find(cur); it != extra_bone_map->end()) {
        return static_cast<int32_t>(it->second);
      }
    }
    if (cur < static_cast<int32_t>(map.src_to_champ1.size()) && map.src_to_champ1[cur] >= 0) {
      return FoldTwistAndProtected(map.src_to_champ1[cur], map);
    }
    cur = src_bones[cur].parent;
  }
  return 1;  // fallback Pelvis
}

void RemapAndNormalizeWeights(const std::vector<std::pair<int32_t, float>>& raw_influences,
                              const std::vector<SourceBoneInfo>& src_bones, const BoneMap& map,
                              uint16_t out_indices[4], uint8_t out_weights[4],
                              const std::unordered_map<int32_t, uint16_t>* extra_bone_map) {
  std::unordered_map<uint16_t, float> acc;
  for (const auto& [src_idx, w] : raw_influences) {
    if (!std::isfinite(w) || !(w > 1e-6f)) continue;
    const uint16_t dst =
        static_cast<uint16_t>(ResolveBoneToChamp1(src_idx, src_bones, map, extra_bone_map));
    acc[dst] += w;
  }

  std::vector<std::pair<uint16_t, float>> sorted(acc.begin(), acc.end());
  std::sort(sorted.begin(), sorted.end(),
            [](const auto& a, const auto& b) { return a.second > b.second; });
  if (sorted.size() > 4u) sorted.resize(4u);

  for (int i = 0; i < 4; ++i) {
    out_indices[i] = 1u;
    out_weights[i] = 0u;
  }
  if (sorted.empty()) {
    out_weights[0] = 255u;
    return;
  }

  float sum = 0.0f;
  for (const auto& p : sorted) sum += p.second;
  if (!std::isfinite(sum) || !(sum > 1e-6f)) {
    out_weights[0] = 255u;
    return;
  }

  int wsum = 0;
  for (size_t i = 0; i < sorted.size(); ++i) {
    out_indices[i] = sorted[i].first;
    const int qi = static_cast<int>(std::lround((sorted[i].second / sum) * 255.0f));
    out_weights[i] = static_cast<uint8_t>(std::clamp(qi, 0, 255));
    wsum += out_weights[i];
  }
  const int rem = 255 - wsum;
  if (rem != 0) {
    out_weights[0] = static_cast<uint8_t>(std::clamp<int>(out_weights[0] + rem, 0, 255));
  }
}

void ComputePreviewBonePalette(PreviewPose pose, float time_sec,
                               float out_pal[kChamp1BoneCount * 12],
                               float out_joint_pos[kChamp1BoneCount * 3]) {
  // Compute delta rotation (in model space around each bone pivot), propagated down hierarchy.
  std::array<std::array<float, 16>, kChamp1BoneCount> delta{};
  for (uint32_t i = 0; i < kChamp1BoneCount; ++i) Identity4(delta[i].data());

  auto align_bone_dir = [&](uint32_t b, uint32_t child, const float tgt_dir[3]) {
    const float* p0 = kChamp1Bones[b].model_pos;
    const float* p1 = kChamp1Bones[child].model_pos;
    const float cur_dir[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
    float r[16];
    MakeRotFromTo(cur_dir, tgt_dir, r);
    MakePivotRot(p0, r, delta[b].data());
  };

  if (pose == PreviewPose::kAPose) {
    const float inv_s2 = 0.70710678f;
    const float l_dir[3] = {inv_s2, -inv_s2, 0.0f};
    const float r_dir[3] = {-inv_s2, -inv_s2, 0.0f};
    // Align upper arms and forearms straight along 45-degree A-pose plane.
    align_bone_dir(16, 17, l_dir);
    align_bone_dir(36, 37, r_dir);
    // Align forearm relative to rotated upper arm (set local delta after transforming cur forearm dir).
    auto align_child_after_parent = [&](uint32_t parent, uint32_t b, uint32_t child,
                                        const float tgt_dir[3]) {
      const float* m = delta[parent].data();
      const float* p0 = kChamp1Bones[b].model_pos;
      const float* p1 = kChamp1Bones[child].model_pos;
      const float vx = p1[0] - p0[0], vy = p1[1] - p0[1], vz = p1[2] - p0[2];
      const float w0[3] = {p0[0] * m[0] + p0[1] * m[4] + p0[2] * m[8] + m[12],
                           p0[0] * m[1] + p0[1] * m[5] + p0[2] * m[9] + m[13],
                           p0[0] * m[2] + p0[1] * m[6] + p0[2] * m[10] + m[14]};
      const float wdir[3] = {vx * m[0] + vy * m[4] + vz * m[8],
                             vx * m[1] + vy * m[5] + vz * m[9],
                             vx * m[2] + vy * m[6] + vz * m[10]};
      float r[16];
      MakeRotFromTo(wdir, tgt_dir, r);
      float post[16];
      MakePivotRot(w0, r, post);
      // We want accum[b] = delta[b] * delta[parent] = delta[parent] * post =>
      // store world-space post right in accum below via special override, or invert parent.
      float inv_p[16]{};
      // Rigid orthonormal inverse of delta[parent].
      inv_p[0] = m[0]; inv_p[1] = m[4]; inv_p[2] = m[8];
      inv_p[4] = m[1]; inv_p[5] = m[5]; inv_p[6] = m[9];
      inv_p[8] = m[2]; inv_p[9] = m[6]; inv_p[10] = m[10];
      inv_p[12] = -(m[12] * inv_p[0] + m[13] * inv_p[4] + m[14] * inv_p[8]);
      inv_p[13] = -(m[12] * inv_p[1] + m[13] * inv_p[5] + m[14] * inv_p[9]);
      inv_p[14] = -(m[12] * inv_p[2] + m[13] * inv_p[6] + m[14] * inv_p[10]);
      inv_p[15] = 1.0f;
      float target_accum[16];
      Mul4x4(m, post, target_accum);
      Mul4x4(target_accum, inv_p, delta[b].data());
    };
    align_child_after_parent(16, 17, 19, l_dir);
    align_child_after_parent(36, 37, 39, r_dir);
  } else if (pose == PreviewPose::kTPose) {
    const float l_dir[3] = {1.0f, 0.0f, 0.0f};
    const float r_dir[3] = {-1.0f, 0.0f, 0.0f};
    align_bone_dir(16, 17, l_dir);
    align_bone_dir(36, 37, r_dir);
    auto align_child_after_parent = [&](uint32_t parent, uint32_t b, uint32_t child,
                                        const float tgt_dir[3]) {
      const float* m = delta[parent].data();
      const float* p0 = kChamp1Bones[b].model_pos;
      const float* p1 = kChamp1Bones[child].model_pos;
      const float vx = p1[0] - p0[0], vy = p1[1] - p0[1], vz = p1[2] - p0[2];
      const float w0[3] = {p0[0] * m[0] + p0[1] * m[4] + p0[2] * m[8] + m[12],
                           p0[0] * m[1] + p0[1] * m[5] + p0[2] * m[9] + m[13],
                           p0[0] * m[2] + p0[1] * m[6] + p0[2] * m[10] + m[14]};
      const float wdir[3] = {vx * m[0] + vy * m[4] + vz * m[8],
                             vx * m[1] + vy * m[5] + vz * m[9],
                             vx * m[2] + vy * m[6] + vz * m[10]};
      float r[16], post[16], inv_p[16]{}, target_accum[16];
      MakeRotFromTo(wdir, tgt_dir, r);
      MakePivotRot(w0, r, post);
      inv_p[0] = m[0]; inv_p[1] = m[4]; inv_p[2] = m[8];
      inv_p[4] = m[1]; inv_p[5] = m[5]; inv_p[6] = m[9];
      inv_p[8] = m[2]; inv_p[9] = m[6]; inv_p[10] = m[10];
      inv_p[12] = -(m[12] * inv_p[0] + m[13] * inv_p[4] + m[14] * inv_p[8]);
      inv_p[13] = -(m[12] * inv_p[1] + m[13] * inv_p[5] + m[14] * inv_p[9]);
      inv_p[14] = -(m[12] * inv_p[2] + m[13] * inv_p[6] + m[14] * inv_p[10]);
      inv_p[15] = 1.0f;
      Mul4x4(m, post, target_accum);
      Mul4x4(target_accum, inv_p, delta[b].data());
    };
    align_child_after_parent(16, 17, 19, l_dir);
    align_child_after_parent(36, 37, 39, r_dir);
  }

  std::array<std::array<float, 16>, kChamp1BoneCount> accum{};
  for (uint32_t i = 0; i < kChamp1BoneCount; ++i) {
    const int32_t p = kChamp1Bones[i].parent;
    if (p < 0) {
      accum[i] = delta[i];
    } else {
      // Child delta applies before parent delta (row-vector v * D_child * D_parent).
      Mul4x4(delta[i].data(), accum[p].data(), accum[i].data());
    }

    // Store joint world position for skeleton overlay.
    const float* mp = kChamp1Bones[i].model_pos;
    const float* m = accum[i].data();
    out_joint_pos[i * 3 + 0] = mp[0] * m[0] + mp[1] * m[4] + mp[2] * m[8] + m[12];
    out_joint_pos[i * 3 + 1] = mp[0] * m[1] + mp[1] * m[5] + mp[2] * m[9] + m[13];
    out_joint_pos[i * 3 + 2] = mp[0] * m[2] + mp[1] * m[6] + mp[2] * m[10] + m[14];

    // Transpose accum[i] into 3x4 row-major matrix expected by the VS dot(row, p4) convention!
    float* dst = out_pal + i * 12u;
    dst[0] = m[0];  dst[1] = m[4];  dst[2] = m[8];   dst[3] = m[12];
    dst[4] = m[1];  dst[5] = m[5];  dst[6] = m[9];   dst[7] = m[13];
    dst[8] = m[2];  dst[9] = m[6];  dst[10] = m[10]; dst[11] = m[14];
  }
}

// Builds a symmetric row-vector 4x4 matrix scaling strictly along unit axis `axis` by `k` (1.0 perp).
}  // namespace agent_builder
