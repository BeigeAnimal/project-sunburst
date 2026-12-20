#pragma once

#include <string>

#include <rex/setting.h>
#include <rex/types.h>

namespace crackdown2 {

class Settings final : public rex::SettingOwner {
 public:
  Settings() : rex::SettingOwner("crackdown2") {}

  // Input & startup
  REX_SETTING(bool, input_all_pads_user0, true,
              "Route every controller to player 1 (user 0)");
  REX_SETTING(std::string, dump_image, "",
              "Write the loaded guest image to this file at startup");
  REX_SETTING(bool, skip_intro_videos, true,
              "Skip startup logo/intro videos");

  // Frame timing & simulation clock
  REX_SETTING(rex::i32, fps_cap, 60,
              "Host frame limiter at the end of each guest frame (0 = off)",
              rex::Range{0, 1000});
  REX_SETTING(std::string, frame_log, "",
              "Write one row per guest frame (frame_time_us) to this CSV");
  REX_SETTING(bool, sim_game_clock, true,
              "Drive the simulation step from measured frame time instead of fixed 1/30s");
  REX_SETTING(rex::i32, sim_game_clock_sites, 0xFFFF,
              "Bitmask of per-frame dt call sites patched by sim_game_clock");
  REX_SETTING(rex::i32, sim_frame_fixes, 0xFF,
              "Bitmask of high-FPS simulation fixes");
  REX_SETTING(bool, diag_sim_sites, false,
              "Diagnostic logging for simulation clock sites");

  // Auto-input test harness
  REX_SETTING(std::string, auto_input, "",
              "Test only: scripted controller input sequence");
  REX_SETTING(rex::f64, auto_input_delay_s, 25.0,
              "Test only: seconds before --crackdown2.auto_input starts");
  REX_SETTING(rex::i32, auto_input_gap_ms, 2700,
              "Test only: neutral time after each --crackdown2.auto_input token");
  REX_SETTING(rex::i32, auto_input_user, 0,
              "Test only: guest user index --crackdown2.auto_input plays on");

  // Archipelago
  REX_SETTING(std::string, ap_server, "",
              "Archipelago server address (host:port)");
  REX_SETTING(std::string, ap_slot, "",
              "Archipelago slot (player) name");
  REX_SETTING(std::string, ap_password, "",
              "Archipelago room password");
  REX_SETTING(bool, ap_dev_bind_load, false,
              "Developer: bind an existing native save to the Archipelago room");

  // Archipelago probes & dev tools
  REX_SETTING(bool, ap_probe, false,
              "Log Archipelago probe diagnostics");
  REX_SETTING(std::string, ap_probe_dump, "",
              "Dump probed registry/race/campaign data to this path");
  REX_SETTING(rex::i32, ap_dev_teleport_orb, -1,
              "Test tool: teleport agent to orb ordinal");
  REX_SETTING(rex::f64, ap_dev_teleport_delay_s, 8.0,
              "Test tool: delay before teleporting");
  REX_SETTING(std::string, ap_dev_sweep, "",
              "Test tool: pickups or jump (see ap_probe.cpp)");
  REX_SETTING(std::string, ap_dev_sweep_out, "",
              "Test tool: CSV for --crackdown2.ap_dev_sweep");
  REX_SETTING(rex::i32, ap_dev_sweep_from, 0,
              "Test tool: first registry ordinal for --crackdown2.ap_dev_sweep");
  REX_SETTING(rex::i32, ap_dev_sweep_to, 9999,
              "Test tool: last registry ordinal for --crackdown2.ap_dev_sweep");
  REX_SETTING(std::string, ap_dev_sweep_skip, "",
              "Test tool: comma-separated CSVs of ordinals to skip");
  REX_SETTING(bool, ap_dev_sweep_ring, false,
              "Test tool: --crackdown2.ap_dev_sweep=pickups also drops around orbs");
  REX_SETTING(rex::i32, ap_dev_complete_race, -1,
              "Test tool: mark race ordinal complete");
};

inline Settings& GetSettings() {
  static Settings instance;
  return instance;
}

}  // namespace crackdown2
