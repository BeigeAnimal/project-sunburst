// crackdown2 - Mouse menu navigation, tactical map mouse controls, and custom Agency HUD cursor.
//
// Bridges physical window pointer coordinates into Crackdown 2's 1280x720 Scaleform UI stage,
// drives hover/click/wheel/right-click navigation across Main Menu, Options, Pause Menu (including
// top tabs and sidebar), Popups, Sliders, Title Screen, and Tactical/Drop Maps, and exposes live
// cursor state to D3D12ImmediateDrawer::RenderCustomCursor().

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>

#include <rex/hid/input_system.h>

struct PPCContext;

namespace crackdown2 {

enum class CursorVisualMode : uint8_t {
  kHidden = 0,
  kDefault = 1,
  kHover = 2,
  kMapTarget = 3,
  kMapPan = 4,
};

struct CursorRenderState {
  bool visible = false;
  float x = 0.0f;            // Physical backbuffer pixels
  float y = 0.0f;            // Physical backbuffer pixels
  CursorVisualMode mode = CursorVisualMode::kHidden;
  bool lmb_down = false;
  float click_pulse = 0.0f;  // 0..1 click animation pulse
  float hover_blend = 0.0f;  // 0..1 smooth hover transition
};

class MouseMenu {
 public:
  static MouseMenu& Instance();

  void SetInputSystem(rex::hid::IInputSystem* input);
  void Shutdown();

  // Called by KbmInput::UpdatePointerMode whenever menu vs gameplay cursor state changes.
  void SetMenuCursorAllowed(bool allowed);

  // Hides the custom menu cursor when physical controller input is detected; the cursor
  // automatically reappears on mouse movement, click, or scroll wheel activity.
  void OnControllerActivity();
  // Restores KB&M cursor and Kenney outline prompts when keyboard/mouse input is detected.
  void OnKbmActivity();

  // Called by D3D12ImmediateDrawer::RenderCustomCursor() on the render thread.
  CursorRenderState GetCursorRenderState(uint32_t rt_w, uint32_t rt_h);

  // Called from hooks_graphics_menu.cpp's sub_823C63B0 hook before __imp__sub_823C63B0.
  // Populates out_inject_buttons with XINPUT_GAMEPAD_* edge bits to inject for this call.
  void OnCMenuScreenPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t screen,
                              uint32_t& out_inject_buttons);

  // Called from our REX_HOOK_RAW(sub_828C4448) (Pause Menu update).
  void OnPauseScreenPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t pause_screen,
                              uint32_t& out_inject_buttons);

  // Called from our REX_HOOK_RAW(sub_828915A0) (CMap::Update for Pause Map & Drop Map).
  void OnMapPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t map, bool& force_snap);
  void OnMapPostUpdate(PPCContext& ctx, uint8_t* base, uint32_t map, uint32_t pre_mode,
                       float pre_x, float pre_y, bool force_snap);

  // Called from our REX_HOOK_RAW(sub_828BE0F0) (Agency Extraction / Drop Map screen).
  void OnDropMapPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t drop_screen,
                          uint32_t& out_inject_buttons);

  // Called from our REX_HOOK_RAW(sub_828B2218) (Popup confirmation dialogs).
  void OnPopupPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t popup_screen,
                        uint32_t& out_inject_buttons);

  // Called from our REX_HOOK_RAW(sub_828F1C28) (Audio / HUD Opacity / Gamma sliders).
  void OnSliderPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t screen, int32_t slider_idx,
                         uint32_t slider_state);

  // Called from our REX_HOOK_RAW(sub_828AA858) (Title Screen "PRESS START").
  void OnTitleScreenPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t& out_inject_buttons);

  // Optional short-lived pad button pulse merged in KbmInput::ApplyToGuestPad while in menus.
  uint16_t SampleMenuPadPulse();

  // Resets drag/hover state when leaving menus for gameplay.
  void ResetMenuState();

  // Updates Scaleform footer button prompt visibility and submits Kenney KB&M outline glyphs.
  void UpdateFooterPromptGlyphs(PPCContext& ctx, uint8_t* base);

  // Tracks the Keys to the City HUD movie so sub_822EF5F0 can replace its Xbox prompts.
  void NotifyKttcMovie(uint32_t hud_obj, uint32_t mv, int32_t page, int32_t hidden_flag);

  // RAII helper to inject 1-frame rising-edge XINPUT button bits into 0x837C2648 + (slot << 6).
  struct ScopedButtonEdge {
    uint8_t* base = nullptr;
    uint32_t btn_ea = 0;
    uint32_t orig_val = 0;
    bool active = false;

    ScopedButtonEdge(uint8_t* guest_base, uint32_t inject_mask, int32_t explicit_slot = -1);
    ~ScopedButtonEdge();
    ScopedButtonEdge(const ScopedButtonEdge&) = delete;
    ScopedButtonEdge& operator=(const ScopedButtonEdge&) = delete;
  };

 private:
  MouseMenu() = default;

  struct FrameMouse {
    bool valid = false;
    bool in_window = false;
    float stage_x = 640.0f;
    float stage_y = 360.0f;
    float stage_dx = 0.0f;
    float stage_dy = 0.0f;
    bool moved = false;
    bool lmb_down = false;
    bool lmb_pressed = false;
    bool lmb_released = false;
    bool lmb_consumed = false;
    bool double_click = false;
    bool rmb_down = false;
    bool rmb_pressed = false;
    bool rmb_consumed = false;
    int32_t wheel_delta = 0;
    bool wheel_consumed = false;
    int64_t poll_ms = 0;
  };

  bool QueryClientMousePixels(uint32_t rt_w, uint32_t rt_h, float& out_px, float& out_py) const;
  bool IsGameWindowFocused() const;
  bool PollPressStartAnyInput(bool in_window, int64_t now_ms);
  bool QueryStageMouse(float& out_stage_x, float& out_stage_y) const;
  FrameMouse& PollFrameMouse();
  void SetCursorVisual(CursorVisualMode mode);
  void TriggerClickVisual();
  void QueueMenuPadPulse(uint16_t buttons, int64_t duration_ms = 55);

  rex::hid::IInputSystem* input_ = nullptr;
  std::atomic<bool> menu_cursor_allowed_{true};
  std::atomic<bool> hidden_for_controller_{false};
  std::atomic<uint8_t> cursor_mode_{static_cast<uint8_t>(CursorVisualMode::kDefault)};
  std::atomic<int64_t> cursor_mode_ms_{0};
  std::atomic<int64_t> last_click_visual_ms_{0};

  // Render-thread animation & cursor-activity tracking state.
  float anim_hover_blend_ = 0.0f;
  int64_t anim_last_ms_ = 0;
  bool have_cursor_pos_ = false;
  float last_cursor_px_ = 0.0f;
  float last_cursor_py_ = 0.0f;

  // Guest-thread menu mouse tracking state (guarded by state_mtx_).
  std::mutex state_mtx_;
  FrameMouse frame_{};
  bool have_prev_stage_ = false;
  float prev_stage_x_ = 640.0f;
  float prev_stage_y_ = 360.0f;
  bool prev_lmb_down_ = false;
  bool prev_rmb_down_ = false;
  int64_t last_lmb_press_ms_ = 0;
  float last_lmb_press_x_ = 0.0f;
  float last_lmb_press_y_ = 0.0f;
  bool wheel_hover_locked_ = false;
  float wheel_lock_x_ = 0.0f;
  float wheel_lock_y_ = 0.0f;

  // Pause menu & Tactical Map interaction state.
  uint32_t active_pause_screen_ = 0;
  int64_t active_pause_ms_ = 0;
  int32_t pending_pause_tab_ = -1;
  uint32_t active_drop_screen_ = 0;
  int64_t active_drop_ms_ = 0;
  uint32_t active_map_ = 0;
  int64_t active_map_ms_ = 0;
  float active_map_left_ = 0.0f;
  float active_map_top_ = 0.0f;
  float active_map_right_ = 0.0f;
  float active_map_bottom_ = 0.0f;
  bool map_drag_active_ = false;
  bool map_drag_moved_ = false;
  float map_drag_start_x_ = 0.0f;
  float map_drag_start_y_ = 0.0f;
  bool map_pending_confirm_a_ = false;

  // Slider drag state.
  uint32_t active_slider_state_ = 0;
  bool slider_drag_active_ = false;

  // Footer & popup prompt replacement state (guarded by state_mtx_).
  uint32_t last_fw_movie_ = 0;
  uint32_t last_fw_vis_gen_ = 0;
  bool last_fw_kbm_active_ = false;
  bool last_fw_slot_vis_[4] = {false, false, false, false};
  bool social_probe_done_ = false;
  bool slot_table_logged_ = false;
  bool last_fw_social_kbm_ = false;
  bool has_fw_social_state_ = false;
  uint32_t last_popup_movie_ = 0;
  bool last_popup_kbm_active_ = false;
  bool last_popup_opt_vis_[4] = {false, false, false, false};

  // "PRESS START" any-key / any-mouse-button rising-edge tracker.
  int64_t press_start_last_seen_ms_ = 0;
  bool press_start_prev_any_down_ = false;

  // Short pad button pulse (for title screen / cross-frame triggers).
  std::atomic<uint16_t> pulse_buttons_{0};
  std::atomic<int64_t> pulse_until_ms_{0};
};

}  // namespace crackdown2
