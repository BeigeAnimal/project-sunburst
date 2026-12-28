// crackdown2 - Native Keyboard & Mouse (KB&M) input manager implementation

#include "kbm_input.h"
#include "mouse_menu.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <rex/memory/endian.h>
#include <rex/memory/mapped_ptr.h>
#include <rexglue_guide/guide.h>

#include "cd2_log.h"

namespace crackdown2 {

namespace {

using Clock = std::chrono::steady_clock;

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
      .count();
}

int64_t NowUs() {
  return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch())
      .count();
}

// Xbox 360 XINPUT_GAMEPAD button masks (host byte order before BE store).
constexpr uint16_t kBtnDPadUp = 0x0001u;
constexpr uint16_t kBtnDPadDown = 0x0002u;
constexpr uint16_t kBtnDPadLeft = 0x0004u;
constexpr uint16_t kBtnDPadRight = 0x0008u;
constexpr uint16_t kBtnStart = 0x0010u;
constexpr uint16_t kBtnBack = 0x0020u;
constexpr uint16_t kBtnLS = 0x0040u;
constexpr uint16_t kBtnRS = 0x0080u;
constexpr uint16_t kBtnLB = 0x0100u;
constexpr uint16_t kBtnRB = 0x0200u;
constexpr uint16_t kBtnA = 0x1000u;
constexpr uint16_t kBtnB = 0x2000u;
constexpr uint16_t kBtnX = 0x4000u;
constexpr uint16_t kBtnY = 0x8000u;

// Crackdown 2's right-stick deadzone in sub_82331180 / sub_82330B08 (used only for lock-on fallback).
constexpr float kGuestRightStickDeadzone = 8689.0f;
constexpr float kGuestRightStickMinStep = 260.0f;  // guarantees >= 1/127 after sub_826802B0 quantize
constexpr float kBasePxPerSecAtFullStick = 1550.0f;
// Direct uncapped mouse look scale at MOUSE SENS = 10 (1.0x):
// 0.0022 rad/count (~0.126 deg/count -> ~9 cm/360 deg at 800 DPI, scaling 1:1 with DPI & no speed cap).
constexpr float kDirectMouseBaseRadPerCount = 0.0022f;
constexpr uint32_t kGuestInvertYAddr = 0x83800A45u;

// Smooth piecewise sensitivity curves for 1..20 (idx 0..19, default idx 9 = "10"):
float EvalMouseLookScale(uint32_t idx) {
  const float i = static_cast<float>(std::min(idx, KbmInput::kSensitivitySteps - 1u));
  if (i <= 9.0f) return 0.15f + (i / 9.0f) * 0.85f;        // 1 -> 0.15x, 10 -> 1.00x
  return 1.00f + ((i - 9.0f) / 10.0f) * 2.50f;             // 10 -> 1.00x, 20 -> 3.50x
}

float EvalRelativeSensScale(uint32_t idx) {
  const float i = static_cast<float>(std::min(idx, KbmInput::kSensitivitySteps - 1u));
  if (i <= 9.0f) return 0.25f + (i / 9.0f) * 0.75f;        // 1 -> 0.25x, 10 -> 1.00x
  return 1.00f + ((i - 9.0f) / 10.0f) * 1.50f;             // 10 -> 1.00x, 20 -> 2.50x
}

float EvalControllerLookScale(uint32_t idx) {
  const float i = static_cast<float>(std::min(idx, KbmInput::kSensitivitySteps - 1u));
  if (i <= 9.0f) return 0.35f + (i / 9.0f) * 1.25f;        // 1 -> 0.35x, 6 -> ~1.04x, 10 -> 1.60x
  return 1.60f + ((i - 9.0f) / 10.0f) * 2.60f;             // 10 -> 1.60x, 20 -> 4.20x
}

struct ActionMeta {
  const char* ini_key;
  const char* display_name;
  const char* description;
  KbmBinding default_bind;
};

constexpr ActionMeta kActionMeta[KbmInput::kActionCount] = {
    {"bind_move_forward", "MOVE FORWARD", "MOVE FORWARD / ACCELERATE VEHICLE",
     KbmBinding::Key(rex::VirtualKey::kW)},
    {"bind_move_back", "MOVE BACK", "MOVE BACK / BRAKE AND REVERSE VEHICLE",
     KbmBinding::Key(rex::VirtualKey::kS)},
    {"bind_move_left", "MOVE LEFT", "STRAFE LEFT / STEER VEHICLE LEFT",
     KbmBinding::Key(rex::VirtualKey::kA)},
    {"bind_move_right", "MOVE RIGHT", "STRAFE RIGHT / STEER VEHICLE RIGHT",
     KbmBinding::Key(rex::VirtualKey::kD)},
    {"bind_fire", "FIRE WEAPON", "FIRE WEAPON / THROW OBJECT / VEHICLE WEAPONS",
     KbmBinding::Mouse(rex::MouseButton::kLeft)},
    {"bind_aim", "AIM / LOCK-ON", "LOCK ON / SCOPE / HELI ROCKETS / VEHICLE SPECIAL",
     KbmBinding::Mouse(rex::MouseButton::kRight)},
    {"bind_jump", "JUMP / HANDBRAKE", "JUMP / HANDBRAKE / ATV FIRE / HELI ASCEND",
     KbmBinding::Key(rex::VirtualKey::kSpace)},
    {"bind_melee", "MELEE / PICK UP", "MELEE / GROUND STRIKE / PICK UP OR DROP OBJECT",
     KbmBinding::Key(rex::VirtualKey::kE)},
    {"bind_grenade", "GRENADE", "THROW GRENADE / DETONATE CHARGE / NEXT TRACK",
     KbmBinding::Key(rex::VirtualKey::kQ)},
    {"bind_reload", "RELOAD", "RELOAD WEAPON",
     KbmBinding::Key(rex::VirtualKey::kR)},
    {"bind_interact", "USE / VEHICLE", "ENTER OR EXIT VEHICLE / WINGSUIT / TURRET",
     KbmBinding::Key(rex::VirtualKey::kF)},
    {"bind_swap", "SWAP WEAPON", "SWAP WEAPON / HOLD PICK UP / DEPLOY VEHICLE MINE",
     KbmBinding::Key(rex::VirtualKey::kX)},
    {"bind_crouch", "CROUCH / DESCEND", "CROUCH / HELICOPTER DESCEND",
     KbmBinding::Key(rex::VirtualKey::kControl)},
    {"bind_zoom_boost", "ZOOM / BOOST", "PRECISION LOOK / HELICOPTER SPEED BOOST",
     KbmBinding::Key(rex::VirtualKey::kShift)},
    {"bind_ping", "ORB PING", "PING NEARBY ORBS",
     KbmBinding::Key(rex::VirtualKey::kTab)},
    {"bind_cancel_race", "CANCEL RACE", "HOLD TO CANCEL ACTIVE RACE",
     KbmBinding::Key(rex::VirtualKey::kBack)},
    {"bind_map_heli", "PROGRESS / HELI", "GAME PROGRESS SCREEN / CALL HELICOPTER",
     KbmBinding::Key(rex::VirtualKey::kM)},
    {"bind_pause", "PAUSE / INTEL", "OPEN PAUSE AND INTEL MENU",
     KbmBinding::Key(rex::VirtualKey::kEscape)},
};

struct KeyNameEntry {
  rex::VirtualKey vk;
  const char* name;
};

// All standard bindable keys emitted by SDL3UIDriver (TranslateSDLScancode).
constexpr KeyNameEntry kBindableKeys[] = {
    {rex::VirtualKey::kA, "A"},         {rex::VirtualKey::kB, "B"},
    {rex::VirtualKey::kC, "C"},         {rex::VirtualKey::kD, "D"},
    {rex::VirtualKey::kE, "E"},         {rex::VirtualKey::kF, "F"},
    {rex::VirtualKey::kG, "G"},         {rex::VirtualKey::kH, "H"},
    {rex::VirtualKey::kI, "I"},         {rex::VirtualKey::kJ, "J"},
    {rex::VirtualKey::kK, "K"},         {rex::VirtualKey::kL, "L"},
    {rex::VirtualKey::kM, "M"},         {rex::VirtualKey::kN, "N"},
    {rex::VirtualKey::kO, "O"},         {rex::VirtualKey::kP, "P"},
    {rex::VirtualKey::kQ, "Q"},         {rex::VirtualKey::kR, "R"},
    {rex::VirtualKey::kS, "S"},         {rex::VirtualKey::kT, "T"},
    {rex::VirtualKey::kU, "U"},         {rex::VirtualKey::kV, "V"},
    {rex::VirtualKey::kW, "W"},         {rex::VirtualKey::kX, "X"},
    {rex::VirtualKey::kY, "Y"},         {rex::VirtualKey::kZ, "Z"},
    {rex::VirtualKey::k0, "0"},         {rex::VirtualKey::k1, "1"},
    {rex::VirtualKey::k2, "2"},         {rex::VirtualKey::k3, "3"},
    {rex::VirtualKey::k4, "4"},         {rex::VirtualKey::k5, "5"},
    {rex::VirtualKey::k6, "6"},         {rex::VirtualKey::k7, "7"},
    {rex::VirtualKey::k8, "8"},         {rex::VirtualKey::k9, "9"},
    {rex::VirtualKey::kSpace, "SPACE"}, {rex::VirtualKey::kControl, "CTRL"},
    {rex::VirtualKey::kShift, "SHIFT"}, {rex::VirtualKey::kMenu, "ALT"},
    {rex::VirtualKey::kTab, "TAB"},     {rex::VirtualKey::kReturn, "ENTER"},
    {rex::VirtualKey::kBack, "BKSP"},   {rex::VirtualKey::kEscape, "ESC"},
    {rex::VirtualKey::kUp, "UP"},       {rex::VirtualKey::kDown, "DOWN"},
    {rex::VirtualKey::kLeft, "LEFT"},   {rex::VirtualKey::kRight, "RIGHT"},
    {rex::VirtualKey::kInsert, "INS"},  {rex::VirtualKey::kDelete, "DEL"},
    {rex::VirtualKey::kHome, "HOME"},   {rex::VirtualKey::kEnd, "END"},
    {rex::VirtualKey::kPrior, "PGUP"},  {rex::VirtualKey::kNext, "PGDN"},
    {rex::VirtualKey::kCapital, "CAPS"},
    {rex::VirtualKey::kOem1, ";"},      {rex::VirtualKey::kOemPlus, "="},
    {rex::VirtualKey::kOemComma, ","},  {rex::VirtualKey::kOemMinus, "-"},
    {rex::VirtualKey::kOemPeriod, "."}, {rex::VirtualKey::kOem2, "/"},
    {rex::VirtualKey::kOem3, "`"},      {rex::VirtualKey::kOem4, "["},
    {rex::VirtualKey::kOem5, "\\"},     {rex::VirtualKey::kOem6, "]"},
    {rex::VirtualKey::kOem7, "'"},
    {rex::VirtualKey::kNumpad0, "NUM0"}, {rex::VirtualKey::kNumpad1, "NUM1"},
    {rex::VirtualKey::kNumpad2, "NUM2"}, {rex::VirtualKey::kNumpad3, "NUM3"},
    {rex::VirtualKey::kNumpad4, "NUM4"}, {rex::VirtualKey::kNumpad5, "NUM5"},
    {rex::VirtualKey::kNumpad6, "NUM6"}, {rex::VirtualKey::kNumpad7, "NUM7"},
    {rex::VirtualKey::kNumpad8, "NUM8"}, {rex::VirtualKey::kNumpad9, "NUM9"},
    {rex::VirtualKey::kF1, "F1"},       {rex::VirtualKey::kF2, "F2"},
    {rex::VirtualKey::kF3, "F3"},       {rex::VirtualKey::kF4, "F4"},
    {rex::VirtualKey::kF5, "F5"},       {rex::VirtualKey::kF6, "F6"},
    {rex::VirtualKey::kF7, "F7"},       {rex::VirtualKey::kF8, "F8"},
    {rex::VirtualKey::kF9, "F9"},       {rex::VirtualKey::kF10, "F10"},
    {rex::VirtualKey::kF11, "F11"},     {rex::VirtualKey::kF12, "F12"},
};

constexpr rex::MouseButton kBindableMouseButtons[] = {
    rex::MouseButton::kLeft,
    rex::MouseButton::kRight,
    rex::MouseButton::kMiddle,
    rex::MouseButton::kX1,
    rex::MouseButton::kX2,
};

const char* MouseButtonToName(rex::MouseButton mb) {
  switch (mb) {
    case rex::MouseButton::kLeft: return "LMB";
    case rex::MouseButton::kRight: return "RMB";
    case rex::MouseButton::kMiddle: return "MMB";
    case rex::MouseButton::kX1: return "MB4";
    case rex::MouseButton::kX2: return "MB5";
    default: return "NONE";
  }
}

bool ParseMouseButtonName(std::string_view s, rex::MouseButton& out) {
  if (s == "LMB") { out = rex::MouseButton::kLeft; return true; }
  if (s == "RMB") { out = rex::MouseButton::kRight; return true; }
  if (s == "MMB") { out = rex::MouseButton::kMiddle; return true; }
  if (s == "MB4") { out = rex::MouseButton::kX1; return true; }
  if (s == "MB5") { out = rex::MouseButton::kX2; return true; }
  return false;
}

std::string SerializeBinding(KbmBinding b) {
  if (b.kind == KbmBindKind::kMouse) {
    return std::string("mouse:") + MouseButtonToName(static_cast<rex::MouseButton>(b.code));
  }
  if (b.kind == KbmBindKind::kKey) {
    return std::string("key:") + KbmInput::FormatBindingShort(b);
  }
  return "none";
}

bool ParseBinding(std::string_view s, KbmBinding& out) {
  if (s.starts_with("mouse:")) {
    rex::MouseButton mb = rex::MouseButton::kNone;
    if (ParseMouseButtonName(s.substr(6), mb)) {
      out = KbmBinding::Mouse(mb);
      return true;
    }
    return false;
  }
  if (s.starts_with("key:")) {
    const std::string_view name = s.substr(4);
    for (const auto& entry : kBindableKeys) {
      if (name == entry.name) {
        out = KbmBinding::Key(entry.vk);
        return true;
      }
    }
    return false;
  }
  return false;
}

int16_t EncodeRightStickWithDeadzoneBypass(float norm) {
  const float a = std::abs(norm);
  if (a < 0.002f) return 0;
  const float clamped = std::min(a, 1.0f);
  const float usable = 32767.0f - kGuestRightStickDeadzone - kGuestRightStickMinStep;
  const float mag = kGuestRightStickDeadzone + kGuestRightStickMinStep + clamped * usable;
  const int32_t v = static_cast<int32_t>(std::lround(norm >= 0.0f ? mag : -mag));
  return static_cast<int16_t>(std::clamp(v, -32767, 32767));
}

#ifdef _WIN32
float QuerySdlMouseWindowPixelDensity() {
  using GetMouseFocusFn = void* (*)();
  using GetPixelDensityFn = float (*)(void*);
  static GetMouseFocusFn s_get_focus = nullptr;
  static GetPixelDensityFn s_get_density = nullptr;
  static bool s_resolved = false;
  if (!s_resolved) {
    if (HMODULE sdl = GetModuleHandleW(L"SDL3.dll")) {
      s_get_focus = reinterpret_cast<GetMouseFocusFn>(GetProcAddress(sdl, "SDL_GetMouseFocus"));
      s_get_density =
          reinterpret_cast<GetPixelDensityFn>(GetProcAddress(sdl, "SDL_GetWindowPixelDensity"));
      s_resolved = true;
    }
  }
  if (s_get_focus && s_get_density) {
    if (void* win = s_get_focus()) {
      const float d = s_get_density(win);
      if (d > 0.0f) return d;
    }
  }
  return 1.0f;
}
#endif

}  // namespace

KbmInput& KbmInput::Instance() {
  static KbmInput inst;
  return inst;
}

KbmInput::KbmInput() {
  for (uint32_t i = 0; i < kActionCount; ++i) {
    bindings_[i] = kActionMeta[i].default_bind;
  }
}

void KbmInput::SetInputSystem(rex::hid::IInputSystem* input) {
  std::lock_guard<std::mutex> lock(mtx_);
  input_ = input;
  last_pointer_mode_ = rex::PointerMode::kFree;
  ApplyRawMouseHint();
}

void KbmInput::ApplyRawMouseHint() {
#ifdef _WIN32
  using SetHintFn = bool (*)(const char*, const char*);
  static SetHintFn s_set_hint = nullptr;
  static bool s_resolved = false;
  if (!s_resolved) {
    if (HMODULE sdl = GetModuleHandleW(L"SDL3.dll")) {
      s_set_hint = reinterpret_cast<SetHintFn>(GetProcAddress(sdl, "SDL_SetHint"));
      s_resolved = true;
    }
  }
  if (s_set_hint) {
    const bool raw = raw_mouse_input_.load(std::memory_order_relaxed);
    // SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE:
    // "0" = raw unscaled Win32 WM_INPUT HID deltas (ignores Windows pointer speed & EPP accel).
    // "1" = applies Windows system pointer speed and OS mouse acceleration curve.
    s_set_hint("SDL_MOUSE_RELATIVE_SYSTEM_SCALE", raw ? "0" : "1");
    s_set_hint("SDL_MOUSE_RELATIVE_SPEED_SCALE", "1.0");
  }
#endif
}

void KbmInput::Shutdown() {
  std::lock_guard<std::mutex> lock(mtx_);
  if (input_ && last_pointer_mode_ != rex::PointerMode::kFree) {
    input_->SetPointerMode(rex::PointerMode::kFree);
    last_pointer_mode_ = rex::PointerMode::kFree;
  }
  input_ = nullptr;
}

void KbmInput::LoadSettings(const std::filesystem::path& user_root) {
  std::lock_guard<std::mutex> lock(mtx_);
  settings_path_ = user_root / "kbm_settings.ini";
  std::ifstream in(settings_path_);
  if (!in.is_open()) {
    REXLOG_INFO("KbmInput: using default Crackdown 3 KB&M layout ({})", settings_path_.string());
    return;
  }
  std::string line;
  bool seen_mouse_accel = false;
  bool seen_ctrl_accel = false;
  bool legacy_accel = false;
  bool seen_legacy_accel = false;
  while (std::getline(in, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
      line.pop_back();
    }
    if (line.empty() || line[0] == '#' || line[0] == ';') continue;
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq);
    const std::string v = line.substr(eq + 1);
    try {
      if (k == "enabled") {
        enabled_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "mouse_sensitivity") {
        const int idx = std::clamp(std::stoi(v) - 1, 0, static_cast<int>(kSensitivitySteps) - 1);
        mouse_sens_idx_.store(static_cast<uint32_t>(idx), std::memory_order_relaxed);
      } else if (k == "aim_sensitivity") {
        const int idx = std::clamp(std::stoi(v) - 1, 0, static_cast<int>(kSensitivitySteps) - 1);
        aim_sens_idx_.store(static_cast<uint32_t>(idx), std::memory_order_relaxed);
      } else if (k == "vehicle_sensitivity") {
        const int idx = std::clamp(std::stoi(v) - 1, 0, static_cast<int>(kSensitivitySteps) - 1);
        veh_sens_idx_.store(static_cast<uint32_t>(idx), std::memory_order_relaxed);
      } else if (k == "invert_mouse_y") {
        invert_mouse_y_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "invert_mouse_x") {
        invert_mouse_x_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "aim_toggle") {
        aim_toggle_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "crouch_toggle") {
        crouch_toggle_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "mouse_smoothing") {
        const int p = std::clamp(std::stoi(v), 0, static_cast<int>(kSmoothingPresetCount) - 1);
        smoothing_preset_.store(static_cast<uint32_t>(p), std::memory_order_relaxed);
      } else if (k == "mouse_aim_acceleration") {
        mouse_aim_acceleration_.store(std::stoi(v) != 0, std::memory_order_relaxed);
        seen_mouse_accel = true;
      } else if (k == "ctrl_aim_acceleration") {
        ctrl_aim_acceleration_.store(std::stoi(v) != 0, std::memory_order_relaxed);
        seen_ctrl_accel = true;
      } else if (k == "aim_acceleration") {
        legacy_accel = (std::stoi(v) != 0);
        seen_legacy_accel = true;
      } else if (k == "raw_mouse_input") {
        raw_mouse_input_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "ctrl_look_sensitivity") {
        const int idx = std::clamp(std::stoi(v) - 1, 0, static_cast<int>(kSensitivitySteps) - 1);
        ctrl_look_sens_idx_.store(static_cast<uint32_t>(idx), std::memory_order_relaxed);
      } else if (k == "ctrl_aim_sensitivity") {
        const int idx = std::clamp(std::stoi(v) - 1, 0, static_cast<int>(kSensitivitySteps) - 1);
        ctrl_aim_sens_idx_.store(static_cast<uint32_t>(idx), std::memory_order_relaxed);
      } else if (k == "ctrl_vehicle_sensitivity") {
        const int idx = std::clamp(std::stoi(v) - 1, 0, static_cast<int>(kSensitivitySteps) - 1);
        ctrl_veh_sens_idx_.store(static_cast<uint32_t>(idx), std::memory_order_relaxed);
      } else if (k == "ctrl_invert_y") {
        ctrl_invert_y_.store(std::stoi(v) != 0, std::memory_order_relaxed);
        ctrl_invert_y_dirty_.store(true, std::memory_order_relaxed);
      } else if (k == "ctrl_invert_x") {
        ctrl_invert_x_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "ctrl_aim_toggle") {
        ctrl_aim_toggle_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "ctrl_crouch_toggle") {
        ctrl_crouch_toggle_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else if (k == "ctrl_deadzone") {
        const int p = std::clamp(std::stoi(v), 0, static_cast<int>(kDeadzonePresetCount) - 1);
        ctrl_deadzone_preset_.store(static_cast<uint32_t>(p), std::memory_order_relaxed);
      } else if (k == "ctrl_rumble") {
        const int p = std::clamp(std::stoi(v), 0, static_cast<int>(kRumblePresetCount) - 1);
        ctrl_rumble_preset_.store(static_cast<uint32_t>(p), std::memory_order_relaxed);
      } else if (k == "mouse_wheel_swap") {
        const int p = std::clamp(std::stoi(v), 0, static_cast<int>(kWheelSwapPresetCount) - 1);
        wheel_swap_preset_.store(static_cast<uint32_t>(p), std::memory_order_relaxed);
      } else if (k == "auto_center_camera") {
        auto_center_camera_.store(std::stoi(v) != 0, std::memory_order_relaxed);
      } else {
        for (uint32_t i = 0; i < kActionCount; ++i) {
          if (k == kActionMeta[i].ini_key) {
            KbmBinding parsed{};
            if (ParseBinding(v, parsed)) {
              bindings_[i] = parsed;
            }
            break;
          }
        }
      }
    } catch (...) {
    }
  }
  if (seen_legacy_accel) {
    if (!seen_mouse_accel) {
      mouse_aim_acceleration_.store(legacy_accel, std::memory_order_relaxed);
    }
    if (!seen_ctrl_accel) {
      ctrl_aim_acceleration_.store(legacy_accel, std::memory_order_relaxed);
    }
  }
  ApplyRawMouseHint();
  REXLOG_INFO(
      "KbmInput: loaded settings (enabled={}, sens={}, aim={}, veh={}, invertY={}, mouseAccel={}, ctrlAccel={}, rawMouse={})",
      enabled_.load() ? "ON" : "OFF", mouse_sens_idx_.load() + 1, aim_sens_idx_.load() + 1,
      veh_sens_idx_.load() + 1, invert_mouse_y_.load() ? "ON" : "OFF",
      mouse_aim_acceleration_.load() ? "ON" : "OFF",
      ctrl_aim_acceleration_.load() ? "ON" : "OFF",
      raw_mouse_input_.load() ? "ON" : "OFF");
}

void KbmInput::SaveSettingsLocked() {
  if (settings_path_.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(settings_path_.parent_path(), ec);
  std::ofstream out(settings_path_, std::ios::trunc);
  if (!out.is_open()) return;
  out << "# Project Sunburst - Keyboard & Mouse settings (Crackdown 3 layout)\n";
  out << "enabled=" << (enabled_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "mouse_sensitivity=" << (mouse_sens_idx_.load(std::memory_order_relaxed) + 1) << "\n";
  out << "aim_sensitivity=" << (aim_sens_idx_.load(std::memory_order_relaxed) + 1) << "\n";
  out << "vehicle_sensitivity=" << (veh_sens_idx_.load(std::memory_order_relaxed) + 1) << "\n";
  out << "invert_mouse_y=" << (invert_mouse_y_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "invert_mouse_x=" << (invert_mouse_x_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "aim_toggle=" << (aim_toggle_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "crouch_toggle=" << (crouch_toggle_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "mouse_smoothing=" << smoothing_preset_.load(std::memory_order_relaxed) << "\n";
  out << "mouse_aim_acceleration=" << (mouse_aim_acceleration_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "raw_mouse_input=" << (raw_mouse_input_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "ctrl_look_sensitivity=" << (ctrl_look_sens_idx_.load(std::memory_order_relaxed) + 1) << "\n";
  out << "ctrl_aim_sensitivity=" << (ctrl_aim_sens_idx_.load(std::memory_order_relaxed) + 1) << "\n";
  out << "ctrl_vehicle_sensitivity=" << (ctrl_veh_sens_idx_.load(std::memory_order_relaxed) + 1) << "\n";
  out << "ctrl_invert_y=" << (ctrl_invert_y_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "ctrl_aim_acceleration=" << (ctrl_aim_acceleration_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "ctrl_invert_x=" << (ctrl_invert_x_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "ctrl_aim_toggle=" << (ctrl_aim_toggle_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "ctrl_crouch_toggle=" << (ctrl_crouch_toggle_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  out << "ctrl_deadzone=" << ctrl_deadzone_preset_.load(std::memory_order_relaxed) << "\n";
  out << "ctrl_rumble=" << ctrl_rumble_preset_.load(std::memory_order_relaxed) << "\n";
  out << "mouse_wheel_swap=" << wheel_swap_preset_.load(std::memory_order_relaxed) << "\n";
  out << "auto_center_camera=" << (auto_center_camera_.load(std::memory_order_relaxed) ? 1 : 0) << "\n";
  for (uint32_t i = 0; i < kActionCount; ++i) {
    out << kActionMeta[i].ini_key << "=" << SerializeBinding(bindings_[i]) << "\n";
  }
}

void KbmInput::SaveSettings() {
  std::lock_guard<std::mutex> lock(mtx_);
  SaveSettingsLocked();
}

void KbmInput::ResetBindingsToDefaults() {
  std::lock_guard<std::mutex> lock(mtx_);
  for (uint32_t i = 0; i < kActionCount; ++i) {
    bindings_[i] = kActionMeta[i].default_bind;
  }
  SaveSettingsLocked();
}

void KbmInput::NotifyGameplayTick(GameplayContext ctx) {
  last_gameplay_ms_.store(NowMs(), std::memory_order_relaxed);
  gameplay_ctx_.store(static_cast<uint8_t>(ctx), std::memory_order_relaxed);
}

void KbmInput::NotifyMenuActive() {
  last_menu_ms_.store(NowMs(), std::memory_order_relaxed);
}

void KbmInput::NotifyKttcMenuOpen(bool open) {
  last_kttc_open_ms_.store(open ? NowMs() : 0, std::memory_order_relaxed);
}

bool KbmInput::IsKttcMenuOpenNow() const {
  const int64_t t = last_kttc_open_ms_.load(std::memory_order_relaxed);
  if (t == 0) return false;
  return (NowMs() - t) <= 120;
}

int32_t KbmInput::PollKttcArrowLR(bool active, bool& out_is_repeat) {
  out_is_repeat = false;
  if (!input_ || !enabled_.load(std::memory_order_relaxed) || rexglue_guide::IsOpen()) {
    std::lock_guard<std::mutex> lock(mtx_);
    prev_kttc_left_ = false;
    prev_kttc_right_ = false;
    kttc_lr_next_repeat_ms_ = 0;
    return 0;
  }

  const bool left_down = input_->IsKeyDown(rex::VirtualKey::kLeft);
  const bool right_down = input_->IsKeyDown(rex::VirtualKey::kRight);
  const int64_t now = NowMs();

  std::lock_guard<std::mutex> lock(mtx_);
  if (!active || (left_down == right_down)) {
    prev_kttc_left_ = left_down;
    prev_kttc_right_ = right_down;
    kttc_lr_next_repeat_ms_ = 0;
    return 0;
  }

  constexpr int64_t kInitialRepeatMs = 350;
  constexpr int64_t kRepeatIntervalMs = 100;
  if (left_down) {
    if (!prev_kttc_left_) {
      prev_kttc_left_ = true;
      prev_kttc_right_ = false;
      kttc_lr_next_repeat_ms_ = now + kInitialRepeatMs;
      return -1;
    }
    if (kttc_lr_next_repeat_ms_ != 0 && now >= kttc_lr_next_repeat_ms_) {
      kttc_lr_next_repeat_ms_ = now + kRepeatIntervalMs;
      out_is_repeat = true;
      return -1;
    }
  } else {
    if (!prev_kttc_right_) {
      prev_kttc_right_ = true;
      prev_kttc_left_ = false;
      kttc_lr_next_repeat_ms_ = now + kInitialRepeatMs;
      return 1;
    }
    if (kttc_lr_next_repeat_ms_ != 0 && now >= kttc_lr_next_repeat_ms_) {
      kttc_lr_next_repeat_ms_ = now + kRepeatIntervalMs;
      out_is_repeat = true;
      return 1;
    }
  }
  return 0;
}

bool KbmInput::IsInMenuNow() const {
  if (rexglue_guide::IsOpen()) return true;
  const int64_t now = NowMs();
  const int64_t gp = last_gameplay_ms_.load(std::memory_order_relaxed);
  const int64_t menu = last_menu_ms_.load(std::memory_order_relaxed);
  if (menu != 0 && (now - menu) < 60) return true;
  if (gp == 0 || (now - gp) > 160) return true;
  return false;
}

bool KbmInput::IsHostSpaceDown() const {
  return input_ && !rexglue_guide::IsOpen() && input_->IsKeyDown(rex::VirtualKey::kSpace);
}

void KbmInput::SetEnabled(bool enabled) {
  enabled_.store(enabled, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(mtx_);
  if (!enabled && input_ && last_pointer_mode_ != rex::PointerMode::kFree) {
    input_->SetPointerMode(rex::PointerMode::kFree);
    last_pointer_mode_ = rex::PointerMode::kFree;
  }
  aim_toggled_on_ = false;
  crouch_toggled_on_ = false;
  carry_dx_ = 0.0f;
  carry_dy_ = 0.0f;
  smooth_dx_ = 0.0f;
  smooth_dy_ = 0.0f;
  pending_mouse_yaw_ = 0.0f;
  pending_mouse_pitch_ = 0.0f;
  SaveSettingsLocked();
}

void KbmInput::SetMouseSensitivityIdx(uint32_t idx) {
  mouse_sens_idx_.store(std::min(idx, kSensitivitySteps - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetAimSensitivityIdx(uint32_t idx) {
  aim_sens_idx_.store(std::min(idx, kSensitivitySteps - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetVehicleSensitivityIdx(uint32_t idx) {
  veh_sens_idx_.store(std::min(idx, kSensitivitySteps - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetInvertMouseY(bool v) {
  invert_mouse_y_.store(v, std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetInvertMouseX(bool v) {
  invert_mouse_x_.store(v, std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetAimToggle(bool v) {
  aim_toggle_.store(v, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(mtx_);
  aim_toggled_on_ = false;
  SaveSettingsLocked();
}

void KbmInput::SetCrouchToggle(bool v) {
  crouch_toggle_.store(v, std::memory_order_relaxed);
  std::lock_guard<std::mutex> lock(mtx_);
  crouch_toggled_on_ = false;
  SaveSettingsLocked();
}

void KbmInput::SetMouseSmoothingPreset(uint32_t preset) {
  smoothing_preset_.store(std::min(preset, kSmoothingPresetCount - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetMouseAimAcceleration(bool v) {
  mouse_aim_acceleration_.store(v, std::memory_order_relaxed);
  REXLOG_INFO("KbmInput: mouse aim acceleration -> {}", v ? "ON (speed ramp)" : "OFF (1:1 linear)");
  SaveSettings();
}

void KbmInput::SetCtrlAimAcceleration(bool v) {
  ctrl_aim_acceleration_.store(v, std::memory_order_relaxed);
  REXLOG_INFO("KbmInput: controller aim acceleration -> {}", v ? "ON (Xbox curve)" : "OFF (1:1 linear)");
  SaveSettings();
}

void KbmInput::SetCtrlInvertX(bool v) {
  ctrl_invert_x_.store(v, std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetCtrlAimToggle(bool v) {
  ctrl_aim_toggle_.store(v, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(mtx_);
    ctrl_aim_toggled_on_ = false;
    SaveSettingsLocked();
  }
}

void KbmInput::SetCtrlCrouchToggle(bool v) {
  ctrl_crouch_toggle_.store(v, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(mtx_);
    ctrl_crouch_toggled_on_ = false;
    SaveSettingsLocked();
  }
}

void KbmInput::SetCtrlDeadzonePreset(uint32_t preset) {
  ctrl_deadzone_preset_.store(std::min(preset, kDeadzonePresetCount - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetCtrlRumblePreset(uint32_t preset) {
  ctrl_rumble_preset_.store(std::min(preset, kRumblePresetCount - 1u), std::memory_order_relaxed);
  SaveSettings();
}

float KbmInput::GetCtrlRumbleScale() const {
  static constexpr float kScales[kRumblePresetCount] = {0.0f, 0.25f, 0.50f, 0.75f, 1.0f};
  const uint32_t p = ctrl_rumble_preset_.load(std::memory_order_relaxed);
  return kScales[p < kRumblePresetCount ? p : (kRumblePresetCount - 1u)];
}

void KbmInput::SetWheelSwapPreset(uint32_t preset) {
  wheel_swap_preset_.store(std::min(preset, kWheelSwapPresetCount - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetAutoCenterCamera(bool v) {
  auto_center_camera_.store(v, std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetRawMouseInput(bool v) {
  raw_mouse_input_.store(v, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(mtx_);
    ApplyRawMouseHint();
    carry_dx_ = 0.0f;
    carry_dy_ = 0.0f;
    smooth_dx_ = 0.0f;
    smooth_dy_ = 0.0f;
    pending_mouse_yaw_ = 0.0f;
    pending_mouse_pitch_ = 0.0f;
    SaveSettingsLocked();
  }
  REXLOG_INFO("KbmInput: raw mouse input -> {}", v ? "ON (WM_INPUT unscaled)" : "OFF (OS curve)");
}

void KbmInput::SetCtrlLookSensitivityIdx(uint32_t idx) {
  ctrl_look_sens_idx_.store(std::min(idx, kSensitivitySteps - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetCtrlAimSensitivityIdx(uint32_t idx) {
  ctrl_aim_sens_idx_.store(std::min(idx, kSensitivitySteps - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetCtrlVehicleSensitivityIdx(uint32_t idx) {
  ctrl_veh_sens_idx_.store(std::min(idx, kSensitivitySteps - 1u), std::memory_order_relaxed);
  SaveSettings();
}

void KbmInput::SetCtrlInvertY(bool v) {
  ctrl_invert_y_.store(v, std::memory_order_relaxed);
  ctrl_invert_y_dirty_.store(true, std::memory_order_relaxed);
  SaveSettings();
}

bool KbmInput::ConsumeDirectMouseLook(float& out_dyaw, float& out_dpitch) {
  if (!enabled_.load(std::memory_order_relaxed)) {
    out_dyaw = 0.0f;
    out_dpitch = 0.0f;
    return false;
  }
  std::lock_guard<std::mutex> lock(mtx_);
  last_direct_mouse_consume_ms_.store(NowMs(), std::memory_order_relaxed);
  out_dyaw = pending_mouse_yaw_;
  out_dpitch = pending_mouse_pitch_;
  pending_mouse_yaw_ = 0.0f;
  pending_mouse_pitch_ = 0.0f;
  return (out_dyaw != 0.0f || out_dpitch != 0.0f);
}

bool KbmInput::WasMouseMovedRecently() const {
  const int64_t t = last_mouse_move_ms_.load(std::memory_order_relaxed);
  return t != 0 && (NowMs() - t) < 500;
}

float KbmInput::GetControllerLookSpeedMult() const {
  return EvalControllerLookScale(ctrl_look_sens_idx_.load(std::memory_order_relaxed));
}

float KbmInput::GetControllerAimSpeedMult() const {
  return GetControllerLookSpeedMult() *
         EvalRelativeSensScale(ctrl_aim_sens_idx_.load(std::memory_order_relaxed));
}

float KbmInput::GetControllerVehicleSpeedMult() const {
  return GetControllerLookSpeedMult() *
         EvalRelativeSensScale(ctrl_veh_sens_idx_.load(std::memory_order_relaxed));
}

float KbmInput::GetControllerActiveSpeedMult(uint32_t guest_mode) const {
  const auto gctx = static_cast<GameplayContext>(gameplay_ctx_.load(std::memory_order_relaxed));
  if (gctx != GameplayContext::kOnFoot) {
    return GetControllerVehicleSpeedMult();
  }
  if (guest_mode > 0u || ctrl_aiming_.load(std::memory_order_relaxed)) {
    return GetControllerAimSpeedMult();
  }
  return GetControllerLookSpeedMult();
}

KbmBinding KbmInput::GetBinding(KbmAction action) const {
  const uint32_t idx = static_cast<uint32_t>(action);
  if (idx >= kActionCount) return {};
  std::lock_guard<std::mutex> lock(mtx_);
  return bindings_[idx];
}

void KbmInput::SetBinding(KbmAction action, KbmBinding binding) {
  const uint32_t idx = static_cast<uint32_t>(action);
  if (idx >= kActionCount) return;
  std::lock_guard<std::mutex> lock(mtx_);
  bindings_[idx] = binding;
  SaveSettingsLocked();
}

const char* KbmInput::GetActionDisplayName(KbmAction action) {
  const uint32_t idx = static_cast<uint32_t>(action);
  return (idx < kActionCount) ? kActionMeta[idx].display_name : "UNKNOWN";
}

const char* KbmInput::GetActionDescription(KbmAction action) {
  const uint32_t idx = static_cast<uint32_t>(action);
  return (idx < kActionCount) ? kActionMeta[idx].description : "";
}

std::string KbmInput::FormatBindingShort(KbmBinding binding) {
  if (binding.kind == KbmBindKind::kMouse) {
    return MouseButtonToName(static_cast<rex::MouseButton>(binding.code));
  }
  if (binding.kind == KbmBindKind::kKey) {
    const auto vk = static_cast<rex::VirtualKey>(binding.code);
    for (const auto& entry : kBindableKeys) {
      if (entry.vk == vk) return entry.name;
    }
    return "KEY";
  }
  return "NONE";
}

bool KbmInput::IsBindingDown(KbmBinding b) const {
  if (!input_) return false;
  if (b.kind == KbmBindKind::kKey) {
    return input_->IsKeyDown(static_cast<rex::VirtualKey>(b.code));
  }
  if (b.kind == KbmBindKind::kMouse) {
    return input_->IsButtonDown(static_cast<rex::MouseButton>(b.code));
  }
  return false;
}

bool KbmInput::IsActionDown(KbmAction a) const {
  const uint32_t idx = static_cast<uint32_t>(a);
  if (idx >= kActionCount) return false;
  return IsBindingDown(bindings_[idx]);
}

bool KbmInput::IsAnyKeyOrMouseDown() const {
  if (!input_) return false;
  if (input_->IsAnyKeyDown() || input_->IsAnyButtonDown()) return true;
  return false;
}

void KbmInput::StartKeyCapture(KbmAction action) {
  if (static_cast<uint32_t>(action) >= kActionCount) return;
  std::lock_guard<std::mutex> lock(mtx_);
  capture_action_.store(static_cast<int32_t>(action), std::memory_order_relaxed);
  capture_armed_ = false;
}

void KbmInput::CancelKeyCapture() {
  std::lock_guard<std::mutex> lock(mtx_);
  capture_action_.store(-1, std::memory_order_relaxed);
  capture_armed_ = false;
  menu_suppress_until_ms_ = NowMs() + 260;
}

bool KbmInput::PollKeyCapture(bool& out_assigned) {
  out_assigned = false;
  std::lock_guard<std::mutex> lock(mtx_);
  const int32_t act = capture_action_.load(std::memory_order_relaxed);
  if (act < 0 || act >= static_cast<int32_t>(kActionCount) || !input_) {
    return false;
  }

  // Wait until user releases the Enter/Space/A key that initiated capture.
  if (!capture_armed_) {
    if (!IsAnyKeyOrMouseDown()) {
      capture_armed_ = true;
    }
    return false;
  }

  // Escape cancels capture without modifying the binding.
  if (input_->IsKeyDown(rex::VirtualKey::kEscape)) {
    capture_action_.store(-1, std::memory_order_relaxed);
    capture_armed_ = false;
    menu_suppress_until_ms_ = NowMs() + 280;
    return true;
  }

  // Check mouse buttons first.
  for (rex::MouseButton mb : kBindableMouseButtons) {
    if (input_->IsButtonDown(mb)) {
      bindings_[static_cast<uint32_t>(act)] = KbmBinding::Mouse(mb);
      capture_action_.store(-1, std::memory_order_relaxed);
      capture_armed_ = false;
      menu_suppress_until_ms_ = NowMs() + 280;
      out_assigned = true;
      break;
    }
  }
  if (!out_assigned) {
    for (const auto& entry : kBindableKeys) {
      if (entry.vk == rex::VirtualKey::kEscape) continue;
      if (input_->IsKeyDown(entry.vk)) {
        bindings_[static_cast<uint32_t>(act)] = KbmBinding::Key(entry.vk);
        capture_action_.store(-1, std::memory_order_relaxed);
        capture_armed_ = false;
        menu_suppress_until_ms_ = NowMs() + 280;
        out_assigned = true;
        break;
      }
    }
  }

  if (out_assigned) {
    SaveSettingsLocked();
    return true;
  }
  return false;
}

void KbmInput::UpdatePointerMode(bool in_menu) {
  if (!input_) return;
  const bool want_lock = enabled_.load(std::memory_order_relaxed) && !in_menu &&
                         !rexglue_guide::IsOpen() &&
                         capture_action_.load(std::memory_order_relaxed) < 0;
  // Hide the OS Windows cursor inside the game window (kHidden) in menus and controller gameplay:
  // - In menus, D3D12ImmediateDrawer renders our custom Crackdown 2 Agency HUD cursor.
  // - When RexLiveless Guide / ImGui is open or window loses focus, InputSystem::GetPointerModeToApply()
  //   automatically switches back to kFree so the OS cursor returns cleanly with zero double-cursor.
  MouseMenu::Instance().SetMenuCursorAllowed(in_menu);
  const rex::PointerMode desired =
      want_lock ? rex::PointerMode::kLocked : rex::PointerMode::kHidden;
  if (desired != last_pointer_mode_) {
    if (desired == rex::PointerMode::kLocked) {
      ApplyRawMouseHint();
    }
    input_->SetPointerMode(desired);
    last_pointer_mode_ = desired;
    REXLOG_INFO("KbmInput: pointer mode -> {}",
                desired == rex::PointerMode::kLocked ? "LOCKED (gameplay)" : "HIDDEN (custom cursor)");
    if (desired == rex::PointerMode::kLocked) {
      discard_next_motion_ = true;
      carry_dx_ = 0.0f;
      carry_dy_ = 0.0f;
      smooth_dx_ = 0.0f;
      smooth_dy_ = 0.0f;
      pending_mouse_yaw_ = 0.0f;
      pending_mouse_pitch_ = 0.0f;
      (void)input_->TakeMotion();
      (void)input_->TakeWheel();
    }
  }
}

void KbmInput::ApplyToGuestPad(uint8_t* guest_base, uint32_t user, uint32_t state_ea,
                               bool from_gameplay) {
  if (user != 0 || !guest_base || !state_ea) return;

  std::lock_guard<std::mutex> lock(mtx_);
  if (!input_) return;

  // Sync Controller Invert Y with Crackdown 2's native g_InvertY (0x83800A45) even when KB&M is OFF.
  if (ctrl_invert_y_dirty_.exchange(false, std::memory_order_relaxed)) {
    *rex::memory::GuestPtr<uint8_t*>(guest_base, kGuestInvertYAddr) =
        ctrl_invert_y_.load(std::memory_order_relaxed) ? 1u : 0u;
  }

  // Record live physical controller state before merging KB&M so controller sensitivity hooks
  // and cursor auto-hide know when the player is actively using a gamepad.
  auto* st = rex::memory::GuestPtr<uint8_t*>(guest_base, state_ea);
  const uint16_t raw_btns = rex::memory::load_and_swap<uint16_t>(st + 4);
  const uint8_t raw_lt = st[6];
  const uint8_t raw_rt = st[7];
  const int16_t raw_lx = rex::memory::load_and_swap<int16_t>(st + 8);
  const int16_t raw_ly = rex::memory::load_and_swap<int16_t>(st + 10);
  const int16_t raw_rx = rex::memory::load_and_swap<int16_t>(st + 12);
  const int16_t raw_ry = rex::memory::load_and_swap<int16_t>(st + 14);
  uint16_t ctrl_btns = raw_btns;
  uint8_t ctrl_lt = raw_lt;
  int16_t ctrl_lx = raw_lx;
  int16_t ctrl_ly = raw_ly;
  int16_t ctrl_rx = raw_rx;
  int16_t ctrl_ry = raw_ry;
  {
    const bool ctrl_active =
        raw_btns != 0u || raw_lt > 30u || raw_rt > 30u ||
        std::abs(static_cast<int32_t>(raw_lx)) > 9000 ||
        std::abs(static_cast<int32_t>(raw_ly)) > 9000 ||
        std::abs(static_cast<int32_t>(raw_rx)) > 9000 ||
        std::abs(static_cast<int32_t>(raw_ry)) > 9000;
    if (ctrl_active) {
      MouseMenu::Instance().OnControllerActivity();
    } else if (enabled_.load(std::memory_order_relaxed) &&
               (input_->IsAnyKeyDown() || input_->IsAnyButtonDown())) {
      MouseMenu::Instance().OnKbmActivity();
    }
    if (from_gameplay) {
      ctrl_aiming_.store(raw_lt > 30u || (raw_btns & kBtnRS) != 0u, std::memory_order_relaxed);
      ctrl_rstick_active_.store(
          std::abs(static_cast<int32_t>(raw_rx)) > 8689 ||
              std::abs(static_cast<int32_t>(raw_ry)) > 8689,
          std::memory_order_relaxed);
    }
  }

  const bool enabled = enabled_.load(std::memory_order_relaxed);
  const uint32_t pause_scr =
      rex::memory::load_and_swap<uint32_t>(rex::memory::GuestPtr<uint8_t*>(guest_base, 0x838016B0u));
  const bool guest_menu_blocking =
      (pause_scr != 0u && *rex::memory::GuestPtr<uint8_t*>(guest_base, pause_scr + 332u) != 0u);
  const bool in_menu = guest_menu_blocking || IsInMenuNow();
  UpdatePointerMode(in_menu);

  if (!enabled || rexglue_guide::IsOpen()) {
    // Still apply controller-only settings (deadzone, invert X, aim/crouch toggle) even when
    // KB&M input is disabled.
    const bool in_menu_disabled = IsInMenuNow();
    if (!in_menu_disabled && !rexglue_guide::IsOpen()) {
      const auto gctx = static_cast<GameplayContext>(gameplay_ctx_.load(std::memory_order_relaxed));
      const uint32_t dz_preset = ctrl_deadzone_preset_.load(std::memory_order_relaxed);
      if (dz_preset < 5u) {
        static constexpr float kDzFrac[5] = {0.05f, 0.10f, 0.15f, 0.20f, 0.25f};
        const float dz = kDzFrac[dz_preset];
        auto remap_stick = [&](int16_t sx, int16_t sy, bool bypass_guest_dz,
                               int16_t& ox, int16_t& oy) {
          const float nx = std::clamp(static_cast<float>(sx) / 32767.0f, -1.0f, 1.0f);
          const float ny = std::clamp(static_cast<float>(sy) / 32767.0f, -1.0f, 1.0f);
          const float mag = std::hypot(nx, ny);
          if (mag <= dz) {
            ox = 0;
            oy = 0;
            return;
          }
          const float norm = std::min((mag - dz) / (1.0f - dz), 1.0f);
          const float scale = bypass_guest_dz
                                  ? ((kGuestRightStickDeadzone + kGuestRightStickMinStep +
                                      norm * (32767.0f - kGuestRightStickDeadzone - kGuestRightStickMinStep)) /
                                     mag)
                                  : ((norm * 32767.0f) / mag);
          ox = static_cast<int16_t>(std::clamp(std::lround(nx * scale), -32767L, 32767L));
          oy = static_cast<int16_t>(std::clamp(std::lround(ny * scale), -32767L, 32767L));
        };
        remap_stick(ctrl_lx, ctrl_ly, false, ctrl_lx, ctrl_ly);
        remap_stick(ctrl_rx, ctrl_ry, true, ctrl_rx, ctrl_ry);
      }
      if (ctrl_invert_x_.load(std::memory_order_relaxed) && ctrl_rx != 0) {
        const int32_t neg = -static_cast<int32_t>(ctrl_rx);
        ctrl_rx = static_cast<int16_t>(std::clamp(neg, -32767, 32767));
      }
      if (from_gameplay && gctx == GameplayContext::kOnFoot) {
        if (ctrl_aim_toggle_.load(std::memory_order_relaxed)) {
          const bool raw_aim = (raw_lt > 60u);
          if (raw_aim && !prev_ctrl_aim_down_) ctrl_aim_toggled_on_ = !ctrl_aim_toggled_on_;
          prev_ctrl_aim_down_ = raw_aim;
          ctrl_lt = ctrl_aim_toggled_on_ ? 255u : 0u;
        } else {
          ctrl_aim_toggled_on_ = false;
          prev_ctrl_aim_down_ = false;
        }
        if (ctrl_crouch_toggle_.load(std::memory_order_relaxed)) {
          const bool raw_cr = (raw_btns & kBtnLS) != 0u;
          if (raw_cr && !prev_ctrl_crouch_down_) ctrl_crouch_toggled_on_ = !ctrl_crouch_toggled_on_;
          prev_ctrl_crouch_down_ = raw_cr;
          if (ctrl_crouch_toggled_on_) ctrl_btns |= kBtnLS;
          else ctrl_btns &= static_cast<uint16_t>(~kBtnLS);
        } else {
          ctrl_crouch_toggled_on_ = false;
          prev_ctrl_crouch_down_ = false;
        }
      }
      if (ctrl_btns != raw_btns || ctrl_lt != raw_lt || ctrl_lx != raw_lx ||
          ctrl_ly != raw_ly || ctrl_rx != raw_rx || ctrl_ry != raw_ry) {
        const uint32_t pkt = rex::memory::load_and_swap<uint32_t>(st + 0);
        rex::memory::store_and_swap<uint32_t>(st + 0, pkt + 1u);
        rex::memory::store_and_swap<uint16_t>(st + 4, ctrl_btns);
        st[6] = ctrl_lt;
        rex::memory::store_and_swap<int16_t>(st + 8, ctrl_lx);
        rex::memory::store_and_swap<int16_t>(st + 10, ctrl_ly);
        rex::memory::store_and_swap<int16_t>(st + 12, ctrl_rx);
        rex::memory::store_and_swap<int16_t>(st + 14, ctrl_ry);
      }
    }
    return;
  }

  // Apply controller-only adjustments (deadzone, invert X, aim/crouch toggle) during gameplay.
  if (!in_menu) {
    const auto gctx_ctrl = static_cast<GameplayContext>(gameplay_ctx_.load(std::memory_order_relaxed));
    const uint32_t dz_preset = ctrl_deadzone_preset_.load(std::memory_order_relaxed);
    if (dz_preset < 5u) {
      static constexpr float kDzFrac[5] = {0.05f, 0.10f, 0.15f, 0.20f, 0.25f};
      const float dz = kDzFrac[dz_preset];
      auto remap_stick = [&](int16_t sx, int16_t sy, bool bypass_guest_dz,
                             int16_t& ox, int16_t& oy) {
        const float nx = std::clamp(static_cast<float>(sx) / 32767.0f, -1.0f, 1.0f);
        const float ny = std::clamp(static_cast<float>(sy) / 32767.0f, -1.0f, 1.0f);
        const float mag = std::hypot(nx, ny);
        if (mag <= dz) {
          ox = 0;
          oy = 0;
          return;
        }
        const float norm = std::min((mag - dz) / (1.0f - dz), 1.0f);
        const float scale = bypass_guest_dz
                                ? ((kGuestRightStickDeadzone + kGuestRightStickMinStep +
                                    norm * (32767.0f - kGuestRightStickDeadzone - kGuestRightStickMinStep)) /
                                   mag)
                                : ((norm * 32767.0f) / mag);
        ox = static_cast<int16_t>(std::clamp(std::lround(nx * scale), -32767L, 32767L));
        oy = static_cast<int16_t>(std::clamp(std::lround(ny * scale), -32767L, 32767L));
      };
      remap_stick(ctrl_lx, ctrl_ly, false, ctrl_lx, ctrl_ly);
      remap_stick(ctrl_rx, ctrl_ry, true, ctrl_rx, ctrl_ry);
    }
    if (ctrl_invert_x_.load(std::memory_order_relaxed) && ctrl_rx != 0) {
      const int32_t neg = -static_cast<int32_t>(ctrl_rx);
      ctrl_rx = static_cast<int16_t>(std::clamp(neg, -32767, 32767));
    }
    if (from_gameplay && gctx_ctrl == GameplayContext::kOnFoot) {
      if (ctrl_aim_toggle_.load(std::memory_order_relaxed)) {
        const bool raw_aim = (raw_lt > 60u);
        if (raw_aim && !prev_ctrl_aim_down_) ctrl_aim_toggled_on_ = !ctrl_aim_toggled_on_;
        prev_ctrl_aim_down_ = raw_aim;
        ctrl_lt = ctrl_aim_toggled_on_ ? 255u : 0u;
      } else {
        ctrl_aim_toggled_on_ = false;
        prev_ctrl_aim_down_ = false;
      }
      if (ctrl_crouch_toggle_.load(std::memory_order_relaxed)) {
        const bool raw_cr = (raw_btns & kBtnLS) != 0u;
        if (raw_cr && !prev_ctrl_crouch_down_) ctrl_crouch_toggled_on_ = !ctrl_crouch_toggled_on_;
        prev_ctrl_crouch_down_ = raw_cr;
        if (ctrl_crouch_toggled_on_) ctrl_btns |= kBtnLS;
        else ctrl_btns &= static_cast<uint16_t>(~kBtnLS);
      } else {
        ctrl_crouch_toggled_on_ = false;
        prev_ctrl_crouch_down_ = false;
      }
    }
  }

  const int64_t now_ms = NowMs();

  // During key capture or post-capture cooldown, suppress all KB&M injection.
  if (capture_action_.load(std::memory_order_relaxed) >= 0 || now_ms < menu_suppress_until_ms_) {
    if (from_gameplay) {
      (void)input_->TakeMotion();
      (void)input_->TakeWheel();
    }
    return;
  }

  // Track Menu <-> Gameplay transition to prevent Esc double-triggering.
  const bool pause_down = IsActionDown(KbmAction::kPause);
  if (in_menu != prev_in_menu_) {
    if (pause_down) {
      esc_lockout_until_release_ = true;
    }
    aim_toggled_on_ = false;
    crouch_toggled_on_ = false;
    ctrl_aim_toggled_on_ = false;
    ctrl_crouch_toggled_on_ = false;
    prev_in_menu_ = in_menu;
  }
  if (!pause_down) {
    esc_lockout_until_release_ = false;
  }

  uint16_t buttons = 0;
  uint8_t lt = 0;
  uint8_t rt = 0;
  int16_t lx = 0;
  int16_t ly = 0;
  int16_t rx = 0;
  int16_t ry = 0;

  if (in_menu) {
    // Discard any leftover relative mouse motion while in menus, but leave scroll wheel
    // untouched so MouseMenu can scroll menu lists and step map icons smoothly.
    if (from_gameplay) {
      (void)input_->TakeMotion();
      carry_dx_ = 0.0f;
      carry_dy_ = 0.0f;
      smooth_dx_ = 0.0f;
      smooth_dy_ = 0.0f;
      pending_mouse_yaw_ = 0.0f;
      pending_mouse_pitch_ = 0.0f;
      cached_rx_ = 0;
      cached_ry_ = 0;
    }

    buttons |= MouseMenu::Instance().SampleMenuPadPulse();

    // Standard PC menu navigation.
    if (input_->IsKeyDown(rex::VirtualKey::kW) || input_->IsKeyDown(rex::VirtualKey::kUp)) {
      buttons |= kBtnDPadUp;
    }
    if (input_->IsKeyDown(rex::VirtualKey::kS) || input_->IsKeyDown(rex::VirtualKey::kDown)) {
      buttons |= kBtnDPadDown;
    }
    if (input_->IsKeyDown(rex::VirtualKey::kA) || input_->IsKeyDown(rex::VirtualKey::kLeft)) {
      buttons |= kBtnDPadLeft;
    }
    if (input_->IsKeyDown(rex::VirtualKey::kD) || input_->IsKeyDown(rex::VirtualKey::kRight)) {
      buttons |= kBtnDPadRight;
    }
    if (input_->IsKeyDown(rex::VirtualKey::kReturn) || input_->IsKeyDown(rex::VirtualKey::kSpace)) {
      buttons |= kBtnA;
      // On the initial "PRESS START" title screen (no world player yet & no active menu panel),
      // Enter/Space also triggers START so the player can enter the main menu with keyboard.
      const uint32_t player =
          rex::memory::load_and_swap<uint32_t>(rex::memory::GuestPtr<uint8_t*>(guest_base, 0x83800F88u));
      const int64_t menu_ms = last_menu_ms_.load(std::memory_order_relaxed);
      if (player == 0 && (menu_ms == 0 || (now_ms - menu_ms) > 200)) {
        buttons |= kBtnStart;
      }
    }
    if ((input_->IsKeyDown(rex::VirtualKey::kEscape) && !esc_lockout_until_release_) ||
        input_->IsKeyDown(rex::VirtualKey::kBack)) {
      buttons |= kBtnB;
    }
    if (input_->IsKeyDown(rex::VirtualKey::kF1)) buttons |= kBtnLB;
    if (input_->IsKeyDown(rex::VirtualKey::kF2)) buttons |= kBtnRB;
    if (input_->IsKeyDown(rex::VirtualKey::kY)) buttons |= kBtnY;
    if (input_->IsKeyDown(rex::VirtualKey::kX)) buttons |= kBtnX;
    if (input_->IsKeyDown(rex::VirtualKey::kTab)) buttons |= kBtnBack;
  } else {
    // Active in-world gameplay (On-Foot, Ground Vehicle, or Helicopter/Turret).
    const auto gctx = static_cast<GameplayContext>(gameplay_ctx_.load(std::memory_order_relaxed));
    const bool kttc_open = IsKttcMenuOpenNow();
    const bool arrow_up = input_->IsKeyDown(rex::VirtualKey::kUp);
    const bool arrow_down = input_->IsKeyDown(rex::VirtualKey::kDown);
    const bool arrow_left = input_->IsKeyDown(rex::VirtualKey::kLeft);
    const bool arrow_right = input_->IsKeyDown(rex::VirtualKey::kRight);

    const bool fwd = IsActionDown(KbmAction::kMoveForward) || (!kttc_open && arrow_up);
    const bool back = IsActionDown(KbmAction::kMoveBack) || (!kttc_open && arrow_down);
    const bool left = IsActionDown(KbmAction::kMoveLeft) || (!kttc_open && arrow_left);
    const bool right = IsActionDown(KbmAction::kMoveRight) || (!kttc_open && arrow_right);
    const bool fire = IsActionDown(KbmAction::kFire);
    const bool aim_raw = IsActionDown(KbmAction::kAimLockOn);
    const bool jump = IsActionDown(KbmAction::kJump);
    const bool melee = IsActionDown(KbmAction::kMeleePickup);
    const bool grenade = IsActionDown(KbmAction::kGrenade) ||
                         input_->IsKeyDown(rex::VirtualKey::kG) ||
                         input_->IsButtonDown(rex::MouseButton::kMiddle);
    const bool reload = IsActionDown(KbmAction::kReload);
    const bool interact = IsActionDown(KbmAction::kInteractVehicle);
    const bool swap = IsActionDown(KbmAction::kSwapWeapon) ||
                      input_->IsKeyDown(rex::VirtualKey::k1) ||
                      input_->IsKeyDown(rex::VirtualKey::k2);
    const bool crouch_raw = IsActionDown(KbmAction::kCrouch) ||
                            input_->IsKeyDown(rex::VirtualKey::kC);
    const bool zoom_boost = IsActionDown(KbmAction::kZoomBoost);
    const bool ping = IsActionDown(KbmAction::kOrbPing);
    const bool cancel_race = IsActionDown(KbmAction::kCancelRace);
    const bool map_heli = IsActionDown(KbmAction::kMapHeli);

    // Handle Hold vs Toggle Aim & Crouch only on gameplay polls to avoid double-edge toggle.
    if (from_gameplay) {
      if (aim_toggle_.load(std::memory_order_relaxed)) {
        if (aim_raw && !prev_aim_down_) aim_toggled_on_ = !aim_toggled_on_;
      } else {
        aim_toggled_on_ = aim_raw;
      }
      prev_aim_down_ = aim_raw;

      if (crouch_toggle_.load(std::memory_order_relaxed)) {
        if (crouch_raw && !prev_crouch_down_) crouch_toggled_on_ = !crouch_toggled_on_;
      } else {
        crouch_toggled_on_ = crouch_raw;
      }
      prev_crouch_down_ = crouch_raw;

      // Mouse wheel swaps weapon on foot with a crisp 90ms pulse (0=OFF,1=BOTH,2=UP,3=DOWN).
      const int32_t wheel = input_->TakeWheel();
      const uint32_t ws_mode = wheel_swap_preset_.load(std::memory_order_relaxed);
      const bool wheel_match =
          (ws_mode == 1u && wheel != 0) ||
          (ws_mode == 2u && wheel > 0) ||
          (ws_mode == 3u && wheel < 0);
      if (wheel_match && gctx == GameplayContext::kOnFoot) {
        wheel_swap_until_ms_ = now_ms + 90;
      }
    }

    const bool aim_active = aim_toggle_.load(std::memory_order_relaxed) ? aim_toggled_on_ : aim_raw;
    const bool crouch_active =
        crouch_toggle_.load(std::memory_order_relaxed) ? crouch_toggled_on_ : crouch_raw;

    if (gctx == GameplayContext::kGroundVehicle) {
      // Ground Vehicle (Cars, Trucks, SUV, Agency Supercar, Tank, Buggy, DLC1 ATV):
      // W=Accelerate (RT), S=Brake/Reverse (LT), A/D=Steer (LS X), Space=Handbrake / Alt Fire (A),
      // F=Exit (Y), LMB=Fire Vehicle Weapon (LB), RMB=ATV/Buggy Stick-Jump / SUV Jump / Horn (B),
      // X=Deploy Mine (X), Q=Next Track (RB), V/Shift=Rear View (RS).
      int32_t ix = (right ? 1 : 0) - (left ? 1 : 0);
      lx = static_cast<int16_t>(ix * 32767);
      if (fwd) rt = 255;
      if (back) lt = 255;
      if (jump) buttons |= kBtnA;
      if (interact) buttons |= kBtnY;
      if (fire) buttons |= kBtnLB;
      if (aim_raw) buttons |= kBtnB;
      if (swap) buttons |= kBtnX;
      if (grenade) buttons |= kBtnRB;
      if (input_->IsKeyDown(rex::VirtualKey::kV) || zoom_boost) buttons |= kBtnRS;
      if (input_->IsKeyDown(rex::VirtualKey::kOem4)) buttons |= kBtnDPadLeft;
      if (input_->IsKeyDown(rex::VirtualKey::kOem6)) buttons |= kBtnDPadRight;
    } else if (gctx == GameplayContext::kHelicopter) {
      // Air Vehicles — Pilot (Agency Helicopter & DLC1 Weaponised / Squad Chopper):
      // WASD=Fly/Pitch/Strafe (LS), Space=Ascend (RB), Ctrl/C=Descend (LB),
      // Shift=Heli Speed Boost (LS), LMB=Right Minigun/MG (RT), RMB=Left Rockets (LT),
      // X=Deploy Proximity Mines (X), F=Exit (Y).
      int32_t ix = (right ? 1 : 0) - (left ? 1 : 0);
      int32_t iy = (fwd ? 1 : 0) - (back ? 1 : 0);
      if (ix != 0 && iy != 0) {
        lx = static_cast<int16_t>(ix * 23170);
        ly = static_cast<int16_t>(iy * 23170);
      } else {
        lx = static_cast<int16_t>(ix * 32767);
        ly = static_cast<int16_t>(iy * 32767);
      }
      if (fire) rt = 255;
      if (aim_raw) lt = 255;
      if (jump) buttons |= kBtnRB;
      if (crouch_raw) buttons |= kBtnLB;
      if (zoom_boost) buttons |= kBtnLS;
      if (swap) buttons |= kBtnX;
      if (interact) buttons |= kBtnY;
    } else if (gctx == GameplayContext::kTurret) {
      // Static Turrets & Squad Chopper Gunner Seats:
      // Mouse=Aim Turret (RS / Direct), LMB=Fire Turret (RT + LB),
      // RMB=Zoom/Secondary (LT), X=Detach/Equipment (X), F=Exit (Y).
      if (fire) {
        rt = 255;
        buttons |= kBtnLB;
      }
      if (aim_raw) lt = 255;
      if (swap) buttons |= kBtnX;
      if (interact) buttons |= kBtnY;
    } else {
      // On-Foot (Crackdown 3 PC reference layout):
      // WASD=Move (LS), LMB=Fire/Throw (RT), RMB=Lock-On/Aim (LT), Space=Jump (A),
      // E=Melee/Pick Up (B), Q/G/MMB=Grenade (RB), R=Reload (LB), F=Vehicle/Wingsuit/Turret (Y),
      // X/1/2/Wheel=Swap Weapon (X), Ctrl/C=Crouch (LS), Shift=Precision Look (RS).
      int32_t ix = (right ? 1 : 0) - (left ? 1 : 0);
      int32_t iy = (fwd ? 1 : 0) - (back ? 1 : 0);
      if (ix != 0 && iy != 0) {
        lx = static_cast<int16_t>(ix * 23170);  // 32767 / sqrt(2)
        ly = static_cast<int16_t>(iy * 23170);
      } else {
        lx = static_cast<int16_t>(ix * 32767);
        ly = static_cast<int16_t>(iy * 32767);
      }
      if (fire) rt = 255;
      if (aim_active) lt = 255;
      if (jump) buttons |= kBtnA;
      if (melee) buttons |= kBtnB;
      if (grenade) buttons |= kBtnRB;
      if (reload) buttons |= kBtnLB;
      if (interact) buttons |= kBtnY;
      if (swap || now_ms < wheel_swap_until_ms_) buttons |= kBtnX;
      if (crouch_active) buttons |= kBtnLS;
      if (zoom_boost) buttons |= kBtnRS;
    }

    // Common in-world actions (available on foot and in vehicles).
    if (ping || (kttc_open && arrow_up)) buttons |= kBtnDPadUp;
    if (cancel_race || (kttc_open && arrow_down)) buttons |= kBtnDPadDown;
    if (map_heli) buttons |= kBtnBack;
    if (pause_down && !esc_lockout_until_release_) {
      buttons |= kBtnStart;
    }

    // Mouse look:
    //   1. Primary path (free on-foot, free-aim, zoomed, turret, vehicle, helicopter):
    //      Accumulate uncapped direct camera radians into pending_mouse_yaw_/pitch_ consumed
    //      by sub_8223F4B8 / sub_8224FF60. Scales 1:1 with mouse DPI & sensitivity with zero
    //      Xbox 360 analog stick speed ceiling!
    //   2. Fallback path (hard target lock-on r22==2/3 where yaw is locked to enemy):
    //      When direct mouse hasn't been consumed in >60ms, feed right-stick flicks so
    //      body-part targeting (head/limbs/tires) & target switching keep working with mouse.
    if (from_gameplay) {
      const int64_t now_us = NowUs();
      float dt = 1.0f / 60.0f;
      if (last_mouse_poll_us_ != 0) {
        dt = static_cast<float>(now_us - last_mouse_poll_us_) * 1e-6f;
        dt = std::clamp(dt, 0.004f, 0.050f);
      }
      last_mouse_poll_us_ = now_us;

      rex::PointerDelta delta = input_->TakeMotion();
      if (discard_next_motion_) {
        discard_next_motion_ = false;
        delta = {0.0f, 0.0f};
      }

#ifdef _WIN32
      // When Raw Mouse Input is ON, cancel any SDL3 pixel-density multiplier applied by
      // SDL3UIDriver::HandleMouse so motion remains 1:1 raw hardware HID counts.
      if ((delta.dx != 0.0f || delta.dy != 0.0f) &&
          raw_mouse_input_.load(std::memory_order_relaxed)) {
        const float density = QuerySdlMouseWindowPixelDensity();
        if (density > 0.0f && density != 1.0f) {
          delta.dx /= density;
          delta.dy /= density;
        }
      }
#endif

      if (delta.dx != 0.0f || delta.dy != 0.0f) {
        last_mouse_move_ms_.store(now_ms, std::memory_order_relaxed);
      }

      // Optional mouse smoothing (0=OFF, 1=LOW, 2=MEDIUM).
      float eff_dx = delta.dx;
      float eff_dy = delta.dy;
      const uint32_t smooth_mode = smoothing_preset_.load(std::memory_order_relaxed);
      if (smooth_mode > 0u) {
        const float alpha = (smooth_mode == 1u) ? 0.65f : 0.42f;
        smooth_dx_ = smooth_dx_ + alpha * (delta.dx - smooth_dx_);
        smooth_dy_ = smooth_dy_ + alpha * (delta.dy - smooth_dy_);
        if (std::abs(smooth_dx_) < 0.01f) smooth_dx_ = 0.0f;
        if (std::abs(smooth_dy_) < 0.01f) smooth_dy_ = 0.0f;
        eff_dx = smooth_dx_;
        eff_dy = smooth_dy_;
      } else {
        smooth_dx_ = 0.0f;
        smooth_dy_ = 0.0f;
      }

      float sens_mult = EvalMouseLookScale(mouse_sens_idx_.load(std::memory_order_relaxed));
      if (mouse_aim_acceleration_.load(std::memory_order_relaxed) &&
          (eff_dx != 0.0f || eff_dy != 0.0f)) {
        // Optional frame-rate-independent mouse acceleration (1.0x at slow aim, up to 1.75x on fast flicks).
        const float counts_per_sec = std::hypot(eff_dx, eff_dy) / dt;
        const float accel_mult = std::clamp(1.0f + (counts_per_sec / 1200.0f) * 0.65f, 1.0f, 1.75f);
        sens_mult *= accel_mult;
      }
      if (gctx != GameplayContext::kOnFoot) {
        sens_mult *= EvalRelativeSensScale(veh_sens_idx_.load(std::memory_order_relaxed));
      } else if (aim_active) {
        sens_mult *= EvalRelativeSensScale(aim_sens_idx_.load(std::memory_order_relaxed));
      }

      // Accumulate direct uncapped radians (Crackdown 2: -yaw = turn right, -pitch = look down).
      float dyaw = -eff_dx * kDirectMouseBaseRadPerCount * sens_mult;
      float dpitch = -eff_dy * kDirectMouseBaseRadPerCount * sens_mult;
      if (invert_mouse_x_.load(std::memory_order_relaxed)) dyaw = -dyaw;
      if (invert_mouse_y_.load(std::memory_order_relaxed)) dpitch = -dpitch;

      const int64_t last_consume = last_direct_mouse_consume_ms_.load(std::memory_order_relaxed);
      const bool direct_active = (last_consume != 0 && (now_ms - last_consume) <= 60);
      if (direct_active) {
        pending_mouse_yaw_ = std::clamp(pending_mouse_yaw_ + dyaw, -3.1415926f, 3.1415926f);
        pending_mouse_pitch_ = std::clamp(pending_mouse_pitch_ + dpitch, -1.5707963f, 1.5707963f);
        // Free camera is consuming direct radians directly; keep right stick clean so we never
        // double-rotate and never interfere with simultaneous controller stick input.
        carry_dx_ = 0.0f;
        carry_dy_ = 0.0f;
        cached_rx_ = 0;
        cached_ry_ = 0;
      } else {
        // Keep only the latest single-frame delta so exiting lock-on never snaps the camera.
        pending_mouse_yaw_ = dyaw;
        pending_mouse_pitch_ = dpitch;
        // Fallback right-stick encoding for hard lock-on body-part/target flicking.
        const float total_dx = eff_dx + carry_dx_;
        const float total_dy = eff_dy + carry_dy_;
        carry_dx_ = 0.0f;
        carry_dy_ = 0.0f;

        float vx = (total_dx / dt) / kBasePxPerSecAtFullStick * sens_mult;
        float vy = (-total_dy / dt) / kBasePxPerSecAtFullStick * sens_mult;

        if (std::abs(vx) > 1.0f && sens_mult > 0.01f) {
          const float excess_norm = vx - std::clamp(vx, -1.0f, 1.0f);
          const float excess_px = excess_norm * dt * kBasePxPerSecAtFullStick / sens_mult;
          carry_dx_ = std::clamp(excess_px, -48.0f, 48.0f);
        }
        if (std::abs(vy) > 1.0f && sens_mult > 0.01f) {
          const float excess_norm = vy - std::clamp(vy, -1.0f, 1.0f);
          const float excess_px = -excess_norm * dt * kBasePxPerSecAtFullStick / sens_mult;
          carry_dy_ = std::clamp(excess_px, -48.0f, 48.0f);
        }

        if (invert_mouse_x_.load(std::memory_order_relaxed)) vx = -vx;
        const uint8_t guest_invert_y = *rex::memory::GuestPtr<uint8_t*>(guest_base, kGuestInvertYAddr);
        const bool want_invert_y = invert_mouse_y_.load(std::memory_order_relaxed);
        if (want_invert_y != (guest_invert_y != 0u)) {
          vy = -vy;
        }

        cached_rx_ = EncodeRightStickWithDeadzoneBypass(vx);
        cached_ry_ = EncodeRightStickWithDeadzoneBypass(vy);
      }
    }

    rx = cached_rx_;
    ry = cached_ry_;
  }

  // Merge KB&M state into the guest's XINPUT_STATE at state_ea (preserving any live controller input).
  // Reuses raw_btns..raw_ry loaded at the top of ApplyToGuestPad.
  const uint16_t out_btns = static_cast<uint16_t>(ctrl_btns | buttons);
  const uint8_t out_lt = std::max(ctrl_lt, lt);
  const uint8_t out_rt = std::max(raw_rt, rt);
  const int16_t out_lx = (lx != 0) ? lx : ctrl_lx;
  const int16_t out_ly = (ly != 0) ? ly : ctrl_ly;
  const int16_t out_rx = (rx != 0) ? rx : ctrl_rx;
  const int16_t out_ry = (ry != 0) ? ry : ctrl_ry;

  const bool changed = (out_btns != raw_btns || out_lt != raw_lt || out_rt != raw_rt ||
                        out_lx != raw_lx || out_ly != raw_ly || out_rx != raw_rx ||
                        out_ry != raw_ry);
  if (changed) {
    const uint32_t pkt = rex::memory::load_and_swap<uint32_t>(st + 0);
    rex::memory::store_and_swap<uint32_t>(st + 0, pkt + 1u);
    rex::memory::store_and_swap<uint16_t>(st + 4, out_btns);
    st[6] = out_lt;
    st[7] = out_rt;
    rex::memory::store_and_swap<int16_t>(st + 8, out_lx);
    rex::memory::store_and_swap<int16_t>(st + 10, out_ly);
    rex::memory::store_and_swap<int16_t>(st + 12, out_rx);
    rex::memory::store_and_swap<int16_t>(st + 14, out_ry);
  }
}

}  // namespace crackdown2
