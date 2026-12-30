#include "custom_agent/custom_agent_registry.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <type_traits>
#include <unordered_set>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <imgui.h>
#include <rex/ui/ui_system.h>

#include "cd2_log.h"
#include "custom_agent/custom_agent_renderer.h"
#include "renderer/d3d12_backend.h"
#include "renderer/d3d_device.h"

namespace crackdown2::custom_agent {

namespace {

int64_t SteadyNowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

std::string Trim(std::string s) {
  auto not_ws = [](unsigned char c) { return c != ' ' && c != '\t' && c != '\r' && c != '\n'; };
  auto l = std::find_if(s.begin(), s.end(), not_ws);
  auto r = std::find_if(s.rbegin(), s.rend(), not_ws).base();
  if (l >= r) return {};
  return std::string(l, r);
}

std::string UnquoteToml(std::string s) {
  s = Trim(std::move(s));
  if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
    std::string out;
    out.reserve(s.size() - 2);
    for (size_t i = 1; i + 1 < s.size(); ++i) {
      if (s[i] == '\\' && i + 2 < s.size()) {
        ++i;
      }
      out.push_back(s[i]);
    }
    return out;
  }
  return s;
}

std::string EscapeToml(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 4);
  for (char c : s) {
    if (c == '\\' || c == '"') out.push_back('\\');
    out.push_back(c);
  }
  return out;
}

std::string BaseFilename(const std::string& path) {
  std::error_code ec;
  auto fn = std::filesystem::path(path).filename().string();
  return fn.empty() ? path : fn;
}

static_assert(sizeof(ImTextureID) == sizeof(uint64_t), "ImTextureID must fit in uint64_t");

void DrawCornerBrackets(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float len, float thick, ImU32 col) {
  // Crackdown 2 signature HUD L-bracket ticks slightly outside the box corners.
  // Top-left
  dl->AddRectFilled(ImVec2(p0.x, p0.y), ImVec2(p0.x + len, p0.y + thick), col);
  dl->AddRectFilled(ImVec2(p0.x, p0.y), ImVec2(p0.x + thick, p0.y + len), col);
  // Top-right
  dl->AddRectFilled(ImVec2(p1.x - len, p0.y), ImVec2(p1.x, p0.y + thick), col);
  dl->AddRectFilled(ImVec2(p1.x - thick, p0.y), ImVec2(p1.x, p0.y + len), col);
  // Bottom-left
  dl->AddRectFilled(ImVec2(p0.x, p1.y - thick), ImVec2(p0.x + len, p1.y), col);
  dl->AddRectFilled(ImVec2(p0.x, p1.y - len), ImVec2(p0.x + thick, p1.y), col);
  // Bottom-right
  dl->AddRectFilled(ImVec2(p1.x - len, p1.y - thick), ImVec2(p1.x, p1.y), col);
  dl->AddRectFilled(ImVec2(p1.x - thick, p1.y - len), ImVec2(p1.x, p1.y), col);
}

ImU32 ArgbToImU32(uint32_t argb, uint8_t alpha = 255u) {
  const uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFFu);
  const uint8_t g = static_cast<uint8_t>((argb >> 8) & 0xFFu);
  const uint8_t b = static_cast<uint8_t>(argb & 0xFFu);
  return IM_COL32(r, g, b, alpha);
}

std::string MakeMonogram(const std::string& name, bool is_vanilla) {
  if (is_vanilla) return "C2";
  std::string out;
  bool next_word = true;
  for (unsigned char c : name) {
    if (std::isalnum(c)) {
      if (next_word || out.empty()) {
        out.push_back(static_cast<char>(std::toupper(c)));
        if (out.size() >= 2u) break;
        next_word = false;
      }
    } else {
      next_word = true;
    }
  }
  if (out.empty()) out = "?";
  return out;
}

class AgentSetupDialog final : public rex::ui::DialogBase {
 public:
  ~AgentSetupDialog() override { ReleaseTextures(); }

  bool Draw(ImGuiIO& io) override {
    auto& reg = CustomAgentRegistry::Instance();
    if (!reg.IsScreen13Active()) {
      prev_lbr_ = false;
      prev_rbr_ = false;
      reg.SetListOpen(false);
      reg.SetBlockedStageRects(false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
      return true;
    }

    // Keyboard shortcuts: [ and ] cycle models when the window has focus.
    HWND hwnd = crackdown2::renderer::D3D12Backend::Instance().hwnd();
    const bool focused = hwnd && GetForegroundWindow() == hwnd;
    if (focused) {
      const bool lbr = (GetAsyncKeyState(VK_OEM_4) & 0x8000) != 0;
      const bool rbr = (GetAsyncKeyState(VK_OEM_6) & 0x8000) != 0;
      if (lbr && !prev_lbr_) reg.SelectPrev();
      if (rbr && !prev_rbr_) reg.SelectNext();
      prev_lbr_ = lbr;
      prev_rbr_ = rbr;
    } else {
      prev_lbr_ = false;
      prev_rbr_ = false;
    }

    if (io.DisplaySize.x <= 1.0f || io.DisplaySize.y <= 1.0f) return true;

    const AgentUiFocus ui_focus = reg.GetUiFocus();
    const bool list_open = (ui_focus == AgentUiFocus::kListOpen);
    const bool plus_focused = (ui_focus == AgentUiFocus::kPlusFocused);

    const int32_t cur_panel = reg.GetScreen13PanelIndex();
    if (cur_panel == 2) {
      if (list_open) reg.CancelListPreview();
      reg.SetBlockedStageRects(false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
      return true;
    }

    auto& backend = crackdown2::renderer::D3D12Backend::Instance();
    const uint32_t bw = std::max(backend.width(), 1u);
    const uint32_t bh = std::max(backend.height(), 1u);
    float dx = 0.0f, dy = 0.0f, dw = static_cast<float>(bw), dh = static_cast<float>(bh);
    crackdown2::renderer::NativeD3DDevice::Instance().GetPresentViewportRect(bw, bh, dx, dy, dw, dh);

    const float sx = io.DisplaySize.x / static_cast<float>(bw);
    const float sy = io.DisplaySize.y / static_cast<float>(bh);
    const float vx = dx * sx;
    const float vy = dy * sy;
    const float vw = dw * sx;
    const float vh = dh * sy;
    const float ui_scale = std::clamp(vh / 720.0f, 0.75f, 3.0f);

    // Theme palette sampled directly from Crackdown 2's Agent Setup & Pause menus.
    // Fully opaque panel fill so vanilla agent faces never show through behind the list.
    constexpr ImU32 kColBg = IM_COL32(8, 17, 29, 255);
    constexpr ImU32 kColGridSubtle = IM_COL32(120, 155, 175, 16);
    constexpr ImU32 kColBtnBg = IM_COL32(10, 21, 34, 240);
    constexpr ImU32 kColBtnBgHover = IM_COL32(22, 46, 66, 250);
    constexpr ImU32 kColBtnBgOpen = IM_COL32(28, 62, 84, 255);
    constexpr ImU32 kColBorder = IM_COL32(130, 165, 182, 160);
    constexpr ImU32 kColHairline = IM_COL32(120, 155, 175, 58);
    constexpr ImU32 kColBracket = IM_COL32(170, 214, 224, 245);
    constexpr ImU32 kColCyan = IM_COL32(162, 206, 214, 255);
    constexpr ImU32 kColMuted = IM_COL32(111, 144, 160, 255);
    constexpr ImU32 kColDim = IM_COL32(84, 112, 126, 255);
    constexpr ImU32 kColRowSel = IM_COL32(28, 62, 84, 255);
    constexpr ImU32 kColRowHover = IM_COL32(20, 44, 64, 255);
    constexpr ImU32 kColRowFocus = IM_COL32(34, 48, 62, 255);
    constexpr ImU32 kColAmber = IM_COL32(222, 142, 63, 255);

    // '+' button positioned inside the red circle at the bottom-left of the 2x2 agent face grid.
    const float btn_sz = 36.0f * ui_scale;
    const float btn_cx = vx + vw * 0.165f;
    const float btn_cy = vy + vh * 0.743f;
    const float btn_x0 = btn_cx - btn_sz * 0.5f;
    const float btn_y0 = btn_cy - btn_sz * 0.5f;

    // Scrollable custom agent list overlays the exact 2x2 vanilla agent face grid (+3px cover margin
    // so the bright grid border hairlines around the vanilla face tiles are completely hidden).
    const float cover_pad = 3.0f * ui_scale;
    const float list_x = vx + vw * 0.188f - cover_pad;
    const float list_y = vy + vh * 0.196f - cover_pad;
    const float list_w = vw * 0.2615f + cover_pad * 2.0f;
    const float list_h = vh * 0.572f + cover_pad * 2.0f;

    // Publish stage-space (1280x720) hit rects so MouseMenu suppresses click-through onto faces.
    auto to_stage_x = [&](float x) { return (x - vx) * (1280.0f / std::max(vw, 1.0f)); };
    auto to_stage_y = [&](float y) { return (y - vy) * (720.0f / std::max(vh, 1.0f)); };
    reg.SetBlockedStageRects(list_open, to_stage_x(btn_x0), to_stage_y(btn_y0),
                             to_stage_x(btn_x0 + btn_sz), to_stage_y(btn_y0 + btn_sz),
                             to_stage_x(list_x), to_stage_y(list_y), to_stage_x(list_x + list_w),
                             to_stage_y(list_y + list_h));

    const RegistrySnapshot snap = reg.GetSnapshot();
    const bool custom_active = (snap.selected_index > 0u);

    const ImGuiWindowFlags win_flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_NoBringToFrontOnFocus;

    // --- Plus / Close Toggle Button ---
    ImGui::SetNextWindowPos(ImVec2(btn_x0 - 4.0f * ui_scale, btn_y0 - 4.0f * ui_scale),
                            ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(btn_sz + 8.0f * ui_scale, btn_sz + 8.0f * ui_scale),
                             ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    if (ImGui::Begin("##cd2_agent_plus_btn", nullptr, win_flags)) {
      ImGui::SetCursorScreenPos(ImVec2(btn_x0, btn_y0));
      if (ImGui::InvisibleButton("##plus_hit", ImVec2(btn_sz, btn_sz))) {
        if (list_open) {
          reg.CancelListPreview();
        } else {
          reg.SetListOpen(true);
        }
      }
      const bool hovered = ImGui::IsItemHovered();
      if (!list_open && plus_focused && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !hovered) {
        reg.SetListOpen(false);
      }
      const bool active_look = hovered || list_open || plus_focused;
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const ImVec2 p0(btn_x0, btn_y0);
      const ImVec2 p1(btn_x0 + btn_sz, btn_y0 + btn_sz);
      const ImU32 fill = list_open ? kColBtnBgOpen
                                   : ((hovered || plus_focused) ? kColBtnBgHover : kColBtnBg);
      dl->AddRectFilled(p0, p1, fill);
      dl->AddRect(p0, p1, active_look ? kColCyan : kColBorder, 0.0f, 0,
                  std::max(1.0f, 1.1f * ui_scale));

      if (active_look) {
        DrawCornerBrackets(dl, ImVec2(p0.x - 1.5f * ui_scale, p0.y - 1.5f * ui_scale),
                           ImVec2(p1.x + 1.5f * ui_scale, p1.y + 1.5f * ui_scale),
                           7.0f * ui_scale, std::max(1.5f, 1.8f * ui_scale),
                           (plus_focused && !list_open) ? kColAmber : kColBracket);
      }

      // Draw crisp geometric '+' when closed or '×' when open.
      const ImU32 icon_col = active_look ? kColCyan : IM_COL32(146, 190, 200, 240);
      const float arm = btn_sz * 0.26f;
      const float thick = std::max(2.0f, 2.6f * ui_scale);
      if (!list_open) {
        dl->AddRectFilled(ImVec2(btn_cx - arm, btn_cy - thick * 0.5f),
                          ImVec2(btn_cx + arm, btn_cy + thick * 0.5f), icon_col);
        dl->AddRectFilled(ImVec2(btn_cx - thick * 0.5f, btn_cy - arm),
                          ImVec2(btn_cx + thick * 0.5f, btn_cy + arm), icon_col);
      } else {
        const float d = arm * 0.80f;
        dl->AddLine(ImVec2(btn_cx - d, btn_cy - d), ImVec2(btn_cx + d, btn_cy + d), icon_col,
                    thick);
        dl->AddLine(ImVec2(btn_cx + d, btn_cy - d), ImVec2(btn_cx - d, btn_cy + d), icon_col,
                    thick);
      }

      // Subtle amber corner dot indicates a custom agent is equipped while the list is collapsed.
      if (custom_active && !list_open) {
        dl->AddRectFilled(ImVec2(p1.x - 6.0f * ui_scale, p0.y + 3.0f * ui_scale),
                          ImVec2(p1.x - 3.0f * ui_scale, p0.y + 6.0f * ui_scale), kColAmber);
      }

      // Tiny subtle 'X' shortcut badge tucked on the bottom-right corner matching Crackdown 2's pill accent.
      {
        ImGui::SetWindowFontScale(ui_scale * 0.56f);
        const char* badge = "X";
        const ImVec2 bsz = ImGui::CalcTextSize(badge);
        const float bw_px = bsz.x + 5.0f * ui_scale;
        const float bh_px = bsz.y + 1.0f * ui_scale;
        const ImVec2 bp0(p1.x - bw_px + 2.0f * ui_scale, p1.y - bh_px + 2.0f * ui_scale);
        const ImVec2 bp1(bp0.x + bw_px, bp0.y + bh_px);
        dl->AddRectFilled(bp0, bp1, IM_COL32(8, 17, 29, 238));
        dl->AddRect(bp0, bp1, active_look ? kColAmber : kColBorder, 0.0f, 0, 1.0f);
        dl->AddText(ImVec2(bp0.x + (bw_px - bsz.x) * 0.5f, bp0.y + (bh_px - bsz.y) * 0.5f),
                    active_look ? kColAmber : kColMuted, badge);
      }

      if (hovered) {
        ImGui::PushStyleColor(ImGuiCol_PopupBg, kColBg);
        ImGui::PushStyleColor(ImGuiCol_Border, kColBorder);
        ImGui::PushStyleColor(ImGuiCol_Text, kColCyan);
        ImGui::SetTooltip("%s", list_open ? "CLOSE CUSTOM AGENTS [X / B / ESC]"
                                          : "CUSTOM AGENTS [X]");
        ImGui::PopStyleColor(3);
      }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);

    if (!list_open) return true;

    // Refresh cached list entries and viewport-capture textures only when bundle scan changes.
    const uint64_t cur_gen = reg.GetListGeneration();
    if (cur_gen != loaded_gen_) {
      ReleaseTextures();
      ModeBucket mode = ModeBucket::kCampaign;
      size_t sel = 0;
      loaded_gen_ = reg.GetListEntries(entries_, sel, status_note_, env_override_, env_name_, mode);
      textures_.assign(entries_.size(), 0ull);
      for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        if (e.thumb_width > 0u && e.thumb_height > 0u && !e.thumb_rgba.empty()) {
          textures_[i] = reg.CreateUiTexture(e.thumb_width, e.thumb_height, e.thumb_rgba.data());
        }
      }
    }

    const size_t focused_idx =
        entries_.empty() ? 0u : std::min(reg.GetFocusedIndex(), entries_.size() - 1u);
    const bool want_scroll = reg.ConsumeScrollToFocused();

    // --- Scrollable Custom Agent List Over the 2x2 Agent Faces ---
    ImGui::SetNextWindowPos(ImVec2(list_x, list_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(list_w, list_h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, std::max(5.0f, 6.0f * ui_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(8, 17, 29, 160));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(115, 152, 168, 170));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, IM_COL32(162, 206, 214, 220));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, kColAmber);
    ImGui::PushStyleColor(ImGuiCol_Text, kColCyan);

    if (ImGui::Begin("##cd2_agent_list_overlay", nullptr, win_flags)) {
      ImDrawList* wdl = ImGui::GetWindowDrawList();
      const ImVec2 wp0(list_x, list_y);
      const ImVec2 wp1(list_x + list_w, list_y + list_h);
      wdl->AddRectFilled(wp0, wp1, kColBg);
      for (float gy = list_y + 24.0f * ui_scale; gy < list_y + list_h; gy += 24.0f * ui_scale) {
        wdl->AddLine(ImVec2(list_x, gy), ImVec2(list_x + list_w, gy), kColGridSubtle, 1.0f);
      }
      wdl->AddRect(wp0, wp1, kColBorder, 0.0f, 0, std::max(1.0f, 1.0f * ui_scale));
      DrawCornerBrackets(wdl, wp0, wp1, 10.0f * ui_scale, std::max(1.5f, 1.8f * ui_scale),
                         kColBracket);

      const float pad_x = 10.0f * ui_scale;
      const float hdr_h = 30.0f * ui_scale;
      const float foot_h = 24.0f * ui_scale;

      // Header bar
      ImGui::SetWindowFontScale(ui_scale * 0.86f);
      const char* hdr_text = "CUSTOM AGENTS";
      const ImVec2 hdr_sz = ImGui::CalcTextSize(hdr_text);
      wdl->AddText(ImVec2(list_x + pad_x, list_y + (hdr_h - hdr_sz.y) * 0.5f), kColCyan, hdr_text);

      char count_buf[32];
      std::snprintf(count_buf, sizeof(count_buf), "%zu / %zu", snap.selected_index + 1u,
                    snap.total_count);
      ImGui::SetWindowFontScale(ui_scale * 0.72f);
      const ImVec2 cnt_sz = ImGui::CalcTextSize(count_buf);
      const float rescan_w = 54.0f * ui_scale;
      const float rescan_h = 18.0f * ui_scale;
      const float rescan_x = list_x + list_w - pad_x - rescan_w;
      const float rescan_y = list_y + (hdr_h - rescan_h) * 0.5f;
      wdl->AddText(ImVec2(rescan_x - 8.0f * ui_scale - cnt_sz.x,
                          list_y + (hdr_h - cnt_sz.y) * 0.5f),
                   kColMuted, count_buf);

      ImGui::SetCursorScreenPos(ImVec2(rescan_x, rescan_y));
      if (ImGui::InvisibleButton("##ca_rescan", ImVec2(rescan_w, rescan_h))) {
        reg.Refresh();
      }
      const bool rescan_hov = ImGui::IsItemHovered();
      wdl->AddRectFilled(ImVec2(rescan_x, rescan_y), ImVec2(rescan_x + rescan_w, rescan_y + rescan_h),
                         rescan_hov ? IM_COL32(48, 36, 22, 230) : IM_COL32(16, 30, 44, 210));
      wdl->AddRect(ImVec2(rescan_x, rescan_y), ImVec2(rescan_x + rescan_w, rescan_y + rescan_h),
                   rescan_hov ? kColAmber : kColBorder, 0.0f, 0, 1.0f);
      ImGui::SetWindowFontScale(ui_scale * 0.66f);
      const ImVec2 rlbl_sz = ImGui::CalcTextSize("RESCAN");
      wdl->AddText(ImVec2(rescan_x + (rescan_w - rlbl_sz.x) * 0.5f,
                          rescan_y + (rescan_h - rlbl_sz.y) * 0.5f),
                   rescan_hov ? kColAmber : kColCyan, "RESCAN");

      wdl->AddLine(ImVec2(list_x, list_y + hdr_h), ImVec2(list_x + list_w, list_y + hdr_h),
                   kColBorder, 1.0f);

      // Scrollable body
      const float body_h = std::max(40.0f, list_h - hdr_h - foot_h);
      ImGui::SetCursorScreenPos(ImVec2(list_x, list_y + hdr_h));
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
      ImGui::PushStyleColor(ImGuiCol_ChildBg, kColBg);
      if (ImGui::BeginChild("##cd2_agent_scroll", ImVec2(list_w, body_h), ImGuiChildFlags_None)) {
        ImDrawList* cdl = ImGui::GetWindowDrawList();
        const float avail_w = ImGui::GetContentRegionAvail().x;
        const float row_h = 64.0f * ui_scale;
        const float av_sz = 48.0f * ui_scale;
        const float row_pad_x = 10.0f * ui_scale;
        const float row_pad_y = (row_h - av_sz) * 0.5f;

        if (want_scroll && !entries_.empty()) {
          const float scroll_y = ImGui::GetScrollY();
          const float row_top = static_cast<float>(focused_idx) * row_h;
          const float row_bot = row_top + row_h;
          if (row_top < scroll_y) {
            ImGui::SetScrollY(row_top);
          } else if (row_bot > scroll_y + body_h) {
            ImGui::SetScrollY(row_bot - body_h);
          }
        }

        for (size_t i = 0; i < entries_.size(); ++i) {
          const auto& e = entries_[i];
          const bool selected = (i == snap.selected_index);
          const bool is_focused = (i == focused_idx);
          const ImVec2 rp0 = ImGui::GetCursorScreenPos();
          const ImVec2 rp1(rp0.x + avail_w, rp0.y + row_h);

          ImGui::PushID(static_cast<int>(i));
          if (ImGui::InvisibleButton("##agent_row", ImVec2(avail_w, row_h))) {
            reg.ConfirmSelectionAndAdvance(i);
          }
          const bool hovered = ImGui::IsItemHovered();
          if (hovered && i != focused_idx &&
              (io.MouseDelta.x * io.MouseDelta.x + io.MouseDelta.y * io.MouseDelta.y > 0.25f)) {
            reg.PreviewByIndex(i);
          }
          ImGui::PopID();

          const ImVec2 box0(rp0.x + 3.0f * ui_scale, rp0.y + 2.0f * ui_scale);
          const ImVec2 box1(rp1.x - 3.0f * ui_scale, rp1.y - 2.0f * ui_scale);
          if (selected) {
            cdl->AddRectFilled(box0, box1, kColRowSel);
            if (is_focused) {
              cdl->AddRect(ImVec2(box0.x + 1.0f, box0.y + 1.0f),
                           ImVec2(box1.x - 1.0f, box1.y - 1.0f),
                           IM_COL32(222, 142, 63, 180), 0.0f, 0, 1.0f);
            }
            DrawCornerBrackets(cdl, box0, box1, 7.0f * ui_scale,
                               std::max(1.3f, 1.5f * ui_scale), kColBracket);
          } else if (is_focused) {
            cdl->AddRectFilled(box0, box1, kColRowFocus);
            DrawCornerBrackets(cdl, box0, box1, 7.0f * ui_scale,
                               std::max(1.3f, 1.5f * ui_scale), kColAmber);
          } else if (hovered) {
            cdl->AddRectFilled(box0, box1, kColRowHover);
          }
          cdl->AddLine(ImVec2(rp0.x + row_pad_x, rp1.y), ImVec2(rp1.x - row_pad_x, rp1.y),
                       kColHairline, 1.0f);

          // Avatar picture (viewport capture thumbnail if embedded, themed monogram fallback otherwise).
          const ImVec2 ap0(rp0.x + row_pad_x, rp0.y + row_pad_y);
          const ImVec2 ap1(ap0.x + av_sz, ap0.y + av_sz);
          const uint64_t tex_id = (i < textures_.size()) ? textures_[i] : 0ull;
          cdl->AddRectFilled(ap0, ap1, IM_COL32(12, 24, 38, 255));
          if (tex_id != 0ull) {
            ImVec2 uv0(0.0f, 0.0f), uv1(1.0f, 1.0f);
            if (e.thumb_width > 0u && e.thumb_height > 0u && e.thumb_width != e.thumb_height) {
              if (e.thumb_width > e.thumb_height) {
                const float crop = (1.0f - static_cast<float>(e.thumb_height) / e.thumb_width) * 0.5f;
                uv0.x = crop;
                uv1.x = 1.0f - crop;
              } else {
                const float crop = (1.0f - static_cast<float>(e.thumb_width) / e.thumb_height) * 0.5f;
                uv0.y = crop;
                uv1.y = 1.0f - crop;
              }
            }
            cdl->AddImage(static_cast<ImTextureID>(tex_id), ap0, ap1, uv0, uv1);
          } else {
            const ImU32 tint_bg = e.is_vanilla ? IM_COL32(24, 42, 58, 230)
                                               : ArgbToImU32(e.fallback_argb, 180u);
            cdl->AddRectFilled(ap0, ap1, tint_bg);
            cdl->AddRectFilledMultiColor(ap0, ap1, IM_COL32(0, 0, 0, 20), IM_COL32(0, 0, 0, 20),
                                         IM_COL32(0, 0, 0, 120), IM_COL32(0, 0, 0, 120));
            const std::string mono = MakeMonogram(e.display_name, e.is_vanilla);
            ImGui::SetWindowFontScale(ui_scale * 0.96f);
            const ImVec2 msz = ImGui::CalcTextSize(mono.c_str());
            cdl->AddText(ImVec2(ap0.x + (av_sz - msz.x) * 0.5f, ap0.y + (av_sz - msz.y) * 0.5f),
                         selected ? kColCyan : IM_COL32(190, 214, 224, 220), mono.c_str());
          }
          cdl->AddRect(ap0, ap1, selected ? kColCyan : (is_focused ? kColAmber : kColBorder), 0.0f,
                       0, 1.0f);

          // Text column
          const float tx = ap1.x + 10.0f * ui_scale;
          const float tw = std::max(40.0f, rp1.x - tx - 10.0f * ui_scale);
          cdl->PushClipRect(ImVec2(tx, rp0.y + 4.0f * ui_scale),
                            ImVec2(tx + tw, rp1.y - 4.0f * ui_scale), true);

          ImGui::SetWindowFontScale(ui_scale * 0.88f);
          const ImU32 title_col =
              selected ? kColCyan : ((is_focused || hovered) ? IM_COL32(228, 236, 240, 255) : kColMuted);
          const float line1_y = rp0.y + row_pad_y + 1.0f * ui_scale;
          cdl->AddText(ImVec2(tx, line1_y), title_col, e.display_name.c_str());

          if (selected) {
            ImGui::SetWindowFontScale(ui_scale * 0.58f);
            const ImVec2 act_sz = ImGui::CalcTextSize("ACTIVE");
            cdl->AddText(ImVec2(rp1.x - row_pad_x - act_sz.x, line1_y + 3.0f * ui_scale),
                         kColCyan, "ACTIVE");
          }

          ImGui::SetWindowFontScale(ui_scale * 0.68f);
          const float line2_y = line1_y + 18.0f * ui_scale;
          cdl->AddText(ImVec2(tx, line2_y), kColDim, e.subtitle.c_str());

          const float line3_y = line2_y + 14.0f * ui_scale;
          if (!e.is_vanilla) {
            const float sw_sz = 8.0f * ui_scale;
            const ImVec2 sp0(tx, line3_y + 2.0f * ui_scale);
            const ImVec2 sp1(tx + sw_sz, line3_y + 2.0f * ui_scale + sw_sz);
            cdl->AddRectFilled(sp0, sp1, ArgbToImU32(e.fallback_argb, 255u));
            cdl->AddRect(sp0, sp1, kColBorder, 0.0f, 0, 1.0f);
            char fb_buf[48];
            std::snprintf(fb_buf, sizeof(fb_buf), "FALLBACK H%u C%u",
                          static_cast<unsigned>(e.fallback_head_id + 1u),
                          static_cast<unsigned>(e.fallback_color_id + 1u));
            cdl->AddText(ImVec2(sp1.x + 5.0f * ui_scale, line3_y),
                         (selected || is_focused) ? kColMuted : kColDim, fb_buf);
          } else {
            cdl->AddText(ImVec2(tx, line3_y),
                         (selected || is_focused) ? kColMuted : kColDim, "USES SELECTED HEAD");
          }

          cdl->PopClipRect();
        }
      }
      ImGui::EndChild();
      ImGui::PopStyleColor();
      ImGui::PopStyleVar();

      // Footer bar
      const float foot_y = list_y + list_h - foot_h;
      wdl->AddLine(ImVec2(list_x, foot_y), ImVec2(list_x + list_w, foot_y), kColBorder, 1.0f);
      ImGui::SetWindowFontScale(ui_scale * 0.60f);
      if (env_override_) {
        std::string msg = "ENV: " + env_name_;
        const ImVec2 fsz = ImGui::CalcTextSize(msg.c_str());
        wdl->AddText(ImVec2(list_x + pad_x, foot_y + (foot_h - fsz.y) * 0.5f), kColAmber,
                     msg.c_str());
      } else if (!status_note_.empty()) {
        const ImVec2 fsz = ImGui::CalcTextSize(status_note_.c_str());
        wdl->AddText(ImVec2(list_x + pad_x, foot_y + (foot_h - fsz.y) * 0.5f), kColAmber,
                     status_note_.c_str());
      } else {
        const char* hint = "A/ENTER SELECT  |  Y RESCAN  |  B/ESC BACK";
        const ImVec2 fsz = ImGui::CalcTextSize(hint);
        wdl->AddText(ImVec2(list_x + pad_x, foot_y + (foot_h - fsz.y) * 0.5f), kColDim, hint);
      }
    }
    ImGui::End();

    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(5);
    return true;
  }

  bool NeedsContinuousPaint() const override {
    return CustomAgentRegistry::Instance().IsScreen13Active();
  }

  bool WantsExclusiveInput() const override { return false; }

 private:
  void ReleaseTextures() {
    auto& reg = CustomAgentRegistry::Instance();
    for (uint64_t tex_id : textures_) {
      if (tex_id != 0ull) reg.DestroyUiTexture(tex_id);
    }
    textures_.clear();
  }

  bool prev_lbr_ = false;
  bool prev_rbr_ = false;
  uint64_t loaded_gen_ = 0;
  std::vector<AgentListEntry> entries_;
  std::vector<uint64_t> textures_;
  std::string status_note_;
  bool env_override_ = false;
  std::string env_name_;
};

}  // namespace

CustomAgentRegistry& CustomAgentRegistry::Instance() {
  static CustomAgentRegistry inst;
  return inst;
}

ModeBucket CustomAgentRegistry::BucketForGameMode(uint32_t game_mode) {
  if (game_mode == 0u) return ModeBucket::kCampaign;
  if (game_mode == 9u) return ModeBucket::kDeluge;
  return ModeBucket::kMultiplayer;
}

const char* CustomAgentRegistry::BucketKey(ModeBucket b) {
  switch (b) {
    case ModeBucket::kCampaign:
      return "campaign";
    case ModeBucket::kDeluge:
      return "deluge";
    case ModeBucket::kMultiplayer:
      return "multiplayer";
  }
  return "campaign";
}

const char* CustomAgentRegistry::BucketLabel(ModeBucket b) {
  switch (b) {
    case ModeBucket::kCampaign:
      return "Campaign";
    case ModeBucket::kDeluge:
      return "Deluge";
    case ModeBucket::kMultiplayer:
      return "Multiplayer";
  }
  return "Campaign";
}

void CustomAgentRegistry::Initialize(const std::filesystem::path& user_data_root,
                                     const std::filesystem::path& exe_dir) {
  std::lock_guard<std::mutex> lock(mu_);
  user_data_root_ = user_data_root;
  exe_dir_ = exe_dir;
  sidecar_path_ = user_data_root_ / "custom_agents.toml";

  std::error_code ec;
  if (!exe_dir_.empty()) {
    std::filesystem::create_directories(exe_dir_ / "custom_agents", ec);
  }
  initialized_ = true;
  LoadSidecarLocked();
  ScanFoldersLocked();
  selected_index_ = ResolveSelectionLocked(profiles_[static_cast<size_t>(active_mode_)]);
  CustomAgentP2P::Instance().Initialize(user_data_root_, p2p_settings_);
  ApplySelectionToRendererLocked();
  REXLOG_INFO("CustomAgentRegistry: initialized ({} bundle(s) found, sidecar='{}')",
              bundles_.size(), sidecar_path_.string());
}

void CustomAgentRegistry::Shutdown() {
  std::lock_guard<std::mutex> lock(tex_cb_mu_);
  create_tex_fn_ = nullptr;
  destroy_tex_fn_ = nullptr;
}

void CustomAgentRegistry::SetTextureCallbacks(CreateTextureFn create_fn,
                                                DestroyTextureFn destroy_fn) {
  std::lock_guard<std::mutex> lock(tex_cb_mu_);
  create_tex_fn_ = std::move(create_fn);
  destroy_tex_fn_ = std::move(destroy_fn);
}

uint64_t CustomAgentRegistry::CreateUiTexture(uint32_t w, uint32_t h, const uint8_t* rgba) const {
  CreateTextureFn fn;
  {
    std::lock_guard<std::mutex> lock(tex_cb_mu_);
    fn = create_tex_fn_;
  }
  return fn ? fn(w, h, rgba) : 0ull;
}

void CustomAgentRegistry::DestroyUiTexture(uint64_t tex_id) const {
  if (tex_id == 0ull) return;
  DestroyTextureFn fn;
  {
    std::lock_guard<std::mutex> lock(tex_cb_mu_);
    fn = destroy_tex_fn_;
  }
  if (fn) fn(tex_id);
}

void CustomAgentRegistry::LoadSidecarLocked() {
  std::ifstream ifs(sidecar_path_, std::ios::binary);
  if (!ifs.is_open()) return;

  int section = -1;
  std::string line;
  while (std::getline(ifs, line)) {
    const auto hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    line = Trim(std::move(line));
    if (line.empty()) continue;
    if (line.front() == '[' && line.back() == ']') {
      const std::string hdr = Trim(line.substr(1, line.size() - 2));
      if (hdr == "modes.campaign") section = 0;
      else if (hdr == "modes.deluge") section = 1;
      else if (hdr == "modes.multiplayer") section = 2;
      else if (hdr == "p2p") section = 3;
      else section = -1;
      continue;
    }
    if (section < 0 || section > 3) continue;
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = Trim(line.substr(0, eq));
    const std::string val = UnquoteToml(line.substr(eq + 1));
    if (section == 3) {
      if (key == "policy") {
        if (val == "auto") p2p_settings_.policy = P2pPolicy::kAuto;
        else if (val == "prompt") p2p_settings_.policy = P2pPolicy::kPrompt;
        else if (val == "off") p2p_settings_.policy = P2pPolicy::kOff;
      } else if (key == "allow_download") {
        if (val == "false" || val == "0" || val == "off") {
          p2p_settings_.allow_download = false;
        } else if (val == "true" || val == "1" || val == "on") {
          p2p_settings_.allow_download = true;
        }
      } else if (key == "max_receive_mb") {
        const int mb = std::clamp(std::atoi(val.c_str()), 1, 64);
        p2p_settings_.max_receive_bytes = static_cast<uint32_t>(mb) * 1024u * 1024u;
      }
      continue;
    }
    auto& prof = profiles_[section];
    if (key == "active_uuid") {
      prof.active_uuid = val;
    } else if (key == "active_sha256") {
      prof.active_sha256 = val;
    } else if (key == "fallback_head_id") {
      prof.fallback_head_id =
          static_cast<uint8_t>(std::clamp(std::atoi(val.c_str()), 0, 3));
    } else if (key == "fallback_color_id") {
      prof.fallback_color_id =
          static_cast<uint8_t>(std::clamp(std::atoi(val.c_str()), 0, 3));
    } else if (key == "fallback_argb") {
      prof.fallback_argb = static_cast<uint32_t>(std::strtoul(val.c_str(), nullptr, 16));
    }
  }
}

void CustomAgentRegistry::SaveSidecarLocked() const {
  if (sidecar_path_.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(sidecar_path_.parent_path(), ec);

  std::ostringstream os;
  const char* pol_str = (p2p_settings_.policy == P2pPolicy::kOff)
                            ? "off"
                            : (p2p_settings_.policy == P2pPolicy::kPrompt ? "prompt" : "auto");
  os << "version = 1\n\n[p2p]\n"
     << "policy = \"" << pol_str << "\"\n"
     << "allow_download = " << (p2p_settings_.allow_download ? "true" : "false") << "\n"
     << "max_receive_mb = " << (p2p_settings_.max_receive_bytes / (1024u * 1024u)) << "\n";
  for (int i = 0; i < 3; ++i) {
    const auto& p = profiles_[i];
    char argb_buf[16];
    std::snprintf(argb_buf, sizeof(argb_buf), "%08X", p.fallback_argb);
    os << "\n[modes." << BucketKey(static_cast<ModeBucket>(i)) << "]\n"
       << "active_uuid = \"" << EscapeToml(p.active_uuid) << "\"\n"
       << "active_sha256 = \"" << EscapeToml(p.active_sha256) << "\"\n"
       << "fallback_head_id = " << static_cast<unsigned>(p.fallback_head_id) << "\n"
       << "fallback_color_id = " << static_cast<unsigned>(p.fallback_color_id) << "\n"
       << "fallback_argb = \"" << argb_buf << "\"\n";
  }

  const auto tmp = sidecar_path_.string() + ".tmp";
  {
    std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
      REXLOG_WARN("CustomAgentRegistry: failed writing '{}'", tmp);
      return;
    }
    const std::string data = os.str();
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
  }
  const std::wstring wtmp = std::filesystem::path(tmp).wstring();
  const std::wstring wdst = sidecar_path_.wstring();
  if (!MoveFileExW(wtmp.c_str(), wdst.c_str(), MOVEFILE_REPLACE_EXISTING)) {
    REXLOG_WARN("CustomAgentRegistry: MoveFileExW failed for '{}'", sidecar_path_.string());
  }
}

void CustomAgentRegistry::ScanFoldersLocked() {
  bundles_.clear();
  last_scan_status_.clear();
  std::unordered_set<std::string> seen_sha;
  size_t rejected = 0;

  std::vector<std::filesystem::path> roots;
  if (!exe_dir_.empty()) roots.push_back(exe_dir_ / "custom_agents");
  if (!user_data_root_.empty()) roots.push_back(user_data_root_ / "custom_agents");

  for (const auto& dir : roots) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec) || ec) continue;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
      std::error_code eec;
      if (!entry.is_regular_file(eec) || eec) continue;
      auto ext = entry.path().extension().string();
      std::transform(ext.begin(), ext.end(), ext.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (ext != ".cd2agent") continue;

      Cd2AgentSummary sum{};
      std::string err;
      if (!LoadCd2AgentSummary(entry.path().string(), sum, err)) {
        ++rejected;
        REXLOG_WARN("CustomAgentRegistry: skipped '{}': {}", entry.path().string(), err);
        continue;
      }
      if (!seen_sha.insert(sum.sha256_hex).second) continue;
      bundles_.push_back(std::move(sum));
    }
  }

  std::sort(bundles_.begin(), bundles_.end(),
            [](const Cd2AgentSummary& a, const Cd2AgentSummary& b) {
              return a.display_name < b.display_name;
            });
  std::unordered_map<std::string, std::string> sha_to_path;
  sha_to_path.reserve(bundles_.size());
  for (const auto& b : bundles_) {
    if (!b.sha256_hex.empty() && !b.path.empty()) {
      sha_to_path.emplace(b.sha256_hex, b.path);
    }
  }
  CustomAgentP2P::Instance().SetLocalFolderBundles(sha_to_path);
  if (rejected > 0) {
    last_scan_status_ = std::to_string(rejected) + " invalid file(s) skipped (see log)";
  }
  ++list_gen_;
}

size_t CustomAgentRegistry::ResolveSelectionLocked(const ModeProfile& prof) const {
  if (prof.active_sha256.empty() && prof.active_uuid.empty()) return 0u;
  if (!prof.active_sha256.empty()) {
    for (size_t i = 0; i < bundles_.size(); ++i) {
      if (bundles_[i].sha256_hex == prof.active_sha256) return i + 1u;
    }
  }
  if (!prof.active_uuid.empty()) {
    for (size_t i = 0; i < bundles_.size(); ++i) {
      if (bundles_[i].uuid == prof.active_uuid) return i + 1u;
    }
  }
  return 0u;
}

void CustomAgentRegistry::ApplySelectionToRendererLocked() {
  auto& renderer = CustomAgentRenderer::Instance();
  const auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  if (selected_index_ == 0u || selected_index_ > bundles_.size()) {
    renderer.SetActiveBundlePath("");
    if (renderer.HasEnvOverride()) {
      CustomAgentP2P::Instance().SetLocalBundle(renderer.GetEnvOverridePath(), true,
                                                prof.fallback_head_id, prof.fallback_color_id,
                                                prof.fallback_argb);
    } else {
      CustomAgentP2P::Instance().SetLocalBundle("", false, prof.fallback_head_id,
                                                prof.fallback_color_id, prof.fallback_argb);
    }
  } else {
    const auto& b = bundles_[selected_index_ - 1u];
    const std::string effective =
        renderer.HasEnvOverride() ? renderer.GetEnvOverridePath() : b.path;
    renderer.SetActiveBundlePath(b.path);
    CustomAgentP2P::Instance().SetLocalBundle(effective,
                                              renderer.HasEnvOverride() ? true : b.allow_p2p_share,
                                              prof.fallback_head_id, prof.fallback_color_id,
                                              prof.fallback_argb);
  }
}

void CustomAgentRegistry::Refresh() {
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_) return;
  ScanFoldersLocked();
  selected_index_ = ResolveSelectionLocked(profiles_[static_cast<size_t>(active_mode_)]);
  ApplySelectionToRendererLocked();
  REXLOG_INFO("CustomAgentRegistry: rescanned ({} bundle(s), selected={})", bundles_.size(),
              selected_index_);
}

void CustomAgentRegistry::NotifyScreen13Tick(uint32_t game_mode, int32_t panel_idx,
                                               int32_t item_idx) {
  screen13_last_ms_.store(SteadyNowMs(), std::memory_order_release);
  screen13_panel_idx_.store(panel_idx, std::memory_order_release);
  screen13_item_idx_.store(item_idx, std::memory_order_release);
  const ModeBucket bucket = BucketForGameMode(game_mode);
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_ || bucket == active_mode_) return;
  active_mode_ = bucket;
  selected_index_ = ResolveSelectionLocked(profiles_[static_cast<size_t>(active_mode_)]);
  focused_index_.store(selected_index_, std::memory_order_release);
  ApplySelectionToRendererLocked();
}

AgentUiFocus CustomAgentRegistry::GetUiFocus() const {
  return static_cast<AgentUiFocus>(ui_focus_.load(std::memory_order_acquire));
}

size_t CustomAgentRegistry::GetFocusedIndex() const {
  return focused_index_.load(std::memory_order_acquire);
}

void CustomAgentRegistry::SetFocusedIndex(size_t idx) {
  size_t total = 1u;
  {
    std::lock_guard<std::mutex> lock(mu_);
    total = bundles_.size() + 1u;
  }
  focused_index_.store(total > 0u ? (idx % total) : 0u, std::memory_order_release);
}

void CustomAgentRegistry::SetListOpen(bool open) {
  if (open) {
    size_t cur = 0u;
    {
      std::lock_guard<std::mutex> lock(mu_);
      cur = selected_index_;
    }
    focused_index_.store(cur, std::memory_order_release);
    scroll_to_focused_.store(true, std::memory_order_release);
    ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kListOpen), std::memory_order_release);
    ui_list_open_.store(true, std::memory_order_release);
  } else {
    ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kVanillaGrid), std::memory_order_release);
    ui_list_open_.store(false, std::memory_order_release);
  }
}

bool CustomAgentRegistry::ConsumeScrollToFocused() {
  return scroll_to_focused_.exchange(false, std::memory_order_acq_rel);
}

bool CustomAgentRegistry::FilterScreen13Pad(uint16_t& inout_buttons, int16_t& inout_lx,
                                            int16_t& inout_ly) {
  constexpr uint16_t kBtnUp = 0x0001u;
  constexpr uint16_t kBtnDown = 0x0002u;
  constexpr uint16_t kBtnLeft = 0x0004u;
  constexpr uint16_t kBtnRight = 0x0008u;
  constexpr uint16_t kBtnA = 0x1000u;
  constexpr uint16_t kBtnB = 0x2000u;
  constexpr uint16_t kBtnX = 0x4000u;
  constexpr uint16_t kBtnY = 0x8000u;
  constexpr uint16_t kBlockListMask =
      kBtnUp | kBtnDown | kBtnLeft | kBtnRight | kBtnA | kBtnB | kBtnX | kBtnY;
  constexpr uint16_t kBlockPlusMask = kBlockListMask;
  constexpr int16_t kStickThresh = 16000;
  constexpr int64_t kRepeatInitMs = 320;
  constexpr int64_t kRepeatStepMs = 85;

  std::lock_guard<std::mutex> nav_lock(nav_mu_);
  if (!IsScreen13Active()) {
    nav_prev_btns_ = 0u;
    nav_suppress_until_rel_ = 0u;
    nav_ud_next_repeat_ms_ = 0;
    nav_ud_dir_ = 0;
    nav_prev_stick_x_ = 0;
    nav_prev_stick_y_ = 0;
    nav_stick_suppress_x_ = false;
    nav_stick_suppress_y_ = false;
    ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kVanillaGrid), std::memory_order_release);
    ui_list_open_.store(false, std::memory_order_release);
    return false;
  }

  const uint16_t raw_btns = inout_buttons;
  const int16_t raw_lx = inout_lx;
  const int16_t raw_ly = inout_ly;
  const uint16_t pressed = static_cast<uint16_t>(raw_btns & ~nav_prev_btns_);
  nav_prev_btns_ = raw_btns;

  const int8_t stick_x = (raw_lx < -kStickThresh) ? -1 : ((raw_lx > kStickThresh) ? 1 : 0);
  const int8_t stick_y = (raw_ly > kStickThresh) ? -1 : ((raw_ly < -kStickThresh) ? 1 : 0);
  const bool stick_left_edge = (stick_x < 0 && nav_prev_stick_x_ >= 0);
  const bool stick_right_edge = (stick_x > 0 && nav_prev_stick_x_ <= 0);
  nav_prev_stick_x_ = stick_x;
  nav_prev_stick_y_ = stick_y;
  if (stick_x == 0) nav_stick_suppress_x_ = false;
  if (stick_y == 0) nav_stick_suppress_y_ = false;

  // Release latched suppression bits once the physical button is let go.
  nav_suppress_until_rel_ &= raw_btns;

  bool modified = false;
  const auto apply_suppress = [&](uint16_t mask) {
    if ((inout_buttons & mask) != 0u) {
      inout_buttons &= static_cast<uint16_t>(~mask);
      modified = true;
    }
  };

  if (nav_suppress_until_rel_ != 0u) {
    apply_suppress(nav_suppress_until_rel_);
  }
  if (nav_stick_suppress_x_ && inout_lx != 0) {
    inout_lx = 0;
    modified = true;
  }
  if (nav_stick_suppress_y_ && inout_ly != 0) {
    inout_ly = 0;
    modified = true;
  }

  AgentUiFocus focus = static_cast<AgentUiFocus>(ui_focus_.load(std::memory_order_acquire));

  const auto enter_list = [&]() {
    size_t cur = 0u;
    {
      std::lock_guard<std::mutex> lock(mu_);
      cur = selected_index_;
    }
    focused_index_.store(cur, std::memory_order_release);
    scroll_to_focused_.store(true, std::memory_order_release);
    ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kListOpen), std::memory_order_release);
    ui_list_open_.store(true, std::memory_order_release);
    nav_ud_dir_ = 0;
    nav_ud_next_repeat_ms_ = 0;
    nav_suppress_until_rel_ |= (raw_btns & kBlockListMask);
    nav_stick_suppress_x_ = (stick_x != 0);
    nav_stick_suppress_y_ = (stick_y != 0);
    apply_suppress(kBlockListMask);
    inout_lx = 0;
    inout_ly = 0;
    modified = true;
  };

  const auto exit_to_grid = [&]() {
    ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kVanillaGrid), std::memory_order_release);
    ui_list_open_.store(false, std::memory_order_release);
    nav_ud_dir_ = 0;
    nav_ud_next_repeat_ms_ = 0;
    nav_suppress_until_rel_ |= (raw_btns & kBlockListMask);
    nav_stick_suppress_x_ = (stick_x != 0);
    nav_stick_suppress_y_ = (stick_y != 0);
    apply_suppress(kBlockListMask);
    inout_lx = 0;
    inout_ly = 0;
    modified = true;
  };

  if (focus == AgentUiFocus::kVanillaGrid) {
    const int32_t panel_idx = screen13_panel_idx_.load(std::memory_order_acquire);
    const int32_t item_idx = screen13_item_idx_.load(std::memory_order_acquire);
    if (panel_idx == 2) return modified;
    // Quick shortcut: X opens Custom Agents from anywhere on the head selection grid.
    if ((pressed & kBtnX) != 0u) {
      enter_list();
      return true;
    }
    // Spatial nav: pressing Left from H3 (panel 1, item 0) focuses the adjacent '+' button.
    if (panel_idx == 1 && item_idx == 0 && ((pressed & kBtnLeft) != 0u || stick_left_edge)) {
      ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kPlusFocused), std::memory_order_release);
      nav_suppress_until_rel_ |= (raw_btns & kBtnLeft);
      nav_stick_suppress_x_ = (stick_x != 0);
      apply_suppress(kBtnLeft);
      inout_lx = 0;
      modified = true;
    }
    return modified;
  }

  if (focus == AgentUiFocus::kPlusFocused) {
    if ((pressed & (kBtnA | kBtnX)) != 0u) {
      enter_list();
      return true;
    }
    if ((pressed & (kBtnRight | kBtnB)) != 0u || stick_right_edge) {
      exit_to_grid();
      return true;
    }
    // Stay cleanly parked on '+' without letting Screen 13 move/select underneath.
    apply_suppress(kBlockPlusMask);
    if (inout_lx != 0 || inout_ly != 0) {
      inout_lx = 0;
      inout_ly = 0;
      modified = true;
    }
    return modified;
  }

  // focus == AgentUiFocus::kListOpen
  if ((pressed & (kBtnB | kBtnX)) != 0u) {
    CancelListPreview();
    nav_ud_dir_ = 0;
    nav_ud_next_repeat_ms_ = 0;
    nav_suppress_until_rel_ |= (raw_btns & kBlockListMask);
    nav_stick_suppress_x_ = (stick_x != 0);
    nav_stick_suppress_y_ = (stick_y != 0);
    apply_suppress(kBlockListMask);
    inout_lx = 0;
    inout_ly = 0;
    return true;
  }
  if ((pressed & kBtnY) != 0u) {
    Refresh();
  }
  if ((pressed & kBtnA) != 0u) {
    ConfirmSelectionAndAdvance(focused_index_.load(std::memory_order_acquire));
    nav_ud_dir_ = 0;
    nav_ud_next_repeat_ms_ = 0;
    nav_suppress_until_rel_ |= (raw_btns & kBlockListMask);
    nav_stick_suppress_x_ = (stick_x != 0);
    nav_stick_suppress_y_ = (stick_y != 0);
    apply_suppress(kBlockListMask);
    inout_lx = 0;
    inout_ly = 0;
    return true;
  }

  int8_t ud_dir = 0;
  if ((raw_btns & kBtnUp) != 0u || stick_y < 0) ud_dir = -1;
  else if ((raw_btns & kBtnDown) != 0u || stick_y > 0) ud_dir = 1;

  const int64_t now = SteadyNowMs();
  bool step_ud = false;
  if (ud_dir == 0) {
    nav_ud_dir_ = 0;
    nav_ud_next_repeat_ms_ = 0;
  } else if (ud_dir != nav_ud_dir_) {
    nav_ud_dir_ = ud_dir;
    nav_ud_next_repeat_ms_ = now + kRepeatInitMs;
    step_ud = true;
  } else if (nav_ud_next_repeat_ms_ != 0 && now >= nav_ud_next_repeat_ms_) {
    nav_ud_next_repeat_ms_ = now + kRepeatStepMs;
    step_ud = true;
  }

  if (step_ud) {
    size_t total = 1u;
    {
      std::lock_guard<std::mutex> lock(mu_);
      total = bundles_.size() + 1u;
    }
    if (total > 0u) {
      const size_t cur = std::min(focused_index_.load(std::memory_order_acquire), total - 1u);
      const size_t next = (ud_dir < 0) ? ((cur + total - 1u) % total) : ((cur + 1u) % total);
      PreviewByIndex(next);
      scroll_to_focused_.store(true, std::memory_order_release);
    }
  }

  // Consume all face/color navigation inputs while the list overlay is open.
  apply_suppress(kBlockListMask);
  if (inout_lx != 0 || inout_ly != 0) {
    inout_lx = 0;
    inout_ly = 0;
    modified = true;
  }
  return modified;
}

bool CustomAgentRegistry::IsScreen13Active() const {
  const int64_t last = screen13_last_ms_.load(std::memory_order_acquire);
  return last != 0 && (SteadyNowMs() - last) <= 250;
}

int32_t CustomAgentRegistry::GetScreen13PanelIndex() const {
  return screen13_panel_idx_.load(std::memory_order_acquire);
}

void CustomAgentRegistry::SelectByIndex(size_t idx) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_) return;
  const size_t total = bundles_.size() + 1u;
  selected_index_ = idx % total;
  auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  if (selected_index_ == 0u) {
    prof.active_uuid.clear();
    prof.active_sha256.clear();
  } else {
    const auto& b = bundles_[selected_index_ - 1u];
    prof.active_uuid = b.uuid;
    prof.active_sha256 = b.sha256_hex;
    prof.fallback_head_id = b.fallback_head_id;
    prof.fallback_color_id = b.fallback_color_id;
    prof.fallback_argb = b.fallback_argb;
    pending_fallback_head_ = b.fallback_head_id;
    pending_fallback_color_ = b.fallback_color_id;
    pending_fallback_argb_ = b.fallback_argb;
    pending_fallback_apply_ = true;
    pending_fallback_advance_ = false;
  }
  ApplySelectionToRendererLocked();
  SaveSidecarLocked();
  focused_index_.store(selected_index_, std::memory_order_release);
  scroll_to_focused_.store(true, std::memory_order_release);
  REXLOG_INFO("CustomAgentRegistry: [{}] selected idx={} ({}, fallback=H{} C{})",
              BucketLabel(active_mode_), selected_index_,
              selected_index_ == 0u ? "VANILLA" : bundles_[selected_index_ - 1u].display_name,
              static_cast<unsigned>(prof.fallback_head_id + 1u),
              static_cast<unsigned>(prof.fallback_color_id + 1u));
}

void CustomAgentRegistry::PreviewByIndex(size_t idx) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_) return;
  const size_t total = bundles_.size() + 1u;
  const size_t target = idx % total;
  focused_index_.store(target, std::memory_order_release);

  auto& renderer = CustomAgentRenderer::Instance();
  const auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  if (target == 0u) {
    renderer.SetActiveBundlePath("");
    pending_fallback_head_ = prof.fallback_head_id;
    pending_fallback_color_ = prof.fallback_color_id;
    pending_fallback_argb_ = prof.fallback_argb;
  } else {
    const auto& b = bundles_[target - 1u];
    renderer.SetActiveBundlePath(b.path);
    pending_fallback_head_ = b.fallback_head_id;
    pending_fallback_color_ = b.fallback_color_id;
    pending_fallback_argb_ = b.fallback_argb;
  }
  pending_fallback_apply_ = true;
  pending_fallback_advance_ = false;
}

void CustomAgentRegistry::ConfirmSelectionAndAdvance(size_t idx) {
  bool advance = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!initialized_) return;
    const size_t total = bundles_.size() + 1u;
    selected_index_ = idx % total;
    auto& prof = profiles_[static_cast<size_t>(active_mode_)];
    if (selected_index_ == 0u) {
      prof.active_uuid.clear();
      prof.active_sha256.clear();
      pending_fallback_head_ = prof.fallback_head_id;
      pending_fallback_color_ = prof.fallback_color_id;
      pending_fallback_argb_ = prof.fallback_argb;
      pending_fallback_apply_ = true;
      pending_fallback_advance_ = false;
    } else {
      const auto& b = bundles_[selected_index_ - 1u];
      prof.active_uuid = b.uuid;
      prof.active_sha256 = b.sha256_hex;
      prof.fallback_head_id = b.fallback_head_id;
      prof.fallback_color_id = b.fallback_color_id;
      prof.fallback_argb = b.fallback_argb;
      pending_fallback_head_ = b.fallback_head_id;
      pending_fallback_color_ = b.fallback_color_id;
      pending_fallback_argb_ = b.fallback_argb;
      pending_fallback_apply_ = true;
      pending_fallback_advance_ = true;
      advance = true;
    }
    ApplySelectionToRendererLocked();
    SaveSidecarLocked();
    focused_index_.store(selected_index_, std::memory_order_release);
    REXLOG_INFO("CustomAgentRegistry: [{}] confirmed idx={} ({}, fallback=H{} C{}, advance={})",
                BucketLabel(active_mode_), selected_index_,
                selected_index_ == 0u ? "VANILLA" : bundles_[selected_index_ - 1u].display_name,
                static_cast<unsigned>(prof.fallback_head_id + 1u),
                static_cast<unsigned>(prof.fallback_color_id + 1u), advance ? 1 : 0);
  }
  ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kVanillaGrid), std::memory_order_release);
  ui_list_open_.store(false, std::memory_order_release);
}

void CustomAgentRegistry::CancelListPreview() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!initialized_) return;
    const auto& prof = profiles_[static_cast<size_t>(active_mode_)];
    ApplySelectionToRendererLocked();
    pending_fallback_head_ = prof.fallback_head_id;
    pending_fallback_color_ = prof.fallback_color_id;
    pending_fallback_argb_ = prof.fallback_argb;
    pending_fallback_apply_ = true;
    pending_fallback_advance_ = false;
    focused_index_.store(selected_index_, std::memory_order_release);
  }
  ui_focus_.store(static_cast<uint8_t>(AgentUiFocus::kVanillaGrid), std::memory_order_release);
  ui_list_open_.store(false, std::memory_order_release);
}

void CustomAgentRegistry::SelectNext() {
  size_t cur = 0, total = 1;
  {
    std::lock_guard<std::mutex> lock(mu_);
    cur = selected_index_;
    total = bundles_.size() + 1u;
  }
  SelectByIndex((cur + 1u) % total);
}

void CustomAgentRegistry::SelectPrev() {
  size_t cur = 0, total = 1;
  {
    std::lock_guard<std::mutex> lock(mu_);
    cur = selected_index_;
    total = bundles_.size() + 1u;
  }
  SelectByIndex((cur + total - 1u) % total);
}

void CustomAgentRegistry::RecordVanillaHead(uint32_t head_id) {
  if (head_id > 3u) return;
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_ || !IsScreen13Active()) return;
  auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  if (prof.fallback_head_id == static_cast<uint8_t>(head_id)) return;
  prof.fallback_head_id = static_cast<uint8_t>(head_id);
  ApplySelectionToRendererLocked();
  SaveSidecarLocked();
}

void CustomAgentRegistry::RecordVanillaColor(uint32_t color_id, uint32_t argb) {
  if (color_id > 3u) return;
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_ || !IsScreen13Active()) return;
  auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  if (prof.fallback_color_id == static_cast<uint8_t>(color_id) && prof.fallback_argb == argb) {
    return;
  }
  prof.fallback_color_id = static_cast<uint8_t>(color_id);
  prof.fallback_argb = argb;
  ApplySelectionToRendererLocked();
  SaveSidecarLocked();
}

bool CustomAgentRegistry::ConsumePendingFallback(uint8_t& out_head_id, uint8_t& out_color_id,
                                                   uint32_t& out_argb,
                                                   bool& out_advance_to_color) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!pending_fallback_apply_) return false;
  pending_fallback_apply_ = false;
  out_head_id = pending_fallback_head_;
  out_color_id = pending_fallback_color_;
  out_argb = pending_fallback_argb_;
  out_advance_to_color = pending_fallback_advance_;
  pending_fallback_advance_ = false;
  return true;
}

bool CustomAgentRegistry::IsCustomAgentDownloadEnabled() const {
  std::lock_guard<std::mutex> lock(mu_);
  return p2p_settings_.allow_download && p2p_settings_.policy == P2pPolicy::kAuto;
}

void CustomAgentRegistry::SetCustomAgentDownloadEnabled(bool enabled) {
  std::lock_guard<std::mutex> lock(mu_);
  const bool prev = p2p_settings_.allow_download && p2p_settings_.policy == P2pPolicy::kAuto;
  p2p_settings_.allow_download = enabled;
  if (enabled && p2p_settings_.policy == P2pPolicy::kOff) {
    p2p_settings_.policy = P2pPolicy::kAuto;
  }
  if (!initialized_) return;
  if (prev == enabled) return;
  CustomAgentP2P::Instance().SetSettings(p2p_settings_);
  SaveSidecarLocked();
  REXLOG_INFO("CustomAgentRegistry: custom agent downloads -> {}", enabled ? "ON" : "OFF");
}

RegistrySnapshot CustomAgentRegistry::GetSnapshot() const {
  std::lock_guard<std::mutex> lock(mu_);
  RegistrySnapshot snap{};
  snap.mode = active_mode_;
  snap.selected_index = selected_index_;
  snap.total_count = bundles_.size() + 1u;
  const auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  snap.fallback_head_id = prof.fallback_head_id;
  snap.fallback_color_id = prof.fallback_color_id;
  snap.fallback_argb = prof.fallback_argb;
  snap.status_note = last_scan_status_;

  auto& renderer = CustomAgentRenderer::Instance();
  if (renderer.HasEnvOverride()) {
    snap.env_override = true;
    snap.env_override_name = BaseFilename(renderer.GetEnvOverridePath());
  }

  if (selected_index_ == 0u || selected_index_ > bundles_.size()) {
    snap.display_name = "VANILLA";
    snap.subtitle = std::string(BucketLabel(active_mode_)) + " - Standard Crackdown 2 Agent";
  } else {
    const auto& b = bundles_[selected_index_ - 1u];
    snap.display_name = b.display_name;
    snap.subtitle = std::string(BucketLabel(active_mode_)) + " - v" + b.version;
    if (!b.author.empty()) snap.subtitle += " by " + b.author;
    if (!b.evolution_mode.empty()) snap.subtitle += " [" + b.evolution_mode + "]";
  }
  return snap;
}

uint64_t CustomAgentRegistry::GetListGeneration() const {
  std::lock_guard<std::mutex> lock(mu_);
  return list_gen_;
}

uint64_t CustomAgentRegistry::GetListEntries(std::vector<AgentListEntry>& out_entries,
                                             size_t& out_selected, std::string& out_status_note,
                                             bool& out_env_override, std::string& out_env_name,
                                             ModeBucket& out_mode) const {
  std::lock_guard<std::mutex> lock(mu_);
  out_entries.clear();
  out_entries.reserve(bundles_.size() + 1u);

  const auto& prof = profiles_[static_cast<size_t>(active_mode_)];
  AgentListEntry vanilla{};
  vanilla.is_vanilla = true;
  vanilla.key = "vanilla";
  vanilla.display_name = "VANILLA";
  vanilla.subtitle = std::string(BucketLabel(active_mode_)) + " - Standard Agent";
  vanilla.fallback_head_id = prof.fallback_head_id;
  vanilla.fallback_color_id = prof.fallback_color_id;
  vanilla.fallback_argb = prof.fallback_argb;
  out_entries.push_back(std::move(vanilla));

  for (const auto& b : bundles_) {
    AgentListEntry e{};
    e.is_vanilla = false;
    e.key = b.sha256_hex;
    e.display_name = b.display_name;
    e.subtitle = "v" + b.version;
    if (!b.author.empty()) e.subtitle += " by " + b.author;
    if (!b.evolution_mode.empty()) e.subtitle += " [" + b.evolution_mode + "]";
    e.fallback_head_id = b.fallback_head_id;
    e.fallback_color_id = b.fallback_color_id;
    e.fallback_argb = b.fallback_argb;
    e.thumb_width = b.thumb_width;
    e.thumb_height = b.thumb_height;
    e.thumb_rgba = b.thumb_rgba;
    out_entries.push_back(std::move(e));
  }

  out_selected = selected_index_;
  out_status_note = last_scan_status_;
  out_mode = active_mode_;
  auto& renderer = CustomAgentRenderer::Instance();
  out_env_override = renderer.HasEnvOverride();
  out_env_name = out_env_override ? BaseFilename(renderer.GetEnvOverridePath()) : std::string();
  return list_gen_;
}

void CustomAgentRegistry::SetBlockedStageRects(bool list_open, float btn_x0, float btn_y0,
                                               float btn_x1, float btn_y1, float list_x0,
                                               float list_y0, float list_x1, float list_y1) {
  ui_btn_rect_[0].store(btn_x0, std::memory_order_relaxed);
  ui_btn_rect_[1].store(btn_y0, std::memory_order_relaxed);
  ui_btn_rect_[2].store(btn_x1, std::memory_order_relaxed);
  ui_btn_rect_[3].store(btn_y1, std::memory_order_relaxed);
  ui_list_rect_[0].store(list_x0, std::memory_order_relaxed);
  ui_list_rect_[1].store(list_y0, std::memory_order_relaxed);
  ui_list_rect_[2].store(list_x1, std::memory_order_relaxed);
  ui_list_rect_[3].store(list_y1, std::memory_order_relaxed);
  ui_list_open_.store(list_open, std::memory_order_release);
}

bool CustomAgentRegistry::IsPointBlockedByAgentUi(float stage_x, float stage_y) const {
  if (!IsScreen13Active() || screen13_panel_idx_.load(std::memory_order_acquire) == 2) return false;
  const float bx0 = ui_btn_rect_[0].load(std::memory_order_relaxed);
  const float by0 = ui_btn_rect_[1].load(std::memory_order_relaxed);
  const float bx1 = ui_btn_rect_[2].load(std::memory_order_relaxed);
  const float by1 = ui_btn_rect_[3].load(std::memory_order_relaxed);
  if (stage_x >= bx0 && stage_x <= bx1 && stage_y >= by0 && stage_y <= by1) return true;
  if (!ui_list_open_.load(std::memory_order_acquire)) return false;
  const float lx0 = ui_list_rect_[0].load(std::memory_order_relaxed);
  const float ly0 = ui_list_rect_[1].load(std::memory_order_relaxed);
  const float lx1 = ui_list_rect_[2].load(std::memory_order_relaxed);
  const float ly1 = ui_list_rect_[3].load(std::memory_order_relaxed);
  return stage_x >= lx0 && stage_x <= lx1 && stage_y >= ly0 && stage_y <= ly1;
}

std::unique_ptr<rex::ui::IDialog> CustomAgentRegistry::CreateAgentSetupDialog() {
  return std::make_unique<AgentSetupDialog>();
}

}  // namespace crackdown2::custom_agent
