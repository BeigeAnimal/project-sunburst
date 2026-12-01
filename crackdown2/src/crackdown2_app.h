// crackdown2 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <rex/cvar.h>
#include <rex/rex_app.h>
#include <rexglue_guide/guide.h>

#include "host_tuning.h"
#include "ap/bridge.h"

REXCVAR_DECLARE(bool, input_all_pads_user0);

class Crackdown2App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Crackdown2App>(new Crackdown2App(ctx, "crackdown2",
        PPCImageConfig));
  }

  // After cvars are parsed and logging is up: pick the GPU plugin.
  void OnPostInitLogging() override { crackdown2::ApplyGpuPluginDefault(); }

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

  // After the GPU plugin has loaded, right before the guest starts.
  void OnPreLaunchModule() override {
    crackdown2::ApplyGameDefaults();
    crackdown2::ApplyInputDefaults(runtime());
    crackdown2::DumpGuestImage(runtime());
    SetGuestFrameStats(&crackdown2::GuestFrameStats);
    crackdown2::ap::Initialize(user_data_root());
  }

  // Close button / Alt+F4: the SDK then hard-exits, so flush the frame log now.
  bool OnWindowCloseRequested() override {
    rexglue_guide::Shutdown();
    crackdown2::FlushFrameLog();
    crackdown2::ap::Shutdown();
    return true;
  }

  void OnShutdown() override {
    rexglue_guide::Shutdown();
    rex::ReXApp::OnShutdown();
  }
};
