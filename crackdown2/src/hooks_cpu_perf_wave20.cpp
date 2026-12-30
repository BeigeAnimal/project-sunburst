// Wave 20 native C++ replacements for Crackdown 2 recompiled functions.
// 180 clean hooks across crackdown2_recomp.*.cpp (callers 17..15, <=200L,
// excluding varargs thunks sub_82F13C70, sub_82F1B4E0, sub_828B30D8,
// sub_82DA6568, sub_828FA930).
// Every hook is guarded by Wave20NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE20 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {


inline bool Wave20NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE20");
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

// ===== Wave 20 Part 1 (45 hooks) =====

// sub_8220DD28 (crackdown2_recomp.248.cpp:225, 90L, 17c/17u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_8220DD28) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8220DD28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self + 44u);
  if (cur != LoadBE32(base + self + 48u)) {
    const uint32_t vec = self + 40u;
    const uint32_t next_ptr = cur + 4u;
    do {
      const uint32_t obj = LoadBE32(base + cur);
      if (obj != 0) {
        const uint32_t vtbl = LoadBE32(base + obj);
        ctx.r3.u64 = obj;
        ctx.r4.s64 = 1;
        ctx.ctr.u64 = LoadBE32(base + vtbl);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      const uint32_t vec_end = LoadBE32(base + vec + 8u);
      const int32_t count = static_cast<int32_t>(PpcSraw(vec_end - next_ptr, 2));
      if (count > 0) {
        const uint32_t bytes = static_cast<uint32_t>(count) << 2;
        ctx.r3.u64 = cur;
        ctx.r4.u64 = bytes;
        ctx.r5.u64 = next_ptr;
        ctx.r6.u64 = bytes;
        sub_82F17B20(ctx, base);
      }
      StoreBE32(base + vec + 8u, LoadBE32(base + vec + 8u) - 4u);
    } while (cur != LoadBE32(base + self + 48u));
  }
  StoreBE8(base + self + 19u, 1);
}

// sub_823A0C38 (crackdown2_recomp.70.cpp:3157, 185L, 17c/16u, dir+ind, r14+,lr,fp,i64,bctrl)
REX_HOOK_RAW(sub_823A0C38) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823A0C38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 5204u) == 0) {
    return;
  }
  const double f0 = static_cast<double>(LoadBEF32(base + 0x820E9B9Cu));
  const double f1 = ctx.f1.f64;
  const double f12 = static_cast<double>(static_cast<float>(f0 - f1));
  const double f13 = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  const bool lt_or_unord = std::isnan(f12) || std::isnan(f13) || (f12 < f13);
  const uint32_t tbl_off = lt_or_unord ? 4u : 0u;
  const double f11 = static_cast<double>(LoadBEF32(base + 0x820F8CE8u + tbl_off));
  const double f10 = (f11 >= 0.0) ? f0 : f1;
  StoreBEF32(base + self + 10496u, static_cast<float>(f10));
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  sub_82550520(ctx, base);
  uint32_t obj = LoadBE32(base + self + 2060u);
  uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 116u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint8_t flag = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
  obj = LoadBE32(base + self + 2060u);
  vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.r4.s64 = 1;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 108u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (flag != 0) {
    obj = LoadBE32(base + self + 2060u);
    vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.s64 = 1;
    ctx.r5.s64 = 0;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 112u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint64_t q0 = LoadBE64(base + self + 192u);
    const uint64_t q1 = LoadBE64(base + self + 200u);
    const uint32_t tmp_sp = frame.sp + 80u;
    StoreBE64(base + tmp_sp, q0);
    StoreBE64(base + tmp_sp + 8u, q1);
    obj = LoadBE32(base + self + 2060u);
    vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = tmp_sp;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 40u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_823CDBF0 (crackdown2_recomp.102.cpp:4240, 11L, 17c/11u, pure_leaf, )
REX_HOOK_RAW(sub_823CDBF0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823CDBF0(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r3.u32, 0x820F9A84u);
}

// sub_82438B68 (crackdown2_recomp.227.cpp:5654, 112L, 17c/12u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82438B68) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82438B68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t off = ctx.r4.u32;
  uint32_t count = ctx.r5.u32;
  if (LoadBE32(base + self + 20u) < off) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = off;
    ctx.r5.u64 = count;
    sub_82F15FD0(ctx, base);
  }
  const uint32_t size = LoadBE32(base + self + 20u);
  const uint32_t rem = size - off;
  if (rem < count) {
    count = rem;
  }
  if (count != 0) {
    const uint32_t cap = LoadBE32(base + self + 24u);
    const uint32_t buf_slot = self + 4u;
    const uint32_t data = (cap < 16u) ? buf_slot : LoadBE32(base + buf_slot);
    const uint32_t dst = data + off;
    const uint32_t src = dst + count;
    ctx.r3.u64 = dst;
    ctx.r4.u64 = cap - off;
    ctx.r5.u64 = src;
    ctx.r6.u64 = rem - count;
    sub_82F17B20(ctx, base);
    const uint32_t new_size = LoadBE32(base + self + 20u) - count;
    const uint32_t new_cap = LoadBE32(base + self + 24u);
    StoreBE32(base + self + 20u, new_size);
    const uint32_t term_base = (new_cap < 16u) ? buf_slot : LoadBE32(base + buf_slot);
    StoreBE8(base + term_base + new_size, 0);
  }
  ctx.r3.u64 = self;
}

// sub_82456070 (crackdown2_recomp.49.cpp:6062, 162L, 17c/15u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_82456070) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82456070(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t count = ctx.r5.u32;
  bool inside = false;
  if (ptr != 0) {
    const uint32_t cap = LoadBE32(base + self + 24u);
    const uint32_t buf_slot = self + 4u;
    const uint32_t data = (cap < 16u) ? buf_slot : LoadBE32(base + buf_slot);
    if (ptr >= data) {
      const uint32_t size = LoadBE32(base + self + 20u);
      if (static_cast<uint32_t>(size + data) > ptr) {
        inside = true;
      }
    }
  }
  if (inside) {
    const uint32_t cap = LoadBE32(base + self + 24u);
    const uint32_t data = (cap < 16u) ? (self + 4u) : LoadBE32(base + self + 4u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = self;
    ctx.r5.u64 = ptr - data;
    ctx.r6.u64 = count;
    sub_82438A70(ctx, base);
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = count;
  ctx.r5.s64 = 0;
  sub_82438DF0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0) {
    const uint32_t cap = LoadBE32(base + self + 24u);
    const uint32_t buf_slot = self + 4u;
    const uint32_t dst = (cap < 16u) ? buf_slot : LoadBE32(base + buf_slot);
    ctx.r3.u64 = dst;
    ctx.r4.u64 = cap;
    ctx.r5.u64 = ptr;
    ctx.r6.u64 = count;
    sub_82F17BE0(ctx, base);
    const uint32_t new_cap = LoadBE32(base + self + 24u);
    StoreBE32(base + self + 20u, count);
    const uint32_t term_base = (new_cap < 16u) ? buf_slot : LoadBE32(base + buf_slot);
    StoreBE8(base + term_base + count, 0);
  }
  ctx.r3.u64 = self;
}

// sub_8245A9B8 (crackdown2_recomp.181.cpp:6064, 107L, 17c/13u, dir, r14+,lr)
REX_HOOK_RAW(sub_8245A9B8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8245A9B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const int32_t new_state = ctx.r4.s32;
  const int32_t cur_state = static_cast<int32_t>(LoadBE32(base + self + 760u));
  if (LoadBE8(base + self + 837u) != 0 && cur_state != 12) {
    if (LoadBE8(base + self + 838u) == 0) {
      if (new_state == cur_state) {
        return;
      }
      if (cur_state < 12) {
        const uint32_t off = static_cast<uint32_t>(cur_state) * 12u;
        const uint32_t head = LoadBE32(base + self + off + 620u);
        for (uint32_t node = LoadBE32(base + head); node != head; node = LoadBE32(base + node)) {
          ctx.r3.u64 = LoadBE32(base + node + 8u);
          sub_823DDFC8(ctx, base);
        }
      }
    }
    StoreBE32(base + self + 764u, static_cast<uint32_t>(new_state));
    StoreBE8(base + self + 838u, 1);
    return;
  }
  if (new_state != cur_state) {
    StoreBE32(base + self + 764u, static_cast<uint32_t>(new_state));
    StoreBE8(base + self + 838u, 1);
    ctx.r3.u64 = self;
    sub_8245AA70(ctx, base);
  }
}

// sub_824869A8 (crackdown2_recomp.204.cpp:5521, 87L, 17c/1u, pure_leaf, )
REX_HOOK_RAW(sub_824869A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_824869A8(ctx, base);
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x838009B8u);
  if (mgr == 0) {
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t count = LoadBE8(base + mgr + 192u);
  const uint32_t src = 0x830A6788u + idx * 12u;
  const uint32_t dst = mgr + count * 12u;
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  StoreBE32(base + dst + 8u, LoadBE32(base + src + 8u));
  const uint8_t new_count = static_cast<uint8_t>(LoadBE8(base + mgr + 192u) + 1u);
  StoreBE8(base + mgr + 192u, new_count);
  const uint32_t end = mgr + static_cast<uint32_t>(new_count) * 12u;
  for (uint32_t p = mgr; p != end; p += 12u) {
    if (LoadBE32(base + p) == idx) {
      StoreBE32(base + p + 8u, 1);
      return;
    }
  }
}

// sub_82647AF8 (crackdown2_recomp.197.cpp:10783, 144L, 17c/16u, dir, r14+,lr,hc:5)
REX_HOOK_RAW(sub_82647AF8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82647AF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  const uint32_t self = ctx.r3.u32;
  const uint32_t path = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  const uint32_t old_handle = LoadBE32(base + self + 4u);
  if (old_handle != 0xFFFFFFFFu) {
    ctx.r3.u64 = old_handle;
    sub_82954E58(ctx, base);
    StoreBE32(base + self + 4u, 0xFFFFFFFFu);
  }
  if (LoadBE16(base + path) == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE32(base + self + 8u, 1);
  const uint32_t wstr = frame.sp + 80u;
  const uint32_t astr = frame.sp + 112u;
  ctx.r3.u64 = wstr;
  ctx.r4.u64 = path;
  sub_82438348(ctx, base);
  ctx.r3.u64 = astr;
  ctx.r4.u64 = wstr;
  sub_824DD8D0(ctx, base);
  if (LoadBE32(base + frame.sp + 104u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 84u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + frame.sp + 100u, 0);
  StoreBE32(base + frame.sp + 104u, 7);
  StoreBE16(base + frame.sp + 84u, 0);
  const uint32_t acap = LoadBE32(base + frame.sp + 136u);
  const uint32_t cstr = (acap >= 16u) ? LoadBE32(base + frame.sp + 116u) : (frame.sp + 116u);
  ctx.r3.u64 = cstr;
  ctx.r4.u64 = arg5;
  ctx.r5.s64 = 1;
  ctx.r6.s64 = 0;
  ctx.r7.s64 = 3;
  ctx.r8.u64 = arg6;
  ctx.r9.s64 = 0;
  sub_829553B0(ctx, base);
  StoreBE32(base + self + 4u, ctx.r3.u32);
  ctx.r3.u64 = astr;
  sub_823D0E80(ctx, base);
  sub_82955B00(ctx, base);
  ctx.r3.u64 = (LoadBE32(base + self + 4u) != 0xFFFFFFFFu) ? 1u : 0u;
}

// sub_8264AA68 (crackdown2_recomp.117.cpp:10630, 195L, 17c/7u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8264AA68) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8264AA68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t key = ctx.r3.u32;
  sub_8264A758(ctx, base);
  const uint32_t tbl = ctx.r3.u32;
  uint32_t hash = 0x811C9DC5u;
  uint32_t p = key;
  uint8_t ch = LoadBE8(base + p);
  while (ch != 0) {
    hash = (hash * 0x01000193u) ^ ch;
    ++p;
    ch = LoadBE8(base + p);
  }
  const uint32_t mask = LoadBE32(base + tbl + 49188u);
  const uint32_t bucket = mask & hash;
  uint32_t node = LoadBE32(base + tbl + bucket * 20u + 28712u);
  while (node != 0) {
    if (LoadBE32(base + node + 8u) == hash) {
      const uint32_t s1 = LoadBE32(base + node + 16u);
      if (std::strcmp(reinterpret_cast<const char*>(base + s1),
                      reinterpret_cast<const char*>(base + key)) == 0) {
        const uint32_t val_ptr = node + 20u;
        if (val_ptr == 0) {
          ctx.r3.u64 = 0x831F6700u;
          return;
        }
        const uint32_t val = LoadBE32(base + val_ptr);
        if (val == 0xFFFFFFFFu) {
          ctx.r3.u64 = 0x831F6700u;
          return;
        }
        const uint32_t sp_val = frame.sp + 80u;
        const uint32_t sp_iter = frame.sp + 84u;
        StoreBE32(base + sp_val, val);
        sub_8264A7C0(ctx, base);
        ctx.r4.u64 = ctx.r3.u32;
        ctx.r3.u64 = sp_iter;
        ctx.r5.u64 = sp_val;
        sub_82F07850(ctx, base);
        const uint32_t it = LoadBE32(base + ctx.r3.u32);
        sub_8264A7C0(ctx, base);
        if (it == LoadBE32(base + ctx.r3.u32 + 4u)) {
          ctx.r3.u64 = 0x831F6700u;
          return;
        }
        ctx.r3.u64 = LoadBE32(base + it + 16u);
        return;
      }
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.u64 = 0x831F6700u;
}

// sub_8264E928 (crackdown2_recomp.201.cpp:10441, 93L, 17c/17u, pure_leaf, )
REX_HOOK_RAW(sub_8264E928) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8264E928(ctx, base);
    return;
  }
  const uint32_t iter_ptr = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + iter_ptr);
  if (LoadBE8(base + node + 21u) != 0) {
    StoreBE32(base + iter_ptr, LoadBE32(base + node + 8u));
    return;
  }
  uint32_t left = LoadBE32(base + node);
  if (LoadBE8(base + left + 21u) == 0) {
    uint32_t right = LoadBE32(base + left + 8u);
    while (LoadBE8(base + right + 21u) == 0) {
      left = right;
      right = LoadBE32(base + right + 8u);
    }
    StoreBE32(base + iter_ptr, left);
    return;
  }
  uint32_t parent = LoadBE32(base + node + 4u);
  while (LoadBE8(base + parent + 21u) == 0 &&
         LoadBE32(base + iter_ptr) == LoadBE32(base + parent)) {
    StoreBE32(base + iter_ptr, parent);
    parent = LoadBE32(base + parent + 4u);
  }
  if (LoadBE8(base + LoadBE32(base + iter_ptr) + 21u) == 0) {
    StoreBE32(base + iter_ptr, parent);
  }
}

// sub_8282B490 (crackdown2_recomp.42.cpp:15225, 127L, 17c/10u, tailcall_only, tail)
REX_HOOK_RAW(sub_8282B490) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8282B490(ctx, base);
    return;
  }
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  const uint32_t mgr = LoadBE32(base + 0x838015D8u);
  const uint32_t entry_off = arg4 * 20u;
  if ((LoadBE8(base + mgr + 135u) & 0x2u) == 0) {
    StoreBE32(base + LoadBE32(base + mgr + 20u) + LoadBE16(base + mgr + 128u), arg3);
    StoreBE16(base + LoadBE32(base + mgr + 48u) + entry_off + 16u, LoadBE16(base + mgr + 130u));
    StoreBE8(base + LoadBE32(base + mgr + 48u) + entry_off + 18u, static_cast<uint8_t>(arg6));
    const uint32_t next_idx = arg4 + 1u;
    if (static_cast<int32_t>(next_idx) > static_cast<int32_t>(LoadBE16(base + mgr + 132u))) {
      StoreBE16(base + mgr + 132u, static_cast<uint16_t>(next_idx));
    }
    StoreBE16(base + mgr + 128u, static_cast<uint16_t>(LoadBE16(base + mgr + 128u) + 4u));
    StoreBE16(base + mgr + 130u, static_cast<uint16_t>(LoadBE16(base + mgr + 130u) + 4u));
  }
  const uint16_t slot = LoadBE16(base + LoadBE32(base + mgr + 48u) + entry_off + 16u);
  StoreBE32(base + slot + LoadBE32(base + mgr + 20u), arg3);
  const uint8_t b_idx = static_cast<uint8_t>(LoadBE32(base + mgr + 16u) & 0xFFu);
  const uint32_t entry_ptr = LoadBE32(base + mgr + 48u) + entry_off;
  const uint8_t flags = LoadBE8(base + b_idx + entry_ptr);
  if ((flags & 0x18u) != 0) {
    StoreBE8(base + b_idx + entry_ptr, static_cast<uint8_t>(flags & ~0x08u));
    return;
  }
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = arg3;
  ctx.r5.u64 = arg4;
  ctx.r6.u64 = arg5;
  sub_8282D558(ctx, base);
}

// sub_8282BDF0 (crackdown2_recomp.56.cpp:15665, 88L, 17c/11u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8282BDF0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8282BDF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  if (LoadBE8(base + self + 136u) == 199u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg5;
    sub_8282DAB8(ctx, base);
    if (ctx.r3.u32 == arg5) {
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
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + out_ptr);
  ctx.r5.u64 = arg5;
  sub_8282C658(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_8282C038 (crackdown2_recomp.141.cpp:15809, 92L, 17c/10u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8282C038) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8282C038(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  if (LoadBE8(base + self + 136u) == 199u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg5;
    sub_8282DAB8(ctx, base);
    if (ctx.r3.u32 == arg5) {
      ctx.r3.u64 = self + 32u;
      ctx.r4.u64 = arg6;
      sub_828187C8(ctx, base);
      StoreBE32(base + out_ptr, ctx.r3.u32);
      ctx.r3.s64 = 1;
      return;
    }
    if (LoadBE8(base + self + 139u) == 1u) {
      StoreBE32(base + self + 36u, LoadBE32(base + self + 36u) - LoadBE8(base + self + 134u));
    }
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + out_ptr);
  ctx.r5.u64 = arg5;
  ctx.r6.u64 = arg6;
  sub_8282CA30(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82896070 (crackdown2_recomp.183.cpp:15976, 80L, 17c/17u, dir, lr,hc:1)
REX_HOOK_RAW(sub_82896070) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82896070(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  bool cond = (LoadBE32(base + 0x838016ACu) != 0);
  if (!cond) {
    const uint32_t obj = LoadBE32(base + 0x838016A4u);
    if (obj != 0 && LoadBE8(base + obj + 460u) != 0 && LoadBE8(base + obj + 459u) == 0) {
      cond = true;
    }
  }
  if (!cond) {
    sub_828B1980(ctx, base);
    cond = ((ctx.r3.u32 & 0xFFu) != 0);
  }
  ctx.r3.u64 = cond ? 1u : 0u;
}

// sub_828D0B70 (crackdown2_recomp.131.cpp:16469, 77L, 17c/16u, dir, r14+,lr,imp:2,hc:4)
REX_HOOK_RAW(sub_828D0B70) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_828D0B70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 4;
  ctx.r4.s64 = 16;
  sub_8264CF78(ctx, base);
  const uint32_t ptr = ctx.r3.u32;
  sub_8264D4C8(ctx, base);
  const uint32_t tag = ctx.r3.u32;
  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = tag;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = ptr;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 16;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = ptr;
}

// sub_82902428 (crackdown2_recomp.190.cpp:17233, 71L, 17c/8u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82902428) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82902428(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t head = ctx.r4.u32;
  const uint32_t val_ptr = ctx.r5.u32;
  const uint32_t old_prev = LoadBE32(base + head + 4u);
  sub_8245A558(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0) {
    StoreBE32(base + node, head);
  }
  const uint32_t slot4 = node + 4u;
  if (slot4 != 0) {
    StoreBE32(base + slot4, old_prev);
  }
  const uint32_t slot8 = node + 8u;
  if (slot8 != 0) {
    StoreBE32(base + slot8, LoadBE32(base + val_ptr));
  }
  ctx.r3.u64 = self;
  ctx.r4.s64 = 1;
  sub_82842758(ctx, base);
  StoreBE32(base + head + 4u, node);
  StoreBE32(base + LoadBE32(base + slot4), node);
}

// sub_82904870 (crackdown2_recomp.88.cpp:16358, 164L, 17c/4u, dir, r14+,lr,fp,i64)
REX_HOOK_RAW(sub_82904870) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82904870(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  constexpr uint32_t kVec = 0x83A05708u;
  const uint32_t elem_ptr = ctx.r3.u32;
  auto div24 = [](int32_t diff) -> uint32_t {
    return static_cast<uint32_t>(diff / 24);
  };
  uint32_t first = LoadBE32(base + kVec + 4u);
  uint32_t end_cap = LoadBE32(base + kVec + 12u);
  uint32_t last = LoadBE32(base + kVec + 8u);
  uint32_t cap = (first == 0) ? 0u : div24(static_cast<int32_t>(end_cap - first));
  uint32_t size = div24(static_cast<int32_t>(last - first));
  if (size == cap) {
    const double f_cap = static_cast<double>(static_cast<int64_t>(cap));
    const double f11 = static_cast<double>(static_cast<float>(f_cap));
    const double c0 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    const double c1 = static_cast<double>(LoadBEF32(base + 0x820008C4u));
    const double c2 = static_cast<double>(LoadBEF32(base + 0x82114960u));
    const double f10 = static_cast<double>(static_cast<float>(f11 + c0));
    const double f9 = static_cast<double>(static_cast<float>(std::fma(f10, c1, c2)));
    const int64_t new_cap64 = std::isnan(f9) ? INT64_MIN
        : (f9 >= 0x1p63) ? INT64_MAX
        : (f9 <= -0x1p63) ? INT64_MIN
        : static_cast<int64_t>(f9);
    ctx.r3.u64 = static_cast<uint32_t>(static_cast<uint64_t>(new_cap64));
    sub_829052A8(ctx, base);
    end_cap = LoadBE32(base + kVec + 12u);
    last = LoadBE32(base + kVec + 8u);
    first = LoadBE32(base + kVec + 4u);
  }
  cap = (first == 0) ? 0u : div24(static_cast<int32_t>(end_cap - first));
  size = div24(static_cast<int32_t>(last - first));
  if (size < cap) {
    if (last != 0) {
      StoreBE64(base + last, LoadBE64(base + elem_ptr));
      StoreBE64(base + last + 8u, LoadBE64(base + elem_ptr + 8u));
      StoreBE64(base + last + 16u, LoadBE64(base + elem_ptr + 16u));
    }
    StoreBE32(base + kVec + 8u, last + 24u);
    return;
  }
  ctx.r3.u64 = last;
  ctx.r4.u64 = elem_ptr;
  sub_829058F8(ctx, base);
}

// sub_82918F58 (crackdown2_recomp.86.cpp:17289, 72L, 17c/14u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82918F58) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82918F58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t off = idx << 2;
  if (static_cast<uint32_t>(LoadBE32(base + self + 48u) + off) > LoadBE32(base + self + 52u)) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = idx;
    sub_8235BC58(ctx, base);
    if (static_cast<uint32_t>(LoadBE32(base + self + 48u) + off) > LoadBE32(base + self + 52u)) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = idx;
      sub_8232A688(ctx, base);
      if (ctx.r3.u32 == 0 &&
          static_cast<uint32_t>(LoadBE32(base + self + 48u) + off) > LoadBE32(base + self + 52u)) {
        return;
      }
    }
  }
  ctx.r3.u64 = LoadBE32(base + self + 48u);
}

// sub_829443A8 (crackdown2_recomp.151.cpp:17782, 79L, 17c/9u, pure_leaf, )
REX_HOOK_RAW(sub_829443A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829443A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  int32_t count = ctx.r4.s32;
  const uint32_t out_ptr = ctx.r5.u32;
  uint32_t cur = LoadBE32(base + self + 20u);
  if (count > 0) {
    const uint32_t begin = LoadBE32(base + self + 40u);
    do {
      if (cur <= begin) {
        break;
      }
      const uint32_t flags = LoadBE32(base + cur + 8u);
      count = static_cast<int32_t>(static_cast<uint32_t>(count) - 1u);
      if ((flags & 1u) == 0) {
        count = static_cast<int32_t>(static_cast<uint32_t>(count) - LoadBE32(base + cur + 20u));
      }
      cur -= 24u;
    } while (count > 0);
    if (count > 0) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  const uint32_t begin = LoadBE32(base + self + 40u);
  if (cur == begin) {
    ctx.r3.s64 = 0;
    return;
  }
  if (count < 0) {
    StoreBE32(base + out_ptr + 92u, 0);
  } else {
    StoreBE32(base + out_ptr + 92u, static_cast<uint32_t>(static_cast<int32_t>(cur - begin) / 24));
  }
  ctx.r3.s64 = 1;
}

// sub_829521A0 (crackdown2_recomp.77.cpp:18904, 127L, 17c/11u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_829521A0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829521A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  int32_t count = ctx.r5.s32;
  if (static_cast<int32_t>(LoadBE32(base + self + 12u)) != 0) {
    if (count == 0) {
      return;
    }
    uint32_t out_cursor = dst + static_cast<uint32_t>(count);
    do {
      const uint32_t stream = LoadBE32(base + self + 4u);
      count = static_cast<int32_t>(static_cast<uint32_t>(count) - 1u);
      const uint32_t avail = LoadBE32(base + stream);
      StoreBE32(base + stream, avail - 1u);
      int32_t ch = 0;
      if (avail != 0) {
        const uint32_t s = LoadBE32(base + self + 4u);
        const uint32_t ptr = LoadBE32(base + s + 4u);
        ch = static_cast<int32_t>(LoadBE8(base + ptr));
        StoreBE32(base + s + 4u, ptr + 1u);
      } else {
        ctx.r3.u64 = LoadBE32(base + self + 4u);
        sub_8294C0D0(ctx, base);
        ch = ctx.r3.s32;
      }
      if (ch == -1) {
        ctx.r3.u64 = LoadBE32(base + self);
        ctx.r4.u64 = 0x82021804u;
        ctx.r5.u64 = LoadBE32(base + self + 16u);
        sub_82945190(ctx, base);
      }
      --out_cursor;
      StoreBE8(base + out_cursor, static_cast<uint8_t>(ch));
    } while (count != 0);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + self + 4u);
  sub_8294C1F0(ctx, base);
  if (ctx.r3.s32 != 0) {
    ctx.r3.u64 = LoadBE32(base + self);
    ctx.r4.u64 = 0x82021804u;
    ctx.r5.u64 = LoadBE32(base + self + 16u);
    sub_82945190(ctx, base);
  }
}

// sub_82953348 (crackdown2_recomp.166.cpp:17691, 52L, 17c/12u, tailcall_only, tail)
REX_HOOK_RAW(sub_82953348) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82953348(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t head_ptr = ctx.r4.u32;
  const int32_t new_val = ctx.r5.s32;
  if (new_val == -1) {
    return;
  }
  uint32_t cur = LoadBE32(base + head_ptr);
  if (static_cast<int32_t>(cur) == -1) {
    StoreBE32(base + head_ptr, static_cast<uint32_t>(new_val));
    return;
  }
  const uint32_t arr = LoadBE32(base + LoadBE32(base + self) + 12u);
  uint32_t prev = 0;
  do {
    prev = cur;
    const uint32_t word = LoadBE32(base + arr + (cur << 2));
    const uint32_t field = (word >> 6) & 0x3FFFFu;
    const int32_t delta = static_cast<int32_t>(field - 0x1FFFFu);
    if (delta == -1) {
      break;
    }
    cur = static_cast<uint32_t>(static_cast<int32_t>(prev) + delta + 1);
  } while (static_cast<int32_t>(cur) != -1);
  ctx.r3.u64 = self;
  ctx.r4.u64 = prev;
  ctx.r5.u64 = static_cast<uint32_t>(new_val);
  sub_82952FC0(ctx, base);
}

// sub_82955860 (crackdown2_recomp.225.cpp:18237, 105L, 17c/15u, dir, r14+,lr,imp:3)
REX_HOOK_RAW(sub_82955860) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82955860(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t handle = ctx.r3.u32;
  const uint32_t cpu = ctx.r4.u32;
  int32_t status = static_cast<int32_t>(0xC000000Du);
  if (cpu < 6u) {
    const uint32_t obj_slot = frame.sp + 80u;
    const uint32_t prev_slot = frame.sp + 84u;
    ctx.r3.u64 = handle;
    ctx.r4.u64 = LoadBE32(base + 0x820007A4u);
    ctx.r5.u64 = obj_slot;
    __imp__ObReferenceObjectByHandle(ctx, base);
    status = ctx.r3.s32;
    if (status >= 0) {
      ctx.r3.u64 = LoadBE32(base + obj_slot);
      ctx.r4.u64 = PpcSlw(1u, cpu);
      ctx.r5.u64 = prev_slot;
      __imp__KeSetAffinityThread(ctx, base);
      status = ctx.r3.s32;
      ctx.r3.u64 = LoadBE32(base + obj_slot);
      __imp__ObDereferenceObject(ctx, base);
    }
  }
  if (status < 0) {
    ctx.r3.s64 = status;
    sub_82959EA8(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  const uint32_t prev_mask = LoadBE32(base + frame.sp + 84u);
  if (prev_mask == 0) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = 31u - static_cast<uint32_t>(__builtin_clz(prev_mask));
}

// sub_829A2FF8 (crackdown2_recomp.159.cpp:17940, 7L, 17c/14u, pure_leaf, tiny)
REX_HOOK_RAW(sub_829A2FF8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829A2FF8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 8u);
}

// sub_829AF5C8 (crackdown2_recomp.231.cpp:18719, 20L, 17c/11u, tailcall_only, tail,bctr,hc:1)
REX_HOOK_RAW(sub_829AF5C8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829AF5C8(ctx, base);
    return;
  }
  const uint32_t fn = LoadBE32(base + ctx.r3.u32 + 1360u);
  if (fn != 0) {
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    return;
  }
  ctx.r4.u64 = 0x8202BB64u;
  sub_829A7C40(ctx, base);
}

// sub_829E4A48 (crackdown2_recomp.121.cpp:19320, 44L, 17c/14u, pure_leaf, )
REX_HOOK_RAW(sub_829E4A48) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829E4A48(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (src == 0) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  StoreBE32(base + dst + 96u, LoadBE32(base + src + 96u));
  StoreBE32(base + dst + 100u, LoadBE32(base + src + 100u));
  StoreBE32(base + dst + 104u, LoadBE32(base + src + 104u));
  StoreBE32(base + dst + 108u, LoadBE32(base + src + 108u));
  StoreBE32(base + dst + 112u, LoadBE32(base + src + 112u));
  StoreBE32(base + dst + 116u, LoadBE32(base + src + 116u));
  ctx.r3.s64 = 0;
}

// sub_82A17330 (crackdown2_recomp.0.cpp:16308, 46L, 17c/9u, pure_leaf, )
REX_HOOK_RAW(sub_82A17330) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A17330(ctx, base);
    return;
  }
  const uint32_t v = ctx.r3.u32;
  const bool match = (v == 0x60500000u) || (v == 0x60A00000u) || (v == 0x60000000u) ||
                     (v == 0x72E00000u) || (v == 0x60700000u) || (v == 0x60F00000u);
  ctx.r3.s64 = match ? 1 : 0;
}

// sub_82A50DC8 (crackdown2_recomp.237.cpp:20461, 46L, 17c/13u, dir, r14+,lr)
REX_HOOK_RAW(sub_82A50DC8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A50DC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x820549D8u;
  sub_82A628B8(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x82032F04u;
  sub_82A628B8(ctx, base);
  StoreBE32(base + self + 8u, 1);
}

// sub_82A6EF58 (crackdown2_recomp.41.cpp:20534, 150L, 17c/13u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82A6EF58) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A6EF58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t req_size = ctx.r4.u32;
  uint32_t cur_size = req_size + 4u;
  uint32_t block = 0;
  uint32_t bucket_off = 0;
  while (cur_size <= 132u) {
    bucket_off = ((cur_size >> 2) - 1u) << 2;
    block = LoadBE32(base + bucket_off + self);
    if (block != 0) {
      StoreBE32(base + bucket_off + self, LoadBE32(base + block));
      if (cur_size > req_size) {
        const uint32_t rem = cur_size - req_size;
        const uint32_t rem_ptr = block + req_size;
        const uint32_t rem_off = ((rem >> 2) - 1u) << 2;
        StoreBE32(base + rem_ptr, LoadBE32(base + rem_off + self));
        StoreBE32(base + rem_off + self, rem_ptr);
      }
      ctx.r3.u64 = block;
      ctx.r4.s64 = 0;
      ctx.r5.u64 = req_size;
      sub_82F21F60(ctx, base);
      ctx.r3.u64 = block;
      return;
    }
    cur_size += 4u;
  }
  const uint32_t cur = LoadBE32(base + self + 144u);
  const uint32_t page = LoadBE32(base + self + 140u);
  const uint32_t avail = page - cur + 4096u;
  if (avail != 0) {
    const uint32_t avail_off = ((avail >> 2) - 1u) << 2;
    StoreBE32(base + cur, LoadBE32(base + avail_off + self));
    StoreBE32(base + avail_off + self, cur);
  }
  const uint32_t next_page = LoadBE32(base + LoadBE32(base + self + 140u) + 4u);
  StoreBE32(base + self + 140u, next_page);
  if (next_page == 0) {
    ctx.r3.u64 = self;
    sub_82A5C1A8(ctx, base);
    const uint32_t new_page = ctx.r3.u32;
    const uint32_t tail = LoadBE32(base + self + 136u);
    StoreBE32(base + self + 140u, new_page);
    if (tail != 0) {
      StoreBE32(base + tail + 4u, new_page);
    }
    StoreBE32(base + self + 136u, LoadBE32(base + self + 140u));
  }
  const uint32_t res = LoadBE32(base + self + 140u) + 8u;
  StoreBE32(base + self + 144u, res + req_size);
  ctx.r3.u64 = res;
}

// sub_82A6F0A8 (crackdown2_recomp.98.cpp:19632, 43L, 17c/5u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82A6F0A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A6F0A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t bits = LoadBE32(base + self + 8u);
  ctx.r3.u64 = arg4;
  ctx.r4.u64 = (bits >> 7) & 0x7Fu;
  ctx.r5.u64 = (bits >> 19) & 0x7u;
  ctx.r6.u64 = (bits >> 14) & 0x7u;
  sub_82A6ED98(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(ctx.r3.u32 + (self - 16u));
}

// sub_82A77568 (crackdown2_recomp.238.cpp:19008, 60L, 17c/14u, tailcall_only, tail)
REX_HOOK_RAW(sub_82A77568) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A77568(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = LoadBE32(base + self);
  while (cur != 0) {
    const uint32_t tag = LoadBE32(base + cur);
    if ((tag & 0x40000000u) != 0 &&
        (tag & 0x0E000000u) == 0 &&
        (tag & 0x01FFE000u) == 57344u) {
      ctx.r3.u64 = cur;
      return;
    }
    cur = LoadBE32(base + cur + 4u);
  }
  const uint32_t page = LoadBE32(base + (self & 0xFFFFF000u));
  ctx.r3.u64 = LoadBE32(base + page + 148u);
  ctx.r4.s64 = 4800;
  sub_82A5BF70(ctx, base);
}

// sub_82AA86C0 (crackdown2_recomp.155.cpp:19577, 118L, 17c/10u, dir, r14+,lr,hc:4)
REX_HOOK_RAW(sub_82AA86C0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AA86C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  ctx.r3.u64 = a3;
  ctx.r4.u64 = LoadBE32(base + a5 + 28u);
  ctx.r5.s64 = 0;
  ctx.r6.s64 = 3;
  ctx.r7.s64 = 2;
  ctx.r8.s64 = 4;
  sub_82B334D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  uint32_t op1 = a6;
  if (LoadBE32(base + a6 + 16u) != 0) {
    ctx.r3.u64 = a3;
    ctx.r4.u64 = a6;
    ctx.r5.u64 = LoadBE32(base + a6 + 12u);
    sub_82A7B8F0(ctx, base);
    op1 = ctx.r3.u32;
  }
  ctx.r3.u64 = node;
  ctx.r4.u64 = op1;
  sub_82A82A68(ctx, base);
  StoreBE32(base + node + 44u, ctx.r3.u32);
  uint32_t op2 = a7;
  if (LoadBE32(base + a7 + 16u) != 0) {
    ctx.r3.u64 = a3;
    ctx.r4.u64 = a7;
    ctx.r5.u64 = LoadBE32(base + a7 + 12u);
    sub_82A7B8F0(ctx, base);
    op2 = ctx.r3.u32;
  }
  ctx.r3.u64 = node;
  ctx.r4.u64 = op2;
  sub_82A82A68(ctx, base);
  StoreBE32(base + node + 48u, ctx.r3.u32);
  const uint32_t n44_hdr = LoadBE32(base + LoadBE32(base + node + 44u));
  const uint32_t n8 = LoadBE32(base + node + 8u);
  const uint32_t field = (n44_hdr >> 25) & 0x7u;
  StoreBE32(base + node + 8u, (n8 & ~0x0001C000u) | (field << 14));
  ctx.r3.u64 = a3;
  ctx.r4.u64 = node;
  ctx.r5.u64 = a4;
  ctx.r6.u64 = a5;
  sub_82A777D8(ctx, base);
  ctx.r3.u64 = node;
}

// sub_82B3C728 (crackdown2_recomp.176.cpp:22055, 110L, 17c/11u, dir, r14+,lr)
REX_HOOK_RAW(sub_82B3C728) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82B3C728(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t a3 = ctx.r3.u32;
  uint32_t a4 = ctx.r4.u32;
  uint32_t a5 = ctx.r5.u32;
  uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const uint8_t flag7 = static_cast<uint8_t>(a7 & 0xFFu);
  for (;;) {
    bool hit = false;
    if (flag7 != 0) {
      ctx.r3.u64 = a5;
      ctx.r4.u64 = a4;
      sub_82AA5898(ctx, base);
      hit = ((ctx.r3.u32 & 0xFFu) != 0);
    } else {
      uint32_t cur = a5;
      for (;;) {
        const uint32_t link = LoadBE32(base + (cur & 0xFFFFFFFEu) + 36u);
        if ((link & 1u) != 0) {
          break;
        }
        cur = (link & 0xFFFFFFFEu) - 40u;
        if (cur == 0) {
          break;
        }
        if (cur == a4) {
          hit = true;
          break;
        }
      }
    }
    if (!hit) {
      break;
    }
    const uint32_t prev_a4 = a4;
    a6 = ((a6 & 0xFFu) == 0) ? 1u : 0u;
    a4 = a5;
    a5 = prev_a4;
  }
  ctx.r3.u64 = a3;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = a6;
  ctx.r7.u64 = a7;
  sub_82B3AC00(ctx, base);
}

// sub_82B4FD00 (crackdown2_recomp.221.cpp:21820, 7L, 17c/14u, pure_leaf, tiny)
REX_HOOK_RAW(sub_82B4FD00) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82B4FD00(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE8(base + ctx.r3.u32 + 2144u);
}

// sub_82BA8F50 (crackdown2_recomp.207.cpp:23225, 9L, 17c/4u, tailcall_only, tiny,tail)
REX_HOOK_RAW(sub_82BA8F50) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82BA8F50(ctx, base);
    return;
  }
  ctx.r6.u64 = ctx.r5.u64;
  ctx.r5.s64 = 4;
  sub_82BA8BB0(ctx, base);
}

// sub_82CEB2A8 (crackdown2_recomp.132.cpp:25757, 70L, 17c/17u, dir, r14+,lr,i64,imp:2)
REX_HOOK_RAW(sub_82CEB2A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82CEB2A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  ctx.r3.u64 = self;
  __imp__RtlEnterCriticalSection(ctx, base);
  const uint32_t key = LoadBE32(base + item + 12u);
  const uint32_t bucket = key % 193u;
  const uint32_t slot = self + 28u + (bucket << 2);
  StoreBE32(base + item + 8u, LoadBE32(base + slot));
  StoreBE32(base + slot, item);
  StoreBE32(base + self + 800u, LoadBE32(base + self + 800u) + 1u);
  ctx.r3.u64 = self;
  __imp__RtlLeaveCriticalSection(ctx, base);
}

// sub_82D13370 (crackdown2_recomp.144.cpp:23081, 53L, 17c/17u, dir, r14+,lr)
REX_HOOK_RAW(sub_82D13370) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82D13370(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = a5;
  sub_82CF3B28(ctx, base);
  StoreBE32(base + self + 20u, a4);
  StoreBE32(base + self + 16u, 0);
  StoreBE32(base + self, 0x82096C6Cu);
  StoreBE32(base + self + 24u, 0);
  ctx.r3.u64 = self;
}

// sub_82D15868 (crackdown2_recomp.183.cpp:26664, 70L, 17c/12u, dir, r14+,lr)
REX_HOOK_RAW(sub_82D15868) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82D15868(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  sub_82D15368(ctx, base);
  if (LoadBE8(base + self + 290u) != 0) {
    const uint32_t mgr = LoadBE32(base + 0x832E12A0u);
    if (mgr != 0) {
      ctx.r3.u64 = mgr;
      ctx.r4.u64 = LoadBE32(base + self + 12u);
      sub_82D002F0(ctx, base);
      ctx.r3.u64 = LoadBE32(base + 0x832E12A0u);
      ctx.r4.u64 = LoadBE32(base + self + 12u);
      sub_82D00210(ctx, base);
    }
    ctx.r3.u64 = self;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    sub_82CEAD48(ctx, base);
  }
}

// sub_82D979D8 (crackdown2_recomp.114.cpp:25094, 31L, 17c/15u, dir, r14+,lr,imp:1)
REX_HOOK_RAW(sub_82D979D8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82D979D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  __imp__RtlInitializeCriticalSectionAndSpinCount(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82DACD78 (crackdown2_recomp.146.cpp:26904, 148L, 17c/15u, pure_leaf, fp_hvy)
REX_HOOK_RAW(sub_82DACD78) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DACD78(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t in = ctx.r4.u32;
  auto fneg_d = [](double x) -> double {
    union {
      double d;
      uint64_t u;
    } bits{x};
    bits.u ^= 0x8000000000000000ULL;
    return bits.d;
  };
  const double m3 = static_cast<double>(LoadBEF32(base + in + 12u));
  const double m1 = static_cast<double>(LoadBEF32(base + in + 4u));
  const double prod = static_cast<double>(static_cast<float>(m1 * m3));
  const double m4 = static_cast<double>(LoadBEF32(base + in + 16u));
  const double m0 = static_cast<double>(LoadBEF32(base + in));
  const double zero_c = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  const double det = static_cast<double>(static_cast<float>(std::fma(m0, m4, -prod)));
  if (det == zero_c) {
    const float zf = static_cast<float>(zero_c);
    StoreBEF32(base + out + 8u, zf);
    StoreBEF32(base + out + 20u, zf);
    StoreBEF32(base + out + 4u, zf);
    StoreBEF32(base + out + 12u, zf);
    const float one_f = LoadBEF32(base + 0x8208E84Cu);
    StoreBEF32(base + out, one_f);
    StoreBEF32(base + out + 16u, one_f);
    const double t0 = fneg_d(static_cast<double>(LoadBEF32(base + in + 8u)));
    StoreBEF32(base + out + 8u, static_cast<float>(t0));
    const double t1 = fneg_d(static_cast<double>(LoadBEF32(base + in + 20u)));
    StoreBEF32(base + out + 20u, static_cast<float>(t1));
    return;
  }
  const double one_c = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double inv_det = static_cast<double>(static_cast<float>(one_c / det));
  StoreBEF32(base + out, static_cast<float>(m4 * inv_det));
  const double r_m0 = static_cast<double>(LoadBEF32(base + in));
  StoreBEF32(base + out + 16u, static_cast<float>(r_m0 * inv_det));
  const double r_m1 = static_cast<double>(LoadBEF32(base + in + 4u));
  const double o4 = fneg_d(static_cast<double>(static_cast<float>(r_m1 * inv_det)));
  StoreBEF32(base + out + 4u, static_cast<float>(o4));
  const double r_m3 = static_cast<double>(LoadBEF32(base + in + 12u));
  const double o12 = fneg_d(static_cast<double>(static_cast<float>(r_m3 * inv_det)));
  StoreBEF32(base + out + 12u, static_cast<float>(o12));
  const double r_m2 = static_cast<double>(LoadBEF32(base + in + 8u));
  const double r_m5 = static_cast<double>(LoadBEF32(base + in + 20u));
  const double out4 = static_cast<double>(LoadBEF32(base + out + 4u));
  const double p1 = static_cast<double>(static_cast<float>(r_m5 * out4));
  const double out0 = static_cast<double>(LoadBEF32(base + out));
  const double o8 = static_cast<double>(static_cast<float>(-std::fma(r_m2, out0, p1)));
  StoreBEF32(base + out + 8u, static_cast<float>(o8));
  const double r_m5_b = static_cast<double>(LoadBEF32(base + in + 20u));
  const double r_m2_b = static_cast<double>(LoadBEF32(base + in + 8u));
  const double out12 = static_cast<double>(LoadBEF32(base + out + 12u));
  const double p2 = static_cast<double>(static_cast<float>(r_m2_b * out12));
  const double out16 = static_cast<double>(LoadBEF32(base + out + 16u));
  const double o20 = static_cast<double>(static_cast<float>(-std::fma(r_m5_b, out16, p2)));
  StoreBEF32(base + out + 20u, static_cast<float>(o20));
}

// sub_82DB49C8 (crackdown2_recomp.40.cpp:25740, 75L, 17c/6u, dir, r14+,lr)
REX_HOOK_RAW(sub_82DB49C8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DB49C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  if (LoadBE8(base + a4) == 0) {
    const uint32_t p = LoadBE32(base + a5 + 120u);
    const uint32_t node = (a6 != 0 && a6 <= 6u) ? LoadBE32(base + p + 8u) : LoadBE32(base + p + 204u);
    StoreBE32(base + self, node);
    StoreBE32(base + node + 8u, LoadBE32(base + node + 8u) + 1u);
  } else {
    ctx.r3.u64 = self;
    ctx.r4.u64 = a4;
    ctx.r5.u64 = a5;
    ctx.r6.s64 = -1;
    ctx.r7.s64 = 0;
    sub_82319330(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82DBC2B8 (crackdown2_recomp.177.cpp:28118, 69L, 17c/12u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82DBC2B8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DBC2B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t sp80 = frame.sp + 80u;
  const uint32_t sp84 = frame.sp + 84u;
  StoreBE32(base + sp84, 323u);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 16;
  ctx.r5.u64 = sp84;
  sub_82D98958(ctx, base);
  if (ctx.r3.u32 != 0) {
    ctx.r4.u64 = a4;
    sub_8237A968(ctx, base);
    StoreBE32(base + sp80, ctx.r3.u32);
  } else {
    StoreBE32(base + sp80, 0);
  }
  ctx.r3.u64 = self + 52u;
  ctx.r4.u64 = sp80;
  sub_82DBBB68(ctx, base);
}

// sub_82DE7B40 (crackdown2_recomp.50.cpp:29467, 109L, 17c/9u, pure_leaf, i64,s:12)
REX_HOOK_RAW(sub_82DE7B40) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DE7B40(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t count = LoadBE32(base + self + 36u);
  StoreBE32(base + self + 16u, 0xFFFFFFFFu);
  uint32_t idx = LoadBE16(base + self + 8u);
  const uint32_t vec = self + 36u;
  uint8_t advance = 1;
  if (idx < count) {
    uint32_t byte_off = idx * 12u;
    const uint8_t target = LoadBE8(base + self + 5u);
    do {
      const uint32_t elem = (idx < 16u)
          ? (vec + byte_off + 16u)
          : (LoadBE32(base + vec + 4u) + byte_off - 192u);
      if (static_cast<int32_t>(LoadBE32(base + elem)) == 1) {
        const uint8_t tag = LoadBE8(base + elem + 9u);
        if (tag == target) {
          if (advance != 0) {
            StoreBE16(base + self + 8u, static_cast<uint16_t>(LoadBE16(base + self + 8u) + 1u));
          }
          StoreBE32(base + self + 16u, idx);
          ctx.r3.s64 = 1;
          return;
        }
        advance = 0;
      } else if (advance != 0) {
        StoreBE16(base + self + 8u, static_cast<uint16_t>(LoadBE16(base + self + 8u) + 1u));
      }
      ++idx;
      byte_off += 12u;
    } while (idx < count);
  }
  ctx.r3.s64 = 0;
}

// sub_82DF9EB8 (crackdown2_recomp.24.cpp:29055, 62L, 17c/16u, dir, r14+,lr)
REX_HOOK_RAW(sub_82DF9EB8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DF9EB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t hdr = LoadBE32(base + src);
  const uint32_t is_small = (hdr >> 31) & 1u;
  const uint32_t len = is_small ? LoadBE8(base + src + 28u) : LoadBE32(base + src + 4u);
  const uint32_t data = is_small ? (src + 30u) : (src + 42u);
  ctx.r3.u64 = src;
  sub_82E10B58(ctx, base);
  ctx.r6.u64 = ctx.r3.u32;
  ctx.r5.u64 = len;
  ctx.r4.u64 = data;
  ctx.r3.u64 = self;
  sub_82DF92D0(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82DFF110 (crackdown2_recomp.157.cpp:27959, 31L, 17c/12u, dir, r14+,lr)
REX_HOOK_RAW(sub_82DFF110) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DFF110(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_82DFF0C0(ctx, base);
  ctx.r3.u64 = self + 240u;
}

// sub_82E08BD0 (crackdown2_recomp.243.cpp:28374, 146L, 17c/8u, dir, r14+,lr,s:12,hc:1)
REX_HOOK_RAW(sub_82E08BD0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82E08BD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t seg = static_cast<int32_t>(LoadBE32(base + self + 24u));
  bool out_of_range = false;
  if (seg < 0) {
    out_of_range = true;
  } else {
    const uint32_t table = LoadBE32(base + self + 20u);
    if (static_cast<uint32_t>(seg) >= LoadBE32(base + table + 4u)) {
      out_of_range = true;
    }
  }
  uint32_t new_ptr = 0;
  uint32_t new_rem = 0;
  if (!out_of_range) {
    const uint32_t table = LoadBE32(base + self + 20u);
    const uint32_t seg_idx = LoadBE32(base + self + 24u);
    const uint32_t cursor = LoadBE32(base + self + 32u);
    const uint32_t entry = LoadBE32(base + table) + seg_idx * 12u;
    const uint32_t entry_end = LoadBE32(base + entry);
    if (cursor < entry_end) {
      const uint32_t buf_base = LoadBE32(base + LoadBE32(base + self + 28u));
      new_rem = entry_end - cursor;
      StoreBE32(base + self + 4u, cursor);
      new_ptr = buf_base + (cursor << 1);
    } else {
      const uint32_t buf_base = LoadBE32(base + LoadBE32(base + self + 28u));
      ctx.r3.u64 = self;
      ctx.r4.u64 = buf_base + (entry_end << 1);
      ctx.r5.u64 = entry_end;
      ctx.r6.u64 = LoadBE32(base + entry + 4u);
      ctx.r7.u64 = LoadBE32(base + entry + 8u);
      sub_82E07180(ctx, base);
      return;
    }
  } else {
    const uint32_t desc = LoadBE32(base + self + 28u);
    const uint32_t cursor = LoadBE32(base + self + 32u);
    const uint32_t total_len = LoadBE32(base + desc + 4u);
    const uint32_t buf_base = LoadBE32(base + desc);
    new_rem = total_len - cursor;
    StoreBE32(base + self + 4u, cursor);
    new_ptr = buf_base + (cursor << 1);
  }
  StoreBE32(base + self + 8u, new_rem);
  StoreBE32(base + self, new_ptr);
  const uint32_t prev = LoadBE32(base + self + 12u);
  if (prev != 0) {
    ctx.r3.u64 = prev;
    sub_82D98DC8(ctx, base);
  }
  StoreBE32(base + self + 12u, 0);
  ctx.r3.u64 = self;
}

// ===== Wave 20 Part 2 (45 hooks) =====

// sub_82EB97A0 (crackdown2_recomp.252.cpp:29543, 97L, 17c/9u)
REX_HOOK_RAW(sub_82EB97A0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82EB97A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + static_cast<uint32_t>(self + 1456u)) == 1u) {
    return;
  }
  uint32_t obj = LoadBE32(base + static_cast<uint32_t>(self + 736u));
  if (obj != 0u) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 4u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  obj = LoadBE32(base + static_cast<uint32_t>(self + 732u));
  if (obj != 0u && static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 96u))) != -1) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 24u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  obj = LoadBE32(base + static_cast<uint32_t>(self + 1292u));
  if (obj != 0u && static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 1300u))) != -1) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 24u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 1456u), 1u);
}

// sub_82ED9358 (crackdown2_recomp.117.cpp:31733, 51L, 17c/12u)
REX_HOOK_RAW(sub_82ED9358) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82ED9358(ctx, base);
    return;
  }
  const uint32_t src = ctx.r3.u32;
  const int32_t limit = ctx.r4.s32;
  const uint32_t out_a = ctx.r5.u32;
  const uint32_t out_b = ctx.r6.u32;
  StoreBE32(base + out_a, LoadBE32(base + src));
  const uint32_t val = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  StoreBE32(base + static_cast<uint32_t>(out_a + 4u), val);
  StoreBE32(base + static_cast<uint32_t>(out_b + 4u), val);
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(out_a + 4u))) > limit) {
    StoreBE32(base + static_cast<uint32_t>(out_a + 4u), static_cast<uint32_t>(limit));
  }
  const uint32_t diff = static_cast<uint32_t>(
      LoadBE32(base + static_cast<uint32_t>(out_b + 4u)) -
      LoadBE32(base + static_cast<uint32_t>(out_a + 4u)));
  StoreBE32(base + static_cast<uint32_t>(out_b + 4u), diff);
  const uint32_t end_a = (diff == 0u)
      ? 0u
      : static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(out_a + 4u)) + LoadBE32(base + out_a));
  StoreBE32(base + out_b, end_a);
}

// sub_82EE6390 (crackdown2_recomp.154.cpp:31812, 25L, 17c/14u)
REX_HOOK_RAW(sub_82EE6390) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82EE6390(ctx, base);
    return;
  }
  constexpr uint32_t kSlotAddr = 0x833E3D94u;
  constexpr uint32_t kCtxAddr = 0x833E3D90u;
  constexpr uint32_t kFnAddr = 0x8308C348u;
  ctx.r4.u64 = ctx.r3.u64;
  if (static_cast<int32_t>(LoadBE32(base + kSlotAddr)) == -1) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + kCtxAddr);
  ctx.ctr.u64 = LoadBE32(base + kFnAddr);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82F164B8 (crackdown2_recomp.235.cpp:31770, 7L, 17c/17u)
REX_HOOK_RAW(sub_82F164B8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F164B8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
  sub_82F17988(ctx, base);
}

// sub_82F19AC0 (crackdown2_recomp.19.cpp:29099, 13L, 17c/12u)
REX_HOOK_RAW(sub_82F19AC0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F19AC0(ctx, base);
    return;
  }
  ctx.r7.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = -1;
  sub_82F199A0(ctx, base);
}

// sub_82281908 (crackdown2_recomp.158.cpp:1256, 54L, 16c/11u)
REX_HOOK_RAW(sub_82281908) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82281908(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t id = ctx.r4.s32;
  ctx.fpscr.DisableFlushMode();
  if (static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 1208u)))) == id) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 1120u)));
    return;
  }
  if (static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 1416u)))) == id) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 1328u)));
    return;
  }
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
}

// sub_8233C338 (crackdown2_recomp.220.cpp:2216, 108L, 16c/9u)
REX_HOOK_RAW(sub_8233C338) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8233C338(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg1_u64 = ctx.r4.u64;
  const uint64_t arg2_u64 = ctx.r5.u64;
  const uint32_t child = LoadBE32(base + static_cast<uint32_t>(self + 264u));
  if (child == 0u) {
    return;
  }
  const uint32_t rect = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t f0_bits = LoadBE32(base + 0x8208E84Cu);
  StoreBE32(base + rect, 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 12u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 16u), 1u);
  StoreBE32(base + static_cast<uint32_t>(rect + 20u), 1u);
  StoreBE32(base + static_cast<uint32_t>(rect + 24u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 28u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 32u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 36u), 0u);
  StoreBE32(base + static_cast<uint32_t>(rect + 40u), f0_bits);
  StoreBE32(base + static_cast<uint32_t>(rect + 44u), f0_bits);
  StoreBE32(base + static_cast<uint32_t>(rect + 48u), 0u);
  const uint32_t vtbl = LoadBE32(base + child);
  ctx.r3.u64 = child;
  ctx.r4.u64 = rect;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 104u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t w = LoadBE32(base + static_cast<uint32_t>(rect + 16u));
  const uint32_t h = LoadBE32(base + static_cast<uint32_t>(rect + 20u));
  const int32_t w_half = static_cast<int32_t>(w) / 2;
  const int32_t h_half = static_cast<int32_t>(h) / 2;
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg1_u64 - static_cast<uint64_t>(static_cast<int64_t>(w_half));
  ctx.r5.u64 = arg2_u64 - static_cast<uint64_t>(static_cast<int64_t>(h_half));
  ctx.r6.u64 = w;
  ctx.r7.u64 = h;
  sub_828D2440(ctx, base);
}

// sub_823A4350 (crackdown2_recomp.67.cpp:3634, 142L, 16c/15u)
REX_HOOK_RAW(sub_823A4350) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823A4350(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_size = ctx.r4.u32;
  const uint8_t keep = static_cast<uint8_t>(ctx.r5.u32);
  if (new_size > 0x7FFFFFFEu) {
    sub_82F15F50(ctx, base);
  }
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  if (cap < new_size) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = new_size;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(self + 20u));
    sub_823A4270(ctx, base);
    ctx.r3.u64 = (new_size != 0u) ? 1u : 0u;
    return;
  }
  if (keep != 0u && new_size < 8u) {
    uint32_t len = LoadBE32(base + static_cast<uint32_t>(self + 20u));
    if (new_size < len) {
      len = new_size;
    }
    ctx.r3.u64 = self;
    ctx.r4.s64 = 1;
    ctx.r5.u64 = len;
    sub_823E2E78(ctx, base);
    ctx.r3.u64 = (new_size != 0u) ? 1u : 0u;
    return;
  }
  if (new_size == 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
    const uint32_t buf = (cap >= 8u)
        ? LoadBE32(base + static_cast<uint32_t>(self + 4u))
        : static_cast<uint32_t>(self + 4u);
    StoreBE16(base + buf, 0u);
  }
  ctx.r3.u64 = (new_size != 0u) ? 1u : 0u;
}

// sub_823BF018 (crackdown2_recomp.125.cpp:4654, 61L, 16c/7u)
REX_HOOK_RAW(sub_823BF018) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823BF018(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = self;
  ctx.r5.u64 = static_cast<uint64_t>(LoadBE32(base + static_cast<uint32_t>(self + 4u))) + 1u;
  sub_82DD7C40(ctx, base);
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t data = LoadBE32(base + self);
  const uint32_t slot = static_cast<uint32_t>(data + (count << 4) - 16u);
  ctx.r3.u64 = slot;
  if (slot != 0u) {
    ctx.r4.u64 = val;
    sub_8237A968(ctx, base);
  }
}

// sub_823CD078 (crackdown2_recomp.84.cpp:3722, 66L, 16c/8u)
REX_HOOK_RAW(sub_823CD078) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823CD078(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t right = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  StoreBE32(base + static_cast<uint32_t>(node + 8u), LoadBE32(base + right));
  const uint32_t rl = LoadBE32(base + right);
  if (LoadBE8(base + static_cast<uint32_t>(rl + 21u)) == 0u) {
    StoreBE32(base + static_cast<uint32_t>(rl + 4u), node);
  }
  StoreBE32(base + static_cast<uint32_t>(right + 4u), LoadBE32(base + static_cast<uint32_t>(node + 4u)));
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(tree + 4u));
  if (node == LoadBE32(base + static_cast<uint32_t>(head + 4u))) {
    StoreBE32(base + static_cast<uint32_t>(head + 4u), right);
  } else {
    const uint32_t parent = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    if (node == LoadBE32(base + parent)) {
      StoreBE32(base + parent, right);
    } else {
      StoreBE32(base + static_cast<uint32_t>(parent + 8u), right);
    }
  }
  StoreBE32(base + right, node);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), right);
}

// sub_823D72F8 (crackdown2_recomp.199.cpp:4583, 66L, 16c/8u)
REX_HOOK_RAW(sub_823D72F8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823D72F8(ctx, base);
    return;
  }
  const uint32_t tree = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t left = LoadBE32(base + node);
  StoreBE32(base + node, LoadBE32(base + static_cast<uint32_t>(left + 8u)));
  const uint32_t lr_child = LoadBE32(base + static_cast<uint32_t>(left + 8u));
  if (LoadBE8(base + static_cast<uint32_t>(lr_child + 21u)) == 0u) {
    StoreBE32(base + static_cast<uint32_t>(lr_child + 4u), node);
  }
  StoreBE32(base + static_cast<uint32_t>(left + 4u), LoadBE32(base + static_cast<uint32_t>(node + 4u)));
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(tree + 4u));
  if (node == LoadBE32(base + static_cast<uint32_t>(head + 4u))) {
    StoreBE32(base + static_cast<uint32_t>(head + 4u), left);
  } else {
    const uint32_t parent = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    if (node == LoadBE32(base + static_cast<uint32_t>(parent + 8u))) {
      StoreBE32(base + static_cast<uint32_t>(parent + 8u), left);
    } else {
      StoreBE32(base + parent, left);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(left + 8u), node);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), left);
}

// sub_823DE070 (crackdown2_recomp.234.cpp:4342, 52L, 16c/11u)
REX_HOOK_RAW(sub_823DE070) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823DE070(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE8(base + static_cast<uint32_t>(self + 72u),
           static_cast<uint8_t>(LoadBE8(base + static_cast<uint32_t>(self + 72u)) | 1u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  for (uint32_t cur = static_cast<uint32_t>(self + 96u); cur != end; cur = static_cast<uint32_t>(cur + 4u)) {
    uint32_t child = LoadBE32(base + cur);
    StoreBE8(base + static_cast<uint32_t>(child + 73u), 1u);
    child = LoadBE32(base + cur);
    if (LoadBE32(base + static_cast<uint32_t>(child + 80u)) != 0u) {
      StoreBE8(base + static_cast<uint32_t>(child + 72u),
               static_cast<uint8_t>(LoadBE8(base + static_cast<uint32_t>(child + 72u)) | 1u));
    }
  }
  StoreBE8(base + static_cast<uint32_t>(self + 443u), 0u);
}

// sub_823FFB10 (crackdown2_recomp.144.cpp:5080, 7L, 16c/6u)
REX_HOOK_RAW(sub_823FFB10) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823FFB10(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 32u));
}

// sub_8248AC88 (crackdown2_recomp.149.cpp:5472, 76L, 16c/12u)
REX_HOOK_RAW(sub_8248AC88) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8248AC88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  uint32_t obj = LoadBE32(base + static_cast<uint32_t>(self + 276u));
  if (obj == 0u) {
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(obj + 116u),
            LoadBE32(base + static_cast<uint32_t>(obj + 116u)) | 16u);
  StoreBE32(base + static_cast<uint32_t>(obj + 88u), LoadBE32(base + 0x830B7F40u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 276u));
  sub_8245C7A8(ctx, base);
  obj = LoadBE32(base + static_cast<uint32_t>(self + 276u));
  const uint32_t ref = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 112u)) - 1u);
  StoreBE32(base + static_cast<uint32_t>(obj + 112u), ref);
  if (ref == 0u) {
    ctx.r3.u64 = obj;
    sub_8245C7F0(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 276u), 0u);
}

// sub_824A8608 (crackdown2_recomp.11.cpp:5663, 71L, 16c/16u)
REX_HOOK_RAW(sub_824A8608) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_824A8608(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_82654118(ctx, base);
  StoreBE32(base + self, 0x8210BC64u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 0x821327A4u);
  StoreBE32(base + static_cast<uint32_t>(self + 112u), LoadBE32(base + 0x834146C4u));
  StoreBE32(base + static_cast<uint32_t>(self + 116u), LoadBE32(base + 0x834146C8u));
  StoreBE32(base + static_cast<uint32_t>(self + 120u), LoadBE32(base + 0x834146CCu));
  StoreBE32(base + static_cast<uint32_t>(self + 124u), LoadBE32(base + 0x834146D0u));
  StoreBE32(base + static_cast<uint32_t>(self + 132u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 136u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 140u), 0u);
  ctx.r3.u64 = self;
}

// sub_824E5C08 (crackdown2_recomp.162.cpp:7046, 77L, 16c/16u)
REX_HOOK_RAW(sub_824E5C08) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_824E5C08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 4;
  ctx.r4.s64 = 48;
  sub_8264CF78(ctx, base);
  const uint32_t ptr = ctx.r3.u32;
  sub_8264D4C8(ctx, base);
  const uint32_t val = ctx.r3.u32;
  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = val;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = ptr;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 48;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = ptr;
}

// sub_82538240 (crackdown2_recomp.215.cpp:7034, 71L, 16c/15u)
REX_HOOK_RAW(sub_82538240) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82538240(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    const uint32_t vtbl = LoadBE32(base + static_cast<uint32_t>(obj + 48u));
    ctx.r3.u64 = static_cast<uint32_t>(obj + 48u);
    ctx.r4.u64 = LoadBE32(base + 0x8384A818u);
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 4u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      obj = 0u;
    }
  }
  const uint32_t other = LoadBE32(base + 0x83800F88u);
  ctx.r3.u64 = (obj == other) ? obj : 0u;
}

// sub_825E4568 (crackdown2_recomp.74.cpp:9540, 147L, 16c/9u)
REX_HOOK_RAW(sub_825E4568) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_825E4568(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  if (LoadBE32(base + static_cast<uint32_t>(item + 64u)) != 0u) {
    sub_825E43F0(ctx, base);
  }
  const uint32_t count_a_addr = static_cast<uint32_t>(self + 1439012u);
  const uint32_t count_b_addr = static_cast<uint32_t>(self + 1439010u);
  const uint32_t top_addr = static_cast<uint32_t>(self + 1439008u);
  StoreBE8(base + static_cast<uint32_t>(item + 256u), 0u);
  StoreBE8(base + static_cast<uint32_t>(item + 255u), 0u);
  const uint16_t count_a = LoadBE16(base + count_a_addr);
  const uint16_t count_b = LoadBE16(base + count_b_addr);
  const uint16_t new_top = static_cast<uint16_t>(LoadBE16(base + top_addr) - 1u);
  StoreBE16(base + count_a_addr, static_cast<uint16_t>(count_a - 1u));
  StoreBE16(base + top_addr, new_top);
  StoreBE16(base + count_b_addr, static_cast<uint16_t>(count_b + 1u));
  constexpr uint32_t kBaseIndex = 356452u;
  const uint32_t top_slot = static_cast<uint32_t>(self + ((static_cast<uint32_t>(new_top) + kBaseIndex) << 2));
  const uint16_t item_idx = LoadBE16(base + static_cast<uint32_t>(item + 244u));
  const uint32_t item_slot = static_cast<uint32_t>(self + ((static_cast<uint32_t>(item_idx) + kBaseIndex) << 2));
  const uint32_t swapped = LoadBE32(base + top_slot);
  StoreBE32(base + top_slot, item);
  StoreBE16(base + static_cast<uint32_t>(item + 244u), LoadBE16(base + top_addr));
  StoreBE32(base + item_slot, swapped);
  const uint32_t swapped_p68 = LoadBE32(base + static_cast<uint32_t>(swapped + 68u));
  StoreBE16(base + static_cast<uint32_t>(swapped + 244u), item_idx);
  if (swapped_p68 != 0u) {
    StoreBE16(base + static_cast<uint32_t>(swapped_p68 + 26u), item_idx);
  }
  const uint32_t swapped_p64 = LoadBE32(base + static_cast<uint32_t>(swapped + 64u));
  if (swapped_p64 != 0u) {
    StoreBE16(base + static_cast<uint32_t>(swapped_p64 + 940u),
              LoadBE16(base + static_cast<uint32_t>(swapped + 244u)));
  }
  const uint32_t item_p68 = LoadBE32(base + static_cast<uint32_t>(item + 68u));
  if (item_p68 != 0u) {
    StoreBE16(base + static_cast<uint32_t>(item_p68 + 26u), 0xFFFFu);
  }
  StoreBE32(base + static_cast<uint32_t>(item + 68u), 0u);
  ctx.r3.s64 = 1;
}

// sub_825F9A58 (crackdown2_recomp.201.cpp:9346, 53L, 16c/12u)
REX_HOOK_RAW(sub_825F9A58) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_825F9A58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kSingletonAddr = 0x83800C1Cu;
  uint32_t obj = LoadBE32(base + kSingletonAddr);
  if (obj == 0u) {
    ctx.r3.s64 = 496;
    sub_8264DDA0(ctx, base);
    if (ctx.r3.u32 != 0u) {
      sub_825F9970(ctx, base);
      obj = ctx.r3.u32;
    } else {
      obj = 0u;
    }
    StoreBE32(base + kSingletonAddr, obj);
  }
  ctx.r3.u64 = obj;
}

// sub_82632060 (crackdown2_recomp.123.cpp:10466, 45L, 16c/7u)
REX_HOOK_RAW(sub_82632060) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82632060(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t slot0 = static_cast<uint32_t>(frame.sp + 116u);
  const uint32_t slot1 = static_cast<uint32_t>(frame.sp + 124u);
  StoreBE32(base + slot0, ctx.r3.u32);
  StoreBE32(base + slot1, ctx.r4.u32);
  ctx.r3.u64 = LoadBE32(base + slot0);
  ctx.r4.u64 = LoadBE32(base + slot1);
  sub_826320A8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + slot0);
  ctx.r4.u64 = LoadBE32(base + slot1);
  sub_826320B8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + slot0);
  ctx.r4.u64 = LoadBE32(base + slot1);
  sub_826320D0(ctx, base);
}

// sub_82645B30 (crackdown2_recomp.81.cpp:10707, 58L, 16c/16u)
REX_HOOK_RAW(sub_82645B30) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82645B30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t end = ctx.r4.u32;
  for (uint32_t cur = ctx.r3.u32; cur != end; cur = static_cast<uint32_t>(cur + 28u)) {
    const uint32_t field = static_cast<uint32_t>(cur + 4u);
    if (LoadBE32(base + static_cast<uint32_t>(field + 20u)) >= 8u) {
      ctx.r3.u64 = LoadBE32(base + field);
      sub_8264DCF8(ctx, base);
    }
    StoreBE32(base + static_cast<uint32_t>(field + 20u), 7u);
    StoreBE32(base + static_cast<uint32_t>(field + 16u), 0u);
    StoreBE16(base + field, 0u);
  }
}

// sub_82646D60 (crackdown2_recomp.127.cpp:10018, 119L, 16c/7u)
REX_HOOK_RAW(sub_82646D60) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82646D60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t tls_base = LoadBE32(base + ctx.r13.u32);
  const uint32_t tls = LoadBE32(base + static_cast<uint32_t>(tls_base + 32u));
  sub_82646F10(ctx, base);
  sub_82646F10(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(ctx.r3.u32 + 12u);
  __imp__RtlEnterCriticalSection(ctx, base);
  sub_82646F10(ctx, base);
  uint32_t node = LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u)));
  const uint32_t iter_slot = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE32(base + iter_slot, node);
  sub_82646F10(ctx, base);
  uint32_t head = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u));
  while (node != head) {
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(node + 16u));
    if (LoadBE32(base + static_cast<uint32_t>(item + 16u)) == tls) {
      sub_82646F10(ctx, base);
      sub_82646F10(ctx, base);
      ctx.r3.u64 = static_cast<uint32_t>(ctx.r3.u32 + 12u);
      __imp__RtlLeaveCriticalSection(ctx, base);
      ctx.r3.u64 = item;
      return;
    }
    ctx.r3.u64 = iter_slot;
    sub_82F04C10(ctx, base);
    sub_82646F10(ctx, base);
    head = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u));
    node = LoadBE32(base + iter_slot);
  }
  sub_82646F10(ctx, base);
  sub_82646F10(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(ctx.r3.u32 + 12u);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.s64 = 0;
}

// sub_82809BB8 (crackdown2_recomp.101.cpp:14373, 80L, 16c/4u)
REX_HOOK_RAW(sub_82809BB8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82809BB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  ctx.r3.u64 = b;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + b) + 212u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.fpscr.DisableFlushMode();
  const double fb = ctx.f1.f64;
  ctx.r3.u64 = a;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + a) + 212u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.fpscr.DisableFlushMode();
  const double fa = ctx.f1.f64;
  const double diff = static_cast<double>(static_cast<float>(fb - fa));
  const double d0 = LoadBEF64(base + 0x820F8CD0u);
  const double d1 = LoadBEF64(base + 0x820F8CD8u);
  const double sel = (diff >= 0.0) ? d1 : d0;
  ctx.r3.u64 = !(sel == d0) ? 1u : 0u;
}

// sub_828317E0 (crackdown2_recomp.139.cpp:14488, 66L, 16c/13u)
REX_HOOK_RAW(sub_828317E0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_828317E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t vec = ctx.r3.u32;
  const uint32_t pos = ctx.r4.u32;
  const uint32_t end = LoadBE32(base + vec);
  if (pos == end) {
    StoreBE32(base + vec, static_cast<uint32_t>(end - 4u));
    ctx.r3.u64 = pos;
    return;
  }
  const uint32_t next = static_cast<uint32_t>(pos + 4u);
  const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - next), 2));
  const uint32_t bytes = static_cast<uint32_t>(count) << 2;
  const uint32_t new_end = static_cast<uint32_t>(pos + bytes);
  if (count > 0) {
    ctx.r3.u64 = pos;
    ctx.r4.u64 = bytes;
    ctx.r5.u64 = next;
    ctx.r6.u64 = bytes;
    sub_82F17B20(ctx, base);
  }
  StoreBE32(base + vec, new_end);
  ctx.r3.u64 = pos;
}

// sub_82895040 (crackdown2_recomp.135.cpp:16245, 94L, 16c/16u)
REX_HOOK_RAW(sub_82895040) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82895040(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  constexpr uint32_t kList = 0x83A02860u;
  constexpr uint32_t kVtbl = 0x82161F48u;
  StoreBE32(base + self, kVtbl);
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(kList + 4u));
  for (uint32_t node = LoadBE32(base + head); node != head; node = LoadBE32(base + node)) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 8u)) == self) {
      const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(node + 4u));
      const uint32_t next = LoadBE32(base + node);
      StoreBE32(base + prev, next);
      const uint32_t next2 = LoadBE32(base + node);
      const uint32_t prev2 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
      StoreBE32(base + static_cast<uint32_t>(next2 + 4u), prev2);
      ctx.r3.u64 = node;
      sub_8264DCF8(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(kList + 8u),
                static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(kList + 8u)) - 1u));
      break;
    }
  }
}

// sub_828F1B00 (crackdown2_recomp.116.cpp:15703, 168L, 16c/8u)
REX_HOOK_RAW(sub_828F1B00) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_828F1B00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const bool is_eq = (LoadBE32(base + static_cast<uint32_t>(b + 36u)) == val);
  const bool flag = (LoadBE32(base + static_cast<uint32_t>(a + 32u)) == LoadBE32(base + static_cast<uint32_t>(b + 4u))) &&
                    (LoadBE8(base + static_cast<uint32_t>(b + 17u)) != 0u);
  ctx.r3.u64 = b;
  ctx.r4.u64 = val;
  ctx.r5.s64 = 0;
  sub_8222AF10(ctx, base);
  const int32_t idx = ctx.r3.s32;
  uint32_t elem = 0u;
  if (idx >= 0) {
    const uint32_t end = LoadBE32(base + static_cast<uint32_t>(b + 48u));
    const uint32_t begin = LoadBE32(base + static_cast<uint32_t>(b + 44u));
    const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - begin), 2));
    if (idx < count) {
      elem = LoadBE32(base + static_cast<uint32_t>(begin + (static_cast<uint32_t>(idx) << 2)));
    }
  }
  if (is_eq) {
    if (flag) {
      ctx.r3.s64 = 0;
      return;
    }
    ctx.r3.u64 = ((LoadBE32(base + static_cast<uint32_t>(b + 12u)) & 0x80u) != 0u) ? 1u : 3u;
    return;
  }
  if (elem != 0u && LoadBE8(base + static_cast<uint32_t>(elem + 8u)) != 0u) {
    if (flag) {
      ctx.r3.s64 = 1;
      return;
    }
    ctx.r3.u64 = ((LoadBE32(base + static_cast<uint32_t>(b + 12u)) & 0x80u) != 0u) ? 1u : 4u;
    return;
  }
  ctx.r3.u64 = flag ? 2u : 5u;
}

// sub_828FAD00 (crackdown2_recomp.43.cpp:18008, 127L, 16c/4u)
REX_HOOK_RAW(sub_828FAD00) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_828FAD00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  sub_828FAB58(ctx, base);
  ctx.r3.u64 = static_cast<uint32_t>(LoadBE32(base + self) + 16u);
  ctx.r4.u64 = out;
  sub_8264A578(ctx, base);
  uint32_t ret = ctx.r3.u32;
  if ((ret & 0xFFu) == 0u &&
      static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + self) + 148u))) > 0) {
    do {
      const uint32_t obj = LoadBE32(base + self);
      if (LoadBE32(base + static_cast<uint32_t>(obj + 120u)) != 9u) {
        break;
      }
      ctx.r3.u64 = obj;
      sub_828FA9B8(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) == 0u) {
        break;
      }
      const uint32_t cur = LoadBE32(base + self);
      const uint32_t inner = static_cast<uint32_t>(cur + 16u);
      uint8_t ok = 0u;
      if (LoadBE32(base + static_cast<uint32_t>(cur + 120u)) == 0u) {
        ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(inner + 112u));
        sub_82F18048(ctx, base);
        StoreBE32(base + out, ctx.r3.u32);
        ok = 1u;
      }
      if (ok == 0u) {
        ret = 0u;
      } else {
        ctx.r3.u64 = inner;
        sub_8264A210(ctx, base);
        ret = 1u;
      }
    } while ((ret & 0xFFu) == 0u);
  }
  ctx.r3.u64 = ret;
}

// sub_82913C78 (crackdown2_recomp.61.cpp:17423, 103L, 16c/4u)
REX_HOOK_RAW(sub_82913C78) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82913C78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t str_a = static_cast<uint32_t>(frame.sp + 112u);
  const uint32_t str_b = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r3.u64 = str_a;
  ctx.r4.u64 = a;
  sub_82752520(ctx, base);
  ctx.r3.u64 = str_b;
  ctx.r4.u64 = b;
  sub_82752520(ctx, base);
  const uint32_t ptr_b = (LoadBE32(base + static_cast<uint32_t>(frame.sp + 104u)) >= 8u)
      ? LoadBE32(base + static_cast<uint32_t>(frame.sp + 84u))
      : static_cast<uint32_t>(frame.sp + 84u);
  const uint32_t ptr_a = (LoadBE32(base + static_cast<uint32_t>(frame.sp + 136u)) >= 8u)
      ? LoadBE32(base + static_cast<uint32_t>(frame.sp + 116u))
      : static_cast<uint32_t>(frame.sp + 116u);
  ctx.r3.u64 = ptr_a;
  ctx.r4.u64 = ptr_b;
  sub_82F24110(ctx, base);
  const uint32_t res = (ctx.r3.u32 >> 31) & 1u;
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 104u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 84u));
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), 7u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 84u), 0u);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 136u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 116u));
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = res;
}

// sub_829368D0 (crackdown2_recomp.76.cpp:17743, 59L, 16c/1u)
REX_HOOK_RAW(sub_829368D0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829368D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8216E790u;
  sub_82936808(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8210F610u;
  ctx.r5.u64 = arg;
  sub_82936708(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8216E788u;
  sub_82936808(ctx, base);
}

// sub_829391A8 (crackdown2_recomp.109.cpp:17839, 19L, 16c/15u)
REX_HOOK_RAW(sub_829391A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829391A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t top = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + top, 2u);
  StoreBE32(base + static_cast<uint32_t>(top + 4u), val);
  StoreBE32(base + static_cast<uint32_t>(self + 8u),
            static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 8u)) + 8u));
}

// sub_829397A0 (crackdown2_recomp.203.cpp:17156, 13L, 16c/11u)
REX_HOOK_RAW(sub_829397A0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829397A0(ctx, base);
    return;
  }
  const uint32_t top = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u));
  const uint32_t offset = static_cast<uint32_t>(ctx.r4.u32 + 1u) << 3;
  ctx.r4.u64 = static_cast<uint32_t>(top - offset);
  sub_829462D8(ctx, base);
}

// sub_829397C8 (crackdown2_recomp.115.cpp:17476, 90L, 16c/15u)
REX_HOOK_RAW(sub_829397C8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829397C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t state = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const int32_t key_idx = ctx.r6.s32;
  uint32_t errfunc = 0u;
  if (key_idx != 0) {
    uint32_t ptr = 0u;
    if (key_idx > 0) {
      ptr = static_cast<uint32_t>(
          LoadBE32(base + static_cast<uint32_t>(state + 12u)) + (static_cast<uint32_t>(key_idx) << 3) - 8u);
    } else {
      ctx.r3.u64 = state;
      ctx.r4.s64 = key_idx;
      sub_82937FE0(ctx, base);
      ptr = ctx.r3.u32;
    }
    errfunc = static_cast<uint32_t>(ptr - LoadBE32(base + static_cast<uint32_t>(state + 28u)));
  }
  const uint32_t top = LoadBE32(base + static_cast<uint32_t>(state + 8u));
  const uint32_t base_ptr = LoadBE32(base + static_cast<uint32_t>(state + 28u));
  const uint32_t func = static_cast<uint32_t>(top - (static_cast<uint32_t>(idx + 1u) << 3));
  const uint32_t pair = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE32(base + pair, func);
  StoreBE32(base + static_cast<uint32_t>(pair + 4u), val);
  ctx.r3.u64 = state;
  ctx.r4.u64 = 0x829397B8u;
  ctx.r5.u64 = pair;
  ctx.r6.u64 = static_cast<uint32_t>(func - base_ptr);
  ctx.r7.u64 = errfunc;
  sub_829468A8(ctx, base);
}

// sub_82947A98 (crackdown2_recomp.238.cpp:16142, 76L, 16c/14u)
REX_HOOK_RAW(sub_82947A98) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82947A98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  sub_829479D0(ctx, base);
  const uint32_t saved = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 16u)) + 16u);
  ctx.r5.s64 = 0;
  sub_82947540(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  sub_82947630(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 16u)) + 12u);
  ctx.r5.s64 = 0;
  sub_82947540(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = saved;
  sub_829476A8(ctx, base);
  ctx.r3.u64 = self;
  sub_829477F8(ctx, base);
}

// sub_8294CCD0 (crackdown2_recomp.215.cpp:17434, 30L, 16c/12u)
REX_HOOK_RAW(sub_8294CCD0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8294CCD0(ctx, base);
    return;
  }
  const int32_t id = ctx.r4.s32;
  ctx.r5.u64 = ctx.r4.u64;
  if (id < 257) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 32u));
    ctx.r4.u64 = 0x8216E270u;
    sub_8294A710(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(0x82021450u + (static_cast<uint32_t>(id - 257) << 2)));
}

// sub_82953F28 (crackdown2_recomp.172.cpp:18877, 96L, 16c/13u)
REX_HOOK_RAW(sub_82953F28) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82953F28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ev = ctx.r4.u32;
  sub_82953A20(ctx, base);
  if (static_cast<int32_t>(LoadBE32(base + ev)) == 11) {
    const int32_t val = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(ev + 4u)));
    if (val >= static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 52u))) && val < 250) {
      StoreBE32(base + static_cast<uint32_t>(self + 36u),
                static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 36u)) - 1u));
    }
  }
  const uint32_t obj = LoadBE32(base + self);
  const int32_t next_top = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 36u))) + 1;
  const int32_t max_top = static_cast<int32_t>(LoadBE8(base + static_cast<uint32_t>(obj + 71u)));
  if (next_top > max_top) {
    if (next_top >= 250) {
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
      ctx.r4.u64 = 0x820219DCu;
      sub_8294D320(ctx, base);
    }
    StoreBE8(base + static_cast<uint32_t>(LoadBE32(base + self) + 71u), static_cast<uint8_t>(next_top));
  }
  const uint32_t new_count = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 36u)) + 1u);
  StoreBE32(base + static_cast<uint32_t>(self + 36u), new_count);
  ctx.r3.u64 = self;
  ctx.r4.u64 = ev;
  ctx.r5.u64 = static_cast<uint32_t>(new_count - 1u);
  sub_82953DC8(ctx, base);
}

// sub_82955CF0 (crackdown2_recomp.140.cpp:18291, 40L, 16c/14u)
REX_HOOK_RAW(sub_82955CF0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82955CF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t out_slot = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r4.u64 = out_slot;
  __imp__NtResumeThread(ctx, base);
  if (ctx.r3.s32 < 0) {
    sub_829589D8(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + out_slot);
}

// sub_82A01DB0 (crackdown2_recomp.236.cpp:19403, 119L, 16c/9u)
REX_HOOK_RAW(sub_82A01DB0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A01DB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t obj = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  while (node != 0u) {
    const int32_t kind = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u)));
    if (kind == 1) {
      ctx.r3.u64 = obj;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
      sub_82A01DB0(ctx, base);
      if (ctx.r3.s32 != 0) {
        ctx.r3.s64 = 1;
        return;
      }
      node = LoadBE32(base + static_cast<uint32_t>(node + 12u));
    } else if (kind == 6) {
      node = LoadBE32(base + static_cast<uint32_t>(node + 24u));
    } else if (kind == 8) {
      node = LoadBE32(base + static_cast<uint32_t>(node + 16u));
    } else if (kind == 9) {
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(node + 36u)) & 0x200u;
      return;
    } else if (kind == 11) {
      node = LoadBE32(base + static_cast<uint32_t>(node + 48u));
    } else {
      ctx.r3.u64 = obj;
      ctx.r4.s64 = 0;
      ctx.r5.s64 = 0;
      ctx.r6.u64 = 0x82029934u;
      sub_82A01518(ctx, base);
      ctx.r3.s64 = 0;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82A01E80 (crackdown2_recomp.145.cpp:18847, 121L, 16c/11u)
REX_HOOK_RAW(sub_82A01E80) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A01E80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t obj = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  while (node != 0u) {
    const int32_t kind = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u)));
    if (kind == 1) {
      ctx.r3.u64 = obj;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
      sub_82A01E80(ctx, base);
      if (ctx.r3.s32 == 0) {
        ctx.r3.s64 = 0;
        return;
      }
      node = LoadBE32(base + static_cast<uint32_t>(node + 12u));
    } else if (kind == 6) {
      node = LoadBE32(base + static_cast<uint32_t>(node + 24u));
    } else if (kind == 8) {
      node = LoadBE32(base + static_cast<uint32_t>(node + 16u));
    } else if (kind == 9) {
      ctx.r3.s64 = (LoadBE32(base + static_cast<uint32_t>(node + 16u)) < 3u) ? 1 : 0;
      return;
    } else if (kind == 11) {
      node = LoadBE32(base + static_cast<uint32_t>(node + 48u));
    } else {
      ctx.r3.u64 = obj;
      ctx.r4.s64 = 0;
      ctx.r5.s64 = 0;
      ctx.r6.u64 = 0x82029934u;
      sub_82A01518(ctx, base);
      ctx.r3.s64 = 0;
      return;
    }
  }
  ctx.r3.s64 = 1;
}

// sub_82A49998 (crackdown2_recomp.134.cpp:19972, 87L, 16c/16u)
REX_HOOK_RAW(sub_82A49998) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A49998(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t c = ctx.r6.u32;
  const uint32_t out = ctx.r7.u32;
  ctx.r3.u64 = out;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 32;
  sub_82F21F60(ctx, base);
  uint32_t w0 = 1u;
  if ((b & 0x4u) != 0u) {
    w0 = 0x00200001u;
  }
  if ((b & 0x200u) != 0u) {
    w0 |= 0x00400000u;
  }
  StoreBE32(base + out, w0);
  StoreBE32(base + static_cast<uint32_t>(out + 4u), 1u);
  StoreBE32(base + static_cast<uint32_t>(out + 20u), 0xFFFF0000u);
  StoreBE32(base + static_cast<uint32_t>(out + 24u), c | 3u);
  const uint32_t w28 = (LoadBE32(base + static_cast<uint32_t>(out + 28u)) & 0x08000000u) |
                       (a & 0x03FFFFFCu) | 0x10000002u;
  StoreBE32(base + static_cast<uint32_t>(out + 28u), w28);
}

// sub_82A53590 (crackdown2_recomp.27.cpp:22189, 48L, 16c/1u)
REX_HOOK_RAW(sub_82A53590) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A53590(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + self);
  if (ptr != 0u) {
    ctx.r4.u64 = ptr;
    sub_82A5D710(ctx, base);
    StoreBE32(base + self, 0u);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
}

// sub_82AA5AD8 (crackdown2_recomp.245.cpp:19348, 132L, 16c/8u)
REX_HOOK_RAW(sub_82AA5AD8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AA5AD8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t node = ctx.r4.u32;
  const uint32_t count = ctx.r5.u32;
  const uint32_t packed = ctx.r6.u32;
  const uint32_t flags = ctx.r7.u32;
  uint32_t out = ctx.r8.u32;
  if ((LoadBE32(base + static_cast<uint32_t>(node + 8u)) & 0x3F80u) == 15872u) {
    ctx.r3.u64 = ((flags & 2u) != 0u) ? 4u : 1u;
    return;
  }
  bool seen_lt = false;
  bool seen_gt = false;
  if (count != 0u) {
    ctx.fpscr.DisableFlushMode();
    const double thresh = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
    uint32_t shift = 0u;
    uint32_t rem = count;
    do {
      ctx.r3.u64 = node;
      ctx.r4.u64 = PpcSrw(packed, shift) & 3u;
      ctx.r5.u64 = flags;
      sub_82B301C8(ctx, base);
      ctx.fpscr.DisableFlushMode();
      const double v = ctx.f1.f64;
      StoreBEF32(base + out, static_cast<float>(v));
      if (v < thresh) {
        seen_lt = true;
      } else if (v > thresh) {
        seen_gt = true;
      }
      shift = static_cast<uint32_t>(shift + 2u);
      out = static_cast<uint32_t>(out + 4u);
      rem = static_cast<uint32_t>(rem - 1u);
    } while (rem != 0u);
  }
  ctx.r3.s64 = (seen_lt && seen_gt) ? 1 : 2;
}

// sub_82AC11A0 (crackdown2_recomp.68.cpp:20453, 134L, 16c/8u)
REX_HOOK_RAW(sub_82AC11A0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AC11A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  for (;;) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = node;
    sub_82AC0BF8(ctx, base);
    if ((LoadBE32(base + static_cast<uint32_t>(node + 8u)) & 0x3F80u) == 14080u) {
      for (uint32_t it = LoadBE32(base + node); it != 0u; it = LoadBE32(base + static_cast<uint32_t>(it + 4u))) {
        if ((LoadBE32(base + it) & 0x0E000000u) == 0u) {
          continue;
        }
        const uint32_t child = LoadBE32(base + static_cast<uint32_t>(it + 12u));
        const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(child + 8u));
        if ((flags & 0x00800000u) != 0u || (flags & 0x01000000u) == 0u) {
          continue;
        }
        ctx.r3.u64 = self;
        ctx.r4.u64 = child;
        sub_82AC0BF8(ctx, base);
      }
      return;
    }
    uint32_t it = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    for (;;) {
      if (it == 0u) {
        return;
      }
      const uint32_t target = LoadBE32(base + static_cast<uint32_t>(it + 16u));
      if (target != 0u && (LoadBE32(base + it) & 0x0E000000u) != 0u) {
        const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(target + 8u));
        if ((flags & 0x3F80u) == 14080u) {
          if ((flags & 0x00800000u) != 0u || (flags & 0x01000000u) == 0u) {
            return;
          }
          node = target;
          break;
        }
      }
      it = LoadBE32(base + static_cast<uint32_t>(it + 8u));
    }
  }
}

// sub_82AC7608 (crackdown2_recomp.117.cpp:21413, 40L, 16c/10u)
REX_HOOK_RAW(sub_82AC7608) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AC7608(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t c = ctx.r5.u32;
  ctx.r3.u64 = b;
  ctx.r4.u64 = a;
  sub_82AA13E0(ctx, base);
  ctx.r3.u64 = a;
  ctx.r4.u64 = b;
  ctx.r5.u64 = c;
  sub_82AC7150(ctx, base);
}

// sub_82AD6100 (crackdown2_recomp.148.cpp:18113, 48L, 16c/1u)
REX_HOOK_RAW(sub_82AD6100) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AD6100(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg2 = ctx.r5.u32;
  for (uint32_t node = LoadBE32(base + static_cast<uint32_t>(ctx.r4.u32 + 4u));
       node != 0u;
       node = LoadBE32(base + static_cast<uint32_t>(node + 8u))) {
    const uint32_t child = LoadBE32(base + static_cast<uint32_t>(node + 16u));
    if (child != 0u) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = child;
      ctx.r5.u64 = arg2;
      sub_82AD6068(ctx, base);
    }
  }
}

// sub_82AF65B8 (crackdown2_recomp.62.cpp:21555, 72L, 16c/5u)
REX_HOOK_RAW(sub_82AF65B8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AF65B8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t out1 = ctx.r5.u32;
  const uint32_t out2 = ctx.r6.u32;
  const int32_t kind = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u)));
  if (kind == 14) {
    StoreBE32(base + out1, LoadBE32(base + static_cast<uint32_t>(node + 20u)));
    StoreBE32(base + out2, LoadBE32(base + static_cast<uint32_t>(node + 24u)));
    ctx.r3.s64 = 1;
    return;
  }
  if (kind == 15) {
    const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(node + 16u));
    if (sub < 4u) {
      StoreBE32(base + out1, 1u);
      StoreBE32(base + out2, 1u);
      ctx.r3.s64 = 1;
      return;
    }
    if (sub == 6u) {
      const uint32_t val = LoadBE32(base + static_cast<uint32_t>(node + 28u));
      if (val == 0u) {
        StoreBE32(base + out1, 0u);
        StoreBE32(base + out2, 0u);
        ctx.r3.s64 = 1;
        return;
      }
      const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(node + 24u));
      const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(arr + idx * 40u + 20u));
      sub_82AF6510(ctx, base);
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// ===== Wave 20 Part 3 (45 hooks) =====

// sub_82AF8818 (crackdown2_recomp.87.cpp:21455, 133L, 16c/4u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_82AF8818) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AF8818(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;

  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 564));
  ctx.r5.s64 = 0;
  ctx.r6.s64 = 1;
  ctx.r7.s64 = 2;
  ctx.r8.s64 = 4;
  sub_82B334D8(ctx, base);
  const uint32_t obj = ctx.r3.u32;

  uint32_t first_arg = arg4;
  if (LoadBE32(base + static_cast<uint32_t>(arg4 + 16)) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg4;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(arg4 + 12));
    sub_82A7B8F0(ctx, base);
    first_arg = ctx.r3.u32;
  }
  ctx.r3.u64 = obj;
  ctx.r4.u64 = first_arg;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(obj + 44), ctx.r3.u32);

  uint32_t second_arg = arg5;
  if (LoadBE32(base + static_cast<uint32_t>(arg5 + 16)) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg5;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(arg5 + 12));
    sub_82A7B8F0(ctx, base);
    second_arg = ctx.r3.u32;
  }
  ctx.r3.u64 = obj;
  ctx.r4.u64 = second_arg;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(obj + 48), ctx.r3.u32);

  const uint32_t p44 = LoadBE32(base + static_cast<uint32_t>(obj + 44));
  const uint32_t bits = (LoadBE32(base + p44) >> 25) & 0x7u;
  const uint32_t flags = (LoadBE32(base + static_cast<uint32_t>(obj + 8)) & ~0x1C000u) | (bits << 14);
  StoreBE32(base + static_cast<uint32_t>(obj + 8), flags);

  const uint32_t node = static_cast<uint32_t>((obj & ~1u) + 36u);
  const uint32_t node_base = static_cast<uint32_t>(node - 36u);
  const uint32_t new_head = static_cast<uint32_t>(node + 4u);
  const uint32_t head_slot = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 564)) + 24u);
  const uint32_t prev_tagged = static_cast<uint32_t>(head_slot - 36u) | 1u;

  StoreBE32(base + node, LoadBE32(base + head_slot));
  const uint32_t old_head = LoadBE32(base + head_slot) & ~1u;
  StoreBE32(base + old_head, node_base);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), prev_tagged);
  StoreBE32(base + head_slot, new_head);

  ctx.r3.u64 = obj;
}

// sub_82AFB080 (crackdown2_recomp.206.cpp:21033, 78L, 16c/10u, dir, r14+,lr,s:40,hc:1)
REX_HOOK_RAW(sub_82AFB080) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AFB080(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t index = ctx.r4.u32;
  const uint32_t pool = ctx.r5.u32;

  if (LoadBE32(base + static_cast<uint32_t>(self + 80)) == 0u) {
    const uint32_t count = LoadBE32(base + static_cast<uint32_t>(pool + 20));
    ctx.r3.u64 = pool;
    ctx.r4.u64 = static_cast<uint32_t>(count << 2);
    ctx.r5.s64 = 0;
    sub_82A6F9A0(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 80), ctx.r3.u32);
  }

  const uint32_t slot_off = static_cast<uint32_t>(index << 2);
  uint32_t table = LoadBE32(base + static_cast<uint32_t>(self + 80));
  if (LoadBE32(base + static_cast<uint32_t>(table + slot_off)) == 0u) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(pool + 12));
    const uint32_t entry_off = static_cast<uint32_t>(index * 40u);
    const uint32_t desc = LoadBE32(base + static_cast<uint32_t>(arr + entry_off));
    ctx.r3.u64 = pool;
    ctx.r4.u64 = desc & 0x1FFF8u;
    ctx.r5.s64 = 0;
    sub_82A6F9A0(ctx, base);
    table = LoadBE32(base + static_cast<uint32_t>(self + 80));
    StoreBE32(base + static_cast<uint32_t>(table + slot_off), ctx.r3.u32);
  }

  table = LoadBE32(base + static_cast<uint32_t>(self + 80));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(table + slot_off));
}

// sub_82AFC208 (crackdown2_recomp.56.cpp:22251, 92L, 16c/5u, dir, r14+,lr,s:12,hc:1)
REX_HOOK_RAW(sub_82AFC208) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AFC208(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 4));
  if ((cur & 1u) != 0u || cur == 0u) {
    return;
  }
  do {
    const uint32_t node = cur & ~1u;
    const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(node + 4));
    const uint32_t next = LoadBE32(base + node);
    const uint32_t prev_raw = LoadBE32(base + static_cast<uint32_t>(node + 4));
    StoreBE32(base + (prev & ~1u), next);
    const uint32_t prev_raw2 = LoadBE32(base + static_cast<uint32_t>(node + 4));
    const uint32_t next2 = LoadBE32(base + node);
    StoreBE32(base + (next2 & ~1u), prev_raw2);

    const uint32_t next_cur = ((prev_raw & 1u) == 0u) ? prev_raw : 0u;
    const uint32_t count = LoadBE32(base + static_cast<uint32_t>(cur + 12));
    ctx.r3.u64 = self;
    ctx.r4.u64 = cur;
    ctx.r5.u64 = static_cast<uint64_t>(count) * 12ull + 16ull;
    sub_82A5BF10(ctx, base);
    cur = next_cur;
  } while (cur != 0u);
}

// sub_82AFC308 (crackdown2_recomp.212.cpp:18094, 74L, 16c/15u, dir, r14+,lr)
REX_HOOK_RAW(sub_82AFC308) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AFC308(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t count = ctx.r4.u32;
  if (count <= 10u) {
    count = 10u;
  }

  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(static_cast<uint32_t>(count + 2u) << 3);
  sub_82A6F8F0(ctx, base);
  const uint32_t block = ctx.r3.u32;

  StoreBE32(base + static_cast<uint32_t>(block + 12), count);
  StoreBE32(base + static_cast<uint32_t>(block + 8), 0u);

  const uint32_t node = block & ~1u;
  const uint32_t new_head = static_cast<uint32_t>(node + 4u);
  const uint32_t tagged_self = self | 1u;

  StoreBE32(base + node, LoadBE32(base + self));
  const uint32_t old_head = LoadBE32(base + self) & ~1u;
  StoreBE32(base + old_head, node);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), tagged_self);
  StoreBE32(base + self, new_head);

  ctx.r3.u64 = block;
}

// sub_82B4F360 (crackdown2_recomp.53.cpp:21261, 94L, 16c/2u, pure_leaf, fp,i64)
REX_HOOK_RAW(sub_82B4F360) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82B4F360(ctx, base);
    return;
  }
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t r5 = ctx.r5.u32;
  const uint32_t sh5 = static_cast<uint32_t>(r5 - 1u);
  const uint32_t sh4 = static_cast<uint32_t>(r4 - 1u);

  const int32_t s_r9 = static_cast<int32_t>(PpcSlw(1u, sh5));
  const int32_t s_r8 = static_cast<int32_t>(PpcSlw(1u, sh4));
  const int32_t s_r11 = static_cast<int32_t>(PpcSlw(0xFFFFFFFFu, sh4));

  const double k_eps = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double f10 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(s_r9))));
  const double f12 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(s_r8))));
  const double f13 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(s_r11))));

  const double f0_div = static_cast<double>(static_cast<float>(k_eps / f10));
  const double hi = static_cast<double>(static_cast<float>(f12 - f0_div));

  double v = ctx.f1.f64;
  if (v > hi) {
    v = hi;
  }
  if (v < f13) {
    v = f13;
  }
  ctx.f1.f64 = v;

  const int32_t s_scale = static_cast<int32_t>(PpcSlw(1u, r5));
  const double scale = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(s_scale))));
  const double prod = static_cast<double>(static_cast<float>(scale * v));

  int32_t res = 0;
  if (std::isnan(prod)) {
    res = INT32_MIN;
  } else if (prod >= static_cast<double>(INT32_MAX)) {
    res = INT32_MAX;
  } else if (prod <= static_cast<double>(INT32_MIN)) {
    res = INT32_MIN;
  } else {
    res = static_cast<int32_t>(prod);
  }
  ctx.r3.u64 = static_cast<uint32_t>(res);
}

// sub_82BAA3F8 (crackdown2_recomp.187.cpp:22951, 69L, 16c/16u, pure_leaf, fp)
REX_HOOK_RAW(sub_82BAA3F8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82BAA3F8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;

  StoreBEF32(base + static_cast<uint32_t>(self + 12), static_cast<float>(ctx.f1.f64));
  StoreBE16(base + static_cast<uint32_t>(self + 6), 1u);
  StoreBE32(base + self, 0x820746C4u);
  StoreBE32(base + static_cast<uint32_t>(self + 8), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 16), LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(self + 20), LoadBE32(base + static_cast<uint32_t>(src + 4)));
  StoreBE32(base + static_cast<uint32_t>(self + 24), LoadBE32(base + static_cast<uint32_t>(src + 8)));
  StoreBE32(base + static_cast<uint32_t>(self + 28), LoadBE32(base + static_cast<uint32_t>(src + 12)));

  double v0 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 16)));
  const double v1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 20)));
  if (!(v0 < v1)) {
    v0 = v1;
  }
  const double v2 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 24)));
  StoreBEF32(base + static_cast<uint32_t>(self + 28), static_cast<float>(v0));
  if (v2 < v0) {
    v0 = v2;
  }
  StoreBEF32(base + static_cast<uint32_t>(self + 28), static_cast<float>(v0));
}

// sub_82BB59F0 (crackdown2_recomp.35.cpp:22553, 156L, 16c/1u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82BB59F0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82BB59F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t list_ptr = static_cast<uint32_t>(self + 7172);

  int32_t count = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 7176)));
  if (count > 0) {
    int32_t i = 0;
    uint32_t off = 0;
    do {
      const uint32_t data = LoadBE32(base + list_ptr);
      const uint32_t entry = static_cast<uint32_t>(data + off);
      if (LoadBE32(base + entry) == arg4 &&
          LoadBE32(base + static_cast<uint32_t>(entry + 4)) == arg5) {
        int32_t new_count = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(list_ptr + 4))) - 1;
        StoreBE32(base + static_cast<uint32_t>(list_ptr + 4), static_cast<uint32_t>(new_count));
        int32_t j = i;
        uint32_t move_off = off;
        while (j < new_count) {
          const uint32_t move_data = LoadBE32(base + list_ptr);
          const uint32_t dst = static_cast<uint32_t>(move_data + move_off);
          const uint32_t src = static_cast<uint32_t>(dst + 8);
          StoreBE32(base + dst, LoadBE32(base + src));
          StoreBE32(base + static_cast<uint32_t>(dst + 4), LoadBE32(base + static_cast<uint32_t>(src + 4)));
          ++j;
          move_off = static_cast<uint32_t>(move_off + 8);
          new_count = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(list_ptr + 4)));
        }
        --i;
        off = static_cast<uint32_t>(off - 8);
      }
      count = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 7176)));
      ++i;
      off = static_cast<uint32_t>(off + 8);
    } while (i < count);
  }

  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  ctx.r5.u64 = arg5;
  ctx.r6.s64 = 0;
  sub_82BB5068(ctx, base);

  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(list_ptr + 8)) & 0x3FFFFFFFu;
  const uint32_t cur_count = LoadBE32(base + static_cast<uint32_t>(list_ptr + 4));
  if (cur_count == cap) {
    ctx.r3.u64 = list_ptr;
    ctx.r4.s64 = 8;
    sub_82BA4B18(ctx, base);
  }

  const uint32_t final_count = LoadBE32(base + static_cast<uint32_t>(list_ptr + 4));
  const uint32_t final_data = LoadBE32(base + list_ptr);
  const uint32_t dst = static_cast<uint32_t>(final_data + static_cast<uint32_t>(final_count << 3));
  StoreBE32(base + static_cast<uint32_t>(list_ptr + 4), static_cast<uint32_t>(final_count + 1u));
  StoreBE32(base + dst, arg4);
  StoreBE32(base + static_cast<uint32_t>(dst + 4), arg5);
}

// sub_82BC91A8 (crackdown2_recomp.104.cpp:23608, 9L, 16c/6u, pure_leaf, tiny)
REX_HOOK_RAW(sub_82BC91A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82BC91A8(ctx, base);
    return;
  }
  ctx.r3.u64 = 0x83083E6Cu;
}

// sub_82C3F788 (crackdown2_recomp.92.cpp:24347, 41L, 16c/16u, dir, r14+,lr)
REX_HOOK_RAW(sub_82C3F788) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82C3F788(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r7.s64 = 0;
  ctx.r8.s64 = 0;
  sub_82C3F4B8(ctx, base);
  StoreBE32(base + self, 0x8208084Cu);
  ctx.r3.u64 = self;
}

// sub_82C4DF70 (crackdown2_recomp.92.cpp:24519, 108L, 16c/15u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82C4DF70) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82C4DF70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  constexpr uint32_t kFreeFnPtr = 0x83084AACu;

  StoreBE32(base + self, 0x82080E98u);

  uint32_t p = LoadBE32(base + static_cast<uint32_t>(self + 12));
  if (p != 0u) {
    ctx.r3.u64 = p;
    ctx.ctr.u64 = LoadBE32(base + kFreeFnPtr);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  p = LoadBE32(base + static_cast<uint32_t>(self + 16));
  if (p != 0u) {
    ctx.r3.u64 = p;
    ctx.ctr.u64 = LoadBE32(base + kFreeFnPtr);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  p = LoadBE32(base + static_cast<uint32_t>(self + 20));
  if (p != 0u) {
    ctx.r3.u64 = p;
    ctx.ctr.u64 = LoadBE32(base + kFreeFnPtr);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + static_cast<uint32_t>(self + 20), 0u);
  }
  p = LoadBE32(base + static_cast<uint32_t>(self + 24));
  if (p != 0u) {
    ctx.r3.u64 = p;
    ctx.ctr.u64 = LoadBE32(base + kFreeFnPtr);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }

  StoreBE32(base + self, 0x820FCCD8u);
}

// sub_82CBCC70 (crackdown2_recomp.235.cpp:25657, 5L, 16c/14u, tailcall_only, tiny,tail,hc:1)
REX_HOOK_RAW(sub_82CBCC70) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82CBCC70(ctx, base);
    return;
  }
  sub_82CBCB20(ctx, base);
  return;
}

// sub_82CEB4D0 (crackdown2_recomp.239.cpp:25959, 85L, 16c/12u, dir, r14+,lr,fp,f14+,i64,hc:1)
REX_HOOK_RAW(sub_82CEB4D0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82CEB4D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const double hi = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 4)));
  const double lo = static_cast<double>(LoadBEF32(base + self));
  const double range = static_cast<double>(static_cast<float>(hi - lo));
  const double k_ref = static_cast<double>(LoadBEF32(base + 0x8211499Cu));

  if (range == k_ref) {
    const double cur_lo = static_cast<double>(LoadBEF32(base + self));
    ctx.f1.f64 = static_cast<double>(static_cast<float>(cur_lo + k_ref));
  } else {
    sub_82F187F0(ctx, base);
    const int64_t r = static_cast<int64_t>(ctx.r3.s32);
    const double cur_lo = static_cast<double>(LoadBEF32(base + self));
    const double scale = LoadBEF64(base + 0x820960D0u);
    const double f10 = static_cast<double>(r) * scale;
    const double f9 = f10 * range;
    const double f8 = static_cast<double>(static_cast<float>(f9));
    ctx.f1.f64 = static_cast<double>(static_cast<float>(cur_lo + f8));
  }
}

// sub_82D01BF8 (crackdown2_recomp.223.cpp:26567, 108L, 16c/10u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_82D01BF8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82D01BF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out = ctx.r3.u32;
  const uint32_t item = ctx.r5.u32;
  const uint32_t list = ctx.r6.u32;

  StoreBE64(base + static_cast<uint32_t>(frame.sp + 160), ctx.r7.u64);
  const uint32_t node = LoadBE32(base + static_cast<uint32_t>(frame.sp + 160));
  const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(frame.sp + 164));
  const uint32_t next = LoadBE32(base + node);
  const uint32_t head = LoadBE32(base + list);

  StoreBE32(base + static_cast<uint32_t>(out + 4), prev);
  StoreBE32(base + out, next);

  if (node == head) {
    StoreBE32(base + list, next);
  } else {
    StoreBE32(base + prev, next);
  }
  if (node == LoadBE32(base + static_cast<uint32_t>(list + 4))) {
    StoreBE32(base + static_cast<uint32_t>(list + 4), prev);
  }

  StoreBE32(base + node, LoadBE32(base + static_cast<uint32_t>(list + 8)));
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(list + 20));
  StoreBE32(base + static_cast<uint32_t>(list + 8), node);
  StoreBE32(base + static_cast<uint32_t>(list + 20), static_cast<uint32_t>(count - 1u));

  const uint32_t inner = LoadBE32(base + static_cast<uint32_t>(item + 8));
  const uint32_t inner_vtbl = LoadBE32(base + inner);
  ctx.r3.u64 = inner;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(inner_vtbl + 8));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  const uint32_t item_vtbl = LoadBE32(base + item);
  const uint32_t mgr = LoadBE32(base + 0x83085B00u);
  ctx.r3.u64 = item;
  ctx.r4.s64 = 0;
  ctx.ctr.u64 = LoadBE32(base + item_vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  ctx.r3.u64 = mgr;
  ctx.r4.u64 = item;
  sub_82CBCB20(ctx, base);

  ctx.r3.u64 = out;
}

// sub_82DACF78 (crackdown2_recomp.200.cpp:28572, 113L, 16c/14u, pure_leaf, fp_hvy)
REX_HOOK_RAW(sub_82DACF78) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DACF78(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;

  const double a0 = static_cast<double>(LoadBEF32(base + a));
  const double a1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 4)));
  const double a2 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 8)));
  const double a3 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 12)));
  const double a4 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 16)));
  const double a5 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(a + 20)));

  double b0 = static_cast<double>(LoadBEF32(base + b));
  double b1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 4)));
  StoreBEF32(base + a, static_cast<float>(std::fma(b1, a3, static_cast<double>(static_cast<float>(b0 * a0)))));

  double b4 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 16)));
  double b3 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 12)));
  StoreBEF32(base + static_cast<uint32_t>(a + 12), static_cast<float>(std::fma(b4, a3, static_cast<double>(static_cast<float>(b3 * a0)))));

  b1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 4)));
  b0 = static_cast<double>(LoadBEF32(base + b));
  StoreBEF32(base + static_cast<uint32_t>(a + 4), static_cast<float>(std::fma(b1, a4, static_cast<double>(static_cast<float>(b0 * a1)))));

  b4 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 16)));
  b3 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 12)));
  StoreBEF32(base + static_cast<uint32_t>(a + 16), static_cast<float>(std::fma(b4, a4, static_cast<double>(static_cast<float>(b3 * a1)))));

  b1 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 4)));
  const double b2 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 8)));
  b0 = static_cast<double>(LoadBEF32(base + b));
  const double t2 = static_cast<double>(static_cast<float>(std::fma(b1, a5, static_cast<double>(static_cast<float>(b0 * a2)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 8), static_cast<float>(t2 + b2));

  b4 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 16)));
  const double b5 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 20)));
  b3 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(b + 12)));
  const double t5 = static_cast<double>(static_cast<float>(std::fma(b4, a5, static_cast<double>(static_cast<float>(b3 * a2)))));
  StoreBEF32(base + static_cast<uint32_t>(a + 20), static_cast<float>(t5 + b5));
}

// sub_82DC88D0 (crackdown2_recomp.53.cpp:27922, 154L, 16c/16u, dir, r14+,lr,hc:5)
REX_HOOK_RAW(sub_82DC88D0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DC88D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  uint32_t cur = ctx.r5.u32;
  const uint8_t arg6 = ctx.r6.u8;

  const uint32_t obj = LoadBE32(base + arg4);
  const uint32_t r25 = LoadBE32(base + static_cast<uint32_t>(obj + 648));
  ctx.r3.u64 = obj;
  ctx.r4.s64 = 7;
  sub_82286958(ctx, base);
  const uint32_t r27 = ctx.r3.u32;

  uint32_t item = LoadBE32(base + cur);
  while (item != 0u) {
    StoreBE8(base + static_cast<uint32_t>(frame.sp + 80), arg6);
    ctx.r3.u64 = r25;
    ctx.r4.s64 = 52;
    ctx.r5.s64 = 0;
    sub_82D983F8(ctx, base);

    uint32_t res = 0u;
    if (ctx.r3.u32 != 0u) {
      ctx.r4.u64 = arg4;
      ctx.r5.u64 = r27;
      ctx.r6.u64 = LoadBE32(base + static_cast<uint32_t>(cur + 4));
      sub_821E6790(ctx, base);
      res = ctx.r3.u32;
    }

    StoreBE32(base + static_cast<uint32_t>(frame.sp + 88), res);
    StoreBE8(base + static_cast<uint32_t>(frame.sp + 96), 0u);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 92), 0u);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112);
    ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 88);
    sub_823BF258(ctx, base);

    ctx.r3.u64 = self;
    ctx.r4.u64 = arg4;
    ctx.r5.u64 = LoadBE32(base + cur);
    ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 112);
    ctx.r7.u64 = static_cast<uint32_t>(frame.sp + 80);
    sub_82DBAE00(ctx, base);

    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112);
    sub_82DB4370(ctx, base);

    if ((LoadBE8(base + static_cast<uint32_t>(frame.sp + 96)) & 0x2u) == 0u) {
      const uint32_t p0 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 88));
      if (p0 != 0u) {
        ctx.r3.u64 = p0;
        sub_82D9FB58(ctx, base);
      }
    }
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 88), 0u);

    if ((LoadBE8(base + static_cast<uint32_t>(frame.sp + 96)) & 0x1u) == 0u) {
      const uint32_t p1 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 92));
      if (p1 != 0u) {
        ctx.r3.u64 = p1;
        sub_82D9FB58(ctx, base);
      }
    }
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 92), 0u);

    cur = static_cast<uint32_t>(cur + 8u);
    item = LoadBE32(base + cur);
  }
}

// sub_82DE99B0 (crackdown2_recomp.240.cpp:29697, 129L, 16c/16u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_82DE99B0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DE99B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arr_hdr = static_cast<uint32_t>(self + 36);
  const uint32_t count = LoadBE32(base + arr_hdr);

  StoreBE32(base + self, 0x820C6B7Cu);

  if (count != 0u) {
    uint32_t off = 0u;
    for (uint32_t i = 0u; i < count; ++i, off = static_cast<uint32_t>(off + 12u)) {
      uint32_t elem = 0u;
      if (i < 16u) {
        elem = static_cast<uint32_t>(arr_hdr + off + 16u);
      } else {
        elem = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(arr_hdr + 4)) + off - 192u);
      }

      if (static_cast<int32_t>(LoadBE32(base + elem)) == 2 &&
          LoadBE8(base + static_cast<uint32_t>(elem + 8)) != 0u) {
        const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(elem + 4));
        if (obj != 0u) {
          const uint32_t vtbl = LoadBE32(base + obj);
          ctx.r3.u64 = obj;
          ctx.r4.s64 = 0;
          ctx.ctr.u64 = LoadBE32(base + vtbl);
          REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

          const uint32_t inline_base = static_cast<uint32_t>(self + 244);
          const uint32_t inline_lo = static_cast<uint32_t>(inline_base + 4);
          const uint32_t inline_hi = static_cast<uint32_t>(inline_base + 516);
          if (obj < inline_lo || obj >= inline_hi) {
            ctx.r3.u64 = obj;
            sub_82D988C0(ctx, base);
          }
        }
      }
    }
  }

  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 40));
  sub_82D988C0(ctx, base);
  StoreBE32(base + self, 0x820C8750u);
}

// sub_82E40900 (crackdown2_recomp.26.cpp:29780, 199L, 16c/6u, pure_leaf, fp_hvy,s:24)
REX_HOOK_RAW(sub_82E40900) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82E40900(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t px = ctx.r4.u32;
  const uint32_t py = ctx.r5.u32;

  const double x0 = static_cast<double>(LoadBEF32(base + px));
  const double y0 = static_cast<double>(LoadBEF32(base + py));
  const double x1 = static_cast<double>(static_cast<float>(
      static_cast<double>(static_cast<float>(std::fma(
          static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 52))), y0,
          static_cast<double>(static_cast<float>(static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 48))) * x0))))) +
      static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 56)))));
  StoreBEF32(base + px, static_cast<float>(x1));

  const double y1 = static_cast<double>(static_cast<float>(
      static_cast<double>(static_cast<float>(std::fma(
          static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 64))), y0,
          static_cast<double>(static_cast<float>(static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 60))) * x0))))) +
      static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 68)))));
  StoreBEF32(base + py, static_cast<float>(y1));

  const double rx = static_cast<double>(LoadBEF32(base + px));
  const uint32_t b0 = (rx > static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 104)))) ? 1u : 0u;
  const uint32_t b1 = (y1 > static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 108)))) ? 1u : 0u;
  const uint32_t b2 = (rx < static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 96)))) ? 1u : 0u;
  const uint32_t b3 = (y1 < static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 100)))) ? 1u : 0u;

  const uint32_t code = (b3 << 3) | (b2 << 2) | (b1 << 1) | b0;
  const uint32_t idx = LoadBE8(base + static_cast<uint32_t>(0x820C9F28u + code));
  const uint32_t m = static_cast<uint32_t>(self + static_cast<uint32_t>(idx * 24u));

  const double x2 = static_cast<double>(static_cast<float>(
      static_cast<double>(static_cast<float>(std::fma(
          static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(m + 140))), y1,
          static_cast<double>(static_cast<float>(static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(m + 136))) * rx))))) +
      static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(m + 144)))));
  StoreBEF32(base + px, static_cast<float>(x2));

  const double y2 = static_cast<double>(static_cast<float>(
      static_cast<double>(static_cast<float>(std::fma(
          static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(m + 152))), y1,
          static_cast<double>(static_cast<float>(static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(m + 148))) * rx))))) +
      static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(m + 156)))));
  StoreBEF32(base + py, static_cast<float>(y2));

  const double rx2 = static_cast<double>(LoadBEF32(base + px));
  const double x3 = static_cast<double>(static_cast<float>(
      static_cast<double>(static_cast<float>(std::fma(
          static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 116))), y2,
          static_cast<double>(static_cast<float>(static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 112))) * rx2))))) +
      static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 120)))));
  StoreBEF32(base + px, static_cast<float>(x3));

  const double y3 = static_cast<double>(static_cast<float>(
      static_cast<double>(static_cast<float>(std::fma(
          static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 128))), y2,
          static_cast<double>(static_cast<float>(static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 124))) * rx2))))) +
      static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(self + 132)))));
  StoreBEF32(base + py, static_cast<float>(y3));
}

// sub_82E7CF70 (crackdown2_recomp.98.cpp:29624, 51L, 16c/12u, dir, r14+,lr)
REX_HOOK_RAW(sub_82E7CF70) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82E7CF70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;

  StoreBE32(base + self, target);
  StoreBE32(base + static_cast<uint32_t>(self + 4), 0u);
  const uint32_t flags = LoadBE8(base + static_cast<uint32_t>(target + 32));
  if ((flags & 0xFFFFFF80u) == 0u && flags != 1u) {
    ctx.r3.u64 = target;
    sub_82E7CF28(ctx, base);
  }
  ctx.r3.u64 = self;
}

// sub_82ED7FA8 (crackdown2_recomp.44.cpp:31085, 143L, 16c/7u, pure_leaf, )
REX_HOOK_RAW(sub_82ED7FA8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82ED7FA8(ctx, base);
    return;
  }
  uint32_t dst = ctx.r3.u32;
  uint32_t src = ctx.r4.u32;
  const uint32_t count = ctx.r5.u32;

  const uint32_t rem = count & 0xFu;
  for (uint32_t i = 0u; i < rem; ++i) {
    StoreBE32(base + dst, LoadBE32(base + src));
    src = static_cast<uint32_t>(src + 4u);
    dst = static_cast<uint32_t>(dst + 4u);
  }

  const uint32_t blocks = (count >> 4) & 0x0FFFFFFFu;
  for (uint32_t b = 0u; b < blocks; ++b) {
    for (uint32_t g = 0u; g < 64u; g += 16u) {
      const uint32_t w0 = LoadBE32(base + static_cast<uint32_t>(src + g));
      const uint32_t w1 = LoadBE32(base + static_cast<uint32_t>(src + g + 4u));
      const uint32_t w2 = LoadBE32(base + static_cast<uint32_t>(src + g + 8u));
      const uint32_t w3 = LoadBE32(base + static_cast<uint32_t>(src + g + 12u));
      StoreBE32(base + static_cast<uint32_t>(dst + g), w0);
      StoreBE32(base + static_cast<uint32_t>(dst + g + 4u), w1);
      StoreBE32(base + static_cast<uint32_t>(dst + g + 8u), w2);
      StoreBE32(base + static_cast<uint32_t>(dst + g + 12u), w3);
    }
    src = static_cast<uint32_t>(src + 64u);
    dst = static_cast<uint32_t>(dst + 64u);
  }
}

// sub_82EE7D18 (crackdown2_recomp.116.cpp:30239, 116L, 16c/10u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82EE7D18) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82EE7D18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;

  ctx.r3.u64 = self;
  ctx.r4.u64 = ptr;
  ctx.r5.u64 = len;
  sub_82EE7790(ctx, base);

  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24));
    const uint32_t buf = (cap >= 16u) ? LoadBE32(base + static_cast<uint32_t>(self + 4)) : static_cast<uint32_t>(self + 4);
    ctx.r3.u64 = self;
    ctx.r4.u64 = self;
    ctx.r5.u64 = static_cast<uint32_t>(ptr - buf);
    ctx.r6.u64 = len;
    sub_82EE7C30(ctx, base);
    return;
  }

  ctx.r3.u64 = self;
  ctx.r4.u64 = len;
  ctx.r5.s64 = 0;
  sub_82EE7A48(ctx, base);

  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t inline_ptr = static_cast<uint32_t>(self + 4);
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24));
    const uint32_t dst = (cap >= 16u) ? LoadBE32(base + inline_ptr) : inline_ptr;
    ctx.r3.u64 = dst;
    ctx.r4.u64 = cap;
    ctx.r5.u64 = ptr;
    ctx.r6.u64 = len;
    sub_82F17BE0(ctx, base);

    StoreBE32(base + static_cast<uint32_t>(self + 20), len);
    const uint32_t cap2 = LoadBE32(base + static_cast<uint32_t>(self + 24));
    const uint32_t nul_base = (cap2 >= 16u) ? LoadBE32(base + inline_ptr) : inline_ptr;
    StoreBE8(base + static_cast<uint32_t>(nul_base + len), 0u);
  }
  ctx.r3.u64 = self;
}

// sub_82F041D8 (crackdown2_recomp.251.cpp:32850, 165L, 16c/10u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_82F041D8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F041D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t mask = ctx.r3.u32;
  constexpr uint32_t kList = 0x834146E0u;
  constexpr uint32_t kMap = 0x834146D4u;

  uint32_t head = LoadBE32(base + static_cast<uint32_t>(kList + 4));
  uint32_t cur = LoadBE32(base + head);
  while (cur != head) {
    const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(cur + 8));
    if ((LoadBE32(base + static_cast<uint32_t>(obj + 4)) & mask) == 0u) {
      cur = LoadBE32(base + cur);
      continue;
    }

    const uint32_t key_ptr = static_cast<uint32_t>(obj + 8);
    if (key_ptr != 0u) {
      ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80);
      ctx.r4.u64 = kMap;
      ctx.r5.u64 = key_ptr;
      sub_82F036E0(ctx, base);

      const uint32_t map_end = LoadBE32(base + static_cast<uint32_t>(kMap + 4));
      const uint32_t found = LoadBE32(base + static_cast<uint32_t>(frame.sp + 80));
      if (found != map_end) {
        ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 84);
        ctx.r4.u64 = kMap;
        ctx.r5.u64 = found;
        sub_82F038C0(ctx, base);
        head = LoadBE32(base + static_cast<uint32_t>(kList + 4));
      }
    }

    const uint32_t next = LoadBE32(base + cur);
    if (cur != head) {
      const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(cur + 4));
      StoreBE32(base + prev, next);
      const uint32_t cur_next = LoadBE32(base + cur);
      const uint32_t cur_prev = LoadBE32(base + static_cast<uint32_t>(cur + 4));
      StoreBE32(base + static_cast<uint32_t>(cur_next + 4), cur_prev);

      ctx.r3.u64 = cur;
      sub_8264DCF8(ctx, base);

      const uint32_t sz = LoadBE32(base + static_cast<uint32_t>(kList + 8));
      StoreBE32(base + static_cast<uint32_t>(kList + 8), static_cast<uint32_t>(sz - 1u));
    }

    cur = next;
    const uint32_t vtbl1 = LoadBE32(base + obj);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
    ctx.r4.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl1 + 24));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

    const uint32_t vtbl2 = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl2 + 40));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      const uint32_t vtbl3 = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.r4.s64 = 1;
      ctx.ctr.u64 = LoadBE32(base + vtbl3);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }

    head = LoadBE32(base + static_cast<uint32_t>(kList + 4));
  }
}

// sub_82F1D3B0 (crackdown2_recomp.105.cpp:31980, 9L, 16c/16u, tailcall_only, tiny,tail)
REX_HOOK_RAW(sub_82F1D3B0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F1D3B0(ctx, base);
    return;
  }
  ctx.r8.u64 = ctx.r7.u64;
  ctx.r7.s64 = 0;
  sub_82338AD0(ctx, base);
  return;
}

// sub_82F1F0F0 (crackdown2_recomp.17.cpp:32005, 7L, 16c/13u, tailcall_only, tiny,tail)
REX_HOOK_RAW(sub_82F1F0F0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F1F0F0(ctx, base);
    return;
  }
  ctx.r6.s64 = 1;
  sub_82F1EDF8(ctx, base);
  return;
}

// sub_82F352A8 (crackdown2_recomp.3.cpp:30292, 24L, 16c/16u, tailcall_only, s:72,tail,imp:1)
REX_HOOK_RAW(sub_82F352A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F352A8(ctx, base);
    return;
  }
  const uint32_t bucket_off = static_cast<uint32_t>(PpcSraw(ctx.r3.u32, 5u) << 2);
  const uint32_t row = LoadBE32(base + static_cast<uint32_t>(0x83A483E0u + bucket_off));
  const uint32_t slot = ctx.r3.u32 & 0x1Fu;
  ctx.r3.u64 = static_cast<uint32_t>(row + static_cast<uint32_t>(slot * 72u) + 12u);
  __imp__RtlLeaveCriticalSection(ctx, base);
  return;
}

// sub_82F3F1F8 (crackdown2_recomp.107.cpp:32650, 44L, 16c/3u, dir, r14+,lr)
REX_HOOK_RAW(sub_82F3F1F8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F3F1F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_82BA9FE0(ctx, base);
  if (ctx.r3.s32 == 0) {
    ctx.r3.s64 = 1;
  } else {
    ctx.r3.u64 = self;
    sub_82BA9FE0(ctx, base);
  }
}

// sub_82F4B198 (crackdown2_recomp.188.cpp:31871, 47L, 16c/8u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82F4B198) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F4B198(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;

  ctx.r3.u64 = self;
  ctx.r4.u64 = PpcSraw(val, 8u) & 0xFFu;
  sub_82F4B0C8(ctx, base);

  ctx.r3.u64 = self;
  ctx.r4.u64 = val & 0xFFu;
  sub_82F4B0C8(ctx, base);
}

// sub_822122E8 (crackdown2_recomp.244.cpp:298, 124L, 15c/15u, ind, lr,bctrl)
REX_HOOK_RAW(sub_822122E8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_822122E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t p = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 16));
  const uint8_t b1505 = LoadBE8(base + static_cast<uint32_t>(p + 1505));
  const uint8_t b1504 = LoadBE8(base + static_cast<uint32_t>(p + 1504));

  if (((b1505 & 0x08u) == 0u) && ((b1504 & 0x08u) == 0u)) {
    ctx.r3.s64 = 0;
    return;
  }
  if ((b1505 & 0x20u) != 0u || (b1505 & 0x80u) != 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  if ((b1505 & 0x04u) != 0u) {
    const uint32_t raw = LoadBE32(base + static_cast<uint32_t>(p + 516));
    if (raw != 0u && static_cast<uint32_t>(raw - 28u) != 0u) {
      const uint32_t raw2 = LoadBE32(base + static_cast<uint32_t>(p + 516));
      const uint32_t target = (raw2 != 0u) ? static_cast<uint32_t>(raw2 - 28u) : 0u;
      const uint32_t vtbl = LoadBE32(base + target);
      ctx.r3.u64 = target;
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1292));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if ((ctx.r3.u32 & 0xFFu) != 0u) {
        ctx.r3.s64 = 0;
        return;
      }
    }
  }
  ctx.r3.s64 = 1;
}

// sub_8227E340 (crackdown2_recomp.113.cpp:1085, 43L, 15c/15u, dir, r14+,lr)
REX_HOOK_RAW(sub_8227E340) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8227E340(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r6.s64 = 0;
  ctx.r7.s64 = 0;
  ctx.r8.s64 = 0;
  sub_82C40A28(ctx, base);
  StoreBE32(base + self, 0x8208084Cu);
  ctx.r3.u64 = self;
}

// sub_823CDC28 (crackdown2_recomp.181.cpp:4283, 47L, 15c/12u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_823CDC28) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823CDC28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  uint32_t ptr = ctx.r3.u32;
  const uint32_t stride = ctx.r4.u32;
  int32_t rem = static_cast<int32_t>(static_cast<uint32_t>(ctx.r5.u32 - 1u));
  const uint32_t fn = ctx.r6.u32;

  while (rem >= 0) {
    ctx.r3.u64 = ptr;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ptr = static_cast<uint32_t>(ptr + stride);
    rem = static_cast<int32_t>(static_cast<uint32_t>(rem) - 1u);
  }
}

// sub_823E33E0 (crackdown2_recomp.40.cpp:4486, 74L, 15c/7u, dir, r14+,lr)
REX_HOOK_RAW(sub_823E33E0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823E33E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t sub = static_cast<uint32_t>(self + 12);

  StoreBE32(base + self, 0x820FEC80u);
  StoreBE32(base + static_cast<uint32_t>(self + 8), 0x8215790Cu);
  StoreBE32(base + static_cast<uint32_t>(self + 84), 0x820FA9B0u);

  ctx.r3.u64 = self;
  ctx.r4.u64 = sub;
  sub_823E4100(ctx, base);

  const uint32_t vbptr = LoadBE32(base + self);
  const uint32_t vboff = LoadBE32(base + static_cast<uint32_t>(vbptr + 4));
  StoreBE32(base + static_cast<uint32_t>(self + vboff), 0x820FA960u);

  ctx.r3.u64 = sub;
  sub_823E42C0(ctx, base);

  StoreBE32(base + static_cast<uint32_t>(self + 72), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 76), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 12), 0x820FA928u);
  ctx.r3.u64 = self;
}

// sub_823FE648 (crackdown2_recomp.146.cpp:4805, 69L, 15c/15u, dir, r14+,lr,imp:2,hc:4)
REX_HOOK_RAW(sub_823FE648) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_823FE648(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t size = static_cast<uint32_t>(ctx.r3.u32 << 3);

  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);

  ctx.r3.s64 = 4;
  ctx.r4.u64 = size;
  sub_8264CF78(ctx, base);
  const uint32_t ptr = ctx.r3.u32;

  sub_8264D4C8(ctx, base);
  const uint32_t tag = ctx.r3.u32;

  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = tag;
  sub_8264D770(ctx, base);

  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);

  ctx.r3.u64 = ptr;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = size;
  sub_82954CA0(ctx, base);

  ctx.r3.u64 = ptr;
}

// sub_8243B338 (crackdown2_recomp.23.cpp:5458, 176L, 15c/9u, dir+ind, r14+,lr,bctrl,hc:3)
REX_HOOK_RAW(sub_8243B338) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8243B338(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  uint32_t err = 0u;

  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
  ctx.r4.u64 = self;
  sub_82642780(ctx, base);

  if (LoadBE8(base + static_cast<uint32_t>(frame.sp + 92)) != 0u) {
    const uint32_t vb = LoadBE32(base + self);
    const uint32_t voff = LoadBE32(base + static_cast<uint32_t>(vb + 4));
    const uint32_t ios = static_cast<uint32_t>(self + voff);

    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80);
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(ios + 36));
    sub_823E4DC0(ctx, base);

    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80);
    sub_82437AA8(ctx, base);
    const uint32_t facet = ctx.r3.u32;

    const uint32_t ref = LoadBE32(base + static_cast<uint32_t>(frame.sp + 80));
    if (ref != 0u) {
      ctx.r3.u64 = ref;
      sub_823E5490(ctx, base);
      if (ctx.r3.u32 != 0u) {
        const uint32_t dvtbl = LoadBE32(base + ctx.r3.u32);
        ctx.r4.s64 = 1;
        ctx.ctr.u64 = LoadBE32(base + dvtbl);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
    }

    const uint32_t vb2 = LoadBE32(base + self);
    const uint32_t voff2 = LoadBE32(base + static_cast<uint32_t>(vb2 + 4));
    const uint32_t ios2 = static_cast<uint32_t>(self + voff2);
    const uint32_t facet_vtbl = LoadBE32(base + facet);

    StoreBE8(base + static_cast<uint32_t>(frame.sp + 80), static_cast<uint8_t>(err));
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 84), LoadBE32(base + static_cast<uint32_t>(ios2 + 40)));

    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 96);
    ctx.r4.u64 = facet;
    ctx.r5.u64 = LoadBE64(base + static_cast<uint32_t>(frame.sp + 80));
    ctx.r6.u64 = ios2;
    ctx.r7.u64 = LoadBE8(base + static_cast<uint32_t>(ios2 + 48));
    ctx.r8.u64 = arg4 & 0xFFFFu;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(facet_vtbl + 24));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

    if (LoadBE8(base + static_cast<uint32_t>(frame.sp + 96)) != 0u) {
      err = 4u;
    }
  }

  const uint32_t vb3 = LoadBE32(base + self);
  const uint32_t voff3 = LoadBE32(base + static_cast<uint32_t>(vb3 + 4));
  const uint32_t ios3 = static_cast<uint32_t>(self + voff3);
  if (err != 0u) {
    uint32_t state = LoadBE32(base + static_cast<uint32_t>(ios3 + 8)) | err;
    if (LoadBE32(base + static_cast<uint32_t>(ios3 + 40)) == 0u) {
      state |= 4u;
    }
    state &= 0x17u;
    const uint32_t exc = LoadBE32(base + static_cast<uint32_t>(ios3 + 12));
    StoreBE32(base + static_cast<uint32_t>(ios3 + 8), state);
    if ((exc & state) != 0u) {
      ctx.r3.u64 = ios3;
      sub_823E5720(ctx, base);
    }
  }

  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
  sub_82437DC8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82453788 (crackdown2_recomp.181.cpp:5977, 86L, 15c/13u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82453788) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82453788(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;

  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(self + 4));
  uint32_t cur = LoadBE32(base + head);
  StoreBE32(base + head, head);
  const uint32_t head2 = LoadBE32(base + static_cast<uint32_t>(self + 4));
  StoreBE32(base + static_cast<uint32_t>(head2 + 4), head2);
  uint32_t cur_head = LoadBE32(base + static_cast<uint32_t>(self + 4));
  StoreBE32(base + static_cast<uint32_t>(self + 8), 0u);

  while (cur != cur_head) {
    const uint32_t next = LoadBE32(base + cur);
    StoreBE32(base + static_cast<uint32_t>(cur + 8), 0x82155680u);
    if (LoadBE32(base + static_cast<uint32_t>(cur + 20)) != 0u) {
      const uint32_t p16 = LoadBE32(base + static_cast<uint32_t>(cur + 16));
      const uint32_t p12 = LoadBE32(base + static_cast<uint32_t>(cur + 12));
      StoreBE32(base + static_cast<uint32_t>(p16 + 4), p12);
      const uint32_t p12b = LoadBE32(base + static_cast<uint32_t>(cur + 12));
      const uint32_t p16b = LoadBE32(base + static_cast<uint32_t>(cur + 16));
      StoreBE32(base + static_cast<uint32_t>(p12b + 8), p16b);
    }
    StoreBE32(base + static_cast<uint32_t>(cur + 8), 0x820F9A84u);
    ctx.r3.u64 = cur;
    sub_8264DCF8(ctx, base);
    cur = next;
    cur_head = LoadBE32(base + static_cast<uint32_t>(self + 4));
  }
}

// sub_8245A390 (crackdown2_recomp.237.cpp:6116, 129L, 15c/13u, dir, r14+,lr,i64)
REX_HOOK_RAW(sub_8245A390) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8245A390(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32;

  uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 936));
  if (count == 0u) {
    return;
  }

  const uint32_t mgr = LoadBE32(base + 0x83800D80u);
  uint32_t i = 0u;
  uint32_t off4 = 0u;
  uint32_t off16 = 0u;
  do {
    if (count != 0u && i <= count) {
      const uint32_t arr_ptrs = LoadBE32(base + static_cast<uint32_t>(self + 928));
      if (LoadBE32(base + static_cast<uint32_t>(arr_ptrs + off4)) == 0u) {
        const uint32_t arr_keys = LoadBE32(base + static_cast<uint32_t>(self + 924));
        const uint32_t key_addr = static_cast<uint32_t>(arr_keys + off16);
        ctx.r3.u64 = mgr;
        ctx.r4.u64 = LoadBE64(base + key_addr);
        ctx.r5.u64 = LoadBE64(base + static_cast<uint32_t>(key_addr + 8));
        sub_82671040(ctx, base);
        StoreBE32(base + static_cast<uint32_t>(arr_ptrs + off4), ctx.r3.u32);
      }
    }

    const uint32_t arr_ptrs2 = LoadBE32(base + static_cast<uint32_t>(self + 928));
    const uint32_t entry = LoadBE32(base + static_cast<uint32_t>(arr_ptrs2 + off4));
    if (entry != 0u) {
      int32_t ref = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(entry + 176)));
      if ((flag & 0xFFu) != 0u) {
        StoreBE8(base + static_cast<uint32_t>(entry + 172), 1u);
        ref = static_cast<int32_t>(static_cast<uint32_t>(ref) + 1u);
      } else {
        ref = static_cast<int32_t>(static_cast<uint32_t>(ref) - 1u);
        if (ref <= 0) {
          ref = 0;
          StoreBE8(base + static_cast<uint32_t>(entry + 172), 0u);
        }
      }
      StoreBE32(base + static_cast<uint32_t>(entry + 176), static_cast<uint32_t>(ref));
      const uint32_t flags_arr = LoadBE32(base + static_cast<uint32_t>(self + 932));
      StoreBE8(base + static_cast<uint32_t>(flags_arr + i), static_cast<uint8_t>(flag));
    }

    count = LoadBE32(base + static_cast<uint32_t>(self + 936));
    ++i;
    off16 = static_cast<uint32_t>(off16 + 16u);
    off4 = static_cast<uint32_t>(off4 + 4u);
  } while (i < count);
}

// sub_82471410 (crackdown2_recomp.166.cpp:5709, 64L, 15c/14u, dir, lr)
REX_HOOK_RAW(sub_82471410) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82471410(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t mgr = LoadBE32(base + 0x83800A70u);
  if (mgr == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 = 0;
  sub_8252C628(ctx, base);
  if (ctx.r3.u32 != 0u) {
    return;
  }

  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(mgr + 128));
  uint32_t cur = LoadBE32(base + head);
  while (cur != head) {
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(cur + 8));
    if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(item + 1972))) == 3) {
      ctx.r3.u64 = item;
      return;
    }
    cur = LoadBE32(base + cur);
  }
  ctx.r3.s64 = 0;
}

// sub_82486A50 (crackdown2_recomp.154.cpp:6210, 47L, 15c/2u, pure_leaf, )
REX_HOOK_RAW(sub_82486A50) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82486A50(ctx, base);
    return;
  }
  const uint32_t base_ptr = LoadBE32(base + 0x838009B8u);
  if (base_ptr == 0u) {
    return;
  }
  const uint32_t count = LoadBE8(base + static_cast<uint32_t>(base_ptr + 192));
  const uint32_t end_ptr = static_cast<uint32_t>(base_ptr + static_cast<uint32_t>(count * 12u));
  const uint32_t key = ctx.r3.u32;

  for (uint32_t cur = base_ptr; cur != end_ptr; cur = static_cast<uint32_t>(cur + 12u)) {
    if (LoadBE32(base + cur) == key) {
      StoreBE32(base + static_cast<uint32_t>(cur + 8), 2u);
      return;
    }
  }
}

// sub_82604E70 (crackdown2_recomp.211.cpp:9740, 7L, 15c/5u, pure_leaf, tiny)
REX_HOOK_RAW(sub_82604E70) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82604E70(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 76));
}

// sub_82654A60 (crackdown2_recomp.21.cpp:10628, 116L, 15c/15u, dir+ind, r14+,lr,bctrl,hc:6)
REX_HOOK_RAW(sub_82654A60) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82654A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;

  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
  ctx.r5.u64 = LoadBE32(base + 0x8308C548u);
  sub_82F032D8(ctx, base);

  uint32_t it = LoadBE32(base + static_cast<uint32_t>(frame.sp + 88));
  while (LoadBE32(base + it) != 0u) {
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
    sub_82F03018(ctx, base);
    sub_82B2B700(ctx, base);

    if (ctx.r3.u32 == 0u) {
      ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
      sub_82F03018(ctx, base);
      ctx.r4.u64 = ctx.r3.u64;
      ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 96);
      sub_823D0010(ctx, base);

      ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 96);
      sub_82F051F0(ctx, base);
      const uint32_t obj = ctx.r3.u32;
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 80), obj);

      if (obj != 0u) {
        const uint32_t vtbl = LoadBE32(base + obj);
        ctx.r3.u64 = obj;
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 28));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
        if ((ctx.r3.u32 & 0xFFu) != 0u) {
          ctx.r3.u64 = static_cast<uint32_t>(self + 36);
          ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80);
          sub_82904988(ctx, base);
        }
      }
    }

    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88);
    sub_82F02FD8(ctx, base);
    it = LoadBE32(base + static_cast<uint32_t>(frame.sp + 88));
  }
}

// sub_8267D908 (crackdown2_recomp.45.cpp:11330, 78L, 15c/15u, pure_leaf, )
REX_HOOK_RAW(sub_8267D908) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8267D908(ctx, base);
    return;
  }
  const uint32_t iter_ptr = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + iter_ptr);
  if (LoadBE8(base + static_cast<uint32_t>(node + 45)) != 0u) {
    return;
  }

  uint32_t right = LoadBE32(base + static_cast<uint32_t>(node + 8));
  if (LoadBE8(base + static_cast<uint32_t>(right + 45)) == 0u) {
    uint32_t left = LoadBE32(base + right);
    while (LoadBE8(base + static_cast<uint32_t>(left + 45)) == 0u) {
      right = left;
      left = LoadBE32(base + left);
    }
    StoreBE32(base + iter_ptr, right);
    return;
  }

  uint32_t parent = LoadBE32(base + static_cast<uint32_t>(node + 4));
  while (LoadBE8(base + static_cast<uint32_t>(parent + 45)) == 0u) {
    if (LoadBE32(base + iter_ptr) != LoadBE32(base + static_cast<uint32_t>(parent + 8))) {
      break;
    }
    StoreBE32(base + iter_ptr, parent);
    parent = LoadBE32(base + static_cast<uint32_t>(parent + 4));
  }
  StoreBE32(base + iter_ptr, parent);
}

// sub_827054C0 (crackdown2_recomp.116.cpp:10713, 78L, 15c/1u, dir, r14+,lr,fp)
REX_HOOK_RAW(sub_827054C0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_827054C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg5 = ctx.r5.u32;

  ctx.r3.u64 = self;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 80);
  ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 88);
  sub_827052E8(ctx, base);

  ctx.r3.u64 = self;
  ctx.r4.u64 = arg5;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 92);
  ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 84);
  sub_827052E8(ctx, base);

  const double a_min = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 80)));
  const double b_max = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 84)));
  if (a_min > b_max) {
    ctx.r3.s64 = 0;
    return;
  }
  const double a_max = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 88)));
  const double b_min = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 92)));
  ctx.r3.s64 = (b_min > a_max) ? 0 : 1;
}

// sub_82729410 (crackdown2_recomp.97.cpp:12068, 86L, 15c/15u, dir, lr,hc:2)
REX_HOOK_RAW(sub_82729410) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82729410(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kFlagAddr = 0x83A3F6A4u;
  constexpr uint32_t kPtrAddr = 0x83A3F6A0u;

  const uint32_t flags = LoadBE32(base + kFlagAddr);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + kPtrAddr);
    return;
  }

  StoreBE32(base + kFlagAddr, flags | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 == 0u) {
    StoreBE32(base + kPtrAddr, 0u);
    ctx.r3.s64 = 0;
    return;
  }

  ctx.r4.s64 = 2;
  ctx.r5.u64 = 0x820E99A4u;
  ctx.r6.s64 = 3632;
  sub_8264A890(ctx, base);
  StoreBE32(base + kPtrAddr, ctx.r3.u32);
}

// sub_82763548 (crackdown2_recomp.1.cpp:13390, 91L, 15c/13u, pure_leaf, )
REX_HOOK_RAW(sub_82763548) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82763548(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;

  if (LoadBE32(base + static_cast<uint32_t>(list + 12)) == node) {
    StoreBE32(base + static_cast<uint32_t>(list + 12), LoadBE32(base + node));
  }
  if (LoadBE32(base + static_cast<uint32_t>(list + 8)) == node) {
    StoreBE32(base + static_cast<uint32_t>(list + 8), LoadBE32(base + static_cast<uint32_t>(node + 4)));
  }

  const uint32_t next = LoadBE32(base + node);
  if (next != 0u) {
    StoreBE32(base + static_cast<uint32_t>(next + 4), LoadBE32(base + static_cast<uint32_t>(node + 4)));
  }
  const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(node + 4));
  if (prev != 0u) {
    StoreBE32(base + prev, LoadBE32(base + node));
  }

  StoreBE32(base + static_cast<uint32_t>(node + 4), 0u);
  StoreBE32(base + node, 0u);

  const uint32_t pool = LoadBE32(base + static_cast<uint32_t>(list + 4));
  StoreBE32(base + static_cast<uint32_t>(list + 16),
            static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(list + 16)) - 1u));

  const uint32_t free_arr = LoadBE32(base + static_cast<uint32_t>(pool + 20));
  const uint32_t put_idx = LoadBE32(base + static_cast<uint32_t>(pool + 16));
  StoreBE32(base + static_cast<uint32_t>(free_arr + static_cast<uint32_t>(put_idx << 2)), node);

  const uint32_t put_idx2 = LoadBE32(base + static_cast<uint32_t>(pool + 16));
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(pool + 4));
  const uint32_t used = LoadBE32(base + static_cast<uint32_t>(pool + 8));
  StoreBE32(base + static_cast<uint32_t>(pool + 8), static_cast<uint32_t>(used - 1u));

  const uint32_t next_put = static_cast<uint32_t>(put_idx2 + 1u);
  StoreBE32(base + static_cast<uint32_t>(pool + 16), next_put);
  if (next_put >= cap) {
    StoreBE32(base + static_cast<uint32_t>(pool + 16), 0u);
  }
}

// sub_828076F8 (crackdown2_recomp.250.cpp:14483, 96L, 15c/3u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_828076F8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_828076F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t state = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 16)));

  if (state == 4) {
    StoreBE32(base + static_cast<uint32_t>(self + 16), 0u);
    StoreBE32(base + static_cast<uint32_t>(self + 12), 0u);
  } else if (state == 1) {
    uint32_t val = 0u;
    if (LoadBE8(base + 0x83800FB9u) != 0u) {
      val = LoadBE32(base + 0x8377ADD0u);
    } else {
      sub_82954E48(ctx, base);
      val = ctx.r3.u32;
    }
    StoreBE32(base + static_cast<uint32_t>(self + 12), val);
    StoreBE32(base + static_cast<uint32_t>(self + 16), 2u);
  } else if (state == 2) {
    StoreBE32(base + static_cast<uint32_t>(self + 16), 3u);
    StoreBE32(base + static_cast<uint32_t>(self + 12), 0u);
  }

  StoreBE32(base + static_cast<uint32_t>(self + 4), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 8), 0u);
}

// sub_8280DCC0 (crackdown2_recomp.153.cpp:14327, 74L, 15c/15u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_8280DCC0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8280DCC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t vec = static_cast<uint32_t>(self + 32);

  StoreBE32(base + self, 0x82155B28u);
  StoreBE32(base + static_cast<uint32_t>(self + 24), 0x82155B70u);

  const uint32_t data = LoadBE32(base + static_cast<uint32_t>(self + 36));
  if (data != 0u) {
    ctx.r3.u64 = data;
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(vec + 8));
    sub_82735B48(ctx, base);

    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(vec + 4));
    sub_8264DCF8(ctx, base);
  }

  StoreBE32(base + static_cast<uint32_t>(vec + 4), 0u);
  StoreBE32(base + static_cast<uint32_t>(vec + 8), 0u);
  StoreBE32(base + static_cast<uint32_t>(vec + 12), 0u);

  ctx.r3.u64 = self;
  sub_82F04768(ctx, base);
}

// sub_8281AE88 (crackdown2_recomp.237.cpp:15129, 115L, 15c/12u, dir, r14+,lr,imp:2)
REX_HOOK_RAW(sub_8281AE88) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8281AE88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  constexpr uint32_t kCritSec = 0x8392B974u;

  ctx.r3.u64 = kCritSec;
  __imp__RtlTryEnterCriticalSection(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.s64 = 255;
    ctx.r4.u64 = arg3;
    ctx.r5.u64 = arg4;
    ctx.r6.s64 = 0;
    ctx.r7.u64 = arg5;
    ctx.r8.u64 = arg6;
    ctx.r9.s64 = 1;
    sub_82818C70(ctx, base);
    return;
  }

  sub_82818D18(ctx, base);
  uint32_t entry = 0x8392A860u;
  for (uint32_t i = 0u; i < 16u; ++i, entry = static_cast<uint32_t>(entry + 256u)) {
    if (LoadBE32(base + static_cast<uint32_t>(entry - 4)) != 0u &&
        LoadBE8(base + entry) != 0u &&
        LoadBE8(base + static_cast<uint32_t>(entry + 1)) == 2u) {
      ctx.r3.u64 = LoadBE8(base + static_cast<uint32_t>(entry + 2));
      ctx.r4.u64 = arg3;
      ctx.r5.u64 = arg4;
      ctx.r6.u64 = arg5;
      ctx.r7.u64 = arg6;
      sub_828237C0(ctx, base);
    }
  }

  ctx.r3.u64 = kCritSec;
  __imp__RtlLeaveCriticalSection(ctx, base);
}

// ===== Wave 20 Part 4 (45 hooks) =====

// sub_82840710 (crackdown2_recomp.82.cpp:15301, 130L, 15c/13u)
REX_HOOK_RAW(sub_82840710) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82840710(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  if (LoadBE32(base + static_cast<uint32_t>(self + 20u)) == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t sentinel = LoadBE32(base + node);
  while (node != sentinel) {
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(item + 8u));
    bool valid = true;
    if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 564u))) == 3) {
      const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(obj + 60u));
      if (static_cast<int32_t>(idx) == 255) {
        valid = false;
      } else {
        const uint32_t off = static_cast<uint32_t>(idx + 151u) << 2;
        valid = LoadBE32(base + static_cast<uint32_t>(obj + off)) != 0u;
      }
    }
    if (valid) {
      const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(obj + 588u));
      if (sub != 0u) {
        const uint32_t iface = LoadBE32(base + static_cast<uint32_t>(sub + 8u));
        const uint32_t vtbl = LoadBE32(base + iface);
        const uint32_t fn = LoadBE32(base + static_cast<uint32_t>(vtbl + 56u));
        ctx.r3.u64 = iface;
        ctx.ctr.u64 = fn;
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
        if (ctx.r3.u32 == target) {
          const uint32_t matched_item = LoadBE32(base + static_cast<uint32_t>(node + 4u));
          ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(matched_item + 8u));
          return;
        }
      }
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  ctx.r3.u64 = 0;
}

// sub_8284A638 (crackdown2_recomp.246.cpp:15544, 54L, 15c/12u)
REX_HOOK_RAW(sub_8284A638) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8284A638(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = (ctx.r4.u32 & 0xFFu) != 0u ? 1u : 0u;
  uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 96u));
  uint32_t it = static_cast<uint32_t>(self + 112u);
  StoreBE32(base + static_cast<uint32_t>(self + 128u), flag);
  if (it == end) {
    return;
  }
  do {
    const uint8_t val = LoadBE32(base + static_cast<uint32_t>(self + 128u)) != 0u ? 1u : 0u;
    const uint32_t elem = LoadBE32(base + it);
    StoreBE8(base + static_cast<uint32_t>(elem + 100u), val);
    end = LoadBE32(base + static_cast<uint32_t>(self + 96u));
    it = static_cast<uint32_t>(it + 4u);
  } while (it != end);
}

// sub_82869860 (crackdown2_recomp.248.cpp:15754, 92L, 15c/13u)
REX_HOOK_RAW(sub_82869860) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82869860(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t sp = frame.sp;
  ctx.r7.u64 = ctx.r3.u64;
  sub_8281B400(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    return;
  }
  const uint32_t v7 = ctx.r7.u32;
  const uint32_t v4 = ctx.r4.u32;
  const uint32_t lo = ((v7 << 11) & 0xFFFFF800u) | 1970u;
  const uint32_t hi = ((v4 & 1u) << 11) | ((v7 >> 21) & 0x7FFu);
  const uint32_t hdr = static_cast<uint32_t>(sp + 80u);
  const uint32_t payload = static_cast<uint32_t>(sp + 96u);
  StoreBE32(base + static_cast<uint32_t>(sp + 80u), payload);
  StoreBE32(base + static_cast<uint32_t>(sp + 84u), 44u);
  StoreBE32(base + static_cast<uint32_t>(sp + 88u), 0xFFFFFFFFu);
  StoreBE32(base + static_cast<uint32_t>(sp + 92u), 256u);
  StoreBE32(base + static_cast<uint32_t>(sp + 96u), lo);
  StoreBE32(base + static_cast<uint32_t>(sp + 100u), hi);
  StoreBE32(base + static_cast<uint32_t>(sp + 104u), 0u);
  ctx.r3.u64 = hdr;
  ctx.r4.u64 = 44u;
  ctx.r5.u64 = lo;
  ctx.r6.s64 = -1;
  ctx.r7.u64 = 256u;
  ctx.r8.u64 = payload;
  sub_82817F80(ctx, base);
  sub_8282E060(ctx, base);
  const uint32_t bit_len = LoadBE32(base + static_cast<uint32_t>(sp + 84u));
  const uint32_t buf = LoadBE32(base + static_cast<uint32_t>(sp + 80u));
  ctx.r7.u64 = ctx.r3.u64;
  ctx.r4.u64 = buf;
  ctx.r5.u64 = (bit_len >> 3) & 0x1FFFFFFFu;
  ctx.r10.u64 = bit_len;
  sub_8281B4B8(ctx, base);
  ctx.r6.u64 = 61u;
  ctx.r8.u64 = 2051u;
  sub_8281AC40(ctx, base);
}

// sub_82887E20 (crackdown2_recomp.234.cpp:14618, 71L, 15c/13u)
REX_HOOK_RAW(sub_82887E20) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82887E20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t off = ctx.r3.u32 << 4;
  const uint32_t target = ctx.r4.u32;
  uint32_t it = LoadBE32(base + static_cast<uint32_t>(0x83A023CCu + off));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(0x83A023D0u + off));
  while (it != end) {
    const uint32_t elem = LoadBE32(base + it);
    ctx.r3.u64 = elem;
    ctx.r4.u64 = target;
    sub_821FBDD8(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      ctx.r3.u64 = elem;
      return;
    }
    it = static_cast<uint32_t>(it + 4u);
  }
  ctx.r3.u64 = 0;
}

// sub_82891080 (crackdown2_recomp.116.cpp:14886, 74L, 15c/4u)
REX_HOOK_RAW(sub_82891080) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82891080(ctx, base);
    return;
  }
  const int32_t filter = static_cast<int32_t>(LoadBE32(base + 0x830927C4u));
  const int32_t idx = ctx.r3.s32;
  if (filter != 3 && idx == 14) {
    uint32_t it = LoadBE32(base + 0x83A024ACu);
    const uint32_t end = LoadBE32(base + 0x83A024B0u);
    const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - it), 2));
    uint32_t matches = 0u;
    if (count != 0) {
      uint32_t rem = static_cast<uint32_t>(count);
      do {
        const uint32_t obj = LoadBE32(base + it);
        if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 632u))) == filter) {
          ++matches;
        }
        it = static_cast<uint32_t>(it + 4u);
      } while (--rem != 0u);
    }
    ctx.r3.u64 = matches;
    return;
  }
  const uint32_t entry = static_cast<uint32_t>(0x83A023C8u + (static_cast<uint32_t>(idx) << 4));
  const uint32_t begin = LoadBE32(base + static_cast<uint32_t>(entry + 4u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(entry + 8u));
  ctx.r3.s64 = static_cast<int64_t>(static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - begin), 2)));
}

// sub_828951A8 (crackdown2_recomp.101.cpp:15658, 86L, 15c/11u)
REX_HOOK_RAW(sub_828951A8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_828951A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t arg = ctx.r3.u32;
  uint32_t cur = ctx.r4.u32 & 0xFFu;
  for (int i = 0; i < 7; ++i) {
    const uint32_t entry = LoadBE32(base + static_cast<uint32_t>(0x837C30C0u + (cur << 2)));
    ctx.r3.u64 = static_cast<uint32_t>(entry + 276u);
    ctx.r4.u64 = arg;
    sub_822C5020(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      break;
    }
    cur = ((cur + 1u) & 0xFFu) % 7u;
  }
}

// sub_82910498 (crackdown2_recomp.153.cpp:17061, 70L, 15c/3u)
REX_HOOK_RAW(sub_82910498) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82910498(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t sp = frame.sp;
  const uint32_t str = static_cast<uint32_t>(ctx.r3.u32 + 54u);
  const uint32_t obj = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t tmp = static_cast<uint32_t>(sp + 80u);
  ctx.r3.u64 = tmp;
  ctx.r4.u64 = str;
  sub_82438348(ctx, base);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = arg5;
  ctx.r5.u64 = tmp;
  sub_823E1090(ctx, base);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(sp + 104u));
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(sp + 84u));
  ctx.r3.u64 = str;
  ctx.r4.u64 = 512u;
  ctx.r5.u64 = (cap >= 8u) ? ptr : static_cast<uint32_t>(sp + 84u);
  sub_821D2F20(ctx, base);
  if (LoadBE32(base + static_cast<uint32_t>(sp + 104u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(sp + 84u));
    sub_8264DCF8(ctx, base);
  }
}

// sub_82917DF8 (crackdown2_recomp.38.cpp:17216, 80L, 15c/12u)
REX_HOOK_RAW(sub_82917DF8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82917DF8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t hdr = LoadBE32(base + self);
  uint32_t kind = hdr & 0xFu;
  if (kind == 3u) {
    const uint32_t sub = (LoadBE32(base + static_cast<uint32_t>(self + 48u)) >> 9) & 0x3u;
    if (sub == 3u) {
      kind = 18u;
    } else if (sub == 2u) {
      kind = 17u;
    } else if (sub == 0u) {
      kind = 20u;
    } else if ((LoadBE32(base + static_cast<uint32_t>(self + 32u)) & 0x400u) != 0u) {
      kind = 19u;
    }
  } else if (kind == 4u && (hdr & 0x40000000u) != 0u) {
    const uint32_t child = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    if ((LoadBE32(base + static_cast<uint32_t>(child + 48u)) & 0x600u) == 1024u) {
      kind = 16u;
    }
  }
  ctx.r3.u64 = kind;
}

// sub_8293A948 (crackdown2_recomp.219.cpp:17112, 65L, 15c/9u)
REX_HOOK_RAW(sub_8293A948) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8293A948(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self);
  const uint32_t rem = static_cast<uint32_t>(static_cast<uint32_t>(cur - self) - 12u);
  const uint32_t slot = static_cast<uint32_t>(self + 12u);
  if (rem != 0u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    ctx.r4.u64 = slot;
    ctx.r5.u64 = rem;
    sub_82938EE8(ctx, base);
    StoreBE32(base + self, slot);
    StoreBE32(base + static_cast<uint32_t>(self + 4u), LoadBE32(base + static_cast<uint32_t>(self + 4u)) + 1u);
    ctx.r3.u64 = self;
    sub_8293A8B0(ctx, base);
  }
  ctx.r3.u64 = slot;
}

// sub_8293B4D0 (crackdown2_recomp.153.cpp:17497, 51L, 15c/13u)
REX_HOOK_RAW(sub_8293B4D0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8293B4D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  sub_829384D8(ctx, base);
  if (ctx.r3.s32 == -1) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg;
    ctx.r5.u64 = 0x8201FE0Cu;
    sub_8293B300(ctx, base);
  }
}

// sub_8293B6D0 (crackdown2_recomp.8.cpp:17586, 61L, 15c/14u)
REX_HOOK_RAW(sub_8293B6D0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8293B6D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint64_t saved_f1_bits = ctx.f1.u64;
  sub_829384D8(ctx, base);
  if (ctx.r3.s32 > 0) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg;
    sub_8293B650(ctx, base);
  } else {
    ctx.f1.u64 = saved_f1_bits;
  }
}

// sub_82946980 (crackdown2_recomp.141.cpp:18744, 100L, 15c/6u)
REX_HOOK_RAW(sub_82946980) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82946980(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  StoreBE8(base + static_cast<uint32_t>(node + 5u), static_cast<uint8_t>(LoadBE8(base + static_cast<uint32_t>(node + 5u)) | 1u));
  uint32_t k = static_cast<uint32_t>(LoadBE8(base + static_cast<uint32_t>(node + 4u))) - 5u;
  while (k <= 4u) {
    uint32_t link_off = 0u;
    switch (k) {
      case 0u:
        link_off = 24u;
        break;
      case 1u:
        link_off = 8u;
        break;
      case 2u: {
        node = LoadBE32(base + static_cast<uint32_t>(node + 8u));
        const uint8_t marked = LoadBE8(base + static_cast<uint32_t>(node + 5u));
        if ((marked & 0x11u) != 0u) {
          return;
        }
        StoreBE8(base + static_cast<uint32_t>(node + 5u), static_cast<uint8_t>(marked | 1u));
        k = static_cast<uint32_t>(LoadBE8(base + static_cast<uint32_t>(node + 4u))) - 5u;
        continue;
      }
      case 3u:
        link_off = 76u;
        break;
      default:
        link_off = 64u;
        break;
    }
    const uint32_t head = LoadBE32(base + list);
    StoreBE32(base + static_cast<uint32_t>(node + link_off), head);
    StoreBE32(base + list, node);
    return;
  }
}

// sub_82947F00 (crackdown2_recomp.218.cpp:15962, 95L, 15c/7u)
REX_HOOK_RAW(sub_82947F00) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82947F00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a = ctx.r4.u32;
  const uint32_t b = ctx.r5.u32;
  const uint32_t c = ctx.r6.u32;
  uint32_t top = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + top, LoadBE32(base + a));
  StoreBE32(base + static_cast<uint32_t>(top + 4u), LoadBE32(base + static_cast<uint32_t>(a + 4u)));
  top = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + static_cast<uint32_t>(top + 8u), LoadBE32(base + b));
  StoreBE32(base + static_cast<uint32_t>(top + 12u), LoadBE32(base + static_cast<uint32_t>(b + 4u)));
  top = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + static_cast<uint32_t>(top + 16u), LoadBE32(base + c));
  StoreBE32(base + static_cast<uint32_t>(top + 20u), LoadBE32(base + static_cast<uint32_t>(c + 4u)));
  const uint32_t limit = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  top = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if (static_cast<int32_t>(limit - top) <= 24) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 3u;
    sub_82945AA8(ctx, base);
  }
  const uint32_t new_top = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 8u)) + 24u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), new_top);
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(new_top - 24u);
  ctx.r5.u64 = 1u;
  sub_829462D8(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 8u)) - 8u));
}

// sub_8294A3B8 (crackdown2_recomp.178.cpp:16811, 110L, 15c/3u)
REX_HOOK_RAW(sub_8294A3B8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8294A3B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t sp = frame.sp;
  const uint32_t src = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  const uint32_t end_slot = static_cast<uint32_t>(sp + 80u);
  ctx.r3.u64 = src;
  ctx.r4.u64 = end_slot;
  sub_82F21F58(ctx, base);
  const float val = static_cast<float>(ctx.f1.f64);
  uint32_t endptr = LoadBE32(base + end_slot);
  if (endptr == src) {
    ctx.r3.u64 = 0;
    return;
  }
  uint8_t ch = LoadBE8(base + endptr);
  sub_82F1EBF8(ctx, base);
  while ((LoadBE16(base + static_cast<uint32_t>(ctx.r3.u32 + (static_cast<uint32_t>(ch) << 1))) & 0x8u) != 0u) {
    endptr = static_cast<uint32_t>(LoadBE32(base + end_slot) + 1u);
    ch = LoadBE8(base + endptr);
    StoreBE32(base + end_slot, endptr);
    sub_82F1EBF8(ctx, base);
  }
  if (static_cast<int8_t>(ch) != 0) {
    ctx.r3.u64 = 0;
    return;
  }
  StoreBEF32(base + out, val);
  ctx.r3.u64 = 1u;
}

// sub_8294D3F0 (crackdown2_recomp.199.cpp:17974, 53L, 15c/12u)
REX_HOOK_RAW(sub_8294D3F0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8294D3F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  if (ctx.r4.s32 > ctx.r5.s32) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 32u));
    ctx.r4.u64 = 0x8202152Cu;
    ctx.r5.u64 = arg6;
    ctx.r6.u64 = arg5;
    sub_8294A710(ctx, base);
    ctx.r4.u64 = ctx.r3.u64;
    ctx.r3.u64 = self;
    sub_8294D320(ctx, base);
  }
}

// sub_829520C0 (crackdown2_recomp.6.cpp:17430, 81L, 15c/3u)
REX_HOOK_RAW(sub_829520C0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829520C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t z = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t n = LoadBE32(base + z);
  StoreBE32(base + z, static_cast<uint32_t>(n - 1u));
  uint64_t ch = 0u;
  if (n != 0u) {
    z = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    const uint32_t p = LoadBE32(base + static_cast<uint32_t>(z + 4u));
    ch = LoadBE8(base + p);
    StoreBE32(base + static_cast<uint32_t>(z + 4u), static_cast<uint32_t>(p + 1u));
  } else {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    sub_8294C0D0(ctx, base);
    ch = ctx.r3.u64;
  }
  if (static_cast<int32_t>(ch) == -1) {
    ctx.r3.u64 = LoadBE32(base + self);
    ctx.r4.u64 = 0x82021804u;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    sub_82945190(ctx, base);
  }
  ctx.r3.u64 = ch;
}

// sub_82955A60 (crackdown2_recomp.129.cpp:18583, 55L, 15c/14u)
REX_HOOK_RAW(sub_82955A60) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82955A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 432);
  const uint32_t buf = static_cast<uint32_t>(frame.sp + 80u);
  const uint32_t out = ctx.r4.u32;
  ctx.r4.u64 = buf;
  ctx.r5.u64 = 328u;
  sub_82959D18(ctx, base);
  if (ctx.r3.s32 < 0) {
    sub_829589D8(ctx, base);
    ctx.r3.u64 = 0;
  } else {
    ctx.r3.u64 = buf;
    ctx.r4.u64 = out;
    sub_82959EB0(ctx, base);
    ctx.r3.u64 = 1u;
  }
}

// sub_8296A058 (crackdown2_recomp.214.cpp:18364, 67L, 15c/15u)
REX_HOOK_RAW(sub_8296A058) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_8296A058(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t buf = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  if (size == 0u) {
    ctx.r3.u64 = 0x80070057u;
    return;
  }
  const uint32_t max_chars = static_cast<uint32_t>(size - 1u);
  ctx.r3.u64 = buf;
  ctx.r4.u64 = max_chars;
  sub_82F22A80(ctx, base);
  const int32_t ret = ctx.r3.s32;
  uint32_t hr = 0u;
  if (ret < 0 || static_cast<uint32_t>(ret) > max_chars) {
    hr = 0x8007007Au;
    StoreBE8(base + static_cast<uint32_t>(buf + max_chars), 0u);
  } else if (static_cast<uint32_t>(ret) == max_chars) {
    StoreBE8(base + static_cast<uint32_t>(buf + max_chars), 0u);
  }
  ctx.r3.u64 = hr;
}

// sub_829A7E58 (crackdown2_recomp.224.cpp:18904, 58L, 15c/11u)
REX_HOOK_RAW(sub_829A7E58) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_829A7E58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint8_t b = LoadBE8(base + static_cast<uint32_t>(self + 1548u));
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(self + 1372u));
  const bool need_call = (b & 0x20u) != 0u ? ((flags & 0x300u) != 768u) : ((flags & 0x800u) == 0u);
  if (need_call) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 1536u));
    sub_82A2B8E8(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 1536u), ctx.r3.u32);
  }
}

// sub_82A7BFA8 (crackdown2_recomp.24.cpp:20372, 110L, 15c/9u)
REX_HOOK_RAW(sub_82A7BFA8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A7BFA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_82A776B8(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t v = (LoadBE32(base + static_cast<uint32_t>(self + 8u)) >> 7) & 0x7Fu;
    if (v < 83u || v > 95u) {
      ctx.r3.u64 = 1u;
      return;
    }
  }
  const uint32_t v = (LoadBE32(base + static_cast<uint32_t>(self + 8u)) >> 7) & 0x7Fu;
  const bool match =
      v == 103u || v == 104u || (v >= 108u && v <= 111u) ||
      v == 118u || v == 119u || v == 121u || v == 122u || v == 126u;
  ctx.r3.u64 = match ? 1u : 0u;
}

// sub_82A7C150 (crackdown2_recomp.35.cpp:20036, 49L, 15c/7u)
REX_HOOK_RAW(sub_82A7C150) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82A7C150(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  const uint32_t blk = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t next_idx = static_cast<uint32_t>(idx + 1u);
  const uint32_t off = static_cast<uint32_t>(idx + 4u) << 2;
  StoreBE32(base + static_cast<uint32_t>(self + 8u), next_idx);
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(blk + 8u));
  ctx.r3.u64 = static_cast<uint32_t>(off + blk);
  if (next_idx == count) {
    const uint32_t next_blk = LoadBE32(base + static_cast<uint32_t>((blk & ~1u) + 4u));
    StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
    StoreBE32(base + static_cast<uint32_t>(self + 4u), (next_blk & 1u) != 0u ? 0u : next_blk);
  }
}

// sub_82AA5980 (crackdown2_recomp.32.cpp:22703, 31L, 15c/1u)
REX_HOOK_RAW(sub_82AA5980) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AA5980(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82AA5930(ctx, base);
  ctx.r3.u64 = ((ctx.r3.u32 & 0x3u) == 3u) ? 1u : 0u;
}

// sub_82AA85F0 (crackdown2_recomp.44.cpp:20369, 118L, 15c/10u)
REX_HOOK_RAW(sub_82AA85F0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AA85F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  const uint32_t arg7 = ctx.r7.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(arg5 + 28u));
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 1u;
  ctx.r7.u64 = 2u;
  ctx.r8.u64 = 4u;
  sub_82B334D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  uint32_t h1 = arg6;
  if (LoadBE32(base + static_cast<uint32_t>(arg6 + 16u)) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg6;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(arg6 + 12u));
    sub_82A7B8F0(ctx, base);
    h1 = ctx.r3.u32;
  }
  ctx.r3.u64 = node;
  ctx.r4.u64 = h1;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(node + 44u), ctx.r3.u32);
  uint32_t h2 = arg7;
  if (LoadBE32(base + static_cast<uint32_t>(arg7 + 16u)) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg7;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(arg7 + 12u));
    sub_82A7B8F0(ctx, base);
    h2 = ctx.r3.u32;
  }
  ctx.r3.u64 = node;
  ctx.r4.u64 = h2;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(node + 48u), ctx.r3.u32);
  const uint32_t p = LoadBE32(base + static_cast<uint32_t>(node + 44u));
  const uint32_t v = LoadBE32(base + p);
  uint32_t flags = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  flags = (flags & ~0x1C000u) | (((v >> 25) & 0x7u) << 14);
  StoreBE32(base + static_cast<uint32_t>(node + 8u), flags);
  ctx.r3.u64 = self;
  ctx.r4.u64 = node;
  ctx.r5.u64 = arg4;
  ctx.r6.u64 = arg5;
  sub_82A777D8(ctx, base);
  ctx.r3.u64 = node;
}

// sub_82AF6638 (crackdown2_recomp.166.cpp:20845, 28L, 15c/4u)
REX_HOOK_RAW(sub_82AF6638) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82AF6638(ctx, base);
    return;
  }
  uint32_t node = ctx.r4.u32;
  while (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u))) == 1) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 12u)) != 0u) {
      ctx.r3.u64 = 0;
      return;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 8u));
  }
  ctx.r4.u64 = node;
  sub_82AF65B8(ctx, base);
  return;
}

// sub_82B6F708 (crackdown2_recomp.107.cpp:22708, 27L, 15c/10u)
REX_HOOK_RAW(sub_82B6F708) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82B6F708(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (idx >= count) {
    return;
  }
  count = static_cast<uint32_t>(count - 1u);
  const uint32_t data = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + static_cast<uint32_t>(self + 4u), count);
  const uint32_t dst = static_cast<uint32_t>(data + (idx << 2));
  ctx.r3.u64 = dst;
  ctx.r4.u64 = static_cast<uint32_t>(dst + 4u);
  ctx.r5.u64 = static_cast<uint32_t>(count - idx) << 2;
  sub_82F1E480(ctx, base);
  return;
}

// sub_82B82A78 (crackdown2_recomp.101.cpp:21951, 54L, 15c/3u)
REX_HOOK_RAW(sub_82B82A78) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82B82A78(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  if ((LoadBE32(base + self) & 0x400000u) == 0u || idx >= 4u) {
    ctx.r3.u64 = 1u;
    return;
  }
  ctx.r3.u64 = (LoadBE32(base + static_cast<uint32_t>(self + 4u)) >> (idx << 1)) & 0x3u;
}

// sub_82BA8D80 (crackdown2_recomp.196.cpp:23450, 13L, 15c/11u)
REX_HOOK_RAW(sub_82BA8D80) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82BA8D80(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u));
  const uint32_t vtbl = LoadBE32(base + obj);
  const uint32_t fn = LoadBE32(base + static_cast<uint32_t>(vtbl + 12u));
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  return;
}

// sub_82C97A20 (crackdown2_recomp.66.cpp:25472, 41L, 15c/5u)
REX_HOOK_RAW(sub_82C97A20) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82C97A20(ctx, base);
    return;
  }
  const float a = LoadBEF32(base + ctx.r3.u32);
  const float b = LoadBEF32(base + ctx.r4.u32);
  ctx.r3.u64 = (a < b) ? 1u : 0u;
}

// sub_82CD6370 (crackdown2_recomp.212.cpp:22909, 77L, 15c/15u)
REX_HOOK_RAW(sub_82CD6370) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82CD6370(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t mode = ctx.r4.u32;
  uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  if (static_cast<int32_t>(mode) == 1) {
    ctx.r3.u64 = ptr;
    ctx.r4.s64 = -1;
    sub_82955CD8(ctx, base);
    ptr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    if (ptr != 0u) {
      ctx.r3.u64 = ptr;
      sub_82954E58(ctx, base);
    }
    StoreBE32(base + static_cast<uint32_t>(self + 12u), 0u);
    ctx.r3.u64 = LoadBE32(base + self);
    return;
  }
  if (ptr != 0u) {
    ctx.r3.u64 = ptr;
    sub_82954E58(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 12u), 0u);
  ctx.r3.u64 = mode;
}

// sub_82D86F78 (crackdown2_recomp.112.cpp:26432, 197L, 15c/10u)
REX_HOOK_RAW(sub_82D86F78) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82D86F78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint32_t req = ctx.r4.u32;
  uint32_t rem = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  uint32_t extra_bits = LoadBE32(base + static_cast<uint32_t>(self + 48u));
  uint32_t bit_count = LoadBE32(base + static_cast<uint32_t>(self + 40u));
  uint32_t buf0 = LoadBE32(base + static_cast<uint32_t>(self + 36u));
  uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 28u));
  const uint32_t avail = static_cast<uint32_t>((rem << 3) + extra_bits + bit_count);
  if (req <= avail) {
    ctx.r3.u64 = 0;
    return;
  }
  uint32_t buf1 = 0u;
  if (LoadBE32(base + static_cast<uint32_t>(self + 84u)) == 0x82580578u) {
    while (bit_count <= 24u && rem != 0u) {
      buf0 = (buf0 << 8) | LoadBE8(base + ptr);
      bit_count = static_cast<uint32_t>(bit_count + 8u);
      ptr = static_cast<uint32_t>(ptr + 1u);
      rem = static_cast<uint32_t>(rem - 1u);
    }
    if (rem != 0u) {
      extra_bits = static_cast<uint32_t>(extra_bits + (rem << 3));
      do {
        buf1 = (buf1 << 8) | LoadBE8(base + ptr);
        ptr = static_cast<uint32_t>(ptr + 1u);
        rem = static_cast<uint32_t>(rem - 1u);
      } while (rem != 0u);
    }
  } else {
    while (bit_count <= 24u && rem != 0u) {
      ctx.r3.u64 = LoadBE8(base + ptr);
      ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(self + 84u));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      buf0 = (buf0 << 8) | (ctx.r3.u32 & 0xFFu);
      bit_count = static_cast<uint32_t>(bit_count + 8u);
      ptr = static_cast<uint32_t>(ptr + 1u);
      rem = static_cast<uint32_t>(rem - 1u);
    }
    if (rem != 0u) {
      extra_bits = static_cast<uint32_t>(extra_bits + (rem << 3));
      do {
        ctx.r3.u64 = LoadBE8(base + ptr);
        ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(self + 84u));
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
        buf1 = (buf1 << 8) | (ctx.r3.u32 & 0xFFu);
        ptr = static_cast<uint32_t>(ptr + 1u);
        rem = static_cast<uint32_t>(rem - 1u);
      } while (rem != 0u);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(self + 36u), buf0);
  StoreBE32(base + static_cast<uint32_t>(self + 40u), bit_count);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), rem);
  StoreBE32(base + static_cast<uint32_t>(self + 28u), ptr);
  StoreBE32(base + static_cast<uint32_t>(self + 48u), extra_bits);
  StoreBE32(base + static_cast<uint32_t>(self + 44u), buf1);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = req;
  sub_82D7D0A0(ctx, base);
}

// sub_82DAC9F0 (crackdown2_recomp.27.cpp:30640, 86L, 15c/3u)
REX_HOOK_RAW(sub_82DAC9F0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DAC9F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t fptr = ctx.r4.u32;
  sub_82DE7B40(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t pool = static_cast<uint32_t>(self + 244u);
    do {
      ctx.r3.u64 = pool;
      ctx.r4.u64 = 392u;
      sub_82DAC868(ctx, base);
      uint32_t item = 0u;
      if (ctx.r3.u32 != 0u) {
        ctx.r4.u64 = self;
        ctx.f1.f64 = static_cast<double>(LoadBEF32(base + fptr));
        sub_82DE76B0(ctx, base);
        item = ctx.r3.u32;
      }
      ctx.r3.u64 = self;
      ctx.r4.u64 = item;
      ctx.r5.u64 = 1u;
      sub_82DE7C00(ctx, base);
      ctx.r3.u64 = self;
      sub_82DE7B40(ctx, base);
    } while ((ctx.r3.u32 & 0xFFu) != 0u);
  }
  StoreBE8(base + static_cast<uint32_t>(self + 5u), static_cast<uint8_t>(LoadBE8(base + static_cast<uint32_t>(self + 5u)) + 1u));
}

// sub_82DB3C88 (crackdown2_recomp.248.cpp:27542, 68L, 15c/13u)
REX_HOOK_RAW(sub_82DB3C88) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DB3C88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE8(base + self, 7u);
  if (src == 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  } else {
    uint32_t obj = LoadBE32(base + static_cast<uint32_t>(src + 128u));
    if (obj == 0u) {
      ctx.r3.u64 = src;
      sub_82DB91B0(ctx, base);
      obj = ctx.r3.u32;
    }
    StoreBE32(base + static_cast<uint32_t>(self + 4u), obj);
    if (obj != 0u) {
      StoreBE32(base + obj, static_cast<uint32_t>(LoadBE32(base + obj) + 1u));
    }
  }
  ctx.r3.u64 = self;
}

// sub_82DB6C60 (crackdown2_recomp.144.cpp:24657, 55L, 15c/14u)
REX_HOOK_RAW(sub_82DB6C60) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DB6C60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  uint32_t count = ctx.r4.u32;
  if (count == 0u) {
    return;
  }
  uint32_t elem = static_cast<uint32_t>(static_cast<uint32_t>(ctx.r3.u32 + (count << 4)) - 16u);
  do {
    ctx.r3.u64 = elem;
    sub_82DB4370(ctx, base);
    elem = static_cast<uint32_t>(elem - 16u);
    count = static_cast<uint32_t>(count - 1u);
  } while (count != 0u);
}

// sub_82DBBA30 (crackdown2_recomp.103.cpp:26762, 66L, 15c/14u)
REX_HOOK_RAW(sub_82DBBA30) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DBBA30(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_size = ctx.r5.u32;
  const uint32_t old_size = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if (new_size < old_size) {
    if (new_size < (cap >> 1)) {
      ctx.r3.u64 = self;
      ctx.r5.u64 = new_size;
      sub_82DBB6C8(ctx, base);
    }
  } else if (new_size >= cap) {
    ctx.r3.u64 = self;
    ctx.r5.u64 = static_cast<uint32_t>(new_size + (new_size >> 2));
    sub_82DBB6C8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), new_size);
}

// sub_82DDE858 (crackdown2_recomp.18.cpp:28783, 89L, 15c/15u)
REX_HOOK_RAW(sub_82DDE858) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DDE858(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  if (size > 4090u) {
    sub_82DDE498(ctx, base);
    return;
  }
  if (size > LoadBE32(base + static_cast<uint32_t>(self + 4u))) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    ctx.r4.u64 = 8184u;
    ctx.r5.u64 = 0u;
    sub_82D983F8(ctx, base);
    const uint32_t blk = ctx.r3.u32;
    if (blk == 0u) {
      return;
    }
    StoreBE32(base + blk, LoadBE32(base + static_cast<uint32_t>(self + 8u)));
    StoreBE32(base + static_cast<uint32_t>(self + 8u), blk);
    StoreBE32(base + self, static_cast<uint32_t>(blk + 4u));
    StoreBE32(base + static_cast<uint32_t>(self + 4u), 8180u);
  }
  const uint32_t ptr = LoadBE32(base + self);
  const uint32_t rem = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  StoreBE32(base + self, static_cast<uint32_t>(ptr + size));
  StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(rem - size));
  ctx.r3.u64 = ptr;
}

// sub_82DE8EB8 (crackdown2_recomp.67.cpp:28795, 18L, 15c/15u)
REX_HOOK_RAW(sub_82DE8EB8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DE8EB8(ctx, base);
    return;
  }
  if (LoadBE16(base + static_cast<uint32_t>(ctx.r3.u32 + 6u)) == 0u) {
    sub_82DE84B0(ctx, base);
    return;
  }
  StoreBE8(base + static_cast<uint32_t>(ctx.r3.u32 + 5u), 255u);
  sub_82DE8E20(ctx, base);
  return;
}

// sub_82DE9DE8 (crackdown2_recomp.32.cpp:31351, 69L, 15c/15u)
REX_HOOK_RAW(sub_82DE9DE8) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DE9DE8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t pool = static_cast<uint32_t>(self + 244u);
  const uint32_t aligned = static_cast<uint32_t>((static_cast<uint32_t>(pool + 3u) & ~3u) + 4u);
  const uint32_t avail = static_cast<uint32_t>(static_cast<uint32_t>(pool - aligned) + 516u);
  StoreBE32(base + self, 0x820C6B7Cu);
  StoreBE8(base + static_cast<uint32_t>(self + 5u), 0u);
  StoreBE16(base + static_cast<uint32_t>(self + 6u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 4u), 37u);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), 0u);
  StoreBE16(base + static_cast<uint32_t>(self + 8u), 0xFFFFu);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(self + 28u), LoadBE32(base + static_cast<uint32_t>(src + 4u)));
  StoreBE32(base + static_cast<uint32_t>(self + 32u), LoadBE32(base + static_cast<uint32_t>(src + 8u)));
  StoreBE32(base + static_cast<uint32_t>(self + 36u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 40u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 44u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 48u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 244u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 760u), aligned);
  StoreBE32(base + static_cast<uint32_t>(self + 764u), avail);
}

// sub_82DFF0C0 (crackdown2_recomp.90.cpp:28038, 50L, 15c/15u)
REX_HOOK_RAW(sub_82DFF0C0) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82DFF0C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if ((LoadBE8(base + static_cast<uint32_t>(self + 319u)) & 0x3u) == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  sub_82DFE050(ctx, base);
  StoreBE8(base + static_cast<uint32_t>(self + 319u), static_cast<uint8_t>(LoadBE8(base + static_cast<uint32_t>(self + 319u)) & 0xFCu));
  ctx.r3.u64 = 1u;
}

// sub_82E03D70 (crackdown2_recomp.227.cpp:28376, 57L, 15c/7u)
REX_HOOK_RAW(sub_82E03D70) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82E03D70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE16(base + static_cast<uint32_t>(self + 12u), LoadBE16(base + static_cast<uint32_t>(src + 12u)));
  StoreBE16(base + static_cast<uint32_t>(self + 14u), LoadBE16(base + static_cast<uint32_t>(src + 14u)));
  StoreBE16(base + static_cast<uint32_t>(self + 16u), LoadBE16(base + static_cast<uint32_t>(src + 16u)));
  StoreBE16(base + static_cast<uint32_t>(self + 18u), LoadBE16(base + static_cast<uint32_t>(src + 18u)));
  StoreBE16(base + static_cast<uint32_t>(self + 20u), LoadBE16(base + static_cast<uint32_t>(src + 20u)));
  StoreBE16(base + static_cast<uint32_t>(self + 22u), LoadBE16(base + static_cast<uint32_t>(src + 22u)));
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(src + 8u));
  sub_82E03CF8(ctx, base);
  ctx.r3.u64 = self;
}

// sub_82E19498 (crackdown2_recomp.140.cpp:29305, 9L, 15c/9u)
REX_HOOK_RAW(sub_82E19498) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82E19498(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 12u)) & 0x1u;
}

// sub_82EC0058 (crackdown2_recomp.189.cpp:30149, 56L, 15c/9u)
REX_HOOK_RAW(sub_82EC0058) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82EC0058(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t p = LoadBE32(base + ctx.r3.u32);
  const uint32_t fn = LoadBE32(base + p);
  if (fn != 0u) {
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    return;
  }
  ctx.r3.u64 = 0u;
  ctx.r4.u64 = 0x820D0888u;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 0u;
  ctx.r7.u64 = 0u;
  sub_82EC9180(ctx, base);
  ctx.r3.u64 = 0;
}

// sub_82ED2A60 (crackdown2_recomp.161.cpp:30964, 45L, 15c/12u)
REX_HOOK_RAW(sub_82ED2A60) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82ED2A60(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t arg4 = ctx.r4.u32;
  ctx.r3.u64 = (ctx.r3.u32 == 0u) ? 0x833E2044u : static_cast<uint32_t>(ctx.r3.u32 + 4956u);
  sub_82ED2A38(ctx, base);
  ctx.r3.u64 = arg4;
}

// sub_82F02538 (crackdown2_recomp.13.cpp:31240, 54L, 15c/15u)
REX_HOOK_RAW(sub_82F02538) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F02538(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t arg6 = ctx.r6.u32;
  sub_82F016C0(ctx, base);
  ctx.r3.u64 = arg4;
  sub_82F02110(ctx, base);
  ctx.r3.u64 = arg4;
  ctx.r4.u64 = arg5;
  ctx.r5.u64 = arg6;
  sub_82F02338(ctx, base);
  ctx.r3.u64 = arg3;
  ctx.r4.u64 = arg4;
  ctx.r5.u64 = arg6;
  ctx.r6.s64 = -32768;
  sub_82F021B8(ctx, base);
}

// sub_82F1C698 (crackdown2_recomp.85.cpp:31824, 49L, 15c/11u)
REX_HOOK_RAW(sub_82F1C698) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F1C698(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t n = ctx.r5.u32;
  char* dst_p = reinterpret_cast<char*>(base + dst);
  const char* src_p = reinterpret_cast<const char*>(base + src);
  dst_p += std::strlen(dst_p);
  if (n != 0u) {
    const void* nul = std::memchr(src_p, 0, n);
    if (nul != nullptr) {
      const size_t copy_len = static_cast<size_t>(static_cast<const char*>(nul) - src_p) + 1u;
      std::memcpy(dst_p, src_p, copy_len);
      return;
    }
    std::memcpy(dst_p, src_p, n);
    dst_p += n;
  }
  *dst_p = '\0';
}

// sub_82F1DF60 (crackdown2_recomp.90.cpp:30684, 58L, 15c/12u)
REX_HOOK_RAW(sub_82F1DF60) {
  if (!Wave20NativeHooksEnabled() || !base) {
    __imp__sub_82F1DF60(ctx, base);
    return;
  }
  const uint32_t s = ctx.r3.u32;
  const int32_t c = ctx.r4.s32;
  const char* s_p = reinterpret_cast<const char*>(base + s);
  const size_t len = std::strlen(s_p);
  if (c == 0) {
    ctx.r3.u64 = static_cast<uint32_t>(s + static_cast<uint32_t>(len));
    return;
  }
  if (c < 0 || c > 255) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint8_t target = static_cast<uint8_t>(c);
  for (size_t i = len; i > 0u; --i) {
    if (base[s + static_cast<uint32_t>(i - 1u)] == target) {
      ctx.r3.u64 = static_cast<uint32_t>(s + static_cast<uint32_t>(i - 1u));
      return;
    }
  }
  ctx.r3.u64 = 0u;
}
