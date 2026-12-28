// crackdown2 - Native Keyboard & Mouse (KB&M) input manager (Crackdown 3 reference layout)
//
// Provides context-aware KB&M controls (Menus / On-Foot / Ground Vehicle / Helicopter),
// deadzone-compensated & frame-rate-independent mouse look, automatic SDL3 pointer lock/unlock,
// live in-game key rebinding, and INI persistence to <user_root>/kbm_settings.ini.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>

#include <rex/hid/input_system.h>
#include <rex/input_keys.h>

namespace crackdown2 {

enum class KbmBindKind : uint8_t {
  kNone = 0,
  kKey = 1,
  kMouse = 2,
};

struct KbmBinding {
  KbmBindKind kind = KbmBindKind::kNone;
  uint16_t code = 0;  // VirtualKey when kKey, MouseButton when kMouse

  static constexpr KbmBinding Key(rex::VirtualKey vk) {
    return {KbmBindKind::kKey, static_cast<uint16_t>(vk)};
  }
  static constexpr KbmBinding Mouse(rex::MouseButton mb) {
    return {KbmBindKind::kMouse, static_cast<uint16_t>(mb)};
  }
  bool operator==(const KbmBinding& o) const = default;
};

enum class KbmAction : uint32_t {
  kMoveForward = 0,
  kMoveBack,
  kMoveLeft,
  kMoveRight,
  kFire,
  kAimLockOn,
  kJump,
  kMeleePickup,
  kGrenade,
  kReload,
  kInteractVehicle,
  kSwapWeapon,
  kCrouch,
  kZoomBoost,
  kOrbPing,
  kCancelRace,
  kMapHeli,
  kPause,
  kCount
};

enum class GameplayContext : uint8_t {
  kOnFoot = 0,
  kGroundVehicle = 1,
  kHelicopter = 2,
  kTurret = 3,
};

class KbmInput {
 public:
  static constexpr uint32_t kActionCount = static_cast<uint32_t>(KbmAction::kCount);
  static constexpr uint32_t kSensitivitySteps = 20;  // 1..20 (Crackdown 3 scale, default 10)
  static constexpr uint32_t kSmoothingPresetCount = 3;  // OFF, LOW, MEDIUM
  static constexpr uint32_t kWheelSwapPresetCount = 4;  // OFF, BOTH, UP, DOWN
  static constexpr uint32_t kDeadzonePresetCount = 6;   // 5%, 10%, 15%, 20%, 25%, XBOX
  static constexpr uint32_t kRumblePresetCount = 5;     // OFF, 25%, 50%, 75%, 100%

  static KbmInput& Instance();

  void SetInputSystem(rex::hid::IInputSystem* input);
  void LoadSettings(const std::filesystem::path& user_root);
  void SaveSettings();
  void ResetBindingsToDefaults();
  void Shutdown();

  // Context notifications from guest hooks (lock-free atomics).
  void NotifyGameplayTick(GameplayContext ctx);
  void NotifyMenuActive();
  void NotifyKttcMenuOpen(bool open);
  bool IsKttcMenuOpenNow() const;
  // Returns -1 (Left), +1 (Right), or 0 (none) with initial delay + repeat for KTTC.
  int32_t PollKttcArrowLR(bool active, bool& out_is_repeat);
  GameplayContext GetGameplayContext() const {
    return static_cast<GameplayContext>(gameplay_ctx_.load(std::memory_order_relaxed));
  }

  // Settings getters / setters (persist automatically).
  bool IsEnabled() const { return enabled_.load(std::memory_order_relaxed); }
  void SetEnabled(bool enabled);

  uint32_t GetMouseSensitivityIdx() const { return mouse_sens_idx_.load(std::memory_order_relaxed); }
  void SetMouseSensitivityIdx(uint32_t idx);

  uint32_t GetAimSensitivityIdx() const { return aim_sens_idx_.load(std::memory_order_relaxed); }
  void SetAimSensitivityIdx(uint32_t idx);

  uint32_t GetVehicleSensitivityIdx() const { return veh_sens_idx_.load(std::memory_order_relaxed); }
  void SetVehicleSensitivityIdx(uint32_t idx);

  bool IsInvertMouseY() const { return invert_mouse_y_.load(std::memory_order_relaxed); }
  void SetInvertMouseY(bool v);

  bool IsInvertMouseX() const { return invert_mouse_x_.load(std::memory_order_relaxed); }
  void SetInvertMouseX(bool v);

  bool IsAimToggle() const { return aim_toggle_.load(std::memory_order_relaxed); }
  void SetAimToggle(bool v);

  bool IsCrouchToggle() const { return crouch_toggle_.load(std::memory_order_relaxed); }
  void SetCrouchToggle(bool v);

  uint32_t GetMouseSmoothingPreset() const { return smoothing_preset_.load(std::memory_order_relaxed); }
  void SetMouseSmoothingPreset(uint32_t preset);

  bool IsMouseAimAcceleration() const {
    return mouse_aim_acceleration_.load(std::memory_order_relaxed);
  }
  void SetMouseAimAcceleration(bool v);

  bool IsCtrlAimAcceleration() const {
    return ctrl_aim_acceleration_.load(std::memory_order_relaxed);
  }
  void SetCtrlAimAcceleration(bool v);

  bool IsRawMouseInput() const { return raw_mouse_input_.load(std::memory_order_relaxed); }
  void SetRawMouseInput(bool v);

  // Controller sensitivity & inversion settings (persist automatically).
  uint32_t GetCtrlLookSensitivityIdx() const {
    return ctrl_look_sens_idx_.load(std::memory_order_relaxed);
  }
  void SetCtrlLookSensitivityIdx(uint32_t idx);

  uint32_t GetCtrlAimSensitivityIdx() const {
    return ctrl_aim_sens_idx_.load(std::memory_order_relaxed);
  }
  void SetCtrlAimSensitivityIdx(uint32_t idx);

  uint32_t GetCtrlVehicleSensitivityIdx() const {
    return ctrl_veh_sens_idx_.load(std::memory_order_relaxed);
  }
  void SetCtrlVehicleSensitivityIdx(uint32_t idx);

  bool IsCtrlInvertY() const { return ctrl_invert_y_.load(std::memory_order_relaxed); }
  void SetCtrlInvertY(bool v);

  bool IsCtrlInvertX() const { return ctrl_invert_x_.load(std::memory_order_relaxed); }
  void SetCtrlInvertX(bool v);

  bool IsCtrlAimToggle() const { return ctrl_aim_toggle_.load(std::memory_order_relaxed); }
  void SetCtrlAimToggle(bool v);

  bool IsCtrlCrouchToggle() const { return ctrl_crouch_toggle_.load(std::memory_order_relaxed); }
  void SetCtrlCrouchToggle(bool v);

  uint32_t GetCtrlDeadzonePreset() const {
    return ctrl_deadzone_preset_.load(std::memory_order_relaxed);
  }
  void SetCtrlDeadzonePreset(uint32_t preset);

  uint32_t GetCtrlRumblePreset() const {
    return ctrl_rumble_preset_.load(std::memory_order_relaxed);
  }
  void SetCtrlRumblePreset(uint32_t preset);
  float GetCtrlRumbleScale() const;

  uint32_t GetWheelSwapPreset() const {
    return wheel_swap_preset_.load(std::memory_order_relaxed);
  }
  void SetWheelSwapPreset(uint32_t preset);

  bool IsAutoCenterCamera() const {
    return auto_center_camera_.load(std::memory_order_relaxed);
  }
  void SetAutoCenterCamera(bool v);

  // Direct uncapped mouse look interface (consumed by camera hooks sub_8223F4B8/sub_8223F520/sub_8224FF60).
  // Returns true if non-zero (or active) direct mouse radians were pending.
  bool ConsumeDirectMouseLook(float& out_dyaw, float& out_dpitch);
  // Returns true if the mouse moved within the last ~500ms (used to pause auto-center while mousing).
  bool WasMouseMovedRecently() const;

  // Live controller aim-speed multipliers for sub_82395448 / sub_82227DF0 / vehicle camera.
  float GetControllerLookSpeedMult() const;
  float GetControllerAimSpeedMult() const;
  float GetControllerVehicleSpeedMult() const;
  float GetControllerActiveSpeedMult(uint32_t guest_mode) const;
  bool IsControllerRightStickActive() const {
    return ctrl_rstick_active_.load(std::memory_order_relaxed);
  }

  KbmBinding GetBinding(KbmAction action) const;
  void SetBinding(KbmAction action, KbmBinding binding);

  static const char* GetActionDisplayName(KbmAction action);
  static const char* GetActionDescription(KbmAction action);
  static std::string FormatBindingShort(KbmBinding binding);

  // Live in-game key rebinding state machine (driven from menu update hook).
  void StartKeyCapture(KbmAction action);
  void CancelKeyCapture();
  bool IsCapturingKey() const { return capture_action_.load(std::memory_order_relaxed) >= 0; }
  int32_t GetCapturingAction() const { return capture_action_.load(std::memory_order_relaxed); }
  // Polls for key/mouse press during capture. Returns true when capture completes or cancels.
  bool PollKeyCapture(bool& out_assigned);

  // Called from XamInputGetState (from_gameplay=false) and XInputGetState (from_gameplay=true).
  // Merges KB&M state into the guest XINPUT_STATE at state_ea for user 0.
  void ApplyToGuestPad(uint8_t* guest_base, uint32_t user, uint32_t state_ea, bool from_gameplay);

  bool IsInMenuNow() const;
  bool IsHostSpaceDown() const;

 private:
  KbmInput();

  bool IsBindingDown(KbmBinding b) const;
  bool IsActionDown(KbmAction a) const;
  bool IsAnyKeyOrMouseDown() const;
  void UpdatePointerMode(bool in_menu);
  void SaveSettingsLocked();
  void ApplyRawMouseHint();

  rex::hid::IInputSystem* input_ = nullptr;
  std::filesystem::path settings_path_;
  mutable std::mutex mtx_;

  // Settings
  std::atomic<bool> enabled_{true};
  std::atomic<uint32_t> mouse_sens_idx_{9};      // displayed "10" (1.0x)
  std::atomic<uint32_t> aim_sens_idx_{7};        // displayed "8" (0.8x)
  std::atomic<uint32_t> veh_sens_idx_{9};        // displayed "10" (1.0x)
  std::atomic<bool> invert_mouse_y_{false};
  std::atomic<bool> invert_mouse_x_{false};
  std::atomic<bool> aim_toggle_{false};
  std::atomic<bool> crouch_toggle_{false};
  std::atomic<uint32_t> smoothing_preset_{0};    // 0=OFF, 1=LOW, 2=MEDIUM
  std::atomic<bool> mouse_aim_acceleration_{false}; // false=OFF (1:1 linear), true=ON (speed ramp)
  std::atomic<bool> ctrl_aim_acceleration_{false};  // false=OFF (1:1 linear), true=ON (vanilla Xbox curve)
  std::atomic<bool> raw_mouse_input_{true};      // true=ON (bypass Windows pointer speed/accel)
  std::atomic<uint32_t> ctrl_look_sens_idx_{9};  // displayed "10" (1.6x)
  std::atomic<uint32_t> ctrl_aim_sens_idx_{9};   // displayed "10" (1.0x relative)
  std::atomic<uint32_t> ctrl_veh_sens_idx_{9};   // displayed "10" (1.0x relative)
  std::atomic<bool> ctrl_invert_y_{false};
  std::atomic<bool> ctrl_invert_y_dirty_{false};
  std::atomic<bool> ctrl_invert_x_{false};
  std::atomic<bool> ctrl_aim_toggle_{false};
  std::atomic<bool> ctrl_crouch_toggle_{false};
  std::atomic<uint32_t> ctrl_deadzone_preset_{5}; // 0=5%,1=10%,2=15%,3=20%,4=25%,5=XBOX(default)
  std::atomic<uint32_t> ctrl_rumble_preset_{4};   // 0=OFF,1=25%,2=50%,3=75%,4=100%(default)
  std::atomic<uint32_t> wheel_swap_preset_{1};    // 0=OFF,1=BOTH(default),2=UP,3=DOWN
  std::atomic<bool> auto_center_camera_{true};    // true=vanilla auto-center, false=disabled
  std::atomic<bool> ctrl_aiming_{false};
  std::atomic<bool> ctrl_rstick_active_{false};
  std::array<KbmBinding, kActionCount> bindings_{};

  // Context tracking (steady_clock milliseconds)
  std::atomic<int64_t> last_gameplay_ms_{0};
  std::atomic<int64_t> last_menu_ms_{0};
  std::atomic<int64_t> last_kttc_open_ms_{0};
  std::atomic<int64_t> last_direct_mouse_consume_ms_{0};
  std::atomic<int64_t> last_mouse_move_ms_{0};
  std::atomic<uint8_t> gameplay_ctx_{static_cast<uint8_t>(GameplayContext::kOnFoot)};

  // Direct uncapped mouse look accumulator in radians (guarded by mtx_)
  float pending_mouse_yaw_ = 0.0f;
  float pending_mouse_pitch_ = 0.0f;
  float smooth_dx_ = 0.0f;
  float smooth_dy_ = 0.0f;

  // Capture / rebinding state
  std::atomic<int32_t> capture_action_{-1};
  bool capture_armed_ = false;
  int64_t menu_suppress_until_ms_ = 0;

  // Pointer mode & mouse look state (guarded by mtx_)
  rex::PointerMode last_pointer_mode_ = rex::PointerMode::kFree;
  bool discard_next_motion_ = false;
  int64_t last_mouse_poll_us_ = 0;
  float carry_dx_ = 0.0f;
  float carry_dy_ = 0.0f;
  int16_t cached_rx_ = 0;
  int16_t cached_ry_ = 0;

  // Edge / toggle states (guarded by mtx_)
  bool prev_aim_down_ = false;
  bool aim_toggled_on_ = false;
  bool prev_crouch_down_ = false;
  bool crouch_toggled_on_ = false;
  bool prev_ctrl_aim_down_ = false;
  bool ctrl_aim_toggled_on_ = false;
  bool prev_ctrl_crouch_down_ = false;
  bool ctrl_crouch_toggled_on_ = false;
  bool esc_lockout_until_release_ = false;
  bool prev_in_menu_ = true;
  bool prev_kttc_left_ = false;
  bool prev_kttc_right_ = false;
  int64_t kttc_lr_next_repeat_ms_ = 0;
  int64_t wheel_swap_until_ms_ = 0;
};

}  // namespace crackdown2
