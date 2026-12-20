// crackdown2 - host-side defaults the SDK leaves off
#pragma once

#include <cstdint>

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
}  // namespace crackdown2
