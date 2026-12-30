// crackdown2 - Native C++/AVX2 replacements for top hot guest leaf functions (Tier 4 Wave 4).
//
// Targets identified from WPR CPU profile (step5_profile.csv, total ~1.01M samples / ~4.0% of all
// user-mode CPU, ~14% of all guest sub_82 self-CPU):
//   - sub_82CBBC48 (385k): XAudio2 4-ch FDN reverb DSP inner loop (Householder -0.5, 4 LPFs)
//   - sub_82D2B1B0 (157k): XAudio2 Direct-Form-II biquad IIR filter loop
//   - sub_82D1FD98 (133k): XAudio2 gain / linear-ramp mix-add loop (AVX2 + FMA)
//   - sub_826615F0 (131k): Sphere-vs-frustum culling loop (native float / SSE)
//   - sub_826626A0 ( 94k): AABB center transform + dist_sq + dot product
//   - sub_82F1E480 ( 94k): PPC CRT memcpy (1,364 callers)
//   - sub_82F1E908 ( 16k): PPC alternate/small memcpy
//
// Wave 5 (identified from cd2_wave4_cpu.etl / wave4_profile_sym.csv):
//   - sub_82936FB8 (725k, 0.55% usr): zlib inflate_fast() Huffman + LZ77 decompressor
//   - sub_82D2F3D0 (XAudio2 Q16.16 linear PCM int16->float32 resampler, 166 SIMD ops)
//
// Wave 6 (identified from wave4_profile_sym.csv):
//   - sub_825F5510 (664k): Havok local-to-model + 3x4 skinning matrix palette builder
//   - sub_822DF040 (514k): Particle integrator + compaction loop (pure leaf)
//   - sub_822EF8A0 (229k): Havok hkQsTransform (quat + pos) -> 4x4 matrix batch (pure leaf)
//
// Wave 7 (identified from wave4_profile_sym.csv):
//   - sub_822EF6C8 (259k): Havok local-to-world 4x4 matrix hierarchy builder (fuses sub_822EF8A0)
//   - sub_82660FE0 (195k): AABB-vs-frustum planes culling test (pure leaf, SSE4.1 dp3)
//
// Wave 11 (top unhooked guest functions from wave9_profile_sym.csv; 21 funcs, 5.87% proc / 14.37% guest):
//   - sub_82668AF0 (621k, 1.08% proc): Render-pass draw submission & state setup loop
//   - sub_82D07280 (296k, 0.52% proc): Audio/timeline event & curve evaluator loop
//   - sub_827C3D30 (253k, 0.44% proc): Shader constant / binding dispatcher
//   - sub_8266EA48 (225k, 0.39% proc): Render state & shader-param packet decoder
//   - sub_8239EBA0 (200k, 0.35% proc): 4x4 matrix transform + rotation-to-quaternion
//   - sub_82361630 (159k, 0.28% proc): Virtual float comparator (vtbl[212])
//   - sub_827F55E8 (147k, 0.26% proc): Linked-list virtual for_each (vtbl[4])
//   - sub_82668630 (144k, 0.25% proc): Camera/visibility update & culling loop
//   - sub_8280A070 (134k, 0.23% proc): Unique-insert fixed-cap-500 list
//   - sub_82C3C830 (133k, 0.23% proc): Descending product comparator w/ sentinel
//   - sub_82B8CC00 (127k, 0.22% proc): View/camera 4x4 matrix fetch/transpose
//   - sub_82D04478 (116k, 0.20% proc): Piecewise curve evaluator
//   - sub_825370B8 (106k, 0.18% proc): Sphere-vs-6-frustum-planes test
//   - sub_8266F2D0 (100k, 0.17% proc): 25-DWORD visibility bitmask OR-accumulator
//   - sub_822924D8 ( 99k, 0.17% proc): 50-slot timer/effect update & distance check
//   - sub_82BB1AC8 ( 97k, 0.17% proc): Havok ray-vs-triangle intersection
//   - sub_827BE6D0 ( 93k, 0.16% proc): Push transposed view matrix to VS const 8
//   - sub_82C3C550 ( 93k, 0.16% proc): Singleton lazy getter (0x832D5074)
//   - sub_82661098 ( 77k, 0.14% proc): Visible-list append & transformed AABB center
//   - sub_8220E810 ( 74k, 0.13% proc): Object matrix scale-basis transform
//   - sub_82B8A7E0 ( 69k, 0.12% proc): Matrix 4x3 transpose into 0x832BEA20
//
// Set CD2_NO_CPU_PERF_HOOKS=1 to fall back to recompiled PPC implementations for A/B testing.

#include "generated/default/crackdown2_init.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>

#include <rex/ppc/hook.h>

namespace {

inline bool NativeCpuHooksEnabled() {
  static const bool enabled = []() {
#if defined(_WIN32)
    char* v = nullptr;
    size_t len = 0;
    if (_dupenv_s(&v, &len, "CD2_NO_CPU_PERF_HOOKS") == 0 && v) {
      const bool disable = (v[0] != '\0' && v[0] != '0');
      std::free(v);
      return !disable;
    }
    return true;
#else
    const char* v = std::getenv("CD2_NO_CPU_PERF_HOOKS");
    return !(v && v[0] != '\0' && v[0] != '0');
#endif
  }();
  return enabled;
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

inline float LoadBEF32(const uint8_t* p) {
  return std::bit_cast<float>(LoadBE32(p));
}

inline void StoreBEF32(uint8_t* p, float v) {
  StoreBE32(p, std::bit_cast<uint32_t>(v));
}

inline uint16_t LoadBE16(const uint8_t* p) {
  uint16_t raw = 0;
  std::memcpy(&raw, p, 2);
  return _byteswap_ushort(raw);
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

inline __m128i ByteSwap32Mask() {
  return _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
}

inline __m128 LoadVec4BEUnaligned(const uint8_t* p) {
  return _mm_castsi128_ps(
      _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)), ByteSwap32Mask()));
}

inline void StoreVec4BEUnaligned(uint8_t* p, __m128 v) {
  _mm_storeu_si128(reinterpret_cast<__m128i*>(p),
                   _mm_shuffle_epi8(_mm_castps_si128(v), ByteSwap32Mask()));
}

inline __m128 Cross3(__m128 a, __m128 b) {
  const __m128 a_yzx = _mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 0, 2, 1));
  const __m128 b_zxy = _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 1, 0, 2));
  const __m128 a_zxy = _mm_shuffle_ps(a, a, _MM_SHUFFLE(3, 1, 0, 2));
  const __m128 b_yzx = _mm_shuffle_ps(b, b, _MM_SHUFFLE(3, 0, 2, 1));
  return _mm_sub_ps(_mm_mul_ps(a_yzx, b_zxy), _mm_mul_ps(a_zxy, b_yzx));
}

inline float Dot3(__m128 a, __m128 b) {
  return _mm_cvtss_f32(_mm_dp_ps(a, b, 0x71));
}

inline void Transpose4x4Raw(const uint8_t* src, uint8_t* dst, int rows_out) {
  __m128 r0 = _mm_loadu_ps(reinterpret_cast<const float*>(src + 0));
  __m128 r1 = _mm_loadu_ps(reinterpret_cast<const float*>(src + 16));
  __m128 r2 = _mm_loadu_ps(reinterpret_cast<const float*>(src + 32));
  __m128 r3 = _mm_loadu_ps(reinterpret_cast<const float*>(src + 48));
  _MM_TRANSPOSE4_PS(r0, r1, r2, r3);
  _mm_storeu_ps(reinterpret_cast<float*>(dst + 0), r0);
  _mm_storeu_ps(reinterpret_cast<float*>(dst + 16), r1);
  _mm_storeu_ps(reinterpret_cast<float*>(dst + 32), r2);
  if (rows_out == 4) {
    _mm_storeu_ps(reinterpret_cast<float*>(dst + 48), r3);
  }
}

inline void HavokProfilePush(PPCContext& ctx, uint8_t* base, uint32_t tag_va) {
  const uint32_t tls = LoadBE32(base + ctx.r13.u32);
  const uint32_t cur_va = tls + 12u;
  const uint32_t end_va = tls + 16u;
  const uint32_t cur = LoadBE32(base + cur_va);
  const uint32_t end = LoadBE32(base + end_va);
  if (cur < end) {
    StoreBE32(base + cur + 0u, tag_va);
    StoreBE32(base + cur + 4u, static_cast<uint32_t>(REX_QUERY_TIMEBASE()));
    const uint32_t p = LoadBE32(base + 0x83083B68u);
    const uint64_t val = LoadBE64(base + p);
    StoreBE32(base + cur + 8u, static_cast<uint32_t>(val >> 32));
    StoreBE32(base + cur_va, cur + 12u);
  }
}

inline void FetchViewMatrixRaw(PPCContext& ctx, uint8_t* base, uint32_t out_va) {
  const int32_t mode = static_cast<int32_t>(LoadBE32(base + 0x832BD698u));
  if (mode == 3) {
    std::memcpy(base + out_va, base + 0x832BEA20u, 64u);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t tmp_va = saved_r1 - 80u;
  ctx.r1.u32 = saved_r1 - 160u;
  ctx.r3.u64 = tmp_va;
  ctx.r4.u64 = LoadBE32(base + 0x832BD69Cu);
  sub_82B8B6E0(ctx, base);
  Transpose4x4Raw(base + (tmp_va & ~0xFu), base + out_va, 4);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

inline uint32_t EnsureSingleton832D5074(PPCContext& ctx, uint8_t* base) {
  uint32_t ptr = LoadBE32(base + 0x832D5074u);
  if (ptr != 0u) return ptr;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.s64 = 84;
  sub_82403B10(ctx, base);
  if (ctx.r3.u32 != 0u) {
    sub_82280230(ctx, base);
    ptr = ctx.r3.u32;
  } else {
    ptr = 0u;
  }
  StoreBE32(base + 0x832D5074u, ptr);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
  return ptr;
}

inline float EvalCurve82D04478(PPCContext& ctx, uint8_t* base, uint32_t curve_va, float t) {
  const uint32_t keys_va = LoadBE32(base + curve_va + 0u);
  const uint32_t count = LoadBE32(base + curve_va + 4u);
  float res = 0.0f;
  if (keys_va == 0u || count == 0u) {
    res = LoadBEF32(base + ctx.r1.u32 - 32u);
  } else if (count == 1u) {
    res = LoadBEF32(base + keys_va + 4u);
  } else {
    bool resolved = false;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t k_va = keys_va + i * 12u;
      const float kt = LoadBEF32(base + k_va + 0u);
      if (!(t > kt)) {
        res = LoadBEF32(base + k_va + 4u);
        resolved = true;
        break;
      }
      if (i + 1u < count) {
        const float next_kt = LoadBEF32(base + k_va + 12u);
        if (t < next_kt) {
          const int32_t mode = static_cast<int32_t>(LoadBE32(base + k_va + 8u));
          if (mode == 4) {
            const float v0 = LoadBEF32(base + k_va + 4u);
            const float v1 = LoadBEF32(base + k_va + 16u);
            const float u = (t - kt) / (next_kt - kt);
            res = std::fmaf(u, v1 - v0, v0);
          } else if (mode == 9) {
            res = LoadBEF32(base + k_va + 4u);
          } else {
            const uint32_t saved_r1 = ctx.r1.u32;
            const uint64_t saved_lr = ctx.lr;
            ctx.r1.u32 = saved_r1 - 112u;
            ctx.r3.u64 = 0x832E1320u;
            ctx.r7.u64 = static_cast<uint32_t>(mode);
            ctx.f1.f64 = static_cast<double>(static_cast<float>((t - kt) / (next_kt - kt)));
            ctx.f2.f64 = static_cast<double>(LoadBEF32(base + k_va + 4u));
            ctx.f3.f64 = static_cast<double>(LoadBEF32(base + k_va + 16u));
            sub_82CDAB00(ctx, base);
            res = static_cast<float>(ctx.f1.f64);
            ctx.r1.u32 = saved_r1;
            ctx.lr = saved_lr;
          }
          resolved = true;
          break;
        }
      } else {
        res = LoadBEF32(base + k_va + 4u);
        resolved = true;
        break;
      }
    }
    if (!resolved) {
      res = LoadBEF32(base + ctx.r1.u32 - 32u);
    }
  }

  const int32_t tail_mode = static_cast<int32_t>(LoadBE32(base + curve_va + 8u));
  if (tail_mode == 1) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = LoadBE32(base + 0x832E1320u + 20u);
    ctx.f1.f64 = static_cast<double>(res);
    sub_82CD9FE0(ctx, base);
    res = static_cast<float>(ctx.f1.f64);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  } else if (tail_mode == 2) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = LoadBE32(base + 0x832E1320u + 24u);
    ctx.f1.f64 = static_cast<double>(res);
    sub_82CDA2D0(ctx, base);
    res = static_cast<float>(ctx.f1.f64);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  }
  return res;
}

inline void AppendVisibleEntry82661098(uint8_t* base, uint32_t obj_va) {
  constexpr uint32_t kArrBase = 0x83764B90u;
  const uint32_t idx = LoadBE32(base + kArrBase - 1852u);
  const uint32_t entry_va = kArrBase + idx * 32u;
  const uint32_t slot = LoadBE32(base + 0x8309CF28u);
  const uint32_t sub_va = obj_va + slot * 800u;
  const uint32_t child_va = (base[sub_va + 201u] != 0u) ? (sub_va + 128u) : 0u;
  const uint32_t aabb_va = LoadBE32(base + sub_va + 228u);
  const uint32_t kind = LoadBE32(base + obj_va + 16u);
  StoreBE32(base + entry_va + 20u, obj_va);
  StoreBE32(base + entry_va + 24u, child_va);
  StoreBE32(base + entry_va + 28u, kind);
  if (child_va == 0u || base[sub_va + 216u] == 0u) return;

  const float inv255 = LoadBEF32(base + 0x820E62C0u);
  const float zero = LoadBEF32(base + 0x820F7680u);
  if (static_cast<float>(base[child_va + 78u]) * inv255 == zero &&
      static_cast<float>(base[child_va + 79u]) * inv255 == zero) {
    return;
  }

  const float half = LoadBEF32(base + 0x820EAA48u);
  const __m128 a0 = LoadVec4BEUnaligned(base + (aabb_va & ~0xFu));
  const __m128 a1 = LoadVec4BEUnaligned(base + ((aabb_va + 16u) & ~0xFu));
  __m128 center = _mm_mul_ps(_mm_add_ps(a1, a0), _mm_set1_ps(half));
  const __m128 diff = _mm_sub_ps(center, a0);
  const float dist = std::sqrt(Dot3(diff, diff));
  StoreBEF32(base + entry_va + 16u, (base[obj_va + 66u] != 0u) ? LoadBEF32(base + 0x820F9468u) : -dist);

  if (kind != 1u) {
    const __m128 m0 = LoadVec4BEUnaligned(base + (child_va & ~0xFu));
    const __m128 m1 = LoadVec4BEUnaligned(base + ((child_va + 16u) & ~0xFu));
    const __m128 m2 = LoadVec4BEUnaligned(base + ((child_va + 32u) & ~0xFu));
    const __m128 m3 = LoadVec4BEUnaligned(base + ((child_va + 48u) & ~0xFu));
    const __m128 x = _mm_shuffle_ps(center, center, _MM_SHUFFLE(0, 0, 0, 0));
    const __m128 y = _mm_shuffle_ps(center, center, _MM_SHUFFLE(1, 1, 1, 1));
    const __m128 z = _mm_shuffle_ps(center, center, _MM_SHUFFLE(2, 2, 2, 2));
    center = _mm_add_ps(_mm_mul_ps(x, m0),
                        _mm_add_ps(_mm_mul_ps(y, m1),
                                   _mm_add_ps(_mm_mul_ps(z, m2), m3)));
  }
  StoreVec4BEUnaligned(base + (entry_va & ~0xFu), center);
  StoreBE32(base + kArrBase - 1852u, idx + 1u);
}

inline __m256 SwapBEVec8(__m256 v, __m256i swap) {
  return _mm256_castsi256_ps(_mm256_shuffle_epi8(_mm256_castps_si256(v), swap));
}

}  // namespace

// ----------------------------------------------------------------------------
// sub_82F1E480 / sub_82F1E908: PPC CRT memcpy
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82F1E480) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82F1E480(ctx, base);
    return;
  }
  const uint32_t len = ctx.r5.u32;
  if (len != 0u) {
    std::memmove(base + ctx.r3.u32, base + ctx.r4.u32, len);
  }
}

REX_HOOK_RAW(sub_82F1E908) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82F1E908(ctx, base);
    return;
  }
  const uint32_t len = ctx.r5.u32;
  if (len != 0u) {
    std::memmove(base + ctx.r3.u32, base + ctx.r4.u32, len);
  }
}

// ----------------------------------------------------------------------------
// sub_82D2B1B0: XAudio2 Direct-Form-II biquad IIR filter (in-place)
//   r3 = state[4] (x1, x2, y1, y2)
//   r4 = coeffs[4] (c0, c1, c2, c3)
//   r5 = float** io_ptr (updated in place)
//   r6 = sample_count
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82D2B1B0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82D2B1B0(ctx, base);
    return;
  }
  uint8_t* state_p = base + ctx.r3.u32;
  const uint8_t* coef_p = base + ctx.r4.u32;
  const uint32_t n = ctx.r6.u32;

  float x1 = LoadBEF32(state_p + 0);
  float x2 = LoadBEF32(state_p + 4);
  float y1 = LoadBEF32(state_p + 8);
  float y2 = LoadBEF32(state_p + 12);

  if (n != 0u) {
    const float c0 = LoadBEF32(coef_p + 0);
    const float c1 = LoadBEF32(coef_p + 4);
    const float c2 = LoadBEF32(coef_p + 8);
    const float c3 = LoadBEF32(coef_p + 12);
    const uint32_t buf_va = LoadBE32(base + ctx.r5.u32);
    uint8_t* p = base + buf_va;
    for (uint32_t i = 0; i < n; ++i) {
      const float x0 = LoadBEF32(p);
      const float f6 = c1 * x1;
      const float f5 = x0 + x2;
      x2 = x1;
      x1 = x0;
      const float f3 = std::fmaf(f5, c0, f6);
      const float f2 = std::fmaf(y2, c3, f3);
      y2 = y1;
      y1 = std::fmaf(c2, y1, f2);
      StoreBEF32(p, y1);
      p += 4;
    }
    StoreBE32(base + ctx.r5.u32, buf_va + n * 4u);
  }

  StoreBEF32(state_p + 0, x1);
  StoreBEF32(state_p + 4, x2);
  StoreBEF32(state_p + 8, y1);
  StoreBEF32(state_p + 12, y2);
}

// ----------------------------------------------------------------------------
// sub_82CBBC48: XAudio2 4-channel FDN reverb DSP inner loop
//   r3 = reverb delay/filter struct
//   r4 = mono float* in
//   r5, r6, r7 = float* out0, out1, out2 (accumulated into)
//   r8 = sample_count
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82CBBC48) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82CBBC48(ctx, base);
    return;
  }
  uint8_t* st = base + ctx.r3.u32;
  uint32_t pos0 = LoadBE32(st + 8);
  uint32_t pos1 = LoadBE32(st + 20);
  uint32_t pos2 = LoadBE32(st + 32);
  uint32_t pos3 = LoadBE32(st + 44);

  float y0 = LoadBEF32(st + 48);
  float y1 = LoadBEF32(st + 60);
  float y2 = LoadBEF32(st + 72);
  float y3 = LoadBEF32(st + 84);

  const uint32_t n = ctx.r8.u32;
  if (n != 0u) {
    const uint32_t max0 = LoadBE32(st + 0);
    const uint32_t max1 = LoadBE32(st + 12);
    const uint32_t max2 = LoadBE32(st + 24);
    const uint32_t max3 = LoadBE32(st + 36);
    uint8_t* buf0 = base + LoadBE32(st + 4);
    uint8_t* buf1 = base + LoadBE32(st + 16);
    uint8_t* buf2 = base + LoadBE32(st + 28);
    uint8_t* buf3 = base + LoadBE32(st + 40);

    const float a0 = LoadBEF32(st + 52);
    const float b0 = LoadBEF32(st + 56);
    const float a1 = LoadBEF32(st + 64);
    const float b1 = LoadBEF32(st + 68);
    const float a2 = LoadBEF32(st + 76);
    const float b2 = LoadBEF32(st + 80);
    const float a3 = LoadBEF32(st + 88);
    const float b3 = LoadBEF32(st + 92);

    const uint8_t* in_p = base + ctx.r4.u32;
    uint8_t* o0_p = base + ctx.r5.u32;
    uint8_t* o1_p = base + ctx.r6.u32;
    uint8_t* o2_p = base + ctx.r7.u32;

    const __m128 a_v = _mm_setr_ps(a0, a1, a2, a3);
    const __m128 neg_b_v = _mm_setr_ps(-b0, -b1, -b2, -b3);
    __m128 y_v = _mm_setr_ps(y0, y1, y2, y3);

    for (uint32_t i = 0; i < n; ++i) {
      uint8_t* p0 = buf0 + pos0 * 4u;
      uint8_t* p1 = buf1 + pos1 * 4u;
      uint8_t* p2 = buf2 + pos2 * 4u;
      uint8_t* p3 = buf3 + pos3 * 4u;
      const __m128 d_v = _mm_setr_ps(LoadBEF32(p0), LoadBEF32(p1), LoadBEF32(p2), LoadBEF32(p3));
      y_v = _mm_fmadd_ps(a_v, d_v, _mm_mul_ps(neg_b_v, y_v));
      const float ty0 = _mm_cvtss_f32(y_v);
      const float ty1 = _mm_cvtss_f32(_mm_shuffle_ps(y_v, y_v, _MM_SHUFFLE(1, 1, 1, 1)));
      const float ty2 = _mm_cvtss_f32(_mm_shuffle_ps(y_v, y_v, _MM_SHUFFLE(2, 2, 2, 2)));
      const float ty3 = _mm_cvtss_f32(_mm_shuffle_ps(y_v, y_v, _MM_SHUFFLE(3, 3, 3, 3)));

      const float in_s = LoadBEF32(in_p);
      const float o0 = LoadBEF32(o0_p);
      const float o1 = LoadBEF32(o1_p);
      const float o2 = LoadBEF32(o2_p);

      const float s32 = ty3 + ty2;
      const float d01 = ty0 - ty1;
      const float s10 = ty1 + ty0;
      const float s321 = s32 + ty1;
      const float d01p2 = d01 + ty2;
      const float s10m2 = s10 - ty2;
      const float d01m2 = d01 - ty2;
      const float sum = s321 + ty0;

      StoreBEF32(o0_p, (d01p2 - ty3) + o0);
      StoreBEF32(o1_p, (s10m2 - ty3) + o1);
      StoreBEF32(o2_p, (d01m2 + ty3) + o2);

      const float h = sum * -0.5f;
      StoreBEF32(p0, (ty1 + h) + in_s);
      StoreBEF32(p1, (ty2 + h) + in_s);
      StoreBEF32(p2, (ty3 + h) + in_s);
      StoreBEF32(p3, (ty0 + h) + in_s);

      pos0 = (pos0 + 1u == max0) ? 0u : (pos0 + 1u);
      pos1 = (pos1 + 1u == max1) ? 0u : (pos1 + 1u);
      pos2 = (pos2 + 1u == max2) ? 0u : (pos2 + 1u);
      pos3 = (pos3 + 1u == max3) ? 0u : (pos3 + 1u);

      in_p += 4;
      o0_p += 4;
      o1_p += 4;
      o2_p += 4;
    }
    y0 = _mm_cvtss_f32(y_v);
    y1 = _mm_cvtss_f32(_mm_shuffle_ps(y_v, y_v, _MM_SHUFFLE(1, 1, 1, 1)));
    y2 = _mm_cvtss_f32(_mm_shuffle_ps(y_v, y_v, _MM_SHUFFLE(2, 2, 2, 2)));
    y3 = _mm_cvtss_f32(_mm_shuffle_ps(y_v, y_v, _MM_SHUFFLE(3, 3, 3, 3)));
  }

  StoreBE32(st + 8, pos0);
  StoreBE32(st + 20, pos1);
  StoreBE32(st + 32, pos2);
  StoreBE32(st + 44, pos3);

  // Flush denormals identically to guest constant 0x219392EF (~1e-18f).
  const float kAntiDenorm = std::bit_cast<float>(0x219392EFu);
  StoreBEF32(st + 48, (y0 + kAntiDenorm) - kAntiDenorm);
  StoreBEF32(st + 60, (y1 + kAntiDenorm) - kAntiDenorm);
  StoreBEF32(st + 72, (y2 + kAntiDenorm) - kAntiDenorm);
  StoreBEF32(st + 84, (y3 + kAntiDenorm) - kAntiDenorm);
}

// ----------------------------------------------------------------------------
// sub_82D1FD98: XAudio2 gain / linear-ramp mix-add (AVX2 + FMA)
//   r3 = desc (u16 sample_count at +8)
//   r4 = const float* src (16-float aligned chunks)
//   r5 = float* dst (accumulated into)
//   f1 = start gain
//   f2 = per-sample gain step
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82D1FD98) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82D1FD98(ctx, base);
    return;
  }
  const uint32_t sample_count = LoadBE16(base + ctx.r3.u32 + 8u);
  const float gain = static_cast<float>(ctx.f1.f64);
  const float step = static_cast<float>(ctx.f2.f64);

  if (step == 0.0f && gain == 0.0f) return;

  const uint32_t chunks16 = (sample_count == 0u) ? 1u : ((sample_count + 15u) >> 4);
  const uint8_t* src = base + ctx.r4.u32;
  uint8_t* dst = base + ctx.r5.u32;
  const __m256i swap = _mm256_setr_epi8(
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);

  if (step == 0.0f) {
    const __m256 vg = _mm256_set1_ps(gain);
    for (uint32_t i = 0; i < chunks16; ++i) {
      const __m256 s0 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(src)), swap);
      const __m256 d0 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(dst)), swap);
      const __m256 s1 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(src + 32)), swap);
      const __m256 d1 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(dst + 32)), swap);
      const __m256 r0 = _mm256_fmadd_ps(s0, vg, d0);
      const __m256 r1 = _mm256_fmadd_ps(s1, vg, d1);
      _mm256_storeu_ps(reinterpret_cast<float*>(dst), SwapBEVec8(r0, swap));
      _mm256_storeu_ps(reinterpret_cast<float*>(dst + 32), SwapBEVec8(r1, swap));
      src += 64;
      dst += 64;
    }
  } else {
    __m256 vg0 = _mm256_setr_ps(
        gain, gain + step, std::fmaf(step, 2.0f, gain), std::fmaf(step, 3.0f, gain),
        std::fmaf(step, 4.0f, gain), std::fmaf(step, 5.0f, gain),
        std::fmaf(step, 6.0f, gain), std::fmaf(step, 7.0f, gain));
    const __m256 vstep8 = _mm256_set1_ps(step * 8.0f);
    const __m256 vstep16 = _mm256_set1_ps(step * 16.0f);
    __m256 vg1 = _mm256_add_ps(vg0, vstep8);
    for (uint32_t i = 0; i < chunks16; ++i) {
      const __m256 s0 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(src)), swap);
      const __m256 d0 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(dst)), swap);
      const __m256 s1 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(src + 32)), swap);
      const __m256 d1 = SwapBEVec8(_mm256_loadu_ps(reinterpret_cast<const float*>(dst + 32)), swap);
      const __m256 r0 = _mm256_fmadd_ps(s0, vg0, d0);
      const __m256 r1 = _mm256_fmadd_ps(s1, vg1, d1);
      _mm256_storeu_ps(reinterpret_cast<float*>(dst), SwapBEVec8(r0, swap));
      _mm256_storeu_ps(reinterpret_cast<float*>(dst + 32), SwapBEVec8(r1, swap));
      vg0 = _mm256_add_ps(vg0, vstep16);
      vg1 = _mm256_add_ps(vg1, vstep16);
      src += 64;
      dst += 64;
    }
  }
}

// ----------------------------------------------------------------------------
// sub_826626A0: AABB center transform + dist_sq + dot(delta, dir)
//   r3 = node struct (+16 flags, +88 out dist_sq, +92 out dot)
//   r4 = float3* ref_pos
//   r5 = float3* dir
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_826626A0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_826626A0(ctx, base);
    return;
  }
  const uint32_t idx = LoadBE32(base + 0x8309CF28u);
  const uint32_t sub = ctx.r3.u32 + idx * 800u;
  uint8_t* node = base + ctx.r3.u32;
  if (base[sub + 201u] == 0u || sub + 128u == 0u) {
    StoreBEF32(node + 88, 10000000000.0f);
    StoreBEF32(node + 92, 10000000.0f);
    return;
  }

  const uint32_t aabb_va = LoadBE32(base + sub + 228u);
  const uint8_t* aabb = base + aabb_va;
  float cx = (LoadBEF32(aabb + 0) + LoadBEF32(aabb + 16)) * 0.5f;
  float cy = (LoadBEF32(aabb + 4) + LoadBEF32(aabb + 20)) * 0.5f;
  float cz = (LoadBEF32(aabb + 8) + LoadBEF32(aabb + 24)) * 0.5f;

  if (LoadBE32(node + 16) != 1u) {
    const uint8_t* m = base + sub + 128u;
    const float tx = std::fmaf(cx, LoadBEF32(m + 0),
                               std::fmaf(cy, LoadBEF32(m + 16),
                                         std::fmaf(cz, LoadBEF32(m + 32), LoadBEF32(m + 48))));
    const float ty = std::fmaf(cx, LoadBEF32(m + 4),
                               std::fmaf(cy, LoadBEF32(m + 20),
                                         std::fmaf(cz, LoadBEF32(m + 36), LoadBEF32(m + 52))));
    const float tz = std::fmaf(cx, LoadBEF32(m + 8),
                               std::fmaf(cy, LoadBEF32(m + 24),
                                         std::fmaf(cz, LoadBEF32(m + 40), LoadBEF32(m + 56))));
    cx = tx;
    cy = ty;
    cz = tz;
  }

  const uint8_t* ref_p = base + ctx.r4.u32;
  const uint8_t* dir_p = base + ctx.r5.u32;
  const float dx = LoadBEF32(ref_p + 0) - cx;
  const float dy = LoadBEF32(ref_p + 4) - cy;
  const float dz = LoadBEF32(ref_p + 8) - cz;
  StoreBEF32(node + 88, dx * dx + dy * dy + dz * dz);
  StoreBEF32(node + 92, dx * LoadBEF32(dir_p + 0) + dy * LoadBEF32(dir_p + 4) +
                            dz * LoadBEF32(dir_p + 8));
}

// ----------------------------------------------------------------------------
// sub_826615F0: Sphere-vs-frustum culling loop
//   r3 = cull pass type
//   r4 = uint32_t** out_list_cursor
//   r5 = optional type-filter table ptr (may be 0)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_826615F0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_826615F0(ctx, base);
    return;
  }
  const int32_t num_planes = static_cast<int32_t>(LoadBE32(base + 0x83800CB4u));
  if (num_planes <= 0 || num_planes > 16) {
    __imp__sub_826615F0(ctx, base);
    return;
  }
  const uint32_t arr_base = 0x83764B90u;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + arr_base - 1852u));
  if (count <= 0) return;

  const uint8_t enable_cull = base[0x8309C02Du];
  const uint32_t pass_type = ctx.r3.u32;
  const uint32_t out_cursor_va = ctx.r4.u32;
  const uint32_t filter_tbl_va = ctx.r5.u32;

  if (enable_cull == 0u) {
    uint32_t entry_va = arr_base + 20u;
    for (int32_t i = 0; i < count; ++i, entry_va += 32u) {
      const uint32_t obj_va = LoadBE32(base + entry_va);
      const uint32_t info_va = LoadBE32(base + entry_va + 4u);
      base[obj_va + 15u] = 0u;
      const uint32_t out_p = LoadBE32(base + out_cursor_va);
      if (out_p != 0u) StoreBE32(base + out_p, obj_va);
      StoreBE32(base + out_cursor_va, out_p + 4u);
      const uint32_t nsub = base[info_va + 73u];
      uint32_t sub_ptr_va = info_va + 280u;
      for (uint32_t j = 0; j < nsub; ++j, sub_ptr_va += 4u) {
        const uint32_t s_va = LoadBE32(base + sub_ptr_va);
        const uint16_t flags = LoadBE16(base + s_va + 92u);
        const uint16_t cleared = flags & 0xFFFEu;
        base[s_va + 92u] = static_cast<uint8_t>(cleared >> 8);
        base[s_va + 93u] = static_cast<uint8_t>(cleared & 0xFFu);
      }
    }
    return;
  }

  // Preload big-endian frustum planes into host float4 registers once for the whole batch.
  struct Plane4 {
    float x, y, z, w;
  };
  Plane4 planes[16];
  const uint8_t* plane_src = base + 0x8383F400u;
  for (int32_t p = 0; p < num_planes; ++p) {
    planes[p].x = LoadBEF32(plane_src + p * 16 + 0);
    planes[p].y = LoadBEF32(plane_src + p * 16 + 4);
    planes[p].z = LoadBEF32(plane_src + p * 16 + 8);
    planes[p].w = LoadBEF32(plane_src + p * 16 + 12);
  }
  const int32_t num_pgroups = num_planes >> 2;
  const int32_t ptail_start = num_pgroups << 2;
  __m128 p_soa_x[4], p_soa_y[4], p_soa_z[4], p_soa_w[4];
  for (int32_t g = 0; g < num_pgroups; ++g) {
    const int32_t b = g << 2;
    p_soa_x[g] = _mm_setr_ps(planes[b].x, planes[b + 1].x, planes[b + 2].x, planes[b + 3].x);
    p_soa_y[g] = _mm_setr_ps(planes[b].y, planes[b + 1].y, planes[b + 2].y, planes[b + 3].y);
    p_soa_z[g] = _mm_setr_ps(planes[b].z, planes[b + 1].z, planes[b + 2].z, planes[b + 3].z);
    p_soa_w[g] = _mm_setr_ps(planes[b].w, planes[b + 1].w, planes[b + 2].w, planes[b + 3].w);
  }

  const float dist_scale = LoadBEF32(base + 0x8309D02Cu);
  const float max_type3_dist = LoadBEF32(base + 0x832B6D30u);
  const float max_radius_dist = LoadBEF32(base + 0x820F9294u);  // -30.0f

  uint32_t out_p = LoadBE32(base + out_cursor_va);
  const uint8_t* entry = base + arr_base;
  for (int32_t i = 0; i < count; ++i, entry += 32) {
    const uint32_t obj_va = LoadBE32(entry + 20);
    const uint32_t flag_ptr = LoadBE32(entry + 24);
    const uint32_t type = LoadBE32(entry + 28);
    uint8_t* obj = base + obj_va;
    obj[15] = 1u;
    if (flag_ptr == 0u) continue;

    const float radius = LoadBEF32(entry + 16);
    if (type != 1u) {
      const float f92 = LoadBEF32(obj + 92);
      if (-(radius + f92) <= max_radius_dist) continue;
    }
    if (filter_tbl_va != 0u && base[filter_tbl_va + type + 1u] == 0u) continue;
    if (type == 3u && obj[64] != 0u) {
      if (pass_type == 3u) continue;
      const float f92 = LoadBEF32(obj + 92);
      if (-(f92 * dist_scale) > max_type3_dist) continue;
    }

    bool visible = true;
    if (obj[65] == 0u) {
      const float px = LoadBEF32(entry + 0);
      const float py = LoadBEF32(entry + 4);
      const float pz = LoadBEF32(entry + 8);
      float min_dot;
      if (num_pgroups > 0) {
        const __m128 vx = _mm_set1_ps(px);
        const __m128 vy = _mm_set1_ps(py);
        const __m128 vz = _mm_set1_ps(pz);
        __m128 dmin = _mm_add_ps(
            _mm_add_ps(_mm_mul_ps(vx, p_soa_x[0]), _mm_mul_ps(vy, p_soa_y[0])),
            _mm_add_ps(_mm_mul_ps(vz, p_soa_z[0]), p_soa_w[0]));
        for (int32_t g = 1; g < num_pgroups; ++g) {
          const __m128 d = _mm_add_ps(
              _mm_add_ps(_mm_mul_ps(vx, p_soa_x[g]), _mm_mul_ps(vy, p_soa_y[g])),
              _mm_add_ps(_mm_mul_ps(vz, p_soa_z[g]), p_soa_w[g]));
          dmin = _mm_min_ps(dmin, d);
        }
        const __m128 m1 = _mm_min_ps(dmin, _mm_shuffle_ps(dmin, dmin, _MM_SHUFFLE(1, 0, 3, 2)));
        const __m128 m2 = _mm_min_ps(m1, _mm_shuffle_ps(m1, m1, _MM_SHUFFLE(2, 3, 0, 1)));
        min_dot = _mm_cvtss_f32(m2);
      } else {
        min_dot = px * planes[0].x + py * planes[0].y + pz * planes[0].z + planes[0].w;
      }
      for (int32_t p = (num_pgroups > 0) ? ptail_start : 1; p < num_planes; ++p) {
        const float d = px * planes[p].x + py * planes[p].y + pz * planes[p].z + planes[p].w;
        min_dot = std::min(min_dot, d);
      }
      visible = !(radius >= min_dot);
    }

    if (visible) {
      if (out_p != 0u) StoreBE32(base + out_p, obj_va);
      obj[15] = 0u;
      out_p += 4u;
    }
  }
  StoreBE32(base + out_cursor_va, out_p);
}

// ----------------------------------------------------------------------------
// sub_82936FB8: zlib inflate_fast(z_stream* strm, unsigned start)
//   r3 = z_stream* (+0 next_in, +4 avail_in, +12 next_out, +16 avail_out, +24 msg, +28 state)
//   r4 = start (initial avail_out)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82936FB8) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82936FB8(ctx, base);
    return;
  }
  uint8_t* strm = base + ctx.r3.u32;
  const uint32_t state_va = LoadBE32(strm + 28);
  const uint32_t avail_in = LoadBE32(strm + 4);
  const uint32_t avail_out = LoadBE32(strm + 16);
  if (state_va == 0u || avail_in < 6u || avail_out < 258u) {
    __imp__sub_82936FB8(ctx, base);
    return;
  }
  uint8_t* state = base + state_va;
  const uint32_t lcode_va = LoadBE32(state + 76);
  const uint32_t dcode_va = LoadBE32(state + 80);
  const uint32_t lenbits = LoadBE32(state + 84);
  const uint32_t distbits = LoadBE32(state + 88);
  if (lcode_va == 0u || dcode_va == 0u || lenbits > 15u || distbits > 15u) {
    __imp__sub_82936FB8(ctx, base);
    return;
  }

  uint32_t in_va = LoadBE32(strm + 0);
  const uint32_t last_va = in_va + (avail_in - 5u);
  uint32_t out_va = LoadBE32(strm + 12);
  const uint32_t beg_va = out_va - (ctx.r4.u32 - avail_out);
  const uint32_t end_va = out_va + (avail_out - 257u);

  const uint32_t wsize = LoadBE32(state + 40);
  const uint32_t whave = LoadBE32(state + 44);
  const uint32_t wnext = LoadBE32(state + 48);
  const uint32_t window_va = LoadBE32(state + 52);
  uint64_t hold = LoadBE32(state + 56);
  uint32_t bits = LoadBE32(state + 60);

  const uint32_t lmask = (1u << lenbits) - 1u;
  const uint32_t dmask = (1u << distbits) - 1u;
  const uint8_t* lcode = base + lcode_va;
  const uint8_t* dcode = base + dcode_va;
  const uint8_t* window = base + window_va;

  // Match exact guest error string addresses (recomp.245.cpp:16667-16695).
  constexpr uint32_t kErrDistTooFar = 0x8201DA08u;
  constexpr uint32_t kErrDistCode = 0x8201D9F0u;
  constexpr uint32_t kErrLitLenCode = 0x8201D9D4u;

  auto LoadCode = [](const uint8_t* tbl, uint32_t idx, uint8_t& op, uint8_t& cbits, uint16_t& val) {
    const uint8_t* p = tbl + idx * 4u;
    op = p[0];
    cbits = p[1];
    val = static_cast<uint16_t>((static_cast<uint16_t>(p[2]) << 8) | p[3]);
  };

  do {
    if (bits < 15u) {
      // Loop condition guarantees in_va < last_va (>= 6 unread bytes available).
      uint32_t chunk;
      std::memcpy(&chunk, base + in_va, 4u);
      hold |= static_cast<uint64_t>(chunk) << bits;
      in_va += 4u;
      bits += 32u;
    }
    uint8_t op = 0, cbits = 0;
    uint16_t val = 0;
    LoadCode(lcode, hold & lmask, op, cbits, val);
    for (;;) {
      hold >>= cbits;
      bits -= cbits;
      if (op == 0u) {
        base[out_va++] = static_cast<uint8_t>(val);
        break;
      }
      if (op & 16u) {
        uint32_t len = val;
        const uint32_t extra = op & 15u;
        if (extra != 0u) {
          if (bits < extra) {
            hold += static_cast<uint32_t>(base[in_va++]) << bits;
            bits += 8u;
          }
          len += hold & ((1u << extra) - 1u);
          hold >>= extra;
          bits -= extra;
        }
        if (bits < 15u) {
          hold += static_cast<uint32_t>(base[in_va++]) << bits;
          bits += 8u;
          hold += static_cast<uint32_t>(base[in_va++]) << bits;
          bits += 8u;
        }
        LoadCode(dcode, hold & dmask, op, cbits, val);
        for (;;) {
          hold >>= cbits;
          bits -= cbits;
          if (op & 16u) {
            uint32_t dist = val;
            const uint32_t dextra = op & 15u;
            if (bits < dextra) {
              hold += static_cast<uint32_t>(base[in_va++]) << bits;
              bits += 8u;
              if (bits < dextra) {
                hold += static_cast<uint32_t>(base[in_va++]) << bits;
                bits += 8u;
              }
            }
            dist += hold & ((1u << dextra) - 1u);
            hold >>= dextra;
            bits -= dextra;

            const uint32_t have_out = out_va - beg_va;
            if (dist > have_out) {
              uint32_t op_rem = dist - have_out;
              if (op_rem > whave) {
                StoreBE32(strm + 24, kErrDistTooFar);
                StoreBE32(state + 0, 27u);
                goto finish;
              }
              const uint8_t* from = nullptr;
              if (wnext == 0u) {
                from = window + (wsize - op_rem);
                if (op_rem < len) {
                  len -= op_rem;
                  std::memcpy(base + out_va, from, op_rem);
                  out_va += op_rem;
                  from = base + (out_va - dist);
                }
              } else if (wnext < op_rem) {
                uint32_t wrap_len = op_rem - wnext;
                from = window + (wsize - wrap_len);
                if (wrap_len < len) {
                  len -= wrap_len;
                  std::memcpy(base + out_va, from, wrap_len);
                  out_va += wrap_len;
                  from = window;
                  if (wnext < len) {
                    len -= wnext;
                    std::memcpy(base + out_va, from, wnext);
                    out_va += wnext;
                    from = base + (out_va - dist);
                  }
                }
              } else {
                from = window + (wnext - op_rem);
                if (op_rem < len) {
                  len -= op_rem;
                  std::memcpy(base + out_va, from, op_rem);
                  out_va += op_rem;
                  from = base + (out_va - dist);
                }
              }
              // Window-copy tail (from may alias out - dist when we fell through to output buffer).
              if (from >= base + out_va || from + len <= base + out_va) {
                std::memcpy(base + out_va, from, len);
                out_va += len;
              } else {
                uint8_t* dst = base + out_va;
                for (uint32_t i = 0; i < len; ++i) dst[i] = from[i];
                out_va += len;
              }
            } else {
              const uint8_t* from = base + (out_va - dist);
              uint8_t* dst = base + out_va;
              if (dist >= len) {
                std::memcpy(dst, from, len);
                out_va += len;
              } else if (dist == 1u) {
                std::memset(dst, from[0], len);
                out_va += len;
              } else if (dist >= 8u) {
                uint32_t rem = len;
                while (rem >= 8u) {
                  std::memcpy(dst, from, 8u);
                  dst += 8;
                  from += 8;
                  rem -= 8u;
                }
                while (rem > 0u) {
                  *dst++ = *from++;
                  --rem;
                }
                out_va += len;
              } else if (dist >= 4u) {
                uint32_t rem = len;
                while (rem >= 4u) {
                  std::memcpy(dst, from, 4u);
                  dst += 4;
                  from += 4;
                  rem -= 4u;
                }
                while (rem > 0u) {
                  *dst++ = *from++;
                  --rem;
                }
                out_va += len;
              } else {
                uint32_t rem = len;
                while (rem >= 3u) {
                  dst[0] = from[0];
                  dst[1] = from[1];
                  dst[2] = from[2];
                  dst += 3;
                  from += 3;
                  rem -= 3u;
                }
                if (rem > 0u) {
                  dst[0] = from[0];
                  if (rem > 1u) dst[1] = from[1];
                }
                out_va += len;
              }
            }
            break;
          }
          if ((op & 64u) == 0u) {
            LoadCode(dcode, val + (hold & ((1u << op) - 1u)), op, cbits, val);
            continue;
          }
          StoreBE32(strm + 24, kErrDistCode);
          StoreBE32(state + 0, 27u);
          goto finish;
        }
        break;
      }
      if ((op & 64u) == 0u) {
        LoadCode(lcode, val + (hold & ((1u << op) - 1u)), op, cbits, val);
        continue;
      }
      if (op & 32u) {
        StoreBE32(state + 0, 11u);
        goto finish;
      }
      StoreBE32(strm + 24, kErrLitLenCode);
      StoreBE32(state + 0, 27u);
      goto finish;
    }
  } while (in_va < last_va && out_va < end_va);

finish:
  const uint32_t len_back = bits >> 3;
  in_va -= len_back;
  bits -= len_back << 3;
  hold &= (1ULL << bits) - 1ULL;

  StoreBE32(strm + 0, in_va);
  StoreBE32(strm + 4, (in_va < last_va) ? (5u + (last_va - in_va)) : (5u - (in_va - last_va)));
  StoreBE32(strm + 12, out_va);
  StoreBE32(strm + 16, (out_va < end_va) ? (257u + (end_va - out_va)) : (257u - (out_va - end_va)));
  StoreBE32(state + 56, static_cast<uint32_t>(hold));
  StoreBE32(state + 60, bits);
}

// ----------------------------------------------------------------------------
// sub_82D2F3D0: XAudio2 Q16.16 linear-interpolating int16 PCM -> float32 resampler
//   r3 = src_desc (+0 uint32_t buf_va, +14 uint16_t src_avail)
//   r4 = dst_desc (+0 uint32_t buf_va, +14 uint16_t out_written)
//   r5 = dst_target
//   r6 = state (+0 int16_t prev_sample, +24 src_pos, +28 dst_pos, +32 phase, +36 step)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82D2F3D0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82D2F3D0(ctx, base);
    return;
  }
  uint8_t* src_desc = base + ctx.r3.u32;
  uint8_t* dst_desc = base + ctx.r4.u32;
  uint8_t* state = base + ctx.r6.u32;
  const uint32_t step = LoadBE32(state + 36);
  if (step == 0u) {
    __imp__sub_82D2F3D0(ctx, base);
    return;
  }

  uint32_t phase = LoadBE32(state + 32);
  const uint32_t src_pos = LoadBE32(state + 24);
  const uint32_t dst_pos = LoadBE32(state + 28);
  const uint32_t src_avail = LoadBE16(src_desc + 14);
  const uint32_t dst_avail = ctx.r5.u32 - dst_pos;
  const uint32_t src_base_va = LoadBE32(src_desc + 0) + src_pos * 2u;
  const uint8_t* src_p = base + src_base_va;
  uint8_t* dst_p = base + LoadBE32(dst_desc + 0) + dst_pos * 4u;
  const float scale = LoadBEF32(base + 0x8207A498u);  // 2^-31

  uint32_t head_n = ((step - phase) + 0xFFFFu) / step;
  if (dst_avail < head_n) head_n = dst_avail;

  if (head_n != 0u) {
    const int32_t s0 = static_cast<int16_t>(LoadBE16(state + 0));
    const int32_t s1 = static_cast<int16_t>(LoadBE16(src_p));
    const int32_t diff = s1 - s0;
    const uint32_t s0_q16 = static_cast<uint32_t>(static_cast<uint16_t>(s0)) << 16;
    for (uint32_t i = 0; i < head_n; ++i) {
      const int32_t interp = static_cast<int32_t>(
          static_cast<uint32_t>(diff * static_cast<int32_t>(phase & 0xFFFFu)) + s0_q16);
      StoreBEF32(dst_p, static_cast<float>(interp) * scale);
      dst_p += 4;
      phase += step;
    }
  }

  const uint32_t rem_dst = dst_avail - head_n;
  uint32_t main_n = (((src_avail << 16) - phase) + (step - 1u)) / step;
  if (rem_dst < main_n) main_n = rem_dst;

  uint32_t i = 0u;
  if (main_n >= 4u) {
    const __m128 scale_v = _mm_set1_ps(scale);
    const __m128i mask_lo16 = _mm_set1_epi32(0xFFFF);
    const __m128i swap_be32 = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    for (; i + 4u <= main_n; i += 4u) {
      const uint32_t p0 = phase;
      const uint32_t p1 = p0 + step;
      const uint32_t p2 = p1 + step;
      const uint32_t p3 = p2 + step;
      const uint8_t* pair0 = src_p + ((p0 >> 16) * 2u - 2u);
      const uint8_t* pair1 = src_p + ((p1 >> 16) * 2u - 2u);
      const uint8_t* pair2 = src_p + ((p2 >> 16) * 2u - 2u);
      const uint8_t* pair3 = src_p + ((p3 >> 16) * 2u - 2u);
      const int32_t a0 = static_cast<int16_t>(LoadBE16(pair0));
      const int32_t b0 = static_cast<int16_t>(LoadBE16(pair0 + 2));
      const int32_t a1 = static_cast<int16_t>(LoadBE16(pair1));
      const int32_t b1 = static_cast<int16_t>(LoadBE16(pair1 + 2));
      const int32_t a2 = static_cast<int16_t>(LoadBE16(pair2));
      const int32_t b2 = static_cast<int16_t>(LoadBE16(pair2 + 2));
      const int32_t a3 = static_cast<int16_t>(LoadBE16(pair3));
      const int32_t b3 = static_cast<int16_t>(LoadBE16(pair3 + 2));
      const __m128i s0_v = _mm_setr_epi32(a0, a1, a2, a3);
      const __m128i diff_v = _mm_setr_epi32(b0 - a0, b1 - a1, b2 - a2, b3 - a3);
      const __m128i frac_v = _mm_and_si128(_mm_setr_epi32(static_cast<int32_t>(p0),
                                                          static_cast<int32_t>(p1),
                                                          static_cast<int32_t>(p2),
                                                          static_cast<int32_t>(p3)),
                                           mask_lo16);
      const __m128i interp_v = _mm_add_epi32(_mm_mullo_epi32(diff_v, frac_v), _mm_slli_epi32(s0_v, 16));
      const __m128 out_v = _mm_mul_ps(_mm_cvtepi32_ps(interp_v), scale_v);
      _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_p),
                       _mm_shuffle_epi8(_mm_castps_si128(out_v), swap_be32));
      dst_p += 16;
      phase = p3 + step;
    }
  }
  for (; i < main_n; ++i) {
    const uint32_t idx = phase >> 16;
    const uint8_t* pair = src_p + (idx * 2u - 2u);
    const int32_t s0 = static_cast<int16_t>(LoadBE16(pair));
    const int32_t s1 = static_cast<int16_t>(LoadBE16(pair + 2));
    const uint32_t s0_q16 = static_cast<uint32_t>(static_cast<uint16_t>(s0)) << 16;
    const int32_t interp = static_cast<int32_t>(
        static_cast<uint32_t>((s1 - s0) * static_cast<int32_t>(phase & 0xFFFFu)) + s0_q16);
    StoreBEF32(dst_p, static_cast<float>(interp) * scale);
    dst_p += 4;
    phase += step;
  }

  const uint32_t idx_end = phase >> 16;
  const uint32_t consume = (idx_end < src_avail) ? idx_end : src_avail;
  if (consume != 0u) {
    const uint16_t last_s = LoadBE16(src_p + (consume * 2u - 2u));
    state[0] = static_cast<uint8_t>(last_s >> 8);
    state[1] = static_cast<uint8_t>(last_s & 0xFFu);
  }
  const uint32_t total_out = head_n + main_n;
  StoreBE32(state + 32, phase - (consume << 16));
  const uint16_t new_avail = static_cast<uint16_t>(src_avail - consume);
  src_desc[14] = static_cast<uint8_t>(new_avail >> 8);
  src_desc[15] = static_cast<uint8_t>(new_avail & 0xFFu);

  const uint16_t new_out = static_cast<uint16_t>(dst_pos + total_out);
  dst_desc[14] = static_cast<uint8_t>(new_out >> 8);
  dst_desc[15] = static_cast<uint8_t>(new_out & 0xFFu);
  StoreBE32(state + 24, (consume == src_avail) ? 0u : (src_pos + consume));

  if (total_out == dst_avail) {
    ctx.r3.s64 = 45;
  } else {
    StoreBE32(state + 28, dst_pos + total_out);
    ctx.r3.s64 = 43;
  }
}

namespace {

inline __m128 LoadVec4BE(const uint8_t* p) {
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)), swap));
}

inline void StoreVec4BE(uint8_t* p, __m128 v) {
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  _mm_storeu_si128(reinterpret_cast<__m128i*>(p), _mm_shuffle_epi8(_mm_castps_si128(v), swap));
}

// Host-order [x, y, z, w] local 4x4 matrices built from hkQsTransform-style (quat + pos ptr table).
// Matches sub_822EF8A0 bit-for-bit in row-vector convention:
//   row0 = (1 - 2yy - 2zz, 2xy + 2wz,     2xz - 2wy,     zero_w)
//   row1 = (2xy - 2wz,     1 - 2xx - 2zz, 2yz + 2wx,     zero_w)
//   row2 = (2xz + 2wy,     2yz - 2wx,     1 - 2xx - 2yy, zero_w)
//   row3 = (tx,            ty,            tz,            one_w)
inline void BuildLocalMat4(const uint8_t* base, uint32_t quat_va, uint32_t pos_va,
                           float zero_w, float one_w, __m128 out_rows[4]) {
  const __m128 q = LoadVec4BE(base + (quat_va & ~0xFu));  // [x, y, z, w]
  const float x = _mm_cvtss_f32(q);
  const float y = _mm_cvtss_f32(_mm_shuffle_ps(q, q, _MM_SHUFFLE(1, 1, 1, 1)));
  const float z = _mm_cvtss_f32(_mm_shuffle_ps(q, q, _MM_SHUFFLE(2, 2, 2, 2)));
  const float w = _mm_cvtss_f32(_mm_shuffle_ps(q, q, _MM_SHUFFLE(3, 3, 3, 3)));
  const float x2 = x + x, y2 = y + y, z2 = z + z;
  const float xx2 = x * x2, yy2 = y * y2, zz2 = z * z2;
  const float xy2 = x * y2, xz2 = x * z2, yz2 = y * z2;
  const float wx2 = w * x2, wy2 = w * y2, wz2 = w * z2;

  const __m128 pos = LoadVec4BE(base + ((pos_va + 16u) & ~0xFu));
  const __m128 one_w_v = _mm_set_ss(one_w);
  out_rows[0] = _mm_setr_ps((1.0f - yy2) - zz2, xy2 + wz2, xz2 - wy2, zero_w);
  out_rows[1] = _mm_setr_ps(xy2 - wz2, (1.0f - xx2) - zz2, yz2 + wx2, zero_w);
  out_rows[2] = _mm_setr_ps(xz2 + wy2, yz2 - wx2, (1.0f - xx2) - yy2, zero_w);
  out_rows[3] = _mm_insert_ps(pos, one_w_v, 0x30);
}

inline __m128 MulRowMat4x3(__m128 v, const __m128 m0, const __m128 m1, const __m128 m2) {
  const __m128 vx = _mm_shuffle_ps(v, v, _MM_SHUFFLE(0, 0, 0, 0));
  const __m128 vy = _mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 1, 1, 1));
  const __m128 vz = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 2, 2, 2));
  return _mm_add_ps(_mm_add_ps(_mm_mul_ps(vx, m0), _mm_mul_ps(vy, m1)), _mm_mul_ps(vz, m2));
}

inline __m128 MulPosMat4x3(__m128 v, const __m128 m0, const __m128 m1, const __m128 m2,
                           const __m128 m3) {
  const __m128 vx = _mm_shuffle_ps(v, v, _MM_SHUFFLE(0, 0, 0, 0));
  const __m128 vy = _mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 1, 1, 1));
  const __m128 vz = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 2, 2, 2));
  const __m128 vw = _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 3, 3, 3));
  return _mm_add_ps(_mm_add_ps(_mm_mul_ps(vx, m0), _mm_mul_ps(vy, m1)),
                    _mm_add_ps(_mm_mul_ps(vz, m2), _mm_mul_ps(vw, m3)));
}

}  // namespace

// ----------------------------------------------------------------------------
// sub_822DF040: Particle integrator + compaction loop (pure leaf, 514k samples)
//   r3 = particle emitter/system struct (+52 src, +56 end, +64 dst, +120 cfg)
//   r5 = params struct (+64 force vec4, +104 drag f32)
//   f1 = dt (f32)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_822DF040) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_822DF040(ctx, base);
    return;
  }
  const uint32_t sys_va = ctx.r3.u32;
  const uint32_t params_va = ctx.r5.u32;
  const uint32_t cfg_va = LoadBE32(base + sys_va + 120u);
  const int32_t mat_idx = static_cast<int32_t>(LoadBE32(base + cfg_va + 60u));

  __m128 force = LoadVec4BE(base + ((params_va + 64u) & ~0xFu));
  if (mat_idx != -1) {
    const uint32_t tbl_va = LoadBE32(base + 0x83801500u);
    const uint32_t mat_va = LoadBE32(base + tbl_va + (static_cast<uint32_t>(mat_idx) << 2));
    const __m128 m0 = LoadVec4BE(base + ((mat_va + 80u) & ~0xFu));
    const __m128 m1 = LoadVec4BE(base + ((mat_va + 96u) & ~0xFu));
    const __m128 m2 = LoadVec4BE(base + ((mat_va + 112u) & ~0xFu));
    force = MulRowMat4x3(force, m0, m1, m2);
  }

  const float dt = static_cast<float>(ctx.f1.f64);
  const float drag = LoadBEF32(base + params_va + 104u);
  const float half = LoadBEF32(base + 0x820EAA48u);
  const float age_lim = LoadBEF32(base + 0x8321B974u);

  const __m128 v_dt = _mm_set1_ps(dt);
  const __m128 v_drag = _mm_set1_ps(drag);
  const __m128 v_accel = _mm_mul_ps(force, v_dt);
  const __m128 v_half_a_dt2 = _mm_mul_ps(_mm_mul_ps(v_accel, _mm_set1_ps(half)), v_dt);

  uint32_t src_va = LoadBE32(base + sys_va + 52u);
  const uint32_t end_va = LoadBE32(base + sys_va + 56u);
  uint32_t dst_va = LoadBE32(base + sys_va + 64u);

  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  while (src_va < end_va) {
    const uint8_t* sp = base + src_va;
    uint8_t* dp = base + dst_va;

    const float age = LoadBEF32(sp + 0);
    const float rate = LoadBEF32(sp + 4);
    uint32_t w2 = 0, w3 = 0;
    std::memcpy(&w2, sp + 8, 4);
    std::memcpy(&w3, sp + 12, 4);
    const float new_age = std::fmaf(rate, dt, age);

    const __m128 pos = _mm_castsi128_ps(
        _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(base + ((src_va + 16u) & ~0xFu))), swap));
    const __m128 vel = _mm_castsi128_ps(
        _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(base + ((src_va + 32u) & ~0xFu))), swap));

    const __m128 new_pos_xyz = _mm_add_ps(pos, _mm_add_ps(_mm_mul_ps(vel, v_dt), v_half_a_dt2));
    const __m128 new_vel_xyz = _mm_add_ps(_mm_mul_ps(vel, v_drag), v_accel);
    // Keep lane 3 (w, PPC offset +12) unchanged.
    const __m128 new_pos = _mm_blend_ps(new_pos_xyz, pos, 0x8);
    const __m128 new_vel = _mm_blend_ps(new_vel_xyz, vel, 0x8);

    StoreBEF32(dp + 0, new_age);
    StoreBEF32(dp + 4, rate);
    std::memcpy(dp + 8, &w2, 4);
    std::memcpy(dp + 12, &w3, 4);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(base + ((dst_va + 16u) & ~0xFu)),
                     _mm_shuffle_epi8(_mm_castps_si128(new_pos), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(base + ((dst_va + 32u) & ~0xFu)),
                     _mm_shuffle_epi8(_mm_castps_si128(new_vel), swap));

    if (new_age < age_lim) dst_va += 48u;
    src_va += 48u;
  }

  StoreBE32(base + sys_va + 64u, dst_va);
}

// ----------------------------------------------------------------------------
// sub_822EF8A0: Havok hkQsTransform (quat + pos ptr table) -> 4x4 matrix batch
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_822EF8A0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_822EF8A0(ctx, base);
    return;
  }
  const uint32_t obj_va = ctx.r3.u32;
  const uint32_t hdr_va = LoadBE32(base + obj_va + 16u);
  const uint32_t count = base[hdr_va + 3u];
  if (count < 3u) {
    __imp__sub_822EF8A0(ctx, base);
    return;
  }
  const uint32_t quat_va = LoadBE32(base + obj_va + 4u);
  const uint32_t dst_va = LoadBE32(base + obj_va + 12u);
  const uint32_t pos_tbl_hdr_va = LoadBE32(base + obj_va + 24u);
  const uint32_t pos_ptrs_va = LoadBE32(base + pos_tbl_hdr_va + 12u);
  const float zero_w = LoadBEF32(base + 0x8382F750u + 8u);
  const float one_w = LoadBEF32(base + 0x8382F700u + 12u);

  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  uint32_t q_cur = quat_va;
  for (uint32_t i = 0; i < count; ++i, q_cur += 16u) {
    const uint32_t pos_va = LoadBE32(base + pos_ptrs_va + i * 4u);
    __m128 rows[4];
    BuildLocalMat4(base, q_cur, pos_va, zero_w, one_w, rows);
    uint8_t* out = base + ((dst_va + i * 64u) & ~0xFu);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 0), _mm_shuffle_epi8(_mm_castps_si128(rows[0]), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 16), _mm_shuffle_epi8(_mm_castps_si128(rows[1]), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 32), _mm_shuffle_epi8(_mm_castps_si128(rows[2]), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 48), _mm_shuffle_epi8(_mm_castps_si128(rows[3]), swap));
  }

  const uint32_t extra = base[obj_va + 38u];
  for (uint32_t k = 0; k < extra; ++k, q_cur += 16u) {
    const uint32_t bone_idx = base[obj_va + 39u + k];
    const __m128 p = LoadVec4BE(base + (q_cur & ~0xFu));
    const __m128 pw = _mm_blend_ps(p, _mm_set1_ps(one_w), 0x8);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(base + ((dst_va + (bone_idx << 6) + 48u) & ~0xFu)),
                     _mm_shuffle_epi8(_mm_castps_si128(pw), swap));
  }
}

// ----------------------------------------------------------------------------
// sub_825F5510: Havok local-to-model + 3x4 skinning matrix palette builder
//   Fuses sub_822EF8A0 directly into host-order stack buffers (zero BE roundtrip).
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_825F5510) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_825F5510(ctx, base);
    return;
  }
  const uint32_t obj_va = ctx.r3.u32;
  const uint32_t hdr_va = LoadBE32(base + obj_va + 16u);
  const uint32_t count = base[hdr_va + 3u];
  const uint32_t extra = base[obj_va + 38u];
  if (count < 3u || count > 255u) {
    __imp__sub_825F5510(ctx, base);
    return;
  }
  // Verify extra patch indices stay in range before running fused path.
  for (uint32_t k = 0; k < extra; ++k) {
    if (base[obj_va + 39u + k] >= count) {
      __imp__sub_825F5510(ctx, base);
      return;
    }
  }

  const uint32_t quat_va = LoadBE32(base + obj_va + 4u);
  const uint32_t out_va = LoadBE32(base + obj_va + 8u);
  const uint32_t pos_tbl_hdr_va = LoadBE32(base + obj_va + 24u);
  const uint32_t pos_ptrs_va = LoadBE32(base + pos_tbl_hdr_va + 12u);
  const uint32_t bind_va = LoadBE32(base + hdr_va + 4u);
  const uint32_t op_va = LoadBE32(base + hdr_va + 12u) + 3u;
  const float zero_w = LoadBEF32(base + 0x8382F750u + 8u);
  const float one_w = LoadBEF32(base + 0x8382F700u + 12u);

  alignas(16) __m128 locals[256][4];
  uint32_t q_cur = quat_va;
  for (uint32_t i = 0; i < count; ++i, q_cur += 16u) {
    const uint32_t pos_va = LoadBE32(base + pos_ptrs_va + i * 4u);
    BuildLocalMat4(base, q_cur, pos_va, zero_w, one_w, locals[i]);
  }
  for (uint32_t k = 0; k < extra; ++k, q_cur += 16u) {
    const uint32_t bone_idx = base[obj_va + 39u + k];
    const __m128 p = LoadVec4BE(base + (q_cur & ~0xFu));
    locals[bone_idx][3] = _mm_blend_ps(p, _mm_set1_ps(one_w), 0x8);
  }

  // Record stack slot pointer just like the original prologue (no guest code reads freed frame).
  StoreBE32(base + obj_va + 12u, ctx.r1.u32 - 9344u + 1104u);

  // Parent transform stored as rows (row 3 = translation).
  __m128 p0 = _mm_setr_ps(1.0f, 0.0f, 0.0f, 0.0f);
  __m128 p1 = _mm_setr_ps(0.0f, 1.0f, 0.0f, 0.0f);
  __m128 p2 = _mm_setr_ps(0.0f, 0.0f, 1.0f, 0.0f);
  __m128 p3 = _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f);

  // Bone hierarchy stack (original frame provides 15 slots; 32 guards against deep trees).
  __m128 stack[32][4];
  int sp = 0;
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);

  for (uint32_t i = 0; i < count; ++i) {
    const __m128 l0 = locals[i][0];
    const __m128 l1 = locals[i][1];
    const __m128 l2 = locals[i][2];
    const __m128 l3 = locals[i][3];

    const __m128 w0 = MulRowMat4x3(l0, p0, p1, p2);
    const __m128 w1 = MulRowMat4x3(l1, p0, p1, p2);
    const __m128 w2 = MulRowMat4x3(l2, p0, p1, p2);
    const __m128 w3 = MulPosMat4x3(l3, p0, p1, p2, p3);

    // Transpose 4x3 world transform W into 3 vec4 columns (matches PPC v12, v0, v13).
    const __m128 t0 = _mm_unpacklo_ps(w0, w1);  // [w0.x, w1.x, w0.y, w1.y]
    const __m128 t1 = _mm_unpacklo_ps(w2, w3);  // [w2.x, w3.x, w2.y, w3.y]
    const __m128 t2 = _mm_unpackhi_ps(w0, w1);  // [w0.z, w1.z, w0.w, w1.w]
    const __m128 t3 = _mm_unpackhi_ps(w2, w3);  // [w2.z, w3.z, w2.w, w3.w]
    const __m128 wc0 = _mm_movelh_ps(t0, t1);
    const __m128 wc1 = _mm_movehl_ps(t1, t0);
    const __m128 wc2 = _mm_movelh_ps(t2, t3);

    const uint8_t* bp = base + ((bind_va + i * 64u) & ~0xFu);
    const __m128 b0 = _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(bp + 0)), swap));
    const __m128 b1 = _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(bp + 16)), swap));
    const __m128 b2 = _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(bp + 32)), swap));
    const __m128 b3 = _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(bp + 48)), swap));

    // Skin palette 3x4 = B * W (transposed columns: [B0.Wj, B1.Wj, B2.Wj, B3.Wj] for j=0..2).
    const __m128 bt0 = _mm_unpacklo_ps(b0, b1);  // [b0.x, b1.x, b0.y, b1.y]
    const __m128 bt1 = _mm_unpacklo_ps(b2, b3);  // [b2.x, b3.x, b2.y, b3.y]
    const __m128 bt2 = _mm_unpackhi_ps(b0, b1);  // [b0.z, b1.z, b0.w, b1.w]
    const __m128 bt3 = _mm_unpackhi_ps(b2, b3);  // [b2.z, b3.z, b2.w, b3.w]
    const __m128 br0 = _mm_movelh_ps(bt0, bt1);  // [b0.x, b1.x, b2.x, b3.x]
    const __m128 br1 = _mm_movehl_ps(bt1, bt0);  // [b0.y, b1.y, b2.y, b3.y]
    const __m128 br2 = _mm_movelh_ps(bt2, bt3);  // [b0.z, b1.z, b2.z, b3.z]
    const __m128 br3 = _mm_movehl_ps(bt3, bt2);  // [b0.w, b1.w, b2.w, b3.w]
    const __m128 o0 = MulPosMat4x3(wc0, br0, br1, br2, br3);
    const __m128 o1 = MulPosMat4x3(wc1, br0, br1, br2, br3);
    const __m128 o2 = MulPosMat4x3(wc2, br0, br1, br2, br3);

    uint8_t* op = base + ((out_va + i * 48u) & ~0xFu);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 0), _mm_shuffle_epi8(_mm_castps_si128(o0), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 16), _mm_shuffle_epi8(_mm_castps_si128(o1), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 32), _mm_shuffle_epi8(_mm_castps_si128(o2), swap));

    const uint32_t op_code = base[op_va + i * 4u] & 3u;
    if (op_code == 0u) {
      p0 = w0; p1 = w1; p2 = w2; p3 = w3;
    } else if (op_code == 1u) {
      if (sp > 0) {
        --sp;
        p0 = stack[sp][0]; p1 = stack[sp][1]; p2 = stack[sp][2]; p3 = stack[sp][3];
      }
    } else if (op_code == 2u) {
      if (sp < 32) {
        stack[sp][0] = p0; stack[sp][1] = p1; stack[sp][2] = p2; stack[sp][3] = p3;
        ++sp;
      }
      p0 = w0; p1 = w1; p2 = w2; p3 = w3;
    }
    // op_code == 3u: keep old parent (p0..p3 unchanged).
  }
}

// ----------------------------------------------------------------------------
// sub_822EF6C8: Havok local-to-world 4x4 matrix hierarchy builder (259k samples)
//   Fuses sub_822EF8A0 directly into host-order stack buffers (zero BE roundtrip).
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_822EF6C8) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_822EF6C8(ctx, base);
    return;
  }
  const uint32_t obj_va = ctx.r3.u32;
  const uint32_t hdr_va = LoadBE32(base + obj_va + 16u);
  const uint32_t count = base[hdr_va + 3u];
  const uint32_t extra = base[obj_va + 38u];
  if (count < 3u || count > 255u) {
    __imp__sub_822EF6C8(ctx, base);
    return;
  }
  for (uint32_t k = 0; k < extra; ++k) {
    if (base[obj_va + 39u + k] >= count) {
      __imp__sub_822EF6C8(ctx, base);
      return;
    }
  }

  const uint32_t quat_va = LoadBE32(base + obj_va + 4u);
  const uint32_t out_va = LoadBE32(base + obj_va + 12u);
  const uint32_t pos_tbl_hdr_va = LoadBE32(base + obj_va + 24u);
  const uint32_t pos_ptrs_va = LoadBE32(base + pos_tbl_hdr_va + 12u);
  const uint32_t op_va = LoadBE32(base + hdr_va + 12u) + 3u;
  const float zero_w = LoadBEF32(base + 0x8382F750u + 8u);
  const float one_w = LoadBEF32(base + 0x8382F700u + 12u);

  alignas(16) __m128 locals[256][4];
  uint32_t q_cur = quat_va;
  for (uint32_t i = 0; i < count; ++i, q_cur += 16u) {
    const uint32_t pos_va = LoadBE32(base + pos_ptrs_va + i * 4u);
    BuildLocalMat4(base, q_cur, pos_va, zero_w, one_w, locals[i]);
  }
  for (uint32_t k = 0; k < extra; ++k, q_cur += 16u) {
    const uint32_t bone_idx = base[obj_va + 39u + k];
    const __m128 p = LoadVec4BE(base + (q_cur & ~0xFu));
    locals[bone_idx][3] = _mm_blend_ps(p, _mm_set1_ps(one_w), 0x8);
  }

  // Parent transform stored as rows (initialized to identity).
  __m128 p0 = _mm_setr_ps(1.0f, 0.0f, 0.0f, 0.0f);
  __m128 p1 = _mm_setr_ps(0.0f, 1.0f, 0.0f, 0.0f);
  __m128 p2 = _mm_setr_ps(0.0f, 0.0f, 1.0f, 0.0f);
  __m128 p3 = _mm_setr_ps(0.0f, 0.0f, 0.0f, 1.0f);

  __m128 stack[32][4];
  int sp = 0;
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);

  for (uint32_t i = 0; i < count; ++i) {
    const __m128 w0 = MulPosMat4x3(locals[i][0], p0, p1, p2, p3);
    const __m128 w1 = MulPosMat4x3(locals[i][1], p0, p1, p2, p3);
    const __m128 w2 = MulPosMat4x3(locals[i][2], p0, p1, p2, p3);
    const __m128 w3 = MulPosMat4x3(locals[i][3], p0, p1, p2, p3);

    uint8_t* op = base + ((out_va + i * 64u) & ~0xFu);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 0), _mm_shuffle_epi8(_mm_castps_si128(w0), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 16), _mm_shuffle_epi8(_mm_castps_si128(w1), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 32), _mm_shuffle_epi8(_mm_castps_si128(w2), swap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(op + 48), _mm_shuffle_epi8(_mm_castps_si128(w3), swap));

    const uint32_t op_code = base[op_va + i * 4u] & 3u;
    if (op_code == 0u) {
      p0 = w0; p1 = w1; p2 = w2; p3 = w3;
    } else if (op_code == 1u) {
      if (sp > 0) {
        --sp;
        p0 = stack[sp][0]; p1 = stack[sp][1]; p2 = stack[sp][2]; p3 = stack[sp][3];
      }
    } else if (op_code == 2u) {
      if (sp < 32) {
        stack[sp][0] = p0; stack[sp][1] = p1; stack[sp][2] = p2; stack[sp][3] = p3;
        ++sp;
      }
      p0 = w0; p1 = w1; p2 = w2; p3 = w3;
    }
    // op_code == 3u: keep old parent (p0..p3 unchanged).
  }
}

// ----------------------------------------------------------------------------
// sub_82660FE0: AABB-vs-frustum planes culling test (pure leaf, 195k samples)
//   r3 = AABB* (+0 vec4 min, +16 vec4 max)
//   returns 1 if culled, 0 if visible
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82660FE0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82660FE0(ctx, base);
    return;
  }
  const int32_t num_planes = static_cast<int32_t>(LoadBE32(base + 0x83800CB4u));
  if (num_planes <= 0) {
    ctx.r3.s64 = 0;
    return;
  }
  if (num_planes > 16) {
    __imp__sub_82660FE0(ctx, base);
    return;
  }

  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  const __m128 aabb_min = _mm_castsi128_ps(_mm_shuffle_epi8(
      _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + (ctx.r3.u32 & ~0xFu))), swap));
  const __m128 aabb_max = _mm_castsi128_ps(_mm_shuffle_epi8(
      _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + ((ctx.r3.u32 + 16u) & ~0xFu))), swap));
  const __m128 mask = _mm_castsi128_ps(_mm_shuffle_epi8(
      _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + 0x832B6D20u)), swap));
  const float thresh = LoadBEF32(base + 0x820F7680u);
  const uint8_t* plane_src = base + 0x8383F400u;

  for (int32_t i = 0; i < num_planes; ++i, plane_src += 16) {
    const __m128 plane = _mm_castsi128_ps(_mm_shuffle_epi8(
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(plane_src)), swap));
    const __m128 m1 = _mm_mul_ps(aabb_max, plane);
    const __m128 m0 = _mm_mul_ps(aabb_min, plane);
    const __m128 hi = _mm_max_ps(m1, m0);
    const float d_hi = _mm_cvtss_f32(_mm_dp_ps(mask, hi, 0x71));
    const float plane_d = LoadBEF32(plane_src + 12);
    if (plane_d + d_hi > thresh) continue;
    const __m128 lo = _mm_min_ps(m1, m0);
    const float d_lo = _mm_cvtss_f32(_mm_dp_ps(mask, lo, 0x71));
    if (!(plane_d + d_lo > thresh)) {
      ctx.r3.s64 = 1;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// ============================================================================
// Wave 11: Native C++ conversions of top unhooked hot guest functions
//   (wave9_profile_sym.csv: 21 funcs, 5.87% total proc / 14.37% active guest)
// ============================================================================

// ----------------------------------------------------------------------------
// sub_8280A070: Unique-insert into fixed-cap-500 list (134k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_8280A070) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_8280A070(ctx, base);
    return;
  }
  const uint32_t item = ctx.r3.u32;
  const uint32_t list = ctx.r4.u32;
  const uint32_t end = LoadBE32(base + list);
  const uint32_t begin = list + 16u;
  for (uint32_t p = begin; p != end; p += 4u) {
    if (LoadBE32(base + p) == item) {
      const uint8_t cur = base[item + 644u];
      const uint8_t flag = base[0x83801322u];
      base[item + 644u] = (cur != 0u || flag != 0u) ? 1u : 0u;
      return;
    }
  }
  const uint32_t count = static_cast<uint32_t>(static_cast<int32_t>(end - begin) >> 2);
  if (count >= 500u) return;
  if (end != 0u) StoreBE32(base + end, item);
  StoreBE32(base + list, end + 4u);
  base[item + 644u] = base[0x83801322u];
}

// ----------------------------------------------------------------------------
// sub_825370B8: Sphere-vs-6-frustum-planes test (106k samples)
//   returns 0 outside, 1 intersecting, 2 fully inside
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_825370B8) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_825370B8(ctx, base);
    return;
  }
  const uint8_t* sp = base + ctx.r4.u32;
  const __m128 center = _mm_setr_ps(LoadBEF32(sp + 0), LoadBEF32(sp + 4), LoadBEF32(sp + 8), 0.0f);
  const float radius = LoadBEF32(sp + 16);
  const float neg_radius = -radius;
  const uint8_t* plane = base + ctx.r3.u32 + 304u;
  int32_t res = 2;
  for (int i = 0; i < 6; ++i, plane += 48) {
    const __m128 n = _mm_setr_ps(LoadBEF32(plane + 0), LoadBEF32(plane + 4), LoadBEF32(plane + 8), 0.0f);
    const float dist = Dot3(center, n) - LoadBEF32(plane + 16);
    if (dist > radius) {
      ctx.r3.s64 = 0;
      return;
    }
    if (dist > neg_radius) res = 1;
  }
  ctx.r3.s64 = res;
}

// ----------------------------------------------------------------------------
// sub_8266F2D0: 25-DWORD visibility bitmask OR-accumulator (100k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_8266F2D0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_8266F2D0(ctx, base);
    return;
  }
  const uint8_t* src = base + ctx.r3.u32;
  // Bitwise OR is endian-independent.
  auto or32 = [&](uint32_t dst_va, uint32_t src_off) {
    uint32_t d = 0, s = 0;
    std::memcpy(&d, base + dst_va, 4);
    std::memcpy(&s, src + src_off, 4);
    d |= s;
    std::memcpy(base + dst_va, &d, 4);
  };
  or32(0x832BD534u, 20u);
  or32(0x832BD538u, 24u);
  or32(0x832BD53Cu, 28u);
  or32(0x832BD5E8u, 12u);
  or32(0x832BD5B0u, 16u);
  uint8_t* dst = base + 0x832BD350u;
  const uint8_t* s20 = src + 32u;
  for (int i = 0; i < 5; ++i) {
    const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dst + i * 16));
    const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s20 + i * 16));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i * 16), _mm_or_si128(a, b));
  }
}

// ----------------------------------------------------------------------------
// sub_82B8A7E0: Matrix 4x3 transpose into 0x832BEA20 (69k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82B8A7E0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82B8A7E0(ctx, base);
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + 0x832BD698u)) == 4) {
    const uint32_t src_va = LoadBE32(base + 0x8308073Cu);
    const uint32_t flag = LoadBE32(base + 0x83080738u);
    std::memcpy(base + 0x832BEA20u, base + (src_va & ~0xFu), 48u);
    StoreBE32(base + 0x832BD6A0u, flag);
    StoreBE32(base + 0x832BD6A4u, flag);
  } else {
    const uint32_t src_va = LoadBE32(base + 0x832BD69Cu);
    Transpose4x4Raw(base + (src_va & ~0xFu), base + 0x832BEA20u, 3);
    StoreBE32(base + 0x832BD6A0u, 0u);
    StoreBE32(base + 0x832BD6A4u, 0u);
  }
  StoreBE32(base + 0x832BD7F4u, LoadBE32(base + 0x832BD7F4u) | 1024u);
}

// ----------------------------------------------------------------------------
// sub_82B8CC00: View/camera 4x4 matrix fetch/transpose (127k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82B8CC00) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82B8CC00(ctx, base);
    return;
  }
  FetchViewMatrixRaw(ctx, base, ctx.r3.u32);
}

// ----------------------------------------------------------------------------
// sub_827BE6D0: Push transposed view matrix to VS constant 8 (93k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_827BE6D0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_827BE6D0(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t dev_va = LoadBE32(base + 0x832BCBB8u + 4u);
  const uint32_t mat_va = saved_r1 - 80u;
  const uint32_t tag_va = saved_r1 - 32u;
  ctx.r1.u32 = saved_r1 - 160u;
  FetchViewMatrixRaw(ctx, base, mat_va);
  std::memcpy(base + tag_va, base + 0x8216E800u, 16u);
  ctx.r3.u64 = dev_va;
  ctx.r4.u64 = 8u;
  ctx.r5.u64 = mat_va;
  ctx.r6.u64 = 4u;
  ctx.r7.u64 = 0x2000000000000000ULL;
  sub_8291D260(ctx, base);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_82C3C550: Singleton lazy getter (93k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82C3C550) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82C3C550(ctx, base);
    return;
  }
  ctx.r3.u64 = EnsureSingleton832D5074(ctx, base);
}

// ----------------------------------------------------------------------------
// sub_82C3C830: Descending product comparator w/ sentinel (133k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82C3C830) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82C3C830(ctx, base);
    return;
  }
  const uint32_t a_ptr = ctx.r3.u32;
  const uint32_t b_ptr = ctx.r4.u32;
  const uint32_t mgr = EnsureSingleton832D5074(ctx, base);
  const uint32_t id_a = LoadBE32(base + a_ptr);
  const uint32_t id_b = LoadBE32(base + b_ptr);
  const uint32_t sentinel = LoadBE32(base + 0x83084A94u);
  if (id_a == sentinel) {
    ctx.r3.s64 = -1;
    return;
  }
  if (id_b == sentinel) {
    ctx.r3.s64 = 1;
    return;
  }
  const uint32_t arr = LoadBE32(base + mgr + 52u);
  const uint8_t* ea = base + arr + id_a * 28u;
  const uint8_t* eb = base + arr + id_b * 28u;
  const float pa = LoadBEF32(ea + 8) * LoadBEF32(ea + 12);
  const float pb = LoadBEF32(eb + 8) * LoadBEF32(eb + 12);
  if (pa > pb) ctx.r3.s64 = -1;
  else if (pa < pb) ctx.r3.s64 = 1;
  else ctx.r3.s64 = 0;
}

// ----------------------------------------------------------------------------
// sub_82361630: Virtual float comparator vtbl[212] (159k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82361630) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82361630(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  ctx.r1.u32 = saved_r1 - 112u;

  const uint32_t vt_a = LoadBE32(base + a);
  ctx.r3.u64 = a;
  ctx.ctr.u64 = LoadBE32(base + vt_a + 212u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const double va = ctx.f1.f64;

  const uint32_t vt_b = LoadBE32(base + b);
  ctx.r3.u64 = b;
  ctx.ctr.u64 = LoadBE32(base + vt_b + 212u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const double vb = ctx.f1.f64;

  const double diff = static_cast<double>(static_cast<float>(va - vb));
  const double d80 = std::bit_cast<double>(LoadBE64(base + 0x820F8C80u + 80u));
  const double d88 = std::bit_cast<double>(LoadBE64(base + 0x820F8C80u + 88u));
  const double sel = (diff >= 0.0) ? d88 : d80;
  ctx.r3.u64 = (sel != d80) ? 1u : 0u;

  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_827F55E8: Linked-list virtual for_each vtbl[4] (147k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_827F55E8) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_827F55E8(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const double saved_f1 = ctx.f1.f64;
  const uint64_t saved_r4 = ctx.r4.u64;
  const uint64_t saved_r5 = ctx.r5.u64;
  ctx.r1.u32 = saved_r1 - 112u;

  uint32_t node = LoadBE32(base + ctx.r3.u32 + 8u);
  while (node != 0u) {
    const uint32_t next = LoadBE32(base + node + 4u);
    const uint32_t vtbl = LoadBE32(base + node);
    ctx.r3.u64 = node;
    ctx.r4.u64 = saved_r4;
    ctx.r5.u64 = saved_r5;
    ctx.f1.f64 = saved_f1;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    node = next;
  }

  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_82D04478: Piecewise curve evaluator (116k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82D04478) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82D04478(ctx, base);
    return;
  }
  ctx.f1.f64 = static_cast<double>(EvalCurve82D04478(ctx, base, ctx.r3.u32, static_cast<float>(ctx.f1.f64)));
}

// ----------------------------------------------------------------------------
// sub_827C3D30: Shader constant / binding dispatcher (253k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_827C3D30) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_827C3D30(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t slot = ctx.r3.u32;
  const uint32_t desc = ctx.r4.u32;
  const uint32_t src_args = ctx.r5.u32;
  const uint32_t frame_r1 = saved_r1 - 144u;
  ctx.r1.u32 = frame_r1;

  const uint32_t flags = LoadBE32(base + desc);
  if ((flags & 0x100u) != 0u) {
    const uint32_t obj = LoadBE32(base + desc + 8u);
    const uint32_t id = LoadBE32(base + obj + 36u);
    const uint32_t fn = LoadBE32(base + 0x8377B640u + (slot * 578u + id) * 4u);
    const uint32_t bind_va = 0x838F6790u + id * 8u;
    const uint32_t bind = (static_cast<int32_t>(LoadBE32(base + bind_va)) == -1) ? 0u : bind_va;
    StoreBE32(base + 0x8377B634u + slot * 4u, fn);
    StoreBE32(base + 0x8377B4ECu + slot * 4u, bind);
  }

  uint32_t mask = LoadBE32(base + desc + 12u);
  if (mask != 0u) {
    uint32_t dst = 0x8377B5A8u;
    uint32_t src = src_args;
    do {
      if (mask & 1u) {
        StoreBE32(base + dst, LoadBE32(base + src));
        src += 4u;
      }
      mask >>= 1;
      dst += 4u;
    } while (mask != 0u);
  }

  const uint32_t fn = LoadBE32(base + 0x8377B634u + slot * 4u);
  uint32_t state = 0u;
  if (fn != 0u) {
    ctx.r3.u64 = desc;
    ctx.r4.u64 = 0x8377B5A8u;
    ctx.r5.u64 = src_args;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    state = ctx.r3.u32;
  }

  const uint32_t bind = LoadBE32(base + 0x8377B4ECu + slot * 4u);
  if (bind != 0u) {
    state |= 2u;
    if ((LoadBE32(base + desc) & 0x200u) != 0u) {
      const uint32_t idx = LoadBE32(base + bind);
      uint32_t reg_base = 0u;
      if (slot == 0u) reg_base = LoadBE32(base + 0x832BD880u + idx * 4u);
      else if (slot == 2u) reg_base = LoadBE32(base + 0x837750D8u + idx * 4u);
      else reg_base = LoadBE32(base + frame_r1 + 80u);
      const uint32_t reg = LoadBE32(base + bind + 4u) + reg_base;
      const uint32_t dev = LoadBE32(base + 0x832BCBB8u + 4u);
      ctx.r3.u64 = dev;
      ctx.r4.u64 = 0u;
      ctx.r5.u64 = reg;
      ctx.r6.u64 = 2u;
      ctx.r7.u64 = 0x8000000000000000ULL;
      sub_8291D260(ctx, base);
    }
  }

  const uint32_t cur_state = LoadBE32(base + 0x8377B628u + slot * 4u);
  if (state != cur_state) {
    const uint32_t target = LoadBE32(base + 0x8377B5F8u + (slot * 4u + state) * 4u) + 8u;
    ctx.r3.u64 = target;
    sub_82B8A8B0(ctx, base);
    StoreBE32(base + 0x8377B628u + slot * 4u, state);
    StoreBE32(base + 0x837747C8u, (target != 0u) ? LoadBE32(base + target + 36u) : 0u);
  }

  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_8266EA48: Render state & shader-param packet decoder (225k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_8266EA48) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_8266EA48(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t pkt = ctx.r3.u32;
  const uint32_t req_flags = ctx.r4.u32;
  ctx.r1.u32 = saved_r1 - 128u;

  const uint32_t hdr = LoadBE32(base + pkt);
  uint32_t mask = hdr & 0xFFFFFu;
  uint32_t cur = pkt + 32u;
  const bool apply = (req_flags & 0x40000000u) != 0u;

  if (mask & 0x100u) {
    if (apply) {
      const uint32_t arg = LoadBE32(base + pkt + 8u);
      if (LoadBE32(base + 0x832BD6ACu) != arg) {
        ctx.r3.u64 = arg;
        sub_82B8A8B0(ctx, base);
      }
    }
    mask &= ~0x100u;
    if (mask == 0u) {
      ctx.r3.u64 = cur;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
  }

  if (mask & 0x400u) {
    StoreBE32(base + 0x832BD698u, (hdr >> 28) & 0xFu);
    uint32_t mat_ptr = 0u;
    if (mask & 0x800u) {
      mat_ptr = LoadBE32(base + cur);
      cur += 4u;
    } else {
      mat_ptr = cur;
      cur += 64u;
    }
    StoreBE32(base + 0x832BD69Cu, mat_ptr);
    sub_82B8A7E0(ctx, base);
    mask &= ~0xC00u;
    if (mask == 0u) {
      ctx.r3.u64 = cur;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
  }

  uint32_t dirty = LoadBE32(base + 0x832BD7F4u);
  if (mask & 0x200u) {
    uint32_t ent = cur;
    cur += 8u;
    for (;;) {
      const uint16_t idx = LoadBE16(base + ent + 0u);
      const uint16_t len = LoadBE16(base + ent + 2u);
      if (len != 0u) {
        const uint32_t val = LoadBE16(base + ent + 4u) + cur;
        if (LoadBE32(base + 0x832BD880u + idx * 4u) != val) {
          StoreBE32(base + 0x832BD880u + idx * 4u, val);
          dirty |= 512u;
          const uint32_t bit_va = 0x832BD800u + ((idx >> 5) << 2);
          StoreBE32(base + bit_va, LoadBE32(base + bit_va) | (1u << (idx & 31u)));
        }
        ent = val + len;
      } else {
        const uint32_t val = LoadBE32(base + cur);
        dirty |= 512u;
        StoreBE32(base + 0x832BD7F4u, dirty);
        StoreBE32(base + 0x832BD880u + idx * 4u, val);
        const uint32_t bit_va = 0x832BD800u + ((idx >> 5) << 2);
        StoreBE32(base + bit_va, LoadBE32(base + bit_va) | (1u << (idx & 31u)));
        ent = cur + 4u;
      }
      cur = ent + 8u;
      if (LoadBE16(base + ent) == 0u) break;
    }
    mask &= ~0x200u;
    StoreBE32(base + 0x832BD7F4u, dirty);
    if (mask == 0u) {
      ctx.r3.u64 = cur;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
  }

  if (mask & 0x1000u) {
    uint32_t v_va = 0u;
    if (mask & 0x2000u) {
      v_va = LoadBE32(base + cur);
      cur += 4u;
    } else {
      v_va = cur;
      cur += 16u;
    }
    if (apply) {
      const __m128 nv = LoadVec4BEUnaligned(base + v_va);
      const __m128 ov = LoadVec4BEUnaligned(base + 0x832BD6C0u);
      if (_mm_movemask_ps(_mm_cmpeq_ps(nv, ov)) != 0xF) {
        const bool is_ones = (_mm_movemask_ps(_mm_cmpeq_ps(nv, _mm_set1_ps(1.0f))) == 0xF);
        StoreVec4BEUnaligned(base + 0x832BD6C0u, nv);
        dirty |= 4096u;
        StoreBE32(base + 0x832BD7F4u, dirty);
        StoreBE32(base + 0x832BD6B8u, is_ones ? 1u : 0u);
      }
    }
    mask &= ~0x3000u;
    if (mask == 0u) {
      ctx.r3.u64 = cur;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
  }

  if (mask & 0x4000u) {
    if (apply) {
      const float x = LoadBEF32(base + cur + 0u);
      const float y = LoadBEF32(base + cur + 4u);
      const float z = LoadBEF32(base + cur + 8u);
      const float ox = LoadBEF32(base + 0x832BD6D0u + 0u);
      const float oy = LoadBEF32(base + 0x832BD6D0u + 4u);
      const float oz = LoadBEF32(base + 0x832BD6D0u + 8u);
      if (!(x == ox && y == oy && z == oz)) {
        dirty |= 16384u;
        StoreBE32(base + 0x832BD6BCu, (x == 0.0f && y == 0.0f && z == 0.0f) ? 1u : 0u);
        std::memcpy(base + 0x832BD6D0u, base + cur, 12u);
        StoreBE32(base + 0x832BD7F4u, dirty);
      }
    }
    cur += 16u;
    mask &= ~0x4000u;
    if (mask == 0u) {
      ctx.r3.u64 = cur;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
  }

  if (mask & 0x78000u) {
    if (mask & 0x8000u) {
      const uint32_t val = LoadBE32(base + cur);
      cur += 4u;
      if (apply && LoadBE32(base + 0x832BD6E0u) != val) {
        dirty |= 32768u;
        StoreBE32(base + 0x832BD6E0u, val);
        StoreBE32(base + 0x832BD7F4u, dirty);
      }
      mask &= ~0x8000u;
      if (mask == 0u) {
        ctx.r3.u64 = cur;
        ctx.r1.u32 = saved_r1;
        ctx.lr = saved_lr;
        return;
      }
    }
    if (mask & 0x10000u) {
      if (apply) {
        const float x = LoadBEF32(base + cur + 0u);
        const float y = LoadBEF32(base + cur + 4u);
        const float z = LoadBEF32(base + cur + 8u);
        const float ox = LoadBEF32(base + 0x832BD6F0u + 0u);
        const float oy = LoadBEF32(base + 0x832BD6F0u + 4u);
        const float oz = LoadBEF32(base + 0x832BD6F0u + 8u);
        if (!(x == ox && y == oy && z == oz)) {
          dirty |= 65536u;
          std::memcpy(base + 0x832BD6F0u, base + cur, 12u);
          StoreBE32(base + 0x832BD7F4u, dirty);
        }
      }
      cur += 16u;
      mask &= ~0x10000u;
      if (mask == 0u) {
        ctx.r3.u64 = cur;
        ctx.r1.u32 = saved_r1;
        ctx.lr = saved_lr;
        return;
      }
    }
    if (mask & 0x20000u) {
      const float val = LoadBEF32(base + cur);
      cur += 4u;
      if (apply && !(LoadBEF32(base + 0x832BD6E4u) == val)) {
        dirty |= 131072u;
        StoreBEF32(base + 0x832BD6E4u, val);
        StoreBE32(base + 0x832BD7F4u, dirty);
      }
      mask &= ~0x20000u;
      if (mask == 0u) {
        ctx.r3.u64 = cur;
        ctx.r1.u32 = saved_r1;
        ctx.lr = saved_lr;
        return;
      }
    }
    if (mask & 0x40000u) {
      const float val = LoadBEF32(base + cur);
      cur += 4u;
      if (apply && !(LoadBEF32(base + 0x832BD6E8u) == val)) {
        dirty |= 262144u;
        StoreBEF32(base + 0x832BD6E8u, val);
        StoreBE32(base + 0x832BD7F4u, dirty);
      }
      mask &= ~0x40000u;
      if (mask == 0u) {
        ctx.r3.u64 = cur;
        ctx.r1.u32 = saved_r1;
        ctx.lr = saved_lr;
        return;
      }
    }
  }

  if (mask & 0x80000u) {
    uint32_t diff = 0u;
    uint8_t* dst = base + 0x832BD704u;
    for (int i = 0; i < 5; ++i) {
      uint32_t nv = 0, ov = 0;
      std::memcpy(&nv, base + cur + i * 4, 4);
      std::memcpy(&ov, dst + i * 4, 4);
      diff |= (nv ^ ov);
      std::memcpy(dst + i * 4, &nv, 4);
    }
    if (diff != 0u) {
      StoreBE32(base + 0x832BD7F4u, dirty | 524288u);
      sub_82B8A3C0(ctx, base);
    }
    cur += 20u;
    mask &= ~0x80000u;
    if (mask == 0u) {
      ctx.r3.u64 = cur;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
  }

  if ((mask & 0xFFu) != 0u) {
    ctx.r3.u64 = cur;
    ctx.r4.u64 = mask;
    sub_8266E798(ctx, base);
    cur = ctx.r3.u32;
  }

  ctx.r3.u64 = cur;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_8220E810: Object matrix scale-basis transform (74k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_8220E810) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_8220E810(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t out_va = ctx.r3.u32;
  const uint32_t obj_va = ctx.r4.u32;
  ctx.r1.u32 = saved_r1 - 272u;

  const uint32_t vtbl = LoadBE32(base + obj_va);
  ctx.r3.u64 = obj_va;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1272u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const float s = static_cast<float>(ctx.f1.f64);
  const float zero = LoadBEF32(base + 0x820F7680u);

  const uint32_t m_va = (obj_va + 144u) & ~0xFu;
  const __m128 m0 = LoadVec4BEUnaligned(base + m_va + 0u);
  const __m128 m1 = LoadVec4BEUnaligned(base + m_va + 16u);
  const __m128 m2 = LoadVec4BEUnaligned(base + m_va + 32u);
  const __m128 m3 = LoadVec4BEUnaligned(base + m_va + 48u);
  const __m128 vs = _mm_set1_ps(s);
  const __m128 v0 = _mm_set1_ps(zero);

  const __m128 r0 = _mm_add_ps(_mm_mul_ps(v0, m2), _mm_add_ps(_mm_mul_ps(v0, m1), _mm_mul_ps(vs, m0)));
  const __m128 r1 = _mm_add_ps(_mm_mul_ps(v0, m2), _mm_add_ps(_mm_mul_ps(vs, m1), _mm_mul_ps(v0, m0)));
  const __m128 r2 = _mm_add_ps(_mm_mul_ps(vs, m2), _mm_add_ps(_mm_mul_ps(v0, m1), _mm_mul_ps(v0, m0)));
  const __m128 r3 = _mm_add_ps(_mm_mul_ps(v0, m2), _mm_add_ps(_mm_mul_ps(v0, m1), _mm_add_ps(_mm_mul_ps(v0, m0), m3)));

  StoreVec4BEUnaligned(base + out_va + 0u, r0);
  StoreVec4BEUnaligned(base + out_va + 16u, r1);
  StoreVec4BEUnaligned(base + out_va + 32u, r2);
  StoreVec4BEUnaligned(base + out_va + 48u, r3);

  ctx.r3.u64 = out_va;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_8239EBA0: 4x4 matrix transform + rotation-to-quaternion (200k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_8239EBA0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_8239EBA0(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t obj_va = ctx.r3.u32;
  const uint32_t pos_out_va = ctx.r4.u32;
  const uint32_t quat_out_va = ctx.r5.u32;
  const uint32_t idx = ctx.r6.u32;

  const uint32_t b_va = (LoadBE32(base + obj_va + 8u) + (idx << 6)) & ~0xFu;
  const __m128 b0 = LoadVec4BEUnaligned(base + b_va + 0u);
  const __m128 b1 = LoadVec4BEUnaligned(base + b_va + 16u);
  const __m128 b2 = LoadVec4BEUnaligned(base + b_va + 32u);
  const __m128 b3 = LoadVec4BEUnaligned(base + b_va + 48u);

  const uint32_t tmp_va = saved_r1 - 160u;
  ctx.r1.u32 = saved_r1 - 320u;
  ctx.r3.u64 = tmp_va;
  ctx.r4.u64 = LoadBE32(base + obj_va + 20u);
  sub_8220E810(ctx, base);

  const __m128 a0 = LoadVec4BEUnaligned(base + tmp_va + 0u);
  const __m128 a1 = LoadVec4BEUnaligned(base + tmp_va + 16u);
  const __m128 a2 = LoadVec4BEUnaligned(base + tmp_va + 32u);
  const __m128 a3 = LoadVec4BEUnaligned(base + tmp_va + 48u);

  auto mul_row = [&](__m128 r, __m128 add_t) {
    return _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(r, r, _MM_SHUFFLE(2, 2, 2, 2)), a2),
                      _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(r, r, _MM_SHUFFLE(1, 1, 1, 1)), a1),
                                 _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(r, r, _MM_SHUFFLE(0, 0, 0, 0)), a0), add_t)));
  };
  const __m128 z = _mm_setzero_ps();
  const __m128 o0 = mul_row(b0, z);
  const __m128 o1 = mul_row(b1, z);
  const __m128 o2 = mul_row(b2, z);
  const __m128 o3 = mul_row(b3, a3);

  StoreVec4BEUnaligned(base + pos_out_va, o3);

  alignas(16) float r0[4], r1[4], r2[4];
  _mm_store_ps(r0, o0);
  _mm_store_ps(r1, o1);
  _mm_store_ps(r2, o2);

  const float m00 = r0[0], m01 = r0[1], m02 = r0[2];
  const float m10 = r1[0], m11 = r1[1], m12 = r1[2];
  const float m20 = r2[0], m21 = r2[1], m22 = r2[2];
  const float zero = LoadBEF32(base + 0x820F7680u);
  const float one = LoadBEF32(base + 0x8208E84Cu);
  const float half = LoadBEF32(base + 0x820EAA48u);
  const float trace = (m22 + m11) + m00;

  uint8_t* qp = base + quat_out_va;
  if (trace > zero) {
    const float s = std::sqrt(trace + one);
    const float inv = half / s;
    StoreBEF32(qp + 0, (m12 - m21) * inv);
    StoreBEF32(qp + 4, (m20 - m02) * inv);
    StoreBEF32(qp + 8, (m01 - m10) * inv);
    StoreBEF32(qp + 12, s * half);
  } else {
    int k = 0;
    if (m11 > m00) k = (m22 > m11) ? 2 : 1;
    else if (m22 > m00) k = 2;
    if (k == 0) {
      const float s = std::sqrt((m00 - (m11 + m22)) + one);
      const float inv = half / s;
      StoreBEF32(qp + 0, s * half);
      StoreBEF32(qp + 4, (m01 + m10) * inv);
      StoreBEF32(qp + 8, (m02 + m20) * inv);
      StoreBEF32(qp + 12, (m12 - m21) * inv);
    } else if (k == 1) {
      const float s = std::sqrt((m11 - (m22 + m00)) + one);
      const float inv = half / s;
      StoreBEF32(qp + 0, (m10 + m01) * inv);
      StoreBEF32(qp + 4, s * half);
      StoreBEF32(qp + 8, (m21 + m12) * inv);
      StoreBEF32(qp + 12, (m20 - m02) * inv);
    } else {
      const float s = std::sqrt((m22 - (m11 + m00)) + one);
      const float inv = half / s;
      StoreBEF32(qp + 0, (m20 + m02) * inv);
      StoreBEF32(qp + 4, (m21 + m12) * inv);
      StoreBEF32(qp + 8, s * half);
      StoreBEF32(qp + 12, (m01 - m10) * inv);
    }
  }

  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_82661098: Visible-list append & transformed AABB center (77k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82661098) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82661098(ctx, base);
    return;
  }
  AppendVisibleEntry82661098(base, ctx.r3.u32);
}

// ----------------------------------------------------------------------------
// sub_82668630: Camera/visibility update & culling loop (144k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82668630) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82668630(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t frame_r1 = saved_r1 - 272u;
  const uint32_t cam_va = ctx.r3.u32;
  const uint32_t mgr_va = LoadBE32(base + 0x83800D24u);
  ctx.r1.u32 = frame_r1;

  sub_82662CA0(ctx, base);
  const float f13 = LoadBEF32(base + 0x8309CF14u);
  const float f12 = LoadBEF32(base + 0x820EC264u);
  const float one = LoadBEF32(base + 0x8208E84Cu);
  if (f13 < f12) {
    const float k = LoadBEF32(base + 0x820F8C80u + 2832u);
    const float t = -std::fmaf(f13, k, -one);
    StoreBEF32(base + 0x8309CF18u, -std::fmaf(t, t, -one));
  } else {
    StoreBEF32(base + 0x8309CF18u, one);
  }

  ctx.r3.u64 = cam_va;
  sub_82B89380(ctx, base);
  std::memcpy(base + mgr_va + 144u, base + cam_va, 64u);
  ctx.r3.u64 = cam_va;
  sub_82660C18(ctx, base);

  StoreBE32(base + 0x83800CB4u, 6u);
  StoreBE32(base + 0x83764B90u - 1852u, 0u);

  const uint32_t ref_pos_va = frame_r1 + 96u;
  const uint32_t dir_va = frame_r1 + 112u;
  std::memcpy(base + ref_pos_va, base + mgr_va + 176u, 16u);
  std::memcpy(base + dir_va, base + mgr_va + 192u, 16u);

  const int8_t toggle = static_cast<int8_t>(base[0x83800CD3u]);
  const int8_t new_toggle = static_cast<int8_t>(1 - toggle);
  base[0x83800CD3u] = static_cast<uint8_t>(new_toggle);

  const uint32_t list_mgr = LoadBE32(base + 0x83800CD4u);
  const uint32_t list_begin = list_mgr + 26464u;
  const uint32_t list_end = LoadBE32(base + list_mgr + 26448u);
  ctx.r3.u64 = list_begin;
  ctx.r4.u64 = list_end;
  ctx.r5.s64 = static_cast<int32_t>(list_end - list_begin) >> 2;
  ctx.r6.u64 = base[frame_r1 + 80u];
  sub_826639A8(ctx, base);

  const uint32_t list_end2 = LoadBE32(base + list_mgr + 26448u);
  uint32_t accum = 0u;
  for (uint32_t p = list_begin; p != list_end2; p += 4u) {
    const uint32_t ent = LoadBE32(base + p);
    const uint32_t off = static_cast<uint32_t>(static_cast<int32_t>(new_toggle) + 24) * 4u;
    if (LoadBE32(base + ent + off) != accum) {
      ctx.r3.u64 = ent;
      ctx.r4.u64 = accum;
      sub_82664E80(ctx, base);
    }
    accum += LoadBE32(base + ent + 108u);
  }
  StoreBE32(base + list_mgr + 4u, accum);

  const uint32_t vis_hdr = mgr_va + 272u;
  const int32_t vis_count = static_cast<int32_t>(LoadBE32(base + vis_hdr) - vis_hdr - 16u) >> 2;
  if (vis_count > 0) {
    uint32_t slot = LoadBE32(base + 0x8309CF28u);
    for (int32_t i = 0; i < vis_count; ++i) {
      const uint32_t obj = LoadBE32(base + mgr_va + 288u + static_cast<uint32_t>(i) * 4u);
      ctx.r3.u64 = obj;
      ctx.r4.u64 = dir_va;
      ctx.r5.u64 = ref_pos_va;
      sub_826626A0(ctx, base);
      AppendVisibleEntry82661098(base, obj);

      const uint32_t sub = obj + slot * 800u;
      const uint32_t child = (base[sub + 201u] != 0u) ? (sub + 128u) : 0u;
      if ((LoadBE32(base + child + 256u) & 0xFFFFu) != 0u) {
        ctx.r3.u64 = child + 120u;
        ctx.r4.u64 = child;
        sub_825259B8(ctx, base);
        slot = LoadBE32(base + 0x8309CF28u);
      }
      ctx.r3.u64 = child;
      ctx.r4.u64 = obj;
      sub_8265B1C8(ctx, base);
    }
  }

  const uint32_t arr_begin = mgr_va + 288u;
  const uint32_t arr_end = LoadBE32(base + vis_hdr);
  ctx.r3.u64 = arr_begin;
  ctx.r4.u64 = arr_end;
  ctx.r5.s64 = static_cast<int32_t>(arr_end - arr_begin) >> 2;
  ctx.r6.u64 = base[0x83A37555u];
  sub_8266A560(ctx, base);

  ctx.r3.u64 = cam_va;
  ctx.r4.u64 = vis_hdr;
  sub_8266C5C8(ctx, base);

  StoreBEF32(base + mgr_va + 236u, LoadBEF32(base + cam_va + 116u));
  StoreBEF32(base + mgr_va + 240u, LoadBEF32(base + cam_va + 112u));

  if (base[0x83800B13u] != 0u) {
    base[0x83800B62u] = 1u;
    sub_825F8060(ctx, base);
  } else {
    base[0x83800B62u] = 0u;
  }
  ctx.r3.u64 = cam_va;
  sub_82B88F40(ctx, base);

  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_822924D8: 50-slot timer/effect update & distance check (99k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_822924D8) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_822924D8(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t out_va = ctx.r3.u32;
  const uint32_t pool_va = ctx.r4.u32;
  const uint32_t owner_va = ctx.r5.u32;

  if (static_cast<int32_t>(LoadBE32(base + owner_va + 240u)) == 1 ||
      base[LoadBE32(base + owner_va + 64u) + 945u] != 0u) {
    std::memset(base + (out_va & ~0xFu), 0, 16u);
    ctx.r3.u64 = out_va;
    return;
  }

  const uint32_t gptr = LoadBE32(base + LoadBE32(base + 0x83800BC8u) + 0x23A774u);
  const uint32_t seed_lo = LoadBE32(base + gptr + 12u) & 0xFFFFu;
  const uint16_t salt = LoadBE16(base + LoadBE32(base + owner_va + 68u));
  const uint32_t rng = ((seed_lo ^ salt) * 12345u + 1u) & 0xFFFFu;
  StoreBE32(base + 0x8373CB80u, rng);
  const float rval = static_cast<float>(static_cast<int32_t>(rng)) * LoadBEF32(base + 0x820F8C80u + 228u);
  const float thresh = LoadBEF32(base + LoadBE32(base + owner_va + 236u) + 716u);
  if (!(rval < thresh)) {
    std::memset(base + (out_va & ~0xFu), 0, 16u);
    ctx.r3.u64 = out_va;
    return;
  }

  const uint32_t frame_r1 = saved_r1 - 592u;
  ctx.r1.u32 = frame_r1;
  const uint32_t timer_obj = LoadBE32(base + 0x83800C50u);
  const uint32_t now = LoadBE32(base + timer_obj + 8u);
  const float zero = LoadBEF32(base + 0x820F7680u);
  const uint32_t base_list = LoadBE32(base + pool_va + 8u);

  uint32_t active[50];
  int32_t active_count = 0;
  bool any_new = false;
  for (uint32_t i = 0; i < 50u; ++i) {
    const uint32_t slot = base_list + i * 32u + 32u;
    const int32_t dur = static_cast<int32_t>(LoadBE32(base + slot + 20u));
    const bool alive = (dur < 0) || (LoadBE32(base + timer_obj + 8u) < (LoadBE32(base + slot + 24u) + static_cast<uint32_t>(dur)));
    if (!alive) {
      StoreBEF32(base + slot + 16u, zero);
      StoreBE32(base + slot + 20u, 0u);
      StoreBE32(base + slot + 24u, 0u);
      std::memset(base + (slot & ~0xFu), 0, 16u);
    } else {
      if (LoadBE32(base + slot + 24u) == now) any_new = true;
      active[active_count++] = slot;
    }
  }

  if (any_new && active_count > 0) {
    const uint32_t scratch = saved_r1 - 304u;
    for (int32_t i = 0; i < active_count; ++i) {
      const uint32_t slot = active[i];
      const __m128 spos = LoadVec4BEUnaligned(base + (slot & ~0xFu));
      const uint32_t ent = LoadBE32(base + owner_va + 64u);
      const __m128 epos = LoadVec4BEUnaligned(base + ((ent + 608u) & ~0xFu));
      const __m128 dvec = _mm_sub_ps(spos, epos);
      const float dist_sq = Dot3(dvec, dvec);
      const float dist = (dist_sq == 0.0f) ? 0.0f : (dist_sq * (1.0f / std::sqrt(dist_sq)));
      if (dist < LoadBEF32(base + slot + 16u)) {
        StoreBE32(base + scratch + 160u, LoadBE16(base + owner_va + 248u));
        StoreBE32(base + scratch + 164u, 0u);
        StoreBE32(base + scratch + 168u, 5u);
        const __m128 eoff = LoadVec4BEUnaligned(base + ((ent + 592u) & ~0xFu));
        const __m128 delta1 = _mm_sub_ps(epos, spos);
        const __m128 delta2 = _mm_sub_ps(_mm_add_ps(epos, eoff), spos);
        if (Dot3(delta2, delta2) < Dot3(delta1, delta1)) {
          const uint32_t src_va = LoadBE32(base + ent + 644u) + 4u;
          StoreBEF32(base + scratch + 128u, LoadBEF32(base + src_va + 0u));
          StoreBEF32(base + scratch + 132u, LoadBEF32(base + src_va + 4u));
          StoreBEF32(base + scratch + 136u, LoadBEF32(base + src_va + 8u));
          StoreBE32(base + scratch + 140u, ((src_va & 0xFu) == 0u) ? LoadBE32(base + src_va + 12u) : 0u);
        } else {
          std::memset(base + scratch + 128u, 0, 16u);
        }
        const __m128 neg_d = _mm_xor_ps(dvec, _mm_castsi128_ps(_mm_set1_epi32(static_cast<int32_t>(0x80000000u))));
        const float nlen_sq = Dot3(neg_d, neg_d);
        __m128 norm = _mm_set1_ps(nlen_sq);
        if (nlen_sq != 0.0f) {
          float r = 1.0f / std::sqrt(nlen_sq);
          r = r + r * (0.5f - (nlen_sq * 0.5f) * (r * r));
          norm = _mm_mul_ps(neg_d, _mm_set1_ps(r));
        }
        StoreVec4BEUnaligned(base + scratch + 144u, norm);
        if (base[0x830A0559u] != 0u && LoadBE32(base + 0x83740D28u) != 0u) {
          ctx.r3.u64 = LoadBE32(base + pool_va + 16u) + 32u;
          ctx.r4.u64 = scratch + 128u;
          sub_825FB2E0(ctx, base);
        }
      }
    }
  }

  std::memset(base + (out_va & ~0xFu), 0, 16u);
  ctx.r3.u64 = out_va;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_82BB1AC8: Havok ray-vs-triangle intersection (97k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82BB1AC8) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82BB1AC8(ctx, base);
    return;
  }
  const uint32_t hit_out_va = ctx.r3.u32;
  const uint32_t tri_va = ctx.r4.u32;
  const uint32_t ray_va = ctx.r5.u32;
  const uint32_t res_va = ctx.r6.u32;

  HavokProfilePush(ctx, base, 0x82074EC8u);

  const __m128 v0 = LoadVec4BEUnaligned(base + ((tri_va + 16u) & ~0xFu));
  const __m128 v1 = LoadVec4BEUnaligned(base + ((tri_va + 32u) & ~0xFu));
  const __m128 v2 = LoadVec4BEUnaligned(base + ((tri_va + 48u) & ~0xFu));
  __m128 n = Cross3(_mm_sub_ps(v1, v0), _mm_sub_ps(v2, v0));
  const float plane_d = Dot3(v0, n);

  const __m128 p0 = LoadVec4BEUnaligned(base + (ray_va & ~0xFu));
  const __m128 p1 = LoadVec4BEUnaligned(base + ((ray_va + 16u) & ~0xFu));
  const float d0 = Dot3(n, p0) - plane_d;
  const float d1 = Dot3(n, p1) - plane_d;
  const float eps = LoadBEF32(base + 0x8211499Cu);

  bool hit = false;
  if ((d1 * d0 < eps) || (d0 == eps && d1 != eps)) {
    const float t = d0 / (d0 - d1);
    const float max_t = LoadBEF32(base + res_va + 20u);
    if (t < max_t) {
      const float n_len_sq = Dot3(n, n);
      const float tol = n_len_sq * LoadBEF32(base + 0x82074EC4u);
      const __m128 ones = LoadVec4BEUnaligned(base + 0x8207A460u);
      const __m128 vt = _mm_set1_ps(t);
      const __m128 hit_p = _mm_add_ps(_mm_mul_ps(vt, p1), _mm_mul_ps(_mm_sub_ps(ones, vt), p0));
      const __m128 a = _mm_sub_ps(v1, hit_p);
      const __m128 b = _mm_sub_ps(v0, hit_p);
      if (!(Dot3(Cross3(b, a), n) < tol)) {
        const __m128 c = _mm_sub_ps(v2, hit_p);
        if (!(Dot3(Cross3(a, c), n) < tol)) {
          if (!(Dot3(Cross3(c, b), n) < tol)) {
            StoreBEF32(base + res_va + 20u, t);
            if (!(d0 > eps)) {
              const __m128 sign = LoadVec4BEUnaligned(base + 0x82000FA0u);
              n = _mm_xor_ps(n, sign);
            }
            const float inv = LoadBEF32(base + 0x8208E84Cu) / std::sqrt(Dot3(n, n));
            n = _mm_mul_ps(n, _mm_set1_ps(inv));
            StoreBE32(base + res_va + 16u, 0xFFFFFFFFu);
            StoreVec4BEUnaligned(base + (res_va & ~0xFu), n);
            hit = true;
          }
        }
      }
    }
  }

  HavokProfilePush(ctx, base, 0x821149E0u);
  base[hit_out_va] = hit ? 1u : 0u;
}

// ----------------------------------------------------------------------------
// sub_82D07280: Audio/timeline event & curve evaluator loop (296k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82D07280) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82D07280(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t frame_r1 = saved_r1 - 240u;
  ctx.r1.u32 = frame_r1;

  const uint32_t mgr_va = ctx.r3.u32;
  const uint32_t group_va = ctx.r4.u32;
  const uint32_t prev_t_va = ctx.r5.u32;
  const uint32_t target_va = ctx.r7.u32;
  const float cur_t = static_cast<float>(ctx.f1.f64);
  const uint32_t group_id = LoadBE32(base + group_va);

  StoreBE32(base + frame_r1 + 88u, 0u);
  StoreBE32(base + frame_r1 + 92u, 0u);
  StoreBE32(base + frame_r1 + 96u, 0u);
  bool started_batch = false;

  const uint32_t begin = LoadBE32(base + group_va + 24u);
  const uint32_t end = LoadBE32(base + group_va + 28u);
  const float default_val = LoadBEF32(base + 0x8211499Cu);
  uint32_t last_track = 0u;

  for (uint32_t it = begin; it != end; it += 4u) {
    const uint32_t track = LoadBE32(base + it);
    if (track == last_track) continue;
    last_track = track;

    const uint32_t track_target = LoadBE32(base + track + 12u);
    if (target_va != track_target && target_va != 0u && track_target != 0u) continue;

    const int32_t type = static_cast<int32_t>(LoadBE32(base + track + 16u));
    StoreBEF32(base + frame_r1 + 84u, default_val);

    if (type == 1 || type == 2) {
      if (target_va != 0u && type == 1) continue;
      const uint32_t obj = LoadBE32(base + track + 0u);
      if (LoadBE16(base + obj + 24u) == 0u) {
        if (type != 1) continue;
        const int32_t param = static_cast<int32_t>(LoadBE32(base + track + 4u));
        if (!((param >= 24 && param <= 28) || param == 0 || param == 1)) continue;
      }
      float val = default_val;
      const uint32_t c_end = LoadBE32(base + track + 24u);
      for (uint32_t c = LoadBE32(base + track + 20u); c != c_end; c += 20u) {
        if (LoadBE32(base + c + 4u) == group_id) {
          val += EvalCurve82D04478(ctx, base, c + 8u, cur_t);
        }
      }
      StoreBEF32(base + frame_r1 + 84u, val);
      uint32_t batch_va = 0u;
      if (target_va == 0u && type != 1) {
        if (!started_batch) {
          ctx.r3.u64 = mgr_va;
          ctx.r4.u64 = group_va;
          ctx.r5.u64 = frame_r1 + 88u;
          sub_82D06250(ctx, base);
          started_batch = true;
        }
        batch_va = frame_r1 + 88u;
      }
      const uint32_t vtbl = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.r4.u64 = track;
      ctx.r5.u64 = LoadBE32(base + track + 4u);
      ctx.r6.u64 = group_id;
      ctx.r8.u64 = target_va;
      ctx.r9.u64 = batch_va;
      ctx.f1.f64 = static_cast<double>(val);
      ctx.ctr.u64 = LoadBE32(base + vtbl + 240u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    } else if (type == 0) {
      if (target_va != track_target) {
        if (target_va != 0u) continue;
        ctx.r3.u64 = group_va + 12u;
        ctx.r4.u64 = track_target;
        ctx.r5.u64 = frame_r1 + 80u;
        sub_82D050C8(ctx, base);
        if (base[frame_r1 + 80u] != 0u && ctx.r3.u32 != 0u) continue;
      }
      const float val = EvalCurve82D04478(ctx, base, LoadBE32(base + track + 20u) + 8u, cur_t);
      StoreBEF32(base + frame_r1 + 84u, val);
      const uint32_t obj = LoadBE32(base + track + 0u);
      const uint32_t vtbl = LoadBE32(base + obj);
      ctx.r3.u64 = obj;
      ctx.r4.s64 = static_cast<int16_t>(LoadBE32(base + track + 4u));
      ctx.r5.u64 = frame_r1 + 84u;
      ctx.r6.u64 = 4u;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    } else if (type == 4) {
      if (target_va != track_target) {
        if (target_va != 0u) continue;
        ctx.r3.u64 = group_va + 12u;
        ctx.r4.u64 = track_target;
        ctx.r5.u64 = frame_r1 + 81u;
        sub_82D050C8(ctx, base);
        if (base[frame_r1 + 81u] != 0u && ctx.r3.u32 != 0u) continue;
      }
      float val = default_val;
      const uint32_t c_end = LoadBE32(base + track + 24u);
      for (uint32_t c = LoadBE32(base + track + 20u); c != c_end; c += 20u) {
        if (LoadBE32(base + c + 4u) == group_id) {
          val += EvalCurve82D04478(ctx, base, c + 8u, cur_t);
        }
      }
      StoreBEF32(base + frame_r1 + 84u, val);
      ctx.r3.u64 = LoadBE32(base + track + 0u);
      ctx.r4.s64 = static_cast<int16_t>(LoadBE32(base + track + 4u));
      ctx.r5.u64 = frame_r1 + 84u;
      ctx.r6.u64 = 4u;
      sub_82CDAF60(ctx, base);
    } else {
      const uint32_t obj = LoadBE32(base + track + 0u);
      ctx.r3.u64 = obj;
      sub_82D1D018(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) == 0u) continue;
      float val = default_val;
      const uint32_t c_end = LoadBE32(base + track + 24u);
      for (uint32_t c = LoadBE32(base + track + 20u); c != c_end; c += 20u) {
        if (LoadBE32(base + c + 4u) == group_id) {
          val += EvalCurve82D04478(ctx, base, c + 8u, cur_t);
        }
      }
      StoreBEF32(base + frame_r1 + 84u, val);
      if (target_va == 0u && !started_batch) {
        ctx.r3.u64 = mgr_va;
        ctx.r4.u64 = group_va;
        ctx.r5.u64 = frame_r1 + 88u;
        sub_82D06250(ctx, base);
        started_batch = true;
      }
      ctx.r3.u64 = obj;
      ctx.r4.u64 = track;
      ctx.r5.u64 = LoadBE32(base + track + 4u);
      ctx.r6.u64 = group_id;
      ctx.r8.u64 = target_va;
      ctx.r9.u64 = frame_r1 + 88u;
      ctx.f1.f64 = static_cast<double>(val);
      sub_82D1D698(ctx, base);
    }
  }

  if (target_va != 0u) {
    for (uint32_t node = LoadBE32(base + mgr_va + 2368u); node != 0u; node = LoadBE32(base + node)) {
      if (LoadBE32(base + node + 8u) != group_id) continue;
      const uint32_t body = node + 4u;
      const uint32_t ev_va = body + 8u;
      ctx.r3.u64 = ev_va;
      ctx.f1.f64 = static_cast<double>(cur_t);
      sub_82D053F8(ctx, base);
      const uint32_t cur_idx = ctx.r3.u32;
      if (prev_t_va != 0u) {
        ctx.r3.u64 = ev_va;
        ctx.f1.f64 = static_cast<double>(LoadBEF32(base + prev_t_va));
        sub_82D053F8(ctx, base);
        if (ctx.r3.u32 == cur_idx) continue;
      }
      for (uint32_t l = LoadBE32(base + body + 20u); l != 0u; l = LoadBE32(base + l)) {
        const uint32_t listener = LoadBE32(base + l + 4u);
        const uint32_t vtbl = LoadBE32(base + listener);
        ctx.r3.u64 = listener;
        ctx.r4.u64 = cur_idx;
        ctx.r5.u64 = target_va;
        ctx.ctr.u64 = LoadBE32(base + vtbl + 4u);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      }
    }
  }

  for (uint32_t node = LoadBE32(base + mgr_va + 2400u); node != 0u; node = LoadBE32(base + node)) {
    const uint32_t id = LoadBE32(base + node + 4u);
    if (id > group_id) break;
    if (id != group_id) continue;
    ctx.r3.u64 = LoadBE32(base + node + 8u);
    ctx.r4.u64 = target_va;
    ctx.f1.f64 = static_cast<double>(cur_t);
    sub_82D1D4A8(ctx, base);
  }

  const uint32_t batch_head = LoadBE32(base + frame_r1 + 88u);
  if (batch_head != 0u) {
    StoreBE32(base + frame_r1 + 92u, batch_head);
    ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
    ctx.r4.u64 = batch_head;
    sub_82CBCB20(ctx, base);
  }

  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ----------------------------------------------------------------------------
// sub_82668AF0: Render-pass draw submission & state setup loop (621k samples)
// ----------------------------------------------------------------------------
REX_HOOK_RAW(sub_82668AF0) {
  if (!NativeCpuHooksEnabled() || !base) {
    __imp__sub_82668AF0(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t frame_r1 = saved_r1 - 1200u;
  ctx.r1.u32 = frame_r1;

  const uint32_t mesh_va = ctx.r3.u32;
  const uint32_t draw_info_va = ctx.r4.u32;
  const uint32_t arg_r5 = ctx.r5.u32;
  const uint32_t arg_r6 = ctx.r6.u32;
  const uint32_t arg_r7 = ctx.r7.u32;
  uint32_t lod = ctx.r8.u32 & 0xFFu;
  const uint8_t flag_r9 = ctx.r9.u8;
  const uint8_t flag_r10 = ctx.r10.u8;
  const float f31 = static_cast<float>(ctx.f1.f64);
  const uint32_t stack_arg9 = LoadBE32(base + frame_r1 + 1284u);
  const int32_t stack_arg10 = static_cast<int32_t>(LoadBE32(base + frame_r1 + 1292u));

  const uint32_t pass_type = LoadBE32(base + draw_info_va + 16u);
  const uint32_t global_cfg = 0x83800D20u;

  if (static_cast<int32_t>(LoadBE32(base + global_cfg - 4u)) == 3 && pass_type == 2u) {
    const uint32_t bias = LoadBE32(base + 0x8309CF1Cu);
    uint32_t cand = lod + bias;
    if (static_cast<int32_t>(cand) > 3) cand = 3u;
    const uint32_t cb = cand & 0xFFu;
    if (cb < 4u && (base[mesh_va + 74u] & (1u << cb)) != 0u) {
      lod = cb;
    }
  }

  const uint32_t mask = LoadBE32(base + 0x8309CF08u);
  if (((1u << pass_type) & mask) == 0u) {
    ctx.r3.s64 = 1;
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
    return;
  }

  StoreBE32(base + 0x8309CF00u, lod);
  if (base[0x83800C68u] != 0u) {
    ctx.r3.s64 = 0;
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
    return;
  }

  uint8_t allow_alpha = 1u;
  uint8_t allow_opaq = 1u;
  if (arg_r5 == 0x4F504151u) {
    allow_opaq = 0u;
  } else if (arg_r5 == 0x414C5048u) {
    allow_alpha = 0u;
  }

  const bool is_shadow_pass = (pass_type == 1u);
  const bool shadow_lod0 = is_shadow_pass && (lod == 0u);
  const bool non_shadow_lod = !(is_shadow_pass && lod != 0u);
  const uint32_t dev_va = LoadBE32(base + 0x832BCBB8u + 4u);

  if (base[0x83800D16u] != 0u) {
    base[dev_va + 10499u] = is_shadow_pass ? 0u : 1u;
    StoreBE64(base + dev_va + 16u, LoadBE64(base + dev_va + 16u) | 0x10000000ULL);
  }

  const uint32_t part_count = base[mesh_va + 73u];
  uint32_t inst_tbl_va = 0u;
  const int32_t inst_idx = static_cast<int32_t>(LoadBE32(base + 0x8309CF10u));
  if (inst_idx != -1 &&
      LoadBEF32(base + 0x83097AE8u) == LoadBEF32(base + 0x831FC350u + 20u)) {
    const uint32_t slot = LoadBE32(base + 0x8309CF28u);
    const uint32_t raw_ptr = LoadBE32(base + draw_info_va + (slot * 4u + lod + 6u) * 4u);
    if (raw_ptr != 0u) {
      const uint32_t aligned = raw_ptr & ~3u;
      inst_tbl_va = aligned + (static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + aligned)) * inst_idx + 1) * 4u);
    }
  }

  const uint32_t cam_data = LoadBE32(base + LoadBE32(base + 0x83800D24u) + 132u);
  std::memcpy(base + frame_r1 + 400u, base + cam_data + 32u, 16u);
  if (pass_type == 2u || pass_type == 3u || pass_type == 4u) {
    ctx.r3.u64 = mesh_va + 48u;
    ctx.r4.u64 = frame_r1 + 416u;
    sub_827989A0(ctx, base);
    ctx.r3.u64 = mesh_va + 48u;
    ctx.r4.u64 = frame_r1 + 416u;
    sub_827989A0(ctx, base);
    ctx.r3.u64 = mesh_va + 48u;
    ctx.r4.u64 = frame_r1 + 416u;
    sub_8276D2A0(ctx, base);
    ctx.r3.s64 = 0;
  } else {
    ctx.r3.s64 = 1;
  }
  sub_8276D8F0(ctx, base);

  uint32_t query_va = 0u;
  if (LoadBE32(base + global_cfg - 4u) == 0u && (pass_type == 2u || pass_type == 4u)) {
    ctx.r3.u64 = draw_info_va;
    sub_822A6EA8(ctx, base);
    query_va = ctx.r3.u32;
  }
  if (base[global_cfg - 9u] != 0u) {
    sub_8276CEF8(ctx, base);
  }

  uint32_t start_part = 0u;
  if (pass_type == 2u && base[mesh_va + 72u] == 0u && lod == 0u) {
    start_part = 1u;
  }

  if (start_part < part_count) {
    const float f30 = LoadBEF32(base + 0x820F7680u);
    const __m128 m0 = LoadVec4BEUnaligned(base + (mesh_va & ~0xFu));
    const __m128 m1 = LoadVec4BEUnaligned(base + ((mesh_va + 16u) & ~0xFu));
    const __m128 m2 = LoadVec4BEUnaligned(base + ((mesh_va + 32u) & ~0xFu));
    const __m128 m3 = LoadVec4BEUnaligned(base + ((mesh_va + 48u) & ~0xFu));

    for (uint32_t i = start_part; i < part_count; ++i) {
      const uint32_t part_va = LoadBE32(base + mesh_va + (i + 70u) * 4u);
      const uint16_t flags = LoadBE16(base + part_va + 92u);
      if (shadow_lod0 && (flags & 1u) != 0u) continue;

      if ((LoadBE32(base + 0x83A3B468u) & 1u) == 0u) {
        StoreBE32(base + 0x83A3B468u, LoadBE32(base + 0x83A3B468u) | 1u);
        uint32_t h = 0x811C9DC5u;
        const uint8_t* sp = base + 0x8212E380u;
        uint8_t ch = 68u;
        for (;;) {
          h = (h * 0x01000193u) ^ ch;
          ch = *++sp;
          if (ch == 0u) break;
        }
        StoreBE32(base + 0x83A3B46Cu, h);
      }

      const uint32_t sub_ptr = LoadBE32(base + part_va + (lod + 16u) * 4u);
      if (sub_ptr == 0u) continue;
      bool skip_flag2_check = false;
      if (!non_shadow_lod) {
        const uint32_t p1 = LoadBE32(base + part_va + 84u);
        const uint8_t p_idx = base[part_va + 94u];
        const uint32_t p2 = LoadBE32(base + LoadBE32(base + p1 + 100u) + 36u);
        skip_flag2_check = (LoadBE32(base + p2 + static_cast<uint32_t>(p_idx) * 112u + 100u) !=
                            LoadBE32(base + 0x83A3B46Cu));
      }
      if (!skip_flag2_check && (flags & 2u) == 0u) continue;

      const uint32_t cmd_va = (sub_ptr + 127u) & 0xFFFFFFF0u;
      if (cmd_va == 0u) continue;

      const uint32_t mode = (flags >> ((lod + 4u) * 2u)) & 3u;
      if (mode == 1u) {
        if (allow_opaq == 0u) continue;
        ctx.r3.u64 = 0u;
        ctx.r4.u64 = 0u;
        sub_82B8A368(ctx, base);
      } else if (mode == 2u) {
        if (allow_alpha == 0u) continue;
        ctx.r3.u64 = 0u;
        ctx.r4.u64 = 0u;
        sub_82B8A368(ctx, base);
      } else if (mode == 0u) {
        ctx.r3.u64 = 0u;
        ctx.r4.u64 = 0u;
        sub_82B8A368(ctx, base);
      } else if (mode == 3u) {
        if (static_cast<int32_t>(arg_r7) == -1) {
          ctx.r3.u64 = (arg_r5 != 0u) ? 1u : 0u;
          ctx.r4.u64 = allow_opaq;
        } else {
          ctx.r3.u64 = 0u;
          ctx.r4.u64 = 0u;
        }
        sub_82B8A368(ctx, base);
      }

      const __m128 p0 = LoadVec4BEUnaligned(base + (part_va & ~0xFu));
      const __m128 p1 = LoadVec4BEUnaligned(base + ((part_va + 16u) & ~0xFu));
      const __m128 p2 = LoadVec4BEUnaligned(base + ((part_va + 32u) & ~0xFu));
      const __m128 p3 = LoadVec4BEUnaligned(base + ((part_va + 48u) & ~0xFu));
      auto xform_row = [&](__m128 r, __m128 add_t) {
        return _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(r, r, _MM_SHUFFLE(2, 2, 2, 2)), m2),
                          _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(r, r, _MM_SHUFFLE(1, 1, 1, 1)), m1),
                                     _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(r, r, _MM_SHUFFLE(0, 0, 0, 0)), m0), add_t)));
      };
      const __m128 z = _mm_setzero_ps();
      const uint32_t wmat_va = frame_r1 + 144u;
      StoreVec4BEUnaligned(base + wmat_va + 0u, xform_row(p0, z));
      StoreVec4BEUnaligned(base + wmat_va + 16u, xform_row(p1, z));
      StoreVec4BEUnaligned(base + wmat_va + 32u, xform_row(p2, z));
      StoreVec4BEUnaligned(base + wmat_va + 48u, xform_row(p3, m3));

      if (base[global_cfg - 9u] != 0u) {
        if (static_cast<int32_t>(LoadBE32(base + global_cfg - 4u)) != 2) {
          const uint32_t hdr = LoadBE32(base + sub_ptr);
          uint32_t s_reg = LoadBE32(base + 0x83800000u + 4108u);
          if (hdr & 0x10000u) {
            StoreBE32(base + 0x83800000u + 4108u, s_reg | 1u);
            ctx.r3.u64 = (hdr >> 17) & 0xFu;
            sub_8276D220(ctx, base);
          } else {
            StoreBE32(base + 0x83800000u + 4108u, s_reg & ~1u);
          }
        }
        const uint32_t mat_flags = LoadBE32(base + part_va + 88u);
        ctx.r3.u64 = mat_flags;
        ctx.r4.u64 = (flags & 4u) ? ((mat_flags >> 24) & 0xFFu) : 0xFFu;
        sub_8276D090(ctx, base);
      }

      uint32_t inst_obj = 0u;
      if (inst_tbl_va != 0u) inst_obj = LoadBE32(base + inst_tbl_va + i * 4u);
      if (inst_tbl_va != 0u && inst_obj != 0u) {
        if (non_shadow_lod) {
          const uint32_t tmat_va = frame_r1 + 336u;
          Transpose4x4Raw(base + wmat_va, base + tmat_va, 3);
          std::memcpy(base + frame_r1 + 384u, base + 0x8216E800u, 16u);
          ctx.r3.u64 = dev_va;
          ctx.r4.u64 = 8u;
          ctx.r5.u64 = tmat_va;
          ctx.r6.u64 = 4u;
          ctx.r7.u64 = 0x2000000000000000ULL;
          sub_8291D260(ctx, base);
        }
        ctx.r3.u64 = dev_va;
        ctx.r4.u64 = inst_obj;
        sub_82926AC8(ctx, base);
        continue;
      }

      if (non_shadow_lod) {
        const uint32_t c_hdr = LoadBE32(base + cmd_va);
        const uint32_t src_mat = (c_hdr & 0x800u) ? LoadBE32(base + cmd_va + 32u) : (cmd_va + 32u);
        std::memcpy(base + frame_r1 + 272u, base + (src_mat & ~0xFu), 64u);
        ctx.r3.u64 = cmd_va;
        ctx.r4.u64 = wmat_va;
        ctx.r5.u64 = 2u;
        ctx.r6.u64 = 1u;
        sub_82B908F8(ctx, base);
      }

      uint32_t saved_tex_va = 0u;
      uint32_t tex_tbl = LoadBE32(base + part_va + 80u);
      uint32_t new_tex = 0u;
      if (tex_tbl != 0u) {
        const int8_t toggle = static_cast<int8_t>(base[0x83800CD3u]);
        new_tex = LoadBE32(base + tex_tbl + static_cast<uint32_t>(static_cast<int32_t>(toggle) + 22) * 4u);
      }
      if (new_tex != 0u) {
        const uint32_t hdr = LoadBE32(base + cmd_va);
        const uint32_t ext_va = (hdr & 0x200000u) ? (cmd_va + LoadBE32(base + cmd_va + 28u)) : 0u;
        saved_tex_va = LoadBE32(base + ext_va + 20u);
        ctx.r3.u64 = sub_ptr;
        ctx.r4.u64 = new_tex;
        sub_826678A0(ctx, base);
      }

      if ((LoadBE32(base + cmd_va) & 0x400000u) == 0u) {
        ctx.r3.s64 = 0;
        ctx.r1.u32 = saved_r1;
        ctx.lr = saved_lr;
        return;
      }

      if (flag_r9 != 0u) {
        ctx.r3.u64 = sub_ptr;
        ctx.r4.u64 = frame_r1 + 416u;
        ctx.r5.u64 = frame_r1 + 624u;
        ctx.r6.u64 = frame_r1 + 832u;
        sub_82668970(ctx, base);
      }

      uint32_t saved_rs = 0u;
      uint32_t saved_5d4 = 0u;
      if (flag_r10 != 0u) {
        ctx.r3.u64 = cmd_va;
        ctx.r4.u64 = 48u;
        sub_82B8FE98(ctx, base);
        saved_rs = ctx.r3.u32;
        ctx.r3.u64 = cmd_va;
        ctx.r4.u64 = 48u;
        ctx.r5.u64 = stack_arg9;
        sub_82B8FE60(ctx, base);
        saved_5d4 = LoadBE32(base + 0x832BD3A0u + 48u);
        ctx.r3.u64 = 48u;
        ctx.r4.u64 = stack_arg9;
        sub_825D4F20(ctx, base);
      }

      if (stack_arg10 >= 0) {
        const float v0 = LoadBEF32(base + global_cfg) * f31;
        const float v1 = LoadBEF32(base + 0x8309CF20u) * f31;
        ctx.r3.u64 = dev_va;
        ctx.r4.u64 = std::bit_cast<uint32_t>(v0);
        sub_8238ABF8(ctx, base);
        ctx.r4.u64 = std::bit_cast<uint32_t>(v1);
        sub_8236B3B8(ctx, base);
      }

      ctx.r3.u64 = sub_ptr;
      ctx.r4.u64 = arg_r7;
      ctx.r5.u64 = arg_r6;
      sub_8266F670(ctx, base);

      if (non_shadow_lod) {
        ctx.r3.u64 = cmd_va;
        ctx.r4.u64 = frame_r1 + 272u;
        ctx.r5.u64 = 3u;
        ctx.r6.u64 = 1u;
        sub_82B908F8(ctx, base);
      }
      if (new_tex != 0u) {
        ctx.r3.u64 = sub_ptr;
        ctx.r4.u64 = saved_tex_va;
        sub_826678A0(ctx, base);
      }
      if ((LoadBE32(base + cmd_va) & 0x400000u) != 0u) {
        if (flag_r9 != 0u) {
          ctx.r3.u64 = sub_ptr;
          ctx.r4.u64 = frame_r1 + 416u;
          ctx.r5.u64 = frame_r1 + 624u;
          ctx.r6.u64 = frame_r1 + 832u;
          sub_82668A48(ctx, base);
        }
        if (flag_r10 != 0u) {
          ctx.r3.u64 = cmd_va;
          ctx.r4.u64 = 48u;
          ctx.r5.u64 = saved_rs;
          sub_82B8FE60(ctx, base);
          ctx.r3.u64 = 48u;
          ctx.r4.u64 = saved_5d4;
          sub_825D4F20(ctx, base);
        }
        if (stack_arg10 >= 0) {
          const uint32_t zbits = std::bit_cast<uint32_t>(f30);
          ctx.r3.u64 = dev_va;
          ctx.r4.u64 = zbits;
          sub_8238ABF8(ctx, base);
          sub_8236B3B8(ctx, base);
        }
      }
    }
  }

  if (query_va != 0u) {
    ctx.r3.u64 = query_va;
    ctx.r4.u64 = 1u;
    sub_82926130(ctx, base);
  }
  StoreBE32(base + 0x8309CF00u, 0xFFFFFFFFu);

  ctx.r3.s64 = 1;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}
