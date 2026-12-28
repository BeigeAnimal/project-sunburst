#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "custom_agent/cd2agent_bundle.h"
#include "custom_agent/custom_agent_p2p.h"

namespace rex::ui {
class IDialog;
}

namespace crackdown2::custom_agent {

enum class ModeBucket : uint8_t {
  kCampaign = 0,
  kDeluge = 1,
  kMultiplayer = 2,
};

struct ModeProfile {
  std::string active_uuid;
  std::string active_sha256;
  uint8_t fallback_head_id = 0;
  uint8_t fallback_color_id = 0;
  uint32_t fallback_argb = 0xFF273B61u;
};

struct RegistrySnapshot {
  ModeBucket mode = ModeBucket::kCampaign;
  size_t selected_index = 0;  // 0 = VANILLA, 1..N = summaries[i-1]
  size_t total_count = 1;
  bool env_override = false;
  std::string env_override_name;
  std::string display_name;
  std::string subtitle;
  std::string status_note;
  uint8_t fallback_head_id = 0;
  uint8_t fallback_color_id = 0;
};

class CustomAgentRegistry {
 public:
  static CustomAgentRegistry& Instance();

  void Initialize(const std::filesystem::path& user_data_root,
                  const std::filesystem::path& exe_dir);
  void Refresh();

  void NotifyScreen13Tick(uint32_t game_mode);
  bool IsScreen13Active() const;

  void SelectNext();
  void SelectPrev();
  void SelectByIndex(size_t idx);

  void RecordVanillaHead(uint32_t head_id);
  void RecordVanillaColor(uint32_t color_id, uint32_t argb);

  bool IsCustomAgentDownloadEnabled() const;
  void SetCustomAgentDownloadEnabled(bool enabled);

  RegistrySnapshot GetSnapshot() const;
  std::unique_ptr<rex::ui::IDialog> CreateAgentSetupDialog();

 private:
  CustomAgentRegistry() = default;

  static ModeBucket BucketForGameMode(uint32_t game_mode);
  static const char* BucketKey(ModeBucket b);
  static const char* BucketLabel(ModeBucket b);

  void LoadSidecarLocked();
  void SaveSidecarLocked() const;
  void ScanFoldersLocked();
  size_t ResolveSelectionLocked(const ModeProfile& prof) const;
  void ApplySelectionToRendererLocked();

  mutable std::mutex mu_;
  bool initialized_ = false;
  std::filesystem::path user_data_root_;
  std::filesystem::path exe_dir_;
  std::filesystem::path sidecar_path_;

  ModeBucket active_mode_ = ModeBucket::kCampaign;
  ModeProfile profiles_[3]{};
  P2pSettings p2p_settings_{};
  std::vector<Cd2AgentSummary> bundles_;
  size_t selected_index_ = 0;  // 0 = VANILLA
  std::string last_scan_status_;

  std::atomic<int64_t> screen13_last_ms_{0};
};

}  // namespace crackdown2::custom_agent
