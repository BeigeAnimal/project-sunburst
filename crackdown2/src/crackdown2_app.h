// crackdown2 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/cvar.h>
#include <rex/rex_app.h>
#include <rexglue_guide/guide.h>
#include <rex/runtime.h>
#include <rex/system/xmemory.h>
#include <rex/ui/window.h>

#include "host_tuning.h"
#include "ap/bridge.h"
#include "renderer/d3d12_backend.h"
#include "renderer/d3d12_immediate_drawer.h"
#include "renderer/d3d_device.h"
#include "renderer/shader_cache.h"

REXCVAR_DECLARE(bool, input_all_pads_user0);

class Crackdown2App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Crackdown2App>(new Crackdown2App(ctx, "crackdown2",
        PPCImageConfig));
  }

  // Native D3D12 renderer: disable Xenia GPU plugin completely.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    config.graphics.reset();
    config.gpu_plugin.clear();
  }

  // Detached overlay mode: ImGui renders through our native D3D12 ImmediateDrawer.
  std::unique_ptr<rex::ui::ImmediateDrawer> OnCreateImmediateDrawer() override {
    return std::make_unique<crackdown2::renderer::D3D12ImmediateDrawer>();
  }

  void OnWindowPixelSizeChanged(uint32_t pixel_width, uint32_t pixel_height) override {
    crackdown2::renderer::D3D12Backend::Instance().RequestResize(pixel_width, pixel_height);
  }

  // No-argument starts: portable mode and the default game folder.
  void OnConfigurePaths(rex::PathConfig& paths) override { crackdown2::ApplyStartupDefaults(paths); }

  // Add the RexLiveless Guide fonts (Selawik) into the SDK font atlas.
  void OnConfigureFonts(ImFontAtlas* atlas) override {
    rex::ReXApp::OnConfigureFonts(atlas);
    rexglue_guide::ConfigureFonts(atlas);
  }

  // Install the RexLiveless Guide overlay on top of the app's dialogs.
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    rex::ReXApp::OnCreateDialogs(drawer);
    if (!drawer) return;
    rexglue_guide::AddCredit("Pacific City Recompiled", "Crackdown 2 Recomp");
    rexglue_guide::Install(this, drawer, {
        .title_name = "Crackdown 2",
        .data_dir = user_data_root() / "guide",
        .on_quit = [this] { if (auto* w = window()) w->RequestClose(); },
        .immediate_drawer = immediate_drawer(),
        .player_for_controller = [](int controller) {
          return REXCVAR_GET(input_all_pads_user0) ? 0 : controller;
        },
    });
  }

  // Right before the guest starts: wire window handle, guest memory base, and shader cache.
  void OnPreLaunchModule() override {
    crackdown2::ApplyGameDefaults();
    crackdown2::ApplyInputDefaults(runtime());
    crackdown2::DumpGuestImage(runtime());
    SetGuestFrameStats(&crackdown2::GuestFrameStats);
    crackdown2::ap::Initialize(user_data_root());

    auto& backend = crackdown2::renderer::D3D12Backend::Instance();
    if (window()) {
      backend.SetPendingWindow(static_cast<HWND>(window()->GetNativeWindowHandle()),
                               window()->GetActualPhysicalWidth(),
                               window()->GetActualPhysicalHeight());
    }
    backend.SetImGuiDrawer(imgui_drawer());
    crackdown2::renderer::ShaderCache::Instance().Initialize(user_data_root());
    if (runtime()) {
      crackdown2::renderer::NativeD3DDevice::Instance().SetGuestMemoryBase(
          runtime()->virtual_membase());
      if (runtime()->memory()) {
        crackdown2::renderer::NativeD3DDevice::Instance().SetPhysicalMemoryBase(
            runtime()->memory()->physical_membase());
      }
    }
  }

  // Close button / Alt+F4: flush logs and cleanly tear down native D3D12 resources.
  bool OnWindowCloseRequested() override {
    rexglue_guide::Shutdown();
    crackdown2::renderer::NativeD3DDevice::Instance().LogStats("shutdown");
    crackdown2::FlushFrameLog();
    crackdown2::ap::Shutdown();
    crackdown2::renderer::ShaderCache::Instance().Shutdown();
    crackdown2::renderer::D3D12Backend::Instance().Shutdown();
    return true;
  }

  void OnShutdown() override {
    rexglue_guide::Shutdown();
    rex::ReXApp::OnShutdown();
  }
};
