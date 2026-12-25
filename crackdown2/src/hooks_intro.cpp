// crackdown2 - skip the boot logos (--skip_intro_videos, on by default)
//
// Guest 0x828AB9F0 is the boot-screen state machine, run once per frame (generated .45.cpp). Its state is the
// u32 at this+324: 0 (save notice) -> plays "Ruffian.usm" (0x82163988, from UI\splash.pack) and goes to 1; 1 -> shows the
// legal text (textLine1/textLine2.text) for 4500 ms and goes to 2; 2 -> plays "TitleFadeUp.usm" (0x821639B4)
// and goes to 3; 3 -> title. Each state moves on early when sub_828B60C8 returns nonzero; that function scans
// the four pads' button bits ("press a button to skip"), otherwise it waits for the movie object to report 7
// (finished) through the object at [0x828016FC] (lis -31872, lwz 5884; vtable slot +12).
//
// So while 0x828AB9F0 runs, sub_828B60C8 reports a press: each frame skips one boot screen, the same as a
// player tapping A. sub_828B60C8 has 5 other callers; outside the state machine it is unchanged.

#include "generated/default/crackdown2_init.h"

#include <chrono>

#include <rex/ppc/hook.h>
#include <rexglue_guide/guide.h>

#include "cd2_log.h"
#include "cd2_settings.h"
#include "host_tuning.h"
#include "kbm_input.h"

namespace {
thread_local bool g_in_boot_screens = false;
uint32_t g_last_state = ~0u;
int g_state_frames = 0;
}  // namespace

REX_HOOK_RAW(sub_828AB9F0) {
  // State 0 is the save-notice screen (SaveWarning.gfx), which also waits for the byte at 0x82801667 (lis
  // -31872, lbz 5735) before it looks at the pads; forcing a skip there left the game stuck on the notice.
  // A state is skipped only after it has run for kSettleFrames frames, like a player pressing A once it shows
  // (a precaution; the stall seen in testing came from state 2, below).
  constexpr int kSettleFrames = 15;
  const uint32_t state = REX_LOAD_U32(ctx.r3.u32 + 324);
  if (state != g_last_state) {
    REXLOG_INFO("boot screens: state {} -> {}", g_last_state, state);
    g_last_state = state;
    g_state_frames = 0;
  }
  ++g_state_frames;
  const bool skip = crackdown2::GetSettings().skip_intro_videos.Get() && g_state_frames > kSettleFrames;
  // State 2 (legal text) treats a press as "wait for release" and only moves on once the time since its start
  // (u32 ms at this+328, from sub_82954E48) reaches 4500, so there the start time is moved back instead.
  if (skip && state == 2 && g_state_frames == kSettleFrames + 1) {
    REX_STORE_U32(ctx.r3.u32 + 328, REX_LOAD_U32(ctx.r3.u32 + 328) - 4500);
  }
  g_in_boot_screens = skip && (state == 1 || state == 3);
  __imp__sub_828AB9F0(ctx, base);
  g_in_boot_screens = false;
}

REX_HOOK_RAW(sub_828B60C8) {
  if (g_in_boot_screens) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_828B60C8(ctx, base);
}

// Screen 13 (New-Character Agent Setup) plays Game\Local\en-US\Video\Intro.usm when starting a new game,
// and its update (sub_8289AB60) normally waits only for [0x838016FC]->vtable+12() == 7 without polling input.
// Allow skipping Intro.usm cleanly via pressing Space twice within 1 second OR pressing controller A (0x1000).
REX_HOOK_RAW(sub_8289AB60) {
  const uint32_t screen13 = ctx.r3.u32;
  uint32_t holder = 0u;
  if (base && screen13) {
    const uint32_t vec_beg = REX_LOAD_U32(screen13 + 64u);
    const uint32_t vec_end = REX_LOAD_U32(screen13 + 68u);
    if (vec_beg && vec_end >= vec_beg && ((vec_end - vec_beg) & 0xFFFFFFFCu) > 4u) {
      const uint32_t slot1 = REX_LOAD_U32(vec_beg + 4u);
      holder = slot1 ? REX_LOAD_U32(slot1 + 4u) : 0u;
    }
  }

  const bool intro_playing =
      base && screen13 && holder != 0u && REX_LOAD_U8(holder + 272u) != 0u &&
      REX_LOAD_U8(screen13 + 783u) == 0u && REX_LOAD_U32(0x838016FCu) != 0u;

  static bool s_was_playing = false;
  static bool s_prev_space_down = false;
  static bool s_prev_pad_a_down = false;
  static int64_t s_first_space_ms = 0;

  if (!intro_playing) {
    s_was_playing = false;
    s_prev_space_down = false;
    s_prev_pad_a_down = false;
    s_first_space_ms = 0;
    __imp__sub_8289AB60(ctx, base);
    return;
  }

  const bool guide_open = rexglue_guide::IsOpen();
  const bool space_down = !guide_open && crackdown2::KbmInput::Instance().IsHostSpaceDown();
  const bool pad_a_down = !guide_open && (crackdown2::GetAnyRawPadButtons() & 0x1000u) != 0u;
  const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now().time_since_epoch())
                             .count();

  if (!s_was_playing) {
    // Capture initial button state on frame 1 so confirming New Game never triggers an instant skip.
    s_was_playing = true;
    s_prev_space_down = space_down;
    s_prev_pad_a_down = pad_a_down;
    s_first_space_ms = 0;
    __imp__sub_8289AB60(ctx, base);
    return;
  }

  bool trigger_skip = false;
  if (pad_a_down && !s_prev_pad_a_down) {
    trigger_skip = true;
  } else if (space_down && !s_prev_space_down) {
    if (s_first_space_ms != 0 && (now_ms - s_first_space_ms) <= 1000) {
      trigger_skip = true;
    } else {
      s_first_space_ms = now_ms;
    }
  }
  s_prev_space_down = space_down;
  s_prev_pad_a_down = pad_a_down;

  if (!trigger_skip) {
    __imp__sub_8289AB60(ctx, base);
    return;
  }

  REXLOG_INFO("intro skip: skipping Screen 13 Intro.usm via {} (screen={:08X})",
              pad_a_down ? "controller A" : "double-Space", screen13);
  s_first_space_ms = 0;
  const uint64_t saved_lr = ctx.lr;

  const uint32_t w412 = REX_LOAD_U32(screen13 + 412u);
  if (w412 != 0u && w412 != 28u) {
    ctx.r3.u64 = screen13;
    ctx.lr = 0x8289AB94u;
    sub_8289C620(ctx, base);
  }

  // Clear MovieSubtitle.gfx captions cleanly before stopping playback.
  if (const uint32_t sub_mgr = REX_LOAD_U32(0x838016B8u)) {
    ctx.r3.u64 = sub_mgr;
    ctx.r4.u64 = 0x8212ED48u;
    ctx.lr = 0x8289AAF8u;
    sub_828B2460(ctx, base);
  }

  // Mirror Screen 13 completion sequence in sub_8289AB60 (174.cpp:15780-15825).
  REX_STORE_U8(screen13 + 783u, 1u);
  if (const uint32_t movie = REX_LOAD_U32(0x838016FCu)) {
    const uint32_t vt = REX_LOAD_U32(movie);
    const uint32_t fn96 = vt ? REX_LOAD_U32(vt + 96u) : 0u;
    if (fn96) {
      ctx.r3.u64 = movie;
      ctx.ctr.u64 = fn96;
      ctx.lr = 0x8289AC14u;
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      const uint32_t obj = ctx.r3.u32;
      if (obj) {
        const uint32_t ovt = REX_LOAD_U32(obj);
        const uint32_t fn12 = ovt ? REX_LOAD_U32(ovt + 12u) : 0u;
        if (fn12) {
          ctx.r3.u64 = obj;
          ctx.ctr.u64 = fn12;
          ctx.lr = 0x8289AC24u;
          REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
        }
      }
    }
  }
  REX_STORE_U8(screen13 + 26u, 1u);
  ctx.lr = 0x8289AC2Cu;
  sub_82C684E8(ctx, base);
  ctx.r3.u64 = 0u;
  ctx.r4.u64 = 1u;
  ctx.lr = 0x8289AC38u;
  sub_82767CA0(ctx, base);
  if (REX_LOAD_U8(screen13 + 780u) != 0u) {
    ctx.r3.u64 = REX_LOAD_U32(0x837C2FB0u + 64u);
    ctx.lr = 0x8289AC54u;
    sub_828BA680(ctx, base);
  } else {
    ctx.r3.u64 = REX_LOAD_U32(0x837C2FB0u + 60u);
    ctx.lr = 0x8289AC60u;
    sub_828B81A8(ctx, base);
  }
  ctx.lr = saved_lr;
}
