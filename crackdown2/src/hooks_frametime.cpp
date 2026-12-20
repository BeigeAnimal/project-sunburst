// crackdown2 - guest frame timing: --frame_log=<csv> and the F3 overlay's frame rate
//
// Guest 0x82385DA8 is the game's end-of-frame / present function: the only caller of the VdSwap import in the
// generated code (crackdown2_recomp.222.cpp), and the frame the loader stalls sat in (docs/re-notes.md "Load
// time"). Each call is one guest frame, so frame time = host time between calls. Same output format as
// Crackdown 1 (frame_time_us per row), so its tools/frametimes.py reads it.

#include "generated/default/crackdown2_init.h"
#include "ap/bridge.h"  // ProbeFrame

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#include <rex/ppc/hook.h>

#include "cd2_settings.h"
#include "host_tuning.h"

namespace {
using Clock = std::chrono::steady_clock;
std::mutex g_log_mutex;
std::FILE* g_log = nullptr;
std::atomic<uint64_t> g_frames{0};
std::atomic<double> g_fps{0.0};
std::atomic<int32_t> g_live_fps_cap{-1};  // >= 0 overrides --fps_cap live (0 = uncapped)

#if defined(_WIN32)
void EnsureHighResTimer() {
  static const bool init = [] {
    if (HMODULE winmm = LoadLibraryA("winmm.dll")) {
      using TimeBeginPeriodFn = UINT(WINAPI*)(UINT);
      if (auto fn = reinterpret_cast<TimeBeginPeriodFn>(GetProcAddress(winmm, "timeBeginPeriod"))) {
        fn(1);
      }
    }
    return true;
  }();
  (void)init;
}
#endif

void OnFrame() {
  static const bool opened = [] {
    const std::string path = crackdown2::GetSettings().frame_log.Get();
    if (!path.empty()) {
      std::lock_guard<std::mutex> lock(g_log_mutex);
#if defined(_WIN32)
      std::FILE* fp = nullptr;
      if (fopen_s(&fp, path.c_str(), "w") == 0) g_log = fp;
#else
      g_log = std::fopen(path.c_str(), "w");
#endif
      if (g_log) {
        std::setvbuf(g_log, nullptr, _IOFBF, 1 << 16);
        std::fputs("frame_time_us\n", g_log);
      }
    }
    return true;
  }();
  (void)opened;
  static Clock::time_point last{}, window_start{};
  static uint64_t window_frames = 0;
  const Clock::time_point now = Clock::now();
  if (g_log && last != Clock::time_point{}) {
    const long long us =
        std::chrono::duration_cast<std::chrono::microseconds>(now - last).count();
    static uint32_t rows = 0;
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_log) {
      std::fprintf(g_log, "%lld\n", us);
      if (++rows % 60 == 0) std::fflush(g_log);  // test runs end with a kill, not a window close
    }
  }
  last = now;
  g_frames.fetch_add(1, std::memory_order_relaxed);
  if (window_start == Clock::time_point{}) window_start = now;
  ++window_frames;
  const double seconds = std::chrono::duration<double>(now - window_start).count();
  if (seconds >= 0.5) {
    g_fps.store(window_frames / seconds, std::memory_order_relaxed);
    window_start = now;
    window_frames = 0;
  }
}
// --fps_cap: the game has no frame limiter of its own once vsync is off (it ran too fast, Austin 2026-10-18),
// so frames are paced here, right before the present: sleep to ~1.5 ms before the deadline, then spin. Same
// pacer as Crackdown 1's hooks_framerate.cpp PaceFrame. A frame that ran long resets the deadline (no catch-up).
void PaceFrame() {
  const int32_t live = g_live_fps_cap.load(std::memory_order_acquire);
  const int32_t cap = (live >= 0) ? live : crackdown2::GetSettings().fps_cap.Get();
  if (cap <= 0) return;
#if defined(_WIN32)
  EnsureHighResTimer();
#endif
  const Clock::duration period =
      std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / cap));
  static Clock::time_point deadline{};
  static int32_t prev_cap = 0;
  Clock::time_point now = Clock::now();
  if (cap != prev_cap || now >= deadline) {
    prev_cap = cap;
    deadline = now + period;
    return;
  }
  while (deadline - now > std::chrono::microseconds(2500)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    now = Clock::now();
  }
  while (now < deadline) {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#else
    std::this_thread::yield();
#endif
    now = Clock::now();
  }
  deadline = (now - deadline > period) ? (now + period) : (deadline + period);
}
}  // namespace

namespace crackdown2 {
void FlushFrameLog() {
  std::lock_guard<std::mutex> lock(g_log_mutex);
  if (g_log) std::fflush(g_log);
}
void SetLiveFpsCap(int32_t fps) {
  g_live_fps_cap.store(fps >= 0 ? fps : 0, std::memory_order_release);
}
int32_t GetLiveFpsCap() {
  const int32_t live = g_live_fps_cap.load(std::memory_order_acquire);
  return (live >= 0) ? live : crackdown2::GetSettings().fps_cap.Get();
}
void OnGuestFramePresent(uint8_t* base) {
  PaceFrame();
  if (base) crackdown2::ap::ProbeFrame(base);
  OnFrame();
  crackdown2::UpdateSimClock();
}
}  // namespace crackdown2
