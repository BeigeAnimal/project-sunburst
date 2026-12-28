#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>

#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

#include "agent_project.h"
#include "preview_d3d12.h"
#include "ui_app.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam,
                                                             LPARAM lParam);

namespace {

agent_builder::D3D12PreviewApp g_preview;
agent_builder::AgentBuilderUI g_ui;
uint32_t g_pending_swap_w = 0u;
uint32_t g_pending_swap_h = 0u;

int RunCli(int argc, char** argv) {
  if (AttachConsole(ATTACH_PARENT_PROCESS)) {
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout);
    freopen_s(&f, "CONOUT$", "w", stderr);
  }

  agent_builder::AgentProject proj{};
  agent_builder::InitEmptyProject(proj);
  std::string out_path;
  std::string load_proj;
  std::string save_proj;
  std::string thumbnail_path;
  bool p2p_compact = false;
  std::vector<std::string> fbxs;
  bool any_arg = false;

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : ""; };
    if (a == "--cli") { any_arg = true; }
    else if (a == "--fbx") { any_arg = true; fbxs.push_back(next()); }
    else if (a == "--out") { out_path = next(); }
    else if (a == "--project") { any_arg = true; load_proj = next(); }
    else if (a == "--save-project") { save_proj = next(); }
    else if (a == "--thumbnail") { thumbnail_path = next(); }
    else if (a == "--p2p-compact") { p2p_compact = true; }
    else if (a == "--name") { proj.display_name = next(); }
    else if (a == "--author") { proj.author = next(); }
    else if (a == "--version") { proj.version = next(); }
    else if (a == "--max-tex") { proj.tex_max_dim = std::atoi(next().c_str()); }
    else if (a == "--scale") { proj.import_scale = static_cast<float>(std::atof(next().c_str())); }
    else if (a == "--yaw") { proj.import_yaw_deg = static_cast<float>(std::atof(next().c_str())); }
    else if (a == "--quality") {
      const std::string q = next();
      if (q == "fast") proj.tex_quality = 0;
      else if (q == "high") proj.tex_quality = 2;
      else proj.tex_quality = 1;
    } else if (a == "--help" || a == "-h") {
      std::printf(
          "AgentBuilder CLI:\n"
          "  AgentBuilder.exe --cli --fbx <model.fbx> [--fbx ...] --out <out.cd2agent>\n"
          "                   [--name \"My Agent\"] [--author \"Me\"] [--max-tex 1024]\n"
          "                   [--quality fast|balanced|high] [--scale 1.0] [--yaw 0]\n"
          "                   [--thumbnail thumb.png] [--p2p-compact]\n"
          "                   [--project in.agentproj] [--save-project out.agentproj]\n");
      return 0;
    }
  }
  if (!any_arg) return 2;

  std::string err;
  if (!load_proj.empty()) {
    if (!agent_builder::LoadAgentProject(load_proj, proj, err)) {
      std::fprintf(stderr, "ERROR: %s\n", err.c_str());
      return 1;
    }
  }
  for (const auto& f : fbxs) {
    if (!agent_builder::AddFbxSource(proj, f, err)) {
      std::fprintf(stderr, "ERROR: %s\n", err.c_str());
      return 1;
    }
  }
  if (!thumbnail_path.empty()) {
    if (!agent_builder::LoadProjectThumbnail(proj, thumbnail_path, err)) {
      std::fprintf(stderr, "ERROR: %s\n", err.c_str());
      return 1;
    }
  }
  if (!save_proj.empty()) {
    if (!agent_builder::SaveAgentProject(proj, save_proj, err)) {
      std::fprintf(stderr, "ERROR: %s\n", err.c_str());
      return 1;
    }
  }
  if (!out_path.empty()) {
    agent_builder::ExportOptions opts{};
    opts.compact_p2p = p2p_compact;
    agent_builder::ExportReport rep{};
    if (!agent_builder::ExportCd2AgentBundle(proj, out_path, rep, err, &opts)) {
      std::fprintf(stderr, "ERROR: %s\n", err.c_str());
      return 1;
    }
    std::printf("%s\n", rep.summary.c_str());
  }
  return 0;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return 1;
  switch (msg) {
    case WM_GETMINMAXINFO: {
      auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
      mmi->ptMinTrackSize.x = 960;
      mmi->ptMinTrackSize.y = 600;
      return 0;
    }
    case WM_SIZE:
      if (wp != SIZE_MINIMIZED) {
        g_pending_swap_w = LOWORD(lp);
        g_pending_swap_h = HIWORD(lp);
      }
      return 0;
    case WM_DROPFILES: {
      HDROP hd = reinterpret_cast<HDROP>(wp);
      POINT pt{-1, -1};
      DragQueryPoint(hd, &pt);
      const UINT count = DragQueryFileW(hd, 0xFFFFFFFFu, nullptr, 0);
      for (UINT i = 0; i < count; ++i) {
        wchar_t path[MAX_PATH]{};
        if (DragQueryFileW(hd, i, path, MAX_PATH) > 0) {
          const int n = WideCharToMultiByte(CP_UTF8, 0, path, -1, nullptr, 0, nullptr, nullptr);
          std::string u8(n > 0 ? n - 1 : 0, '\0');
          if (n > 1) WideCharToMultiByte(CP_UTF8, 0, path, -1, u8.data(), n, nullptr, nullptr);
          g_ui.HandleDroppedFile(u8, static_cast<int>(pt.x), static_cast<int>(pt.y));
        }
      }
      DragFinish(hd);
      return 0;
    }
    case WM_CLOSE:
      if (g_ui.RequestClose()) {
        DestroyWindow(hwnd);
      }
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1) {
    const int cli_rc = RunCli(argc, argv);
    if (cli_rc != 2) return cli_rc;
  }

  const HRESULT com_hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  ImGui_ImplWin32_EnableDpiAwareness();
  HINSTANCE hinst = GetModuleHandleW(nullptr);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_CLASSDC;
  wc.lpfnWndProc = WndProc;
  wc.hInstance = hinst;
  wc.hIcon = static_cast<HICON>(LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                           GetSystemMetrics(SM_CXICON),
                                           GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
  wc.hIconSm = static_cast<HICON>(LoadImageW(hinst, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXSMICON),
                                             GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.lpszClassName = L"AgentBuilderWndClass";
  RegisterClassExW(&wc);

  HWND hwnd = CreateWindowW(wc.lpszClassName, L"AgentBuilder", WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT, 1440, 860,
                            nullptr, nullptr, wc.hInstance, nullptr);
  if (!hwnd) return 1;
  BOOL dark = TRUE;
  DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMUTABLE_DARK_MODE*/, &dark, sizeof(dark));
  COLORREF cap_col = RGB(0x21, 0x22, 0x2C);
  COLORREF brd_col = RGB(0x44, 0x47, 0x5A);
  COLORREF txt_col = RGB(0xF8, 0xF8, 0xF2);
  DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &brd_col, sizeof(brd_col));
  DwmSetWindowAttribute(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &cap_col, sizeof(cap_col));
  DwmSetWindowAttribute(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &txt_col, sizeof(txt_col));
  DragAcceptFiles(hwnd, TRUE);

  std::string err;
  if (!g_preview.Initialize(hwnd, 1440, 860, err)) {
    MessageBoxA(hwnd, err.c_str(), "AgentBuilder D3D12 Error", MB_ICONERROR);
    return 1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  io.IniFilename = nullptr;

  auto load_font_res = [&](int res_id, float size_px) -> ImFont* {
    HRSRC res = FindResourceW(hinst, MAKEINTRESOURCEW(res_id), RT_RCDATA);
    if (!res) return nullptr;
    HGLOBAL hg = LoadResource(hinst, res);
    if (!hg) return nullptr;
    void* data = LockResource(hg);
    const DWORD sz = SizeofResource(hinst, res);
    if (!data || sz == 0) return nullptr;
    ImFontConfig cfg{};
    cfg.FontDataOwnedByAtlas = false;
    return io.Fonts->AddFontFromMemoryTTF(data, static_cast<int>(sz), size_px, &cfg);
  };
  ImFont* comic_regular = load_font_res(101, 15.0f);
  ImFont* comic_bold = load_font_res(102, 15.0f);
  if (comic_regular) io.FontDefault = comic_regular;

  ImGui_ImplWin32_Init(hwnd);
  ImGui_ImplDX12_InitInfo init{};
  init.Device = g_preview.device();
  init.CommandQueue = g_preview.queue();
  init.NumFramesInFlight = static_cast<int>(agent_builder::D3D12PreviewApp::kNumFrames);
  init.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
  init.DSVFormat = DXGI_FORMAT_UNKNOWN;
  init.SrvDescriptorHeap = g_preview.srv_heap();
  init.UserData = &g_preview;
  init.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* info,
                                 D3D12_CPU_DESCRIPTOR_HANDLE* out_cpu,
                                 D3D12_GPU_DESCRIPTOR_HANDLE* out_gpu) {
    static_cast<agent_builder::D3D12PreviewApp*>(info->UserData)->AllocSrv(*out_cpu, *out_gpu);
  };
  init.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* info,
                                D3D12_CPU_DESCRIPTOR_HANDLE cpu,
                                D3D12_GPU_DESCRIPTOR_HANDLE) {
    static_cast<agent_builder::D3D12PreviewApp*>(info->UserData)->FreeSrv(cpu);
  };
  ImGui_ImplDX12_Init(&init);

  g_ui.Initialize(hwnd, &g_preview, comic_bold);
  ShowWindow(hwnd, SW_SHOWDEFAULT);
  UpdateWindow(hwnd);

  auto last = std::chrono::steady_clock::now();
  MSG msg{};
  while (msg.message != WM_QUIT) {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
      if (msg.message == WM_QUIT) break;
    }
    if (msg.message == WM_QUIT) break;

    const auto now = std::chrono::steady_clock::now();
    const float dt = std::chrono::duration<float>(now - last).count();
    last = now;

    if (g_pending_swap_w > 0u && g_pending_swap_h > 0u) {
      g_preview.ResizeSwapchain(g_pending_swap_w, g_pending_swap_h);
      g_pending_swap_w = 0u;
      g_pending_swap_h = 0u;
    }

    g_preview.BeginFrame();
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    g_ui.DrawAndRender(dt);

    ImGui::Render();
    auto* cmd = g_preview.cmd_list();
    g_preview.EndFrameAndPresent(cmd);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), cmd);
    g_preview.PresentFrame();
  }

  ImGui_ImplDX12_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  g_preview.Shutdown();
  DestroyWindow(hwnd);
  UnregisterClassW(wc.lpszClassName, wc.hInstance);
  if (SUCCEEDED(com_hr)) CoUninitialize();
  return 0;
}
