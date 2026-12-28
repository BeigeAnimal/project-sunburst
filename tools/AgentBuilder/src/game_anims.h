#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "champ1_skeleton.h"

namespace agent_builder {

struct AnimVecKey {
  float t = 0.0f;
  float v[3]{};
};

struct AnimQuatKey {
  float t = 0.0f;
  float q[4]{0.0f, 0.0f, 0.0f, 1.0f};  // x, y, z, w
};

struct GameAnimClip {
  std::string asset_name;     // e.g. "MP1_CA005_001_Run_Fwd"
  std::string display_name;   // Friendly name for curated clips or cleaned asset name
  bool curated = false;
  float duration = 0.0f;
  std::vector<AnimQuatKey> rot_keys[kChamp1BoneCount];
  std::vector<AnimVecKey> pos_keys[kChamp1BoneCount];
};

class GameAnimLibrary {
 public:
  // Auto-detects game/Global.dff near the executable, CWD, or CD2_GAME_DIR.
  bool AutoLoad(std::string& out_status);
  bool LoadFromGlobalDff(const std::string& dff_path, std::string& out_error);

  bool IsLoaded() const { return loaded_; }
  const std::string& SourcePath() const { return source_path_; }
  const std::vector<GameAnimClip>& Clips() const { return clips_; }
  const std::vector<int>& CuratedIndices() const { return curated_indices_; }

  // Evaluates clip at time_sec (looping), writing 54x12 3x4 skinning matrices and 54x3 joint pos.
  bool EvaluateClip(int clip_index, float time_sec,
                    float out_pal[kChamp1BoneCount * 12],
                    float out_joint_pos[kChamp1BoneCount * 3]) const;

 private:
  bool loaded_ = false;
  std::string source_path_;
  float base_local_pos_[kChamp1BoneCount][3]{};
  float base_local_q_[kChamp1BoneCount][4]{};
  std::vector<GameAnimClip> clips_;
  std::vector<int> curated_indices_;
};

}  // namespace agent_builder
