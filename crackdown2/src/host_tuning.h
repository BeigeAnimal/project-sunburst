// crackdown2 - host-side defaults the SDK leaves off
#pragma once

#include <cstdint>

struct PPCContext;

namespace rex {
class SettingsRegistry;
namespace kernel {
class TitleRuntime;
}
}  // namespace rex

namespace crackdown2 {
// Sets SDK defaults (portable mode, game/update folder discovery, shared_pads, vsync) at kTitle layer.
void ApplyStartupDefaults(rex::SettingsRegistry& settings);
// --crackdown2.dump_image: writes the loaded guest image to a file.
void DumpGuestImage(rex::kernel::TitleRuntime& runtime);
// --crackdown2.frame_log flushing (hooks_frametime.cpp).
void FlushFrameLog();
void OnGuestFramePresent(uint8_t* base);
// Live FPS / refresh-rate cap override (0 = defer to --crackdown2.fps_cap).
void SetLiveFpsCap(int32_t fps);
int32_t GetLiveFpsCap();
// --crackdown2.sim_game_clock: measures this frame (hooks_framerate.cpp); called from the per-frame hook.
void UpdateSimClock();
bool IsSimGameClockEnabled();
float GetSimStepScale();
// Polls in-flight guest XContent save tasks and triggers clean App::RequestShutdown once flushed.
void TickPendingCleanShutdown(PPCContext& ctx, uint8_t* base);
// Requests saving active guest state before exiting (returns true if WM_CLOSE was deferred).
bool TryDeferCloseForSave();
// Tracks raw physical controller button masks (before KB&M merge) across pads 0..3.
void NotifyRawPadButtons(uint32_t user, uint16_t btns);
uint16_t GetAnyRawPadButtons();
}  // namespace crackdown2
