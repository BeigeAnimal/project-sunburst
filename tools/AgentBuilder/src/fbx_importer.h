#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bone_mapper.h"
#include "texture_converter.h"

namespace agent_builder {

struct RawVertex {
  float pos[3]{};
  float norm[3]{0.0f, 1.0f, 0.0f};
  float uv0[2]{};  // DirectX v = 1 - v_fbx
  uint32_t src_control_vertex = 0u;
  std::vector<std::pair<int32_t, float>> raw_weights;  // (src_bone_idx, weight)
};

struct BakedVertex {
  float pos[3]{};
  float norm[3]{0.0f, 1.0f, 0.0f};
  float tang[4]{1.0f, 0.0f, 0.0f, 1.0f};
  float uv0[2]{};
  uint16_t bone_indices[4]{1, 1, 1, 1};
  uint8_t bone_weights[4]{255, 0, 0, 0};
  uint32_t reserved = 0u;
};
static_assert(sizeof(BakedVertex) == 64, "BakedVertex must be 64 bytes");

struct ImportedSubmesh {
  uint32_t index_start = 0u;
  uint32_t index_count = 0u;
  int32_t local_material_idx = 0;  // indexes ImportedFbx::materials
  float bbox_min[3]{};
  float bbox_max[3]{};
};

struct ImportedMorphDelta {
  uint32_t vertex_index = 0u;
  float dpos[3]{};
  float dnorm[3]{};
};

struct ImportedMorphTarget {
  uint32_t target_id = 0u;
  std::string name;
  float default_weight = 0.0f;
  std::vector<ImportedMorphDelta> deltas;
};

struct ImportedMesh {
  std::string id;
  std::string display_name;
  std::vector<RawVertex> raw_vertices;
  std::vector<uint32_t> indices;  // triangle list, CCW
  std::vector<ImportedSubmesh> submeshes;
  std::vector<ImportedMorphTarget> morphs;
  float bbox_min[3]{};
  float bbox_max[3]{};
};

struct ImportedTextureRef {
  std::string path;
  RgbaImage embedded_image;  // populated when embedded inside FBX
  bool has_embedded = false;
};

struct ImportedMaterial {
  std::string name;
  ImportedTextureRef albedo;
  ImportedTextureRef normal;
  ImportedTextureRef mask;
  ImportedTextureRef emissive;
  float diffuse_color[4]{0.8f, 0.8f, 0.8f, 1.0f};
  bool double_sided = false;
  bool alpha_mask = false;
};

struct ImportedFbx {
  std::string path;
  std::string display_name;
  std::vector<SourceBoneInfo> bones;
  BoneMap bone_map;
  std::vector<ImportedMaterial> materials;
  std::vector<ImportedMesh> meshes;
};

// Loads an FBX (binary or ASCII) using ufbx, converts to RH Y-up +Z fwd meters, triangulates,
// extracts skin weights (raw source bone indices), blend-shape sparse deltas, and materials.
bool ImportFbxFile(const std::string& path, ImportedFbx& out, std::string& err);

// Recomputes BakedVertex array (applying BoneMap + optional uniform scale + yaw rotation deg +
// tangent computation) without re-reading the FBX from disk.
void BakeImportedMesh(const ImportedMesh& mesh, const std::vector<SourceBoneInfo>& bones,
                      const BoneMap& map, float scale_mul, float yaw_deg,
                      const float offset_xyz[3], std::vector<BakedVertex>& out_verts,
                      float out_bbox_min[3], float out_bbox_max[3],
                      std::vector<ImportedMorphTarget>* out_transformed_morphs = nullptr,
                      bool retarget_arms_to_champ1 = false,
                      bool retarget_limb_lengths = false,
                      LimbRetargetReport* out_limb_report = nullptr,
                      bool retarget_legs_to_champ1 = false,
                      const ManualPoseAlign* manual_align = nullptr,
                      bool retarget_spine_length = false,
                      float out_joint_pos[kChamp1BoneCount * 3] = nullptr,
                      const std::unordered_map<int32_t, uint16_t>* extra_bone_map = nullptr);

}  // namespace agent_builder
