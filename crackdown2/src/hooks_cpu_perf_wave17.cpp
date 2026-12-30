// Wave 17 native C++ replacements for Crackdown 2 recompiled functions.
// Selected from unhooked functions across crackdown2_recomp.*.cpp (callers 36..28,
// <=200L, non-varargs, excluding heavy VMX/Altivec/switch/FP-poly: sub_824610F8,
// sub_82251500, sub_82307F00, sub_822AE6A8, sub_822B1560, sub_822DBC40,
// sub_8282CC18, sub_82BD3530, sub_8229F548, sub_8281B9A8, sub_82F1CBF8).
// Every hook is guarded by Wave17NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE17 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cmath>

namespace {


inline bool Wave17NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE17");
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

// Atomically adds delta to big-endian u32 at p and returns OLD value.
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

// ===== Wave 17 Part 1 (37 hooks, callers 36..34; skipped sub_82F1CBF8 FP-heavy) =====

// sub_82840410 (crackdown2_recomp.246.cpp:15440, 71L, 36 callers)
REX_HOOK_RAW(sub_82840410) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82840410(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t id = ctx.r3.u32;
  sub_8281B258(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r7.u64 = id;
    sub_82528820(ctx, base);
    return;
  }
  const uint32_t entry = static_cast<uint32_t>(((id << 8) & 0xFF00u) + 0x8392A838u);
  ctx.r3.u64 = entry ? static_cast<uint32_t>(entry + 68u) : 0x820FA922u;
}

// sub_82223708 (crackdown2_recomp.49.cpp:370, 73L, 36 callers)
REX_HOOK_RAW(sub_82223708) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82223708(ctx, base);
    return;
  }
  const uint32_t target = ctx.r4.u32;
  if (target == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t off = ctx.r3.u32 << 4;
  uint32_t it = LoadBE32(base + static_cast<uint32_t>(0x83A023CCu + off));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(0x83A023D0u + off));
  while (it != end) {
    ctx.r3.u64 = LoadBE32(base + it);
    ctx.r4.u64 = target;
    sub_821FBDD8(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      ctx.r3.u64 = 1;
      return;
    }
    it += 4u;
  }
  ctx.r3.u64 = 0;
}

// sub_82684520 (crackdown2_recomp.254.cpp:9934, 76L, 36 callers)
REX_HOOK_RAW(sub_82684520) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82684520(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t out = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  ctx.r3.u64 = obj;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  sub_821E99E8(ctx, base);
  const uint32_t idx = ctx.r3.u32;
  if ((idx & 0xFFu) < 255u) {
    StoreBE8(base + static_cast<uint32_t>(out + 4u), static_cast<uint8_t>(idx));
    StoreBE32(base + out, LoadBE32(base + static_cast<uint32_t>(obj + 244u)));
  } else {
    StoreBE32(base + out, LoadBE32(base + 0x831F7484u));
    StoreBE8(base + static_cast<uint32_t>(out + 4u), LoadBE8(base + 0x831F7488u));
  }
  ctx.r3.u64 = out;
}

// sub_82939558 (crackdown2_recomp.59.cpp:16779, 78L, 36 callers)
REX_HOOK_RAW(sub_82939558) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82939558(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t st = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(st + 12u));
    slot = static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 3) - 8u);
  } else {
    ctx.r3.u64 = st;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  const uint32_t top = LoadBE32(base + static_cast<uint32_t>(st + 8u));
  ctx.r3.u64 = st;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(slot + 4u));
  ctx.r5.u64 = static_cast<uint32_t>(top - 16u);
  sub_8294B958(ctx, base);
  const uint32_t dst = ctx.r3.u32;
  StoreBE32(base + dst, LoadBE32(base + static_cast<uint32_t>(top - 8u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 4u),
            LoadBE32(base + static_cast<uint32_t>(top - 4u)));
  const uint32_t cur_top = LoadBE32(base + static_cast<uint32_t>(st + 8u));
  StoreBE32(base + static_cast<uint32_t>(st + 8u), static_cast<uint32_t>(cur_top - 16u));
}

// sub_82A82B30 (crackdown2_recomp.68.cpp:20179, 88L, 36 callers)
REX_HOOK_RAW(sub_82A82B30) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A82B30(ctx, base);
    return;
  }
  uint32_t node = LoadBE32(base + ctx.r3.u32);
  const uint32_t key = ctx.r4.u32;
  while (node != 0u) {
    const uint32_t hdr = LoadBE32(base + node);
    const bool is_leaf_zero = ((hdr & 0x40000000u) == 0u) && ((hdr & 0x0E000000u) == 0u);
    if (is_leaf_zero && LoadBE32(base + static_cast<uint32_t>(node + 12u)) == key &&
        (hdr & 0x01FFE000u) == 0u) {
      ctx.r3.u64 = node;
      return;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  REX_MUSTTAIL return sub_82A82AC8(ctx, base);
}

// sub_82958208 (crackdown2_recomp.84.cpp:18289, 90L, 36 callers)
REX_HOOK_RAW(sub_82958208) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82958208(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t ov = ctx.r3.u32;
  const uint32_t out_bytes = ctx.r4.u32;
  const uint32_t status = LoadBE32(base + ov);
  if (status == 997u) {
    uint32_t wait_rc = 258u;
    if (ctx.r5.s32 != 0) {
      const uint32_t evt = LoadBE32(base + static_cast<uint32_t>(ov + 12u));
      if (evt != 0u) {
        ctx.r3.u64 = evt;
        ctx.r4.s64 = -1;
        sub_82955CD8(ctx, base);
        wait_rc = ctx.r3.u32;
      }
    }
    if (wait_rc == 258u) {
      ctx.r3.u64 = 996u;
      return;
    }
    if (wait_rc != 0u) {
      ctx.r3.u64 = wait_rc;
      sub_82955B00(ctx, base);
      return;
    }
  }
  if (out_bytes != 0u) {
    StoreBE32(base + out_bytes, LoadBE32(base + static_cast<uint32_t>(ov + 4u)));
  }
  ctx.r3.u64 = LoadBE32(base + ov);
}

// sub_829E4F30 (crackdown2_recomp.103.cpp:17961, 100L, 36 callers)
REX_HOOK_RAW(sub_829E4F30) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829E4F30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  ctx.r3.u64 = 52u;
  ctx.r4.u64 = 0x24810000u;
  sub_8264DEF0(ctx, base);
  uint32_t obj = 0u;
  if (ctx.r3.u32 != 0u) {
    sub_82580578(ctx, base);
    obj = ctx.r3.u32;
  }
  if (obj == 0u) {
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = obj;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = a6;
  ctx.r7.u64 = a7;
  sub_82A34D80(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.u64 = obj;
    sub_82580578(ctx, base);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = 0x24810000u;
    sub_8264DEF8(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = obj;
  sub_829E4BD0(ctx, base);
}

// sub_82312D48 (crackdown2_recomp.246.cpp:2266, 103L, 36 callers)
REX_HOOK_RAW(sub_82312D48) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82312D48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t name_ptr = LoadBE32(base + ctx.r4.u32);
  uint32_t interned = 0u;
  if (name_ptr != 0u) {
    ctx.r3.u64 = name_ptr;
    sub_82DC03E8(ctx, base);
    interned = ctx.r3.u32;
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), interned);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 1u);
  StoreBE32(base + static_cast<uint32_t>(self + 16u), 0x820C5B10u);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + self, 0x820CD1E4u);
  StoreBE32(base + static_cast<uint32_t>(self + 16u), 0x820CB9B8u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 36u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 28u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 40u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 44u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 45u), 0u);
  const uint32_t old_ref = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  if (old_ref != 0u) {
    ctx.r3.u64 = old_ref;
    sub_82D9FB58(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  ctx.r3.u64 = self;
}

// sub_826147E8 (crackdown2_recomp.201.cpp:9704, 103L, 36 callers)
REX_HOOK_RAW(sub_826147E8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_826147E8(ctx, base);
    return;
  }
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 28u));
  const uint32_t target = ctx.r4.u32;
  uint32_t idx = 0u;
  while (node != 0u && idx != target) {
    node = LoadBE32(base + node);
    ++idx;
  }
  if (node == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t inner = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  const uint32_t entry = inner ? static_cast<uint32_t>(inner + 28u) : 0u;
  const uint32_t sentinel = static_cast<uint32_t>(ctx.r1.u32 - 16u);
  StoreBE32(base + sentinel, 0x82155680u);
  if (entry == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t link = static_cast<uint32_t>(entry + 4u);
  const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(entry + 8u));
  StoreBE32(base + static_cast<uint32_t>(entry + 8u), sentinel);
  StoreBE32(base + static_cast<uint32_t>(prev + 8u), sentinel);
  // Immediately unlink back to (link, prev).
  StoreBE32(base + static_cast<uint32_t>(link + 4u), prev);
  StoreBE32(base + static_cast<uint32_t>(prev + 8u), link);
  ctx.r3.u64 = static_cast<uint32_t>(entry - 28u);
}

// sub_82A6EBF0 (crackdown2_recomp.6.cpp:19933, 107L, 36 callers)
REX_HOOK_RAW(sub_82A6EBF0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A6EBF0(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(a + 12u));
  const uint32_t p2 = LoadBE32(base + static_cast<uint32_t>(b + 12u));
  if (p1 != p2) {
    if ((LoadBE32(base + static_cast<uint32_t>(p1 + 8u)) & 0x3F80u) != 15360u ||
        (LoadBE32(base + static_cast<uint32_t>(p2 + 8u)) & 0x3F80u) != 15360u) {
      ctx.r3.u64 = 0;
      return;
    }
    const uint32_t h1 = LoadBE32(base + a);
    const uint32_t h2 = LoadBE32(base + b);
    if (((h1 ^ h2) & 0x40000000u) != 0u) {
      ctx.r3.u64 = 0;
      return;
    }
    if ((h1 & 0x40000000u) != 0u && ((h1 ^ h2) & 0x01FFE000u) != 0u) {
      ctx.r3.u64 = 0;
      return;
    }
  }
  const uint32_t h1 = LoadBE32(base + a);
  const uint32_t h2 = LoadBE32(base + b);
  if (((h1 ^ h2) & 0x1Fu) != 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t k1 = (h1 >> 25) & 7u;
  const uint32_t k2 = (h2 >> 25) & 7u;
  if (k1 != k2) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t mask = (PpcSlw(1u, k1 << 1) - 1u) & 0xFFu;
  ctx.r3.u64 = ((((h1 >> 5) ^ (h2 >> 5)) & mask) == 0u) ? 1u : 0u;
}

// sub_8265D010 (crackdown2_recomp.190.cpp:10319, 116L, 36 callers)
REX_HOOK_RAW(sub_8265D010) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8265D010(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t out = ctx.r3.u32;
  const uint32_t mgr = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t slot_off = static_cast<uint32_t>((idx + 3180u) << 2);
  const uint32_t slot_addr = static_cast<uint32_t>(mgr + slot_off);
  const uint32_t ptr0 = LoadBE32(base + slot_addr);
  if (ptr0 != 0u) {
    ctx.r3.u64 = ptr0;
    sub_82917C98(ctx, base);
  }
  StoreBE32(base + out, LoadBE32(base + slot_addr));
  const uint32_t rec0 = static_cast<uint32_t>(mgr + idx * 24u);
  const uint32_t rec1 = static_cast<uint32_t>(mgr + (idx + 48u) * 24u);
  StoreBE32(base + static_cast<uint32_t>(out + 4u),
            (LoadBE32(base + static_cast<uint32_t>(rec0 + 1164u)) >> 23) & 3u);
  const uint32_t w12 = LoadBE32(base + static_cast<uint32_t>(rec1 + 12u));
  const uint32_t w16 = LoadBE32(base + static_cast<uint32_t>(rec1 + 16u));
  StoreBE32(base + static_cast<uint32_t>(out + 8u),
            (w16 & 0x800u) ? 4u : ((w12 >> 21) & 3u));
  StoreBE32(base + static_cast<uint32_t>(out + 12u),
            (w16 & 0x400u) ? 4u : ((w12 >> 19) & 3u));
  const uint32_t w0 = LoadBE32(base + rec1);
  StoreBE32(base + static_cast<uint32_t>(out + 16u), (w0 >> 10) & 7u);
  StoreBE32(base + static_cast<uint32_t>(out + 20u), (w0 >> 13) & 7u);
}

// sub_8265D0E8 (crackdown2_recomp.252.cpp:9992, 131L, 36 callers)
REX_HOOK_RAW(sub_8265D0E8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8265D0E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t src = ctx.r3.u32;
  const uint32_t mgr = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint64_t bit = PpcSrd(0x8000000000000000ULL, static_cast<uint32_t>(idx + 32u));
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = idx;
  ctx.r5.u64 = LoadBE32(base + src);
  ctx.r6.u64 = bit;
  sub_8291B6E0(ctx, base);
  const uint32_t p0 = LoadBE32(base + src);
  if (p0 != 0u) {
    ctx.r3.u64 = p0;
    sub_82917D10(ctx, base);
  }
  const uint32_t f4 = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  const uint32_t rec0_addr = static_cast<uint32_t>(mgr + idx * 24u + 1164u);
  StoreBE32(base + rec0_addr,
            (LoadBE32(base + rec0_addr) & ~0x01800000u) | ((f4 << 23) & 0x01800000u));
  const uint32_t flags_addr = static_cast<uint32_t>(mgr + 24u);
  StoreBE64(base + flags_addr, LoadBE64(base + flags_addr) | bit);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = idx;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(src + 8u));
  sub_822A88E0(ctx, base);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = idx;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(src + 12u));
  sub_8238A998(ctx, base);
  const uint32_t rec1_addr = static_cast<uint32_t>(mgr + (idx + 48u) * 24u);
  const uint32_t f16 = LoadBE32(base + static_cast<uint32_t>(src + 16u));
  StoreBE32(base + rec1_addr,
            (LoadBE32(base + rec1_addr) & ~0x1C00u) | ((f16 << 10) & 0x1C00u));
  StoreBE64(base + flags_addr, LoadBE64(base + flags_addr) | bit);
  const uint32_t f20 = LoadBE32(base + static_cast<uint32_t>(src + 20u));
  StoreBE32(base + rec1_addr,
            (LoadBE32(base + rec1_addr) & ~0xE000u) | ((f20 << 13) & 0xE000u));
  StoreBE64(base + flags_addr, LoadBE64(base + flags_addr) | bit);
}

// sub_82DCA0E0 (crackdown2_recomp.125.cpp:30001, 196L, 36 callers)
REX_HOOK_RAW(sub_82DCA0E0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DCA0E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t map = ctx.r3.u32;
  const uint32_t val = ctx.r5.u32;
  const uint32_t hash = ctx.r6.u32;
  uint32_t hdr = LoadBE32(base + map);
  if (hdr == 0u) {
    ctx.r3.u64 = map;
    ctx.r5.u64 = 8u;
    sub_82DC85C0(ctx, base);
  } else {
    const uint32_t cap_mask = LoadBE32(base + static_cast<uint32_t>(hdr + 4u));
    const uint32_t count = LoadBE32(base + hdr);
    if (static_cast<uint32_t>(count * 5u) > static_cast<uint32_t>((cap_mask + 1u) << 2)) {
      ctx.r3.u64 = map;
      ctx.r5.u64 = static_cast<uint32_t>((cap_mask + 1u) << 1);
      sub_82DC85C0(ctx, base);
    }
  }
  hdr = LoadBE32(base + map);
  const uint32_t mask = LoadBE32(base + static_cast<uint32_t>(hdr + 4u));
  const uint32_t count = LoadBE32(base + hdr);
  const uint32_t bucket = mask & hash;
  StoreBE32(base + hdr, static_cast<uint32_t>(count + 1u));
  hdr = LoadBE32(base + map);
  const uint32_t slot = static_cast<uint32_t>(hdr + (bucket << 4) + 8u);
  if (LoadBE32(base + slot) == 0xFFFFFFFEu) {
    StoreBE32(base + slot, 0xFFFFFFFFu);
    ctx.r3.u64 = static_cast<uint32_t>(slot + 4u);
    ctx.r4.u64 = val;
    sub_82DC67C8(ctx, base);
    return;
  }
  const uint32_t mask2 = LoadBE32(base + static_cast<uint32_t>(hdr + 4u));
  uint32_t probe = bucket;
  uint32_t free_slot = 0u;
  do {
    probe = (probe + 1u) & mask2;
    free_slot = static_cast<uint32_t>(hdr + (probe << 4) + 8u);
  } while (LoadBE32(base + free_slot) != 0xFFFFFFFEu);
  const uint32_t slot_val = LoadBE32(base + static_cast<uint32_t>(slot + 4u));
  const uint32_t slot_hash = LoadBE32(base + static_cast<uint32_t>(slot_val + 12u));
  const uint32_t dst_field = static_cast<uint32_t>(slot + 4u);
  const uint32_t home = slot_hash & mask2;
  if (home == bucket) {
    if (free_slot != 0u) {
      ctx.r3.u64 = free_slot;
      ctx.r4.u64 = slot;
      sub_82233360(ctx, base);
    }
    ctx.r3.u64 = dst_field;
    ctx.r4.u64 = val;
    sub_82DC6770(ctx, base);
    StoreBE32(base + slot, probe);
    return;
  }
  uint32_t prev_idx = home;
  uint32_t prev_slot = 0u;
  for (;;) {
    prev_slot = static_cast<uint32_t>(hdr + (prev_idx << 4) + 8u);
    if (LoadBE32(base + prev_slot) == bucket) {
      break;
    }
    prev_idx = LoadBE32(base + prev_slot);
  }
  if (free_slot != 0u) {
    ctx.r3.u64 = free_slot;
    ctx.r4.u64 = slot;
    sub_82233360(ctx, base);
  }
  StoreBE32(base + prev_slot, probe);
  ctx.r3.u64 = dst_field;
  ctx.r4.u64 = val;
  sub_82DC6770(ctx, base);
  StoreBE32(base + slot, 0xFFFFFFFFu);
}

// sub_82F22C84 (crackdown2_recomp.37.cpp:31218, 28L, 35 callers)
REX_HOOK_RAW(sub_82F22C84) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F22C84(ctx, base);
    return;
  }
  const int32_t sz = static_cast<int32_t>(0u - ctx.r12.u32) + 4095;
  const int32_t pages = sz >> 12;
  if (pages <= 0) {
    return;
  }
  uint32_t p = ctx.r1.u32;
  uint32_t v = 0u;
  for (int32_t i = 0; i < pages; ++i) {
    p = static_cast<uint32_t>(p - 4096u);
    v = LoadBE32(base + p);
  }
  ctx.r0.u64 = v;
  ctx.r11.u64 = p;
}

// sub_829B35A0 (crackdown2_recomp.86.cpp:18650, 33L, 35 callers)
REX_HOOK_RAW(sub_829B35A0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829B35A0(ctx, base);
    return;
  }
  const uint32_t s = ctx.r3.u32;
  StoreBE32(base + s, 0x8202D7E8u);
  StoreBE32(base + static_cast<uint32_t>(s + 4u), 9u);
  StoreBE32(base + static_cast<uint32_t>(s + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(s + 12u), 0u);
  StoreBE32(base + static_cast<uint32_t>(s + 16u), ctx.r4.u32);
  StoreBE32(base + static_cast<uint32_t>(s + 20u), ctx.r5.u32);
  StoreBE32(base + static_cast<uint32_t>(s + 24u), ctx.r6.u32);
  StoreBE32(base + static_cast<uint32_t>(s + 28u), ctx.r7.u32);
  StoreBE32(base + static_cast<uint32_t>(s + 32u), ctx.r8.u32);
  StoreBE32(base + static_cast<uint32_t>(s + 36u), ctx.r9.u32);
}

// sub_82D9D610 (crackdown2_recomp.127.cpp:28008, 37L, 35 callers)
REX_HOOK_RAW(sub_82D9D610) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82D9D610(ctx, base);
    return;
  }
  const uint32_t str = ctx.r3.u32;
  uint32_t len = ctx.r4.u32;
  uint32_t h = ctx.r5.u32;
  while (len != 0u) {
    --len;
    uint32_t c = LoadBE8(base + static_cast<uint32_t>(str + len));
    if (c >= 65u && c <= 90u) {
      c += 32u;
    }
    h = static_cast<uint32_t>(h * 33u) ^ c;
  }
  ctx.r3.u64 = h;
}

// sub_8281B4B8 (crackdown2_recomp.219.cpp:13917, 46L, 35 callers)
REX_HOOK_RAW(sub_8281B4B8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8281B4B8(ctx, base);
    return;
  }
  if (LoadBE8(base + 0x8392B960u) != 0u) {
    const uint32_t p = LoadBE32(base + 0x8392B958u);
    if (p != 0u) {
      const uint8_t v = LoadBE8(base + static_cast<uint32_t>(p + 42u));
      if (v != 255u) {
        ctx.r3.u64 = v;
        return;
      }
    }
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t p = LoadBE32(base + static_cast<uint32_t>(0x8392A830u + 4396u));
  ctx.r3.u64 = p ? LoadBE8(base + static_cast<uint32_t>(p + 42u)) : 255u;
}

// sub_82DD1190 (crackdown2_recomp.214.cpp:29300, 46L, 35 callers)
REX_HOOK_RAW(sub_82DD1190) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD1190(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t pair = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + pair);
  if (p0 != 0u) {
    ctx.r3.u64 = p0;
    sub_8225E190(ctx, base);
  }
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
  if (p1 != 0u) {
    ctx.r3.u64 = p1;
    sub_8225E190(ctx, base);
  }
}

// sub_82DD1300 (crackdown2_recomp.233.cpp:27931, 46L, 35 callers)
REX_HOOK_RAW(sub_82DD1300) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD1300(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t pair = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + pair);
  if (p0 != 0u) {
    ctx.r3.u64 = p0;
    sub_82D9FB58(ctx, base);
  }
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
  if (p1 != 0u) {
    ctx.r3.u64 = p1;
    sub_82D9FB58(ctx, base);
  }
}

// sub_82DD1348 (crackdown2_recomp.243.cpp:27824, 46L, 35 callers)
REX_HOOK_RAW(sub_82DD1348) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD1348(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t pair = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + pair);
  if (p0 != 0u) {
    ctx.r3.u64 = p0;
    sub_82D9F9B0(ctx, base);
  }
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
  if (p1 != 0u) {
    ctx.r3.u64 = p1;
    sub_82D9F9B0(ctx, base);
  }
}

// sub_829B7AB0 (crackdown2_recomp.23.cpp:19522, 54L, 35 callers)
REX_HOOK_RAW(sub_829B7AB0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829B7AB0(ctx, base);
    return;
  }
  uint32_t dst = ctx.r3.u32;
  uint32_t rem = ctx.r4.u32;
  uint32_t src = ctx.r5.u32;
  if (rem == 0u) {
    ctx.r3.u64 = 0x80070057u;
    return;
  }
  const void* nul = std::memchr(base + src, 0, rem);
  if (nul != nullptr) {
    const size_t copy_len = static_cast<size_t>(static_cast<const uint8_t*>(nul) - (base + src)) + 1u;
    std::memcpy(base + dst, base + src, copy_len);
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t n = rem - 1u;
  if (n != 0u) {
    std::memcpy(base + dst, base + src, n);
  }
  StoreBE8(base + dst + n, 0u);
  ctx.r3.u64 = 0x8007007Au;
}

// sub_8276F0C0 (crackdown2_recomp.33.cpp:12801, 61L, 35 callers)
REX_HOOK_RAW(sub_8276F0C0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8276F0C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x82146F00u);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0x820FC01Cu);
  const uint32_t mgr = LoadBE32(base + 0x83801028u);
  if (mgr != 0u) {
    const uint32_t arg = LoadBE32(base + static_cast<uint32_t>(mgr + 1064u));
    if (static_cast<int32_t>(arg) != 0) {
      ctx.r3.u64 = mgr;
      ctx.r4.u64 = arg;
      sub_8276F6C8(ctx, base);
    }
  }
  ctx.r3.u64 = self;
  sub_8264B398(ctx, base);
}

// sub_82902698 (crackdown2_recomp.113.cpp:17518, 63L, 35 callers)
REX_HOOK_RAW(sub_82902698) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82902698(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  uint32_t head = LoadBE32(base + 0x83A056F0u);
  uint32_t cur = LoadBE32(base + head);
  while (cur != head) {
    const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(cur + 8u));
    const uint32_t vt = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = a3;
    ctx.r5.u64 = a4;
    ctx.r6.u64 = a5;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 4u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    head = LoadBE32(base + 0x83A056F0u);
    cur = LoadBE32(base + cur);
  }
}

// sub_82939240 (crackdown2_recomp.117.cpp:17985, 66L, 35 callers)
REX_HOOK_RAW(sub_82939240) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82939240(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t st = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(st + 12u));
    slot = static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 3) - 8u);
  } else {
    ctx.r3.u64 = st;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  const uint32_t top = LoadBE32(base + static_cast<uint32_t>(st + 8u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(slot + 4u));
  ctx.r4.u64 = static_cast<uint32_t>(top - 8u);
  sub_8294B8C8(ctx, base);
  const uint32_t src = ctx.r3.u32;
  const uint32_t cur_top = LoadBE32(base + static_cast<uint32_t>(st + 8u));
  StoreBE32(base + static_cast<uint32_t>(cur_top - 8u), LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(cur_top - 4u),
            LoadBE32(base + static_cast<uint32_t>(src + 4u)));
}

// sub_82765250 (crackdown2_recomp.155.cpp:11877, 74L, 35 callers)
REX_HOOK_RAW(sub_82765250) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82765250(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t ret = ctx.r3.u32;
  uint32_t ptr = ctx.r4.u32;
  const uint32_t size = ctx.r5.u32;
  sub_82765818(ctx, base);
  if (ctx.r3.u32 == 0u) {
    return;
  }
  const uint32_t words = size >> 2;
  for (uint32_t i = 0u; i < words; ++i) {
    StoreBE32(base + ptr, __builtin_bswap32(LoadBE32(base + ptr)));
    ptr += 4u;
  }
  ctx.r3.u64 = ret;
}

// sub_82829E20 (crackdown2_recomp.136.cpp:15536, 85L, 35 callers)
REX_HOOK_RAW(sub_82829E20) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82829E20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t flag = ctx.r5.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), self);
  const uint32_t arr = LoadBE32(base + 0x83801560u);
  const uint32_t vt = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 88u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t slot = static_cast<uint32_t>(arr + (static_cast<uint32_t>(ctx.r3.u32 + 1u) << 4));
  ctx.r3.u64 = slot;
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_827FAF00(ctx, base);
  StoreBE8(base + static_cast<uint32_t>(self + 548u), 1u);
  const uint32_t vt2 = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 88u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const int32_t id = ctx.r3.s32;
  if (id != 1 && (flag & 0xFFu) != 0u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 56u));
    ctx.r4.u64 = static_cast<uint32_t>(id);
    ctx.r5.u64 = arg4;
    sub_82821450(ctx, base);
  }
}

// sub_82DCF498 (crackdown2_recomp.26.cpp:28722, 90L, 35 callers)
REX_HOOK_RAW(sub_82DCF498) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DCF498(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t tmp = static_cast<uint32_t>(frame.sp + 96u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = ctx.r6.u64;
  sub_823BF258(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = tmp;
  sub_82DCE848(ctx, base);
  ctx.r3.u64 = tmp;
  sub_82DB4370(ctx, base);
  const uint32_t tag_addr = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE8(base + tag_addr, 3u);
  const uint32_t mgr = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t obj = static_cast<uint32_t>(mgr + 16u);
  const uint32_t vt = LoadBE32(base + obj);
  const uint32_t p304 = static_cast<uint32_t>(LoadBE32(base + a5) + 304u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = a4;
  sub_82DB41F0(ctx, base);
  const uint32_t conv = ctx.r3.u32;
  ctx.r3.u64 = obj;
  ctx.r4.u64 = a5;
  ctx.r5.u64 = p304;
  ctx.r6.u64 = conv;
  ctx.r7.u64 = tag_addr;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 40u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = tmp;
  sub_82DB4370(ctx, base);
}

// sub_82230B00 (crackdown2_recomp.122.cpp:502, 92L, 35 callers)
REX_HOOK_RAW(sub_82230B00) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82230B00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t pair = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + pair);
  if (p0 != 0u) {
    const uint32_t rc = LoadBE32(base + static_cast<uint32_t>(p0 + 8u)) - 1u;
    StoreBE32(base + static_cast<uint32_t>(p0 + 8u), rc);
    if ((rc & 0x70000000u) != 0x10000000u) {
      StoreBE32(base + static_cast<uint32_t>(p0 + 8u), (rc & 0x8FFFFFFFu) | 0x10000000u);
      const uint32_t vt = LoadBE32(base + p0);
      ctx.r3.u64 = p0;
      ctx.r4.u64 = 1u;
      ctx.ctr.u64 = LoadBE32(base + vt);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
  if (p1 != 0u) {
    const uint32_t rc = LoadBE32(base + static_cast<uint32_t>(p1 + 8u)) - 1u;
    StoreBE32(base + static_cast<uint32_t>(p1 + 8u), rc);
    if ((rc & 0x70000000u) != 0x10000000u) {
      StoreBE32(base + static_cast<uint32_t>(p1 + 8u), (rc & 0x8FFFFFFFu) | 0x10000000u);
      const uint32_t vt = LoadBE32(base + p1);
      ctx.r3.u64 = p1;
      ctx.r4.u64 = 1u;
      ctx.ctr.u64 = LoadBE32(base + vt);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
}

// sub_82DD10F0 (crackdown2_recomp.249.cpp:28739, 92L, 35 callers)
REX_HOOK_RAW(sub_82DD10F0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD10F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t pair = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + pair);
  if (p0 != 0u) {
    const uint32_t rc = LoadBE32(base + static_cast<uint32_t>(p0 + 8u)) + 1u;
    StoreBE32(base + static_cast<uint32_t>(p0 + 8u), rc);
    if ((rc & 0x70000000u) != 0u) {
      StoreBE32(base + static_cast<uint32_t>(p0 + 8u), rc & 0x8FFFFFFFu);
      const uint32_t vt = LoadBE32(base + p0);
      ctx.r3.u64 = p0;
      ctx.r4.u64 = 2u;
      ctx.ctr.u64 = LoadBE32(base + vt);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
  if (p1 != 0u) {
    const uint32_t rc = LoadBE32(base + static_cast<uint32_t>(p1 + 8u)) + 1u;
    StoreBE32(base + static_cast<uint32_t>(p1 + 8u), rc);
    if ((rc & 0x70000000u) != 0u) {
      StoreBE32(base + static_cast<uint32_t>(p1 + 8u), rc & 0x8FFFFFFFu);
      const uint32_t vt = LoadBE32(base + p1);
      ctx.r3.u64 = p1;
      ctx.r4.u64 = 2u;
      ctx.ctr.u64 = LoadBE32(base + vt);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
}

// sub_829D5EB8 (crackdown2_recomp.54.cpp:19442, 106L, 35 callers)
REX_HOOK_RAW(sub_829D5EB8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829D5EB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = LoadBE32(base + static_cast<uint32_t>(self + 436u));
  if (target == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 288u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 276u));
  if (cur >= end || LoadBE32(base + static_cast<uint32_t>(self + 212u)) != 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  uint32_t a4 = 0u;
  uint32_t a5 = 0u;
  const uint32_t p260 = LoadBE32(base + static_cast<uint32_t>(self + 260u));
  if (p260 != 0u) {
    const uint32_t p60 = LoadBE32(base + static_cast<uint32_t>(p260 + 60u));
    if (p60 != 0u && LoadBE32(base + static_cast<uint32_t>(p60 + 4u)) == 14u) {
      a4 = LoadBE32(base + static_cast<uint32_t>(p60 + 64u));
      a5 = LoadBE32(base + static_cast<uint32_t>(p60 + 68u));
    }
  }
  const uint32_t vt = LoadBE32(base + target);
  const uint32_t buf = LoadBE32(base + static_cast<uint32_t>(self + 272u));
  ctx.r3.u64 = target;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = static_cast<uint32_t>(buf + (cur << 2));
  ctx.r7.u64 = static_cast<uint32_t>(end - cur);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 12u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE32(base + static_cast<uint32_t>(self + 288u),
            LoadBE32(base + static_cast<uint32_t>(self + 276u)));
}

// sub_82205308 (crackdown2_recomp.181.cpp:169, 121L, 35 callers)
REX_HOOK_RAW(sub_82205308) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82205308(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t v0 = ctx.r4.u32;
  const uint32_t v1 = ctx.r5.u32;
  const uint32_t buf = static_cast<uint32_t>(frame.sp + 96u);
  StoreBE32(base + buf, LoadBE32(base + v0));
  StoreBE32(base + static_cast<uint32_t>(buf + 4u),
            LoadBE32(base + static_cast<uint32_t>(v0 + 4u)));
  StoreBE32(base + static_cast<uint32_t>(buf + 8u),
            LoadBE32(base + static_cast<uint32_t>(v0 + 8u)) ^ 0x80000000u);
  StoreBE32(base + static_cast<uint32_t>(buf + 12u), LoadBE32(base + v1));
  StoreBE32(base + static_cast<uint32_t>(buf + 16u),
            LoadBE32(base + static_cast<uint32_t>(v1 + 4u)));
  StoreBE32(base + static_cast<uint32_t>(buf + 20u),
            LoadBE32(base + static_cast<uint32_t>(v1 + 8u)) ^ 0x80000000u);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) + 1u);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  ctx.r4.u64 = buf;
  ctx.r5.s64 = -1;
  sub_82CD7618(ctx, base);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
}

// sub_821D7D60 (crackdown2_recomp.99.cpp:3, 123L, 35 callers)
REX_HOOK_RAW(sub_821D7D60) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_821D7D60(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag_arg = ctx.r4.u32 & 0xFFu;
  uint32_t ok = ((LoadBE8(base + static_cast<uint32_t>(self + 30u)) & 0x40u) == 0u) ? 1u : 0u;
  const uint32_t info = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint8_t b1510 = LoadBE8(base + static_cast<uint32_t>(info + 1510u));
  const bool cond = (b1510 & 0x20u) == 0u && (b1510 & 0x08u) == 0u &&
                    (LoadBE8(base + static_cast<uint32_t>(info + 1509u)) & 1u) == 0u;
  if (!cond && flag_arg != 0u) {
    ok = 0u;
  }
  const int32_t kind = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 20u)));
  if (kind == 5) {
    if ((LoadBE8(base + static_cast<uint32_t>(info + 1517u)) & 0x04u) == 0u) {
      ok = 0u;
    }
  } else if (kind == 6) {
    if ((LoadBE8(base + static_cast<uint32_t>(info + 1517u)) & 0x08u) == 0u) {
      ok = 0u;
    }
  }
  const uint16_t id = LoadBE16(base + static_cast<uint32_t>(info + 1496u));
  if (id == 283u || id == 284u || id == 285u) {
    ok = 0u;
  }
  ctx.r3.u64 = ok;
}

// sub_82A683D8 (crackdown2_recomp.35.cpp:19846, 140L, 35 callers)
REX_HOOK_RAW(sub_82A683D8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A683D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t mgr = ctx.r3.u32;
  const int32_t code = ctx.r4.s32;
  const uint32_t val = ctx.r5.u32;
  auto assert_fail = [&](uint32_t msg, uint32_t line) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = msg;
    ctx.r6.u64 = 0x82058C60u;
    ctx.r7.u64 = line;
    sub_82A625A0(ctx, base);
  };
  if (mgr == 0u) {
    assert_fail(0x8205891Cu, 1100u);
  }
  if (code < 1966) {
    assert_fail(0x82058EE8u, 1101u);
  }
  if (code >= 2086) {
    assert_fail(0x82058ECCu, 1102u);
  }
  ctx.r3.u64 = LoadBE32(base + mgr);
  ctx.r4.u64 = 8u;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(mgr + 4u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t node = ctx.r3.u32;
  if (node == 0u) {
    assert_fail(0x82058E90u, 1110u);
    ctx.r3.u64 = 16u;
    return;
  }
  StoreBE32(base + node, static_cast<uint32_t>(code));
  StoreBE32(base + static_cast<uint32_t>(node + 4u), val);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(mgr + 2440u));
  ctx.r4.u64 = node;
  sub_82A67390(ctx, base);
  ctx.r3.u64 = 0u;
}

// sub_829DDAF0 (crackdown2_recomp.38.cpp:18848, 162L, 35 callers)
REX_HOOK_RAW(sub_829DDAF0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829DDAF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  if ((LoadBE32(base + static_cast<uint32_t>(self + 204u)) & 1u) != 0u &&
      LoadBE32(base + static_cast<uint32_t>(self + 296u)) != 0u) {
    const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 300u));
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 304u));
    if (count >= cap) {
      ctx.r3.u64 = static_cast<uint32_t>(cap * 48u);
      ctx.r4.u64 = 0x24810000u;
      sub_8264DEF0(ctx, base);
      const uint32_t new_buf = ctx.r3.u32;
      if (new_buf == 0u) {
        ctx.r3.u64 = 0x8007000Eu;
        return;
      }
      const uint32_t cur_cnt = LoadBE32(base + static_cast<uint32_t>(self + 300u));
      ctx.r3.u64 = new_buf;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 296u));
      ctx.r5.u64 = static_cast<uint32_t>(cur_cnt * 24u);
      sub_82F1E480(ctx, base);
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 296u));
      ctx.r4.u64 = 0x24810000u;
      sub_8264DEF8(ctx, base);
      const uint32_t old_cap = LoadBE32(base + static_cast<uint32_t>(self + 304u));
      StoreBE32(base + static_cast<uint32_t>(self + 296u), new_buf);
      StoreBE32(base + static_cast<uint32_t>(self + 304u), old_cap << 1);
    }
    const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(self + 300u));
    const uint32_t buf = LoadBE32(base + static_cast<uint32_t>(self + 296u));
    const uint32_t rec = static_cast<uint32_t>(buf + idx * 24u);
    StoreBE32(base + rec, LoadBE32(base + static_cast<uint32_t>(self + 264u)));
    const uint32_t v276 = LoadBE32(base + static_cast<uint32_t>(self + 276u));
    StoreBE32(base + static_cast<uint32_t>(rec + 4u), v276 << 2);
    for (uint32_t j = 0u; j < 4u; ++j) {
      StoreBE32(base + static_cast<uint32_t>(buf + (idx * 6u + j + 2u) * 4u), 0xFFFFFFFFu);
    }
    StoreBE32(base + static_cast<uint32_t>(self + 300u), idx + 1u);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 284u),
            LoadBE32(base + static_cast<uint32_t>(self + 276u)));
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  sub_829DADA8(ctx, base);
  ctx.r3.u64 = 0u;
}

// sub_82958878 (crackdown2_recomp.140.cpp:18332, 9L, 34 callers)
REX_HOOK_RAW(sub_82958878) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82958878(ctx, base);
    return;
  }
  const uint32_t p = LoadBE32(base + static_cast<uint32_t>(ctx.r13.u32 + 256u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(p + 332u));
}

// sub_82938EA8 (crackdown2_recomp.251.cpp:18295, 17L, 34 callers)
REX_HOOK_RAW(sub_82938EA8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82938EA8(ctx, base);
    return;
  }
  const uint32_t st = ctx.r3.u32;
  const uint32_t top = LoadBE32(base + static_cast<uint32_t>(st + 8u));
  StoreBE32(base + top, 0u);
  StoreBE32(base + static_cast<uint32_t>(st + 8u), static_cast<uint32_t>(top + 8u));
}

// sub_82E1A670 (crackdown2_recomp.202.cpp:28126, 47L, 34 callers)
REX_HOOK_RAW(sub_82E1A670) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82E1A670(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t width = ctx.r4.u32;
  sub_82E1A4E8(ctx, base);
  uint32_t val = ctx.r3.u32;
  if ((val & PpcSlw(1u, static_cast<uint32_t>(width - 1u))) != 0u) {
    val |= PpcSlw(0xFFFFFFFFu, width);
  }
  ctx.r3.u64 = val;
}

// ===== Wave 17 Part 2 (38 hooks, callers 34..32) =====

// sub_82ED1320 (crackdown2_recomp.15.cpp:31655, 49L, 34 callers)
REX_HOOK_RAW(sub_82ED1320) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82ED1320(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t buf = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r3.u64 = buf;
  ctx.r4.u64 = 64u;
  ctx.r5.u64 = a3;
  sub_82ED92C8(ctx, base);
  ctx.r3.u64 = buf;
  ctx.r4.u64 = 64u;
  ctx.r5.u64 = a4;
  sub_82ED9328(ctx, base);
  ctx.r3.u64 = buf;
  sub_82ED92C0(ctx, base);
}

// sub_82B57470 (crackdown2_recomp.142.cpp:22805, 54L, 34 callers)
REX_HOOK_RAW(sub_82B57470) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B57470(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  sub_82B2B178(ctx, base);
  if ((flags & 1u) != 0u) {
    const uint32_t prev_addr = static_cast<uint32_t>(self - 4u);
    ctx.r3.u64 = LoadBE32(base + prev_addr);
    ctx.r4.u64 = prev_addr;
    sub_82B2B178(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8264A578 (crackdown2_recomp.21.cpp:10460, 55L, 34 callers)
REX_HOOK_RAW(sub_8264A578) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8264A578(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  sub_8264A260(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = self;
  sub_8264A210(ctx, base);
  ctx.r3.u64 = 1u;
}

// sub_82DBAE00 (crackdown2_recomp.155.cpp:26910, 80L, 34 callers)
REX_HOOK_RAW(sub_82DBAE00) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DBAE00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const uint32_t tmp = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = static_cast<uint32_t>(LoadBE32(base + a4) + 596u);
  sub_82D9F170(ctx, base);
  const uint32_t vt = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = tmp;
  ctx.r6.u64 = a6;
  ctx.r7.u64 = a7;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 40u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t res = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + tmp);
  const uint32_t rc_addr = static_cast<uint32_t>(obj + 8u);
  StoreBE32(base + rc_addr, static_cast<uint32_t>(LoadBE32(base + rc_addr) - 1u));
  if (LoadBE32(base + rc_addr) == 0u) {
    ctx.r3.u64 = obj;
    sub_82229A88(ctx, base);
  }
  ctx.r3.u64 = res;
}

// sub_82F25790 (crackdown2_recomp.159.cpp:31108, 81L, 34 callers)
REX_HOOK_RAW(sub_82F25790) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F25790(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 2816u);
  const uint32_t rec = static_cast<uint32_t>(frame.sp + 96u);
  const uint32_t ctx_buf = static_cast<uint32_t>(frame.sp + 176u);
  const uint32_t ptrs = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t lr_slot = static_cast<uint32_t>(frame.sp + 2808u);
  StoreBE32(base + lr_slot, static_cast<uint32_t>(ctx.lr));
  StoreBE32(base + rec, 0u);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 100u);
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 76u;
  sub_82F21F60(ctx, base);
  StoreBE32(base + ptrs, rec);
  StoreBE32(base + static_cast<uint32_t>(ptrs + 4u), ctx_buf);
  ctx.r3.u64 = ctx_buf;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 2624u;
  sub_82F21F60(ctx, base);
  const uint32_t ret_addr = LoadBE32(base + lr_slot);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 1u);
  StoreBE32(base + rec, 0xC0000417u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), ret_addr);
  ctx.r3.u64 = 0u;
  sub_829557D8(ctx, base);
  ctx.r3.u64 = ptrs;
  sub_82955918(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.u64 = 2u;
    sub_82F34BE8(ctx, base);
  }
  ctx.r3.u64 = 30u;
  __imp__KeBugCheck(ctx, base);
}

// sub_82817A60 (crackdown2_recomp.173.cpp:14142, 82L, 34 callers)
REX_HOOK_RAW(sub_82817A60) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82817A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if (LoadBE8(base + static_cast<uint32_t>(a + 4u)) == 0u) {
    ctx.r3.u64 = a;
    sub_828179C8(ctx, base);
  }
  if (LoadBE8(base + static_cast<uint32_t>(b + 4u)) == 0u) {
    ctx.r3.u64 = b;
    sub_828179C8(ctx, base);
  }
  const uint32_t va = LoadBE32(base + a);
  const uint32_t vb = LoadBE32(base + b);
  ctx.r3.u64 = ((va == 0u) == (vb == 0u)) ? 1u : 0u;
}

// sub_82735558 (crackdown2_recomp.183.cpp:12183, 84L, 34 callers)
REX_HOOK_RAW(sub_82735558) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82735558(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint8_t a6 = static_cast<uint8_t>(ctx.r6.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), 7u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 88u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u),
            LoadBE32(base + static_cast<uint32_t>(self + 20u)));
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 84u);
  ctx.r4.u64 = a4;
  ctx.r5.u64 = 0u;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  const uint32_t tail = static_cast<uint32_t>(frame.sp + 120u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 112u), a5);
  StoreBE8(base + tail, a6);
  StoreBE8(base + static_cast<uint32_t>(tail + 1u), a6);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 0xFFFFFFFFu);
  ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r5.u64 = 0u;
  ctx.r6.s64 = -1;
  ctx.r7.s64 = -1;
  ctx.r8.u64 = tail;
  sub_82735A30(ctx, base);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 108u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 88u));
    sub_8264DCF8(ctx, base);
  }
  const uint32_t cnt_addr = static_cast<uint32_t>(self + 20u);
  StoreBE32(base + cnt_addr, static_cast<uint32_t>(LoadBE32(base + cnt_addr) + 1u));
}

// sub_828179C8 (crackdown2_recomp.169.cpp:13963, 85L, 34 callers)
REX_HOOK_RAW(sub_828179C8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_828179C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t stream = LoadBE32(base + self);
  if (stream == 0u) {
    StoreBE32(base + self, 0u);
  } else {
    const uint32_t ptr_slot = LoadBE32(base + static_cast<uint32_t>(stream + 32u));
    const uint32_t buf_ptr = LoadBE32(base + ptr_slot);
    int32_t ch = -1;
    if (buf_ptr != 0u &&
        static_cast<int32_t>(
            LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(stream + 48u)))) > 0) {
      ch = LoadBE8(base + buf_ptr);
    } else {
      const uint32_t vt = LoadBE32(base + stream);
      ctx.r3.u64 = stream;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 16u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      ch = ctx.r3.s32;
    }
    if (ch == -1) {
      StoreBE32(base + self, 0u);
    } else {
      StoreBE8(base + static_cast<uint32_t>(self + 5u), static_cast<uint8_t>(ch));
    }
  }
  StoreBE8(base + static_cast<uint32_t>(self + 4u), 1u);
  ctx.r3.u64 = LoadBE8(base + static_cast<uint32_t>(self + 5u));
}

// sub_82B30D80 (crackdown2_recomp.76.cpp:21975, 97L, 34 callers)
REX_HOOK_RAW(sub_82B30D80) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B30D80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t f5 = ctx.r5.u32;
  const uint32_t f6 = ctx.r6.u32;
  const uint32_t f7 = ctx.r7.u32;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(a4 + 4u));
  while (node != 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 16u)) != 0u) {
      const uint32_t hdr = LoadBE32(base + node);
      const uint32_t kind = (hdr >> 25) & 7u;
      if (kind != 0u && (hdr & 0x1Fu) == f6 && kind == f5 && ((hdr >> 5) & 0xFFu) == f7) {
        ctx.r3.u64 = node;
        return;
      }
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  }
  ctx.r3.u64 = a3;
  ctx.r4.u64 = a4;
  sub_82A828A0(ctx, base);
  const uint32_t res = ctx.r3.u32;
  const uint32_t old = LoadBE32(base + res);
  const uint32_t val =
      (old & 0xF1FFE000u) | ((f5 & 7u) << 25) | ((f7 & 0xFFu) << 5) | (f6 & 0x1Fu);
  StoreBE32(base + res, val);
  ctx.r3.u64 = res;
}

// sub_8282DB78 (crackdown2_recomp.132.cpp:14633, 102L, 34 callers)
REX_HOOK_RAW(sub_8282DB78) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8282DB78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t row = ctx.r4.u32;
  for (int32_t i = 0; i < 16; ++i) {
    sub_82812AF8(ctx, base);
    if (i == static_cast<int32_t>(ctx.r3.u32 & 0xFFu)) {
      continue;
    }
    const uint32_t entry =
        static_cast<uint32_t>(((static_cast<uint32_t>(i) << 8) & 0xFF00u) + 0x8392A838u);
    if (entry == 0u || LoadBE8(base + static_cast<uint32_t>(entry + 40u)) == 0u ||
        LoadBE8(base + static_cast<uint32_t>(entry + 41u)) != 2u) {
      continue;
    }
    if ((LoadBE8(base + static_cast<uint32_t>(self + 135u)) & 0x06u) == 0u) {
      continue;
    }
    const uint32_t tbl = LoadBE32(base + static_cast<uint32_t>(self + 48u));
    const uint32_t row_ptr = static_cast<uint32_t>(tbl + row * 20u);
    StoreBE8(base + static_cast<uint32_t>(row_ptr + (static_cast<uint32_t>(i) & 0xFFu)), 2u);
    ctx.r3.u64 = row_ptr;
  }
}

// sub_82DACED8 (crackdown2_recomp.188.cpp:27957, 107L, 34 callers)
REX_HOOK_RAW(sub_82DACED8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DACED8(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const double a00 = static_cast<double>(LoadBEF32(base + a));
  const double a01 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 4u)));
  const double a02 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 8u)));
  const double a10 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 12u)));
  const double a11 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 16u)));
  const double a12 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 20u)));

  const double b00_0 = static_cast<double>(LoadBEF32(base + b));
  const double b10_0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 12u)));
  const double r00 = static_cast<double>(static_cast<float>(
      std::fma(b10_0, a01, static_cast<double>(static_cast<float>(b00_0 * a00)))));
  StoreBEF32(base + a, static_cast<float>(r00));

  const double b10_1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 12u)));
  const double b00_1 = static_cast<double>(LoadBEF32(base + b));
  const double r10 = static_cast<double>(static_cast<float>(
      std::fma(b10_1, a11, static_cast<double>(static_cast<float>(b00_1 * a10)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 12u), static_cast<float>(r10));

  const double b11_0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 16u)));
  const double b01_0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 4u)));
  const double r01 = static_cast<double>(static_cast<float>(
      std::fma(a01, b11_0, static_cast<double>(static_cast<float>(a00 * b01_0)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 4u), static_cast<float>(r01));

  const double b11_1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 16u)));
  const double b01_1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 4u)));
  const double r11 = static_cast<double>(static_cast<float>(
      std::fma(a11, b11_1, static_cast<double>(static_cast<float>(a10 * b01_1)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 16u), static_cast<float>(r11));

  const double b12_0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 20u)));
  const double b02_0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 8u)));
  const double t02 = static_cast<double>(static_cast<float>(
      std::fma(a01, b12_0, static_cast<double>(static_cast<float>(a00 * b02_0)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 8u), static_cast<float>(t02 + a02));

  const double b12_1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 20u)));
  const double b02_1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 8u)));
  const double t12 = static_cast<double>(static_cast<float>(
      std::fma(a11, b12_1, static_cast<double>(static_cast<float>(a10 * b02_1)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 20u), static_cast<float>(t12 + a12));
}

// sub_82DD0700 (crackdown2_recomp.120.cpp:28016, 120L, 34 callers)
REX_HOOK_RAW(sub_82DD0700) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD0700(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x820C46D4u);
  const uint32_t p28 = LoadBE32(base + static_cast<uint32_t>(self + 28u));
  if (p28 != 0u) {
    ctx.r3.u64 = p28;
    ctx.r4.u64 = 1u;
    sub_82DD0640(ctx, base);
  }
  auto clear_pair = [&](uint32_t pair) {
    if ((LoadBE8(base + static_cast<uint32_t>(pair + 8u)) & 2u) == 0u) {
      const uint32_t p0 = LoadBE32(base + pair);
      if (p0 != 0u) {
        ctx.r3.u64 = p0;
        sub_82D9FB58(ctx, base);
      }
    }
    StoreBE32(base + pair, 0u);
    if ((LoadBE8(base + static_cast<uint32_t>(pair + 8u)) & 1u) == 0u) {
      const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
      if (p1 != 0u) {
        ctx.r3.u64 = p1;
        sub_82D9FB58(ctx, base);
      }
    }
    StoreBE32(base + static_cast<uint32_t>(pair + 4u), 0u);
  };
  clear_pair(static_cast<uint32_t>(self + 16u));
  clear_pair(static_cast<uint32_t>(self + 4u));
}

// sub_82A4E700 (crackdown2_recomp.82.cpp:20485, 5L, 33 callers)
REX_HOOK_RAW(sub_82A4E700) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A4E700(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_82A4E5A8(ctx, base);
}

// sub_823CDB50 (crackdown2_recomp.18.cpp:4186, 37L, 33 callers)
REX_HOOK_RAW(sub_823CDB50) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_823CDB50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  sub_823CD978(ctx, base);
  StoreBE32(base + self, 0x820FAA24u);
  ctx.r3.u64 = self;
}

// sub_82E31AB8 (crackdown2_recomp.167.cpp:30616, 44L, 33 callers)
REX_HOOK_RAW(sub_82E31AB8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82E31AB8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t key = ctx.r4.s32;
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 96u));
  if (count != 0u) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 92u));
    for (uint32_t i = 0u; i < count; ++i) {
      const uint32_t elem = static_cast<uint32_t>(arr + (i << 3));
      if (static_cast<int32_t>(LoadBE32(base + elem)) == key) {
        ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(elem + 4u));
        return;
      }
    }
  }
  ctx.r3.u64 = 0u;
}

// sub_82651B18 (crackdown2_recomp.43.cpp:11001, 57L, 33 callers)
REX_HOOK_RAW(sub_82651B18) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82651B18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t child = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 76u));
  if (child != 0u) {
    const uint32_t sub = static_cast<uint32_t>(child + 48u);
    const uint32_t vt = LoadBE32(base + sub);
    ctx.r3.u64 = sub;
    ctx.r4.u64 = LoadBE32(base + 0x838240F8u);
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 4u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      ctx.r3.u64 = child;
      return;
    }
  }
  ctx.r3.u64 = 0u;
}

// sub_82A49D50 (crackdown2_recomp.64.cpp:20990, 63L, 33 callers)
REX_HOOK_RAW(sub_82A49D50) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A49D50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192u);
  const uint32_t orig_r5 = ctx.r5.u32;
  const uint32_t orig_r6 = ctx.r6.u32;
  const uint32_t orig_r7 = ctx.r7.u32;
  const uint32_t orig_r9 = ctx.r9.u32;
  const uint32_t orig_r10 = ctx.r10.u32;
  const uint32_t s276 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 276u));
  const uint32_t s284 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 284u));
  const uint32_t s292 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 292u));
  const uint32_t s300 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 300u));
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), orig_r9);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), orig_r10);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), s276);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 3u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 124u), s284);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 132u), s292);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 140u), s300);
  ctx.r5.u64 = 1u;
  ctx.r6.u64 = orig_r5;
  ctx.r7.u64 = orig_r6;
  ctx.r8.u64 = orig_r7;
  ctx.r9.u64 = 2u;
  ctx.r10.u64 = 0u;
  sub_82A49B48(ctx, base);
}

// sub_82B72AD8 (crackdown2_recomp.87.cpp:22770, 65L, 33 callers)
REX_HOOK_RAW(sub_82B72AD8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B72AD8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t mgr = ctx.r5.u32;
  StoreBE32(base + self, 0x82062590u);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), a4);
  const uint32_t id = LoadBE32(base + static_cast<uint32_t>(mgr + 1376u));
  StoreBE32(base + static_cast<uint32_t>(self + 224u), id);
  StoreBE32(base + static_cast<uint32_t>(mgr + 1376u), static_cast<uint32_t>(id + 1u));
  StoreBE32(base + static_cast<uint32_t>(self + 892u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 948u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 952u), mgr);
  StoreBE32(base + static_cast<uint32_t>(self + 956u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 228u), 1u);
  ctx.r3.u64 = self;
  sub_82B71E90(ctx, base);
}

// sub_8264FA50 (crackdown2_recomp.100.cpp:10633, 67L, 33 callers)
REX_HOOK_RAW(sub_8264FA50) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8264FA50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t obj = LoadBE32(base + 0x83800C50u);
  if (LoadBE8(base + static_cast<uint32_t>(obj + 4u)) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  uint32_t now = 0u;
  if (LoadBE8(base + 0x83800FB9u) != 0u) {
    now = LoadBE32(base + 0x8377ADD0u);
  } else {
    sub_82954E48(ctx, base);
    now = ctx.r3.u32;
  }
  const uint32_t elapsed =
      static_cast<uint32_t>(now - LoadBE32(base + static_cast<uint32_t>(obj + 12u)));
  ctx.r3.u64 = (elapsed < 5000u) ? 1u : 0u;
}

// sub_824AA0F0 (crackdown2_recomp.204.cpp:5772, 72L, 33 callers)
REX_HOOK_RAW(sub_824AA0F0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_824AA0F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint8_t new_val = static_cast<uint8_t>(ctx.r4.u32);
  const uint32_t vt = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE8(base + static_cast<uint32_t>(self + 192u));
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 396u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t p124 = LoadBE32(base + static_cast<uint32_t>(self + 124u));
  const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(p124 + 1288u));
  const uint32_t item = LoadBE32(base + static_cast<uint32_t>(sub + 56u));
  if (item != 0u) {
    const uint32_t ivt = LoadBE32(base + item);
    ctx.r3.u64 = item;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(ivt + 28u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + static_cast<uint32_t>(sub + 56u), 0u);
  }
  StoreBE8(base + static_cast<uint32_t>(self + 192u), new_val);
  const uint32_t vt2 = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = new_val;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 392u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82D9FFF0 (crackdown2_recomp.20.cpp:29658, 74L, 33 callers)
REX_HOOK_RAW(sub_82D9FFF0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82D9FFF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t pair = static_cast<uint32_t>(self + 12u);
  StoreBE32(base + self, 0x820BFC14u);
  if ((LoadBE8(base + static_cast<uint32_t>(self + 20u)) & 2u) == 0u) {
    const uint32_t p0 = LoadBE32(base + pair);
    if (p0 != 0u) {
      ctx.r3.u64 = p0;
      sub_82D9FB58(ctx, base);
    }
  }
  StoreBE32(base + pair, 0u);
  if ((LoadBE8(base + static_cast<uint32_t>(pair + 8u)) & 1u) == 0u) {
    const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(pair + 4u));
    if (p1 != 0u) {
      ctx.r3.u64 = p1;
      sub_82D9FB58(ctx, base);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(pair + 4u), 0u);
  StoreBE32(base + self, 0x820C4960u);
}

// sub_82B1DD18 (crackdown2_recomp.15.cpp:21608, 78L, 33 callers)
REX_HOOK_RAW(sub_82B1DD18) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B1DD18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t tbl = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 28u));
  const uint32_t id = LoadBE32(base + static_cast<uint32_t>(tbl + 23200u));
  StoreBE32(base + static_cast<uint32_t>(tbl + 23200u), static_cast<uint32_t>(id + 1u));
  for (uint32_t i = 0u; i < 64u; ++i) {
    const uint32_t slot = static_cast<uint32_t>(i + id) & 0x3Fu;
    const uint32_t off = static_cast<uint32_t>((slot + 4456u) << 2);
    if (LoadBE32(base + static_cast<uint32_t>(tbl + off)) == 0xFFFFFFFFu) {
      StoreBE32(base + static_cast<uint32_t>(tbl + off), id);
      ctx.r3.u64 = slot;
      return;
    }
  }
  ctx.r3.u64 = 0u;
  ctx.r4.u64 = 0x82055000u;
  ctx.r5.u64 = 0x8216DA8Cu;
  ctx.r6.u64 = 0x8205C188u;
  ctx.r7.u64 = 602u;
  sub_82A625A0(ctx, base);
  ctx.r3.u64 = 0u;
}

// sub_82B75560 (crackdown2_recomp.27.cpp:24602, 79L, 33 callers)
REX_HOOK_RAW(sub_82B75560) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B75560(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if (a == 0u || b == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x820668DCu;
    ctx.r6.u64 = 0x82066838u;
    ctx.r7.u64 = 40u;
    sub_82A625A0(ctx, base);
  }
  const uint32_t pa = LoadBE32(base + static_cast<uint32_t>(a + 56u));
  ctx.r3.u64 = pa;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(pa + 4u));
  sub_82B6F7C8(ctx, base);
  StoreBE32(base + ctx.r3.u32, b);
  const uint32_t pb = LoadBE32(base + static_cast<uint32_t>(b + 60u));
  ctx.r3.u64 = pb;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(pb + 4u));
  sub_82B6F7C8(ctx, base);
  StoreBE32(base + ctx.r3.u32, a);
}

// sub_82C3CC90 (crackdown2_recomp.126.cpp:24193, 80L, 33 callers)
REX_HOOK_RAW(sub_82C3CC90) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82C3CC90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t name = ctx.r4.u32;
  if (name == 0u || static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 32u))) <= 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  uint32_t idx = 0u;
  do {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(arr + (idx << 2)));
    const uint32_t ename = LoadBE32(base + static_cast<uint32_t>(elem + 16u));
    if (ename != 0u) {
      ctx.r3.u64 = ename;
      ctx.r4.u64 = name;
      sub_82F1D770(ctx, base);
      if (ctx.r3.s32 == 0) {
        const uint32_t arr2 = LoadBE32(base + static_cast<uint32_t>(self + 24u));
        ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(arr2 + (idx << 2)));
        return;
      }
    }
    ++idx;
  } while (idx < LoadBE32(base + static_cast<uint32_t>(self + 32u)));
  ctx.r3.u64 = 0u;
}

// sub_82DB2168 (crackdown2_recomp.44.cpp:28124, 89L, 33 callers)
REX_HOOK_RAW(sub_82DB2168) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DB2168(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  if (LoadBE8(base + 0x832F4EA8u) == 0u) {
    ctx.r3.u64 = 0x832F4EA0u;
    sub_822C13D0(ctx, base);
    StoreBE8(base + 0x832F4EA8u, 1u);
    int64_t freq = static_cast<int64_t>(LoadBE64(base + 0x832F4EA0u)) / 7812LL;
    if (freq == 0) {
      freq = 1;
    }
    StoreBE64(base + 0x832F4EA0u, static_cast<uint64_t>(freq));
  }
  const uint32_t out = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r3.u64 = out;
  sub_82955390(ctx, base);
  const uint64_t t = LoadBE64(base + out);
  const uint64_t denom = LoadBE64(base + 0x832F4EA0u);
  const uint64_t scaled = t << 7;
  if (denom == 0ULL) {
    ppc_trap(ctx, base, 0);
  }
  const int64_t q =
      (static_cast<int64_t>(scaled) == INT64_MIN && static_cast<int64_t>(denom) == -1LL)
          ? 0
          : (static_cast<int64_t>(scaled) / static_cast<int64_t>(denom));
  const uint64_t rot = (scaled << 1) | (scaled >> 63);
  if ((denom & ~(rot - 1ULL)) == ~0ULL) {
    ppc_trap(ctx, base, 0);
  }
  ctx.r3.u64 = static_cast<uint64_t>(q);
}

// sub_827DE3A8 (crackdown2_recomp.10.cpp:13470, 91L, 33 callers)
REX_HOOK_RAW(sub_827DE3A8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_827DE3A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 1184u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ctx.r3.u64 = a4;
  ctx.r4.u64 = a5;
  ctx.r5.u64 = 3u;
  sub_827DE1D0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 128u);
  ctx.r4.u64 = 0x82151A08u;
  ctx.r5.u64 = a4;
  sub_82659A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), 0xFFFFFFFFu);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), 0xFFFFFFFFu);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 124u), a5);
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  ctx.r5.s64 = -2;
  ctx.r6.s64 = -2;
  ctx.r7.s64 = -1;
  ctx.r8.u64 = 0u;
  ctx.r9.s64 = -1;
  ctx.r10.u64 = 0u;
  sub_82967C18(ctx, base);
}

// sub_82E08190 (crackdown2_recomp.157.cpp:28048, 92L, 33 callers)
REX_HOOK_RAW(sub_82E08190) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82E08190(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t vec = static_cast<uint32_t>(ctx.r3.u32 + 12u);
  uint32_t total = 0u;
  int32_t idx = 0;
  uint32_t off = 0u;
  while (vec != 0u && idx >= 0 &&
         idx < static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 4u)))) {
    const uint32_t arr = LoadBE32(base + vec);
    const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(arr + off));
    uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(elem + 4u));
    if (cnt != 0u) {
      ctx.r3.u64 = elem;
      sub_82E06AD0(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) != 0u) {
        cnt -= 1u;
      }
    }
    total += cnt;
    const int32_t len = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 4u)));
    if (idx >= len) {
      continue;
    }
    ++idx;
    off += 4u;
  }
  ctx.r3.u64 = total;
}

// sub_82DD14D8 (crackdown2_recomp.3.cpp:26869, 107L, 33 callers)
REX_HOOK_RAW(sub_82DD14D8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD14D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (dst == src) {
    return;
  }
  const uint32_t old_p0 = LoadBE32(base + dst);
  if ((LoadBE8(base + static_cast<uint32_t>(dst + 8u)) & 2u) == 0u && old_p0 != 0u &&
      old_p0 != LoadBE32(base + src)) {
    ctx.r3.u64 = old_p0;
    sub_82D9FB58(ctx, base);
  }
  const uint32_t new_p0 = LoadBE32(base + src);
  StoreBE32(base + dst, new_p0);
  if ((LoadBE8(base + static_cast<uint32_t>(dst + 8u)) & 2u) == 0u && new_p0 != 0u &&
      old_p0 != new_p0) {
    const uint32_t p = LoadBE32(base + dst);
    const uint32_t rc_addr = static_cast<uint32_t>(p + 8u);
    StoreBE32(base + rc_addr, static_cast<uint32_t>(LoadBE32(base + rc_addr) + 1u) & 0x8FFFFFFFu);
  }
  const uint32_t new_p1 = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  ctx.r3.u64 = dst;
  if (new_p1 != 0u) {
    ctx.r4.u64 = new_p1;
    ctx.r5.u64 = LoadBE8(base + static_cast<uint32_t>(src + 8u)) & 1u;
  } else {
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
  }
  sub_82DD1278(ctx, base);
}

// sub_8242C6A8 (crackdown2_recomp.17.cpp:5062, 112L, 33 callers)
REX_HOOK_RAW(sub_8242C6A8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8242C6A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 400u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t s80 = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t s112 = static_cast<uint32_t>(frame.sp + 112u);
  const uint32_t s144 = static_cast<uint32_t>(frame.sp + 144u);
  const uint32_t s208 = static_cast<uint32_t>(frame.sp + 208u);
  ctx.r3.u64 = a4;
  ctx.r4.u64 = s208;
  sub_8242D7B8(ctx, base);
  ctx.r3.u64 = s112;
  ctx.r4.u64 = a5;
  sub_823CD588(ctx, base);
  const uint32_t r_a5 = ctx.r3.u32;
  ctx.r3.u64 = s80;
  ctx.r4.u64 = s208;
  sub_823CD588(ctx, base);
  const uint32_t r_s208 = ctx.r3.u32;
  ctx.r3.u64 = s144;
  ctx.r4.u64 = r_s208;
  ctx.r5.u64 = r_a5;
  sub_8242C3E8(ctx, base);
  const uint32_t str_obj = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 15u);
  StoreBE8(base + static_cast<uint32_t>(self + 4u), 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(str_obj + 28u);
  ctx.r5.u64 = 0u;
  ctx.r6.s64 = -1;
  sub_823CD830(ctx, base);
  ctx.r3.u64 = s144;
  sub_82667068(ctx, base);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 104u)) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 84u));
    sub_8264DCF8(ctx, base);
  }
  const uint32_t cap136 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 136u));
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), 15u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 84u), 0u);
  if (cap136 >= 16u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 116u));
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82D9FF08 (crackdown2_recomp.87.cpp:28785, 127L, 33 callers)
REX_HOOK_RAW(sub_82D9FF08) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82D9FF08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  if (cnt <= 1u) {
    const uint32_t next = static_cast<uint32_t>(LoadBE32(base + self) + 16u);
    StoreBE32(base + self, next);
    if (next != 0u) {
      StoreBE8(base + next, 0u);
    }
    return;
  }
  const uint32_t vec = static_cast<uint32_t>(self + 16u);
  const uint32_t arr = LoadBE32(base + vec);
  const uint32_t prev_tail = LoadBE32(base + static_cast<uint32_t>(self + 28u));
  const uint32_t last_blk = LoadBE32(base + static_cast<uint32_t>(arr + (cnt << 2) - 4u));
  StoreBE32(base + static_cast<uint32_t>(last_blk + 512u), prev_tail);
  StoreBE32(base + static_cast<uint32_t>(self + 28u), last_blk);
  ctx.r3.u64 = vec;
  ctx.r4.u64 = vec;
  ctx.r5.u64 = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 20u)) - 1u);
  sub_82DBBA30(ctx, base);
  const uint32_t ncnt = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  const uint32_t narr = LoadBE32(base + vec);
  const uint32_t blk = LoadBE32(base + static_cast<uint32_t>(narr + (ncnt << 2) - 4u));
  const uint32_t blk_end = static_cast<uint32_t>(blk + 512u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), blk_end);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), blk);
  StoreBE32(base + self, static_cast<uint32_t>(blk_end - 16u));
  if (ncnt > 1u) {
    const uint32_t p = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + vec) + ((ncnt - 2u) << 2)));
    StoreBE32(base + static_cast<uint32_t>(self + 12u), static_cast<uint32_t>(p + 496u));
  } else {
    StoreBE32(base + static_cast<uint32_t>(self + 12u), LoadBE32(base + static_cast<uint32_t>(self + 4u)));
  }
}

// sub_82AF2BE0 (crackdown2_recomp.160.cpp:20700, 132L, 33 callers)
REX_HOOK_RAW(sub_82AF2BE0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82AF2BE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t a3 = ctx.r3.u32;
  uint32_t node = LoadBE32(base + ctx.r4.u32);
  const uint32_t mgr = ctx.r5.u32;
  const uint32_t target = ctx.r6.u32;
  uint32_t best = 0u;
  uint32_t best_owner = 0u;
  while (node != 0u) {
    const uint32_t owner = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(node + 12u)) + 28u));
    const uint32_t bmap = LoadBE32(base + static_cast<uint32_t>(mgr + 40u));
    const uint32_t id = LoadBE32(base + static_cast<uint32_t>(owner + 48u)) & 0x7FFFFu;
    const uint32_t word_off = static_cast<uint32_t>(((id >> 5) + 1u) << 2);
    if ((LoadBE32(base + static_cast<uint32_t>(bmap + word_off)) & PpcSlw(1u, id & 0x1Fu)) != 0u) {
      bool take = true;
      if (best_owner != 0u) {
        const uint32_t obmap = LoadBE32(base + static_cast<uint32_t>(owner + 40u));
        const uint32_t oid = LoadBE32(base + static_cast<uint32_t>(best_owner + 48u)) & 0x7FFFFu;
        const uint32_t oword_off = static_cast<uint32_t>(((oid >> 5) + 1u) << 2);
        if ((LoadBE32(base + static_cast<uint32_t>(obmap + oword_off)) & PpcSlw(1u, oid & 0x1Fu)) == 0u) {
          take = false;
        }
      }
      if (take) {
        if (best_owner == owner) {
          if (node == target) {
            best = target;
          } else if (best != target) {
            ctx.r3.u64 = a3;
            ctx.r4.u64 = 4800u;
            sub_82A5BF70(ctx, base);
            break;
          }
        } else {
          best = node;
          best_owner = owner;
        }
      }
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  ctx.r3.u64 = best;
}

// sub_82A70710 (crackdown2_recomp.179.cpp:20742, 142L, 33 callers)
REX_HOOK_RAW(sub_82A70710) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A70710(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176u);
  const uint32_t self = ctx.r3.u32;
  const double target = ctx.f1.f64;
  if ((LoadBE32(base + self) & 0x0E000000u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint64_t f31_bits = ctx.f31.u64;
  const uint32_t bits_addr = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t vals_addr = static_cast<uint32_t>(frame.sp + 96u);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  ctx.r4.u64 = vals_addr;
  ctx.r5.u64 = bits_addr;
  sub_82B35F30(ctx, base);
  const uint32_t mask = ctx.r3.u32;
  uint32_t w = LoadBE32(base + self);
  const uint32_t count = (w >> 25) & 7u;
  for (uint32_t i = 0u; i < count; ++i) {
    const uint32_t slot = (((w >> 5) & 0xFFu) >> (i * 2u)) & 3u;
    if ((mask & PpcSlw(1u, slot)) == 0u) {
      ctx.f31.u64 = f31_bits;
      ctx.r3.u64 = 0u;
      return;
    }
    const uint32_t bits_word = LoadBE32(base + bits_addr);
    const uint32_t attr = (bits_word >> (slot * 2u)) & 3u;
    const uint64_t val_bits = LoadBE64(base + static_cast<uint32_t>(vals_addr + (slot << 3)));
    ctx.r4.u64 = attr;
    ctx.r5.u64 = w & 0x1Fu;
    ctx.f1.u64 = val_bits;
    sub_82B2FFB8(ctx, base);
    if (ctx.f1.f64 != target) {
      ctx.f31.u64 = f31_bits;
      ctx.r3.u64 = 0u;
      return;
    }
    w = LoadBE32(base + self);
  }
  ctx.f31.u64 = f31_bits;
  ctx.r3.u64 = 1u;
}

// sub_82F08A48 (crackdown2_recomp.123.cpp:32618, 163L, 33 callers)
REX_HOOK_RAW(sub_82F08A48) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F08A48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t sz = ctx.r3.u32;
  uint32_t ptr = 0u;
  const uint32_t pool = LoadBE32(base + 0x837347B0u);
  bool oom = false;
  if (pool != 0u) {
    const uint32_t cur = LoadBE32(base + 0x837347B8u);
    const uint32_t end = LoadBE32(base + 0x837347B4u);
    if (static_cast<int32_t>(sz) > static_cast<int32_t>(end - cur)) {
      oom = true;
    } else {
      ptr = static_cast<uint32_t>(cur + pool);
      StoreBE32(base + 0x837347B8u, static_cast<uint32_t>(cur + sz));
    }
  } else {
    const uint32_t cb = LoadBE32(base + 0x837347BCu);
    ctx.r3.u64 = sz;
    if (cb != 0u) {
      ctx.ctr.u64 = cb;
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    } else {
      sub_82F1D0C8(ctx, base);
    }
    ptr = ctx.r3.u32;
    oom = (ptr == 0u);
  }
  if (oom) {
    const uint32_t begin = LoadBE32(base + 0x837347D4u);
    const uint32_t end = LoadBE32(base + 0x837347D8u);
    const int32_t count = static_cast<int32_t>(end - begin) >> 2;
    if (static_cast<uint32_t>(count) <= 1u) {
      ppc_trap(ctx, base, 22);
    }
    const int32_t mode = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(begin + 4u)));
    if (mode == 1) {
      sub_82F38D40(ctx, base);
    } else if (mode == 2 || mode == 3) {
      if (mode == 3) {
        const uint32_t msg_slot = static_cast<uint32_t>(frame.sp + 80u);
        StoreBE32(base + msg_slot, 0x820D5CACu);
        ctx.r3.u64 = msg_slot;
        ctx.r4.u64 = 0x8216F554u;
        sub_82F24D50(ctx, base);
      }
      ctx.r3.u64 = 0x820D5BD0u;
      ctx.r4.u64 = 0x820D5C34u;
      ctx.r5.u64 = 119u;
      ctx.r6.u64 = 0x820D5C60u;
      sub_82F13BB8(ctx, base);
    }
  }
  ctx.r3.u64 = ptr;
}

// sub_82F01460 (crackdown2_recomp.93.cpp:30155, 23L, 32 callers)
REX_HOOK_RAW(sub_82F01460) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F01460(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t v = LoadBE32(base + ctx.r4.u32);
  StoreBE32(base + self, v);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0xFFFFFFFFu);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), ctx.r5.u32);
  StoreBE32(base + static_cast<uint32_t>(self + 16u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
}

// sub_82E034A8 (crackdown2_recomp.151.cpp:29254, 35L, 32 callers)
REX_HOOK_RAW(sub_82E034A8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82E034A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  sub_82D988C0(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
}

// sub_82955E10 (crackdown2_recomp.221.cpp:17702, 38L, 32 callers)
REX_HOOK_RAW(sub_82955E10) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82955E10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  __imp__NtClearEvent(ctx, base);
  if (ctx.r3.s32 < 0) {
    sub_829589D8(ctx, base);
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = 1u;
}

// sub_8282E010 (crackdown2_recomp.38.cpp:14797, 44L, 32 callers)
REX_HOOK_RAW(sub_8282E010) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8282E010(ctx, base);
    return;
  }
  const uint32_t guard = LoadBE32(base + 0x83A36304u);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + 0x83A36304u, guard | 1u);
    StoreBE32(base + 0x83A362F8u, 7u);
    StoreBE32(base + 0x83A362FCu, 0u);
    StoreBE32(base + 0x83A36300u, 0u);
  }
  ctx.r3.u64 = 0x83A362F8u;
}

// sub_82CD5B48 (crackdown2_recomp.136.cpp:26546, 44L, 32 callers)
REX_HOOK_RAW(sub_82CD5B48) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82CD5B48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t pkt = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE16(base + static_cast<uint32_t>(pkt + 2u), 4u);
  StoreBE32(base + static_cast<uint32_t>(pkt + 4u), ctx.r5.u32);
  StoreBE32(base + static_cast<uint32_t>(pkt + 8u), ctx.r3.u32);
  StoreBE32(base + static_cast<uint32_t>(pkt + 12u), ctx.r4.u32);
  sub_82CFDA48(ctx, base);
  const uint32_t tag = ctx.r3.u32 & 0xFFFFu;
  ctx.r3.u64 = LoadBE32(base + 0x832E12A0u);
  ctx.r4.u64 = pkt;
  ctx.r5.u64 = tag;
  sub_82CFDB40(ctx, base);
}

// ===== Wave 17 Part 3 (38 hooks, callers 32..30) =====

// sub_824863D0 (crackdown2_recomp.26.cpp:6423, 55L, 32 callers)
REX_HOOK_RAW(sub_824863D0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_824863D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t id = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + 0x83801614u);
  ctx.r4.u64 = id;
  sub_822CA300(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  const uint32_t sub = obj ? LoadBE32(base + static_cast<uint32_t>(obj + 588u)) : 0u;
  if (sub != 0u) {
    const uint32_t vt = LoadBE32(base + sub);
    ctx.r3.u64 = sub;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 216u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_82AA58D8 (crackdown2_recomp.197.cpp:21588, 55L, 32 callers)
REX_HOOK_RAW(sub_82AA58D8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82AA58D8(ctx, base);
    return;
  }
  const uint32_t val = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  uint32_t st = val & 3u;
  if (flags & 1u) {
    st = (val & 1u) | 2u;
  }
  if ((flags & 2u) && st != 3u) {
    st = 2u;
  }
  if ((flags & 4u) && st != 3u) {
    st = (st & 1u) ? 2u : ((st >> 1) & 1u);
  }
  ctx.r3.u64 = (val & 0xFFFFFFFCu) | st;
}

// sub_826092F8 (crackdown2_recomp.50.cpp:11141, 57L, 32 callers)
REX_HOOK_RAW(sub_826092F8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_826092F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t a3 = ctx.r3.u32;
  const uint64_t a4 = ctx.r4.u64;
  ctx.r3.u64 = 16u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE32(base + static_cast<uint32_t>(obj + 4u), a3);
    StoreBE64(base + static_cast<uint32_t>(obj + 8u), a4);
    StoreBE32(base + obj, 0x8211F30Cu);
  }
}

// sub_8221E8E0 (crackdown2_recomp.221.cpp:389, 60L, 32 callers)
REX_HOOK_RAW(sub_8221E8E0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8221E8E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  if (LoadBE8(base + self) == 7u && key != 0u &&
      LoadBE32(base + static_cast<uint32_t>(self + 4u)) != 0u) {
    ctx.r3.u64 = key;
    sub_82DC05A8(ctx, base);
    const uint32_t h = ctx.r3.u32;
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    ctx.r4.u64 = h;
    sub_82DB6A60(ctx, base);
    return;
  }
  ctx.r3.u64 = 0u;
}

// sub_828276D0 (crackdown2_recomp.42.cpp:15163, 61L, 32 callers)
REX_HOOK_RAW(sub_828276D0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_828276D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t guard = LoadBE32(base + 0x83A3ED50u);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + 0x83A3ED50u, guard | 1u);
    sub_82826880(ctx, base);
    ctx.r3.u64 = 0x830435B8u;
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.u64 = 0x83A3B4C0u;
}

// sub_829138E8 (crackdown2_recomp.108.cpp:16947, 65L, 32 callers)
REX_HOOK_RAW(sub_829138E8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829138E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  if (LoadBE8(base + 0x83A06524u) == 0u) {
    StoreBE8(base + 0x83A06524u, 1u);
    ctx.r3.u64 = 0x8216C280u;
    sub_82647EC0(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      StoreBE8(base + 0x8380199Fu, 1u);
      ctx.r3.u64 = 1u;
      return;
    }
  }
  ctx.r3.u64 = LoadBE8(base + 0x8380199Fu);
}

// sub_82BE0128 (crackdown2_recomp.70.cpp:23146, 66L, 32 callers)
REX_HOOK_RAW(sub_82BE0128) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82BE0128(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  int32_t i = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 4u))) - 1;
  while (i >= 0) {
    const uint32_t arr = LoadBE32(base + vec);
    if (LoadBE32(base + static_cast<uint32_t>(arr + (static_cast<uint32_t>(i) << 2))) == 0u) {
      int32_t new_len =
          static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 4u))) - 1;
      StoreBE32(base + static_cast<uint32_t>(vec + 4u), static_cast<uint32_t>(new_len));
      int32_t j = i;
      while (j < new_len) {
        const uint32_t a = LoadBE32(base + vec);
        const uint32_t slot = static_cast<uint32_t>(a + (static_cast<uint32_t>(j) << 2));
        StoreBE32(base + slot, LoadBE32(base + static_cast<uint32_t>(slot + 4u)));
        ++j;
        new_len = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 4u)));
      }
    }
    --i;
  }
}

// sub_82CE0D88 (crackdown2_recomp.166.cpp:25432, 66L, 32 callers)
REX_HOOK_RAW(sub_82CE0D88) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82CE0D88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t cs = static_cast<uint32_t>(self + 136u);
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
  ctx.r4.u64 = key;
  sub_82CE0DF0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) {
    const uint32_t rc = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u)) - 1u);
    StoreBE32(base + static_cast<uint32_t>(node + 4u), rc);
    ctx.r3.u64 = self;
    ctx.r4.u64 = key;
    ctx.r5.u64 = node;
    sub_82CE06D8(ctx, base);
    return;
  }
  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
}

// sub_828244F0 (crackdown2_recomp.64.cpp:15766, 76L, 32 callers)
REX_HOOK_RAW(sub_828244F0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_828244F0(ctx, base);
    return;
  }
  const uint32_t id = ctx.r3.u32 & 0xFFu;
  if (id == 255u) {
    ctx.r3.u64 = 0u;
    return;
  }
  if (LoadBE8(base + 0x8392B960u) != 0u) {
    const uint32_t p = LoadBE32(base + 0x8392B958u);
    uint32_t cur = 0u;
    if (p != 0u) {
      const uint8_t v = LoadBE8(base + static_cast<uint32_t>(p + 42u));
      if (v != 255u) {
        cur = v;
      }
    }
    if (id == cur) {
      ctx.r3.u64 = 1u;
      return;
    }
  }
  const uint32_t entry = static_cast<uint32_t>((id << 8) + 0x8392A838u);
  ctx.r3.u64 = (entry != 0u && LoadBE8(base + static_cast<uint32_t>(entry + 44u)) != 0u) ? 1u : 0u;
}

// sub_828F0C38 (crackdown2_recomp.117.cpp:17200, 102L, 32 callers)
REX_HOOK_RAW(sub_828F0C38) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_828F0C38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 11u);
  StoreBE32(base + self, 0x82169808u);
  sub_823C63B0(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 276u), 0x8200276Cu);
  const uint32_t p308 = LoadBE32(base + static_cast<uint32_t>(self + 308u));
  if (p308 != 0u) {
    ctx.r3.u64 = p308;
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 308u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 312u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 316u), 0u);
  ctx.r3.u64 = static_cast<uint32_t>(self + 76u);
  sub_828D1D78(ctx, base);
  const uint32_t p64 = LoadBE32(base + static_cast<uint32_t>(self + 64u));
  if (p64 != 0u) {
    ctx.r3.u64 = p64;
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 64u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 68u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 72u), 0u);
  const uint32_t p48 = LoadBE32(base + static_cast<uint32_t>(self + 48u));
  if (p48 != 0u) {
    ctx.r3.u64 = p48;
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 48u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 52u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 56u), 0u);
}

// sub_82AA0BF8 (crackdown2_recomp.150.cpp:19647, 121L, 32 callers)
REX_HOOK_RAW(sub_82AA0BF8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82AA0BF8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  uint32_t acc = 0u;
  while (node != 0u) {
    const uint32_t hdr = LoadBE32(base + node);
    if ((hdr & 0x40000000u) != 0u || (hdr & 0x0E000000u) != 0u) {
      const uint32_t cnt = (hdr >> 25) & 7u;
      const uint32_t field = (hdr >> 5) & 0xFFu;
      uint32_t local = 0u;
      for (uint32_t i = 0u; i < cnt; ++i) {
        const uint32_t slot = (field >> (i * 2u)) & 3u;
        local |= 1u << slot;
      }
      acc |= local;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  }
  const uint32_t m =
      (acc == 0u) ? 0u : (PpcSlw(1u, static_cast<uint32_t>(32 - __builtin_clz(acc))) - 1u);
  uint64_t tbl = 0x00008DA691691448ULL;
  tbl = PpcSrd(tbl, m);
  tbl = PpcSrd(tbl, m);
  tbl = PpcSrd(tbl, m);
  const uint32_t r11 = (m & ~0xE000u) | ((static_cast<uint32_t>(tbl) << 13) & 0xE000u);
  uint32_t w8 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  w8 = (w8 & ~0x1Eu) | ((r11 << 1) & 0x1Eu);
  w8 = (w8 & ~0x1C000u) | ((r11 << 1) & 0x1C000u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), w8);
}

// sub_82826188 (crackdown2_recomp.251.cpp:15514, 128L, 32 callers)
REX_HOOK_RAW(sub_82826188) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82826188(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  if (LoadBE8(base + static_cast<uint32_t>(self + 1916u)) == 0u) {
    return;
  }
  const uint32_t lock_obj = static_cast<uint32_t>(self + 8200u);
  const uint32_t lvt = LoadBE32(base + lock_obj);
  ctx.r3.u64 = lock_obj;
  ctx.ctr.u64 = LoadBE32(base + lvt);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t vec = static_cast<uint32_t>(self + 8184u);
  const uint32_t begin = LoadBE32(base + static_cast<uint32_t>(self + 8188u));
  const uint32_t cap = (begin == 0u)
                           ? 0u
                           : static_cast<uint32_t>(
                                 static_cast<int32_t>(
                                     LoadBE32(base + static_cast<uint32_t>(vec + 12u)) - begin) /
                                 28);
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(vec + 8u));
  const uint32_t used = static_cast<uint32_t>(static_cast<int32_t>(cur - begin) / 28);
  if (used < cap) {
    if (cur != 0u) {
      StoreBE32(base + static_cast<uint32_t>(cur + 20u), 0u);
      StoreBE32(base + static_cast<uint32_t>(cur + 24u), 15u);
      StoreBE8(base + static_cast<uint32_t>(cur + 4u), 0u);
      ctx.r3.u64 = cur;
      ctx.r4.u64 = arg4;
      ctx.r5.u64 = 0u;
      ctx.r6.s64 = -1;
      sub_823CD830(ctx, base);
    }
    StoreBE32(base + static_cast<uint32_t>(vec + 8u), static_cast<uint32_t>(cur + 28u));
  } else {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = cur;
    ctx.r5.u64 = arg4;
    sub_82829040(ctx, base);
  }
  const uint32_t lvt2 = LoadBE32(base + lock_obj);
  ctx.r3.u64 = lock_obj;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(lvt2 + 12u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82402618 (crackdown2_recomp.247.cpp:4848, 135L, 32 callers)
REX_HOOK_RAW(sub_82402618) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82402618(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 288u);
  const uint32_t p3 = ctx.r3.u32;
  const uint32_t p4 = ctx.r4.u32;
  const uint32_t b0 = static_cast<uint32_t>(frame.sp + 176u);
  const uint32_t b1 = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE32(base + b0, 0x820FCCD8u);
  StoreBE32(base + static_cast<uint32_t>(b0 + 4u), LoadBE32(base + p3));
  StoreBE32(base + static_cast<uint32_t>(b0 + 8u), LoadBE32(base + static_cast<uint32_t>(p3 + 4u)));
  StoreBE32(base + static_cast<uint32_t>(b0 + 12u), LoadBE32(base + static_cast<uint32_t>(p3 + 8u)));
  std::memset(base + static_cast<uint32_t>(b0 + 16u), 0, 64);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 264u), 0u);
  StoreBE32(base + b1, 0x820FCCD8u);
  StoreBE32(base + static_cast<uint32_t>(b1 + 4u), LoadBE32(base + p4));
  StoreBE32(base + static_cast<uint32_t>(b1 + 8u), LoadBE32(base + static_cast<uint32_t>(p4 + 4u)));
  StoreBE32(base + static_cast<uint32_t>(b1 + 12u), LoadBE32(base + static_cast<uint32_t>(p4 + 8u)));
  std::memset(base + static_cast<uint32_t>(b1 + 16u), 0, 64);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 168u), 0u);
  const uint32_t cb = LoadBE32(base + 0x83084ADCu);
  if (cb == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = b0;
  ctx.r4.u64 = b1;
  ctx.ctr.u64 = cb;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_829B1C68 (crackdown2_recomp.165.cpp:17586, 18L, 31 callers)
REX_HOOK_RAW(sub_829B1C68) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829B1C68(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    return;
  }
  const uint32_t vt = LoadBE32(base + obj);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 4u));
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82A8E170 (crackdown2_recomp.229.cpp:20066, 31L, 31 callers)
REX_HOOK_RAW(sub_82A8E170) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A8E170(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t w16 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  uint32_t res = w16 & 0xFFFFu;
  if ((w16 & 0x70000u) != 0u) {
    const uint32_t f = (LoadBE32(base + static_cast<uint32_t>(self + 8u)) >> 1) & 0xFu;
    const uint32_t lsb = f & (0u - f);
    const uint32_t lz = (lsb == 0u) ? 32u : static_cast<uint32_t>(__builtin_clz(lsb));
    res = static_cast<uint32_t>(res - lz + 31u);
  }
  ctx.r3.u64 = res;
}

// sub_827540A8 (crackdown2_recomp.236.cpp:12941, 43L, 31 callers)
REX_HOOK_RAW(sub_827540A8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_827540A8(ctx, base);
    return;
  }
  const int8_t v = static_cast<int8_t>(
      LoadBE8(base + static_cast<uint32_t>(ctx.r3.u32 + ctx.r4.u32 + 8u)));
  ctx.r3.u64 = (v > 5) ? 5u : ((v < 1) ? 1u : static_cast<uint8_t>(v));
}

// sub_829E3CC0 (crackdown2_recomp.160.cpp:18588, 47L, 31 callers)
REX_HOOK_RAW(sub_829E3CC0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829E3CC0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t out = ctx.r5.u32;
  const uint32_t count = LoadBE32(base + self) & 0xFFFFFu;
  const uint32_t limit = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t prod = static_cast<uint32_t>(static_cast<int32_t>(count) * static_cast<int32_t>(idx));
  if (static_cast<uint32_t>(prod + count) > limit) {
    if (out != 0u) {
      StoreBE32(base + out, 0u);
    }
    ctx.r3.u64 = 0u;
    return;
  }
  if (out != 0u) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    StoreBE32(base + out, static_cast<uint32_t>(arr + (prod << 2)));
  }
  ctx.r3.u64 = count;
}

// sub_82AFC758 (crackdown2_recomp.6.cpp:20798, 55L, 31 callers)
REX_HOOK_RAW(sub_82AFC758) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82AFC758(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t list = ctx.r3.u32;
  const uint32_t count = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  for (uint32_t i = 0u; i < count; ++i) {
    ctx.r3.u64 = list;
    sub_82AF84D0(ctx, base);
    const uint32_t node = ctx.r3.u32;
    StoreBE32(base + node, val);
    const uint32_t f4 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(node + 4u),
              (f4 & 0x10000u) | ((i << 2) & 0xFFFCu) | 1u);
  }
}

// sub_82441DA8 (crackdown2_recomp.134.cpp:5431, 57L, 31 callers)
REX_HOOK_RAW(sub_82441DA8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82441DA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t a3 = ctx.r3.u32;
  const uint64_t a4 = ctx.r4.u64;
  ctx.r3.u64 = 16u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE32(base + static_cast<uint32_t>(obj + 4u), a3);
    StoreBE64(base + static_cast<uint32_t>(obj + 8u), a4);
    StoreBE32(base + obj, 0x82102264u);
  }
}

// sub_823E2E78 (crackdown2_recomp.165.cpp:3581, 72L, 31 callers)
REX_HOOK_RAW(sub_823E2E78) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_823E2E78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t preserve = ctx.r4.u32 & 0xFFu;
  const uint32_t new_len = ctx.r5.u32;
  if (preserve != 0u && LoadBE32(base + static_cast<uint32_t>(self + 24u)) >= 8u) {
    const uint32_t old_buf = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    if (new_len != 0u) {
      ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
      ctx.r4.u64 = 16u;
      ctx.r5.u64 = old_buf;
      ctx.r6.u64 = new_len << 1;
      sub_82F17BE0(ctx, base);
    }
    ctx.r3.u64 = old_buf;
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 20u), new_len);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 7u);
  StoreBE16(base + static_cast<uint32_t>(self + 4u + (new_len << 1)), 0u);
}

// sub_827FBF30 (crackdown2_recomp.216.cpp:14822, 86L, 31 callers)
REX_HOOK_RAW(sub_827FBF30) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_827FBF30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t s80 = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t s96 = static_cast<uint32_t>(frame.sp + 96u);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = s96;
  sub_824388E8(ctx, base);
  ctx.r3.u64 = s80;
  ctx.r4.u64 = 0x838FF75Cu;
  ctx.r5.u64 = s96;
  sub_827FFB40(ctx, base);
  const uint32_t iter = LoadBE32(base + ctx.r3.u32);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 120u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 100u));
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 120u), 7u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
  if (iter == LoadBE32(base + 0x838FF760u)) {
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = LoadBE8(base + static_cast<uint32_t>(iter + 40u));
}

// sub_82A83208 (crackdown2_recomp.91.cpp:21273, 86L, 31 callers)
REX_HOOK_RAW(sub_82A83208) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A83208(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t owner = ctx.r5.u32;
  const uint32_t alloc = ctx.r6.u32;
  sub_82A82BB8(ctx, base);
  const uint32_t found = ctx.r3.u32;
  if (found != 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(found + 12u)) == owner) {
      return;
    }
    const uint32_t hdr = LoadBE32(base + (mgr & 0xFFFFF000u));
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(hdr + 148u));
    ctx.r4.u64 = 4800u;
    sub_82A5BF70(ctx, base);
  }
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = 20u;
  ctx.r5.u64 = 26u;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(node + 12u), owner);
  const uint32_t w = LoadBE32(base + node);
  StoreBE32(base + node,
            (w & 0xFE001FFFu) | ((static_cast<uint32_t>(idx + 1u) << 13) & 0x01FFE000u));
  StoreBE32(base + static_cast<uint32_t>(node + 8u),
            LoadBE32(base + static_cast<uint32_t>(owner + 4u)));
  StoreBE32(base + static_cast<uint32_t>(owner + 4u), node);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = node;
  sub_82A82A68(ctx, base);
}

// sub_82887A70 (crackdown2_recomp.254.cpp:14778, 87L, 31 callers)
REX_HOOK_RAW(sub_82887A70) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82887A70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t self = ctx.r3.u32;
  const double a1 = ctx.f1.f64;
  const double a2 = ctx.f2.f64;
  const uint32_t vt = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 40u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const double y = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u)));
  const double k = static_cast<double>(LoadBEF32(base + 0x820EAA48u));
  const float out8 = static_cast<float>(-std::fma(y, k, -a2));
  const uint32_t vt2 = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 40u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const double x = static_cast<double>(LoadBEF32(base + ctx.r3.u32));
  const float out4 = static_cast<float>(-std::fma(x, k, -a1));
  StoreBEF32(base + static_cast<uint32_t>(self + 8u), out8);
  StoreBEF32(base + static_cast<uint32_t>(self + 4u), out4);
}

// sub_82840570 (crackdown2_recomp.112.cpp:13909, 90L, 31 callers)
REX_HOOK_RAW(sub_82840570) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82840570(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + static_cast<uint32_t>(self + 20u)) != 0u) {
    const uint32_t p16 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + p16) + 8u));
    if (obj != 0u) {
      const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 588u)) + 8u));
      ctx.r3.u64 = sub;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + sub) + 56u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if (ctx.r3.s32 == 0) {
        ctx.r3.u64 = obj;
        return;
      }
      const uint32_t sub2 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 588u)) + 8u));
      ctx.r3.u64 = sub2;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + sub2) + 56u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if (ctx.r3.s32 == 9) {
        ctx.r3.u64 = obj;
        return;
      }
    }
  }
  ctx.r3.u64 = 0u;
}

// sub_82DB6628 (crackdown2_recomp.124.cpp:25515, 90L, 31 callers)
REX_HOOK_RAW(sub_82DB6628) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DB6628(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  const uint32_t parent = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  if (parent != 0u) {
    ctx.r3.u64 = parent;
    ctx.r4.u64 = out;
    sub_82DB6628(ctx, base);
    ctx.r3.u64 = out;
    ctx.r4.u64 = static_cast<uint32_t>(self + 68u);
    sub_82DACED8(ctx, base);
    return;
  }
  for (uint32_t off = 0u; off < 24u; off += 4u) {
    StoreBE32(base + static_cast<uint32_t>(out + off),
              LoadBE32(base + static_cast<uint32_t>(self + 68u + off)));
  }
}

// sub_8266D148 (crackdown2_recomp.26.cpp:10258, 112L, 31 callers)
REX_HOOK_RAW(sub_8266D148) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8266D148(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t item = ctx.r3.u32;
  StoreBE32(base + 0x83800D64u, item);
  if (item == 0u) {
    return;
  }
  const uint32_t cur_slot = LoadBE32(base + 0x83800D50u);
  const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(cur_slot + 4u));
  if (static_cast<int32_t>(idx) != -1) {
    const uint32_t mgr = LoadBE32(base + 0x83800D58u);
    const uint32_t dst_base = LoadBE32(base + static_cast<uint32_t>(mgr + 152u));
    ctx.r3.u64 = mgr;
    ctx.r4.u64 = idx;
    ctx.r5.u64 = item;
    sub_82926938(ctx, base);
    uint32_t reloc = ctx.r3.u32;
    const uint32_t w24 = LoadBE32(base + static_cast<uint32_t>(item + 24u));
    const uint32_t base_off =
        ((((w24 >> 20) & 0xFFFu) + 512u) & 0x1000u) + (w24 & 0x1FFFFFFFu);
    const uint32_t base_off_1 = base_off | 1u;
    while (reloc != 0u) {
      const uint32_t hdr = LoadBE32(base + reloc);
      const uint32_t addend = LoadBE32(base + static_cast<uint32_t>(reloc + 4u));
      const uint32_t dst_off = ((hdr >> 6) & 0xFFFFFu) << 2;
      const uint32_t val =
          static_cast<uint32_t>(addend + ((hdr & 0x3Fu) >= 1u ? base_off : base_off_1));
      StoreBE32(base + static_cast<uint32_t>(dst_base + dst_off), val);
      if ((hdr & 0x40000000u) == 0u) {
        break;
      }
      reloc = static_cast<uint32_t>(reloc + 8u);
    }
  }
  StoreBE32(base + 0x83800D50u, static_cast<uint32_t>(cur_slot + 8u));
}

// sub_8264A0A8 (crackdown2_recomp.66.cpp:10182, 125L, 31 callers)
REX_HOOK_RAW(sub_8264A0A8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8264A0A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 208u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t str_arg = ctx.r4.u32;
  const uint32_t sub = static_cast<uint32_t>(self + 88u);
  const uint32_t s80 = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t s96 = static_cast<uint32_t>(frame.sp + 96u);
  const uint32_t s128 = static_cast<uint32_t>(frame.sp + 128u);
  StoreBE8(base + static_cast<uint32_t>(self + 72u), 0u);
  ctx.r3.u64 = s80;
  ctx.r4.u64 = sub;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(self + 92u));
  ctx.r6.u64 = LoadBE32(base + static_cast<uint32_t>(self + 96u));
  sub_82649860(ctx, base);
  ctx.r3.u64 = s128;
  ctx.r4.u64 = str_arg;
  sub_82438348(ctx, base);
  ctx.r3.u64 = sub;
  ctx.r4.u64 = s128;
  sub_82648398(ctx, base);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 152u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 132u));
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 148u), 0u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 132u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 152u), 7u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 120u), 7u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 0u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
  ctx.r3.u64 = s96;
  ctx.r4.u64 = 0u;
  ctx.r5.s64 = -1;
  sub_824387E8(ctx, base);
  ctx.r3.u64 = sub;
  ctx.r4.u64 = s96;
  sub_82648398(ctx, base);
  ctx.r3.u64 = self;
  sub_82648C30(ctx, base);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 120u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 100u));
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 120u), 7u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 116u), 0u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
  ctx.r3.u64 = self;
  sub_8264A210(ctx, base);
  ctx.r3.u64 = 1u;
}

// sub_82F050B0 (crackdown2_recomp.198.cpp:28847, 174L, 31 callers)
REX_HOOK_RAW(sub_82F050B0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F050B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t key_ptr = ctx.r3.u32;
  const uint32_t out4 = ctx.r4.u32;
  const uint32_t out5 = ctx.r5.u32;
  const uint32_t out6 = ctx.r6.u32;
  const uint32_t key_hash = LoadBE32(base + static_cast<uint32_t>(key_ptr + 12u));
  const uint32_t mask = LoadBE32(base + static_cast<uint32_t>(0x83414700u + 0x00320024u));
  const uint32_t bucket = mask & key_hash;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(0x83694728u + bucket * 20u));
  while (node != 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 8u)) == key_hash &&
        LoadBE32(base + static_cast<uint32_t>(node + 16u)) == LoadBE32(base + key_ptr) &&
        LoadBE32(base + static_cast<uint32_t>(node + 20u)) ==
            LoadBE32(base + static_cast<uint32_t>(key_ptr + 4u)) &&
        LoadBE32(base + static_cast<uint32_t>(node + 24u)) ==
            LoadBE32(base + static_cast<uint32_t>(key_ptr + 8u)) &&
        LoadBE32(base + static_cast<uint32_t>(node + 28u)) == key_hash) {
      break;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  if (node == 0u || static_cast<uint32_t>(node + 32u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t slot = static_cast<uint32_t>(node + 32u);
  if (out4 != 0u) {
    const uint32_t obj = LoadBE32(base + slot);
    StoreBE32(base + out4, LoadBE32(base + static_cast<uint32_t>(obj + 32u)));
  }
  if (out6 != 0u) {
    const uint32_t obj = LoadBE32(base + slot);
    StoreBE32(base + out6, LoadBE32(base + static_cast<uint32_t>(obj + 28u)));
  }
  if (out5 != 0u) {
    const uint32_t obj = LoadBE32(base + slot);
    StoreBE32(base + out5, LoadBE32(base + static_cast<uint32_t>(obj + 40u)));
  }
  const uint32_t obj = LoadBE32(base + slot);
  const uint32_t vt = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 36u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82655A60 (crackdown2_recomp.96.cpp:8725, 176L, 31 callers)
REX_HOOK_RAW(sub_82655A60) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82655A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t s80 = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t s88 = static_cast<uint32_t>(frame.sp + 88u);
  const uint32_t s96 = static_cast<uint32_t>(frame.sp + 96u);
  ctx.r3.u64 = s88;
  ctx.r4.u64 = self;
  sub_82642780(ctx, base);
  uint32_t dirty = 0u;
  if (LoadBE8(base + static_cast<uint32_t>(frame.sp + 92u)) != 0u) {
    const uint32_t vt = LoadBE32(base + self);
    const uint32_t base_off = LoadBE32(base + static_cast<uint32_t>(vt + 4u));
    const uint32_t sub = static_cast<uint32_t>(self + base_off);
    ctx.r3.u64 = s80;
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(sub + 36u));
    sub_823E4DC0(ctx, base);
    ctx.r3.u64 = s80;
    sub_82437AA8(ctx, base);
    const uint32_t res_obj = ctx.r3.u32;
    const uint32_t handle = LoadBE32(base + s80);
    if (handle != 0u) {
      ctx.r3.u64 = handle;
      sub_823E5490(ctx, base);
      const uint32_t iface = ctx.r3.u32;
      if (iface != 0u) {
        const uint32_t ivt = LoadBE32(base + iface);
        ctx.r3.u64 = iface;
        ctx.r4.u64 = 1u;
        ctx.ctr.u64 = LoadBE32(base + ivt);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
    }
    const uint32_t vt2 = LoadBE32(base + self);
    const uint32_t off2 = LoadBE32(base + static_cast<uint32_t>(vt2 + 4u));
    const uint32_t sub2 = static_cast<uint32_t>(self + off2);
    StoreBE8(base + s80, 0u);
    StoreBE32(base + static_cast<uint32_t>(s80 + 4u),
              LoadBE32(base + static_cast<uint32_t>(sub2 + 40u)));
    const uint32_t rvt = LoadBE32(base + res_obj);
    ctx.r3.u64 = s96;
    ctx.r4.u64 = res_obj;
    ctx.r5.u64 = LoadBE64(base + s80);
    ctx.r6.u64 = sub2;
    ctx.r7.u64 = LoadBE8(base + static_cast<uint32_t>(sub2 + 48u));
    ctx.r8.u64 = arg4;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(rvt + 24u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (LoadBE8(base + s96) != 0u) {
      dirty = 4u;
    }
  }
  const uint32_t vt3 = LoadBE32(base + self);
  const uint32_t sub3 = static_cast<uint32_t>(self + LoadBE32(base + static_cast<uint32_t>(vt3 + 4u)));
  if (dirty != 0u) {
    uint32_t f = dirty | LoadBE32(base + static_cast<uint32_t>(sub3 + 8u));
    if (LoadBE32(base + static_cast<uint32_t>(sub3 + 40u)) == 0u) {
      f |= 4u;
    }
    f &= 0x17u;
    StoreBE32(base + static_cast<uint32_t>(sub3 + 8u), f);
    if ((LoadBE32(base + static_cast<uint32_t>(sub3 + 12u)) & f) != 0u) {
      ctx.r3.u64 = sub3;
      sub_823E5720(ctx, base);
    }
  }
  ctx.r3.u64 = s88;
  sub_82437DC8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82956720 (crackdown2_recomp.117.cpp:18371, 7L, 30 callers)
REX_HOOK_RAW(sub_82956720) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82956720(ctx, base);
    return;
  }
  ctx.r6.s64 = 0;
  REX_MUSTTAIL return sub_82956690(ctx, base);
}

// sub_829A7C78 (crackdown2_recomp.18.cpp:18842, 13L, 30 callers)
REX_HOOK_RAW(sub_829A7C78) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829A7C78(ctx, base);
    return;
  }
  const uint32_t cb = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 1348u));
  if (cb == 0u) {
    return;
  }
  ctx.ctr.u64 = cb;
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82BD22E0 (crackdown2_recomp.26.cpp:23156, 17L, 30 callers)
REX_HOOK_RAW(sub_82BD22E0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82BD22E0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE16(base + static_cast<uint32_t>(self + 4u)) == 0u) {
    return;
  }
  const uint32_t rc_addr = static_cast<uint32_t>(self + 6u);
  StoreBE16(base + rc_addr, static_cast<uint16_t>(LoadBE16(base + rc_addr) + 1u));
}

// sub_82F16410 (crackdown2_recomp.217.cpp:32117, 19L, 30 callers)
REX_HOOK_RAW(sub_82F16410) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F16410(ctx, base);
    return;
  }
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + ctx.r3.u32));
  if (idx >= 4) {
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(0x83734938u + static_cast<uint32_t>(idx) * 28u);
  REX_MUSTTAIL return sub_82F17988(ctx, base);
}

// sub_82F38B70 (crackdown2_recomp.30.cpp:30528, 40L, 30 callers)
REX_HOOK_RAW(sub_82F38B70) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F38B70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t str = ctx.r3.u32;
  const uint32_t ansi = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE16(base + ansi, 0u);
  StoreBE16(base + static_cast<uint32_t>(ansi + 2u), 0u);
  StoreBE32(base + static_cast<uint32_t>(ansi + 4u), 0u);
  ctx.r3.u64 = ansi;
  ctx.r4.u64 = str;
  __imp__RtlInitAnsiString(ctx, base);
  ctx.r3.u64 = ansi;
  sub_82F396D8(ctx, base);
}

// sub_82AA0A38 (crackdown2_recomp.11.cpp:18229, 41L, 30 callers)
REX_HOOK_RAW(sub_82AA0A38) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82AA0A38(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old = LoadBE32(base + self);
  const uint32_t perm = ctx.r4.u32;
  const uint32_t src = (old >> 5) & 0xFFu;
  const uint32_t s0 = ((perm >> 6) & 3u) * 2u;
  const uint32_t s1 = ((perm >> 4) & 3u) * 2u;
  const uint32_t s2 = ((perm >> 2) & 3u) * 2u;
  const uint32_t s3 = (perm & 3u) * 2u;
  const uint32_t packed = (((src >> s0) & 3u) << 6) | (((src >> s1) & 3u) << 4) |
                          (((src >> s2) & 3u) << 2) | ((src >> s3) & 3u);
  StoreBE32(base + self, (old & 0xFFFFE01Fu) | ((packed << 5) & 0x1FE0u));
}

// sub_824E5D78 (crackdown2_recomp.149.cpp:6338, 42L, 30 callers)
REX_HOOK_RAW(sub_824E5D78) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_824E5D78(ctx, base);
    return;
  }
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u)));
  const uint32_t mgr = LoadBE32(base + 0x83800A1Cu);
  if (idx < 0 && idx >= static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(mgr + 5104u)))) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t slot = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(mgr + 5096u)) + 33u);
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(mgr + (slot << 2)));
  ctx.r3.u64 = static_cast<uint32_t>(arr + static_cast<uint32_t>(idx) * 48u);
}

// sub_82AC7690 (crackdown2_recomp.151.cpp:20859, 47L, 30 callers)
REX_HOOK_RAW(sub_82AC7690) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82AC7690(ctx, base);
    return;
  }
  const uint64_t bits = ctx.f1.u64;
  if ((bits & 0x7FFFFFFFFFFFFFFFULL) != 0ULL && (bits & 0x7FF0000000000000ULL) == 0ULL) {
    ctx.f1.u64 = bits & 0x8000000000000000ULL;
  }
}

// sub_8236AF80 (crackdown2_recomp.240.cpp:3178, 66L, 30 callers)
REX_HOOK_RAW(sub_8236AF80) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8236AF80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + self);
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(obj + 12u));
  const uint32_t p16 = LoadBE32(base + static_cast<uint32_t>(obj + 16u));
  if ((flags & 0x08000000u) != 0u) {
    ctx.r3.u64 = p16;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + obj);
  ctx.r4.u64 = p16;
  sub_82DB2E60(ctx, base);
  if (ctx.r3.u32 == p16) {
    const uint32_t obj2 = LoadBE32(base + self);
    const uint32_t f_addr = static_cast<uint32_t>(obj2 + 12u);
    StoreBE32(base + f_addr, LoadBE32(base + f_addr) | 0x08000000u);
  }
}

// ===== Wave 17 Part 4 (38 hooks, callers 30..28) =====

// sub_82F08D50 (crackdown2_recomp.115.cpp:31723, 69L, 30 callers)
REX_HOOK_RAW(sub_82F08D50) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F08D50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t preserve = ctx.r4.u32 & 0xFFu;
  const uint32_t new_len = ctx.r5.u32;
  if (preserve != 0u && LoadBE32(base + static_cast<uint32_t>(self + 24u)) >= 16u) {
    const uint32_t old_buf = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    if (new_len != 0u) {
      ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
      ctx.r4.u64 = 16u;
      ctx.r5.u64 = old_buf;
      ctx.r6.u64 = new_len;
      sub_82F17BE0(ctx, base);
    }
    ctx.r3.u64 = old_buf;
    sub_82F089C0(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 20u), new_len);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 15u);
  StoreBE8(base + static_cast<uint32_t>(self + 4u + new_len), 0u);
}

// sub_82C42F70 (crackdown2_recomp.82.cpp:25110, 70L, 30 callers)
REX_HOOK_RAW(sub_82C42F70) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82C42F70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t vt = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 4u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u));
  StoreBE32(base + static_cast<uint32_t>(self + ((idx + 4u) << 2)), obj);
  const uint32_t vt2 = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = static_cast<uint32_t>(self + 80u);
  ctx.r5.u64 = static_cast<uint32_t>(self + 84u);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 8u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE8(base + static_cast<uint32_t>(self + 88u), static_cast<uint8_t>(ctx.r3.u32));
}

// sub_82778D28 (crackdown2_recomp.160.cpp:13123, 77L, 30 callers)
REX_HOOK_RAW(sub_82778D28) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82778D28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t raw = LoadBE32(base + static_cast<uint32_t>(self + 344u));
  if (raw == 0u || static_cast<uint32_t>(raw - 28u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t raw2 = LoadBE32(base + static_cast<uint32_t>(self + 344u));
  const uint32_t obj = raw2 ? static_cast<uint32_t>(raw2 - 28u) : 0u;
  const uint32_t vt = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 492u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t v = ctx.r3.u32 & 0xFFu;
  ctx.r3.u64 = (v < 12u) ? v : 12u;
}

// sub_8266D0B8 (crackdown2_recomp.30.cpp:10547, 84L, 30 callers)
REX_HOOK_RAW(sub_8266D0B8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8266D0B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t existing = LoadBE32(base + 0x83800D3Cu);
  if (existing != 0u) {
    ctx.r3.u64 = existing;
    return;
  }
  ctx.r3.u64 = 12u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    StoreBE32(base + 0x83800D3Cu, 0u);
    ctx.r3.u64 = 0u;
    return;
  }
  sub_8245A558(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) {
    StoreBE32(base + node, node);
  }
  const uint32_t next_slot = static_cast<uint32_t>(node + 4u);
  if (next_slot != 0u) {
    StoreBE32(base + next_slot, node);
  }
  StoreBE32(base + static_cast<uint32_t>(obj + 4u), node);
  StoreBE32(base + static_cast<uint32_t>(obj + 8u), 0u);
  StoreBE32(base + 0x83800D3Cu, obj);
  ctx.r3.u64 = obj;
}

// sub_82890288 (crackdown2_recomp.241.cpp:14493, 88L, 30 callers)
REX_HOOK_RAW(sub_82890288) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82890288(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a9 = ctx.r9.u32;
  const uint32_t a10 = ctx.r10.u32;
  const float f1 = static_cast<float>(ctx.f1.f64);
  const float f2 = static_cast<float>(ctx.f2.f64);
  sub_82887E20(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t vt = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = a5;
  ctx.r5.u64 = a6;
  ctx.r6.u64 = a9;
  ctx.r7.u64 = a10;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 88u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBEF32(base + static_cast<uint32_t>(obj + 576u), f1);
  StoreBEF32(base + static_cast<uint32_t>(obj + 580u), f2);
  ctx.r3.u64 = 1u;
}

// sub_827FC500 (crackdown2_recomp.183.cpp:14299, 107L, 30 callers)
REX_HOOK_RAW(sub_827FC500) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_827FC500(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x83801524u);
  const uint32_t item = LoadBE32(base + self);
  if (item == 0u) {
    return;
  }
  const int16_t idx = static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(item + 120u)));
  if (idx >= 0 && idx < 512) {
    ctx.r3.u64 = mgr;
    ctx.r4.u64 = item;
    sub_827FC3B0(ctx, base);
  }
  const uint32_t item2 = LoadBE32(base + self);
  const int32_t kind = static_cast<int8_t>(LoadBE8(base + static_cast<uint32_t>(item2 + 122u)));
  const uint32_t tbl = LoadBE32(base + 0x838FF76Cu);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = static_cast<uint32_t>(item2 + 100u);
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(tbl + static_cast<uint32_t>(kind << 2)));
  sub_827FC270(ctx, base);
  ctx.r3.u64 = 0x8321C270u;
  ctx.r4.u64 = LoadBE32(base + self);
  sub_825FF700(ctx, base);
  StoreBE32(base + self, 0u);
}

// sub_82DC9F90 (crackdown2_recomp.187.cpp:28545, 142L, 30 callers)
REX_HOOK_RAW(sub_82DC9F90) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DC9F90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const uint32_t s80 = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t s96 = static_cast<uint32_t>(frame.sp + 96u);
  StoreBE8(base + s96, 0u);
  const uint32_t sub = static_cast<uint32_t>(a4 + 16u);
  const uint32_t vt = LoadBE32(base + sub);
  ctx.r3.u64 = sub;
  ctx.r4.u64 = self;
  ctx.r6.u64 = s96;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 16u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  uint32_t res = 0u;
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint8_t tag = LoadBE8(base + s96);
    if (tag == 8u || tag == 11u) {
      ctx.r3.u64 = s80;
      ctx.r4.u64 = s96;
      ctx.r5.u64 = self;
      sub_82345D80(ctx, base);
      ctx.r4.u64 = ctx.r3.u64;
      ctx.r3.u64 = self;
      ctx.r5.u64 = a6;
      ctx.r6.u64 = a7;
      sub_82DC99B0(ctx, base);
      res = ctx.r3.u32;
      if ((LoadBE8(base + static_cast<uint32_t>(frame.sp + 88u)) & 2u) == 0u) {
        const uint32_t p0 = LoadBE32(base + s80);
        if (p0 != 0u) {
          ctx.r3.u64 = p0;
          sub_82D9FB58(ctx, base);
        }
      }
      StoreBE32(base + s80, 0u);
      if ((LoadBE8(base + static_cast<uint32_t>(frame.sp + 88u)) & 1u) == 0u) {
        const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 84u));
        if (p1 != 0u) {
          ctx.r3.u64 = p1;
          sub_82D9FB58(ctx, base);
        }
      }
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), 0u);
    }
  }
  ctx.r3.u64 = s96;
  sub_82DB4370(ctx, base);
  ctx.r3.u64 = res;
}

// sub_8243F028 (crackdown2_recomp.182.cpp:5322, 164L, 30 callers)
REX_HOOK_RAW(sub_8243F028) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8243F028(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t pos = ctx.r5.u32;
  uint32_t count = ctx.r6.u32;
  if (LoadBE32(base + static_cast<uint32_t>(src + 20u)) < pos) {
    sub_82F15FD0(ctx, base);
  }
  const uint32_t rem = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(src + 20u)) - pos);
  if (rem < count) {
    count = rem;
  }
  const uint32_t cur_len = LoadBE32(base + static_cast<uint32_t>(dst + 20u));
  if (static_cast<uint32_t>(0xFFFFFFFFu - cur_len) <= count ||
      static_cast<uint32_t>(cur_len + count) < cur_len) {
    sub_82F15F50(ctx, base);
  }
  if (count != 0u) {
    const uint32_t new_len = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(dst + 20u)) + count);
    ctx.r3.u64 = dst;
    ctx.r4.u64 = new_len;
    ctx.r5.u64 = 0u;
    sub_823A4350(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      const uint32_t src_buf = (LoadBE32(base + static_cast<uint32_t>(src + 24u)) >= 8u)
                                   ? LoadBE32(base + static_cast<uint32_t>(src + 4u))
                                   : static_cast<uint32_t>(src + 4u);
      const uint32_t dst_cap = LoadBE32(base + static_cast<uint32_t>(dst + 24u));
      const uint32_t dst_buf = (dst_cap >= 8u) ? LoadBE32(base + static_cast<uint32_t>(dst + 4u))
                                               : static_cast<uint32_t>(dst + 4u);
      const uint32_t dst_len = LoadBE32(base + static_cast<uint32_t>(dst + 20u));
      ctx.r3.u64 = static_cast<uint32_t>(dst_buf + (dst_len << 1));
      ctx.r4.u64 = static_cast<uint32_t>(dst_cap - dst_len) << 1;
      ctx.r5.u64 = static_cast<uint32_t>(src_buf + (pos << 1));
      ctx.r6.u64 = count << 1;
      sub_82F17BE0(ctx, base);
      const uint32_t ncap = LoadBE32(base + static_cast<uint32_t>(dst + 24u));
      StoreBE32(base + static_cast<uint32_t>(dst + 20u), new_len);
      const uint32_t out_buf = (ncap >= 8u) ? LoadBE32(base + static_cast<uint32_t>(dst + 4u))
                                            : static_cast<uint32_t>(dst + 4u);
      StoreBE16(base + static_cast<uint32_t>(out_buf + (new_len << 1)), 0u);
    }
  }
  ctx.r3.u64 = dst;
}

// sub_82B89C80 (crackdown2_recomp.202.cpp:21880, 198L, 30 callers)
REX_HOOK_RAW(sub_82B89C80) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B89C80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  StoreBE32(base + 0x832BE880u, 0u);
  StoreBE32(base + 0x832BE884u, 0u);
  StoreBE32(base + 0x832BE888u, 0u);
  StoreBE32(base + 0x832BD73Cu, 0u);
  StoreBE32(base + 0x832BD7F8u, 0u);
  std::memset(base + 0x832BE898u, 0, 80);
  uint32_t acc25 = 0u;
  for (uint32_t i = 0u; i < 3u; ++i) {
    const uint32_t off = i << 2;
    const uint32_t v = LoadBE32(base + static_cast<uint32_t>(0x832BD534u + off));
    StoreBE32(base + static_cast<uint32_t>(0x832BD534u + off), 0u);
    acc25 |= v;
    StoreBE32(base + static_cast<uint32_t>(0x832BE88Cu + off), v);
  }
  uint32_t acc27 = 0u;
  for (uint32_t i = 0u; i < 20u; ++i) {
    const uint32_t off = i << 2;
    const uint32_t v = LoadBE32(base + static_cast<uint32_t>(0x832BD350u + off));
    StoreBE32(base + static_cast<uint32_t>(0x832BD350u + off), 0u);
    acc27 |= v;
    StoreBE32(base + static_cast<uint32_t>(0x832BE8E8u + off), v);
  }
  const uint32_t p = LoadBE32(base + 0x832BD5E8u);
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_821ED418(ctx, base);
    StoreBE32(base + 0x832BD5E8u, 0u);
  }
  uint32_t mask = LoadBE32(base + 0x832BD5B0u);
  if (mask != 0u) {
    uint32_t idx = 0u;
    uint32_t ptr = 0x832BD560u;
    while (mask != 0u) {
      if ((mask & 1u) != 0u) {
        ctx.r3.u64 = idx;
        ctx.r4.u64 = LoadBE32(base + ptr);
        sub_82B8AA88(ctx, base);
      }
      mask >>= 1;
      ++idx;
      ptr += 4u;
    }
    StoreBE32(base + 0x832BD5B0u, 0u);
  }
  if (acc25 != 0u) {
    sub_82B899B0(ctx, base);
  }
  if (acc27 != 0u) {
    sub_82B89A50(ctx, base);
  }
}

// sub_82ED8078 (crackdown2_recomp.62.cpp:31992, 5L, 29 callers)
REX_HOOK_RAW(sub_82ED8078) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82ED8078(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_82F1E480(ctx, base);
}

// sub_82441FA0 (crackdown2_recomp.126.cpp:5615, 47L, 29 callers)
REX_HOOK_RAW(sub_82441FA0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82441FA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 7u);
  StoreBE16(base + static_cast<uint32_t>(self + 4u), 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x821004A4u;
  ctx.r5.u64 = arg4;
  sub_8243EED0(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82A6EAF0 (crackdown2_recomp.156.cpp:19781, 53L, 29 callers)
REX_HOOK_RAW(sub_82A6EAF0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A6EAF0(ctx, base);
    return;
  }
  const uint32_t tag = (LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u)) >> 7) & 0x7Fu;
  const bool hit = (tag >= 21u && tag <= 24u) || (tag >= 63u && tag <= 66u) ||
                   tag == 109u || tag == 108u;
  ctx.r3.u64 = hit ? 1u : 0u;
}

// sub_82D94968 (crackdown2_recomp.6.cpp:26362, 54L, 29 callers)
REX_HOOK_RAW(sub_82D94968) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82D94968(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t old_rc = PpcAtomicAddBE32(base + static_cast<uint32_t>(obj + 4u), 0xFFFFFFFFu);
  std::atomic_thread_fence(std::memory_order_acq_rel);
  if (old_rc != 1u || obj == 0u) {
    return;
  }
  const uint32_t vt = LoadBE32(base + obj);
  ctx.r4.u64 = 1u;
  ctx.ctr.u64 = LoadBE32(base + vt);
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_822F5198 (crackdown2_recomp.153.cpp:2117, 55L, 29 callers)
REX_HOOK_RAW(sub_822F5198) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_822F5198(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg6 = ctx.r6.u32;
  sub_82BD35F0(ctx, base);
  StoreBE32(base + self, 0x820775A4u);
  StoreBE32(base + static_cast<uint32_t>(self + 288u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 292u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 296u), 0x80000000u);
  StoreBE32(base + static_cast<uint32_t>(self + 48u), arg6);
  ctx.r3.u64 = self;
}

// sub_829B48A0 (crackdown2_recomp.122.cpp:19681, 55L, 29 callers)
REX_HOOK_RAW(sub_829B48A0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_829B48A0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r9.u32;
  StoreBE32(base + self, 0x8202D824u);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 14u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 16u), ctx.r4.u32);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 28u), ctx.r5.u32);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), ctx.r6.u32);
  StoreBE32(base + static_cast<uint32_t>(self + 36u), ctx.r7.u32);
  StoreBE32(base + static_cast<uint32_t>(self + 40u), ctx.r8.u32);
  StoreBE64(base + static_cast<uint32_t>(self + 48u), LoadBE64(base + src));
  StoreBE64(base + static_cast<uint32_t>(self + 56u),
            LoadBE64(base + static_cast<uint32_t>(src + 8u)));
  StoreBE64(base + static_cast<uint32_t>(self + 64u),
            LoadBE64(base + static_cast<uint32_t>(src + 16u)));
  StoreBE64(base + static_cast<uint32_t>(self + 72u),
            LoadBE64(base + static_cast<uint32_t>(src + 24u)));
  ctx.r3.u64 = self;
}

// sub_826569E0 (crackdown2_recomp.72.cpp:10192, 60L, 29 callers)
REX_HOOK_RAW(sub_826569E0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_826569E0(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t tbl = static_cast<uint32_t>(LoadBE32(base + 0x83800C58u) + 16u);
  const uint32_t mask = LoadBE32(base + static_cast<uint32_t>(tbl + 0x00019024u));
  const uint32_t bucket = (mask & key) + 4098u;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(tbl + bucket * 20u));
  while (node != 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 8u)) == key) {
      const uint32_t slot = static_cast<uint32_t>(node + 32u);
      ctx.r3.u64 = slot ? LoadBE32(base + slot) : 0u;
      return;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  ctx.r3.u64 = 0u;
}

// sub_82D974B0 (crackdown2_recomp.32.cpp:30323, 60L, 29 callers)
REX_HOOK_RAW(sub_82D974B0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82D974B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t vec = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(vec + 4u));
  ctx.r3.u64 = vec;
  ctx.r4.u64 = vec;
  ctx.r5.u64 = static_cast<uint32_t>(cnt + 1u);
  sub_82E85EA8(ctx, base);
  const uint32_t ncnt = LoadBE32(base + static_cast<uint32_t>(vec + 4u));
  const uint32_t arr = LoadBE32(base + vec);
  const uint32_t slot = static_cast<uint32_t>(arr + (ncnt << 2) - 4u);
  if (slot != 0u) {
    StoreBE32(base + slot, LoadBE32(base + src));
  }
}

// sub_82B1D3E8 (crackdown2_recomp.85.cpp:21540, 67L, 29 callers)
REX_HOOK_RAW(sub_82B1D3E8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B1D3E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  if (idx >= LoadBE32(base + static_cast<uint32_t>(self + 68u))) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82055110u;
    ctx.r6.u64 = 0x82055158u;
    ctx.r7.u64 = 338u;
    sub_82A625A0(ctx, base);
  }
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(arr + (idx << 2))));
}

// sub_82EBBB70 (crackdown2_recomp.108.cpp:30207, 73L, 29 callers)
REX_HOOK_RAW(sub_82EBBB70) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82EBBB70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t out = ctx.r3.u32;
  const uint32_t slot = ctx.r4.u32;
  uint32_t node = LoadBE32(base + slot);
  uint32_t res = 0u;
  if (node != 0u) {
    const uint32_t fwd = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    if (fwd != 0u) {
      res = fwd;
    } else {
      const uint32_t rc = static_cast<uint32_t>(LoadBE32(base + node) - 1u);
      StoreBE32(base + node, rc);
      if (rc == 0u) {
        ctx.r3.u64 = node;
        sub_82D988C0(ctx, base);
      }
      StoreBE32(base + slot, 0u);
    }
    if (res != 0u) {
      const uint32_t rc_addr = static_cast<uint32_t>(res + 4u);
      StoreBE32(base + rc_addr, static_cast<uint32_t>(LoadBE32(base + rc_addr) + 1u));
    }
  }
  StoreBE32(base + out, res);
  ctx.r3.u64 = out;
}

// sub_82F3AC10 (crackdown2_recomp.67.cpp:32170, 73L, 29 callers)
REX_HOOK_RAW(sub_82F3AC10) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F3AC10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x8207EFD8u);
  const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if (obj != 0u && LoadBE16(base + static_cast<uint32_t>(obj + 4u)) != 0u) {
    const int16_t rc = static_cast<int16_t>(
        LoadBE16(base + static_cast<uint32_t>(obj + 6u)) - 1u);
    StoreBE16(base + static_cast<uint32_t>(obj + 6u), static_cast<uint16_t>(rc));
    if (rc == 0) {
      const uint32_t vt = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.r4.u64 = 1u;
      ctx.ctr.u64 = LoadBE32(base + vt);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  StoreBE32(base + self, 0x820F9A84u);
}

// sub_8264B3E0 (crackdown2_recomp.63.cpp:9147, 82L, 29 callers)
REX_HOOK_RAW(sub_8264B3E0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_8264B3E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t next = ctx.r4.u32;
  const uint32_t cur = LoadBE32(base + self);
  if (next == cur) {
    ctx.r3.u64 = 0u;
    return;
  }
  if (cur != 0u) {
    const uint32_t vt = LoadBE32(base + cur);
    ctx.r3.u64 = cur;
    ctx.r4.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 4u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  StoreBE32(base + self, next);
  if (next != 0u) {
    const uint32_t vt = LoadBE32(base + next);
    ctx.r3.u64 = next;
    ctx.r4.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + vt);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = 1u;
}

// sub_82B84B20 (crackdown2_recomp.174.cpp:23751, 97L, 29 callers)
REX_HOOK_RAW(sub_82B84B20) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82B84B20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t val = ctx.r3.u32;
  sub_82B849E8(ctx, base);
  if (ctx.r3.u32 != 0u) {
    return;
  }
  const uint32_t holder = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE32(base + holder, 0x8206AA2Cu);
  ctx.r3.u64 = holder;
  ctx.ctr.u64 = LoadBE32(base + 0x8206AA30u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t vec = LoadBE32(base + ctx.r3.u32);
  StoreBE32(base + holder, 0x8206AA2Cu);
  const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(vec + 4u));
  StoreBE32(base + static_cast<uint32_t>(vec + 4u), static_cast<uint32_t>(idx + 1u));
  const uint32_t entry = static_cast<uint32_t>(vec + idx * 20u);
  StoreBE32(base + static_cast<uint32_t>(entry + 8u), val);
  StoreBE32(base + static_cast<uint32_t>(entry + 12u), 0x829D51D8u);
  StoreBE32(base + static_cast<uint32_t>(entry + 16u), 0x82580578u);
  StoreBE32(base + static_cast<uint32_t>(entry + 20u), 0x8288FB78u);
  StoreBE32(base + static_cast<uint32_t>(entry + 24u), 0u);
  ctx.r3.u64 = static_cast<uint32_t>(entry + 8u);
}

// sub_82DA7248 (crackdown2_recomp.243.cpp:27323, 137L, 29 callers)
REX_HOOK_RAW(sub_82DA7248) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DA7248(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  ctx.r3.u64 = static_cast<uint32_t>(dst + 8u);
  ctx.r4.u64 = static_cast<uint32_t>(src + 8u);
  sub_82D9DFA8(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(dst + 12u),
            LoadBE32(base + static_cast<uint32_t>(src + 12u)));
  ctx.r3.u64 = static_cast<uint32_t>(dst + 16u);
  ctx.r4.u64 = static_cast<uint32_t>(src + 16u);
  sub_82D9DFA8(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(dst + 20u),
            LoadBE32(base + static_cast<uint32_t>(src + 20u)));
  const uint32_t s24 = LoadBE32(base + static_cast<uint32_t>(src + 24u));
  if (s24 != 0u) {
    const uint32_t rc_addr = static_cast<uint32_t>(s24 + 4u);
    StoreBE32(base + rc_addr, static_cast<uint32_t>(LoadBE32(base + rc_addr) + 1u));
  }
  const uint32_t d24 = LoadBE32(base + static_cast<uint32_t>(dst + 24u));
  if (d24 != 0u) {
    ctx.r3.u64 = d24;
    sub_82D98D70(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(dst + 24u),
            LoadBE32(base + static_cast<uint32_t>(src + 24u)));
  const uint32_t s28 = LoadBE32(base + static_cast<uint32_t>(src + 28u));
  if (s28 != 0u) {
    StoreBE32(base + s28, static_cast<uint32_t>(LoadBE32(base + s28) + 1u));
  }
  const uint32_t d28 = LoadBE32(base + static_cast<uint32_t>(dst + 28u));
  if (d28 != 0u) {
    const uint32_t rc = static_cast<uint32_t>(LoadBE32(base + d28) - 1u);
    StoreBE32(base + d28, rc);
    if (rc == 0u) {
      ctx.r3.u64 = d28;
      sub_82DA6620(ctx, base);
      ctx.r3.u64 = d28;
      sub_82D988C0(ctx, base);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(dst + 28u),
            LoadBE32(base + static_cast<uint32_t>(src + 28u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 32u),
            LoadBE32(base + static_cast<uint32_t>(src + 32u)));
  StoreBE16(base + static_cast<uint32_t>(dst + 36u),
            LoadBE16(base + static_cast<uint32_t>(src + 36u)));
  StoreBE16(base + static_cast<uint32_t>(dst + 38u),
            LoadBE16(base + static_cast<uint32_t>(src + 38u)));
  StoreBE8(base + static_cast<uint32_t>(dst + 40u),
           LoadBE8(base + static_cast<uint32_t>(src + 40u)));
  StoreBE16(base + static_cast<uint32_t>(dst + 42u),
            LoadBE16(base + static_cast<uint32_t>(src + 42u)));
  ctx.r3.u64 = dst;
}

// sub_82F1C588 (crackdown2_recomp.65.cpp:33014, 166L, 29 callers)
REX_HOOK_RAW(sub_82F1C588) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F1C588(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t dst = ctx.r3.u32;
  uint32_t rem = ctx.r4.u32;
  uint32_t src = ctx.r5.u32;
  auto invalid_param = [&](uint32_t err) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, err);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = err;
  };
  if (dst == 0u || rem == 0u) {
    invalid_param(22u);
    return;
  }
  if (src == 0u) {
    StoreBE8(base + dst, 0u);
    invalid_param(22u);
    return;
  }
  const void* dst_nul = std::memchr(base + dst, 0, rem);
  if (dst_nul == nullptr) {
    StoreBE8(base + dst, 0u);
    invalid_param(22u);
    return;
  }
  const uint32_t dst_len = static_cast<uint32_t>(static_cast<const uint8_t*>(dst_nul) - (base + dst));
  const uint32_t p = dst + dst_len;
  const uint32_t space = rem - dst_len;
  const void* src_nul = std::memchr(base + src, 0, space);
  if (src_nul == nullptr) {
    StoreBE8(base + dst, 0u);
    invalid_param(34u);
    return;
  }
  const size_t copy_len = static_cast<size_t>(static_cast<const uint8_t*>(src_nul) - (base + src)) + 1u;
  std::memcpy(base + p, base + src, copy_len);
  ctx.r3.u64 = 0u;
}

// sub_82D1AF88 (crackdown2_recomp.116.cpp:25677, 7L, 28 callers)
REX_HOOK_RAW(sub_82D1AF88) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82D1AF88(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE8(base + static_cast<uint32_t>(ctx.r3.u32 + 148u));
}

// sub_82BAB298 (crackdown2_recomp.219.cpp:22861, 24L, 28 callers)
REX_HOOK_RAW(sub_82BAB298) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82BAB298(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBEF32(base + static_cast<uint32_t>(self + 12u), static_cast<float>(ctx.f1.f64));
  StoreBE16(base + static_cast<uint32_t>(self + 6u), 1u);
  StoreBE32(base + self, 0x82074804u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
}

// sub_82F06D80 (crackdown2_recomp.77.cpp:32072, 36L, 28 callers)
REX_HOOK_RAW(sub_82F06D80) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F06D80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t slot = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE32(base + slot, self);
  StoreBE32(base + self, 0x820D5BA0u);
  sub_82F06D00(ctx, base);
  ctx.r4.u64 = slot;
  sub_8280E820(ctx, base);
}

// sub_82552160 (crackdown2_recomp.5.cpp:8088, 48L, 28 callers)
REX_HOOK_RAW(sub_82552160) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82552160(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  sub_82BD1460(ctx, base);
  const uint32_t child = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  const uint32_t vt = LoadBE32(base + child);
  ctx.r3.u64 = child;
  ctx.r4.u64 = arg4;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 88u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_822FAA08 (crackdown2_recomp.9.cpp:1983, 51L, 28 callers)
REX_HOOK_RAW(sub_822FAA08) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_822FAA08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 304u));
  const uint32_t tbl = LoadBE32(base + 0x83800AC8u);
  const uint32_t vt = LoadBE32(base + sub);
  ctx.r3.u64 = sub;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 1332u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t entry = static_cast<uint32_t>(tbl + ctx.r3.u32 * 12u);
  ctx.r3.u64 = (LoadBE8(base + static_cast<uint32_t>(entry + 9u)) >> 1) & 1u;
}

// sub_82A6F198 (crackdown2_recomp.7.cpp:21973, 52L, 28 callers)
REX_HOOK_RAW(sub_82A6F198) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82A6F198(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE32(base + self) & 0x0E000000u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t info = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  const uint32_t w8 = LoadBE32(base + static_cast<uint32_t>(info + 8u));
  const uint32_t tag = (w8 >> 7) & 0x7Fu;
  if (tag == 125u || tag == 124u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = (((w8 >> 5) & 1u) == 0u) ? 1u : 0u;
}

// sub_82E59348 (crackdown2_recomp.91.cpp:30589, 53L, 28 callers)
REX_HOOK_RAW(sub_82E59348) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82E59348(ctx, base);
    return;
  }
  const int32_t y = ctx.r3.s32;
  if ((y % 4) != 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  if ((y % 100) != 0) {
    ctx.r3.u64 = 1u;
    return;
  }
  ctx.r3.u64 = ((y % 400) == 0) ? 1u : 0u;
}

// sub_82253390 (crackdown2_recomp.43.cpp:571, 60L, 28 callers)
REX_HOOK_RAW(sub_82253390) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82253390(ctx, base);
    return;
  }
  const uint32_t idx = LoadBE32(base + 0x83092604u) & 0xFFu;
  if (idx >= 4u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t tbl = LoadBE32(base + 0x8380195Cu);
  const uint32_t val = LoadBE32(base + static_cast<uint32_t>(tbl + ((idx + 64u) << 2)));
  ctx.r3.u64 = (val == 1u || val == 2u || val == 4u) ? 1u : 0u;
}

// sub_82DB72F0 (crackdown2_recomp.72.cpp:28638, 61L, 28 callers)
REX_HOOK_RAW(sub_82DB72F0) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DB72F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  const uint32_t obj = LoadBE32(base + self);
  const uint32_t rc = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 8u)) - 1u);
  StoreBE32(base + static_cast<uint32_t>(obj + 8u), rc);
  if (rc == 0u) {
    ctx.r3.u64 = obj;
    sub_82229A88(ctx, base);
  }
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = self;
    sub_82771620(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_824D3660 (crackdown2_recomp.230.cpp:7682, 72L, 28 callers)
REX_HOOK_RAW(sub_824D3660) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_824D3660(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint8_t new_val = static_cast<uint8_t>(ctx.r4.u32);
  const uint32_t vt = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE8(base + static_cast<uint32_t>(self + 192u));
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 456u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t p124 = LoadBE32(base + static_cast<uint32_t>(self + 124u));
  const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(p124 + 1288u));
  const uint32_t item = LoadBE32(base + static_cast<uint32_t>(sub + 56u));
  if (item != 0u) {
    const uint32_t ivt = LoadBE32(base + item);
    ctx.r3.u64 = item;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(ivt + 28u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + static_cast<uint32_t>(sub + 56u), 0u);
  }
  StoreBE8(base + static_cast<uint32_t>(self + 192u), new_val);
  const uint32_t vt2 = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = new_val;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 452u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82DA7028 (crackdown2_recomp.227.cpp:27431, 74L, 28 callers)
REX_HOOK_RAW(sub_82DA7028) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DA7028(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 1u);
  StoreBE32(base + self, 0x820C00B8u);
  ctx.r3.u64 = static_cast<uint32_t>(self + 8u);
  ctx.r4.u64 = arg4;
  sub_82D9E940(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(self + 16u);
  ctx.r4.u64 = arg4;
  sub_82D9E940(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 28u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), 0xFF000000u);
  StoreBE16(base + static_cast<uint32_t>(self + 36u), 0u);
  StoreBE16(base + static_cast<uint32_t>(self + 38u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 40u), 0u);
  StoreBE16(base + static_cast<uint32_t>(self + 42u), 0u);
  ctx.r3.u64 = self;
}

// sub_82DDE2B8 (crackdown2_recomp.76.cpp:29075, 74L, 28 callers)
REX_HOOK_RAW(sub_82DDE2B8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DDE2B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (LoadBE32(base + src) == 0u) {
    const uint32_t sp4 = LoadBE32(base + static_cast<uint32_t>(src + 4u));
    if (sp4 != 0u) {
      ctx.r3.u64 = sp4;
      sub_82D98DA0(ctx, base);
    }
  }
  if (LoadBE32(base + dst) == 0u) {
    const uint32_t dp4 = LoadBE32(base + static_cast<uint32_t>(dst + 4u));
    if (dp4 != 0u) {
      ctx.r3.u64 = dp4;
      sub_82DA1F60(ctx, base);
    }
  }
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(dst + 4u),
            LoadBE32(base + static_cast<uint32_t>(src + 4u)));
  ctx.r3.u64 = dst;
}

// sub_82DD1278 (crackdown2_recomp.0.cpp:26020, 82L, 28 callers)
REX_HOOK_RAW(sub_82DD1278) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82DD1278(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t self = ctx.r3.u32;
  const uint32_t next_p = ctx.r4.u32;
  const uint32_t weak = ctx.r5.u32 & 0xFFu;
  const uint32_t cur_p = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (cur_p != 0u && (LoadBE8(base + static_cast<uint32_t>(self + 8u)) & 1u) == 0u) {
    ctx.r3.u64 = cur_p;
    sub_82D9FB58(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), next_p);
  uint8_t flags = LoadBE8(base + static_cast<uint32_t>(self + 8u));
  flags = weak ? static_cast<uint8_t>(flags | 1u) : static_cast<uint8_t>(flags & ~1u);
  StoreBE8(base + static_cast<uint32_t>(self + 8u), flags);
  if (next_p != 0u && (flags & 1u) == 0u) {
    const uint32_t rc_addr = static_cast<uint32_t>(next_p + 8u);
    StoreBE32(base + rc_addr, static_cast<uint32_t>(LoadBE32(base + rc_addr) + 1u) & 0x8FFFFFFFu);
  }
}

// sub_82F1D0C8 (crackdown2_recomp.133.cpp:31365, 128L, 28 callers)
REX_HOOK_RAW(sub_82F1D0C8) {
  if (!Wave17NativeHooksEnabled() || !base) {
    __imp__sub_82F1D0C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t req = ctx.r3.u32;
  if (req > 0xFFFFF000u) {
    ctx.r3.u64 = req;
    sub_82F2F628(ctx, base);
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 12u);
    ctx.r3.u64 = 0u;
    return;
  }
  for (;;) {
    sub_82964228(ctx, base);
    if (ctx.r3.u32 == 0u) {
      sub_82F258D0(ctx, base);
      ctx.r3.u64 = 30u;
      sub_82F25888(ctx, base);
      ctx.r3.u64 = 255u;
      sub_82F1C848(ctx, base);
    }
    const uint32_t sz = (req == 0u) ? 1u : req;
    sub_82964228(ctx, base);
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = sz;
    sub_82962D88(ctx, base);
    if (ctx.r3.u32 != 0u) {
      return;
    }
    if (static_cast<int32_t>(LoadBE32(base + 0x83734C74u)) == 0) {
      sub_82F1EB18(ctx, base);
      StoreBE32(base + ctx.r3.u32, 12u);
      sub_82F1EB18(ctx, base);
      StoreBE32(base + ctx.r3.u32, 12u);
      ctx.r3.u64 = 0u;
      return;
    }
    ctx.r3.u64 = req;
    sub_82F2F628(ctx, base);
    if (ctx.r3.s32 == 0) {
      sub_82F1EB18(ctx, base);
      StoreBE32(base + ctx.r3.u32, 12u);
      ctx.r3.u64 = 0u;
      return;
    }
  }
}
