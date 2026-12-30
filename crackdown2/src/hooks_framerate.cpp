// crackdown2 - measured simulation clock for frame rates above 30 (--sim_game_clock)
//
// Same engine and design as Crackdown 1 (its hooks_framerate.cpp and docs/60fps-audit.md):
// - The main loop sub_82369AA0 calls the game update sub_82915C70 (its only caller) with
//   f1 = [0x832B60F8] * 1/30 (pooled literal 0x82114994): a fixed step per frame.
// - The step query sub_827671D0 (183 callers) returns [0x83205EF4] * 1/30 while the clock is locked.
// - Sixteen inlined timers add `locked ? 33 : ...` ms per frame (config/midasm_hooks.toml).
// - The clock object [0x82800B0C] is always locked (+13 = 1) in retail.
// At 60 fps all three run twice as fast. With --sim_game_clock the update dt and the step query are scaled by
// measured step / (1/30) and the 16 timers get the measured whole ms (remainder carried to the next frame);
// the pooled 1/30 literal itself is left alone (Crackdown 1's --sim_step_literal: it has other readers, Havok's
// hkWorldCinfo among them). Measured = host time between presents (hooks_frametime.cpp), clamped to
// 1/2000..1/20 s so loading stalls don't become huge steps and unguarded 1/dt sites never divide by zero.
// Flags are read once, at the first frame.
//
// --sim_frame_fixes (with --sim_game_clock): the frame-locked steps those three don't reach, the same classes as
// Crackdown 1's docs/60fps-audit.md (bit: what, config/midasm_hooks.toml has the disassembly):
//   0 the 30 Hz frame counter 0x8383A96C (38 readers; speech/line, respawn and UI deadlines in frames)
//   1 crowd animation clock sub_825E4AA0          2 sub_827338E8 timer += 1/30
//   3 sub_82334738 per-frame decay x -= x/30      4 0.033 dt passed by sub_826C9278
//   5 1/30 dt passed by sub_82549940              6 1/30 dt passed by sub_8256DCD0
//   7 stairs ground snap sub_82208998 (Crackdown 1 sub_822B4D40, below)
// --diag_sim_sites logs how often each site runs (every 5 s), to check they are per-frame.

#include "generated/default/crackdown2_init.h"
#include "midasm_hooks.h"
#include "ap/bridge.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <fmt/format.h>
#include <rex/ppc/hook.h>

#include "cd2_log.h"
#include "cd2_settings.h"
#include "host_tuning.h"
#include "kbm_input.h"

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t kLockedFrameMs = 33;
constexpr double kMinStep = 1.0 / 2000.0;
constexpr double kMaxStep = 1.0 / 20.0;

struct SimFlags {
  bool game_clock = crackdown2::GetSettings().sim_game_clock.Get();
  int32_t sites = crackdown2::GetSettings().sim_game_clock_sites.Get();
  int32_t fixes = crackdown2::GetSettings().sim_frame_fixes.Get();
  bool diag = crackdown2::GetSettings().diag_sim_sites.Get();
};
const SimFlags& Sim() {
  static const SimFlags flags = [] {
    SimFlags f;
    if (f.game_clock) REXLOG_INFO("sim_game_clock: on (sites mask {:04X}, fixes {:02X})", f.sites, f.fixes);
    return f;
  }();
  return flags;
}

Clock::time_point g_last_frame{};
double g_ms_carry = 0.0;
std::atomic<uint32_t> g_frame_ms{kLockedFrameMs};  // read by the mid-asm hooks (any thread)
std::atomic<float> g_step_scale{1.0f};             // measured step / (1/30)
double g_counter_carry = 0.0;                      // frame counter: fractional 30 Hz ticks
double g_climb_tick_carry = 0.0;                   // 30 Hz accumulator for climb/ledge frame counters
std::atomic<bool> g_climb_tick_30hz{true};

bool Fix(int bit) { return Sim().game_clock && (Sim().fixes & (1 << bit)); }
float StepScale() { return g_step_scale.load(std::memory_order_relaxed); }
bool ClimbTick30Hz() { return !Fix(7) || g_climb_tick_30hz.load(std::memory_order_relaxed); }

// --diag_sim_sites: calls per site since the last report.
constexpr int kDiagSlots = 8;
std::atomic<uint32_t> g_diag_calls[kDiagSlots];
void Count(int bit) {
  if (Sim().diag) g_diag_calls[bit].fetch_add(1, std::memory_order_relaxed);
}
void ReportSites() {
  static Clock::time_point last = Clock::now();
  static uint32_t frames = 0;
  ++frames;
  const Clock::time_point now = Clock::now();
  if (now - last < std::chrono::seconds(5)) return;
  std::string line;
  for (int i = 0; i < kDiagSlots; ++i) line += " " + std::to_string(g_diag_calls[i].exchange(0));
  REXLOG_INFO("diag_sim_sites: {} frames, calls per fix bit:{}", frames, line);
  frames = 0;
  last = now;
}
}  // namespace

namespace crackdown2 {
void ReportDiagHighFpsFns();
bool DiagHighFpsEnabled();
bool IsSimGameClockEnabled() { return Sim().game_clock; }
float GetSimStepScale() { return StepScale(); }
// Called once per guest frame, right after the frame pacer (hooks_frametime.cpp).
void UpdateSimClock() {
  if (Sim().diag) ReportSites();
  if (DiagHighFpsEnabled()) ReportDiagHighFpsFns();
  if (!Sim().game_clock) return;
  const Clock::time_point now = Clock::now();
  if (g_last_frame != Clock::time_point{}) {
    const double dt = std::clamp(std::chrono::duration<double>(now - g_last_frame).count(), kMinStep, kMaxStep);
    g_ms_carry += dt * 1000.0;
    const uint32_t ms = uint32_t(std::floor(g_ms_carry));  // fractional ms carried across frames (may be 0 above 1000 FPS)
    g_ms_carry -= ms;
    g_frame_ms.store(ms, std::memory_order_relaxed);
    // Use unquantized measured dt for continuous simulation/physics/camera scaling so 90/120 FPS
    // never suffers 9-12.5% frame-to-frame integer-ms step jitter while staying locked to 30 Hz speed.
    const float scale = static_cast<float>(dt * 30.0);
    g_step_scale.store(scale, std::memory_order_relaxed);
    if (scale >= 1.0f) {
      g_climb_tick_carry = 0.0;
      g_climb_tick_30hz.store(true, std::memory_order_relaxed);
    } else {
      g_climb_tick_carry += static_cast<double>(scale);
      const bool tick = (g_climb_tick_carry >= 1.0);
      if (tick) g_climb_tick_carry -= 1.0;
      g_climb_tick_30hz.store(tick, std::memory_order_relaxed);
    }
  }
  g_last_frame = now;
}
}  // namespace crackdown2

#define CD2_DEFINE_FRAME_MS(bit, addr)                                      \
  void Cd2FrameMs_##addr(PPCRegister& r) {                                  \
    if constexpr (0x##addr##u == 0x82240290u || 0x##addr##u == 0x82250438u) \
      if (!crackdown2::KbmInput::Instance().IsCtrlAimAcceleration()) {      \
        r.u64 = 0;                                                          \
        return;                                                             \
      }                                                                     \
    if (Sim().game_clock && (Sim().sites & (1 << (bit))))                   \
      r.u64 = g_frame_ms.load(std::memory_order_relaxed);                   \
  }
CD2_FRAME_MS_SITES(CD2_DEFINE_FRAME_MS)
#undef CD2_DEFINE_FRAME_MS

// Game update: f1 = dt.
REX_HOOK_RAW(sub_82915C70) {
  if (Sim().game_clock) ctx.f1.f64 = double(float(ctx.f1.f64) * g_step_scale.load(std::memory_order_relaxed));
  __imp__sub_82915C70(ctx, base);
  // AP bridge on the game thread, after the update: queued network work, checks and skill grants (the present
  // hook runs on the render thread, where calling the skill setter crashed, run crackdown2_004).
  crackdown2::ap::OnFrame(ctx, base);
  crackdown2::ap::ProbeUpdate(ctx, base);
  crackdown2::TickPendingCleanShutdown(ctx, base);
}

// Step query: returns the step in f1.
// Guarded by t_scaled_literal_depth so functions wrapped in ScopedScaleStepLiteral
// (e.g. sub_822A01E0) never double-scale 0x82114994 inside sub_827671D0.
namespace {
thread_local int t_scaled_literal_depth = 0;
}
REX_HOOK_RAW(sub_827671D0) {
  __imp__sub_827671D0(ctx, base);
  if (Sim().game_clock && t_scaled_literal_depth == 0)
    ctx.f1.f64 = double(float(ctx.f1.f64) * g_step_scale.load(std::memory_order_relaxed));
}

// Bits 1, 2, 4-6: a literal 30 Hz step (1/30 or 0.033) just loaded into f.
#define CD2_DEFINE_SCALE_STEP(bit, addr)                                         void Cd2ScaleStep_##addr(PPCRegister& f) {                                      Count(bit);                                                                    if (Fix(bit)) f.f64 = double(float(f.f64) * StepScale());                    }
CD2_SCALE_STEP_SITES(CD2_DEFINE_SCALE_STEP)
#undef CD2_DEFINE_SCALE_STEP

// Bit 3: f is the 1/30 in x * (1 - 1/30), applied once per frame. Per measured step that is
// (1 - 1/30)^(step * 30) to decay as much per second as at 30 fps.
void Cd2ScaleDecay_82334B2C(PPCRegister& f) {
  Count(3);
  if (Fix(3)) f.f64 = double(1.0f - std::pow(1.0f - float(f.f64), StepScale()));
}

// Bit 0: r is the frame counter + 1. Make it + whole 30 Hz ticks elapsed (fraction carried), so frame-count
// deadlines last as long as at 30 fps. Only the main loop runs this (sub_82338648, once per frame).
void Cd2FrameCounterTick(PPCRegister& r) {
  Count(0);
  if (!Fix(0)) return;
  g_counter_carry += StepScale();
  const uint32_t ticks = uint32_t(std::floor(g_counter_carry));
  g_counter_carry -= ticks;
  r.u64 = uint32_t(r.u32 - 1u + ticks);
}

bool DiagHighFps() {
  static const bool enabled = [] {
#if defined(_WIN32)
    char* v = nullptr;
    size_t len = 0;
    if (_dupenv_s(&v, &len, "CD2_DIAG_HIGHFPS") == 0 && v) {
      const bool on = v[0] != '\0' && v[0] != '0';
      std::free(v);
      return on;
    }
    return false;
#else
    const char* v = std::getenv("CD2_DIAG_HIGHFPS");
    return v && v[0] != '\0' && v[0] != '0';
#endif
  }();
  return enabled;
}
namespace crackdown2 {
bool DiagHighFpsEnabled() { return DiagHighFps(); }
}  // namespace crackdown2

// Bit 7: stairs speed bug (Crackdown 1 hooks_framerate.cpp, sub_822B4D40; same code here). The character
// controller sub_822498F8 calls the step-down snap sub_82208998(controller r3, dt f1, out r5), which ends with
// (0x8220911C..0x82209124) `fdivs f12,f13,f21; fneg f11,f12; stfs f11,4(r23)`: out.y = -drop * gain / dt
// (f21 = dt, r23 = out). A stair step is a fixed height, so at 60 fps the pull doubles and Havok's character
// proxy turns part of it into forward speed on stair edges (Crackdown 1: 24 m/s peaks against 12 at 30 fps).
// Scaling by dt * 30 gives it the 30 fps velocity. Frames of 1/32 s or longer (30 fps) are left alone.
REX_HOOK_RAW(sub_82208998) {
  const uint32_t out = ctx.r5.u32;
  if (!out) {
    __imp__sub_82208998(ctx, base);
    return;
  }
  const float dt = float(ctx.f1.f64);
  const uint32_t before = REX_LOAD_U32(out + 4);
  __imp__sub_82208998(ctx, base);
  const uint32_t after = REX_LOAD_U32(out + 4);
  if (after == before) return;  // no snap this step
  Count(7);
  if (Fix(7) && dt > 0.0f && dt < 1.0f / 32.0f) {
    const float raw_y = std::bit_cast<float>(after);
    const float scaled_y = raw_y * dt * 30.0f;
    REX_STORE_U32(out + 4, std::bit_cast<uint32_t>(scaled_y));
    if (DiagHighFps()) {
      static Clock::time_point last_log{};
      const Clock::time_point now = Clock::now();
      if (now - last_log > std::chrono::milliseconds(100)) {
        last_log = now;
        REXLOG_INFO("diag_highfps: sub_82208998 dt={:.5f} raw_y={:.2f} scaled_y={:.2f}", dt, raw_y, scaled_y);
      }
    }
  }
}

// Bit 7: horizontal overlap/separation velocity explosion at >30 FPS (same 1/dt class as sub_82208998).
// Both sub_8222FEF8 (133.cpp:1337, called from sub_822498F8) and sub_822D4528 (245.cpp:6284, called from
// sub_822FBD88 -> sub_8230BD50) compute geometric separation displacements and divide by dt before calling
// setLinearVelocity (sub_82551910 / vtable+256), preserving Y via (vel_y * dt) / dt. At 180 FPS that
// multiplies horizontal push velocity by ~6x. Clamping their dt argument to >= 1/30 s gives the 30 Hz
// separation velocity while leaving Y unchanged.
REX_HOOK_RAW(sub_8222FEF8) {
  const float dt = float(ctx.f1.f64);
  if (Fix(7) && dt > 0.0f && dt < 1.0f / 30.0f) {
    ctx.f1.f64 = double(1.0f / 30.0f);
  }
  __imp__sub_8222FEF8(ctx, base);
}

REX_HOOK_RAW(sub_822D4528) {
  const float dt = float(ctx.f1.f64);
  if (Fix(7) && dt > 0.0f && dt < 1.0f / 30.0f) {
    ctx.f1.f64 = double(1.0f / 30.0f);
  }
  __imp__sub_822D4528(ctx, base);
}

// Optional high-FPS diagnostics (CD2_DIAG_HIGHFPS=1; zero logging overhead when unset).
REX_HOOK_RAW(sub_82551910) {
  if (DiagHighFps() && ctx.r4.u32) {
    const uint32_t vel_ptr = ctx.r4.u32;
    const float vx = std::bit_cast<float>(REX_LOAD_U32(vel_ptr + 0));
    const float vy = std::bit_cast<float>(REX_LOAD_U32(vel_ptr + 4));
    const float vz = std::bit_cast<float>(REX_LOAD_U32(vel_ptr + 8));
    const float horiz = std::sqrt(vx * vx + vz * vz);
    if (horiz > 15.0f) {
      static Clock::time_point last_log{};
      const Clock::time_point now = Clock::now();
      if (now - last_log > std::chrono::milliseconds(50)) {
        last_log = now;
        REXLOG_INFO("diag_highfps: setLinearVelocity lr={:08X} ent={:08X} v=({:.2f},{:.2f},{:.2f}) h={:.2f} scale={:.4f}",
                    uint32_t(ctx.lr), ctx.r3.u32, vx, vy, vz, horiz, StepScale());
      }
    }
  }
  __imp__sub_82551910(ctx, base);
}

REX_HOOK_RAW(sub_8239DD28) {
  const float dt = float(ctx.f1.f64);
  if (Fix(7) && dt > 0.0f && dt < 1.0f / 30.0f) {
    ctx.f1.f64 = double(1.0f / 30.0f);
  }
  __imp__sub_8239DD28(ctx, base);
  if (DiagHighFps() && ctx.r3.u32 != 0) {
    static Clock::time_point last_log{};
    const Clock::time_point now = Clock::now();
    if (now - last_log > std::chrono::milliseconds(100)) {
      last_log = now;
      REXLOG_INFO("diag_highfps: sub_8239DD28 step-up hit r3={:08X} dt={:.5f} scale={:.4f}",
                  ctx.r3.u32, dt, StepScale());
    }
  }
}

// Distant/crowd NPC movement speed at >30 FPS (gated by Fix(1), crowd clock bit):
// These crowd/pedestrian movement functions read the pooled 1/30 s literal at 0x82114994
// (and sub_82292300's `[npc+240] != 1` branch used by `([ped+943] & 0x10) != 0` fleeing/active
// sidewalk civilians reads 0x820F91DC, which has no other readers in the binary) to compute
// per-frame step distances ([npc+72] = speed * step) and spline-edge progress (sub_825E70E8).
// Leaving 0x820F91DC unscaled caused those active/fleeing civilians to run 3x..4x fast at 100..124 FPS
// while `[ped+943] & 0x10 == 0` civilians moved normally. Temporarily scale both literals by
// StepScale() for the duration of these calls (mutex + refcount guarded).
namespace {
constexpr uint32_t kStepLiteralAddr = 0x82114994u;
constexpr uint32_t kAltStepLiteralAddr = 0x820F91DCu;  // sub_82292300 (`[npc+240] != 1`) sole reader
constexpr uint32_t kCrowdVelBlendAddr = 0x820EA9B4u;   // sub_82293230 velocity blend 0.10f (not in callees)
constexpr uint32_t kCrowdFwdBlendAddr = 0x82112710u;   // sub_82293230 facing blend 0.40f (shared w/ speed clamp!)
constexpr uint32_t kCrowdNudgeAddr = 0x820F02C4u;      // sub_822902E8 forward nudge 0.20f (not in callees)
constexpr uint32_t kCrowdOneAddr = 0x8208E84Cu;        // 1.0f
constexpr uint32_t kCrowdZeroAddr = 0x820F7680u;       // 0.0f
constexpr uint32_t kCrowdMsMulAddr = 0x8213D7C4u;      // sub_825E70E8 speed/time multiplier
constexpr uint32_t kCrowdU16MaxAddr = 0x820F9044u;     // 65534.0f
constexpr uint32_t kCrowdU16InvAddr = 0x820F9048u;     // 1/65534.0f
constexpr uint32_t kCrowdGlobalMgrAddr = 0x83800BC4u;
constexpr uint32_t kCrowdEdgeMgrAddr = 0x83740D28u;
constexpr uint32_t kCrowdNpcArrayOffset = 0x240EF8u;
constexpr uint32_t kCrowdNpcCountOffset = 0x367144u;
constexpr uint32_t kCrowdUpdateCallLr = 0x82293AA4u;   // return address in sub_82293230 right after bl sub_822902E8

std::mutex g_step_literal_mutex;
int g_step_literal_refcount = 0;
uint32_t g_step_literal_orig_bits = 0;
uint32_t g_alt_step_literal_orig_bits = 0;
int g_vel_blend_refcount = 0;
uint32_t g_vel_blend_orig_bits = 0;
int g_nudge_refcount = 0;
uint32_t g_nudge_orig_bits = 0;

void EnsureWritableFloat(uint8_t* mem_base, uint32_t addr) {
#if defined(_WIN32)
  DWORD old_prot = 0;
  VirtualProtect(mem_base + addr, sizeof(uint32_t), PAGE_READWRITE, &old_prot);
#else
  (void)mem_base;
  (void)addr;
#endif
}

void LogCrowdSteeringLiteralsOnce(uint8_t* base) {
  if (!DiagHighFps() || !base) return;
  static bool logged = false;
  if (logged) return;
  logged = true;
  REXLOG_INFO("diag_highfps: crowd steering literals vel_blend={:.6f} fwd_blend={:.6f} nudge={:.6f} ms_mul={:.6f} u16_max={:.2f} u16_inv={:.8f}",
              std::bit_cast<float>(REX_LOAD_U32(kCrowdVelBlendAddr)),
              std::bit_cast<float>(REX_LOAD_U32(kCrowdFwdBlendAddr)),
              std::bit_cast<float>(REX_LOAD_U32(kCrowdNudgeAddr)),
              std::bit_cast<float>(REX_LOAD_U32(kCrowdMsMulAddr)),
              std::bit_cast<float>(REX_LOAD_U32(kCrowdU16MaxAddr)),
              std::bit_cast<float>(REX_LOAD_U32(kCrowdU16InvAddr)));
}

// Scoped scaling of 0x820EA9B4 (velocity blend decay 1 - (1 - a)^scale) inside sub_82293230.
struct ScopedScaleVelBlend {
  uint8_t* base = nullptr;
  bool entered = false;
  explicit ScopedScaleVelBlend(uint8_t* mem_base) : base(mem_base) {
    if (!base || !Fix(1)) return;
    const float scale = StepScale();
    if (!(scale > 0.0f && scale < 1.0f)) return;
    std::lock_guard<std::mutex> lock(g_step_literal_mutex);
    if (g_vel_blend_refcount++ == 0) {
      static const bool s_writable = [mem_base] { EnsureWritableFloat(mem_base, kCrowdVelBlendAddr); return true; }();
      (void)s_writable;
      g_vel_blend_orig_bits = REX_LOAD_U32(kCrowdVelBlendAddr);
      const float orig = std::bit_cast<float>(g_vel_blend_orig_bits);
      if (orig > 0.0f && orig < 1.0f) {
        const float scaled = 1.0f - std::pow(1.0f - orig, scale);
        REX_STORE_U32(kCrowdVelBlendAddr, std::bit_cast<uint32_t>(scaled));
      }
    }
    entered = true;
  }
  ~ScopedScaleVelBlend() {
    if (!entered) return;
    std::lock_guard<std::mutex> lock(g_step_literal_mutex);
    if (--g_vel_blend_refcount == 0) {
      REX_STORE_U32(kCrowdVelBlendAddr, g_vel_blend_orig_bits);
    }
  }
};

// Scoped scaling of 0x820F02C4 (forward waypoint nudge 0.20f * scale) inside sub_822902E8.
struct ScopedScaleNudge {
  uint8_t* base = nullptr;
  bool entered = false;
  explicit ScopedScaleNudge(uint8_t* mem_base) : base(mem_base) {
    if (!base || !Fix(1)) return;
    const float scale = StepScale();
    if (!(scale > 0.0f && scale < 1.0f)) return;
    std::lock_guard<std::mutex> lock(g_step_literal_mutex);
    if (g_nudge_refcount++ == 0) {
      static const bool s_writable = [mem_base] { EnsureWritableFloat(mem_base, kCrowdNudgeAddr); return true; }();
      (void)s_writable;
      g_nudge_orig_bits = REX_LOAD_U32(kCrowdNudgeAddr);
      const float orig = std::bit_cast<float>(g_nudge_orig_bits);
      REX_STORE_U32(kCrowdNudgeAddr, std::bit_cast<uint32_t>(orig * scale));
    }
    entered = true;
  }
  ~ScopedScaleNudge() {
    if (!entered) return;
    std::lock_guard<std::mutex> lock(g_step_literal_mutex);
    if (--g_nudge_refcount == 0) {
      REX_STORE_U32(kCrowdNudgeAddr, g_nudge_orig_bits);
    }
  }
};

struct SplineCarryEntry {
  double carry = 0.0;
  uint16_t last_cur = 0;
  bool forward = false;
};
std::mutex g_spline_carry_mutex;
std::unordered_map<uint32_t, SplineCarryEntry> g_spline_carry;

using CrowdPrevFwdMap = std::unordered_map<uint32_t, std::array<float, 3>>;
thread_local CrowdPrevFwdMap* t_crowd_prev_fwd = nullptr;
thread_local CrowdPrevFwdMap t_crowd_prev_fwd_storage;

struct ScopedCrowdPrevFwd {
  CrowdPrevFwdMap* prev_ptr = nullptr;
  ScopedCrowdPrevFwd(uint8_t* base, bool active) {
    if (!active || !base) return;
    t_crowd_prev_fwd_storage.clear();
    const uint32_t mgr = REX_LOAD_U32(kCrowdGlobalMgrAddr);
    const uint32_t arr_base = mgr ? REX_LOAD_U32(mgr + 4u) : 0u;
    const uint32_t count = arr_base ? REX_LOAD_U32(arr_base + kCrowdNpcCountOffset) : 0u;
    if (arr_base && count > 0u && count <= 8192u) {
      t_crowd_prev_fwd_storage.reserve(count);
      for (uint32_t i = 0; i < count; ++i) {
        const uint32_t npc = REX_LOAD_U32(arr_base + kCrowdNpcArrayOffset + i * 4u);
        if (!npc || !REX_LOAD_U32(npc + 64u)) continue;
        std::array<float, 3> fwd{
            std::bit_cast<float>(REX_LOAD_U32(npc + 32u)),
            std::bit_cast<float>(REX_LOAD_U32(npc + 36u)),
            std::bit_cast<float>(REX_LOAD_U32(npc + 40u))};
        t_crowd_prev_fwd_storage[npc] = fwd;
      }
    }
    prev_ptr = t_crowd_prev_fwd;
    t_crowd_prev_fwd = &t_crowd_prev_fwd_storage;
  }
  ~ScopedCrowdPrevFwd() {
    if (t_crowd_prev_fwd == &t_crowd_prev_fwd_storage) {
      t_crowd_prev_fwd = prev_ptr;
    }
  }
};

struct ScopedScaleStepLiteral {
  uint8_t* base = nullptr;
  bool entered = false;

  explicit ScopedScaleStepLiteral(uint8_t* mem_base) : base(mem_base) {
    if (!base || !Fix(1)) return;
    entered = true;
    ++t_scaled_literal_depth;
    std::lock_guard<std::mutex> lock(g_step_literal_mutex);
    if (g_step_literal_refcount++ == 0) {
#if defined(_WIN32)
      static const bool s_writable = [mem_base] {
        DWORD old_prot = 0;
        VirtualProtect(mem_base + kStepLiteralAddr, sizeof(uint32_t), PAGE_READWRITE, &old_prot);
        VirtualProtect(mem_base + kAltStepLiteralAddr, sizeof(uint32_t), PAGE_READWRITE, &old_prot);
        return true;
      }();
      (void)s_writable;
#endif
      const float scale = StepScale();
      g_step_literal_orig_bits = REX_LOAD_U32(kStepLiteralAddr);
      g_alt_step_literal_orig_bits = REX_LOAD_U32(kAltStepLiteralAddr);
      REX_STORE_U32(kStepLiteralAddr, std::bit_cast<uint32_t>(std::bit_cast<float>(g_step_literal_orig_bits) * scale));
      REX_STORE_U32(kAltStepLiteralAddr, std::bit_cast<uint32_t>(std::bit_cast<float>(g_alt_step_literal_orig_bits) * scale));
      if (DiagHighFps()) {
        static bool logged_consts = false;
        if (!logged_consts) {
          logged_consts = true;
          REXLOG_INFO("diag_highfps: crowd constants step={:.6f} alt={:.6f} ms_mul={:.6f} crowd_dt={:.6f}",
                      std::bit_cast<float>(g_step_literal_orig_bits),
                      std::bit_cast<float>(g_alt_step_literal_orig_bits),
                      std::bit_cast<float>(REX_LOAD_U32(0x820F97F8u)),
                      std::bit_cast<float>(REX_LOAD_U32(0x830A0014u)));
        }
      }
    }
  }
  ~ScopedScaleStepLiteral() {
    if (!entered) return;
    {
      std::lock_guard<std::mutex> lock(g_step_literal_mutex);
      if (--g_step_literal_refcount == 0) {
        REX_STORE_U32(kStepLiteralAddr, g_step_literal_orig_bits);
        REX_STORE_U32(kAltStepLiteralAddr, g_alt_step_literal_orig_bits);
      }
    }
    --t_scaled_literal_depth;
  }
};
}  // namespace

// CD2_DIAG_HIGHFPS=1: calls per frame of every remaining unhooked 1/30 (0x82114994) reader plus the scaled
// crowd functions, logged every 5 s, to find which path drives the NPCs that still move fast at high FPS.
namespace {
enum DiagFn : int {
  kDiag825E70E8, kDiag825E3CC8, kDiag825E46E0, kDiag82292300, kDiag822902E8, kDiag82293230,
  kDiag82586FF0, kDiag8270A708, kDiag82309E20, kDiag827245A8, kDiag822A01E0, kDiag8292C5B8,
  kDiag825EB2A0, kDiag825EB2A0Repath, kDiag825EBE20,
  kDiagFnCount
};
constexpr const char* kDiagFnNames[kDiagFnCount] = {
  "825E70E8", "825E3CC8", "825E46E0", "82292300", "822902E8", "82293230",
  "82586FF0", "8270A708", "82309E20", "827245A8", "822A01E0", "8292C5B8",
  "825EB2A0", "825EB2A0_rp", "825EBE20"};
std::atomic<uint32_t> g_diag_fn_calls[kDiagFnCount];
std::atomic<uint32_t> g_diag_fn_frames{0};
void DiagFnCall(int fn) {
  if (DiagHighFps()) g_diag_fn_calls[fn].fetch_add(1, std::memory_order_relaxed);
}
}  // namespace

namespace crackdown2 {
// Called once per guest frame from UpdateSimClock when CD2_DIAG_HIGHFPS=1.
void ReportDiagHighFpsFns() {
  static Clock::time_point last = Clock::now();
  g_diag_fn_frames.fetch_add(1, std::memory_order_relaxed);
  const Clock::time_point now = Clock::now();
  if (now - last < std::chrono::seconds(5)) return;
  last = now;
  const uint32_t frames = g_diag_fn_frames.exchange(0);
  std::string line;
  for (int i = 0; i < kDiagFnCount; ++i) {
    const uint32_t c = g_diag_fn_calls[i].exchange(0);
    if (c) line += fmt::format(" {}={:.2f}", kDiagFnNames[i], frames ? double(c) / frames : 0.0);
  }
  REXLOG_INFO("diag_highfps: calls/frame over {} frames (scale {:.3f}):{}", frames, StepScale(), line);
}
}  // namespace crackdown2

REX_HOOK_RAW(sub_82586FF0) {
  DiagFnCall(kDiag82586FF0);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_82586FF0(ctx, base);
}
REX_HOOK_RAW(sub_8270A708) {
  DiagFnCall(kDiag8270A708);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_8270A708(ctx, base);
}
REX_HOOK_RAW(sub_82309E20) {
  DiagFnCall(kDiag82309E20);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_82309E20(ctx, base);
}
REX_HOOK_RAW(sub_827245A8) { DiagFnCall(kDiag827245A8); __imp__sub_827245A8(ctx, base); }
REX_HOOK_RAW(sub_822A01E0) {
  DiagFnCall(kDiag822A01E0);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_822A01E0(ctx, base);
}
REX_HOOK_RAW(sub_823C2270) {
  ScopedScaleStepLiteral guard(base);
  __imp__sub_823C2270(ctx, base);
}
REX_HOOK_RAW(sub_8292C5B8) { DiagFnCall(kDiag8292C5B8); __imp__sub_8292C5B8(ctx, base); }

REX_HOOK_RAW(sub_825E70E8) {
  DiagFnCall(kDiag825E70E8);
  LogCrowdSteeringLiteralsOnce(base);
  if (!base || !Fix(1)) {
    __imp__sub_825E70E8(ctx, base);
    return;
  }
  // Replacement with fractional u16 carry accumulator so high-FPS steps with delta_f < 1.0
  // don't truncate to 0 and stall distant crowd NPCs on long spline edges.
  const uint32_t npc = ctx.r3.u32;
  const uint32_t node = npc ? REX_LOAD_U32(npc + 68u) : 0u;
  if (!node) return;
  const uint32_t one_bits = REX_LOAD_U32(kCrowdOneAddr);
  const uint32_t zero_bits = REX_LOAD_U32(kCrowdZeroAddr);
  const uint16_t cur = REX_LOAD_U16(node + 28u);
  if (cur == 0xFFFFu) {
    {
      std::lock_guard<std::mutex> lock(g_spline_carry_mutex);
      g_spline_carry.erase(node);
    }
    REX_STORE_U32(npc + 156u, one_bits);
    return;
  }
  const uint8_t flags = REX_LOAD_U8(node + 30u);
  const uint32_t mgr = REX_LOAD_U32(kCrowdEdgeMgrAddr);
  float seg_len = 0.0f;
  bool valid = false;
  bool forward = false;
  if (flags & 1u) {
    seg_len = std::bit_cast<float>(REX_LOAD_U32(mgr + 84u));
    forward = true;
    valid = true;
  } else if (flags & 0x10u) {
    seg_len = std::bit_cast<float>(REX_LOAD_U32(mgr + 88u));
    forward = false;
    valid = true;
  }
  if (!valid) {
    {
      std::lock_guard<std::mutex> lock(g_spline_carry_mutex);
      g_spline_carry.erase(node);
    }
    REX_STORE_U16(node + 28u, 0xFFFFu);
    REX_STORE_U32(npc + 156u, one_bits);
    return;
  }
  const float one = std::bit_cast<float>(one_bits);
  const float ms_mul = std::bit_cast<float>(REX_LOAD_U32(kCrowdMsMulAddr));
  const float u16_max = std::bit_cast<float>(REX_LOAD_U32(kCrowdU16MaxAddr));
  const float u16_inv = std::bit_cast<float>(REX_LOAD_U32(kCrowdU16InvAddr));
  const float step_s = (1.0f / 30.0f) * StepScale();
  const float delta_f = (((one / seg_len) * step_s) * ms_mul) * u16_max;
  uint32_t step = 0u;
  if (std::isfinite(delta_f) && delta_f >= 0.0f) {
    std::lock_guard<std::mutex> lock(g_spline_carry_mutex);
    if (g_spline_carry.size() > 4096u) g_spline_carry.clear();
    auto& e = g_spline_carry[node];
    if (e.last_cur != cur || e.forward != forward) {
      e.carry = 0.0;
      e.last_cur = cur;
      e.forward = forward;
    }
    e.carry += static_cast<double>(delta_f);
    double whole = std::floor(e.carry);
    if (whole > 65535.0) whole = 65535.0;
    step = static_cast<uint32_t>(whole);
    e.carry -= static_cast<double>(step);
    if (forward) {
      const uint32_t next = static_cast<uint32_t>(cur) + step;
      if (next > 65534u) {
        g_spline_carry.erase(node);
        REX_STORE_U32(npc + 156u, one_bits);
        REX_STORE_U16(node + 28u, 0xFFFFu);
        return;
      }
      const uint16_t new_cur = static_cast<uint16_t>(next);
      e.last_cur = new_cur;
      REX_STORE_U16(node + 28u, new_cur);
      const float frac = static_cast<float>(static_cast<int32_t>(new_cur)) * u16_inv;
      REX_STORE_U32(npc + 156u, std::bit_cast<uint32_t>(frac));
      return;
    } else {
      const int32_t next = static_cast<int32_t>(cur) - static_cast<int32_t>(step);
      if (next < 0) {
        g_spline_carry.erase(node);
        REX_STORE_U32(npc + 156u, zero_bits);
        REX_STORE_U16(node + 28u, 0xFFFFu);
        return;
      }
      const uint16_t new_cur = static_cast<uint16_t>(next);
      e.last_cur = new_cur;
      REX_STORE_U16(node + 28u, new_cur);
      const float frac = static_cast<float>(static_cast<int32_t>(new_cur)) * u16_inv;
      REX_STORE_U32(npc + 156u, std::bit_cast<uint32_t>(frac));
      return;
    }
  }
  REX_STORE_U16(node + 28u, cur);
  const float frac = static_cast<float>(static_cast<int32_t>(cur)) * u16_inv;
  REX_STORE_U32(npc + 156u, std::bit_cast<uint32_t>(frac));
}
REX_HOOK_RAW(sub_825E3CC8) {
  DiagFnCall(kDiag825E3CC8);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_825E3CC8(ctx, base);
}
REX_HOOK_RAW(sub_825E46E0) {
  DiagFnCall(kDiag825E46E0);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_825E46E0(ctx, base);
}
REX_HOOK_RAW(sub_82292300) {
  DiagFnCall(kDiag82292300);
  ScopedScaleStepLiteral guard(base);
  __imp__sub_82292300(ctx, base);
}
REX_HOOK_RAW(sub_822902E8) {
  DiagFnCall(kDiag822902E8);
  // Re-blend npc+32 facing vector written by sub_82293230 (which uses pooled 0.40f at 0x82112710,
  // shared with a speed clamp so we cannot mutate 0x82112710 directly) before sub_822902E8 reads it.
  if (base && Fix(1) && t_crowd_prev_fwd && uint32_t(ctx.lr) == kCrowdUpdateCallLr) {
    const float scale = StepScale();
    const uint32_t npc = ctx.r4.u32;
    if (npc && scale > 0.0f && scale < 1.0f) {
      auto it = t_crowd_prev_fwd->find(npc);
      if (it != t_crowd_prev_fwd->end()) {
        const float alpha = std::bit_cast<float>(REX_LOAD_U32(kCrowdFwdBlendAddr));
        if (alpha > 0.0f && alpha < 1.0f) {
          const auto& prev = it->second;
          const float nx = std::bit_cast<float>(REX_LOAD_U32(npc + 32u));
          const float ny = std::bit_cast<float>(REX_LOAD_U32(npc + 36u));
          const float nz = std::bit_cast<float>(REX_LOAD_U32(npc + 40u));
          const float dx = nx - prev[0];
          const float dy = ny - prev[1];
          const float dz = nz - prev[2];
          if (dx * dx + dy * dy + dz * dz > 1e-10f) {
            const float k = std::clamp((1.0f - std::pow(1.0f - alpha, scale)) / alpha, 0.0f, 1.0f);
            const float bx = prev[0] + dx * k;
            const float by = prev[1] + dy * k;
            const float bz = prev[2] + dz * k;
            const float len_sq = bx * bx + by * by + bz * bz;
            if (len_sq > 1e-8f && std::isfinite(len_sq)) {
              const float inv_len = 1.0f / std::sqrt(len_sq);
              REX_STORE_U32(npc + 32u, std::bit_cast<uint32_t>(bx * inv_len));
              REX_STORE_U32(npc + 36u, std::bit_cast<uint32_t>(by * inv_len));
              REX_STORE_U32(npc + 40u, std::bit_cast<uint32_t>(bz * inv_len));
            }
          }
        }
      }
    }
  }
  ScopedScaleStepLiteral guard(base);
  ScopedScaleNudge nudge_guard(base);
  __imp__sub_822902E8(ctx, base);
}
REX_HOOK_RAW(sub_82293230) {
  DiagFnCall(kDiag82293230);
  LogCrowdSteeringLiteralsOnce(base);
  const float scale = StepScale();
  ScopedCrowdPrevFwd fwd_guard(base, Fix(1) && scale > 0.0f && scale < 1.0f);
  ScopedScaleStepLiteral guard(base);
  ScopedScaleVelBlend vel_guard(base);
  __imp__sub_82293230(ctx, base);
}

// High-FPS fix for active/fleeing crowd NPC countdown ent+648 (sub_825EBE20 + sub_825EB2A0):
// - sub_825EBE20 divides remaining distance by ([npc+76] * [npc+72]) where [npc+72] is scaled
//   by StepScale(), so ent+648 became 1/StepScale() (~4-6x) larger and swung wildly with dt jitter.
// - sub_825EB2A0 compares new_648 against prev_648 + 10 (hardcoded 30 Hz frames) and forces an
//   immediate re-path (r28 = 1) when new_648 > prev_648 + 10, then decrements ent+648 by 1 per frame
//   and compares against byte threshold ent+942.
// Normalize ent+648 back to 30 Hz frames right after sub_825EBE20 computes it, and hold its
// per-frame -1 decrement in sub_825EB2A0 on non-30 Hz frames.
REX_HOOK_RAW(sub_825EBE20) {
  DiagFnCall(kDiag825EBE20);
  const uint32_t ent = ctx.r4.u32;
  __imp__sub_825EBE20(ctx, base);
  if (!base || !Fix(1) || !ent) return;
  const float scale = StepScale();
  if (!(scale > 0.0f && scale < 1.0f)) return;
  const int32_t rendered = static_cast<int32_t>(REX_LOAD_U32(ent + 648u));
  if (rendered > 1 && rendered < 1000000) {
    const int32_t f30 = std::max<int32_t>(1, static_cast<int32_t>(std::lround(double(rendered) * double(scale))));
    REX_STORE_U32(ent + 648u, static_cast<uint32_t>(f30));
  }
}

REX_HOOK_RAW(sub_825EB2A0) {
  DiagFnCall(kDiag825EB2A0);
  const uint32_t ent = ctx.r3.u32;
  const bool active = base && Fix(1) && ent != 0u;
  const int32_t prev_648 = active ? static_cast<int32_t>(REX_LOAD_U32(ent + 648u)) : 0;
  const bool hold = active && !ClimbTick30Hz() && prev_648 > 0;
  __imp__sub_825EB2A0(ctx, base);
  if (!active) return;
  const int32_t after_648 = static_cast<int32_t>(REX_LOAD_U32(ent + 648u));
  if (after_648 <= 0 || after_648 > prev_648) {
    DiagFnCall(kDiag825EB2A0Repath);
  }
  if (hold && after_648 == prev_648 - 1) {
    REX_STORE_U32(ent + 648u, static_cast<uint32_t>(prev_648));
  }
}

// High-FPS climbing & geometry-edge traversal fixes (Fix(7)):
// 1. sub_822498F8 writes raw 1-frame dist_sq = ||pos_start - pos_end||^2 into *(ctrl + 312), which
//    shrinks as dt^2 (~45x at 200 FPS). Both sub_822489D8 and next-frame sub_822498F8 compare *(ctrl + 312)
//    against fixed 30 Hz thresholds; failing that check prevents resetting the stuck timer *(ctrl + 316) and
//    strips ground support while climbing/stepping onto corners. Normalize *(ctrl + 312) to 30 Hz equivalent.
// 2. sub_825984E8 belongs to actor+100 (fall/land/ground-impact, not ledge-grab). Its dt-scaled
//    lookahead drives landing raycasts (note: actor+100 active bit also blocks ledge-grab in
//    sub_8259D060). Keep the existing 30 Hz dt floor pending separate A/B testing.
// 3. The ledge-hang/climb state machine (sub_825A53B8, sub_825A5B88, sub_825A4BA8) uses
//    hardcoded per-frame byte counters (+3154, +3149, +3150, +3148). In sub_825A53B8, each call
//    also subtracts *(vec4*)(ctrl + 2416) = (startPos - targetPos) * 0.25 from currentPos; running
//    that subtraction on non-30Hz frames while holding +3154 overshoots targetPos by ~6-8x (~1m
//    below the ledge at 230 FPS). Temporarily zero ctrl+2416 on held frames so velocity zeroing
//    and transform locking still run every frame while total displacement stays exactly 1.0*delta.
// 4. sub_82348480 wipes airborne upward velY (ctrl+356) to 0 on the first frame Havok's integrate
//    (sub_823AFDC0) grazes an overhang/bevel lip. At 30 FPS a single 33 ms integrate sweeps ~35 cm
//    and deflects horizontally past protruding bevels; at 230 FPS each 4.3 ms step only sweeps
//    ~4.5 cm and wipes velY on the first graze before horizontal deflection can clear the lip.
//    Debounce airborne upward velY wipes over a 50 ms window so overhangs clear like 30 FPS while
//    flat ceilings still stop the jump normally.
namespace {
thread_local uint32_t t_climb_init_depth = 0u;

struct CeilingGraceEntry {
  uint32_t ctrl = 0;
  float accum_s = 0.0f;
  uint64_t stamp = 0;
};
std::mutex g_ceiling_grace_mutex;
std::array<CeilingGraceEntry, 32> g_ceiling_grace{};
uint64_t g_ceiling_grace_stamp = 0;
constexpr float kCeilingGraceSec = 0.050f;
}  // namespace

REX_HOOK_RAW(sub_82348480) {
  const uint32_t ctrl = ctx.r3.u32;
  const uint32_t desired_vel = ctx.r5.u32;
  const float dt = float(ctx.f1.f64);
  const bool active = base && Fix(7) && ctrl != 0u && dt > 0.0f && dt < 1.0f / 30.0f;
  const float prev_vy = active ? std::bit_cast<float>(REX_LOAD_U32(ctrl + 356u)) : 0.0f;
  const float desired_vy =
      (active && desired_vel) ? std::bit_cast<float>(REX_LOAD_U32(desired_vel + 4u)) : 0.0f;

  __imp__sub_82348480(ctx, base);

  if (!active) return;
  const float after_vy = std::bit_cast<float>(REX_LOAD_U32(ctrl + 356u));
  const bool wiped_upward = (prev_vy > 0.05f && desired_vy > 0.05f && after_vy == 0.0f);

  std::lock_guard<std::mutex> lock(g_ceiling_grace_mutex);
  CeilingGraceEntry* match = nullptr;
  CeilingGraceEntry* free_slot = nullptr;
  CeilingGraceEntry* oldest = &g_ceiling_grace[0];
  for (auto& e : g_ceiling_grace) {
    if (e.ctrl == ctrl) {
      match = &e;
      break;
    }
    if (e.ctrl == 0u && !free_slot) free_slot = &e;
    if (e.stamp < oldest->stamp) oldest = &e;
  }

  if (!wiped_upward) {
    if (match) {
      match->ctrl = 0u;
      match->accum_s = 0.0f;
    }
    return;
  }

  CeilingGraceEntry* slot = match ? match : (free_slot ? free_slot : oldest);
  if (slot->ctrl != ctrl) {
    slot->ctrl = ctrl;
    slot->accum_s = 0.0f;
  }
  slot->accum_s += dt;
  slot->stamp = ++g_ceiling_grace_stamp;

  if (slot->accum_s < kCeilingGraceSec) {
    REX_STORE_U32(ctrl + 356u, std::bit_cast<uint32_t>(prev_vy));
    const float post_vy = std::bit_cast<float>(REX_LOAD_U32(ctrl + 404u));
    if (post_vy < prev_vy) {
      REX_STORE_U32(ctrl + 404u, std::bit_cast<uint32_t>(prev_vy));
    }
    if (DiagHighFps()) {
      static Clock::time_point last_log{};
      const Clock::time_point now = Clock::now();
      if (now - last_log > std::chrono::milliseconds(100)) {
        last_log = now;
        REXLOG_INFO("diag_highfps: sub_82348480 deferred ceiling wipe ctrl={:08X} prev_vy={:.2f} accum_ms={:.1f}",
                    ctrl, prev_vy, slot->accum_s * 1000.0f);
      }
    }
  }
}

REX_HOOK_RAW(sub_822489D8) {
  const uint32_t ctrl = ctx.r3.u32;
  const float dt = float(ctx.f1.f64);
  if (base && Fix(7) && ctrl && ctx.lr == 0x8224B4D8u && dt > 0.0f && dt < 1.0f / 32.0f) {
    const float inv_scale = 1.0f / (dt * 30.0f);
    const float dist_sq = std::bit_cast<float>(REX_LOAD_U32(ctrl + 312u));
    const float norm_sq = dist_sq * inv_scale * inv_scale;
    REX_STORE_U32(ctrl + 312u, std::bit_cast<uint32_t>(norm_sq));
  }
  __imp__sub_822489D8(ctx, base);
}

REX_HOOK_RAW(sub_825984E8) {
  const float dt = float(ctx.f1.f64);
  if (Fix(7) && dt > 0.0f && dt < 1.0f / 30.0f) {
    ctx.f1.f64 = double(1.0f / 30.0f);
  }
  __imp__sub_825984E8(ctx, base);
}

REX_HOOK_RAW(sub_825A5AF8) {
  ++t_climb_init_depth;
  __imp__sub_825A5AF8(ctx, base);
  --t_climb_init_depth;
}

REX_HOOK_RAW(sub_825A58D8) {
  ++t_climb_init_depth;
  __imp__sub_825A58D8(ctx, base);
  --t_climb_init_depth;
}

REX_HOOK_RAW(sub_825A53B8) {
  const uint32_t ctrl = ctx.r3.u32;
  const bool hold = base && Fix(7) && !ClimbTick30Hz() && t_climb_init_depth == 0u && ctrl != 0u;
  const uint8_t prev_3154 = hold ? REX_LOAD_U8(ctrl + 3154u) : 0u;
  const bool hold_step = hold && prev_3154 > 0u;
  uint32_t saved_delta[4]{};
  if (hold_step) {
    for (uint32_t i = 0; i < 4u; ++i) {
      saved_delta[i] = REX_LOAD_U32(ctrl + 2416u + i * 4u);
      REX_STORE_U32(ctrl + 2416u + i * 4u, 0u);
    }
  }
  __imp__sub_825A53B8(ctx, base);
  if (hold_step) {
    for (uint32_t i = 0; i < 4u; ++i) {
      REX_STORE_U32(ctrl + 2416u + i * 4u, saved_delta[i]);
    }
    if (REX_LOAD_U8(ctrl + 3154u) == uint8_t(prev_3154 - 1u)) {
      REX_STORE_U8(ctrl + 3154u, prev_3154);
    }
  }
}

REX_HOOK_RAW(sub_825A5B88) {
  const uint32_t ctrl = ctx.r3.u32;
  const bool hold = base && Fix(7) && !ClimbTick30Hz() && ctrl != 0u;
  const uint8_t prev_3149 = hold ? REX_LOAD_U8(ctrl + 3149u) : 0u;
  const uint8_t prev_3150 = hold ? REX_LOAD_U8(ctrl + 3150u) : 0u;
  __imp__sub_825A5B88(ctx, base);
  if (hold) {
    const uint32_t actor_obj = REX_LOAD_U32(ctrl + 16u);
    const uint32_t inner = actor_obj ? REX_LOAD_U32(actor_obj + 304u) : 0u;
    const uint32_t action = inner ? REX_LOAD_U32(inner + 5356u) : 0u;
    if (action != 39u && action != 41u) {
      if (prev_3149 > 0u && REX_LOAD_U8(ctrl + 3149u) == uint8_t(prev_3149 - 1u)) {
        REX_STORE_U8(ctrl + 3149u, prev_3149);
      }
      if (prev_3150 > 0u && REX_LOAD_U8(ctrl + 3150u) == uint8_t(prev_3150 - 1u)) {
        REX_STORE_U8(ctrl + 3150u, prev_3150);
      }
    }
  }
}

REX_HOOK_RAW(sub_825A4BA8) {
  const uint32_t ctrl = ctx.r3.u32;
  const bool hold = base && Fix(7) && !ClimbTick30Hz() && ctrl != 0u;
  const uint8_t prev_3148 = hold ? REX_LOAD_U8(ctrl + 3148u) : 0u;
  __imp__sub_825A4BA8(ctx, base);
  if (hold && prev_3148 < 3u && REX_LOAD_U8(ctrl + 3148u) == uint8_t(prev_3148 + 1u)) {
    REX_STORE_U8(ctrl + 3148u, prev_3148);
  }
}

REX_HOOK_RAW(sub_825A5DD8) {
  const uint32_t ctrl = ctx.r3.u32;
  const bool hold = base && Fix(7) && !ClimbTick30Hz() && ctrl != 0u;
  const uint8_t prev_3155 = hold ? REX_LOAD_U8(ctrl + 3155u) : 0u;
  __imp__sub_825A5DD8(ctx, base);
  if (hold && prev_3155 < 255u && REX_LOAD_U8(ctrl + 3155u) == uint8_t(prev_3155 + 1u)) {
    REX_STORE_U8(ctrl + 3155u, prev_3155);
  }
}
