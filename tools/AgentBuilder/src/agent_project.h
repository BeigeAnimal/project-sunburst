#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bendy_bones.h"
#include "fbx_importer.h"
#include "texture_converter.h"

namespace agent_builder {

struct ProjectMaterial {
  std::string id;
  std::string display_name;
  std::string albedo_path;
  std::string normal_path;
  std::string mask_path;
  std::string emissive_path;
  RgbaImage albedo_img;
  RgbaImage normal_img;
  RgbaImage mask_img;
  RgbaImage emissive_img;
  bool alpha_is_transparency = false;  // Albedo only
  bool invert_alpha = false;           // Albedo only
  float fallback_color[4]{0.8f, 0.8f, 0.8f, 1.0f};
  int alpha_mode = 0;       // 0=opaque, 1=cutout (mask), 2=transparent (blend)
  float alpha_cutoff = 0.5f;
  float alpha_scale = 1.0f;
  bool double_sided = false;
  float emissive_intensity = 1.0f;
  bool emissive_tint_with_agent = false;
  int tint_policy = 0;      // 0=none, 1=mask_r, 2=override_argb
  bool flip_normal_y = false;
  int shading_mode = 0;     // 0=standard, 1=toon
  float shadow_color[3]{0.68f, 0.62f, 0.74f};
  float shadow_threshold = 0.50f;
  float shadow_softness = 0.08f;
  float rim_color[3]{0.95f, 0.96f, 1.00f};
  float rim_strength = 0.05f;
  float rim_power = 4.0f;
  float spec_strength = 0.01f;
  float spec_smoothness = 0.50f;
  bool outline_enable = false;
  float outline_width = 0.0025f;
  float outline_color[3]{0.12f, 0.10f, 0.14f};
};

struct LevelMorphWeight {
  uint32_t target_id = 0u;
  float weight = 0.0f;
};

struct LevelPartEntry {
  int source_idx = 0;
  int mesh_idx = 0;
  std::string slot = "body";
  bool visible = true;
  std::vector<LevelMorphWeight> morph_weights;
};

struct ProjectLevel {
  uint32_t tier = 1u;
  std::vector<LevelPartEntry> parts;
};

struct BakedMeshCache {
  std::vector<BakedVertex> verts;
  std::vector<ImportedMorphTarget> morphs;
  std::vector<int32_t> submesh_global_mat;
  float bbox_min[3]{};
  float bbox_max[3]{};
  uint32_t crc32 = 0u;
  LimbRetargetReport limb_report{};
};

struct FbxSourceEntry {
  ImportedFbx data;
  std::vector<int32_t> local_to_global_mat;
  std::vector<BakedMeshCache> baked_meshes;
  bool has_baked_joints = false;
  float baked_joint_pos[kChamp1BoneCount * 3]{};
  std::vector<CompiledBendyBone> bendy_bones;
  std::unordered_map<int32_t, uint16_t> extra_bone_map;
};

struct ExportOptions {
  bool compact_p2p = false;
  bool only_referenced_meshes = true;
  bool include_unused_morphs = false;
  bool enforce_p2p_limits = false;
  int override_max_dim = 0;    // 0 = use project / preset default
  int override_quality = -1;   // -1 = use project / preset default
};

struct P2pBudgetCheck {
  bool ok = true;
  uint32_t max_verts = 0u;
  uint32_t max_tris = 0u;
  uint32_t max_morphs = 0u;
  uint32_t max_deltas = 0u;
  uint32_t mesh_count = 0u;
  uint32_t mat_count = 0u;
  uint32_t tex_count_est = 0u;
  uint64_t est_archive_bytes = 0u;
  std::vector<std::string> warnings;
};

struct ExportReport {
  std::string output_path;
  std::string sha256_hex;
  uint64_t archive_bytes = 0u;
  uint64_t p2p_cap_bytes = 12u * 1024u * 1024u;
  bool fits_p2p_cap = true;
  bool used_compact_p2p = false;
  bool has_thumbnail = false;
  uint32_t used_tex_dim = 0u;
  uint32_t mesh_count = 0u;
  uint32_t morph_file_count = 0u;
  uint32_t texture_count = 0u;
  std::string summary;
};

struct AgentProject {
  std::string uuid;
  std::string display_name = "My Custom Agent";
  std::string author = "";
  std::string version = "1.0.0";
  std::string description = "";

  // Vanilla fallback (always safe for unmodded/downloading peers).
  int fallback_head_id = 0;   // 0..3
  int fallback_color_id = 0;  // 0..3
  uint32_t fallback_argb = 0xFF273B61u;

  // Rig & transform adjustments applied on bake/export.
  bool inherit_game_scale = true;
  float scale_override = 1.0f;
  float import_scale = 1.0f;
  float import_yaw_deg = 0.0f;
  float import_offset[3]{0.0f, 0.0f, 0.0f};
  bool preserve_proportions = true;     // Pivots animations around avatar joints (prevents tearing/warping)
  bool retarget_arms_to_champ1 = true;  // Rotates T-pose/custom arms into CHAMP1 -36.2 deg rest pose
  bool retarget_legs_to_champ1 = true;  // Rotates straight legs/feet into CHAMP1 rest stance
  bool retarget_limb_lengths = false;   // Optionally resizes arm/leg segment lengths to CHAMP1
  bool retarget_spine_length = false;   // Optionally resizes torso/spine height to CHAMP1
  ManualPoseAlign manual_pose_align{};  // Optional manual symmetric limb & spine alignment offsets

  // Evolution
  int evolution_mode = 2;  // 0=multi_mesh, 1=blend_shapes, 2=mixed
  float morph_transition_sec = 0.35f;

  // Textures & co-op
  int tex_max_dim = 1024;  // P2P-friendly default
  int tex_quality = 1;     // 0=Fast, 1=Balanced, 2=High
  bool allow_p2p_share = true;
  bool include_unused_morphs = false;  // Keep unused blend shapes out of exported .cd2agent

  // Optional 256x256 portrait thumbnail embedded as thumbnail.png.
  std::string thumbnail_path;
  RgbaImage thumbnail_img;

  std::vector<FbxSourceEntry> sources;
  std::vector<ProjectMaterial> materials;
  std::vector<BendyProfile> bendy_profiles;
  ProjectLevel levels[5];
};

std::string GenerateUuidV4();
void InitEmptyProject(AgentProject& proj);
bool AddFbxSource(AgentProject& proj, const std::string& fbx_path, std::string& err);
void RemoveFbxSource(AgentProject& proj, int source_idx);
void RebakeAllMeshes(AgentProject& proj);
void AutoFitToChamp1(AgentProject& proj);
void AssignDefaultsToEmptyLevels(AgentProject& proj);
void AutoInferEvolutionMode(AgentProject& proj);

bool ReloadMaterialTexture(ProjectMaterial& mat, TexUsage usage, const std::string& path,
                           std::string& err);

RgbaImage MakeThumbnail256(const RgbaImage& src);
bool EncodePngRgba(const RgbaImage& img, std::vector<uint8_t>& out_png, std::string& err);
bool WritePngFile(const std::string& path, const RgbaImage& img, std::string& err);
bool LoadProjectThumbnail(AgentProject& proj, const std::string& path, std::string& err);
void ClearProjectThumbnail(AgentProject& proj);

void ApplyCompactP2pPreset(AgentProject& proj);
P2pBudgetCheck CheckP2pReadiness(const AgentProject& proj, bool compact_mode = false);

bool SaveAgentProject(const AgentProject& proj, const std::string& path, std::string& err);
bool LoadAgentProject(const std::string& path, AgentProject& proj, std::string& err);
std::string ComputeProjectFingerprint(const AgentProject& proj);

bool ExportCd2AgentBundle(const AgentProject& proj, const std::string& out_path,
                          ExportReport& report, std::string& err,
                          const ExportOptions* opts = nullptr);

// Computes SHA-256 hex string via Windows BCrypt.
bool ComputeSha256Hex(const uint8_t* data, size_t size, std::string& out_hex);

// Canonical vanilla color presets matching Crackdown 2 default palette.
struct VanillaColorPreset {
  const char* name;
  const char* guid;
  uint32_t argb;
};
inline constexpr VanillaColorPreset kVanillaColors[4] = {
    {"Agency Blue", "c485d679af01d5478500ab7f73da12ad", 0xFF273B61u},
    {"Dark Grey",   "5d6c7a8b9c0d1e2f3a4b5c6d7e8f9a01", 0xFF2D3237u},
    {"Mid Grey",    "6d7c8a9b0c1d2e3f4a5b6c7d8e9f0a02", 0xFF50647Du},
    {"Light Grey",  "7d8c9a0b1c2d3e4f5a6b7c8d9e0f1a03", 0xFF7882A0u},
};

}  // namespace agent_builder
