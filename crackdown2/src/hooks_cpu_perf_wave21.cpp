// Wave 21 native C++ replacements for Crackdown 2 recompiled functions.
// 180 clean hooks across crackdown2_recomp.*.cpp (<=200L, no VMX/varargs/trap/switch/EH/r13/mftb).
// Every hook is guarded by Wave21NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE21 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave21NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE21");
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

// ===== Wave 21 Part 1 (45 hooks) =====

// sub_824592E8 (crackdown2_recomp.178.cpp:6109, 196L, 14c/14u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_824592E8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_824592E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  sub_8245A748(ctx, base);
  StoreBE32(base + self + 852u, LoadBE32(base + 0x820EA99Cu));
  StoreBE32(base + self + 0u, 0x82102D28u);
  StoreBE32(base + self + 16u, 0x82102DC8u);
  StoreBE32(base + self + 856u, 0u);
  StoreBE32(base + self + 576u, 0x821057F8u);
  StoreBE32(base + self + 584u, 0x82102E28u);
  StoreBE32(base + self + 608u, 0x82104564u);
  StoreBE32(base + self + 848u, 3u);
  StoreBE8(base + self + 860u, 0u);
  StoreBE16(base + self + 862u, 0u);
  sub_8245A558(ctx, base);
  uint32_t node = ctx.r3.u32;
  if (node != 0u) {
    StoreBE32(base + node, node);
  }
  uint32_t next = node + 4u;
  if (next != 0u) {
    StoreBE32(base + next, node);
  }
  StoreBE32(base + self + 868u, node);
  StoreBE32(base + self + 872u, 0u);
  StoreBE32(base + self + 876u, 0u);
  sub_8245A558(ctx, base);
  node = ctx.r3.u32;
  if (node != 0u) {
    StoreBE32(base + node, node);
  }
  next = node + 4u;
  if (next != 0u) {
    StoreBE32(base + next, node);
  }
  StoreBE32(base + self + 884u, node);
  StoreBE32(base + self + 888u, 0u);
  StoreBE32(base + self + 892u, 0u);
  StoreBE8(base + self + 896u, 255u);
  StoreBE32(base + self + 900u, 0xFFFFFFFFu);
  StoreBE32(base + self + 904u, 0x82139BA8u);
  StoreBE32(base + self + 908u, LoadBE32(base + 0x834146C4u));
  StoreBE32(base + self + 912u, LoadBE32(base + 0x834146C8u));
  StoreBE32(base + self + 916u, LoadBE32(base + 0x834146CCu));
  StoreBE32(base + self + 920u, LoadBE32(base + 0x834146D0u));
  StoreBE32(base + self + 904u, 0x82139BA8u);
  StoreBE32(base + self + 924u, 0u);
  StoreBE32(base + self + 928u, 0u);
  StoreBE32(base + self + 936u, 0u);
  StoreBE32(base + self + 940u, 0u);
  StoreBE32(base + self + 944u, 0u);
  StoreBE8(base + self + 948u, 0u);
  StoreBE8(base + self + 949u, 0u);
  ctx.r3.u64 = self64;
}

// sub_824A87A0 (crackdown2_recomp.61.cpp:5754, 93L, 14c/14u, dir, i64,carry)
REX_HOOK_RAW(sub_824A87A0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_824A87A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t flag = LoadBE32(base + 0x83A3F1ACu);
  if ((flag & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F1A8u);
    return;
  }
  StoreBE32(base + 0x83A3F1ACu, flag | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 == 0u) {
    StoreBE32(base + 0x83A3F1A8u, 0u);
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t count = LoadBE32(base + 0x832B6A4Cu);
  StoreBE32(base + 0x832B6A4Cu, count + 1u);
  ctx.r4.u64 = count;
  ctx.r5.s64 = static_cast<int32_t>(0x820F3224u);
  ctx.r6.s64 = 192;
  sub_8264A890(ctx, base);
  StoreBE32(base + 0x83A3F1A8u, ctx.r3.u32);
}

// sub_82772280 (crackdown2_recomp.65.cpp:12666, 65L, 14c/14u, dir, i64,carry)
REX_HOOK_RAW(sub_82772280) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82772280(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t a0 = ctx.r3.u64;
  const uint64_t a1 = ctx.r4.u64;
  sub_829384D8(ctx, base);
  const int32_t rc = ctx.r3.s32;
  if (rc == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = a0;
  ctx.r4.u64 = a1;
  if (rc == 2) {
    sub_82938CE0(ctx, base);
    return;
  }
  ctx.r5.s64 = static_cast<int32_t>(0x82147358u);
  sub_8293B300(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82829C08 (crackdown2_recomp.44.cpp:14409, 87L, 14c/14u, leaf, i64)
REX_HOOK_RAW(sub_82829C08) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82829C08(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x82157920u);
  StoreBE32(base + self + 48u, 0u);
  uint32_t cur = self + 336u;
  for (uint32_t i = 0u; i < 16u; ++i) {
    StoreBE32(base + cur - 272u, 0u);
    StoreBE32(base + cur - 60u, 0u);
    cur += 4u;
    StoreBE32(base + cur, 0xFFFFFFFFu);
    StoreBE8(base + self + 404u + i, 0u);
  }
  StoreBE16(base + self + 128u, 0u);
  StoreBE16(base + self + 130u, 0u);
  StoreBE16(base + self + 132u, 0u);
  StoreBE8(base + self + 135u, 0u);
  StoreBE8(base + self + 136u, 0u);
  StoreBE8(base + self + 137u, 209u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
  StoreBE8(base + self + 139u, 1u);
  StoreBE8(base + self + 140u, 0u);
  StoreBE32(base + self + 56u, 0xFFFFFFFFu);
  StoreBE32(base + self + 60u, 255u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 144u, 0u);
  StoreBE8(base + self + 548u, 0u);
  StoreBE32(base + self + 52u, 0u);
}

// sub_82829CA8 (crackdown2_recomp.68.cpp:14410, 55L, 14c/14u, dir, i64,carry)
REX_HOOK_RAW(sub_82829CA8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82829CA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint8_t flags = LoadBE8(base + self + 135u);
  StoreBE32(base + self + 0u, 0x82157920u);
  if ((flags & 0x2u) != 0u) {
    const uint32_t ptr = LoadBE32(base + self + 48u);
    if (ptr != 0u) {
      ctx.r3.u64 = ptr;
      sub_8264DCF8(ctx, base);
      StoreBE32(base + self + 48u, 0u);
    }
  }
}

// sub_82BD18F8 (crackdown2_recomp.68.cpp:23018, 108L, 14c/14u, dir, i64,carry)
REX_HOOK_RAW(sub_82BD18F8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82BD18F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = ctx.r3.u32 + 148u;
  const uint32_t val = ctx.r4.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + vec + 4u));
  int32_t found = -1;
  if (count > 0) {
    const uint32_t data = LoadBE32(base + vec);
    for (int32_t i = 0; i < count; ++i) {
      if (LoadBE32(base + data + (static_cast<uint32_t>(i) << 2)) == 0u) {
        found = i;
        break;
      }
    }
  }
  if (found >= 0) {
    const uint32_t data = LoadBE32(base + vec);
    StoreBE32(base + data + (static_cast<uint32_t>(found) << 2), val);
    return;
  }
  const uint32_t cap = LoadBE32(base + vec + 8u) & 0x3FFFFFFFu;
  const uint32_t cur = LoadBE32(base + vec + 4u);
  if (cur == cap) {
    ctx.r3.u64 = vec;
    ctx.r4.s64 = 4;
    sub_82BA4B18(ctx, base);
  }
  const uint32_t idx = LoadBE32(base + vec + 4u);
  const uint32_t data = LoadBE32(base + vec);
  StoreBE32(base + data + (idx << 2), val);
  StoreBE32(base + vec + 4u, LoadBE32(base + vec + 4u) + 1u);
}

// sub_82C10010 (crackdown2_recomp.92.cpp:23817, 104L, 14c/14u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82C10010) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C10010(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t sub_obj = self + 32u;
  const uint32_t ref = LoadBE32(base + self + 36u);
  StoreBE32(base + self + 0u, 0x8207C73Cu);
  StoreBE32(base + self + 8u, 0x8207C724u);
  StoreBE32(base + sub_obj, 0x8207C71Cu);
  if (ref != 0u) {
    ctx.r3.u64 = ref;
    ctx.r4.u64 = sub_obj;
    sub_82C07390(ctx, base);
    const uint32_t ref2 = LoadBE32(base + self + 36u);
    if (LoadBE16(base + ref2 + 4u) != 0u) {
      const int16_t rc = static_cast<int16_t>(LoadBE16(base + ref2 + 6u) - 1u);
      StoreBE16(base + ref2 + 6u, static_cast<uint16_t>(rc));
      if (rc == 0) {
        const uint32_t vtbl = LoadBE32(base + ref2);
        ctx.r3.u64 = ref2;
        ctx.r4.s64 = 1;
        ctx.ctr.u64 = LoadBE32(base + vtbl);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
    }
    StoreBE32(base + self + 36u, 0u);
  }
  StoreBE32(base + self + 8u, 0x8207C704u);
  StoreBE32(base + self + 0u, 0x820F9A84u);
}

// sub_82C83110 (crackdown2_recomp.33.cpp:24272, 14L, 14c/14u, dir, i64)
REX_HOOK_RAW(sub_82C83110) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C83110(ctx, base);
    return;
  }
  const uint64_t orig_r3 = ctx.r3.u64;
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = orig_r3 | 0x20942000ULL;
  sub_8264DEF0(ctx, base);
}

// sub_82CEB328 (crackdown2_recomp.227.cpp:25464, 75L, 14c/14u, leaf, i64,carry)
REX_HOOK_RAW(sub_82CEB328) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82CEB328(ctx, base);
    return;
  }
  const uint32_t tbl = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t hi = static_cast<uint32_t>((static_cast<uint64_t>(key) * 0x15390949ULL) >> 32);
  const uint32_t q = hi >> 4;
  const uint32_t rem = key - (q * 193u);
  const uint32_t bucket_off = rem << 2;
  uint32_t node = LoadBE32(base + tbl + bucket_off);
  uint32_t prev = 0u;
  while (node != 0u) {
    if (LoadBE32(base + node + 12u) == key) {
      const uint32_t next = LoadBE32(base + node + 8u);
      if (prev != 0u) {
        StoreBE32(base + prev + 8u, next);
      } else {
        StoreBE32(base + tbl + bucket_off, next);
      }
      StoreBE32(base + tbl + 772u, LoadBE32(base + tbl + 772u) - 1u);
      ctx.r3.u64 = node;
      return;
    }
    prev = node;
    node = LoadBE32(base + node + 8u);
  }
  ctx.r3.u64 = 0;
}

// sub_82D045E8 (crackdown2_recomp.100.cpp:26583, 57L, 14c/14u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D045E8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D045E8(ctx, base);
    return;
  }
  const uint32_t tbl = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t hi = static_cast<uint32_t>((static_cast<uint64_t>(key) * 0x08421085ULL) >> 32);
  const uint32_t t = ((key - hi) >> 1) + hi;
  const uint32_t q = t >> 4;
  const uint32_t prod = (q << 5) - q;
  const uint32_t idx = (key - prod) + 1u;
  uint32_t node = LoadBE32(base + tbl + (idx << 2));
  while (node != 0u) {
    if (LoadBE32(base + node + 4u) == key) {
      ctx.r3.u64 = node + 8u;
      return;
    }
    node = LoadBE32(base + node);
  }
  ctx.r3.u64 = 0;
}

// sub_82D136A0 (crackdown2_recomp.234.cpp:25657, 20L, 14c/14u, dir, i64,carry)
REX_HOOK_RAW(sub_82D136A0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D136A0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ctx.r4.u64 = ctx.r3.u64;
  if (LoadBE32(base + self + 12u) == 0u) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x832E129Cu) + 2456u;
  sub_82CEB2A8(ctx, base);
}

// sub_82DC1DE8 (crackdown2_recomp.130.cpp:28578, 61L, 14c/14u, leaf, i64,carry)
REX_HOOK_RAW(sub_82DC1DE8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DC1DE8(ctx, base);
    return;
  }
  const uint32_t iter = ctx.r3.u32;
  const uint32_t container = LoadBE32(base + iter);
  const int32_t idx_s = static_cast<int32_t>(LoadBE32(base + iter + 4u));
  const uint32_t arr0 = LoadBE32(base + container);
  if (idx_s > static_cast<int32_t>(LoadBE32(base + arr0 + 4u))) {
    return;
  }
  const uint32_t next0 = static_cast<uint32_t>(idx_s) + 1u;
  StoreBE32(base + iter + 4u, next0);
  const uint32_t arr1 = LoadBE32(base + container);
  if (next0 > LoadBE32(base + arr1 + 4u)) {
    return;
  }
  for (;;) {
    const uint32_t cur = LoadBE32(base + iter + 4u);
    const uint32_t arr = LoadBE32(base + container);
    if (static_cast<int32_t>(LoadBE32(base + arr + (cur << 5) + 8u)) != -2) {
      return;
    }
    StoreBE32(base + iter + 4u, cur + 1u);
    const uint32_t next = LoadBE32(base + iter + 4u);
    const uint32_t c2 = LoadBE32(base + iter);
    const uint32_t a2 = LoadBE32(base + c2);
    if (next > LoadBE32(base + a2 + 4u)) {
      return;
    }
  }
}

// sub_82E85EA8 (crackdown2_recomp.123.cpp:31326, 67L, 14c/14u, dir, i64,carry)
REX_HOOK_RAW(sub_82E85EA8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E85EA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = ctx.r3.u32;
  const uint32_t new_size = ctx.r5.u32;
  const uint32_t old_size = LoadBE32(base + vec + 4u);
  const uint32_t cap = LoadBE32(base + vec + 8u);
  if (new_size < old_size) {
    if (new_size < (cap >> 1)) {
      ctx.r3.u64 = vec;
      ctx.r5.u64 = new_size;
      sub_82D94DB8(ctx, base);
    }
  } else if (new_size >= cap) {
    ctx.r3.u64 = vec;
    ctx.r5.u64 = (new_size >> 2) + new_size;
    sub_82D94DB8(ctx, base);
  }
  StoreBE32(base + vec + 4u, new_size);
}

// sub_82F22A80 (crackdown2_recomp.88.cpp:31310, 10L, 14c/14u, dir, i64)
REX_HOOK_RAW(sub_82F22A80) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F22A80(ctx, base);
    return;
  }
  ctx.r7.u64 = ctx.r6.u64;
  ctx.r6.s64 = 0;
  sub_82F22990(ctx, base);
}

// sub_8268BEE8 (crackdown2_recomp.16.cpp:11921, 69L, 14c/13u, leaf, i64,carry)
REX_HOOK_RAW(sub_8268BEE8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8268BEE8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 164u, 0u);
  const uint32_t node = self + 168u;
  const uint32_t linked = LoadBE32(base + self + 180u);
  StoreBE32(base + ctx.r1.u32 - 16u, 0x82155680u);
  if (linked != 0u) {
    const uint32_t next = LoadBE32(base + node + 8u);
    const uint32_t prev = LoadBE32(base + node + 4u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t prev2 = LoadBE32(base + node + 4u);
    const uint32_t next2 = LoadBE32(base + node + 8u);
    StoreBE32(base + prev2 + 8u, next2);
  }
  StoreBE32(base + node + 12u, 0u);
}

// sub_8270CAB8 (crackdown2_recomp.164.cpp:12399, 67L, 14c/13u, dir, i64,carry)
REX_HOOK_RAW(sub_8270CAB8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8270CAB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t item = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x83800E20u);
  if (item == 0u) {
    return;
  }
  const uint32_t inner = item + 16u;
  ctx.r3.u64 = (inner != 0u) ? (inner + 336u) : 0u;
  ctx.r4.s64 = 1;
  ctx.r5.s64 = 1;
  ctx.r6.s64 = 0;
  sub_82814FB0(ctx, base);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = item;
  sub_8270C2C8(ctx, base);
}

// sub_82824578 (crackdown2_recomp.80.cpp:15432, 51L, 14c/13u, leaf, i64,carry)
REX_HOOK_RAW(sub_82824578) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82824578(ctx, base);
    return;
  }
  const uint32_t base_arr = 0x8392A830u;
  uint32_t cur = base_arr + 8u;
  const uint32_t exclude = LoadBE32(base + base_arr + 4392u);
  uint32_t count = 0u;
  for (uint32_t i = 0u; i < 16u; ++i, cur += 256u) {
    if (cur != 0u && LoadBE8(base + cur + 40u) != 0u &&
        LoadBE8(base + cur + 41u) == 2u && cur != exclude) {
      ++count;
    }
  }
  ctx.r3.u64 = count & 0xFFu;
}

// sub_8291A028 (crackdown2_recomp.242.cpp:15699, 137L, 14c/13u, dir, i64)
REX_HOOK_RAW(sub_8291A028) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8291A028(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out = ctx.r5.u32;
  ctx.r5.u64 = frame.sp + 80u;
  ctx.r6.u64 = frame.sp + 84u;
  ctx.r7.u64 = frame.sp + 96u;
  ctx.r8.u64 = frame.sp + 92u;
  ctx.r9.u64 = frame.sp + 88u;
  sub_821F9DC0(ctx, base);
  uint32_t r11 = LoadBE32(base + self + 40u);
  const uint32_t r10 = LoadBE32(base + self + 28u);
  const uint32_t r8 = LoadBE32(base + self + 32u);
  uint32_t r9 = ((r11 >> 7) & 0x38u) | ((r11 >> 7) & 0x7u);
  r9 = (r9 << 3) | ((r11 >> 4) & 0x7u);
  r9 = (r9 << 3) | ((r11 >> 1) & 0x7u);
  r11 = ((r9 << 1) & 0xFFFFFFFEu) | (r11 & 1u);
  r11 = (r11 << 2) | ((r10 >> 8) & 0x3u);
  r11 = (r11 << 2) | ((r10 >> 6) & 0x3u);
  r11 = (r11 << 2) | ((r10 >> 4) & 0x3u);
  r11 = (r11 << 2) | ((r10 >> 2) & 0x3u);
  r11 = (r11 << 1) | ((r10 >> 31) & 1u);
  r11 = (r11 << 2) | ((r8 >> 6) & 0x3u);
  StoreBE32(base + out, ((r11 << 6) & 0xFFFFFFC0u) | (r8 & 0x3Fu));
  ctx.r3.u64 = self;
  sub_82917DF8(ctx, base);
  StoreBE32(base + out + 4u, ctx.r3.u32);
  StoreBE32(base + out + 8u, 0u);
  StoreBE32(base + out + 12u, 0u);
  StoreBE32(base + out + 20u, 0u);
  StoreBE32(base + out + 24u, LoadBE32(base + frame.sp + 80u));
  StoreBE32(base + out + 28u, LoadBE32(base + frame.sp + 84u));
  StoreBE32(base + out + 16u, 0u);
}

// sub_82C45758 (crackdown2_recomp.118.cpp:25714, 61L, 14c/13u, dir, i64,carry)
REX_HOOK_RAW(sub_82C45758) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C45758(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t idx = LoadBE32(base + arg + 16u);
  if (idx > LoadBE32(base + self + 32u)) {
    return;
  }
  const uint32_t arr = LoadBE32(base + self + 24u);
  const uint32_t elem = LoadBE32(base + arr + (idx << 3) + 4u);
  StoreBE32(base + frame.sp + 80u, arg);
  StoreBE32(base + frame.sp + 88u, 0x82081058u);
  StoreBE32(base + frame.sp + 92u, 0u);
  ctx.r3.u64 = frame.sp + 96u;
  ctx.r4.u64 = elem + 8u;
  ctx.r5.u64 = frame.sp + 80u;
  ctx.r6.u64 = frame.sp + 88u;
  sub_82C3E190(ctx, base);
}

// sub_82D72850 (crackdown2_recomp.67.cpp:27584, 8L, 14c/13u, dir, i64)
REX_HOOK_RAW(sub_82D72850) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D72850(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
  sub_82932608(ctx, base);
}

// sub_821D5230 (crackdown2_recomp.73.cpp:3, 56L, 14c/12u, dir, i64)
REX_HOOK_RAW(sub_821D5230) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_821D5230(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  sub_8254E650(ctx, base);
  StoreBE32(base + self + 0u, 0x82114644u);
  StoreBE32(base + self + 416u, 0u);
  StoreBE32(base + self + 420u, 0u);
  StoreBE32(base + self + 424u, 0x80000000u);
  StoreBE32(base + self + 428u, 0u);
  StoreBE32(base + self + 432u, 0u);
  StoreBE32(base + self + 436u, 0x80000000u);
  StoreBE32(base + self + 420u, 0u);
  ctx.r3.u64 = self64;
}

// sub_824852C8 (crackdown2_recomp.197.cpp:6391, 52L, 14c/12u, leaf, i64,carry)
REX_HOOK_RAW(sub_824852C8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_824852C8(ctx, base);
    return;
  }
  const uint32_t a = LoadBE32(base + 0x838009B0u);
  if (a == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  const uint32_t b = LoadBE32(base + 0x838009CCu);
  const uint32_t c = LoadBE32(base + b + 68u);
  ctx.r3.u64 = (c != 0u && LoadBE32(base + a + 900u) == LoadBE32(base + c + 84u)) ? 1u : 0u;
}

// sub_82939328 (crackdown2_recomp.190.cpp:17815, 68L, 14c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_82939328) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82939328(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t hdr = LoadBE32(base + self + 16u);
  if (LoadBE32(base + hdr + 36u) >= LoadBE32(base + hdr + 32u)) {
    sub_82947A98(ctx, base);
  }
  const uint32_t slot = LoadBE32(base + self + 8u);
  StoreBE32(base + slot, 5u);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  sub_8294B608(ctx, base);
  StoreBE32(base + slot + 4u, ctx.r3.u32);
  StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
}

// sub_82BAAF60 (crackdown2_recomp.19.cpp:20534, 14L, 14c/12u, leaf, i64)
REX_HOOK_RAW(sub_82BAAF60) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82BAAF60(ctx, base);
    return;
  }
  const uint32_t arr = LoadBE32(base + ctx.r3.u32 + 16u);
  StoreBE32(base + arr + (ctx.r4.u32 << 3) + 4u, ctx.r5.u32);
}

// sub_82C3C260 (crackdown2_recomp.239.cpp:24066, 79L, 14c/12u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82C3C260) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C3C260(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx_s = ctx.r4.s32;
  const uint32_t idx = ctx.r4.u32;
  ctx.r3.u64 = ctx.r5.u64;
  sub_82C3E028(ctx, base);
  const uint32_t col = ctx.r3.u32;
  if (idx_s < 0 || idx >= LoadBE32(base + self + 8u)) {
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x832D4330u);
  if (col >= LoadBE32(base + mgr + 16u)) {
    return;
  }
  const uint32_t arr = LoadBE32(base + self + 52u);
  const uint32_t ptr = LoadBE32(base + arr + (col * 28u) + 4u);
  StoreBE32(base + ptr + (idx << 2), LoadBE32(base + 0x8211499Cu));
}

// sub_82C3DD40 (crackdown2_recomp.242.cpp:22926, 78L, 14c/12u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C3DD40) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C3DD40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t row = ctx.r4.u32;
  const uint32_t src_ptr = ctx.r5.u32;
  const uint32_t width = LoadBE32(base + self + 4u);
  const uint32_t bit_end = ((row + 1u) * width) - 1u;
  uint32_t byte_idx = bit_end >> 3;
  uint32_t dst_bit = bit_end & 7u;
  uint32_t src_bit = 0u;
  uint32_t i = 0u;
  do {
    const uint32_t src_val = LoadBE32(base + src_ptr);
    const uint32_t src_mask = PpcSlw(1u, src_bit);
    const uint32_t data = LoadBE32(base + self + 8u);
    uint8_t b = LoadBE8(base + data + byte_idx);
    const uint8_t dst_mask = static_cast<uint8_t>(PpcSlw(1u, dst_bit));
    if ((src_mask & src_val) != 0u) {
      b = static_cast<uint8_t>(b | dst_mask);
    } else {
      b = static_cast<uint8_t>(b & static_cast<uint8_t>(~dst_mask));
    }
    StoreBE8(base + data + byte_idx, b);
    ++i;
    if (dst_bit == 0u) {
      --byte_idx;
      dst_bit = 7u;
    } else {
      --dst_bit;
    }
    ++src_bit;
  } while (i != LoadBE32(base + self + 4u));
}

// sub_82D1FD50 (crackdown2_recomp.174.cpp:28445, 6L, 14c/12u, leaf, )
REX_HOOK_RAW(sub_82D1FD50) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D1FD50(ctx, base);
    return;
  }
}

// sub_82DF7AE0 (crackdown2_recomp.115.cpp:29205, 52L, 14c/12u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82DF7AE0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DF7AE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 319u, static_cast<uint8_t>(LoadBE8(base + self + 319u) & 239u));
  ctx.r3.u64 = LoadBE32(base + self + 8u);
  sub_82E0CC50(ctx, base);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 1;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82E9A490 (crackdown2_recomp.200.cpp:30795, 23L, 14c/12u, leaf, fp,i64)
REX_HOOK_RAW(sub_82E9A490) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E9A490(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const double f1 = ctx.f1.f64;
  StoreBEF32(base + out, static_cast<float>(f1));
  const double c = static_cast<double>(LoadBEF32(base + 0x82000890u));
  const double t = static_cast<double>(static_cast<float>(f1 * c));
  StoreBEF32(base + out + 4u, static_cast<float>(t * t));
}

// sub_82F1EB88 (crackdown2_recomp.187.cpp:31934, 68L, 14c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_82F1EB88) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F1EB88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  sub_82F220A8(ctx, base);
  const uint32_t fallback = 0x8308CF00u;
  const uint32_t t1 = ctx.r3.u32;
  StoreBE32(base + ((t1 != 0u) ? (t1 + 12u) : (fallback + 4u)), self);
  sub_82F220A8(ctx, base);
  const uint32_t t2 = ctx.r3.u32;
  const uint32_t dst = (t2 != 0u) ? (t2 + 8u) : fallback;
  ctx.r3.u64 = self;
  sub_82F1EAA8(ctx, base);
  StoreBE32(base + dst, ctx.r3.u32);
}

// sub_823E55C0 (crackdown2_recomp.152.cpp:4613, 79L, 14c/11u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_823E55C0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_823E55C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + self + 56u);
  StoreBE32(base + self + 0u, 0x820FA9B4u);
  if (ptr != 0u) {
    const uint32_t inner = LoadBE32(base + ptr);
    if (inner != 0u) {
      ctx.r3.u64 = inner;
      sub_823E5490(ctx, base);
      const uint32_t obj = ctx.r3.u32;
      if (obj != 0u) {
        const uint32_t vtbl = LoadBE32(base + obj);
        ctx.r3.u64 = obj;
        ctx.r4.s64 = 1;
        ctx.ctr.u64 = LoadBE32(base + vtbl);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
    }
    ctx.r3.u64 = ptr;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self + 4u;
  sub_82F16478(ctx, base);
}

// sub_82647EC0 (crackdown2_recomp.46.cpp:10192, 76L, 14c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_82647EC0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82647EC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 352);
  const uint32_t src = ctx.r3.u32;
  const uint32_t buf = frame.sp + 80u;
  uint32_t p = src;
  uint32_t len = 0u;
  if (LoadBE16(base + src) != 0u) {
    while (len < 255u) {
      const uint16_t ch = LoadBE16(base + p);
      p += 2u;
      const uint16_t next = LoadBE16(base + p);
      StoreBE8(base + buf + len, static_cast<uint8_t>(ch));
      ++len;
      if (next == 0u) {
        break;
      }
    }
  }
  StoreBE8(base + buf + len, 0u);
  ctx.r3.u64 = buf;
  sub_82956178(ctx, base);
  // subf r7,r3,-1 (=~r3); addic r6,r7,-1 (CA=r7!=0); subfe r3,r6,r7 (=r3!=0xFFFFFFFF)
  ctx.r3.u64 = (ctx.r3.u32 != 0xFFFFFFFFu) ? 1u : 0u;
}

// sub_82B1A398 (crackdown2_recomp.244.cpp:21421, 59L, 14c/11u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82B1A398) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B1A398(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t cur = ctx.r3.u32;
  while (cur != 0u) {
    const uint32_t fn1 = LoadBE32(base + cur + 4u);
    ctx.r3.u64 = LoadBE32(base + cur + 8u);
    ctx.r4.u64 = LoadBE32(base + cur + 12u);
    ctx.ctr.u64 = fn1;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint32_t fn2 = LoadBE32(base + cur + 4u);
    const uint32_t arg1 = LoadBE32(base + cur + 8u);
    const uint32_t next = LoadBE32(base + cur + 28u);
    ctx.r3.u64 = arg1;
    ctx.r4.u64 = cur;
    ctx.ctr.u64 = fn2;
    cur = next;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_8237E4D0 (crackdown2_recomp.90.cpp:2225, 89L, 14c/10u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8237E4D0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8237E4D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t vtbl0 = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + vtbl0 + 1480u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  bool hit = ((ctx.r3.u32 & 0xFFu) != 0u);
  if (!hit) {
    const uint32_t vtbl1 = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + vtbl1 + 1488u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    hit = ((ctx.r3.u32 & 0xFFu) != 0u);
  }
  if (!hit) {
    const uint32_t vtbl2 = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + vtbl2 + 1496u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    hit = ((ctx.r3.u32 & 0xFFu) != 0u);
  }
  if (hit) {
    const uint32_t vtbl3 = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + vtbl3 + 1468u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_82890318 (crackdown2_recomp.142.cpp:16584, 50L, 14c/10u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82890318) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82890318(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82887E20(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 92u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.s64 = 1;
}

// sub_828B0368 (crackdown2_recomp.241.cpp:14720, 86L, 14c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_828B0368) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_828B0368(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg = ctx.r3.u32;
  if (LoadBE8(base + 0x8380167Bu) == 0u) {
    return;
  }
  uint32_t obj = LoadBE32(base + 0x83801694u);
  if (LoadBE8(base + obj + 437u) == 0u) {
    ctx.r3.u64 = obj;
    ctx.r4.s64 = static_cast<int32_t>(0x82163E20u);
    ctx.r5.s64 = 1;
    ctx.r6.s64 = 0;
    sub_828F2D68(ctx, base);
    ctx.r3.u64 = LoadBE32(base + 0x83801694u);
    ctx.r4.s64 = static_cast<int32_t>(0x82163E34u);
    ctx.r5.s64 = 1;
    ctx.r6.s64 = 0;
    sub_828F2D68(ctx, base);
    obj = LoadBE32(base + 0x83801694u);
  }
  ctx.r3.u64 = obj + 380u;
  ctx.r4.u64 = arg;
  ctx.r5.s64 = 0;
  sub_82886688(ctx, base);
}

// sub_82A6F878 (crackdown2_recomp.202.cpp:19697, 66L, 14c/10u, dir, i64)
REX_HOOK_RAW(sub_82A6F878) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A6F878(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32 + 12u;
  ctx.r3.u64 = item;
  ctx.r4.s64 = 0x618D0000;
  sub_8264DEF0(ctx, base);
  const uint32_t alloc = ctx.r3.u32;
  StoreBE32(base + alloc + 8u, item);
  const uint32_t node = alloc & 0xFFFFFFFEu;
  const uint32_t tail0 = LoadBE32(base + self + 152u);
  StoreBE32(base + node, tail0);
  const uint32_t head = self + 152u;
  const uint32_t tail1 = LoadBE32(base + self + 152u) & 0xFFFFFFFEu;
  StoreBE32(base + tail1, node);
  StoreBE32(base + node + 4u, head | 1u);
  StoreBE32(base + self + 152u, node + 4u);
  ctx.r3.u64 = alloc + 12u;
}

// sub_82AFC0A0 (crackdown2_recomp.154.cpp:21484, 65L, 14c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82AFC0A0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82AFC0A0(ctx, base);
    return;
  }
  const uint32_t stream = ctx.r3.u32;
  uint32_t rem = ctx.r4.u32;
  while (rem != 0u) {
    if (LoadBE32(base + stream + 8u) == 0u) {
      const uint32_t cur_ptr = LoadBE32(base + stream + 4u) & 0xFFFFFFFEu;
      const uint32_t link = LoadBE32(base + cur_ptr);
      const uint32_t next = ((link & 1u) != 0u) ? 0u : ((link & 0xFFFFFFFEu) - 4u);
      StoreBE32(base + stream + 4u, next);
      StoreBE32(base + stream + 8u, LoadBE32(base + next + 8u));
    }
    const uint32_t avail = LoadBE32(base + stream + 8u);
    const uint32_t take = (rem < avail) ? rem : avail;
    StoreBE32(base + stream + 8u, avail - take);
    rem -= take;
  }
  ctx.r4.u64 = 0;
}

// sub_82C3CFC8 (crackdown2_recomp.39.cpp:24998, 94L, 14c/10u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82C3CFC8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C3CFC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t str = ctx.r4.u32;
  const uint32_t old_buf = LoadBE32(base + self + 16u);
  if (old_buf != 0u) {
    ctx.r3.u64 = old_buf;
    ctx.ctr.u64 = LoadBE32(base + 0x83084AACu);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  uint32_t len = 0u;
  while (LoadBE8(base + str + len) != 0u) {
    ++len;
  }
  ctx.r3.u64 = len + 1u;
  sub_82403B10(ctx, base);
  const uint32_t dst = ctx.r3.u32;
  StoreBE32(base + self + 16u, dst);
  for (uint32_t i = 0u;; ++i) {
    const uint8_t ch = LoadBE8(base + str + i);
    StoreBE8(base + dst + i, ch);
    if (ch == 0u) {
      break;
    }
  }
  ctx.r3.u64 = self64;
}

// sub_82C85340 (crackdown2_recomp.178.cpp:24416, 59L, 14c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82C85340) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C85340(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = LoadBE32(base + self + 56u) & 0xBFFFFFFFu;
  StoreBE32(base + self + 56u, flags);
  if ((flags & 0x80000000u) == 0u) {
    return;
  }
  ctx.r3.u64 = self + 8u;
  sub_82C8B9A0(ctx, base);
  if (ctx.r3.s32 < 0) {
    return;
  }
  StoreBE32(base + self + 56u, LoadBE32(base + self + 56u) & 0x7FFFFFFFu);
  ctx.r3.u64 = LoadBE32(base + self + 48u);
  sub_82C79C40(ctx, base);
}

// sub_82E75898 (crackdown2_recomp.21.cpp:29657, 60L, 14c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82E75898) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E75898(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE8(base + self) & 0x10u) != 0u) {
    const uint32_t p = LoadBE32(base + self + 4u);
    if (p != 0u) {
      ctx.r3.u64 = p;
      sub_82D98DC8(ctx, base);
    }
  }
  if (LoadBE32(base + self + 8u) == 0u) {
    const uint32_t p2 = LoadBE32(base + self + 12u);
    if (p2 != 0u) {
      ctx.r3.u64 = p2;
      sub_82DA1F60(ctx, base);
    }
  }
}

// sub_823E3138 (crackdown2_recomp.154.cpp:4357, 61L, 14c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_823E3138) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_823E3138(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  uint32_t val = ctx.r4.u32;
  if (LoadBE32(base + self + 8u) != LoadBE32(base + self + 12u)) {
    val = ((val & 0x000000FFu) << 24) | ((val & 0x0000FF00u) << 8) |
          ((val & 0x00FF0000u) >> 8) | ((val & 0xFF000000u) >> 24);
  }
  StoreBE32(base + frame.sp + 124u, val);
  ctx.r3.u64 = LoadBE32(base + self + 4u);
  ctx.r4.u64 = frame.sp + 124u;
  ctx.r5.s64 = 4;
  ctx.r6.u64 = frame.sp + 80u;
  ctx.r7.s64 = 0;
  sub_82955FC0(ctx, base);
}

// sub_82DD2820 (crackdown2_recomp.167.cpp:29759, 69L, 14c/9u, dir, fp,i64)
REX_HOOK_RAW(sub_82DD2820) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DD2820(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0u);
  ctx.r3.u64 = self + 4u;
  sub_82DAC830(ctx, base);
  ctx.r3.u64 = self + 36u;
  sub_82DACC38(ctx, base);
  StoreBE32(base + self + 68u, 0x00040000u);
  StoreBE8(base + self + 75u, 0u);
  StoreBE32(base + self + 64u, 0u);
  StoreBE32(base + self + 60u, LoadBE32(base + 0x8211499Cu));
  StoreBE16(base + self + 72u, 0u);
  StoreBE8(base + self + 74u, 0u);
  ctx.r3.u64 = self64;
}

// sub_82EF6E78 (crackdown2_recomp.234.cpp:30472, 63L, 14c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82EF6E78) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82EF6E78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + self + 0u, 0x820D37FCu);
  const uint32_t obj = LoadBE32(base + src + 4u);
  StoreBE32(base + self + 4u, obj);
  StoreBE8(base + self + 8u, 0u);
  if (obj != 0u) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = self + 8u;
    ctx.ctr.u64 = LoadBE32(base + vtbl);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = self64;
}

// sub_823CD928 (crackdown2_recomp.115.cpp:4316, 46L, 14c/8u, dir, i64)
REX_HOOK_RAW(sub_823CD928) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_823CD928(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 15u);
  StoreBE8(base + self + 4u, 0u);
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_823CD830(ctx, base);
  ctx.r3.u64 = self64;
}

// ===== Wave 21 Part 2 (45 hooks) =====

// sub_823E3460 (crackdown2_recomp.64.cpp:4724, 99L, 14c/8u, dir, i64)
REX_HOOK_RAW(sub_823E3460) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_823E3460(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t sub_obj = static_cast<uint32_t>(self - 72u);
  const uint32_t vbase0 = LoadBE32(base + static_cast<uint32_t>(self - 84u));
  const uint32_t off0 = LoadBE32(base + static_cast<uint32_t>(vbase0 + 4u));
  StoreBE32(base + static_cast<uint32_t>(off0 + self - 84u), 0x820FA960u);
  StoreBE32(base + sub_obj, 0x820FA928u);
  ctx.r3.u64 = sub_obj;
  sub_823B7DE8(ctx, base);
  ctx.r3.u64 = sub_obj;
  sub_823E55C0(ctx, base);
  const uint32_t vbase1 = LoadBE32(base + static_cast<uint32_t>(self - 84u));
  const uint32_t off1 = LoadBE32(base + static_cast<uint32_t>(vbase1 + 4u));
  StoreBE32(base + static_cast<uint32_t>(off1 + sub_obj - 12u), 0x820FA924u);
  const uint32_t vbase2 = LoadBE32(base + static_cast<uint32_t>(self - 76u));
  const uint32_t off2 = LoadBE32(base + static_cast<uint32_t>(vbase2 + 4u));
  StoreBE32(base + static_cast<uint32_t>(off2 + sub_obj - 4u), 0x8212BD4Cu);
  const uint32_t vbase3 = LoadBE32(base + static_cast<uint32_t>(self - 84u));
  const uint32_t off3 = LoadBE32(base + static_cast<uint32_t>(vbase3 + 4u));
  const uint32_t adj = static_cast<uint32_t>(sub_obj - 4u);
  StoreBE32(base + static_cast<uint32_t>(off3 + adj - 8u), 0x820FA9ECu);
}

// sub_8294C2D8 (crackdown2_recomp.22.cpp:16850, 60L, 14c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8294C2D8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8294C2D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t r3_in = ctx.r3.u64;
  const uint32_t vec = ctx.r4.u32;
  uint64_t new_cap = ctx.r5.u64;
  const uint32_t cur_cap = LoadBE32(base + vec + 4u);
  if (static_cast<uint32_t>(new_cap) > cur_cap) {
    if (static_cast<uint32_t>(new_cap) < 32u) {
      new_cap = 32u;
    }
    ctx.r3.u64 = r3_in;
    ctx.r4.u64 = LoadBE32(base + vec);
    ctx.r5.u64 = cur_cap;
    ctx.r6.u64 = new_cap;
    sub_82945620(ctx, base);
    StoreBE32(base + vec, ctx.r3.u32);
    StoreBE32(base + vec + 4u, static_cast<uint32_t>(new_cap));
  }
  ctx.r3.u64 = LoadBE32(base + vec);
}

// sub_82F15DB8 (crackdown2_recomp.76.cpp:31874, 45L, 14c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82F15DB8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F15DB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t handle = LoadBE32(base + ptr);
  ctx.r3.u64 = handle;
  if (handle != 0u && handle != 0xFFFFFFFFu) {
    sub_82954E58(ctx, base);
    StoreBE32(base + ptr, 0u);
  }
}

// sub_82F2F310 (crackdown2_recomp.149.cpp:31850, 44L, 14c/8u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82F2F310) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F2F310(ctx, base);
    return;
  }
  const uint64_t saved_lr = ctx.lr;
  const uint64_t saved_r31 = ctx.r31.u64;
  ScopedFrame frame(ctx, base, 96);
  StoreBE32(base + static_cast<uint32_t>(frame.saved_r1 - 8u), static_cast<uint32_t>(saved_lr));
  StoreBE64(base + static_cast<uint32_t>(frame.saved_r1 - 16u), saved_r31);
  ctx.r31.u64 = frame.sp;
  const uint32_t hook_fn = LoadBE32(base + 0x83734C68u);
  if (hook_fn != 0u) {
    ctx.ctr.u64 = hook_fn;
    ctx.lr = 0x82F2F344u;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.lr = 0x82F2F354u;
  sub_82F2F2B0(ctx, base);
  ctx.r31.u64 = saved_r31;
  ctx.lr = saved_lr;
}

// sub_824492B8 (crackdown2_recomp.242.cpp:5682, 71L, 14c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_824492B8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_824492B8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self + 4u);
  const uint32_t container = LoadBE32(base + self);
  uint32_t chunk = idx >> 2;
  const uint32_t elem = idx & 3u;
  const uint32_t tbl0 = (container != 0u) ? LoadBE32(base + container) : 0u;
  const uint32_t bias0 = LoadBE32(base + tbl0 + 20u);
  if (bias0 <= chunk) {
    const uint32_t tbl1 = (container != 0u) ? LoadBE32(base + container) : 0u;
    const uint32_t bias1 = LoadBE32(base + tbl1 + 20u);
    chunk = static_cast<uint32_t>(chunk - bias1);
  }
  const uint32_t tbl2 = (container != 0u) ? LoadBE32(base + container) : 0u;
  const uint32_t arr = LoadBE32(base + tbl2 + 16u);
  const uint32_t entry_ptr = LoadBE32(base + static_cast<uint32_t>(arr + (chunk << 2)));
  ctx.r3.u64 = static_cast<uint64_t>(entry_ptr) + static_cast<uint64_t>(elem << 2);
}

// sub_828906D8 (crackdown2_recomp.47.cpp:17566, 47L, 14c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_828906D8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_828906D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82887E20(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE8(base + obj + 624u, 1u);
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82A9A300 (crackdown2_recomp.6.cpp:20180, 111L, 14c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A9A300) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A9A300(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t best = 0u;
  const uint32_t tag = (LoadBE32(base + self + 8u) >> 7) & 0x7Fu;
  if (tag >= 96u && tag <= 102u) {
    best = 1u;
  } else {
    uint32_t node = LoadBE32(base + self);
    while (node != 0u) {
      const uint32_t child = LoadBE32(base + node + 12u);
      const uint32_t ctag = (LoadBE32(base + child + 8u) >> 7) & 0x7Fu;
      uint32_t val;
      if (ctag >= 96u && ctag <= 102u) {
        val = 1u;
      } else {
        const uint32_t extra = (LoadBE32(base + node) >> 28) & 0x3u;
        const uint32_t base_val = (LoadBE32(base + child + 20u) >> 13) & 0x1FFFu;
        val = static_cast<uint32_t>(base_val + extra);
        if (extra == 3u || val > 8191u) {
          val = 8191u;
        }
      }
      if (val > best) {
        best = val;
      }
      node = LoadBE32(base + node + 4u);
    }
  }
  const uint32_t w20 = LoadBE32(base + self + 20u);
  const uint32_t merged = (w20 & ~0x03FFE000u) | ((best << 13) & 0x03FFE000u);
  StoreBE32(base + self + 20u, merged);
}

// sub_82F1B890 (crackdown2_recomp.136.cpp:32214, 18L, 14c/7u, leaf, i64)
REX_HOOK_RAW(sub_82F1B890) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F1B890(ctx, base);
    return;
  }
  const uint32_t off = ctx.r3.u32 << 1;
  const uint32_t tbl = LoadBE32(base + 0x8308D1A8u);
  const uint32_t entry = LoadBE16(base + static_cast<uint32_t>(off + tbl));
  ctx.r3.u64 = entry & 0x8u;
}

// sub_828752A8 (crackdown2_recomp.187.cpp:15545, 64L, 14c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_828752A8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_828752A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t obj = LoadBE32(base + 0x83801614u);
  if (obj != 0u) {
    sub_821E9910(ctx, base);
    if (ctx.r3.s32 == 13) {
      ctx.r3.u64 = obj;
      sub_822CA300(ctx, base);
      const uint32_t res = ctx.r3.u32;
      if (res != 0u) {
        ctx.r3.u64 = LoadBE32(base + res + 588u);
        return;
      }
    }
  }
  ctx.r3.s64 = 0;
}

// sub_826DDFB0 (crackdown2_recomp.191.cpp:11630, 68L, 14c/4u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_826DDFB0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_826DDFB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  uint32_t count = ctx.r5.u32 & 0xFFu;
  const double fval = ctx.f1.f64;
  if (count != 0u) {
    uint32_t ptr = ctx.r3.u32;
    do {
      const uint32_t elem = LoadBE32(base + ptr);
      ctx.r3.u64 = elem;
      if (elem != 0u) {
        ctx.f1.f64 = fval;
        sub_827FB3F8(ctx, base);
      }
      ptr += 4u;
      count -= 1u;
    } while (count != 0u);
  }
}

// sub_8291B140 (crackdown2_recomp.54.cpp:17784, 14L, 14c/4u, dir, i64)
REX_HOOK_RAW(sub_8291B140) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8291B140(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t w48 = LoadBE32(base + self + 48u);
  const uint32_t w32 = LoadBE32(base + self + 32u);
  ctx.r5.u64 = w48 & 0xFFFFF000u;
  ctx.r4.u64 = w32 & 0xFFFFF000u;
  sub_82917A80(ctx, base);
}

// sub_828C2CE8 (crackdown2_recomp.129.cpp:16989, 57L, 14c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_828C2CE8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_828C2CE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  constexpr uint32_t kEntryAddr = 0x83A038DCu;
  if (LoadBE8(base + kEntryAddr + 44u) == 0u) {
    constexpr uint32_t kListAddr = 0x832AE758u;
    StoreBE32(base + frame.sp + 80u, kEntryAddr);
    StoreBE8(base + kEntryAddr + 44u, 1u);
    ctx.r3.u64 = kListAddr + 28u;
    ctx.r4.u64 = frame.sp + 80u;
    sub_82904988(ctx, base);
    StoreBE8(base + kListAddr + 24u, 1u);
  }
}

// sub_82A82318 (crackdown2_recomp.224.cpp:21094, 46L, 14c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A82318) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A82318(ctx, base);
    return;
  }
  uint64_t a = ctx.r3.u64;
  uint64_t b = ctx.r4.u64;
  if ((a & 4u) != 0u && (b & 2u) != 0u) {
    a -= 4u;
  }
  if (((a & b) & 4u) != 0u) {
    a -= 4u;
    b -= 4u;
  }
  if ((a & 1u) != 0u && (b & 2u) != 0u) {
    b -= 2u;
  }
  ctx.r3.u64 = a | b;
}

// sub_8246DED0 (crackdown2_recomp.208.cpp:5363, 65L, 14c/2u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8246DED0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8246DED0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t head = LoadBE32(base + self + 4u);
  uint32_t node = LoadBE32(base + head);
  if (node != head) {
    for (;;) {
      const uint32_t obj = LoadBE32(base + node + 8u);
      const uint32_t vtbl = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 68u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      ctx.r3.u64 = LoadBE32(base + node + 8u);
      sub_8246F9F0(ctx, base);
      const uint32_t cur_head = LoadBE32(base + self + 4u);
      node = LoadBE32(base + node);
      if (node == cur_head) {
        break;
      }
    }
  }
}

// sub_82AFEE90 (crackdown2_recomp.207.cpp:21306, 102L, 14c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82AFEE90) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82AFEE90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t iter = ctx.r4.u32;
  uint32_t node;
  if ((LoadBE32(base + iter + 4u) & 1u) != 0u) {
    node = 0u;
  } else {
    node = static_cast<uint32_t>((LoadBE32(base + iter) & 0xFFFFFFFEu) - 4u);
  }
  const uint32_t count_before = LoadBE32(base + node + 8u);
  const uint32_t count_after = static_cast<uint32_t>(count_before - 1u);
  const uint32_t byte_off = static_cast<uint32_t>((count_before + 1u) << 3);
  const uint32_t slot = static_cast<uint32_t>(node + byte_off);
  const uint32_t k = LoadBE32(base + slot);
  const uint32_t v = LoadBE32(base + slot + 4u);
  StoreBE32(base + node + 8u, count_after);
  StoreBE32(base + out_ptr, k);
  StoreBE32(base + out_ptr + 4u, v);
  if (count_after == 0u) {
    const uint32_t aligned = node & 0xFFFFFFFEu;
    const uint32_t prev = LoadBE32(base + aligned + 4u);
    const uint32_t next = LoadBE32(base + aligned);
    StoreBE32(base + (prev & 0xFFFFFFFEu), next);
    const uint32_t prev2 = LoadBE32(base + aligned + 4u);
    const uint32_t next2 = LoadBE32(base + aligned);
    StoreBE32(base + (next2 & 0xFFFFFFFEu), prev2);
    const uint32_t cap = LoadBE32(base + node + 12u);
    ctx.r3.u64 = iter;
    ctx.r4.u64 = node;
    ctx.r5.u64 = static_cast<uint32_t>((cap + 2u) << 3);
    sub_82A5BF10(ctx, base);
  }
  ctx.r3.u64 = out_ptr;
}

// sub_82B7FCF0 (crackdown2_recomp.120.cpp:21757, 81L, 14c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82B7FCF0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B7FCF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t idx = ctx.r4.u64;
  if ((ctx.r5.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = idx;
    ctx.r4.u64 = LoadBE32(base + 0x832B88ECu);
    sub_82B82A08(ctx, base);
    const uint64_t found_u64 = ctx.r3.u64;
    const int32_t limit = static_cast<int32_t>(LoadBE32(base + self + 16u));
    if (static_cast<int32_t>(found_u64) >= limit) {
      ctx.r3.s64 = 0;
      ctx.r4.u64 = 0x82055000u;
      ctx.r5.u64 = 0x82069EF0u;
      ctx.r6.u64 = 0x82069E98u;
      ctx.r7.s64 = 638;
      sub_82A625A0(ctx, base);
    }
    ctx.r3.u64 = found_u64;
    return;
  }
  const uint32_t tbl = LoadBE32(base + 0x832B88ECu);
  const uint32_t off = static_cast<uint32_t>(static_cast<uint32_t>(idx) << 2);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(off + tbl));
}

// sub_82B88828 (crackdown2_recomp.96.cpp:20181, 39L, 14c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B88828) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B88828(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t target = ctx.r4.s32;
  const uint32_t count = LoadBE8(base + self + 8u);
  uint32_t ptr = self + 23u;
  for (uint32_t i = 0u; i < count; ++i, ptr += 12u) {
    if (static_cast<int32_t>(LoadBE8(base + ptr)) == target) {
      ctx.r3.u64 = i;
      return;
    }
  }
  ctx.r3.s64 = -1;
}

// sub_821D7D00 (crackdown2_recomp.98.cpp:3, 56L, 14c/1u, leaf, fp,i64)
REX_HOOK_RAW(sub_821D7D00) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_821D7D00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 4u, static_cast<uint8_t>(LoadBE8(base + self + 4u) & 0x7Fu));
  StoreBE32(base + self + 8u, 0x82155680u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE8(base + self + 25u, 0u);
  StoreBE32(base + self + 28u, LoadBE32(base + 0x820F7680u));
  StoreBE8(base + self + 26u, 1u);
  StoreBE8(base + self + 27u, static_cast<uint8_t>(LoadBE8(base + self + 27u) & 0x3Fu));
  StoreBE32(base + self, 0x821151CCu);
  StoreBE8(base + self + 32u, 0u);
  StoreBE8(base + self + 24u, 9u);
}

// sub_825A74A8 (crackdown2_recomp.243.cpp:8151, 54L, 14c/1u, leaf, fp,i64)
REX_HOOK_RAW(sub_825A74A8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_825A74A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 4u, static_cast<uint8_t>(LoadBE8(base + self + 4u) & 0x7Fu));
  StoreBE32(base + self + 8u, 0x82155680u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE8(base + self + 25u, 0u);
  StoreBE32(base + self + 28u, LoadBE32(base + 0x820F7680u));
  StoreBE8(base + self + 26u, 1u);
  StoreBE8(base + self + 27u, static_cast<uint8_t>(LoadBE8(base + self + 27u) & 0x3Fu));
  StoreBE32(base + self, 0x82114F04u);
  StoreBE8(base + self + 24u, 10u);
}

// sub_827A41D8 (crackdown2_recomp.168.cpp:14209, 58L, 14c/1u, ind, bctrl,i64)
REX_HOOK_RAW(sub_827A41D8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_827A41D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint64_t obj = ctx.r5.u64;
  const uint64_t arg6 = ctx.r6.u64;
  const uint32_t arr = LoadBE32(base + self + 32u);
  const uint32_t byte_off = static_cast<uint32_t>((idx + (idx << 1)) << 3);
  const uint32_t entry = static_cast<uint32_t>(byte_off + arr);
  StoreBE32(base + entry, static_cast<uint32_t>(obj));
  StoreBE32(base + entry + 4u, static_cast<uint32_t>(arg6));
  const uint32_t vtbl = LoadBE32(base + static_cast<uint32_t>(obj));
  ctx.r3.u64 = obj;
  ctx.r4.u64 = arg6;
  ctx.r5.u64 = entry + 12u;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE32(base + entry + 8u, ctx.r3.u32);
}

// sub_82B18870 (crackdown2_recomp.160.cpp:21066, 57L, 14c/1u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82B18870) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B18870(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t size_arg = ctx.r4.u64;
  const uint32_t fn = LoadBE32(base + self + 184u);
  ctx.r3.u64 = LoadBE32(base + self + 180u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint64_t ptr_u64 = ctx.r3.u64;
  if (static_cast<uint32_t>(ptr_u64) != 0u) {
    ctx.r3.u64 = ptr_u64;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = size_arg;
    sub_82F21F60(ctx, base);
  }
  ctx.r3.u64 = ptr_u64;
}

// sub_82B4FE00 (crackdown2_recomp.238.cpp:20508, 40L, 14c/1u, dir, i64)
REX_HOOK_RAW(sub_82B4FE00) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B4FE00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg = ctx.r4.u64;
  ctx.r3.u64 = arg;
  ctx.r4.u64 = self + 4u;
  sub_82B2AFF0(ctx, base);
  const uint64_t slot = ctx.r3.u64;
  StoreBE32(base + static_cast<uint32_t>(slot), static_cast<uint32_t>(arg));
  ctx.r3.u64 = slot + 4u;
}

// sub_82B75F38 (crackdown2_recomp.222.cpp:23329, 70L, 14c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82B75F38) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B75F38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t val = ctx.r4.u64;
  if (static_cast<uint32_t>(val) == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x820609F8u;
    ctx.r6.u64 = 0x820609A8u;
    ctx.r7.s64 = 1932;
    sub_82A625A0(ctx, base);
  }
  const uint64_t next = static_cast<uint64_t>(LoadBE32(base + self + 20u)) + 1u;
  StoreBE32(base + self + 20u, static_cast<uint32_t>(next));
  ctx.r3.u64 = self;
  ctx.r4.u64 = next;
  ctx.r5.u64 = val;
  sub_82B71FE0(ctx, base);
}

// sub_823E7580 (crackdown2_recomp.232.cpp:4675, 93L, 13c/13u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_823E7580) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_823E7580(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + self + 4u);
  const uint32_t edge_off = LoadBE32(base + self) << 2;
  const uint32_t lengths = LoadBE32(base + obj + 72u);
  if (lengths != 0u) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(edge_off + lengths)));
    return;
  }
  const uint32_t obj2 = LoadBE32(base + self + 4u);
  const uint32_t arr_b = LoadBE32(base + obj2 + 60u);
  const uint32_t arr_a = LoadBE32(base + obj2 + 56u);
  const uint32_t verts = LoadBE32(base + obj2 + 24u);
  const uint32_t ib = LoadBE32(base + static_cast<uint32_t>(arr_b + edge_off));
  const uint32_t ia = LoadBE32(base + static_cast<uint32_t>(arr_a + edge_off));
  const uint32_t vb = static_cast<uint32_t>(verts + static_cast<uint32_t>((ib + (ib << 2)) << 2));
  const uint32_t va = static_cast<uint32_t>(verts + static_cast<uint32_t>((ia + (ia << 2)) << 2));
  const double dx = static_cast<double>(static_cast<float>(
      static_cast<double>(LoadBEF32(base + vb + 4u)) - static_cast<double>(LoadBEF32(base + va + 4u))));
  const double dy = static_cast<double>(static_cast<float>(
      static_cast<double>(LoadBEF32(base + vb + 8u)) - static_cast<double>(LoadBEF32(base + va + 8u))));
  const double dz = static_cast<double>(static_cast<float>(
      static_cast<double>(LoadBEF32(base + vb + 12u)) - static_cast<double>(LoadBEF32(base + va + 12u))));
  const double s0 = static_cast<double>(static_cast<float>(dx * dx));
  const double s1 = static_cast<double>(static_cast<float>(std::fma(dy, dy, s0)));
  const double s2 = static_cast<double>(static_cast<float>(std::fma(dz, dz, s1)));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(std::sqrt(s2)));
}

// sub_82459498 (crackdown2_recomp.188.cpp:5880, 119L, 13c/13u, dir, i64,carry)
REX_HOOK_RAW(sub_82459498) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82459498(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + self + 924u);
  StoreBE32(base + self, 0x82102D28u);
  StoreBE32(base + self + 16u, 0x82102DC8u);
  StoreBE32(base + self + 576u, 0x821057F8u);
  StoreBE32(base + self + 584u, 0x82102E28u);
  StoreBE32(base + self + 608u, 0x82104564u);
  if (p0 != 0u) {
    ctx.r3.u64 = p0;
    sub_8264DCF8(ctx, base);
    StoreBE32(base + self + 924u, 0u);
  }
  const uint32_t p1 = LoadBE32(base + self + 928u);
  if (p1 != 0u) {
    ctx.r3.u64 = p1;
    sub_8264DCF8(ctx, base);
    StoreBE32(base + self + 928u, 0u);
  }
  const uint32_t p2 = LoadBE32(base + self + 932u);
  if (p2 != 0u) {
    ctx.r3.u64 = p2;
    sub_8264DCF8(ctx, base);
    StoreBE32(base + self + 932u, 0u);
  }
  ctx.r3.u64 = self + 904u;
  sub_82886178(ctx, base);
  ctx.r3.u64 = self + 880u;
  sub_82470DA8(ctx, base);
  ctx.r3.u64 = self + 864u;
  sub_82470DA8(ctx, base);
  ctx.r3.u64 = self;
  sub_8245A8D0(ctx, base);
}

// sub_8282D950 (crackdown2_recomp.243.cpp:14301, 191L, 13c/13u, leaf, i64,carry)
REX_HOOK_RAW(sub_8282D950) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8282D950(ctx, base);
    return;
  }
  constexpr uint32_t kBitstreamAddr = 0x832A6D90u;
  const uint32_t self = ctx.r3.u32;
  const uint32_t val_in = ctx.r4.u32;
  if (LoadBE8(base + self + 139u) == 1u) {
    const uint32_t base_ptr = LoadBE32(base + self + 48u);
    const uint32_t nbits = LoadBE8(base + self + 134u);
    const uint32_t flags0 = LoadBE32(base + self + 144u);
    const uint32_t mask_shift = static_cast<uint32_t>(32u - nbits);
    const uint32_t extra_off = LoadBE32(base + self + 16u);
    const uint32_t elem_off = static_cast<uint32_t>((val_in + (val_in << 2)) << 2);
    const uint32_t masked_val = PpcSrw(PpcSlw(val_in, mask_shift), mask_shift);
    const uint32_t elem_ptr = static_cast<uint32_t>(elem_off + base_ptr);
    const uint32_t flags1 = (LoadBE8(base + elem_ptr + 18u) & 0x20u) | flags0;
    StoreBE32(base + self + 144u, flags1);
    const uint32_t flags2 =
        (LoadBE8(base + static_cast<uint32_t>(extra_off + elem_ptr)) & 0x20u) | flags1;
    StoreBE32(base + self + 144u, flags2);
    const uint32_t buf0 = LoadBE32(base + kBitstreamAddr);
    const uint32_t bitpos = LoadBE32(base + kBitstreamAddr + 4u);
    StoreBE32(base + kBitstreamAddr + 4u, static_cast<uint32_t>(bitpos + nbits));
    const uint32_t bit_off = bitpos & 0x1Fu;
    const uint32_t word_off = (bitpos >> 3) & 0x1FFFFFFCu;
    const uint32_t hi_shift = static_cast<uint32_t>(32u - bit_off);
    const uint32_t word_addr = static_cast<uint32_t>(word_off + buf0);
    StoreBE32(base + word_addr, PpcSlw(masked_val, bit_off) | LoadBE32(base + word_addr));
    const uint32_t hi_bits = PpcSrw(masked_val, hi_shift);
    const uint32_t buf1 = LoadBE32(base + kBitstreamAddr);
    StoreBE32(base + static_cast<uint32_t>(word_off + buf1 + 4u), hi_bits);
    return;
  }
  const uint32_t prev_idx = LoadBE8(base + self + 141u);
  const int32_t zeros = static_cast<int32_t>(val_in - prev_idx);
  if (zeros > 0) {
    for (uint32_t i = 0u; i < static_cast<uint32_t>(zeros); ++i) {
      const uint32_t bitpos = LoadBE32(base + kBitstreamAddr + 4u);
      const uint32_t buf0 = LoadBE32(base + kBitstreamAddr);
      StoreBE32(base + kBitstreamAddr + 4u, static_cast<uint32_t>(bitpos + 1u));
      const uint32_t word_off = (bitpos >> 3) & 0x1FFFFFFCu;
      const uint32_t word_addr = static_cast<uint32_t>(word_off + buf0);
      StoreBE32(base + word_addr, LoadBE32(base + word_addr));
      const uint32_t buf1 = LoadBE32(base + kBitstreamAddr);
      StoreBE32(base + static_cast<uint32_t>(word_off + buf1 + 4u), 0u);
    }
  }
  const uint32_t bitpos = LoadBE32(base + kBitstreamAddr + 4u);
  const uint32_t buf0 = LoadBE32(base + kBitstreamAddr);
  const uint32_t bit_off = bitpos & 0x1Fu;
  StoreBE32(base + kBitstreamAddr + 4u, static_cast<uint32_t>(bitpos + 1u));
  const uint32_t word_off = (bitpos >> 3) & 0x1FFFFFFCu;
  const uint32_t hi_shift = static_cast<uint32_t>(32u - bit_off);
  const uint32_t word_addr = static_cast<uint32_t>(word_off + buf0);
  StoreBE32(base + word_addr, PpcSlw(1u, bit_off) | LoadBE32(base + word_addr));
  const uint32_t hi_bits = PpcSrw(1u, hi_shift);
  const uint32_t buf1 = LoadBE32(base + kBitstreamAddr);
  StoreBE32(base + static_cast<uint32_t>(word_off + buf1 + 4u), hi_bits);
  StoreBE8(base + self + 141u, static_cast<uint8_t>(val_in + 1u));
}

// sub_8282DAB8 (crackdown2_recomp.4.cpp:15725, 106L, 13c/13u, dir, i64,carry)
REX_HOOK_RAW(sub_8282DAB8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8282DAB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr int64_t kSentinel = -236463187;  // 0xF1E7DBAD sign-extended
  const uint32_t self = ctx.r3.u32;
  const uint64_t ret_ok = ctx.r4.u64;
  const uint32_t mode = LoadBE8(base + self + 139u);
  const uint32_t cur = LoadBE32(base + self + 36u);
  if (mode == 1u) {
    const uint32_t nbits = LoadBE8(base + self + 134u);
    const uint32_t limit = LoadBE32(base + self + 40u);
    const uint32_t next = static_cast<uint32_t>(cur + nbits);
    if (next > limit) {
      StoreBE32(base + self + 36u, next);
      ctx.r3.s64 = kSentinel;
      return;
    }
    ctx.r3.u64 = self + 32u;
    ctx.r4.u64 = nbits;
    sub_828187C8(ctx, base);
    return;
  }
  const uint32_t prev = LoadBE8(base + self + 141u);
  const uint32_t limit = LoadBE32(base + self + 40u);
  const uint32_t next = static_cast<uint32_t>(cur + 1u);
  StoreBE8(base + self + 141u, static_cast<uint8_t>(prev + 1u));
  if (next > limit) {
    ctx.r3.s64 = kSentinel;
    return;
  }
  ctx.r3.u64 = self + 32u;
  ctx.r4.s64 = 1;
  sub_828187C8(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.s64 = kSentinel;
    return;
  }
  ctx.r3.u64 = ret_ok;
}

// sub_82D64840 (crackdown2_recomp.251.cpp:28674, 80L, 13c/13u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D64840) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D64840(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t hr = LoadBE32(base + ptr);
  if (hr == 0u || hr == 0x8007000Eu || hr == 0x80004001u) {
    return;
  }
  if (((hr >> 16) & 0x1FFFu) == 2198u) {
    return;
  }
  const uint32_t diff = static_cast<uint32_t>(hr - 0x88780078u);
  if (diff == 0u || diff == 30u || diff == 0x000FFF89u) {
    StoreBE32(base + ptr, 0x88960004u);
    return;
  }
  if (diff == 0x001EFF89u) {
    StoreBE32(base + ptr, 0x88960003u);
  }
}

// sub_82D98E88 (crackdown2_recomp.4.cpp:28755, 84L, 13c/13u, dir, i64,carry)
REX_HOOK_RAW(sub_82D98E88) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D98E88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t block = LoadBE32(base + self + 8u);
  if (block == 0u) {
    StoreBE32(base + frame.sp + 80u, 2u);
    ctx.r3.u64 = self;
    ctx.r4.s64 = 8;
    ctx.r5.u64 = frame.sp + 80u;
    sub_82D98958(ctx, base);
    const uint32_t alloc = ctx.r3.u32;
    if (alloc != 0u) {
      StoreBE32(base + alloc + 4u, self);
      StoreBE32(base + alloc, 1u);
      block = alloc;
    } else {
      block = 0u;
    }
    StoreBE32(base + self + 8u, block);
    if (block == 0u) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  const uint32_t cur = LoadBE32(base + self + 8u);
  StoreBE32(base + cur, static_cast<uint32_t>(LoadBE32(base + cur) + 1u));
  ctx.r3.u64 = LoadBE32(base + self + 8u);
}

// sub_82F18E08 (crackdown2_recomp.141.cpp:32937, 8L, 13c/13u, dir, i64)
REX_HOOK_RAW(sub_82F18E08) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F18E08(ctx, base);
    return;
  }
  ctx.r5.s64 = 64;
  sub_82F18C98(ctx, base);
}

// sub_82226910 (crackdown2_recomp.13.cpp:378, 123L, 13c/12u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82226910) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82226910(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p304 = LoadBE32(base + self + 304u);
  if ((LoadBE8(base + p304 + 10261u) & 0x40u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t p1436 = LoadBE32(base + self + 1436u);
  if (p1436 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t target = static_cast<uint32_t>(p1436 - 28u);
  if (target == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl48 = LoadBE32(base + target + 48u);
  ctx.r3.u64 = target + 48u;
  ctx.r4.u64 = LoadBE32(base + 0x83838A44u);
  ctx.ctr.u64 = LoadBE32(base + vtbl48 + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl0a = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + vtbl0a + 1576u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl0b = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + vtbl0b + 1568u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0u) ? 1u : 0u;
}

// sub_82257180 (crackdown2_recomp.115.cpp:805, 52L, 13c/12u, ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82257180) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82257180(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t p = LoadBE32(base + ctx.r3.u32 + 136u);
  const uint32_t target = (p != 0u) ? static_cast<uint32_t>(p - 28u) : 0u;
  const uint32_t vtbl = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 752u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const double scale = static_cast<double>(LoadBEF32(base + 0x820F8F64u));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f1.f64 * scale));
}

// sub_82602708 (crackdown2_recomp.68.cpp:9595, 81L, 13c/12u, leaf, i64,carry)
REX_HOOK_RAW(sub_82602708) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82602708(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 26u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t p0 = LoadBE32(base + self + 120u);
  if (p0 == 0u || static_cast<uint32_t>(p0 - 28u) == 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t p1 = LoadBE32(base + self + 120u);
  if (p1 != 0u && static_cast<uint32_t>(p1 - 28u) != 0u &&
      LoadBE8(base + self + 48u) != 0u && LoadBE8(base + self + 49u) != 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t p2 = LoadBE32(base + self + 120u);
  if (p2 != 0u && static_cast<uint32_t>(p2 - 28u) != 0u &&
      LoadBE8(base + self + 48u) == 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82953838 (crackdown2_recomp.111.cpp:17825, 22L, 13c/12u, dir, i64)
REX_HOOK_RAW(sub_82953838) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82953838(ctx, base);
    return;
  }
  const uint32_t r9 = LoadBE32(base + ctx.r3.u32 + 12u);
  const uint64_t r10 = static_cast<uint64_t>((ctx.r5.u32 << 9) & 0xFFFFFE00u) | ctx.r6.u64;
  const uint64_t r8 =
      static_cast<uint64_t>((static_cast<uint32_t>(r10) << 9) & 0xFFFFFE00u) | ctx.r7.u64;
  const uint64_t r4 =
      static_cast<uint64_t>((static_cast<uint32_t>(r8) << 6) & 0xFFFFFFC0u) | ctx.r4.u64;
  ctx.r5.u64 = LoadBE32(base + r9 + 8u);
  ctx.r4.u64 = r4;
  sub_82953748(ctx, base);
}

// sub_82AA13E0 (crackdown2_recomp.128.cpp:20632, 70L, 13c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_82AA13E0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82AA13E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t alloc_ctx = ctx.r4.u64;
  uint32_t link_ptr = ctx.r3.u32 + 4u;
  uint32_t node = LoadBE32(base + link_ptr);
  while (node != 0u) {
    if (LoadBE32(base + node + 16u) == 0u) {
      StoreBE32(base + link_ptr, LoadBE32(base + node + 8u));
      ctx.r3.u64 = alloc_ctx;
      ctx.r4.u64 = node;
      ctx.r5.s64 = 20;
      ctx.r6.s64 = 26;
      sub_82A6F600(ctx, base);
    } else {
      link_ptr = node + 8u;
    }
    node = LoadBE32(base + link_ptr);
  }
}

// sub_82E52248 (crackdown2_recomp.15.cpp:30411, 48L, 13c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_82E52248) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E52248(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  if (ctx.r4.u32 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE32(base + frame.sp + 84u, ctx.r6.u32);
  StoreBE32(base + frame.sp + 88u, ctx.r7.u32);
  StoreBE32(base + frame.sp + 80u, 0x820CB884u);
  ctx.r6.u64 = frame.sp + 80u;
  sub_82E51B88(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82F18058 (crackdown2_recomp.231.cpp:31536, 127L, 13c/12u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82F18058) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F18058(ctx, base);
    return;
  }
  constexpr uint32_t kTbl = 0x8308C900u;
  const double x_in = ctx.f1.f64;
  uint64_t x_bits = 0u;
  std::memcpy(&x_bits, &x_in, sizeof(x_bits));
  const uint64_t abs_bits = x_bits & ~0x8000000000000000ULL;
  double f0 = 0.0;
  std::memcpy(&f0, &abs_bits, sizeof(f0));
  const double f13 = static_cast<double>(LoadBEF32(base + kTbl + 176u));
  bool done = false;
  int32_t region = 0;
  if (f0 > f13) {
    const double hi = LoadBEF64(base + kTbl + 48u);
    if (f0 > hi) {
      f0 = LoadBEF64(base + kTbl + 8u);
      done = true;
    } else {
      region = 2;
      f0 = f13 / f0;
    }
  }
  if (!done) {
    const double cut = LoadBEF64(base + kTbl + 24u);
    if (f0 > cut) {
      const double c40 = LoadBEF64(base + kTbl + 40u);
      region += 1;
      const double denom = c40 + f0;
      f0 = std::fma(c40, f0, -f13) / denom;
    }
    const double f5 = f0 * f0;
    double num = std::fma(LoadBEF64(base + kTbl + 80u), f5, LoadBEF64(base + kTbl + 72u));
    double den = LoadBEF64(base + kTbl + 112u) + f5;
    num = std::fma(num, f5, LoadBEF64(base + kTbl + 64u));
    den = std::fma(den, f5, LoadBEF64(base + kTbl + 104u));
    num = std::fma(num, f5, LoadBEF64(base + kTbl + 56u));
    den = std::fma(den, f5, LoadBEF64(base + kTbl + 96u));
    num = num * f5;
    den = std::fma(den, f5, LoadBEF64(base + kTbl + 88u));
    num = num * f0;
    num = num / den;
    f0 = num + f0;
    if (region > 1) {
      uint64_t b = 0u;
      std::memcpy(&b, &f0, sizeof(b));
      b ^= 0x8000000000000000ULL;
      std::memcpy(&f0, &b, sizeof(f0));
    }
    const uint32_t tbl_off = (static_cast<uint32_t>(region) << 3) & 0xFFFFFFF8u;
    f0 = LoadBEF64(base + kTbl + 128u + tbl_off) + f0;
  }
  if (abs_bits == 0u) {
    return;
  }
  uint64_t f0_bits = 0u;
  std::memcpy(&f0_bits, &f0, sizeof(f0_bits));
  const uint64_t neg_bits = f0_bits ^ 0x8000000000000000ULL;
  double neg_f0 = 0.0;
  std::memcpy(&neg_f0, &neg_bits, sizeof(neg_f0));
  ctx.f1.f64 = (x_in >= 0.0) ? f0 : neg_f0;
}

// sub_82F23208 (crackdown2_recomp.110.cpp:33831, 62L, 13c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_82F23208) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F23208(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  StoreBE32(base + frame.sp + 80u, 0u);
  ctx.r5.u64 = frame.sp + 80u;
  sub_82F33220(ctx, base);
  const uint64_t ret_u64 = ctx.r3.u64;
  if (static_cast<int32_t>(ret_u64) == 0 &&
      static_cast<int32_t>(LoadBE32(base + frame.sp + 80u)) != 0) {
    sub_82F1EB18(ctx, base);
    if (ctx.r3.u32 != 0u) {
      sub_82F1EB18(ctx, base);
      StoreBE32(base + ctx.r3.u32, LoadBE32(base + frame.sp + 80u));
    }
  }
  ctx.r3.u64 = ret_u64;
}

// sub_8255DBC8 (crackdown2_recomp.167.cpp:8138, 127L, 13c/11u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_8255DBC8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8255DBC8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const double x = ctx.f1.f64;
  const uint32_t idx_in = ctx.r5.u32;
  const uint32_t mul3 = static_cast<uint32_t>(idx_in + (idx_in << 1));
  uint32_t ptr = static_cast<uint32_t>(self + (mul3 << 3) + 484u);
  const double f0_init = static_cast<double>(LoadBEF32(base + 0x830C1518u));
  double f12 = f0_init;
  double f11 = f0_init;
  double f10 = f0_init;
  double f0 = f0_init;
  int32_t i = 0;
  bool found = false;
  do {
    const double knot = static_cast<double>(LoadBEF32(base + ptr));
    if (!(x > knot)) {
      found = true;
      break;
    }
    i += 1;
    f12 = knot;
    ptr += 4u;
  } while (i < 6);
  if (found) {
    const uint32_t base_idx = static_cast<uint32_t>((mul3 << 1) + static_cast<uint32_t>(i));
    const uint32_t off11 = static_cast<uint32_t>((base_idx + 121u) << 2);
    const uint32_t off10 = static_cast<uint32_t>((base_idx + 49u) << 2);
    const uint32_t off0 = static_cast<uint32_t>((base_idx + 85u) << 2);
    f11 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(off11 + self)));
    f10 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(off10 + self)));
    f0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(off0 + self)));
  }
  if (i == 6) {
    const uint32_t m = static_cast<uint32_t>(idx_in + 15u);
    const uint32_t m3 = static_cast<uint32_t>(m + (m << 1));
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>((m3 << 3) + self)));
    return;
  }
  const double dx = static_cast<double>(static_cast<float>(f11 - f12));
  const double eps = static_cast<double>(LoadBEF32(base + 0x820E9B9Cu));
  if (dx > eps) {
    const double num = static_cast<double>(static_cast<float>(x - f12));
    const double dy = static_cast<double>(static_cast<float>(f0 - f10));
    const double t = static_cast<double>(static_cast<float>(num / dx));
    ctx.f1.f64 = static_cast<double>(static_cast<float>(std::fma(t, dy, f10)));
    return;
  }
  ctx.f1.f64 = f10;
}

// sub_8291B5A8 (crackdown2_recomp.248.cpp:17515, 87L, 13c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_8291B5A8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8291B5A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  if ((LoadBE32(base + self) & 0x40000000u) != 0u) {
    const uint32_t w28 = LoadBE32(base + self + 28u);
    ctx.r3.u64 = LoadBE32(base + self + 24u);
    ctx.r4.u64 = (w28 >> 28) & 0xFu;
    ctx.r5.u64 = out_ptr;
    sub_8291A028(ctx, base);
  } else {
    const uint32_t w40 = LoadBE32(base + self + 40u);
    StoreBE32(base + out_ptr + 8u, 0u);
    StoreBE32(base + out_ptr + 12u, 0u);
    StoreBE32(base + out_ptr + 20u, 0u);
    StoreBE32(base + out_ptr, w40);
    const uint32_t w36a = LoadBE32(base + self + 36u);
    StoreBE32(base + out_ptr + 24u, ((w36a >> 18) & 0x3FFFu) + 1u);
    const uint32_t w36b = LoadBE32(base + self + 36u);
    StoreBE32(base + out_ptr + 28u, ((w36b >> 3) & 0x7FFFu) + 1u);
    StoreBE32(base + out_ptr + 16u, LoadBE16(base + self + 24u) & 0x3u);
  }
  StoreBE32(base + out_ptr + 4u, 4u);
}

// sub_829B4CF0 (crackdown2_recomp.11.cpp:16087, 44L, 13c/11u, leaf, i64)
REX_HOOK_RAW(sub_829B4CF0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829B4CF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4_val = ctx.r4.u32;
  const uint32_t r5_val = ctx.r5.u32;
  const uint32_t src = ctx.r6.u32;
  StoreBE32(base + self + 16u, r4_val);
  StoreBE32(base + self + 24u, r5_val);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 4u, 15u);
  StoreBE32(base + self, 0x8202D830u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE64(base + self + 32u, LoadBE64(base + src));
  StoreBE64(base + self + 40u, LoadBE64(base + src + 8u));
  StoreBE64(base + self + 48u, LoadBE64(base + src + 16u));
  StoreBE64(base + self + 56u, LoadBE64(base + src + 24u));
}

// sub_82233300 (crackdown2_recomp.14.cpp:569, 52L, 13c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82233300) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82233300(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t w0 = LoadBE32(base + self + 12024u);
  const uint32_t w1 = LoadBE32(base + self + 12028u);
  w0 = (w0 & ~0x001F0000u) | ((ctx.r4.u32 << 16) & 0x001F0000u);
  StoreBE32(base + self + 12024u, w0);
  if ((w1 & 0x80000000u) == 0u || (w1 & 0x40000000u) == 0u) {
    return;
  }
  StoreBE32(base + self + 10552u, w0);
  StoreBE32(base + self + 10584u, w0);
  StoreBE32(base + self + 10588u, w0);
  StoreBE32(base + self + 10592u, w0);
  StoreBE64(base + self + 16u, LoadBE64(base + self + 16u) | 1024ULL | 4ULL | 2ULL | 1ULL);
}

// sub_823865A0 (crackdown2_recomp.12.cpp:3278, 77L, 13c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_823865A0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_823865A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t end_ptr = LoadBE32(base + self + 56u);
  uint32_t cur_ptr = LoadBE32(base + self + 48u);
  if (cur_ptr > end_ptr) {
    ctx.r3.u64 = self;
    sub_8235BC58(ctx, base);
    cur_ptr = ctx.r3.u32;
  }
  cur_ptr = static_cast<uint32_t>(cur_ptr + 4u);
  StoreBE32(base + cur_ptr, 1480u);
  cur_ptr = static_cast<uint32_t>(cur_ptr + 4u);
  StoreBE32(base + cur_ptr, 131072u);
  StoreBE32(base + self + 48u, cur_ptr);
  const uint32_t arg4 = LoadBE32(base + self + 10908u);
  if (arg4 != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg4;
    ctx.r5.s64 = 4;
    ctx.r6.s64 = 0;
    sub_829196A8(ctx, base);
  }
  const volatile uint8_t* busy_ptr = base + self + 11012u;
  while ((busy_ptr[0] | busy_ptr[1] | busy_ptr[2] | busy_ptr[3]) != 0u) {
    std::atomic_thread_fence(std::memory_order_acquire);
  }
}

// sub_82546320 (crackdown2_recomp.165.cpp:6525, 73L, 13c/10u, dir+ind, bctrl,fp,i64)
REX_HOOK_RAW(sub_82546320) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82546320(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t out_vec = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint64_t arg5 = ctx.r5.u64;
  const uint32_t zero_bits = LoadBE32(base + 0x820F7680u);
  const uint32_t vtbl = LoadBE32(base + obj);
  const uint32_t fn = LoadBE32(base + vtbl + 1312u);
  StoreBE32(base + out_vec, zero_bits);
  StoreBE32(base + out_vec + 4u, zero_bits);
  StoreBE32(base + out_vec + 8u, zero_bits);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.s64 = ctx.r3.s64 + 192;
  ctx.r4.u64 = out_vec;
  ctx.r5.u64 = frame.sp + 80u;
  ctx.r6.u64 = arg5;
  sub_8239EBA0(ctx, base);
  ctx.r3.u64 = out_vec;
}

// sub_82750240 (crackdown2_recomp.115.cpp:12702, 91L, 13c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82750240) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82750240(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  constexpr uint32_t kMapAddr = 0x8384C424u;
  const uint32_t key = ctx.r3.u32;
  StoreBE32(base + frame.sp + 132u, key);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = kMapAddr + 36u;
  ctx.r5.u64 = frame.sp + 132u;
  sub_827513F0(ctx, base);
  uint32_t sentinel = LoadBE32(base + kMapAddr + 40u);
  const uint32_t iter = LoadBE32(base + frame.sp + 80u);
  uint32_t slot_ptr;
  if (iter == sentinel) {
    StoreBE32(base + frame.sp + 84u, sentinel);
    slot_ptr = frame.sp + 84u;
  } else {
    ctx.r3.u64 = key;
    ctx.r4.u64 = LoadBE32(base + iter + 12u);
    sub_82F1BD60(ctx, base);
    sentinel = LoadBE32(base + kMapAddr + 40u);
    if (ctx.r3.s32 < 0) {
      StoreBE32(base + frame.sp + 84u, sentinel);
      slot_ptr = frame.sp + 84u;
    } else {
      slot_ptr = frame.sp + 80u;
    }
  }
  const uint32_t found = LoadBE32(base + slot_ptr);
  ctx.r3.u64 = (found == sentinel) ? 0u : LoadBE32(base + found + 16u);
}

// ===== Wave 21 Part 3 (45 hooks) =====

// sub_82953FD0 (crackdown2_recomp.214.cpp:18186, 78L, 13c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82953FD0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82953FD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint64_t item_r4 = ctx.r4.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  sub_82953A20(ctx, base);
  if (LoadBE32(base + item) == 11u) {
    if (LoadBE32(base + item + 12u) != LoadBE32(base + item + 16u)) {
      const uint32_t val = LoadBE32(base + item + 4u);
      const int32_t limit = static_cast<int32_t>(LoadBE32(base + self + 52u));
      ctx.r3.u64 = self_r3;
      ctx.r4.u64 = item_r4;
      ctx.r5.u64 = val;
      if (static_cast<int32_t>(val) < limit) {
        sub_82953F28(ctx, base);
      } else {
        sub_82953DC8(ctx, base);
      }
    }
  } else {
    ctx.r3.u64 = self_r3;
    ctx.r4.u64 = item_r4;
    sub_82953F28(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + item + 4u);
}

// sub_82B74C08 (crackdown2_recomp.121.cpp:22453, 42L, 13c/10u, dir, i64)
REX_HOOK_RAW(sub_82B74C08) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B74C08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t obj = ctx.r3.u32;
  const uint64_t dst_r4 = ctx.r4.u64;
  const uint32_t dst = ctx.r4.u32;
  ctx.r3.u64 = dst_r4;
  ctx.r4.u64 = LoadBE32(base + obj + 112u);
  sub_82B6F4F0(ctx, base);
  StoreBE32(base + dst + 948u, obj);
}

// sub_82C39E30 (crackdown2_recomp.110.cpp:26129, 32L, 13c/10u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82C39E30) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C39E30(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self + 160u);
  if (static_cast<uint32_t>(idx + 1u) < count) {
    const uint32_t arr = LoadBE32(base + self + 156u);
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + arr + (idx << 2)));
  } else {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8207FA68u));
  }
}

// sub_82D4FCB8 (crackdown2_recomp.180.cpp:27717, 8L, 13c/10u, dir, i64)
REX_HOOK_RAW(sub_82D4FCB8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D4FCB8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 16032u);
  sub_82932608(ctx, base);
}

// sub_82E050F0 (crackdown2_recomp.90.cpp:28089, 81L, 13c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82E050F0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E050F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint64_t flag_r4 = ctx.r4.u64;
  const uint32_t self = ctx.r3.u32;
  const uint8_t new_byte = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  const uint16_t flags = LoadBE16(base + self + 42u);
  if ((flags & 0x0800u) != 0) {
    const uint8_t cur_bit = LoadBE8(base + self + 40u) & 1u;
    if (cur_bit != new_byte) {
      ctx.r3.u64 = self_r3;
      ctx.r4.u64 = flag_r4;
      sub_82E04D08(ctx, base);
    }
  }
  uint8_t b = LoadBE8(base + self + 40u);
  b = (new_byte != 0) ? static_cast<uint8_t>(b | 1u) : static_cast<uint8_t>(b & 0xFEu);
  StoreBE8(base + self + 40u, b);
  StoreBE16(base + self + 42u, static_cast<uint16_t>(LoadBE16(base + self + 42u) | 16u));
}

// sub_82EFEB40 (crackdown2_recomp.72.cpp:31881, 14L, 13c/10u, leaf, i64)
REX_HOOK_RAW(sub_82EFEB40) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82EFEB40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self + 384u);
  StoreBE32(base + self + idx * 24u + 8u, ctx.r4.u32);
}

// sub_82F47918 (crackdown2_recomp.54.cpp:32582, 10L, 13c/10u, dir, i64)
REX_HOOK_RAW(sub_82F47918) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F47918(ctx, base);
    return;
  }
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = 0;
  sub_82F21F60(ctx, base);
}

// sub_8273BFA8 (crackdown2_recomp.224.cpp:13000, 89L, 13c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8273BFA8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8273BFA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self_r3;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1484u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  bool trigger = ((ctx.r3.u32 & 0xFFu) != 0);
  if (!trigger) {
    vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self_r3;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 1492u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    trigger = ((ctx.r3.u32 & 0xFFu) != 0);
  }
  if (!trigger) {
    vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self_r3;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 1496u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    trigger = ((ctx.r3.u32 & 0xFFu) != 0);
  }
  if (trigger) {
    vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self_r3;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 1464u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_82DB2DB8 (crackdown2_recomp.10.cpp:27565, 101L, 13c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB2DB8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DB2DB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t out_start = ctx.r3.u32;
  uint32_t out = out_start;
  int32_t max_chars = ctx.r5.s32;
  StoreBE32(base + frame.sp + 124u, ctx.r4.u32);
  if (max_chars == -1) {
    for (;;) {
      ctx.r3.u64 = frame.sp + 124u;
      sub_82DB2808(ctx, base);
      uint32_t ch = ctx.r3.u32;
      if (ch == 0) {
        break;
      }
      if (ch >= 65535u) {
        ch = 65533u;
      }
      StoreBE16(base + out, static_cast<uint16_t>(ch));
      out += 2u;
    }
  } else {
    while (max_chars > 0) {
      ctx.r3.u64 = frame.sp + 124u;
      sub_82DB2808(ctx, base);
      uint32_t ch = ctx.r3.u32;
      --max_chars;
      if (ch == 0) {
        break;
      }
      if (ch >= 65535u) {
        ch = 65533u;
      }
      StoreBE16(base + out, static_cast<uint16_t>(ch));
      out += 2u;
    }
  }
  StoreBE16(base + out, 0);
  ctx.r3.s64 = static_cast<int64_t>(static_cast<int32_t>(PpcSraw(out - out_start, 1)));
}

// sub_82DBF8A8 (crackdown2_recomp.70.cpp:27916, 59L, 13c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DBF8A8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DBF8A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t lhs = ctx.r3.u32;
  const uint32_t rhs = ctx.r4.u32;
  const uint32_t r_obj = LoadBE32(base + rhs);
  if (LoadBE32(base + r_obj + 4u) == 0) {
    ctx.r3.u64 = r_obj;
    sub_8235ADC0(ctx, base);
  }
  const uint32_t r_val = LoadBE32(base + LoadBE32(base + rhs) + 4u);
  const uint32_t l_val = LoadBE32(base + LoadBE32(base + lhs) + 4u);
  const uint32_t diff = r_val - l_val;
  const uint32_t lz = (diff == 0) ? 32u : static_cast<uint32_t>(__builtin_clz(diff));
  ctx.r3.u64 = (lz >> 5) & 1u;
}

// sub_82DC0590 (crackdown2_recomp.147.cpp:28712, 14L, 13c/9u, leaf, i64)
REX_HOOK_RAW(sub_82DC0590) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DC0590(ctx, base);
    return;
  }
  const uint32_t inner = LoadBE32(base + ctx.r3.u32 + 116u);
  const uint32_t vtbl = LoadBE32(base + inner);
  ctx.r3.u64 = inner;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 148u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82DD5608 (crackdown2_recomp.16.cpp:30591, 42L, 13c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DD5608) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DD5608(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (static_cast<int32_t>(LoadBE32(base + self + 424u)) < 0 &&
      (LoadBE32(base + self + 140u) & 0x10u) != 0) {
    uint32_t target = LoadBE32(base + self + 432u);
    if (target == 0) {
      target = LoadBE32(base + self + 108u);
    }
    if (target != 0) {
      ctx.r3.u64 = target;
      sub_82DD48F8(ctx, base);
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82DBFC50 (crackdown2_recomp.154.cpp:29023, 12L, 13c/8u, leaf, i64)
REX_HOOK_RAW(sub_82DBFC50) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DBFC50(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82E07E58 (crackdown2_recomp.201.cpp:27146, 123L, 13c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82E07E58) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E07E58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg_r4 = ctx.r4.u64;
  const uint64_t arg_r5 = ctx.r5.u64;
  const uint32_t existing = LoadBE32(base + self + 12u);
  uint32_t res_ptr = 0;
  if (existing != 0) {
    ctx.r3.u64 = frame.sp + 80u;
    ctx.r4.u64 = existing;
    sub_82E044D8(ctx, base);
    ctx.r4.u64 = ctx.r3.u64;
    ctx.r3.u64 = arg_r4;
    sub_82E06780(ctx, base);
    res_ptr = ctx.r3.u32;
    StoreBE32(base + frame.sp + 80u, 0x820BFF58u);
    ctx.r3.u64 = frame.sp + 80u;
    sub_82E034A8(ctx, base);
    ctx.r3.u64 = frame.sp + 80u;
    sub_82D98D60(ctx, base);
  } else {
    ctx.r3.u64 = arg_r4;
    ctx.r4.u64 = arg_r5;
    sub_82E06780(ctx, base);
    res_ptr = ctx.r3.u32;
  }
  if (res_ptr != 0) {
    StoreBE32(base + res_ptr + 4u, LoadBE32(base + res_ptr + 4u) + 1u);
  }
  const uint32_t old_ptr = LoadBE32(base + self + 12u);
  if (old_ptr != 0) {
    ctx.r3.u64 = old_ptr;
    sub_82D98D70(ctx, base);
  } else {
    ctx.r3.u64 = 0;
  }
  StoreBE32(base + self + 12u, res_ptr);
  StoreBE16(base + self + 36u, static_cast<uint16_t>(LoadBE16(base + self + 36u) + 1u));
  if (res_ptr != 0) {
    ctx.r3.u64 = res_ptr;
    sub_82D98D70(ctx, base);
  }
}

// sub_82E75C60 (crackdown2_recomp.229.cpp:28970, 52L, 13c/8u, dir, i64)
REX_HOOK_RAW(sub_82E75C60) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E75C60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 8u, 0);
  StoreBE32(base + self + 12u, 0);
  ctx.r3.u64 = self + 16u;
  sub_82DACC38(ctx, base);
  StoreBE8(base + self, 0);
  StoreBE8(base + self + 1u, 2);
  StoreBE32(base + self + 4u, 0);
  ctx.r3.u64 = self_r3;
}

// sub_82325168 (crackdown2_recomp.1.cpp:2519, 33L, 13c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82325168) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82325168(ctx, base);
    return;
  }
  const uint32_t ch = ctx.r3.u32 & 0xFFFFu;
  if (ch != 0xFFFFu && ch < 256u) {
    const uint32_t tbl = LoadBE32(base + 0x8308CF0Cu);
    const uint32_t flags = LoadBE16(base + tbl + (ch << 1));
    ctx.r3.u64 = flags & (ctx.r4.u32 & 0xFFFFu);
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82647AA8 (crackdown2_recomp.62.cpp:10711, 47L, 13c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82647AA8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82647AA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle = LoadBE32(base + self + 4u);
  StoreBE32(base + self, 0x8212BE40u);
  ctx.r3.u64 = handle;
  if (handle != 0xFFFFFFFFu) {
    sub_82954E58(ctx, base);
    StoreBE32(base + self + 4u, 0xFFFFFFFFu);
  }
}

// sub_82936808 (crackdown2_recomp.109.cpp:17787, 52L, 13c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82936808) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82936808(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint64_t arg_r4 = ctx.r4.u64;
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE32(base + self + 8u) & 0x10u) != 0) {
    StoreBE8(base + self + 8233u, 0);
    ctx.r3.u64 = self_r3;
    ctx.r4.u64 = 0x8210F610u;
    ctx.r5.u64 = arg_r4;
    sub_82936708(ctx, base);
    StoreBE8(base + self + 8233u, 1);
  }
}

// sub_82ACB4B0 (crackdown2_recomp.181.cpp:21869, 50L, 13c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82ACB4B0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82ACB4B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self + 8u);
  const uint32_t node = LoadBE32(base + self + 4u);
  const uint32_t elem = node + idx * 12u + 16u;
  const uint32_t next_idx = idx + 1u;
  StoreBE32(base + self + 8u, next_idx);
  const uint32_t cap = LoadBE32(base + node + 8u);
  ctx.r3.u64 = elem;
  if (next_idx != cap) {
    return;
  }
  const uint32_t next_ptr = LoadBE32(base + (node & 0xFFFFFFFEu) + 4u);
  StoreBE32(base + self + 8u, 0);
  // addic r9,(next_ptr&1),-1; subfe r9,r9,r9; and r10,r9,next_ptr -> 0 if bit 0 set else next_ptr
  const uint32_t out_next = ((next_ptr & 1u) != 0) ? 0u : next_ptr;
  StoreBE32(base + self + 4u, out_next);
}

// sub_82A79DE8 (crackdown2_recomp.127.cpp:20513, 51L, 13c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82A79DE8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A79DE8(ctx, base);
    return;
  }
  const uint32_t tbl = ctx.r3.u32;
  const uint32_t r4_in = ctx.r4.u32;
  const uint32_t shift = (r4_in >> 2) & 0x3Cu;
  const uint32_t shift_hi = (shift + 3u) & 0x3Fu;
  const uint32_t entry_idx = ((r4_in >> 8) & 0xFFFFFFu) + 1u;
  const uint64_t word = LoadBE64(base + tbl + static_cast<uint32_t>(entry_idx << 3));
  const uint64_t hi_mask = (2ULL << shift_hi) - 1ULL;
  const uint64_t lo_mask = (~0ULL) << shift;
  const uint32_t nibble = static_cast<uint32_t>(((word & hi_mask) & lo_mask) >> shift);
  const uint32_t low_rem = (r4_in & ~nibble) & 0xFu;
  if (low_rem == 0) {
    ctx.r4.u64 = 0;
    return;
  }
  ctx.r4.u64 = (r4_in & 0xFFFFFFF0u) | low_rem;
  sub_82A96A48(ctx, base);
}

// sub_8246A4A0 (crackdown2_recomp.92.cpp:5137, 184L, 13c/5u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_8246A4A0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8246A4A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t vec_r3 = ctx.r3.u64;
  const uint64_t elem_r4 = ctx.r4.u64;
  const uint32_t vec = ctx.r3.u32;
  const uint32_t elem_ptr = ctx.r4.u32;
  const uint32_t begin = LoadBE32(base + vec + 4u);
  const uint32_t cap = (begin == 0) ? 0u : PpcSraw(LoadBE32(base + vec + 12u) - begin, 4);
  const uint32_t end = LoadBE32(base + vec + 8u);
  const uint32_t len = PpcSraw(end - begin, 4);
  if (len == cap) {
    const double cap_d = static_cast<double>(static_cast<int64_t>(static_cast<uint64_t>(cap)));
    const double f11 = static_cast<double>(static_cast<float>(cap_d));
    const double f0 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    const double f13 = static_cast<double>(LoadBEF32(base + 0x820008C4u));
    const double f12 = static_cast<double>(LoadBEF32(base + 0x82114960u));
    const double f10 = static_cast<double>(static_cast<float>(f11 + f0));
    const double f9 = static_cast<double>(static_cast<float>(std::fma(f10, f13, f12)));
    int64_t new_cap64;
    if (std::isnan(f9) || f9 <= -9223372036854775808.0) {
      new_cap64 = static_cast<int64_t>(0x8000000000000000ULL);
    } else if (f9 >= 9223372036854775808.0) {
      new_cap64 = INT64_MAX;
    } else {
      new_cap64 = static_cast<int64_t>(f9);
    }
    ctx.r3.u64 = vec_r3;
    ctx.r4.u64 = static_cast<uint32_t>(static_cast<uint64_t>(new_cap64) & 0xFFFFFFFFu);
    sub_829085D8(ctx, base);
  }
  const uint32_t begin2 = LoadBE32(base + vec + 4u);
  const uint32_t cap2 = (begin2 == 0) ? 0u : PpcSraw(LoadBE32(base + vec + 12u) - begin2, 4);
  const uint32_t end2 = LoadBE32(base + vec + 8u);
  const uint32_t len2 = PpcSraw(end2 - begin2, 4);
  if (len2 < cap2) {
    if (end2 != 0) {
      StoreBE32(base + end2, LoadBE32(base + elem_ptr));
      StoreBE32(base + end2 + 4u, LoadBE32(base + elem_ptr + 4u));
      StoreBE32(base + end2 + 8u, LoadBE32(base + elem_ptr + 8u));
      StoreBE32(base + end2 + 12u, LoadBE32(base + elem_ptr + 12u));
    }
    StoreBE32(base + vec + 8u, end2 + 16u);
  } else {
    ctx.r3.u64 = vec_r3;
    ctx.r4.u64 = end2;
    ctx.r5.u64 = elem_r4;
    sub_82761440(ctx, base);
  }
}

// sub_82447A40 (crackdown2_recomp.184.cpp:5866, 58L, 13c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82447A40) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82447A40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r3.s64 = 16;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0) {
    StoreBE32(base + obj + 4u, arg3);
    StoreBE64(base + obj + 8u, arg4);
    StoreBE32(base + obj, 0x82100AF8u);
    ctx.r3.u64 = obj;
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82E00AC8 (crackdown2_recomp.112.cpp:27781, 106L, 13c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E00AC8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E00AC8(ctx, base);
    return;
  }
  static constexpr uint32_t kTable = 0x8308B14Cu;
  const uint32_t flags = ctx.r3.u32;
  if (flags == 0) {
    ctx.r3.u64 = LoadBE32(base + kTable);
    return;
  }
  const uint32_t low2 = flags & 3u;
  uint32_t off = 0;
  if ((flags & 0x10u) != 0) {
    if (low2 == 3u) {
      off = 28u;
    } else if ((flags & 0x2u) != 0) {
      off = 20u;
    } else if ((flags & 0x1u) != 0) {
      off = 24u;
    } else {
      off = 16u;
    }
  } else {
    if (low2 == 3u) {
      off = 12u;
    } else if ((flags & 0x2u) != 0) {
      off = 4u;
    } else if ((flags & 0x1u) != 0) {
      off = 8u;
    } else {
      off = 0u;
    }
  }
  ctx.r3.u64 = LoadBE32(base + kTable + off);
}

// sub_82A81150 (crackdown2_recomp.137.cpp:22454, 42L, 13c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A81150) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A81150(ctx, base);
    return;
  }
  for (uint32_t node = LoadBE32(base + ctx.r3.u32 + 4u); node != 0; node = LoadBE32(base + node + 8u)) {
    const uint32_t item = LoadBE32(base + node + 16u);
    if (item != 0 &&
        (LoadBE32(base + item + 8u) & 0x3F80u) == 14080u &&
        (LoadBE32(base + node) & 0x0E000000u) != 0) {
      ctx.r3.u64 = item;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82A9D710 (crackdown2_recomp.104.cpp:20805, 67L, 13c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82A9D710) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A9D710(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r4.u32;
  const uint32_t f16 = LoadBE32(base + obj + 16u);
  const uint32_t f20 = LoadBE32(base + obj + 20u);
  const uint32_t f8 = LoadBE32(base + obj + 8u);
  const uint64_t new_r5 = (ctx.r5.u64 & 0xFFFFFFFF00001FFFULL) | (f20 & 0xFFFFE000u);
  ctx.r5.u64 = new_r5;
  StoreBE32(base + obj + 16u, f16 | 0x01000000u);
  StoreBE32(base + obj + 20u, static_cast<uint32_t>(new_r5));
  const uint32_t kind = (f8 >> 7) & 0x7Fu;
  if (kind == 110u) {
    sub_82A9B458(ctx, base);
    return;
  }
  if (kind < 32u || kind > 82u) {
    return;
  }
  if ((f8 & 0x00380000u) <= 0x00080000u) {
    return;
  }
  const uint32_t p48 = LoadBE32(base + obj + 48u);
  const uint32_t target = LoadBE32(base + p48 + 12u);
  ctx.r4.u64 = target;
  if ((LoadBE32(base + target + 8u) & 0x00800000u) != 0) {
    return;
  }
  sub_82AC11A0(ctx, base);
}

// sub_82B82900 (crackdown2_recomp.82.cpp:22758, 156L, 13c/2u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82B82900) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B82900(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint64_t other_r4 = ctx.r4.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t other = ctx.r4.u32;
  const int32_t mode = ctx.r7.s32;
  if (mode != 0) {
    ctx.r3.s64 = (mode == 1) ? 1 : 0;
    return;
  }
  if ((LoadBE32(base + other + 228u) & 0x200u) != 0 &&
      ctx.r6.s32 == static_cast<int32_t>(LoadBE32(base + other + 20u))) {
    ctx.r3.u64 = other_r4;
    ctx.r4.u64 = self_r3;
    sub_82B719F0(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  uint32_t vtbl = LoadBE32(base + other);
  ctx.r3.u64 = other_r4;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 72u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    ctx.r3.s64 = 1;
    return;
  }
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self_r3;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 68u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) != 0 && LoadBE32(base + self + 172u) == other) {
    ctx.r3.s64 = 0;
    return;
  }
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self_r3;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 24u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    ctx.r3.s64 = 1;
    return;
  }
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self_r3;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 28u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = (LoadBE32(base + self + 180u) == other) ? 0 : 1;
}

// sub_82D0C888 (crackdown2_recomp.148.cpp:23734, 85L, 13c/2u, leaf, fp,i64)
REX_HOOK_RAW(sub_82D0C888) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D0C888(ctx, base);
    return;
  }
  const float x = static_cast<float>(ctx.f1.f64);
  uint32_t bits = 0;
  std::memcpy(&bits, &x, sizeof(bits));
  const uint32_t mant_bits = bits | 0x3F800000u;
  float mant_f = 0.0f;
  std::memcpy(&mant_f, &mant_bits, sizeof(mant_f));
  const double f13 = static_cast<double>(mant_f);
  const int64_t exp_val = static_cast<int64_t>((bits >> 23) & 0xFFu);
  const double f9 = static_cast<double>(static_cast<float>(static_cast<double>(exp_val)));
  const double f0 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double f8 = static_cast<double>(static_cast<float>(f13 - f0));
  const double f12_a = static_cast<double>(LoadBEF32(base + 0x82024310u));
  const double f7 = static_cast<double>(static_cast<float>(f13 + f0));
  const double f13_a = static_cast<double>(LoadBEF32(base + 0x820F9DC8u));
  const double f11 = static_cast<double>(LoadBEF32(base + 0x82096ABCu));
  const double f10 = static_cast<double>(LoadBEF32(base + 0x820008C8u));
  const double f6 = static_cast<double>(static_cast<float>(f9 - f12_a));
  const double f12_b = static_cast<double>(LoadBEF32(base + 0x82096AB8u));
  const double f5 = static_cast<double>(static_cast<float>(f8 / f7));
  const double f4 = static_cast<double>(static_cast<float>(f6 * f11));
  const double f3 = static_cast<double>(static_cast<float>(f5 * f5));
  const double f2 = static_cast<double>(static_cast<float>(std::fma(f3, f13_a, f0)));
  const double f1_t = static_cast<double>(static_cast<float>(f2 * f5));
  const double f0_t = static_cast<double>(static_cast<float>(std::fma(f1_t, f10, f4)));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(f0_t * f12_b));
}

// sub_82E98490 (crackdown2_recomp.226.cpp:31525, 64L, 13c/2u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82E98490) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E98490(ctx, base);
    return;
  }
  const uint32_t arg4 = ctx.r4.u32;
  if (arg4 == 0) {
    return;
  }
  const uint32_t obj = LoadBE32(base + arg4 + 4u);
  if (obj == 0) {
    return;
  }
  const uint32_t rec = LoadBE32(base + obj + 20u);
  if (rec == 0) {
    ctx.r4.u64 = obj;
    sub_82E959E8(ctx, base);
    return;
  }
  const uint32_t r5_in = ctx.r5.u32;
  const uint32_t key = r5_in & 0xBFFFFFFFu;
  const uint32_t table = LoadBE32(base + ctx.r3.u32 + 272u);
  const double f0 = static_cast<double>(LoadBEF32(base + rec));
  const uint32_t bucket = LoadBE32(base + table + ((key >> 8) & 0x00FFFFFCu));
  const double f13 = static_cast<double>(LoadBEF32(base + bucket + ((key << 3) & 0x00001FF8u) + 4u));
  if (!std::isnan(f0) && !std::isnan(f13) && f0 == f13) {
    StoreBE32(base + rec + 12u, key);
    return;
  }
  if ((r5_in & 0x40000000u) != 0) {
    sub_82E95CE0(ctx, base);
  } else {
    sub_82E95EC8(ctx, base);
  }
}

// sub_824383E0 (crackdown2_recomp.155.cpp:4690, 36L, 13c/1u, dir, i64)
REX_HOOK_RAW(sub_824383E0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_824383E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_r3 = ctx.r3.u64;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  ctx.r3.u64 = self_r3;
}

// sub_822C13D0 (crackdown2_recomp.197.cpp:1782, 34L, 12c/12u, leaf, i64,imp)
REX_HOOK_RAW(sub_822C13D0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_822C13D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t out = ctx.r3.u32;
  __imp__KeQueryPerformanceFrequency(ctx, base);
  StoreBE64(base + out, ctx.r3.u64);
  ctx.r3.s64 = 1;
}

// sub_822C78F0 (crackdown2_recomp.149.cpp:1870, 60L, 12c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_822C78F0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_822C78F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_8281B258(ctx, base);
  bool set_flag = true;
  if ((ctx.r3.u32 & 0xFFu) != 0) {
    sub_82824578(ctx, base);
    set_flag = ((ctx.r3.u32 & 0xFFu) == 0);
  }
  if (set_flag) {
    StoreBE8(base + 0x832A97F8u, 1);
  }
}

// sub_825BFB98 (crackdown2_recomp.182.cpp:8695, 64L, 12c/12u, dir, fp,i64)
REX_HOOK_RAW(sub_825BFB98) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_825BFB98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t v24 = LoadBE32(base + self + 24u);
  const uint32_t p16 = LoadBE32(base + self + 16u);
  StoreBE16(base + p16 + 1496u, 20);
  StoreBE32(base + p16 + 320u, v24);
  StoreBE8(base + self + 41u, 0);
  ctx.r3.u64 = LoadBE32(base + LoadBE32(base + self + 16u) + 304u);
  sub_82546398(ctx, base);
  const double f0 = static_cast<double>(LoadBEF32(base + 0x830C0D20u));
  const bool lt = !std::isnan(ctx.f1.f64) && !std::isnan(f0) && (ctx.f1.f64 < f0);
  StoreBE32(base + self + 36u, lt ? 1u : 2u);
}

// sub_82654118 (crackdown2_recomp.178.cpp:10719, 80L, 12c/12u, dir, i64)
REX_HOOK_RAW(sub_82654118) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82654118(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint64_t arg_r4 = ctx.r4.u64;
  const uint32_t self = ctx.r3.u32;
  sub_826546E8(ctx, base);
  StoreBE32(base + self, 0x8212CEE8u);
  StoreBE32(base + self + 24u, 0x821327A4u);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = arg_r4;
  sub_823D2788(ctx, base);
  const uint32_t tmp = ctx.r3.u32;
  StoreBE32(base + self + 8u, LoadBE32(base + tmp));
  StoreBE32(base + self + 12u, LoadBE32(base + tmp + 4u));
  StoreBE32(base + self + 16u, LoadBE32(base + tmp + 8u));
  StoreBE32(base + self + 20u, LoadBE32(base + tmp + 12u));
  ctx.r3.u64 = self_r3;
  sub_82656078(ctx, base);
  ctx.r3.u64 = self_r3;
}

// sub_82684338 (crackdown2_recomp.4.cpp:11275, 61L, 12c/12u, ind, bctrl,fp,i64)
REX_HOOK_RAW(sub_82684338) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82684338(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 400u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t ret = ctx.r3.u32;
  const uint64_t q0 = LoadBE64(base + ret + 16u);
  const uint64_t q1 = LoadBE64(base + ret + 24u);
  StoreBE64(base + frame.sp + 80u, q0);
  StoreBE64(base + frame.sp + 88u, q1);
  const double f13 = static_cast<double>(LoadBEF32(base + frame.sp + 84u));
  const double f0 = static_cast<double>(LoadBEF32(base + 0x820EAA48u));
  const bool lt = !std::isnan(f13) && !std::isnan(f0) && (f13 < f0);
  ctx.r3.s64 = lt ? 1 : 0;
}

// sub_827FB3F8 (crackdown2_recomp.43.cpp:15583, 171L, 12c/12u, ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_827FB3F8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_827FB3F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const double f1_in = ctx.f1.f64;
  StoreBEF32(base + self + 108u, static_cast<float>(f1_in));
  const uint32_t target = LoadBE32(base + self + 100u);
  if (target == 0) {
    return;
  }
  const int32_t slot_idx = static_cast<int8_t>(LoadBE8(base + self + 122u));
  const uint32_t tbl = LoadBE32(base + 0x838FF76Cu);
  const uint32_t entry = LoadBE32(base + tbl + static_cast<uint32_t>(static_cast<uint32_t>(slot_idx) << 2));
  const uint32_t sp80 = frame.sp + 80u;
  const uint32_t sp96 = frame.sp + 96u;
  StoreBE32(base + sp80, LoadBE32(base + entry + 348u));
  StoreBE32(base + sp96, LoadBE32(base + entry + 332u));
  StoreBE32(base + sp96 + 4u, LoadBE32(base + entry + 336u));
  StoreBE32(base + sp96 + 8u, LoadBE32(base + entry + 340u));
  StoreBE32(base + sp96 + 12u, LoadBE32(base + entry + 344u));
  StoreBE32(base + sp80 + 4u, LoadBE32(base + entry + 352u));
  StoreBE32(base + sp80 + 8u, LoadBE32(base + entry + 356u));
  StoreBE32(base + sp80 + 12u, LoadBE32(base + entry + 360u));
  const float f0 = LoadBEF32(base + 0x8208E84Cu);
  const double f11 = static_cast<double>(LoadBEF32(base + sp80));
  const double f13 = static_cast<double>(LoadBEF32(base + sp80 + 4u));
  const double f12 = static_cast<double>(LoadBEF32(base + sp80 + 8u));
  const double f6 = static_cast<double>(LoadBEF32(base + sp96));
  const double f9 = static_cast<double>(LoadBEF32(base + sp96 + 4u));
  const double f8 = static_cast<double>(LoadBEF32(base + sp96 + 8u));
  StoreBEF32(base + sp80, static_cast<float>(f11 * f1_in));
  StoreBEF32(base + sp80 + 4u, static_cast<float>(f13 * f1_in));
  StoreBEF32(base + sp80 + 8u, static_cast<float>(f12 * f1_in));
  StoreBEF32(base + sp80 + 12u, f0);
  StoreBEF32(base + sp96, static_cast<float>(f6 * f1_in));
  StoreBEF32(base + sp96 + 4u, static_cast<float>(f9 * f1_in));
  StoreBEF32(base + sp96 + 8u, static_cast<float>(f8 * f1_in));
  StoreBEF32(base + sp96 + 12u, f0);
  const uint32_t vtbl = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.r4.u64 = LoadBE64(base + sp80);
  ctx.r5.u64 = LoadBE64(base + sp80 + 8u);
  ctx.r6.u64 = LoadBE64(base + sp96);
  ctx.r7.u64 = LoadBE64(base + sp96 + 8u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_829B4350 (crackdown2_recomp.153.cpp:18480, 40L, 12c/12u, leaf, i64)
REX_HOOK_RAW(sub_829B4350) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829B4350(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x8202D80Cu);
  StoreBE32(base + self + 4u, 12u);
  StoreBE32(base + self + 8u, 0);
  StoreBE32(base + self + 12u, 0);
  StoreBE32(base + self + 16u, 0);
  StoreBE32(base + self + 20u, 0);
  StoreBE32(base + self + 24u, 0);
  StoreBE32(base + self + 28u, 0);
  StoreBE32(base + self + 32u, 0);
  StoreBE32(base + self + 36u, 0);
  StoreBE32(base + self + 40u, 0);
  StoreBE32(base + self + 44u, 0);
  StoreBE32(base + self + 48u, 0);
}

// sub_82A5D700 (crackdown2_recomp.50.cpp:20609, 10L, 12c/12u, dir, i64)
REX_HOOK_RAW(sub_82A5D700) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82A5D700(ctx, base);
    return;
  }
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.s64 = 1686568960;
  sub_8264DEF0(ctx, base);
}

// sub_82B50080 (crackdown2_recomp.176.cpp:22356, 36L, 12c/12u, dir, i64)
REX_HOOK_RAW(sub_82B50080) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B50080(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t val = ctx.r4.u32;
  const uint32_t inner = LoadBE32(base + ctx.r3.u32 + 2068u);
  ctx.r3.u64 = inner;
  ctx.r4.u64 = LoadBE32(base + inner + 4u);
  sub_82B6F7C8(ctx, base);
  StoreBE32(base + ctx.r3.u32, val);
}

// sub_82CF22A8 (crackdown2_recomp.97.cpp:25654, 119L, 12c/12u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82CF22A8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82CF22A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 32u) == 0 && (LoadBE8(base + self + 61u) & 0x2u) == 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
    ctx.r4.s64 = 56;
    sub_82CBC9F0(ctx, base);
    const uint32_t obj = ctx.r3.u32;
    if (obj != 0) {
      const float f0 = LoadBEF32(base + 0x8211499Cu);
      StoreBE32(base + obj, 0x82096594u);
      StoreBEF32(base + obj + 4u, f0);
      StoreBEF32(base + obj + 8u, f0);
      StoreBEF32(base + obj + 12u, f0);
      StoreBEF32(base + obj + 16u, f0);
      StoreBE32(base + obj + 20u, 0);
      StoreBE32(base + obj + 24u, 0);
      StoreBE32(base + obj + 28u, 0);
      StoreBE32(base + obj + 32u, 0);
      StoreBE32(base + obj + 36u, 0);
      StoreBE32(base + obj + 40u, 0);
      StoreBE32(base + obj + 44u, 0);
      StoreBE32(base + obj + 48u, 0);
      StoreBE32(base + obj + 52u, 0);
    }
    StoreBE32(base + self + 32u, obj);
  }
  // addic r10,r11,-1; subfe r3,r10,r11 -> (r11 != 0 ? 1 : 0)
  ctx.r3.u64 = (LoadBE32(base + self + 32u) != 0) ? 1u : 0u;
}

// sub_82CF3B10 (crackdown2_recomp.208.cpp:24910, 12L, 12c/12u, leaf, i64)
REX_HOOK_RAW(sub_82CF3B10) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82CF3B10(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r3.u32, 0x82097500u);
}

// sub_82ECE9C8 (crackdown2_recomp.166.cpp:29984, 85L, 12c/12u, dir, i64,carry)
REX_HOOK_RAW(sub_82ECE9C8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82ECE9C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t buf = ctx.r3.u32;
  const uint32_t out_size_ptr = ctx.r5.u32;
  StoreBE32(base + out_size_ptr, 0);
  ctx.r5.u64 = frame.sp + 84u;
  ctx.r6.u64 = frame.sp + 80u;
  sub_82ECE7B8(ctx, base);
  if (ctx.r3.u32 == 0 || ctx.r4.u32 < 16u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t hdr_len = LoadBE8(base + buf + 9u);
  const uint32_t b10 = LoadBE8(base + buf + 10u);
  const uint32_t b11 = LoadBE8(base + buf + 11u);
  const uint32_t extra = ((b10 << 8) | b11) & 0xFFFFu;
  const uint32_t total = LoadBE32(base + frame.sp + 80u);
  ctx.r3.u64 = buf + hdr_len + 8u;
  StoreBE32(base + out_size_ptr, total - extra - hdr_len);
}

// sub_82F1B800 (crackdown2_recomp.186.cpp:31554, 8L, 12c/12u, dir, i64)
REX_HOOK_RAW(sub_82F1B800) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F1B800(ctx, base);
    return;
  }
  ctx.r6.s64 = 0;
  sub_82F1B540(ctx, base);
}

// sub_82329658 (crackdown2_recomp.226.cpp:2670, 60L, 12c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82329658) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82329658(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 164u, 0x82155680u);
  if (LoadBE32(base + self + 176u) != 0) {
    const uint32_t p172 = LoadBE32(base + self + 172u);
    const uint32_t p168 = LoadBE32(base + self + 168u);
    StoreBE32(base + p172 + 4u, p168);
    const uint32_t p168_2 = LoadBE32(base + self + 168u);
    const uint32_t p172_2 = LoadBE32(base + self + 172u);
    StoreBE32(base + p168_2 + 8u, p172_2);
  }
  StoreBE32(base + self + 164u, 0x820F9A84u);
  StoreBE32(base + self + 148u, 0x82155680u);
  if (LoadBE32(base + self + 160u) != 0) {
    const uint32_t p156 = LoadBE32(base + self + 156u);
    const uint32_t p152 = LoadBE32(base + self + 152u);
    StoreBE32(base + p156 + 4u, p152);
    const uint32_t p152_2 = LoadBE32(base + self + 152u);
    const uint32_t p156_2 = LoadBE32(base + self + 156u);
    StoreBE32(base + p152_2 + 8u, p156_2);
  }
  StoreBE32(base + self + 148u, 0x820F9A84u);
}

// sub_8261EDC0 (crackdown2_recomp.119.cpp:9720, 79L, 12c/11u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8261EDC0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8261EDC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 60u) != 3u) {
    ctx.r3.u64 = self_r3;
    sub_82606B88(ctx, base);
  }
  if (LoadBE32(base + self + 60u) == 3u) {
    uint32_t vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self_r3;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 1644u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0) {
      vtbl = LoadBE32(base + self);
      ctx.r3.u64 = self_r3;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 1672u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      ctx.r4.u64 = ctx.r3.u64;
      ctx.r3.u64 = self + 1952u;
      sub_8264B3E0(ctx, base);
    }
  }
}

// sub_8281B920 (crackdown2_recomp.179.cpp:14900, 78L, 12c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_8281B920) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8281B920(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t id_r4 = ctx.r3.u64;
  const uint32_t id = ctx.r3.u32;
  ctx.r4.u64 = id_r4;
  if (id == 0xFFFFFFFFu) {
    ctx.r3.s64 = 0;
    return;
  }
  if ((id & 0x00020000u) != 0) {
    const uint32_t mgr = LoadBE32(base + 0x83801588u);
    if (mgr == 0) {
      ctx.r3.s64 = 0;
      return;
    }
    ctx.r3.u64 = mgr;
    ctx.r4.u64 = id_r4;
    sub_82821108(ctx, base);
    return;
  }
  if (id >= 255u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83800A80u + (id << 2));
}

// ===== Wave 21 Part 4 (45 hooks) =====

// sub_82955E48 (crackdown2_recomp.58.cpp:18025, 65L, 12c/11u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82955E48) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82955E48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t tbl = LoadBE32(base + 0x83065718u);
  ctx.r4.u64 = frame.sp + 80u;
  ctx.r5.u64 = frame.sp + 96u;
  ctx.r6.s64 = 56;
  ctx.r7.s64 = 34;
  ctx.ctr.u64 = LoadBE32(base + tbl + 32u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.s32 < 0) {
    sub_829589D8(ctx, base);
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE64(base + out_ptr, LoadBE64(base + frame.sp + 136u));
  ctx.r3.s64 = 1;
}

// sub_82C398E0 (crackdown2_recomp.144.cpp:20859, 68L, 12c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C398E0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C398E0(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + ctx.r4.u32 + 4u);
  StoreBE8(base + node + 16u, 0);
  if (node == LoadBE32(base + list + 8u)) {
    StoreBE32(base + list + 8u, LoadBE32(base + node + 12u));
  }
  if (node == LoadBE32(base + list + 12u)) {
    StoreBE32(base + list + 12u, LoadBE32(base + node + 8u));
  }
  const uint32_t prev = LoadBE32(base + node + 8u);
  if (prev != 0) {
    StoreBE32(base + prev + 12u, LoadBE32(base + node + 12u));
  }
  const uint32_t next = LoadBE32(base + node + 12u);
  if (next != 0) {
    StoreBE32(base + next + 8u, LoadBE32(base + node + 8u));
  }
  StoreBE32(base + node + 12u, LoadBE32(base + list + 16u));
  const uint32_t count = LoadBE32(base + list + 20u);
  StoreBE32(base + list + 16u, node);
  StoreBE32(base + list + 20u, count - 1u);
}

// sub_82C83128 (crackdown2_recomp.227.cpp:24588, 14L, 12c/11u, dir, i64)
REX_HOOK_RAW(sub_82C83128) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82C83128(ctx, base);
    return;
  }
  const uint64_t saved_r3 = ctx.r3.u64;
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = saved_r3 | 0x20942000u;
  sub_8264DEF8(ctx, base);
}

// sub_82DA3AB0 (crackdown2_recomp.230.cpp:28792, 63L, 12c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_82DA3AB0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DA3AB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t src_obj = LoadBE32(base + src);
  if (src_obj != 0) {
    ctx.r3.u64 = src_obj;
    sub_82D98DA0(ctx, base);
  }
  const uint32_t dst_obj = LoadBE32(base + dst);
  if (dst_obj != 0) {
    ctx.r3.u64 = dst_obj;
    sub_82DA1F60(ctx, base);
  }
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  ctx.r3.u64 = dst;
}

// sub_82DAC6B0 (crackdown2_recomp.96.cpp:26082, 96L, 12c/11u, leaf, fp)
REX_HOOK_RAW(sub_82DAC6B0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DAC6B0(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const double b1 = static_cast<double>(LoadBEF32(base + src + 4u));
  const double a0 = static_cast<double>(LoadBEF32(base + dst));
  const double a1 = static_cast<double>(LoadBEF32(base + dst + 4u));
  StoreBEF32(base + dst + 4u, static_cast<float>(std::fma(b1, a0, a1)));
  const double a2 = static_cast<double>(LoadBEF32(base + dst + 8u));
  const double a3 = static_cast<double>(LoadBEF32(base + dst + 12u));
  const double b3 = static_cast<double>(LoadBEF32(base + src + 12u));
  StoreBEF32(base + dst + 12u, static_cast<float>(std::fma(b3, a2, a3)));
  const double a4 = static_cast<double>(LoadBEF32(base + dst + 16u));
  const double a5 = static_cast<double>(LoadBEF32(base + dst + 20u));
  const double b5 = static_cast<double>(LoadBEF32(base + src + 20u));
  const float r5 = static_cast<float>(std::fma(b5, a4, a5));
  const double a6 = static_cast<double>(LoadBEF32(base + dst + 24u));
  StoreBEF32(base + dst + 20u, r5);
  const double a7 = static_cast<double>(LoadBEF32(base + dst + 28u));
  const double b7 = static_cast<double>(LoadBEF32(base + src + 28u));
  StoreBEF32(base + dst + 28u, static_cast<float>(std::fma(b7, a6, a7)));
  const double b0 = static_cast<double>(LoadBEF32(base + src));
  StoreBEF32(base + dst, static_cast<float>(b0 * a0));
  const double b2 = static_cast<double>(LoadBEF32(base + src + 8u));
  StoreBEF32(base + dst + 8u, static_cast<float>(b2 * a2));
  const double b4 = static_cast<double>(LoadBEF32(base + src + 16u));
  StoreBEF32(base + dst + 16u, static_cast<float>(b4 * a4));
  const double b6 = static_cast<double>(LoadBEF32(base + src + 24u));
  StoreBEF32(base + dst + 24u, static_cast<float>(b6 * a6));
}

// sub_82ED9E08 (crackdown2_recomp.177.cpp:30979, 69L, 12c/11u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_82ED9E08) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82ED9E08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  if (ctx.r3.u32 == 0) {
    ctx.r3.u64 = 0x820D34D0u;
    sub_82EE6390(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82ED9EA0 (crackdown2_recomp.61.cpp:31155, 69L, 12c/11u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_82ED9EA0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82ED9EA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  if (ctx.r3.u32 == 0) {
    ctx.r3.u64 = 0x820D3524u;
    sub_82EE6390(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82F4B150 (crackdown2_recomp.250.cpp:31939, 45L, 12c/11u, dir, i64)
REX_HOOK_RAW(sub_82F4B150) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F4B150(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint64_t val = ctx.r4.u64;
  ctx.r3.u64 = self;
  ctx.r4.s64 = 255;
  sub_82F4B0C8(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = val;
  sub_82F4B0C8(ctx, base);
}

// sub_824409C0 (crackdown2_recomp.12.cpp:5505, 62L, 12c/10u, dir, fp,i64)
REX_HOOK_RAW(sub_824409C0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_824409C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const double val = ctx.f1.f64;
  sub_822137C0(ctx, base);
  StoreBEF32(base + self + 68u, static_cast<float>(val));
  StoreBE32(base + self, 0x82100180u);
  StoreBE32(base + self + 20u, 0x820FC01Cu);
  StoreBE32(base + self + 28u, 0x82146F3Cu);
  ctx.r3.u64 = self;
}

// sub_826769C0 (crackdown2_recomp.236.cpp:10824, 174L, 12c/10u, dir, fp,i64)
REX_HOOK_RAW(sub_826769C0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_826769C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t raw_i32 = static_cast<int32_t>(LoadBE32(base + self + 28u));
  const double f12 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(raw_i32))));
  const double f0 = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  const double f1 = ctx.f1.f64;
  const bool lt_or_unord1 = std::isnan(f1) || std::isnan(f0) || (f1 < f0);
  const double f11 = static_cast<double>(LoadBEF32(base + 0x820F8CE8u + (lt_or_unord1 ? 4u : 0u)));
  const double f10 = (f11 >= 0.0) ? f1 : f0;
  const double f13 = static_cast<double>(LoadBEF32(base + 0x820F8D0Cu));
  const double f9 = static_cast<double>(static_cast<float>(f10 - f13));
  const bool lt_or_unord2 = std::isnan(f9) || std::isnan(f0) || (f9 < f0);
  const double f8 = static_cast<double>(LoadBEF32(base + 0x820F8CE8u + (lt_or_unord2 ? 4u : 0u)));
  const double clamped = (f8 >= 0.0) ? f13 : f10;
  const double out = (clamped > f12) ? f12 : clamped;
  StoreBEF32(base + self + 56u, static_cast<float>(out));
  ctx.r3.u64 = self;
  sub_82676AE0(ctx, base);
}

// sub_8288FB78 (crackdown2_recomp.111.cpp:15688, 8L, 12c/10u, leaf, i64)
REX_HOOK_RAW(sub_8288FB78) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8288FB78(ctx, base);
    return;
  }
  ctx.r3.s64 = 1;
}

// sub_829567B8 (crackdown2_recomp.74.cpp:17809, 8L, 12c/10u, dir, i64)
REX_HOOK_RAW(sub_829567B8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829567B8(ctx, base);
    return;
  }
  ctx.r7.s64 = 0;
  sub_82956728(ctx, base);
}

// sub_829582C8 (crackdown2_recomp.192.cpp:17251, 25L, 12c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_829582C8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829582C8(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  ctx.r3.s64 = 996;
  if (ptr == 0) {
    sub_82955B00(ctx, base);
    return;
  }
  if (LoadBE32(base + ptr) == 997u) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ptr + 24u);
}

// sub_82D13160 (crackdown2_recomp.137.cpp:28538, 10L, 12c/10u, leaf, i64,imp)
REX_HOOK_RAW(sub_82D13160) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D13160(ctx, base);
    return;
  }
  ctx.r3.u64 = 0x832E1A54u;
  __imp__RtlEnterCriticalSection(ctx, base);
}

// sub_82D50388 (crackdown2_recomp.180.cpp:27725, 62L, 12c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D50388) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D50388(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t ret = LoadBE32(base + node);
  if (node == LoadBE32(base + list + 24u)) {
    StoreBE32(base + list + 24u, LoadBE32(base + node + 4u));
  } else {
    const uint32_t prev = LoadBE32(base + node + 8u);
    StoreBE32(base + prev + 4u, LoadBE32(base + node + 4u));
  }
  if (node == LoadBE32(base + list + 28u)) {
    StoreBE32(base + list + 28u, LoadBE32(base + node + 8u));
  } else {
    const uint32_t next = LoadBE32(base + node + 4u);
    StoreBE32(base + next + 8u, LoadBE32(base + node + 8u));
  }
  StoreBE32(base + node + 4u, LoadBE32(base + list));
  const uint32_t count = LoadBE32(base + list + 32u) - 1u;
  StoreBE32(base + list, node);
  StoreBE32(base + list + 32u, count);
  ctx.r3.u64 = ret;
}

// sub_82F051F0 (crackdown2_recomp.100.cpp:31539, 106L, 12c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82F051F0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F051F0(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t hash = LoadBE32(base + key + 12u);
  const uint32_t idx = LoadBE32(base + 0x83734724u) & hash;
  uint32_t node = LoadBE32(base + 0x83694728u + (idx * 20u));
  while (node != 0) {
    if (LoadBE32(base + node + 8u) == hash &&
        LoadBE32(base + node + 16u) == LoadBE32(base + key) &&
        LoadBE32(base + node + 20u) == LoadBE32(base + key + 4u) &&
        LoadBE32(base + node + 24u) == LoadBE32(base + key + 8u) &&
        LoadBE32(base + node + 28u) == hash) {
      const uint32_t entry = node + 32u;
      ctx.r3.u64 = (entry == 0) ? 0u : LoadBE32(base + entry);
      return;
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.s64 = 0;
}

// sub_8246FB40 (crackdown2_recomp.96.cpp:4917, 64L, 12c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8246FB40) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8246FB40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_val = ctx.r4.u32;
  const uint32_t old_val = LoadBE32(base + self + 32u);
  if (old_val != new_val) {
    const uint32_t vtbl1 = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.r4.u64 = old_val;
    ctx.ctr.u64 = LoadBE32(base + vtbl1 + 72u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + self + 32u, new_val);
    const uint32_t vtbl2 = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.r4.u64 = new_val;
    ctx.ctr.u64 = LoadBE32(base + vtbl2 + 76u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_827677B0 (crackdown2_recomp.46.cpp:13191, 135L, 12c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_827677B0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_827677B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t bit = ctx.r3.u32;
  if (LoadBE8(base + 0x83800FBBu) != 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t obj_id = LoadBE32(base + 0x83800FF0u + 1572u);
  ctx.r3.u64 = obj_id;
  sub_822CA300(ctx, base);
  const uint32_t res1 = ctx.r3.u32;
  if (res1 == 0 || LoadBE32(base + res1 + 588u) == 0) {
    const uint32_t clz = (bit == 0 ? 32u : static_cast<uint32_t>(__builtin_clz(bit)));
    ctx.r3.u64 = (clz >> 5) & 1u;
    return;
  }
  const uint32_t ptr = LoadBE32(base + 0x83800FF0u);
  const uint32_t flag = LoadBE8(base + ptr + 288u) & 1u;
  ctx.r3.u64 = obj_id;
  sub_822CA300(ctx, base);
  const uint32_t res2 = ctx.r3.u32;
  const uint32_t inner = (res2 != 0) ? LoadBE32(base + res2 + 588u) : 0u;
  if (flag == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t mask_obj = LoadBE32(base + inner + 8u);
  if ((LoadBE32(base + mask_obj + 216u) & PpcSlw(1u, bit)) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  if (bit == 2u && LoadBE8(base + 0x8392A7F8u) != 0) {
    ctx.r3.u64 = LoadBE8(base + 0x8392A7F9u);
    return;
  }
  ctx.r3.s64 = 1;
}

// sub_82812EA0 (crackdown2_recomp.126.cpp:14744, 69L, 12c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82812EA0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82812EA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self = ctx.r3.u64;
  const uint64_t arg = ctx.r4.u64;
  sub_82813000(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg;
    sub_82813C58(ctx, base);
    if (ctx.r3.u32 != 0) {
      ctx.r4.u64 = arg;
      sub_82813BD8(ctx, base);
      return;
    }
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg;
  sub_823A4688(ctx, base);
}

// sub_829385E8 (crackdown2_recomp.158.cpp:18199, 81L, 12c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_829385E8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829385E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t elem;
  if (idx > 0) {
    const uint32_t begin = LoadBE32(base + self + 12u);
    const uint32_t end = LoadBE32(base + self + 8u);
    elem = static_cast<uint32_t>(begin + (static_cast<uint32_t>(idx) << 3) - 8u);
    if (elem >= end) {
      ctx.r3.s64 = 0;
      return;
    }
  } else {
    sub_82937FE0(ctx, base);
    elem = ctx.r3.u32;
  }
  if (elem == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  if (LoadBE32(base + elem) != 3u) {
    ctx.r3.u64 = elem;
    ctx.r4.u64 = frame.sp + 80u;
    sub_82947C70(ctx, base);
    if (ctx.r3.u32 == 0) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  ctx.r3.s64 = 1;
}

// sub_8295B978 (crackdown2_recomp.61.cpp:18213, 51L, 12c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8295B978) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8295B978(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t val = ctx.r4.s32;
  StoreBE32(base + self + 136u, static_cast<uint32_t>(val));
  if (val < 0) {
    const uint32_t cb = LoadBE32(base + self + 208u);
    if (cb != 0) {
      ctx.r3.u64 = LoadBE32(base + self + 212u);
      ctx.ctr.u64 = cb;
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      StoreBE32(base + self + 208u, 0);
    }
  }
}

// sub_82AFC110 (crackdown2_recomp.142.cpp:21977, 93L, 12c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82AFC110) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82AFC110(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = LoadBE32(base + self + 4u);
  while ((cur & 1u) == 0 && cur != 0) {
    const uint32_t node = cur & 0xFFFFFFFEu;
    const uint32_t next_raw = LoadBE32(base + node + 4u);
    const uint32_t prev_raw = LoadBE32(base + node);
    StoreBE32(base + (next_raw & 0xFFFFFFFEu), prev_raw);
    const uint32_t next_raw2 = LoadBE32(base + node + 4u);
    const uint32_t prev_ptr = LoadBE32(base + node) & 0xFFFFFFFEu;
    StoreBE32(base + prev_ptr, next_raw2);
    const uint32_t saved_next = ((next_raw & 1u) != 0) ? 0u : next_raw;
    const uint32_t bytes = (LoadBE32(base + cur + 12u) + 4u) << 2;
    ctx.r3.u64 = self;
    ctx.r4.u64 = cur;
    ctx.r5.u64 = bytes;
    sub_82A5BF10(ctx, base);
    cur = saved_next;
  }
}

// sub_82CF3168 (crackdown2_recomp.61.cpp:26366, 115L, 12c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82CF3168) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82CF3168(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t state = ctx.r4.u32;
  sub_82CF2758(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0 || (LoadBE8(base + self + 61u) & 4u) == 0) {
    ctx.r3.s64 = 1;
    return;
  }
  uint32_t res;
  switch (state) {
    case 1u:
      ctx.r3.u64 = obj;
      sub_82D12B78(ctx, base);
      res = ctx.r3.u32;
      break;
    case 2u:
      ctx.r3.u64 = obj;
      sub_82D12C28(ctx, base);
      res = ctx.r3.u32;
      break;
    case 4u:
      ctx.r3.u64 = obj;
      sub_82D12CD8(ctx, base);
      res = ctx.r3.u32;
      break;
    case 8u:
      ctx.r3.u64 = obj;
      sub_82D12D88(ctx, base);
      res = ctx.r3.u32;
      break;
    default:
      res = LoadBE32(base + frame.sp + 80u);
      break;
  }
  ctx.r3.s64 = (res == 1u) ? 0 : 1;
}

// sub_82E0B980 (crackdown2_recomp.88.cpp:28591, 128L, 12c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82E0B980) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E0B980(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  ctx.r3.u64 = arg;
  sub_82DF79D8(ctx, base);
  if (ctx.r3.u32 != 0) {
    const uint32_t tmp = frame.sp + 80u;
    ctx.r3.u64 = tmp;
    ctx.r4.u64 = arg;
    ctx.r5.s64 = 0;
    sub_82DF93E0(ctx, base);
    const uint32_t old_tmp_obj = LoadBE32(base + frame.sp + 104u);
    if (old_tmp_obj != 0) {
      ctx.r3.u64 = old_tmp_obj;
      sub_82D98D70(ctx, base);
    }
    const uint16_t flags = LoadBE16(base + frame.sp + 122u);
    StoreBE32(base + frame.sp + 104u, 0);
    StoreBE16(base + frame.sp + 122u, static_cast<uint16_t>(flags | 512u));
    ctx.r3.u64 = self;
    sub_82DFACC0(ctx, base);
    ctx.r4.u64 = tmp;
    sub_82E06660(ctx, base);
    const uint32_t new_ptr = ctx.r3.u32;
    const uint32_t old_member = LoadBE32(base + self + 28u);
    if (old_member != 0) {
      ctx.r3.u64 = old_member;
      sub_82D98DC8(ctx, base);
    }
    StoreBE32(base + self + 28u, new_ptr);
    ctx.r3.u64 = tmp;
    sub_82DA70B0(ctx, base);
    return;
  }
  ctx.r3.u64 = self;
  sub_82DFACC0(ctx, base);
  ctx.r4.u64 = arg;
  sub_82E06660(ctx, base);
  const uint32_t new_ptr = ctx.r3.u32;
  const uint32_t old_member = LoadBE32(base + self + 28u);
  if (old_member != 0) {
    ctx.r3.u64 = old_member;
    sub_82D98DC8(ctx, base);
  }
  StoreBE32(base + self + 28u, new_ptr);
}

// sub_82E19470 (crackdown2_recomp.252.cpp:27971, 25L, 12c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E19470) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82E19470(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self + 40u);
  if (static_cast<uint32_t>(idx - 1u) >= 2u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + self + ((idx + 7u) << 2));
}

// sub_8258D798 (crackdown2_recomp.58.cpp:8115, 172L, 12c/8u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_8258D798) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8258D798(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32;
  const uint32_t owner = LoadBE32(base + self + 16u);
  if ((LoadBE8(base + owner + 337u) & 0x40u) != 0) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    ctx.r5.u64 = flag;
    sub_8258CA88(ctx, base);
    return;
  }
  if ((LoadBE8(base + self + 93u) & 0x20u) == 0) {
    ctx.r3.u64 = self;
    sub_8258E740(ctx, base);
  }
  ctx.r3.u64 = self;
  sub_8258E9E0(ctx, base);
  if ((flag & 0xFFu) == 0) {
    const uint32_t owner2 = LoadBE32(base + self + 16u);
    const uint32_t target = LoadBE32(base + owner2 + 304u);
    const uint32_t vtbl = LoadBE32(base + target);
    ctx.r3.u64 = target;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 196u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) != 0) {
      const float f0 = LoadBEF32(base + 0x820F7680u);
      const uint8_t b84 = LoadBE8(base + frame.sp + 84u);
      const uint8_t b107 = LoadBE8(base + frame.sp + 107u);
      const uint32_t owner3 = LoadBE32(base + self + 16u);
      StoreBE8(base + frame.sp + 107u, static_cast<uint8_t>(b107 & 0x3Fu));
      StoreBEF32(base + frame.sp + 112u, f0);
      StoreBE32(base + frame.sp + 100u, 0);
      StoreBE32(base + frame.sp + 88u, 0x82155680u);
      StoreBE8(base + frame.sp + 105u, 0);
      StoreBE8(base + frame.sp + 106u, 1);
      StoreBE32(base + frame.sp + 80u, 0x82114C14u);
      StoreBE8(base + frame.sp + 104u, 2);
      StoreBE32(base + frame.sp + 108u, 1);
      StoreBE8(base + frame.sp + 84u, static_cast<uint8_t>(b84 | 0x80u));
      ctx.r3.u64 = owner3;
      ctx.r4.u64 = frame.sp + 80u;
      ctx.r5.s64 = 2;
      sub_82227420(ctx, base);
      ctx.r3.u64 = frame.sp + 80u;
      sub_825780A8(ctx, base);
      return;
    }
  }
  ctx.r3.u64 = self;
  sub_8258D160(ctx, base);
}

// sub_826DFB18 (crackdown2_recomp.222.cpp:12235, 112L, 12c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_826DFB18) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_826DFB18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 32);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  uint32_t obj = (arg == 0) ? 0u : (arg + 28u);
  const uint32_t tmp_node = frame.sp + 16u;
  StoreBE32(base + frame.sp + 28u, obj);
  StoreBE32(base + tmp_node, 0x82155680u);
  if (obj != 0) {
    StoreBE32(base + frame.sp + 24u, obj + 4u);
    const uint32_t prev = LoadBE32(base + obj + 8u);
    StoreBE32(base + frame.sp + 20u, prev);
    StoreBE32(base + obj + 8u, tmp_node);
    StoreBE32(base + LoadBE32(base + frame.sp + 20u) + 8u, tmp_node);
    obj = LoadBE32(base + frame.sp + 28u);
  }
  const uint32_t node = self + 52u;
  if (LoadBE32(base + self + 64u) != 0) {
    const uint32_t p = LoadBE32(base + node + 8u);
    const uint32_t n = LoadBE32(base + node + 4u);
    StoreBE32(base + p + 4u, n);
    const uint32_t p2 = LoadBE32(base + node + 8u);
    const uint32_t n2 = LoadBE32(base + node + 4u);
    StoreBE32(base + n2 + 8u, p2);
    obj = LoadBE32(base + frame.sp + 28u);
  }
  StoreBE32(base + node + 12u, obj);
  if (obj == 0) {
    return;
  }
  StoreBE32(base + node + 8u, obj + 4u);
  StoreBE32(base + node + 4u, LoadBE32(base + obj + 8u));
  StoreBE32(base + obj + 8u, node);
  StoreBE32(base + LoadBE32(base + node + 4u) + 8u, node);
  if (LoadBE32(base + frame.sp + 28u) == 0) {
    return;
  }
  const uint32_t saved_r11 = LoadBE32(base + frame.sp + 24u);
  const uint32_t saved_r10 = LoadBE32(base + frame.sp + 20u);
  StoreBE32(base + saved_r11 + 4u, saved_r10);
  const uint32_t saved_r8 = LoadBE32(base + frame.sp + 20u);
  const uint32_t saved_r9 = LoadBE32(base + frame.sp + 24u);
  StoreBE32(base + saved_r8 + 8u, saved_r9);
}

// sub_827540F8 (crackdown2_recomp.139.cpp:12231, 93L, 12c/8u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_827540F8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_827540F8(ctx, base);
    return;
  }
  const uint32_t base_ptr = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t ptr = base_ptr + idx;
  const int8_t b8 = static_cast<int8_t>(LoadBE8(base + ptr + 8u));
  int32_t clamped;
  if (b8 > 5) {
    clamped = 5;
  } else if (b8 < 1) {
    clamped = 1;
  } else {
    clamped = b8;
  }
  const uint32_t b14 = LoadBE8(base + ptr + 14u);
  const uint32_t tbl = LoadBE32(base + 0x83800FBCu);
  const uint32_t tbl_idx = b14 + ((idx + 58u) * 5u);
  const uint32_t raw_int = LoadBE32(base + tbl + (tbl_idx << 2));
  const float num = LoadBEF32(base + base_ptr + ((idx + 5u) << 2));
  const double den = static_cast<double>(static_cast<float>(static_cast<double>(raw_int)));
  const double quot = static_cast<double>(static_cast<float>(static_cast<double>(num) / den));
  int32_t q;
  if (std::isnan(quot) || quot <= static_cast<double>(INT_MIN)) {
    q = INT_MIN;
  } else if (quot >= static_cast<double>(INT_MAX)) {
    q = INT_MAX;
  } else {
    q = static_cast<int32_t>(quot);
  }
  const uint32_t diff = static_cast<uint32_t>(q) + static_cast<uint32_t>(clamped) - 6u;
  const uint32_t clz = (diff == 0 ? 32u : static_cast<uint32_t>(__builtin_clz(diff)));
  ctx.r3.u64 = (clz >> 5) & 1u;
}

// sub_829C29C0 (crackdown2_recomp.252.cpp:17366, 132L, 12c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_829C29C0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829C29C0(ctx, base);
    return;
  }
  const uint32_t r10 = ctx.r4.u32;
  const uint32_t r3_out = ctx.r5.u32;
  const uint32_t r4_out = ctx.r6.u32;
  const uint32_t tmp11 = ((r10 >> 20) & 0x700u) | (r10 & ~0x700u);
  const uint32_t code = (tmp11 >> 8) & 0x1Fu;
  const uint32_t r6_out = LoadBE32(base + 0x83066A40u + (code << 2));
  uint32_t r5_out;
  if (code == 19u) {
    r5_out = 0x82032E14u;
  } else if (code <= 1u || code == 5u || code == 6u || code == 15u) {
    r5_out = 0x82032E50u;
    ctx.r7.u64 = r10 & 0x7FFu;
  } else if (code == 3u) {
    r5_out = 0x82032E40u;
    ctx.r7.u64 = r10 & 0x7FFu;
  } else if (code == 14u) {
    r5_out = 0x82032E2Cu;
    ctx.r7.u64 = r10 & 0x7FFu;
  } else {
    r5_out = 0x82032E20u;
    ctx.r7.u64 = static_cast<uint64_t>(r10 & 0x7FFu) + ctx.r7.u64;
  }
  ctx.r3.u64 = r3_out;
  ctx.r4.u64 = r4_out;
  ctx.r5.u64 = r5_out;
  ctx.r6.u64 = r6_out;
  sub_8296EE40(ctx, base);
}

// sub_82BA8EF0 (crackdown2_recomp.227.cpp:22483, 32L, 12c/8u, dir, i64)
REX_HOOK_RAW(sub_82BA8EF0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82BA8EF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE64(base + frame.sp + 120u, ctx.r4.u64);
  ctx.r3.u64 = self;
  ctx.r4.u64 = frame.sp + 120u;
  ctx.r5.s64 = 8;
  ctx.r6.s64 = 1;
  sub_82BA8BB0(ctx, base);
}

// sub_82CE12F8 (crackdown2_recomp.4.cpp:26780, 78L, 12c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82CE12F8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82CE12F8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r4.u32;
  const uint32_t target = ctx.r5.u32;
  uint32_t cur = LoadBE32(base + obj + 40u);
  if (cur == LoadBE32(base + obj + 44u)) {
    ctx.r3.s64 = 29;
    return;
  }
  for (;;) {
    if (LoadBE32(base + cur) == target) {
      break;
    }
    cur += 4u;
    if (cur == LoadBE32(base + obj + 44u)) {
      ctx.r3.s64 = 29;
      return;
    }
  }
  const uint32_t begin = LoadBE32(base + obj + 40u);
  const uint32_t end = LoadBE32(base + obj + 44u);
  const uint32_t count = PpcSraw(end - begin, 2);
  if (count > 1u) {
    StoreBE32(base + cur, LoadBE32(base + end - 4u));
  }
  StoreBE32(base + obj + 44u, LoadBE32(base + obj + 44u) - 4u);
  const uint8_t new_cnt = static_cast<uint8_t>(LoadBE8(base + obj + 57u) - 1u);
  StoreBE8(base + obj + 57u, new_cnt);
  if (new_cnt == 0) {
    StoreBE32(base + obj + 52u, 6u);
  }
  ctx.r3.s64 = 1;
}

// sub_82D46818 (crackdown2_recomp.210.cpp:26693, 130L, 12c/8u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82D46818) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82D46818(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t state = ctx.r4.u32;
  const uint32_t w156 = LoadBE32(base + self + 156u);
  const uint32_t flags = LoadBE32(base + self + 116u);
  StoreBE32(base + self + 156u, (w156 & 0xE1FFFFFFu) | ((state << 25) & 0x1E000000u));
  if ((flags & 0x08000000u) != 0) {
    const uint32_t vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.r4.u64 = state;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) != 0) {
      const uint32_t f = LoadBE32(base + self + 116u);
      if ((f & 0x02000000u) == 0) {
        StoreBE32(base + self + 116u, f | 0x02000000u);
        ctx.r3.u64 = LoadBE32(base + self + 96u);
        sub_82D4C340(ctx, base);
      }
      return;
    }
  }
  uint32_t f = LoadBE32(base + self + 116u);
  if (state == 2u) {
    f |= 0x01000000u;
    StoreBE32(base + self + 116u, f);
    if ((f & 0x02000000u) == 0) {
      StoreBE32(base + self + 116u, f | 0x02000000u);
      ctx.r3.u64 = LoadBE32(base + self + 96u);
      sub_82D4C340(ctx, base);
    }
  } else {
    f &= 0xFEFFFFFFu;
    StoreBE32(base + self + 116u, f);
    if ((f & 0x02000000u) != 0) {
      StoreBE32(base + self + 116u, f & 0xFDFFFFFFu);
      ctx.r3.u64 = LoadBE32(base + self + 96u);
      sub_82D4C3A0(ctx, base);
    }
  }
}

// sub_82DDE260 (crackdown2_recomp.187.cpp:28776, 51L, 12c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82DDE260) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DDE260(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t f0 = LoadBE32(base + src);
  StoreBE32(base + dst, f0);
  const uint32_t f1 = LoadBE32(base + src + 4u);
  StoreBE32(base + dst + 4u, f1);
  if (f0 == 0 && f1 != 0) {
    ctx.r3.u64 = f1;
    sub_82D98DA0(ctx, base);
  }
  ctx.r3.u64 = dst;
}

// sub_82DEA468 (crackdown2_recomp.102.cpp:29377, 64L, 12c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82DEA468) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82DEA468(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  uint32_t stream = LoadBE32(base + self + 788u);
  if (stream == 0) {
    stream = self + 40u;
  }
  const uint32_t end = LoadBE32(base + stream + 48u);
  const uint32_t pos = LoadBE32(base + stream + 44u);
  StoreBE8(base + stream + 21u, 0);
  if (static_cast<int32_t>(end - pos) < 1) {
    ctx.r3.u64 = stream;
    sub_82E199F0(ctx, base);
  }
  const uint32_t cur_pos = LoadBE32(base + stream + 44u);
  const uint32_t buf = LoadBE32(base + stream + 60u);
  const uint8_t ch = LoadBE8(base + buf + cur_pos);
  StoreBE32(base + stream + 44u, cur_pos + 1u);
  ctx.r3.u64 = ch;
}

// sub_82ECDD70 (crackdown2_recomp.68.cpp:30946, 20L, 12c/8u, leaf, i64)
REX_HOOK_RAW(sub_82ECDD70) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82ECDD70(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  const uint32_t fn = LoadBE32(base + vtbl);
  StoreBE32(base + 0x833B72D8u, 0x820D23F0u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82F1CB18 (crackdown2_recomp.219.cpp:31149, 18L, 12c/8u, leaf, i64)
REX_HOOK_RAW(sub_82F1CB18) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F1CB18(ctx, base);
    return;
  }
  const uint32_t off = (ctx.r3.u32 << 1) & 0x1FEu;
  const uint32_t obj = LoadBE32(base + 0x8308D1C0u);
  const uint32_t tbl = LoadBE32(base + obj + 200u);
  const uint32_t val = LoadBE16(base + tbl + off);
  ctx.r3.u64 = val & 0xFFFF8000u;
}

// sub_8246A740 (crackdown2_recomp.89.cpp:6113, 82L, 12c/7u, leaf, fp,i64)
REX_HOOK_RAW(sub_8246A740) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_8246A740(ctx, base);
    return;
  }
  const double f0 = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  const double f1 = ctx.f1.f64;
  if (f1 > f0) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    return;
  }
  const bool lt_or_unord = std::isnan(f1) || std::isnan(f0) || (f1 < f0);
  const double f12 = static_cast<double>(LoadBEF32(base + 0x820F8CE8u + (lt_or_unord ? 4u : 0u)));
  const double f13 = static_cast<double>(LoadBEF32(base + 0x820E3404u));
  ctx.f1.f64 = (f12 >= 0.0) ? f0 : f13;
}

// sub_82953A08 (crackdown2_recomp.47.cpp:19538, 14L, 12c/7u, dir, i64)
REX_HOOK_RAW(sub_82953A08) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82953A08(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 28u, LoadBE32(base + self + 24u));
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.u64 = self + 32u;
  sub_82953348(ctx, base);
}

// sub_82B01618 (crackdown2_recomp.125.cpp:22728, 110L, 12c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82B01618) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B01618(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t alloc = ctx.r5.u32;
  StoreBE32(base + self, alloc);
  ctx.r3.u64 = alloc;
  ctx.r4.s64 = 8;
  ctx.r5.s64 = 15;
  sub_82A6F258(ctx, base);
  const uint32_t head = ctx.r3.u32;
  StoreBE32(base + self + 4u, head);
  StoreBE32(base + head + 4u, head | 1u);
  StoreBE32(base + head, (head + 4u) | 1u);
  const uint32_t cur = LoadBE32(base + self + 4u);
  const uint32_t cur_next = LoadBE32(base + cur + 4u);
  uint32_t bucket = 0;
  bool need_grow = true;
  if ((cur_next & 1u) == 0) {
    const uint32_t cand = (LoadBE32(base + cur) & 0xFFFFFFFEu) - 4u;
    if (cand != 0) {
      const uint32_t sz = LoadBE32(base + cand + 8u);
      const uint32_t cap = LoadBE32(base + cand + 12u);
      if (static_cast<uint32_t>(sz + 1u) <= cap) {
        bucket = cand;
        need_grow = false;
      }
    }
  }
  if (need_grow) {
    ctx.r3.u64 = cur;
    ctx.r4.s64 = 1;
    sub_82AFC528(ctx, base);
    bucket = ctx.r3.u32;
  }
  const uint32_t sz = LoadBE32(base + bucket + 8u);
  StoreBE32(base + bucket + 8u, sz + 1u);
  StoreBE32(base + bucket + ((sz + 4u) << 2), val);
  ctx.r3.u64 = self;
}

// sub_82B6F530 (crackdown2_recomp.29.cpp:21325, 30L, 12c/7u, leaf, i64)
REX_HOOK_RAW(sub_82B6F530) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B6F530(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x82060988u);
  StoreBE32(base + self + 12u, 0x82060988u);
  StoreBE32(base + self + 8u, self + 12u);
  StoreBE32(base + self + 4u, 0);
  StoreBE32(base + self + 16u, self);
  StoreBE32(base + self + 20u, 0);
}

// sub_82F1B870 (crackdown2_recomp.178.cpp:31065, 18L, 12c/7u, leaf, i64)
REX_HOOK_RAW(sub_82F1B870) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82F1B870(ctx, base);
    return;
  }
  const uint32_t off = ctx.r3.u32 << 1;
  const uint32_t tbl = LoadBE32(base + 0x8308D0E0u + 200u);
  const uint32_t val = LoadBE16(base + tbl + off);
  ctx.r3.u64 = val & 0x80u;
}

// sub_829008F8 (crackdown2_recomp.110.cpp:18868, 101L, 12c/6u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_829008F8) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_829008F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t obj = 0x83A05600u;
  const uint32_t lock_obj = obj + 4u;
  uint32_t vtbl = LoadBE32(base + lock_obj);
  ctx.r3.u64 = lock_obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const bool has_work = (LoadBE32(base + obj + 44u) != 0);
  vtbl = LoadBE32(base + lock_obj);
  ctx.r3.u64 = lock_obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 12u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (has_work) {
    sub_82640A58(ctx, base);
    ctx.r3.s64 = 96;
    sub_8264DDA0(ctx, base);
    if (ctx.r3.u32 != 0) {
      ctx.r4.u64 = obj;
      ctx.r5.s64 = 0;
      sub_828FF8F8(ctx, base);
    } else {
      ctx.r3.s64 = 0;
    }
    sub_82902C38(ctx, base);
  }
}

// sub_82AC7E40 (crackdown2_recomp.208.cpp:19907, 79L, 12c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82AC7E40) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82AC7E40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t word8 = LoadBE32(base + self + 8u);
  if ((word8 & 0x3F80u) == 16000u) {
    const uint32_t page = LoadBE32(base + (self & 0xFFFFF000u));
    const uint32_t p148 = LoadBE32(base + page + 148u);
    const uint32_t p40 = LoadBE32(base + p148 + 40u);
    if (((~p40 >> 14) & 1u) == 0) {
      ctx.r3.s64 = 0;
      return;
    }
    const uint32_t w20 = LoadBE32(base + self + 20u);
    const uint32_t v = PpcSrw((w20 >> 2) & 0xFFu, idx << 1);
    ctx.r3.u64 = v & 3u;
    return;
  }
  if ((word8 & 0x01000000u) != 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t h14 = LoadBE16(base + self + 14u);
  const uint32_t sh = (idx << 2) & 0xFFFCu;
  const uint32_t nib = PpcSrw(h14, sh) & 0xFu;
  if ((nib & 4u) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = ((nib & 2u) != 0) ? 2u : 1u;
}

// sub_82AFCAC0 (crackdown2_recomp.210.cpp:20948, 154L, 12c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82AFCAC0) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82AFCAC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t tag = LoadBE32(base + node + 4u);
  const uint32_t kind = tag & 3u;
  if (kind == 0u) {
    const uint32_t r11_raw = LoadBE32(base + self + 4u);
    const uint32_t r5 = LoadBE32(base + self + 564u);
    const uint32_t masked = ((r11_raw & 1u) != 0) ? 0u : r11_raw;
    bool use_34580 = false;
    if (r5 != masked) {
      const uint32_t idx = (tag >> 17) & 0x7FFFu;
      const uint32_t arr = LoadBE32(base + self + 12u);
      const uint32_t entry_flags = LoadBE32(base + arr + (idx * 40u) + 4u);
      if ((entry_flags & 4u) != 0 || (LoadBE32(base + self + 44u) & 2u) != 0) {
        use_34580 = true;
      }
    }
    const uint32_t tag2 = LoadBE32(base + node + 4u);
    if (use_34580) {
      ctx.r3.u64 = frame.sp + 80u;
      ctx.r4.u64 = self;
      ctx.r5.u64 = r5;
      ctx.r6.u64 = (tag2 >> 17) & 0x7FFFu;
      ctx.r7.u64 = (tag2 >> 2) & 0x3FFFu;
      sub_82B34580(ctx, base);
    } else {
      ctx.r3.u64 = frame.sp + 88u;
      ctx.r4.u64 = self;
      ctx.r5.u64 = (tag2 >> 17) & 0x7FFFu;
      ctx.r6.u64 = (tag2 >> 2) & 0x3FFFu;
      sub_82B39EC0(ctx, base);
    }
    ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
    return;
  }
  if (kind == 1u) {
    ctx.r3.u64 = LoadBE32(base + node);
    return;
  }
  if (kind == 2u) {
    const uint32_t p = LoadBE32(base + node);
    ctx.r3.u64 = LoadBE32(base + p + 12u);
    return;
  }
  const uint32_t inner = LoadBE32(base + node);
  if ((tag & 0x10000u) != 0) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = inner;
    ctx.r5.u64 = LoadBE64(base + inner);
    ctx.r6.s64 = 0;
    sub_82AFBA60(ctx, base);
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = inner;
  sub_82AFCAC0(ctx, base);
}

// sub_82B32A00 (crackdown2_recomp.6.cpp:21216, 136L, 12c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B32A00) {
  if (!Wave21NativeHooksEnabled() || !base) {
    __imp__sub_82B32A00(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r4.u32;
  uint32_t counter = 1u;
  uint32_t slot_ptr;
  uint32_t raw_ptr;
  if ((LoadBE32(base + obj + 20u) & 1u) != 0) {
    if ((LoadBE32(base + obj + 28u) & 1u) != 0) {
      raw_ptr = LoadBE32(base + obj + 36u);
      slot_ptr = obj + 32u;
    } else {
      raw_ptr = LoadBE32(base + obj + 28u);
      slot_ptr = obj + 24u;
    }
  } else {
    raw_ptr = LoadBE32(base + obj + 20u);
    slot_ptr = obj + 16u;
  }
  uint32_t cur = ((raw_ptr & 1u) != 0) ? 0u : raw_ptr;
  while (cur != 0) {
    do {
      const uint32_t w20 = LoadBE32(base + cur + 20u);
      const uint32_t w8 = LoadBE32(base + cur + 8u);
      StoreBE32(base + cur + 20u, (w20 & 0x7u) | (counter << 3));
      StoreBE32(base + cur + 8u, w8 | 0x40000000u);
      if (counter < 0x1FFFFFFFu) {
        ++counter;
      }
      cur = LoadBE32(base + (cur & 0xFFFFFFFEu) + 40u);
    } while ((cur & 1u) == 0 && cur != 0);
    const uint32_t slot32 = obj + 32u;
    if (slot_ptr == slot32) {
      return;
    }
    const uint32_t slot24 = obj + 24u;
    if (slot_ptr != slot24 && (LoadBE32(base + obj + 28u) & 1u) == 0) {
      cur = LoadBE32(base + slot24 + 4u);
      slot_ptr = slot24;
    } else {
      cur = LoadBE32(base + slot32 + 4u);
      slot_ptr = slot32;
    }
    if ((cur & 1u) != 0) {
      return;
    }
  }
}
