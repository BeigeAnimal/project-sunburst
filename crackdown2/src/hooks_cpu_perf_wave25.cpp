// Wave 25 native C++ replacements for Crackdown 2 recompiled functions.
// 180 clean hooks across crackdown2_recomp.*.cpp (<=200L, no VMX/varargs/trap/switch/EH/r13/mftb).
// Every hook is guarded by Wave25NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE25 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave25NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE25");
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

// ===== Wave 25 Part 1 (45 hooks) =====

// sub_82EC8B18 (crackdown2_recomp.3.cpp:29021, 50L, 8c/2u, dir, i64)
REX_HOOK_RAW(sub_82EC8B18) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82EC8B18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  constexpr uint32_t kLockObjAddr = 0x83A48380u;
  ctx.r3.u64 = LoadBE32(base + kLockObjAddr + 76u);
  sub_82ECBB70(ctx, base);
  ctx.r3.u64 = saved_r3;
  sub_82EC8020(ctx, base);
  ctx.r3.u64 = LoadBE32(base + kLockObjAddr + 76u);
  sub_82ECBBA8(ctx, base);
}

// sub_824288D0 (crackdown2_recomp.64.cpp:5522, 90L, 8c/1u, leaf, i64,carry)
REX_HOOK_RAW(sub_824288D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_824288D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r1 = ctx.r1.u32;
  uint32_t elem = self + 8u;
  for (uint32_t i = 0; i < 10u; ++i) {
    StoreBE32(base + (r1 - 16u), 0x82155680u);
    if (LoadBE32(base + elem + 4u) != 0u) {
      const uint32_t next = LoadBE32(base + elem);
      const uint32_t prev = LoadBE32(base + (elem - 4u));
      StoreBE32(base + next + 4u, prev);
      const uint32_t prev2 = LoadBE32(base + (elem - 4u));
      const uint32_t next2 = LoadBE32(base + elem);
      StoreBE32(base + prev2 + 8u, next2);
    }
    StoreBE32(base + elem + 4u, 0u);
    StoreBE32(base + elem + 8u, 0u);
    elem += 20u;
    StoreBE32(base + (r1 - 16u), 0x820F9A84u);
  }
  StoreBE32(base + self + 200u, 0u);
}

// sub_824383B0 (crackdown2_recomp.193.cpp:5508, 32L, 8c/1u, dir, i64)
REX_HOOK_RAW(sub_824383B0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_824383B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t saved_r3 = ctx.r3.u64;
  sub_82438348(ctx, base);
  ctx.r3.u64 = saved_r3;
}

// sub_826938B8 (crackdown2_recomp.235.cpp:12158, 76L, 8c/1u, dir, fp,i64)
REX_HOOK_RAW(sub_826938B8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826938B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t r3_ptr = ctx.r3.u32;
  const uint32_t r4_ptr = ctx.r4.u32;
  const uint64_t arg_r5 = ctx.r5.u64;
  const uint64_t arg_r6 = ctx.r6.u64;
  const uint32_t b0 = LoadBE32(base + r4_ptr);
  const uint32_t b1 = LoadBE32(base + r4_ptr + 4u);
  const uint32_t b2 = LoadBE32(base + r4_ptr + 8u);
  const uint32_t a0 = LoadBE32(base + r3_ptr);
  const uint32_t a1 = LoadBE32(base + r3_ptr + 4u);
  const uint32_t a2 = LoadBE32(base + r3_ptr + 8u);
  StoreBE32(base + frame.sp + 80u, b0);
  StoreBE32(base + frame.sp + 84u, b1);
  StoreBE32(base + frame.sp + 88u, b2);
  StoreBE32(base + frame.sp + 96u, a0);
  StoreBE32(base + frame.sp + 100u, a1);
  StoreBE32(base + frame.sp + 104u, a2);
  ctx.r3.u64 = frame.sp + 96u;
  ctx.r4.u64 = frame.sp + 80u;
  ctx.r5.s64 = -1;
  ctx.r6.u64 = arg_r5;
  ctx.r7.s64 = 0;
  ctx.r8.u64 = arg_r6;
  ctx.r9.s64 = 0;
  sub_822EE790(ctx, base);
}

// sub_8282CC98 (crackdown2_recomp.102.cpp:15186, 61L, 8c/1u, leaf, i64,carry)
REX_HOOK_RAW(sub_8282CC98) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8282CC98(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE8(base + self + 135u) & 0x2u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t r4_in = ctx.r4.u32;
  const uint32_t r5_in = ctx.r5.u32;
  const uint32_t out_ptr = ctx.r6.u32;
  const uint32_t old_16 = LoadBE32(base + self + 16u);
  StoreBE32(base + self + 16u, r4_in);
  const uint32_t new_tbl_off = (r4_in + 16u) << 2;
  const uint32_t base48 = LoadBE32(base + self + 48u);
  const uint32_t entry_off = (r5_in + (r5_in << 2)) << 2;
  const uint32_t old_tbl_off = (old_16 + 16u) << 2;
  const uint32_t table_ptr = LoadBE32(base + (new_tbl_off + self));
  StoreBE32(base + self + 20u, table_ptr);
  const uint32_t byte_off = LoadBE16(base + (entry_off + base48) + 16u);
  const uint32_t val = LoadBE32(base + (byte_off + table_ptr));
  StoreBE32(base + self + 16u, old_16);
  const uint32_t old_table_ptr = LoadBE32(base + (old_tbl_off + self));
  StoreBE32(base + out_ptr, val);
  StoreBE32(base + self + 20u, old_table_ptr);
  ctx.r3.s64 = 1;
}

// sub_82891270 (crackdown2_recomp.166.cpp:15852, 78L, 8c/1u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82891270) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82891270(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_f31 = ctx.f31.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg_r4 = ctx.r4.u64;
  const uint32_t obj10 = LoadBE32(base + self + 88u);
  StoreBE32(base + frame.sp + 80u, 0u);
  StoreBE32(base + frame.sp + 84u, 0u);
  const uint32_t sub_obj = LoadBE32(base + obj10 + 264u);
  if (sub_obj != 0u) {
    const uint32_t vtbl = LoadBE32(base + sub_obj);
    ctx.r3.u64 = sub_obj;
    ctx.r4.u64 = frame.sp + 80u;
    ctx.r5.u64 = arg_r4;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 68u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  const uint32_t flags = LoadBE32(base + frame.sp + 84u);
  const uint64_t result_bits = LoadBE64(base + frame.sp + 88u);
  if (((flags >> 6) & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 80u);
    ctx.r4.u64 = frame.sp + 80u;
    ctx.r5.u64 = LoadBE32(base + frame.sp + 88u);
    sub_82D9FE58(ctx, base);
  }
  ctx.f1.u64 = result_bits;
  ctx.f31.u64 = saved_f31;
}

// sub_8293FEC8 (crackdown2_recomp.40.cpp:14945, 59L, 8c/1u, dir, fp,i64)
REX_HOOK_RAW(sub_8293FEC8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8293FEC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const int32_t arg_r5_s32 = ctx.r5.s32;
  sub_82938F50(ctx, base);
  const int64_t val = static_cast<int64_t>(arg_r5_s32);
  StoreBE64(base + frame.sp + 80u, static_cast<uint64_t>(val));
  ctx.r3.u64 = saved_r3;
  ctx.f1.f64 = static_cast<double>(static_cast<float>(static_cast<double>(val)));
  sub_82938EC8(ctx, base);
  ctx.r3.u64 = saved_r3;
  ctx.r4.s64 = -3;
  sub_82939558(ctx, base);
}

// sub_829E8838 (crackdown2_recomp.240.cpp:19995, 57L, 8c/1u, leaf, i64,carry)
REX_HOOK_RAW(sub_829E8838) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_829E8838(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t off_a = ctx.r4.u32 << 2;
  const uint32_t off_b = ctx.r5.u32 << 2;
  uint32_t arr = LoadBE32(base + self + 20u);
  uint32_t ptr_b = LoadBE32(base + (arr + off_b));
  uint32_t ptr_a = LoadBE32(base + (arr + off_a));
  if (LoadBE32(base + ptr_a + 4u) != LoadBE32(base + ptr_b + 4u)) {
    ctx.r3.s64 = 0;
    return;
  }
  arr = LoadBE32(base + self + 20u);
  ptr_b = LoadBE32(base + (arr + off_b));
  ptr_a = LoadBE32(base + (arr + off_a));
  if (LoadBE32(base + ptr_a + 8u) != LoadBE32(base + ptr_b + 8u)) {
    ctx.r3.s64 = 0;
    return;
  }
  arr = LoadBE32(base + self + 20u);
  ptr_b = LoadBE32(base + (arr + off_b));
  ptr_a = LoadBE32(base + (arr + off_a));
  ctx.r3.s64 = (LoadBE32(base + ptr_a + 12u) == LoadBE32(base + ptr_b + 12u)) ? 1 : 0;
}

// sub_82B2B1F8 (crackdown2_recomp.73.cpp:22158, 61L, 8c/1u, dir+ind, bctrl,i64)
REX_HOOK_RAW(sub_82B2B1F8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82B2B1F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg_r4 = ctx.r4.u64;
  ctx.r3.u64 = LoadBE32(base + self + 2736u);
  sub_82B4FD00(ctx, base);
  const uint64_t ret_r3 = ctx.r3.u64;
  const uint32_t obj = LoadBE32(base + self + 1488u);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = arg_r4;
  ctx.r5.u64 = ret_r3;
  ctx.r6.u64 = frame.sp + 80u;
  ctx.r7.u64 = frame.sp + 84u;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 16u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = LoadBE32(base + frame.sp + 80u);
}

// sub_82CF24E0 (crackdown2_recomp.225.cpp:26606, 89L, 8c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82CF24E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82CF24E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  sub_82CF22A8(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u || idx > 3u) {
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t off;
  switch (idx) {
    case 0u:
      off = 20u;
      break;
    case 1u:
      off = 28u;
      break;
    case 2u:
      off = 24u;
      break;
    default:
      off = 32u;
      break;
  }
  const uint32_t ptr = LoadBE32(base + self + 32u);
  ctx.r3.u64 = LoadBE32(base + ptr + off);
}

// sub_82D768B8 (crackdown2_recomp.240.cpp:28389, 107L, 8c/1u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D768B8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82D768B8(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  uint32_t res = 0u;
  if (a < 1u) {
    res = 0x82D76190u;
  } else if (a == 1u) {
    if (b == 1u) {
      res = 0x82D75C18u;
    } else if (b == 2u) {
      res = 0x82D74E98u;
    } else if (b == 6u) {
      res = 0x82D752A8u;
    } else {
      res = 0x82D747C8u;
    }
  } else if (a < 7u) {
    res = 0x82D76190u;
  } else if (a == 7u) {
    if (b == 1u) {
      res = 0x82D73DD8u;
    } else if (b == 2u) {
      res = 0x82D74098u;
    } else if (b == 6u) {
      res = 0x82D74388u;
    } else {
      res = 0x82D73938u;
    }
  }
  ctx.r3.s64 = static_cast<int32_t>(res);
}

// sub_821FAEB0 (crackdown2_recomp.68.cpp:98, 71L, 7c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_821FAEB0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_821FAEB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  uint32_t child = LoadBE32(base + self + 84u);
  StoreBE32(base + self, 0x821674E0u);
  if (child != 0u) {
    ctx.r3.u64 = child;
    ctx.r4.s64 = 0;
    sub_828951A8(ctx, base);
    child = LoadBE32(base + self + 84u);
    if (child != 0u) {
      const uint32_t vtbl = LoadBE32(base + child);
      ctx.r3.u64 = child;
      ctx.r4.s64 = 1;
      ctx.ctr.u64 = LoadBE32(base + vtbl);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      StoreBE32(base + self + 84u, 0u);
    }
  }
  ctx.r3.u64 = saved_r3;
  sub_828D6CB0(ctx, base);
}

// sub_82212260 (crackdown2_recomp.142.cpp:269, 77L, 7c/7u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82212260) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82212260(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  if (target == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl1 = LoadBE32(base + target + 48u);
  ctx.r3.u64 = target + 48u;
  ctx.r4.u64 = LoadBE32(base + 0x83840E5Cu);
  ctx.ctr.u64 = LoadBE32(base + vtbl1 + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl2 = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.r4.u64 = LoadBE32(base + self + 304u);
  ctx.ctr.u64 = LoadBE32(base + vtbl2 + 1132u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82229440 (crackdown2_recomp.11.cpp:400, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82229440) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82229440(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82687FE8(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8225D5D8 (crackdown2_recomp.54.cpp:820, 87L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8225D5D8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8225D5D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuardAddr = 0x83A3EDF0u;
  constexpr uint32_t kPtrAddr = 0x83A3EDECu;
  const uint32_t guard = LoadBE32(base + kGuardAddr);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + kPtrAddr);
    return;
  }
  StoreBE32(base + kGuardAddr, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.s64 = 16010;
    ctx.r5.s64 = static_cast<int32_t>(0x820ED550u);
    ctx.r6.s64 = 2496;
    sub_8264A890(ctx, base);
    StoreBE32(base + kPtrAddr, ctx.r3.u32);
    return;
  }
  StoreBE32(base + kPtrAddr, 0u);
  ctx.r3.s64 = 0;
}

// sub_82296A48 (crackdown2_recomp.128.cpp:1281, 107L, 7c/7u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82296A48) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82296A48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg_r4 = ctx.r4.u64;
  const uint32_t base_arr = LoadBE32(base + self + 244u);
  const uint32_t idx = LoadBE32(base + 0x83800D28u);
  const uint32_t r30 = LoadBE32(base + (base_arr + idx * 800u) + 228u);
  if (r30 == 0u) {
    return;
  }
  StoreBE32(base + self + 708u, 0xFFFFFFFFu);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = self;
  ctx.r5.u64 = arg_r4;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1064u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint8_t b1 = LoadBE8(base + ctx.r3.u32 + 4u);
  if (b1 == 0xFFu) {
    return;
  }
  const uint32_t arr36 = LoadBE32(base + r30 + 36u);
  const uint8_t b2 = LoadBE8(base + (arr36 + static_cast<uint32_t>(b1) * 112u) + 110u);
  if (b2 == 0xFFu) {
    return;
  }
  const uint32_t item = arr36 + static_cast<uint32_t>(b2) * 112u;
  StoreBE32(base + frame.sp + 80u, LoadBE32(base + self + 244u));
  StoreBE32(base + self + 708u, static_cast<uint32_t>(LoadBE8(base + item + 108u)) - 2u);
  StoreBE8(base + frame.sp + 84u, LoadBE8(base + item + 104u));
  StoreBE64(base + self + 712u, LoadBE64(base + frame.sp + 80u));
}

// sub_822E9C18 (crackdown2_recomp.86.cpp:2038, 45L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_822E9C18) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_822E9C18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + self + 1468u);
  if (p == 0u || (p - 28u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t p2 = LoadBE32(base + self + 1468u);
  p2 = (p2 != 0u) ? (p2 - 28u) : 0u;
  ctx.r3.s64 = (LoadBE32(base + p2 + 2016u) == 3u) ? 1 : 0;
}

// sub_82318258 (crackdown2_recomp.152.cpp:2389, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82318258) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82318258(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8237A6A0(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_823BD430 (crackdown2_recomp.182.cpp:3766, 112L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_823BD430) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_823BD430(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t r1 = ctx.r1.u32;
  // subfic r11,r4,0 sets CA=(r4==0); subfe r8,r10,r10 yields ~r10+r10+CA = (r4==0 ? 0 : ~0).
  uint32_t target = (r4 != 0u) ? (r4 + 28u) : 0u;
  StoreBE32(base + (r1 - 4u), target);
  StoreBE32(base + (r1 - 16u), 0x82155680u);
  if (target != 0u) {
    StoreBE32(base + (r1 - 8u), target + 4u);
    const uint32_t tail = LoadBE32(base + target + 8u);
    StoreBE32(base + (r1 - 12u), tail);
    StoreBE32(base + target + 8u, r1 - 16u);
    const uint32_t tail_reloaded = LoadBE32(base + (r1 - 12u));
    StoreBE32(base + tail_reloaded + 8u, r1 - 16u);
    target = LoadBE32(base + (r1 - 4u));
  }
  const uint32_t node = self + 104u;
  if (LoadBE32(base + self + 116u) != 0u) {
    const uint32_t n = LoadBE32(base + node + 8u);
    const uint32_t p = LoadBE32(base + node + 4u);
    StoreBE32(base + n + 4u, p);
    const uint32_t n2 = LoadBE32(base + node + 8u);
    const uint32_t p2 = LoadBE32(base + node + 4u);
    StoreBE32(base + p2 + 8u, n2);
    target = LoadBE32(base + (r1 - 4u));
  }
  StoreBE32(base + node + 12u, target);
  if (target == 0u) {
    return;
  }
  StoreBE32(base + node + 8u, target + 4u);
  const uint32_t target_tail = LoadBE32(base + target + 8u);
  StoreBE32(base + node + 4u, target_tail);
  StoreBE32(base + target + 8u, node);
  const uint32_t node_prev = LoadBE32(base + node + 4u);
  StoreBE32(base + node_prev + 8u, node);
  if (LoadBE32(base + (r1 - 4u)) == 0u) {
    return;
  }
  const uint32_t tmp_n = LoadBE32(base + (r1 - 8u));
  const uint32_t tmp_p = LoadBE32(base + (r1 - 12u));
  StoreBE32(base + tmp_n + 4u, tmp_p);
  const uint32_t tmp_p2 = LoadBE32(base + (r1 - 12u));
  const uint32_t tmp_n2 = LoadBE32(base + (r1 - 8u));
  StoreBE32(base + tmp_p2 + 8u, tmp_n2);
}

// sub_82410990 (crackdown2_recomp.165.cpp:4043, 70L, 7c/7u, dir, fp,i64)
REX_HOOK_RAW(sub_82410990) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82410990(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  sub_822333C0(ctx, base);
  StoreBE32(base + self, 0x820FD808u);
  StoreBE32(base + self + 176u, LoadBE32(base + 0x830B129Cu));
  StoreBE32(base + self + 180u, LoadBE32(base + 0x830B129Cu));
  StoreBE8(base + self + 188u, 0u);
  StoreBE8(base + self + 189u, 1u);
  StoreBE8(base + self + 190u, 1u);
  StoreBE32(base + self + 184u, LoadBE32(base + 0x830B128Cu));
  ctx.r3.u64 = saved_r3;
}

// sub_82438760 (crackdown2_recomp.149.cpp:4612, 77L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82438760) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82438760(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t old_idx = LoadBE32(base + self + 20u);
  if (old_idx > r4) {
    return;
  }
  if (LoadBE32(base + self + 24u) == r4) {
    return;
  }
  ctx.r5.s64 = 1;
  sub_823A4350(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    return;
  }
  const uint32_t cap = LoadBE32(base + self + 24u);
  StoreBE32(base + self + 20u, old_idx);
  const uint32_t data = (cap >= 8u) ? LoadBE32(base + self + 4u) : (self + 4u);
  StoreBE16(base + (data + (old_idx << 1)), 0u);
}

// sub_82459568 (crackdown2_recomp.224.cpp:5782, 106L, 7c/7u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82459568) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82459568(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + self + 768u, 1u);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 148u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (LoadBE32(base + self + 580u) == 3u) {
    const uint32_t bits = LoadBE32(base + self + 900u);
    ctx.r3.u64 = saved_r3;
    ctx.r4.u64 = bits >> 31;
    ctx.r5.s64 = 1;
    sub_82459A60(ctx, base);
  }
  uint32_t head = LoadBE32(base + self + 884u);
  uint32_t node = LoadBE32(base + head);
  while (node != head) {
    ctx.r3.u64 = LoadBE32(base + node + 8u);
    sub_8288FCA0(ctx, base);
    ctx.r3.u64 = LoadBE32(base + node + 8u);
    sub_828DAAF0(ctx, base);
    head = LoadBE32(base + self + 884u);
    node = LoadBE32(base + node);
  }
  StoreBE8(base + self + 860u, 0u);
  StoreBE16(base + self + 862u, 0u);
  StoreBE32(base + self + 852u, LoadBE32(base + 0x820EA99Cu));
}

// sub_8248AA58 (crackdown2_recomp.104.cpp:5633, 51L, 7c/7u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_8248AA58) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8248AA58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 260u, LoadBE32(base + 0x820F7680u));
  sub_8248AC88(ctx, base);
  if (LoadBE32(base + self + 240u) != 3u) {
    StoreBE32(base + self + 240u, 3u);
  }
}

// sub_8248C3F0 (crackdown2_recomp.161.cpp:6605, 58L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8248C3F0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8248C3F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82528920(ctx, base);
  if (ctx.r3.s32 != 0) {
    sub_82528920(ctx, base);
    if (ctx.r3.s32 != 9) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  const uint32_t p1 = LoadBE32(base + 0x838009CCu);
  const uint32_t p2 = LoadBE32(base + p1 + 68u);
  if (p2 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 = (LoadBE32(base + p2 + 84u) < 3u) ? 1 : 0;
}

// sub_8254FF40 (crackdown2_recomp.248.cpp:8136, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8254FF40) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8254FF40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82338CE8(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8257B6D8 (crackdown2_recomp.50.cpp:9381, 89L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8257B6D8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8257B6D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const bool trigger =
      (static_cast<int32_t>(LoadBE32(base + LoadBE32(base + self + 304u) + 60u)) < 3) ||
      ((LoadBE8(base + LoadBE32(base + self + 108u) + 30u) & 0x40u) != 0u) ||
      ((LoadBE8(base + LoadBE32(base + self + 112u) + 30u) & 0x40u) != 0u) ||
      ((LoadBE8(base + LoadBE32(base + self + 116u) + 30u) & 0x40u) != 0u);
  if (trigger) {
    constexpr uint32_t kTargetObj = 0x830C3F8Cu;
    ctx.r3.s64 = static_cast<int32_t>(kTargetObj);
    sub_823ACE10(ctx, base);
    StoreBE8(base + kTargetObj + 26u, 33u);
    ctx.r3.u64 = saved_r3;
    sub_8257DB08(ctx, base);
  }
}

// sub_82585458 (crackdown2_recomp.160.cpp:7602, 90L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82585458) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82585458(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r1 = ctx.r1.u32;
  uint32_t elem = self + 80u;
  for (uint32_t i = 0; i < 20u; ++i) {
    StoreBE32(base + (r1 - 16u), 0x82155680u);
    if (LoadBE32(base + elem + 4u) != 0u) {
      const uint32_t next = LoadBE32(base + elem);
      const uint32_t prev = LoadBE32(base + (elem - 4u));
      StoreBE32(base + next + 4u, prev);
      const uint32_t prev2 = LoadBE32(base + (elem - 4u));
      const uint32_t next2 = LoadBE32(base + elem);
      StoreBE32(base + prev2 + 8u, next2);
    }
    StoreBE32(base + elem + 4u, 0u);
    elem += 16u;
    StoreBE32(base + (r1 - 16u), 0x820F9A84u);
  }
  StoreBE32(base + self + 68u, 0u);
}

// sub_82604C58 (crackdown2_recomp.228.cpp:10074, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82604C58) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82604C58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82604CA8(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_82606910 (crackdown2_recomp.36.cpp:9040, 64L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82606910) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82606910(ctx, base);
    return;
  }
  constexpr uint32_t kStateAddr = 0x8392A830u;
  constexpr uint32_t kCounterAddr = 0x83A0635Cu;
  const uint8_t flag = LoadBE8(base + kStateAddr + 4400u);
  const uint32_t obj = LoadBE32(base + kStateAddr + 4392u);
  uint32_t r4_val;
  if (flag != 0u) {
    if (obj != 0u) {
      r4_val = LoadBE8(base + obj + 42u);
      if (r4_val == 255u) {
        r4_val = 0u;
      }
    } else {
      r4_val = 0u;
    }
  } else {
    r4_val = (obj != 0u) ? LoadBE8(base + obj + 42u) : 255u;
  }
  const uint32_t hi = (r4_val << 16) & 0x00FF0000u;
  const uint32_t cur = LoadBE32(base + kCounterAddr);
  StoreBE32(base + kCounterAddr, cur + 1u);
  StoreBE16(base + kCounterAddr, 0u);
  const uint32_t lo = LoadBE32(base + kCounterAddr);
  ctx.r4.u64 = r4_val;
  ctx.r5.u64 = hi | lo;
  sub_82606980(ctx, base);
}

// sub_82608118 (crackdown2_recomp.251.cpp:9762, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82608118) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82608118(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82256348(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_82608930 (crackdown2_recomp.102.cpp:9470, 170L, 7c/7u, dir, fp,i64)
REX_HOOK_RAW(sub_82608930) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82608930(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  sub_8260A370(ctx, base);
  StoreBE32(base + self + 24u, 0x821327A4u);
  StoreBE32(base + self, 0x8211F278u);
  const uint32_t f0_bits = LoadBE32(base + 0x820EAA48u);
  StoreBE32(base + self + 868u, 0u);
  StoreBE32(base + self + 872u, 15u);
  StoreBE8(base + self + 852u, 0u);
  StoreBE32(base + self + 876u, 0u);
  const uint32_t f13_bits = LoadBE32(base + 0x820EA9B4u);
  const uint32_t f12_bits = LoadBE32(base + 0x820EBBDCu);
  const uint32_t f11_bits = LoadBE32(base + 0x820EA99Cu);
  StoreBE32(base + self + 880u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 888u, f13_bits);
  StoreBE32(base + self + 892u, f12_bits);
  StoreBE32(base + self + 884u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 896u, f11_bits);
  StoreBE32(base + self + 908u, LoadBE32(base + 0x831F4394u));
  StoreBE32(base + self + 912u, LoadBE32(base + 0x831F4394u));
  StoreBE32(base + self + 916u, LoadBE32(base + 0x831F4394u));
  StoreBE32(base + self + 920u, LoadBE32(base + 0x831F4394u));
  StoreBE32(base + self + 924u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 928u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 932u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 936u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 940u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 944u, LoadBE32(base + 0x831F4384u));
  StoreBE32(base + self + 948u, LoadBE32(base + 0x831F4384u));
  const uint32_t w952 = LoadBE32(base + 0x831F4384u);
  StoreBE32(base + self + 960u, f0_bits);
  StoreBE32(base + self + 964u, f0_bits);
  StoreBE32(base + self + 980u, 0u);
  StoreBE32(base + self + 968u, f0_bits);
  StoreBE32(base + self + 952u, w952);
  StoreBE32(base + self + 972u, f0_bits);
  StoreBE32(base + self + 976u, f0_bits);
  ctx.r3.u64 = saved_r3;
}

// sub_826097D0 (crackdown2_recomp.231.cpp:9106, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_826097D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826097D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_826096C0(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8260AE40 (crackdown2_recomp.168.cpp:9889, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8260AE40) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8260AE40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8260AED8(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8260B3E0 (crackdown2_recomp.100.cpp:9773, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8260B3E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8260B3E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8260B4B0(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8260BE18 (crackdown2_recomp.162.cpp:9499, 106L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8260BE18) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8260BE18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  const uint32_t p2812 = LoadBE32(base + self + 2812u);
  StoreBE32(base + self + 2800u, 0x82155680u);
  if (p2812 != 0u) {
    const uint32_t n = LoadBE32(base + self + 2808u);
    const uint32_t p = LoadBE32(base + self + 2804u);
    StoreBE32(base + n + 4u, p);
    const uint32_t p2 = LoadBE32(base + self + 2804u);
    const uint32_t n2 = LoadBE32(base + self + 2808u);
    StoreBE32(base + p2 + 8u, n2);
  }
  StoreBE32(base + self + 2800u, 0x820F9A84u);
  const uint32_t p2796 = LoadBE32(base + self + 2796u);
  StoreBE32(base + self + 2784u, 0x82155680u);
  if (p2796 != 0u) {
    const uint32_t n = LoadBE32(base + self + 2792u);
    const uint32_t p = LoadBE32(base + self + 2788u);
    StoreBE32(base + n + 4u, p);
    const uint32_t p2 = LoadBE32(base + self + 2788u);
    const uint32_t n2 = LoadBE32(base + self + 2792u);
    StoreBE32(base + p2 + 8u, n2);
  }
  StoreBE32(base + self + 2784u, 0x820F9A84u);
  ctx.r3.u64 = saved_r3;
  sub_8261A568(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8260DFF0 (crackdown2_recomp.129.cpp:10159, 88L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8260DFF0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8260DFF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  ctx.r3.u64 = self + 2816u;
  sub_827133D0(ctx, base);
  const uint32_t p2796 = LoadBE32(base + self + 2796u);
  StoreBE32(base + self + 2784u, 0x82155680u);
  if (p2796 != 0u) {
    const uint32_t n = LoadBE32(base + self + 2792u);
    const uint32_t p = LoadBE32(base + self + 2788u);
    StoreBE32(base + n + 4u, p);
    const uint32_t p2 = LoadBE32(base + self + 2788u);
    const uint32_t n2 = LoadBE32(base + self + 2792u);
    StoreBE32(base + p2 + 8u, n2);
  }
  StoreBE32(base + self + 2784u, 0x820F9A84u);
  ctx.r3.u64 = saved_r3;
  sub_8261A568(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8260FB40 (crackdown2_recomp.164.cpp:9944, 57L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8260FB40) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8260FB40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  ctx.r3.u64 = self + 2576u;
  sub_8260EF58(ctx, base);
  ctx.r3.u64 = saved_r3;
  sub_82256348(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_826108D8 (crackdown2_recomp.86.cpp:9472, 91L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_826108D8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826108D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  const uint32_t sub = self + 2576u;
  StoreBE32(base + sub, 0x82122728u);
  const uint32_t p2652 = LoadBE32(base + self + 2652u);
  StoreBE32(base + self + 2640u, 0x82155680u);
  if (p2652 != 0u) {
    const uint32_t n = LoadBE32(base + sub + 72u);
    const uint32_t p = LoadBE32(base + sub + 68u);
    StoreBE32(base + n + 4u, p);
    const uint32_t n2 = LoadBE32(base + sub + 72u);
    const uint32_t p2 = LoadBE32(base + sub + 68u);
    StoreBE32(base + p2 + 8u, n2);
  }
  StoreBE32(base + sub + 64u, 0x820F9A84u);
  ctx.r3.u64 = saved_r3;
  sub_82256348(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_82616730 (crackdown2_recomp.194.cpp:9972, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82616730) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82616730(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82616780(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_82617E68 (crackdown2_recomp.1.cpp:10042, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82617E68) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82617E68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_82617EB8(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8261A518 (crackdown2_recomp.206.cpp:9644, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8261A518) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8261A518(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8261A568(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8261D248 (crackdown2_recomp.123.cpp:10163, 87L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8261D248) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8261D248(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuardAddr = 0x83A3EDF8u;
  constexpr uint32_t kPtrAddr = 0x83A3EDF4u;
  const uint32_t guard = LoadBE32(base + kGuardAddr);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + kPtrAddr);
    return;
  }
  StoreBE32(base + kGuardAddr, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.s64 = 16011;
    ctx.r5.s64 = static_cast<int32_t>(0x820ED5FCu);
    ctx.r6.s64 = 2512;
    sub_8264A890(ctx, base);
    StoreBE32(base + kPtrAddr, ctx.r3.u32);
    return;
  }
  StoreBE32(base + kPtrAddr, 0u);
  ctx.r3.s64 = 0;
}

// sub_8261D3A0 (crackdown2_recomp.167.cpp:9845, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8261D3A0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8261D3A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8261D3F0(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8261E330 (crackdown2_recomp.84.cpp:9877, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8261E330) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8261E330(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8261E460(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// sub_8261FAF8 (crackdown2_recomp.168.cpp:10120, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8261FAF8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8261FAF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t saved_r3 = ctx.r3.u64;
  const uint32_t flags = ctx.r4.u32;
  sub_8261FB48(ctx, base);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = saved_r3;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// ===== Wave 25 Part 2 (45 hooks) =====

// sub_82621CB8 (crackdown2_recomp.172.cpp:10334, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82621CB8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82621CB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82621D08(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82622828 (crackdown2_recomp.59.cpp:9652, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82622828) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82622828(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82622878(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_826233D0 (crackdown2_recomp.162.cpp:9767, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_826233D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826233D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82623420(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82625648 (crackdown2_recomp.136.cpp:10324, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82625648) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82625648(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82625698(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_826274D0 (crackdown2_recomp.206.cpp:9846, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_826274D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826274D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82627778(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82629608 (crackdown2_recomp.70.cpp:9949, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82629608) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82629608(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82629658(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8262AAA8 (crackdown2_recomp.167.cpp:10043, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8262AAA8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8262AAA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_8262AAF8(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8262FD58 (crackdown2_recomp.210.cpp:9495, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8262FD58) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8262FD58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_8262FCB0(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82630FA0 (crackdown2_recomp.37.cpp:9590, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82630FA0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82630FA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82630FF0(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82631EC0 (crackdown2_recomp.66.cpp:9892, 53L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82631EC0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82631EC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  StoreBE32(base + frame.sp + 116u, self);
  StoreBE32(base + frame.sp + 124u, flags);
  ctx.r3.u64 = static_cast<uint32_t>(LoadBE32(base + frame.sp + 116u) + 2576u);
  sub_82631F18(ctx, base);
  ctx.r3.u64 = LoadBE32(base + frame.sp + 116u);
  sub_82256348(ctx, base);
  if ((LoadBE32(base + frame.sp + 124u) & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 116u);
    sub_82771620(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + frame.sp + 116u);
}

// sub_82634B98 (crackdown2_recomp.0.cpp:9057, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82634B98) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82634B98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_82634BE8(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_826357E0 (crackdown2_recomp.86.cpp:9930, 125L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_826357E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826357E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  uint32_t cur = self + 3548u;
  constexpr uint32_t kVtblA = 0x82155680u;
  constexpr uint32_t kVtblB = 0x820F9A84u;
  for (uint32_t i = 0; i < 32u; ++i) {
    cur -= 20u;
    const uint32_t flag = LoadBE32(base + cur + 4u);
    StoreBE32(base + static_cast<uint32_t>(cur - 8u), kVtblA);
    if (flag != 0) {
      uint32_t prev = LoadBE32(base + static_cast<uint32_t>(cur - 4u));
      uint32_t next = LoadBE32(base + cur);
      StoreBE32(base + next + 4u, prev);
      next = LoadBE32(base + cur);
      prev = LoadBE32(base + static_cast<uint32_t>(cur - 4u));
      StoreBE32(base + prev + 8u, next);
    }
    StoreBE32(base + static_cast<uint32_t>(cur - 8u), kVtblB);
  }
  const uint32_t list_flag = LoadBE32(base + self + 2716u);
  StoreBE32(base + self + 2704u, kVtblA);
  if (list_flag != 0) {
    uint32_t prev = LoadBE32(base + self + 2712u);
    uint32_t next = LoadBE32(base + self + 2708u);
    StoreBE32(base + next + 4u, prev);
    prev = LoadBE32(base + self + 2712u);
    next = LoadBE32(base + self + 2708u);
    StoreBE32(base + prev + 8u, next);
  }
  StoreBE32(base + self + 2704u, kVtblB);
  ctx.r3.u64 = static_cast<uint32_t>(self + 2592u);
  sub_8260EF58(ctx, base);
  ctx.r3.u64 = self;
  sub_82256348(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8263A8F0 (crackdown2_recomp.4.cpp:10346, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8263A8F0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8263A8F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_8263A940(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8263B3C0 (crackdown2_recomp.178.cpp:10347, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8263B3C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8263B3C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_8263B410(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_8263BCC0 (crackdown2_recomp.151.cpp:9821, 50L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8263BCC0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8263BCC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flags = ctx.r4.u32;
  sub_8263BD10(ctx, base);
  if ((flags & 1u) != 0) {
    ctx.r3.u64 = self;
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_826537D8 (crackdown2_recomp.80.cpp:10926, 80L, 7c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_826537D8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826537D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t ret = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t val = LoadBE32(base + 0x8383AB68u);
  StoreBE32(base + obj + 68u, arg5);
  StoreBE32(base + ret, val);
  if (arg5 != 0) {
    ctx.r3.u64 = obj;
    sub_82656300(ctx, base);
  }
  const uint32_t sub_vtbl = LoadBE32(base + obj + 24u);
  ctx.r3.u64 = static_cast<uint32_t>(obj + 24u);
  ctx.ctr.u64 = LoadBE32(base + sub_vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (static_cast<int32_t>(ctx.r3.u32) == 0) {
    const uint32_t obj_vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + obj_vtbl + 256u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = ret;
}

// sub_82653B30 (crackdown2_recomp.55.cpp:10795, 87L, 7c/7u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82653B30) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82653B30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE8(base + self + 121u) & 1u) == 0) {
    const uint32_t owner = LoadBE32(base + self + 68u);
    if (owner != 0) {
      const uint32_t vtbl = LoadBE32(base + self);
      ctx.r3.u64 = self;
      ctx.r4.u64 = owner;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 56u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    const uint32_t owner2 = LoadBE32(base + self + 68u);
    if (owner2 != 0 && (LoadBE8(base + owner2 + 68u) & 1u) == 0) {
      ctx.r3.s64 = 0;
      return;
    }
    StoreBE8(base + self + 121u, static_cast<uint8_t>(LoadBE8(base + self + 121u) | 1u));
  }
  ctx.r3.s64 = 1;
}

// sub_82683318 (crackdown2_recomp.23.cpp:11125, 87L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82683318) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82683318(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuardAddr = 0x83A3F7CCu;
  constexpr uint32_t kInstAddr = 0x83A3F7C8u;
  const uint32_t guard = LoadBE32(base + kGuardAddr);
  if ((guard & 1u) != 0) {
    ctx.r3.u64 = LoadBE32(base + kInstAddr);
    return;
  }
  StoreBE32(base + kGuardAddr, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.s64 = 1596;
    ctx.r5.u64 = 0x820EBB08u;
    ctx.r6.s64 = 592;
    sub_8264A890(ctx, base);
    StoreBE32(base + kInstAddr, ctx.r3.u32);
    return;
  }
  StoreBE32(base + kInstAddr, 0);
  ctx.r3.s64 = 0;
}

// sub_826B6F40 (crackdown2_recomp.156.cpp:10927, 57L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_826B6F40) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_826B6F40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_822CB330(ctx, base);
  const uint32_t p = LoadBE32(base + self + 68u);
  if (p != 0 && LoadBE8(base + p + 1192u) != 0) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 0;
    sub_826B6D60(ctx, base);
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    sub_826B6D60(ctx, base);
  }
}

// sub_82712860 (crackdown2_recomp.97.cpp:11761, 79L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82712860) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82712860(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t h = LoadBE32(base + self + 272u);
  StoreBE8(base + self + 292u, 0);
  if (h != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83800DD4u);
    ctx.r4.u64 = h;
    sub_82BCCF48(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 272u);
    sub_82BD2300(ctx, base);
    StoreBE32(base + self + 272u, 0);
  }
  if (static_cast<int32_t>(LoadBE32(base + self + 312u)) != -1) {
    const uint32_t inner = static_cast<uint32_t>(self + 304u);
    ctx.r3.u64 = inner;
    ctx.r4.s64 = 48;
    ctx.r5.s64 = 0;
    sub_822B3738(ctx, base);
    ctx.r3.u64 = inner;
    sub_82390AA8(ctx, base);
  }
}

// sub_82729060 (crackdown2_recomp.49.cpp:12868, 74L, 7c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82729060) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82729060(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE8(base + self + 528u) & 1u) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83801614u);
  ctx.r4.u64 = self;
  sub_822CA300(ctx, base);
  const uint32_t res = ctx.r3.u32;
  const uint32_t target = (res != 0) ? LoadBE32(base + res + 588u) : 0u;
  if (target == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t vtbl = LoadBE32(base + target);
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 224u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82735B48 (crackdown2_recomp.43.cpp:13698, 58L, 7c/7u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82735B48) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82735B48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  uint32_t cur = ctx.r3.u32;
  const uint32_t end = ctx.r4.u32;
  while (cur != end) {
    const uint32_t vtbl = LoadBE32(base + cur);
    ctx.r3.u64 = cur;
    ctx.r4.s64 = 0;
    ctx.ctr.u64 = LoadBE32(base + vtbl);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    cur += 16u;
  }
}

// sub_82832F98 (crackdown2_recomp.174.cpp:14665, 84L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82832F98) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82832F98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  constexpr uint32_t kDepthAddr = 0x838015E0u;
  const int32_t state = static_cast<int32_t>(LoadBE32(base + self + 8u));
  uint32_t depth = LoadBE32(base + kDepthAddr) + 1u;
  StoreBE32(base + kDepthAddr, depth);
  if (state != -1) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 36;
    ctx.r5.s64 = 0;
    sub_822B3738(ctx, base);
    if (LoadBE8(base + self + 196u) != 0) {
      ctx.r3.u64 = self;
      ctx.r4.s64 = 37;
      ctx.r5.s64 = 0;
      sub_822B3738(ctx, base);
      StoreBE8(base + self + 196u, 0);
    }
    ctx.r3.u64 = self;
    sub_82390AA8(ctx, base);
    depth = LoadBE32(base + kDepthAddr);
  }
  StoreBE32(base + kDepthAddr, depth - 1u);
}

// sub_8283E0E0 (crackdown2_recomp.32.cpp:17075, 152L, 7c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8283E0E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8283E0E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  sub_821E9848(ctx, base);
  uint32_t obj = ctx.r3.u32;
  if (obj == 0) {
    return;
  }
  const uint32_t sub = LoadBE32(base + self + 568u);
  if (LoadBE8(base + sub + 762u) != 0) {
    ctx.r3.u64 = self;
    sub_821E9848(ctx, base);
    if (ctx.r3.u32 == 0) {
      return;
    }
    ctx.r3.u64 = self;
    sub_821E9848(ctx, base);
    const uint32_t iface = static_cast<uint32_t>(ctx.r3.u32 + 48u);
    const uint32_t iface_vtbl = LoadBE32(base + iface);
    ctx.r3.u64 = iface;
    ctx.r4.u64 = LoadBE32(base + 0x83823C9Cu);
    ctx.ctr.u64 = LoadBE32(base + iface_vtbl + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0) {
      return;
    }
    ctx.r3.u64 = self;
    sub_821E9848(ctx, base);
    obj = ctx.r3.u32;
    if (obj == 0) {
      return;
    }
    const uint32_t self_vtbl = LoadBE32(base + self);
    ctx.r3.u64 = frame.sp + 80u;
    ctx.r4.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + self_vtbl + 184u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint32_t out_ptr = ctx.r3.u32;
    ctx.r3.u64 = obj;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = LoadBE32(base + out_ptr);
    sub_82538FE8(ctx, base);
    return;
  }
  const uint32_t self_vtbl = LoadBE32(base + self);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + self_vtbl + 184u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t obj_vtbl = LoadBE32(base + obj);
  const uint32_t val = LoadBE32(base + out_ptr);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + obj_vtbl + 380u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE32(base + ctx.r3.u32 + 100u, val);
}

// sub_8288FDB0 (crackdown2_recomp.86.cpp:15985, 113L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8288FDB0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8288FDB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  const uint64_t arg5 = ctx.r5.u64;
  StoreBE32(base + frame.sp + 132u, arg3);
  if (static_cast<int32_t>(arg3) == -1) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 = 12;
  ctx.r4.u64 = frame.sp + 132u;
  sub_82223708(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0) {
    if ((static_cast<uint32_t>(arg5) & 0xFFu) == 0) {
      ctx.r3.s64 = 0;
      return;
    }
    ctx.r3.s64 = 12;
    ctx.r4.u64 = frame.sp + 132u;
    sub_82887E20(ctx, base);
    if (ctx.r3.u32 != 0) {
      StoreBE8(base + ctx.r3.u32 + 892u, 1);
    }
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 = 896;
  sub_8264DDA0(ctx, base);
  uint32_t param4 = 0;
  if (ctx.r3.u32 != 0) {
    ctx.r4.u64 = LoadBE32(base + frame.sp + 132u);
    ctx.r5.u64 = arg4;
    ctx.r6.u64 = arg5;
    sub_8288C228(ctx, base);
    param4 = ctx.r3.u32;
  }
  ctx.r3.s64 = 12;
  ctx.r4.u64 = param4;
  sub_82887CB8(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_828AE5C0 (crackdown2_recomp.110.cpp:18023, 89L, 7c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_828AE5C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_828AE5C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + self);
  if (p0 != 0) {
    ctx.r3.u64 = p0;
    sub_82917D10(ctx, base);
    StoreBE32(base + self, 0);
  }
  const uint32_t p1 = LoadBE32(base + self + 4u);
  if (p1 != 0) {
    ctx.r3.u64 = p1;
    sub_82917D10(ctx, base);
    StoreBE32(base + self + 4u, 0);
  }
  const uint32_t p2 = LoadBE32(base + self + 8u);
  if (p2 != 0) {
    ctx.r3.u64 = p2;
    sub_82917D10(ctx, base);
    StoreBE32(base + self + 8u, 0);
  }
  const uint32_t p3 = LoadBE32(base + self + 12u);
  if (p3 != 0) {
    const uint32_t vtbl = LoadBE32(base + p3);
    ctx.r3.u64 = p3;
    ctx.r4.s64 = 1;
    ctx.ctr.u64 = LoadBE32(base + vtbl);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + self + 12u, 0);
  }
}

// sub_828F2F40 (crackdown2_recomp.179.cpp:16968, 62L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_828F2F40) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_828F2F40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t end0 = LoadBE32(base + self + 68u);
  const uint32_t beg0 = LoadBE32(base + self + 64u);
  const uint32_t count0 = PpcSraw(end0 - beg0, 2);
  if (count0 != 0) {
    const uint32_t end1 = LoadBE32(base + self + 68u);
    const uint32_t beg1 = LoadBE32(base + self + 64u);
    const uint32_t count1 = PpcSraw(end1 - beg1, 2);
    if (count1 > idx) {
      const uint32_t arr = LoadBE32(base + self + 64u);
      const uint32_t elem = LoadBE32(base + arr + ((idx << 2) & 0xFFFFFFFCu));
      if (elem != 0) {
        const uint32_t inner = LoadBE32(base + elem + 4u);
        const uint32_t target = LoadBE32(base + inner + 264u);
        if (target != 0) {
          const uint32_t vtbl = LoadBE32(base + target);
          ctx.r3.u64 = target;
          ctx.ctr.u64 = LoadBE32(base + vtbl + 40u);
          REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
          return;
        }
      }
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82902588 (crackdown2_recomp.216.cpp:17519, 62L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82902588) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82902588(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32;
  StoreBE32(base + frame.sp + 80u, self);
  StoreBE32(base + self, 0x8216BA88u);
  constexpr uint32_t kMgrSlot = 0x83A056ECu + 4u;
  uint32_t mgr;
  if ((flag & 0xFFu) != 0) {
    const uint32_t p = LoadBE32(base + kMgrSlot);
    mgr = LoadBE32(base + p);
  } else {
    mgr = LoadBE32(base + kMgrSlot);
  }
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = frame.sp + 80u;
  sub_82902DB0(ctx, base);
  ctx.r3.u64 = self;
}

// sub_8290DD48 (crackdown2_recomp.116.cpp:16036, 63L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_8290DD48) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8290DD48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + self + 8u);
  if (p != 0) {
    ctx.r3.u64 = p;
    sub_82EE6408(ctx, base);
    StoreBE32(base + self + 8u, 0);
  }
  StoreBE32(base + self + 4u, 0);
  StoreBE32(base + self + 12u, 0);
  StoreBE32(base + self + 16u, 0);
  StoreBE32(base + self + 20u, 600000u);
  StoreBE32(base + self + 24u, 300000u);
}

// sub_82915F78 (crackdown2_recomp.129.cpp:17868, 62L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82915F78) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82915F78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + self);
  const uint32_t sentinel = LoadBE32(base + 0x83A05C8Cu);
  if (node == sentinel || LoadBE32(base + node) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = self;
  ctx.r5.s64 = 0;
  sub_82F01460(ctx, base);
  ctx.r3.u64 = frame.sp + 80u;
  sub_82F01D90(ctx, base);
}

// sub_82939C30 (crackdown2_recomp.109.cpp:17859, 72L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82939C30) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82939C30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  const uint32_t buf = LoadBE32(base + self + 16u);
  if (LoadBE32(base + buf + 36u) >= LoadBE32(base + buf + 32u)) {
    sub_82947A98(ctx, base);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  sub_8294AC28(ctx, base);
  const uint32_t ret = ctx.r3.u32;
  const uint32_t cursor = LoadBE32(base + self + 8u);
  StoreBE32(base + cursor, 7u);
  StoreBE32(base + cursor + 4u, ret);
  StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
  ctx.r3.u64 = static_cast<uint32_t>(ret + 16u);
}

// sub_829535C0 (crackdown2_recomp.129.cpp:18543, 34L, 7c/7u, dir, i64)
REX_HOOK_RAW(sub_829535C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_829535C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  StoreBE32(base + frame.sp + 80u, 4u);
  StoreBE32(base + frame.sp + 84u, arg4);
  ctx.r3.u64 = self;
  ctx.r4.u64 = frame.sp + 80u;
  ctx.r5.u64 = frame.sp + 80u;
  sub_829534D0(ctx, base);
}

// sub_82953860 (crackdown2_recomp.122.cpp:18868, 18L, 7c/7u, dir, i64)
REX_HOOK_RAW(sub_82953860) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82953860(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint64_t r11 = (ctx.r5.u32 << 18) & 0xFFFC0000u;
  const uint32_t p = LoadBE32(base + self + 12u);
  const uint64_t r10 = r11 | ctx.r6.u64;
  const uint64_t r8 = (static_cast<uint32_t>(r10) << 6) & 0xFFFFFFC0u;
  ctx.r5.u64 = LoadBE32(base + p + 8u);
  ctx.r4.u64 = r8 | ctx.r4.u64;
  sub_82953748(ctx, base);
}

// sub_82955CE0 (crackdown2_recomp.145.cpp:17459, 10L, 7c/7u, dir, i64)
REX_HOOK_RAW(sub_82955CE0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82955CE0(ctx, base);
    return;
  }
  ctx.r9.u64 = ctx.r8.u64;
  ctx.r8.s64 = -1;
  sub_8295A030(ctx, base);
}

// sub_82958010 (crackdown2_recomp.102.cpp:18331, 102L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82958010) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82958010(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t handle = ctx.r3.u64;
  const uint32_t overlapped = ctx.r4.u32;
  const uint32_t out_bytes = ctx.r5.u32;
  const int32_t wait = ctx.r6.s32;
  if (LoadBE32(base + overlapped) == 259u) {
    if (wait != 0) {
      const uint32_t ev = LoadBE32(base + overlapped + 16u);
      ctx.r3.u64 = (ev != 0) ? static_cast<uint64_t>(ev) : handle;
      ctx.r4.s64 = -1;
      sub_82955CD8(ctx, base);
    } else {
      ctx.r3.s64 = 258;
    }
    if (ctx.r3.u32 == 258u) {
      ctx.r3.s64 = 996;
      sub_82959EA0(ctx, base);
      ctx.r3.s64 = 0;
      return;
    }
    if (ctx.r3.u32 != 0) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  StoreBE32(base + out_bytes, LoadBE32(base + overlapped + 4u));
  const uint32_t status = LoadBE32(base + overlapped);
  ctx.r3.u64 = status;
  if (static_cast<int32_t>(status) >= 0) {
    ctx.r3.s64 = 1;
    return;
  }
  sub_829589D8(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_829B6A28 (crackdown2_recomp.168.cpp:19428, 18L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_829B6A28) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_829B6A28(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, ctx.r4.u32);
  StoreBE32(base + self + 4u, 0);
  StoreBE32(base + self + 12u, static_cast<uint32_t>(self + 8u));
  StoreBE32(base + self + 8u, 0);
}

// sub_829B6A48 (crackdown2_recomp.209.cpp:19899, 14L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_829B6A48) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_829B6A48(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t v = LoadBE32(base + self + 4u) + 3u;
  ctx.r3.u64 = (v >> 2) + 2u;
}

// sub_829B6A60 (crackdown2_recomp.86.cpp:18714, 75L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_829B6A60) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_829B6A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + self + 8u);
  while (node != 0) {
    StoreBE32(base + self + 8u, LoadBE32(base + node + 16u));
    const uint32_t flags = LoadBE32(base + node + 8u);
    if ((flags & 8u) != 0 || (flags & 1u) == 0) {
      ctx.r3.u64 = LoadBE32(base + node);
      ctx.r4.u64 = 0x24810000u;
      sub_8264DEF8(ctx, base);
    }
    ctx.r3.u64 = node;
    ctx.r4.u64 = 0x24810000u;
    sub_8264DEF8(ctx, base);
    node = LoadBE32(base + self + 8u);
  }
}

// sub_829E3D18 (crackdown2_recomp.97.cpp:18277, 41L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_829E3D18) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_829E3D18(ctx, base);
    return;
  }
  const uint32_t val = LoadBE32(base + ctx.r3.u32);
  if ((val & 0xF0000000u) == 0x60000000u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t top12 = val & 0xFFF00000u;
  if (top12 == 0x50100000u || top12 == 0x50200000u || top12 == 0x50300000u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82A7B4C0 (crackdown2_recomp.248.cpp:20521, 51L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A7B4C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82A7B4C0(ctx, base);
    return;
  }
  uint64_t r3 = ctx.r3.u64;
  const uint32_t target = ctx.r4.u32;
  uint64_t tbl = (0x00008DA6ULL << 32) | 0x91691448ULL;
  const uint32_t sh = static_cast<uint32_t>(r3);
  tbl = PpcSrd(tbl, sh);
  tbl = PpcSrd(tbl, sh);
  tbl = PpcSrd(tbl, sh);
  const uint32_t pop = static_cast<uint32_t>(tbl) & 7u;
  if (pop <= target) {
    return;
  }
  uint32_t count = pop - target;
  while (count-- != 0) {
    const uint32_t val32 = static_cast<uint32_t>(r3);
    const uint32_t lz = (val32 == 0 ? 32u : static_cast<uint32_t>(__builtin_clz(val32)));
    const uint32_t bit = (32u - (lz + 1u)) & 31u;
    const uint32_t mask = 1u << bit;
    r3 -= mask;
  }
  ctx.r3.u64 = r3;
}

// sub_82B6F4D0 (crackdown2_recomp.180.cpp:22433, 21L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B6F4D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82B6F4D0(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t head = ctx.r4.u32;
  const uint32_t next = LoadBE32(base + head + 4u);
  StoreBE32(base + node + 4u, next);
  if (next != 0) {
    StoreBE32(base + next + 8u, node);
  }
  StoreBE32(base + node + 8u, head);
  StoreBE32(base + head + 4u, node);
}

// sub_82BCBD68 (crackdown2_recomp.188.cpp:23088, 69L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82BCBD68) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82BCBD68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out = ctx.r3.u32;
  const uint32_t self = ctx.r4.u32;
  const uint64_t arg5 = ctx.r5.u64;
  uint8_t flag;
  if (static_cast<int32_t>(LoadBE32(base + self + 136u)) != 0) {
    StoreBE8(base + frame.sp + 80u, 9u);
    StoreBE32(base + frame.sp + 84u, static_cast<uint32_t>(arg5));
    ctx.r3.u64 = LoadBE32(base + self + 128u);
    ctx.r4.u64 = frame.sp + 80u;
    sub_82BDCA28(ctx, base);
    flag = 0;
  } else {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg5;
    ctx.r5.s64 = 1;
    sub_82BDDA28(ctx, base);
    flag = 1;
  }
  StoreBE8(base + out, flag);
  ctx.r3.u64 = out;
}

// sub_82BDF088 (crackdown2_recomp.155.cpp:22379, 55L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82BDF088) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82BDF088(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a = ctx.r4.u32;
  const uint32_t b = ctx.r5.u32;
  const int32_t mode = static_cast<int32_t>(LoadBE32(base + self + 136u));
  const uint32_t val_a = LoadBE32(base + a + 84u);
  const uint32_t val_b = LoadBE32(base + b + 84u);
  if (mode != 0) {
    StoreBE8(base + frame.sp + 80u, 12u);
    StoreBE32(base + frame.sp + 84u, a);
    StoreBE32(base + frame.sp + 88u, b);
    ctx.r3.u64 = self;
    ctx.r4.u64 = frame.sp + 80u;
    ctx.r5.u64 = val_b;
    sub_82BCBC58(ctx, base);
  } else {
    ctx.r3.u64 = self;
    ctx.r4.u64 = val_a;
    ctx.r5.u64 = val_b;
    sub_82BDE2E0(ctx, base);
  }
}

// sub_82C3CEE8 (crackdown2_recomp.139.cpp:23865, 30L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_82C3CEE8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C3CEE8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x820806B8u);
  StoreBE32(base + self + 4u, 0);
  StoreBE32(base + self + 28u, 0);
  StoreBE32(base + self + 32u, 0);
  StoreBE32(base + self + 8u, 0);
  StoreBE32(base + self + 24u, 0);
  StoreBE32(base + self + 12u, 0);
  StoreBE32(base + self + 16u, 0);
  StoreBE32(base + self + 20u, 0);
}

// sub_82C42BC8 (crackdown2_recomp.20.cpp:26051, 55L, 7c/7u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82C42BC8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C42BC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t h = LoadBE32(base + self + 4u);
  StoreBE32(base + self, 0x820809FCu);
  if (h != 0) {
    ctx.r3.u64 = h;
    ctx.ctr.u64 = LoadBE32(base + 0x83084AACu);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  StoreBE32(base + self, 0x820FCCD8u);
}

// ===== Wave 25 Part 3 (45 hooks) =====

// sub_82C434C0 (crackdown2_recomp.85.cpp:24427, 39L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82C434C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C434C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self + 4u);
  const uint32_t sub = LoadBE32(base + self + 8u);
  const uint32_t limit = LoadBE32(base + sub + 24u);
  if (cur != limit) {
    ctx.r3.u64 = cur;
    sub_82C40410(ctx, base);
  }
  ctx.r3.s64 = 1;
}

// sub_82C61298 (crackdown2_recomp.222.cpp:25833, 39L, 7c/7u, leaf, fp,i64)
REX_HOOK_RAW(sub_82C61298) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C61298(ctx, base);
    return;
  }
  const double f1 = ctx.f1.f64;
  const double min_val = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (f1 < min_val) {
    return;
  }
  const double max_val = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  if (f1 > max_val) {
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const double scale = static_cast<double>(LoadBEF32(base + self + 60u));
  const double prod = static_cast<double>(static_cast<float>(scale * f1));
  StoreBEF32(base + self + 68u, static_cast<float>(f1));
  const double inv = static_cast<double>(static_cast<float>(max_val / prod));
  StoreBEF32(base + self + 256u, static_cast<float>(inv));
}

// sub_82C66230 (crackdown2_recomp.62.cpp:25498, 52L, 7c/7u, dir, i64)
REX_HOOK_RAW(sub_82C66230) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C66230(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  sub_82C66148(ctx, base);
  StoreBE32(base + self + 0u, 0x82081D14u);
  StoreBE32(base + self + 108u, 0u);
  StoreBE32(base + self + 104u, 0x820FCCD8u);
  StoreBE32(base + self + 112u, 0x820FCCD8u);
  StoreBE32(base + self + 116u, 0u);
  ctx.r3.u64 = self;
}

// sub_82CBC848 (crackdown2_recomp.201.cpp:23470, 10L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_82CBC848) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82CBC848(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE8(base + 0x832E123Cu);
}

// sub_82CC51B8 (crackdown2_recomp.147.cpp:25819, 8L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_82CC51B8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82CC51B8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 16u);
}

// sub_82CC5F68 (crackdown2_recomp.217.cpp:26190, 10L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_82CC5F68) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82CC5F68(ctx, base);
    return;
  }
  const uint32_t ptr = LoadBE32(base + ctx.r3.u32 + 160u);
  ctx.r3.u64 = LoadBE32(base + ptr + 4u);
}

// sub_82D11AC8 (crackdown2_recomp.4.cpp:27315, 97L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82D11AC8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82D11AC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  uint32_t cur = LoadBE32(base + vec + 0u);
  const uint32_t end = LoadBE32(base + vec + 4u);
  while (cur != end && LoadBE32(base + cur + 0u) != key) {
    cur += 8u;
  }
  const uint32_t found = (cur != end) ? (cur + 4u) : 0u;
  if (found != 0u) {
    ctx.r3.u64 = found;
    return;
  }
  ctx.r3.u64 = vec;
  ctx.r4.u64 = 0u;
  sub_82D2AD30(ctx, base);
  const uint32_t entry = ctx.r3.u32;
  if (entry != 0u) {
    StoreBE32(base + entry + 0u, key);
    ctx.r3.u64 = entry + 4u;
    return;
  }
  ctx.r3.u64 = 0u;
}

// sub_82D22AC8 (crackdown2_recomp.132.cpp:26374, 19L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D22AC8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82D22AC8(ctx, base);
    return;
  }
  const uint32_t ptr = LoadBE32(base + ctx.r3.u32 + 0u);
  ctx.r3.u64 = (ptr != 0u) ? LoadBE32(base + ptr + 12u) : 0u;
}

// sub_82D9AEC0 (crackdown2_recomp.157.cpp:26903, 70L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82D9AEC0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82D9AEC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint8_t alloc_flag = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  StoreBE32(base + self + 4u, 1u);
  StoreBE32(base + self + 0u, 0x82000B60u);
  uint32_t child = 0u;
  if (alloc_flag != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x832EBA64u);
    ctx.r4.s64 = 44;
    ctx.r5.s64 = 0;
    sub_82D983F8(ctx, base);
    if (ctx.r3.u32 != 0u) {
      sub_82D9AE70(ctx, base);
      child = ctx.r3.u32;
    }
  }
  StoreBE32(base + self + 8u, child);
  ctx.r3.u64 = self;
}

// sub_82DBB6C8 (crackdown2_recomp.5.cpp:27293, 88L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82DBB6C8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DBB6C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t allocator = ctx.r4.u32;
  const uint32_t count = ctx.r5.u32;
  uint32_t new_cap = 0u;
  if (count == 0u) {
    const uint32_t buf = LoadBE32(base + self + 0u);
    if (buf != 0u) {
      ctx.r3.u64 = buf;
      sub_82D988C0(ctx, base);
      StoreBE32(base + self + 0u, 0u);
    }
  } else {
    new_cap = (count + 3u) & 0xFFFFFFFCu;
    const uint32_t buf = LoadBE32(base + self + 0u);
    const uint32_t bytes = new_cap << 2;
    if (buf != 0u) {
      ctx.r3.u64 = buf;
      ctx.r4.u64 = bytes;
      sub_82246B20(ctx, base);
    } else {
      StoreBE32(base + frame.sp + 80u, 2u);
      ctx.r3.u64 = allocator;
      ctx.r4.u64 = bytes;
      ctx.r5.u64 = frame.sp + 80u;
      sub_82D98958(ctx, base);
    }
    StoreBE32(base + self + 0u, ctx.r3.u32);
  }
  StoreBE32(base + self + 8u, new_cap);
}

// sub_82DD7FA8 (crackdown2_recomp.192.cpp:28079, 66L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82DD7FA8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DD7FA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t del_flags = ctx.r4.u32;
  const uint32_t ref_obj = LoadBE32(base + self + 0u);
  if (ref_obj != 0u) {
    const uint32_t rc = LoadBE32(base + ref_obj + 0u) - 1u;
    StoreBE32(base + ref_obj + 0u, rc);
    if (rc == 0u) {
      ctx.r3.u64 = ref_obj;
      sub_82D988C0(ctx, base);
    }
  }
  if ((del_flags & 1u) != 0u) {
    ctx.r3.u64 = self;
    sub_82771620(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82DFBE98 (crackdown2_recomp.133.cpp:28622, 54L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82DFBE98) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DFBE98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + self + 16u);
  ctx.r4.u64 = LoadBE32(base + self + 20u);
  sub_82DF8BD8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + self + 16u);
  sub_82D988C0(ctx, base);
  const uint32_t sub = LoadBE32(base + self + 12u);
  if (sub != 0u) {
    ctx.r3.u64 = sub;
    sub_82D98D70(ctx, base);
  }
  ctx.r3.u64 = self;
  sub_82E7BE28(ctx, base);
}

// sub_82E0BA58 (crackdown2_recomp.140.cpp:29208, 55L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82E0BA58) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E0BA58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg;
  sub_82DFACC0(ctx, base);
  ctx.r4.u64 = arg;
  sub_82E06780(ctx, base);
  const uint32_t new_val = ctx.r3.u32;
  const uint32_t old_val = LoadBE32(base + self + 24u);
  ctx.r3.u64 = old_val;
  if (old_val != 0u) {
    sub_82D98D70(ctx, base);
  }
  StoreBE32(base + self + 24u, new_val);
}

// sub_82E2CCB0 (crackdown2_recomp.148.cpp:26577, 72L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82E2CCB0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E2CCB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82F1EB18(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + ctx.r3.u32 + 0u)) == 2) {
    ctx.r3.s64 = 4097;
    return;
  }
  sub_82F1EB18(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + ctx.r3.u32 + 0u)) == 13) {
    ctx.r3.s64 = 4098;
    return;
  }
  sub_82F1EB18(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + ctx.r3.u32 + 0u)) == 1) {
    ctx.r3.s64 = 4098;
    return;
  }
  sub_82F1EB18(ctx, base);
  const uint32_t d = LoadBE32(base + ctx.r3.u32 + 0u) - 28u;
  ctx.r3.s64 = (d == 0u) ? 4100 : 4099;
}

// sub_82E30AA8 (crackdown2_recomp.202.cpp:28344, 196L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82E30AA8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E30AA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  uint32_t s = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint8_t case_sensitive = static_cast<uint8_t>(ctx.r5.u32 & 0xFFu);
  const int8_t c0 = static_cast<int8_t>(LoadBE8(base + s + 0u));
  if (c0 >= 48 && c0 <= 57) {
    StoreBE32(base + frame.sp + 80u, 0u);
    ctx.r3.u64 = s;
    ctx.r4.u64 = frame.sp + 80u;
    ctx.r5.s64 = 10;
    sub_82F1F0E8(ctx, base);
    StoreBE32(base + out_ptr + 0u, LoadBE32(base + frame.sp + 80u));
    return;
  }
  if (c0 != 95) {
    ctx.r3.s64 = -1;
    return;
  }
  if (case_sensitive != 0u) {
    if (LoadBE8(base + s + 1u) != 108u ||
        LoadBE8(base + s + 2u) != 101u ||
        LoadBE8(base + s + 3u) != 118u ||
        LoadBE8(base + s + 4u) != 101u ||
        LoadBE8(base + s + 5u) != 108u) {
      ctx.r3.s64 = -1;
      return;
    }
  } else {
    const int8_t c1 = static_cast<int8_t>(LoadBE8(base + s + 1u));
    const int8_t c2 = static_cast<int8_t>(LoadBE8(base + s + 2u));
    const int8_t c3 = static_cast<int8_t>(LoadBE8(base + s + 3u));
    const int8_t c4 = static_cast<int8_t>(LoadBE8(base + s + 4u));
    const int8_t c5 = static_cast<int8_t>(LoadBE8(base + s + 5u));
    if ((c1 != 108 && c1 != 76) ||
        (c2 != 101 && c2 != 69) ||
        (c3 != 118 && c3 != 86) ||
        (c4 != 101 && c4 != 69) ||
        (c5 != 108 && c5 != 76)) {
      ctx.r3.s64 = -1;
      return;
    }
  }
  s += 6u;
  const int8_t c6 = static_cast<int8_t>(LoadBE8(base + s + 0u));
  if (c6 < 48 || c6 > 57) {
    ctx.r3.s64 = -1;
    return;
  }
  StoreBE32(base + frame.sp + 84u, 0u);
  ctx.r3.u64 = s;
  ctx.r4.u64 = frame.sp + 84u;
  ctx.r5.s64 = 10;
  sub_82F1F0E8(ctx, base);
  StoreBE32(base + out_ptr + 0u, LoadBE32(base + frame.sp + 84u));
}

// sub_82E31F90 (crackdown2_recomp.10.cpp:28783, 75L, 7c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82E31F90) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E31F90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_obj = ctx.r4.u32;
  if (LoadBE32(base + self + 104u) != 0u) {
    const uint32_t inner = LoadBE32(base + self + 108u);
    const uint32_t vtbl = LoadBE32(base + inner + 0u);
    ctx.r3.u64 = inner;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 48u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint32_t res = ctx.r3.u32;
    ctx.r3.u64 = out_obj;
    ctx.r4.u64 = res;
    sub_82D9DE80(ctx, base);
    ctx.r3.u64 = out_obj;
    sub_823770C8(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      ctx.r3.s64 = 1;
      return;
    }
  }
  ctx.r3.u64 = out_obj;
  sub_82D9E440(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82EA15C8 (crackdown2_recomp.232.cpp:31673, 70L, 7c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82EA15C8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82EA15C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  StoreBE32(base + frame.sp + 140u, key);
  const uint32_t count = LoadBE32(base + self + 4u);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = count;
  ctx.r6.u64 = frame.sp + 140u;
  ctx.r7.u64 = 0x82EA1270u;
  sub_82EA1298(ctx, base);
  const uint32_t idx = ctx.r3.u32;
  if (idx < LoadBE32(base + self + 4u)) {
    const uint32_t arr = LoadBE32(base + self + 0u);
    const uint32_t elem = arr + idx * 40u;
    if (LoadBE32(base + elem + 20u) == key) {
      ctx.r3.u64 = elem;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82ECFCE8 (crackdown2_recomp.29.cpp:30331, 30L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82ECFCE8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82ECFCE8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u || static_cast<int32_t>(LoadBE32(base + obj + 4744u)) != 2) {
    ctx.r3.s64 = -1;
    return;
  }
  StoreBE32(base + 0x833BAB98u, obj);
  ctx.r3.s64 = 0;
}

// sub_82ED4DF0 (crackdown2_recomp.114.cpp:28456, 37L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82ED4DF0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82ED4DF0(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  const uint32_t b0 = LoadBE8(base + p + 0u);
  const uint32_t b1 = LoadBE8(base + p + 1u);
  const uint32_t b2 = LoadBE8(base + p + 2u);
  const uint32_t id24 = (b0 << 16) | (b1 << 8) | b2;
  if (id24 != 1u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t b3 = LoadBE8(base + p + 3u);
  ctx.r3.u64 = LoadBE8(base + 0x820D2AD0u + b3);
}

// sub_82F03138 (crackdown2_recomp.15.cpp:32092, 79L, 7c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82F03138) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82F03138(ctx, base);
    return;
  }
  const uint32_t it = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + it + 0u);
  if (LoadBE8(base + node + 33u) != 0u) {
    return;
  }
  uint32_t right = LoadBE32(base + node + 8u);
  if (LoadBE8(base + right + 33u) == 0u) {
    uint32_t cur = LoadBE32(base + right + 0u);
    while (LoadBE8(base + cur + 33u) == 0u) {
      right = cur;
      cur = LoadBE32(base + cur + 0u);
    }
    StoreBE32(base + it + 0u, right);
    return;
  }
  uint32_t parent = LoadBE32(base + node + 4u);
  while (LoadBE8(base + parent + 33u) == 0u) {
    if (LoadBE32(base + it + 0u) != LoadBE32(base + parent + 8u)) {
      break;
    }
    StoreBE32(base + it + 0u, parent);
    parent = LoadBE32(base + parent + 4u);
  }
  StoreBE32(base + it + 0u, parent);
}

// sub_82F1D8D8 (crackdown2_recomp.240.cpp:32724, 22L, 7c/7u, leaf, i64)
REX_HOOK_RAW(sub_82F1D8D8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82F1D8D8(ctx, base);
    return;
  }
  const uint32_t v1 = LoadBE32(base + 0x8308D540u) | 1u;
  const uint32_t v2 = LoadBE32(base + 0x83734A3Cu);
  ctx.r3.u64 = (v1 == v2) ? 1u : 0u;
}

// sub_82F38C68 (crackdown2_recomp.125.cpp:33524, 126L, 7c/7u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_82F38C68) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82F38C68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t cp = ctx.r3.u32;
  const uint32_t src = ctx.r5.u32;
  const uint64_t src_len_raw = ctx.r6.u64;
  const int32_t src_len_arg = static_cast<int32_t>(ctx.r6.u32);
  const uint32_t dst = ctx.r7.u32;
  const int32_t dst_len = static_cast<int32_t>(ctx.r8.u32);
  if (cp == 65001u) {
    ctx.r3.u64 = src;
    ctx.r4.u64 = static_cast<uint32_t>(src_len_arg);
    ctx.r5.u64 = dst;
    ctx.r6.u64 = static_cast<uint32_t>(dst_len);
    sub_82F398C0(ctx, base);
    return;
  }
  uint64_t r31_val;
  if (src_len_arg == -1) {
    uint32_t p = src;
    while (LoadBE8(base + p + 0u) != 0u) {
      ++p;
    }
    r31_val = static_cast<uint64_t>((p + 1u) - src - 1u) + 1u;
  } else {
    r31_val = src_len_raw;
  }
  if (dst_len == 0) {
    ctx.r3.u64 = r31_val;
    return;
  }
  const int32_t len_s32 = static_cast<int32_t>(static_cast<uint32_t>(r31_val));
  if (len_s32 < 0 || dst_len < len_s32) {
    ctx.r3.s64 = 122;
    sub_82959EA0(ctx, base);
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = dst;
  ctx.r4.u64 = static_cast<uint32_t>(dst_len) << 1;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = src;
  ctx.r7.u64 = r31_val;
  __imp__RtlMultiByteToUnicodeN(ctx, base);
  if (static_cast<int32_t>(ctx.r3.u32) >= 0) {
    ctx.r3.u64 = r31_val;
    return;
  }
  __imp__RtlNtStatusToDosError(ctx, base);
  sub_82959EA0(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_821D0A80 (crackdown2_recomp.16.cpp:3, 36L, 7c/6u, leaf, i64)
REX_HOOK_RAW(sub_821D0A80) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_821D0A80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t dst = self + (idx << 2);
  StoreBE8(base + self + 34u, 0u);
  const uint32_t n = LoadBE8(base + self + 33u);
  const uint32_t src = self + ((n << 2) - 4u);
  StoreBE16(base + dst + 0u, LoadBE16(base + src + 0u));
  StoreBE16(base + dst + 2u, LoadBE16(base + src + 2u));
  StoreBE8(base + self + 33u, static_cast<uint8_t>(LoadBE8(base + self + 33u) + 255u));
}

// sub_821D2F20 (crackdown2_recomp.55.cpp:3, 136L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_821D2F20) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_821D2F20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t dst = ctx.r3.u32;
  uint32_t dst_count = ctx.r4.u32;
  const uint32_t src = ctx.r5.u32;
  if (dst == 0u || dst_count == 0u) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32 + 0u, 22u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.s64 = 22;
    return;
  }
  if (src == 0u) {
    StoreBE16(base + dst + 0u, 0u);
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32 + 0u, 22u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.s64 = 22;
    return;
  }
  uint32_t d = dst - 2u;
  uint32_t s = src - 2u;
  for (;;) {
    s += 2u;
    const uint16_t ch = LoadBE16(base + s);
    d += 2u;
    StoreBE16(base + d, ch);
    if (ch == 0u) {
      break;
    }
    dst_count -= 1u;
    if (dst_count == 0u) {
      break;
    }
  }
  if (dst_count == 0u) {
    StoreBE16(base + dst + 0u, 0u);
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32 + 0u, 34u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.s64 = 34;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_821D6490 (crackdown2_recomp.78.cpp:3, 49L, 7c/6u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_821D6490) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_821D6490(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t addr = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  const uint64_t alloc_type = ctx.r5.u64;
  const uint64_t protect = ctx.r6.u64;
  StoreBE32(base + frame.sp + 116u, addr);
  StoreBE32(base + frame.sp + 124u, size);
  ctx.r3.u64 = frame.sp + 116u;
  ctx.r4.u64 = frame.sp + 124u;
  ctx.r5.u64 = alloc_type;
  ctx.r6.u64 = protect;
  ctx.r7.s64 = 0;
  __imp__NtAllocateVirtualMemory(ctx, base);
  if (static_cast<int32_t>(ctx.r3.u32) >= 0) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 116u);
    return;
  }
  sub_829589D8(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82205628 (crackdown2_recomp.76.cpp:200, 98L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82205628) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82205628(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t arg1 = ctx.r3.u32;
  const uint32_t arg2 = ctx.r4.u32;
  const uint32_t arg3 = ctx.r5.u32;
  if (arg1 == 0u || arg2 == 0u || arg3 > 0x7FFFFFFFu) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32 + 0u, 22u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 0x7FFFFFFFu;
    return;
  }
  sub_82F1DAF0(ctx, base);
}

// sub_82251490 (crackdown2_recomp.102.cpp:611, 80L, 7c/6u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82251490) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82251490(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t p0 = LoadBE32(base + obj + 0u);
  const uint32_t sub = LoadBE32(base + p0 + 24u);
  if (sub == 0u) {
    StoreBEF32(base + out + 12u, LoadBEF32(base + 0x8208E84Cu));
    StoreBEF32(base + out + 0u, LoadBEF32(base + 0x8383A850u));
    const float y = LoadBEF32(base + 0x8383A854u);
    const float z = LoadBEF32(base + 0x8383A858u);
    StoreBEF32(base + out + 8u, z);
    StoreBEF32(base + out + 4u, y);
    return;
  }
  const uint32_t s8 = LoadBE32(base + sub + 8u);
  StoreBEF32(base + out + 12u, LoadBEF32(base + 0x8208E84Cu));
  const uint32_t p9 = LoadBE32(base + s8 + 0u);
  const uint32_t m = LoadBE32(base + p9 + 80u);
  const float x = LoadBEF32(base + m + 208u);
  const float y = LoadBEF32(base + m + 212u);
  const float z = LoadBEF32(base + m + 216u);
  StoreBEF32(base + out + 8u, z);
  StoreBEF32(base + out + 4u, y);
  StoreBEF32(base + out + 0u, x);
}

// sub_8236AFF0 (crackdown2_recomp.60.cpp:3386, 79L, 7c/6u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_8236AFF0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8236AFF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t handle = ctx.r3.u32;
  const int32_t prio = static_cast<int32_t>(ctx.r4.u32);
  ctx.r3.u64 = handle;
  ctx.r4.u64 = LoadBE32(base + 0x820007A4u);
  ctx.r5.u64 = frame.sp + 80u;
  __imp__ObReferenceObjectByHandle(ctx, base);
  if (static_cast<int32_t>(ctx.r3.u32) < 0) {
    sub_82959EA8(ctx, base);
    ctx.r3.s64 = 0;
    return;
  }
  int32_t adj_prio = prio;
  if (prio == 15) {
    adj_prio = 16;
  } else if (prio == -15) {
    adj_prio = -16;
  }
  ctx.r3.u64 = LoadBE32(base + frame.sp + 80u);
  ctx.r4.s64 = adj_prio;
  __imp__KeSetBasePriorityThread(ctx, base);
  ctx.r3.u64 = LoadBE32(base + frame.sp + 80u);
  __imp__ObDereferenceObject(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_823B9228 (crackdown2_recomp.185.cpp:3864, 25L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_823B9228) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_823B9228(ctx, base);
    return;
  }
  const uint32_t p = LoadBE32(base + 0x83800F88u);
  if (p != 0u) {
    const uint32_t q = LoadBE32(base + p + 136u);
    if (q != 0u) {
      ctx.r3.u64 = q - 28u;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82408D28 (crackdown2_recomp.19.cpp:4877, 95L, 7c/6u, dir, fp,i64)
REX_HOOK_RAW(sub_82408D28) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82408D28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const double f29 = ctx.f2.f64;
  const double f30 = LoadBEF64(base + 0x820F8C80u + 1040u);
  ctx.f2.f64 = f30;
  sub_82F18B08(ctx, base);
  double f31 = static_cast<double>(static_cast<float>(ctx.f1.f64));
  ctx.f1.f64 = f29;
  ctx.f2.f64 = f30;
  sub_82F18B08(ctx, base);
  double f0 = static_cast<double>(static_cast<float>(ctx.f1.f64));
  if (f0 > f31) {
    const double tmp = f31;
    f31 = f0;
    f0 = tmp;
  }
  double diff = static_cast<double>(static_cast<float>(f31 - f0));
  const double thresh = static_cast<double>(LoadBEF32(base + 0x820F7AC4u));
  if (diff > thresh) {
    const double wrap = static_cast<double>(LoadBEF32(base + 0x820F8C80u + 260u));
    f0 = static_cast<double>(static_cast<float>(f0 + wrap));
    diff = static_cast<double>(static_cast<float>(f0 - f31));
  }
  ctx.f1.f64 = diff;
}

// sub_82543058 (crackdown2_recomp.138.cpp:7555, 54L, 7c/6u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82543058) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82543058(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE8(base + self + 10261u) & 0x10u) != 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t vtbl = LoadBE32(base + self + 0u);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 10;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1656u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0u) ? 1u : 0u;
}

// sub_82657108 (crackdown2_recomp.210.cpp:10044, 66L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82657108) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82657108(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r3.u64 = self;
  sub_826572B0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  sub_82657178(ctx, base);
  const uint32_t idx = ctx.r3.u32;
  const uint32_t arr = LoadBE32(base + self + 0x2C094u);
  const uint32_t entry = LoadBE32(base + arr + (idx << 2));
  ctx.r3.u64 = LoadBE32(base + entry + 4u);
}

// sub_82710970 (crackdown2_recomp.85.cpp:12864, 56L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82710970) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82710970(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = LoadBE32(base + self + 8u);
  const uint32_t end = LoadBE32(base + self + 12u);
  uint64_t sum = 0u;
  while (cur != end) {
    ctx.r3.u64 = LoadBE32(base + cur + 0u);
    sub_82710850(ctx, base);
    sum += ctx.r3.u64;
    cur += 4u;
  }
  ctx.r3.u64 = sum;
}

// sub_827763D0 (crackdown2_recomp.65.cpp:12731, 79L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_827763D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_827763D0(ctx, base);
    return;
  }
  const uint32_t it = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + it + 0u);
  if (LoadBE8(base + node + 41u) != 0u) {
    return;
  }
  uint32_t right = LoadBE32(base + node + 8u);
  if (LoadBE8(base + right + 41u) == 0u) {
    uint32_t cur = LoadBE32(base + right + 0u);
    while (LoadBE8(base + cur + 41u) == 0u) {
      right = cur;
      cur = LoadBE32(base + cur + 0u);
    }
    StoreBE32(base + it + 0u, right);
    return;
  }
  uint32_t parent = LoadBE32(base + node + 4u);
  while (LoadBE8(base + parent + 41u) == 0u) {
    if (LoadBE32(base + it + 0u) != LoadBE32(base + parent + 8u)) {
      break;
    }
    StoreBE32(base + it + 0u, parent);
    parent = LoadBE32(base + parent + 4u);
  }
  StoreBE32(base + it + 0u, parent);
}

// sub_8279D9F0 (crackdown2_recomp.172.cpp:14341, 61L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_8279D9F0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8279D9F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t existing = LoadBE32(base + 0x83801160u);
  if (existing != 0u) {
    ctx.r3.u64 = existing;
    return;
  }
  ctx.r3.s64 = 2720;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    sub_8279A8D0(ctx, base);
    StoreBE32(base + 0x83801160u, ctx.r3.u32);
  } else {
    StoreBE32(base + 0x83801160u, 0u);
  }
  sub_8279AC30(ctx, base);
  ctx.r3.u64 = LoadBE32(base + 0x83801160u);
}

// sub_827FB518 (crackdown2_recomp.83.cpp:15098, 71L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_827FB518) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_827FB518(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint8_t add = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  const int16_t idx = static_cast<int16_t>(LoadBE16(base + obj + 120u));
  const bool valid = (idx >= 0 && idx < 512);
  if (add != 0u) {
    if (valid) {
      return;
    }
    ctx.r3.u64 = LoadBE32(base + 0x83801524u);
    ctx.r4.u64 = obj;
    sub_827FC2F0(ctx, base);
    return;
  }
  if (!valid) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83801524u);
  ctx.r4.u64 = obj;
  sub_827FC3B0(ctx, base);
}

// sub_8281B340 (crackdown2_recomp.224.cpp:15222, 67L, 7c/6u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8281B340) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8281B340(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = LoadBE32(base + 0x8392BC20u + 4u);
  ctx.r5.s64 = 52;
  sub_8230D718(ctx, base);
  ctx.r3.u64 = LoadBE32(base + frame.sp + 84u);
  sub_823B3EC8(ctx, base);
  const uint32_t cached = LoadBE32(base + 0x8380156Cu);
  if (cached != 0u) {
    ctx.r3.u64 = cached;
    return;
  }
  const uint32_t vtbl = LoadBE32(base + ctx.r3.u32 + 0u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 104u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82877CB0 (crackdown2_recomp.234.cpp:14426, 85L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82877CB0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82877CB0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = static_cast<int8_t>(ctx.r4.u32 & 0xFFu);
  const uint32_t off1 = static_cast<uint32_t>(idx + 27) << 2;
  const uint32_t p = LoadBE32(base + self + off1);
  if (p != 0u && (p + 16u) != 0u) {
    ctx.r3.u64 = LoadBE8(base + p + 16u + 920u);
    return;
  }
  uint8_t found = 0u;
  for (int32_t i = 0; i < 16; ++i) {
    const uint32_t arr = LoadBE32(base + self + 12u);
    const uint32_t off2 = static_cast<uint32_t>(i + 151) << 2;
    const uint32_t elem = LoadBE32(base + arr + off2);
    if (elem != 0u) {
      const int32_t elem_val = static_cast<int8_t>(LoadBE8(base + elem + 608u));
      if (elem_val == idx) {
        found = 1u;
        break;
      }
    }
  }
  ctx.r3.u64 = (found != 0u) ? 1u : 3u;
}

// sub_828826E0 (crackdown2_recomp.116.cpp:14642, 92L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_828826E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_828826E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint8_t flag = LoadBE8(base + 0x8392A830u + 4400u);
  const uint32_t ptr = LoadBE32(base + 0x8392A830u + 4392u);
  uint32_t arg;
  if (flag != 0u) {
    if (ptr == 0u) {
      arg = 0u;
    } else {
      const uint8_t b = LoadBE8(base + ptr + 42u);
      arg = (b != 255u) ? b : 0u;
    }
  } else {
    arg = (ptr != 0u) ? LoadBE8(base + ptr + 42u) : 255u;
  }
  ctx.r3.u64 = arg;
  sub_828244F0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    sub_8281B4B8(ctx, base);
    const uint8_t a = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
    sub_82812AF8(ctx, base);
    const uint8_t b = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
    ctx.r3.u64 = (a == b) ? 1u : 0u;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82938670 (crackdown2_recomp.40.cpp:14787, 76L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82938670) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82938670(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = static_cast<int32_t>(ctx.r4.u32);
  uint32_t slot;
  if (idx > 0) {
    const uint32_t base_ptr = LoadBE32(base + self + 12u);
    const uint32_t end_ptr = LoadBE32(base + self + 8u);
    const uint32_t off = static_cast<uint32_t>(idx) << 3;
    slot = (base_ptr + off) - 8u;
    if (slot >= end_ptr) {
      ctx.r3.s64 = 0;
      return;
    }
  } else {
    ctx.r3.u64 = self;
    ctx.r4.s64 = idx;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  if (slot != 0u) {
    const int32_t ty = static_cast<int32_t>(LoadBE32(base + slot + 0u));
    if (ty == 4 || ty == 3) {
      ctx.r3.s64 = 1;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82953670 (crackdown2_recomp.37.cpp:17846, 48L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82953670) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82953670(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const int32_t flag = static_cast<int32_t>(ctx.r5.u32);
  if (static_cast<int32_t>(LoadBE32(base + val + 0u)) != 12) {
    return;
  }
  const uint32_t hdr = LoadBE32(base + self + 0u);
  const uint32_t arr = LoadBE32(base + hdr + 12u);
  const uint32_t slot_off = LoadBE32(base + val + 4u) << 2;
  uint32_t w = LoadBE32(base + arr + slot_off);
  const uint32_t next = static_cast<uint32_t>(flag + 1);
  w = ((next << 6) & 0x7FC0u) | (w & ~0x7FC0u);
  StoreBE32(base + arr + slot_off, w);
  if (flag != 1) {
    return;
  }
  const uint32_t idx2 = LoadBE32(base + val + 4u);
  StoreBE32(base + val + 0u, 11u);
  const uint32_t hdr2 = LoadBE32(base + self + 0u);
  const uint32_t arr2 = LoadBE32(base + hdr2 + 12u);
  const uint32_t b = LoadBE8(base + arr2 + (idx2 << 2));
  StoreBE32(base + val + 4u, b);
}

// sub_82A9C260 (crackdown2_recomp.244.cpp:20597, 70L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82A9C260) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82A9C260(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  sub_82A7BFA8(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t w = LoadBE32(base + self + 8u);
  const uint32_t field = (w >> 7) & 0x7Fu;
  if ((field >= 83u && field <= 95u) || field == 117u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82AA0B48 (crackdown2_recomp.99.cpp:16520, 62L, 7c/6u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82AA0B48) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82AA0B48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out_ptr = ctx.r3.u32;
  const uint32_t bits = ctx.r4.u32;
  const uint32_t alloc_fn = ctx.r5.u32;
  const uint32_t alloc_ctx = ctx.r6.u32;
  if (bits <= 31u) {
    StoreBE32(base + out_ptr + 0u, 1u);
    return;
  }
  const uint32_t words = ((bits + 32u) >> 5) & 0x07FFFFFFu;
  ctx.r3.u64 = alloc_ctx;
  ctx.r4.u64 = (words + 1u) << 2;
  ctx.ctr.u64 = alloc_fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t buf = ctx.r3.u32;
  StoreBE32(base + out_ptr + 0u, buf);
  StoreBE32(base + buf + 0u, words);
}

// sub_82AAB1E8 (crackdown2_recomp.233.cpp:20525, 100L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82AAB1E8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82AAB1E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  const uint32_t level = ctx.r5.u32;
  if (level > 10u) {
    return;
  }
  if ((LoadBE32(base + self + 40u) & 0x02000000u) == 0u) {
    return;
  }
  const uint32_t item_flags = LoadBE32(base + item + 20u);
  if ((item_flags & 1u) != 0u) {
    return;
  }
  StoreBE32(base + frame.sp + 80u, item);
  StoreBE32(base + frame.sp + 84u, level);
  StoreBE32(base + item + 20u, item_flags | 1u);
  const uint32_t list = LoadBE32(base + self + 656u);
  uint32_t node = 0u;
  bool need_alloc = true;
  if ((LoadBE32(base + list + 4u) & 1u) == 0u) {
    const uint32_t head = LoadBE32(base + list + 0u) & 0xFFFFFFFEu;
    if (head != 4u) {
      node = head - 4u;
      const uint32_t cur_sz = LoadBE32(base + node + 8u);
      const uint32_t cap = LoadBE32(base + node + 12u);
      if ((cur_sz + 1u) <= cap) {
        need_alloc = false;
      }
    }
  }
  if (need_alloc) {
    ctx.r3.u64 = list;
    ctx.r4.s64 = 1;
    sub_82AFC308(ctx, base);
    node = ctx.r3.u32;
  }
  const uint32_t cur_sz = LoadBE32(base + node + 8u);
  const uint64_t packed = LoadBE64(base + frame.sp + 80u);
  const uint32_t write_off = (cur_sz + 2u) << 3;
  StoreBE32(base + node + 8u, cur_sz + 1u);
  StoreBE64(base + node + write_off, packed);
}

// sub_82B3E5B0 (crackdown2_recomp.156.cpp:21122, 100L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B3E5B0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82B3E5B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  StoreBE32(base + self + 4u, target);
  StoreBE8(base + self + 25u, 0u);
  if (target == 0u) {
    return;
  }
  const uint32_t self_obj = LoadBE32(base + self + 0u);
  if (((LoadBE32(base + self_obj + 48u) >> 19) & 1u) != 0u) {
    return;
  }
  const uint32_t t4 = LoadBE32(base + target + 4u);
  uint32_t cur = LoadBE32(base + t4 + 12u);
  uint32_t elem_obj = 0u;
  for (;;) {
    if (cur == 0u) {
      return;
    }
    elem_obj = LoadBE32(base + cur + 0u);
    if (((LoadBE32(base + elem_obj + 48u) >> 19) & 1u) != 0u) {
      break;
    }
    cur = LoadBE32(base + cur + 8u);
  }
  const uint32_t list_node = LoadBE32(base + elem_obj + 116u) + 16u;
  if (LoadBE32(base + list_node + 0u) == 0u) {
    return;
  }
  StoreBE32(base + self + 16u, elem_obj);
  StoreBE32(base + self + 20u, t4);
  StoreBE32(base + self + 8u, list_node);
  uint32_t iter = list_node;
  while (iter != 0u) {
    const uint32_t it_cur = LoadBE32(base + self + 8u);
    const uint32_t it_obj = LoadBE32(base + it_cur + 0u);
    const uint32_t flags = LoadBE32(base + it_obj + 48u);
    const uint32_t b10 = (flags >> 22) & 1u;
    const uint32_t b12 = (flags >> 20) & 1u;
    if (b10 == 0u && b12 != 0u) {
      break;
    }
    iter = LoadBE32(base + it_cur + 4u);
    StoreBE32(base + self + 8u, iter);
  }
  StoreBE8(base + self + 25u, LoadBE8(base + self + 24u));
}

// ===== Wave 25 Part 4 (45 hooks) =====

// sub_82BAA748 (crackdown2_recomp.195.cpp:23107, 11L, 7c/6u, leaf, fp)
REX_HOOK_RAW(sub_82BAA748) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82BAA748(ctx, base);
    return;
  }
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + ctx.r3.u32 + 16u));
}

// sub_82C2B228 (crackdown2_recomp.27.cpp:26625, 188L, 7c/6u, leaf, fp,i64)
REX_HOOK_RAW(sub_82C2B228) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C2B228(ctx, base);
    return;
  }
  const uint32_t a_ptr = ctx.r3.u32;
  const uint32_t b_ptr = ctx.r4.u32;
  const uint32_t p_ptr = ctx.r5.u32;
  const uint32_t out_dist = ctx.r6.u32;
  const uint32_t out_pt = ctx.r7.u32;

  const double px0 = static_cast<double>(LoadBEF32(base + p_ptr + 0u));
  const double bx0 = static_cast<double>(LoadBEF32(base + b_ptr + 0u));
  const double bz0 = static_cast<double>(LoadBEF32(base + b_ptr + 8u));
  const double by0 = static_cast<double>(LoadBEF32(base + b_ptr + 4u));
  const double py0 = static_cast<double>(LoadBEF32(base + p_ptr + 4u));
  double ax = static_cast<double>(LoadBEF32(base + a_ptr + 0u));
  const double apx = static_cast<double>(static_cast<float>(px0 - ax));
  const double az0 = static_cast<double>(LoadBEF32(base + a_ptr + 8u));
  double abx = static_cast<double>(static_cast<float>(bx0 - ax));
  const double pz0 = static_cast<double>(LoadBEF32(base + p_ptr + 8u));
  double abz = static_cast<double>(static_cast<float>(bz0 - az0));
  const double ay0 = static_cast<double>(LoadBEF32(base + a_ptr + 4u));
  const double apz = static_cast<double>(static_cast<float>(pz0 - az0));
  double aby = static_cast<double>(static_cast<float>(by0 - ay0));
  const double apy = static_cast<double>(static_cast<float>(py0 - ay0));

  double dot = static_cast<double>(static_cast<float>(apx * abx));
  dot = static_cast<double>(static_cast<float>(std::fma(apz, abz, dot)));
  dot = static_cast<double>(static_cast<float>(std::fma(apy, aby, dot)));
  const double zero = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (dot < zero) {
    ctx.r3.s64 = 0;
    return;
  }

  double len = static_cast<double>(static_cast<float>(aby * aby));
  len = static_cast<double>(static_cast<float>(std::fma(abx, abx, len)));
  len = static_cast<double>(static_cast<float>(std::fma(abz, abz, len)));
  len = static_cast<double>(static_cast<float>(std::sqrt(len)));

  double dx = 0.0;
  double dy = 0.0;
  double dz = 0.0;
  if (len == zero) {
    StoreBEF32(base + out_pt + 0u, static_cast<float>(ax));
    const double ay1 = static_cast<double>(LoadBEF32(base + a_ptr + 4u));
    StoreBEF32(base + out_pt + 4u, static_cast<float>(ay1));
    const double az1 = static_cast<double>(LoadBEF32(base + a_ptr + 8u));
    StoreBEF32(base + out_pt + 8u, static_cast<float>(az1));
    const double ax2 = static_cast<double>(LoadBEF32(base + a_ptr + 0u));
    const double px2 = static_cast<double>(LoadBEF32(base + p_ptr + 0u));
    dx = static_cast<double>(static_cast<float>(px2 - ax2));
    const double py2 = static_cast<double>(LoadBEF32(base + p_ptr + 4u));
    const double ay2 = static_cast<double>(LoadBEF32(base + a_ptr + 4u));
    dy = static_cast<double>(static_cast<float>(py2 - ay2));
    const double az2 = static_cast<double>(LoadBEF32(base + a_ptr + 8u));
    const double pz2 = static_cast<double>(LoadBEF32(base + p_ptr + 8u));
    dz = static_cast<double>(static_cast<float>(pz2 - az2));
  } else {
    const double len_sq = static_cast<double>(static_cast<float>(len * len));
    if (dot > len_sq) {
      ctx.r3.s64 = 0;
      return;
    }
    const double t = static_cast<double>(static_cast<float>(dot / len_sq));
    const double az1 = static_cast<double>(LoadBEF32(base + a_ptr + 8u));
    const double ay1 = static_cast<double>(LoadBEF32(base + a_ptr + 4u));
    abx = static_cast<double>(static_cast<float>(abx * t));
    abz = static_cast<double>(static_cast<float>(t * abz));
    aby = static_cast<double>(static_cast<float>(aby * t));
    const double cx = static_cast<double>(static_cast<float>(ax + abx));
    StoreBEF32(base + out_pt + 0u, static_cast<float>(cx));
    const double cz = static_cast<double>(static_cast<float>(az1 + abz));
    StoreBEF32(base + out_pt + 8u, static_cast<float>(cz));
    const double cy = static_cast<double>(static_cast<float>(aby + ay1));
    StoreBEF32(base + out_pt + 4u, static_cast<float>(cy));
    const double px2 = static_cast<double>(LoadBEF32(base + p_ptr + 0u));
    const double py2 = static_cast<double>(LoadBEF32(base + p_ptr + 4u));
    dx = static_cast<double>(static_cast<float>(px2 - cx));
    const double pz2 = static_cast<double>(LoadBEF32(base + p_ptr + 8u));
    dz = static_cast<double>(static_cast<float>(pz2 - cz));
    dy = static_cast<double>(static_cast<float>(py2 - cy));
  }

  double dist = static_cast<double>(static_cast<float>(dx * dx));
  dist = static_cast<double>(static_cast<float>(std::fma(dy, dy, dist)));
  dist = static_cast<double>(static_cast<float>(std::fma(dz, dz, dist)));
  dist = static_cast<double>(static_cast<float>(std::sqrt(dist)));
  StoreBEF32(base + out_dist + 0u, static_cast<float>(dist));
  ctx.r3.s64 = 1;
}

// sub_82C96338 (crackdown2_recomp.163.cpp:23669, 45L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82C96338) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C96338(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  StoreBE32(base + frame.sp + 116u, ctx.r3.u32);
  const uint32_t obj = LoadBE32(base + LoadBE32(base + frame.sp + 116u));
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    sub_82C95F30(ctx, base);
  }
  StoreBE32(base + LoadBE32(base + frame.sp + 116u), 0u);
}

// sub_82D60100 (crackdown2_recomp.82.cpp:28078, 73L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82D60100) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82D60100(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = val;
  sub_82D5F7A0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) {
    StoreBE32(base + node + 0u, val);
    StoreBE32(base + node + 4u, 0u);
    StoreBE32(base + node + 8u, LoadBE32(base + self + 28u));
    const uint32_t tail = LoadBE32(base + self + 28u);
    if (tail != 0u) {
      StoreBE32(base + tail + 4u, node);
    } else {
      StoreBE32(base + self + 24u, node);
    }
    const uint32_t count = LoadBE32(base + self + 32u);
    StoreBE32(base + self + 28u, node);
    StoreBE32(base + self + 32u, count + 1u);
  }
}

// sub_82DB3188 (crackdown2_recomp.239.cpp:27844, 69L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB3188) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DB3188(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t hdr = LoadBE32(base + ctx.r3.u32);
  const uint32_t flags = LoadBE32(base + hdr + 12u);
  const uint32_t data = LoadBE32(base + hdr + 0u);
  if ((flags & 0x08000000u) != 0u) {
    const int8_t ch = static_cast<int8_t>(LoadBE8(base + data + ctx.r4.u32));
    ctx.r3.s64 = ch;
    return;
  }
  int32_t rem = ctx.r4.s32;
  StoreBE32(base + frame.sp + 80u, data);
  do {
    ctx.r3.u64 = frame.sp + 80u;
    sub_82DB2808(ctx, base);
    rem = static_cast<int32_t>(static_cast<uint32_t>(rem) - 1u);
    if (ctx.r3.u32 == 0u) {
      ctx.r3.s64 = 0;
      return;
    }
  } while (rem >= 0);
}

// sub_82DB6F50 (crackdown2_recomp.80.cpp:29265, 27L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82DB6F50) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DB6F50(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t owner = ctx.r4.u32;
  const uint32_t head = LoadBE32(base + owner + 2804u);
  if (head != 0u) {
    StoreBE32(base + head + 116u, node);
    StoreBE32(base + node + 112u, LoadBE32(base + owner + 2804u));
  }
  StoreBE32(base + owner + 2804u, node);
  StoreBE32(base + owner + 2816u, LoadBE32(base + owner + 2816u) | 1024u);
}

// sub_82DD1CC8 (crackdown2_recomp.71.cpp:29019, 137L, 7c/6u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82DD1CC8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DD1CC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t pct_ptr = LoadBE32(base + self + 436u);
  const int32_t pct = (pct_ptr != 0u) ? static_cast<int32_t>(LoadBE32(base + pct_ptr)) : 100;
  uint32_t cur = LoadBE32(base + self + 32u);
  const double scale = static_cast<double>(LoadBEF32(base + 0x82094E8Cu));
  const double init_f = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(pct))));
  double acc = static_cast<double>(static_cast<float>(init_f * scale));
  while (cur != 0u) {
    const uint32_t child = cur + 104u;
    const uint32_t vtbl = LoadBE32(base + child);
    ctx.r3.u64 = child;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (ctx.r3.s32 == 2) {
      ctx.r3.u64 = child;
      sub_82DCCDE0(ctx, base);
      const uint32_t sub_obj = ctx.r3.u32;
      const uint32_t sub_pct_ptr = LoadBE32(base + sub_obj + 436u);
      const int32_t sub_pct = (sub_pct_ptr != 0u) ? static_cast<int32_t>(LoadBE32(base + sub_pct_ptr)) : 100;
      const double sf = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(sub_pct))));
      const double prod = static_cast<double>(static_cast<float>(sf * acc));
      acc = static_cast<double>(static_cast<float>(prod * scale));
    }
    cur = LoadBE32(base + cur + 32u);
  }
  ctx.f1.f64 = acc;
}

// sub_82DF3850 (crackdown2_recomp.233.cpp:28278, 56L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82DF3850) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DF3850(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arr = ctx.r3.u32;
  uint32_t count = ctx.r4.u32;
  uint32_t elem = static_cast<uint32_t>(static_cast<uint32_t>(count * 40u) + arr - 40u);
  while (count != 0u) {
    ctx.r3.u64 = elem;
    sub_82E75898(ctx, base);
    count -= 1u;
    elem -= 40u;
  }
}

// sub_82E033F0 (crackdown2_recomp.103.cpp:27459, 32L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E033F0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E033F0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint8_t flags = LoadBE8(base + self + 40u);
  if ((ctx.r4.u32 & 0xFFu) != 0u) {
    flags = static_cast<uint8_t>(flags | 4u);
  } else {
    flags = static_cast<uint8_t>(flags & 251u);
  }
  StoreBE8(base + self + 40u, flags);
  StoreBE16(base + self + 42u, static_cast<uint16_t>(LoadBE16(base + self + 42u) | 64u));
}

// sub_82E7D1D8 (crackdown2_recomp.133.cpp:29767, 84L, 7c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E7D1D8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E7D1D8(ctx, base);
    return;
  }
  uint32_t p = LoadBE32(base + ctx.r3.u32 + 4u);
  const uint32_t out0 = ctx.r4.u32;
  const uint32_t out1 = ctx.r5.u32;
  const uint32_t out2 = ctx.r6.u32;
  const uint8_t tag = LoadBE8(base + p);
  const uint32_t bits12 = tag & 0x6u;
  if ((tag & 1u) != 0u || bits12 == 2u) {
    StoreBE32(base + out0, LoadBE8(base + p + 1u));
    StoreBE32(base + out1, LoadBE8(base + p + 2u));
    StoreBE32(base + out2, LoadBE8(base + p + 3u));
    return;
  }
  if ((tag & 7u) == 0u) {
    return;
  }
  if (bits12 == 4u) {
    p = (p + 2u) & 0xFFFFFFFEu;
    StoreBE32(base + out0, LoadBE16(base + p));
    p += 2u;
    StoreBE32(base + out1, LoadBE16(base + p));
    StoreBE32(base + out2, LoadBE16(base + p + 2u));
  } else {
    p = (p + 4u) & 0xFFFFFFFCu;
    StoreBE32(base + out0, LoadBE32(base + p));
    p += 4u;
    StoreBE32(base + out1, LoadBE32(base + p));
    StoreBE32(base + out2, LoadBE32(base + p + 4u));
  }
}

// sub_82EED5B8 (crackdown2_recomp.48.cpp:28983, 56L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82EED5B8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82EED5B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.s64 = 4;
  sub_82EEA588(ctx, base);
  const uint32_t slot = ctx.r3.u32;
  if (slot != 0u) {
    StoreBE32(base + slot, self);
  }
  StoreBE32(base + self + 0u, slot);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  ctx.r3.u64 = self;
}

// sub_82F25888 (crackdown2_recomp.122.cpp:33730, 40L, 7c/6u, dir, i64,carry)
REX_HOOK_RAW(sub_82F25888) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82F25888(ctx, base);
    return;
  }
  constexpr uint32_t kTable = 0x8308D020u;
  const int32_t key = ctx.r3.s32;
  uint32_t i = 0u;
  for (; i < 23u; ++i) {
    if (static_cast<int32_t>(LoadBE32(base + kTable + i * 8u)) == key) {
      break;
    }
  }
  if (i >= 23u) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + kTable + i * 8u + 4u);
  sub_82F38B70(ctx, base);
}

// sub_821E9EE0 (crackdown2_recomp.223.cpp:3, 142L, 7c/5u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_821E9EE0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_821E9EE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_parent = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = new_parent;
  sub_82DD1F08(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.s64 = 0;
    sub_82DD1F60(ctx, base);
  }
  ctx.r3.u64 = self;
  sub_8224FBF8(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.s64 = 0;
    sub_821E9EE0(ctx, base);
  }
  if (LoadBE32(base + self + 444u) != 0u) {
    const uint32_t vtbl = LoadBE32(base + self);
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 160u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      ctx.r3.u64 = LoadBE32(base + self + 444u);
      sub_82D98D70(ctx, base);
    }
  }
  const uint32_t flags = LoadBE32(base + self + 140u);
  StoreBE32(base + self + 444u, new_parent);
  StoreBE32(base + self + 140u, flags & 0xFFFF7FFFu);
  if (new_parent != 0u) {
    StoreBE32(base + new_parent + 4u, LoadBE32(base + new_parent + 4u) + 1u);
    StoreBE16(base + self + 100u, 0u);
    ctx.r3.u64 = new_parent;
    sub_8224FBF8(ctx, base);
    if (ctx.r3.u32 != 0u) {
      ctx.r4.s64 = 0;
      sub_821E9EE0(ctx, base);
    }
    ctx.r3.u64 = new_parent;
    ctx.r4.u64 = self;
    sub_82DD1F60(ctx, base);
  }
  const uint32_t mgr = LoadBE32(base + self + 160u);
  StoreBE32(base + mgr + 2816u, LoadBE32(base + mgr + 2816u) | 1024u);
}

// sub_8231AF98 (crackdown2_recomp.168.cpp:2551, 69L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_8231AF98) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8231AF98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x832D7324u;
  constexpr uint32_t kObj = 0x832D6F20u;
  constexpr uint32_t kInitFlag = 0x83084BD5u;
  constexpr uint32_t kDtor = 0x83046988u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + kGuard, guard | 1u);
    if (LoadBE8(base + kInitFlag) != 0u) {
      StoreBE32(base + kObj + 1024u, 0u);
    }
    StoreBE8(base + kInitFlag, 0u);
    ctx.r3.u64 = kDtor;
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.u64 = kObj;
}

// sub_8231FF10 (crackdown2_recomp.247.cpp:2497, 69L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_8231FF10) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8231FF10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x832D6F1Cu;
  constexpr uint32_t kObj = 0x832D6B18u;
  constexpr uint32_t kInitFlag = 0x83084BD4u;
  constexpr uint32_t kDtor = 0x830469A0u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + kGuard, guard | 1u);
    if (LoadBE8(base + kInitFlag) != 0u) {
      StoreBE32(base + kObj + 1024u, 0u);
    }
    StoreBE8(base + kInitFlag, 0u);
    ctx.r3.u64 = kDtor;
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.u64 = kObj;
}

// sub_823457C0 (crackdown2_recomp.220.cpp:2325, 61L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_823457C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_823457C0(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + ctx.r4.u32 + 244u);
  const uint32_t idx = ctx.r5.u32 & 0xFFu;
  const uint32_t slot = LoadBE32(base + 0x83800D28u);
  const uint32_t entry = static_cast<uint32_t>(slot * 800u + ptr);
  const uint32_t tbl = LoadBE32(base + entry + 228u);
  const uint8_t b = (idx < LoadBE32(base + tbl + 44u))
                        ? LoadBE8(base + LoadBE32(base + tbl + 52u) + idx)
                        : 255u;
  if (b < 255u) {
    StoreBE32(base + out + 0u, ptr);
    StoreBE8(base + out + 4u, b);
    return;
  }
  constexpr uint32_t kDefault = 0x831F7484u;
  StoreBE32(base + out + 0u, LoadBE32(base + kDefault));
  StoreBE8(base + out + 4u, LoadBE8(base + kDefault + 4u));
}

// sub_823CDE70 (crackdown2_recomp.170.cpp:4503, 54L, 7c/5u, leaf, fp,i64)
REX_HOOK_RAW(sub_823CDE70) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_823CDE70(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const float one = LoadBEF32(base + 0x8208E84Cu);
  const float zero = LoadBEF32(base + 0x820F7680u);
  StoreBEF32(base + out + 0u, one);
  StoreBEF32(base + out + 4u, zero);
  StoreBEF32(base + out + 8u, zero);
  StoreBEF32(base + out + 16u, zero);
  StoreBEF32(base + out + 20u, one);
  StoreBEF32(base + out + 24u, zero);
  StoreBEF32(base + out + 32u, zero);
  StoreBEF32(base + out + 36u, zero);
  StoreBEF32(base + out + 40u, one);
  StoreBEF32(base + out + 48u, zero);
  StoreBEF32(base + out + 52u, zero);
  StoreBEF32(base + out + 56u, zero);
}

// sub_824404E0 (crackdown2_recomp.168.cpp:5729, 8L, 7c/5u, leaf, i64)
REX_HOOK_RAW(sub_824404E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_824404E0(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 84u);
}

// sub_8247B5A0 (crackdown2_recomp.38.cpp:5504, 96L, 7c/5u, leaf, fp,i64)
REX_HOOK_RAW(sub_8247B5A0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8247B5A0(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + dst + 0u, LoadBE32(base + src + 0u));
  const float one = LoadBEF32(base + 0x8208E84Cu);
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  StoreBE32(base + dst + 8u, LoadBE32(base + src + 8u));
  StoreBE32(base + dst + 12u, LoadBE32(base + src + 12u));
  StoreBE32(base + dst + 16u, LoadBE32(base + src + 16u));
  StoreBE32(base + dst + 20u, LoadBE32(base + src + 20u));
  StoreBE32(base + dst + 24u, LoadBE32(base + src + 24u));
  StoreBEF32(base + dst + 28u, one);
  StoreBE32(base + dst + 32u, LoadBE32(base + src + 32u));
  StoreBE32(base + dst + 36u, LoadBE32(base + src + 36u));
  StoreBE32(base + dst + 40u, LoadBE32(base + src + 40u));
  StoreBE32(base + dst + 44u, LoadBE32(base + src + 44u));
  StoreBE32(base + dst + 48u, LoadBE32(base + src + 48u));
  StoreBE32(base + dst + 52u, LoadBE32(base + src + 52u));
  StoreBE32(base + dst + 56u, LoadBE32(base + src + 56u));
  StoreBE32(base + dst + 60u, LoadBE32(base + src + 60u));
  StoreBE32(base + dst + 64u, LoadBE32(base + src + 64u));
  StoreBE8(base + dst + 68u, LoadBE8(base + src + 68u));
  StoreBE32(base + dst + 72u, LoadBE32(base + src + 72u));
}

// sub_825740D0 (crackdown2_recomp.90.cpp:6903, 76L, 7c/5u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_825740D0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_825740D0(ctx, base);
    return;
  }
  const double c0 = static_cast<double>(LoadBEF32(base + 0x820EA99Cu));
  const double scaled = static_cast<double>(static_cast<float>(ctx.f1.f64 * c0));
  const double one = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double step = static_cast<double>(LoadBEF32(base + 0x820F02C4u));
  const double inv = static_cast<double>(LoadBEF32(base + 0x830A9E04u));
  const int32_t trunc1 =
      std::isnan(scaled)
          ? INT_MIN
          : (scaled >= static_cast<double>(INT_MAX)
                 ? INT_MAX
                 : (scaled <= static_cast<double>(INT_MIN) ? INT_MIN : static_cast<int32_t>(scaled)));
  const double f7 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(trunc1))));
  const double f6 = static_cast<double>(static_cast<float>(std::fma(f7, step, -step)));
  const double f5 = static_cast<double>(static_cast<float>(f6 - one));
  const double f4 = static_cast<double>(static_cast<float>(f5 * inv));
  const int32_t trunc2 =
      std::isnan(f4)
          ? INT_MIN
          : (f4 >= static_cast<double>(INT_MAX)
                 ? INT_MAX
                 : (f4 <= static_cast<double>(INT_MIN) ? INT_MIN : static_cast<int32_t>(f4)));
  const uint32_t idx = 2u - static_cast<uint32_t>(trunc2);
  if (static_cast<int32_t>(idx) < 0) {
    ctx.r3.s64 = 0;
    return;
  }
  if (idx < 5u) {
    ctx.r3.u64 = idx;
    return;
  }
  ctx.r3.s64 = 4;
}

// sub_8258E9E0 (crackdown2_recomp.30.cpp:8336, 128L, 7c/5u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8258E9E0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8258E9E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t owner = LoadBE32(base + self + 16u);
  const uint32_t raw_target = LoadBE32(base + owner + 464u);
  if (raw_target == 0u || static_cast<uint32_t>(raw_target - 28u) == 0u) {
    return;
  }
  sub_8258DE58(ctx, base);
  const uint32_t owner2 = LoadBE32(base + self + 16u);
  const uint32_t raw_target2 = LoadBE32(base + owner2 + 464u);
  const uint32_t target2 = (raw_target2 != 0u) ? static_cast<uint32_t>(raw_target2 - 28u) : 0u;
  const uint32_t flag = LoadBE8(base + owner2 + 349u);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = target2;
  ctx.r5.s64 = 43;
  ctx.r6.u64 = flag;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 96u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t owner3 = LoadBE32(base + self + 16u);
  const uint32_t p304 = LoadBE32(base + owner3 + 304u);
  const uint32_t p5408 = LoadBE32(base + p304 + 5408u);
  if (p5408 != 0u) {
    const uint32_t vtbl2 = LoadBE32(base + p5408);
    ctx.r3.u64 = p5408;
    ctx.r4.s64 = 4;
    ctx.r5.s64 = 18;
    ctx.r6.s64 = 3;
    ctx.ctr.u64 = LoadBE32(base + vtbl2 + 292u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  const uint32_t owner4 = LoadBE32(base + self + 16u);
  StoreBE8(base + owner4 + 337u, static_cast<uint8_t>(LoadBE8(base + owner4 + 337u) | 16u));
  const uint32_t owner5 = LoadBE32(base + self + 16u);
  ctx.r3.u64 = static_cast<uint32_t>(owner5 + 336u);
  ctx.r4.s64 = 0;
  ctx.r5.u64 = LoadBE32(base + owner5 + 304u);
  sub_8257DFE8(ctx, base);
  StoreBE8(base + self + 93u, static_cast<uint8_t>(LoadBE8(base + self + 93u) | 16u));
}

// sub_8285E440 (crackdown2_recomp.223.cpp:15567, 197L, 7c/5u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_8285E440) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8285E440(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  const uint32_t arr80 = LoadBE32(base + self + 80u);
  if (arr80 == 0u) {
    return;
  }
  const uint32_t idx = static_cast<uint32_t>(LoadBE8(base + self + 92u)) + 2u;
  const uint32_t cfg = LoadBE32(base + self + 8u);
  const double cur_val = static_cast<double>(LoadBEF32(base + target + 644u));
  const double max_val = static_cast<double>(LoadBEF32(base + cfg + 448u));
  const double rate = static_cast<double>(LoadBEF32(base + arr80 + (idx << 2)));
  const double delta = static_cast<double>(static_cast<float>(rate * ctx.f1.f64));
  const double next_val = static_cast<double>(static_cast<float>(cur_val + delta));
  if (next_val > max_val) {
    StoreBEF32(base + target + 644u, static_cast<float>(max_val));
    StoreBE32(base + target + 652u, 9u);
    return;
  }
  double hi = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  if (next_val < hi) {
    StoreBEF32(base + target + 644u, static_cast<float>(hi));
    StoreBE32(base + target + 652u, 1u);
    return;
  }
  const uint32_t prev_stage = LoadBE32(base + target + 652u);
  uint32_t stage = prev_stage;
  uint32_t ptr = cfg + 416u;
  double lo = hi;
  for (int32_t i = 0; i < 9; ++i) {
    lo = hi;
    hi = static_cast<double>(LoadBEF32(base + ptr));
    if (hi > next_val) {
      stage = static_cast<uint32_t>(i + 1);
      break;
    }
    ptr += 4u;
  }
  const double num = static_cast<double>(static_cast<float>(next_val - lo));
  StoreBEF32(base + target + 644u, static_cast<float>(next_val));
  const double den = static_cast<double>(static_cast<float>(hi - lo));
  StoreBE32(base + target + 652u, stage);
  const double frac = static_cast<double>(static_cast<float>(num / den));
  StoreBEF32(base + target + 648u, static_cast<float>(frac));
  if (stage > prev_stage) {
    const uint32_t g = LoadBE32(base + 0x83800F88u);
    uint32_t found = 0u;
    if (g != 0u) {
      const uint32_t g2 = LoadBE32(base + g + 136u);
      if (g2 != 0u) {
        const uint32_t adj = static_cast<uint32_t>(g2 - 28u);
        if (adj != 0u) {
          ctx.r3.u64 = LoadBE32(base + self + 12u);
          ctx.r4.u64 = adj;
          sub_82847088(ctx, base);
          found = ctx.r3.u32;
        }
      }
    }
    if (target == found) {
      const uint32_t snd = LoadBE32(base + 0x837C2130u);
      if (snd != 0u) {
        ctx.r3.u64 = snd;
        ctx.r4.s64 = 154;
        sub_828391B8(ctx, base);
      }
    }
  }
}

// sub_82901160 (crackdown2_recomp.28.cpp:16706, 154L, 7c/5u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82901160) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82901160(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const int32_t target_id = ctx.r3.s32;
  const uint32_t target_idx = ctx.r3.u32;
  if (LoadBE8(base + 0x83801937u) != 0u) {
    ctx.r3.u64 = LoadBE8(base + 0x8380194Cu + target_idx);
    return;
  }
  constexpr uint32_t kMgr = 0x83A05600u;
  constexpr uint32_t kLock = kMgr + 4u;
  constexpr uint32_t kMaskTable = 0x820E1444u;
  ctx.r3.u64 = kLock;
  ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + kLock) + 0u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t head = LoadBE32(base + kMgr + 40u);
  uint32_t node = LoadBE32(base + head);
  bool blocked = false;
  while (node != head) {
    const int32_t id = static_cast<int32_t>(LoadBE32(base + node + 324u));
    if (id == target_id) {
      bool matched = false;
      if (id != -1) {
        const uint32_t sub = node + 8u;
        const uint32_t shift_idx = LoadBE32(base + sub + 316u);
        const uint32_t bits = LoadBE32(base + sub + 312u);
        const uint32_t mask = LoadBE32(base + kMaskTable + (shift_idx << 2));
        const uint32_t diff = mask - (bits & mask);
        const uint32_t lz = (diff == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(diff)));
        matched = (((lz >> 5) & 1u) != 0u);
      }
      if (matched) {
        blocked = true;
        break;
      }
    }
    node = LoadBE32(base + node);
  }
  ctx.r3.u64 = kLock;
  ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + kLock) + 12u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.s64 = blocked ? 0 : 1;
}

// sub_8294F1B0 (crackdown2_recomp.188.cpp:17547, 75L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_8294F1B0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_8294F1B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self + 20u);
  StoreBE32(base + self + 20u, LoadBE32(base + cur + 0u));
  ctx.r3.u64 = LoadBE32(base + self + 12u);
  ctx.r4.u64 = LoadBE32(base + cur + 8u);
  sub_8294EBD8(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + cur + 12u)) != 0) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 33;
    ctx.r5.u64 = LoadBE32(base + cur + 8u);
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82953838(ctx, base);
  }
  StoreBE32(base + self + 36u, LoadBE32(base + self + 52u));
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + cur + 4u);
  sub_82953A08(ctx, base);
}

// sub_82985040 (crackdown2_recomp.29.cpp:17163, 6L, 7c/5u, dir, )
REX_HOOK_RAW(sub_82985040) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82985040(ctx, base);
    return;
  }
  sub_82984F70(ctx, base);
}

// sub_82985130 (crackdown2_recomp.18.cpp:18650, 8L, 7c/5u, leaf, i64)
REX_HOOK_RAW(sub_82985130) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82985130(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 24u);
}

// sub_82A2DE90 (crackdown2_recomp.53.cpp:18794, 10L, 7c/5u, dir, i64)
REX_HOOK_RAW(sub_82A2DE90) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82A2DE90(ctx, base);
    return;
  }
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = 0;
  sub_82F21F60(ctx, base);
}

// sub_82A79620 (crackdown2_recomp.55.cpp:21413, 97L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A79620) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82A79620(ctx, base);
    return;
  }
  const uint32_t code = (LoadBE32(base + ctx.r3.u32 + 8u) >> 7) & 0x7Fu;
  if (code >= 1u && code <= 82u) {
    ctx.r3.s64 = 1;
    return;
  }
  if (code == 96u) {
    ctx.r3.s64 = 3;
    return;
  }
  if (code >= 96u && code <= 102u) {
    ctx.r3.s64 = 2;
    return;
  }
  if (code >= 83u && code <= 95u) {
    ctx.r3.s64 = 4;
    return;
  }
  if (code == 106u || code == 110u) {
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82A82BB8 (crackdown2_recomp.149.cpp:20233, 62L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A82BB8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82A82BB8(ctx, base);
    return;
  }
  uint32_t node = LoadBE32(base + ctx.r3.u32);
  const uint32_t target = static_cast<uint32_t>(ctx.r4.u32 + 1u);
  while (node != 0u) {
    const uint32_t hdr = LoadBE32(base + node);
    if ((hdr & 0x4E000000u) == 0u && ((hdr >> 13) & 0xFFFu) == target) {
      ctx.r3.u64 = node;
      return;
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.s64 = 0;
}

// sub_82AA0AD8 (crackdown2_recomp.50.cpp:21119, 67L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82AA0AD8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82AA0AD8(ctx, base);
    return;
  }
  const uint32_t code = (LoadBE32(base + ctx.r3.u32 + 8u) >> 7) & 0x7Fu;
  const uint32_t mask = ctx.r4.u32 & 0x1Eu;
  if (code >= 96u && code <= 102u) {
    const uint32_t rem = mask & 0x0Eu;
    const uint32_t lz = (rem == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(rem)));
    ctx.r3.u64 = (lz >> 5) & 1u;
    return;
  }
  if (code >= 1u && code <= 82u) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t lz = (mask == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(mask)));
  ctx.r3.u64 = (lz >> 5) & 1u;
}

// sub_82B39750 (crackdown2_recomp.23.cpp:22662, 141L, 7c/5u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82B39750) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82B39750(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t kind = ctx.r5.u32;
  if (kind < 1u) {
    float f = static_cast<float>(ctx.f1.f64);
    uint32_t bits = 0u;
    std::memcpy(&bits, &f, sizeof(bits));
    if ((bits & 0x7FFFFFFFu) != 0u && (bits & 0x7F800000u) == 0u) {
      bits &= 0x80000000u;
      std::memcpy(&f, &bits, sizeof(f));
    }
    const float zero = LoadBEF32(base + 0x8211499Cu);
    StoreBE32(base + frame.sp + 80u, 0u);
    StoreBEF32(base + frame.sp + 96u, f);
    StoreBEF32(base + frame.sp + 100u, zero);
    StoreBEF32(base + frame.sp + 104u, zero);
    StoreBEF32(base + frame.sp + 108u, zero);
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    ctx.r5.u64 = frame.sp + 96u;
    ctx.r6.u64 = LoadBE32(base + frame.sp + 80u);
    sub_82B35B28(ctx, base);
    return;
  }
  if (kind == 1u) {
    const double val = ctx.f1.f64;
    const int32_t iv =
        std::isnan(val)
            ? INT_MIN
            : (val >= static_cast<double>(INT_MAX)
                   ? INT_MAX
                   : (val <= static_cast<double>(INT_MIN) ? INT_MIN : static_cast<int32_t>(val)));
    ctx.r3.u64 = self;
    ctx.r4.u64 = static_cast<uint32_t>(iv);
    ctx.r5.s64 = 1;
    sub_82B39648(ctx, base);
    return;
  }
  if (kind >= 3u) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 4800;
    sub_82A5BF70(ctx, base);
  }
  // Preserve ctx.r3 and ctx.f1 across optional sub_82A5BF70, matching PPC.
  const double val = ctx.f1.f64;
  const int64_t iv64 = (std::isnan(val) || val <= -0x1p63)
                           ? INT64_MIN
                           : (val >= 0x1p63 ? INT64_MAX : static_cast<int64_t>(val));
  ctx.r4.u64 = static_cast<uint32_t>(iv64);
  ctx.r5.s64 = 0;
  sub_82B39648(ctx, base);
}

// sub_82B701C8 (crackdown2_recomp.0.cpp:19311, 73L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82B701C8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82B701C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t count = ctx.r4.s32;
  const uint32_t item = ctx.r5.u32;
  if (count > 1) {
    uint32_t slot = item + 32u;
    for (int32_t i = 1; i < count; ++i) {
      if (LoadBE32(base + slot) == self) {
        return;
      }
      slot += 4u;
    }
  }
  const uint32_t list = LoadBE32(base + self + 36u);
  ctx.r3.u64 = list;
  ctx.r4.u64 = LoadBE32(base + list + 4u);
  sub_82B6F7C8(ctx, base);
  StoreBE32(base + ctx.r3.u32, item);
  StoreBE32(base + self + 20u, LoadBE32(base + self + 20u) + 1u);
}

// sub_82BCA448 (crackdown2_recomp.149.cpp:23141, 55L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BCA448) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82BCA448(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t needle = ctx.r5.u32;
  int32_t idx = static_cast<int32_t>(LoadBE8(base + obj + 33u)) - 1;
  if (idx >= 0) {
    const uint8_t n0 = LoadBE8(base + needle);
    uint32_t cur = static_cast<uint32_t>((static_cast<uint32_t>(idx) << 2) + obj);
    do {
      if (LoadBE8(base + cur) == n0 && LoadBE8(base + cur + 1u) == LoadBE8(base + needle + 1u)) {
        StoreBE8(base + out, 1u);
        return;
      }
      --idx;
      cur -= 4u;
    } while (idx >= 0);
  }
  StoreBE8(base + out, 0u);
}

// sub_82BDDA28 (crackdown2_recomp.52.cpp:24532, 124L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82BDDA28) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82BDDA28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const int32_t arg5 = ctx.r5.s32;
  if (static_cast<int32_t>(LoadBE32(base + self + 136u)) != 0) {
    if (arg5 != 0 && static_cast<int32_t>(LoadBE32(base + self + 236u)) != 0) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = arg4;
      ctx.r5.s64 = arg5;
      sub_82260760(ctx, base);
    }
    ctx.r3.u64 = arg4;
    sub_822E38E0(ctx, base);
    return;
  }
  StoreBE32(base + self + 136u, 1u);
  if (arg5 != 0 && static_cast<int32_t>(LoadBE32(base + self + 236u)) != 0) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg4;
    ctx.r5.s64 = arg5;
    sub_82260760(ctx, base);
  }
  ctx.r3.u64 = arg4;
  sub_822E38E0(ctx, base);
  const uint32_t cnt = LoadBE32(base + self + 136u) - 1u;
  StoreBE32(base + self + 136u, cnt);
  if (cnt == 0u && static_cast<int32_t>(LoadBE32(base + self + 132u)) != 0 &&
      LoadBE8(base + self + 144u) == 0u) {
    ctx.r3.u64 = self;
    sub_82BCC520(ctx, base);
  }
}

// sub_82C41A08 (crackdown2_recomp.226.cpp:25239, 69L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82C41A08) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82C41A08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x832D773Cu;
  constexpr uint32_t kObj = 0x832D7338u;
  constexpr uint32_t kInitFlag = 0x83084C0Cu;
  constexpr uint32_t kDtor = 0x830469D0u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + kGuard, guard | 1u);
    if (LoadBE8(base + kInitFlag) != 0u) {
      StoreBE32(base + kObj + 1024u, 0u);
    }
    StoreBE8(base + kInitFlag, 0u);
    ctx.r3.u64 = kDtor;
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.u64 = kObj;
}

// sub_82D5F750 (crackdown2_recomp.122.cpp:29320, 46L, 7c/5u, leaf, i64)
REX_HOOK_RAW(sub_82D5F750) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82D5F750(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 216u, 16u);
  StoreBE32(base + self + 0u, 0u);
  StoreBE32(base + self + 204u, 0u);
  StoreBE32(base + self + 208u, 0u);
  StoreBE32(base + self + 212u, 0u);
  StoreBE32(base + self + 4u, self + 8u);
  StoreBE32(base + self + 8u, 0u);
  uint32_t off = 0u;
  for (uint32_t i = 0u; i < 16u; ++i) {
    const uint32_t base_ptr = LoadBE32(base + self + 4u);
    const uint32_t head = LoadBE32(base + self + 0u);
    const uint32_t node = static_cast<uint32_t>(base_ptr + off);
    off += 12u;
    StoreBE32(base + node + 8u, head);
    StoreBE32(base + self + 0u, static_cast<uint32_t>(node + 4u));
  }
}

// sub_82DADB70 (crackdown2_recomp.185.cpp:27724, 61L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82DADB70) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DADB70(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  StoreBE32(base + node + 28u, 0u);
  StoreBE32(base + node + 24u, 0u);
  StoreBE32(base + node + 20u, 0u);
  uint32_t cur = LoadBE32(base + tree);
  if (cur == 0u) {
    StoreBE32(base + tree, node);
    StoreBE32(base + node + 20u, tree);
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t parent = tree;
  uint32_t key = node;
  for (;;) {
    if (cur == node) {
      ctx.r3.u64 = cur;
      return;
    }
    parent = cur;
    const uint32_t dir = (key >> 31) & 1u;
    key <<= 1;
    const uint32_t field_off = (dir + 6u) << 2;
    cur = LoadBE32(base + parent + field_off);
    if (cur == 0u) {
      StoreBE32(base + parent + field_off, node);
      StoreBE32(base + node + 20u, parent);
      ctx.r3.s64 = 0;
      return;
    }
  }
}

// sub_82DADDC0 (crackdown2_recomp.0.cpp:25631, 51L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82DADDC0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82DADDC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t key_arg = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  StoreBE32(base + node + 0u, node);
  StoreBE32(base + node + 4u, node);
  ctx.r3.u64 = key_arg;
  ctx.r4.u64 = node;
  sub_82DADBD8(ctx, base);
  const uint32_t existing = ctx.r3.u32;
  if (existing != 0u) {
    const uint32_t prev = LoadBE32(base + existing + 4u);
    StoreBE32(base + node + 0u, existing);
    StoreBE32(base + node + 4u, prev);
    StoreBE32(base + existing + 4u, node);
    StoreBE32(base + LoadBE32(base + node + 4u) + 0u, node);
  }
}

// sub_82E1B1E8 (crackdown2_recomp.27.cpp:31701, 70L, 7c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82E1B1E8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E1B1E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = out;
  sub_82E1B110(ctx, base);
  StoreBE8(base + self + 21u, 0u);
  const uint32_t pos = LoadBE32(base + self + 44u);
  const uint32_t end = LoadBE32(base + self + 48u);
  if (static_cast<int32_t>(end - pos) < 1) {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    sub_82E19860(ctx, base);
  }
  const uint32_t cur = LoadBE32(base + self + 44u);
  const uint32_t buf = LoadBE32(base + self + 60u);
  const uint8_t ch = LoadBE8(base + buf + cur);
  StoreBE32(base + self + 44u, cur + 1u);
  StoreBE8(base + out, ch);
}

// sub_82E83608 (crackdown2_recomp.218.cpp:28658, 140L, 7c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E83608) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82E83608(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t pos = ctx.r4.u32;
  const uint32_t out = ctx.r5.u32;
  const uint32_t pages = LoadBE32(base + LoadBE32(base + obj) + 12u);
  auto read_byte = [&](uint32_t idx) -> uint32_t {
    const uint32_t page = LoadBE32(base + pages + ((idx >> 10) & 0x3FFFFCu));
    return LoadBE8(base + page + (idx & 0xFFFu));
  };
  const uint32_t b0 = read_byte(pos);
  const uint32_t tag = b0 & 0x3u;
  uint32_t val = b0 >> 2;
  uint32_t len = 1u;
  if (tag == 1u) {
    len = 2u;
    val |= (read_byte(pos + 1u) << 6);
  } else if (tag == 2u) {
    len = 3u;
    const uint32_t b2 = read_byte(pos + 2u);
    const uint32_t b1 = read_byte(pos + 1u);
    val |= (((b2 << 8) | b1) << 6);
  } else if (tag == 3u) {
    len = 4u;
    const uint32_t b3 = read_byte(pos + 3u);
    const uint32_t b2 = read_byte(pos + 2u);
    const uint32_t b1 = read_byte(pos + 1u);
    val |= (((((b3 << 8) | b2) << 8) | b1) << 6);
  }
  StoreBE32(base + out, val);
  ctx.r3.s64 = static_cast<int64_t>(len);
}

// sub_82EC93C0 (crackdown2_recomp.95.cpp:31906, 8L, 7c/5u, leaf, i64)
REX_HOOK_RAW(sub_82EC93C0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82EC93C0(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 48u);
}

// sub_82ECF7A8 (crackdown2_recomp.204.cpp:29620, 38L, 7c/5u, dir, i64)
REX_HOOK_RAW(sub_82ECF7A8) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82ECF7A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  StoreBE32(base + frame.sp + 80u, 1u);
  StoreBE32(base + frame.sp + 84u, ctx.r4.u32);
  StoreBE32(base + frame.sp + 88u, ctx.r5.u32);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = arg3;
  ctx.r5.s64 = 1;
  sub_82ECF700(ctx, base);
}

// sub_822513F0 (crackdown2_recomp.194.cpp:941, 97L, 7c/4u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_822513F0) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_822513F0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t key = ctx.r4.s32;
  for (uint32_t i = 0u; i < 4u; ++i) {
    const uint32_t off = i * 208u;
    if (static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + self + 376u + off))) == key) {
      ctx.f1.f64 = static_cast<double>(LoadBEF32(base + self + 288u + off));
      return;
    }
  }
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
}

// sub_823AC708 (crackdown2_recomp.139.cpp:3925, 66L, 7c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_823AC708) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_823AC708(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = idx;
  sub_822F0668(ctx, base);
  const uint32_t entry = static_cast<uint32_t>(idx + self);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint8_t b = LoadBE8(base + entry + 119u);
    ctx.r3.u64 = (b >= 3u) ? 1u : 0u;
    return;
  }
  ctx.r3.u64 = LoadBE8(base + entry + 112u);
}

// sub_82405548 (crackdown2_recomp.232.cpp:5077, 84L, 7c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82405548) {
  if (!Wave25NativeHooksEnabled() || !base) {
    __imp__sub_82405548(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x83A061E0u;
  constexpr uint32_t kObj = 0x83A061E8u;
  constexpr uint32_t kInitFlag = 0x832B69ECu;
  constexpr uint32_t kDtor = 0x83039AA8u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + kGuard, guard | 1u);
    if (LoadBE8(base + kInitFlag) != 0u) {
      StoreBE32(base + kObj + 64u, 0u);
    }
    StoreBE8(base + kInitFlag, 0u);
    ctx.r3.u64 = kDtor;
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.u64 = kObj;
}
