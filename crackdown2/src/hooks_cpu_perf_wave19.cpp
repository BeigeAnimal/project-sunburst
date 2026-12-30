// Wave 19 native C++ replacements for Crackdown 2 recompiled functions.
// 132 clean hooks across crackdown2_recomp.*.cpp (callers 21..18, <=200L,
// excluding varargs thunks sub_8264EA50, sub_82DA2E98, sub_82F1BA80).
// Every hook is guarded by Wave19NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE19 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave19NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE19");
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

// ===== Wave 19 Part 1 (44 hooks) =====

// sub_8226C2F0 (crackdown2_recomp.97.cpp:809, 169L, 21c/4u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8226C2F0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8226C2F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t sp = frame.sp;
  uint32_t target = (arg != 0u) ? static_cast<uint32_t>(arg + 28u) : 0u;
  StoreBE32(base + static_cast<uint32_t>(sp + 92u), target);
  StoreBE32(base + static_cast<uint32_t>(sp + 80u), 0x82155680u);
  if (target != 0u) {
    const uint32_t link = static_cast<uint32_t>(target + 4u);
    const uint32_t temp_head = static_cast<uint32_t>(sp + 80u);
    StoreBE32(base + static_cast<uint32_t>(sp + 88u), link);
    const uint32_t old_next = LoadBE32(base + static_cast<uint32_t>(target + 8u));
    StoreBE32(base + static_cast<uint32_t>(sp + 84u), old_next);
    StoreBE32(base + static_cast<uint32_t>(target + 8u), temp_head);
    const uint32_t reloaded_next = LoadBE32(base + static_cast<uint32_t>(sp + 84u));
    StoreBE32(base + static_cast<uint32_t>(reloaded_next + 8u), temp_head);
    target = LoadBE32(base + static_cast<uint32_t>(sp + 92u));
  }
  const uint32_t node = static_cast<uint32_t>(self + 68u);
  if (LoadBE32(base + static_cast<uint32_t>(self + 80u)) != 0u) {
    const uint32_t n1 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(n1 + 4u), p1);
    const uint32_t n2 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    const uint32_t p2 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(p2 + 8u), n2);
    target = LoadBE32(base + static_cast<uint32_t>(sp + 92u));
  }
  StoreBE32(base + static_cast<uint32_t>(node + 12u), target);
  if (target != 0u) {
    StoreBE32(base + static_cast<uint32_t>(node + 8u), static_cast<uint32_t>(target + 4u));
    const uint32_t t_next = LoadBE32(base + static_cast<uint32_t>(target + 8u));
    StoreBE32(base + static_cast<uint32_t>(node + 4u), t_next);
    StoreBE32(base + static_cast<uint32_t>(target + 8u), node);
    const uint32_t n_prev = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(n_prev + 8u), node);
    if (LoadBE32(base + static_cast<uint32_t>(sp + 92u)) != 0u) {
      const uint32_t saved_link = LoadBE32(base + static_cast<uint32_t>(sp + 88u));
      const uint32_t saved_next = LoadBE32(base + static_cast<uint32_t>(sp + 84u));
      StoreBE32(base + static_cast<uint32_t>(saved_link + 4u), saved_next);
      const uint32_t saved_next2 = LoadBE32(base + static_cast<uint32_t>(sp + 84u));
      const uint32_t saved_link2 = LoadBE32(base + static_cast<uint32_t>(sp + 88u));
      StoreBE32(base + static_cast<uint32_t>(saved_next2 + 8u), saved_link2);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(sp + 80u), 0x820F9A84u);
  if (LoadBE8(base + 0x83800FB9u) != 0u) {
    StoreBE32(base + self, LoadBE32(base + 0x8377ADD0u));
    return;
  }
  sub_82954E48(ctx, base);
  StoreBE32(base + self, ctx.r3.u32);
}

// sub_82395850 (crackdown2_recomp.218.cpp:3797, 127L, 21c/8u, pure_leaf, fp)
REX_HOOK_RAW(sub_82395850) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82395850(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t sp = ctx.r1.u32;
  StoreBE32(base + static_cast<uint32_t>(sp - 16u), 0x82155680u);
  const uint32_t node = static_cast<uint32_t>(self + 332u);
  if (LoadBE32(base + static_cast<uint32_t>(self + 344u)) != 0u) {
    const uint32_t n1 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(n1 + 4u), p1);
    const uint32_t p2 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    const uint32_t n2 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    StoreBE32(base + static_cast<uint32_t>(p2 + 8u), n2);
  }
  StoreBE32(base + static_cast<uint32_t>(node + 12u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 348u), 0u);
  StoreBE32(base + self, 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 208u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 352u), 1u);
  const uint32_t f0_bits = LoadBE32(base + 0x820F7680u);
  uint32_t p_f16 = static_cast<uint32_t>(self + 4u);
  uint32_t p_f4 = static_cast<uint32_t>(self + 256u);
  uint32_t p_b = static_cast<uint32_t>(self + 319u);
  for (int i = 0; i < 12; ++i) {
    StoreBE32(base + static_cast<uint32_t>(p_f16 + 12u), f0_bits);
    p_f16 = static_cast<uint32_t>(p_f16 + 16u);
    StoreBE32(base + p_f16, f0_bits);
    StoreBE32(base + static_cast<uint32_t>(p_f4 - 44u), f0_bits);
    p_f4 = static_cast<uint32_t>(p_f4 + 4u);
    StoreBE32(base + p_f4, f0_bits);
    StoreBE8(base + static_cast<uint32_t>(p_b - 11u), 0u);
    p_b = static_cast<uint32_t>(p_b + 1u);
    StoreBE8(base + p_b, 0u);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), f0_bits);
}

// sub_823D99B8 (crackdown2_recomp.175.cpp:4183, 139L, 21c/19u, dir, r14+,lr,fp,hc:2)
REX_HOOK_RAW(sub_823D99B8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_823D99B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  const uint32_t r3_in = ctx.r3.u32;
  const uint32_t r4_in = ctx.r4.u32;
  const uint32_t r5_in = ctx.r5.u32;
  const uint32_t r6_in = ctx.r6.u32;
  const uint32_t r7_in = ctx.r7.u32;
  const uint32_t r8_in = ctx.r8.u32;
  const uint32_t r9_in = ctx.r9.u32;
  const uint32_t r10_in = ctx.r10.u32;
  if (r4_in == 0u || LoadBE8(base + r4_in) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83800C58u);
  ctx.r4.u64 = r3_in;
  sub_82657308(ctx, base);
  uint32_t font = ctx.r3.u32;
  if (font == 0u) {
    font = 0x831F6700u;
  }
  ctx.r3.u64 = r4_in;
  ctx.r4.u64 = font;
  sub_82656808(ctx, base);
  const uint32_t hash = ctx.r3.u32;
  const float f_res = static_cast<float>(ctx.f1.f64);
  const uint32_t sp = frame.sp;
  const uint32_t arg_ptr = LoadBE32(base + static_cast<uint32_t>(sp + 284u));
  const uint8_t arg_b = LoadBE8(base + static_cast<uint32_t>(sp + 295u));
  StoreBE32(base + static_cast<uint32_t>(sp + 80u), 0u);
  StoreBE32(base + static_cast<uint32_t>(sp + 84u), hash);
  StoreBE32(base + static_cast<uint32_t>(sp + 88u), arg_ptr);
  StoreBE32(base + static_cast<uint32_t>(sp + 92u), r5_in);
  StoreBE32(base + static_cast<uint32_t>(sp + 96u), r6_in);
  StoreBE32(base + static_cast<uint32_t>(sp + 100u), r10_in);
  StoreBE32(base + static_cast<uint32_t>(sp + 104u), r8_in);
  StoreBEF32(base + static_cast<uint32_t>(sp + 108u), f_res);
  StoreBE8(base + static_cast<uint32_t>(sp + 112u), 1u);
  StoreBE32(base + static_cast<uint32_t>(sp + 116u), r9_in);
  StoreBE8(base + static_cast<uint32_t>(sp + 120u), static_cast<uint8_t>(r7_in));
  StoreBE8(base + static_cast<uint32_t>(sp + 121u), arg_b);
  if (arg_ptr != 0u) {
    StoreBE8(base + static_cast<uint32_t>(sp + 112u), LoadBE8(base + static_cast<uint32_t>(arg_ptr + 73u)));
  }
  ctx.r3.u64 = static_cast<uint32_t>(sp + 80u);
  sub_82656458(ctx, base);
}

// sub_823E7460 (crackdown2_recomp.165.cpp:3654, 91L, 21c/10u, pure_leaf, )
REX_HOOK_RAW(sub_823E7460) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_823E7460(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t table = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(table + 4u));
  if (((flags >> 4) & 1u) != 0u) {
    const uint32_t key = LoadBE32(base + self);
    const uint32_t buckets = LoadBE32(base + static_cast<uint32_t>(table + 32u));
    int32_t idx = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(buckets + (key << 2))));
    uint32_t count = 0u;
    if (idx != -1) {
      const uint32_t nexts = LoadBE32(base + static_cast<uint32_t>(table + 64u));
      do {
        idx = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(nexts + (static_cast<uint32_t>(idx) << 2))));
        ++count;
      } while (idx != -1);
    }
    ctx.r3.u64 = count;
    return;
  }
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(table + 48u));
  if (cap == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  uint32_t entry_ptr = LoadBE32(base + static_cast<uint32_t>(table + 52u));
  uint32_t count = 0u;
  for (uint32_t i = 0u; i < cap; ++i, entry_ptr = static_cast<uint32_t>(entry_ptr + 8u)) {
    if (static_cast<int32_t>(LoadBE32(base + entry_ptr)) != -1) {
      const uint32_t keys = LoadBE32(base + static_cast<uint32_t>(table + 60u));
      const uint32_t target_key = LoadBE32(base + self);
      if (LoadBE32(base + static_cast<uint32_t>(keys + (i << 2))) == target_key) {
        ++count;
      }
    }
  }
  ctx.r3.u64 = count;
}

// sub_824386C0 (crackdown2_recomp.5.cpp:5925, 96L, 21c/11u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_824386C0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_824386C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t count = ctx.r4.u32;
  const uint32_t ch = ctx.r5.u32;
  const uint32_t cur_len = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  if ((0xFFFFFFFFu - cur_len) <= count) {
    sub_82F15F50(ctx, base);
  }
  if (count == 0u) {
    ctx.r3.u64 = self;
    return;
  }
  const uint32_t old_len = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  const uint32_t new_len = static_cast<uint32_t>(count + old_len);
  ctx.r3.u64 = self;
  ctx.r4.u64 = new_len;
  ctx.r5.u64 = 0u;
  sub_823A4350(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.u64 = self;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  ctx.r5.u64 = count;
  ctx.r6.u64 = ch;
  sub_826677D8(ctx, base);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  StoreBE32(base + static_cast<uint32_t>(self + 20u), new_len);
  const uint32_t buf = (cap >= 8u) ? LoadBE32(base + static_cast<uint32_t>(self + 4u)) : static_cast<uint32_t>(self + 4u);
  StoreBE16(base + static_cast<uint32_t>(buf + (new_len << 1)), 0u);
  ctx.r3.u64 = self;
}

// sub_8246A250 (crackdown2_recomp.129.cpp:6299, 194L, 21c/10u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_8246A250) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8246A250(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  if (LoadBE8(base + 0x838016F1u) != 0u ||
      LoadBE8(base + 0x838016F2u) != 0u ||
      LoadBE8(base + 0x838016F0u) != 0u ||
      LoadBE8(base + 0x8380165Bu) != 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  sub_82896070(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u || LoadBE8(base + 0x8308F6C7u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  sub_8264FA50(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t entry_ptr = static_cast<uint32_t>(self + (idx << 1));
  if (LoadBE8(base + static_cast<uint32_t>(entry_ptr + 7391u)) != 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 824u));
  const uint32_t str_obj = static_cast<uint32_t>(self + 800u);
  const uint32_t str_ptr = (cap >= 16u) ? LoadBE32(base + static_cast<uint32_t>(str_obj + 4u)) : static_cast<uint32_t>(str_obj + 4u);
  const uint32_t sp = frame.sp;
  StoreBE32(base + static_cast<uint32_t>(sp + 80u), str_ptr);
  const uint32_t flag_off = static_cast<uint32_t>(static_cast<uint32_t>(idx + 3695u) << 1);
  StoreBE8(base + static_cast<uint32_t>(sp + 84u), LoadBE8(base + static_cast<uint32_t>(self + flag_off)));
  if ((val & 0xFFu) != 0u) {
    const uint32_t vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 96u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      StoreBE8(base + static_cast<uint32_t>(self + flag_off), 0u);
      StoreBE8(base + static_cast<uint32_t>(entry_ptr + 7391u), 0u);
      ctx.r3.u64 = 0u;
      return;
    }
  }
  const uint32_t table_off = static_cast<uint32_t>((idx + (idx << 2)) << 2);
  ctx.r3.u64 = LoadBE32(base + 0x838009D4u);
  ctx.r4.u64 = static_cast<uint32_t>(0x830A7340u + table_off);
  ctx.r5.u64 = static_cast<uint32_t>(sp + 80u);
  sub_824A20E8(ctx, base);
  const uint32_t result = ctx.r3.u32;
  StoreBE8(base + static_cast<uint32_t>(self + flag_off), static_cast<uint8_t>(result));
  StoreBE8(base + static_cast<uint32_t>(entry_ptr + 7391u), static_cast<uint8_t>(result));
  ctx.r3.u64 = result;
}

// sub_8246DE48 (crackdown2_recomp.227.cpp:6212, 81L, 21c/5u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_8246DE48) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8246DE48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t list_obj = ctx.r4.u32;
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 580u))) != 3) {
    return;
  }
  uint32_t head = LoadBE32(base + static_cast<uint32_t>(list_obj + 4u));
  uint32_t node = LoadBE32(base + head);
  while (node != head) {
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    const uint32_t old_state = LoadBE32(base + static_cast<uint32_t>(item + 32u));
    if (static_cast<int32_t>(old_state) != 4) {
      uint32_t vtbl = LoadBE32(base + item);
      ctx.r3.u64 = item;
      ctx.r4.u64 = old_state;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 72u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      StoreBE32(base + static_cast<uint32_t>(item + 32u), 4u);
      vtbl = LoadBE32(base + item);
      ctx.r3.u64 = item;
      ctx.r4.u64 = 4u;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 76u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    node = LoadBE32(base + node);
    head = LoadBE32(base + static_cast<uint32_t>(list_obj + 4u));
  }
}

// sub_824E3DF0 (crackdown2_recomp.174.cpp:6857, 60L, 21c/9u, dir, r14+,lr)
REX_HOOK_RAW(sub_824E3DF0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_824E3DF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t bit = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t words = LoadBE32(base + self);
  if (bit >= 2u) {
    sub_824E3EB8(ctx, base);
  }
  const uint32_t word_off = (bit >> 3) & 0x1FFFFFFCu;
  const uint32_t mask = PpcSlw(1u, bit & 0x1Fu);
  const uint32_t val = LoadBE32(base + static_cast<uint32_t>(words + word_off)) & mask;
  ctx.r3.u64 = (val != 0u) ? 1u : 0u;
}

// sub_8260A8A0 (crackdown2_recomp.77.cpp:10295, 57L, 21c/6u, dir, r14+,lr,i64,hc:1)
REX_HOOK_RAW(sub_8260A8A0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8260A8A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint64_t b = ctx.r4.u64;
  ctx.r3.u64 = 16u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(obj + 4u), a);
  StoreBE64(base + static_cast<uint32_t>(obj + 8u), b);
  StoreBE32(base + obj, 0x821324B0u);
  ctx.r3.u64 = obj;
}

// sub_82652B48 (crackdown2_recomp.23.cpp:10620, 57L, 21c/5u, dir, r14+,lr,i64,hc:1)
REX_HOOK_RAW(sub_82652B48) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82652B48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint64_t b = ctx.r4.u64;
  ctx.r3.u64 = 16u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(obj + 4u), a);
  StoreBE64(base + static_cast<uint32_t>(obj + 8u), b);
  StoreBE32(base + obj, 0x8212CCDCu);
  ctx.r3.u64 = obj;
}

// sub_82922368 (crackdown2_recomp.59.cpp:16578, 86L, 21c/9u, dir, r14+,lr)
REX_HOOK_RAW(sub_82922368) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82922368(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self);
  const uint32_t target = static_cast<uint32_t>(self + static_cast<uint32_t>(idx * 9936u) + 16u);
  ctx.r3.u64 = target;
  sub_82920AE0(ctx, base);
  const uint32_t p0 = LoadBE32(base + target);
  const uint32_t flags = ~LoadBE32(base + static_cast<uint32_t>(p0 + 19892u));
  if (((flags >> 4) & 1u) != 0u) {
    const uint32_t count = LoadBE32(base + static_cast<uint32_t>(target + 112u));
    if (count != 0u) {
      const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(target + 108u));
      const uint32_t item = static_cast<uint32_t>(arr + (count << 3) - 8u);
      if (item != 0u) {
        const uint32_t info = LoadBE32(base + static_cast<uint32_t>(item + 4u));
        const uint32_t bit = PpcSlw(1u, (info >> 12) & 0xFu);
        if ((bit & 24702u) != 0u) {
          StoreBE32(base + static_cast<uint32_t>(target + 120u), item);
        }
      }
    }
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(target + 112u));
}

// sub_82947C20 (crackdown2_recomp.154.cpp:17955, 43L, 21c/7u, tailcall_only, tail)
REX_HOOK_RAW(sub_82947C20) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82947C20(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t table = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t slot_off = static_cast<uint32_t>(static_cast<uint32_t>(idx + 21u) << 2);
  const int32_t tag = static_cast<int32_t>(LoadBE32(base + obj));
  const uint32_t val = LoadBE32(base + static_cast<uint32_t>(table + slot_off));
  ctx.r4.u64 = val;
  if (tag == 5 || tag == 7) {
    const uint32_t inner = LoadBE32(base + static_cast<uint32_t>(obj + 4u));
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(inner + 8u));
    sub_8294B860(ctx, base);
    return;
  }
  ctx.r3.u64 = 0x82021250u;
}

// sub_82A03B88 (crackdown2_recomp.0.cpp:16175, 77L, 21c/20u, dir, r14+,lr)
REX_HOOK_RAW(sub_82A03B88) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A03B88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t node = ctx.r4.u32;
  if (node == 0u) {
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u))) != 14) {
    return;
  }
  const uint32_t child = LoadBE32(base + static_cast<uint32_t>(node + 16u));
  if (child == 0u) {
    StoreBE32(base + static_cast<uint32_t>(node + 20u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 24u), 0u);
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(child + 4u))) == 9) {
    StoreBE32(base + static_cast<uint32_t>(node + 20u), LoadBE32(base + static_cast<uint32_t>(child + 28u)));
    StoreBE32(base + static_cast<uint32_t>(node + 24u), LoadBE32(base + static_cast<uint32_t>(child + 32u)));
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(node + 20u), 1u);
  ctx.r4.u64 = child;
  sub_82A01F50(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(node + 24u), ctx.r3.u32);
}

// sub_82A2B830 (crackdown2_recomp.38.cpp:19493, 68L, 21c/8u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_82A2B830) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A2B830(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if (a == 0u || b == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = b;
  ctx.r4.u64 = 0x24810000u;
  sub_8264DEF0(ctx, base);
  const uint32_t found = ctx.r3.u32;
  if (found == 0u) {
    ctx.r3.u64 = a;
    ctx.r4.u64 = 0x820507E4u;
    sub_829A7C40(ctx, base);
  }
  ctx.r3.u64 = found;
}

// sub_82A77868 (crackdown2_recomp.20.cpp:21682, 115L, 21c/14u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82A77868) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A77868(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = 116u;
  ctx.r5.u64 = 5u;
  sub_82A774D8(ctx, base);
  const uint32_t res = ctx.r3.u32;
  const uint32_t p16 = static_cast<uint32_t>(res + 16u);
  const uint32_t p24 = static_cast<uint32_t>(res + 24u);
  const uint32_t p32 = static_cast<uint32_t>(res + 32u);
  StoreBE32(base + static_cast<uint32_t>(res + 16u), static_cast<uint32_t>(p16 + 4u) | 1u);
  StoreBE32(base + static_cast<uint32_t>(res + 20u), static_cast<uint32_t>(p16 - 36u) | 1u);
  StoreBE32(base + static_cast<uint32_t>(res + 24u), static_cast<uint32_t>(p24 + 4u) | 1u);
  StoreBE32(base + static_cast<uint32_t>(res + 28u), static_cast<uint32_t>(p24 - 36u) | 1u);
  StoreBE32(base + static_cast<uint32_t>(res + 32u), static_cast<uint32_t>(p32 + 4u) | 1u);
  StoreBE32(base + static_cast<uint32_t>(res + 36u), static_cast<uint32_t>(p32 - 36u) | 1u);
  const uint32_t w68 = LoadBE32(base + static_cast<uint32_t>(res + 68u));
  StoreBE32(base + static_cast<uint32_t>(res + 68u), (w68 & 0xF0000000u) | 1u);
  const uint32_t seq = LoadBE32(base + static_cast<uint32_t>(self + 92u));
  StoreBE32(base + static_cast<uint32_t>(self + 92u), static_cast<uint32_t>(seq + 1u));
  const uint32_t w76 = LoadBE32(base + static_cast<uint32_t>(res + 76u));
  const uint32_t w48 = LoadBE32(base + static_cast<uint32_t>(res + 48u));
  StoreBE32(base + static_cast<uint32_t>(res + 48u), (w48 & 0xFFF80000u) | (seq & 0x0007FFFFu));
  const uint32_t s32 = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  uint32_t new76 = (w76 & 0xFFF80000u) | (s32 & 0x0007FFFFu);
  StoreBE32(base + static_cast<uint32_t>(res + 76u), new76);
  if ((LoadBE32(base + static_cast<uint32_t>(self + 40u)) & 0x20000000u) != 0u) {
    new76 |= 0x00080000u;
    StoreBE32(base + static_cast<uint32_t>(res + 76u), new76);
  }
  ctx.r3.u64 = res;
}

// sub_82AC9090 (crackdown2_recomp.107.cpp:21193, 65L, 21c/2u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82AC9090) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82AC9090(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(arg4 + 12u));
  sub_82A7B8F0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  uint32_t w = (LoadBE32(base + obj) & 0xF1FFFFFFu) | 0x02000000u;
  StoreBE32(base + obj, w);
  const uint32_t src = LoadBE32(base + arg4);
  const uint32_t shifted = PpcSrw((src >> 5) & 0xFFu, arg5 << 1);
  w = (w & 0xFFFFFC9Fu) | 7296u | ((shifted << 5) & 0x60u);
  StoreBE32(base + obj, w);
  ctx.r3.u64 = obj;
}

// sub_82B301C8 (crackdown2_recomp.155.cpp:20500, 16L, 21c/12u, tailcall_only, fp,tail)
REX_HOOK_RAW(sub_82B301C8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B301C8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t off = static_cast<uint32_t>(static_cast<uint32_t>(ctx.r4.u32 + 11u) << 2);
  ctx.r4.u64 = ctx.r5.u64;
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + off)));
  sub_82B2FF50(ctx, base);
}

// sub_82B509C8 (crackdown2_recomp.73.cpp:22687, 69L, 21c/13u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82B509C8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B509C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t num_bits = ctx.r3.u32;
  const uint32_t alloc = ctx.r4.u32;
  const uint32_t num_words = (static_cast<uint32_t>(num_bits + 31u) >> 5) & 0x07FFFFFFu;
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = static_cast<uint32_t>(static_cast<uint32_t>(num_words + 3u) << 2);
  sub_82B2AFF0(ctx, base);
  const uint32_t blk = ctx.r3.u32;
  StoreBE32(base + blk, alloc);
  StoreBE32(base + static_cast<uint32_t>(blk + 8u), num_bits);
  const uint32_t hdr = static_cast<uint32_t>(blk + 4u);
  StoreBE32(base + hdr, num_words);
  if (num_words != 0u) {
    uint32_t p = static_cast<uint32_t>(hdr + 4u);
    uint32_t i = 0u;
    do {
      p = static_cast<uint32_t>(p + 4u);
      StoreBE32(base + p, 0u);
      ++i;
    } while (i < LoadBE32(base + hdr));
  }
  ctx.r3.u64 = hdr;
}

// sub_82B6F510 (crackdown2_recomp.196.cpp:22679, 17L, 21c/13u, pure_leaf, )
REX_HOOK_RAW(sub_82B6F510) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B6F510(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  const uint32_t n1 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  StoreBE32(base + static_cast<uint32_t>(p1 + 8u), n1);
  const uint32_t n2 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  const uint32_t p2 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  StoreBE32(base + static_cast<uint32_t>(n2 + 4u), p2);
}

// sub_82BD3280 (crackdown2_recomp.212.cpp:20362, 42L, 21c/17u, dir+ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82BD3280) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82BD3280(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t child = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  const uint32_t vtbl = LoadBE32(base + child);
  ctx.r3.u64 = child;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 68u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = self;
  sub_82BD3120(ctx, base);
}

// sub_82CE4A00 (crackdown2_recomp.180.cpp:26597, 124L, 21c/20u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_82CE4A00) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82CE4A00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  uint32_t size = ctx.r4.u32;
  const uint32_t mode = LoadBE32(base + static_cast<uint32_t>(self + 28u));
  const uint32_t rem = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if (mode == 0u) {
    if (size >= rem) {
      size = rem;
    }
    const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    StoreBE32(base + static_cast<uint32_t>(self + 8u), static_cast<uint32_t>(rem - size));
    StoreBE32(base + static_cast<uint32_t>(self + 24u), static_cast<uint32_t>(cur + size));
    ctx.r3.u64 = cur;
    return;
  }
  if (size <= rem) {
    const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    StoreBE32(base + static_cast<uint32_t>(self + 8u), static_cast<uint32_t>(rem - size));
    StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(cur + size));
    ctx.r3.u64 = cur;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
  ctx.r4.u64 = size;
  sub_82CBC9F0(ctx, base);
  const uint32_t buf = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 20u), buf);
  if (buf != 0u) {
    const uint32_t out_read_addr = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = buf;
    ctx.r5.u64 = size;
    ctx.r6.u64 = out_read_addr;
    sub_82CE4228(ctx, base);
    if (ctx.r3.s32 != 1 || LoadBE32(base + out_read_addr) != size) {
      ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 20u));
      sub_82CBCB20(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
    }
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 20u));
}

// sub_82D13170 (crackdown2_recomp.210.cpp:26197, 9L, 21c/10u, tailcall_only, tiny,tail,imp:1)
REX_HOOK_RAW(sub_82D13170) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82D13170(ctx, base);
    return;
  }
  ctx.r3.u64 = 0x832E1A54u;
  __imp__RtlLeaveCriticalSection(ctx, base);
}

// sub_82D9D650 (crackdown2_recomp.82.cpp:28709, 21L, 21c/19u, pure_leaf, )
REX_HOOK_RAW(sub_82D9D650) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82D9D650(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 20u), ctx.r4.u32);
  StoreBE32(base + self, 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), 512u);
  StoreBE8(base + static_cast<uint32_t>(self + 16u), 0u);
}

// sub_82D9D678 (crackdown2_recomp.89.cpp:28897, 11L, 21c/20u, tailcall_only, tail,hc:1)
REX_HOOK_RAW(sub_82D9D678) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82D9D678(ctx, base);
    return;
  }
  const uint32_t p = LoadBE32(base + ctx.r3.u32);
  ctx.r3.u64 = p;
  if (p == 0u) {
    return;
  }
  sub_82D988C0(ctx, base);
}

// sub_82DB4448 (crackdown2_recomp.147.cpp:28557, 59L, 21c/17u, dir, r14+,lr)
REX_HOOK_RAW(sub_82DB4448) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DB4448(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  uint32_t val = ctx.r4.u32;
  if (val != 0u) {
    const uint32_t cached = LoadBE32(base + static_cast<uint32_t>(val + 128u));
    if (cached != 0u) {
      val = cached;
    } else {
      ctx.r3.u64 = val;
      sub_82DB91B0(ctx, base);
      val = ctx.r3.u32;
    }
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = val;
  sub_8227CE48(ctx, base);
}

// sub_82DF75B0 (crackdown2_recomp.218.cpp:27391, 113L, 21c/15u, dir, r14+,lr)
REX_HOOK_RAW(sub_82DF75B0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DF75B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self);
  if (cur == 0u || cur >= LoadBE32(base + static_cast<uint32_t>(self + 4u))) {
    return;
  }
  if (LoadBE32(base + static_cast<uint32_t>(self + 88u)) == 0u) {
    const uint32_t h4 = LoadBE16(base + static_cast<uint32_t>(cur + 4u));
    StoreBE32(base + static_cast<uint32_t>(self + 88u), (h4 >> 12) & 0xFFFFFu);
  }
  StoreBE32(base + self, static_cast<uint32_t>(cur + 8u));
  const uint32_t h12 = LoadBE16(base + static_cast<uint32_t>(cur + 12u));
  if ((h12 & 0xFFFFF000u) != 0u && LoadBE32(base + static_cast<uint32_t>(self + 88u)) > 0u) {
    const uint32_t sub = static_cast<uint32_t>(self + 12u);
    ctx.r3.u64 = sub;
    sub_82EA1280(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      ctx.r3.u64 = sub;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 88u));
      sub_82EA1A50(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(self + 88u), 0u);
    }
  }
  ctx.r3.u64 = self;
  sub_82E11EE0(ctx, base);
}

// sub_82E74810 (crackdown2_recomp.213.cpp:28761, 48L, 21c/3u, dir, r14+,lr,fp)
REX_HOOK_RAW(sub_82E74810) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82E74810(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  auto fctiwz_to_u32 = [](double v) -> uint32_t {
    if (std::isnan(v) || v <= -2147483648.0) return 0x80000000u;
    if (v >= 2147483647.0) return 0x7FFFFFFFu;
    return static_cast<uint32_t>(static_cast<int32_t>(v));
  };
  const uint32_t self = ctx.r3.u32;
  const uint32_t a = fctiwz_to_u32(ctx.f1.f64);
  const uint32_t b = fctiwz_to_u32(ctx.f2.f64);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 80u), static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(a))));
  ctx.r3.u64 = static_cast<uint32_t>(self + 12u);
  ctx.r4.u64 = a;
  ctx.r5.u64 = b;
  sub_82E81198(ctx, base);
  StoreBE8(base + static_cast<uint32_t>(self + 133u), 0u);
}

// sub_82ECBBA8 (crackdown2_recomp.177.cpp:30781, 35L, 21c/21u, dir, lr)
REX_HOOK_RAW(sub_82ECBBA8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82ECBBA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82ECBB00(ctx, base);
  if (ctx.r3.s32 == 0) {
    ctx.r4.u64 = 0x820D1FF4u;
    sub_82EC9210(ctx, base);
  }
}

// sub_82F2A138 (crackdown2_recomp.82.cpp:32740, 13L, 21c/21u, tailcall_only, tail,imp:1)
REX_HOOK_RAW(sub_82F2A138) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F2A138(ctx, base);
    return;
  }
  const uint32_t off = static_cast<uint32_t>(ctx.r3.u32 << 3);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(0x8308D318u + off));
  __imp__RtlLeaveCriticalSection(ctx, base);
}

// sub_82246CD8 (crackdown2_recomp.207.cpp:497, 71L, 20c/15u, pure_leaf, fp)
REX_HOOK_RAW(sub_82246CD8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82246CD8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t id = ctx.r4.s32;
  int32_t slot = -1;
  if (static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 1208u))) == id) {
    slot = 4;
  } else if (static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 1416u))) == id) {
    slot = 5;
  }
  if (slot < 0) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x820F7680u));
    return;
  }
  const uint32_t entry = static_cast<uint32_t>(self + static_cast<uint32_t>(slot * 208));
  const uint32_t denom_ptr = LoadBE32(base + static_cast<uint32_t>(entry + 196u));
  if (denom_ptr == 0u) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x830BD4CCu));
    ctx.f1.u64 ^= 0x8000000000000000ULL;
    return;
  }
  const double num = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(entry + 284u)));
  const double den = static_cast<double>(LoadBEF32(base + denom_ptr));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(num / den));
}

// sub_823709D8 (crackdown2_recomp.60.cpp:3465, 45L, 20c/19u, pure_leaf, )
REX_HOOK_RAW(sub_823709D8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_823709D8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 36u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 40u));
  while (cur != end) {
    const uint32_t p = LoadBE32(base + static_cast<uint32_t>(cur + 12u));
    if (p != 0u) {
      const uint32_t adj = static_cast<uint32_t>(p - 28u);
      if (adj != 0u && adj == target) {
        ctx.r3.u64 = 1u;
        return;
      }
    }
    cur = static_cast<uint32_t>(cur + 16u);
  }
  ctx.r3.u64 = 0u;
}

// sub_8243EFD8 (crackdown2_recomp.78.cpp:4843, 47L, 20c/4u, dir, r14+,lr)
REX_HOOK_RAW(sub_8243EFD8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8243EFD8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 7u);
  StoreBE16(base + static_cast<uint32_t>(self + 4u), 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x820FA91Cu;
  ctx.r5.u64 = arg;
  sub_8243EED0(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82547610 (crackdown2_recomp.74.cpp:7847, 89L, 20c/16u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82547610) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82547610(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle_ptr = ctx.r4.u32;
  if (handle_ptr == 0u) {
    return;
  }
  const uint32_t obj = LoadBE32(base + handle_ptr);
  if (obj == 0u) {
    return;
  }
  for (int i = 0; i < 10; ++i) {
    const uint32_t slot_off = static_cast<uint32_t>(4864u + static_cast<uint32_t>(i) * 32u);
    if (LoadBE32(base + static_cast<uint32_t>(self + slot_off + 16u)) == obj) {
      ctx.r3.u64 = static_cast<uint32_t>(self + slot_off);
      sub_82302638(ctx, base);
      break;
    }
  }
  const uint32_t reloaded = LoadBE32(base + handle_ptr);
  const uint32_t ref = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(reloaded + 112u)) - 1u);
  StoreBE32(base + static_cast<uint32_t>(reloaded + 112u), ref);
  if (ref == 0u) {
    ctx.r3.u64 = reloaded;
    sub_8245C7F0(ctx, base);
  }
  StoreBE32(base + handle_ptr, 0u);
}

// sub_8255E200 (crackdown2_recomp.20.cpp:8076, 79L, 20c/13u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8255E200) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8255E200(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t h1 = LoadBE32(base + static_cast<uint32_t>(self + 436u));
  if ((h1 & 0x80000000u) == 0u) {
    const uint32_t p13 = LoadBE32(base + ctx.r13.u32);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(p13 + 4u));
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 428u));
    ctx.r5.u64 = h1 << 5;
    ctx.r6.u64 = 20u;
    sub_82BA45A8(ctx, base);
  }
  const uint32_t h2 = LoadBE32(base + static_cast<uint32_t>(self + 424u));
  if ((h2 & 0x80000000u) == 0u) {
    const uint32_t p13 = LoadBE32(base + ctx.r13.u32);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(p13 + 4u));
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 416u));
    ctx.r5.u64 = h2 << 2;
    ctx.r6.u64 = 20u;
    sub_82BA45A8(ctx, base);
  }
  ctx.r3.u64 = self;
  sub_8254E568(ctx, base);
}

// sub_82675CC0 (crackdown2_recomp.45.cpp:11224, 79L, 20c/14u, pure_leaf, )
REX_HOOK_RAW(sub_82675CC0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82675CC0(ctx, base);
    return;
  }
  const uint8_t flag = LoadBE8(base + 0x8392B960u);
  const uint32_t ptr = LoadBE32(base + 0x8392B958u);
  uint32_t val = 0u;
  if (flag != 0u) {
    if (ptr != 0u) {
      const uint32_t b = LoadBE8(base + static_cast<uint32_t>(ptr + 42u));
      val = (b == 255u) ? 0u : b;
    } else {
      val = 0u;
    }
  } else {
    val = (ptr != 0u) ? LoadBE8(base + static_cast<uint32_t>(ptr + 42u)) : 255u;
  }
  ctx.r3.u64 = (val != 255u) ? 1u : 0u;
}

// sub_82681640 (crackdown2_recomp.59.cpp:10425, 127L, 20c/1u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_82681640) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82681640(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t str_arg = ctx.r3.u32;
  const uint32_t map_addr = 0x83840B40u;
  const uint32_t sp = frame.sp;
  ctx.r3.u64 = static_cast<uint32_t>(sp + 80u);
  ctx.r4.u64 = map_addr;
  ctx.r5.u64 = str_arg;
  sub_82679CD8(ctx, base);
  const uint32_t end_node = LoadBE32(base + static_cast<uint32_t>(map_addr + 4u));
  const uint32_t found = LoadBE32(base + static_cast<uint32_t>(sp + 80u));
  if (found != end_node) {
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(found + 36u));
    const uint32_t key_str = static_cast<uint32_t>(found + 12u);
    const uint32_t key_ptr = (cap >= 8u) ? LoadBE32(base + static_cast<uint32_t>(key_str + 4u)) : static_cast<uint32_t>(key_str + 4u);
    ctx.r3.u64 = str_arg;
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(str_arg + 20u));
    ctx.r5.u64 = key_ptr;
    ctx.r6.u64 = LoadBE32(base + static_cast<uint32_t>(found + 32u));
    sub_8243A188(ctx, base);
    if (ctx.r3.s32 >= 0) {
      ctx.r3.u64 = static_cast<uint32_t>(found + 40u);
      return;
    }
  }
  StoreBE32(base + static_cast<uint32_t>(sp + 116u), 0u);
  StoreBE32(base + static_cast<uint32_t>(sp + 120u), 7u);
  StoreBE16(base + static_cast<uint32_t>(sp + 100u), 0u);
  ctx.r3.u64 = static_cast<uint32_t>(sp + 96u);
  ctx.r4.u64 = str_arg;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 0xFFFFFFFFu;
  sub_82438418(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(sp + 124u), 0u);
  ctx.r3.u64 = static_cast<uint32_t>(sp + 80u);
  ctx.r4.u64 = found;
  ctx.r5.u64 = static_cast<uint32_t>(sp + 96u);
  sub_82681718(ctx, base);
  const uint32_t inserted = LoadBE32(base + ctx.r3.u32);
  if (LoadBE32(base + static_cast<uint32_t>(sp + 120u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(sp + 100u));
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = static_cast<uint32_t>(inserted + 40u);
}

// sub_82782AE8 (crackdown2_recomp.141.cpp:14263, 71L, 20c/10u, pure_leaf, fp)
REX_HOOK_RAW(sub_82782AE8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82782AE8(ctx, base);
    return;
  }
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t src_base = ctx.r4.u32;
  const uint32_t count = LoadBE16(base + static_cast<uint32_t>(src_base + 1536u));
  uint32_t elem_ptr = src_base;
  if (count != 0u) {
    // count is in [1, 65535], so signed modulo cannot trap or overflow.
    int32_t idx = ctx.r5.s32 % static_cast<int32_t>(count);
    if (idx < 0) {
      idx += static_cast<int32_t>(count);
    }
    elem_ptr = static_cast<uint32_t>(src_base + (static_cast<uint32_t>(idx) << 4));
  }
  StoreBE32(base + out_ptr, LoadBE32(base + elem_ptr));
  StoreBE32(base + static_cast<uint32_t>(out_ptr + 4u), LoadBE32(base + static_cast<uint32_t>(elem_ptr + 4u)));
  StoreBE32(base + static_cast<uint32_t>(out_ptr + 8u), LoadBE32(base + static_cast<uint32_t>(elem_ptr + 8u)));
  StoreBE32(base + static_cast<uint32_t>(out_ptr + 12u), LoadBE32(base + 0x8208E84Cu));
}

// sub_82885CA0 (crackdown2_recomp.104.cpp:15647, 53L, 20c/15u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82885CA0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82885CA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t existing = LoadBE32(base + 0x83801634u);
  if (existing != 0u) {
    ctx.r3.u64 = existing;
    return;
  }
  ctx.r3.u64 = 8u;
  sub_8264DDA0(ctx, base);
  uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    sub_82885CF8(ctx, base);
    obj = ctx.r3.u32;
  }
  StoreBE32(base + 0x83801634u, obj);
  ctx.r3.u64 = obj;
}

// sub_828B2F28 (crackdown2_recomp.217.cpp:16584, 46L, 20c/10u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_828B2F28) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_828B2F28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = 8u;
  sub_8230FCE0(ctx, base);
  const uint32_t mgr = LoadBE32(base + 0x838016BCu);
  StoreBE32(base + static_cast<uint32_t>(mgr + 336u), self);
  ctx.r3.u64 = 21u;
  ctx.r4.u64 = self;
  ctx.r5.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
  sub_828950E8(ctx, base);
}

// sub_82919018 (crackdown2_recomp.116.cpp:16156, 160L, 20c/10u, dir, r14+,lr)
REX_HOOK_RAW(sub_82919018) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82919018(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  auto to_gpu_addr = [](uint32_t addr) -> uint32_t {
    const uint32_t hi = (((addr >> 20) & 0xFFFu) + 512u) & 0x1000u;
    const uint32_t lo = addr & 0x1FFFFFFFu;
    return static_cast<uint32_t>((hi + lo) - 0x40000000u);
  };
  const uint32_t self = ctx.r3.u32;
  const uint32_t p4 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (p4 != 0u) {
    StoreBE32(base + p4, to_gpu_addr(LoadBE32(base + static_cast<uint32_t>(self + 12u))));
  }
  const uint32_t sz = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  ctx.r4.u64 = sz >> 2;
  ctx.r5.u64 = 128u;
  sub_8226A0F0(ctx, base);
  uint32_t buf = ctx.r3.u32;
  if (buf == 0u) {
    const uint32_t pool = LoadBE32(base + static_cast<uint32_t>(self + 20u));
    buf = LoadBE32(base + static_cast<uint32_t>(pool + 16936u));
    StoreBE32(base + self, 0u);
  } else {
    StoreBE32(base + buf, to_gpu_addr(static_cast<uint32_t>(buf + 4u)));
    const uint32_t p12 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    if (p12 != 0u) {
      StoreBE32(base + p12, to_gpu_addr(buf));
    } else {
      StoreBE32(base + self, buf);
    }
    const uint32_t gpu = to_gpu_addr(buf);
    const uint32_t sz2 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    ctx.r3.u64 = gpu;
    ctx.r4.u64 = static_cast<uint32_t>(gpu + sz2);
    sub_82369278(ctx, base);
  }
  const uint32_t sz3 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  const uint32_t start = static_cast<uint32_t>(buf + 4u);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), buf);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), start);
  StoreBE32(base + static_cast<uint32_t>(self + 16u), static_cast<uint32_t>(buf + (static_cast<uint32_t>(sz3 - 4u) & 0xFFFFFFFCu)));
  ctx.r3.u64 = start;
}

// sub_82922498 (crackdown2_recomp.58.cpp:17457, 28L, 20c/7u, pure_leaf, )
REX_HOOK_RAW(sub_82922498) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82922498(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self);
  const uint32_t node = static_cast<uint32_t>(self + static_cast<uint32_t>(idx * 9936u));
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 96u))) < 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(node + 124u));
  ctx.r3.u64 = static_cast<uint32_t>(arr + (ctx.r4.u32 << 3));
}

// sub_82953748 (crackdown2_recomp.123.cpp:18706, 131L, 20c/16u, dir, r14+,lr)
REX_HOOK_RAW(sub_82953748) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82953748(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t v1 = ctx.r4.u32;
  const uint32_t v2 = ctx.r5.u32;
  const uint32_t obj = LoadBE32(base + self);
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  ctx.r5.u64 = count;
  ctx.r6.u64 = 255u;
  ctx.r7.u64 = count;
  ctx.r8.u64 = 255u;
  ctx.r9.u64 = count;
  sub_82953178(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), 0xFFFFFFFFu);
  const int32_t cap1 = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 44u)));
  const int32_t next1 = static_cast<int32_t>(static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 24u)) + 1u));
  if (next1 > cap1) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(obj + 12u));
    ctx.r5.u64 = static_cast<uint32_t>(obj + 44u);
    ctx.r6.u64 = 4u;
    ctx.r7.u64 = 0x7FFFFFFDu;
    ctx.r8.u64 = 0x82021A00u;
    sub_82945708(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(obj + 12u), ctx.r3.u32);
  }
  const uint32_t pos1 = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  StoreBE32(base + static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 12u)) + (pos1 << 2)), v1);
  const int32_t cap2 = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 48u)));
  const int32_t next2 = static_cast<int32_t>(static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 24u)) + 1u));
  if (next2 > cap2) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(obj + 20u));
    ctx.r5.u64 = static_cast<uint32_t>(obj + 48u);
    ctx.r6.u64 = 4u;
    ctx.r7.u64 = 0x7FFFFFFDu;
    ctx.r8.u64 = 0x82021A00u;
    sub_82945708(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(obj + 20u), ctx.r3.u32);
  }
  const uint32_t pos2 = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  StoreBE32(base + static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 20u)) + (pos2 << 2)), v2);
  const uint32_t old_count = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  StoreBE32(base + static_cast<uint32_t>(self + 24u), static_cast<uint32_t>(old_count + 1u));
  ctx.r3.u64 = old_count;
}

// sub_829551C0 (crackdown2_recomp.225.cpp:18229, 7L, 20c/18u, tailcall_only, tiny,tail)
REX_HOOK_RAW(sub_829551C0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_829551C0(ctx, base);
    return;
  }
  ctx.r4.u64 = 0u;
  sub_82959E10(ctx, base);
}

// sub_829564E8 (crackdown2_recomp.145.cpp:17469, 92L, 20c/15u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_829564E8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_829564E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t state = ctx.r3.u32;
  uint32_t val = ctx.r4.u32;
  uint32_t res = 0u;
  if ((val & 0x80000000u) == 0u) {
    ctx.r3.u64 = (val >> 24) & 0x40u;
    ctx.r4.u64 = state;
    sub_8295A0A0(ctx, base);
    res = ctx.r3.u32;
  } else {
    if ((val & 0x0F000000u) == 0u) {
      val |= 0x0C000000u;
    }
    const uint32_t table_entry = LoadBE32(base + static_cast<uint32_t>(0x8306565Cu + ((val >> 26) & 0xCu)));
    ctx.r3.u64 = state;
    ctx.r4.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
    ctx.r5.u64 = PpcSlw(1u, (val >> 24) & 0xFu);
    ctx.r6.u64 = table_entry;
    sub_829559A8(ctx, base);
    res = ctx.r3.u32;
    if (res != 0u && (val & 0x40000000u) != 0u) {
      ctx.r3.u64 = res;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = state;
      sub_82F21F60(ctx, base);
    }
  }
  ctx.r3.u64 = res;
}

// ===== Wave 19 Part 2 (44 hooks) =====

// sub_82958A10 (crackdown2_recomp.49.cpp:18302, 20L, 20c/20u)
REX_HOOK_RAW(sub_82958A10) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82958A10(ctx, base);
    return;
  }
  const uint32_t flag = LoadBE32(base + static_cast<uint32_t>(ctx.r13.u32 + 336u));
  if (flag != 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t tls = LoadBE32(base + static_cast<uint32_t>(ctx.r13.u32 + 256u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(tls + 352u));
}

// sub_82A5C130 (crackdown2_recomp.141.cpp:21308, 71L, 20c/6u)
REX_HOOK_RAW(sub_82A5C130) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A5C130(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 132u));
  while (node != 0u) {
    ctx.r3.u64 = static_cast<uint32_t>(node + 8u);
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 4088;
    sub_82F21F60(ctx, base);
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(self + 132u));
  StoreBE32(base + static_cast<uint32_t>(self + 144u), static_cast<uint32_t>(head + 8u));
  StoreBE32(base + static_cast<uint32_t>(self + 140u), head);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 132;
  sub_82F21F60(ctx, base);
  ctx.r3.u64 = self;
  sub_82A5C060(ctx, base);
}

// sub_82A677D0 (crackdown2_recomp.17.cpp:20564, 50L, 20c/14u)
REX_HOOK_RAW(sub_82A677D0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A677D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (self == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82058A1Cu;
    ctx.r6.u64 = 0x82058930u;
    ctx.r7.s64 = 3596;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
}

// sub_82A970E0 (crackdown2_recomp.248.cpp:20684, 98L, 20c/15u)
REX_HOOK_RAW(sub_82A970E0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A970E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t pool = static_cast<uint32_t>(ctx.r3.u32 + 812u);
  const uint32_t size = ctx.r4.u32;
  if (size > 132u) {
    ctx.r3.u64 = pool;
    ctx.r4.u64 = size;
    sub_82A6F878(ctx, base);
    return;
  }
  const uint32_t tail = LoadBE32(base + static_cast<uint32_t>(pool + 140u));
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(pool + 144u));
  const uint32_t rem = static_cast<uint32_t>(tail - cur + 4096u);
  if (rem >= size) {
    StoreBE32(base + static_cast<uint32_t>(pool + 144u), static_cast<uint32_t>(cur + size));
    ctx.r3.u64 = cur;
    return;
  }
  const uint32_t offset = static_cast<uint32_t>(((size >> 2) - 1u) << 2);
  const uint32_t bucket = static_cast<uint32_t>(pool + offset);
  const uint32_t node = LoadBE32(base + bucket);
  if (node != 0u) {
    StoreBE32(base + bucket, LoadBE32(base + node));
    ctx.r3.u64 = node;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = size;
    sub_82F21F60(ctx, base);
    ctx.r3.u64 = node;
    return;
  }
  ctx.r3.u64 = pool;
  ctx.r4.u64 = size;
  sub_82A6EF58(ctx, base);
}

// sub_82AC0B38 (crackdown2_recomp.165.cpp:19888, 111L, 20c/15u)
REX_HOOK_RAW(sub_82AC0B38) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82AC0B38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t obj = ctx.r4.u32;
  uint32_t flags = LoadBE32(base + static_cast<uint32_t>(obj + 8u));
  uint32_t sum = 0u;
  if ((flags & 0x380000u) != 0u) {
    const uint32_t count = (flags >> 19) & 0x7u;
    const uint32_t arr = static_cast<uint32_t>(obj + 44u);
    for (uint32_t i = 0u; i < count; ++i) {
      const uint32_t item = LoadBE32(base + static_cast<uint32_t>(arr + (i << 2)));
      const uint32_t key = LoadBE32(base + static_cast<uint32_t>(item + 12u));
      bool duplicate = false;
      for (uint32_t j = 0u; j < i; ++j) {
        const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(arr + (j << 2)));
        if (LoadBE32(base + static_cast<uint32_t>(prev + 12u)) == key) {
          duplicate = true;
          break;
        }
      }
      if (!duplicate) {
        const uint32_t key_flags = LoadBE32(base + static_cast<uint32_t>(key + 8u));
        sum = static_cast<uint32_t>(sum + ((key_flags >> 14) & 0x7u));
      }
    }
    if (sum > 4u) {
      ctx.r4.s64 = 4800;
      sub_82A5BF70(ctx, base);
    }
  }
  uint32_t mask = static_cast<uint32_t>(PpcSlw(1u, sum) - 1u);
  mask = ((sum << 13) & 0xE000u) | (mask & 0xFFFF1FFFu);
  flags = ((mask << 1) & 0x1Eu) | (flags & 0xFFFFFFE1u);
  flags = ((mask << 1) & 0x1C000u) | (flags & 0xFFFE3FFFu);
  StoreBE32(base + static_cast<uint32_t>(obj + 8u), flags);
}

// sub_82B1A500 (crackdown2_recomp.171.cpp:21434, 59L, 20c/16u)
REX_HOOK_RAW(sub_82B1A500) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B1A500(ctx, base);
    return;
  }
  uint32_t node = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t elem_size = LoadBE32(base + static_cast<uint32_t>(node + 16u));
  do {
    const uint32_t start = LoadBE32(base + static_cast<uint32_t>(node + 12u));
    if (ptr >= start) {
      const uint32_t count = LoadBE32(base + static_cast<uint32_t>(node + 20u));
      const uint32_t end = static_cast<uint32_t>(start + static_cast<uint32_t>(count * elem_size));
      if (ptr <= end) {
        break;
      }
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 28u));
  } while (node != 0u);
  if (node == 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(node + 12u));
  StoreBE32(base + ptr, LoadBE32(base + head));
  StoreBE32(base + head, ptr);
  const uint32_t free_count = LoadBE32(base + static_cast<uint32_t>(node + 24u));
  StoreBE32(base + static_cast<uint32_t>(node + 24u), static_cast<uint32_t>(free_count + 1u));
  ctx.r3.s64 = 0;
}

// sub_82B6F568 (crackdown2_recomp.168.cpp:23170, 23L, 20c/12u)
REX_HOOK_RAW(sub_82B6F568) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B6F568(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  const uint32_t sentinel = static_cast<uint32_t>(self + 12u);
  uint32_t count = 0u;
  while (cur != sentinel) {
    cur = LoadBE32(base + static_cast<uint32_t>(cur + 8u));
    count = static_cast<uint32_t>(count + 1u);
  }
  ctx.r3.u64 = count;
}

// sub_82B70178 (crackdown2_recomp.186.cpp:21856, 47L, 20c/11u)
REX_HOOK_RAW(sub_82B70178) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B70178(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t list = LoadBE32(base + static_cast<uint32_t>(self + 40u));
  ctx.r3.u64 = list;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(list + 4u));
  sub_82B6F7C8(ctx, base);
  StoreBE32(base + ctx.r3.u32, val);
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  StoreBE32(base + static_cast<uint32_t>(self + 24u), static_cast<uint32_t>(count + 1u));
}

// sub_82C40B98 (crackdown2_recomp.238.cpp:23007, 151L, 20c/17u)
REX_HOOK_RAW(sub_82C40B98) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82C40B98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t out = ctx.r3.u32;
  const float zero_f = LoadBEF32(base + 0x8211499Cu);
  const double zero_d = static_cast<double>(zero_f);
  StoreBEF32(base + out, zero_f);
  StoreBEF32(base + static_cast<uint32_t>(out + 4u), zero_f);
  StoreBEF32(base + static_cast<uint32_t>(out + 8u), zero_f);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82405928(ctx, base);
  const double z = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 88u)));
  const double x = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 80u)));
  double angle_y = zero_d;
  if (!(z == zero_d)) {
    ctx.f1.f64 = static_cast<double>(static_cast<float>(x / z));
    sub_82F18058(ctx, base);
    angle_y = static_cast<double>(static_cast<float>(ctx.f1.f64));
    if (z < zero_d) {
      const double add_pi = static_cast<double>(LoadBEF32(base + 0x820807C8u));
      angle_y = static_cast<double>(static_cast<float>(angle_y + add_pi));
    }
  } else if (x > zero_d) {
    angle_y = static_cast<double>(LoadBEF32(base + 0x8205ABC8u));
  } else if (x < zero_d) {
    angle_y = static_cast<double>(LoadBEF32(base + 0x8207C808u));
  }
  const double scale1 = static_cast<double>(LoadBEF32(base + 0x83084BCCu));
  StoreBEF32(base + static_cast<uint32_t>(out + 4u), static_cast<float>(angle_y / scale1));
  StoreBEF32(base + static_cast<uint32_t>(out + 8u), zero_f);
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 84u)));
  sub_822EC1F0(ctx, base);
  const double angle_x = static_cast<double>(static_cast<float>(ctx.f1.f64));
  const double scale2 = static_cast<double>(LoadBEF32(base + 0x83084BCCu));
  StoreBEF32(base + out, static_cast<float>(angle_x / scale2));
  ctx.r3.u64 = out;
}

// sub_82D2ADB0 (crackdown2_recomp.181.cpp:27701, 75L, 20c/18u)
REX_HOOK_RAW(sub_82D2ADB0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82D2ADB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t begin = LoadBE32(base + self);
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  const uint32_t count = PpcSraw(static_cast<uint32_t>(cur - begin), 2u);
  bool ok = (count < cap);
  if (!ok) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 16;
    sub_82D08AC8(ctx, base);
    ok = ((ctx.r3.u32 & 0xFFu) != 0u);
  }
  if (ok && count < LoadBE32(base + static_cast<uint32_t>(self + 8u))) {
    const uint32_t slot = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(slot + 4u));
    ctx.r3.u64 = slot;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82DAC830 (crackdown2_recomp.225.cpp:28275, 41L, 20c/18u)
REX_HOOK_RAW(sub_82DAC830) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DAC830(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t v0 = LoadBE32(base + 0x8208E84Cu);
  const uint32_t v1 = LoadBE32(base + 0x8211499Cu);
  StoreBE32(base + dst, v0);
  StoreBE32(base + static_cast<uint32_t>(dst + 8u), v0);
  StoreBE32(base + static_cast<uint32_t>(dst + 16u), v0);
  StoreBE32(base + static_cast<uint32_t>(dst + 24u), v0);
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), v1);
  StoreBE32(base + static_cast<uint32_t>(dst + 12u), v1);
  StoreBE32(base + static_cast<uint32_t>(dst + 20u), v1);
  StoreBE32(base + static_cast<uint32_t>(dst + 28u), v1);
}

// sub_82EEBE10 (crackdown2_recomp.9.cpp:32578, 49L, 20c/12u)
REX_HOOK_RAW(sub_82EEBE10) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82EEBE10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + self, 0x820D37FCu);
  ctx.r3.u64 = static_cast<uint32_t>(self + 8u);
  ctx.r4.s64 = 32;
  ctx.r5.u64 = src;
  ctx.r6.s64 = -1;
  sub_82F1D900(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82F08358 (crackdown2_recomp.110.cpp:33446, 60L, 20c/5u)
REX_HOOK_RAW(sub_82F08358) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F08358(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t a0 = ctx.r3.u32;
  const uint32_t a1 = ctx.r4.u32;
  const uint32_t key_slot = static_cast<uint32_t>(frame.sp + 148u);
  const uint32_t pair_slot = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE32(base + key_slot, a0);
  sub_82F082D8(ctx, base);
  const uint32_t mgr = ctx.r3.u32;
  ctx.r3.u64 = pair_slot;
  ctx.r4.u64 = mgr;
  ctx.r5.u64 = key_slot;
  sub_82F07850(ctx, base);
  const uint32_t end_node = LoadBE32(base + static_cast<uint32_t>(mgr + 4u));
  if (LoadBE32(base + pair_slot) == end_node) {
    StoreBE32(base + pair_slot, a0);
    StoreBE32(base + static_cast<uint32_t>(pair_slot + 4u), a1);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88u);
    ctx.r4.u64 = mgr;
    ctx.r5.u64 = pair_slot;
    sub_82F08118(ctx, base);
  }
}

// sub_82F083B8 (crackdown2_recomp.223.cpp:31736, 51L, 20c/5u)
REX_HOOK_RAW(sub_82F083B8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F083B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t key_slot = static_cast<uint32_t>(frame.sp + 132u);
  const uint32_t range_slot = static_cast<uint32_t>(frame.sp + 88u);
  StoreBE32(base + key_slot, ctx.r3.u32);
  sub_82F082D8(ctx, base);
  const uint32_t mgr = ctx.r3.u32;
  ctx.r3.u64 = range_slot;
  ctx.r4.u64 = mgr;
  ctx.r5.u64 = key_slot;
  sub_82F07728(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r4.u64 = mgr;
  ctx.r5.u64 = LoadBE32(base + range_slot);
  ctx.r6.u64 = LoadBE32(base + static_cast<uint32_t>(range_slot + 4u));
  sub_82F08240(ctx, base);
}

// sub_82F16D20 (crackdown2_recomp.87.cpp:32363, 34L, 20c/6u)
REX_HOOK_RAW(sub_82F16D20) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F16D20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82F25448(ctx, base);
  const uint32_t hi = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u));
  sub_82F25438(ctx, base);
  const uint32_t lo = ctx.r3.u32;
  ctx.r3.u64 = (static_cast<uint64_t>(hi) << 32) | static_cast<uint64_t>(lo);
}

// sub_82F1C4B8 (crackdown2_recomp.29.cpp:31047, 7L, 20c/20u)
REX_HOOK_RAW(sub_82F1C4B8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F1C4B8(ctx, base);
    return;
  }
  ctx.r4.s64 = 0;
  sub_82F1C400(ctx, base);
}

// sub_82204BD8 (crackdown2_recomp.46.cpp:170, 36L, 19c/10u)
REX_HOOK_RAW(sub_82204BD8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82204BD8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 10572u), flag != 0u ? 1087u : 1024u);
  uint32_t state = LoadBE32(base + static_cast<uint32_t>(self + 10564u));
  if (flag == 0u) {
    state |= 0x10000u;
  } else {
    state &= ~0x10000u;
  }
  StoreBE32(base + static_cast<uint32_t>(self + 10564u), state);
  uint64_t mask64 = LoadBE64(base + static_cast<uint32_t>(self + 16u));
  mask64 |= 32ull;
  StoreBE64(base + static_cast<uint32_t>(self + 16u), mask64);
  mask64 |= 128ull;
  StoreBE64(base + static_cast<uint32_t>(self + 16u), mask64);
}

// sub_822324B8 (crackdown2_recomp.226.cpp:506, 98L, 19c/4u)
REX_HOOK_RAW(sub_822324B8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_822324B8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t target = ctx.r4.s32;
  for (uint32_t i = 0u; i < 4u; ++i) {
    const uint32_t entry = static_cast<uint32_t>(self + i * 208u);
    const int32_t id = static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(entry + 376u)));
    if (id == target) {
      ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(entry + 280u)));
      return;
    }
  }
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x830BD224u));
}

// sub_8239FA98 (crackdown2_recomp.189.cpp:3631, 96L, 19c/10u)
REX_HOOK_RAW(sub_8239FA98) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8239FA98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  for (uint32_t i = 0u; i < LoadBE32(base + static_cast<uint32_t>(self + 24u)); ++i) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(arr + (i << 2)));
    if (item == 0u) {
      continue;
    }
    const uint32_t vtbl = LoadBE32(base + item);
    ctx.r3.u64 = item;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 12u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    uint32_t cur = ctx.r3.u32;
    do {
      if (cur == target) {
        ctx.r3.u64 = item;
        return;
      }
      cur = LoadBE32(base + static_cast<uint32_t>(cur + 268u));
    } while (cur != 0u);
  }
  ctx.r3.s64 = 0;
}

// sub_823ABFA0 (crackdown2_recomp.135.cpp:3766, 89L, 19c/5u)
REX_HOOK_RAW(sub_823ABFA0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_823ABFA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t id = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 12u), id);
  sub_8264E5A8(ctx, base);
  ctx.r4.u64 = id;
  sub_8264E728(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    StoreBE16(base + static_cast<uint32_t>(self + 54u), 0u);
    return;
  }
  const uint32_t tmp = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = obj;
  sub_82438348(ctx, base);
  ctx.r3.u64 = tmp;
  sub_825D33D8(ctx, base);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(frame.sp + 104u));
  const uint32_t str_ptr = (cap < 8u)
      ? static_cast<uint32_t>(frame.sp + 84u)
      : LoadBE32(base + static_cast<uint32_t>(frame.sp + 84u));
  ctx.r3.u64 = static_cast<uint32_t>(self + 54u);
  ctx.r4.s64 = 512;
  ctx.r5.u64 = str_ptr;
  sub_821D2F20(ctx, base);
  ctx.r3.u64 = tmp;
  sub_82679B78(ctx, base);
}

// sub_824911C8 (crackdown2_recomp.209.cpp:6461, 165L, 19c/5u)
REX_HOOK_RAW(sub_824911C8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_824911C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const int32_t target = ctx.r4.s32;
  uint32_t vec = static_cast<uint32_t>(ctx.r3.u32 + 716u);
  const uint32_t iter_slot = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t out_slot = static_cast<uint32_t>(frame.sp + 88u);
  for (uint32_t k = 0u; k < 2u; ++k, vec = static_cast<uint32_t>(vec + 32u)) {
    uint32_t node = LoadBE32(base + vec);
    uint32_t idx = LoadBE32(base + static_cast<uint32_t>(vec + 24u));
    StoreBE32(base + iter_slot, node);
    StoreBE32(base + static_cast<uint32_t>(iter_slot + 4u), idx);
    uint64_t iter = LoadBE64(base + iter_slot);
    for (;;) {
      const uint32_t end_node = LoadBE32(base + vec);
      const uint32_t start_idx = LoadBE32(base + static_cast<uint32_t>(vec + 24u));
      const uint32_t len = LoadBE32(base + static_cast<uint32_t>(vec + 28u));
      if (node == end_node && idx == static_cast<uint32_t>(start_idx + len)) {
        break;
      }
      const uint32_t hdr0 = (node != 0u) ? LoadBE32(base + node) : 0u;
      const uint32_t first_idx = LoadBE32(base + static_cast<uint32_t>(hdr0 + 20u));
      const uint32_t rel = (idx >= first_idx) ? static_cast<uint32_t>(idx - first_idx) : idx;
      const uint32_t hdr1 = (node != 0u) ? LoadBE32(base + node) : 0u;
      const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(hdr1 + 16u));
      const uint32_t elem_ptr = LoadBE32(base + static_cast<uint32_t>(arr + (rel << 2)));
      if (static_cast<int32_t>(LoadBE32(base + elem_ptr)) == target) {
        const uint32_t next_idx = static_cast<uint32_t>(idx + 1u);
        StoreBE64(base + iter_slot, iter);
        StoreBE32(base + static_cast<uint32_t>(iter_slot + 4u), next_idx);
        ctx.r3.u64 = out_slot;
        ctx.r4.u64 = vec;
        ctx.r5.u64 = iter;
        ctx.r6.u64 = LoadBE64(base + iter_slot);
        sub_82386FD8(ctx, base);
        iter = LoadBE64(base + out_slot);
        StoreBE64(base + iter_slot, iter);
        node = LoadBE32(base + iter_slot);
        idx = LoadBE32(base + static_cast<uint32_t>(iter_slot + 4u));
      } else {
        idx = static_cast<uint32_t>(idx + 1u);
        StoreBE32(base + static_cast<uint32_t>(iter_slot + 4u), idx);
        iter = LoadBE64(base + iter_slot);
      }
    }
  }
}

// sub_8252C8A0 (crackdown2_recomp.192.cpp:7199, 116L, 19c/19u)
REX_HOOK_RAW(sub_8252C8A0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8252C8A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t global_obj = LoadBE32(base + 0x83800F88u);
  if (global_obj == 0u) {
    return;
  }
  sub_82471410(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 1980u))) == 17) {
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(obj + 1984u));
    sub_8252DB88(ctx, base);
    const uint32_t flag = LoadBE8(base + 0x83800A67u);
    const uint32_t fbits = LoadBE32(base + 0x8208E84Cu);
    StoreBE32(base + static_cast<uint32_t>(obj + 1564u), fbits);
    StoreBE32(base + static_cast<uint32_t>(obj + 1560u), fbits);
    StoreBE32(base + static_cast<uint32_t>(obj + 1644u), fbits);
    StoreBE32(base + static_cast<uint32_t>(obj + 1640u), fbits);
    if (flag == 0u) {
      uint32_t p = LoadBE32(base + static_cast<uint32_t>(global_obj + 136u));
      p = (p != 0u) ? static_cast<uint32_t>(p - 28u) : 0u;
      const uint8_t b = LoadBE8(base + static_cast<uint32_t>(p + 10261u));
      StoreBE8(base + static_cast<uint32_t>(p + 10261u), static_cast<uint8_t>(b & 0xDFu));
    }
    StoreBE8(base + 0x8308F6C7u, 1u);
  }
  StoreBE8(base + static_cast<uint32_t>(global_obj + 3795u), 0u);
  ctx.r3.u64 = global_obj;
  sub_82725858(ctx, base);
}

// sub_825FCE30 (crackdown2_recomp.31.cpp:9630, 112L, 19c/12u)
REX_HOOK_RAW(sub_825FCE30) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_825FCE30(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ent = ctx.r4.u32;
  const uint32_t bit = ctx.r5.u32;
  const uint32_t p = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t slot = LoadBE8(base + static_cast<uint32_t>(p + 276u));
  const uint32_t idx = LoadBE32(base + 0x83800D28u);
  if (ent == 0u) {
    return;
  }
  const uint32_t blk = static_cast<uint32_t>(ent + static_cast<uint32_t>(idx * 800u));
  const uint32_t first = LoadBE8(base + static_cast<uint32_t>(blk + 200u));
  if (slot < first) {
    return;
  }
  const uint32_t len = LoadBE8(base + static_cast<uint32_t>(blk + 201u));
  const uint32_t rel = static_cast<uint32_t>(slot - first);
  if (rel >= len) {
    ctx.r3.u64 = 1u;
    return;
  }
  const uint32_t item = LoadBE32(base + static_cast<uint32_t>(blk + 128u + ((rel + 70u) << 2)));
  uint16_t h = LoadBE16(base + static_cast<uint32_t>(item + 92u));
  h = static_cast<uint16_t>((h & 0xFFFDu) | ((bit << 1) & 0x1FEu));
  StoreBE16(base + static_cast<uint32_t>(item + 92u), h);
  const uint32_t ent_flags = LoadBE32(base + static_cast<uint32_t>(ent + 8u)) | 0x40000u;
  StoreBE32(base + static_cast<uint32_t>(ent + 8u), ent_flags);
  ctx.r3.u64 = ent_flags;
}

// sub_82613648 (crackdown2_recomp.59.cpp:9441, 158L, 19c/12u)
REX_HOOK_RAW(sub_82613648) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82613648(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t expected = ctx.r4.u32;
  sub_822E7C08(ctx, base);
  const uint64_t ret = ctx.r3.u64;
  if ((static_cast<uint32_t>(ret) & 0xFFu) != 0u) {
    const uint32_t raw = LoadBE32(base + static_cast<uint32_t>(self + 860u));
    const uint32_t adj = (raw != 0u) ? static_cast<uint32_t>(raw - 28u) : 0u;
    if (expected == adj) {
      const uint32_t node = static_cast<uint32_t>(self + 848u);
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), 0x82155680u);
      if (LoadBE32(base + static_cast<uint32_t>(node + 12u)) != 0u) {
        const uint32_t next = LoadBE32(base + static_cast<uint32_t>(node + 8u));
        const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(node + 4u));
        StoreBE32(base + static_cast<uint32_t>(next + 4u), prev);
        const uint32_t prev2 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
        const uint32_t next2 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
        StoreBE32(base + static_cast<uint32_t>(prev2 + 8u), next2);
      }
      StoreBE32(base + static_cast<uint32_t>(node + 12u), 0u);
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), 0x820F9A84u);
      if (LoadBE8(base + static_cast<uint32_t>(self + 902u)) == 0u) {
        ctx.r3.u64 = self;
        sub_82614BD8(ctx, base);
        const uint32_t sub = ctx.r3.u32;
        if (sub != 0u) {
          const uint32_t vtbl = LoadBE32(base + sub);
          ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1348u));
          REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
          if ((ctx.r3.u32 & 0xFFu) != 0u) {
            ctx.r3.u64 = self;
            ctx.r4.u64 = sub;
            sub_82273D50(ctx, base);
          }
        }
      }
    }
  }
  ctx.r3.u64 = ret;
}

// sub_82679238 (crackdown2_recomp.205.cpp:11136, 86L, 19c/19u)
REX_HOOK_RAW(sub_82679238) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82679238(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3F7E4u);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F7E0u);
    return;
  }
  StoreBE32(base + 0x83A3F7E4u, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    ctx.r4.s64 = 1300;
    ctx.r5.u64 = 0x820EBCA4u;
    ctx.r6.s64 = 4;
    sub_8264A890(ctx, base);
    obj = ctx.r3.u32;
  }
  StoreBE32(base + 0x83A3F7E0u, obj);
  ctx.r3.u64 = obj;
}

// sub_826D2AB8 (crackdown2_recomp.93.cpp:10557, 85L, 19c/5u)
REX_HOOK_RAW(sub_826D2AB8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_826D2AB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t slot = ctx.r4.u32;
  const uint32_t obj = LoadBE32(base + slot);
  if (obj == 0u) {
    return;
  }
  for (uint32_t i = 0u; i < 10u; ++i) {
    const uint32_t entry = static_cast<uint32_t>(self + 5792u + (i << 4));
    if (LoadBE32(base + entry) == obj) {
      ctx.r3.u64 = entry;
      sub_826D2B48(ctx, base);
      break;
    }
  }
  const uint32_t cur = LoadBE32(base + slot);
  const uint32_t ref = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(cur + 112u)) - 1u);
  StoreBE32(base + static_cast<uint32_t>(cur + 112u), ref);
  if (ref == 0u) {
    ctx.r3.u64 = cur;
    sub_8245C7F0(ctx, base);
  }
  StoreBE32(base + slot, 0u);
}

// sub_82772070 (crackdown2_recomp.63.cpp:12048, 123L, 19c/16u)
REX_HOOK_RAW(sub_82772070) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82772070(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t lua_state = ctx.r3.u32;
  const uint32_t vec = ctx.r4.u32;
  sub_82939328(ctx, base);
  static constexpr uint32_t kKeys[3] = {0x82147330u, 0x82147334u, 0x82147338u};
  for (uint32_t i = 0u; i < 3u; ++i) {
    ctx.r3.u64 = lua_state;
    ctx.r4.u64 = kKeys[i];
    ctx.r5.s64 = 1;
    sub_82938EE8(ctx, base);
    ctx.r3.u64 = lua_state;
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(vec + (i << 2))));
    sub_82938EC8(ctx, base);
    ctx.r3.u64 = lua_state;
    ctx.r4.s64 = -3;
    sub_82939558(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + 0x832063F0u);
}

// sub_827DB630 (crackdown2_recomp.188.cpp:13888, 79L, 19c/10u)
REX_HOOK_RAW(sub_827DB630) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_827DB630(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t obj = LoadBE32(base + 0x838012E0u);
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    return;
  }
  ctx.r3.s64 = 32;
  sub_8264DDA0(ctx, base);
  obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE32(base + 0x838012E0u, obj);
    StoreBE32(base + obj, 0x821518F0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 4u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 8u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 12u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 16u), 4u);
    StoreBE32(base + static_cast<uint32_t>(obj + 20u), 1u);
    StoreBE32(base + static_cast<uint32_t>(obj + 24u), 1u);
  } else {
    StoreBE32(base + 0x838012E0u, 0u);
  }
  sub_827DB7A8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + 0x838012E0u);
}

// sub_82818C08 (crackdown2_recomp.234.cpp:13458, 60L, 19c/18u)
REX_HOOK_RAW(sub_82818C08) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82818C08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  if (LoadBE8(base + static_cast<uint32_t>(self + 20u)) == 0u) {
    StoreBE8(base + static_cast<uint32_t>(self + 20u), 1u);
    StoreBE32(base + static_cast<uint32_t>(self + 12u), 0u);
    sub_82818B50(ctx, base);
    const uint32_t a = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    const uint32_t b = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    StoreBE32(base + static_cast<uint32_t>(self + 12u), static_cast<uint32_t>(static_cast<uint32_t>(val - a) - b));
  }
}

// sub_8282B038 (crackdown2_recomp.236.cpp:15037, 127L, 19c/8u)
REX_HOOK_RAW(sub_8282B038) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8282B038(ctx, base);
    return;
  }
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  const uint32_t mgr = LoadBE32(base + 0x838015D8u);
  const uint32_t stride_off = static_cast<uint32_t>(static_cast<uint32_t>(arg4 + (arg4 << 2)) << 2);
  if ((LoadBE8(base + static_cast<uint32_t>(mgr + 135u)) & 2u) == 0u) {
    const uint32_t buf0 = LoadBE32(base + static_cast<uint32_t>(mgr + 20u));
    const uint16_t off0 = LoadBE16(base + static_cast<uint32_t>(mgr + 128u));
    StoreBE8(base + static_cast<uint32_t>(buf0 + off0), static_cast<uint8_t>(arg3));
    const uint16_t off1 = LoadBE16(base + static_cast<uint32_t>(mgr + 130u));
    const uint32_t e0 = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(mgr + 48u)) + stride_off);
    StoreBE16(base + static_cast<uint32_t>(e0 + 16u), off1);
    const uint32_t e1 = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(mgr + 48u)) + stride_off);
    StoreBE8(base + static_cast<uint32_t>(e1 + 18u), static_cast<uint8_t>(arg6));
    const uint32_t next_idx = static_cast<uint32_t>(arg4 + 1u);
    const int32_t cur_max = static_cast<int32_t>(LoadBE16(base + static_cast<uint32_t>(mgr + 132u)));
    if (static_cast<int32_t>(next_idx) > cur_max) {
      StoreBE16(base + static_cast<uint32_t>(mgr + 132u), static_cast<uint16_t>(next_idx));
    }
    const uint16_t w0 = LoadBE16(base + static_cast<uint32_t>(mgr + 128u));
    const uint16_t w1 = LoadBE16(base + static_cast<uint32_t>(mgr + 130u));
    StoreBE16(base + static_cast<uint32_t>(mgr + 128u), static_cast<uint16_t>(w0 + 4u));
    StoreBE16(base + static_cast<uint32_t>(mgr + 130u), static_cast<uint16_t>(w1 + 4u));
  }
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(mgr + 48u));
  const uint32_t buf = LoadBE32(base + static_cast<uint32_t>(mgr + 20u));
  const uint16_t off = LoadBE16(base + static_cast<uint32_t>(static_cast<uint32_t>(arr + stride_off) + 16u));
  StoreBE8(base + static_cast<uint32_t>(off + buf), static_cast<uint8_t>(arg3));
  const uint32_t byte_idx = LoadBE32(base + static_cast<uint32_t>(mgr + 16u)) & 0xFFu;
  const uint32_t slot_addr = static_cast<uint32_t>(static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(mgr + 48u)) + stride_off) + byte_idx);
  const uint8_t flags = LoadBE8(base + slot_addr);
  if ((flags & 0x18u) != 0u) {
    StoreBE8(base + slot_addr, static_cast<uint8_t>(flags & 0xF7u));
    return;
  }
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = arg3;
  ctx.r5.u64 = arg4;
  ctx.r6.u64 = arg5;
  sub_8282D320(ctx, base);
}

// sub_8282BD58 (crackdown2_recomp.37.cpp:14891, 92L, 19c/8u)
REX_HOOK_RAW(sub_8282BD58) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8282BD58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  const uint32_t a2 = ctx.r5.u32;
  const uint32_t a3 = ctx.r6.u32;
  if (LoadBE8(base + static_cast<uint32_t>(self + 136u)) == 199u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = a2;
    sub_8282DAB8(ctx, base);
    if (ctx.r3.u32 == a2) {
      ctx.r3.u64 = static_cast<uint32_t>(self + 32u);
      ctx.r4.u64 = a3;
      sub_828187C8(ctx, base);
      StoreBE8(base + out, ctx.r3.u8);
      ctx.r3.s64 = 1;
      return;
    }
    if (LoadBE8(base + static_cast<uint32_t>(self + 139u)) == 1u) {
      const uint32_t v = LoadBE32(base + static_cast<uint32_t>(self + 36u));
      const uint32_t sub = LoadBE8(base + static_cast<uint32_t>(self + 134u));
      StoreBE32(base + static_cast<uint32_t>(self + 36u), static_cast<uint32_t>(v - sub));
    }
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE8(base + out);
  ctx.r5.u64 = a2;
  ctx.r6.u64 = a3;
  sub_8282C558(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_828ECF00 (crackdown2_recomp.117.cpp:17139, 60L, 19c/17u)
REX_HOOK_RAW(sub_828ECF00) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_828ECF00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  while (LoadBE8(base + static_cast<uint32_t>(node + 21u)) == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    sub_828ECF00(ctx, base);
    const uint32_t next = LoadBE32(base + node);
    ctx.r3.u64 = node;
    sub_8264DCF8(ctx, base);
    node = next;
  }
}

// sub_828FA568 (crackdown2_recomp.186.cpp:16227, 92L, 19c/5u)
REX_HOOK_RAW(sub_828FA568) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_828FA568(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t data = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  const uint32_t stream = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t tmp = static_cast<uint32_t>(frame.sp + 80u);
  if (static_cast<int32_t>(LoadBE32(base + self)) != static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(stream + 32u)))) {
    StoreBE8(base + tmp, 255u);
    StoreBE8(base + static_cast<uint32_t>(tmp + 1u), 254u);
    ctx.r3.u64 = stream;
    ctx.r4.u64 = tmp;
    ctx.r5.s64 = 2;
    sub_828FA468(ctx, base);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    ctx.r4.u64 = self;
    ctx.r5.s64 = 4;
    sub_828FA468(ctx, base);
    const uint32_t s2 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    StoreBE32(base + static_cast<uint32_t>(s2 + 32u), LoadBE32(base + self));
  }
  if (LoadBE8(base + data) == 255u) {
    StoreBE8(base + tmp, 255u);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    ctx.r4.u64 = tmp;
    ctx.r5.s64 = 1;
    sub_828FA468(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  ctx.r4.u64 = data;
  ctx.r5.u64 = len;
  sub_828FA468(ctx, base);
}

// sub_82908380 (crackdown2_recomp.211.cpp:17889, 183L, 19c/9u)
REX_HOOK_RAW(sub_82908380) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82908380(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = ctx.r3.u32;
  const uint32_t elem = ctx.r4.u32;
  const uint32_t begin0 = LoadBE32(base + static_cast<uint32_t>(vec + 4u));
  const uint32_t cap0 = (begin0 != 0u)
      ? PpcSraw(static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 12u)) - begin0), 4u)
      : 0u;
  const uint32_t size0 = PpcSraw(static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 8u)) - begin0), 4u);
  if (size0 == cap0) {
    const double f11 = static_cast<double>(static_cast<float>(static_cast<int64_t>(static_cast<uint64_t>(cap0))));
    const double f0 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    const double f13 = static_cast<double>(LoadBEF32(base + 0x820008C4u));
    const double f12 = static_cast<double>(LoadBEF32(base + 0x82114960u));
    const double f10 = static_cast<double>(static_cast<float>(f11 + f0));
    const double f9 = static_cast<double>(static_cast<float>(std::fma(f10, f13, f12)));
    const int64_t new_cap64 = std::isnan(f9) ? INT64_MIN
        : (f9 >= 0x1p63) ? INT64_MAX
        : (f9 <= -0x1p63) ? INT64_MIN
        : static_cast<int64_t>(f9);
    ctx.r3.u64 = vec;
    ctx.r4.u64 = static_cast<uint32_t>(static_cast<uint64_t>(new_cap64));
    sub_829085D8(ctx, base);
  }
  const uint32_t begin1 = LoadBE32(base + static_cast<uint32_t>(vec + 4u));
  const uint32_t cap1 = (begin1 != 0u)
      ? PpcSraw(static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 12u)) - begin1), 4u)
      : 0u;
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(vec + 8u));
  const uint32_t size1 = PpcSraw(static_cast<uint32_t>(cur - begin1), 4u);
  if (size1 < cap1) {
    if (cur != 0u) {
      StoreBE32(base + cur, LoadBE32(base + elem));
      StoreBE32(base + static_cast<uint32_t>(cur + 4u), LoadBE32(base + static_cast<uint32_t>(elem + 4u)));
      StoreBE32(base + static_cast<uint32_t>(cur + 8u), LoadBE32(base + static_cast<uint32_t>(elem + 8u)));
      StoreBE32(base + static_cast<uint32_t>(cur + 12u), LoadBE32(base + static_cast<uint32_t>(elem + 12u)));
    }
    StoreBE32(base + static_cast<uint32_t>(vec + 8u), static_cast<uint32_t>(cur + 16u));
    return;
  }
  ctx.r3.u64 = vec;
  ctx.r4.u64 = cur;
  ctx.r5.u64 = elem;
  sub_82908868(ctx, base);
}

// sub_829504F8 (crackdown2_recomp.133.cpp:17493, 199L, 19c/14u)
REX_HOOK_RAW(sub_829504F8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_829504F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t parser = ctx.r3.u32;
  const uint32_t a1 = ctx.r4.u32;
  const int32_t min_prec = ctx.r5.s32;
  const int32_t depth = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(parser + 48u)) + 1u);
  StoreBE32(base + static_cast<uint32_t>(parser + 48u), static_cast<uint32_t>(depth));
  if (depth > 200) {
    ctx.r3.u64 = parser;
    ctx.r4.u64 = 0x8202174Cu;
    sub_8294D320(ctx, base);
  }
  const int32_t tok = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(parser + 12u)));
  if (tok == 45 || tok == 270) {
    const uint32_t uop = (tok == 270) ? 1u : 0u;
    ctx.r3.u64 = parser;
    sub_8294E708(ctx, base);
    ctx.r3.u64 = parser;
    ctx.r4.u64 = a1;
    ctx.r5.s64 = 8;
    sub_829504F8(ctx, base);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(parser + 28u));
    ctx.r4.u64 = uop;
    ctx.r5.u64 = a1;
    sub_82954738(ctx, base);
  } else {
    ctx.r3.u64 = parser;
    ctx.r4.u64 = a1;
    sub_82950298(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(parser + 12u));
  sub_829503D8(ctx, base);
  uint64_t op = ctx.r3.u64;
  const uint32_t tmp_exp = static_cast<uint32_t>(frame.sp + 80u);
  while (static_cast<int32_t>(op) != 14) {
    const uint32_t off = static_cast<uint32_t>(op) << 1;
    const int32_t left_prio = static_cast<int32_t>(LoadBE8(base + static_cast<uint32_t>(0x82021600u + off)));
    if (left_prio <= min_prec) {
      break;
    }
    StoreBE32(base + static_cast<uint32_t>(parser + 8u), LoadBE32(base + static_cast<uint32_t>(parser + 4u)));
    const int32_t lookahead = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(parser + 20u)));
    if (lookahead != 287) {
      const uint32_t sem = LoadBE32(base + static_cast<uint32_t>(parser + 24u));
      StoreBE32(base + static_cast<uint32_t>(parser + 20u), 287u);
      StoreBE32(base + static_cast<uint32_t>(parser + 12u), static_cast<uint32_t>(lookahead));
      StoreBE32(base + static_cast<uint32_t>(parser + 16u), sem);
    } else {
      ctx.r3.u64 = parser;
      ctx.r4.u64 = static_cast<uint32_t>(parser + 16u);
      sub_8294DF18(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(parser + 12u), ctx.r3.u32);
    }
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(parser + 28u));
    ctx.r4.u64 = op;
    ctx.r5.u64 = a1;
    sub_82954860(ctx, base);
    const uint32_t right_prio = LoadBE8(base + static_cast<uint32_t>(0x82021601u + off));
    ctx.r3.u64 = parser;
    ctx.r4.u64 = tmp_exp;
    ctx.r5.u64 = right_prio;
    sub_829504F8(ctx, base);
    const uint64_t next_op = ctx.r3.u64;
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(parser + 28u));
    ctx.r4.u64 = op;
    ctx.r5.u64 = a1;
    ctx.r6.u64 = tmp_exp;
    sub_829549C8(ctx, base);
    op = next_op;
  }
  const uint32_t cur_depth = LoadBE32(base + static_cast<uint32_t>(parser + 48u));
  StoreBE32(base + static_cast<uint32_t>(parser + 48u), static_cast<uint32_t>(cur_depth - 1u));
  ctx.r3.u64 = op;
}

// sub_82959EA8 (crackdown2_recomp.214.cpp:18264, 5L, 19c/18u)
REX_HOOK_RAW(sub_82959EA8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82959EA8(ctx, base);
    return;
  }
  sub_829589D8(ctx, base);
}

// sub_82A4A758 (crackdown2_recomp.250.cpp:20212, 5L, 19c/9u)
REX_HOOK_RAW(sub_82A4A758) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A4A758(ctx, base);
    return;
  }
  sub_82A4A328(ctx, base);
}

// sub_82A6F0F0 (crackdown2_recomp.114.cpp:17810, 55L, 19c/15u)
REX_HOOK_RAW(sub_82A6F0F0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A6F0F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = (flags >> 7) & 0x7Fu;
  ctx.r5.u64 = (flags >> 19) & 0x7u;
  ctx.r6.u64 = (flags >> 14) & 0x7u;
  sub_82A6ED98(ctx, base);
  const uint32_t entry = static_cast<uint32_t>(ctx.r3.u32 + static_cast<uint32_t>(self - 16u));
  const uint32_t word = LoadBE32(base + static_cast<uint32_t>(entry + 8u));
  if ((word & 0x3u) != 0u) {
    ctx.r3.s64 = 7;
    return;
  }
  ctx.r3.u64 = (word >> 2) & 0xFu;
}

// sub_82A82960 (crackdown2_recomp.243.cpp:19780, 48L, 19c/5u)
REX_HOOK_RAW(sub_82A82960) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A82960(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t a2 = ctx.r5.u32;
  const uint32_t a3 = ctx.r6.u32;
  const uint32_t a4 = ctx.r7.u32;
  sub_82A828A0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  uint32_t w = LoadBE32(base + obj);
  w = ((a2 << 25) & 0x0E000000u) | (w & 0xF1FFFFFFu);
  StoreBE32(base + obj, w);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = a4;
  sub_82A82360(ctx, base);
  w = LoadBE32(base + obj);
  w = ((a3 << 5) & 0x00001FE0u) | (w & 0xFFFFE01Fu);
  StoreBE32(base + obj, w);
  ctx.r3.u64 = obj;
}

// sub_82AF8058 (crackdown2_recomp.238.cpp:19661, 97L, 19c/8u)
REX_HOOK_RAW(sub_82AF8058) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82AF8058(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t a0 = ctx.r3.u32;
  const uint32_t a1 = ctx.r4.u32;
  const uint32_t a2 = ctx.r5.u32;
  const uint32_t head = LoadBE32(base + a1);
  if ((head & 0x0E000000u) == 0x02000000u && a2 == 0u) {
    ctx.r3.u64 = a1;
    return;
  }
  ctx.r3.u64 = a0;
  ctx.r4.u64 = a1;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(a1 + 12u));
  sub_82A7B8F0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  const uint32_t w = LoadBE32(base + obj);
  const uint32_t swiz = a2 | 228u;
  const uint32_t src = (w >> 5) & 0xFFu;
  const uint32_t s0 = (src >> ((swiz >> 5) & 6u)) & 3u;
  const uint32_t s1 = (src >> ((swiz >> 3) & 6u)) & 3u;
  const uint32_t s2 = (src >> ((swiz >> 1) & 6u)) & 3u;
  const uint32_t s3 = (src >> ((swiz << 1) & 6u)) & 3u;
  const uint32_t out_w = 0x02000000u | (s0 << 11) | (s1 << 9) | (s2 << 7) | (s3 << 5) | (w & 0xF3FFE01Fu);
  StoreBE32(base + obj, out_w);
  ctx.r3.u64 = obj;
}

// sub_82B4FE40 (crackdown2_recomp.128.cpp:21995, 61L, 19c/9u)
REX_HOOK_RAW(sub_82B4FE40) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B4FE40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE32(base + static_cast<uint32_t>(self + 228u)) & 0x200u) == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8206098Cu;
    ctx.r6.u64 = 0x820609A8u;
    ctx.r7.s64 = 1902;
    sub_82A625A0(ctx, base);
  }
  const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  const uint32_t off = static_cast<uint32_t>(static_cast<uint32_t>(idx + 58u) << 2);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + off));
}

// sub_82C3E028 (crackdown2_recomp.240.cpp:25073, 36L, 19c/19u)
REX_HOOK_RAW(sub_82C3E028) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82C3E028(ctx, base);
    return;
  }
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 20u));
  if (ptr == 0u) {
    ctx.r3.s64 = -1;
    return;
  }
  const uint32_t g = LoadBE32(base + 0x832D4330u);
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(g + 20u));
  const uint32_t pool_base = LoadBE32(base + static_cast<uint32_t>(p1 + 4u));
  ctx.r3.u64 = static_cast<uint32_t>(ptr - pool_base) / 20u;
}

// ===== Wave 19 Part 3 (44 hooks) =====

// sub_82CD7698 (crackdown2_recomp.150.cpp:24628, 64L, 19c/12u, dir, lr,hc:1)
REX_HOOK_RAW(sub_82CD7698) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82CD7698(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint64_t mask = (val != 0x2CA33BDBu) ? 0xFFFFFFFFFFFFFFFFull : 0ull;
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 82u), 3);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), self);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 88u), static_cast<uint32_t>(mask & val));
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 92u), 0);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 93u), 0);
  ctx.r3.u64 = mask;
  sub_82CFDA40(ctx, base);
  const uint32_t r5_val = ctx.r3.u32 & 0xFFFFu;
  ctx.r3.u64 = LoadBE32(base + 0x832E12A0u);
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r5.u64 = r5_val;
  sub_82CFDB40(ctx, base);
}

// sub_82DB2140 (crackdown2_recomp.166.cpp:27157, 27L, 19c/13u, dir, lr,hc:1)
REX_HOOK_RAW(sub_82DB2140) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DB2140(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82954E48(ctx, base);
  ctx.r3.u64 = static_cast<uint64_t>(ctx.r3.u32) * 1000ull;
}

// sub_82DF9378 (crackdown2_recomp.8.cpp:29150, 63L, 19c/15u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_82DF9378) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DF9378(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p80 = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  ctx.r3.u64 = p80;
  if (p80 != 0) {
    sub_82D98D70(ctx, base);
  }
  const uint32_t ref_obj = LoadBE32(base + static_cast<uint32_t>(self + 76u));
  if (ref_obj != 0) {
    const uint32_t new_count = static_cast<uint32_t>(LoadBE32(base + ref_obj) - 1u);
    StoreBE32(base + ref_obj, new_count);
    if (new_count == 0) {
      ctx.r3.u64 = ref_obj;
      sub_82DA6620(ctx, base);
      ctx.r3.u64 = ref_obj;
      sub_82D988C0(ctx, base);
    }
  }
}

// sub_82E19B68 (crackdown2_recomp.191.cpp:29372, 92L, 19c/12u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82E19B68) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82E19B68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t r4_orig = ctx.r4.u64;
  const int32_t pos = ctx.r4.s32;
  const uint32_t end_pos = LoadBE32(base + static_cast<uint32_t>(self + 52u));
  const uint32_t buf_size = LoadBE32(base + static_cast<uint32_t>(self + 48u));
  StoreBE8(base + static_cast<uint32_t>(self + 21u), 0);
  const uint32_t start_pos = static_cast<uint32_t>(end_pos - buf_size);
  if (pos >= static_cast<int32_t>(start_pos) && pos < static_cast<int32_t>(end_pos)) {
    StoreBE32(base + static_cast<uint32_t>(self + 44u), static_cast<uint32_t>(pos) - start_pos);
    return;
  }
  if (LoadBE8(base + static_cast<uint32_t>(self + 56u)) == 0) {
    const uint32_t cur_off = LoadBE32(base + static_cast<uint32_t>(self + 44u));
    if (static_cast<int32_t>(static_cast<uint32_t>(cur_off + start_pos)) == pos) {
      return;
    }
  }
  const uint32_t stream = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t vtbl = LoadBE32(base + stream);
  ctx.r3.u64 = stream;
  ctx.r4.u64 = r4_orig;
  ctx.r5.u64 = 0;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 56u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.s32 >= 0) {
    StoreBE32(base + static_cast<uint32_t>(self + 52u), static_cast<uint32_t>(pos));
    StoreBE8(base + static_cast<uint32_t>(self + 56u), 0);
    StoreBE32(base + static_cast<uint32_t>(self + 44u), 0);
    StoreBE32(base + static_cast<uint32_t>(self + 48u), 0);
  }
}

// sub_82EC0160 (crackdown2_recomp.15.cpp:31419, 54L, 19c/13u, dir+ind, lr,bctrl,hc:1)
REX_HOOK_RAW(sub_82EC0160) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82EC0160(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  const uint32_t fn = LoadBE32(base + static_cast<uint32_t>(vtbl + 12u));
  if (fn != 0) {
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    return;
  }
  ctx.r3.u64 = 0;
  ctx.r4.u64 = 0x820D08B8u;
  ctx.r5.u64 = 0;
  ctx.r6.u64 = 0;
  ctx.r7.u64 = 0;
  sub_82EC9180(ctx, base);
  ctx.r3.u64 = 0;
}

// sub_82F1A480 (crackdown2_recomp.76.cpp:31943, 40L, 19c/10u, pure_leaf, )
REX_HOOK_RAW(sub_82F1A480) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F1A480(ctx, base);
    return;
  }
  uint32_t ptr = ctx.r3.u32;
  const int32_t ch = ctx.r4.s32;
  const uint32_t count = ctx.r5.u32;
  for (uint32_t i = 0; i < count; ++i) {
    if (static_cast<int32_t>(LoadBE8(base + ptr)) == ch) {
      ctx.r3.u64 = ptr;
      return;
    }
    ptr = static_cast<uint32_t>(ptr + 1u);
  }
  ctx.r3.u64 = 0;
}

// sub_82F2A298 (crackdown2_recomp.218.cpp:30367, 58L, 19c/18u, dir, r14+,lr,imp:1)
REX_HOOK_RAW(sub_82F2A298) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F2A298(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t entry_addr = static_cast<uint32_t>(0x8308D318u + (ctx.r3.u32 << 3));
  if (LoadBE32(base + entry_addr) == 0) {
    sub_82F2A158(ctx, base);
    if (ctx.r3.s32 == 0) {
      ctx.r3.u64 = 17;
      sub_82F1C800(ctx, base);
    }
  }
  ctx.r3.u64 = LoadBE32(base + entry_addr);
  __imp__RtlEnterCriticalSection(ctx, base);
}

// sub_821D1508 (crackdown2_recomp.30.cpp:3, 55L, 18c/8u, dir, r14+,lr)
REX_HOOK_RAW(sub_821D1508) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_821D1508(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t a0 = ctx.r3.u64;
  const uint64_t a1 = ctx.r4.u64;
  const uint64_t a2 = ctx.r5.u64;
  const uint32_t count = ctx.r6.u32 & 0xFFu;
  ctx.r6.u64 = 0;
  if (count != 0) {
    uint32_t i = 0;
    do {
      ctx.r3.u64 = a0;
      ctx.r4.u64 = a1;
      ctx.r5.u64 = a2;
      sub_82357490(ctx, base);
      i = (i + 1u) & 0xFFu;
      ctx.r6.u64 = i;
    } while (i < count);
  }
}

// sub_822E7B28 (crackdown2_recomp.45.cpp:2127, 44L, 18c/18u, pure_leaf, )
REX_HOOK_RAW(sub_822E7B28) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_822E7B28(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 1436u));
  if (ptr == 0 || static_cast<uint32_t>(ptr - 28u) == 0) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t obj = static_cast<uint32_t>(ptr - 28u);
  ctx.r3.u64 = (LoadBE32(base + static_cast<uint32_t>(obj + 2016u)) == 3u) ? 1u : 0u;
}

// sub_82346828 (crackdown2_recomp.128.cpp:2734, 41L, 18c/6u, pure_leaf, )
REX_HOOK_RAW(sub_82346828) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82346828(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 116u));
  if (ptr == 0 || static_cast<uint32_t>(ptr - 28u) == 0) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t obj = static_cast<uint32_t>(ptr - 28u);
  const uint32_t inner = LoadBE32(base + static_cast<uint32_t>(obj + 136u));
  ctx.r3.u64 = (inner != 0) ? static_cast<uint32_t>(inner - 28u) : 0u;
}

// sub_823E0FB0 (crackdown2_recomp.51.cpp:4487, 127L, 18c/8u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_823E0FB0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_823E0FB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint64_t r3_orig = ctx.r3.u64;
  const uint64_t r4_orig = ctx.r4.u64;
  const uint64_t dst_u64 = ctx.r5.u64;
  const uint32_t dst = ctx.r5.u32;
  sub_82F18020(ctx, base);
  ctx.r5.u64 = ctx.r3.u64;
  ctx.r4.u64 = r3_orig;
  ctx.r3.u64 = dst_u64;
  sub_823E1330(ctx, base);
  const uint32_t pos = ctx.r3.u32;
  if (pos < LoadBE32(base + static_cast<uint32_t>(dst + 20u))) {
    ctx.r3.u64 = r3_orig;
    sub_82F18020(ctx, base);
    const uint32_t len = ctx.r3.u32;
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(dst + 24u));
    const uint32_t inline_buf = static_cast<uint32_t>(dst + 4u);
    const uint32_t buf1 = (cap >= 8u) ? LoadBE32(base + inline_buf) : inline_buf;
    const uint32_t p_start = static_cast<uint32_t>(buf1 + (pos << 1));
    const uint32_t p_end = static_cast<uint32_t>(p_start + (len << 1));
    const uint32_t buf2 = (cap >= 8u) ? LoadBE32(base + inline_buf) : inline_buf;
    const uint32_t p_dst = static_cast<uint32_t>(buf2 + (pos << 1));
    ctx.r3.u64 = dst_u64;
    ctx.r4.u64 = (0xFFFFFFFCull << 32) | p_dst;
    ctx.r5.u64 = (0xFFFFFFFCull << 32) | p_end;
    ctx.r6.u64 = r4_orig;
    sub_823E1298(ctx, base);
  }
}

// sub_8243F2A8 (crackdown2_recomp.151.cpp:5652, 46L, 18c/4u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8243F2A8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8243F2A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint64_t str = ctx.r4.u64;
  ctx.r3.u64 = str;
  sub_82F18020(ctx, base);
  ctx.r5.u64 = ctx.r3.u64;
  ctx.r4.u64 = str;
  ctx.r3.u64 = self;
  sub_8243F140(ctx, base);
}

// sub_824DB7A8 (crackdown2_recomp.188.cpp:7153, 105L, 18c/15u, dir+ind, r14+,lr,bctrl,hc:2)
REX_HOOK_RAW(sub_824DB7A8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_824DB7A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (self == 0 || static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 60u))) == 3) {
    return;
  }
  sub_82812AF8(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 1356u), ctx.r3.u32 & 0xFFu);
  constexpr uint32_t kGlobal = 0x8392A7F8u;
  uint32_t r4_val = 0;
  if (LoadBE8(base + static_cast<uint32_t>(kGlobal + 20u)) != 0) {
    r4_val = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(kGlobal + 16u)) +
                                   LoadBE32(base + static_cast<uint32_t>(kGlobal + 12u)));
  }
  const uint32_t sub_obj = static_cast<uint32_t>(self + 1296u);
  const uint32_t vtbl1 = LoadBE32(base + sub_obj);
  ctx.r3.u64 = sub_obj;
  ctx.r4.u64 = r4_val;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl1 + 84u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t sub56 = static_cast<uint32_t>(self + 56u);
  const uint32_t vtbl2 = LoadBE32(base + sub56);
  ctx.r3.u64 = sub56;
  ctx.r4.u64 = 3;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl2 + 4u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = sub_obj;
  ctx.r4.u64 = self;
  ctx.r5.u64 = 1;
  sub_82829E20(ctx, base);
}

// sub_8254F980 (crackdown2_recomp.37.cpp:7163, 57L, 18c/5u, dir, r14+,lr,i64,hc:1)
REX_HOOK_RAW(sub_8254F980) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8254F980(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg1 = ctx.r3.u32;
  const uint64_t arg2 = ctx.r4.u64;
  ctx.r3.u64 = 16;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0) {
    StoreBE32(base + obj, 0x820FB20Cu);
    StoreBE32(base + static_cast<uint32_t>(obj + 4u), arg1);
    StoreBE64(base + static_cast<uint32_t>(obj + 8u), arg2);
    ctx.r3.u64 = obj;
  } else {
    ctx.r3.u64 = 0;
  }
}

// sub_82591910 (crackdown2_recomp.191.cpp:8040, 77L, 18c/9u, pure_leaf, fp)
REX_HOOK_RAW(sub_82591910) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82591910(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  constexpr uint32_t kDefaults = 0x830C5558u;
  StoreBE8(base + static_cast<uint32_t>(self + 4u), LoadBE8(base + static_cast<uint32_t>(self + 4u)) & 0x7Fu);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0x82155680u);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0);
  StoreBE32(base + self, 0x82114DF0u);
  StoreBE8(base + static_cast<uint32_t>(self + 25u), 0);
  StoreBE8(base + static_cast<uint32_t>(self + 26u), 1);
  StoreBE8(base + static_cast<uint32_t>(self + 27u), LoadBE8(base + static_cast<uint32_t>(self + 27u)) & 0x3Fu);
  const uint32_t f20 = LoadBE32(base + static_cast<uint32_t>(kDefaults + 20u));
  const uint32_t f16 = LoadBE32(base + static_cast<uint32_t>(kDefaults + 16u));
  StoreBE32(base + static_cast<uint32_t>(self + 28u), f20);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), f16);
  StoreBE32(base + static_cast<uint32_t>(self + 36u), f16);
  StoreBE8(base + static_cast<uint32_t>(self + 40u), 0);
  StoreBE8(base + static_cast<uint32_t>(self + 41u), 0);
  StoreBE8(base + static_cast<uint32_t>(self + 42u), 0);
  StoreBE32(base + static_cast<uint32_t>(self + 44u), 0);
  StoreBE8(base + static_cast<uint32_t>(self + 24u), 4);
}

// sub_82642780 (crackdown2_recomp.134.cpp:10249, 90L, 18c/18u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82642780) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82642780(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t stream = ctx.r4.u32;
  StoreBE32(base + self, stream);
  {
    const uint32_t vtbl = LoadBE32(base + stream);
    const uint32_t vb_off = LoadBE32(base + static_cast<uint32_t>(vtbl + 4u));
    const uint32_t ios_base = static_cast<uint32_t>(stream + vb_off);
    const uint32_t rdbuf = LoadBE32(base + static_cast<uint32_t>(ios_base + 40u));
    if (rdbuf != 0) {
      ctx.r3.u64 = static_cast<uint32_t>(rdbuf + 4u);
      sub_82F164B0(ctx, base);
    }
  }
  {
    const uint32_t vtbl = LoadBE32(base + stream);
    const uint32_t vb_off = LoadBE32(base + static_cast<uint32_t>(vtbl + 4u));
    const uint32_t ios_base = static_cast<uint32_t>(stream + vb_off);
    if (LoadBE32(base + static_cast<uint32_t>(ios_base + 8u)) == 0) {
      const uint32_t tied = LoadBE32(base + static_cast<uint32_t>(ios_base + 44u));
      if (tied != 0) {
        ctx.r3.u64 = tied;
        sub_82642820(ctx, base);
      }
    }
  }
  const uint32_t vtbl = LoadBE32(base + stream);
  const uint32_t vb_off = LoadBE32(base + static_cast<uint32_t>(vtbl + 4u));
  const uint32_t ios_base = static_cast<uint32_t>(stream + vb_off);
  const uint32_t state = LoadBE32(base + static_cast<uint32_t>(ios_base + 8u));
  StoreBE8(base + static_cast<uint32_t>(self + 4u), state == 0 ? 1u : 0u);
  ctx.r3.u64 = self;
}

// sub_826C9658 (crackdown2_recomp.241.cpp:9619, 166L, 18c/12u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_826C9658) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_826C9658(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  if (LoadBE32(base + self) != 0) {
    ctx.r4.u64 = 0;
    sub_826CA008(ctx, base);
  }
  uint32_t ok = 0;
  if (target != 0) {
    {
      const uint32_t vtbl = LoadBE32(base + target);
      ctx.r3.u64 = target;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1292u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    if ((ctx.r3.u32 & 0xFFu) != 0) {
      StoreBE32(base + self, target);
      {
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.r4.u64 = 4;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1264u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      ctx.r3.u64 = target;
      ctx.r4.u64 = 0;
      sub_8227F388(ctx, base);
      {
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.r4.u64 = 1;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1492u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      {
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1560u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      {
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1564u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      ok = 1;
      if (LoadBE8(base + static_cast<uint32_t>(target + 2142u)) != 1u) {
        StoreBE8(base + static_cast<uint32_t>(target + 2142u), 1);
      }
      StoreBE32(base + static_cast<uint32_t>(target + 2284u), self);
      {
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.r4.u64 = 3;
        ctx.r5.u64 = 1;
        ctx.r6.u64 = 1;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 732u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      {
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1084u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      StoreBE8(base + static_cast<uint32_t>(target + 118u), 0);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), LoadBE32(base + static_cast<uint32_t>(target + 68u)));
  ctx.r3.u64 = ok;
}

// sub_827291C8 (crackdown2_recomp.84.cpp:12727, 65L, 18c/10u, dir, lr,fp,hc:1)
REX_HOOK_RAW(sub_827291C8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_827291C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), 0);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), ctx.r3.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 88u), 0);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), ctx.r4.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 96u), 0);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 2);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), 0);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), LoadBE32(base + 0x820F7680u));
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 112u), 1);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 3);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 120u), 1);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 121u), 0);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82656458(ctx, base);
}

// sub_827F0C68 (crackdown2_recomp.29.cpp:12841, 50L, 18c/12u, pure_leaf, )
REX_HOOK_RAW(sub_827F0C68) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_827F0C68(ctx, base);
    return;
  }
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t cursor_ptr = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + out_ptr);
  if (count == 0) {
    StoreBE32(base + static_cast<uint32_t>(out_ptr + 4u), 0);
    StoreBE32(base + out_ptr, 0);
    return;
  }
  const uint32_t aligned = static_cast<uint32_t>(LoadBE32(base + cursor_ptr) + 3u) & ~3u;
  StoreBE32(base + cursor_ptr, aligned);
  StoreBE32(base + out_ptr, aligned);
  const uint32_t end_aligned =
      static_cast<uint32_t>((count << 3) + LoadBE32(base + cursor_ptr) - 5u) & ~3u;
  StoreBE32(base + cursor_ptr, end_aligned);
  StoreBE32(base + static_cast<uint32_t>(out_ptr + 4u), end_aligned);
  StoreBE32(base + cursor_ptr, static_cast<uint32_t>(LoadBE32(base + cursor_ptr) + 8u));
}

// sub_8281ACF8 (crackdown2_recomp.122.cpp:15388, 135L, 18c/18u, dir, r14+,lr,imp:2)
REX_HOOK_RAW(sub_8281ACF8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_8281ACF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  constexpr uint32_t kMgr = 0x8392A830u;
  constexpr uint32_t kCs = static_cast<uint32_t>(kMgr + 4420u);
  const uint64_t a0 = ctx.r3.u64;
  const uint64_t a1 = ctx.r4.u64;
  const uint64_t a2 = ctx.r5.u64;
  const uint64_t a3 = ctx.r6.u64;
  const uint64_t a4 = ctx.r7.u64;
  ctx.r3.u64 = kCs;
  __imp__RtlTryEnterCriticalSection(ctx, base);
  if (ctx.r3.u32 == 0) {
    ctx.r3.u64 = 255;
    ctx.r4.u64 = a0;
    ctx.r5.u64 = a1;
    ctx.r6.u64 = a2;
    ctx.r7.u64 = a3;
    ctx.r8.u64 = a4;
    ctx.r9.u64 = 2;
    sub_82818C70(ctx, base);
    ctx.r3.u64 = 1;
    return;
  }
  sub_82818D18(ctx, base);
  uint32_t result = 1;
  for (uint32_t i = 0; i < 16u; ++i) {
    const uint32_t slot = static_cast<uint32_t>(kMgr + 48u + (i << 8));
    if (LoadBE32(base + static_cast<uint32_t>(slot - 4u)) != 0 &&
        LoadBE8(base + slot) != 0 &&
        LoadBE8(base + static_cast<uint32_t>(slot + 1u)) == 2u) {
      ctx.r3.u64 = LoadBE8(base + static_cast<uint32_t>(slot + 2u));
      ctx.r4.u64 = a0;
      ctx.r5.u64 = a1;
      ctx.r6.u64 = a3;
      ctx.r7.u64 = a4;
      sub_82823628(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) == 0) {
        result = 0;
      }
    }
  }
  ctx.r3.u64 = kCs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = result;
}

// sub_828E3D18 (crackdown2_recomp.217.cpp:17005, 91L, 18c/10u, ind, r14+,lr,fp,bctrl)
REX_HOOK_RAW(sub_828E3D18) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_828E3D18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  if (LoadBE8(base + 0x838017F0u) != 0 && LoadBE8(base + 0x838017F1u) == 0) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x820EAA48u));
    const uint32_t obj = LoadBE32(base + 0x837C3040u);
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r5.u64 = 0;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 8u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE8(base + 0x838017F1u, 1);
  }
  StoreBE32(base + 0x838017ECu, 0);
}

// sub_828F2A70 (crackdown2_recomp.104.cpp:16684, 176L, 18c/16u, dir, r14+,lr,fp,f14+,i64,hc:2)
REX_HOOK_RAW(sub_828F2A70) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_828F2A70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 256);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target_id = ctx.r4.u32;
  const uint32_t arr64 = LoadBE32(base + static_cast<uint32_t>(self + 64u));
  const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(arr64 + (target_id << 2)));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(elem + 4u));
  ctx.r4.u64 = 1;
  sub_828D23E0(ctx, base);
  const uint32_t begin48 = LoadBE32(base + static_cast<uint32_t>(self + 48u));
  const uint32_t end52 = LoadBE32(base + static_cast<uint32_t>(self + 52u));
  const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end52 - begin48), 2));
  if (count <= 0) {
    return;
  }
  const uint64_t dbl_bits = LoadBE64(base + 0x820F9748u);
  for (int32_t i = 0; i < count; ++i) {
    const uint32_t arr48 = LoadBE32(base + static_cast<uint32_t>(self + 48u));
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(arr48 + static_cast<uint32_t>(i << 2)));
    if (LoadBE32(base + static_cast<uint32_t>(item + 8u)) != target_id) {
      continue;
    }
    const int32_t item20 = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(item + 20u)));
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 96u), 0);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 3);
    StoreBEF64(base + static_cast<uint32_t>(frame.sp + 104u), static_cast<double>(i));
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 112u), 0);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 3);
    StoreBEF64(base + static_cast<uint32_t>(frame.sp + 120u), static_cast<double>(item20));
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 128u), 0);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 132u), 3);
    StoreBE64(base + static_cast<uint32_t>(frame.sp + 136u), dbl_bits);
    ctx.r3.u64 = self;
    ctx.r4.u64 = LoadBE32(base + 0x83090938u);
    ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 96u);
    ctx.r6.u64 = 3;
    ctx.r7.u64 = 1;
    ctx.r8.u64 = target_id;
    sub_828F2E88(ctx, base);
    for (int32_t k = 2; k >= 0; --k) {
      const uint32_t entry = static_cast<uint32_t>(frame.sp + 96u + static_cast<uint32_t>(k << 4));
      if ((LoadBE32(base + static_cast<uint32_t>(entry + 4u)) & 0x40u) != 0) {
        ctx.r3.u64 = LoadBE32(base + entry);
        ctx.r4.u64 = entry;
        ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(entry + 8u));
        sub_82D9FE58(ctx, base);
        StoreBE32(base + entry, 0);
      }
    }
  }
}

// sub_82904528 (crackdown2_recomp.64.cpp:18021, 99L, 18c/3u, pure_leaf, i64)
REX_HOOK_RAW(sub_82904528) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82904528(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t key_idx = ctx.r4.u32;
  const uint32_t mode = ctx.r5.u32;
  const uint16_t key = LoadBE16(base + static_cast<uint32_t>(0x83090378u + (key_idx << 1)));
  const uint32_t table = LoadBE32(base + 0x83A0571Cu);
  const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(table + (idx << 2)));
  if (key == 255u) {
    ctx.r3.u64 = LoadBE64(base + static_cast<uint32_t>(obj + 16u));
    return;
  }
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(obj + 40u));
  if (count == 0) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t items = LoadBE32(base + static_cast<uint32_t>(obj + 44u));
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t entry = static_cast<uint32_t>(items + i * 24u);
    if (LoadBE16(base + entry) == key) {
      if (entry == 0) {
        ctx.r3.u64 = 0;
      } else if (mode == 0) {
        ctx.r3.u64 = static_cast<uint64_t>(
            static_cast<int64_t>(static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(entry + 16u)))));
      } else if (mode == 1) {
        ctx.r3.u64 = LoadBE64(base + static_cast<uint32_t>(entry + 16u));
      } else {
        ctx.r3.u64 = 0;
      }
      return;
    }
  }
  ctx.r3.u64 = 0;
}

// sub_829391C8 (crackdown2_recomp.103.cpp:16483, 70L, 18c/14u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_829391C8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_829391C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t arg_ptr;
  if (idx > 0) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    arg_ptr = static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 3) - 8u);
  } else {
    sub_82937FE0(ctx, base);
    arg_ptr = ctx.r3.u32;
  }
  const uint32_t end_ptr = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg_ptr;
  ctx.r5.u64 = static_cast<uint32_t>(end_ptr - 8u);
  ctx.r6.u64 = 0;
  sub_829480F0(ctx, base);
  const uint32_t src = ctx.r3.u32;
  const uint32_t dst_end = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + static_cast<uint32_t>(dst_end - 8u), LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(dst_end - 4u), LoadBE32(base + static_cast<uint32_t>(src + 4u)));
}

// sub_82945AA8 (crackdown2_recomp.57.cpp:16893, 68L, 18c/15u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82945AA8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82945AA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t needed = ctx.r4.s32;
  const int32_t cap = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 32u)));
  const uint32_t old_buf = LoadBE32(base + static_cast<uint32_t>(self + 28u));
  const uint32_t old_bytes = static_cast<uint32_t>(cap) << 3;
  uint32_t new_cap;
  uint32_t new_bytes;
  if (needed > cap) {
    new_cap = static_cast<uint32_t>(static_cast<uint32_t>(cap) + static_cast<uint32_t>(needed) + 5u);
    new_bytes = new_cap << 3;
  } else {
    new_cap = static_cast<uint32_t>(cap) << 1;
    new_bytes = static_cast<uint32_t>(cap) << 4;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = old_buf;
  ctx.r5.u64 = old_bytes;
  ctx.r6.u64 = new_bytes;
  sub_82945620(ctx, base);
  const uint32_t new_buf = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 28u), new_buf);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), new_cap);
  StoreBE32(base + static_cast<uint32_t>(self + 24u),
            static_cast<uint32_t>(new_buf + ((new_cap - 6u) << 3)));
  ctx.r3.u64 = self;
  ctx.r4.u64 = old_buf;
  sub_82945910(ctx, base);
}

// sub_82968570 (crackdown2_recomp.20.cpp:19228, 121L, 18c/15u, leaf_with_savereg, r14+,lr,s:12)
REX_HOOK_RAW(sub_82968570) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82968570(ctx, base);
    return;
  }
  const uint32_t name = ctx.r3.u32;
  const uint32_t req_flags = ctx.r4.u32;
  const uint32_t out_entry = ctx.r5.u32;
  if (name == 0) {
    ctx.r3.u64 = 0xFFFFFFFF8876086Cull;
    return;
  }
  constexpr uint32_t kTable = 0x820234D0u;
  uint32_t lo = 0;
  uint32_t hi = 49;
  uint32_t found_off = 0;
  uint32_t entry_addr = 0;
  bool found = false;
  while (lo < hi) {
    const uint32_t mid = static_cast<uint32_t>(lo + hi) >> 1;
    const uint32_t off = mid * 12u;
    entry_addr = static_cast<uint32_t>(kTable + off);
    uint32_t s1 = LoadBE32(base + entry_addr);
    uint32_t s2 = name;
    int32_t diff;
    for (;;) {
      const uint8_t c1 = LoadBE8(base + s1);
      const uint8_t c2 = LoadBE8(base + s2);
      diff = static_cast<int32_t>(c1) - static_cast<int32_t>(c2);
      if (c1 == 0 || diff != 0) {
        break;
      }
      s1 = static_cast<uint32_t>(s1 + 1u);
      s2 = static_cast<uint32_t>(s2 + 1u);
    }
    if (diff == 0) {
      found_off = off;
      found = true;
      break;
    }
    if (diff < 0) {
      lo = mid + 1u;
    } else {
      hi = mid;
    }
  }
  if (!found || (LoadBE32(base + static_cast<uint32_t>(kTable + 8u + found_off)) & req_flags) != req_flags) {
    ctx.r3.u64 = 0xFFFFFFFF80004005ull;
    return;
  }
  if (out_entry != 0) {
    StoreBE32(base + out_entry, LoadBE32(base + entry_addr));
    StoreBE32(base + static_cast<uint32_t>(out_entry + 4u),
              LoadBE32(base + static_cast<uint32_t>(entry_addr + 4u)));
    StoreBE32(base + static_cast<uint32_t>(out_entry + 8u),
              LoadBE32(base + static_cast<uint32_t>(entry_addr + 8u)));
  }
  ctx.r3.u64 = 0;
}

// sub_829E0398 (crackdown2_recomp.73.cpp:19731, 158L, 18c/18u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_829E0398) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_829E0398(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  const uint32_t self = ctx.r3.u32;
  const uint64_t r4_orig = ctx.r4.u64;
  const int32_t flag = ctx.r5.s32;
  const uint32_t obj260 = LoadBE32(base + static_cast<uint32_t>(self + 260u));
  const uint32_t count = LoadBE32(base + obj260) & 0xFFFFFu;
  const uint32_t field12 = LoadBE32(base + static_cast<uint32_t>(obj260 + 12u));
  const uint32_t field16 = LoadBE32(base + static_cast<uint32_t>(obj260 + 16u));
  ctx.r3.u64 = obj260;
  ctx.r4.u64 = 0;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 112u);
  sub_829E3CC0(ctx, base);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 260u));
  ctx.r4.u64 = 1;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 116u);
  sub_829E3CC0(ctx, base);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 260u));
  ctx.r4.u64 = 2;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 120u);
  sub_829E3CC0(ctx, base);
  uint32_t found = 0;
  if (flag != 0) {
    for (uint32_t i = 0; i < 3u && found == 0; ++i) {
      uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(frame.sp + 112u + (i << 2)));
      if (ptr == 0 || count == 0) {
        continue;
      }
      const uint32_t table = LoadBE32(base + static_cast<uint32_t>(self + 20u));
      uint32_t stride_off = 0;
      for (uint32_t j = 0; j < count; ++j) {
        const uint32_t idx = LoadBE32(base + ptr);
        const uint32_t row = LoadBE32(base + static_cast<uint32_t>(table + (idx << 2)));
        if ((LoadBE32(base + static_cast<uint32_t>(row + stride_off)) & 0x01000000u) != 0) {
          found = 1;
          break;
        }
        ptr = static_cast<uint32_t>(ptr + 4u);
        stride_off = static_cast<uint32_t>(stride_off + 128u);
      }
    }
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), found);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 0);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), 0);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), 0);
  ctx.r3.u64 = self;
  ctx.r4.u64 = r4_orig;
  ctx.r5.u64 = field16;
  ctx.r6.u64 = field12;
  ctx.r7.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 112u));
  ctx.r8.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 116u));
  ctx.r9.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 120u));
  ctx.r10.u64 = count;
  sub_829DDD60(ctx, base);
}

// sub_82A5D710 (crackdown2_recomp.91.cpp:20957, 9L, 18c/14u, tailcall_only, tiny,tail,hc:1)
REX_HOOK_RAW(sub_82A5D710) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82A5D710(ctx, base);
    return;
  }
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = 0x24870000u;
  sub_8264DEF8(ctx, base);
}

// sub_82AA7190 (crackdown2_recomp.231.cpp:20914, 90L, 18c/6u, dir, lr,hc:1)
REX_HOOK_RAW(sub_82AA7190) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82AA7190(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t obj = ctx.r4.u32;
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(obj + 8u));
  if ((flags & 0x02000000u) != 0) {
    ctx.r3.u64 = 1;
    return;
  }
  const uint32_t kind = (flags >> 7) & 0x7Fu;
  if ((kind >= 32u && kind <= 82u) || (flags & 0x20u) != 0 || kind < 1u || kind > 102u) {
    ctx.r3.u64 = 1;
    return;
  }
  ctx.r3.u64 = obj;
  sub_82A6F2E8(ctx, base);
  ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0) ? 1u : 0u;
}

// sub_82AFBEB0 (crackdown2_recomp.160.cpp:20928, 137L, 18c/2u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82AFBEB0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82AFBEB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t list_ptr = ctx.r4.u32;
  uint32_t rem = ctx.r5.u32;
  for (;;) {
    uint32_t node = 0;
    if ((LoadBE32(base + static_cast<uint32_t>(list_ptr + 4u)) & 1u) == 0) {
      node = static_cast<uint32_t>((LoadBE32(base + list_ptr) & ~1u) - 4u);
    }
    const uint32_t avail = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    if (rem <= avail) {
      const uint32_t left = static_cast<uint32_t>(avail - rem);
      const uint32_t slot_addr = static_cast<uint32_t>(node + ((left + 2u) << 3));
      const uint32_t v0 = LoadBE32(base + slot_addr);
      const uint32_t v1 = LoadBE32(base + static_cast<uint32_t>(slot_addr + 4u));
      StoreBE32(base + static_cast<uint32_t>(node + 8u), left);
      StoreBE32(base + out_ptr, v0);
      StoreBE32(base + static_cast<uint32_t>(out_ptr + 4u), v1);
      if (left == 0) {
        const uint32_t link = node & ~1u;
        const uint32_t next1 = LoadBE32(base + static_cast<uint32_t>(link + 4u));
        const uint32_t prev1 = LoadBE32(base + link);
        StoreBE32(base + (next1 & ~1u), prev1);
        const uint32_t next2 = LoadBE32(base + static_cast<uint32_t>(link + 4u));
        const uint32_t prev2 = LoadBE32(base + link);
        StoreBE32(base + (prev2 & ~1u), next2);
        const uint32_t free_size = static_cast<uint32_t>((LoadBE32(base + static_cast<uint32_t>(node + 12u)) + 2u) << 3);
        ctx.r3.u64 = list_ptr;
        ctx.r4.u64 = node;
        ctx.r5.u64 = free_size;
        sub_82A5BF10(ctx, base);
      }
      ctx.r3.u64 = out_ptr;
      return;
    }
    rem = static_cast<uint32_t>(rem - avail);
    const uint32_t link = node & ~1u;
    const uint32_t next1 = LoadBE32(base + static_cast<uint32_t>(link + 4u));
    const uint32_t prev1 = LoadBE32(base + link);
    StoreBE32(base + (next1 & ~1u), prev1);
    const uint32_t next2 = LoadBE32(base + static_cast<uint32_t>(link + 4u));
    const uint32_t prev2 = LoadBE32(base + link);
    StoreBE32(base + (prev2 & ~1u), next2);
    const uint32_t free_size = static_cast<uint32_t>((LoadBE32(base + static_cast<uint32_t>(node + 12u)) + 2u) << 3);
    ctx.r3.u64 = list_ptr;
    ctx.r4.u64 = node;
    ctx.r5.u64 = free_size;
    sub_82A5BF10(ctx, base);
  }
}

// sub_82B1A1E0 (crackdown2_recomp.245.cpp:20116, 76L, 18c/16u, dir, r14+,lr)
REX_HOOK_RAW(sub_82B1A1E0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82B1A1E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t obj = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  if (obj == 0) {
    ctx.r3.u64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205B578u;
    ctx.r6.u64 = 0x8205B520u;
    ctx.r7.u64 = 182;
    sub_82A625A0(ctx, base);
  }
  if (idx >= 12) {
    ctx.r3.u64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205B57Cu;
    ctx.r6.u64 = 0x8205B520u;
    ctx.r7.u64 = 183;
    sub_82A625A0(ctx, base);
  }
  const uint32_t off = static_cast<uint32_t>(idx + 2) << 2;
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(obj + off));
}

// sub_82BA8D98 (crackdown2_recomp.217.cpp:23118, 39L, 18c/16u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82BA8D98) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82BA8D98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t r3_orig = ctx.r3.u32;
  const uint32_t target = LoadBE32(base + static_cast<uint32_t>(ctx.r4.u32 + 8u));
  ctx.r4.u64 = target;
  const uint32_t vtbl = LoadBE32(base + target);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 8u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = r3_orig;
}

// sub_82C3F7F0 (crackdown2_recomp.68.cpp:24256, 23L, 18c/18u, pure_leaf, )
REX_HOOK_RAW(sub_82C3F7F0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82C3F7F0(ctx, base);
    return;
  }
  const uint32_t val = LoadBE32(base + 0x83084B58u);
  if ((val & 0x80000000u) != 0) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t next = val << 1;
  StoreBE32(base + 0x83084B58u, next);
  ctx.r3.u64 = next;
}

// sub_82CC71D0 (crackdown2_recomp.226.cpp:26562, 60L, 18c/18u, dir, lr)
REX_HOOK_RAW(sub_82CC71D0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82CC71D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t vec_ptr = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  uint32_t cur = LoadBE32(base + vec_ptr);
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(vec_ptr + 4u));
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), cur);
  if (cur == end) {
    return;
  }
  while (LoadBE32(base + cur) != key) {
    cur = static_cast<uint32_t>(cur + 8u);
    if (cur == end) {
      break;
    }
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), cur);
  if (cur != end) {
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 84u);
    ctx.r4.u64 = vec_ptr;
    ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 80u);
    sub_82D05158(ctx, base);
  }
}

// sub_82D135B0 (crackdown2_recomp.143.cpp:27728, 55L, 18c/18u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82D135B0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82D135B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  StoreBE32(base + self, 0x82096C6Cu);
  if (ptr != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
    ctx.r4.u64 = ptr;
    sub_82CBCB20(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 24u), 0);
  }
  ctx.r3.u64 = self;
  sub_82CF3B10(ctx, base);
}

// sub_82D993E8 (crackdown2_recomp.253.cpp:24267, 7L, 18c/12u, tailcall_only, tiny,tail)
REX_HOOK_RAW(sub_82D993E8) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82D993E8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
  sub_82D99358(ctx, base);
}

// sub_82DB6800 (crackdown2_recomp.158.cpp:29384, 38L, 18c/15u, ind, lr,bctrl)
REX_HOOK_RAW(sub_82DB6800) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DB6800(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  {
    const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 72u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  {
    const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 16u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_82DB6A60 (crackdown2_recomp.23.cpp:29401, 22L, 18c/13u, tailcall_only, tail)
REX_HOOK_RAW(sub_82DB6A60) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82DB6A60(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t cached = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (cached != 0) {
    ctx.r3.u64 = cached;
    return;
  }
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = static_cast<uint32_t>(self + 12u);
  sub_82E30A38(ctx, base);
}

// sub_82EC3A60 (crackdown2_recomp.232.cpp:32106, 13L, 18c/18u, ind, bctr)
REX_HOOK_RAW(sub_82EC3A60) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82EC3A60(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  ctx.r4.u64 = static_cast<uint32_t>(ctx.r4.u32 + 120u);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 44u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82F163C0 (crackdown2_recomp.137.cpp:33797, 46L, 18c/18u, dir, r14+,lr,s:28)
REX_HOOK_RAW(sub_82F163C0) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F163C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t id = ctx.r4.s32;
  StoreBE32(base + self, static_cast<uint32_t>(id));
  if (id < 4) {
    ctx.r3.u64 = static_cast<uint32_t>(0x83734938u + static_cast<uint32_t>(ctx.r4.u32 * 28u));
    sub_82F17980(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82F1B810 (crackdown2_recomp.52.cpp:33236, 18L, 18c/13u, pure_leaf, )
REX_HOOK_RAW(sub_82F1B810) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F1B810(ctx, base);
    return;
  }
  const uint32_t table = LoadBE32(base + 0x8308D1A8u);
  ctx.r3.u64 = static_cast<uint32_t>(LoadBE16(base + static_cast<uint32_t>(table + (ctx.r3.u32 << 1))) & 259u);
}

// sub_82F1CE90 (crackdown2_recomp.132.cpp:31281, 65L, 18c/18u, dir, r14+,lr,imp:1)
REX_HOOK_RAW(sub_82F1CE90) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F1CE90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t file = ctx.r3.u32;
  constexpr uint32_t kStaticFirst = 0x8308CB08u;
  constexpr uint32_t kStaticLast = 0x8308CD68u;
  if (file >= kStaticFirst && file <= kStaticLast) {
    const int32_t slot = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(file - kStaticFirst), 5));
    ctx.r3.u64 = static_cast<uint32_t>(slot + 16);
    sub_82F2A298(ctx, base);
    const uint32_t flag_addr = static_cast<uint32_t>(file + 12u);
    StoreBE32(base + flag_addr, LoadBE32(base + flag_addr) | 32768u);
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(file + 32u);
  __imp__RtlEnterCriticalSection(ctx, base);
}

// sub_82F2E720 (crackdown2_recomp.128.cpp:32039, 42L, 18c/12u, pure_leaf, )
REX_HOOK_RAW(sub_82F2E720) {
  if (!Wave19NativeHooksEnabled() || !base) {
    __imp__sub_82F2E720(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t max_bytes = ctx.r5.u32;
  if (src == 0 || max_bytes == 0) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint8_t ch = LoadBE8(base + src);
  if (ch == 0) {
    if (dst != 0) {
      StoreBE16(base + dst, 0);
    }
    ctx.r3.u64 = 0;
    return;
  }
  if (dst != 0) {
    StoreBE16(base + dst, ch);
  }
  ctx.r3.u64 = 1;
}
