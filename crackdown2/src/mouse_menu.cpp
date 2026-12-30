// crackdown2 - Mouse menu navigation, tactical map mouse controls, and custom Agency HUD cursor.

#include "mouse_menu.h"

#include "generated/default/crackdown2_init.h"
#include "cd2_log.h"
#include "custom_agent/custom_agent_registry.h"
#include "host_tuning.h"
#include "kbm_input.h"
#include "prompt_glyphs.h"
#include "renderer/d3d12_backend.h"
#include "renderer/d3d_device.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>

#include <rex/memory/endian.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>
#include <rexglue_guide/guide.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace crackdown2 {

namespace {

constexpr uint16_t kBtnStart = 0x0010u;
constexpr uint16_t kBtnA = 0x1000u;
constexpr uint16_t kBtnB = 0x2000u;
constexpr uint16_t kBtnX = 0x4000u;
constexpr uint16_t kBtnY = 0x8000u;

constexpr uint32_t kGuestActiveControllerAddr = 0x83092604u;
constexpr uint32_t kGuestButtonsBaseAddr = 0x837C2648u;
constexpr uint32_t kGuestFrameworkActiveAddr = 0x8380167Bu;
constexpr uint32_t kGuestFrameworkScreenAddr = 0x83801694u;
constexpr uint32_t kGuestPopupDataPtrAddr = 0x838016B0u;
constexpr uint32_t kGuestPopupBtnBitTableAddr = 0x83091FF4u;
constexpr uint32_t kGuestMapIconLayersAddr = 0x83A023C8u;

inline int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

inline bool ValidGuestAddr(uint32_t ea) {
  return ea >= 0x00010000u && ea < 0xF0000000u;
}

inline uint8_t* GuestAt(uint8_t* base, uint32_t ea) {
  return (base && ValidGuestAddr(ea)) ? (base + ea) : nullptr;
}

inline uint8_t Load8(uint8_t* base, uint32_t ea) {
  auto* p = GuestAt(base, ea);
  return p ? *p : 0u;
}

inline uint16_t Load16(uint8_t* base, uint32_t ea) {
  auto* p = GuestAt(base, ea);
  return p ? rex::memory::load_and_swap<uint16_t>(p) : 0u;
}

inline uint32_t Load32(uint8_t* base, uint32_t ea) {
  auto* p = GuestAt(base, ea);
  return p ? rex::memory::load_and_swap<uint32_t>(p) : 0u;
}

inline uint64_t Load64(uint8_t* base, uint32_t ea) {
  auto* p = GuestAt(base, ea);
  return p ? rex::memory::load_and_swap<uint64_t>(p) : 0ull;
}

inline float LoadFloat(uint8_t* base, uint32_t ea) {
  return std::bit_cast<float>(Load32(base, ea));
}

inline void Store8(uint8_t* base, uint32_t ea, uint8_t v) {
  if (auto* p = GuestAt(base, ea)) *p = v;
}

inline void Store32(uint8_t* base, uint32_t ea, uint32_t v) {
  if (auto* p = GuestAt(base, ea)) rex::memory::store_and_swap<uint32_t>(p, v);
}

inline void Store64(uint8_t* base, uint32_t ea, uint64_t v) {
  if (auto* p = GuestAt(base, ea)) rex::memory::store_and_swap<uint64_t>(p, v);
}

inline void StoreFloat(uint8_t* base, uint32_t ea, float v) {
  Store32(base, ea, std::bit_cast<uint32_t>(v));
}

// Preserves all volatile PPC registers and guest stack pointer around helper guest calls.
struct ScopedGuestRegs {
  PPCContext& ctx;
  PPCRegister r1, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, ctr;
  PPCRegister f0, f1, f2, f3, f4;
  PPCCRRegister cr0, cr6;
  uint64_t lr;

  explicit ScopedGuestRegs(PPCContext& c)
      : ctx(c),
        r1(c.r1),
        r3(c.r3),
        r4(c.r4),
        r5(c.r5),
        r6(c.r6),
        r7(c.r7),
        r8(c.r8),
        r9(c.r9),
        r10(c.r10),
        r11(c.r11),
        r12(c.r12),
        ctr(c.ctr),
        f0(c.f0),
        f1(c.f1),
        f2(c.f2),
        f3(c.f3),
        f4(c.f4),
        cr0(c.cr0),
        cr6(c.cr6),
        lr(c.lr) {}

  ~ScopedGuestRegs() {
    ctx.r1 = r1;
    ctx.r3 = r3;
    ctx.r4 = r4;
    ctx.r5 = r5;
    ctx.r6 = r6;
    ctx.r7 = r7;
    ctx.r8 = r8;
    ctx.r9 = r9;
    ctx.r10 = r10;
    ctx.r11 = r11;
    ctx.r12 = r12;
    ctx.ctr = ctr;
    ctx.f0 = f0;
    ctx.f1 = f1;
    ctx.f2 = f2;
    ctx.f3 = f3;
    ctx.f4 = f4;
    ctx.cr0 = cr0;
    ctx.cr6 = cr6;
    ctx.lr = lr;
  }
};

uint32_t GetScreenMovieView(uint8_t* base, uint32_t screen, uint32_t movie_slot = 0u) {
  if (!screen) return 0u;
  const uint32_t holders = Load32(base, screen + 64u);
  if (!holders) return 0u;
  const uint32_t holder = Load32(base, holders + movie_slot * 4u);
  if (!holder) return 0u;
  const uint32_t inner = Load32(base, holder + 4u);
  if (!inner) return 0u;
  return Load32(base, inner + 264u);
}

// Queries a Scaleform GFxMovieView variable (Number or Boolean) cleanly using a stack GFxValue
// and properly releasing any managed reference if returned.
bool TryGetMovieVar(PPCContext& ctx, uint8_t* base, uint32_t movie, const char* var_name,
                    double& out_num, bool& out_bool) {
  if (!movie || !var_name || !var_name[0]) return false;
  const uint32_t vtable = Load32(base, movie);
  const uint32_t get_var_fn = vtable ? Load32(base, vtable + 68u) : 0u;
  if (!get_var_fn) return false;

  ScopedGuestRegs guard(ctx);
  const uint32_t scratch = (ctx.r1.u32 - 224u) & ~15u;
  const uint32_t gfx_val_ea = scratch;         // 16 bytes
  const uint32_t str_ea = scratch + 32u;       // up to 160 bytes
  const size_t len = std::min<size_t>(std::strlen(var_name), 150u);
  auto* dst_str = GuestAt(base, str_ea);
  if (!dst_str) return false;
  std::memcpy(dst_str, var_name, len);
  dst_str[len] = '\0';

  Store32(base, gfx_val_ea + 0u, 0u);
  Store32(base, gfx_val_ea + 4u, 0u);
  Store64(base, gfx_val_ea + 8u, 0ull);

  ctx.r1.u32 = scratch - 128u;
  ctx.r3.u64 = movie;
  ctx.r4.u64 = gfx_val_ea;
  ctx.r5.u64 = str_ea;
  REX_CALL_INDIRECT_FUNC(get_var_fn);
  const bool found = (ctx.r3.u32 & 0xFFu) != 0u;

  const uint32_t vtype = Load32(base, gfx_val_ea + 4u);
  const uint32_t obj_iface = Load32(base, gfx_val_ea + 0u);
  const uint64_t raw_val = Load64(base, gfx_val_ea + 8u);
  const uint8_t raw_b = Load8(base, gfx_val_ea + 8u);
  const uint32_t raw_ptr = Load32(base, gfx_val_ea + 8u);

  bool ok = false;
  if (found) {
    if (vtype == 2u) {
      out_bool = (raw_b != 0u);
      out_num = out_bool ? 1.0 : 0.0;
      ok = true;
    } else if (vtype == 3u) {
      const double d = std::bit_cast<double>(raw_val);
      if (std::isfinite(d)) {
        out_num = d;
        out_bool = (d != 0.0);
        ok = true;
      }
    }
  }

  // Mirror sub_82891270: release managed Scaleform GFxValue reference if bit 6 (0x40) is set.
  if ((vtype & 0x40u) != 0u && obj_iface != 0u) {
    ctx.r3.u64 = obj_iface;
    ctx.r4.u64 = gfx_val_ea;
    ctx.r5.u64 = raw_ptr;
    sub_82D9FE58(ctx, base);
  }
  return ok;
}

bool TryGetScreenMovieNumber(PPCContext& ctx, uint8_t* base, uint32_t screen, const char* var_name,
                             float& out_val) {
  const uint32_t movie = GetScreenMovieView(base, screen, 0u);
  double num = 0.0;
  bool b = false;
  if (!TryGetMovieVar(ctx, base, movie, var_name, num, b)) return false;
  out_val = static_cast<float>(num);
  return true;
}

bool TryGetScreenMovieBool(PPCContext& ctx, uint8_t* base, uint32_t screen, const char* var_name,
                           bool& out_val) {
  const uint32_t movie = GetScreenMovieView(base, screen, 0u);
  double num = 0.0;
  bool b = false;
  if (!TryGetMovieVar(ctx, base, movie, var_name, num, b)) return false;
  out_val = b;
  return true;
}

void SetMovieNumberVar(PPCContext& ctx, uint8_t* base, uint32_t movie, const char* var_name,
                       double value, int64_t set_mode = 0) {
  if (!movie || !var_name || !var_name[0]) return;
  const uint32_t vtable = Load32(base, movie);
  const uint32_t set_var_fn = vtable ? Load32(base, vtable + 64u) : 0u;
  if (!set_var_fn) return;

  ScopedGuestRegs guard(ctx);
  const uint32_t scratch = (ctx.r1.u32 - 224u) & ~15u;
  const uint32_t gfx_val_ea = scratch;
  const uint32_t str_ea = scratch + 32u;
  const size_t len = std::min<size_t>(std::strlen(var_name), 150u);
  auto* dst_str = GuestAt(base, str_ea);
  if (!dst_str) return;
  std::memcpy(dst_str, var_name, len);
  dst_str[len] = '\0';

  Store32(base, gfx_val_ea + 0u, 0u);
  Store32(base, gfx_val_ea + 4u, 3u);  // GFxValue::VT_Number
  Store64(base, gfx_val_ea + 8u, std::bit_cast<uint64_t>(value));

  ctx.r1.u32 = scratch - 128u;
  ctx.r3.u64 = movie;
  ctx.r4.u64 = str_ea;
  ctx.r5.u64 = gfx_val_ea;
  ctx.r6.s64 = set_mode;
  REX_CALL_INDIRECT_FUNC(set_var_fn);
}

void SetMovieBoolVar(PPCContext& ctx, uint8_t* base, uint32_t movie, const char* var_name,
                     bool value, int64_t set_mode = 0) {
  if (!movie || !var_name || !var_name[0]) return;
  const uint32_t vtable = Load32(base, movie);
  const uint32_t set_var_fn = vtable ? Load32(base, vtable + 64u) : 0u;
  if (!set_var_fn) return;

  ScopedGuestRegs guard(ctx);
  const uint32_t scratch = (ctx.r1.u32 - 224u) & ~15u;
  const uint32_t gfx_val_ea = scratch;
  const uint32_t str_ea = scratch + 32u;
  const size_t len = std::min<size_t>(std::strlen(var_name), 150u);
  auto* dst_str = GuestAt(base, str_ea);
  if (!dst_str) return;
  std::memcpy(dst_str, var_name, len);
  dst_str[len] = '\0';

  Store32(base, gfx_val_ea + 0u, 0u);
  Store32(base, gfx_val_ea + 4u, 2u);  // GFxValue::VT_Boolean
  Store64(base, gfx_val_ea + 8u, 0ull);
  Store8(base, gfx_val_ea + 8u, value ? 1u : 0u);

  ctx.r1.u32 = scratch - 128u;
  ctx.r3.u64 = movie;
  ctx.r4.u64 = str_ea;
  ctx.r5.u64 = gfx_val_ea;
  ctx.r6.s64 = set_mode;
  REX_CALL_INDIRECT_FUNC(set_var_fn);
}

void SyncMapScaleformAndRenderer(PPCContext& ctx, uint8_t* base, uint32_t map, float inside_x,
                                 float inside_y) {
  if (!map) return;
  StoreFloat(base, map + 36u, inside_x);
  StoreFloat(base, map + 40u, inside_y);

  const uint32_t map_ren = Load32(base, map + 84u);
  if (map_ren) {
    const float center_x = LoadFloat(base, map + 52u);
    const float center_y = LoadFloat(base, map + 56u);
    StoreFloat(base, map_ren + 120u, inside_x - center_x);
    StoreFloat(base, map_ren + 124u, inside_y - center_y);
  }

  const uint32_t owner_holder = Load32(base, map + 88u);
  const uint32_t movie = owner_holder ? Load32(base, owner_holder + 264u) : 0u;
  if (movie) {
    // Match sub_828915A0's SV_Sticky (2) mode so Scaleform doesn't retain stale unscaled coords.
    SetMovieNumberVar(ctx, base, movie, "map.inside._x", static_cast<double>(inside_x), 2);
    SetMovieNumberVar(ctx, base, movie, "map.inside._y", static_cast<double>(inside_y), 2);
  }
}

bool CallIsScreenBlocked(PPCContext& ctx, uint8_t* base, uint32_t screen) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = screen;
  sub_821FAD38(ctx, base);
  return (ctx.r3.u32 & 0xFFu) != 0u;
}

int32_t CallPanelSlotToItemIndex(PPCContext& ctx, uint8_t* base, uint32_t panel, int32_t slot) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = panel;
  ctx.r4.s64 = slot;
  ctx.r5.s64 = 0;
  sub_8222AF10(ctx, base);
  return ctx.r3.s32;
}

bool CallGetItemRect(PPCContext& ctx, uint8_t* base, uint32_t screen, uint32_t panel, int32_t slot,
                     int32_t& rx, int32_t& ry, int32_t& rw, int32_t& rh) {
  ScopedGuestRegs guard(ctx);
  const uint32_t scratch = (ctx.r1.u32 - 128u) & ~15u;
  Store32(base, scratch + 0u, 0u);
  Store32(base, scratch + 4u, 0u);
  Store32(base, scratch + 8u, 0u);
  Store32(base, scratch + 12u, 0u);

  ctx.r1.u32 = scratch - 128u;
  ctx.r3.u64 = screen;
  ctx.r4.u64 = panel;
  ctx.r5.u64 = scratch;
  ctx.r6.s64 = slot;
  sub_82394A40(ctx, base);

  rx = static_cast<int32_t>(Load32(base, scratch + 0u));
  ry = static_cast<int32_t>(Load32(base, scratch + 4u));
  rw = static_cast<int32_t>(Load32(base, scratch + 8u));
  rh = static_cast<int32_t>(Load32(base, scratch + 12u));
  return rw > 4 && rh > 4 && rw < 1260 && rh < 500 && rx > -120 && rx < 1400 && ry > -120 &&
         ry < 840;
}

void CallSelectPanel(PPCContext& ctx, uint8_t* base, uint32_t screen, uint32_t panel_idx) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = screen;
  ctx.r4.u64 = panel_idx;
  sub_828F1190(ctx, base);
}

namespace detail {
thread_local uint32_t g_preserve_scroll_panel = 0u;
thread_local uint32_t g_preserve_scroll_top = 0u;
thread_local uint32_t g_preserve_focus_slot = 0u;
thread_local bool g_preserve_scroll_active = false;
}  // namespace detail

void CallSelectItem(PPCContext& ctx, uint8_t* base, uint32_t screen, uint32_t panel,
                    int32_t item_idx) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = screen;
  ctx.r4.u64 = panel;
  ctx.r5.s64 = item_idx;
  sub_828F1438(ctx, base);
}

// Selects an item WITHOUT letting Crackdown 2's sub_828F18B8 re-center scroll_top / focus_slot.
// Without this, hovering any row in the bottom half of a scrollable menu (or any carousel menu
// with flags & 0x20) immediately shifts the list up underneath the cursor, causing a runaway
// cascade straight to the bottom of the menu.
void CallSelectItemInPlace(PPCContext& ctx, uint8_t* base, uint32_t screen, uint32_t panel,
                           int32_t item_idx, int32_t visual_slot) {
  if (!panel || visual_slot < 0) {
    CallSelectItem(ctx, base, screen, panel, item_idx);
    return;
  }
  const uint32_t flags = Load32(base, panel + 12u);
  const bool is_carousel = (flags & 0x20u) != 0u;
  const uint32_t saved_scroll_top = is_carousel
                                        ? static_cast<uint32_t>(item_idx - visual_slot)
                                        : Load32(base, panel + 32u);
  const uint32_t saved_focus_slot = static_cast<uint32_t>(visual_slot);

  const uint32_t prev_panel = detail::g_preserve_scroll_panel;
  const uint32_t prev_scroll = detail::g_preserve_scroll_top;
  const uint32_t prev_focus = detail::g_preserve_focus_slot;
  const bool prev_active = detail::g_preserve_scroll_active;

  detail::g_preserve_scroll_panel = panel;
  detail::g_preserve_scroll_top = saved_scroll_top;
  detail::g_preserve_focus_slot = saved_focus_slot;
  detail::g_preserve_scroll_active = true;

  CallSelectItem(ctx, base, screen, panel, item_idx);

  detail::g_preserve_scroll_panel = prev_panel;
  detail::g_preserve_scroll_top = prev_scroll;
  detail::g_preserve_focus_slot = prev_focus;
  detail::g_preserve_scroll_active = prev_active;
}

void CallSetItemOption(PPCContext& ctx, uint8_t* base, uint32_t screen, uint32_t panel,
                       uint32_t item, uint32_t opt_idx) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = screen;
  ctx.r4.u64 = panel;
  ctx.r5.u64 = item;
  ctx.r6.u64 = opt_idx;
  sub_828F16E0(ctx, base);
}

void CallSwitchPauseTab(PPCContext& ctx, uint8_t* base, uint32_t pause_screen, int32_t tab_idx) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = pause_screen;
  ctx.r4.s64 = tab_idx;
  sub_828C5358(ctx, base);
}

void CallPlayUiSound(PPCContext& ctx, uint8_t* base, int32_t sound_id, int32_t p1 = -1,
                     int32_t p2 = -1) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.s64 = sound_id;
  ctx.r4.s64 = p1;
  ctx.r5.s64 = p2;
  sub_828950E8(ctx, base);
}

uint32_t CallGetGuestTickMs(PPCContext& ctx, uint8_t* base) {
  ScopedGuestRegs guard(ctx);
  sub_82954E48(ctx, base);
  return ctx.r3.u32;
}

uint32_t CallGetMapHoveredIcon(PPCContext& ctx, uint8_t* base, uint32_t map) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = map;
  sub_82891538(ctx, base);
  return ctx.r3.u32;
}

float CallGetStickAxis(PPCContext& ctx, uint8_t* base, uint32_t ctrl, uint32_t stick,
                       uint32_t axis) {
  ScopedGuestRegs guard(ctx);
  ctx.r3.u64 = ctrl;
  ctx.r4.u64 = stick;
  ctx.r5.u64 = axis;
  sub_823BD348(ctx, base);
  return static_cast<float>(ctx.f1.f64);
}

// Projects a world-space map icon to its target (inside_x, inside_y) coordinates using
// Crackdown 2's exact CMap::Update projection math (sub_828915A0, lines 16776-16868).
bool ProjectMapIconToInsideCoords(PPCContext& ctx, uint8_t* base, uint32_t map, uint32_t icon_obj,
                                  float& out_ix, float& out_iy) {
  if (!map || !icon_obj) return false;
  const uint32_t vtable = Load32(base, icon_obj);
  if (!vtable) return false;
  const uint32_t is_vis_fn = Load32(base, vtable + 64u);
  const uint32_t get_pos_fn = Load32(base, vtable + 60u);
  if (!is_vis_fn || !get_pos_fn) return false;

  ScopedGuestRegs guard(ctx);
  const uint32_t scratch = (ctx.r1.u32 - 128u) & ~15u;
  ctx.r1.u32 = scratch - 128u;
  ctx.r3.u64 = icon_obj;
  REX_CALL_INDIRECT_FUNC(is_vis_fn);
  if ((ctx.r3.u32 & 0xFFu) == 0u) return false;

  ctx.r3.u64 = scratch;
  ctx.r4.u64 = icon_obj;
  REX_CALL_INDIRECT_FUNC(get_pos_fn);
  const uint32_t res_ea = ctx.r3.u32;
  if (!ValidGuestAddr(res_ea)) return false;

  const float wx = LoadFloat(base, res_ea + 0u);
  const float wz = LoadFloat(base, res_ea + 4u);

  // Exact constants from sub_828915A0 (lines 16348, 16466, 16615-16636):
  //   r22 = 0x820F0000 + 32560 = 0x820F7F30 (world origin X)
  //   r23 = 0x83090000 + 10160 = 0x830927B0 (world origin Z)
  //   r9  = 0x82100000 - 29568 = 0x820F8C80 -> +780 = 0x820F8F8C (inv_world_w), +784 = 0x820F8F90 (inv_world_h)
  //   f29 = *(f32*)(0x82090000 - 6068 = 0x8208E84C) (1.0f)
  //   f31 = *(f32*)(0x820F0000 - 21944 = 0x820EAA48) (0.5f)
  const float origin_x = LoadFloat(base, 0x820F7F30u);
  const float origin_z = LoadFloat(base, 0x830927B0u);
  const float scale_x = LoadFloat(base, 0x820F8F8Cu);
  const float scale_z = LoadFloat(base, 0x820F8F90u);
  const float one = LoadFloat(base, 0x8208E84Cu);
  const float half = LoadFloat(base, 0x820EAA48u);

  const float inside_w = LoadFloat(base, map + 44u);
  const float inside_h = LoadFloat(base, map + 48u);
  const float center_x = LoadFloat(base, map + 52u);
  const float center_y = LoadFloat(base, map + 56u);

  const float u = one - (wx - origin_x) * scale_x;
  const float v = one - (wz - origin_z) * scale_z;
  const float min_x = center_x - inside_w * half;
  const float max_x = center_x + inside_w * half;
  const float min_y = center_y - inside_h * half;
  const float max_y = center_y + inside_h * half;

  out_ix = std::clamp(u * inside_w + center_x - inside_w * half, min_x, max_x);
  out_iy = std::clamp(v * inside_h + center_y - inside_h * half, min_y, max_y);
  return std::isfinite(out_ix) && std::isfinite(out_iy);
}

void ClearMapSelectedIconHighlight(uint8_t* base, uint32_t map) {
  if (!map) return;
  const int32_t old_idx = static_cast<int32_t>(Load32(base, map + 8u));
  if (old_idx < 0) return;
  const uint32_t layer = Load32(base, map + 12u);
  if (layer >= 42u) return;
  const uint32_t vec_ea = kGuestMapIconLayersAddr + (layer << 4);
  const uint32_t beg = Load32(base, vec_ea + 4u);
  const uint32_t end = Load32(base, vec_ea + 8u);
  const int32_t count = (beg && end > beg) ? static_cast<int32_t>((end - beg) >> 2) : 0;
  if (count > 0) {
    int32_t idx = old_idx % count;
    if (idx < 0) idx += count;
    const uint32_t icon = Load32(base, beg + static_cast<uint32_t>(idx) * 4u);
    if (icon) Store8(base, icon + 614u, 0u);
  }
  Store32(base, map + 8u, 0xFFFFFFFFu);
}

}  // namespace

MouseMenu::ScopedButtonEdge::ScopedButtonEdge(uint8_t* guest_base, uint32_t inject_mask,
                                              int32_t explicit_slot)
    : base(guest_base) {
  if (!base || inject_mask == 0u) return;
  int32_t slot = explicit_slot;
  if (slot < 0) {
    slot = static_cast<int32_t>(Load32(base, kGuestActiveControllerAddr));
  }
  if (slot < 0 || slot > 3) slot = 0;
  btn_ea = kGuestButtonsBaseAddr + (static_cast<uint32_t>(slot) << 6);
  orig_val = Load32(base, btn_ea);
  Store32(base, btn_ea, orig_val | inject_mask);
  active = true;
}

MouseMenu::ScopedButtonEdge::~ScopedButtonEdge() {
  if (active) {
    Store32(base, btn_ea, orig_val);
  }
}

MouseMenu& MouseMenu::Instance() {
  static MouseMenu inst;
  return inst;
}

void MouseMenu::SetInputSystem(rex::hid::IInputSystem* input) {
  input_ = input;
}

void MouseMenu::Shutdown() {
  input_ = nullptr;
}

void MouseMenu::SetMenuCursorAllowed(bool allowed) {
  const bool prev = menu_cursor_allowed_.exchange(allowed, std::memory_order_relaxed);
  if (prev && !allowed) {
    ResetMenuState();
  }
}

void MouseMenu::OnControllerActivity() {
  hidden_for_controller_.store(true, std::memory_order_relaxed);
  PromptGlyphs::Instance().SetKbmActive(false);
}

void MouseMenu::OnKbmActivity() {
  hidden_for_controller_.store(false, std::memory_order_relaxed);
  PromptGlyphs::Instance().SetKbmActive(true);
}

void MouseMenu::ResetMenuState() {
  PromptGlyphs::Instance().ClearAll();
  std::lock_guard<std::mutex> lock(state_mtx_);
  map_drag_active_ = false;
  map_drag_moved_ = false;
  map_pending_confirm_a_ = false;
  slider_drag_active_ = false;
  active_slider_state_ = 0u;
  pending_pause_tab_ = -1;
  press_start_last_seen_ms_ = 0;
  press_start_prev_any_down_ = false;
  have_prev_stage_ = false;
  prev_lmb_down_ = false;
  prev_rmb_down_ = false;
  wheel_hover_locked_ = false;
  last_fw_vis_gen_ = 0u;
  cursor_mode_.store(static_cast<uint8_t>(CursorVisualMode::kDefault), std::memory_order_relaxed);
}

void MouseMenu::SetCursorVisual(CursorVisualMode mode) {
  cursor_mode_.store(static_cast<uint8_t>(mode), std::memory_order_relaxed);
  cursor_mode_ms_.store(NowMs(), std::memory_order_relaxed);
}

void MouseMenu::TriggerClickVisual() {
  last_click_visual_ms_.store(NowMs(), std::memory_order_relaxed);
}

void MouseMenu::QueueMenuPadPulse(uint16_t buttons, int64_t duration_ms) {
  if (buttons == 0u) return;
  pulse_buttons_.fetch_or(buttons, std::memory_order_relaxed);
  pulse_until_ms_.store(NowMs() + duration_ms, std::memory_order_relaxed);
}

uint16_t MouseMenu::SampleMenuPadPulse() {
  const int64_t until = pulse_until_ms_.load(std::memory_order_relaxed);
  if (until == 0) return 0u;
  if (NowMs() <= until) {
    return pulse_buttons_.load(std::memory_order_relaxed);
  }
  pulse_buttons_.store(0u, std::memory_order_relaxed);
  pulse_until_ms_.store(0, std::memory_order_relaxed);
  return 0u;
}

bool MouseMenu::IsGameWindowFocused() const {
#ifdef _WIN32
  HWND hwnd = renderer::D3D12Backend::Instance().hwnd();
  if (hwnd && IsWindow(hwnd)) {
    HWND fg = GetForegroundWindow();
    return (fg == hwnd || IsChild(fg, hwnd));
  }
#endif
  return true;
}

bool MouseMenu::PollPressStartAnyInput(bool in_window, int64_t now_ms) {
  if (!input_ || rexglue_guide::IsOpen() || !IsGameWindowFocused()) {
    press_start_prev_any_down_ = true;
    return false;
  }
  const bool key_down = input_->IsAnyKeyDown();
  const bool mouse_down = in_window && input_->IsAnyButtonDown();
  const bool any_down = key_down || mouse_down;

  // On the first frame entering the Press Start screen (after >300ms away), latch whatever is
  // currently held down so a key/click held from skipping intros or backing out of the main menu
  // requires a fresh press.
  const bool freshly_entered =
      (press_start_last_seen_ms_ == 0 || (now_ms - press_start_last_seen_ms_) > 300);
  press_start_last_seen_ms_ = now_ms;
  if (freshly_entered) {
    press_start_prev_any_down_ = any_down;
    return false;
  }

  const bool triggered = any_down && !press_start_prev_any_down_;
  press_start_prev_any_down_ = any_down;
  return triggered;
}

bool MouseMenu::QueryClientMousePixels(uint32_t rt_w, uint32_t rt_h, float& out_px,
                                       float& out_py) const {
  if (rt_w == 0 || rt_h == 0) return false;
#ifdef _WIN32
  HWND hwnd = renderer::D3D12Backend::Instance().hwnd();
  if (hwnd && IsWindow(hwnd)) {
    HWND fg = GetForegroundWindow();
    if (fg != hwnd && !IsChild(fg, hwnd)) {
      return false;
    }
    POINT pt{};
    RECT rc{};
    if (GetCursorPos(&pt) && ScreenToClient(hwnd, &pt) && GetClientRect(hwnd, &rc)) {
      const int32_t cw = rc.right - rc.left;
      const int32_t ch = rc.bottom - rc.top;
      if (cw <= 0 || ch <= 0) return false;
      if (pt.x < 0 || pt.y < 0 || pt.x >= cw || pt.y >= ch) return false;
      out_px = static_cast<float>(pt.x) * (static_cast<float>(rt_w) / static_cast<float>(cw));
      out_py = static_cast<float>(pt.y) * (static_cast<float>(rt_h) / static_cast<float>(ch));
      return true;
    }
  }
#endif
  if (!input_) return false;
  const rex::PointerState ps = input_->GetPointer();
  if (!ps.has_position || ps.window_width <= 0.0f || ps.window_height <= 0.0f) return false;
  if (ps.x < 0.0f || ps.y < 0.0f || ps.x >= ps.window_width || ps.y >= ps.window_height) {
    return false;
  }
  out_px = ps.x * (static_cast<float>(rt_w) / ps.window_width);
  out_py = ps.y * (static_cast<float>(rt_h) / ps.window_height);
  return true;
}

bool MouseMenu::QueryStageMouse(float& out_stage_x, float& out_stage_y) const {
  auto& backend = renderer::D3D12Backend::Instance();
  const uint32_t bw = backend.width();
  const uint32_t bh = backend.height();
  float px = 0.0f, py = 0.0f;
  if (!QueryClientMousePixels(bw, bh, px, py)) return false;

  float dst_x = 0.0f, dst_y = 0.0f, dst_w = static_cast<float>(bw), dst_h = static_cast<float>(bh);
  renderer::NativeD3DDevice::Instance().GetPresentViewportRect(bw, bh, dst_x, dst_y, dst_w, dst_h);
  if (dst_w <= 1.0f || dst_h <= 1.0f) return false;

  out_stage_x = (px - dst_x) * (1280.0f / dst_w);
  out_stage_y = (py - dst_y) * (720.0f / dst_h);
  return true;
}

CursorRenderState MouseMenu::GetCursorRenderState(uint32_t rt_w, uint32_t rt_h) {
  CursorRenderState st{};
  if (!input_ || !menu_cursor_allowed_.load(std::memory_order_relaxed)) return st;
  if (rexglue_guide::IsOpen()) return st;

  // Only render our custom cursor when the SDK is actively hiding the OS arrow (kHidden).
  // When ImGui/Guide or Alt-Tab is active, GetPointerModeToApply() automatically switches to kFree
  // so we never draw a double cursor.
  if (input_->GetPointerModeToApply() != rex::PointerMode::kHidden) return st;

  float px = 0.0f, py = 0.0f;
  if (!QueryClientMousePixels(rt_w, rt_h, px, py)) return st;

  const bool mouse_moved =
      have_cursor_pos_ &&
      (std::fabs(px - last_cursor_px_) > 2.0f || std::fabs(py - last_cursor_py_) > 2.0f);
  last_cursor_px_ = px;
  last_cursor_py_ = py;
  have_cursor_pos_ = true;
  if (mouse_moved || input_->IsAnyButtonDown()) {
    hidden_for_controller_.store(false, std::memory_order_relaxed);
    PromptGlyphs::Instance().SetKbmActive(true);
  }
  if (hidden_for_controller_.load(std::memory_order_relaxed)) {
    return st;
  }

  const int64_t now = NowMs();
  float dt = 1.0f / 60.0f;
  if (anim_last_ms_ != 0) {
    dt = std::clamp(static_cast<float>(now - anim_last_ms_) * 0.001f, 0.001f, 0.05f);
  }
  anim_last_ms_ = now;

  CursorVisualMode mode = static_cast<CursorVisualMode>(cursor_mode_.load(std::memory_order_relaxed));
  const int64_t mode_age = now - cursor_mode_ms_.load(std::memory_order_relaxed);
  if (mode_age > 120) {
    mode = CursorVisualMode::kDefault;
  }

  const float target_hover = (mode == CursorVisualMode::kHover) ? 1.0f : 0.0f;
  const float rate = (target_hover > anim_hover_blend_) ? 18.0f : 11.0f;
  anim_hover_blend_ += (target_hover - anim_hover_blend_) * std::clamp(dt * rate, 0.0f, 1.0f);
  if (std::fabs(anim_hover_blend_ - target_hover) < 0.005f) {
    anim_hover_blend_ = target_hover;
  }

  const int64_t click_age = now - last_click_visual_ms_.load(std::memory_order_relaxed);
  float pulse = 0.0f;
  if (click_age >= 0 && click_age < 190) {
    pulse = 1.0f - static_cast<float>(click_age) / 190.0f;
  }

  st.visible = true;
  st.x = px;
  st.y = py;
  st.mode = mode;
  st.lmb_down = input_->IsButtonDown(rex::MouseButton::kLeft);
  st.click_pulse = pulse;
  st.hover_blend = anim_hover_blend_;
  return st;
}

MouseMenu::FrameMouse& MouseMenu::PollFrameMouse() {
  const int64_t now = NowMs();
  // Coalesce multiple hook calls within the same guest frame (~6ms window) so edges and clicks
  // are evaluated consistently across CMenuScreen / Pause / Map / Popup / Slider hooks.
  if (frame_.valid && (now - frame_.poll_ms) < 6) {
    return frame_;
  }

  frame_ = FrameMouse{};
  frame_.valid = true;
  frame_.poll_ms = now;

  if (!input_ || rexglue_guide::IsOpen() || KbmInput::Instance().IsCapturingKey()) {
    prev_lmb_down_ = false;
    prev_rmb_down_ = false;
    return frame_;
  }

  float sx = 0.0f, sy = 0.0f;
  frame_.in_window = QueryStageMouse(sx, sy);
  if (!frame_.in_window) {
    prev_lmb_down_ = input_->IsButtonDown(rex::MouseButton::kLeft);
    prev_rmb_down_ = input_->IsButtonDown(rex::MouseButton::kRight);
    (void)input_->TakeWheel();
    return frame_;
  }

  frame_.stage_x = sx;
  frame_.stage_y = sy;
  if (have_prev_stage_) {
    frame_.stage_dx = sx - prev_stage_x_;
    frame_.stage_dy = sy - prev_stage_y_;
    frame_.moved = (std::fabs(frame_.stage_dx) > 0.4f || std::fabs(frame_.stage_dy) > 0.4f);
  }
  have_prev_stage_ = true;
  prev_stage_x_ = sx;
  prev_stage_y_ = sy;

  const bool lmb = input_->IsButtonDown(rex::MouseButton::kLeft);
  const bool rmb = input_->IsButtonDown(rex::MouseButton::kRight);
  const bool blocked_by_agent_ui =
      crackdown2::custom_agent::CustomAgentRegistry::Instance().IsPointBlockedByAgentUi(sx, sy);
  if (blocked_by_agent_ui) {
    prev_lmb_down_ = lmb;
    prev_rmb_down_ = rmb;
    (void)input_->TakeWheel();
    if (frame_.moved || lmb || rmb) {
      hidden_for_controller_.store(false, std::memory_order_relaxed);
      PromptGlyphs::Instance().SetKbmActive(true);
    }
    return frame_;
  }
  frame_.lmb_down = lmb;
  frame_.lmb_pressed = lmb && !prev_lmb_down_;
  frame_.lmb_released = !lmb && prev_lmb_down_;
  frame_.rmb_down = rmb;
  frame_.rmb_pressed = rmb && !prev_rmb_down_;
  prev_lmb_down_ = lmb;
  prev_rmb_down_ = rmb;

  if (frame_.lmb_pressed) {
    TriggerClickVisual();
    const float ddx = sx - last_lmb_press_x_;
    const float ddy = sy - last_lmb_press_y_;
    if ((now - last_lmb_press_ms_) <= 380 && (ddx * ddx + ddy * ddy) <= 22.0f * 22.0f) {
      frame_.double_click = true;
      last_lmb_press_ms_ = 0;
    } else {
      last_lmb_press_ms_ = now;
      last_lmb_press_x_ = sx;
      last_lmb_press_y_ = sy;
    }
  }

  frame_.wheel_delta = input_->TakeWheel();
  if (frame_.moved || frame_.lmb_down || frame_.rmb_down || frame_.wheel_delta != 0) {
    hidden_for_controller_.store(false, std::memory_order_relaxed);
    PromptGlyphs::Instance().SetKbmActive(true);
  }
  return frame_;
}

namespace {
// Live Scaleform alpha values captured from sub_82287278 before clamping native glyphs to 0.
std::atomic<int> g_fw_btn_alpha[4] = {100, 100, 100, 100};  // 0=B, 1=A, 2=X, 3=Y
std::atomic<int> g_social_btn_alpha[2] = {100, 100};        // 0=friendsBar(LB), 1=playersBar(RB)
std::atomic<bool> g_fw_btn_dirty{false};
std::atomic<bool> g_social_btn_dirty{false};
std::atomic<uint32_t> g_social_screen{0};
std::atomic<uint32_t> g_social_screen_vt{0};
std::atomic<uint32_t> g_social_slot{0};
// Track when Crackdown 2's CHudMovie::Display (sub_828D23E0) actually renders the OPTIONS
// and social bar movies (draw_flag != 0). Prevents TAB/Q/E from lingering on Credits or
// submenus where those movies stay alive in memory with _visible=1/_alpha=100 but are not drawn.
std::atomic<uint32_t> g_tracked_opt_mv{0};
std::atomic<int64_t> g_opt_last_draw_ms{0};
std::atomic<uint32_t> g_tracked_social_mv{0};
std::atomic<int64_t> g_social_last_draw_ms{0};
// Floating world interaction prompts (Enter Vehicle [Y], Pick Up [B], Equip [X],
// Call Helicopter [BACK]). Verified from crackdown2_314/318/325/326/330.log: Setup(text, btn_id)
// maps 0=A (aButton), 1=B (bButton), 2=Y (yButton), 3=X (xButton), 4=BACK (bckButton, kMapHeli).
// Button clips sit at local (26.50, 25.00) (bckButton at 25.90, 24.60) inside a 1000x50 movie.
struct WorldPromptSlot {
  std::atomic<uint32_t> obj{0};
  std::atomic<uint32_t> mv{0};
  std::atomic<int32_t> btn_id{-1};  // 0=A, 1=B, 2=Y, 3=X, 4=BACK
  std::atomic<int32_t> vp_x{0};
  std::atomic<int32_t> vp_y{0};
  std::atomic<int32_t> vp_w{1000};
  std::atomic<int32_t> vp_h{50};
  std::atomic<int64_t> last_render_ms{0};
  std::atomic<float> last_alpha{1.0f};
  std::atomic<bool> kbm_hidden{false};
};
constexpr size_t kMaxWorldPrompts = 8u;
std::array<WorldPromptSlot, kMaxWorldPrompts> g_world_prompts{};

// Context-sensitive control hint / tutorial box (e.g. Vehicle controls: RT Accelerate,
// LT Brake/Reverse, A Handbrake, Y Enter/Exit, B Horn). Verified from crackdown2_316.log:
// _root.controls1..5.icon.gotoAndStop(frame) followed by UpdateControls().
struct ControlsBoxRow {
  std::atomic<int32_t> frame{0};  // 3=A, 4=RT, 6=LT, 8=B, 10=Y
  std::atomic<float> stage_x{0.0f};
  std::atomic<float> stage_y{0.0f};
  std::atomic<float> stage_size{28.0f};
  std::atomic<bool> has_pos{false};
};
constexpr size_t kMaxControlsBoxRows = 8u;
std::array<ControlsBoxRow, kMaxControlsBoxRows> g_ctrl_box_rows{};
std::atomic<uint32_t> g_ctrl_box_obj{0};
std::atomic<uint32_t> g_ctrl_box_mv{0};
std::atomic<int32_t> g_ctrl_box_vp_x{0};
std::atomic<int32_t> g_ctrl_box_vp_y{0};
std::atomic<int32_t> g_ctrl_box_vp_w{1280};
std::atomic<int32_t> g_ctrl_box_vp_h{720};
std::atomic<int64_t> g_ctrl_box_last_render_ms{0};

std::atomic<uint32_t> g_kttc_obj{0};
std::atomic<uint32_t> g_kttc_mv{0};
std::atomic<int32_t> g_kttc_vp_x{0};
std::atomic<int32_t> g_kttc_vp_y{0};
std::atomic<int32_t> g_kttc_page{-1};
std::atomic<int32_t> g_kttc_hidden{1};
std::atomic<bool> g_kttc_bck_hidden{false};
std::atomic<bool> g_kttc_y_hidden{false};
std::atomic<uint8_t> g_ctrl_box_ctx{static_cast<uint8_t>(GameplayContext::kOnFoot)};
thread_local bool g_in_host_gfx_call = false;
}  // namespace

struct ScopedHostGfxFlag {
  bool prev;
  ScopedHostGfxFlag() : prev(g_in_host_gfx_call) { g_in_host_gfx_call = true; }
  ~ScopedHostGfxFlag() { g_in_host_gfx_call = prev; }
};

void MouseMenu::UpdateFooterPromptGlyphs(PPCContext& ctx, uint8_t* base) {
  std::lock_guard<std::mutex> lock(state_mtx_);
  if (!base || Load8(base, kGuestFrameworkActiveAddr) == 0u) {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupFooter);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupSocialBar);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupOptionsBar);
    return;
  }
  const uint32_t fw_screen = Load32(base, kGuestFrameworkScreenAddr);
  if (!fw_screen || Load8(base, fw_screen + 436u) == 0u) {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupFooter);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupSocialBar);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupOptionsBar);
    return;
  }
  const uint32_t fw_movie = GetScreenMovieView(base, fw_screen, 0u);
  if (!fw_movie) {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupFooter);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupSocialBar);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupOptionsBar);
    return;
  }

  // One-time ground-truth log of Crackdown 2's footer button prefix table at 0x83092100[0..3].
  if (!slot_table_logged_) {
    slot_table_logged_ = true;
    for (uint32_t s = 0u; s < 4u; ++s) {
      const uint32_t ea = Load32(base, 0x83092100u + s * 4u);
      char name[32]{};
      if (ValidGuestAddr(ea)) {
        for (size_t k = 0; k + 1 < sizeof(name); ++k) {
          const uint8_t ch = Load8(base, ea + static_cast<uint32_t>(k));
          if (!ch) break;
          name[k] = static_cast<char>(ch);
        }
      }
      REXLOG_INFO("PromptGlyphs: footer slot[{}] = '{}' (0x{:08X}) flag={}", s, name, ea,
                  Load8(base, fw_screen + 439u + s));
    }
  }

  // Top-right OPTIONS pill button (fw_screen slot 1): verified from crackdown2_304.log to be
  // Flash auto-named 'options.group.instance5' (31.5x23.5 at local (43.40, 0.10)).
  // Hide the native orange BACK pill and track its live stage position with filled Tab keycap.
  {
    const uint32_t holders = Load32(base, fw_screen + 64u);
    const uint32_t holders_end = Load32(base, fw_screen + 68u);
    const uint32_t slot_count =
        (holders && holders_end > holders) ? ((holders_end - holders) / 4u) : 0u;
    const uint32_t opt_movie = (slot_count > 1u) ? GetScreenMovieView(base, fw_screen, 1u) : 0u;
    if (g_tracked_opt_mv.exchange(opt_movie, std::memory_order_relaxed) != opt_movie) {
      g_opt_last_draw_ms.store(0, std::memory_order_relaxed);
    }
    const int64_t opt_now_ms = NowMs();
    const int64_t opt_draw_ms = g_opt_last_draw_ms.load(std::memory_order_relaxed);
    const bool opt_drawn = (opt_movie != 0u && opt_draw_ms > 0 && (opt_now_ms - opt_draw_ms) <= 120);
    bool submitted_opt = false;
    if (opt_movie) {
      double ox = 0.0, oy = 0.0, gx = 0.0, gy = 0.0, ix = 43.40, iy = 0.10;
      double oa = 100.0;
      bool opt_vis = false, dummy_b = false;
      const bool have_ox = TryGetMovieVar(ctx, base, opt_movie, "options._x", ox, dummy_b);
      const bool have_vis = TryGetMovieVar(ctx, base, opt_movie, "options._visible", oa, opt_vis);
      if (have_ox && have_vis) {
        const bool kbm_opt = PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
        bool inst_vis = true;
        double inst_alpha = 100.0;
        const bool got_iv =
            TryGetMovieVar(ctx, base, opt_movie, "options.group.instance5._visible", inst_alpha, inst_vis);
        const bool got_ia =
            TryGetMovieVar(ctx, base, opt_movie, "options.group.instance5._alpha", inst_alpha, dummy_b);
        if (kbm_opt) {
          if (!got_iv || inst_vis || !got_ia || inst_alpha > 1.0) {
            ScopedHostGfxFlag host_guard;
            SetMovieBoolVar(ctx, base, opt_movie, "options.group.instance5._visible", false, 0);
            SetMovieNumberVar(ctx, base, opt_movie, "options.group.instance5._alpha", 0.0, 0);
          }
        } else if (got_iv && !inst_vis) {
          ScopedHostGfxFlag host_guard;
          SetMovieBoolVar(ctx, base, opt_movie, "options.group.instance5._visible", true, 0);
          SetMovieNumberVar(ctx, base, opt_movie, "options.group.instance5._alpha", 100.0, 0);
        }
        bool grp_vis = true, txt_vis = true;
        double opt_alpha = 100.0, grp_alpha = 100.0, txt_alpha = 100.0;
        double dummy_num = 0.0;
        TryGetMovieVar(ctx, base, opt_movie, "options._alpha", opt_alpha, dummy_b);
        TryGetMovieVar(ctx, base, opt_movie, "options.group._visible", dummy_num, grp_vis);
        TryGetMovieVar(ctx, base, opt_movie, "options.group._alpha", grp_alpha, dummy_b);
        TryGetMovieVar(ctx, base, opt_movie, "options.group.textOptions._visible", dummy_num, txt_vis);
        TryGetMovieVar(ctx, base, opt_movie, "options.group.textOptions._alpha", txt_alpha, dummy_b);
        const float combined_alpha = std::clamp(
            static_cast<float>((opt_alpha / 100.0) * (grp_alpha / 100.0) * (txt_alpha / 100.0)),
            0.0f, 1.0f);
        if (kbm_opt && opt_drawn && opt_vis && grp_vis && txt_vis && combined_alpha > 0.01f) {
          TryGetMovieVar(ctx, base, opt_movie, "options._y", oy, dummy_b);
          TryGetMovieVar(ctx, base, opt_movie, "options.group._x", gx, dummy_b);
          TryGetMovieVar(ctx, base, opt_movie, "options.group._y", gy, dummy_b);
          TryGetMovieVar(ctx, base, opt_movie, "options.group.instance5._x", ix, dummy_b);
          TryGetMovieVar(ctx, base, opt_movie, "options.group.instance5._y", iy, dummy_b);
          const float cx = static_cast<float>(ox + gx + ix);
          const float cy = static_cast<float>(oy + gy + iy);
          if (cx > 0.0f && cx < 1300.0f && cy > 0.0f && cy < 720.0f) {
            PromptGlyphSubmit og{};
            og.filename = PromptGlyphs::FilenameForMenuXboxButton(0x0020u /*kBtnBack*/);
            og.stage_x = cx;
            og.stage_y = cy;
            og.stage_size = 28.0f;
            og.tint_rgba = PromptGlyphs::TintForMenuXboxButton(0x0020u /*kBtnBack*/);
            og.alpha = combined_alpha;
            PromptGlyphs::Instance().SubmitGroup(PromptGlyphs::kGroupOptionsBar, &og, 1, 100);
            submitted_opt = true;
          }
        }
      }
    }
    if (!submitted_opt) {
      PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupOptionsBar);
    }
  }

  // Verified against sub_828B52D0 (0=BACK, 1=CHANGE OPTION) and crackdown2_289.log
  // (bButton._y=674, aButton._y=646): 0=bButton(B), 1=aButton(A), 2=xButton(X), 3=yButton(Y).
  static constexpr struct {
    const char* vis_var;
    const char* x_var;
    const char* y_var;
    const char* alpha_var;
    float default_y;
    uint16_t btn_mask;
  } kFooterBtns[4] = {
      {"bButton._visible", "bButton._x", "bButton._y", "bButton._alpha", 674.0f, kBtnB},
      {"aButton._visible", "aButton._x", "aButton._y", "aButton._alpha", 646.0f, kBtnA},
      {"xButton._visible", "xButton._x", "xButton._y", "xButton._alpha", 618.0f, kBtnX},
      {"yButton._visible", "yButton._x", "yButton._y", "yButton._alpha", 590.0f, kBtnY},
  };

  const bool kbm_active = PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
  const uint32_t vis_gen = PromptGlyphs::Instance().GetVisibilityCacheGen();
  const bool need_vis_sync = (fw_movie != last_fw_movie_ || vis_gen != last_fw_vis_gen_ ||
                              kbm_active != last_fw_kbm_active_ ||
                              g_fw_btn_dirty.exchange(false, std::memory_order_relaxed));

  PromptGlyphSubmit submits[4]{};
  size_t submit_count = 0;

  for (uint32_t i = 0u; i < 4u; ++i) {
    const bool slot_active = (Load8(base, fw_screen + 439u + i) != 0u);
    const bool want_native_vis = kbm_active ? false : slot_active;
    if (need_vis_sync || last_fw_slot_vis_[i] != want_native_vis) {
      ScopedHostGfxFlag host_guard;
      SetMovieBoolVar(ctx, base, fw_movie, kFooterBtns[i].vis_var, want_native_vis, 2);
      const double restore_alpha =
          want_native_vis
              ? static_cast<double>(g_fw_btn_alpha[i].load(std::memory_order_relaxed))
              : 0.0;
      SetMovieNumberVar(ctx, base, fw_movie, kFooterBtns[i].alpha_var, restore_alpha, 2);
      last_fw_slot_vis_[i] = want_native_vis;
    }

    if (kbm_active && slot_active) {
      float bx = 1196.0f;
      float by = kFooterBtns[i].default_y;
      TryGetScreenMovieNumber(ctx, base, fw_screen, kFooterBtns[i].x_var, bx);
      TryGetScreenMovieNumber(ctx, base, fw_screen, kFooterBtns[i].y_var, by);
      const float balpha =
          static_cast<float>(g_fw_btn_alpha[i].load(std::memory_order_relaxed));
      PromptGlyphSubmit g{};
      g.filename = PromptGlyphs::FilenameForMenuXboxButton(kFooterBtns[i].btn_mask);
      g.stage_x = bx;
      g.stage_y = by;
      g.stage_size = 30.0f;  // ~22.5px visible keycap inside 128x128 Kenney outline PNG
      g.tint_rgba = PromptGlyphs::TintForMenuXboxButton(kFooterBtns[i].btn_mask);
      g.alpha = std::clamp(balpha / 100.0f, 0.0f, 1.0f);
      submits[submit_count++] = g;
    }
  }

  // Bottom-left social bar buttons (LB = Friends -> F1, RB = Recent Players -> F2).
  // Verified from crackdown2_306.log to live on sibling screen (e.g. 0x401E88A0 slot 0) as
  // 'friendsBar.group.button' and 'playersBar.group.button' (43.0x23.3, center-anchored).
  static constexpr struct {
    const char* bar;
    uint16_t btn_mask;
  } kSocialBtns[2] = {
      {"friendsBar", 0x0100u /*kBtnLB*/},
      {"playersBar", 0x0200u /*kBtnRB*/},
  };
  PromptGlyphSubmit social_submits[2]{};
  size_t social_count = 0;
  const bool need_social_sync =
      (fw_movie != last_fw_movie_ || vis_gen != last_fw_vis_gen_ ||
       !has_fw_social_state_ || kbm_active != last_fw_social_kbm_ ||
       g_social_btn_dirty.exchange(false, std::memory_order_relaxed));
  // Lightweight periodic guard (every ~60ms, SV_Normal=0 so ZERO StickyVariables heap allocs)
  // in case Scaleform's timeline resets _visible/_alpha when reopening Map/Pause or Main Menu.
  static int64_t s_last_social_rehide_ms = 0;
  const int64_t now_ms = NowMs();
  const bool periodic_rehide = kbm_active && ((now_ms - s_last_social_rehide_ms) >= 60);
  if (periodic_rehide) {
    s_last_social_rehide_ms = now_ms;
  }
  // Safely resolve the sibling social/lobby screen movie captured from sub_828F2C10,
  // guarded by vtable + movie holder bounds.
  uint32_t social_movie = 0u;
  {
    const uint32_t s_scr = g_social_screen.load(std::memory_order_relaxed);
    const uint32_t s_vt = g_social_screen_vt.load(std::memory_order_relaxed);
    const uint32_t s_slot = g_social_slot.load(std::memory_order_relaxed);
    if (s_scr && s_vt && ValidGuestAddr(s_scr) && Load32(base, s_scr) == s_vt) {
      const uint32_t sh = Load32(base, s_scr + 64u);
      const uint32_t se = Load32(base, s_scr + 68u);
      const uint32_t sc = (sh && se > sh) ? ((se - sh) / 4u) : 0u;
      if (s_slot < sc) {
        social_movie = GetScreenMovieView(base, s_scr, s_slot);
      }
    }
  }
  if (g_tracked_social_mv.exchange(social_movie, std::memory_order_relaxed) != social_movie) {
    g_social_last_draw_ms.store(0, std::memory_order_relaxed);
  }
  const int64_t social_draw_ms = g_social_last_draw_ms.load(std::memory_order_relaxed);
  const bool social_drawn =
      (social_movie != 0u && social_draw_ms > 0 && (now_ms - social_draw_ms) <= 120);
  if (social_movie) {
    for (uint32_t i = 0u; i < 2u; ++i) {
      const char* bar = kSocialBtns[i].bar;
      char var_vis[64], var_bar_vis[64], var_alpha[64], var_txt_alpha[64];
      char var_bx[64], var_by[64], var_gx[64], var_gy[64], var_ix[64], var_iy[64], var_ba[64];
      std::snprintf(var_vis, sizeof(var_vis), "%s.group.button._visible", bar);
      std::snprintf(var_bar_vis, sizeof(var_bar_vis), "%s._visible", bar);
      std::snprintf(var_alpha, sizeof(var_alpha), "%s.group.button._alpha", bar);
      std::snprintf(var_txt_alpha, sizeof(var_txt_alpha), "%s.group.text._alpha", bar);
      std::snprintf(var_bx, sizeof(var_bx), "%s._x", bar);
      std::snprintf(var_by, sizeof(var_by), "%s._y", bar);
      std::snprintf(var_ba, sizeof(var_ba), "%s._alpha", bar);
      std::snprintf(var_gx, sizeof(var_gx), "%s.group._x", bar);
      std::snprintf(var_gy, sizeof(var_gy), "%s.group._y", bar);
      std::snprintf(var_ix, sizeof(var_ix), "%s.group.button._x", bar);
      std::snprintf(var_iy, sizeof(var_iy), "%s.group.button._y", bar);

      bool bar_vis = false, dummy_b = false;
      double bx = 0.0, by = 0.0, bar_alpha = 100.0;
      const bool have_bar = TryGetMovieVar(ctx, base, social_movie, var_bx, bx, dummy_b) &&
                            TryGetMovieVar(ctx, base, social_movie, var_bar_vis, bar_alpha, bar_vis);
      if (!have_bar) continue;

      const bool want_native_vis = kbm_active ? false : bar_vis;
      if (need_social_sync) {
        ScopedHostGfxFlag host_guard;
        SetMovieBoolVar(ctx, base, social_movie, var_vis, want_native_vis, 2);
        SetMovieNumberVar(
            ctx, base, social_movie, var_alpha,
            want_native_vis
                ? static_cast<double>(g_social_btn_alpha[i].load(std::memory_order_relaxed))
                : 0.0,
            2);
      } else if (periodic_rehide && bar_vis) {
        bool cur_vis = true;
        double cur_alpha = 100.0;
        const bool got_v = TryGetMovieVar(ctx, base, social_movie, var_vis, cur_alpha, cur_vis);
        const bool got_a = TryGetMovieVar(ctx, base, social_movie, var_alpha, cur_alpha, dummy_b);
        if (!got_v || cur_vis || !got_a || cur_alpha > 1.0) {
          ScopedHostGfxFlag host_guard;
          SetMovieBoolVar(ctx, base, social_movie, var_vis, false, 0);
          SetMovieNumberVar(ctx, base, social_movie, var_alpha, 0.0, 0);
        }
      }
      if (kbm_active && social_drawn && bar_vis) {
        double gx = 0.0, gy = 0.0, ix = 0.0, iy = 0.0;
        bar_alpha = 100.0;
        TryGetMovieVar(ctx, base, social_movie, var_by, by, dummy_b);
        TryGetMovieVar(ctx, base, social_movie, var_ba, bar_alpha, dummy_b);
        TryGetMovieVar(ctx, base, social_movie, var_gx, gx, dummy_b);
        TryGetMovieVar(ctx, base, social_movie, var_gy, gy, dummy_b);
        const bool have_ix = TryGetMovieVar(ctx, base, social_movie, var_ix, ix, dummy_b);
        const bool have_iy = TryGetMovieVar(ctx, base, social_movie, var_iy, iy, dummy_b);
        if (!have_ix || !have_iy) continue;
        double txt_alpha = static_cast<double>(g_social_btn_alpha[i].load(std::memory_order_relaxed));
        TryGetMovieVar(ctx, base, social_movie, var_txt_alpha, txt_alpha, dummy_b);
        const float cx = static_cast<float>(bx + gx + ix);
        const float cy = static_cast<float>(by + gy + iy);
        const float alpha = std::clamp(
            static_cast<float>((bar_alpha / 100.0) * (txt_alpha / 100.0)), 0.0f, 1.0f);
        if (cx > -40.0f && cx < 1320.0f && cy > 0.0f && cy < 720.0f && alpha > 0.01f) {
          PromptGlyphSubmit g{};
          g.filename = PromptGlyphs::FilenameForMenuXboxButton(kSocialBtns[i].btn_mask);
          g.stage_x = cx;
          g.stage_y = cy;
          g.stage_size = 28.0f;
          g.tint_rgba = PromptGlyphs::TintForMenuXboxButton(kSocialBtns[i].btn_mask);
          g.alpha = alpha;
          social_submits[social_count++] = g;
        }
      }
    }
  }
  has_fw_social_state_ = true;
  last_fw_social_kbm_ = kbm_active;
  if (social_count > 0) {
    PromptGlyphs::Instance().SubmitGroup(PromptGlyphs::kGroupSocialBar, social_submits,
                                         social_count, 100);
  } else {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupSocialBar);
  }

  // Log fw_movie changes once so we can verify whether Map/Pause shares or recreates slot 0.
  if (fw_movie != last_fw_movie_) {
    REXLOG_INFO("PromptGlyphs: fw_movie changed 0x{:08X} -> 0x{:08X} (kbm={})",
                last_fw_movie_, fw_movie, kbm_active ? 1 : 0);
  }
  last_fw_movie_ = fw_movie;
  last_fw_vis_gen_ = vis_gen;
  last_fw_kbm_active_ = kbm_active;

  if (submit_count > 0) {
    PromptGlyphs::Instance().SubmitGroup(PromptGlyphs::kGroupFooter, submits, submit_count, 160);
  } else {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupFooter);
  }
}

void MouseMenu::OnCMenuScreenPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t screen,
                                       uint32_t& out_inject_buttons) {
  out_inject_buttons = 0u;
  if (!base || !screen) return;
  if (Load32(base, screen + 4u) != 6u) return;  // Only active interactive state
  if (KbmInput::Instance().IsCapturingKey()) return;

  // Do not handle mouse for a screen obscured by a confirmation popup on top of it.
  if (CallIsScreenBlocked(ctx, base, screen)) return;

  UpdateFooterPromptGlyphs(ctx, base);

  std::lock_guard<std::mutex> lock(state_mtx_);
  auto& m = PollFrameMouse();

  // "PRESS START" screen (screen+8 bit 0x20, single-item or awaiting active controller < 0):
  // allow ANY keyboard key or ANY mouse button to advance into the Main Menu!
  if ((Load32(base, screen + 8u) & 0x20u) != 0u) {
    const uint32_t p_beg = Load32(base, screen + 48u);
    const uint32_t p_end = Load32(base, screen + 52u);
    const uint32_t p_cnt = (p_beg && p_end > p_beg) ? ((p_end - p_beg) >> 2) : 0u;
    int32_t total_items = 0;
    for (uint32_t pi = 0u; pi < p_cnt && pi < 8u; ++pi) {
      const uint32_t p = Load32(base, p_beg + pi * 4u);
      if (!p) continue;
      const uint32_t ib = Load32(base, p + 44u);
      const uint32_t ie = Load32(base, p + 48u);
      if (ib && ie > ib) total_items += static_cast<int32_t>((ie - ib) >> 2);
    }
    const int32_t active_ctrl = static_cast<int32_t>(Load32(base, kGuestActiveControllerAddr));
    if (active_ctrl < 0 || total_items <= 1) {
      KbmInput::Instance().NotifyMenuActive();
      if (PollPressStartAnyInput(m.in_window, m.poll_ms)) {
        TriggerClickVisual();
        m.lmb_consumed = true;
        m.rmb_consumed = true;
        out_inject_buttons |= (kBtnStart | kBtnA);
      }
      return;
    }
  }

  if (!m.in_window) return;

  const int64_t now = m.poll_ms;
  const bool is_pause = (screen == active_pause_screen_ && (now - active_pause_ms_) < 250);
  const bool is_drop = (screen == active_drop_screen_ && (now - active_drop_ms_) < 250);

  // Clear stale slider drag if LMB was released.
  if (!m.lmb_down) {
    slider_drag_active_ = false;
  }

  // 1. Pause Menu Top Tabs (tabBox1..tabBox5) & Pause Map <-> Sidebar seamless focus switching.
  if (is_pause && Load8(base, screen + 386u) == 0u) {
    static constexpr float kTabCentersX[5] = {228.0f, 434.0f, 641.0f, 846.0f, 1052.0f};
    constexpr float kTabCenterY = 153.6f;
    constexpr float kTabHalfW = 99.0f;
    constexpr float kTabHalfH = 20.0f;
    const int32_t cur_tab = static_cast<int32_t>(Load32(base, screen + 344u));
    const uint32_t focus_mode = Load32(base, screen + 376u);

    // Complete deferred tab switch once Pause exits sub-focus (focus_mode == 0).
    if (pending_pause_tab_ >= 0 && pending_pause_tab_ < 5 && focus_mode == 0u) {
      const int32_t target = pending_pause_tab_;
      pending_pause_tab_ = -1;
      if (target != cur_tab && Load8(base, screen + 381u + static_cast<uint32_t>(target)) == 0u) {
        CallSwitchPauseTab(ctx, base, screen, target);
      }
    }

    for (int32_t t = 0; t < 5; ++t) {
      if (Load8(base, screen + 381u + static_cast<uint32_t>(t)) != 0u) continue;
      if (m.stage_x >= kTabCentersX[t] - kTabHalfW && m.stage_x <= kTabCentersX[t] + kTabHalfW &&
          m.stage_y >= kTabCenterY - kTabHalfH && m.stage_y <= kTabCenterY + kTabHalfH) {
        SetCursorVisual(CursorVisualMode::kHover);
        if (m.lmb_pressed && !m.lmb_consumed) {
          m.lmb_consumed = true;
          if (t != cur_tab) {
            if (focus_mode == 0u) {
              CallSwitchPauseTab(ctx, base, screen, t);
            } else {
              pending_pause_tab_ = t;
              out_inject_buttons |= kBtnB;
            }
          } else if (focus_mode != 0u) {
            // Clicking active tab while focused on map backs out cleanly to its sidebar.
            out_inject_buttons |= kBtnB;
          }
        }
        return;
      }
    }

    // Check Pause Map viewport interaction.
    const uint32_t pause_map = Load32(base, screen + 364u);
    if (pause_map && (cur_tab == 0 || cur_tab == 2)) {
      const float map_cx = LoadFloat(base, pause_map + 68u);
      const float map_cy = LoadFloat(base, pause_map + 72u);
      const float map_vw = LoadFloat(base, pause_map + 60u);
      const float map_vh = LoadFloat(base, pause_map + 64u);
      const bool has_valid_map = (map_vw > 40.0f && map_vh > 40.0f);
      const bool in_pause_sidebar =
          (m.stage_x >= 55.0f && m.stage_x <= 325.0f && m.stage_y >= 190.0f && m.stage_y <= 425.0f);
      const bool in_map_rect =
          has_valid_map && !in_pause_sidebar && m.stage_x >= (map_cx - map_vw * 0.5f) &&
          m.stage_x <= (map_cx + map_vw * 0.5f) && m.stage_y >= (map_cy - map_vh * 0.5f) &&
          m.stage_y <= (map_cy + map_vh * 0.5f);

      if (focus_mode == 1u) {
        // Clicking the left sidebar while focused on the Pause Map returns focus to the sidebar.
        if (in_pause_sidebar) {
          SetCursorVisual(CursorVisualMode::kHover);
          if (m.lmb_pressed && !m.lmb_consumed) {
            m.lmb_consumed = true;
            map_drag_active_ = false;
            out_inject_buttons |= kBtnB;
          }
          return;
        }
        // Right-click exits map focus back to the Pause sidebar.
        if (m.rmb_pressed && !m.rmb_consumed && !map_drag_active_) {
          m.rmb_consumed = true;
          out_inject_buttons |= kBtnB;
          return;
        }
        // When inside the map box, defer LMB/wheel to OnMapPreUpdate.
        if (in_map_rect || map_drag_active_) {
          return;
        }
      }
    }
  }

  // 2. Drop / Extraction Map screen: let OnMapPreUpdate & OnDropMapPreUpdate handle map area,
  //    but still allow Right-Click Back when not dragging.
  if (is_drop) {
    if (m.rmb_pressed && !m.rmb_consumed && !map_drag_active_) {
      m.rmb_consumed = true;
      out_inject_buttons |= kBtnB;
    }
    return;
  }

  // 3. Universal CMenuPanel hit-testing via Crackdown 2's own sub_82394A40 + sub_8222AF10.
  const uint32_t panels_begin = Load32(base, screen + 48u);
  const uint32_t panels_end = Load32(base, screen + 52u);
  const uint32_t panel_count =
      (panels_begin && panels_end > panels_begin) ? ((panels_end - panels_begin) >> 2) : 0u;
  const uint32_t active_panel_idx = Load32(base, screen + 32u);

  bool found_hit = false;
  uint32_t hit_panel_idx = 0u;
  uint32_t hit_panel = 0u;
  int32_t hit_item_idx = -1;
  int32_t hit_slot = -1;
  uint32_t hit_item = 0u;
  float hit_x = 0.0f;
  float hit_w = 0.0f;
  float best_area = 1e30f;
  bool any_enabled_panel = false;

  for (uint32_t pi = 0u; pi < panel_count && pi < 16u; ++pi) {
    const uint32_t panel = Load32(base, panels_begin + pi * 4u);
    if (!panel) continue;
    if (Load8(base, panel + 17u) == 0u || Load8(base, panel + 18u) == 0u) continue;
    any_enabled_panel = true;

    const uint32_t items_begin = Load32(base, panel + 44u);
    const uint32_t items_end = Load32(base, panel + 48u);
    const int32_t item_count =
        (items_begin && items_end > items_begin) ? static_cast<int32_t>((items_end - items_begin) >> 2)
                                                 : 0;
    if (item_count <= 0) continue;

    int32_t vis_slots = static_cast<int32_t>(Load32(base, panel + 28u));
    if (vis_slots <= 0 || vis_slots > item_count) vis_slots = item_count;
    vis_slots = std::min(vis_slots, 24);

    const uint32_t panel_flags = Load32(base, panel + 12u);
    const bool compact_horiz = ((panel_flags & 0x8u) != 0u) || (panel_count > 1u);

    for (int32_t slot = 0; slot < vis_slots; ++slot) {
      const int32_t item_idx = CallPanelSlotToItemIndex(ctx, base, panel, slot);
      if (item_idx < 0 || item_idx >= item_count) continue;
      const uint32_t item = Load32(base, items_begin + static_cast<uint32_t>(item_idx) * 4u);
      if (!item) continue;

      int32_t rx = 0, ry = 0, rw = 0, rh = 0;
      if (!CallGetItemRect(ctx, base, screen, panel, slot, rx, ry, rw, rh)) continue;

      const float pad_x = compact_horiz ? 4.0f : 10.0f;
      const float min_w = compact_horiz ? static_cast<float>(rw) : std::max(static_cast<float>(rw), 190.0f);
      const float bx = static_cast<float>(rx) - pad_x;
      const float bw = min_w + pad_x * 2.0f;
      const float by = static_cast<float>(ry) - 2.0f;
      const float bh = static_cast<float>(rh) + 4.0f;

      if (m.stage_x >= bx && m.stage_x <= bx + bw && m.stage_y >= by && m.stage_y <= by + bh) {
        const float area = bw * bh;
        if (!found_hit || area < best_area) {
          found_hit = true;
          hit_panel_idx = pi;
          hit_panel = panel;
          hit_item_idx = item_idx;
          hit_slot = slot;
          hit_item = item;
          hit_x = bx;
          hit_w = bw;
          best_area = area;
        }
      }
    }
  }

  if (any_enabled_panel) {
    KbmInput::Instance().NotifyMenuActive();
  }

  if (found_hit && hit_panel && hit_item) {
    SetCursorVisual(CursorVisualMode::kHover);

    if (wheel_hover_locked_) {
      const float wdx = m.stage_x - wheel_lock_x_;
      const float wdy = m.stage_y - wheel_lock_y_;
      if ((wdx * wdx + wdy * wdy) >= (10.0f * 10.0f) || m.lmb_pressed) {
        wheel_hover_locked_ = false;
      }
    }

    const bool hover_moved =
        !wheel_hover_locked_ &&
        (std::fabs(m.stage_dx) >= 1.5f || std::fabs(m.stage_dy) >= 1.5f);
    if (hover_moved) {
      if (hit_panel_idx != active_panel_idx) {
        CallSelectPanel(ctx, base, screen, hit_panel_idx);
      }
      const int32_t cur_sel = static_cast<int32_t>(Load32(base, hit_panel + 24u));
      if (hit_item_idx != cur_sel) {
        CallSelectItemInPlace(ctx, base, screen, hit_panel, hit_item_idx, hit_slot);
      }
    }

    if (m.lmb_pressed && !m.lmb_consumed && !slider_drag_active_) {
      m.lmb_consumed = true;
      if (hit_panel_idx != Load32(base, screen + 32u)) {
        CallSelectPanel(ctx, base, screen, hit_panel_idx);
      }
      if (hit_item_idx != static_cast<int32_t>(Load32(base, hit_panel + 24u))) {
        CallSelectItemInPlace(ctx, base, screen, hit_panel, hit_item_idx, hit_slot);
      }

      const uint32_t opts_begin = Load32(base, hit_item + 24u);
      const uint32_t opts_end = Load32(base, hit_item + 28u);
      const uint32_t opt_count =
          (opts_begin && opts_end > opts_begin) ? ((opts_end - opts_begin) >> 2) : 0u;
      if (opt_count > 1u) {
        const uint32_t cur_opt = Load32(base, hit_item + 12u);
        const bool click_prev = (hit_w > 40.0f && m.stage_x < hit_x + hit_w * 0.25f);
        const uint32_t new_opt = click_prev ? ((cur_opt + opt_count - 1u) % opt_count)
                                            : ((cur_opt + 1u) % opt_count);
        CallSetItemOption(ctx, base, screen, hit_panel, hit_item, new_opt);
        CallPlayUiSound(ctx, base, 26, click_prev ? 0 : 1, 0);
      } else {
        out_inject_buttons |= kBtnA;
      }
    }
  } else if (any_enabled_panel && active_panel_idx < panel_count) {
    // 4. Scroll arrows (upArrow / downArrow) on scrollable menus (e.g. Pause list).
    const uint32_t panel = Load32(base, panels_begin + active_panel_idx * 4u);
    if (panel) {
      const uint32_t items_begin = Load32(base, panel + 44u);
      const uint32_t items_end = Load32(base, panel + 48u);
      const int32_t item_count =
          (items_begin && items_end > items_begin)
              ? static_cast<int32_t>((items_end - items_begin) >> 2)
              : 0;
      const int32_t vis_slots = static_cast<int32_t>(Load32(base, panel + 28u));
      if (vis_slots > 0 && item_count > vis_slots) {
        static constexpr struct {
          const char* vis_var;
          const char* x_var;
          const char* y_var;
          int32_t dir;
        } kArrows[2] = {
            {"upArrow._visible", "upArrow._x", "upArrow._y", -1},
            {"downArrow._visible", "downArrow._x", "downArrow._y", +1},
        };
        for (const auto& ar : kArrows) {
          bool vis = false;
          float ax = 0.0f, ay = 0.0f;
          if (TryGetScreenMovieBool(ctx, base, screen, ar.vis_var, vis) && vis &&
              TryGetScreenMovieNumber(ctx, base, screen, ar.x_var, ax) &&
              TryGetScreenMovieNumber(ctx, base, screen, ar.y_var, ay)) {
            if (std::fabs(m.stage_x - ax) <= 24.0f && std::fabs(m.stage_y - ay) <= 18.0f) {
              SetCursorVisual(CursorVisualMode::kHover);
              if (m.lmb_pressed && !m.lmb_consumed) {
                m.lmb_consumed = true;
                const int32_t cur_sel = static_cast<int32_t>(Load32(base, panel + 24u));
                const int32_t next_sel = std::clamp(cur_sel + ar.dir, 0, item_count - 1);
                if (next_sel != cur_sel) {
                  CallSelectItem(ctx, base, screen, panel, next_sel);
                }
              }
              break;
            }
          }
        }
      }
    }
  }

  // 5. Mouse wheel scrolling on the active menu panel.
  if (m.wheel_delta != 0 && !m.wheel_consumed && any_enabled_panel &&
      active_panel_idx < panel_count) {
    const uint32_t panel = Load32(base, panels_begin + active_panel_idx * 4u);
    if (panel && Load8(base, panel + 17u) != 0u && Load8(base, panel + 18u) != 0u) {
      const uint32_t items_begin = Load32(base, panel + 44u);
      const uint32_t items_end = Load32(base, panel + 48u);
      const int32_t item_count =
          (items_begin && items_end > items_begin)
              ? static_cast<int32_t>((items_end - items_begin) >> 2)
              : 0;
      if (item_count > 1) {
        const int32_t step = (m.wheel_delta > 0) ? -1 : 1;
        const int32_t cur_sel = static_cast<int32_t>(Load32(base, panel + 24u));
        const bool wraps = (Load32(base, panel + 12u) & 0x20u) != 0u;
        int32_t next_sel = cur_sel + step;
        if (wraps) {
          next_sel = (next_sel % item_count + item_count) % item_count;
        } else {
          next_sel = std::clamp(next_sel, 0, item_count - 1);
        }
        if (next_sel != cur_sel) {
          CallSelectItem(ctx, base, screen, panel, next_sel);
          wheel_hover_locked_ = true;
          wheel_lock_x_ = m.stage_x;
          wheel_lock_y_ = m.stage_y;
        }
        m.wheel_consumed = true;
      }
    }
  }

  // 6. Framework footer button prompts (A / B / X / Y in bottom-right corner).
  if (!found_hit && Load8(base, kGuestFrameworkActiveAddr) != 0u) {
    const uint32_t fw_screen = Load32(base, kGuestFrameworkScreenAddr);
    if (fw_screen && Load8(base, fw_screen + 436u) != 0u) {
      static constexpr struct {
        const char* vis_var;
        const char* x_var;
        const char* y_var;
        float default_y;
        uint16_t btn_mask;
      } kFooterBtns[4] = {
          {"bButton._visible", "bButton._x", "bButton._y", 674.0f, kBtnB},
          {"aButton._visible", "aButton._x", "aButton._y", 646.0f, kBtnA},
          {"xButton._visible", "xButton._x", "xButton._y", 618.0f, kBtnX},
          {"yButton._visible", "yButton._x", "yButton._y", 590.0f, kBtnY},
      };
      for (uint32_t i = 0u; i < 4u; ++i) {
        if (Load8(base, fw_screen + 439u + i) == 0u) continue;
        float bx = 1196.0f;
        float by = kFooterBtns[i].default_y;
        TryGetScreenMovieNumber(ctx, base, fw_screen, kFooterBtns[i].x_var, bx);
        TryGetScreenMovieNumber(ctx, base, fw_screen, kFooterBtns[i].y_var, by);
        if (m.stage_x >= 960.0f && m.stage_x <= bx + 32.0f && m.stage_y >= by - 13.0f &&
            m.stage_y <= by + 13.0f) {
          SetCursorVisual(CursorVisualMode::kHover);
          if (m.lmb_pressed && !m.lmb_consumed) {
            m.lmb_consumed = true;
            out_inject_buttons |= kFooterBtns[i].btn_mask;
          }
          break;
        }
      }
    }
  }

  // 6b. On Pause Menu Map tab (focus_mode == 0), if the cursor didn't hit the left sidebar,
  //     tabs, arrows, or footer buttons and is over the map canvas, clicking/grabbing directly
  //     enters map focus (A) and arms dragging seamlessly.
  if (!found_hit && is_pause && Load8(base, screen + 386u) == 0u &&
      Load32(base, screen + 376u) == 0u) {
    const int32_t cur_tab = static_cast<int32_t>(Load32(base, screen + 344u));
    const uint32_t pause_map = Load32(base, screen + 364u);
    if (pause_map && (cur_tab == 0 || cur_tab == 2)) {
      const float map_cx = LoadFloat(base, pause_map + 68u);
      const float map_cy = LoadFloat(base, pause_map + 72u);
      const float map_vw = LoadFloat(base, pause_map + 60u);
      const float map_vh = LoadFloat(base, pause_map + 64u);
      const bool in_pause_sidebar =
          (m.stage_x >= 55.0f && m.stage_x <= 325.0f && m.stage_y >= 190.0f && m.stage_y <= 425.0f);
      if (map_vw > 40.0f && map_vh > 40.0f && !in_pause_sidebar &&
          m.stage_x >= (map_cx - map_vw * 0.5f) && m.stage_x <= (map_cx + map_vw * 0.5f) &&
          m.stage_y >= (map_cy - map_vh * 0.5f) && m.stage_y <= (map_cy + map_vh * 0.5f)) {
        SetCursorVisual(CursorVisualMode::kMapTarget);
        if (m.lmb_pressed && !m.lmb_consumed) {
          m.lmb_consumed = true;
          out_inject_buttons |= kBtnA;
          map_drag_active_ = true;
          map_drag_moved_ = false;
          map_drag_start_x_ = m.stage_x;
          map_drag_start_y_ = m.stage_y;
        }
      }
    }
  }

  // 7. Right-Click = Back (B) across all menu screens.
  if (m.rmb_pressed && !m.rmb_consumed && !map_drag_active_) {
    m.rmb_consumed = true;
    out_inject_buttons |= kBtnB;
  }
}

void MouseMenu::NotifyKttcMovie(uint32_t hud_obj, uint32_t mv, int32_t page, int32_t hidden_flag) {
  const uint32_t prev_mv = g_kttc_mv.exchange(mv, std::memory_order_relaxed);
  if (prev_mv != mv) {
    g_kttc_vp_x.store(0, std::memory_order_relaxed);
    g_kttc_vp_y.store(0, std::memory_order_relaxed);
    g_kttc_bck_hidden.store(false, std::memory_order_relaxed);
    g_kttc_y_hidden.store(false, std::memory_order_relaxed);
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupKttc);
  }
  g_kttc_obj.store(hud_obj, std::memory_order_relaxed);
  g_kttc_page.store(page, std::memory_order_relaxed);
  g_kttc_hidden.store(hidden_flag, std::memory_order_relaxed);
}

void MouseMenu::OnPauseScreenPreUpdate(PPCContext& ctx, uint8_t* base,
                                       uint32_t pause_screen, uint32_t& out_inject_buttons) {
  out_inject_buttons = 0u;
  if (!pause_screen) return;
  KbmInput::Instance().NotifyMenuActive();
  UpdateFooterPromptGlyphs(ctx, base);

  std::lock_guard<std::mutex> lock(state_mtx_);
  active_pause_screen_ = pause_screen;
  active_pause_ms_ = NowMs();

  // Pause Menu top tab bar: replace baked left/right (LS) stick icons with filled Q/E keycaps
  // backed by a matching dark-navy mask, and allow Q/E to step between enabled tabs.
  const bool pause_tabs_vis = (Load8(base, pause_screen + 386u) == 0u);
  const bool kbm_pause =
      PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen() && pause_tabs_vis;
  if (kbm_pause) {
    PromptGlyphSubmit tabs[2]{};
    tabs[0].filename = "keyboard_q.png";
    tabs[0].stage_x = 103.4f;
    tabs[0].stage_y = 152.5f;
    tabs[0].stage_size = 32.0f;
    tabs[0].tint_rgba = PromptGlyphs::TintForMenuXboxButton(0x0100u /*kBtnLB*/);
    tabs[0].alpha = 1.0f;
    tabs[0].opaque_backing = true;
    tabs[0].arrow_side = -1;

    tabs[1].filename = "keyboard_e.png";
    tabs[1].stage_x = 1177.9f;
    tabs[1].stage_y = 152.5f;
    tabs[1].stage_size = 32.0f;
    tabs[1].tint_rgba = PromptGlyphs::TintForMenuXboxButton(0x0200u /*kBtnRB*/);
    tabs[1].alpha = 1.0f;
    tabs[1].opaque_backing = true;
    tabs[1].arrow_side = 1;
    PromptGlyphs::Instance().SubmitGroup(PromptGlyphs::kGroupPauseTabs, tabs, 2, 60);

    // Rising-edge Q / E tab switching (skip disabled tabs, don't interfere with key capture).
    static bool s_prev_q = false;
    static bool s_prev_e = false;
    const bool q_down = input_ && input_->IsKeyDown(rex::VirtualKey::kQ);
    const bool e_down = input_ && input_->IsKeyDown(rex::VirtualKey::kE);
    const bool q_press = q_down && !s_prev_q;
    const bool e_press = e_down && !s_prev_e;
    s_prev_q = q_down;
    s_prev_e = e_down;
    if ((q_press || e_press) && !KbmInput::Instance().IsCapturingKey() &&
        Load32(base, pause_screen + 376u) == 0u) {
      const int32_t cur_tab = static_cast<int32_t>(Load32(base, pause_screen + 344u));
      const int32_t dir = q_press ? -1 : 1;
      for (int32_t step = 1; step <= 4; ++step) {
        const int32_t cand = cur_tab + dir * step;
        if (cand < 0 || cand >= 5) break;
        if (Load8(base, pause_screen + 381u + static_cast<uint32_t>(cand)) == 0u) {
          CallSwitchPauseTab(ctx, base, pause_screen, cand);
          break;
        }
      }
    }
  } else {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupPauseTabs);
  }

  if (map_pending_confirm_a_) {
    map_pending_confirm_a_ = false;
    out_inject_buttons |= kBtnA;
  }
}

void MouseMenu::OnMapPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t map, bool& force_snap) {
  if (!base || !map) return;
  KbmInput::Instance().NotifyMenuActive();

  std::lock_guard<std::mutex> lock(state_mtx_);
  auto& m = PollFrameMouse();
  const int64_t now = m.poll_ms;

  active_map_ = map;
  active_map_ms_ = now;

  // Read exact map viewport geometry populated by sub_828913D0 (CMap::Init).
  const float map_cx = LoadFloat(base, map + 68u);
  const float map_cy = LoadFloat(base, map + 72u);
  const float map_vw = LoadFloat(base, map + 60u);
  const float map_vh = LoadFloat(base, map + 64u);
  const float inside_w = LoadFloat(base, map + 44u);
  const float inside_h = LoadFloat(base, map + 48u);
  const float center_x = LoadFloat(base, map + 52u);
  const float center_y = LoadFloat(base, map + 56u);

  if (map_vw <= 40.0f || map_vh <= 40.0f || inside_w <= 40.0f || inside_h <= 40.0f) return;

  active_map_left_ = map_cx - map_vw * 0.5f;
  active_map_right_ = map_cx + map_vw * 0.5f;
  active_map_top_ = map_cy - map_vh * 0.5f;
  active_map_bottom_ = map_cy + map_vh * 0.5f;

  if (!m.in_window) {
    map_drag_active_ = false;
    return;
  }

  const bool pause_active = (active_pause_screen_ != 0u && (now - active_pause_ms_) < 250 &&
                             Load32(base, active_pause_screen_ + 364u) == map);
  const bool in_pause_sidebar =
      pause_active &&
      (m.stage_x >= 55.0f && m.stage_x <= 325.0f && m.stage_y >= 190.0f && m.stage_y <= 425.0f);
  const bool in_pause_tabs = pause_active && (m.stage_y >= 130.0f && m.stage_y <= 176.0f);
  const bool in_map = !in_pause_sidebar && !in_pause_tabs &&
                      (m.stage_x >= active_map_left_ && m.stage_x <= active_map_right_ &&
                       m.stage_y >= active_map_top_ && m.stage_y <= active_map_bottom_);

  const float min_x = center_x - inside_w * 0.5f;
  const float max_x = center_x + inside_w * 0.5f;
  const float min_y = center_y - inside_h * 0.5f;
  const float max_y = center_y + inside_h * 0.5f;

  uint32_t mode = Load32(base, map + 4u);
  float inside_x = LoadFloat(base, map + 36u);
  float inside_y = LoadFloat(base, map + 40u);

  // Cancel drag if LMB was released outside the window or RMB was pressed.
  if (m.rmb_pressed && map_drag_active_) {
    map_drag_active_ = false;
    map_drag_moved_ = false;
  }

  // Start drag/click when LMB presses inside the map viewport.
  if (in_map && m.lmb_pressed && !m.lmb_consumed) {
    m.lmb_consumed = true;
    map_drag_active_ = true;
    map_drag_moved_ = false;
    map_drag_start_x_ = m.stage_x;
    map_drag_start_y_ = m.stage_y;
  }

  if (map_drag_active_ && m.lmb_down) {
    const float total_dx = m.stage_x - map_drag_start_x_;
    const float total_dy = m.stage_y - map_drag_start_y_;
    if (!map_drag_moved_ && (total_dx * total_dx + total_dy * total_dy) >= 25.0f) {
      map_drag_moved_ = true;
    }

    if (map_drag_moved_) {
      SetCursorVisual(CursorVisualMode::kMapPan);
      if (m.stage_dx != 0.0f || m.stage_dy != 0.0f) {
        // If map is currently auto-focusing a static icon/coord (mode 2/3), switch to interactive
        // hover-snap pan (mode 4) so dragging moves freely across Pacific City.
        if (mode == 2u || mode == 3u) {
          mode = 4u;
          Store32(base, map + 4u, mode);
        }
        if (mode == 0u || mode == 4u) {
          inside_x = std::clamp(inside_x + m.stage_dx, min_x, max_x);
          inside_y = std::clamp(inside_y + m.stage_dy, min_y, max_y);
          ClearMapSelectedIconHighlight(base, map);
          Store32(base, map + 80u, CallGetGuestTickMs(ctx, base));
          SyncMapScaleformAndRenderer(ctx, base, map, inside_x, inside_y);
        }
      }
    } else if (in_map) {
      SetCursorVisual(CursorVisualMode::kMapTarget);
    }
    return;
  }

  // On LMB release after pressing inside the map: if not dragged, treat as click-to-center / select!
  if (map_drag_active_ && !m.lmb_down) {
    const bool was_drag = map_drag_moved_;
    map_drag_active_ = false;
    map_drag_moved_ = false;

    if (!was_drag && in_map) {
      const float off_x = m.stage_x - map_cx;
      const float off_y = m.stage_y - map_cy;
      const float dist_center = std::sqrt(off_x * off_x + off_y * off_y);

      if (dist_center <= 26.0f || m.double_click) {
        // Clicked on the centered reticle/icon or double-clicked -> confirm (A) on drop/map!
        if (dist_center > 26.0f && (mode == 0u || mode == 4u)) {
          inside_x = std::clamp(inside_x - off_x, min_x, max_x);
          inside_y = std::clamp(inside_y - off_y, min_y, max_y);
          ClearMapSelectedIconHighlight(base, map);
          Store32(base, map + 80u, 0u);
          SyncMapScaleformAndRenderer(ctx, base, map, inside_x, inside_y);
        }
        map_pending_confirm_a_ = true;
      } else if (mode == 1u) {
        // Icon-cycling mode: pick the visible icon in this layer closest to the clicked map point!
        const float target_ix = std::clamp(inside_x - off_x, min_x, max_x);
        const float target_iy = std::clamp(inside_y - off_y, min_y, max_y);
        const uint32_t layer = Load32(base, map + 12u);
        if (layer < 42u) {
          const uint32_t vec_ea = kGuestMapIconLayersAddr + (layer << 4);
          const uint32_t beg = Load32(base, vec_ea + 4u);
          const uint32_t end = Load32(base, vec_ea + 8u);
          const int32_t count =
              (beg && end > beg) ? static_cast<int32_t>((end - beg) >> 2) : 0;
          int32_t best_idx = -1;
          float best_d2 = 1e30f;
          for (int32_t i = 0; i < count; ++i) {
            const uint32_t icon = Load32(base, beg + static_cast<uint32_t>(i) * 4u);
            float ix = 0.0f, iy = 0.0f;
            if (!ProjectMapIconToInsideCoords(ctx, base, map, icon, ix, iy)) continue;
            const float dx = ix - target_ix;
            const float dy = iy - target_iy;
            const float d2 = dx * dx + dy * dy;
            if (d2 < best_d2) {
              best_d2 = d2;
              best_idx = i;
            }
          }
          if (best_idx >= 0) {
            ClearMapSelectedIconHighlight(base, map);
            Store32(base, map + 8u, static_cast<uint32_t>(best_idx));
            force_snap = true;
            CallPlayUiSound(ctx, base, 36);
          }
        }
      } else {
        // Mode 0 / 2 / 3 / 4: jump-pan directly to the clicked spot and trigger instant icon snap!
        if (mode == 2u || mode == 3u) {
          mode = 4u;
          Store32(base, map + 4u, mode);
        }
        inside_x = std::clamp(inside_x - off_x, min_x, max_x);
        inside_y = std::clamp(inside_y - off_y, min_y, max_y);
        ClearMapSelectedIconHighlight(base, map);
        Store32(base, map + 80u, 0u);  // Allow sub_828915A0 to snap to clicked icon immediately!
        SyncMapScaleformAndRenderer(ctx, base, map, inside_x, inside_y);
      }
    }
  }

  // Hover visual + scroll wheel support over the map viewport.
  if (in_map) {
    SetCursorVisual(CursorVisualMode::kMapTarget);

    if (m.wheel_delta != 0 && !m.wheel_consumed) {
      m.wheel_consumed = true;
      const int32_t dir = (m.wheel_delta > 0) ? -1 : 1;
      if (mode == 1u) {
        const uint32_t layer = Load32(base, map + 12u);
        if (layer < 42u) {
          const uint32_t vec_ea = kGuestMapIconLayersAddr + (layer << 4);
          const uint32_t beg = Load32(base, vec_ea + 4u);
          const uint32_t end = Load32(base, vec_ea + 8u);
          const int32_t count =
              (beg && end > beg) ? static_cast<int32_t>((end - beg) >> 2) : 0;
          if (count > 1) {
            int32_t cur = static_cast<int32_t>(Load32(base, map + 8u));
            if (cur < 0) cur = 0;
            for (int32_t tries = 0; tries < count; ++tries) {
              cur = (cur + dir + count) % count;
              const uint32_t icon = Load32(base, beg + static_cast<uint32_t>(cur) * 4u);
              float ix = 0.0f, iy = 0.0f;
              if (ProjectMapIconToInsideCoords(ctx, base, map, icon, ix, iy)) {
                ClearMapSelectedIconHighlight(base, map);
                Store32(base, map + 8u, static_cast<uint32_t>(cur));
                force_snap = true;
                CallPlayUiSound(ctx, base, 36);
                break;
              }
            }
          }
        }
      } else if (mode == 0u || mode == 4u) {
        inside_y = std::clamp(inside_y - static_cast<float>(dir) * 48.0f, min_y, max_y);
        ClearMapSelectedIconHighlight(base, map);
        Store32(base, map + 80u, CallGetGuestTickMs(ctx, base));
        SyncMapScaleformAndRenderer(ctx, base, map, inside_x, inside_y);
      }
    }
  }
}

void MouseMenu::OnMapPostUpdate(PPCContext& ctx, uint8_t* base, uint32_t map, uint32_t pre_mode,
                                float pre_x, float pre_y, bool force_snap) {
  if (!base || !ValidGuestAddr(map) || force_snap || !IsSimGameClockEnabled()) return;
  if (pre_mode != 0u && pre_mode != 4u) return;

  const float scale = GetSimStepScale();
  if (!std::isfinite(scale) || scale <= 0.0f || scale >= 1.0f) return;

  const float post_x = LoadFloat(base, map + 36u);
  const float post_y = LoadFloat(base, map + 40u);
  if (post_x == pre_x && post_y == pre_y) return;

  // In sub_828915A0 (CMap::Update), mode 0 & mode 4 left-stick pan and mode 4 icon auto-snap
  // lerp are mutually exclusive per frame and both apply unscaled 30 Hz per-frame constants:
  //   - Pan:  inside += (-stick_x, +stick_y) * *(float*)0x820F7E50
  //   - Snap: inside += (target - inside) * *(float*)0x82114960
  // When stick pans in mode 4, sub_828915A0 clears map+8 to -1 and updates map+80 to now_ms,
  // skipping auto-snap. When auto-snap runs in mode 4, map+8 holds the snapped icon index >= 0.
  const int32_t post_icon = static_cast<int32_t>(Load32(base, map + 8u));
  float new_x = post_x;
  float new_y = post_y;

  if (pre_mode == 4u && post_icon >= 0) {
    const uint32_t layer = Load32(base, map + 12u);
    float target_x = post_x;
    float target_y = post_y;
    bool have_target = false;
    if (layer < 42u) {
      const uint32_t vec_ea = kGuestMapIconLayersAddr + (layer << 4);
      const uint32_t beg = Load32(base, vec_ea + 4u);
      const uint32_t end = Load32(base, vec_ea + 8u);
      const int32_t count = (beg && end > beg) ? static_cast<int32_t>((end - beg) >> 2) : 0;
      if (post_icon < count) {
        const uint32_t icon = Load32(base, beg + static_cast<uint32_t>(post_icon) * 4u);
        have_target = ProjectMapIconToInsideCoords(ctx, base, map, icon, target_x, target_y);
      }
    }
    const float k = LoadFloat(base, 0x82114960u);
    if (have_target && std::isfinite(k) && k > 0.0f && k < 1.0f) {
      const float rem_x = target_x - pre_x;
      const float rem_y = target_y - pre_y;
      if ((std::fabs(rem_x) + std::fabs(rem_y)) > 0.25f) {
        const float k_scaled = 1.0f - std::pow(1.0f - k, scale);
        new_x = pre_x + rem_x * k_scaled;
        new_y = pre_y + rem_y * k_scaled;
      } else {
        new_x = target_x;
        new_y = target_y;
      }
    }
  } else {
    const float inside_w = LoadFloat(base, map + 44u);
    const float inside_h = LoadFloat(base, map + 48u);
    const float center_x = LoadFloat(base, map + 52u);
    const float center_y = LoadFloat(base, map + 56u);
    const float half = LoadFloat(base, 0x820EAA48u);
    const float min_x = center_x - inside_w * half;
    const float max_x = center_x + inside_w * half;
    const float min_y = center_y - inside_h * half;
    const float max_y = center_y + inside_h * half;

    const uint32_t ctrl = Load32(base, kGuestActiveControllerAddr);
    const float pan_speed = LoadFloat(base, 0x820F7E50u);
    if (post_x != pre_x) {
      const float raw_dx = -CallGetStickAxis(ctx, base, ctrl, 0u, 0u) * pan_speed;
      const float dx_30hz = (raw_dx * (post_x - pre_x) > 0.0f) ? raw_dx : (post_x - pre_x);
      new_x = std::clamp(pre_x + dx_30hz * scale, min_x, max_x);
    }
    if (post_y != pre_y) {
      const float raw_dy = CallGetStickAxis(ctx, base, ctrl, 0u, 1u) * pan_speed;
      const float dy_30hz = (raw_dy * (post_y - pre_y) > 0.0f) ? raw_dy : (post_y - pre_y);
      new_y = std::clamp(pre_y + dy_30hz * scale, min_y, max_y);
    }
  }

  if (new_x != post_x || new_y != post_y) {
    SyncMapScaleformAndRenderer(ctx, base, map, new_x, new_y);
  }
}

void MouseMenu::OnDropMapPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t drop_screen,
                                   uint32_t& out_inject_buttons) {
  out_inject_buttons = 0u;
  if (!base || !drop_screen) return;
  KbmInput::Instance().NotifyMenuActive();
  UpdateFooterPromptGlyphs(ctx, base);

  std::lock_guard<std::mutex> lock(state_mtx_);
  active_drop_screen_ = drop_screen;
  active_drop_ms_ = NowMs();

  if (map_pending_confirm_a_) {
    map_pending_confirm_a_ = false;
    const uint32_t map = Load32(base, drop_screen + 336u);
    if (map && CallGetMapHoveredIcon(ctx, base, map) != 0u) {
      out_inject_buttons |= kBtnA;
    }
  }
}

void MouseMenu::OnPopupPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t popup_screen,
                                 uint32_t& out_inject_buttons) {
  out_inject_buttons = 0u;
  if (!base || !popup_screen) return;
  const int32_t opt_count = static_cast<int32_t>(Load32(base, popup_screen + 324u));
  if (opt_count <= 0) {
    last_popup_movie_ = 0u;
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupPopup);
    return;
  }

  KbmInput::Instance().NotifyMenuActive();

  std::lock_guard<std::mutex> lock(state_mtx_);
  auto& m = PollFrameMouse();

  const uint32_t popup_data = Load32(base, kGuestPopupDataPtrAddr);
  if (!popup_data) {
    last_popup_movie_ = 0u;
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupPopup);
    return;
  }

  const uint32_t popup_movie = GetScreenMovieView(base, popup_screen, 0u);
  const bool kbm_active = PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
  const bool need_popup_sync =
      (popup_movie != last_popup_movie_ || kbm_active != last_popup_kbm_active_);

  // Lightweight periodic guard (SV_Normal=0) in case Scaleform re-shows option%dButton after
  // popup open/animation (same pattern as footer/social button hiding).
  static int64_t s_last_popup_rehide_ms = 0;
  const int64_t now_ms = NowMs();
  const bool periodic_rehide = kbm_active && ((now_ms - s_last_popup_rehide_ms) >= 60);
  if (periodic_rehide) {
    s_last_popup_rehide_ms = now_ms;
  }

  PromptGlyphSubmit popup_submits[4]{};
  size_t popup_submit_count = 0;

  uint32_t back_btn_mask = 0u;
  bool hit_handled = false;
  const int32_t max_opts = std::min(opt_count, 4);
  for (int32_t i = 0; i < max_opts; ++i) {
    const bool opt_active =
        (Load16(base, popup_data + static_cast<uint32_t>(i) * 512u + 2382u) != 0u);
    const uint32_t bit_idx = Load32(base, kGuestPopupBtnBitTableAddr + static_cast<uint32_t>(i) * 4u);
    if (bit_idx >= 32u) continue;
    const uint32_t mask = 1u << bit_idx;
    if (opt_active && bit_idx == 13u) back_btn_mask = mask;  // B button option (Cancel / No)

    char var_btn_vis[48], var_btn_alpha[48], var_btn_x[48], var_btn_y[48];
    char var_txt_x[48], var_txt_y[48], var_txt_w[48], var_txt_h[48];
    std::snprintf(var_btn_vis, sizeof(var_btn_vis), "option%dButton._visible", i + 1);
    std::snprintf(var_btn_alpha, sizeof(var_btn_alpha), "option%dButton._alpha", i + 1);
    std::snprintf(var_btn_x, sizeof(var_btn_x), "option%dButton._x", i + 1);
    std::snprintf(var_btn_y, sizeof(var_btn_y), "option%dButton._y", i + 1);
    std::snprintf(var_txt_x, sizeof(var_txt_x), "option%dText._x", i + 1);
    std::snprintf(var_txt_y, sizeof(var_txt_y), "option%dText._y", i + 1);
    std::snprintf(var_txt_w, sizeof(var_txt_w), "option%dText._width", i + 1);
    std::snprintf(var_txt_h, sizeof(var_txt_h), "option%dText._height", i + 1);

    const bool want_native_vis = kbm_active ? false : opt_active;
    if (popup_movie && (need_popup_sync || last_popup_opt_vis_[i] != want_native_vis)) {
      ScopedHostGfxFlag host_guard;
      SetMovieBoolVar(ctx, base, popup_movie, var_btn_vis, want_native_vis, 2);
      SetMovieNumberVar(ctx, base, popup_movie, var_btn_alpha, want_native_vis ? 100.0 : 0.0, 2);
      last_popup_opt_vis_[i] = want_native_vis;
    } else if (popup_movie && periodic_rehide && opt_active) {
      bool cur_vis = true;
      double cur_alpha = 100.0;
      double dummy_num = 0.0;
      bool dummy_b = false;
      const bool got_v = TryGetMovieVar(ctx, base, popup_movie, var_btn_vis, dummy_num, cur_vis);
      const bool got_a = TryGetMovieVar(ctx, base, popup_movie, var_btn_alpha, cur_alpha, dummy_b);
      if (!got_v || cur_vis || !got_a || cur_alpha > 1.0) {
        ScopedHostGfxFlag host_guard;
        SetMovieBoolVar(ctx, base, popup_movie, var_btn_vis, false, 0);
        SetMovieNumberVar(ctx, base, popup_movie, var_btn_alpha, 0.0, 0);
      }
    }

    if (!opt_active) continue;

    float bx = 0.0f, by = 0.0f, tx = 0.0f, ty = 0.0f, tw = 0.0f, th = 0.0f;
    const bool has_btn = TryGetScreenMovieNumber(ctx, base, popup_screen, var_btn_x, bx) &&
                         TryGetScreenMovieNumber(ctx, base, popup_screen, var_btn_y, by);
    const bool has_txt = TryGetScreenMovieNumber(ctx, base, popup_screen, var_txt_x, tx) &&
                         TryGetScreenMovieNumber(ctx, base, popup_screen, var_txt_y, ty);
    if (!has_btn && !has_txt) continue;

    if (kbm_active && has_btn) {
      PromptGlyphSubmit g{};
      g.filename = PromptGlyphs::FilenameForMenuXboxButton(static_cast<uint16_t>(mask));
      g.stage_x = bx;
      g.stage_y = by;
      g.stage_size = 30.0f;
      g.tint_rgba = PromptGlyphs::TintForMenuXboxButton(static_cast<uint16_t>(mask));
      g.alpha = 1.0f;
      popup_submits[popup_submit_count++] = g;
    }

    if (hit_handled || !m.in_window) continue;

    TryGetScreenMovieNumber(ctx, base, popup_screen, var_txt_w, tw);
    TryGetScreenMovieNumber(ctx, base, popup_screen, var_txt_h, th);
    if (tw < 80.0f) tw = 160.0f;
    if (th < 20.0f) th = 28.0f;

    float min_x = has_txt ? tx : (bx - 16.0f);
    float max_x = has_txt ? (tx + tw) : (bx + 16.0f);
    float min_y = has_txt ? ty : (by - 14.0f);
    float max_y = has_txt ? (ty + th) : (by + 14.0f);
    if (has_btn) {
      min_x = std::min(min_x, bx - 18.0f);
      max_x = std::max(max_x, bx + 18.0f);
      min_y = std::min(min_y, by - 14.0f);
      max_y = std::max(max_y, by + 14.0f);
    }

    if (m.stage_x >= min_x - 6.0f && m.stage_x <= max_x + 6.0f &&
        m.stage_y >= min_y - 4.0f && m.stage_y <= max_y + 4.0f) {
      SetCursorVisual(CursorVisualMode::kHover);
      if (m.lmb_pressed && !m.lmb_consumed) {
        m.lmb_consumed = true;
        out_inject_buttons |= mask;
      }
      hit_handled = true;
    }
  }

  last_popup_movie_ = popup_movie;
  last_popup_kbm_active_ = kbm_active;
  if (popup_submit_count > 0) {
    PromptGlyphs::Instance().SubmitGroup(PromptGlyphs::kGroupPopup, popup_submits,
                                         popup_submit_count, 160);
  } else {
    PromptGlyphs::Instance().ClearGroup(PromptGlyphs::kGroupPopup);
  }

  if (!hit_handled && m.in_window && m.rmb_pressed && !m.rmb_consumed && back_btn_mask != 0u) {
    m.rmb_consumed = true;
    out_inject_buttons |= back_btn_mask;
  }
}

void MouseMenu::OnSliderPreUpdate(PPCContext& ctx, uint8_t* base, uint32_t screen,
                                  int32_t slider_idx, uint32_t slider_state) {
  if (!base || !screen || !slider_state) return;
  KbmInput::Instance().NotifyMenuActive();

  std::lock_guard<std::mutex> lock(state_mtx_);
  auto& m = PollFrameMouse();
  if (!m.in_window) {
    slider_drag_active_ = false;
    return;
  }

  // Build exact slider clip path using the active panel's prefix/suffix (sub_828F1C28:16044-16067).
  const uint32_t active_pi = Load32(base, screen + 32u);
  const uint32_t panels_begin = Load32(base, screen + 48u);
  const uint32_t panel = panels_begin ? Load32(base, panels_begin + active_pi * 4u) : 0u;

  char clip_base[64]{};
  if (panel) {
    const char* pfx = reinterpret_cast<const char*>(GuestAt(base, panel + 265u));
    const char* sfx = reinterpret_cast<const char*>(GuestAt(base, panel + 585u));
    std::snprintf(clip_base, sizeof(clip_base), "%s%d%s", pfx ? pfx : "slider", slider_idx + 1,
                  sfx ? sfx : "");
  } else {
    std::snprintf(clip_base, sizeof(clip_base), "slider%d", slider_idx + 1);
  }

  char var_x[96], var_y[96], var_w[96], var_h[96], var_frames[96];
  std::snprintf(var_x, sizeof(var_x), "%s._x", clip_base);
  std::snprintf(var_y, sizeof(var_y), "%s._y", clip_base);
  std::snprintf(var_w, sizeof(var_w), "%s._width", clip_base);
  std::snprintf(var_h, sizeof(var_h), "%s._height", clip_base);
  std::snprintf(var_frames, sizeof(var_frames), "%s.sliderBar._totalframes", clip_base);

  float sx = 0.0f, sy = 0.0f, sw = 0.0f, sh = 0.0f, max_frames_f = 0.0f;
  if (!TryGetScreenMovieNumber(ctx, base, screen, var_x, sx) ||
      !TryGetScreenMovieNumber(ctx, base, screen, var_y, sy) ||
      !TryGetScreenMovieNumber(ctx, base, screen, var_w, sw) ||
      !TryGetScreenMovieNumber(ctx, base, screen, var_h, sh) || sw <= 10.0f || sh <= 4.0f) {
    return;
  }

  int32_t max_val = 100;
  if (TryGetScreenMovieNumber(ctx, base, screen, var_frames, max_frames_f) && max_frames_f >= 2.0f) {
    max_val = static_cast<int32_t>(std::lround(max_frames_f));
  }

  // Scaleform sliders in Crackdown 2 are center-pivoted horizontally & vertically.
  const float left = sx - sw * 0.5f;
  const float right = sx + sw * 0.5f;
  const float top = sy - std::max(sh * 0.5f, 16.0f);
  const float bottom = sy + std::max(sh * 0.5f, 16.0f);

  const bool in_slider =
      (m.stage_x >= left - 8.0f && m.stage_x <= right + 8.0f && m.stage_y >= top &&
       m.stage_y <= bottom);

  if (!m.lmb_down && active_slider_state_ == slider_state) {
    slider_drag_active_ = false;
  }

  if (in_slider) {
    SetCursorVisual(CursorVisualMode::kHover);
    if (m.lmb_pressed) {
      m.lmb_consumed = true;
      slider_drag_active_ = true;
      active_slider_state_ = slider_state;
    }
  }

  if (slider_drag_active_ && active_slider_state_ == slider_state && m.lmb_down) {
    const float t = std::clamp((m.stage_x - left) / sw, 0.0f, 1.0f);
    const int32_t new_val =
        std::clamp(1 + static_cast<int32_t>(std::lround(t * static_cast<float>(max_val - 1))), 1,
                   max_val);
    const int32_t cur_val = static_cast<int32_t>(Load32(base, slider_state + 8u));
    if (new_val != cur_val) {
      Store32(base, slider_state + 8u, static_cast<uint32_t>(new_val));
      const uint32_t cb_fn = Load32(base, slider_state + 0u);
      if (cb_fn) {
        ScopedGuestRegs guard(ctx);
        ctx.r3.s64 = new_val;
        REX_CALL_INDIRECT_FUNC(cb_fn);
      }
      CallPlayUiSound(ctx, base, 26, (new_val > cur_val) ? 1 : 0, 0);
    }
  }
}

void MouseMenu::OnTitleScreenPreUpdate(PPCContext& /*ctx*/, uint8_t* /*base*/,
                                       uint32_t& out_inject_buttons) {
  out_inject_buttons = 0u;
  KbmInput::Instance().NotifyMenuActive();

  std::lock_guard<std::mutex> lock(state_mtx_);
  auto& m = PollFrameMouse();
  if (PollPressStartAnyInput(m.in_window, m.poll_ms)) {
    TriggerClickVisual();
    m.lmb_consumed = true;
    m.rmb_consumed = true;
    out_inject_buttons |= (kBtnStart | kBtnA);
  }
}

}  // namespace crackdown2

// -----------------------------------------------------------------------------
// Guest hooks wiring Crackdown 2's Pause Menu, Tactical Map, Drop Map, Popups,
// Sliders, and Title Screen into MouseMenu.
// -----------------------------------------------------------------------------

// sub_8222AF10(panel, slot, flag): Maps a visible menu slot to an item index using
// scroll_top (+32) / focus_slot (+36). During mouse hover selection we keep those fields
// locked so Crackdown 2's sub_828F18B8 highlights the hovered row in place without
// shifting/scrolling the list underneath the cursor.
REX_HOOK_RAW(sub_8222AF10) {
  if (crackdown2::detail::g_preserve_scroll_active &&
      ctx.r3.u32 == crackdown2::detail::g_preserve_scroll_panel &&
      base && ctx.r3.u32 >= 0x00010000u && ctx.r3.u32 < 0xF0000000u) {
    rex::memory::store_and_swap<uint32_t>(base + ctx.r3.u32 + 32u,
                                          crackdown2::detail::g_preserve_scroll_top);
    rex::memory::store_and_swap<uint32_t>(base + ctx.r3.u32 + 36u,
                                          crackdown2::detail::g_preserve_focus_slot);
  }
  __imp__sub_8222AF10(ctx, base);
}

// sub_828C4448(pause_screen): Pause Menu per-frame update.
REX_HOOK_RAW(sub_828C4448) {
  uint32_t inject_btns = 0u;
  crackdown2::MouseMenu::Instance().OnPauseScreenPreUpdate(ctx, base, ctx.r3.u32, inject_btns);
  crackdown2::MouseMenu::ScopedButtonEdge edge(base, inject_btns);
  __imp__sub_828C4448(ctx, base);
  crackdown2::TickPendingCleanShutdown(ctx, base);
}

// sub_828915A0(CMap* map, bool force_snap): Tactical Map update (Pause Map & Drop Map).
REX_HOOK_RAW(sub_828915A0) {
  const uint32_t map = ctx.r3.u32;
  bool force_snap = (ctx.r4.u32 & 0xFFu) != 0u;
  crackdown2::MouseMenu::Instance().OnMapPreUpdate(ctx, base, map, force_snap);
  if (force_snap) ctx.r4.u64 = 1u;

  uint32_t pre_mode = 0u;
  float pre_x = 0.0f;
  float pre_y = 0.0f;
  if (base && map >= 0x00010000u && map < 0xF0000000u) {
    pre_mode = rex::memory::load_and_swap<uint32_t>(base + map + 4u);
    pre_x = std::bit_cast<float>(rex::memory::load_and_swap<uint32_t>(base + map + 36u));
    pre_y = std::bit_cast<float>(rex::memory::load_and_swap<uint32_t>(base + map + 40u));
  }

  __imp__sub_828915A0(ctx, base);

  crackdown2::MouseMenu::Instance().OnMapPostUpdate(ctx, base, map, pre_mode, pre_x, pre_y,
                                                    force_snap);
}

// sub_828BE0F0(drop_screen): Agency Extraction / Drop Point Map screen update.
REX_HOOK_RAW(sub_828BE0F0) {
  uint32_t inject_btns = 0u;
  crackdown2::MouseMenu::Instance().OnDropMapPreUpdate(ctx, base, ctx.r3.u32, inject_btns);
  crackdown2::MouseMenu::ScopedButtonEdge edge(base, inject_btns);
  __imp__sub_828BE0F0(ctx, base);
}

// sub_828B2218(popup_screen, controller_idx): Confirmation popup dialog button handler.
REX_HOOK_RAW(sub_828B2218) {
  uint32_t inject_btns = 0u;
  crackdown2::MouseMenu::Instance().OnPopupPreUpdate(ctx, base, ctx.r3.u32, inject_btns);
  crackdown2::MouseMenu::ScopedButtonEdge edge(base, inject_btns, ctx.r4.s32);
  __imp__sub_828B2218(ctx, base);
}

// sub_828F1C28(screen, slider_idx, slider_state): Options slider handler (Audio/HUD/Gamma).
REX_HOOK_RAW(sub_828F1C28) {
  crackdown2::MouseMenu::Instance().OnSliderPreUpdate(ctx, base, ctx.r3.u32, ctx.r4.s32,
                                                      ctx.r5.u32);
  __imp__sub_828F1C28(ctx, base);
}

// sub_828AA858(title_screen): "PRESS START" title screen update.
REX_HOOK_RAW(sub_828AA858) {
  uint32_t inject_btns = 0u;
  crackdown2::MouseMenu::Instance().OnTitleScreenPreUpdate(ctx, base, inject_btns);
  crackdown2::MouseMenu::ScopedButtonEdge edge(base, inject_btns, 0);
  __imp__sub_828AA858(ctx, base);
}

// sub_828B04F8(): Framework footer button layout refresh (sets a/b/x/y Button._visible & _y).
// Invalidate our cached Scaleform visibility flags so the next active screen update re-syncs
// cleanly (never call SetVariable re-entrantly inside layout refresh).
REX_HOOK_RAW(sub_828B04F8) {
  __imp__sub_828B04F8(ctx, base);
  crackdown2::PromptGlyphs::Instance().InvalidateNativeVisibilityCache();
}

namespace {

inline bool TraceValidGuest(uint32_t ea) {
  return ea >= 0x00010000u && ea < 0xF0000000u;
}

inline uint8_t TraceLoad8(uint8_t* base, uint32_t ea) {
  return (base && TraceValidGuest(ea)) ? *(base + ea) : 0u;
}

inline uint32_t TraceLoad32(uint8_t* base, uint32_t ea) {
  return (base && TraceValidGuest(ea)) ? rex::memory::load_and_swap<uint32_t>(base + ea) : 0u;
}

inline uint64_t TraceLoad64(uint8_t* base, uint32_t ea) {
  return (base && TraceValidGuest(ea)) ? rex::memory::load_and_swap<uint64_t>(base + ea) : 0ull;
}

void ReadGuestCStr(uint8_t* base, uint32_t ea, char* out, size_t cap) {
  if (!out || cap == 0) return;
  out[0] = '\0';
  if (!base || !TraceValidGuest(ea)) return;
  size_t n = 0;
  while (n + 1 < cap) {
    const uint8_t ch = TraceLoad8(base, ea + static_cast<uint32_t>(n));
    if (ch == 0) break;
    out[n++] = (ch >= 0x20u && ch <= 0x7Eu) ? static_cast<char>(ch) : '?';
  }
  out[n] = '\0';
}

bool StartsWith(const char* s, const char* pfx) {
  return std::strncmp(s, pfx, std::strlen(pfx)) == 0;
}

void ApplyWorldPromptNativeVis(PPCContext& ctx, uint8_t* base, uint32_t mv, int32_t bid,
                               bool kbm) {
  static constexpr const char* kBtns[5] = {
      "aButton", "bButton", "yButton", "xButton", "bckButton",
  };
  if (kbm) {
    for (const char* name : kBtns) {
      char vp[32], ap[32];
      std::snprintf(vp, sizeof(vp), "%s._visible", name);
      std::snprintf(ap, sizeof(ap), "%s._alpha", name);
      crackdown2::SetMovieBoolVar(ctx, base, mv, vp, false, 0);
      crackdown2::SetMovieNumberVar(ctx, base, mv, ap, 0.0, 0);
    }
  } else if (bid >= 0 && bid < 5) {
    char vp[32], ap[32];
    std::snprintf(vp, sizeof(vp), "%s._visible", kBtns[bid]);
    std::snprintf(ap, sizeof(ap), "%s._alpha", kBtns[bid]);
    crackdown2::SetMovieBoolVar(ctx, base, mv, vp, true, 0);
    crackdown2::SetMovieNumberVar(ctx, base, mv, ap, 100.0, 0);
  }
}

}  // namespace

// Full volatile register save/restore for diagnostic GFxMovieView::GetVariable probes.
struct TraceScopedRegs {
  PPCContext& ctx;
  PPCRegister r1, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, ctr;
  PPCRegister f0, f1, f2, f3, f4;
  PPCCRRegister cr0, cr6;
  uint64_t lr;
  explicit TraceScopedRegs(PPCContext& c)
      : ctx(c), r1(c.r1), r3(c.r3), r4(c.r4), r5(c.r5), r6(c.r6), r7(c.r7), r8(c.r8),
        r9(c.r9), r10(c.r10), r11(c.r11), r12(c.r12), ctr(c.ctr),
        f0(c.f0), f1(c.f1), f2(c.f2), f3(c.f3), f4(c.f4), cr0(c.cr0), cr6(c.cr6), lr(c.lr) {}
  ~TraceScopedRegs() {
    ctx.r1 = r1; ctx.r3 = r3; ctx.r4 = r4; ctx.r5 = r5; ctx.r6 = r6; ctx.r7 = r7;
    ctx.r8 = r8; ctx.r9 = r9; ctx.r10 = r10; ctx.r11 = r11; ctx.r12 = r12; ctx.ctr = ctr;
    ctx.f0 = f0; ctx.f1 = f1; ctx.f2 = f2; ctx.f3 = f3; ctx.f4 = f4;
    ctx.cr0 = cr0; ctx.cr6 = cr6; ctx.lr = lr;
  }
};

// Lightweight GFxMovieView::SetVariable observer (NO in-place GFxValue mutation and NO nested
// GetVariable calls) so Scaleform's heap is never touched.
// Captures real _alpha for footer & social-bar buttons and triggers a clean host SV_Normal sync.
REX_HOOK_RAW(sub_82287278) {
  if (crackdown2::g_in_host_gfx_call) {
    __imp__sub_82287278(ctx, base);
    return;
  }
  char path[128]{};
  ReadGuestCStr(base, ctx.r4.u32, path, sizeof(path));

  auto record_alpha = [&](int idx, bool is_social) {
    if (!base || !TraceValidGuest(ctx.r5.u32)) return;
    if (TraceLoad32(base, ctx.r5.u32 + 4u) == 3u) {
      const double a = std::bit_cast<double>(TraceLoad64(base, ctx.r5.u32 + 8u));
      const int ai = std::clamp(static_cast<int>(std::lround(a)), 0, 100);
      if (is_social) {
        crackdown2::g_social_btn_alpha[idx].store(ai, std::memory_order_relaxed);
        crackdown2::g_social_btn_dirty.store(true, std::memory_order_relaxed);
      } else {
        crackdown2::g_fw_btn_alpha[idx].store(ai, std::memory_order_relaxed);
        crackdown2::g_fw_btn_dirty.store(true, std::memory_order_relaxed);
      }
    }
  };

  if (std::strcmp(path, "bButton._alpha") == 0) record_alpha(0, false);
  else if (std::strcmp(path, "aButton._alpha") == 0) record_alpha(1, false);
  else if (std::strcmp(path, "xButton._alpha") == 0) record_alpha(2, false);
  else if (std::strcmp(path, "yButton._alpha") == 0) record_alpha(3, false);
  else if (std::strcmp(path, "friendsBar.group.button._alpha") == 0) record_alpha(0, true);
  else if (std::strcmp(path, "playersBar.group.button._alpha") == 0) record_alpha(1, true);
  else if (std::strcmp(path, "friendsBar.group.text.text") == 0 ||
           std::strcmp(path, "playersBar.group.text.text") == 0) {
    crackdown2::g_social_btn_dirty.store(true, std::memory_order_relaxed);
  }

  const uint32_t mv = ctx.r3.u32;
  const bool is_friends_text = (std::strcmp(path, "friendsBar.group.text.text") == 0);
  const bool is_players_text = (std::strcmp(path, "playersBar.group.text.text") == 0);
  const bool is_options_text = (std::strcmp(path, "options.group.textOptions.text") == 0);

  __imp__sub_82287278(ctx, base);

  // friendsBar / playersBar / options live on their own Scaleform movies (NOT fw_movie slot 0).
  // Hide their native orange LB/RB/BACK pill buttons directly on the guaranteed-live movie right
  // here when KB&M is active (zero stale-pointer risk).
  if ((is_friends_text || is_players_text || is_options_text) && base && mv) {
    const char* bar = is_friends_text ? "friendsBar"
                      : (is_players_text ? "playersBar" : "options");
    const bool kbm = crackdown2::PromptGlyphs::Instance().IsKbmActive();
    TraceScopedRegs reg_guard(ctx);
    crackdown2::ScopedHostGfxFlag host_guard;
    const uint32_t vtable = TraceLoad32(base, mv);
    if (vtable && TraceValidGuest(vtable + 68u)) {
      const char* child = is_options_text ? "instance5" : "button";
      char var_vis[64], var_alpha[64];
      std::snprintf(var_vis, sizeof(var_vis), "%s.group.%s._visible", bar, child);
      std::snprintf(var_alpha, sizeof(var_alpha), "%s.group.%s._alpha", bar, child);
      crackdown2::SetMovieBoolVar(ctx, base, mv, var_vis, !kbm, 2);
      crackdown2::SetMovieNumberVar(ctx, base, mv, var_alpha, kbm ? 0.0 : 100.0, 2);
    }
  }
}

// sub_828F2C10(screen, path, wstr, slot): Game's own string SetVariable wrapper.
// Captures the owning screen and movie slot for friendsBar/playersBar.
REX_HOOK_RAW(sub_828F2C10) {
  if (!crackdown2::g_in_host_gfx_call && base) {
    char path[128]{};
    ReadGuestCStr(base, ctx.r4.u32, path, sizeof(path));
    if (std::strcmp(path, "friendsBar.group.text.text") == 0 ||
        std::strcmp(path, "playersBar.group.text.text") == 0) {
      const uint32_t scr = ctx.r3.u32;
      if (TraceValidGuest(scr)) {
        crackdown2::g_social_screen_vt.store(TraceLoad32(base, scr), std::memory_order_relaxed);
        crackdown2::g_social_slot.store(ctx.r6.u32, std::memory_order_relaxed);
        crackdown2::g_social_screen.store(scr, std::memory_order_relaxed);
      }
    }
  }
  __imp__sub_828F2C10(ctx, base);
}

// sub_828F2CB8(screen, path, int_val, slot): Game's own integer SetVariable wrapper.
// Clamps native button alpha directly to 0 when KB&M is active (zero extra Scaleform allocs).
// MUST guard with ScopedHostGfxFlag so our sub_82287278 observer does NOT read the clamped 0
// back into g_fw_btn_alpha / g_social_btn_alpha and make the KB&M glyphs invisible!
REX_HOOK_RAW(sub_828F2CB8) {
  if (!crackdown2::g_in_host_gfx_call && base) {
    char path[128]{};
    ReadGuestCStr(base, ctx.r4.u32, path, sizeof(path));
    const int real_val = ctx.r5.s32;
    const bool kbm = crackdown2::PromptGlyphs::Instance().IsKbmActive();
    auto clamp_alpha = [&](int idx, bool is_social) {
      const int clamped = std::clamp(real_val, 0, 100);
      if (is_social) {
        crackdown2::g_social_btn_alpha[idx].store(clamped, std::memory_order_relaxed);
      } else {
        crackdown2::g_fw_btn_alpha[idx].store(clamped, std::memory_order_relaxed);
      }
      if (kbm) {
        ctx.r5.s64 = 0;
      }
    };
    if (std::strcmp(path, "bButton._alpha") == 0) clamp_alpha(0, false);
    else if (std::strcmp(path, "aButton._alpha") == 0) clamp_alpha(1, false);
    else if (std::strcmp(path, "xButton._alpha") == 0) clamp_alpha(2, false);
    else if (std::strcmp(path, "yButton._alpha") == 0) clamp_alpha(3, false);
    else if (std::strcmp(path, "friendsBar.group.button._alpha") == 0) clamp_alpha(0, true);
    else if (std::strcmp(path, "playersBar.group.button._alpha") == 0) clamp_alpha(1, true);
    crackdown2::ScopedHostGfxFlag host_guard;
    __imp__sub_828F2CB8(ctx, base);
    return;
  }
  __imp__sub_828F2CB8(ctx, base);
}

// sub_828F2D68(screen, path, bool_val, slot): Game's own boolean SetVariable wrapper.
// Forces native button _visible=false when KB&M is active (zero extra Scaleform allocs).
REX_HOOK_RAW(sub_828F2D68) {
  if (!crackdown2::g_in_host_gfx_call && base &&
      crackdown2::PromptGlyphs::Instance().IsKbmActive()) {
    char path[128]{};
    ReadGuestCStr(base, ctx.r4.u32, path, sizeof(path));
    if (std::strcmp(path, "bButton._visible") == 0 ||
        std::strcmp(path, "aButton._visible") == 0 ||
        std::strcmp(path, "xButton._visible") == 0 ||
        std::strcmp(path, "yButton._visible") == 0 ||
        std::strcmp(path, "friendsBar.group.button._visible") == 0 ||
        std::strcmp(path, "playersBar.group.button._visible") == 0) {
      ctx.r5.s64 = 0;
    }
    crackdown2::ScopedHostGfxFlag host_guard;
    __imp__sub_828F2D68(ctx, base);
    return;
  }
  __imp__sub_828F2D68(ctx, base);
}

// CHudMovie::Render (sub_822EF5F0(inner)): called from CScreen::Render (sub_828F21C0)
// for every visible movie slot (screen+24/25/27 != 0, holder+16 != 0, inner+272 != 0).
// Record actual render timestamps for the tracked OPTIONS and social bar movies so their
// KB&M overlays hide immediately whenever Crackdown 2 stops drawing them (Credits / submenus).
REX_HOOK_RAW(sub_822EF5F0) {
  uint32_t mv = 0u;
  if (base && ctx.r3.u32 && TraceLoad8(base, ctx.r3.u32 + 272u) != 0u) {
    mv = TraceLoad32(base, ctx.r3.u32 + 264u);
    if (mv != 0u) {
      const int64_t now_ms = crackdown2::NowMs();
      if (mv == crackdown2::g_tracked_opt_mv.load(std::memory_order_relaxed)) {
        crackdown2::g_opt_last_draw_ms.store(now_ms, std::memory_order_relaxed);
      }
      if (mv == crackdown2::g_tracked_social_mv.load(std::memory_order_relaxed)) {
        crackdown2::g_social_last_draw_ms.store(now_ms, std::memory_order_relaxed);
      }
      if (mv == crackdown2::g_kttc_mv.load(std::memory_order_relaxed)) {
        const bool kbm =
            crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
        const int32_t page = crackdown2::g_kttc_page.load(std::memory_order_relaxed);
        const int32_t hidden = crackdown2::g_kttc_hidden.load(std::memory_order_relaxed);
        const uint32_t vtable = TraceLoad32(base, mv);
        const bool can_query = (vtable != 0u && TraceValidGuest(vtable + 64u) &&
                                TraceValidGuest(vtable + 68u));
        if (kbm && can_query) {
          TraceScopedRegs reg_guard(ctx);
          crackdown2::ScopedHostGfxFlag host_guard;

          // Query visibility, alpha, and transforms BEFORE hiding the native buttons so
          // Scaleform always returns live animated positions. (Do NOT read ctx.r3.u32 + 320:
          // CHudMovie is only 276 bytes.)
          double root_alpha = 100.0, main_alpha = 100.0, dummy_num = 0.0;
          bool root_vis = true, main_vis = true, dummy_b = false;
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root._visible", dummy_num, root_vis);
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root._alpha", root_alpha, dummy_b);
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg._visible", dummy_num, main_vis);
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg._alpha", main_alpha, dummy_b);

          const float alpha = std::clamp(
              static_cast<float>((root_alpha / 100.0) * (main_alpha / 100.0)), 0.0f, 1.0f);

          double main_x = 962.45, main_y = 407.95, main_xs = 100.0, main_ys = 100.0;
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg._x", main_x, dummy_b);
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg._y", main_y, dummy_b);
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg._xscale", main_xs, dummy_b);
          crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg._yscale", main_ys, dummy_b);
          const double sx_m = main_xs / 100.0;
          const double sy_m = main_ys / 100.0;
          const double vp_x =
              static_cast<double>(crackdown2::g_kttc_vp_x.load(std::memory_order_relaxed));
          const double vp_y =
              static_cast<double>(crackdown2::g_kttc_vp_y.load(std::memory_order_relaxed));

          double bck_x = 210.85, bck_y = 161.20, bck_xs = 100.0, bck_ys = 100.0;
          const bool have_bck =
              crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.bckButton._x", bck_x,
                                         dummy_b) &&
              crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.bckButton._y", bck_y,
                                         dummy_b);
          double btn_x = 17.0, btn_y = 0.0;
          if (have_bck) {
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.bckButton._xscale", bck_xs,
                                       dummy_b);
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.bckButton._yscale", bck_ys,
                                       dummy_b);
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.bckButton.button._x", btn_x,
                                       dummy_b);
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.bckButton.button._y", btn_y,
                                       dummy_b);
            // Track Title._y (always bckButton._y + 0.55 across frames 1..20) because modifying
            // _visible/_alpha on a tweened clip in Scaleform can freeze its timeline _y.
            double title_y = 0.0;
            if (crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.Title._y", title_y,
                                           dummy_b)) {
              bck_y = title_y - 0.55;
            }
          }

          double y_x = 0.0, y_y = 0.0;
          const bool have_y =
              page >= 0 && hidden != 1 &&
              crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.yButton._x", y_x,
                                         dummy_b) &&
              crackdown2::TryGetMovieVar(ctx, base, mv, "_root.main_bg.yButton._y", y_y, dummy_b);

          // Hide native orange Back (<) child sprite (so bckButton's timeline tween keeps running)
          // and Y button before Scaleform draws this frame.
          crackdown2::SetMovieBoolVar(ctx, base, mv, "_root.main_bg.bckButton.button._visible",
                                      false, 0);
          crackdown2::SetMovieNumberVar(ctx, base, mv, "_root.main_bg.bckButton.button._alpha",
                                        0.0, 0);
          crackdown2::SetMovieBoolVar(ctx, base, mv, "_root.main_bg.yButton._visible", false, 0);
          crackdown2::SetMovieNumberVar(ctx, base, mv, "_root.main_bg.yButton._alpha", 0.0, 0);
          crackdown2::g_kttc_bck_hidden.store(true, std::memory_order_relaxed);
          crackdown2::g_kttc_y_hidden.store(true, std::memory_order_relaxed);

          crackdown2::PromptGlyphSubmit subs[2]{};
          size_t count = 0u;
          if (root_vis && main_vis && alpha > 0.01f) {
            if (have_bck) {
              const auto bind =
                  crackdown2::KbmInput::Instance().GetBinding(crackdown2::KbmAction::kMapHeli);
              crackdown2::PromptGlyphSubmit g{};
              g.filename = crackdown2::PromptGlyphs::FilenameForBinding(bind);
              g.stage_x = static_cast<float>(
                  vp_x + main_x + (bck_x + btn_x * (bck_xs / 100.0)) * sx_m);
              g.stage_y = static_cast<float>(
                  vp_y + main_y + (bck_y + btn_y * (bck_ys / 100.0)) * sy_m);
              g.stage_size = 30.0f;
              g.tint_rgba = crackdown2::PromptGlyphs::TintForMenuXboxButton(0x0020u /*kBtnBack*/);
              g.alpha = alpha;
              subs[count++] = g;
            }
            if (have_y) {
              const auto bind = crackdown2::KbmInput::Instance().GetBinding(
                  crackdown2::KbmAction::kInteractVehicle);
              crackdown2::PromptGlyphSubmit g{};
              g.filename = crackdown2::PromptGlyphs::FilenameForBinding(bind);
              g.stage_x = static_cast<float>(vp_x + main_x + y_x * sx_m);
              g.stage_y = static_cast<float>(vp_y + main_y + y_y * sy_m);
              g.stage_size = 26.0f;
              g.tint_rgba = crackdown2::PromptGlyphs::TintForMenuXboxButton(crackdown2::kBtnY);
              g.alpha = alpha;
              subs[count++] = g;
            }
          }
          static bool s_kttc_probe_logged = false;
          if (!s_kttc_probe_logged && count > 0u) {
            s_kttc_probe_logged = true;
            REXLOG_INFO(
                "PromptGlyphs: KTTC mv={:08X} page={} hidden={} root=({}, {:.1f}) main=({}, {:.1f}) "
                "main_xy=({:.1f},{:.1f}) bck={} y={} alpha={:.2f} count={}",
                mv, page, hidden, root_vis ? 1 : 0, root_alpha, main_vis ? 1 : 0, main_alpha,
                main_x, main_y, have_bck ? 1 : 0, have_y ? 1 : 0, alpha, count);
          }
          if (count > 0u) {
            crackdown2::PromptGlyphs::Instance().SubmitGroup(crackdown2::PromptGlyphs::kGroupKttc,
                                                             subs, count, 45);
          } else {
            crackdown2::PromptGlyphs::Instance().ClearGroup(crackdown2::PromptGlyphs::kGroupKttc);
          }
        } else {
          if (!kbm && can_query) {
            const bool restore_bck =
                crackdown2::g_kttc_bck_hidden.exchange(false, std::memory_order_relaxed);
            const bool restore_y =
                (page >= 0 && hidden != 1) &&
                crackdown2::g_kttc_y_hidden.exchange(false, std::memory_order_relaxed);
            if (restore_bck || restore_y) {
              TraceScopedRegs reg_guard(ctx);
              crackdown2::ScopedHostGfxFlag host_guard;
              if (restore_bck) {
                crackdown2::SetMovieBoolVar(
                    ctx, base, mv, "_root.main_bg.bckButton.button._visible", true, 0);
                crackdown2::SetMovieNumberVar(
                    ctx, base, mv, "_root.main_bg.bckButton.button._alpha", 100.0, 0);
              }
              if (restore_y) {
                crackdown2::SetMovieBoolVar(ctx, base, mv, "_root.main_bg.yButton._visible", true,
                                            0);
                crackdown2::SetMovieNumberVar(ctx, base, mv, "_root.main_bg.yButton._alpha", 100.0,
                                              0);
              }
            }
          }
          crackdown2::PromptGlyphs::Instance().ClearGroup(crackdown2::PromptGlyphs::kGroupKttc);
        }
      }
      if (mv == crackdown2::g_ctrl_box_mv.load(std::memory_order_relaxed)) {
        crackdown2::g_ctrl_box_last_render_ms.store(now_ms, std::memory_order_relaxed);
        const bool kbm =
            crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
        if (kbm) {
          // Use the context latched when this box was populated so exiting a car
          // does NOT swap icons on the fading vehicle box to on-foot bindings.
          const auto gctx =
              static_cast<crackdown2::GameplayContext>(crackdown2::g_ctrl_box_ctx.load(std::memory_order_relaxed));
          double root_alpha = 100.0;
          bool root_vis = true, dummy_b = false;
          const uint32_t vtable = TraceLoad32(base, mv);
          const bool can_query = (vtable != 0u && TraceValidGuest(vtable + 68u));
          if (can_query) {
            TraceScopedRegs reg_guard(ctx);
            crackdown2::ScopedHostGfxFlag host_guard;
            double dummy_num = 0.0;
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root._visible", dummy_num, root_vis);
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root._alpha", root_alpha, dummy_b);
          }
          constexpr size_t kMaxControlsBoxSubmits = crackdown2::kMaxControlsBoxRows * 4u;
          crackdown2::PromptGlyphSubmit subs[kMaxControlsBoxSubmits]{};
          size_t count = 0u;
          if (root_vis && root_alpha > 1.0) {
            for (size_t i = 0; i < crackdown2::kMaxControlsBoxRows; ++i) {
              if (count >= kMaxControlsBoxSubmits) break;
              const auto& row = crackdown2::g_ctrl_box_rows[i];
              const int32_t frm = row.frame.load(std::memory_order_relaxed);
              if (frm <= 0 || !row.has_pos.load(std::memory_order_relaxed)) continue;
              double row_alpha = 100.0;
              bool row_vis = true;
              if (can_query) {
                TraceScopedRegs reg_guard(ctx);
                crackdown2::ScopedHostGfxFlag host_guard;
                char rp[48];
                double dummy_num = 0.0;
                std::snprintf(rp, sizeof(rp), "_root.controls%zu._visible", i + 1u);
                crackdown2::TryGetMovieVar(ctx, base, mv, rp, dummy_num, row_vis);
                std::snprintf(rp, sizeof(rp), "_root.controls%zu._alpha", i + 1u);
                crackdown2::TryGetMovieVar(ctx, base, mv, rp, row_alpha, dummy_b);
              }
              const float alpha = std::clamp(
                  static_cast<float>((root_alpha / 100.0) * (row_alpha / 100.0)), 0.0f, 1.0f);
              if (!row_vis || alpha <= 0.01f) continue;

              const float base_x =
                  static_cast<float>(crackdown2::g_ctrl_box_vp_x.load(std::memory_order_relaxed)) +
                  row.stage_x.load(std::memory_order_relaxed);
              const float base_y =
                  static_cast<float>(crackdown2::g_ctrl_box_vp_y.load(std::memory_order_relaxed)) +
                  row.stage_y.load(std::memory_order_relaxed);

              if (frm == 1) {  // RS (Sub-Target / Camera Look)
                crackdown2::PromptGlyphSubmit g{};
                g.filename = "mouse.png";
                g.stage_x = base_x;
                g.stage_y = base_y;
                g.stage_size = 30.0f;
                g.tint_rgba = crackdown2::PromptGlyphs::TintForMenuXboxButton(0u);
                g.alpha = alpha;
                subs[count++] = g;
                continue;
              }
              if (frm == 2) {  // LS (Move Agent / Steer): compact WASD inverted-T cluster
                if (count + 4u <= kMaxControlsBoxSubmits) {
                  static constexpr crackdown2::KbmAction kMoveActs[4] = {
                      crackdown2::KbmAction::kMoveForward,
                      crackdown2::KbmAction::kMoveLeft,
                      crackdown2::KbmAction::kMoveBack,
                      crackdown2::KbmAction::kMoveRight,
                  };
                  static constexpr float kDx[4] = {0.0f, -11.5f, 0.0f, 11.5f};
                  static constexpr float kDy[4] = {-5.2f, 5.2f, 5.2f, 5.2f};
                  const uint32_t tint = crackdown2::PromptGlyphs::TintForMenuXboxButton(0u);
                  for (size_t k = 0; k < 4u; ++k) {
                    const auto bind = crackdown2::KbmInput::Instance().GetBinding(kMoveActs[k]);
                    crackdown2::PromptGlyphSubmit g{};
                    g.filename = crackdown2::PromptGlyphs::FilenameForBinding(bind);
                    g.stage_x = base_x + kDx[k];
                    g.stage_y = base_y + kDy[k];
                    g.stage_size = 14.5f;
                    g.tint_rgba = tint;
                    g.alpha = alpha;
                    subs[count++] = g;
                  }
                }
                continue;
              }
              if (frm == 11 || frm == 12 || frm == 13) {  // D-Pad Right / Left / 4-way
                crackdown2::PromptGlyphSubmit g{};
                g.filename = (frm == 11) ? "keyboard_arrow_right.png"
                                         : (frm == 12 ? "keyboard_arrow_left.png"
                                                      : "keyboard_arrows_horizontal.png");
                g.stage_x = base_x;
                g.stage_y = base_y;
                g.stage_size = 28.0f;
                g.tint_rgba = crackdown2::PromptGlyphs::TintForMenuXboxButton(0u);
                g.alpha = alpha;
                subs[count++] = g;
                continue;
              }

              uint16_t mask = 0u;
              crackdown2::KbmAction act = crackdown2::KbmAction::kCount;
              if (frm == 3) {  // A
                mask = crackdown2::kBtnA;
                act = crackdown2::KbmAction::kJump;
              } else if (frm == 4) {  // RT
                mask = 0x0100u;  // soft orange tint (matches LT/RT/LB/RB)
                act = (gctx == crackdown2::GameplayContext::kGroundVehicle)
                          ? crackdown2::KbmAction::kMoveForward
                          : crackdown2::KbmAction::kFire;
              } else if (frm == 5) {  // LB (Fire Weapon on Ground Veh/Turret / Reload on Foot / Descend in Heli)
                mask = 0x0100u;  // soft orange tint
                act = (gctx == crackdown2::GameplayContext::kGroundVehicle ||
                       gctx == crackdown2::GameplayContext::kTurret)
                          ? crackdown2::KbmAction::kFire
                          : (gctx == crackdown2::GameplayContext::kHelicopter
                                 ? crackdown2::KbmAction::kCrouch
                                 : crackdown2::KbmAction::kReload);
              } else if (frm == 6) {  // LT
                mask = 0x0100u;  // soft orange tint
                act = (gctx == crackdown2::GameplayContext::kGroundVehicle)
                          ? crackdown2::KbmAction::kMoveBack
                          : crackdown2::KbmAction::kAimLockOn;
              } else if (frm == 7) {  // X (Swap Weapon / Deploy Vehicle Mine)
                mask = crackdown2::kBtnX;
                act = crackdown2::KbmAction::kSwapWeapon;
              } else if (frm == 8) {  // B (Stick/Jump on ATV & Buggy, Hydraulics on SUV, Horn/Siren on Car/Tank)
                mask = crackdown2::kBtnB;
                act = (gctx == crackdown2::GameplayContext::kGroundVehicle)
                          ? crackdown2::KbmAction::kAimLockOn
                          : crackdown2::KbmAction::kMeleePickup;
              } else if (frm == 9) {  // RB (Throw / Detonate Charge / Next Track / Heli Ascend)
                mask = 0x0200u;  // soft orange tint
                act = (gctx == crackdown2::GameplayContext::kHelicopter)
                          ? crackdown2::KbmAction::kJump
                          : crackdown2::KbmAction::kGrenade;
              } else if (frm == 10) {  // Y
                mask = crackdown2::kBtnY;
                act = crackdown2::KbmAction::kInteractVehicle;
              } else {
                continue;
              }
              const auto bind = crackdown2::KbmInput::Instance().GetBinding(act);
              const char* fn = crackdown2::PromptGlyphs::FilenameForBinding(bind);
              float sz = row.stage_size.load(std::memory_order_relaxed);
              if (fn && std::strcmp(fn, "keyboard_space.png") == 0) {
                sz = 38.0f;
              }
              crackdown2::PromptGlyphSubmit g{};
              g.filename = fn;
              g.stage_x = base_x;
              g.stage_y = base_y;
              g.stage_size = sz;
              g.tint_rgba = crackdown2::PromptGlyphs::TintForMenuXboxButton(mask);
              g.alpha = alpha;
              subs[count++] = g;
            }
          }
          if (count > 0u) {
            crackdown2::PromptGlyphs::Instance().SubmitGroup(
                crackdown2::PromptGlyphs::kGroupControlsBox, subs, count, 45);
          } else {
            crackdown2::PromptGlyphs::Instance().ClearGroup(
                crackdown2::PromptGlyphs::kGroupControlsBox);
          }
        } else {
          crackdown2::PromptGlyphs::Instance().ClearGroup(
              crackdown2::PromptGlyphs::kGroupControlsBox);
        }
      }
      bool hit_world_prompt = false;
      for (auto& slot : crackdown2::g_world_prompts) {
        if (slot.mv.load(std::memory_order_relaxed) == mv &&
            slot.btn_id.load(std::memory_order_relaxed) >= 0) {
          float slot_alpha = 1.0f;
          const uint32_t vtable = TraceLoad32(base, mv);
          if (vtable != 0u && TraceValidGuest(vtable + 68u)) {
            TraceScopedRegs reg_guard(ctx);
            crackdown2::ScopedHostGfxFlag host_guard;
            double ra = 100.0, dummy_num = 0.0;
            bool rv = true, dummy_b = false;
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root._visible", dummy_num, rv);
            crackdown2::TryGetMovieVar(ctx, base, mv, "_root._alpha", ra, dummy_b);
            slot_alpha = rv ? std::clamp(static_cast<float>(ra / 100.0), 0.0f, 1.0f) : 0.0f;
          }
          slot.last_alpha.store(slot_alpha, std::memory_order_relaxed);
          slot.last_render_ms.store(now_ms, std::memory_order_relaxed);
          hit_world_prompt = true;
        }
      }
      if (hit_world_prompt) {
        const bool kbm =
            crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
        if (kbm) {
          crackdown2::PromptGlyphSubmit subs[crackdown2::kMaxWorldPrompts]{};
          size_t count = 0u;
          for (const auto& slot : crackdown2::g_world_prompts) {
            const int32_t bid = slot.btn_id.load(std::memory_order_relaxed);
            const int64_t lrm = slot.last_render_ms.load(std::memory_order_relaxed);
            const float sa = slot.last_alpha.load(std::memory_order_relaxed);
            if (bid < 0 || bid > 4 || lrm <= 0 || (now_ms - lrm) > 45 || sa <= 0.01f) continue;
            const int32_t vx = slot.vp_x.load(std::memory_order_relaxed);
            const int32_t vy = slot.vp_y.load(std::memory_order_relaxed);
            const int32_t vw = slot.vp_w.load(std::memory_order_relaxed);
            const int32_t vh = slot.vp_h.load(std::memory_order_relaxed);
            if (vw <= 0 || vh <= 0) continue;
            const float cx = static_cast<float>(vx) + 26.50f;
            const float cy = static_cast<float>(vy) + 25.00f;
            if (cx < -32.0f || cx > 1312.0f || cy < -32.0f || cy > 752.0f) continue;
            uint16_t mask = crackdown2::kBtnA;
            crackdown2::KbmAction act = crackdown2::KbmAction::kJump;
            if (bid == 1) {
              mask = crackdown2::kBtnB;
              act = crackdown2::KbmAction::kMeleePickup;
            } else if (bid == 2) {
              mask = crackdown2::kBtnY;
              act = crackdown2::KbmAction::kInteractVehicle;
            } else if (bid == 3) {
              mask = crackdown2::kBtnX;
              act = crackdown2::KbmAction::kSwapWeapon;
            } else if (bid == 4) {
              mask = 0x0020u /*kBtnBack*/;
              act = crackdown2::KbmAction::kMapHeli;
            }
            const auto bind = crackdown2::KbmInput::Instance().GetBinding(act);
            crackdown2::PromptGlyphSubmit g{};
            g.filename = crackdown2::PromptGlyphs::FilenameForBinding(bind);
            g.stage_x = cx;
            g.stage_y = cy;
            g.stage_size = 30.0f;
            g.tint_rgba = crackdown2::PromptGlyphs::TintForMenuXboxButton(mask);
            g.alpha = sa;
            subs[count++] = g;
          }
          if (count > 0u) {
            crackdown2::PromptGlyphs::Instance().SubmitGroup(
                crackdown2::PromptGlyphs::kGroupWorldPrompts, subs, count, 45);
          } else {
            crackdown2::PromptGlyphs::Instance().ClearGroup(
                crackdown2::PromptGlyphs::kGroupWorldPrompts);
          }
        } else {
          crackdown2::PromptGlyphs::Instance().ClearGroup(
              crackdown2::PromptGlyphs::kGroupWorldPrompts);
        }
      }
    }
  }
  __imp__sub_822EF5F0(ctx, base);
  // Draw TAB directly into the guest RT right after OPTIONS renders so the white Agent
  // save icon (drawn later in the frame) naturally overlaps on top of TAB.
  if (mv != 0u && mv == crackdown2::g_tracked_opt_mv.load(std::memory_order_relaxed) &&
      crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen()) {
    crackdown2::renderer::NativeD3DDevice::Instance().DrawPromptGroupInScene(
        crackdown2::PromptGlyphs::kGroupOptionsBar);
  }
}

// CHudMovie::Invoke (sub_828D24C8): track floating world interaction prompts Setup(text, btn_id)
// where 0=A, 1=B, 2=Y, 3=X, 4=BACK, and context-sensitive control hint boxes (_root.controls<i>.icon),
// hiding native Xbox button icons in KB&M mode.
REX_HOOK_RAW(sub_828D24C8) {
  bool is_setup2 = false;
  int32_t btn_id = -1;
  int32_t ctrl_row_idx = -1;
  int32_t ctrl_icon_frame = 0;
  bool is_update_controls = false;
  uint32_t hud_obj = 0u;
  uint32_t mv = 0u;
  if (base) {
    char method[96]{};
    ReadGuestCStr(base, ctx.r4.u32, method, sizeof(method));
    hud_obj = ctx.r3.u32;
    mv = TraceLoad32(base, hud_obj + 264u);
    const uint32_t argc = ctx.r7.u32;
    if (std::strcmp(method, "Setup") == 0 && argc >= 2u) {
      const uint32_t a1_ea = ctx.r6.u32 + 16u;
      if (TraceLoad32(base, a1_ea + 4u) == 3u) {
        const double dv = std::bit_cast<double>(crackdown2::Load64(base, a1_ea + 8u));
        if (std::isfinite(dv)) {
          const int32_t iv = static_cast<int32_t>(std::lround(dv));
          if (iv >= 0 && iv <= 4) {
            is_setup2 = true;
            btn_id = iv;
          }
        }
      }
    } else if (std::strcmp(method, "UpdateControls") == 0) {
      is_update_controls = true;
    } else if (StartsWith(method, "_root.controls") && argc >= 1u) {
      const char digit = method[14];
      if (digit >= '1' && digit <= '8' &&
          std::strcmp(method + 15, ".icon.gotoAndStop") == 0) {
        const uint32_t a0_ea = ctx.r6.u32;
        if (TraceLoad32(base, a0_ea + 4u) == 3u) {
          const double dv = std::bit_cast<double>(crackdown2::Load64(base, a0_ea + 8u));
          if (std::isfinite(dv)) {
            ctrl_row_idx = static_cast<int32_t>(digit - '1');
            ctrl_icon_frame = static_cast<int32_t>(std::lround(dv));
          }
        }
      }
    }
  }
  __imp__sub_828D24C8(ctx, base);

  if (ctrl_row_idx >= 0 && base && mv && hud_obj) {
    const uint32_t prev_mv =
        crackdown2::g_ctrl_box_mv.exchange(mv, std::memory_order_relaxed);
    if (prev_mv != mv) {
      for (auto& r : crackdown2::g_ctrl_box_rows) {
        r.frame.store(0, std::memory_order_relaxed);
        r.has_pos.store(false, std::memory_order_relaxed);
      }
    }
    crackdown2::g_ctrl_box_obj.store(hud_obj, std::memory_order_relaxed);
    crackdown2::g_ctrl_box_rows[ctrl_row_idx].frame.store(ctrl_icon_frame,
                                                          std::memory_order_relaxed);
    const auto live_ctx = crackdown2::KbmInput::Instance().GetGameplayContext();
    crackdown2::g_ctrl_box_ctx.store(static_cast<uint8_t>(live_ctx),
                                     std::memory_order_relaxed);
    const bool kbm = crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
    const uint32_t vtable = TraceLoad32(base, mv);
    if (kbm && vtable && TraceValidGuest(vtable + 68u)) {
      TraceScopedRegs reg_guard(ctx);
      crackdown2::ScopedHostGfxFlag host_guard;
      char vp[48], ap[48];
      std::snprintf(vp, sizeof(vp), "_root.controls%d.icon._visible", ctrl_row_idx + 1);
      std::snprintf(ap, sizeof(ap), "_root.controls%d.icon._alpha", ctrl_row_idx + 1);
      crackdown2::SetMovieBoolVar(ctx, base, mv, vp, false, 0);
      crackdown2::SetMovieNumberVar(ctx, base, mv, ap, 0.0, 0);
    }
  }

  if (is_update_controls && base && mv &&
      mv == crackdown2::g_ctrl_box_mv.load(std::memory_order_relaxed)) {
    const bool kbm = crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
    const uint32_t vtable = TraceLoad32(base, mv);
    if (vtable && TraceValidGuest(vtable + 68u)) {
      TraceScopedRegs reg_guard(ctx);
      crackdown2::ScopedHostGfxFlag host_guard;
      static std::atomic<int> s_box_logs{0};
      const bool log_probe = (s_box_logs.fetch_add(1, std::memory_order_relaxed) < 2);
      const auto live_ctx = crackdown2::KbmInput::Instance().GetGameplayContext();
      for (size_t i = 0; i < crackdown2::kMaxControlsBoxRows; ++i) {
        auto& row = crackdown2::g_ctrl_box_rows[i];
        const int32_t frm = row.frame.load(std::memory_order_relaxed);
        if (frm <= 0) continue;
        char rp[64];
        double rx = 0.0, ry = 0.0, ix = 0.0, iy = 0.0, iw = 28.0, ih = 28.0, ra = 100.0;
        bool bv = false, rvis = true;
        std::snprintf(rp, sizeof(rp), "_root.controls%zu._visible", i + 1u);
        const bool have_r = crackdown2::TryGetMovieVar(ctx, base, mv, rp, ra, rvis);
        if (!have_r || !rvis) {
          row.has_pos.store(false, std::memory_order_relaxed);
          continue;
        }
        std::snprintf(rp, sizeof(rp), "_root.controls%zu._x", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, rx, bv);
        std::snprintf(rp, sizeof(rp), "_root.controls%zu._y", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, ry, bv);
        std::snprintf(rp, sizeof(rp), "_root.controls%zu._alpha", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, ra, bv);
        std::snprintf(rp, sizeof(rp), "_root.controls%zu.icon._x", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, ix, bv);
        std::snprintf(rp, sizeof(rp), "_root.controls%zu.icon._y", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, iy, bv);
        std::snprintf(rp, sizeof(rp), "_root.controls%zu.icon._width", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, iw, bv);
        std::snprintf(rp, sizeof(rp), "_root.controls%zu.icon._height", i + 1u);
        crackdown2::TryGetMovieVar(ctx, base, mv, rp, ih, bv);
        // Verified from crackdown2_317.log: _root.controls<i>.icon is TOP-LEFT anchored
        // (row 3..5: i=(9.6, 0.1) sz=28.0x27.8; row 1..2 LT/RT: i=(9.6, 3.7) sz=39.2x20.0).
        // Align all PC keycaps into one clean vertical column centered on the A/Y/B circle center.
        row.stage_x.store(static_cast<float>(rx + ix + 14.0), std::memory_order_relaxed);
        row.stage_y.store(static_cast<float>(ry + iy + ih * 0.5), std::memory_order_relaxed);
        row.stage_size.store(28.0f, std::memory_order_relaxed);
        row.has_pos.store(ra > 1.0, std::memory_order_relaxed);
        (void)log_probe;
        char vp[48], ap[48];
        std::snprintf(vp, sizeof(vp), "_root.controls%zu.icon._visible", i + 1u);
        std::snprintf(ap, sizeof(ap), "_root.controls%zu.icon._alpha", i + 1u);
        crackdown2::SetMovieBoolVar(ctx, base, mv, vp, !kbm, 0);
        crackdown2::SetMovieNumberVar(ctx, base, mv, ap, kbm ? 0.0 : 100.0, 0);
      }
      crackdown2::g_ctrl_box_ctx.store(static_cast<uint8_t>(live_ctx),
                                       std::memory_order_relaxed);
    }
  }

  if (is_setup2 && base && mv && hud_obj) {
    // Register or update the pooled world prompt slot.
    crackdown2::WorldPromptSlot* target = nullptr;
    for (auto& slot : crackdown2::g_world_prompts) {
      if (slot.obj.load(std::memory_order_relaxed) == hud_obj ||
          slot.mv.load(std::memory_order_relaxed) == mv) {
        target = &slot;
        break;
      }
    }
    if (!target) {
      for (auto& slot : crackdown2::g_world_prompts) {
        if (slot.obj.load(std::memory_order_relaxed) == 0u) {
          target = &slot;
          break;
        }
      }
    }
    if (!target) {
      // Reuse the stalest slot if pool is full.
      int64_t oldest = INT64_MAX;
      for (auto& slot : crackdown2::g_world_prompts) {
        const int64_t t = slot.last_render_ms.load(std::memory_order_relaxed);
        if (t < oldest) {
          oldest = t;
          target = &slot;
        }
      }
    }
    const bool kbm = crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
    if (target) {
      target->obj.store(hud_obj, std::memory_order_relaxed);
      target->mv.store(mv, std::memory_order_relaxed);
      target->btn_id.store(btn_id, std::memory_order_relaxed);
      target->kbm_hidden.store(kbm, std::memory_order_relaxed);
    }
    const uint32_t vtable = TraceLoad32(base, mv);
    if (vtable && TraceValidGuest(vtable + 68u)) {
      TraceScopedRegs reg_guard(ctx);
      crackdown2::ScopedHostGfxFlag host_guard;
      ApplyWorldPromptNativeVis(ctx, base, mv, btn_id, kbm);
    }
  }
}

// CHudMovie::SetViewport (sub_828D2440): track live rect=(x, y, w, h) for floating world prompts
// and re-sync native button visibility if KB&M/controller mode changed while a prompt is on screen.
REX_HOOK_RAW(sub_828D2440) {
  if (base && ctx.r3.u32) {
    const uint32_t obj = ctx.r3.u32;
    const uint32_t mv = TraceLoad32(base, obj + 264u);
    const int32_t vx = ctx.r4.s32;
    const int32_t vy = ctx.r5.s32;
    const int32_t vw = ctx.r6.s32;
    const int32_t vh = ctx.r7.s32;
    if (obj == crackdown2::g_ctrl_box_obj.load(std::memory_order_relaxed)) {
      crackdown2::g_ctrl_box_vp_x.store(vx, std::memory_order_relaxed);
      crackdown2::g_ctrl_box_vp_y.store(vy, std::memory_order_relaxed);
      crackdown2::g_ctrl_box_vp_w.store(vw, std::memory_order_relaxed);
      crackdown2::g_ctrl_box_vp_h.store(vh, std::memory_order_relaxed);
    }
    if (obj == crackdown2::g_kttc_obj.load(std::memory_order_relaxed)) {
      crackdown2::g_kttc_vp_x.store(vx, std::memory_order_relaxed);
      crackdown2::g_kttc_vp_y.store(vy, std::memory_order_relaxed);
    }
    for (auto& slot : crackdown2::g_world_prompts) {
      if (slot.obj.load(std::memory_order_relaxed) == obj) {
        slot.mv.store(mv, std::memory_order_relaxed);
        slot.vp_x.store(vx, std::memory_order_relaxed);
        slot.vp_y.store(vy, std::memory_order_relaxed);
        slot.vp_w.store(vw, std::memory_order_relaxed);
        slot.vp_h.store(vh, std::memory_order_relaxed);
        const bool kbm =
            crackdown2::PromptGlyphs::Instance().IsKbmActive() && !rexglue_guide::IsOpen();
        const int32_t bid = slot.btn_id.load(std::memory_order_relaxed);
        if (slot.kbm_hidden.exchange(kbm, std::memory_order_relaxed) != kbm && mv && bid >= 0 &&
            bid <= 4) {
          const uint32_t vtable = TraceLoad32(base, mv);
          if (vtable && TraceValidGuest(vtable + 68u)) {
            TraceScopedRegs reg_guard(ctx);
            crackdown2::ScopedHostGfxFlag host_guard;
            ApplyWorldPromptNativeVis(ctx, base, mv, bid, kbm);
          }
        }
        break;
      }
    }
  }
  __imp__sub_828D2440(ctx, base);
}
