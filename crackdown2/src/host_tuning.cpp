// crackdown2 - host-side defaults the SDK leaves off
//
// vsync=false + fps_cap=60 + sim_game_clock=true: the game steps its simulation a fixed 1/30 s per
// frame by default; hooks_framerate.cpp drives the clock from measured frame time while
// hooks_frametime.cpp paces frames cleanly.

#include "host_tuning.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include <rex/kernel/title_runtime.h>
#include <rex/platform/file.h>
#include <rex/ppc/image.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

#include "cd2_log.h"
#include "cd2_settings.h"

namespace crackdown2 {

void ApplyStartupDefaults(rex::SettingsRegistry& settings) {
  const std::filesystem::path exe_dir = rex::platform::GetExecutableFolder();
  std::error_code ec;

  // Game & runtime defaults at kTitle layer (user config file / env / CLI always win).
  (void)settings.SetText(rex::SettingLayer::kTitle, "graphics.vsync", "false");
  // Disable the 480 MiB title memory cap introduced in SDK v0.14.0 (Crackdown 2 reserves large
  // virtual + physical pools at boot; 0 = uncapped, matching v0.10.0 behavior).
  (void)settings.SetText(rex::SettingLayer::kTitle, "runtime.title_memory_mb", "0");
  if (GetSettings().input_all_pads_user0.Get()) {
    (void)settings.SetText(rex::SettingLayer::kTitle, "hid.shared_pads", "true");
  }

  // RecompLauncher integration: when RECOMPLAUNCHER_DATA is set, keep all writable data
  // (saves, settings, caches, logs) inside {data} so backups, cloud saves, and uninstall work.
  // RECOMPLAUNCHER_DATA wins over portable.txt and Documents/crackdown2.
  std::string rl_data;
#if defined(_WIN32)
  {
    char* raw = nullptr;
    size_t len = 0;
    if (_dupenv_s(&raw, &len, "RECOMPLAUNCHER_DATA") == 0 && raw) {
      std::unique_ptr<char, decltype(&std::free)> guard(raw, &std::free);
      rl_data.assign(raw);
    }
  }
#else
  if (const char* raw = std::getenv("RECOMPLAUNCHER_DATA"); raw && *raw) {
    rl_data.assign(raw);
  }
#endif
  if (!rl_data.empty()) {
    const std::filesystem::path data_dir(rl_data);
    const auto user_dir = data_dir / "user";
    const auto cache_dir = data_dir / "cache";
    const auto log_dir = data_dir / "logs";
    std::filesystem::create_directories(user_dir, ec);
    std::filesystem::create_directories(cache_dir, ec);
    std::filesystem::create_directories(log_dir, ec);
    (void)settings.SetText(rex::SettingLayer::kTitle, "app.user_root", user_dir.string());
    (void)settings.SetText(rex::SettingLayer::kTitle, "app.cache_root", cache_dir.string());
    (void)settings.SetText(rex::SettingLayer::kTitle, "app.log_root", log_dir.string());
  } else if (std::filesystem::is_regular_file(exe_dir / "portable.txt", ec)) {
    const auto user_dir = exe_dir / "userdata";
    const auto cache_dir = user_dir / "cache";
    (void)settings.SetText(rex::SettingLayer::kTitle, "app.user_root", user_dir.string());
    (void)settings.SetText(rex::SettingLayer::kTitle, "app.cache_root", cache_dir.string());
  } else {
    const auto docs_user_dir = rex::platform::GetUserFolder() / "crackdown2";
    if (std::filesystem::is_directory(docs_user_dir, ec)) {
      const auto cache_dir = docs_user_dir / "cache";
      (void)settings.SetText(rex::SettingLayer::kTitle, "app.user_root", docs_user_dir.string());
      (void)settings.SetText(rex::SettingLayer::kTitle, "app.cache_root", cache_dir.string());
    }
  }

  // Auto-discover game/ next to the exe or in a parent folder (e.g. crackdown2/out/build/<preset>/).
  std::filesystem::path discovered_game_root;
  std::filesystem::path dir = exe_dir;
  for (int depth = 0; depth < 6 && !dir.empty(); ++depth, dir = dir.parent_path()) {
    if (std::filesystem::is_regular_file(dir / "game" / "default.xex", ec)) {
      discovered_game_root = dir / "game";
      (void)settings.SetText(rex::SettingLayer::kTitle, "title.game_root",
                             discovered_game_root.string());
      REXLOG_INFO("crackdown2 default: title.game_root={}", discovered_game_root.string());
      break;
    }
  }

  // Auto-discover title update tree (update:\Version.txt / default.xexp).
  const std::filesystem::path tu_candidates[3] = {
      discovered_game_root.empty() ? std::filesystem::path()
                                   : (discovered_game_root.parent_path() / "tu"),
      discovered_game_root.empty() ? std::filesystem::path() : (discovered_game_root / "TU"),
      exe_dir / "tu",
  };
  for (const std::filesystem::path& tu : tu_candidates) {
    if (tu.empty()) continue;
    if (std::filesystem::is_regular_file(tu / "Version.txt", ec) ||
        std::filesystem::is_regular_file(tu / "default.xexp", ec)) {
      (void)settings.SetText(rex::SettingLayer::kTitle, "title.update_root", tu.string());
      REXLOG_INFO("crackdown2 default: title.update_root={}", tu.string());
      break;
    }
  }
}

void DumpGuestImage(rex::kernel::TitleRuntime& runtime) {
  const std::string path = GetSettings().dump_image.Get();
  if (path.empty()) return;
  auto membase = runtime.GetMembase();
  if (!membase.GetBase()) {
    REXLOG_WARN("dump_image: no guest membase");
    return;
  }
  constexpr uint32_t kBase = 0x82000000u;
  constexpr uint32_t kSize = 0x01B60000u;
  const void* src = membase.TranslateVirtual(kBase);
  if (!src) {
    REXLOG_WARN("dump_image: failed to translate guest base {:08X}", kBase);
    return;
  }
  std::ofstream out(path, std::ios::binary);
  if (!out.is_open()) {
    REXLOG_WARN("dump_image: failed to open '{}'", path);
    return;
  }
  out.write(reinterpret_cast<const char*>(src), kSize);
  REXLOG_INFO("dump_image: {:08X}..{:08X} ({} bytes) -> {}", kBase, kBase + kSize, kSize, path);
}

}  // namespace crackdown2
