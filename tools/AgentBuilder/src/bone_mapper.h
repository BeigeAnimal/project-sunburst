#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "champ1_skeleton.h"

namespace agent_builder {

enum class PreviewPose : int {
  kAPose = 0,
  kTPose = 1,
  kGameAnim = 2,
};

struct SourceBoneInfo {
  int32_t index = -1;
  int32_t parent = -1;
  std::string name;
  float model_pos[3]{};
};

// Maps source bone index -> CHAMP1 bone index (0..53), or -1 to fold onto nearest mapped parent.
struct BoneMap {
  std::vector<int32_t> src_to_champ1;  // parallel to SourceBoneInfo array
  bool fold_twist_bones = true;
  bool fold_fingers_to_hand = true;    // Prevents jagged fingers from CHAMP1 angled hand pivots
  bool protect_root_and_prop = true;
};

struct LimbLengthMetrics {
  bool valid = false;
  float src_len = 0.0f;
  float champ1_len = 0.0f;
  float scale_applied = 1.0f;
};

struct LimbRetargetReport {
  LimbLengthMetrics spine;
  LimbLengthMetrics l_upper_arm, l_forearm;
  LimbLengthMetrics r_upper_arm, r_forearm;
  LimbLengthMetrics l_thigh, l_calf;
  LimbLengthMetrics r_thigh, r_calf;
};

struct BoneMapWarning {
  int32_t src_bone = -1;
  int32_t champ1_bone = -1;
  std::string reason;
};

// Auto-maps common humanoid naming schemes (CHAMP1, Mixamo, Unreal, Unity, Blender Rigify,
// Source ValveBiped, 3ds Max Biped, generic L/R) to CHAMP1 indices 0..53 using a 2-pass
// hierarchy-aware matcher (finger names under leg/foot chains are never mapped to hand fingers).
BoneMap AutoMapBones(const std::vector<SourceBoneInfo>& src_bones);

// Audits a bone map for suspicious cross-limb or cross-side assignments (e.g. a foot/toe bone
// mapped to a hand finger, or a Left bone under RightHand).
std::vector<BoneMapWarning> AuditBoneMap(const std::vector<SourceBoneInfo>& src_bones,
                                         const BoneMap& map);

struct ManualPoseAlign {
  float spine_length_scale = 1.0f;  // Vertical torso/spine length multiplier (keeps head rigid)
  float arm_spread_deg = 0.0f;      // Symmetric shoulder Z tilt (+ raises/spreads outward)
  float arm_pitch_deg = 0.0f;       // Symmetric shoulder X pitch (+ swings forward)
  float leg_spread_deg = 0.0f;      // Symmetric thigh Z splay (+ spreads outward)
  float leg_pitch_deg = 0.0f;       // Symmetric thigh X pitch (+ swings forward)
  float knee_bend_deg = 0.0f;       // Symmetric calf X bend (+ bends back)
  float foot_yaw_deg = 0.0f;        // Symmetric foot Y toe-out (+ toes out)
};

// Computes 54 row-major 4x4 row-vector affine matrices (plus normal 3x3 matrices) that optionally
// resize the torso/spine vertically (keeping head & arms rigid), rotate mapped arm/leg chains into
// CHAMP1's rest pose, anisotropically resize arm & leg segment lengths along their bone axes
// (preserving girth, hands, and feet) to match CHAMP1, and apply optional symmetric manual
// alignment offsets. Optionally writes the resulting 54 avatar rest joint positions.
void ComputeLimbRetargetMatrices(const std::vector<SourceBoneInfo>& src_bones,
                                 const std::vector<SourceBoneInfo>& transformed_bones,
                                 const BoneMap& map, bool retarget_arm_pose,
                                 bool retarget_limb_lengths,
                                 float out_pos_mats[kChamp1BoneCount * 16],
                                 float out_nrm_mats[kChamp1BoneCount * 16],
                                 LimbRetargetReport* out_report = nullptr,
                                 bool retarget_leg_pose = false,
                                 const ManualPoseAlign* manual_align = nullptr,
                                 bool retarget_spine_length = false,
                                 float out_joint_pos[kChamp1BoneCount * 3] = nullptr);

// Retargets a CHAMP1 54x12 3x4 row-major skinning palette onto an avatar's own rest joint
// positions so every parent/child seam pivots around the avatar's actual joints (zero tearing)
// while preserving natural human proportions.
void RetargetPaletteToAvatarRest(const float champ_pal[kChamp1BoneCount * 12],
                                 const float avatar_rest_pos[kChamp1BoneCount * 3],
                                 float out_pal[kChamp1BoneCount * 12],
                                 float out_joint_pos[kChamp1BoneCount * 3]);

// Resolves a single source bone index to a final CHAMP1 bone index (0..53) or preserved extra
// bone index (54..255) when present in optional extra_bone_map.
int32_t ResolveBoneToChamp1(int32_t src_bone, const std::vector<SourceBoneInfo>& src_bones,
                            const BoneMap& map,
                            const std::unordered_map<int32_t, uint16_t>* extra_bone_map = nullptr);

// Given arbitrary raw (bone_index, weight) pairs for one vertex, remaps, sums duplicates,
// keeps top 4 influences, and normalizes uint8 weights strictly to sum == 255.
void RemapAndNormalizeWeights(const std::vector<std::pair<int32_t, float>>& raw_influences,
                              const std::vector<SourceBoneInfo>& src_bones, const BoneMap& map,
                              uint16_t out_indices[4], uint8_t out_weights[4],
                              const std::unordered_map<int32_t, uint16_t>* extra_bone_map = nullptr);

// Generates 54x12 row-major 3x4 affine skinning matrices (current_model * inv_bind) for preview.
void ComputePreviewBonePalette(PreviewPose pose, float time_sec,
                               float out_pal[kChamp1BoneCount * 12],
                               float out_joint_pos[kChamp1BoneCount * 3]);

}  // namespace agent_builder
