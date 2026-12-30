// Wave 22 native C++ replacements for Crackdown 2 recompiled functions.
// 180 clean hooks across crackdown2_recomp.*.cpp (<=200L, no VMX/varargs/trap/switch/EH/r13/mftb).
// Every hook is guarded by Wave22NativeHooksEnabled() checking both
// CD2_NO_CPU_PERF_HOOKS and CD2_NO_WAVE22 with matching __imp__sub_* fallback.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace {

inline bool Wave22NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE22");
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

// ===== Wave 22 Part 1 (45 hooks) =====

// sub_82C3ED00 (crackdown2_recomp.139.cpp:23895, 27L, 12c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C3ED00) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C3ED00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 4u) == 0u ||
      LoadBE32(base + self + 12u) == 0xFFFFFFFFu) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t ptr = LoadBE32(base + self + 20u);
  ctx.r3.u64 = LoadBE32(base + ptr + 4u);
}

// sub_8264A508 (crackdown2_recomp.130.cpp:10335, 64L, 12c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_8264A508) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8264A508(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = LoadBE32(base + self + 112u);
  sub_82F24110(ctx, base);
  const uint32_t cmp = ctx.r3.u32;
  const uint32_t clz = (cmp == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(cmp)));
  if (((clz >> 5) & 1u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = self;
  sub_8264A210(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_828A4CE0 (crackdown2_recomp.119.cpp:16154, 82L, 12c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_828A4CE0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_828A4CE0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag_val = LoadBE8(base + self + 384u);
  StoreBE8(base + frame.sp + 80u, 6u);
  StoreBE32(base + frame.sp + 133u, flag_val);
  ctx.r3.u64 = frame.sp + 81u;
  ctx.r4.u64 = LoadBE32(base + 0x8392BC20u + 4u);
  ctx.r5.s64 = 52;
  sub_8230D718(ctx, base);
  const uint32_t guard = LoadBE32(base + 0x83A362F4u);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + 0x83A362F4u, guard | 1u);
    StoreBE32(base + 0x83A362E8u + 0u, 14u);
    StoreBE32(base + 0x83A362E8u + 4u, 0u);
    StoreBE32(base + 0x83A362E8u + 8u, 0u);
  }
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.s64 = 57;
  ctx.r5.u64 = 0x83A362E8u;
  ctx.r6.s64 = 1;
  sub_8281AE88(ctx, base);
}

// sub_82C4B2C0 (crackdown2_recomp.217.cpp:24977, 10L, 12c/5u, dir, i64)
REX_HOOK_RAW(sub_82C4B2C0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C4B2C0(ctx, base);
    return;
  }
  ctx.r5.u64 = LoadBE32(base + ctx.r5.u32);
  ctx.r4.u64 = LoadBE32(base + ctx.r4.u32);
  sub_82C4B188(ctx, base);
}

// sub_82C6DAF0 (crackdown2_recomp.78.cpp:24352, 73L, 12c/5u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C6DAF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C6DAF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t prev = LoadBE32(base + node);
  if (static_cast<int32_t>(LoadBE32(base + prev)) == 259) {
    StoreBE32(base + prev, 0u);
  }
  StoreBE32(base + node, 0u);
  const uint32_t list2 = self + 8u;
  if (node == LoadBE32(base + self + 8u)) {
    const uint32_t head = LoadBE32(base + list2);
    if (head != 0u) {
      if (head == LoadBE32(base + list2 + 4u)) {
        StoreBE32(base + list2 + 4u, 0u);
      }
      StoreBE32(base + list2, LoadBE32(base + head + 4u));
      StoreBE32(base + head + 4u, 0u);
    }
  }
  StoreBE32(base + node + 4u, 0u);
  const uint32_t tail = LoadBE32(base + self + 4u);
  if (tail != 0u) {
    StoreBE32(base + tail + 4u, node);
  } else {
    StoreBE32(base + self, node);
  }
  const uint32_t ret = LoadBE32(base + list2);
  StoreBE32(base + self + 4u, node);
  ctx.r3.u64 = ret;
}

// sub_827024A8 (crackdown2_recomp.175.cpp:12488, 196L, 12c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_827024A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_827024A8(ctx, base);
    return;
  }
  const uint32_t p0 = LoadBE32(base + ctx.r3.u32 + 300u);
  const uint32_t info = LoadBE32(base + p0 + 7588u);
  const uint32_t sub = LoadBE32(base + info + 28u);
  const uint32_t kind = (sub != 0u) ? LoadBE8(base + sub + 32u) : 0u;
  const uint32_t idx = ctx.r4.u32 & 0xFFu;
  switch (kind) {
    case 4u:
      switch (idx) {
        case 0u: ctx.r3.s64 = 40; return;
        case 1u: ctx.r3.s64 = 39; return;
        case 2u: ctx.r3.s64 = 38; return;
        case 3u: ctx.r3.s64 = 37; return;
        default: ctx.r3.s64 = 0; return;
      }
    case 6u:
      switch (idx) {
        case 0u: ctx.r3.s64 = 40; return;
        case 1u: ctx.r3.s64 = 39; return;
        case 2u: {
          const uint32_t p = LoadBE32(base + info + 216u);
          const uint32_t flag = LoadBE8(base + p + 596u);
          ctx.r3.s64 = (flag != 0u) ? 48 : 46;
          return;
        }
        case 3u: {
          const uint32_t p = LoadBE32(base + info + 216u);
          const uint32_t flag = LoadBE8(base + p + 596u);
          ctx.r3.s64 = (flag != 0u) ? 47 : 45;
          return;
        }
        case 4u: ctx.r3.s64 = 38; return;
        case 5u: ctx.r3.s64 = 37; return;
        default: ctx.r3.s64 = 0; return;
      }
    case 8u:
      switch (idx) {
        case 0u: ctx.r3.s64 = 40; return;
        case 1u: ctx.r3.s64 = 39; return;
        case 2u: ctx.r3.s64 = 48; return;
        case 3u: ctx.r3.s64 = 47; return;
        case 4u: ctx.r3.s64 = 46; return;
        case 5u: ctx.r3.s64 = 45; return;
        case 6u: ctx.r3.s64 = 38; return;
        case 7u: ctx.r3.s64 = 37; return;
        default: ctx.r3.s64 = 0; return;
      }
    default:
      ctx.r3.s64 = 0;
      return;
  }
}

// sub_82CE0FB0 (crackdown2_recomp.21.cpp:25502, 10L, 12c/4u, leaf, i64)
REX_HOOK_RAW(sub_82CE0FB0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CE0FB0(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r4.u32 + 52u, 6u);
}

// sub_826D2FE8 (crackdown2_recomp.4.cpp:12047, 106L, 12c/3u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_826D2FE8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_826D2FE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle_ptr = ctx.r4.u32;
  const uint32_t flag = ctx.r6.u32 & 0xFFu;
  const float fval = static_cast<float>(ctx.f1.f64);
  const uint32_t target = LoadBE32(base + handle_ptr);
  if (target == 0u) {
    return;
  }
  for (uint32_t i = 0u; i < 10u; ++i) {
    const uint32_t entry = self + 5792u + (i << 4);
    if (LoadBE32(base + entry) == target) {
      StoreBEF32(base + entry + 4u, fval);
      const uint8_t old_byte = LoadBE8(base + entry + 8u);
      const uint8_t new_byte = static_cast<uint8_t>((old_byte & 0xDFu) | 0x40u | ((flag & 1u) << 5));
      StoreBE8(base + entry + 8u, new_byte);
      break;
    }
  }
  if (flag != 0u) {
    const uint32_t obj = LoadBE32(base + handle_ptr);
    const uint32_t ref = LoadBE32(base + obj + 112u) - 1u;
    StoreBE32(base + obj + 112u, ref);
    if (ref == 0u) {
      ctx.r3.u64 = obj;
      sub_8245C7F0(ctx, base);
    }
    StoreBE32(base + handle_ptr, 0u);
  }
}

// sub_826D7C38 (crackdown2_recomp.73.cpp:12004, 163L, 12c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_826D7C38) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_826D7C38(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx4 = static_cast<int32_t>(static_cast<int16_t>(ctx.r4.u32 & 0xFFFFu));
  const int32_t idx5 = static_cast<int32_t>(static_cast<int16_t>(ctx.r5.u32 & 0xFFFFu));
  const uint32_t arg6 = ctx.r6.u32;
  const uint32_t obj = LoadBE32(base + arg6);
  const uint32_t global_idx = LoadBE32(base + 0x83800D28u);
  if (obj == 0u) {
    return;
  }
  const uint32_t sub = obj + global_idx * 800u;
  const uint32_t b_idx = LoadBE8(base + arg6 + 4u);
  const uint32_t base_idx = LoadBE8(base + sub + 200u);
  if (b_idx < base_idx) {
    return;
  }
  const uint32_t count = LoadBE8(base + sub + 201u);
  const uint32_t diff = b_idx - base_idx;
  if (diff >= count) {
    return;
  }
  const uint32_t sub2 = obj + global_idx * 800u;
  const uint32_t b_idx2 = LoadBE8(base + arg6 + 4u);
  const uint32_t base_idx2 = LoadBE8(base + sub2 + 200u);
  const uint32_t count2 = LoadBE8(base + sub2 + 201u);
  const uint32_t diff2 = b_idx2 - base_idx2;
  uint32_t item = 0u;
  if (diff2 < count2) {
    item = LoadBE32(base + sub2 + 128u + ((diff2 + 70u) << 2));
  }
  const uint16_t flags = LoadBE16(base + item + 92u);
  StoreBE16(base + item + 92u, static_cast<uint16_t>(flags & 0xFFFDu));
  const uint32_t obj2 = LoadBE32(base + arg6);
  StoreBE32(base + obj2 + 8u, LoadBE32(base + obj2 + 8u) | 0x40000u);
  if (idx4 >= 0) {
    const uint32_t arr_base = self + 4480u;
    const uint32_t arr_end = LoadBE32(base + arr_base);
    const int32_t arr_count = static_cast<int32_t>(PpcSraw((arr_end - arr_base) - 16u, 2));
    if (arr_count > idx4) {
      const uint32_t entry = LoadBE32(base + self + ((static_cast<uint32_t>(idx4) + 1124u) << 2));
      if (entry != 0u) {
        StoreBE32(base + entry + 12u, 1u);
        const uint32_t dst = entry + (static_cast<uint32_t>(idx5) << 3);
        StoreBE32(base + dst + 20u, LoadBE32(base + arg6));
        StoreBE32(base + dst + 24u, LoadBE32(base + arg6 + 4u));
      }
    }
  }
  StoreBE8(base + self + 3306u, 0u);
}

// sub_828B4518 (crackdown2_recomp.132.cpp:15980, 130L, 12c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_828B4518) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_828B4518(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 240);
  const uint32_t self = ctx.r3.u32;
  const int64_t arg4_plus_1 = ctx.r4.s64 + 1;
  const uint64_t arg5_full = ctx.r5.u64;
  const uint32_t idx = LoadBE32(base + self + 32u);
  const uint32_t arr = LoadBE32(base + self + 48u);
  const uint32_t item = LoadBE32(base + arr + (idx << 2));
  ctx.r3.u64 = frame.sp + 144u;
  ctx.r4.u64 = 0x82145F24u;
  ctx.r5.u64 = item + 329u;
  ctx.r6.s64 = arg4_plus_1;
  sub_822ACA60(ctx, base);
  ctx.r3.u64 = frame.sp + 112u;
  ctx.r4.u64 = 0x821647B0u;
  ctx.r5.u64 = frame.sp + 144u;
  sub_8264EDF8(ctx, base);
  const uint32_t str_obj = ctx.r3.u32;
  const uint32_t cstr = (LoadBE32(base + str_obj + 24u) < 16u)
                            ? (str_obj + 4u)
                            : LoadBE32(base + str_obj + 4u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = cstr;
  ctx.r5.u64 = arg5_full;
  ctx.r6.s64 = 0;
  sub_828F2D68(ctx, base);
  if (LoadBE32(base + frame.sp + 136u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 116u);
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + frame.sp + 132u, 0u);
  StoreBE32(base + frame.sp + 136u, 15u);
  StoreBE8(base + frame.sp + 116u, 0u);
  if (LoadBE8(base + self + 324u) == 0u) {
    ctx.r3.s64 = 27;
    ctx.r4.u64 = static_cast<uint32_t>(arg5_full) & 0xFFu;
    ctx.r5.s64 = 0;
    sub_828950E8(ctx, base);
    StoreBE8(base + self + 324u, 1u);
  }
}

// sub_82BA8F20 (crackdown2_recomp.129.cpp:23671, 35L, 12c/3u, dir, fp,i64)
REX_HOOK_RAW(sub_82BA8F20) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BA8F20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  StoreBEF32(base + frame.sp + 124u, static_cast<float>(ctx.f1.f64));
  ctx.r4.u64 = frame.sp + 124u;
  ctx.r5.s64 = 4;
  ctx.r6.s64 = 1;
  sub_82BA8BB0(ctx, base);
}

// sub_82DC22A8 (crackdown2_recomp.161.cpp:28371, 58L, 12c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82DC22A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DC22A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self + 108u);
  if (idx >= count) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0x820C4A8Cu;
    ctx.r5.u64 = idx;
    ctx.r6.u64 = count;
    sub_82399460(ctx, base);
    ctx.r3.u64 = self + 40u;
    return;
  }
  const uint32_t off = (count - idx - 1u) << 4;
  ctx.r3.u64 = LoadBE32(base + self + 104u) + off;
}

// sub_82E835A8 (crackdown2_recomp.58.cpp:30600, 56L, 12c/3u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E835A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E835A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t pos = ctx.r4.u32;
  const uint32_t out_ptr = ctx.r5.u32;
  const uint32_t obj = LoadBE32(base + self);
  const uint32_t pages = LoadBE32(base + obj + 12u);
  const uint32_t page0 = LoadBE32(base + pages + ((pos >> 10) & 0x3FFFFCu));
  const int32_t b0 = static_cast<int8_t>(LoadBE8(base + page0 + (pos & 0xFFFu)));
  if ((b0 & 1) == 0) {
    StoreBE32(base + out_ptr, static_cast<uint32_t>(b0 >> 1));
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t pos1 = pos + 1u;
  const uint32_t page1 = LoadBE32(base + pages + ((pos1 >> 10) & 0x3FFFFCu));
  const int32_t b1 = static_cast<int8_t>(LoadBE8(base + page1 + (pos1 & 0xFFFu)));
  const uint32_t combined = (static_cast<uint32_t>(b1) << 7) |
                            (static_cast<uint32_t>(b0 >> 1) & 0x7Fu);
  StoreBE32(base + out_ptr, combined);
  ctx.r3.s64 = 2;
}

// sub_82F269E8 (crackdown2_recomp.45.cpp:32785, 90L, 12c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82F269E8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F269E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t ch = ctx.r3.u32;
  const uint32_t file = ctx.r4.u32;
  const uint32_t count_ptr = ctx.r5.u32;
  const uint32_t flags = LoadBE32(base + file + 12u);
  if ((flags & 0x40u) != 0u && LoadBE32(base + file + 8u) == 0u) {
    StoreBE32(base + count_ptr, LoadBE32(base + count_ptr) + 1u);
    return;
  }
  const int32_t cnt = static_cast<int32_t>(LoadBE32(base + file + 4u) - 1u);
  StoreBE32(base + file + 4u, static_cast<uint32_t>(cnt));
  uint32_t ret = 0u;
  if (cnt >= 0) {
    const uint32_t ptr = LoadBE32(base + file);
    StoreBE8(base + ptr, static_cast<uint8_t>(ch & 0xFFu));
    StoreBE32(base + file, LoadBE32(base + file) + 1u);
    ret = ch & 0xFFu;
    ctx.r3.u64 = ret;
  } else {
    ctx.r3.s64 = static_cast<int8_t>(ch & 0xFFu);
    ctx.r4.u64 = file;
    sub_82F25C28(ctx, base);
    ret = ctx.r3.u32;
  }
  if (static_cast<int32_t>(ret) == -1) {
    StoreBE32(base + count_ptr, 0xFFFFFFFFu);
  } else {
    StoreBE32(base + count_ptr, LoadBE32(base + count_ptr) + 1u);
  }
}

// sub_82F2F670 (crackdown2_recomp.159.cpp:31190, 62L, 12c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82F2F670) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F2F670(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t ch_full = ctx.r3.u64;
  const uint32_t file = ctx.r4.u32;
  const uint32_t count_ptr = ctx.r5.u32;
  const uint32_t flags = LoadBE32(base + file + 12u);
  if ((flags & 0x40u) != 0u && LoadBE32(base + file + 8u) == 0u) {
    StoreBE32(base + count_ptr, LoadBE32(base + count_ptr) + 1u);
    return;
  }
  ctx.r3.u64 = ch_full;
  ctx.r4.u64 = file;
  sub_82F37040(ctx, base);
  if ((ctx.r3.u32 & 0xFFFFu) == 0xFFFFu) {
    StoreBE32(base + count_ptr, 0xFFFFFFFFu);
  } else {
    StoreBE32(base + count_ptr, LoadBE32(base + count_ptr) + 1u);
  }
}

// sub_823D8D80 (crackdown2_recomp.192.cpp:4243, 62L, 12c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_823D8D80) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_823D8D80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  sub_823D8EB8(ctx, base);
  const uint32_t cur = LoadBE32(base + self + 12u);
  StoreBE32(base + self + 16u, target);
  int32_t rem = static_cast<int32_t>(cur - target);
  while (rem > 0) {
    ctx.r3.u64 = self;
    sub_823D8F30(ctx, base);
    --rem;
  }
}

// sub_82447AA0 (crackdown2_recomp.164.cpp:5660, 58L, 12c/2u, dir, i64,carry)
REX_HOOK_RAW(sub_82447AA0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82447AA0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r3.s64 = 16;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  StoreBE32(base + obj + 4u, arg3);
  StoreBE64(base + obj + 8u, arg4);
  StoreBE32(base + obj, 0x82102268u);
  ctx.r3.u64 = obj;
}

// sub_82764888 (crackdown2_recomp.187.cpp:12881, 57L, 12c/2u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82764888) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82764888(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const double num = static_cast<double>(LoadBEF32(base + self + ((idx + 5u) << 2)));
  const uint32_t b = LoadBE8(base + self + idx + 44u);
  uint32_t val = 0u;
  if (b < 49u) {
    const uint32_t tbl = LoadBE32(base + 0x83800FDCu);
    const uint32_t row = LoadBE32(base + tbl + ((idx + 7u) << 2));
    val = LoadBE32(base + row + ((b + 11u) << 2));
  }
  const double den = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(val))));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(num / den));
}

// sub_82AA09F0 (crackdown2_recomp.167.cpp:21735, 48L, 12c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82AA09F0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82AA09F0(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  if (((a & 0x18u) != 0u && (b & 0x18u) != 0u) ||
      ((a & 0x6u) != 0u && (b & 0x1u) != 0u)) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 = 1;
}

// sub_82B56A98 (crackdown2_recomp.232.cpp:23246, 70L, 12c/2u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82B56A98) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B56A98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  uint32_t cur = LoadBE32(base + self + 4u);
  while (cur != 0u) {
    const uint32_t tbl = LoadBE32(base + self);
    const uint32_t next = LoadBE32(base + cur);
    ctx.r3.u64 = LoadBE32(base + tbl + 1444u);
    ctx.r4.u64 = cur;
    ctx.ctr.u64 = LoadBE32(base + tbl + 1436u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    cur = next;
  }
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
}

// sub_82B925F8 (crackdown2_recomp.20.cpp:24039, 41L, 12c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B925F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B925F8(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t off = (idx << 2) & 0x3FFFCu;
  const uint32_t cur_max = LoadBE32(base + 0x832C1C10u);
  StoreBE32(base + 0x832C0C10u + off, ctx.r4.u32);
  StoreBE32(base + 0x832BFC10u + off, ctx.r5.u32);
  StoreBE32(base + 0x832BEC10u + off, ctx.r6.u32);
  if (cur_max < idx) {
    StoreBE32(base + 0x832C1C10u, idx);
  }
}

// sub_82D08CB0 (crackdown2_recomp.171.cpp:26731, 66L, 12c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D08CB0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D08CB0(ctx, base);
    return;
  }
  const uint32_t table = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t hi = static_cast<uint32_t>((static_cast<uint64_t>(key) * 356059465u) >> 32);
  const uint32_t bucket = key - (hi >> 4) * 193u;
  uint32_t node = LoadBE32(base + table + ((bucket + 10u) << 2));
  while (node != 0u) {
    if (LoadBE32(base + node + 4u) == key) {
      const uint32_t slot = node + 8u;
      if (slot == 0u) {
        ctx.r3.s64 = 0;
        return;
      }
      const uint32_t obj = LoadBE32(base + slot);
      StoreBE32(base + obj + 92u, LoadBE32(base + obj + 92u) + 1u);
      ctx.r3.u64 = obj;
      return;
    }
    node = LoadBE32(base + node);
  }
  ctx.r3.s64 = 0;
}

// sub_82D9BFF0 (crackdown2_recomp.183.cpp:28011, 95L, 12c/2u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D9BFF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D9BFF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t y = ctx.r5.u32;
  const uint32_t color = ctx.r6.u32;
  if (x >= LoadBE32(base + self + 4u) || y >= LoadBE32(base + self + 8u)) {
    return;
  }
  const int32_t fmt = static_cast<int32_t>(LoadBE32(base + self));
  if (fmt >= 10) {
    return;
  }
  const uint32_t row = LoadBE32(base + self + 16u) + LoadBE32(base + self + 12u) * y;
  switch (fmt) {
    case 1:
      StoreBE32(base + row + (x << 2), __builtin_bswap32(color));
      return;
    case 2: {
      const uint32_t p = row + x * 3u;
      StoreBE8(base + p + 0u, static_cast<uint8_t>(color & 0xFFu));
      StoreBE8(base + p + 1u, static_cast<uint8_t>((color >> 8) & 0xFFu));
      StoreBE8(base + p + 2u, static_cast<uint8_t>((color >> 16) & 0xFFu));
      return;
    }
    case 8:
      StoreBE8(base + row + x, static_cast<uint8_t>(color & 0xFFu));
      return;
    case 9:
      StoreBE8(base + row + x, static_cast<uint8_t>((color >> 24) & 0xFFu));
      return;
    default:
      return;
  }
}

// sub_823AE048 (crackdown2_recomp.185.cpp:3731, 12L, 12c/1u, leaf, i64)
REX_HOOK_RAW(sub_823AE048) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_823AE048(ctx, base);
    return;
  }
  const uint32_t mmio_addr = (ctx.r3.u32 + 0x1FF20000u) << 2;
  ctx.r3.u64 = REX_MM_LOAD_U32(mmio_addr);
}

// sub_82937FC8 (crackdown2_recomp.192.cpp:16829, 15L, 12c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82937FC8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82937FC8(ctx, base);
    return;
  }
  if (ctx.r4.u32 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  sub_82937C58(ctx, base);
}

// sub_82B761F0 (crackdown2_recomp.20.cpp:23748, 75L, 12c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_82B761F0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B761F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  switch (ctx.r3.u32) {
    case 0u: ctx.r3.s64 = 0; return;
    case 1u: ctx.r3.s64 = 2; return;
    case 2u: ctx.r3.s64 = 4; return;
    case 3u: ctx.r3.s64 = 5; return;
    default:
      ctx.r3.s64 = 0;
      ctx.r4.u64 = 0x82055000u;
      ctx.r5.u64 = 0x820FED9Cu;
      ctx.r6.u64 = 0x82069210u;
      ctx.r7.s64 = 5399;
      sub_82A625A0(ctx, base);
      ctx.r3.s64 = 6;
      return;
  }
}

// sub_8220EB50 (crackdown2_recomp.192.cpp:260, 134L, 11c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_8220EB50) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8220EB50(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t slot = self + 124u;
  uint32_t p = LoadBE32(base + self + 136u);
  p = (p != 0u) ? (p - 28u) : 0u;
  const uint32_t obj = p + 5424u;
  const uint32_t sub_ptr = LoadBE32(base + obj + 1468u);
  uint32_t target = 0u;
  if (sub_ptr != 0u && (sub_ptr - 28u) != 0u) {
    target = LoadBE32(base + obj + 1468u);
  } else {
    target = LoadBE32(base + obj + 1436u);
  }
  if (target == 0u || (target - 28u) == 0u) {
    ctx.r3.u64 = 0;
    return;
  }
  uint32_t p1 = LoadBE32(base + slot + 12u);
  p1 = (p1 != 0u) ? (p1 - 28u) : 0u;
  ctx.r3.u64 = p1 + 5424u;
  sub_822E7B78(ctx, base);
  const uint32_t b_ret = ctx.r3.u32 & 0xFFu;
  uint32_t p2 = LoadBE32(base + slot + 12u);
  p2 = (p2 != 0u) ? (p2 - 28u) : 0u;
  uint32_t p3 = LoadBE32(base + slot + 12u);
  p3 = (p3 != 0u) ? (p3 - 28u) : 0u;
  const uint32_t b8 = LoadBE8(base + p3 + 6930u);
  const uint32_t b10 = LoadBE8(base + p2 + 5760u);
  const uint32_t any = b_ret | ((b8 >> 3) & 1u) | ((b10 >> 6) & 1u);
  ctx.r3.u64 = (any != 0u) ? 1u : 0u;
}

// sub_82280688 (crackdown2_recomp.179.cpp:1229, 114L, 11c/11u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82280688) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82280688(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  ctx.r3.u64 = ctx.r5.u64;
  sub_82C3E028(ctx, base);
  const uint32_t slot = ctx.r3.u32;
  if (idx < 0 || static_cast<uint32_t>(idx) >= LoadBE32(base + self + 8u)) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t g = LoadBE32(base + 0x832D4330u);
  if (slot >= LoadBE32(base + g + 16u)) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t entry = LoadBE32(base + self + 52u) + slot * 28u;
  const uint32_t off = static_cast<uint32_t>(idx) << 2;
  const double a = static_cast<double>(LoadBEF32(base + LoadBE32(base + self + 40u) + off));
  const uint32_t arr1 = LoadBE32(base + entry + 4u);
  const double b = static_cast<double>(LoadBEF32(base + arr1 + off));
  StoreBEF32(base + arr1 + off, static_cast<float>(a + b));
  const uint32_t arr_reset = LoadBE32(base + entry + 24u);
  StoreBEF32(base + arr_reset + off, LoadBEF32(base + 0x832D5078u));
  const uint32_t arr2 = LoadBE32(base + entry + 4u);
  const double d = static_cast<double>(LoadBEF32(base + entry + 8u));
  const double e = static_cast<double>(LoadBEF32(base + arr2 + off));
  StoreBEF32(base + entry + 8u, static_cast<float>(e + d));
  ctx.r3.s64 = 1;
}

// sub_82437DC8 (crackdown2_recomp.181.cpp:5604, 67L, 11c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_82437DC8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82437DC8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t stream = LoadBE32(base + self);
  const uint32_t vtbl = LoadBE32(base + stream);
  const uint32_t ios = stream + LoadBE32(base + vtbl + 4u);
  if ((LoadBE32(base + ios + 16u) & 2u) != 0u) {
    ctx.r3.u64 = stream;
    sub_82642820(ctx, base);
  }
  const uint32_t stream2 = LoadBE32(base + self);
  const uint32_t vtbl2 = LoadBE32(base + stream2);
  const uint32_t ios2 = stream2 + LoadBE32(base + vtbl2 + 4u);
  const uint32_t buf = LoadBE32(base + ios2 + 40u);
  if (buf != 0u) {
    ctx.r3.u64 = buf + 4u;
    sub_82F164B8(ctx, base);
  }
}

// sub_82459250 (crackdown2_recomp.136.cpp:5910, 87L, 11c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_82459250) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82459250(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t guard = LoadBE32(base + 0x83A3F2CCu);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3F2C8u);
    return;
  }
  StoreBE32(base + 0x83A3F2CCu, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 == 0u) {
    StoreBE32(base + 0x83A3F2C8u, 0u);
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r4.s64 = 1027;
  ctx.r5.u64 = 0x820F4998u;
  ctx.r6.s64 = 960;
  sub_8264A890(ctx, base);
  StoreBE32(base + 0x83A3F2C8u, ctx.r3.u32);
}

// sub_824A89C8 (crackdown2_recomp.110.cpp:6611, 123L, 11c/11u, dir, fp,i64)
REX_HOOK_RAW(sub_824A89C8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_824A89C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  sub_824A4BC0(ctx, base);
  StoreBE32(base + self + 0u, 0x82108C08u);
  StoreBE32(base + self + 24u, 0x8210B4D8u);
  StoreBE32(base + self + 28u, 0x8210BEB0u);
  StoreBE32(base + self + 48u, 0x82108D88u);
  StoreBE32(base + self + 124u, 0u);
  StoreBE32(base + self + 56u, 0x8212CED0u);
  StoreBE8(base + self + 128u, 0u);
  const uint32_t w_bits = LoadBE32(base + 0x8208E84Cu);
  StoreBE32(base + self + 144u, LoadBE32(base + 0x8383A850u));
  StoreBE32(base + self + 148u, LoadBE32(base + 0x8383A854u));
  StoreBE32(base + self + 152u, LoadBE32(base + 0x8383A858u));
  StoreBE32(base + self + 156u, w_bits);
  StoreBE32(base + self + 160u, LoadBE32(base + 0x8383A850u));
  StoreBE32(base + self + 164u, LoadBE32(base + 0x8383A854u));
  StoreBE32(base + self + 168u, LoadBE32(base + 0x8383A858u));
  StoreBE32(base + self + 172u, w_bits);
  StoreBE32(base + self + 180u, 0u);
  ctx.r3.u64 = self;
}

// sub_824D9A38 (crackdown2_recomp.70.cpp:6572, 73L, 11c/11u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_824D9A38) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_824D9A38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t vtbl = LoadBE32(base + self + 24u);
  ctx.r3.u64 = self + 24u;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (LoadBE8(base + self + 901u) == 0u) {
    ctx.r3.u64 = self;
    sub_824D9AB0(ctx, base);
    uint32_t mgr = LoadBE32(base + 0x83800944u);
    if (mgr == 0u) {
      ctx.r3.u64 = 0;
      sub_822C4D18(ctx, base);
      mgr = LoadBE32(base + 0x83800944u);
    }
    ctx.r3.u64 = mgr;
    ctx.r4.u64 = self;
    sub_823CC5D8(ctx, base);
  }
}

// sub_8268C0A0 (crackdown2_recomp.70.cpp:11040, 112L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_8268C0A0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8268C0A0(ctx, base);
    return;
  }
  const uint32_t sp = ctx.r1.u32;
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t target = (arg4 != 0u) ? (arg4 + 28u) : 0u;
  StoreBE32(base + sp - 4u, target);
  StoreBE32(base + sp - 16u, 0x82155680u);
  if (target != 0u) {
    const uint32_t sentinel = sp - 16u;
    StoreBE32(base + sp - 8u, target + 4u);
    const uint32_t old_prev = LoadBE32(base + target + 8u);
    StoreBE32(base + sp - 12u, old_prev);
    StoreBE32(base + target + 8u, sentinel);
    StoreBE32(base + LoadBE32(base + sp - 12u) + 8u, sentinel);
  }
  const uint32_t self_node = self + 168u;
  if (LoadBE32(base + self + 180u) != 0u) {
    const uint32_t s_prev = LoadBE32(base + self_node + 8u);
    const uint32_t s_next = LoadBE32(base + self_node + 4u);
    StoreBE32(base + s_prev + 4u, s_next);
    const uint32_t s_prev2 = LoadBE32(base + self_node + 8u);
    const uint32_t s_next2 = LoadBE32(base + self_node + 4u);
    StoreBE32(base + s_next2 + 8u, s_prev2);
  }
  const uint32_t cur_target = LoadBE32(base + sp - 4u);
  StoreBE32(base + self_node + 12u, cur_target);
  if (cur_target == 0u) {
    return;
  }
  StoreBE32(base + self_node + 8u, cur_target + 4u);
  const uint32_t t_prev = LoadBE32(base + cur_target + 8u);
  StoreBE32(base + self_node + 4u, t_prev);
  StoreBE32(base + cur_target + 8u, self_node);
  const uint32_t s_next = LoadBE32(base + self_node + 4u);
  StoreBE32(base + s_next + 8u, self_node);
  if (LoadBE32(base + sp - 4u) == 0u) {
    return;
  }
  const uint32_t g_next = LoadBE32(base + sp - 8u);
  const uint32_t g_prev = LoadBE32(base + sp - 12u);
  StoreBE32(base + g_next + 4u, g_prev);
  const uint32_t g_prev2 = LoadBE32(base + sp - 12u);
  const uint32_t g_next2 = LoadBE32(base + sp - 8u);
  StoreBE32(base + g_prev2 + 8u, g_next2);
}

// sub_82812B48 (crackdown2_recomp.232.cpp:15464, 141L, 11c/11u, dir, i64,carry)
REX_HOOK_RAW(sub_82812B48) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82812B48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  constexpr uint32_t kBase = 0x83901180u;
  uint32_t p = kBase;
  do {
    for (uint32_t i = 0u; i < 1024u; ++i) {
      StoreBE32(base + p, 0u);
      p += 8u;
    }
  } while (static_cast<int32_t>(p) < static_cast<int32_t>(kBase + 131072u));
  uint32_t p2 = kBase + 131072u + 32764u;
  for (uint32_t i = 0u; i < 4u; ++i) {
    StoreBE32(base + p2 + 20u, 0u);
    p2 += 4u;
    StoreBE32(base + p2, 0u);
  }
  sub_82812D20(ctx, base);
  for (uint32_t idx = 0u; idx < 16u; ++idx) {
    const uint32_t vec = 0x839291B0u + idx * 336u;
    uint32_t dst = vec + 16u;
    const uint32_t end = LoadBE32(base + vec);
    uint32_t src = dst + (static_cast<uint32_t>(PpcSraw(end - dst, 4)) << 4);
    while (src != end) {
      StoreBE32(base + dst + 0u, LoadBE32(base + src + 0u));
      StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
      StoreBE32(base + dst + 8u, LoadBE32(base + src + 8u));
      StoreBE32(base + dst + 12u, LoadBE32(base + src + 12u));
      src += 16u;
      dst += 16u;
    }
    StoreBE32(base + vec, dst);
  }
}

// sub_8283D670 (crackdown2_recomp.53.cpp:14333, 75L, 11c/11u, dir, i64)
REX_HOOK_RAW(sub_8283D670) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8283D670(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4_full = ctx.r4.u64;
  const uint64_t arg5_full = ctx.r5.u64;
  sub_82829C08(ctx, base);
  StoreBE32(base + ctx.r3.u32 + 560u, 0x82102E64u);
  StoreBE32(base + self + 564u, 3u);
  StoreBE32(base + self + 0u, 0x8215B1C8u);
  StoreBE32(base + self + 560u, 0x8215D008u);
  StoreBE32(base + self + 568u, static_cast<uint32_t>(arg4_full));
  StoreBE32(base + self + 572u, 0u);
  StoreBE8(base + self + 576u, 0xFFu);
  StoreBE8(base + self + 577u, static_cast<uint8_t>(arg5_full & 0xFFu));
  StoreBE32(base + self + 580u, 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4_full;
  ctx.r5.u64 = arg5_full;
  sub_8283E1F0(ctx, base);
  ctx.r3.u64 = self;
}

// sub_828AF220 (crackdown2_recomp.102.cpp:16468, 138L, 11c/11u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_828AF220) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_828AF220(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  constexpr uint32_t kLock = 0x832AF160u;
  ctx.r3.u64 = kLock;
  ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + kLock));
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t obj = LoadBE32(base + 0x83801688u);
  const uint32_t state = LoadBE32(base + 0x83092154u);
  StoreBE8(base + obj + 324u, 1u);
  switch (state) {
    case 0u:
      ctx.r3.u64 = obj;
      ctx.r4.s64 = 0;
      sub_828F2A70(ctx, base);
      break;
    case 4u:
    case 5u:
      StoreBE8(base + 0x8380170Eu, 0u);
      ctx.r3.u64 = LoadBE32(base + 0x8380175Cu);
      sub_828AE5C0(ctx, base);
      ctx.r3.u64 = LoadBE32(base + 0x83801688u) + 328u;
      sub_828BC0B0(ctx, base);
      sub_828AE490(ctx, base);
      break;
    case 6u: {
      const uint32_t ptr = LoadBE32(base + 0x83801684u);
      if (ptr != 0u) {
        StoreBE8(base + ptr + 21u, 1u);
      }
      break;
    }
    default:
      break;
  }
  ctx.r3.u64 = kLock;
  ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + kLock) + 12u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_8291D410 (crackdown2_recomp.133.cpp:17013, 56L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_8291D410) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8291D410(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t bit = ctx.r4.u32;
  uint32_t src = ctx.r5.u32 - 4u;
  uint32_t count = ctx.r6.u32;
  do {
    const uint32_t word_idx = (bit >> 5) & 0x7FFFFFFu;
    src += 4u;
    const uint32_t val = LoadBE32(base + src) & 1u;
    const uint32_t shift = bit & 31u;
    const uint32_t addr = self + ((word_idx + 2528u) << 2);
    const uint32_t old = LoadBE32(base + addr);
    const uint32_t mask = PpcSlw(1u, shift);
    StoreBE32(base + addr, (old & ~mask) | PpcSlw(val, shift));
    ++bit;
    --count;
  } while (count != 0u);
  StoreBE64(base + self + 32u, LoadBE64(base + self + 32u) | (1ULL << 56));
}

// sub_82933020 (crackdown2_recomp.39.cpp:18018, 81L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82933020) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82933020(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t status = LoadBE32(base + self + 4u);
  if ((status & 0x30000u) != 0u) {
    StoreBE32(base + self + 4u, status | 0x10000u);
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t count = LoadBE32(base + self);
  if (count != 0u) {
    uint32_t i = 0u;
    do {
      const uint32_t elem = LoadBE32(base + self + 8u) + i * 96u;
      const uint32_t bit = LoadBE16(base + elem + 80u);
      const uint32_t reg_idx = (bit >> 5) & 0x7FFFFFFu;
      const uint32_t reg_addr = (reg_idx + 0x1FFA8690u) << 2;
      const uint32_t val = PpcSlw(1u, bit & 31u);
      REX_MM_STORE_U32(reg_addr, __builtin_bswap32(val));
      std::atomic_thread_fence(std::memory_order_seq_cst);
      ++i;
    } while (i < LoadBE32(base + self));
  }
  StoreBE32(base + self + 4u, LoadBE32(base + self + 4u) | 0x10000u);
  ctx.r3.s64 = 0;
}

// sub_82B898F8 (crackdown2_recomp.45.cpp:23182, 82L, 11c/11u, dir, i64)
REX_HOOK_RAW(sub_82B898F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B898F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_82B8A5A0(ctx, base);
  StoreBE32(base + 0x832BD534u + 0u, LoadBE32(base + 0x832BCD04u + 0u));
  StoreBE32(base + 0x832BD534u + 4u, LoadBE32(base + 0x832BCD04u + 4u));
  StoreBE32(base + 0x832BD534u + 8u, LoadBE32(base + 0x832BCD04u + 8u));
  for (uint32_t i = 0u; i < 20u; ++i) {
    StoreBE32(base + 0x832BD350u + (i << 2), 0x0000FFFEu);
  }
  StoreBE32(base + 0x832BD5E8u, 0x000FD4FFu);
  StoreBE32(base + 0x832BD5B0u, 0x000FFFFFu);
}

// sub_82BA47B8 (crackdown2_recomp.125.cpp:24409, 23L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BA47B8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BA47B8(ctx, base);
    return;
  }
  const uint32_t start = ctx.r3.u32;
  uint32_t p = start;
  while (LoadBE8(base + p) != 0u) {
    ++p;
  }
  ctx.r3.u64 = p - start;
}

// sub_82BD1448 (crackdown2_recomp.214.cpp:23897, 17L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BD1448) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BD1448(ctx, base);
    return;
  }
  const uint32_t p = LoadBE32(base + ctx.r4.u32 + 84u);
  const uint8_t val = (p != 0u) ? LoadBE8(base + p + 40u) : 0u;
  StoreBE8(base + ctx.r3.u32, val);
}

// sub_82BD1588 (crackdown2_recomp.235.cpp:23276, 43L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BD1588) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BD1588(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + self + 152u));
  int32_t found = -1;
  if (count > 0) {
    const uint32_t arr = LoadBE32(base + self + 148u);
    for (int32_t i = 0; i < count; ++i) {
      if (LoadBE32(base + arr + (static_cast<uint32_t>(i) << 2)) == target) {
        found = i;
        break;
      }
    }
  }
  const uint32_t arr2 = LoadBE32(base + self + 148u);
  StoreBE32(base + arr2 + (static_cast<uint32_t>(found) << 2), 0u);
}

// sub_82C4DF38 (crackdown2_recomp.235.cpp:24668, 30L, 11c/11u, leaf, i64)
REX_HOOK_RAW(sub_82C4DF38) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C4DF38(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x82080E98u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 28u, 0u);
  StoreBE8(base + self + 32u, 0u);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 0u);
}

// sub_82C7C680 (crackdown2_recomp.52.cpp:26327, 53L, 11c/11u, dir, i64)
REX_HOOK_RAW(sub_82C7C680) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C7C680(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  ctx.r3.u64 = self + 244u;
  sub_82C85340(ctx, base);
  ctx.r3.u64 = self + 304u;
  sub_82C85340(ctx, base);
  ctx.r3.u64 = self + 184u;
  sub_82C85340(ctx, base);
  ctx.r3.u64 = self + 364u;
  sub_82C85340(ctx, base);
  StoreBE32(base + self + 1188u, LoadBE32(base + self + 1188u) & 0xFF0FFFFFu);
}

// sub_82CE0DF0 (crackdown2_recomp.186.cpp:25806, 57L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82CE0DF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CE0DF0(ctx, base);
    return;
  }
  const uint32_t table = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t hi = static_cast<uint32_t>((static_cast<uint64_t>(key) * 138547333u) >> 32);
  const uint32_t q = (((key - hi) >> 1) + hi) >> 4;
  const uint32_t bucket = key - ((q << 5) - q);
  uint32_t node = LoadBE32(base + table + ((bucket + 1u) << 2));
  while (node != 0u) {
    if (LoadBE32(base + node + 8u) == key) {
      ctx.r3.u64 = node + 16u;
      return;
    }
    node = LoadBE32(base + node);
  }
  ctx.r3.s64 = 0;
}

// ===== Wave 22 Part 2 (45 hooks) =====

// sub_82CEAF88 (crackdown2_recomp.156.cpp:25503, 34L, 11c/11u, dir, i64)
REX_HOOK_RAW(sub_82CEAF88) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CEAF88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t arg_r3 = ctx.r3.u64;
  const uint32_t mgr = LoadBE32(base + 0x832E129Cu);
  ctx.r3.u64 = static_cast<uint32_t>(mgr + 4u);
  ctx.r4.u64 = arg_r3;
  sub_82CEB2A8(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82CEB1C8 (crackdown2_recomp.58.cpp:26503, 74L, 11c/11u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82CEB1C8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CEB1C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t arg_r3 = ctx.r3.u64;
  const uint32_t mgr = LoadBE32(base + 0x832E129Cu);
  ctx.r3.u64 = static_cast<uint32_t>(mgr + 4u);
  ctx.r4.u64 = arg_r3;
  sub_82CD9E28(ctx, base);
  const uint64_t obj64 = ctx.r3.u64;
  const uint32_t obj = static_cast<uint32_t>(obj64);
  if (obj != 0u) {
    uint32_t vtbl = LoadBE32(base + obj);
    ctx.ctr.u64 = LoadBE32(base + vtbl + 140u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj64;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj64;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_82DC2600 (crackdown2_recomp.204.cpp:27130, 48L, 11c/11u, leaf, i64,carry)
REX_HOOK_RAW(sub_82DC2600) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DC2600(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t container = ctx.r4.u32;
  const uint32_t table = LoadBE32(base + container);
  uint32_t first_word = 0u;
  uint32_t idx = 0u;
  if (table != 0u) {
    uint32_t entry_ptr = table + 8u;
    do {
      if (static_cast<int32_t>(LoadBE32(base + entry_ptr)) != -2) {
        break;
      }
      const uint32_t max_idx = LoadBE32(base + table + 4u);
      idx += 1u;
      entry_ptr += 32u;
      if (idx > max_idx) {
        break;
      }
    } while (true);
    first_word = container;
  }
  StoreBE32(base + out, first_word);
  StoreBE32(base + out + 4u, idx);
}

// sub_82F189F8 (crackdown2_recomp.111.cpp:30671, 10L, 11c/11u, dir, i64)
REX_HOOK_RAW(sub_82F189F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F189F8(ctx, base);
    return;
  }
  ctx.r7.u64 = ctx.r6.u64;
  ctx.r6.s64 = 0;
  sub_82F18948(ctx, base);
}

// sub_82647F98 (crackdown2_recomp.108.cpp:10047, 64L, 11c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82647F98) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82647F98(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 352);
  const uint32_t buf = frame.sp + 80u;
  uint32_t src = ctx.r3.u32;
  uint32_t i = 0u;
  if (LoadBE16(base + src) != 0u) {
    do {
      if (i >= 255u) {
        break;
      }
      const uint16_t ch = LoadBE16(base + src);
      src += 2u;
      const uint16_t next = LoadBE16(base + src);
      StoreBE8(base + buf + i, static_cast<uint8_t>(ch & 0xFFu));
      i += 1u;
      if (next == 0u) {
        break;
      }
    } while (true);
  }
  StoreBE8(base + buf + i, 0u);
  ctx.r3.u64 = buf;
  sub_829561E0(ctx, base);
}

// sub_82774DF0 (crackdown2_recomp.210.cpp:12849, 171L, 11c/10u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82774DF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82774DF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = static_cast<uint32_t>(self64);
  const float prev = LoadBEF32(base + self + 632u);
  StoreBEF32(base + self + 636u, prev);
  ctx.f2.f64 = static_cast<double>(LoadBEF32(base + 0x83206644u));
  sub_82F18B08(ctx, base);
  const double f12 = static_cast<double>(LoadBEF32(base + self + 636u));
  const double f0 = static_cast<double>(LoadBEF32(base + self + 652u));
  const float f13_s = static_cast<float>(ctx.f1.f64);
  const double f13 = static_cast<double>(f13_s);
  StoreBEF32(base + self + 632u, f13_s);
  const auto in_range = [&](double x) -> bool {
    if (std::isnan(x) || std::isnan(f0) || !(x > f0)) {
      return false;
    }
    const double hi = static_cast<double>(LoadBEF32(base + self + 656u));
    return !std::isnan(hi) && (x < hi);
  };
  const bool prev_in = in_range(f12);
  const bool cur_in = in_range(f13);
  if (!prev_in && cur_in) {
    ctx.r3.u64 = self64;
    sub_82775298(ctx, base);
    return;
  }
  if (prev_in && !cur_in) {
    ctx.r3.u64 = self64;
    sub_827753C0(ctx, base);
  }
}

// sub_827D8598 (crackdown2_recomp.105.cpp:15037, 101L, 11c/10u, dir, fp,i64)
REX_HOOK_RAW(sub_827D8598) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_827D8598(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  sub_821FA6C0(ctx, base);
  StoreBE32(base + 0x838FF0C0u + 4u, 0u);
  const double f13 = static_cast<double>(LoadBEF32(base + 0x820F8D04u));
  const float f0 = LoadBEF32(base + 0x820F7680u);
  uint32_t seed = LoadBE32(base + 0x838FF0C0u);
  seed = static_cast<uint32_t>(seed * 0x41C64E6Du + 12345u);
  StoreBE32(base + 0x838FF0C0u, seed);
  const double f12 = static_cast<double>(LoadBEF32(base + self + 908u));
  const double f11 = static_cast<double>(LoadBEF32(base + self + 912u));
  const uint32_t r9 = LoadBE16(base + 0x838FF0C0u) & 0x7FFFu;
  StoreBEF32(base + self + 916u, f0);
  const double f7 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(r9))));
  const double f10 = static_cast<double>(static_cast<float>(f11 - f12));
  const double f6 = static_cast<double>(static_cast<float>(f7 * f13));
  const float f5 = static_cast<float>(std::fma(f6, f10, f12));
  StoreBEF32(base + self + 920u, f5);
  ctx.r3.u64 = static_cast<uint32_t>(self + 32u);
  ctx.r4.s64 = 2;
  sub_8282DB78(ctx, base);
}

// sub_8293AA70 (crackdown2_recomp.191.cpp:17783, 70L, 11c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_8293AA70) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8293AA70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self);
  const uint32_t r10 = static_cast<uint32_t>(cur - self);
  if (static_cast<int32_t>(r10 - 12u) != 0) {
    const uint32_t buf = self + 12u;
    ctx.r3.u64 = LoadBE32(base + self + 8u);
    ctx.r4.u64 = buf;
    sub_82938EE8(ctx, base);
    const uint32_t cnt = LoadBE32(base + self + 4u);
    StoreBE32(base + self, buf);
    StoreBE32(base + self + 4u, static_cast<uint32_t>(cnt + 1u));
  }
  ctx.r3.u64 = LoadBE32(base + self + 8u);
  ctx.r4.u64 = LoadBE32(base + self + 4u);
  sub_82939B70(ctx, base);
  StoreBE32(base + self + 4u, 1u);
}

// sub_82B3E518 (crackdown2_recomp.189.cpp:21772, 36L, 11c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B3E518) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B3E518(ctx, base);
    return;
  }
  const uint32_t node = ctx.r4.u32;
  const uint32_t new_parent = ctx.r5.u32;
  uint32_t slot = LoadBE32(base + node) + 8u;
  while (LoadBE32(base + slot) != node) {
    slot = LoadBE32(base + slot) + 12u;
  }
  StoreBE32(base + slot, LoadBE32(base + node + 12u));
  StoreBE32(base + node, new_parent);
  StoreBE32(base + node + 12u, LoadBE32(base + new_parent + 8u));
  StoreBE32(base + new_parent + 8u, node);
}

// sub_82BD14F8 (crackdown2_recomp.134.cpp:23813, 43L, 11c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BD14F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BD14F8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + self + 176u));
  int32_t idx = -1;
  if (count > 0) {
    const uint32_t arr = LoadBE32(base + self + 172u);
    for (int32_t i = 0; i < count; ++i) {
      if (LoadBE32(base + arr + (static_cast<uint32_t>(i) << 2)) == target) {
        idx = i;
        break;
      }
    }
  }
  const uint32_t arr = LoadBE32(base + self + 172u);
  StoreBE32(base + arr + (static_cast<uint32_t>(idx) << 2), 0u);
}

// sub_82E05178 (crackdown2_recomp.252.cpp:27808, 82L, 11c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82E05178) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E05178(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32 & 0xFFu;
  const uint16_t h42 = LoadBE16(base + self + 42u);
  if (((h42 >> 11) & 1u) != 0u) {
    const uint32_t cur_bit = (static_cast<uint32_t>(LoadBE8(base + self + 40u)) >> 1) & 1u;
    if (cur_bit != flag) {
      sub_82E04D08(ctx, base);
    }
  }
  uint8_t b40 = LoadBE8(base + self + 40u);
  if (flag != 0u) {
    b40 = static_cast<uint8_t>(b40 | 2u);
  } else {
    b40 = static_cast<uint8_t>(b40 & 253u);
  }
  StoreBE8(base + self + 40u, b40);
  const uint16_t cur42 = LoadBE16(base + self + 42u);
  StoreBE16(base + self + 42u, static_cast<uint16_t>(cur42 | 32u));
}

// sub_82F1D670 (crackdown2_recomp.246.cpp:31980, 10L, 11c/10u, dir, i64)
REX_HOOK_RAW(sub_82F1D670) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F1D670(ctx, base);
    return;
  }
  ctx.r5.s64 = static_cast<int32_t>(0x8308D1C0u);
  sub_82F1D5B0(ctx, base);
}

// sub_823E42C0 (crackdown2_recomp.18.cpp:4550, 112L, 11c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_823E42C0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_823E42C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = static_cast<uint32_t>(self64);
  StoreBE32(base + self, 0x820FA9B4u);
  ctx.r3.u64 = static_cast<uint32_t>(self + 4u);
  sub_82F16438(ctx, base);
  ctx.r3.s64 = 4;
  sub_8264DDA0(ctx, base);
  uint32_t ptr = 0u;
  if (ctx.r3.u32 != 0u) {
    sub_823E4618(ctx, base);
    ptr = ctx.r3.u32;
  }
  StoreBE32(base + self + 56u, ptr);
  StoreBE32(base + self + 16u, static_cast<uint32_t>(self + 8u));
  StoreBE32(base + self + 36u, static_cast<uint32_t>(self + 28u));
  StoreBE32(base + self + 32u, static_cast<uint32_t>(self + 24u));
  StoreBE32(base + self + 48u, static_cast<uint32_t>(self + 40u));
  StoreBE32(base + self + 52u, static_cast<uint32_t>(self + 44u));
  StoreBE32(base + self + 20u, static_cast<uint32_t>(self + 12u));
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + LoadBE32(base + self + 36u), 0u);
  StoreBE32(base + LoadBE32(base + self + 52u), 0u);
  StoreBE32(base + LoadBE32(base + self + 16u), 0u);
  StoreBE32(base + LoadBE32(base + self + 32u), 0u);
  StoreBE32(base + LoadBE32(base + self + 48u), 0u);
  ctx.r3.u64 = self64;
}

// sub_8240EE10 (crackdown2_recomp.181.cpp:5188, 84L, 11c/9u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8240EE10) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8240EE10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = static_cast<uint32_t>(self64);
  const uint64_t arg4_64 = ctx.r4.u64;
  const uint32_t r11 = LoadBE32(base + self + 16u);
  const uint32_t r9 = LoadBE32(base + self + 4u);
  const uint32_t r8 = LoadBE32(base + r11 + 308u);
  const uint32_t r7 = LoadBE32(base + r9 + 108u);
  StoreBE32(base + r7 + 1312u, r8);
  const uint32_t r6 = LoadBE32(base + self + 4u);
  StoreBE8(base + self + 98u, 1u);
  const uint32_t obj = LoadBE32(base + r6 + 20u);
  if (LoadBE8(base + obj + 288u) != 0u) {
    const int32_t state = static_cast<int32_t>(LoadBE32(base + obj + 204u));
    StoreBE8(base + obj + 288u, 0u);
    if (state == 2) {
      ctx.r3.u64 = obj;
      sub_82405828(ctx, base);
    }
  }
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = arg4_64;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 72u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82421070 (crackdown2_recomp.95.cpp:5478, 76L, 11c/9u, leaf, fp,i64)
REX_HOOK_RAW(sub_82421070) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82421070(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint8_t b23 = LoadBE8(base + self + 23u);
  const uint32_t f_bits = LoadBE32(base + 0x830B2D30u);
  StoreBE32(base + self + 0u, f_bits);
  StoreBE32(base + self + 4u, f_bits);
  StoreBE32(base + self + 8u, f_bits);
  const uint8_t byte_val = static_cast<uint8_t>(LoadBE32(base + 0x830B2D20u) & 0xFFu);
  StoreBE8(base + self + 15u, byte_val);
  StoreBE8(base + self + 16u, byte_val);
  StoreBE8(base + self + 17u, byte_val);
  StoreBE8(base + self + 18u, byte_val);
  StoreBE8(base + self + 19u, byte_val);
  StoreBE8(base + self + 20u, byte_val);
  StoreBE8(base + self + 21u, byte_val);
  StoreBE8(base + self + 23u, static_cast<uint8_t>(b23 & 0x7u));
  StoreBE8(base + self + 12u, 0u);
  StoreBE8(base + self + 13u, 0u);
  StoreBE8(base + self + 22u, byte_val);
  StoreBE8(base + self + 14u, 0u);
}

// sub_82883DE8 (crackdown2_recomp.147.cpp:15778, 86L, 11c/9u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82883DE8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82883DE8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = static_cast<uint32_t>(self64);
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 88u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = self64;
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(self + 224u);
  sub_8284E3E0(ctx, base);
  const uint32_t sub_obj = ctx.r3.u32;
  if (sub_obj != 0u) {
    const uint32_t sub_vtbl = LoadBE32(base + sub_obj);
    ctx.ctr.u64 = LoadBE32(base + sub_vtbl + 68u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82AC7750 (crackdown2_recomp.38.cpp:20870, 111L, 11c/9u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82AC7750) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82AC7750(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t page = LoadBE32(base + (self & 0xFFFFF000u));
  const uint32_t owner = LoadBE32(base + page + 148u);
  ctx.r3.u64 = owner;
  const uint32_t flags = LoadBE32(base + owner + 40u);
  uint32_t kind = 0u;
  if ((flags & 0x4000u) == 0u) {
    const uint32_t tags = (LoadBE32(base + self + 20u) >> 2) & 0xFFu;
    const uint32_t sh = (idx << 1) & 0xFFFFFFFEu;
    kind = PpcSrw(tags, sh) & 0x3u;
  }
  if (kind < 1u) {
    const uint32_t off = static_cast<uint32_t>(idx + 11u) << 2;
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + self + off));
    return;
  }
  if (kind == 1u) {
    const uint32_t off = static_cast<uint32_t>(idx + 11u) << 2;
    const int32_t sval = static_cast<int32_t>(LoadBE32(base + self + off));
    ctx.f1.f64 = static_cast<double>(static_cast<int64_t>(sval));
    return;
  }
  uint32_t eff_idx = idx;
  uint32_t eff_self = self;
  if (kind >= 3u) {
    ctx.r3.u64 = owner;
    ctx.r4.s64 = 4800;
    sub_82A5BF70(ctx, base);
    eff_idx = ctx.r4.u32;
    eff_self = ctx.r11.u32;
  }
  const uint32_t off = static_cast<uint32_t>(eff_idx + 11u) << 2;
  const uint32_t uval = LoadBE32(base + eff_self + off);
  ctx.f1.f64 = static_cast<double>(static_cast<int64_t>(static_cast<uint64_t>(uval)));
}

// sub_82B2FFB8 (crackdown2_recomp.45.cpp:22098, 82L, 11c/9u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82B2FFB8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B2FFB8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const int32_t mode = ctx.r4.s32;
  const uint32_t flags = ctx.r5.u32;
  if ((flags & 1u) != 0u) {
    ctx.f1.f64 = static_cast<double>(static_cast<float>(ctx.f1.f64));
    sub_82B2F538(ctx, base);
  }
  if ((flags & 2u) != 0u) {
    ctx.f2.f64 = LoadBEF64(base + 0x82023950u);
    sub_82F1BBB8(ctx, base);
  }
  if ((flags & 4u) != 0u) {
    if (mode == 2) {
      const double f0 = LoadBEF64(base + 0x8205DC78u);
      ctx.f1.f64 = f0 - ctx.f1.f64;
    } else {
      sub_82F1BBF0(ctx, base);
    }
  }
}

// sub_82CC5F90 (crackdown2_recomp.103.cpp:24201, 16L, 11c/9u, leaf, i64)
REX_HOOK_RAW(sub_82CC5F90) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CC5F90(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r11 = LoadBE32(base + self + 164u);
  const uint32_t r10 = LoadBE32(base + self + 160u);
  const uint32_t r9 = LoadBE32(base + static_cast<uint32_t>(r11 - 4u));
  const uint32_t r8 = LoadBE32(base + r10 + 4u);
  ctx.r3.u64 = static_cast<uint64_t>(r9) - static_cast<uint64_t>(r8);
}

// sub_82D99600 (crackdown2_recomp.186.cpp:27686, 8L, 11c/9u, dir, i64)
REX_HOOK_RAW(sub_82D99600) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D99600(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
  sub_821ED2B8(ctx, base);
}

// sub_82DB01F0 (crackdown2_recomp.71.cpp:28629, 127L, 11c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB01F0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DB01F0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  uint32_t size = LoadBE16(base + node + 12u);
  if (size >= 33u) {
    size = LoadBE32(base + node + 16u);
  }
  const uint32_t total = LoadBE32(base + self + 396u);
  StoreBE32(base + self + 396u, static_cast<uint32_t>(total + size));
  if (size <= 32u) {
    const uint32_t bit_idx = static_cast<uint32_t>(size - 1u);
    const uint32_t slot_off = static_cast<uint32_t>(bit_idx + 1u) << 2;
    const uint32_t head = LoadBE32(base + self + slot_off);
    if (head != 0u) {
      StoreBE32(base + node, head);
      StoreBE32(base + node + 4u, LoadBE32(base + head + 4u));
      StoreBE32(base + LoadBE32(base + head + 4u), node);
      StoreBE32(base + head + 4u, node);
    } else {
      StoreBE32(base + node + 4u, node);
      StoreBE32(base + node, node);
    }
    StoreBE32(base + self + slot_off, node);
    StoreBE32(base + self, LoadBE32(base + self) | PpcSlw(1u, bit_idx));
    return;
  }
  if (size <= 64u) {
    const uint32_t bit_idx = static_cast<uint32_t>(size - 33u);
    const uint32_t table = self + 132u;
    const uint32_t slot_off = static_cast<uint32_t>(bit_idx + 1u) << 2;
    const uint32_t head = LoadBE32(base + table + slot_off);
    if (head != 0u) {
      StoreBE32(base + node, head);
      StoreBE32(base + node + 4u, LoadBE32(base + head + 4u));
      StoreBE32(base + LoadBE32(base + head + 4u), node);
      StoreBE32(base + head + 4u, node);
    } else {
      StoreBE32(base + node + 4u, node);
      StoreBE32(base + node, node);
    }
    StoreBE32(base + table + slot_off, node);
    StoreBE32(base + table, LoadBE32(base + table) | PpcSlw(1u, bit_idx));
    return;
  }
  ctx.r3.u64 = static_cast<uint32_t>(self + 264u);
  sub_82DAFCD0(ctx, base);
}

// sub_82DEA8E0 (crackdown2_recomp.244.cpp:28371, 61L, 11c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82DEA8E0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DEA8E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arr = ctx.r3.u32;
  uint32_t count = ctx.r4.u32;
  if (count != 0u) {
    uint32_t ptr = static_cast<uint32_t>(arr + (count << 2) - 4u);
    do {
      const uint32_t elem = LoadBE32(base + ptr);
      if (elem != 0u) {
        ctx.r3.u64 = elem;
        sub_82D98D70(ctx, base);
      }
      ptr -= 4u;
      count -= 1u;
    } while (count != 0u);
  }
}

// sub_82E7B348 (crackdown2_recomp.54.cpp:30611, 65L, 11c/9u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82E7B348) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E7B348(ctx, base);
    return;
  }
  const uint32_t ptr = LoadBE32(base + ctx.r3.u32);
  const uint32_t out_x = ctx.r4.u32;
  const uint32_t out_y = ctx.r5.u32;
  const int32_t ix = static_cast<int32_t>(LoadBE32(base + ptr + 44u));
  StoreBEF32(base + out_x, static_cast<float>(static_cast<double>(static_cast<int64_t>(ix))));
  const int32_t iy = static_cast<int32_t>(LoadBE32(base + ptr + 48u));
  StoreBEF32(base + out_y, static_cast<float>(static_cast<double>(static_cast<int64_t>(iy))));
  if ((LoadBE8(base + ptr + 112u) & 0x80u) == 0u) {
    return;
  }
  const double scale1 = static_cast<double>(LoadBEF32(base + ptr + 108u));
  const double vx = static_cast<double>(LoadBEF32(base + out_x));
  StoreBEF32(base + out_x, static_cast<float>(vx * scale1));
  const double vy = static_cast<double>(LoadBEF32(base + out_y));
  const double scale2 = static_cast<double>(LoadBEF32(base + ptr + 108u));
  StoreBEF32(base + out_y, static_cast<float>(vy * scale2));
}

// sub_82F1D680 (crackdown2_recomp.91.cpp:32487, 84L, 11c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82F1D680) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F1D680(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t str64 = ctx.r3.u64;
  const uint32_t str = static_cast<uint32_t>(str64);
  if (str == 0u) {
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
  uint32_t p = str;
  while (LoadBE8(base + p) != 0u) {
    const int8_t ch = static_cast<int8_t>(LoadBE8(base + p));
    if (ch >= 65 && ch <= 90) {
      StoreBE8(base + p, static_cast<uint8_t>(ch + 32));
    }
    p += 1u;
  }
  ctx.r3.u64 = str64;
}

// sub_825EFE70 (crackdown2_recomp.103.cpp:7600, 121L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_825EFE70) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_825EFE70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_state = ctx.r4.u32 & 0xFFu;
  const uint32_t mgr = LoadBE32(base + 0x83800BC8u);
  if (mgr != 0u && LoadBE32(base + mgr + 0x0015F528u) != 0u) {
    const uint32_t old_state = LoadBE16(base + self + 14u) & 0x3u;
    if (old_state == 2u) {
      if (new_state != 2u) {
        const uint32_t p1 = LoadBE32(base + 0x83800BC4u);
        const uint32_t p2 = LoadBE32(base + p1);
        const uint32_t arr_base = LoadBE32(base + p2 + 204u);
        const uint32_t idx = static_cast<uint32_t>(self - arr_base) / 20u;
        ctx.r3.u64 = mgr;
        ctx.r4.u64 = idx & 0xFFFFu;
        sub_825E1DE8(ctx, base);
      }
    } else if (new_state == 2u) {
      const uint32_t p1 = LoadBE32(base + 0x83800BC4u);
      const uint32_t p2 = LoadBE32(base + p1);
      const uint32_t arr_base = LoadBE32(base + p2 + 204u);
      const uint32_t idx = static_cast<uint32_t>(self - arr_base) / 20u;
      ctx.r3.u64 = mgr;
      ctx.r4.u64 = idx & 0xFFFFu;
      sub_825E1858(ctx, base);
    }
  }
  const uint16_t h14 = LoadBE16(base + self + 14u);
  StoreBE16(base + self + 14u, static_cast<uint16_t>((h14 & 0xFFFCu) | new_state));
}

// sub_8277D038 (crackdown2_recomp.254.cpp:12110, 61L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8277D038) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8277D038(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = static_cast<uint32_t>(self64);
  const uint32_t ptr = LoadBE32(base + self + 4u);
  StoreBE32(base + self, 0x8212D2D8u);
  if (ptr != 0u) {
    sub_82614F80(ctx, base);
    StoreBE32(base + LoadBE32(base + self + 4u) + 28u, 0u);
  }
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 4u, 0u);
}

// sub_8281B2F8 (crackdown2_recomp.108.cpp:14535, 45L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8281B2F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8281B2F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  sub_8281B258(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    sub_82824578(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      ctx.r3.s64 = 0;
      return;
    }
  }
  ctx.r3.s64 = 1;
}

// sub_82A4ACA8 (crackdown2_recomp.91.cpp:20643, 58L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82A4ACA8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82A4ACA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t out_a = ctx.r4.u32;
  const uint32_t out_b = ctx.r5.u32;
  ctx.r4.u64 = frame.sp + 80u;
  ctx.r5.u64 = frame.sp + 84u;
  sub_82919F90(ctx, base);
  if (out_a != 0u) {
    StoreBE32(base + out_a, LoadBE32(base + frame.sp + 80u));
  }
  if (out_b != 0u) {
    StoreBE32(base + out_b, LoadBE32(base + frame.sp + 84u));
  }
}

// sub_82A7BC78 (crackdown2_recomp.153.cpp:20232, 81L, 11c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82A7BC78) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82A7BC78(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4_in = ctx.r4.u32;
  const uint32_t r5_in = ctx.r5.u32;
  const uint32_t r7 = static_cast<uint32_t>(r5_in + 1u);
  const uint32_t r8 = LoadBE32(base + self);
  const uint32_t r11_start = static_cast<uint32_t>(r4_in + 1u);
  const uint32_t r10_sh = r7 & 0x1Fu;
  const uint32_t hi_mask = static_cast<uint32_t>(PpcSlw(2u, r10_sh) - 1u);
  const uint32_t flag = (~r8) & 1u;
  const uint32_t r6 = r11_start & 0x1Fu;
  const uint32_t lo_mask = PpcSlw(0xFFFFFFFFu, r6);
  const uint32_t word_base = (flag != 0u) ? static_cast<uint32_t>(r8 + 4u) : self;
  const uint32_t ptr_a = static_cast<uint32_t>(word_base + ((r11_start >> 3) & 0x1FFFFFFCu));
  const uint32_t ptr_b = static_cast<uint32_t>(word_base + ((r7 >> 3) & 0x1FFFFFFCu));
  const uint32_t word_a = LoadBE32(base + ptr_a) & lo_mask;
  if (ptr_a == ptr_b) {
    ctx.r3.u64 = PpcSrw(word_a & hi_mask, r6);
    return;
  }
  const uint32_t word_b = LoadBE32(base + ptr_b) & hi_mask;
  const uint32_t sh_hi = static_cast<uint32_t>(32u - r6);
  ctx.r3.u64 = PpcSlw(word_b, sh_hi) | PpcSrw(word_a, r6);
}

// sub_82AF7118 (crackdown2_recomp.0.cpp:17928, 188L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82AF7118) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82AF7118(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  uint32_t eff_self = ctx.r3.u32;
  uint32_t eff_id = ctx.r4.u32;
  const uint32_t arr = LoadBE32(base + eff_self + 12u);
  const uint32_t entry_off = static_cast<uint32_t>(eff_id * 40u);
  const uint32_t node = LoadBE32(base + arr + entry_off + 12u);
  if (node != 0u && static_cast<int32_t>(LoadBE32(base + node + 4u)) == 6) {
    const uint32_t inner = LoadBE32(base + node + 20u);
    if (inner != 0u && static_cast<int32_t>(LoadBE32(base + inner + 4u)) == 3) {
      ctx.r3.u64 = LoadBE32(base + inner + 24u);
      return;
    }
    ctx.r4.s64 = 4801;
    sub_82A5BF70(ctx, base);
    eff_self = ctx.r3.u32;
    eff_id = ctx.r4.u32;
  }
  const uint32_t flags = LoadBE32(base + eff_self + 40u);
  if ((flags & 0x00010000u) != 0u && eff_id < 727u) {
    ctx.r3.u64 = eff_self;
    ctx.r4.u64 = eff_id;
    sub_82AF6C60(ctx, base);
    return;
  }
  if ((flags & 0x00040000u) != 0u) {
    const uint32_t base_id = LoadBE32(base + eff_self + 600u);
    if (eff_id >= base_id && eff_id < static_cast<uint32_t>(base_id + 12u)) {
      const uint32_t tbl_off = static_cast<uint32_t>(eff_id - base_id) << 2;
      ctx.r3.u64 = LoadBE32(base + 0x83068AB0u + tbl_off);
      return;
    }
  }
  const uint32_t base_604 = LoadBE32(base + eff_self + 604u);
  if (base_604 != 0u && eff_id >= base_604) {
    const uint32_t count_20 = LoadBE32(base + eff_self + 20u);
    const uint32_t base_600 = LoadBE32(base + eff_self + 600u);
    uint32_t span = static_cast<uint32_t>(count_20 - base_604);
    if (base_600 > base_604) {
      span = static_cast<uint32_t>(base_600 - base_604);
    }
    if (eff_id < static_cast<uint32_t>(base_604 + span)) {
      ctx.r3.s64 = static_cast<int32_t>(0x832B8830u);
      ctx.r4.s64 = 100;
      ctx.r5.s64 = static_cast<int32_t>(0x8205A83Cu);
      ctx.r6.u64 = static_cast<uint64_t>(eff_id) - static_cast<uint64_t>(base_604);
      sub_82F1BA80(ctx, base);
      ctx.r3.s64 = static_cast<int32_t>(0x832B8830u);
      return;
    }
  }
  const uint32_t id_612 = LoadBE32(base + eff_self + 612u);
  if (id_612 != 0u && eff_id == id_612) {
    ctx.r3.s64 = static_cast<int32_t>(0x8205A82Cu);
    return;
  }
  ctx.r3.s64 = static_cast<int32_t>(0x8216C460u);
}

// sub_82B01C80 (crackdown2_recomp.233.cpp:21110, 67L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82B01C80) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B01C80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t cnt = LoadBE32(base + self + 4u);
  StoreBE8(base + self + 32u, 0u);
  if (cnt == 0u) {
    sub_82B01C28(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      const uint32_t page = LoadBE32(base + (self & 0xFFFFF000u));
      ctx.r3.u64 = LoadBE32(base + page + 148u);
      ctx.r4.s64 = 4801;
      sub_82A5BF70(ctx, base);
    }
  }
  const uint32_t cur_cnt = LoadBE32(base + self + 4u);
  const uint32_t owner = LoadBE32(base + self);
  StoreBE32(base + self + 4u, static_cast<uint32_t>(cur_cnt - 1u));
  ctx.r3.u64 = LoadBE32(base + owner + 20u);
}

// sub_82D4F960 (crackdown2_recomp.49.cpp:27451, 50L, 11c/8u, leaf, i64,imp,carry)
REX_HOOK_RAW(sub_82D4F960) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D4F960(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const int32_t flag = static_cast<int32_t>(LoadBE32(base + self + 32u));
  StoreBE32(base + self, 0x82098AB8u);
  if (flag != 0) {
    const uint32_t cs = static_cast<uint32_t>(self + 4u);
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
  }
}

// sub_82E03FB0 (crackdown2_recomp.140.cpp:29133, 75L, 11c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82E03FB0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E03FB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t guard = LoadBE32(base + 0x832F4EE0u);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + 0x832F4EE0u, guard | 1u);
    ctx.r3.s64 = static_cast<int32_t>(0x832F4EDCu);
    sub_82D9D9D0(ctx, base);
    ctx.r3.s64 = static_cast<int32_t>(0x83047350u);
    sub_82F17DC8(ctx, base);
  }
  const uint16_t h42 = LoadBE16(base + self + 42u);
  if (((h42 >> 2) & 1u) != 0u) {
    ctx.r3.u64 = static_cast<uint32_t>(self + 8u);
  } else {
    ctx.r3.s64 = static_cast<int32_t>(0x832F4EDCu);
  }
}

// sub_82355F70 (crackdown2_recomp.217.cpp:3278, 128L, 11c/7u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82355F70) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82355F70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const float max_s = LoadBEF32(base + 0x821149A4u);
  const double max_val = static_cast<double>(max_s);
  sub_823AC880(ctx, base);
  if (ctx.r3.u32 == 0u) {
    const int32_t kind = ctx.r4.s32;
    if (kind == 0) {
      ctx.r3.u64 = self64;
      ctx.r5.s64 = 208;
      sub_823AC880(ctx, base);
    } else if (kind == 1) {
      ctx.r3.u64 = self64;
      ctx.r5.s64 = 6802;
      sub_823AC880(ctx, base);
    }
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t raw_byte = LoadBE8(base + obj + 6u);
  const double scale = static_cast<double>(LoadBEF32(base + 0x830BD030u));
  const double f11 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(raw_byte))));
  const float val_s = static_cast<float>(f11 * scale);
  const double val = static_cast<double>(val_s);
  if (!std::isnan(val) && !std::isnan(max_val) && val > max_val) {
    ctx.f1.f64 = max_val;
    return;
  }
  const double min_val = static_cast<double>(LoadBEF32(base + 0x830BD010u));
  if (!std::isnan(val) && !std::isnan(min_val) && val < min_val) {
    ctx.f1.f64 = min_val;
    return;
  }
  ctx.f1.f64 = val;
}

// sub_82649C00 (crackdown2_recomp.12.cpp:10143, 76L, 11c/7u, dir, i64)
REX_HOOK_RAW(sub_82649C00) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82649C00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE64(base + dst + 8u, LoadBE64(base + src + 8u));
  StoreBE32(base + dst + 0u, LoadBE32(base + src + 0u));
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  ctx.r3.u64 = static_cast<uint32_t>(dst + 16u);
  ctx.r4.u64 = static_cast<uint32_t>(src + 16u);
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  StoreBE32(base + dst + 44u, LoadBE32(base + src + 44u));
  StoreBE16(base + dst + 48u, LoadBE16(base + src + 48u));
  StoreBE8(base + dst + 51u, LoadBE8(base + src + 51u));
  StoreBE8(base + dst + 50u, LoadBE8(base + src + 50u));
  StoreBE8(base + dst + 52u, LoadBE8(base + src + 52u));
}

// sub_826D6990 (crackdown2_recomp.62.cpp:12079, 44L, 11c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_826D6990) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_826D6990(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t end_ptr = LoadBE32(base + self + 4480u);
  const uint32_t hdr = self + 4480u;
  const uint32_t diff = static_cast<uint32_t>(end_ptr - hdr - 16u);
  const uint32_t count = PpcSraw(diff, 2);
  if (count > idx) {
    const uint32_t off = static_cast<uint32_t>(idx + 1124u) << 2;
    const uint32_t elem = LoadBE32(base + self + off);
    const uint32_t p64 = LoadBE32(base + elem + 64u);
    if (p64 != 0u && static_cast<uint32_t>(p64 - 28u) != 0u) {
      ctx.r3.s64 = 1;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_828EEA00 (crackdown2_recomp.25.cpp:17197, 109L, 11c/7u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_828EEA00) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_828EEA00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t id = LoadBE32(base + 0x83801614u);
  if (id != 0u) {
    ctx.r3.u64 = id;
    sub_822CA300(ctx, base);
    const uint32_t obj1 = ctx.r3.u32;
    if (obj1 != 0u && LoadBE32(base + obj1 + 588u) != 0u) {
      ctx.r3.u64 = id;
      sub_822CA300(ctx, base);
      const uint32_t obj2 = ctx.r3.u32;
      const uint32_t sub2 = (obj2 != 0u) ? LoadBE32(base + obj2 + 588u) : 0u;
      const uint32_t target = LoadBE32(base + sub2 + 8u);
      const uint32_t vtbl = LoadBE32(base + target);
      ctx.r3.u64 = target;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 56u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if (ctx.r3.s32 == 9) {
        ctx.r3.u64 = LoadBE32(base + 0x83801614u);
        sub_822CA300(ctx, base);
        const uint32_t obj3 = ctx.r3.u32;
        const uint32_t sub3 = (obj3 != 0u) ? LoadBE32(base + obj3 + 588u) : 0u;
        if (LoadBE8(base + sub3 + 54u) != 0u) {
          ctx.r3.s64 = 1;
          return;
        }
      }
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82B87E00 (crackdown2_recomp.14.cpp:24632, 82L, 11c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_82B87E00) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B87E00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t mode = LoadBE8(base + self + 52u) & 0xFu;
  if (mode == 1u || mode == 2u) {
    const uint32_t v = (LoadBE32(base + self + 36u) >> 18) & 0x3FFFu;
    ctx.r3.u64 = (v + 1u) & 0xFFFFu;
    return;
  }
  const uint32_t sel = (LoadBE32(base + self + 48u) >> 9) & 0x3u;
  if (sel == 0u) {
    ctx.r3.u64 = (LoadBE32(base + self + 36u) + 1u) & 0xFFFFu;
    return;
  }
  if (sel == 2u) {
    ctx.r3.u64 = ((LoadBE32(base + self + 36u) & 0x7FFu) + 1u) & 0xFFFFu;
    return;
  }
  ctx.r3.u64 = ((LoadBE32(base + self + 36u) & 0x1FFFu) + 1u) & 0xFFFFu;
}

// sub_82BD32C8 (crackdown2_recomp.33.cpp:22523, 43L, 11c/7u, dir+ind, bctrl,i64)
REX_HOOK_RAW(sub_82BD32C8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BD32C8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t obj = LoadBE32(base + static_cast<uint32_t>(self64) + 80u);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 72u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = self64;
  sub_82BD3120(ctx, base);
}

// sub_82D27860 (crackdown2_recomp.204.cpp:25874, 28L, 11c/7u, dir, i64)
REX_HOOK_RAW(sub_82D27860) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D27860(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 8u);
  sub_82CDB0D0(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82D9D7C0 (crackdown2_recomp.225.cpp:28078, 66L, 11c/7u, dir, i64)
REX_HOOK_RAW(sub_82D9D7C0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D9D7C0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = static_cast<uint32_t>(self64);
  const uint32_t cur_len = LoadBE32(base + self + 4u);
  StoreBE32(base + frame.sp + 80u, 0u);
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.u64 = frame.sp + 80u;
  ctx.r3.u64 = frame.sp + 88u;
  sub_82DB2B28(ctx, base);
  const uint32_t extra = LoadBE32(base + frame.sp + 80u);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = static_cast<uint32_t>(extra + cur_len);
  sub_82D9D760(ctx, base);
  const uint32_t buf = LoadBE32(base + self);
  const uint32_t extra2 = LoadBE32(base + frame.sp + 80u);
  ctx.r3.u64 = static_cast<uint32_t>(buf + cur_len);
  ctx.r4.u64 = frame.sp + 88u;
  ctx.r5.u64 = extra2;
  sub_82F1E480(ctx, base);
}

// sub_82EB3428 (crackdown2_recomp.254.cpp:29120, 72L, 11c/7u, dir, i64,carry)
REX_HOOK_RAW(sub_82EB3428) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82EB3428(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t table = LoadBE32(base + self);
  if (table != 0u) {
    uint32_t remaining = static_cast<uint32_t>(LoadBE32(base + table + 4u) + 1u);
    uint32_t off = 0u;
    do {
      const uint32_t cur_table = LoadBE32(base + self);
      const uint32_t entry = static_cast<uint32_t>(cur_table + off);
      if (static_cast<int32_t>(LoadBE32(base + entry + 8u)) != -2) {
        StoreBE32(base + entry + 8u, static_cast<uint32_t>(-2));
      }
      off += 20u;
      remaining -= 1u;
    } while (remaining != 0u);
    ctx.r3.u64 = LoadBE32(base + self);
    sub_82D988C0(ctx, base);
    StoreBE32(base + self, 0u);
  }
}

// sub_826D9450 (crackdown2_recomp.197.cpp:12240, 96L, 11c/6u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_826D9450) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_826D9450(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t hdr = self + 4480u;
  if (static_cast<uint32_t>(hdr + 16u) != LoadBE32(base + self + 4480u)) {
    const uint32_t p = LoadBE32(base + self + 4496u) + 52u;
    const uint32_t q = LoadBE32(base + p + 12u);
    if (q != 0u && static_cast<uint32_t>(q - 28u) != 0u) {
      const uint32_t end_ptr = LoadBE32(base + hdr);
      uint32_t obj = 0u;
      if (static_cast<uint32_t>(hdr + 16u) != end_ptr) {
        const uint32_t q2 = LoadBE32(base + p + 12u);
        if (q2 != 0u) {
          obj = static_cast<uint32_t>(q2 - 28u);
        }
      }
      const uint32_t sub = obj + 48u;
      const uint32_t vtbl = LoadBE32(base + sub);
      ctx.r3.u64 = sub;
      ctx.r4.u64 = LoadBE32(base + 0x8384A818u);
      ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0u) ? 1u : 0u;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// sub_82955100 (crackdown2_recomp.122.cpp:18886, 70L, 11c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82955100) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82955100(ctx, base);
    return;
  }
  const uint32_t r3 = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  uint32_t r11 = (r4 << 6) & 0xFFFFFFC0u;
  uint32_t r10 = r3;
  r11 = static_cast<uint32_t>(r11 + 4159u);
  r10 = static_cast<uint32_t>(r10 + 4095u);
  r11 = (r11 << 1) & 0xFFFFE000u;
  r10 = r10 & 0xFFFFF000u;
  r11 = static_cast<uint32_t>(r11 + r10);
  const uint32_t r8 = (r11 >> 12) & 0xFFFFFu;
  const uint32_t l1 = static_cast<uint32_t>(r8 + 169u) / 170u;
  const uint32_t l2 = (l1 > 1u) ? (static_cast<uint32_t>(l1 + 169u) / 170u) : 0u;
  const uint32_t l3 = (l2 > 1u) ? (static_cast<uint32_t>(l2 + 169u) / 170u) : 0u;
  const uint32_t sum_levels = static_cast<uint32_t>(l3 + l2 + l1);
  const uint32_t pages = static_cast<uint32_t>(((sum_levels << 1) & 0xFFFFFFFEu) + r8);
  const uint64_t total_pages = static_cast<uint64_t>(pages) + 26u;
  ctx.r3.u64 = (total_pages << 12) & 0xFFFFFFFFFFFFF000ULL;
}

// sub_82BA9710 (crackdown2_recomp.153.cpp:22707, 24L, 11c/6u, leaf, i64,carry)
REX_HOOK_RAW(sub_82BA9710) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BA9710(ctx, base);
    return;
  }
  uint32_t next = LoadBE32(base + ctx.r3.u32 + 4u);
  uint64_t sum = LoadBE32(base + ctx.r3.u32 + 28u);
  while (next != 0u) {
    sum += LoadBE32(base + next + 28u);
    next = LoadBE32(base + next + 4u);
  }
  ctx.r3.u64 = sum;
}

// ===== Wave 22 Part 3 (45 hooks) =====

// sub_82C596A0 (crackdown2_recomp.40.cpp:22140, 196L, 11c/6u, ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82C596A0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C596A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 384);
  const uint32_t in_a = ctx.r3.u32;
  const uint32_t in_b = ctx.r4.u32;
  const uint64_t arg5 = ctx.r5.u64;
  const uint32_t out_ptr = ctx.r7.u32;
  constexpr uint32_t kVtbl = 0x820FCCD8u;

  StoreBE32(base + frame.sp + 272u, kVtbl);
  StoreBEF32(base + frame.sp + 276u, LoadBEF32(base + in_a + 0u));
  StoreBEF32(base + frame.sp + 280u, LoadBEF32(base + in_a + 4u));
  StoreBEF32(base + frame.sp + 284u, LoadBEF32(base + in_a + 8u));
  for (uint32_t i = 0; i < 16u; ++i) {
    StoreBE32(base + frame.sp + 288u + i * 4u, 0u);
  }
  StoreBE8(base + frame.sp + 360u, 0u);

  const float b0 = LoadBEF32(base + in_b + 0u);
  const float b1 = LoadBEF32(base + in_b + 4u);
  const float b2 = LoadBEF32(base + in_b + 8u);
  StoreBE32(base + frame.sp + 176u, kVtbl);
  StoreBEF32(base + frame.sp + 180u, b0);
  StoreBEF32(base + frame.sp + 184u, b1);
  StoreBEF32(base + frame.sp + 188u, b2);
  for (uint32_t i = 0; i < 16u; ++i) {
    StoreBE32(base + frame.sp + 192u + i * 4u, 0u);
  }
  StoreBE8(base + frame.sp + 264u, 0u);

  StoreBE32(base + frame.sp + 80u, kVtbl);
  StoreBEF32(base + frame.sp + 84u, b0);
  StoreBEF32(base + frame.sp + 88u, b1);
  StoreBEF32(base + frame.sp + 92u, b2);
  for (uint32_t i = 0; i < 16u; ++i) {
    StoreBE32(base + frame.sp + 96u + i * 4u, 0u);
  }
  StoreBE8(base + frame.sp + 168u, 0u);

  const uint32_t fn = LoadBE32(base + 0x83084AB8u + 40u);
  uint32_t ok = 0u;
  if (fn != 0u) {
    ctx.r3.u64 = frame.sp + 272u;
    ctx.r4.u64 = frame.sp + 176u;
    ctx.r5.u64 = arg5;
    ctx.r6.s64 = 0;
    ctx.r7.u64 = frame.sp + 80u;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ok = ctx.r3.u32;
  }
  if ((ok & 0xFFu) != 0u) {
    StoreBEF32(base + out_ptr + 0u, LoadBEF32(base + frame.sp + 84u));
    StoreBEF32(base + out_ptr + 4u, LoadBEF32(base + frame.sp + 88u));
    StoreBEF32(base + out_ptr + 8u, LoadBEF32(base + frame.sp + 92u));
    ctx.r3.s64 = 1;
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82782D70 (crackdown2_recomp.74.cpp:13848, 76L, 11c/5u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_82782D70) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82782D70(ctx, base);
    return;
  }
  const uint32_t src = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  const uint32_t normalize = ctx.r5.u32 & 0xFFu;
  const float z = LoadBEF32(base + src + 8u);
  const float x = LoadBEF32(base + src + 0u);
  StoreBEF32(base + dst + 0u, x);
  StoreBEF32(base + dst + 4u, z);
  if (normalize == 0u) {
    return;
  }
  const double d0 = static_cast<double>(z);
  const double d13 = static_cast<double>(x);
  const double f11 = static_cast<double>(static_cast<float>(d13 * d13));
  const double f12 = static_cast<double>(LoadBEF32(base + 0x820EAA44u));
  const double f10 = static_cast<double>(static_cast<float>(std::fma(d0, d0, f11)));
  if (f10 < f12) {
    const float zval = LoadBEF32(base + 0x820F7680u);
    StoreBEF32(base + dst + 0u, zval);
    StoreBEF32(base + dst + 4u, zval);
    return;
  }
  const double f11_2 = static_cast<double>(static_cast<float>(d0 * d0));
  const double f12_2 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double f10_2 = static_cast<double>(static_cast<float>(std::fma(d13, d13, f11_2)));
  const double f9 = static_cast<double>(static_cast<float>(std::sqrt(f10_2)));
  const double f8 = static_cast<double>(static_cast<float>(f12_2 / f9));
  StoreBEF32(base + dst + 0u, static_cast<float>(d13 * f8));
  StoreBEF32(base + dst + 4u, static_cast<float>(f8 * d0));
}

// sub_82936440 (crackdown2_recomp.251.cpp:18232, 63L, 11c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82936440) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82936440(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 8232u) == 0u) {
    const uint32_t flags = LoadBE32(base + self + 8u);
    if ((flags & 0x10u) != 0u) {
      ctx.r3.u64 = self64;
      ctx.r4.s64 = static_cast<int32_t>(0x8216E704u);
      sub_82936808(ctx, base);
    } else {
      ctx.r3.u64 = self64;
      ctx.r4.s64 = static_cast<int32_t>(0x821130C0u);
      sub_82936508(ctx, base);
    }
    StoreBE8(base + self + 8232u, 1u);
  }
}

// sub_829B3560 (crackdown2_recomp.242.cpp:17022, 36L, 11c/5u, leaf, i64)
REX_HOOK_RAW(sub_829B3560) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_829B3560(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x8202D7E8u);
  StoreBE32(base + self + 4u, 9u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 10u);
  StoreBE32(base + self + 24u, 0u);
  StoreBE32(base + self + 28u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
}

// sub_82A7B568 (crackdown2_recomp.46.cpp:20915, 40L, 11c/5u, leaf, i64)
REX_HOOK_RAW(sub_82A7B568) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82A7B568(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  uint32_t r11 = LoadBE32(base + ptr);
  const uint32_t s3 = ((r11 << 22) | (r11 >> 10)) & 0x6u;
  const uint32_t s2 = ((r11 << 24) | (r11 >> 8)) & 0x6u;
  const uint32_t v3 = PpcSrw(val, s3);
  uint32_t r9 = PpcSrw(val, s2);
  r9 = (((v3 << 2) & 0xCu) | (r9 & 0x3u)) & 0xFu;
  const uint32_t s1 = ((r11 << 26) | (r11 >> 6)) & 0x6u;
  uint32_t r10 = PpcSrw(val, s1);
  const uint32_t s0 = ((r11 << 28) | (r11 >> 4)) & 0x6u;
  r10 = ((r9 << 2) & 0xFFFFFFFCu) | (r10 & 0x3u);
  r9 = PpcSrw(val, s0);
  r9 = ((r10 << 2) & 0xFFFFFFFCu) | (r9 & 0x3u);
  r11 = (r11 & 0xFFFFE01Fu) | ((r9 << 5) & 0xFFFFFFE0u);
  StoreBE32(base + ptr, r11);
}

// sub_82A8E5C8 (crackdown2_recomp.211.cpp:21656, 38L, 11c/5u, leaf, i64)
REX_HOOK_RAW(sub_82A8E5C8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82A8E5C8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t r10a = (idx << 1) & 0xFFFFFFFEu;
  const uint32_t r8 = (idx << 1) & 0xFFFFFFC0u;
  const uint32_t tbl = LoadBE32(base + self + 692u);
  const uint32_t byte_off = ((idx << 30) | (idx >> 2)) & 0x1FFFFFF8u;
  const uint32_t bit_shift = static_cast<uint32_t>(r10a - r8);
  const uint64_t word = LoadBE64(base + static_cast<uint32_t>(byte_off + tbl));
  const uint32_t shifted = static_cast<uint32_t>(PpcSrd(word, bit_shift));
  const uint32_t mask = PpcSlw(2u, 1u) - 1u;
  ctx.r3.u64 = shifted & mask;
}

// sub_82CD69D0 (crackdown2_recomp.52.cpp:27212, 122L, 11c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82CD69D0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CD69D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint32_t arg3 = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  ctx.r3.s64 = 0;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = 0;
  sub_82955D30(ctx, base);
  const uint32_t h = ctx.r3.u32;
  StoreBE32(base + frame.sp + 92u, h);
  if (h == 0u) {
    ctx.r3.s64 = 2;
    return;
  }
  const uint32_t sp128 = LoadBE32(base + frame.sp + 128u);
  const uint32_t h_ptr = frame.sp + 92u;
  const uint32_t out_buf = frame.sp + 80u;
  StoreBE32(base + frame.sp + 88u, h_ptr);
  StoreBE32(base + frame.sp + 96u, 1u);
  StoreBE32(base + frame.sp + 100u, 0x82CD63F0u);
  StoreBE32(base + frame.sp + 104u, out_buf);
  StoreBE32(base + frame.sp + 108u, 0u);
  StoreBE32(base + frame.sp + 112u, arg3);
  StoreBE32(base + frame.sp + 116u, 0xFFFFFFFFu);
  StoreBE32(base + frame.sp + 120u, 0u);
  StoreBE32(base + frame.sp + 124u, 0u);

  ctx.r3.u64 = LoadBE32(base + 0x832E12ACu);
  ctx.r4.u64 = LoadBE64(base + frame.sp + 96u);
  ctx.r5.u64 = LoadBE64(base + frame.sp + 104u);
  ctx.r6.u64 = LoadBE64(base + frame.sp + 112u);
  ctx.r7.u64 = LoadBE64(base + frame.sp + 120u);
  ctx.r8.u64 = static_cast<uint64_t>(sp128) << 32;
  sub_82CE6600(ctx, base);

  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = out_buf;
  sub_82CD6370(ctx, base);

  if (out_ptr != 0u) {
    StoreBE32(base + out_ptr, LoadBE32(base + frame.sp + 84u));
  }
}

// sub_82D92FD0 (crackdown2_recomp.34.cpp:26401, 18L, 11c/5u, leaf, i64)
REX_HOOK_RAW(sub_82D92FD0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D92FD0(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  StoreBE32(base + ptr + 0u, 0u);
  StoreBE32(base + ptr + 4u, 0u);
  StoreBE32(base + ptr + 8u, 0u);
  StoreBE32(base + ptr + 12u, 0u);
  StoreBE32(base + ptr + 16u, 0u);
}

// sub_82DA87D0 (crackdown2_recomp.188.cpp:27908, 49L, 11c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82DA87D0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DA87D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t dst64 = ctx.r3.u64;
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t obj = LoadBE32(base + src);
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    sub_82D98DA0(ctx, base);
  }
  StoreBE32(base + dst, LoadBE32(base + src));
  ctx.r3.u64 = dst64;
}

// sub_82F06D00 (crackdown2_recomp.183.cpp:31612, 72L, 11c/5u, dir, i64,carry)
REX_HOOK_RAW(sub_82F06D00) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F06D00(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x8373474Cu;
  constexpr uint32_t kObj = 0x83734740u;
  constexpr uint32_t kDtor = 0x83047900u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + kGuard, guard | 1u);
    ctx.r3.s64 = static_cast<int32_t>(kObj);
    sub_82F06CA0(ctx, base);
    ctx.r3.s64 = static_cast<int32_t>(kDtor);
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.s64 = static_cast<int32_t>(kObj);
}

// sub_823E3518 (crackdown2_recomp.180.cpp:4494, 68L, 11c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_823E3518) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_823E3518(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t sub_obj = static_cast<uint32_t>(ctx.r3.u32 + 12u);
  const int64_t sub_obj_s64 = ctx.r3.s64 + 12;
  const uint32_t str_obj = ctx.r4.u32;
  ctx.r3.s64 = sub_obj_s64;
  sub_823B7DE8(ctx, base);
  const uint32_t cap = LoadBE32(base + str_obj + 24u);
  const uint32_t len = LoadBE32(base + str_obj + 20u);
  const uint32_t data_ptr = (cap < 16u) ? static_cast<uint32_t>(str_obj + 4u) : LoadBE32(base + str_obj + 4u);
  StoreBE32(base + sub_obj + 60u, 0u);
  if (len != 0u) {
    ctx.r3.s64 = sub_obj_s64;
    ctx.r4.u64 = data_ptr;
    ctx.r5.u64 = len;
    sub_823E4388(ctx, base);
  }
}

// sub_82A30C38 (crackdown2_recomp.141.cpp:20696, 104L, 11c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82A30C38) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82A30C38(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t other = LoadBE32(base + self + 28u);
  const uint32_t avail = LoadBE32(base + self + 16u);
  uint32_t count = LoadBE32(base + other + 20u);
  if (count > avail) {
    count = avail;
  }
  if (count == 0u) {
    return;
  }
  ctx.r3.u64 = LoadBE32(base + self + 12u);
  ctx.r4.u64 = LoadBE32(base + other + 16u);
  ctx.r5.u64 = count;
  sub_82F1E480(ctx, base);

  uint32_t o = LoadBE32(base + self + 28u);
  StoreBE32(base + self + 12u, LoadBE32(base + self + 12u) + count);
  StoreBE32(base + o + 16u, LoadBE32(base + o + 16u) + count);
  const uint32_t s20 = LoadBE32(base + self + 20u);
  o = LoadBE32(base + self + 28u);
  const uint32_t s16 = LoadBE32(base + self + 16u);
  StoreBE32(base + self + 16u, s16 - count);
  StoreBE32(base + self + 20u, s20 + count);
  StoreBE32(base + o + 20u, LoadBE32(base + o + 20u) - count);
  o = LoadBE32(base + self + 28u);
  if (LoadBE32(base + o + 20u) == 0u) {
    StoreBE32(base + o + 16u, LoadBE32(base + o + 8u));
  }
}

// sub_82D82220 (crackdown2_recomp.14.cpp:29447, 67L, 11c/4u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D82220) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D82220(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t x = ctx.r4.u32;
  const uint32_t base_x = LoadBE32(base + self + 12u);
  const uint32_t hi_mask = LoadBE32(base + self + 16u);
  const uint32_t diff = static_cast<uint32_t>(x - base_x);
  const uint32_t shift = LoadBE32(base + self + 20u);
  const uint32_t lo_mask = LoadBE32(base + self + 24u);
  const uint32_t mode = LoadBE32(base + self + 28u);
  const uint32_t hi = PpcSrw(hi_mask & diff, shift);
  const uint32_t lo = lo_mask & diff;
  if (mode != 0u) {
    const uint32_t tbl_a = LoadBE32(base + self + 8u);
    const uint32_t off = (hi << 2) & 0xFFFFFFFCu;
    const uint32_t tbl_b = LoadBE32(base + self + 4u);
    const int32_t slope = static_cast<int32_t>(LoadBE32(base + static_cast<uint32_t>(tbl_a + off)));
    const uint32_t intercept = LoadBE32(base + static_cast<uint32_t>(tbl_b + off));
    const uint32_t prod = static_cast<uint32_t>(static_cast<int64_t>(slope) * static_cast<int64_t>(static_cast<int32_t>(lo)));
    ctx.r3.u64 = static_cast<uint32_t>(prod + intercept);
  } else {
    const uint32_t tbl_b = LoadBE32(base + self + 4u);
    const uint32_t entry = static_cast<uint32_t>(((hi << 2) & 0xFFFFFFFCu) + tbl_b);
    const int32_t denom = static_cast<int32_t>(PpcSlw(1u, shift));
    const uint32_t y0 = LoadBE32(base + entry + 0u);
    const uint32_t y1 = LoadBE32(base + entry + 4u);
    const int32_t dy = static_cast<int32_t>(y1 - y0);
    const int32_t num = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int64_t>(dy) * static_cast<int64_t>(static_cast<int32_t>(lo))));
    const uint32_t q = (denom != 0 && !(num == INT32_MIN && denom == -1)) ? static_cast<uint32_t>(num / denom) : 0u;
    ctx.r3.u64 = static_cast<uint32_t>(q + y0);
  }
}

// sub_82DACEC8 (crackdown2_recomp.51.cpp:27581, 14L, 11c/4u, dir, fp)
REX_HOOK_RAW(sub_82DACEC8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DACEC8(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  ctx.f2.f64 = static_cast<double>(LoadBEF32(base + ptr + 0u));
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + ptr + 12u));
  sub_82F18140(ctx, base);
}

// sub_82DBF9B8 (crackdown2_recomp.4.cpp:29284, 62L, 11c/4u, dir, fp,i64)
REX_HOOK_RAW(sub_82DBF9B8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DBF9B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t arg3 = ctx.r3.u64;
  const uint64_t arg4 = ctx.r4.u64;
  const uint64_t arg5 = ctx.r5.u64;
  ctx.r3.u64 = arg5;
  ctx.r4.u64 = arg4;
  sub_822F52C8(ctx, base);
  const double f31 = ctx.f1.f64;
  ctx.r3.u64 = arg3;
  ctx.r4.u64 = arg4;
  sub_822F52C8(ctx, base);
  ctx.r3.u64 = arg3;
  ctx.f1.f64 = f31 * ctx.f1.f64;
  sub_82D9F2E0(ctx, base);
}

// sub_82DC98A8 (crackdown2_recomp.254.cpp:26883, 77L, 11c/4u, dir, i64,carry)
REX_HOOK_RAW(sub_82DC98A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DC98A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  const uint64_t arg5 = ctx.r5.u64;
  const uint32_t count = LoadBE32(base + self + 204u);
  const uint32_t arr = LoadBE32(base + self + 200u);
  const uint32_t slot = static_cast<uint32_t>(((count << 2) & 0xFFFFFFFCu) + arr);
  const uint32_t item0 = LoadBE32(base + static_cast<uint32_t>(slot - 4u));
  if (item0 != 0u) {
    const uint32_t ref = static_cast<uint32_t>(LoadBE32(base + item0 + 8u) + 1u);
    StoreBE32(base + item0 + 8u, ref & 0x8FFFFFFFu);
  }
  const uint32_t item = LoadBE32(base + static_cast<uint32_t>(slot - 4u));
  if (item != 0u) {
    const uint32_t b = LoadBE8(base + self + 124u);
    // subfic r11,b,6 (CA = b<=6); subfe r11,r11,r11; clrlwi r6,r11,31 => (b > 6)
    ctx.r3.u64 = static_cast<uint32_t>(item + 16u);
    ctx.r4.u64 = arg4;
    ctx.r5.u64 = arg5;
    ctx.r6.u64 = (b > 6u) ? 1u : 0u;
    sub_82DC8F40(ctx, base);
    ctx.r3.u64 = item;
    sub_82D9FB58(ctx, base);
  }
}

// sub_82684A20 (crackdown2_recomp.74.cpp:11320, 58L, 11c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82684A20) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82684A20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arg3 = ctx.r3.u32;
  const uint64_t arg4 = ctx.r4.u64;
  ctx.r3.s64 = 16;
  ctx.r4.u64 = arg4;
  sub_8264DDA0(ctx, base);
  const uint32_t mem = ctx.r3.u32;
  if (mem != 0u) {
    StoreBE32(base + mem + 4u, arg3);
    StoreBE64(base + mem + 8u, arg4);
    StoreBE32(base + mem + 0u, 0x8211EF58u);
    ctx.r3.u64 = mem;
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_82B01E80 (crackdown2_recomp.16.cpp:22537, 75L, 11c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82B01E80) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82B01E80(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  StoreBE32(base + frame.sp + 80u, arg5);
  StoreBE32(base + frame.sp + 84u, arg4);
  uint32_t vec = 0u;
  bool need_alloc = (LoadBE32(base + self + 4u) & 1u) != 0u;
  if (!need_alloc) {
    const uint32_t raw = LoadBE32(base + self + 0u) & 0xFFFFFFFEu;
    vec = static_cast<uint32_t>(raw - 4u);
    if (vec == 0u) {
      need_alloc = true;
    } else {
      const uint32_t len = LoadBE32(base + vec + 8u);
      const uint32_t cap = LoadBE32(base + vec + 12u);
      if (static_cast<uint32_t>(len + 1u) > cap) {
        need_alloc = true;
      }
    }
  }
  if (need_alloc) {
    ctx.r3.u64 = self64;
    ctx.r4.s64 = 1;
    sub_82AFC308(ctx, base);
    vec = ctx.r3.u32;
  }
  const uint32_t len = LoadBE32(base + vec + 8u);
  const uint64_t val = LoadBE64(base + frame.sp + 80u);
  const uint32_t off = (static_cast<uint32_t>(len + 2u) << 3) & 0xFFFFFFF8u;
  StoreBE32(base + vec + 8u, static_cast<uint32_t>(len + 1u));
  StoreBE64(base + static_cast<uint32_t>(off + vec), val);
}

// sub_82C4E2A0 (crackdown2_recomp.217.cpp:24987, 82L, 11c/3u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82C4E2A0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C4E2A0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x82080E9Cu);
  const uint32_t child = LoadBE32(base + self + 4u);
  if (child != 0u) {
    const uint32_t header = static_cast<uint32_t>(child - 4u);
    if (static_cast<int32_t>(LoadBE32(base + header)) != 0) {
      const uint32_t vtbl = LoadBE32(base + child);
      ctx.r3.u64 = child;
      ctx.r4.s64 = 3;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 0u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    } else {
      ctx.r3.u64 = header;
      sub_82771620(ctx, base);
    }
    StoreBE32(base + self + 4u, 0u);
  }
  StoreBE32(base + self + 0u, 0x820FCCD8u);
}

// sub_82CBBEF0 (crackdown2_recomp.122.cpp:27327, 56L, 11c/3u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82CBBEF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CBBEF0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint64_t alloc64 = ctx.r4.u64;
  const uint32_t alloc = ctx.r4.u32;
  const uint32_t ptr = LoadBE32(base + self + 4u);
  if (ptr != 0u) {
    const uint32_t vtbl = LoadBE32(base + alloc);
    ctx.r3.u64 = alloc64;
    ctx.r4.u64 = ptr;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + self + 4u, 0u);
  }
  StoreBE32(base + self + 0u, 0u);
}

// sub_82F082D8 (crackdown2_recomp.153.cpp:31491, 72L, 11c/3u, dir, i64,carry)
REX_HOOK_RAW(sub_82F082D8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F082D8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x83734798u;
  constexpr uint32_t kObj = 0x83734778u;
  constexpr uint32_t kDtor = 0x83047948u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) == 0u) {
    StoreBE32(base + kGuard, guard | 1u);
    ctx.r3.s64 = static_cast<int32_t>(kObj);
    sub_82F07930(ctx, base);
    ctx.r3.s64 = static_cast<int32_t>(kDtor);
    sub_82F17DC8(ctx, base);
  }
  ctx.r3.s64 = static_cast<int32_t>(kObj);
}

// sub_828EF190 (crackdown2_recomp.240.cpp:17543, 75L, 11c/1u, dir, i64,carry)
REX_HOOK_RAW(sub_828EF190) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_828EF190(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t idx64 = ctx.r3.u64;
  const uint32_t idx = ctx.r3.u32;
  const uint32_t entry = static_cast<uint32_t>(((idx << 8) & 0xFF00u) + 0x8392A838u);
  bool ok = false;
  if (entry != 0u && LoadBE8(base + entry + 40u) != 0u && LoadBE8(base + entry + 41u) == 2u) {
    ok = true;
  }
  if (!ok) {
    ctx.r3.u64 = idx64;
    sub_8281B2B0(ctx, base);
    ok = (ctx.r3.u32 & 0xFFu) != 0u;
  }
  ctx.r3.u64 = ok ? 1u : 0u;
}

// sub_82AF61A8 (crackdown2_recomp.56.cpp:22037, 60L, 11c/1u, leaf, i64)
REX_HOOK_RAW(sub_82AF61A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82AF61A8(ctx, base);
    return;
  }
  const uint32_t arg9 = LoadBE32(base + ctx.r1.u32 + 84u);
  const uint32_t arg10 = LoadBE32(base + ctx.r1.u32 + 92u);
  const uint32_t mask = PpcSlw(1u, ctx.r3.u32) | PpcSlw(1u, ctx.r4.u32) |
                        PpcSlw(1u, ctx.r5.u32) | PpcSlw(1u, ctx.r6.u32) |
                        PpcSlw(1u, ctx.r7.u32) | PpcSlw(1u, ctx.r8.u32) |
                        PpcSlw(1u, ctx.r9.u32) | PpcSlw(1u, ctx.r10.u32) |
                        PpcSlw(1u, arg9) | PpcSlw(1u, arg10);
  ctx.r3.u64 = mask & 0xFFFFFFFEu;
}

// sub_822A12E0 (crackdown2_recomp.188.cpp:1364, 77L, 10c/10u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_822A12E0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_822A12E0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint8_t b = LoadBE8(base + self + 121u);
  const uint32_t obj = LoadBE32(base + self + 76u);
  StoreBE8(base + self + 121u, static_cast<uint8_t>(b & 0xFDu));
  if (obj != 0u) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = self64;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 132u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  const uint32_t ptr = LoadBE32(base + self + 244u);
  if (ptr != 0u) {
    const uint32_t idx = LoadBE32(base + 0x83800D28u);
    const uint32_t off = static_cast<uint32_t>(static_cast<uint64_t>(idx) * 800ull);
    const uint32_t elem = static_cast<uint32_t>(off + ptr);
    if (LoadBE8(base + elem + 201u) != 0u) {
      ctx.r3.u64 = ptr;
      sub_826629C8(ctx, base);
    }
  }
}

// sub_823A4490 (crackdown2_recomp.39.cpp:3725, 95L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_823A4490) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_823A4490(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kList = 0x83823720u;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x82111850u);
  const uint32_t head = LoadBE32(base + kList + 4u);
  uint32_t node = LoadBE32(base + head + 0u);
  while (node != head) {
    if (LoadBE32(base + node + 8u) == self) {
      const uint32_t prev = LoadBE32(base + node + 4u);
      const uint32_t next = LoadBE32(base + node + 0u);
      StoreBE32(base + prev + 0u, next);
      const uint32_t next2 = LoadBE32(base + node + 0u);
      const uint32_t prev2 = LoadBE32(base + node + 4u);
      StoreBE32(base + next2 + 4u, prev2);
      ctx.r3.u64 = node;
      sub_8264DCF8(ctx, base);
      StoreBE32(base + kList + 8u, static_cast<uint32_t>(LoadBE32(base + kList + 8u) - 1u));
      break;
    }
    node = LoadBE32(base + node + 0u);
  }
}

// sub_823DC6B0 (crackdown2_recomp.146.cpp:4310, 89L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_823DC6B0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_823DC6B0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x83A3F3A4u;
  constexpr uint32_t kPtr = 0x83A3F3A0u;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + kPtr);
    return;
  }
  StoreBE32(base + kGuard, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    ctx.r4.u64 = 0x0005D21Cu;
    ctx.r5.s64 = static_cast<int32_t>(0x820F8264u);
    ctx.r6.s64 = 160;
    sub_8264A890(ctx, base);
    StoreBE32(base + kPtr, ctx.r3.u32);
  } else {
    StoreBE32(base + kPtr, 0u);
    ctx.r3.s64 = 0;
  }
}

// sub_82405828 (crackdown2_recomp.3.cpp:4398, 150L, 10c/10u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82405828) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82405828(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 144);
  constexpr uint32_t kMgrPtr = 0x83800958u;
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  uint32_t idx = LoadBE32(base + self + 204u);
  const uint32_t entry = static_cast<uint32_t>(((idx << 5) & 0xFFFFFFE0u) + self);
  const uint32_t mgr = LoadBE32(base + kMgrPtr);
  const float z = LoadBEF32(base + entry + 216u);
  const float y = LoadBEF32(base + entry + 212u);
  const float x = LoadBEF32(base + entry + 208u);
  StoreBEF32(base + frame.sp + 80u, x);
  StoreBEF32(base + frame.sp + 84u, y);
  StoreBEF32(base + frame.sp + 88u, z);
  ctx.r3.u64 = LoadBE32(base + mgr + 120u);
  ctx.r4.u64 = self64;
  ctx.r5.u64 = frame.sp + 80u;
  sub_82C62E10(ctx, base);

  idx = LoadBE32(base + self + 204u);
  uint32_t cont = 0u;
  do {
    idx = static_cast<uint32_t>(idx - 1u);
    const uint32_t r9 = static_cast<uint32_t>(idx + 7u);
    StoreBE32(base + self + 204u, idx);
    const uint32_t r10 = static_cast<uint32_t>(idx + 1u);
    const uint32_t off = (r9 << 5) & 0xFFFFFFE0u;
    // addic r7,r10,-1 (CA = r10!=0); subfe r6,r7,r10 => (r10 != 0)
    const uint32_t r6 = (r10 != 0u) ? 1u : 0u;
    const uint32_t r5 = LoadBE8(base + static_cast<uint32_t>(off + self));
    const uint32_t clz = (r5 == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(r5)));
    const uint32_t r3 = ((clz << 27) | (clz >> 5)) & 0x1u;
    cont = r3 & r6;
  } while (cont != 0u);

  if (static_cast<int32_t>(idx) > -1) {
    const uint32_t entry2 = static_cast<uint32_t>(((idx << 5) & 0xFFFFFFE0u) + self);
    const uint32_t mgr2 = LoadBE32(base + kMgrPtr);
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x820F7680u));
    StoreBEF32(base + frame.sp + 96u, LoadBEF32(base + entry2 + 208u));
    StoreBEF32(base + frame.sp + 100u, LoadBEF32(base + entry2 + 212u));
    StoreBEF32(base + frame.sp + 104u, LoadBEF32(base + entry2 + 216u));
    ctx.r3.u64 = LoadBE32(base + mgr2 + 120u);
    ctx.r4.u64 = self64;
    ctx.r5.u64 = frame.sp + 96u;
    sub_82C63B10(ctx, base);
  }
}

// sub_824A1AC0 (crackdown2_recomp.177.cpp:5961, 128L, 10c/10u, dir, i64)
REX_HOOK_RAW(sub_824A1AC0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_824A1AC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 176);
  const uint64_t self64 = ctx.r3.u64;
  for (uint32_t i = 0; i < 7u; ++i) {
    StoreBE16(base + frame.sp + 96u + i * 2u, LoadBE16(base + 0x82105D50u + i * 2u));
  }
  for (uint32_t i = 0; i < 5u; ++i) {
    StoreBE16(base + frame.sp + 80u + i * 2u, LoadBE16(base + 0x82105D60u + i * 2u));
  }
  ctx.r3.u64 = frame.sp + 128u;
  ctx.r4.s64 = static_cast<int32_t>(0x82105D6Cu);
  ctx.r5.s64 = 22;
  sub_82F1E480(ctx, base);
  for (uint32_t i = 0; i < 7u; ++i) {
    StoreBE16(base + frame.sp + 112u + i * 2u, LoadBE16(base + 0x82105D84u + i * 2u));
  }
  ctx.r3.u64 = self64;
  ctx.r4.u64 = frame.sp + 96u;
  ctx.r5.u64 = frame.sp + 80u;
  sub_824A1B88(ctx, base);
  ctx.r3.u64 = self64;
  ctx.r4.u64 = frame.sp + 128u;
  ctx.r5.u64 = frame.sp + 112u;
  sub_824A1B88(ctx, base);
}

// sub_824A4C98 (crackdown2_recomp.203.cpp:5665, 53L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_824A4C98) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_824A4C98(ctx, base);
    return;
  }
  const uint32_t key_ptr = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x83800C58u);
  uint32_t cur = LoadBE32(base + static_cast<uint32_t>(mgr + 0x0002C094u));
  const uint32_t end = LoadBE32(base + static_cast<uint32_t>(mgr + 0x0002C098u));
  if (cur != end) {
    const uint32_t want = LoadBE32(base + key_ptr);
    while (cur != end) {
      const uint32_t obj = LoadBE32(base + cur);
      const uint32_t inner = LoadBE32(base + obj + 8u);
      if (want == LoadBE32(base + inner)) {
        ctx.r3.u64 = static_cast<uint32_t>(obj + 48u);
        return;
      }
      cur = static_cast<uint32_t>(cur + 4u);
    }
  }
  ctx.r3.s64 = 0;
}

// sub_824BFA80 (crackdown2_recomp.109.cpp:6492, 134L, 10c/10u, leaf, fp,i64)
REX_HOOK_RAW(sub_824BFA80) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_824BFA80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 0x820FAD9Cu);
  StoreBE32(base + self + 0u, 0x82004398u);
  const float f13 = LoadBEF32(base + 0x8208E84Cu);
  StoreBE32(base + self + 24u, 0x8210A778u);
  const float f0 = LoadBEF32(base + 0x820F7680u);
  StoreBE8(base + self + 29u, 0u);
  StoreBEF32(base + self + 32u, f13);
  StoreBEF32(base + self + 36u, f0);
  StoreBEF32(base + self + 40u, f0);
  StoreBEF32(base + self + 48u, f0);
  StoreBEF32(base + self + 52u, f13);
  StoreBEF32(base + self + 56u, f0);
  StoreBEF32(base + self + 64u, f0);
  StoreBEF32(base + self + 68u, f0);
  StoreBEF32(base + self + 72u, f13);
  StoreBEF32(base + self + 80u, f0);
  StoreBEF32(base + self + 84u, f0);
  StoreBEF32(base + self + 88u, f0);
  StoreBE32(base + self + 96u, 0u);
  StoreBE32(base + self + 116u, 0x82139BA8u);
  StoreBE32(base + self + 120u, LoadBE32(base + 0x834146C4u + 0u));
  StoreBE32(base + self + 124u, LoadBE32(base + 0x834146C4u + 4u));
  StoreBE32(base + self + 128u, LoadBE32(base + 0x834146C4u + 8u));
  StoreBE32(base + self + 116u, 0x82139BA8u);
  StoreBE32(base + self + 132u, LoadBE32(base + 0x834146C4u + 12u));
  StoreBE32(base + self + 100u, 0u);
  StoreBE32(base + self + 104u, 0u);
  StoreBE32(base + self + 108u, 0u);
  StoreBE32(base + self + 112u, 0u);
}

// sub_824D3238 (crackdown2_recomp.61.cpp:6300, 93L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_824D3238) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_824D3238(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kGuard = 0x83A3EF68u;
  constexpr uint32_t kPtr = 0x83A3EF64u;
  constexpr uint32_t kCounter = 0x832B6A4Cu;
  const uint32_t guard = LoadBE32(base + kGuard);
  if ((guard & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + kPtr);
    return;
  }
  StoreBE32(base + kGuard, guard | 1u);
  ctx.r3.s64 = 92;
  sub_8264DDA0(ctx, base);
  if (ctx.r3.u32 != 0u) {
    const uint32_t id = LoadBE32(base + kCounter);
    StoreBE32(base + kCounter, static_cast<uint32_t>(id + 1u));
    ctx.r4.u64 = id;
    ctx.r5.s64 = static_cast<int32_t>(0x820F22C4u);
    ctx.r6.s64 = 320;
    sub_8264A890(ctx, base);
    StoreBE32(base + kPtr, ctx.r3.u32);
  } else {
    StoreBE32(base + kPtr, 0u);
    ctx.r3.s64 = 0;
  }
}

// sub_82614FF0 (crackdown2_recomp.175.cpp:9905, 108L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82614FF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82614FF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t pool = LoadBE32(base + self + 4u);
  const uint32_t used = LoadBE32(base + pool + 8u);
  const uint32_t cap = LoadBE32(base + pool + 4u);
  if (used >= cap) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t head = LoadBE32(base + pool + 12u);
  const uint32_t arr = LoadBE32(base + pool + 20u);
  const uint32_t off = (head << 2) & 0xFFFFFFFCu;
  const uint32_t node = LoadBE32(base + static_cast<uint32_t>(off + arr));
  StoreBE32(base + static_cast<uint32_t>(off + arr), 0u);
  const uint32_t cap2 = LoadBE32(base + pool + 4u);
  const uint32_t next_head = static_cast<uint32_t>(LoadBE32(base + pool + 12u) + 1u);
  StoreBE32(base + pool + 12u, (next_head < cap2) ? next_head : 0u);
  StoreBE32(base + pool + 8u, static_cast<uint32_t>(LoadBE32(base + pool + 8u) + 1u));
  if (node == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t tail = LoadBE32(base + self + 12u);
  if (tail == 0u) {
    StoreBE32(base + self + 12u, node);
    StoreBE32(base + node + 0u, 0u);
    StoreBE32(base + LoadBE32(base + self + 12u) + 4u, 0u);
    const uint32_t cnt = LoadBE32(base + self + 16u);
    StoreBE32(base + self + 8u, LoadBE32(base + self + 12u));
    StoreBE32(base + self + 16u, static_cast<uint32_t>(cnt + 1u));
  } else {
    StoreBE32(base + node + 0u, tail);
    StoreBE32(base + node + 4u, 0u);
    StoreBE32(base + LoadBE32(base + self + 12u) + 4u, node);
    const uint32_t cnt = LoadBE32(base + self + 16u);
    StoreBE32(base + self + 12u, node);
    StoreBE32(base + self + 16u, static_cast<uint32_t>(cnt + 1u));
  }
  ctx.r3.u64 = static_cast<uint32_t>(node + 8u);
}

// sub_826511F8 (crackdown2_recomp.197.cpp:10928, 128L, 10c/10u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_826511F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_826511F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t vtbl = LoadBE32(base + self + 0u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 292u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    StoreBEF32(base + self + 276u, LoadBEF32(base + src + 152u));
    ctx.r3.u64 = self64;
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + src + 148u));
    sub_824AB5E0(ctx, base);

    const double f13 = static_cast<double>(LoadBEF32(base + src + 156u));
    const int64_t i64_val = (std::isnan(f13) || f13 < -0x1p63)
        ? INT64_MIN
        : (f13 >= 0x1p63 ? INT64_MAX : static_cast<int64_t>(f13));
    const uint32_t lo32 = static_cast<uint32_t>(static_cast<uint64_t>(i64_val));
    StoreBE64(base + frame.sp + 80u, static_cast<uint64_t>(lo32));
    const float f8 = static_cast<float>(static_cast<double>(static_cast<int64_t>(lo32)));
    const double f9 = static_cast<double>(LoadBEF32(base + self + 276u));
    StoreBEF32(base + self + 280u, f8);
    ctx.r3.u64 = self64;
    ctx.f1.f64 = static_cast<double>(static_cast<float>(f9 * static_cast<double>(f8)));
    sub_82651688(ctx, base);
  }
  const uint32_t sub = LoadBE32(base + self + 244u);
  if (sub != 0u) {
    StoreBEF32(base + sub + 72u, LoadBEF32(base + src + 132u));
    StoreBEF32(base + sub + 76u, LoadBEF32(base + src + 136u));
    StoreBEF32(base + sub + 80u, LoadBEF32(base + src + 140u));
    StoreBEF32(base + sub + 84u, LoadBEF32(base + src + 144u));
  }
}

// sub_827611E0 (crackdown2_recomp.37.cpp:12842, 79L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_827611E0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_827611E0(ctx, base);
    return;
  }
  const uint32_t iter = ctx.r3.u32;
  const uint32_t node = LoadBE32(base + iter + 0u);
  if (LoadBE8(base + node + 29u) != 0u) {
    return;
  }
  uint32_t right = LoadBE32(base + node + 8u);
  if (LoadBE8(base + right + 29u) == 0u) {
    uint32_t left = LoadBE32(base + right + 0u);
    while (LoadBE8(base + left + 29u) == 0u) {
      right = left;
      left = LoadBE32(base + left + 0u);
    }
    StoreBE32(base + iter + 0u, right);
    return;
  }
  uint32_t parent = LoadBE32(base + node + 4u);
  while (LoadBE8(base + parent + 29u) == 0u && LoadBE32(base + iter + 0u) == LoadBE32(base + parent + 8u)) {
    StoreBE32(base + iter + 0u, parent);
    parent = LoadBE32(base + parent + 4u);
  }
  StoreBE32(base + iter + 0u, parent);
}

// sub_827F1CA8 (crackdown2_recomp.184.cpp:15548, 108L, 10c/10u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_827F1CA8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_827F1CA8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t child = LoadBE32(base + self + 148u);
  StoreBE32(base + self + 0u, 0x82154C54u);
  if (child != 0u) {
    const uint32_t vtbl = LoadBE32(base + child + 0u);
    ctx.r3.u64 = child;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  if (LoadBE32(base + self + 104u) != 0u) {
    const uint32_t sz = LoadBE32(base + self + 116u);
    const uint32_t stats = LoadBE32(base + 0x8377D18Cu);
    StoreBE32(base + stats + 152u, static_cast<uint32_t>(LoadBE32(base + stats + 152u) - sz));
    ctx.r3.u64 = LoadBE32(base + self + 112u);
    sub_827EC3D0(ctx, base);
    const uint32_t p104 = LoadBE32(base + self + 104u);
    if (p104 != 0u) {
      ctx.r3.u64 = p104;
      sub_8264DCF8(ctx, base);
      StoreBE32(base + self + 104u, 0u);
    }
    const uint32_t p108 = LoadBE32(base + self + 108u);
    if (p108 != 0u) {
      ctx.r3.u64 = p108;
      sub_8264DCF8(ctx, base);
      StoreBE32(base + self + 108u, 0u);
    }
  }
  StoreBE32(base + self + 0u, 0x82154D9Cu);
}

// sub_8281F440 (crackdown2_recomp.4.cpp:15566, 159L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_8281F440) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8281F440(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  const uint64_t idx0_64 = ctx.r3.u64;
  const int32_t idx0 = ctx.r3.s32;
  const int32_t idx1 = ctx.r4.s32;
  uint32_t val0 = 0u;
  if (idx0 >= 0) {
    const uint32_t begin = LoadBE32(base + 0x8392D460u + 4u);
    const uint32_t end = LoadBE32(base + 0x8392D460u + 8u);
    const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - begin), 2u));
    if (idx0 < count) {
      const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(((static_cast<uint32_t>(idx0) << 2) & 0xFFFFFFFCu) + begin));
      if (elem != 0u) {
        val0 = LoadBE32(base + elem + 20u);
      }
    }
  }
  uint32_t val1 = 0u;
  if (idx1 >= 0) {
    const uint32_t begin = LoadBE32(base + 0x8392D444u + 4u);
    const uint32_t end = LoadBE32(base + 0x8392D444u + 8u);
    const int32_t count = static_cast<int32_t>(PpcSraw(static_cast<uint32_t>(end - begin), 2u));
    if (idx1 < count) {
      const uint32_t elem = LoadBE32(base + static_cast<uint32_t>(((static_cast<uint32_t>(idx1) << 2) & 0xFFFFFFFCu) + begin));
      if (elem != 0u) {
        val1 = LoadBE32(base + elem + 20u);
      }
    }
  }
  StoreBE32(base + frame.sp + 84u, val0);
  StoreBE32(base + frame.sp + 88u, val1);
  StoreBE32(base + frame.sp + 92u, 0u);
  StoreBE32(base + frame.sp + 96u, 0u);
  StoreBE8(base + frame.sp + 100u, 1u);
  StoreBE32(base + frame.sp + 104u, 0u);
  StoreBE8(base + frame.sp + 108u, 0u);
  StoreBE8(base + frame.sp + 109u, 0u);
  const uint32_t begin = LoadBE32(base + 0x8392BC20u + 4u);
  const uint32_t end = LoadBE32(base + 0x8392BC20u + 8u);
  const int32_t diff = static_cast<int32_t>(end - begin);
  const uint32_t q = static_cast<uint32_t>(diff / 52);
  StoreBE8(base + frame.sp + 80u, static_cast<uint8_t>(q));
  ctx.r3.u64 = idx0_64;
  ctx.r4.u64 = q;
  ctx.r5.s64 = diff;
  ctx.r6.s64 = 1;
  ctx.r7.s64 = static_cast<int32_t>(0x8392BC20u);
  ctx.r8.s64 = 52;
  sub_82954E48(ctx, base);
  StoreBE32(base + frame.sp + 112u, ctx.r3.u32);
  StoreBE32(base + frame.sp + 116u, 0u);
  StoreBE32(base + frame.sp + 120u, 0u);
  StoreBE32(base + frame.sp + 124u, 0u);
  StoreBE32(base + frame.sp + 128u, 0u);
  ctx.r3.u64 = frame.sp + 80u;
  sub_8236FE10(ctx, base);
  ctx.r3.u64 = LoadBE8(base + frame.sp + 80u);
}

// sub_8283D748 (crackdown2_recomp.132.cpp:14822, 72L, 10c/10u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_8283D748) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8283D748(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t child = LoadBE32(base + self + 572u);
  StoreBE32(base + self + 0u, 0x8215B1C8u);
  StoreBE32(base + self + 560u, 0x8215D008u);
  if (child != 0u) {
    const uint32_t vtbl = LoadBE32(base + child + 0u);
    ctx.r3.u64 = child;
    ctx.r4.s64 = 1;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 0u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + self + 572u, 0u);
  }
  StoreBE32(base + self + 560u, 0x82102E64u);
  ctx.r3.u64 = self64;
  sub_82829CA8(ctx, base);
}

// sub_82840878 (crackdown2_recomp.214.cpp:15330, 65L, 10c/10u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82840878) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82840878(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  ctx.r3.u64 = LoadBE32(base + 0x83801614u);
  sub_822CA300(ctx, base);
  const uint32_t obj = (ctx.r3.u32 != 0u) ? LoadBE32(base + ctx.r3.u32 + 588u) : 0u;
  if (obj != 0u) {
    const uint32_t inner = LoadBE32(base + obj + 8u);
    const uint32_t vtbl = LoadBE32(base + inner + 0u);
    ctx.r3.u64 = inner;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 56u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r3.u64 = (ctx.r3.s32 == 8) ? 1u : 0u;
  } else {
    ctx.r3.s64 = 0;
  }
}

// sub_8284D908 (crackdown2_recomp.250.cpp:15298, 88L, 10c/10u, leaf, fp,i64)
REX_HOOK_RAW(sub_8284D908) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8284D908(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  const float f13 = LoadBEF32(base + 0x8208E84Cu);
  const float f0 = LoadBEF32(base + 0x820F7680u);
  StoreBEF32(base + self + 32u, f13);
  StoreBEF32(base + self + 36u, f0);
  StoreBEF32(base + self + 40u, f0);
  StoreBEF32(base + self + 48u, f0);
  StoreBEF32(base + self + 52u, f13);
  StoreBEF32(base + self + 56u, f0);
  StoreBEF32(base + self + 64u, f0);
  StoreBEF32(base + self + 68u, f0);
  StoreBEF32(base + self + 72u, f13);
  StoreBEF32(base + self + 80u, f0);
  StoreBEF32(base + self + 84u, f0);
  StoreBEF32(base + self + 88u, f0);
  StoreBE32(base + self + 0u, 0x8215BC40u);
  StoreBE32(base + self + 120u, 15u);
  StoreBE32(base + self + 116u, 0u);
  StoreBE8(base + self + 100u, 0u);
  StoreBE32(base + self + 124u, 0xFFFFFFFFu);
}

// sub_82880EB0 (crackdown2_recomp.157.cpp:15534, 78L, 10c/10u, dir, fp,i64)
REX_HOOK_RAW(sub_82880EB0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82880EB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t dst64 = ctx.r3.u64;
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + dst + 0u, LoadBE32(base + src + 0u));
  StoreBE32(base + dst + 4u, LoadBE32(base + src + 4u));
  StoreBE32(base + dst + 8u, LoadBE32(base + src + 8u));
  StoreBE32(base + dst + 12u, LoadBE32(base + src + 12u));
  StoreBEF32(base + dst + 16u, LoadBEF32(base + src + 16u));
  ctx.r3.u64 = static_cast<uint32_t>(dst + 20u);
  ctx.r4.u64 = static_cast<uint32_t>(src + 20u);
  sub_82D9ECE8(ctx, base);
  StoreBE8(base + dst + 24u, LoadBE8(base + src + 24u));
  StoreBE8(base + dst + 25u, LoadBE8(base + src + 25u));
  StoreBE8(base + dst + 26u, LoadBE8(base + src + 26u));
  ctx.r3.u64 = dst64;
}

// sub_82906D78 (crackdown2_recomp.167.cpp:18085, 72L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82906D78) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82906D78(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + 0x8380196Cu);
  for (uint32_t off = 308u; off <= 311u; ++off) {
    if (LoadBE8(base + obj + off) != 0u) {
      StoreBE8(base + obj + 65u, static_cast<uint8_t>(LoadBE8(base + obj + 65u) + 255u));
    }
    StoreBE8(base + obj + off, 0u);
  }
}

// sub_82919F90 (crackdown2_recomp.113.cpp:17804, 87L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82919F90) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82919F90(ctx, base);
    return;
  }
  const uint32_t code = ctx.r3.u32;
  const uint32_t out_a = ctx.r4.u32;
  const uint32_t out_b = ctx.r5.u32;
  uint32_t a = 1u;
  uint32_t b = 1u;
  if (code > 44u) {
    if (code == 49u || (code > 50u && code <= 53u) || (code > 57u && code <= 61u)) {
      a = 4u;
      b = 4u;
    }
  } else if (code == 44u || code == 39u) {
    a = 4u;
    b = 1u;
  } else if (code == 11u || code == 12u || code == 40u) {
    a = 2u;
    b = 1u;
  } else if (code > 17u && code <= 20u) {
    a = 4u;
    b = 4u;
  }
  StoreBE32(base + out_a, a);
  StoreBE32(base + out_b, b);
}

// sub_82939668 (crackdown2_recomp.76.cpp:17803, 91L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82939668) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82939668(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t state64 = ctx.r3.u64;
  const uint32_t state = ctx.r3.u32;
  const int64_t idx64 = ctx.r4.s64;
  const int32_t idx = ctx.r4.s32;
  uint32_t ok = 1u;
  uint32_t slot = 0u;
  if (idx > 0) {
    const uint32_t base_ptr = LoadBE32(base + state + 12u);
    const uint32_t off = (static_cast<uint32_t>(idx) << 3) & 0xFFFFFFF8u;
    slot = static_cast<uint32_t>(base_ptr + off - 8u);
  } else {
    ctx.r3.u64 = state64;
    ctx.r4.s64 = idx64;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  uint32_t ci = static_cast<uint32_t>(LoadBE32(base + state + 8u) - 8u);
  if (static_cast<int32_t>(LoadBE32(base + ci + 0u)) == 0) {
    ci = static_cast<uint32_t>(LoadBE32(base + state + 16u) + 52u);
  }
  const int32_t tt = static_cast<int32_t>(LoadBE32(base + slot + 0u));
  if (tt == 5 || tt == 7) {
    const uint32_t obj = LoadBE32(base + slot + 4u);
    StoreBE32(base + obj + 8u, LoadBE32(base + ci + 4u));
  } else {
    ok = 0u;
  }
  StoreBE32(base + state + 8u, static_cast<uint32_t>(LoadBE32(base + state + 8u) - 8u));
  ctx.r3.u64 = ok;
}

// sub_8293AB98 (crackdown2_recomp.55.cpp:18520, 16L, 10c/10u, leaf, i64)
REX_HOOK_RAW(sub_8293AB98) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8293AB98(ctx, base);
    return;
  }
  const uint32_t val = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  StoreBE32(base + dst + 8u, val);
  StoreBE32(base + dst + 0u, static_cast<uint32_t>(dst + 12u));
  StoreBE32(base + dst + 4u, 0u);
}

// sub_82A6F8F0 (crackdown2_recomp.232.cpp:21474, 101L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82A6F8F0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82A6F8F0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t page = ctx.r3.u32;
  const uint64_t size64 = ctx.r4.u64;
  const uint32_t size = ctx.r4.u32;
  const uint32_t pool = LoadBE32(base + (page & 0xFFFFF000u));
  if (size > 132u) {
    ctx.r3.u64 = pool;
    ctx.r4.u64 = size64;
    sub_82A6F878(ctx, base);
    return;
  }
  const uint32_t end = LoadBE32(base + pool + 140u);
  const uint32_t cur = LoadBE32(base + pool + 144u);
  const uint32_t rem = static_cast<uint32_t>(end - cur + 4096u);
  if (rem >= size) {
    StoreBE32(base + pool + 144u, static_cast<uint32_t>(cur + size));
    ctx.r3.u64 = cur;
    return;
  }
  const uint32_t bucket = static_cast<uint32_t>(((size >> 2) - 1u) << 2);
  const uint32_t free_ptr = LoadBE32(base + static_cast<uint32_t>(bucket + pool));
  if (free_ptr != 0u) {
    const uint32_t next = LoadBE32(base + free_ptr + 0u);
    StoreBE32(base + static_cast<uint32_t>(bucket + pool), next);
    ctx.r3.u64 = free_ptr;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = size64;
    sub_82F21F60(ctx, base);
    ctx.r3.u64 = free_ptr;
  } else {
    ctx.r3.u64 = pool;
    ctx.r4.u64 = size64;
    sub_82A6EF58(ctx, base);
  }
}

// ===== Wave 22 Part 4 (45 hooks) =====

// sub_82BD4530 (crackdown2_recomp.231.cpp:23509, 88L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82BD4530) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BD4530(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t r4_u64 = ctx.r4.u64;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t r5 = ctx.r5.u32;
  const uint32_t r6 = ctx.r6.u32;
  const uint8_t r7 = ctx.r7.u8;
  const int32_t r8 = ctx.r8.s32;
  StoreBE32(base + self + 12u, r6);
  StoreBE32(base + self + 0u, 0x820776FCu);
  StoreBE32(base + self + 8u, 0u);
  StoreBE16(base + self + 6u, 1u);
  StoreBE8(base + self + 24u, r7);
  StoreBE8(base + self + 25u, 0u);
  StoreBE32(base + self + 28u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
  StoreBE32(base + self + 16u, r4);
  StoreBE32(base + self + 20u, r5);
  if (r8 == 1) {
    ctx.r3.u64 = r4_u64;
    sub_82BD22E0(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 20u);
    sub_82BD22E0(ctx, base);
    const uint32_t p12 = LoadBE32(base + self + 12u);
    if (LoadBE16(base + p12 + 4u) != 0u) {
      StoreBE16(base + p12 + 6u, static_cast<uint16_t>(LoadBE16(base + p12 + 6u) + 1u));
    }
  }
  ctx.r3.u64 = self_u64;
}

// sub_82BD5368 (crackdown2_recomp.222.cpp:24399, 61L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82BD5368) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82BD5368(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t r4_u64 = ctx.r4.u64;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t r5 = ctx.r5.u32;
  StoreBE32(base + self + 16u, r5);
  StoreBE32(base + self + 0u, 0x820777B4u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE16(base + self + 6u, 1u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, r4);
  if (r4 != 0u) {
    ctx.r3.u64 = r4_u64;
    sub_82BD22E0(ctx, base);
  }
  ctx.r3.u64 = self_u64;
}

// sub_82C3DCC8 (crackdown2_recomp.143.cpp:25810, 67L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C3DCC8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C3DCC8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r8 = LoadBE32(base + self + 4u);
  const uint32_t data = LoadBE32(base + self + 8u);
  const uint32_t idx = (ctx.r4.u32 + 1u) * r8 - 1u;
  uint32_t ptr = data + ((idx >> 3) & 0x1FFFFFFFu);
  uint32_t bit = idx & 0x7u;
  uint32_t count = 0u;
  uint32_t out_bit = 0u;
  uint32_t result = 0u;
  do {
    const uint32_t byte_val = LoadBE8(base + ptr);
    if ((PpcSlw(1u, bit) & byte_val) != 0u) {
      result |= PpcSlw(1u, out_bit);
    }
    count += 1u;
    if (bit == 0u) {
      ptr -= 1u;
      bit = 7u;
    } else {
      bit -= 1u;
    }
    out_bit += 1u;
  } while (count != r8);
  ctx.r3.u64 = result;
}

// sub_82CF3B28 (crackdown2_recomp.234.cpp:25257, 18L, 10c/10u, leaf, i64)
REX_HOOK_RAW(sub_82CF3B28) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CF3B28(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  StoreBE32(base + self + 12u, r4);
  StoreBE32(base + self + 4u, 1u);
  StoreBE32(base + self + 0u, 0x82096598u);
}

// sub_82D39DB0 (crackdown2_recomp.242.cpp:25520, 42L, 10c/10u, dir, i64)
REX_HOOK_RAW(sub_82D39DB0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D39DB0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  sub_82D2C2C8(ctx, base);
  StoreBE32(base + self + 40u, 4u);
  StoreBE32(base + self + 0u, 0x82098088u);
  ctx.r3.u64 = self_u64;
}

// sub_82D39DF8 (crackdown2_recomp.52.cpp:28271, 12L, 10c/10u, dir, i64)
REX_HOOK_RAW(sub_82D39DF8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D39DF8(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r3.u32 + 0u, 0x82098088u);
  sub_82D2C328(ctx, base);
}

// sub_82D3A6D0 (crackdown2_recomp.26.cpp:27054, 44L, 10c/10u, dir, i64)
REX_HOOK_RAW(sub_82D3A6D0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D3A6D0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const int64_t self_s64 = ctx.r3.s64;
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, 0x820980D8u);
  ctx.r3.s64 = self_s64 + 16;
  sub_82D3B848(ctx, base);
  StoreBE32(base + self + 0u, 0x82097500u);
}

// sub_82DAC868 (crackdown2_recomp.140.cpp:28200, 64L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82DAC868) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DAC868(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  const uint32_t avail = LoadBE32(base + self + 520u);
  if (size <= avail) {
    const uint32_t cur = LoadBE32(base + self + 516u);
    const uint32_t next = (((cur + size) - 1u) & 0xFFFFFFFCu) + 4u;
    StoreBE32(base + self + 516u, next);
    const uint32_t used = (next - self) - 4u;
    const uint32_t rem = (used < 512u) ? (512u - used) : 0u;
    StoreBE32(base + self + 520u, rem);
    ctx.r3.u64 = cur;
    return;
  }
  uint32_t alloc = LoadBE32(base + self + 0u);
  if (alloc == 0u) {
    alloc = LoadBE32(base + 0x832EBA64u);
  }
  ctx.r3.u64 = alloc;
  ctx.r5.s64 = 4;
  ctx.r6.s64 = 0;
  sub_82D98458(ctx, base);
}

// sub_82DBBB68 (crackdown2_recomp.58.cpp:28746, 61L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82DBBB68) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DBBB68(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self + 4u);
  ctx.r3.u64 = self_u64;
  ctx.r4.u64 = self_u64;
  ctx.r5.s64 = static_cast<int64_t>(count) + 1;
  sub_82DBBA30(ctx, base);
  const uint32_t new_count = LoadBE32(base + self + 4u);
  const uint32_t data = LoadBE32(base + self + 0u);
  const uint32_t slot = ((new_count << 2) + data) - 4u;
  if (slot != 0u) {
    StoreBE32(base + slot, LoadBE32(base + src));
  }
}

// sub_82DD7D40 (crackdown2_recomp.230.cpp:29389, 66L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82DD7D40) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DD7D40(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t arg_u64 = ctx.r4.u64;
  const uint32_t flags = LoadBE32(base + self + 140u);
  ctx.r3.u64 = self_u64;
  ctx.r4.u64 = (flags >> 19) & 1u;
  sub_82DD5350(ctx, base);
  const int32_t rc = ctx.r3.s32;
  if (rc == -1) {
    ctx.r3.u64 = self_u64;
    ctx.r4.u64 = arg_u64;
    sub_82DB6F80(ctx, base);
  } else if (rc == 1) {
    ctx.r3.u64 = self_u64;
    ctx.r4.u64 = arg_u64;
    sub_82255190(ctx, base);
  }
}

// sub_82E10DF8 (crackdown2_recomp.199.cpp:28893, 76L, 10c/10u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E10DF8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E10DF8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + self + 20u);
  ctx.r3.s64 = 0;
  if (idx == 0u) {
    return;
  }
  const uint32_t count = LoadBE32(base + self + 4u);
  if (idx >= count || static_cast<int32_t>(idx) < 0) {
    return;
  }
  if (count == 0u) {
    return;
  }
  const uint32_t arr = LoadBE32(base + self + 0u);
  const uint32_t elem = LoadBE32(base + arr + (idx << 2));
  const uint32_t val = LoadBE32(base + elem + 16u);
  const uint32_t first = LoadBE32(base + arr + 0u);
  const uint32_t base_val = LoadBE32(base + first + 16u);
  ctx.r3.u64 = static_cast<uint64_t>(val) - static_cast<uint64_t>(base_val);
}

// sub_82E77FC0 (crackdown2_recomp.11.cpp:27688, 54L, 10c/10u, dir, i64,carry)
REX_HOOK_RAW(sub_82E77FC0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E77FC0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t a = LoadBE32(base + self + 56u);
  if (a == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t b = LoadBE32(base + self + 60u);
  if (b == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = a;
  ctx.r4.u64 = b;
  sub_82DB6A60(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.s64 += 104;
  sub_82DCCDE0(ctx, base);
}

// sub_82F09D90 (crackdown2_recomp.23.cpp:32649, 60L, 10c/10u, dir, i64)
REX_HOOK_RAW(sub_82F09D90) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F09D90(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 160);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = 0x820F9C58u;
  sub_823CD588(ctx, base);
  ctx.r3.u64 = frame.sp + 112u;
  ctx.r4.u64 = frame.sp + 80u;
  sub_823CDB50(ctx, base);
  sub_823CDB90(ctx, base);
  StoreBE32(base + frame.sp + 112u, 0x820FAA24u);
  ctx.r3.u64 = frame.sp + 112u;
  sub_823CDA98(ctx, base);
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.s64 = 1;
  ctx.r5.s64 = 0;
  sub_823D0ED0(ctx, base);
}

// sub_822A9B20 (crackdown2_recomp.140.cpp:1554, 52L, 10c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_822A9B20) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_822A9B20(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  ctx.r3.u64 = LoadBE32(base + 0x83092604u) & 0xFFu;
  ctx.r4.s64 = 254;
  ctx.r5.u64 = frame.sp + 80u;
  sub_829567D8(ctx, base);
  ctx.r3.u64 = (ctx.r3.u32 == 0u && LoadBE32(base + frame.sp + 80u) != 0u) ? 1u : 0u;
}

// sub_822CFEF0 (crackdown2_recomp.149.cpp:1971, 28L, 10c/9u, leaf, i64)
REX_HOOK_RAW(sub_822CFEF0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_822CFEF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x832CFB18u);
  const uint32_t count = LoadBE32(base + self + 8u);
  const uint32_t ptr = LoadBE32(base + self + 0u);
  const uint32_t bytes = (count + 1u) << 3;
  const uint32_t vtbl = LoadBE32(base + mgr + 0u);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = ptr;
  ctx.r5.u64 = bytes;
  ctx.r6.s64 = 20;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 20u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_822E9A88 (crackdown2_recomp.0.cpp:1677, 130L, 10c/9u, leaf, fp,i64,carry)
REX_HOOK_RAW(sub_822E9A88) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_822E9A88(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32 & 0xFFu;
  const int32_t s584 = static_cast<int16_t>(LoadBE16(base + self + 584u));
  const uint32_t idx = (s584 > -1 && LoadBE32(base + self + 1440u) != 2u) ? 1u : 0u;
  const uint32_t sub = self + idx * 208u;
  const int32_t s376 = static_cast<int16_t>(LoadBE16(base + sub + 376u));
  if (s376 <= -1) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x830BD228u));
    return;
  }
  const double num = static_cast<double>(LoadBEF32(base + sub + (flag != 0u ? 284u : 280u)));
  const uint32_t ptr = LoadBE32(base + sub + 196u);
  const double den = static_cast<double>(ptr != 0u ? LoadBEF32(base + ptr) : LoadBEF32(base + 0x830BD4C8u));
  const double lo = static_cast<double>(LoadBEF32(base + 0x830BD224u));
  if (!(den > lo)) {
    ctx.f1.f64 = lo;
    return;
  }
  const double ratio = static_cast<double>(static_cast<float>(num / den));
  const double hi = static_cast<double>(LoadBEF32(base + 0x830BD228u));
  if (ratio > hi) {
    ctx.f1.f64 = hi;
    return;
  }
  if (ratio < lo) {
    ctx.f1.f64 = lo;
    return;
  }
  ctx.f1.f64 = ratio;
}

// sub_82704FF8 (crackdown2_recomp.224.cpp:12227, 86L, 10c/9u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_82704FF8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82704FF8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 17u) == 0u) {
    return;
  }
  const uint32_t obj = LoadBE32(base + self + 8u);
  StoreBE8(base + self + 17u, 0u);
  StoreBE8(base + self + 16u, 0u);
  StoreBEF32(base + self + 12u, LoadBEF32(base + 0x820F7680u));
  if (obj != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83800DD4u);
    ctx.r4.u64 = obj;
    sub_82BCCF48(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 8u);
    sub_82BD2300(ctx, base);
    StoreBE32(base + self + 8u, 0u);
  }
  const uint32_t vtbl = LoadBE32(base + self + 0u);
  ctx.r3.u64 = self_u64;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 48u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_8272C5F8 (crackdown2_recomp.10.cpp:11930, 126L, 10c/9u, dir+ind, bctrl,fp,i64,carry)
REX_HOOK_RAW(sub_8272C5F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8272C5F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + self + 0u);
  if (p0 != 0u) {
    StoreBE32(base + p0 + 116u, LoadBE32(base + p0 + 116u) | 16u);
    StoreBEF32(base + p0 + 88u, LoadBEF32(base + 0x830B7F40u));
    const uint32_t p0b = LoadBE32(base + self + 0u);
    if (LoadBE32(base + p0b + 132u) != 0u && LoadBE32(base + p0b + 288u) == 0u) {
      constexpr uint32_t kHead = 0x838012F0u;
      const uint32_t old_head = LoadBE32(base + kHead);
      StoreBE32(base + p0b + 292u, old_head);
      if (old_head != 0u) {
        StoreBE32(base + old_head + 288u, p0b + 292u);
      }
      StoreBE32(base + p0b + 288u, kHead);
      StoreBE32(base + kHead, p0b);
    }
    const uint32_t p0c = LoadBE32(base + self + 0u);
    const uint32_t rc = LoadBE32(base + p0c + 112u) - 1u;
    StoreBE32(base + p0c + 112u, rc);
    if (rc == 0u) {
      ctx.r3.u64 = p0c;
      sub_8245C7F0(ctx, base);
    }
    StoreBE32(base + self + 0u, 0u);
  }
  const uint32_t p4 = LoadBE32(base + self + 4u);
  if (p4 != 0u) {
    const uint32_t vtbl = LoadBE32(base + p4 + 0u);
    ctx.r3.u64 = p4;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 0u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// sub_8291BF38 (crackdown2_recomp.202.cpp:16363, 52L, 10c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_8291BF38) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8291BF38(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  uint32_t r10 = LoadBE32(base + self + 12024u);
  const uint32_t r11 = LoadBE32(base + self + 12028u);
  r10 = ((r4 << 24) & 0x1F000000u) | (r10 & 0xE0FFFFFFu);
  StoreBE32(base + self + 12024u, r10);
  if ((r11 & 0x80000000u) == 0u) {
    return;
  }
  if ((r11 & 0x40000000u) == 0u) {
    return;
  }
  StoreBE32(base + self + 10552u, r10);
  StoreBE32(base + self + 10584u, r10);
  StoreBE32(base + self + 10588u, r10);
  StoreBE32(base + self + 10592u, r10);
  StoreBE64(base + self + 16u, LoadBE64(base + self + 16u) | 0x407ull);
}

// sub_82945850 (crackdown2_recomp.211.cpp:18619, 29L, 10c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82945850) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82945850(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t p80 = LoadBE32(base + self + 80u);
  if (p80 != 0u) {
    StoreBE32(base + p80 + 1360u, ctx.r4.u32);
    const uint32_t p80b = LoadBE32(base + self + 80u);
    ctx.r3.u64 = p80b + 16u;
    ctx.r4.s64 = 1;
    sub_82F21740(ctx, base);
    return;
  }
  const uint32_t vtbl = LoadBE32(base + self + 16u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 40u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82CDB800 (crackdown2_recomp.149.cpp:25821, 172L, 10c/9u, dir+ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82CDB800) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CDB800(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x832E13CCu);
  if (mgr == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = mgr;
  sub_82CF9008(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  if ((LoadBE8(base + self + 206u) & 0x4u) == 0u) {
    if (LoadBE32(base + self + 364u) == 0u) {
      const uint32_t obj = LoadBE32(base + self + 96u);
      const uint32_t vtbl = LoadBE32(base + obj + 0u);
      ctx.r3.u64 = obj;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 268u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if (ctx.r3.u32 != 0u || (LoadBE8(base + self + 206u) & 0x2u) != 0u) {
        const uint32_t p52 = LoadBE32(base + self + 52u);
        const uint32_t arg5 = (p52 != 0u) ? LoadBE32(base + p52 + 8u) : 1u;
        const uint32_t p100 = LoadBE32(base + self + 100u);
        uint32_t bits = (LoadBE32(base + p100 + 40u) >> 14) & 0x3FFFFu;
        uint32_t count = 0u;
        while (bits != 0u) {
          bits &= (bits - 1u);
          count += 1u;
        }
        ctx.r3.u64 = LoadBE8(base + mgr + 77u);
        ctx.r4.u64 = count & 0xFFFFu;
        ctx.r5.u64 = arg5;
        sub_82D10028(ctx, base);
        StoreBE32(base + self + 364u, ctx.r3.u32);
      }
    }
    const uint32_t handle = LoadBE32(base + self + 364u);
    if (handle != 0u) {
      const uint32_t obj = LoadBE32(base + self + 96u);
      const uint32_t vtbl = LoadBE32(base + obj + 0u);
      ctx.r3.u64 = obj;
      ctx.r4.u64 = handle;
      ctx.r5.u64 = LoadBE32(base + self + 100u);
      ctx.r6.u64 = LoadBE32(base + self + 104u);
      ctx.r7.s64 = 1;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 256u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    StoreBE8(base + self + 206u, static_cast<uint8_t>(LoadBE8(base + self + 206u) | 0x4u));
  }
  ctx.r3.u64 = LoadBE32(base + self + 364u);
}

// sub_82E32E30 (crackdown2_recomp.30.cpp:27953, 61L, 10c/9u, leaf, i64,carry)
REX_HOOK_RAW(sub_82E32E30) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E32E30(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r11 = LoadBE32(base + self + 0u);
  uint32_t cur = LoadBE32(base + self + 4u);
  const uint32_t lim0 = LoadBE32(base + LoadBE32(base + r11 + 0u) + 4u);
  if (static_cast<int32_t>(cur) > static_cast<int32_t>(lim0)) {
    return;
  }
  cur += 1u;
  StoreBE32(base + self + 4u, cur);
  const uint32_t lim1 = LoadBE32(base + LoadBE32(base + r11 + 0u) + 4u);
  if (cur > lim1) {
    return;
  }
  for (;;) {
    cur = LoadBE32(base + self + 4u);
    const uint32_t arr = LoadBE32(base + r11 + 0u);
    if (static_cast<int32_t>(LoadBE32(base + arr + cur * 12u + 8u)) != -2) {
      return;
    }
    cur += 1u;
    StoreBE32(base + self + 4u, cur);
    const uint32_t cur2 = LoadBE32(base + self + 4u);
    const uint32_t p0 = LoadBE32(base + self + 0u);
    const uint32_t lim2 = LoadBE32(base + LoadBE32(base + p0 + 0u) + 4u);
    if (cur2 > lim2) {
      return;
    }
  }
}

// sub_82E7CF28 (crackdown2_recomp.85.cpp:30130, 46L, 10c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82E7CF28) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82E7CF28(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  if (LoadBE8(base + self + 32u) == 1u) {
    return;
  }
  do {
    ctx.r3.u64 = self_u64;
    sub_82E7A5C0(ctx, base);
  } while (LoadBE8(base + self + 32u) == 3u);
}

// sub_82F09E48 (crackdown2_recomp.201.cpp:29365, 66L, 10c/9u, dir, i64,carry)
REX_HOOK_RAW(sub_82F09E48) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F09E48(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint64_t str_u64 = ctx.r4.u64;
  const uint32_t str = ctx.r4.u32;
  ctx.r3.u64 = self_u64;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  sub_82F08D50(ctx, base);
  uint32_t len = 0u;
  while (LoadBE8(base + str + len) != 0u) {
    len += 1u;
  }
  ctx.r3.u64 = self_u64;
  ctx.r4.u64 = str_u64;
  ctx.r5.u64 = len;
  sub_82F093B0(ctx, base);
  ctx.r3.u64 = self_u64;
}

// sub_82F16188 (crackdown2_recomp.52.cpp:33147, 39L, 10c/9u, dir+ind, bctrl,i64)
REX_HOOK_RAW(sub_82F16188) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82F16188(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  const uint32_t vtbl = LoadBE32(base + self + 0u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r4.u64 = ctx.r3.u64;
  ctx.r3.u64 = 0x820D6FC0u;
  sub_82F16100(ctx, base);
}

// sub_82307680 (crackdown2_recomp.23.cpp:2357, 91L, 10c/8u, ind, bctrl,i64,carry)
REX_HOOK_RAW(sub_82307680) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82307680(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint32_t arr = LoadBE32(base + self + 244u);
  const uint32_t idx = LoadBE32(base + 0x83800D28u);
  const uint32_t entry = idx * 800u + arr;
  uint32_t res = 0u;
  if (LoadBE8(base + entry + 216u) != 0u && (LoadBE8(base + self + 4576u) & 0x40u) == 0u) {
    uint32_t vtbl = LoadBE32(base + self + 0u);
    ctx.r3.u64 = self_u64;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 1316u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      vtbl = LoadBE32(base + self + 0u);
      ctx.r3.u64 = self_u64;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 1320u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if ((ctx.r3.u32 & 0xFFu) == 0u) {
        res = 1u;
      }
    }
  }
  ctx.r3.u64 = res;
}

// sub_825E1780 (crackdown2_recomp.212.cpp:7203, 115L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_825E1780) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_825E1780(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t lo16 = r4 & 0xFFFFu;
  const uint32_t off = (lo16 + ((r4 << 2) & 0x3FFFCu)) << 2;
  const uint32_t mgr = LoadBE32(base + 0x83800BC4u);
  const uint32_t table = LoadBE32(base + LoadBE32(base + mgr + 0u) + 204u);
  ctx.r3.u64 = off + table;
  ctx.r4.s64 = 3;
  sub_825EFE70(ctx, base);
  const uint32_t cnt_addr = self + 405744u;
  StoreBE32(base + cnt_addr, LoadBE32(base + cnt_addr) - 1u);
  if (LoadBE8(base + self + 405772u) != 0u) {
    constexpr uint32_t kRing = 0x83742210u;
    const uint32_t idx = LoadBE32(base + kRing + 4u);
    const uint32_t elem_off = idx << 2;
    StoreBE8(base + kRing + 14u + elem_off, 3u);
    StoreBE16(base + kRing + 12u + elem_off, static_cast<uint16_t>(r4));
    const uint32_t widx = LoadBE32(base + kRing + 4u) + 1u;
    const uint32_t total = LoadBE32(base + kRing + 0u) + 1u;
    StoreBE32(base + kRing + 0u, total);
    StoreBE32(base + kRing + 4u, widx);
    if (widx >= 32768u) {
      StoreBE32(base + kRing + 4u, 0u);
    }
  }
}

// sub_827F12D0 (crackdown2_recomp.139.cpp:13767, 51L, 10c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_827F12D0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_827F12D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t cursor_ptr = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + self + 0u);
  if (count == 0u) {
    StoreBE32(base + self + 4u, 0u);
    StoreBE32(base + self + 0u, 0u);
    return;
  }
  const uint32_t c0 = (LoadBE32(base + cursor_ptr + 0u) + 15u) & 0xFFFFFFF0u;
  StoreBE32(base + cursor_ptr + 0u, c0);
  StoreBE32(base + self + 0u, c0);
  const uint32_t c1 = LoadBE32(base + cursor_ptr + 0u);
  const uint32_t end = (((count << 5) + c1) - 17u) & 0xFFFFFFF0u;
  StoreBE32(base + cursor_ptr + 0u, end);
  StoreBE32(base + self + 4u, end);
  const uint32_t c2 = LoadBE32(base + cursor_ptr + 0u);
  StoreBE32(base + cursor_ptr + 0u, c2 + 32u);
}

// sub_8283D5F8 (crackdown2_recomp.125.cpp:16451, 60L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_8283D5F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8283D5F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 128);
  const uint64_t arg_u64 = ctx.r3.u64;
  ctx.r3.u64 = frame.sp + 80u;
  ctx.r4.u64 = arg_u64;
  sub_82438348(ctx, base);
  const uint32_t cap = LoadBE32(base + frame.sp + 104u);
  const uint32_t buf = (cap >= 8u) ? LoadBE32(base + frame.sp + 84u) : (frame.sp + 84u);
  ctx.r3.u64 = buf;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 3;
  ctx.r6.s64 = 5000;
  sub_828E31F8(ctx, base);
  if (LoadBE32(base + frame.sp + 104u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + frame.sp + 84u);
    sub_8264DCF8(ctx, base);
  }
}

// sub_82871860 (crackdown2_recomp.104.cpp:15431, 96L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82871860) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82871860(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t val_u64 = ctx.r4.u64;
  const uint32_t val = ctx.r4.u32;
  if (val == LoadBE32(base + self + 592u)) {
    return;
  }
  const uint32_t p568 = LoadBE32(base + self + 568u);
  StoreBE8(base + p568 + 1088u, 1u);
  if (val > LoadBE32(base + self + 592u)) {
    sub_821E9848(ctx, base);
    if (ctx.r3.u32 != 0u) {
      ctx.r3.s64 += 10264;
      sub_828322E0(ctx, base);
    }
    ctx.r3.u64 = self_u64;
    sub_82399A00(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      const uint32_t cur = LoadBE32(base + self + 592u);
      ctx.r3.u64 = val_u64 - static_cast<uint64_t>(cur);
      sub_82885720(ctx, base);
    }
    const uint32_t cur2 = LoadBE32(base + self + 592u);
    ctx.r3.u64 = self_u64;
    ctx.r4.u64 = val_u64 - static_cast<uint64_t>(cur2);
    sub_828648E8(ctx, base);
  }
  StoreBE32(base + self + 592u, val);
}

// sub_8291BEB8 (crackdown2_recomp.239.cpp:16628, 52L, 10c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_8291BEB8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_8291BEB8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  uint32_t r10 = LoadBE32(base + self + 12024u);
  const uint32_t r11 = LoadBE32(base + self + 12028u);
  r10 = ((r4 << 21) & 0x00E00000u) | (r10 & 0xFF1FFFFFu);
  StoreBE32(base + self + 12024u, r10);
  if ((r11 & 0x80000000u) == 0u) {
    return;
  }
  if ((r11 & 0x40000000u) == 0u) {
    return;
  }
  StoreBE32(base + self + 10552u, r10);
  StoreBE32(base + self + 10584u, r10);
  StoreBE32(base + self + 10588u, r10);
  StoreBE32(base + self + 10592u, r10);
  StoreBE64(base + self + 16u, LoadBE64(base + self + 16u) | 0x407ull);
}

// sub_82939B70 (crackdown2_recomp.167.cpp:18637, 110L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82939B70) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82939B70(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint64_t self_u64 = ctx.r3.u64;
  const uint32_t self = ctx.r3.u32;
  const uint64_t n_u64 = ctx.r4.u64;
  const uint32_t n = ctx.r4.u32;
  const int32_t n_s32 = ctx.r4.s32;
  const uint32_t p16 = LoadBE32(base + self + 16u);
  if (LoadBE32(base + p16 + 36u) >= LoadBE32(base + p16 + 32u)) {
    sub_82947A98(ctx, base);
  }
  if (n_s32 >= 2) {
    const uint32_t r11 = LoadBE32(base + self + 12u);
    const uint32_t r10 = LoadBE32(base + self + 8u);
    const int32_t shifted = static_cast<int32_t>(PpcSraw(r10 - r11, 3));
    ctx.r3.u64 = self_u64;
    ctx.r4.u64 = n_u64;
    ctx.r5.s64 = static_cast<int64_t>(shifted) - 1;
    sub_82948800(ctx, base);
    const uint32_t top = LoadBE32(base + self + 8u);
    StoreBE32(base + self + 8u, (top - (n << 3)) + 8u);
  } else if (n_s32 == 0) {
    const uint32_t slot = LoadBE32(base + self + 8u);
    StoreBE32(base + slot + 0u, 4u);
    ctx.r3.u64 = self_u64;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    sub_8294AB28(ctx, base);
    StoreBE32(base + slot + 4u, ctx.r3.u32);
    StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
  }
}

// sub_82C3BF88 (crackdown2_recomp.7.cpp:25657, 100L, 10c/8u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82C3BF88) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C3BF88(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  ctx.r3.u64 = ctx.r5.u64;
  sub_82C3E028(ctx, base);
  const uint32_t res_id = ctx.r3.u32;
  if (static_cast<int32_t>(idx) < 0 || idx >= LoadBE32(base + self + 4u)) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x832D4330u);
  if (res_id >= LoadBE32(base + mgr + 16u)) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t arr52 = LoadBE32(base + self + 52u);
  const uint32_t target_arr = LoadBE32(base + arr52 + res_id * 28u + 20u);
  const uint32_t base_arr = LoadBE32(base + self + 44u);
  const uint32_t off = idx << 2;
  const float thresh = LoadBEF32(base + 0x832D5078u);
  const double f0 = static_cast<double>(thresh);
  const double f12 = static_cast<double>(LoadBEF32(base + target_arr + off));
  const double f13 = static_cast<double>(LoadBEF32(base + base_arr + off));
  const double sum = static_cast<double>(static_cast<float>(f13 + f12));
  if (sum < f0) {
    StoreBEF32(base + target_arr + off, thresh);
    ctx.r3.s64 = 1;
    return;
  }
  ctx.r3.s64 = 0;
}

// sub_82C84E20 (crackdown2_recomp.236.cpp:25101, 45L, 10c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82C84E20) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82C84E20(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle = ctx.r4.u32;
  if ((handle & 0x80000000u) != LoadBE32(base + self + 20u)) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t base_ptr = LoadBE32(base + self + 0u);
  const uint32_t entry = base_ptr + ((handle << 3) & 0x07FFFFF8u);
  if (entry < base_ptr || entry >= LoadBE32(base + self + 16u)) {
    ctx.r3.s64 = 0;
    return;
  }
  if (LoadBE8(base + entry + 4u) != ((handle >> 24) & 0x7Fu)) {
    ctx.r3.s64 = 0;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + entry + 0u);
}

// sub_82CDB770 (crackdown2_recomp.25.cpp:26768, 30L, 10c/8u, leaf, i64,imp)
REX_HOOK_RAW(sub_82CDB770) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CDB770(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  ctx.r3.u64 = 0x832E1354u;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.s64 = 1;
}

// sub_82D5A798 (crackdown2_recomp.82.cpp:28020, 58L, 10c/8u, leaf, i64,carry)
REX_HOOK_RAW(sub_82D5A798) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D5A798(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t tag = LoadBE16(base + self + 0u);
  if (tag != 65534u) {
    ctx.r3.u64 = tag;
    return;
  }
  const uint32_t p = self + 28u;
  constexpr uint32_t kRef = 0x82098B94u;
  int32_t diff = 0;
  for (uint32_t i = 0u; i < 12u; ++i) {
    diff = static_cast<int32_t>(LoadBE8(base + p + i)) - static_cast<int32_t>(LoadBE8(base + kRef + i));
    if (diff != 0) {
      break;
    }
  }
  ctx.r3.u64 = (diff == 0) ? (LoadBE32(base + self + 24u) & 0xFFFFu) : 0u;
}

// sub_82D65C10 (crackdown2_recomp.210.cpp:27092, 73L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82D65C10) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82D65C10(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  sub_82D652A8(ctx, base);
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
    const uint32_t cnt = LoadBE32(base + self + 32u);
    StoreBE32(base + self + 28u, node);
    StoreBE32(base + self + 32u, cnt + 1u);
  }
}

// sub_82DA39F8 (crackdown2_recomp.100.cpp:28039, 61L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82DA39F8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DA39F8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t arr = ctx.r3.u32;
  uint32_t count = ctx.r4.u32;
  if (count == 0u) {
    return;
  }
  uint32_t cur = (arr + (count << 2)) - 4u;
  do {
    const uint32_t item = LoadBE32(base + cur);
    ctx.r3.u64 = item;
    if (item != 0u) {
      sub_82DA1F60(ctx, base);
    }
    cur -= 4u;
    count -= 1u;
  } while (count != 0u);
}

// sub_82DB7BD0 (crackdown2_recomp.28.cpp:28314, 74L, 10c/8u, dir, i64,carry)
REX_HOOK_RAW(sub_82DB7BD0) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82DB7BD0(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  const uint32_t target = ctx.r4.u32;
  ctx.r4.s64 = ctx.r3.s64 + 2776;
  ctx.r3.u64 = frame.sp + 80u;
  sub_82EBBB70(ctx, base);
  const uint32_t obj = LoadBE32(base + frame.sp + 80u);
  if (obj != 0u) {
    StoreBE32(base + obj + 4u, LoadBE32(base + obj + 4u) + 1u);
    ctx.r3.u64 = obj;
    sub_82D98D70(ctx, base);
  }
  const uint32_t diff = target - obj;
  const uint32_t lz = (diff == 0u ? 32u : static_cast<uint32_t>(__builtin_clz(diff)));
  const uint32_t eq = (lz >> 5) & 1u;
  if (obj != 0u) {
    ctx.r3.u64 = obj;
    sub_82D98D70(ctx, base);
  }
  ctx.r3.u64 = eq;
}

// sub_82ECE7A8 (crackdown2_recomp.218.cpp:29348, 12L, 10c/8u, dir, i64)
REX_HOOK_RAW(sub_82ECE7A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82ECE7A8(ctx, base);
    return;
  }
  ctx.r6.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.s64 = 1;
  sub_82ECE710(ctx, base);
}

// sub_826DFA18 (crackdown2_recomp.162.cpp:11444, 134L, 10c/7u, leaf, i64,carry)
REX_HOOK_RAW(sub_826DFA18) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_826DFA18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t node1 = self + 68u;
  if (LoadBE32(base + self + 80u) != 0u) {
    const uint32_t next = LoadBE32(base + node1 + 8u);
    const uint32_t prev = LoadBE32(base + node1 + 4u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t prev2 = LoadBE32(base + node1 + 4u);
    const uint32_t next2 = LoadBE32(base + node1 + 8u);
    StoreBE32(base + prev2 + 8u, next2);
  }
  StoreBE32(base + node1 + 12u, 0u);
  const uint32_t node2 = self + 52u;
  if (LoadBE32(base + self + 64u) != 0u) {
    const uint32_t next = LoadBE32(base + node2 + 8u);
    const uint32_t prev = LoadBE32(base + node2 + 4u);
    StoreBE32(base + next + 4u, prev);
    const uint32_t next2 = LoadBE32(base + node2 + 8u);
    const uint32_t prev2 = LoadBE32(base + node2 + 4u);
    StoreBE32(base + prev2 + 8u, next2);
  }
  StoreBE32(base + node2 + 12u, 0u);
  StoreBE8(base + self + 88u, 0u);
  StoreBE32(base + self + 0u, 0u);
}

// sub_828941E8 (crackdown2_recomp.173.cpp:15517, 86L, 10c/7u, dir, i64)
REX_HOOK_RAW(sub_828941E8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_828941E8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 112);
  constexpr uint32_t kGlobal = 0x837FA51Cu;
  StoreBE32(base + kGlobal + 4u, 0xFFFFFFFFu);
  StoreBE32(base + kGlobal + 8u, 0xFFFFFFFFu);
  ctx.r3.s64 = 10;
  sub_8230FCE0(ctx, base);
  ctx.r3.s64 = 7;
  sub_82894870(ctx, base);
  ctx.r3.s64 = 2;
  sub_82894870(ctx, base);
  constexpr uint32_t kObj = 0x83A026F4u;
  ctx.r3.u64 = kObj;
  sub_8252BDE8(ctx, base);
  StoreBE32(base + frame.sp + 80u, 10u);
  const uint32_t p4 = LoadBE32(base + kObj + 4u);
  ctx.r3.u64 = kObj;
  ctx.r4.u64 = LoadBE32(base + p4 + 0u);
  ctx.r5.u64 = frame.sp + 80u;
  sub_82902428(ctx, base);
  ctx.r3.s64 = 0;
  ctx.r4.s64 = 0;
  sub_828AEFB0(ctx, base);
  sub_828AF220(ctx, base);
}

// sub_82896A08 (crackdown2_recomp.47.cpp:17613, 74L, 10c/7u, ind, bctrl,i64)
REX_HOOK_RAW(sub_82896A08) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82896A08(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  constexpr uint32_t kIdx = 0x837C3120u;
  constexpr uint32_t kCounts = 0x837C3124u;
  constexpr uint32_t kObjs = 0x83A027D0u;
  const uint32_t idx = LoadBE32(base + kIdx);
  const uint32_t idx4 = idx << 2;
  const uint32_t count = LoadBE32(base + kCounts + idx4);
  const uint32_t slot = ((idx + idx4) << 2) + count;
  StoreBE32(base + kCounts + idx4, count + 1u);
  const uint32_t obj = LoadBE32(base + kObjs + (slot << 2));
  const uint32_t vtbl = LoadBE32(base + obj + 0u);
  ctx.r3.u64 = obj;
  ctx.r4.s64 = 1;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 8u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = obj;
}

// sub_829559A8 (crackdown2_recomp.88.cpp:17282, 80L, 10c/7u, dir, i64,imp,carry)
REX_HOOK_RAW(sub_829559A8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_829559A8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t size = ctx.r3.u32;
  const uint32_t align = ctx.r4.u32;
  const uint32_t r5_in = ctx.r5.u32;
  uint32_t protect = ctx.r6.u32;
  if (LoadBE32(base + 0x832B73E0u) != 0u) {
    protect &= 0xDFFFFFFFu;
  }
  ctx.r3.s64 = 0;
  ctx.r4.u64 = size;
  ctx.r5.u64 = protect;
  if (static_cast<int32_t>(align) == -1) {
    ctx.r6.s64 = 0;
    ctx.r7.s64 = -1;
    ctx.r8.u64 = r5_in;
  } else {
    ctx.r6.u64 = align;
    ctx.r7.u64 = (size + align) - 1u;
    ctx.r8.s64 = 0;
  }
  __imp__MmAllocatePhysicalMemoryEx(ctx, base);
  const uint64_t ptr_u64 = ctx.r3.u64;
  if (ctx.r3.u32 == 0u) {
    ctx.r3.s64 = 8;
    sub_82959EA0(ctx, base);
  }
  ctx.r3.u64 = ptr_u64;
}

// sub_82CED8B8 (crackdown2_recomp.253.cpp:22540, 115L, 10c/7u, dir, fp,i64,carry)
REX_HOOK_RAW(sub_82CED8B8) {
  if (!Wave22NativeHooksEnabled() || !base) {
    __imp__sub_82CED8B8(ctx, base);
    return;
  }
  ScopedFrame frame(ctx, base, 96);
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 104u) == 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
    ctx.r4.s64 = 52;
    sub_82CBC9F0(ctx, base);
    const uint32_t p = ctx.r3.u32;
    if (p != 0u) {
      const float z = LoadBEF32(base + 0x8211499Cu);
      StoreBE32(base + p + 0u, 0x82097500u);
      for (uint32_t off = 4u; off <= 48u; off += 4u) {
        StoreBEF32(base + p + off, z);
      }
    }
    StoreBE32(base + self + 104u, p);
  }
  ctx.r3.u64 = (LoadBE32(base + self + 104u) != 0u) ? 1u : 0u;
}
