// crackdown2 - KB&M prompt glyph manager implementation.

#include "prompt_glyphs.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include <rexglue_guide/guide.h>

#include "cd2_log.h"
#include "renderer/d3d_device.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace crackdown2 {

namespace {

#ifdef _WIN32
std::mutex g_wic_mutex;
Microsoft::WRL::ComPtr<IWICImagingFactory> g_wic_factory;
bool g_wic_shutdown = false;
#endif

// Xbox 360 button masks (matching kbm_input.cpp / mouse_menu.cpp).
constexpr uint16_t kBtnDPadUp = 0x0001u;
constexpr uint16_t kBtnDPadDown = 0x0002u;
constexpr uint16_t kBtnDPadLeft = 0x0004u;
constexpr uint16_t kBtnDPadRight = 0x0008u;
constexpr uint16_t kBtnStart = 0x0010u;
constexpr uint16_t kBtnBack = 0x0020u;
constexpr uint16_t kBtnLB = 0x0100u;
constexpr uint16_t kBtnRB = 0x0200u;
constexpr uint16_t kBtnA = 0x1000u;
constexpr uint16_t kBtnB = 0x2000u;
constexpr uint16_t kBtnX = 0x4000u;
constexpr uint16_t kBtnY = 0x8000u;

inline uint32_t PackRgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
  return static_cast<uint32_t>(r) | (static_cast<uint32_t>(g) << 8) |
         (static_cast<uint32_t>(b) << 16) | (static_cast<uint32_t>(a) << 24);
}

inline int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

PromptGlyphs& PromptGlyphs::Instance() {
  static PromptGlyphs inst;
  return inst;
}

void PromptGlyphs::Initialize(const std::filesystem::path& exe_dir) {
#ifdef _WIN32
  {
    std::lock_guard<std::mutex> wlock(g_wic_mutex);
    g_wic_shutdown = false;
  }
#endif
  std::lock_guard<std::mutex> lock(mtx_);
  std::error_code ec;
  const std::filesystem::path candidates[] = {
      exe_dir / "prompts" / "kbm",
      exe_dir / "assets" / "prompts" / "kbm",
      std::filesystem::current_path(ec) / "prompts" / "kbm",
  };
  glyphs_dir_.clear();
  for (const auto& c : candidates) {
    ec.clear();
    if (!c.empty() && std::filesystem::is_directory(c, ec)) {
      glyphs_dir_ = c;
      break;
    }
  }
  if (!glyphs_dir_.empty()) {
    REXLOG_INFO("PromptGlyphs: using KB&M glyphs from '{}'", glyphs_dir_.string());
  } else {
    REXLOG_WARN("PromptGlyphs: no prompts/kbm folder found next to '{}'", exe_dir.string());
  }
}

void PromptGlyphs::Shutdown() {
  ClearAll();
#ifdef _WIN32
  std::lock_guard<std::mutex> wlock(g_wic_mutex);
  g_wic_shutdown = true;
  g_wic_factory.Reset();
#endif
}

void PromptGlyphs::SetKbmActive(bool active) {
  kbm_active_.store(active, std::memory_order_relaxed);
}

bool PromptGlyphs::IsKbmActive() const {
  return KbmInput::Instance().IsEnabled() && kbm_active_.load(std::memory_order_relaxed);
}

void PromptGlyphs::SubmitGroup(uint32_t group_id, const PromptGlyphSubmit* items, size_t count,
                               int64_t ttl_ms) {
  if (group_id >= kGroupCount) return;
  std::lock_guard<std::mutex> lock(mtx_);
  auto& g = groups_[group_id];
  if (items && count > 0) {
    g.items.assign(items, items + count);
    g.expire_ms = NowMs() + ttl_ms;
  } else {
    g.items.clear();
    g.expire_ms = 0;
  }
}

void PromptGlyphs::ClearGroup(uint32_t group_id) {
  if (group_id >= kGroupCount) return;
  std::lock_guard<std::mutex> lock(mtx_);
  groups_[group_id].items.clear();
  groups_[group_id].expire_ms = 0;
}

void PromptGlyphs::ClearAll() {
  std::lock_guard<std::mutex> lock(mtx_);
  for (auto& g : groups_) {
    g.items.clear();
    g.expire_ms = 0;
  }
}

void PromptGlyphs::InvalidateNativeVisibilityCache() {
  vis_cache_gen_.fetch_add(1u, std::memory_order_relaxed);
}

const char* PromptGlyphs::FilenameForBinding(KbmBinding b) {
  if (b.kind == KbmBindKind::kMouse) {
    switch (static_cast<rex::MouseButton>(b.code)) {
      case rex::MouseButton::kLeft: return "mouse_left.png";
      case rex::MouseButton::kRight: return "mouse_right.png";
      case rex::MouseButton::kMiddle: return "mouse_scroll.png";
      case rex::MouseButton::kX1: return "mouse_side_back.png";
      case rex::MouseButton::kX2: return "mouse_side_forward.png";
      default: return "mouse.png";
    }
  }
  if (b.kind == KbmBindKind::kKey) {
    switch (static_cast<rex::VirtualKey>(b.code)) {
      case rex::VirtualKey::kA: return "keyboard_a.png";
      case rex::VirtualKey::kB: return "keyboard_b.png";
      case rex::VirtualKey::kC: return "keyboard_c.png";
      case rex::VirtualKey::kD: return "keyboard_d.png";
      case rex::VirtualKey::kE: return "keyboard_e.png";
      case rex::VirtualKey::kF: return "keyboard_f.png";
      case rex::VirtualKey::kG: return "keyboard_g.png";
      case rex::VirtualKey::kH: return "keyboard_h.png";
      case rex::VirtualKey::kI: return "keyboard_i.png";
      case rex::VirtualKey::kJ: return "keyboard_j.png";
      case rex::VirtualKey::kK: return "keyboard_k.png";
      case rex::VirtualKey::kL: return "keyboard_l.png";
      case rex::VirtualKey::kM: return "keyboard_m.png";
      case rex::VirtualKey::kN: return "keyboard_n.png";
      case rex::VirtualKey::kO: return "keyboard_o.png";
      case rex::VirtualKey::kP: return "keyboard_p.png";
      case rex::VirtualKey::kQ: return "keyboard_q.png";
      case rex::VirtualKey::kR: return "keyboard_r.png";
      case rex::VirtualKey::kS: return "keyboard_s.png";
      case rex::VirtualKey::kT: return "keyboard_t.png";
      case rex::VirtualKey::kU: return "keyboard_u.png";
      case rex::VirtualKey::kV: return "keyboard_v.png";
      case rex::VirtualKey::kW: return "keyboard_w.png";
      case rex::VirtualKey::kX: return "keyboard_x.png";
      case rex::VirtualKey::kY: return "keyboard_y.png";
      case rex::VirtualKey::kZ: return "keyboard_z.png";
      case rex::VirtualKey::k0: return "keyboard_0.png";
      case rex::VirtualKey::k1: return "keyboard_1.png";
      case rex::VirtualKey::k2: return "keyboard_2.png";
      case rex::VirtualKey::k3: return "keyboard_3.png";
      case rex::VirtualKey::k4: return "keyboard_4.png";
      case rex::VirtualKey::k5: return "keyboard_5.png";
      case rex::VirtualKey::k6: return "keyboard_6.png";
      case rex::VirtualKey::k7: return "keyboard_7.png";
      case rex::VirtualKey::k8: return "keyboard_8.png";
      case rex::VirtualKey::k9: return "keyboard_9.png";
      case rex::VirtualKey::kSpace: return "keyboard_space.png";
      case rex::VirtualKey::kControl: return "keyboard_ctrl.png";
      case rex::VirtualKey::kShift: return "keyboard_shift.png";
      case rex::VirtualKey::kMenu: return "keyboard_alt.png";
      case rex::VirtualKey::kTab: return "keyboard_tab.png";
      case rex::VirtualKey::kReturn: return "keyboard_enter.png";
      case rex::VirtualKey::kBack: return "keyboard_backspace.png";
      case rex::VirtualKey::kEscape: return "keyboard_escape.png";
      case rex::VirtualKey::kUp: return "keyboard_arrow_up.png";
      case rex::VirtualKey::kDown: return "keyboard_arrow_down.png";
      case rex::VirtualKey::kLeft: return "keyboard_arrow_left.png";
      case rex::VirtualKey::kRight: return "keyboard_arrow_right.png";
      case rex::VirtualKey::kInsert: return "keyboard_insert.png";
      case rex::VirtualKey::kDelete: return "keyboard_delete.png";
      case rex::VirtualKey::kHome: return "keyboard_home.png";
      case rex::VirtualKey::kEnd: return "keyboard_end.png";
      case rex::VirtualKey::kPrior: return "keyboard_page_up.png";
      case rex::VirtualKey::kNext: return "keyboard_page_down.png";
      case rex::VirtualKey::kCapital: return "keyboard_capslock.png";
      case rex::VirtualKey::kOem1: return "keyboard_semicolon.png";
      case rex::VirtualKey::kOemPlus: return "keyboard_equals.png";
      case rex::VirtualKey::kOemComma: return "keyboard_comma.png";
      case rex::VirtualKey::kOemMinus: return "keyboard_minus.png";
      case rex::VirtualKey::kOemPeriod: return "keyboard_period.png";
      case rex::VirtualKey::kOem2: return "keyboard_slash_forward.png";
      case rex::VirtualKey::kOem3: return "keyboard_tilde.png";
      case rex::VirtualKey::kOem4: return "keyboard_bracket_open.png";
      case rex::VirtualKey::kOem5: return "keyboard_slash_back.png";
      case rex::VirtualKey::kOem6: return "keyboard_bracket_close.png";
      case rex::VirtualKey::kOem7: return "keyboard_apostrophe.png";
      case rex::VirtualKey::kNumpad0: return "keyboard_0.png";
      case rex::VirtualKey::kNumpad1: return "keyboard_1.png";
      case rex::VirtualKey::kNumpad2: return "keyboard_2.png";
      case rex::VirtualKey::kNumpad3: return "keyboard_3.png";
      case rex::VirtualKey::kNumpad4: return "keyboard_4.png";
      case rex::VirtualKey::kNumpad5: return "keyboard_5.png";
      case rex::VirtualKey::kNumpad6: return "keyboard_6.png";
      case rex::VirtualKey::kNumpad7: return "keyboard_7.png";
      case rex::VirtualKey::kNumpad8: return "keyboard_8.png";
      case rex::VirtualKey::kNumpad9: return "keyboard_9.png";
      case rex::VirtualKey::kF1: return "keyboard_f1.png";
      case rex::VirtualKey::kF2: return "keyboard_f2.png";
      case rex::VirtualKey::kF3: return "keyboard_f3.png";
      case rex::VirtualKey::kF4: return "keyboard_f4.png";
      case rex::VirtualKey::kF5: return "keyboard_f5.png";
      case rex::VirtualKey::kF6: return "keyboard_f6.png";
      case rex::VirtualKey::kF7: return "keyboard_f7.png";
      case rex::VirtualKey::kF8: return "keyboard_f8.png";
      case rex::VirtualKey::kF9: return "keyboard_f9.png";
      case rex::VirtualKey::kF10: return "keyboard_f10.png";
      case rex::VirtualKey::kF11: return "keyboard_f11.png";
      case rex::VirtualKey::kF12: return "keyboard_f12.png";
      default: return "keyboard.png";
    }
  }
  return "keyboard.png";
}

const char* PromptGlyphs::FilenameForMenuXboxButton(uint16_t btn_mask) {
  switch (btn_mask) {
    case kBtnA: return "keyboard_enter.png";
    case kBtnB: return "keyboard_escape.png";
    case kBtnX: return "keyboard_x.png";
    case kBtnY: return "keyboard_y.png";
    case kBtnLB: return "keyboard_f1.png";
    case kBtnRB: return "keyboard_f2.png";
    case kBtnBack: return "keyboard_tab.png";
    case kBtnStart: return "keyboard_enter.png";
    case kBtnDPadUp: return "keyboard_arrow_up.png";
    case kBtnDPadDown: return "keyboard_arrow_down.png";
    case kBtnDPadLeft: return "keyboard_arrow_left.png";
    case kBtnDPadRight: return "keyboard_arrow_right.png";
    default: return "keyboard.png";
  }
}

uint32_t PromptGlyphs::TintForMenuXboxButton(uint16_t btn_mask) {
  // Subtle semantic tints matching Crackdown 2's color-coded buttons while staying clean white.
  switch (btn_mask) {
    case kBtnA: return PackRgba(175, 255, 185, 255);  // Soft Agency green
    case kBtnB: return PackRgba(255, 168, 168, 255);  // Soft red
    case kBtnX: return PackRgba(168, 224, 255, 255);  // Soft cyan/blue
    case kBtnY: return PackRgba(255, 236, 152, 255);  // Soft yellow/gold
    case kBtnLB:
    case kBtnRB:
    case kBtnBack: return PackRgba(255, 200, 140, 255);  // Soft Agency orange
    default: return PackRgba(244, 248, 252, 255);
  }
}

std::filesystem::path PromptGlyphs::ResolveGlyphPath(const char* filename) const {
  if (!filename || !filename[0]) return {};
  std::lock_guard<std::mutex> lock(mtx_);
  if (glyphs_dir_.empty()) return {};
  return glyphs_dir_ / filename;
}

void PromptGlyphs::MarkGroupRenderedInScene(uint32_t group_id) {
  if (group_id >= kGroupCount) return;
  in_scene_ms_[group_id].store(NowMs(), std::memory_order_relaxed);
}

void PromptGlyphs::CollectGroupQuads(uint32_t group_id, uint32_t rt_w, uint32_t rt_h,
                                     bool use_present_vp,
                                     std::vector<PromptRenderQuad>& out_quads) const {
  out_quads.clear();
  if (group_id >= kGroupCount || rt_w == 0 || rt_h == 0) return;
  if (!IsKbmActive() || rexglue_guide::IsOpen()) return;

  float dst_x = 0.0f, dst_y = 0.0f;
  float dst_w = static_cast<float>(rt_w);
  float dst_h = static_cast<float>(rt_h);
  if (use_present_vp) {
    renderer::NativeD3DDevice::Instance().GetPresentViewportRect(rt_w, rt_h, dst_x, dst_y, dst_w,
                                                                 dst_h);
  }
  if (dst_w <= 1.0f || dst_h <= 1.0f) return;

  const float sx = dst_w / 1280.0f;
  const float sy = dst_h / 720.0f;
  const float s_uniform = std::min(sx, sy);
  const int64_t now = NowMs();

  std::lock_guard<std::mutex> lock(mtx_);
  if (glyphs_dir_.empty()) return;
  const auto& g = groups_[group_id];
  if (g.items.empty() || now > g.expire_ms) return;
  for (const auto& it : g.items) {
    if (!it.filename || !it.filename[0] || !(it.alpha > 0.01f) || !std::isfinite(it.alpha)) {
      continue;
    }
    PromptRenderQuad q{};
    q.filename = it.filename;
    q.x = dst_x + it.stage_x * sx;
    q.y = dst_y + it.stage_y * sy;
    q.size = it.stage_size * s_uniform;
    const uint32_t base_a = (it.tint_rgba >> 24) & 0xFFu;
    const uint32_t a = static_cast<uint32_t>(
        std::clamp(static_cast<float>(base_a) * it.alpha, 0.0f, 255.0f));
    q.tint_rgba = (it.tint_rgba & 0x00FFFFFFu) | (a << 24);
    q.opaque_backing = it.opaque_backing;
    q.arrow_side = it.arrow_side;
    out_quads.push_back(q);
  }
}

void PromptGlyphs::CollectRenderQuads(uint32_t rt_w, uint32_t rt_h,
                                      std::vector<PromptRenderQuad>& out_quads) const {
  out_quads.clear();
  if (rt_w == 0 || rt_h == 0) return;
  if (!IsKbmActive() || rexglue_guide::IsOpen()) return;

  float dst_x = 0.0f, dst_y = 0.0f;
  float dst_w = static_cast<float>(rt_w);
  float dst_h = static_cast<float>(rt_h);
  renderer::NativeD3DDevice::Instance().GetPresentViewportRect(rt_w, rt_h, dst_x, dst_y, dst_w,
                                                               dst_h);
  if (dst_w <= 1.0f || dst_h <= 1.0f) return;

  const float sx = dst_w / 1280.0f;
  const float sy = dst_h / 720.0f;
  const float s_uniform = std::min(sx, sy);
  const int64_t now = NowMs();

  std::lock_guard<std::mutex> lock(mtx_);
  if (glyphs_dir_.empty()) return;
  for (uint32_t gi = 0; gi < kGroupCount; ++gi) {
    const int64_t last_in_scene = in_scene_ms_[gi].load(std::memory_order_relaxed);
    if (last_in_scene > 0 && (now - last_in_scene) <= 100) continue;
    const auto& g = groups_[gi];
    if (g.items.empty() || now > g.expire_ms) continue;
    for (const auto& it : g.items) {
      if (!it.filename || !it.filename[0] || !(it.alpha > 0.01f) || !std::isfinite(it.alpha)) {
        continue;
      }
      PromptRenderQuad q{};
      q.filename = it.filename;
      q.x = dst_x + it.stage_x * sx;
      q.y = dst_y + it.stage_y * sy;
      q.size = it.stage_size * s_uniform;
      const uint32_t base_a = (it.tint_rgba >> 24) & 0xFFu;
      const uint32_t a = static_cast<uint32_t>(
          std::clamp(static_cast<float>(base_a) * it.alpha, 0.0f, 255.0f));
      q.tint_rgba = (it.tint_rgba & 0x00FFFFFFu) | (a << 24);
      q.opaque_backing = it.opaque_backing;
      q.arrow_side = it.arrow_side;
      out_quads.push_back(q);
    }
  }
}

bool PromptGlyphs::LoadPngRgba(const std::filesystem::path& path, uint32_t& out_w, uint32_t& out_h,
                               std::vector<uint8_t>& out_rgba) {
  out_w = 0;
  out_h = 0;
  out_rgba.clear();
#ifdef _WIN32
  std::error_code ec;
  if (path.empty() || !std::filesystem::is_regular_file(path, ec)) return false;

  thread_local bool t_com_init = false;
  if (!t_com_init) {
    const HRESULT chr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(chr) || chr == RPC_E_CHANGED_MODE) {
      t_com_init = true;
    }
  }

  using Microsoft::WRL::ComPtr;
  ComPtr<IWICImagingFactory> factory;
  {
    std::lock_guard<std::mutex> wlock(g_wic_mutex);
    if (g_wic_shutdown) return false;
    if (!g_wic_factory) {
      const HRESULT chr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&g_wic_factory));
      if (FAILED(chr) || !g_wic_factory) return false;
    }
    factory = g_wic_factory;
  }
  HRESULT hr = S_OK;

  ComPtr<IWICBitmapDecoder> decoder;
  hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
                                          WICDecodeMetadataCacheOnDemand, &decoder);
  if (FAILED(hr) || !decoder) return false;

  ComPtr<IWICBitmapFrameDecode> frame;
  hr = decoder->GetFrame(0, &frame);
  if (FAILED(hr) || !frame) return false;

  ComPtr<IWICFormatConverter> conv;
  hr = factory->CreateFormatConverter(&conv);
  if (FAILED(hr) || !conv) return false;

  hr = conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr,
                        0.0, WICBitmapPaletteTypeCustom);
  if (FAILED(hr)) return false;

  UINT w = 0, h = 0;
  if (FAILED(conv->GetSize(&w, &h)) || w == 0 || h == 0 || w > 1024 || h > 1024) return false;

  const UINT stride = w * 4u;
  out_rgba.resize(static_cast<size_t>(stride) * h);
  hr = conv->CopyPixels(nullptr, stride, static_cast<UINT>(out_rgba.size()), out_rgba.data());
  if (FAILED(hr)) {
    out_rgba.clear();
    return false;
  }

  out_w = w;
  out_h = h;
  return true;
#else
  (void)path;
  return false;
#endif
}

}  // namespace crackdown2
