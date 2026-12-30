// Wave 18 native C++ replacements for Crackdown 2 recompiled functions.
// 146 clean hooks across crackdown2_recomp.*.cpp (callers 28..22, <=200L,
// excluding varargs thunks sub_8294A710, sub_828D4A48, sub_8298F5F0).
// Every hook is guarded by Wave18NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE18 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave18NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE18");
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

// ===== Wave 18 Part 1 (49 hooks) =====

// sub_82A56BF0 (crackdown2_recomp.215.cpp:19713, 134L, 28c/3u, dir, r14+,lr)
REX_HOOK_RAW(sub_82A56BF0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A56BF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  if (self == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r4.s64 = static_cast<int32_t>(0x82055000u);
    ctx.r5.s64 = static_cast<int32_t>(0x82055148u);
    ctx.r6.s64 = static_cast<int32_t>(0x82055158u);
    ctx.r7.u64 = 411u;
    sub_82A625A0(ctx, base);
  }
  if (idx >= LoadBE32(base + static_cast<uint32_t>(self + 68u))) {
    ctx.r3.u64 = 0u;
    ctx.r4.s64 = static_cast<int32_t>(0x82055000u);
    ctx.r5.s64 = static_cast<int32_t>(0x82055110u);
    ctx.r6.s64 = static_cast<int32_t>(0x82055158u);
    ctx.r7.u64 = 411u;
    sub_82A625A0(ctx, base);
  }
  const uint32_t idx8 = (idx << 3) & 0xFFFFFFF8u;
  const uint32_t slots = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 76u));
  const uint32_t slot = LoadBE32(base + static_cast<uint32_t>(slots + idx8));
  if (slot >= cap) {
    ctx.r3.u64 = 0u;
    ctx.r4.s64 = static_cast<int32_t>(0x82055000u);
    ctx.r5.s64 = static_cast<int32_t>(0x820550B8u);
    ctx.r6.s64 = static_cast<int32_t>(0x82055158u);
    ctx.r7.u64 = 411u;
    sub_82A625A0(ctx, base);
  }
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t values = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + static_cast<uint32_t>(self + 16u), flags | 1u);
  StoreBE32(base + static_cast<uint32_t>(values + ((idx << 2) & 0xFFFFFFFCu)), val);
  const uint32_t bits = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  const uint32_t slots2 = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  const uint32_t slot2 = LoadBE32(base + static_cast<uint32_t>(slots2 + idx8));
  const uint32_t word_off = (slot2 >> 3) & 0x1FFFFFFCu;
  const uint32_t bit_addr = static_cast<uint32_t>(word_off + bits);
  StoreBE32(base + bit_addr, LoadBE32(base + bit_addr) | PpcSlw(1u, slot2 & 0x1Fu));
}

// sub_82D065A0 (crackdown2_recomp.128.cpp:26785, 166L, 28c/17u, dir, r14+,lr,fp,f14+,i64,imp:2,hc:1)
REX_HOOK_RAW(sub_82D065A0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D065A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t cs = static_cast<uint32_t>(self + 2432u);
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 88u), a4);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), a5);
  const uint32_t sum = static_cast<uint32_t>(a4 + a5);
  const uint32_t hi = static_cast<uint32_t>((static_cast<uint64_t>(sum) * 0x15390949ull) >> 32);
  const uint32_t q = hi >> 4;
  const uint32_t bucket = static_cast<uint32_t>(sum - q * 193u);
  ctx.r3.u64 = static_cast<uint32_t>(self + 1560u);
  ctx.r4.u64 = LoadBE64(base + static_cast<uint32_t>(frame.sp + 88u));
  ctx.r5.u64 = bucket;
  sub_82D052F8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node == 0u) {
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
    return;
  }
  float acc = LoadBEF32(base + 0x8211499Cu);
  uint32_t it = LoadBE32(base + static_cast<uint32_t>(node + 20u));
  uint32_t end = LoadBE32(base + static_cast<uint32_t>(node + 24u));
  while (it != end) {
    const uint32_t key = LoadBE32(base + static_cast<uint32_t>(it + 4u));
    ctx.r3.u64 = self;
    ctx.r4.u64 = key;
    ctx.r5.u64 = a6;
    ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 88u);
    ctx.r7.u64 = static_cast<uint32_t>(frame.sp + 80u);
    sub_82D05C38(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = key;
      sub_82D05F78(ctx, base);
      StoreBEF32(base + static_cast<uint32_t>(frame.sp + 88u), static_cast<float>(ctx.f1.f64));
    }
    ctx.r3.u64 = static_cast<uint32_t>(it + 8u);
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(frame.sp + 88u)));
    sub_82D04478(ctx, base);
    acc = static_cast<float>(ctx.f1.f64 + static_cast<double>(acc));
    it = static_cast<uint32_t>(it + 20u);
    end = LoadBE32(base + static_cast<uint32_t>(node + 24u));
  }
  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.f1.f64 = static_cast<double>(acc);
}

// sub_82272B90 (crackdown2_recomp.121.cpp:1134, 53L, 27c/20u, dir, lr,fp,hc:1)
REX_HOOK_RAW(sub_82272B90) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82272B90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t vec = ctx.r3.u32;
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + vec));
  ctx.f2.f64 = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(vec + 8u)));
  sub_82F18140(ctx, base);
  float angle = static_cast<float>(ctx.f1.f64);
  const float threshold = LoadBEF32(base + 0x830AE8C0u);
  if (static_cast<double>(angle) < static_cast<double>(threshold)) {
    angle = static_cast<float>(static_cast<double>(LoadBEF32(base + 0x830AE8DCu)) + static_cast<double>(angle));
  }
  ctx.f1.f64 = static_cast<double>(angle);
}

// sub_82438220 (crackdown2_recomp.167.cpp:5757, 171L, 27c/19u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_82438220) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82438220(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  bool in_buf = false;
  if (src != 0u) {
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    const uint32_t inline_ptr = static_cast<uint32_t>(self + 4u);
    const uint32_t start = (cap < 8u) ? inline_ptr : LoadBE32(base + inline_ptr);
    if (src >= start) {
      const uint32_t cur_len_bytes = (LoadBE32(base + static_cast<uint32_t>(self + 20u)) << 1) & 0xFFFFFFFEu;
      const uint32_t end = static_cast<uint32_t>(cur_len_bytes + start);
      if (end > src) {
        in_buf = true;
      }
    }
  }
  if (in_buf) {
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    const uint32_t start = (cap < 8u) ? static_cast<uint32_t>(self + 4u) : LoadBE32(base + static_cast<uint32_t>(self + 4u));
    ctx.r3.u64 = self;
    ctx.r4.u64 = self;
    ctx.r5.s64 = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(src - start), 1u));
    ctx.r6.u64 = len;
    sub_82438418(ctx, base);
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = len;
  ctx.r5.u64 = 0u;
  sub_823A4350(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    const uint32_t inline_ptr = static_cast<uint32_t>(self + 4u);
    const uint32_t dst = (cap < 8u) ? inline_ptr : LoadBE32(base + inline_ptr);
    const uint32_t byte_len = (len << 1) & 0xFFFFFFFEu;
    ctx.r3.u64 = dst;
    ctx.r4.u64 = (cap << 1) & 0xFFFFFFFEu;
    ctx.r5.u64 = src;
    ctx.r6.u64 = byte_len;
    sub_82F17BE0(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 20u), len);
    const uint32_t cap2 = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    const uint32_t dst2 = (cap2 < 8u) ? inline_ptr : LoadBE32(base + inline_ptr);
    StoreBE16(base + static_cast<uint32_t>(byte_len + dst2), 0u);
  }
  ctx.r3.u64 = self;
}

// sub_825288B8 (crackdown2_recomp.240.cpp:7641, 60L, 27c/24u, pure_leaf, )
REX_HOOK_RAW(sub_825288B8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_825288B8(ctx, base);
    return;
  }
  const uint32_t idx = LoadBE32(base + 0x83092604u) & 0xFFu;
  uint32_t val = 0u;
  if (idx < 4u) {
    const uint32_t tbl = LoadBE32(base + 0x8380195Cu);
    val = LoadBE32(base + static_cast<uint32_t>(tbl + (((idx + 64u) << 2) & 0xFFFFFFFCu)));
    if (val > 4u) {
      ctx.r3.u64 = 0u;
      return;
    }
  }
  ctx.r3.u64 = (val >= 2u && val <= 4u) ? 1u : 0u;
}

// sub_827E56A8 (crackdown2_recomp.37.cpp:14174, 7L, 27c/24u, pure_leaf, tiny)
REX_HOOK_RAW(sub_827E56A8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_827E56A8(ctx, base);
    return;
  }
  ctx.r3.u64 = 0u;
}

// sub_8293B528 (crackdown2_recomp.173.cpp:17232, 59L, 27c/22u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8293B528) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8293B528(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t out_ptr = ctx.r5.u32;
  sub_82938AE0(ctx, base);
  const uint32_t res = ctx.r3.u32;
  if (res == 0u) {
    ctx.r3.u64 = a3;
    ctx.r4.u64 = a4;
    ctx.r5.u64 = 4u;
    sub_8293B428(ctx, base);
  }
  if (out_ptr != 0u) {
    ctx.r3.u64 = a3;
    ctx.r4.u64 = a4;
    sub_82938BB0(ctx, base);
    StoreBE32(base + out_ptr, ctx.r3.u32);
  }
  ctx.r3.u64 = res;
}

// sub_82A500B0 (crackdown2_recomp.134.cpp:20060, 65L, 27c/18u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82A500B0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A500B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 4u),
            static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 4u)) - 1u));
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  sub_82A50050(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.s64 = static_cast<int32_t>(0x82054944u);
  ctx.r5.u64 = a4;
  sub_82A628B8(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.s64 = static_cast<int32_t>(0x82032F04u);
  sub_82A628B8(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 1u);
}

// sub_82A50E18 (crackdown2_recomp.64.cpp:21126, 52L, 27c/18u, dir, r14+,lr)
REX_HOOK_RAW(sub_82A50E18) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A50E18(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r4.s64 = static_cast<int32_t>(0x82054940u);
  sub_82A628B8(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.s64 = static_cast<int32_t>(0x82032F04u);
  sub_82A628B8(ctx, base);
  const uint32_t depth = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 1u);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(depth + 1u));
}

// sub_82AF8908 (crackdown2_recomp.90.cpp:19752, 133L, 27c/3u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_82AF8908) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82AF8908(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 564u));
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 2u;
  ctx.r7.u64 = 2u;
  ctx.r8.u64 = 4u;
  sub_82B334D8(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  uint32_t arg1 = a4;
  if (LoadBE32(base + static_cast<uint32_t>(a4 + 16u)) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = a4;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(a4 + 12u));
    sub_82A7B8F0(ctx, base);
    arg1 = ctx.r3.u32;
  }
  ctx.r3.u64 = obj;
  ctx.r4.u64 = arg1;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(obj + 44u), ctx.r3.u32);
  uint32_t arg2 = a5;
  if (LoadBE32(base + static_cast<uint32_t>(a5 + 16u)) != 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = a5;
    ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(a5 + 12u));
    sub_82A7B8F0(ctx, base);
    arg2 = ctx.r3.u32;
  }
  ctx.r3.u64 = obj;
  ctx.r4.u64 = arg2;
  sub_82A82A68(ctx, base);
  const uint32_t ptr44 = LoadBE32(base + static_cast<uint32_t>(obj + 44u));
  StoreBE32(base + static_cast<uint32_t>(obj + 48u), ctx.r3.u32);
  const uint32_t node = static_cast<uint32_t>((obj & 0xFFFFFFFEu) + 36u);
  const uint32_t f8 = LoadBE32(base + static_cast<uint32_t>(obj + 8u));
  const uint32_t w0 = LoadBE32(base + ptr44);
  const uint32_t new_f8 = (f8 & 0xFFFE3FFFu) | (((w0 >> 25) & 0x7u) << 14);
  StoreBE32(base + static_cast<uint32_t>(obj + 8u), new_f8);
  const uint32_t back = static_cast<uint32_t>(node - 36u);
  const uint32_t next_head = static_cast<uint32_t>(node + 4u);
  const uint32_t head_ptr = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 564u)) + 24u);
  const uint32_t old_head = LoadBE32(base + head_ptr);
  const uint32_t sentinel = static_cast<uint32_t>(head_ptr - 36u) | 1u;
  StoreBE32(base + node, old_head);
  const uint32_t old_head_aligned = LoadBE32(base + head_ptr) & 0xFFFFFFFEu;
  StoreBE32(base + old_head_aligned, back);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), sentinel);
  StoreBE32(base + head_ptr, next_head);
  ctx.r3.u64 = obj;
}

// sub_82B00B48 (crackdown2_recomp.194.cpp:20966, 61L, 27c/19u, pure_leaf, )
REX_HOOK_RAW(sub_82B00B48) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B00B48(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  StoreBE32(base + out, node);
  const uint32_t f4 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  StoreBE32(base + static_cast<uint32_t>(out + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(out + 4u), ((f4 & 1u) != 0u) ? 0u : f4);
  const uint32_t f4_re = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  const uint32_t prev = ((f4_re & 1u) != 0u)
      ? 0u
      : static_cast<uint32_t>((LoadBE32(base + node) & 0xFFFFFFFEu) - 4u);
  StoreBE32(base + static_cast<uint32_t>(out + 4u), prev);
  StoreBE32(base + static_cast<uint32_t>(out + 8u),
            (prev != 0u) ? LoadBE32(base + static_cast<uint32_t>(prev + 8u)) : 0u);
}

// sub_82B31868 (crackdown2_recomp.241.cpp:20580, 50L, 27c/1u, dir, r14+,lr)
REX_HOOK_RAW(sub_82B31868) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B31868(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t dst = ctx.r5.u32;
  const uint32_t src = ctx.r6.u32;
  const uint32_t w0 = LoadBE32(base + self);
  const uint32_t shift = (idx << 1) & 0xFFFFFFFEu;
  const uint32_t bits = (w0 >> 5) & 0xFFu;
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  ctx.r4.u64 = PpcSrw(bits, shift) & 0x3u;
  sub_82B314F0(ctx, base);
  ctx.r3.u64 = dst;
  ctx.r4.u64 = src;
  ctx.r5.u64 = LoadBE32(base + self) & 0x1Fu;
  sub_82B302C8(ctx, base);
}

// sub_82B4FCA0 (crackdown2_recomp.244.cpp:22117, 59L, 27c/4u, dir, r14+,lr)
REX_HOOK_RAW(sub_82B4FCA0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B4FCA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t owner = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t dst = ctx.r5.u32;
  if (LoadBE32(base + static_cast<uint32_t>(src + 16u)) == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r4.s64 = static_cast<int32_t>(0x82055000u);
    ctx.r5.s64 = static_cast<int32_t>(0x820608DCu);
    ctx.r6.s64 = static_cast<int32_t>(0x820608F8u);
    ctx.r7.u64 = 244u;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = dst;
  ctx.r4.u64 = src;
  sub_82B6F4F0(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(dst + 16u), owner);
}

// sub_82B56B10 (crackdown2_recomp.250.cpp:22337, 42L, 27c/1u, pure_leaf, )
REX_HOOK_RAW(sub_82B56B10) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B56B10(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (node == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  uint32_t total = static_cast<uint32_t>(
      (LoadBE32(base + static_cast<uint32_t>(node + 4u)) - LoadBE32(base + static_cast<uint32_t>(self + 16u))) +
      LoadBE32(base + static_cast<uint32_t>(self + 8u)));
  while ((node = LoadBE32(base + node)) != 0u) {
    total = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u)) + total);
  }
  ctx.r3.u64 = total;
}

// sub_82B574C8 (crackdown2_recomp.2.cpp:21494, 55L, 27c/17u, dir, r14+,lr)
REX_HOOK_RAW(sub_82B574C8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B574C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t idx = static_cast<uint32_t>(count - 1u);
  uint32_t slot = 0u;
  if (idx < count) {
    slot = static_cast<uint32_t>(((idx << 2) & 0xFFFFFFFCu) + LoadBE32(base + static_cast<uint32_t>(self + 8u)));
  }
  const uint32_t ret = LoadBE32(base + slot);
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 4u)) - 1u);
  sub_82B6F708(ctx, base);
  ctx.r3.u64 = ret;
}

// sub_82D6F8E0 (crackdown2_recomp.214.cpp:28274, 52L, 27c/16u, pure_leaf, )
REX_HOOK_RAW(sub_82D6F8E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D6F8E0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  if (node == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t next = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  const uint32_t ret = LoadBE32(base + node);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), next);
  if (next != 0u) {
    StoreBE32(base + static_cast<uint32_t>(next + 8u), 0u);
  } else {
    StoreBE32(base + static_cast<uint32_t>(self + 28u), 0u);
  }
  StoreBE32(base + static_cast<uint32_t>(node + 4u), LoadBE32(base + self));
  const uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  StoreBE32(base + self, node);
  StoreBE32(base + static_cast<uint32_t>(self + 32u), static_cast<uint32_t>(cnt - 1u));
  ctx.r3.u64 = ret;
}

// sub_82DCC8E0 (crackdown2_recomp.200.cpp:28890, 10L, 27c/11u, pure_leaf, fp)
REX_HOOK_RAW(sub_82DCC8E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DCC8E0(ctx, base);
    return;
  }
  ctx.f1.u64 = LoadBE64(base + 0x820C596Cu);
}

// sub_82E65428 (crackdown2_recomp.189.cpp:29265, 176L, 27c/14u, dir, r14+,lr,fp,f14+,hc:2)
REX_HOOK_RAW(sub_82E65428) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E65428(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 208);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t out = ctx.r5.u32;
  const uint32_t arg4 = static_cast<uint32_t>(a4 + 120u);
  const uint32_t obj = static_cast<uint32_t>(a3 + 16u);
  for (uint32_t i = 0u; i < 4u; ++i) {
    StoreBE8(base + static_cast<uint32_t>(frame.sp + 80u + i * 16u), 0u);
  }
  const uint32_t keys[4] = {0x82147330u, 0x82147334u, 0x820371BCu, 0x82037154u};
  for (uint32_t i = 0u; i < 4u; ++i) {
    ctx.r3.u64 = obj;
    ctx.r4.u64 = arg4;
    ctx.r5.s64 = static_cast<int32_t>(keys[i]);
    ctx.r6.u64 = static_cast<uint32_t>(frame.sp + 80u + i * 16u);
    sub_82D9F580(ctx, base);
  }
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 128u);
  ctx.r4.u64 = a4;
  sub_822F52C8(ctx, base);
  const double v128 = ctx.f1.f64;
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112u);
  ctx.r4.u64 = a4;
  sub_822F52C8(ctx, base);
  const double v112 = ctx.f1.f64;
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 96u);
  ctx.r4.u64 = a4;
  sub_822F52C8(ctx, base);
  const double v96 = ctx.f1.f64;
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r4.u64 = a4;
  sub_822F52C8(ctx, base);
  const double v80 = ctx.f1.f64;
  StoreBEF64(base + static_cast<uint32_t>(out + 24u), v96 + v128);
  StoreBEF64(base + out, v80);
  StoreBEF64(base + static_cast<uint32_t>(out + 8u), v96);
  StoreBEF64(base + static_cast<uint32_t>(out + 16u), v112 + v80);
  for (int32_t i = 3; i >= 0; --i) {
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u + static_cast<uint32_t>(i) * 16u);
    sub_82DB4370(ctx, base);
  }
}

// sub_82EC9210 (crackdown2_recomp.44.cpp:30907, 11L, 27c/20u, tailcall_only, tail,hc:1)
REX_HOOK_RAW(sub_82EC9210) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82EC9210(ctx, base);
    return;
  }
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 0u;
  ctx.r7.u64 = 0u;
  sub_82EC9180(ctx, base);
}

// sub_82F17E80 (crackdown2_recomp.81.cpp:29195, 30L, 27c/12u, dir, lr,fp)
REX_HOOK_RAW(sub_82F17E80) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82F17E80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82324FD8(ctx, base);
  ctx.f1.f64 = ctx.f1.f64 * LoadBEF64(base + 0x820D7288u);
}

// sub_8225E190 (crackdown2_recomp.128.cpp:817, 47L, 26c/21u, ind, bctr)
REX_HOOK_RAW(sub_8225E190) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8225E190(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t f8 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if ((f8 & 0x70000000u) != 0x10000000u) {
    return;
  }
  const uint32_t vtbl = LoadBE32(base + self);
  if ((f8 & 0x0FFFFFFFu) != 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 8u), f8 & 0x8FFFFFFFu);
    ctx.r4.u64 = 2u;
  } else {
    StoreBE32(base + static_cast<uint32_t>(self + 8u), (f8 & 0x8FFFFFFFu) | 0x20000000u);
    ctx.r4.u64 = 4u;
  }
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_823953D0 (crackdown2_recomp.236.cpp:3357, 52L, 26c/19u, dir+ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_823953D0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_823953D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t vtbl = LoadBE32(base + a4);
  ctx.r3.u64 = a4;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtbl + 1292u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t arr = ctx.r3.u32;
  const uint32_t off = (static_cast<uint32_t>(a5 + 31u) << 2) & 0xFFFFFFFCu;
  ctx.r3.u64 = a3;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(off + arr));
  sub_82546320(ctx, base);
  ctx.r3.u64 = a3;
}

// sub_823AF860 (crackdown2_recomp.119.cpp:3865, 60L, 26c/20u, pure_leaf, )
REX_HOOK_RAW(sub_823AF860) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_823AF860(ctx, base);
    return;
  }
  const uint32_t idx = LoadBE32(base + 0x83092604u) & 0xFFu;
  uint32_t val = 0u;
  if (idx < 4u) {
    const uint32_t tbl = LoadBE32(base + 0x8380195Cu);
    val = LoadBE32(base + static_cast<uint32_t>(tbl + (((idx + 64u) << 2) & 0xFFFFFFFCu)));
    if (val > 4u) {
      ctx.r3.u64 = 0u;
      return;
    }
  }
  ctx.r3.u64 = (val == 4u) ? 1u : 0u;
}

// sub_823B3EC8 (crackdown2_recomp.113.cpp:4888, 53L, 26c/26u, pure_leaf, )
REX_HOOK_RAW(sub_823B3EC8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_823B3EC8(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t begin = LoadBE32(base + 0x8392D464u);
  const uint32_t end = LoadBE32(base + 0x8392D468u);
  const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - begin), 2u));
  for (int32_t i = 0; i < count; ++i) {
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(begin + static_cast<uint32_t>(i) * 4u));
    if (item != 0u && LoadBE32(base + static_cast<uint32_t>(item + 20u)) == key) {
      ctx.r3.u64 = item;
      return;
    }
  }
  ctx.r3.u64 = 0u;
}

// sub_8244D038 (crackdown2_recomp.26.cpp:5869, 77L, 26c/24u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_8244D038) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8244D038(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  uint32_t p = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (p != 0u) {
    ctx.r3.u64 = p;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + p) + 28u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    p = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    if (p != 0u) {
      ctx.r3.u64 = p;
      ctx.r4.u64 = 1u;
      ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + p));
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
}

// sub_8254E568 (crackdown2_recomp.131.cpp:8112, 68L, 26c/24u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8254E568) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8254E568(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x82113910u);
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  if ((flags & 0x80000000u) == 0u) {
    const uint32_t lo = flags & 0x3FFFFFFFu;
    const uint32_t hi = (flags << 1) & 0x7FFFFFFEu;
    const uint32_t sz = (static_cast<uint32_t>(lo + hi) << 4) & 0xFFFFFFF0u;
    const uint32_t tls = LoadBE32(base + ctx.r13.u32);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(tls + 4u));
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    ctx.r5.u64 = sz;
    ctx.r6.u64 = 20u;
    sub_82BA45A8(ctx, base);
  }
  StoreBE32(base + self, 0x82113908u);
}

// sub_82567D58 (crackdown2_recomp.212.cpp:5744, 48L, 26c/22u, dir+ind, r14+,lr,bctrl,hc:1)
REX_HOOK_RAW(sub_82567D58) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82567D58(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  sub_82BD1460(ctx, base);
  const uint32_t inner = LoadBE32(base + static_cast<uint32_t>(self + 80u));
  ctx.r3.u64 = inner;
  ctx.r4.u64 = a4;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + inner) + 84u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_826104B8 (crackdown2_recomp.243.cpp:9369, 125L, 26c/18u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_826104B8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_826104B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_cap = ctx.r4.u32;
  if (new_cap > 0x3FFFFFFFu) {
    sub_824319C8(ctx, base);
    return;
  }
  uint32_t cur_cap = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if (cur_cap != 0u) {
    const uint32_t cap_end = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    cur_cap = static_cast<uint32_t>(PpcSraw(static_cast<uint32_t>(cap_end - cur_cap), 2u));
  }
  if (cur_cap < new_cap) {
    ctx.r3.u64 = new_cap;
    sub_828DBFC0(ctx, base);
    const uint32_t new_buf = ctx.r3.u32;
    uint32_t src = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    const uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    uint32_t dst = new_buf;
    while (src != end) {
      if (dst != 0u) {
        StoreBE32(base + dst, LoadBE32(base + src));
      }
      src = static_cast<uint32_t>(src + 4u);
      dst = static_cast<uint32_t>(dst + 4u);
    }
    const uint32_t old_buf = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    const uint32_t old_end = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    const uint32_t count = static_cast<uint32_t>(PpcSraw(static_cast<uint32_t>(old_end - old_buf), 2u));
    if (old_buf != 0u) {
      ctx.r3.u64 = old_buf;
      sub_8264DCF8(ctx, base);
    }
    StoreBE32(base + static_cast<uint32_t>(self + 4u), new_buf);
    StoreBE32(base + static_cast<uint32_t>(self + 12u),
              static_cast<uint32_t>(((new_cap << 2) & 0xFFFFFFFCu) + new_buf));
    StoreBE32(base + static_cast<uint32_t>(self + 8u),
              static_cast<uint32_t>(((count << 2) & 0xFFFFFFFCu) + new_buf));
  }
}

// sub_82651688 (crackdown2_recomp.150.cpp:10295, 105L, 26c/24u, dir+ind, r14+,lr,fp,f14+,bctrl)
REX_HOOK_RAW(sub_82651688) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82651688(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const double val = ctx.f1.f64;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + self) + 284u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    return;
  }
  const double threshold = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  if (!(val > threshold)) {
    ctx.r3.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + self) + 288u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      return;
    }
  }
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + self) + 196u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t dirty = ctx.r3.u32 & 0xFFu;
  StoreBEF32(base + static_cast<uint32_t>(self + 272u), static_cast<float>(val));
  if (dirty != 0u) {
    ctx.r3.u64 = self;
    sub_82651630(ctx, base);
  }
}

// sub_8276A000 (crackdown2_recomp.18.cpp:13282, 180L, 26c/26u, dir, r14+,lr)
REX_HOOK_RAW(sub_8276A000) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8276A000(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 448);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  uint32_t cur_a5 = ctx.r5.u32;
  const uint32_t arr = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r3.u64 = a4;
  ctx.r4.u64 = arr;
  ctx.r5.u64 = 32u;
  sub_8224F3C8(ctx, base);
  const uint32_t base_cnt = ctx.r3.u32;
  uint32_t ok = 1u;
  for (uint32_t i = 0u; i < 3u; ++i) {
    uint32_t src = static_cast<uint32_t>(0x820E8400u + i * 32u);
    uint32_t cnt = base_cnt;
    if (LoadBE32(base + src) != 0u) {
      uint32_t dst = static_cast<uint32_t>(arr + ((cnt << 3) & 0xFFFFFFF8u));
      do {
        StoreBE32(base + dst, LoadBE32(base + src));
        StoreBE32(base + static_cast<uint32_t>(dst + 4u), LoadBE32(base + static_cast<uint32_t>(src + 4u)));
        src = static_cast<uint32_t>(src + 8u);
        dst = static_cast<uint32_t>(dst + 8u);
        cnt = static_cast<uint32_t>(cnt + 1u);
      } while (LoadBE32(base + src) != 0u);
    }
    const uint32_t end_off = (cnt << 3) & 0xFFFFFFF8u;
    StoreBE32(base + static_cast<uint32_t>(end_off + arr), 0u);
    StoreBE32(base + static_cast<uint32_t>(end_off + static_cast<uint32_t>(arr + 4u)), 0u);
    if ((i & 2u) != 0u) {
      ctx.r5.s64 = static_cast<int32_t>(0x8211E7BCu);
      ctx.r6.s64 = static_cast<int32_t>(0x8211E7A8u);
    } else {
      ctx.r5.s64 = static_cast<int32_t>(0x8211E77Cu);
      ctx.r6.s64 = static_cast<int32_t>(0x8211E774u);
    }
    ctx.r3.u64 = a3;
    ctx.r4.u64 = arr;
    ctx.r7.u64 = cur_a5;
    sub_8276C728(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      ok = 0u;
    }
    cur_a5 = static_cast<uint32_t>(cur_a5 + 16u);
  }
  ctx.r3.u64 = arr;
  ctx.r4.u64 = base_cnt;
  sub_827B01D8(ctx, base);
  ctx.r3.u64 = ok;
}

// sub_8276F3A0 (crackdown2_recomp.215.cpp:12813, 59L, 26c/26u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_8276F3A0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8276F3A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  sub_82938268(ctx, base);
  bool need_fallback = (a4 == 0u);
  if (!need_fallback) {
    ctx.r3.u64 = a4;
    ctx.r4.u64 = a3;
    sub_8276F400(ctx, base);
    need_fallback = ((ctx.r3.u32 & 0xFFu) == 0u);
  }
  if (need_fallback) {
    ctx.r3.u64 = a3;
    sub_82938EA8(ctx, base);
  }
}

// sub_827729A8 (crackdown2_recomp.132.cpp:12717, 54L, 26c/26u, dir, r14+,lr)
REX_HOOK_RAW(sub_827729A8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_827729A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x82147468u);
  sub_82771FD8(ctx, base);
  const uint32_t slot_ptr = static_cast<uint32_t>(ctx.r3.u32 + 2128u);
  const uint32_t cur = LoadBE32(base + slot_ptr);
  if (cur != 0u) {
    StoreBE32(base + cur, self);
  }
  StoreBE32(base + slot_ptr, static_cast<uint32_t>(LoadBE32(base + slot_ptr) + 4u));
  ctx.r3.u64 = self;
}

// sub_82824D80 (crackdown2_recomp.216.cpp:15255, 117L, 26c/2u, dir, r14+,lr)
REX_HOOK_RAW(sub_82824D80) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82824D80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t key = ctx.r3.u32;
  const uint64_t val = ctx.r4.u64;
  const uint32_t head = LoadBE32(base + 0x8392BCD0u);
  uint32_t best = head;
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(head + 4u));
  while (LoadBE8(base + static_cast<uint32_t>(cur + 33u)) == 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(cur + 16u)) < key) {
      cur = LoadBE32(base + static_cast<uint32_t>(cur + 8u));
    } else {
      best = cur;
      cur = LoadBE32(base + cur);
    }
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), best);
  uint32_t iter_ptr;
  if (best != head && key >= LoadBE32(base + static_cast<uint32_t>(best + 16u))) {
    iter_ptr = static_cast<uint32_t>(frame.sp + 80u);
  } else {
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 88u), head);
    iter_ptr = static_cast<uint32_t>(frame.sp + 88u);
  }
  const uint32_t found = LoadBE32(base + iter_ptr);
  if (found != head) {
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88u);
    ctx.r4.u64 = found;
    sub_828258B8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 96u), key);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 104u), val);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 88u);
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 96u);
  sub_82825720(ctx, base);
}

// sub_82840610 (crackdown2_recomp.223.cpp:15246, 147L, 26c/19u, dir+ind, lr,bctrl)
REX_HOOK_RAW(sub_82840610) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82840610(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t mgr = LoadBE32(base + 0x83801614u);
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(mgr + 16u));
  uint32_t found = 0u;
  for (uint32_t n = LoadBE32(base + head); n != head; n = LoadBE32(base + n)) {
    const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(n + 8u));
    if (LoadBE32(base + static_cast<uint32_t>(obj + 596u)) == 0u) {
      found = obj;
      break;
    }
  }
  uint32_t target = 0u;
  if (found != 0u) {
    const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(found + 588u));
    target = LoadBE32(base + static_cast<uint32_t>(sub + 8u));
  }
  if (target == 0u) {
    const uint32_t begin = LoadBE32(base + 0x8392BC24u);
    const uint32_t end = LoadBE32(base + 0x8392BC28u);
    const int32_t diff = static_cast<int32_t>(static_cast<uint32_t>(end - begin));
    if (diff / 52 <= 0) {
      ctx.r3.s64 = -1;
      return;
    }
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r4.u64 = begin;
    ctx.r5.u64 = 52u;
    sub_8230D718(ctx, base);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 84u));
    sub_823B3EC8(ctx, base);
    target = ctx.r3.u32;
    if (target == 0u) {
      ctx.r3.s64 = -1;
      return;
    }
  }
  ctx.r3.u64 = target;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + target) + 56u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_829BDC28 (crackdown2_recomp.228.cpp:19715, 107L, 26c/11u, dir, r14+,lr)
REX_HOOK_RAW(sub_829BDC28) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829BDC28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32;
  if (LoadBE32(base + static_cast<uint32_t>(self + 84u)) == 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 84u), 1u);
    ctx.r3.u64 = self;
    sub_829BD3F8(ctx, base);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 312u));
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 96u));
    sub_82921B80(ctx, base);
  }
  if (flag != 0u) {
    const uint32_t state = LoadBE32(base + static_cast<uint32_t>(self + 88u));
    if (state == 0u) {
      StoreBE32(base + static_cast<uint32_t>(self + 88u), 1u);
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 312u));
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 96u)) & 0xF8u;
      sub_82921C50(ctx, base);
      const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(self + 316u));
      if (sub != 0u) {
        ctx.r3.u64 = sub;
        ctx.r4.u64 = 0u;
        sub_82C6A118(ctx, base);
      }
    } else if (state == 2u) {
      StoreBE32(base + static_cast<uint32_t>(self + 88u), 3u);
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 312u));
      ctx.r4.u64 = (LoadBE32(base + static_cast<uint32_t>(self + 96u)) & 0xF8u) | 1u;
      sub_82921C50(ctx, base);
      const uint32_t sub = LoadBE32(base + static_cast<uint32_t>(self + 316u));
      if (sub != 0u) {
        ctx.r3.u64 = sub;
        ctx.r4.u64 = 1u;
        sub_82C6A118(ctx, base);
      }
    }
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 312u));
}

// sub_82A50210 (crackdown2_recomp.172.cpp:21039, 149L, 26c/11u, dir, r14+,lr)
REX_HOOK_RAW(sub_82A50210) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A50210(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t str = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.s64 = static_cast<int32_t>(0x820549ACu);
  ctx.r5.u64 = a4;
  sub_82A628B8(ctx, base);
  for (uint32_t p = str; LoadBE8(base + p) != 0u; p = static_cast<uint32_t>(p + 1u)) {
    const int8_t ch = static_cast<int8_t>(LoadBE8(base + p));
    uint32_t fmt = 0x8216E270u;
    switch (ch) {
      case 34: fmt = 0x820549A4u; break;
      case 38: fmt = 0x82054994u; break;
      case 39: fmt = 0x8205499Cu; break;
      case 60: fmt = 0x82054984u; break;
      case 62: fmt = 0x8205498Cu; break;
      default: break;
    }
    ctx.r3.u64 = self;
    ctx.r4.s64 = static_cast<int32_t>(fmt);
    ctx.r5.s64 = ch;
    sub_82A628B8(ctx, base);
  }
  ctx.r3.u64 = self;
  ctx.r4.s64 = static_cast<int32_t>(0x82054980u);
  sub_82A628B8(ctx, base);
}

// sub_82A79830 (crackdown2_recomp.91.cpp:21182, 90L, 26c/10u, pure_leaf, i64)
REX_HOOK_RAW(sub_82A79830) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A79830(ctx, base);
    return;
  }
  const uint32_t arr = ctx.r3.u32;
  const uint64_t start_bit = ctx.r4.u64;
  const uint32_t word_count = ctx.r5.u32;
  const uint32_t end_ptr = static_cast<uint32_t>(arr + static_cast<uint32_t>(((word_count << 3) & 0xFFFFFFF8u) - 8u));
  uint32_t cur_ptr = static_cast<uint32_t>(arr + ((static_cast<uint32_t>(start_bit) >> 3) & 0x1FFFFFF8u));
  uint64_t mask = 0xFFFFFFFFFFFFFFFFull << (start_bit & 0x3Fu);
  while (cur_ptr < end_ptr) {
    const uint64_t w = LoadBE64(base + cur_ptr) & mask;
    if (w != 0ull) {
      const uint32_t word_idx = static_cast<uint32_t>(PpcSraw(static_cast<uint32_t>(cur_ptr - arr), 3u));
      const uint32_t bit_base = (word_idx << 6) & 0xFFFFFFC0u;
      ctx.r3.u64 = static_cast<uint64_t>(bit_base) + static_cast<uint64_t>(__builtin_ctzll(w));
      return;
    }
    cur_ptr = static_cast<uint32_t>(cur_ptr + 8u);
    mask = 0xFFFFFFFFFFFFFFFFull;
  }
  const uint64_t w = LoadBE64(base + end_ptr) & mask;
  if (w == 0ull) {
    ctx.r3.s64 = -1;
    return;
  }
  const uint64_t lsb = w & (0ull - w);
  const uint32_t word_idx = static_cast<uint32_t>(PpcSraw(static_cast<uint32_t>(end_ptr - arr), 3u));
  const uint32_t bit_base = (word_idx << 6) & 0xFFFFFFC0u;
  const uint64_t lz = static_cast<uint64_t>(__builtin_clzll(lsb));
  ctx.r3.u64 = static_cast<uint64_t>(bit_base) - lz + 63ull;
}

// sub_82A7B5B0 (crackdown2_recomp.168.cpp:21335, 50L, 26c/15u, pure_leaf, )
REX_HOOK_RAW(sub_82A7B5B0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A7B5B0(ctx, base);
    return;
  }
  const uint32_t v = (LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u)) >> 7) & 0x7Fu;
  if (v < 1u || v > 31u) {
    ctx.r3.u64 = 0u;
    return;
  }
  if (v < 16u) {
    ctx.r3.u64 = 1u;
    return;
  }
  if (v <= 24u || v == 29u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = 1u;
}

// sub_82B49DF8 (crackdown2_recomp.221.cpp:21676, 143L, 26c/26u, dir, r14+,lr,fp,f14+,i64)
REX_HOOK_RAW(sub_82B49DF8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B49DF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  auto fctiwz_s32 = [](double d) -> int32_t {
    if (std::isnan(d) || d <= -2147483648.0) {
      return INT32_MIN;
    }
    if (d >= 2147483647.0) {
      return INT32_MAX;
    }
    return static_cast<int32_t>(d);
  };
  const uint32_t out = ctx.r4.u32;
  PPCRegister x_reg{};
  x_reg.f64 = ctx.f1.f64;
  const double zero = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  int8_t sign = 43;
  if (x_reg.f64 < zero) {
    sign = 45;
    x_reg.u64 ^= 0x8000000000000000ull;
  }
  const int32_t ipart = fctiwz_s32(x_reg.f64);
  const float ipart_f = static_cast<float>(static_cast<double>(static_cast<int64_t>(ipart)));
  const float ten = LoadBEF32(base + 0x821149A4u);
  float frac = static_cast<float>(x_reg.f64 - static_cast<double>(ipart_f));
  int32_t digit = fctiwz_s32(static_cast<double>(frac));
  const uint32_t buf = static_cast<uint32_t>(frame.sp + 96u);
  for (uint32_t i = 0u; i < 9u; ++i) {
    const float d_f = static_cast<float>(static_cast<double>(static_cast<int64_t>(digit)));
    const float diff = static_cast<float>(static_cast<double>(frac) - static_cast<double>(d_f));
    frac = static_cast<float>(static_cast<double>(diff) * static_cast<double>(ten));
    digit = fctiwz_s32(static_cast<double>(frac));
    ctx.r3.u64 = static_cast<uint32_t>(buf + i);
    ctx.r4.s64 = static_cast<int32_t>(0x8212DA0Cu);
    ctx.r5.u64 = static_cast<uint32_t>(digit);
    sub_82F1A300(ctx, base);
  }
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 105u), 0u);
  ctx.r3.u64 = out;
  ctx.r4.s64 = static_cast<int32_t>(0x8205F8B0u);
  ctx.r5.s64 = sign;
  ctx.r6.u64 = static_cast<uint32_t>(ipart);
  ctx.r7.u64 = buf;
  sub_82F1A300(ctx, base);
}

// sub_82B7FFB0 (crackdown2_recomp.86.cpp:22551, 22L, 26c/12u, pure_leaf, )
REX_HOOK_RAW(sub_82B7FFB0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B7FFB0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r4.u32;
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(obj + 228u));
  const uint32_t idx = LoadBE32(base + static_cast<uint32_t>(obj + 56u));
  ctx.r3.u64 = idx;
  if (((flags >> 7) & 1u) == 0u) {
    return;
  }
  const uint32_t tbl = LoadBE32(base + 0x832B88E8u);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(((idx << 2) & 0xFFFFFFFCu) + tbl));
}

// sub_82BA5900 (crackdown2_recomp.125.cpp:24432, 72L, 26c/23u, dir+ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82BA5900) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82BA5900(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  StoreBE32(base + self, 0x8207EFD8u);
  StoreBE16(base + static_cast<uint32_t>(self + 6u), 1u);
  const uint32_t alloc = LoadBE32(base + 0x832CFB18u);
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = 28u;
  ctx.r5.u64 = 23u;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + alloc) + 16u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t mem = ctx.r3.u32;
  StoreBE16(base + static_cast<uint32_t>(mem + 4u), 28u);
  ctx.r3.u64 = mem;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = a6;
  sub_82BA9448(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), ctx.r3.u32);
  ctx.r3.u64 = self;
}

// sub_82BA8B70 (crackdown2_recomp.175.cpp:23871, 37L, 26c/22u, ind, lr,bctrl)
REX_HOOK_RAW(sub_82BA8B70) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82BA8B70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t inner = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u));
  const uint32_t byte_ptr = static_cast<uint32_t>(frame.sp + 127u);
  StoreBE8(base + byte_ptr, ctx.r4.u8);
  ctx.r3.u64 = inner;
  ctx.r4.u64 = byte_ptr;
  ctx.r5.u64 = 1u;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(LoadBE32(base + inner) + 12u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82BAAD78 (crackdown2_recomp.70.cpp:22696, 44L, 26c/22u, dir, lr)
REX_HOOK_RAW(sub_82BAAD78) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82BAAD78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t cnt = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 20u)));
  const uint32_t byte_ptr = static_cast<uint32_t>(frame.sp + 80u);
  StoreBE8(base + byte_ptr, 0u);
  ctx.r6.u64 = LoadBE8(base + byte_ptr);
  if (cnt > 1) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
    ctx.r4.u64 = 0u;
    ctx.r5.s64 = static_cast<int64_t>(cnt) - 1;
    sub_82BAABE0(ctx, base);
  }
}

// sub_82C3BA38 (crackdown2_recomp.121.cpp:24607, 65L, 26c/8u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82C3BA38) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82C3BA38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  for (uint32_t i = 0u; i < count; ++i) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 20u));
    ctx.r3.u64 = target;
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(arr + i * 4u));
    sub_82F1D770(ctx, base);
    if (ctx.r3.s32 == 0) {
      ctx.r3.u64 = i;
      return;
    }
    if (i + 1u >= LoadBE32(base + static_cast<uint32_t>(self + 8u))) {
      break;
    }
  }
  ctx.r3.s64 = -1;
}

// sub_82D574A0 (crackdown2_recomp.140.cpp:27328, 84L, 26c/13u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82D574A0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D574A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  uint32_t node;
  while ((node = LoadBE32(base + static_cast<uint32_t>(self + 24u))) != 0u) {
    const uint32_t head = LoadBE32(base + self);
    const uint32_t next = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(node + 4u), head);
    StoreBE32(base + self, node);
    StoreBE32(base + static_cast<uint32_t>(self + 24u), next);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 32u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 28u), 0u);
  const uint32_t sentinel = static_cast<uint32_t>(self + 8u);
  uint32_t cur;
  while ((cur = LoadBE32(base + static_cast<uint32_t>(self + 4u))) != 0u) {
    const uint32_t next = LoadBE32(base + cur);
    if (cur != sentinel) {
      ctx.r3.u64 = cur;
      sub_82D647A8(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
    }
    StoreBE32(base + static_cast<uint32_t>(self + 4u), next);
  }
}

// sub_82D9F9B0 (crackdown2_recomp.157.cpp:26973, 91L, 26c/21u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82D9F9B0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D9F9B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t f8 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if ((f8 & 0x70000000u) != 0x20000000u || (f8 & 0x80000000u) != 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t vtbl = LoadBE32(base + self);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), f8 & 0x8FFFFFFFu);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 3u;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t f8_post = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  const uint32_t f4_post = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  if ((f8_post & 0x70000000u) != 0x40000000u) {
    const uint32_t old_next = LoadBE32(base + static_cast<uint32_t>(f4_post + 20u));
    StoreBE32(base + static_cast<uint32_t>(self + 4u), old_next);
    StoreBE32(base + static_cast<uint32_t>(f4_post + 20u), self);
    const uint32_t f8_2 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    StoreBE32(base + static_cast<uint32_t>(self + 8u), (f8_2 & 0x8FFFFFFFu) | 0x40000000u);
  }
  ctx.r3.u64 = 1u;
}

// sub_82EEE4C8 (crackdown2_recomp.83.cpp:32457, 58L, 26c/19u, ind, r14+,lr,bctrl)
REX_HOOK_RAW(sub_82EEE4C8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82EEE4C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(self + 4u), obj);
  StoreBE8(base + static_cast<uint32_t>(self + 8u), 0u);
  StoreBE32(base + self, 0x820D37FCu);
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    ctx.r4.u64 = static_cast<uint32_t>(self + 8u);
    ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + obj));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = self;
}

// sub_8222B4E0 (crackdown2_recomp.179.cpp:446, 141L, 25c/21u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_8222B4E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8222B4E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t self = ctx.r3.u32;
  const uint32_t str = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 88u), str);
  ctx.r3.u64 = str;
  ctx.r4.u64 = len;
  ctx.r5.u64 = 5381u;
  sub_82D9D610(ctx, base);
  const uint32_t hash = ctx.r3.u32 & 0x00FFFFFFu;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 96u), len);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), hash);
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 88u);
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82338910(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 80u));
    return;
  }
  ctx.r3.u64 = self;
  sub_82DB34C0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), node);
  if (node == 0u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = len;
  sub_82DB3408(ctx, base);
  const uint32_t buf = ctx.r3.u32;
  if (buf != 0u) {
    ctx.r3.u64 = buf;
    ctx.r4.u64 = str;
    ctx.r5.u64 = len;
    sub_82F1E480(ctx, base);
    StoreBE8(base + static_cast<uint32_t>(buf + len), 0u);
  }
  StoreBE32(base + node, buf);
  if (buf == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = node;
    sub_82DB3510(ctx, base);
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(node + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(node + 16u), len);
  StoreBE32(base + static_cast<uint32_t>(node + 12u), hash);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = self;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r6.u64 = LoadBE32(base + static_cast<uint32_t>(node + 12u));
  sub_82305620(ctx, base);
  ctx.r3.u64 = node;
}

// ===== Wave 18 Part 2 (49 hooks) =====

// sub_822FA8B8 (crackdown2_recomp.17.cpp:1975, 199L, 25c/21u, leaf_with_savereg, r14+,lr,fp_hvy,i64)
REX_HOOK_RAW(sub_822FA8B8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_822FA8B8(ctx, base);
    return;
  }
  ctx.fpscr.DisableFlushMode();
  const uint32_t self = ctx.r3.u32;
  const uint32_t vec = ctx.r4.u32;
  const float m00 = LoadBEF32(base + self);
  const float m01 = LoadBEF32(base + static_cast<uint32_t>(self + 4u));
  const float m02 = LoadBEF32(base + static_cast<uint32_t>(self + 8u));
  const float m10 = LoadBEF32(base + static_cast<uint32_t>(self + 16u));
  const float m11 = LoadBEF32(base + static_cast<uint32_t>(self + 20u));
  const float m12 = LoadBEF32(base + static_cast<uint32_t>(self + 24u));
  const float m20 = LoadBEF32(base + static_cast<uint32_t>(self + 32u));
  const float m21 = LoadBEF32(base + static_cast<uint32_t>(self + 36u));
  const float m22 = LoadBEF32(base + static_cast<uint32_t>(self + 40u));
  const float tx = LoadBEF32(base + static_cast<uint32_t>(self + 48u));
  const float ty = LoadBEF32(base + static_cast<uint32_t>(self + 52u));
  const float tz = LoadBEF32(base + static_cast<uint32_t>(self + 56u));

  const float vx0 = LoadBEF32(base + vec);
  const float vy0 = LoadBEF32(base + static_cast<uint32_t>(vec + 4u));
  const float vz0 = LoadBEF32(base + static_cast<uint32_t>(vec + 8u));
  const float x0 = static_cast<float>(static_cast<double>(vy0) * static_cast<double>(m10));
  const float x1 = static_cast<float>(std::fma(static_cast<double>(vz0), static_cast<double>(m20), static_cast<double>(x0)));
  const float x2 = static_cast<float>(std::fma(static_cast<double>(vx0), static_cast<double>(m00), static_cast<double>(x1)));
  StoreBEF32(base + static_cast<uint32_t>(self + 48u), static_cast<float>(static_cast<double>(x2) + static_cast<double>(tx)));

  const float vx1 = LoadBEF32(base + vec);
  const float vy1 = LoadBEF32(base + static_cast<uint32_t>(vec + 4u));
  const float vz1 = LoadBEF32(base + static_cast<uint32_t>(vec + 8u));
  const float y0 = static_cast<float>(static_cast<double>(vz1) * static_cast<double>(m21));
  const float y1 = static_cast<float>(std::fma(static_cast<double>(vx1), static_cast<double>(m01), static_cast<double>(y0)));
  const float y2 = static_cast<float>(std::fma(static_cast<double>(vy1), static_cast<double>(m11), static_cast<double>(y1)));
  StoreBEF32(base + static_cast<uint32_t>(self + 52u), static_cast<float>(static_cast<double>(y2) + static_cast<double>(ty)));

  const float vx2 = LoadBEF32(base + vec);
  const float vy2 = LoadBEF32(base + static_cast<uint32_t>(vec + 4u));
  const float vz2 = LoadBEF32(base + static_cast<uint32_t>(vec + 8u));
  const float z0 = static_cast<float>(static_cast<double>(vy2) * static_cast<double>(m12));
  const float z1 = static_cast<float>(std::fma(static_cast<double>(vz2), static_cast<double>(m22), static_cast<double>(z0)));
  const float z2 = static_cast<float>(std::fma(static_cast<double>(vx2), static_cast<double>(m02), static_cast<double>(z1)));
  StoreBEF32(base + static_cast<uint32_t>(self + 56u), static_cast<float>(static_cast<double>(z2) + static_cast<double>(tz)));
}

// sub_82453B80 (crackdown2_recomp.144.cpp:6027, 77L, 25c/23u, dir, r14+,lr,imp:2,hc:4)
REX_HOOK_RAW(sub_82453B80) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82453B80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.u64 = 4u;
  ctx.r4.u64 = 24u;
  sub_8264CF78(ctx, base);
  const uint64_t obj = ctx.r3.u64;
  sub_8264D4C8(ctx, base);
  const uint64_t val = ctx.r3.u64;
  sub_8264D680(ctx, base);
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = val;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 24u;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = obj;
}

// sub_824E3D90 (crackdown2_recomp.215.cpp:6645, 59L, 25c/12u, dir, r14+,lr)
REX_HOOK_RAW(sub_824E3D90) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_824E3D90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t bit = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t arr = LoadBE32(base + self);
  const uint32_t flag = ctx.r4.u32 & 0xFFu;
  if (bit >= 2u) {
    sub_824E3EB8(ctx, base);
  }
  const uint32_t word_off = (bit >> 3) & 0x1FFFFFFCu;
  const uint32_t mask = 1u << (bit & 31u);
  const uint32_t addr = static_cast<uint32_t>(arr + word_off);
  const uint32_t cur = LoadBE32(base + addr);
  StoreBE32(base + addr, flag != 0u ? (cur | mask) : (cur & ~mask));
  ctx.r3.u64 = self64;
}

// sub_8264DA90 (crackdown2_recomp.6.cpp:9591, 55L, 25c/24u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_8264DA90) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8264DA90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t r3_in = ctx.r3.u64;
  ctx.r6.u64 = ctx.r4.u64;
  ctx.r5.u64 = 0u;
  ctx.r4.s64 = -1;
  sub_829559A8(ctx, base);
  const uint64_t ret = ctx.r3.u64;
  sub_8264D680(ctx, base);
  ctx.r4.u64 = 1u;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = r3_in;
  sub_8264D770(ctx, base);
  ctx.r3.u64 = ret;
}

// sub_8291BFA8 (crackdown2_recomp.197.cpp:18104, 72L, 25c/17u, pure_leaf, i64)
REX_HOOK_RAW(sub_8291BFA8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8291BFA8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t r4s = ctx.r4.s32;
  const uint32_t r4u = ctx.r4.u32;
  uint32_t f12028 = LoadBE32(base + static_cast<uint32_t>(self + 12028u));
  f12028 = (f12028 & 0xBFFFFFFFu) | ((r4u << 30) & 0x40000000u);
  StoreBE32(base + static_cast<uint32_t>(self + 12028u), f12028);
  const uint32_t top_bit = (f12028 >> 31) & 1u;
  uint32_t val = LoadBE32(base + static_cast<uint32_t>(self + 12024u));
  if (r4s == 0) {
    const uint32_t r9 = (val & 0x1010u) | ((val << 4) & 0xFFFF0u);
    val = ((r9 << 12) & 0xEFEF0000u) | (val & 0xFFFFu);
  }
  if (top_bit == 0u) {
    val = 0x00010001u;
  }
  StoreBE32(base + static_cast<uint32_t>(self + 10552u), val);
  StoreBE32(base + static_cast<uint32_t>(self + 10584u), val);
  StoreBE32(base + static_cast<uint32_t>(self + 10588u), val);
  StoreBE32(base + static_cast<uint32_t>(self + 10592u), val);
  const uint64_t f16 = LoadBE64(base + static_cast<uint32_t>(self + 16u));
  StoreBE64(base + static_cast<uint32_t>(self + 16u), f16 | 0x407ULL);
}

// sub_8291E098 (crackdown2_recomp.209.cpp:18467, 76L, 25c/4u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8291E098) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8291E098(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t pos = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  const uint32_t new_pos = static_cast<uint32_t>(pos + ctx.r5.u32);
  if (new_pos <= cap) {
    if (ctx.r4.u32 != 0u) {
      const uint32_t buf = LoadBE32(base + self);
      ctx.r3.u64 = static_cast<uint32_t>(buf + pos);
      sub_82F1E480(ctx, base);
    }
  } else if (cap != 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 16u), 0x80004005u);
  }
  const uint32_t high = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  StoreBE32(base + static_cast<uint32_t>(self + 4u), new_pos);
  if (new_pos > high) {
    StoreBE32(base + static_cast<uint32_t>(self + 12u), new_pos);
  }
}

// sub_8293B490 (crackdown2_recomp.164.cpp:17610, 41L, 25c/22u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_8293B490) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8293B490(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t r3_in = ctx.r3.u64;
  const uint64_t r4_in = ctx.r4.u64;
  const uint64_t r5_in = ctx.r5.u64;
  sub_829384D8(ctx, base);
  if (ctx.r3.s32 != static_cast<int32_t>(r5_in)) {
    ctx.r3.u64 = r3_in;
    ctx.r4.u64 = r4_in;
    ctx.r5.u64 = r5_in;
    sub_8293B428(ctx, base);
  }
}

// sub_829E46F8 (crackdown2_recomp.20.cpp:20216, 163L, 25c/23u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_829E46F8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829E46F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (src == 0u) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  StoreBE32(base + dst, LoadBE32(base + src));
  const uint32_t dst_cap1 = LoadBE32(base + static_cast<uint32_t>(dst + 4u));
  const uint32_t src_cnt1 = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  if (src_cnt1 > dst_cap1) {
    if (src_cnt1 <= 8u) {
      StoreBE32(base + static_cast<uint32_t>(dst + 8u), static_cast<uint32_t>(dst + 64u));
    } else {
      sub_829B5978(ctx, base);
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 16u));
      ctx.r4.u64 = static_cast<uint32_t>(src_cnt1 << 2);
      ctx.r5.u64 = 16u;
      sub_829B19E0(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(dst + 8u), ctx.r3.u32);
      if (ctx.r3.u32 == 0u) {
        ctx.r3.s64 = static_cast<int32_t>(0x8007000Eu);
        return;
      }
    }
  }
  const uint32_t cnt1 = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), cnt1);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(dst + 8u));
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(src + 8u));
  ctx.r5.u64 = static_cast<uint32_t>(cnt1 << 2);
  sub_82F1E480(ctx, base);

  const uint32_t dst_cap2 = LoadBE32(base + static_cast<uint32_t>(dst + 12u));
  const uint32_t src_cnt2 = LoadBE32(base + static_cast<uint32_t>(src + 12u));
  if (src_cnt2 > dst_cap2) {
    if (src_cnt2 <= 4u) {
      StoreBE32(base + static_cast<uint32_t>(dst + 16u), static_cast<uint32_t>(dst + 96u));
    } else {
      sub_829B5978(ctx, base);
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 16u));
      ctx.r4.u64 = static_cast<uint32_t>(src_cnt2 << 2);
      ctx.r5.u64 = 16u;
      sub_829B19E0(ctx, base);
      StoreBE32(base + static_cast<uint32_t>(dst + 16u), ctx.r3.u32);
      if (ctx.r3.u32 == 0u) {
        ctx.r3.s64 = static_cast<int32_t>(0x8007000Eu);
        return;
      }
    }
  }
  const uint32_t cnt2 = LoadBE32(base + static_cast<uint32_t>(src + 12u));
  StoreBE32(base + static_cast<uint32_t>(dst + 12u), cnt2);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(dst + 16u));
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(src + 16u));
  ctx.r5.u64 = static_cast<uint32_t>(cnt2 << 2);
  sub_82F1E480(ctx, base);

  StoreBE32(base + static_cast<uint32_t>(dst + 36u), LoadBE32(base + static_cast<uint32_t>(src + 36u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 40u), LoadBE32(base + static_cast<uint32_t>(src + 40u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 48u), LoadBE32(base + static_cast<uint32_t>(src + 48u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 60u), LoadBE32(base + static_cast<uint32_t>(src + 60u)));
  ctx.r3.u64 = 0u;
}

// sub_82A01F50 (crackdown2_recomp.196.cpp:19630, 139L, 25c/14u, dir, r14+,lr)
REX_HOOK_RAW(sub_82A01F50) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A01F50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint64_t r29 = ctx.r3.u64;
  uint32_t node = ctx.r4.u32;
  uint64_t acc = 0u;
  while (node != 0u && LoadBE32(base + static_cast<uint32_t>(node + 4u)) == 1u) {
    ctx.r3.u64 = r29;
    ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    sub_82A01F50(ctx, base);
    acc += ctx.r3.u64;
    node = LoadBE32(base + static_cast<uint32_t>(node + 12u));
  }
  if (node == 0u) {
    ctx.r3.u64 = acc;
    return;
  }
  const int32_t kind = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 4u)));
  switch (kind) {
    case 6: {
      ctx.r3.u64 = r29;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 24u));
      sub_82A01F50(ctx, base);
      ctx.r3.u64 = ctx.r3.u64 + acc;
      return;
    }
    case 8: {
      ctx.r3.u64 = r29;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 16u));
      sub_82A01F50(ctx, base);
      const int64_t prod =
          static_cast<int64_t>(ctx.r3.s32) *
          static_cast<int64_t>(static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 20u))));
      ctx.r3.u64 = static_cast<uint64_t>(prod) + acc;
      return;
    }
    case 9: {
      const int64_t prod =
          static_cast<int64_t>(static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 32u)))) *
          static_cast<int64_t>(static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(node + 28u))));
      ctx.r3.u64 = static_cast<uint64_t>(prod) + acc;
      return;
    }
    case 11: {
      ctx.r3.u64 = r29;
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(node + 48u));
      sub_82A01F50(ctx, base);
      ctx.r3.u64 = ctx.r3.u64 + acc;
      return;
    }
    default: {
      ctx.r3.u64 = r29;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = 0u;
      ctx.r6.u64 = 0x82029934u;
      sub_82A01518(ctx, base);
      ctx.r3.u64 = 0u;
      return;
    }
  }
}

// sub_82A83100 (crackdown2_recomp.180.cpp:20740, 94L, 25c/14u, pure_leaf, )
REX_HOOK_RAW(sub_82A83100) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A83100(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t other = ctx.r4.u32;
  uint32_t ptr;
  if ((LoadBE32(base + static_cast<uint32_t>(self + 40u)) & 0x80000u) == 0u) {
    if ((LoadBE32(base + static_cast<uint32_t>(other + 36u)) & 1u) != 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    ptr = LoadBE32(base + static_cast<uint32_t>(other + 32u));
  } else {
    if ((LoadBE32(base + static_cast<uint32_t>(other + 28u)) & 1u) != 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    ptr = LoadBE32(base + static_cast<uint32_t>(other + 24u));
  }
  const uint32_t node = static_cast<uint32_t>((ptr & 0xFFFFFFFEu) - 40u);
  if (node == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t tag = (LoadBE32(base + static_cast<uint32_t>(node + 8u)) >> 7) & 0x7Fu;
  const bool match = (tag == 84u || tag == 85u || tag == 86u || tag == 87u || tag == 89u || tag == 90u);
  ctx.r3.u64 = match ? node : 0u;
}

// sub_82B6F590 (crackdown2_recomp.45.cpp:22825, 22L, 25c/8u, pure_leaf, )
REX_HOOK_RAW(sub_82B6F590) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B6F590(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t head = LoadBE32(base + static_cast<uint32_t>(list + 16u));
  const uint32_t sentinel = static_cast<uint32_t>(list + 12u);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), head);
  if (head != 0u) {
    StoreBE32(base + static_cast<uint32_t>(head + 8u), node);
  }
  StoreBE32(base + static_cast<uint32_t>(node + 8u), sentinel);
  StoreBE32(base + static_cast<uint32_t>(sentinel + 4u), node);
}

// sub_82C3C2E8 (crackdown2_recomp.10.cpp:24188, 127L, 25c/22u, dir+ind, r14+,lr,fp,f14+,s:28,bctrl)
REX_HOOK_RAW(sub_82C3C2E8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82C3C2E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  ctx.fpscr.DisableFlushMode();
  const uint32_t self = ctx.r3.u32;
  const int32_t idx_s = ctx.r4.s32;
  const uint32_t idx = ctx.r4.u32;
  const float cur_val = LoadBEF32(base + static_cast<uint32_t>(self + 28u));
  const float threshold = LoadBEF32(base + 0x8211499Cu);
  if (!(static_cast<double>(cur_val) > static_cast<double>(threshold))) {
    return;
  }
  ctx.r3.u64 = ctx.r5.u64;
  sub_82C3E028(ctx, base);
  const uint32_t slot = ctx.r3.u32;
  if (idx_s < 0) {
    return;
  }
  if (idx >= LoadBE32(base + static_cast<uint32_t>(self + 8u))) {
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x832D4330u);
  if (slot >= LoadBE32(base + static_cast<uint32_t>(mgr + 16u))) {
    return;
  }
  const uint32_t entry = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 52u)) + (slot * 28u));
  const uint32_t cb = LoadBE32(base + static_cast<uint32_t>(0x83084AB8u + 8u));
  if (cb != 0u) {
    ctx.r11.u64 = cb;
    ctx.ctr.u64 = cb;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.fpscr.DisableFlushMode();
  } else {
    ctx.fpscr.DisableFlushMode();
    ctx.f1.f64 = static_cast<double>(threshold);
  }
  const uint32_t arr1 = LoadBE32(base + static_cast<uint32_t>(entry + 16u));
  const uint32_t off = static_cast<uint32_t>(idx << 2);
  const float prev = LoadBEF32(base + static_cast<uint32_t>(arr1 + off));
  const float addend = LoadBEF32(base + 0x832D5078u);
  StoreBEF32(base + static_cast<uint32_t>(arr1 + off),
             static_cast<float>(static_cast<double>(prev) + static_cast<double>(addend)));
  const float delta = static_cast<float>(ctx.f1.f64 - static_cast<double>(prev));
  const uint32_t arr2 = LoadBE32(base + static_cast<uint32_t>(self + 64u));
  const float cur2 = LoadBEF32(base + static_cast<uint32_t>(arr2 + off));
  StoreBEF32(base + static_cast<uint32_t>(arr2 + off),
             static_cast<float>(static_cast<double>(cur2) + static_cast<double>(delta)));
}

// sub_82C79890 (crackdown2_recomp.117.cpp:25880, 35L, 25c/7u, tailcall_only, tail)
REX_HOOK_RAW(sub_82C79890) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82C79890(ctx, base);
    return;
  }
  const uint64_t r11 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  if ((static_cast<uint32_t>(r11) & 0x10000000u) != 0u) {
    ctx.r5.u64 = r11;
    sub_82C7C748(ctx, base);
    return;
  }
  if ((static_cast<uint32_t>(r11) & 0x20000000u) != 0u) {
    ctx.r6.u64 = ctx.r7.u64;
    ctx.r4.u64 = r11;
    sub_82C7C7E0(ctx, base);
    return;
  }
  ctx.r3.s64 = static_cast<int32_t>(0x807A1009u);
}

// sub_82CE6600 (crackdown2_recomp.126.cpp:25977, 106L, 25c/25u, dir, r14+,lr,imp:2,hc:1)
REX_HOOK_RAW(sub_82CE6600) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82CE6600(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cs = static_cast<uint32_t>(self + 52u);
  const uint32_t args = static_cast<uint32_t>(frame.sp + 160u);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 160u), ctx.r4.u64);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 168u), ctx.r5.u64);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 176u), ctx.r6.u64);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 184u), ctx.r7.u64);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 192u), ctx.r8.u64);
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);
  const uint32_t flag = LoadBE32(base + static_cast<uint32_t>(frame.sp + 164u));
  const uint32_t key = LoadBE32(base + static_cast<uint32_t>(frame.sp + 168u));
  uint64_t res = 0u;
  bool run_inner = (flag == 0u);
  if (flag != 0u) {
    ctx.r3.u64 = static_cast<uint32_t>(self + 1188u);
    ctx.r4.u64 = key;
    sub_82CFD5D0(ctx, base);
    res = ctx.r3.u64;
    if (ctx.r3.s32 == 1) {
      run_inner = true;
    }
  }
  if (run_inner) {
    ctx.r3.u64 = static_cast<uint32_t>(self + 108u);
    ctx.r4.u64 = args;
    sub_82CE9D68(ctx, base);
    res = (ctx.r3.u32 == 0u) ? 2u : 1u;
    if (flag != 0u && res != 1u) {
      ctx.r3.u64 = static_cast<uint32_t>(self + 1188u);
      ctx.r4.u64 = key;
      sub_82CFD688(ctx, base);
    }
    if (res == 1u) {
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 44u));
      sub_82955DD0(ctx, base);
    }
  }
  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = res;
}

// sub_82DF3DE8 (crackdown2_recomp.123.cpp:29986, 64L, 25c/13u, dir, r14+,lr)
REX_HOOK_RAW(sub_82DF3DE8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DF3DE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t chunk = (count >> 8) & 0xFFFFFFu;
  if (chunk >= cap) {
    ctx.r4.u64 = chunk;
    sub_82DF38A8(ctx, base);
  }
  const uint32_t table = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  const uint32_t count2 = LoadBE32(base + self);
  const uint32_t slot_ptr = LoadBE32(base + static_cast<uint32_t>(table + (chunk << 2)));
  const uint32_t elem_off = (count2 & 0xFFu) << 3;
  const uint32_t dst = static_cast<uint32_t>(slot_ptr + elem_off);
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), LoadBE32(base + static_cast<uint32_t>(src + 4u)));
  StoreBE32(base + self, static_cast<uint32_t>(LoadBE32(base + self) + 1u));
}

// sub_82E08420 (crackdown2_recomp.56.cpp:30551, 49L, 25c/12u, tailcall_only, tail)
REX_HOOK_RAW(sub_82E08420) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E08420(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint8_t flag = LoadBE8(base + static_cast<uint32_t>(self + 16u));
  StoreBE32(base + self, cur);
  if (flag != 0u && LoadBE16(base + cur) == 38u) {
    sub_82E07860(ctx, base);
    return;
  }
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if (cur >= end) {
    return;
  }
  const uint16_t ch = LoadBE16(base + cur);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(cur + 2u));
  StoreBE32(base + static_cast<uint32_t>(self + 12u), ch);
}

// sub_823E4188 (crackdown2_recomp.12.cpp:4378, 172L, 24c/9u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_823E4188) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_823E4188(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t flags = LoadBE32(base + static_cast<uint32_t>(src + 64u));
  if ((flags & 2u) == 0u) {
    const uint32_t v36 = LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(src + 36u)));
    if (v36 != 0u) {
      uint32_t end = LoadBE32(base + static_cast<uint32_t>(src + 60u));
      if (end < v36) {
        end = v36;
      }
      const uint32_t beg = LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(src + 20u)));
      const uint32_t tmp = static_cast<uint32_t>(frame.sp + 80u);
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), 15u);
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), 0u);
      StoreBE8(base + static_cast<uint32_t>(frame.sp + 84u), 0u);
      ctx.r3.u64 = tmp;
      ctx.r4.u64 = beg;
      ctx.r5.u64 = static_cast<uint32_t>(end - beg);
      sub_823CD470(ctx, base);
      ctx.r3.u64 = self64;
      ctx.r4.u64 = tmp;
      sub_823CD928(ctx, base);
      ctx.r3.u64 = tmp;
      sub_823D0E80(ctx, base);
      ctx.r3.u64 = self64;
      return;
    }
  }
  if ((flags & 4u) == 0u) {
    const uint32_t v32 = LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(src + 32u)));
    if (v32 != 0u) {
      const uint32_t beg = LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(src + 16u)));
      const uint32_t cur = LoadBE32(base + LoadBE32(base + static_cast<uint32_t>(src + 48u)));
      const uint32_t tmp = static_cast<uint32_t>(frame.sp + 112u);
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 136u), 15u);
      StoreBE32(base + static_cast<uint32_t>(frame.sp + 132u), 0u);
      StoreBE8(base + static_cast<uint32_t>(frame.sp + 116u), 0u);
      ctx.r3.u64 = tmp;
      ctx.r4.u64 = beg;
      ctx.r5.u64 = static_cast<uint32_t>(static_cast<uint32_t>(cur - beg) + v32);
      sub_823CD470(ctx, base);
      ctx.r3.u64 = self64;
      ctx.r4.u64 = tmp;
      sub_823CD928(ctx, base);
      ctx.r3.u64 = tmp;
      sub_823D0E80(ctx, base);
      ctx.r3.u64 = self64;
      return;
    }
  }
  const uint32_t tmp = static_cast<uint32_t>(frame.sp + 144u);
  StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 15u);
  StoreBE8(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 168u), 15u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 164u), 0u);
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 148u), 0u);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = tmp;
  ctx.r5.u64 = 0u;
  ctx.r6.s64 = -1;
  sub_823CD830(ctx, base);
  ctx.r3.u64 = tmp;
  sub_823D0E80(ctx, base);
  ctx.r3.u64 = self64;
}

// sub_82417080 (crackdown2_recomp.92.cpp:4265, 66L, 24c/12u, pure_leaf, )
REX_HOOK_RAW(sub_82417080) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82417080(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const int32_t diff = static_cast<int32_t>(static_cast<uint32_t>(ptr - self) - 16u);
  const int32_t target_idx = diff / 12;
  const uint32_t count = LoadBE16(base + static_cast<uint32_t>(self + 6u));
  if (count != 0u) {
    const uint32_t base_idx = LoadBE16(base + static_cast<uint32_t>(self + 4u));
    uint32_t table = static_cast<uint32_t>(self + 16u + (base_idx * 12u));
    for (uint32_t i = 0u; i < count; ++i, table = static_cast<uint32_t>(table + 4u)) {
      if (static_cast<int32_t>(LoadBE16(base + table)) == target_idx) {
        const uint32_t out_idx = LoadBE16(base + static_cast<uint32_t>(table + 2u));
        ctx.r3.u64 = static_cast<uint32_t>(self + 16u + (out_idx * 12u));
        return;
      }
    }
  }
  ctx.r3.u64 = 0u;
}

// sub_824E7958 (crackdown2_recomp.106.cpp:7117, 130L, 24c/12u, dir, r14+,lr)
REX_HOOK_RAW(sub_824E7958) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_824E7958(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t pos = ctx.r4.u32;
  uint32_t count = ctx.r5.u32;
  const uint32_t other = ctx.r6.u32;
  const uint32_t other_len = ctx.r7.u32;
  if (LoadBE32(base + static_cast<uint32_t>(self + 20u)) < pos) {
    sub_82F15FD0(ctx, base);
  }
  const uint32_t avail = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 20u)) - pos);
  if (avail < count) {
    count = avail;
  }
  const uint32_t cmp_len = (count < other_len) ? count : other_len;
  const uint32_t buf = (LoadBE32(base + static_cast<uint32_t>(self + 24u)) < 16u)
                           ? static_cast<uint32_t>(self + 4u)
                           : LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t p1 = static_cast<uint32_t>(buf + pos);
  if (cmp_len != 0u) {
    const int diff = std::memcmp(base + p1, base + other, cmp_len);
    if (diff != 0) {
      ctx.r3.s64 = diff;
      return;
    }
  }
  if (count < other_len) {
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = (count > other_len) ? 1u : 0u;
}

// sub_825D0668 (crackdown2_recomp.177.cpp:8858, 151L, 24c/16u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_825D0668) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_825D0668(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t pos = ctx.r5.u32;
  const uint32_t req = ctx.r6.u32;
  if (LoadBE32(base + static_cast<uint32_t>(src + 20u)) < pos) {
    sub_82F15FD0(ctx, base);
  }
  uint32_t len = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(src + 20u)) - pos);
  if (req < len) {
    len = req;
  }
  if (self == src) {
    ctx.r3.u64 = self64;
    ctx.r4.u64 = static_cast<uint32_t>(len + pos);
    ctx.r5.s64 = -1;
    sub_825D0598(ctx, base);
    ctx.r3.u64 = self64;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = pos;
    sub_825D0598(ctx, base);
    ctx.r3.u64 = self64;
    return;
  }
  ctx.r3.u64 = self64;
  ctx.r4.u64 = len;
  ctx.r5.u64 = 0u;
  sub_825D08C8(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    const uint32_t src_buf = (LoadBE32(base + static_cast<uint32_t>(src + 24u)) < 8u)
                                 ? static_cast<uint32_t>(src + 4u)
                                 : LoadBE32(base + static_cast<uint32_t>(src + 4u));
    const uint32_t dst_cap = LoadBE32(base + static_cast<uint32_t>(self + 24u));
    const uint32_t dst_buf = (dst_cap < 8u) ? static_cast<uint32_t>(self + 4u)
                                            : LoadBE32(base + static_cast<uint32_t>(self + 4u));
    const uint32_t byte_len = static_cast<uint32_t>(len << 1);
    ctx.r3.u64 = dst_buf;
    ctx.r4.u64 = static_cast<uint32_t>(dst_cap << 1);
    ctx.r5.u64 = static_cast<uint32_t>(src_buf + (pos << 1));
    ctx.r6.u64 = byte_len;
    sub_82F17BE0(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 20u), len);
    const uint32_t dst_end_base = (LoadBE32(base + static_cast<uint32_t>(self + 24u)) < 8u)
                                      ? static_cast<uint32_t>(self + 4u)
                                      : LoadBE32(base + static_cast<uint32_t>(self + 4u));
    StoreBE16(base + static_cast<uint32_t>(dst_end_base + byte_len), 0u);
  }
  ctx.r3.u64 = self64;
}

// sub_8269E688 (crackdown2_recomp.145.cpp:10971, 140L, 24c/7u, pure_leaf, )
REX_HOOK_RAW(sub_8269E688) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8269E688(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t mode = LoadBE8(base + static_cast<uint32_t>(self + 528u));
  const uint32_t arg = ctx.r4.u32 & 0xFFu;
  switch (mode) {
    case 2u:
      ctx.r3.u64 = (arg == 0u) ? 1u : 0u;
      return;
    case 4u:
      ctx.r3.u64 = (arg <= 1u) ? 1u : 0u;
      return;
    case 6u:
      if (arg <= 1u) {
        ctx.r3.u64 = 1u;
      } else if (arg == 2u || arg == 3u) {
        ctx.r3.u64 = (LoadBE8(base + static_cast<uint32_t>(self + 1092u)) != 0u) ? 1u : 0u;
      } else {
        ctx.r3.u64 = 0u;
      }
      return;
    case 8u:
      ctx.r3.u64 = (arg <= 3u) ? 1u : 0u;
      return;
    default:
      ctx.r3.u64 = 0u;
      return;
  }
}

// sub_828911D0 (crackdown2_recomp.157.cpp:15764, 89L, 24c/6u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_828911D0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828911D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + static_cast<uint32_t>(self + 52u)) != 0u) {
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), self);
  StoreBE8(base + static_cast<uint32_t>(self + 52u), 1u);
  constexpr uint32_t kG1 = 0x832AE758u;
  constexpr uint32_t kG2 = 0x83A023C8u;
  ctx.r3.u64 = static_cast<uint32_t>(kG1 + 28u);
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82904988(ctx, base);
  StoreBE8(base + static_cast<uint32_t>(kG1 + 24u), 1u);
  uint32_t cur = static_cast<uint32_t>(kG2 + 8u);
  constexpr uint32_t kLimit = static_cast<uint32_t>(kG2 + 664u);
  do {
    uint32_t it = LoadBE32(base + static_cast<uint32_t>(cur - 4u));
    const uint32_t end = LoadBE32(base + cur);
    while (it != end) {
      const uint32_t item = LoadBE32(base + it);
      StoreBE8(base + static_cast<uint32_t>(item + 21u), 0u);
      it = static_cast<uint32_t>(it + 4u);
    }
    cur = static_cast<uint32_t>(cur + 16u);
  } while (static_cast<int32_t>(cur) < static_cast<int32_t>(kLimit));
}

// sub_828B2F78 (crackdown2_recomp.214.cpp:16514, 149L, 24c/7u, dir, r14+,lr)
REX_HOOK_RAW(sub_828B2F78) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828B2F78(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kObjPtr = 0x838016BCu;
  constexpr uint32_t kCmdTable = 0x83091F38u;
  constexpr uint32_t kVecAddr = 0x83A05808u;
  uint32_t obj = LoadBE32(base + kObjPtr);
  const int32_t state = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(obj + 336u)));
  if (state == 0) {
    return;
  }
  if (LoadBE8(base + static_cast<uint32_t>(obj + 24u)) == 0u) {
    if (LoadBE8(base + static_cast<uint32_t>(obj + 333u)) == 0u) {
      StoreBE8(base + static_cast<uint32_t>(obj + 335u), 1u);
    }
    return;
  }
  if (LoadBE8(base + static_cast<uint32_t>(obj + 333u)) != 0u) {
    return;
  }
  const uint32_t cmd = LoadBE32(base + static_cast<uint32_t>(kCmdTable + (static_cast<uint32_t>(state) << 2)));
  uint64_t arg = static_cast<uint64_t>(-1LL);
  if (static_cast<int32_t>(cmd) == 2) {
    const uint32_t vec_beg = LoadBE32(base + static_cast<uint32_t>(kVecAddr + 4u));
    const uint32_t vec_end = LoadBE32(base + static_cast<uint32_t>(kVecAddr + 8u));
    if ((static_cast<uint32_t>(vec_end - vec_beg) & 0xFFFFFFFCu) != 0u) {
      const uint32_t top = LoadBE32(base + static_cast<uint32_t>(vec_end - 4u));
      if (top != 0u) {
        arg = LoadBE32(base + static_cast<uint32_t>(top + 8u));
      }
    }
  }
  if (static_cast<int32_t>(cmd) != 6) {
    ctx.r3.u64 = cmd;
    ctx.r4.u64 = arg;
    sub_82902200(ctx, base);
  }
  ctx.r3.u64 = 1u;
  sub_82819C70(ctx, base);
  obj = LoadBE32(base + kObjPtr);
  StoreBE32(base + static_cast<uint32_t>(obj + 40u), 0u);
  StoreBE32(base + static_cast<uint32_t>(obj + 36u), 8u);
  StoreBE32(base + static_cast<uint32_t>(obj + 4u), 7u);
  StoreBE8(base + static_cast<uint32_t>(obj + 333u), 1u);
  StoreBE32(base + static_cast<uint32_t>(obj + 336u), 0u);
}

// sub_828F3040 (crackdown2_recomp.241.cpp:15384, 132L, 24c/24u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_828F3040) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828F3040(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const int32_t diff = static_cast<int32_t>(
      LoadBE32(base + static_cast<uint32_t>(self + 52u)) -
      LoadBE32(base + static_cast<uint32_t>(self + 48u)));
  const uint32_t idx = static_cast<uint32_t>(diff >> 2);
  ctx.r3.u64 = 844u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), obj);
  if (obj != 0u) {
    StoreBE32(base + obj, 0x8216A7A0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 4u), idx);
    StoreBE32(base + static_cast<uint32_t>(obj + 8u), a6);
    StoreBE32(base + static_cast<uint32_t>(obj + 12u), a4);
    StoreBE8(base + static_cast<uint32_t>(obj + 16u), 1u);
    StoreBE8(base + static_cast<uint32_t>(obj + 17u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 18u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 19u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 20u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 24u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 28u), a5);
    StoreBE32(base + static_cast<uint32_t>(obj + 32u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 36u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 44u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 48u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 52u), 0u);
    StoreBE32(base + static_cast<uint32_t>(obj + 56u), 1u);
    StoreBE8(base + static_cast<uint32_t>(obj + 68u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 69u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 70u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 71u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 72u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 713u), 0u);
    StoreBE8(base + static_cast<uint32_t>(obj + 714u), 0u);
  }
  if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 28u))) < 0) {
    StoreBE32(base + static_cast<uint32_t>(self + 28u), idx);
  }
  ctx.r3.u64 = static_cast<uint32_t>(self + 44u);
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82904988(ctx, base);
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 80u));
}

// sub_828FB780 (crackdown2_recomp.28.cpp:16635, 70L, 24c/24u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_828FB780) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828FB780(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  StoreBE32(base + self, 0x8216B0E8u);
  if (static_cast<int32_t>(handle) != -1) {
    ctx.r3.u64 = handle;
    sub_82954E58(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 20u), 0xFFFFFFFFu);
  }
  const uint32_t str = static_cast<uint32_t>(self + 56u);
  if (LoadBE32(base + static_cast<uint32_t>(str + 24u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(str + 4u));
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(str + 20u), 0u);
  StoreBE32(base + static_cast<uint32_t>(str + 24u), 7u);
  StoreBE16(base + static_cast<uint32_t>(str + 4u), 0u);
}

// sub_82910AA0 (crackdown2_recomp.19.cpp:15865, 94L, 24c/6u, dir, r14+,lr,imp:2)
REX_HOOK_RAW(sub_82910AA0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82910AA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 140u), item);
  if (item == 0u) {
    return;
  }
  ctx.r3.u64 = self;
  __imp__RtlEnterCriticalSection(ctx, base);
  const uint32_t vec = static_cast<uint32_t>(self + 28u);
  const uint32_t beg = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  const uint32_t cap = (beg == 0u)
                           ? 0u
                           : static_cast<uint32_t>(
                                 static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(vec + 12u)) - beg) >> 2);
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(vec + 8u));
  const uint32_t sz = static_cast<uint32_t>(static_cast<int32_t>(end - beg) >> 2);
  if (sz < cap) {
    StoreBE32(base + end, item);
    StoreBE32(base + static_cast<uint32_t>(vec + 8u), static_cast<uint32_t>(end + 4u));
  } else {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = end;
    ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 140u);
    sub_827A52E0(ctx, base);
  }
  ctx.r3.u64 = self;
  __imp__RtlLeaveCriticalSection(ctx, base);
}

// sub_829392B0 (crackdown2_recomp.100.cpp:17816, 70L, 24c/11u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_829392B0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829392B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint64_t r5_in = ctx.r5.u64;
  uint32_t slot;
  if (idx > 0) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    slot = static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 3) - 8u);
  } else {
    ctx.r3.u64 = self;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(slot + 4u));
  ctx.r4.u64 = r5_in;
  sub_8294B7A0(ctx, base);
  const uint32_t src = ctx.r3.u32;
  const uint32_t dst = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), LoadBE32(base + static_cast<uint32_t>(src + 4u)));
  StoreBE32(base + static_cast<uint32_t>(self + 8u),
            static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 8u)) + 8u));
}

// sub_829B6EF8 (crackdown2_recomp.56.cpp:19507, 44L, 24c/2u, dir, r14+,lr)
REX_HOOK_RAW(sub_829B6EF8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829B6EF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t out_ptr = ctx.r4.u32;
  sub_82983E08(ctx, base);
  if (ctx.r3.s32 >= 0 && LoadBE32(base + out_ptr) == 3u) {
    StoreBE32(base + out_ptr, 2u);
  }
}

// sub_829E5210 (crackdown2_recomp.2.cpp:18405, 84L, 24c/12u, dir, r14+,lr,hc:5)
REX_HOOK_RAW(sub_829E5210) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829E5210(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint64_t arg64 = ctx.r4.u64;
  ctx.r3.u64 = 116u;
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
  ctx.r4.u64 = arg64;
  sub_829E46F8(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.u64 = obj;
    sub_82580578(ctx, base);
    ctx.r3.u64 = obj;
    sub_829E4398(ctx, base);
    ctx.r3.s64 = -1;
    return;
  }
  ctx.r3.u64 = self64;
  ctx.r4.u64 = obj;
  sub_829E4E60(ctx, base);
}

// sub_829E9A00 (crackdown2_recomp.246.cpp:19454, 108L, 24c/20u, dir, r14+,lr,hc:3)
REX_HOOK_RAW(sub_829E9A00) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829E9A00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  uint32_t write_idx = 0u;
  if (LoadBE32(base + static_cast<uint32_t>(self + 12u)) != 0u) {
    uint32_t read_idx = 0u;
    do {
      const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 24u));
      const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(arr + (read_idx << 2)));
      if ((LoadBE32(base + elem) & 0xFFF00000u) == 0u) {
        ctx.r3.u64 = elem;
        sub_82580578(ctx, base);
        ctx.r3.u64 = elem;
        sub_829E4398(ctx, base);
      } else {
        StoreBE32(base + static_cast<uint32_t>(arr + (write_idx << 2)), elem);
        ++write_idx;
      }
      ++read_idx;
    } while (read_idx < LoadBE32(base + static_cast<uint32_t>(self + 12u)));
  }
  const uint32_t cur_count = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  if (write_idx == cur_count) {
    ctx.r3.u64 = 1u;
    return;
  }
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 24u));
  ctx.r3.u64 = static_cast<uint32_t>(arr + (write_idx << 2));
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = static_cast<uint32_t>(static_cast<uint32_t>(cur_count - write_idx) << 2);
  sub_82F21F60(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), write_idx);
  ctx.r3.u64 = 0u;
}

// sub_82A2B8A0 (crackdown2_recomp.66.cpp:19750, 19L, 24c/5u, tailcall_only, tail,hc:1)
REX_HOOK_RAW(sub_82A2B8A0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A2B8A0(ctx, base);
    return;
  }
  if (ctx.r3.u32 == 0u || ctx.r4.u32 == 0u) {
    return;
  }
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.s64 = 612433920;
  sub_8264DEF8(ctx, base);
}

// sub_82A6EA60 (crackdown2_recomp.152.cpp:20707, 47L, 24c/17u, pure_leaf, )
REX_HOOK_RAW(sub_82A6EA60) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A6EA60(ctx, base);
    return;
  }
  const uint32_t val = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u));
  if ((val & 0x40u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t tag = (val >> 7) & 0x7Fu;
  ctx.r3.u64 = ((tag >= 21u && tag <= 24u) || (tag >= 59u && tag <= 66u)) ? 1u : 0u;
}

// sub_82A823B8 (crackdown2_recomp.248.cpp:20572, 59L, 24c/16u, tailcall_only, tail)
REX_HOOK_RAW(sub_82A823B8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A823B8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + self);
  while (node != 0u) {
    const uint32_t flags = LoadBE32(base + node);
    if ((flags & 0x40000000u) != 0u && (flags & 0x0FFFE000u) == 0u) {
      ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(node + 12u));
      return;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  const uint32_t page = LoadBE32(base + (self & 0xFFFFF000u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(page + 148u));
  ctx.r4.u64 = 4800u;
  sub_82A5BF70(ctx, base);
}

// sub_82A8E888 (crackdown2_recomp.141.cpp:21735, 63L, 24c/7u, dir, r14+,lr,hc:1)
REX_HOOK_RAW(sub_82A8E888) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A8E888(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t desc = ctx.r4.u32;
  const uint32_t raw = LoadBE32(base + static_cast<uint32_t>(desc + 16u));
  uint32_t size = raw & 0xFFFFu;
  if ((raw & 0x70000u) != 0u) {
    uint32_t align = (LoadBE32(base + static_cast<uint32_t>(desc + 8u)) >> 1) & 0xFu;
    align &= ~static_cast<uint32_t>(align - 1u);
    uint32_t lz = 32u;
    if ((align & 8u) != 0u) {
      lz = 28u;
    } else if ((align & 4u) != 0u) {
      lz = 29u;
    } else if ((align & 2u) != 0u) {
      lz = 30u;
    } else if ((align & 1u) != 0u) {
      lz = 31u;
    }
    size = static_cast<uint32_t>(size - lz + 31u);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = size;
  sub_82A8E1E8(ctx, base);
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 688u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(arr + (ctx.r3.u32 << 2)));
}

// sub_82B33580 (crackdown2_recomp.195.cpp:21776, 105L, 24c/10u, dir, r14+,lr,hc:2)
REX_HOOK_RAW(sub_82B33580) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B33580(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t r28 = ctx.r3.u32;
  const uint32_t r30 = ctx.r4.u32;
  ctx.r4.u64 = 112u;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 1u;
  sub_82A6ED98(ctx, base);
  const uint32_t r29 = ctx.r3.u32;
  ctx.r3.u64 = r28;
  ctx.r4.u64 = static_cast<uint32_t>(r29 + 4u);
  ctx.r5.u64 = 35u;
  sub_82A774D8(ctx, base);
  const uint32_t r31 = static_cast<uint32_t>(ctx.r3.u32 + 4u);
  ctx.r3.u64 = r31;
  ctx.r4.u64 = r28;
  ctx.r5.u64 = r30;
  ctx.r6.u64 = 112u;
  ctx.r7.u64 = 0u;
  ctx.r8.u64 = 1u;
  sub_82B32E58(ctx, base);
  const uint32_t base_ptr = r31 & 0xFFFFFFFEu;
  const uint32_t node = static_cast<uint32_t>(base_ptr + 36u);
  const uint32_t next = LoadBE32(base + static_cast<uint32_t>(r30 + 16u));
  const uint32_t sent = static_cast<uint32_t>(r30 + 16u - 36u);
  StoreBE32(base + node, next);
  const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(r30 + 16u)) & 0xFFFFFFFEu;
  StoreBE32(base + prev, base_ptr);
  StoreBE32(base + static_cast<uint32_t>(node + 4u), sent | 1u);
  StoreBE32(base + static_cast<uint32_t>(r30 + 16u), static_cast<uint32_t>(node + 4u));
  StoreBE32(base + static_cast<uint32_t>(r31 + 8u),
            LoadBE32(base + static_cast<uint32_t>(r31 + 8u)) | 0x00800000u);
  const uint32_t out_ptr = LoadBE32(base + static_cast<uint32_t>(r28 + 104u));
  StoreBE32(base + out_ptr, r31);
  StoreBE32(base + static_cast<uint32_t>(r28 + 104u), static_cast<uint32_t>(r29 + r31 - 4u));
  ctx.r3.u64 = r31;
}

// sub_82B34BF8 (crackdown2_recomp.89.cpp:22404, 36L, 24c/15u, pure_leaf, )
REX_HOOK_RAW(sub_82B34BF8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B34BF8(ctx, base);
    return;
  }
  uint32_t node = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  for (;;) {
    const uint32_t p = LoadBE32(base + static_cast<uint32_t>((node & 0xFFFFFFFEu) + 36u));
    if ((p & 1u) != 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    node = static_cast<uint32_t>((p & 0xFFFFFFFEu) - 40u);
    if (node == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    if (node == target) {
      ctx.r3.u64 = 1u;
      return;
    }
  }
}

// sub_82B3B010 (crackdown2_recomp.247.cpp:20732, 132L, 24c/14u, dir, r14+,lr)
REX_HOOK_RAW(sub_82B3B010) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B3B010(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t r28 = ctx.r3.u32;
  const uint32_t r31 = ctx.r4.u32;
  const uint32_t r30 = ctx.r5.u32;
  const uint64_t r29 = ctx.r6.u64;
  if (LoadBE32(base + static_cast<uint32_t>(r31 + 28u)) != LoadBE32(base + static_cast<uint32_t>(r30 + 28u))) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = r30;
  sub_82A9C260(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = r31;
  sub_82A9C260(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.u64 = 1u;
    return;
  }
  bool ancestor = false;
  if ((static_cast<uint32_t>(r29) & 0xFFu) != 0u) {
    ctx.r3.u64 = r30;
    ctx.r4.u64 = r31;
    sub_82AA5898(ctx, base);
    ancestor = (ctx.r3.u32 & 0xFFu) != 0u;
  } else {
    uint32_t node = r30;
    for (;;) {
      const uint32_t p = LoadBE32(base + static_cast<uint32_t>((node & 0xFFFFFFFEu) + 36u));
      if ((p & 1u) != 0u) {
        break;
      }
      node = static_cast<uint32_t>((p & 0xFFFFFFFEu) - 40u);
      if (node == 0u) {
        break;
      }
      if (node == r31) {
        ancestor = true;
        break;
      }
    }
  }
  if (ancestor) {
    ctx.r3.u64 = 1u;
    return;
  }
  ctx.r3.u64 = r28;
  ctx.r4.u64 = r31;
  ctx.r5.u64 = r30;
  ctx.r6.u64 = 1u;
  ctx.r7.u64 = r29;
  sub_82B3A8E0(ctx, base);
}

// sub_82BA8DD8 (crackdown2_recomp.129.cpp:23663, 7L, 24c/6u, pure_leaf, tiny)
REX_HOOK_RAW(sub_82BA8DD8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82BA8DD8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 8u));
}

// sub_82BD2338 (crackdown2_recomp.6.cpp:22750, 85L, 24c/19u, dir, r14+,lr,i64,hc:1)
REX_HOOK_RAW(sub_82BD2338) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82BD2338(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint64_t val = ctx.r5.u64;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(self + 72u)));
  if (count > 0) {
    uint32_t entry = LoadBE32(base + static_cast<uint32_t>(self + 68u));
    for (int32_t i = 0; i < count; ++i, entry = static_cast<uint32_t>(entry + 16u)) {
      if (LoadBE32(base + entry) == key) {
        return;
      }
    }
  }
  const uint32_t arr = static_cast<uint32_t>(self + 68u);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(arr + 8u)) & 0x3FFFFFFFu;
  const uint32_t sz = LoadBE32(base + static_cast<uint32_t>(arr + 4u));
  if (sz == cap) {
    ctx.r3.u64 = arr;
    ctx.r4.u64 = 16u;
    sub_82BA4B18(ctx, base);
  }
  const uint32_t cur_sz = LoadBE32(base + static_cast<uint32_t>(arr + 4u));
  const uint32_t data = LoadBE32(base + arr);
  const uint32_t slot = static_cast<uint32_t>(data + (cur_sz << 4));
  StoreBE32(base + static_cast<uint32_t>(arr + 4u), static_cast<uint32_t>(cur_sz + 1u));
  StoreBE64(base + static_cast<uint32_t>(slot + 8u), val);
  StoreBE32(base + slot, key);
}

// sub_82BFEC28 (crackdown2_recomp.230.cpp:24106, 17L, 24c/8u, tailcall_only, fp,tail)
REX_HOOK_RAW(sub_82BFEC28) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82BFEC28(ctx, base);
    return;
  }
  ctx.fpscr.DisableFlushMode();
  const uint32_t self = ctx.r3.u32;
  const float a = LoadBEF32(base + static_cast<uint32_t>(self + 92u));
  const float b = LoadBEF32(base + static_cast<uint32_t>(self + 88u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 48u));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(static_cast<double>(a) + static_cast<double>(b)));
  sub_82BD3530(ctx, base);
}

// sub_82DA97D0 (crackdown2_recomp.183.cpp:28182, 53L, 24c/12u, pure_leaf, )
REX_HOOK_RAW(sub_82DA97D0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DA97D0(ctx, base);
    return;
  }
  const uint32_t tbl = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t row_off = (idx >> 7) & 0x1FEu;
  const uint32_t low = idx & 0xFFFFu;
  const uint32_t val = LoadBE16(base + static_cast<uint32_t>(tbl + row_off));
  if (val == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  if (val == 1u) {
    ctx.r3.u64 = 1u;
    return;
  }
  const uint32_t sub_idx = (low >> 4) & 0xFu;
  const uint32_t bit = low & 0xFu;
  const uint32_t word_off = static_cast<uint32_t>((sub_idx + val) << 1);
  const uint32_t word = LoadBE16(base + static_cast<uint32_t>(tbl + word_off));
  ctx.r3.u64 = ((word & (1u << bit)) != 0u) ? 1u : 0u;
}

// sub_82DAD020 (crackdown2_recomp.46.cpp:28724, 136L, 24c/19u, dir, lr,fp)
REX_HOOK_RAW(sub_82DAD020) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DAD020(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  ctx.fpscr.DisableFlushMode();
  const uint32_t m = ctx.r3.u32;
  const uint32_t out = ctx.r4.u32;
  for (uint32_t i = 0u; i < 6u; ++i) {
    const float v = LoadBEF32(base + static_cast<uint32_t>(m + (i << 2)));
    StoreBEF32(base + static_cast<uint32_t>(frame.sp + 80u + (i << 2)), v);
    StoreBEF32(base + static_cast<uint32_t>(frame.sp + 112u + (i << 2)), v);
  }
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 112u);
  sub_82DACD78(ctx, base);
  ctx.fpscr.DisableFlushMode();
  const uint32_t pt = ctx.r5.u32;
  const float m0 = LoadBEF32(base + static_cast<uint32_t>(frame.sp + 80u));
  const float m1 = LoadBEF32(base + static_cast<uint32_t>(frame.sp + 84u));
  const float m2 = LoadBEF32(base + static_cast<uint32_t>(frame.sp + 88u));
  const float m3 = LoadBEF32(base + static_cast<uint32_t>(frame.sp + 92u));
  const float m4 = LoadBEF32(base + static_cast<uint32_t>(frame.sp + 96u));
  const float m5 = LoadBEF32(base + static_cast<uint32_t>(frame.sp + 100u));
  const float py0 = LoadBEF32(base + static_cast<uint32_t>(pt + 4u));
  const float px0 = LoadBEF32(base + pt);
  const float t0 = static_cast<float>(static_cast<double>(py0) * static_cast<double>(m1));
  const float t1 = static_cast<float>(std::fma(static_cast<double>(px0), static_cast<double>(m0), static_cast<double>(t0)));
  StoreBEF32(base + out, static_cast<float>(static_cast<double>(t1) + static_cast<double>(m2)));
  const float py1 = LoadBEF32(base + static_cast<uint32_t>(pt + 4u));
  const float px1 = LoadBEF32(base + pt);
  const float t2 = static_cast<float>(static_cast<double>(px1) * static_cast<double>(m3));
  const float t3 = static_cast<float>(std::fma(static_cast<double>(py1), static_cast<double>(m4), static_cast<double>(t2)));
  StoreBEF32(base + static_cast<uint32_t>(out + 4u),
             static_cast<float>(static_cast<double>(t3) + static_cast<double>(m5)));
}

// sub_82E06B80 (crackdown2_recomp.14.cpp:30911, 39L, 24c/12u, dir, lr,hc:1)
REX_HOOK_RAW(sub_82E06B80) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E06B80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t val = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u));
  if (val != 0u) {
    sub_82E06AD0(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      val = static_cast<uint32_t>(val - 1u);
    }
  }
  ctx.r3.u64 = val;
}

// sub_82E224F0 (crackdown2_recomp.126.cpp:28717, 56L, 24c/1u, dir, r14+,lr)
REX_HOOK_RAW(sub_82E224F0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E224F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t tree = static_cast<uint32_t>(self + 12u);
  const uint64_t r4_in = ctx.r4.u64;
  ctx.r3.u64 = tree;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  ctx.r6.u64 = r4_in;
  ctx.r7.u64 = 0x82E1BC20u;
  sub_82E1BC48(ctx, base);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = tree;
  ctx.r5.u64 = r4_in;
  sub_82E20420(ctx, base);
}

// sub_82E24E38 (crackdown2_recomp.244.cpp:28860, 85L, 24c/8u, dir, r14+,lr)
REX_HOOK_RAW(sub_82E24E38) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E24E38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  uint32_t diff;
  if ((ctx.r5.u32 & 0xFFu) != 0u) {
    diff = static_cast<uint32_t>(LoadBE32(base + b) - LoadBE32(base + a));
  } else {
    const uint32_t pa = LoadBE32(base + a);
    if (LoadBE32(base + static_cast<uint32_t>(pa + 4u)) == 0u) {
      ctx.r3.u64 = pa;
      sub_8235ADC0(ctx, base);
    }
    const uint32_t pb = LoadBE32(base + b);
    if (LoadBE32(base + static_cast<uint32_t>(pb + 4u)) == 0u) {
      ctx.r3.u64 = pb;
      sub_8235ADC0(ctx, base);
    }
    const uint32_t pb2 = LoadBE32(base + b);
    const uint32_t pa2 = LoadBE32(base + a);
    diff = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(pb2 + 4u)) -
                                 LoadBE32(base + static_cast<uint32_t>(pa2 + 4u)));
  }
  ctx.r3.u64 = (diff == 0u) ? 1u : 0u;
}

// sub_82E3A6C8 (crackdown2_recomp.19.cpp:26932, 174L, 24c/14u, dir, r14+,lr,s:12,hc:2)
REX_HOOK_RAW(sub_82E3A6C8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E3A6C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t bucket_idx = ctx.r4.u32;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 76u));
  if (node != 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 76u), LoadBE32(base + node));
    StoreBE32(base + node, 0u);
    StoreBE32(base + static_cast<uint32_t>(self + 84u),
              static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 84u)) - 1u));
  } else {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 92u));
    ctx.r4.u64 = 64u;
    ctx.r5.u64 = 0u;
    sub_82D983F8(ctx, base);
    node = ctx.r3.u32;
    if (node == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    StoreBE32(base + static_cast<uint32_t>(node + 8u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 12u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 16u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 20u), 0u);
    StoreBE16(base + static_cast<uint32_t>(node + 24u), 0u);
    StoreBE8(base + static_cast<uint32_t>(node + 26u), 0u);
    StoreBE8(base + static_cast<uint32_t>(node + 27u), 0xFFu);
    StoreBE8(base + static_cast<uint32_t>(node + 28u), 0u);
    StoreBE8(base + static_cast<uint32_t>(node + 29u), 0u);
    StoreBE8(base + static_cast<uint32_t>(node + 40u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 32u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 36u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 48u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 52u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 56u), 0u);
    StoreBE32(base + node, 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 4u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 12u), 0u);
    StoreBE32(base + static_cast<uint32_t>(node + 60u), 0u);
  }
  const uint32_t bucket = static_cast<uint32_t>(self + static_cast<uint32_t>(bucket_idx * 12u));
  const uint32_t cur = LoadBE32(base + static_cast<uint32_t>(bucket + 4u));
  if (cur == 0u) {
    StoreBE32(base + node, LoadBE32(base + bucket));
    StoreBE32(base + bucket, node);
  } else {
    StoreBE32(base + node, LoadBE32(base + cur));
    StoreBE32(base + cur, node);
  }
  StoreBE32(base + static_cast<uint32_t>(bucket + 4u), node);
  if (LoadBE32(base + node) == 0u) {
    StoreBE32(base + static_cast<uint32_t>(bucket + 8u), node);
  }
  StoreBE32(base + static_cast<uint32_t>(node + 60u), LoadBE32(base + static_cast<uint32_t>(self + 80u)));
  StoreBE32(base + static_cast<uint32_t>(self + 72u),
            static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 72u)) + 1u));
  ctx.r3.u64 = node;
}

// sub_82E94E90 (crackdown2_recomp.43.cpp:31619, 58L, 24c/5u, dir, r14+,lr)
REX_HOOK_RAW(sub_82E94E90) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E94E90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t chunk = (count >> 8) & 0xFFFFFFu;
  if (chunk >= cap) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = chunk;
    sub_82E93078(ctx, base);
  }
  const uint32_t table = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  const uint32_t count2 = LoadBE32(base + self);
  const uint32_t slot_ptr = LoadBE32(base + static_cast<uint32_t>(table + (chunk << 2)));
  const uint32_t elem_off = (count2 & 0xFFu) << 2;
  StoreBE32(base + static_cast<uint32_t>(slot_ptr + elem_off), LoadBE32(base + src));
  StoreBE32(base + self, static_cast<uint32_t>(LoadBE32(base + self) + 1u));
}

// sub_82F06F68 (crackdown2_recomp.125.cpp:32968, 48L, 24c/22u, dir, r14+,lr)
REX_HOOK_RAW(sub_82F06F68) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82F06F68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), self);
  StoreBE32(base + self, 0x820D5BA0u);
  sub_82F06D00(ctx, base);
  const uint32_t node = LoadBE32(base + static_cast<uint32_t>(ctx.r3.u32 + 4u));
  ctx.r4.u64 = LoadBE32(base + node);
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82F04668(ctx, base);
  ctx.r3.u64 = self64;
}

// ===== Wave 18 Part 3 (48 hooks) =====

// sub_82236CB8 (crackdown2_recomp.135.cpp:536, 61L, 23c/14u)
REX_HOOK_RAW(sub_82236CB8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82236CB8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t key = ctx.r4.s32;
  uint32_t idx;
  if (static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 376u))) == key) {
    idx = 0u;
  } else if (static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 584u))) == key) {
    idx = 1u;
  } else if (static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 792u))) == key) {
    idx = 2u;
  } else if (static_cast<int16_t>(LoadBE16(base + static_cast<uint32_t>(self + 1000u))) == key) {
    idx = 3u;
  } else {
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(self + idx * 208u + 192u);
  sub_8229FB10(ctx, base);
  return;
}

// sub_822C5020 (crackdown2_recomp.10.cpp:1435, 97L, 23c/21u)
REX_HOOK_RAW(sub_822C5020) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_822C5020(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(self + 32u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(self + 36u));
  while (cur != end) {
    if (LoadBE32(base + cur) == target) {
      break;
    }
    cur = static_cast<uint32_t>(cur + 4u);
  }
  if (cur == end) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t cur_end = LoadBE32(base + static_cast<uint32_t>(self + 36u));
  const uint32_t src = static_cast<uint32_t>(cur + 4u);
  const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(cur_end - src), 2));
  if (count > 0) {
    const uint32_t bytes = static_cast<uint32_t>(count) << 2;
    ctx.r3.u64 = cur;
    ctx.r4.u64 = bytes;
    ctx.r5.u64 = src;
    ctx.r6.u64 = bytes;
    sub_82F17B20(ctx, base);
  }
  const uint32_t vec_end_addr = static_cast<uint32_t>(self + 36u);
  StoreBE32(base + vec_end_addr, static_cast<uint32_t>(LoadBE32(base + vec_end_addr) - 4u));
  StoreBE8(base + static_cast<uint32_t>(self + 24u), 1u);
  ctx.r3.u64 = 1u;
  return;
}

// sub_823A0FE8 (crackdown2_recomp.205.cpp:3986, 97L, 23c/23u)
REX_HOOK_RAW(sub_823A0FE8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_823A0FE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint8_t flags = LoadBE8(base + static_cast<uint32_t>(self + 30u));
  if ((flags & 0x40u) == 0u) {
    StoreBE16(base + static_cast<uint32_t>(self + 28u), 0u);
    return;
  }
  constexpr uint32_t kState = 0x838280ACu;
  constexpr uint32_t kField8 = 0x82580578u;
  constexpr uint32_t kField12 = 0x821EEC10u;
  if (LoadBE32(base + static_cast<uint32_t>(self + 4u)) != kState) {
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint8_t new_flags = LoadBE8(base + static_cast<uint32_t>(self + 30u));
    StoreBE32(base + static_cast<uint32_t>(self + 4u), kState);
    StoreBE32(base + static_cast<uint32_t>(self + 8u), kField8);
    StoreBE32(base + static_cast<uint32_t>(self + 12u), kField12);
    StoreBE8(base + static_cast<uint32_t>(self + 30u), static_cast<uint8_t>(new_flags & 0xBFu));
  }
  const uint32_t vtable = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vtable + 80u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  return;
}

// sub_823E9738 (crackdown2_recomp.221.cpp:4397, 69L, 23c/21u)
REX_HOOK_RAW(sub_823E9738) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_823E9738(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = static_cast<uint32_t>(self + 1512u);
  StoreBE32(base + static_cast<uint32_t>(ctx.r1.u32 - 16u), 0x82155680u);
  if (LoadBE32(base + static_cast<uint32_t>(self + 1524u)) != 0u) {
    const uint32_t next = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    StoreBE32(base + static_cast<uint32_t>(next + 4u), prev);
    const uint32_t prev2 = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    const uint32_t next2 = LoadBE32(base + static_cast<uint32_t>(node + 8u));
    StoreBE32(base + static_cast<uint32_t>(prev2 + 8u), next2);
  }
  StoreBE32(base + static_cast<uint32_t>(node + 12u), 0u);
  StoreBE8(base + static_cast<uint32_t>(self + 1563u), 0u);
  return;
}

// sub_8265D240 (crackdown2_recomp.238.cpp:10602, 86L, 23c/23u)
REX_HOOK_RAW(sub_8265D240) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8265D240(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t src = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  ctx.r3.u64 = dst;
  ctx.r4.u64 = LoadBE32(base + src);
  sub_8291DB40(ctx, base);
  ctx.r3.u64 = dst;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  sub_8291D740(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(dst + 11992u), LoadBE32(base + static_cast<uint32_t>(src + 8u)));
  const uint64_t flags = LoadBE64(base + static_cast<uint32_t>(dst + 16u));
  StoreBE64(base + static_cast<uint32_t>(dst + 16u), flags | 0x80000ULL);
  uint32_t p = LoadBE32(base + src);
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_82917D10(ctx, base);
  }
  p = LoadBE32(base + static_cast<uint32_t>(src + 4u));
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_82917D10(ctx, base);
  }
  p = LoadBE32(base + static_cast<uint32_t>(src + 8u));
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_82917D10(ctx, base);
  }
  return;
}

// sub_82763290 (crackdown2_recomp.89.cpp:13611, 167L, 23c/11u)
REX_HOOK_RAW(sub_82763290) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82763290(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t self = ctx.r3.u32;
  const int32_t time_val = ctx.r4.s32;
  const int32_t key = ctx.r5.s32;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(self + 12u));
  uint8_t grew = 0u;
  uint8_t found = 0u;
  while (node != 0u) {
    const uint32_t payload = static_cast<uint32_t>(node + 8u);
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
    const int32_t node_time = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(payload + 4u)));
    const int32_t delta = static_cast<int32_t>(static_cast<uint32_t>(time_val) - static_cast<uint32_t>(node_time));
    if (delta >= 61) {
      const uint32_t cnt = LoadBE32(base + payload);
      const uint32_t total = LoadBE32(base + static_cast<uint32_t>(self + 24u));
      StoreBE32(base + static_cast<uint32_t>(self + 24u), static_cast<uint32_t>(total - cnt));
      ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
      ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(payload + 12u));
      sub_82763548(ctx, base);
    } else if (time_val == node_time &&
               static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(payload + 8u))) == key) {
      const uint32_t total = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 24u)) + 1u);
      StoreBE32(base + static_cast<uint32_t>(self + 24u), total);
      StoreBE32(base + payload, static_cast<uint32_t>(LoadBE32(base + payload) + 1u));
      const uint32_t new_total = LoadBE32(base + static_cast<uint32_t>(self + 24u));
      const uint32_t max_total = LoadBE32(base + static_cast<uint32_t>(self + 28u));
      if (new_total > max_total) {
        StoreBE32(base + static_cast<uint32_t>(self + 28u), new_total);
        grew = 1u;
      }
      found = 1u;
    }
  }
  if (found != 0u) {
    ctx.r3.u64 = grew;
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
  sub_82815790(ctx, base);
  const uint32_t entry = ctx.r3.u32;
  if (entry != 0u) {
    StoreBE32(base + static_cast<uint32_t>(entry + 4u), static_cast<uint32_t>(time_val));
    StoreBE32(base + entry, 1u);
    StoreBE32(base + static_cast<uint32_t>(entry + 8u), static_cast<uint32_t>(key));
    StoreBE32(base + static_cast<uint32_t>(entry + 12u), LoadBE32(base + static_cast<uint32_t>(self + 12u)));
    const uint32_t max_total = LoadBE32(base + static_cast<uint32_t>(self + 28u));
    const uint32_t total = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 24u)) + 1u);
    StoreBE32(base + static_cast<uint32_t>(self + 24u), total);
    if (total > max_total) {
      StoreBE32(base + static_cast<uint32_t>(self + 28u), total);
      ctx.r3.u64 = 1u;
      return;
    }
  }
  ctx.r3.u64 = 0u;
  return;
}

// sub_827A5538 (crackdown2_recomp.154.cpp:13666, 85L, 23c/9u)
REX_HOOK_RAW(sub_827A5538) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_827A5538(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 192);
  const uint32_t self = ctx.r3.u32;
  const uint64_t a4 = ctx.r4.u64;
  const uint64_t a5 = ctx.r5.u64;
  const uint64_t a6 = ctx.r6.u64;
  const uint64_t a7 = ctx.r7.u64;
  const uint64_t a8 = ctx.r8.u64;
  const uint64_t a9 = ctx.r9.u64;
  const uint64_t a10 = ctx.r10.u64;
  const uint32_t field92 = LoadBE32(base + static_cast<uint32_t>(self + 92u));
  const uint32_t vt1 = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt1 + 24u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint64_t res1 = ctx.r3.u64;
  const uint32_t vt2 = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 20u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint64_t res2 = ctx.r3.u64;
  const uint8_t stack_flag = LoadBE8(base + static_cast<uint32_t>(frame.sp + 279u));
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 84u), static_cast<uint32_t>(a9));
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 92u), static_cast<uint32_t>(a10));
  StoreBE8(base + static_cast<uint32_t>(frame.sp + 103u), stack_flag);
  ctx.r3.u64 = a4;
  ctx.r4.u64 = a5;
  ctx.r5.u64 = res2;
  ctx.r6.u64 = a6;
  ctx.r7.u64 = res1;
  ctx.r8.u64 = field92;
  ctx.r9.u64 = a7;
  ctx.r10.u64 = a8;
  sub_827B0230(ctx, base);
  return;
}

// sub_828130E0 (crackdown2_recomp.171.cpp:13826, 128L, 23c/14u)
REX_HOOK_RAW(sub_828130E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828130E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  constexpr uint32_t kGlobal = 0x8392A830u;
  constexpr uint32_t kTable = 0x83929190u;
  const uint8_t flag = LoadBE8(base + static_cast<uint32_t>(kGlobal + 4400u));
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(kGlobal + 4392u));
  uint8_t val;
  if (flag != 0u) {
    if (ptr != 0u) {
      const uint8_t b = LoadBE8(base + static_cast<uint32_t>(ptr + 42u));
      val = (b != 255u) ? b : 0u;
    } else {
      val = 0u;
    }
  } else {
    val = (ptr != 0u) ? LoadBE8(base + static_cast<uint32_t>(ptr + 42u)) : 255u;
  }
  if (val == 255u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t sub = static_cast<uint32_t>(arg4 - 2u);
  uint32_t idx = 0u;
  if (sub <= 12u) {
    ctx.r3.u64 = sub;
    sub_82812F90(ctx, base);
    idx = ctx.r3.u32;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(kTable + (idx << 2)));
  ctx.r4.u64 = arg3;
  sub_82821108(ctx, base);
  ctx.r3.u64 = (ctx.r3.u32 != 0u) ? 1u : 0u;
  return;
}

// sub_828401C0 (crackdown2_recomp.239.cpp:14433, 48L, 23c/18u)
REX_HOOK_RAW(sub_828401C0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828401C0(ctx, base);
    return;
  }
  constexpr uint32_t kList = 0x8392D444u;
  const uint32_t key = ctx.r3.u32;
  const uint32_t begin = LoadBE32(base + static_cast<uint32_t>(kList + 4u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(kList + 8u));
  const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - begin), 2));
  for (int32_t i = 0; i < count; ++i) {
    const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(begin + static_cast<uint32_t>(i) * 4u));
    if (LoadBE32(base + static_cast<uint32_t>(elem + 20u)) == key) {
      ctx.r3.u64 = elem;
      return;
    }
  }
  ctx.r3.u64 = 0u;
  return;
}

// sub_82938378 (crackdown2_recomp.23.cpp:18316, 84L, 23c/19u)
REX_HOOK_RAW(sub_82938378) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82938378(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t target;
  if (idx > 0) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    target = static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 3) - 8u);
  } else {
    ctx.r3.u64 = self;
    sub_82937FE0(ctx, base);
    target = ctx.r3.u32;
  }
  uint32_t tail = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  if (tail > target) {
    uint32_t iters = ((static_cast<uint32_t>(tail - target - 1u)) >> 3) + 1u;
    do {
      StoreBE32(base + tail, LoadBE32(base + static_cast<uint32_t>(tail - 8u)));
      StoreBE32(base + static_cast<uint32_t>(tail + 4u), LoadBE32(base + static_cast<uint32_t>(tail - 4u)));
      tail = static_cast<uint32_t>(tail - 8u);
    } while (--iters != 0u);
  }
  const uint32_t cur_tail = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + target, LoadBE32(base + cur_tail));
  StoreBE32(base + static_cast<uint32_t>(target + 4u), LoadBE32(base + static_cast<uint32_t>(cur_tail + 4u)));
  ctx.r3.u64 = target;
  return;
}

// sub_829395E0 (crackdown2_recomp.216.cpp:18136, 76L, 23c/7u)
REX_HOOK_RAW(sub_829395E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829395E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot;
  if (idx > 0) {
    const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 12u));
    slot = static_cast<uint32_t>(arr + (static_cast<uint32_t>(idx) << 3) - 8u);
  } else {
    ctx.r3.u64 = self;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  const uint32_t old_tail = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(slot + 4u));
  sub_8294C060(ctx, base);
  const uint32_t dst = ctx.r3.u32;
  StoreBE32(base + dst, LoadBE32(base + static_cast<uint32_t>(old_tail - 8u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), LoadBE32(base + static_cast<uint32_t>(old_tail - 4u)));
  const uint32_t tail = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  StoreBE32(base + static_cast<uint32_t>(self + 8u), static_cast<uint32_t>(tail - 8u));
  ctx.r3.u64 = dst;
  return;
}

// sub_8294AB28 (crackdown2_recomp.190.cpp:18060, 142L, 23c/22u)
REX_HOOK_RAW(sub_8294AB28) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8294AB28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t str = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  const uint32_t step = (len >> 5) + 1u;
  uint32_t hash = len;
  for (uint32_t i = len; i >= step; i -= step) {
    const uint32_t ch = LoadBE8(base + static_cast<uint32_t>(str - 1u + i));
    hash ^= static_cast<uint32_t>(ch + (hash << 5) + (hash >> 2));
  }
  const uint32_t tbl = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(tbl + 8u));
  const uint32_t buckets = LoadBE32(base + tbl);
  const uint32_t bucket = (cap - 1u) & hash;
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(buckets + (bucket << 2)));
  while (node != 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 12u)) == len) {
      if (len == 0u || std::memcmp(base + str, base + static_cast<uint32_t>(node + 16u), len) == 0) {
        ctx.r3.u64 = node;
        return;
      }
    }
    node = LoadBE32(base + node);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = str;
  ctx.r5.u64 = len;
  ctx.r6.u64 = hash;
  sub_8294AA58(ctx, base);
  return;
}

// sub_829B2158 (crackdown2_recomp.77.cpp:19674, 39L, 23c/11u)
REX_HOOK_RAW(sub_829B2158) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829B2158(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + self, 0x8202D77Cu);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 3u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 12u), 0u);
  StoreBE64(base + static_cast<uint32_t>(self + 16u), LoadBE64(base + src));
  StoreBE64(base + static_cast<uint32_t>(self + 24u), LoadBE64(base + static_cast<uint32_t>(src + 8u)));
  StoreBE64(base + static_cast<uint32_t>(self + 32u), LoadBE64(base + static_cast<uint32_t>(src + 16u)));
  StoreBE64(base + static_cast<uint32_t>(self + 40u), LoadBE64(base + static_cast<uint32_t>(src + 24u)));
  return;
}

// sub_829E4950 (crackdown2_recomp.126.cpp:18752, 129L, 23c/17u)
REX_HOOK_RAW(sub_829E4950) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_829E4950(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (src == 0u) {
    ctx.r3.s64 = static_cast<int32_t>(0x80004005u);
    return;
  }
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), LoadBE32(base + static_cast<uint32_t>(src + 4u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 8u), LoadBE32(base + static_cast<uint32_t>(src + 8u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 12u), LoadBE32(base + static_cast<uint32_t>(src + 12u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 16u), LoadBE32(base + static_cast<uint32_t>(src + 16u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 20u), LoadBE32(base + static_cast<uint32_t>(src + 20u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 24u), LoadBE32(base + static_cast<uint32_t>(src + 24u)));
  StoreBE64(base + static_cast<uint32_t>(dst + 32u), LoadBE64(base + static_cast<uint32_t>(src + 32u)));
  StoreBE64(base + static_cast<uint32_t>(dst + 40u), LoadBE64(base + static_cast<uint32_t>(src + 40u)));
  StoreBE32(base + dst, LoadBE32(base + src));
  StoreBE32(base + static_cast<uint32_t>(dst + 48u), LoadBE32(base + static_cast<uint32_t>(src + 48u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 52u), LoadBE32(base + static_cast<uint32_t>(src + 52u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 56u), LoadBE32(base + static_cast<uint32_t>(src + 56u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 64u), LoadBE32(base + static_cast<uint32_t>(src + 64u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 60u), LoadBE32(base + static_cast<uint32_t>(src + 60u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 68u), LoadBE32(base + static_cast<uint32_t>(src + 68u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 72u), LoadBE32(base + static_cast<uint32_t>(src + 72u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 76u), LoadBE32(base + static_cast<uint32_t>(src + 76u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 80u), LoadBE32(base + static_cast<uint32_t>(src + 80u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 84u), LoadBE32(base + static_cast<uint32_t>(src + 84u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 88u), LoadBE32(base + static_cast<uint32_t>(src + 88u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 92u), LoadBE32(base + static_cast<uint32_t>(src + 92u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 96u), LoadBE32(base + static_cast<uint32_t>(src + 96u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 100u), LoadBE32(base + static_cast<uint32_t>(src + 100u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 104u), LoadBE32(base + static_cast<uint32_t>(src + 104u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 108u), LoadBE32(base + static_cast<uint32_t>(src + 108u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 112u), LoadBE32(base + static_cast<uint32_t>(src + 112u)));
  StoreBE32(base + static_cast<uint32_t>(dst + 116u), LoadBE32(base + static_cast<uint32_t>(src + 116u)));
  ctx.r3.u64 = 0u;
  return;
}

// sub_82AFABF8 (crackdown2_recomp.166.cpp:21001, 115L, 23c/3u)
REX_HOOK_RAW(sub_82AFABF8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82AFABF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + static_cast<uint32_t>(self + 564u));
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 2u;
  ctx.r7.u64 = 2u;
  ctx.r8.u64 = 4u;
  sub_82B334D8(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  sub_82A828A0(ctx, base);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = obj;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(obj + 44u), ctx.r3.u32);
  ctx.r3.u64 = self;
  ctx.r4.u64 = a5;
  sub_82A828A0(ctx, base);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = obj;
  sub_82A82A68(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(obj + 48u), ctx.r3.u32);
  const uint32_t p44 = LoadBE32(base + static_cast<uint32_t>(obj + 44u));
  const uint32_t node = static_cast<uint32_t>((obj & 0xFFFFFFFEu) + 36u);
  const uint32_t w8 = LoadBE32(base + static_cast<uint32_t>(obj + 8u));
  const uint32_t tag = (LoadBE32(base + p44) >> 25) & 0x7u;
  StoreBE32(base + static_cast<uint32_t>(obj + 8u), (w8 & 0xFFFE3FFFu) | (tag << 14));
  const uint32_t head = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 564u)) + 24u);
  const uint32_t old_next = LoadBE32(base + head);
  StoreBE32(base + node, old_next);
  const uint32_t old_next2 = LoadBE32(base + head);
  StoreBE32(base + (old_next2 & 0xFFFFFFFEu), static_cast<uint32_t>(node - 36u));
  StoreBE32(base + static_cast<uint32_t>(node + 4u), static_cast<uint32_t>((head - 36u) | 1u));
  StoreBE32(base + head, static_cast<uint32_t>(node + 4u));
  ctx.r3.u64 = obj;
  return;
}

// sub_82B016D8 (crackdown2_recomp.243.cpp:20528, 186L, 23c/7u)
REX_HOOK_RAW(sub_82B016D8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B016D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  for (;;) {
    const uint32_t stack = LoadBE32(base + static_cast<uint32_t>(self + 4u));
    const uint32_t s4 = LoadBE32(base + static_cast<uint32_t>(stack + 4u));
    if ((s4 & 1u) != 0u || s4 == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    const uint32_t chunk = static_cast<uint32_t>((LoadBE32(base + stack) & 0xFFFFFFFEu) - 4u);
    const uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(chunk + 8u));
    const uint32_t item = LoadBE32(base + static_cast<uint32_t>(chunk + (static_cast<uint32_t>(cnt + 3u) << 2)));
    const uint32_t new_cnt = static_cast<uint32_t>(cnt - 1u);
    StoreBE32(base + static_cast<uint32_t>(chunk + 8u), new_cnt);
    if (new_cnt == 0u) {
      const uint32_t c = chunk & 0xFFFFFFFEu;
      const uint32_t prev = LoadBE32(base + static_cast<uint32_t>(c + 4u));
      const uint32_t next = LoadBE32(base + c);
      StoreBE32(base + (prev & 0xFFFFFFFEu), next);
      const uint32_t prev2 = LoadBE32(base + static_cast<uint32_t>(c + 4u));
      const uint32_t next2 = LoadBE32(base + c);
      StoreBE32(base + (next2 & 0xFFFFFFFEu), prev2);
      const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(chunk + 12u));
      ctx.r3.u64 = stack;
      ctx.r4.u64 = chunk;
      ctx.r5.u64 = static_cast<uint32_t>(cap + 4u) << 2;
      sub_82A5BF10(ctx, base);
    }
    uint32_t cur = item;
    while (cur != 0u) {
      if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(cur + 4u))) != 1) {
        ctx.r3.u64 = cur;
        return;
      }
      const uint32_t child = LoadBE32(base + static_cast<uint32_t>(cur + 12u));
      if (child != 0u) {
        const uint32_t st = LoadBE32(base + static_cast<uint32_t>(self + 4u));
        const uint32_t st4 = LoadBE32(base + static_cast<uint32_t>(st + 4u));
        uint32_t top = 0u;
        bool need_grow = true;
        if ((st4 & 1u) == 0u) {
          top = static_cast<uint32_t>((LoadBE32(base + st) & 0xFFFFFFFEu) - 4u);
          if (top != 0u) {
            const uint32_t c_cnt = LoadBE32(base + static_cast<uint32_t>(top + 8u));
            const uint32_t c_cap = LoadBE32(base + static_cast<uint32_t>(top + 12u));
            if (static_cast<uint32_t>(c_cnt + 1u) <= c_cap) {
              need_grow = false;
            }
          }
        }
        if (need_grow) {
          ctx.r3.u64 = st;
          ctx.r4.u64 = 1u;
          sub_82AFC528(ctx, base);
          top = ctx.r3.u32;
        }
        const uint32_t c_cnt = LoadBE32(base + static_cast<uint32_t>(top + 8u));
        StoreBE32(base + static_cast<uint32_t>(top + 8u), static_cast<uint32_t>(c_cnt + 1u));
        StoreBE32(base + static_cast<uint32_t>(top + (static_cast<uint32_t>(c_cnt + 4u) << 2)), child);
      }
      cur = LoadBE32(base + static_cast<uint32_t>(cur + 8u));
    }
  }
}

// sub_82B74CB0 (crackdown2_recomp.10.cpp:22032, 59L, 23c/10u)
REX_HOOK_RAW(sub_82B74CB0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B74CB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  if (LoadBE32(base + static_cast<uint32_t>(a4 + 948u)) == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82066888u;
    ctx.r6.u64 = 0x82066838u;
    ctx.r7.u64 = 193u;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = a5;
  ctx.r4.u64 = a4;
  sub_82B6F4D0(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(a5 + 948u), a3);
  return;
}

// sub_82CBF348 (crackdown2_recomp.154.cpp:26099, 108L, 23c/20u)
REX_HOOK_RAW(sub_82CBF348) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82CBF348(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  constexpr uint32_t kAllocPtr = 0x83085B00u;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t count = ctx.r5.u32;
  const uint32_t field8 = ctx.r6.u32;
  const uint32_t old_buf = LoadBE32(base + self);
  if (old_buf != 0u) {
    ctx.r3.u64 = LoadBE32(base + kAllocPtr);
    ctx.r4.u64 = old_buf;
    sub_82CBCB20(ctx, base);
    StoreBE32(base + self, 0u);
  }
  StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
  if (src == 0u || count == 0u) {
    ctx.r3.u64 = 31u;
    return;
  }
  const uint32_t bytes = static_cast<uint32_t>((count + (count << 1)) << 2);
  ctx.r3.u64 = LoadBE32(base + kAllocPtr);
  ctx.r4.u64 = bytes;
  sub_82CBC9F0(ctx, base);
  const uint32_t buf = ctx.r3.u32;
  StoreBE32(base + self, buf);
  if (buf == 0u) {
    StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
    ctx.r3.u64 = 52u;
    return;
  }
  ctx.r3.u64 = buf;
  ctx.r4.u64 = src;
  ctx.r5.u64 = bytes;
  sub_8230D718(ctx, base);
  StoreBE32(base + static_cast<uint32_t>(self + 4u), count);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), field8);
  ctx.r3.u64 = 1u;
  return;
}

// sub_82D7D3A0 (crackdown2_recomp.225.cpp:27722, 169L, 23c/10u)
REX_HOOK_RAW(sub_82D7D3A0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D7D3A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t nbits = ctx.r4.u32;
  int64_t ret = 0;
  const uint32_t have = LoadBE32(base + static_cast<uint32_t>(self + 40u));
  if (have < nbits) {
    const uint32_t avail2 = LoadBE32(base + static_cast<uint32_t>(self + 48u));
    if (avail2 != 0u) {
      const uint32_t need = static_cast<uint32_t>(32u - have);
      const uint32_t take = (need < avail2) ? need : avail2;
      const uint32_t buf2 = LoadBE32(base + static_cast<uint32_t>(self + 44u));
      const uint32_t rem2 = static_cast<uint32_t>(avail2 - take);
      const uint32_t buf1 = LoadBE32(base + static_cast<uint32_t>(self + 36u));
      const uint32_t shifted2 = PpcSrw(buf2, rem2);
      StoreBE32(base + static_cast<uint32_t>(self + 48u), rem2);
      const uint32_t mask2 = static_cast<uint32_t>(PpcSlw(1u, rem2) - 1u);
      const uint32_t shifted1 = PpcSlw(buf1, take);
      StoreBE32(base + static_cast<uint32_t>(self + 36u), shifted2 | shifted1);
      StoreBE32(base + static_cast<uint32_t>(self + 44u), buf2 & mask2);
      StoreBE32(base + static_cast<uint32_t>(self + 40u), static_cast<uint32_t>(have + take));
    }
    while (LoadBE32(base + static_cast<uint32_t>(self + 40u)) <= 24u &&
           LoadBE32(base + static_cast<uint32_t>(self + 32u)) != 0u) {
      const uint32_t b1 = LoadBE32(base + static_cast<uint32_t>(self + 36u));
      const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 28u));
      const uint32_t fn = LoadBE32(base + static_cast<uint32_t>(self + 84u));
      StoreBE32(base + static_cast<uint32_t>(self + 36u), b1 << 8);
      const uint8_t byte_val = LoadBE8(base + ptr);
      StoreBE32(base + static_cast<uint32_t>(self + 28u), static_cast<uint32_t>(ptr + 1u));
      ctx.r3.u64 = byte_val;
      ctx.ctr.u64 = fn;
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      const uint32_t new_byte = ctx.r3.u32 & 0xFFu;
      const uint32_t left = LoadBE32(base + static_cast<uint32_t>(self + 32u));
      const uint32_t bits = LoadBE32(base + static_cast<uint32_t>(self + 40u));
      const uint32_t cur_b1 = LoadBE32(base + static_cast<uint32_t>(self + 36u));
      StoreBE32(base + static_cast<uint32_t>(self + 32u), static_cast<uint32_t>(left - 1u));
      StoreBE32(base + static_cast<uint32_t>(self + 40u), static_cast<uint32_t>(bits + 8u));
      StoreBE32(base + static_cast<uint32_t>(self + 36u), new_byte | cur_b1);
    }
    if (LoadBE32(base + static_cast<uint32_t>(self + 40u)) < nbits) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = 2u;
      ctx.r5.u64 = nbits;
      sub_82D7D0A0(ctx, base);
      ret = ctx.r3.s64;
      if (static_cast<int32_t>(ret) < 0) {
        ctx.r3.s64 = ret;
        return;
      }
    }
  }
  const uint32_t rem_bits = LoadBE32(base + static_cast<uint32_t>(self + 40u));
  StoreBE32(base + static_cast<uint32_t>(self + 40u), static_cast<uint32_t>(rem_bits - nbits));
  ctx.r3.s64 = ret;
  return;
}

// sub_82DCCD20 (crackdown2_recomp.87.cpp:29280, 59L, 23c/11u)
REX_HOOK_RAW(sub_82DCCD20) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DCCD20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t vt = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 8u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const int32_t kind = ctx.r3.s32;
  ctx.r3.u64 = (kind >= 2 && kind <= 5) ? static_cast<uint32_t>(self - 104u) : 0u;
  return;
}

// sub_82DFACC0 (crackdown2_recomp.97.cpp:28429, 82L, 23c/15u)
REX_HOOK_RAW(sub_82DFACC0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DFACC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + static_cast<uint32_t>(self + 8u)) == 0u) {
    sub_82D989D8(ctx, base);
    const uint32_t alloc = ctx.r3.u32;
    ctx.r3.u64 = alloc;
    ctx.r4.u64 = 80u;
    ctx.r5.u64 = 0u;
    sub_82D983F8(ctx, base);
    uint32_t created = 0u;
    if (ctx.r3.u32 != 0u) {
      ctx.r4.u64 = alloc;
      ctx.r5.u64 = 0u;
      sub_82DA9150(ctx, base);
      created = ctx.r3.u32;
    }
    const uint32_t old_ptr = LoadBE32(base + static_cast<uint32_t>(self + 8u));
    if (old_ptr != 0u) {
      ctx.r3.u64 = old_ptr;
      sub_82D98D70(ctx, base);
    }
    StoreBE32(base + static_cast<uint32_t>(self + 8u), created);
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 8u));
  return;
}

// sub_82E06FD0 (crackdown2_recomp.97.cpp:28512, 136L, 23c/9u)
REX_HOOK_RAW(sub_82E06FD0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E06FD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  const uint32_t ws = ctx.r3.u32;
  uint32_t cs = ctx.r4.u32;
  uint32_t max_len = ctx.r5.u32;
  if (max_len == 0u) {
    uint32_t p = cs;
    do {
      p = static_cast<uint32_t>(p + 1u);
    } while (LoadBE8(base + static_cast<uint32_t>(p - 1u)) != 0u);
    const uint32_t len = static_cast<uint32_t>(p - cs - 1u);
    ctx.r3.u64 = static_cast<uint64_t>(0) - static_cast<uint64_t>(len);
    return;
  }
  const uint32_t orig_max = max_len;
  const uint32_t orig_cs = cs;
  uint32_t wp = static_cast<uint32_t>(ws - 2u);
  uint64_t wc64 = 0u;
  uint64_t cc64 = 0u;
  do {
    wp = static_cast<uint32_t>(wp + 2u);
    ctx.r3.u64 = LoadBE16(base + wp);
    sub_82DB3108(ctx, base);
    wc64 = ctx.r3.u64;
    const uint8_t b = LoadBE8(base + cs);
    ctx.r3.u64 = static_cast<uint32_t>(static_cast<int8_t>(b)) & 0xFFFFu;
    sub_82DB3108(ctx, base);
    cc64 = ctx.r3.u64;
    max_len = static_cast<uint32_t>(max_len - 1u);
    cs = static_cast<uint32_t>(cs + 1u);
    if (max_len == 0u || static_cast<int32_t>(wc64) == 0) {
      break;
    }
    if (static_cast<int32_t>(wc64) != static_cast<int32_t>(cc64)) {
      ctx.r3.u64 = wc64 - cc64;
      return;
    }
  } while (LoadBE8(base + cs) != 0u);
  if (static_cast<int32_t>(wc64) != static_cast<int32_t>(cc64)) {
    ctx.r3.u64 = wc64 - cc64;
    return;
  }
  if (max_len == 0u && LoadBE8(base + cs) == 0u) {
    ctx.r3.u64 = wc64 - cc64;
    return;
  }
  uint32_t p = orig_cs;
  do {
    p = static_cast<uint32_t>(p + 1u);
  } while (LoadBE8(base + static_cast<uint32_t>(p - 1u)) != 0u);
  const uint32_t len = static_cast<uint32_t>(p - orig_cs - 1u);
  ctx.r3.u64 = static_cast<uint64_t>(orig_max) - static_cast<uint64_t>(len);
  return;
}

// sub_82ECBB70 (crackdown2_recomp.86.cpp:31311, 35L, 23c/21u)
REX_HOOK_RAW(sub_82ECBB70) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82ECBB70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82ECBA88(ctx, base);
  if (ctx.r3.s32 == 0) {
    ctx.r4.u64 = 0x820D1FBCu;
    sub_82EC9210(ctx, base);
  }
  return;
}

// sub_82F1BD60 (crackdown2_recomp.137.cpp:33880, 50L, 23c/16u)
REX_HOOK_RAW(sub_82F1BD60) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82F1BD60(ctx, base);
    return;
  }
  uint32_t s1 = ctx.r3.u32;
  uint32_t s2 = ctx.r4.u32;
  uint32_t c2 = LoadBE16(base + s2);
  uint32_t c1 = LoadBE16(base + s1);
  int32_t diff = static_cast<int32_t>(c1 - c2);
  while (diff == 0 && c2 != 0u) {
    s2 = static_cast<uint32_t>(s2 + 2u);
    s1 = static_cast<uint32_t>(s1 + 2u);
    c2 = LoadBE16(base + s2);
    c1 = LoadBE16(base + s1);
    diff = static_cast<int32_t>(c1 - c2);
  }
  if (diff < 0) {
    ctx.r3.s64 = -1;
  } else if (diff > 0) {
    ctx.r3.s64 = 1;
  } else {
    ctx.r3.s64 = 0;
  }
  return;
}

// sub_82405928 (crackdown2_recomp.49.cpp:5108, 86L, 22c/18u)
REX_HOOK_RAW(sub_82405928) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82405928(ctx, base);
    return;
  }
  ctx.fpscr.DisableFlushMode();
  const uint32_t out = ctx.r3.u32;
  const uint32_t in = ctx.r4.u32;
  const double y = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(in + 4u)));
  const double y2 = static_cast<double>(static_cast<float>(y * y));
  const double x = static_cast<double>(LoadBEF32(base + in));
  const double z = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(in + 8u)));
  const double eps = static_cast<double>(LoadBEF32(base + 0x820F7680u));
  const double xy2 = static_cast<double>(static_cast<float>(std::fma(x, x, y2)));
  const double len2 = static_cast<double>(static_cast<float>(std::fma(z, z, xy2)));
  const double len = static_cast<double>(static_cast<float>(std::sqrt(len2)));
  if (len == eps) {
    constexpr uint32_t kFallback = 0x832D7328u;
    StoreBEF32(base + out, LoadBEF32(base + kFallback));
    StoreBEF32(base + static_cast<uint32_t>(out + 4u), LoadBEF32(base + static_cast<uint32_t>(kFallback + 4u)));
    StoreBEF32(base + static_cast<uint32_t>(out + 8u), LoadBEF32(base + static_cast<uint32_t>(kFallback + 8u)));
    return;
  }
  const double y_r = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(in + 4u)));
  const double z_r = static_cast<double>(LoadBEF32(base + static_cast<uint32_t>(in + 8u)));
  const double one = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double inv = static_cast<double>(static_cast<float>(one / len));
  StoreBEF32(base + out, static_cast<float>(inv * x));
  StoreBEF32(base + static_cast<uint32_t>(out + 4u), static_cast<float>(inv * y_r));
  StoreBEF32(base + static_cast<uint32_t>(out + 8u), static_cast<float>(inv * z_r));
  return;
}

// sub_825476A8 (crackdown2_recomp.199.cpp:7746, 85L, 22c/15u)
REX_HOOK_RAW(sub_825476A8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_825476A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t slot = ctx.r4.u32;
  const uint32_t obj = LoadBE32(base + slot);
  if (obj == 0u) {
    return;
  }
  for (int32_t i = 0; i < 10; ++i) {
    const uint32_t entry = static_cast<uint32_t>(self + 4880u + static_cast<uint32_t>(i) * 32u);
    if (obj == LoadBE32(base + entry)) {
      ctx.r3.u64 = static_cast<uint32_t>(self + (static_cast<uint32_t>(i + 152) << 5));
      sub_82547738(ctx, base);
      break;
    }
  }
  const uint32_t obj2 = LoadBE32(base + slot);
  const uint32_t ref = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(obj2 + 112u)) - 1u);
  StoreBE32(base + static_cast<uint32_t>(obj2 + 112u), ref);
  if (ref == 0u) {
    ctx.r3.u64 = obj2;
    sub_8245C7F0(ctx, base);
  }
  StoreBE32(base + slot, 0u);
  return;
}

// sub_8258CEE0 (crackdown2_recomp.213.cpp:7278, 66L, 22c/11u)
REX_HOOK_RAW(sub_8258CEE0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8258CEE0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t p16 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t p464 = LoadBE32(base + static_cast<uint32_t>(p16 + 464u));
  if (p464 == 0u || static_cast<uint32_t>(p464 - 28u) == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t p16_2 = LoadBE32(base + static_cast<uint32_t>(self + 16u));
  const uint32_t p464_2 = LoadBE32(base + static_cast<uint32_t>(p16_2 + 464u));
  const int32_t idx = static_cast<int32_t>(LoadBE8(base + static_cast<uint32_t>(p16_2 + 349u)));
  const uint32_t base_obj = (p464_2 != 0u) ? static_cast<uint32_t>(p464_2 - 28u) : 0u;
  const uint32_t arr = static_cast<uint32_t>(base_obj + 4480u);
  const uint32_t end_ptr = LoadBE32(base + arr);
  const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end_ptr - arr - 16u), 2));
  if (count <= idx) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(base_obj + (static_cast<uint32_t>(idx + 1124) << 2)));
  return;
}

// sub_82647BE8 (crackdown2_recomp.63.cpp:9083, 63L, 22c/22u)
REX_HOOK_RAW(sub_82647BE8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82647BE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 88u);
  ctx.r6.u64 = 1u;
  sub_82955EB8(ctx, base);
  StoreBE64(base + static_cast<uint32_t>(frame.sp + 80u), 0ULL);
  const uint64_t pos = LoadBE64(base + static_cast<uint32_t>(frame.sp + 88u));
  ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82955E48(ctx, base);
  const uint64_t size = LoadBE64(base + static_cast<uint32_t>(frame.sp + 80u));
  ctx.r3.u64 = (pos >= size) ? 1u : 0u;
  return;
}

// sub_82648A88 (crackdown2_recomp.87.cpp:11212, 148L, 22c/6u)
REX_HOOK_RAW(sub_82648A88) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82648A88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + static_cast<uint32_t>(self + 72u)) != 0u) {
    ctx.r3.u64 = static_cast<uint32_t>(self + 76u);
    sub_82647CB0(ctx, base);
    const uint16_t ch = static_cast<uint16_t>(static_cast<int8_t>(ctx.r3.u8));
    StoreBE16(base + static_cast<uint32_t>(self + 48u), ch);
    if (ch == 10u) {
      StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
      StoreBE32(base + self, static_cast<uint32_t>(LoadBE32(base + self) + 1u));
    } else {
      StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(self + 4u)) + 1u));
    }
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(self + 80u));
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r6.u64 = 1u;
    sub_82955EB8(ctx, base);
    StoreBE64(base + static_cast<uint32_t>(self + 8u), LoadBE64(base + static_cast<uint32_t>(frame.sp + 80u)));
    return;
  }
  const uint32_t row = LoadBE32(base + self);
  const uint32_t arr = LoadBE32(base + static_cast<uint32_t>(self + 92u));
  const uint32_t col = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t rec = static_cast<uint32_t>(arr + row * 28u);
  if (col >= LoadBE32(base + static_cast<uint32_t>(rec + 20u))) {
    StoreBE32(base + self, static_cast<uint32_t>(row + 1u));
    StoreBE32(base + static_cast<uint32_t>(self + 4u), 0u);
  }
  const uint32_t row2 = LoadBE32(base + self);
  const uint32_t col2 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  const uint32_t rec2 = static_cast<uint32_t>(arr + row2 * 28u);
  const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(rec2 + 24u));
  const uint32_t buf = (cap >= 8u) ? LoadBE32(base + static_cast<uint32_t>(rec2 + 4u)) : static_cast<uint32_t>(rec2 + 4u);
  const uint16_t ch = LoadBE16(base + static_cast<uint32_t>(buf + (col2 << 1)));
  StoreBE32(base + static_cast<uint32_t>(self + 4u), static_cast<uint32_t>(col2 + 1u));
  StoreBE16(base + static_cast<uint32_t>(self + 48u), ch);
  return;
}

// sub_82657308 (crackdown2_recomp.75.cpp:11258, 71L, 22c/17u)
REX_HOOK_RAW(sub_82657308) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82657308(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t ctx_arg = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  sub_826572B0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = node;
    return;
  }
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(node + 16u));
  uint32_t end = LoadBE32(base + static_cast<uint32_t>(node + 20u));
  while (cur != end) {
    ctx.r3.u64 = ctx_arg;
    ctx.r4.u64 = LoadBE32(base + cur);
    sub_82657308(ctx, base);
    if (ctx.r3.u32 != 0u) {
      return;
    }
    end = LoadBE32(base + static_cast<uint32_t>(node + 20u));
    cur = static_cast<uint32_t>(cur + 4u);
  }
  ctx.r3.u64 = 0u;
  return;
}

// sub_8265D1D8 (crackdown2_recomp.92.cpp:9908, 64L, 22c/22u)
REX_HOOK_RAW(sub_8265D1D8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_8265D1D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  uint32_t p = LoadBE32(base + static_cast<uint32_t>(src + 12872u));
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_82917C98(ctx, base);
  }
  StoreBE32(base + dst, p);
  p = LoadBE32(base + static_cast<uint32_t>(src + 12868u));
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_82917C98(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(dst + 4u), p);
  p = LoadBE32(base + static_cast<uint32_t>(src + 11992u));
  if (p != 0u) {
    ctx.r3.u64 = p;
    sub_82917C98(ctx, base);
  }
  StoreBE32(base + static_cast<uint32_t>(dst + 8u), p);
  return;
}

// sub_826829D0 (crackdown2_recomp.103.cpp:9262, 100L, 22c/1u)
REX_HOOK_RAW(sub_826829D0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_826829D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 96u), ctx.r4.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 100u), ctx.r5.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 104u), ctx.r6.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 108u), ctx.r7.u32);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 136u), 7u);
  StoreBE32(base + static_cast<uint32_t>(frame.sp + 132u), 0u);
  StoreBE16(base + static_cast<uint32_t>(frame.sp + 116u), 0u);
  ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112u);
  ctx.r4.u64 = ctx.r8.u64;
  ctx.r5.u64 = 0u;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  ctx.r3.u64 = 48u;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 96u);
    sub_82682470(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), ctx.r3.u32);
  } else {
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 80u), 0u);
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
  sub_82904988(ctx, base);
  if (LoadBE32(base + static_cast<uint32_t>(frame.sp + 136u)) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + static_cast<uint32_t>(frame.sp + 116u));
    sub_8264DCF8(ctx, base);
  }
  return;
}

// sub_82814FB0 (crackdown2_recomp.226.cpp:15118, 135L, 22c/19u)
REX_HOOK_RAW(sub_82814FB0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82814FB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  constexpr uint32_t kGlobal = 0x8392A830u;
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t vt = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt + 88u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  sub_82814F20(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    return;
  }
  uint32_t slot_ptr = static_cast<uint32_t>(self + 340u);
  for (int32_t i = 0; i < 16; ++i, slot_ptr = static_cast<uint32_t>(slot_ptr + 4u)) {
    sub_82812AF8(ctx, base);
    if (i == static_cast<int32_t>(ctx.r3.u32 & 0xFFu)) {
      continue;
    }
    const uint32_t entry = static_cast<uint32_t>(((static_cast<uint32_t>(i) << 8) & 0xFF00u) + kGlobal + 8u);
    ctx.r3.u64 = static_cast<uint32_t>(i) & 0xFFu;
    if (entry == 0u ||
        LoadBE8(base + static_cast<uint32_t>(entry + 40u)) == 0u ||
        LoadBE8(base + static_cast<uint32_t>(entry + 41u)) != 2u) {
      continue;
    }
    if ((a5 & 0xFFu) != 0u &&
        (a4 & 0xFFu) == 0u &&
        static_cast<int32_t>(LoadBE32(base + slot_ptr)) == -1) {
      continue;
    }
    ctx.r4.u64 = self;
    ctx.r5.u64 = a4;
    ctx.r6.u64 = a6;
    sub_82814D20(ctx, base);
  }
  return;
}

// sub_82886380 (crackdown2_recomp.30.cpp:15460, 163L, 22c/22u)
REX_HOOK_RAW(sub_82886380) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82886380(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  constexpr uint32_t kMaskAddr = 0x83A01C14u;
  constexpr uint32_t kBucketBase = 0x839FCC10u;
  constexpr uint32_t kBucketHeadBase = 0x839FCC18u;
  const uint32_t key = ctx.r3.u32;
  const uint32_t val_ptr = ctx.r4.u32;
  const uint32_t hash = LoadBE32(base + static_cast<uint32_t>(key + 12u));
  const uint32_t bucket = LoadBE32(base + kMaskAddr) & hash;
  const uint32_t off = static_cast<uint32_t>((bucket + (bucket << 2)) << 2);
  uint32_t node = LoadBE32(base + static_cast<uint32_t>(kBucketHeadBase + off));
  while (node != 0u) {
    if (LoadBE32(base + static_cast<uint32_t>(node + 8u)) == hash &&
        LoadBE32(base + static_cast<uint32_t>(node + 16u)) == LoadBE32(base + key) &&
        LoadBE32(base + static_cast<uint32_t>(node + 20u)) == LoadBE32(base + static_cast<uint32_t>(key + 4u)) &&
        LoadBE32(base + static_cast<uint32_t>(node + 24u)) == LoadBE32(base + static_cast<uint32_t>(key + 8u)) &&
        LoadBE32(base + static_cast<uint32_t>(node + 28u)) == hash) {
      StoreBE32(base + static_cast<uint32_t>(node + 32u), LoadBE32(base + val_ptr));
      return;
    }
    node = LoadBE32(base + static_cast<uint32_t>(node + 4u));
  }
  ctx.r3.u64 = static_cast<uint32_t>(kBucketBase + off);
  sub_82815790(ctx, base);
  const uint32_t entry = ctx.r3.u32;
  if (entry != 0u) {
    StoreBE32(base + entry, hash);
    StoreBE32(base + static_cast<uint32_t>(entry + 4u), bucket);
    StoreBE32(base + static_cast<uint32_t>(entry + 8u), LoadBE32(base + key));
    StoreBE32(base + static_cast<uint32_t>(entry + 12u), LoadBE32(base + static_cast<uint32_t>(key + 4u)));
    StoreBE32(base + static_cast<uint32_t>(entry + 16u), LoadBE32(base + static_cast<uint32_t>(key + 8u)));
    StoreBE32(base + static_cast<uint32_t>(entry + 20u), hash);
    StoreBE32(base + static_cast<uint32_t>(entry + 24u), LoadBE32(base + val_ptr));
  }
  return;
}

// sub_828979C0 (crackdown2_recomp.30.cpp:15699, 124L, 22c/13u)
REX_HOOK_RAW(sub_828979C0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828979C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 208);
  constexpr uint32_t kCounterObj = 0x83A02860u;
  constexpr uint32_t kErrMsg = 0x820F99C0u;
  constexpr uint32_t kExcVt = 0x820FAA24u;
  const uint32_t self = ctx.r3.u32;
  const uint32_t val_ptr = ctx.r4.u32;
  const uint32_t old_next = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  sub_8245A558(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) {
    StoreBE32(base + node, self);
  }
  const uint32_t node_p4 = static_cast<uint32_t>(node + 4u);
  if (node_p4 != 0u) {
    StoreBE32(base + node_p4, old_next);
  }
  const uint32_t node_p8 = static_cast<uint32_t>(node + 8u);
  if (node_p8 != 0u) {
    StoreBE32(base + node_p8, LoadBE32(base + val_ptr));
  }
  uint32_t count = LoadBE32(base + static_cast<uint32_t>(kCounterObj + 8u));
  if (static_cast<uint32_t>(0x3FFFFFFFu - count) < 1u) {
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
    ctx.r4.u64 = kErrMsg;
    sub_823CD588(ctx, base);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112u);
    ctx.r4.u64 = static_cast<uint32_t>(frame.sp + 80u);
    sub_823CD978(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 112u), kExcVt);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112u);
    sub_823CDB90(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(frame.sp + 112u), kExcVt);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 112u);
    sub_823CDA98(ctx, base);
    ctx.r3.u64 = static_cast<uint32_t>(frame.sp + 80u);
    sub_823D0E80(ctx, base);
    count = LoadBE32(base + static_cast<uint32_t>(kCounterObj + 8u));
  }
  StoreBE32(base + static_cast<uint32_t>(kCounterObj + 8u), static_cast<uint32_t>(count + 1u));
  StoreBE32(base + static_cast<uint32_t>(self + 4u), node);
  const uint32_t next_ptr = LoadBE32(base + node_p4);
  StoreBE32(base + next_ptr, node);
  return;
}

// sub_828B02F0 (crackdown2_recomp.195.cpp:16370, 76L, 22c/22u)
REX_HOOK_RAW(sub_828B02F0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_828B02F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t arg = ctx.r3.u32;
  if (LoadBE8(base + static_cast<uint32_t>(0x83800000u + 5755u)) != 0u) {
    const uint32_t mgr = LoadBE32(base + static_cast<uint32_t>(0x83800000u + 5780u));
    ctx.r3.u64 = static_cast<uint32_t>(mgr + 328u);
    ctx.r4.u64 = arg;
    ctx.r5.u64 = 0u;
    sub_82886688(ctx, base);
    const uint32_t mgr2 = LoadBE32(base + static_cast<uint32_t>(0x83800000u + 5780u));
    float val;
    if (LoadBE8(base + static_cast<uint32_t>(mgr2 + 376u)) != 0u) {
      const uint32_t g = LoadBE32(base + static_cast<uint32_t>(0x837C0000u + 12592u));
      val = LoadBEF32(base + static_cast<uint32_t>(g + 192u));
    } else {
      val = LoadBEF32(base + 0x820F7680u);
    }
    StoreBEF32(base + static_cast<uint32_t>(mgr2 + 432u), val);
  }
  return;
}

// sub_82955A30 (crackdown2_recomp.67.cpp:17811, 5L, 22c/17u)
REX_HOOK_RAW(sub_82955A30) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82955A30(ctx, base);
    return;
  }
  __imp__MmQueryAllocationSize(ctx, base);
  return;
}

// sub_82964228 (crackdown2_recomp.253.cpp:13996, 9L, 22c/15u)
REX_HOOK_RAW(sub_82964228) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82964228(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + 0x83A3FC30u);
  return;
}

// sub_82A2DDC8 (crackdown2_recomp.80.cpp:20489, 21L, 22c/5u)
REX_HOOK_RAW(sub_82A2DDC8) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82A2DDC8(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t d = ctx.r4.u32;
  const uint32_t num = static_cast<uint32_t>(a + d - 1u);
  if (d == 0u || (num == 0x80000000u && d == 0xFFFFFFFFu)) {
    __imp__sub_82A2DDC8(ctx, base);
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(static_cast<int32_t>(num) / static_cast<int32_t>(d));
  return;
}

// sub_82B01CF0 (crackdown2_recomp.76.cpp:21587, 76L, 22c/4u)
REX_HOOK_RAW(sub_82B01CF0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B01CF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t s4 = LoadBE32(base + static_cast<uint32_t>(self + 4u));
  uint32_t top = 0u;
  bool need_grow = true;
  if ((s4 & 1u) == 0u) {
    top = static_cast<uint32_t>((LoadBE32(base + self) & 0xFFFFFFFEu) - 4u);
    if (top != 0u) {
      const uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(top + 8u));
      const uint32_t cap = LoadBE32(base + static_cast<uint32_t>(top + 12u));
      if (static_cast<uint32_t>(cnt + 1u) <= cap) {
        need_grow = false;
      }
    }
  }
  if (need_grow) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 1u;
    sub_82AFC308(ctx, base);
    top = ctx.r3.u32;
  }
  const uint32_t cnt = LoadBE32(base + static_cast<uint32_t>(top + 8u));
  StoreBE32(base + static_cast<uint32_t>(top + 8u), static_cast<uint32_t>(cnt + 1u));
  StoreBE64(base + static_cast<uint32_t>(top + (static_cast<uint32_t>(cnt + 2u) << 3)), static_cast<uint64_t>(val));
  return;
}

// sub_82B3C7E0 (crackdown2_recomp.206.cpp:21640, 102L, 22c/10u)
REX_HOOK_RAW(sub_82B3C7E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82B3C7E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t flag = ctx.r6.u32;
  ctx.r3.u64 = a4;
  sub_82A9C260(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    return;
  }
  uint8_t hit = 0u;
  if ((flag & 0xFFu) != 0u) {
    ctx.r3.u64 = a5;
    ctx.r4.u64 = a4;
    sub_82AA5898(ctx, base);
    hit = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
  } else {
    uint32_t cur = a5;
    for (;;) {
      const uint32_t p = LoadBE32(base + static_cast<uint32_t>((cur & 0xFFFFFFFEu) + 36u));
      if ((p & 1u) != 0u) {
        break;
      }
      cur = static_cast<uint32_t>((p & 0xFFFFFFFEu) - 40u);
      if (cur == 0u) {
        break;
      }
      if (cur == a4) {
        hit = 1u;
        break;
      }
    }
  }
  if (hit == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = a4;
    ctx.r5.u64 = a5;
    ctx.r6.u64 = 1u;
    ctx.r7.u64 = flag;
    sub_82B3C728(ctx, base);
  }
  return;
}

// sub_82CE41E0 (crackdown2_recomp.54.cpp:26785, 44L, 22c/20u)
REX_HOOK_RAW(sub_82CE41E0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82CE41E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = LoadBE32(base + static_cast<uint32_t>(self + 20u));
  if (ptr != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
    ctx.r4.u64 = ptr;
    sub_82CBCB20(ctx, base);
    StoreBE32(base + static_cast<uint32_t>(self + 20u), 0u);
  }
  return;
}

// sub_82D9D4F0 (crackdown2_recomp.93.cpp:26625, 5L, 22c/17u)
REX_HOOK_RAW(sub_82D9D4F0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D9D4F0(ctx, base);
    return;
  }
  sub_82DB2F70(ctx, base);
  return;
}

// sub_82D9DE80 (crackdown2_recomp.93.cpp:26645, 32L, 22c/18u)
REX_HOOK_RAW(sub_82D9DE80) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82D9DE80(ctx, base);
    return;
  }
  const uint32_t str = ctx.r4.u32;
  uint32_t len = 0u;
  if (str != 0u) {
    uint32_t p = str;
    do {
      p = static_cast<uint32_t>(p + 1u);
    } while (LoadBE8(base + static_cast<uint32_t>(p - 1u)) != 0u);
    len = static_cast<uint32_t>(p - str - 1u);
  }
  ctx.r5.u64 = len;
  sub_82D9DDB0(ctx, base);
  return;
}

// sub_82DAD8D0 (crackdown2_recomp.79.cpp:32399, 115L, 22c/2u)
REX_HOOK_RAW(sub_82DAD8D0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82DAD8D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  constexpr uint32_t kHandlers = 0x8308A608u;
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  ctx.r3.u64 = a4;
  sub_82DAD858(ctx, base);
  const uint8_t tag = LoadBE8(base + ctx.r3.u32);
  const uint32_t handler = LoadBE32(base + static_cast<uint32_t>(kHandlers + (static_cast<uint32_t>(tag) << 2)));
  ctx.r3.u64 = self;
  ctx.r4.u64 = a4;
  sub_82DAD368(ctx, base);
  uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    const uint32_t vt1 = LoadBE32(base + handler);
    ctx.r3.u64 = handler;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt1 + 16u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r5.u64 = ctx.r3.u64;
    ctx.r3.u64 = self;
    ctx.r4.u64 = a4;
    sub_82DAD3C0(ctx, base);
    obj = ctx.r3.u32;
    if (obj == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    const uint32_t vt2 = LoadBE32(base + handler);
    ctx.r3.u64 = handler;
    ctx.r4.u64 = obj;
    ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt2 + 20u));
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  const uint32_t vt3 = LoadBE32(base + handler);
  ctx.r3.u64 = handler;
  ctx.r4.u64 = obj;
  ctx.r5.u64 = a5;
  ctx.ctr.u64 = LoadBE32(base + static_cast<uint32_t>(vt3 + 24u));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = 1u;
  return;
}

// sub_82E5C910 (crackdown2_recomp.92.cpp:29948, 71L, 22c/16u)
REX_HOOK_RAW(sub_82E5C910) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E5C910(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t arr = LoadBE32(base + self);
  if (arr != 0u) {
    uint32_t count = static_cast<uint32_t>(LoadBE32(base + static_cast<uint32_t>(arr + 4u)) + 1u);
    uint32_t off = 0u;
    do {
      const uint32_t elem = static_cast<uint32_t>(off + LoadBE32(base + self));
      if (static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(elem + 8u))) != -2) {
        StoreBE32(base + static_cast<uint32_t>(elem + 8u), static_cast<uint32_t>(-2));
      }
      off = static_cast<uint32_t>(off + 12u);
    } while (--count != 0u);
    ctx.r3.u64 = LoadBE32(base + self);
    sub_82D988C0(ctx, base);
    StoreBE32(base + self, 0u);
  }
  return;
}

// sub_82E9A7B0 (crackdown2_recomp.227.cpp:29834, 49L, 22c/13u)
REX_HOOK_RAW(sub_82E9A7B0) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82E9A7B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const float f0 = LoadBEF32(base + 0x8208E84Cu);
  const float f13 = LoadBEF32(base + 0x8211499Cu);
  StoreBEF32(base + static_cast<uint32_t>(self + 52u), f0);
  StoreBE32(base + static_cast<uint32_t>(self + 8u), 0u);
  StoreBEF32(base + static_cast<uint32_t>(self + 56u), f0);
  StoreBE32(base + static_cast<uint32_t>(self + 24u), 0u);
  StoreBEF32(base + static_cast<uint32_t>(self + 60u), f13);
  StoreBE32(base + static_cast<uint32_t>(self + 40u), 0u);
  StoreBEF32(base + static_cast<uint32_t>(self + 64u), f13);
  StoreBE32(base + static_cast<uint32_t>(self + 44u), 0x7FFFFFFFu);
  StoreBE32(base + static_cast<uint32_t>(self + 48u), 0x80000001u);
  return;
}

// sub_82F47850 (crackdown2_recomp.26.cpp:32543, 21L, 22c/5u)
REX_HOOK_RAW(sub_82F47850) {
  if (!Wave18NativeHooksEnabled() || !base) {
    __imp__sub_82F47850(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t d = ctx.r4.u32;
  const uint32_t num = static_cast<uint32_t>(a + d - 1u);
  if (d == 0u || (num == 0x80000000u && d == 0xFFFFFFFFu)) {
    __imp__sub_82F47850(ctx, base);
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(static_cast<int32_t>(num) / static_cast<int32_t>(d));
  return;
}
