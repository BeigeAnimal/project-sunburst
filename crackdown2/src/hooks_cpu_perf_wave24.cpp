// Wave 24 native C++ replacements for Crackdown 2 recompiled functions.
// 180 clean hooks across crackdown2_recomp.*.cpp (<=200L, no VMX/varargs/trap/switch/EH/r13/mftb).
// Every hook is guarded by Wave24NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE24 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave24NativeHooksEnabled() {
  static const bool enabled = []() {
    auto is_set = [](const char* name) {
#if defined(_WIN32)
      char* v = nullptr;
      size_t len = 0;
      if (_dupenv_s(&v, &len, name) == 0 && v) {
        const bool set = (v[0] != '\0' && v[0] != '0');
        std::free(v);
        return set;
      }
      return false;
#else
      const char* v = std::getenv(name);
      return v && v[0] != '\0' && v[0] != '0';
#endif
    };
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE24");
  }();
  return enabled;
}

inline uint8_t LoadBE8(const uint8_t* p) { return *p; }
inline void StoreBE8(uint8_t* p, uint8_t v) { *p = v; }

inline uint16_t LoadBE16(const uint8_t* p) {
  uint16_t v;
  std::memcpy(&v, p, sizeof(v));
  return __builtin_bswap16(v);
}

inline void StoreBE16(uint8_t* p, uint16_t v) {
  const uint16_t be = __builtin_bswap16(v);
  std::memcpy(p, &be, sizeof(be));
}

inline uint32_t LoadBE32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, sizeof(v));
  return __builtin_bswap32(v);
}

inline void StoreBE32(uint8_t* p, uint32_t v) {
  const uint32_t be = __builtin_bswap32(v);
  std::memcpy(p, &be, sizeof(be));
}

inline uint64_t LoadBE64(const uint8_t* p) {
  uint64_t v;
  std::memcpy(&v, p, sizeof(v));
  return __builtin_bswap64(v);
}

inline void StoreBE64(uint8_t* p, uint64_t v) {
  const uint64_t be = __builtin_bswap64(v);
  std::memcpy(p, &be, sizeof(be));
}

inline float LoadBEF32(const uint8_t* p) {
  const uint32_t bits = LoadBE32(p);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

inline void StoreBEF32(uint8_t* p, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  StoreBE32(p, bits);
}

inline double LoadBEF64(const uint8_t* p) {
  const uint64_t bits = LoadBE64(p);
  double d;
  std::memcpy(&d, &bits, sizeof(d));
  return d;
}

inline void StoreBEF64(uint8_t* p, double d) {
  uint64_t bits;
  std::memcpy(&bits, &d, sizeof(bits));
  StoreBE64(p, bits);
}

inline uint32_t PpcAtomicAddBE32(uint8_t* p, uint32_t delta) {
  auto* slot = reinterpret_cast<std::atomic<uint32_t>*>(p);
  uint32_t expected_be = slot->load(std::memory_order_acquire);
  for (;;) {
    const uint32_t old_val = __builtin_bswap32(expected_be);
    const uint32_t new_be = __builtin_bswap32(old_val + delta);
    if (slot->compare_exchange_weak(expected_be, new_be,
                                      std::memory_order_acq_rel,
                                      std::memory_order_acquire)) {
      return old_val;
    }
  }
}

inline uint32_t PpcSlw(uint32_t x, uint32_t sh) {
  return (sh & 0x20u) ? 0u : (x << (sh & 0x1Fu));
}

inline uint32_t PpcSrw(uint32_t x, uint32_t sh) {
  return (sh & 0x20u) ? 0u : (x >> (sh & 0x1Fu));
}

inline int32_t PpcSraw(int32_t x, uint32_t sh) {
  return (sh & 0x20u) ? (x < 0 ? -1 : 0) : (x >> (sh & 0x1Fu));
}

inline uint64_t PpcSrd(uint64_t x, uint32_t sh) {
  return (sh & 0x40u) ? 0ULL : (x >> (sh & 0x3Fu));
}

struct ScopedFrame {
  PPCContext& ctx;
  uint32_t saved_r1;
  uint32_t sp;
  ScopedFrame(PPCContext& c, uint8_t* base, uint32_t size)
      : ctx(c), saved_r1(c.r1.u32), sp(c.r1.u32 - size) {
    StoreBE32(base + sp, saved_r1);
    ctx.r1.u32 = sp;
  }
  ~ScopedFrame() { ctx.r1.u32 = saved_r1; }
};

}  // namespace

// ===== Wave 24 Part 1 (45 hooks) =====

// sub_821EA578 (crackdown2_recomp.230.cpp:3, 109L, 8c/8u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_821EA578) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_821EA578(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  if (LoadBE8(base + 0x838019DAu) == 0) {
    return;
  }
  ctx.r3.u64 = 0x832B6094u;
  __imp__RtlEnterCriticalSection(ctx, base);
  StoreBE8(base + 0x837FA40Fu, 1u);
  ctx.r3.u64 = 0x832B6094u;
  __imp__RtlLeaveCriticalSection(ctx, base);
  const uint32_t h1 = LoadBE32(base + 0x832B60B4u);
  ctx.r3.u64 = h1;
  if (h1 != 0xFFFFFFFFu) {
    ctx.r4.s64 = -1;
    sub_82955CD8(ctx, base);
  }
  const uint32_t h2 = LoadBE32(base + 0x832B61A0u);
  ctx.r3.u64 = h2;
  if (h2 != 0xFFFFFFFFu) {
    ctx.r4.s64 = -1;
    sub_82955CD8(ctx, base);
  }
  const uint32_t obj = LoadBE32(base + 0x832BCBBCu);
  if (LoadBE32(base + obj + 10888u) != 0) {
    sub_82958878(ctx, base);
  }
  sub_82958878(ctx, base);
  StoreBE32(base + obj + 10888u, ctx.r3.u32);
}

// sub_821F0018 (crackdown2_recomp.93.cpp:38, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_821F0018) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_821F0018(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82543AB0(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_822DC0B0 (crackdown2_recomp.220.cpp:1569, 73L, 8c/8u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_822DC0B0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_822DC0B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  sub_82653C28(ctx, base);
  const uint64_t ret = ctx.r3.u64;
  if ((static_cast<uint32_t>(ret) & 0xFFu) != 0) {
    const uint32_t vtbl1 = LoadBE32(base + self32);
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + vtbl1 + 1168u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) != 0) {
      const uint32_t vtbl2 = LoadBE32(base + self32);
      ctx.r3.u64 = self;
      ctx.ctr.u64 = LoadBE32(base + vtbl2 + 1180u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  ctx.r3.u64 = ret;
}

// sub_8231DCC8 (crackdown2_recomp.95.cpp:2573, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8231DCC8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8231DCC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82233420(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82347C38 (crackdown2_recomp.226.cpp:3032, 54L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82347C38) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82347C38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  ctx.r3.s64 = static_cast<int64_t>(self) + 832;
  sub_8252BDE8(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + self32 + 60u)) == 3) {
    const uint32_t node_addr = self32 + 688u;
    const uint32_t head = LoadBE32(base + node_addr);
    if ((node_addr + 16u) == head) {
      ctx.r3.u64 = self;
      sub_824D9A38(ctx, base);
    }
  }
}

// sub_82388CC8 (crackdown2_recomp.28.cpp:2976, 166L, 8c/8u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82388CC8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82388CC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint64_t arg5 = ctx.r5.u64;
  const double f0 = static_cast<double>(LoadBEF32(base + self + 28u));
  const double f31 = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (!(f0 > f31)) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.u64 = arg5;
  sub_82C3E028(ctx, base);
  const uint32_t r3_res = ctx.r3.u32;
  if (idx < 0 ||
      static_cast<uint32_t>(idx) >= LoadBE32(base + self + 8u) ||
      r3_res >= LoadBE32(base + LoadBE32(base + 0x832D4330u) + 16u) ||
      LoadBE8(base + self + 80u) != 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t fn = LoadBE32(base + 0x83084AC0u);
  double f1;
  if (fn != 0) {
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    f1 = ctx.f1.f64;
  } else {
    f1 = f31;
  }
  const double f0_2 = static_cast<double>(LoadBEF32(base + self + 28u));
  const uint8_t flag = (f1 > f0_2) ? 1u : 0u;
  StoreBE8(base + self + 80u, flag);
  if (flag != 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t off = static_cast<uint32_t>(idx) << 2;
  const int32_t cur_cnt = static_cast<int32_t>(LoadBE32(base + LoadBE32(base + self + 68u) + off));
  const int32_t max_cnt = static_cast<int32_t>(LoadBE32(base + LoadBE32(base + self + 36u) + off));
  if (cur_cnt >= max_cnt) {
    ctx.r3.s64 = 0;
    return;
  }
  const double cur_f = static_cast<double>(LoadBEF32(base + LoadBE32(base + self + 64u) + off));
  const double max_f = static_cast<double>(LoadBEF32(base + LoadBE32(base + self + 32u) + off));
  // PPC fcmpu + ble branches when !cr6.gt (including unordered/NaN).
  ctx.r3.s64 = (cur_f > max_f) ? 0 : 1;
}

// sub_823E4688 (crackdown2_recomp.131.cpp:4641, 65L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_823E4688) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E4688(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self) == 0) {
    ctx.r3.u64 = frame.sp + 80u;
    ctx.r4.s64 = 0;
    sub_82F163C0(ctx, base);
    if (LoadBE32(base + self) == 0) {
      const uint32_t next_id = LoadBE32(base + 0x837349B8u) + 1u;
      StoreBE32(base + 0x837349B8u, next_id);
      StoreBE32(base + self, next_id);
    }
    ctx.r3.u64 = frame.sp + 80u;
    sub_82F16410(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + self);
}

// sub_823E46F8 (crackdown2_recomp.182.cpp:4266, 86L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_823E46F8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E46F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t table = LoadBE32(base + ctx.r3.u32);
  const uint32_t idx = ctx.r4.u32;
  if (idx < LoadBE32(base + table + 12u)) {
    const uint32_t arr = LoadBE32(base + table + 8u);
    const uint32_t val = LoadBE32(base + arr + (idx << 2));
    if (val != 0) {
      ctx.r3.u64 = val;
      return;
    }
  }
  if (LoadBE8(base + table + 20u) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 = 0;
  sub_82F165C8(ctx, base);
  const uint32_t table2 = ctx.r3.u32;
  if (idx < LoadBE32(base + table2 + 12u)) {
    const uint32_t arr2 = LoadBE32(base + table2 + 8u);
    ctx.r3.u64 = LoadBE32(base + arr2 + (idx << 2));
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_823E4A08 (crackdown2_recomp.214.cpp:4591, 83L, 8c/8u, dir, i64)
REX_HOOK_RAW(sub_823E4A08) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E4A08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r4.s64 = 0;
  sub_82F163C0(ctx, base);
  StoreBE32(base + self32 + 24u, 0u);
  StoreBE32(base + self32 + 28u, 15u);
  StoreBE8(base + self32 + 8u, 0u);
  StoreBE32(base + self32 + 52u, 0u);
  StoreBE32(base + self32 + 56u, 15u);
  StoreBE8(base + self32 + 36u, 0u);
  StoreBE32(base + self32 + 80u, 0u);
  StoreBE32(base + self32 + 84u, 15u);
  StoreBE8(base + self32 + 64u, 0u);
  StoreBE32(base + self32 + 108u, 0u);
  StoreBE32(base + self32 + 112u, 15u);
  StoreBE8(base + self32 + 92u, 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  sub_82F16AD8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_823E4AA0 (crackdown2_recomp.133.cpp:4646, 50L, 8c/8u, dir, i64)
REX_HOOK_RAW(sub_823E4AA0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E4AA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  const uint32_t arg4_ptr = LoadBE32(base + ctx.r4.u32);
  StoreBE32(base + self32 + 20u, 0u);
  StoreBE32(base + self32 + 24u, 15u);
  StoreBE8(base + self32 + 4u, 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint64_t>(arg4_ptr) + 24u;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_823CD830(ctx, base);
  ctx.r3.u64 = self;
}

// sub_823E9640 (crackdown2_recomp.238.cpp:4604, 136L, 8c/8u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_823E9640) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E9640(ctx, base);
    return;
  }
  const uint32_t sp = ctx.r1.u32;
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t r5 = ctx.r5.u32;
  // PPC subfic r11,r4,0 (CA = (r4 == 0)); subfe r8,r10,r10 (~r10+r10+CA = 0 if r4==0 else -1); and r10,r8,r4+28.
  uint32_t node = (r4 != 0) ? (r4 + 28u) : 0u;
  StoreBE32(base + sp - 4u, node);
  StoreBE32(base + sp - 16u, 0x82155680u);
  if (node != 0) {
    const uint32_t tmp_node = sp - 16u;
    StoreBE32(base + sp - 8u, node + 4u);
    const uint32_t prev = LoadBE32(base + node + 8u);
    StoreBE32(base + sp - 12u, prev);
    StoreBE32(base + node + 8u, tmp_node);
    StoreBE32(base + LoadBE32(base + sp - 12u) + 8u, tmp_node);
    node = LoadBE32(base + sp - 4u);
  }
  const uint32_t slot = self + 1512u;
  if (LoadBE32(base + self + 1524u) != 0) {
    const uint32_t next = LoadBE32(base + slot + 8u);
    const uint32_t prev = LoadBE32(base + slot + 4u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t next2 = LoadBE32(base + slot + 8u);
    const uint32_t prev2 = LoadBE32(base + slot + 4u);
    StoreBE32(base + prev2 + 8u, next2);
    node = LoadBE32(base + sp - 4u);
  }
  StoreBE32(base + slot + 12u, node);
  if (node != 0) {
    StoreBE32(base + slot + 8u, node + 4u);
    StoreBE32(base + slot + 4u, LoadBE32(base + node + 8u));
    StoreBE32(base + node + 8u, slot);
    StoreBE32(base + LoadBE32(base + slot + 4u) + 8u, slot);
    if (LoadBE32(base + sp - 4u) != 0) {
      const uint32_t next = LoadBE32(base + sp - 8u);
      const uint32_t prev = LoadBE32(base + sp - 12u);
      StoreBE32(base + next + 4u, prev);
      const uint32_t prev2 = LoadBE32(base + sp - 12u);
      const uint32_t next2 = LoadBE32(base + sp - 8u);
      StoreBE32(base + prev2 + 8u, next2);
    }
  }
  if (static_cast<uint32_t>(LoadBE8(base + self + 1563u)) == r5) {
    return;
  }
  const uint8_t state = static_cast<uint8_t>(r5 & 0xFFu);
  StoreBE8(base + self + 1563u, state);
  if (state == 5u) {
    StoreBE32(base + self + 1544u, LoadBE32(base + 0x8383A974u));
  }
}

// sub_823FCC08 (crackdown2_recomp.254.cpp:3997, 81L, 8c/8u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_823FCC08) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823FCC08(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const double eps = static_cast<double>(LoadBEF32(base + 0x820E9B9Cu));
  const double x0 = static_cast<double>(LoadBEF32(base + a));
  const double x1 = static_cast<double>(LoadBEF32(base + b));
  const double x_lo = static_cast<double>(static_cast<float>(x1 - eps));
  const double x_hi = static_cast<double>(static_cast<float>(x1 + eps));
  // PPC fcmpu + blt/ble: !(x0 < x_lo) && !(x0 > x_hi) treats NaN as in-range.
  const bool x_ok = !(x0 < x_lo) && !(x0 > x_hi);
  bool ok = false;
  if (x_ok) {
    const double z0 = static_cast<double>(LoadBEF32(base + a + 8u));
    const double z1 = static_cast<double>(LoadBEF32(base + b + 8u));
    const double z_lo = static_cast<double>(static_cast<float>(z1 - eps));
    const double z_hi = static_cast<double>(static_cast<float>(z1 + eps));
    ok = !(z0 < z_lo) && !(z0 > z_hi);
  }
  ctx.r3.u64 = ok ? 1u : 0u;
}

// sub_82442F60 (crackdown2_recomp.174.cpp:5178, 112L, 8c/8u, dir, i64)
REX_HOOK_RAW(sub_82442F60) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82442F60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  sub_82442ED8(ctx, base);
  StoreBE32(base + self32 + 112u, 0u);
  StoreBE32(base + self32 + 0u, 0x82100614u);
  StoreBE32(base + self32 + 116u, 0x82100528u);
  StoreBE32(base + self32 + 120u, 0u);
  StoreBE32(base + self32 + 124u, 0u);
  StoreBE32(base + self32 + 128u, 0u);
  StoreBE32(base + self32 + 132u, 0x820FCCD8u);
  StoreBE32(base + self32 + 136u, 0u);
  StoreBE32(base + self32 + 140u, 0u);
  StoreBE32(base + self32 + 144u, 0u);
  StoreBE32(base + self32 + 148u, 0u);
  StoreBE32(base + self32 + 152u, 0x820FCCD8u);
  StoreBE32(base + self32 + 156u, 0u);
  StoreBE32(base + self32 + 164u, 0xFFFFFFFFu);
  StoreBE8(base + self32 + 160u, 1u);
  StoreBE32(base + self32 + 168u, 0u);
  StoreBE32(base + self32 + 172u, 0x820FCCD8u);
  StoreBE32(base + self32 + 176u, 0u);
  StoreBE32(base + self32 + 180u, 0u);
  StoreBE32(base + self32 + 184u, 0u);
  StoreBE32(base + self32 + 188u, 0u);
  StoreBE32(base + self32 + 192u, 0x820FCCD8u);
  StoreBE32(base + self32 + 196u, 0u);
  StoreBE8(base + self32 + 200u, 1u);
  StoreBE32(base + self32 + 204u, 0xFFFFFFFFu);
  StoreBE32(base + self32 + 208u, 0u);
  StoreBE32(base + self32 + 168u, self32);
  StoreBE32(base + self32 + 208u, self32);
  ctx.r3.u64 = self;
}

// sub_82457CF8 (crackdown2_recomp.238.cpp:5938, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82457CF8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82457CF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_822C8900(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_8245B190 (crackdown2_recomp.118.cpp:6322, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8245B190) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8245B190(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8245B1E0(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82537B50 (crackdown2_recomp.110.cpp:7622, 116L, 8c/8u, dir, fp,i64)
REX_HOOK_RAW(sub_82537B50) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82537B50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint64_t self = ctx.r3.u64;
  const uint32_t pos_ptr = ctx.r4.u32;
  const uint64_t arg5 = ctx.r5.u64;
  const uint32_t one_bits = LoadBE32(base + 0x8208E84Cu);
  const uint32_t zero_bits = LoadBE32(base + 0x820F7680u);
  const uint32_t mat = frame.sp + 80u;
  StoreBE32(base + mat + 0u, one_bits);
  StoreBE32(base + mat + 4u, zero_bits);
  StoreBE32(base + mat + 8u, zero_bits);
  StoreBE32(base + mat + 16u, zero_bits);
  StoreBE32(base + mat + 20u, one_bits);
  StoreBE32(base + mat + 24u, zero_bits);
  StoreBE32(base + mat + 32u, zero_bits);
  StoreBE32(base + mat + 36u, zero_bits);
  StoreBE32(base + mat + 40u, one_bits);
  StoreBE32(base + mat + 48u, zero_bits);
  StoreBE32(base + mat + 52u, zero_bits);
  StoreBE32(base + mat + 56u, zero_bits);
  ctx.r3.u64 = mat;
  ctx.r4.u64 = arg5;
  sub_8226D990(ctx, base);
  const uint32_t px = LoadBE32(base + pos_ptr + 0u);
  const uint32_t py = LoadBE32(base + pos_ptr + 4u);
  const uint32_t pz = LoadBE32(base + pos_ptr + 8u);
  StoreBE32(base + mat + 48u, px);
  StoreBE32(base + mat + 52u, py);
  StoreBE32(base + mat + 56u, pz);
  ctx.r3.u64 = self;
  ctx.r4.u64 = mat;
  sub_823CDD98(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82538350 (crackdown2_recomp.190.cpp:7614, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82538350) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82538350(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_822C0488(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_8253EEB8 (crackdown2_recomp.203.cpp:6969, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8253EEB8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8253EEB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8227B6E0(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82542000 (crackdown2_recomp.220.cpp:7320, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82542000) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82542000(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_822D1A30(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82542898 (crackdown2_recomp.63.cpp:5944, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82542898) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82542898(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82542978(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82615698 (crackdown2_recomp.82.cpp:9612, 67L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82615698) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82615698(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  const uint32_t linked = LoadBE32(base + item + 20u);
  StoreBE32(base + item + 8u, 0x82155680u);
  if (linked != 0) {
    const uint32_t next = LoadBE32(base + item + 16u);
    const uint32_t prev = LoadBE32(base + item + 12u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t prev2 = LoadBE32(base + item + 12u);
    const uint32_t next2 = LoadBE32(base + item + 16u);
    StoreBE32(base + prev2 + 8u, next2);
  }
  StoreBE32(base + item + 8u, 0x820F9A84u);
  const uint32_t arr = LoadBE32(base + self + 20u);
  const uint32_t write_idx = LoadBE32(base + self + 16u);
  StoreBE32(base + arr + (write_idx << 2), item);
  const uint32_t count = LoadBE32(base + self + 8u);
  const uint32_t cap = LoadBE32(base + self + 4u);
  const uint32_t next_idx = LoadBE32(base + self + 16u) + 1u;
  StoreBE32(base + self + 16u, next_idx);
  StoreBE32(base + self + 8u, count - 1u);
  if (next_idx >= cap) {
    StoreBE32(base + self + 16u, 0u);
  }
}

// sub_8261A248 (crackdown2_recomp.185.cpp:9891, 87L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8261A248) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8261A248(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3EE00u);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3EDFCu);
    return;
  }
  StoreBE32(base + 0x83A3EE00u, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.s64 = 16023;
    ctx.r5.u64 = 0x820ED660u;
    ctx.r6.s64 = 2784;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3EDFCu, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3EDFCu, 0u);
  ctx.r3.s64 = 0;
}

// sub_82643828 (crackdown2_recomp.21.cpp:10349, 111L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82643828) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82643828(ctx, base);
    return;
  }
  uint32_t out = ctx.r3.u32;
  const uint32_t spec = ctx.r4.u32;
  const uint32_t flags = ctx.r5.u32;
  StoreBE8(base + out, 37u);
  out += 1u;
  if ((flags & 0x20u) != 0) {
    StoreBE8(base + out, 43u);
    out += 1u;
  }
  if ((flags & 0x8u) != 0) {
    StoreBE8(base + out, 35u);
    out += 1u;
  }
  const uint8_t c0 = LoadBE8(base + spec);
  if (c0 == 76u) {
    StoreBE8(base + out, 73u);
    StoreBE8(base + out + 1u, 54u);
    StoreBE8(base + out + 2u, 52u);
    out += 2u;
  } else {
    StoreBE8(base + out, c0);
  }
  const uint32_t fmt = flags & 0xE00u;
  if (fmt == 1024u) {
    StoreBE8(base + out + 1u, 111u);
    StoreBE8(base + out + 2u, 0u);
    return;
  }
  if (fmt == 2048u) {
    const uint8_t ch = static_cast<uint8_t>(((~flags << 3) & 0x20u) | 88u);
    StoreBE8(base + out + 1u, ch);
    StoreBE8(base + out + 2u, 0u);
    return;
  }
  StoreBE8(base + out + 1u, LoadBE8(base + spec + 1u));
  StoreBE8(base + out + 2u, 0u);
}

// sub_82650268 (crackdown2_recomp.16.cpp:11289, 87L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82650268) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82650268(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3F81Cu);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F818u);
    return;
  }
  StoreBE32(base + 0x83A3F81Cu, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.s64 = 1007;
    ctx.r5.u64 = 0x820ECA60u;
    ctx.r6.s64 = 288;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3F818u, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3F818u, 0u);
  ctx.r3.s64 = 0;
}

// sub_82651630 (crackdown2_recomp.26.cpp:9974, 54L, 8c/8u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82651630) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82651630(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  const uint32_t vtbl = LoadBE32(base + self32);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 196u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    const uint32_t owner = LoadBE32(base + self32 + 88u);
    if (owner != 0) {
      ctx.r3.u64 = owner;
      ctx.r4.u64 = self;
      sub_824D8EA0(ctx, base);
    }
  }
}

// sub_82657178 (crackdown2_recomp.182.cpp:10617, 65L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82657178) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82657178(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t key_ptr = ctx.r4.u32;
  const uint32_t vec = self + 180368u;
  const uint32_t end_p = LoadBE32(base + vec + 8u);
  const uint32_t beg_p = LoadBE32(base + vec + 4u);
  const int32_t count = static_cast<int32_t>(PpcSraw(end_p - beg_p, 2));
  if (count != 0) {
    const uint32_t count_u = static_cast<uint32_t>(count);
    const uint32_t key = LoadBE32(base + key_ptr);
    uint32_t cur = LoadBE32(base + self + 180372u);
    uint32_t idx = 0;
    do {
      const uint32_t elem = LoadBE32(base + cur);
      const uint32_t inner = LoadBE32(base + elem + 28u);
      if (key == LoadBE32(base + inner)) {
        ctx.r3.u64 = idx;
        return;
      }
      idx += 1u;
      cur += 4u;
    } while (idx < count_u);
  }
  ctx.r3.s64 = -1;
}

// sub_826B9D90 (crackdown2_recomp.215.cpp:11038, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826B9D90) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826B9D90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826B9DE0(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826C1878 (crackdown2_recomp.180.cpp:11093, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826C1878) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826C1878(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826C2458(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826CD240 (crackdown2_recomp.251.cpp:11873, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826CD240) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826CD240(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826CE0E8(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826E1A60 (crackdown2_recomp.84.cpp:11881, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826E1A60) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826E1A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826E1AB0(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826E2088 (crackdown2_recomp.59.cpp:11408, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826E2088) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826E2088(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_822334E8(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826E34E0 (crackdown2_recomp.70.cpp:11781, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826E34E0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826E34E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826E3530(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826EC320 (crackdown2_recomp.154.cpp:11721, 89L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826EC320) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826EC320(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3F724u);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F720u);
    return;
  }
  StoreBE32(base + 0x83A3F724u, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.u64 = 73826u;
    ctx.r5.u64 = 0x820EA738u;
    ctx.r6.s64 = 12464;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3F720u, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3F720u, 0u);
  ctx.r3.s64 = 0;
}

// sub_826ED4C8 (crackdown2_recomp.166.cpp:11392, 69L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826ED4C8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826ED4C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t self32 = static_cast<uint32_t>(self);
  const uint32_t flags = ctx.r4.u32;
  StoreBE32(base + self32 + 12464u, 0x821392E0u);
  ctx.r3.u64 = self32 + 12464u;
  sub_82701218(ctx, base);
  StoreBE32(base + self32 + 12464u, 0x82114980u);
  ctx.r3.u64 = self;
  sub_822E7068(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826EF500 (crackdown2_recomp.194.cpp:11664, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826EF500) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826EF500(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826EFB58(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_826FCDD8 (crackdown2_recomp.118.cpp:12977, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_826FCDD8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826FCDD8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_822E7068(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82730E48 (crackdown2_recomp.134.cpp:12691, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82730E48) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82730E48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82730E98(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82731FD0 (crackdown2_recomp.104.cpp:12008, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82731FD0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82731FD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8234EC90(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82733000 (crackdown2_recomp.25.cpp:12597, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82733000) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82733000(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82733050(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_827364E8 (crackdown2_recomp.151.cpp:12310, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_827364E8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_827364E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82736538(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82737648 (crackdown2_recomp.152.cpp:12998, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82737648) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82737648(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82737698(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_82739128 (crackdown2_recomp.194.cpp:12591, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82739128) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82739128(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82739178(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_8273A9E0 (crackdown2_recomp.251.cpp:13167, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8273A9E0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8273A9E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8273AA30(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_8273B0C0 (crackdown2_recomp.182.cpp:12591, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8273B0C0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8273B0C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_823616B8(ctx, base);
  ctx.r3.u64 = self;
  if ((flags & 1u) != 0) {
    sub_8264DCF8(ctx, base);
    ctx.r3.u64 = self;
  }
}

// sub_8273B658 (crackdown2_recomp.72.cpp:12303, 87L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8273B658) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8273B658(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3F65Cu);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F658u);
    return;
  }
  StoreBE32(base + 0x83A3F65Cu, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.s64 = 4126;
    ctx.r5.u64 = 0x820E91DCu;
    ctx.r6.s64 = 3792;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3F658u, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3F658u, 0u);
  ctx.r3.s64 = 0;
}

// ===== Wave 24 Part 2 (45 hooks) =====

// sub_8273BC48 (crackdown2_recomp.178.cpp:12858, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8273BC48) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8273BC48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8273BC98(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8273E1E8 (crackdown2_recomp.12.cpp:12650, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8273E1E8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8273E1E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8273E238(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8273EAD0 (crackdown2_recomp.239.cpp:11956, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8273EAD0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8273EAD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8273EB20(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82740AF0 (crackdown2_recomp.236.cpp:12721, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82740AF0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82740AF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82740B40(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82741198 (crackdown2_recomp.252.cpp:12258, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82741198) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82741198(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_827411E8(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82743900 (crackdown2_recomp.28.cpp:11924, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82743900) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82743900(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82729538(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82744660 (crackdown2_recomp.83.cpp:13550, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82744660) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82744660(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_827446B0(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82744DD0 (crackdown2_recomp.252.cpp:12316, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82744DD0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82744DD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_823B9250(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82745388 (crackdown2_recomp.229.cpp:12558, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82745388) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82745388(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_827453D8(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82745988 (crackdown2_recomp.131.cpp:13379, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82745988) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82745988(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_827459D8(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82747258 (crackdown2_recomp.183.cpp:12457, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82747258) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82747258(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82746B78(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82747578 (crackdown2_recomp.134.cpp:13042, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82747578) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82747578(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_827475C8(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82748560 (crackdown2_recomp.85.cpp:13686, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82748560) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82748560(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_827485B0(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8276ED30 (crackdown2_recomp.47.cpp:14507, 87L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8276ED30) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8276ED30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3F594u);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F590u);
    return;
  }
  StoreBE32(base + 0x83A3F594u, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.s64 = 1009;
    ctx.r5.s64 = static_cast<int32_t>(0x820E8348u);
    ctx.r6.s64 = 28;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3F590u, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3F590u, 0u);
  ctx.r3.s64 = 0;
}

// sub_82815790 (crackdown2_recomp.141.cpp:15562, 110L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82815790) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82815790(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t pool = LoadBE32(base + self + 4u);
  const uint32_t count = LoadBE32(base + pool + 8u);
  const uint32_t cap = LoadBE32(base + pool + 4u);
  if (count >= cap) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t idx = LoadBE32(base + pool + 12u);
  const uint32_t arr = LoadBE32(base + pool + 20u);
  const uint32_t slot_off = idx << 2;
  const uint32_t node = LoadBE32(base + (arr + slot_off));
  StoreBE32(base + (arr + slot_off), 0u);
  const uint32_t cap2 = LoadBE32(base + pool + 4u);
  const uint32_t next_idx = LoadBE32(base + pool + 12u) + 1u;
  StoreBE32(base + pool + 12u, next_idx);
  if (next_idx >= cap2) {
    StoreBE32(base + pool + 12u, 0u);
  }
  StoreBE32(base + pool + 8u, LoadBE32(base + pool + 8u) + 1u);
  if (node == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t tail = LoadBE32(base + self + 8u);
  if (tail == 0u) {
    StoreBE32(base + self + 8u, node);
    StoreBE32(base + node + 0u, 0u);
    const uint32_t cur_tail = LoadBE32(base + self + 8u);
    StoreBE32(base + cur_tail + 4u, 0u);
    const uint32_t list_count = LoadBE32(base + self + 16u);
    const uint32_t cur_tail2 = LoadBE32(base + self + 8u);
    StoreBE32(base + self + 12u, cur_tail2);
    StoreBE32(base + self + 16u, list_count + 1u);
  } else {
    StoreBE32(base + node + 0u, 0u);
    const uint32_t prev_tail = LoadBE32(base + self + 8u);
    StoreBE32(base + node + 4u, prev_tail);
    const uint32_t prev_tail2 = LoadBE32(base + self + 8u);
    StoreBE32(base + prev_tail2 + 0u, node);
    const uint32_t list_count = LoadBE32(base + self + 16u);
    StoreBE32(base + self + 8u, node);
    StoreBE32(base + self + 16u, list_count + 1u);
  }
  ctx.r3.u64 = static_cast<uint64_t>(node) + 8u;
}

// sub_82828F50 (crackdown2_recomp.80.cpp:15483, 79L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82828F50) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82828F50(ctx, base);
    return;
  }
  const uint32_t it = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + it);
  if (LoadBE8(base + node + 25u) != 0) {
    return;
  }
  uint32_t right = LoadBE32(base + node + 8u);
  if (LoadBE8(base + right + 25u) == 0) {
    uint32_t left = LoadBE32(base + right);
    while (LoadBE8(base + left + 25u) == 0) {
      right = left;
      left = LoadBE32(base + left);
    }
    StoreBE32(base + it, right);
    return;
  }
  uint32_t parent = LoadBE32(base + node + 4u);
  while (LoadBE8(base + parent + 25u) == 0 &&
         LoadBE32(base + it) == LoadBE32(base + parent + 8u)) {
    StoreBE32(base + it, parent);
    parent = LoadBE32(base + parent + 4u);
  }
  StoreBE32(base + it, parent);
}

// sub_8282B130 (crackdown2_recomp.64.cpp:15849, 118L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8282B130) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8282B130(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint16_t val = static_cast<uint16_t>(ctx.r4.u32);
  const uint32_t idx = ctx.r5.u32;
  const uint8_t b = static_cast<uint8_t>(ctx.r6.u32);
  if ((LoadBE8(base + self + 135u) & 0x02u) == 0) {
    const uint32_t arr20 = LoadBE32(base + self + 20u);
    const uint16_t cur128 = LoadBE16(base + self + 128u);
    const uint32_t entry_off = (idx + (idx << 2)) << 2;
    StoreBE16(base + (arr20 + cur128), val);
    const uint16_t cur130 = LoadBE16(base + self + 130u);
    const uint32_t arr48 = LoadBE32(base + self + 48u);
    StoreBE16(base + (arr48 + entry_off) + 16u, cur130);
    const uint32_t arr48_b = LoadBE32(base + self + 48u);
    StoreBE8(base + (arr48_b + entry_off) + 18u, b);
    const int32_t next_idx = static_cast<int32_t>(idx + 1u);
    const int32_t cur132 = static_cast<int32_t>(LoadBE16(base + self + 132u));
    if (next_idx > cur132) {
      StoreBE16(base + self + 132u, static_cast<uint16_t>(next_idx));
    }
    const uint16_t next128 = static_cast<uint16_t>(LoadBE16(base + self + 128u) + 4u);
    const uint16_t next130 = static_cast<uint16_t>(LoadBE16(base + self + 130u) + 4u);
    StoreBE16(base + self + 128u, next128);
    StoreBE16(base + self + 130u, next130);
  }
  const uint32_t entry_off = (idx + (idx << 2)) << 2;
  const uint32_t arr48 = LoadBE32(base + self + 48u);
  const uint32_t arr20 = LoadBE32(base + self + 20u);
  const uint32_t entry_ptr0 = arr48 + entry_off;
  const uint16_t slot = LoadBE16(base + entry_ptr0 + 16u);
  StoreBE16(base + (slot + arr20), val);
  const uint32_t f16 = LoadBE32(base + self + 16u) & 0xFFu;
  const uint32_t arr48_c = LoadBE32(base + self + 48u);
  const uint32_t entry_ptr = arr48_c + entry_off;
  const uint8_t cur_byte = LoadBE8(base + (f16 + entry_ptr));
  if ((cur_byte & 0x18u) != 0) {
    StoreBE8(base + (f16 + entry_ptr), static_cast<uint8_t>(cur_byte & 0xF7u));
    return;
  }
  ctx.r6.u64 = slot;
  ctx.r7.u64 = entry_ptr0;
  ctx.r8.u64 = 0;
  ctx.r9.u64 = f16;
  ctx.r10.u64 = 0;
  sub_8282D3F0(ctx, base);
}

// sub_82833098 (crackdown2_recomp.249.cpp:15489, 75L, 8c/8u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82833098) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82833098(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const int32_t state = static_cast<int32_t>(LoadBE32(base + self + 8u));
  uint32_t counter = LoadBE32(base + 0x838015E0u) + 1u;
  StoreBE32(base + 0x838015E0u, counter);
  if (state != -1) {
    const double f1 = ctx.f1.f64;
    const double f0 = static_cast<double>(LoadBEF32(base + 0x820EAA48u));
    if (!std::isnan(f1) && !std::isnan(f0) && (f1 > f0)) {
      ctx.r3.u64 = self_u64;
      ctx.r4.s64 = 16;
      sub_822B3898(ctx, base);
      ctx.r3.u64 = self_u64;
      ctx.r4.s64 = 62;
      sub_822C12E0(ctx, base);
      counter = LoadBE32(base + 0x838015E0u);
    }
  }
  StoreBE32(base + 0x838015E0u, counter - 1u);
}

// sub_8283BB28 (crackdown2_recomp.151.cpp:15147, 63L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8283BB28) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8283BB28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t sub = self + 16u;
  StoreBE32(base + self + 0u, 0x8215AFA8u);
  const uint32_t ptr = LoadBE32(base + self + 20u);
  ctx.r3.u64 = ptr;
  if (ptr != 0u) {
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + sub + 4u, 0u);
  StoreBE32(base + sub + 8u, 0u);
  StoreBE32(base + sub + 12u, 0u);
  StoreBE32(base + self + 0u, 0x82102E64u);
}

// sub_82844328 (crackdown2_recomp.53.cpp:14408, 67L, 8c/8u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82844328) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82844328(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t state = static_cast<int32_t>(LoadBE32(base + self + 720u));
  if (state > 0 && state <= 2) {
    ctx.r3.s64 = 1;
    return;
  }
  const int32_t mode = static_cast<int32_t>(LoadBE32(base + self + 564u));
  if (mode == 3 && state == 3) {
    const double f0 = static_cast<double>(LoadBEF32(base + self + 732u));
    const double f13 = static_cast<double>(LoadBEF32(base + self + 728u));
    const double diff = static_cast<double>(static_cast<float>(f0 - f13));
    const double thresh = static_cast<double>(LoadBEF32(base + 0x82077294u));
    if (!std::isnan(diff) && !std::isnan(thresh) && (diff < thresh)) {
      ctx.r3.s64 = 1;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_8284D9E0 (crackdown2_recomp.209.cpp:16451, 72L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8284D9E0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8284D9E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t str = self + 96u;
  StoreBE32(base + self + 0u, 0x8215BC40u);
  if (LoadBE32(base + self + 120u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + str + 4u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + str + 20u, 0u);
  StoreBE32(base + str + 24u, 15u);
  StoreBE8(base + str + 4u, 0u);
  StoreBE32(base + self + 0u, 0x8215BBF0u);
  ctx.r3.u64 = self_u64;
  sub_82F04768(ctx, base);
}

// sub_8289D350 (crackdown2_recomp.67.cpp:16006, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8289D350) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8289D350(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8289D3A0(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_828EDEB0 (crackdown2_recomp.248.cpp:16929, 56L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_828EDEB0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_828EDEB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint8_t arg = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  ctx.r3.u64 = self_u64;
  if (arg != 0) {
    ctx.r4.s64 = 1;
    ctx.r5.s64 = 1;
  } else {
    ctx.r4.u64 = LoadBE8(base + self + 48u);
    ctx.r5.s64 = 0;
  }
  sub_828EDD58(ctx, base);
  StoreBE8(base + self + 49u, arg);
}

// sub_829149E0 (crackdown2_recomp.153.cpp:17132, 75L, 8c/8u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_829149E0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_829149E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  if (LoadBE8(base + 0x838019DAu) == 0) {
    return;
  }
  const uint32_t obj = LoadBE32(base + 0x832BCBB8u + 4u);
  std::atomic_thread_fence(std::memory_order_seq_cst);
  StoreBE32(base + obj + 10888u, 0u);
  ctx.r3.s64 = static_cast<int32_t>(0x832B6094u);
  __imp__RtlEnterCriticalSection(ctx, base);
  StoreBE8(base + 0x837FA40Fu, 0u);
  ctx.r3.s64 = static_cast<int32_t>(0x832B6094u);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = LoadBE32(base + 0x832B60B8u + 4u);
  sub_82955DD0(ctx, base);
}

// sub_829267B8 (crackdown2_recomp.139.cpp:16955, 111L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_829267B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_829267B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t prev = LoadBE32(base + self + 13728u);
  ctx.r3.u64 = self_u64;
  ctx.r4.s64 = 502;
  ctx.r5.s64 = 128;
  sub_8226A0F0(ctx, base);
  uint32_t buf = ctx.r3.u32;
  if ((LoadBE8(base + self + 10941u) & 0x20u) != 0) {
    buf = LoadBE32(base + self + 16936u);
  } else {
    StoreBE32(base + self + 13728u, buf);
    const uint32_t page_off = (((buf >> 20) & 0xFFFu) + 512u) & 0x1000u;
    const uint32_t phys_low = buf & 0x1FFFFFFFu;
    StoreBE32(base + buf + 0u, 0u);
    const uint32_t phys_addr = (page_off + phys_low) + 0xC0000000u;
    if (prev == 0u) {
      const uint32_t head = LoadBE32(base + self + 13724u);
      StoreBE32(base + head + 112u, phys_addr);
    } else {
      StoreBE32(base + prev + 0u, phys_addr);
      const uint32_t cur = LoadBE32(base + self + 13732u);
      const uint32_t count = static_cast<uint32_t>(PpcSraw(cur - prev - 8u, 3));
      StoreBE32(base + prev + 4u, count);
    }
    ctx.r3.s64 = static_cast<int32_t>(phys_addr);
    ctx.r4.s64 = static_cast<int64_t>(static_cast<int32_t>(phys_addr)) + 2008;
    sub_82369278(ctx, base);
  }
  const uint32_t beg = buf + 8u;
  const uint32_t end = buf + 2008u;
  StoreBE32(base + self + 13732u, beg);
  StoreBE32(base + self + 13736u, end);
  ctx.r3.u64 = static_cast<uint64_t>(buf) + 8u;
}

// sub_829550F8 (crackdown2_recomp.8.cpp:17913, 6L, 8c/8u, leaf, imp)
REX_HOOK_RAW(sub_829550F8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_829550F8(ctx, base);
    return;
  }
  __imp__XamContentGetDeviceData(ctx, base);
}

// sub_82956BC0 (crackdown2_recomp.117.cpp:18379, 50L, 8c/8u, leaf, i64,imp,carry)
REX_HOOK_RAW(sub_82956BC0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82956BC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = 7;
  __imp__XamUserGetXUID(ctx, base);
  const int32_t hr = static_cast<int32_t>(ctx.r3.u32);
  if (hr >= 0) {
    ctx.r3.s64 = 0;
    return;
  }
  if ((static_cast<uint32_t>(hr) & 0x1FFF0000u) == 0x00070000u) {
    ctx.r3.u64 = static_cast<uint32_t>(hr) & 0xFFFFu;
    return;
  }
  ctx.r3.s64 = 1627;
}

// sub_82A65A50 (crackdown2_recomp.86.cpp:20302, 69L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82A65A50) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82A65A50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t val = ctx.r3.u32;
  sub_82B1A3F8(ctx, base);
  const uint64_t node_u64 = ctx.r3.u64;
  const uint32_t node = ctx.r3.u32;
  if (node == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.s64 = static_cast<int32_t>(0x82055000u);
    ctx.r5.s64 = static_cast<int32_t>(0x82058920u);
    ctx.r6.s64 = static_cast<int32_t>(0x82058930u);
    ctx.r7.s64 = 73;
    sub_82A625A0(ctx, base);
  }
  StoreBE32(base + node + 0u, val);
  StoreBE32(base + node + 8u, 0u);
  StoreBE32(base + node + 4u, 0u);
  ctx.r3.u64 = node_u64;
}

// sub_82A776B8 (crackdown2_recomp.132.cpp:20139, 115L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82A776B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82A776B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t tag = (LoadBE32(base + self + 8u) >> 7) & 0x7Fu;
  if (tag >= 1u && tag <= 102u) {
    ctx.r3.s64 = 1;
    return;
  }
  if (tag < 105u) {
    ctx.r3.s64 = 0;
    return;
  }
  if (tag <= 109u) {
    ctx.r3.s64 = 1;
    return;
  }
  if (tag == 117u) {
    const uint32_t page = self & 0xFFFFF000u;
    const uint32_t p0 = LoadBE32(base + page);
    ctx.r3.u64 = LoadBE32(base + p0 + 148u);
    ctx.r4.s64 = 117;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    sub_82A6ED98(ctx, base);
    const uint32_t p = ctx.r3.u32 + (self - 16u);
    if ((LoadBE32(base + p) & 0x7u) != 7u) {
      ctx.r3.s64 = 0;
      return;
    }
    const int32_t w1 = static_cast<int32_t>(LoadBE32(base + p + 4u));
    ctx.r3.s64 = (w1 == 2 || w1 == 3) ? 1 : 0;
    return;
  }
  ctx.r3.s64 = (tag == 123u) ? 1 : 0;
}

// sub_82AC7868 (crackdown2_recomp.90.cpp:19365, 14L, 8c/8u, leaf, i64)
REX_HOOK_RAW(sub_82AC7868) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82AC7868(ctx, base);
    return;
  }
  const uint32_t h = LoadBE16(base + ctx.r3.u32 + 14u);
  const uint32_t shift = (ctx.r4.u32 << 2) & 0xFFFCu;
  ctx.r3.u64 = PpcSrw(h, shift) & 0xFu;
}

// sub_82BA4788 (crackdown2_recomp.4.cpp:23782, 27L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BA4788) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BA4788(ctx, base);
    return;
  }
  uint32_t a = ctx.r3.u32;
  uint32_t b = ctx.r4.u32;
  for (;;) {
    const uint32_t ca = LoadBE8(base + a);
    const uint32_t cb = LoadBE8(base + b);
    const int32_t diff = static_cast<int32_t>(ca - cb);
    if (ca == 0u || diff != 0) {
      ctx.r3.s64 = diff;
      return;
    }
    ++a;
    ++b;
  }
}

// sub_82BABCB0 (crackdown2_recomp.172.cpp:23964, 68L, 8c/8u, leaf, i64)
REX_HOOK_RAW(sub_82BABCB0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BABCB0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE16(base + self + 6u, 1u);
  StoreBE32(base + self + 0u, 0x8207B610u);
  StoreBE32(base + self + 8u, 0x82074908u);
  StoreBE32(base + self + 12u, 0x8200094Cu);
  StoreBE32(base + self + 16u, 0x8207490Cu);
  StoreBE32(base + self + 20u, 0x82074908u);
}

// sub_82BCD258 (crackdown2_recomp.73.cpp:24118, 65L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82BCD258) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BCD258(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = ctx.r3.u32 + 268u;
  const uint32_t val = ctx.r4.u32;
  const uint32_t cap = LoadBE32(base + vec + 8u) & 0x3FFFFFFFu;
  const uint32_t len = LoadBE32(base + vec + 4u);
  if (len == cap) {
    ctx.r3.u64 = vec;
    ctx.r4.s64 = 4;
    sub_82BA4B18(ctx, base);
  }
  const uint32_t cur_len = LoadBE32(base + vec + 4u);
  const uint32_t data = LoadBE32(base + vec + 0u);
  StoreBE32(base + (data + (cur_len << 2)), val);
  StoreBE32(base + vec + 4u, LoadBE32(base + vec + 4u) + 1u);
}

// sub_82BD23C8 (crackdown2_recomp.187.cpp:23287, 98L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BD23C8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BD23C8(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t container = ctx.r4.u32;
  const uint32_t key = ctx.r5.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + container + 72u));
  if (count > 0) {
    const uint32_t vec = container + 68u;
    const uint32_t data = LoadBE32(base + vec + 0u);
    uint32_t elem = data;
    for (int32_t i = 0; i < count; ++i, elem += 16u) {
      if (LoadBE32(base + elem + 0u) == key) {
        const uint32_t off = static_cast<uint32_t>(i) << 4;
        const uint64_t saved_hi = LoadBE64(base + (data + off) + 8u);
        const int32_t new_count = static_cast<int32_t>(LoadBE32(base + vec + 4u) - 1u);
        StoreBE32(base + vec + 4u, static_cast<uint32_t>(new_count));
        if (i < new_count) {
          uint32_t cur_off = off;
          do {
            const uint32_t cur_data = LoadBE32(base + vec + 0u);
            ++i;
            const uint32_t dst = cur_data + cur_off;
            cur_off += 16u;
            const uint32_t src = dst + 16u;
            StoreBE64(base + dst + 0u, LoadBE64(base + src + 0u));
            StoreBE64(base + dst + 8u, LoadBE64(base + src + 8u));
          } while (i < static_cast<int32_t>(LoadBE32(base + vec + 4u)));
        }
        StoreBE64(base + out + 0u, saved_hi);
        return;
      }
    }
  }
  StoreBE64(base + out + 0u, 0ull);
}

// sub_82C42CC8 (crackdown2_recomp.32.cpp:26705, 57L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82C42CC8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C42CC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t arg_u64 = ctx.r4.u64;
  if (ctx.r4.u32 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = arg_u64;
  sub_828D25C8(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = arg_u64;
  sub_828D25C8(ctx, base);
  ctx.r3.s64 = (LoadBE8(base + ctx.r3.u32) == 95u) ? 1 : 0;
}

// sub_82C43418 (crackdown2_recomp.102.cpp:24939, 18L, 8c/8u, leaf, i64)
REX_HOOK_RAW(sub_82C43418) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C43418(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 8u, ctx.r4.u32);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 0u, 0x82080A30u);
}

// sub_82CDB740 (crackdown2_recomp.26.cpp:25995, 30L, 8c/8u, leaf, i64,imp)
REX_HOOK_RAW(sub_82CDB740) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82CDB740(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  ctx.r3.s64 = static_cast<int32_t>(0x832E1354u);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82CDF6F0 (crackdown2_recomp.69.cpp:26864, 105L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82CDF6F0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82CDF6F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t prev = ctx.r5.u32;
  const uint32_t head = LoadBE32(base + self + 0u);
  const uint32_t next = LoadBE32(base + node + 0u);
  if (node == head) {
    StoreBE32(base + self + 0u, next);
  } else {
    StoreBE32(base + prev + 0u, next);
  }
  if (node == LoadBE32(base + self + 4u)) {
    StoreBE32(base + self + 4u, prev);
  }
  const uint32_t pool_start = LoadBE32(base + self + 24u);
  bool outside = true;
  if (node >= pool_start) {
    const uint32_t cap = LoadBE32(base + self + 12u);
    const uint32_t pool_end = ((cap + (cap << 1)) << 2) + pool_start;
    if (node < pool_end) {
      outside = false;
    }
  }
  if (outside) {
    ctx.r3.u64 = LoadBE32(base + self + 28u);
    sub_82CBCB20(ctx, base);
  } else {
    StoreBE32(base + node + 0u, LoadBE32(base + self + 8u));
    StoreBE32(base + self + 8u, node);
  }
  StoreBE32(base + self + 20u, LoadBE32(base + self + 20u) - 1u);
}

// sub_82CF2758 (crackdown2_recomp.145.cpp:25956, 87L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82CF2758) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82CF2758(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 32u);
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t end = LoadBE32(base + obj + 40u);
  uint32_t cur = LoadBE32(base + obj + 36u);
  const uint32_t target = LoadBE32(base + obj + 52u);
  while (cur != end) {
    if (LoadBE32(base + cur + 0u) == target) {
      break;
    }
    cur += 16u;
  }
  const uint32_t found = (cur != end) ? (cur + 4u) : 0u;
  if (found == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  if ((LoadBE8(base + found + 8u) & 0x80u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x832E12A4u);
    ctx.r4.u64 = LoadBE32(base + obj + 48u);
    sub_82CE2178(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + found + 0u);
}

// sub_82CF7CA0 (crackdown2_recomp.78.cpp:25892, 54L, 8c/8u, leaf, i64)
REX_HOOK_RAW(sub_82CF7CA0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82CF7CA0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 44u, 0u);
  StoreBE32(base + self + 28u, 0xFFFFFFFFu);
  StoreBE32(base + self + 0u, 0x82096850u);
  StoreBE32(base + self + 24u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 48000u);
  StoreBE32(base + self + 40u, 73760u);
  const uint32_t f20 = LoadBE32(base + self + 20u) & 0x01FFFFFFu;
  StoreBE32(base + self + 4u, 0xFFFFFFFFu);
  StoreBE32(base + self + 8u, 0xFFFFFFFFu);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, f20);
}

// sub_82CFA770 (crackdown2_recomp.62.cpp:27120, 57L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82CFA770) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82CFA770(ctx, base);
    return;
  }
  uint32_t size = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  if (size < 1024u) {
    size = 1024u;
  }
  const uint32_t bucket = (size - 1u) >> 10;
  const uint32_t entry = 0x832E1458u + ((bucket + (bucket << 1)) << 2);
  const uint32_t count = LoadBE32(base + entry + 0u);
  if (count < 2u) {
    const uint32_t next_count = count + 1u;
    StoreBE32(base + entry + 0u, next_count);
    const uint32_t slot = entry + (next_count << 2);
    if (slot != 0u) {
      StoreBE32(base + slot + 0u, ptr);
      return;
    }
  }
  ctx.r3.u64 = LoadBE32(base + 0x83085B48u);
  sub_82CBCB20(ctx, base);
}

// sub_82D01BB0 (crackdown2_recomp.95.cpp:27467, 40L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D01BB0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82D01BB0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  for (;;) {
    const uint32_t node = LoadBE32(base + self + 0u);
    if (node == 0u) {
      return;
    }
    const uint32_t next = LoadBE32(base + node + 0u);
    const uint32_t tail = LoadBE32(base + self + 4u);
    StoreBE32(base + self + 0u, next);
    if (node == tail) {
      StoreBE32(base + self + 4u, 0u);
    }
    StoreBE32(base + node + 0u, LoadBE32(base + self + 8u));
    const uint32_t count = LoadBE32(base + self + 20u);
    StoreBE32(base + self + 8u, node);
    StoreBE32(base + self + 20u, count - 1u);
  }
}

// sub_82D22BC0 (crackdown2_recomp.114.cpp:24339, 61L, 8c/8u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82D22BC0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82D22BC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 0u);
  ctx.r3.u64 = obj;
  if (obj == 0u) {
    return;
  }
  const uint32_t vtbl = LoadBE32(base + obj + 0u);
  ctx.r4.s64 = 0;
  ctx.r5.u64 = frame.sp + 80u;
  ctx.r6.s64 = 0;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 232u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t val = LoadBE32(base + frame.sp + 80u);
  const uint32_t diff = 0xFFFFFFFEu - val;
  const uint32_t lz = (diff == 0u) ? 32u : static_cast<uint32_t>(__builtin_clz(diff));
  ctx.r3.u64 = (lz >> 5) & 1u;
}

// sub_82DA12B0 (crackdown2_recomp.203.cpp:27615, 61L, 8c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82DA12B0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DA12B0(ctx, base);
    return;
  }
  const uint32_t it = ctx.r3.u32;
  const uint32_t owner = LoadBE32(base + it + 0u);
  uint32_t idx = LoadBE32(base + it + 4u);
  const uint32_t arr = LoadBE32(base + owner + 0u);
  if (static_cast<int32_t>(idx) > static_cast<int32_t>(LoadBE32(base + arr + 4u))) {
    return;
  }
  ++idx;
  StoreBE32(base + it + 4u, idx);
  const uint32_t arr2 = LoadBE32(base + owner + 0u);
  if (idx > LoadBE32(base + arr2 + 4u)) {
    return;
  }
  for (;;) {
    uint32_t cur_idx = LoadBE32(base + it + 4u);
    const uint32_t cur_arr = LoadBE32(base + owner + 0u);
    const int32_t tag = static_cast<int32_t>(LoadBE32(base + (cur_arr + (cur_idx << 4)) + 8u));
    if (tag != -2) {
      return;
    }
    ++cur_idx;
    StoreBE32(base + it + 4u, cur_idx);
    const uint32_t next_idx = LoadBE32(base + it + 4u);
    const uint32_t cur_owner = LoadBE32(base + it + 0u);
    const uint32_t cur_arr2 = LoadBE32(base + cur_owner + 0u);
    if (next_idx > LoadBE32(base + cur_arr2 + 4u)) {
      return;
    }
  }
}

// sub_82DB2F78 (crackdown2_recomp.140.cpp:28290, 6L, 8c/8u, dir, )
REX_HOOK_RAW(sub_82DB2F78) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DB2F78(ctx, base);
    return;
  }
  sub_82F18020(ctx, base);
}

// ===== Wave 24 Part 3 (45 hooks) =====

// sub_82DB74D0 (crackdown2_recomp.227.cpp:27656, 72L, 8c/8u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82DB74D0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DB74D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  const uint32_t vtbl = LoadBE32(base + self);
  const uint32_t flags = LoadBE32(base + self + 140u);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = (flags >> 19) & 1u;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 260u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const int32_t res = ctx.r3.s32;
  if (res == -1) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = arg4;
    sub_82DB6F80(ctx, base);
  } else if (res == 1) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = arg4;
    sub_82255190(ctx, base);
  }
}

// sub_82E2FC98 (crackdown2_recomp.192.cpp:28831, 103L, 8c/8u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82E2FC98) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82E2FC98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t mode = static_cast<int32_t>(LoadBE32(base + self + 16u));
  if (mode == 1) {
    const uint32_t r11 = LoadBE32(base + self + 24u);
    const uint32_t r10 = LoadBE32(base + self + 20u);
    if (r11 != r10) {
      const uint32_t obj = LoadBE32(base + self + 8u);
      const uint32_t vtbl = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.r4.s64 = static_cast<int32_t>(r10 - r11);
      ctx.r5.s64 = 1;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 60u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      StoreBE64(base + self + 32u, ctx.r3.u64);
    }
    StoreBE32(base + self + 24u, 0u);
    StoreBE32(base + self + 20u, 0u);
  } else if (mode == 2) {
    const uint32_t obj = LoadBE32(base + self + 8u);
    const uint32_t buf = LoadBE32(base + self + 12u);
    const uint32_t len = LoadBE32(base + self + 20u);
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = buf;
    ctx.r5.u64 = len;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 36u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint64_t cur = LoadBE64(base + self + 32u);
    const uint64_t written = static_cast<uint64_t>(static_cast<int64_t>(ctx.r3.s32));
    StoreBE32(base + self + 20u, 0u);
    StoreBE64(base + self + 32u, written + cur);
  }
}

// sub_82E52200 (crackdown2_recomp.101.cpp:29124, 43L, 8c/8u, dir, i64)
REX_HOOK_RAW(sub_82E52200) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82E52200(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint64_t arg4 = ctx.r4.u64;
  sub_82E51610(ctx, base);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = arg4;
  sub_82E517F0(ctx, base);
}

// sub_82E594A0 (crackdown2_recomp.233.cpp:29153, 135L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82E594A0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82E594A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t delta_ms = LoadBE32(base + self + 92u);
  const uint32_t raw_ms = LoadBE32(base + self + 80u);
  const uint64_t raw_ticks = LoadBE64(base + self + 72u);
  const int64_t delta_s64 = static_cast<int64_t>(static_cast<int32_t>(delta_ms));
  const uint32_t raw_day = LoadBE32(base + self + 88u);
  const int32_t ms = static_cast<int32_t>(raw_ms - delta_ms);
  const uint32_t year_u32 = LoadBE32(base + self + 84u);
  constexpr int32_t kMsPerDay = 86400000;
  StoreBE32(base + self + 56u, static_cast<uint32_t>(ms));
  StoreBE64(base + self + 48u, raw_ticks - static_cast<uint64_t>(delta_s64));
  StoreBE32(base + self + 64u, raw_day);
  StoreBE32(base + self + 60u, year_u32);
  if (ms >= kMsPerDay || ms < 0) {
    const int32_t shifted = static_cast<int32_t>(static_cast<uint32_t>(ms) + 864000000u);
    const int32_t day_delta = (shifted / kMsPerDay) - 10;
    const int32_t day = static_cast<int32_t>(raw_day + static_cast<uint32_t>(day_delta));
    const uint32_t prod = static_cast<uint32_t>(day_delta) * static_cast<uint32_t>(kMsPerDay);
    StoreBE32(base + self + 64u, static_cast<uint32_t>(day));
    StoreBE32(base + self + 56u, static_cast<uint32_t>(ms) - prod);
    ctx.r3.u64 = year_u32;
    sub_82E59348(ctx, base);
    const uint32_t is_leap = ctx.r3.u32 & 0xFFu;
    const uint32_t clz = (is_leap == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(is_leap)));
    const int32_t days_in_year = static_cast<int32_t>((((clz >> 5) & 1u) ^ 1u) + 365u);
    if (day >= days_in_year) {
      StoreBE32(base + self + 60u, year_u32 + 1u);
      StoreBE32(base + self + 64u, static_cast<uint32_t>(day) - static_cast<uint32_t>(days_in_year));
    } else if (day < 0) {
      const int64_t prev_year = static_cast<int64_t>(year_u32) - 1;
      StoreBE32(base + self + 60u, static_cast<uint32_t>(prev_year));
      ctx.r3.s64 = prev_year;
      sub_82E59348(ctx, base);
      const uint32_t prev_ret = ctx.r3.u32 & 0xFFu;
      StoreBE32(base + self + 64u, prev_ret + static_cast<uint32_t>(day));
    }
  }
}

// sub_82E74DF0 (crackdown2_recomp.107.cpp:30798, 92L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82E74DF0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82E74DF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 4u, 1u);
  StoreBE32(base + self + 0u, 0x820C781Cu);
  ctx.r3.u64 = LoadBE32(base + 0x832EBA64u);
  ctx.r4.s64 = 124;
  ctx.r5.s64 = 0;
  sub_82D983F8(ctx, base);
  uint32_t buf = 0u;
  if (ctx.r3.u32 != 0u) {
    ctx.r4.s64 = 8184;
    sub_82E82E58(ctx, base);
    buf = ctx.r3.u32;
  }
  StoreBE32(base + self + 8u, buf);
  ctx.r3.u64 = self64 + 12u;
  sub_82E7FB50(ctx, base);
  ctx.r3.u64 = self64 + 68u;
  sub_82E75C60(ctx, base);
  ctx.r3.u64 = self64 + 108u;
  sub_82E75950(ctx, base);
  StoreBE8(base + self + 132u, 0u);
  StoreBE8(base + self + 133u, 0u);
  ctx.r3.u64 = self64;
}

// sub_82F092F8 (crackdown2_recomp.186.cpp:31353, 50L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82F092F8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F092F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p12 = LoadBE32(base + self + 12u);
  if (p12 != 0u) {
    ctx.r3.u64 = p12;
    sub_82F089C0(ctx, base);
  }
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  ctx.r3.u64 = LoadBE32(base + self + 0u);
  sub_82F089C0(ctx, base);
}

// sub_82F16750 (crackdown2_recomp.173.cpp:29468, 79L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82F16750) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F16750(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t val = ctx.r3.u32;
  if (LoadBE32(base + 0x837349ACu) == 0u) {
    ctx.r3.u64 = 0x82F166F0u;
    sub_82F17DC8(ctx, base);
    if (ctx.r3.s32 != 0) {
      sub_82F18670(ctx, base);
    }
  }
  ctx.r3.s64 = 8;
  sub_8264DDA0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) {
    const uint32_t head = LoadBE32(base + 0x837349ACu);
    StoreBE32(base + node + 4u, val);
    StoreBE32(base + node + 0u, head);
  }
  StoreBE32(base + 0x837349ACu, node);
}

// sub_82F1B198 (crackdown2_recomp.80.cpp:32795, 94L, 8c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82F1B198) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F1B198(ctx, base);
    return;
  }
  const uint64_t orig_r30 = ctx.r30.u64;
  const uint64_t orig_r31 = ctx.r31.u64;
  const uint64_t arg64 = ctx.r3.u64;
  const uint32_t arg = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 112);
  StoreBE64(base + frame.saved_r1 - 24u, orig_r30);
  StoreBE64(base + frame.saved_r1 - 16u, orig_r31);
  ctx.r30.u64 = arg64;
  ctx.r31.u64 = frame.sp;
  StoreBE32(base + frame.sp + 132u, arg);
  sub_82F1CE40(ctx, base);
  if (arg == ctx.r3.u32 + 32u) {
    ctx.r3.s64 = 0;
  } else {
    sub_82F1CE40(ctx, base);
    if (arg == ctx.r3.u32 + 64u) {
      ctx.r3.s64 = 0;
    } else if (arg == 0u) {
      ctx.r3.s64 = 0;
      sub_82F1AFB8(ctx, base);
    } else {
      ctx.r3.u64 = arg64;
      sub_82F1CE90(ctx, base);
      ctx.r3.u64 = arg64;
      sub_82F1AF38(ctx, base);
      StoreBE32(base + frame.sp + 80u, ctx.r3.u32);
      ctx.r12.u64 = frame.saved_r1;
      ctx.r31.u64 = frame.sp;
      sub_82F1B254(ctx, base);
      ctx.r3.u64 = LoadBE32(base + frame.sp + 80u);
    }
  }
  ctx.r30.u64 = LoadBE64(base + frame.saved_r1 - 24u);
  ctx.r31.u64 = LoadBE64(base + frame.saved_r1 - 16u);
}

// sub_82F1BBB8 (crackdown2_recomp.186.cpp:31562, 31L, 8c/8u, leaf, fp,i64)
REX_HOOK_RAW(sub_82F1BBB8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F1BBB8(ctx, base);
    return;
  }
  ctx.f1.u64 = (ctx.f1.u64 & 0x7FFFFFFFFFFFFFFFULL) | (ctx.f2.u64 & 0x8000000000000000ULL);
}

// sub_82F40DB8 (crackdown2_recomp.11.cpp:29719, 6L, 8c/8u, dir, )
REX_HOOK_RAW(sub_82F40DB8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F40DB8(ctx, base);
    return;
  }
  sub_82F47780(ctx, base);
}

// sub_825E97B8 (crackdown2_recomp.77.cpp:9842, 163L, 8c/7u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_825E97B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_825E97B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t p64 = LoadBE32(base + self + 64u);
  StoreBEF32(base + p64 + 928u, LoadBEF32(base + 0x8382F350u));
  const uint32_t p68 = LoadBE32(base + self + 68u);
  if (p68 == 0u) {
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + self + 240u)) != 1) {
    return;
  }
  const uint32_t obj = LoadBE32(base + self + 64u);
  if ((LoadBE8(base + obj + 943u) & 0x10u) != 0u) {
    return;
  }
  if (LoadBE8(base + obj + 972u) != 3u) {
    return;
  }
  const uint32_t idx = LoadBE16(base + p68);
  const uint32_t off = ((idx + ((idx << 2) | (idx >> 30))) << 2) & 0xFFFFFFFCu;
  const uint32_t mgr = LoadBE32(base + LoadBE32(base + 0x83800BC4u));
  const uint32_t arr = LoadBE32(base + mgr + 204u);
  ctx.r3.u64 = arr + off;
  ctx.r4.s64 = 2;
  sub_825EFE70(ctx, base);
  if (LoadBE8(base + LoadBE32(base + 0x83800BC8u) + 0x0006310Cu) != 0u) {
    constexpr uint32_t kRing = 0x83742210u;
    const uint32_t pos = LoadBE32(base + kRing + 4u);
    const uint32_t byte_off = (pos << 2) & 0xFFFFFFFCu;
    StoreBE8(base + kRing + 14u + byte_off, 2u);
    StoreBE16(base + kRing + 12u + byte_off, static_cast<uint16_t>(idx));
    const uint32_t pos2 = LoadBE32(base + kRing + 4u);
    const uint32_t cnt = LoadBE32(base + kRing + 0u);
    StoreBE32(base + kRing + 0u, cnt + 1u);
    const uint32_t next_pos = pos2 + 1u;
    StoreBE32(base + kRing + 4u, next_pos);
    if (next_pos >= 32768u) {
      StoreBE32(base + kRing + 4u, 0u);
    }
  }
  ctx.r3.u64 = self64;
  sub_82292300(ctx, base);
  const uint32_t obj2 = LoadBE32(base + self + 64u);
  StoreBE8(base + obj2 + 943u, static_cast<uint8_t>(LoadBE8(base + obj2 + 943u) | 16u));
}

// sub_826D5020 (crackdown2_recomp.226.cpp:11646, 43L, 8c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_826D5020) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826D5020(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t end = LoadBE32(base + self + 5136u);
  const int32_t diff = static_cast<int32_t>(end - (self + 5136u) - 16u);
  const int32_t count = diff / 136;
  if (count > idx) {
    const uint32_t entry = self + static_cast<uint32_t>(ctx.r4.u32 * 136u);
    const uint32_t ptr = LoadBE32(base + entry + 5276u);
    if (ptr != 0u && ptr != 28u) {
      ctx.r3.u64 = entry + 5152u;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_826DFBE8 (crackdown2_recomp.18.cpp:11653, 50L, 8c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_826DFBE8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_826DFBE8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t p80 = LoadBE32(base + self + 80u);
  if (p80 != 0u && p80 != 28u) {
    ctx.r3.s64 = 2;
    return;
  }
  const uint32_t p64 = LoadBE32(base + self + 64u);
  if (p64 != 0u && p64 != 28u) {
    const uint32_t flag = LoadBE8(base + self + 88u);
    const uint32_t clz = (flag == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(flag)));
    ctx.r3.s64 = static_cast<int64_t>((((clz >> 5) & 1u) ^ 1u) + 1u);
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82947BC0 (crackdown2_recomp.33.cpp:16900, 57L, 8c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82947BC0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82947BC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t bit = ctx.r4.u32;
  ctx.r4.u64 = ctx.r5.u64;
  sub_8294B860(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + ctx.r3.u32)) == 0) {
    const uint8_t cur = LoadBE8(base + self + 6u);
    StoreBE8(base + self + 6u, static_cast<uint8_t>(PpcSlw(1u, bit) | cur));
    ctx.r3.s64 = 0;
  }
}

// sub_82964978 (crackdown2_recomp.100.cpp:18343, 43L, 8c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82964978) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82964978(ctx, base);
    return;
  }
  constexpr uint32_t kTable = 0x82022610u;
  const uint32_t end = LoadBE32(base + 0x830657BCu);
  const int32_t key = ctx.r3.s32;
  uint32_t cur = kTable + 40u;
  while (cur < end) {
    if (static_cast<int32_t>(LoadBE32(base + cur)) == key) {
      ctx.r3.u64 = cur;
      return;
    }
    cur += 36u;
  }
  ctx.r3.u64 = kTable;
}

// sub_82B39EC0 (crackdown2_recomp.3.cpp:20691, 101L, 8c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82B39EC0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82B39EC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint64_t obj64 = ctx.r4.u64;
  const uint32_t obj = ctx.r4.u32;
  const uint64_t idx64 = ctx.r5.u64;
  const uint64_t arg6 = ctx.r6.u64;
  const uint32_t arr = LoadBE32(base + obj + 12u);
  const uint32_t kind = LoadBE32(base + arr + ctx.r5.u32 * 40u) & 7u;
  if (kind == 1u) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = obj64;
    ctx.r5.u64 = idx64;
    sub_82B39B00(ctx, base);
  } else if (kind == 2u || kind == 4u) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = obj64;
    ctx.r5.u64 = LoadBE32(base + obj + 564u);
    ctx.r6.u64 = idx64;
    ctx.r7.u64 = arg6;
    sub_82B34580(ctx, base);
  } else if (kind == 3u) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = obj64;
    ctx.r5.u64 = idx64;
    sub_82B39008(ctx, base);
  } else {
    ctx.r3.u64 = obj64;
    ctx.r4.s64 = 4800;
    sub_82A5BF70(ctx, base);
    ctx.r4.u64 = ctx.r3.u64;
    ctx.r5.u64 = idx64;
    ctx.r3.u64 = self64;
    sub_82B39008(ctx, base);
  }
  ctx.r3.u64 = self64;
}

// sub_82B504B8 (crackdown2_recomp.191.cpp:22138, 44L, 8c/7u, dir, i64)
REX_HOOK_RAW(sub_82B504B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82B504B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + self + 172u);
  ctx.r4.s64 = 18;
  ctx.r5.s64 = 0;
  sub_82B5F8E8(ctx, base);
  StoreBE8(base + self + 2072u, 1u);
  StoreBE32(base + self + 2076u, LoadBE32(base + ctx.r3.u32 + 16u));
}

// sub_82BA9738 (crackdown2_recomp.197.cpp:23998, 53L, 8c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BA9738) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BA9738(ctx, base);
    return;
  }
  const uint32_t head = ctx.r3.u32;
  const uint32_t index = ctx.r4.u32;
  uint32_t total = LoadBE32(base + head + 28u);
  uint32_t node = LoadBE32(base + head + 4u);
  while (node != 0u) {
    total += LoadBE32(base + node + 28u);
    node = LoadBE32(base + node + 4u);
  }
  int32_t rem = static_cast<int32_t>(index - total);
  node = head;
  while (true) {
    rem = static_cast<int32_t>(static_cast<uint32_t>(rem) + LoadBE32(base + node + 28u));
    if (rem >= 0) {
      ctx.r3.u64 = LoadBE32(base + node + 24u) + static_cast<uint32_t>(rem) * 20u;
      return;
    }
    node = LoadBE32(base + node + 4u);
    if (node == 0u) {
      ctx.r3.u64 = LoadBE32(base + head + 24u);
      return;
    }
  }
}

// sub_82BE3680 (crackdown2_recomp.20.cpp:24911, 100L, 8c/7u, leaf, fp,i64)
REX_HOOK_RAW(sub_82BE3680) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BE3680(ctx, base);
    return;
  }
  const uint64_t ay_bits = ctx.f1.u64 & 0x7FFFFFFFFFFFFFFFULL;
  const uint64_t ax_bits = ctx.f2.u64 & 0x7FFFFFFFFFFFFFFFULL;
  double ay = 0.0;
  double ax = 0.0;
  std::memcpy(&ay, &ay_bits, sizeof(ay));
  std::memcpy(&ax, &ax_bits, sizeof(ax));
  const double eps = static_cast<double>(LoadBEF32(base + 0x8207A490u));
  double res = 0.0;
  if (ay > ax) {
    const double den = static_cast<double>(static_cast<float>(ay + eps));
    const double c1 = static_cast<double>(LoadBEF32(base + 0x8207A4A0u));
    const double c2 = static_cast<double>(LoadBEF32(base + 0x8207A49Cu));
    const double t = static_cast<double>(static_cast<float>(ax / den));
    const double t2 = static_cast<double>(static_cast<float>(t * t));
    const double t3 = static_cast<double>(static_cast<float>(t2 * t));
    const double p1 = static_cast<double>(static_cast<float>(-std::fma(t2, c1, -t)));
    const double p2 = static_cast<double>(static_cast<float>(-std::fma(t3, c2, -p1)));
    const double half_pi = static_cast<double>(LoadBEF32(base + 0x8205ABC8u));
    res = static_cast<double>(static_cast<float>(half_pi - p2));
  } else {
    const double den = static_cast<double>(static_cast<float>(ax + eps));
    const double c1 = static_cast<double>(LoadBEF32(base + 0x8207A4A0u));
    const double c2 = static_cast<double>(LoadBEF32(base + 0x8207A49Cu));
    const double t = static_cast<double>(static_cast<float>(ay / den));
    const double t2 = static_cast<double>(static_cast<float>(t * t));
    const double t3 = static_cast<double>(static_cast<float>(t2 * t));
    const double p1 = static_cast<double>(static_cast<float>(-std::fma(t2, c1, -t)));
    res = static_cast<double>(static_cast<float>(-std::fma(t3, c2, -p1)));
  }
  const double zero_val = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (ctx.f2.f64 < zero_val) {
    const double pi_val = static_cast<double>(LoadBEF32(base + 0x8207A494u));
    res = static_cast<double>(static_cast<float>(pi_val - res));
  }
  uint64_t out_bits = 0;
  std::memcpy(&out_bits, &res, sizeof(out_bits));
  if (ctx.f1.f64 < zero_val) {
    out_bits ^= 0x8000000000000000ULL;
  }
  ctx.f1.u64 = out_bits;
}

// sub_82C40410 (crackdown2_recomp.245.cpp:23376, 42L, 8c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C40410) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C40410(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  int32_t count = static_cast<int32_t>(LoadBE32(base + self + 4u));
  if (count <= 0) {
    return;
  }
  int32_t i = 0;
  uint32_t off = 0u;
  do {
    const uint32_t elem = LoadBE32(base + LoadBE32(base + self + 8u) + off);
    if (elem != 0u) {
      StoreBE8(base + elem + 4u, 0u);
    }
    count = static_cast<int32_t>(LoadBE32(base + self + 4u));
    i = static_cast<int32_t>(static_cast<uint32_t>(i) + 1u);
    off += 4u;
  } while (i < count);
}

// sub_82D97680 (crackdown2_recomp.78.cpp:27468, 67L, 8c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82D97680) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82D97680(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self + 4u);
  if (count == 1u) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = self64;
    ctx.r5.s64 = 0;
    sub_82E85EA8(ctx, base);
  } else {
    const uint32_t data = LoadBE32(base + self + 0u);
    const uint32_t dst = data + ((idx << 2) & 0xFFFFFFFCu);
    const uint32_t rem = count - idx - 1u;
    ctx.r3.u64 = dst;
    ctx.r4.u64 = dst + 4u;
    ctx.r5.u64 = (rem << 2) & 0xFFFFFFFCu;
    sub_82F1E480(ctx, base);
    StoreBE32(base + self + 4u, LoadBE32(base + self + 4u) - 1u);
  }
}

// sub_82DADCE0 (crackdown2_recomp.142.cpp:29154, 52L, 8c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82DADCE0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DADCE0(ctx, base);
    return;
  }
  const uint32_t root = ctx.r4.u32;
  uint32_t link_addr = root + 16u;
  uint32_t node = LoadBE32(base + link_addr);
  if (node == 0u) {
    link_addr = root + 12u;
    node = LoadBE32(base + link_addr);
  }
  while (node != 0u) {
    uint32_t next_link = node + 16u;
    if (LoadBE32(base + next_link) == 0u) {
      next_link = node + 12u;
      if (LoadBE32(base + next_link) == 0u) {
        StoreBE32(base + link_addr, 0u);
        break;
      }
    }
    link_addr = next_link;
    node = LoadBE32(base + next_link);
  }
  ctx.r5.u64 = node;
  sub_82DADC58(ctx, base);
}

// sub_82DADE18 (crackdown2_recomp.170.cpp:28407, 52L, 8c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82DADE18) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DADE18(ctx, base);
    return;
  }
  const uint32_t root = ctx.r4.u32;
  uint32_t link_addr = root + 28u;
  uint32_t node = LoadBE32(base + link_addr);
  if (node == 0u) {
    link_addr = root + 24u;
    node = LoadBE32(base + link_addr);
  }
  while (node != 0u) {
    uint32_t next_link = node + 28u;
    if (LoadBE32(base + next_link) == 0u) {
      next_link = node + 24u;
      if (LoadBE32(base + next_link) == 0u) {
        StoreBE32(base + link_addr, 0u);
        break;
      }
    }
    link_addr = next_link;
    node = LoadBE32(base + next_link);
  }
  ctx.r5.u64 = node;
  sub_82DADD38(ctx, base);
}

// sub_82DB09F8 (crackdown2_recomp.234.cpp:27271, 99L, 8c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB09F8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DB09F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4_64 = ctx.r4.u64;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t tbl_off = ((arg4 << 15) | (arg4 >> 17)) & 0x7FF8u;
  const uint32_t tbl = LoadBE32(base + 0x832F4E9Cu);
  const uint32_t bucket = LoadBE32(base + tbl_off + tbl + 4u);
  uint32_t item = 0u;
  if (bucket != 0u) {
    const uint32_t slot = ((arg4 << 22) | (arg4 >> 10)) & 0x3FCu;
    item = LoadBE32(base + slot + bucket);
  }
  const uint32_t sz = (arg5 < 16u) ? 16u : arg5;
  const uint32_t align_mask = LoadBE32(base + self + 20u);
  ctx.r3.u64 = self64 + 16u;
  ctx.r4.u64 = item;
  ctx.r5.u64 = arg4_64;
  ctx.r6.u64 = (align_mask + sz) & ~align_mask;
  sub_82E2E8E8(ctx, base);
  const uint32_t ref = LoadBE32(base + item + 16u) - 1u;
  StoreBE32(base + item + 16u, ref);
  if (ref == 0u) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = item;
    sub_82DB0870(ctx, base);
  }
}

// sub_82EC2A18 (crackdown2_recomp.48.cpp:28589, 8L, 8c/7u, leaf, i64)
REX_HOOK_RAW(sub_82EC2A18) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82EC2A18(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 24u);
}

// sub_82F015B8 (crackdown2_recomp.64.cpp:32775, 43L, 8c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82F015B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F015B8(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  uint32_t node = LoadBE32(base + ctx.r4.u32);
  const uint32_t sentinel = LoadBE32(base + 0x833E3E74u);
  if (node != sentinel) {
    node = LoadBE32(base + node);
    while (node != 0u) {
      if (LoadBE32(base + node + 8u) == key) {
        ctx.r3.s64 = 1;
        return;
      }
      node = LoadBE32(base + node);
    }
  }
  ctx.r3.s64 = 0;
}

// sub_823E31A0 (crackdown2_recomp.84.cpp:4082, 64L, 8c/6u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_823E31A0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E31A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t endian_a = LoadBE32(base + self + 8u);
  const uint32_t endian_b = LoadBE32(base + self + 12u);
  StoreBEF32(base + frame.sp + 124u, static_cast<float>(ctx.f1.f64));
  if (endian_a != endian_b) {
    const uint8_t b0 = LoadBE8(base + frame.sp + 124u);
    const uint8_t b1 = LoadBE8(base + frame.sp + 125u);
    const uint8_t b2 = LoadBE8(base + frame.sp + 126u);
    const uint8_t b3 = LoadBE8(base + frame.sp + 127u);
    StoreBE8(base + frame.sp + 127u, b0);
    StoreBE8(base + frame.sp + 124u, b3);
    StoreBE8(base + frame.sp + 126u, b1);
    StoreBE8(base + frame.sp + 125u, b2);
  }
  ctx.r3.u64 = LoadBE32(base + self + 4u);
  ctx.r4.u64 = frame.sp + 124u;
  ctx.r5.s64 = 4;
  ctx.r6.u64 = frame.sp + 80u;
  ctx.r7.s64 = 0;
  sub_82955FC0(ctx, base);
}

// sub_823F2DB0 (crackdown2_recomp.57.cpp:4725, 132L, 8c/6u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_823F2DB0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823F2DB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const uint8_t orig_b = LoadBE8(base + self + 1244u);
  const uint8_t packed = static_cast<uint8_t>(
      (orig_b & 0x01u) |
      (((val >> 0) & 1u) << 7) |
      (((val >> 1) & 1u) << 6) |
      (((val >> 2) & 1u) << 5) |
      (((val >> 3) & 1u) << 4) |
      (((val >> 4) & 1u) << 3) |
      (((val >> 5) & 1u) << 2) |
      (((val >> 6) & 1u) << 1));
  const float f13 = LoadBEF32(base + 0x830BCFE4u);
  const float f0 = LoadBEF32(base + 0x820F75DCu);
  StoreBE32(base + self + 1228u, arg4);
  StoreBEF32(base + self + 1232u, f13);
  StoreBE8(base + self + 1244u, packed);
  StoreBEF32(base + self + 1236u, f0);
  StoreBEF32(base + self + 1240u, f0);
  const uint32_t owner_raw = LoadBE32(base + self + 136u);
  const uint32_t owner = (owner_raw != 0u) ? (owner_raw - 28u) : 0u;
  ctx.r3.u64 = owner + 5424u + 352u;
  ctx.r4.u64 = self + 1200u;
  sub_824DFD90(ctx, base);
  const uint8_t flags = LoadBE8(base + owner + 6943u);
  StoreBE8(base + owner + 6943u, static_cast<uint8_t>((flags & 175u) | 64u));
}

// sub_8248AB08 (crackdown2_recomp.206.cpp:6142, 77L, 8c/6u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_8248AB08) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8248AB08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + self + 280u);
  if (p == 0u) {
    return;
  }
  StoreBE32(base + p + 116u, LoadBE32(base + p + 116u) | 16u);
  StoreBEF32(base + p + 88u, LoadBEF32(base + 0x830B7F40u));
  ctx.r3.u64 = LoadBE32(base + self + 280u);
  sub_8245C7A8(ctx, base);
  const uint32_t p2 = LoadBE32(base + self + 280u);
  const uint32_t ref = LoadBE32(base + p2 + 112u) - 1u;
  StoreBE32(base + p2 + 112u, ref);
  if (ref == 0u) {
    ctx.r3.u64 = p2;
    sub_8245C7F0(ctx, base);
  }
  StoreBE32(base + self + 280u, 0u);
}

// sub_82571CB8 (crackdown2_recomp.138.cpp:7902, 185L, 8c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82571CB8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82571CB8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 2304u, 0xFFFFFFFFu);
  StoreBE8(base + self + 2224u, 0u);
  const uint32_t n1 = self + 2228u;
  if (LoadBE32(base + self + 2240u) != 0u) {
    const uint32_t next = LoadBE32(base + n1 + 8u);
    const uint32_t prev = LoadBE32(base + n1 + 4u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t prev2 = LoadBE32(base + n1 + 4u);
    const uint32_t next2 = LoadBE32(base + n1 + 8u);
    StoreBE32(base + prev2 + 8u, next2);
  }
  StoreBE32(base + n1 + 12u, 0u);
  const uint32_t n2 = self + 2244u;
  if (LoadBE32(base + self + 2256u) != 0u) {
    const uint32_t next = LoadBE32(base + n2 + 8u);
    const uint32_t prev = LoadBE32(base + n2 + 4u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t prev2 = LoadBE32(base + n2 + 4u);
    const uint32_t next2 = LoadBE32(base + n2 + 8u);
    StoreBE32(base + prev2 + 8u, next2);
  }
  StoreBE32(base + n2 + 12u, 0u);
  const uint32_t p24 = LoadBE32(base + self + 24u);
  const uint32_t p32 = LoadBE32(base + p24 + 32u);
  int32_t count = static_cast<int32_t>(LoadBE32(base + p32 + 12u));
  if (count <= 0) {
    return;
  }
  int32_t i = 0;
  uint32_t off = 0u;
  do {
    const uint32_t a = LoadBE32(base + self + 24u);
    const uint32_t arr = LoadBE32(base + a + 8u);
    const uint32_t item = LoadBE32(base + arr + off);
    StoreBE16(base + item + 46u, 5u);
    const uint32_t b = LoadBE32(base + self + 24u);
    const uint32_t c = LoadBE32(base + b + 32u);
    count = static_cast<int32_t>(LoadBE32(base + c + 12u));
    i = static_cast<int32_t>(static_cast<uint32_t>(i) + 1u);
    off += 4u;
  } while (i < count);
}

// sub_8264E6B8 (crackdown2_recomp.18.cpp:10216, 69L, 8c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_8264E6B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8264E6B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t str = ctx.r3.u32;
  sub_8264E5A8(ctx, base);
  const uint32_t p16 = LoadBE32(base + ctx.r3.u32 + 16u);
  const uint32_t p0 = LoadBE32(base + p16);
  const uint32_t vtbl = LoadBE32(base + p0);
  const int32_t mult = static_cast<int32_t>(LoadBE32(base + vtbl + 16u));
  uint64_t hash64 = 0u;
  uint32_t p = str;
  int32_t ch = static_cast<int8_t>(LoadBE8(base + p));
  while (ch != 0) {
    const int64_t prod = static_cast<int64_t>(static_cast<int32_t>(hash64)) * static_cast<int64_t>(mult);
    hash64 = static_cast<uint64_t>(prod) + static_cast<uint64_t>(static_cast<int64_t>(ch));
    ++p;
    ch = static_cast<int8_t>(LoadBE8(base + p));
  }
  ctx.r4.u64 = hash64;
  sub_8264E728(ctx, base);
}

// sub_82936F10 (crackdown2_recomp.218.cpp:15719, 87L, 8c/6u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82936F10) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82936F10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (self == 0u) {
    ctx.r3.s64 = -2;
    return;
  }
  const uint32_t p28 = LoadBE32(base + self + 28u);
  if (p28 == 0u) {
    ctx.r3.s64 = -2;
    return;
  }
  const uint32_t fn = LoadBE32(base + self + 36u);
  if (fn == 0u) {
    ctx.r3.s64 = -2;
    return;
  }
  const uint32_t p52 = LoadBE32(base + p28 + 52u);
  if (p52 != 0u) {
    ctx.r3.u64 = LoadBE32(base + self + 40u);
    ctx.r4.u64 = p52;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  const uint32_t fn2 = LoadBE32(base + self + 36u);
  ctx.r4.u64 = LoadBE32(base + self + 28u);
  ctx.r3.u64 = LoadBE32(base + self + 40u);
  ctx.ctr.u64 = fn2;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE32(base + self + 28u, 0u);
  ctx.r3.s64 = 0;
}

// sub_8294ADF8 (crackdown2_recomp.35.cpp:18347, 76L, 8c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_8294ADF8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8294ADF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t thresh = ctx.r4.u32;
  uint32_t node = LoadBE32(base + self + 72u);
  while (node != 0u) {
    const uint32_t p8 = LoadBE32(base + node + 8u);
    if (p8 < thresh) {
      break;
    }
    StoreBE32(base + node + 12u, LoadBE32(base + p8 + 0u));
    StoreBE32(base + node + 16u, LoadBE32(base + p8 + 4u));
    const uint32_t next = LoadBE32(base + node + 0u);
    StoreBE32(base + node + 8u, node + 12u);
    StoreBE32(base + self + 72u, next);
    ctx.r3.u64 = self64;
    ctx.r4.u64 = node;
    ctx.r5.s64 = 10;
    sub_82947B18(ctx, base);
    node = LoadBE32(base + self + 72u);
  }
}

// sub_829B7D50 (crackdown2_recomp.53.cpp:17787, 130L, 8c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_829B7D50) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_829B7D50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t node = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  if (node != 0u) {
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 1;
    sub_829B7C68(ctx, base);
    if (ctx.r3.s32 >= 0) {
      ctx.r3.s64 = 0;
      return;
    }
    if (LoadBE32(base + node + 0u) == 9u) {
      const uint32_t str = LoadBE32(base + node + 8u);
      auto cmp_str = [&](uint32_t a, uint32_t b) -> int32_t {
        while (true) {
          const uint32_t ca = LoadBE8(base + a);
          const uint32_t cb = LoadBE8(base + b);
          const int32_t diff = static_cast<int32_t>(ca - cb);
          if (ca == 0u || diff != 0) {
            return diff;
          }
          ++a;
          ++b;
        }
      };
      if (cmp_str(str, 0x820FEDA4u) == 0) {
        StoreBE32(base + out_ptr, 1u);
        ctx.r3.s64 = 0;
        return;
      }
      if (cmp_str(str, 0x820FED9Cu) == 0) {
        StoreBE32(base + out_ptr, 0u);
        ctx.r3.s64 = 0;
        return;
      }
    }
  }
  ctx.r3.u64 = 0xFFFFFFFF80004005ULL;
}

// sub_82A6A780 (crackdown2_recomp.110.cpp:22368, 74L, 8c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82A6A780) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82A6A780(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint64_t key64 = ctx.r4.u64;
  if (ctx.r3.u32 == 0u) {
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82059518u;
    ctx.r6.u64 = 0x82059528u;
    ctx.r7.s64 = 662;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = self64;
  ctx.r4.u64 = key64;
  sub_82A6A4B0(ctx, base);
  ctx.r3.u64 = (ctx.r3.u32 != 0u) ? LoadBE32(base + ctx.r3.u32 + 4u) : 0u;
}

// sub_82BD3030 (crackdown2_recomp.26.cpp:23174, 137L, 8c/6u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82BD3030) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BD3030(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const int32_t mode = ctx.r4.s32;
  const uint32_t cur = LoadBE32(base + self + 100u);
  if (cur != 0u) {
    const uint32_t vtbl = LoadBE32(base + cur);
    ctx.r3.u64 = cur;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 16u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (ctx.r3.s32 == mode) {
      return;
    }
  }
  if (mode == 1) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = 0x83083F1Cu;
    sub_82BD13B0(ctx, base);
  } else if (mode == 2) {
    const uint32_t alloc = LoadBE32(base + 0x832CFB18u);
    const uint32_t vtbl = LoadBE32(base + alloc);
    ctx.r3.u64 = alloc;
    ctx.r4.s64 = 112;
    ctx.r5.s64 = 40;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 16u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE16(base + ctx.r3.u32 + 4u, 112u);
    sub_82BDA178(ctx, base);
    const uint64_t obj64 = ctx.r3.u64;
    const uint32_t obj = ctx.r3.u32;
    ctx.r3.u64 = self64;
    ctx.r4.u64 = obj64;
    sub_82BD13B0(ctx, base);
    if (LoadBE16(base + obj + 4u) != 0u) {
      const int16_t ref = static_cast<int16_t>(static_cast<uint16_t>(LoadBE16(base + obj + 6u) - 1u));
      StoreBE16(base + obj + 6u, static_cast<uint16_t>(ref));
      if (ref == 0) {
        const uint32_t obj_vtbl = LoadBE32(base + obj);
        ctx.r3.u64 = obj64;
        ctx.r4.s64 = 1;
        ctx.ctr.u64 = LoadBE32(base + obj_vtbl);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
    }
  }
}

// sub_82C3BE88 (crackdown2_recomp.244.cpp:24626, 74L, 8c/6u, ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82C3BE88) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C3BE88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 80u) != 0u) {
    return;
  }
  const uint32_t fn = LoadBE32(base + 0x83084AC0u);
  double val = 0.0;
  if (fn != 0u) {
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    val = ctx.f1.f64;
  } else {
    val = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  }
  const double limit = static_cast<double>(LoadBEF32(base + self + 28u));
  if (val > limit) {
    StoreBE8(base + self + 80u, 1u);
  }
}

// sub_82C3C030 (crackdown2_recomp.110.cpp:26161, 79L, 8c/6u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82C3C030) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C3C030(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t u_idx = ctx.r4.u32;
  ctx.r3.u64 = ctx.r5.u64;
  sub_82C3E028(ctx, base);
  const uint32_t res = ctx.r3.u32;
  if (idx < 0) {
    return;
  }
  if (u_idx >= LoadBE32(base + self + 4u)) {
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x832D4330u);
  if (res >= LoadBE32(base + mgr + 16u)) {
    return;
  }
  const uint32_t entry = LoadBE32(base + self + 52u) + res * 28u;
  const uint32_t arr = LoadBE32(base + entry + 20u);
  StoreBEF32(base + arr + ((u_idx << 2) & 0xFFFFFFFCu), LoadBEF32(base + 0x832D5078u));
}

// sub_82E95AD0 (crackdown2_recomp.77.cpp:30898, 66L, 8c/6u, dir, i64)
REX_HOOK_RAW(sub_82E95AD0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82E95AD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + frame.sp + 80u, 0u);
  StoreBE32(base + frame.sp + 84u, 0xFFFFFFFFu);
  StoreBE32(base + frame.sp + 88u, 0xFFFFFFFFu);
  StoreBE32(base + frame.sp + 92u, 0xFFFFFFFFu);
  StoreBE32(base + frame.sp + 96u, ctx.r4.u32);
  StoreBE32(base + frame.sp + 100u, 0u);
  ctx.r3.u64 = self64 + 340u;
  ctx.r4.u64 = frame.sp + 80u;
  sub_82E94DB0(ctx, base);
  const uint32_t cnt = LoadBE32(base + self + 340u) - 1u;
  const uint32_t chunk_off = ((cnt << 28) | (cnt >> 4)) & 0x0FFFFFFCu;
  const uint32_t elem_off = (cnt & 0x3Fu) * 24u;
  const uint32_t chunk = LoadBE32(base + LoadBE32(base + self + 352u) + chunk_off);
  ctx.r3.u64 = chunk + elem_off;
}

// sub_82EA9488 (crackdown2_recomp.26.cpp:30751, 72L, 8c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82EA9488) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82EA9488(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t head = LoadBE32(base + self + 0u);
  if (head == 0u) {
    return;
  }
  uint32_t ctr = LoadBE32(base + head + 4u) + 1u;
  uint32_t off = 0u;
  do {
    const uint32_t node = LoadBE32(base + self + 0u) + off;
    if (static_cast<int32_t>(LoadBE32(base + node + 8u)) != -2) {
      StoreBE32(base + node + 8u, 0xFFFFFFFEu);
    }
    off += 24u;
    --ctr;
  } while (ctr != 0u);
  ctx.r3.u64 = LoadBE32(base + self + 0u);
  sub_82D988C0(ctx, base);
  StoreBE32(base + self + 0u, 0u);
}

// sub_82ECDDD0 (crackdown2_recomp.103.cpp:29460, 52L, 8c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82ECDDD0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82ECDDD0(ctx, base);
    return;
  }
  const uint32_t src = ctx.r3.u32;
  const uint32_t limit = ctx.r4.u32;
  const uint32_t out_a = ctx.r5.u32;
  const uint32_t out_b = ctx.r6.u32;
  StoreBE32(base + out_a + 0u, LoadBE32(base + src + 0u));
  const uint32_t len = LoadBE32(base + src + 4u);
  StoreBE32(base + out_a + 4u, len);
  StoreBE32(base + out_b + 4u, len);
  if (LoadBE32(base + out_a + 4u) > limit) {
    StoreBE32(base + out_a + 4u, limit);
  }
  const uint32_t rem = LoadBE32(base + out_b + 4u) - LoadBE32(base + out_a + 4u);
  StoreBE32(base + out_b + 4u, rem);
  if (rem == 0u) {
    StoreBE32(base + out_b + 0u, 0u);
  } else {
    StoreBE32(base + out_b + 0u, LoadBE32(base + out_a + 4u) + LoadBE32(base + out_a + 0u));
  }
}

// sub_82EE7F58 (crackdown2_recomp.250.cpp:30916, 53L, 8c/6u, dir, i64)
REX_HOOK_RAW(sub_82EE7F58) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82EE7F58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r3.u64 = self64;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  sub_82EE6C98(ctx, base);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = arg4;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82EE7C30(ctx, base);
  ctx.r3.u64 = self64;
}

// sub_82F34F80 (crackdown2_recomp.194.cpp:31419, 8L, 8c/6u, dir, i64)
REX_HOOK_RAW(sub_82F34F80) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F34F80(ctx, base);
    return;
  }
  ctx.r7.s64 = 0;
  sub_82F34E60(ctx, base);
}

// sub_823A89D0 (crackdown2_recomp.234.cpp:3734, 60L, 8c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_823A89D0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823A89D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const uint32_t entry = self + static_cast<uint32_t>((idx + 48u) * 24u);
  const uint32_t flags = LoadBE32(base + entry + 16u);
  if ((flags & 0x800u) != 0u || (flags & 0x400u) != 0u) {
    const uint32_t lut = LoadBE32(base + 0x820087B0u + ((val << 2) & 0xFFFFFFFCu));
    const uint32_t cur12 = LoadBE32(base + entry + 12u);
    StoreBE32(base + entry + 12u, (cur12 & 0xF1FFFFFFu) | ((lut << 25) & 0x0E000000u));
    const uint32_t sh = idx + 32u;
    const uint64_t bit = PpcSrd(0x8000000000000000ULL, sh);
    StoreBE64(base + self + 24u, LoadBE64(base + self + 24u) | bit);
  }
  StoreBE8(base + self + idx + 12100u, static_cast<uint8_t>(val & 0xFFu));
}

// sub_823B7DE8 (crackdown2_recomp.58.cpp:4228, 77L, 8c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_823B7DE8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823B7DE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE32(base + self + 64u) & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + LoadBE32(base + self + 16u));
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + LoadBE32(base + self + 16u), 0u);
  StoreBE32(base + LoadBE32(base + self + 32u), 0u);
  StoreBE32(base + LoadBE32(base + self + 48u), 0u);
  StoreBE32(base + LoadBE32(base + self + 20u), 0u);
  StoreBE32(base + LoadBE32(base + self + 36u), 0u);
  StoreBE32(base + LoadBE32(base + self + 52u), 0u);
  StoreBE32(base + self + 60u, 0u);
  StoreBE32(base + self + 64u, LoadBE32(base + self + 64u) & 0xFFFFFFFEu);
}

// ===== Wave 24 Part 4 (45 hooks) =====

// sub_82703838 (crackdown2_recomp.30.cpp:11747, 80L, 8c/5u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82703838) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82703838(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t obj0 = LoadBE32(base + self);
  const uint32_t vtbl0 = LoadBE32(base + obj0);
  ctx.r3.u64 = obj0;
  ctx.ctr.u64 = LoadBE32(base + vtbl0 + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.s32 == 24) {
    const uint32_t obj1 = LoadBE32(base + self);
    const uint32_t child = LoadBE32(base + obj1 + 12u);
    const uint32_t vtbl1 = LoadBE32(base + child);
    ctx.r3.u64 = child;
    ctx.ctr.u64 = LoadBE32(base + vtbl1 + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (ctx.r3.s32 == 16) {
      const uint32_t child2 = LoadBE32(base + obj1 + 12u);
      const uint32_t shift_amt = LoadBE32(base + child2 + 32u);
      ctx.r3.u64 = PpcSrw(val, static_cast<uint32_t>(32u - shift_amt));
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82713028 (crackdown2_recomp.152.cpp:12500, 50L, 8c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82713028) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82713028(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + 0x838009CCu) != 0u) {
    sub_8248C3F0(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  ctx.r3.u64 = LoadBE8(base + self + 125u);
}

// sub_82778DB0 (crackdown2_recomp.145.cpp:13148, 70L, 8c/5u, dir, fp,i64)
REX_HOOK_RAW(sub_82778DB0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82778DB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const float f0 = LoadBEF32(base + 0x820F7680u);
  uint32_t cur = static_cast<uint32_t>(self + 4u);
  for (int i = 0; i < 12; ++i) {
    StoreBEF32(base + static_cast<uint32_t>(cur + 12u), f0);
    cur = static_cast<uint32_t>(cur + 16u);
    StoreBEF32(base + cur, f0);
  }
  StoreBE32(base + self + 344u, 0u);
  StoreBE32(base + self + 332u, 0x82155680u);
  ctx.r3.u64 = self;
  sub_82778EF8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82846218 (crackdown2_recomp.17.cpp:15337, 73L, 8c/5u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82846218) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82846218(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 564u) == 3u) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    sub_8282DB78(ctx, base);
    StoreBE32(base + self + 724u, 0u);
    StoreBEF32(base + self + 744u, LoadBEF32(base + self + 740u));
  }
  if (LoadBE8(base + self + 1126u) == 0u) {
    const uint32_t obj = LoadBE32(base + self + 588u);
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 152u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE8(base + self + 1126u, 1u);
  }
}

// sub_82AA6548 (crackdown2_recomp.96.cpp:18279, 51L, 8c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82AA6548) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82AA6548(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_82A7B5B0(ctx, base);
  bool res = (ctx.r3.u32 & 0xFFu) != 0u;
  if (!res) {
    res = (LoadBE32(base + self + 8u) & 0x3F80u) == 12800u;
  }
  ctx.r3.u64 = res ? 1u : 0u;
}

// sub_82BE35F0 (crackdown2_recomp.136.cpp:24561, 91L, 8c/5u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82BE35F0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BE35F0(ctx, base);
    return;
  }
  const float f1 = static_cast<float>(ctx.f1.f64);
  uint32_t r9 = 0u;
  std::memcpy(&r9, &f1, sizeof(r9));
  const uint32_t r5 = 0xFF800000u;
  uint32_t r11 = (((r9 << 9) | (r9 >> 23)) & 0xFFu) - 127u;
  const uint32_t abs_bits = r9 & 0x7FFFFFFFu;
  uint32_t r7 = abs_bits - 1u;
  const uint32_t r8_init = r11 - 23u;
  uint32_t r10 = static_cast<uint32_t>(PpcSraw(r8_init - 1u, 31u));
  uint32_t r6 = 23u - r11;
  r7 = static_cast<uint32_t>(PpcSraw(r7, 31u));
  r9 &= ~r7;
  r7 = r6 & r10;
  r6 = ~r10;
  const uint32_t r3 = (r9 & 0x007FFFFFu) | 0x00800000u;
  r10 &= 23u;
  const uint32_t r4 = r10 - r7;
  r10 = r6 & r8_init;
  uint32_t r8 = static_cast<uint32_t>(PpcSraw(r5, r4)) | r6;
  r9 = static_cast<uint32_t>(PpcSraw(r9, 31u));
  r6 = static_cast<uint32_t>(PpcSraw(r11, 31u));
  r11 = r3 & r8;
  r8 = ((r11 << 1) & 0xFFFFFFFEu) - 1u;
  r9 |= r8;
  r11 = (r9 - r11) + 1u;
  r11 &= ~r6;
  r11 = static_cast<uint32_t>(PpcSraw(r11, r7));
  ctx.r3.u64 = PpcSlw(r11, r10);
}

// sub_82C964D8 (crackdown2_recomp.56.cpp:26788, 10L, 8c/5u, leaf, i64)
REX_HOOK_RAW(sub_82C964D8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C964D8(ctx, base);
    return;
  }
  ctx.r3.u64 = 0x02FAF080u;
}

// sub_82DF3738 (crackdown2_recomp.235.cpp:29112, 127L, 8c/5u, leaf, fp,i64)
REX_HOOK_RAW(sub_82DF3738) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DF3738(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  double f0 = static_cast<double>(LoadBEF32(base + src + 12u));
  double f13 = static_cast<double>(LoadBEF32(base + src + 4u));
  f0 = (f0 >= 0.0) ? f0 : -f0;
  f13 = (f13 >= 0.0) ? f13 : -f13;
  if (!(f0 < f13)) {
    f13 = f0;
  }
  f0 = static_cast<double>(LoadBEF32(base + src + 8u));
  double f12 = static_cast<double>(LoadBEF32(base + src + 0u));
  f0 = (f0 >= 0.0) ? f0 : -f0;
  f12 = (f12 >= 0.0) ? f12 : -f12;
  if (f0 < f12) {
    f0 = f12;
  }
  f12 = (f13 < f0) ? f0 : f13;
  const double thresh = static_cast<double>(LoadBEF32(base + 0x82094E8Cu));
  const double num = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  if (f12 < thresh) {
    StoreBEF32(base + dst + 12u, static_cast<float>(num));
  } else {
    const double c0 = static_cast<double>(LoadBEF32(base + 0x820008C8u));
    const double c1 = static_cast<double>(LoadBEF32(base + 0x820C77F4u));
    double v = static_cast<double>(static_cast<float>(std::fma(ctx.f1.f64, c0, c1)));
    const double c2 = static_cast<double>(LoadBEF32(base + 0x8207C990u));
    if (v < c2) {
      v = c2;
    }
    const double denom = static_cast<double>(static_cast<float>(v + f12));
    const double c3 = static_cast<double>(LoadBEF32(base + 0x820C77F0u));
    StoreBEF32(base + dst + 12u, static_cast<float>(c3 / denom));
  }
  const double out12 = static_cast<double>(LoadBEF32(base + dst + 12u));
  StoreBEF32(base + dst + 16u, static_cast<float>(num / out12));
}

// sub_82F350D8 (crackdown2_recomp.179.cpp:32211, 118L, 8c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82F350D8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F350D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const int32_t fd = ctx.r3.s32;
  if (fd == -2) {
    sub_82F1EB50(ctx, base);
    StoreBE32(base + ctx.r3.u32, 0u);
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 9u);
    ctx.r3.s64 = -1;
    return;
  }
  if (fd >= 0 && static_cast<uint32_t>(fd) < LoadBE32(base + 0x83A483D4u)) {
    const uint32_t outer = static_cast<uint32_t>(PpcSraw(static_cast<uint32_t>(fd), 5u));
    const uint32_t inner = static_cast<uint32_t>(fd) & 0x1Fu;
    const uint32_t row = LoadBE32(base + static_cast<uint32_t>(0x83A483E0u + (outer << 2)));
    const uint32_t entry = static_cast<uint32_t>(row + inner * 72u);
    if ((LoadBE8(base + entry + 4u) & 1u) != 0u) {
      ctx.r3.u64 = LoadBE32(base + entry);
      return;
    }
  }
  sub_82F1EB50(ctx, base);
  StoreBE32(base + ctx.r3.u32, 0u);
  sub_82F1EB18(ctx, base);
  StoreBE32(base + ctx.r3.u32, 9u);
  ctx.r3.s64 = 0;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = 0;
  ctx.r7.s64 = 0;
  sub_82F25748(ctx, base);
  ctx.r3.s64 = -1;
}

// sub_827F1F38 (crackdown2_recomp.118.cpp:15600, 55L, 8c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_827F1F38) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_827F1F38(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + p);
  if (count == 0u) {
    StoreBE32(base + p + 4u, 0u);
    StoreBE32(base + p, 0u);
    return;
  }
  const uint32_t base_off = LoadBE32(base + out_ptr);
  const uint32_t r9 = static_cast<uint32_t>(count + (count << 1));
  const uint32_t r8 = static_cast<uint32_t>(base_off + 3u) & 0xFFFFFFFCu;
  const uint32_t r11 = r9 << 2;
  StoreBE32(base + out_ptr, r8);
  StoreBE32(base + p, r8);
  const uint32_t cur_off = LoadBE32(base + out_ptr);
  const uint32_t r6 = static_cast<uint32_t>(r11 + cur_off - 9u) & 0xFFFFFFFCu;
  StoreBE32(base + out_ptr, r6);
  StoreBE32(base + p + 4u, r6);
  const uint32_t end_off = LoadBE32(base + out_ptr);
  StoreBE32(base + out_ptr, static_cast<uint32_t>(end_off + 12u));
}

// sub_8291B128 (crackdown2_recomp.239.cpp:16612, 16L, 8c/4u, dir, i64)
REX_HOOK_RAW(sub_8291B128) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8291B128(ctx, base);
    return;
  }
  ctx.r8.u64 = ctx.r7.u64;
  ctx.r7.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = 0;
  sub_8291A768(ctx, base);
}

// sub_82922248 (crackdown2_recomp.202.cpp:16415, 14L, 8c/4u, dir, i64)
REX_HOOK_RAW(sub_82922248) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82922248(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + p);
  ctx.r3.u64 = static_cast<uint32_t>(p + idx * 9936u + 16u);
  sub_8291F788(ctx, base);
}

// sub_829580B8 (crackdown2_recomp.216.cpp:18542, 8L, 8c/4u, leaf, i64,imp)
REX_HOOK_RAW(sub_829580B8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_829580B8(ctx, base);
    return;
  }
  ctx.r4.s64 = 5;
  __imp__XamNotifyCreateListener(ctx, base);
}

// sub_82A68038 (crackdown2_recomp.97.cpp:19604, 57L, 8c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82A68038) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82A68038(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  if (self == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205891Cu;
    ctx.r6.u64 = 0x82058C60u;
    ctx.r7.s64 = 498;
    sub_82A625A0(ctx, base);
  }
  StoreBE32(base + self + 48u, val);
}

// sub_82A691F8 (crackdown2_recomp.191.cpp:20551, 43L, 8c/4u, leaf, i64)
REX_HOOK_RAW(sub_82A691F8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82A691F8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = static_cast<uint32_t>(self - 20u);
  for (int i = 0; i < 32; ++i) {
    cur = static_cast<uint32_t>(cur + 36u);
    StoreBE32(base + cur, LoadBE32(base + cur) & 0xFF0FFFFFu);
  }
  cur = static_cast<uint32_t>(self + 1156u);
  for (int i = 0; i < 128; ++i) {
    cur = static_cast<uint32_t>(cur + 12u);
    StoreBE32(base + cur, LoadBE32(base + cur) & 0xFF7FFFFFu);
  }
}

// sub_82AF6420 (crackdown2_recomp.93.cpp:20538, 23L, 8c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82AF6420) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82AF6420(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r4.u32;
  if (obj != 0u && LoadBE32(base + obj + 4u) == 1u) {
    ctx.r3.u64 = ctx.r4.u64;
    return;
  }
  ctx.r4.s64 = 4801;
  sub_82A5BF70(ctx, base);
}

// sub_82B4FEA8 (crackdown2_recomp.221.cpp:21836, 76L, 8c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82B4FEA8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82B4FEA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (((LoadBE32(base + self + 228u) >> 9) & 1u) == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8206098Cu;
    ctx.r6.u64 = 0x820609A8u;
    ctx.r7.s64 = 1909;
    sub_82A625A0(ctx, base);
  }
  const uint32_t idx = LoadBE32(base + self + 20u);
  const uint32_t slot_off = static_cast<uint32_t>(idx + 58u) << 2;
  StoreBE32(base + static_cast<uint32_t>(self + slot_off), 0u);
  const uint32_t count = LoadBE32(base + self + 20u);
  const uint32_t flags = LoadBE32(base + self + 228u) & 0xFFFFFDFFu;
  StoreBE32(base + self + 228u, flags);
  StoreBE32(base + self + 20u, static_cast<uint32_t>(count - 1u));
}

// sub_82B5EE78 (crackdown2_recomp.93.cpp:21668, 81L, 8c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82B5EE78) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82B5EE78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t alloc = ctx.r4.u32;
  const uint32_t r5 = ctx.r5.u32;
  const uint32_t r6 = ctx.r6.u32;
  const uint32_t min_cap = ctx.r7.u32;
  StoreBE32(base + self + 12u, r5);
  StoreBE32(base + self + 16u, r6);
  StoreBE32(base + self + 20u, alloc);
  StoreBE32(base + self + 0u, 1u);
  int32_t i = 0;
  uint32_t cap = 0u;
  for (;;) {
    cap = LoadBE32(base + self + 0u) << 1;
    StoreBE32(base + self + 0u, cap);
    if (cap >= min_cap) {
      break;
    }
    ++i;
    if (i >= 32) {
      break;
    }
  }
  StoreBE32(base + self + 4u, 0u);
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = cap << 2;
  ctx.r5.u64 = r5;
  ctx.r6.u64 = r6;
  ctx.r7.u64 = min_cap;
  sub_82B2AFF0(ctx, base);
  const uint32_t buf = ctx.r3.u32;
  const uint32_t final_cap = LoadBE32(base + self + 0u);
  StoreBE32(base + self + 8u, buf);
  ctx.r3.u64 = buf;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = final_cap << 2;
  sub_82F21F60(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82B82FB0 (crackdown2_recomp.174.cpp:23731, 6L, 8c/4u, leaf, imp)
REX_HOOK_RAW(sub_82B82FB0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82B82FB0(ctx, base);
    return;
  }
  __imp__NetDll___WSAFDIsSet(ctx, base);
}

// sub_82C79878 (crackdown2_recomp.120.cpp:24373, 6L, 8c/4u, dir, )
REX_HOOK_RAW(sub_82C79878) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C79878(ctx, base);
    return;
  }
  sub_82C79CC8(ctx, base);
}

// sub_82DF9798 (crackdown2_recomp.162.cpp:28670, 119L, 8c/4u, leaf, fp,i64)
REX_HOOK_RAW(sub_82DF9798) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82DF9798(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  const uint32_t f0_a = LoadBE32(base + 0x8211499Cu);
  const uint32_t f0_b = LoadBE32(base + 0x8208E84Cu);
  StoreBE32(base + p + 0u, 0u);
  StoreBE32(base + p + 4u, 0u);
  StoreBE32(base + p + 8u, 0u);
  StoreBE32(base + p + 12u, 0u);
  StoreBE32(base + p + 16u, f0_a);
  StoreBE32(base + p + 20u, 0u);
  StoreBE32(base + p + 24u, 0u);
  StoreBE32(base + p + 28u, 0u);
  StoreBE32(base + p + 32u, 0xFFFFFFFFu);
  StoreBE32(base + p + 36u, 0u);
  StoreBE32(base + p + 40u, 0u);
  StoreBE32(base + p + 44u, 0u);
  StoreBE32(base + p + 48u, 0u);
  StoreBE32(base + p + 52u, 0u);
  StoreBE32(base + p + 56u, 0u);
  StoreBE32(base + p + 60u, 0u);
  StoreBE32(base + p + 64u, f0_a);
  StoreBE32(base + p + 68u, f0_a);
  StoreBE32(base + p + 72u, f0_a);
  StoreBE32(base + p + 76u, 0u);
  StoreBE32(base + p + 80u, 0u);
  StoreBE16(base + p + 84u, 0u);
  StoreBE32(base + p + 88u, 0u);
  StoreBE32(base + p + 92u, 0u);
  StoreBE32(base + p + 96u, 0xFFFFFFFFu);
  StoreBE32(base + p + 100u, 0u);
  StoreBE32(base + p + 104u, 0u);
  StoreBE32(base + p + 108u, 0u);
  StoreBE32(base + p + 112u, 0u);
  StoreBE16(base + p + 116u, 0u);
  StoreBE32(base + p + 120u, 0u);
  StoreBE32(base + p + 124u, 0u);
  StoreBE32(base + p + 128u, 0u);
  StoreBE32(base + p + 132u, 0u);
  StoreBE32(base + p + 136u, 0u);
  StoreBE32(base + p + 140u, 0u);
  StoreBE32(base + p + 144u, 0u);
  StoreBE32(base + p + 148u, 0u);
  StoreBE32(base + p + 152u, 0u);
  StoreBE32(base + p + 156u, 0u);
  StoreBE32(base + p + 160u, f0_b);
  StoreBE8(base + p + 164u, 0u);
  StoreBE8(base + p + 165u, 0u);
  StoreBE32(base + p + 168u, 0u);
}

// sub_82F1B8B0 (crackdown2_recomp.133.cpp:31346, 19L, 8c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82F1B8B0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82F1B8B0(ctx, base);
    return;
  }
  const uint32_t tbl = LoadBE32(base + 0x8308D1A8u);
  const uint32_t off = ctx.r3.u32 << 1;
  ctx.r3.u64 = static_cast<uint32_t>(LoadBE16(base + static_cast<uint32_t>(tbl + off))) & 263u;
}

// sub_82347830 (crackdown2_recomp.73.cpp:2805, 106L, 8c/3u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82347830) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82347830(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle_ptr = ctx.r4.u32;
  const uint32_t flag = ctx.r6.u32 & 0xFFu;
  const float f1 = static_cast<float>(ctx.f1.f64);
  const uint32_t target = LoadBE32(base + handle_ptr);
  if (target == 0u) {
    return;
  }
  for (uint32_t i = 0u; i < 10u; ++i) {
    const uint32_t slot = static_cast<uint32_t>(self + 4880u + (i << 5));
    if (LoadBE32(base + slot) == target) {
      StoreBEF32(base + slot + 8u, f1);
      const uint32_t bits = static_cast<uint32_t>(LoadBE8(base + slot + 14u));
      const uint32_t updated = (bits & 0xEFu) | 0x20u | ((flag & 1u) << 4);
      StoreBE8(base + slot + 14u, static_cast<uint8_t>(updated));
      break;
    }
  }
  if (flag != 0u) {
    const uint32_t obj = LoadBE32(base + handle_ptr);
    const uint32_t new_ref = static_cast<uint32_t>(LoadBE32(base + obj + 112u) - 1u);
    StoreBE32(base + obj + 112u, new_ref);
    if (new_ref == 0u) {
      ctx.r3.u64 = obj;
      sub_8245C7F0(ctx, base);
    }
    StoreBE32(base + handle_ptr, 0u);
  }
}

// sub_823A78A8 (crackdown2_recomp.251.cpp:3695, 96L, 8c/3u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_823A78A8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823A78A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint8_t flag = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  StoreBE8(base + self + 645u, flag);
  if (flag != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 0;
    sub_82809550(ctx, base);
    const uint32_t ret = ctx.r3.u32;
    if ((LoadBE8(base + ret + 121u) & 1u) != 0u) {
      const uint32_t vtbl = LoadBE32(base + ret);
      ctx.r3.u64 = self;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 108u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.s64 = 1;
  sub_82809550(ctx, base);
  if ((LoadBE8(base + self + 121u) & 1u) == 0u) {
    const uint32_t sub_obj = static_cast<uint32_t>(self + 608u);
    const uint32_t sub_vtbl = LoadBE32(base + sub_obj);
    ctx.r3.u64 = sub_obj;
    ctx.ctr.u64 = LoadBE32(base + sub_vtbl + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (ctx.r3.s32 == 0) {
      const uint32_t vtbl = LoadBE32(base + self);
      ctx.r3.u64 = self;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 28u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
}

// sub_82404CE0 (crackdown2_recomp.35.cpp:5257, 117L, 8c/3u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82404CE0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82404CE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t r6 = ctx.r4.u32;
  const uint32_t vec_ptr = ctx.r5.u32;
  const uint32_t p10 = LoadBE32(base + 0x83800958u);
  const uint32_t p9 = LoadBE32(base + p10 + 100u);
  const uint32_t p7 = LoadBE32(base + p9);
  const uint32_t cmp_val = (p7 != 0u) ? LoadBE32(base + p7 + 4u) : 0u;
  const uint32_t vx = LoadBE32(base + vec_ptr + 0u);
  const uint32_t vy = LoadBE32(base + vec_ptr + 4u);
  const uint32_t vz = LoadBE32(base + vec_ptr + 8u);
  const uint32_t p10_sub = LoadBE32(base + self + 28u);
  const uint32_t p20 = LoadBE32(base + self + 20u);
  const double f1 = static_cast<double>(LoadBEF32(base + p10_sub + 64u));
  if (r6 == cmp_val) {
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), vx);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), vy);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 88u), vz);
    ctx.r3.s64 = 2;
    ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r5.u64 = p20;
    ctx.r6.u64 = r6;
    ctx.r7.u64 = p7;
    ctx.r8.s64 = 0;
    ctx.r9.s64 = 0;
    ctx.f1.f64 = f1;
    sub_82401090(ctx, base);
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 96u), vx);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), vy);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), vz);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 96u);
  ctx.r4.u64 = p20;
  ctx.r5.u64 = vec_ptr;
  ctx.r6.u64 = r6;
  ctx.r7.s64 = 0;
  ctx.r8.s64 = 0;
  ctx.f1.f64 = f1;
  sub_824015A0(ctx, base);
}

// sub_82435FC8 (crackdown2_recomp.154.cpp:5393, 78L, 8c/3u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82435FC8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82435FC8(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (dst == 0u) {
    return;
  }
  StoreBE32(base + dst + 0u, 0x820FEC88u);
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  StoreBE32(base + dst + 0u, 0x820FECB8u);
  StoreBE32(base + dst + 8u, LoadBE32(base + src + 8u));
  StoreBE32(base + dst + 12u, LoadBE32(base + src + 12u));
  StoreBE32(base + dst + 16u, LoadBE32(base + src + 16u));
  StoreBE32(base + dst + 20u, LoadBE32(base + src + 20u));
  StoreBE32(base + dst + 24u, LoadBE32(base + src + 24u));
  StoreBE8(base + dst + 28u, LoadBE8(base + src + 28u));
  StoreBE32(base + dst + 32u, 0x8214D42Cu);
  StoreBE32(base + dst + 36u, LoadBE32(base + src + 36u));
  StoreBE32(base + dst + 40u, LoadBE32(base + src + 40u));
  StoreBE32(base + dst + 32u, 0x820FECC8u);
}

// sub_82436058 (crackdown2_recomp.200.cpp:4833, 66L, 8c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82436058) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82436058(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (dst == 0u) {
    return;
  }
  StoreBE32(base + dst + 0u, 0x820FED10u);
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  StoreBE32(base + dst + 0u, 0x820FED44u);
  StoreBE64(base + dst + 8u, LoadBE64(base + src + 8u));
  StoreBE64(base + dst + 16u, LoadBE64(base + src + 16u));
  StoreBE64(base + dst + 24u, LoadBE64(base + src + 24u));
  StoreBE32(base + dst + 32u, 0x820FED00u);
  StoreBE16(base + dst + 36u, LoadBE16(base + src + 36u));
  StoreBE32(base + dst + 40u, LoadBE32(base + src + 40u));
  StoreBE32(base + dst + 32u, 0x820FED00u);
  StoreBE8(base + dst + 44u, LoadBE8(base + src + 44u));
}

// sub_8245D2C8 (crackdown2_recomp.56.cpp:5825, 155L, 8c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_8245D2C8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8245D2C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target_id = ctx.r4.u32;
  const uint32_t flag_r5 = ctx.r5.u32;
  const uint32_t p11 = LoadBE32(base + self + 1792u);
  if (p11 == 0u || target_id == 0xFFFFFFFFu) {
    return;
  }
  const uint32_t r8 = LoadBE32(base + p11 + 244u);
  const uint32_t r6 = LoadBE32(base + 0x83800D28u) * 800u;
  const uint32_t r9 = static_cast<uint32_t>(r8 + r6);
  const uint32_t obj = LoadBE32(base + r9 + 228u);
  if (obj == 0u) {
    return;
  }
  const uint32_t count = LoadBE32(base + obj + 32u);
  if (count == 0u) {
    return;
  }
  const uint32_t arr = LoadBE32(base + obj + 36u);
  uint32_t i = 0u;
  uint32_t entry = 0u;
  bool found = false;
  for (;;) {
    entry = static_cast<uint32_t>(arr + i * 112u);
    if (LoadBE32(base + entry + 100u) == target_id) {
      found = true;
      break;
    }
    i = (i + 1u) & 0xFFFFu;
    if (i >= count) {
      break;
    }
  }
  if (!found || entry == 0u) {
    return;
  }
  const uint32_t r10_base = static_cast<uint32_t>(r6 + r8);
  const uint32_t b104 = LoadBE8(base + entry + 104u);
  const uint32_t b200 = LoadBE8(base + r10_base + 200u);
  const uint32_t b201 = LoadBE8(base + r10_base + 201u);
  const uint32_t diff = static_cast<uint32_t>(b104 - b200);
  const uint32_t item = (diff < b201)
      ? LoadBE32(base + static_cast<uint32_t>(r10_base + 128u + ((diff + 70u) << 2)))
      : 0u;
  const uint16_t prev_h = LoadBE16(base + item + 92u);
  const uint16_t next_h = static_cast<uint16_t>((prev_h & 0xFFFDu) | ((flag_r5 << 1) & 0x1FEu));
  StoreBE16(base + item + 92u, next_h);
  const uint32_t old_r8_8 = LoadBE32(base + r8 + 8u);
  StoreBE32(base + r8 + 8u, old_r8_8 | 0x40000u);
  const uint8_t b106 = LoadBE8(base + entry + 106u);
  if (b106 != 255u) {
    const uint32_t p11_2 = LoadBE32(base + self + 1792u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = LoadBE32(base + p11_2 + 244u);
    ctx.r5.u64 = flag_r5;
    ctx.r6.u64 = b106;
    ctx.r7.u64 = old_r8_8;
    ctx.r8.u64 = r8;
    sub_8245D1F0(ctx, base);
  }
}

// sub_82646FF0 (crackdown2_recomp.118.cpp:11191, 71L, 8c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82646FF0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82646FF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A066B0u);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + 0x83A066B0u, guard | 1u);
    StoreBE32(base + 0x83A06660u, 0x83A06670u);
    ctx.r3.u64 = 0x8303FC58u;
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.u64 = 0x83A06660u;
}

// sub_82702200 (crackdown2_recomp.123.cpp:12546, 68L, 8c/3u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82702200) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82702200(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32 & 0xFFu;
  const uint32_t p11 = LoadBE32(base + self + 300u);
  const uint32_t p10 = LoadBE32(base + p11 + 7588u);
  const uint32_t p28 = LoadBE32(base + p10 + 28u);
  const uint32_t limit = (p28 != 0u) ? LoadBE8(base + p28 + 32u) : 0u;
  if (idx >= limit) {
    return;
  }
  if (LoadBE32(base + static_cast<uint32_t>(self + (idx << 2))) == 1u) {
    return;
  }
  const uint32_t off = static_cast<uint32_t>(idx + 8u) << 2;
  if (LoadBE32(base + static_cast<uint32_t>(self + off)) == 1u) {
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(self + off), 1u);
  const uint32_t f0_bits = LoadBE32(base + 0x8377ACC8u);
  StoreBE32(base + static_cast<uint32_t>(self + (static_cast<uint32_t>(idx + 32u) << 2)), f0_bits);
  ctx.r3.u64 = self;
  ctx.r4.u64 = idx;
  sub_822A6CC8(ctx, base);
}

// sub_827F7808 (crackdown2_recomp.9.cpp:15401, 111L, 8c/3u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_827F7808) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_827F7808(ctx, base);
    return;
  }
  const double f1 = ctx.f1.f64;
  const uint32_t table_ptr = ctx.r4.u32;
  const uint32_t cur_ptr = ctx.r5.u32;
  const uint32_t out_ptr = ctx.r6.u32;
  const uint32_t end = LoadBE32(base + table_ptr + 4u);
  uint32_t cur = LoadBE32(base + cur_ptr);
  const double cur_k = static_cast<double>(LoadBEF32(base + cur));
  if (f1 < cur_k) {
    StoreBE32(base + cur_ptr, LoadBE32(base + table_ptr));
  }
  cur = LoadBE32(base + cur_ptr);
  while (cur < end) {
    const uint32_t next = static_cast<uint32_t>(cur + 8u);
    const double next_k = static_cast<double>(LoadBEF32(base + next));
    if (f1 < next_k) {
      break;
    }
    StoreBE32(base + cur_ptr, next);
    cur = next;
  }
  cur = LoadBE32(base + cur_ptr);
  const double k0 = static_cast<double>(LoadBEF32(base + cur));
  if ((f1 < k0) || (cur == LoadBE32(base + table_ptr + 4u))) {
    StoreBEF32(base + out_ptr, LoadBEF32(base + cur + 4u));
    return;
  }
  const double k1 = static_cast<double>(LoadBEF32(base + cur + 8u));
  if (f1 > k1) {
    StoreBEF32(base + out_ptr, LoadBEF32(base + cur + 12u));
    return;
  }
  const double f12 = static_cast<double>(static_cast<float>(f1 - k0));
  const double f11 = static_cast<double>(LoadBEF32(base + cur + 4u));
  const double f10 = static_cast<double>(static_cast<float>(k1 - k0));
  const double f9 = static_cast<double>(LoadBEF32(base + cur + 12u));
  const double f8 = static_cast<double>(static_cast<float>(f9 - f11));
  const double f7 = static_cast<double>(static_cast<float>(f12 / f10));
  const double f6 = static_cast<double>(static_cast<float>(std::fma(f7, f8, f11)));
  StoreBEF32(base + out_ptr, static_cast<float>(f6));
}

// sub_8291AF10 (crackdown2_recomp.3.cpp:16223, 6L, 8c/3u, dir, )
REX_HOOK_RAW(sub_8291AF10) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8291AF10(ctx, base);
    return;
  }
  sub_8291A028(ctx, base);
}

// sub_82988158 (crackdown2_recomp.141.cpp:19337, 51L, 8c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82988158) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82988158(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + self);
  ctx.r4.u64 = 0x24810000u;
  sub_8264DEF8(ctx, base);
  const uint32_t child = LoadBE32(base + self + 32u);
  if (child != 0u) {
    ctx.r3.u64 = child;
    sub_82988158(ctx, base);
    ctx.r3.u64 = child;
    sub_82964B68(ctx, base);
  }
}

// sub_82E95B48 (crackdown2_recomp.217.cpp:30854, 105L, 8c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82E95B48) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82E95B48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t slot = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t arr = LoadBE32(base + self + 36u);
  if (LoadBE8(base + static_cast<uint32_t>(arr + idx)) == 0u) {
    return;
  }
  const uint32_t node = LoadBE32(base + slot + 4u);
  if (node == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = idx;
    ctx.r5.u64 = idx;
    sub_82E95AD0(ctx, base);
    StoreBE32(base + slot + 4u, ctx.r3.u32);
    return;
  }
  if (LoadBE32(base + node + 16u) != idx && LoadBE32(base + node) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = idx;
    ctx.r5.u64 = idx;
    sub_82E95AD0(ctx, base);
    const uint32_t src_buf = ctx.r3.u32;
    ctx.r3.u64 = src_buf;
    ctx.r4.u64 = LoadBE32(base + slot + 4u);
    ctx.r5.s64 = 24;
    sub_82F1E480(ctx, base);
    const uint32_t n2 = LoadBE32(base + slot + 4u);
    StoreBE32(base + n2 + 0u, 0u);
    StoreBE32(base + n2 + 4u, 0xFFFFFFFFu);
    StoreBE32(base + n2 + 8u, 0xFFFFFFFFu);
    StoreBE32(base + n2 + 12u, 0xFFFFFFFFu);
    StoreBE32(base + n2 + 16u, idx);
    StoreBE32(base + n2 + 20u, 0u);
    return;
  }
  StoreBE32(base + node + 16u, idx);
}

// sub_82EEB9E8 (crackdown2_recomp.211.cpp:32301, 63L, 8c/3u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82EEB9E8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82EEB9E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + self + 0u, 0x8216BF14u);
  const uint32_t obj = LoadBE32(base + src + 4u);
  StoreBE32(base + self + 4u, obj);
  StoreBE8(base + self + 8u, 0u);
  if (obj != 0u) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = static_cast<uint32_t>(self + 8u);
    ctx.ctr.u64 = LoadBE32(base + vtbl);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = self;
}

// sub_82EEEEC8 (crackdown2_recomp.174.cpp:33011, 60L, 8c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EEEEC8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82EEEEC8(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 8u);
  StoreBE32(base + x + 8u, LoadBE32(base + y + 0u));
  const uint32_t y_left = LoadBE32(base + y + 0u);
  if (LoadBE8(base + y_left + 17u) == 0u) {
    StoreBE32(base + y_left + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t xp = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + xp + 0u)) {
      StoreBE32(base + xp + 0u, y);
    } else {
      StoreBE32(base + xp + 8u, y);
    }
  }
  StoreBE32(base + y + 0u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82EFFE10 (crackdown2_recomp.183.cpp:31552, 60L, 8c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EFFE10) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82EFFE10(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 0u);
  StoreBE32(base + x + 0u, LoadBE32(base + y + 8u));
  const uint32_t y_right = LoadBE32(base + y + 8u);
  if (LoadBE8(base + y_right + 17u) == 0u) {
    StoreBE32(base + y_right + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t xp = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + xp + 8u)) {
      StoreBE32(base + xp + 8u, y);
    } else {
      StoreBE32(base + xp + 0u, y);
    }
  }
  StoreBE32(base + y + 8u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_823E3F98 (crackdown2_recomp.122.cpp:4994, 31L, 8c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_823E3F98) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_823E3F98(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t str = ctx.r4.u32;
  const uint32_t ptr = (LoadBE32(base + str + 24u) < 16u)
      ? static_cast<uint32_t>(str + 4u)
      : LoadBE32(base + str + 4u);
  StoreBE32(base + out + 4u, ptr);
  StoreBE32(base + out + 0u, 0xFFFFFFFCu);
}

// sub_8242F928 (crackdown2_recomp.64.cpp:5612, 74L, 8c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_8242F928) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_8242F928(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t adj = ctx.r3.u32;
  const uint32_t self = static_cast<uint32_t>(adj - 80u);
  const uint32_t vbptr1 = LoadBE32(base + static_cast<uint32_t>(adj - 84u));
  const uint32_t voff1 = LoadBE32(base + vbptr1 + 4u);
  StoreBE32(base + static_cast<uint32_t>(adj + voff1 - 84u), 0x820FEC7Cu);
  const uint8_t flag = LoadBE8(base + static_cast<uint32_t>(adj - 8u));
  StoreBE32(base + static_cast<uint32_t>(adj - 80u), 0x820FEC38u);
  if (flag != 0u) {
    ctx.r3.u64 = self;
    sub_82430FF8(ctx, base);
  }
  ctx.r3.u64 = self;
  sub_823E55C0(ctx, base);
  const uint32_t vbptr2 = LoadBE32(base + static_cast<uint32_t>(self - 4u));
  const uint32_t voff2 = LoadBE32(base + vbptr2 + 4u);
  StoreBE32(base + static_cast<uint32_t>(self + voff2 - 4u), 0x8212BD4Cu);
}

// sub_82450AA8 (crackdown2_recomp.157.cpp:6102, 58L, 8c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82450AA8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82450AA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg_r3 = ctx.r3.u32;
  const uint64_t arg_r4 = ctx.r4.u64;
  ctx.r3.s64 = 16;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE32(base + obj + 4u, arg_r3);
    StoreBE64(base + obj + 8u, arg_r4);
    StoreBE32(base + obj + 0u, 0x82101FD4u);
    ctx.r3.u64 = obj;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_827025E8 (crackdown2_recomp.214.cpp:12088, 196L, 8c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_827025E8) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_827025E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32 & 0xFFu;
  const uint32_t p11 = LoadBE32(base + self + 300u);
  const uint32_t p10 = LoadBE32(base + p11 + 7588u);
  const uint32_t p28 = LoadBE32(base + p10 + 28u);
  const uint32_t mode = (p28 != 0u) ? LoadBE8(base + p28 + 32u) : 0u;
  if (mode == 4u) {
    switch (idx) {
      case 0u: ctx.r3.s64 = 44; return;
      case 1u: ctx.r3.s64 = 43; return;
      case 2u: ctx.r3.s64 = 42; return;
      case 3u: ctx.r3.s64 = 41; return;
      default: ctx.r3.s64 = 0; return;
    }
  }
  if (mode == 6u) {
    switch (idx) {
      case 0u: ctx.r3.s64 = 44; return;
      case 1u: ctx.r3.s64 = 43; return;
      case 2u: {
        const uint32_t sub = LoadBE32(base + p10 + 216u);
        ctx.r3.s64 = (LoadBE8(base + sub + 596u) != 0u) ? 52 : 50;
        return;
      }
      case 3u: {
        const uint32_t sub = LoadBE32(base + p10 + 216u);
        ctx.r3.s64 = (LoadBE8(base + sub + 596u) != 0u) ? 51 : 49;
        return;
      }
      case 4u: ctx.r3.s64 = 42; return;
      case 5u: ctx.r3.s64 = 41; return;
      default: ctx.r3.s64 = 0; return;
    }
  }
  if (mode == 8u) {
    switch (idx) {
      case 0u: ctx.r3.s64 = 44; return;
      case 1u: ctx.r3.s64 = 43; return;
      case 2u: ctx.r3.s64 = 52; return;
      case 3u: ctx.r3.s64 = 51; return;
      case 4u: ctx.r3.s64 = 50; return;
      case 5u: ctx.r3.s64 = 49; return;
      case 6u: ctx.r3.s64 = 42; return;
      case 7u: ctx.r3.s64 = 41; return;
      default: ctx.r3.s64 = 0; return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82AC76E0 (crackdown2_recomp.189.cpp:20733, 69L, 8c/2u, dir, fp,i64)
REX_HOOK_RAW(sub_82AC76E0) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82AC76E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const double f31 = ctx.f1.f64;
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82F1B298(ctx, base);
  const double f0 = LoadBEF64(base + 0x82023950u);
  const double f30 = LoadBEF64(base + static_cast<uint32_t>(frame.sp + 80u));
  ctx.f1.f64 = f30;
  if (f31 < f0 && f31 != f30) {
    ctx.f1.f64 = LoadBEF64(base + 0x82023958u);
    sub_82F1BBF0(ctx, base);
    ctx.f1.f64 = ctx.f1.f64 + f30;
    sub_82AC7690(ctx, base);
  }
}

// sub_82B82A08 (crackdown2_recomp.55.cpp:23345, 56L, 8c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B82A08) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82B82A08(ctx, base);
    return;
  }
  const int32_t x = ctx.r3.s32;
  const uint32_t parent = ctx.r4.u32;
  const uint32_t x_addr = static_cast<uint32_t>(parent + (static_cast<uint32_t>(x) << 2));
  uint64_t root = ctx.r3.u64;
  uint32_t cur = LoadBE32(base + x_addr);
  while (static_cast<int32_t>(cur) != static_cast<int32_t>(root)) {
    const uint32_t r = LoadBE32(base + static_cast<uint32_t>(parent + (cur << 2)));
    root = r;
    cur = LoadBE32(base + static_cast<uint32_t>(parent + (r << 2)));
  }
  const uint32_t root32 = static_cast<uint32_t>(root);
  if (x != static_cast<int32_t>(root32)) {
    uint32_t slot = x_addr;
    uint32_t next = 0u;
    do {
      next = LoadBE32(base + slot);
      slot = static_cast<uint32_t>(parent + (next << 2));
      StoreBE32(base + slot, root32);
    } while (static_cast<int32_t>(next) != static_cast<int32_t>(root32));
  }
  StoreBE32(base + x_addr, root32);
  ctx.r3.u64 = root;
}

// sub_82BEFD68 (crackdown2_recomp.23.cpp:24718, 63L, 8c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BEFD68) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82BEFD68(ctx, base);
    return;
  }
  uint32_t lo = ctx.r4.u32;
  uint32_t hi = ctx.r5.u32;
  const uint32_t key = ctx.r6.u32 & 0xFFFFu;
  while (static_cast<int32_t>(static_cast<uint32_t>(hi - lo) & 0xFFFFFFFCu) > 64) {
    const uint32_t step = static_cast<uint32_t>(PpcSraw(static_cast<uint32_t>(hi - lo), 3u)) << 2;
    const uint32_t mid = static_cast<uint32_t>(lo + step);
    if (LoadBE16(base + mid) < key) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  while (LoadBE16(base + lo) < key) {
    lo = static_cast<uint32_t>(lo + 4u);
  }
  ctx.r3.u64 = lo;
}

// sub_82C62050 (crackdown2_recomp.41.cpp:24889, 157L, 8c/2u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82C62050) {
  if (!Wave24NativeHooksEnabled() || !base) {
    __imp__sub_82C62050(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t list = ctx.r4.u32;
  const uint32_t item = ctx.r5.u32;
  const uint32_t pos_iter = ctx.r6.u32;
  const uint32_t node = LoadBE32(base + list + 16u);
  const uint32_t where = LoadBE32(base + pos_iter + 4u);
  if (node == 0u) {
    StoreBE32(base + out + 0u, 0x82081058u);
    StoreBE32(base + out + 4u, 0u);
    StoreBE32(base + pos_iter + 0u, 0x820FCCD8u);
    return;
  }
  StoreBE32(base + list + 20u, static_cast<uint32_t>(LoadBE32(base + list + 20u) + 1u));
  StoreBE32(base + list + 16u, LoadBE32(base + node + 32u));
  StoreBE32(base + node + 8u, LoadBE32(base + item + 4u));
  StoreBE32(base + node + 12u, LoadBE32(base + item + 8u));
  StoreBE32(base + node + 16u, LoadBE32(base + item + 12u));
  StoreBE32(base + node + 20u, LoadBE32(base + item + 16u));
  StoreBE8(base + node + 24u, LoadBE8(base + item + 20u));
  StoreBE8(base + node + 36u, 1u);
  if (where == 0u) {
    const uint32_t tail = LoadBE32(base + list + 12u);
    if (tail == 0u) {
      StoreBE32(base + list + 12u, node);
      StoreBE32(base + list + 8u, node);
      StoreBE32(base + node + 32u, tail);
      StoreBE32(base + LoadBE32(base + list + 8u) + 28u, tail);
      StoreBE32(base + LoadBE32(base + list + 12u) + 28u, tail);
      StoreBE32(base + LoadBE32(base + list + 12u) + 32u, tail);
    } else {
      StoreBE32(base + node + 28u, tail);
      StoreBE32(base + node + 32u, 0u);
      StoreBE32(base + LoadBE32(base + list + 12u) + 32u, node);
      StoreBE32(base + list + 12u, node);
    }
  } else {
    const uint32_t prev = LoadBE32(base + where + 28u);
    StoreBE32(base + node + 32u, where);
    StoreBE32(base + where + 28u, node);
    StoreBE32(base + node + 28u, prev);
    if (prev != 0u) {
      StoreBE32(base + prev + 32u, node);
    } else {
      StoreBE32(base + list + 8u, node);
    }
  }
  StoreBE32(base + out + 4u, node);
  StoreBE32(base + out + 0u, 0x82081058u);
  StoreBE32(base + pos_iter + 0u, 0x820FCCD8u);
}
