// crackdown2 - Keys to the City (KTTC) menu enhancements
//
// Adds a live "TIME OF DAY: HH:MM" option directly underneath "FREEZE TIME-OF-DAY"
// (hash 0x94307E0D) on Page 0 of the in-game Keys to the City HUD overlay (host/SP only,
// leaving "FREEZE TIME-OF-DAY" intact).
//
// Pressing D-Pad Right on the row advances the in-game cTimeOfDay clock ([0x83801030]+632,
// normalized phase in [0.0, 1.0) where 1 hour = 1/24) to the top of the next whole hour
// via cTimeOfDay::SetPhase (sub_82774DF0), which immediately updates sky/lighting/sun/moon,
// fires day/night transition events (90/91), and replicates to co-op clients when host.

#include "generated/default/crackdown2_init.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <rex/memory/endian.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>

namespace {

constexpr uint32_t kKttcItemsAddr = 0x837C34F0u;   // KttcItem[21][37], 280 bytes each
constexpr uint32_t kKttcCountsAddr = 0x83801788u;  // int32_t counts[21]
constexpr uint32_t kKttcItemStride = 280u;
constexpr int32_t kKttcMaxItemsPerPage = 37;
constexpr uint32_t kKttcFreezeTodHash = 0x94307E0Du;  // "FREEZE TIME-OF-DAY"
constexpr uint32_t kKttcTimeOfDayHash = 0x544F4431u;  // Custom magic hash "TOD1"

constexpr uint32_t kTimeOfDayMgrPtrAddr = 0x83801030u;
constexpr uint32_t kTimeOfDayNetFlagPtrAddr = 0x838012C8u;

inline bool ValidGuestAddr(uint32_t ea) {
  return ea >= 0x00010000u && ea < 0xF0000000u;
}

inline uint32_t Load32(uint8_t* base, uint32_t ea) {
  return rex::memory::load_and_swap<uint32_t>(base + ea);
}

inline void Store32(uint8_t* base, uint32_t ea, uint32_t val) {
  rex::memory::store_and_swap<uint32_t>(base + ea, val);
}

inline void Store16(uint8_t* base, uint32_t ea, uint16_t val) {
  rex::memory::store_and_swap<uint16_t>(base + ea, val);
}

inline void Store8(uint8_t* base, uint32_t ea, uint8_t val) {
  base[ea] = val;
}

inline float LoadFloat(uint8_t* base, uint32_t ea) {
  return std::bit_cast<float>(Load32(base, ea));
}

struct ScopedGuestRegs {
  PPCContext& ctx;
  PPCRegister r1, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12;
  PPCRegister f0, f1, f2, f11, f12, f13, ctr;
  uint64_t lr;
  PPCXERRegister xer;
  PPCCRRegister cr0, cr1, cr6, cr7;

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
        f0(c.f0),
        f1(c.f1),
        f2(c.f2),
        f11(c.f11),
        f12(c.f12),
        f13(c.f13),
        lr(c.lr),
        ctr(c.ctr),
        xer(c.xer),
        cr0(c.cr0),
        cr1(c.cr1),
        cr6(c.cr6),
        cr7(c.cr7) {}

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
    ctx.f0 = f0;
    ctx.f1 = f1;
    ctx.f2 = f2;
    ctx.f11 = f11;
    ctx.f12 = f12;
    ctx.f13 = f13;
    ctx.lr = lr;
    ctx.ctr = ctr;
    ctx.xer = xer;
    ctx.cr0 = cr0;
    ctx.cr1 = cr1;
    ctx.cr6 = cr6;
    ctx.cr7 = cr7;
  }
};

void WriteUtf16BE(uint8_t* base, uint32_t dst_ea, uint32_t max_chars, const char* ascii) {
  if (!base || !ValidGuestAddr(dst_ea) || max_chars == 0u || !ascii) return;
  uint32_t i = 0;
  for (; ascii[i] != '\0' && i + 1u < max_chars; ++i) {
    Store16(base, dst_ea + i * 2u, static_cast<uint16_t>(static_cast<unsigned char>(ascii[i])));
  }
  Store16(base, dst_ea + i * 2u, 0u);
}

int32_t FindPage0ItemByHash(uint8_t* base, uint32_t target_hash) {
  const int32_t count = static_cast<int32_t>(Load32(base, kKttcCountsAddr));
  if (count <= 0 || count > kKttcMaxItemsPerPage) return -1;
  for (int32_t i = 0; i < count; ++i) {
    const uint32_t item_ea = kKttcItemsAddr + static_cast<uint32_t>(i) * kKttcItemStride;
    if (Load32(base, item_ea) == target_hash) return i;
  }
  return -1;
}

float WrapPhase01(float phase) {
  if (!std::isfinite(phase)) return 0.0f;
  float wrapped = std::fmod(phase, 1.0f);
  if (wrapped < 0.0f) wrapped += 1.0f;
  if (wrapped >= 1.0f) wrapped = 0.0f;
  return wrapped;
}

void RefreshTimeOfDayLabel(uint8_t* base, int32_t idx) {
  if (!base || idx < 0 || idx >= kKttcMaxItemsPerPage) return;
  const uint32_t item_ea = kKttcItemsAddr + static_cast<uint32_t>(idx) * kKttcItemStride;
  if (Load32(base, item_ea) != kKttcTimeOfDayHash) return;

  char label[48];
  const uint32_t env = Load32(base, kTimeOfDayMgrPtrAddr);
  if (ValidGuestAddr(env)) {
    const float phase = WrapPhase01(LoadFloat(base, env + 632u));
    int total_mins = static_cast<int>(std::floor(phase * 1440.0f + 0.5f)) % 1440;
    if (total_mins < 0) total_mins += 1440;
    const int hh = total_mins / 60;
    const int mm = total_mins % 60;
    std::snprintf(label, sizeof(label), "TIME OF DAY: %02d:%02d", hh, mm);
  } else {
    std::snprintf(label, sizeof(label), "TIME OF DAY");
  }
  WriteUtf16BE(base, item_ea + 4u, 128u, label);
}

void AdvanceTimeOfDayOneHour(PPCContext& ctx, uint8_t* base) {
  if (!base) return;
  const uint32_t env = Load32(base, kTimeOfDayMgrPtrAddr);
  if (!ValidGuestAddr(env)) return;

  // Match cTimeOfDay::SetPhase command (sub_82774670): only host/local authority (3) mutates phase.
  if (static_cast<int32_t>(Load32(base, env + 628u)) != 3) return;

  const float cur_phase = WrapPhase01(LoadFloat(base, env + 632u));
  const int cur_hour = static_cast<int>(std::floor(cur_phase * 24.0f + 0.001f)) % 24;
  const int next_hour = (cur_hour + 1) % 24;
  const float next_phase = static_cast<float>(next_hour) / 24.0f;

  {
    ScopedGuestRegs guard(ctx);
    ctx.r3.u64 = env;
    ctx.f1.f64 = static_cast<double>(next_phase);
    sub_82774DF0(ctx, base);

    // Mark cTimeOfDay network replicator dirty so co-op clients stay in sync (sub_82774670).
    const uint32_t env_after = Load32(base, kTimeOfDayMgrPtrAddr);
    if (ValidGuestAddr(env_after) && static_cast<int32_t>(Load32(base, env_after + 628u)) == 3) {
      ctx.r3.u64 = env_after + 64u;
      ctx.r4.u64 = 0u;
      sub_8282DB78(ctx, base);

      const uint32_t net_mgr = Load32(base, kTimeOfDayNetFlagPtrAddr);
      if (ValidGuestAddr(net_mgr)) {
        Store8(base, net_mgr + 942u, 1u);
      }
    }
  }
}

}  // namespace

// sub_828DE8A0(): Builds the 21-page KTTC item table at 0x837C34F0 and counts at 0x83801788.
// Insert our "TIME OF DAY: HH:MM" action row immediately below "FREEZE TIME-OF-DAY" (0x94307E0D).
REX_HOOK_RAW(sub_828DE8A0) {
  __imp__sub_828DE8A0(ctx, base);
  if (!base) return;

  if (FindPage0ItemByHash(base, kKttcTimeOfDayHash) >= 0) return;

  const int32_t freeze_idx = FindPage0ItemByHash(base, kKttcFreezeTodHash);
  const int32_t count = static_cast<int32_t>(Load32(base, kKttcCountsAddr));
  if (freeze_idx < 0 || count <= freeze_idx || count >= kKttcMaxItemsPerPage) return;

  const int32_t insert_idx = freeze_idx + 1;
  const int32_t tail_count = count - insert_idx;
  const uint32_t insert_ea = kKttcItemsAddr + static_cast<uint32_t>(insert_idx) * kKttcItemStride;
  if (tail_count > 0) {
    std::memmove(base + insert_ea + kKttcItemStride, base + insert_ea,
                 static_cast<size_t>(tail_count) * kKttcItemStride);
  }

  std::memset(base + insert_ea, 0, kKttcItemStride);
  Store32(base, insert_ea + 0u, kKttcTimeOfDayHash);  // hash / dispatch key
  Store32(base, insert_ea + 260u, 0u);                // widget_type = 0 (action, blank icon)
  Store32(base, insert_ea + 264u, 0xFFFFFFFFu);       // value = -1
  Store32(base, insert_ea + 268u, 0u);                // cooldown_ms = 0
  Store32(base, insert_ea + 272u, 0u);                // last_activated_ms = 0
  Store32(base, insert_ea + 276u, 1u);                // enabled = 1
  Store32(base, kKttcCountsAddr, static_cast<uint32_t>(count + 1));

  RefreshTimeOfDayLabel(base, insert_idx);
}

// sub_828DCC40(kttc_ui): Populates localized UTF-16BE labels for all KTTC items.
// Restore our custom "TIME OF DAY: HH:MM" label after localization finishes.
REX_HOOK_RAW(sub_828DCC40) {
  __imp__sub_828DCC40(ctx, base);
  if (!base) return;
  const int32_t idx = FindPage0ItemByHash(base, kKttcTimeOfDayHash);
  if (idx >= 0) RefreshTimeOfDayLabel(base, idx);
}

// sub_828DE3D8(kttc_ui): Per-frame KTTC Page 0 live state sync.
// Refresh the displayed HH:MM clock every frame while KTTC is active.
REX_HOOK_RAW(sub_828DE3D8) {
  __imp__sub_828DE3D8(ctx, base);
  if (!base) return;
  const int32_t idx = FindPage0ItemByHash(base, kKttcTimeOfDayHash);
  if (idx >= 0) RefreshTimeOfDayLabel(base, idx);
}

// sub_828DD900(kttc_ui, lock_left, lock_ud): KTTC D-Pad input & action dispatcher.
// When Page 0's highlighted item is our TIME OF DAY row, let __imp__sub_828DD900 handle all
// navigation, input locks, enable checks, and SFX 89; detect valid D-Pad Right activation via
// its write to item+272 (last_activated_ms) and advance the in-game clock by +1 hour.
REX_HOOK_RAW(sub_828DD900) {
  const uint32_t kttc_ui = ctx.r3.u32;
  int32_t tod_idx = -1;
  uint32_t tod_item_ea = 0u;

  if (base && ValidGuestAddr(kttc_ui)) {
    const int32_t page = static_cast<int32_t>(Load32(base, kttc_ui + 324u));
    if (page == 0) {
      const int32_t sel = static_cast<int32_t>(Load32(base, kttc_ui + 332u));
      const int32_t count = static_cast<int32_t>(Load32(base, kKttcCountsAddr));
      if (sel >= 0 && sel < count && count <= kKttcMaxItemsPerPage) {
        const uint32_t item_ea = kKttcItemsAddr + static_cast<uint32_t>(sel) * kKttcItemStride;
        if (Load32(base, item_ea) == kKttcTimeOfDayHash) {
          tod_idx = sel;
          tod_item_ea = item_ea;
          // Clear last_activated_ms pre-call (cooldown_ms is 0) so any non-zero write after
          // __imp__sub_828DD900 confirms an unblocked D-Pad Right activation.
          Store32(base, tod_item_ea + 272u, 0u);
        }
      }
    }
  }

  __imp__sub_828DD900(ctx, base);

  if (tod_item_ea != 0u && Load32(base, tod_item_ea + 272u) != 0u) {
    AdvanceTimeOfDayOneHour(ctx, base);
    RefreshTimeOfDayLabel(base, tod_idx);
  }
}
