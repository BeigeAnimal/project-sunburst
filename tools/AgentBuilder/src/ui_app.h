#pragma once

#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "agent_project.h"
#include "game_anims.h"
#include "preview_d3d12.h"

struct ImFont;

namespace agent_builder {

class AgentBuilderUI {
 public:
  void Initialize(HWND hwnd, D3D12PreviewApp* preview, ImFont* font_bold = nullptr);
  void DrawAndRender(float dt_sec);
  void HandleDroppedFile(const std::string& path, int drop_x = -1, int drop_y = -1);
  // Returns true if the window may close immediately; otherwise opens the Unsaved Changes dialog.
  bool RequestClose();

 private:
  void DrawToolbar();
  void DrawLeftPanel();
  void DrawPreviewPanel(float dt_sec);
  void DrawStatusBar();

  void TabAgent();
  void TabSources();
  void TabLevels();
  void TabMaterials();
  void TabBones();
  void TabBendyBones();

  void ActionOpenProject();
  bool ActionSaveProject();
  bool HasUnsavedChanges() const;
  void MarkProjectClean();
  void UpdateWindowTitle(bool dirty);
  void DrawExitPromptModal();
  void ActionAddFbx();
  void ActionBrowseThumbnail();
  void ActionCaptureThumbnail();
  void ActionClearThumbnail();
  void ActionExport(bool install_to_game, bool compact_p2p = false);
  void ActionLoadGameAnims();
  void ActionSaveBoneMap(FbxSourceEntry& src);
  void ActionLoadBoneMap(FbxSourceEntry& src);
  void DrawBoneSilhouette(const FbxSourceEntry& src);
  void DrawBoneSlotRow(FbxSourceEntry& src, int champ1_idx, bool required, bool& changed);
  bool DrawSkeletonAlignmentControls();
  std::string DetectGameCustomAgentsDir() const;
  void SetStatus(const std::string& msg, bool is_error = false);
  void ApplyDraculaTheme();
  void LoadLayoutPrefs();
  void SaveLayoutPrefs() const;
  void ResetLayoutPrefs();
  bool DrawVSplitter(const char* id, float& size, float min_sz, float max_sz, bool invert,
                     float reset_sz);
  bool DrawHSplitter(const char* id, float& size, float min_sz, float max_sz, bool invert,
                     float reset_sz);

  HWND hwnd_ = nullptr;
  D3D12PreviewApp* preview_ = nullptr;
  ImFont* font_bold_ = nullptr;
  AgentProject proj_{};
  GameAnimLibrary game_anims_{};
  PreviewOptions opts_{};
  PreviewCamera cam_{};

  std::string project_path_;
  std::string last_export_path_;
  ExportReport last_report_{};
  bool has_export_report_ = false;

  int selected_source_ = 0;
  int selected_mat_ = 0;
  int bone_ui_mode_ = 0;        // 0=Unity Humanoid, 1=All Source Bones
  int bone_avatar_view_ = 0;    // 0=Body, 1=Head, 2=Left Hand, 3=Right Hand
  int selected_champ1_bone_ = -1;
  int selected_bendy_profile_ = 0;
  char bone_filter_[64]{};
  char bone_pick_filter_[64]{};
  char anim_filter_[64]{};
  char bendy_root_filter_[64]{};
  char bendy_ignore_filter_[64]{};

  std::string status_msg_ = "Ready. Add an FBX file or drag & drop one onto the window.";
  bool status_is_error_ = false;
  float anim_time_ = 0.0f;
  bool dragging_orbit_ = false;
  bool dragging_pan_ = false;

  // Adjustable layout state (persisted to %LOCALAPPDATA%\AgentBuilder\layout.json).
  float left_panel_w_ = 420.0f;
  float morph_strip_h_ = 112.0f;
  float bone_canvas_h_ = 232.0f;
  float bendy_prof_h_ = 116.0f;
  float bendy_roots_h_ = 128.0f;
  float ui_scale_ = 1.0f;
  float option_spacing_y_ = 6.0f;
  bool show_inspector_ = true;
  bool inspector_on_right_ = false;
  bool install_use_auto_ = true;
  std::string install_dir_;
  std::string detected_install_dir_;
  int preview_color_idx_ = 0;
  struct TexDropRect {
    int mat_idx = -1;
    TexUsage usage = TexUsage::kAlbedo;
    const char* label = "";
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
  };
  std::vector<TexDropRect> tex_drop_rects_;
  bool layout_dirty_ = false;
  std::string saved_fingerprint_;
  std::string last_window_title_;
  float dirty_check_accum_ = 0.0f;
  bool open_exit_prompt_ = false;
  bool force_close_ = false;
};

}  // namespace agent_builder
