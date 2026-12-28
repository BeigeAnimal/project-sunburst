#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "bone_mapper.h"
#include "champ1_skeleton.h"

namespace agent_builder {

constexpr uint32_t kMaxTotalBones = 512u;
constexpr uint32_t kMaxExtraBones = kMaxTotalBones - kChamp1BoneCount;  // 458

struct BendyProfile {
  std::string name = "New Profile";
  bool enabled = true;
  std::vector<std::string> root_bones;    // Multiple root bone names share this profile
  std::vector<std::string> ignore_bones;  // Optional bone names excluded under roots
  bool ignore_other_roots = true;         // Stop chain at another assigned root

  // Physics tuning
  float pull = 0.25f;            // 0..1 return toward rest pose
  float spring = 0.35f;          // 0..1 bounce / elasticity
  float damping = 0.22f;         // 0..1 velocity loss
  float immobile = 0.20f;        // 0..1 parent/world motion suppression
  float gravity = 0.15f;         // -1..1 downward sag (+ down, - up)
  float max_angle_deg = 55.0f;   // 0..170 cone limit around rest direction
  float max_radius = 0.0f;       // 0..0.25m collider radius padding
  float wind_strength = 0.0f;    // 0..1 subtle ambient breeze sway

  // Optional automatic body sphere colliders
  bool collide_head = false;
  bool collide_chest = false;
  bool collide_hips = false;
  float collide_padding = 0.04f;
};

struct CompiledBendyBone {
  uint16_t bone_idx = 0u;        // 54 .. kMaxTotalBones - 1
  uint16_t parent_bone_idx = 0u; // 0..53 (CHAMP1) or 54..bone_idx-1 (extra)
  int32_t src_bone_idx = -1;
  int32_t profile_idx = 0;
  std::string name;
  float rest_pos[3]{};           // Baked avatar rest space
  float tip_pos[3]{};            // Child position or extrapolated leaf end
  float seg_len = 0.06f;
  bool is_root = false;
};

struct BendySimParticle {
  float prev_anchor[3]{};
  float cur_tip[3]{};
  float vel[3]{};
  bool initialized = false;
};

struct BendySimState {
  std::vector<BendySimParticle> particles;
  float pending_impulse[3]{};
  float sim_time = 0.0f;
  uint64_t topology_sig = 0ull;

  void Reset() {
    particles.clear();
    pending_impulse[0] = pending_impulse[1] = pending_impulse[2] = 0.0f;
    sim_time = 0.0f;
    topology_sig = 0ull;
  }
  void AddImpulse(float ix, float iy, float iz) {
    pending_impulse[0] += ix;
    pending_impulse[1] += iy;
    pending_impulse[2] += iz;
  }
};

// Counts how many extra bones would be preserved under a single source bone root (preview helper).
uint32_t CountBendyChainBones(const std::vector<SourceBoneInfo>& src_bones,
                              const BoneMap& bone_map, int32_t root_src_idx,
                              const std::vector<std::string>& ignore_bones,
                              const std::vector<std::string>& all_roots,
                              bool ignore_other_roots);

// Compiles only enabled bendy profile roots and their non-ignored, non-core descendants into
// extra bone slots [54 .. kMaxTotalBones - 1]. Unassigned bones are omitted (folded to CHAMP1).
void CompileBendyBones(const std::vector<SourceBoneInfo>& src_bones,
                       const BoneMap& bone_map,
                       const std::vector<SourceBoneInfo>& transformed_bones,
                       const float retarget_pos_mats[kChamp1BoneCount * 16],
                       const std::vector<BendyProfile>& profiles,
                       std::vector<CompiledBendyBone>& out_bones,
                       std::unordered_map<int32_t, uint16_t>& out_src_to_extra);

// Steps bendy bone simulation and writes skinning matrices into out_pal[b * 12] for b >= 54.
// Also optionally outputs animated anchor & tip positions for viewport debug drawing.
void StepBendyBones(const std::vector<BendyProfile>& profiles,
                    const std::vector<CompiledBendyBone>& bones,
                    BendySimState& state,
                    float dt_sec,
                    const float champ_joint_pos[kChamp1BoneCount * 3],
                    float inout_pal[kMaxTotalBones * 12],
                    std::vector<float>* out_anchors_xyz = nullptr,
                    std::vector<float>* out_tips_xyz = nullptr,
                    const float avatar_rest_pos[kChamp1BoneCount * 3] = nullptr);

}  // namespace agent_builder
