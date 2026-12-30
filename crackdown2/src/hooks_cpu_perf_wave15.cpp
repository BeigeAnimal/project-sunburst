// crackdown2 - Wave 15 native C++/AVX2 replacements (132 strictly verified functions).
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
//   - Wave 12 staged (decompile_wave12.cpp):  +85 unique functions (+0.113%)
//   - Wave 13 staged (decompile_wave13.cpp):  +96 unique functions (+0.128%)
//   - Wave 14 staged (decompile_wave14.cpp): +114 unique functions (+0.152%)
//   - Wave 15 staged here:                   +132 unique functions (+0.176%)
//       - 33 functions from w15_p1.txt (209..67 callers)
//       - 33 functions from w15_p2.txt (67..61 callers)
//       - 33 functions from w15_p3.txt (61..54 callers)
//       - 33 functions from w15_p4.txt (53..50 callers)
//   - Cumulative if Waves 12 + 13 + 14 + 15 integrated: 671 / 74,987 (0.895%)
//       [462 / 74,987 (0.616%) in CPU-perf]
//   - 5% target by function count = 3,749 functions (3,078 remaining after Wave 15).
//
// Skipped / deferred items (same policy as Wave 14):
//   - Varargs thunks: sub_82A625A0 (1271), sub_82A5BF70 (888), sub_8264EDF8 (434),
//     sub_825D0CF0 (402), sub_8264ED78 (346), sub_829C2748 (320), sub_82F1A300 (290),
//     sub_8296EE40 (223), sub_82F1A3E8 (213), sub_82F1B480 (210).
//   - >200L functions: sub_82D9FB58 (665, 280L), sub_822F52C8 (405, 466L),
//     sub_8298F708 (396, 1624L), sub_8228FB80 (374, 950L), sub_8264CF78 (290, 310L),
//     sub_824388E8 (274, 227L), sub_82227420 (208, 235L), sub_82319330 (192, 755L),
//     sub_8277E660 (183, 415L), sub_822FCA80 (164, 320L).
//   - Heavy VMX: sub_824610F8 (69, 112L), sub_8276D2A0 (1000L), sub_827989A0 (1247L).
//
// Guarded by CD2_NO_CPU_PERF_HOOKS=1 to fall back to recompiled PPC implementations for A/B testing.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <bit>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>

#include <rex/ppc/hook.h>

namespace {

inline bool Wave15NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE15");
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

inline double LoadBEF64(const uint8_t* p) {
  return std::bit_cast<double>(LoadBE64(p));
}

inline __m128 LoadBEVec4(const uint8_t* base, uint32_t ea) {
  const uint32_t aligned = ea & ~0xFu;
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  const __m128i raw = _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + aligned));
  return _mm_castsi128_ps(_mm_shuffle_epi8(raw, swap));
}

inline void StoreBEVec4(uint8_t* base, uint32_t ea, __m128 vec) {
  const uint32_t aligned = ea & ~0xFu;
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  _mm_storeu_si128(reinterpret_cast<__m128i*>(base + aligned),
                   _mm_shuffle_epi8(_mm_castps_si128(vec), swap));
}

inline uint32_t PpcAtomicAddBE32(uint8_t* addr, uint32_t delta) {
  auto* atom = reinterpret_cast<std::atomic<uint32_t>*>(addr);
  uint32_t expected = atom->load(std::memory_order_acquire);
  for (;;) {
    const uint32_t old_val = _byteswap_ulong(expected);
    const uint32_t desired = _byteswap_ulong(old_val + delta);
    if (atom->compare_exchange_strong(expected, desired,
                                      std::memory_order_acq_rel,
                                      std::memory_order_acquire)) {
      return old_val;
    }
  }
}

}  // namespace

// ============================================================================
// Part 1: w15_p1.txt (33 functions, 209..67 callers)
// ============================================================================

// sub_827B0080 (crackdown2_recomp.168.cpp:14325, 189L, 209 callers)
REX_HOOK_RAW(sub_827B0080) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_827B0080(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 160u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31 = ctx.r3.u32;
  const uint32_t r24 = ctx.r4.u32;
  const uint32_t r30 = ctx.r5.u32;
  const uint32_t r29 = ctx.r6.u32;
  const uint32_t r27 = ctx.r7.u32;
  const uint32_t r26 = ctx.r8.u32;
  const uint32_t r25 = ctx.r9.u32;
  const uint32_t r28 = ctx.r10.u32;

  ctx.r3.u64 = r24;
  sub_82B93748(ctx, base);
  if (r30 == ctx.r3.u32) {
    StoreBE32(base + r30 + 40u, LoadBE32(base + r30 + 40u) + 1u);
  }

  const uint32_t a11 = LoadBE32(base + sp + 260u);
  const uint32_t a5 = LoadBE32(base + sp + 244u);
  const uint32_t a6 = LoadBE32(base + sp + 252u);
  StoreBE32(base + r31 + 80u, r28);
  StoreBE32(base + r31 + 92u, a11);
  StoreBE32(base + r31 + 84u, a5);
  StoreBE32(base + r31 + 88u, a6);

  if (LoadBE32(base + r29) == 0u) {
    base[sp + 87u] = 1u;
    ctx.r3.u64 = r31;
    ctx.r4.u64 = r28;
    ctx.r5.u64 = a5;
    ctx.r6.u64 = a6;
    ctx.r7.u64 = r29;
    ctx.r8.u64 = r27;
    ctx.r9.u64 = r26;
    ctx.r10.u64 = r25;
    sub_827A5538(ctx, base);
  }

  ctx.r3.u64 = 1023u;
  ctx.r4.u64 = 0x82580578u;
  ctx.r5.u64 = 0x82580578u;
  ctx.r6.u64 = 0u;
  sub_82B925F8(ctx, base);

  ctx.r3.u64 = r30;
  ctx.r4.u64 = r24;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 0u;
  ctx.r7.u64 = 0u;
  sub_82B930E8(ctx, base);

  StoreBE16(base + r30 + 22u, 3u);
  StoreBE32(base + r30 + 32u, 0x8214E50Cu);

  ctx.r3.u64 = r31;
  REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + r31) + 4u));
  StoreBE32(base + r30 + 16u, ctx.r3.u32);

  ctx.r3.u64 = r31;
  REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + r31) + 28u));
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    ctx.r3.u64 = r31;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + r31) + 40u));
    ctx.r3.u64 = r31;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + r31) + 44u));
    StoreBE32(base + 0x837747D0u + ((r24 << 2) & 0xFFFFFFFCu), ctx.r3.u32);
  }

  ctx.r1.u32 = old_r1;
}

// sub_82DB3D70 (crackdown2_recomp.33.cpp:27287, 200L, 99 callers)
REX_HOOK_RAW(sub_82DB3D70) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82DB3D70(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint8_t tag = base[self];

  if (tag == 5u) {
    const uint32_t obj = LoadBE32(base + self + 4u);
    if (LoadBE32(base + obj + 16u) == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    if (base[arg + 124u] > 6u) {
      ctx.r3.u64 = 1u;
      return;
    }
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    ctx.r3.u64 = sp + 80u;
    ctx.r4.u64 = LoadBE32(base + obj);
    sub_82DB39C0(ctx, base);
    const uint8_t ok = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
    const uint64_t bits = LoadBE64(base + sp + 80u);
    ctx.r1.u32 = old_r1;
    if (ok == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    if ((bits & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL &&
        (bits & 0x000FFFFFFFFFFFFFULL) != 0ULL) {
      ctx.r3.u64 = 0u;
      return;
    }
    const double d = std::bit_cast<double>(bits);
    const double zero = LoadBEF64(base + 0x82023950u);
    ctx.r3.u64 = (d != zero) ? 1u : 0u;
    return;
  }
  if (tag == 3u) {
    const uint64_t bits = LoadBE64(base + self + 8u);
    if ((bits & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL &&
        (bits & 0x000FFFFFFFFFFFFFULL) != 0ULL) {
      ctx.r3.u64 = 0u;
      return;
    }
    const double d = std::bit_cast<double>(bits);
    const double zero = LoadBEF64(base + 0x82023950u);
    ctx.r3.u64 = (d != zero) ? 1u : 0u;
    return;
  }
  if (tag == 4u) {
    ctx.r3.u64 = LoadBE32(base + self + 8u) != 0u ? 1u : 0u;
    return;
  }
  if (tag == 2u) {
    ctx.r3.u64 = base[self + 4u];
    return;
  }
  if (tag == 6u || tag == 8u) {
    ctx.r3.u64 = LoadBE32(base + self + 4u) != 0u ? 1u : 0u;
    return;
  }
  if (tag == 7u) {
    sub_8221E8E0(ctx, base);
    ctx.r3.u64 = ctx.r3.u32 != 0u ? 1u : 0u;
    return;
  }
  ctx.r3.u64 = (tag == 11u) ? 1u : 0u;
}

// sub_8220B588 (crackdown2_recomp.206.cpp:217, 185L, 89 callers)
REX_HOOK_RAW(sub_8220B588) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8220B588(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r30 = ctx.r3.u32;
  sub_822CA300(ctx, base);
  const uint32_t r31 = ctx.r3.u32;
  if (r31 == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const uint32_t inner = LoadBE32(base + r31 + 588u);
  ctx.r3.u64 = inner;
  REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + inner) + 212u));
  if ((ctx.r3.u32 & 0xFFu) == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + r31 + 720u)) == 3 || base[r30 + 405u] != 0u) {
    ctx.r3.u64 = 1u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = r30;
  sub_822CA300(ctx, base);
  const uint32_t p1 = ctx.r3.u32 != 0u ? LoadBE32(base + ctx.r3.u32 + 588u) : 0u;
  const uint32_t g = LoadBE32(base + 0x83800F88u);
  if (g == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const uint32_t r6 = g + 124u;
  const uint32_t g136 = LoadBE32(base + g + 136u);
  if (g136 == 0u || (g136 - 28u) == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + p1 + 12u);
  ctx.r4.u64 = g136 - 28u;
  sub_82847088(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = r30;
  sub_822CA300(ctx, base);
  const uint32_t p2 = ctx.r3.u32 != 0u ? LoadBE32(base + ctx.r3.u32 + 588u) : 0u;
  const uint32_t r11 = LoadBE32(base + r6 + 12u);
  if (r11 == 0u || (r11 - 28u) == 0u) {
    // Preserve original guest null-vtable call verbatim.
    ctx.r3.u64 = 0u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + 0u) + 140u));
  } else {
    ctx.r3.u64 = LoadBE32(base + p2 + 12u);
    ctx.r4.u64 = r11 - 28u;
    sub_82847088(ctx, base);
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + ctx.r3.u32) + 140u));
  }
  ctx.r1.u32 = old_r1;
}

// sub_8291BD98 (crackdown2_recomp.67.cpp:17219, 69L, 75 callers)
REX_HOOK_RAW(sub_8291BD98) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8291BD98(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t v = (LoadBE32(base + self + 12024u) & 0xFFFFFFE0u) | (ctx.r4.u32 & 0x1Fu);
  const uint32_t flags = LoadBE32(base + self + 12028u);
  StoreBE32(base + self + 12024u, v);
  if ((flags & 0x80000000u) == 0u) return;

  uint32_t out = v;
  if ((flags & 0x40000000u) == 0u) {
    const uint32_t hi =
        (std::rotl((v & 0x1010u) | ((v << 4) & 0xFFFF0u), 12) & 0xFFFF0000u) & 0xEFEFFFFFu;
    out = hi | (v & 0xFFFFu);
  }
  StoreBE32(base + self + 10552u, out);
  StoreBE32(base + self + 10584u, out);
  StoreBE32(base + self + 10588u, out);
  StoreBE32(base + self + 10592u, out);
  StoreBE64(base + self + 16u, LoadBE64(base + self + 16u) | 1031ULL);
}

// sub_82A6F2E8 (crackdown2_recomp.158.cpp:21176, 107L, 75 callers)
REX_HOOK_RAW(sub_82A6F2E8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A6F2E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t r10 = LoadBE32(base + self + 8u);
  const uint32_t code = (r10 >> 7) & 0x7Fu;
  if (code >= 83u && code <= 95u) {
    ctx.r3.u64 = 0u;
    return;
  }
  if ((r10 & 0x02000000u) != 0u) {
    if (LoadBE32(base + self) != 0u || LoadBE32(base + self + 4u) != 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
  }
  uint32_t node = LoadBE32(base + self + 4u);
  while (node != 0u) {
    if (LoadBE32(base + node + 16u) != 0u) {
      const uint32_t nf = LoadBE32(base + node);
      if ((nf & 0x40000000u) != 0u || (nf & 0x0E000000u) != 0u) {
        ctx.r3.u64 = 0u;
        return;
      }
    }
    node = LoadBE32(base + node + 8u);
  }
  ctx.r3.u64 = 1u;
}

// sub_82D9ECE8 (crackdown2_recomp.102.cpp:28524, 124L, 75 callers)
REX_HOOK_RAW(sub_82D9ECE8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D9ECE8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t raw = LoadBE32(base + src);
  const uint32_t tag = raw & 3u;
  const uint32_t obj = raw & ~3u;
  uint32_t alloc = 0u;
  if (tag == 0u) {
    alloc = LoadBE32(base + 0x832EBA64u);
  } else if (tag == 1u) {
    ctx.r3.u64 = src;
    sub_82D989D8(ctx, base);
    alloc = ctx.r3.u32;
  } else if (tag == 2u) {
    alloc = LoadBE32(base + src + 4u);
  }

  const uint32_t def_alloc = LoadBE32(base + 0x832EBA64u);
  if (alloc == def_alloc) {
    StoreBE32(base + dst, obj);
    PpcAtomicAddBE32(base + obj + 4u, 1u);
  } else {
    const uint32_t hdr = LoadBE32(base + obj);
    const uint32_t len = hdr & 0x7FFFFFFFu;
    ctx.r3.u64 = dst;
    ctx.r4.u64 = def_alloc;
    ctx.r5.u64 = len;
    ctx.r6.u64 = hdr & 0x80000000u;
    sub_82D9DA08(ctx, base);
    const uint32_t new_obj = ctx.r3.u32;
    ctx.r3.u64 = new_obj + 8u;
    ctx.r4.u64 = obj + 8u;
    ctx.r5.u64 = len;
    sub_82F1E480(ctx, base);
    StoreBE32(base + dst, new_obj);
  }
  ctx.r3.u64 = dst;
  ctx.r1.u32 = old_r1;
}

// sub_82F17BE0 (crackdown2_recomp.176.cpp:32261, 129L, 75 callers) - memmove_s
REX_HOOK_RAW(sub_82F17BE0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F17BE0(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t dstsz = ctx.r4.u32;
  const uint32_t src = ctx.r5.u32;
  const uint32_t count = ctx.r6.u32;
  if (count == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  if (dst == 0u) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 22u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (src != 0u && dstsz >= count) {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = src;
    ctx.r5.u64 = count;
    sub_82F1E480(ctx, base);
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = dst;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = dstsz;
  sub_82F21F60(ctx, base);
  if (src == 0u) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 22u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (dstsz < count) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 34u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 34u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = 22u;
  ctx.r1.u32 = old_r1;
}

// sub_821FADB0 (crackdown2_recomp.39.cpp:110, 45L, 74 callers)
REX_HOOK_RAW(sub_821FADB0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_821FADB0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t target = ctx.r4.s32;
  const bool hit =
      static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + self + 376u))) == target ||
      static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + self + 584u))) == target ||
      static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + self + 792u))) == target ||
      static_cast<int32_t>(static_cast<int16_t>(LoadBE16(base + self + 1000u))) == target;
  ctx.r3.u64 = hit ? 1u : 0u;
}

// sub_828B2308 (crackdown2_recomp.156.cpp:15714, 119L, 74 callers)
REX_HOOK_RAW(sub_828B2308) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_828B2308(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31_in = ctx.r3.u32;
  const uint32_t g13020 = LoadBE32(base + 0x830A32DCu);
  if (static_cast<int32_t>(g13020) != -1) {
    const uint32_t obj = LoadBE32(base + 0x838016B0u);
    if (base[obj + 332u] != 0u) {
      ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
      ctx.r1.u32 = old_r1;
      return;
    }
  }
  ctx.r3.u64 = 5u;
  sub_8230FCE0(ctx, base);
  ctx.r3.u64 = 23u;
  ctx.r4.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
  ctx.r5.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
  sub_828950E8(ctx, base);
  const uint32_t obj = LoadBE32(base + 0x838016B0u);
  ctx.r3.u64 = obj + 334u;
  ctx.r4.u64 = r31_in;
  ctx.r5.u64 = 1023u;
  sub_82F1BDA8(ctx, base);
  StoreBE16(base + obj + 2380u, 0u);
  const uint32_t obj2 = LoadBE32(base + 0x838016B0u);
  StoreBE32(base + obj2 + 324u, 0u);
  uint32_t ea = obj2 + 1870u;
  for (int i = 0; i < 4; ++i) {
    ea += 512u;
    StoreBE16(base + ea, 0u);
  }
  base[obj2 + 333u] = 0u;
  const uint32_t seq = LoadBE32(base + 0x838016B4u);
  StoreBE32(base + obj2 + 328u, seq);
  StoreBE32(base + 0x838016B4u, seq + 1u);
  ctx.r3.u64 = LoadBE32(base + obj2 + 328u);
  ctx.r1.u32 = old_r1;
}

// sub_823E2D78 (crackdown2_recomp.83.cpp:4716, 127L, 74 callers)
REX_HOOK_RAW(sub_823E2D78) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823E2D78(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t hdr = LoadBE32(base + self + 16u);
  uint32_t r10 = 0u;
  const uint32_t buckets = LoadBE32(base + hdr + 36u);
  if (buckets == 0u) {
    const uint32_t count = LoadBE32(base + hdr + 48u);
    if (count == 0u) {
      ctx.r3.u64 = 0u;
      return;
    }
    uint32_t found = 0u;
    uint32_t slot = 0u;
    const uint32_t entries = LoadBE32(base + hdr + 52u);
    const uint32_t hashes = LoadBE32(base + hdr + 56u);
    const uint32_t key = LoadBE32(base + self);
    uint32_t entry_ptr = entries;
    uint32_t hash_off = 0u;
    do {
      if (static_cast<int32_t>(LoadBE32(base + entry_ptr)) != -1) {
        ++r10;
        if (LoadBE32(base + hashes + hash_off) == key) {
          if (found == idx) {
            ctx.r3.u64 = entries + (slot << 3);
            return;
          }
          ++found;
        }
      }
      ++slot;
      entry_ptr += 8u;
      hash_off += 4u;
    } while (r10 < count);
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t key = LoadBE32(base + self);
  uint32_t cur = LoadBE32(base + buckets + ((key << 2) & 0xFFFFFFFCu));
  if (static_cast<int32_t>(cur) == -1) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t nexts = LoadBE32(base + hdr + 68u);
  while (r10 != idx) {
    ++r10;
    cur = LoadBE32(base + nexts + ((cur << 2) & 0xFFFFFFFCu));
    if (static_cast<int32_t>(cur) == -1) {
      ctx.r3.u64 = 0u;
      return;
    }
  }
  const uint32_t entries = LoadBE32(base + hdr + 52u);
  ctx.r3.u64 = entries + ((cur << 3) & 0xFFFFFFF8u);
}

// sub_82614F80 (crackdown2_recomp.85.cpp:10284, 60L, 73 callers)
REX_HOOK_RAW(sub_82614F80) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82614F80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + self + 8u);
  while (node != 0u) {
    const uint32_t pool = LoadBE32(base + self + 4u);
    const uint32_t next = LoadBE32(base + node + 4u);
    const uint32_t write_idx = LoadBE32(base + pool + 16u);
    const uint32_t arr = LoadBE32(base + pool + 20u);
    StoreBE32(base + arr + ((write_idx << 2) & 0xFFFFFFFCu), node);
    const uint32_t write_idx2 = LoadBE32(base + pool + 16u);
    const uint32_t cap = LoadBE32(base + pool + 4u);
    const uint32_t used = LoadBE32(base + pool + 8u);
    StoreBE32(base + pool + 8u, used - 1u);
    const uint32_t next_idx = write_idx2 + 1u;
    StoreBE32(base + pool + 16u, next_idx < cap ? next_idx : 0u);
    node = next;
  }
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 8u, 0u);
}

// sub_82470DA8 (crackdown2_recomp.194.cpp:6194, 62L, 72 callers)
REX_HOOK_RAW(sub_82470DA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82470DA8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t head = LoadBE32(base + self + 4u);
  uint32_t cur = LoadBE32(base + head);
  StoreBE32(base + head, head);
  const uint32_t head2 = LoadBE32(base + self + 4u);
  StoreBE32(base + head2 + 4u, head2);
  const uint32_t sentinel = LoadBE32(base + self + 4u);
  StoreBE32(base + self + 8u, 0u);
  while (cur != sentinel) {
    const uint32_t next = LoadBE32(base + cur);
    ctx.r3.u64 = cur;
    sub_8264DCF8(ctx, base);
    cur = next;
    if (cur == LoadBE32(base + self + 4u)) break;
  }
  ctx.r3.u64 = LoadBE32(base + self + 4u);
  sub_8264DCF8(ctx, base);
  StoreBE32(base + self + 4u, 0u);
  ctx.r1.u32 = old_r1;
}

// sub_82AD6068 (crackdown2_recomp.93.cpp:20449, 88L, 72 callers)
REX_HOOK_RAW(sub_82AD6068) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82AD6068(ctx, base);
    return;
  }
  const uint32_t item = ctx.r4.u32;
  const uint32_t list = ctx.r5.u32;
  const uint32_t flags = LoadBE32(base + item + 8u);
  if ((flags & 0x04000000u) != 0u) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  StoreBE32(base + item + 8u, flags | 0x04000000u);
  uint32_t arr = 0u;
  bool need_grow = false;
  if ((LoadBE32(base + list + 4u) & 1u) != 0u) {
    need_grow = true;
  } else {
    const uint32_t hdr = LoadBE32(base + list) & ~1u;
    arr = hdr - 4u;
    if (arr == 0u || LoadBE32(base + arr + 8u) + 1u > LoadBE32(base + arr + 12u)) {
      need_grow = true;
    }
  }
  if (need_grow) {
    ctx.r3.u64 = list;
    ctx.r4.u64 = 1u;
    sub_82AFC528(ctx, base);
    arr = ctx.r3.u32;
  }
  const uint32_t count = LoadBE32(base + arr + 8u);
  StoreBE32(base + arr + 8u, count + 1u);
  StoreBE32(base + arr + (((count + 4u) << 2) & 0xFFFFFFFCu), item);
  ctx.r1.u32 = old_r1;
}

// sub_822B8228 (crackdown2_recomp.21.cpp:1779, 97L, 72 callers)
REX_HOOK_RAW(sub_822B8228) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_822B8228(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t begin = LoadBE32(base + self + 64u);
  const uint32_t end = LoadBE32(base + self + 68u);
  const uint32_t count = static_cast<uint32_t>(static_cast<int32_t>(end - begin) >> 2);
  const uint32_t idx = ctx.r6.u32;
  if (count <= idx) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r29 = ctx.r4.u32;
  const uint64_t f31_bits = ctx.f1.u64;
  StoreBE32(base + sp + 80u, 0u);
  StoreBE32(base + sp + 84u, 0u);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = 3u;
  sub_82887B90(ctx, base);

  StoreBE64(base + sp + 88u, f31_bits);
  const uint32_t vec_base = LoadBE32(base + self + 64u);
  const uint32_t elem = LoadBE32(base + vec_base + ((idx << 2) & 0xFFFFFFFCu));
  const uint32_t sub_obj = LoadBE32(base + LoadBE32(base + elem + 4u) + 264u);
  if (sub_obj != 0u) {
    ctx.r3.u64 = sub_obj;
    ctx.r4.u64 = r29;
    ctx.r5.u64 = sp + 80u;
    ctx.r6.u64 = 2u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + sub_obj) + 64u));
  }
  ctx.r3.u64 = sp + 80u;
  sub_82887B00(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_822472B0 (crackdown2_recomp.11.cpp:628, 135L, 72 callers) - strcpy_s
REX_HOOK_RAW(sub_822472B0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_822472B0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t dst = ctx.r3.u32;
  uint32_t rem = ctx.r4.u32;
  const uint32_t src = ctx.r5.u32;
  if (dst == 0u || rem == 0u) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 22u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (src == 0u) {
    base[dst] = 0u;
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 22u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const void* nul = std::memchr(base + src, 0, rem);
  if (nul == nullptr) {
    base[dst] = 0u;
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 34u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 34u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const size_t copy_len = static_cast<size_t>(static_cast<const uint8_t*>(nul) - (base + src)) + 1u;
  std::memcpy(base + dst, base + src, copy_len);
  ctx.r3.u64 = 0u;
  ctx.r1.u32 = old_r1;
}

// sub_82D77CA8 (crackdown2_recomp.215.cpp:27007, 9L, 71 callers)
REX_HOOK_RAW(sub_82D77CA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D77CA8(ctx, base);
    return;
  }
  ctx.r4.u64 = 0x248C8000u;
  REX_MUSTTAIL return sub_8264DEF0(ctx, base);
}

// sub_82D9F280 (crackdown2_recomp.39.cpp:27959, 56L, 70 callers)
REX_HOOK_RAW(sub_82D9F280) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D9F280(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (base[self] >= 5u) {
    sub_82255748(ctx, base);
  }
  base[self] = 5u;
  const uint32_t obj = LoadBE32(base + src);
  StoreBE32(base + self + 4u, obj);
  StoreBE32(base + obj + 8u, LoadBE32(base + obj + 8u) + 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82C79C40 (crackdown2_recomp.120.cpp:24379, 86L, 70 callers)
REX_HOOK_RAW(sub_82C79C40) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82C79C40(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t new_ref = PpcAtomicAddBE32(base + self + 4u, 0xFFFFFFFFu) - 1u;
  if (new_ref == 0u) {
    ctx.r3.u64 = self;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + self) + 4u));
    const uint32_t owner = ctx.r3.u32;
    ctx.r3.u64 = self;
    ctx.r4.u64 = 0u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + self)));
    ctx.r3.u64 = owner;
    ctx.r4.u64 = self;
    sub_82C83128(ctx, base);
  }
  ctx.r3.u64 = new_ref;
  ctx.r1.u32 = old_r1;
}

// sub_82902C38 (crackdown2_recomp.233.cpp:16645, 90L, 70 callers)
REX_HOOK_RAW(sub_82902C38) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82902C38(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + sp + 84u, self);
  const uint32_t mgr = LoadBE32(base + 0x83801960u);
  const uint32_t cs = mgr + 144u;
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);

  const uint32_t slot1 = mgr + ((LoadBE32(base + self + 4u) * 2u + LoadBE32(base + self + 8u)) * 12u);
  ctx.r3.u64 = slot1;
  ctx.r4.u64 = LoadBE32(base + LoadBE32(base + slot1 + 4u));
  ctx.r5.u64 = sp + 84u;
  sub_82902428(ctx, base);

  base[sp + 80u] = 0u;
  const uint32_t slot2 = mgr + ((LoadBE32(base + self + 4u) * 2u + LoadBE32(base + self + 8u)) * 12u);
  ctx.r3.u64 = slot2;
  ctx.r4.u64 = base[sp + 80u];
  ctx.r5.u64 = LoadBE32(base + self + 4u);
  ctx.r6.u64 = 0u;
  ctx.r7.u64 = sp + 80u;
  sub_821D3598(ctx, base);

  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_823882A0 (crackdown2_recomp.186.cpp:3349, 74L, 69 callers)
REX_HOOK_RAW(sub_823882A0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823882A0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t entry = self + idx;
  if (base[entry + 53u] != 0u) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t stride_off = idx * 44u;
  const uint32_t tab_base = 0x83A01CBCu;
  const uint32_t val_ptr = tab_base + stride_off;
  base[entry + 53u] = 1u;
  StoreBE32(base + sp + 80u, val_ptr);
  base[tab_base + 20u + stride_off] = base[0x820E2744u + idx];
  ctx.r3.u64 = self + 28u;
  ctx.r4.u64 = sp + 80u;
  sub_82904988(ctx, base);
  base[self + 24u] = 1u;
  ctx.r1.u32 = old_r1;
}

// sub_822B3898 (crackdown2_recomp.129.cpp:1525, 108L, 69 callers)
REX_HOOK_RAW(sub_822B3898) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_822B3898(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t mask = LoadBE32(base + self + 24u);
  const uint32_t bit = (idx & 0x20u) ? 0u : (1u << (idx & 0x3Fu));
  const uint32_t desc = 0x832A94E0u + (((idx * 3u) << 2) & 0xFFFFFFFCu);
  const uint32_t val_off = ((idx + 7u) << 2) & 0xFFFFFFFCu;
  const uint32_t depth_plus_1 = LoadBE32(base + 0x838015E0u) + 1u;
  StoreBE32(base + 0x838015E0u, depth_plus_1);

  ctx.fpscr.DisableFlushMode();
  if ((mask & bit) != 0u) {
    const double cur_f = static_cast<double>(LoadBEF32(base + self + val_off));
    const double diff = static_cast<double>(static_cast<float>(ctx.f1.f64 - cur_f));
    const double eps = static_cast<double>(LoadBEF32(base + desc + 4u));
    if (std::fabs(diff) < eps) {
      StoreBE32(base + 0x838015E0u, depth_plus_1 - 1u);
      ctx.r1.u32 = old_r1;
      return;
    }
  }
  StoreBE32(base + self + 24u, mask | bit);
  StoreBEF32(base + self + val_off, static_cast<float>(ctx.f1.f64));
  const uint32_t handle = LoadBE32(base + self + 8u);
  if (static_cast<int32_t>(handle) == -1) {
    StoreBE32(base + 0x838015E0u, depth_plus_1 - 1u);
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + desc);
  ctx.r5.u64 = handle;
  sub_82CD5AF8(ctx, base);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
  ctx.r1.u32 = old_r1;
}

// sub_828E3C00 (crackdown2_recomp.127.cpp:16637, 163L, 69 callers)
REX_HOOK_RAW(sub_828E3C00) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_828E3C00(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint64_t f31_bits = ctx.f1.u64;
  const uint32_t r29 = ctx.r3.u32;
  const uint32_t r28 = ctx.r4.u32;

  ctx.fpscr.DisableFlushMode();
  uint8_t init_flag = base[0x838017F0u];
  if (init_flag == 0u || base[0x838017F1u] != 0u) {
    const uint32_t obj = LoadBE32(base + 0x837C2FB0u + 144u);
    ctx.r3.u64 = obj;
    ctx.r5.u64 = 100u;
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x820EAA48u));
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + obj) + 8u));
    base[0x838017F1u] = 0u;
    init_flag = base[0x838017F0u];
  }
  if (init_flag == 0u) {
    ctx.r3.u64 = 36u;
    sub_8230FCE0(ctx, base);
    base[0x838017F0u] = 1u;
  }
  StoreBEF32(base + 0x838017F4u, static_cast<float>(std::bit_cast<double>(f31_bits)));
  if (static_cast<int32_t>(r29) > 0 && static_cast<int32_t>(r29) < 14) {
    const uint32_t count = LoadBE32(base + 0x838017ECu);
    if (static_cast<int32_t>(count) < 5) {
      const uint32_t off = (count << 2) & 0xFFFFFFFCu;
      if (LoadBE32(base + 0x837F86C8u + off) != r29 ||
          LoadBE32(base + 0x837F86DCu + off) != r28) {
        StoreBE32(base + 0x837F86C8u + off, r29);
        StoreBE32(base + 0x837F86DCu + off, r28);
        base[0x838017E7u] = 1u;
      }
      StoreBE32(base + 0x838017ECu, count + 1u);
    }
  } else {
    ctx.r3.u64 = r29;
    ctx.r4.u64 = r28;
    ctx.f1.u64 = f31_bits;
    sub_828E3D18(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F18048 (crackdown2_recomp.250.cpp:31483, 9L, 68 callers)
REX_HOOK_RAW(sub_82F18048) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F18048(ctx, base);
    return;
  }
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 10u;
  REX_MUSTTAIL return sub_82F25350(ctx, base);
}

// sub_82938470 (crackdown2_recomp.146.cpp:16538, 59L, 68 callers)
REX_HOOK_RAW(sub_82938470) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82938470(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    slot = LoadBE32(base + self + 12u) + ((static_cast<uint32_t>(idx) << 3) & 0xFFFFFFF8u) - 8u;
  } else {
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  const uint32_t top = LoadBE32(base + self + 8u);
  StoreBE32(base + top, LoadBE32(base + slot));
  StoreBE32(base + top + 4u, LoadBE32(base + slot + 4u));
  StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
  ctx.r1.u32 = old_r1;
}

// sub_82A2DEA0 (crackdown2_recomp.96.cpp:17291, 77L, 68 callers)
REX_HOOK_RAW(sub_82A2DEA0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A2DEA0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t io = LoadBE32(base + self + 24u);
  const uint32_t p = LoadBE32(base + io);
  base[p] = ctx.r4.u8;
  const uint32_t p2 = LoadBE32(base + io);
  const uint32_t rem = LoadBE32(base + io + 4u) - 1u;
  StoreBE32(base + io + 4u, rem);
  StoreBE32(base + io, p2 + 1u);
  if (rem != 0u) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  REX_CALL_INDIRECT_FUNC(LoadBE32(base + io + 12u));
  if (ctx.r3.s32 == 0) {
    const uint32_t vobj = LoadBE32(base + self);
    StoreBE32(base + vobj + 20u, 24u);
    ctx.r3.u64 = self;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + self)));
  }
  ctx.r1.u32 = old_r1;
}

// sub_8257DA80 (crackdown2_recomp.78.cpp:7522, 82L, 68 callers)
REX_HOOK_RAW(sub_8257DA80) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8257DA80(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t cur = LoadBE32(base + self + 296u);
  if (cur != 0u) {
    ctx.r3.u64 = cur;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + cur) + 12u));
    StoreBE32(base + self + 296u, 0u);
  }
  if (base[self + 1494u] != 0u) {
    uint32_t i = 0u;
    uint32_t slot = self + 164u;
    do {
      const uint32_t elem = LoadBE32(base + slot);
      if ((base[elem + 30u] & 0x40u) != 0u) {
        ctx.r3.u64 = elem;
        REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + elem) + 12u));
      }
      ++i;
      slot += 4u;
    } while (i < base[self + 1494u]);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82C964D0 (crackdown2_recomp.46.cpp:25834, 7L, 67 callers)
REX_HOOK_RAW(sub_82C964D0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82C964D0(ctx, base);
    return;
  }
  ctx.r3.u64 = REX_QUERY_TIMEBASE();
}

// sub_829B1CF0 (crackdown2_recomp.3.cpp:17482, 21L, 67 callers)
REX_HOOK_RAW(sub_829B1CF0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_829B1CF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 8u, ctx.r4.u32);
  StoreBE32(base + self + 12u, ctx.r5.u32);
  StoreBE32(base + self + 16u, ctx.r6.u32);
  StoreBE32(base + self + 4u, 1u);
  StoreBE32(base + self, 0x8202D754u);
}

// sub_82BE2658 (crackdown2_recomp.139.cpp:23168, 38L, 67 callers)
REX_HOOK_RAW(sub_82BE2658) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82BE2658(ctx, base);
    return;
  }
  ctx.fpscr.SetFlushMode(ctx.vscr.nj);
  const __m128 v = LoadBEVec4(base, ctx.r5.u32);
  const __m128 vx = _mm_shuffle_ps(v, v, _MM_SHUFFLE(0, 0, 0, 0));
  const __m128 vy = _mm_shuffle_ps(v, v, _MM_SHUFFLE(1, 1, 1, 1));
  const __m128 vz = _mm_shuffle_ps(v, v, _MM_SHUFFLE(2, 2, 2, 2));
  const __m128 r0 = LoadBEVec4(base, ctx.r4.u32);
  const __m128 r1 = LoadBEVec4(base, ctx.r4.u32 + 16u);
  const __m128 r2 = LoadBEVec4(base, ctx.r4.u32 + 32u);
  // Preserve non-FMA mul+add ordering matching recompiled simde_mm_add_ps(mul).
  __m128 acc = _mm_mul_ps(r0, vx);
  acc = _mm_add_ps(_mm_mul_ps(r1, vy), acc);
  acc = _mm_add_ps(_mm_mul_ps(r2, vz), acc);
  StoreBEVec4(base, ctx.r3.u32, acc);
}

// sub_82EEBB10 (crackdown2_recomp.155.cpp:29699, 51L, 67 callers)
REX_HOOK_RAW(sub_82EEBB10) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82EEBB10(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + self + 8u));
  StoreBE32(base + self, 0x820D3CECu);
  if (count <= 0) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  do {
    ctx.r3.u64 = self;
    sub_82EEB4C0(ctx, base);
  } while (static_cast<int32_t>(LoadBE32(base + self + 8u)) > 0);
  ctx.r1.u32 = old_r1;
}

// sub_828391B8 (crackdown2_recomp.111.cpp:14747, 53L, 67 callers)
REX_HOOK_RAW(sub_828391B8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_828391B8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t idx = ctx.r4.u32;
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) + 1u);
  ctx.r3.u64 = ctx.r3.u32 + 8u;
  ctx.r4.u64 = LoadBE32(base + 0x820E50A0u + ((idx << 3) & 0xFFFFFFF8u));
  ctx.r5.u64 = 0u;
  sub_82380118(ctx, base);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82380118 (crackdown2_recomp.28.cpp:2899, 76L, 67 callers)
REX_HOOK_RAW(sub_82380118) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82380118(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint8_t flag = static_cast<uint8_t>(ctx.r5.u32 & 0xFFu);
  const uint32_t depth_plus_1 = LoadBE32(base + 0x838015E0u) + 1u;
  const uint32_t handle = LoadBE32(base + self + 8u);
  StoreBE32(base + 0x838015E0u, depth_plus_1);
  if (static_cast<int32_t>(handle) == -1) {
    StoreBE32(base + 0x838015E0u, depth_plus_1 - 1u);
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = arg;
  ctx.r4.u64 = handle;
  if (flag != 0u) {
    ctx.r5.u64 = 4u;
    ctx.r6.u64 = 0x8282F9F0u;
    ctx.r7.u64 = self;
  } else {
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
  }
  sub_82CD9D58(ctx, base);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
  ctx.r1.u32 = old_r1;
}

// sub_8282BCC8 (crackdown2_recomp.192.cpp:14180, 88L, 67 callers)
REX_HOOK_RAW(sub_8282BCC8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8282BCC8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t count = ctx.r5.u32;
  if (base[self + 136u] != 199u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = base[out_ptr];
    ctx.r5.u64 = count;
    sub_8282C458(ctx, base);
    ctx.r3.u64 = 1u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = count;
  sub_8282DAB8(ctx, base);
  if (ctx.r3.u32 == count) {
    ctx.r3.u64 = self + 32u;
    ctx.r4.u64 = 8u;
    sub_828187C8(ctx, base);
    base[out_ptr] = ctx.r3.u8;
    ctx.r3.u64 = 1u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (base[self + 139u] == 1u) {
    StoreBE32(base + self + 36u, LoadBE32(base + self + 36u) - base[self + 134u]);
  }
  ctx.r3.u64 = 0u;
  ctx.r1.u32 = old_r1;
}

// ============================================================================
// Part 2: w15_p2.txt (33 functions, 67..61 callers)
// ============================================================================

// sub_823E2B80 (crackdown2_recomp.172.cpp:4482, 93L, 67 callers)
REX_HOOK_RAW(sub_823E2B80) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823E2B80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t hdr = LoadBE32(base + self + 16u);
  const uint32_t count = LoadBE32(base + hdr + 48u);
  uint32_t out = 0u;
  if (count == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  if ((LoadBE32(base + hdr + 4u) & 8u) == 0u) {
    uint32_t seen = 0u;
    uint32_t entry_ptr = LoadBE32(base + hdr + 52u);
    uint32_t hash_off = 0u;
    const uint32_t hashes = LoadBE32(base + hdr + 56u);
    const uint32_t key = LoadBE32(base + self);
    do {
      if (static_cast<int32_t>(LoadBE32(base + entry_ptr)) != -1) {
        ++seen;
        if (LoadBE32(base + hashes + hash_off) == key) {
          ++out;
        }
      }
      entry_ptr += 8u;
      hash_off += 4u;
    } while (seen < count);
    ctx.r3.u64 = out;
    return;
  }
  const uint32_t key = LoadBE32(base + self);
  const uint32_t buckets = LoadBE32(base + hdr + 36u);
  uint32_t cur = LoadBE32(base + buckets + ((key << 2) & 0xFFFFFFFCu));
  if (static_cast<int32_t>(cur) == -1) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t nexts = LoadBE32(base + hdr + 68u);
  do {
    cur = LoadBE32(base + nexts + ((cur << 2) & 0xFFFFFFFCu));
    ++out;
  } while (static_cast<int32_t>(cur) != -1);
  ctx.r3.u64 = out;
}

// sub_82938F50 (crackdown2_recomp.78.cpp:16827, 100L, 67 callers)
REX_HOOK_RAW(sub_82938F50) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82938F50(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t str = ctx.r4.u32;
  if (str == 0u) {
    StoreBE32(base + LoadBE32(base + self + 8u), 0u);
    StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
    ctx.r1.u32 = old_r1;
    return;
  }
  uint32_t p = str;
  while (base[p++] != 0u) {}
  const uint32_t len = (p - str) - 1u;
  const uint32_t hdr = LoadBE32(base + self + 16u);
  if (LoadBE32(base + hdr + 36u) >= LoadBE32(base + hdr + 32u)) {
    ctx.r3.u64 = self;
    sub_82947A98(ctx, base);
  }
  const uint32_t slot = LoadBE32(base + self + 8u);
  StoreBE32(base + slot, 4u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = str;
  ctx.r5.u64 = len;
  sub_8294AB28(ctx, base);
  StoreBE32(base + slot + 4u, ctx.r3.u32);
  StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
  ctx.r1.u32 = old_r1;
}

// sub_82945620 (crackdown2_recomp.54.cpp:18274, 134L, 67 callers)
REX_HOOK_RAW(sub_82945620) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82945620(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t state = ctx.r3.u32;
  uint32_t ptr = ctx.r4.u32;
  const uint32_t old_sz = ctx.r5.u32;
  const uint32_t new_sz = ctx.r6.u32;

  if (new_sz == 0u) {
    if (ptr == 0u) {
      ctx.r3.u64 = 0u;
      ctx.r1.u32 = old_r1;
      return;
    }
    ctx.r3.u64 = ptr;
    ctx.r4.u64 = old_sz;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + 0x83065650u));
    ptr = 0u;
  } else if (new_sz >= 0xFFFFFFFDu) {
    ctx.r3.u64 = state;
    ctx.r4.u64 = 0x82020F98u;
    sub_82945190(ctx, base);
  } else {
    ctx.r3.u64 = ptr;
    ctx.r4.u64 = old_sz;
    ctx.r5.u64 = new_sz;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + 0x8306564Cu));
    ptr = ctx.r3.u32;
    if (ptr == 0u) {
      if (state == 0u) {
        ctx.r3.u64 = 0u;
        ctx.r1.u32 = old_r1;
        return;
      }
      ctx.r3.u64 = state;
      ctx.r4.u64 = 4u;
      sub_82945850(ctx, base);
    }
  }
  if (state != 0u) {
    const uint32_t hdr1 = LoadBE32(base + state + 16u);
    StoreBE32(base + hdr1 + 36u, LoadBE32(base + hdr1 + 36u) - old_sz);
    const uint32_t hdr2 = LoadBE32(base + state + 16u);
    StoreBE32(base + hdr2 + 36u, new_sz + LoadBE32(base + hdr2 + 36u));
  }
  ctx.r3.u64 = ptr;
  ctx.r1.u32 = old_r1;
}

// sub_823CBF90 (crackdown2_recomp.251.cpp:4054, 49L, 66 callers)
REX_HOOK_RAW(sub_823CBF90) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823CBF90(ctx, base);
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x83800C58u);
  uint32_t it = LoadBE32(base + mgr + 0x0002C094u);
  const uint32_t end = LoadBE32(base + mgr + 0x0002C098u);
  if (it == end) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t want = LoadBE32(base + ctx.r3.u32);
  do {
    const uint32_t entry = LoadBE32(base + it);
    if (LoadBE32(base + LoadBE32(base + entry + 28u)) == want) {
      ctx.r3.u64 = entry + 12u;
      return;
    }
    it += 4u;
  } while (it != end);
  ctx.r3.u64 = 0u;
}

// sub_8243F860 (crackdown2_recomp.194.cpp:5648, 115L, 66 callers)
REX_HOOK_RAW(sub_8243F860) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8243F860(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t owner = ctx.r3.u32;
  uint32_t node = ctx.r4.u32;
  const uint32_t pool = 0x83818548u;
  for (;;) {
    const uint32_t next = LoadBE32(base + node + 56u);
    if (node == LoadBE32(base + owner + 8964u)) {
      base[owner + 8974u] = 1u;
      ctx.r3.u64 = 0u;
      ctx.r1.u32 = old_r1;
      return;
    }
    const uint32_t prev = LoadBE32(base + node + 8u);
    const uint32_t succ = LoadBE32(base + node + 4u);
    StoreBE32(base + prev + 4u, succ);
    const uint32_t succ2 = LoadBE32(base + node + 4u);
    StoreBE32(base + succ2 + 8u, LoadBE32(base + node + 8u));
    ctx.r3.u64 = node;
    ctx.r4.u64 = 0u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + node)));

    const uint32_t pool_start = LoadBE32(base + pool);
    if (node >= pool_start && node < pool_start + LoadBE32(base + pool + 12u)) {
      StoreBE32(base + node, LoadBE32(base + pool + 4u));
      StoreBE32(base + pool + 4u, node);
    } else {
      ctx.r3.u64 = node;
      sub_8264DCF8(ctx, base);
    }
    StoreBE32(base + pool + 24u, LoadBE32(base + pool + 24u) - 1u);
    node = next;
    if (node == 0u) break;
  }
  ctx.r3.u64 = 0u;
  ctx.r1.u32 = old_r1;
}

// sub_82390AA8 (crackdown2_recomp.42.cpp:3246, 138L, 66 callers)
REX_HOOK_RAW(sub_82390AA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82390AA8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint64_t init_mask = LoadBE64(base + self + 16u);
  StoreBE32(base + self + 24u, 0u);
  uint32_t depth_plus_1 = LoadBE32(base + 0x838015E0u) + 1u;
  StoreBE32(base + 0x838015E0u, depth_plus_1);
  if (init_mask != 0ULL) {
    uint64_t remaining = init_mask;
    while (remaining != 0ULL) {
      const uint32_t bit_idx = static_cast<uint32_t>(__builtin_ctzll(remaining));
      const uint64_t bit_mask = 1ULL << bit_idx;
      const uint64_t cur_mask = LoadBE64(base + self + 16u);
      if ((cur_mask & bit_mask) != 0ULL) {
        ctx.r3.u64 = self;
        ctx.r4.u64 = LoadBE32(base + 0x820E55D0u + 4u + bit_idx * 16u);
        ctx.r5.u64 = 0u;
        sub_82380118(ctx, base);
      }
      remaining &= ~bit_mask;
      if (bit_idx < 63u) {
        remaining &= LoadBE64(base + self + 16u);
      }
    }
    depth_plus_1 = LoadBE32(base + 0x838015E0u);
    StoreBE64(base + self + 16u, 0ULL);
  }
  const uint32_t handle = LoadBE32(base + self + 8u);
  if (static_cast<int32_t>(handle) == -1) {
    StoreBE32(base + 0x838015E0u, depth_plus_1 - 1u);
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = self;
  sub_82CD6018(ctx, base);
  ctx.r3.u64 = LoadBE32(base + self + 8u);
  sub_82CD6238(ctx, base);
  const uint32_t freed_handle = LoadBE32(base + self + 8u);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
  const uint32_t count = LoadBE32(base + 0x8377DD1Cu);
  StoreBE32(base + 0x8377DD1Cu, count + 1u);
  StoreBE32(base + 0x837C0130u + ((count << 2) & 0xFFFFFFFCu), freed_handle);
  StoreBE32(base + self + 8u, 0xFFFFFFFFu);
  ctx.r1.u32 = old_r1;
}

// sub_82C3CDA0 (crackdown2_recomp.27.cpp:26813, 82L, 65 callers)
REX_HOOK_RAW(sub_82C3CDA0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82C3CDA0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  if (key == 0u || static_cast<int32_t>(LoadBE32(base + self + 32u)) <= 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  uint32_t i = 0u;
  do {
    const uint32_t entry = LoadBE32(base + LoadBE32(base + self + 24u) + (i << 2));
    const uint32_t name = LoadBE32(base + entry + 16u);
    if (name != 0u) {
      ctx.r3.u64 = name;
      ctx.r4.u64 = key;
      sub_82F1D770(ctx, base);
      if (ctx.r3.s32 == 0) {
        const uint32_t entry2 = LoadBE32(base + LoadBE32(base + self + 24u) + (i << 2));
        ctx.r3.u64 = LoadBE32(base + entry2 + 20u);
        ctx.r1.u32 = old_r1;
        return;
      }
    }
    ++i;
  } while (i < LoadBE32(base + self + 32u));
  ctx.r3.u64 = 0u;
  ctx.r1.u32 = old_r1;
}

// sub_828C9608 (crackdown2_recomp.132.cpp:16110, 86L, 65 callers)
REX_HOOK_RAW(sub_828C9608) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_828C9608(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 176u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31 = ctx.r3.u32;
  const uint32_t r4_idx = ctx.r4.u32;
  const uint32_t r5_val = ctx.r5.u32;
  const uint32_t r30 = ctx.r6.u32;

  ctx.r3.u64 = sp + 112u;
  ctx.r4.u64 = 0x8216581Cu;
  ctx.r5.u64 = LoadBE32(base + 0x83091C50u + ((r4_idx << 2) & 0xFFFFFFFCu));
  ctx.r6.u64 = r5_val + 1u;
  sub_8264EDF8(ctx, base);

  const uint32_t s = ctx.r3.u32;
  const uint32_t cap = LoadBE32(base + s + 24u);
  const uint32_t str_ptr = (cap < 16u) ? (s + 4u) : LoadBE32(base + s + 4u);
  ctx.r3.u64 = r31;
  ctx.r4.u64 = str_ptr;
  ctx.r5.u64 = r30;
  ctx.r6.u64 = 0u;
  sub_828F2C10(ctx, base);

  if (LoadBE32(base + sp + 136u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + sp + 116u);
    sub_8264DCF8(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_828373B0 (crackdown2_recomp.227.cpp:14127, 126L, 65 callers)
REX_HOOK_RAW(sub_828373B0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_828373B0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r29 = ctx.r3.u32;
  const uint32_t r31 = ctx.r4.u32;
  const uint32_t r28 = ctx.r5.u32;
  uint32_t now = 0u;
  if (base[0x83800FB9u] != 0u) {
    now = LoadBE32(base + 0x8377ADD0u);
  } else {
    sub_82954E48(ctx, base);
    now = ctx.r3.u32;
  }
  const uint8_t force = base[r31 + 4u];
  if (force == 0u && base[r28] != 0u && (now - LoadBE32(base + r28 + 4u)) < 60000u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const uint32_t r30 = LoadBE32(base + r31 + 8u);
  const uint32_t id = LoadBE32(base + r31);
  bool go = (force != 0u);
  if (!go) {
    sub_82834CC0(ctx, base);
    go = ((ctx.r3.u32 & 0xFFu) != 0u);
  }
  uint8_t ok = 0u;
  if (go) {
    StoreBE32(base + sp + 80u, id);
    ctx.r3.u64 = r29;
    ctx.r4.u64 = sp + 80u;
    ctx.r5.u64 = 1u;
    ctx.r6.u64 = r30;
    ctx.r7.u64 = 0u;
    sub_82834BF0(ctx, base);
    ok = static_cast<uint8_t>(ctx.r3.u32 & 0xFFu);
  }
  if (ok != 0u) {
    StoreBE32(base + r28 + 4u, now);
    base[r28] = 1u;
    ctx.r3.u64 = 1u;
  } else {
    ctx.r3.u64 = 0u;
  }
  ctx.r1.u32 = old_r1;
}

// sub_824A42E8 (crackdown2_recomp.7.cpp:6594, 135L, 65 callers)
REX_HOOK_RAW(sub_824A42E8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_824A42E8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  if (LoadBE32(base + self + 20u) <= LoadBE32(base + self + 28u) + 1u) {
    sub_824A43C8(ctx, base);
  }
  const uint32_t head = LoadBE32(base + self + 24u);
  const uint32_t len = LoadBE32(base + self + 28u);
  const uint32_t cap = LoadBE32(base + self + 20u);
  uint32_t idx = head + len;
  if (cap <= idx) {
    idx -= cap;
  }
  const uint32_t off = (idx << 2) & 0xFFFFFFFCu;
  if (LoadBE32(base + LoadBE32(base + self + 16u) + off) == 0u) {
    sub_8264D680(ctx, base);
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = 4u;
    ctx.r4.u64 = 44u;
    sub_8264CF78(ctx, base);
    const uint32_t mem = ctx.r3.u32;
    sub_8264D4C8(ctx, base);
    const uint32_t tag = ctx.r3.u32;
    sub_8264D680(ctx, base);
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = tag;
    sub_8264D770(ctx, base);
    sub_8264D680(ctx, base);
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.r3.u64 = mem;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 44u;
    sub_82954CA0(ctx, base);
    StoreBE32(base + LoadBE32(base + self + 16u) + off, mem);
  }
  const uint32_t dst = LoadBE32(base + LoadBE32(base + self + 16u) + off);
  if (dst != 0u) {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = src;
    ctx.r5.u64 = 44u;
    sub_82F1E480(ctx, base);
  }
  StoreBE32(base + self + 28u, LoadBE32(base + self + 28u) + 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82F015A8 (crackdown2_recomp.114.cpp:28845, 11L, 64 callers)
REX_HOOK_RAW(sub_82F015A8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F015A8(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r3.u32, 0x820FAD9Cu);
}

// sub_82C405B0 (crackdown2_recomp.20.cpp:26008, 28L, 64 callers)
REX_HOOK_RAW(sub_82C405B0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82C405B0(ctx, base);
    return;
  }
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + ctx.r4.u32 + 4u));
  if (idx < 0 || idx >= static_cast<int32_t>(LoadBE32(base + ctx.r3.u32 + 4u))) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t arr = LoadBE32(base + ctx.r3.u32 + 8u);
  ctx.r3.u64 = LoadBE32(base + arr + ((static_cast<uint32_t>(idx) << 2) & 0xFFFFFFFCu));
}

// sub_82CD5AF8 (crackdown2_recomp.27.cpp:28320, 51L, 64 callers)
REX_HOOK_RAW(sub_82CD5AF8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82CD5AF8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 160u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  ctx.fpscr.DisableFlushMode();
  const float fv = static_cast<float>(ctx.f1.f64);
  StoreBEF32(base + sp + 80u, fv);
  StoreBE16(base + sp + 98u, 2u);
  StoreBE32(base + sp + 104u, LoadBE32(base + sp + 80u));
  StoreBE32(base + sp + 100u, ctx.r3.u32);
  StoreBE32(base + sp + 108u, ctx.r5.u32);
  sub_82CFDA38(ctx, base);
  ctx.r5.u64 = ctx.r3.u32 & 0xFFFFu;
  ctx.r4.u64 = sp + 96u;
  ctx.r3.u64 = LoadBE32(base + 0x832E12A0u);
  sub_82CFDB40(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_826536C8 (crackdown2_recomp.125.cpp:11559, 77L, 64 callers)
REX_HOOK_RAW(sub_826536C8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_826536C8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x8212CDC0u);
  StoreBE32(base + self + 48u, 0x82112C88u);
  StoreBE32(base + self + 24u, 0x8210B4D8u);
  StoreBE32(base + self + 28u, 0x8210BEB0u);
  StoreBE32(base + self + 56u, 0x82102E64u);
  ctx.r3.u64 = self + 28u;
  sub_8276F0C0(ctx, base);
  ctx.r3.u64 = self + 24u;
  sub_82F015A8(ctx, base);
  ctx.r3.u64 = self;
  sub_82F04768(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_829747C0 (crackdown2_recomp.141.cpp:19131, 94L, 64 callers)
REX_HOOK_RAW(sub_829747C0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_829747C0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t span = (LoadBE32(base + self + 104u) << 4) & 0xFFFFFFF0u;
  const uint32_t end = ptr + span;
  if (ptr >= end) return;

  ctx.fpscr.DisableFlushMode();
  const uint32_t iters = (((end - ptr) - 1u) >> 4) + 1u;
  const __m128 zero_v = _mm_set1_ps(LoadBEF32(base + 0x8211499Cu));
  const __m128 target_v = _mm_setr_ps(LoadBEF32(base + self + 36u), LoadBEF32(base + self + 40u),
                                      LoadBEF32(base + self + 44u), LoadBEF32(base + self + 48u));
  const __m128i swap_be32 = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  const __m128i zero_be_v = _mm_shuffle_epi8(_mm_castps_si128(zero_v), swap_be32);
  uint32_t p = ptr;
  const bool may_alias_target = (end > self + 36u) && (ptr < self + 52u);
  for (uint32_t i = 0u; i < iters; ++i, p += 16u) {
    const __m128 cur_v = _mm_castsi128_ps(
        _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(base + p)), swap_be32));
    const __m128 cmp_ref = may_alias_target
                               ? _mm_setr_ps(LoadBEF32(base + self + 36u), LoadBEF32(base + self + 40u),
                                             LoadBEF32(base + self + 44u), LoadBEF32(base + self + 48u))
                               : target_v;
    if (_mm_movemask_ps(_mm_cmpeq_ps(cur_v, cmp_ref)) == 0xF) {
      _mm_storeu_si128(reinterpret_cast<__m128i*>(base + p), zero_be_v);
    }
  }
}

// sub_82F17F20 (crackdown2_recomp.48.cpp:29465, 112L, 64 callers) - memmove
REX_HOOK_RAW(sub_82F17F20) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F17F20(ctx, base);
    return;
  }
  const int32_t dst_s = ctx.r3.s32;
  const int32_t src_s = ctx.r4.s32;
  if (dst_s == src_s) return;
  if (dst_s < src_s) {
    REX_MUSTTAIL return sub_82F1E480(ctx, base);
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  if (len != 0u) {
    std::memmove(base + dst, base + src, len);
  }
}

// sub_82930128 (crackdown2_recomp.56.cpp:18180, 117L, 64 callers)
REX_HOOK_RAW(sub_82930128) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82930128(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  uint64_t bits = ctx.r4.u64;
  uint32_t r5 = ctx.r5.u32;
  uint32_t r29 = ctx.r6.u32 - 4u;
  uint32_t out_ptr = LoadBE32(base + self + 48u);
  do {
    const uint32_t lz0 = static_cast<uint32_t>(std::countl_zero(bits));
    const uint32_t end_ptr = LoadBE32(base + self + 52u);
    r29 += (lz0 << 2) & 0xFFFFFFFCu;
    bits = (lz0 & 0x40u) ? 0ULL : (bits << lz0);
    const uint32_t ones = static_cast<uint32_t>(std::countl_zero(~bits));
    const uint32_t r28 = lz0 + r5;
    const uint32_t ones_bytes = (ones << 2) & 0xFFFFFFFCu;
    if (out_ptr + ones_bytes >= end_ptr) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = out_ptr;
      ctx.r5.u64 = r28;
      ctx.r6.u64 = r29;
      ctx.r7.u64 = ones;
      ctx.r8.u64 = 1u;
      sub_8292FE78(ctx, base);
      out_ptr = ctx.r3.u32;
      r29 += ones_bytes;
      r5 = ones + r28;
      bits = (ones & 0x40u) ? 0ULL : (bits << ones);
    } else {
      r5 = ones + r28;
      out_ptr += 4u;
      StoreBE32(base + out_ptr, (((ones - 1u) << 16) & 0xFFFF0000u) | r28);
      uint32_t rem = ones;
      do {
        r29 += 4u;
        const uint32_t val = LoadBE32(base + r29);
        bits <<= 1;
        out_ptr += 4u;
        StoreBE32(base + out_ptr, val);
      } while (--rem != 0u);
    }
  } while (bits != 0ULL);
  StoreBE32(base + self + 48u, out_ptr);
  ctx.r1.u32 = old_r1;
}

// sub_82727460 (crackdown2_recomp.119.cpp:12439, 175L, 64 callers)
REX_HOOK_RAW(sub_82727460) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82727460(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t elem = ctx.r4.u32;
  const uint32_t begin = LoadBE32(base + self + 4u);
  const uint32_t cap = (begin == 0u) ? 0u : static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + self + 12u) - begin) >> 3);
  const uint32_t len = static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + self + 8u) - begin) >> 3);
  if (len == cap) {
    const uint32_t cur_cap = (begin == 0u) ? 0u : static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + self + 12u) - begin) >> 3);
    ctx.fpscr.DisableFlushMode();
    const double f11 = static_cast<double>(static_cast<float>(static_cast<double>(static_cast<int64_t>(cur_cap))));
    const double f0 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    const double f13 = static_cast<double>(LoadBEF32(base + 0x820008C4u));
    const double f12 = static_cast<double>(LoadBEF32(base + 0x82114960u));
    const double f10 = static_cast<double>(static_cast<float>(f11 + f0));
    const double f9 = static_cast<double>(static_cast<float>(std::fma(f10, f13, f12)));
    const int64_t new_cap_64 = std::isnan(f9) ? INT64_MIN : ((f9 >= 0x1p63) ? LLONG_MAX : static_cast<int64_t>(f9));
    ctx.r3.u64 = self;
    ctx.r4.u64 = static_cast<uint32_t>(static_cast<uint64_t>(new_cap_64));
    sub_823FE570(ctx, base);
  }
  const uint32_t begin2 = LoadBE32(base + self + 4u);
  const uint32_t cap2 = (begin2 == 0u) ? 0u : static_cast<uint32_t>(static_cast<int32_t>(LoadBE32(base + self + 12u) - begin2) >> 3);
  const uint32_t end2 = LoadBE32(base + self + 8u);
  const uint32_t len2 = static_cast<uint32_t>(static_cast<int32_t>(end2 - begin2) >> 3);
  if (len2 < cap2) {
    if (end2 != 0u) {
      StoreBE32(base + end2, LoadBE32(base + elem));
      StoreBE32(base + end2 + 4u, LoadBE32(base + elem + 4u));
    }
    StoreBE32(base + self + 8u, end2 + 8u);
  } else {
    ctx.r3.u64 = self;
    ctx.r4.u64 = end2;
    ctx.r5.u64 = elem;
    sub_82727588(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82955DD0 (crackdown2_recomp.73.cpp:18422, 40L, 63 callers)
REX_HOOK_RAW(sub_82955DD0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82955DD0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  ctx.r4.u64 = 0u;
  __imp__NtSetEvent(ctx, base);
  if (ctx.r3.s32 < 0) {
    sub_829589D8(ctx, base);
    ctx.r3.u64 = 0u;
  } else {
    ctx.r3.u64 = 1u;
  }
  ctx.r1.u32 = old_r1;
}

// sub_823E30C0 (crackdown2_recomp.106.cpp:4286, 70L, 63 callers)
REX_HOOK_RAW(sub_823E30C0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823E30C0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t count = ctx.r5.u32;
  if (base[self + 160u] != 0u) {
    ctx.r3.u64 = self + 16u;
    sub_823E4000(ctx, base);
    StoreBE32(base + self + 156u, LoadBE32(base + self + 156u) + count);
    ctx.r3.u64 = count;
  } else {
    StoreBE32(base + sp + 80u, 0u);
    ctx.r3.u64 = LoadBE32(base + self + 4u);
    ctx.r6.u64 = sp + 80u;
    ctx.r7.u64 = 0u;
    sub_821D0DD8(ctx, base);
    ctx.r3.u64 = LoadBE32(base + sp + 80u);
  }
  ctx.r1.u32 = old_r1;
}

// sub_822C4B30 (crackdown2_recomp.146.cpp:1425, 105L, 63 callers)
REX_HOOK_RAW(sub_822C4B30) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_822C4B30(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  sub_8230B770(ctx, base);
  const uint32_t f0_bits = LoadBE32(base + 0x820F7680u);
  const uint32_t f13_bits = LoadBE32(base + 0x8208E84Cu);
  StoreBE32(base + self + 4u, f0_bits);
  StoreBE32(base + self + 8u, f0_bits);
  base[self + 20u] = 0u;
  base[self + 21u] = 1u;
  StoreBE32(base + self + 12u, f13_bits);
  base[self + 22u] = 0u;
  StoreBE32(base + self + 16u, f0_bits);
  base[self + 23u] = 0u;
  base[self + 24u] = 0u;
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
  StoreBE32(base + self + 40u, 0u);
  StoreBE32(base + self + 56u, f0_bits);
  base[self + 44u] = 0u;
  base[self + 60u] = 0u;
  StoreBE32(base + self + 72u, 0u);
  StoreBE32(base + self + 104u, ctx.r3.u32);
  StoreBE32(base + self + 128u, 0u);
  StoreBE32(base + self, 0x821637E0u);
  StoreBE32(base + self + 240u, f13_bits);
  StoreBE32(base + self + 244u, f13_bits);
  StoreBE32(base + self + 248u, f13_bits);
  base[self + 108u] = 1u;
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82E1A4E8 (crackdown2_recomp.225.cpp:29329, 122L, 63 callers)
REX_HOOK_RAW(sub_82E1A4E8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82E1A4E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  int32_t nbits = ctx.r4.s32;
  if (nbits <= 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  uint32_t out = 0u;
  do {
    const uint8_t avail = base[self + 21u];
    if (avail != 0u) {
      const uint8_t cur = base[self + 20u];
      if (nbits >= static_cast<int32_t>(avail)) {
        nbits -= static_cast<int32_t>(avail);
        base[self + 21u] = 0u;
        const uint32_t sh = static_cast<uint32_t>(nbits);
        out |= (sh & 0x20u) ? 0u : (static_cast<uint32_t>(cur) << (sh & 0x3Fu));
      } else {
        const uint8_t rem = static_cast<uint8_t>((avail - nbits) & 0xFFu);
        const uint32_t mask = (((rem & 0x20u) ? 0u : (1u << (rem & 0x3Fu))) + 255u) & 0xFFFFFFFFu;
        base[self + 21u] = rem;
        out |= (rem & 0x20u) ? 0u : (static_cast<uint32_t>(cur) >> (rem & 0x3Fu));
        base[self + 20u] = static_cast<uint8_t>(cur & mask);
        nbits = 0;
      }
    } else {
      base[self + 21u] = 0u;
      if (static_cast<int32_t>(LoadBE32(base + self + 48u) - LoadBE32(base + self + 44u)) < 1) {
        ctx.r3.u64 = self;
        ctx.r4.u64 = 1u;
        sub_82E19860(ctx, base);
      }
      const uint32_t pos = LoadBE32(base + self + 44u);
      const uint8_t byte_val = base[LoadBE32(base + self + 60u) + pos];
      StoreBE32(base + self + 44u, pos + 1u);
      base[self + 21u] = 8u;
      base[self + 20u] = byte_val;
    }
  } while (nbits > 0);
  ctx.r3.u64 = out;
  ctx.r1.u32 = old_r1;
}

// sub_82438138 (crackdown2_recomp.118.cpp:5848, 134L, 63 callers)
REX_HOOK_RAW(sub_82438138) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82438138(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 15u);
  base[self + 4u] = 0u;
  ctx.r4.u64 = LoadBE32(base + src + 20u);
  sub_82438C28(ctx, base);

  uint32_t i = 0u;
  while (LoadBE32(base + src + 20u) != 0u) {
    if (LoadBE32(base + src + 20u) <= i) {
      sub_82F15FD0(ctx, base);
    }
    const uint32_t src_buf = (LoadBE32(base + src + 24u) < 8u) ? (src + 4u) : LoadBE32(base + src + 4u);
    const uint32_t ch = LoadBE16(base + src_buf + (i << 1)) & 0xFFu;
    const uint32_t cap = LoadBE32(base + self + 24u);
    const uint32_t dst_buf1 = (cap < 16u) ? (self + 4u) : LoadBE32(base + self + 4u);
    const uint32_t dst_end = LoadBE32(base + self + 20u) + dst_buf1;
    const uint32_t dst_buf2 = (cap < 16u) ? (self + 4u) : LoadBE32(base + self + 4u);
    ctx.r3.u64 = self;
    ctx.r4.u64 = (dst_end == 0u) ? 0u : (dst_end - dst_buf2);
    ctx.r5.u64 = ch;
    sub_82438ED0(ctx, base);
    ++i;
    if (LoadBE32(base + src + 20u) <= i) break;
  }
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82959EA0 (crackdown2_recomp.161.cpp:18021, 5L, 62 callers)
REX_HOOK_RAW(sub_82959EA0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82959EA0(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_829589C0(ctx, base);
}

// sub_82BA8EC0 (crackdown2_recomp.170.cpp:23984, 31L, 62 callers)
REX_HOOK_RAW(sub_82BA8EC0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82BA8EC0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  StoreBE32(base + sp + 124u, ctx.r4.u32);
  ctx.r4.u64 = sp + 124u;
  ctx.r5.u64 = 4u;
  ctx.r6.u64 = 1u;
  sub_82BA8BB0(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_82B4FD48 (crackdown2_recomp.243.cpp:21227, 49L, 62 callers)
REX_HOOK_RAW(sub_82B4FD48) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B4FD48(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t alloc = ctx.r4.u32;
  StoreBE32(base + self + 12u, alloc);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self, 2u);
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = 8u;
  sub_82B2AFF0(ctx, base);
  StoreBE32(base + self + 8u, ctx.r3.u32);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82EEB470 (crackdown2_recomp.84.cpp:31660, 49L, 62 callers)
REX_HOOK_RAW(sub_82EEB470) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82EEB470(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + self + 4u);
  ctx.r3.u64 = (p == 0u) ? 0u : (p + 4u);
  __imp__RtlEnterCriticalSection(ctx, base);
  StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82B72C00 (crackdown2_recomp.161.cpp:22322, 55L, 62 callers)
REX_HOOK_RAW(sub_82B72C00) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B72C00(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  ctx.fpscr.DisableFlushMode();
  StoreBE32(base + sp + 80u, 0u);
  StoreBEF32(base + sp + 84u, static_cast<float>(ctx.f1.f64));
  StoreBE32(base + sp + 88u, 0u);
  StoreBEF32(base + sp + 92u, static_cast<float>(ctx.f2.f64));
  StoreBE32(base + sp + 96u, 0u);
  StoreBEF32(base + sp + 100u, static_cast<float>(ctx.f3.f64));
  StoreBE32(base + sp + 104u, 0u);
  StoreBEF32(base + sp + 108u, static_cast<float>(ctx.f4.f64));
  ctx.r6.u64 = LoadBE64(base + sp + 80u);
  ctx.r7.u64 = LoadBE64(base + sp + 88u);
  ctx.r8.u64 = LoadBE64(base + sp + 96u);
  ctx.r9.u64 = LoadBE64(base + sp + 104u);
  sub_82B72058(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_823D0ED0 (crackdown2_recomp.33.cpp:3772, 70L, 62 callers)
REX_HOOK_RAW(sub_823D0ED0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823D0ED0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint8_t preserve = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  const uint32_t len = ctx.r5.u32;
  if (preserve != 0u && LoadBE32(base + self + 24u) >= 16u) {
    const uint32_t old_buf = LoadBE32(base + self + 4u);
    if (len != 0u) {
      ctx.r3.u64 = self + 4u;
      ctx.r4.u64 = 16u;
      ctx.r5.u64 = old_buf;
      ctx.r6.u64 = len;
      sub_82F17BE0(ctx, base);
    }
    ctx.r3.u64 = old_buf;
    sub_8264DCF8(ctx, base);
  }
  StoreBE32(base + self + 20u, len);
  StoreBE32(base + self + 24u, 15u);
  base[self + 4u + len] = 0u;
  ctx.r1.u32 = old_r1;
}

// sub_82345D80 (crackdown2_recomp.75.cpp:3378, 97L, 62 callers)
REX_HOOK_RAW(sub_82345D80) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82345D80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint8_t tag = base[src];
  if (tag == 8u) {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;

    base[self + 8u] = 0u;
    const uint32_t p = LoadBE32(base + src + 4u);
    StoreBE32(base + self, p);
    if (p != 0u) {
      StoreBE32(base + p + 8u, (LoadBE32(base + p + 8u) + 1u) & 0x8FFFFFFFu);
    }
    StoreBE32(base + self + 4u, 0u);
    const uint32_t extra = LoadBE32(base + src + 8u);
    if (extra != 0u) {
      ctx.r3.u64 = self;
      ctx.r4.u64 = extra;
      ctx.r5.u64 = base[src + 12u] & 1u;
      sub_82DD1278(ctx, base);
    }
    ctx.r3.u64 = self;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (tag == 11u) {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    sub_82DB45D8(ctx, base);
    ctx.r3.u64 = self;
    ctx.r1.u32 = old_r1;
    return;
  }
  base[self + 8u] = 0u;
  StoreBE32(base + self, 0u);
  StoreBE32(base + self + 4u, 0u);
}

// sub_8227F388 (crackdown2_recomp.185.cpp:1183, 187L, 62 callers)
REX_HOOK_RAW(sub_8227F388) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8227F388(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_parent = ctx.r4.u32;
  const uint32_t old_parent = LoadBE32(base + self + 76u);
  if (old_parent == new_parent) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 240u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  if (old_parent != 0u) {
    ctx.r3.u64 = old_parent;
    ctx.r4.u64 = self;
    sub_82653D20(ctx, base);
  }
  StoreBE32(base + self + 76u, new_parent);
  StoreBE32(base + sp + 80u, self);
  ctx.r3.u64 = sp + 84u;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 124u;
  sub_82F21F60(ctx, base);

  uint8_t top = 1u;
  do {
    top = static_cast<uint8_t>(top - 1u);
    const uint32_t slot = static_cast<uint32_t>(top) << 2;
    const uint32_t cur = LoadBE32(base + sp + 80u + slot);
    const uint32_t child = LoadBE32(base + cur + 80u);
    if (child != 0u) {
      StoreBE32(base + sp + 80u + slot, child);
      top = static_cast<uint8_t>(top + 1u);
    }
    const uint32_t sibling = LoadBE32(base + cur + 84u);
    if (sibling != 0u) {
      StoreBE32(base + sp + 80u + (static_cast<uint32_t>(top) << 2), sibling);
      top = static_cast<uint8_t>(top + 1u);
    }
  } while (top != 0u);

  if (new_parent != 0u) {
    const uint32_t first_child = LoadBE32(base + new_parent + 80u);
    if (first_child == 0u) {
      StoreBE32(base + self + 76u, new_parent);
      StoreBE32(base + new_parent + 80u, self);
    } else {
      uint32_t walk = first_child;
      while (LoadBE32(base + walk + 84u) != 0u) {
        walk = LoadBE32(base + walk + 84u);
      }
      uint32_t cur = first_child;
      for (int32_t depth = 0; depth < 1000; ++depth) {
        if (cur == self) break;
        const uint32_t next = LoadBE32(base + cur + 84u);
        if (next == 0u) {
          StoreBE32(base + self + 76u, new_parent);
          StoreBE32(base + cur + 84u, self);
          break;
        }
        cur = next;
      }
    }
    uint32_t tail = LoadBE32(base + new_parent + 80u);
    while (tail != 0u) {
      tail = LoadBE32(base + tail + 84u);
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F18368 (crackdown2_recomp.6.cpp:30263, 7L, 61 callers)
REX_HOOK_RAW(sub_82F18368) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F18368(ctx, base);
    return;
  }
  ctx.r4.u64 = 1u;
  REX_MUSTTAIL return sub_82F18270(ctx, base);
}

// sub_82F27C78 (crackdown2_recomp.231.cpp:31750, 52L, 61 callers)
REX_HOOK_RAW(sub_82F27C78) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F27C78(ctx, base);
    return;
  }
  if (ctx.r3.u32 != 0u) {
    ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 16u);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_82F1EB18(ctx, base);
  StoreBE32(base + ctx.r3.u32, 22u);
  ctx.r3.u64 = 0u;
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = 0u;
  ctx.r6.u64 = 0u;
  ctx.r7.u64 = 0u;
  sub_82F25748(ctx, base);
  ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
  ctx.r1.u32 = old_r1;
}

// ============================================================================
// Part 3: w15_p3.txt (33 functions, 61..54 callers)
// ============================================================================

// sub_82A7AEF0 (crackdown2_recomp.63.cpp:19329, 59L, 61 callers)
REX_HOOK_RAW(sub_82A7AEF0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A7AEF0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31 = ctx.r4.u32;
  const uint32_t r30 = ctx.r5.u32;
  ctx.r4.u64 = 20u;
  ctx.r5.u64 = 26u;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  const uint32_t old_hdr = LoadBE32(base + node);
  StoreBE32(base + node + 12u, r31);
  StoreBE32(base + node, (old_hdr & 0xFE001FFFu) | 0x40000000u | ((r30 << 13) & 0x01FFE000u));
  StoreBE32(base + node + 8u, LoadBE32(base + r31 + 4u));
  StoreBE32(base + r31 + 4u, node);
  ctx.r1.u32 = old_r1;
}

// sub_82901350 (crackdown2_recomp.186.cpp:16320, 142L, 61 callers)
REX_HOOK_RAW(sub_82901350) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82901350(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  int32_t idx = ctx.r3.s32;
  uint8_t ok = 1u;
  if (idx == 5) {
    idx = 1;
    ctx.r3.u64 = 1u;
    sub_82901160(ctx, base);
    ok = ((ctx.r3.u32 & 0xFFu) == 0u) ? 1u : 0u;
  } else if (idx == 6) {
    idx = 2;
    ctx.r3.u64 = 2u;
    sub_82901160(ctx, base);
    ok = ((ctx.r3.u32 & 0xFFu) == 0u) ? 1u : 0u;
  } else if (idx == -1) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (ok != 0u &&
      base[0x83801930u + static_cast<uint32_t>(idx)] != 0u &&
      base[0x8380193Cu + static_cast<uint32_t>(idx)] != 0u &&
      (idx < 1 || base[0x83801944u + static_cast<uint32_t>(idx)] != 0u)) {
    ctx.r3.u64 = 1u;
  } else {
    ctx.r3.u64 = 0u;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82D9DBA8 (crackdown2_recomp.112.cpp:26710, 175L, 61 callers)
REX_HOOK_RAW(sub_82D9DBA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D9DBA8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  int32_t add_len = ctx.r5.s32;
  if (src == 0u || add_len == 0) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  if (add_len == -1) {
    uint32_t p = src;
    while (base[p++] != 0u) {}
    add_len = static_cast<int32_t>((p - src) - 1u);
  }
  const uint32_t raw = LoadBE32(base + self);
  const uint32_t obj = raw & ~3u;
  const uint32_t tag = raw & 3u;
  const uint32_t old_len = LoadBE32(base + obj) & 0x7FFFFFFFu;
  uint32_t alloc = 0u;
  if (tag == 0u) {
    alloc = LoadBE32(base + 0x832EBA64u);
  } else if (tag == 1u) {
    ctx.r3.u64 = self;
    sub_82D989D8(ctx, base);
    alloc = ctx.r3.u32;
  } else if (tag == 2u) {
    alloc = LoadBE32(base + self + 4u);
  }
  const uint32_t add_len_u = static_cast<uint32_t>(add_len);
  ctx.r3.u64 = self;
  ctx.r4.u64 = alloc;
  ctx.r5.u64 = old_len + add_len_u;
  ctx.r6.u64 = 0u;
  sub_82D9DA08(ctx, base);
  const uint32_t new_obj = ctx.r3.u32;

  ctx.r3.u64 = new_obj + 8u;
  ctx.r4.u64 = obj + 8u;
  ctx.r5.u64 = old_len;
  sub_82F1E480(ctx, base);

  ctx.r3.u64 = new_obj + old_len + 8u;
  ctx.r4.u64 = src;
  ctx.r5.u64 = add_len_u;
  sub_82F1E480(ctx, base);

  StoreBE32(base + self, new_obj | (LoadBE32(base + self) & 3u));
  if (PpcAtomicAddBE32(base + obj + 4u, 0xFFFFFFFFu) == 1u) {
    ctx.r3.u64 = obj;
    sub_82D988C0(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82EEB5D8 (crackdown2_recomp.14.cpp:33082, 70L, 60 callers)
REX_HOOK_RAW(sub_82EEB5D8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82EEB5D8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t next = ctx.r4.u32;
  const uint32_t prev = LoadBE32(base + self + 4u);
  StoreBE32(base + self + 4u, next);
  if (next != 0u) {
    ctx.r3.u64 = next;
    ctx.r4.u64 = self + 8u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + next)));
  }
  if (prev != 0u) {
    ctx.r3.u64 = prev;
    ctx.r4.u64 = self + 8u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + prev) + 4u));
  }
  ctx.r1.u32 = old_r1;
}

// sub_82D9EAA8 (crackdown2_recomp.100.cpp:27961, 77L, 60 callers)
REX_HOOK_RAW(sub_82D9EAA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D9EAA8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t str = ctx.r4.u32;
  uint32_t len = 0u;
  if (str != 0u) {
    uint32_t p = str;
    while (base[p++] != 0u) {}
    len = (p - str) - 1u;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = LoadBE32(base + 0x832EBA64u);
  ctx.r5.u64 = len;
  ctx.r6.u64 = 0u;
  sub_82D9DA08(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  ctx.r3.u64 = obj + 8u;
  ctx.r4.u64 = str;
  ctx.r5.u64 = len;
  sub_82F1E480(ctx, base);
  StoreBE32(base + self, obj);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82642820 (crackdown2_recomp.201.cpp:10262, 107L, 60 callers)
REX_HOOK_RAW(sub_82642820) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82642820(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  uint32_t err = 0u;
  const uint32_t ios = self + LoadBE32(base + LoadBE32(base + self) + 4u);
  if ((LoadBE32(base + ios + 8u) & 6u) == 0u) {
    const uint32_t sb = LoadBE32(base + ios + 40u);
    ctx.r3.u64 = sb;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + sb) + 48u));
    if (ctx.r3.s32 == -1) {
      err = 4u;
    }
  }
  const uint32_t ios2 = self + LoadBE32(base + LoadBE32(base + self) + 4u);
  if (err != 0u) {
    uint32_t state = LoadBE32(base + ios2 + 8u) | err;
    if (LoadBE32(base + ios2 + 40u) == 0u) {
      state |= 4u;
    }
    state = (state & 0x1Fu) & ~8u;
    StoreBE32(base + ios2 + 8u, state);
    if ((LoadBE32(base + ios2 + 12u) & state) != 0u) {
      ctx.r3.u64 = ios2;
      sub_823E5720(ctx, base);
    }
  }
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82F24110 (crackdown2_recomp.64.cpp:33289, 113L, 60 callers) - _wcsicmp
REX_HOOK_RAW(sub_82F24110) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F24110(ctx, base);
    return;
  }
  uint32_t a = ctx.r3.u32;
  uint32_t b = ctx.r4.u32;
  if (a == 0u || b == 0u) {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.u64 = 0u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = 0u;
    ctx.r6.u64 = 0u;
    ctx.r7.u64 = 0u;
    sub_82F25748(ctx, base);
    ctx.r3.u64 = 0x7FFFFFFFu;
    ctx.r1.u32 = old_r1;
    return;
  }
  uint32_t ca = 0u;
  uint32_t cb = 0u;
  do {
    ca = LoadBE16(base + a);
    if (ca >= 65u && ca <= 90u) ca = (ca + 32u) & 0xFFFFu;
    cb = LoadBE16(base + b);
    if (cb >= 65u && cb <= 90u) cb = (cb + 32u) & 0xFFFFu;
    a += 2u;
    b += 2u;
  } while (ca != 0u && ca == cb);
  ctx.r3.s64 = static_cast<int64_t>(ca) - static_cast<int64_t>(cb);
}

// sub_8273D230 (crackdown2_recomp.50.cpp:13192, 57L, 59 callers)
REX_HOOK_RAW(sub_8273D230) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8273D230(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t a = ctx.r3.u32;
  const uint64_t b = ctx.r4.u64;
  ctx.r3.u64 = 16u;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE32(base + obj + 4u, a);
    StoreBE64(base + obj + 8u, b);
    StoreBE32(base + obj, 0x82144068u);
  }
  ctx.r3.u64 = obj;
  ctx.r1.u32 = old_r1;
}

// sub_82D9F580 (crackdown2_recomp.85.cpp:27919, 76L, 59 callers)
REX_HOOK_RAW(sub_82D9F580) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D9F580(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg6 = ctx.r6.u32;
  const uint32_t vtbl4 = LoadBE32(base + arg4);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = vtbl4 + 596u;
  sub_82D9F170(ctx, base);

  ctx.r3.u64 = self;
  ctx.r4.u64 = arg4;
  ctx.r5.u64 = sp + 80u;
  ctx.r6.u64 = arg6;
  REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + self) + 44u));
  const uint32_t ret = ctx.r3.u32;
  const uint32_t ref_obj = LoadBE32(base + sp + 80u);
  StoreBE32(base + ref_obj + 8u, LoadBE32(base + ref_obj + 8u) - 1u);
  if (LoadBE32(base + ref_obj + 8u) == 0u) {
    ctx.r3.u64 = ref_obj;
    sub_82229A88(ctx, base);
  }
  ctx.r3.u64 = ret;
  ctx.r1.u32 = old_r1;
}

// sub_82EC9180 (crackdown2_recomp.85.cpp:30979, 82L, 59 callers)
REX_HOOK_RAW(sub_82EC9180) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82EC9180(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const int32_t r31 = ctx.r3.s32;
  const uint32_t r30 = ctx.r4.u32;
  const uint32_t r29 = ctx.r5.u32;
  const uint32_t r28 = ctx.r6.u32;
  const uint32_t r27 = ctx.r7.u32;
  sub_82ECBBE0(ctx, base);

  const uint32_t g = 0x832F5214u;
  if (static_cast<int32_t>(LoadBE32(base + g + 4u)) == 1 && r31 == 1) {
    StoreBE32(base + g + 12u, LoadBE32(base + g + 12u) + 1u);
  } else {
    const uint32_t fn = LoadBE32(base + g);
    StoreBE32(base + g + 8u, LoadBE32(base + g + 8u) + 1u);
    if (fn != 0u) {
      ctx.r3.u64 = r30;
      ctx.r4.u64 = r29;
      ctx.r5.u64 = r28;
      ctx.r6.u64 = r27;
      REX_CALL_INDIRECT_FUNC(fn);
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_82DA00B8 (crackdown2_recomp.32.cpp:30493, 94L, 59 callers)
REX_HOOK_RAW(sub_82DA00B8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82DA00B8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t next = ctx.r5.u32;
  if (LoadBE32(base + self + 4u) == 0u) {
    base[sp + 80u] = 3u;
    base[sp + 96u] = 10u;
    ctx.r3.u64 = self;
    ctx.r4.u64 = arg4;
    ctx.r5.u64 = LoadBE32(base + arg4) + 308u;
    ctx.r6.u64 = sp + 96u;
    ctx.r7.u64 = sp + 80u;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + self) + 40u));
    ctx.r3.u64 = sp + 96u;
    sub_82DB4370(ctx, base);
  }
  if (next != 0u) {
    StoreBE32(base + next + 8u, (LoadBE32(base + next + 8u) + 1u) & 0x8FFFFFFFu);
  }
  const uint32_t old_obj = LoadBE32(base + self + 4u);
  if (old_obj != 0u) {
    ctx.r3.u64 = old_obj;
    sub_82D9FB58(ctx, base);
  }
  StoreBE32(base + self + 4u, next);
  ctx.r1.u32 = old_r1;
}

// sub_829B19E0 (crackdown2_recomp.137.cpp:20456, 113L, 59 callers)
REX_HOOK_RAW(sub_829B19E0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_829B19E0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  const uint32_t align = ctx.r5.u32;
  const uint32_t align_mask = ~(align - 1u);
  const uint32_t cap = LoadBE32(base + self + 16u);
  uint32_t end = ((LoadBE32(base + self + 8u) + align - 1u) & align_mask) + size;
  if (end <= cap) {
    if (end > LoadBE32(base + self + 12u)) {
      const uint32_t page = LoadBE32(base + self + 4u);
      StoreBE32(base + self + 12u, (end + page - 1u) & ~(page - 1u));
    }
    const uint32_t blk = LoadBE32(base + self);
    StoreBE32(base + self + 8u, end);
    ctx.r3.u64 = (blk - size) + end;
    return;
  }

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  uint32_t new_cap = LoadBE32(base + self + 20u);
  end = ((align + 3u) & align_mask) + size;
  while (end > new_cap) {
    new_cap = (new_cap << 1) & 0xFFFFFFFEu;
  }
  ctx.r3.u64 = new_cap;
  ctx.r4.u64 = 0x24810000u;
  sub_8264DEF0(ctx, base);
  const uint32_t blk = ctx.r3.u32;
  if (blk != 0u) {
    const uint32_t prev = LoadBE32(base + self);
    const uint32_t page = LoadBE32(base + self + 4u);
    StoreBE32(base + self + 16u, new_cap);
    StoreBE32(base + blk, prev);
    StoreBE32(base + self, blk);
    StoreBE32(base + self + 12u, (end + page - 1u) & ~(page - 1u));
    StoreBE32(base + self + 8u, end);
    ctx.r3.u64 = (blk - size) + end;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82A7AE50 (crackdown2_recomp.43.cpp:21683, 43L, 58 callers)
REX_HOOK_RAW(sub_82A7AE50) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A7AE50(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  ctx.r4.u64 = ctx.r5.u32;
  sub_82A82A68(ctx, base);
  StoreBE32(base + self + (((idx + 11u) << 2) & 0xFFFFFFFCu), ctx.r3.u32);
  ctx.r1.u32 = old_r1;
}

// sub_82F18740 (crackdown2_recomp.127.cpp:31899, 58L, 58 callers)
REX_HOOK_RAW(sub_82F18740) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F18740(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  if (p == 0u) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  sub_82964228(ctx, base);
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = p;
  sub_82963650(ctx, base);
  if (ctx.r3.s32 == 0) {
    sub_82F1EB18(ctx, base);
    const uint32_t err_ptr = ctx.r3.u32;
    sub_82955B00(ctx, base);
    sub_82F1EAA8(ctx, base);
    StoreBE32(base + err_ptr, ctx.r3.u32);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82A6F9A0 (crackdown2_recomp.195.cpp:20568, 98L, 58 callers)
REX_HOOK_RAW(sub_82A6F9A0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A6F9A0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t pool = ctx.r3.u32 + 972u;
  const uint32_t size = ctx.r4.u32;
  if (size > 132u) {
    ctx.r3.u64 = pool;
    sub_82A6F878(ctx, base);
    ctx.r1.u32 = old_r1;
    return;
  }
  const uint32_t end_ptr = LoadBE32(base + pool + 140u);
  const uint32_t cur_ptr = LoadBE32(base + pool + 144u);
  if ((end_ptr - cur_ptr) + 4096u >= size) {
    StoreBE32(base + pool + 144u, cur_ptr + size);
    ctx.r3.u64 = cur_ptr;
    ctx.r1.u32 = old_r1;
    return;
  }
  const uint32_t bucket_off = (((size >> 2) - 1u) << 2) & 0xFFFFFFFCu;
  const uint32_t free_node = LoadBE32(base + pool + bucket_off);
  if (free_node != 0u) {
    StoreBE32(base + pool + bucket_off, LoadBE32(base + free_node));
    ctx.r3.u64 = free_node;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = size;
    sub_82F21F60(ctx, base);
    ctx.r3.u64 = free_node;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = pool;
  sub_82A6EF58(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_82BCCE20 (crackdown2_recomp.195.cpp:23463, 172L, 58 callers)
REX_HOOK_RAW(sub_82BCCE20) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82BCCE20(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  const uint32_t depth = LoadBE32(base + self + 136u);
  if (LoadBE32(base + self + 140u) + depth != 0u) {
    StoreBE32(base + sp + 84u, item);
    base[sp + 80u] = 13u;
    ctx.r3.u64 = LoadBE32(base + self + 128u);
    ctx.r4.u64 = sp + 80u;
    sub_82BDCA28(ctx, base);
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  StoreBE32(base + self + 136u, depth + 1u);
  if (LoadBE32(base + item + 28u) == 0u) {
    ctx.r3.u64 = item;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + item) + 12u));
    StoreBE32(base + item + 28u, ctx.r3.u32);
  }
  StoreBE32(base + item + 8u, self);
  ctx.r3.u64 = item;
  sub_82BD22E0(ctx, base);

  const uint32_t arr = self + 184u;
  if (static_cast<int32_t>(LoadBE32(base + arr + 4u)) ==
      static_cast<int32_t>(LoadBE32(base + arr + 8u) & 0x3FFFFFFFu)) {
    ctx.r3.u64 = arr;
    ctx.r4.u64 = 4u;
    sub_82BA4B18(ctx, base);
  }
  const uint32_t cnt = LoadBE32(base + arr + 4u);
  StoreBE32(base + LoadBE32(base + arr) + ((cnt << 2) & 0xFFFFFFFCu), item);
  StoreBE32(base + arr + 4u, LoadBE32(base + arr + 4u) + 1u);

  ctx.r3.u64 = self;
  ctx.r4.u64 = item;
  sub_82BDEE40(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = item;
  sub_82BE0658(ctx, base);
  ctx.r3.u64 = item;
  sub_82BD5608(ctx, base);

  const uint32_t new_depth = LoadBE32(base + self + 136u) - 1u;
  StoreBE32(base + self + 136u, new_depth);
  if (new_depth == 0u && LoadBE32(base + self + 132u) != 0u && base[self + 144u] == 0u) {
    ctx.r3.u64 = self;
    sub_82BCC520(ctx, base);
  }
  ctx.r3.u64 = item;
  ctx.r1.u32 = old_r1;
}

// sub_82B39708 (crackdown2_recomp.175.cpp:22675, 47L, 57 callers)
REX_HOOK_RAW(sub_82B39708) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B39708(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  ctx.fpscr.DisableFlushMode();
  StoreBEF32(base + sp + 96u, static_cast<float>(ctx.f1.f64));
  StoreBEF32(base + sp + 100u, static_cast<float>(ctx.f2.f64));
  StoreBEF32(base + sp + 104u, static_cast<float>(ctx.f3.f64));
  StoreBEF32(base + sp + 108u, static_cast<float>(ctx.f4.f64));
  StoreBE32(base + sp + 80u, 0u);
  ctx.r5.u64 = sp + 96u;
  ctx.r6.u64 = LoadBE32(base + sp + 80u);
  sub_82B35B28(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_8267B350 (crackdown2_recomp.73.cpp:11111, 57L, 57 callers)
REX_HOOK_RAW(sub_8267B350) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8267B350(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t mode = static_cast<int32_t>(LoadBE32(base + 0x83801914u));
  if (mode == 2 || mode == 4) {
    ctx.r3.u64 = self + 20460u;
    return;
  }
  if (base[self + 24u] != 0u) {
    const uint32_t obj = LoadBE32(base + self + 16u);
    ctx.r4.u64 = LoadBE32(base + self + 20u);
    ctx.r3.u64 = obj;
    REX_TAIL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + obj) + 12u));
    return;
  }
  ctx.r3.u64 = 0u;
}

// sub_829384D8 (crackdown2_recomp.209.cpp:18720, 65L, 57 callers)
REX_HOOK_RAW(sub_829384D8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_829384D8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    slot = LoadBE32(base + self + 12u) + ((static_cast<uint32_t>(idx) << 3) & 0xFFFFFFF8u) - 8u;
    if (slot >= LoadBE32(base + self + 8u)) {
      ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
      return;
    }
  } else {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
    ctx.r1.u32 = old_r1;
  }
  if (slot == 0u) {
    ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
    return;
  }
  ctx.r3.u64 = LoadBE32(base + slot);
}

// sub_823BF258 (crackdown2_recomp.235.cpp:4448, 73L, 57 callers)
REX_HOOK_RAW(sub_823BF258) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823BF258(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  base[self] = 8u;
  base[self + 12u] = 0u;
  const uint32_t p = LoadBE32(base + src);
  StoreBE32(base + self + 4u, p);
  if (p != 0u) {
    StoreBE32(base + p + 8u, (LoadBE32(base + p + 8u) + 1u) & 0x8FFFFFFFu);
  }
  StoreBE32(base + self + 8u, 0u);
  const uint32_t extra = LoadBE32(base + src + 4u);
  if (extra != 0u) {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    ctx.r3.u64 = self + 4u;
    ctx.r4.u64 = extra;
    ctx.r5.u64 = base[src + 8u] & 1u;
    sub_82DD1278(ctx, base);
    ctx.r1.u32 = old_r1;
  }
  ctx.r3.u64 = self;
}

// sub_82938A58 (crackdown2_recomp.110.cpp:19509, 79L, 57 callers)
REX_HOOK_RAW(sub_82938A58) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82938A58(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    slot = LoadBE32(base + self + 12u) + ((static_cast<uint32_t>(idx) << 3) & 0xFFFFFFF8u) - 8u;
    if (slot >= LoadBE32(base + self + 8u)) {
      ctx.r3.u64 = 0u;
      return;
    }
  } else {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
    ctx.r1.u32 = old_r1;
  }
  if (slot == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const int32_t type = static_cast<int32_t>(LoadBE32(base + slot));
  if (type == 0 || (type == 1 && static_cast<int32_t>(LoadBE32(base + slot + 4u)) == 0)) {
    ctx.r3.u64 = 0u;
    return;
  }
  ctx.r3.u64 = 1u;
}

// sub_82BA4508 (crackdown2_recomp.180.cpp:23086, 88L, 57 callers)
REX_HOOK_RAW(sub_82BA4508) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82BA4508(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t size = ctx.r4.s32;
  if (size > 8192 || static_cast<int32_t>(LoadBE32(base + self + 48u)) == 0) {
    const uint32_t inner = LoadBE32(base + self + 16u);
    ctx.r3.u64 = inner;
    REX_TAIL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + inner) + 16u));
    return;
  }
  int32_t bin = 0;
  if (size <= 512) {
    bin = static_cast<int32_t>(static_cast<int8_t>(base[self + static_cast<uint32_t>(size) + 256u]));
  } else {
    const int32_t idx = ((size - 1) >> 10) + 193;
    bin = static_cast<int32_t>(LoadBE32(base + self + ((static_cast<uint32_t>(idx) << 2) & 0xFFFFFFFCu)));
  }
  const uint32_t head_off = (static_cast<uint32_t>(bin + 13) << 2) & 0xFFFFFFFCu;
  const uint32_t node = LoadBE32(base + self + head_off);
  if (node == 0u) {
    const uint32_t inner = LoadBE32(base + self + 16u);
    ctx.r3.u64 = inner;
    ctx.r4.s64 = bin;
    REX_TAIL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + inner) + 24u));
    return;
  }
  const uint32_t cnt_off = (static_cast<uint32_t>(bin + 30) << 2) & 0xFFFFFFFCu;
  StoreBE32(base + self + cnt_off, LoadBE32(base + self + cnt_off) - 1u);
  StoreBE32(base + self + head_off, LoadBE32(base + node));
  ctx.r3.u64 = node;
}

// sub_82A49FD0 (crackdown2_recomp.126.cpp:19623, 125L, 57 callers)
REX_HOOK_RAW(sub_82A49FD0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A49FD0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t delta = ctx.r4.u32;
  sub_82917DF8(ctx, base);
  const int32_t kind = ctx.r3.s32;
  if (kind == 1) {
    const uint32_t old_v = LoadBE32(base + self + 24u);
    StoreBE32(base + self + 24u, (((old_v & 0xFFFFFFFCu) + delta) & 0xFFFFFFFCu) | (old_v & 3u));
  } else if (kind == 6) {
    StoreBE32(base + self + 32u, LoadBE32(base + self + 32u) + delta);
  } else if (kind == 2 || kind == 7 || kind == 8) {
    StoreBE32(base + self + 24u, delta + LoadBE32(base + self + 24u));
  } else if (kind == 3 || (kind > 16 && kind <= 20)) {
    const uint32_t mask = ((LoadBE32(base + self + 48u) & 0xFFFFF000u) == 0u) ? 0u : delta;
    ctx.r3.u64 = self;
    ctx.r4.u64 = delta;
    ctx.r5.u64 = mask;
    sub_82A49F68(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_827726D0 (crackdown2_recomp.89.cpp:13827, 54L, 56 callers)
REX_HOOK_RAW(sub_827726D0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_827726D0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  sub_82771FD8(ctx, base);
  const uint32_t slot = ctx.r3.u32 + 1088u;
  const uint32_t p = LoadBE32(base + slot);
  if (p != 0u) {
    StoreBE32(base + p, val);
  }
  StoreBE32(base + slot, LoadBE32(base + slot) + 4u);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82BCCF48 (crackdown2_recomp.129.cpp:23998, 190L, 56 callers)
REX_HOOK_RAW(sub_82BCCF48) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82BCCF48(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  const uint32_t depth = LoadBE32(base + self + 136u);
  if (LoadBE32(base + self + 140u) + depth != 0u) {
    StoreBE32(base + sp + 84u, item);
    base[sp + 80u] = 14u;
    ctx.r3.u64 = LoadBE32(base + self + 128u);
    ctx.r4.u64 = sp + 80u;
    sub_82BDCA28(ctx, base);
    ctx.r1.u32 = old_r1;
    return;
  }
  StoreBE32(base + self + 136u, depth + 1u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = item;
  sub_82BE06C0(ctx, base);
  ctx.r3.u64 = item;
  sub_82BD55A0(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.u64 = item;
  sub_82BDEF78(ctx, base);

  const uint32_t arr = self + 184u;
  const int32_t cnt = static_cast<int32_t>(LoadBE32(base + arr + 4u));
  uint32_t found = 0xFFFFFFFFu;
  if (cnt > 0) {
    const uint32_t buf = LoadBE32(base + arr);
    for (int32_t i = 0; i < cnt; ++i) {
      if (LoadBE32(base + buf + (static_cast<uint32_t>(i) << 2)) == item) {
        found = static_cast<uint32_t>(i);
        break;
      }
    }
  }
  const uint32_t new_cnt = LoadBE32(base + arr + 4u) - 1u;
  const uint32_t buf = LoadBE32(base + arr);
  StoreBE32(base + arr + 4u, new_cnt);
  const uint32_t last_val = LoadBE32(base + buf + ((new_cnt << 2) & 0xFFFFFFFCu));
  StoreBE32(base + buf + ((found << 2) & 0xFFFFFFFCu), last_val);

  const uint16_t flag16 = LoadBE16(base + item + 4u);
  StoreBE32(base + item + 8u, 0u);
  if (flag16 == 0u) {
    ctx.r3.u64 = item;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + item) + 44u));
  }
  ctx.r3.u64 = item;
  sub_82BD2300(ctx, base);

  const uint32_t new_depth = LoadBE32(base + self + 136u) - 1u;
  StoreBE32(base + self + 136u, new_depth);
  if (new_depth == 0u && LoadBE32(base + self + 132u) != 0u && base[self + 144u] == 0u) {
    ctx.r3.u64 = self;
    sub_82BCC520(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F187F0 (crackdown2_recomp.136.cpp:32174, 39L, 55 callers) - rand()
REX_HOOK_RAW(sub_82F187F0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F187F0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  sub_82F22178(ctx, base);
  const uint32_t tls = ctx.r3.u32;
  const uint32_t next_seed = LoadBE32(base + tls + 20u) * 0x000343FDu + 0x00269EC3u;
  StoreBE32(base + tls + 20u, next_seed);
  ctx.r3.u64 = (next_seed >> 16) & 0x7FFFu;
  ctx.r1.u32 = old_r1;
}

// sub_8298F2F0 (crackdown2_recomp.8.cpp:18334, 76L, 55 callers)
REX_HOOK_RAW(sub_8298F2F0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8298F2F0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t want = ctx.r4.u32;
  const uint32_t cur_cap = LoadBE32(base + self + 156u);
  if (want <= cur_cap) {
    ctx.r3.u64 = LoadBE32(base + self + 152u);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  uint32_t new_cap = (cur_cap == 0u) ? 16u : ((cur_cap << 1) & 0xFFFFFFFEu);
  while (new_cap < want) {
    new_cap = (new_cap << 1) & 0xFFFFFFFEu;
  }
  ctx.r3.u64 = (new_cap << 2) & 0xFFFFFFFCu;
  ctx.r4.u64 = 0x24810000u;
  sub_8264DEF0(ctx, base);
  const uint32_t new_buf = ctx.r3.u32;
  if (new_buf == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = LoadBE32(base + self + 152u);
  ctx.r4.u64 = 0x24810000u;
  sub_8264DEF8(ctx, base);
  StoreBE32(base + self + 152u, new_buf);
  StoreBE32(base + self + 156u, new_cap);
  ctx.r3.u64 = LoadBE32(base + self + 152u);
  ctx.r1.u32 = old_r1;
}

// sub_82F1D560 (crackdown2_recomp.27.cpp:34305, 55L, 54 callers) - strncmp
REX_HOOK_RAW(sub_82F1D560) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F1D560(ctx, base);
    return;
  }
  int32_t n = ctx.r5.s32;
  if (n <= 0) {
    ctx.r3.u64 = 0u;
    return;
  }
  uint32_t a = ctx.r3.u32;
  uint32_t b = ctx.r4.u32;
  uint32_t ca = 0u;
  uint32_t cb = 0u;
  for (;;) {
    ca = base[a];
    cb = base[b];
    if (--n == 0 || ca == 0u || ca != cb) break;
    ++a;
    ++b;
  }
  ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(ca - cb)));
}

// sub_82399A00 (crackdown2_recomp.199.cpp:3861, 57L, 54 callers)
REX_HOOK_RAW(sub_82399A00) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82399A00(ctx, base);
    return;
  }
  const uint8_t want = base[ctx.r3.u32 + 577u];
  const uint8_t flag = base[0x8392B960u];
  const uint32_t obj = LoadBE32(base + 0x8392B958u);
  uint8_t cur = 0u;
  if (flag != 0u) {
    if (obj != 0u) {
      const uint8_t v = base[obj + 42u];
      cur = (v == 255u) ? 0u : v;
    } else {
      cur = 0u;
    }
  } else {
    cur = (obj != 0u) ? base[obj + 42u] : 255u;
  }
  ctx.r3.u64 = (cur == want) ? 1u : 0u;
}

// sub_82A82C18 (crackdown2_recomp.46.cpp:20955, 105L, 54 callers)
REX_HOOK_RAW(sub_82A82C18) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A82C18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t node = LoadBE32(base + self + 4u);
  uint32_t mask = 0u;
  while (node != 0u) {
    const uint32_t nf = LoadBE32(base + node);
    if ((nf & 0x40000000u) != 0u || (nf & 0x0E000000u) != 0u) {
      const uint32_t cnt = (nf >> 25) & 7u;
      if (cnt != 0u) {
        const uint32_t packed = (nf >> 5) & 0xFFu;
        uint32_t m = 0u;
        for (uint32_t k = 0u; k < cnt; ++k) {
          m |= (1u << ((packed >> (k * 2u)) & 3u));
        }
        mask |= m;
      }
    }
    node = LoadBE32(base + node + 8u);
  }
  const uint64_t tbl = 0x00008DA691691448ULL;
  uint64_t t = tbl;
  t = (mask & 0x40u) ? 0ULL : (t >> (mask & 0x7Fu));
  t = (mask & 0x40u) ? 0ULL : (t >> (mask & 0x7Fu));
  t = (mask & 0x40u) ? 0ULL : (t >> (mask & 0x7Fu));
  const uint32_t tv = static_cast<uint32_t>(t);
  const uint32_t r8 = (mask & ~0xE000u) | ((tv << 13) & 0xE000u);
  uint32_t r10 = LoadBE32(base + self + 8u);
  r10 = (r10 & ~0x1Eu) | ((r8 << 1) & 0x1Eu);
  r10 = (r10 & ~0x1C000u) | ((r8 << 1) & 0x1C000u);
  StoreBE32(base + self + 8u, r10);
}

// sub_82F01D90 (crackdown2_recomp.188.cpp:31216, 124L, 54 callers)
REX_HOOK_RAW(sub_82F01D90) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F01D90(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t hdr = LoadBE32(base + self);
  uint32_t node = LoadBE32(base + hdr);
  if (node == 0u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  StoreBE32(base + hdr + 96u, 1u);
  do {
    const uint32_t target = LoadBE32(base + node + 8u);
    if (target != 0u) {
      ctx.r3.u64 = target;
      ctx.r4.u64 = self;
      REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + target) + 20u));
    }
    node = LoadBE32(base + node);
  } while (node != 0u);

  const uint32_t hdr2 = LoadBE32(base + self);
  StoreBE32(base + hdr2 + 96u, 0u);
  const uint32_t hdr3 = LoadBE32(base + self);
  if (LoadBE32(base + hdr3 + 92u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + hdr3);
    sub_82F017E0(ctx, base);
    StoreBE32(base + LoadBE32(base + self) + 92u, 0u);
  }
  ctx.r3.u64 = 1u;
  ctx.r1.u32 = old_r1;
}

// sub_8282AF40 (crackdown2_recomp.95.cpp:16035, 127L, 54 callers)
REX_HOOK_RAW(sub_8282AF40) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8282AF40(ctx, base);
    return;
  }
  const uint32_t mgr = LoadBE32(base + 0x838015D8u);
  const uint8_t val = ctx.r3.u8;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t entry_off = ((idx * 5u) << 2) & 0xFFFFFFFCu;
  if ((base[mgr + 135u] & 2u) == 0u) {
    base[LoadBE32(base + mgr + 20u) + LoadBE16(base + mgr + 128u)] = val;
    const uint16_t cur_off = LoadBE16(base + mgr + 130u);
    StoreBE16(base + LoadBE32(base + mgr + 48u) + entry_off + 16u, cur_off);
    base[LoadBE32(base + mgr + 48u) + entry_off + 18u] = ctx.r5.u8;
    const int32_t next_idx = static_cast<int32_t>(idx + 1u);
    if (next_idx > static_cast<int32_t>(LoadBE16(base + mgr + 132u))) {
      StoreBE16(base + mgr + 132u, static_cast<uint16_t>(next_idx));
    }
    const uint16_t p1 = static_cast<uint16_t>(LoadBE16(base + mgr + 128u) + 4u);
    const uint16_t p2 = static_cast<uint16_t>(LoadBE16(base + mgr + 130u) + 4u);
    StoreBE16(base + mgr + 128u, p1);
    StoreBE16(base + mgr + 130u, p2);
  }
  const uint16_t slot_off = LoadBE16(base + LoadBE32(base + mgr + 48u) + entry_off + 16u);
  base[slot_off + LoadBE32(base + mgr + 20u)] = val;
  const uint32_t sub_idx = LoadBE32(base + mgr + 16u) & 0xFFu;
  const uint32_t flag_addr = LoadBE32(base + mgr + 48u) + entry_off + sub_idx;
  const uint8_t flags = base[flag_addr];
  if ((flags & 0x18u) != 0u) {
    base[flag_addr] = static_cast<uint8_t>(flags & 0xF7u);
    return;
  }
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = val;
  ctx.r5.u64 = idx;
  REX_MUSTTAIL return sub_8282D268(ctx, base);
}

// sub_82F18140 (crackdown2_recomp.39.cpp:31760, 169L, 54 callers) - atan2
REX_HOOK_RAW(sub_82F18140) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F18140(ctx, base);
    return;
  }
  ctx.fpscr.DisableFlushMode();
  const uint32_t tbl = 0x8308C900u;
  const double y = ctx.f1.f64;
  const double x = ctx.f2.f64;
  const uint64_t y_bits = std::bit_cast<uint64_t>(y);
  const uint64_t x_bits = std::bit_cast<uint64_t>(x);
  const double zero = static_cast<double>(LoadBEF32(base + tbl + 168u));

  double f0 = 0.0;
  if (x == zero) {
    if (y == zero) {
      if ((x_bits & 0x8000000000000000ULL) == 0ULL) {
        return;
      }
      const double pi = LoadBEF64(base + tbl + 16u);
      ctx.f1.f64 = ((y_bits & 0x8000000000000000ULL) != 0ULL) ? -pi : pi;
      return;
    }
    f0 = LoadBEF64(base + tbl + 8u);
  } else {
    const double ax = std::fabs(x);
    const double ay = std::fabs(y);
    double num = ax;
    double den = ay;
    int32_t oct = 0;
    if (ay > ax) {
      den = ax;
      num = ay;
      oct = 2;
    }
    f0 = den / num;
    if (f0 > LoadBEF64(base + tbl + 24u)) {
      const double c40 = LoadBEF64(base + tbl + 40u);
      const double c176 = static_cast<double>(LoadBEF32(base + tbl + 176u));
      oct += 1;
      const double f11 = c40 + f0;
      f0 = std::fma(c40, f0, -c176) / f11;
    }
    const double s = f0 * f0;
    double p = std::fma(LoadBEF64(base + tbl + 80u), s, LoadBEF64(base + tbl + 72u));
    double q = LoadBEF64(base + tbl + 112u) + s;
    p = std::fma(p, s, LoadBEF64(base + tbl + 64u));
    q = std::fma(q, s, LoadBEF64(base + tbl + 104u));
    p = std::fma(p, s, LoadBEF64(base + tbl + 56u));
    q = std::fma(q, s, LoadBEF64(base + tbl + 96u));
    p = p * s;
    q = std::fma(q, s, LoadBEF64(base + tbl + 88u));
    p = p * f0;
    f0 = (p / q) + f0;
    if (oct > 1) {
      f0 = -f0;
    }
    f0 = LoadBEF64(base + tbl + 128u + (static_cast<uint32_t>(oct) << 3)) + f0;
  }
  const double pi_minus = LoadBEF64(base + tbl + 16u) - f0;
  double res = (x >= 0.0) ? f0 : pi_minus;
  if ((y_bits & 0x8000000000000000ULL) != 0ULL) {
    res = -res;
  }
  ctx.f1.f64 = res;
}

// ============================================================================
// Part 4: w15_p4.txt (33 functions, 53..50 callers)
// ============================================================================

// sub_82B86DF0 (crackdown2_recomp.152.cpp:22911, 19L, 53 callers)
REX_HOOK_RAW(sub_82B86DF0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B86DF0(ctx, base);
    return;
  }
  StoreBE32(base + 0x832BCA94u, LoadBE32(base + 0x832BCA94u) - 1u);
  if (LoadBE32(base + 0x832BCA94u) != 0u) return;
  REX_MUSTTAIL return sub_82B87028(ctx, base);
}

// sub_82B86DA0 (crackdown2_recomp.249.cpp:22857, 46L, 53 callers)
REX_HOOK_RAW(sub_82B86DA0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B86DA0(ctx, base);
    return;
  }
  const uint32_t old_val = LoadBE32(base + 0x832BCA94u);
  StoreBE32(base + 0x832BCA94u, LoadBE32(base + 0x832BCA94u) + 1u);
  if (old_val != 0u) return;
  const uint32_t r31 = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_82B86FE8(ctx, base);
  ctx.r3.u64 = r31;
  ctx.r1.u32 = old_r1;
}

// sub_829DADA8 (crackdown2_recomp.187.cpp:18856, 58L, 53 callers)
REX_HOOK_RAW(sub_829DADA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_829DADA8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  ctx.r4.u64 = 1u;
  sub_829D93C0(ctx, base);
  if (ctx.r3.s32 >= 0) {
    const uint32_t idx = LoadBE32(base + self + 276u);
    StoreBE32(base + LoadBE32(base + self + 272u) + ((idx << 2) & 0xFFFFFFFCu), val);
    StoreBE32(base + self + 276u, LoadBE32(base + self + 276u) + 1u);
    ctx.r3.u64 = 0u;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82EE6C98 (crackdown2_recomp.126.cpp:30636, 69L, 53 callers)
REX_HOOK_RAW(sub_82EE6C98) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82EE6C98(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint8_t preserve = static_cast<uint8_t>(ctx.r4.u32 & 0xFFu);
  const uint32_t len = ctx.r5.u32;
  if (preserve != 0u && LoadBE32(base + self + 24u) >= 16u) {
    const uint32_t old_buf = LoadBE32(base + self + 4u);
    if (len != 0u) {
      ctx.r3.u64 = self + 4u;
      ctx.r4.u64 = 16u;
      ctx.r5.u64 = old_buf;
      ctx.r6.u64 = len;
      sub_82F17BE0(ctx, base);
    }
    ctx.r3.u64 = old_buf;
    sub_82EEA5A8(ctx, base);
  }
  StoreBE32(base + self + 20u, len);
  StoreBE32(base + self + 24u, 15u);
  base[self + 4u + len] = 0u;
  ctx.r1.u32 = old_r1;
}

// sub_82CD7AF0 (crackdown2_recomp.95.cpp:26970, 84L, 53 callers)
REX_HOOK_RAW(sub_82CD7AF0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82CD7AF0(ctx, base);
    return;
  }
  const uint32_t str = ctx.r3.u32;
  if (str == 0u) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t r31 = old_r1 - 112u;
  StoreBE32(base + r31, old_r1);
  ctx.r1.u32 = r31;

  uint32_t p = str;
  while (base[p++] != 0u) {}
  const uint32_t buf_sz = (p - str);
  const uint32_t neg_aligned = (0u - buf_sz) & 0xFFFFFFF0u;
  ctx.r4.u64 = buf_sz;
  ctx.r5.u64 = str;
  ctx.r12.u64 = neg_aligned;
  sub_82F22C84(ctx, base);
  const uint32_t saved_chain = LoadBE32(base + ctx.r1.u32);
  ctx.r1.u32 = ctx.r1.u32 + neg_aligned;
  StoreBE32(base + ctx.r1.u32, saved_chain);

  const uint32_t buf = ctx.r1.u32 + 80u;
  ctx.r3.u64 = buf;
  ctx.r4.u64 = buf_sz;
  ctx.r5.u64 = str;
  sub_822472B0(ctx, base);
  ctx.r3.u64 = buf;
  sub_82CD5688(ctx, base);
  sub_82CD7998(ctx, base);
  ctx.r1.u32 = r31 + 112u;
}

// sub_8281AC40 (crackdown2_recomp.239.cpp:13961, 107L, 53 callers)
REX_HOOK_RAW(sub_8281AC40) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8281AC40(ctx, base);
    return;
  }
  if ((ctx.r3.u32 & 0xFFu) == 255u) {
    ctx.r3.u64 = 0u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31 = ctx.r3.u32;
  const uint32_t r30 = ctx.r4.u32;
  const uint32_t r29 = ctx.r5.u32;
  const uint32_t r25 = ctx.r6.u32;
  const uint32_t r28 = ctx.r7.u32;
  const uint32_t r27 = ctx.r8.u32;
  const uint32_t cs = 0x8392A830u + 4420u;
  ctx.r3.u64 = cs;
  __imp__RtlTryEnterCriticalSection(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.u64 = r31;
    ctx.r4.u64 = r30;
    ctx.r5.u64 = r29;
    ctx.r6.u64 = r25;
    ctx.r7.u64 = r28;
    ctx.r8.u64 = r27;
    ctx.r9.u64 = 2u;
    sub_82818C70(ctx, base);
    ctx.r3.u64 = 1u;
    ctx.r1.u32 = old_r1;
    return;
  }
  sub_82818D18(ctx, base);
  ctx.r3.u64 = r31;
  ctx.r4.u64 = r30;
  ctx.r5.u64 = r29;
  ctx.r6.u64 = r28;
  ctx.r7.u64 = r27;
  sub_82823628(ctx, base);
  const uint32_t ret = ctx.r3.u32;
  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = ret;
  ctx.r1.u32 = old_r1;
}

// sub_823D39D8 (crackdown2_recomp.1.cpp:4327, 141L, 53 callers)
REX_HOOK_RAW(sub_823D39D8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_823D39D8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 160u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t dst = ctx.r3.u32;
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = ctx.r4.u32 + 8u;
  ctx.r5.u64 = 64u;
  sub_82F1E480(ctx, base);

  uint32_t p = sp + 80u;
  for (int i = 0; i < 16; ++i, p += 4u) {
    StoreBE32(base + p, _byteswap_ulong(LoadBE32(base + p)));
  }
  StoreBE32(base + dst + 0u, LoadBE32(base + sp + 80u));
  StoreBE32(base + dst + 4u, LoadBE32(base + sp + 84u));
  StoreBE32(base + dst + 8u, LoadBE32(base + sp + 88u));
  StoreBE32(base + dst + 16u, LoadBE32(base + sp + 96u));
  StoreBE32(base + dst + 20u, LoadBE32(base + sp + 100u));
  StoreBE32(base + dst + 24u, LoadBE32(base + sp + 104u));
  StoreBE32(base + dst + 32u, LoadBE32(base + sp + 112u));
  StoreBE32(base + dst + 36u, LoadBE32(base + sp + 116u));
  StoreBE32(base + dst + 40u, LoadBE32(base + sp + 120u));
  StoreBE32(base + dst + 48u, LoadBE32(base + sp + 128u));
  StoreBE32(base + dst + 52u, LoadBE32(base + sp + 132u));
  StoreBE32(base + dst + 56u, LoadBE32(base + sp + 136u));
  ctx.r3.u64 = dst;
  ctx.r1.u32 = old_r1;
}

// sub_82BD3DA8 (crackdown2_recomp.184.cpp:24563, 26L, 52 callers)
REX_HOOK_RAW(sub_82BD3DA8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82BD3DA8(ctx, base);
    return;
  }
  ctx.fpscr.DisableFlushMode();
  const double v = static_cast<double>(LoadBEF32(base + ctx.r3.u32 + 192u));
  const double z = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
  if (v == z) {
    ctx.f1.f64 = z;
    return;
  }
  const double one = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(one / v));
}

// sub_82A82A08 (crackdown2_recomp.194.cpp:20232, 58L, 52 callers)
REX_HOOK_RAW(sub_82A82A08) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A82A08(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31 = ctx.r5.u32;
  const uint32_t r30 = ctx.r6.u32;
  sub_82A828A0(ctx, base);
  const uint32_t node = ctx.r3.u32;
  StoreBE32(base + node, (LoadBE32(base + node) & ~0x0E000000u) | 0x02000000u);
  ctx.r4.u64 = r30;
  sub_82A82360(ctx, base);
  const uint32_t f = LoadBE32(base + node);
  StoreBE32(base + node, (f & ~0x360u) | ((r31 << 5) & 0x360u) | 0x1C80u);
  ctx.r3.u64 = node;
  ctx.r1.u32 = old_r1;
}

// sub_828950E8 (crackdown2_recomp.195.cpp:16186, 63L, 52 callers)
REX_HOOK_RAW(sub_828950E8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_828950E8(ctx, base);
    return;
  }
  const uint32_t list = 0x83A02860u;
  const uint32_t head = LoadBE32(base + list + 4u);
  uint32_t node = LoadBE32(base + head);
  if (node == head) return;

  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t a4 = ctx.r3.u32;
  const uint32_t a5 = ctx.r4.u32;
  const uint32_t a6 = ctx.r5.u32;
  do {
    const uint32_t obj = LoadBE32(base + node + 8u);
    ctx.r3.u64 = obj;
    ctx.r4.u64 = a4;
    ctx.r5.u64 = a5;
    ctx.r6.u64 = a6;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + obj) + 4u));
    const uint32_t cur_head = LoadBE32(base + list + 4u);
    node = LoadBE32(base + node);
    if (node == cur_head) break;
  } while (true);
  ctx.r1.u32 = old_r1;
}

// sub_82A777D8 (crackdown2_recomp.16.cpp:21675, 75L, 52 callers)
REX_HOOK_RAW(sub_82A777D8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82A777D8(ctx, base);
    return;
  }
  const uint32_t dir = ctx.r5.u32;
  if (dir >= 2u) {
    ctx.r4.u64 = 4800u;
    REX_MUSTTAIL return sub_82A5BF70(ctx, base);
  }
  const uint32_t r11 = (ctx.r6.u32 & ~1u) + 36u;
  const uint32_t r10 = (ctx.r4.u32 & ~1u) + 36u;
  if (dir == 1u) {
    const uint32_t prev = LoadBE32(base + r11 + 4u);
    StoreBE32(base + r10 + 4u, prev);
    const uint32_t prev2 = LoadBE32(base + r11 + 4u) & ~1u;
    StoreBE32(base + prev2 + 36u, r10 + 4u);
    StoreBE32(base + r10, r11 + 4u);
    StoreBE32(base + r11 + 4u, r10 - 36u);
  } else {
    const uint32_t next = LoadBE32(base + r11);
    StoreBE32(base + r10, next);
    const uint32_t next2 = LoadBE32(base + r11) & ~1u;
    StoreBE32(base + next2, r10 - 36u);
    StoreBE32(base + r10 + 4u, r11 - 36u);
    StoreBE32(base + r11, r10 + 4u);
  }
}

// sub_82955D30 (crackdown2_recomp.67.cpp:17817, 93L, 52 callers)
REX_HOOK_RAW(sub_82955D30) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82955D30(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t manual = ctx.r4.u32;
  const uint8_t init_state = static_cast<uint8_t>(ctx.r5.u32 & 0xFFu);
  const uint32_t name = ctx.r6.u32;
  uint32_t obj_attr = 0u;
  if (name != 0u) {
    ctx.r3.u64 = sp + 96u;
    ctx.r4.u64 = sp + 88u;
    ctx.r5.u64 = name;
    sub_82959F50(ctx, base);
    obj_attr = ctx.r3.u32;
  }
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = obj_attr;
  ctx.r5.u64 = (manual == 0u) ? 1u : 0u;
  ctx.r6.u64 = init_state;
  __imp__NtCreateEvent(ctx, base);
  if (ctx.r3.s32 >= 0) {
    const uint32_t err = (ctx.r3.s32 == 0x40000000) ? 183u : 0u;
    ctx.r3.u64 = err;
    sub_829589C0(ctx, base);
    ctx.r3.u64 = LoadBE32(base + sp + 80u);
  } else {
    sub_829589D8(ctx, base);
    ctx.r3.u64 = 0u;
  }
  ctx.r1.u32 = old_r1;
}

// sub_8243A188 (crackdown2_recomp.14.cpp:5134, 96L, 52 callers)
REX_HOOK_RAW(sub_8243A188) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8243A188(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t len_cap = LoadBE32(base + self + 20u);
  const uint32_t a_len = (len_cap < ctx.r4.u32) ? len_cap : ctx.r4.u32;
  const uint32_t b_ptr = ctx.r5.u32;
  const uint32_t b_len = ctx.r6.u32;
  const uint32_t cmp_len = (a_len < b_len) ? a_len : b_len;
  const uint32_t a_ptr = (LoadBE32(base + self + 24u) < 8u) ? (self + 4u) : LoadBE32(base + self + 4u);
  if (cmp_len != 0u) {
    const int cmp = std::memcmp(base + a_ptr, base + b_ptr, static_cast<size_t>(cmp_len) * 2u);
    if (cmp != 0) {
      ctx.r3.u64 = (cmp > 0) ? 1u : static_cast<uint64_t>(static_cast<int64_t>(-1));
      return;
    }
  }
  if (a_len < b_len) {
    ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
    return;
  }
  ctx.r3.u64 = (a_len != b_len) ? 1u : 0u;
}

// sub_82DB4A48 (crackdown2_recomp.115.cpp:28496, 141L, 52 callers)
REX_HOOK_RAW(sub_82DB4A48) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82DB4A48(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (base[self] == 4u) {
    ctx.r3.u64 = LoadBE32(base + self + 8u);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  sub_822F52C8(ctx, base);
  ctx.fpscr.DisableFlushMode();
  const double v = ctx.f1.f64;
  const double zero = LoadBEF64(base + 0x82023950u);
  if (v == zero) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const uint64_t bits = std::bit_cast<uint64_t>(v);
  if ((bits & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  const double lo = LoadBEF64(base + 0x820C3C20u);
  const double hi = LoadBEF64(base + 0x820C3C18u);
  if (!(v < lo) && !(v > hi)) {
    const int32_t iv = std::isnan(v) ? INT_MIN : ((v >= static_cast<double>(INT_MAX)) ? INT_MAX : static_cast<int32_t>(v));
    ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(iv));
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.f1.f64 = (v >= 0.0) ? v : -v;
  sub_82F17E40(ctx, base);
  ctx.fpscr.DisableFlushMode();
  ctx.f2.f64 = LoadBEF64(base + 0x8205DC78u);
  sub_82F18B08(ctx, base);
  ctx.fpscr.DisableFlushMode();
  const double r = ctx.f1.f64;
  const int64_t i64 = std::isnan(r) ? INT64_MIN : ((r >= 0x1p63) ? LLONG_MAX : static_cast<int64_t>(r));
  const uint32_t out = static_cast<uint32_t>(static_cast<uint64_t>(i64));
  ctx.r3.s64 = (v < zero) ? static_cast<int64_t>(-static_cast<uint64_t>(out)) : static_cast<int64_t>(out);
  ctx.r1.u32 = old_r1;
}

// sub_82DA70B0 (crackdown2_recomp.209.cpp:29894, 160L, 52 callers)
REX_HOOK_RAW(sub_82DA70B0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82DA70B0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x820C00B8u);
  const uint32_t p28 = LoadBE32(base + self + 28u);
  if (p28 != 0u) {
    const uint32_t rc = LoadBE32(base + p28) - 1u;
    StoreBE32(base + p28, rc);
    if (rc == 0u) {
      ctx.r3.u64 = p28;
      sub_82DA6620(ctx, base);
      ctx.r3.u64 = p28;
      sub_82D988C0(ctx, base);
    }
  }
  const uint32_t p24 = LoadBE32(base + self + 24u);
  if (p24 != 0u) {
    ctx.r3.u64 = p24;
    sub_82D98D70(ctx, base);
  }
  const uint32_t p16 = LoadBE32(base + self + 16u) & ~3u;
  if (PpcAtomicAddBE32(base + p16 + 4u, 0xFFFFFFFFu) == 1u) {
    ctx.r3.u64 = p16;
    sub_82D988C0(ctx, base);
  }
  const uint32_t p8 = LoadBE32(base + self + 8u) & ~3u;
  if (PpcAtomicAddBE32(base + p8 + 4u, 0xFFFFFFFFu) == 1u) {
    ctx.r3.u64 = p8;
    sub_82D988C0(ctx, base);
  }
  ctx.r3.u64 = self;
  sub_82D98D60(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_82ECDDB0 (crackdown2_recomp.60.cpp:30990, 11L, 51 callers)
REX_HOOK_RAW(sub_82ECDDB0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82ECDDB0(ctx, base);
    return;
  }
  REX_TAIL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + ctx.r3.u32) + 16u));
}

// sub_82ECDDC0 (crackdown2_recomp.78.cpp:30746, 11L, 51 callers)
REX_HOOK_RAW(sub_82ECDDC0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82ECDDC0(ctx, base);
    return;
  }
  REX_TAIL_INDIRECT_FUNC(LoadBE32(base + LoadBE32(base + ctx.r3.u32) + 20u));
}

// sub_8237A748 (crackdown2_recomp.118.cpp:3562, 54L, 51 callers)
REX_HOOK_RAW(sub_8237A748) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8237A748(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t handle = LoadBE32(base + self + 8u);
  uint32_t depth_plus_1 = LoadBE32(base + 0x838015E0u) + 1u;
  StoreBE32(base + self, 0x8215982Cu);
  StoreBE32(base + 0x838015E0u, depth_plus_1);
  if (static_cast<int32_t>(handle) != -1) {
    const uint32_t old_r1 = ctx.r1.u32;
    const uint32_t sp = old_r1 - 96u;
    StoreBE32(base + sp, old_r1);
    ctx.r1.u32 = sp;
    sub_82390AA8(ctx, base);
    depth_plus_1 = LoadBE32(base + 0x838015E0u);
    ctx.r1.u32 = old_r1;
  }
  StoreBE32(base + 0x838015E0u, depth_plus_1 - 1u);
}

// sub_826E9988 (crackdown2_recomp.9.cpp:12624, 75L, 51 callers)
REX_HOOK_RAW(sub_826E9988) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_826E9988(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t start = ctx.r3.u32;
  const uint32_t end = ctx.r4.u32;
  ctx.r3.u64 = ctx.r5.u32;
  ctx.r4.u64 = LoadBE32(base + 0x8206A320u);
  sub_82B84958(ctx, base);
  const uint32_t want = ctx.r3.u32;
  for (uint32_t cur = start; cur != end; cur += 112u) {
    if (LoadBE32(base + cur + 100u) == want) {
      const int32_t diff = static_cast<int32_t>(cur - start);
      ctx.r3.u64 = static_cast<uint32_t>(diff / 112) & 0xFFu;
      ctx.r1.u32 = old_r1;
      return;
    }
  }
  ctx.r3.u64 = 255u;
  ctx.r1.u32 = old_r1;
}

// sub_82F04C10 (crackdown2_recomp.4.cpp:32412, 78L, 51 callers)
REX_HOOK_RAW(sub_82F04C10) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F04C10(ctx, base);
    return;
  }
  const uint32_t it = ctx.r3.u32;
  uint32_t node = LoadBE32(base + it);
  if (base[node + 21u] != 0u) return;

  uint32_t right = LoadBE32(base + node + 8u);
  if (base[right + 21u] == 0u) {
    uint32_t left = LoadBE32(base + right);
    while (base[left + 21u] == 0u) {
      right = left;
      left = LoadBE32(base + left);
    }
    StoreBE32(base + it, right);
    return;
  }
  uint32_t parent = LoadBE32(base + node + 4u);
  while (base[parent + 21u] == 0u) {
    if (LoadBE32(base + it) != LoadBE32(base + parent + 8u)) break;
    StoreBE32(base + it, parent);
    parent = LoadBE32(base + parent + 4u);
  }
  StoreBE32(base + it, parent);
}

// sub_8276F1B8 (crackdown2_recomp.113.cpp:14413, 100L, 51 callers)
REX_HOOK_RAW(sub_8276F1B8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_8276F1B8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r30 = ctx.r3.u32;
  const uint32_t r29 = ctx.r4.u32;
  const uint32_t r28 = ctx.r5.u32;
  const uint32_t r27 = ctx.r6.u32;
  const uint32_t r26 = LoadBE32(base + 0x83800988u);
  const uint32_t pool = 0x83818548u;
  StoreBE32(base + pool + 24u, LoadBE32(base + pool + 24u) + 1u);
  const uint32_t free_node = LoadBE32(base + pool + 4u);
  uint32_t node = 0u;
  if (free_node != 0u && LoadBE32(base + pool + 16u) >= 60u) {
    node = free_node;
    StoreBE32(base + pool + 4u, LoadBE32(base + free_node));
  } else {
    ctx.r3.u64 = 60u;
    ctx.r4.u64 = 0u;
    ctx.r5.u64 = LoadBE32(base + pool + 8u);
    sub_8264D988(ctx, base);
    node = ctx.r3.u32;
  }
  if (node != 0u) {
    ctx.r3.u64 = node;
    ctx.r4.u64 = r30;
    ctx.r5.u64 = r28;
    ctx.r6.u64 = r29;
    ctx.r7.u64 = r27;
    sub_8243FFD0(ctx, base);
  }
  ctx.r3.u64 = r26;
  ctx.r4.u64 = node;
  sub_8243FD18(ctx, base);
  ctx.r3.u64 = node;
  ctx.r1.u32 = old_r1;
}

// sub_82F1CE40 (crackdown2_recomp.126.cpp:31243, 9L, 50 callers)
REX_HOOK_RAW(sub_82F1CE40) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82F1CE40(ctx, base);
    return;
  }
  ctx.r3.u64 = 0x8308CB08u;
}

// sub_82B86D78 (crackdown2_recomp.102.cpp:23098, 19L, 50 callers)
REX_HOOK_RAW(sub_82B86D78) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B86D78(ctx, base);
    return;
  }
  StoreBE32(base + 0x832BCA90u, LoadBE32(base + 0x832BCA90u) - 1u);
  if (LoadBE32(base + 0x832BCA90u) != 0u) return;
  REX_MUSTTAIL return sub_82B86FB0(ctx, base);
}

// sub_82817F80 (crackdown2_recomp.237.cpp:15087, 41L, 50 callers)
REX_HOOK_RAW(sub_82817F80) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82817F80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t bits = (LoadBE32(base + self + 4u) + 7u) & 0xFFFFFFF8u;
  const uint32_t buf = LoadBE32(base + self);
  StoreBE32(base + self + 4u, bits);
  if (((bits >> 3) & 3u) == 0u) return;
  const uint32_t p = buf + ((bits >> 3) & 0x1FFFFFFCu);
  const uint8_t b0 = base[p];
  const uint8_t b1 = base[p + 1u];
  const uint8_t b2 = base[p + 2u];
  const uint8_t b3 = base[p + 3u];
  base[p + 3u] = b0;
  base[p + 2u] = b1;
  base[p] = b3;
  base[p + 1u] = b2;
}

// sub_82B86D28 (crackdown2_recomp.101.cpp:22018, 46L, 50 callers)
REX_HOOK_RAW(sub_82B86D28) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B86D28(ctx, base);
    return;
  }
  const uint32_t old_val = LoadBE32(base + 0x832BCA90u);
  StoreBE32(base + 0x832BCA90u, LoadBE32(base + 0x832BCA90u) + 1u);
  if (old_val != 0u) return;
  const uint32_t r31 = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_82B86F70(ctx, base);
  ctx.r3.u64 = r31;
  ctx.r1.u32 = old_r1;
}

// sub_82B5F8E8 (crackdown2_recomp.121.cpp:22177, 53L, 50 callers)
REX_HOOK_RAW(sub_82B5F8E8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82B5F8E8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t r30 = ctx.r4.u32;
  const uint32_t r29 = ctx.r5.u32;
  StoreBE32(base + LoadBE32(base + self + 24u) + 12u, r29);
  StoreBE32(base + LoadBE32(base + self + 24u) + 32u, r30);
  ctx.r4.u64 = LoadBE32(base + self + 24u);
  ctx.r3.u64 = LoadBE32(base + self + 4u);
  sub_82B6FA80(ctx, base);
  if (ctx.r3.u32 == 0u) {
    ctx.r3.u64 = self;
    ctx.r4.u64 = r30;
    ctx.r5.u64 = r29;
    sub_82B5F000(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82D9D388 (crackdown2_recomp.78.cpp:27598, 64L, 50 callers)
REX_HOOK_RAW(sub_82D9D388) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82D9D388(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + ctx.r3.u32) & ~3u;
  const uint32_t hdr = LoadBE32(base + obj);
  const uint32_t len = hdr & 0x7FFFFFFFu;
  if ((hdr & 0x80000000u) != 0u) {
    ctx.r3.u64 = len;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  ctx.r3.u64 = obj + 8u;
  ctx.r4.u64 = len;
  sub_82DB2E60(ctx, base);
  if (ctx.r3.u32 == len) {
    StoreBE32(base + obj, LoadBE32(base + obj) | 0x80000000u);
  }
  ctx.r1.u32 = old_r1;
}

// sub_824E00A8 (crackdown2_recomp.106.cpp:7031, 75L, 50 callers)
REX_HOOK_RAW(sub_824E00A8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_824E00A8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self, 0x8210F8E8u);
  StoreBE32(base + self + 24u, 0x82110BDCu);
  ctx.r3.u64 = self + 28u;
  sub_82F014B0(ctx, base);
  ctx.r3.u64 = self + 36u;
  sub_824E1288(ctx, base);
  ctx.r3.u64 = self + 48u;
  sub_824E1288(ctx, base);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82E75478 (crackdown2_recomp.173.cpp:27935, 75L, 50 callers)
REX_HOOK_RAW(sub_82E75478) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82E75478(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  uint32_t r31 = LoadBE32(base + self + 788u);
  if (r31 == 0u) r31 = self + 40u;
  base[r31 + 21u] = 0u;
  if (static_cast<int32_t>(LoadBE32(base + r31 + 48u) - LoadBE32(base + r31 + 44u)) < 2) {
    ctx.r3.u64 = r31;
    ctx.r4.u64 = 2u;
    sub_82E19860(ctx, base);
  }
  const uint32_t pos = LoadBE32(base + r31 + 44u);
  const uint32_t p = LoadBE32(base + r31 + 60u) + pos;
  const uint32_t lo = base[p];
  const uint32_t hi = base[p + 1u];
  StoreBE32(base + r31 + 44u, pos + 2u);
  ctx.r3.u64 = ((hi << 8) | lo) & 0xFFFFu;
  ctx.r1.u32 = old_r1;
}

// sub_825586C8 (crackdown2_recomp.42.cpp:7776, 87L, 50 callers)
REX_HOOK_RAW(sub_825586C8) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_825586C8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t r31 = ctx.r3.u32;
  ctx.r3.u64 = sp + 80u;
  sub_82F014B0(ctx, base);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = r31;
  ctx.r5.u64 = 0x820FF0B0u;
  sub_82F02338(ctx, base);
  ctx.r3.u64 = sp + 96u;
  ctx.r4.u64 = sp + 80u;
  ctx.r5.u64 = 0u;
  sub_82F01460(ctx, base);
  const uint32_t node = LoadBE32(base + sp + 96u);
  if (node != LoadBE32(base + 0x83821310u) && LoadBE32(base + node) != 0u) {
    ctx.r3.u64 = sp + 96u;
    sub_82F01D90(ctx, base);
  }
  ctx.r3.u64 = sp + 80u;
  sub_82F02110(ctx, base);
  const uint32_t ret = LoadBE32(base + sp + 100u);
  ctx.r3.u64 = sp + 80u;
  sub_82580578(ctx, base);
  ctx.r3.u64 = ret;
  ctx.r1.u32 = old_r1;
}

// sub_82974DF0 (crackdown2_recomp.173.cpp:17778, 92L, 50 callers)
REX_HOOK_RAW(sub_82974DF0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82974DF0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t dst_start = ctx.r4.u32;
  uint32_t count = LoadBE32(base + self + 104u);
  if (count != 0u) {
    ctx.fpscr.DisableFlushMode();
    const uint32_t src_base0 = LoadBE32(base + self + 92u);
    const bool may_alias = (dst_start + count * 16u > self + 92u) && (dst_start < self + 108u);
    if (!may_alias) {
      const __m128i swap_be32 = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
      const uint8_t* sp_p = base + src_base0 + 16u;
      uint8_t* dp_p = base + dst_start;
      for (uint32_t i = 0u; i < count; ++i, dp_p += 16, sp_p += 16) {
        const __m128 dv = _mm_castsi128_ps(
            _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(dp_p)), swap_be32));
        const __m128 sv = _mm_castsi128_ps(
            _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(sp_p)), swap_be32));
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dp_p),
                         _mm_shuffle_epi8(_mm_castps_si128(_mm_add_ps(dv, sv)), swap_be32));
      }
    } else {
      uint32_t i = 0u;
      uint32_t off = 0u;
      do {
        const uint32_t src_base = LoadBE32(base + self + 92u);
        const uint32_t dp = dst_start + off;
        const uint32_t sp = src_base + off + 16u;
        const double d0 = static_cast<double>(LoadBEF32(base + dp));
        const double d1 = static_cast<double>(LoadBEF32(base + dp + 4u));
        const double d2 = static_cast<double>(LoadBEF32(base + dp + 8u));
        const double d3 = static_cast<double>(LoadBEF32(base + dp + 12u));
        StoreBEF32(base + dp, static_cast<float>(d0 + static_cast<double>(LoadBEF32(base + sp))));
        StoreBEF32(base + dp + 4u, static_cast<float>(d1 + static_cast<double>(LoadBEF32(base + sp + 4u))));
        StoreBEF32(base + dp + 8u, static_cast<float>(static_cast<double>(LoadBEF32(base + sp + 8u)) + d2));
        StoreBEF32(base + dp + 12u, static_cast<float>(d3 + static_cast<double>(LoadBEF32(base + sp + 12u))));
        count = LoadBE32(base + self + 104u);
        ++i;
        off += 16u;
      } while (i < count);
    }
  }
  ctx.r3.u64 = LoadBE32(base + self + 92u);
  ctx.r4.u64 = 0u;
  ctx.r5.u64 = ((count + 2u) << 4) & 0xFFFFFFF0u;
  REX_MUSTTAIL return sub_82F21F60(ctx, base);
}

// sub_82CFDB40 (crackdown2_recomp.83.cpp:27503, 110L, 50 callers)
REX_HOOK_RAW(sub_82CFDB40) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82CFDB40(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 160u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const uint32_t pkt = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  StoreBE16(base + pkt, static_cast<uint16_t>(len));
  const uint32_t cs = self + 4u;
  const uint32_t q = self + 32u;

  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.u64 = q;
  ctx.r4.u64 = pkt;
  ctx.r5.u64 = len;
  sub_82D25048(ctx, base);
  int32_t status = ctx.r3.s32;
  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);

  while (status == 52) {
    base[self + 68u] = 1u;
    StoreBE32(base + self + 148u, LoadBE32(base + self + 148u) + 1u);
    ctx.r3.u64 = self + 156u;
    sub_82D24990(ctx, base);
    ctx.r3.u64 = LoadBE32(base + self + 176u);
    ctx.r4.u64 = static_cast<uint64_t>(static_cast<int64_t>(-1));
    sub_82955CD8(ctx, base);
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = q;
    ctx.r4.u64 = pkt;
    ctx.r5.u64 = len;
    sub_82D25048(ctx, base);
    status = ctx.r3.s32;
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
  }
  ctx.r3.u64 = static_cast<uint64_t>(static_cast<int64_t>(status));
  ctx.r1.u32 = old_r1;
}

// sub_82938AE0 (crackdown2_recomp.28.cpp:17291, 122L, 50 callers)
REX_HOOK_RAW(sub_82938AE0) {
  if (!Wave15NativeHooksEnabled() || !base) {
    __imp__sub_82938AE0(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  uint32_t slot = 0u;
  if (idx > 0) {
    slot = LoadBE32(base + self + 12u) + ((static_cast<uint32_t>(idx) << 3) & 0xFFFFFFF8u) - 8u;
    if (slot >= LoadBE32(base + self + 8u)) {
      ctx.r3.u64 = 0u;
      ctx.r1.u32 = old_r1;
      return;
    }
  } else {
    sub_82937FE0(ctx, base);
    slot = ctx.r3.u32;
  }
  if (slot == 0u) {
    ctx.r3.u64 = 0u;
    ctx.r1.u32 = old_r1;
    return;
  }
  if (static_cast<int32_t>(LoadBE32(base + slot)) == 4) {
    ctx.r3.u64 = LoadBE32(base + slot + 4u) + 16u;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = slot;
  sub_82947CF0(ctx, base);
  const uint32_t out = (ctx.r3.s32 != 0) ? (LoadBE32(base + slot + 4u) + 16u) : 0u;
  const uint32_t hdr = LoadBE32(base + self + 16u);
  if (LoadBE32(base + hdr + 36u) >= LoadBE32(base + hdr + 32u)) {
    ctx.r3.u64 = self;
    sub_82947A98(ctx, base);
  }
  ctx.r3.u64 = out;
  ctx.r1.u32 = old_r1;
}
