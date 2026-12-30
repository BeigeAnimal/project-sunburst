// crackdown2 - In-game DISPLAY/GRAPHICS and CONTROLS / KB&M menu hooks
//
// Hooks Crackdown 2's localized string table, Options & Settings submenu, Display Options
// submenu (reused cleanly for Controls / KB&M submenus), Scaleform panel renderer, menu screen
// update loop, and world LOD distance evaluator using REX_HOOK_RAW without modifying sdk/ or
// guest data files:
//   - DISPLAY order:
//       MONITOR, MODE, RES, ASPECT, FOV, FPS, VSYNC, GAMMA, HUD OPACITY
//   - GRAPHICS order:
//       DRAW DIST, SHADOWS, SHADOW DIST, AO, ANISO, AA, SHARPNESS
//   - CONTROLS submenu:
//       CONTROLLER (native Xbox 360 layout screen 29)
//       KB&M -> KB&M SETTINGS (Crackdown 3 reference layout & sensitivities)
//            -> KEY BINDINGS (18 live-rebindable actions + RESET DEFAULTS)

#include "custom_agent/custom_agent_registry.h"
#include "generated/default/crackdown2_init.h"
#include "host_tuning.h"
#include "kbm_input.h"
#include "mouse_menu.h"
#include "renderer/d3d_device.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <numeric>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "cd2_log.h"
#include <rex/app/app.h>
#include <rex/kernel/heap.h>
#include <rex/kernel/title_runtime.h>
#include <rex/memory/endian.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>

namespace {

constexpr uint32_t kHashHudOpacity = 0x6E5F31CDu;      // "HUD OPACITY"
constexpr uint32_t kHashHudOpacityDesc = 0xAA677519u;  // HUD OPACITY description
constexpr uint32_t kHashGamma = 0xE11A9AD7u;           // "GAMMA"
constexpr uint32_t kHashGammaDesc = 0xA9030623u;       // GAMMA description

constexpr uint32_t kDisplayModeMagic = 0x44535030u;    // 'DSP0' tag on DISPLAY MODE MenuItem (+40)
constexpr uint32_t kMonitorMagic = 0x4D4F4E30u;        // 'MON0' tag on MONITOR MenuItem (+40)
constexpr uint32_t kResActionMagic = 0x52455330u;      // 'RES0' tag on RESOLUTION MenuItem (+40)
constexpr uint32_t kRefreshRateMagic = 0x52465230u;    // 'RFR0' tag on REFRESH RATE MenuItem (+40)
constexpr uint32_t kVsyncMagic = 0x56535930u;          // 'VSY0' tag on VSYNC MenuItem (+40)
constexpr uint32_t kAspectRatioMagic = 0x41535030u;    // 'ASP0' tag on ASPECT RATIO MenuItem (+40)
constexpr uint32_t kFovMagic = 0x464F5630u;            // 'FOV0' tag on FOV MenuItem (+40)
constexpr uint32_t kAntiAliasingMagic = 0x41414D30u;   // 'AAM0' tag on ANTI-ALIASING MenuItem (+40)
constexpr uint32_t kSharpnessMagic = 0x53485230u;      // 'SHR0' tag on SHARPNESS MenuItem (+40)
constexpr uint32_t kRenderDistMagic = 0x52445330u;     // 'RDS0' tag on DRAW DIST MenuItem (+40)
constexpr uint32_t kShadowResMagic = 0x53484430u;      // 'SHD0' tag on SHADOWS MenuItem (+40)
constexpr uint32_t kShadowDistMagic = 0x53484431u;     // 'SHD1' tag on SHADOW DIST MenuItem (+40)
constexpr uint32_t kAnisoMagic = 0x414E4930u;          // 'ANI0' tag on ANISOTROPIC MenuItem (+40)
constexpr uint32_t kAoMagic = 0x414F4D30u;             // 'AOM0' tag on AMBIENT OCCLUSION MenuItem (+40)

// Controls / Controller / KB&M menu item tags (+40, with +36 == 3 so native code stays on Screen 28).
constexpr uint32_t kCtrlOpenSettingsMagic = 0x43544C30u; // 'CTL0' open CONTROLLER SETTINGS sub-page
constexpr uint32_t kCtrlLookSensMagic = 0x43544C31u;     // 'CTL1' CONTROLLER LOOK SENS (1..20)
constexpr uint32_t kCtrlAimSensMagic = 0x43544C32u;      // 'CTL2' CONTROLLER AIM SENS (1..20)
constexpr uint32_t kCtrlVehSensMagic = 0x43544C33u;      // 'CTL3' CONTROLLER VEHICLE SENS (1..20)
constexpr uint32_t kCtrlInvertYMagic = 0x43544C34u;      // 'CTL4' CONTROLLER INVERT Y (OFF/ON)
constexpr uint32_t kCtrlAimAccelMagic = 0x43544C35u;     // 'CTL5' CONTROLLER AIM ACCEL (OFF/ON)
constexpr uint32_t kCtrlInvertXMagic = 0x43544C36u;      // 'CTL6' CONTROLLER INVERT X (OFF/ON)
constexpr uint32_t kCtrlAimModeMagic = 0x43544C37u;      // 'CTL7' CONTROLLER AIM MODE (HOLD/TOGGLE)
constexpr uint32_t kCtrlCrouchModeMagic = 0x43544C38u;   // 'CTL8' CONTROLLER CROUCH MODE (HOLD/TOGGLE)
constexpr uint32_t kCtrlDeadzoneMagic = 0x43544C39u;     // 'CTL9' CONTROLLER DEADZONE (5%..25%, XBOX)
constexpr uint32_t kCtrlRumbleMagic = 0x43544C41u;       // 'CTLA' CONTROLLER RUMBLE (OFF..100%)
constexpr uint32_t kAutoCenterMagic = 0x43544C42u;       // 'CTLB' AUTO-CENTER CAMERA (OFF/ON)
constexpr uint32_t kKbmWheelSwapMagic = 0x4B424D45u;     // 'KBME' WHEEL SWAP (OFF/BOTH/UP/DOWN)
constexpr uint32_t kKbmOpenSettingsMagic = 0x4B424D30u;  // 'KBM0' open KB&M SETTINGS sub-page
constexpr uint32_t kKbmEnabledMagic = 0x4B424D31u;       // 'KBM1' KB&M INPUT ON/OFF
constexpr uint32_t kKbmMouseSensMagic = 0x4B424D32u;     // 'KBM2' MOUSE SENSITIVITY (1..20)
constexpr uint32_t kKbmAimSensMagic = 0x4B424D33u;       // 'KBM3' AIM SENSITIVITY (1..20)
constexpr uint32_t kKbmVehSensMagic = 0x4B424D34u;       // 'KBM4' VEHICLE SENSITIVITY (1..20)
constexpr uint32_t kKbmInvertYMagic = 0x4B424D35u;       // 'KBM5' INVERT MOUSE Y
constexpr uint32_t kKbmInvertXMagic = 0x4B424D36u;       // 'KBM6' INVERT MOUSE X
constexpr uint32_t kKbmAimModeMagic = 0x4B424D37u;       // 'KBM7' AIM MODE (HOLD/TOGGLE)
constexpr uint32_t kKbmCrouchModeMagic = 0x4B424D38u;    // 'KBM8' CROUCH MODE (HOLD/TOGGLE)
constexpr uint32_t kKbmSmoothMagic = 0x4B424D39u;        // 'KBM9' MOUSE SMOOTHING (OFF/LOW/MED)
constexpr uint32_t kKbmOpenBindingsMagic = 0x4B424D41u;  // 'KBMA' open KEY BINDINGS sub-page
constexpr uint32_t kKbmResetBindsMagic = 0x4B424D42u;    // 'KBMB' RESET DEFAULTS
constexpr uint32_t kMouseAimAccelMagic = 0x4B424D43u;    // 'KBMC' MOUSE AIM ACCELERATION (OFF/ON)
constexpr uint32_t kKbmRawMouseMagic = 0x4B424D44u;      // 'KBMD' RAW MOUSE INPUT (OFF/ON)
constexpr uint32_t kKbmBindMagicBase = 0x4B424E00u;      // 'KBN\0' + action index (0..17)
constexpr uint32_t kCustomAgentsDownloadMagic = 0x47414D30u; // 'GAM0' CUSTOM AGENTS (OFF/ON)

constexpr uint32_t kGuestLodScaleAddr = 0x8309CF18u;     // float g_LodDistanceScale (1.0f = vanilla)
constexpr uint32_t kGuestAspectRatioAddr = 0x830A3124u;  // float g_AspectRatio (16/9 = vanilla)
constexpr uint32_t kShadowMgrPtrAddr = 0x8380127Cu;      // shadow manager singleton ptr

enum class Screen28Mode : uint32_t {
  kDisplay = 0,
  kControlsRoot = 1,
  kKbmSettings = 2,
  kKbmBindings = 3,
  kControllerSettings = 4,
  kGraphics = 5,
  kGame = 6,
};

Screen28Mode g_screen28_mode = Screen28Mode::kDisplay;
uint32_t g_options_screen_id = 23u;  // Screen 23 = OPTIONS AND SETTINGS (sub_828B66D8)
uint32_t g_opt_display_item = 0;
uint32_t g_opt_graphics_item = 0;
uint32_t g_opt_controls_item = 0;
uint32_t g_opt_game_item = 0;
uint32_t g_display_sel = 0;
uint32_t g_graphics_sel = 0;
uint32_t g_game_sel = 0;
uint32_t g_controls_root_sel = 0;
uint32_t g_ctrl_settings_sel = 0;
uint32_t g_kbm_settings_sel = 0;
uint32_t g_kbm_bindings_sel = 0;

inline uint8_t* GuestAt(uint32_t addr) {
  auto* rt = REX_RUNTIME();
  if (!addr || !rt) return nullptr;
  const auto& mem = rt->GetMembase();
  return mem.GetBase() ? mem.TranslateVirtual(addr) : nullptr;
}

inline uint32_t Load32(uint32_t addr) {
  const uint8_t* p = GuestAt(addr);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

inline void Store32(uint32_t addr, uint32_t v) {
  if (uint8_t* p = GuestAt(addr)) rex::memory::store_and_swap<uint32_t>(p, v);
}

inline uint8_t Load8(uint32_t addr) {
  const uint8_t* p = GuestAt(addr);
  return p ? *p : 0u;
}

inline void Store8(uint32_t addr, uint8_t v) {
  if (uint8_t* p = GuestAt(addr)) *p = v;
}

inline float LoadFloat(uint32_t addr) {
  const uint32_t bits = Load32(addr);
  float f = 0.0f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

inline void StoreFloat(uint32_t addr, float f) {
  uint32_t bits = 0;
  std::memcpy(&bits, &f, sizeof(bits));
  Store32(addr, bits);
}

constexpr uint32_t kBindSlotMaxChars = 48u;  // 96 bytes per mutable UTF-16BE keybind label

void WriteUtf16BEInPlace(uint32_t guest_addr, uint32_t max_chars, std::string_view ascii) {
  uint8_t* dst = GuestAt(guest_addr);
  if (!dst || max_chars == 0) return;
  const size_t n = std::min(ascii.size(), static_cast<size_t>(max_chars - 1u));
  for (size_t i = 0; i < n; ++i) {
    dst[i * 2 + 0] = 0;
    dst[i * 2 + 1] = static_cast<uint8_t>(ascii[i]);
  }
  dst[n * 2 + 0] = 0;
  dst[n * 2 + 1] = 0;
}

constexpr const char* kShortActionLabels[crackdown2::KbmInput::kActionCount] = {
    "FORWARD",     // kMoveForward
    "BACK",        // kMoveBack
    "LEFT",        // kMoveLeft
    "RIGHT",       // kMoveRight
    "FIRE",        // kFire
    "AIM/LOCK",    // kAimLockOn
    "JUMP",        // kJump
    "MELEE/PICK",  // kMeleePickup
    "GRENADE",     // kGrenade
    "RELOAD",      // kReload
    "USE/VEH",     // kInteractVehicle
    "SWAP WPN",    // kSwapWeapon
    "CROUCH",      // kCrouch
    "ZOOM/BOOST",  // kZoomBoost
    "ORB PING",    // kOrbPing
    "CANCEL RACE", // kCancelRace
    "PROGRESS",    // kMapHeli
    "PAUSE",       // kPause
};

struct GuestUiStrings {
  bool ready = false;
  uint32_t empty_str = 0;
  uint32_t display_options_title = 0;
  uint32_t graphics_label = 0;
  uint32_t graphics_desc = 0;
  uint32_t graphics_title = 0;
  uint32_t game_label = 0;
  uint32_t game_desc = 0;
  uint32_t game_title = 0;
  uint32_t custom_agents_labels[2]{};
  uint32_t custom_agents_desc = 0;
  uint32_t display_mode_labels[3]{};
  uint32_t display_mode_desc = 0;
  uint32_t monitor_labels[crackdown2::renderer::NativeD3DDevice::kMaxMonitorPresets]{};
  uint32_t monitor_desc = 0;
  uint32_t res_labels[crackdown2::renderer::NativeD3DDevice::kResolutionPresetCount]{};
  uint32_t res_desc = 0;
  uint32_t refresh_labels[crackdown2::renderer::NativeD3DDevice::kRefreshRatePresetCount]{};
  uint32_t refresh_desc = 0;
  uint32_t vsync_labels[crackdown2::renderer::NativeD3DDevice::kVsyncPresetCount]{};
  uint32_t vsync_desc = 0;
  uint32_t aspect_labels[6]{};
  uint32_t aspect_desc = 0;
  uint32_t fov_labels[crackdown2::renderer::NativeD3DDevice::kFovPresetCount]{};
  uint32_t fov_desc = 0;
  uint32_t aa_labels[6]{};
  uint32_t aa_desc = 0;
  uint32_t sharp_labels[crackdown2::renderer::NativeD3DDevice::kSharpnessPresetCount]{};
  uint32_t sharp_desc = 0;
  uint32_t dist_labels[5]{};
  uint32_t dist_desc = 0;
  uint32_t shadow_labels[5]{};
  uint32_t shadow_desc = 0;
  uint32_t shadow_dist_labels[crackdown2::renderer::NativeD3DDevice::kShadowDistPresetCount]{};
  uint32_t shadow_dist_desc = 0;
  uint32_t aniso_labels[5]{};
  uint32_t aniso_desc = 0;
  uint32_t ao_labels[4]{};
  uint32_t ao_desc = 0;

  // Controls / Controller / KB&M submenu strings
  uint32_t controls_title = 0;
  uint32_t controller_label = 0;
  uint32_t controller_desc = 0;
  uint32_t kbm_label = 0;
  uint32_t kbm_desc = 0;

  uint32_t ctrl_settings_title = 0;
  uint32_t ctrl_look_sens_labels[crackdown2::KbmInput::kSensitivitySteps]{};
  uint32_t ctrl_look_sens_desc = 0;
  uint32_t ctrl_aim_sens_desc = 0;
  uint32_t ctrl_veh_sens_desc = 0;
  uint32_t ctrl_invert_y_desc = 0;
  uint32_t ctrl_invert_x_desc = 0;
  uint32_t ctrl_aim_mode_desc = 0;
  uint32_t ctrl_crouch_mode_desc = 0;
  uint32_t ctrl_deadzone_labels[crackdown2::KbmInput::kDeadzonePresetCount]{};
  uint32_t ctrl_deadzone_desc = 0;
  uint32_t ctrl_rumble_labels[crackdown2::KbmInput::kRumblePresetCount]{};
  uint32_t ctrl_rumble_desc = 0;
  uint32_t auto_center_labels[2]{};
  uint32_t auto_center_desc = 0;
  uint32_t ctrl_layout_label = 0;
  uint32_t ctrl_layout_desc = 0;

  uint32_t kbm_settings_title = 0;
  uint32_t kbm_enabled_labels[2]{};
  uint32_t kbm_enabled_desc = 0;
  uint32_t kbm_mouse_sens_labels[crackdown2::KbmInput::kSensitivitySteps]{};
  uint32_t kbm_mouse_sens_desc = 0;
  uint32_t kbm_aim_sens_labels[crackdown2::KbmInput::kSensitivitySteps]{};
  uint32_t kbm_aim_sens_desc = 0;
  uint32_t kbm_veh_sens_labels[crackdown2::KbmInput::kSensitivitySteps]{};
  uint32_t kbm_veh_sens_desc = 0;
  uint32_t kbm_invert_y_labels[2]{};
  uint32_t kbm_invert_y_desc = 0;
  uint32_t kbm_invert_x_labels[2]{};
  uint32_t kbm_invert_x_desc = 0;
  uint32_t kbm_aim_mode_labels[2]{};
  uint32_t kbm_aim_mode_desc = 0;
  uint32_t kbm_crouch_mode_labels[2]{};
  uint32_t kbm_crouch_mode_desc = 0;
  uint32_t kbm_smooth_labels[crackdown2::KbmInput::kSmoothingPresetCount]{};
  uint32_t kbm_smooth_desc = 0;
  uint32_t aim_accel_labels[2]{};
  uint32_t mouse_aim_accel_desc = 0;
  uint32_t ctrl_aim_accel_desc = 0;
  uint32_t kbm_raw_mouse_labels[2]{};
  uint32_t kbm_raw_mouse_desc = 0;
  uint32_t kbm_wheel_swap_labels[crackdown2::KbmInput::kWheelSwapPresetCount]{};
  uint32_t kbm_wheel_swap_desc = 0;
  uint32_t kbm_bindings_label = 0;
  uint32_t kbm_bindings_desc = 0;

  uint32_t kbm_bindings_title = 0;
  uint32_t kbm_bind_labels[crackdown2::KbmInput::kActionCount]{};
  uint32_t kbm_bind_descs[crackdown2::KbmInput::kActionCount]{};
  uint32_t kbm_capture_desc = 0;
  uint32_t kbm_reset_label = 0;
  uint32_t kbm_reset_desc = 0;

  // Pause Menu Save & Close strings (plus KTTC / quit-only Close strings)
  uint32_t save_close_label = 0;
  uint32_t save_close_desc = 0;
  uint32_t save_close_prompt = 0;
  uint32_t close_label = 0;
  uint32_t close_desc = 0;
  uint32_t close_prompt = 0;
  uint32_t save_close_yes = 0;
  uint32_t save_close_no = 0;
  uint32_t main_menu_exit_label = 0;
  uint32_t main_menu_exit_desc = 0;
};

GuestUiStrings& GetGuestUiStrings() {
  static std::mutex s_mtx;
  static GuestUiStrings s_strs;
  std::lock_guard<std::mutex> lock(s_mtx);
  if (s_strs.ready) return s_strs;

  auto* rt = REX_RUNTIME();
  if (!rt) return s_strs;

  constexpr uint32_t kBufBytes = 40960u;
  const uint32_t base_guest = rt->GetGuestHeap().SystemHeapAlloc(kBufBytes);
  if (!base_guest) return s_strs;

  uint32_t cursor = base_guest;
  auto AllocUtf16BE = [&](std::string_view ascii) -> uint32_t {
    const uint32_t start = cursor;
    const uint32_t need = static_cast<uint32_t>((ascii.size() + 1) * 2);
    if (cursor - base_guest + need > kBufBytes) return 0u;
    uint8_t* dst = rt->GetMembase().TranslateVirtual(start);
    if (!dst) return 0u;
    for (size_t i = 0; i < ascii.size(); ++i) {
      dst[i * 2 + 0] = 0;
      dst[i * 2 + 1] = static_cast<uint8_t>(ascii[i]);
    }
    dst[ascii.size() * 2 + 0] = 0;
    dst[ascii.size() * 2 + 1] = 0;
    cursor += (need + 3u) & ~3u;
    return start;
  };
  auto AllocMutableUtf16BE = [&](uint32_t max_chars) -> uint32_t {
    const uint32_t start = cursor;
    const uint32_t need = max_chars * 2u;
    if (cursor - base_guest + need > kBufBytes) return 0u;
    uint8_t* dst = rt->GetMembase().TranslateVirtual(start);
    if (!dst) return 0u;
    std::memset(dst, 0, need);
    cursor += (need + 3u) & ~3u;
    return start;
  };

  s_strs.empty_str = AllocUtf16BE("");
  s_strs.display_options_title = AllocUtf16BE("DISPLAY OPTIONS");
  s_strs.graphics_label = AllocUtf16BE("GRAPHICS");
  s_strs.graphics_desc = AllocUtf16BE("CHANGE ANTI-ALIASING, DRAW DISTANCE, SHADOWS, AND AO");
  s_strs.graphics_title = AllocUtf16BE("GRAPHICS OPTIONS");
  s_strs.game_label = AllocUtf16BE("GAME");
  s_strs.game_desc = AllocUtf16BE("GAMEPLAY AND CUSTOM AGENT SETTINGS");
  s_strs.game_title = AllocUtf16BE("GAME OPTIONS");
  s_strs.custom_agents_labels[0] = AllocUtf16BE("CUSTOM AGENTS: OFF");
  s_strs.custom_agents_labels[1] = AllocUtf16BE("CUSTOM AGENTS: ON");
  s_strs.custom_agents_desc = AllocUtf16BE("DOWNLOAD OTHER PLAYERS' CUSTOM AGENTS (LOCAL MATCHES STILL LOAD)");
  s_strs.display_mode_labels[0] = AllocUtf16BE("MODE: FULLSCREEN");
  s_strs.display_mode_labels[1] = AllocUtf16BE("MODE: BORDERLESS");
  s_strs.display_mode_labels[2] = AllocUtf16BE("MODE: WINDOWED");
  s_strs.display_mode_desc = AllocUtf16BE("CHANGE DISPLAY MODE");
  for (uint32_t i = 0; i < crackdown2::renderer::NativeD3DDevice::kMaxMonitorPresets; ++i) {
    s_strs.monitor_labels[i] = AllocMutableUtf16BE(kBindSlotMaxChars);
  }
  s_strs.monitor_desc = AllocUtf16BE("CHOOSE WHICH MONITOR DISPLAYS THE GAME");
  s_strs.res_labels[0] = AllocMutableUtf16BE(kBindSlotMaxChars);
  s_strs.res_labels[1] = AllocUtf16BE("RES: 480P");
  s_strs.res_labels[2] = AllocUtf16BE("RES: 720P");
  s_strs.res_labels[3] = AllocUtf16BE("RES: 1080P");
  s_strs.res_labels[4] = AllocUtf16BE("RES: 1440P");
  s_strs.res_labels[5] = AllocUtf16BE("RES: 4K");
  s_strs.res_desc = AllocUtf16BE("CHANGE INTERNAL RESOLUTION (AUTO MATCHES MONITOR)");
  s_strs.refresh_labels[0] = AllocMutableUtf16BE(kBindSlotMaxChars);
  s_strs.refresh_labels[1] = AllocUtf16BE("FPS: 30");
  s_strs.refresh_labels[2] = AllocUtf16BE("FPS: 60");
  s_strs.refresh_labels[3] = AllocUtf16BE("FPS: 90");
  s_strs.refresh_labels[4] = AllocUtf16BE("FPS: 120");
  s_strs.refresh_labels[5] = AllocUtf16BE("FPS: 144");
  s_strs.refresh_labels[6] = AllocUtf16BE("FPS: 165");
  s_strs.refresh_labels[7] = AllocUtf16BE("FPS: 240");
  s_strs.refresh_labels[8] = AllocUtf16BE("FPS: UNCAPPED");
  s_strs.refresh_desc = AllocUtf16BE("CHANGE REFRESH RATE (AUTO MATCHES MONITOR)");
  s_strs.vsync_labels[0] = AllocUtf16BE("VSYNC: OFF");
  s_strs.vsync_labels[1] = AllocUtf16BE("VSYNC: ON");
  s_strs.vsync_desc = AllocUtf16BE("SYNCHRONIZE FRAMES WITH DISPLAY REFRESH RATE");
  s_strs.aspect_labels[0] = AllocMutableUtf16BE(kBindSlotMaxChars);
  s_strs.aspect_labels[1] = AllocUtf16BE("ASPECT: 4:3");
  s_strs.aspect_labels[2] = AllocUtf16BE("ASPECT: 16:9");
  s_strs.aspect_labels[3] = AllocUtf16BE("ASPECT: 16:10");
  s_strs.aspect_labels[4] = AllocUtf16BE("ASPECT: 21:9");
  s_strs.aspect_labels[5] = AllocUtf16BE("ASPECT: 32:9");
  s_strs.aspect_desc = AllocUtf16BE("CHANGE ASPECT RATIO (AUTO MATCHES MONITOR)");
  s_strs.fov_labels[0] = AllocUtf16BE("FOV: 90%");
  s_strs.fov_labels[1] = AllocUtf16BE("FOV: 95%");
  s_strs.fov_labels[2] = AllocUtf16BE("FOV: 100%");
  s_strs.fov_labels[3] = AllocUtf16BE("FOV: 105%");
  s_strs.fov_labels[4] = AllocUtf16BE("FOV: 110%");
  s_strs.fov_labels[5] = AllocUtf16BE("FOV: 115%");
  s_strs.fov_labels[6] = AllocUtf16BE("FOV: 120%");
  s_strs.fov_labels[7] = AllocUtf16BE("FOV: 130%");
  s_strs.fov_desc = AllocUtf16BE("ADJUST CAMERA FIELD OF VIEW");
  s_strs.aa_labels[0] = AllocUtf16BE("AA: OFF");
  s_strs.aa_labels[1] = AllocUtf16BE("AA: FXAA");
  s_strs.aa_labels[2] = AllocUtf16BE("AA: SMAA");
  s_strs.aa_labels[3] = AllocUtf16BE("AA: DLAA");
  s_strs.aa_labels[4] = AllocUtf16BE("AA: FSRAA");
  s_strs.aa_labels[5] = AllocUtf16BE("AA: XESS AA");
  s_strs.aa_desc = AllocUtf16BE("CHANGE ANTI-ALIASING MODE");
  s_strs.sharp_labels[0] = AllocUtf16BE("SHARPNESS: OFF");
  s_strs.sharp_labels[1] = AllocUtf16BE("SHARPNESS: 20%");
  s_strs.sharp_labels[2] = AllocUtf16BE("SHARPNESS: 40%");
  s_strs.sharp_labels[3] = AllocUtf16BE("SHARPNESS: 60%");
  s_strs.sharp_labels[4] = AllocUtf16BE("SHARPNESS: 80%");
  s_strs.sharp_labels[5] = AllocUtf16BE("SHARPNESS: 100%");
  s_strs.sharp_desc = AllocUtf16BE("ADJUST IMAGE SHARPENING (FIDELITYFX RCAS)");
  s_strs.dist_labels[0] = AllocUtf16BE("DRAW DIST: 1X");
  s_strs.dist_labels[1] = AllocUtf16BE("DRAW DIST: 2X");
  s_strs.dist_labels[2] = AllocUtf16BE("DRAW DIST: 4X");
  s_strs.dist_labels[3] = AllocUtf16BE("DRAW DIST: 6X");
  s_strs.dist_labels[4] = AllocUtf16BE("DRAW DIST: 8X");
  s_strs.dist_desc = AllocUtf16BE("CHANGE LOD AND DRAW DISTANCE");
  s_strs.shadow_labels[0] = AllocUtf16BE("SHADOWS: DEFAULT");
  s_strs.shadow_labels[1] = AllocUtf16BE("SHADOWS: XBOX");
  s_strs.shadow_labels[2] = AllocUtf16BE("SHADOWS: 2X");
  s_strs.shadow_labels[3] = AllocUtf16BE("SHADOWS: 3X");
  s_strs.shadow_labels[4] = AllocUtf16BE("SHADOWS: 4X");
  s_strs.shadow_desc = AllocUtf16BE("CHANGE SHADOW MAP RESOLUTION");
  s_strs.shadow_dist_labels[0] = AllocUtf16BE("SHADOW DIST: AUTO");
  s_strs.shadow_dist_labels[1] = AllocUtf16BE("SHADOW DIST: 1X");
  s_strs.shadow_dist_labels[2] = AllocUtf16BE("SHADOW DIST: 1.5X");
  s_strs.shadow_dist_labels[3] = AllocUtf16BE("SHADOW DIST: 2X");
  s_strs.shadow_dist_labels[4] = AllocUtf16BE("SHADOW DIST: 3X");
  s_strs.shadow_dist_labels[5] = AllocUtf16BE("SHADOW DIST: 4X");
  s_strs.shadow_dist_desc = AllocUtf16BE("SUN SHADOW DISTANCE (AUTO MATCHES DRAW DIST)");
  s_strs.aniso_labels[0] = AllocUtf16BE("ANISO: XBOX");
  s_strs.aniso_labels[1] = AllocUtf16BE("ANISO: 2X");
  s_strs.aniso_labels[2] = AllocUtf16BE("ANISO: 4X");
  s_strs.aniso_labels[3] = AllocUtf16BE("ANISO: 8X");
  s_strs.aniso_labels[4] = AllocUtf16BE("ANISO: 16X");
  s_strs.aniso_desc = AllocUtf16BE("CHANGE ANISOTROPIC FILTERING");
  s_strs.ao_labels[0] = AllocUtf16BE("AO: OFF");
  s_strs.ao_labels[1] = AllocUtf16BE("AO: SSAO");
  s_strs.ao_labels[2] = AllocUtf16BE("AO: CACAO");
  s_strs.ao_labels[3] = AllocUtf16BE("AO: HBAO+");
  s_strs.ao_desc = AllocUtf16BE("CHANGE AMBIENT OCCLUSION");

  // Controls root submenu
  s_strs.controls_title = AllocUtf16BE("CONTROLS");
  s_strs.controller_label = AllocUtf16BE("CONTROLLER");
  s_strs.controller_desc = AllocUtf16BE("CONFIGURE CONTROLLER SENSITIVITY AND LAYOUT");
  s_strs.kbm_label = AllocUtf16BE("KB&M");
  s_strs.kbm_desc = AllocUtf16BE("CONFIGURE KEYBOARD AND MOUSE CONTROLS");

  // Controller settings submenu
  s_strs.ctrl_settings_title = AllocUtf16BE("CONTROLLER SETTINGS");
  char ctrl_buf[48];
  for (uint32_t i = 0; i < crackdown2::KbmInput::kSensitivitySteps; ++i) {
    std::snprintf(ctrl_buf, sizeof(ctrl_buf), "LOOK SENS: %u", i + 1u);
    s_strs.ctrl_look_sens_labels[i] = AllocUtf16BE(ctrl_buf);
  }
  s_strs.ctrl_look_sens_desc = AllocUtf16BE("ADJUST CONTROLLER CAMERA LOOK SENSITIVITY");
  s_strs.ctrl_aim_sens_desc = AllocUtf16BE("ADJUST CONTROLLER AIM AND LOCK-ON SENSITIVITY");
  s_strs.ctrl_veh_sens_desc = AllocUtf16BE("ADJUST CONTROLLER VEHICLE CAMERA SENSITIVITY");
  s_strs.ctrl_invert_y_desc = AllocUtf16BE("INVERT CONTROLLER VERTICAL LOOK (Y AXIS)");
  s_strs.ctrl_invert_x_desc = AllocUtf16BE("INVERT CONTROLLER HORIZONTAL LOOK (X AXIS)");
  s_strs.ctrl_aim_mode_desc = AllocUtf16BE("CHOOSE HOLD OR TOGGLE FOR CONTROLLER AIM");
  s_strs.ctrl_crouch_mode_desc = AllocUtf16BE("CHOOSE HOLD OR TOGGLE FOR CONTROLLER CROUCH");
  s_strs.ctrl_deadzone_labels[0] = AllocUtf16BE("DEADZONE: 5%");
  s_strs.ctrl_deadzone_labels[1] = AllocUtf16BE("DEADZONE: 10%");
  s_strs.ctrl_deadzone_labels[2] = AllocUtf16BE("DEADZONE: 15%");
  s_strs.ctrl_deadzone_labels[3] = AllocUtf16BE("DEADZONE: 20%");
  s_strs.ctrl_deadzone_labels[4] = AllocUtf16BE("DEADZONE: 25%");
  s_strs.ctrl_deadzone_labels[5] = AllocUtf16BE("DEADZONE: XBOX");
  s_strs.ctrl_deadzone_desc = AllocUtf16BE("ADJUST CONTROLLER STICK DEADZONE");
  s_strs.ctrl_rumble_labels[0] = AllocUtf16BE("RUMBLE: OFF");
  s_strs.ctrl_rumble_labels[1] = AllocUtf16BE("RUMBLE: 25%");
  s_strs.ctrl_rumble_labels[2] = AllocUtf16BE("RUMBLE: 50%");
  s_strs.ctrl_rumble_labels[3] = AllocUtf16BE("RUMBLE: 75%");
  s_strs.ctrl_rumble_labels[4] = AllocUtf16BE("RUMBLE: 100%");
  s_strs.ctrl_rumble_desc = AllocUtf16BE("ADJUST CONTROLLER VIBRATION STRENGTH");
  s_strs.auto_center_labels[0] = AllocUtf16BE("AUTO-CENTER: OFF");
  s_strs.auto_center_labels[1] = AllocUtf16BE("AUTO-CENTER: ON");
  s_strs.auto_center_desc = AllocUtf16BE("AUTOMATICALLY RE-CENTER CAMERA WHILE MOVING");
  s_strs.ctrl_layout_label = AllocUtf16BE("CONTROLLER LAYOUT");
  s_strs.ctrl_layout_desc = AllocUtf16BE("VIEW XBOX 360 CONTROLLER BUTTON LAYOUT");

  // KB&M settings submenu
  s_strs.kbm_settings_title = AllocUtf16BE("KB&M SETTINGS");
  s_strs.kbm_enabled_labels[0] = AllocUtf16BE("KB&M INPUT: OFF");
  s_strs.kbm_enabled_labels[1] = AllocUtf16BE("KB&M INPUT: ON");
  s_strs.kbm_enabled_desc = AllocUtf16BE("ENABLE OR DISABLE KEYBOARD AND MOUSE CONTROLS");

  char buf[48];
  for (uint32_t i = 0; i < crackdown2::KbmInput::kSensitivitySteps; ++i) {
    std::snprintf(buf, sizeof(buf), "MOUSE SENS: %u", i + 1u);
    s_strs.kbm_mouse_sens_labels[i] = AllocUtf16BE(buf);
    std::snprintf(buf, sizeof(buf), "AIM SENS: %u", i + 1u);
    s_strs.kbm_aim_sens_labels[i] = AllocUtf16BE(buf);
    std::snprintf(buf, sizeof(buf), "VEHICLE SENS: %u", i + 1u);
    s_strs.kbm_veh_sens_labels[i] = AllocUtf16BE(buf);
  }
  s_strs.kbm_mouse_sens_desc = AllocUtf16BE("ADJUST MOUSE LOOK SENSITIVITY");
  s_strs.kbm_aim_sens_desc = AllocUtf16BE("ADJUST AIM AND LOCK-ON MOUSE SENSITIVITY");
  s_strs.kbm_veh_sens_desc = AllocUtf16BE("ADJUST VEHICLE CAMERA MOUSE SENSITIVITY");

  s_strs.kbm_invert_y_labels[0] = AllocUtf16BE("INVERT Y: OFF");
  s_strs.kbm_invert_y_labels[1] = AllocUtf16BE("INVERT Y: ON");
  s_strs.kbm_invert_y_desc = AllocUtf16BE("INVERT MOUSE VERTICAL LOOK (Y AXIS)");
  s_strs.kbm_invert_x_labels[0] = AllocUtf16BE("INVERT X: OFF");
  s_strs.kbm_invert_x_labels[1] = AllocUtf16BE("INVERT X: ON");
  s_strs.kbm_invert_x_desc = AllocUtf16BE("INVERT MOUSE HORIZONTAL LOOK (X AXIS)");
  s_strs.kbm_aim_mode_labels[0] = AllocUtf16BE("AIM MODE: HOLD");
  s_strs.kbm_aim_mode_labels[1] = AllocUtf16BE("AIM MODE: TOGGLE");
  s_strs.kbm_aim_mode_desc = AllocUtf16BE("CHOOSE HOLD OR TOGGLE FOR AIM / LOCK-ON");
  s_strs.kbm_crouch_mode_labels[0] = AllocUtf16BE("CROUCH: HOLD");
  s_strs.kbm_crouch_mode_labels[1] = AllocUtf16BE("CROUCH: TOGGLE");
  s_strs.kbm_crouch_mode_desc = AllocUtf16BE("CHOOSE HOLD OR TOGGLE FOR CROUCH");
  s_strs.kbm_smooth_labels[0] = AllocUtf16BE("SMOOTHING: OFF");
  s_strs.kbm_smooth_labels[1] = AllocUtf16BE("SMOOTHING: LOW");
  s_strs.kbm_smooth_labels[2] = AllocUtf16BE("SMOOTHING: MEDIUM");
  s_strs.kbm_smooth_desc = AllocUtf16BE("SMOOTH RAW MOUSE CAMERA INPUT");
  s_strs.aim_accel_labels[0] = AllocUtf16BE("AIM ACCEL: OFF");
  s_strs.aim_accel_labels[1] = AllocUtf16BE("AIM ACCEL: ON");
  s_strs.mouse_aim_accel_desc = AllocUtf16BE("TOGGLE SPEED-BASED AIM ACCELERATION FOR MOUSE");
  s_strs.ctrl_aim_accel_desc = AllocUtf16BE("TOGGLE VANILLA XBOX AIM ACCELERATION FOR CONTROLLER");
  s_strs.kbm_raw_mouse_labels[0] = AllocUtf16BE("RAW MOUSE: OFF");
  s_strs.kbm_raw_mouse_labels[1] = AllocUtf16BE("RAW MOUSE: ON");
  s_strs.kbm_raw_mouse_desc = AllocUtf16BE("BYPASS WINDOWS POINTER SPEED AND MOUSE ACCELERATION");
  s_strs.kbm_wheel_swap_labels[0] = AllocUtf16BE("WHEEL SWAP: OFF");
  s_strs.kbm_wheel_swap_labels[1] = AllocUtf16BE("WHEEL SWAP: BOTH");
  s_strs.kbm_wheel_swap_labels[2] = AllocUtf16BE("WHEEL SWAP: UP");
  s_strs.kbm_wheel_swap_labels[3] = AllocUtf16BE("WHEEL SWAP: DOWN");
  s_strs.kbm_wheel_swap_desc = AllocUtf16BE("TOGGLE OR RESTRICT MOUSE WHEEL WEAPON SWAP");
  s_strs.kbm_bindings_label = AllocUtf16BE("KEY BINDINGS");
  s_strs.kbm_bindings_desc = AllocUtf16BE("REMAP KEYBOARD AND MOUSE CONTROLS");

  // KB&M key bindings submenu
  s_strs.kbm_bindings_title = AllocUtf16BE("KEY BINDINGS");
  for (uint32_t i = 0; i < crackdown2::KbmInput::kActionCount; ++i) {
    s_strs.kbm_bind_labels[i] = AllocMutableUtf16BE(kBindSlotMaxChars);
    s_strs.kbm_bind_descs[i] = AllocUtf16BE(
        crackdown2::KbmInput::GetActionDescription(static_cast<crackdown2::KbmAction>(i)));
  }
  s_strs.kbm_capture_desc = AllocUtf16BE("PRESS ANY KEY OR MOUSE BUTTON (ESC TO CANCEL)");
  s_strs.kbm_reset_label = AllocUtf16BE("RESET DEFAULTS");
  s_strs.kbm_reset_desc = AllocUtf16BE("RESTORE DEFAULT KEY BINDINGS");

  s_strs.save_close_label = AllocUtf16BE("SAVE AND CLOSE");
  s_strs.save_close_desc = AllocUtf16BE("SAVES AND CLOSES THE GAME TO DESKTOP");
  s_strs.save_close_prompt = AllocUtf16BE("SAVE PROGRESS AND CLOSE THE GAME?");
  s_strs.close_label = AllocUtf16BE("CLOSE");
  s_strs.close_desc = AllocUtf16BE("CLOSES THE GAME TO DESKTOP");
  s_strs.close_prompt = AllocUtf16BE("CLOSE THE GAME?");
  s_strs.save_close_yes = AllocUtf16BE("YES");
  s_strs.save_close_no = AllocUtf16BE("NO");
  s_strs.main_menu_exit_label = AllocUtf16BE("EXIT");
  s_strs.main_menu_exit_desc = AllocUtf16BE("CLOSE THE GAME TO DESKTOP");

  s_strs.ready = true;
  return s_strs;
}

void RefreshDisplayAutoLabels() {
  const auto& s = GetGuestUiStrings();
  if (!s.ready) return;
  auto& dev = crackdown2::renderer::NativeD3DDevice::Instance();
  auto& backend = crackdown2::renderer::D3D12Backend::Instance();
  const uint32_t mon_count = dev.GetMonitorCount();
  for (uint32_t i = 0; i < crackdown2::renderer::NativeD3DDevice::kMaxMonitorPresets; ++i) {
    if (!s.monitor_labels[i]) continue;
    if (i < mon_count) {
      WriteUtf16BEInPlace(s.monitor_labels[i], kBindSlotMaxChars, dev.GetMonitorPresetLabel(i));
    } else {
      char buf[32];
      std::snprintf(buf, sizeof(buf), "MONITOR: %u", i + 1u);
      WriteUtf16BEInPlace(s.monitor_labels[i], kBindSlotMaxChars, buf);
    }
  }
  uint32_t mw = 1280u, mh = 720u, mhz = 60u;
  backend.GetTargetMonitorMode(mw, mh, mhz);
  if (s.res_labels[0]) {
    char buf[48];
    if (mh == 2160u) {
      std::snprintf(buf, sizeof(buf), "RES: AUTO (4K)");
    } else {
      std::snprintf(buf, sizeof(buf), "RES: AUTO (%uP)", mh);
    }
    WriteUtf16BEInPlace(s.res_labels[0], kBindSlotMaxChars, buf);
  }
  if (s.refresh_labels[0]) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "FPS: AUTO (%uHZ)", mhz);
    WriteUtf16BEInPlace(s.refresh_labels[0], kBindSlotMaxChars, buf);
  }
  if (s.aspect_labels[0]) {
    uint32_t rw = mw, rh = mh;
    if (rw == 0u || rh == 0u) {
      rw = backend.width();
      rh = backend.height();
    }
    const char* ratio_label = nullptr;
    if (rw > 0u && rh > 0u) {
      const float r = static_cast<float>(rw) / static_cast<float>(rh);
      if (std::fabs(r - (4.0f / 3.0f)) < 0.03f) {
        ratio_label = "4:3";
      } else if (std::fabs(r - (5.0f / 4.0f)) < 0.03f) {
        ratio_label = "5:4";
      } else if (std::fabs(r - (3.0f / 2.0f)) < 0.03f) {
        ratio_label = "3:2";
      } else if (std::fabs(r - (16.0f / 10.0f)) < 0.03f) {
        ratio_label = "16:10";
      } else if (std::fabs(r - (16.0f / 9.0f)) < 0.03f) {
        ratio_label = "16:9";
      } else if (std::fabs(r - (21.0f / 9.0f)) < 0.08f) {
        ratio_label = "21:9";
      } else if (std::fabs(r - (32.0f / 9.0f)) < 0.08f) {
        ratio_label = "32:9";
      }
    }
    char buf[48];
    if (ratio_label) {
      std::snprintf(buf, sizeof(buf), "ASPECT: AUTO (%s)", ratio_label);
    } else if (rw > 0u && rh > 0u) {
      const uint32_t g = std::gcd(rw, rh);
      const uint32_t aw = rw / g;
      const uint32_t ah = rh / g;
      if (aw <= 64u && ah <= 64u) {
        std::snprintf(buf, sizeof(buf), "ASPECT: AUTO (%u:%u)", aw, ah);
      } else {
        std::snprintf(buf, sizeof(buf), "ASPECT: AUTO (%.2f:1)",
                      static_cast<float>(rw) / static_cast<float>(rh));
      }
    } else {
      std::snprintf(buf, sizeof(buf), "ASPECT: AUTO (16:9)");
    }
    WriteUtf16BEInPlace(s.aspect_labels[0], kBindSlotMaxChars, buf);
  }
}

void UpdateLiveAutoOptionLabelsInPanel(PPCContext& ctx, uint8_t* base, uint32_t panel,
                                       uint32_t selected_mon_item) {
  const auto& s = GetGuestUiStrings();
  if (!s.ready || !panel) return;
  const uint32_t items_begin = Load32(panel + 44u);
  const uint32_t items_end = Load32(panel + 48u);
  if (!items_begin || items_end <= items_begin) return;
  const uint32_t count = (items_end - items_begin) >> 2;
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_r5 = ctx.r5.u64;
  const uint64_t saved_r6 = ctx.r6.u64;
  const uint64_t saved_lr = ctx.lr;

  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t it = Load32(items_begin + i * 4u);
    if (!it) continue;
    const uint32_t tag = Load32(it + 40u);
    if (tag == kResActionMagic && s.res_labels[0]) {
      ctx.r3.u64 = it;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = s.res_labels[0];
      ctx.r6.u64 = 0u;
      sub_821E9E70(ctx, base);
    } else if (tag == kRefreshRateMagic && s.refresh_labels[0]) {
      ctx.r3.u64 = it;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = s.refresh_labels[0];
      ctx.r6.u64 = 0u;
      sub_821E9E70(ctx, base);
    } else if (tag == kAspectRatioMagic && s.aspect_labels[0]) {
      ctx.r3.u64 = it;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = s.aspect_labels[0];
      ctx.r6.u64 = 0u;
      sub_821E9E70(ctx, base);
    }
  }

  if (selected_mon_item) {
    crackdown2::renderer::MonitorInfo info{};
    const uint32_t mon_idx = crackdown2::renderer::NativeD3DDevice::Instance().GetMonitorPreset();
    if (crackdown2::renderer::D3D12Backend::Instance().GetMonitorInfo(mon_idx, info)) {
      char desc[64];
      std::snprintf(desc, sizeof(desc), "DISPLAY %u%s: %uX%u @ %uHZ", mon_idx + 1u,
                    info.is_primary ? " (PRIMARY)" : "", info.width, info.height, info.refresh_hz);
      WriteUtf16BEInPlace(selected_mon_item + 180u, 64u, desc);
      ctx.r3.u64 = selected_mon_item + 180u;
      sub_828B0368(ctx, base);
    }
  }

  ctx.r3.u64 = saved_r3;
  ctx.r4.u64 = saved_r4;
  ctx.r5.u64 = saved_r5;
  ctx.r6.u64 = saved_r6;
  ctx.lr = saved_lr;
}

void RefreshKbmBindingLabels() {
  const auto& s = GetGuestUiStrings();
  if (!s.ready) return;
  auto& kbm = crackdown2::KbmInput::Instance();
  const int32_t capturing = kbm.GetCapturingAction();
  for (uint32_t i = 0; i < crackdown2::KbmInput::kActionCount; ++i) {
    if (!s.kbm_bind_labels[i]) continue;
    if (capturing == static_cast<int32_t>(i)) {
      WriteUtf16BEInPlace(s.kbm_bind_labels[i], kBindSlotMaxChars, "PRESS KEY...");
    } else {
      const auto bind = kbm.GetBinding(static_cast<crackdown2::KbmAction>(i));
      const std::string text =
          std::string(kShortActionLabels[i]) + ": " + crackdown2::KbmInput::FormatBindingShort(bind);
      WriteUtf16BEInPlace(s.kbm_bind_labels[i], kBindSlotMaxChars, text);
    }
  }
}

uint32_t LookupLocalizedString(PPCContext& ctx, uint8_t* base, uint32_t hash) {
  sub_8264E5A8(ctx, base);
  ctx.r4.u64 = hash;
  sub_8264E728(ctx, base);
  return ctx.r3.u32;
}

uint32_t CreateCustomMultiOptionItem(PPCContext& ctx, uint8_t* base, uint32_t panel,
                                     const uint32_t* labels, uint32_t label_count,
                                     uint32_t initial_idx, uint32_t desc_str, uint32_t magic) {
  ctx.r3.u64 = panel;
  sub_828F3260(ctx, base);
  const uint32_t item = ctx.r3.u32;
  if (!item) return 0u;

  for (uint32_t i = 0; i < label_count; ++i) {
    ctx.r3.u64 = item;
    ctx.r4.u64 = 0;
    ctx.r5.u64 = labels[i];
    sub_828F3400(ctx, base);
  }

  Store32(item + 12u, initial_idx);

  // Set bottom description banner (item + 180, max 64 UTF-16BE chars).
  Store8(item + 178u, desc_str ? 1u : 0u);
  Store8(item + 179u, 1u);
  ctx.r3.u64 = item + 180u;
  ctx.r4.u64 = 64u;
  ctx.r5.u64 = desc_str ? desc_str : GetGuestUiStrings().empty_str;
  sub_821D2DD0(ctx, base);

  // Type 3 = stay on current menu (no screen transition); tag +40 with magic.
  Store32(item + 36u, 3u);
  Store32(item + 40u, magic);
  return item;
}

uint32_t CreateActionItem(PPCContext& ctx, uint8_t* base, uint32_t panel, uint32_t label_str,
                          uint32_t desc_str, uint32_t action_type, uint32_t action_arg,
                          bool use_col0 = false) {
  ctx.r3.u64 = panel;
  sub_828F3260(ctx, base);
  const uint32_t item = ctx.r3.u32;
  if (!item) return 0u;

  // Pause menu tabs (e.g. Tab 4 SYSTEM) render column 0 (r4); Options screens (23/28) render column 1 (r5).
  ctx.r3.u64 = item;
  ctx.r4.u64 = use_col0 ? label_str : 0u;
  ctx.r5.u64 = use_col0 ? 0u : label_str;
  sub_828F3400(ctx, base);

  Store8(item + 178u, desc_str ? 1u : 0u);
  Store8(item + 179u, 1u);
  ctx.r3.u64 = item + 180u;
  ctx.r4.u64 = 64u;
  ctx.r5.u64 = desc_str ? desc_str : GetGuestUiStrings().empty_str;
  sub_821D2DD0(ctx, base);

  Store32(item + 36u, action_type);
  Store32(item + 40u, action_arg);
  return item;
}

uint32_t GetScreen28Title(Screen28Mode mode) {
  const auto& s = GetGuestUiStrings();
  switch (mode) {
    case Screen28Mode::kGraphics: return s.graphics_title;
    case Screen28Mode::kGame: return s.game_title;
    case Screen28Mode::kControlsRoot: return s.controls_title;
    case Screen28Mode::kControllerSettings: return s.ctrl_settings_title;
    case Screen28Mode::kKbmSettings: return s.kbm_settings_title;
    case Screen28Mode::kKbmBindings: return s.kbm_bindings_title;
    case Screen28Mode::kDisplay:
    default: return s.display_options_title;
  }
}

uint32_t GetSavedSelectionForMode(Screen28Mode mode) {
  switch (mode) {
    case Screen28Mode::kGraphics: return g_graphics_sel;
    case Screen28Mode::kGame: return g_game_sel;
    case Screen28Mode::kControlsRoot: return g_controls_root_sel;
    case Screen28Mode::kControllerSettings: return g_ctrl_settings_sel;
    case Screen28Mode::kKbmSettings: return g_kbm_settings_sel;
    case Screen28Mode::kKbmBindings: return g_kbm_bindings_sel;
    case Screen28Mode::kDisplay:
    default: return g_display_sel;
  }
}

void SaveSelectionForMode(Screen28Mode mode, uint32_t sel) {
  switch (mode) {
    case Screen28Mode::kGraphics: g_graphics_sel = sel; break;
    case Screen28Mode::kGame: g_game_sel = sel; break;
    case Screen28Mode::kControlsRoot: g_controls_root_sel = sel; break;
    case Screen28Mode::kControllerSettings: g_ctrl_settings_sel = sel; break;
    case Screen28Mode::kKbmSettings: g_kbm_settings_sel = sel; break;
    case Screen28Mode::kKbmBindings: g_kbm_bindings_sel = sel; break;
    case Screen28Mode::kDisplay:
    default: g_display_sel = sel; break;
  }
}

void RebuildScreen28Panel(PPCContext& ctx, uint8_t* base, uint32_t screen, Screen28Mode mode,
                          uint32_t desired_sel, bool refresh_scaleform) {
  const auto& s = GetGuestUiStrings();
  if (!s.ready || !screen) return;

  const uint32_t panels_begin = Load32(screen + 48u);
  const uint32_t panels_end = Load32(screen + 52u);
  const uint32_t panel = (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
  if (!panel) return;

  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_r5 = ctx.r5.u64;
  const uint64_t saved_r6 = ctx.r6.u64;
  const uint64_t saved_lr = ctx.lr;

  const uint32_t prev_sel = Load32(panel + 24u);
  const uint32_t prev_vis = Load32(panel + 36u);

  // Clear all existing items in panel 0 cleanly via native destructor.
  ctx.r3.u64 = panel;
  sub_8220DD28(ctx, base);

  if (mode == Screen28Mode::kDisplay) {
    auto& dev = crackdown2::renderer::NativeD3DDevice::Instance();
    crackdown2::renderer::D3D12Backend::Instance().RefreshMonitors();
    RefreshDisplayAutoLabels();
    const uint32_t mon_count = dev.GetMonitorCount();
    const uint32_t mon_sel = std::min(dev.GetMonitorPreset(), mon_count - 1u);
    // Order: MONITOR, MODE, RES, ASPECT, FOV, FPS, VSYNC, GAMMA, HUD OPACITY.
    const uint32_t mon_item = CreateCustomMultiOptionItem(
        ctx, base, panel, s.monitor_labels, mon_count, mon_sel, s.monitor_desc, kMonitorMagic);
    if (mon_item) {
      crackdown2::renderer::MonitorInfo info{};
      if (crackdown2::renderer::D3D12Backend::Instance().GetMonitorInfo(mon_sel, info)) {
        char desc[64];
        std::snprintf(desc, sizeof(desc), "DISPLAY %u%s: %uX%u @ %uHZ", mon_sel + 1u,
                      info.is_primary ? " (PRIMARY)" : "", info.width, info.height,
                      info.refresh_hz);
        WriteUtf16BEInPlace(mon_item + 180u, 64u, desc);
      }
    }
    CreateCustomMultiOptionItem(ctx, base, panel, s.display_mode_labels,
                                crackdown2::renderer::NativeD3DDevice::kDisplayModePresetCount,
                                dev.GetDisplayModePreset(), s.display_mode_desc, kDisplayModeMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.res_labels,
                                crackdown2::renderer::NativeD3DDevice::kResolutionPresetCount,
                                dev.GetResolutionPreset(), s.res_desc, kResActionMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.aspect_labels,
                                crackdown2::renderer::NativeD3DDevice::kAspectRatioPresetCount,
                                dev.GetAspectRatioPreset(), s.aspect_desc, kAspectRatioMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.fov_labels,
                                crackdown2::renderer::NativeD3DDevice::kFovPresetCount,
                                dev.GetFovPreset(), s.fov_desc, kFovMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.refresh_labels,
                                crackdown2::renderer::NativeD3DDevice::kRefreshRatePresetCount,
                                dev.GetRefreshRatePreset(), s.refresh_desc, kRefreshRateMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.vsync_labels,
                                crackdown2::renderer::NativeD3DDevice::kVsyncPresetCount,
                                dev.GetVsyncPreset(), s.vsync_desc, kVsyncMagic);

    // Native GAMMA (Screen 24) and HUD OPACITY (Screen 30).
    const uint32_t gamma_lbl = LookupLocalizedString(ctx, base, kHashGamma);
    const uint32_t gamma_desc = LookupLocalizedString(ctx, base, kHashGammaDesc);
    CreateActionItem(ctx, base, panel, gamma_lbl, gamma_desc, 2u, 24u);

    const uint32_t hud_lbl = LookupLocalizedString(ctx, base, kHashHudOpacity);
    const uint32_t hud_desc = LookupLocalizedString(ctx, base, kHashHudOpacityDesc);
    CreateActionItem(ctx, base, panel, hud_lbl, hud_desc, 2u, 30u);
  } else if (mode == Screen28Mode::kGraphics) {
    auto& dev = crackdown2::renderer::NativeD3DDevice::Instance();
    // Order: DRAW DIST, SHADOWS, SHADOW DIST, AO, ANISO, AA, SHARPNESS.
    CreateCustomMultiOptionItem(ctx, base, panel, s.dist_labels,
                                crackdown2::renderer::NativeD3DDevice::kRenderDistancePresetCount,
                                dev.GetRenderDistancePreset(), s.dist_desc, kRenderDistMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.shadow_labels,
                                crackdown2::renderer::NativeD3DDevice::kShadowResPresetCount,
                                dev.GetShadowResPreset(), s.shadow_desc, kShadowResMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.shadow_dist_labels,
                                crackdown2::renderer::NativeD3DDevice::kShadowDistPresetCount,
                                dev.GetShadowDistPreset(), s.shadow_dist_desc, kShadowDistMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.ao_labels,
                                crackdown2::renderer::NativeD3DDevice::kAoPresetCount,
                                dev.GetAoPreset(), s.ao_desc, kAoMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.aniso_labels,
                                crackdown2::renderer::NativeD3DDevice::kAnisoPresetCount,
                                dev.GetAnisoPreset(), s.aniso_desc, kAnisoMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.aa_labels,
                                crackdown2::renderer::NativeD3DDevice::kAntiAliasingPresetCount,
                                dev.GetAntiAliasingPreset(), s.aa_desc, kAntiAliasingMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.sharp_labels,
                                crackdown2::renderer::NativeD3DDevice::kSharpnessPresetCount,
                                dev.GetSharpnessPreset(), s.sharp_desc, kSharpnessMagic);
  } else if (mode == Screen28Mode::kGame) {
    const auto& reg = crackdown2::custom_agent::CustomAgentRegistry::Instance();
    CreateCustomMultiOptionItem(ctx, base, panel, s.custom_agents_labels, 2u,
                                reg.IsCustomAgentDownloadEnabled() ? 1u : 0u,
                                s.custom_agents_desc, kCustomAgentsDownloadMagic);
  } else if (mode == Screen28Mode::kControlsRoot) {
    // Clean 2-entry hub: Controller vs Keyboard & Mouse.
    CreateActionItem(ctx, base, panel, s.controller_label, s.controller_desc, 3u,
                     kCtrlOpenSettingsMagic);
    CreateActionItem(ctx, base, panel, s.kbm_label, s.kbm_desc, 3u, kKbmOpenSettingsMagic);
  } else if (mode == Screen28Mode::kControllerSettings) {
    // Logical order: Sensitivity -> Axis/Feel -> Controller Layout (screen 29 untouched).
    auto& kbm = crackdown2::KbmInput::Instance();
    CreateCustomMultiOptionItem(ctx, base, panel, s.ctrl_look_sens_labels,
                                crackdown2::KbmInput::kSensitivitySteps,
                                kbm.GetCtrlLookSensitivityIdx(), s.ctrl_look_sens_desc,
                                kCtrlLookSensMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_aim_sens_labels,
                                crackdown2::KbmInput::kSensitivitySteps,
                                kbm.GetCtrlAimSensitivityIdx(), s.ctrl_aim_sens_desc,
                                kCtrlAimSensMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_veh_sens_labels,
                                crackdown2::KbmInput::kSensitivitySteps,
                                kbm.GetCtrlVehicleSensitivityIdx(), s.ctrl_veh_sens_desc,
                                kCtrlVehSensMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_invert_y_labels, 2u,
                                kbm.IsCtrlInvertY() ? 1u : 0u, s.ctrl_invert_y_desc,
                                kCtrlInvertYMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_invert_x_labels, 2u,
                                kbm.IsCtrlInvertX() ? 1u : 0u, s.ctrl_invert_x_desc,
                                kCtrlInvertXMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_aim_mode_labels, 2u,
                                kbm.IsCtrlAimToggle() ? 1u : 0u, s.ctrl_aim_mode_desc,
                                kCtrlAimModeMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_crouch_mode_labels, 2u,
                                kbm.IsCtrlCrouchToggle() ? 1u : 0u, s.ctrl_crouch_mode_desc,
                                kCtrlCrouchModeMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.aim_accel_labels, 2u,
                                kbm.IsCtrlAimAcceleration() ? 1u : 0u, s.ctrl_aim_accel_desc,
                                kCtrlAimAccelMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.ctrl_deadzone_labels,
                                crackdown2::KbmInput::kDeadzonePresetCount,
                                kbm.GetCtrlDeadzonePreset(), s.ctrl_deadzone_desc,
                                kCtrlDeadzoneMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.auto_center_labels, 2u,
                                kbm.IsAutoCenterCamera() ? 1u : 0u, s.auto_center_desc,
                                kAutoCenterMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.ctrl_rumble_labels,
                                crackdown2::KbmInput::kRumblePresetCount,
                                kbm.GetCtrlRumblePreset(), s.ctrl_rumble_desc,
                                kCtrlRumbleMagic);
    CreateActionItem(ctx, base, panel, s.ctrl_layout_label, s.ctrl_layout_desc, 2u, 29u);
  } else if (mode == Screen28Mode::kKbmSettings) {
    // Logical order: Master toggle -> Sensitivity -> Axes -> Behavior -> Mouse feel -> Key Bindings.
    auto& kbm = crackdown2::KbmInput::Instance();
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_enabled_labels, 2u,
                                kbm.IsEnabled() ? 1u : 0u, s.kbm_enabled_desc, kKbmEnabledMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_mouse_sens_labels,
                                crackdown2::KbmInput::kSensitivitySteps,
                                kbm.GetMouseSensitivityIdx(), s.kbm_mouse_sens_desc,
                                kKbmMouseSensMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_aim_sens_labels,
                                crackdown2::KbmInput::kSensitivitySteps,
                                kbm.GetAimSensitivityIdx(), s.kbm_aim_sens_desc,
                                kKbmAimSensMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_veh_sens_labels,
                                crackdown2::KbmInput::kSensitivitySteps,
                                kbm.GetVehicleSensitivityIdx(), s.kbm_veh_sens_desc,
                                kKbmVehSensMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_invert_y_labels, 2u,
                                kbm.IsInvertMouseY() ? 1u : 0u, s.kbm_invert_y_desc,
                                kKbmInvertYMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_invert_x_labels, 2u,
                                kbm.IsInvertMouseX() ? 1u : 0u, s.kbm_invert_x_desc,
                                kKbmInvertXMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_aim_mode_labels, 2u,
                                kbm.IsAimToggle() ? 1u : 0u, s.kbm_aim_mode_desc,
                                kKbmAimModeMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_crouch_mode_labels, 2u,
                                kbm.IsCrouchToggle() ? 1u : 0u, s.kbm_crouch_mode_desc,
                                kKbmCrouchModeMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_raw_mouse_labels, 2u,
                                kbm.IsRawMouseInput() ? 1u : 0u, s.kbm_raw_mouse_desc,
                                kKbmRawMouseMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.aim_accel_labels, 2u,
                                kbm.IsMouseAimAcceleration() ? 1u : 0u, s.mouse_aim_accel_desc,
                                kMouseAimAccelMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_smooth_labels,
                                crackdown2::KbmInput::kSmoothingPresetCount,
                                kbm.GetMouseSmoothingPreset(), s.kbm_smooth_desc, kKbmSmoothMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.kbm_wheel_swap_labels,
                                crackdown2::KbmInput::kWheelSwapPresetCount,
                                kbm.GetWheelSwapPreset(), s.kbm_wheel_swap_desc,
                                kKbmWheelSwapMagic);
    CreateCustomMultiOptionItem(ctx, base, panel, s.auto_center_labels, 2u,
                                kbm.IsAutoCenterCamera() ? 1u : 0u, s.auto_center_desc,
                                kAutoCenterMagic);
    CreateActionItem(ctx, base, panel, s.kbm_bindings_label, s.kbm_bindings_desc, 3u,
                     kKbmOpenBindingsMagic);
  } else if (mode == Screen28Mode::kKbmBindings) {
    RefreshKbmBindingLabels();
    for (uint32_t i = 0; i < crackdown2::KbmInput::kActionCount; ++i) {
      CreateActionItem(ctx, base, panel, s.kbm_bind_labels[i], s.kbm_bind_descs[i], 3u,
                       kKbmBindMagicBase + i);
    }
    CreateActionItem(ctx, base, panel, s.kbm_reset_label, s.kbm_reset_desc, 3u,
                     kKbmResetBindsMagic);
  }

  const uint32_t items_begin = Load32(panel + 44u);
  const uint32_t items_end = Load32(panel + 48u);
  const uint32_t count =
      (items_begin && items_end > items_begin) ? ((items_end - items_begin) >> 2) : 0u;
  const uint32_t sel = (count > 0u) ? std::min(desired_sel, count - 1u) : 0u;
  SaveSelectionForMode(mode, sel);

  if (refresh_scaleform) {
    // Force Scaleform selection update even if old index happened to equal new index across a
    // different scroll window size (e.g. row 9 in a 19-item list -> row 9 in a 10-item list).
    if (prev_sel == sel && count >= 2u && prev_vis != 0u) {
      Store32(panel + 24u, sel == 0u ? 1u : 0u);
    }
    if (Load32(panel + 24u) != sel) {
      ctx.r3.u64 = screen;
      ctx.r4.u64 = panel;
      ctx.r5.u64 = sel;
      sub_828F1438(ctx, base);
    } else {
      Store32(panel + 24u, sel);
    }
    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);

    if (const uint32_t title = GetScreen28Title(mode)) {
      ctx.r3.u64 = title;
      sub_828B02F0(ctx, base);
    }
    if (count > 0u) {
      const uint32_t sel_item = Load32(items_begin + sel * 4u);
      if (sel_item) {
        ctx.r3.u64 = sel_item + 180u;
        sub_828B0368(ctx, base);
      }
    }
  } else {
    Store32(panel + 24u, sel);
    Store32(panel + 32u, 0u);
    Store32(panel + 36u, sel);
    Store8(panel + 19u, 1u);
  }

  ctx.r3.u64 = saved_r3;
  ctx.r4.u64 = saved_r4;
  ctx.r5.u64 = saved_r5;
  ctx.r6.u64 = saved_r6;
  ctx.lr = saved_lr;
}

void SyncCustomItemsInPanel(uint32_t panel) {
  if (!panel) return;
  const uint32_t items_begin = Load32(panel + 44u);
  const uint32_t items_end = Load32(panel + 48u);
  if (!items_begin || items_end <= items_begin) return;
  const uint32_t count = (items_end - items_begin) >> 2;
  auto& dev = crackdown2::renderer::NativeD3DDevice::Instance();
  auto& kbm = crackdown2::KbmInput::Instance();
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t item = Load32(items_begin + i * 4u);
    if (!item) continue;
    const uint32_t tag = Load32(item + 40u);
    if (tag == kDisplayModeMagic) {
      Store32(item + 12u, dev.GetDisplayModePreset());
    } else if (tag == kMonitorMagic) {
      const uint32_t mon_count = dev.GetMonitorCount();
      Store32(item + 12u, std::min(dev.GetMonitorPreset(), mon_count - 1u));
    } else if (tag == kResActionMagic) {
      Store32(item + 12u, dev.GetResolutionPreset());
    } else if (tag == kRefreshRateMagic) {
      Store32(item + 12u, dev.GetRefreshRatePreset());
    } else if (tag == kVsyncMagic) {
      Store32(item + 12u, dev.GetVsyncPreset());
    } else if (tag == kAspectRatioMagic) {
      Store32(item + 12u, dev.GetAspectRatioPreset());
    } else if (tag == kFovMagic) {
      Store32(item + 12u, dev.GetFovPreset());
    } else if (tag == kAntiAliasingMagic) {
      Store32(item + 12u, dev.GetAntiAliasingPreset());
    } else if (tag == kSharpnessMagic) {
      Store32(item + 12u, dev.GetSharpnessPreset());
    } else if (tag == kRenderDistMagic) {
      Store32(item + 12u, dev.GetRenderDistancePreset());
    } else if (tag == kShadowResMagic) {
      Store32(item + 12u, dev.GetShadowResPreset());
    } else if (tag == kShadowDistMagic) {
      Store32(item + 12u, dev.GetShadowDistPreset());
    } else if (tag == kAnisoMagic) {
      Store32(item + 12u, dev.GetAnisoPreset());
    } else if (tag == kAoMagic) {
      Store32(item + 12u, dev.GetAoPreset());
    } else if (tag == kCustomAgentsDownloadMagic) {
      const auto& reg = crackdown2::custom_agent::CustomAgentRegistry::Instance();
      Store32(item + 12u, reg.IsCustomAgentDownloadEnabled() ? 1u : 0u);
    } else if (tag == kKbmEnabledMagic) {
      Store32(item + 12u, kbm.IsEnabled() ? 1u : 0u);
    } else if (tag == kKbmMouseSensMagic) {
      Store32(item + 12u, kbm.GetMouseSensitivityIdx());
    } else if (tag == kKbmAimSensMagic) {
      Store32(item + 12u, kbm.GetAimSensitivityIdx());
    } else if (tag == kKbmVehSensMagic) {
      Store32(item + 12u, kbm.GetVehicleSensitivityIdx());
    } else if (tag == kKbmInvertYMagic) {
      Store32(item + 12u, kbm.IsInvertMouseY() ? 1u : 0u);
    } else if (tag == kKbmInvertXMagic) {
      Store32(item + 12u, kbm.IsInvertMouseX() ? 1u : 0u);
    } else if (tag == kKbmAimModeMagic) {
      Store32(item + 12u, kbm.IsAimToggle() ? 1u : 0u);
    } else if (tag == kKbmCrouchModeMagic) {
      Store32(item + 12u, kbm.IsCrouchToggle() ? 1u : 0u);
    } else if (tag == kKbmSmoothMagic) {
      Store32(item + 12u, kbm.GetMouseSmoothingPreset());
    } else if (tag == kMouseAimAccelMagic) {
      Store32(item + 12u, kbm.IsMouseAimAcceleration() ? 1u : 0u);
    } else if (tag == kCtrlAimAccelMagic) {
      Store32(item + 12u, kbm.IsCtrlAimAcceleration() ? 1u : 0u);
    } else if (tag == kCtrlInvertXMagic) {
      Store32(item + 12u, kbm.IsCtrlInvertX() ? 1u : 0u);
    } else if (tag == kCtrlAimModeMagic) {
      Store32(item + 12u, kbm.IsCtrlAimToggle() ? 1u : 0u);
    } else if (tag == kCtrlCrouchModeMagic) {
      Store32(item + 12u, kbm.IsCtrlCrouchToggle() ? 1u : 0u);
    } else if (tag == kCtrlDeadzoneMagic) {
      Store32(item + 12u, kbm.GetCtrlDeadzonePreset());
    } else if (tag == kCtrlRumbleMagic) {
      Store32(item + 12u, kbm.GetCtrlRumblePreset());
    } else if (tag == kAutoCenterMagic) {
      Store32(item + 12u, kbm.IsAutoCenterCamera() ? 1u : 0u);
    } else if (tag == kKbmWheelSwapMagic) {
      Store32(item + 12u, kbm.GetWheelSwapPreset());
    } else if (tag == kKbmRawMouseMagic) {
      Store32(item + 12u, kbm.IsRawMouseInput() ? 1u : 0u);
    } else if (tag == kCtrlLookSensMagic) {
      Store32(item + 12u, kbm.GetCtrlLookSensitivityIdx());
    } else if (tag == kCtrlAimSensMagic) {
      Store32(item + 12u, kbm.GetCtrlAimSensitivityIdx());
    } else if (tag == kCtrlVehSensMagic) {
      Store32(item + 12u, kbm.GetCtrlVehicleSensitivityIdx());
    } else if (tag == kCtrlInvertYMagic) {
      Store32(item + 12u, kbm.IsCtrlInvertY() ? 1u : 0u);
    }
  }
}

void ApplyMultiOptionTag(uint32_t tag, uint32_t new_idx) {
  auto& dev = crackdown2::renderer::NativeD3DDevice::Instance();
  auto& kbm = crackdown2::KbmInput::Instance();
  if (tag == kDisplayModeMagic &&
      new_idx < crackdown2::renderer::NativeD3DDevice::kDisplayModePresetCount &&
      new_idx != dev.GetDisplayModePreset()) {
    dev.SetDisplayModePreset(new_idx);
  } else if (tag == kMonitorMagic && new_idx < dev.GetMonitorCount() &&
             new_idx != dev.GetMonitorPreset()) {
    dev.SetMonitorPreset(new_idx);
    RefreshDisplayAutoLabels();
  } else if (tag == kResActionMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kResolutionPresetCount &&
             new_idx != dev.GetResolutionPreset()) {
    dev.SetResolutionPreset(new_idx);
  } else if (tag == kRefreshRateMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kRefreshRatePresetCount &&
             new_idx != dev.GetRefreshRatePreset()) {
    dev.SetRefreshRatePreset(new_idx);
  } else if (tag == kVsyncMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kVsyncPresetCount &&
             new_idx != dev.GetVsyncPreset()) {
    dev.SetVsyncPreset(new_idx);
  } else if (tag == kAspectRatioMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kAspectRatioPresetCount &&
             new_idx != dev.GetAspectRatioPreset()) {
    dev.SetAspectRatioPreset(new_idx);
  } else if (tag == kFovMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kFovPresetCount &&
             new_idx != dev.GetFovPreset()) {
    dev.SetFovPreset(new_idx);
  } else if (tag == kAntiAliasingMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kAntiAliasingPresetCount &&
             new_idx != dev.GetAntiAliasingPreset()) {
    dev.SetAntiAliasingPreset(new_idx);
  } else if (tag == kSharpnessMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kSharpnessPresetCount &&
             new_idx != dev.GetSharpnessPreset()) {
    dev.SetSharpnessPreset(new_idx);
  } else if (tag == kRenderDistMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kRenderDistancePresetCount &&
             new_idx != dev.GetRenderDistancePreset()) {
    dev.SetRenderDistancePreset(new_idx);
  } else if (tag == kShadowResMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kShadowResPresetCount &&
             new_idx != dev.GetShadowResPreset()) {
    dev.SetShadowResPreset(new_idx);
  } else if (tag == kShadowDistMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kShadowDistPresetCount &&
             new_idx != dev.GetShadowDistPreset()) {
    dev.SetShadowDistPreset(new_idx);
  } else if (tag == kAnisoMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kAnisoPresetCount &&
             new_idx != dev.GetAnisoPreset()) {
    dev.SetAnisoPreset(new_idx);
  } else if (tag == kAoMagic &&
             new_idx < crackdown2::renderer::NativeD3DDevice::kAoPresetCount &&
             new_idx != dev.GetAoPreset()) {
    dev.SetAoPreset(new_idx);
  } else if (tag == kCustomAgentsDownloadMagic && new_idx < 2u) {
    crackdown2::custom_agent::CustomAgentRegistry::Instance().SetCustomAgentDownloadEnabled(
        new_idx != 0u);
  } else if (tag == kKbmEnabledMagic && new_idx < 2u) {
    kbm.SetEnabled(new_idx != 0u);
  } else if (tag == kKbmMouseSensMagic && new_idx < crackdown2::KbmInput::kSensitivitySteps) {
    kbm.SetMouseSensitivityIdx(new_idx);
  } else if (tag == kKbmAimSensMagic && new_idx < crackdown2::KbmInput::kSensitivitySteps) {
    kbm.SetAimSensitivityIdx(new_idx);
  } else if (tag == kKbmVehSensMagic && new_idx < crackdown2::KbmInput::kSensitivitySteps) {
    kbm.SetVehicleSensitivityIdx(new_idx);
  } else if (tag == kKbmInvertYMagic && new_idx < 2u) {
    kbm.SetInvertMouseY(new_idx != 0u);
  } else if (tag == kKbmInvertXMagic && new_idx < 2u) {
    kbm.SetInvertMouseX(new_idx != 0u);
  } else if (tag == kKbmAimModeMagic && new_idx < 2u) {
    kbm.SetAimToggle(new_idx != 0u);
  } else if (tag == kKbmCrouchModeMagic && new_idx < 2u) {
    kbm.SetCrouchToggle(new_idx != 0u);
  } else if (tag == kKbmSmoothMagic && new_idx < crackdown2::KbmInput::kSmoothingPresetCount) {
    kbm.SetMouseSmoothingPreset(new_idx);
  } else if (tag == kMouseAimAccelMagic && new_idx < 2u) {
    kbm.SetMouseAimAcceleration(new_idx != 0u);
  } else if (tag == kCtrlAimAccelMagic && new_idx < 2u) {
    kbm.SetCtrlAimAcceleration(new_idx != 0u);
  } else if (tag == kCtrlInvertXMagic && new_idx < 2u) {
    kbm.SetCtrlInvertX(new_idx != 0u);
  } else if (tag == kCtrlAimModeMagic && new_idx < 2u) {
    kbm.SetCtrlAimToggle(new_idx != 0u);
  } else if (tag == kCtrlCrouchModeMagic && new_idx < 2u) {
    kbm.SetCtrlCrouchToggle(new_idx != 0u);
  } else if (tag == kCtrlDeadzoneMagic && new_idx < crackdown2::KbmInput::kDeadzonePresetCount) {
    kbm.SetCtrlDeadzonePreset(new_idx);
  } else if (tag == kCtrlRumbleMagic && new_idx < crackdown2::KbmInput::kRumblePresetCount) {
    kbm.SetCtrlRumblePreset(new_idx);
  } else if (tag == kAutoCenterMagic && new_idx < 2u) {
    kbm.SetAutoCenterCamera(new_idx != 0u);
  } else if (tag == kKbmWheelSwapMagic && new_idx < crackdown2::KbmInput::kWheelSwapPresetCount) {
    kbm.SetWheelSwapPreset(new_idx);
  } else if (tag == kKbmRawMouseMagic && new_idx < 2u) {
    kbm.SetRawMouseInput(new_idx != 0u);
  } else if (tag == kCtrlLookSensMagic && new_idx < crackdown2::KbmInput::kSensitivitySteps) {
    kbm.SetCtrlLookSensitivityIdx(new_idx);
  } else if (tag == kCtrlAimSensMagic && new_idx < crackdown2::KbmInput::kSensitivitySteps) {
    kbm.SetCtrlAimSensitivityIdx(new_idx);
  } else if (tag == kCtrlVehSensMagic && new_idx < crackdown2::KbmInput::kSensitivitySteps) {
    kbm.SetCtrlVehicleSensitivityIdx(new_idx);
  } else if (tag == kCtrlInvertYMagic && new_idx < 2u) {
    kbm.SetCtrlInvertY(new_idx != 0u);
  }
}

uint32_t GetMultiOptionPresetCount(uint32_t tag) {
  if (tag == kDisplayModeMagic) return crackdown2::renderer::NativeD3DDevice::kDisplayModePresetCount;
  if (tag == kMonitorMagic) return crackdown2::renderer::NativeD3DDevice::Instance().GetMonitorCount();
  if (tag == kResActionMagic) return crackdown2::renderer::NativeD3DDevice::kResolutionPresetCount;
  if (tag == kRefreshRateMagic) return crackdown2::renderer::NativeD3DDevice::kRefreshRatePresetCount;
  if (tag == kVsyncMagic) return crackdown2::renderer::NativeD3DDevice::kVsyncPresetCount;
  if (tag == kAspectRatioMagic) return crackdown2::renderer::NativeD3DDevice::kAspectRatioPresetCount;
  if (tag == kFovMagic) return crackdown2::renderer::NativeD3DDevice::kFovPresetCount;
  if (tag == kAntiAliasingMagic) return crackdown2::renderer::NativeD3DDevice::kAntiAliasingPresetCount;
  if (tag == kSharpnessMagic) return crackdown2::renderer::NativeD3DDevice::kSharpnessPresetCount;
  if (tag == kRenderDistMagic) return crackdown2::renderer::NativeD3DDevice::kRenderDistancePresetCount;
  if (tag == kShadowResMagic) return crackdown2::renderer::NativeD3DDevice::kShadowResPresetCount;
  if (tag == kShadowDistMagic) return crackdown2::renderer::NativeD3DDevice::kShadowDistPresetCount;
  if (tag == kAnisoMagic) return crackdown2::renderer::NativeD3DDevice::kAnisoPresetCount;
  if (tag == kAoMagic) return crackdown2::renderer::NativeD3DDevice::kAoPresetCount;
  if (tag == kCustomAgentsDownloadMagic || tag == kKbmEnabledMagic || tag == kKbmInvertYMagic ||
      tag == kKbmInvertXMagic || tag == kKbmAimModeMagic || tag == kKbmCrouchModeMagic ||
      tag == kMouseAimAccelMagic || tag == kCtrlAimAccelMagic || tag == kKbmRawMouseMagic ||
      tag == kCtrlInvertYMagic || tag == kCtrlInvertXMagic || tag == kCtrlAimModeMagic ||
      tag == kCtrlCrouchModeMagic || tag == kAutoCenterMagic) {
    return 2u;
  }
  if (tag == kCtrlDeadzoneMagic) return crackdown2::KbmInput::kDeadzonePresetCount;
  if (tag == kCtrlRumbleMagic) return crackdown2::KbmInput::kRumblePresetCount;
  if (tag == kKbmWheelSwapMagic) return crackdown2::KbmInput::kWheelSwapPresetCount;
  if (tag == kKbmMouseSensMagic || tag == kKbmAimSensMagic || tag == kKbmVehSensMagic ||
      tag == kCtrlLookSensMagic || tag == kCtrlAimSensMagic || tag == kCtrlVehSensMagic) {
    return crackdown2::KbmInput::kSensitivitySteps;
  }
  if (tag == kKbmSmoothMagic) return crackdown2::KbmInput::kSmoothingPresetCount;
  return 0u;
}

}  // namespace

// sub_8264E728: Localized UTF-16BE string lookup by 32-bit hash (loc_mgr, hash).
// Keep original DISPLAY and DISPLAY OPTIONS strings unmodified.
REX_HOOK_RAW(sub_8264E728) {
  __imp__sub_8264E728(ctx, base);
}

// sub_828B66D8: Screen 23 (OPTIONS AND SETTINGS) OnEnter.
// Records DISPLAY and CONTROLS, inserts a separate GRAPHICS entry directly below DISPLAY
// (reusing Screen 28 in kGraphics mode), and redirects CONTROLS from Screen 29 -> Screen 28.
REX_HOOK_RAW(sub_828B66D8) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_828B66D8(ctx, base);

  if (!screen) return;
  g_options_screen_id = Load32(screen + 12u);
  const uint32_t panels_begin = Load32(screen + 48u);
  const uint32_t panels_end = Load32(screen + 52u);
  const uint32_t active_panel_idx = Load32(screen + 32u);
  if (!panels_begin || panels_end <= panels_begin ||
      active_panel_idx >= ((panels_end - panels_begin) >> 2)) {
    return;
  }
  const uint32_t panel = Load32(panels_begin + active_panel_idx * 4u);
  if (!panel) return;

  const uint32_t items_begin = Load32(panel + 44u);
  const uint32_t items_end = Load32(panel + 48u);
  if (!items_begin || items_end <= items_begin) return;
  const uint32_t count = (items_end - items_begin) >> 2;

  g_opt_display_item = 0;
  g_opt_graphics_item = 0;
  g_opt_controls_item = 0;
  g_opt_game_item = 0;
  int32_t display_idx = -1;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t item = Load32(items_begin + i * 4u);
    if (!item) continue;
    const uint32_t action_type = Load32(item + 36u);
    const uint32_t target_screen = Load32(item + 40u);
    if (action_type == 2u && target_screen == 28u) {
      g_opt_display_item = item;
      display_idx = static_cast<int32_t>(i);
    } else if (action_type == 2u && target_screen == 29u) {
      g_opt_controls_item = item;
      Store32(item + 40u, 28u);  // Push Screen 28 in kControlsRoot mode.
    }
  }

  const auto& s = GetGuestUiStrings();
  if (s.ready && ((s.graphics_label && display_idx >= 0) ||
                  (s.game_label && g_opt_controls_item != 0u))) {
    const uint64_t saved_r3 = ctx.r3.u64;
    const uint64_t saved_r4 = ctx.r4.u64;
    const uint64_t saved_r5 = ctx.r5.u64;
    const uint64_t saved_r6 = ctx.r6.u64;
    const uint64_t saved_lr = ctx.lr;

    auto move_tail_to = [&](uint32_t insert_at) {
      const uint32_t new_begin = Load32(panel + 44u);
      const uint32_t new_end = Load32(panel + 48u);
      const uint32_t new_count = (new_begin && new_end > new_begin) ? ((new_end - new_begin) >> 2) : 0u;
      if (new_count > insert_at + 1u) {
        const uint32_t tail = new_count - 1u;
        const uint32_t item_ptr = Load32(new_begin + tail * 4u);
        for (uint32_t i = tail; i > insert_at; --i) {
          Store32(new_begin + i * 4u, Load32(new_begin + (i - 1u) * 4u));
        }
        Store32(new_begin + insert_at * 4u, item_ptr);
      }
    };

    if (s.graphics_label && display_idx >= 0) {
      g_opt_graphics_item =
          CreateActionItem(ctx, base, panel, s.graphics_label, s.graphics_desc, 2u, 28u);
      if (g_opt_graphics_item) {
        move_tail_to(static_cast<uint32_t>(display_idx + 1));
      }
    }

    if (s.game_label && g_opt_controls_item != 0u) {
      int32_t controls_idx = -1;
      const uint32_t cur_begin = Load32(panel + 44u);
      const uint32_t cur_end = Load32(panel + 48u);
      const uint32_t cur_count = (cur_begin && cur_end > cur_begin) ? ((cur_end - cur_begin) >> 2) : 0u;
      for (uint32_t i = 0; i < cur_count; ++i) {
        if (Load32(cur_begin + i * 4u) == g_opt_controls_item) {
          controls_idx = static_cast<int32_t>(i);
          break;
        }
      }
      if (controls_idx >= 0) {
        g_opt_game_item =
            CreateActionItem(ctx, base, panel, s.game_label, s.game_desc, 2u, 28u);
        if (g_opt_game_item) {
          move_tail_to(static_cast<uint32_t>(controls_idx + 1));
        }
      }
    }

    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);

    ctx.r3.u64 = saved_r3;
    ctx.r4.u64 = saved_r4;
    ctx.r5.u64 = saved_r5;
    ctx.r6.u64 = saved_r6;
    ctx.lr = saved_lr;
  }
}

// sub_828B5128: Screen 28 OnLoad (creates panel 0 and default items).
// Immediately populate panel 0 for the active Screen28Mode (without calling Scaleform yet).
REX_HOOK_RAW(sub_828B5128) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_828B5128(ctx, base);
  RebuildScreen28Panel(ctx, base, screen, g_screen28_mode,
                       GetSavedSelectionForMode(g_screen28_mode), /*refresh_scaleform=*/false);
}

// sub_828B52D0: Screen 28 OnEnter (sets title banner & button footer prompts).
// Override the top banner title to match the active Screen28Mode and push the rebuilt panel
// items to Scaleform immediately so the slide-in animation shows the right menu with no flicker.
REX_HOOK_RAW(sub_828B52D0) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_828B52D0(ctx, base);
  if (!screen) return;

  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_lr = ctx.lr;

  if (const uint32_t title = GetScreen28Title(g_screen28_mode)) {
    ctx.r3.u64 = title;
    sub_828B02F0(ctx, base);
  }
  const uint32_t panels_begin = Load32(screen + 48u);
  const uint32_t panels_end = Load32(screen + 52u);
  const uint32_t panel = (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
  if (panel) {
    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);
  }

  ctx.r3.u64 = saved_r3;
  ctx.r4.u64 = saved_r4;
  ctx.lr = saved_lr;
}

// sub_828B4C78: Screen 29 (Controller Layout) per-frame update.
// Keeps KB&M in menu mode (cursor unlocked) while viewing Controller Layout.
REX_HOOK_RAW(sub_828B4C78) {
  crackdown2::KbmInput::Instance().NotifyMenuActive();
  __imp__sub_828B4C78(ctx, base);
}

// sub_823C63B0: CMenuScreen::Update(screen).
// Handles Screen 28 dynamic page rebuilds on Enter (state == 3), live key capture polling,
// and in-screen Back navigation (KEY BINDINGS -> KB&M SETTINGS -> CONTROLS -> OPTIONS).
REX_HOOK_RAW(sub_823C63B0) {
  const uint32_t screen = ctx.r3.u32;
  if (!screen) {
    __imp__sub_823C63B0(ctx, base);
    return;
  }

  const uint32_t screen_id = Load32(screen + 12u);
  const uint32_t prev_state = Load32(screen + 4u);

  if (prev_state == 6u && (screen_id == g_options_screen_id || screen_id == 23u ||
                           screen_id == 24u || screen_id == 27u ||
                           screen_id == 28u || screen_id == 29u || screen_id == 30u)) {
    crackdown2::KbmInput::Instance().NotifyMenuActive();
  }

  // On Screen 28 Enter transition (state == 3), rebuild panel 0 BEFORE native state 3 reads
  // the selected item's description and kicks off Scaleform entrance.
  if (screen_id == 28u && prev_state == 3u) {
    RebuildScreen28Panel(ctx, base, screen, g_screen28_mode,
                         GetSavedSelectionForMode(g_screen28_mode), /*refresh_scaleform=*/false);
  }

  // Poll live key capture on Screen 28 (KEY BINDINGS).
  bool capture_was_active = false;
  if (screen_id == 28u && prev_state == 6u) {
    auto& kbm = crackdown2::KbmInput::Instance();
    if (kbm.IsCapturingKey()) {
      capture_was_active = true;
      bool assigned = false;
      if (kbm.PollKeyCapture(assigned)) {
        RefreshKbmBindingLabels();
        const uint32_t panels_begin = Load32(screen + 48u);
        const uint32_t panels_end = Load32(screen + 52u);
        const uint32_t panel =
            (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
        if (panel) {
          const uint64_t saved_r3 = ctx.r3.u64;
          const uint64_t saved_r4 = ctx.r4.u64;
          const uint64_t saved_lr = ctx.lr;
          ctx.r3.u64 = screen;
          ctx.r4.u64 = panel;
          sub_828F18B8(ctx, base);

          const uint32_t items_begin = Load32(panel + 44u);
          const uint32_t items_end = Load32(panel + 48u);
          const uint32_t sel_idx = Load32(panel + 24u);
          if (items_begin && items_end > items_begin &&
              sel_idx < ((items_end - items_begin) >> 2)) {
            const uint32_t sel_item = Load32(items_begin + sel_idx * 4u);
            if (sel_item) {
              ctx.r3.u64 = sel_item + 180u;
              sub_828B0368(ctx, base);
            }
          }
          ctx.r3.u64 = saved_r3;
          ctx.r4.u64 = saved_r4;
          ctx.lr = saved_lr;
        }
      }
    }
  }

  uint32_t mouse_inject_btns = 0u;
  if (prev_state == 6u && !capture_was_active && !crackdown2::KbmInput::Instance().IsCapturingKey()) {
    crackdown2::MouseMenu::Instance().OnCMenuScreenPreUpdate(ctx, base, screen, mouse_inject_btns);
  }
  {
    crackdown2::MouseMenu::ScopedButtonEdge mouse_edge(base, mouse_inject_btns);
    __imp__sub_823C63B0(ctx, base);
  }

  if (screen_id != 28u || prev_state != 6u) return;

  const uint32_t new_state = Load32(screen + 4u);
  const uint32_t next_screen = Load32(screen + 36u);

  // If capture was active this frame (e.g. Esc or gamepad B cancelled capture), keep Screen 28 open.
  if (capture_was_active && new_state == 7u && next_screen == 0xFFFFFFFFu) {
    crackdown2::KbmInput::Instance().CancelKeyCapture();
    RefreshKbmBindingLabels();
    Store32(screen + 4u, 6u);
    Store32(screen + 36u, 0u);
    Store32(screen + 40u, 0u);
    const uint32_t panels_begin = Load32(screen + 48u);
    const uint32_t panels_end = Load32(screen + 52u);
    const uint32_t panel = (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
    if (panel) {
      const uint64_t saved_r3 = ctx.r3.u64;
      const uint64_t saved_r4 = ctx.r4.u64;
      const uint64_t saved_lr = ctx.lr;
      ctx.r3.u64 = screen;
      ctx.r4.u64 = panel;
      sub_828F18B8(ctx, base);
      ctx.r3.u64 = saved_r3;
      ctx.r4.u64 = saved_r4;
      ctx.lr = saved_lr;
    }
    return;
  }

  // Intercept Back (B) on nested KB&M pages so Back steps up within Screen 28 cleanly.
  if (new_state == 7u && next_screen == 0xFFFFFFFFu) {
    if (g_screen28_mode == Screen28Mode::kKbmBindings) {
      Store32(screen + 4u, 6u);
      Store32(screen + 36u, 0u);
      Store32(screen + 40u, 0u);
      g_screen28_mode = Screen28Mode::kKbmSettings;
      RebuildScreen28Panel(ctx, base, screen, g_screen28_mode, g_kbm_settings_sel,
                           /*refresh_scaleform=*/true);
    } else if (g_screen28_mode == Screen28Mode::kKbmSettings ||
               g_screen28_mode == Screen28Mode::kControllerSettings) {
      Store32(screen + 4u, 6u);
      Store32(screen + 36u, 0u);
      Store32(screen + 40u, 0u);
      g_screen28_mode = Screen28Mode::kControlsRoot;
      RebuildScreen28Panel(ctx, base, screen, g_screen28_mode, g_controls_root_sel,
                           /*refresh_scaleform=*/true);
    }
  }
}

// sub_828F18B8(screen, panel): Scaleform panel refresh that pushes every item's text label
// and Left/Right arrow visibility via sub_823BD5A8 using *(u32*)(item + 12).
// Syncing our custom items here guarantees DISPLAY/GRAPHICS and KB&M SETTINGS always show
// their live remembered values on open, re-entry, and every redraw.
REX_HOOK_RAW(sub_828F18B8) {
  SyncCustomItemsInPanel(ctx.r4.u32);
  __imp__sub_828F18B8(ctx, base);
}

// sub_828F16E0(screen, panel, item, new_option_idx): Scaleform option-index switcher (Left/Right).
REX_HOOK_RAW(sub_828F16E0) {
  const uint32_t screen = ctx.r3.u32;
  const uint32_t panel = ctx.r4.u32;
  const uint32_t item = ctx.r5.u32;
  const uint32_t new_idx = ctx.r6.u32;
  const uint32_t tag = item ? Load32(item + 40u) : 0u;
  if (item) {
    ApplyMultiOptionTag(tag, new_idx);
  }
  __imp__sub_828F16E0(ctx, base);
  if (tag == kMonitorMagic && screen && panel) {
    const uint64_t saved_r3 = ctx.r3.u64;
    const uint64_t saved_r4 = ctx.r4.u64;
    const uint64_t saved_lr = ctx.lr;
    UpdateLiveAutoOptionLabelsInPanel(ctx, base, panel, item);
    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);
    ctx.r3.u64 = saved_r3;
    ctx.r4.u64 = saved_r4;
    ctx.lr = saved_lr;
  }
}

// sub_828F0CE8(screen, panel_idx, controller_idx): Menu input handler.
// Tracks menu activity for KB&M, routes Screen 23's DISPLAY/GRAPHICS vs CONTROLS choice,
// cycles custom presets on A, and triggers KB&M sub-pages / live key capture.
REX_HOOK_RAW(sub_828F0CE8) {
  const uint32_t screen = ctx.r3.u32;
  const uint32_t panel_idx = ctx.r4.u32;
  const int32_t ctrl_idx = ctx.r5.s32;

  // Suppress menu navigation / A activation while waiting for a key/mouse press to bind.
  if (crackdown2::KbmInput::Instance().IsCapturingKey()) {
    crackdown2::KbmInput::Instance().NotifyMenuActive();
    return;
  }

  __imp__sub_828F0CE8(ctx, base);

  if (!screen) return;
  const uint32_t screen_id = Load32(screen + 12u);
  const uint32_t panels_begin = Load32(screen + 48u);
  const uint32_t panels_end = Load32(screen + 52u);
  if (!panels_begin || panels_end <= panels_begin ||
      panel_idx >= ((panels_end - panels_begin) >> 2)) {
    return;
  }
  const uint32_t panel = Load32(panels_begin + panel_idx * 4u);
  if (!panel) return;

  const uint32_t items_begin = Load32(panel + 44u);
  const uint32_t items_end = Load32(panel + 48u);
  const int32_t sel_idx = static_cast<int32_t>(Load32(panel + 24u));
  if (!items_begin || items_end <= items_begin || sel_idx < 0) return;
  const int32_t count = static_cast<int32_t>((items_end - items_begin) >> 2);
  if (sel_idx >= count) return;

  // Only treat an actually active, enabled, populated menu panel as a menu screen.
  if (Load8(panel + 18u) != 0u) {
    crackdown2::KbmInput::Instance().NotifyMenuActive();
  }

  const uint32_t item = Load32(items_begin + static_cast<uint32_t>(sel_idx) * 4u);
  if (!item) return;

  // Screen 23 (OPTIONS AND SETTINGS): determine whether user picked DISPLAY, GRAPHICS, CONTROLS, or GAME.
  if (screen_id == g_options_screen_id) {
    if (Load32(screen + 4u) == 7u && Load32(screen + 36u) == 28u) {
      if (item == g_opt_controls_item) {
        g_screen28_mode = Screen28Mode::kControlsRoot;
        g_controls_root_sel = 0u;
        g_ctrl_settings_sel = 0u;
        g_kbm_settings_sel = 0u;
        g_kbm_bindings_sel = 0u;
      } else if (item == g_opt_graphics_item) {
        g_screen28_mode = Screen28Mode::kGraphics;
        g_graphics_sel = 0u;
      } else if (item == g_opt_game_item) {
        g_screen28_mode = Screen28Mode::kGame;
        g_game_sel = 0u;
      } else {
        g_screen28_mode = Screen28Mode::kDisplay;
        g_display_sel = 0u;
      }
    }
    return;
  }

  if (screen_id == 28u) {
    SaveSelectionForMode(g_screen28_mode, static_cast<uint32_t>(sel_idx));
  }

  // Match sub_828F0CE8's A-button edge check: bit 12 of *(u32*)(0x837C2648 + (slot << 6)).
  int32_t slot = (ctrl_idx == -1) ? static_cast<int32_t>(Load32(0x83092604u)) : ctrl_idx;
  if (slot < 0 || slot > 3) slot = 0;
  const uint32_t buttons = Load32(0x837C2648u + (static_cast<uint32_t>(slot) << 6));
  if (((buttons >> 12) & 1u) == 0u) return;

  const uint32_t tag = Load32(item + 40u);

  if (screen_id == 28u && tag == kCtrlOpenSettingsMagic) {
    g_controls_root_sel = static_cast<uint32_t>(sel_idx);
    g_screen28_mode = Screen28Mode::kControllerSettings;
    g_ctrl_settings_sel = 0u;
    RebuildScreen28Panel(ctx, base, screen, g_screen28_mode, 0u, /*refresh_scaleform=*/true);
    return;
  }
  if (screen_id == 28u && tag == kKbmOpenSettingsMagic) {
    g_controls_root_sel = static_cast<uint32_t>(sel_idx);
    g_screen28_mode = Screen28Mode::kKbmSettings;
    g_kbm_settings_sel = 0u;
    RebuildScreen28Panel(ctx, base, screen, g_screen28_mode, 0u, /*refresh_scaleform=*/true);
    return;
  }
  if (screen_id == 28u && tag == kKbmOpenBindingsMagic) {
    g_kbm_settings_sel = static_cast<uint32_t>(sel_idx);
    g_screen28_mode = Screen28Mode::kKbmBindings;
    g_kbm_bindings_sel = 0u;
    RebuildScreen28Panel(ctx, base, screen, g_screen28_mode, 0u, /*refresh_scaleform=*/true);
    return;
  }
  if (screen_id == 28u && tag == kKbmResetBindsMagic) {
    crackdown2::KbmInput::Instance().ResetBindingsToDefaults();
    RefreshKbmBindingLabels();
    const uint64_t saved_lr = ctx.lr;
    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);
    ctx.lr = saved_lr;
    return;
  }
  if (screen_id == 28u && tag >= kKbmBindMagicBase &&
      tag < kKbmBindMagicBase + crackdown2::KbmInput::kActionCount) {
    const uint32_t action_idx = tag - kKbmBindMagicBase;
    crackdown2::KbmInput::Instance().StartKeyCapture(
        static_cast<crackdown2::KbmAction>(action_idx));
    RefreshKbmBindingLabels();
    const uint64_t saved_lr = ctx.lr;
    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);
    const auto& s = GetGuestUiStrings();
    if (s.kbm_capture_desc) {
      ctx.r3.u64 = s.kbm_capture_desc;
      sub_828B0368(ctx, base);
    }
    ctx.lr = saved_lr;
    return;
  }

  const uint32_t preset_count = GetMultiOptionPresetCount(tag);
  if (preset_count == 0u) return;

  const uint32_t cur = Load32(item + 12u);
  const uint32_t next = (cur + 1u) % preset_count;
  const uint64_t saved_lr = ctx.lr;
  ctx.r3.u64 = screen;
  ctx.r4.u64 = panel;
  ctx.r5.u64 = item;
  ctx.r6.u64 = next;
  sub_828F16E0(ctx, base);
  ctx.lr = saved_lr;
}

namespace {
std::mutex g_lod_scale_mutex;
uint32_t g_lod_scale_active = 0u;
uint32_t g_lod_scale_orig_bits = 0u;
uint32_t g_lod_scale_scaled_bits = 0u;
float g_lod_scale_orig = 1.0f;

float GetUnscaledLodScale() {
  std::lock_guard<std::mutex> lock(g_lod_scale_mutex);
  if (g_lod_scale_active > 0u) return g_lod_scale_orig;
  return LoadFloat(kGuestLodScaleAddr);
}
}  // namespace

// sub_8266C5C8: Per-frame world cLODClump batch LOD & draw-distance evaluator.
// Divides g_LodDistanceScale (0x8309CF18) by the live Render Distance multiplier so all
// world buildings, props, vehicles, and characters switch LODs & fade out at 1x..8x distance.
// Guard entry/exit with a refcount mutex (never held across __imp__sub_8266C5C8) so overlapping
// callers cannot double-divide or leave 0x8309CF18 corrupted.
REX_HOOK_RAW(sub_8266C5C8) {
  const uint32_t cam_ptr = ctx.r3.u32;
  const uint32_t batch_vec = ctx.r4.u32;
  const uint32_t orig_r1 = ctx.r1.u32;
  const uint64_t orig_lr = ctx.lr;
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  bool entered = false;
  if (mult > 1.0f) {
    float orig_log = 0.0f;
    float scaled_log = 0.0f;
    {
      std::lock_guard<std::mutex> lock(g_lod_scale_mutex);
      if (g_lod_scale_active == 0u) {
        const uint32_t orig_bits = Load32(kGuestLodScaleAddr);
        float orig = 0.0f;
        std::memcpy(&orig, &orig_bits, sizeof(orig));
        if (std::isfinite(orig) && orig > 0.0f) {
          const float scaled = orig / mult;
          uint32_t scaled_bits = 0u;
          std::memcpy(&scaled_bits, &scaled, sizeof(scaled_bits));
          g_lod_scale_orig = orig;
          g_lod_scale_orig_bits = orig_bits;
          g_lod_scale_scaled_bits = scaled_bits;
          Store32(kGuestLodScaleAddr, scaled_bits);
          g_lod_scale_active = 1u;
          entered = true;
          orig_log = orig;
          scaled_log = scaled;
        }
      } else {
        const uint32_t cur_bits = Load32(kGuestLodScaleAddr);
        if (cur_bits != g_lod_scale_scaled_bits) {
          float cur = 0.0f;
          std::memcpy(&cur, &cur_bits, sizeof(cur));
          if (std::isfinite(cur) && cur > 0.0f) {
            const float scaled = cur / mult;
            uint32_t scaled_bits = 0u;
            std::memcpy(&scaled_bits, &scaled, sizeof(scaled_bits));
            g_lod_scale_orig = cur;
            g_lod_scale_orig_bits = cur_bits;
            g_lod_scale_scaled_bits = scaled_bits;
            Store32(kGuestLodScaleAddr, scaled_bits);
          }
        }
        ++g_lod_scale_active;
        entered = true;
        orig_log = g_lod_scale_orig;
        scaled_log = g_lod_scale_orig / mult;
      }
    }

    if (entered) {
      static std::atomic<float> s_logged_mult{1.0f};
      if (s_logged_mult.load(std::memory_order_relaxed) != mult) {
        s_logged_mult.store(mult, std::memory_order_relaxed);
        REXLOG_INFO("RenderDistance: sub_8266C5C8 active mult={:.1f}x (lodScale {:.3f} -> {:.4f})",
                    mult, orig_log, scaled_log);
      }
    }
  }

  __imp__sub_8266C5C8(ctx, base);

  // One-shot diagnostic of the 5 vanilla cLODClump obj_type threshold rows ([0x83800D24]+32..128).
  static std::atomic<bool> s_logged_lod_tbl{false};
  if (!s_logged_lod_tbl.load(std::memory_order_relaxed)) {
    const uint32_t lod_mgr = Load32(0x83800D24u);
    if (lod_mgr && GuestAt(lod_mgr + 132u)) {
      s_logged_lod_tbl.store(true, std::memory_order_relaxed);
      for (uint32_t t = 0; t < 5u; ++t) {
        const uint32_t row = lod_mgr + 32u + t * 20u;
        REXLOG_INFO("RenderDistance: lodTable type={} d=[{:.1f}, {:.1f}, {:.1f}, {:.1f}] band={:.1f}",
                    t, LoadFloat(row + 0u), LoadFloat(row + 4u), LoadFloat(row + 8u),
                    LoadFloat(row + 12u), LoadFloat(row + 16u));
      }
    }
  }

  // Upgrade obj_type==1 proxy clumps locked to LOD2 by sub_82807FC8 (+217 = 2) when Render
  // Distance > 1.0x, using the game's own sub_8266C988 AABB distance check with g_LodDistanceScale
  // still divided by `mult`. Only ever upgrades to a finer available LOD (never downgrades/culls),
  // and leaves blend_a untouched so fade-in/out opacity from loc_8266C740 stays intact.
  //
  // Also eliminate two-LOD overlapping crossfade z-fighting: when sub_8266C5C8 writes two
  // different active LODs with non-zero blend weights (e.g. opaque float3 LOD0 + alpha-fading
  // quantized USHORT4N LOD1, confirmed as the dark triangular wedge in sahadsda-frame2137.rdc
  // event 14225 vs 9402), snap to the dominant LOD using the native single-LOD encoding
  // (blend_a=total, blend_b=0, matching sub_8266C5C8 loc_8266C6B4). Writing blend_b = blend_a
  // caused sub_82669528 to miss the loc_826696F8 fast path (f0 == 1.0 && f31 == 0.0) and hit
  // loc_82669924 (f0 == f31), skipping the OPAQ pass (COLORWRITEENABLE=0xF) and drawing solid
  // walls in the ALPH pass (COLORWRITEENABLE=0x7) so background rt_6958.a outlines ghosted
  // through them in pass 18212 (confirmed in sdad-frame5052.rdc events 17369 & 17498).
  // At mult > 1.0x, break ties in favor of the higher-detail LOD (smaller index) so detail holds
  // across the stretched transition band instead of popping down halfway through.
  if (batch_vec && GuestAt(batch_vec + 16u)) {
    const uint32_t frame_idx = Load32(0x8309CF28u);
    const uint32_t batch_end = Load32(batch_vec);
    const uint32_t batch_beg = batch_vec + 16u;
    if (frame_idx < 2u && batch_end >= batch_beg) {
      const uint32_t obj_count = (batch_end - batch_beg) / 4u;
      const uint32_t slot_off = frame_idx * 800u;
      if (obj_count <= 16384u && GuestAt(batch_beg + obj_count * 4u)) {
        const uint32_t scratch = (orig_r1 > 256u) ? ((orig_r1 - 96u) & ~0xFu) : 0u;
        for (uint32_t i = 0; i < obj_count; ++i) {
          const uint32_t obj = Load32(batch_beg + i * 4u);
          if (!obj || !GuestAt(obj + slot_off + 232u)) continue;
          if (Load8(obj + slot_off + 201u) == 0u) continue;
          const uint32_t r30 = obj + slot_off + 128u;
          uint8_t lod_a = Load8(r30 + 76u);
          uint8_t lod_b = Load8(r30 + 77u);
          const uint8_t blend_a = Load8(r30 + 78u);
          const uint8_t blend_b = Load8(r30 + 79u);
          const bool is_type1 = (Load32(obj + 16u) == 1u);

          if (entered && cam_ptr && scratch && is_type1 &&
              static_cast<int8_t>(lod_a) > 0 && lod_a == lod_b &&
              Load32(r30 + 100u) != 0u) {
            const uint8_t lod_avail = Load8(r30 + 74u);
            if ((lod_avail & ((1u << lod_a) - 1u)) != 0u) {
              const uint32_t out_a_va = scratch + 16u;
              const uint32_t out_b_va = scratch + 20u;
              const uint32_t out_t_va = scratch + 24u;
              Store32(out_a_va, 0xFFFFFFFFu);
              Store32(out_b_va, 0xFFFFFFFFu);
              Store32(out_t_va, 0u);
              ctx.r1.u32 = scratch;
              ctx.r3.u64 = cam_ptr;
              ctx.r4.u64 = obj;
              ctx.r5.u64 = out_a_va;
              ctx.r6.u64 = out_b_va;
              ctx.r7.u64 = out_t_va;
              sub_8266C988(ctx, base);
              ctx.r1.u32 = orig_r1;
              ctx.lr = orig_lr;
              const int32_t eval_a = static_cast<int32_t>(Load32(out_a_va));
              if (eval_a >= 0 && eval_a < static_cast<int32_t>(lod_a)) {
                lod_a = static_cast<uint8_t>(eval_a);
                lod_b = lod_a;
                Store8(r30 + 76u, lod_a);
                Store8(r30 + 77u, lod_b);
                Store8(r30 + 79u, 0u);
              }
            }
          }

          if (static_cast<int8_t>(lod_a) >= 0 && static_cast<int8_t>(lod_b) >= 0 &&
              lod_a != lod_b && blend_a > 0u && blend_b > 0u) {
            const bool pick_a = (mult > 1.0f)
                                    ? ((lod_a != lod_b) ? (lod_a < lod_b) : (blend_a >= blend_b))
                                    : (blend_a >= blend_b);
            const uint8_t winner = pick_a ? lod_a : lod_b;
            const uint8_t total_b = static_cast<uint8_t>(
                std::min<uint32_t>(255u, static_cast<uint32_t>(blend_a) + static_cast<uint32_t>(blend_b)));
            Store8(r30 + 76u, winner);
            Store8(r30 + 77u, winner);
            Store8(r30 + 78u, total_b);
            Store8(r30 + 79u, 0u);
          } else if (static_cast<int8_t>(lod_a) >= 0 && lod_a == lod_b &&
                     blend_a == 255u && blend_b == 255u) {
            Store8(r30 + 79u, 0u);
          }
        }
      }
    }
  }

  if (entered) {
    bool race_seen = false;
    float expected_f = 0.0f;
    float after_f = 0.0f;
    {
      std::lock_guard<std::mutex> lock(g_lod_scale_mutex);
      const uint32_t after_bits = Load32(kGuestLodScaleAddr);
      if (after_bits != g_lod_scale_scaled_bits) {
        race_seen = true;
        expected_f = g_lod_scale_orig / mult;
        std::memcpy(&after_f, &after_bits, sizeof(after_f));
      }
      if (--g_lod_scale_active == 0u && after_bits == g_lod_scale_scaled_bits) {
        Store32(kGuestLodScaleAddr, g_lod_scale_orig_bits);
      }
    }
    if (race_seen) {
      static std::atomic<int> s_lod_race_warn{0};
      if (s_lod_race_warn.fetch_add(1, std::memory_order_relaxed) < 5) {
        REXLOG_WARN("RenderDistance: 0x8309CF18 modified during sub_8266C5C8 ({:.4f} -> {:.4f})",
                    expected_f, after_f);
      }
    }
  }
}

// sub_823D75A8(table, pos): Secondary world distance-fade evaluator (sole caller sub_82650A58).
// Computes a [0, 1] fade from the nearest 2D XZ entry in table+96 (stride 144, count u8 at +296)
// using a hard-coded 150.0m outer cutoff at 0x830AC620. Evaluate natively at mult > 1.0x so the
// outer cutoff scales linearly with Render Distance without mutating 0x8309CF18 or 0x830AC620.
REX_HOOK_RAW(sub_823D75A8) {
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  const uint32_t tbl = ctx.r3.u32;
  const uint32_t pos = ctx.r4.u32;
  if (mult <= 1.0f || !base || !tbl || !pos) {
    __imp__sub_823D75A8(ctx, base);
    return;
  }

  const float g_lod = GetUnscaledLodScale();
  const float c = LoadFloat(0x821149A4u);
  const float outer = LoadFloat(0x830AC620u);
  const float one = LoadFloat(0x8208E84Cu);
  const float zero = LoadFloat(0x820F7680u);
  const float outer_s = outer * mult;
  const float outer_sq = outer_s * outer_s;
  const float band_w_orig = (g_lod * g_lod) * c;
  const float band_w = band_w_orig * mult;
  const float inner = outer_s - band_w;
  const float denom = outer_sq - inner * inner;
  const uint32_t count = Load8(tbl + 296u);
  if (!(outer_s > 0.0f && std::isfinite(outer_sq) && denom > 0.0f && std::isfinite(denom) &&
        std::isfinite(one) && std::isfinite(zero)) ||
      !GuestAt(pos + 12u) || (count > 0u && !GuestAt(tbl + 96u + (count - 1u) * 144u + 12u))) {
    __imp__sub_823D75A8(ctx, base);
    return;
  }

  const float px = LoadFloat(pos + 0u);
  const float pz = LoadFloat(pos + 8u);
  float min_d2 = outer_sq;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t entry = tbl + 96u + i * 144u;
    const float dx = px - LoadFloat(entry + 0u);
    const float dz = pz - LoadFloat(entry + 8u);
    const float d2 = dx * dx + dz * dz;
    if (d2 < min_d2) min_d2 = d2;
  }

  float t = (outer_sq - min_d2) * (one / denom);
  if (!std::isfinite(t) || t < zero) {
    t = zero;
  } else if (t > one) {
    t = one;
  }

  static std::atomic<float> s_logged_fade_mult{1.0f};
  if (s_logged_fade_mult.load(std::memory_order_relaxed) != mult) {
    s_logged_fade_mult.store(mult, std::memory_order_relaxed);
    REXLOG_INFO(
        "RenderDistance: sub_823D75A8 active mult={:.1f}x (outer {:.1f}->{:.1f}, "
        "band {:.2f}->{:.2f}, g_lod={:.3f}, c={:.3f}, one={:.2f}, zero={:.2f}, count={})",
        mult, outer, outer_s, band_w_orig, band_w, g_lod, c, one, zero, count);
  }

  ctx.f1.f64 = static_cast<double>(t);
}

// sub_82710D28: Orb / collectable per-entity visibility radius check (*(float*)(this + 328)).
REX_HOOK_RAW(sub_82710D28) {
  const uint32_t self = ctx.r3.u32;
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (self && mult > 1.0f) {
    const float orig_r = LoadFloat(self + 328u);
    if (orig_r > 0.0f) {
      StoreFloat(self + 328u, orig_r * mult);
      __imp__sub_82710D28(ctx, base);
      StoreFloat(self + 328u, orig_r);
      return;
    }
  }
  __imp__sub_82710D28(ctx, base);
}

namespace {
constexpr uint32_t kZonePoolKeyAddrs[3] = {
    0x82155734u,  // -> zm + 4480 (active loaded list zm + 2480 cap in sub_82212960)
    0x8215576Cu,  // -> zm + 4484 ("Ren_" render zone list zm + 2160 cap)
    0x821557A4u,  // -> zm + 4488 (pre-request cap in sub_82212960 & sub_823AB9D8)
};
constexpr uint32_t kZonePoolZmOffsets[3] = {4480u, 4484u, 4488u};
constexpr uint32_t kMaxRenZonePoolSlots = 12u;   // Ren_LOD3 (stays safely inside 64-byte stack array in sub_82211760)
constexpr uint32_t kMaxLod1ZonePoolSlots = 56u;  // Ren_LOD1 (~155MB, leaves ~33MB free in 512MB physical heap)
constexpr uint32_t kMaxPhyZonePoolSlots = 60u;   // Phy_cStaticEnvironment (virtual heap; keeps zm+4488 >= zm+4480)
constexpr uint64_t kMaxLod1ZonePoolExtraBytes = 136ull * 1024ull * 1024ull;
constexpr uint64_t kMaxPhyZonePoolExtraBytes = 40ull * 1024ull * 1024ull;

std::atomic<uint32_t> g_zone_pool_orig_slots[3] = {};
std::atomic<uint32_t> g_zone_pool_slots[3] = {};
thread_local uint32_t g_zone_pool_vas[3] = {};
thread_local bool g_in_zone_pool_init = false;

std::string ReadPoolNameAscii(uint32_t pool_va) {
  std::string out;
  out.reserve(24);
  for (uint32_t i = 0; i < 24u; ++i) {
    const uint32_t hi = Load8(pool_va + 12u + i * 2u);
    const uint32_t lo = Load8(pool_va + 13u + i * 2u);
    const uint32_t ch = (hi << 8) | lo;
    if (ch == 0u) break;
    out.push_back((ch >= 32u && ch < 127u) ? static_cast<char>(ch) : '?');
  }
  return out;
}

uint32_t GetDesiredPoolSlots(int pool_idx, uint32_t orig_slots, uint32_t alloc_slots, float mult) {
  if (orig_slots == 0u || alloc_slots == 0u) return 0u;
  if (mult <= 1.0f) return std::min(orig_slots, alloc_slots);  // DEFAULT (vanilla)
  uint32_t target = alloc_slots;
  if (pool_idx == 0) {
    // Ren_LOD1_cStaticEnvironm: scales high-poly building coverage with Render Distance.
    if (mult <= 2.0f) {
      target = std::max(orig_slots, orig_slots * 2u);  // 9 -> 18
    } else if (mult <= 4.0f) {
      target = std::max(orig_slots, orig_slots * 4u);  // 9 -> 36
    } else if (mult <= 6.0f) {
      target = std::max(orig_slots, 46u);              // 9 -> 46
    }
  } else if (pool_idx == 2) {
    // Phy_cStaticEnvironment: keep pre-request cap (zm+4488) at or above Ren_LOD1 (zm+4480).
    if (mult <= 2.0f) {
      target = std::max(orig_slots, static_cast<uint32_t>(std::ceil(static_cast<double>(orig_slots) * 1.6)));  // 18 -> 29
    } else if (mult <= 4.0f) {
      target = std::max(orig_slots, 44u);
    } else if (mult <= 6.0f) {
      target = std::max(orig_slots, 52u);
    }
  } else {
    if (mult <= 2.0f) {
      target = std::max(orig_slots, static_cast<uint32_t>(std::ceil(static_cast<double>(orig_slots) * 1.6)));
    } else if (mult <= 4.0f) {
      target = std::max(orig_slots, orig_slots * 2u);
    }
  }
  return std::min(target, alloc_slots);
}

void ApplyDesiredMaxZones(uint32_t zm, float mult) {
  if (!zm) return;
  const uint32_t cur_4504 = Load32(zm + 4504u);
  const uint32_t end_2480 = Load32(zm + 2464u);
  const uint32_t beg_2480 = zm + 2480u;
  const uint32_t cnt_2480 = (end_2480 >= beg_2480 && ((end_2480 - beg_2480) / 4u) <= 500u)
                                ? ((end_2480 - beg_2480) / 4u)
                                : 0u;
  for (int i = 0; i < 3; ++i) {
    const uint32_t orig = g_zone_pool_orig_slots[i].load(std::memory_order_acquire);
    const uint32_t alloc = g_zone_pool_slots[i].load(std::memory_order_acquire);
    if (orig == 0u || alloc == 0u) continue;
    const uint32_t desired = GetDesiredPoolSlots(i, orig, alloc, mult);
    const uint32_t off = kZonePoolZmOffsets[i];
    const uint32_t cur_max = Load32(zm + off);
    // Never shrink a live cZoneManager pool cap below active/loaded zones mid-session.
    uint32_t next = desired;
    if (next < cur_max && (cur_4504 > 0u || cnt_2480 > 0u)) {
      uint32_t min_live = next;
      if (i == 0 || i == 2) min_live = std::max(min_live, cnt_2480);
      if (i == 1) min_live = std::max(min_live, cur_4504);
      next = std::min(alloc, std::max(cur_max, min_live));
    }
    if (next > 0u && cur_max != next) {
      Store32(zm + off, next);
    }
  }
}
}  // namespace

// sub_82750828 / sub_8274FB48: expand the 3 cZoneManager streaming resource pools
// (0x82155734 -> zm+4480, 0x8215576C "Ren_" -> zm+4484, 0x821557A4 -> zm+4488) BEFORE allocating
// their slot backing buffers so raising zm+4480/4484/4488 never starves the pools.
// Budget-checked per pool to stay safely inside guest RAM.
REX_HOOK_RAW(sub_82750828) {
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_lr = ctx.lr;
  for (int i = 0; i < 3; ++i) {
    ctx.r3.u64 = kZonePoolKeyAddrs[i];
    sub_82750240(ctx, base);
    g_zone_pool_vas[i] = ctx.r3.u32;
  }
  ctx.r3.u64 = saved_r3;
  ctx.lr = saved_lr;

  g_in_zone_pool_init = true;
  __imp__sub_82750828(ctx, base);
  g_in_zone_pool_init = false;
  for (int i = 0; i < 3; ++i) g_zone_pool_vas[i] = 0u;
}

REX_HOOK_RAW(sub_8274FB48) {
  const uint32_t pool_va = ctx.r3.u32;
  const uint32_t orig_slots = ctx.r4.u32;
  if (!g_in_zone_pool_init) {
    __imp__sub_8274FB48(ctx, base);
    return;
  }

  int pool_idx = -1;
  for (int i = 0; i < 3; ++i) {
    if (g_zone_pool_vas[i] != 0u && pool_va == g_zone_pool_vas[i]) {
      pool_idx = i;
      break;
    }
  }

  const uint32_t slot_bytes = Load32(pool_va + 8u);
  uint32_t target_slots = orig_slots;
  if (pool_idx == 1) {
    if (orig_slots > 0u && orig_slots < kMaxRenZonePoolSlots && slot_bytes > 0u) {
      if (slot_bytes <= 12u * 1024u * 1024u) {
        target_slots = kMaxRenZonePoolSlots;
      } else if (slot_bytes <= 20u * 1024u * 1024u) {
        target_slots = std::max(orig_slots, 8u);
      } else if (slot_bytes <= 32u * 1024u * 1024u) {
        target_slots = std::max(orig_slots, 6u);
      }
    }
  } else if ((pool_idx == 0 || pool_idx == 2) && orig_slots > 0u && slot_bytes > 0u) {
    const uint32_t max_slots = (pool_idx == 0) ? kMaxLod1ZonePoolSlots : kMaxPhyZonePoolSlots;
    const uint64_t max_extra_bytes = (pool_idx == 0) ? kMaxLod1ZonePoolExtraBytes : kMaxPhyZonePoolExtraBytes;
    const uint32_t max_extra_slots =
        static_cast<uint32_t>(max_extra_bytes / static_cast<uint64_t>(slot_bytes));
    target_slots = std::max(orig_slots, std::min(max_slots, orig_slots + max_extra_slots));
  }

  ctx.r4.u64 = target_slots;
  __imp__sub_8274FB48(ctx, base);

  const uint32_t arr_va = Load32(pool_va + 0u);
  const uint32_t actual_slots = Load32(pool_va + 4u);
  uint32_t nonnull = 0u;
  uint32_t first_slot = 0u;
  uint32_t last_slot = 0u;
  if (arr_va) {
    for (uint32_t i = 0; i < actual_slots; ++i) {
      const uint32_t p = Load32(arr_va + i * 8u);
      if (p != 0u) {
        if (!first_slot) first_slot = p;
        last_slot = p;
        ++nonnull;
      }
    }
  }
  if (pool_idx >= 0) {
    g_zone_pool_orig_slots[pool_idx].store(orig_slots, std::memory_order_release);
    g_zone_pool_slots[pool_idx].store(nonnull, std::memory_order_release);
  }
  REXLOG_INFO(
      "RenderDistance: cZone pool idx={} name='{}' key=0x{:08X} slots {} -> {} "
      "(slot={}KB, total={}MB, nonnull={}/{}, pool=0x{:08X}, range=0x{:08X}..0x{:08X})",
      pool_idx, ReadPoolNameAscii(pool_va),
      pool_idx >= 0 ? kZonePoolKeyAddrs[pool_idx] : 0u,
      orig_slots, actual_slots, slot_bytes / 1024u,
      (static_cast<uint64_t>(actual_slots) * slot_bytes) / (1024ull * 1024ull),
      nonnull, actual_slots, pool_va, first_slot, last_slot);
}

// sub_8220C968: mirrors pool->4 into zm + 4480/4484/4488 after sub_82750828 finishes.
// Immediately clamp them to the active Render Distance preset so 1X stays vanilla.
REX_HOOK_RAW(sub_8220C968) {
  __imp__sub_8220C968(ctx, base);
  const uint32_t zm = Load32(0x83801548u);
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  ApplyDesiredMaxZones(zm, mult);
}

// sub_82212960: Ren_LOD1_cStaticEnvironm streaming manager.
// Vanilla allocates two 32-byte stack arrays (r1+128[32] and r1+160[32]), which overflow if
// zm+4480 (Ren_LOD1 pool cap) or zm+2480 active count exceeds 32. Dispatch straight to
// __imp__sub_82212960 whenever both are <= 32 (vanilla 1X/2X), and otherwise run a faithful
// heap-vector version supporting up to 490 pointers in zm+2480..4480.
REX_HOOK_RAW(sub_82212960) {
  const uint32_t zm = ctx.r3.u32;
  const uint8_t flag_b = ctx.r4.u8;
  if (!zm || !GuestAt(zm + 4512u)) {
    __imp__sub_82212960(ctx, base);
    return;
  }
  const uint32_t max_z0_chk = Load32(zm + 4480u);
  const uint32_t end_2480_chk = Load32(zm + 2464u);
  const uint32_t beg_2480_chk = zm + 2480u;
  const uint32_t cnt_2480_chk = (end_2480_chk >= beg_2480_chk) ? ((end_2480_chk - beg_2480_chk) / 4u) : 0u;
  if (max_z0_chk <= 32u && cnt_2480_chk <= 32u) {
    __imp__sub_82212960(ctx, base);
    return;
  }

  // Restore caller's full PPCContext (including r14..r31, f14..f31, lr) on every exit path.
  using CtxT = std::remove_reference_t<decltype(ctx)>;
  struct CtxRestoreGuard {
    CtxT& dst;
    CtxT saved;
    ~CtxRestoreGuard() { dst = saved; }
  } ctx_guard{ctx, ctx};

  const uint32_t g_world_init = Load32(0x83800F88u);
  const uint8_t r19 = (flag_b != 0u || (g_world_init != 0u && Load32(g_world_init + 4072u) != 0u)) ? 1u : 0u;
  if (g_world_init != 0u) {
    ctx.r3.u64 = zm;
    ctx.r4.u64 = flag_b;
    ctx.r5.u64 = r19;
    sub_82211760(ctx, base);
  }

  const uint32_t zm2480_end_ptr = zm + 2464u;
  const uint32_t zm2480_beg = zm + 2480u;
  auto sort_2480 = [&]() {
    const uint32_t end_va = Load32(zm2480_end_ptr);
    if (end_va < zm2480_beg) return;
    const int32_t cnt = static_cast<int32_t>((end_va - zm2480_beg) / 4u);
    ctx.r3.u64 = zm2480_beg;
    ctx.r4.u64 = end_va;
    ctx.r5.s64 = cnt;
    ctx.r6.u64 = 0u;
    sub_822134F8(ctx, base);
  };
  auto call_vtbl1 = [&](uint32_t obj_608, uint32_t arg) -> int32_t {
    const uint32_t vtbl = Load32(obj_608);
    if (!vtbl) return 0;
    const uint32_t fn = Load32(vtbl + 4u);
    if (!fn) return 0;
    ctx.r3.u64 = obj_608;
    ctx.r4.u64 = arg;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(fn);
    return ctx.r3.s32;
  };
  auto get_time_ms = [&]() -> uint32_t {
    if (Load8(0x83800FB9u) != 0u) return Load32(0x8377ADD0u);
    sub_82954E48(ctx, base);
    return ctx.r3.u32;
  };

  const float f30 = LoadFloat(0x8208E84Cu);  // lis -32247 / lfs -6068
  const float f31 = LoadFloat(0x820F8CE4u);  // lis -32240 / addi -29568 / lfs 100
  const float f_min = LoadFloat(0x832A5D84u);
  const float f_max = LoadFloat(0x832A5D88u);

  auto set_obj_fade = [&](uint32_t z, uint32_t val192, float f_alpha) {
    const uint32_t slot_idx = Load32(0x83800D28u);
    const uint32_t base_obj = Load32(z + 244u);
    const uint32_t e = base_obj + slot_idx * 800u;
    Store32(e + 192u, val192);
    const int64_t a64 = static_cast<int64_t>(static_cast<double>(f_alpha) * static_cast<double>(f31));
    Store8(e + 203u, static_cast<uint8_t>(a64 & 0xFF));
    Store32(base_obj + 8u, Load32(base_obj + 8u) | 0x00020000u);
  };
  auto set_obj_fade_raw = [&](uint32_t z, uint32_t val192, uint8_t b203) {
    const uint32_t slot_idx = Load32(0x83800D28u);
    const uint32_t base_obj = Load32(z + 244u);
    const uint32_t e = base_obj + slot_idx * 800u;
    Store32(e + 192u, val192);
    Store8(e + 203u, b203);
    Store32(base_obj + 8u, Load32(base_obj + 8u) | 0x00020000u);
  };
  auto check_can_fade = [&](uint32_t z) -> bool {
    const uint32_t gw = Load32(0x83800F88u);
    bool ok = false;
    if (gw != 0u) {
      const uint32_t cam = Load32(gw + 3864u);
      if (cam != 0u) {
        const uint32_t e = Load32(z + 244u) + Load32(0x83800D28u) * 800u;
        if (Load8(e + 216u) != 0u) {
          ctx.r3.u64 = z;
          ctx.r4.u64 = cam;
          sub_8230B110(ctx, base);
          ok = (ctx.r3.u8 != 0u);
        }
      }
    }
    const uint32_t e2 = Load32(z + 244u) + Load32(0x83800D28u) * 800u;
    return ok && (Load8(e2 + 216u) != 0u);
  };

  sort_2480();

  int32_t idx = 0;
  for (;;) {
    const uint32_t end_va = Load32(zm2480_end_ptr);
    if (end_va < zm2480_beg) break;
    const uint32_t cnt = (end_va - zm2480_beg) / 4u;
    if (idx < 0) idx = 0;
    if (static_cast<uint32_t>(idx) >= cnt) break;

    const uint32_t entry_va = zm2480_beg + static_cast<uint32_t>(idx) * 4u;
    uint32_t z = Load32(entry_va);
    const uint32_t st = Load32(z + 636u);
    if (st == 4u) {
      const uint32_t dur = Load32(zm + 4496u);
      if (check_can_fade(z) && r19 == 0u && (get_time_ms() - Load32(z + 632u)) <= dur) {
        const uint32_t elapsed = get_time_ms() - Load32(z + 632u);
        float t = static_cast<float>(elapsed) / static_cast<float>(dur);
        if (t > f_max) t = f_max;
        else if (t < f_min) t = f_min;
        set_obj_fade(z, 2u, t);
        ++idx;
      } else {
        const uint32_t p628 = Load32(z + 628u);
        const uint32_t repl = p628 ? (p628 - 620u) : 0u;
        const uint32_t cur_end = Load32(zm2480_end_ptr);
        if (entry_va == cur_end) {
          Store32(zm2480_end_ptr, cur_end - 4u);
        } else {
          const uint32_t next_va = entry_va + 4u;
          const int32_t rem = static_cast<int32_t>(cur_end - next_va) / 4;
          if (rem > 0) {
            std::memmove(GuestAt(entry_va), GuestAt(next_va), static_cast<size_t>(rem) * 4u);
          }
          Store32(zm2480_end_ptr, entry_va + static_cast<uint32_t>(rem > 0 ? rem : 0) * 4u);
        }
        ctx.r3.u64 = z + 620u;
        sub_828076F8(ctx, base);
        set_obj_fade(z, 0u, f_max);
        if (repl != 0u) {
          if (call_vtbl1(repl + 608u, 2u) == 7) {
            ctx.r3.u64 = repl;
            ctx.r4.u64 = flag_b;
            sub_8280A188(ctx, base);
          }
          const uint32_t push_end = Load32(zm2480_end_ptr);
          if (push_end >= zm2480_beg && push_end < zm + 4480u) {
            Store32(push_end, repl);
            Store32(zm2480_end_ptr, push_end + 4u);
          }
          set_obj_fade(repl, 0u, f_max);
          if (call_vtbl1(repl + 608u, 2u) == 0) {
            ctx.r3.u64 = repl + 620u;
            sub_828076F8(ctx, base);
          }
        }
        // Vanilla falls through to loc_82212F44 with the ORIGINAL zone (r30), idx unchanged.
      }
    } else if (st == 2u) {
      if (check_can_fade(z) && r19 == 0u) {
        const uint32_t dur = Load32(zm + 4492u);
        const uint32_t elapsed = get_time_ms() - Load32(z + 632u);
        float t = static_cast<float>(elapsed) / static_cast<float>(dur);
        if (t > f_max) t = f_max;
        else if (t < f_min) t = f_min;
        if (t == f30) {
          ctx.r3.u64 = z + 620u;
          sub_828076F8(ctx, base);
          set_obj_fade(z, 0u, f_max);
        } else {
          set_obj_fade(z, 1u, t);
        }
      } else {
        // loc_82212EB8
        set_obj_fade(z, 0u, f_max);
        ctx.r3.u64 = z + 620u;
        sub_828076F8(ctx, base);
      }
      ++idx;
    } else if (st == 5u) {
      ++idx;
    } else {
      set_obj_fade(z, 0u, f_max);
      ++idx;
    }

    // loc_82212F44
    if (Load32(z + 636u) == 1u) {
      if (call_vtbl1(z + 608u, 2u) == 0) {
        ctx.r3.u64 = z + 620u;
        sub_828076F8(ctx, base);
        set_obj_fade_raw(z, 1u, 0u);
        const uint32_t e = Load32(z + 244u) + Load32(0x83800D28u) * 800u;
        if (Load8(e + 216u) == 0u && Load32(z + 636u) == 2u) {
          --idx;
        }
      } else if (call_vtbl1(z + 608u, 2u) == 7) {
        const uint32_t cur_end = Load32(zm2480_end_ptr);
        for (uint32_t p = zm2480_beg; p < cur_end; p += 4u) {
          if (Load32(p) == z) {
            ctx.r3.u64 = zm2480_end_ptr;
            ctx.r4.u64 = p;
            sub_828317E0(ctx, base);
            break;
          }
        }
      }
    }
  }

  sort_2480();

  const uint32_t zm128_end_ptr = zm + 128u;
  const uint32_t zm128_beg = zm + 144u;
  if (Load8(zm + 4510u) == 0u) {
    const uint32_t end_128 = Load32(zm128_end_ptr);
    if (end_128 >= zm128_beg) {
      const uint32_t cnt_128 = (end_128 - zm128_beg) / 4u;
      ctx.r3.u64 = zm128_beg;
      ctx.r4.u64 = end_128;
      ctx.r5.s64 = static_cast<int32_t>(cnt_128);
      ctx.r6.u64 = 0u;
      sub_8236AB90(ctx, base);

      const uint32_t end_128_after = Load32(zm128_end_ptr);
      const uint32_t cnt_after = (end_128_after >= zm128_beg) ? ((end_128_after - zm128_beg) / 4u) : 0u;
      const uint32_t pre_n = std::min(Load32(zm + 4488u), cnt_after);
      for (uint32_t i = 0; i < pre_n; ++i) {
        const uint32_t z = Load32(zm128_beg + i * 4u);
        if (z != 0u && (Load8(z + 121u) & 1u) == 0u) {
          ctx.r3.u64 = z;
          ctx.r4.u64 = flag_b;
          sub_8280A120(ctx, base);
        }
      }
    }
  }

  {
    const uint32_t end_128 = Load32(zm128_end_ptr);
    if (end_128 >= zm128_beg) {
      ctx.r3.u64 = zm128_beg;
      ctx.r4.u64 = end_128;
      ctx.r5.s64 = static_cast<int32_t>((end_128 - zm128_beg) / 4u);
      ctx.r6.u64 = 0u;
      sub_822134F8(ctx, base);
    }
  }

  const uint32_t end_2480_fin = Load32(zm2480_end_ptr);
  const uint32_t end_128_fin = Load32(zm128_end_ptr);
  const uint32_t cnt_2480 = (end_2480_fin >= zm2480_beg) ? ((end_2480_fin - zm2480_beg) / 4u) : 0u;
  const uint32_t cnt_128 = (end_128_fin >= zm128_beg) ? ((end_128_fin - zm128_beg) / 4u) : 0u;
  const uint32_t max_z0 = Load32(zm + 4480u);
  const uint32_t lim = std::min(max_z0, cnt_128);

  static std::atomic<uint32_t> s_logged_hwm{0u};
  if (cnt_2480 > s_logged_hwm.load(std::memory_order_relaxed) + 4u && cnt_2480 >= 24u) {
    s_logged_hwm.store(cnt_2480, std::memory_order_relaxed);
    REXLOG_INFO("RenderDistance: sub_82212960 (expanded) cnt_2480={}/{} cnt_128={} max_z2={} f=[{:.3f},{:.3f},{:.3f},{:.3f}]",
                cnt_2480, max_z0, cnt_128, Load32(zm + 4488u), f30, f31, f_min, f_max);
  }

  if (lim == 0u) return;

  thread_local std::vector<uint8_t> in_cand;
  thread_local std::vector<uint8_t> evictable;
  in_cand.assign(lim, 0u);
  evictable.assign(cnt_2480, 0u);

  for (uint32_t i = 0; i < cnt_2480; ++i) {
    const uint32_t z = Load32(zm2480_beg + i * 4u);
    const uint32_t p628 = Load32(z + 628u);
    const uint32_t match_z = (p628 != 0u && p628 != 620u) ? (p628 - 620u) : z;
    uint8_t can_evict = 1u;
    for (uint32_t j = 0; j < lim; ++j) {
      if (match_z == Load32(zm128_beg + j * 4u)) {
        can_evict = 0u;
        in_cand[j] = 1u;
      }
    }
    const uint32_t p680 = Load32(z + 680u);
    const uint32_t res_va = p680 ? Load32(p680 + 132u) : 0u;
    const uint32_t r10 = res_va ? Load32(res_va + 364u) : 0xFFFFFFFFu;
    const uint32_t st636 = Load32(z + 636u);
    evictable[i] = (can_evict != 0u && p628 == 0u && (r10 == 0u || r10 == 2u) && st636 <= 3u) ? 1u : 0u;
  }

  uint32_t evict_cursor = 0u;
  constexpr uint32_t kZoneEvictMagic = 0xEEEEEEEEu;
  constexpr uint32_t kZonePoolCs = 0x8320536Cu;
  constexpr uint32_t kMaxZm2480VecCap = 490u;

  for (uint32_t j = 0; j < lim; ++j) {
    if (in_cand[j] != 0u) continue;
    const uint32_t z = Load32(zm128_beg + j * 4u);
    if (!z || Load32(z + 628u) != 0u || Load32(z + 636u) == 5u) continue;
    const uint32_t p680 = Load32(z + 680u);
    if (p680 != 0u) {
      const uint32_t res = Load32(p680 + 132u);
      if (res != 0u) {
        const uint32_t st364 = Load32(res + 364u);
        if (st364 == 6u || st364 == 8u) continue;
      }
    }
    const uint32_t cur_end = Load32(zm2480_end_ptr);
    const uint32_t cur_cnt = (cur_end >= zm2480_beg) ? ((cur_end - zm2480_beg) / 4u) : 0u;
    const uint32_t cap_now = std::min(Load32(zm + 4480u), kMaxZm2480VecCap);
    if (cur_cnt < cap_now) {
      Store32(z + 632u, 0u);
      Store32(z + 624u, 0u);
      Store32(z + 636u, 1u);
      Store32(z + 628u, 0u);
      if (call_vtbl1(z + 608u, 2u) == 7) {
        ctx.r3.u64 = z;
        ctx.r4.u64 = flag_b;
        sub_8280A188(ctx, base);
      }
      if (call_vtbl1(z + 608u, 2u) == 0) {
        ctx.r3.u64 = z + 620u;
        sub_828076F8(ctx, base);
      }
      if (cur_end >= zm2480_beg && cur_end < zm + 4480u) {
        Store32(cur_end, z);
        Store32(zm2480_end_ptr, cur_end + 4u);
      }
      continue;
    }

    uint32_t victim = 0u;
    uint32_t victim_idx = 0u;
    uint32_t stolen_slot = 0u;
    while (evict_cursor < cnt_2480 && victim == 0u) {
      if (evictable[evict_cursor] != 0u) {
        ctx.r3.u64 = kZonePoolCs;
        __imp__RtlEnterCriticalSection(ctx, base);
        const uint32_t cand = Load32(zm2480_beg + evict_cursor * 4u);
        const uint32_t c_p680 = Load32(cand + 680u);
        const uint32_t c_res = c_p680 ? Load32(c_p680 + 132u) : 0u;
        const uint32_t c_st = c_res ? Load32(c_res + 364u) : 0xFFFFFFFFu;
        if (c_st == 2u) {
          ctx.r3.u64 = c_res;
          sub_82750020(ctx, base);
          stolen_slot = ctx.r3.u32;
          Store32(c_res + 364u, 6u);
          Store32(stolen_slot + 4u, kZoneEvictMagic);
          victim = cand;
          victim_idx = evict_cursor;
        } else if (c_st == 0u) {
          victim = cand;
          victim_idx = evict_cursor;
        }
        ctx.r3.u64 = kZonePoolCs;
        __imp__RtlLeaveCriticalSection(ctx, base);
      }
      ++evict_cursor;
    }
    if (victim == 0u) continue;
    if (stolen_slot != 0u) {
      Store32(victim + 624u, 0u);
      Store32(victim + 628u, 0u);
      Store32(victim + 632u, 0u);
      Store32(victim + 636u, 0u);
      Store32(z + 624u, 0u);
      Store32(z + 636u, 1u);
      Store32(z + 632u, 0u);
      Store32(z + 628u, 0u);
      ctx.r3.u64 = Load32(Load32(z + 680u) + 132u);
      ctx.r4.u64 = stolen_slot;
      ctx.r5.u64 = flag_b;
      sub_827500F0(ctx, base);
      Store32(zm2480_beg + victim_idx * 4u, z);
    } else {
      ctx.r3.u64 = victim + 620u;
      ctx.r4.u64 = z + 620u;
      sub_82807608(ctx, base);
      Store32(z + 628u, 0u);
      Store32(z + 632u, 0u);
      Store32(z + 636u, 1u);
      Store32(z + 624u, victim + 620u);
    }
  }
}

// sub_821EA3B0(out_streamers, out_count):
// Populates the active player cZone streamer entries (stride 32: +0..15 pos, +16 radius,
// +20 camera, +24/+25 flags). Scaling +16 expands the real spatial query radius in sub_823A2C80
// and the positive priority/active-zone checks in sub_8228CA50 / sub_828094D8 (which use MAX
// priority, higher = closer; dividing sub_828094D8's arg was previously inverted).
// Also keeps zm + 4480/4484/4488 synced to Render Distance, strictly <= allocated pool slots.
REX_HOOK_RAW(sub_821EA3B0) {
  const uint32_t out_streamers = ctx.r3.u32;
  const uint32_t out_count_ptr = ctx.r4.u32;
  __imp__sub_821EA3B0(ctx, base);
  if (!out_streamers || !out_count_ptr) return;

  const uint32_t count = Load32(out_count_ptr);
  if (count == 0u || count > 8u) return;

  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  // Cap cZone radius expansion at 4x to avoid thrashing the expanded 8..12 zone slots.
  const float zone_mult = std::min(mult, 4.0f);
  const float orig_r = LoadFloat(out_streamers + 16u);
  if (zone_mult > 1.0f) {
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t addr = out_streamers + i * 32u + 16u;
      const float r = LoadFloat(addr);
      if (r > 0.0f && std::isfinite(r)) {
        StoreFloat(addr, r * zone_mult);
      }
    }
  }

  const uint32_t zm = Load32(0x83801548u);
  ApplyDesiredMaxZones(zm, mult);
  const uint32_t max_z0 = zm ? Load32(zm + 4480u) : 0u;
  const uint32_t max_z1 = zm ? Load32(zm + 4484u) : 0u;
  const uint32_t max_z2 = zm ? Load32(zm + 4488u) : 0u;
  const uint32_t cur_z = zm ? Load32(zm + 4504u) : 0u;
  static std::atomic<float> s_logged_zone_mult{-1.0f};
  static std::atomic<uint32_t> s_logged_zone_hwm{0u};
  const bool mult_changed = (s_logged_zone_mult.load(std::memory_order_relaxed) != mult);
  const uint32_t prev_hwm = s_logged_zone_hwm.load(std::memory_order_relaxed);
  const bool new_hwm = (cur_z > prev_hwm && (cur_z >= prev_hwm + 2u || (prev_hwm <= 5u && cur_z > 5u)));
  if (mult_changed || new_hwm) {
    if (mult_changed) s_logged_zone_mult.store(mult, std::memory_order_relaxed);
    if (cur_z > prev_hwm) s_logged_zone_hwm.store(cur_z, std::memory_order_relaxed);
    auto vec_count = [&](uint32_t end_off) -> uint32_t {
      if (!zm) return 0u;
      const uint32_t v_end = Load32(zm + end_off);
      const uint32_t v_beg = zm + end_off + 16u;
      return (v_end >= v_beg) ? ((v_end - v_beg) / 4u) : 0u;
    };
    REXLOG_INFO(
        "RenderDistance: cZone streamer sub_821EA3B0 mult={:.1f}x zoneMult={:.1f}x "
        "radius {:.1f} -> {:.1f} (cur={} max=[{},{},{}] pool=[{},{},{}] lists=[128={},2480={},2160={}])",
        mult, zone_mult, orig_r, orig_r * zone_mult, cur_z, max_z0, max_z1, max_z2,
        g_zone_pool_slots[0].load(std::memory_order_acquire),
        g_zone_pool_slots[1].load(std::memory_order_acquire),
        g_zone_pool_slots[2].load(std::memory_order_acquire),
        vec_count(128u), vec_count(2464u), vec_count(2144u));
  }
}

namespace {
thread_local uint32_t g_crowd_1748_addr = 0u;
thread_local float g_crowd_1748_orig = 1.0f;
thread_local uint32_t g_type3_1748_addr = 0u;
thread_local float g_type3_1748_orig = 1.0f;
thread_local uint32_t g_bldg_1748_addr = 0u;
thread_local float g_bldg_1748_orig = 1.0f;
thread_local uint32_t g_emit_1748_addr = 0u;
thread_local float g_emit_1748_orig = 1.0f;

bool IsSub1748Scaled(uint32_t addr) {
  return addr != 0u && (addr == g_crowd_1748_addr || addr == g_type3_1748_addr ||
                        addr == g_bldg_1748_addr || addr == g_emit_1748_addr);
}
}  // namespace

// sub_825E1ED8: DO NOT mutate *(float*)0x830AC620! That .data global is shared by 11 functions
// across threads, including sub_821EA3A0 (cZone streamer default radius), sub_823D75A8 (world
// distance-fade), sub_823DA008 (which can persist the raised value), sub_823D8068, sub_826736C8,
// sub_8227E948, sub_82674228, and sub_82674330.
// Scale only sub + 1748 temporarily via sub_82295DC0 (caller 0x825E27E0) and restore on return.
REX_HOOK_RAW(sub_825E1ED8) {
  __imp__sub_825E1ED8(ctx, base);
  if (g_emit_1748_addr != 0u) {
    StoreFloat(g_emit_1748_addr, g_emit_1748_orig);
    g_emit_1748_addr = 0u;
  }
}

// sub_82295DC0: returns the player/vehicle sub-object whose +1748 float scales:
//   - Promoted crowd NPC / car distance^2 & LOD bucket selection in sub_825EA670 (lr 0x825EA6F4)
//   - obj_type==3 distance scale global 0x8309D02C in sub_82661878 (lr 0x8266191C)
//   - Building/obj_type==3 LOD 0..4 detail scale global 0x8309D3AC in sub_8265EDC8 (lr 0x8265EE38)
//   - Spatial emitter/detail distance^2 cull in sub_825E1ED8 (lr 0x825E27E0, squared by caller)
// Scale +1748 by 1/(mult^2) for crowd and 1/mult for linear callers (sub_82661878, sub_8265EDC8,
// and sub_825E1ED8 which squares f0 itself), restoring immediately when each caller returns.
REX_HOOK_RAW(sub_82295DC0) {
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  __imp__sub_82295DC0(ctx, base);
  const uint32_t sub = ctx.r3.u32;
  if (!sub) return;
  const uint32_t addr = sub + 1748u;

  if (caller == 0x825EA6F4u && g_crowd_1748_addr == 0u && !IsSub1748Scaled(addr)) {
    const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
    if (mult > 1.0f) {
      const float orig = LoadFloat(addr);
      if (orig > 0.0f && std::isfinite(orig)) {
        g_crowd_1748_addr = addr;
        g_crowd_1748_orig = orig;
        StoreFloat(addr, orig / (mult * mult));
      }
    }
  } else if (caller == 0x8266191Cu) {
    const float p1748 = LoadFloat(addr);
    const float t3_thresh = LoadFloat(0x832B6D30u);
    static std::atomic<bool> s_logged_dist_globals{false};
    if (!s_logged_dist_globals.exchange(true, std::memory_order_relaxed)) {
      const float crowd_val = LoadFloat(0x830AC620u);
      const uint32_t cm = 0x8384C7A8u;
      REXLOG_INFO(
          "RenderDistance: live thresholds p1748={:.4f} type3_thresh={:.2f} "
          "crowd_0x830AC620={:.2f} mgr84C7A8=[+68={:.1f} +76={:.1f} +80={:.1f} +336={:.1f}]",
          p1748, t3_thresh, crowd_val, LoadFloat(cm + 68u), LoadFloat(cm + 76u),
          LoadFloat(cm + 80u), LoadFloat(cm + 336u));
    }
    const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
    if (mult > 1.0f && g_type3_1748_addr == 0u && !IsSub1748Scaled(addr) && p1748 > 0.0f &&
        std::isfinite(p1748)) {
      g_type3_1748_addr = addr;
      g_type3_1748_orig = p1748;
      StoreFloat(addr, p1748 / mult);
      static std::atomic<float> s_logged_type3_mult{1.0f};
      if (s_logged_type3_mult.load(std::memory_order_relaxed) != mult) {
        s_logged_type3_mult.store(mult, std::memory_order_relaxed);
        REXLOG_INFO("RenderDistance: obj_type=3 sub_82661878 mult={:.1f}x (scale {:.3f}->{:.4f}, thresh {:.1f}m->{:.1f}m)",
                    mult, p1748, p1748 / mult, t3_thresh, t3_thresh * mult);
      }
    }
  } else if (caller == 0x8265EE38u) {
    const float p1748 = LoadFloat(addr);
    static std::atomic<bool> s_logged_bldg_thresh{false};
    if (!s_logged_bldg_thresh.exchange(true, std::memory_order_relaxed)) {
      REXLOG_INFO(
          "RenderDistance: bldg LOD table 0x832B6D08=[{:.1f}, {:.1f}, {:.1f}, {:.1f}] p1748={:.4f}",
          LoadFloat(0x832B6D08u), LoadFloat(0x832B6D0Cu), LoadFloat(0x832B6D10u),
          LoadFloat(0x832B6D14u), p1748);
    }
    const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
    if (mult > 1.0f && g_bldg_1748_addr == 0u && !IsSub1748Scaled(addr) && p1748 > 0.0f &&
        std::isfinite(p1748)) {
      g_bldg_1748_addr = addr;
      g_bldg_1748_orig = p1748;
      StoreFloat(addr, p1748 / mult);
      static std::atomic<float> s_logged_bldg_mult{1.0f};
      if (s_logged_bldg_mult.load(std::memory_order_relaxed) != mult) {
        s_logged_bldg_mult.store(mult, std::memory_order_relaxed);
        REXLOG_INFO("RenderDistance: bldg detail sub_8265EDC8 mult={:.1f}x (scale {:.3f}->{:.4f})",
                    mult, p1748, p1748 / mult);
      }
    }
  } else if (caller == 0x825E27E0u) {
    const float p1748 = LoadFloat(addr);
    const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
    if (mult > 1.0f && g_emit_1748_addr == 0u && !IsSub1748Scaled(addr) && p1748 > 0.0f &&
        std::isfinite(p1748)) {
      g_emit_1748_addr = addr;
      g_emit_1748_orig = p1748;
      StoreFloat(addr, p1748 / mult);
      static std::atomic<float> s_logged_emit_mult{1.0f};
      if (s_logged_emit_mult.load(std::memory_order_relaxed) != mult) {
        s_logged_emit_mult.store(mult, std::memory_order_relaxed);
        REXLOG_INFO("RenderDistance: detail/emitter sub_825E1ED8 mult={:.1f}x (scale {:.3f}->{:.4f})",
                    mult, p1748, p1748 / mult);
      }
    }
  }
}

REX_HOOK_RAW(sub_8265EDC8) {
  __imp__sub_8265EDC8(ctx, base);
  if (g_bldg_1748_addr != 0u) {
    StoreFloat(g_bldg_1748_addr, g_bldg_1748_orig);
    g_bldg_1748_addr = 0u;
  }
}

REX_HOOK_RAW(sub_82661878) {
  __imp__sub_82661878(ctx, base);
  if (g_type3_1748_addr != 0u) {
    StoreFloat(g_type3_1748_addr, g_type3_1748_orig);
    g_type3_1748_addr = 0u;
  }
}

REX_HOOK_RAW(sub_825EA670) {
  __imp__sub_825EA670(ctx, base);
  if (g_crowd_1748_addr != 0u) {
    StoreFloat(g_crowd_1748_addr, g_crowd_1748_orig);
    g_crowd_1748_addr = 0u;
  }
}

// sub_823925F8(pickup_mgr):
// cPickupManager::Update scans only the 3x3 cells around the player in the 50x50 world pickup
// grid (~50m per cell) and passes each cell to sub_823447B8 (which keeps audio hum gated to
// 0x82139930 while culling visuals purely by camera frustum). Expand the scanned cell radius
// linearly with the live Render Distance multiplier so Agility, Hidden, and Online Orbs (and
// Audio Logs) stay visible at 2x..8x distance without pulling their close-range hum out.
REX_HOOK_RAW(sub_823925F8) {
  const uint32_t mgr = ctx.r3.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t saved_r1 = ctx.r1.u32;
  __imp__sub_823925F8(ctx, base);

  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (mult <= 1.0f || !mgr) {
    ctx.lr = saved_lr;
    return;
  }

  const uint32_t player = Load32(0x83800F88u);
  const uint32_t cam = player ? Load32(player + 3864u) : 0u;
  if (!cam) {
    ctx.lr = saved_lr;
    return;
  }

  // Compute the player's 50x50 grid cell using the game's own sub_8239F9B8 (leaf function using
  // red-zone [r1 - 32 .. r1 - 1]). Stage inputs/outputs above the lowered r1, then restore r1
  // before invoking sub_823447B8 for each extra non-empty cell.
  ctx.r1.u32 = saved_r1 - 64u;
  const uint32_t pos_addr = ctx.r1.u32 + 16u;
  const uint32_t gx_addr = ctx.r1.u32 + 32u;
  const uint32_t gz_addr = ctx.r1.u32 + 36u;
  const uint8_t* src_pos = GuestAt(cam + 192u);
  uint8_t* dst_pos = GuestAt(pos_addr);
  if (!src_pos || !dst_pos) {
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
    return;
  }

  std::memcpy(dst_pos, src_pos, 16);
  ctx.r3.u64 = pos_addr;
  ctx.r4.u64 = gx_addr;
  ctx.r5.u64 = gz_addr;
  sub_8239F9B8(ctx, base);

  const int32_t gx = static_cast<int32_t>(Load32(gx_addr));
  const int32_t gz = static_cast<int32_t>(Load32(gz_addr));
  ctx.r1.u32 = saved_r1;

  const int32_t radius = std::clamp(static_cast<int32_t>(std::lround(mult)), 1, 12);
  const int32_t r2_limit = radius * radius + 1;
  uint32_t extra_cells_scanned = 0;

  for (int32_t dx = -radius; dx <= radius; ++dx) {
    for (int32_t dz = -radius; dz <= radius; ++dz) {
      if (std::abs(dx) <= 1 && std::abs(dz) <= 1) continue;
      if (dx * dx + dz * dz > r2_limit) continue;
      const int32_t cx = gx + dx;
      const int32_t cz = gz + dz;
      if (cx < 0 || cx > 49 || cz < 0 || cz > 49) continue;

      // Fast skip empty cells: sub_823447B8 reads *(u32*)(mgr + (cx*50 + cz + 1036)*4).
      const uint32_t head = Load32(mgr + static_cast<uint32_t>(cx * 50 + cz + 1036) * 4u);
      if (!head) continue;

      ctx.r3.u64 = mgr;
      ctx.r4.s64 = cx;
      ctx.r5.s64 = cz;
      sub_823447B8(ctx, base);
      ++extra_cells_scanned;
    }
  }

  static std::atomic<float> s_logged_orb_mult{1.0f};
  if (s_logged_orb_mult.load(std::memory_order_relaxed) != mult) {
    s_logged_orb_mult.store(mult, std::memory_order_relaxed);
    const uint32_t vfx_mgr = Load32(0x8377D18Cu);
    const uint32_t vfx_a1_beg = vfx_mgr ? Load32(vfx_mgr + 220u) : 0u;
    const uint32_t vfx_a1_end = vfx_mgr ? Load32(vfx_mgr + 224u) : 0u;
    const uint32_t vfx_a2_beg = vfx_mgr ? Load32(vfx_mgr + 232u) : 0u;
    const uint32_t vfx_a2_end = vfx_mgr ? Load32(vfx_mgr + 236u) : 0u;
    const uint32_t vfx_a1 = (vfx_a1_beg && vfx_a1_end >= vfx_a1_beg) ? (vfx_a1_end - vfx_a1_beg) / 4u : 0u;
    const uint32_t vfx_a2 = (vfx_a2_beg && vfx_a2_end >= vfx_a2_beg) ? (vfx_a2_end - vfx_a2_beg) / 4u : 0u;
    const uint32_t vfx_pend = vfx_mgr ? Load32(vfx_mgr + 136u) : 0u;
    const uint32_t vfx_cap = vfx_mgr ? Load32(vfx_mgr + 128u) : 0u;
    const uint32_t vfx_used_mem = vfx_mgr ? Load32(vfx_mgr + 140u) : 0u;
    const uint32_t vfx_max_mem = vfx_mgr ? Load32(vfx_mgr + 132u) : 0u;
    REXLOG_INFO(
        "RenderDistance: Orb grid sub_823925F8 mult={:.1f}x radius={} cell=({},{}) extraCells={} "
        "vfx={}/{} (pend={}) mem={}/{}",
        mult, radius, gx, gz, extra_cells_scanned, vfx_a1 + vfx_a2, vfx_cap, vfx_pend,
        vfx_used_mem, vfx_max_mem);
  }

  ctx.lr = saved_lr;
}

// sub_82883548(race, player):
// Controls visibility of all 30 Road & Rooftop Race start beacons ([0x83801614]).
// Vanilla checks |race_pos - cam_pos|^2 < *(float*)0x820EED2C to switch race+904 between 2
// (hidden) and 3 (visible, spawning beacon via sub_82883740), and checks < *(float*)0x82139930
// for the close-range narrator VO cue. Extend only the visual beacon threshold by mult^2
// without touching .rdata or extending the narrator VO radius.
REX_HOOK_RAW(sub_82883548) {
  const uint32_t race = ctx.r3.u32;
  const uint32_t player = ctx.r4.u32;
  const uint64_t saved_lr = ctx.lr;
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();

  if (mult > 1.0f && race && player) {
    const float orig_vis_sq = LoadFloat(0x820EED2Cu);
    const uint32_t cam = Load32(player + 3864u);
    if (orig_vis_sq > 0.0f && cam) {
      const float dx = LoadFloat(race + 176u) - LoadFloat(cam + 192u);
      const float dy = LoadFloat(race + 180u) - LoadFloat(cam + 196u);
      const float dz = LoadFloat(race + 184u) - LoadFloat(cam + 200u);
      const float dist_sq = dx * dx + dy * dy + dz * dz;
      const float scaled_vis_sq = orig_vis_sq * mult * mult;

      if (dist_sq >= orig_vis_sq && dist_sq < scaled_vis_sq) {
        const uint32_t race_mgr = Load32(0x83801614u);
        if (!race_mgr || Load8(race_mgr + 406u) == 0u) {
          ctx.lr = saved_lr;
          return;
        }
        if (Load32(0x838009CCu) != 0u) {
          ctx.r3.u64 = race_mgr;
          sub_8248C3F0(ctx, base);
          if ((ctx.r3.u32 & 0xFFu) != 0u) {
            ctx.lr = saved_lr;
            return;
          }
        }
        const uint32_t old_state = Load32(race + 904u);
        if (old_state == 0u) {
          ctx.lr = saved_lr;
          return;
        }
        ctx.r3.u64 = race_mgr;
        sub_822CA300(ctx, base);
        const uint32_t active_race = ctx.r3.u32;
        if (active_race != 0u && Load32(active_race + 596u) == 1u) {
          // A race is currently active: defer to vanilla so other race beacons hide cleanly.
          ctx.r3.u64 = race;
          ctx.r4.u64 = player;
          ctx.lr = saved_lr;
          __imp__sub_82883548(ctx, base);
          return;
        }

        // Extended visibility band: keep beacon spawned (state 3) and narrator cue cleared.
        Store8(race + 930u, 0u);
        Store32(race + 904u, 3u);
        if (old_state != 3u) {
          static std::atomic<float> s_logged_race_mult{1.0f};
          if (s_logged_race_mult.load(std::memory_order_relaxed) != mult) {
            s_logged_race_mult.store(mult, std::memory_order_relaxed);
            REXLOG_INFO("RenderDistance: Race beacon sub_82883548 mult={:.1f}x ({:.1f}m -> {:.1f}m)",
                        mult, std::sqrt(orig_vis_sq), std::sqrt(scaled_vis_sq));
          }
          ctx.r3.u64 = race;
          sub_82883740(ctx, base);
        }
        ctx.lr = saved_lr;
        return;
      }
    }
  }

  ctx.r3.u64 = race;
  ctx.r4.u64 = player;
  ctx.lr = saved_lr;
  __imp__sub_82883548(ctx, base);
}

namespace {
thread_local bool g_in_race_sys1_scale = false;

template <typename Fn>
void RunWithScaledRaceSys1Distances(uint32_t race, PPCContext& ctx, uint8_t* base, Fn&& fn) {
  if (!race || g_in_race_sys1_scale) {
    fn(ctx, base);
    return;
  }
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (mult <= 1.0f) {
    fn(ctx, base);
    return;
  }
  const float orig148 = LoadFloat(race + 148u);
  const float orig152 = LoadFloat(race + 152u);
  const float orig156 = LoadFloat(race + 156u);
  const float orig160 = LoadFloat(race + 160u);
  if (orig148 > 0.0f) StoreFloat(race + 148u, orig148 * mult);
  if (orig152 > 0.0f) StoreFloat(race + 152u, orig152 * mult);
  if (orig156 > 0.0f) StoreFloat(race + 156u, orig156 * mult);
  if (orig160 > 0.0f) StoreFloat(race + 160u, orig160 * mult);
  g_in_race_sys1_scale = true;
  fn(ctx, base);
  g_in_race_sys1_scale = false;
  StoreFloat(race + 148u, orig148);
  StoreFloat(race + 152u, orig152);
  StoreFloat(race + 156u, orig156);
  StoreFloat(race + 160u, orig160);
}
}  // namespace

// Race checkpoint/ring activation & preview fade distances (race + 148, 152, 156, 160).
REX_HOOK_RAW(sub_822AFF20) {
  const uint32_t race = (ctx.r3.u32 >= 24u) ? (ctx.r3.u32 - 24u) : 0u;
  RunWithScaledRaceSys1Distances(race, ctx, base, __imp__sub_822AFF20);
}

REX_HOOK_RAW(sub_82712C28) {
  RunWithScaledRaceSys1Distances(ctx.r3.u32, ctx, base, __imp__sub_82712C28);
}

REX_HOOK_RAW(sub_82712D78) {
  RunWithScaledRaceSys1Distances(ctx.r3.u32, ctx, base, __imp__sub_82712D78);
}

// sub_827F8378(&out_vfx, vfx_id, xform, f1=max_view_dist, f2=fade_out, f3=priority, f4=fade_in):
// Distance-gated VFX spawner used by Vehicle & Wingsuit Stunt Rings (sub_82713820, sub_822736B0)
// and world/objective beacons. Scale ONLY f1 (max view distance); leave f3 (eviction priority)
// and fade timings untouched.
REX_HOOK_RAW(sub_827F8378) {
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (mult > 1.0f && ctx.f1.f64 > 0.0) {
    static std::atomic<float> s_logged_stunt_mult{1.0f};
    if (s_logged_stunt_mult.load(std::memory_order_relaxed) != mult) {
      s_logged_stunt_mult.store(mult, std::memory_order_relaxed);
      REXLOG_INFO("RenderDistance: Stunt/beacon VFX sub_827F8378 mult={:.1f}x ({:.1f}m -> {:.1f}m)",
                  mult, ctx.f1.f64, ctx.f1.f64 * static_cast<double>(mult));
    }
    ctx.f1.f64 *= static_cast<double>(mult);
  }
  __imp__sub_827F8378(ctx, base);
}

// sub_822B8608(mgr, cap): initializes the VFX manager pool arrays (+220, +232, +240, +244, +248)
// and the fixed 1 KB free-list slab (+656, vanilla 700 blocks = 4 * 175). With extended render
// distance (up to 8x), distant orbs/beacons (e.g. id=284) fill all 175 slots and drain all 700
// slab blocks, preventing prio=0.00 player effects like jet boots (id=305/307) from spawning.
// Scale capacity 4x (700) and rebuild the +656 slab 4x (2800 x 1 KB = 2.8 MB) safely together.
REX_HOOK_RAW(sub_822B8608) {
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t orig_cap = ctx.r4.u32;
  constexpr uint32_t kMinVfxCap = 700u;
  constexpr uint32_t kNewSlabBlocks = 2800u;
  constexpr uint32_t kSlabBlockBytes = 1024u;
  const uint32_t target_cap = (orig_cap > 0u && orig_cap < kMinVfxCap) ? kMinVfxCap : orig_cap;
  const uint64_t saved_lr = ctx.lr;

  ctx.r4.u64 = target_cap;
  __imp__sub_822B8608(ctx, base);

  if (mgr && target_cap >= kMinVfxCap && GuestAt(mgr + 676u)) {
    const uint32_t old_slab = Load32(mgr + 656u);
    const uint32_t old_free = Load32(mgr + 664u);
    const uint32_t old_used = Load32(mgr + 668u);
    const uint32_t old_other = Load32(mgr + 672u);
    if (old_slab && old_free == 700u && old_used == 0u && old_other == 0u) {
      ctx.r3.u64 = kNewSlabBlocks * kSlabBlockBytes;
      sub_8264DDA0(ctx, base);
      const uint32_t new_slab = ctx.r3.u32;
      if (new_slab && GuestAt(new_slab + kNewSlabBlocks * kSlabBlockBytes)) {
        for (uint32_t i = 0; i + 1u < kNewSlabBlocks; ++i) {
          const uint32_t cur = new_slab + i * kSlabBlockBytes;
          Store32(cur, cur + kSlabBlockBytes);
        }
        Store32(new_slab + (kNewSlabBlocks - 1u) * kSlabBlockBytes, 0u);
        Store32(mgr + 656u, new_slab);
        Store32(mgr + 660u, new_slab);
        Store32(mgr + 664u, kNewSlabBlocks);
        Store32(mgr + 668u, 0u);
        Store32(mgr + 672u, 0u);
        ctx.r3.u64 = old_slab;
        sub_8264DCF8(ctx, base);
        REXLOG_INFO("VfxPool: expanded cap {} -> {} and slab {} -> {} blocks ({} KB)",
                    orig_cap, target_cap, old_free, kNewSlabBlocks,
                    (kNewSlabBlocks * kSlabBlockBytes) / 1024u);
      }
    }
  }
  ctx.lr = saved_lr;
}

// sub_82713460(ring, f1=max_dist):
// Stunt Ring & Race Ring trigger/base-VFX activation distance gate (skips if xz_dist > f1).
REX_HOOK_RAW(sub_82713460) {
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (mult > 1.0f && ctx.f1.f64 > 0.0) {
    ctx.f1.f64 *= static_cast<double>(mult);
  }
  __imp__sub_82713460(ctx, base);
}

// sub_8220FCD8(renegade_orb, dt):
// cRenegadeOrb::Update compares squared player distance (f29) against *(float*)(cfg + 104)
// (cfg = *(u32*)(orb + 92)) to fade the orb's visibility in/out and toggle state 2 <-> 1.
// Scale cfg + 104 by mult^2 during the update and restore it immediately afterward so
// Renegade Orbs stay visible at 2x..8x distance without altering their collection radius
// (0x820E...) or flee LOS/trigger radius (sub_827582A8 vtable[476]).
REX_HOOK_RAW(sub_8220FCD8) {
  static thread_local bool t_in_renegade_dist_scale = false;
  const uint32_t orb = ctx.r3.u32;
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (orb && mult > 1.0f && !t_in_renegade_dist_scale) {
    const uint32_t cfg = Load32(orb + 92u);
    if (cfg) {
      const uint32_t orig_bits = Load32(cfg + 104u);
      float orig_sq = 0.0f;
      std::memcpy(&orig_sq, &orig_bits, sizeof(orig_sq));
      if (std::isfinite(orig_sq) && orig_sq > 0.0f && orig_sq < 1.0e8f) {
        const float scaled_sq = orig_sq * mult * mult;
        static std::atomic<float> s_logged_renegade_mult{1.0f};
        if (s_logged_renegade_mult.load(std::memory_order_relaxed) != mult) {
          s_logged_renegade_mult.store(mult, std::memory_order_relaxed);
          REXLOG_INFO(
              "RenderDistance: Renegade Orb sub_8220FCD8 mult={:.1f}x ({:.1f}m -> {:.1f}m)",
              mult, std::sqrt(orig_sq), std::sqrt(scaled_sq));
        }
        StoreFloat(cfg + 104u, scaled_sq);
        t_in_renegade_dist_scale = true;
        __imp__sub_8220FCD8(ctx, base);
        t_in_renegade_dist_scale = false;
        Store32(cfg + 104u, orig_bits);
        return;
      }
    }
  }
  __imp__sub_8220FCD8(ctx, base);
}

// sub_82709930(pickup_component):
// cPickupBase::Update checks 2D XZ dist_sq < 10000.0f (100m) to set fade-in alpha (r31 + 172) = 1.0f.
// Extend that 100m threshold by mult without touching shared .rdata constants.
REX_HOOK_RAW(sub_82709930) {
  const uint32_t comp = ctx.r3.u32;
  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
  if (comp >= 24u && mult > 1.0f) {
    const uint32_t self = comp - 24u;
    const uint8_t* active_p = GuestAt(comp + 144u);
    const uint8_t* flag_p = GuestAt(self + 176u);
    if (active_p && *active_p != 0u && flag_p && *flag_p == 0u) {
      const uint32_t player = Load32(0x83800F88u);
      const uint32_t p_xform = player ? Load32(player + 3864u) : 0u;
      if (p_xform) {
        const float px = LoadFloat(p_xform + 192u);
        const float pz = LoadFloat(p_xform + 200u);
        const float ox = LoadFloat(self + 144u);
        const float oz = LoadFloat(self + 152u);
        const float dx = px - ox;
        const float dz = pz - oz;
        const float max_d = 100.0f * mult;
        if (dx * dx + dz * dz < max_d * max_d) {
          StoreFloat(self + 172u, 1.0f);
        }
      }
    }
  }
  __imp__sub_82709930(ctx, base);
}

// ---------------------------------------------------------------------------
// Live Shadow Cascade Distance hooks (sub_827C8250 / sub_827C9B68)
// ---------------------------------------------------------------------------
// Crackdown 2's cascaded sun-shadow manager (*(u32*)0x8380127C) stores cascade split/far
// distances in meters at offsets +2484 (max far), +2496 (split 0->1), and +2500 (split 1->2),
// the light-camera pullback distance at +2540 (200m default), initial ortho far plane at
// +2544 (1000m default), and per-cascade bounding-sphere center distances along cam_fwd at
// +2560/+2564/+2568 (1X init values; sub_827C8250 recomputes radii at +2572/+2576/+2580 around
// (near+far)*0.5 without updating the centers). Offsets +2504 (current bias scratch) and
// +2508/+2512/+2516 are per-cascade depth bias values passed to D3DRS_DEPTHBIAS / shader bias
// constants and must NOT be scaled. Scale the distance fields (including pullback, init_far,
// and cascade sphere centers so the light camera stays centered on and outside the scaled
// cascade volumes for both CPU frustum culling and GPU projection) during both shadow-map
// rendering (sub_827C8250 -> sub_827C5B80) and shadow resolve/apply (sub_827C9B68 ->
// sub_827C88C0), then restore originals afterwards (without clobbering mode-transition writes
// made inside sub_827C8250).
namespace {
thread_local bool g_in_shadow_dist_scale = false;

template <typename Fn>
void RunWithScaledShadowDistance(const char* fn_name, PPCContext& ctx, uint8_t* base, Fn&& fn) {
  const uint32_t mgr = Load32(kShadowMgrPtrAddr);
  if (!mgr || g_in_shadow_dist_scale) {
    fn(ctx, base);
    return;
  }

  const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetShadowDistMultiplier();
  if (mult <= 1.0f) {
    g_in_shadow_dist_scale = true;
    fn(ctx, base);
    g_in_shadow_dist_scale = false;
    return;
  }

  static constexpr uint32_t kOffsets[8] = {
      2484u, 2496u, 2500u, 2540u, 2544u, 2560u, 2564u, 2568u};
  uint32_t orig_bits[8]{};
  uint32_t scaled_bits[8]{};
  bool modified[8]{};

  for (size_t i = 0; i < 8; ++i) {
    const uint32_t addr = mgr + kOffsets[i];
    orig_bits[i] = Load32(addr);
    float v = 0.0f;
    std::memcpy(&v, &orig_bits[i], sizeof(v));
    if (std::isfinite(v) && v > 0.0f && v < 50000.0f) {
      const float sv = v * mult;
      std::memcpy(&scaled_bits[i], &sv, sizeof(sv));
      Store32(addr, scaled_bits[i]);
      modified[i] = true;
    }
  }

  static std::atomic<float> s_logged_shadow_mult{1.0f};
  if (s_logged_shadow_mult.load(std::memory_order_relaxed) != mult) {
    s_logged_shadow_mult.store(mult, std::memory_order_relaxed);
    float f2484 = 0.0f, f2496 = 0.0f, f2500 = 0.0f, f2540 = 0.0f, f2544 = 0.0f;
    float f2560 = 0.0f, f2564 = 0.0f, f2568 = 0.0f;
    std::memcpy(&f2484, &orig_bits[0], sizeof(f2484));
    std::memcpy(&f2496, &orig_bits[1], sizeof(f2496));
    std::memcpy(&f2500, &orig_bits[2], sizeof(f2500));
    std::memcpy(&f2540, &orig_bits[3], sizeof(f2540));
    std::memcpy(&f2544, &orig_bits[4], sizeof(f2544));
    std::memcpy(&f2560, &orig_bits[5], sizeof(f2560));
    std::memcpy(&f2564, &orig_bits[6], sizeof(f2564));
    std::memcpy(&f2568, &orig_bits[7], sizeof(f2568));
    REXLOG_INFO(
        "ShadowDistance: {} active mult={:.1f}x (far={:.1f}->{:.1f}, s0={:.1f}->{:.1f}, "
        "s1={:.1f}->{:.1f}, bias=[{:.5f},{:.5f},{:.5f}], pullback={:.1f}->{:.1f}, "
        "init_far={:.1f}->{:.1f}, centers=[{:.1f},{:.1f},{:.1f}]->[{:.1f},{:.1f},{:.1f}], "
        "near_k={:.3f}, count={}, mode={})",
        fn_name, mult, f2484, f2484 * mult, f2496, f2496 * mult, f2500, f2500 * mult,
        LoadFloat(mgr + 2508u), LoadFloat(mgr + 2512u), LoadFloat(mgr + 2516u),
        f2540, f2540 * mult, f2544, f2544 * mult,
        f2560, f2564, f2568, f2560 * mult, f2564 * mult, f2568 * mult,
        LoadFloat(mgr + 2600u), Load32(mgr + 1844u), Load8(mgr + 1884u));
  }

  g_in_shadow_dist_scale = true;
  fn(ctx, base);
  g_in_shadow_dist_scale = false;

  for (size_t i = 0; i < 8; ++i) {
    if (!modified[i]) continue;
    const uint32_t addr = mgr + kOffsets[i];
    if (Load32(addr) == scaled_bits[i]) {
      Store32(addr, orig_bits[i]);
    }
  }
}
}  // namespace

REX_HOOK_RAW(sub_827C8250) {
  RunWithScaledShadowDistance("sub_827C8250", ctx, base, __imp__sub_827C8250);
}

REX_HOOK_RAW(sub_827C9B68) {
  RunWithScaledShadowDistance("sub_827C9B68", ctx, base, __imp__sub_827C9B68);
}

// sub_827C5B80 computes each cascade's ortho half-width f31 from max(|min.x|, |max.x|, |min.y|,
// |max.y|) in light space (ignoring Z extents), then sets near = max(0, pullback - near_k * f31)
// and far = pullback + f31 before calling sub_82B89380 (lr == 0x827C63A4). On receivers further
// along the sun ray than center + f31 (especially in Cascade 0 when elevated or with extended
// shadow distance), shadow_z exceeds 1.0; because the resolve PS (9681ae3b...) compares
// shadow_z > depth_map without clamping to [0, 1], those pixels turn into solid dark triangles
// that move with the camera. Extend far well past center + f31 (D32_FLOAT retains sub-millimeter
// precision) while keeping near and light-camera pullback untouched.
REX_HOOK_RAW(sub_82B89380) {
  if (ctx.lr == 0x827C63A4u && ctx.r3.u32) {
    const uint32_t cam = ctx.r3.u32;
    if (Load32(cam + 108u) == 2u) {
      const float half_w = LoadFloat(cam + 92u);
      const float near_z = LoadFloat(cam + 112u);
      const float far_z = LoadFloat(cam + 116u);
      if (std::isfinite(half_w) && half_w > 0.0f && half_w < 20000.0f &&
          std::isfinite(near_z) && std::isfinite(far_z) && far_z > near_z) {
        const float extra_far = std::max(half_w * 1.5f, 300.0f);
        StoreFloat(cam + 116u, far_z + extra_far);
      }
    }
  }
  __imp__sub_82B89380(ctx, base);
}

// ---------------------------------------------------------------------------
// Live Hor+ Aspect Ratio hooks (AUTO / 4:3 / 16:9 / 16:10 / 21:9 / 32:9)
// ---------------------------------------------------------------------------
// Crackdown 2's 3D camera projections (sub_825D35D8, sub_825D3728, sub_8224FA70) and
// frustum culling (sub_82285A00, sub_82291B40) are natively Hor+ and read g_AspectRatio
// at 0x830A3124 (halfWidth = halfHeight * aspect). Keep 0x830A3124 synced before every
// camera build so 3D projection and frustum culling match the active aspect ratio live.
namespace {
inline void SyncGuestAspectRatio() {
  const float aspect = crackdown2::renderer::NativeD3DDevice::Instance().GetEffectiveAspectRatio();
  StoreFloat(kGuestAspectRatioAddr, aspect);
}

inline void Fix2DAspectPair(uint32_t obj, uint32_t x_off, uint32_t y_off) {
  if (!obj) return;
  const float x = LoadFloat(obj + x_off);
  const float aspect = crackdown2::renderer::NativeD3DDevice::Instance().GetEffectiveAspectRatio();
  if (x != 0.0f && aspect > 0.1f) {
    StoreFloat(obj + y_off, x / aspect);
  }
}
}  // namespace

REX_HOOK_RAW(sub_825D35D8) {
  SyncGuestAspectRatio();
  __imp__sub_825D35D8(ctx, base);
}

REX_HOOK_RAW(sub_825D3728) {
  SyncGuestAspectRatio();
  __imp__sub_825D3728(ctx, base);
}

REX_HOOK_RAW(sub_8224FA70) {
  SyncGuestAspectRatio();
  uint32_t saved_far_addr = 0u;
  float saved_far = 0.0f;
  const uint32_t cam_mgr = ctx.r3.u32;
  if (cam_mgr && Load32(cam_mgr) != 0u) {
    const uint32_t view_idx = Load32(0x8309CF28u);
    if (view_idx < 16u) {
      const uint32_t cam_state = cam_mgr + view_idx * 96u;
      if (Load32(cam_state + 92u) == 3u) {
        const float orig_far = LoadFloat(cam_state + 88u);
        static std::atomic<bool> s_logged_far{false};
        if (!s_logged_far.exchange(true, std::memory_order_relaxed)) {
          REXLOG_INFO("RenderDistance: camera far clip vanilla={:.1f}m", orig_far);
        }
        const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetRenderDistanceMultiplier();
        if (mult > 1.0f && orig_far > 10.0f && orig_far < 8000.0f && std::isfinite(orig_far)) {
          const float new_far = std::min(orig_far * mult, 12000.0f);
          if (new_far > orig_far) {
            saved_far_addr = cam_state + 88u;
            saved_far = orig_far;
            StoreFloat(saved_far_addr, new_far);
          }
        }
      }
    }
  }
  __imp__sub_8224FA70(ctx, base);
  if (saved_far_addr != 0u) {
    StoreFloat(saved_far_addr, saved_far);
  }
}

// The 5 XGetVideoMode 2D screen-space element builders compute (s, s / 1.7778) from
// 0x820F8D18 so circular flares/reticles/icons stay round on widescreen displays.
// Recompute s / effective_aspect so they stay round at 4:3, 16:10, 16:9, 21:9, and 32:9.
REX_HOOK_RAW(sub_822BB158) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_822BB158(ctx, base);
  Fix2DAspectPair(self, 176u, 180u);
}

REX_HOOK_RAW(sub_822B4620) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_822B4620(ctx, base);
  Fix2DAspectPair(self, 272u, 276u);
}

REX_HOOK_RAW(sub_822D8348) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_822D8348(ctx, base);
  Fix2DAspectPair(self, 144u, 148u);
}

REX_HOOK_RAW(sub_827F8118) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_827F8118(ctx, base);
  Fix2DAspectPair(self, 176u, 180u);
}

REX_HOOK_RAW(sub_827F66D8) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_827F66D8(ctx, base);
  Fix2DAspectPair(self, 208u, 212u);
}

// sub_8224B5D8: tan(half_fov_rad) helper. Scale only at the 3 camera projection call sites
// (sub_825D35D8 @ 0x825D3668, sub_8224FA70 @ 0x8224FB1C, sub_825D3728 @ 0x825D3814) so 3D
// projection, frustum culling, Hor+ aspect ratio, and AO depth reconstruction all stay in sync
// without compounding or affecting shadows/UI.
REX_HOOK_RAW(sub_8224B5D8) {
  if (ctx.lr == 0x825D3668u || ctx.lr == 0x8224FB1Cu || ctx.lr == 0x825D3814u) {
    const float mult = crackdown2::renderer::NativeD3DDevice::Instance().GetFovMultiplier();
    if (mult != 1.0f && std::isfinite(ctx.f1.f64) && ctx.f1.f64 > 0.01 && ctx.f1.f64 < 1.4) {
      ctx.f1.f64 = std::clamp(ctx.f1.f64 * static_cast<double>(mult), 0.05, 1.35);
    }
  }
  __imp__sub_8224B5D8(ctx, base);
}

namespace {

constexpr uint32_t kSaveAndCloseMagic = 0x53415643u;  // 'SAVC'
constexpr uint32_t kMainMenuExitMagic = 0x45584954u;  // 'EXIT'
constexpr uint32_t kInvalidPopupHandle = 0xFFFFFFFFu;
constexpr uint32_t kSaveDirtyMaskAddr = 0x83800FBAu;
constexpr uint32_t kLocalPlayerPtrAddr = 0x83800F88u;

std::atomic<uint32_t> g_save_close_popup_handle{kInvalidPopupHandle};
std::atomic<bool> g_save_close_is_quit_only{false};
std::atomic<bool> g_pending_clean_exit{false};
std::atomic<bool> g_external_save_close_requested{false};
std::atomic<int64_t> g_external_close_req_ms{0};
std::atomic<int64_t> g_guest_main_alive_ms{0};
std::atomic<int64_t> g_clean_exit_start_ms{0};
std::atomic<int64_t> g_clean_exit_idle_since_ms{0};
std::atomic<bool> g_clean_exit_saw_busy{false};
std::atomic<bool> g_clean_exit_dispatched{false};

struct ScopedSaveExitRegs {
  PPCContext& ctx;
  PPCRegister r1, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, ctr;
  uint64_t lr;
  PPCXERRegister xer;
  PPCCRRegister cr0, cr1, cr6, cr7;

  explicit ScopedSaveExitRegs(PPCContext& c)
      : ctx(c),
        r1(c.r1),
        r3(c.r3),
        r4(c.r4),
        r5(c.r5),
        r6(c.r6),
        r7(c.r7),
        r8(c.r8),
        r9(c.r9),
        r10(c.r10),
        r11(c.r11),
        r12(c.r12),
        ctr(c.ctr),
        lr(c.lr),
        xer(c.xer),
        cr0(c.cr0),
        cr1(c.cr1),
        cr6(c.cr6),
        cr7(c.cr7) {}

  ~ScopedSaveExitRegs() {
    ctx.r1 = r1;
    ctx.r3 = r3;
    ctx.r4 = r4;
    ctx.r5 = r5;
    ctx.r6 = r6;
    ctx.r7 = r7;
    ctx.r8 = r8;
    ctx.r9 = r9;
    ctx.r10 = r10;
    ctx.r11 = r11;
    ctx.r12 = r12;
    ctx.ctr = ctr;
    ctx.lr = lr;
    ctx.xer = xer;
    ctx.cr0 = cr0;
    ctx.cr1 = cr1;
    ctx.cr6 = cr6;
    ctx.cr7 = cr7;
  }
};

int64_t SteadyNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void BeginSaveAndClose(PPCContext& ctx, uint8_t* base, bool exit_immediately_if_nothing = false) {
  if (g_pending_clean_exit.load(std::memory_order_acquire) ||
      g_clean_exit_dispatched.load(std::memory_order_acquire)) {
    return;
  }

  ScopedSaveExitRegs guard(ctx);

  const uint32_t player = Load32(kLocalPlayerPtrAddr);
  bool can_save0 = false;
  if (player != 0u) {
    ctx.r3.u64 = 0u;
    sub_827677B0(ctx, base);
    can_save0 = (ctx.r3.u32 & 0xFFu) != 0u;
  }
  const uint8_t dirty = Load8(kSaveDirtyMaskAddr);
  const bool need_save = can_save0 || ((dirty & 0x7u) != 0u);

  if (exit_immediately_if_nothing && !need_save) {
    g_clean_exit_dispatched.store(true, std::memory_order_release);
    REXLOG_INFO("SaveAndClose: no active world or dirty save slots, exiting immediately");
    rex::app::RequestShutdown(0);
    return;
  }

  if (can_save0) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 1u;
    sub_82767CA0(ctx, base);
  }
  if (dirty & 0x2u) {
    ctx.r3.u64 = 1u;
    ctx.r4.u64 = 1u;
    sub_82767CA0(ctx, base);
  }
  if (dirty & 0x4u) {
    ctx.r3.u64 = 2u;
    ctx.r4.u64 = 1u;
    sub_82767CA0(ctx, base);
  }

  g_clean_exit_start_ms.store(SteadyNowMs(), std::memory_order_release);
  g_clean_exit_idle_since_ms.store(0, std::memory_order_release);
  g_clean_exit_saw_busy.store(false, std::memory_order_release);
  g_clean_exit_dispatched.store(false, std::memory_order_release);
  g_pending_clean_exit.store(true, std::memory_order_release);
  REXLOG_INFO("SaveAndClose: save requested (player={:08X}, can_save0={}, dirty=0x{:02X})",
              player, can_save0 ? 1 : 0, dirty);
}

}  // namespace

namespace crackdown2 {
bool TryDeferCloseForSave() {
  if (g_clean_exit_dispatched.load(std::memory_order_acquire)) {
    return false;
  }
  const int64_t now = SteadyNowMs();
  const int64_t alive = g_guest_main_alive_ms.load(std::memory_order_acquire);
  if (alive == 0 || (now - alive) > 2500) {
    return false;  // Still starting up or guest main loop is unresponsive.
  }
  int64_t req_ms = g_external_close_req_ms.load(std::memory_order_acquire);
  if (req_ms == 0) {
    g_external_close_req_ms.store(now, std::memory_order_release);
    req_ms = now;
    g_external_save_close_requested.store(true, std::memory_order_release);
    REXLOG_INFO("SaveAndClose: window close / Alt+F4 deferred to save game before exiting");
  } else if ((now - req_ms) >= 6000) {
    REXLOG_WARN("SaveAndClose: deferred close timed out after {}ms, allowing immediate close",
                now - req_ms);
    return false;
  }
  return true;
}

void TickPendingCleanShutdown(PPCContext& ctx, uint8_t* base) {
  const int64_t now = SteadyNowMs();
  g_guest_main_alive_ms.store(now, std::memory_order_release);

  if (g_clean_exit_dispatched.load(std::memory_order_acquire)) {
    return;
  }
  if (g_external_save_close_requested.exchange(false, std::memory_order_acq_rel)) {
    BeginSaveAndClose(ctx, base, /*exit_immediately_if_nothing=*/true);
    if (g_clean_exit_dispatched.load(std::memory_order_acquire)) {
      return;
    }
  }
  if (!g_pending_clean_exit.load(std::memory_order_acquire)) {
    return;
  }

  ScopedSaveExitRegs guard(ctx);
  bool any_busy = false;
  for (uint32_t slot = 0u; slot < 3u; ++slot) {
    ctx.r3.u64 = slot;
    sub_828FF278(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      any_busy = true;
      break;
    }
  }

  const uint8_t dirty = Load8(kSaveDirtyMaskAddr);
  if (dirty & 0x7u) any_busy = true;

  const int64_t start = g_clean_exit_start_ms.load(std::memory_order_acquire);
  if (any_busy) {
    g_clean_exit_saw_busy.store(true, std::memory_order_release);
    g_clean_exit_idle_since_ms.store(0, std::memory_order_release);
  } else if (g_clean_exit_idle_since_ms.load(std::memory_order_acquire) == 0) {
    g_clean_exit_idle_since_ms.store(now, std::memory_order_release);
  }

  const bool saw_busy = g_clean_exit_saw_busy.load(std::memory_order_acquire);
  const int64_t idle_since = g_clean_exit_idle_since_ms.load(std::memory_order_acquire);
  const bool settled =
      !any_busy && ((saw_busy && idle_since > 0 && (now - idle_since) >= 150) ||
                    (!saw_busy && (now - start) >= 350));
  const bool timed_out = (now - start) >= 5000;
  if (settled || timed_out) {
    g_clean_exit_dispatched.store(true, std::memory_order_release);
    REXLOG_INFO("SaveAndClose: requesting clean shutdown (settled={}, timed_out={}, elapsed={}ms)",
                settled ? 1 : 0, timed_out ? 1 : 0, now - start);
    rex::app::RequestShutdown(0);
  }
}
}  // namespace crackdown2

// sub_828C5358(pause_screen, tab_idx): Pause Menu tab item builder.
// Insert a "SAVE AND CLOSE" action on Tab 4 (SYSTEM tab) immediately underneath "SAVE AND QUIT" (index 1).
REX_HOOK_RAW(sub_828C5358) {
  const uint32_t pause_screen = ctx.r3.u32;
  const uint32_t tab_idx = ctx.r4.u32;
  __imp__sub_828C5358(ctx, base);

  if (!pause_screen || tab_idx != 4u) return;
  const uint32_t panels_begin = Load32(pause_screen + 48u);
  const uint32_t panels_end = Load32(pause_screen + 52u);
  const uint32_t panel = (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
  if (!panel) return;

  const auto& s = GetGuestUiStrings();
  if (!s.ready || !s.save_close_label || !s.close_label) return;

  // In non-saving modes such as Keys to the City (sub_828C5358 loc_828C5C14), the game places
  // "QUIT" at pause_screen+396 and leaves "SAVE AND QUIT" at pause_screen+400 unset (-1).
  const bool quit_only = (Load32(pause_screen + 396u) != 0xFFFFFFFFu) &&
                         (Load32(pause_screen + 400u) == 0xFFFFFFFFu);
  g_save_close_is_quit_only.store(quit_only, std::memory_order_release);

  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_r5 = ctx.r5.u64;
  const uint64_t saved_r6 = ctx.r6.u64;
  const uint64_t saved_lr = ctx.lr;

  const uint32_t save_close_item =
      CreateActionItem(ctx, base, panel, quit_only ? s.close_label : s.save_close_label,
                       quit_only ? s.close_desc : s.save_close_desc, 3u,
                       kSaveAndCloseMagic, /*use_col0=*/true);
  if (save_close_item) {
    // Move the newly appended item from the end to index 1 (right below "SAVE AND QUIT").
    const uint32_t new_begin = Load32(panel + 44u);
    const uint32_t new_end = Load32(panel + 48u);
    const uint32_t new_count = (new_begin && new_end > new_begin) ? ((new_end - new_begin) >> 2) : 0u;
    const uint32_t insert_at = 1u;
    if (new_count > insert_at + 1u) {
      const uint32_t tail = new_count - 1u;
      const uint32_t tail_ptr = Load32(new_begin + tail * 4u);
      for (uint32_t i = tail; i > insert_at; --i) {
        Store32(new_begin + i * 4u, Load32(new_begin + (i - 1u) * 4u));
      }
      Store32(new_begin + insert_at * 4u, tail_ptr);
    }
    for (uint32_t i = 0; i < new_count; ++i) {
      const uint32_t it = Load32(new_begin + i * 4u);
      if (it) Store32(it + 4u, i);
    }
  }
  if (Load32(pause_screen + 64u) != 0u) {
    ctx.r3.u64 = pause_screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);
  }

  ctx.r3.u64 = saved_r3;
  ctx.r4.u64 = saved_r4;
  ctx.r5.u64 = saved_r5;
  ctx.r6.u64 = saved_r6;
  ctx.lr = saved_lr;
}

// sub_828C6550(pause_screen, action_id, param, item_idx): Pause Menu item activation dispatcher.
// When activating item 1 ("SAVE AND CLOSE") on Tab 4, open a native YES/NO confirmation popup;
// shift subsequent native items (2..4) back down to (1..3).
REX_HOOK_RAW(sub_828C6550) {
  const uint32_t screen = ctx.r3.u32;
  const uint32_t action_id = ctx.r4.u32;
  const uint32_t item_idx = ctx.r6.u32;

  if (screen && action_id == 0u && Load32(screen + 344u) == 4u) {
    if (item_idx == 1u) {
      if (g_pending_clean_exit.load(std::memory_order_acquire)) return;
      const bool quit_only = (Load32(screen + 396u) != 0xFFFFFFFFu) &&
                             (Load32(screen + 400u) == 0xFFFFFFFFu);
      g_save_close_is_quit_only.store(quit_only, std::memory_order_release);
      const auto& s = GetGuestUiStrings();
      const uint32_t prompt = quit_only ? s.close_prompt : s.save_close_prompt;
      if (s.ready && prompt && s.save_close_yes && s.save_close_no) {
        const uint64_t saved_r3 = ctx.r3.u64;
        const uint64_t saved_lr = ctx.lr;
        ctx.r3.u64 = prompt;
        sub_828B2308(ctx, base);
        const uint32_t handle = ctx.r3.u32;
        g_save_close_popup_handle.store(handle, std::memory_order_release);
        ctx.r3.u64 = s.save_close_yes;
        sub_82896C18(ctx, base);
        ctx.r3.u64 = s.save_close_no;
        sub_82896C18(ctx, base);
        ctx.r3.u64 = saved_r3;
        ctx.lr = saved_lr;
        return;
      }
    } else if (item_idx >= 2u) {
      ctx.r6.u64 = item_idx - 1u;
      __imp__sub_828C6550(ctx, base);
      ctx.r6.u64 = item_idx;
      return;
    }
  }
  __imp__sub_828C6550(ctx, base);
}

// sub_828C8A30(pause_screen, screen_id, popup_handle, btn_idx): Pause Menu popup result handler.
REX_HOOK_RAW(sub_828C8A30) {
  const uint32_t screen_id = ctx.r4.u32;
  const uint32_t handle = ctx.r5.u32;
  const uint32_t btn_idx = ctx.r6.u32 & 0xFFu;
  const uint32_t expected = g_save_close_popup_handle.load(std::memory_order_acquire);
  if (screen_id == 24u && expected != kInvalidPopupHandle && handle == expected) {
    g_save_close_popup_handle.store(kInvalidPopupHandle, std::memory_order_release);
    if (btn_idx == 0u) {
      if (g_save_close_is_quit_only.load(std::memory_order_acquire)) {
        g_clean_exit_dispatched.store(true, std::memory_order_release);
        REXLOG_INFO("SaveAndClose: KTTC/quit-only close confirmed, exiting without saving");
        rex::app::RequestShutdown(0);
      } else {
        BeginSaveAndClose(ctx, base);
      }
    }
    return;
  }
  __imp__sub_828C8A30(ctx, base);
}

// sub_828AAAC8(main_menu_screen): Main Menu item builder.
// Append an "EXIT" action directly underneath "OPTIONS" (using column 0 and native panel layout).
REX_HOOK_RAW(sub_828AAAC8) {
  const uint32_t screen = ctx.r3.u32;
  __imp__sub_828AAAC8(ctx, base);

  if (!screen) return;
  const uint32_t panels_begin = Load32(screen + 48u);
  const uint32_t panels_end = Load32(screen + 52u);
  const uint32_t panel = (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
  if (!panel) return;

  const auto& s = GetGuestUiStrings();
  if (!s.ready || !s.main_menu_exit_label) return;

  const uint64_t saved_r3 = ctx.r3.u64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_r5 = ctx.r5.u64;
  const uint64_t saved_r6 = ctx.r6.u64;
  const uint64_t saved_lr = ctx.lr;

  const uint32_t exit_item =
      CreateActionItem(ctx, base, panel, s.main_menu_exit_label, s.main_menu_exit_desc, 3u,
                       kMainMenuExitMagic, /*use_col0=*/true);
  if (exit_item) {
    const uint32_t new_begin = Load32(panel + 44u);
    const uint32_t new_end = Load32(panel + 48u);
    if (new_begin && new_end > new_begin) {
      const uint32_t new_count = (new_end - new_begin) >> 2;
      Store32(exit_item + 4u, new_count - 1u);
    }
  }
  if (Load32(screen + 64u) != 0u) {
    ctx.r3.u64 = screen;
    ctx.r4.u64 = panel;
    sub_828F18B8(ctx, base);
  }

  ctx.r3.u64 = saved_r3;
  ctx.r4.u64 = saved_r4;
  ctx.r5.u64 = saved_r5;
  ctx.r6.u64 = saved_r6;
  ctx.lr = saved_lr;
}

// sub_828AB118(main_menu_screen, action_id, panel_idx, item_idx): Main Menu action dispatcher.
REX_HOOK_RAW(sub_828AB118) {
  const uint32_t screen = ctx.r3.u32;
  const uint32_t action_id = ctx.r4.u32;
  const uint32_t item_idx = ctx.r6.u32;

  if (screen && action_id == 0u) {
    const uint32_t panels_begin = Load32(screen + 48u);
    const uint32_t panels_end = Load32(screen + 52u);
    const uint32_t panel = (panels_begin && panels_end > panels_begin) ? Load32(panels_begin) : 0u;
    if (panel) {
      const uint32_t items_begin = Load32(panel + 44u);
      const uint32_t items_end = Load32(panel + 48u);
      const uint32_t count =
          (items_begin && items_end > items_begin) ? ((items_end - items_begin) >> 2) : 0u;
      if (item_idx < count) {
        const uint32_t item = Load32(items_begin + item_idx * 4u);
        if (item && Load32(item + 36u) == 3u && Load32(item + 40u) == kMainMenuExitMagic) {
          if (!g_clean_exit_dispatched.exchange(true, std::memory_order_acq_rel)) {
            REXLOG_INFO("MainMenu: EXIT selected; requesting clean shutdown");
            rex::app::RequestShutdown(0);
          }
          ctx.r3.u64 = 0u;
          return;
        }
      }
    }
  }
  __imp__sub_828AB118(ctx, base);
}

// Temporary diagnostic: inspect GFile returned by Scaleform's opener for FeMenuD so we can
// patch item6/itemTip6 into the SWF in RAM cleanly without modifying ui.pack.
REX_HOOK_RAW(sub_82DEFD10) {
  const uint32_t url_ea = ctx.r4.u32;
  char url[160]{};
  if (base && url_ea >= 0x00010000u && url_ea < 0xF0000000u) {
    for (size_t i = 0; i + 1 < sizeof(url); ++i) {
      const char c = static_cast<char>(base[url_ea + i]);
      if (!c) break;
      url[i] = c;
    }
  }
  __imp__sub_82DEFD10(ctx, base);
  const uint32_t gf = ctx.r3.u32;
  static uint32_t s_log_n = 0;
  if (base && gf >= 0x00010000u && gf < 0xF0000000u && s_log_n < 24u) {
    std::string lower(url);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) {
      return static_cast<char>((c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c);
    });
    if (lower.find("menu") != std::string::npos || lower.find("fe") != std::string::npos) {
      ++s_log_n;
      const uint32_t vt = Load32(gf);
      REXLOG_INFO(
          "GFxOpen: url='{}' gf={:08X} vt={:08X} "
          "v=[{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X}] "
          "f=[{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X},{:08X}]",
          url, gf, vt,
          vt ? Load32(vt + 0) : 0u, vt ? Load32(vt + 4) : 0u, vt ? Load32(vt + 8) : 0u,
          vt ? Load32(vt + 12) : 0u, vt ? Load32(vt + 16) : 0u, vt ? Load32(vt + 20) : 0u,
          vt ? Load32(vt + 24) : 0u, vt ? Load32(vt + 28) : 0u, vt ? Load32(vt + 32) : 0u,
          vt ? Load32(vt + 36) : 0u, vt ? Load32(vt + 40) : 0u, vt ? Load32(vt + 44) : 0u,
          vt ? Load32(vt + 48) : 0u, vt ? Load32(vt + 52) : 0u, vt ? Load32(vt + 56) : 0u,
          Load32(gf + 0), Load32(gf + 4), Load32(gf + 8), Load32(gf + 12),
          Load32(gf + 16), Load32(gf + 20), Load32(gf + 24), Load32(gf + 28));
    }
  }
}
