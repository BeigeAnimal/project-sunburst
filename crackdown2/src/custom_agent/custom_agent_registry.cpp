#include "custom_agent/custom_agent_registry.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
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

class AgentSetupDialog final : public rex::ui::DialogBase {
 public:
  bool Draw(ImGuiIO& io) override {
    auto& reg = CustomAgentRegistry::Instance();
    if (!reg.IsScreen13Active()) {
      prev_lbr_ = false;
      prev_rbr_ = false;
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

    const float panel_w = vw * 0.34f;
    const float panel_x = vx + vw * 0.565f;
    const float panel_y = vy + vh * 0.645f;

    ImGui::SetNextWindowPos(ImVec2(panel_x, panel_y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(panel_w, 0.0f), ImGuiCond_Always);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 4.0f * ui_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f * ui_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * ui_scale, 9.0f * ui_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f * ui_scale);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.03f, 0.06f, 0.12f, 0.86f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.22f, 0.71f, 1.0f, 0.82f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.09f, 0.21f, 0.38f, 0.90f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.16f, 0.42f, 0.72f, 0.98f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.24f, 0.56f, 0.92f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.94f, 0.97f, 1.0f, 1.0f));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoFocusOnAppearing;

    const RegistrySnapshot snap = reg.GetSnapshot();
    if (ImGui::Begin("##cd2_agent_model_selector", nullptr, flags)) {
      ImGui::SetWindowFontScale(ui_scale * 0.92f);

      ImGui::TextColored(ImVec4(0.45f, 0.82f, 1.0f, 1.0f), "AGENT MODEL");
      ImGui::SameLine();
      char count_buf[32];
      std::snprintf(count_buf, sizeof(count_buf), "%zu / %zu", snap.selected_index + 1u,
                    snap.total_count);
      ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),
                                    ImGui::GetWindowWidth() - ImGui::CalcTextSize(count_buf).x -
                                        12.0f * ui_scale));
      ImGui::TextDisabled("%s", count_buf);

      const float btn_w = 32.0f * ui_scale;
      const float btn_h = 26.0f * ui_scale;
      const float gap = 8.0f * ui_scale;
      const float rescan_w = 70.0f * ui_scale;
      const float mid_w = std::max(60.0f, panel_w - 24.0f * ui_scale - btn_w * 2.0f - gap * 2.0f);

      if (ImGui::Button("<##ca_prev", ImVec2(btn_w, btn_h))) reg.SelectPrev();
      ImGui::SameLine(0.0f, gap);

      const ImVec2 mid_pos = ImGui::GetCursorPos();
      const ImVec2 text_sz = ImGui::CalcTextSize(snap.display_name.c_str(), nullptr, false, mid_w);
      const float tx = mid_pos.x + std::max(0.0f, (mid_w - text_sz.x) * 0.5f);
      const float ty = mid_pos.y + std::max(0.0f, (btn_h - text_sz.y) * 0.5f);
      ImGui::SetCursorPos(ImVec2(tx, ty));
      ImGui::TextUnformatted(snap.display_name.c_str());

      ImGui::SetCursorPos(ImVec2(mid_pos.x + mid_w + gap, mid_pos.y));
      if (ImGui::Button(">##ca_next", ImVec2(btn_w, btn_h))) reg.SelectNext();

      ImGui::Spacing();
      ImGui::SetWindowFontScale(ui_scale * 0.76f);
      if (snap.env_override) {
        ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.25f, 1.0f), "ENV OVERRIDE: %s",
                           snap.env_override_name.c_str());
      } else {
        ImGui::TextDisabled("%s", snap.subtitle.c_str());
      }

      const float foot_y = ImGui::GetCursorPosY();
      ImGui::TextDisabled("[ / ] switch  |  Fallback H%u C%u",
                          static_cast<unsigned>(snap.fallback_head_id + 1u),
                          static_cast<unsigned>(snap.fallback_color_id + 1u));
      ImGui::SetCursorPos(ImVec2(panel_w - rescan_w - 12.0f * ui_scale, foot_y - 2.0f * ui_scale));
      if (ImGui::Button("RESCAN##ca_rescan", ImVec2(rescan_w, 20.0f * ui_scale))) {
        reg.Refresh();
      }
      if (!snap.status_note.empty()) {
        ImGui::TextColored(ImVec4(0.95f, 0.78f, 0.42f, 0.95f), "%s", snap.status_note.c_str());
      }
    }
    ImGui::End();

    ImGui::PopStyleColor(6);
    ImGui::PopStyleVar(4);
    return true;
  }

  bool NeedsContinuousPaint() const override {
    return CustomAgentRegistry::Instance().IsScreen13Active();
  }

  bool WantsExclusiveInput() const override { return false; }

 private:
  bool prev_lbr_ = false;
  bool prev_rbr_ = false;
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

void CustomAgentRegistry::NotifyScreen13Tick(uint32_t game_mode) {
  screen13_last_ms_.store(SteadyNowMs(), std::memory_order_release);
  const ModeBucket bucket = BucketForGameMode(game_mode);
  std::lock_guard<std::mutex> lock(mu_);
  if (!initialized_ || bucket == active_mode_) return;
  active_mode_ = bucket;
  selected_index_ = ResolveSelectionLocked(profiles_[static_cast<size_t>(active_mode_)]);
  ApplySelectionToRendererLocked();
}

bool CustomAgentRegistry::IsScreen13Active() const {
  const int64_t last = screen13_last_ms_.load(std::memory_order_acquire);
  return last != 0 && (SteadyNowMs() - last) <= 250;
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
  }
  ApplySelectionToRendererLocked();
  SaveSidecarLocked();
  REXLOG_INFO("CustomAgentRegistry: [{}] selected idx={} ({})",
              BucketLabel(active_mode_), selected_index_,
              selected_index_ == 0u ? "VANILLA" : bundles_[selected_index_ - 1u].display_name);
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

std::unique_ptr<rex::ui::IDialog> CustomAgentRegistry::CreateAgentSetupDialog() {
  return std::make_unique<AgentSetupDialog>();
}

}  // namespace crackdown2::custom_agent
