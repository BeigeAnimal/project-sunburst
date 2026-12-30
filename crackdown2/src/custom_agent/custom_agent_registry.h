#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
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
  uint32_t fallback_argb = 0xFF273B61u;
};

enum class AgentUiFocus : uint8_t {
  kVanillaGrid = 0,
  kPlusFocused = 1,
  kListOpen = 2,
};

struct AgentListEntry {
  bool is_vanilla = false;
  std::string key;
  std::string display_name;
  std::string subtitle;
  uint8_t fallback_head_id = 0;
  uint8_t fallback_color_id = 0;
  uint32_t fallback_argb = 0xFF273B61u;
  uint32_t thumb_width = 0;
  uint32_t thumb_height = 0;
  std::vector<uint8_t> thumb_rgba;
};

class CustomAgentRegistry {
 public:
  using CreateTextureFn = std::function<uint64_t(uint32_t w, uint32_t h, const uint8_t* rgba)>;
  using DestroyTextureFn = std::function<void(uint64_t tex_id)>;

  static CustomAgentRegistry& Instance();

  void Initialize(const std::filesystem::path& user_data_root,
                  const std::filesystem::path& exe_dir);
  void Shutdown();
  void SetTextureCallbacks(CreateTextureFn create_fn, DestroyTextureFn destroy_fn);
  uint64_t CreateUiTexture(uint32_t w, uint32_t h, const uint8_t* rgba) const;
  void DestroyUiTexture(uint64_t tex_id) const;

  void Refresh();

  void NotifyScreen13Tick(uint32_t game_mode, int32_t panel_idx = -1, int32_t item_idx = -1);
  bool IsScreen13Active() const;
  int32_t GetScreen13PanelIndex() const;
  bool FilterScreen13Pad(uint16_t& inout_buttons, int16_t& inout_lx, int16_t& inout_ly);
  AgentUiFocus GetUiFocus() const;
  size_t GetFocusedIndex() const;
  void SetFocusedIndex(size_t idx);
  void SetListOpen(bool open);
  bool ConsumeScrollToFocused();

  void SelectNext();
  void SelectPrev();
  void SelectByIndex(size_t idx);
  void PreviewByIndex(size_t idx);
  void ConfirmSelectionAndAdvance(size_t idx);
  void CancelListPreview();

  void RecordVanillaHead(uint32_t head_id);
  void RecordVanillaColor(uint32_t color_id, uint32_t argb);
  bool ConsumePendingFallback(uint8_t& out_head_id, uint8_t& out_color_id, uint32_t& out_argb,
                              bool& out_advance_to_color);

  bool IsCustomAgentDownloadEnabled() const;
  void SetCustomAgentDownloadEnabled(bool enabled);

  RegistrySnapshot GetSnapshot() const;
  uint64_t GetListEntries(std::vector<AgentListEntry>& out_entries, size_t& out_selected,
                          std::string& out_status_note, bool& out_env_override,
                          std::string& out_env_name, ModeBucket& out_mode) const;
  uint64_t GetListGeneration() const;

  void SetBlockedStageRects(bool list_open, float btn_x0, float btn_y0, float btn_x1, float btn_y1,
                            float list_x0, float list_y0, float list_x1, float list_y1);
  bool IsPointBlockedByAgentUi(float stage_x, float stage_y) const;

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
  uint64_t list_gen_ = 1;
  std::string last_scan_status_;

  bool pending_fallback_apply_ = false;
  bool pending_fallback_advance_ = false;
  uint8_t pending_fallback_head_ = 0;
  uint8_t pending_fallback_color_ = 0;
  uint32_t pending_fallback_argb_ = 0xFF273B61u;

  mutable std::mutex tex_cb_mu_;
  CreateTextureFn create_tex_fn_;
  DestroyTextureFn destroy_tex_fn_;

  std::atomic<int64_t> screen13_last_ms_{0};
  std::atomic<int32_t> screen13_panel_idx_{-1};
  std::atomic<int32_t> screen13_item_idx_{-1};
  std::atomic<bool> ui_list_open_{false};
  std::atomic<uint8_t> ui_focus_{0};
  std::atomic<size_t> focused_index_{0};
  std::atomic<bool> scroll_to_focused_{false};
  std::atomic<float> ui_btn_rect_[4]{};
  std::atomic<float> ui_list_rect_[4]{};

  std::mutex nav_mu_;
  uint16_t nav_prev_btns_ = 0u;
  uint16_t nav_suppress_until_rel_ = 0u;
  int64_t nav_ud_next_repeat_ms_ = 0;
  int8_t nav_ud_dir_ = 0;
  int8_t nav_prev_stick_x_ = 0;
  int8_t nav_prev_stick_y_ = 0;
  bool nav_stick_suppress_x_ = false;
  bool nav_stick_suppress_y_ = false;
};

}  // namespace crackdown2::custom_agent
