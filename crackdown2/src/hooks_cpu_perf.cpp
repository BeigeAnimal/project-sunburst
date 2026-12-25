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

    for (uint32_t i = 0; i < n; ++i) {
      const float d0 = LoadBEF32(buf0 + pos0 * 4u);
      const float d1 = LoadBEF32(buf1 + pos1 * 4u);
      const float d2 = LoadBEF32(buf2 + pos2 * 4u);
      const float d3 = LoadBEF32(buf3 + pos3 * 4u);

      y0 = std::fmaf(a0, d0, -(b0 * y0));
      y1 = std::fmaf(a1, d1, -(b1 * y1));
      y2 = std::fmaf(a2, d2, -(b2 * y2));
      y3 = std::fmaf(a3, d3, -(b3 * y3));

      const float in_s = LoadBEF32(in_p);
      const float o0 = LoadBEF32(o0_p);
      const float o1 = LoadBEF32(o1_p);
      const float o2 = LoadBEF32(o2_p);

      const float s32 = y3 + y2;
      const float d01 = y0 - y1;
      const float s10 = y1 + y0;
      const float s321 = s32 + y1;
      const float d01p2 = d01 + y2;
      const float s10m2 = s10 - y2;
      const float d01m2 = d01 - y2;
      const float sum = s321 + y0;

      StoreBEF32(o0_p, (d01p2 - y3) + o0);
      StoreBEF32(o1_p, (s10m2 - y3) + o1);
      StoreBEF32(o2_p, (d01m2 + y3) + o2);

      const float h = sum * -0.5f;
      StoreBEF32(buf0 + pos0 * 4u, (y1 + h) + in_s);
      StoreBEF32(buf1 + pos1 * 4u, (y2 + h) + in_s);
      StoreBEF32(buf2 + pos2 * 4u, (y3 + h) + in_s);
      StoreBEF32(buf3 + pos3 * 4u, (y0 + h) + in_s);

      pos0 = (pos0 + 1u == max0) ? 0u : (pos0 + 1u);
      pos1 = (pos1 + 1u == max1) ? 0u : (pos1 + 1u);
      pos2 = (pos2 + 1u == max2) ? 0u : (pos2 + 1u);
      pos3 = (pos3 + 1u == max3) ? 0u : (pos3 + 1u);

      in_p += 4;
      o0_p += 4;
      o1_p += 4;
      o2_p += 4;
    }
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
      if (!(-(f92 * dist_scale) > max_type3_dist)) continue;
    }

    bool visible = true;
    if (obj[65] == 0u) {
      const float px = LoadBEF32(entry + 0);
      const float py = LoadBEF32(entry + 4);
      const float pz = LoadBEF32(entry + 8);
      float min_dot = px * planes[0].x + py * planes[0].y + pz * planes[0].z + planes[0].w;
      for (int32_t p = 1; p < num_planes; ++p) {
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
  uint32_t hold = LoadBE32(state + 56);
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
      hold += static_cast<uint32_t>(base[in_va++]) << bits;
      bits += 8u;
      hold += static_cast<uint32_t>(base[in_va++]) << bits;
      bits += 8u;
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
              } else {
                while (len >= 3u) {
                  dst[0] = from[0];
                  dst[1] = from[1];
                  dst[2] = from[2];
                  dst += 3;
                  from += 3;
                  len -= 3u;
                }
                if (len > 0u) {
                  dst[0] = from[0];
                  if (len > 1u) dst[1] = from[1];
                }
                out_va = static_cast<uint32_t>((dst + len) - base);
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
  hold &= (1u << bits) - 1u;

  StoreBE32(strm + 0, in_va);
  StoreBE32(strm + 4, (in_va < last_va) ? (5u + (last_va - in_va)) : (5u - (in_va - last_va)));
  StoreBE32(strm + 12, out_va);
  StoreBE32(strm + 16, (out_va < end_va) ? (257u + (end_va - out_va)) : (257u - (out_va - end_va)));
  StoreBE32(state + 56, hold);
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

  for (uint32_t i = 0; i < main_n; ++i) {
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
