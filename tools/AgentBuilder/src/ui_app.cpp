#include "ui_app.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>

#include <commdlg.h>
#include <shlobj.h>

#include <nlohmann/json.hpp>

#include "imgui.h"

namespace agent_builder {

namespace {

namespace fs = std::filesystem;

std::string WideToUtf8(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string out(n > 0 ? n - 1 : 0, '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
  return out;
}

std::wstring Utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  std::wstring out(n > 0 ? n - 1 : 0, L'\0');
  if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
  return out;
}

std::string PathToUtf8(const fs::path& p) {
  return WideToUtf8(p.native());
}

fs::path Utf8ToPath(const std::string& s) {
  return fs::path(Utf8ToWide(s));
}

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

std::string PickFolderDialog(HWND hwnd, const wchar_t* title) {
  std::string result;
  IFileOpenDialog* dlg = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&dlg))) &&
      dlg) {
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
      dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    if (title) dlg->SetTitle(title);
    if (SUCCEEDED(dlg->Show(hwnd))) {
      IShellItem* item = nullptr;
      if (SUCCEEDED(dlg->GetResult(&item)) && item) {
        PWSTR path_w = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path_w)) && path_w) {
          result = WideToUtf8(path_w);
          CoTaskMemFree(path_w);
        }
        item->Release();
      }
    }
    dlg->Release();
  }
  return result;
}

std::string OpenFileDialog(HWND hwnd, const wchar_t* filter, const wchar_t* title) {
  wchar_t buf[MAX_PATH]{};
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwnd;
  ofn.lpstrFilter = filter;
  ofn.lpstrFile = buf;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrTitle = title;
  ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  return GetOpenFileNameW(&ofn) ? WideToUtf8(buf) : std::string();
}

std::string SaveFileDialog(HWND hwnd, const wchar_t* filter, const wchar_t* def_ext,
                           const std::string& def_name, const wchar_t* title) {
  wchar_t buf[MAX_PATH]{};
  const std::wstring wdef = Utf8ToWide(def_name);
  wcsncpy_s(buf, wdef.c_str(), _TRUNCATE);
  OPENFILENAMEW ofn{};
  ofn.lStructSize = sizeof(ofn);
  ofn.hwndOwner = hwnd;
  ofn.lpstrFilter = filter;
  ofn.lpstrDefExt = def_ext;
  ofn.lpstrFile = buf;
  ofn.nMaxFile = MAX_PATH;
  ofn.lpstrTitle = title;
  ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
  return GetSaveFileNameW(&ofn) ? WideToUtf8(buf) : std::string();
}

void InputTextStd(const char* label, std::string& s, size_t max_len = 256) {
  std::vector<char> buf(std::max(max_len, s.size() + 64));
  std::strncpy(buf.data(), s.c_str(), buf.size() - 1);
  if (ImGui::InputText(label, buf.data(), buf.size())) {
    s = buf.data();
  }
}

bool ContainsIcase(const std::string& hay, const char* needle) {
  if (!needle || !needle[0]) return true;
  std::string h = hay, n = needle;
  std::transform(h.begin(), h.end(), h.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return h.find(n) != std::string::npos;
}

std::string SlugFile(const std::string& name) {
  std::string out;
  for (unsigned char c : name) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') {
      out.push_back(static_cast<char>(std::tolower(c)));
    } else if (c == ' ' || c == '-') {
      if (!out.empty() && out.back() != '_') out.push_back('_');
    }
  }
  return out.empty() ? "custom_agent" : out;
}

struct AvatarDot {
  int bone;
  float nx;  // normalized 0..1 across canvas
  float ny;  // normalized 0..1 down canvas
  bool required;
};

struct AvatarSeg {
  int a;
  int b;
};

inline constexpr int kCoreChamp1Bones[] = {
    1,  12, 14, 33, 34,     // Pelvis, Spine1, Chest, Neck, Head
    16, 17, 19,             // LeftUpperArm, LeftForearm, LeftHand
    36, 37, 39,             // RightUpperArm, RightForearm, RightHand
    2,  3,  4,              // LeftThigh, LeftCalf, LeftFoot
    7,  8,  9,              // RightThigh, RightCalf, RightFoot
};

inline constexpr AvatarDot kBodyDots[] = {
    {34, 0.50f, 0.10f, true},   // Head
    {33, 0.50f, 0.19f, true},   // Neck
    {14, 0.50f, 0.28f, true},   // Chest
    {13, 0.50f, 0.37f, false},  // Spine2
    {12, 0.50f, 0.45f, true},   // Spine1
    {1,  0.50f, 0.52f, true},   // Pelvis
    {35, 0.42f, 0.25f, false},  // RightClavicle (viewer left)
    {36, 0.34f, 0.26f, true},   // RightUpperArm
    {37, 0.22f, 0.38f, true},   // RightForearm
    {39, 0.13f, 0.49f, true},   // RightHand
    {15, 0.58f, 0.25f, false},  // LeftClavicle (viewer right)
    {16, 0.66f, 0.26f, true},   // LeftUpperArm
    {17, 0.78f, 0.38f, true},   // LeftForearm
    {19, 0.87f, 0.49f, true},   // LeftHand
    {7,  0.42f, 0.55f, true},   // RightThigh (viewer left)
    {8,  0.40f, 0.73f, true},   // RightCalf
    {9,  0.39f, 0.89f, true},   // RightFoot
    {10, 0.34f, 0.94f, false},  // RightToe
    {2,  0.58f, 0.55f, true},   // LeftThigh (viewer right)
    {3,  0.60f, 0.73f, true},   // LeftCalf
    {4,  0.61f, 0.89f, true},   // LeftFoot
    {5,  0.66f, 0.94f, false},  // LeftToe
};

inline constexpr AvatarSeg kBodySegs[] = {
    {34, 33}, {33, 14}, {14, 13}, {13, 12}, {12, 1},
    {14, 35}, {35, 36}, {36, 37}, {37, 39},
    {14, 15}, {15, 16}, {16, 17}, {17, 19},
    {1, 7},   {7, 8},   {8, 9},   {9, 10},
    {1, 2},   {2, 3},   {3, 4},   {4, 5},
};

inline constexpr AvatarDot kHeadDots[] = {
    {34, 0.50f, 0.38f, true},   // Head
    {33, 0.50f, 0.64f, true},   // Neck
    {14, 0.50f, 0.84f, true},   // Chest
    {35, 0.32f, 0.78f, false},  // RightClavicle
    {15, 0.68f, 0.78f, false},  // LeftClavicle
};

inline constexpr AvatarSeg kHeadSegs[] = {
    {34, 33}, {33, 14}, {14, 35}, {14, 15},
};

inline constexpr AvatarDot kLeftHandDots[] = {
    {19, 0.50f, 0.82f, true},   // LeftHand
    {20, 0.27f, 0.68f, false},  // Thumb1
    {21, 0.19f, 0.53f, false},  // Thumb2
    {22, 0.14f, 0.38f, false},  // Thumb3
    {23, 0.38f, 0.52f, false},  // Index1
    {24, 0.36f, 0.34f, false},  // Index2
    {25, 0.35f, 0.18f, false},  // Index3
    {26, 0.53f, 0.50f, false},  // Middle1
    {27, 0.53f, 0.30f, false},  // Middle2
    {28, 0.53f, 0.13f, false},  // Middle3
    {29, 0.69f, 0.54f, false},  // RingPinky1
    {30, 0.72f, 0.36f, false},  // RingPinky2
    {31, 0.74f, 0.21f, false},  // RingPinky3
};

inline constexpr AvatarSeg kLeftHandSegs[] = {
    {19, 20}, {20, 21}, {21, 22},
    {19, 23}, {23, 24}, {24, 25},
    {19, 26}, {26, 27}, {27, 28},
    {19, 29}, {29, 30}, {30, 31},
};

inline constexpr AvatarDot kRightHandDots[] = {
    {39, 0.50f, 0.82f, true},   // RightHand
    {41, 0.73f, 0.68f, false},  // Thumb1
    {42, 0.81f, 0.53f, false},  // Thumb2
    {43, 0.86f, 0.38f, false},  // Thumb3
    {44, 0.62f, 0.52f, false},  // Index1
    {45, 0.64f, 0.34f, false},  // Index2
    {46, 0.65f, 0.18f, false},  // Index3
    {47, 0.47f, 0.50f, false},  // Middle1
    {48, 0.47f, 0.30f, false},  // Middle2
    {49, 0.47f, 0.13f, false},  // Middle3
    {50, 0.31f, 0.54f, false},  // RingPinky1
    {51, 0.28f, 0.36f, false},  // RingPinky2
    {52, 0.26f, 0.21f, false},  // RingPinky3
    {40, 0.50f, 0.66f, false},  // RightHandProp
};

inline constexpr AvatarSeg kRightHandSegs[] = {
    {39, 41}, {41, 42}, {42, 43},
    {39, 44}, {44, 45}, {45, 46},
    {39, 47}, {47, 48}, {48, 49},
    {39, 50}, {50, 51}, {51, 52},
    {39, 40},
};

int FindPrimarySourceForChamp1(const FbxSourceEntry& src, int champ1_idx, int& out_total_count) {
  int first = -1;
  int count = 0;
  for (size_t i = 0; i < src.data.bone_map.src_to_champ1.size(); ++i) {
    if (src.data.bone_map.src_to_champ1[i] == champ1_idx) {
      if (first < 0) first = static_cast<int>(i);
      ++count;
    }
  }
  out_total_count = count;
  return first;
}

void AssignSourceToChamp1(FbxSourceEntry& src, int src_idx, int champ1_idx) {
  auto& m = src.data.bone_map.src_to_champ1;
  // Unity-style 1-to-1 slot assignment: clear previous owners of champ1_idx.
  for (size_t i = 0; i < m.size(); ++i) {
    if (m[i] == champ1_idx) m[i] = -1;
  }
  if (src_idx >= 0 && src_idx < static_cast<int>(m.size())) {
    m[src_idx] = champ1_idx;
  }
}

}  // namespace

struct AgentColorPreset {
  const char* group;
  const char* name;
  uint32_t argb;
};

// Extracted from Global.dff and DLCPack1.dff (cAgentColour records).
inline constexpr AgentColorPreset kAgentColorPresets[] = {
    // Base Game
    {"Base Game", "Agency Blue",      0xFF273B61u},
    {"Base Game", "Dark Grey",        0xFF2D3237u},
    {"Base Game", "Mid Grey",         0xFF50647Du},
    {"Base Game", "Light Grey",       0xFF7882A0u},
    // Pre-Order / Bonus (Gold & Gun Metal use metallic armor textures with dark base tint)
    {"Pre-Order / Bonus", "Gold",       0xFF2A2A2Au},
    {"Pre-Order / Bonus", "Gun Metal",  0xFF2A2A2Au},
    {"Pre-Order / Bonus", "Black",      0xFF1E1E1Eu},
    {"Pre-Order / Bonus", "Xbox Agent", 0xFF004300u},
    // Toy Box DLC (DLCPack1.dff indices 5..12)
    {"Toy Box DLC", "Peacekeeper",      0xFF725D3Cu},
    {"Toy Box DLC", "Agent Orange",     0xFF5E2800u},
    {"Toy Box DLC", "Minti-Sting",      0xFF003C46u},
    {"Toy Box DLC", "May Contain Nuts", 0xFF280050u},
    {"Toy Box DLC", "Terror Firma",     0xFF16050Du},
    {"Toy Box DLC", "Mega Agent",       0xFF001400u},
    {"Toy Box DLC", "Haz Mat",          0xFF112857u},
    {"Toy Box DLC", "Dem Apples",       0xFFAA3C00u},
    // PvP Teams
    {"PvP Teams", "PvP Red",    0xFF640000u},
    {"PvP Teams", "PvP Green",  0xFF006811u},
    {"PvP Teams", "PvP Blue",   0xFF146BD6u},
    {"PvP Teams", "PvP Yellow", 0xFFD8A300u},
};

void ApplyAgentColorPreset(float tint_rgb[3], int idx) {
  const int count = static_cast<int>(std::size(kAgentColorPresets));
  const uint32_t argb = kAgentColorPresets[std::clamp(idx, 0, count - 1)].argb;
  tint_rgb[0] = static_cast<float>((argb >> 16) & 0xFFu) / 255.0f;
  tint_rgb[1] = static_cast<float>((argb >> 8) & 0xFFu) / 255.0f;
  tint_rgb[2] = static_cast<float>(argb & 0xFFu) / 255.0f;
}

void DrawGearGlyph(ImDrawList* dl, ImVec2 center, float radius, ImU32 col, ImU32 hole_col) {
  constexpr int kTeeth = 8;
  const float r_out = radius;
  const float r_in = radius * 0.72f;
  for (int i = 0; i < kTeeth; ++i) {
    const float a = static_cast<float>(i) * (6.2831853f / static_cast<float>(kTeeth));
    const float da = 0.20f;
    const ImVec2 p0(center.x + std::cos(a - da) * r_in, center.y + std::sin(a - da) * r_in);
    const ImVec2 p1(center.x + std::cos(a - da * 0.7f) * r_out, center.y + std::sin(a - da * 0.7f) * r_out);
    const ImVec2 p2(center.x + std::cos(a + da * 0.7f) * r_out, center.y + std::sin(a + da * 0.7f) * r_out);
    const ImVec2 p3(center.x + std::cos(a + da) * r_in, center.y + std::sin(a + da) * r_in);
    dl->AddQuadFilled(p0, p1, p2, p3, col);
  }
  dl->AddCircleFilled(center, r_in * 0.98f, col, 16);
  dl->AddCircleFilled(center, r_in * 0.44f, hole_col, 14);
}

void AgentBuilderUI::Initialize(HWND hwnd, D3D12PreviewApp* preview, ImFont* font_bold) {
  hwnd_ = hwnd;
  preview_ = preview;
  font_bold_ = font_bold;
  InitEmptyProject(proj_);

  std::string anim_status;
  game_anims_.AutoLoad(anim_status);
  opts_.game_anims = &game_anims_;
  opts_.pose = PreviewPose::kAPose;
  opts_.game_anim_index = -1;
  preview_color_idx_ = 0;
  ApplyAgentColorPreset(opts_.tint_rgb, preview_color_idx_);
  if (!anim_status.empty()) {
    SetStatus(anim_status, !game_anims_.IsLoaded());
  }

  // Apply solid Dracula-style theme and load persisted panel layout.
  ApplyDraculaTheme();
  LoadLayoutPrefs();
  detected_install_dir_ = DetectGameCustomAgentsDir();
  ImGui::GetIO().FontGlobalScale = ui_scale_;
  MarkProjectClean();
}

void AgentBuilderUI::ApplyDraculaTheme() {
  ImGuiStyle& st = ImGui::GetStyle();
  st.WindowRounding = 0.0f;
  st.ChildRounding = 4.0f;
  st.FrameRounding = 3.0f;
  st.PopupRounding = 4.0f;
  st.ScrollbarRounding = 4.0f;
  st.GrabRounding = 3.0f;
  st.TabRounding = 4.0f;
  st.WindowBorderSize = 0.0f;
  st.ChildBorderSize = 1.0f;
  st.PopupBorderSize = 1.0f;
  st.FrameBorderSize = 1.0f;
  st.TabBorderSize = 1.0f;
  st.ScrollbarSize = 13.0f;
  st.GrabMinSize = 10.0f;
  st.WindowPadding = ImVec2(10.0f, 10.0f);
  st.FramePadding = ImVec2(10.0f, 6.0f);
  st.ItemSpacing = ImVec2(10.0f, 9.0f);
  st.ItemInnerSpacing = ImVec2(8.0f, 5.0f);
  st.IndentSpacing = 18.0f;
  st.SeparatorTextBorderSize = 1.0f;
  st.SeparatorTextPadding = ImVec2(14.0f, 8.0f);

  // Solid, fully opaque Dracula palette (no washed-out translucency).
  const ImVec4 bg_deep(0.118f, 0.122f, 0.161f, 1.0f);     // #1E1F29 outer shell
  const ImVec4 bg_panel(0.157f, 0.165f, 0.212f, 1.0f);    // #282A36 panels
  const ImVec4 bg_popup(0.137f, 0.141f, 0.188f, 1.0f);    // #232430 popups/menus
  const ImVec4 bg_frame(0.204f, 0.216f, 0.275f, 1.0f);    // #343746 inputs/frames
  const ImVec4 current_line(0.267f, 0.278f, 0.353f, 1.0f);// #44475A selection/borders
  const ImVec4 line_hover(0.325f, 0.341f, 0.431f, 1.0f);  // #53576E hover fill
  const ImVec4 fg(0.973f, 0.973f, 0.949f, 1.0f);          // #F8F8F2 foreground
  const ImVec4 comment(0.384f, 0.447f, 0.643f, 1.0f);     // #6272A4 muted text
  const ImVec4 purple(0.741f, 0.576f, 0.976f, 1.0f);      // #BD93F9 primary accent
  const ImVec4 purple_dim(0.357f, 0.271f, 0.522f, 1.0f);  // #5B4585 button/tab fill
  const ImVec4 purple_mid(0.459f, 0.349f, 0.659f, 1.0f);  // #7559A8 hover fill
  const ImVec4 purple_hi(0.569f, 0.439f, 0.808f, 1.0f);   // #9170CE active fill
  const ImVec4 cyan(0.545f, 0.914f, 0.992f, 1.0f);        // #8BE9FD secondary accent

  auto& c = st.Colors;
  c[ImGuiCol_Text] = fg;
  c[ImGuiCol_TextDisabled] = comment;
  c[ImGuiCol_WindowBg] = bg_deep;
  c[ImGuiCol_ChildBg] = bg_panel;
  c[ImGuiCol_PopupBg] = bg_popup;
  c[ImGuiCol_Border] = current_line;
  c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.35f);
  c[ImGuiCol_FrameBg] = bg_frame;
  c[ImGuiCol_FrameBgHovered] = current_line;
  c[ImGuiCol_FrameBgActive] = line_hover;
  c[ImGuiCol_TitleBg] = bg_deep;
  c[ImGuiCol_TitleBgActive] = bg_panel;
  c[ImGuiCol_TitleBgCollapsed] = bg_deep;
  c[ImGuiCol_MenuBarBg] = bg_panel;
  c[ImGuiCol_ScrollbarBg] = bg_deep;
  c[ImGuiCol_ScrollbarGrab] = current_line;
  c[ImGuiCol_ScrollbarGrabHovered] = comment;
  c[ImGuiCol_ScrollbarGrabActive] = purple;
  c[ImGuiCol_CheckMark] = purple;
  c[ImGuiCol_SliderGrab] = ImVec4(purple.x, purple.y, purple.z, 0.72f);
  c[ImGuiCol_SliderGrabActive] = ImVec4(cyan.x, cyan.y, cyan.z, 0.85f);
  c[ImGuiCol_Button] = current_line;
  c[ImGuiCol_ButtonHovered] = purple_mid;
  c[ImGuiCol_ButtonActive] = purple_hi;
  c[ImGuiCol_Header] = purple_dim;
  c[ImGuiCol_HeaderHovered] = purple_mid;
  c[ImGuiCol_HeaderActive] = purple_hi;
  c[ImGuiCol_Separator] = current_line;
  c[ImGuiCol_SeparatorHovered] = purple;
  c[ImGuiCol_SeparatorActive] = cyan;
  c[ImGuiCol_ResizeGrip] = current_line;
  c[ImGuiCol_ResizeGripHovered] = purple;
  c[ImGuiCol_ResizeGripActive] = cyan;
  c[ImGuiCol_Tab] = bg_frame;
  c[ImGuiCol_TabHovered] = purple_mid;
  c[ImGuiCol_TabSelected] = purple_dim;
  c[ImGuiCol_TabSelectedOverline] = purple;
  c[ImGuiCol_TabDimmed] = bg_deep;
  c[ImGuiCol_TabDimmedSelected] = bg_frame;
  c[ImGuiCol_TabDimmedSelectedOverline] = comment;
  c[ImGuiCol_TableHeaderBg] = bg_frame;
  c[ImGuiCol_TableBorderStrong] = current_line;
  c[ImGuiCol_TableBorderLight] = ImVec4(0.22f, 0.23f, 0.29f, 1.0f);
  c[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
  c[ImGuiCol_TableRowBgAlt] = ImVec4(1.0f, 1.0f, 1.0f, 0.03f);
  c[ImGuiCol_TextSelectedBg] = ImVec4(0.741f, 0.576f, 0.976f, 0.35f);
  c[ImGuiCol_DragDropTarget] = cyan;
  c[ImGuiCol_NavHighlight] = purple;
}

static fs::path LayoutPrefsPath() {
  wchar_t local[MAX_PATH]{};
  if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, local))) {
    return fs::path(local) / "AgentBuilder" / "layout.json";
  }
  return fs::path("agentbuilder_layout.json");
}

void AgentBuilderUI::LoadLayoutPrefs() {
  const fs::path p = LayoutPrefsPath();
  std::ifstream ifs(p, std::ios::binary);
  if (!ifs.is_open()) return;
  nlohmann::json j = nlohmann::json::parse(ifs, nullptr, false);
  if (j.is_discarded() || !j.is_object()) return;
  try {
    left_panel_w_ = std::clamp(j.value("left_panel_w", left_panel_w_), 280.0f, 900.0f);
    morph_strip_h_ = std::clamp(j.value("morph_strip_h", morph_strip_h_), 64.0f, 340.0f);
    bone_canvas_h_ = std::clamp(j.value("bone_canvas_h", bone_canvas_h_), 150.0f, 440.0f);
    bendy_prof_h_ = std::clamp(j.value("bendy_prof_h", bendy_prof_h_), 68.0f, 320.0f);
    bendy_roots_h_ = std::clamp(j.value("bendy_roots_h", bendy_roots_h_), 68.0f, 320.0f);
    ui_scale_ = std::clamp(j.value("ui_scale", ui_scale_), 0.85f, 1.35f);
    option_spacing_y_ = std::clamp(j.value("option_spacing_y", option_spacing_y_), 4.0f, 22.0f);
    show_inspector_ = j.value("show_inspector", show_inspector_);
    inspector_on_right_ = j.value("inspector_on_right", inspector_on_right_);
    install_use_auto_ = j.value("install_use_auto", install_use_auto_);
    install_dir_ = j.value("install_dir", std::string{});
    if (j.contains("bg_color") && j["bg_color"].is_array() && j["bg_color"].size() == 3u) {
      for (int i = 0; i < 3; ++i) {
        if (j["bg_color"][i].is_number()) {
          opts_.bg_color[i] = std::clamp(j["bg_color"][i].get<float>(), 0.0f, 1.0f);
        }
      }
    }
  } catch (const nlohmann::json::exception&) {
    // Keep defaults if layout.json has unexpected field types.
  }
}

void AgentBuilderUI::SaveLayoutPrefs() const {
  const fs::path p = LayoutPrefsPath();
  std::error_code ec;
  if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
  nlohmann::json j = {
      {"left_panel_w", left_panel_w_},
      {"morph_strip_h", morph_strip_h_},
      {"bone_canvas_h", bone_canvas_h_},
      {"bendy_prof_h", bendy_prof_h_},
      {"bendy_roots_h", bendy_roots_h_},
      {"ui_scale", ui_scale_},
      {"option_spacing_y", option_spacing_y_},
      {"show_inspector", show_inspector_},
      {"inspector_on_right", inspector_on_right_},
      {"install_use_auto", install_use_auto_},
      {"install_dir", install_dir_},
      {"bg_color", {opts_.bg_color[0], opts_.bg_color[1], opts_.bg_color[2]}},
  };
  std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
  if (ofs.is_open()) ofs << j.dump(2);
}

void AgentBuilderUI::ResetLayoutPrefs() {
  left_panel_w_ = 420.0f;
  morph_strip_h_ = 112.0f;
  bone_canvas_h_ = 232.0f;
  bendy_prof_h_ = 116.0f;
  bendy_roots_h_ = 128.0f;
  ui_scale_ = 1.0f;
  option_spacing_y_ = 6.0f;
  show_inspector_ = true;
  inspector_on_right_ = false;
  opts_.bg_color[0] = 0.110f;
  opts_.bg_color[1] = 0.114f;
  opts_.bg_color[2] = 0.149f;
  ImGui::GetIO().FontGlobalScale = ui_scale_;
  SaveLayoutPrefs();
  SetStatus("Reset layout to defaults.");
}

bool AgentBuilderUI::DrawVSplitter(const char* id, float& size, float min_sz, float max_sz,
                                   bool invert, float reset_sz) {
  const float thick = 7.0f;
  const float h = std::max(16.0f, ImGui::GetContentRegionAvail().y);
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, ImVec2(thick, h));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  bool changed = false;
  if (hovered || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    size = std::clamp(reset_sz, min_sz, max_sz);
    layout_dirty_ = true;
    changed = true;
  } else if (active && std::fabs(ImGui::GetIO().MouseDelta.x) > 0.0f) {
    const float dx = ImGui::GetIO().MouseDelta.x;
    size = std::clamp(size + (invert ? -dx : dx), min_sz, max_sz);
    layout_dirty_ = true;
    changed = true;
  }
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float cx = pos.x + thick * 0.5f;
  const ImU32 line_col = active ? IM_COL32(139, 233, 253, 255)
                                : (hovered ? IM_COL32(189, 147, 249, 255)
                                           : IM_COL32(68, 71, 90, 255));
  const float lw = (hovered || active) ? 3.0f : 1.0f;
  dl->AddLine(ImVec2(cx, pos.y + 4.0f), ImVec2(cx, pos.y + h - 4.0f), line_col, lw);
  if (!hovered && !active) {
    const float mid = pos.y + h * 0.5f;
    for (int i = -1; i <= 1; ++i) {
      dl->AddCircleFilled(ImVec2(cx, mid + i * 7.0f), 1.3f, IM_COL32(98, 114, 164, 255));
    }
  }
  return changed;
}

bool AgentBuilderUI::DrawHSplitter(const char* id, float& size, float min_sz, float max_sz,
                                   bool invert, float reset_sz) {
  const float thick = 7.0f;
  const float w = std::max(16.0f, ImGui::GetContentRegionAvail().x);
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, ImVec2(w, thick));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  bool changed = false;
  if (hovered || active) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
  if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    size = std::clamp(reset_sz, min_sz, max_sz);
    layout_dirty_ = true;
    changed = true;
  } else if (active && std::fabs(ImGui::GetIO().MouseDelta.y) > 0.0f) {
    const float dy = ImGui::GetIO().MouseDelta.y;
    size = std::clamp(size + (invert ? -dy : dy), min_sz, max_sz);
    layout_dirty_ = true;
    changed = true;
  }
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float cy = pos.y + thick * 0.5f;
  const ImU32 line_col = active ? IM_COL32(139, 233, 253, 255)
                                : (hovered ? IM_COL32(189, 147, 249, 255)
                                           : IM_COL32(68, 71, 90, 255));
  const float lw = (hovered || active) ? 3.0f : 1.0f;
  dl->AddLine(ImVec2(pos.x + 4.0f, cy), ImVec2(pos.x + w - 4.0f, cy), line_col, lw);
  if (!hovered && !active) {
    const float mid = pos.x + w * 0.5f;
    for (int i = -1; i <= 1; ++i) {
      dl->AddCircleFilled(ImVec2(mid + i * 7.0f, cy), 1.3f, IM_COL32(98, 114, 164, 255));
    }
  }
  return changed;
}

void AgentBuilderUI::SetStatus(const std::string& msg, bool is_error) {
  status_msg_ = msg;
  status_is_error_ = is_error;
}

void AgentBuilderUI::HandleDroppedFile(const std::string& path, int drop_x, int drop_y) {
  std::string ext = ToLowerAscii(PathToUtf8(Utf8ToPath(path).extension()));
  std::string err;
  const bool is_img = (ext == ".png" || ext == ".tga" || ext == ".jpg" ||
                       ext == ".jpeg" || ext == ".bmp" || ext == ".dds");
  if (is_img && drop_x >= 0 && drop_y >= 0) {
    const float fx = static_cast<float>(drop_x);
    const float fy = static_cast<float>(drop_y);
    for (const auto& r : tex_drop_rects_) {
      if (fx >= r.x0 && fx <= r.x1 && fy >= r.y0 && fy <= r.y1 &&
          r.mat_idx >= 0 && r.mat_idx < static_cast<int>(proj_.materials.size())) {
        if (ReloadMaterialTexture(proj_.materials[r.mat_idx], r.usage, path, err)) {
          preview_->InvalidateTextures();
          SetStatus("Assigned " + PathToUtf8(Utf8ToPath(path).filename()) + " -> " +
                    proj_.materials[r.mat_idx].display_name + " (" + r.label + ")");
        } else {
          SetStatus(err, true);
        }
        return;
      }
    }
  }
  if (ext == ".fbx") {
    if (AddFbxSource(proj_, path, err)) {
      preview_->InvalidateMeshes();
      preview_->InvalidateTextures();
      selected_source_ = static_cast<int>(proj_.sources.size()) - 1;
      SetStatus("Imported FBX: " + PathToUtf8(Utf8ToPath(path).filename()));
    } else {
      SetStatus(err, true);
    }
  } else if (ext == ".agentproj") {
    if (LoadAgentProject(path, proj_, err)) {
      project_path_ = path;
      selected_source_ = 0;
      selected_mat_ = 0;
      selected_champ1_bone_ = -1;
      selected_bendy_profile_ = 0;
      opts_.highlight_champ1_bone = -1;
      opts_.selected_bendy_profile = -1;
      opts_.override_morphs = false;
      opts_.morph_overrides.clear();
      preview_->ResetBendySim();
      preview_->InvalidateMeshes();
      preview_->InvalidateTextures();
      if (!proj_.thumbnail_img.pixels.empty()) preview_->SetThumbnailImage(proj_.thumbnail_img);
      else preview_->ClearThumbnailImage();
      MarkProjectClean();
      SetStatus("Opened project: " + PathToUtf8(Utf8ToPath(path).filename()));
    } else {
      SetStatus(err, true);
    }
  }
}

std::string AgentBuilderUI::DetectGameCustomAgentsDir() const {
  wchar_t exe[MAX_PATH]{};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  fs::path p = fs::path(exe).parent_path();
  std::error_code ec;
  for (int i = 0; i < 6; ++i) {
    fs::path cand = p / "out" / "packages" / "ProjectSunburst-Tier4-Test" / "cd2" / "custom_agents";
    if (fs::exists(cand.parent_path(), ec)) {
      fs::create_directories(cand, ec);
      return PathToUtf8(cand);
    }
    if (!p.has_parent_path() || p == p.parent_path()) break;
    p = p.parent_path();
  }
  return {};
}

void AgentBuilderUI::ActionOpenProject() {
  const std::string p = OpenFileDialog(
      hwnd_, L"AgentBuilder Project (*.agentproj)\0*.agentproj\0All Files\0*.*\0",
      L"Open AgentBuilder Project");
  if (p.empty()) return;
  std::string err;
  if (LoadAgentProject(p, proj_, err)) {
    project_path_ = p;
    selected_source_ = 0;
    selected_mat_ = 0;
    selected_champ1_bone_ = -1;
    selected_bendy_profile_ = 0;
    opts_.highlight_champ1_bone = -1;
    opts_.selected_bendy_profile = -1;
    opts_.override_morphs = false;
    opts_.morph_overrides.clear();
    preview_->ResetBendySim();
    preview_->InvalidateMeshes();
    preview_->InvalidateTextures();
    if (!proj_.thumbnail_img.pixels.empty()) preview_->SetThumbnailImage(proj_.thumbnail_img);
    else preview_->ClearThumbnailImage();
    MarkProjectClean();
    SetStatus("Loaded project: " + p);
  } else {
    SetStatus(err, true);
  }
}

bool AgentBuilderUI::ActionSaveProject() {
  std::string p = project_path_;
  if (p.empty()) {
    p = SaveFileDialog(hwnd_, L"AgentBuilder Project (*.agentproj)\0*.agentproj\0",
                       L"agentproj", SlugFile(proj_.display_name) + ".agentproj",
                       L"Save AgentBuilder Project");
  }
  if (p.empty()) return false;
  std::string err;
  if (SaveAgentProject(proj_, p, err)) {
    project_path_ = p;
    MarkProjectClean();
    SetStatus("Saved project: " + p);
    return true;
  } else {
    SetStatus(err, true);
    return false;
  }
}

bool AgentBuilderUI::HasUnsavedChanges() const {
  return ComputeProjectFingerprint(proj_) != saved_fingerprint_;
}

void AgentBuilderUI::MarkProjectClean() {
  saved_fingerprint_ = ComputeProjectFingerprint(proj_);
  dirty_check_accum_ = 0.0f;
  UpdateWindowTitle(false);
}

void AgentBuilderUI::UpdateWindowTitle(bool dirty) {
  std::string name = project_path_.empty()
                         ? "Untitled"
                         : PathToUtf8(Utf8ToPath(project_path_).filename());
  std::string title = "AgentBuilder - " + name + (dirty ? " *" : "");
  if (title == last_window_title_ || !hwnd_) return;
  last_window_title_ = title;
  const int n = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
  if (n > 0) {
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, w.data(), n);
    SetWindowTextW(hwnd_, w.c_str());
  }
}

bool AgentBuilderUI::RequestClose() {
  if (force_close_) return true;
  if (!HasUnsavedChanges()) return true;
  open_exit_prompt_ = true;
  return false;
}

void AgentBuilderUI::DrawExitPromptModal() {
  if (open_exit_prompt_) {
    ImGui::OpenPopup("Unsaved Changes");
    open_exit_prompt_ = false;
  }
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                          ImVec2(0.5f, 0.5f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 12.0f));
  if (ImGui::BeginPopupModal("Unsaved Changes", nullptr,
                             ImGuiWindowFlags_AlwaysAutoResize |
                                 ImGuiWindowFlags_NoSavedSettings)) {
    ImGui::TextUnformatted("Your project has unsaved changes.");
    ImGui::TextDisabled("Do you want to save before exiting AgentBuilder?");
    ImGui::Spacing();
    const float btn_w = 110.0f;
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.357f, 0.271f, 0.522f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.459f, 0.349f, 0.659f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.569f, 0.439f, 0.808f, 1.0f));
    if (ImGui::Button("Save", ImVec2(btn_w, 0.0f))) {
      if (ActionSaveProject()) {
        ImGui::CloseCurrentPopup();
        force_close_ = true;
        PostMessageW(hwnd_, WM_CLOSE, 0, 0);
      }
    }
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    if (ImGui::Button("Don't Save", ImVec2(btn_w, 0.0f))) {
      ImGui::CloseCurrentPopup();
      force_close_ = true;
      PostMessageW(hwnd_, WM_CLOSE, 0, 0);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(btn_w, 0.0f)) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar(2);
}

void AgentBuilderUI::ActionAddFbx() {
  const std::string p = OpenFileDialog(
      hwnd_, L"FBX Models (*.fbx)\0*.fbx\0All Files\0*.*\0", L"Import FBX Model");
  if (p.empty()) return;
  std::string err;
  if (AddFbxSource(proj_, p, err)) {
    selected_source_ = static_cast<int>(proj_.sources.size()) - 1;
    preview_->InvalidateMeshes();
    preview_->InvalidateTextures();
    SetStatus("Imported FBX: " + PathToUtf8(Utf8ToPath(p).filename()));
  } else {
    SetStatus(err, true);
  }
}

void AgentBuilderUI::ActionBrowseThumbnail() {
  const std::string p = OpenFileDialog(
      hwnd_, L"Images (*.png;*.tga;*.jpg;*.bmp;*.dds)\0*.png;*.tga;*.jpg;*.jpeg;*.bmp;*.dds\0",
      L"Select Thumbnail Image");
  if (p.empty()) return;
  std::string err;
  if (LoadProjectThumbnail(proj_, p, err)) {
    preview_->SetThumbnailImage(proj_.thumbnail_img);
    SetStatus("Loaded thumbnail (256x256): " + PathToUtf8(Utf8ToPath(p).filename()));
  } else {
    SetStatus("Thumbnail load failed: " + err, true);
  }
}

void AgentBuilderUI::ActionCaptureThumbnail() {
  RgbaImage cap{};
  std::string err;
  if (!preview_->CapturePreviewRgba(cap, err)) {
    SetStatus("Viewport capture failed: " + err, true);
    return;
  }
  proj_.thumbnail_img = MakeThumbnail256(cap);
  proj_.thumbnail_path = "[viewport]";
  preview_->SetThumbnailImage(proj_.thumbnail_img);
  SetStatus("Captured 256x256 thumbnail from viewport.");
}

void AgentBuilderUI::ActionClearThumbnail() {
  ClearProjectThumbnail(proj_);
  preview_->ClearThumbnailImage();
  SetStatus("Cleared thumbnail.");
}

void AgentBuilderUI::ActionLoadGameAnims() {
  const std::string p = OpenFileDialog(
      hwnd_, L"Crackdown 2 Global Archive (Global.dff)\0Global.dff\0DFF Files (*.dff)\0*.dff\0All Files\0*.*\0",
      L"Select game/Global.dff for In-Game Animations");
  if (p.empty()) return;
  std::string err;
  if (game_anims_.LoadFromGlobalDff(p, err)) {
    opts_.game_anims = &game_anims_;
    SetStatus("Loaded " + std::to_string(game_anims_.Clips().size()) +
              " in-game animations (" + std::to_string(game_anims_.CuratedIndices().size()) +
              " featured) from " + PathToUtf8(Utf8ToPath(p).filename()));
  } else {
    SetStatus("Failed to load Global.dff animations: " + err, true);
  }
}

void AgentBuilderUI::ActionExport(bool install_to_game, bool compact_p2p) {
  std::string out_path;
  if (install_to_game) {
    std::string dir;
    if (install_use_auto_) {
      dir = detected_install_dir_;
    } else if (!install_dir_.empty()) {
      dir = install_dir_;
      std::error_code ec;
      fs::create_directories(Utf8ToPath(dir), ec);
      if (ec || !fs::is_directory(Utf8ToPath(dir), ec)) {
        SetStatus("Install directory invalid or inaccessible: " + dir, true);
        return;
      }
    }
    if (!dir.empty()) {
      out_path = PathToUtf8(Utf8ToPath(dir) / (SlugFile(proj_.display_name) + ".cd2agent"));
    }
  }
  if (out_path.empty()) {
    const std::string def_name =
        SlugFile(proj_.display_name) + (compact_p2p ? "_p2p.cd2agent" : ".cd2agent");
    out_path = SaveFileDialog(hwnd_, L"Crackdown 2 Custom Agent (*.cd2agent)\0*.cd2agent\0",
                              L"cd2agent", def_name,
                              compact_p2p ? L"Export Compact P2P .cd2agent"
                                          : L"Export .cd2agent Bundle");
  }
  if (out_path.empty()) return;

  ExportOptions eopts{};
  eopts.compact_p2p = compact_p2p;
  ExportReport rep{};
  std::string err;
  if (ExportCd2AgentBundle(proj_, out_path, rep, err, &eopts)) {
    last_report_ = rep;
    has_export_report_ = true;
    last_export_path_ = out_path;
    SetStatus(install_to_game ? ("Installed -> " + out_path + "  |  " + rep.summary)
                              : rep.summary,
              !rep.fits_p2p_cap);
  } else {
    SetStatus("Export failed: " + err, true);
  }
}

void AgentBuilderUI::DrawToolbar() {
  const ImGuiStyle& st = ImGui::GetStyle();
  const ImVec2 tb_pad(12.0f, 8.0f);
  const float bar_h = ImGui::GetFrameHeight() + tb_pad.y * 2.0f;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, tb_pad);
  ImGui::BeginChild("##toolbar", ImVec2(0.0f, bar_h),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::AlignTextToFramePadding();
  if (font_bold_) ImGui::PushFont(font_bold_, 0.0f);
  ImGui::TextColored(ImVec4(0.741f, 0.576f, 0.976f, 1.0f), "AGENTBUILDER");
  if (font_bold_) ImGui::PopFont();
  ImGui::SameLine();
  ImGui::TextDisabled("|  .cd2agent");
  ImGui::SameLine(0.0f, 14.0f);
  if (ImGui::Button("New")) {
    InitEmptyProject(proj_);
    project_path_.clear();
    has_export_report_ = false;
    selected_source_ = 0;
    selected_mat_ = 0;
    selected_champ1_bone_ = -1;
    selected_bendy_profile_ = 0;
    opts_.highlight_champ1_bone = -1;
    opts_.selected_bendy_profile = -1;
    opts_.override_morphs = false;
    opts_.morph_overrides.clear();
    dragging_orbit_ = false;
    dragging_pan_ = false;
    preview_->ResetBendySim();
    preview_->InvalidateMeshes();
    preview_->InvalidateTextures();
    preview_->ClearThumbnailImage();
    MarkProjectClean();
    SetStatus("Started new project.");
  }
  ImGui::SameLine();
  if (ImGui::Button("Open")) ActionOpenProject();
  ImGui::SameLine();
  if (ImGui::Button("Save")) ActionSaveProject();
  ImGui::SameLine();
  if (ImGui::Button("+ Add FBX")) ActionAddFbx();
  ImGui::SameLine(0.0f, 14.0f);
  if (ImGui::Button(show_inspector_ ? "Hide Panel" : "Show Panel")) {
    show_inspector_ = !show_inspector_;
    layout_dirty_ = true;
  }
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Toggle inspector panel (Ctrl+B)");
  ImGui::SameLine();
  if (ImGui::Button("Layout...")) ImGui::OpenPopup("##layout_popup");
  if (ImGui::BeginPopup("##layout_popup")) {
    ImGui::SeparatorText("Workspace Layout");
    if (ImGui::Checkbox("Show Inspector (Ctrl+B)", &show_inspector_)) layout_dirty_ = true;
    int side = inspector_on_right_ ? 1 : 0;
    const char* sides[2] = {"Left", "Right"};
    if (ImGui::Combo("Inspector Side", &side, sides, 2)) {
      inspector_on_right_ = (side == 1);
      layout_dirty_ = true;
    }
    if (ImGui::SliderFloat("UI Scale", &ui_scale_, 0.85f, 1.35f, "%.2fx")) {
      ImGui::GetIO().FontGlobalScale = ui_scale_;
      layout_dirty_ = true;
    }
    if (ImGui::SliderFloat("Option Spacing", &option_spacing_y_, 4.0f, 22.0f, "%.0f px")) {
      layout_dirty_ = true;
    }
    ImGui::SeparatorText("Viewport Background");
    if (ImGui::ColorEdit3("BG Color", opts_.bg_color)) layout_dirty_ = true;
    if (ImGui::SmallButton("Dracula")) {
      opts_.bg_color[0] = 0.110f; opts_.bg_color[1] = 0.114f; opts_.bg_color[2] = 0.149f;
      layout_dirty_ = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Slate")) {
      opts_.bg_color[0] = 0.175f; opts_.bg_color[1] = 0.190f; opts_.bg_color[2] = 0.220f;
      layout_dirty_ = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Mid Grey")) {
      opts_.bg_color[0] = 0.32f; opts_.bg_color[1] = 0.33f; opts_.bg_color[2] = 0.36f;
      layout_dirty_ = true;
    }
    ImGui::Separator();
    if (ImGui::Button("Reset Layout", ImVec2(-1.0f, 0.0f))) {
      ResetLayoutPrefs();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // Measure right-aligned export cluster dynamically so buttons never overlap at narrow widths.
  auto btn_w = [&](const char* lbl) {
    return ImGui::CalcTextSize(lbl).x + st.FramePadding.x * 2.0f;
  };
  const float gear_btn_w = ImGui::GetFrameHeight();
  const float right_w = btn_w("Export P2P") + btn_w("Export .cd2agent") +
                        btn_w("Export & Install") + 1.0f + gear_btn_w +
                        st.ItemSpacing.x * 2.0f + st.WindowPadding.x;
  const float right_x = ImGui::GetWindowWidth() - right_w;
  ImGui::SameLine();
  ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX() + 10.0f, right_x));

  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.184f, 0.361f, 0.439f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.243f, 0.490f, 0.596f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.322f, 0.620f, 0.745f, 1.0f));
  if (ImGui::Button("Export P2P")) ActionExport(false, true);
  ImGui::PopStyleColor(3);
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.357f, 0.271f, 0.522f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.459f, 0.349f, 0.659f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.569f, 0.439f, 0.808f, 1.0f));
  if (ImGui::Button("Export .cd2agent")) ActionExport(false, false);
  ImGui::PopStyleColor(3);
  ImGui::SameLine();
  ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.157f, 0.467f, 0.294f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.212f, 0.616f, 0.388f, 1.0f));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.314f, 0.784f, 0.482f, 1.0f));
  if (ImGui::Button("Export & Install")) ActionExport(true, false);
  if (ImGui::IsItemHovered()) {
    if (install_use_auto_) {
      if (!detected_install_dir_.empty()) {
        ImGui::SetTooltip("Exports directly into (Auto-detect):\n%s",
                          detected_install_dir_.c_str());
      } else {
        ImGui::SetTooltip("Auto-detect did not find a game folder; prompts on export");
      }
    } else if (!install_dir_.empty()) {
      ImGui::SetTooltip("Exports directly into:\n%s", install_dir_.c_str());
    } else {
      ImGui::SetTooltip("No custom folder selected; prompts on export");
    }
  }
  ImGui::SameLine(0.0f, 1.0f);
  const ImVec2 gear_pos = ImGui::GetCursorScreenPos();
  if (ImGui::Button("##install_gear", ImVec2(gear_btn_w, gear_btn_w))) {
    ImGui::OpenPopup("##install_dir_popup");
  }
  const bool gear_hov = ImGui::IsItemHovered();
  const ImU32 gear_hole = ImGui::IsItemActive()
                              ? IM_COL32(80, 200, 123, 255)
                              : (gear_hov ? IM_COL32(54, 157, 99, 255)
                                          : IM_COL32(40, 119, 75, 255));
  DrawGearGlyph(ImGui::GetWindowDrawList(),
                ImVec2(gear_pos.x + gear_btn_w * 0.5f, gear_pos.y + gear_btn_w * 0.5f),
                gear_btn_w * 0.27f, IM_COL32(248, 248, 242, 255), gear_hole);
  if (gear_hov) ImGui::SetTooltip("Export & Install directory settings");
  ImGui::PopStyleColor(3);

  if (ImGui::BeginPopup("##install_dir_popup")) {
    ImGui::SeparatorText("Export & Install Directory");
    if (ImGui::RadioButton("Auto-detect", install_use_auto_)) {
      install_use_auto_ = true;
      detected_install_dir_ = DetectGameCustomAgentsDir();
      SaveLayoutPrefs();
    }
    ImGui::Indent(22.0f);
    if (!detected_install_dir_.empty()) {
      ImGui::TextDisabled("%s", detected_install_dir_.c_str());
    } else {
      ImGui::TextDisabled("Not detected (prompts on export)");
    }
    ImGui::Unindent(22.0f);

    if (ImGui::RadioButton("Manual folder", !install_use_auto_)) {
      install_use_auto_ = false;
      SaveLayoutPrefs();
    }
    ImGui::Indent(22.0f);
    char dir_buf[1024]{};
    std::snprintf(dir_buf, sizeof(dir_buf), "%s", install_dir_.c_str());
    ImGui::SetNextItemWidth(260.0f);
    ImGui::InputTextWithHint("##popup_install_dir", "(blank)", dir_buf, sizeof(dir_buf),
                             ImGuiInputTextFlags_ReadOnly);
    ImGui::SameLine();
    if (ImGui::Button("Browse...##popup_install_dir")) {
      const std::string picked =
          PickFolderDialog(hwnd_, L"Select Custom Agents Install Directory");
      if (!picked.empty()) {
        install_dir_ = picked;
        install_use_auto_ = false;
        SaveLayoutPrefs();
        SetStatus("Install directory set: " + install_dir_);
      }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(install_dir_.empty());
    if (ImGui::Button("Clear##popup_install_dir")) {
      install_dir_.clear();
      SaveLayoutPrefs();
      SetStatus("Cleared manual install directory.");
    }
    ImGui::EndDisabled();
    ImGui::Unindent(22.0f);
    ImGui::EndPopup();
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

void AgentBuilderUI::TabAgent() {
  ImGui::SeparatorText("Metadata");
  InputTextStd("Display Name", proj_.display_name);
  InputTextStd("Author", proj_.author);
  InputTextStd("Version", proj_.version);
  InputTextStd("Description", proj_.description, 512);
  ImGui::TextDisabled("UUID: %s", proj_.uuid.c_str());
  ImGui::SameLine();
  if (ImGui::SmallButton("Regen")) proj_.uuid = GenerateUuidV4();

  ImGui::SeparatorText("Thumbnail (256x256 PNG)");
  if (preview_->HasThumbnail()) {
    ImGui::Image(static_cast<ImTextureID>(preview_->GetThumbnailGpuHandle().ptr),
                 ImVec2(88.0f, 88.0f));
  } else {
    ImGui::BeginChild("##no_thumb", ImVec2(88.0f, 88.0f), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const char* no_img = "No image";
    const ImVec2 tsz = ImGui::CalcTextSize(no_img);
    const ImVec2 wsz = ImGui::GetWindowSize();
    ImGui::SetCursorPos(ImVec2((wsz.x - tsz.x) * 0.5f, (wsz.y - tsz.y) * 0.5f));
    ImGui::TextDisabled("%s", no_img);
    ImGui::EndChild();
  }
  ImGui::SameLine();
  ImGui::BeginGroup();
  if (ImGui::Button("Browse...##thumb", ImVec2(128.0f, 0.0f))) ActionBrowseThumbnail();
  if (ImGui::Button("Capture Viewport", ImVec2(128.0f, 0.0f))) ActionCaptureThumbnail();
  if (ImGui::Button("Clear##thumb", ImVec2(128.0f, 0.0f))) ActionClearThumbnail();
  ImGui::EndGroup();
  if (!proj_.thumbnail_path.empty()) {
    const std::string tlabel = proj_.thumbnail_path == "[viewport]"
                                   ? "Captured from viewport (saves sidecar PNG)"
                                   : PathToUtf8(Utf8ToPath(proj_.thumbnail_path).filename());
    ImGui::TextDisabled("%s", tlabel.c_str());
  }

  ImGui::SeparatorText("Vanilla Fallback (Unmodded Peers)");
  ImGui::SliderInt("Head ID (0-3)", &proj_.fallback_head_id, 0, 3);
  ImGui::TextDisabled("Color: uses the player's character-select choice");

  ImGui::SeparatorText("Import Transform & Scale");
  bool rebake = false;
  rebake |= ImGui::DragFloat("Import Scale", &proj_.import_scale, 0.01f, 0.001f, 100.0f, "%.3f");
  rebake |= ImGui::SliderFloat("Yaw Offset (deg)", &proj_.import_yaw_deg, -180.0f, 180.0f, "%.0f");
  rebake |= ImGui::DragFloat3("Position Offset", proj_.import_offset, 0.01f, -5.0f, 5.0f, "%.2f");
  rebake |= DrawSkeletonAlignmentControls();
  if (ImGui::Button("Auto-Fit to CHAMP1 (Scale & Ground)")) {
    AutoFitToChamp1(proj_);
    preview_->InvalidateMeshes();
    SetStatus("Auto-fit scale and floor alignment to CHAMP1.");
  }
  if (rebake) {
    RebakeAllMeshes(proj_);
    preview_->InvalidateMeshes();
  }
  ImGui::Checkbox("Inherit Game Tier Scale", &proj_.inherit_game_scale);
  if (!proj_.inherit_game_scale) {
    ImGui::DragFloat("Scale Override", &proj_.scale_override, 0.01f, 0.1f, 5.0f);
  }

  ImGui::SeparatorText("Evolution");
  const char* evo_modes[3] = {"Multi-FBX", "Blend Shapes", "Mixed"};
  ImGui::Combo("Mode", &proj_.evolution_mode, evo_modes, 3);
  ImGui::SliderFloat("Morph Blend Sec", &proj_.morph_transition_sec, 0.0f, 2.0f, "%.2f s");

  ImGui::SeparatorText("Textures & Co-op P2P");
  const int dims[5] = {256, 512, 1024, 2048, 4096};
  const char* dim_labels[5] = {"256", "512", "1024", "2048", "4096"};
  int cur_di = 2;
  for (int i = 0; i < 5; ++i) if (proj_.tex_max_dim == dims[i]) cur_di = i;
  if (ImGui::Combo("Max Texture Dim", &cur_di, dim_labels, 5)) proj_.tex_max_dim = dims[cur_di];
  const char* quals[3] = {"Fast", "Balanced", "High (slow)"};
  ImGui::Combo("BCn Quality", &proj_.tex_quality, quals, 3);
  ImGui::Checkbox("Allow P2P Share (Co-op)", &proj_.allow_p2p_share);
  ImGui::Checkbox("Export Unused Blend Shapes", &proj_.include_unused_morphs);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Ignored by Export P2P (compact mode always strips unused blend shapes).");
  }
  if (ImGui::Button("Apply P2P Preset (512)", ImVec2(-1.0f, 0.0f))) {
    ApplyCompactP2pPreset(proj_);
    SetStatus("Applied compact P2P preset (512px, Balanced, P2P enabled).");
  }
  if (!proj_.sources.empty()) {
    const P2pBudgetCheck chk = CheckP2pReadiness(proj_, /*compact_mode=*/true);
    ImGui::TextColored(chk.ok ? ImVec4(0.32f, 0.82f, 0.50f, 1.0f)
                              : ImVec4(0.95f, 0.50f, 0.30f, 1.0f),
                       "Compact P2P: %s  (~%.2f / 12.00 MiB)",
                       chk.ok ? "Ready" : "Over Limit",
                       static_cast<double>(chk.est_archive_bytes) / (1024.0 * 1024.0));
    ImGui::TextDisabled("  Max %u verts | %u tris | %u morphs | %u deltas",
                        chk.max_verts, chk.max_tris, chk.max_morphs, chk.max_deltas);
    for (const auto& w : chk.warnings) {
      ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.25f, 1.0f), "  ! %s", w.c_str());
    }
  }

  if (has_export_report_) {
    ImGui::SeparatorText("Last Export");
    const float frac = std::min(1.0f, static_cast<float>(last_report_.archive_bytes) /
                                          static_cast<float>(last_report_.p2p_cap_bytes));
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                          last_report_.fits_p2p_cap ? ImVec4(0.22f, 0.72f, 0.42f, 1.0f)
                                                    : ImVec4(0.92f, 0.34f, 0.25f, 1.0f));
    char cap_lbl[64];
    std::snprintf(cap_lbl, sizeof(cap_lbl), "%.2f / 12.00 MiB P2P budget",
                  static_cast<double>(last_report_.archive_bytes) / (1024.0 * 1024.0));
    ImGui::ProgressBar(frac, ImVec2(-1.0f, 18.0f), cap_lbl);
    ImGui::PopStyleColor();
    ImGui::TextDisabled("SHA-256: %.20s...", last_report_.sha256_hex.c_str());
  }
}

void AgentBuilderUI::TabSources() {
  if (ImGui::Button("+ Add FBX Model", ImVec2(-1.0f, 0.0f))) ActionAddFbx();
  ImGui::Spacing();
  if (proj_.sources.empty()) {
    ImGui::TextDisabled("No FBX files imported yet.\nDrop an .fbx onto the window or click Add.");
    return;
  }
  for (int i = 0; i < static_cast<int>(proj_.sources.size()); ++i) {
    const auto& s = proj_.sources[i];
    size_t vsum = 0, tsum = 0, msum = 0;
    for (const auto& m : s.data.meshes) {
      vsum += m.raw_vertices.size();
      tsum += m.indices.size() / 3u;
      msum += m.morphs.size();
    }
    ImGui::PushID(i);
    const bool sel = (selected_source_ == i);
    if (ImGui::Selectable(s.data.display_name.c_str(), sel)) selected_source_ = i;
    ImGui::TextDisabled("  %zu mesh | %zu verts | %zu tris | %zu bones | %zu morphs",
                        s.data.meshes.size(), vsum, tsum, s.data.bones.size(), msum);
    if (ImGui::SmallButton("Remove")) {
      RemoveFbxSource(proj_, i);
      selected_source_ = std::max(0, selected_source_ - 1);
      preview_->InvalidateMeshes();
      ImGui::PopID();
      break;
    }
    ImGui::Separator();
    ImGui::PopID();
  }
}

void AgentBuilderUI::TabLevels() {
  if (proj_.sources.empty()) {
    ImGui::TextDisabled("Import an FBX source first.");
    return;
  }
  if (ImGui::Button("Copy Active Tier -> All")) {
    const auto copy = proj_.levels[opts_.active_tier].parts;
    for (int t = 0; t < 5; ++t) proj_.levels[t].parts = copy;
    SetStatus("Copied tier parts to L1-L5.");
  }
  ImGui::SameLine();
  if (ImGui::Button("Auto L1-L5")) {
    for (int t = 0; t < 5; ++t) proj_.levels[t].parts.clear();
    AssignDefaultsToEmptyLevels(proj_);
    AutoInferEvolutionMode(proj_);
    SetStatus("Auto-assigned sources across L1-L5.");
  }

  ImGui::SeparatorText("Active Tier Parts");
  auto& lvl = proj_.levels[opts_.active_tier];
  ImGui::Text("Editing Level L%d", opts_.active_tier + 1);

  for (int pi = 0; pi < static_cast<int>(lvl.parts.size()); ++pi) {
    auto& part = lvl.parts[pi];
    ImGui::PushID(pi);
    ImGui::Checkbox("##vis", &part.visible);
    ImGui::SameLine();
    std::string label = "Invalid mesh";
    if (part.source_idx >= 0 && part.source_idx < static_cast<int>(proj_.sources.size())) {
      const auto& src = proj_.sources[part.source_idx];
      if (part.mesh_idx >= 0 && part.mesh_idx < static_cast<int>(src.data.meshes.size())) {
        label = src.data.display_name + " / " + src.data.meshes[part.mesh_idx].display_name;
      }
    }
    ImGui::TextUnformatted(label.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("X")) {
      lvl.parts.erase(lvl.parts.begin() + pi);
      ImGui::PopID();
      break;
    }

    // Authored morph weights for this part at this tier.
    if (part.source_idx >= 0 && part.source_idx < static_cast<int>(proj_.sources.size())) {
      const auto& src = proj_.sources[part.source_idx];
      if (part.mesh_idx >= 0 && part.mesh_idx < static_cast<int>(src.baked_meshes.size())) {
        const auto& morphs = src.baked_meshes[part.mesh_idx].morphs;
        if (!morphs.empty() && ImGui::TreeNode("Morph Weights")) {
          for (const auto& mt : morphs) {
            float cur_w = 0.0f;
            int found = -1;
            for (int wi = 0; wi < static_cast<int>(part.morph_weights.size()); ++wi) {
              if (part.morph_weights[wi].target_id == mt.target_id) {
                cur_w = part.morph_weights[wi].weight;
                found = wi;
                break;
              }
            }
            if (ImGui::SliderFloat(mt.name.c_str(), &cur_w, 0.0f, 1.0f, "%.2f")) {
              if (found >= 0) part.morph_weights[found].weight = cur_w;
              else part.morph_weights.push_back(LevelMorphWeight{mt.target_id, cur_w});
              opts_.override_morphs = false;
            }
          }
          ImGui::TreePop();
        }
      }
    }
    ImGui::Separator();
    ImGui::PopID();
  }

  if (ImGui::TreeNode("+ Add Mesh to This Tier")) {
    for (int si = 0; si < static_cast<int>(proj_.sources.size()); ++si) {
      for (int mi = 0; mi < static_cast<int>(proj_.sources[si].data.meshes.size()); ++mi) {
        const std::string lbl = proj_.sources[si].data.display_name + " / " +
                                proj_.sources[si].data.meshes[mi].display_name;
        if (ImGui::Selectable(lbl.c_str())) {
          lvl.parts.push_back(LevelPartEntry{si, mi, "body", true, {}});
        }
      }
    }
    ImGui::TreePop();
  }
}

void AgentBuilderUI::TabMaterials() {
  if (proj_.materials.empty()) {
    ImGui::TextDisabled("No materials yet.");
    return;
  }
  selected_mat_ = std::clamp(selected_mat_, 0, static_cast<int>(proj_.materials.size()) - 1);
  if (ImGui::BeginCombo("Material", proj_.materials[selected_mat_].display_name.c_str())) {
    for (int i = 0; i < static_cast<int>(proj_.materials.size()); ++i) {
      if (ImGui::Selectable(proj_.materials[i].display_name.c_str(), selected_mat_ == i)) {
        selected_mat_ = i;
      }
    }
    ImGui::EndCombo();
  }

  auto& m = proj_.materials[selected_mat_];
  const char* shading_modes[2] = {"Standard", "Toon"};
  ImGui::Combo("Shading Mode", &m.shading_mode, shading_modes, 2);
  const char* alpha_modes[3] = {"Opaque", "Cutout (Alpha Mask)", "Transparent (Alpha Blend)"};
  ImGui::Combo("Alpha Mode", &m.alpha_mode, alpha_modes, 3);
  if (m.alpha_mode == 1) ImGui::SliderFloat("Alpha Cutoff", &m.alpha_cutoff, 0.0f, 1.0f, "%.2f");
  if (m.alpha_mode == 2) ImGui::SliderFloat("Opacity", &m.alpha_scale, 0.0f, 1.0f, "%.2f");
  ImGui::Checkbox("Double-Sided", &m.double_sided);
  ImGui::SliderFloat("Emissive Gain", &m.emissive_intensity, 0.0f, 5.0f, "%.2f");
  ImGui::Checkbox("Tint Emissive w/ Agent Color", &m.emissive_tint_with_agent);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Recolors the emissive mask using the active in-game agent color preset\n(preserves mask brightness via max RGB channel).");
  }
  const char* tints[3] = {"None", "Mask R (game tint)", "Full Override"};
  ImGui::Combo("Tint Policy", &m.tint_policy, tints, 3);
  if (ImGui::Checkbox("Flip Normal Y (OpenGL->DX)", &m.flip_normal_y)) {
    preview_->InvalidateTextures();
  }
  if (m.shading_mode == 1) {
    ImGui::Spacing();
    ImGui::SeparatorText("Toon Shading");
    ImGui::ColorEdit3("Shadow Tint", m.shadow_color);
    ImGui::SliderFloat("Shadow Threshold", &m.shadow_threshold, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("Shadow Softness", &m.shadow_softness, 0.005f, 0.5f, "%.3f");
    ImGui::ColorEdit3("Rim Color", m.rim_color);
    ImGui::SliderFloat("Rim Strength", &m.rim_strength, 0.0f, 2.0f, "%.2f");
    ImGui::SliderFloat("Rim Sharpness", &m.rim_power, 1.0f, 16.0f, "%.1f");
    ImGui::SliderFloat("Spec Strength", &m.spec_strength, 0.0f, 2.0f, "%.2f");
    ImGui::SliderFloat("Spec Smoothness", &m.spec_smoothness, 0.05f, 0.99f, "%.2f");
    if (m.alpha_mode != 2) {
      ImGui::Checkbox("Outline", &m.outline_enable);
      if (m.outline_enable) {
        ImGui::SliderFloat("Outline Width (m)", &m.outline_width, 0.0002f, 0.015f, "%.4f");
        ImGui::ColorEdit3("Outline Color", m.outline_color);
      }
    }
    if (ImGui::Button("Apply Toon Settings to All Materials", ImVec2(-1.0f, 0.0f))) {
      for (auto& om : proj_.materials) {
        om.shading_mode = m.shading_mode;
        std::memcpy(om.shadow_color, m.shadow_color, sizeof(om.shadow_color));
        om.shadow_threshold = m.shadow_threshold;
        om.shadow_softness = m.shadow_softness;
        std::memcpy(om.rim_color, m.rim_color, sizeof(om.rim_color));
        om.rim_strength = m.rim_strength;
        om.rim_power = m.rim_power;
        om.spec_strength = m.spec_strength;
        om.spec_smoothness = m.spec_smoothness;
        om.outline_enable = m.outline_enable;
        om.outline_width = m.outline_width;
        std::memcpy(om.outline_color, m.outline_color, sizeof(om.outline_color));
      }
      SetStatus("Applied toon settings to all materials.");
    }
  }

  ImGui::Spacing();
  ImGui::SeparatorText("Texture Slots");
  if (ImGui::Button("Auto-Find Textures in Folder...", ImVec2(-1.0f, 0.0f))) {
    const std::string picked_dir =
        PickFolderDialog(hwnd_, L"Select folder containing textures (e.g. Recolor or Materials)");
    if (!picked_dir.empty()) {
      try {
        const fs::path root = Utf8ToPath(picked_dir);
        std::error_code ec;
        std::vector<fs::path> files;
        fs::recursive_directory_iterator it(
            root, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        size_t scanned = 0u;
        constexpr size_t kMaxScanEntries = 200000u;
        while (!ec && it != end && scanned < kMaxScanEntries) {
          ++scanned;
          std::error_code entry_ec;
          const fs::path p = it->path();
          if (it->is_regular_file(entry_ec) && !entry_ec) {
            const std::string ext = ToLowerAscii(PathToUtf8(p.extension()));
            if (ext == ".png" || ext == ".tga" || ext == ".jpg" || ext == ".jpeg" ||
                ext == ".bmp" || ext == ".dds") {
              files.push_back(p);
            }
          }
          it.increment(ec);
          if (ec) {
            // Skip transient/unreadable sub-entries rather than aborting the whole scan.
            ec.clear();
            break;
          }
        }
        auto match_by_fname = [&](const std::string& ref_path) -> std::string {
          if (ref_path.empty()) return {};
          const std::string want = ToLowerAscii(PathToUtf8(Utf8ToPath(ref_path).filename()));
          for (const auto& f : files) {
            const std::string fn = ToLowerAscii(PathToUtf8(f.filename()));
            if (fn == want) return PathToUtf8(f);
          }
          return {};
        };
        auto match_by_mat_stem = [&](const std::string& mat_name, int kind) -> std::string {
          // kind: 0=albedo, 1=normal, 2=mask
          std::string mn = mat_name;
          if (auto dot = mn.find('.'); dot != std::string::npos) mn = mn.substr(0, dot);
          mn = ToLowerAscii(std::move(mn));
          if (mn.size() < 3) return {};
          for (const auto& f : files) {
            const std::string fn = ToLowerAscii(PathToUtf8(f.stem()));
            const bool is_nrm = (fn.find("normal") != std::string::npos || fn.find("_nrm") != std::string::npos);
            const bool is_mask = (fn.find("_mask") != std::string::npos || fn.find("tintmask") != std::string::npos ||
                                  fn.find("colormask") != std::string::npos);
            const bool is_ao = (fn.find("_ao") != std::string::npos || fn.find("mixed_ao") != std::string::npos);
            const bool is_copy = (fn.find(" copy") != std::string::npos);
            if (is_ao || is_copy) continue;
            if (kind == 0 && (is_nrm || is_mask)) continue;
            if (kind == 1 && !is_nrm) continue;
            if (kind == 2 && !is_mask) continue;
            if (fn.find(mn) != std::string::npos) return PathToUtf8(f);
          }
          return {};
        };
        size_t loaded = 0u;
        size_t failed = 0u;
        std::string err;
        for (auto& pm : proj_.materials) {
          if (pm.albedo_img.pixels.empty()) {
            std::string found = match_by_fname(pm.albedo_path);
            if (found.empty()) found = match_by_mat_stem(pm.display_name, 0);
            if (!found.empty()) {
              if (ReloadMaterialTexture(pm, TexUsage::kAlbedo, found, err)) ++loaded;
              else ++failed;
            }
          }
          if (pm.normal_img.pixels.empty()) {
            std::string found = match_by_fname(pm.normal_path);
            if (found.empty()) found = match_by_mat_stem(pm.display_name, 1);
            if (!found.empty()) {
              if (ReloadMaterialTexture(pm, TexUsage::kNormal, found, err)) ++loaded;
              else ++failed;
            }
          }
          if (pm.mask_img.pixels.empty()) {
            std::string found = match_by_fname(pm.mask_path);
            if (found.empty()) found = match_by_mat_stem(pm.display_name, 2);
            if (!found.empty()) {
              if (ReloadMaterialTexture(pm, TexUsage::kMask, found, err)) ++loaded;
              else ++failed;
            }
          }
          if (pm.emissive_img.pixels.empty()) {
            std::string found = match_by_fname(pm.emissive_path);
            if (!found.empty()) {
              if (ReloadMaterialTexture(pm, TexUsage::kEmissive, found, err)) ++loaded;
              else ++failed;
            }
          }
        }
        if (loaded > 0u) {
          preview_->InvalidateTextures();
          std::string msg = "Auto-loaded " + std::to_string(loaded) + " texture(s) from folder";
          if (failed > 0u) msg += " (" + std::to_string(failed) + " skipped/unreadable)";
          SetStatus(msg + ".");
        } else if (failed > 0u) {
          SetStatus("Found matching textures, but failed to decode (" + err + ").", true);
        } else {
          SetStatus("No matching textures found in selected folder.", true);
        }
      } catch (const std::exception& ex) {
        SetStatus(std::string("Folder texture scan error: ") + ex.what(), true);
      }
    }
  }
  auto tex_row = [&](const char* label, TexUsage u, std::string& path_ref, const RgbaImage& img) {
    ImGui::PushID(label);
    ImGui::Spacing();
    const float box_sz = 64.0f;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + box_sz, p0.y + box_sz);
    const bool clicked = ImGui::InvisibleButton("##tex_box", ImVec2(box_sz, box_sz));
    const bool hovered = ImGui::IsItemHovered();
    tex_drop_rects_.push_back(TexDropRect{selected_mat_, u, label, p0.x, p0.y, p1.x, p1.y});

    const D3D12_GPU_DESCRIPTOR_HANDLE srv =
        !img.pixels.empty() ? preview_->GetMaterialTexGpuHandle(selected_mat_, u)
                            : D3D12_GPU_DESCRIPTOR_HANDLE{0};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, p1, IM_COL32(30, 31, 41, 255), 4.0f);
    if (srv.ptr != 0) {
      dl->AddImage(static_cast<ImTextureID>(srv.ptr),
                   ImVec2(p0.x + 2.0f, p0.y + 2.0f),
                   ImVec2(p1.x - 2.0f, p1.y - 2.0f));
    } else {
      const ImVec2 mid(p0.x + box_sz * 0.5f, p0.y + box_sz * 0.5f);
      const ImU32 plus_col = hovered ? IM_COL32(189, 147, 249, 255)
                                     : IM_COL32(98, 114, 164, 255);
      dl->AddLine(ImVec2(mid.x - 9.0f, mid.y), ImVec2(mid.x + 9.0f, mid.y), plus_col, 2.0f);
      dl->AddLine(ImVec2(mid.x, mid.y - 9.0f), ImVec2(mid.x, mid.y + 9.0f), plus_col, 2.0f);
    }
    const ImU32 brd_col = hovered ? IM_COL32(189, 147, 249, 255) : IM_COL32(68, 71, 90, 255);
    dl->AddRect(p0, p1, brd_col, 4.0f, 0, hovered ? 2.0f : 1.0f);

    if (hovered) {
      ImGui::BeginTooltip();
      if (srv.ptr != 0) {
        ImGui::Image(static_cast<ImTextureID>(srv.ptr), ImVec2(192.0f, 192.0f));
        ImGui::Spacing();
      }
      if (!path_ref.empty()) ImGui::TextUnformatted(path_ref.c_str());
      ImGui::TextDisabled("Click to browse or drag & drop image onto box");
      ImGui::EndTooltip();
    }
    if (clicked) {
      const std::string p = OpenFileDialog(
          hwnd_, L"Images (*.png;*.tga;*.jpg;*.bmp;*.dds)\0*.png;*.tga;*.jpg;*.jpeg;*.bmp;*.dds\0",
          L"Select Texture");
      if (!p.empty()) {
        std::string err;
        if (ReloadMaterialTexture(m, u, p, err)) preview_->InvalidateTextures();
        else SetStatus(err, true);
      }
    }

    ImGui::SameLine(0.0f, 12.0f);
    ImGui::BeginGroup();
    const std::string fname =
        path_ref.empty() ? "(none — drop or click box)" : PathToUtf8(Utf8ToPath(path_ref).filename());
    ImGui::TextUnformatted(label);
    ImGui::SameLine();
    if (img.width > 0) {
      ImGui::TextDisabled("(%ux%u)", img.width, img.height);
    } else if (!path_ref.empty()) {
      ImGui::TextColored(ImVec4(1.0f, 0.722f, 0.424f, 1.0f), "(missing!)");
    }
    ImGui::TextDisabled("%s", fname.c_str());
    if (u == TexUsage::kAlbedo) {
      if (ImGui::Checkbox("Alpha Is Transparency", &m.alpha_is_transparency)) {
        preview_->InvalidateTextures();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Bleeds edge colors into transparent (A=0) pixels and uses alpha-weighted\n"
                          "resizing/mipmaps to prevent dark or white halos around edges.");
      }
      if (ImGui::Checkbox("Invert Alpha", &m.invert_alpha)) {
        preview_->InvalidateTextures();
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Flips the Albedo alpha channel (A = 1 - A) before edge bleeding,\n"
                          "preview, and DDS export.");
      }
    }
    if (!path_ref.empty() || !img.pixels.empty()) {
      if (u == TexUsage::kAlbedo) ImGui::SameLine();
      if (ImGui::SmallButton("Clear")) {
        std::string err;
        ReloadMaterialTexture(m, u, "", err);
        if (u == TexUsage::kAlbedo) {
          m.alpha_is_transparency = false;
          m.invert_alpha = false;
        }
        preview_->InvalidateTextures();
      }
    }
    ImGui::EndGroup();
    ImGui::Separator();
    ImGui::PopID();
  };
  tex_row("Albedo", TexUsage::kAlbedo, m.albedo_path, m.albedo_img);
  tex_row("Normal", TexUsage::kNormal, m.normal_path, m.normal_img);
  tex_row("Mask", TexUsage::kMask, m.mask_path, m.mask_img);
  tex_row("Emissive", TexUsage::kEmissive, m.emissive_path, m.emissive_img);
}

void AgentBuilderUI::ActionSaveBoneMap(FbxSourceEntry& src) {
  const std::string p = SaveFileDialog(
      hwnd_, L"Bone Map Preset (*.bonemap.json)\0*.bonemap.json\0JSON (*.json)\0*.json\0",
      L"json", SlugFile(src.data.display_name) + ".bonemap.json", L"Save Bone Map Preset");
  if (p.empty()) return;
  nlohmann::json j;
  j["format"] = "agentbuilder_bonemap_v1";
  j["fold_twist_bones"] = src.data.bone_map.fold_twist_bones;
  j["fold_fingers_to_hand"] = src.data.bone_map.fold_fingers_to_hand;
  j["protect_root_and_prop"] = src.data.bone_map.protect_root_and_prop;
  nlohmann::json map_obj = nlohmann::json::object();
  for (size_t i = 0; i < src.data.bones.size(); ++i) {
    if (src.data.bone_map.src_to_champ1[i] >= 0) {
      map_obj[src.data.bones[i].name] = src.data.bone_map.src_to_champ1[i];
    }
  }
  j["mappings"] = std::move(map_obj);
  std::ofstream ofs(Utf8ToPath(p), std::ios::binary | std::ios::trunc);
  if (!ofs.is_open()) {
    SetStatus("Failed saving bone map: " + p, true);
    return;
  }
  ofs << j.dump(2);
  SetStatus("Saved bone map: " + PathToUtf8(Utf8ToPath(p).filename()));
}

void AgentBuilderUI::ActionLoadBoneMap(FbxSourceEntry& src) {
  const std::string p = OpenFileDialog(
      hwnd_, L"Bone Map Preset (*.json)\0*.json\0All Files\0*.*\0", L"Load Bone Map Preset");
  if (p.empty()) return;
  std::ifstream ifs(Utf8ToPath(p), std::ios::binary);
  if (!ifs.is_open()) {
    SetStatus("Failed opening bone map: " + p, true);
    return;
  }
  nlohmann::json j = nlohmann::json::parse(ifs, nullptr, false);
  if (j.is_discarded() || !j.is_object() || !j.contains("mappings") || !j["mappings"].is_object()) {
    SetStatus("Invalid bone map JSON.", true);
    return;
  }
  try {
    src.data.bone_map.fold_twist_bones =
        j.value("fold_twist_bones", src.data.bone_map.fold_twist_bones);
    src.data.bone_map.fold_fingers_to_hand =
        j.value("fold_fingers_to_hand", src.data.bone_map.fold_fingers_to_hand);
    src.data.bone_map.protect_root_and_prop =
        j.value("protect_root_and_prop", src.data.bone_map.protect_root_and_prop);
  } catch (const nlohmann::json::exception& ex) {
    SetStatus(std::string("Invalid bone map JSON field: ") + ex.what(), true);
    return;
  }
  std::fill(src.data.bone_map.src_to_champ1.begin(), src.data.bone_map.src_to_champ1.end(), -1);
  size_t applied = 0u;
  const auto& mp = j["mappings"];
  for (size_t i = 0; i < src.data.bones.size(); ++i) {
    auto it = mp.find(src.data.bones[i].name);
    if (it != mp.end() && it->is_number_integer()) {
      const int target = it->get<int>();
      if (target >= 0 && target < static_cast<int>(kChamp1BoneCount)) {
        src.data.bone_map.src_to_champ1[i] = target;
        ++applied;
      }
    }
  }
  RebakeAllMeshes(proj_);
  preview_->InvalidateMeshes();
  SetStatus("Loaded bone map: " + std::to_string(applied) + " bones matched.");
}

bool AgentBuilderUI::DrawSkeletonAlignmentControls() {
  bool rebake = false;
  rebake |= ImGui::Checkbox("Preserve Proportions (Anti-Warp)", &proj_.preserve_proportions);
  rebake |= ImGui::Checkbox("Retarget Arms to CHAMP1 Rest", &proj_.retarget_arms_to_champ1);
  rebake |= ImGui::Checkbox("Retarget Legs to CHAMP1 Rest", &proj_.retarget_legs_to_champ1);
  rebake |= ImGui::Checkbox("Auto-Resize Arms & Legs (Match Length)", &proj_.retarget_limb_lengths);
  rebake |= ImGui::Checkbox("Auto-Resize Spine (Match Length)", &proj_.retarget_spine_length);
  if (ImGui::TreeNode("Manual Skeleton Alignment")) {
    auto& a = proj_.manual_pose_align;
    rebake |= ImGui::SliderFloat("Spine Length", &a.spine_length_scale, 0.60f, 1.45f, "%.2fx");
    rebake |= ImGui::SliderFloat("Arm Spread (deg)", &a.arm_spread_deg, -45.0f, 45.0f, "%.1f");
    rebake |= ImGui::SliderFloat("Arm Forward/Back", &a.arm_pitch_deg, -45.0f, 45.0f, "%.1f");
    rebake |= ImGui::SliderFloat("Leg Spread (deg)", &a.leg_spread_deg, -30.0f, 30.0f, "%.1f");
    rebake |= ImGui::SliderFloat("Leg Forward/Back", &a.leg_pitch_deg, -30.0f, 30.0f, "%.1f");
    rebake |= ImGui::SliderFloat("Knee Bend (deg)", &a.knee_bend_deg, -30.0f, 45.0f, "%.1f");
    rebake |= ImGui::SliderFloat("Foot Toe-Out (deg)", &a.foot_yaw_deg, -30.0f, 30.0f, "%.1f");
    if (ImGui::SmallButton("Reset Alignment")) {
      a = ManualPoseAlign{};
      rebake = true;
    }
    ImGui::TreePop();
  }
  return rebake;
}

void AgentBuilderUI::DrawBoneSilhouette(const FbxSourceEntry& src) {
  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const float cw = std::max(240.0f, avail.x);
  const float ch = bone_canvas_h_;
  ImGui::BeginChild("##avatar_canvas", ImVec2(cw, ch),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const float w = ImGui::GetContentRegionAvail().x;
  const float h = std::max(80.0f, ImGui::GetContentRegionAvail().y);

  // Aspect-locked centered rect so widening the inspector never stretches the mannequin.
  const float target_aspect = (bone_avatar_view_ == 0) ? 1.02f : 1.0f;
  float draw_w = h * target_aspect;
  float draw_h = h;
  if (draw_w > w) {
    draw_w = w;
    draw_h = w / target_aspect;
  }
  const float x0 = origin.x + (w - draw_w) * 0.5f;
  const float y0 = origin.y + (h - draw_h) * 0.5f;

  // Solid Dracula mannequin silhouette (Body / Head / Hands) using a seamless
  // two-pass outline (edge pass then fill pass with rounded end-caps).
  const ImU32 sil_fill = IM_COL32(48, 52, 68, 255);
  const ImU32 sil_edge = IM_COL32(98, 114, 164, 255);
  const ImU32 lbl_col = IM_COL32(139, 233, 253, 210);
  auto pt = [&](float nx, float ny) { return ImVec2(x0 + nx * draw_w, y0 + ny * draw_h); };

  auto draw_capsule_pass = [&](const std::vector<std::tuple<ImVec2, ImVec2, float>>& caps,
                               ImU32 col, float expand) {
    for (const auto& [a, b, th] : caps) {
      const float t = th + expand;
      dl->AddLine(a, b, col, t);
      dl->AddCircleFilled(a, t * 0.5f, col, 16);
      dl->AddCircleFilled(b, t * 0.5f, col, 16);
    }
  };

  if (bone_avatar_view_ == 0) {
    const float head_r = std::max(8.0f, draw_h * 0.068f);
    const float arm_w = std::max(7.0f, draw_h * 0.056f);
    const float leg_w = std::max(9.0f, draw_h * 0.072f);
    const float edge_exp = 3.0f;
    std::vector<std::tuple<ImVec2, ImVec2, float>> caps = {
        {pt(0.50f, 0.16f), pt(0.50f, 0.23f), head_r * 0.72f},  // neck
        {pt(0.34f, 0.26f), pt(0.22f, 0.38f), arm_w},           // R upper arm
        {pt(0.22f, 0.38f), pt(0.13f, 0.49f), arm_w * 0.84f},   // R forearm
        {pt(0.66f, 0.26f), pt(0.78f, 0.38f), arm_w},           // L upper arm
        {pt(0.78f, 0.38f), pt(0.87f, 0.49f), arm_w * 0.84f},   // L forearm
        {pt(0.42f, 0.55f), pt(0.40f, 0.73f), leg_w},           // R thigh
        {pt(0.40f, 0.73f), pt(0.39f, 0.89f), leg_w * 0.82f},   // R shin
        {pt(0.39f, 0.89f), pt(0.34f, 0.94f), leg_w * 0.62f},   // R foot
        {pt(0.58f, 0.55f), pt(0.60f, 0.73f), leg_w},           // L thigh
        {pt(0.60f, 0.73f), pt(0.61f, 0.89f), leg_w * 0.82f},   // L shin
        {pt(0.61f, 0.89f), pt(0.66f, 0.94f), leg_w * 0.62f},   // L foot
    };
    const ImVec2 t0 = pt(0.40f, 0.22f), t1 = pt(0.60f, 0.55f);
    const float tr = draw_h * 0.045f;
    // Edge pass
    draw_capsule_pass(caps, sil_edge, edge_exp);
    dl->AddRectFilled(ImVec2(t0.x - 1.5f, t0.y - 1.5f), ImVec2(t1.x + 1.5f, t1.y + 1.5f),
                      sil_edge, tr + 1.5f);
    dl->AddCircleFilled(pt(0.50f, 0.10f), head_r + 1.5f, sil_edge, 24);
    // Fill pass
    draw_capsule_pass(caps, sil_fill, 0.0f);
    dl->AddRectFilled(t0, t1, sil_fill, tr);
    dl->AddCircleFilled(pt(0.50f, 0.10f), head_r, sil_fill, 24);
    dl->AddText(ImVec2(origin.x + 2.0f, origin.y), lbl_col, "R (Front)");
    dl->AddText(ImVec2(origin.x + w - 12.0f, origin.y), lbl_col, "L");
  } else if (bone_avatar_view_ == 1) {
    const float head_r = std::max(18.0f, draw_h * 0.19f);
    const ImVec2 n0 = pt(0.43f, 0.53f), n1 = pt(0.57f, 0.75f);
    const ImVec2 s0 = pt(0.24f, 0.73f), s1 = pt(0.76f, 0.94f);
    dl->AddRectFilled(ImVec2(s0.x - 1.5f, s0.y - 1.5f), ImVec2(s1.x + 1.5f, s1.y + 1.5f),
                      sil_edge, draw_h * 0.06f);
    dl->AddRectFilled(ImVec2(n0.x - 1.5f, n0.y - 1.5f), ImVec2(n1.x + 1.5f, n1.y + 1.5f),
                      sil_edge, draw_h * 0.03f);
    dl->AddCircleFilled(pt(0.50f, 0.36f), head_r + 1.5f, sil_edge, 28);
    dl->AddRectFilled(s0, s1, sil_fill, draw_h * 0.055f);
    dl->AddRectFilled(n0, n1, sil_fill, draw_h * 0.025f);
    dl->AddCircleFilled(pt(0.50f, 0.36f), head_r, sil_fill, 28);
    dl->AddText(ImVec2(origin.x + 2.0f, origin.y), lbl_col, "Head / Neck");
  } else {
    const bool is_left = (bone_avatar_view_ == 2);
    auto hp = [&](float nx, float ny) { return pt(is_left ? nx : (1.0f - nx), ny); };
    const float fw = std::max(9.0f, draw_h * 0.072f);
    const float palm_w = std::max(14.0f, draw_h * 0.11f);
    const float edge_exp = 3.0f;

    // Slight palm polygon matching finger base knuckles so the hand silhouette connects cleanly.
    const ImVec2 palm_pts[5] = {
        hp(0.37f, 0.84f), hp(0.29f, 0.69f), hp(0.35f, 0.50f),
        hp(0.73f, 0.52f), hp(0.65f, 0.84f),
    };
    std::vector<std::tuple<ImVec2, ImVec2, float>> fingers = {
        // Wrist cuff
        {hp(0.50f, 0.80f), hp(0.50f, 0.90f), palm_w * 1.65f},
        // Thumb
        {hp(0.41f, 0.78f), hp(0.27f, 0.68f), fw * 1.25f},
        {hp(0.27f, 0.68f), hp(0.19f, 0.53f), fw * 1.05f},
        {hp(0.19f, 0.53f), hp(0.14f, 0.38f), fw * 0.90f},
        // Index
        {hp(0.40f, 0.62f), hp(0.38f, 0.52f), fw * 1.02f},
        {hp(0.38f, 0.52f), hp(0.36f, 0.34f), fw * 0.92f},
        {hp(0.36f, 0.34f), hp(0.35f, 0.18f), fw * 0.80f},
        // Middle
        {hp(0.52f, 0.62f), hp(0.53f, 0.50f), fw * 1.04f},
        {hp(0.53f, 0.50f), hp(0.53f, 0.30f), fw * 0.94f},
        {hp(0.53f, 0.30f), hp(0.53f, 0.13f), fw * 0.82f},
        // Ring (shared with Pinky in CHAMP1 rig)
        {hp(0.64f, 0.64f), hp(0.69f, 0.54f), fw * 1.00f},
        {hp(0.69f, 0.54f), hp(0.72f, 0.36f), fw * 0.90f},
        {hp(0.72f, 0.36f), hp(0.74f, 0.21f), fw * 0.78f},
    };
    // Subtle decorative pinky silhouette (paired with Ring in CHAMP1)
    std::vector<std::tuple<ImVec2, ImVec2, float>> pinky = {
        {hp(0.71f, 0.64f), hp(0.78f, 0.56f), fw * 0.78f},
        {hp(0.78f, 0.56f), hp(0.83f, 0.43f), fw * 0.70f},
        {hp(0.83f, 0.43f), hp(0.86f, 0.32f), fw * 0.62f},
    };

    // Pass 1: seamless outer outline
    draw_capsule_pass(pinky, IM_COL32(72, 80, 110, 210), edge_exp);
    draw_capsule_pass(fingers, sil_edge, edge_exp);
    dl->AddConvexPolyFilled(palm_pts, 5, sil_edge);
    for (int i = 0; i < 5; ++i) {
      const ImVec2 a = palm_pts[i], b = palm_pts[(i + 1) % 5];
      dl->AddLine(a, b, sil_edge, 3.0f);
      dl->AddCircleFilled(a, 1.5f, sil_edge, 10);
    }
    // Pass 2: inner solid fill
    draw_capsule_pass(pinky, IM_COL32(39, 42, 56, 255), 0.0f);
    dl->AddConvexPolyFilled(palm_pts, 5, sil_fill);
    draw_capsule_pass(fingers, sil_fill, 0.0f);

    dl->AddText(ImVec2(origin.x + 2.0f, origin.y), lbl_col,
                is_left ? "Left Hand" : "Right Hand");
    dl->AddText(ImVec2(origin.x + 2.0f, origin.y + h - ImGui::GetTextLineHeight()),
                IM_COL32(98, 114, 164, 230), "Ring + Pinky share CHAMP1 slot");
  }

  const AvatarDot* dots = kBodyDots;
  size_t ndots = sizeof(kBodyDots) / sizeof(kBodyDots[0]);
  const AvatarSeg* segs = kBodySegs;
  size_t nsegs = sizeof(kBodySegs) / sizeof(kBodySegs[0]);
  if (bone_avatar_view_ == 1) {
    dots = kHeadDots; ndots = sizeof(kHeadDots) / sizeof(kHeadDots[0]);
    segs = kHeadSegs; nsegs = sizeof(kHeadSegs) / sizeof(kHeadSegs[0]);
  } else if (bone_avatar_view_ == 2) {
    dots = kLeftHandDots; ndots = sizeof(kLeftHandDots) / sizeof(kLeftHandDots[0]);
    segs = kLeftHandSegs; nsegs = sizeof(kLeftHandSegs) / sizeof(kLeftHandSegs[0]);
  } else if (bone_avatar_view_ == 3) {
    dots = kRightHandDots; ndots = sizeof(kRightHandDots) / sizeof(kRightHandDots[0]);
    segs = kRightHandSegs; nsegs = sizeof(kRightHandSegs) / sizeof(kRightHandSegs[0]);
  }

  auto find_dot = [&](int bone) -> const AvatarDot* {
    for (size_t i = 0; i < ndots; ++i) if (dots[i].bone == bone) return &dots[i];
    return nullptr;
  };

  // Draw bone lines
  for (size_t i = 0; i < nsegs; ++i) {
    const AvatarDot* a = find_dot(segs[i].a);
    const AvatarDot* b = find_dot(segs[i].b);
    if (!a || !b) continue;
    int ca = 0, cb = 0;
    const bool ma = FindPrimarySourceForChamp1(src, a->bone, ca) >= 0;
    const bool mb = FindPrimarySourceForChamp1(src, b->bone, cb) >= 0;
    const ImU32 col = (ma && mb) ? IM_COL32(80, 250, 123, 255) : IM_COL32(98, 114, 164, 255);
    dl->AddLine(pt(a->nx, a->ny), pt(b->nx, b->ny), col, (ma && mb) ? 2.5f : 1.5f);
  }

  // Draw clickable bone dots
  const ImVec2 mouse = ImGui::GetMousePos();
  for (size_t i = 0; i < ndots; ++i) {
    const auto& d = dots[i];
    const ImVec2 c = pt(d.nx, d.ny);
    int mcount = 0;
    const int src_idx = FindPrimarySourceForChamp1(src, d.bone, mcount);
    const bool mapped = (src_idx >= 0);
    const bool selected = (selected_champ1_bone_ == d.bone);
    const float r = selected ? 7.5f : (d.required ? 6.2f : 5.2f);

    const float dx = mouse.x - c.x, dy = mouse.y - c.y;
    const bool hovered = (dx * dx + dy * dy <= 11.0f * 11.0f) && ImGui::IsWindowHovered();

    const ImU32 fill = mapped ? IM_COL32(80, 250, 123, 255)
                              : (d.required ? IM_COL32(255, 184, 108, 255)
                                            : IM_COL32(98, 114, 164, 255));
    if (selected) dl->AddCircle(c, r + 3.5f, IM_COL32(189, 147, 249, 255), 20, 2.4f);
    else if (hovered) dl->AddCircle(c, r + 2.5f, IM_COL32(139, 233, 253, 255), 20, 1.8f);
    dl->AddCircleFilled(c, r, fill, 18);
    dl->AddCircle(c, r, IM_COL32(30, 31, 41, 255), 18, 1.4f);

    if (hovered) {
      ImGui::BeginTooltip();
      ImGui::Text("%d: %s  (%s)", d.bone, kChamp1Bones[d.bone].label,
                  d.required ? "Required" : "Optional");
      if (mapped) {
        ImGui::TextColored(ImVec4(0.38f, 0.88f, 0.56f, 1.0f), "-> %s%s",
                           src.data.bones[src_idx].name.c_str(),
                           mcount > 1 ? " (+folded)" : "");
      } else {
        ImGui::TextColored(ImVec4(0.95f, 0.72f, 0.30f, 1.0f), "Unassigned (click to select)");
      }
      ImGui::EndTooltip();
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        selected_champ1_bone_ = d.bone;
      }
    }
  }

  ImGui::EndChild();
  DrawHSplitter("##bone_canvas_split", bone_canvas_h_, 150.0f, 440.0f, false, 232.0f);
}

void AgentBuilderUI::DrawBoneSlotRow(FbxSourceEntry& src, int champ1_idx, bool required,
                                     bool& changed) {
  int mcount = 0;
  const int cur_src = FindPrimarySourceForChamp1(src, champ1_idx, mcount);
  const bool mapped = (cur_src >= 0);
  const bool selected = (selected_champ1_bone_ == champ1_idx);

  ImGui::PushID(1000 + champ1_idx);
  const ImVec4 pip = mapped ? ImVec4(0.28f, 0.84f, 0.48f, 1.0f)
                            : (required ? ImVec4(0.95f, 0.69f, 0.24f, 1.0f)
                                        : ImVec4(0.42f, 0.48f, 0.58f, 1.0f));
  ImGui::TextColored(pip, "*");
  ImGui::SameLine();

  char lbl[64];
  std::snprintf(lbl, sizeof(lbl), "%s%s", kChamp1Bones[champ1_idx].label, required ? "" : "");
  if (ImGui::Selectable(lbl, selected, 0, ImVec2(128.0f, 0.0f))) {
    selected_champ1_bone_ = champ1_idx;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("CHAMP1 #%d (%s)", champ1_idx, required ? "Required core bone" : "Optional");
  }
  ImGui::SameLine();

  const std::string cur_name =
      mapped ? (src.data.bones[cur_src].name + (mcount > 1 ? " (+" + std::to_string(mcount - 1) + ")" : ""))
             : "None";
  ImGui::SetNextItemWidth(-1.0f);
  if (ImGui::BeginCombo("##src", cur_name.c_str())) {
    selected_champ1_bone_ = champ1_idx;
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##bf", "Search source bones...", bone_pick_filter_,
                             sizeof(bone_pick_filter_));
    if (ImGui::Selectable("None (Unassign)", !mapped)) {
      AssignSourceToChamp1(src, -1, champ1_idx);
      changed = true;
    }
    ImGui::Separator();
    for (size_t si = 0; si < src.data.bones.size(); ++si) {
      if (!ContainsIcase(src.data.bones[si].name, bone_pick_filter_)) continue;
      const int32_t owner = src.data.bone_map.src_to_champ1[si];
      std::string item = src.data.bones[si].name;
      if (owner >= 0 && owner != champ1_idx) {
        item += "  [-> " + std::string(kChamp1Bones[owner].label) + "]";
      }
      if (ImGui::Selectable(item.c_str(), cur_src == static_cast<int>(si))) {
        AssignSourceToChamp1(src, static_cast<int>(si), champ1_idx);
        changed = true;
      }
    }
    ImGui::EndCombo();
  }
  ImGui::PopID();
}

void AgentBuilderUI::TabBones() {
  if (proj_.sources.empty()) {
    ImGui::TextDisabled("Import an FBX source first.");
    return;
  }
  selected_source_ = std::clamp(selected_source_, 0, static_cast<int>(proj_.sources.size()) - 1);
  auto& src = proj_.sources[selected_source_];

  // Required core bone readiness banner (Unity Avatar validity feel).
  int core_mapped = 0;
  std::string missing;
  for (int cb : kCoreChamp1Bones) {
    int cnt = 0;
    if (FindPrimarySourceForChamp1(src, cb, cnt) >= 0) {
      ++core_mapped;
    } else {
      if (!missing.empty()) missing += ", ";
      missing += kChamp1Bones[cb].label;
    }
  }
  const int core_total = static_cast<int>(sizeof(kCoreChamp1Bones) / sizeof(kCoreChamp1Bones[0]));
  const bool all_core_ok = (core_mapped == core_total);
  ImGui::TextColored(all_core_ok ? ImVec4(0.32f, 0.84f, 0.50f, 1.0f)
                                 : ImVec4(0.95f, 0.68f, 0.25f, 1.0f),
                     "Core Bones: %d / %d Mapped%s", core_mapped, core_total,
                     all_core_ok ? "  [Ready]" : "");
  if (!all_core_ok && ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Missing: %s", missing.c_str());
  }

  // Action bar
  bool changed = false;
  if (ImGui::SmallButton("Auto-Map")) {
    src.data.bone_map = AutoMapBones(src.data.bones);
    changed = true;
    SetStatus("Auto-mapped bones for " + src.data.display_name + ".");
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Clear")) {
    std::fill(src.data.bone_map.src_to_champ1.begin(), src.data.bone_map.src_to_champ1.end(), -1);
    changed = true;
    SetStatus("Cleared bone mappings.");
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Save Map")) ActionSaveBoneMap(src);
  ImGui::SameLine();
  if (ImGui::SmallButton("Load Map")) ActionLoadBoneMap(src);
  ImGui::SameLine();
  if (ImGui::SmallButton("Auto-Fit")) {
    AutoFitToChamp1(proj_);
    preview_->InvalidateMeshes();
    SetStatus("Auto-fit scale and floor alignment to CHAMP1.");
  }
  changed |= DrawSkeletonAlignmentControls();
  changed |= ImGui::Checkbox("Fold Fingers to Hand (Anti-Jagged)",
                             &src.data.bone_map.fold_fingers_to_hand);
  if (!src.baked_meshes.empty()) {
    const auto& lr = src.baked_meshes[0].limb_report;
    auto fmt_m = [](const char* lbl, const LimbLengthMetrics& m) {
      if (!m.valid) return;
      ImGui::TextDisabled("  %-6s %.2f -> %.2fm (x%.2f)", lbl, m.src_len, m.champ1_len,
                          m.scale_applied);
    };
    if ((lr.spine.valid || lr.l_upper_arm.valid || lr.l_thigh.valid) &&
        ImGui::TreeNode("Limb Length Match")) {
      fmt_m("Spine", lr.spine);
      fmt_m("L Arm", lr.l_upper_arm);
      fmt_m("L Fore", lr.l_forearm);
      fmt_m("R Arm", lr.r_upper_arm);
      fmt_m("R Fore", lr.r_forearm);
      fmt_m("L Thgh", lr.l_thigh);
      fmt_m("L Calf", lr.l_calf);
      fmt_m("R Thgh", lr.r_thigh);
      fmt_m("R Calf", lr.r_calf);
      ImGui::TreePop();
    }
  }

  // Flag suspicious cross-limb or cross-side assignments (e.g. toe bones mapped to fingers).
  const auto warnings = AuditBoneMap(src.data.bones, src.data.bone_map);
  if (!warnings.empty()) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.28f, 0.17f, 0.06f, 0.90f));
    ImGui::BeginChild("##bone_warns", ImVec2(0.0f, std::min(92.0f, 34.0f + warnings.size() * 18.0f)), true);
    ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f),
                       "%zu suspect mapping(s) detected:", warnings.size());
    ImGui::SameLine();
    if (ImGui::SmallButton("Fix All (Fold)")) {
      for (const auto& w : warnings) {
        if (w.src_bone >= 0 && w.src_bone < static_cast<int32_t>(src.data.bone_map.src_to_champ1.size())) {
          src.data.bone_map.src_to_champ1[w.src_bone] = -1;
        }
      }
      changed = true;
      SetStatus("Folded suspect bone mappings onto parent bones.");
    }
    for (const auto& w : warnings) {
      ImGui::TextDisabled("  ! %s -> %s (%s)",
                          src.data.bones[w.src_bone].name.c_str(),
                          kChamp1Bones[w.champ1_bone].label,
                          w.reason.c_str());
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
  }

  // Mode toggle: Unity Humanoid vs All Source Bones
  if (ImGui::RadioButton("Humanoid (Unity)", bone_ui_mode_ == 0)) bone_ui_mode_ = 0;
  ImGui::SameLine();
  if (ImGui::RadioButton("All Source Bones", bone_ui_mode_ == 1)) bone_ui_mode_ = 1;

  if (bone_ui_mode_ == 0) {
    // Unity view tabs (Body / Head / L Hand / R Hand)
    const char* views[4] = {"Body", "Head", "L Hand", "R Hand"};
    for (int v = 0; v < 4; ++v) {
      if (v > 0) ImGui::SameLine();
      const bool active = (bone_avatar_view_ == v);
      if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.459f, 0.349f, 0.659f, 1.0f));
      if (ImGui::Button(views[v])) bone_avatar_view_ = v;
      if (active) ImGui::PopStyleColor();
    }
    DrawBoneSilhouette(src);

    if (ImGui::BeginChild("##slot_list", ImVec2(0.0f, -4.0f), false)) {
      if (bone_avatar_view_ == 0) {
        if (ImGui::CollapsingHeader("Body", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 1, true, changed);
          DrawBoneSlotRow(src, 12, true, changed);
          DrawBoneSlotRow(src, 13, false, changed);
          DrawBoneSlotRow(src, 14, true, changed);
        }
        if (ImGui::CollapsingHeader("Left Arm", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 15, false, changed);
          DrawBoneSlotRow(src, 16, true, changed);
          DrawBoneSlotRow(src, 17, true, changed);
          DrawBoneSlotRow(src, 19, true, changed);
        }
        if (ImGui::CollapsingHeader("Right Arm", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 35, false, changed);
          DrawBoneSlotRow(src, 36, true, changed);
          DrawBoneSlotRow(src, 37, true, changed);
          DrawBoneSlotRow(src, 39, true, changed);
        }
        if (ImGui::CollapsingHeader("Left Leg", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 2, true, changed);
          DrawBoneSlotRow(src, 3, true, changed);
          DrawBoneSlotRow(src, 4, true, changed);
          DrawBoneSlotRow(src, 5, false, changed);
        }
        if (ImGui::CollapsingHeader("Right Leg", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 7, true, changed);
          DrawBoneSlotRow(src, 8, true, changed);
          DrawBoneSlotRow(src, 9, true, changed);
          DrawBoneSlotRow(src, 10, false, changed);
        }
        if (ImGui::CollapsingHeader("Options & Twist Bones")) {
          changed |= ImGui::Checkbox("Fold Twist Bones", &src.data.bone_map.fold_twist_bones);
          changed |= ImGui::Checkbox("Protect Root & RightHandProp",
                                     &src.data.bone_map.protect_root_and_prop);
          DrawBoneSlotRow(src, 0, false, changed);
          DrawBoneSlotRow(src, 6, false, changed);
          DrawBoneSlotRow(src, 11, false, changed);
          DrawBoneSlotRow(src, 18, false, changed);
          DrawBoneSlotRow(src, 32, false, changed);
          DrawBoneSlotRow(src, 38, false, changed);
          DrawBoneSlotRow(src, 53, false, changed);
          DrawBoneSlotRow(src, 40, false, changed);
        }
      } else if (bone_avatar_view_ == 1) {
        if (ImGui::CollapsingHeader("Head & Neck", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 33, true, changed);
          DrawBoneSlotRow(src, 34, true, changed);
          DrawBoneSlotRow(src, 14, true, changed);
          DrawBoneSlotRow(src, 35, false, changed);
          DrawBoneSlotRow(src, 15, false, changed);
        }
      } else if (bone_avatar_view_ == 2) {
        if (ImGui::CollapsingHeader("Left Hand Fingers", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 19, true, changed);
          for (int b = 20; b <= 31; ++b) DrawBoneSlotRow(src, b, false, changed);
        }
      } else {
        if (ImGui::CollapsingHeader("Right Hand Fingers", ImGuiTreeNodeFlags_DefaultOpen)) {
          DrawBoneSlotRow(src, 39, true, changed);
          DrawBoneSlotRow(src, 40, false, changed);
          for (int b = 41; b <= 52; ++b) DrawBoneSlotRow(src, b, false, changed);
        }
      }
    }
    ImGui::EndChild();
  } else {
    changed |= ImGui::Checkbox("Fold Twist Bones", &src.data.bone_map.fold_twist_bones);
    changed |= ImGui::Checkbox("Protect Root & RightHandProp",
                               &src.data.bone_map.protect_root_and_prop);
    ImGui::InputText("Filter", bone_filter_, sizeof(bone_filter_));

    size_t mapped = 0;
    for (int32_t m : src.data.bone_map.src_to_champ1) if (m >= 0) ++mapped;
    ImGui::TextDisabled("Direct matches: %zu / %zu (unmapped fold to nearest parent)",
                        mapped, src.data.bones.size());

    if (ImGui::BeginTable("##bones", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, -4.0f))) {
      ImGui::TableSetupColumn("Source Bone", ImGuiTableColumnFlags_WidthStretch, 0.50f);
      ImGui::TableSetupColumn("CHAMP1 Target", ImGuiTableColumnFlags_WidthStretch, 0.50f);
      ImGui::TableHeadersRow();
      for (size_t i = 0; i < src.data.bones.size(); ++i) {
        const auto& b = src.data.bones[i];
        if (!ContainsIcase(b.name, bone_filter_)) continue;
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(b.name.c_str());
        ImGui::TableSetColumnIndex(1);
        ImGui::PushID(static_cast<int>(i));
        const int32_t cur = src.data.bone_map.src_to_champ1[i];
        const char* cur_lbl = (cur >= 0 && cur < static_cast<int32_t>(kChamp1BoneCount))
                                  ? kChamp1Bones[cur].label
                                  : "[Fold to parent]";
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##t", cur_lbl)) {
          if (ImGui::Selectable("[Fold to parent]", cur < 0)) {
            src.data.bone_map.src_to_champ1[i] = -1;
            changed = true;
          }
          for (uint32_t ci = 0; ci < kChamp1BoneCount; ++ci) {
            char item[64];
            std::snprintf(item, sizeof(item), "%u: %s", ci, kChamp1Bones[ci].label);
            if (ImGui::Selectable(item, cur == static_cast<int32_t>(ci))) {
              src.data.bone_map.src_to_champ1[i] = static_cast<int32_t>(ci);
              selected_champ1_bone_ = static_cast<int>(ci);
              changed = true;
            }
          }
          ImGui::EndCombo();
        }
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
  }

  if (changed) {
    RebakeAllMeshes(proj_);
    preview_->InvalidateMeshes();
  }
}

void AgentBuilderUI::TabBendyBones() {
  if (proj_.sources.empty()) {
    ImGui::TextDisabled("Import an FBX source first.");
    return;
  }
  selected_source_ = std::clamp(selected_source_, 0, static_cast<int>(proj_.sources.size()) - 1);
  auto& src = proj_.sources[selected_source_];

  const size_t preserved = src.bendy_bones.size();
  ImGui::TextColored(preserved < kMaxExtraBones ? ImVec4(0.88f, 0.56f, 1.0f, 1.0f)
                                                : ImVec4(0.95f, 0.45f, 0.35f, 1.0f),
                     "Preserved Bendy Bones: %zu / %u  (total %zu / %u)",
                     preserved, kMaxExtraBones,
                     kChamp1BoneCount + preserved, kMaxTotalBones);
  ImGui::TextDisabled("Unassigned non-core bones are removed (folded to parent).");

  // Top controls
  bool changed = false;
  constexpr size_t kMaxBendyProfiles = 64u;
  ImGui::BeginDisabled(proj_.bendy_profiles.size() >= kMaxBendyProfiles);
  if (ImGui::SmallButton("+ New Profile")) {
    BendyProfile np{};
    np.name = "Profile " + std::to_string(proj_.bendy_profiles.size() + 1u);
    proj_.bendy_profiles.push_back(std::move(np));
    selected_bendy_profile_ = static_cast<int>(proj_.bendy_profiles.size()) - 1;
    changed = true;
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (!proj_.bendy_profiles.empty() && ImGui::SmallButton("Delete")) {
    selected_bendy_profile_ =
        std::clamp(selected_bendy_profile_, 0, static_cast<int>(proj_.bendy_profiles.size()) - 1);
    proj_.bendy_profiles.erase(proj_.bendy_profiles.begin() + selected_bendy_profile_);
    if (selected_bendy_profile_ >= static_cast<int>(proj_.bendy_profiles.size())) {
      selected_bendy_profile_ = std::max(0, static_cast<int>(proj_.bendy_profiles.size()) - 1);
    }
    changed = true;
  }
  ImGui::SameLine();
  ImGui::Checkbox("Live", &opts_.bendy_sim_enabled);
  ImGui::SameLine();
  if (ImGui::SmallButton("Reset")) preview_->ResetBendySim();
  ImGui::SameLine();
  if (ImGui::SmallButton("Shake!")) {
    preview_->TriggerBendyImpulse(1.3f, 0.25f, 0.9f);
  }

  if (proj_.bendy_profiles.empty()) {
    ImGui::Separator();
    ImGui::TextWrapped("Create a profile to animate hair, ears, tails, skirts, or ribbons. "
                       "You can assign multiple root bones to a single profile.");
    if (changed) {
      RebakeAllMeshes(proj_);
      preview_->InvalidateMeshes();
    }
    return;
  }

  // Profile list
  selected_bendy_profile_ =
      std::clamp(selected_bendy_profile_, 0, static_cast<int>(proj_.bendy_profiles.size()) - 1);
  ImGui::BeginChild("##bendy_prof_list", ImVec2(0.0f, bendy_prof_h_), true);
  for (int i = 0; i < static_cast<int>(proj_.bendy_profiles.size()); ++i) {
    auto& pr = proj_.bendy_profiles[i];
    size_t bcnt = 0;
    for (const auto& eb : src.bendy_bones) {
      if (eb.profile_idx == i) ++bcnt;
    }
    ImGui::PushID(i);
    if (ImGui::Checkbox("##en", &pr.enabled)) changed = true;
    ImGui::SameLine();
    char row[160];
    std::snprintf(row, sizeof(row), "%s  (%zu roots, %zu bones)",
                  pr.name.c_str(), pr.root_bones.size(), bcnt);
    if (ImGui::Selectable(row, selected_bendy_profile_ == i)) {
      selected_bendy_profile_ = i;
    }
    ImGui::PopID();
  }
  ImGui::EndChild();
  DrawHSplitter("##bendy_prof_split", bendy_prof_h_, 68.0f, 320.0f, false, 116.0f);

  auto& prof = proj_.bendy_profiles[selected_bendy_profile_];
  InputTextStd("Profile Name", prof.name, 64);

  // Collect all active root bone names across profiles for chain count preview.
  std::vector<std::string> all_roots;
  for (const auto& pr : proj_.bendy_profiles) {
    if (!pr.enabled) continue;
    for (const auto& r : pr.root_bones) all_roots.push_back(r);
  }

  ImGui::SeparatorText("Root Bones (Multi-Root)");
  if (ImGui::Button("+ Add Root Bone...")) ImGui::OpenPopup("##bendy_add_root");
  ImGui::SameLine();
  if (!prof.root_bones.empty() && ImGui::SmallButton("Clear Roots")) {
    prof.root_bones.clear();
    changed = true;
  }
  ImGui::SameLine();
  if (ImGui::Checkbox("Stop at other roots", &prof.ignore_other_roots)) changed = true;

  if (ImGui::BeginPopup("##bendy_add_root")) {
    ImGui::TextDisabled("Click to toggle root bones in '%s'", prof.name.c_str());
    ImGui::SetNextItemWidth(260.0f);
    ImGui::InputTextWithHint("##br_filt", "Filter source bones...", bendy_root_filter_,
                             sizeof(bendy_root_filter_));
    ImGui::BeginChild("##br_list", ImVec2(320.0f, 300.0f), true);
    for (size_t si = 0; si < src.data.bones.size(); ++si) {
      const auto& b = src.data.bones[si];
      // Core mapped CHAMP1 bones stay in the main rig (never Bendy Bones).
      if (si < src.data.bone_map.src_to_champ1.size() &&
          src.data.bone_map.src_to_champ1[si] >= 0) {
        continue;
      }
      if (!ContainsIcase(b.name, bendy_root_filter_)) continue;

      auto it_this = std::find(prof.root_bones.begin(), prof.root_bones.end(), b.name);
      const bool in_this = (it_this != prof.root_bones.end());
      int other_prof = -1;
      for (int oi = 0; oi < static_cast<int>(proj_.bendy_profiles.size()); ++oi) {
        if (oi == selected_bendy_profile_) continue;
        const auto& opr = proj_.bendy_profiles[oi];
        if (std::find(opr.root_bones.begin(), opr.root_bones.end(), b.name) !=
            opr.root_bones.end()) {
          other_prof = oi;
          break;
        }
      }
      const uint32_t chain_n = CountBendyChainBones(
          src.data.bones, src.data.bone_map, static_cast<int32_t>(si),
          prof.ignore_bones, all_roots, prof.ignore_other_roots);
      char item[192];
      if (other_prof >= 0) {
        std::snprintf(item, sizeof(item), "%s  (%u) [%s]##br_%zu",
                      b.name.c_str(), chain_n,
                      proj_.bendy_profiles[other_prof].name.c_str(), si);
      } else {
        std::snprintf(item, sizeof(item), "%s  (%u bones)##br_%zu", b.name.c_str(), chain_n, si);
      }
      if (ImGui::Selectable(item, in_this, ImGuiSelectableFlags_DontClosePopups)) {
        if (in_this) {
          prof.root_bones.erase(it_this);
        } else {
          prof.root_bones.push_back(b.name);
        }
        changed = true;
      }
    }
    ImGui::EndChild();
    ImGui::EndPopup();
  }

  if (prof.root_bones.empty()) {
    ImGui::TextDisabled("  No root bones assigned yet.");
  } else {
    ImGui::BeginChild("##bendy_roots_list", ImVec2(0.0f, bendy_roots_h_), true);
    for (int ri = 0; ri < static_cast<int>(prof.root_bones.size()); ++ri) {
      const std::string& rn = prof.root_bones[ri];
      int32_t rsi = -1;
      for (size_t si = 0; si < src.data.bones.size(); ++si) {
        if (src.data.bones[si].name == rn) { rsi = static_cast<int32_t>(si); break; }
      }
      const uint32_t ch = (rsi >= 0)
                              ? CountBendyChainBones(src.data.bones, src.data.bone_map, rsi,
                                                     prof.ignore_bones, all_roots,
                                                     prof.ignore_other_roots)
                              : 0u;
      ImGui::PushID(ri);
      if (ImGui::SmallButton("X")) {
        prof.root_bones.erase(prof.root_bones.begin() + ri);
        changed = true;
        ImGui::PopID();
        break;
      }
      ImGui::SameLine();
      if (rsi < 0) {
        ImGui::TextColored(ImVec4(0.95f, 0.55f, 0.30f, 1.0f), "%s  (missing)", rn.c_str());
      } else {
        ImGui::Text("%s  (%u bones)", rn.c_str(), ch);
      }
      ImGui::PopID();
    }
    ImGui::EndChild();
    DrawHSplitter("##bendy_roots_split", bendy_roots_h_, 68.0f, 320.0f, false, 128.0f);
  }

  // Optional ignored bones under roots
  if (ImGui::CollapsingHeader("Excluded Bones (Optional)")) {
    if (ImGui::SmallButton("+ Add Excluded...")) ImGui::OpenPopup("##bendy_add_ign");
    if (ImGui::BeginPopup("##bendy_add_ign")) {
      ImGui::SetNextItemWidth(240.0f);
      ImGui::InputTextWithHint("##bi_filt", "Filter...", bendy_ignore_filter_,
                               sizeof(bendy_ignore_filter_));
      ImGui::BeginChild("##bi_list", ImVec2(280.0f, 240.0f), true);
      for (size_t si = 0; si < src.data.bones.size(); ++si) {
        const auto& b = src.data.bones[si];
        if (si < src.data.bone_map.src_to_champ1.size() &&
            src.data.bone_map.src_to_champ1[si] >= 0) {
          continue;
        }
        if (!ContainsIcase(b.name, bendy_ignore_filter_)) continue;
        auto it = std::find(prof.ignore_bones.begin(), prof.ignore_bones.end(), b.name);
        const bool sel = (it != prof.ignore_bones.end());
        if (ImGui::Selectable(b.name.c_str(), sel, ImGuiSelectableFlags_DontClosePopups)) {
          if (sel) prof.ignore_bones.erase(it);
          else prof.ignore_bones.push_back(b.name);
          changed = true;
        }
      }
      ImGui::EndChild();
      ImGui::EndPopup();
    }
    for (int ii = 0; ii < static_cast<int>(prof.ignore_bones.size()); ++ii) {
      ImGui::PushID(1000 + ii);
      if (ImGui::SmallButton("X")) {
        prof.ignore_bones.erase(prof.ignore_bones.begin() + ii);
        changed = true;
        ImGui::PopID();
        break;
      }
      ImGui::SameLine();
      ImGui::TextUnformatted(prof.ignore_bones[ii].c_str());
      ImGui::PopID();
    }
  }

  ImGui::SeparatorText("Presets");
  auto apply_preset = [&](float pull, float spring, float damp, float imm, float grav,
                          float ang, float wind, bool ch, bool cc, bool cp) {
    prof.pull = pull; prof.spring = spring; prof.damping = damp;
    prof.immobile = imm; prof.gravity = grav; prof.max_angle_deg = ang;
    prof.wind_strength = wind;
    prof.collide_head = ch; prof.collide_chest = cc; prof.collide_hips = cp;
    preview_->TriggerBendyImpulse(1.0f, 0.15f, 0.7f);
  };
  if (ImGui::SmallButton("Hair")) apply_preset(0.32f, 0.35f, 0.42f, 0.30f, 0.10f, 45.0f, 0.06f, true, true, false);
  ImGui::SameLine();
  if (ImGui::SmallButton("Ears")) apply_preset(0.45f, 0.55f, 0.32f, 0.20f, 0.03f, 35.0f, 0.02f, false, false, false);
  ImGui::SameLine();
  if (ImGui::SmallButton("Tail")) apply_preset(0.30f, 0.32f, 0.45f, 0.32f, 0.08f, 48.0f, 0.06f, false, false, true);
  ImGui::SameLine();
  if (ImGui::SmallButton("Skirt")) apply_preset(0.35f, 0.28f, 0.45f, 0.35f, 0.18f, 48.0f, 0.04f, false, false, true);
  ImGui::SameLine();
  if (ImGui::SmallButton("Soft")) apply_preset(0.22f, 0.45f, 0.30f, 0.18f, 0.06f, 30.0f, 0.00f, false, false, false);

  ImGui::SeparatorText("Physics");
  ImGui::SliderFloat("Pull", &prof.pull, 0.0f, 1.0f, "%.2f");
  ImGui::SliderFloat("Spring", &prof.spring, 0.0f, 1.0f, "%.2f");
  ImGui::SliderFloat("Damping", &prof.damping, 0.0f, 1.0f, "%.2f");
  ImGui::SliderFloat("Immobile", &prof.immobile, 0.0f, 1.0f, "%.2f");
  ImGui::SliderFloat("Gravity", &prof.gravity, -1.0f, 1.0f, "%.2f");
  ImGui::SliderFloat("Max Angle", &prof.max_angle_deg, 0.0f, 170.0f, "%.0f deg");
  ImGui::SliderFloat("Collider Radius", &prof.max_radius, 0.0f, 0.25f, "%.3f m");
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Extra collision radius added to enabled body sphere colliders (not drawn).");
  }
  ImGui::SliderFloat("Wind / Breeze", &prof.wind_strength, 0.0f, 1.0f, "%.2f");

  ImGui::SeparatorText("Collisions");
  ImGui::Checkbox("Head##bc", &prof.collide_head);
  ImGui::SameLine();
  ImGui::Checkbox("Chest##bc", &prof.collide_chest);
  ImGui::SameLine();
  ImGui::Checkbox("Hips##bc", &prof.collide_hips);
  ImGui::SliderFloat("Padding", &prof.collide_padding, 0.0f, 0.15f, "%.3f m");

  if (changed) {
    RebakeAllMeshes(proj_);
    preview_->InvalidateMeshes();
    preview_->ResetBendySim();
  }
}

void AgentBuilderUI::DrawLeftPanel() {
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 12.0f));
  ImGui::BeginChild("##left_panel", ImVec2(left_panel_w_, 0.0f),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, option_spacing_y_));
  bool on_bones_tab = false;
  bool on_bendy_tab = false;
  if (ImGui::BeginTabBar("##left_tabs")) {
    if (ImGui::BeginTabItem("Agent")) { ImGui::Dummy(ImVec2(0.0f, 4.0f)); TabAgent(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("FBX")) { ImGui::Dummy(ImVec2(0.0f, 4.0f)); TabSources(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Levels")) { ImGui::Dummy(ImVec2(0.0f, 4.0f)); TabLevels(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Materials")) { ImGui::Dummy(ImVec2(0.0f, 4.0f)); TabMaterials(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Bones")) { ImGui::Dummy(ImVec2(0.0f, 4.0f)); on_bones_tab = true; TabBones(); ImGui::EndTabItem(); }
    if (ImGui::BeginTabItem("Bendy")) { ImGui::Dummy(ImVec2(0.0f, 4.0f)); on_bendy_tab = true; TabBendyBones(); ImGui::EndTabItem(); }
    ImGui::EndTabBar();
  }
  ImGui::PopStyleVar();
  opts_.highlight_champ1_bone = on_bones_tab ? selected_champ1_bone_ : -1;
  opts_.show_bendy_bones = on_bendy_tab;
  opts_.selected_bendy_profile =
      (on_bendy_tab && !proj_.bendy_profiles.empty()) ? selected_bendy_profile_ : -1;
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

void AgentBuilderUI::DrawPreviewPanel(float dt_sec) {
  anim_time_ += dt_sec;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
  ImGui::BeginChild("##preview_panel", ImVec2(0.0f, 0.0f),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, option_spacing_y_));

  const float panel_w = ImGui::GetContentRegionAvail().x;
  const bool compact_bar = (panel_w < 780.0f);

  // Viewport top bar: L1-L5 switcher + pose + toggles + tint swatch (wraps cleanly when narrow).
  for (int t = 0; t < 5; ++t) {
    if (t > 0) ImGui::SameLine(0.0f, 4.0f);
    char lbl[8];
    std::snprintf(lbl, sizeof(lbl), "L%d", t + 1);
    const bool active = (opts_.active_tier == t);
    if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.459f, 0.349f, 0.659f, 1.0f));
    if (ImGui::Button(lbl, ImVec2(34.0f, 0.0f))) opts_.active_tier = t;
    if (active) ImGui::PopStyleColor();
  }
  ImGui::SameLine();
  const auto& all_clips = game_anims_.Clips();
  const char* cur_pose_label = "A-Pose";
  if (opts_.pose == PreviewPose::kTPose) {
    cur_pose_label = "T-Pose";
  } else if (opts_.pose == PreviewPose::kGameAnim && opts_.game_anim_index >= 0 &&
             opts_.game_anim_index < static_cast<int>(all_clips.size())) {
    cur_pose_label = all_clips[opts_.game_anim_index].display_name.c_str();
  }
  ImGui::SetNextItemWidth(compact_bar ? 120.0f : 138.0f);
  if (ImGui::BeginCombo("##pose", cur_pose_label)) {
    const bool sel_a = (opts_.pose == PreviewPose::kAPose);
    if (ImGui::Selectable("A-Pose", sel_a)) {
      opts_.pose = PreviewPose::kAPose;
      opts_.game_anim_index = -1;
    }
    if (sel_a) ImGui::SetItemDefaultFocus();
    const bool sel_t = (opts_.pose == PreviewPose::kTPose);
    if (ImGui::Selectable("T-Pose", sel_t)) {
      opts_.pose = PreviewPose::kTPose;
      opts_.game_anim_index = -1;
    }
    if (sel_t) ImGui::SetItemDefaultFocus();
    if (game_anims_.IsLoaded() && !game_anims_.CuratedIndices().empty()) {
      ImGui::Separator();
      for (int idx : game_anims_.CuratedIndices()) {
        if (idx < 0 || idx >= static_cast<int>(all_clips.size())) continue;
        const bool sel = (opts_.pose == PreviewPose::kGameAnim && opts_.game_anim_index == idx);
        if (ImGui::Selectable(all_clips[idx].display_name.c_str(), sel)) {
          opts_.pose = PreviewPose::kGameAnim;
          opts_.game_anim_index = idx;
          anim_time_ = 0.0f;
        }
        if (sel) ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }
  ImGui::SameLine();
  if (game_anims_.IsLoaded()) {
    if (ImGui::SmallButton("All...")) ImGui::OpenPopup("##all_game_anims");
    if (ImGui::BeginPopup("##all_game_anims")) {
      ImGui::TextDisabled("%zu in-game MP1 clips", all_clips.size());
      ImGui::SetNextItemWidth(260.0f);
      ImGui::InputTextWithHint("##anim_filter", "Filter animations...", anim_filter_,
                               sizeof(anim_filter_));
      ImGui::BeginChild("##anim_list", ImVec2(320.0f, 340.0f), true);
      for (int i = 0; i < static_cast<int>(all_clips.size()); ++i) {
        const auto& cl = all_clips[i];
        if (!ContainsIcase(cl.display_name, anim_filter_) &&
            !ContainsIcase(cl.asset_name, anim_filter_)) {
          continue;
        }
        char row[192];
        std::snprintf(row, sizeof(row), "%s  (%.2fs)##ga_%d",
                      cl.display_name.c_str(), cl.duration, i);
        const bool sel = (opts_.pose == PreviewPose::kGameAnim && opts_.game_anim_index == i);
        if (ImGui::Selectable(row, sel)) {
          opts_.pose = PreviewPose::kGameAnim;
          opts_.game_anim_index = i;
          anim_time_ = 0.0f;
          ImGui::CloseCurrentPopup();
        }
      }
      ImGui::EndChild();
      ImGui::EndPopup();
    }
  } else {
    if (ImGui::SmallButton("Load DFF...")) ActionLoadGameAnims();
  }
  if (!compact_bar) ImGui::SameLine();
  const char* ref_modes[3] = {"Ref: Off", "Ref: Overlay", "Ref: Beside"};
  ImGui::SetNextItemWidth(104.0f);
  ImGui::Combo("##ref_agent", &opts_.ref_agent_mode, ref_modes, 3);
  ImGui::SameLine();
  ImGui::Checkbox("Skel", &opts_.show_skeleton);
  ImGui::SameLine();
  ImGui::Checkbox("Grid", &opts_.show_grid);
  ImGui::SameLine();
  ImGui::Checkbox("Wire", &opts_.wireframe);
  ImGui::SameLine();
  {
    const int count = static_cast<int>(std::size(kAgentColorPresets));
    const int cur = std::clamp(preview_color_idx_, 0, count - 1);
    const auto& active = kAgentColorPresets[cur];
    const ImVec4 cur_col(opts_.tint_rgb[0], opts_.tint_rgb[1], opts_.tint_rgb[2], 1.0f);
    if (ImGui::ColorButton("##tint_btn", cur_col, ImGuiColorEditFlags_NoTooltip,
                           ImVec2(ImGui::GetFrameHeight(), ImGui::GetFrameHeight()))) {
      ImGui::OpenPopup("##agent_color_presets");
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Preview color: %s (#%06X)\n%s",
                        active.name, active.argb & 0xFFFFFFu, active.group);
    }
    if (ImGui::BeginPopup("##agent_color_presets")) {
      const char* prev_group = nullptr;
      for (int i = 0; i < count; ++i) {
        const auto& cp = kAgentColorPresets[i];
        if (!prev_group || std::strcmp(prev_group, cp.group) != 0) {
          ImGui::SeparatorText(cp.group);
          prev_group = cp.group;
        }
        const ImVec4 sw(static_cast<float>((cp.argb >> 16) & 0xFFu) / 255.0f,
                        static_cast<float>((cp.argb >> 8) & 0xFFu) / 255.0f,
                        static_cast<float>(cp.argb & 0xFFu) / 255.0f, 1.0f);
        ImGui::PushID(i);
        const bool is_sel = (i == cur);
        bool clicked = ImGui::ColorButton(
            "##sw", sw, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
            ImVec2(18.0f, 18.0f));
        ImGui::SameLine(0.0f, 8.0f);
        char lbl[96];
        std::snprintf(lbl, sizeof(lbl), "%s##preset", cp.name);
        if (ImGui::Selectable(lbl, is_sel, 0, ImVec2(185.0f, 18.0f))) clicked = true;
        if (clicked) {
          preview_color_idx_ = i;
          ApplyAgentColorPreset(opts_.tint_rgb, i);
          ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("#%06X", cp.argb & 0xFFFFFFu);
        ImGui::PopID();
      }
      ImGui::EndPopup();
    }
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Reset Cam")) cam_ = PreviewCamera{};

  // Check if active tier has any morph targets for live test sliders.
  bool has_morphs = false;
  for (const auto& part : proj_.levels[opts_.active_tier].parts) {
    if (part.source_idx >= 0 && part.source_idx < static_cast<int>(proj_.sources.size()) &&
        part.mesh_idx >= 0 && part.mesh_idx < static_cast<int>(proj_.sources[part.source_idx].baked_meshes.size())) {
      if (!proj_.sources[part.source_idx].baked_meshes[part.mesh_idx].morphs.empty()) has_morphs = true;
    }
  }
  const float splitter_h = has_morphs ? 7.0f : 0.0f;
  const float morph_h = has_morphs ? morph_strip_h_ : 0.0f;

  const ImVec2 avail = ImGui::GetContentRegionAvail();
  const uint32_t vp_w = std::max(64u, static_cast<uint32_t>(avail.x));
  const uint32_t vp_h = std::max(64u, static_cast<uint32_t>(avail.y - morph_h - splitter_h));

  const auto tex = preview_->RenderPreview(proj_, opts_, cam_, vp_w, vp_h, anim_time_, dt_sec);
  ImGui::Image(static_cast<ImTextureID>(tex.ptr), ImVec2(static_cast<float>(vp_w), static_cast<float>(vp_h)));

  // Orbit / Pan / Zoom controls inside the viewport canvas.
  const bool hovered = ImGui::IsItemHovered();
  const ImGuiIO& io = ImGui::GetIO();
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) dragging_orbit_ = true;
  if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) dragging_orbit_ = false;
  if (hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
    dragging_pan_ = true;
  }
  if (ImGui::IsMouseReleased(ImGuiMouseButton_Right) || ImGui::IsMouseReleased(ImGuiMouseButton_Middle)) {
    dragging_pan_ = false;
  }
  if (dragging_orbit_) {
    cam_.yaw_rad -= io.MouseDelta.x * 0.008f;
    cam_.pitch_rad = std::clamp(cam_.pitch_rad + io.MouseDelta.y * 0.008f, -1.35f, 1.35f);
  }
  if (dragging_pan_) {
    const float pan = cam_.distance * 0.0018f;
    cam_.target[0] -= std::cos(cam_.yaw_rad) * io.MouseDelta.x * pan;
    cam_.target[2] += std::sin(cam_.yaw_rad) * io.MouseDelta.x * pan;
    cam_.target[1] += io.MouseDelta.y * pan;
  }
  if (hovered && std::fabs(io.MouseWheel) > 0.01f) {
    cam_.distance = std::clamp(cam_.distance * (1.0f - io.MouseWheel * 0.1f), 0.5f, 12.0f);
  }

  if (has_morphs) {
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    DrawHSplitter("##morph_split", morph_strip_h_, 64.0f, 340.0f, /*invert=*/true, 112.0f);
    ImGui::PopStyleVar();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 10.0f));
    ImGui::BeginChild("##morph_strip",
                      ImVec2(0.0f, std::max(48.0f, ImGui::GetContentRegionAvail().y)),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, option_spacing_y_));
    ImGui::Checkbox("Live Morph Preview Override", &opts_.override_morphs);
    ImGui::SameLine(0.0f, 12.0f);
    if (ImGui::Button("Zero All")) opts_.morph_overrides.clear();
    ImGui::Spacing();
    for (const auto& part : proj_.levels[opts_.active_tier].parts) {
      if (part.source_idx < 0 || part.source_idx >= static_cast<int>(proj_.sources.size())) continue;
      const auto& bms = proj_.sources[part.source_idx].baked_meshes;
      if (part.mesh_idx < 0 || part.mesh_idx >= static_cast<int>(bms.size())) continue;
      for (const auto& mt : bms[part.mesh_idx].morphs) {
        const uint64_t key = (static_cast<uint64_t>(part.source_idx) << 32) |
                             (static_cast<uint64_t>(part.mesh_idx) << 16) |
                             static_cast<uint64_t>(mt.target_id);
        float w = opts_.override_morphs ? opts_.morph_overrides[key] : 0.0f;
        if (!opts_.override_morphs) {
          for (const auto& mw : part.morph_weights) if (mw.target_id == mt.target_id) w = mw.weight;
        }
        if (ImGui::SliderFloat(mt.name.c_str(), &w, 0.0f, 1.0f, "%.2f")) {
          opts_.override_morphs = true;
          opts_.morph_overrides[key] = w;
        }
      }
    }
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleVar();
  }

  ImGui::PopStyleVar();
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

void AgentBuilderUI::DrawStatusBar() {
  const ImVec2 sb_pad(12.0f, 6.0f);
  const float status_h = ImGui::GetFrameHeight() + sb_pad.y * 2.0f;
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, sb_pad);
  ImGui::BeginChild("##status", ImVec2(0.0f, status_h),
                    ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(status_is_error_ ? ImVec4(1.0f, 0.333f, 0.333f, 1.0f)
                                      : ImVec4(0.545f, 0.914f, 0.992f, 1.0f),
                     "%s", status_msg_.c_str());
  ImGui::EndChild();
  ImGui::PopStyleVar();
}

void AgentBuilderUI::DrawAndRender(float dt_sec) {
  tex_drop_rects_.clear();
  const ImGuiIO& io = ImGui::GetIO();
  if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_B, false)) {
    show_inspector_ = !show_inspector_;
    layout_dirty_ = true;
  }

  const ImGuiViewport* vp = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(vp->Pos);
  ImGui::SetNextWindowSize(vp->Size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 6.0f));
  ImGui::Begin("##root", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus |
                   ImGuiWindowFlags_NoNavFocus);
  DrawToolbar();
  const float status_h = ImGui::GetFrameHeight() + 12.0f + ImGui::GetStyle().ItemSpacing.y;
  const float body_h = std::max(120.0f, ImGui::GetContentRegionAvail().y - status_h);
  ImGui::BeginChild("##body", ImVec2(0.0f, body_h), false,
                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

  const float total_w = ImGui::GetContentRegionAvail().x;
  const float max_insp_w = std::max(280.0f, total_w - 320.0f);
  left_panel_w_ = std::clamp(left_panel_w_, 280.0f, max_insp_w);

  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  if (show_inspector_) {
    if (!inspector_on_right_) {
      DrawLeftPanel();
      ImGui::SameLine();
      DrawVSplitter("##insp_split", left_panel_w_, 280.0f, max_insp_w, /*invert=*/false, 420.0f);
      ImGui::SameLine();
      DrawPreviewPanel(dt_sec);
    } else {
      const float vp_w = std::max(300.0f, total_w - left_panel_w_ - 7.0f);
      ImGui::BeginChild("##preview_wrap", ImVec2(vp_w, 0.0f), false,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
      DrawPreviewPanel(dt_sec);
      ImGui::EndChild();
      ImGui::SameLine();
      DrawVSplitter("##insp_split", left_panel_w_, 280.0f, max_insp_w, /*invert=*/true, 420.0f);
      ImGui::SameLine();
      DrawLeftPanel();
    }
  } else {
    DrawPreviewPanel(dt_sec);
  }
  ImGui::PopStyleVar();
  ImGui::EndChild();
  DrawStatusBar();
  DrawExitPromptModal();
  ImGui::End();
  ImGui::PopStyleVar();

  dirty_check_accum_ += dt_sec;
  if (dirty_check_accum_ >= 0.25f) {
    dirty_check_accum_ = 0.0f;
    UpdateWindowTitle(HasUnsavedChanges());
  }

  if (layout_dirty_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    SaveLayoutPrefs();
    layout_dirty_ = false;
  }
}

}  // namespace agent_builder
