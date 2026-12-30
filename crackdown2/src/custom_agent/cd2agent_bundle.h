#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dxgiformat.h>

namespace crackdown2::custom_agent {

constexpr uint32_t kMaxLocalArchiveBytes = 64u * 1024u * 1024u;
constexpr uint32_t kMaxLocalUncompBytes = 256u * 1024u * 1024u;
constexpr uint32_t kMaxLocalEntries = 256u;
constexpr uint32_t kMaxVerticesPerMesh = 400000u;
constexpr uint32_t kMaxTrisPerMesh = 250000u;
constexpr uint32_t kMaxMorphTargets = 64u;
constexpr uint32_t kMaxDeltasPerMorph = 500000u;
constexpr uint32_t kMaxTextureDim = 4096u;
constexpr uint32_t kMaxP2pArchiveBytes = 12u * 1024u * 1024u;
constexpr uint32_t kMaxP2pUncompBytes = 96u * 1024u * 1024u;
constexpr uint32_t kMaxP2pEntries = 256u;
constexpr uint32_t kMaxP2pVerticesPerMesh = kMaxVerticesPerMesh;
constexpr uint32_t kMaxP2pTrisPerMesh = kMaxTrisPerMesh;
constexpr uint32_t kMaxP2pMorphTargets = kMaxMorphTargets;
constexpr uint32_t kMaxP2pDeltasPerMorph = kMaxDeltasPerMorph;
constexpr uint32_t kMaxP2pTextureDim = kMaxTextureDim;
constexpr uint32_t kCanonicalBoneCount = 54u;
constexpr uint32_t kMaxTotalBones = 512u;
constexpr uint32_t kMaxExtraBones = kMaxTotalBones - kCanonicalBoneCount;  // 458

struct BendyProfileDef {
  bool enabled = true;
  float pull = 0.25f;
  float spring = 0.35f;
  float damping = 0.22f;
  float immobile = 0.20f;
  float gravity = 0.15f;
  float max_angle_deg = 55.0f;
  float max_radius = 0.0f;
  float wind_strength = 0.0f;
  bool collide_head = false;
  bool collide_chest = false;
  bool collide_hips = false;
  float collide_padding = 0.04f;
};

struct ExtraBoneDef {
  uint16_t bone_idx = 0u;
  uint16_t parent_bone_idx = 0u;
  int32_t profile_idx = 0;
  float rest_pos[3]{};
  float tip_pos[3]{};
  float seg_len = 0.06f;
  bool is_root = false;
};

enum class AlphaMode : uint8_t {
  kOpaque = 0,
  kMask = 1,
  kBlend = 2,
};

enum class TintPolicy : uint8_t {
  kNone = 0,
  kMaskR = 1,
  kOverrideArgb = 2,
};

enum class ShadingMode : uint8_t {
  kStandard = 0,
  kToon = 1,
};

struct Cd2Vertex {
  float pos[3];
  float norm[3];
  float tang[4];
  float uv0[2];
  uint16_t bone_indices[4];
  uint8_t bone_weights[4];
  uint32_t reserved;
};
static_assert(sizeof(Cd2Vertex) == 64, "Cd2Vertex must be 64 bytes");

struct Cd2Submesh {
  uint32_t index_start = 0;
  uint32_t index_count = 0;
  uint32_t material_index = 0;
  uint32_t flags = 0;
  float bbox_min[3]{};
  float bbox_max[3]{};
};

struct Cd2MorphTarget {
  uint32_t target_id = 0;
  uint32_t delta_start = 0;
  uint32_t delta_count = 0;
  float default_weight = 0.0f;
  std::string name;
};

struct Cd2MorphDelta {
  uint32_t vertex_index = 0;
  float dpos[3]{};
  float dnorm[3]{};
  float dtang[3]{};
};

struct Cd2MorphSet {
  uint32_t vertex_count = 0;
  uint32_t mesh_crc32 = 0;
  bool has_dtang = false;
  std::vector<Cd2MorphTarget> targets;
  std::vector<Cd2MorphDelta> deltas;
};

struct Cd2MeshData {
  std::string id;
  uint32_t bone_count = kCanonicalBoneCount;
  uint32_t mesh_crc32 = 0;
  float bbox_min[3]{};
  float bbox_max[3]{};
  std::vector<Cd2Vertex> vertices;
  std::vector<uint32_t> indices;
  std::vector<Cd2Submesh> submeshes;
  bool has_morphs = false;
  Cd2MorphSet morphs;
};

struct DdsMipLevel {
  uint32_t width = 1;
  uint32_t height = 1;
  uint32_t row_pitch = 0;
  uint32_t slice_pitch = 0;
  uint32_t data_offset = 0;
};

struct DdsTextureData {
  std::string path;
  uint32_t width = 1;
  uint32_t height = 1;
  uint32_t mip_count = 1;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  std::vector<DdsMipLevel> mips;
  std::vector<uint8_t> pixels;
};

struct MaterialDef {
  std::string id;
  std::string albedo_path;
  std::string normal_path;
  std::string mask_path;
  std::string emissive_path;
  AlphaMode alpha_mode = AlphaMode::kOpaque;
  float alpha_cutoff = 0.5f;
  float alpha_scale = 1.0f;
  bool double_sided = false;
  float emissive_intensity = 1.0f;
  bool emissive_tint_with_agent = false;
  TintPolicy tint_policy = TintPolicy::kNone;
  ShadingMode shading_mode = ShadingMode::kStandard;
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

struct MorphWeightDef {
  uint32_t target_id = 0;
  float weight = 0.0f;
};

struct LevelPartDef {
  std::string mesh_id;
  std::string slot;
  bool visible = true;
  std::vector<MorphWeightDef> morph_weights;
};

struct LevelDef {
  uint32_t tier = 1;
  std::vector<LevelPartDef> parts;
};

struct Cd2AgentBundle {
  std::string source_path;
  std::string sha256_hex;
  std::string uuid;
  std::string display_name;
  std::string author;
  std::string version;

  uint8_t fallback_head_id = 0;
  uint8_t fallback_color_id = 0;
  uint32_t fallback_argb = 0xFF273B61u;
  std::string fallback_color_guid;

  bool inherit_game_scale = true;
  float scale_override = 1.0f;
  float morph_transition_sec = 0.35f;
  std::string evolution_driver = "armor_lv";
  bool has_rest_bone_pos = false;
  float rest_bone_pos[kCanonicalBoneCount * 3]{};
  std::vector<BendyProfileDef> bendy_profiles;
  std::vector<ExtraBoneDef> extra_bones;

  std::vector<MaterialDef> materials;
  std::vector<Cd2MeshData> meshes;
  std::unordered_map<std::string, uint32_t> mesh_index_by_id;
  std::unordered_map<std::string, DdsTextureData> textures;
  std::array<LevelDef, 5> levels{};

  bool allow_p2p_share = true;
};

struct Cd2AgentSummary {
  std::string path;
  std::string sha256_hex;
  std::string uuid;
  std::string display_name;
  std::string author;
  std::string version;
  std::string evolution_mode;
  uint8_t fallback_head_id = 0;
  uint8_t fallback_color_id = 0;
  uint32_t fallback_argb = 0xFF273B61u;
  uint64_t file_size = 0;
  bool allow_p2p_share = true;
  uint32_t thumb_width = 0;
  uint32_t thumb_height = 0;
  std::vector<uint8_t> thumb_rgba;
};

bool ComputeSha256Raw(const uint8_t* data, size_t size, uint8_t out_hash[32]);
std::string BytesToHexLower(const uint8_t* data, size_t size);
bool HexToSha256Bytes(const std::string& hex, uint8_t out_hash[32]);

bool LoadCd2AgentSummary(const std::string& path, Cd2AgentSummary& out_summary,
                         std::string& out_error);
bool LoadCd2AgentBundleFromMemory(const uint8_t* data, size_t size, const std::string& source_path,
                                  Cd2AgentBundle& out_bundle, std::string& out_error,
                                  bool p2p_mode = false);
bool LoadCd2AgentBundle(const std::string& path, Cd2AgentBundle& out_bundle, std::string& out_error,
                        bool p2p_mode = false);

}  // namespace crackdown2::custom_agent
