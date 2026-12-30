// crackdown2 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::app::TitleApp.

#pragma once

#include <cstdint>
#include <fstream>
#include <memory>
#include <string>

#include <rex/app/title_app.h>
#include <rex/gpu/graphics_system.h>
#include <rex/hid/input_system.h>
#include <rex/kernel/title_paths.h>
#include <rex/logging/logger.h>
#include <rex/path_settings.h>
#include <rex/platform/file.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/ui_system.h>
#include <rexglue_guide/guide.h>

#include "ap/bridge.h"
#include "cd2_log.h"
#include "cd2_settings.h"
#include "custom_agent/custom_agent_p2p.h"
#include "custom_agent/custom_agent_registry.h"
#include "host_tuning.h"
#include "kbm_input.h"
#include "mouse_menu.h"
#include "prompt_glyphs.h"
#include "renderer/d3d12_backend.h"
#include "renderer/d3d12_immediate_drawer.h"
#include "renderer/d3d_device.h"
#include "renderer/shader_cache.h"

class Crackdown2App : public rex::app::TitleApp, private rex::ui::IUIEventListener {
 public:
  Crackdown2App() : TitleApp("crackdown2", GetRecompiledModule()) {}

 protected:
  // Native D3D12 renderer: disable Xenia GPU driver completely (kNone).
  rex::AppSysRequirements GetRequirements() const override {
    return {
        .graphics_family = rex::GraphicsFamily::kNone,
        .audio = true,
        .input = true,
        .ui = true,
    };
  }

  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    if (auto r = rex::GetLogger().AddCategories(rex::log::kCD2Log); !r) return r;
    if (auto r = settings.Register(crackdown2::GetSettings()); !r) return r;
    if (auto r = rexglue_guide::Configure(settings); !r) return r;
    crackdown2::ApplyStartupDefaults(settings);
    return rex::Ok();
  }

  rex::Result<void> OnInit() override {
    auto& ui = GetUI();
    crackdown2::KbmInput::Instance().SetInputSystem(&GetInput());
    crackdown2::MouseMenu::Instance().SetInputSystem(&GetInput());
    crackdown2::PromptGlyphs::Instance().Initialize(rex::platform::GetExecutableFolder());
    overlay_renderer_ = std::make_unique<crackdown2::renderer::D3D12ImmediateDrawer>();
    event_guard_ = ui.AddEventListener(*this);

    auto& backend = crackdown2::renderer::D3D12Backend::Instance();
    backend.SetUISystem(&ui);
    backend.SetGraphicsSystem(&GetGraphics());
    backend.SetOverlayRenderer(overlay_renderer_.get());
    backend.SetCursorDrawer(overlay_renderer_.get());
    if (auto native = ui.GetNativeWindow(); native && native->type == rex::NativeWindow::Type::kWin32) {
      HWND hwnd = static_cast<HWND>(native->window);
      uint32_t w = 1280, h = 720;
      RECT rc{};
      if (hwnd && GetClientRect(hwnd, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
        w = static_cast<uint32_t>(rc.right - rc.left);
        h = static_cast<uint32_t>(rc.bottom - rc.top);
      }
      if (hwnd) {
        HINSTANCE hinst = GetModuleHandleW(nullptr);
        if (HICON icon_big = static_cast<HICON>(
                LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                           GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR))) {
          SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon_big));
        }
        if (HICON icon_sm = static_cast<HICON>(
                LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                           GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR))) {
          SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon_sm));
        }
        // Intercept WM_CLOSE (Alt+F4 and window close button) so active gameplay saves first.
        subclassed_hwnd_ = hwnd;
        orig_wndproc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&CloseInterceptWndProc)));
      }
      backend.SetPendingWindow(hwnd, w, h);
    }

    rexglue_guide::ConfigureFonts(&ui.GetFonts());
    rexglue_guide::AddCredit("Pacific City Recompiled", "Project Sunburst");
    crackdown2::custom_agent::CustomAgentRegistry::Instance().SetTextureCallbacks(
        [this](uint32_t w, uint32_t h, const uint8_t* rgba) -> ImTextureID {
          return overlay_renderer_ ? overlay_renderer_->CreateTexture(w, h, rgba)
                                   : ImTextureID_Invalid;
        },
        [this](ImTextureID tex) {
          if (overlay_renderer_) overlay_renderer_->DestroyTexture(tex);
        });
    ui.AddDialog(crackdown2::custom_agent::CustomAgentRegistry::Instance().CreateAgentSetupDialog());
    rexglue_guide::Install(ui, {
        .title_name = "Crackdown 2",
        .data_dir = REX_PATHS().user_root.Get() / "guide",
        .on_quit = [this] { RequestShutdown(); },
        .create_texture = [this](uint32_t w, uint32_t h, const uint8_t* rgba) -> ImTextureID {
          return overlay_renderer_ ? overlay_renderer_->CreateTexture(w, h, rgba)
                                   : ImTextureID_Invalid;
        },
        .destroy_texture = [this](ImTextureID tex) {
          if (overlay_renderer_) overlay_renderer_->DestroyTexture(tex);
        },
        .player_for_controller = [](int controller) {
          return crackdown2::GetSettings().input_all_pads_user0.Get() ? 0 : controller;
        },
        .build = "v0.4.0-pre2",
    });
    return rex::Ok();
  }

  // Right before the guest starts: wire guest memory bases, shader cache, and precompile prompt.
  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    crackdown2::DumpGuestImage(title);
    const auto user_root = REX_PATHS().user_root.Get();
    const auto game_root = title.GetTitlePaths().game_root.Get();

    // Sync DLC stored in <exe_dir>/dlc/ (or <game_root>/../dlc/, e.g. delugepack, preorderarmor,
    // toyboxpack) into the SDK's ContentManager path under user_root so every profile mounts them.
    {
      std::filesystem::path dlc_src;
      const auto exe_dlc = rex::platform::GetExecutableFolder() / "dlc";
      {
        std::error_code ec;
        if (std::filesystem::is_directory(exe_dlc, ec)) {
          dlc_src = exe_dlc;
        }
      }
      if (dlc_src.empty() && !game_root.empty()) {
        auto gr = game_root.lexically_normal();
        if (gr.filename().empty()) gr = gr.parent_path();
        const auto gr_dlc = gr.parent_path() / "dlc";
        std::error_code ec;
        if (std::filesystem::is_directory(gr_dlc, ec)) {
          dlc_src = gr_dlc;
        }
      }
      if (!dlc_src.empty() && !user_root.empty()) {
        std::error_code mk_ec;
        const auto dst_packs = user_root / "0000000000000000" / "4D5308BC" / "00000002";
        const auto dst_headers = user_root / "0000000000000000" / "4D5308BC" / "Headers" / "00000002";
        std::filesystem::create_directories(dst_packs, mk_ec);
        std::filesystem::create_directories(dst_headers, mk_ec);
        auto sync_file = [](const std::filesystem::path& src, const std::filesystem::path& dst) {
          std::error_code fec;
          const auto src_sz = std::filesystem::file_size(src, fec);
          if (fec) return;
          const auto src_tm = std::filesystem::last_write_time(src, fec);
          if (fec) return;
          if (std::filesystem::is_regular_file(dst, fec) && !fec) {
            std::error_code cmp_ec;
            const auto dst_sz = std::filesystem::file_size(dst, cmp_ec);
            const auto dst_tm = std::filesystem::last_write_time(dst, cmp_ec);
            if (!cmp_ec && dst_sz == src_sz && dst_tm == src_tm) return;
          }
          fec.clear();
          std::filesystem::create_directories(dst.parent_path(), fec);
          fec.clear();
          std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, fec);
          if (!fec) std::filesystem::last_write_time(dst, src_tm, fec);
        };
        // Register DLC in-place via SDK *.package.toml manifests instead of copying hundreds of
        // MB into user_root (which bloated RecompLauncher cloud saves and duplicated disk usage).
        auto escape_toml = [](const std::filesystem::path& p) {
          const auto u8 = p.lexically_normal().generic_u8string();
          std::string out;
          out.reserve(u8.size() + 8);
          for (char8_t ch : u8) {
            const char c = static_cast<char>(ch);
            if (c == '\\' || c == '"') out.push_back('\\');
            out.push_back(c);
          }
          return out;
        };
        auto write_if_changed = [](const std::filesystem::path& dst, const std::string& content) {
          std::error_code ec;
          if (std::filesystem::is_regular_file(dst, ec) && !ec) {
            std::ifstream in(dst, std::ios::binary);
            if (in) {
              std::string existing((std::istreambuf_iterator<char>(in)),
                                   std::istreambuf_iterator<char>());
              if (existing == content) return;
            }
          }
          std::filesystem::create_directories(dst.parent_path(), ec);
          std::ofstream out(dst, std::ios::binary | std::ios::trunc);
          if (out) out.write(content.data(), static_cast<std::streamsize>(content.size()));
        };
        auto read_license_mask = [](const std::filesystem::path& hdr) -> uint32_t {
          std::error_code ec;
          if (!std::filesystem::is_regular_file(hdr, ec) || ec) return 0;
          if (std::filesystem::file_size(hdr, ec) < 0x148 + 4 || ec) return 0;
          std::ifstream in(hdr, std::ios::binary);
          if (!in) return 0;
          in.seekg(0x148);
          uint8_t b[4]{};
          if (!in.read(reinterpret_cast<char*>(b), 4)) return 0;
          return static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8) |
                 (static_cast<uint32_t>(b[2]) << 16) | (static_cast<uint32_t>(b[3]) << 24);
        };
        uint32_t registered_packs = 0;
        std::error_code dir_ec;
        for (const auto& entry : std::filesystem::directory_iterator(dlc_src, dir_ec)) {
          std::error_code e_ec;
          if (!entry.is_directory(e_ec)) continue;
          const auto name = entry.path().filename().string();
          if (name.starts_with(".install-") || name.starts_with(".dlc-zip-")) continue;
          const auto dst_pack = dst_packs / entry.path().filename();
          std::error_code eq_ec;
          const bool same_dir = std::filesystem::exists(dst_pack, eq_ec) && !eq_ec &&
                                std::filesystem::equivalent(entry.path(), dst_pack, eq_ec) &&
                                !eq_ec;
          if (!same_dir) {
            std::error_code p_ec;
            std::filesystem::create_directories(dst_pack, p_ec);
            // Remove payload files copied by older builds now that the SDK mounts dlc_src in-place.
            for (const auto& old_entry : std::filesystem::directory_iterator(dst_pack, p_ec)) {
              std::error_code rm_ec;
              std::filesystem::remove_all(old_entry.path(), rm_ec);
            }
          }
          const auto src_hdr = dlc_src / (name + ".header");
          std::error_code h_ec;
          uint32_t license_mask = 0;
          if (std::filesystem::is_regular_file(src_hdr, h_ec)) {
            sync_file(src_hdr, dst_headers / (name + ".header"));
            license_mask = read_license_mask(src_hdr);
          }
          std::string manifest =
              "title_id = 1297287356\n"
              "content_type = 2\n";
          if (license_mask != 0) {
            manifest += "license_mask = " + std::to_string(license_mask) + "\n";
          }
          manifest += "source = \"" + escape_toml(entry.path()) + "\"\n";
          write_if_changed(dst_headers / (name + ".package.toml"), manifest);
          ++registered_packs;
        }
        REXLOG_INFO("Crackdown2App: registered {} DLC pack(s) in-place from '{}' -> '{}'",
                    registered_packs, dlc_src.string(), dst_packs.string());
      } else {
        REXLOG_INFO("Crackdown2App: no local dlc/ folder found (checked '{}', game_root='{}')",
                    exe_dlc.string(), game_root.string());
      }
    }

    crackdown2::ap::Initialize(user_root);

    const auto cache_root = REX_PATHS().cache_root.Get();
    const bool separate_cache = !cache_root.empty() && cache_root != (user_root / "cache");
    crackdown2::renderer::ShaderCache::Instance().Initialize(separate_cache ? cache_root : user_root);
    crackdown2::renderer::NativeD3DDevice::Instance().LoadGraphicsSettings(user_root);
    crackdown2::KbmInput::Instance().LoadSettings(user_root);
    crackdown2::custom_agent::CustomAgentRegistry::Instance().Initialize(
        user_root, rex::platform::GetExecutableFolder());

    uint8_t* vbase = title.GetMembase().GetBase();
    if (vbase) {
      crackdown2::renderer::NativeD3DDevice::Instance().SetGuestMemoryBase(vbase);
      crackdown2::renderer::NativeD3DDevice::Instance().SetPhysicalMemoryBase(
          vbase + 0x100000000ull);
    }

    void* hwnd = nullptr;
    if (auto native = GetUI().GetNativeWindow();
        native && native->type == rex::NativeWindow::Type::kWin32) {
      hwnd = native->window;
    }
    crackdown2::renderer::ShaderCache::Instance().RunStartupPrecompilePrompt(
        hwnd, game_root, user_root, vbase ? (vbase + 0x82000000u) : nullptr, 0x01B60000u);
    return rex::Ok();
  }

  void OnStop() override {
    crackdown2::custom_agent::CustomAgentP2P::Instance().Shutdown();
    crackdown2::PromptGlyphs::Instance().Shutdown();
    crackdown2::MouseMenu::Instance().Shutdown();
    crackdown2::KbmInput::Instance().Shutdown();
    crackdown2::renderer::D3D12Backend::Instance().SetWindowClosing();
    crackdown2::renderer::NativeD3DDevice::Instance().LogStats("shutdown");
    // Stop the D3D12 replay worker BEFORE TitleApp::OnStop() unloads/unmaps guest memory
    // so the worker cannot fault in EnsureTextureUploaded / XXH3 while reading guest textures.
    crackdown2::renderer::D3D12Backend::Instance().BeginShutdown();
    crackdown2::FlushFrameLog();
    crackdown2::ap::Shutdown();
    TitleApp::OnStop();
  }

  void OnShutdown() override {
    if (subclassed_hwnd_ && orig_wndproc_ && IsWindow(subclassed_hwnd_)) {
      SetWindowLongPtrW(subclassed_hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(orig_wndproc_));
    }
    subclassed_hwnd_ = nullptr;
    orig_wndproc_ = nullptr;
    rexglue_guide::Shutdown();
    crackdown2::custom_agent::CustomAgentRegistry::Instance().Shutdown();
    event_guard_.Reset();
    auto& backend = crackdown2::renderer::D3D12Backend::Instance();
    backend.SetCursorDrawer(nullptr);
    backend.SetOverlayRenderer(nullptr);
    backend.SetUISystem(nullptr);
    backend.SetGraphicsSystem(nullptr);
    overlay_renderer_.reset();
    // Tear down GPU resources, DLAA/NGX, shader compiler, and DXGI exclusive fullscreen cleanly
    // while HWND and COM are still valid (after TitleApp::OnStop() stopped all guest threads),
    // rather than inside atexit static destructors after window destruction.
    crackdown2::renderer::NativeD3DDevice::Instance().Shutdown();
    crackdown2::renderer::ShaderCache::Instance().Shutdown();
    backend.Shutdown();
    TitleApp::OnShutdown();
  }

 private:
  void OnInputEvent(rex::InputEvent& /*event*/) override {}

  void OnUIEvent(const rex::ui::UIEvent& event) override {
    switch (event.GetType()) {
      case rex::ui::UIEvent::Type::kResize: {
        if (auto native = GetUI().GetNativeWindow();
            native && native->type == rex::NativeWindow::Type::kWin32 && native->window) {
          RECT rc{};
          if (GetClientRect(static_cast<HWND>(native->window), &rc) &&
              rc.right > rc.left && rc.bottom > rc.top) {
            crackdown2::renderer::D3D12Backend::Instance().RequestResize(
                static_cast<uint32_t>(rc.right - rc.left),
                static_cast<uint32_t>(rc.bottom - rc.top));
          }
        }
        break;
      }
      case rex::ui::UIEvent::Type::kFocus: {
        if (GetUI().IsFocused()) {
          crackdown2::renderer::D3D12Backend::Instance().OnWindowFocusGained();
        }
        break;
      }
      case rex::ui::UIEvent::Type::kClose:
      case rex::ui::UIEvent::Type::kClosing: {
        crackdown2::renderer::D3D12Backend::Instance().SetWindowClosing();
        break;
      }
      default:
        break;
    }
  }

  static inline WNDPROC orig_wndproc_ = nullptr;
  HWND subclassed_hwnd_ = nullptr;

  static LRESULT CALLBACK CloseInterceptWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_CLOSE && crackdown2::TryDeferCloseForSave()) {
      return 0;
    }
    return orig_wndproc_ ? CallWindowProcW(orig_wndproc_, hwnd, msg, wp, lp)
                         : DefWindowProcW(hwnd, msg, wp, lp);
  }

  std::unique_ptr<crackdown2::renderer::D3D12ImmediateDrawer> overlay_renderer_;
  rex::ScopeGuard event_guard_;
};
