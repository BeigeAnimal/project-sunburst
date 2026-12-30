// crackdown2 - scripted pad input for unattended boot tests (--auto_input=START,A,RS_LEFT:800,...)
//
// Guest 0x829551D0 is a raw XamInputGetState(user r3, flags r4, state r5) thunk (import 0x83047EAC),
// and 0x829551D8 is XInputGetState(user r3, state r4) (sets r4=1 and r5=state). Same shape as Crackdown 1
// 0x82743798 (found by the XamInputGetState import call in the generated code, 2026-10-18).
// After --auto_input_delay_s, each token is held for its hold time (TOKEN:ms, default 300 ms), then the pad
// is neutral for --auto_input_gap_ms before the next token, on user --auto_input_user (default 0; 1 replays a second
// pad's input, like Austin's Xbox pad before --input_all_pads_user0). Without --auto_input nothing changes.
// Tokens: A B X Y START BACK UP DOWN LEFT RIGHT LB RB LS RS (buttons), LT RT (triggers),
// LS_UP/LS_DOWN/LS_LEFT/LS_RIGHT and RS_UP/RS_DOWN/RS_LEFT/RS_RIGHT (full stick deflection), WAIT (nothing).
// XINPUT_STATE: u32 packet; u16 buttons; u8 lt, rt; s16 lx, ly, rx, ry (big-endian in guest memory).

#include "generated/default/crackdown2_init.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <rex/ppc/hook.h>
#include <rexglue_guide/guide.h>

#include "cd2_log.h"
#include "cd2_settings.h"
#include "custom_agent/custom_agent_registry.h"
#include "host_tuning.h"
#include "kbm_input.h"
#include "mouse_menu.h"

namespace {
using Clock = std::chrono::steady_clock;

std::array<std::atomic<uint16_t>, 4> g_raw_pad_btns{};

struct Step {
  uint16_t buttons = 0;
  uint8_t lt = 0, rt = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  int64_t start_ms = 0, end_ms = 0;  // pressed during [start, end)
};

bool Parse(const std::string& name, Step& s) {
  static constexpr struct { const char* n; uint16_t b; } kButtons[] = {
      {"UP", 0x0001}, {"DOWN", 0x0002}, {"LEFT", 0x0004}, {"RIGHT", 0x0008}, {"START", 0x0010},
      {"BACK", 0x0020}, {"LS", 0x0040}, {"RS", 0x0080}, {"LB", 0x0100}, {"RB", 0x0200},
      {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000}};
  for (const auto& b : kButtons) {
    if (name == b.n) { s.buttons = b.b; return true; }
  }
  constexpr int16_t kMax = 32767, kMin = -32768;
  if (name == "LT") s.lt = 255;
  else if (name == "RT") s.rt = 255;
  else if (name == "LS_UP") s.ly = kMax;
  else if (name == "LS_DOWN") s.ly = kMin;
  else if (name == "LS_LEFT") s.lx = kMin;
  else if (name == "LS_RIGHT") s.lx = kMax;
  else if (name == "RS_UP") s.ry = kMax;
  else if (name == "RS_DOWN") s.ry = kMin;
  else if (name == "RS_LEFT") s.rx = kMin;
  else if (name == "RS_RIGHT") s.rx = kMax;
  else if (name != "WAIT") return false;
  return true;
}

const std::vector<Step>& Script() {
  static const std::vector<Step> steps = [] {
    std::vector<Step> v;
    std::stringstream ss(crackdown2::GetSettings().auto_input.Get());
    int64_t t = 0;
    const int64_t gap = crackdown2::GetSettings().auto_input_gap_ms.Get();
    for (std::string tok; std::getline(ss, tok, ',');) {
      if (tok.empty()) continue;
      Step s;
      int64_t hold = 300;
      if (auto colon = tok.find(':'); colon != std::string::npos) {
        const char* first = tok.data() + colon + 1;
        const char* last = tok.data() + tok.size();
        auto [ptr, ec] = std::from_chars(first, last, hold);
        if (ec != std::errc{} || ptr != last || hold < 0) {
          REXLOG_WARN("auto_input: invalid duration in token '{}' skipped", tok);
          continue;
        }
        tok.resize(colon);
      }
      if (!Parse(tok, s)) {
        REXLOG_WARN("auto_input: unknown token '{}' skipped", tok);
        continue;
      }
      s.start_ms = t;
      s.end_ms = t + hold;
      t += hold + gap;
      v.push_back(s);
    }
    if (!v.empty()) REXLOG_INFO("auto_input: {} steps, {:.1f} s", v.size(), t / 1000.0);
    return v;
  }();
  return steps;
}

const Step* Current() {
  const auto& steps = Script();
  if (steps.empty()) return nullptr;
  static const auto start = Clock::now();
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count() -
                  int64_t(crackdown2::GetSettings().auto_input_delay_s.Get() * 1000.0);
  if (ms < 0) return nullptr;
  for (const Step& s : steps) {
    if (ms >= s.start_ms && ms < s.end_ms) return &s;
  }
  return nullptr;
}

std::atomic<uint16_t> g_test_buttons{0};
// rex::input::InputSystem::RefreshDevices() mutates devices_/device_owners_ without an internal
// mutex. Crackdown 2 polls XamInputGetState on the main thread while concurrently calling
// XamInputSetState/XamInputGetCapabilities on worker threads, causing a double-free heap
// corruption (0xC0000374) inside std::vector<DeviceInfo>::clear(). Serialize all guest XamInput
// entry points here without modifying sdk/.
std::recursive_mutex g_input_system_mutex;
}  // namespace
namespace crackdown2 { uint16_t SweepWatchdogButtons(); }
namespace {

void Apply(PPCContext& ctx, uint8_t* base, uint32_t user, uint32_t state_ea, bool from_gameplay) {
  if (!state_ea) return;
  // Hold guest controller input while the RexLiveless Guide, sign-in screen, or keyboard is open
  // (RexLiveless's own XamInputGetState already read the real pad state before we return here).
  if (rexglue_guide::IsOpen()) {
    crackdown2::KbmInput::Instance().NotifyMenuActive();
    crackdown2::KbmInput::Instance().ApplyToGuestPad(base, user, state_ea, from_gameplay);
    if (ctx.r3.u32 == 0) {
      REX_STORE_U16(state_ea + 4, 0);
      REX_STORE_U8(state_ea + 6, 0);
      REX_STORE_U8(state_ea + 7, 0);
      REX_STORE_U16(state_ea + 8, 0);
      REX_STORE_U16(state_ea + 10, 0);
      REX_STORE_U16(state_ea + 12, 0);
      REX_STORE_U16(state_ea + 14, 0);
    }
    return;
  }
  if (user == 0) {
    auto& kbm = crackdown2::KbmInput::Instance();
    if (kbm.IsEnabled()) {
      if (ctx.r3.u32 != 0) {
        REX_STORE_U32(state_ea + 0, 0);
        REX_STORE_U16(state_ea + 4, 0);
        REX_STORE_U8(state_ea + 6, 0);
        REX_STORE_U8(state_ea + 7, 0);
        REX_STORE_U16(state_ea + 8, 0);
        REX_STORE_U16(state_ea + 10, 0);
        REX_STORE_U16(state_ea + 12, 0);
        REX_STORE_U16(state_ea + 14, 0);
        ctx.r3.u64 = 0;
      }
    }
    // Also ensures pointer lock is released if KB&M was disabled.
    kbm.ApplyToGuestPad(base, user, state_ea, from_gameplay);
    if (ctx.r3.u32 == 0u && !from_gameplay) {
      auto& ca_reg = crackdown2::custom_agent::CustomAgentRegistry::Instance();
      if (ca_reg.IsScreen13Active()) {
        uint16_t btns = REX_LOAD_U16(state_ea + 4);
        int16_t lx = static_cast<int16_t>(REX_LOAD_U16(state_ea + 8));
        int16_t ly = static_cast<int16_t>(REX_LOAD_U16(state_ea + 10));
        if (ca_reg.FilterScreen13Pad(btns, lx, ly)) {
          REX_STORE_U16(state_ea + 4, btns);
          REX_STORE_U16(state_ea + 8, static_cast<uint16_t>(lx));
          REX_STORE_U16(state_ea + 10, static_cast<uint16_t>(ly));
        }
      }
    }
    if (const uint16_t extra = g_test_buttons.load(std::memory_order_relaxed) | crackdown2::SweepWatchdogButtons()) {
      REX_STORE_U16(state_ea + 4, uint16_t(REX_LOAD_U16(state_ea + 4) | extra));
      ctx.r3.u64 = 0;
    }
  }
  if (user != uint32_t(crackdown2::GetSettings().auto_input_user.Get())) return;
  const Step* s = Current();
  if (!s) return;
  REX_STORE_U16(state_ea + 4, uint16_t(REX_LOAD_U16(state_ea + 4) | s->buttons));
  if (s->lt) REX_STORE_U8(state_ea + 6, s->lt);
  if (s->rt) REX_STORE_U8(state_ea + 7, s->rt);
  if (s->lx) REX_STORE_U16(state_ea + 8, uint16_t(s->lx));
  if (s->ly) REX_STORE_U16(state_ea + 10, uint16_t(s->ly));
  if (s->rx) REX_STORE_U16(state_ea + 12, uint16_t(s->rx));
  if (s->ry) REX_STORE_U16(state_ea + 14, uint16_t(s->ry));
  ctx.r3.u64 = 0;
}
}  // namespace

namespace crackdown2 {
// Test tools (ap_probe.cpp --ap_dev_sweep=jump): pad 0 buttons held in addition to the script, 0 = none.
void SetTestButtons(uint16_t buttons) { g_test_buttons.store(buttons, std::memory_order_relaxed); }

void NotifyRawPadButtons(uint32_t user, uint16_t btns) {
  if (user < g_raw_pad_btns.size()) {
    g_raw_pad_btns[user].store(btns, std::memory_order_relaxed);
  }
}

uint16_t GetAnyRawPadButtons() {
  uint16_t combined = 0u;
  for (const auto& entry : g_raw_pad_btns) {
    combined |= entry.load(std::memory_order_relaxed);
  }
  return combined;
}
}  // namespace crackdown2

REX_HOOK_RAW(sub_829551C8) {
  std::lock_guard<std::recursive_mutex> lock(g_input_system_mutex);
  __imp__sub_829551C8(ctx, base);
}

REX_HOOK_RAW(sub_829551D0) {
  const uint32_t user = ctx.r3.u32, state = ctx.r5.u32;
  {
    std::lock_guard<std::recursive_mutex> lock(g_input_system_mutex);
    __imp__sub_829551D0(ctx, base);
  }
  if (user < 4u) {
    const uint16_t raw = (ctx.r3.u32 == 0u && state && !rexglue_guide::IsOpen())
                             ? REX_LOAD_U16(state + 4u)
                             : 0u;
    crackdown2::NotifyRawPadButtons(user, raw);
  }
  Apply(ctx, base, user, state, /*from_gameplay=*/false);
}

REX_HOOK_RAW(sub_829551D8) {
  const uint32_t user = ctx.r3.u32, state = ctx.r4.u32;
  const bool from_gameplay = (ctx.lr == 0x8232F768u);  // sub_8232F710 master gameplay poll
  {
    std::lock_guard<std::recursive_mutex> lock(g_input_system_mutex);
    __imp__sub_829551D8(ctx, base);
  }
  if (user < 4u) {
    const uint16_t raw = (ctx.r3.u32 == 0u && state && !rexglue_guide::IsOpen())
                             ? REX_LOAD_U16(state + 4u)
                             : 0u;
    crackdown2::NotifyRawPadButtons(user, raw);
  }
  Apply(ctx, base, user, state, from_gameplay);
}

// sub_8232FA18(player, dt): Master active-gameplay local player update.
// Tracks whether the player is actively playing (vs paused/in-menu) and whether they are
// on foot, driving a ground vehicle, or flying a helicopter / manning a vehicle turret.
REX_HOOK_RAW(sub_8232FA18) {
  const uint32_t self = ctx.r3.u32;
  __imp__sub_8232FA18(ctx, base);
  if (self && self == REX_LOAD_U32(0x83800F88u) &&
      REX_LOAD_U32(self + 4072u) == 0u &&
      REX_LOAD_U8(self + 1356u) != 0u &&
      REX_LOAD_U8(self + 1357u) != 0u &&
      REX_LOAD_U32(self + 60u) == 3u) {
    const uint32_t pause_scr = REX_LOAD_U32(0x838016B0u);
    const bool menu_blocking = (pause_scr != 0u && REX_LOAD_U8(pause_scr + 332u) != 0u);
    if (menu_blocking) {
      crackdown2::KbmInput::Instance().NotifyMenuActive();
    } else {
      crackdown2::GameplayContext gctx = crackdown2::GameplayContext::kOnFoot;
      if (REX_LOAD_U32(self + 2144u) == 0u) {
        gctx = crackdown2::GameplayContext::kGroundVehicle;
        // Resolve the occupied seat node (self+136) and owning vehicle/turret (node+5888),
        // matching sub_82365D30 in the TU-patched XEX.
        const uint32_t node_ptr = REX_LOAD_U32(self + 136u);
        const uint32_t node =
            (node_ptr > 28u && node_ptr < 0xE0000000u) ? (node_ptr - 28u) : 0u;
        const uint32_t node_vt =
            (node >= 0x00010000u && node < 0xE0000000u) ? REX_LOAD_U32(node) : 0u;
        const bool node_vt_ok = (node_vt >= 0x82000000u && node_vt < 0x83000000u);
        const uint32_t veh_ptr =
            (node >= 0x00010000u && node < 0xDF000000u) ? REX_LOAD_U32(node + 5888u) : 0u;
        const uint32_t veh =
            (veh_ptr > 28u && veh_ptr < 0xE0000000u) ? (veh_ptr - 28u) : node;
        const uint32_t veh_vt =
            (veh >= 0x00010000u && veh < 0xE0000000u) ? REX_LOAD_U32(veh) : 0u;
        const bool veh_vt_ok = (veh_vt >= 0x82000000u && veh_vt < 0x83000000u);

        // Verified TU-patched XEX vtable layout:
        // - cHelicopter (0x821378E8) & cWeaponisedHelicopter (0x82135668): vtable[1300] == 0x8288FB78.
        // - cTurretBase (0x8213E020..0x82144C88): vtable[96] == 0x8272A7F8 / [1288] == 0x8272A4D0.
        // - All ground vehicles (Cars, Trucks, SUV, Supercar, Buggy, Tank, DLC1 ATV): vtable[1300] == 0x827E56A8.
        const bool veh_is_air = veh_vt_ok && (REX_LOAD_U32(veh_vt + 1300u) == 0x8288FB78u);
        const bool node_is_turret =
            node_vt_ok && (REX_LOAD_U32(node_vt + 96u) == 0x8272A7F8u ||
                           REX_LOAD_U32(node_vt + 1288u) == 0x8272A4D0u);
        const bool veh_is_turret =
            veh_vt_ok && (REX_LOAD_U32(veh_vt + 96u) == 0x8272A7F8u ||
                          REX_LOAD_U32(veh_vt + 1288u) == 0x8272A4D0u);
        if (node_is_turret || veh_is_turret) {
          gctx = crackdown2::GameplayContext::kTurret;
        } else if (veh_is_air) {
          // Seat 0 (+4496) is the pilot seat; passengers in chopper gunner seats get turret controls.
          bool is_pilot = true;
          if (veh < 0xDF000000u) {
            const uint32_t vec_end = REX_LOAD_U32(veh + 4480u);
            if (vec_end > veh + 4496u && vec_end < 0xE0000000u) {
              const uint32_t seat0 = REX_LOAD_U32(veh + 4496u);
              const uint32_t occ_ptr =
                  (seat0 >= 0x00010000u && seat0 < 0xE0000000u) ? REX_LOAD_U32(seat0 + 64u) : 0u;
              const uint32_t pilot =
                  (occ_ptr > 28u && occ_ptr < 0xE0000000u) ? (occ_ptr - 28u) : 0u;
              if (pilot != 0u && pilot != self) {
                is_pilot = false;
              }
            }
          }
          gctx = is_pilot ? crackdown2::GameplayContext::kHelicopter
                          : crackdown2::GameplayContext::kTurret;
        } else if (!veh_vt_ok) {
          const uint32_t cam = REX_LOAD_U32(self + 3864u);
          const uint8_t b593 = cam ? REX_LOAD_U8(cam + 593u) : 0u;
          if (cam != 0u && b593 != 0u) {
            gctx = crackdown2::GameplayContext::kHelicopter;
          }
        }
      }
      crackdown2::KbmInput::Instance().NotifyGameplayTick(gctx);
    }
  }
}

REX_HOOK_RAW(sub_829551E8) {
  const uint32_t vib_ea = ctx.r4.u32;
  const float scale = crackdown2::KbmInput::Instance().GetCtrlRumbleScale();
  uint16_t orig_left = 0, orig_right = 0;
  bool patched = false;
  if (scale < 0.999f && base && vib_ea >= 0x00010000u && vib_ea < 0xF0000000u) {
    orig_left = REX_LOAD_U16(vib_ea + 0u);
    orig_right = REX_LOAD_U16(vib_ea + 2u);
    const uint16_t new_left =
        static_cast<uint16_t>(std::clamp(std::lround(orig_left * scale), 0L, 65535L));
    const uint16_t new_right =
        static_cast<uint16_t>(std::clamp(std::lround(orig_right * scale), 0L, 65535L));
    REX_STORE_U16(vib_ea + 0u, new_left);
    REX_STORE_U16(vib_ea + 2u, new_right);
    patched = true;
  }
  {
    std::lock_guard<std::recursive_mutex> lock(g_input_system_mutex);
    __imp__sub_829551E8(ctx, base);
  }
  if (patched) {
    REX_STORE_U16(vib_ea + 0u, orig_left);
    REX_STORE_U16(vib_ea + 2u, orig_right);
  }
}

REX_HOOK_RAW(sub_829552B0) {
  std::lock_guard<std::recursive_mutex> lock(g_input_system_mutex);
  __imp__sub_829552B0(ctx, base);
}

// -----------------------------------------------------------------------------
// Camera aiming hooks:
//   1. Aim Acceleration toggle (applies to BOTH controller and mouse aiming):
//        - Per-frame stick smoothing lag filter (g_CameraConfig[31..36] in sub_8223F520).
//        - Non-linear response curve sub_82390BF0 + quadratic squaring loc_8224044C.
//        - Time-based turn-rate boost timer *(u32*)(player + 2116) (also zeroed in
//          hooks_framerate.cpp Cd2FrameMs_82240290 / Cd2FrameMs_82250438).
//        - 6-point piecewise acceleration curve sub_8271F720 (in sub_8224FF60).
//   2. Controller sensitivity scaling (sub_82395448 yaw, sub_82227DF0 pitch,
//      g_CameraConfig[19..24] boosted top speeds when Aim Accel ON, and vehicle camera).
//   3. Direct uncapped PC mouse look (injected at sub_8223F4B8 across on-foot, zoomed,
//      turret, vehicle, and helicopter cameras) so mouse speed & DPI are never capped by
//      Crackdown 2's Xbox 360 analog stick ceiling.
// -----------------------------------------------------------------------------

namespace {
thread_local uint32_t t_cam_player = 0;
thread_local float t_sub8224ff60_pending_dpitch = 0.0f;

float QueryCameraFovScale(uint8_t* base, uint32_t player) {
  if (!player) return 1.0f;
  const uint32_t cam = REX_LOAD_U32(player + 3864u);
  if (!cam) return 1.0f;
  const float fs = std::bit_cast<float>(REX_LOAD_U32(cam + 2008u));
  return (std::isfinite(fs) && fs > 0.05f && fs <= 2.0f) ? fs : 1.0f;
}
}  // namespace

REX_HOOK_RAW(sub_8223F520) {
  auto& kbm = crackdown2::KbmInput::Instance();
  const uint32_t player = ctx.r3.u32;
  const bool aim_accel = kbm.IsCtrlAimAcceleration();
  const uint32_t cam_cfg = REX_LOAD_U32(0x83800AD0u);

  // Pause camera auto-centering behind the player when Auto-Center is OFF or while moving the mouse.
  const bool pause_autocenter =
      !kbm.IsAutoCenterCamera() || (kbm.IsEnabled() && kbm.WasMouseMovedRecently());
  const uint8_t orig_autocenter = pause_autocenter ? REX_LOAD_U8(0x83800F8Eu) : 0u;
  if (pause_autocenter && orig_autocenter != 0u) {
    REX_STORE_U8(0x83800F8Eu, 0u);
  }

  uint32_t orig_smooth[6]{};
  uint32_t orig_boost_max[6]{};
  const bool override_smooth = (!aim_accel && cam_cfg != 0u);
  const bool scale_boost_max = (aim_accel && cam_cfg != 0u);

  if (!aim_accel && player) {
    REX_STORE_U32(player + 2116u, 0u);
  }
  if (override_smooth) {
    constexpr uint32_t kOneFloatBits = 0x3F800000u;  // 1.0f -> instant stick response (no lag)
    for (uint32_t i = 0; i < 6u; ++i) {
      const uint32_t ea = cam_cfg + (31u + i) * 4u;
      orig_smooth[i] = REX_LOAD_U32(ea);
      REX_STORE_U32(ea, kOneFloatBits);
    }
  }
  if (scale_boost_max) {
    // Keep boosted top turn speed (cfg[19..21] aiming, cfg[22..24] normal) proportional to
    // Controller Sensitivity so Aim Acceleration ON scales monotonically without dipping.
    const float aim_mult = kbm.GetControllerAimSpeedMult();
    const float look_mult = kbm.GetControllerLookSpeedMult();
    for (uint32_t i = 0; i < 6u; ++i) {
      const uint32_t ea = cam_cfg + (19u + i) * 4u;
      orig_boost_max[i] = REX_LOAD_U32(ea);
      const float orig_v = std::bit_cast<float>(orig_boost_max[i]);
      const float scaled_v = orig_v * (i < 3u ? aim_mult : look_mult);
      REX_STORE_U32(ea, std::bit_cast<uint32_t>(scaled_v));
    }
  }

  const uint32_t prev_player = t_cam_player;
  t_cam_player = player;
  __imp__sub_8223F520(ctx, base);
  t_cam_player = prev_player;

  if (scale_boost_max) {
    for (uint32_t i = 0; i < 6u; ++i) {
      REX_STORE_U32(cam_cfg + (19u + i) * 4u, orig_boost_max[i]);
    }
  }
  if (override_smooth) {
    for (uint32_t i = 0; i < 6u; ++i) {
      REX_STORE_U32(cam_cfg + (31u + i) * 4u, orig_smooth[i]);
    }
  }
  if (!aim_accel && player) {
    REX_STORE_U32(player + 2116u, 0u);
  }
  if (pause_autocenter && orig_autocenter != 0u) {
    REX_STORE_U8(0x83800F8Eu, orig_autocenter);
  }
}

REX_HOOK_RAW(sub_8224FF60) {
  auto& kbm = crackdown2::KbmInput::Instance();
  const uint32_t player = ctx.r3.u32;
  const bool aim_accel = kbm.IsCtrlAimAcceleration();
  if (!aim_accel && player) {
    REX_STORE_U32(player + 2116u, 0u);
  }

  const uint32_t prev_player = t_cam_player;
  const float prev_dpitch = t_sub8224ff60_pending_dpitch;
  t_cam_player = player;
  t_sub8224ff60_pending_dpitch = 0.0f;

  __imp__sub_8224FF60(ctx, base);

  const float extra_dpitch = t_sub8224ff60_pending_dpitch;
  t_cam_player = prev_player;
  t_sub8224ff60_pending_dpitch = prev_dpitch;

  if (extra_dpitch != 0.0f && player != 0u) {
    const float cur_pitch = std::bit_cast<float>(REX_LOAD_U32(player + 2024u));
    float lo = -1.4f;
    float hi = 1.4f;
    const uint32_t cam_cfg = REX_LOAD_U32(0x83800AD0u);
    if (cam_cfg) {
      const float p0 = std::bit_cast<float>(REX_LOAD_U32(cam_cfg + 248u));
      const float p1 = std::bit_cast<float>(REX_LOAD_U32(cam_cfg + 252u));
      if (std::isfinite(p0) && std::isfinite(p1) && p0 != p1) {
        lo = std::min(p0, p1);
        hi = std::max(p0, p1);
      }
    }
    const float clamped = std::clamp(cur_pitch + extra_dpitch, lo, hi);
    REX_STORE_U32(player + 2024u, std::bit_cast<uint32_t>(clamped));
  }
  if (!aim_accel && player) {
    REX_STORE_U32(player + 2116u, 0u);
  }
}

// sub_82395448(player, mode): Camera yaw turn speed (only called by sub_8223F520 & sub_8224FF60).
REX_HOOK_RAW(sub_82395448) {
  const uint32_t mode = ctx.r4.u32 & 0xFFu;
  __imp__sub_82395448(ctx, base);
  const float mult = crackdown2::KbmInput::Instance().GetControllerActiveSpeedMult(mode);
  ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f1.f64) * mult);
}

// sub_82227DF0(player, mode): Camera pitch turn speed (only called by sub_8223F520 & sub_8224FF60).
REX_HOOK_RAW(sub_82227DF0) {
  const uint32_t mode = ctx.r4.u32 & 0xFFu;
  __imp__sub_82227DF0(ctx, base);
  const float mult = crackdown2::KbmInput::Instance().GetControllerActiveSpeedMult(mode);
  ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f1.f64) * mult);
}

// sub_8223F4B8(&yaw): Wraps camera yaw to [0, 2pi] inside all free-camera update paths.
// Injects uncapped direct mouse yaw & pitch (and controller vehicle sensitivity) cleanly before
// Crackdown 2 wraps yaw, clamps pitch, and commits camera/turret orientation.
REX_HOOK_RAW(sub_8223F4B8) {
  auto& kbm = crackdown2::KbmInput::Instance();
  if (ctx.lr == 0x822404C8u) {
    // sub_8223F520 on-foot free-look (r22==0), precision aim (r22==3), mounted turret (r22==5).
    // Skip when r19 != 0 (hard-locked target yaw) or f19 == 0 (cutscene camera freeze).
    if (ctx.r19.u32 == 0u && std::fabs(ctx.f19.f64) > 0.001) {
      float dyaw = 0.0f;
      float dpitch = 0.0f;
      if (ctx.r3.u32 != 0u && kbm.ConsumeDirectMouseLook(dyaw, dpitch)) {
        const float fov_scale = QueryCameraFovScale(base, t_cam_player);
        dyaw *= fov_scale;
        dpitch *= fov_scale;
        const float cur_yaw = std::bit_cast<float>(REX_LOAD_U32(ctx.r3.u32));
        REX_STORE_U32(ctx.r3.u32, std::bit_cast<uint32_t>(cur_yaw + dyaw));
        ctx.f22.f64 = static_cast<double>(static_cast<float>(ctx.f22.f64) + dyaw);
        // Line 2849 computes new_pitch = old_pitch - f21, so subtracting dpitch adds +dpitch.
        ctx.f21.f64 = static_cast<double>(static_cast<float>(ctx.f21.f64) - dpitch);
      }
    }
  } else if (ctx.lr == 0x82240B48u) {
    // sub_8223F520 ledge-hang / climb camera (r22==1).
    // The guest r22==1 branch never multiplies yaw/pitch deltas (f22, f21) by dt (f25), so
    // controller stick look and ledge-climb auto-align run N/30x too fast above 30 FPS.
    if (ctx.r3.u32 != 0u) {
      static const bool sim_clock = crackdown2::GetSettings().sim_game_clock.Get();
      const float dt = static_cast<float>(ctx.f25.f64);
      float guest_scale = (sim_clock && dt > 0.0f && dt < (1.0f / 30.0f)) ? (dt * 30.0f) : 1.0f;

      if (kbm.IsControllerRightStickActive()) {
        const bool on_foot = (t_cam_player == 0u) || (REX_LOAD_U32(t_cam_player + 2144u) != 0u);
        guest_scale *= on_foot ? kbm.GetControllerLookSpeedMult()
                               : kbm.GetControllerVehicleSpeedMult();
      }

      if (guest_scale != 1.0f) {
        const float old_f22 = static_cast<float>(ctx.f22.f64);
        const float old_f21 = static_cast<float>(ctx.f21.f64);
        const float new_f22 = old_f22 * guest_scale;
        const float new_f21 = old_f21 * guest_scale;
        const float new_yaw = (ctx.r15.u32 != 0u)
                                  ? (std::bit_cast<float>(REX_LOAD_U32(ctx.r15.u32 + 2028u)) + new_f22)
                                  : (std::bit_cast<float>(REX_LOAD_U32(ctx.r3.u32)) + (new_f22 - old_f22));
        REX_STORE_U32(ctx.r3.u32, std::bit_cast<uint32_t>(new_yaw));
        ctx.f22.f64 = static_cast<double>(new_f22);
        ctx.f21.f64 = static_cast<double>(new_f21);
      }
    }
    if (ctx.r3.u32 != 0u && std::fabs(ctx.f19.f64) > 0.001) {
      float dyaw = 0.0f;
      float dpitch = 0.0f;
      if (kbm.ConsumeDirectMouseLook(dyaw, dpitch)) {
        const float fov_scale = QueryCameraFovScale(base, t_cam_player);
        dyaw *= fov_scale;
        dpitch *= fov_scale;
        const float cur_yaw = std::bit_cast<float>(REX_LOAD_U32(ctx.r3.u32));
        REX_STORE_U32(ctx.r3.u32, std::bit_cast<uint32_t>(cur_yaw + dyaw));
        ctx.f22.f64 = static_cast<double>(static_cast<float>(ctx.f22.f64) + dyaw);
        // Line 3263 computes new_pitch = old_pitch + f21, so adding +dpitch adds +dpitch.
        ctx.f21.f64 = static_cast<double>(static_cast<float>(ctx.f21.f64) + dpitch);
      }
    }
  } else if (ctx.lr == 0x82240F20u) {
    // sub_8223F520 auto-center camera (r22==4, walking with zero stick). Keep direct-mouse
    // active so the very first frame of mouse movement never triggers the lock-on stick fallback.
    float dyaw = 0.0f;
    float dpitch = 0.0f;
    (void)kbm.ConsumeDirectMouseLook(dyaw, dpitch);
  } else if (ctx.lr == 0x82250594u) {
    // sub_8224FF60 secondary / helicopter / special aiming camera.
    float dyaw = 0.0f;
    float dpitch = 0.0f;
    if (ctx.r3.u32 != 0u && kbm.ConsumeDirectMouseLook(dyaw, dpitch)) {
      const float fov_scale = QueryCameraFovScale(base, t_cam_player);
      dyaw *= fov_scale;
      dpitch *= fov_scale;
      const float cur_yaw = std::bit_cast<float>(REX_LOAD_U32(ctx.r3.u32));
      REX_STORE_U32(ctx.r3.u32, std::bit_cast<uint32_t>(cur_yaw + dyaw));
      t_sub8224ff60_pending_dpitch = dpitch;
    }
  }
  __imp__sub_8223F4B8(ctx, base);
}

REX_HOOK_RAW(sub_82390BF0) {
  if (!crackdown2::KbmInput::Instance().IsCtrlAimAcceleration()) {
    if (ctx.lr == 0x8223FFE8u || ctx.lr == 0x82240034u) {
      // sub_8223F520 squares (result * 127)^2 / 127^2 at loc_8224044C;
      // returning sqrt(|x|) cancels the squaring so turn speed is exact 1:1 linear.
      const float x = std::clamp(static_cast<float>(ctx.f1.f64), 0.0f, 1.0f);
      ctx.f1.f64 = static_cast<double>(std::sqrt(x));
      return;
    }
    if (ctx.lr == 0x822502F0u || ctx.lr == 0x8225033Cu) {
      // sub_8224FF60 does not square afterwards; pass through 1:1 linear.
      ctx.f1.f64 = static_cast<double>(std::clamp(static_cast<float>(ctx.f1.f64), 0.0f, 1.0f));
      return;
    }
  }
  __imp__sub_82390BF0(ctx, base);
}

REX_HOOK_RAW(sub_8271F720) {
  if (!crackdown2::KbmInput::Instance().IsCtrlAimAcceleration()) {
    // Linearize the 6-point response table (X[0..5] @ 0x832B6D7C, Y[0..5] @ 0x832B6DA4)
    // while keeping full-stick output identical to Y[5].
    const float x_max = std::bit_cast<float>(REX_LOAD_U32(0x832B6D7Cu + 20u));
    const float y_max = std::bit_cast<float>(REX_LOAD_U32(0x832B6DA4u + 20u));
    if (x_max > 0.0f && y_max > 0.0f) {
      const float in = static_cast<float>(ctx.f1.f64);
      const float mag = std::min(std::fabs(in), x_max);
      const float out = (mag / x_max) * y_max;
      ctx.f1.f64 = static_cast<double>(in < 0.0f ? -out : out);
      return;
    }
  }
  __imp__sub_8271F720(ctx, base);
}
