// Wave 16 native C++ replacements for Crackdown 2 recompiled functions.
// Selected from unhooked functions across crackdown2_recomp.*.cpp (callers 50..36,
// <=200L, non-varargs, excluding heavy VMX/Altivec: sub_8256AC30, sub_82655E10,
// sub_82BE28B8, sub_823D0080).
// Every hook is guarded by Wave16NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE16 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave16NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE16");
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

inline uint32_t PpcSrw(uint32_t x, uint32_t sh) {
  return (sh & 0x20u) ? 0u : (x >> (sh & 0x1Fu));
}

inline uint32_t PpcFctidzLow32(double d) {
  const int64_t iv = std::isnan(d)
                         ? static_cast<int64_t>(0x8000000000000000ULL)
                         : (d >= 0x1p63)
                               ? LLONG_MAX
                               : simde_mm_cvttsd_si64(simde_mm_load_sd(&d));
  return static_cast<uint32_t>(static_cast<uint64_t>(iv));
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

// ===== Part 1 (w16_p1.txt: 37 functions, callers 50..44) =====

// sub_825FEF68 (crackdown2_recomp.177.cpp:9304, 148L, 50 callers)
REX_HOOK_RAW(sub_825FEF68) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_825FEF68(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg_b = ctx.r4.u32;
  const uint32_t rec = ctx.r5.u32;
  const int32_t slot_idx = ctx.r6.s32;
  ScopedFrame frame(ctx, base, 128u);
  sub_825FF860(ctx, base);
  const uint32_t created = ctx.r3.u32;
  const uint32_t idx0 = LoadBE8(base + self + 901u);
  StoreBE32(base + static_cast<uint32_t>(self + ((idx0 + 61u) << 2)), created);
  const uint32_t idx1 = LoadBE8(base + self + 901u);
  const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(self + ((idx1 + 61u) << 2)));
  const uint32_t frame_id = LoadBE32(base + self + 4u);
  if (rec != 0u) {
    ctx.fpscr.DisableFlushMode();
    StoreBEF32(base + elem + 12u, LoadBEF32(base + rec + 4u));
    StoreBE32(base + elem + 16u, LoadBE32(base + rec + 8u));
  }
  StoreBE32(base + elem + 32u, frame_id);
  StoreBE8(base + elem + 28u, static_cast<uint8_t>(arg_b));
  ctx.fpscr.DisableFlushMode();
  const double v0 = static_cast<double>(LoadBEF32(base + rec));
  const double thr = static_cast<double>(LoadBEF32(base + 0x831385ACu));
  const float out_f = (v0 > thr)
                          ? static_cast<float>(static_cast<double>(LoadBEF32(base + 0x831385B0u)) / v0)
                          : static_cast<float>(thr);
  StoreBEF32(base + elem + 8u, out_f);
  const uint32_t list_base = LoadBE32(base + self + 228u);
  if (slot_idx >= 0 && slot_idx < 9) {
    const uint32_t cnt_addr = static_cast<uint32_t>(list_base + static_cast<uint32_t>(slot_idx) + 916u);
    const uint32_t idx2 = LoadBE8(base + self + 901u);
    const uint32_t cur_cnt = LoadBE8(base + cnt_addr);
    const uint32_t entry_off = static_cast<uint32_t>(static_cast<uint32_t>(slot_idx) * 24u + cur_cnt + 13u) << 2;
    const uint32_t copied = LoadBE32(base + static_cast<uint32_t>(self + ((idx2 + 61u) << 2)));
    StoreBE32(base + static_cast<uint32_t>(list_base + entry_off), copied);
    StoreBE8(base + cnt_addr, static_cast<uint8_t>(cur_cnt + 1u));
  }
  StoreBE8(base + self + 901u, static_cast<uint8_t>(LoadBE8(base + self + 901u) + 1u));
}

// sub_827FB598 (crackdown2_recomp.166.cpp:14090, 153L, 50 callers)
REX_HOOK_RAW(sub_827FB598) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_827FB598(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t mode = ctx.r4.u32 & 0xFFu;
  ScopedFrame frame(ctx, base, 96u);
  if (mode < 1u) {
    const uint8_t flags = LoadBE8(base + self + 123u);
    const int32_t idx = static_cast<int8_t>(LoadBE8(base + self + 122u));
    StoreBE8(base + self + 123u, static_cast<uint8_t>(flags & 0xFEu));
    const uint32_t arr = LoadBE32(base + 0x838FF76Cu);
    ctx.r3.u64 = LoadBE32(base + 0x83801524u);
    ctx.r4.u64 = self + 100u;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 2)));
    sub_827FC270(ctx, base);
  } else if (mode == 1u) {
    const uint8_t flags = LoadBE8(base + self + 123u);
    const int32_t idx = static_cast<int8_t>(LoadBE8(base + self + 122u));
    StoreBE8(base + self + 123u, static_cast<uint8_t>(flags | 1u));
    const uint32_t arr = LoadBE32(base + 0x838FF76Cu);
    const uint32_t entry = LoadBE32(base + static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 2)));
    if (LoadBE8(base + entry + 72u) != 0u) {
      const uint32_t seed = LoadBE32(base + 0x838FF74Cu);
      const uint32_t next_seed = static_cast<uint32_t>(static_cast<int32_t>(seed) * 0x41C64E6D) + 12345u;
      StoreBE32(base + 0x838FF750u, 0u);
      StoreBE32(base + 0x838FF74Cu, next_seed);
      ctx.fpscr.DisableFlushMode();
      const uint32_t r15 = LoadBE16(base + 0x838FF74Cu) & 0x7FFFu;
      const float scale = LoadBEF32(base + 0x820F8D04u);
      const float val = static_cast<float>(static_cast<double>(r15)) * scale;
      StoreBEF32(base + self + 112u, val);
    }
    if (LoadBE32(base + self + 100u) == 0u) {
      ctx.r3.u64 = self + 100u;
      ctx.r4.u64 = entry;
      ctx.r5.u64 = self;
      sub_827FC098(ctx, base);
    }
  }
}

// sub_825FF700 (crackdown2_recomp.156.cpp:9090, 76L, 49 callers)
REX_HOOK_RAW(sub_825FF700) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_825FF700(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t vtbl = LoadBE32(base + item);
  ctx.r3.u64 = item;
  ctx.r4.s64 = 0;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t pos = LoadBE32(base + self + 16u);
  const uint32_t arr = LoadBE32(base + self + 20u);
  StoreBE32(base + static_cast<uint32_t>(arr + (pos << 2)), item);
  const uint32_t cnt = LoadBE32(base + self + 8u);
  const uint32_t cap = LoadBE32(base + self + 4u);
  const uint32_t next_pos = LoadBE32(base + self + 16u) + 1u;
  StoreBE32(base + self + 16u, next_pos);
  StoreBE32(base + self + 8u, cnt - 1u);
  if (next_pos >= cap) {
    StoreBE32(base + self + 16u, 0u);
  }
}

// sub_8293B650 (crackdown2_recomp.0.cpp:14541, 77L, 49 callers)
REX_HOOK_RAW(sub_8293B650) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8293B650(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  sub_829389C8(ctx, base);
  ctx.fpscr.DisableFlushMode();
  const double res = ctx.f1.f64;
  const double thr = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (res == thr) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = key;
    sub_829385E8(ctx, base);
    if (ctx.r3.s32 == 0) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = key;
      ctx.r5.s64 = 3;
      sub_8293B428(ctx, base);
    }
  }
  ctx.fpscr.DisableFlushMode();
  ctx.f1.f64 = res;
}

// sub_8264D530 (crackdown2_recomp.46.cpp:10268, 196L, 49 callers)
REX_HOOK_RAW(sub_8264D530) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8264D530(ctx, base);
    return;
  }
  const uint32_t path = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  if (path != 0u) {
    uint32_t p = path;
    while (LoadBE8(base + p) != 0u) ++p;
    if (static_cast<uint32_t>(p - path) == 0u) return;
    ctx.r3.u64 = path;
    ctx.r4.u64 = 0x8212BF0Cu;
    ctx.r5.s64 = 3;
    sub_82205628(ctx, base);
    if (ctx.r3.s32 != 0) {
      ctx.r3.u64 = path;
      ctx.r4.u64 = 0x8212BF10u;
      ctx.r5.s64 = 6;
      sub_82205628(ctx, base);
      if (ctx.r3.s32 != 0) return;
    }
  }
  const uint32_t new_cnt = PpcAtomicAddBE32(base + 0x83A06374u, 1u) + 1u;
  if (static_cast<int32_t>(new_cnt) != 1) return;
  ctx.r3.u64 = 0x8212BCB4u;
  sub_82646E20(ctx, base);
  bool found = (ctx.r3.u32 & 0xFFu) != 0u;
  if (!found) {
    ctx.r3.u64 = 0x8212BEDCu;
    sub_82646E20(ctx, base);
    found = (ctx.r3.u32 & 0xFFu) != 0u;
  }
  if (!found) {
    ctx.r3.u64 = 0x8212BEE8u;
    sub_82646E20(ctx, base);
    found = (ctx.r3.u32 & 0xFFu) != 0u;
  }
  if (!found) {
    const uint32_t w = LoadBE32(base + 0x83092604u);
    ctx.r3.u64 = (w & 0x80000000u) ? 0u : w;
    sub_82956488(ctx, base);
  }
  ctx.r3.u64 = 0x8212BF00u;
  ctx.r4.u64 = 0x8264D518u;
  sub_826467D8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 4u);
  sub_82955CF0(ctx, base);
}

// sub_82955CD8 (crackdown2_recomp.109.cpp:18253, 7L, 48 callers)
REX_HOOK_RAW(sub_82955CD8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82955CD8(ctx, base);
    return;
  }
  ctx.r5.s64 = 0;
  REX_MUSTTAIL return sub_82959FC8(ctx, base);
}

// sub_82F1EBF8 (crackdown2_recomp.186.cpp:31611, 9L, 48 callers)
REX_HOOK_RAW(sub_82F1EBF8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F1EBF8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x8308CF08u);
}

// sub_82EEA588 (crackdown2_recomp.203.cpp:30913, 18L, 48 callers)
REX_HOOK_RAW(sub_82EEA588) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82EEA588(ctx, base);
    return;
  }
  const uint32_t heap = LoadBE32(base + 0x8308C364u);
  ctx.r4.u64 = heap;
  if (heap == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  REX_MUSTTAIL return sub_8264DEF0(ctx, base);
}

// sub_829A7C40 (crackdown2_recomp.130.cpp:19064, 35L, 48 callers) - noreturn
REX_HOOK_RAW(sub_829A7C40) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829A7C40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t cb = LoadBE32(base + self + 1344u);
  if (cb != 0u) {
    ctx.ctr.u64 = cb;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = self;
  ctx.r4.s64 = 1;
  sub_82F21740(ctx, base);
}

// sub_8281E6F8 (crackdown2_recomp.108.cpp:14580, 59L, 48 callers)
REX_HOOK_RAW(sub_8281E6F8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8281E6F8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t begin = LoadBE32(base + self + 4u);
  const uint32_t end = LoadBE32(base + self + 8u);
  if (begin != end) {
    // PPC computes (end - end) >> 2 == 0, so memmove is dead and end becomes begin.
    StoreBE32(base + self + 8u, begin);
  }
}

// sub_824E0230 (crackdown2_recomp.169.cpp:6052, 95L, 48 callers)
REX_HOOK_RAW(sub_824E0230) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_824E0230(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t iter = frame.sp + 80u;
  ctx.r3.u64 = iter;
  ctx.r5.u64 = 0x8210F810u;
  sub_82F032D8(ctx, base);
  while (LoadBE32(base + LoadBE32(base + iter)) != 0u) {
    ctx.r3.u64 = iter;
    sub_82F03018(ctx, base);
    sub_82B2B700(ctx, base);
    if (ctx.r3.u32 == 0u) {
      ctx.r3.u64 = iter;
      sub_82F03018(ctx, base);
      ctx.r5.u64 = ctx.r3.u32 + 8u;
      ctx.r6.u64 = 0x8210F82Cu;
      ctx.r4.u64 = self + 28u;
      ctx.r3.u64 = self + 24u;
      sub_82F02538(ctx, base);
    }
    ctx.r3.u64 = iter;
    sub_82F02FD8(ctx, base);
  }
}

// sub_82B2EBC0 (crackdown2_recomp.89.cpp:22299, 104L, 48 callers)
REX_HOOK_RAW(sub_82B2EBC0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82B2EBC0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const double f1 = ctx.f1.f64;
  ScopedFrame frame(ctx, base, 144u);
  if (self == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205BD38u;
    ctx.r6.u64 = 0x8205D958u;
    ctx.r7.s64 = 1154;
    sub_82A625A0(ctx, base);
  }
  uint32_t target;
  if (idx == 0) {
    target = LoadBE32(base + self + 52u);
  } else {
    if (idx != 1) {
      ctx.r3.s64 = 0;
      ctx.r4.u64 = 0x82055000u;
      ctx.r5.u64 = 0x82058CD4u;
      ctx.r6.u64 = 0x8205D958u;
      ctx.r7.s64 = 1164;
      sub_82A625A0(ctx, base);
    }
    target = LoadBE32(base + self + 48u);
  }
  ctx.fpscr.DisableFlushMode();
  ctx.f1.f64 = f1;
  ctx.r3.u64 = target;
  ctx.r4.u64 = a5;
  ctx.r5.u64 = a6;
  sub_82A68AD8(ctx, base);
}

// sub_8245D410 (crackdown2_recomp.164.cpp:5931, 106L, 48 callers)
REX_HOOK_RAW(sub_8245D410) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8245D410(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = LoadBE32(base + self + 116u);
  if ((flags & 4u) != 0u) return;
  const uint32_t flag_set = ctx.r5.u32 & 0xFFu;
  ctx.fpscr.DisableFlushMode();
  const double f1 = ctx.f1.f64;
  const double f0 = static_cast<double>(LoadBEF32(base + 0x820F8D2Cu));
  const double f13 = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  const double f12 = static_cast<double>(LoadBEF32(base + 0x820EAE50u));
  const uint32_t new_flags = (flags & ~0x2000u) | 0x800u;
  const double diff = static_cast<double>(static_cast<float>(f0 - f1));
  StoreBE32(base + self + 116u, new_flags);
  const uint32_t idx = !(diff >= f13) ? 4u : 0u;
  const double sel = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(0x820F8CE8u + idx)));
  const double denom = (sel >= 0.0) ? f0 : f1;
  const float res = static_cast<float>(f12 / denom);
  StoreBEF32(base + self + 104u, res);
  if (flag_set == 0u) return;
  StoreBEF32(base + self + 108u, res);
  StoreBE32(base + self + 116u, new_flags | 0x4000u);
}

// sub_8281B400 (crackdown2_recomp.205.cpp:15348, 107L, 48 callers)
REX_HOOK_RAW(sub_8281B400) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8281B400(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint8_t flag = LoadBE8(base + 0x8392B960u);
  const uint32_t obj = LoadBE32(base + 0x8392B958u);
  uint32_t val;
  if (flag != 0u) {
    if (obj == 0u) {
      val = 0u;
    } else {
      val = LoadBE8(base + obj + 42u);
      if (val == 255u) val = 0u;
    }
  } else {
    val = (obj != 0u) ? LoadBE8(base + obj + 42u) : 255u;
  }
  ctx.r3.u64 = val;
  sub_828244F0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  sub_8281B258(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  sub_82824578(ctx, base);
  ctx.r3.u64 = (ctx.r3.u32 & 0xFFu) != 0u ? 1u : 0u;
}

// sub_82646F10 (crackdown2_recomp.209.cpp:10834, 127L, 48 callers)
REX_HOOK_RAW(sub_82646F10) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82646F10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t init = LoadBE32(base + 0x83A3B470u);
  if ((init & 1u) != 0u) {
    ctx.r3.u64 = 0x83A06628u;
    return;
  }
  StoreBE32(base + 0x83A3B470u, init | 1u);
  sub_82453B80(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) StoreBE32(base + node, 0u);
  if (static_cast<uint32_t>(node + 4u) != 0u) StoreBE32(base + static_cast<uint32_t>(node + 4u), 0u);
  if (static_cast<uint32_t>(node + 8u) != 0u) StoreBE32(base + static_cast<uint32_t>(node + 8u), 0u);
  StoreBE8(base + node + 21u, 0u);
  StoreBE8(base + node + 20u, 1u);
  StoreBE32(base + 0x83A0662Cu, node);
  StoreBE8(base + node + 21u, 1u);
  const uint32_t head0 = LoadBE32(base + 0x83A0662Cu);
  StoreBE32(base + head0 + 4u, head0);
  const uint32_t head1 = LoadBE32(base + 0x83A0662Cu);
  StoreBE32(base + head1, head1);
  const uint32_t head2 = LoadBE32(base + 0x83A0662Cu);
  StoreBE32(base + head2 + 8u, head2);
  StoreBE32(base + 0x83A06630u, 0u);
  ctx.r3.u64 = 0x83A06634u;
  __imp__RtlInitializeCriticalSection(ctx, base);
  ctx.r3.u64 = 0x8303FC50u;
  sub_82F17DC8(ctx, base);
  ctx.r3.u64 = 0x83A06628u;
}

// sub_82653588 (crackdown2_recomp.196.cpp:10811, 169L, 48 callers)
REX_HOOK_RAW(sub_82653588) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82653588(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x8212CDC0u);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 0x8210B4D8u);
  StoreBE32(base + self + 28u, 0x8210BEB0u);
  StoreBE32(base + self + 32u, 0x820F9A84u);
  StoreBE32(base + self + 36u, self + 32u);
  StoreBE32(base + self + 40u, self + 32u);
  StoreBE32(base + self + 44u, 0u);
  StoreBE32(base + self + 48u, 0x82112C88u);
  StoreBE8(base + self + 52u, 0u);
  StoreBE32(base + self + 56u, 0x8212CED0u);
  StoreBE32(base + self + 60u, 3u);
  StoreBE32(base + self + 68u, 0u);
  StoreBE32(base + self + 72u, 0u);
  StoreBE32(base + self + 76u, 0u);
  StoreBE32(base + self + 80u, 0u);
  StoreBE32(base + self + 84u, 0u);
  StoreBE32(base + self + 88u, 0u);
  StoreBE32(base + self + 92u, 0u);
  StoreBE32(base + self + 96u, 0u);
  StoreBE32(base + self + 100u, 0u);
  StoreBE32(base + self + 104u, 0xFFFFFFFFu);
  ctx.fpscr.DisableFlushMode();
  const float f0 = LoadBEF32(base + 0x831F69F4u);
  StoreBEF32(base + self + 108u, f0);
  const float f1 = LoadBEF32(base + 0x831F69F4u);
  StoreBEF32(base + self + 112u, f1);
  StoreBE8(base + self + 116u, 0u);
  StoreBE8(base + self + 117u, 4u);
  StoreBE8(base + self + 118u, 2u);
  StoreBE8(base + self + 119u, 0u);
  StoreBE8(base + self + 120u, 1u);
  StoreBE8(base + self + 121u, 0u);
  StoreBE8(base + self + 122u, 0u);
}

// sub_82ECDD90 (crackdown2_recomp.3.cpp:29107, 11L, 47 callers)
REX_HOOK_RAW(sub_82ECDD90) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82ECDD90(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_829CCE18 (crackdown2_recomp.103.cpp:17754, 48L, 47 callers)
REX_HOOK_RAW(sub_829CCE18) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829CCE18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  StoreBE32(base + self + 316u, 0xFFFFFFFFu);
  StoreBE32(base + self + 320u, 0xFFFFFFFFu);
  StoreBE32(base + self + 324u, 0xFFFFFFFFu);
  StoreBE32(base + self + 328u, 0xFFFFFFFFu);
  StoreBE32(base + self + 332u, 0xFFFFFFFFu);
  StoreBE32(base + self + 336u, 0u);
  StoreBE32(base + self + 340u, 0u);
  sub_829ED8E0(ctx, base);
  const int32_t rv = ctx.r3.s32;
  ctx.r3.s64 = (rv < 0) ? rv : 0;
}

// sub_82A774D8 (crackdown2_recomp.226.cpp:21097, 83L, 47 callers)
REX_HOOK_RAW(sub_82A774D8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A774D8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t req = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t base_ptr = LoadBE32(base + self + 952u);
  const uint32_t cur_ptr = LoadBE32(base + self + 956u);
  const uint32_t pools = self + 812u;
  const uint32_t avail = static_cast<uint32_t>(base_ptr - cur_ptr) + 4096u;
  if (avail >= req) {
    StoreBE32(base + pools + 144u, cur_ptr + req);
    ctx.r3.u64 = cur_ptr;
    return;
  }
  const uint32_t bkt_off = static_cast<uint32_t>((req >> 2) - 1u) << 2;
  const uint32_t node = LoadBE32(base + static_cast<uint32_t>(pools + bkt_off));
  if (node != 0u) {
    StoreBE32(base + static_cast<uint32_t>(pools + bkt_off), LoadBE32(base + node));
    ctx.r3.u64 = node;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = req;
    sub_82F21F60(ctx, base);
    ctx.r3.u64 = node;
    return;
  }
  ctx.r3.u64 = pools;
  ctx.r4.u64 = req;
  sub_82A6EF58(ctx, base);
}

// sub_82652FE0 (crackdown2_recomp.38.cpp:9932, 86L, 47 callers)
REX_HOOK_RAW(sub_82652FE0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82652FE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t init = LoadBE32(base + 0x83A3F814u);
  if ((init & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F810u);
    return;
  }
  StoreBE32(base + 0x83A3F814u, init | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.s64 = 1006;
    ctx.r5.u64 = 0x820ECA00u;
    ctx.r6.s64 = 124;
    sub_8264A890(ctx, base);
    StoreBE32(base + 0x83A3F810u, ctx.r3.u32);
    return;
  }
  StoreBE32(base + 0x83A3F810u, 0u);
  ctx.r3.s64 = 0;
}

// sub_82DCF868 (crackdown2_recomp.110.cpp:30452, 91L, 47 callers)
REX_HOOK_RAW(sub_82DCF868) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DCF868(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  ctx.r3.u64 = src;
  sub_82DC05C0(ctx, base);
  StoreBE32(base + self + 4u, ctx.r3.u32);
  StoreBE32(base + self + 8u, 1u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 0u, 0x820CD1E4u);
  StoreBE32(base + self + 16u, 0x820CB9B8u);
  StoreBE32(base + self + 24u, 0u);
  StoreBE8(base + self + 36u, 0u);
  StoreBE32(base + self + 28u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 40u, 0u);
  StoreBE8(base + self + 44u, 0u);
  StoreBE8(base + self + 45u, 0u);
  const uint32_t str_addr = src + 120u;
  ctx.r3.u64 = LoadBE32(base + str_addr);
  ctx.r4.s64 = 1;
  sub_82286958(ctx, base);
  ctx.r5.u64 = ctx.r3.u64;
  ctx.r4.u64 = str_addr;
  ctx.r3.u64 = self + 16u;
  sub_82DA00B8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82BB5730 (crackdown2_recomp.119.cpp:23187, 159L, 47 callers)
REX_HOOK_RAW(sub_82BB5730) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82BB5730(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t rec = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t slot_idx = LoadBE32(base + self + 396u);
  const uint32_t dst = static_cast<uint32_t>(self + slot_idx * 20u + 2448u);
  for (uint32_t i = 0; i < 5u; ++i) {
    StoreBE32(base + dst + i * 4u, LoadBE32(base + rec + i * 4u));
  }
  StoreBE32(base + frame.sp + 84u, 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = self + 3732u;
  ctx.r5.s64 = 1;
  ctx.r6.u64 = a5;
  ctx.r7.u64 = a6;
  ctx.r8.u64 = a5;
  ctx.r9.u64 = a6;
  ctx.r10.u64 = LoadBE32(base + self + 7192u);
  sub_82370CC8(ctx, base);
  StoreBE32(base + frame.sp + 84u, 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = self + 400u;
  ctx.r5.u64 = LoadBE32(base + self + 396u);
  ctx.r6.u64 = a5;
  ctx.r7.u64 = a6;
  ctx.r8.u64 = a5;
  ctx.r9.u64 = a6;
  ctx.r10.u64 = LoadBE32(base + self + 7184u);
  sub_82370CC8(ctx, base);
  if (static_cast<int8_t>(LoadBE8(base + rec + 17u)) != 0) {
    StoreBE32(base + frame.sp + 84u, 0u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = self + 4756u;
    ctx.r5.s64 = 1;
    ctx.r6.u64 = a5;
    ctx.r7.u64 = a6;
    ctx.r8.u64 = a5;
    ctx.r9.u64 = a6;
    ctx.r10.u64 = LoadBE32(base + self + 7196u);
    sub_82370CC8(ctx, base);
    StoreBE32(base + frame.sp + 84u, 0u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = self + 1424u;
    ctx.r5.u64 = LoadBE32(base + self + 396u);
    ctx.r6.u64 = a5;
    ctx.r7.u64 = a6;
    ctx.r8.u64 = a5;
    ctx.r9.u64 = a6;
    ctx.r10.u64 = LoadBE32(base + self + 7188u);
    sub_82370CC8(ctx, base);
  }
  StoreBE32(base + self + 396u, LoadBE32(base + self + 396u) + 1u);
}

// sub_82955390 (crackdown2_recomp.9.cpp:18752, 19L, 46 callers)
REX_HOOK_RAW(sub_82955390) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82955390(ctx, base);
    return;
  }
  uint64_t tb = REX_QUERY_TIMEBASE();
  if (static_cast<uint32_t>(tb) == 0u) {
    tb = REX_QUERY_TIMEBASE();
  }
  StoreBE64(base + ctx.r3.u32, tb);
  ctx.r3.s64 = 1;
}

// sub_82887B00 (crackdown2_recomp.192.cpp:15128, 48L, 46 callers)
REX_HOOK_RAW(sub_82887B00) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82887B00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  if ((LoadBE32(base + self + 4u) & 0x40u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + self);
    ctx.r4.u64 = self;
    ctx.r5.u64 = LoadBE32(base + self + 8u);
    sub_82D9FE58(ctx, base);
    StoreBE32(base + self, 0u);
  }
}

// sub_82AF5A00 (crackdown2_recomp.249.cpp:21202, 101L, 46 callers)
REX_HOOK_RAW(sub_82AF5A00) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82AF5A00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + self + 92u) << 2;
  ctx.r5.s64 = 0;
  sub_82A6F9A0(ctx, base);
  StoreBE32(base + self + 96u, ctx.r3.u32);
  uint32_t cur = LoadBE32(base + self + 4u);
  while ((cur & 1u) == 0u && cur != 0u) {
    const uint32_t key = LoadBE32(base + cur + 48u);
    const uint32_t aligned = cur & 0xFFFFFFFEu;
    StoreBE32(base + cur + 52u, 0u);
    StoreBE32(base + cur + 56u, 0u);
    StoreBE32(base + cur + 60u, 0u);
    const uint32_t tbl = LoadBE32(base + self + 96u);
    const uint32_t off = (key << 2) & 0x1FFFFCu;
    StoreBE32(base + static_cast<uint32_t>(tbl + off - 4u), cur);
    cur = LoadBE32(base + aligned + 4u);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + self + 92u);
  sub_82AF4A08(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + self + 96u);
  ctx.r5.u64 = LoadBE32(base + self + 92u) << 2;
  ctx.r6.s64 = 0;
  sub_82A77780(ctx, base);
}

// sub_82648E48 (crackdown2_recomp.150.cpp:10178, 116L, 46 callers)
REX_HOOK_RAW(sub_82648E48) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82648E48(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t n0 = LoadBE32(base + self + 92u);
  if (n0 != 0u) {
    ctx.r3.u64 = n0;
    ctx.r4.u64 = LoadBE32(base + self + 96u);
    sub_82645B30(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 92u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + self + 92u, 0u);
  StoreBE32(base + self + 96u, 0u);
  StoreBE32(base + self + 100u, 0u);
  StoreBE32(base + self + 76u, 0x8212BE40u);
  const uint32_t h = LoadBE32(base + self + 80u);
  if (static_cast<int32_t>(h) != -1) {
    ctx.r3.u64 = h;
    sub_82954E58(ctx, base);
    StoreBE32(base + self + 80u, 0xFFFFFFFFu);
  }
  const uint32_t n1 = LoadBE32(base + self + 60u);
  if (n1 != 0u) {
    ctx.r3.u64 = n1;
    ctx.r4.u64 = LoadBE32(base + self + 64u);
    sub_82649AE0(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 60u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + self + 60u, 0u);
  StoreBE32(base + self + 64u, 0u);
  StoreBE32(base + self + 68u, 0u);
  const uint32_t s = self + 16u;
  if (LoadBE32(base + s + 24u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + s + 4u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + s + 20u, 0u);
  StoreBE32(base + s + 24u, 7u);
  StoreBE16(base + s + 4u, 0u);
}

// sub_8294D320 (crackdown2_recomp.167.cpp:18890, 118L, 46 callers)
REX_HOOK_RAW(sub_8294D320) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8294D320(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 208u);
  const int32_t kind = static_cast<int32_t>(LoadBE32(base + self + 12u));
  uint32_t name;
  if (kind == 278) {
    name = LoadBE32(base + self + 16u) + 16u;
  } else if (kind > 284 && kind <= 286) {
    name = LoadBE32(base + LoadBE32(base + self + 40u));
  } else if (kind < 257) {
    ctx.r3.u64 = LoadBE32(base + self + 32u);
    ctx.r4.u64 = 0x8216E270u;
    sub_8294A710(ctx, base);
    name = ctx.r3.u32;
  } else {
    const uint32_t idx = static_cast<uint32_t>(kind - 257);
    name = LoadBE32(base + static_cast<uint32_t>(0x82021450u + (idx << 2)));
  }
  const uint32_t owner = LoadBE32(base + self + 32u);
  const uint32_t line = LoadBE32(base + self + 4u);
  const uint32_t msg_obj = LoadBE32(base + self + 44u);
  const uint32_t buf = frame.sp + 80u;
  ctx.r3.u64 = buf;
  ctx.r4.u64 = msg_obj + 16u;
  ctx.r5.s64 = 80;
  sub_8294A758(ctx, base);
  ctx.r3.u64 = owner;
  ctx.r4.u64 = 0x820214CCu;
  ctx.r5.u64 = buf;
  ctx.r6.u64 = line;
  ctx.r7.u64 = a4;
  ctx.r8.u64 = name;
  sub_8294A710(ctx, base);
  ctx.r3.u64 = owner;
  ctx.r4.s64 = 3;
  sub_82945850(ctx, base);
}

// sub_82C3CE28 (crackdown2_recomp.9.cpp:25594, 22L, 45 callers)
REX_HOOK_RAW(sub_82C3CE28) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82C3CE28(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  if (idx >= LoadBE32(base + self + 32u)) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t arr = LoadBE32(base + self + 24u);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(arr + (idx << 2)));
}

// sub_82A624A8 (crackdown2_recomp.44.cpp:19867, 46L, 45 callers)
REX_HOOK_RAW(sub_82A624A8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A624A8(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t bit1 = ctx.r4.u32;
  const uint32_t width = ctx.r5.u32;
  const uint32_t byte_off = (bit1 - 1u) >> 3;
  const uint32_t p = ptr + byte_off;
  const uint32_t w = static_cast<uint32_t>(LoadBE8(base + p)) |
                     (static_cast<uint32_t>(LoadBE8(base + p + 1u)) << 8) |
                     (static_cast<uint32_t>(LoadBE8(base + p + 2u)) << 16) |
                     (static_cast<uint32_t>(LoadBE8(base + p + 3u)) << 24);
  const uint32_t shl = (byte_off << 3) - bit1 - width + 33u;
  const uint32_t shr = 32u - width;
  ctx.r3.u64 = PpcSrw(PpcSlw(w, shl), shr);
}

// sub_8294E708 (crackdown2_recomp.214.cpp:18117, 68L, 45 callers)
REX_HOOK_RAW(sub_8294E708) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8294E708(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 8u, LoadBE32(base + self + 4u));
  const uint32_t tok = LoadBE32(base + self + 20u);
  if (static_cast<int32_t>(tok) != 287) {
    StoreBE32(base + self + 12u, tok);
    StoreBE32(base + self + 20u, 287u);
    StoreBE32(base + self + 16u, LoadBE32(base + self + 24u));
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = self + 16u;
  sub_8294DF18(ctx, base);
  StoreBE32(base + self + 12u, ctx.r3.u32);
}

// sub_8291BD18 (crackdown2_recomp.200.cpp:17133, 69L, 45 callers)
REX_HOOK_RAW(sub_8291BD18) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8291BD18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = (LoadBE32(base + self + 12024u) & 0xFFFFFF1Fu) | ((ctx.r4.u32 & 0x7u) << 5);
  const uint32_t state = LoadBE32(base + self + 12028u);
  StoreBE32(base + self + 12024u, val);
  if ((state & 0x80000000u) == 0u) return;
  uint32_t out = val;
  if ((state & 0x40000000u) == 0u) {
    const uint32_t hi = (((out & 0x1010u) | ((out << 4) & 0xFFFF0u)) << 12) & 0xEEEF0000u;
    out = hi | (out & 0xFFFFu);
  }
  StoreBE32(base + self + 10552u, out);
  StoreBE32(base + self + 10584u, out);
  StoreBE32(base + self + 10588u, out);
  StoreBE32(base + self + 10592u, out);
  uint64_t dirty = LoadBE64(base + self + 16u);
  dirty |= 1024ULL | 4ULL | 2ULL | 1ULL;
  StoreBE64(base + self + 16u, dirty);
}

// sub_8294C0D0 (crackdown2_recomp.29.cpp:16679, 74L, 45 callers)
REX_HOOK_RAW(sub_8294C0D0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8294C0D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 112u);
  ctx.r3.s64 = 0;
  ctx.r4.u64 = LoadBE32(base + self + 12u);
  ctx.r5.u64 = frame.sp + 80u;
  ctx.ctr.u64 = LoadBE32(base + self + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t ptr = ctx.r3.u32;
  if (ptr != 0u) {
    const uint32_t rem = LoadBE32(base + frame.sp + 80u);
    if (rem != 0u) {
      StoreBE32(base + self + 4u, ptr);
      StoreBE32(base + self + 0u, rem - 1u);
      ctx.r3.u64 = LoadBE8(base + ptr);
      StoreBE32(base + self + 4u, ptr + 1u);
      return;
    }
  }
  ctx.r3.s64 = -1;
}

// sub_82767CA0 (crackdown2_recomp.179.cpp:12973, 80L, 45 callers)
REX_HOOK_RAW(sub_82767CA0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82767CA0(ctx, base);
    return;
  }
  const int32_t idx = ctx.r3.s32;
  const uint32_t flag = ctx.r4.u32 & 0xFFu;
  ScopedFrame frame(ctx, base, 96u);
  uint32_t ok = 0u;
  if (idx < 3) {
    sub_827677B0(ctx, base);
    ok = ctx.r3.u32 & 0xFFu;
  }
  if (ok == 0u) return;
  if (flag != 0u) {
    ctx.r3.s64 = idx;
    sub_827678A0(ctx, base);
  } else {
    const uint8_t cur = LoadBE8(base + 0x83800FBAu);
    StoreBE8(base + 0x83800FBAu, static_cast<uint8_t>(cur | PpcSlw(1u, static_cast<uint32_t>(idx))));
  }
}

// sub_827723E0 (crackdown2_recomp.141.cpp:14077, 83L, 45 callers)
REX_HOOK_RAW(sub_827723E0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_827723E0(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 128u);
  ctx.r3.u64 = src;
  ctx.r4.u64 = 0x82147330u;
  ctx.r5.u64 = a5;
  sub_827725A8(ctx, base);
  const float x = static_cast<float>(ctx.f1.f64);
  ctx.r3.u64 = src;
  ctx.r4.u64 = 0x82147334u;
  ctx.r5.u64 = a5;
  sub_827725A8(ctx, base);
  const float y = static_cast<float>(ctx.f1.f64);
  ctx.r3.u64 = src;
  ctx.r4.u64 = 0x82147338u;
  ctx.r5.u64 = a5;
  sub_827725A8(ctx, base);
  const float z = static_cast<float>(ctx.f1.f64);
  ctx.fpscr.DisableFlushMode();
  StoreBEF32(base + out + 0u, x);
  StoreBEF32(base + out + 4u, y);
  StoreBEF32(base + out + 8u, z);
  ctx.r3.u64 = out;
}

// sub_82A62500 (crackdown2_recomp.207.cpp:20273, 87L, 45 callers)
REX_HOOK_RAW(sub_82A62500) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A62500(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t bit1 = ctx.r4.u32;
  const uint32_t width = ctx.r5.u32;
  const uint32_t val = ctx.r6.u32;
  const uint32_t byte_off = (bit1 - 1u) >> 3;
  const uint32_t p = ptr + byte_off;
  const uint32_t bit = (bit1 - 1u) & 7u;
  const uint32_t m0 = PpcSrw(0xFFFFFFFFu, (32u - bit) - width);
  const uint32_t mask = PpcSlw(PpcSrw(m0, bit), bit);
  const uint32_t orig = static_cast<uint32_t>(LoadBE8(base + p)) |
                        (static_cast<uint32_t>(LoadBE8(base + p + 1u)) << 8) |
                        (static_cast<uint32_t>(LoadBE8(base + p + 2u)) << 16) |
                        (static_cast<uint32_t>(LoadBE8(base + p + 3u)) << 24);
  const uint32_t out = (orig & ~mask) | (PpcSlw(val, bit) & mask);
  StoreBE8(base + p, static_cast<uint8_t>(out));
  StoreBE8(base + p + 1u, static_cast<uint8_t>(out >> 8));
  StoreBE8(base + p + 2u, static_cast<uint8_t>(out >> 16));
  StoreBE8(base + p + 3u, static_cast<uint8_t>(out >> 24));
}

// sub_82955FC0 (crackdown2_recomp.155.cpp:16755, 169L, 45 callers)
REX_HOOK_RAW(sub_82955FC0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82955FC0(ctx, base);
    return;
  }
  const uint32_t handle = ctx.r3.u32;
  const uint32_t buf = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  const uint32_t written_out = ctx.r6.u32;
  const uint32_t overlapped = ctx.r7.u32;
  ScopedFrame frame(ctx, base, 128u);
  if (written_out != 0u) StoreBE32(base + written_out, 0u);
  if (overlapped != 0u) {
    const uint32_t off_hi = LoadBE32(base + overlapped + 8u);
    const uint32_t off_lo = LoadBE32(base + overlapped + 12u);
    const uint32_t ev = LoadBE32(base + overlapped + 16u);
    StoreBE32(base + overlapped, 259u);
    StoreBE32(base + frame.sp + 88u, off_lo);
    StoreBE32(base + frame.sp + 92u, off_hi);
    ctx.r3.u64 = handle;
    ctx.r4.u64 = ev;
    ctx.r5.s64 = 0;
    ctx.r6.u64 = ((ev & 1u) == 0u) ? overlapped : 0u;
    ctx.r7.u64 = overlapped;
    ctx.r8.u64 = buf;
    ctx.r9.u64 = len;
    ctx.r10.u64 = frame.sp + 88u;
    __imp__NtWriteFile(ctx, base);
    const uint32_t st = ctx.r3.u32;
    if ((st & 0xC0000000u) == 0xC0000000u || static_cast<int32_t>(st) == 259) {
      sub_829589D8(ctx, base);
      ctx.r3.s64 = 0;
      return;
    }
    if (written_out != 0u) StoreBE32(base + written_out, LoadBE32(base + overlapped + 4u));
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.u64 = handle;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = 0;
  ctx.r7.u64 = frame.sp + 80u;
  ctx.r8.u64 = buf;
  ctx.r9.u64 = len;
  ctx.r10.s64 = 0;
  __imp__NtWriteFile(ctx, base);
  uint32_t st = ctx.r3.u32;
  if (static_cast<int32_t>(st) == 259) {
    ctx.r3.u64 = handle;
    ctx.r4.s64 = 1;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    __imp__NtWaitForSingleObjectEx(ctx, base);
    if (static_cast<int32_t>(ctx.r3.u32) < 0) {
      st = ctx.r3.u32;
      if ((st & 0xC0000000u) == 0x80000000u) {
        StoreBE32(base + written_out, LoadBE32(base + frame.sp + 84u));
      }
      sub_829589D8(ctx, base);
      ctx.r3.s64 = 0;
      return;
    }
    st = LoadBE32(base + frame.sp + 80u);
  }
  if (static_cast<int32_t>(st) >= 0) {
    StoreBE32(base + written_out, LoadBE32(base + frame.sp + 84u));
    ctx.r3.s64 = 1;
    return;
  }
  if ((st & 0xC0000000u) == 0x80000000u) {
    StoreBE32(base + written_out, LoadBE32(base + frame.sp + 84u));
  }
  ctx.r3.u64 = st;
  sub_829589D8(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82E7BE28 (crackdown2_recomp.102.cpp:30788, 5L, 44 callers)
REX_HOOK_RAW(sub_82E7BE28) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82E7BE28(ctx, base);
    return;
  }
}

// ===== Part 2 (w16_p2.txt: 36 functions; skipped VMX sub_8256AC30) =====

// sub_82939180 (crackdown2_recomp.56.cpp:18298, 27L, 44 callers)
REX_HOOK_RAW(sub_82939180) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82939180(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = (ctx.r4.u32 != 0u) ? 1u : 0u;
  const uint32_t p = LoadBE32(base + self + 8u);
  StoreBE32(base + p + 0u, 1u);
  StoreBE32(base + p + 4u, val);
  StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
}

// sub_82CE4470 (crackdown2_recomp.80.cpp:27048, 48L, 44 callers)
REX_HOOK_RAW(sub_82CE4470) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82CE4470(ctx, base);
    return;
  }
  const uint32_t expected = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t out_slot = frame.sp + 80u;
  StoreBE32(base + out_slot, 0u);
  ctx.r6.u64 = out_slot;
  sub_82CE4228(ctx, base);
  if (ctx.r3.s32 == 1 && expected != LoadBE32(base + out_slot)) {
    ctx.r3.s64 = 56;
  }
}

// sub_82A50050 (crackdown2_recomp.54.cpp:20532, 57L, 44 callers)
REX_HOOK_RAW(sub_82A50050) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A50050(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 112u);
  if (LoadBE32(base + self + 8u) == 0u) return;
  const uint32_t init_cnt = LoadBE32(base + self + 4u);
  StoreBE32(base + self + 8u, 0u);
  if (init_cnt == 0u) return;
  uint32_t i = 0u;
  do {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0x82102378u;
    sub_82A628B8(ctx, base);
    ++i;
  } while (i < LoadBE32(base + self + 4u));
}

// sub_82B301E0 (crackdown2_recomp.224.cpp:22205, 71L, 44 callers)
REX_HOOK_RAW(sub_82B301E0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82B301E0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t bit_idx = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t p0 = LoadBE32(base + (self & 0xFFFFF000u));
  const uint32_t p1 = LoadBE32(base + p0 + 148u);
  const uint32_t flags = ~LoadBE32(base + p1 + 40u);
  uint32_t val = 0u;
  if ((flags & 0x4000u) != 0u) {
    const uint32_t raw = (LoadBE32(base + self + 20u) >> 2) & 0xFFu;
    const uint32_t sh = (bit_idx << 1) & 0xFFFFFFFEu;
    val = PpcSrw(raw, sh) & 3u;
  }
  sub_82AC7750(ctx, base);
  ctx.r4.u64 = val;
  ctx.r5.u64 = a5;
  sub_82B2FFB8(ctx, base);
}

// sub_82887CB8 (crackdown2_recomp.167.cpp:16850, 72L, 44 callers)
REX_HOOK_RAW(sub_82887CB8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82887CB8(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  StoreBE32(base + frame.sp + 80u, item);
  StoreBE32(base + frame.sp + 140u, item);
  StoreBE8(base + item + 21u, 0u);
  const uint32_t slot = static_cast<uint32_t>(0x83A01CBCu + idx * 44u);
  ctx.r3.u64 = slot + 28u;
  ctx.r4.u64 = frame.sp + 80u;
  sub_82904988(ctx, base);
  StoreBE8(base + slot + 24u, 1u);
  ctx.r3.u64 = static_cast<uint32_t>(0x83A023C8u + (idx << 4));
  ctx.r4.u64 = frame.sp + 140u;
  sub_82904988(ctx, base);
}

// sub_82B4FFD8 (crackdown2_recomp.203.cpp:21654, 97L, 44 callers)
REX_HOOK_RAW(sub_82B4FFD8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82B4FFD8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t val = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 128u);
  if (idx > static_cast<int32_t>(LoadBE32(base + self + 20u))) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82060A50u;
    ctx.r6.u64 = 0x820609A8u;
    ctx.r7.s64 = 1945;
    sub_82A625A0(ctx, base);
  }
  const uint32_t inner = LoadBE32(base + self + 952u);
  if (LoadBE8(base + inner + 1393u) != 0u &&
      idx == static_cast<int32_t>(LoadBE32(base + self + 20u)) &&
      (LoadBE32(base + self + 228u) & 0x200u) != 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82060A08u;
    ctx.r6.u64 = 0x820609A8u;
    ctx.r7.s64 = 1948;
    sub_82A625A0(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + (static_cast<uint32_t>(idx + 58) << 2)), val);
}

// sub_823CD830 (crackdown2_recomp.240.cpp:4229, 145L, 44 callers)
REX_HOOK_RAW(sub_823CD830) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823CD830(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t pos = ctx.r5.u32;
  const uint32_t max_len = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 128u);
  if (LoadBE32(base + src + 20u) < pos) {
    sub_82F15FD0(ctx, base);
  }
  uint32_t count = LoadBE32(base + src + 20u) - pos;
  if (max_len < count) count = max_len;
  if (dst == src) {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = count + pos;
    ctx.r5.s64 = -1;
    sub_82438B68(ctx, base);
    ctx.r3.u64 = dst;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = pos;
    sub_82438B68(ctx, base);
    ctx.r3.u64 = dst;
    return;
  }
  ctx.r3.u64 = dst;
  ctx.r4.u64 = count;
  ctx.r5.s64 = 0;
  sub_823CD750(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t src_buf = (LoadBE32(base + src + 24u) >= 16u)
                                 ? LoadBE32(base + src + 4u)
                                 : (src + 4u);
    const uint32_t dst_cap = LoadBE32(base + dst + 24u);
    const uint32_t dst_buf = (dst_cap >= 16u)
                                 ? LoadBE32(base + dst + 4u)
                                 : (dst + 4u);
    ctx.r3.u64 = dst_buf;
    ctx.r4.u64 = dst_cap;
    ctx.r5.u64 = static_cast<uint32_t>(src_buf + pos);
    ctx.r6.u64 = count;
    sub_82F17BE0(ctx, base);
    StoreBE32(base + dst + 20u, count);
    const uint32_t out_ptr = (LoadBE32(base + dst + 24u) >= 16u)
                                 ? LoadBE32(base + dst + 4u)
                                 : (dst + 4u);
    StoreBE8(base + static_cast<uint32_t>(out_ptr + count), 0u);
  }
  ctx.r3.u64 = dst;
}

// sub_8290C600 (crackdown2_recomp.115.cpp:17007, 160L, 44 callers)
REX_HOOK_RAW(sub_8290C600) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8290C600(ctx, base);
    return;
  }
  const uint32_t target = ctx.r3.u32;
  const uint8_t b4 = static_cast<uint8_t>(ctx.r4.u32);
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t idx = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const uint32_t notify = ctx.r8.u32 & 0xFFu;
  ScopedFrame frame(ctx, base, 176u);
  const uint32_t pkt = frame.sp + 80u;
  uint32_t last_hdr = 0u;
  if (target != 0u) {
    StoreBE8(base + pkt + 12u, b4);
    StoreBE32(base + pkt + 0u, a5);
    StoreBE32(base + pkt + 8u, a7);
    StoreBE32(base + pkt + 4u, LoadBE32(base + static_cast<uint32_t>(0x820E1410u + (idx << 2))));
    ctx.r3.u64 = target + 160u;
    ctx.r4.u64 = pkt;
    sub_82908380(ctx, base);
    last_hdr = LoadBE32(base + target + 168u) - 16u;
  } else {
    uint32_t cur = LoadBE32(base + 0x83A0580Cu);
    const uint32_t end = LoadBE32(base + 0x83A05810u);
    while (cur != end) {
      const uint32_t elem = LoadBE32(base + cur);
      StoreBE8(base + pkt + 12u, b4);
      StoreBE32(base + pkt + 0u, a5);
      StoreBE32(base + pkt + 8u, a7);
      StoreBE32(base + pkt + 4u, LoadBE32(base + static_cast<uint32_t>(0x820E1410u + (idx << 2))));
      ctx.r3.u64 = elem + 160u;
      ctx.r4.u64 = pkt;
      sub_82908380(ctx, base);
      cur += 4u;
      last_hdr = LoadBE32(base + elem + 168u) - 16u;
      if (cur == LoadBE32(base + 0x83A05810u)) break;
    }
  }
  if (notify != 0u && last_hdr != 0u) {
    const uint32_t kind = LoadBE32(base + last_hdr);
    if (kind == 0u) {
      ctx.r3.u64 = LoadBE8(base + last_hdr + 12u);
      ctx.r4.u64 = LoadBE32(base + last_hdr + 4u);
      ctx.r5.u64 = LoadBE32(base + last_hdr + 8u);
      sub_82956720(ctx, base);
    } else if (kind == 1u) {
      ctx.r3.u64 = LoadBE8(base + last_hdr + 12u);
      ctx.r4.u64 = LoadBE32(base + last_hdr + 4u);
      ctx.r5.s64 = 4;
      ctx.r6.u64 = last_hdr + 8u;
      sub_829567B8(ctx, base);
    }
  }
}

// sub_82ECDDA0 (crackdown2_recomp.8.cpp:31168, 11L, 43 callers)
REX_HOOK_RAW(sub_82ECDDA0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82ECDDA0(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 12u);
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82938268 (crackdown2_recomp.202.cpp:16596, 14L, 43 callers)
REX_HOOK_RAW(sub_82938268) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82938268(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t diff = static_cast<int32_t>(LoadBE32(base + self + 8u) - LoadBE32(base + self + 12u));
  ctx.r3.s64 = diff >> 3;
}

// sub_8243EE00 (crackdown2_recomp.33.cpp:5256, 45L, 43 callers)
REX_HOOK_RAW(sub_8243EE00) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8243EE00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 7u);
  StoreBE16(base + self + 4u, 0u);
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82A6F600 (crackdown2_recomp.157.cpp:20193, 48L, 43 callers)
REX_HOOK_RAW(sub_82A6F600) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A6F600(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t sz = ctx.r5.u32;
  if (sz > 132u) {
    const uint32_t hdr = ptr - 12u;
    const uint32_t node = hdr & 0xFFFFFFFEu;
    const uint32_t next = LoadBE32(base + node + 4u) & 0xFFFFFFFEu;
    StoreBE32(base + next, LoadBE32(base + node));
    const uint32_t next2 = LoadBE32(base + node + 4u);
    const uint32_t prev = LoadBE32(base + node) & 0xFFFFFFFEu;
    StoreBE32(base + prev, next2);
    ctx.r3.u64 = hdr;
    ctx.r4.u64 = 0x618D0000u;
    REX_MUSTTAIL return sub_8264DEF8(ctx, base);
  }
  const uint32_t bkt_off = static_cast<uint32_t>((sz >> 2) - 1u) << 2;
  const uint32_t slot = static_cast<uint32_t>(self + 812u + bkt_off);
  StoreBE32(base + ptr, LoadBE32(base + slot));
  StoreBE32(base + slot, ptr);
}

// sub_82DACCE8 (crackdown2_recomp.107.cpp:28946, 55L, 43 callers)
REX_HOOK_RAW(sub_82DACCE8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DACCE8(ctx, base);
    return;
  }
  const uint32_t m = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  const uint32_t v = ctx.r5.u32;
  ctx.fpscr.DisableFlushMode();
  const double vx = static_cast<double>(LoadBEF32(base + v + 0u));
  const double vy = static_cast<double>(LoadBEF32(base + v + 4u));
  const double m00 = static_cast<double>(LoadBEF32(base + m + 0u));
  const double m01 = static_cast<double>(LoadBEF32(base + m + 4u));
  const double m02 = static_cast<double>(LoadBEF32(base + m + 8u));
  const double rx0 = static_cast<double>(static_cast<float>(vx * m00));
  const double rx1 = static_cast<double>(static_cast<float>(std::fma(m01, vy, rx0)));
  StoreBEF32(base + dst + 0u, static_cast<float>(rx1 + m02));
  const double m10 = static_cast<double>(LoadBEF32(base + m + 12u));
  const double m11 = static_cast<double>(LoadBEF32(base + m + 16u));
  const double m12 = static_cast<double>(LoadBEF32(base + m + 20u));
  const double ry0 = static_cast<double>(static_cast<float>(m11 * vy));
  const double ry1 = static_cast<double>(static_cast<float>(std::fma(m10, vx, ry0)));
  StoreBEF32(base + dst + 4u, static_cast<float>(ry1 + m12));
}

// sub_82886228 (crackdown2_recomp.172.cpp:16787, 57L, 43 callers)
REX_HOOK_RAW(sub_82886228) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82886228(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t slot = frame.sp + 148u;
  StoreBE32(base + slot, a5);
  ctx.r3.u64 = src;
  ctx.r4.u64 = slot;
  sub_82886380(ctx, base);
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 0u));
  StoreBE32(base + dst + 8u, LoadBE32(base + src + 4u));
  StoreBE32(base + dst + 12u, LoadBE32(base + src + 8u));
  StoreBE32(base + dst + 16u, LoadBE32(base + src + 12u));
}

// sub_82656458 (crackdown2_recomp.240.cpp:10979, 74L, 43 callers)
REX_HOOK_RAW(sub_82656458) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82656458(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x83800C58u);
  const uint32_t sub = LoadBE32(base + self + 4u);
  if (sub == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = LoadBE32(base + sub + 56u);
  sub_82657178(ctx, base);
  const uint32_t idx = ctx.r3.u32;
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(mgr + 0x0002C094u));
  const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(arr + (idx << 2)));
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 40u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82297EE8 (crackdown2_recomp.123.cpp:1432, 80L, 43 callers)
REX_HOOK_RAW(sub_82297EE8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82297EE8(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const double f1 = ctx.f1.f64;
  ScopedFrame frame(ctx, base, 112u);
  ctx.fpscr.DisableFlushMode();
  const float zero = LoadBEF32(base + 0x820F7680u);
  StoreBEF32(base + out + 0u, zero);
  StoreBEF32(base + out + 4u, zero);
  StoreBEF32(base + out + 8u, zero);
  sub_82F17A40(ctx, base);
  ctx.fpscr.DisableFlushMode();
  StoreBEF32(base + out + 0u, static_cast<float>(ctx.f1.f64));
  StoreBEF32(base + out + 4u, LoadBEF32(base + 0x830AE8C0u));
  ctx.f1.f64 = f1;
  sub_822047D0(ctx, base);
  ctx.fpscr.DisableFlushMode();
  StoreBEF32(base + out + 8u, static_cast<float>(ctx.f1.f64));
  ctx.r3.u64 = out;
}

// sub_8257BCB0 (crackdown2_recomp.51.cpp:8141, 80L, 43 callers)
REX_HOOK_RAW(sub_8257BCB0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8257BCB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t obj = frame.sp + 80u;
  StoreBE32(base + obj + 20u, 0u);
  StoreBE8(base + obj + 25u, 0u);
  StoreBE8(base + obj + 4u, LoadBE8(base + obj + 4u) & 0x7Fu);
  StoreBE8(base + obj + 24u, 1u);
  StoreBE8(base + obj + 27u, LoadBE8(base + obj + 27u) & 0x3Fu);
  StoreBE32(base + obj + 8u, 0x82155680u);
  StoreBE32(base + obj + 0u, 0x82109968u);
  StoreBE8(base + obj + 26u, 1u);
  ctx.r4.u64 = obj;
  sub_8221AD80(ctx, base);
  if (LoadBE32(base + obj + 20u) != 0u) {
    const uint32_t prev = LoadBE32(base + obj + 16u);
    const uint32_t next = LoadBE32(base + obj + 12u);
    StoreBE32(base + prev + 4u, next);
    const uint32_t prev2 = LoadBE32(base + obj + 16u);
    const uint32_t next2 = LoadBE32(base + obj + 12u);
    StoreBE32(base + next2 + 8u, prev2);
  }
}

// sub_82656920 (crackdown2_recomp.44.cpp:10396, 105L, 43 callers)
REX_HOOK_RAW(sub_82656920) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82656920(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t h = LoadBE32(base + key + 12u);
  const uint32_t tbl = LoadBE32(base + 0x83800C58u) + 16u;
  const uint32_t mask = LoadBE32(base + static_cast<uint32_t>(tbl + 0x00019024u));
  const uint32_t bkt = (mask & h) + 4098u;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(tbl + bkt * 20u));
  while (node != 0u) {
    if (LoadBE32(base + node + 8u) == h &&
        LoadBE32(base + node + 16u) == LoadBE32(base + key + 0u) &&
        LoadBE32(base + node + 20u) == LoadBE32(base + key + 4u) &&
        LoadBE32(base + node + 24u) == LoadBE32(base + key + 8u) &&
        LoadBE32(base + node + 28u) == h) {
      const uint32_t val_ptr = node + 32u;
      ctx.r3.u64 = (val_ptr != 0u) ? LoadBE32(base + val_ptr) : 0u;
      return;
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.s64 = 0;
}

// sub_82437D00 (crackdown2_recomp.190.cpp:5544, 114L, 43 callers)
REX_HOOK_RAW(sub_82437D00) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82437D00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t tmp = frame.sp + 80u;
  uint32_t err = 0u;
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = self;
  sub_82642780(ctx, base);
  if (LoadBE8(base + tmp + 4u) == 0u) {
    err = 4u;
  } else {
    const uint32_t vtbl = LoadBE32(base + self);
    const uint32_t inner = static_cast<uint32_t>(self + LoadBE32(base + vtbl + 4u));
    ctx.r3.u64 = LoadBE32(base + inner + 40u);
    ctx.r4.s64 = 10;
    sub_82437E38(ctx, base);
    if (ctx.r3.s32 == -1) err = 4u;
  }
  const uint32_t vtbl2 = LoadBE32(base + self);
  const uint32_t inner2 = static_cast<uint32_t>(self + LoadBE32(base + vtbl2 + 4u));
  if (err != 0u) {
    uint32_t state = LoadBE32(base + inner2 + 8u) | err;
    if (LoadBE32(base + inner2 + 40u) == 0u) state |= 4u;
    state &= 0x17u;
    const uint32_t mask = LoadBE32(base + inner2 + 12u);
    StoreBE32(base + inner2 + 8u, state);
    if ((mask & state) != 0u) {
      ctx.r3.u64 = inner2;
      sub_823E5720(ctx, base);
    }
  }
  ctx.r3.u64 = tmp;
  sub_82437DC8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82AF8648 (crackdown2_recomp.237.cpp:21546, 123L, 43 callers)
REX_HOOK_RAW(sub_82AF8648) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82AF8648(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  ctx.r4.s64 = 116;
  ctx.r5.s64 = 5;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  const uint32_t p16 = node + 16u;
  const uint32_t p24 = node + 24u;
  const uint32_t p32 = node + 32u;
  StoreBE32(base + node + 20u, static_cast<uint32_t>(p16 - 36u) | 1u);
  StoreBE32(base + node + 16u, (p16 + 4u) | 1u);
  StoreBE32(base + node + 24u, (p24 + 4u) | 1u);
  StoreBE32(base + node + 28u, static_cast<uint32_t>(p24 - 36u) | 1u);
  StoreBE32(base + node + 32u, (p32 + 4u) | 1u);
  StoreBE32(base + node + 36u, static_cast<uint32_t>(p32 - 36u) | 1u);
  StoreBE32(base + node + 68u, (LoadBE32(base + node + 68u) & 0xF0000000u) | 1u);
  uint32_t w76 = (LoadBE32(base + node + 76u) & 0xFFF80000u) |
                 (LoadBE32(base + self + 32u) & 0x0007FFFFu);
  StoreBE32(base + node + 76u, w76);
  if ((LoadBE32(base + self + 40u) & 0x20000000u) != 0u) {
    w76 |= 0x00080000u;
    StoreBE32(base + node + 76u, w76);
  }
  const uint32_t old_head = LoadBE32(base + self);
  const uint32_t link = node & 0xFFFFFFFEu;
  StoreBE32(base + link, old_head);
  const uint32_t old_head_aligned = LoadBE32(base + self) & 0xFFFFFFFEu;
  StoreBE32(base + old_head_aligned, link);
  StoreBE32(base + link + 4u, self | 1u);
  StoreBE32(base + self, link + 4u);
}

// sub_82814AB0 (crackdown2_recomp.221.cpp:14410, 173L, 43 callers)
REX_HOOK_RAW(sub_82814AB0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82814AB0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t global_list = LoadBE32(base + 0x83801560u);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 88u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t bucket = static_cast<uint32_t>(global_list + ((ctx.r3.u32 + 1u) << 4));
  for (uint32_t entry = 0x83900404u; static_cast<int32_t>(entry) < static_cast<int32_t>(0x83901144u);
       entry += 212u) {
    const int32_t key = static_cast<int32_t>(LoadBE32(base + entry));
    if (key >= 0 && key < 16) {
      const uint32_t slot_off = static_cast<uint32_t>(key + 85) << 2;
      const int32_t sub_idx = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + slot_off)));
      if (sub_idx != -1) {
        ctx.r3.u64 = static_cast<uint32_t>(entry + static_cast<uint32_t>(sub_idx) * 20u + 4u);
        ctx.r4.u64 = self;
        sub_82812A30(ctx, base);
        const uint32_t key2 = LoadBE32(base + entry);
        StoreBE32(base + static_cast<uint32_t>(self + ((key2 + 85u) << 2)), 0xFFFFFFFFu);
      }
    }
  }
  const uint32_t head = LoadBE32(base + bucket + 4u);
  uint32_t cur = LoadBE32(base + head);
  while (cur != head) {
    if (LoadBE32(base + cur + 8u) == self) {
      if (cur != head) {
        const uint32_t prev = LoadBE32(base + cur + 4u);
        const uint32_t next = LoadBE32(base + cur);
        StoreBE32(base + prev, next);
        const uint32_t next2 = LoadBE32(base + cur);
        const uint32_t prev2 = LoadBE32(base + cur + 4u);
        StoreBE32(base + next2 + 4u, prev2);
        ctx.r3.u64 = cur;
        sub_8264DCF8(ctx, base);
        StoreBE32(base + bucket + 8u, LoadBE32(base + bucket + 8u) - 1u);
      }
      break;
    }
    cur = LoadBE32(base + cur);
    if (cur == LoadBE32(base + bucket + 4u)) break;
  }
  StoreBE8(base + self + 548u, 0u);
}

// sub_82C56ED0 (crackdown2_recomp.70.cpp:24463, 189L, 43 callers)
REX_HOOK_RAW(sub_82C56ED0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82C56ED0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t old_cap = LoadBE32(base + self + 12u);
  if (idx > old_cap - 1u) {
    const uint32_t new_cap = idx << 1;
    uint32_t raw;
    if (new_cap == 0u) {
      ctx.r3.s64 = 4;
      sub_8264DDA0(ctx, base);
      raw = ctx.r3.u32;
    } else {
      uint32_t bytes = (new_cap > 0x0067B23Au) ? 0xFFFFFFFFu : (new_cap * 632u);
      if (bytes <= 0xFFFFFFFBu) bytes += 4u;
      else bytes = 0xFFFFFFFFu;
      ctx.r3.u64 = bytes;
      sub_82403B10(ctx, base);
      raw = ctx.r3.u32;
    }
    uint32_t new_buf = 0u;
    if (raw != 0u) {
      new_buf = raw + 4u;
      StoreBE32(base + raw, new_cap);
      uint32_t rem = new_cap;
      uint32_t p = new_buf;
      while (static_cast<int32_t>(rem - 1u) >= 0) {
        --rem;
        ctx.r3.u64 = p;
        sub_82C56A50(ctx, base);
        p += 632u;
      }
    }
    for (uint32_t i = 0u; i < LoadBE32(base + self + 12u); ++i) {
      const uint32_t off = i * 632u;
      ctx.r3.u64 = static_cast<uint32_t>(new_buf + off);
      ctx.r4.u64 = static_cast<uint32_t>(LoadBE32(base + self + 8u) + off);
      sub_82C56AE0(ctx, base);
    }
    const uint32_t old_buf = LoadBE32(base + self + 8u);
    StoreBE32(base + self + 12u, new_cap);
    if (old_buf != 0u) {
      const uint32_t hdr = old_buf - 4u;
      if (LoadBE32(base + hdr) != 0u) {
        const uint32_t vtbl = LoadBE32(base + old_buf);
        ctx.r3.u64 = old_buf;
        ctx.r4.s64 = 3;
        ctx.ctr.u64 = LoadBE32(base + vtbl);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      } else {
        ctx.r3.u64 = hdr;
        sub_82771620(ctx, base);
      }
      StoreBE32(base + self + 8u, 0u);
    }
    StoreBE32(base + self + 8u, new_buf);
  }
  ctx.r3.u64 = static_cast<uint32_t>(LoadBE32(base + self + 8u) + idx * 632u);
}

// sub_822331F8 (crackdown2_recomp.230.cpp:526, 49L, 42 callers)
REX_HOOK_RAW(sub_822331F8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_822331F8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  if (LoadBE8(base + self) == 7u) {
    sub_8221E8E0(ctx, base);
    ctx.r3.u64 = (ctx.r3.u32 != 0u) ? (ctx.r3.u32 + 104u) : 0u;
  } else {
    sub_822FC908(ctx, base);
    ctx.r3.u64 = (ctx.r3.u32 != 0u) ? (ctx.r3.u32 + 16u) : 0u;
  }
}

// sub_82F15F50 (crackdown2_recomp.177.cpp:31520, 49L, 42 callers) - noreturn
REX_HOOK_RAW(sub_82F15F50) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F15F50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176u);
  const uint32_t sp = frame.sp;
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = 0x820D6EECu;
  sub_823CD588(ctx, base);
  ctx.r3.u64 = sp + 112u;
  ctx.r4.u64 = sp + 80u;
  sub_823CD978(ctx, base);
  StoreBE32(base + sp + 112u, 0x820FAA24u);
  ctx.r3.u64 = sp + 112u;
  ctx.r4.u64 = 0x8216F5C4u;
  sub_82F24D50(ctx, base);
  sub_82F15F9C(ctx, base);
}

// sub_8264A210 (crackdown2_recomp.44.cpp:10219, 51L, 42 callers)
REX_HOOK_RAW(sub_8264A210) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8264A210(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 128u);
  do {
    ctx.r3.u64 = self;
    ctx.r4.u64 = self + 104u;
    ctx.r5.u64 = self + 108u;
    ctx.r6.u64 = self + 112u;
    sub_82649580(ctx, base);
  } while (LoadBE8(base + self + 50u) != 0u && static_cast<int32_t>(LoadBE32(base + self + 104u)) == 6);
}

// sub_823E5490 (crackdown2_recomp.162.cpp:4321, 69L, 42 callers)
REX_HOOK_RAW(sub_823E5490) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823E5490(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t lock = frame.sp + 80u;
  ctx.r3.u64 = lock;
  ctx.r4.s64 = 0;
  sub_82F163C0(ctx, base);
  const uint32_t ref0 = LoadBE32(base + self + 4u);
  if (ref0 != 0u && ref0 < 0xFFFFFFFFu) {
    StoreBE32(base + self + 4u, ref0 - 1u);
  }
  const uint32_t ref1 = LoadBE32(base + self + 4u);
  const uint32_t ret = (ref1 == 0u) ? self : 0u;
  ctx.r3.u64 = lock;
  sub_82F16410(ctx, base);
  ctx.r3.u64 = ret;
}

// sub_82F16258 (crackdown2_recomp.201.cpp:29496, 71L, 42 callers)
REX_HOOK_RAW(sub_82F16258) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F16258(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  if (static_cast<int32_t>(LoadBE32(base + self + 4u)) > 0) {
    const uint32_t idx0 = LoadBE32(base + self + 4u);
    const uint32_t addr0 = static_cast<uint32_t>(0x8373492Cu + idx0);
    StoreBE8(base + addr0, static_cast<uint8_t>(LoadBE8(base + addr0) - 1u));
    const uint32_t idx1 = LoadBE32(base + self + 4u);
    if (static_cast<int8_t>(LoadBE8(base + static_cast<uint32_t>(0x8373492Cu + idx1))) > 0) {
      return;
    }
  }
  ctx.r3.u64 = self;
  sub_82F161C8(ctx, base);
  const uint32_t inner = LoadBE32(base + self + 36u);
  if (inner != 0u) {
    ctx.r3.u64 = inner;
    ctx.r4.s64 = 1;
    sub_823E5548(ctx, base);
  }
}

// sub_823ACE10 (crackdown2_recomp.251.cpp:3791, 84L, 42 callers)
REX_HOOK_RAW(sub_823ACE10) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823ACE10(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 25u, 0u);
  StoreBE8(base + self + 4u, LoadBE8(base + self + 4u) & 0x7Fu);
  StoreBE8(base + self + 26u, 1u);
  StoreBE8(base + self + 27u, LoadBE8(base + self + 27u) & 0x3Fu);
  const uint32_t node = self + 8u;
  if (LoadBE32(base + self + 20u) != 0u) {
    const uint32_t prev = LoadBE32(base + node + 8u);
    const uint32_t next = LoadBE32(base + node + 4u);
    StoreBE32(base + prev + 4u, next);
    const uint32_t next2 = LoadBE32(base + node + 4u);
    const uint32_t prev2 = LoadBE32(base + node + 8u);
    StoreBE32(base + next2 + 8u, prev2);
  }
  // r10 is always 0 here, so PPC returns immediately after clearing node+12.
  StoreBE32(base + node + 12u, 0u);
}

// sub_8282C0D0 (crackdown2_recomp.6.cpp:14279, 91L, 42 callers)
REX_HOOK_RAW(sub_8282C0D0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8282C0D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 112u);
  if (LoadBE8(base + self + 136u) != 199u) {
    ctx.fpscr.DisableFlushMode();
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + out_ptr));
    ctx.r3.u64 = self;
    ctx.r5.u64 = a5;
    sub_8282CB28(ctx, base);
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = a5;
  sub_8282DAB8(ctx, base);
  if (ctx.r3.u32 == a5) {
    ctx.r3.u64 = self + 32u;
    ctx.r4.s64 = 32;
    sub_828187C8(ctx, base);
    StoreBE32(base + out_ptr, ctx.r3.u32);
    ctx.r3.s64 = 1;
    return;
  }
  if (LoadBE8(base + self + 139u) == 1u) {
    StoreBE32(base + self + 36u, LoadBE32(base + self + 36u) - LoadBE8(base + self + 134u));
  }
  ctx.r3.s64 = 0;
}

// sub_82CC1538 (crackdown2_recomp.243.cpp:24782, 100L, 42 callers)
REX_HOOK_RAW(sub_82CC1538) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82CC1538(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t next_ref = LoadBE32(base + self + 40u) - 1u;
  StoreBE32(base + self + 40u, next_ref);
  if (next_ref != 0u) return;
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t parent = LoadBE32(base + self + 12u);
  if (parent != 0u) {
    ctx.r3.u64 = parent + 36u;
    ctx.r4.u64 = self + 4u;
    sub_82CC15E8(ctx, base);
    if (ctx.r3.s32 == 1) {
      ctx.r3.u64 = parent;
      sub_82CC1538(ctx, base);
    }
  } else {
    ctx.r3.u64 = LoadBE32(base + 0x832E1258u);
    ctx.r4.u64 = self;
    sub_82CBFD98(ctx, base);
  }
  const uint32_t vtbl = LoadBE32(base + self);
  const uint32_t mgr = LoadBE32(base + 0x83085B00u);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = self;
  sub_82CBCB20(ctx, base);
}

// sub_824E0F98 (crackdown2_recomp.59.cpp:6535, 146L, 42 callers)
REX_HOOK_RAW(sub_824E0F98) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_824E0F98(ctx, base);
    return;
  }
  uint32_t cur = ctx.r3.u32;
  const int32_t kind = ctx.r4.s32;
  const uint32_t key = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t map_off = static_cast<uint32_t>(kind + 3) * 12u;
  uint32_t head = 0u;
  for (;;) {
    ctx.r3.u64 = cur;
    ctx.r4.s64 = kind;
    ctx.r5.u64 = key;
    sub_823AC880(ctx, base);
    if (ctx.r3.u32 == 0u) {
      if (kind == 0) {
        ctx.r3.u64 = cur;
        ctx.r4.s64 = 0;
        ctx.r5.s64 = 208;
        sub_823AC880(ctx, base);
      } else if (kind == 1) {
        ctx.r3.u64 = cur;
        ctx.r4.s64 = 1;
        ctx.r5.s64 = 6802;
        sub_823AC880(ctx, base);
      }
    }
    const uint32_t map_ptr = static_cast<uint32_t>(cur + map_off);
    const uint32_t key_slot = frame.sp + 80u;
    const uint32_t it_slot = frame.sp + 84u;
    StoreBE32(base + key_slot, LoadBE32(base + ctx.r3.u32));
    ctx.r3.u64 = it_slot;
    ctx.r4.u64 = map_ptr;
    ctx.r5.u64 = key_slot;
    sub_821DA160(ctx, base);
    head = LoadBE32(base + map_ptr + 4u);
    const uint32_t node = LoadBE32(base + it_slot);
    if (node != head) {
      const uint32_t val_ptr = static_cast<uint32_t>(node + 16u);
      if (val_ptr != 0u && LoadBE32(base + val_ptr) != 0u) {
        ctx.r3.u64 = val_ptr;
        return;
      }
    }
    cur = LoadBE32(base + cur + 260u);
    if (cur == 0u) break;
  }
  const uint32_t iter = frame.sp + 80u;
  uint32_t n = LoadBE32(base + head);
  StoreBE32(base + iter, n);
  while (n != head) {
    if (LoadBE32(base + n + 16u) != 0u) {
      ctx.r3.u64 = n + 16u;
      return;
    }
    ctx.r3.u64 = iter;
    sub_827611E0(ctx, base);
    n = LoadBE32(base + iter);
  }
  ctx.r3.s64 = 0;
}

// sub_829589D8 (crackdown2_recomp.218.cpp:16158, 34L, 41 callers)
REX_HOOK_RAW(sub_829589D8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829589D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  __imp__RtlNtStatusToDosError(ctx, base);
  if (LoadBE32(base + ctx.r13.u32 + 336u) == 0u) {
    const uint32_t teb = LoadBE32(base + ctx.r13.u32 + 256u);
    StoreBE32(base + teb + 352u, ctx.r3.u32);
  }
}

// sub_82F1EB50 (crackdown2_recomp.18.cpp:31750, 37L, 41 callers)
REX_HOOK_RAW(sub_82F1EB50) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F1EB50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  sub_82F220A8(ctx, base);
  ctx.r3.u64 = (ctx.r3.u32 != 0u) ? (ctx.r3.u32 + 12u) : 0x8308CF04u;
}

// sub_82F22178 (crackdown2_recomp.229.cpp:30591, 40L, 41 callers)
REX_HOOK_RAW(sub_82F22178) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F22178(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  sub_82F220A8(ctx, base);
  const uint32_t p = ctx.r3.u32;
  if (p == 0u) {
    ctx.r3.s64 = 16;
    sub_82F1C800(ctx, base);
  }
  ctx.r3.u64 = p;
}

// sub_82DCCDE0 (crackdown2_recomp.16.cpp:30459, 44L, 41 callers)
REX_HOOK_RAW(sub_82DCCDE0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DCCDE0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = (ctx.r3.s32 == 2) ? static_cast<uint32_t>(self - 104u) : 0u;
}

// sub_82D9F3D8 (crackdown2_recomp.104.cpp:28399, 48L, 41 callers)
REX_HOOK_RAW(sub_82D9F3D8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82D9F3D8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t del = ctx.r4.u32 & 1u;
  ScopedFrame frame(ctx, base, 112u);
  sub_82DB4370(ctx, base);
  if (del != 0u) {
    ctx.r3.u64 = self;
    sub_82D988C0(ctx, base);
  }
  ctx.r3.u64 = self;
}

// ===== Part 3 (w16_p3.txt: 36 functions; skipped VMX sub_82655E10) =====

// sub_82E47210 (crackdown2_recomp.53.cpp:29117, 48L, 41 callers)
REX_HOOK_RAW(sub_82E47210) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82E47210(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  if (LoadBE8(base + self) >= 5u) {
    sub_82255748(ctx, base);
  }
  StoreBE32(base + self + 8u, val);
  StoreBE8(base + self, 4u);
}

// sub_82ECE288 (crackdown2_recomp.16.cpp:33060, 55L, 41 callers)
REX_HOOK_RAW(sub_82ECE288) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82ECE288(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  ctx.r4.u64 = ctx.r5.u32;
  sub_82ECE128(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r5.u64 = ctx.r3.u32;
  ctx.r4.u64 = a4;
  ctx.r3.u64 = self;
  sub_82ECE1A0(ctx, base);
}

// sub_824576B0 (crackdown2_recomp.170.cpp:6233, 88L, 41 callers)
REX_HOOK_RAW(sub_824576B0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_824576B0(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src_str = ctx.r4.u32;
  const uint32_t cstr = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t tmp = frame.sp + 80u;
  StoreBE32(base + tmp + 20u, 0u);
  StoreBE32(base + tmp + 24u, 7u);
  StoreBE16(base + tmp + 4u, 0u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = src_str;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  ctx.r3.u64 = cstr;
  sub_82F18020(ctx, base);
  ctx.r5.u64 = ctx.r3.u32;
  ctx.r4.u64 = cstr;
  ctx.r3.u64 = tmp;
  sub_8243F140(ctx, base);
  StoreBE32(base + dst + 24u, 7u);
  StoreBE32(base + dst + 20u, 0u);
  StoreBE16(base + dst + 4u, 0u);
  ctx.r4.u64 = ctx.r3.u32;
  ctx.r3.u64 = dst;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  if (LoadBE32(base + tmp + 24u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + tmp + 4u);
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = dst;
}

// sub_82C39B40 (crackdown2_recomp.92.cpp:24253, 93L, 41 callers)
REX_HOOK_RAW(sub_82C39B40) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82C39B40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t needle = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t cnt = LoadBE32(base + self + 36u);
  for (uint32_t i = 0u; i < cnt; ++i) {
    const uint32_t arr = LoadBE32(base + self + 32u);
    const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(arr + (i << 2)));
    const uint32_t vtbl = LoadBE32(base + elem);
    ctx.r3.u64 = elem;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 20u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    uint32_t cur = ctx.r3.u32;
    while (cur != 0u) {
      if (cur == needle) {
        const uint32_t out_arr = LoadBE32(base + self + 32u);
        ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(out_arr + (i << 2)));
        return;
      }
      cur = LoadBE32(base + cur + 268u);
    }
    if (i + 1u >= LoadBE32(base + self + 36u)) break;
  }
  ctx.r3.s64 = 0;
}

// sub_821E9910 (crackdown2_recomp.212.cpp:3, 123L, 41 callers)
REX_HOOK_RAW(sub_821E9910) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_821E9910(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t mgr = LoadBE32(base + 0x83801614u);
  ctx.r3.u64 = mgr;
  sub_822CA300(ctx, base);
  uint32_t target = 0u;
  if (ctx.r3.u32 != 0u && LoadBE32(base + ctx.r3.u32 + 588u) != 0u) {
    ctx.r3.u64 = mgr;
    sub_822CA300(ctx, base);
    if (ctx.r3.u32 != 0u) {
      target = LoadBE32(base + LoadBE32(base + ctx.r3.u32 + 588u) + 8u);
    } else {
      target = LoadBE32(base + 8u);
    }
  }
  if (target == 0u) {
    const int32_t diff = static_cast<int32_t>(LoadBE32(base + 0x8392BC28u) - LoadBE32(base + 0x8392BC24u));
    if (diff / 52 <= 0) {
      ctx.r3.s64 = -1;
      return;
    }
    ctx.r3.u64 = frame.sp + 80u;
    ctx.r4.u64 = LoadBE32(base + 0x8392BC24u);
    ctx.r5.s64 = 52;
    sub_8230D718(ctx, base);
    ctx.r3.u64 = LoadBE32(base + frame.sp + 84u);
    sub_823B3EC8(ctx, base);
    target = ctx.r3.u32;
    if (target == 0u) {
      ctx.r3.s64 = -1;
      return;
    }
  }
  const uint32_t vtbl = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 56u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_8293B300 (crackdown2_recomp.224.cpp:18005, 123L, 41 callers)
REX_HOOK_RAW(sub_8293B300) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8293B300(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t count = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 256u);
  const uint32_t info = frame.sp + 128u;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = info;
  sub_829443A8(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8211E854u;
  ctx.r5.u64 = info;
  sub_82945330(ctx, base);
  uint32_t s1 = LoadBE32(base + info + 8u);
  uint32_t s2 = 0x8201FDF0u;
  int32_t cmp;
  for (;;) {
    const uint32_t c1 = LoadBE8(base + s1);
    const uint32_t c2 = LoadBE8(base + s2);
    cmp = static_cast<int32_t>(c1 - c2);
    if (c1 == 0u || cmp != 0) break;
    ++s1;
    ++s2;
  }
  if (cmp == 0 && count - 1u == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0x8201FDD0u;
    ctx.r5.u64 = LoadBE32(base + info + 4u);
    ctx.r6.u64 = a5;
    sub_82939F58(ctx, base);
    return;
  }
  uint32_t field4 = LoadBE32(base + info + 4u);
  if (field4 == 0u) {
    field4 = 0x8216E274u;
    StoreBE32(base + info + 4u, field4);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8201FDB0u;
  ctx.r5.u64 = count;
  ctx.r6.u64 = field4;
  ctx.r7.u64 = a5;
  sub_82939F58(ctx, base);
}

// sub_82DB4B40 (crackdown2_recomp.84.cpp:28620, 137L, 41 callers)
REX_HOOK_RAW(sub_82DB4B40) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DB4B40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self) == 4u) {
    ctx.r3.u64 = LoadBE32(base + self + 8u);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  sub_822F52C8(ctx, base);
  ctx.fpscr.DisableFlushMode();
  const double d = ctx.f1.f64;
  const double lo = LoadBEF64(base + 0x82023950u);
  if (d == lo) {
    ctx.r3.s64 = 0;
    return;
  }
  uint64_t dbits;
  std::memcpy(&dbits, &d, sizeof(dbits));
  if ((dbits & 0xFFF0000000000000ULL) == 0x7FF0000000000000ULL) {
    ctx.r3.s64 = 0;
    return;
  }
  const double hi = LoadBEF64(base + 0x820C3C28u);
  if (d >= lo && d <= hi) {
    ctx.r3.u64 = PpcFctidzLow32(d);
    return;
  }
  ctx.f1.f64 = (d >= 0.0) ? d : -d;
  sub_82F17E40(ctx, base);
  ctx.fpscr.DisableFlushMode();
  ctx.f2.u64 = LoadBE64(base + 0x8205DC78u);
  sub_82F18B08(ctx, base);
  ctx.fpscr.DisableFlushMode();
  uint32_t rv = PpcFctidzLow32(ctx.f1.f64);
  if (d < lo) {
    ctx.r3.s64 = static_cast<int64_t>(-static_cast<uint64_t>(rv));
  } else {
    ctx.r3.u64 = rv;
  }
}

// sub_82DB41F0 (crackdown2_recomp.166.cpp:27197, 160L, 41 callers)
REX_HOOK_RAW(sub_82DB41F0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DB41F0(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 128u);
  if (obj != 0u) {
    const uint32_t sub = obj + 16u;
    const uint32_t vtbl = LoadBE32(base + sub);
    ctx.r3.u64 = sub;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (ctx.r3.s32 == 23) {
      StoreBE8(base + out, 8u);
      const uint32_t tmp = frame.sp + 80u;
      const uint32_t vtbl2 = LoadBE32(base + sub);
      ctx.r3.u64 = tmp;
      ctx.r4.u64 = sub;
      ctx.ctr.u64 = LoadBE32(base + vtbl2 + 48u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      const uint32_t ret = ctx.r3.u32;
      StoreBE8(base + out + 12u, 0u);
      const uint32_t p0 = LoadBE32(base + ret);
      StoreBE32(base + out + 4u, p0);
      if (p0 != 0u) {
        const uint32_t rc = (LoadBE32(base + p0 + 8u) + 1u) & 0x8FFFFFFFu;
        StoreBE32(base + p0 + 8u, rc);
      }
      StoreBE32(base + out + 8u, 0u);
      const uint32_t p1 = LoadBE32(base + ret + 4u);
      if (p1 != 0u) {
        ctx.r3.u64 = out + 4u;
        ctx.r4.u64 = p1;
        ctx.r5.u64 = LoadBE8(base + ret + 8u) & 1u;
        sub_82DD1278(ctx, base);
      }
      if ((LoadBE8(base + tmp + 8u) & 2u) == 0u) {
        const uint32_t t0 = LoadBE32(base + tmp);
        if (t0 != 0u) {
          ctx.r3.u64 = t0;
          sub_82D9FB58(ctx, base);
        }
      }
      const uint8_t f8 = LoadBE8(base + tmp + 8u);
      StoreBE32(base + tmp, 0u);
      if ((f8 & 1u) == 0u) {
        const uint32_t t1 = LoadBE32(base + tmp + 4u);
        if (t1 != 0u) {
          ctx.r3.u64 = t1;
          sub_82D9FB58(ctx, base);
        }
      }
      ctx.r3.u64 = out;
      return;
    }
  }
  StoreBE32(base + out + 4u, obj);
  StoreBE8(base + out, 6u);
  if (obj != 0u) {
    const uint32_t rc = (LoadBE32(base + obj + 8u) + 1u) & 0x8FFFFFFFu;
    StoreBE32(base + obj + 8u, rc);
  }
  ctx.r3.u64 = out;
}

// sub_82E199F0 (crackdown2_recomp.185.cpp:28784, 7L, 40 callers)
REX_HOOK_RAW(sub_82E199F0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82E199F0(ctx, base);
    return;
  }
  ctx.r4.s64 = 1;
  REX_MUSTTAIL return sub_82E19860(ctx, base);
}

// sub_82B3E558 (crackdown2_recomp.89.cpp:22489, 49L, 40 callers)
REX_HOOK_RAW(sub_82B3E558) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82B3E558(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  uint32_t prev_ptr = self + 12u;
  uint32_t cur = LoadBE32(base + prev_ptr);
  while (LoadBE32(base + cur) != target) {
    prev_ptr = cur + 8u;
    cur = LoadBE32(base + prev_ptr);
  }
  StoreBE32(base + prev_ptr, LoadBE32(base + cur + 8u));
  uint32_t link_ptr = target + 8u;
  uint32_t next = LoadBE32(base + link_ptr);
  while (cur != next) {
    link_ptr = LoadBE32(base + link_ptr) + 12u;
    next = LoadBE32(base + link_ptr);
  }
  StoreBE32(base + link_ptr, LoadBE32(base + cur + 12u));
}

// sub_82DBF140 (crackdown2_recomp.26.cpp:28539, 55L, 40 callers)
REX_HOOK_RAW(sub_82DBF140) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DBF140(ctx, base);
    return;
  }
  const uint32_t map = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t pair = frame.sp + 80u;
  StoreBE32(base + pair, key);
  StoreBE32(base + pair + 4u, val);
  uint32_t h = 5381u;
  for (uint32_t i = 4u; i-- > 0u;) {
    h = h * 0x0001003Fu + LoadBE8(base + static_cast<uint32_t>(key + i));
  }
  ctx.r4.u64 = map;
  ctx.r5.u64 = pair;
  ctx.r6.u64 = h;
  sub_82DBE900(ctx, base);
}

// sub_823A5020 (crackdown2_recomp.89.cpp:3838, 61L, 40 callers)
REX_HOOK_RAW(sub_823A5020) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823A5020(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 112u);
  sub_82DD0D58(ctx, base);
  StoreBE32(base + self + 48u, a5);
  StoreBE32(base + self + 0u, 0x820C5D90u);
  StoreBE32(base + self + 16u, 0x820C5CF0u);
  ctx.r3.u64 = LoadBE32(base + src);
  ctx.r4.s64 = 7;
  sub_82286958(ctx, base);
  ctx.r5.u64 = ctx.r3.u32;
  ctx.r4.u64 = src;
  ctx.r3.u64 = self + 16u;
  sub_82DA00B8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82416BD0 (crackdown2_recomp.156.cpp:4779, 63L, 40 callers)
REX_HOOK_RAW(sub_82416BD0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82416BD0(ctx, base);
    return;
  }
  // Remainder after rounding down to 4 bytes is always 0..3, so second srawi is 0.
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, self + 16u);
}

// sub_82398480 (crackdown2_recomp.120.cpp:3275, 67L, 40 callers)
REX_HOOK_RAW(sub_82398480) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82398480(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t count = ctx.r4.u32;
  if (count == 0u) return;
  ScopedFrame frame(ctx, base, 112u);
  do {
    ctx.r3.u64 = LoadBE32(base + self);
    sub_82DB4370(ctx, base);
    const uint32_t next = LoadBE32(base + self) - 16u;
    const uint32_t limit = LoadBE32(base + self + 4u);
    StoreBE32(base + self, next);
    if (next < limit) {
      ctx.r3.u64 = self;
      sub_82D9FF08(ctx, base);
    }
    --count;
  } while (count != 0u);
}

// sub_82CD99A0 (crackdown2_recomp.84.cpp:26222, 69L, 40 callers)
REX_HOOK_RAW(sub_82CD99A0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82CD99A0(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 112u);
  ctx.r3.u64 = LoadBE32(base + 0x832E129Cu) + 5672u;
  ctx.r4.u64 = key;
  sub_82CD9E28(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) return;
  ctx.r3.u64 = obj + 20u;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  sub_82CFD2C8(ctx, base);
  const uint32_t ret = ctx.r3.u32;
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = ret;
}

// sub_82DD1FD0 (crackdown2_recomp.72.cpp:28954, 71L, 40 callers)
REX_HOOK_RAW(sub_82DD1FD0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DD1FD0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + self + 8u);
  if (obj == 0u) {
    ctx.r3.u64 = LoadBE32(base + LoadBE32(base + self + 24u) + 116u);
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.s32 == 2) {
    const uint32_t p = LoadBE32(base + self + 8u);
    ctx.r3.u64 = (p != 0u) ? static_cast<uint32_t>(p - 104u) : 0u;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82AFCF88 (crackdown2_recomp.63.cpp:20152, 74L, 40 callers)
REX_HOOK_RAW(sub_82AFCF88) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82AFCF88(ctx, base);
    return;
  }
  const uint32_t mode = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 96u);
  ctx.r6.s64 = 1;
  ctx.r7.s64 = 1;
  sub_82AFCD60(ctx, base);
  if (mode == 228u) return;
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t orig = LoadBE32(base + ptr);
  const uint32_t b = (orig >> 5) & 0xFFu;
  const uint32_t s0 = (mode >> 5) & 6u;
  const uint32_t s1 = (mode >> 3) & 6u;
  const uint32_t s2 = (mode >> 1) & 6u;
  const uint32_t s3 = (mode << 1) & 6u;
  uint32_t t = (((b >> s0) & 3u) << 2) | ((b >> s1) & 3u);
  t = (t << 2) | ((b >> s2) & 3u);
  t = (t << 2) | ((b >> s3) & 3u);
  StoreBE32(base + ptr, (orig & 0xFFFFE01Fu) | ((t & 0xFFu) << 5));
}

// sub_82F089C0 (crackdown2_recomp.214.cpp:32349, 80L, 40 callers)
REX_HOOK_RAW(sub_82F089C0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F089C0(ctx, base);
    return;
  }
  const uint32_t arg = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  if (arg == 0u) {
    ctx.r3.u64 = 0x820D5BD0u;
    ctx.r4.u64 = 0x820D5C34u;
    ctx.r5.s64 = 154;
    ctx.r6.u64 = 0x820D5C50u;
    sub_82F13BB8(ctx, base);
  }
  if (LoadBE32(base + 0x837347B0u) != 0u) return;
  const uint32_t cb = LoadBE32(base + 0x837347C0u);
  ctx.r3.u64 = arg;
  if (cb != 0u) {
    ctx.ctr.u64 = cb;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  } else {
    sub_82F18740(ctx, base);
  }
}

// sub_82B33640 (crackdown2_recomp.231.cpp:21816, 92L, 40 callers)
REX_HOOK_RAW(sub_82B33640) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82B33640(ctx, base);
    return;
  }
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t list = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 128u);
  ctx.r3.u64 = mgr;
  ctx.r4.s64 = 110;
  ctx.r5.u64 = a6;
  ctx.r6.s64 = 4;
  sub_82A6ED98(ctx, base);
  ctx.r4.u64 = ctx.r3.u32;
  ctx.r3.u64 = mgr;
  ctx.r5.s64 = 35;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  ctx.r4.u64 = mgr;
  ctx.r5.u64 = a4;
  ctx.r6.s64 = 110;
  ctx.r7.u64 = a6;
  ctx.r8.u64 = a6;
  sub_82B32E58(ctx, base);
  if (list != 0u) {
    const uint32_t link = (node & 0xFFFFFFFEu) + 36u;
    const uint32_t old_head = LoadBE32(base + list);
    StoreBE32(base + link, old_head);
    const uint32_t old_aligned = LoadBE32(base + list) & 0xFFFFFFFEu;
    StoreBE32(base + old_aligned, static_cast<uint32_t>(link - 36u));
    StoreBE32(base + link + 4u, static_cast<uint32_t>(list - 36u) | 1u);
    StoreBE32(base + list, link + 4u);
  }
  ctx.r3.u64 = node;
}

// sub_82D1AD48 (crackdown2_recomp.194.cpp:26197, 94L, 40 callers)
REX_HOOK_RAW(sub_82D1AD48) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82D1AD48(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_rc = PpcAtomicAddBE32(base + self + 16u, 0xFFFFFFFFu) - 1u;
  if (new_rc != 0u) return;
  ScopedFrame frame(ctx, base, 112u);
  ctx.r3.u64 = self;
  sub_82D1ACB8(ctx, base);
  const uint32_t mgr = LoadBE32(base + 0x83085B00u);
  if (self == 0u) return;
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = self;
  sub_82CBCB20(ctx, base);
}

// sub_82E959E8 (crackdown2_recomp.5.cpp:29349, 129L, 40 callers)
REX_HOOK_RAW(sub_82E959E8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82E959E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t pair = frame.sp + 80u;
  StoreBE32(base + pair, val);
  StoreBE32(base + pair + 4u, 0u);
  const uint32_t pool = self + 356u;
  if (LoadBE32(base + out) == 0u) {
    ctx.r3.u64 = pool;
    ctx.r4.u64 = pair;
    sub_82E94E20(ctx, base);
    const uint32_t idx = LoadBE32(base + pool) - 1u;
    const uint32_t pg_off = (idx >> 8) & 0x00FFFFFCu;
    const uint32_t el_off = (idx << 3) & 0x00001FF8u;
    const uint32_t pg = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + pool + 12u) + pg_off));
    StoreBE32(base + out + 12u, 0xFFFFFFFFu);
    StoreBE32(base + out + 8u, 0xFFFFFFFFu);
    StoreBE32(base + out, static_cast<uint32_t>(pg + el_off));
  } else {
    const uint32_t cur_idx = LoadBE32(base + out + 4u);
    const uint32_t pg_off = (cur_idx >> 8) & 0x00FFFFFCu;
    const uint32_t el_off = (cur_idx << 3) & 0x00001FF8u;
    const uint32_t pg = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + self + 368u) + pg_off));
    const uint32_t elem = static_cast<uint32_t>(pg + el_off);
    if (LoadBE32(base + elem) == val) return;
    ctx.r3.u64 = pool;
    ctx.r4.u64 = pair;
    sub_82E94E20(ctx, base);
    const uint32_t idx = LoadBE32(base + pool) - 1u;
    const uint32_t n_pg_off = (idx >> 8) & 0x00FFFFFCu;
    const uint32_t n_el_off = (idx << 3) & 0x00001FF8u;
    const uint32_t n_pg = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + pool + 12u) + n_pg_off));
    StoreBE32(base + elem + 4u, static_cast<uint32_t>(n_pg + n_el_off));
    StoreBE32(base + out + 12u, LoadBE32(base + out + 8u));
    StoreBE32(base + out + 8u, LoadBE32(base + out + 4u));
  }
  StoreBE32(base + out + 4u, LoadBE32(base + pool) - 1u);
}

// sub_82EE7650 (crackdown2_recomp.187.cpp:31262, 129L, 40 callers)
REX_HOOK_RAW(sub_82EE7650) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82EE7650(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t off = ctx.r4.u32;
  uint32_t len = ctx.r5.u32;
  const uint32_t rhs = ctx.r6.u32;
  const uint32_t rhs_len = ctx.r7.u32;
  ScopedFrame frame(ctx, base, 128u);
  if (LoadBE32(base + self + 20u) < off) {
    sub_82F15FD0(ctx, base);
  }
  const uint32_t avail = LoadBE32(base + self + 20u) - off;
  if (avail < len) len = avail;
  const uint32_t n = (len < rhs_len) ? len : rhs_len;
  const uint32_t base_str = (LoadBE32(base + self + 24u) >= 16u)
                                ? LoadBE32(base + self + 4u)
                                : (self + 4u);
  uint32_t p1 = static_cast<uint32_t>(base_str + off);
  uint32_t p2 = rhs;
  int32_t diff = 0;
  if (n != 0u) {
    const uint32_t end = static_cast<uint32_t>(p1 + n);
    do {
      diff = static_cast<int32_t>(LoadBE8(base + p1)) - static_cast<int32_t>(LoadBE8(base + p2));
      if (diff != 0) break;
      ++p1;
      ++p2;
    } while (p1 != end);
  }
  if (diff == 0) {
    diff = (len < rhs_len) ? -1 : ((len > rhs_len) ? 1 : 0);
  }
  ctx.r3.s64 = diff;
}

// sub_82BCC520 (crackdown2_recomp.23.cpp:24380, 138L, 40 callers)
REX_HOOK_RAW(sub_82BCC520) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82BCC520(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t tls = LoadBE32(base + ctx.r13.u32);
  if (LoadBE32(base + tls + 12u) < LoadBE32(base + tls + 16u)) {
    const uint32_t cur = LoadBE32(base + tls + 12u);
    StoreBE32(base + cur, 0x820770D8u);
    StoreBE32(base + cur + 4u, static_cast<uint32_t>(REX_QUERY_TIMEBASE()));
    const uint32_t gptr = LoadBE32(base + 0x83083B68u);
    StoreBE32(base + cur + 8u, static_cast<uint32_t>(LoadBE64(base + gptr) >> 32));
    StoreBE32(base + tls + 12u, cur + 12u);
  }
  ctx.r3.u64 = LoadBE32(base + self + 128u);
  StoreBE32(base + self + 132u, 0u);
  sub_82BDCE60(ctx, base);
  if (LoadBE32(base + tls + 12u) < LoadBE32(base + tls + 16u)) {
    const uint32_t cur = LoadBE32(base + tls + 12u);
    StoreBE32(base + cur, 0x821149E0u);
    StoreBE32(base + cur + 4u, static_cast<uint32_t>(REX_QUERY_TIMEBASE()));
    const uint32_t gptr = LoadBE32(base + 0x83083B68u);
    StoreBE32(base + cur + 8u, static_cast<uint32_t>(LoadBE64(base + gptr) >> 32));
    StoreBE32(base + tls + 12u, cur + 12u);
  }
}

// sub_829CB160 (crackdown2_recomp.146.cpp:17812, 166L, 40 callers)
REX_HOOK_RAW(sub_829CB160) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829CB160(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const int32_t check_flag = ctx.r6.s32;
  const uint32_t a7 = ctx.r7.u32;
  ScopedFrame frame(ctx, base, 224u);
  const uint32_t sub = LoadBE32(base + self + 260u);
  const uint32_t cnt = LoadBE32(base + sub) & 0xFFFFFu;
  const uint32_t f12 = LoadBE32(base + sub + 12u);
  const uint32_t f16 = LoadBE32(base + sub + 16u);
  const uint32_t arr = frame.sp + 128u;
  ctx.r3.u64 = sub;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = arr;
  sub_829E3CC0(ctx, base);
  ctx.r3.u64 = LoadBE32(base + self + 260u);
  ctx.r4.s64 = 1;
  ctx.r5.u64 = arr + 4u;
  sub_829E3CC0(ctx, base);
  ctx.r3.u64 = LoadBE32(base + self + 260u);
  ctx.r4.s64 = 2;
  ctx.r5.u64 = arr + 8u;
  sub_829E3CC0(ctx, base);
  uint32_t found = 0u;
  if (check_flag != 0) {
    for (uint32_t i = 0u; i < 3u && found == 0u; ++i) {
      uint32_t p = LoadBE32(base + arr + (i << 2));
      if (p == 0u || cnt == 0u) continue;
      const uint32_t tbl = LoadBE32(base + self + 20u);
      for (uint32_t j = 0u; j < cnt; ++j) {
        const uint32_t idx = LoadBE32(base + p);
        const uint32_t row = LoadBE32(base + static_cast<uint32_t>(tbl + (idx << 2)));
        const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(row + (j << 7)));
        if ((flags & 0x01000000u) != 0u) {
          found = 1u;
          break;
        }
        p += 4u;
      }
    }
  }
  StoreBE32(base + frame.sp + 116u, found);
  StoreBE32(base + frame.sp + 124u, a7);
  StoreBE32(base + frame.sp + 108u, 0u);
  StoreBE32(base + frame.sp + 100u, 0u);
  StoreBE32(base + frame.sp + 92u, 0u);
  StoreBE32(base + frame.sp + 84u, cnt);
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = f16;
  ctx.r7.u64 = f12;
  ctx.r8.u64 = LoadBE32(base + arr);
  ctx.r9.u64 = LoadBE32(base + arr + 4u);
  ctx.r10.u64 = LoadBE32(base + arr + 8u);
  sub_829CAD00(ctx, base);
}

// sub_82D991B0 (crackdown2_recomp.56.cpp:29374, 7L, 39 callers)
REX_HOOK_RAW(sub_82D991B0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82D991B0(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 16u);
  REX_MUSTTAIL return sub_82D99110(ctx, base);
}

// sub_82D9A030 (crackdown2_recomp.101.cpp:27291, 9L, 39 callers)
REX_HOOK_RAW(sub_82D9A030) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82D9A030(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ctx.r4.u64 = self;
  ctx.r3.u64 = LoadBE32(base + self + 16u);
  REX_MUSTTAIL return sub_82D99EB0(ctx, base);
}

// sub_82A77780 (crackdown2_recomp.35.cpp:19987, 48L, 39 callers)
REX_HOOK_RAW(sub_82A77780) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A77780(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t sz = ctx.r5.u32;
  if (sz > 132u) {
    const uint32_t hdr = ptr - 12u;
    const uint32_t node = hdr & 0xFFFFFFFEu;
    const uint32_t next = LoadBE32(base + node + 4u) & 0xFFFFFFFEu;
    StoreBE32(base + next, LoadBE32(base + node));
    const uint32_t next2 = LoadBE32(base + node + 4u);
    const uint32_t prev = LoadBE32(base + node) & 0xFFFFFFFEu;
    StoreBE32(base + prev, next2);
    ctx.r3.u64 = hdr;
    ctx.r4.u64 = 0x618D0000u;
    REX_MUSTTAIL return sub_8264DEF8(ctx, base);
  }
  const uint32_t bkt_off = static_cast<uint32_t>((sz >> 2) - 1u) << 2;
  const uint32_t slot = static_cast<uint32_t>(self + 972u + bkt_off);
  StoreBE32(base + ptr, LoadBE32(base + slot));
  StoreBE32(base + slot, ptr);
}

// sub_82DB65C8 (crackdown2_recomp.25.cpp:28876, 55L, 39 callers)
REX_HOOK_RAW(sub_82DB65C8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DB65C8(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t raw = LoadBE32(base + ctx.r5.u32) & 0xFFFFFFFCu;
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = a4;
  ctx.r4.u64 = raw + 8u;
  ctx.r5.u64 = LoadBE32(base + raw) & 0x7FFFFFFFu;
  sub_8222B4E0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + out, obj);
  StoreBE32(base + obj + 8u, LoadBE32(base + obj + 8u) + 1u);
  ctx.r3.u64 = out;
}

// sub_82A01598 (crackdown2_recomp.66.cpp:19421, 61L, 39 callers)
REX_HOOK_RAW(sub_82A01598) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A01598(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t err = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 144u);
  if (err == 0u) {
    if (static_cast<int32_t>(LoadBE32(base + self + 72u)) == 0) {
      ctx.r5.s64 = 0;
      ctx.r6.u64 = 0x8204C640u;
      sub_82A01518(ctx, base);
    }
    StoreBE32(base + self + 72u, 1u);
    StoreBE32(base + self + 76u, 1u);
  }
  ctx.r3.u64 = err;
}

// sub_824AF7B0 (crackdown2_recomp.214.cpp:6518, 72L, 39 callers)
REX_HOOK_RAW(sub_824AF7B0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_824AF7B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  sub_824AF750(ctx, base);
  const uint32_t vtbl = LoadBE32(base + self);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    StoreBE8(base + self + 276u, 0u);
    ctx.r4.u64 = val;
  } else {
    StoreBE8(base + self + 276u, static_cast<uint8_t>(val));
    ctx.r4.s64 = 12;
  }
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 396u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_822F0668 (crackdown2_recomp.238.cpp:1853, 78L, 39 callers)
REX_HOOK_RAW(sub_822F0668) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_822F0668(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = LoadBE32(base + 0x83801614u);
  sub_822CA300(ctx, base);
  const uint32_t obj = (ctx.r3.u32 != 0u) ? LoadBE32(base + ctx.r3.u32 + 588u) : 0u;
  if (obj != 0u) {
    const uint32_t sub = LoadBE32(base + obj + 8u);
    const uint32_t vtbl = LoadBE32(base + sub);
    ctx.r3.u64 = sub;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 60u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      const uint32_t st = LoadBE32(base + obj + 12u);
      ctx.r3.s64 = (static_cast<int32_t>(LoadBE32(base + st + 596u)) != 1) ? 1 : 0;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_829E5070 (crackdown2_recomp.190.cpp:19452, 94L, 39 callers)
REX_HOOK_RAW(sub_829E5070) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829E5070(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 128u);
  ctx.r3.s64 = 116;
  sub_829E4340(ctx, base);
  uint32_t obj = 0u;
  if (ctx.r3.u32 != 0u) {
    sub_829E3C48(ctx, base);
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
  ctx.r7.s64 = 0;
  sub_829E43D8(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.u64 = obj;
    sub_82580578(ctx, base);
    ctx.r3.u64 = obj;
    sub_829E4398(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = obj;
  sub_829E4E60(ctx, base);
}

// sub_829E4E60 (crackdown2_recomp.114.cpp:16455, 124L, 39 callers)
REX_HOOK_RAW(sub_829E4E60) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829E4E60(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t cnt = LoadBE32(base + self + 12u);
  const uint32_t cap = LoadBE32(base + self + 36u);
  if (cnt == cap) {
    const uint32_t new_cap = (cap == 0u) ? 256u : (cap << 1);
    ctx.r3.u64 = new_cap << 2;
    ctx.r4.u64 = 0x24810000u;
    sub_8264DEF0(ctx, base);
    const uint32_t new_buf = ctx.r3.u32;
    if (new_buf == 0u) {
      if (item != 0u) {
        ctx.r3.u64 = item;
        sub_82580578(ctx, base);
        ctx.r3.u64 = item;
        sub_829E4398(ctx, base);
      }
      ctx.r3.s64 = -1;
      return;
    }
    const uint32_t cur_cnt = LoadBE32(base + self + 12u);
    ctx.r3.u64 = new_buf;
    ctx.r4.u64 = LoadBE32(base + self + 24u);
    ctx.r5.u64 = cur_cnt << 2;
    sub_82F1E480(ctx, base);
    const uint32_t cur_cnt2 = LoadBE32(base + self + 12u);
    ctx.r3.u64 = static_cast<uint32_t>(new_buf + (cur_cnt2 << 2));
    ctx.r4.s64 = 0;
    ctx.r5.u64 = static_cast<uint32_t>(new_cap - cur_cnt2) << 2;
    sub_82F21F60(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 24u);
    ctx.r4.u64 = 0x24810000u;
    sub_8264DEF8(ctx, base);
    StoreBE32(base + self + 24u, new_buf);
    StoreBE32(base + self + 36u, new_cap);
  }
  const uint32_t pos = LoadBE32(base + self + 12u);
  const uint32_t buf = LoadBE32(base + self + 24u);
  StoreBE32(base + static_cast<uint32_t>(buf + (pos << 2)), item);
  const uint32_t ret = LoadBE32(base + self + 12u);
  StoreBE32(base + self + 12u, ret + 1u);
  ctx.r3.u64 = ret;
}

// sub_82BFEC18 (crackdown2_recomp.10.cpp:23530, 11L, 38 callers)
REX_HOOK_RAW(sub_82BFEC18) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82BFEC18(ctx, base);
    return;
  }
  const uint32_t p = LoadBE32(base + ctx.r3.u32 + 48u);
  ctx.r3.u64 = LoadBE32(base + p + 28u) + 48u;
}

// sub_82D989D8 (crackdown2_recomp.131.cpp:28406, 21L, 38 callers)
REX_HOOK_RAW(sub_82D989D8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82D989D8(ctx, base);
    return;
  }
  const uint32_t h = ctx.r3.u32;
  const uint32_t tbl = LoadBE32(base + 0x832F4E9Cu);
  const uint32_t bucket = LoadBE32(base + static_cast<uint32_t>(tbl + ((h >> 17) & 0x7FF8u) + 4u));
  const uint32_t entry = LoadBE32(base + static_cast<uint32_t>(bucket + ((h >> 10) & 0x3FCu)));
  ctx.r3.u64 = LoadBE32(base + entry + 20u);
}

// sub_82F1CF50 (crackdown2_recomp.184.cpp:32759, 37L, 38 callers)
REX_HOOK_RAW(sub_82F1CF50) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F1CF50(ctx, base);
    return;
  }
  const uint32_t cs = ctx.r3.u32;
  if (cs >= 0x8308CB08u && cs <= 0x8308CD68u) {
    StoreBE32(base + cs + 12u, LoadBE32(base + cs + 12u) & ~0x8000u);
    ctx.r3.s64 = (static_cast<int32_t>(cs - 0x8308CB08u) >> 5) + 16;
    REX_MUSTTAIL return sub_82F2A138(ctx, base);
  }
  ctx.r3.u64 = cs + 32u;
  REX_MUSTTAIL return __imp__RtlLeaveCriticalSection(ctx, base);
}

// ===== Part 4 (w16_p4.txt: 35 functions; skipped VMX sub_82BE28B8, sub_823D0080) =====

// sub_8282E060 (crackdown2_recomp.212.cpp:11658, 44L, 38 callers)
REX_HOOK_RAW(sub_8282E060) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8282E060(ctx, base);
    return;
  }
  const uint32_t init = LoadBE32(base + 0x83A362F4u);
  if ((init & 1u) == 0u) {
    StoreBE32(base + 0x83A362F4u, init | 1u);
    StoreBE32(base + 0x83A362E8u, 14u);
    StoreBE32(base + 0x83A362ECu, 0u);
    StoreBE32(base + 0x83A362F0u, 0u);
  }
  ctx.r3.u64 = 0x83A362E8u;
}

// sub_82DC6600 (crackdown2_recomp.183.cpp:28506, 57L, 38 callers)
REX_HOOK_RAW(sub_82DC6600) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DC6600(ctx, base);
    return;
  }
  const uint32_t tbl_ptr = ctx.r3.u32;
  const uint32_t tbl = LoadBE32(base + tbl_ptr);
  if (tbl == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t key_obj = LoadBE32(base + ctx.r4.u32);
  const uint32_t mask = LoadBE32(base + tbl + 4u);
  ctx.r3.u64 = tbl_ptr;
  ctx.r5.u64 = LoadBE32(base + key_obj + 12u) & mask;
  sub_82E5D290(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(tbl + (ctx.r3.u32 << 4) + 12u);
}

// sub_82937FE0 (crackdown2_recomp.145.cpp:17043, 62L, 38 callers)
REX_HOOK_RAW(sub_82937FE0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82937FE0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  if (idx > -10000) {
    ctx.r3.u64 = static_cast<uint32_t>(LoadBE32(base + self + 8u) + (static_cast<uint32_t>(idx) << 3));
    return;
  }
  if (idx == -10001) {
    ctx.r3.u64 = self + 64u;
    return;
  }
  if (idx == -10000) {
    ctx.r3.u64 = LoadBE32(base + self + 16u) + 44u;
    return;
  }
  const uint32_t up = static_cast<uint32_t>(-10001) - static_cast<uint32_t>(idx);
  const uint32_t tbl = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + self + 12u) - 4u));
  if (static_cast<int32_t>(up) > static_cast<int32_t>(LoadBE8(base + tbl + 7u))) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(tbl + ((up + 1u) << 3));
}

// sub_82AF8528 (crackdown2_recomp.16.cpp:22346, 65L, 38 callers)
REX_HOOK_RAW(sub_82AF8528) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82AF8528(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t rem = ctx.r4.u32;
  while (rem != 0u) {
    const uint32_t blk = LoadBE32(base + self + 4u);
    const uint32_t cur = LoadBE32(base + self + 8u);
    const uint32_t avail = LoadBE32(base + blk + 8u) - cur;
    const uint32_t step = (rem < avail) ? rem : avail;
    const uint32_t next = cur + step;
    StoreBE32(base + self + 8u, next);
    if (next == LoadBE32(base + blk + 8u)) {
      const uint32_t nxt = LoadBE32(base + (blk & 0xFFFFFFFEu) + 4u);
      StoreBE32(base + self + 8u, 0u);
      StoreBE32(base + self + 4u, (nxt & 1u) ? 0u : nxt);
    }
    rem -= step;
  }
}

// sub_828DBFC0 (crackdown2_recomp.146.cpp:15507, 69L, 38 callers)
REX_HOOK_RAW(sub_828DBFC0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_828DBFC0(ctx, base);
    return;
  }
  const uint32_t bytes = ctx.r3.u32 << 2;
  ScopedFrame frame(ctx, base, 112u);
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 4;
  ctx.r4.u64 = bytes;
  sub_8264CF78(ctx, base);
  const uint32_t mem = ctx.r3.u32;
  sub_8264D4C8(ctx, base);
  const uint32_t tag = ctx.r3.u32;
  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = tag;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = bytes;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = mem;
}

// sub_828C97D0 (crackdown2_recomp.27.cpp:18436, 78L, 38 callers)
REX_HOOK_RAW(sub_828C97D0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_828C97D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t str = frame.sp + 112u;
  ctx.r3.u64 = str;
  ctx.r4.u64 = 0x82163E64u;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(0x83091C28u + (idx << 2)));
  sub_8264EDF8(ctx, base);
  const uint32_t s = ctx.r3.u32;
  const uint32_t cstr = (LoadBE32(base + s + 24u) >= 16u)
                            ? LoadBE32(base + s + 4u)
                            : (s + 4u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = cstr;
  ctx.r5.s64 = 1;
  ctx.r6.s64 = 0;
  sub_828F2D68(ctx, base);
  if (LoadBE32(base + str + 24u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + str + 4u);
    sub_8264DCF8(ctx, base);
  }
}

// sub_82F4B0C8 (crackdown2_recomp.30.cpp:30726, 78L, 38 callers)
REX_HOOK_RAW(sub_82F4B0C8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82F4B0C8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint8_t ch = static_cast<uint8_t>(ctx.r4.u32);
  const uint32_t buf = LoadBE32(base + self + 24u);
  const uint32_t ptr = LoadBE32(base + buf);
  StoreBE8(base + ptr, ch);
  const uint32_t ptr2 = LoadBE32(base + buf);
  const uint32_t rem = LoadBE32(base + buf + 4u) - 1u;
  StoreBE32(base + buf + 4u, rem);
  StoreBE32(base + buf, ptr2 + 1u);
  if (rem != 0u) return;
  ScopedFrame frame(ctx, base, 96u);
  ctx.ctr.u64 = LoadBE32(base + buf + 12u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) != 0u) return;
  const uint32_t err_obj = LoadBE32(base + self);
  StoreBE32(base + err_obj + 20u, 24u);
  const uint32_t err_obj2 = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + err_obj2);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82236D28 (crackdown2_recomp.99.cpp:580, 87L, 38 callers)
REX_HOOK_RAW(sub_82236D28) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82236D28(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t key = ctx.r4.s32;
  const float val = static_cast<float>(ctx.f1.f64);
  for (uint32_t i = 0u; i < 4u; ++i) {
    const uint32_t off = i * 208u;
    if (static_cast<int16_t>(LoadBE16(base + self + off + 376u)) == key) {
      ctx.fpscr.DisableFlushMode();
      StoreBEF32(base + self + off + 288u, val);
      return;
    }
  }
}

// sub_82DD00A0 (crackdown2_recomp.144.cpp:24923, 120L, 38 callers)
REX_HOOK_RAW(sub_82DD00A0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DD00A0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t obj = LoadBE32(base + self + 40u);
  StoreBE32(base + self, 0x820CD1E4u);
  const uint32_t sub = self + 16u;
  StoreBE32(base + sub, 0x820CB9B8u);
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    sub_82DCD630(ctx, base);
    ctx.r3.u64 = obj;
    sub_82D988C0(ctx, base);
  }
  const uint32_t holder = self + 28u;
  if ((LoadBE8(base + self + 36u) & 2u) == 0u) {
    const uint32_t p0 = LoadBE32(base + holder);
    if (p0 != 0u) {
      ctx.r3.u64 = p0;
      sub_82D9FB58(ctx, base);
    }
  }
  const uint8_t f8 = LoadBE8(base + holder + 8u);
  StoreBE32(base + holder, 0u);
  if ((f8 & 1u) == 0u) {
    const uint32_t p1 = LoadBE32(base + holder + 4u);
    if (p1 != 0u) {
      ctx.r3.u64 = p1;
      sub_82D9FB58(ctx, base);
    }
  }
  StoreBE32(base + holder + 4u, 0u);
  ctx.r3.u64 = self + 24u;
  sub_82DC1C20(ctx, base);
  StoreBE32(base + sub, 0x820C5B10u);
  const uint32_t p2 = LoadBE32(base + sub + 4u);
  if (p2 != 0u) {
    ctx.r3.u64 = p2;
    sub_82D9FB58(ctx, base);
  }
  StoreBE32(base + self, 0x820C3ADCu);
}

// sub_823E5720 (crackdown2_recomp.215.cpp:4089, 130L, 38 callers)
REX_HOOK_RAW(sub_823E5720) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823E5720(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 256u);
  const uint32_t sp = frame.sp;
  const uint32_t bits = LoadBE32(base + self + 12u) & LoadBE32(base + self + 8u);
  const uint32_t sbuf = sp + 80u;
  uint32_t msg;
  uint32_t exc;
  if ((bits & 4u) != 0u) {
    msg = 0x820FA968u;
    exc = sp + 112u;
  } else if ((bits & 2u) != 0u) {
    msg = 0x820FA980u;
    exc = sp + 160u;
  } else {
    msg = 0x820FA998u;
    exc = sp + 208u;
  }
  ctx.r3.u64 = sbuf;
  ctx.r4.u64 = msg;
  sub_823CD588(ctx, base);
  ctx.r3.u64 = exc;
  ctx.r4.u64 = sbuf;
  sub_823E5648(ctx, base);
  sub_823CDB90(ctx, base);
  StoreBE32(base + exc, 0x820FAA24u);
  ctx.r3.u64 = exc;
  sub_823CDA98(ctx, base);
  ctx.r3.u64 = sbuf;
  sub_823D0E80(ctx, base);
}

// sub_8282B588 (crackdown2_recomp.153.cpp:14672, 150L, 38 callers)
REX_HOOK_RAW(sub_8282B588) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8282B588(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r4.u32;
  const uint8_t b5 = static_cast<uint8_t>(ctx.r5.u32);
  ctx.fpscr.DisableFlushMode();
  const float val = static_cast<float>(ctx.f1.f64);
  uint32_t val_bits;
  std::memcpy(&val_bits, &val, sizeof(val_bits));
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t mgr = LoadBE32(base + 0x838015D8u);
  const uint32_t off = idx * 20u;
  if ((LoadBE8(base + mgr + 135u) & 2u) == 0u) {
    const uint32_t data = LoadBE32(base + mgr + 20u);
    const uint32_t wpos = LoadBE16(base + mgr + 128u);
    StoreBE32(base + static_cast<uint32_t>(data + wpos), val_bits);
    const uint16_t slot_off = LoadBE16(base + mgr + 130u);
    const uint32_t slot0 = static_cast<uint32_t>(LoadBE32(base + mgr + 48u) + off);
    StoreBE16(base + slot0 + 16u, slot_off);
    const uint32_t slot1 = static_cast<uint32_t>(LoadBE32(base + mgr + 48u) + off);
    StoreBE8(base + slot1 + 18u, b5);
    if (static_cast<int32_t>(idx + 1u) > static_cast<int32_t>(LoadBE16(base + mgr + 132u))) {
      StoreBE16(base + mgr + 132u, static_cast<uint16_t>(idx + 1u));
    }
    StoreBE16(base + mgr + 128u, static_cast<uint16_t>(LoadBE16(base + mgr + 128u) + 4u));
    StoreBE16(base + mgr + 130u, static_cast<uint16_t>(LoadBE16(base + mgr + 130u) + 4u));
  }
  const uint32_t slot = static_cast<uint32_t>(LoadBE32(base + mgr + 48u) + off);
  const uint32_t field_off = LoadBE16(base + slot + 16u);
  StoreBE32(base + static_cast<uint32_t>(LoadBE32(base + mgr + 20u) + field_off), val_bits);
  const uint32_t bidx = LoadBE8(base + mgr + 19u);
  const uint32_t slot2 = static_cast<uint32_t>(LoadBE32(base + mgr + 48u) + off);
  const uint32_t flag_addr = static_cast<uint32_t>(slot2 + bidx);
  const uint8_t flags = LoadBE8(base + flag_addr);
  if ((flags & 0x18u) != 0u) {
    StoreBE8(base + flag_addr, static_cast<uint8_t>(flags & 0xF7u));
    return;
  }
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = idx;
  ctx.r5.u64 = idx;
  sub_8282D620(ctx, base);
}

// sub_829B5978 (crackdown2_recomp.233.cpp:18346, 17L, 37 callers)
REX_HOOK_RAW(sub_829B5978) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_829B5978(ctx, base);
    return;
  }
  const uint32_t slot = LoadBE32(base + 0x83065FA0u);
  if (static_cast<int32_t>(slot) == -1) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = slot;
  REX_MUSTTAIL return __imp__KeTlsGetValue(ctx, base);
}

// sub_82E06AD0 (crackdown2_recomp.64.cpp:30289, 47L, 37 callers)
REX_HOOK_RAW(sub_82E06AD0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82E06AD0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t len = LoadBE32(base + self + 4u);
  if (len == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t ptr = LoadBE32(base + self);
  const uint32_t last = len - 1u;
  const uint32_t addr = (ptr != 0u && last < len) ? static_cast<uint32_t>(ptr + (last << 1)) : 0u;
  ctx.r3.u64 = (LoadBE16(base + addr) == 0u) ? 1u : 0u;
}

// sub_82D13728 (crackdown2_recomp.26.cpp:26700, 52L, 37 callers)
REX_HOOK_RAW(sub_82D13728) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82D13728(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 24u);
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = obj + 4u;
  sub_82D13AB8(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(ctx.r3.u32 + LoadBE32(base + obj));
}

// sub_823E4DC0 (crackdown2_recomp.78.cpp:3682, 61L, 37 callers)
REX_HOOK_RAW(sub_823E4DC0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823E4DC0(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + ctx.r4.u32);
  ScopedFrame frame(ctx, base, 112u);
  StoreBE32(base + out, obj);
  const uint32_t lock = frame.sp + 80u;
  ctx.r3.u64 = lock;
  ctx.r4.s64 = 0;
  sub_82F163C0(ctx, base);
  const uint32_t rc = LoadBE32(base + obj + 4u);
  if (rc < 0xFFFFFFFFu) {
    StoreBE32(base + obj + 4u, rc + 1u);
  }
  ctx.r3.u64 = lock;
  sub_82F16410(ctx, base);
  ctx.r3.u64 = out;
}

// sub_82BD2DC0 (crackdown2_recomp.43.cpp:24557, 64L, 37 callers)
REX_HOOK_RAW(sub_82BD2DC0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82BD2DC0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint8_t b5 = static_cast<uint8_t>(ctx.r5.u32);
  const uint8_t b6 = static_cast<uint8_t>(ctx.r6.u32);
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t target = LoadBE32(base + self + 8u);
  if (target != 0u && static_cast<int32_t>(LoadBE32(base + target + 136u)) != 0) {
    const uint32_t pkt = frame.sp + 80u;
    StoreBE32(base + pkt + 4u, self);
    StoreBE8(base + pkt + 8u, static_cast<uint8_t>(a4));
    StoreBE8(base + pkt + 9u, b5);
    StoreBE8(base + pkt + 10u, b6);
    StoreBE8(base + pkt + 0u, 4u);
    ctx.r3.u64 = target;
    ctx.r4.u64 = pkt;
    sub_82BCBC58(ctx, base);
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  sub_82BDF0E0(ctx, base);
}

// sub_82DBA9D8 (crackdown2_recomp.121.cpp:28784, 73L, 37 callers)
REX_HOOK_RAW(sub_82DBA9D8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DBA9D8(ctx, base);
    return;
  }
  const uint32_t lhs = ctx.r3.u32;
  const uint32_t rhs = ctx.r4.u32;
  const uint32_t by_ptr = ctx.r5.u32 & 0xFFu;
  if (by_ptr != 0u) {
    ctx.r3.u64 = (LoadBE32(base + rhs) == LoadBE32(base + lhs)) ? 1u : 0u;
    return;
  }
  ScopedFrame frame(ctx, base, 112u);
  const uint32_t r_obj = LoadBE32(base + rhs);
  if (LoadBE32(base + r_obj + 4u) == 0u) {
    ctx.r3.u64 = r_obj;
    sub_8235ADC0(ctx, base);
  }
  const uint32_t rv = LoadBE32(base + LoadBE32(base + rhs) + 4u);
  const uint32_t lv = LoadBE32(base + LoadBE32(base + lhs) + 4u);
  ctx.r3.u64 = (rv == lv) ? 1u : 0u;
}

// sub_82DB69F0 (crackdown2_recomp.81.cpp:25856, 74L, 37 callers)
REX_HOOK_RAW(sub_82DB69F0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DB69F0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t p16 = LoadBE32(base + self + 16u);
  const uint32_t rc16 = LoadBE32(base + p16 + 8u) - 1u;
  StoreBE32(base + p16 + 8u, rc16);
  if (rc16 == 0u) {
    ctx.r3.u64 = p16;
    sub_82229A88(ctx, base);
  }
  const uint32_t p12 = LoadBE32(base + self + 12u);
  const uint32_t rc12 = LoadBE32(base + p12 + 8u) - 1u;
  StoreBE32(base + p12 + 8u, rc12);
  if (rc12 == 0u) {
    ctx.r3.u64 = p12;
    sub_82229A88(ctx, base);
  }
  const uint32_t p8 = LoadBE32(base + self + 8u);
  const uint32_t rc8 = LoadBE32(base + p8 + 8u) - 1u;
  StoreBE32(base + p8 + 8u, rc8);
  if (rc8 == 0u) {
    ctx.r3.u64 = p8;
    sub_82229A88(ctx, base);
  }
}

// sub_82397260 (crackdown2_recomp.167.cpp:3892, 98L, 37 callers)
REX_HOOK_RAW(sub_82397260) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82397260(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t name = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 112u);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) + 1u);
  if (LoadBE8(base + name) == 0u) {
    name = 0x82159750u;
  }
  if (static_cast<int32_t>(LoadBE32(base + self + 8u)) != -1) {
    ctx.r3.u64 = self;
    sub_82390AA8(ctx, base);
  }
  const int32_t cnt = static_cast<int32_t>(LoadBE32(base + 0x8377DD1Cu));
  uint32_t id = 0xFFFFFFFFu;
  if (cnt > 0) {
    const uint32_t next_cnt = static_cast<uint32_t>(cnt - 1);
    StoreBE32(base + 0x8377DD1Cu, next_cnt);
    id = LoadBE32(base + static_cast<uint32_t>(0x837C0130u + (next_cnt << 2)));
  }
  StoreBE32(base + self + 8u, id);
  ctx.r3.u64 = id;
  ctx.r4.u64 = name;
  sub_82CD61C8(ctx, base);
  StoreBE64(base + self + 16u, 0ULL);
  StoreBE32(base + self + 24u, 0u);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
}

// sub_82514820 (crackdown2_recomp.25.cpp:7071, 110L, 37 callers)
REX_HOOK_RAW(sub_82514820) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82514820(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t key = ctx.r4.s32;
  ScopedFrame frame(ctx, base, 112u);
  ctx.fpscr.DisableFlushMode();
  float scale = LoadBEF32(base + 0x820F7680u);
  const bool match = (static_cast<int16_t>(LoadBE16(base + self + 1208u)) == key) ||
                     (static_cast<int16_t>(LoadBE16(base + self + 1416u)) == key);
  if (match) {
    ctx.r3.u64 = LoadBE32(base + self + 2080u);
    ctx.r4.s64 = 1;
    ctx.r5.s64 = key;
    sub_824E0F98(ctx, base);
    const uint32_t ptr = LoadBE32(base + ctx.r3.u32);
    ctx.r3.u64 = self;
    ctx.r4.s64 = key;
    sub_82246CD8(ctx, base);
    ctx.fpscr.DisableFlushMode();
    scale = static_cast<float>(static_cast<double>(scale) * static_cast<double>(LoadBEF32(base + ptr)));
  }
  ctx.fpscr.DisableFlushMode();
  ctx.f1.f64 = static_cast<double>(scale);
  ctx.r3.u64 = self;
  ctx.r4.s64 = key;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = 0;
  ctx.r8.s64 = 0;
  sub_8226B598(ctx, base);
}

// sub_823AC880 (crackdown2_recomp.12.cpp:3760, 113L, 37 callers)
REX_HOOK_RAW(sub_823AC880) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823AC880(ctx, base);
    return;
  }
  uint32_t cur = ctx.r3.u32;
  const int32_t kind = ctx.r4.s32;
  const int32_t key = ctx.r5.s32;
  const uint32_t bkt_off = ((static_cast<uint32_t>(key) / 200u) + 15u) << 2;
  const uint32_t map_off = static_cast<uint32_t>(kind + 3) * 12u;
  for (;;) {
    const uint32_t tbl = LoadBE32(base + static_cast<uint32_t>(cur + bkt_off));
    if (tbl != 0u) {
      const uint32_t map_ptr = static_cast<uint32_t>(tbl + map_off);
      const uint32_t head = LoadBE32(base + map_ptr + 4u);
      uint32_t res = head;
      uint32_t node = LoadBE32(base + head + 4u);
      while (LoadBE8(base + node + 25u) == 0u) {
        if (static_cast<int32_t>(LoadBE32(base + node + 12u)) < key) {
          node = LoadBE32(base + node + 8u);
        } else {
          res = node;
          node = LoadBE32(base + node);
        }
      }
      const uint32_t head2 = LoadBE32(base + map_ptr + 4u);
      const uint32_t pick = (res != head2 && key >= static_cast<int32_t>(LoadBE32(base + res + 12u)))
                                ? res
                                : head2;
      if (pick != head2) {
        const uint32_t val = static_cast<uint32_t>(pick + 16u);
        if (val != 0u) {
          ctx.r3.u64 = val;
          return;
        }
      }
    }
    cur = LoadBE32(base + cur + 260u);
    if (cur == 0u) {
      ctx.r3.s64 = 0;
      return;
    }
  }
}

// sub_82369320 (crackdown2_recomp.88.cpp:3032, 114L, 37 callers)
REX_HOOK_RAW(sub_82369320) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82369320(ctx, base);
    return;
  }
  const uint32_t off = ctx.r3.u32 << 4;
  const uint32_t target = ctx.r4.u32;
  ScopedFrame frame(ctx, base, 128u);
  const uint32_t tables[2] = {0x83A04188u, 0x83A042C8u};
  for (uint32_t t = 0u; t < 2u; ++t) {
    const uint32_t beg_addr = static_cast<uint32_t>(tables[t] + 4u + off);
    const uint32_t end_addr = static_cast<uint32_t>(tables[t] + 8u + off);
    uint32_t cur = LoadBE32(base + beg_addr);
    uint32_t end = LoadBE32(base + end_addr);
    while (cur != end) {
      const uint32_t elem = LoadBE32(base + cur);
      const uint32_t vtbl = LoadBE32(base + elem);
      ctx.r3.u64 = elem;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 28u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if (ctx.r3.u32 == target) {
        ctx.r3.u64 = LoadBE32(base + cur);
        return;
      }
      cur += 4u;
      end = LoadBE32(base + end_addr);
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82DA6620 (crackdown2_recomp.174.cpp:29775, 114L, 37 callers)
REX_HOOK_RAW(sub_82DA6620) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DA6620(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  const uint32_t p4 = LoadBE32(base + self + 4u);
  if (p4 != 0u) {
    ctx.r3.u64 = p4;
    ctx.r4.u64 = self;
    sub_82E01768(ctx, base);
  }
  const uint32_t p20 = LoadBE32(base + self + 20u);
  if (p20 != 0u) {
    ctx.r3.u64 = p20;
    sub_82DA1F60(ctx, base);
  }
  StoreBE32(base + self + 20u, 0u);
  const uint32_t p24 = LoadBE32(base + self + 24u);
  if (p24 != 0u) {
    ctx.r3.u64 = p24;
    sub_82DA1F60(ctx, base);
  }
  const uint32_t p20b = LoadBE32(base + self + 20u);
  if (p20b != 0u) {
    ctx.r3.u64 = p20b;
    sub_82DA1F60(ctx, base);
  }
  const uint32_t owner = LoadBE32(base + self + 12u) & 0xFFFFFFFCu;
  const uint32_t old_rc = PpcAtomicAddBE32(base + owner + 4u, 0xFFFFFFFFu);
  if (old_rc - 1u == 0u) {
    ctx.r3.u64 = owner;
    sub_82D988C0(ctx, base);
  }
}

// sub_82888600 (crackdown2_recomp.196.cpp:16278, 124L, 37 callers)
REX_HOOK_RAW(sub_82888600) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82888600(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ctx.fpscr.DisableFlushMode();
  const float f1 = static_cast<float>(ctx.f1.f64);
  ScopedFrame frame(ctx, base, 112u);
  const float zero = LoadBEF32(base + 0x820F7680u);
  StoreBEF32(base + self + 4u, zero);
  StoreBEF32(base + self + 8u, zero);
  StoreBE8(base + self + 20u, 0u);
  StoreBE8(base + self + 21u, 1u);
  StoreBEF32(base + self + 12u, LoadBEF32(base + 0x8208E84Cu));
  StoreBE8(base + self + 22u, 0u);
  StoreBEF32(base + self + 16u, zero);
  StoreBE8(base + self + 23u, 0u);
  StoreBE8(base + self + 24u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
  StoreBE32(base + self + 40u, 0u);
  StoreBE32(base + self + 0u, 0x821604A0u);
  ctx.r3.u64 = self + 44u;
  sub_822C4B30(ctx, base);
  ctx.r3.u64 = self + 296u;
  sub_822C4B30(ctx, base);
  ctx.fpscr.DisableFlushMode();
  StoreBEF32(base + self + 616u, f1);
  StoreBE8(base + self + 552u, 0u);
  StoreBE32(base + self + 564u, 0u);
  StoreBE8(base + self + 624u, 0u);
  StoreBEF32(base + self + 576u, LoadBEF32(base + 0x820008C4u));
  StoreBEF32(base + self + 580u, LoadBEF32(base + 0x820EAA48u));
  ctx.r3.u64 = self;
}

// sub_828FB7F8 (crackdown2_recomp.154.cpp:17100, 146L, 37 callers)
REX_HOOK_RAW(sub_828FB7F8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_828FB7F8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src_str = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 176u);
  StoreBE32(base + self + 4u, a5);
  StoreBE32(base + self + 8u, a6);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 0u, 0x8216B0E8u);
  StoreBE32(base + self + 16u, 2u);
  StoreBE32(base + self + 80u, 7u);
  StoreBE32(base + self + 76u, 0u);
  StoreBE16(base + self + 60u, 0u);
  const uint32_t tmp = frame.sp + 80u;
  StoreBE32(base + tmp + 24u, 7u);
  StoreBE32(base + tmp + 20u, 0u);
  StoreBE16(base + tmp + 4u, 0u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = src_str;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  ctx.r3.u64 = self + 56u;
  ctx.r4.u64 = tmp;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  if (LoadBE32(base + tmp + 24u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + tmp + 4u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + tmp + 24u, 7u);
  StoreBE32(base + tmp + 20u, 0u);
  StoreBE16(base + tmp + 4u, 0u);
  for (uint32_t i = 0u; i < 7u; ++i) {
    StoreBE32(base + self + 24u + i * 4u, 0u);
  }
  StoreBE32(base + self + 20u, 0xFFFFFFFFu);
  const uint32_t next_id = LoadBE32(base + 0x83801958u);
  StoreBE32(base + self + 52u, next_id);
  StoreBE32(base + 0x83801958u, next_id + 1u);
  if (LoadBE32(base + src_str + 24u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + src_str + 4u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + src_str + 24u, 7u);
  StoreBE32(base + src_str + 20u, 0u);
  StoreBE16(base + src_str + 4u, 0u);
  ctx.r3.u64 = self;
}

// sub_82847868 (crackdown2_recomp.67.cpp:15054, 154L, 37 callers)
REX_HOOK_RAW(sub_82847868) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82847868(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  const uint32_t src_beg = ctx.r5.u32;
  const uint32_t src_end = ctx.r6.u32;
  ScopedFrame frame(ctx, base, 144u);
  const uint32_t end = LoadBE32(base + vec);
  const uint32_t tail_len = end - dst;
  const uint32_t ins_len = src_end - src_beg;
  if (tail_len == 0u) {
    if (ins_len != 0u) {
      ctx.r3.u64 = end;
      ctx.r4.u64 = ins_len;
      ctx.r5.u64 = src_beg;
      ctx.r6.u64 = ins_len;
      sub_82F17B20(ctx, base);
    }
  } else if (ins_len < tail_len) {
    const uint32_t src_tail = end - ins_len;
    const uint32_t move_len = end - src_tail;
    if (move_len != 0u) {
      ctx.r3.u64 = end;
      ctx.r4.u64 = move_len;
      ctx.r5.u64 = src_tail;
      ctx.r6.u64 = move_len;
      sub_82F17B20(ctx, base);
    }
    const uint32_t cur_end = LoadBE32(base + vec);
    const uint32_t mid = cur_end - ins_len;
    const int32_t shift_len = static_cast<int32_t>(mid - dst);
    if (shift_len > 0) {
      ctx.r3.u64 = static_cast<uint32_t>(cur_end - static_cast<uint32_t>(shift_len));
      ctx.r4.u64 = static_cast<uint32_t>(shift_len);
      ctx.r5.u64 = dst;
      ctx.r6.u64 = static_cast<uint32_t>(shift_len);
      sub_82F17B20(ctx, base);
    }
    if (static_cast<int32_t>(ins_len) > 0) {
      ctx.r3.u64 = dst;
      ctx.r4.u64 = ins_len;
      ctx.r5.u64 = src_beg;
      ctx.r6.u64 = ins_len;
      sub_82F17B20(ctx, base);
    }
  } else {
    if (tail_len != 0u) {
      ctx.r3.u64 = static_cast<uint32_t>(static_cast<uint32_t>(end - tail_len) + ins_len);
      ctx.r4.u64 = tail_len;
      ctx.r5.u64 = dst;
      ctx.r6.u64 = tail_len;
      sub_82F17B20(ctx, base);
    }
    if (static_cast<int32_t>(tail_len) > 0) {
      ctx.r3.u64 = dst;
      ctx.r4.u64 = tail_len;
      ctx.r5.u64 = src_beg;
      ctx.r6.u64 = tail_len;
      sub_82F17B20(ctx, base);
    }
    const uint32_t src_rem_ptr = src_beg + tail_len;
    const uint32_t rem_len = src_end - src_rem_ptr;
    if (rem_len != 0u) {
      ctx.r3.u64 = LoadBE32(base + vec);
      ctx.r4.u64 = rem_len;
      ctx.r5.u64 = src_rem_ptr;
      ctx.r6.u64 = rem_len;
      sub_82F17B20(ctx, base);
    }
  }
  StoreBE32(base + vec, LoadBE32(base + vec) + ins_len);
}

// sub_82EC0638 (crackdown2_recomp.254.cpp:29322, 7L, 36 callers)
REX_HOOK_RAW(sub_82EC0638) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82EC0638(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 4u);
}

// sub_82BA5740 (crackdown2_recomp.64.cpp:24094, 33L, 36 callers)
REX_HOOK_RAW(sub_82BA5740) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82BA5740(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = LoadBE32(base + self + 8u);
  sub_82BA5690(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82ED9490 (crackdown2_recomp.84.cpp:31561, 39L, 36 callers)
REX_HOOK_RAW(sub_82ED9490) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82ED9490(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = LoadBE32(base + 0x833E395Cu);
  sub_82ED9E08(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.u64 = 0x820D3170u;
    sub_82EE6390(ctx, base);
  }
}

// sub_82ED94D0 (crackdown2_recomp.79.cpp:35454, 39L, 36 callers)
REX_HOOK_RAW(sub_82ED94D0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82ED94D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = LoadBE32(base + 0x833E395Cu);
  sub_82ED9EA0(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.u64 = 0x820D31D0u;
    sub_82EE6390(ctx, base);
  }
}

// sub_82DCFDB8 (crackdown2_recomp.16.cpp:30504, 46L, 36 callers)
REX_HOOK_RAW(sub_82DCFDB8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82DCFDB8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  ctx.r3.u64 = self + 24u;
  sub_82DC1C20(ctx, base);
  const uint32_t obj = LoadBE32(base + self + 40u);
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    sub_82DCD630(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 40u);
    sub_82D988C0(ctx, base);
  }
}

// sub_8281B258 (crackdown2_recomp.183.cpp:14652, 51L, 36 callers)
REX_HOOK_RAW(sub_8281B258) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_8281B258(ctx, base);
    return;
  }
  if (LoadBE8(base + 0x8392B960u) != 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ScopedFrame frame(ctx, base, 96u);
  sub_823AF860(ctx, base);
  ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0u) ? 1u : 0u;
}

// sub_823CF0A8 (crackdown2_recomp.89.cpp:4216, 56L, 36 callers)
REX_HOOK_RAW(sub_823CF0A8) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_823CF0A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  ScopedFrame frame(ctx, base, 96u);
  ctx.fpscr.DisableFlushMode();
  const float val = LoadBEF32(base + 0x820F8F6Cu);
  StoreBEF32(base + self + 0u, val);
  StoreBEF32(base + self + 4u, val);
  StoreBEF32(base + self + 8u, val);
  StoreBEF32(base + self + 12u, val);
  ctx.r4.s64 = 255;
  ctx.r5.s64 = 16;
  sub_82BA47E8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82A539D0 (crackdown2_recomp.156.cpp:19436, 58L, 36 callers)
REX_HOOK_RAW(sub_82A539D0) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_82A539D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (static_cast<int32_t>(LoadBE32(base + self + 144u)) < 0) return;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ScopedFrame frame(ctx, base, 160u);
  const uint32_t sp = frame.sp;
  ctx.r3.u64 = sp + 80u;
  ctx.r4.s64 = 32;
  ctx.r5.u64 = a4;
  sub_829B7AB0(ctx, base);
  ctx.r3.u64 = sp + 112u;
  ctx.r4.s64 = 8;
  ctx.r5.u64 = a5;
  sub_829B7AB0(ctx, base);
  ctx.r3.u64 = self + 56u;
  ctx.r4.u64 = sp + 80u;
  ctx.r5.u64 = self + 144u;
  sub_82A533E8(ctx, base);
}

// sub_821FAD38 (crackdown2_recomp.80.cpp:103, 64L, 36 callers)
REX_HOOK_RAW(sub_821FAD38) {
  if (!Wave16NativeHooksEnabled() || !base) {
    __imp__sub_821FAD38(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 26u) == 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  if (LoadBE32(base + 0x838016C8u) != 0u && LoadBE32(base + self + 12u) != 2u) {
    ctx.r3.s64 = 1;
    return;
  }
  if (LoadBE32(base + LoadBE32(base + 0x838016BCu) + 336u) != 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  if (LoadBE8(base + LoadBE32(base + 0x838016B0u) + 332u) != 0u &&
      LoadBE32(base + self + 12u) != 5u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}
