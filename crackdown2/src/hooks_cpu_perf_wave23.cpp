// Wave 23 native C++ replacements for Crackdown 2 recompiled functions.
// 180 clean hooks across crackdown2_recomp.*.cpp (<=200L, no VMX/varargs/trap/switch/EH/r13/mftb).
// Every hook is guarded by Wave23NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE23 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave23NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE23");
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

// ===== Wave 23 Part 1 (45 hooks) =====

// sub_82CFF068 (crackdown2_recomp.55.cpp:27141, 141L, 10c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82CFF068) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CFF068(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t target = ctx.r4.u32;
  const uint32_t src = ctx.r5.u32;
  uint32_t found = 0;
  if (target != 0 && src != 0) {
    if (target == src) {
      ctx.r3.s64 = 1;
      return;
    }
    const uint32_t mgr = LoadBE32(base + 0x832E129Cu);
    ctx.r3.u64 = static_cast<uint32_t>(mgr + 4u);
    ctx.r4.u64 = src;
    sub_82CD9E28(ctx, base);
    const uint32_t obj = ctx.r3.u32;
    if (obj != 0) {
      uint32_t node = LoadBE32(base + obj + 16u);
      uint32_t alt = LoadBE32(base + obj + 20u);
      while (node != 0) {
        if (target == LoadBE32(base + node + 12u)) {
          found = 1;
          break;
        }
        if (alt == 0) {
          alt = LoadBE32(base + node + 20u);
        }
        node = LoadBE32(base + node + 16u);
      }
      if ((found & 0xFFu) == 0 && alt != 0) {
        while (alt != 0) {
          if (target == LoadBE32(base + alt + 12u)) {
            found = 1;
            break;
          }
          alt = LoadBE32(base + alt + 20u);
        }
      }
      const uint32_t vtbl = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  ctx.r3.u64 = found;
}

// sub_82E85F18 (crackdown2_recomp.17.cpp:30443, 72L, 10c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82E85F18) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E85F18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arr = LoadBE32(base + self);
  if (arr != 0) {
    uint32_t ctr = LoadBE32(base + arr + 4u) + 1u;
    uint32_t off = 0;
    do {
      const uint32_t entry = static_cast<uint32_t>(off + LoadBE32(base + self));
      if (LoadBE32(base + entry + 8u) != 0xFFFFFFFEu) {
        StoreBE32(base + entry + 8u, 0xFFFFFFFEu);
      }
      off += 8u;
      --ctr;
    } while (ctr != 0);
    ctx.r3.u64 = LoadBE32(base + self);
    sub_82D988C0(ctx, base);
    StoreBE32(base + self, 0);
  }
}

// sub_82209C58 (crackdown2_recomp.82.cpp:205, 90L, 10c/6u, dir, fp,i64)
REX_HOOK_RAW(sub_82209C58) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82209C58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  StoreBEF32(base + frame.sp + 116u, static_cast<float>(ctx.f1.f64));
  StoreBEF32(base + frame.sp + 124u, static_cast<float>(ctx.f2.f64));
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 116u);
  sub_8223F4B8(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 124u);
  sub_8223F4B8(ctx, base);
  const double f13 = static_cast<double>(LoadBEF32(base + frame.sp + 116u));
  const double f12 = static_cast<double>(LoadBEF32(base + frame.sp + 124u));
  const double f1 = static_cast<double>(static_cast<float>(f12 - f13));
  const double f0 = static_cast<double>(LoadBEF32(base + 0x820E1B44u));
  if (f1 > f0) {
    const double t = static_cast<double>(static_cast<float>(f1 - f0));
    const double u = static_cast<double>(static_cast<float>(f0 - t));
    ctx.f1.f64 = u;
    ctx.f1.u64 ^= 0x8000000000000000ull;
    return;
  }
  const double f13_lo = static_cast<double>(LoadBEF32(base + 0x820F906Cu));
  if (f1 < f13_lo) {
    const double s = static_cast<double>(static_cast<float>(f1 + f0));
    const double d = static_cast<double>(static_cast<float>(f13_lo - s));
    ctx.f1.f64 = d;
    ctx.f1.u64 ^= 0x8000000000000000ull;
    return;
  }
  ctx.f1.f64 = f1;
}

// sub_8230E608 (crackdown2_recomp.73.cpp:2217, 52L, 10c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_8230E608) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8230E608(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  uint32_t result = 0;
  if (LoadBE8(base + self + 26u) != 0) {
    ctx.r3.u64 = self;
    sub_82602708(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0 && LoadBE32(base + self + 60u) != 0) {
      result = 1;
    }
  }
  ctx.r3.u64 = result;
}

// sub_828FC8A8 (crackdown2_recomp.8.cpp:16903, 116L, 10c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_828FC8A8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_828FC8A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  const int32_t arg4_s32 = ctx.r4.s32;
  const uint32_t arg4_u32 = ctx.r4.u32;
  sub_82528920(ctx, base);
  if (ctx.r3.s32 == 9) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83801614u);
  ctx.r4.s64 = 9;
  sub_82840710(ctx, base);
  if (ctx.r3.u32 != 0 && LoadBE32(base + ctx.r3.u32 + 588u) != 0) {
    return;
  }
  sub_82528920(ctx, base);
  if (ctx.r3.s32 == 8 && (arg4_s32 <= 4 || arg4_s32 >= 7)) {
    return;
  }
  sub_82760628(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.u64 = arg4_u32 & 0xFFu;
    sub_8275C998(ctx, base);
  }
  sub_82253390(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    return;
  }
  StoreBE8(base + frame.sp + 80u, static_cast<uint8_t>(arg3 & 0xFFu));
  const uint32_t tbl_off = (arg4_u32 << 2) & 0xFFFFFFFCu;
  const uint32_t val = LoadBE32(base + static_cast<uint32_t>(tbl_off + 0x830904B4u));
  StoreBE32(base + frame.sp + 84u, val);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_828FCD60(ctx, base);
}

// sub_8291C9A0 (crackdown2_recomp.187.cpp:17196, 60L, 10c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_8291C9A0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8291C9A0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int64_t r4_s64 = ctx.r4.s64;
  const uint32_t r4_u32 = ctx.r4.u32;
  const uint32_t r5_u32 = ctx.r5.u32;
  const uint32_t ptr_off = (static_cast<uint32_t>(r4_s64 + 3180) << 2) & 0xFFFFFFFCu;
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(ptr_off + self));
  if (ptr != 0) {
    uint32_t field = (LoadBE32(base + ptr + 44u) >> 6) & 0xFu;
    const uint32_t entry = static_cast<uint32_t>(
        static_cast<uint64_t>(r4_s64 + 48) * 24ull + ctx.r3.u64);
    if (field >= r5_u32) {
      field = r5_u32;
    }
    uint32_t w = LoadBE32(base + entry + 16u);
    w = ((field << 6) & 0x3C0u) | (w & 0xFFFFFC3Fu);
    StoreBE32(base + entry + 16u, w);
    const uint32_t shift = static_cast<uint32_t>(r4_s64 + 32);
    const uint64_t bit = PpcSrd(0x8000000000000000ull, shift);
    StoreBE64(base + self + 24u, bit | LoadBE64(base + self + 24u));
  }
  StoreBE8(base + static_cast<uint32_t>(self + r4_u32 + 12152u),
           static_cast<uint8_t>(r5_u32 & 0xFFu));
}

// sub_82B87E90 (crackdown2_recomp.152.cpp:22931, 74L, 10c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B87E90) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B87E90(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t kind = LoadBE8(base + self + 52u) & 0xFu;
  if (kind == 1u || kind == 2u) {
    const uint32_t v = LoadBE32(base + self + 36u);
    ctx.r3.u64 = (((v >> 3) & 0x7FFFu) + 1u) & 0xFFFFu;
    return;
  }
  const uint32_t mode = (LoadBE32(base + self + 48u) >> 9) & 0x3u;
  if (mode == 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t v = LoadBE32(base + self + 36u);
  if (mode == 2u) {
    ctx.r3.u64 = (((v >> 11) & 0x7FFu) + 1u) & 0xFFFFu;
    return;
  }
  ctx.r3.u64 = (((v >> 13) & 0x1FFFu) + 1u) & 0xFFFFu;
}

// sub_82D1AB28 (crackdown2_recomp.210.cpp:26290, 47L, 10c/6u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82D1AB28) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82D1AB28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + self + 4u);
  ctx.r3.u64 = obj;
  if (obj != 0) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + self + 4u, 0);
  }
}

// sub_82DB3108 (crackdown2_recomp.185.cpp:27785, 75L, 10c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB3108) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DB3108(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t r3_in = ctx.r3.u64;
  constexpr uint32_t kTbl = 0x820C2FB8u;
  ctx.r3.u64 = 0x820C2240u;
  ctx.r4.u64 = r3_in;
  sub_82DA97D0(ctx, base);
  if (ctx.r3.s32 != 0) {
    StoreBE16(base + frame.sp + 80u, static_cast<uint16_t>(r3_in & 0xFFFFu));
    ctx.r3.u64 = kTbl;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 673;
    ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r7.u64 = 0x82DB2F80u;
    sub_82DB3018(ctx, base);
    const uint32_t off = (ctx.r3.u32 << 2) & 0xFFFFFFFCu;
    ctx.r3.u64 = LoadBE16(base + static_cast<uint32_t>(off + (kTbl + 2u)));
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(r3_in) & 0xFFFFu;
}

// sub_82DB4910 (crackdown2_recomp.96.cpp:26178, 79L, 10c/6u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82DB4910) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DB4910(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t other = ctx.r4.u32;
  const uint32_t vtbl = LoadBE32(base + other);
  ctx.r3.u64 = other;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const int32_t code = ctx.r3.s32;
  ctx.r3.u64 = self;
  if (code >= 2 && code <= 5) {
    ctx.r4.u64 = static_cast<uint32_t>(other - 104u);
    sub_82DB4448(ctx, base);
    return;
  }
  ctx.r4.u64 = static_cast<uint32_t>(other - 16u);
  sub_82DB4820(ctx, base);
}

// sub_822A6F60 (crackdown2_recomp.135.cpp:1477, 197L, 10c/5u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_822A6F60) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_822A6F60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x83800F88u);
  if (mgr == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t inner = LoadBE32(base + mgr + 136u);
  if (inner == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t sub = static_cast<uint32_t>(inner - 28u);
  if (sub == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = sub;
  sub_823709D8(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    return;
  }
  const int32_t state = static_cast<int32_t>(LoadBE32(base + self + 908u));
  if (state != 1 && state != 2 && state != 3) {
    return;
  }
  const uint32_t len = LoadBE32(base + self + 872u);
  const uint32_t str_obj = static_cast<uint32_t>(self + 848u);
  const uint32_t str_ptr = (len < 8u) ? static_cast<uint32_t>(str_obj + 4u)
                                      : LoadBE32(base + str_obj + 4u);
  const uint32_t target = LoadBE32(base + self + 876u);
  const uint32_t extra = (state != 3) ? LoadBE32(base + self + 940u) : 0u;
  const uint32_t vtbl = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 56u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = str_ptr;
  if (state == 3) {
    sub_82885210(ctx, base);
    return;
  }
  ctx.r5.u64 = extra;
  if (state == 2) {
    sub_82884EE0(ctx, base);
    return;
  }
  sub_82884B28(ctx, base);
}

// sub_82725B18 (crackdown2_recomp.105.cpp:13501, 114L, 10c/5u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82725B18) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82725B18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (static_cast<int32_t>(LoadBE32(base + self + 60u)) != 3) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x8377A9E8u);
  sub_8267B350(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = LoadBE32(base + 0x8377AB24u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 12u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) != 0 && LoadBE8(base + self + 3795u) == 0) {
    ctx.r3.s64 = 1;
    return;
  }
  vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = LoadBE32(base + 0x8377AB28u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 12u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0) ? 1u : 0u;
}

// sub_8298EF20 (crackdown2_recomp.113.cpp:18914, 133L, 10c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_8298EF20) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8298EF20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t node = ctx.r3.u32;
  if (node == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const int32_t kind = static_cast<int32_t>(LoadBE32(base + node + 4u));
  switch (kind) {
    case 1:
      ctx.r3.u64 = LoadBE32(base + node + 8u);
      sub_8298EF20(ctx, base);
      if (ctx.r3.u32 != 0) {
        return;
      }
      ctx.r3.u64 = LoadBE32(base + node + 12u);
      sub_8298EF20(ctx, base);
      if (ctx.r3.u32 != 0) {
        return;
      }
      ctx.r3.s64 = 0;
      return;
    case 3:
      ctx.r3.u64 = static_cast<uint32_t>(node + 16u);
      return;
    case 6: {
      const uint32_t p = LoadBE32(base + node + 20u);
      ctx.r3.u64 = (p != 0) ? static_cast<uint32_t>(p + 16u) : 0u;
      return;
    }
    case 12:
      ctx.r3.u64 = LoadBE32(base + node + 20u);
      sub_8298EF20(ctx, base);
      if (ctx.r3.u32 != 0) {
        return;
      }
      ctx.r3.u64 = LoadBE32(base + node + 24u);
      sub_8298EF20(ctx, base);
      if (ctx.r3.u32 != 0) {
        return;
      }
      ctx.r3.u64 = LoadBE32(base + node + 28u);
      sub_8298EF20(ctx, base);
      if (ctx.r3.u32 != 0) {
        return;
      }
      ctx.r3.u64 = LoadBE32(base + node + 32u);
      sub_8298EF20(ctx, base);
      if (ctx.r3.u32 != 0) {
        return;
      }
      ctx.r3.s64 = 0;
      return;
    case 14:
      ctx.r3.u64 = static_cast<uint32_t>(node + 48u);
      return;
    default:
      ctx.r3.s64 = 0;
      return;
  }
}

// sub_82A5A928 (crackdown2_recomp.253.cpp:16074, 60L, 10c/5u, dir, i64)
REX_HOOK_RAW(sub_82A5A928) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A5A928(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg = ctx.r4.u64;
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8216E778u;
  sub_82A58BB0(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8210F610u;
  ctx.r5.u64 = arg;
  sub_82A58120(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8216E788u;
  sub_82A58BB0(ctx, base);
}

// sub_82A6EBA8 (crackdown2_recomp.180.cpp:20577, 42L, 10c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A6EBA8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A6EBA8(ctx, base);
    return;
  }
  const uint32_t v = (LoadBE32(base + ctx.r3.u32 + 8u) >> 7) & 0x7Fu;
  ctx.r3.u64 = (v == 84u || v == 85u || v == 86u || v == 87u || v == 89u || v == 90u)
                   ? 1u
                   : 0u;
}

// sub_82B01598 (crackdown2_recomp.166.cpp:21117, 75L, 10c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82B01598) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B01598(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t val = ctx.r4.u64;
  uint32_t buf = 0;
  bool need_grow = (LoadBE32(base + self + 4u) & 1u) != 0;
  if (!need_grow) {
    const uint32_t raw = LoadBE32(base + self) & 0xFFFFFFFEu;
    const uint32_t cand = static_cast<uint32_t>(raw - 4u);
    if (cand == 0) {
      need_grow = true;
    } else {
      buf = cand;
      const uint32_t used = LoadBE32(base + buf + 8u) + 1u;
      const uint32_t cap = LoadBE32(base + buf + 12u);
      if (used > cap) {
        need_grow = true;
      }
    }
  }
  if (need_grow) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    sub_82AFC308(ctx, base);
    buf = ctx.r3.u32;
  }
  const uint32_t idx = LoadBE32(base + buf + 8u);
  const uint32_t off = ((idx + 2u) << 3) & 0xFFFFFFF8u;
  StoreBE32(base + buf + 8u, idx + 1u);
  StoreBE64(base + static_cast<uint32_t>(off + buf), val);
}

// sub_82BD57D0 (crackdown2_recomp.21.cpp:23140, 65L, 10c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82BD57D0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BD57D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = static_cast<uint32_t>(ctx.r3.u32 + 80u);
  const uint32_t val = ctx.r4.u32;
  if (LoadBE32(base + vec + 4u) == (LoadBE32(base + vec + 8u) & 0x3FFFFFFFu)) {
    ctx.r3.u64 = vec;
    ctx.r4.s64 = 4;
    sub_82BA4B18(ctx, base);
  }
  const uint32_t count = LoadBE32(base + vec + 4u);
  const uint32_t data = LoadBE32(base + vec);
  StoreBE32(base + static_cast<uint32_t>(((count << 2) & 0xFFFFFFFCu) + data), val);
  StoreBE32(base + vec + 4u, LoadBE32(base + vec + 4u) + 1u);
}

// sub_82D9F378 (crackdown2_recomp.62.cpp:28774, 55L, 10c/5u, dir, fp,i64)
REX_HOOK_RAW(sub_82D9F378) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82D9F378(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = static_cast<uint32_t>(self + 32u);
  sub_82DACC38(ctx, base);
  StoreBE32(base + self + 4u, 0);
  const uint64_t f13 = LoadBE64(base + 0x82023950u);
  StoreBE32(base + self, 0);
  const uint64_t f0 = LoadBE64(base + 0x820A9C40u);
  StoreBE64(base + self + 24u, f13);
  StoreBE64(base + self + 16u, f0);
  StoreBE64(base + self + 8u, f0);
  ctx.r3.u64 = self;
}

// sub_82311D00 (crackdown2_recomp.171.cpp:2470, 124L, 10c/4u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82311D00) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82311D00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t key_ptr = ctx.r4.u32;
  uint32_t bound = LoadBE32(base + self + 4u);
  uint32_t node = LoadBE32(base + bound + 4u);
  if (LoadBE8(base + node + 25u) == 0) {
    const uint8_t key = LoadBE8(base + key_ptr);
    do {
      if (LoadBE8(base + node + 12u) < key) {
        node = LoadBE32(base + node + 8u);
      } else {
        bound = node;
        node = LoadBE32(base + node);
      }
    } while (LoadBE8(base + node + 25u) == 0);
  }
  const uint32_t head = LoadBE32(base + self + 4u);
  if (bound != head && LoadBE8(base + key_ptr) >= LoadBE8(base + bound + 12u)) {
    ctx.r3.u64 = static_cast<uint32_t>(bound + 16u);
    return;
  }
  const uint8_t key = LoadBE8(base + key_ptr);
  const float f0 = LoadBEF32(base + 0x820F7680u);
  StoreBE8(base + frame.sp + 84u, 0);
  StoreBE8(base + frame.sp + 85u, 0);
  StoreBE8(base + frame.sp + 86u, 0);
  StoreBEF32(base + frame.sp + 80u, f0);
  StoreBE8(base + frame.sp + 87u, 0);
  StoreBE8(base + frame.sp + 88u, key);
  const uint64_t pair = LoadBE64(base + frame.sp + 80u);
  StoreBE64(base + frame.sp + 92u, pair);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r4.u64 = self;
  ctx.r5.u64 = bound;
  ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 88u);
  sub_824791A8(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(LoadBE32(base + ctx.r3.u32) + 16u);
}

// sub_8285B508 (crackdown2_recomp.167.cpp:16471, 52L, 10c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_8285B508) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8285B508(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t next_val = ctx.r4.u32;
  const uint32_t cur_val = LoadBE32(base + self + 104u);
  if (cur_val != next_val) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = cur_val;
    sub_8285B560(ctx, base);
    StoreBE32(base + self + 104u, next_val);
    ctx.r3.u64 = self;
    ctx.r4.u64 = next_val;
    sub_8285B648(ctx, base);
  }
}

// sub_82E1A5C0 (crackdown2_recomp.76.cpp:29566, 99L, 10c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82E1A5C0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E1A5C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint8_t bits_left = LoadBE8(base + self + 21u);
  if (bits_left == 0) {
    const uint32_t end_pos = LoadBE32(base + self + 48u);
    const uint32_t cur_pos = LoadBE32(base + self + 44u);
    StoreBE8(base + self + 21u, 0);
    if (static_cast<int32_t>(end_pos - cur_pos) < 1) {
      ctx.r3.u64 = self;
      ctx.r4.s64 = 1;
      sub_82E19860(ctx, base);
    }
    const uint32_t pos = LoadBE32(base + self + 44u);
    const uint32_t data = LoadBE32(base + self + 60u);
    const uint32_t byte_val = LoadBE8(base + static_cast<uint32_t>(data + pos));
    StoreBE32(base + self + 44u, pos + 1u);
    StoreBE8(base + self + 21u, 7);
    StoreBE8(base + self + 20u, static_cast<uint8_t>(byte_val & 0x7Fu));
    ctx.r3.u64 = (byte_val >> 7) & 0x1FFFFFFu;
    return;
  }
  const uint32_t new_left = (static_cast<uint32_t>(bits_left) + 255u) & 0xFFu;
  const uint32_t buf = LoadBE8(base + self + 20u);
  StoreBE8(base + self + 21u, static_cast<uint8_t>(new_left));
  ctx.r3.u64 = PpcSrw(buf, new_left);
  const uint32_t masked = (PpcSlw(1u, new_left) + 255u) & buf;
  StoreBE8(base + self + 20u, static_cast<uint8_t>(masked & 0xFFu));
}

// sub_82EEEA38 (crackdown2_recomp.147.cpp:31560, 60L, 10c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EEEA38) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EEEA38(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 0u);
  StoreBE32(base + x + 0u, LoadBE32(base + y + 8u));
  const uint32_t y_right = LoadBE32(base + y + 8u);
  if (LoadBE8(base + y_right + 81u) == 0) {
    StoreBE32(base + y_right + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t p = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + p + 8u)) {
      StoreBE32(base + p + 8u, y);
    } else {
      StoreBE32(base + p + 0u, y);
    }
  }
  StoreBE32(base + y + 8u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82EEEE60 (crackdown2_recomp.17.cpp:31462, 60L, 10c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EEEE60) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EEEE60(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 8u);
  StoreBE32(base + x + 8u, LoadBE32(base + y + 0u));
  const uint32_t y_left = LoadBE32(base + y + 0u);
  if (LoadBE8(base + y_left + 81u) == 0) {
    StoreBE32(base + y_left + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t p = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + p + 0u)) {
      StoreBE32(base + p + 0u, y);
    } else {
      StoreBE32(base + p + 8u, y);
    }
  }
  StoreBE32(base + y + 0u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82EF3758 (crackdown2_recomp.104.cpp:31859, 60L, 10c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EF3758) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EF3758(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 8u);
  StoreBE32(base + x + 8u, LoadBE32(base + y + 0u));
  const uint32_t y_left = LoadBE32(base + y + 0u);
  if (LoadBE8(base + y_left + 57u) == 0) {
    StoreBE32(base + y_left + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t p = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + p + 0u)) {
      StoreBE32(base + p + 0u, y);
    } else {
      StoreBE32(base + p + 8u, y);
    }
  }
  StoreBE32(base + y + 0u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82EF37C0 (crackdown2_recomp.51.cpp:30845, 60L, 10c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EF37C0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EF37C0(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 0u);
  StoreBE32(base + x + 0u, LoadBE32(base + y + 8u));
  const uint32_t y_right = LoadBE32(base + y + 8u);
  if (LoadBE8(base + y_right + 57u) == 0) {
    StoreBE32(base + y_right + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t p = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + p + 8u)) {
      StoreBE32(base + p + 8u, y);
    } else {
      StoreBE32(base + p + 0u, y);
    }
  }
  StoreBE32(base + y + 8u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82EF52D0 (crackdown2_recomp.65.cpp:32580, 60L, 10c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EF52D0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EF52D0(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 0u);
  StoreBE32(base + x + 0u, LoadBE32(base + y + 8u));
  const uint32_t y_right = LoadBE32(base + y + 8u);
  if (LoadBE8(base + y_right + 21u) == 0) {
    StoreBE32(base + y_right + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t p = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + p + 8u)) {
      StoreBE32(base + p + 8u, y);
    } else {
      StoreBE32(base + p + 0u, y);
    }
  }
  StoreBE32(base + y + 8u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82EF5558 (crackdown2_recomp.247.cpp:29078, 60L, 10c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82EF5558) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EF5558(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 8u);
  StoreBE32(base + x + 8u, LoadBE32(base + y + 0u));
  const uint32_t y_left = LoadBE32(base + y + 0u);
  if (LoadBE8(base + y_left + 21u) == 0) {
    StoreBE32(base + y_left + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 24u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t p = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + p + 0u)) {
      StoreBE32(base + p + 0u, y);
    } else {
      StoreBE32(base + p + 8u, y);
    }
  }
  StoreBE32(base + y + 0u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82F25540 (crackdown2_recomp.204.cpp:30609, 26L, 10c/4u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82F25540) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82F25540(ctx, base);
    return;
  }
  const uint64_t bits = ctx.f1.u64;
  const uint16_t hi = static_cast<uint16_t>(bits >> 48) & 0x800Fu;
  const uint16_t exp = static_cast<uint16_t>(
      (static_cast<uint32_t>(ctx.r4.s32 + 1022) << 4) & 0xFFF0u);
  ctx.f1.u64 = (bits & 0x0000FFFFFFFFFFFFull) |
               (static_cast<uint64_t>(exp | hi) << 48);
}

// sub_823CC0E8 (crackdown2_recomp.78.cpp:3282, 29L, 10c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_823CC0E8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_823CC0E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t head = static_cast<uint32_t>(self + 4480u);
  if (static_cast<uint32_t>(head + 16u) != LoadBE32(base + head)) {
    const uint32_t node = LoadBE32(base + self + 4496u);
    const uint32_t ptr = LoadBE32(base + node + 64u);
    if (ptr != 0) {
      ctx.r3.u64 = static_cast<uint32_t>(ptr - 28u);
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82735FF8 (crackdown2_recomp.156.cpp:11946, 72L, 10c/3u, dir, i64)
REX_HOOK_RAW(sub_82735FF8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82735FF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + dst + 28u, 7);
  StoreBE32(base + dst + 24u, 0);
  StoreBE16(base + dst + 8u, 0);
  ctx.r3.u64 = static_cast<uint32_t>(dst + 4u);
  ctx.r4.u64 = static_cast<uint32_t>(src + 4u);
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  StoreBE32(base + dst + 32u, LoadBE32(base + src + 32u));
  StoreBE32(base + dst + 36u, LoadBE32(base + src + 36u));
  StoreBE16(base + dst + 40u, LoadBE16(base + src + 40u));
  ctx.r3.u64 = dst;
}

// sub_82A63E88 (crackdown2_recomp.17.cpp:20504, 60L, 10c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82A63E88) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A63E88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 4u) == 0) {
    const uint32_t flags = LoadBE32(base + self + 8u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = ((flags & 0x10u) != 0) ? 0x8216E704u : 0x821130C0u;
    sub_82A628B8(ctx, base);
    StoreBE8(base + self + 4u, 1);
  }
}

// sub_82B2E6B8 (crackdown2_recomp.64.cpp:22791, 51L, 10c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82B2E6B8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B2E6B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (self == 0) {
    ctx.r3.u64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205BD38u;
    ctx.r6.u64 = 0x8205D958u;
    ctx.r7.s64 = 539;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + self + 48u);
}

// sub_82BEEC10 (crackdown2_recomp.238.cpp:22051, 120L, 10c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82BEEC10) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BEEC10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + self + 72u));
  if (count > 0) {
    const uint32_t data = LoadBE32(base + self + 68u);
    uint32_t cur = data;
    for (int32_t i = 0; i < count; ++i, cur += 16u) {
      if (LoadBE32(base + cur) == 4416u) {
        const uint32_t off = (static_cast<uint32_t>(i) << 4) & 0xFFFFFFF0u;
        ctx.r3.u64 = static_cast<uint32_t>(off + data + 8u);
        return;
      }
    }
  }
  const uint32_t vec = static_cast<uint32_t>(self + 68u);
  if (LoadBE32(base + vec + 4u) == (LoadBE32(base + vec + 8u) & 0x3FFFFFFFu)) {
    ctx.r3.u64 = vec;
    ctx.r4.s64 = 16;
    sub_82BA4B18(ctx, base);
  }
  const uint32_t idx = LoadBE32(base + vec + 4u);
  const uint32_t data = LoadBE32(base + vec);
  const uint32_t slot = static_cast<uint32_t>(((idx << 4) & 0xFFFFFFF0u) + data);
  StoreBE32(base + vec + 4u, idx + 1u);
  StoreBE32(base + slot, 4416u);
  const uint32_t res = static_cast<uint32_t>(slot + 8u);
  if (res == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE8(base + res, 253);
  StoreBE8(base + res + 1u, 0);
  ctx.r3.u64 = res;
}

// sub_82C3E068 (crackdown2_recomp.174.cpp:25930, 66L, 10c/3u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82C3E068) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C3E068(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t desc = ctx.r4.u32;
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + desc + 4u));
  if (idx < 0 || idx >= static_cast<int32_t>(LoadBE32(base + self + 88u))) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t fn = LoadBE32(base + desc + 8u);
  if (fn == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = desc;
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t ret = ctx.r3.u32;
  const uint32_t arr = LoadBE32(base + self + 92u);
  StoreBE32(base + static_cast<uint32_t>(
                       arr + ((static_cast<uint32_t>(idx) << 2) & 0xFFFFFFFCu)),
            ret);
}

// sub_82CBAB80 (crackdown2_recomp.61.cpp:25595, 20L, 10c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82CBAB80) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CBAB80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + self + 4u);
  ctx.r3.u64 = ptr;
  if (ptr == 0) {
    return;
  }
  const uint32_t count = LoadBE32(base + self);
  ctx.r4.s64 = 0;
  ctx.r5.u64 = (count << 2) & 0xFFFFFFFCu;
  sub_82F21F60(ctx, base);
}

// sub_821EC860 (crackdown2_recomp.247.cpp:3, 83L, 10c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_821EC860) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_821EC860(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t mode = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(self + 80u);
  sub_8257FFE8(ctx, base);
  StoreBE32(base + self + 132u, ctx.r3.u32);
  uint32_t v = mode;
  if (static_cast<int32_t>(mode) == 13) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = static_cast<uint32_t>(self + 64u);
    sub_825801B0(ctx, base);
    v = ctx.r3.u32;
  }
  StoreBE32(base + self + 136u, v);
  StoreBE8(base + LoadBE32(base + self + 16u) + 341u,
           static_cast<uint8_t>(LoadBE32(base + self + 132u) & 0xFFu));
  StoreBE8(base + LoadBE32(base + self + 16u) + 340u,
           static_cast<uint8_t>(LoadBE32(base + self + 136u) & 0xFFu));
  StoreBE8(base + LoadBE32(base + self + 16u) + 342u,
           static_cast<uint8_t>(LoadBE32(base + self + 124u) & 0xFFu));
  StoreBE8(base + LoadBE32(base + self + 16u) + 348u,
           LoadBE8(base + self + 140u));
}

// sub_8235ACB8 (crackdown2_recomp.6.cpp:1953, 48L, 10c/2u, dir, fp,i64)
REX_HOOK_RAW(sub_8235ACB8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8235ACB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  StoreBEF32(base + frame.sp + 80u, static_cast<float>(ctx.f1.f64));
  StoreBEF32(base + frame.sp + 84u, static_cast<float>(ctx.f2.f64));
  StoreBEF32(base + frame.sp + 88u, static_cast<float>(ctx.f3.f64));
  StoreBEF32(base + frame.sp + 92u, static_cast<float>(ctx.f2.f64));
  StoreBEF32(base + frame.sp + 96u, static_cast<float>(ctx.f3.f64));
  StoreBEF32(base + frame.sp + 100u, static_cast<float>(ctx.f4.f64));
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r5.u64 = ctx.r8.u64;
  sub_82DAD118(ctx, base);
}

// sub_827609C0 (crackdown2_recomp.248.cpp:13467, 54L, 10c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_827609C0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_827609C0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t first = LoadBE32(base + self + 4u);
  const uint32_t last = LoadBE32(base + self + 8u);
  if (first != last) {
    StoreBE32(base + self + 8u, first);
  }
}

// sub_8277C048 (crackdown2_recomp.175.cpp:14101, 77L, 10c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_8277C048) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8277C048(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 480);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if (a != b) {
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r4.u64 = a;
    sub_82778DB0(ctx, base);
    ctx.r3.u64 = a;
    ctx.r4.u64 = b;
    sub_82778EF8(ctx, base);
    ctx.r3.u64 = b;
    ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
    sub_82778EF8(ctx, base);
    if (LoadBE32(base + frame.sp + 424u) != 0) {
      StoreBE32(base + LoadBE32(base + frame.sp + 420u) + 4u,
                LoadBE32(base + frame.sp + 416u));
      StoreBE32(base + LoadBE32(base + frame.sp + 416u) + 8u,
                LoadBE32(base + frame.sp + 420u));
    }
  }
}

// sub_82F37B50 (crackdown2_recomp.84.cpp:32356, 18L, 10c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82F37B50) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82F37B50(ctx, base);
    return;
  }
  ctx.r3.u64 = (ctx.r3.u32 != 0) ? 1u : 0u;
}

// sub_8244DA78 (crackdown2_recomp.86.cpp:5443, 62L, 10c/1u, dir, i64)
REX_HOOK_RAW(sub_8244DA78) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8244DA78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.s64 = 63;
  ctx.r5.u64 = arg4;
  sub_822137C0(ctx, base);
  StoreBE32(base + self + 68u, arg5);
  StoreBE32(base + self + 0u, 0x821017FCu);
  StoreBE32(base + self + 20u, 0x820FC01Cu);
  StoreBE32(base + self + 28u, 0x82146F3Cu);
  ctx.r3.u64 = self;
}

// sub_8244DAF8 (crackdown2_recomp.145.cpp:5106, 62L, 10c/1u, dir, i64)
REX_HOOK_RAW(sub_8244DAF8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8244DAF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.s64 = 64;
  ctx.r5.u64 = arg4;
  sub_822137C0(ctx, base);
  StoreBE32(base + self + 68u, arg5);
  StoreBE32(base + self + 0u, 0x82101820u);
  StoreBE32(base + self + 20u, 0x820FC01Cu);
  StoreBE32(base + self + 28u, 0x82146F3Cu);
  ctx.r3.u64 = self;
}

// sub_8244DB78 (crackdown2_recomp.211.cpp:6030, 62L, 10c/1u, dir, i64)
REX_HOOK_RAW(sub_8244DB78) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8244DB78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.s64 = 65;
  ctx.r5.u64 = arg4;
  sub_822137C0(ctx, base);
  StoreBE32(base + self + 68u, arg5);
  StoreBE32(base + self + 0u, 0x82101844u);
  StoreBE32(base + self + 20u, 0x820FC01Cu);
  StoreBE32(base + self + 28u, 0x82146F3Cu);
  ctx.r3.u64 = self;
}

// sub_825E0560 (crackdown2_recomp.136.cpp:9471, 56L, 10c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_825E0560) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_825E0560(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t dst = ctx.r3.u32;
  uint32_t p = dst;
  uint8_t ch = 0;
  do {
    ch = LoadBE8(base + p);
    p += 1u;
  } while (ch != 0);
  const uint32_t len = static_cast<uint32_t>((p - dst) - 1u);
  ctx.r3.u64 = dst;
  ctx.r5.u64 = 259ull - static_cast<uint64_t>(len);
  sub_82F1C698(ctx, base);
  StoreBE8(base + dst + 259u, 0);
}

// sub_82B01DF0 (crackdown2_recomp.209.cpp:22573, 87L, 10c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82B01DF0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B01DF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t flag = ctx.r5.u32 & 0xFFu;
  StoreBE32(base + frame.sp + 80u, (flag != 0) ? 3u : 1u);
  StoreBE32(base + frame.sp + 84u, val);
  uint32_t buf = 0;
  bool need_grow = (LoadBE32(base + self + 4u) & 1u) != 0;
  if (!need_grow) {
    const uint32_t raw = LoadBE32(base + self) & 0xFFFFFFFEu;
    const uint32_t cand = static_cast<uint32_t>(raw - 4u);
    if (cand == 0) {
      need_grow = true;
    } else {
      buf = cand;
      const uint32_t used = LoadBE32(base + buf + 8u) + 1u;
      const uint32_t cap = LoadBE32(base + buf + 12u);
      if (used > cap) {
        need_grow = true;
      }
    }
  }
  if (need_grow) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    sub_82AFC308(ctx, base);
    buf = ctx.r3.u32;
  }
  const uint32_t idx = LoadBE32(base + buf + 8u);
  const uint64_t entry = LoadBE64(base + frame.sp + 80u);
  const uint32_t off = ((idx + 2u) << 3) & 0xFFFFFFF8u;
  StoreBE32(base + buf + 8u, idx + 1u);
  StoreBE64(base + static_cast<uint32_t>(off + buf), entry);
}

// ===== Wave 23 Part 2 (45 hooks) =====

// sub_82E08568 (crackdown2_recomp.177.cpp:28861, 82L, 10c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82E08568) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E08568(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t base_arr = ctx.r5.u32;
  const uint64_t count64 = ctx.r6.u64;
  const uint32_t count = ctx.r6.u32;
  StoreBE32(base + frame.sp + 148u, base_arr);
  StoreBE32(base + frame.sp + 80u, arg3);
  StoreBE32(base + frame.sp + 84u, arg4);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 148u);
  ctx.r4.s64 = 0;
  ctx.r5.u64 = count64;
  ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r7.u64 = 0x82E07C00u;
  sub_82E070B8(ctx, base);
  const uint32_t idx = ctx.r3.u32;
  if (idx < count) {
    const uint32_t entry = static_cast<uint32_t>(static_cast<uint64_t>(idx) * 12u + base_arr);
    ctx.r3.u64 = LoadBE32(base + frame.sp + 80u);
    ctx.r4.u64 = LoadBE32(base + entry);
    ctx.r5.u64 = LoadBE32(base + frame.sp + 84u);
    sub_82E06FD0(ctx, base);
    ctx.r3.u64 = (ctx.r3.u32 == 0) ? entry : 0u;
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82295BA8 (crackdown2_recomp.60.cpp:1307, 10L, 9c/9u, dir, i64)
REX_HOOK_RAW(sub_82295BA8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82295BA8(ctx, base);
    return;
  }
  ctx.r8.u64 = ctx.r7.u64;
  ctx.r7.s64 = 0;
  sub_8232C318(ctx, base);
}

// sub_822A5A30 (crackdown2_recomp.208.cpp:1545, 60L, 9c/9u, dir, fp,i64)
REX_HOOK_RAW(sub_822A5A30) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_822A5A30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const double f1 = ctx.f1.f64;
  const double f0 = std::fabs(f1);
  const double hi = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  if (f0 > hi) {
    const double zero_cmp = static_cast<double>(LoadBEF32(base + 0x820F7680u));
    if (f1 > zero_cmp) {
      ctx.f1.f64 = hi;
    } else {
      ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x820E3404u));
    }
  }
  sub_82F18368(ctx, base);
  ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f1.f64));
}

// sub_8232CB60 (crackdown2_recomp.131.cpp:2645, 118L, 9c/9u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_8232CB60) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8232CB60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint64_t arg5 = ctx.r5.u64;
  ctx.r3.u64 = arg5;
  sub_82C3E028(ctx, base);
  const uint64_t id64 = ctx.r3.u64;
  const uint32_t id = ctx.r3.u32;
  if (idx < 0) {
    return;
  }
  if (static_cast<uint32_t>(idx) >= LoadBE32(base + self + 8u)) {
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x832D4330u);
  if (id >= LoadBE32(base + mgr + 16u)) {
    return;
  }
  const uint32_t byte_off = static_cast<uint32_t>(idx) << 2;
  const uint32_t arr68 = LoadBE32(base + self + 68u);
  StoreBE32(base + arr68 + byte_off, LoadBE32(base + arr68 + byte_off) + 1u);
  if (static_cast<int32_t>(id) == -1) {
    return;
  }
  const uint32_t arr52 = LoadBE32(base + self + 52u);
  const uint32_t entry = static_cast<uint32_t>(id64 * 28u + arr52);
  if (entry == 0) {
    return;
  }
  const float fval = LoadBEF32(base + 0x8211499Cu);
  StoreBEF32(base + LoadBE32(base + entry + 4u) + byte_off, fval);
  float out_f = fval;
  const uint32_t cb = LoadBE32(base + 0x83084AC0u);
  if (cb != 0) {
    ctx.r3.u64 = id64;
    ctx.f1.f64 = static_cast<double>(fval);
    ctx.ctr.u64 = cb;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    out_f = static_cast<float>(ctx.f1.f64);
  }
  StoreBEF32(base + LoadBE32(base + entry + 16u) + byte_off, out_f);
}

// sub_823E4D68 (crackdown2_recomp.122.cpp:5025, 52L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_823E4D68) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_823E4D68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r4.s64 = 0;
  sub_82F163C0(ctx, base);
  const uint32_t val = LoadBE32(base + self + 4u);
  if (val < 0xFFFFFFFFu) {
    StoreBE32(base + self + 4u, val + 1u);
  }
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82F16410(ctx, base);
}

// sub_823E5158 (crackdown2_recomp.100.cpp:4646, 64L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_823E5158) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_823E5158(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint64_t arg5 = ctx.r5.u64;
  StoreBE32(base + self, obj);
  const uint32_t vtbl = LoadBE32(base + obj);
  const uint32_t off = LoadBE32(base + vtbl + 4u);
  const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(off + obj) + 40u);
  if (sub != 0) {
    ctx.r3.u64 = static_cast<uint32_t>(sub + 4u);
    sub_82F164B0(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + self);
  ctx.r4.u64 = arg5;
  sub_823E4F80(ctx, base);
  StoreBE8(base + self + 4u, static_cast<uint8_t>(ctx.r3.u32 & 0xFFu));
  ctx.r3.u64 = self64;
}

// sub_82408010 (crackdown2_recomp.24.cpp:4793, 79L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82408010) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82408010(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4_64 = ctx.r4.u64;
  const uint32_t arg4 = ctx.r4.u32;
  ctx.r3.u64 = self64;
  ctx.r4.s64 = 37;
  ctx.r5.u64 = arg4_64;
  sub_822137C0(ctx, base);
  StoreBE32(base + self, 0x820FD0D4u);
  StoreBE32(base + self + 20u, 0x820FC01Cu);
  StoreBE32(base + self + 28u, 0x82146F3Cu);
  const uint32_t owner = (arg4 != 0) ? static_cast<uint32_t>(arg4 - 28u) : 0u;
  const uint32_t inner = LoadBE32(base + owner + 1288u);
  const uint32_t val = LoadBE32(base + inner + 60u);
  StoreBE8(base + self + 72u, 1u);
  StoreBE32(base + self + 68u, val);
  ctx.r3.u64 = self64;
}

// sub_8243FF20 (crackdown2_recomp.75.cpp:6193, 57L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_8243FF20) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8243FF20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t arg4_64 = ctx.r4.u64;
  if (ctx.r4.u32 == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = arg4_64;
  sub_828D25C8(ctx, base);
  if (ctx.r3.u32 == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = arg4_64;
  sub_828D25C8(ctx, base);
  ctx.r3.s64 = (LoadBE8(base + ctx.r3.u32) == 95u) ? 1 : 0;
}

// sub_82442AE0 (crackdown2_recomp.45.cpp:6101, 55L, 9c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82442AE0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82442AE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + self + 4u);
  StoreBE32(base + self, 0x82100528u);
  if (ptr != 0) {
    ctx.r3.u64 = ptr;
    ctx.ctr.u64 = LoadBE32(base + 0x83084AACu);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  StoreBE32(base + self, 0x820FCCD8u);
}

// sub_824E3430 (crackdown2_recomp.166.cpp:6727, 54L, 9c/9u, dir, fp,i64)
REX_HOOK_RAW(sub_824E3430) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824E3430(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t r3_in = ctx.r3.u64;
  const uint64_t r4_in = ctx.r4.u64;
  ctx.r4.s64 = 1;
  ctx.r5.u64 = r4_in;
  ctx.r8.u64 = r3_in;
  sub_822E9A88(ctx, base);
  const double f31 = ctx.f1.f64;
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 2080u);
  ctx.r4.s64 = 0;
  sub_824E0F98(ctx, base);
  const uint32_t ptr = LoadBE32(base + ctx.r3.u32);
  const double f0 = static_cast<double>(LoadBEF32(base + ptr));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(f0 * f31));
}

// sub_825519B0 (crackdown2_recomp.155.cpp:7314, 49L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_825519B0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_825519B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + self + 2064u);
  if (p != 0 && LoadBE8(base + p + 1316u) != 0 && LoadBE8(base + p + 1317u) == 0) {
    return;
  }
  const uint32_t obj = LoadBE32(base + self + 2060u);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = 0x8383A850u;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 256u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82607C30 (crackdown2_recomp.249.cpp:9628, 87L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82607C30) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82607C30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3EE68u);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3EE64u);
    return;
  }
  StoreBE32(base + 0x83A3EE68u, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.s64 = 16002;
    ctx.r5.u64 = 0x820EDBD8u;
    ctx.r6.s64 = 2576;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3EE64u, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3EE64u, 0u);
  ctx.r3.s64 = 0;
}

// sub_8264A6F8 (crackdown2_recomp.253.cpp:7803, 56L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_8264A6F8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8264A6F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  sub_8264A408(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self64;
  sub_8264A210(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82654B28 (crackdown2_recomp.201.cpp:10535, 122L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82654B28) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82654B28(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 132u);
  const uint16_t c0 = LoadBE16(base + obj + 284u);
  if (c0 == 82u) {
    if (LoadBE16(base + obj + 286u) == 101u &&
        LoadBE16(base + obj + 288u) == 110u &&
        LoadBE16(base + obj + 290u) == 95u) {
      if (LoadBE16(base + obj + 292u) != 76u ||
          LoadBE16(base + obj + 294u) != 79u ||
          LoadBE16(base + obj + 296u) != 68u) {
        ctx.r3.s64 = 30;
        return;
      }
      const uint32_t d = static_cast<uint32_t>(LoadBE16(base + obj + 298u)) - 49u;
      switch (d) {
        case 0u: ctx.r3.s64 = 2; return;
        case 1u: ctx.r3.s64 = 4; return;
        case 2u: ctx.r3.s64 = 8; return;
        case 3u: ctx.r3.s64 = 16; return;
        default: break;
      }
    }
  } else if (c0 == 80u &&
             LoadBE16(base + obj + 286u) == 104u &&
             LoadBE16(base + obj + 288u) == 121u &&
             LoadBE16(base + obj + 290u) == 95u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 32;
}

// sub_826AB770 (crackdown2_recomp.78.cpp:10778, 50L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_826AB770) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_826AB770(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826AB7C0(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self64;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self64;
}

// sub_826B1FC0 (crackdown2_recomp.144.cpp:11378, 50L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_826B1FC0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_826B1FC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826B2010(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self64;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self64;
}

// sub_8283E2F8 (crackdown2_recomp.225.cpp:15415, 84L, 9c/9u, dir, fp,i64)
REX_HOOK_RAW(sub_8283E2F8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8283E2F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  sub_8283B2B8(ctx, base);
  const uint32_t fbits = LoadBE32(base + 0x820F7680u);
  StoreBE32(base + self + 312u, fbits);
  StoreBE32(base + self, 0x8215B308u);
  StoreBE32(base + self + 316u, fbits);
  StoreBE32(base + self + 24u, 0x8215B180u);
  StoreBE32(base + self + 320u, fbits);
  StoreBE32(base + self + 248u, 0u);
  StoreBE32(base + self + 308u, 0u);
  ctx.r3.u64 = static_cast<uint32_t>(self + 260u);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 24;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(self + 284u);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 24;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = self64;
}

// sub_82906CF0 (crackdown2_recomp.215.cpp:16695, 80L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82906CF0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82906CF0(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32 & 0xFFu;
  const uint32_t tbl = LoadBE32(base + 0x8380196Cu);
  const uint32_t state = LoadBE32(base + tbl + ((idx + 64u) << 2));
  if (state != 3u && state != 4u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t slot = tbl + idx;
  if (LoadBE8(base + slot + 308u) == 0u) {
    StoreBE8(base + tbl + 65u, static_cast<uint8_t>(LoadBE8(base + tbl + 65u) + 1u));
  }
  StoreBE8(base + slot + 308u, 1u);
  ctx.r3.s64 = 1;
}

// sub_82955BE8 (crackdown2_recomp.217.cpp:18359, 39L, 9c/9u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_82955BE8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82955BE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  __imp__NtReleaseSemaphore(ctx, base);
  if (static_cast<int32_t>(ctx.r3.u32) >= 0) {
    ctx.r3.s64 = 1;
    return;
  }
  sub_82959EA8(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_829567C8 (crackdown2_recomp.59.cpp:17226, 6L, 9c/9u, leaf, imp)
REX_HOOK_RAW(sub_829567C8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829567C8(ctx, base);
    return;
  }
  __imp__XamUserGetSigninState(ctx, base);
}

// sub_829582F0 (crackdown2_recomp.111.cpp:17888, 16L, 9c/9u, leaf, i64,imp)
REX_HOOK_RAW(sub_829582F0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829582F0(ctx, base);
    return;
  }
  ctx.r8.u64 = ctx.r7.u64;
  ctx.r7.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = 0;
  __imp__XamEnumerate(ctx, base);
}

// sub_82980DE8 (crackdown2_recomp.131.cpp:18335, 60L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82980DE8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82980DE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  const uint32_t child = LoadBE32(base + self + 12u);
  if (child != 0) {
    ctx.r3.u64 = child;
    ctx.r4.s64 = 1;
    sub_82980DE8(ctx, base);
  }
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self64;
    ctx.r4.s64 = 612433920;
    sub_8264DEF8(ctx, base);
  }
  ctx.r3.u64 = self64;
}

// sub_829B1B88 (crackdown2_recomp.18.cpp:18978, 20L, 9c/9u, leaf, i64)
REX_HOOK_RAW(sub_829B1B88) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829B1B88(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 4u, ctx.r4.u32);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self, 0x8202D748u);
  StoreBE32(base + self + 12u, 0u);
}

// sub_82A7C0C8 (crackdown2_recomp.108.cpp:20325, 77L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82A7C0C8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A7C0C8(ctx, base);
    return;
  }
  const uint64_t r3_in = ctx.r3.u64;
  const uint64_t r4_in = ctx.r4.u64;
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if ((LoadBE8(base + a + 16u) & 1u) == 0 || (LoadBE8(base + b + 16u) & 1u) == 0) {
    ctx.r3.u64 = r4_in;
    ctx.r4.u64 = r3_in;
    sub_82B34BF8(ctx, base);
    return;
  }
  const uint32_t depth_a = LoadBE32(base + a + 20u) & 0x1FFFu;
  const uint32_t depth_b = LoadBE32(base + b + 20u) & 0x1FFFu;
  if (depth_a > depth_b) {
    ctx.r3.s64 = 1;
    return;
  }
  uint32_t cur = a;
  for (;;) {
    cur = LoadBE32(base + (cur & 0xFFFFFFFEu) + 40u);
    if ((cur & 1u) != 0 || cur == 0) {
      ctx.r3.s64 = 0;
      return;
    }
    if ((LoadBE32(base + cur + 20u) & 0x1FFFu) < depth_a) {
      ctx.r3.s64 = 0;
      return;
    }
    if (cur == b) {
      ctx.r3.s64 = 1;
      return;
    }
  }
}

// sub_82B75148 (crackdown2_recomp.161.cpp:22378, 10L, 9c/9u, leaf, i64)
REX_HOOK_RAW(sub_82B75148) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B75148(ctx, base);
    return;
  }
  const uint32_t ptr = LoadBE32(base + ctx.r3.u32 + 60u);
  ctx.r3.u64 = LoadBE32(base + ptr + 4u);
}

// sub_82B8BB98 (crackdown2_recomp.11.cpp:20079, 50L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B8BB98) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B8BB98(ctx, base);
    return;
  }
  if (LoadBE32(base + 0x832BD718u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t arr = 0x832BD71Cu;
  uint32_t idx = 0u;
  if (LoadBE32(base + arr) == 0u) {
    uint32_t p = arr;
    do {
      p += 4u;
      idx += 1u;
    } while (LoadBE32(base + p) == 0u);
  }
  ctx.r3.u64 = LoadBE32(base + arr + ((idx << 2) & 0xFFFFFFFCu));
}

// sub_82BA1E30 (crackdown2_recomp.109.cpp:23343, 122L, 9c/9u, dir, i64)
REX_HOOK_RAW(sub_82BA1E30) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BA1E30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  StoreBE32(base + frame.sp + 84u, 0x01000600u);
  StoreBE32(base + frame.sp + 92u, 0x82BA0EE8u);
  ctx.r3.s64 = 121;
  ctx.r4.s64 = 10;
  ctx.r5.s64 = 64;
  ctx.r6.s64 = 4;
  ctx.r7.s64 = 1;
  ctx.r8.s64 = 3;
  ctx.r9.u64 = 0x82B9E610u;
  ctx.r10.u64 = 0x82B9E688u;
  sub_82B97950(ctx, base);
  StoreBE32(base + frame.sp + 84u, 0x01000600u);
  StoreBE32(base + frame.sp + 92u, 0x82BA0F20u);
  ctx.r3.s64 = 122;
  ctx.r4.s64 = 10;
  ctx.r5.s64 = 64;
  ctx.r6.s64 = 5;
  ctx.r7.s64 = 1;
  ctx.r8.s64 = 4;
  ctx.r9.u64 = 0x82B9E758u;
  ctx.r10.u64 = 0x82B9E7D0u;
  sub_82B97950(ctx, base);
  StoreBE32(base + frame.sp + 84u, 0x01000600u);
  StoreBE32(base + frame.sp + 92u, 0x82BA0DB8u);
  ctx.r3.s64 = 123;
  ctx.r4.s64 = 10;
  ctx.r5.s64 = 16;
  ctx.r6.s64 = 2;
  ctx.r7.s64 = 0;
  ctx.r8.s64 = 0;
  ctx.r9.u64 = 0x82B9E8E0u;
  ctx.r10.u64 = 0x82B9E940u;
  sub_82B97950(ctx, base);
}

// sub_82BA3438 (crackdown2_recomp.107.cpp:23352, 79L, 9c/9u, dir, i64)
REX_HOOK_RAW(sub_82BA3438) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BA3438(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  StoreBE32(base + frame.sp + 84u, 0x82BA2D88u);
  ctx.r3.s64 = 20;
  ctx.r4.s64 = 65536;
  ctx.r5.s64 = 2;
  ctx.r6.s64 = 1;
  ctx.r7.s64 = 1;
  ctx.r8.u64 = 0x82BA2140u;
  ctx.r9.u64 = 0x82BA2370u;
  ctx.r10.s64 = 512;
  sub_82B963F0(ctx, base);
  StoreBE32(base + frame.sp + 84u, 0x82BA2E00u);
  ctx.r3.s64 = 21;
  ctx.r4.s64 = 65536;
  ctx.r5.s64 = 2;
  ctx.r6.s64 = 1;
  ctx.r7.s64 = 1;
  ctx.r8.u64 = 0x82BA21D8u;
  ctx.r9.u64 = 0x82BA23F8u;
  ctx.r10.s64 = 512;
  sub_82B963F0(ctx, base);
}

// sub_82BA4FD0 (crackdown2_recomp.46.cpp:23309, 68L, 9c/9u, dir+ind, bctrl,i64)
REX_HOOK_RAW(sub_82BA4FD0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BA4FD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t alloc = LoadBE32(base + 0x832CFB18u);
  const uint32_t alloc_vtbl = LoadBE32(base + alloc);
  ctx.r3.u64 = alloc;
  ctx.r4.s64 = 128;
  ctx.r5.s64 = 20;
  ctx.ctr.u64 = LoadBE32(base + alloc_vtbl + 16u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint64_t buf64 = ctx.r3.u64;
  const uint32_t buf = ctx.r3.u32;
  StoreBE32(base + self, buf);
  ctx.r3.u64 = buf64;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 128;
  sub_82BA47E8(ctx, base);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 15u);
  ctx.r3.u64 = self64;
  sub_82BA4EE0(ctx, base);
  ctx.r3.u64 = self64;
}

// sub_82BCBC58 (crackdown2_recomp.150.cpp:22209, 8L, 9c/9u, dir, i64)
REX_HOOK_RAW(sub_82BCBC58) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BCBC58(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 128u);
  sub_82BDCA28(ctx, base);
}

// sub_82BCBF00 (crackdown2_recomp.251.cpp:24255, 43L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BCBF00) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BCBF00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t needle = ctx.r4.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + self + 272u));
  uint32_t idx = 0xFFFFFFFFu;
  if (count > 0) {
    const uint32_t arr = LoadBE32(base + self + 268u);
    for (int32_t i = 0; i < count; ++i) {
      if (LoadBE32(base + arr + (static_cast<uint32_t>(i) << 2)) == needle) {
        idx = static_cast<uint32_t>(i);
        break;
      }
    }
  }
  const uint32_t arr = LoadBE32(base + self + 268u);
  const uint32_t off = (idx << 2) & 0xFFFFFFFCu;
  StoreBE32(base + arr + off, 0u);
}

// sub_82BD0B98 (crackdown2_recomp.208.cpp:22524, 51L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82BD0B98) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BD0B98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t val64 = ctx.r4.u64;
  const uint32_t val = ctx.r4.u32;
  if (static_cast<int32_t>(LoadBE32(base + self + 136u)) != 0) {
    StoreBE8(base + frame.sp + 80u, 11u);
    StoreBE32(base + frame.sp + 84u, val);
    ctx.r3.u64 = LoadBE32(base + self + 128u);
    ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
    sub_82BDCA28(ctx, base);
  } else {
    ctx.r4.u64 = val64;
    sub_82BCF478(ctx, base);
  }
}

// sub_82BD3358 (crackdown2_recomp.180.cpp:23582, 43L, 9c/9u, dir+ind, bctrl,i64)
REX_HOOK_RAW(sub_82BD3358) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82BD3358(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 80u);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 80u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = self64;
  sub_82BD3120(ctx, base);
}

// sub_82C15558 (crackdown2_recomp.15.cpp:24410, 8L, 9c/9u, leaf, )
REX_HOOK_RAW(sub_82C15558) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C15558(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r3.u32, ctx.r4.u32);
}

// sub_82C3EDD0 (crackdown2_recomp.211.cpp:25573, 109L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C3EDD0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C3EDD0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 24u, 0u);
  const uint32_t container = LoadBE32(base + self + 4u);
  if (container == 0u) {
    return;
  }
  if (LoadBE32(base + self + 12u) == 0xFFFFFFFFu) {
    return;
  }
  const uint32_t iter_slot = self + 20u;
  const uint32_t cur_node = LoadBE32(base + iter_slot);
  const uint32_t next_node = LoadBE32(base + cur_node + 12u);
  StoreBE32(base + iter_slot, next_node);
  if (LoadBE32(base + iter_slot) != 0u) {
    return;
  }
  const uint32_t arr = container + 44u;
  uint32_t idx = LoadBE32(base + self + 12u) + 1u;
  StoreBE32(base + self + 12u, idx);
  while (idx < LoadBE32(base + arr + 12u)) {
    const uint32_t bucket =
        LoadBE32(base + LoadBE32(base + arr + 4u) + ((idx << 2) & 0xFFFFFFFCu));
    if (bucket != 0u) {
      const uint32_t inner = LoadBE32(base + bucket + 8u);
      const uint32_t head = LoadBE32(base + inner + 8u);
      StoreBE32(base + iter_slot, head);
      if (head != 0u) {
        return;
      }
    }
    idx = LoadBE32(base + self + 12u) + 1u;
    StoreBE32(base + self + 12u, idx);
  }
  StoreBE32(base + self + 12u, 0xFFFFFFFFu);
}

// sub_82C43438 (crackdown2_recomp.163.cpp:22746, 78L, 9c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82C43438) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C43438(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x82080A30u);
  const uint32_t ptr = LoadBE32(base + self + 4u);
  if (ptr != 0u) {
    const uint32_t owner = LoadBE32(base + self + 8u);
    if (owner == 0u || ptr != LoadBE32(base + owner + 24u)) {
      const uint32_t vtbl = LoadBE32(base + ptr);
      ctx.r3.u64 = ptr;
      ctx.r4.s64 = 1;
      ctx.ctr.u64 = LoadBE32(base + vtbl);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      StoreBE32(base + self + 4u, 0u);
    }
  }
  StoreBE32(base + self, 0x820FCCD8u);
}

// sub_82C6CA88 (crackdown2_recomp.41.cpp:25046, 49L, 9c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C6CA88) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C6CA88(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint64_t key = ctx.r4.u64;
  const uint32_t count = LoadBE32(base + self + 8u);
  uint32_t idx = 0u;
  if (count != 0u) {
    uint32_t p = self + 88u;
    do {
      const uint32_t elem = LoadBE32(base + p);
      if (key == LoadBE64(base + elem)) {
        break;
      }
      idx += 1u;
      p += 4u;
    } while (idx < count);
  }
  if (idx < count) {
    ctx.r3.u64 = LoadBE32(base + self + (((idx + 22u) << 2) & 0xFFFFFFFCu));
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82C796E0 (crackdown2_recomp.73.cpp:26048, 6L, 9c/9u, dir, )
REX_HOOK_RAW(sub_82C796E0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C796E0(ctx, base);
    return;
  }
  sub_82C7B9B8(ctx, base);
}

// sub_82CE1E50 (crackdown2_recomp.119.cpp:26236, 91L, 9c/9u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82CE1E50) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CE1E50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  uint32_t cur = LoadBE32(base + self + 4u);
  const uint32_t end = LoadBE32(base + self + 8u);
  while (cur != end) {
    const uint32_t item = LoadBE32(base + cur + 4u);
    const uint32_t sub = LoadBE32(base + item + 12u);
    if (sub != 0u && LoadBE32(base + sub + 12u) == key) {
      uint32_t node = LoadBE32(base + item + 28u);
      while (node != 0u) {
        const uint32_t target = LoadBE32(base + node + 4u);
        const uint32_t vtbl = LoadBE32(base + target);
        ctx.r3.u64 = target;
        ctx.ctr.u64 = LoadBE32(base + vtbl + 220u);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
        node = LoadBE32(base + node);
      }
      return;
    }
    cur += 8u;
  }
}

// sub_82CEFBD0 (crackdown2_recomp.52.cpp:27525, 76L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82CEFBD0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CEFBD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + self);
  const uint32_t p1 = LoadBE32(base + self + 4u);
  const uint32_t cap = LoadBE32(base + self + 8u);
  const uint32_t count = PpcSraw(p1 - p0, 2);
  if (count >= cap) {
    ctx.r3.u64 = self64;
    ctx.r4.s64 = 8;
    sub_82D08AC8(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  if (count < LoadBE32(base + self + 8u)) {
    const uint32_t end = LoadBE32(base + self + 4u);
    StoreBE32(base + self + 4u, end + 4u);
    ctx.r3.u64 = end;
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82DC2AF8 (crackdown2_recomp.201.cpp:26495, 61L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DC2AF8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DC2AF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self + 4u);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = self64;
  ctx.r5.u64 = static_cast<uint64_t>(count) + 1u;
  sub_82DC2518(ctx, base);
  const uint32_t new_count = LoadBE32(base + self + 4u);
  const uint32_t arr = LoadBE32(base + self);
  const uint32_t slot = static_cast<uint32_t>(arr + ((new_count << 2) & 0xFFFFFFFCu) - 4u);
  if (slot != 0u) {
    StoreBE32(base + slot, LoadBE32(base + src));
  }
}

// sub_82DEFDE8 (crackdown2_recomp.201.cpp:26940, 31L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DEFDE8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DEFDE8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  const uint64_t arg5 = ctx.r5.u64;
  const uint32_t p = LoadBE32(base + self + 8u);
  const uint32_t obj = LoadBE32(base + p + 12u);
  if (obj == 0u) {
    ctx.r3.u64 = arg4;
    ctx.r4.u64 = arg5;
    sub_82DA30D0(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = arg4;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82E59398 (crackdown2_recomp.245.cpp:28172, 143L, 9c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82E59398) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E59398(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  constexpr int32_t kMsPerDay = 86400000;
  const uint32_t d_ms_u = LoadBE32(base + self + 92u);
  const int32_t d_ms_s = static_cast<int32_t>(d_ms_u);
  const uint32_t cur_ms_u = LoadBE32(base + self + 56u);
  const uint64_t cur_total = LoadBE64(base + self + 48u);
  int32_t day = static_cast<int32_t>(LoadBE32(base + self + 64u));
  const uint32_t year_u = LoadBE32(base + self + 60u);
  const int32_t new_ms = static_cast<int32_t>(cur_ms_u + d_ms_u);
  const uint64_t new_total = cur_total + static_cast<uint64_t>(static_cast<int64_t>(d_ms_s));
  StoreBE32(base + self + 80u, static_cast<uint32_t>(new_ms));
  StoreBE64(base + self + 72u, new_total);
  StoreBE32(base + self + 88u, static_cast<uint32_t>(day));
  StoreBE32(base + self + 84u, year_u);
  if (new_ms >= kMsPerDay || new_ms < 0) {
    const int32_t shifted = static_cast<int32_t>(static_cast<uint32_t>(new_ms) + 864000000u);
    const int32_t delta_days = (shifted / kMsPerDay) - 10;
    day = static_cast<int32_t>(static_cast<uint32_t>(day) + static_cast<uint32_t>(delta_days));
    const uint32_t day_ms =
        static_cast<uint32_t>(static_cast<int64_t>(delta_days) * static_cast<int64_t>(kMsPerDay));
    const uint32_t rem_ms = static_cast<uint32_t>(new_ms) - day_ms;
    StoreBE32(base + self + 88u, static_cast<uint32_t>(day));
    StoreBE32(base + self + 80u, rem_ms);
    ctx.r3.u64 = year_u;
    ctx.r4.u64 = cur_ms_u;
    ctx.r5.s64 = kMsPerDay;
    ctx.r6.s64 = shifted;
    sub_82E59348(ctx, base);
    const int32_t days_in_year = ((ctx.r3.u32 & 0xFFu) != 0u) ? 366 : 365;
    if (day >= days_in_year) {
      StoreBE32(base + self + 84u, year_u + 1u);
      StoreBE32(base + self + 88u, static_cast<uint32_t>(day) - static_cast<uint32_t>(days_in_year));
    } else if (day < 0) {
      const uint32_t prev_year = year_u - 1u;
      StoreBE32(base + self + 84u, prev_year);
      ctx.r3.s64 = static_cast<int64_t>(year_u) - 1;
      sub_82E59348(ctx, base);
      const int32_t prev_days = ((ctx.r3.u32 & 0xFFu) != 0u) ? 366 : 365;
      StoreBE32(base + self + 88u, static_cast<uint32_t>(day) + static_cast<uint32_t>(prev_days));
    }
  }
}

// sub_82EEA4E8 (crackdown2_recomp.164.cpp:31204, 42L, 9c/9u, ind, bctrl,i64)
REX_HOOK_RAW(sub_82EEA4E8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82EEA4E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r4.u64 = 0x820D37BCu;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = self64;
}

// sub_82F01438 (crackdown2_recomp.15.cpp:32070, 22L, 9c/9u, leaf, i64)
REX_HOOK_RAW(sub_82F01438) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82F01438(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = LoadBE32(base + ctx.r4.u32);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0xFFFFFFFFu);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self, val);
  StoreBE32(base + self + 16u, 0u);
}

// ===== Wave 23 Part 3 (45 hooks) =====

// sub_823F2F90 (crackdown2_recomp.107.cpp:4576, 137L, 9c/8u, dir, fp,i64)
REX_HOOK_RAW(sub_823F2F90) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_823F2F90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint8_t old_flags = LoadBE8(base + self + 1244u);
  const uint8_t flags = static_cast<uint8_t>(
      (old_flags & 0x01u) |
      ((arg5 & 0x01u) << 7) |
      ((arg5 & 0x02u) << 5) |
      ((arg5 & 0x04u) << 3) |
      ((arg5 & 0x08u) << 1) |
      ((arg5 & 0x10u) >> 1) |
      ((arg5 & 0x20u) >> 3) |
      ((arg5 & 0x40u) >> 5));
  const float f13 = LoadBEF32(base + 0x830BCFE4u);
  const float f0 = LoadBEF32(base + 0x820F75DCu);
  StoreBE32(base + self + 1228u, 0u);
  StoreBE32(base + self + 1228u, arg4);
  StoreBEF32(base + self + 1232u, f13);
  StoreBE8(base + self + 1244u, flags);
  StoreBEF32(base + self + 1236u, f0);
  StoreBEF32(base + self + 1240u, f0);
  ctx.r11.u64 = self + 1200u;
  ctx.r3.u64 = LoadBE32(base + self + 1288u);
  sub_823F8100(ctx, base);
  const uint32_t item = ctx.r3.u32;
  StoreBEF32(base + item + 16u, LoadBEF32(base + 0x820F7680u));
  StoreBE8(base + item + 65u, 1u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = item;
  sub_823F4758(ctx, base);
}

// sub_8242BFC0 (crackdown2_recomp.81.cpp:5562, 50L, 9c/8u, dir, fp,i64)
REX_HOOK_RAW(sub_8242BFC0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8242BFC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t idx_off = (ctx.r3.u32 << 2) & 0xFFFFFFFCu;
  const float addend = LoadBEF32(base + static_cast<uint32_t>(0x8373B820u + idx_off));
  sub_82C3C550(ctx, base);
  const float cur = LoadBEF32(base + 0x832D5084u);
  StoreBEF32(base + 0x832D5084u,
             static_cast<float>(static_cast<double>(cur) + static_cast<double>(addend)));
}

// sub_826D6D78 (crackdown2_recomp.124.cpp:11546, 116L, 9c/8u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_826D6D78) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_826D6D78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const double farg1 = ctx.f1.f64;
  uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  ctx.f1.f64 = farg1;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1544u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.u32 == 0u) {
    return;
  }
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1544u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r4.u64 = arg4 & 0xFFu;
  sub_825FEAC0(ctx, base);
  const uint32_t target = ctx.r3.u32;
  if (target == 0u) {
    return;
  }
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1000u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = target;
    sub_82601F58(ctx, base);
  } else {
    const uint32_t tvtbl = LoadBE32(base + target);
    ctx.r3.u64 = target;
    ctx.f1.f64 = farg1;
    ctx.ctr.u64 = LoadBE32(base + tvtbl + 24u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_826D6F48 (crackdown2_recomp.84.cpp:11785, 74L, 9c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_826D6F48) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_826D6F48(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t list_hdr = self + 4480u;
  if (idx < 0) {
    ctx.r3.s64 = idx;
    return;
  }
  const uint32_t end_ptr = LoadBE32(base + list_hdr);
  const int32_t count = static_cast<int32_t>(PpcSraw((end_ptr - list_hdr) - 16u, 2));
  if (count <= idx) {
    ctx.r3.s64 = idx;
    return;
  }
  const uint32_t slot_off = ((static_cast<uint32_t>(idx) + 1124u) << 2) & 0xFFFFFFFCu;
  const uint32_t entry = LoadBE32(base + static_cast<uint32_t>(self + slot_off));
  if (entry == 0u) {
    ctx.r3.s64 = idx;
    return;
  }
  const uint32_t end_ptr2 = LoadBE32(base + list_hdr);
  const int32_t count2 = static_cast<int32_t>(PpcSraw((end_ptr2 - list_hdr) - 16u, 2));
  const uint32_t mask = (idx < count2) ? 0xFFFFFFFFu : 0u;
  const uint32_t ptr = mask & entry;
  ctx.r3.s64 = (LoadBE32(base + ptr + 16u) == 0u)
                   ? static_cast<int32_t>(static_cast<uint32_t>(idx) + 1u)
                   : static_cast<int32_t>(static_cast<uint32_t>(idx) - 1u);
}

// sub_8281F560 (crackdown2_recomp.80.cpp:15384, 48L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8281F560) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8281F560(ctx, base);
    return;
  }
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + 0x8392BC24u);
  StoreBE32(base + p + 8u, arg3);
  const uint32_t begin = LoadBE32(base + 0x83A0580Cu);
  const uint32_t end = LoadBE32(base + 0x83A05810u);
  if (((end - begin) & 0xFFFFFFFCu) == 0u) {
    return;
  }
  const uint32_t item = LoadBE32(base + end - 4u);
  if (item == 0u) {
    return;
  }
  ctx.r3.u64 = item;
  ctx.r4.u64 = LoadBE8(base + item + 149u);
  ctx.r5.s64 = 1;
  ctx.r6.s64 = 1;
  ctx.r7.u64 = arg3;
  ctx.r8.s64 = 1;
  sub_8290C600(ctx, base);
}

// sub_8284E3E0 (crackdown2_recomp.122.cpp:16047, 129L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8284E3E0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8284E3E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t s80 = frame.sp + 80u;
  const uint32_t s96 = frame.sp + 96u;
  const uint32_t s128 = frame.sp + 128u;
  ctx.r3.u64 = s80;
  sub_82F014B0(ctx, base);
  ctx.r3.u64 = s128;
  ctx.r4.u64 = arg3;
  sub_82438138(ctx, base);
  const uint32_t ret_str = ctx.r3.u32;
  const uint32_t cstr = (LoadBE32(base + ret_str + 24u) < 16u)
                            ? (ret_str + 4u)
                            : LoadBE32(base + ret_str + 4u);
  ctx.r3.u64 = s80;
  ctx.r4.u64 = cstr;
  ctx.r5.u64 = 0x8215BDE0u;
  sub_82F02338(ctx, base);
  if (LoadBE32(base + frame.sp + 152u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 132u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + frame.sp + 148u, 0u);
  StoreBE32(base + frame.sp + 152u, 15u);
  StoreBE8(base + frame.sp + 132u, 0u);
  ctx.r3.u64 = s96;
  ctx.r4.u64 = s80;
  ctx.r5.s64 = 0;
  sub_82F01460(ctx, base);
  const uint32_t obj = LoadBE32(base + frame.sp + 96u);
  if (obj != LoadBE32(base + 0x83821310u) && LoadBE32(base + obj) != 0u) {
    ctx.r3.u64 = s96;
    sub_82F01D90(ctx, base);
  }
  const uint32_t result = LoadBE32(base + frame.sp + 100u);
  ctx.r3.u64 = s80;
  sub_82F02110(ctx, base);
  ctx.r3.u64 = s80;
  sub_82580578(ctx, base);
  ctx.r3.u64 = result;
}

// sub_82938BB0 (crackdown2_recomp.141.cpp:18509, 98L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82938BB0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82938BB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    const uint32_t begin = LoadBE32(base + self + 12u);
    const uint32_t end = LoadBE32(base + self + 8u);
    const uint32_t cand = static_cast<uint32_t>(
        begin + ((static_cast<uint32_t>(idx) << 3) & 0xFFFFFFF8u) - 8u);
    if (cand >= end) {
      ctx.r3.s64 = 0;
      return;
    }
    slot = cand;
  } else {
    ctx.r3.u64 = self;
    ctx.r4.s64 = idx;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  if (slot == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + slot)) != 4) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = slot;
    sub_82947CF0(ctx, base);
    if (ctx.r3.s32 == 0) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  const uint32_t obj = LoadBE32(base + slot + 4u);
  ctx.r3.u64 = LoadBE32(base + obj + 12u);
}

// sub_82953910 (crackdown2_recomp.102.cpp:18270, 61L, 9c/8u, dir, i64)
REX_HOOK_RAW(sub_82953910) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82953910(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t saved = LoadBE32(base + self + 32u);
  const uint32_t obj = LoadBE32(base + self + 12u);
  StoreBE32(base + self + 32u, 0xFFFFFFFFu);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x007FFF94u;
  ctx.r5.u64 = LoadBE32(base + obj + 8u);
  sub_82953748(ctx, base);
  const uint32_t slot = frame.sp + 80u;
  StoreBE32(base + slot, ctx.r3.u32);
  ctx.r3.u64 = self;
  ctx.r4.u64 = slot;
  ctx.r5.u64 = saved;
  sub_82953348(ctx, base);
  ctx.r3.u64 = LoadBE32(base + slot);
}

// sub_82955A58 (crackdown2_recomp.58.cpp:18019, 6L, 9c/8u, leaf, imp)
REX_HOOK_RAW(sub_82955A58) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82955A58(ctx, base);
    return;
  }
  __imp__MmQueryAddressProtect(ctx, base);
}

// sub_829E3DA8 (crackdown2_recomp.223.cpp:18949, 45L, 9c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_829E3DA8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829E3DA8(ctx, base);
    return;
  }
  const uint32_t tag = LoadBE32(base + ctx.r3.u32) & 0xFFF00000u;
  const bool match = (tag == 0x20000000u) || (tag == 0x20100000u) ||
                     (tag == 0x20400000u) || (tag == 0x20500000u) ||
                     (tag == 0x50000000u);
  ctx.r3.s64 = match ? 1 : 0;
}

// sub_829E4B28 (crackdown2_recomp.239.cpp:18322, 41L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_829E4B28) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829E4B28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (self == 0u) {
    return;
  }
  ctx.r3.u64 = self;
  sub_829B5978(ctx, base);
  const uint32_t list = ctx.r3.u32;
  StoreBE32(base + self + 120u, LoadBE32(base + list + 4u));
  StoreBE32(base + list + 4u, self);
}

// sub_82A67720 (crackdown2_recomp.145.cpp:19781, 72L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82A67720) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A67720(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  uint32_t val = 0u;
  if (arg4 == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82058A1Cu;
    ctx.r6.u64 = 0x82058930u;
    ctx.r7.s64 = 3540;
    sub_82A625A0(ctx, base);
    val = 0u;
  } else {
    val = LoadBE32(base + arg4 + 8u);
  }
  const uint32_t cur = LoadBE32(base + self + 16u);
  ctx.r3.u64 = (cur != val) ? val : 0u;
}

// sub_82AFC4A0 (crackdown2_recomp.4.cpp:22144, 75L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82AFC4A0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82AFC4A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t count = (ctx.r4.u32 > 10u) ? ctx.r4.u32 : 10u;
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(count * 12u + 16u);
  sub_82A6F8F0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  StoreBE32(base + node + 12u, count);
  const uint32_t aligned = node & 0xFFFFFFFEu;
  StoreBE32(base + node + 8u, 0u);
  const uint32_t old_head = LoadBE32(base + self);
  StoreBE32(base + aligned, old_head);
  const uint32_t old_head_aligned = LoadBE32(base + self) & 0xFFFFFFFEu;
  StoreBE32(base + old_head_aligned, aligned);
  StoreBE32(base + aligned + 4u, self | 1u);
  StoreBE32(base + self, aligned + 4u);
}

// sub_82C93D68 (crackdown2_recomp.60.cpp:25121, 117L, 9c/8u, ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82C93D68) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C93D68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t count = ctx.r4.u32;
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = (count << 2) & 0xFFFFFFFCu;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t arr = ctx.r3.u32;
  if (arr != 0u) {
    for (uint32_t i = 0u; i < count; ++i) {
      const uint32_t elem = static_cast<uint32_t>(arr + (i << 2));
      if (elem != 0u) {
        StoreBEF32(base + elem, LoadBEF32(base + 0x8211499Cu));
      }
    }
  }
  ctx.r3.u64 = arr;
}

// sub_82DADC58 (crackdown2_recomp.143.cpp:29493, 78L, 9c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82DADC58) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DADC58(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t old_node = ctx.r4.u32;
  const uint32_t new_node = ctx.r5.u32;
  const uint32_t parent = LoadBE32(base + old_node + 8u);
  if (parent != 0u) {
    if (old_node == LoadBE32(base + tree)) {
      StoreBE32(base + tree, new_node);
    } else {
      const uint32_t child_off = (old_node != LoadBE32(base + parent + 12u)) ? 16u : 12u;
      StoreBE32(base + parent + child_off, new_node);
    }
    if (new_node != 0u) {
      StoreBE32(base + new_node + 8u, parent);
      const uint32_t left = LoadBE32(base + old_node + 12u);
      if (left != 0u) {
        StoreBE32(base + new_node + 12u, left);
        StoreBE32(base + left + 8u, new_node);
      }
      const uint32_t right = LoadBE32(base + old_node + 16u);
      if (right != 0u) {
        StoreBE32(base + new_node + 16u, right);
        StoreBE32(base + right + 8u, new_node);
      }
    }
  }
  StoreBE32(base + old_node + 16u, 0u);
  StoreBE32(base + old_node + 12u, 0u);
  StoreBE32(base + old_node + 8u, 0u);
}

// sub_82E45098 (crackdown2_recomp.133.cpp:29187, 59L, 9c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82E45098) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E45098(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t slot = frame.sp + 80u;
  ctx.r3.u64 = slot;
  ctx.r4.u64 = src + 2776u;
  sub_82EBBB70(ctx, base);
  const uint32_t obj = LoadBE32(base + slot);
  if (obj != 0u) {
    StoreBE32(base + obj + 4u, LoadBE32(base + obj + 4u) + 1u);
  }
  StoreBE32(base + out_ptr, obj);
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    sub_82D98D70(ctx, base);
  }
  ctx.r3.u64 = out_ptr;
}

// sub_82E7BD40 (crackdown2_recomp.156.cpp:28847, 65L, 9c/8u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82E7BD40) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E7BD40(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + dst + 0u, src);
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 52u));
  StoreBE32(base + dst + 8u, LoadBE32(base + src + 52u));
  StoreBE32(base + dst + 12u, LoadBE32(base + src + 56u));
  StoreBE32(base + dst + 16u, LoadBE32(base + src + 60u));
  StoreBE32(base + dst + 20u, LoadBE32(base + src + 64u));
  StoreBE32(base + dst + 24u, 0u);
  StoreBE32(base + dst + 28u, LoadBE32(base + src + 56u));
  const uint32_t addr = ((LoadBE8(base + src + 36u) & 0x02u) != 0u) ? 0x82074720u : 0x8208E84Cu;
  StoreBEF32(base + dst + 32u, LoadBEF32(base + addr));
}

// sub_82E7BDA8 (crackdown2_recomp.229.cpp:29022, 49L, 9c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E7BDA8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E7BDA8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r10 = LoadBE32(base + self + 8u);
  const uint32_t r11_off = LoadBE16(base + self + 20u);
  const uint32_t r9_ptr = LoadBE32(base + self + 4u);
  const uint32_t hdr = static_cast<uint32_t>(r10 - r11_off);
  const int32_t avail = static_cast<int32_t>((r9_ptr - hdr) - 8u);
  const int32_t cap = static_cast<int32_t>(LoadBE32(base + hdr + 4u));
  if (avail < cap) {
    return;
  }
  const uint32_t next = LoadBE32(base + hdr);
  const uint32_t next_data = (next != 0u) ? (next + 8u) : 0u;
  StoreBE32(base + self + 4u, next_data);
  if (next == 0u) {
    return;
  }
  StoreBE32(base + self + 8u, next_data);
  StoreBE16(base + self + 20u, static_cast<uint16_t>((next_data - next) & 0xFFFFu));
}

// sub_824DFD90 (crackdown2_recomp.204.cpp:6420, 86L, 9c/7u, leaf, fp,i64)
REX_HOOK_RAW(sub_824DFD90) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824DFD90(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + dst + 28u, LoadBE32(base + src + 28u));
  uint8_t flags = static_cast<uint8_t>(
      (LoadBE8(base + dst + 44u) & 0x07u) | (LoadBE8(base + src + 44u) & 0xF8u));
  StoreBE8(base + dst + 44u, flags);
  StoreBEF32(base + dst + 32u, LoadBEF32(base + src + 32u));
  StoreBEF32(base + dst + 36u, LoadBEF32(base + src + 36u));
  StoreBEF32(base + dst + 40u, LoadBEF32(base + src + 40u));
  flags = static_cast<uint8_t>(
      (flags & 0xFDu) | (LoadBE8(base + src + 44u) & 0x02u));
  StoreBE8(base + dst + 44u, flags);
}

// sub_824E3EB8 (crackdown2_recomp.119.cpp:7038, 71L, 9c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_824E3EB8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824E3EB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t s80 = frame.sp + 80u;
  const uint32_t s112 = frame.sp + 112u;
  ctx.r3.u64 = s80;
  ctx.r4.u64 = 0x8210F948u;
  sub_823CD588(ctx, base);
  ctx.r3.u64 = s112;
  ctx.r4.u64 = s80;
  sub_823CD978(ctx, base);
  StoreBE32(base + s112, 0x820FAA24u);
  ctx.r3.u64 = s112;
  sub_823CDB90(ctx, base);
  StoreBE32(base + s112, 0x820FAA24u);
  ctx.r3.u64 = s112;
  sub_823CDA98(ctx, base);
  if (LoadBE32(base + frame.sp + 104u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 84u);
    sub_8264DCF8(ctx, base);
  }
}

// sub_8258BC68 (crackdown2_recomp.244.cpp:8110, 84L, 9c/7u, leaf, fp,i64)
REX_HOOK_RAW(sub_8258BC68) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8258BC68(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 4u, static_cast<uint8_t>(LoadBE8(base + self + 4u) & 0x7Fu));
  StoreBE32(base + self + 8u, 0x82155680u);
  StoreBE32(base + self + 20u, 0u);
  const uint8_t b27 = static_cast<uint8_t>(LoadBE8(base + self + 27u) & 0x3Fu);
  StoreBE8(base + self + 24u, 0u);
  StoreBE32(base + self + 0u, 0x82006934u);
  StoreBE8(base + self + 25u, 0u);
  StoreBE8(base + self + 26u, 1u);
  StoreBE8(base + self + 27u, b27);
  StoreBEF32(base + self + 32u, LoadBEF32(base + 0x8383A850u));
  StoreBEF32(base + self + 36u, LoadBEF32(base + 0x8383A854u));
  StoreBEF32(base + self + 40u, LoadBEF32(base + 0x8383A858u));
  StoreBEF32(base + self + 44u, LoadBEF32(base + 0x8208E84Cu));
  StoreBE32(base + self + 48u, 0xFFFFFFFFu);
  StoreBE32(base + self + 52u, 0u);
  StoreBE8(base + self + 24u, 6u);
}

// sub_82765938 (crackdown2_recomp.225.cpp:13164, 177L, 9c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82765938) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82765938(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  if (arg4 == 0u) {
    ctx.r3.u64 = self;
    return;
  }
  const uint32_t tag = LoadBE32(base + self) - 1u;
  if (tag > 4u) {
    ctx.r3.s64 = 0;
    return;
  }
  if (tag <= 1u) {
    const uint32_t obj = LoadBE32(base + self + 12u);
    const uint32_t flag = LoadBE32(base + obj + 24u);
    const uint32_t vtbl = LoadBE32(base + obj + 56u);
    if (flag != 0u) {
      StoreBE32(base + obj + 40u, 4u);
      StoreBE32(base + obj + 32u, 3u);
    }
    ctx.r3.u64 = obj;
    ctx.r4.u64 = arg4;
    ctx.r5.s64 = 2;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 56u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r3.u64 = self;
    return;
  }
  if (tag == 2u) {
    const uint32_t cur = LoadBE32(base + self + 12u);
    const uint32_t maxv = LoadBE32(base + self + 16u);
    const uint32_t next = cur + arg4;
    if (next > maxv) {
      StoreBE32(base + self + 12u, maxv);
      ctx.r3.s64 = 0;
    } else {
      StoreBE32(base + self + 12u, next);
      ctx.r3.u64 = self;
    }
    return;
  }
  if (tag == 3u) {
    const uint32_t fn = LoadBE32(base + self + 24u);
    ctx.r3.u64 = LoadBE32(base + self + 28u);
    ctx.r4.u64 = arg4;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r3.u64 = (ctx.r3.u32 != 0u) ? self : 0u;
    return;
  }
  ctx.r3.u64 = arg4;
  sub_82765738(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82829920 (crackdown2_recomp.127.cpp:14860, 82L, 9c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82829920) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82829920(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if (a == b) {
    return;
  }
  const uint32_t a4 = LoadBE32(base + a + 4u);
  const uint32_t a8 = LoadBE32(base + a + 8u);
  const uint32_t a12 = LoadBE32(base + a + 12u);
  const uint32_t a16 = LoadBE32(base + a + 16u);
  StoreBE32(base + a + 4u, LoadBE32(base + b + 4u));
  StoreBE32(base + a + 8u, LoadBE32(base + b + 8u));
  StoreBE32(base + a + 12u, LoadBE32(base + b + 12u));
  StoreBE32(base + a + 16u, LoadBE32(base + b + 16u));
  StoreBE32(base + b + 8u, a8);
  StoreBE32(base + b + 16u, a16);
  StoreBE32(base + b + 4u, a4);
  StoreBE32(base + b + 12u, a12);
  const uint32_t a20 = LoadBE32(base + a + 20u);
  const uint32_t b20 = LoadBE32(base + b + 20u);
  StoreBE32(base + a + 20u, b20);
  StoreBE32(base + b + 20u, a20);
  const uint32_t a24 = LoadBE32(base + a + 24u);
  const uint32_t b24 = LoadBE32(base + b + 24u);
  StoreBE32(base + a + 24u, b24);
  StoreBE32(base + b + 24u, a24);
}

// sub_829B27D8 (crackdown2_recomp.165.cpp:17605, 42L, 9c/7u, leaf, i64)
REX_HOOK_RAW(sub_829B27D8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829B27D8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 24u, ctx.r6.u32);
  StoreBE32(base + self + 16u, ctx.r4.u32);
  StoreBE32(base + self + 20u, ctx.r5.u32);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 4u, 6u);
  StoreBE32(base + self + 0u, 0x8202D7A0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 28u, ctx.r7.u32);
  StoreBE32(base + self + 32u, ctx.r8.u32);
  StoreBE32(base + self + 36u, 0u);
  StoreBE32(base + self + 40u, 0xFFFFFFFFu);
  StoreBE32(base + self + 44u, 0u);
  StoreBE32(base + self + 48u, 0u);
}

// sub_82A07600 (crackdown2_recomp.193.cpp:19460, 93L, 9c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82A07600) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A07600(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  ctx.r5.u64 = arg5;
  sub_82A07460(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  const uint32_t inner = LoadBE32(base + obj + 16u);
  if (inner == 0u) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + inner + 4u)) != 9) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + inner + 16u)) != 0) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  const uint32_t p32 = LoadBE32(base + obj + 32u);
  const uint32_t p8 = LoadBE32(base + p32 + 8u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg5;
  ctx.r5.u64 = p8 + 16u;
  ctx.r6.u64 = obj + 48u;
  sub_82A00B40(ctx, base);
  if (ctx.r3.s32 >= 0) {
    ctx.r3.s64 = 0;
  }
}

// sub_82A82AC8 (crackdown2_recomp.36.cpp:19965, 59L, 9c/7u, dir, i64)
REX_HOOK_RAW(sub_82A82AC8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A82AC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t alloc = ctx.r5.u32;
  ctx.r3.u64 = alloc;
  ctx.r4.s64 = 20;
  ctx.r5.s64 = 26;
  sub_82A774D8(ctx, base);
  const uint32_t item = ctx.r3.u32;
  StoreBE32(base + item + 12u, node);
  StoreBE32(base + item + 8u, LoadBE32(base + node + 4u));
  StoreBE32(base + node + 4u, item);
  ctx.r3.u64 = self;
  ctx.r4.u64 = item;
  sub_82A82A68(ctx, base);
}

// sub_82B5F000 (crackdown2_recomp.88.cpp:21538, 49L, 9c/7u, dir, i64)
REX_HOOK_RAW(sub_82B5F000) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B5F000(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  ctx.r3.u64 = arg5;
  ctx.r4.u64 = arg4;
  ctx.r5.u64 = LoadBE32(base + self);
  sub_82B6FE30(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + self + 4u);
  ctx.r4.u64 = obj;
  sub_82B6FB40(ctx, base);
  ctx.r3.u64 = obj;
}

// sub_82B832D0 (crackdown2_recomp.177.cpp:22434, 43L, 9c/7u, leaf, i64,imp,carry)
REX_HOOK_RAW(sub_82B832D0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B832D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t out_slot = frame.sp + 80u;
  ctx.r3.s64 = 252;
  ctx.r4.u64 = 0x00058006u;
  ctx.r5.u64 = out_slot;
  ctx.r6.s64 = 0;
  __imp__XMsgInProcessCall(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.s64 = 1;
  } else {
    ctx.r3.u64 = LoadBE32(base + out_slot);
  }
}

// sub_82B849E8 (crackdown2_recomp.167.cpp:23467, 92L, 9c/7u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82B849E8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B849E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t key = ctx.r3.u32;
  const uint32_t obj_sp = frame.sp + 80u;
  StoreBE32(base + obj_sp, 0x8206AA2Cu);
  ctx.r3.u64 = obj_sp;
  ctx.ctr.u64 = LoadBE32(base + 0x8206AA2Cu + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE32(base + obj_sp, 0x8206AA2Cu);
  const uint32_t tbl = LoadBE32(base + ctx.r3.u32);
  const uint32_t count = LoadBE32(base + tbl + 4u);
  const uint32_t arr = tbl + 8u;
  for (uint32_t i = 0u; i < count; ++i) {
    const uint32_t elem = static_cast<uint32_t>(arr + i * 20u);
    if (LoadBE32(base + elem) == key) {
      ctx.r3.u64 = elem;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82B86B78 (crackdown2_recomp.38.cpp:22698, 59L, 9c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82B86B78) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B86B78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x832BCA78u);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + 0x832BCA78u, guard | 1u);
    ctx.r3.u64 = 0x832BCA74u;
    sub_82B86B00(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + 0x832BCA64u);
}

// sub_82C84E70 (crackdown2_recomp.248.cpp:24682, 109L, 9c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82C84E70) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C84E70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle = ctx.r4.u32;
  const uint32_t counts_ptr = ctx.r5.u32;
  const uint32_t out_lvl = ctx.r6.u32;
  const uint32_t out_idx = ctx.r7.u32;
  if ((handle & 0x80000000u) != 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t raw_lvl = (handle >> 24) & 0x7Fu;
  const uint32_t lvl = 127u - raw_lvl;
  if (lvl > 2u) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE32(base + out_lvl, lvl);
  uint32_t p = static_cast<uint32_t>(counts_ptr + (lvl << 1));
  uint32_t idx = 0x00FFFFFEu - (handle & 0x00FFFFFFu);
  if (idx >= LoadBE16(base + p)) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE32(base + out_idx, idx);
  for (uint32_t i = 0u; i < lvl; ++i) {
    p -= 2u;
    idx += LoadBE16(base + p);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + self + 20u) | (idx + 1u);
  sub_82C84E20(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = (LoadBE32(base + obj + 156u) != 0u) ? obj : 0u;
}

// sub_82CDBD18 (crackdown2_recomp.103.cpp:24526, 135L, 9c/7u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82CDBD18) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CDBD18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  double f0 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double f13_scale = static_cast<double>(LoadBEF32(base + 0x820008C0u));
  uint32_t cur = LoadBE32(base + self + 24u);
  const uint32_t end = LoadBE32(base + self + 28u);
  while (cur != end) {
    const double f12 = static_cast<double>(LoadBEF32(base + cur + 8u));
    cur += 12u;
    const double f11 = static_cast<double>(static_cast<float>(f12 * f0));
    f0 = static_cast<double>(static_cast<float>(f11 * f13_scale));
  }
  const uint8_t b202 = LoadBE8(base + self + 202u);
  if (b202 != 255u) {
    const double f10 = static_cast<double>(static_cast<float>(static_cast<double>(b202)));
    const double f9 = static_cast<double>(static_cast<float>(f10 * f0));
    f0 = static_cast<double>(static_cast<float>(f9 * f13_scale));
  }
  const uint8_t b203 = LoadBE8(base + self + 203u);
  if (b203 != 255u) {
    const double f10 = static_cast<double>(static_cast<float>(static_cast<double>(b203)));
    const double f9 = static_cast<double>(static_cast<float>(f10 * f0));
    f0 = static_cast<double>(static_cast<float>(f9 * f13_scale));
  }
  const double f10 = static_cast<double>(static_cast<float>(
      static_cast<double>(LoadBEF32(base + self + 108u)) +
      static_cast<double>(LoadBEF32(base + self + 36u))));
  const double f8 = static_cast<double>(static_cast<float>(
      static_cast<double>(LoadBEF32(base + self + 116u)) +
      static_cast<double>(LoadBEF32(base + self + 40u))));
  const double c_zero = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  const double c_sub = static_cast<double>(LoadBEF32(base + 0x820878F4u));
  const double c_ms = static_cast<double>(LoadBEF32(base + 0x82094F60u));
  const double f7 = (f10 >= 0.0) ? c_zero : f10;
  const double f6 = (f8 >= 0.0) ? c_zero : f8;
  const double f5 = static_cast<double>(static_cast<float>(f7 - c_sub));
  const double f4 = static_cast<double>(static_cast<float>(f6 - c_sub));
  StoreBEF32(base + self + 112u, static_cast<float>(std::fma(f5, f0, -c_ms)));
  StoreBEF32(base + self + 120u, static_cast<float>(std::fma(f4, f0, -c_ms)));
}

// sub_82CEFA60 (crackdown2_recomp.220.cpp:27613, 75L, 9c/7u, dir, fp,i64)
REX_HOOK_RAW(sub_82CEFA60) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CEFA60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out_ptr = ctx.r3.u32;
  const double f0 = static_cast<double>(static_cast<float>(
      ctx.f1.f64 * static_cast<double>(LoadBEF32(base + 0x821149A4u))));
  const double f_thresh = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  const double f_half = static_cast<double>(LoadBEF32(base + 0x820008D4u));
  if (f0 < f_thresh) {
    ctx.f1.f64 = static_cast<double>(static_cast<float>(f0 - f_half));
    sub_82F17FE0(ctx, base);
  } else {
    ctx.f1.f64 = static_cast<double>(static_cast<float>(f0 + f_half));
    sub_82F17E40(ctx, base);
  }
  const double rounded = static_cast<double>(static_cast<float>(ctx.f1.f64));
  const int32_t ival = std::isnan(rounded)
                           ? INT_MIN
                           : (rounded >= static_cast<double>(INT_MAX)
                                  ? INT_MAX
                                  : (rounded <= static_cast<double>(INT_MIN)
                                         ? INT_MIN
                                         : static_cast<int32_t>(rounded)));
  StoreBE16(base + out_ptr, static_cast<uint16_t>(static_cast<uint32_t>(ival) & 0xFFFFu));
}

// sub_82D70298 (crackdown2_recomp.198.cpp:25174, 62L, 9c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D70298) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82D70298(ctx, base);
    return;
  }
  const uint32_t pool = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t ret = LoadBE32(base + node);
  if (node == LoadBE32(base + pool + 204u)) {
    StoreBE32(base + pool + 204u, LoadBE32(base + node + 4u));
  } else {
    const uint32_t prev = LoadBE32(base + node + 8u);
    StoreBE32(base + prev + 4u, LoadBE32(base + node + 4u));
  }
  if (node == LoadBE32(base + pool + 208u)) {
    StoreBE32(base + pool + 208u, LoadBE32(base + node + 8u));
  } else {
    const uint32_t next = LoadBE32(base + node + 4u);
    StoreBE32(base + next + 8u, LoadBE32(base + node + 8u));
  }
  StoreBE32(base + node + 4u, LoadBE32(base + pool));
  StoreBE32(base + pool, node);
  StoreBE32(base + pool + 212u, LoadBE32(base + pool + 212u) - 1u);
  ctx.r3.u64 = ret;
}

// sub_8247EC98 (crackdown2_recomp.162.cpp:6087, 69L, 9c/6u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8247EC98) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8247EC98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t child = LoadBE32(base + self + 52u);
  if (child == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl = LoadBE32(base + child + 48u);
  ctx.r3.u64 = child + 48u;
  ctx.r4.u64 = LoadBE32(base + 0x8384C080u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + self + 52u);
}

// sub_82485BA0 (crackdown2_recomp.115.cpp:6376, 53L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82485BA0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82485BA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0u);
  for (uint32_t i = 0u; i < 8u; ++i) {
    ctx.r3.u64 = static_cast<uint32_t>(self + i * 152u + 8u);
    sub_82485D38(ctx, base);
  }
}

// sub_8258E740 (crackdown2_recomp.20.cpp:8553, 150L, 9c/6u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_8258E740) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8258E740(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj16 = LoadBE32(base + self + 16u);
  const uint32_t owner = LoadBE32(base + obj16 + 304u);
  if ((LoadBE8(base + owner + 121u) & 1u) != 0u) {
    const uint32_t target = LoadBE32(base + owner + 2060u);
    const uint32_t vtbl = LoadBE32(base + target);
    ctx.r3.u64 = target;
    ctx.r4.s64 = 1;
    ctx.r5.s64 = 0;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 112u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = self;
  sub_8258EAC8(ctx, base);
  const uint32_t obj16b = LoadBE32(base + self + 16u);
  const uint32_t p464 = LoadBE32(base + obj16b + 464u);
  if (p464 != 0u && static_cast<uint32_t>(p464 - 28u) != 0u) {
    const uint32_t p_next = LoadBE32(base + obj16b + 464u);
    const uint8_t b349 = LoadBE8(base + obj16b + 349u);
    const uint32_t vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.r4.u64 = (p_next != 0u) ? static_cast<uint32_t>(p_next - 28u) : 0u;
    ctx.r5.s64 = 27;
    ctx.r6.u64 = b349;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 96u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint32_t obj16c = LoadBE32(base + self + 16u);
    const uint32_t owner_c = LoadBE32(base + obj16c + 304u);
    const uint32_t sub5408 = LoadBE32(base + owner_c + 5408u);
    if (sub5408 != 0u) {
      const uint32_t svtbl = LoadBE32(base + sub5408);
      ctx.r3.u64 = sub5408;
      ctx.r4.s64 = 4;
      ctx.r5.s64 = 17;
      ctx.r6.s64 = 3;
      ctx.ctr.u64 = LoadBE32(base + svtbl + 292u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  const uint32_t obj16d = LoadBE32(base + self + 16u);
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + self + 88u));
  ctx.r3.u64 = LoadBE32(base + obj16d + 304u);
  sub_823A0C38(ctx, base);
  StoreBE8(base + self + 93u, static_cast<uint8_t>(LoadBE8(base + self + 93u) | 32u));
}

// sub_825B99E0 (crackdown2_recomp.16.cpp:9454, 65L, 9c/6u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_825B99E0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_825B99E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj16 = LoadBE32(base + self + 16u);
  const uint32_t owner = LoadBE32(base + obj16 + 304u);
  const uint32_t vtbl = LoadBE32(base + owner);
  ctx.r3.u64 = owner;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 196u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint8_t flag = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
  ctx.r3.u64 = self;
  if (flag != 0u) {
    sub_825B9D58(ctx, base);
  } else {
    sub_825B9A48(ctx, base);
  }
  const uint32_t obj16b = LoadBE32(base + self + 16u);
  ctx.r3.u64 = LoadBE32(base + obj16b + 304u);
  sub_821E7C68(ctx, base);
}

// sub_82813C58 (crackdown2_recomp.183.cpp:14557, 95L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82813C58) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82813C58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t key = ctx.r3.u32;
  const uint32_t idx_in = ctx.r4.u32 - 2u;
  uint32_t bucket = 0u;
  if (idx_in <= 12u) {
    ctx.r3.u64 = idx_in;
    sub_82812F90(ctx, base);
    bucket = ctx.r3.u32;
  }
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(0x83929180u + ((bucket << 2) & 0xFFFFFFFCu)));
  const uint32_t arr = static_cast<uint32_t>(0x83921180u + ((bucket << 13) & 0xFFFFE000u));
  for (uint32_t i = 0u; i < count; ++i) {
    const uint32_t elem = static_cast<uint32_t>(arr + (i << 3));
    if (LoadBE32(base + elem) == key) {
      ctx.r3.u64 = elem;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82954070 (crackdown2_recomp.196.cpp:18253, 118L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82954070) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82954070(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const int32_t a = static_cast<int32_t>(LoadBE32(base + node + 12u));
  const int32_t b = static_cast<int32_t>(LoadBE32(base + node + 16u));
  ctx.r3.u64 = self;
  ctx.r4.u64 = node;
  if (a != b) {
    sub_82953FD0(ctx, base);
  } else {
    sub_82953A20(ctx, base);
  }
  const int32_t kind = static_cast<int32_t>(LoadBE32(base + node));
  if (kind == 1) {
    if (static_cast<int32_t>(LoadBE32(base + self + 40u) + 250u) > 511) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = node;
      sub_82953FD0(ctx, base);
      return;
    }
    const uint32_t sp80 = frame.sp + 80u;
    const uint32_t sp88 = frame.sp + 88u;
    StoreBE32(base + sp80, 5u);
    StoreBE32(base + frame.sp + 84u, LoadBE32(base + self + 4u));
    StoreBE32(base + sp88, 0u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = sp80;
    ctx.r5.u64 = sp88;
    sub_829534D0(ctx, base);
    const uint32_t res = ctx.r3.u32;
    StoreBE32(base + node + 4u, res);
    StoreBE32(base + node, 4u);
    ctx.r3.s64 = static_cast<int32_t>(res + 250u);
    return;
  }
  if (kind == 4) {
    const int32_t res = static_cast<int32_t>(LoadBE32(base + node + 4u) + 250u);
    ctx.r3.s64 = res;
    if (res <= 511) {
      return;
    }
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = node;
  sub_82953FD0(ctx, base);
}

// sub_8295ABC0 (crackdown2_recomp.109.cpp:18329, 72L, 9c/6u, leaf, i64,imp,carry)
REX_HOOK_RAW(sub_8295ABC0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8295ABC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t cur = ctx.r3.u32;
  while (cur != 0u) {
    const uint32_t rc = LoadBE32(base + cur + 16u) - 1u;
    StoreBE32(base + cur + 16u, rc);
    if (rc != 0u) {
      ctx.r3.u64 = cur;
      return;
    }
    const uint32_t next = LoadBE32(base + cur + 8u);
    if (next != 0u) {
      const uint32_t flink = LoadBE32(base + cur + 72u);
      const uint32_t blink = LoadBE32(base + cur + 76u);
      StoreBE32(base + blink, flink);
      StoreBE32(base + flink + 4u, blink);
    }
    const uint32_t owner = LoadBE32(base + cur + 12u);
    if (owner != 0u) {
      StoreBE32(base + owner + 12u, 0u);
    }
    ctx.r3.u64 = cur;
    __imp__ExFreePool(ctx, base);
    ctx.r3.u64 = next;
    cur = next;
  }
}

// sub_82A67798 (crackdown2_recomp.25.cpp:20908, 31L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82A67798) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A67798(ctx, base);
    return;
  }
  const uint32_t arg = ctx.r3.u32;
  if (arg == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82058A1Cu;
    ctx.r6.u64 = 0x82058930u;
    ctx.r7.s64 = 3575;
    sub_82A625A0(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + arg);
  ctx.r4.u64 = arg;
  sub_82B1A500(ctx, base);
}

// sub_82AFBFA0 (crackdown2_recomp.238.cpp:19759, 93L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82AFBFA0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82AFBFA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + self + 4u);
  if ((node & 1u) != 0u || node == 0u) {
    return;
  }
  do {
    const uint32_t aligned = node & 0xFFFFFFFEu;
    const uint32_t prev = LoadBE32(base + aligned + 4u) & 0xFFFFFFFEu;
    const uint32_t next = LoadBE32(base + aligned);
    const uint32_t back = LoadBE32(base + aligned + 4u);
    StoreBE32(base + prev, next);
    const uint32_t back2 = LoadBE32(base + aligned + 4u);
    const uint32_t next_aligned = LoadBE32(base + aligned) & 0xFFFFFFFEu;
    StoreBE32(base + next_aligned, back2);
    const uint32_t next_node = ((back & 1u) == 0u) ? back : 0u;
    const uint32_t sz = (LoadBE32(base + node + 12u) + 2u) << 3;
    ctx.r3.u64 = self;
    ctx.r4.u64 = node;
    ctx.r5.u64 = sz;
    sub_82A5BF10(ctx, base);
    node = next_node;
  } while (node != 0u);
}

// sub_82B2B708 (crackdown2_recomp.28.cpp:21297, 52L, 9c/6u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82B2B708) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B2B708(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.ctr.u64 = LoadBE32(base + self + 1440u);
  ctx.r3.u64 = LoadBE32(base + self + 1444u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.u32 == 0u) {
    StoreBE32(base + self + 1364u, 16u);
    ctx.r3.u64 = self + 16u;
    ctx.r4.s64 = 1;
    sub_82F21740(ctx, base);
  }
}

// sub_82C3F108 (crackdown2_recomp.230.cpp:24905, 33L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82C3F108) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C3F108(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  if (static_cast<int32_t>(LoadBE32(base + self + 28u)) != -1 &&
      LoadBE32(base + self + 20u) == arg4 &&
      LoadBE32(base + self + 24u) == arg5) {
    return;
  }
  StoreBE32(base + self + 20u, arg4);
  StoreBE32(base + self + 24u, arg5);
  ctx.r3.u64 = self + 16u;
  ctx.r4.u64 = arg4;
  ctx.r5.u64 = arg5;
  sub_82C3ED30(ctx, base);
}

// ===== Wave 23 Part 4 (45 hooks) =====

// sub_82C6DAD0 (crackdown2_recomp.230.cpp:25407, 22L, 9c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C6DAD0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C6DAD0(ctx, base);
    return;
  }
  uint32_t node = LoadBE32(base + ctx.r3.u32);
  uint64_t count = 0;
  while (node != 0u) {
    node = LoadBE32(base + node + 4u);
    ++count;
  }
  ctx.r3.u64 = count;
}

// sub_82D9B3E0 (crackdown2_recomp.184.cpp:28982, 60L, 9c/6u, dir, i64)
REX_HOOK_RAW(sub_82D9B3E0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82D9B3E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x82000A00u);
  StoreBE32(base + self + 12u, 0x82001558u);
  ctx.r3.u64 = self + 40u;
  sub_82D99920(ctx, base);
  ctx.r3.u64 = self + 20u;
  sub_82D998B8(ctx, base);
  StoreBE32(base + self + 12u, 0x820F9D24u);
  ctx.r3.u64 = self;
  sub_82D9B308(ctx, base);
}

// sub_82DB56D0 (crackdown2_recomp.226.cpp:29213, 56L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB56D0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DB56D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t next = ctx.r4.u32;
  const uint32_t old = LoadBE32(base + self);
  ctx.r3.u64 = old;
  if (old != 0u) {
    sub_82D98D70(ctx, base);
  }
  StoreBE32(base + self, next);
  if (next != 0u) {
    StoreBE32(base + next + 4u, LoadBE32(base + next + 4u) + 1u);
  }
}

// sub_82E1A6C0 (crackdown2_recomp.132.cpp:28746, 93L, 9c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82E1A6C0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E1A6C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_obj = ctx.r4.u32;
  const uint32_t cap = LoadBE32(base + self + 48u);
  const uint32_t cur_pos = LoadBE32(base + self + 44u);
  StoreBE8(base + self + 21u, 0);
  if (static_cast<int32_t>(cap - cur_pos) < 1) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    sub_82E19860(ctx, base);
  }
  const uint32_t pos = LoadBE32(base + self + 44u);
  const uint32_t buf = LoadBE32(base + self + 60u);
  const uint32_t ch = LoadBE8(base + buf + pos);
  StoreBE32(base + self + 44u, pos + 1u);
  ctx.r3.u64 = out_obj;
  ctx.r5.u64 = ch;
  if (static_cast<int32_t>(ch) <= 0) {
    sub_82D9E440(ctx, base);
    ctx.r3.s64 = 0;
  } else {
    StoreBE32(base + frame.sp + 84u, self);
    StoreBE32(base + frame.sp + 80u, 0x820C8298u);
    ctx.r4.u64 = frame.sp + 80u;
    sub_82D9DCD0(ctx, base);
    ctx.r3.s64 = 1;
  }
}

// sub_8222B750 (crackdown2_recomp.104.cpp:325, 110L, 9c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_8222B750) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8222B750(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t out = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint8_t tag = LoadBE8(base + arg);
  if (tag == 7u) {
    ctx.r3.u64 = arg;
    ctx.r4.u64 = out;
    sub_8221E8E0(ctx, base);
  } else if (tag == 5u) {
    ctx.r3.u64 = frame.sp + 96u;
    ctx.r4.u64 = arg;
    ctx.r5.u64 = out;
    ctx.r6.s64 = -1;
    ctx.r7.s64 = 0;
    sub_82319330(ctx, base);
    ctx.r3.u64 = out;
    ctx.r4.u64 = frame.sp + 96u;
    ctx.r5.s64 = 0;
    sub_82DC2308(ctx, base);
    const uint64_t res = ctx.r3.u64;
    const uint32_t ref = LoadBE32(base + frame.sp + 96u);
    StoreBE32(base + ref + 8u, LoadBE32(base + ref + 8u) - 1u);
    if (LoadBE32(base + ref + 8u) == 0u) {
      ctx.r3.u64 = ref;
      sub_82229A88(ctx, base);
    }
    ctx.r3.u64 = res;
  } else {
    ctx.r3.u64 = out;
    ctx.r4.u64 = 0x820C4D80u;
    sub_82DC6170(ctx, base);
    ctx.r3.s64 = 0;
  }
}

// sub_823DDF78 (crackdown2_recomp.133.cpp:4500, 47L, 9c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_823DDF78) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_823DDF78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t child = LoadBE32(base + self + 52u);
  ctx.r3.u64 = child;
  if (child != 0u) {
    sub_82347C38(ctx, base);
  }
  const uint8_t flags = LoadBE8(base + self + 72u);
  StoreBE8(base + self + 443u, 1);
  StoreBE8(base + self + 72u, static_cast<uint8_t>(flags & 0xFEu));
}

// sub_824F7B28 (crackdown2_recomp.114.cpp:6121, 47L, 9c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_824F7B28) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824F7B28(ctx, base);
    return;
  }
  const uint32_t sub = ctx.r3.u32 + 5424u + 1456u;
  const uint32_t ptr1 = LoadBE32(base + sub + 12u);
  uint32_t out = 0u;
  if (ptr1 != 0u && (ptr1 - 28u) != 0u) {
    const uint32_t ptr2 = LoadBE32(base + sub + 12u);
    const uint32_t adj = (ptr2 != 0u) ? (ptr2 - 28u) : 0u;
    out = (LoadBE32(base + adj + 2016u) == 3u) ? 1u : 0u;
  }
  ctx.r3.u64 = out;
}

// sub_82638230 (crackdown2_recomp.37.cpp:9652, 52L, 9c/5u, dir, i64)
REX_HOOK_RAW(sub_82638230) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82638230(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE8(base + self + 2576u);
  sub_82638288(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  sub_826383C0(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  sub_82638640(ctx, base);
}

// sub_82753BA8 (crackdown2_recomp.134.cpp:13170, 137L, 9c/5u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82753BA8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82753BA8(ctx, base);
    return;
  }
  const uint32_t r3_u = ctx.r3.u32;
  const uint32_t r4_u = ctx.r4.u32;
  const uint32_t entry = r4_u + r3_u;
  const uint8_t b14 = LoadBE8(base + entry + 14u);
  const uint8_t b8 = LoadBE8(base + entry + 8u);
  const uint32_t tbl = LoadBE32(base + 0x83800FBCu);
  const uint32_t idx_hi = (5u * (r4_u + 52u) + b14) << 2;
  const uint32_t idx_lo = (5u * (r4_u + 58u) + b14) << 2;
  const uint32_t val_hi = LoadBE32(base + idx_hi + tbl);
  const uint32_t val_lo = LoadBE32(base + idx_lo + tbl);
  const double f13 = static_cast<double>(
      static_cast<float>(static_cast<double>(static_cast<int64_t>(val_hi))));
  const double f0 = static_cast<double>(
      static_cast<float>(static_cast<double>(static_cast<int64_t>(val_lo))));
  const int32_t b8_s = static_cast<int8_t>(b8);
  uint8_t sel = b8;
  if (b8_s > 5) {
    sel = 5u;
  } else if (b8_s < 1) {
    sel = 1u;
  }
  if (LoadBE8(base + r3_u + 92u) != 0u) {
    sel = b14;
  }
  if (static_cast<int8_t>(sel) < 5) {
    ctx.r3.s64 = 0;
    return;
  }
  const double f12 = static_cast<double>(
      LoadBEF32(base + ((r4_u + 5u) << 2) + r3_u));
  if (f12 < f0) {
    ctx.r3.s64 = 0;
    return;
  }
  const double f0b = static_cast<double>(
      LoadBEF32(base + ((r4_u + 11u) << 2) + r3_u));
  ctx.r3.s64 = (!(f0b < f13)) ? 1 : 0;
}

// sub_828D23E0 (crackdown2_recomp.196.cpp:16869, 59L, 9c/5u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_828D23E0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_828D23E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint8_t flag = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  const uint32_t obj = LoadBE32(base + self + 264u);
  ctx.r3.u64 = obj;
  if (obj != 0u) {
    if (flag != 0u) {
      const uint32_t vtbl = LoadBE32(base + obj);
      ctx.ctr.u64 = LoadBE32(base + vtbl + 136u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    StoreBE8(base + self + 272u, 1);
    sub_82954E48(ctx, base);
    StoreBE32(base + self + 268u, ctx.r3.u32);
  }
}

// sub_8291C0D8 (crackdown2_recomp.37.cpp:17245, 83L, 9c/5u, leaf, fp,i64)
REX_HOOK_RAW(sub_8291C0D8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8291C0D8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t rgba = ctx.r4.u32;
  const uint32_t a = (rgba >> 24) & 0xFFu;
  const uint32_t r = (rgba >> 16) & 0xFFu;
  const uint32_t g = (rgba >> 8) & 0xFFu;
  const uint32_t b = rgba & 0xFFu;
  const double scale = static_cast<double>(LoadBEF32(base + 0x820E62C0u));
  const double fb = static_cast<double>(static_cast<float>(static_cast<double>(b)));
  const double fg = static_cast<double>(static_cast<float>(static_cast<double>(g)));
  const double fr = static_cast<double>(static_cast<float>(static_cast<double>(r)));
  const double fa = static_cast<double>(static_cast<float>(static_cast<double>(a)));
  StoreBEF32(base + self + 10472u, static_cast<float>(fb * scale));
  StoreBEF32(base + self + 10468u, static_cast<float>(fg * scale));
  StoreBEF32(base + self + 10464u, static_cast<float>(fr * scale));
  StoreBEF32(base + self + 10476u, static_cast<float>(fa * scale));
  StoreBE64(base + self + 16u, LoadBE64(base + self + 16u) | 0x1E00000000ULL);
}

// sub_8294B860 (crackdown2_recomp.14.cpp:19638, 57L, 9c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_8294B860) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8294B860(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t shift = LoadBE8(base + self + 7u);
  const uint32_t mask = PpcSlw(1u, shift) - 1u;
  const uint32_t hash = LoadBE32(base + key + 8u);
  const uint32_t idx = mask & hash;
  const uint32_t table = LoadBE32(base + self + 16u);
  uint32_t node = ((idx + (idx << 2)) << 2) + table;
  for (;;) {
    if (static_cast<int32_t>(LoadBE32(base + node)) == 4 &&
        LoadBE32(base + node + 4u) == key) {
      ctx.r3.u64 = node + 8u;
      return;
    }
    node = LoadBE32(base + node + 16u);
    if (node == 0u) {
      ctx.r3.u64 = 0x82021250u;
      return;
    }
  }
}

// sub_82B6F488 (crackdown2_recomp.138.cpp:18932, 16L, 9c/5u, leaf, i64)
REX_HOOK_RAW(sub_82B6F488) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B6F488(ctx, base);
    return;
  }
  const uint32_t diff = (ctx.r3.u32 + 12u) - LoadBE32(base + ctx.r3.u32 + 8u);
  const uint32_t lz = (diff == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(diff)));
  ctx.r3.u64 = (lz >> 5) & 1u;
}

// sub_82CBAB00 (crackdown2_recomp.110.cpp:27358, 74L, 9c/5u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82CBAB00) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82CBAB00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t alloc = ctx.r4.u32;
  uint32_t count = ctx.r5.u32;
  if (count < 4u) {
    count = 4u;
  }
  StoreBE32(base + self, count);
  const uint32_t vtbl = LoadBE32(base + alloc);
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = count << 2;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t buf = ctx.r3.u32;
  StoreBE32(base + self + 4u, buf);
  if (buf == 0u) {
    ctx.r3.s64 = 52;
    return;
  }
  StoreBE32(base + self + 8u, 0u);
  ctx.r3.s64 = 1;
}

// sub_82DF7560 (crackdown2_recomp.90.cpp:27990, 48L, 9c/5u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82DF7560) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DF7560(ctx, base);
    return;
  }
  const uint16_t h6 = LoadBE16(base + ctx.r3.u32 + 6u);
  const uint16_t h4 = LoadBE16(base + ctx.r3.u32 + 4u);
  const uint64_t val = static_cast<uint64_t>(h4 & 0x0FFFu);
  const double d = static_cast<double>(
      static_cast<float>(static_cast<double>(static_cast<int64_t>(val))));
  if ((h6 & 0x10u) == 0u) {
    ctx.f1.f64 = d;
    return;
  }
  const double scale = static_cast<double>(LoadBEF32(base + 0x820242D4u));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(d * scale));
}

// sub_82E06860 (crackdown2_recomp.43.cpp:30308, 53L, 9c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E06860) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E06860(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint64_t r4_u64 = ctx.r4.u64;
  const int32_t x = ctx.r4.s32;
  const uint32_t base_val_u = LoadBE32(base + self);
  const int32_t base_val = static_cast<int32_t>(base_val_u);
  bool in_range = false;
  if (x >= base_val) {
    const uint32_t len_u = LoadBE32(base + self + 4u);
    const int32_t hi = static_cast<int32_t>(len_u + base_val_u - 1u);
    in_range = (x <= hi);
  }
  if (in_range) {
    ctx.r3.s64 = 0;
    return;
  }
  if (x < base_val) {
    ctx.r3.u64 = static_cast<uint64_t>(base_val_u) - r4_u64;
    return;
  }
  const uint32_t len_u = LoadBE32(base + self + 4u);
  ctx.r3.u64 = (static_cast<uint64_t>(len_u) - r4_u64) +
               static_cast<uint64_t>(base_val_u);
}

// sub_82434268 (crackdown2_recomp.121.cpp:5172, 65L, 9c/4u, dir, i64)
REX_HOOK_RAW(sub_82434268) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82434268(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + self, 0x820FEC88u);
  StoreBE32(base + self + 4u, LoadBE32(base + src + 4u));
  StoreBE32(base + self, 0x820FECE0u);
  ctx.r3.u64 = self + 8u;
  ctx.r4.u64 = src + 8u;
  sub_82845D68(ctx, base);
  ctx.r3.u64 = self + 24u;
  ctx.r4.u64 = src + 24u;
  sub_82845D68(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82488900 (crackdown2_recomp.136.cpp:6287, 57L, 9c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82488900) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82488900(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + self);
  if (ptr != 0u) {
    const uint32_t val = LoadBE32(base + ptr + 8u);
    if (static_cast<int32_t>(val) != 0) {
      ctx.r3.u64 = frame.sp + 80u;
      ctx.r4.u64 = val;
      sub_823AD398(ctx, base);
    }
    ctx.r3.u64 = LoadBE32(base + self);
    sub_82BD2300(ctx, base);
    StoreBE32(base + self, 0u);
  }
}

// sub_824E63A8 (crackdown2_recomp.70.cpp:6700, 57L, 9c/4u, dir+ind, bctrl,i64)
REX_HOOK_RAW(sub_824E63A8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824E63A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  const uint32_t obj = LoadBE32(base + self + 20u);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1288u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = arg4;
  sub_82295CF0(ctx, base);
  const uint32_t arr = LoadBE32(base + self + 8u);
  ctx.r3.u64 = static_cast<uint64_t>(ctx.r3.u32 << 6) + arr;
}

// sub_8267B540 (crackdown2_recomp.222.cpp:11237, 54L, 9c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_8267B540) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8267B540(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t sb = (LoadBE32(base + b + 24u) < 8u) ? (b + 4u)
                                                      : LoadBE32(base + b + 4u);
  const uint32_t sa = (LoadBE32(base + a + 24u) < 8u) ? (a + 4u)
                                                      : LoadBE32(base + a + 4u);
  ctx.r3.u64 = sa;
  ctx.r4.u64 = sb;
  sub_82F24110(ctx, base);
  ctx.r3.u64 = (ctx.r3.u32 >> 31) & 1u;
}

// sub_82800378 (crackdown2_recomp.224.cpp:14860, 67L, 9c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82800378) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82800378(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x + 8u);
  StoreBE32(base + x + 8u, LoadBE32(base + y));
  const uint32_t yl = LoadBE32(base + y);
  if (LoadBE8(base + yl + 45u) == 0u) {
    StoreBE32(base + yl + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 4u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t xp = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + xp)) {
      StoreBE32(base + xp, y);
    } else {
      StoreBE32(base + xp + 8u, y);
    }
  }
  StoreBE32(base + y, x);
  StoreBE32(base + x + 4u, y);
}

// sub_828003F0 (crackdown2_recomp.32.cpp:16343, 67L, 9c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_828003F0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_828003F0(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = LoadBE32(base + x);
  StoreBE32(base + x, LoadBE32(base + y + 8u));
  const uint32_t yr = LoadBE32(base + y + 8u);
  if (LoadBE8(base + yr + 45u) == 0u) {
    StoreBE32(base + yr + 4u, x);
  }
  StoreBE32(base + y + 4u, LoadBE32(base + x + 4u));
  const uint32_t head = LoadBE32(base + tree + 4u);
  if (x == LoadBE32(base + head + 4u)) {
    StoreBE32(base + head + 4u, y);
  } else {
    const uint32_t xp = LoadBE32(base + x + 4u);
    if (x == LoadBE32(base + xp + 8u)) {
      StoreBE32(base + xp + 8u, y);
    } else {
      StoreBE32(base + xp, y);
    }
  }
  StoreBE32(base + y + 8u, x);
  StoreBE32(base + x + 4u, y);
}

// sub_82956458 (crackdown2_recomp.116.cpp:16833, 8L, 9c/4u, leaf, i64,imp)
REX_HOOK_RAW(sub_82956458) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82956458(ctx, base);
    return;
  }
  ctx.r5.s64 = 0;
  __imp__XamShowGamerCardUIForXUID(ctx, base);
}

// sub_8298F408 (crackdown2_recomp.78.cpp:17703, 118L, 9c/4u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_8298F408) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8298F408(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t r3_in = ctx.r3.u64;
  const uint64_t r4_in = ctx.r4.u64;
  const uint32_t out_ptr = ctx.r5.u32;
  const uint32_t p8 = LoadBE32(base + ctx.r3.u32 + 8u);
  const uint32_t arr = LoadBE32(base + p8 + 20u);
  const uint32_t entry = LoadBE32(base + arr + (ctx.r4.u32 << 2));
  if ((LoadBE32(base + entry) & 0x80u) != 0u) {
    ctx.f1.f64 = LoadBEF64(base + entry + 32u);
    sub_82F1BC20(ctx, base);
    if (ctx.r3.s32 == 0) {
      ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
      return;
    }
    if (out_ptr != 0u) {
      StoreBEF64(base + out_ptr, LoadBEF64(base + entry + 32u));
    }
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = r3_in;
  ctx.r4.u64 = r4_in;
  ctx.r5.u64 = frame.sp + 80u;
  sub_8298DA38(ctx, base);
  if (ctx.r3.s32 < 0) {
    return;
  }
  const double v1 = LoadBEF64(base + frame.sp + 88u);
  const double v0 = LoadBEF64(base + frame.sp + 80u);
  if (!(v0 == v1)) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  ctx.f1.f64 = v0;
  sub_82F1BC20(ctx, base);
  if (ctx.r3.s32 == 0) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  if (out_ptr != 0u) {
    StoreBEF64(base + out_ptr, v0);
  }
  ctx.r3.s64 = 0;
}

// sub_82AC0BF8 (crackdown2_recomp.28.cpp:20552, 166L, 9c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82AC0BF8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82AC0BF8(ctx, base);
    return;
  }
  const uint32_t r3_in = ctx.r3.u32;
  const uint32_t r4_in = ctx.r4.u32;
  const uint32_t w8 = LoadBE32(base + r4_in + 8u);
  const int32_t code = static_cast<int32_t>((w8 >> 7) & 0x7Fu);
  enum class Action { kC40, kC74, kCb0, kTail4800 };
  Action action = Action::kCb0;
  if (code > 109) {
    if (code == 110) {
      action = Action::kC40;
    } else if (code == 113 || code == 124) {
      action = Action::kTail4800;
    }
  } else if (code >= 108) {
    action = Action::kC74;
  } else if (code < 21) {
    action = Action::kCb0;
  } else if (code <= 24) {
    action = Action::kC74;
  } else if (code <= 62) {
    action = Action::kCb0;
  } else if (code <= 66) {
    action = Action::kC74;
  } else if (code <= 95) {
    action = Action::kCb0;
  } else if (code <= 97) {
    action = Action::kC40;
  }

  if (action == Action::kTail4800) {
    ctx.r3.u64 = r3_in;
    ctx.r4.s64 = 4800;
    sub_82A5BF70(ctx, base);
    return;
  }
  if (action == Action::kC74) {
    if ((w8 & 0x1Eu) > 2u) {
      ctx.r3.u64 = r3_in;
      ctx.r4.s64 = 4800;
      sub_82A5BF70(ctx, base);
      return;
    }
    const uint32_t w16 = LoadBE32(base + r4_in + 16u);
    StoreBE32(base + r4_in + 16u, (w16 & 0xFFF8FFFFu) | 0x00010000u);
  } else if (action == Action::kC40) {
    const uint32_t w16 = LoadBE32(base + r4_in + 16u);
    StoreBE32(base + r4_in + 16u, (w16 & 0xFFF8FFFFu) | 0x00040000u);
  } else if (code >= 32 && code <= 82) {
    const uint32_t w16 = LoadBE32(base + r4_in + 16u);
    StoreBE32(base + r4_in + 16u, (w16 & 0xFFF8FFFFu) | 0x00040000u);
  } else {
    const uint32_t nibble = (w8 >> 1) & 0xFu;
    uint32_t bits = 0u;
    if (nibble != 0u) {
      bits = 32u - (nibble == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(nibble)));
    }
    const uint32_t w16 = LoadBE32(base + r4_in + 16u);
    StoreBE32(base + r4_in + 16u, (w16 & 0xFFF8FFFFu) | ((bits << 16) & 0x70000u));
  }

  const uint32_t low3 = LoadBE16(base + r4_in + 16u) & 0x7u;
  const uint32_t next_cnt = LoadBE32(base + r3_in + 116u) + 1u;
  const uint32_t total = low3 + next_cnt;
  if (total > 65535u) {
    ctx.r3.u64 = r3_in;
    ctx.r4.s64 = 3528;
    sub_82A5BF70(ctx, base);
    return;
  }
  StoreBE32(base + r3_in + 116u, total - 1u);
  StoreBE32(base + r4_in + 8u, LoadBE32(base + r4_in + 8u) | 0x00800000u);
  StoreBE16(base + r4_in + 18u, static_cast<uint16_t>(next_cnt));
}

// sub_82DF9B10 (crackdown2_recomp.67.cpp:28994, 84L, 9c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82DF9B10) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DF9B10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p108 = LoadBE32(base + self + 108u);
  ctx.r3.u64 = p108;
  if (p108 != 0u) {
    sub_82D98DC8(ctx, base);
  }
  const uint32_t p76 = LoadBE32(base + self + 76u);
  ctx.r3.u64 = p76;
  if (p76 != 0u) {
    sub_82D98DC8(ctx, base);
  }
  const uint32_t p28 = LoadBE32(base + self + 28u);
  ctx.r3.u64 = p28;
  if (p28 != 0u) {
    sub_82D98D70(ctx, base);
  }
  const uint32_t p4 = LoadBE32(base + self + 4u);
  if (p4 != 0u) {
    const uint32_t rc = LoadBE32(base + p4) - 1u;
    StoreBE32(base + p4, rc);
    if (rc == 0u) {
      ctx.r3.u64 = p4;
      sub_82DA6620(ctx, base);
      ctx.r3.u64 = p4;
      sub_82D988C0(ctx, base);
    }
  }
}

// sub_82F1CB40 (crackdown2_recomp.105.cpp:31972, 8L, 9c/4u, dir, i64)
REX_HOOK_RAW(sub_82F1CB40) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82F1CB40(ctx, base);
    return;
  }
  ctx.r4.s64 = 4;
  sub_82325168(ctx, base);
}

// sub_82271BC0 (crackdown2_recomp.86.cpp:996, 58L, 9c/3u, ind, bctrl,i64)
REX_HOOK_RAW(sub_82271BC0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82271BC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t r6_in = ctx.r6.u64;
  const uint32_t out = self + 4u;
  const uint32_t obj = LoadBE32(base + self);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = r6_in;
  ctx.r5.u64 = self + 32u;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 40u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t res = ctx.r3.u32;
  StoreBE32(base + out + 4u, static_cast<uint32_t>(r6_in));
  StoreBE32(base + out, res);
  ctx.r3.u64 = out;
}

// sub_824845B0 (crackdown2_recomp.243.cpp:5701, 72L, 9c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_824845B0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824845B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  sub_8245A9B8(ctx, base);
  const uint32_t off = (idx + (idx << 1)) << 2;
  const uint32_t head = LoadBE32(base + off + self + 620u);
  uint32_t cur = LoadBE32(base + head);
  while (cur != head) {
    const uint32_t item = LoadBE32(base + cur + 8u);
    ctx.r3.u64 = item;
    if (LoadBE8(base + item + 61u) != 0u) {
      sub_823DE2D8(ctx, base);
    }
    cur = LoadBE32(base + cur);
  }
}

// sub_82734400 (crackdown2_recomp.136.cpp:13153, 84L, 9c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82734400) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82734400(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3B32Cu);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3B328u);
    return;
  }
  StoreBE32(base + 0x83A3B32Cu, guard | 1u);
  ctx.r3.s64 = 16;
  sub_8264DDA0(ctx, base);
  const uint32_t ptr = ctx.r3.u32;
  if (ptr != 0u) {
    StoreBE32(base + ptr + 4u, 0u);
    StoreBE32(base + ptr + 8u, 0u);
    StoreBE32(base + 0x83A3B328u, ptr);
    StoreBE32(base + ptr + 12u, 0u);
    ctx.r3.u64 = ptr;
    return;
  }
  StoreBE32(base + 0x83A3B328u, 0u);
  ctx.r3.s64 = 0;
}

// sub_829ED7D8 (crackdown2_recomp.47.cpp:20927, 157L, 9c/3u, dir, i64)
REX_HOOK_RAW(sub_829ED7D8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_829ED7D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t obj = ctx.r4.u32;
  static constexpr uint32_t kOffsets[] = {
      8u, 12u, 16u, 20u, 24u, 28u, 32u,
      48u, 52u, 56u, 60u, 64u, 68u,
      76u, 80u, 84u, 88u};
  for (uint32_t off : kOffsets) {
    ctx.r3.u64 = LoadBE32(base + obj + off);
    ctx.r4.s64 = 612433920;
    sub_8264DEF8(ctx, base);
  }
  ctx.r3.u64 = obj;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 100;
  sub_82F21F60(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82B82AD8 (crackdown2_recomp.0.cpp:19535, 90L, 9c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B82AD8) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B82AD8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  if (idx > 3u) {
    ctx.r3.s64 = -1;
    return;
  }
  const uint32_t w0 = LoadBE32(base + self);
  if ((w0 & 0x400000u) != 0u) {
    ctx.r3.u64 = (LoadBE32(base + self + 4u) >> (idx * 4u)) & 0x7u;
  } else {
    ctx.r3.u64 = idx;
  }
}

// sub_82DF7908 (crackdown2_recomp.85.cpp:28911, 60L, 9c/3u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82DF7908) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82DF7908(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + self);
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t idx = LoadBE32(base + self + 8u);
  const uint32_t count = LoadBE32(base + obj + 4u);
  if (idx >= count || static_cast<int32_t>(idx) < 0) {
    ctx.r3.s64 = 0;
    return;
  }
  if (LoadBE8(base + self + 16u) != 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + self + 12u));
  ctx.r3.u64 = obj;
  ctx.r4.u64 = idx;
  sub_82E10E78(ctx, base);
}

// sub_82F24E30 (crackdown2_recomp.244.cpp:31421, 186L, 9c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82F24E30) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82F24E30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t str = ctx.r3.u32;
  const uint32_t delim = ctx.r4.u32;
  const uint32_t context = ctx.r5.u32;
  bool invalid = (context == 0u || delim == 0u);
  if (!invalid && str == 0u) {
    str = LoadBE32(base + context);
    invalid = (str == 0u);
  }
  if (invalid) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.s64 = 0;
    return;
  }
  uint16_t ch = LoadBE16(base + str);
  while (ch != 0u) {
    uint32_t d = delim;
    uint16_t dc = LoadBE16(base + d);
    while (dc != 0u && dc != ch) {
      d += 2u;
      dc = LoadBE16(base + d);
    }
    if (LoadBE16(base + d) == 0u) {
      break;
    }
    str += 2u;
    ch = LoadBE16(base + str);
  }
  const uint32_t token = str;
  ch = LoadBE16(base + str);
  while (ch != 0u) {
    uint32_t d = delim;
    uint16_t dc = LoadBE16(base + d);
    while (dc != 0u && dc != ch) {
      d += 2u;
      dc = LoadBE16(base + d);
    }
    if (LoadBE16(base + d) != 0u) {
      StoreBE16(base + str, 0u);
      str += 2u;
      break;
    }
    str += 2u;
    ch = LoadBE16(base + str);
  }
  StoreBE32(base + context, str);
  ctx.r3.u64 = (str != token) ? token : 0u;
}

// sub_8221D480 (crackdown2_recomp.152.cpp:382, 28L, 9c/2u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_8221D480) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_8221D480(ctx, base);
    return;
  }
  const uint32_t ptr = LoadBE32(base + ctx.r3.u32 + 4u);
  if (ptr == 0u) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x830BD4C8u));
  } else {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + ptr));
  }
}

// sub_82450A48 (crackdown2_recomp.79.cpp:5905, 58L, 9c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82450A48) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82450A48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t r31 = ctx.r3.u32;
  const uint64_t r30 = ctx.r4.u64;
  ctx.r3.s64 = 16;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE32(base + obj + 4u, r31);
  StoreBE64(base + obj + 8u, r30);
  StoreBE32(base + obj, 0x82102320u);
  ctx.r3.u64 = obj;
}

// sub_824A4620 (crackdown2_recomp.219.cpp:6153, 68L, 9c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_824A4620) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_824A4620(ctx, base);
    return;
  }
  const uint32_t r10 = LoadBE32(base + ctx.r3.u32);
  uint32_t r9 = LoadBE32(base + ctx.r3.u32 + 4u);
  const uint32_t a1 = (r10 != 0u) ? LoadBE32(base + r10) : 0u;
  if (LoadBE32(base + a1 + 20u) <= r9) {
    const uint32_t a2 = (r10 != 0u) ? LoadBE32(base + r10) : 0u;
    r9 -= LoadBE32(base + a2 + 20u);
  }
  const uint32_t a3 = (r10 != 0u) ? LoadBE32(base + r10) : 0u;
  const uint32_t arr = LoadBE32(base + a3 + 16u);
  ctx.r3.u64 = LoadBE32(base + arr + (r9 << 2));
}

// sub_82AC7ED0 (crackdown2_recomp.78.cpp:20328, 17L, 9c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82AC7ED0) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82AC7ED0(ctx, base);
    return;
  }
  if (ctx.r3.s32 == 0 || ctx.r4.s32 == 0) {
    ctx.r3.s64 = 0;
  }
}

// sub_82B2E710 (crackdown2_recomp.156.cpp:20927, 51L, 9c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82B2E710) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82B2E710(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (self == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205BD38u;
    ctx.r6.u64 = 0x8205D958u;
    ctx.r7.s64 = 574;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + self + 52u);
}

// sub_82E09E80 (crackdown2_recomp.158.cpp:30219, 68L, 9c/2u, dir, i64)
REX_HOOK_RAW(sub_82E09E80) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82E09E80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 880);
  const uint64_t r3_in = ctx.r3.u64;
  const uint64_t r31 = ctx.r4.u64;
  const uint64_t r30 = ctx.r5.u64;
  const uint32_t buf = frame.sp + 80u;
  ctx.r3.u64 = buf;
  ctx.r4.u64 = r3_in;
  sub_82DE9DE8(ctx, base);
  ctx.r3.u64 = buf;
  ctx.r4.u64 = r31;
  sub_82DE9F08(ctx, base);
  ctx.r3.u64 = buf;
  ctx.r4.u64 = r30;
  sub_82E09398(ctx, base);
  ctx.r3.u64 = buf;
  sub_82DE8EB8(ctx, base);
  const uint32_t res = LoadBE32(base + frame.sp + 92u);
  ctx.r3.u64 = buf;
  sub_82DE99B0(ctx, base);
  ctx.r3.u64 = res;
}

// sub_82890638 (crackdown2_recomp.66.cpp:16106, 91L, 9c/1u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82890638) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82890638(ctx, base);
    return;
  }
  const uint32_t off = ctx.r3.u32 << 4;
  const uint32_t color = ctx.r4.u32;
  uint32_t cur = LoadBE32(base + off + (0x83A023C8u + 4u));
  const uint32_t end = LoadBE32(base + off + (0x83A023C8u + 8u));
  if (cur == end) {
    return;
  }
  const double scale = static_cast<double>(LoadBEF32(base + 0x820E62C0u));
  const uint32_t r = (color >> 16) & 0xFFu;
  const uint32_t g = (color >> 8) & 0xFFu;
  const uint32_t b = color & 0xFFu;
  const float fr = static_cast<float>(
      static_cast<double>(static_cast<float>(static_cast<double>(r))) * scale);
  const float fg = static_cast<float>(
      static_cast<double>(static_cast<float>(static_cast<double>(g))) * scale);
  const float fb = static_cast<float>(
      static_cast<double>(static_cast<float>(static_cast<double>(b))) * scale);
  do {
    const uint32_t obj = LoadBE32(base + cur);
    if (obj != 0u) {
      StoreBEF32(base + obj + 284u, fr);
      StoreBEF32(base + obj + 292u, fb);
      StoreBEF32(base + obj + 288u, fg);
    }
    cur += 4u;
  } while (cur != end);
}

// sub_828E5030 (crackdown2_recomp.6.cpp:16164, 77L, 9c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_828E5030) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_828E5030(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint64_t r4_in = ctx.r4.u64;
  const uint32_t s_ptr = (LoadBE32(base + self + 24u) < 8u)
                             ? (self + 4u)
                             : LoadBE32(base + self + 4u);
  ctx.r3.u64 = frame.sp + 112u;
  ctx.r4.u64 = 0x82167E54u;
  ctx.r5.u64 = s_ptr;
  ctx.r6.u64 = r4_in;
  sub_8264ED78(ctx, base);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = self;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  if (LoadBE32(base + frame.sp + 136u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 116u);
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82934808 (crackdown2_recomp.217.cpp:17904, 65L, 9c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82934808) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82934808(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x82157484u;
  sub_82936708(ctx, base);
  ctx.r3.u64 = self;
  sub_82936440(ctx, base);
  if ((LoadBE32(base + self + 8u) & 0x20u) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0x8216E7C0u;
    sub_82936708(ctx, base);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8216E324u;
  sub_82936708(ctx, base);
}

// sub_82A77C50 (crackdown2_recomp.194.cpp:20137, 95L, 9c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82A77C50) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82A77C50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t r3_in = ctx.r3.u64;
  const uint64_t r4_in = ctx.r4.u64;
  const uint32_t r31 = ctx.r4.u32 + 24u;
  uint32_t node = LoadBE32(base + ctx.r4.u32 + 28u);
  if ((node & 1u) != 0u || node == 0u ||
      (LoadBE32(base + node + 8u) & 0x3F80u) != 16128u) {
    ctx.r3.u64 = r3_in;
    ctx.r4.u64 = r4_in;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 126;
    ctx.r7.s64 = 0;
    ctx.r8.s64 = 0;
    sub_82B334D8(ctx, base);
    node = ctx.r3.u32;
    const uint32_t r11_a = r31 + 4u;
    const uint32_t r9_a = node & 0xFFFFFFFEu;
    const uint32_t old_next = LoadBE32(base + r31 + 4u);
    const uint32_t sentinel = r11_a | 1u;
    const uint32_t link = r9_a + 36u;
    StoreBE32(base + link + 4u, old_next);
    const uint32_t old_next2 = LoadBE32(base + r31 + 4u);
    StoreBE32(base + (old_next2 & 0xFFFFFFFEu) + 36u, link + 4u);
    StoreBE32(base + link, sentinel);
    StoreBE32(base + r31 + 4u, link - 36u);
  }
  StoreBE32(base + node + 20u, LoadBE32(base + node + 20u) | 0x10000u);
  ctx.r3.u64 = node;
}

// sub_82C8D468 (crackdown2_recomp.15.cpp:25867, 83L, 9c/1u, leaf, fp,i64)
REX_HOOK_RAW(sub_82C8D468) {
  if (!Wave23NativeHooksEnabled() || !base) {
    __imp__sub_82C8D468(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const double x = ctx.f1.f64;
  StoreBEF64(base + self + 16u, LoadBEF64(base + self + 16u) + x);
  StoreBEF64(base + self + 24u, LoadBEF64(base + self + 24u) + (x * x));
  StoreBE32(base + self + 32u, LoadBE32(base + self + 32u) + 1u);
  if (x < LoadBEF64(base + self)) {
    StoreBEF64(base + self, x);
  }
  if (x > LoadBEF64(base + self + 8u)) {
    StoreBEF64(base + self + 8u, x);
  }
}
