// crackdown2 - Wave 13 native C++/AVX2 replacements (96 strictly verified functions).
//
// Staged standalone drop-in file — compiles cleanly with -std=gnu++23 -march=x86-64-v3
// (add to CRACKDOWN2_SOURCES in crackdown2/CMakeLists.txt, or append body into
// crackdown2/src/hooks_cpu_perf.cpp after removing the duplicate anonymous-namespace helpers).
//
// Progress against total generated guest code (74,987 unique DEFINE_REX_FUNC(sub_...)
// across crackdown2/generated/default/crackdown2_recomp.0..254.cpp):
//   - Existing hooks across all crackdown2/src/*.cpp: 244 (0.325%)
//       - hooks_cpu_perf.cpp (Waves 4-11): 35 (0.047%)
//       - other hook files (d3d, graphics menu, framerate, etc.): 209 (0.279%)
//   - Wave 12 staged (decompile_wave12.cpp): +85 unique functions (+0.113%)
//   - Wave 13 staged here:                   +96 unique functions (+0.128%)
//       - 13 deferred Wave 11 callees (w13_a.txt)
//       - 33 clean top-caller functions (w13_b.txt; 7 varargs thunks skipped)
//       - 50 clean top-caller functions (w13_c.txt; 3 varargs thunks skipped)
//   - Cumulative if Waves 12 + 13 integrated: 425 / 74,987 (0.567%)
//       [216 / 74,987 (0.288%) in CPU-perf]
//   - 5% target by function count = 3,749 functions (3,324 remaining after Wave 13).
//
// Skipped varargs stack-spill thunks (10):
//   sub_8264EDF8 (434), sub_8264ED78 (346), sub_8296EE40 (223), sub_82F1A3E8 (213),
//   sub_82936708 (166), sub_82A62910 (158), sub_82A58120 (147), sub_829F63A8 (124),
//   sub_82DAA840 (121), sub_82A628B8 (118).
// Deferred large functions for Wave 14 (4):
//   sub_82660C18 (580L), sub_82280230 (646L), sub_8276D2A0 (1001L), sub_827989A0 (1248L).
//
// Guarded by CD2_NO_CPU_PERF_HOOKS=1 to fall back to recompiled PPC implementations for A/B testing.

#include "generated/default/crackdown2_init.h"

#include <bit>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>

#include <rex/ppc/hook.h>

namespace {

inline bool Wave13NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE13");
  }();
  return enabled;
}

inline uint16_t LoadBE16(const uint8_t* p) {
  uint16_t raw = 0;
  std::memcpy(&raw, p, 2);
  return _byteswap_ushort(raw);
}

inline void StoreBE16(uint8_t* p, uint16_t v) {
  const uint16_t raw = _byteswap_ushort(v);
  std::memcpy(p, &raw, 2);
}

inline uint32_t LoadBE32(const uint8_t* p) {
  uint32_t raw = 0;
  std::memcpy(&raw, p, 4);
  return _byteswap_ulong(raw);
}

inline void StoreBE32(uint8_t* p, uint32_t v) {
  const uint32_t raw = _byteswap_ulong(v);
  std::memcpy(p, &raw, 4);
}

inline uint64_t LoadBE64(const uint8_t* p) {
  uint64_t raw = 0;
  std::memcpy(&raw, p, 8);
  return _byteswap_uint64(raw);
}

inline void StoreBE64(uint8_t* p, uint64_t v) {
  const uint64_t raw = _byteswap_uint64(v);
  std::memcpy(p, &raw, 8);
}

inline float LoadBEF32(const uint8_t* p) {
  return std::bit_cast<float>(LoadBE32(p));
}

inline void StoreBEF32(uint8_t* p, float v) {
  StoreBE32(p, std::bit_cast<uint32_t>(v));
}

inline int64_t Fctidz(double x) {
  if (std::isnan(x)) return INT64_MIN;
  if (x >= 0x1p63) return LLONG_MAX;
  return _mm_cvttsd_si64(_mm_set_sd(x));
}

inline uint32_t PpcShl32(uint32_t v, uint32_t s) {
  return (s & 0x20u) ? 0u : (v << (s & 0x3Fu));
}

inline uint32_t PpcShr32(uint32_t v, uint32_t s) {
  return (s & 0x20u) ? 0u : (v >> (s & 0x3Fu));
}

inline uint32_t PpcVecGrowCap(const uint8_t* base, uint32_t cur_cap) {
  const float f_cap = static_cast<float>(static_cast<double>(cur_cap));
  const float f_add = LoadBEF32(base + 0x8208E84Cu);
  const float f_mul = LoadBEF32(base + 0x820008C4u);
  const float f_bias = LoadBEF32(base + 0x82114960u);
  const float f_sum = static_cast<float>(static_cast<double>(f_cap) + static_cast<double>(f_add));
  const float f_new = static_cast<float>(
      std::fma(static_cast<double>(f_sum), static_cast<double>(f_mul), static_cast<double>(f_bias)));
  return static_cast<uint32_t>(Fctidz(static_cast<double>(f_new)));
}

inline uint32_t PpcStrlen(const uint8_t* base, uint32_t s_va) {
  uint32_t p = s_va;
  while (base[p] != 0u) ++p;
  return p - s_va;
}

inline __m128i LoadBEVec128(const uint8_t* base, uint32_t ea) {
  const __m128i mask = _mm_setr_epi8(15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0);
  return _mm_shuffle_epi8(_mm_load_si128(reinterpret_cast<const __m128i*>(base + (ea & ~0xFu))), mask);
}

inline void StoreBEVec128(uint8_t* base, uint32_t ea, __m128i v) {
  const __m128i mask = _mm_setr_epi8(15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0);
  _mm_store_si128(reinterpret_cast<__m128i*>(base + (ea & ~0xFu)), _mm_shuffle_epi8(v, mask));
}

inline void CopyBEVec128(uint8_t* base, uint32_t dst_ea, uint32_t src_ea) {
  const __m128i v = _mm_load_si128(reinterpret_cast<const __m128i*>(base + (src_ea & ~0xFu)));
  _mm_store_si128(reinterpret_cast<__m128i*>(base + (dst_ea & ~0xFu)), v);
}

inline int32_t DivTowardZero2(int32_t v) {
  return v / 2;
}

}  // namespace

// ============================================================================
// Part A: 13 Deferred Wave 11 Callees (w13_a.txt)
// ============================================================================

// sub_8264D770 (crackdown2_recomp.238.cpp:10368, 76L, 273 callers)
// CS-locked 64-bit stats accumulator (totals + peak).
REX_HOOK_RAW(sub_8264D770) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8264D770(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t idx1 = ctx.r4.u32;
  const uint32_t idx2 = ctx.r5.u32;
  const uint64_t delta = ctx.r6.u32;
  const uint32_t cs = obj + 2664u;
  const uint32_t saved_r1 = ctx.r1.u32;

  ctx.r1.u32 = saved_r1 - 128u;
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);

  const uint32_t off1 = (idx1 + 7u) << 3;
  const uint32_t off2 = (idx2 + 10u) << 3;
  const uint32_t off_peak = (idx2 + 97u) << 3;
  StoreBE64(base + obj + off1, LoadBE64(base + obj + off1) + delta);
  const uint64_t old_peak = LoadBE64(base + obj + off_peak);
  const uint64_t new_val = LoadBE64(base + obj + off2) + delta;
  StoreBE64(base + obj + off2, new_val);
  if (new_val > old_peak) {
    StoreBE64(base + obj + off_peak, new_val);
  }

  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r1.u32 = saved_r1;
}

// sub_82D647A8 (crackdown2_recomp.32.cpp:29876, 87L, 170 callers)
// CS-locked slab block free with trap-on-zero-stride.
REX_HOOK_RAW(sub_82D647A8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D647A8(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t back = LoadBE32(base + ptr - 4u);
  const uint32_t bucket = LoadBE32(base + ptr - 8u);
  const uint32_t block = ptr - back;
  const uint32_t slot = block - 8u;
  const uint32_t mgr = 0x832E2018u;
  const uint32_t cs = mgr + 84u;
  const uint32_t hdr_init = LoadBE32(base + block - 8u);
  const uint32_t size_delta = LoadBE32(base + hdr_init + 4u) - 8u;
  const uint32_t saved_r1 = ctx.r1.u32;

  ctx.r1.u32 = saved_r1 - 128u;
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);

  const uint32_t hdr = LoadBE32(base + block - 8u);
  const uint32_t slab_base = LoadBE32(base + hdr);
  const uint32_t stride = LoadBE32(base + hdr + 4u);
  const uint32_t mask = LoadBE32(base + hdr + 8u);
  if (stride == 0u) {
    ppc_trap(ctx, base, 0);
  }
  const uint32_t idx = (slot - slab_base) / stride;
  StoreBE32(base + hdr + 8u, mask ^ PpcShl32(1u, idx));

  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);

  StoreBE32(base + mgr + 16u, LoadBE32(base + mgr + 16u) - size_delta);
  const uint32_t bkt_off = (bucket << 2) & 0x7FFCu;
  const uint32_t bkt_va = mgr + 20u + bkt_off;
  StoreBE32(base + bkt_va, LoadBE32(base + bkt_va) - size_delta);
  ctx.r1.u32 = saved_r1;
}

// sub_82403B10 (crackdown2_recomp.207.cpp:4635, 74L, 356 callers)
// Global allocator wrapper via vtable[20] + optional allocation callback.
REX_HOOK_RAW(sub_82403B10) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82403B10(ctx, base);
    return;
  }
  const uint32_t size = ctx.r3.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 112u;
  ctx.r1.u32 = frame_r1;

  StoreBE32(base + frame_r1 + 80u, 0u);
  const uint32_t alloc_obj = LoadBE32(base + 0x832D50A4u);
  ctx.r3.u64 = alloc_obj;
  ctx.r4.u64 = size;
  ctx.r5.u64 = frame_r1 + 80u;
  const uint32_t fn = LoadBE32(base + LoadBE32(base + alloc_obj) + 20u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  const uint32_t ret_r3 = ctx.r3.u32;
  uint32_t out_ptr = LoadBE32(base + frame_r1 + 80u);
  const uint32_t cb = LoadBE32(base + 0x832D50A8u);
  if (cb != 0u) {
    ctx.r3.u64 = out_ptr;
    ctx.r4.u64 = size;
    ctx.r5.u64 = ret_r3;
    ctx.ctr.u64 = cb;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    out_ptr = LoadBE32(base + frame_r1 + 80u);
  }
  ctx.r3.u64 = out_ptr;
  ctx.r1.u32 = saved_r1;
}

// sub_82D1D4A8 (crackdown2_recomp.50.cpp:27348, 112L, 1 caller)
// Audio event listener broadcast across 24-byte-stride vector [obj+16, obj+20).
REX_HOOK_RAW(sub_82D1D4A8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D1D4A8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const float farg = static_cast<float>(ctx.f1.f64);
  const uint32_t begin = LoadBE32(base + obj + 16u);
  const uint32_t end_init = LoadBE32(base + obj + 20u);
  if (end_init == begin) return;

  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 144u;
  ctx.r1.u32 = frame_r1;
  ctx.fpscr.DisableFlushMode();

  const uint32_t old_flags = LoadBE32(base + frame_r1 + 84u) & 0x3FFFFFFFu;
  const uint32_t high_bit = (arg == 0u) ? 0x80000000u : 0u;
  StoreBEF32(base + frame_r1 + 92u, farg);
  StoreBE32(base + frame_r1 + 80u, obj);
  StoreBE32(base + frame_r1 + 84u, high_bit | old_flags);

  uint32_t cur = begin;
  if (cur != end_init) {
    do {
      const uint32_t listener = LoadBE32(base + cur + 8u);
      if (listener != 0u && LoadBE16(base + listener + 24u) != 0u) {
        base[frame_r1 + 100u] = 0u;
        StoreBE32(base + frame_r1 + 88u, cur + 12u);
        ctx.r3.u64 = listener;
        ctx.r4.u64 = 0x82D1D438u;
        ctx.r5.u64 = arg;
        ctx.r6.u64 = frame_r1 + 80u;
        const uint32_t fn = LoadBE32(base + LoadBE32(base + listener) + 76u);
        ctx.ctr.u64 = fn;
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
      cur += 24u;
    } while (cur != LoadBE32(base + obj + 20u));
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82CDAB00 (crackdown2_recomp.5.cpp:24769, 266L, 3 callers)
// 9-case easing curve evaluator (r7 in 0..8) calling sub_82CD9FE0.
REX_HOOK_RAW(sub_82CDAB00) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82CDAB00(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t mode = ctx.r7.u32;
  const double t = ctx.f1.f64;
  const double a = ctx.f2.f64;
  const double b = ctx.f3.f64;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;
  ctx.fpscr.DisableFlushMode();

  auto call_ease = [&](uint32_t sub_obj, double x) -> double {
    ctx.r3.u64 = sub_obj;
    ctx.f1.f64 = x;
    sub_82CD9FE0(ctx, base);
    ctx.fpscr.DisableFlushMode();
    return ctx.f1.f64;
  };

  double frac = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (mode <= 8u) {
    const double one = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    const double half = static_cast<double>(LoadBEF32(base + 0x820008D4u));
    const double two = static_cast<double>(LoadBEF32(base + 0x820008C8u));
    switch (mode) {
      case 0:
        frac = static_cast<double>(static_cast<float>(
            one - call_ease(LoadBE32(base + obj + 16u), static_cast<double>(static_cast<float>(one - t)))));
        break;
      case 1:
        frac = static_cast<double>(static_cast<float>(
            one - call_ease(LoadBE32(base + obj + 12u), static_cast<double>(static_cast<float>(one - t)))));
        break;
      case 2:
        frac = static_cast<double>(static_cast<float>(
            one - call_ease(LoadBE32(base + obj + 8u), static_cast<double>(static_cast<float>(one - t)))));
        break;
      case 3: {
        const uint32_t curve = LoadBE32(base + obj + 12u);
        if (t < half) {
          const double x = static_cast<double>(static_cast<float>(-std::fma(t, two, -one)));
          const double r = static_cast<double>(static_cast<float>(one - call_ease(curve, x)));
          frac = static_cast<double>(static_cast<float>(r * half));
        } else {
          const double d = static_cast<double>(static_cast<float>(t - half));
          const double x = static_cast<double>(static_cast<float>(d * two));
          const double r = call_ease(curve, x);
          frac = static_cast<double>(static_cast<float>(std::fma(r, half, half)));
        }
        break;
      }
      case 4:
        frac = t;
        break;
      case 5: {
        const uint32_t curve = LoadBE32(base + obj + 12u);
        if (t < half) {
          const double x = static_cast<double>(static_cast<float>(t * two));
          frac = static_cast<double>(static_cast<float>(call_ease(curve, x) * half));
        } else {
          const double d = static_cast<double>(static_cast<float>(t - half));
          const double x = static_cast<double>(static_cast<float>(-std::fma(d, two, -one)));
          const double r = static_cast<double>(static_cast<float>(one - call_ease(curve, x)));
          frac = static_cast<double>(static_cast<float>(std::fma(r, half, half)));
        }
        break;
      }
      case 6:
        frac = call_ease(LoadBE32(base + obj + 8u), t);
        break;
      case 7:
        frac = call_ease(LoadBE32(base + obj + 12u), t);
        break;
      case 8:
        frac = call_ease(LoadBE32(base + obj + 16u), t);
        break;
    }
  }
  const double span = static_cast<double>(static_cast<float>(b - a));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(std::fma(span, frac, a)));
  ctx.r1.u32 = saved_r1;
}

// sub_82D053F8 (crackdown2_recomp.205.cpp:26905, 296L, 3 callers)
// Piecewise timeline curve evaluator with easing & post-transform.
REX_HOOK_RAW(sub_82D053F8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D053F8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const double t = ctx.f1.f64;
  const uint32_t keys = LoadBE32(base + obj);
  const uint32_t mgr = 0x832E1320u;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 112u;
  ctx.r1.u32 = frame_r1;
  ctx.fpscr.DisableFlushMode();

  uint32_t res = 0u;
  bool have_res = false;
  if (keys != 0u) {
    const uint32_t count = LoadBE32(base + obj + 4u);
    if (count == 1u) {
      res = LoadBE32(base + keys + 4u);
      have_res = true;
    } else if (count > 1u) {
      uint32_t cur = keys;
      for (uint32_t i = 0u; i < count; ++i, cur += 12u) {
        const double t0 = static_cast<double>(LoadBEF32(base + cur));
        if (!(t > t0)) {
          res = LoadBE32(base + keys + i * 12u + 4u);
          have_res = true;
          break;
        }
        const uint32_t last = count - 1u;
        if (i < last) {
          const double t1 = static_cast<double>(LoadBEF32(base + cur + 12u));
          if (t < t1) {
            const uint32_t k = keys + i * 12u;
            const uint32_t mode = LoadBE32(base + k + 8u);
            if (mode == 4u) {
              const double k0 = static_cast<double>(LoadBEF32(base + k));
              const double k1 = static_cast<double>(LoadBEF32(base + k + 12u));
              const float v0 = static_cast<float>(static_cast<double>(LoadBE32(base + k + 4u)));
              const float v1 = static_cast<float>(static_cast<double>(LoadBE32(base + k + 16u)));
              const float alpha = static_cast<float>(
                  static_cast<double>(static_cast<float>(t - k0)) /
                  static_cast<double>(static_cast<float>(k1 - k0)));
              const float diff = static_cast<float>(static_cast<double>(v1) - static_cast<double>(v0));
              const float out = static_cast<float>(
                  std::fma(static_cast<double>(alpha), static_cast<double>(diff), static_cast<double>(v0)));
              res = static_cast<uint32_t>(Fctidz(static_cast<double>(out)));
            } else if (mode == 9u) {
              res = LoadBE32(base + k + 4u);
            } else {
              const double k0 = static_cast<double>(LoadBEF32(base + k));
              const double k1 = static_cast<double>(LoadBEF32(base + k + 12u));
              const float v0 = static_cast<float>(static_cast<double>(LoadBE32(base + k + 4u)));
              const float v1 = static_cast<float>(static_cast<double>(LoadBE32(base + k + 16u)));
              ctx.f1.f64 = static_cast<double>(static_cast<float>(
                  static_cast<double>(static_cast<float>(t - k0)) /
                  static_cast<double>(static_cast<float>(k1 - k0))));
              ctx.f2.f64 = static_cast<double>(v0);
              ctx.f3.f64 = static_cast<double>(v1);
              ctx.r3.u64 = mgr;
              ctx.r7.u64 = mode;
              sub_82CDAB00(ctx, base);
              ctx.fpscr.DisableFlushMode();
              res = static_cast<uint32_t>(Fctidz(ctx.f1.f64));
            }
            have_res = true;
            break;
          }
        }
        if (i == last) {
          res = LoadBE32(base + keys + i * 12u + 4u);
          have_res = true;
          break;
        }
      }
    }
  }
  if (!have_res) {
    res = LoadBE32(base + frame_r1 + 80u);
  }

  const uint32_t post_mode = LoadBE32(base + obj + 8u);
  if (post_mode == 1u) {
    ctx.r3.u64 = LoadBE32(base + mgr + 20u);
    ctx.f1.f64 = static_cast<double>(static_cast<float>(static_cast<double>(res)));
    sub_82CD9FE0(ctx, base);
    ctx.fpscr.DisableFlushMode();
    res = static_cast<uint32_t>(Fctidz(ctx.f1.f64));
  } else if (post_mode == 2u) {
    ctx.r3.u64 = LoadBE32(base + mgr + 24u);
    ctx.f1.f64 = static_cast<double>(static_cast<float>(static_cast<double>(res)));
    sub_82CDA2D0(ctx, base);
    ctx.fpscr.DisableFlushMode();
    res = static_cast<uint32_t>(Fctidz(ctx.f1.f64));
  }
  ctx.r3.u64 = res;
  ctx.r1.u32 = saved_r1;
}

// sub_8276CEF8 (crackdown2_recomp.198.cpp:12243, 252L, 6 callers)
// Pixel shader constant 128 (2 vecs) + conditional constant 40 (13 vecs) uploader.
REX_HOOK_RAW(sub_8276CEF8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8276CEF8(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 160u;
  ctx.r1.u32 = frame_r1;
  ctx.fpscr.DisableFlushMode();

  const uint8_t flag = base[0x83800FE2u];
  const uint32_t dev = LoadBE32(base + 0x832BCBB8u + 4u);
  const float f0 = LoadBEF32(base + 0x820F7680u);
  const float f12 = (flag != 0u) ? LoadBEF32(base + 0x83097AE8u) : f0;
  const float f13 = (flag != 0u) ? f0 : LoadBEF32(base + 0x8208E84Cu);

  StoreBEF32(base + frame_r1 + 80u, f13);
  StoreBEF32(base + frame_r1 + 84u, f12);
  StoreBEF32(base + frame_r1 + 88u, f0);
  StoreBEF32(base + frame_r1 + 92u, f0);
  CopyBEVec128(base, frame_r1 + 80u, frame_r1 + 80u);
  CopyBEVec128(base, frame_r1 + 96u, 0x83097AF0u);

  ctx.r3.u64 = dev;
  ctx.r4.u64 = 128u;
  ctx.r5.u64 = frame_r1 + 80u;
  ctx.r6.u64 = 2u;
  ctx.r7.u64 = 0x80000000ULL;
  sub_8291D338(ctx, base);

  const uint32_t state_va = 0x83801020u;
  if (base[state_va - 61u] != 0u) {
    const uint32_t cached_va = 0x8377ADE0u;
    uint32_t src_va = 0u;
    uint32_t sync_va = 0u;
    if (base[state_va - 4u] != 0u) {
      base[state_va - 4u] = 0u;
      src_va = cached_va + 32u;
      sync_va = cached_va + 16u;
    } else {
      sub_8266D0B8(ctx, base);
      const uint32_t ret = ctx.r3.u32;
      uint32_t p = 0u;
      if (LoadBE32(base + ret + 8u) != 0u) {
        p = LoadBE32(base + LoadBE32(base + LoadBE32(base + ret + 4u) + 4u) + 8u);
      }
      base[state_va - 61u] = 0u;
      CopyBEVec128(base, frame_r1 + 80u, p + 6272u);
      src_va = p + 2544u;
      sync_va = frame_r1 + 80u;
    }
    ctx.r3.u64 = dev;
    ctx.r4.u64 = 40u;
    ctx.r5.u64 = src_va;
    ctx.r6.u64 = 13u;
    ctx.r7.u64 = 0x003C000000000000ULL;
    sub_8291D338(ctx, base);

    if ((LoadBE32(base + state_va) & 1u) == 0u) {
      StoreBE32(base + dev + 2288u, LoadBE32(base + sync_va));
      StoreBE32(base + dev + 2292u, LoadBE32(base + sync_va + 4u));
      StoreBE32(base + dev + 2296u, LoadBE32(base + sync_va + 8u));
      StoreBE32(base + dev + 2300u, LoadBE32(base + sync_va + 12u));
      StoreBE64(base + dev, LoadBE64(base + dev) | 0x0400000000000000ULL);
    }
    CopyBEVec128(base, cached_va, sync_va);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_8276D090 (crackdown2_recomp.179.cpp:13054, 242L, 3 callers)
// Pixel shader constant 160 (2 vecs) nibble unpack + dev+2288 dirty sync.
REX_HOOK_RAW(sub_8276D090) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8276D090(ctx, base);
    return;
  }
  const uint32_t packed = ctx.r3.u32;
  const uint32_t param = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 160u;
  ctx.r1.u32 = frame_r1;
  ctx.fpscr.DisableFlushMode();

  const float n0 = static_cast<float>(static_cast<double>(packed & 0xFu));
  const float n1 = static_cast<float>(static_cast<double>((packed >> 4) & 0xFu));
  const float n2 = static_cast<float>(static_cast<double>((packed >> 8) & 0xFu));
  const float n3 = static_cast<float>(static_cast<double>((packed >> 12) & 0xFu));
  const float fp = static_cast<float>(static_cast<double>(param));
  const float scale = LoadBEF32(base + 0x820E62C0u);
  const float one = LoadBEF32(base + 0x8208E84Cu);
  const float scaled = static_cast<float>(static_cast<double>(fp) * static_cast<double>(scale));

  StoreBEF32(base + frame_r1 + 96u, n0);
  StoreBEF32(base + frame_r1 + 100u, n1);
  StoreBEF32(base + frame_r1 + 104u, n2);
  StoreBEF32(base + frame_r1 + 108u, n3);
  CopyBEVec128(base, frame_r1 + 112u, frame_r1 + 96u);
  StoreBEF32(base + frame_r1 + 128u, scaled);
  StoreBEF32(base + frame_r1 + 132u, scaled);
  StoreBEF32(base + frame_r1 + 136u, scaled);
  StoreBEF32(base + frame_r1 + 140u, one);

  const uint32_t dev = LoadBE32(base + 0x832BCBB8u + 4u);
  ctx.r3.u64 = dev;
  ctx.r4.u64 = 160u;
  ctx.r5.u64 = frame_r1 + 112u;
  ctx.r6.u64 = 2u;
  ctx.r7.u64 = 0x00800000ULL;
  sub_8291D338(ctx, base);

  const uint32_t cur_state = LoadBE32(base + 0x83801020u);
  const uint32_t new_state = LoadBE32(base + 0x8380100Cu);
  if (((cur_state ^ new_state) & 1u) != 0u) {
    if ((new_state & 1u) != 0u) {
      StoreBE32(base + dev + 2288u, LoadBE32(base + 0x820E9B9Cu));
      StoreBE32(base + dev + 2292u, LoadBE32(base + 0x820EAA48u));
      StoreBEF32(base + dev + 2296u, one);
      StoreBE32(base + dev + 2300u, LoadBE32(base + 0x820F7680u));
    } else {
      const uint32_t src = 0x8377ADE0u;
      StoreBE32(base + dev + 2288u, LoadBE32(base + src));
      StoreBE32(base + dev + 2292u, LoadBE32(base + src + 4u));
      StoreBE32(base + dev + 2296u, LoadBE32(base + src + 8u));
      StoreBE32(base + dev + 2300u, LoadBE32(base + src + 12u));
    }
    StoreBE64(base + dev, LoadBE64(base + dev) | 0x0400000000000000ULL);
    StoreBE32(base + 0x83801020u, new_state);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_8266A560 (crackdown2_recomp.69.cpp:11105, 230L, 4 callers)
// Introsort over 4-byte elements (threshold 32).
REX_HOOK_RAW(sub_8266A560) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8266A560(ctx, base);
    return;
  }
  uint32_t lo = ctx.r3.u32;
  uint32_t hi = ctx.r4.u32;
  int32_t depth = ctx.r5.s32;
  const uint32_t cmp = ctx.r6.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 144u;
  ctx.r1.u32 = frame_r1;

  int32_t diff = static_cast<int32_t>(hi - lo);
  int32_t count = diff >> 2;
  while (count > 32 && depth > 0) {
    ctx.r3.u64 = frame_r1 + 80u;
    ctx.r4.u64 = lo;
    ctx.r5.u64 = hi;
    ctx.r6.u64 = cmp;
    sub_8266A6D8(ctx, base);
    const int32_t h1 = DivTowardZero2(depth);
    depth = h1 + DivTowardZero2(h1);
    const uint32_t mid_lo = LoadBE32(base + frame_r1 + 80u);
    const uint32_t mid_hi = LoadBE32(base + frame_r1 + 84u);
    const int32_t left_sz = static_cast<int32_t>((mid_lo - lo) & ~3u);
    const int32_t right_sz = static_cast<int32_t>((hi - mid_hi) & ~3u);
    ctx.r5.u64 = static_cast<uint32_t>(depth);
    ctx.r6.u64 = cmp;
    if (left_sz < right_sz) {
      ctx.r3.u64 = lo;
      ctx.r4.u64 = mid_lo;
      sub_8266A560(ctx, base);
      lo = mid_hi;
    } else {
      ctx.r3.u64 = mid_hi;
      ctx.r4.u64 = hi;
      sub_8266A560(ctx, base);
      hi = mid_lo;
    }
    diff = static_cast<int32_t>(hi - lo);
    count = diff >> 2;
  }

  if (count > 32) {
    // Heapsort fallback (depth <= 0 && count > 32).
    int32_t i = DivTowardZero2(count);
    while (i > 0) {
      --i;
      const uint32_t val = LoadBE32(base + lo + (static_cast<uint32_t>(i) << 2));
      ctx.r3.u64 = lo;
      ctx.r4.u64 = static_cast<uint32_t>(i);
      ctx.r5.u64 = static_cast<uint32_t>(count);
      ctx.r6.u64 = val;
      ctx.r7.u64 = cmp;
      sub_8266AEF0(ctx, base);
    }
    int32_t rem = diff;
    while (count > 1) {
      const uint32_t last_va = lo + static_cast<uint32_t>(rem - 4);
      const uint32_t top = LoadBE32(base + lo);
      const uint32_t val = LoadBE32(base + last_va);
      StoreBE32(base + last_va, top);
      ctx.r3.u64 = lo;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = static_cast<uint32_t>((rem - 4) >> 2);
      ctx.r6.u64 = val;
      ctx.r7.u64 = cmp;
      sub_8266AEF0(ctx, base);
      rem -= 4;
      count = rem >> 2;
    }
  } else if (count > 1) {
    ctx.r3.u64 = lo;
    ctx.r4.u64 = hi;
    ctx.r5.u64 = cmp;
    sub_8266AD60(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_826639A8 (crackdown2_recomp.222.cpp:10967, 230L, 3 callers)
// Introsort variant over 4-byte elements (threshold 32).
REX_HOOK_RAW(sub_826639A8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_826639A8(ctx, base);
    return;
  }
  uint32_t lo = ctx.r3.u32;
  uint32_t hi = ctx.r4.u32;
  int32_t depth = ctx.r5.s32;
  const uint32_t cmp = ctx.r6.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 144u;
  ctx.r1.u32 = frame_r1;

  int32_t diff = static_cast<int32_t>(hi - lo);
  int32_t count = diff >> 2;
  while (count > 32 && depth > 0) {
    ctx.r3.u64 = frame_r1 + 80u;
    ctx.r4.u64 = lo;
    ctx.r5.u64 = hi;
    ctx.r6.u64 = cmp;
    sub_826644B0(ctx, base);
    const int32_t h1 = DivTowardZero2(depth);
    depth = h1 + DivTowardZero2(h1);
    const uint32_t mid_lo = LoadBE32(base + frame_r1 + 80u);
    const uint32_t mid_hi = LoadBE32(base + frame_r1 + 84u);
    const int32_t left_sz = static_cast<int32_t>((mid_lo - lo) & ~3u);
    const int32_t right_sz = static_cast<int32_t>((hi - mid_hi) & ~3u);
    ctx.r5.u64 = static_cast<uint32_t>(depth);
    ctx.r6.u64 = cmp;
    if (left_sz < right_sz) {
      ctx.r3.u64 = lo;
      ctx.r4.u64 = mid_lo;
      sub_826639A8(ctx, base);
      lo = mid_hi;
    } else {
      ctx.r3.u64 = mid_hi;
      ctx.r4.u64 = hi;
      sub_826639A8(ctx, base);
      hi = mid_lo;
    }
    diff = static_cast<int32_t>(hi - lo);
    count = diff >> 2;
  }

  if (count > 32) {
    int32_t i = DivTowardZero2(count);
    while (i > 0) {
      --i;
      const uint32_t val = LoadBE32(base + lo + (static_cast<uint32_t>(i) << 2));
      ctx.r3.u64 = lo;
      ctx.r4.u64 = static_cast<uint32_t>(i);
      ctx.r5.u64 = static_cast<uint32_t>(count);
      ctx.r6.u64 = val;
      ctx.r7.u64 = cmp;
      sub_82664C40(ctx, base);
    }
    int32_t rem = diff;
    while (count > 1) {
      const uint32_t last_va = lo + static_cast<uint32_t>(rem - 4);
      const uint32_t top = LoadBE32(base + lo);
      const uint32_t val = LoadBE32(base + last_va);
      StoreBE32(base + last_va, top);
      ctx.r3.u64 = lo;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = static_cast<uint32_t>((rem - 4) >> 2);
      ctx.r6.u64 = val;
      ctx.r7.u64 = cmp;
      sub_82664C40(ctx, base);
      rem -= 4;
      count = rem >> 2;
    }
  } else if (count > 1) {
    ctx.r3.u64 = lo;
    ctx.r4.u64 = hi;
    ctx.r5.u64 = cmp;
    sub_82664780(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_825FB2E0 (crackdown2_recomp.129.cpp:9851, 179L, 5 callers)
// vector<48B>::push_back.
REX_HOOK_RAW(sub_825FB2E0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_825FB2E0(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t val_ptr = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;
  ctx.fpscr.DisableFlushMode();

  auto div48 = [](uint32_t bytes) -> uint32_t {
    return static_cast<uint32_t>(static_cast<int32_t>(bytes) / 48);
  };

  uint32_t begin = LoadBE32(base + vec + 4u);
  uint32_t cap = (begin != 0u) ? div48(LoadBE32(base + vec + 12u) - begin) : 0u;
  uint32_t size = div48(LoadBE32(base + vec + 8u) - begin);
  if (size == cap) {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = PpcVecGrowCap(base, cap);
    sub_825FB4D8(ctx, base);
    begin = LoadBE32(base + vec + 4u);
    cap = (begin != 0u) ? div48(LoadBE32(base + vec + 12u) - begin) : 0u;
  }
  const uint32_t end = LoadBE32(base + vec + 8u);
  size = div48(end - begin);
  if (size < cap) {
    if (end != 0u) {
      std::memcpy(base + end, base + val_ptr, 48u);
    }
    StoreBE32(base + vec + 8u, end + 48u);
  } else {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = end;
    ctx.r5.u64 = val_ptr;
    sub_825FB860(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_825259B8 (crackdown2_recomp.197.cpp:7565, 362L, 2 callers)
// Render-target / material-slot state updater.
REX_HOOK_RAW(sub_825259B8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_825259B8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t table = ctx.r4.u32;
  const uint32_t count = LoadBE32(base + obj + 136u);
  if ((count & 0xFFFFu) == 0u) return;

  const uint8_t dirty = base[obj + 140u];
  uint32_t node = LoadBE32(base + obj + 128u);
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 2192u;
  ctx.r1.u32 = frame_r1;

  auto lookup_slot = [&](uint32_t key) -> uint32_t {
    const uint32_t idx = key - base[table + 72u];
    if (idx < base[table + 73u]) {
      return LoadBE32(base + table + ((idx + 70u) << 2));
    }
    return 0u;
  };

  if (dirty == 0u) {
    while (node != 0u) {
      const uint32_t entry = lookup_slot(base[node + 20u]);
      const uint32_t target = LoadBE32(base + entry + 80u);
      if (target != 0u && base[target + 121u] != 0u) {
        ctx.r3.u64 = target;
        sub_822AF6B8(ctx, base);
        const int32_t cur_idx = static_cast<int8_t>(base[0x83800CD3u]);
        const int32_t prev_idx = static_cast<int8_t>(1 - cur_idx);
        ctx.r3.u64 = LoadBE32(base + target + (static_cast<uint32_t>(cur_idx + 22) << 2));
        ctx.r4.u64 = LoadBE32(base + target + (static_cast<uint32_t>(prev_idx + 22) << 2));
        sub_825260D8(ctx, base);
        base[target + 121u] = 0u;
      }
      node = LoadBE32(base + node + 4u);
    }
    ctx.r1.u32 = saved_r1;
    return;
  }

  ctx.fpscr.DisableFlushMode();
  uint32_t i = 0u;
  for (uint32_t slot_i = 0u; slot_i < 30u; ++slot_i) {
    const uint32_t slot_ptr = LoadBE32(base + obj + (slot_i << 2));
    if (slot_ptr == 0u) break;
    const uint32_t cur_count = LoadBE32(base + obj + 136u);
    uint32_t r11 = node + 8u;
    const uint8_t key_byte = base[node + 20u];
    uint32_t n_written = 0u;
    uint32_t any_dirty = 0u;
    if (i < cur_count) {
      for (;;) {
        if (base[r11 + 12u] != key_byte) break;
        const float fval = LoadBEF32(base + r11);
        StoreBEF32(base + frame_r1 + 80u + ((n_written & 0xFFu) << 2), fval);
        n_written = (n_written + 1u) & 0xFFu;
        if (any_dirty != 0u || base[r11 + 13u] != 0u) {
          any_dirty = 1u;
        }
        base[r11 + 13u] = 0u;
        node = LoadBE32(base + node + 4u);
        ++i;
        if (node != 0u) {
          r11 = node + 8u;
        }
        if (i >= LoadBE32(base + obj + 136u)) break;
      }
    }
    const uint32_t entry = lookup_slot(key_byte);
    if (key_byte != 255u && entry != 0u && any_dirty != 0u) {
      const uint32_t target = LoadBE32(base + entry + 80u);
      if (target != 0u) {
        const uint32_t desc = (LoadBE32(base + entry + 64u) + 127u) & ~0xFu;
        if ((LoadBE32(base + desc) & 0x200000u) != 0u) {
          const uint32_t sub = desc + LoadBE32(base + desc + 28u);
          if (sub != 0u) {
            const uint32_t handle = LoadBE32(base + sub + 20u);
            ctx.r3.u64 = target;
            sub_822AF6B8(ctx, base);
            const int32_t cur_idx = static_cast<int8_t>(base[0x83800CD3u]);
            const uint32_t off = static_cast<uint32_t>(cur_idx + 22) << 2;
            ctx.r3.u64 = LoadBE32(base + LoadBE32(base + entry + 80u) + off);
            ctx.r4.u64 = handle;
            sub_825260D8(ctx, base);
            const int32_t cur_idx2 = static_cast<int8_t>(base[0x83800CD3u]);
            const uint32_t off2 = static_cast<uint32_t>(cur_idx2 + 22) << 2;
            ctx.r3.u64 = LoadBE32(base + LoadBE32(base + entry + 80u) + off2);
            ctx.r4.u64 = handle;
            ctx.r5.u64 = slot_ptr;
            ctx.r6.u64 = frame_r1 + 80u;
            ctx.r7.u64 = n_written & 0xFFu;
            sub_82526E58(ctx, base);
            base[LoadBE32(base + entry + 80u) + 121u] = 1u;
          }
        }
      }
    }
  }
  base[obj + 140u] = 0u;
  ctx.r1.u32 = saved_r1;
}

// sub_8266E798 (crackdown2_recomp.29.cpp:9048, 379L, 1 caller)
// 8-slot texture/state dirty-bitmask updater (2x4 unrolled loop).
REX_HOOK_RAW(sub_8266E798) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8266E798(ctx, base);
    return;
  }
  uint32_t src = ctx.r3.u32;
  const uint32_t mask = ctx.r4.u32;
  uint32_t active_cnt = LoadBE32(base + 0x832BD718u);
  uint32_t dirty = LoadBE32(base + 0x832BD7F4u);
  uint32_t bit = 1u;
  uint32_t slot_va = 0x832BD71Cu;

  auto update_slot = [&](bool flush_on_add_and_replace) {
    const uint32_t cur = LoadBE32(base + slot_va);
    if ((bit & mask) != 0u) {
      const uint32_t next = LoadBE32(base + src);
      if (cur != next) {
        if (cur == 0u) {
          ++active_cnt;
          StoreBE32(base + slot_va, next);
          dirty |= bit;
          if (flush_on_add_and_replace) {
            StoreBE32(base + 0x832BD718u, active_cnt);
            StoreBE32(base + 0x832BD7F4u, dirty);
          }
        } else {
          if (next == 0u) {
            --active_cnt;
            StoreBE32(base + 0x832BD718u, active_cnt);
          }
          StoreBE32(base + slot_va, next);
          dirty |= bit;
          if (flush_on_add_and_replace) {
            StoreBE32(base + 0x832BD7F4u, dirty);
          }
        }
      } else if (cur != 0u) {
        dirty |= bit;
        StoreBE32(base + 0x832BD7F4u, dirty);
      }
      src += 4u;
    } else if (cur != 0u) {
      dirty |= bit;
      StoreBE32(base + 0x832BD7F4u, dirty);
    }
    bit = std::rotl(bit, 1);
    slot_va += 4u;
  };

  for (int g = 0; g < 2; ++g) {
    update_slot(false);
    update_slot(true);
    update_slot(true);
    update_slot(true);
  }
  StoreBE32(base + 0x832BD7F4u, dirty);
  StoreBE32(base + 0x832BD718u, active_cnt);
  if (base[0x832BD7F4u + 3u] != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 96u;
    sub_82B8A968(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  ctx.r3.u64 = src;
}

// ============================================================================
// Part B: 33 Clean Top-Caller Functions (w13_b.txt; 7 varargs skipped)
// ============================================================================

// sub_82F17DC8 (crackdown2_recomp.230.cpp:32418, 34L, 3400 callers)
// Returns (sub_82F17CC0() == 0) ? 0xFFFFFFFF : 0.
REX_HOOK_RAW(sub_82F17DC8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82F17DC8(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  sub_82F17CC0(ctx, base);
  const uint32_t ca = (ctx.r3.u32 > 0u) ? 1u : 0u;
  const uint64_t r11 = static_cast<uint64_t>(ctx.r3.s64 - 1);
  ctx.r3.u64 = ~r11 + r11 + ca;
  ctx.xer.ca = ca;
  ctx.r1.u32 = saved_r1;
}

// sub_82904988 (crackdown2_recomp.248.cpp:17259, 169L, 868 callers)
// vector<uint32_t>::push_back (unconditional element copy).
REX_HOOK_RAW(sub_82904988) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82904988(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t val_ptr = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  ctx.fpscr.DisableFlushMode();

  uint32_t begin = LoadBE32(base + vec + 4u);
  uint32_t cap = (begin != 0u) ? static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + vec + 12u) - begin) >> 2) : 0u;
  uint32_t size = static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + vec + 8u) - begin) >> 2);
  if (size == cap) {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = PpcVecGrowCap(base, cap);
    sub_826104B8(ctx, base);
    begin = LoadBE32(base + vec + 4u);
    cap = (begin != 0u) ? static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + vec + 12u) - begin) >> 2) : 0u;
  }
  const uint32_t end = LoadBE32(base + vec + 8u);
  size = static_cast<uint32_t>(static_cast<int32_t>(end - begin) >> 2);
  if (size < cap) {
    StoreBE32(base + end, LoadBE32(base + val_ptr));
    StoreBE32(base + vec + 8u, end + 4u);
  } else {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = end;
    ctx.r5.u64 = val_ptr;
    sub_828F3498(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_825D0D50 (crackdown2_recomp.23.cpp:9165, 99L, 777 callers)
// Unlink matching node from global list *(0x83800AF4), free, zero *r3.
REX_HOOK_RAW(sub_825D0D50) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_825D0D50(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x83800AF4u);
  if (mgr != 0u) {
    const uint32_t head = LoadBE32(base + mgr + 80u);
    uint32_t cur = LoadBE32(base + head);
    while (cur != head) {
      if (LoadBE32(base + cur + 8u) == key) {
        if (cur != LoadBE32(base + mgr + 80u)) {
          const uint32_t prev = LoadBE32(base + cur + 4u);
          const uint32_t next = LoadBE32(base + cur);
          StoreBE32(base + prev, next);
          StoreBE32(base + next + 4u, prev);
          const uint32_t saved_r1 = ctx.r1.u32;
          ctx.r1.u32 = saved_r1 - 112u;
          ctx.r3.u64 = cur;
          sub_8264DCF8(ctx, base);
          ctx.r1.u32 = saved_r1;
          const uint32_t cnt_va = mgr + 76u + 8u;
          StoreBE32(base + cnt_va, LoadBE32(base + cnt_va) - 1u);
        }
        break;
      }
      cur = LoadBE32(base + cur);
    }
  }
  StoreBE32(base + key, 0u);
}

// sub_82438348 (crackdown2_recomp.72.cpp:5414, 61L, 606 callers)
// Initialize SSO wide-string from C wide string.
REX_HOOK_RAW(sub_82438348) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82438348(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  StoreBE32(base + dst + 20u, 0u);
  StoreBE32(base + dst + 24u, 7u);
  StoreBE16(base + dst + 4u, 0u);
  ctx.r3.u64 = src;
  sub_82F18020(ctx, base);
  ctx.r5.u64 = ctx.r3.u64;
  ctx.r3.u64 = dst;
  ctx.r4.u64 = src;
  sub_82438220(ctx, base);
  ctx.r3.u64 = dst;
  ctx.r1.u32 = saved_r1;
}

// sub_82A82A68 (crackdown2_recomp.211.cpp:21599, 59L, 594 callers)
// Prepend node (cloning via sub_82A7B8F0 if already attached).
REX_HOOK_RAW(sub_82A82A68) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A82A68(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  if (LoadBE32(base + node + 16u) != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 96u;
    const uint32_t page_hdr = LoadBE32(base + (node & 0xFFFFF000u));
    ctx.r3.u64 = LoadBE32(base + page_hdr + 148u);
    ctx.r5.u64 = LoadBE32(base + node + 12u);
    sub_82A7B8F0(ctx, base);
    node = ctx.r3.u32;
    ctx.r1.u32 = saved_r1;
  }
  StoreBE32(base + node + 16u, list);
  StoreBE32(base + node + 4u, LoadBE32(base + list));
  StoreBE32(base + list, node);
  ctx.r3.u64 = node;
}

// sub_82D983F8 (crackdown2_recomp.236.cpp:27861, 65L, 592 callers)
// Optionally CS-guarded call to sub_82DB1820(obj->inner, arg).
REX_HOOK_RAW(sub_82D983F8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D983F8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  if (base[obj + 100u] != 0u) {
    const uint32_t cs = obj + 72u;
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = LoadBE32(base + obj + 104u);
    ctx.r4.u64 = arg;
    sub_82DB1820(ctx, base);
    const uint64_t ret = ctx.r3.u64;
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.r3.u64 = ret;
  } else {
    ctx.r3.u64 = LoadBE32(base + obj + 104u);
    ctx.r4.u64 = arg;
    sub_82DB1820(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82938EE8 (crackdown2_recomp.122.cpp:18492, 64L, 380 callers)
// Push type-4 tagged entry onto VM stack.
REX_HOOK_RAW(sub_82938EE8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82938EE8(ctx, base);
    return;
  }
  const uint32_t vm = ctx.r3.u32;
  const uint32_t a1 = ctx.r4.u32;
  const uint32_t a2 = ctx.r5.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;

  const uint32_t state = LoadBE32(base + vm + 16u);
  if (LoadBE32(base + state + 36u) >= LoadBE32(base + state + 32u)) {
    sub_82947A98(ctx, base);
  }
  const uint32_t top = LoadBE32(base + vm + 8u);
  StoreBE32(base + top, 4u);
  ctx.r3.u64 = vm;
  ctx.r4.u64 = a1;
  ctx.r5.u64 = a2;
  sub_8294AB28(ctx, base);
  StoreBE32(base + top + 4u, ctx.r3.u32);
  StoreBE32(base + vm + 8u, LoadBE32(base + vm + 8u) + 8u);
  ctx.r1.u32 = saved_r1;
}

// sub_829B1B28 (crackdown2_recomp.159.cpp:18161, 41L, 341 callers)
// Free 16-byte block via global pool allocator.
REX_HOOK_RAW(sub_829B1B28) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_829B1B28(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  sub_829B5978(ctx, base);
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
  ctx.r4.u64 = ptr;
  ctx.r5.u64 = 16u;
  sub_829B19E0(ctx, base);
  ctx.r1.u32 = saved_r1;
}

// sub_829394E8 (crackdown2_recomp.107.cpp:17858, 69L, 312 callers)
// Assign VM table/slot from top two stack entries and pop 16 bytes.
REX_HOOK_RAW(sub_829394E8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_829394E8(ctx, base);
    return;
  }
  const uint32_t vm = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;

  uint32_t target = 0u;
  if (idx > 0) {
    target = LoadBE32(base + vm + 12u) + (static_cast<uint32_t>(idx) << 3) - 8u;
  } else {
    sub_82937FE0(ctx, base);
    target = ctx.r3.u32;
  }
  const uint32_t top = LoadBE32(base + vm + 8u);
  ctx.r3.u64 = vm;
  ctx.r4.u64 = target;
  ctx.r5.u64 = top - 16u;
  ctx.r6.u64 = top - 8u;
  sub_82948180(ctx, base);
  StoreBE32(base + vm + 8u, LoadBE32(base + vm + 8u) - 16u);
  ctx.r1.u32 = saved_r1;
}

// sub_82A7B8F0 (crackdown2_recomp.71.cpp:20786, 74L, 291 callers)
// Allocate 20-byte node (pool 26), copy 20 bytes from r4, link onto r5+4.
REX_HOOK_RAW(sub_82A7B8F0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A7B8F0(ctx, base);
    return;
  }
  const uint32_t src = ctx.r4.u32;
  const uint32_t owner = ctx.r5.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  ctx.r4.u64 = 20u;
  ctx.r5.u64 = 26u;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  std::memcpy(base + node, base + src, 20u);
  StoreBE32(base + node + 12u, owner);
  StoreBE32(base + node + 16u, 0u);
  StoreBE32(base + node + 8u, LoadBE32(base + owner + 4u));
  StoreBE32(base + owner + 4u, node);
  ctx.r3.u64 = node;
  ctx.r1.u32 = saved_r1;
}

// sub_8264A958 (crackdown2_recomp.193.cpp:10463, 113L, 274 callers)
// Recursive bitset OR propagation down child vector [node+32, node+36).
REX_HOOK_RAW(sub_8264A958) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8264A958(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t parent = ctx.r4.u32;
  const uint32_t bit_idx = LoadBE32(base + parent + 88u);
  const uint32_t byte_off = static_cast<uint32_t>(static_cast<int32_t>(bit_idx) >> 3);
  const uint32_t bit_mask = PpcShl32(1u, bit_idx & 7u);
  base[node + byte_off + 45u] |= static_cast<uint8_t>(bit_mask);

  const int32_t start_byte = static_cast<int32_t>(LoadBE32(base + 0x831F66D0u));
  if (start_byte < 40) {
    for (uint32_t i = static_cast<uint32_t>(start_byte); i < 40u; ++i) {
      base[node + 45u + i] |= base[parent + 45u + i];
    }
  }

  uint32_t it = LoadBE32(base + node + 32u);
  if (it != LoadBE32(base + node + 36u)) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    do {
      ctx.r3.u64 = LoadBE32(base + it);
      ctx.r4.u64 = node;
      sub_8264A958(ctx, base);
      it += 4u;
    } while (it != LoadBE32(base + node + 36u));
    ctx.r1.u32 = saved_r1;
  }
}

// sub_82A6ED98 (crackdown2_recomp.245.cpp:18952, 164L, 265 callers)
// Switch-based offset calculator: (r5 + 11) * 4 + tag-specific offset.
REX_HOOK_RAW(sub_82A6ED98) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A6ED98(ctx, base);
    return;
  }
  uint32_t off = (ctx.r5.u32 + 11u) << 2;
  const uint32_t tag = ctx.r4.u32 - 84u;
  if (tag <= 41u) {
    switch (tag) {
      case 0: off += 32u; break;
      case 1: case 12: off += 20u; break;
      case 2: case 3: case 5: case 6: case 33: off += 16u; break;
      case 10: case 35: off += 12u; break;
      case 13: case 15: case 16: off += 24u; break;
      case 19: case 32: case 36: off += 4u; break;
      case 20: case 28: case 40: off += 8u; break;
      case 41: off += ctx.r6.u32 << 2; break;
      default: break;
    }
  }
  ctx.r3.u64 = off;
}

// sub_82A828A0 (crackdown2_recomp.135.cpp:20891, 114L, 260 callers)
// Allocate 20-byte node, initialize flags, link onto owner+4, inherit flags.
REX_HOOK_RAW(sub_82A828A0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A828A0(ctx, base);
    return;
  }
  const uint32_t owner = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;

  ctx.r4.u64 = 20u;
  ctx.r5.u64 = 26u;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;

  StoreBE32(base + node + 12u, owner);
  uint32_t flags = LoadBE32(base + node);
  flags = (flags & ~0x0E001FE0u) | 0x02001C80u;
  StoreBE32(base + node, flags);

  uint32_t cur = LoadBE32(base + owner + 4u);
  StoreBE32(base + node + 8u, cur);
  StoreBE32(base + owner + 4u, node);

  const uint32_t owner_f = LoadBE32(base + owner + 8u);
  flags = (flags & ~0x0E000000u) | ((owner_f << 11) & 0x0E000000u);
  StoreBE32(base + node, flags);

  while (cur != 0u) {
    const uint32_t cf = LoadBE32(base + cur);
    if ((cf & 0x0E000000u) != 0u) {
      if ((cf & 0x40000000u) != 0u) {
        const uint32_t nf = LoadBE32(base + node);
        const uint32_t merged = (nf & 0xFE001FFFu) | (cf & 0x01FFE000u) | 0x40000000u;
        StoreBE32(base + node, merged);
      }
      break;
    }
    cur = LoadBE32(base + cur + 8u);
  }
  if ((LoadBE32(base + owner + 8u) & 1u) != 0u) {
    StoreBE32(base + node, (LoadBE32(base + node) & ~0x1Fu) | 1u);
  }
  ctx.r3.u64 = node;
  ctx.r1.u32 = saved_r1;
}

// sub_82B2AFF0 (crackdown2_recomp.6.cpp:21105, 113L, 252 callers)
// 4-byte-aligned bump arena allocator with slow-path grow.
REX_HOOK_RAW(sub_82B2AFF0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B2AFF0(ctx, base);
    return;
  }
  const uint32_t arena = ctx.r3.u32;
  const uint32_t aligned = (ctx.r4.u32 + 3u) & ~3u;
  if (LoadBE32(base + arena + 8u) + aligned > LoadBE32(base + arena + 16u)) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = arena;
    ctx.r4.u64 = aligned;
    sub_82B56B58(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  const uint32_t cur = LoadBE32(base + arena + 8u);
  StoreBE32(base + arena + 20u, cur);
  if (base[arena + 40u] != 0u) {
    const uint32_t high = LoadBE32(base + arena + 12u);
    if (cur < high) {
      StoreBE32(base + arena + 28u, LoadBE32(base + arena + 28u) + 1u);
      const uint32_t add = (cur + aligned < high) ? aligned : (high - cur);
      StoreBE32(base + arena + 36u, LoadBE32(base + arena + 36u) + add);
    }
  }
  const uint32_t old_high = LoadBE32(base + arena + 12u);
  const uint32_t next = cur + aligned;
  StoreBE32(base + arena + 8u, next);
  StoreBE32(base + arena + 12u, (old_high < next) ? next : old_high);
  ctx.r3.u64 = LoadBE32(base + arena + 20u);
}

// sub_82B71FE0 (crackdown2_recomp.26.cpp:22115, 73L, 251 callers)
// Register slot entry (assert if idx >= 6).
REX_HOOK_RAW(sub_82B71FE0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B71FE0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t item = ctx.r5.u32;
  if (idx >= 6) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x820658ECu;
    ctx.r6.u64 = 0x82065800u;
    ctx.r7.u64 = 251u;
    sub_82A625A0(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  StoreBE32(base + obj + ((static_cast<uint32_t>(idx) + 20u) << 2), LoadBE32(base + item + 32u));
  StoreBE32(base + obj + ((static_cast<uint32_t>(idx) + 14u) << 2), LoadBE32(base + item + 12u));
  StoreBE32(base + obj + ((static_cast<uint32_t>(idx) + 7u) << 2), item);
}

// sub_82B8A7B0 (crackdown2_recomp.245.cpp:21386, 26L, 241 callers)
// Cached SetVertexShader wrapper.
REX_HOOK_RAW(sub_82B8A7B0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B8A7B0(ctx, base);
    return;
  }
  const uint32_t shader = ctx.r3.u32;
  if (LoadBE32(base + 0x832BD7FCu) == shader) return;
  StoreBE32(base + 0x832BD7FCu, shader);
  ctx.r3.u64 = LoadBE32(base + 0x832BCBB8u + 4u);
  ctx.r4.u64 = shader;
  REX_MUSTTAIL return sub_8291DB40(ctx, base);
}

// sub_82B8A780 (crackdown2_recomp.38.cpp:22757, 26L, 241 callers)
// Cached SetPixelShader wrapper.
REX_HOOK_RAW(sub_82B8A780) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B8A780(ctx, base);
    return;
  }
  const uint32_t shader = ctx.r3.u32;
  if (LoadBE32(base + 0x832BE938u) == shader) return;
  StoreBE32(base + 0x832BE938u, shader);
  ctx.r3.u64 = LoadBE32(base + 0x832BCBB8u + 4u);
  ctx.r4.u64 = shader;
  REX_MUSTTAIL return sub_8291D740(ctx, base);
}

// sub_82528920 (crackdown2_recomp.241.cpp:6692, 100L, 225 callers)
// Query active controller/player object via vtable[56], else -1.
REX_HOOK_RAW(sub_82528920) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82528920(ctx, base);
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x83801614u);
  if (mgr == 0u) {
    ctx.r3.s64 = -1;
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = mgr;
  sub_822CA300(ctx, base);
  const uint32_t inner = (ctx.r3.u32 != 0u) ? LoadBE32(base + ctx.r3.u32 + 588u) : 0u;
  uint32_t target = 0u;
  if (inner != 0u) {
    target = LoadBE32(base + inner + 8u);
  } else {
    const uint32_t vec_va = 0x8392BC20u;
    const uint32_t begin = LoadBE32(base + vec_va + 4u);
    const uint32_t end = LoadBE32(base + vec_va + 8u);
    if (static_cast<int32_t>(end - begin) / 52 > 0) {
      ctx.r3.u64 = LoadBE32(base + begin + 4u);
      sub_823B3EC8(ctx, base);
      target = ctx.r3.u32;
    }
  }
  if (target != 0u) {
    ctx.r3.u64 = target;
    const uint32_t fn = LoadBE32(base + LoadBE32(base + target) + 56u);
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  } else {
    ctx.r3.s64 = -1;
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82D98958 (crackdown2_recomp.133.cpp:27630, 79L, 217 callers)
// Handle-table lookup + optionally CS-guarded sub_82DB1820 call.
REX_HOOK_RAW(sub_82D98958) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D98958(ctx, base);
    return;
  }
  const uint32_t handle = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t hi_off = std::rotl(handle, 15) & 0x7FF8u;
  const uint32_t lo_off = std::rotl(handle, 22) & 0x3FCu;
  const uint32_t bucket = LoadBE32(base + LoadBE32(base + 0x832F4E9Cu) + hi_off + 4u);
  const uint32_t entry = LoadBE32(base + bucket + lo_off);
  const uint32_t obj = LoadBE32(base + entry + 20u);
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  if (base[obj + 100u] != 0u) {
    const uint32_t cs = obj + 72u;
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = LoadBE32(base + obj + 104u);
    ctx.r4.u64 = arg;
    sub_82DB1820(ctx, base);
    const uint64_t ret = ctx.r3.u64;
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.r3.u64 = ret;
  } else {
    ctx.r3.u64 = LoadBE32(base + obj + 104u);
    ctx.r4.u64 = arg;
    sub_82DB1820(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_827B0030 (crackdown2_recomp.62.cpp:14188, 47L, 210 callers)
// Set vtable, pop matching head node from 0x838011CC, tail-call sub_82B937C0.
REX_HOOK_RAW(sub_827B0030) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_827B0030(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + obj, 0x8214E548u);
  uint32_t cur = LoadBE32(base + 0x838011CCu);
  while (cur != 0u) {
    if (cur == obj) {
      StoreBE32(base + 0x838011CCu, LoadBE32(base + obj + 96u));
      break;
    }
    cur = LoadBE32(base + cur + 96u);
  }
  ctx.r3.u64 = LoadBE32(base + obj + 44u);
  REX_MUSTTAIL return sub_82B937C0(ctx, base);
}

// sub_82767390 (crackdown2_recomp.153.cpp:12714, 92L, 202 callers)
// Bounds-checked memory stream read via sub_82F1E480 (memcpy).
REX_HOOK_RAW(sub_82767390) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82767390(ctx, base);
    return;
  }
  const uint32_t stream = ctx.r3.u32;
  const uint32_t dst = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  if (base[stream + 8u] == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t pos = LoadBE32(base + stream + 28u);
  const uint32_t next = pos + len;
  if (next > LoadBE32(base + stream + 24u) || next > LoadBE32(base + stream + 12u)) {
    base[stream + 8u] = 0u;
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  ctx.r3.u64 = dst;
  ctx.r4.u64 = LoadBE32(base + stream + 16u) + pos;
  ctx.r5.u64 = len;
  sub_82F1E480(ctx, base);
  StoreBE32(base + stream + 28u, LoadBE32(base + stream + 28u) + len);
  ctx.r3.u64 = 1u;
  ctx.r1.u32 = saved_r1;
}

// sub_824E03D0 (crackdown2_recomp.176.cpp:7125, 48L, 202 callers)
// RB-map byte[7] setter via sub_824E1318.
REX_HOOK_RAW(sub_824E03D0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_824E03D0(ctx, base);
    return;
  }
  const uint32_t base_obj = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t key = ctx.r5.u32;
  const uint8_t val = ctx.r6.u8;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 112u;
  ctx.r1.u32 = frame_r1;
  StoreBE32(base + frame_r1 + 80u, key);
  ctx.r3.u64 = base_obj + (idx + 3u) * 12u;
  ctx.r4.u64 = frame_r1 + 80u;
  sub_824E1318(ctx, base);
  base[ctx.r3.u32 + 7u] = val;
  ctx.r1.u32 = saved_r1;
}

// sub_82D9F170 (crackdown2_recomp.137.cpp:30009, 67L, 191 callers)
// Intern C-string into table r4, bump refcount, store handle to *r3.
REX_HOOK_RAW(sub_82D9F170) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D9F170(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t tbl = ctx.r4.u32;
  const uint32_t str = ctx.r5.u32;
  const uint32_t len = PpcStrlen(base, str);
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = tbl;
  ctx.r4.u64 = str;
  ctx.r5.u64 = len;
  ctx.r6.u64 = 0u;
  sub_82225B88(ctx, base);
  const uint32_t interned = ctx.r3.u32;
  StoreBE32(base + out, interned);
  StoreBE32(base + interned + 8u, LoadBE32(base + interned + 8u) + 1u);
  ctx.r3.u64 = out;
  ctx.r1.u32 = saved_r1;
}

// sub_823CD588 (crackdown2_recomp.83.cpp:4366, 63L, 190 callers)
// Initialize SSO narrow string from C string.
REX_HOOK_RAW(sub_823CD588) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_823CD588(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + dst + 20u, 0u);
  StoreBE32(base + dst + 24u, 15u);
  base[dst + 4u] = 0u;
  const uint32_t len = PpcStrlen(base, src);
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = dst;
  ctx.r4.u64 = src;
  ctx.r5.u64 = len;
  sub_823CD470(ctx, base);
  ctx.r3.u64 = dst;
  ctx.r1.u32 = saved_r1;
}

// sub_82938CE0 (crackdown2_recomp.65.cpp:17082, 91L, 188 callers)
// Extract pointer from VM slot (type 2 -> val, type 7 -> val + 16, else 0).
REX_HOOK_RAW(sub_82938CE0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82938CE0(ctx, base);
    return;
  }
  const uint32_t vm = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    slot = LoadBE32(base + vm + 12u) + (static_cast<uint32_t>(idx) << 3) - 8u;
    if (slot >= LoadBE32(base + vm + 8u)) {
      ctx.r3.u64 = 0u;
      return;
    }
  } else {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 96u;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
    ctx.r1.u32 = saved_r1;
  }
  if (slot == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const int32_t type = static_cast<int32_t>(LoadBE32(base + slot));
  if (type == 2) {
    ctx.r3.u64 = LoadBE32(base + slot + 4u);
  } else if (type == 7) {
    ctx.r3.u64 = LoadBE32(base + slot + 4u) + 16u;
  } else {
    ctx.r3.u64 = 0u;
  }
}

// sub_82389508 (crackdown2_recomp.36.cpp:3292, 109L, 186 callers)
// Insert item into intrusive doubly-linked list if capacity allows, else destroy/notify.
REX_HOOK_RAW(sub_82389508) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82389508(ctx, base);
    return;
  }
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  ctx.r3.u64 = item;
  const uint32_t get_cap_fn = LoadBE32(base + LoadBE32(base + item) + 32u);
  ctx.ctr.u64 = get_cap_fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  if (LoadBE32(base + mgr + 80u) <= ctx.r3.u32) {
    const uint32_t head = ((mgr + 12u) == 0u) ? 0u : (mgr + 40u);
    const uint32_t node = item + 28u;
    StoreBE32(base + item + 36u, head);
    const uint32_t prev = LoadBE32(base + head + 4u);
    StoreBE32(base + item + 32u, prev);
    StoreBE32(base + head + 4u, node);
    StoreBE32(base + LoadBE32(base + item + 32u) + 8u, node);
    StoreBE32(base + mgr + 80u, LoadBE32(base + mgr + 80u) + 1u);
  } else {
    ctx.r3.u64 = item;
    ctx.r4.u64 = 0u;
    const uint32_t dtor_fn = LoadBE32(base + LoadBE32(base + item));
    ctx.ctr.u64 = dtor_fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r3.u64 = 0x83818564u;
    ctx.r4.u64 = item;
    sub_823E5930(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82954E58 (crackdown2_recomp.222.cpp:18631, 49L, 184 callers)
// Invoke *(0x83065718)->fn[4]; on < 0 call sub_829589D8 and return 0, else 1.
REX_HOOK_RAW(sub_82954E58) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82954E58(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  const uint32_t fn = LoadBE32(base + LoadBE32(base + 0x83065718u) + 4u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (ctx.r3.s32 < 0) {
    sub_829589D8(ctx, base);
    ctx.r3.u64 = 0u;
  } else {
    ctx.r3.u64 = 1u;
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82834CC0 (crackdown2_recomp.90.cpp:13801, 87L, 183 callers)
// Locked check whether global 40-byte-stride vector at 0x8392C6F0 is empty.
REX_HOOK_RAW(sub_82834CC0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82834CC0(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  const uint32_t obj = 0x8392C6F0u;
  const uint32_t lock = obj + 172u;
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) + 1u);

  ctx.r3.u64 = lock;
  const uint32_t lock_fn = LoadBE32(base + LoadBE32(base + lock));
  ctx.ctr.u64 = lock_fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  const uint32_t count = static_cast<uint32_t>(
      static_cast<int32_t>(LoadBE32(base + obj + 160u) - LoadBE32(base + obj + 156u)) / 40);
  const uint32_t is_empty = (count == 0u) ? 1u : 0u;

  ctx.r3.u64 = lock;
  const uint32_t unlock_fn = LoadBE32(base + LoadBE32(base + lock) + 12u);
  ctx.ctr.u64 = unlock_fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
  ctx.r3.u64 = is_empty;
  ctx.r1.u32 = saved_r1;
}

// sub_829C2818 (crackdown2_recomp.142.cpp:19347, 59L, 178 callers)
// Repeat sub_829C2748(obj, 0x8216E5CC) up to obj->count times until negative.
REX_HOOK_RAW(sub_829C2818) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_829C2818(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (static_cast<int32_t>(LoadBE32(base + obj + 1544u)) <= 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;
  uint32_t i = 0u;
  for (;;) {
    ctx.r3.u64 = obj;
    ctx.r4.u64 = 0x8216E5CCu;
    sub_829C2748(ctx, base);
    if (ctx.r3.s32 < 0) {
      ctx.r1.u32 = saved_r1;
      return;
    }
    ++i;
    if (i >= LoadBE32(base + obj + 1544u)) {
      ctx.r3.u64 = 0u;
      ctx.r1.u32 = saved_r1;
      return;
    }
  }
}

// sub_82AFC528 (crackdown2_recomp.242.cpp:19747, 77L, 174 callers)
// Allocate and link dynamic chunk (min cap 10) into tagged singly-linked list.
REX_HOOK_RAW(sub_82AFC528) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82AFC528(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t cap = (ctx.r4.u32 > 10u) ? ctx.r4.u32 : 10u;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  ctx.r3.u64 = list;
  ctx.r4.u64 = (cap + 4u) << 2;
  sub_82A6F8F0(ctx, base);
  const uint32_t raw = ctx.r3.u32;
  StoreBE32(base + raw + 12u, cap);
  StoreBE32(base + raw + 8u, 0u);
  const uint32_t node = raw & ~1u;
  const uint32_t old_head = LoadBE32(base + list);
  StoreBE32(base + node, old_head);
  StoreBE32(base + (old_head & ~1u), node);
  StoreBE32(base + node + 4u, list | 1u);
  StoreBE32(base + list, node + 4u);
  ctx.r1.u32 = saved_r1;
}

// sub_82B71B80 (crackdown2_recomp.87.cpp:22744, 28L, 146 callers)
// Indirect jump-table dispatch by entry[r3 * 52 + 48].
REX_HOOK_RAW(sub_82B71B80) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B71B80(ctx, base);
    return;
  }
  const uint32_t idx = LoadBE32(base + 0x83077C20u + (ctx.r3.u32 * 52u));
  const uint32_t target = LoadBE32(base + 0x82065740u + (idx << 3));
  ctx.ctr.u64 = target;
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_821E9848 (crackdown2_recomp.210.cpp:3, 109L, 146 callers)
// Resolve entity/player owner pointer from byte[577] slot or global fallback.
REX_HOOK_RAW(sub_821E9848) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_821E9848(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;

  bool use_global = (base[0x8392A830u + 4400u] != 0u);
  if (!use_global) {
    sub_823AF860(ctx, base);
    use_global = (ctx.r3.u8 == 0u);
  }
  if (!use_global) {
    const uint8_t slot = base[obj + 577u];
    sub_82812AF8(ctx, base);
    if (slot == ctx.r3.u8) {
      use_global = true;
    } else if (slot < 255u) {
      ctx.r3.u64 = LoadBE32(base + 0x83800A80u + (static_cast<uint32_t>(slot) << 2));
      ctx.r1.u32 = saved_r1;
      return;
    } else {
      ctx.r3.u64 = 0u;
      ctx.r1.u32 = saved_r1;
      return;
    }
  }
  const uint32_t g = LoadBE32(base + 0x83800F88u);
  if (g != 0u) {
    const uint32_t p = LoadBE32(base + g + 136u);
    if (p != 0u) {
      ctx.r3.u64 = p - 28u;
      ctx.r1.u32 = saved_r1;
      return;
    }
  }
  ctx.r3.u64 = 0u;
  ctx.r1.u32 = saved_r1;
}

// sub_82F016C0 (crackdown2_recomp.179.cpp:31616, 162L, 145 callers)
// Refcount-decrement, unlink node, push onto deferred-free ring buffer.
REX_HOOK_RAW(sub_82F016C0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82F016C0(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t owner = ctx.r4.u32;
  const uint32_t head = LoadBE32(base + owner);
  if (head == LoadBE32(base + 0x833E3E74u) || LoadBE16(base + owner + 4u) == 0u || head == 0u) {
    return;
  }
  uint32_t node = head;
  uint32_t next = 0u;
  for (;;) {
    next = LoadBE32(base + node);
    if (LoadBE32(base + node + 8u) == key) break;
    node = next;
    if (node == 0u) return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = owner;
  sub_82F01530(ctx, base);
  ctx.r1.u32 = saved_r1;

  const uint32_t rc = LoadBE32(base + node + 12u) - 1u;
  StoreBE32(base + node + 12u, rc);
  if (rc != 0u) return;

  if (LoadBE32(base + head + 96u) != 0u) {
    StoreBE32(base + node + 8u, 0u);
    StoreBE32(base + head + 92u, 1u);
    return;
  }
  const uint32_t prev = LoadBE32(base + node + 4u);
  if (prev != 0u) StoreBE32(base + prev, next);
  if (next != 0u) StoreBE32(base + next + 4u, prev);

  const uint32_t ring = LoadBE32(base + 0x833E3E70u);
  const uint32_t wr = LoadBE32(base + ring + 16u);
  const uint32_t buf = LoadBE32(base + ring + 20u);
  StoreBE32(base + buf + (wr << 2), node);
  const uint32_t cnt = LoadBE32(base + ring + 8u);
  const uint32_t cap = LoadBE32(base + ring + 4u);
  const uint32_t next_wr = LoadBE32(base + ring + 16u) + 1u;
  StoreBE32(base + ring + 16u, next_wr);
  StoreBE32(base + ring + 8u, cnt - 1u);
  if (next_wr >= cap) {
    StoreBE32(base + ring + 16u, 0u);
  }
}

// ============================================================================
// Part C: 50 Clean Top-Caller Functions (w13_c.txt; 3 varargs skipped)
// ============================================================================

// sub_829389C8 (crackdown2_recomp.217.cpp:17969, 90L, 145 callers)
// Read float from VM slot (type 3 direct, else coerce via sub_82947C70).
REX_HOOK_RAW(sub_829389C8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_829389C8(ctx, base);
    return;
  }
  const uint32_t vm = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 96u;
  ctx.r1.u32 = frame_r1;
  ctx.fpscr.DisableFlushMode();

  uint32_t slot = 0u;
  if (idx > 0) {
    slot = LoadBE32(base + vm + 12u) + (static_cast<uint32_t>(idx) << 3) - 8u;
    if (slot >= LoadBE32(base + vm + 8u)) {
      ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
      ctx.r1.u32 = saved_r1;
      return;
    }
  } else {
    sub_82937FE0(ctx, base);
    ctx.fpscr.DisableFlushMode();
    slot = ctx.r3.u32;
  }
  if (slot != 0u) {
    if (LoadBE32(base + slot) != 3u) {
      ctx.r3.u64 = slot;
      ctx.r4.u64 = frame_r1 + 80u;
      sub_82947C70(ctx, base);
      ctx.fpscr.DisableFlushMode();
      slot = ctx.r3.u32;
    }
    if (slot != 0u) {
      ctx.f1.f64 = static_cast<double>(LoadBEF32(base + slot + 4u));
      ctx.r1.u32 = saved_r1;
      return;
    }
  }
  ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  ctx.r1.u32 = saved_r1;
}

// sub_82887B90 (crackdown2_recomp.55.cpp:16564, 59L, 140 callers)
// Replace handle flags word, releasing previous resource if bit 6 set.
REX_HOOK_RAW(sub_82887B90) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82887B90(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t new_flags = ctx.r4.u32;
  if ((LoadBE32(base + obj + 4u) & 0x40u) != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = LoadBE32(base + obj);
    ctx.r4.u64 = obj;
    ctx.r5.u64 = LoadBE32(base + obj + 8u);
    sub_82D9FE58(ctx, base);
    ctx.r1.u32 = saved_r1;
    StoreBE32(base + obj, 0u);
  }
  StoreBE32(base + obj + 4u, new_flags);
}

// sub_82DB3C28 (crackdown2_recomp.147.cpp:28543, 16L, 139 callers)
// Tail-call sub_82DC6170(obj->inner, 0x820C3A98, arg).
REX_HOOK_RAW(sub_82DB3C28) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82DB3C28(ctx, base);
    return;
  }
  ctx.r5.u64 = ctx.r4.u64;
  ctx.r4.u64 = 0x820C3A98u;
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 24u);
  REX_MUSTTAIL return sub_82DC6170(ctx, base);
}

// sub_82DB3BD0 (crackdown2_recomp.170.cpp:28473, 56L, 139 callers)
// Return 1 if obj->inner != 0 && obj->inner->vtbl[8]() == r4, else 0.
REX_HOOK_RAW(sub_82DB3BD0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82DB3BD0(ctx, base);
    return;
  }
  const uint32_t inner = LoadBE32(base + ctx.r3.u32 + 8u);
  if (inner == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t expect = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = inner;
  const uint32_t fn = LoadBE32(base + LoadBE32(base + inner) + 8u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = (ctx.r3.u32 == expect) ? 1u : 0u;
  ctx.r1.u32 = saved_r1;
}

// sub_82657690 (crackdown2_recomp.192.cpp:10290, 119L, 138 callers)
// Construct/insert entry into bucketed hash table.
REX_HOOK_RAW(sub_82657690) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82657690(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t key_ptr = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;

  StoreBE32(base + obj, 0x820F9A84u);
  sub_82657628(ctx, base);
  const uint32_t tbl = ctx.r3.u32;
  const uint32_t key = LoadBE32(base + key_ptr);
  const uint32_t bkt = LoadBE32(base + tbl + 0x13024u) & key;
  const uint32_t slot_base = tbl + (bkt * 20u);
  uint32_t node = LoadBE32(base + slot_base + 0xE028u);
  while (node != 0u) {
    if (LoadBE32(base + node + 8u) == key && LoadBE32(base + node + 16u) == key_ptr) {
      StoreBE32(base + node + 20u, val);
      ctx.r3.u64 = obj;
      ctx.r1.u32 = saved_r1;
      return;
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.u64 = slot_base + 0xE020u;
  sub_82815790(ctx, base);
  const uint32_t added = ctx.r3.u32;
  if (added != 0u) {
    StoreBE32(base + added, key);
    StoreBE32(base + added + 4u, bkt);
    StoreBE32(base + added + 8u, key_ptr);
    StoreBE32(base + added + 12u, val);
  }
  ctx.r3.u64 = obj;
  ctx.r1.u32 = saved_r1;
}

// sub_82232558 (crackdown2_recomp.191.cpp:557, 85L, 136 callers)
// Intern type name, call vtbl[40], release interned string ref.
REX_HOOK_RAW(sub_82232558) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82232558(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t other = ctx.r4.u32;
  const uint32_t extra = ctx.r6.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint32_t frame_r1 = saved_r1 - 128u;
  ctx.r1.u32 = frame_r1;

  base[frame_r1 + 80u] = 0u;
  ctx.r3.u64 = frame_r1 + 84u;
  ctx.r4.u64 = LoadBE32(base + other) + 596u;
  sub_82D9F170(ctx, base);

  ctx.r3.u64 = obj;
  ctx.r4.u64 = other;
  ctx.r5.u64 = frame_r1 + 84u;
  ctx.r6.u64 = extra;
  ctx.r7.u64 = frame_r1 + 80u;
  const uint32_t fn = LoadBE32(base + LoadBE32(base + obj) + 40u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);

  const uint32_t ret = ctx.r3.u32;
  const uint32_t interned = LoadBE32(base + frame_r1 + 84u);
  const uint32_t new_rc = LoadBE32(base + interned + 8u) - 1u;
  StoreBE32(base + interned + 8u, new_rc);
  if (LoadBE32(base + interned + 8u) == 0u) {
    ctx.r3.u64 = interned;
    sub_82229A88(ctx, base);
  }
  ctx.r3.u64 = ret;
  ctx.r1.u32 = saved_r1;
}

// sub_82B74BC0 (crackdown2_recomp.194.cpp:22028, 44L, 133 callers)
// Call sub_82B6F4D0(r4, *(r3+116)), store r3 to *(r4+948).
REX_HOOK_RAW(sub_82B74BC0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B74BC0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  ctx.r3.u64 = target;
  ctx.r4.u64 = LoadBE32(base + obj + 116u);
  sub_82B6F4D0(ctx, base);
  StoreBE32(base + target + 948u, obj);
  ctx.r1.u32 = saved_r1;
}

// sub_82847088 (crackdown2_recomp.7.cpp:16624, 77L, 132 callers)
// Lookup entry by entity slot index (255 sentinel -> 0).
REX_HOOK_RAW(sub_82847088) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82847088(ctx, base);
    return;
  }
  const uint32_t table = ctx.r3.u32;
  const uint32_t entity = ctx.r4.u32;
  uint8_t idx = 255u;
  if (entity != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 96u;
    sub_8281B258(ctx, base);
    if (ctx.r3.u8 != 0u) {
      idx = static_cast<uint8_t>(LoadBE32(base + entity + 1356u) & 0xFFu);
    } else {
      sub_82812AF8(ctx, base);
      idx = ctx.r3.u8;
    }
    ctx.r1.u32 = saved_r1;
  }
  if (idx == 255u) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + table + ((static_cast<uint32_t>(idx) + 151u) << 2));
}

// sub_82A829B0 (crackdown2_recomp.214.cpp:20836, 52L, 131 callers)
// Call sub_82A828A0 and set flag bits on returned node header.
REX_HOOK_RAW(sub_82A829B0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A829B0(ctx, base);
    return;
  }
  const uint32_t param = ctx.r5.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  sub_82A828A0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  const uint32_t old_f = LoadBE32(base + node);
  const uint32_t bits = ((param << 5) & 0x360u) | 0x02001C80u;
  StoreBE32(base + node, (old_f & 0xF3FFFC9Fu) | bits);
  ctx.r1.u32 = saved_r1;
}

// sub_828F3C20 (crackdown2_recomp.123.cpp:17628, 152L, 131 callers)
// Sprite-sheet UV rect computation after sub_828F3D30.
REX_HOOK_RAW(sub_828F3C20) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_828F3C20(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t w = ctx.r5.u32;
  const uint32_t h = ctx.r6.u32;
  const uint32_t y = ctx.r7.u32;
  const uint32_t x = ctx.r8.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 160u;
  sub_828F3D30(ctx, base);
  ctx.fpscr.DisableFlushMode();

  StoreBE32(base + obj + 128u, w);
  StoreBE32(base + obj + 132u, h);
  const float tex_w = static_cast<float>(static_cast<double>(LoadBE32(base + obj + 76u)));
  const float tex_h = static_cast<float>(static_cast<double>(LoadBE32(base + obj + 80u)));
  const float fw = static_cast<float>(static_cast<double>(w));
  const float fh = static_cast<float>(static_cast<double>(h));
  const float fx0 = static_cast<float>(static_cast<double>(x));
  const float fx1 = static_cast<float>(static_cast<double>(x + 1u));
  const float fy0 = static_cast<float>(static_cast<double>(y));
  const float fy1 = static_cast<float>(static_cast<double>(y + 1u));
  const float u0 = static_cast<float>(static_cast<double>(fx0) * static_cast<double>(fh));
  const float u1 = static_cast<float>(static_cast<double>(fx1) * static_cast<double>(fh));
  const float v0 = static_cast<float>(static_cast<double>(fy0) * static_cast<double>(fw));
  const float v1 = static_cast<float>(static_cast<double>(fy1) * static_cast<double>(fw));

  StoreBEF32(base + obj + 116u, static_cast<float>(static_cast<double>(v0) / static_cast<double>(tex_h)));
  StoreBEF32(base + obj + 124u, static_cast<float>(static_cast<double>(v1) / static_cast<double>(tex_h)));
  StoreBEF32(base + obj + 112u, static_cast<float>(static_cast<double>(u0) / static_cast<double>(tex_w)));
  StoreBEF32(base + obj + 120u, static_cast<float>(static_cast<double>(u1) / static_cast<double>(tex_w)));
  ctx.r1.u32 = saved_r1;
}

// sub_823CDB90 (crackdown2_recomp.126.cpp:4336, 61L, 130 callers)
// Optional global callback + vtbl[8]() + sub_82F16188(obj).
REX_HOOK_RAW(sub_823CDB90) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_823CDB90(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  const uint32_t cb = LoadBE32(base + 0x837348F0u);
  if (cb != 0u) {
    ctx.ctr.u64 = cb;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  ctx.r3.u64 = obj;
  const uint32_t fn = LoadBE32(base + LoadBE32(base + obj) + 8u);
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = obj;
  sub_82F16188(ctx, base);
  ctx.r1.u32 = saved_r1;
}

// sub_82821108 (crackdown2_recomp.111.cpp:14455, 151L, 128 callers)
// Multi-hash bucketed map lookup (8-byte key/value entries).
REX_HOOK_RAW(sub_82821108) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82821108(ctx, base);
    return;
  }
  const uint32_t map = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t mode = LoadBE32(base + map + 24u);
  uint32_t idx = 0u;
  if (mode == 1u) {
    const uint32_t mixed = PpcShr32(key, LoadBE32(base + map + 4u)) ^ key;
    idx = mixed & LoadBE32(base + map + 8u);
  } else {
    uint32_t h = 0u;
    switch (mode) {
      case 2u: h = (std::rotl(key, 16) & 0xFFFFu) ^ key; break;
      case 3u: h = (std::rotl(key, 16) & 0xFFFFu) + key; break;
      case 4u: h = (std::rotl(key, 24) & 0xFFFFFFu) ^ key; break;
      case 5u: h = (std::rotl(key, 24) & 0xFFFFFFu) + key; break;
      default: h = PpcShr32(key, LoadBE32(base + map + 12u)); break;
    }
    idx = h & LoadBE32(base + map + 8u);
  }
  const uint32_t bkt = LoadBE32(base + map + 28u) + (idx << 3);
  const uint32_t total = LoadBE32(base + bkt);
  uint32_t node = LoadBE32(base + bkt + 4u);
  uint32_t seen = 0u;
  while (seen < total) {
    const uint32_t n = LoadBE16(base + node + 2u);
    const uint32_t arr = LoadBE32(base + node + 4u);
    for (uint32_t i = 0u; i < n; ++i, ++seen) {
      if (LoadBE32(base + arr + (i << 3)) == key) {
        ctx.r3.u64 = LoadBE32(base + arr + (i << 3) + 4u);
        return;
      }
    }
    node = LoadBE32(base + node + 8u);
  }
  ctx.r3.u64 = 0u;
}

// sub_822B3738 (crackdown2_recomp.189.cpp:1570, 105L, 128 callers)
// Set/clear bit in 64-bit mask at obj+16 and invoke sub_82380118 on change.
REX_HOOK_RAW(sub_822B3738) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_822B3738(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t bit_idx = ctx.r4.u32;
  const uint8_t flag = ctx.r5.u8;
  const uint64_t bit = (bit_idx & 0x40u) ? 0ULL : (1ULL << (bit_idx & 0x7Fu));
  const uint64_t set_val = (flag != 0u) ? bit : 0ULL;
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) + 1u);

  const uint64_t old_mask = LoadBE64(base + obj + 16u);
  if ((old_mask & bit) != set_val) {
    if (LoadBE32(base + obj + 8u) != 0xFFFFFFFFu) {
      const uint32_t pair_va = 0x820E55D0u + (bit_idx << 4);
      const uint32_t saved_r1 = ctx.r1.u32;
      ctx.r1.u32 = saved_r1 - 128u;
      ctx.r3.u64 = obj;
      ctx.r4.u64 = LoadBE32(base + pair_va + ((flag != 0u) ? 0u : 4u));
      ctx.r5.u64 = 0u;
      sub_82380118(ctx, base);
      ctx.r1.u32 = saved_r1;
    }
    const uint64_t cur_mask = LoadBE64(base + obj + 16u);
    StoreBE64(base + obj + 16u, (cur_mask & ~bit) | set_val);
  }
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
}

// sub_82F021B8 (crackdown2_recomp.80.cpp:32513, 18L, 121 callers)
// Guarded tail-call to sub_82F01C70 when *r4 != *(0x833E3E74).
REX_HOOK_RAW(sub_82F021B8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82F021B8(ctx, base);
    return;
  }
  if (LoadBE32(base + ctx.r4.u32) == LoadBE32(base + 0x833E3E74u)) return;
  REX_MUSTTAIL return sub_82F01C70(ctx, base);
}

// sub_82BD2300 (crackdown2_recomp.40.cpp:20891, 33L, 121 callers)
// Decrement uint16 refcount at obj+6 (when u16[obj+4] != 0); tail-call vtbl[0](1) at 0.
REX_HOOK_RAW(sub_82BD2300) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82BD2300(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (LoadBE16(base + obj + 4u) == 0u) return;
  const int16_t rc = static_cast<int16_t>(LoadBE16(base + obj + 6u) - 1u);
  StoreBE16(base + obj + 6u, static_cast<uint16_t>(rc));
  if (rc != 0) return;
  ctx.r4.u64 = 1u;
  ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + obj));
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_8243E728 (crackdown2_recomp.237.cpp:5777, 174L, 121 callers)
// vector<uint32_t>::push_back (null-guarded element copy).
REX_HOOK_RAW(sub_8243E728) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8243E728(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t val_ptr = ctx.r4.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  ctx.fpscr.DisableFlushMode();

  uint32_t begin = LoadBE32(base + vec + 4u);
  uint32_t cap = (begin != 0u) ? static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + vec + 12u) - begin) >> 2) : 0u;
  uint32_t size = static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + vec + 8u) - begin) >> 2);
  if (size == cap) {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = PpcVecGrowCap(base, cap);
    sub_826104B8(ctx, base);
    begin = LoadBE32(base + vec + 4u);
    cap = (begin != 0u) ? static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + vec + 12u) - begin) >> 2) : 0u;
  }
  const uint32_t end = LoadBE32(base + vec + 8u);
  size = static_cast<uint32_t>(static_cast<int32_t>(end - begin) >> 2);
  if (size < cap) {
    if (end != 0u) {
      StoreBE32(base + end, LoadBE32(base + val_ptr));
    }
    StoreBE32(base + vec + 8u, end + 4u);
  } else {
    ctx.r3.u64 = vec;
    ctx.r4.u64 = end;
    ctx.r5.u64 = val_ptr;
    sub_8243E848(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82A82360 (crackdown2_recomp.76.cpp:20835, 58L, 120 callers)
// Merge 5-bit permission/state field in *r3 with r4.
REX_HOOK_RAW(sub_82A82360) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A82360(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t r4 = ctx.r4.u32;
  const uint32_t r9 = LoadBE32(base + ptr);
  uint32_t r10 = r4;
  uint32_t r11 = r9 & 0x1Fu;
  if ((r9 & 4u) != 0u && (r4 & 2u) != 0u) {
    r11 -= 4u;
  }
  if ((r11 & r4 & 4u) != 0u) {
    r11 -= 4u;
    r10 = r4 - 4u;
  }
  if ((r11 & 1u) != 0u && (r10 & 2u) != 0u) {
    r10 -= 2u;
  }
  StoreBE32(base + ptr, (r9 & 0xFFFFFFE0u) | ((r11 | r10) & 0x1Fu));
}

// sub_823CDA98 (crackdown2_recomp.118.cpp:4473, 69L, 120 callers)
// Destroy SSO string wrapper, freeing buffer when cap >= 16.
REX_HOOK_RAW(sub_823CDA98) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_823CDA98(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t s = obj + 8u;
  StoreBE32(base + obj, 0x820F9A78u);
  if (LoadBE32(base + obj + 32u) >= 16u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = LoadBE32(base + s + 4u);
    sub_8264DCF8(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  StoreBE32(base + s + 20u, 0u);
  StoreBE32(base + s + 24u, 15u);
  base[s + 4u] = 0u;
  StoreBE32(base + obj, 0x820F9A60u);
}

// sub_82F04768 (crackdown2_recomp.169.cpp:31302, 18L, 119 callers)
// Set vtable 0x820F9E68 and tail-call sub_82F046E8(r3 + 8).
REX_HOOK_RAW(sub_82F04768) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82F04768(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + obj, 0x820F9E68u);
  ctx.r3.u64 = obj + 8u;
  REX_MUSTTAIL return sub_82F046E8(ctx, base);
}

// sub_82DACC38 (crackdown2_recomp.161.cpp:28094, 38L, 119 callers)
// Initialize 2x3 identity matrix [1,0,0, 0,1,0] from global float constants.
REX_HOOK_RAW(sub_82DACC38) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82DACC38(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t one_bits = LoadBE32(base + 0x8208E84Cu);
  const uint32_t zero_bits = LoadBE32(base + 0x8211499Cu);
  StoreBE32(base + dst, one_bits);
  StoreBE32(base + dst + 4u, zero_bits);
  StoreBE32(base + dst + 8u, zero_bits);
  StoreBE32(base + dst + 12u, zero_bits);
  StoreBE32(base + dst + 16u, one_bits);
  StoreBE32(base + dst + 20u, zero_bits);
}

// sub_82E9BBE8 (crackdown2_recomp.238.cpp:28997, 73L, 118 callers)
// Append 12-byte element into paged array (256 entries/page).
REX_HOOK_RAW(sub_82E9BBE8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82E9BBE8(ctx, base);
    return;
  }
  const uint32_t arr = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t page = (LoadBE32(base + arr) >> 8) & 0xFFFFFFu;
  if (page >= LoadBE32(base + arr + 4u)) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = arr;
    ctx.r4.u64 = page;
    sub_82E9BB50(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  const uint32_t count = LoadBE32(base + arr);
  const uint32_t slot = LoadBE32(base + LoadBE32(base + arr + 12u) + (page << 2)) + (count & 0xFFu) * 12u;
  std::memcpy(base + slot, base + src, 12u);
  StoreBE32(base + arr, LoadBE32(base + arr) + 1u);
}

// sub_82D9D890 (crackdown2_recomp.236.cpp:27964, 78L, 118 callers)
// Append byte range (or C string when r5 == -1) to dynamic buffer.
REX_HOOK_RAW(sub_82D9D890) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D9D890(ctx, base);
    return;
  }
  const uint32_t buf = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  int32_t len = ctx.r5.s32;
  if (src == 0u || len == 0) return;
  if (len == -1) {
    len = static_cast<int32_t>(PpcStrlen(base, src));
  }
  const uint32_t ulen = static_cast<uint32_t>(len);
  const uint32_t off = LoadBE32(base + buf + 4u);
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;
  ctx.r3.u64 = buf;
  ctx.r4.u64 = off + ulen;
  sub_82D9D760(ctx, base);
  ctx.r3.u64 = LoadBE32(base + buf) + off;
  ctx.r4.u64 = src;
  ctx.r5.u64 = ulen;
  sub_82F1E480(ctx, base);
  ctx.r1.u32 = saved_r1;
}

// sub_82D9F2E0 (crackdown2_recomp.124.cpp:25204, 53L, 117 callers)
// Reset variant if tag >= 5, then store double f1 at +8 and set tag = 3.
REX_HOOK_RAW(sub_82D9F2E0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82D9F2E0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint64_t val_bits = ctx.f1.u64;
  if (base[obj] >= 5u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    sub_82255748(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  StoreBE64(base + obj + 8u, val_bits);
  base[obj] = 3u;
}

// sub_82B00BB0 (crackdown2_recomp.34.cpp:20267, 47L, 114 callers)
// Call sub_82B00B48(r3, r4), then sub_82AFC0A0(r3, r5), return r3.
REX_HOOK_RAW(sub_82B00BB0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82B00BB0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t a2 = ctx.r5.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  sub_82B00B48(ctx, base);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = a2;
  sub_82AFC0A0(ctx, base);
  ctx.r3.u64 = obj;
  ctx.r1.u32 = saved_r1;
}

// sub_82F07850 (crackdown2_recomp.68.cpp:31484, 77L, 110 callers)
// Red-black tree lower_bound/find (uint32 key at node+12), writes iterator to *r3.
REX_HOOK_RAW(sub_82F07850) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82F07850(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t map = ctx.r4.u32;
  const uint32_t key_ptr = ctx.r5.u32;
  uint32_t best = LoadBE32(base + map + 4u);
  uint32_t cur = LoadBE32(base + best + 4u);
  if (base[cur + 21u] == 0u) {
    const uint32_t key = LoadBE32(base + key_ptr);
    do {
      if (LoadBE32(base + cur + 12u) < key) {
        cur = LoadBE32(base + cur + 8u);
      } else {
        best = cur;
        cur = LoadBE32(base + cur);
      }
    } while (base[cur + 21u] == 0u);
  }
  const uint32_t head = LoadBE32(base + map + 4u);
  if (best != head && LoadBE32(base + key_ptr) >= LoadBE32(base + best + 12u)) {
    StoreBE32(base + out, best);
  } else {
    StoreBE32(base + out, head);
  }
}

// sub_822A88E0 (crackdown2_recomp.181.cpp:1509, 108L, 110 callers)
// Pack material/render slot descriptor bitfields and mark 64-bit dirty bit.
REX_HOOK_RAW(sub_822A88E0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_822A88E0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const uint32_t entry = obj + (idx + 48u) * 24u;
  const uint32_t tbl_val = LoadBE32(base + 0x820087B0u + (static_cast<uint32_t>(base[obj + idx + 12100u]) << 2));
  const uint32_t v_hi = (val >> 2) & 0x3FFFFFFFu;
  const uint32_t old16 = LoadBE32(base + entry + 16u);
  uint32_t r31 = LoadBE32(base + entry + 12u);
  const uint32_t old_bit = (old16 >> 10) & 1u;
  const uint32_t r29 = (old16 & ~0x800u) | ((v_hi << 11) & 0x800u);
  StoreBE32(base + entry + 16u, r29);

  const uint32_t m9 = (old_bit | v_hi) - 1u;
  const uint32_t r9 = ((tbl_val & ~m9) << 4) | v_hi | val;
  r31 = (r31 & ~0x0E600000u) | ((r9 << 21) & 0x0E600000u);
  StoreBE32(base + entry + 12u, r31);

  const uint32_t b = base[obj + idx + 12178u];
  const uint32_t rot31 = std::rotl(r31, 31);
  const uint32_t r6 = (r31 & ~0x7FF7FFFFu) | (rot31 & 0x7FF7FFFFu);
  const uint32_t r7 = std::rotl(r6, 13) & 0xFFFu;
  const uint32_t m10 = ((b >> 2) & 0x3FFFFFFFu) - 1u;
  const uint32_t r10 = ((r7 & m10) + (b & ~m10));
  StoreBE32(base + entry + 16u, (r29 & 0xFFFFFFFCu) | (r10 & 3u));

  const uint32_t sh = idx + 32u;
  const uint64_t dirty_bit = (sh & 0x40u) ? 0ULL : (0x8000000000000000ULL >> (sh & 0x7Fu));
  StoreBE64(base + obj + 24u, LoadBE64(base + obj + 24u) | dirty_bit);
}

// sub_82BE2560 (crackdown2_recomp.230.cpp:23938, 51L, 109 callers)
// SSE4.1 4x4 affine matrix * vec3 point transform (big-endian VMX layout).
REX_HOOK_RAW(sub_82BE2560) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82BE2560(ctx, base);
    return;
  }
  ctx.fpscr.SetFlushMode(ctx.vscr.nj);
  const uint32_t out_ea = ctx.r3.u32;
  const uint32_t mat_ea = ctx.r4.u32;
  const uint32_t vec_ea = ctx.r5.u32;

  const __m128i v_in = LoadBEVec128(base, vec_ea);
  const __m128 vx = _mm_castsi128_ps(_mm_shuffle_epi32(v_in, 0xFF));
  const __m128 vy = _mm_castsi128_ps(_mm_shuffle_epi32(v_in, 0xAA));
  const __m128 vz = _mm_castsi128_ps(_mm_shuffle_epi32(v_in, 0x55));

  const __m128 row0 = _mm_castsi128_ps(LoadBEVec128(base, mat_ea));
  const __m128 row1 = _mm_castsi128_ps(LoadBEVec128(base, mat_ea + 16u));
  const __m128 row2 = _mm_castsi128_ps(LoadBEVec128(base, mat_ea + 32u));
  const __m128 row3 = _mm_castsi128_ps(LoadBEVec128(base, mat_ea + 48u));

  __m128 acc = _mm_mul_ps(row0, vx);
  acc = _mm_add_ps(_mm_mul_ps(row1, vy), acc);
  acc = _mm_add_ps(_mm_mul_ps(row2, vz), acc);
  acc = _mm_add_ps(acc, row3);
  StoreBEVec128(base, out_ea, _mm_castps_si128(acc));
}

// sub_82896C18 (crackdown2_recomp.146.cpp:14929, 96L, 109 callers)
// Append debug/status string (max 255) into global slot buffer.
REX_HOOK_RAW(sub_82896C18) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82896C18(ctx, base);
    return;
  }
  const uint32_t str = ctx.r3.u32;
  const uint32_t mgr = LoadBE32(base + 0x838016B0u);
  const bool cond = (LoadBE32(base + 0x830A32DCu) != 0xFFFFFFFFu) && (base[mgr + 332u] != 0u);
  if (cond && static_cast<int32_t>(LoadBE32(base + mgr + 324u)) >= 1) return;

  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  const uint32_t slot = mgr + (LoadBE32(base + mgr + 324u) << 9);
  ctx.r3.u64 = slot + 2382u;
  ctx.r4.u64 = str;
  ctx.r5.u64 = 255u;
  sub_82F1BDA8(ctx, base);
  const uint32_t mgr2 = LoadBE32(base + 0x838016B0u);
  StoreBE16(base + slot + 2892u, 0u);
  StoreBE32(base + mgr2 + 324u, LoadBE32(base + mgr2 + 324u) + 1u);
  ctx.r1.u32 = saved_r1;
}

// sub_82812AF8 (crackdown2_recomp.95.cpp:15754, 47L, 109 callers)
// Return current local player slot byte from global state at 0x8392A830.
REX_HOOK_RAW(sub_82812AF8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82812AF8(ctx, base);
    return;
  }
  const uint32_t st = 0x8392A830u;
  const uint8_t flag = base[st + 4400u];
  const uint32_t ptr = LoadBE32(base + st + 4392u);
  if (flag != 0u) {
    if (ptr != 0u) {
      const uint8_t v = base[ptr + 42u];
      if (v != 255u) {
        ctx.r3.u64 = v;
        return;
      }
    }
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = (ptr != 0u) ? static_cast<uint64_t>(base[ptr + 42u]) : 255u;
}

// sub_823C04A0 (crackdown2_recomp.133.cpp:4183, 166L, 109 callers)
// Search entity slot table for matching item via sub_823251A0, write handle to *r3.
REX_HOOK_RAW(sub_823C04A0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_823C04A0(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t owner = ctx.r4.u32;
  const uint32_t key = ctx.r5.u32;
  uint32_t target = ctx.r6.u32;
  if (target == 0u) {
    target = LoadBE32(base + owner + 244u);
  }
  if (target != 0u) {
    uint32_t cur_slot = LoadBE32(base + 0x83800D28u);
    uint32_t blk = target + cur_slot * 800u;
    if (LoadBE32(base + blk + 228u) != 0u) {
      uint32_t idx = base[blk + 200u];
      uint32_t first = idx;
      uint32_t end = base[blk + 201u] + first;
      if (static_cast<int32_t>(idx) < static_cast<int32_t>(end)) {
        const uint32_t saved_r1 = ctx.r1.u32;
        ctx.r1.u32 = saved_r1 - 144u;
        do {
          const uint32_t blk_off = blk + 128u;
          const uint32_t rel = idx - first;
          uint32_t entry = 0u;
          if (rel < base[blk_off + 73u]) {
            entry = LoadBE32(base + blk_off + ((rel + 70u) << 2));
          }
          const uint32_t ent_owner = LoadBE32(base + entry + 84u);
          const uint32_t sub_idx = base[entry + 94u];
          const uint32_t arr = LoadBE32(base + LoadBE32(base + ent_owner + 100u) + 36u);
          const uint32_t item = LoadBE32(base + arr + sub_idx * 112u + 96u);
          if (item != 0u) {
            ctx.r3.u64 = item;
            ctx.r4.u64 = key;
            sub_823251A0(ctx, base);
            if (ctx.r3.u32 != 0u) {
              StoreBE32(base + out, target);
              base[out + 4u] = static_cast<uint8_t>(idx);
              ctx.r3.u64 = out;
              ctx.r1.u32 = saved_r1;
              return;
            }
            cur_slot = LoadBE32(base + 0x83800D28u);
          }
          blk = target + cur_slot * 800u;
          idx = (idx + 1u) & 0xFFu;
          first = base[blk + 200u];
          end = base[blk + 201u] + first;
        } while (static_cast<int32_t>(idx) < static_cast<int32_t>(end));
        ctx.r1.u32 = saved_r1;
      }
    }
  }
  StoreBE32(base + out, LoadBE32(base + 0x831F7484u));
  base[out + 4u] = base[0x831F7484u + 4u];
  ctx.r3.u64 = out;
}

// sub_82302E10 (crackdown2_recomp.229.cpp:2580, 92L, 108 callers)
// Release object at +292 (vtbl[12]) and flagged objects in 34-entry table at +28.
REX_HOOK_RAW(sub_82302E10) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82302E10(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  const uint32_t primary = LoadBE32(base + obj + 292u);
  if (primary != 0u) {
    ctx.r3.u64 = primary;
    ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + primary) + 12u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + obj + 292u, 0u);
  }
  for (uint32_t i = 0u; i < 34u; ++i) {
    const uint32_t p = LoadBE32(base + obj + 28u + (i << 2));
    if (p != 0u && (base[p + 30u] & 0x40u) != 0u) {
      ctx.r3.u64 = p;
      ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + p) + 12u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  ctx.r1.u32 = saved_r1;
}

// sub_82906160 (crackdown2_recomp.152.cpp:17208, 66L, 106 callers)
// Broadcast (r3, r4, r5) to all listeners in circular list at 0x83A0572C.
REX_HOOK_RAW(sub_82906160) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82906160(ctx, base);
    return;
  }
  const uint32_t a1 = ctx.r3.u32;
  const uint32_t a2 = ctx.r4.u32;
  const uint32_t a3 = ctx.r5.u32;
  const uint32_t list = 0x83A0572Cu;
  const uint32_t head0 = LoadBE32(base + list + 4u);
  uint32_t cur = LoadBE32(base + head0);
  if (cur == head0) return;

  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 128u;
  do {
    const uint32_t listener = LoadBE32(base + cur + 8u);
    ctx.r3.u64 = listener;
    ctx.r4.u64 = a1;
    ctx.r5.u64 = a2;
    ctx.r6.u64 = a3;
    ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + listener) + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    cur = LoadBE32(base + cur);
  } while (cur != LoadBE32(base + list + 4u));
  ctx.r1.u32 = saved_r1;
}

// sub_8238A998 (crackdown2_recomp.106.cpp:3336, 108L, 106 callers)
// Pack secondary material/render slot descriptor bitfields and mark 64-bit dirty bit.
REX_HOOK_RAW(sub_8238A998) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8238A998(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t val = ctx.r5.u32;
  const uint32_t entry = obj + (idx + 48u) * 24u;
  const uint32_t tbl_val = LoadBE32(base + 0x820087B0u + (static_cast<uint32_t>(base[obj + idx + 12100u]) << 2));
  const uint32_t v_hi = (val >> 2) & 0x3FFFFFFFu;
  const uint32_t old16 = LoadBE32(base + entry + 16u);
  uint32_t r31 = LoadBE32(base + entry + 12u);
  const uint32_t old_bit = (old16 >> 11) & 1u;
  const uint32_t r29 = (old16 & ~0x400u) | ((v_hi << 10) & 0x400u);
  StoreBE32(base + entry + 16u, r29);

  const uint32_t m9 = (old_bit | v_hi) - 1u;
  const uint32_t r9 = ((tbl_val & ~m9) << 6) | v_hi | val;
  r31 = (r31 & ~0x0E180000u) | ((r9 << 19) & 0x0E180000u);
  StoreBE32(base + entry + 12u, r31);

  const uint32_t b = base[obj + idx + 12178u];
  const uint32_t rot31 = std::rotl(r31, 31);
  const uint32_t r6 = (r31 & ~0x7FF7FFFFu) | (rot31 & 0x7FF7FFFFu);
  const uint32_t r7 = std::rotl(r6, 13) & 0xFFFu;
  const uint32_t m10 = ((b >> 2) & 0x3FFFFFFFu) - 1u;
  const uint32_t r10 = ((r7 & m10) + (b & ~m10));
  StoreBE32(base + entry + 16u, (r29 & 0xFFFFFFFCu) | (r10 & 3u));

  const uint32_t sh = idx + 32u;
  const uint64_t dirty_bit = (sh & 0x40u) ? 0ULL : (0x8000000000000000ULL >> (sh & 0x7Fu));
  StoreBE64(base + obj + 24u, LoadBE64(base + obj + 24u) | dirty_bit);
}

// sub_82A6F258 (crackdown2_recomp.43.cpp:21599, 86L, 105 callers)
// Small-block arena/freelist allocator (4096-byte page).
REX_HOOK_RAW(sub_82A6F258) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82A6F258(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  const uint32_t pool = obj + 972u;
  const uint32_t page_base = LoadBE32(base + obj + 1112u);
  const uint32_t bump = LoadBE32(base + obj + 1116u);
  if ((page_base - bump) + 4096u >= size) {
    StoreBE32(base + pool + 144u, bump + size);
    ctx.r3.u64 = bump;
    return;
  }
  const uint32_t off = (((size >> 2) & 0x3FFFFFFFu) - 1u) << 2;
  const uint32_t blk = LoadBE32(base + pool + off);
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  if (blk != 0u) {
    StoreBE32(base + pool + off, LoadBE32(base + blk));
    ctx.r3.u64 = blk;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = size;
    sub_82F21F60(ctx, base);
    ctx.r3.u64 = blk;
  } else {
    ctx.r3.u64 = pool;
    ctx.r4.u64 = size;
    sub_82A6EF58(ctx, base);
  }
  ctx.r1.u32 = saved_r1;
}

// sub_822137C0 (crackdown2_recomp.106.cpp:279, 135L, 105 callers)
// Base component constructor (vtables, intrusive list link, owner lookup).
REX_HOOK_RAW(sub_822137C0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_822137C0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t a1 = ctx.r4.u32;
  const uint32_t parent = ctx.r5.u32;

  StoreBE32(base + obj + 4u, 0x820F9A84u);
  StoreBE32(base + obj + 16u, 0u);
  StoreBE32(base + obj + 8u, obj + 4u);
  StoreBE32(base + obj + 12u, obj + 4u);
  base[obj + 24u] = 0u;
  StoreBE32(base + obj + 28u, 0x82146F3Cu);
  StoreBE32(base + obj, 0x820FAD60u);
  StoreBE32(base + obj + 20u, 0x820FC01Cu);
  StoreBE32(base + obj + 40u, a1);
  StoreBE32(base + obj + 56u, parent);
  StoreBE32(base + obj + 44u, 0x82155680u);
  if (parent != 0u) {
    const uint32_t node = obj + 44u;
    StoreBE32(base + node + 8u, parent + 4u);
    StoreBE32(base + node + 4u, LoadBE32(base + parent + 8u));
    StoreBE32(base + parent + 8u, node);
    StoreBE32(base + LoadBE32(base + node + 4u) + 8u, node);
  }
  StoreBE32(base + obj + 60u, 0u);
  uint32_t val = 0u;
  if (base[0x83800FB9u] != 0u) {
    val = LoadBE32(base + 0x8377ADD0u);
  } else {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 96u;
    sub_82954E48(ctx, base);
    val = ctx.r3.u32;
    ctx.r1.u32 = saved_r1;
  }
  StoreBE32(base + obj + 64u, val);
  ctx.r3.u64 = obj;
}

// sub_82E32EA0 (crackdown2_recomp.133.cpp:29028, 101L, 104 callers)
// Compare two weak-handle pairs (obj, gen).
REX_HOOK_RAW(sub_82E32EA0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82E32EA0(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  auto is_dead = [&](uint32_t h, uint32_t& out_ptr) -> bool {
    const uint32_t p = LoadBE32(base + h);
    out_ptr = p;
    if (p == 0u) return true;
    const uint32_t inner = LoadBE32(base + p);
    if (inner == 0u) return true;
    return static_cast<int32_t>(LoadBE32(base + h + 4u)) > static_cast<int32_t>(LoadBE32(base + inner + 4u));
  };
  uint32_t pa = 0u;
  uint32_t pb = 0u;
  if (is_dead(a, pa) && is_dead(b, pb)) {
    ctx.r3.u64 = 1u;
    return;
  }
  const bool eq = (pa == LoadBE32(base + b)) &&
                  (static_cast<int32_t>(LoadBE32(base + a + 4u)) == static_cast<int32_t>(LoadBE32(base + b + 4u)));
  ctx.r3.u64 = eq ? 1u : 0u;
}

// sub_829E4398 (crackdown2_recomp.249.cpp:19081, 43L, 104 callers)
// Push non-null node onto global freelist head at sub_829B5978()+12.
REX_HOOK_RAW(sub_829E4398) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_829E4398(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  if (node == 0u) return;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 96u;
  sub_829B5978(ctx, base);
  const uint32_t mgr = ctx.r3.u32;
  ctx.r1.u32 = saved_r1;
  StoreBE32(base + node + 112u, LoadBE32(base + mgr + 12u));
  StoreBE32(base + mgr + 12u, node);
}

// sub_8291BC88 (crackdown2_recomp.184.cpp:18789, 74L, 104 callers)
// Toggle render-state flag (bit 31 at +12028) and update dirty bits [16..23].
REX_HOOK_RAW(sub_8291BC88) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8291BC88(ctx, base);
    return;
  }
  const uint32_t dev = ctx.r3.u32;
  const uint32_t enable = ctx.r4.u32;
  uint32_t f = LoadBE32(base + dev + 12028u);
  f = (f & 0x7FFFFFFFu) | ((enable << 31) & 0x80000000u);
  StoreBE32(base + dev + 12028u, f);

  uint32_t v = LoadBE32(base + dev + 12024u);
  if ((f & 0x40000000u) == 0u) {
    const uint32_t hi = (((v & 0x1010u) | ((v << 4) & 0xFFFF0u)) << 12) & 0xEFEF0000u;
    v = hi | (v & 0xFFFFu);
  }
  if (enable == 0u) {
    v = 0x00010001u;
  }
  StoreBE32(base + dev + 10588u, v);
  StoreBE32(base + dev + 10552u, v);
  StoreBE32(base + dev + 10584u, v);
  StoreBE32(base + dev + 10592u, v);
  StoreBE64(base + dev + 16u, LoadBE64(base + dev + 16u) | 1031ULL);
}

// sub_82EB38F0 (crackdown2_recomp.137.cpp:32729, 61L, 102 callers)
// Append byte into paged array (4096 bytes/page).
REX_HOOK_RAW(sub_82EB38F0) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82EB38F0(ctx, base);
    return;
  }
  const uint32_t arr = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t page = (LoadBE32(base + arr) >> 12) & 0xFFFFFu;
  if (page >= LoadBE32(base + arr + 4u)) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = arr;
    ctx.r4.u64 = page;
    sub_82EB2A88(ctx, base);
    ctx.r1.u32 = saved_r1;
  }
  const uint32_t count = LoadBE32(base + arr);
  const uint32_t chunk = LoadBE32(base + LoadBE32(base + arr + 12u) + (page << 2));
  base[chunk + (count & 0xFFFu)] = base[src];
  StoreBE32(base + arr, LoadBE32(base + arr) + 1u);
}

// sub_8252BDE8 (crackdown2_recomp.194.cpp:7514, 68L, 101 callers)
// Clear circular doubly-linked list, freeing every node via sub_8264DCF8.
REX_HOOK_RAW(sub_8252BDE8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_8252BDE8(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t head = LoadBE32(base + list + 4u);
  uint32_t cur = LoadBE32(base + head);
  StoreBE32(base + head, head);
  const uint32_t head2 = LoadBE32(base + list + 4u);
  StoreBE32(base + head2 + 4u, head2);
  const uint32_t head3 = LoadBE32(base + list + 4u);
  StoreBE32(base + list + 8u, 0u);
  if (cur != head3) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 112u;
    do {
      const uint32_t next = LoadBE32(base + cur);
      ctx.r3.u64 = cur;
      sub_8264DCF8(ctx, base);
      cur = next;
    } while (cur != LoadBE32(base + list + 4u));
    ctx.r1.u32 = saved_r1;
  }
}

// sub_82461010 (crackdown2_recomp.91.cpp:6519, 72L, 101 callers)
// Base component destructor (vtables + unlink both intrusive nodes).
REX_HOOK_RAW(sub_82461010) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82461010(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + obj, 0x82104000u);
  StoreBE32(base + obj + 104u, 0x82155680u);
  if (LoadBE32(base + obj + 116u) != 0u) {
    const uint32_t prev = LoadBE32(base + obj + 112u);
    const uint32_t next = LoadBE32(base + obj + 108u);
    StoreBE32(base + prev + 4u, next);
    StoreBE32(base + LoadBE32(base + obj + 108u) + 8u, LoadBE32(base + obj + 112u));
  }
  StoreBE32(base + obj + 104u, 0x820F9A84u);
  StoreBE32(base + obj + 88u, 0x82155680u);
  if (LoadBE32(base + obj + 100u) != 0u) {
    const uint32_t prev = LoadBE32(base + obj + 96u);
    const uint32_t next = LoadBE32(base + obj + 92u);
    StoreBE32(base + prev + 4u, next);
    StoreBE32(base + LoadBE32(base + obj + 92u) + 8u, LoadBE32(base + obj + 96u));
  }
  StoreBE32(base + obj + 88u, 0x820F9A84u);
}

// sub_82298B28 (crackdown2_recomp.144.cpp:1378, 51L, 100 callers)
// Linear search 16-byte-stride table [r4+68, count r4+72) for u32 key, write u64 to *r3.
REX_HOOK_RAW(sub_82298B28) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82298B28(ctx, base);
    return;
  }
  const uint32_t out = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t key = ctx.r5.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + obj + 72u));
  if (count > 0) {
    const uint32_t arr = LoadBE32(base + obj + 68u);
    for (int32_t i = 0; i < count; ++i) {
      const uint32_t entry = arr + (static_cast<uint32_t>(i) << 4);
      if (LoadBE32(base + entry) == key) {
        StoreBE64(base + out, LoadBE64(base + entry + 8u));
        return;
      }
    }
  }
  StoreBE64(base + out, 0ULL);
}

// sub_828F2E08 (crackdown2_recomp.27.cpp:18884, 75L, 98 callers)
// Call child vtbl[68](0x83A052C0, r4) and return 0x83A052C0.
REX_HOOK_RAW(sub_828F2E08) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_828F2E08(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t slot = LoadBE32(base + LoadBE32(base + obj + 64u) + (idx << 2));
  const uint32_t target = LoadBE32(base + LoadBE32(base + slot + 4u) + 264u);
  if (target != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    ctx.r1.u32 = saved_r1 - 96u;
    ctx.r3.u64 = target;
    ctx.r4.u64 = 0x83A052C0u;
    ctx.r5.u64 = arg;
    ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + target) + 68u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    ctx.r1.u32 = saved_r1;
  }
  ctx.r3.u64 = 0x83A052C0u;
}

// sub_827EB918 (crackdown2_recomp.165.cpp:13096, 80L, 98 callers)
// Finalize resource accounting entry (decrement remaining bytes, add completed bytes).
REX_HOOK_RAW(sub_827EB918) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_827EB918(ctx, base);
    return;
  }
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t entry = ctx.r4.u32;
  uint32_t flags = LoadBE32(base + entry + 116u);
  if ((flags & 4u) != 0u) return;
  flags = (flags & ~0x400Fu) | 4u;
  StoreBE32(base + entry + 116u, flags);

  const uint32_t info = LoadBE32(base + entry + 64u);
  const uint32_t sub = LoadBE32(base + LoadBE32(base + info + 4u));
  uint32_t delta = 0u;
  if (sub != 0u) {
    delta = ((LoadBE32(base + info + 56u) + 1u) >> 1) + LoadBE32(base + sub + 44u);
  }
  StoreBE32(base + mgr + 136u, LoadBE32(base + mgr + 136u) + 1u);
  StoreBE32(base + mgr + 140u, LoadBE32(base + mgr + 140u) - delta);
  if ((LoadBE32(base + entry + 116u) & 0x200u) != 0u) return;
  const uint32_t info2 = LoadBE32(base + entry + 64u);
  StoreBE32(base + mgr + 672u, LoadBE32(base + mgr + 672u) + LoadBE32(base + info2 + 48u));
}

// sub_829E3C98 (crackdown2_recomp.20.cpp:20191, 27L, 97 callers)
// Copy uint32 at +60 from r4 to r3; return E_FAIL (0x80004005) if r4 == 0.
REX_HOOK_RAW(sub_829E3C98) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_829E3C98(ctx, base);
    return;
  }
  if (ctx.r4.u32 == 0u) {
    ctx.r3.u64 = 0x80004005u;
    return;
  }
  StoreBE32(base + ctx.r3.u32 + 60u, LoadBE32(base + ctx.r4.u32 + 60u));
  ctx.r3.u64 = 0u;
}

// sub_828B1980 (crackdown2_recomp.232.cpp:17104, 138L, 97 callers)
// Return 1 if either of first two active entries has byte[272] != 0, or global mode == 4.
REX_HOOK_RAW(sub_828B1980) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_828B1980(ctx, base);
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x838016A8u);
  if (mgr != 0u) {
    const uint32_t vec = mgr + 60u;
    auto count_bytes = [&]() -> int32_t {
      return static_cast<int32_t>((LoadBE32(base + vec + 8u) - LoadBE32(base + vec + 4u)) & ~3u);
    };
    const uint32_t begin = LoadBE32(base + vec + 4u);
    if (static_cast<int32_t>((LoadBE32(base + vec + 8u) - begin) & ~3u) > 0) {
      const uint32_t e0 = LoadBE32(base + LoadBE32(base + begin) + 4u);
      if (e0 != 0u) {
        const uint32_t target = (count_bytes() > 0) ? LoadBE32(base + LoadBE32(base + begin) + 4u) : 0u;
        if (base[target + 272u] != 0u) {
          ctx.r3.u64 = 1u;
          return;
        }
      }
    }
    if (count_bytes() > 4) {
      const uint32_t p1 = LoadBE32(base + vec + 4u) + 4u;
      const uint32_t e1 = LoadBE32(base + LoadBE32(base + p1) + 4u);
      if (e1 != 0u) {
        const uint32_t target = (count_bytes() > 4) ? LoadBE32(base + LoadBE32(base + p1) + 4u) : 0u;
        if (base[target + 272u] != 0u) {
          ctx.r3.u64 = 1u;
          return;
        }
      }
    }
    if (static_cast<int32_t>(LoadBE32(base + 0x837C3400u)) == 4) {
      ctx.r3.u64 = 1u;
      return;
    }
  }
  ctx.r3.u64 = 0u;
}

// sub_823F4758 (crackdown2_recomp.12.cpp:4606, 75L, 97 callers)
// State-machine transition: old->vtbl[28](), increment counter, new->vtbl[24]().
REX_HOOK_RAW(sub_823F4758) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_823F4758(ctx, base);
    return;
  }
  const uint32_t sm = LoadBE32(base + ctx.r3.u32 + 1288u);
  const uint32_t next = ctx.r4.u32;
  const uint32_t prev = LoadBE32(base + sm + 56u);
  if (next == prev) return;
  const uint32_t saved_r1 = ctx.r1.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  if (prev != 0u) {
    ctx.r3.u64 = prev;
    ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + prev) + 28u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  StoreBE32(base + sm + 56u, next);
  StoreBE32(base + sm + 60u, LoadBE32(base + sm + 60u) + 1u);
  ctx.r3.u64 = next;
  ctx.ctr.u64 = LoadBE32(base + LoadBE32(base + next) + 24u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r1.u32 = saved_r1;
}

// sub_82DB3770 (crackdown2_recomp.232.cpp:29533, 34L, 96 callers)
// If r4 == 0 return *(r3+24), else tail-call sub_8222B4E0(r3, r4, strlen(r4)).
REX_HOOK_RAW(sub_82DB3770) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82DB3770(ctx, base);
    return;
  }
  const uint32_t str = ctx.r4.u32;
  if (str == 0u) {
    ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 24u);
    return;
  }
  ctx.r5.u64 = PpcStrlen(base, str);
  REX_MUSTTAIL return sub_8222B4E0(ctx, base);
}

// sub_82C3DF38 (crackdown2_recomp.86.cpp:24472, 31L, 95 callers)
// Bounds-checked array access: arr[idx] when 0 <= idx < count, else 0.
REX_HOOK_RAW(sub_82C3DF38) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_82C3DF38(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + ctx.r4.u32 + 4u));
  if (idx < 0 || idx >= static_cast<int32_t>(LoadBE32(base + obj + 88u))) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + LoadBE32(base + obj + 92u) + (static_cast<uint32_t>(idx) << 2));
}

// sub_828B13F8 (crackdown2_recomp.38.cpp:16150, 44L, 95 callers)
// Global flag predicate checking 0x838016AC and 0x838016A4->bytes[460, 459].
REX_HOOK_RAW(sub_828B13F8) {
  if (!Wave13NativeHooksEnabled() || !base) {
    __imp__sub_828B13F8(ctx, base);
    return;
  }
  if (LoadBE32(base + 0x838016ACu) != 0u) {
    ctx.r3.u64 = 1u;
    return;
  }
  const uint32_t obj = LoadBE32(base + 0x838016A4u);
  if (obj != 0u && base[obj + 460u] != 0u && base[obj + 459u] == 0u) {
    ctx.r3.u64 = 1u;
    return;
  }
  ctx.r3.u64 = 0u;
}
