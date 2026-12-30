// crackdown2 - Wave 14 native C++/AVX2 replacements (114 strictly verified functions).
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
//   - Wave 14 staged here:                   +114 unique functions (+0.152%)
//       - 33 clean top-caller functions (w14_p1.txt, 9,203..183 callers)
//       - 32 clean top-caller functions (w14_p2.txt, 177..90 callers)
//       - 47 clean top-caller functions (w14_p3.txt, 89..75 callers)
//       -  2 deferred large Wave 11 callees (sub_82660C18 579L, sub_82280230 645L)
//   - Cumulative if Waves 12 + 13 + 14 integrated: 539 / 74,987 (0.719%)
//       [330 / 74,987 (0.440%) in CPU-perf]
//   - 5% target by function count = 3,749 functions (3,210 remaining after Wave 14).
//
// Deferred large VMX Wave 11 callees (2):
//   - sub_8276D2A0 (1000L, 3 callers): heavy VMX/Altivec (vrsqrtefp128, lvlx128 + kVectorMaskL,
//     SetFlushMode(vscr.nj), mfcr bit extraction).
//   - sub_827989A0 (1247L, 4 callers): heavy VMX/Altivec (lvlx128 + kVectorMaskL, vcfpsxws128
//     with vscr.sat saturation tracking, vrlimi128, fcfid/fctiwz).
//
// Skipped high-caller varargs thunks (15, top examples):
//   sub_82A625A0 (1271), sub_82A5BF70 (888), sub_8264EDF8 (434), sub_825D0CF0 (402),
//   sub_8264ED78 (346), sub_829C2748 (320), sub_82F1A300 (290), sub_8296EE40 (223),
//   sub_82F1A3E8 (213), sub_82F1B480 (210), sub_82936708 (166), sub_82A62910 (158),
//   sub_82A58120 (147), sub_829F63A8 (124), sub_82DAA840 (121).
// Skipped high-caller >175L functions (15, top examples):
//   sub_82D9FB58 (665, 280L), sub_822F52C8 (405, 466L), sub_8298F708 (396, 1624L),
//   sub_8228FB80 (374, 950L), sub_8264CF78 (290, 310L), sub_824388E8 (274, 227L),
//   sub_827B0080 (209, 189L), sub_82227420 (208, 235L), sub_82319330 (192, 755L),
//   sub_8277E660 (183, 415L), sub_822FCA80 (164, 320L), sub_82324AF0 (162, 710L),
//   sub_8230D718 (143, 458L), sub_82E19860 (142, 226L), sub_82B32010 (133, 660L).
//
// Guarded by CD2_NO_CPU_PERF_HOOKS=1 to fall back to recompiled PPC implementations for A/B testing.

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <immintrin.h>

#include <rex/ppc/hook.h>

namespace {

inline bool Wave14NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE14");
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

inline __m128 LoadBEVec4(const uint8_t* base, uint32_t ea) {
  const uint32_t aligned = ea & ~0xFu;
  const __m128i swap = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  const __m128i raw = _mm_loadu_si128(reinterpret_cast<const __m128i*>(base + aligned));
  return _mm_castsi128_ps(_mm_shuffle_epi8(raw, swap));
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
// Part 1: Top-caller functions w14_p1.txt (33 functions, 9,203..183 callers)
// ============================================================================

// sub_82F03018 (crackdown2_recomp.116.cpp:30575, 7L, 9203 callers)
REX_HOOK_RAW(sub_82F03018) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F03018(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32);
}

// sub_8264DCF8 (crackdown2_recomp.107.cpp:10517, 102L, 3509 callers)
REX_HOOK_RAW(sub_8264DCF8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264DCF8(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  if (ptr == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (ptr >= 0xA0000000u) {
    sub_82955A30(ctx, base);
    const uint32_t sz = ctx.r3.u32;
    sub_8264D680(ctx, base);
    ctx.r4.s64 = 1;
    ctx.r5.s64 = 0;
    ctx.r6.u64 = sz;
    sub_82273648(ctx, base);
    ctx.r3.u64 = ptr;
    sub_82955A48(ctx, base);
  } else {
    sub_8264D680(ctx, base);
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = ptr;
    sub_8264D4C8(ctx, base);
    const uint32_t sz = ctx.r3.u32;
    sub_8264D680(ctx, base);
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.u64 = sz;
    sub_82273648(ctx, base);
    ctx.r3.u64 = ptr;
    sub_8231DD18(ctx, base);
    sub_8264D680(ctx, base);
    __imp__RtlLeaveCriticalSection(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_8264DDA0 (crackdown2_recomp.26.cpp:9904, 69L, 2238 callers)
REX_HOOK_RAW(sub_8264DDA0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264DDA0(ctx, base);
    return;
  }
  const uint32_t req = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 16;
  ctx.r4.u64 = req;
  sub_8264CF78(ctx, base);
  const uint32_t mem = ctx.r3.u32;
  sub_8264D4C8(ctx, base);
  const uint32_t sz = ctx.r3.u32;
  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = sz;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = req;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r1.u32 = old_r1;
}

// sub_8264E5A8 (crackdown2_recomp.230.cpp:11547, 159L, 1403 callers)
REX_HOOK_RAW(sub_8264E5A8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264E5A8(ctx, base);
    return;
  }
  const uint32_t flags = LoadBE32(base + 0x83A3B3A4u);
  if ((flags & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A3B3A0u);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + 0x83A3B3A4u, flags | 1u);
  ctx.r3.s64 = 40;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) {
    StoreBE32(base + 0x83A3B3A0u, 0u);
    ctx.r3.s64 = 0;
    ctx.r1.u32 = old_r1;
    return;
  }
  sub_82453B80(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) StoreBE32(base + node, 0u);
  if (node + 4u != 0u) StoreBE32(base + (node + 4u), 0u);
  if (node + 8u != 0u) StoreBE32(base + (node + 8u), 0u);
  base[node + 21u] = 0u;
  base[node + 20u] = 1u;
  StoreBE32(base + obj + 4u, node);
  base[node + 21u] = 1u;
  const uint32_t n1 = LoadBE32(base + obj + 4u);
  StoreBE32(base + n1 + 4u, n1);
  const uint32_t n2 = LoadBE32(base + obj + 4u);
  StoreBE32(base + n2 + 0u, n2);
  const uint32_t n3 = LoadBE32(base + obj + 4u);
  StoreBE32(base + n3 + 8u, n3);
  StoreBE32(base + obj + 8u, 0u);
  StoreBE32(base + obj + 16u, 0u);
  StoreBE32(base + obj + 20u, 0u);
  StoreBE32(base + obj + 24u, 0u);
  sub_8264E9D0(ctx, base);
  const uint32_t head = ctx.r3.u32;
  if (head != 0u) StoreBE32(base + head, head);
  if (head + 4u != 0u) StoreBE32(base + (head + 4u), head);
  StoreBE32(base + obj + 32u, head);
  StoreBE32(base + obj + 36u, 0u);
  StoreBE32(base + 0x83A3B3A0u, obj);
  ctx.r3.u64 = obj;
  ctx.r1.u32 = old_r1;
}

// sub_82D988C0 (crackdown2_recomp.225.cpp:27985, 92L, 1179 callers)
REX_HOOK_RAW(sub_82D988C0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D988C0(ctx, base);
    return;
  }
  const uint32_t handle = ctx.r3.u32;
  if (handle == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t table = LoadBE32(base + 0x832F4E9Cu);
  const uint32_t outer_off = std::rotl(handle, 15) & 0x7FF8u;
  const uint32_t inner_off = std::rotl(handle, 22) & 0x3FCu;
  const uint32_t bucket = LoadBE32(base + (table + outer_off) + 4u);
  const uint32_t slot = LoadBE32(base + (bucket + inner_off));
  const uint32_t mgr = LoadBE32(base + slot + 20u);
  if (base[mgr + 100u] != 0u) {
    const uint32_t cs = mgr + 72u;
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = LoadBE32(base + mgr + 104u);
    ctx.r4.u64 = slot;
    ctx.r5.u64 = handle;
    sub_821F7990(ctx, base);
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
  } else {
    ctx.r3.u64 = LoadBE32(base + mgr + 104u);
    ctx.r4.u64 = slot;
    ctx.r5.u64 = handle;
    sub_821F7990(ctx, base);
  }
  if (handle == LoadBE32(base + mgr + 20u)) {
    ctx.r3.u64 = mgr;
    sub_82D98800(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_825D0E00 (crackdown2_recomp.240.cpp:9435, 92L, 732 callers)
REX_HOOK_RAW(sub_825D0E00) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_825D0E00(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self + 0u, ctx.r4.u32);
  StoreBE32(base + self + 4u, ctx.r5.u32);
  StoreBE32(base + self + 8u, ctx.r6.u32);
  StoreBE32(base + self + 12u, ctx.r7.u32);
  StoreBE32(base + self + 16u, ctx.r8.u32);
  StoreBE32(base + self + 20u, 0u);
  base[self + 29u] = ctx.r9.u8;
  StoreBE32(base + self + 24u, ctx.r10.u32);
  const uint32_t mgr = LoadBE32(base + 0x83800AF4u);
  if (mgr == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t sentinel = LoadBE32(base + mgr + 80u);
  StoreBE32(base + sp + 80u, self);
  uint32_t cur = LoadBE32(base + sentinel);
  while (cur != sentinel) {
    const uint32_t elem = LoadBE32(base + cur + 8u);
    ctx.r3.u64 = LoadBE32(base + self);
    ctx.r4.u64 = LoadBE32(base + elem);
    sub_82F1BD60(ctx, base);
    if (ctx.r3.s32 == 0) {
      ctx.r1.u32 = old_r1;
      return;
    }
    cur = LoadBE32(base + cur);
    if (cur == LoadBE32(base + mgr + 80u)) break;
  }
  ctx.r3.u64 = mgr + 76u;
  ctx.r4.u64 = sp + 80u;
  sub_827FAF00(ctx, base);
  ctx.r3.u64 = mgr;
  sub_825CEA78(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_82229A88 (crackdown2_recomp.100.cpp:385, 74L, 653 callers)
REX_HOOK_RAW(sub_82229A88) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82229A88(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t parent = LoadBE32(base + self + 4u);
  if (parent != self && parent != 0u) {
    const uint32_t rc = LoadBE32(base + parent + 8u) - 1u;
    StoreBE32(base + parent + 8u, rc);
    if (rc == 0u) {
      ctx.r3.u64 = parent;
      sub_82229A88(ctx, base);
    }
  }
  StoreBE32(base + sp + 80u, self);
  const uint32_t mgr = LoadBE32(base + (self & 0xFFFFFC00u));
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = sp + 80u;
  sub_82DB3668(ctx, base);
  ctx.r3.u64 = mgr;
  ctx.r4.u64 = self;
  sub_82DB3510(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_827FAF00 (crackdown2_recomp.115.cpp:14210, 122L, 603 callers)
REX_HOOK_RAW(sub_827FAF00) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_827FAF00(ctx, base);
    return;
  }
  const uint32_t list = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 208u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t head = LoadBE32(base + list + 4u);
  const uint32_t prev = LoadBE32(base + head + 4u);
  sub_8245A558(ctx, base);
  const uint32_t node = ctx.r3.u32;
  if (node != 0u) StoreBE32(base + node, head);
  const uint32_t node_p4 = node + 4u;
  if (node_p4 != 0u) StoreBE32(base + node_p4, prev);
  const uint32_t node_p8 = node + 8u;
  if (node_p8 != 0u) StoreBE32(base + node_p8, LoadBE32(base + src));
  const uint32_t cur_sz = LoadBE32(base + list + 8u);
  if ((0x3FFFFFFFu - cur_sz) < 1u) {
    ctx.r3.u64 = sp + 80u;
    ctx.r4.u64 = 0x820F99C0u;
    sub_823CD588(ctx, base);
    ctx.r3.u64 = sp + 112u;
    ctx.r4.u64 = sp + 80u;
    sub_823CD978(ctx, base);
    StoreBE32(base + sp + 112u, 0x820FAA24u);
    ctx.r3.u64 = sp + 112u;
    sub_823CDB90(ctx, base);
    StoreBE32(base + sp + 112u, 0x820FAA24u);
    ctx.r3.u64 = sp + 112u;
    sub_823CDA98(ctx, base);
    ctx.r3.u64 = sp + 80u;
    sub_823D0E80(ctx, base);
  }
  StoreBE32(base + list + 8u, LoadBE32(base + list + 8u) + 1u);
  StoreBE32(base + head + 4u, node);
  StoreBE32(base + LoadBE32(base + node_p4), node);
  ctx.r1.u32 = old_r1;
}

// sub_82D98DC8 (crackdown2_recomp.118.cpp:29127, 52L, 542 callers)
REX_HOOK_RAW(sub_82D98DC8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D98DC8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t old_rc = PpcAtomicAddBE32(base + obj + 4u, 0xFFFFFFFFu);
  if (old_rc != 1u || obj == 0u) return;
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r4.s64 = 1;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82580578 (crackdown2_recomp.42.cpp:8175, 5L, 536 callers)
REX_HOOK_RAW(sub_82580578) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82580578(ctx, base);
    return;
  }
}

// sub_8264DEF8 (crackdown2_recomp.15.cpp:10814, 99L, 490 callers)
REX_HOOK_RAW(sub_8264DEF8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264DEF8(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r3.u32;
  const uint32_t tag = ctx.r4.u32;
  if (ptr == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (ptr >= 0xA0000000u) {
    sub_82955A30(ctx, base);
    const uint32_t sz = ctx.r3.u32;
    sub_8264D680(ctx, base);
    ctx.r4.s64 = 1;
    ctx.r5.s64 = 79;
    ctx.r6.u64 = sz;
    sub_82273648(ctx, base);
    ctx.r3.u64 = ptr;
    ctx.r4.u64 = tag;
    sub_82956580(ctx, base);
  } else {
    sub_8264D680(ctx, base);
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = ptr;
    sub_8264D4C8(ctx, base);
    const uint32_t sz = ctx.r3.u32;
    sub_8264D680(ctx, base);
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 79;
    ctx.r6.u64 = sz;
    sub_82273648(ctx, base);
    ctx.r3.u64 = ptr;
    sub_8231DD18(ctx, base);
    sub_8264D680(ctx, base);
    __imp__RtlLeaveCriticalSection(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F02E30 (crackdown2_recomp.53.cpp:30933, 93L, 465 callers)
REX_HOOK_RAW(sub_82F02E30) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F02E30(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_82F02BE8(ctx, base);
  uint32_t node = LoadBE32(base + LoadBE32(base + ctx.r3.u32 + 4u));
  StoreBE32(base + sp + 80u, node);
  sub_82F02BE8(ctx, base);
  uint32_t end = LoadBE32(base + ctx.r3.u32 + 4u);
  while (node != end) {
    ctx.r3.u64 = LoadBE32(base + node + 16u);
    sub_82771620(ctx, base);
    ctx.r3.u64 = sp + 80u;
    sub_82F04C10(ctx, base);
    sub_82F02BE8(ctx, base);
    end = LoadBE32(base + ctx.r3.u32 + 4u);
    node = LoadBE32(base + sp + 80u);
  }
  sub_82F02BE8(ctx, base);
  const uint32_t map = ctx.r3.u32;
  const uint32_t head = LoadBE32(base + map + 4u);
  ctx.r4.u64 = LoadBE32(base + head + 4u);
  sub_828ECF00(ctx, base);
  const uint32_t h1 = LoadBE32(base + map + 4u);
  StoreBE32(base + h1 + 4u, h1);
  StoreBE32(base + map + 8u, 0u);
  const uint32_t h2 = LoadBE32(base + map + 4u);
  StoreBE32(base + h2 + 0u, h2);
  const uint32_t h3 = LoadBE32(base + map + 4u);
  StoreBE32(base + h3 + 8u, h3);
  ctx.r1.u32 = old_r1;
}

// sub_82B2B700 (crackdown2_recomp.231.cpp:21681, 7L, 430 callers)
REX_HOOK_RAW(sub_82B2B700) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82B2B700(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 4u);
}

// sub_82771620 (crackdown2_recomp.28.cpp:12413, 5L, 427 callers)
REX_HOOK_RAW(sub_82771620) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82771620(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_8264DCF8(ctx, base);
}

// sub_82438418 (crackdown2_recomp.4.cpp:5722, 151L, 405 callers)
REX_HOOK_RAW(sub_82438418) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82438418(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t pos = ctx.r5.u32;
  const uint32_t max_len = ctx.r6.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (LoadBE32(base + src + 20u) < pos) {
    sub_82F15FD0(ctx, base);
  }
  const uint32_t rem = LoadBE32(base + src + 20u) - pos;
  const uint32_t count = (max_len < rem) ? max_len : rem;
  if (dst == src) {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = count + pos;
    ctx.r5.s64 = -1;
    sub_825D0598(ctx, base);
    ctx.r3.u64 = dst;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = pos;
    sub_825D0598(ctx, base);
  } else {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = count;
    ctx.r5.s64 = 0;
    sub_823A4350(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      const uint32_t src_cap = LoadBE32(base + src + 24u);
      const uint32_t src_ptr = (src_cap < 8u) ? (src + 4u) : LoadBE32(base + src + 4u);
      const uint32_t dst_cap = LoadBE32(base + dst + 24u);
      const uint32_t dst_buf = dst + 4u;
      const uint32_t dst_ptr = (dst_cap < 8u) ? dst_buf : LoadBE32(base + dst_buf);
      const uint32_t nbytes = count << 1;
      ctx.r3.u64 = dst_ptr;
      ctx.r4.u64 = dst_cap << 1;
      ctx.r5.u64 = src_ptr + (pos << 1);
      ctx.r6.u64 = nbytes;
      sub_82F17BE0(ctx, base);
      StoreBE32(base + dst + 20u, count);
      const uint32_t final_cap = LoadBE32(base + dst + 24u);
      const uint32_t final_ptr = (final_cap < 8u) ? dst_buf : LoadBE32(base + dst_buf);
      StoreBE16(base + (final_ptr + nbytes), 0u);
    }
  }
  ctx.r3.u64 = dst;
  ctx.r1.u32 = old_r1;
}

// sub_8264DEF0 (crackdown2_recomp.21.cpp:10516, 5L, 398 callers)
REX_HOOK_RAW(sub_8264DEF0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264DEF0(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_8264DAF0(ctx, base);
}

// sub_82F17B20 (crackdown2_recomp.153.cpp:31674, 112L, 382 callers)
REX_HOOK_RAW(sub_82F17B20) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F17B20(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t dst_sz = ctx.r4.u32;
  const uint32_t src = ctx.r5.u32;
  const uint32_t count = ctx.r6.u32;
  if (count == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (dst == 0u || src == 0u) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 22u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.s64 = 22;
  } else if (dst_sz < count) {
    sub_82F1EB18(ctx, base);
    StoreBE32(base + ctx.r3.u32, 34u);
    ctx.r3.s64 = 0;
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = 0;
    ctx.r7.s64 = 0;
    sub_82F25748(ctx, base);
    ctx.r3.s64 = 34;
  } else {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = src;
    ctx.r5.u64 = count;
    sub_82F17F20(ctx, base);
    ctx.r3.s64 = 0;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82BA47E8 (crackdown2_recomp.178.cpp:22076, 5L, 369 callers)
REX_HOOK_RAW(sub_82BA47E8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82BA47E8(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_82F21F60(ctx, base);
}

// sub_827EB880 (crackdown2_recomp.156.cpp:13767, 85L, 349 callers)
REX_HOOK_RAW(sub_827EB880) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_827EB880(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = sp + 96u;
  sub_824388E8(ctx, base);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = self + 268u;
  ctx.r5.u64 = sp + 96u;
  sub_827FFB40(ctx, base);
  if (LoadBE32(base + sp + 120u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + sp + 100u);
    sub_8264DCF8(ctx, base);
  }
  const uint32_t end_node = LoadBE32(base + self + 272u);
  const uint32_t found = LoadBE32(base + sp + 80u);
  StoreBE32(base + sp + 116u, 0u);
  StoreBE32(base + sp + 120u, 7u);
  StoreBE16(base + sp + 100u, 0u);
  if (found == end_node) {
    ctx.r3.s64 = -1;
  } else {
    ctx.r3.u64 = LoadBE32(base + found + 40u);
  }
  ctx.r1.u32 = old_r1;
}

// sub_8264A890 (crackdown2_recomp.173.cpp:10122, 115L, 310 callers)
REX_HOOK_RAW(sub_8264A890) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264A890(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t id = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + sp + 156u, id);
  StoreBE32(base + self + 16u, 0u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
  StoreBE32(base + self + 40u, 0u);
  if (static_cast<int32_t>(id) != -1) {
    base[self + 44u] = 0u;
    StoreBE32(base + self + 0u, id);
    StoreBE32(base + self + 4u, a5);
    StoreBE32(base + self + 8u, a6);
    std::memset(base + self + 45u, 0, 40);
    StoreBE32(base + sp + 80u, id);
    StoreBE32(base + sp + 84u, self);
    const uint32_t next = LoadBE32(base + 0x83800C38u) + 1u;
    StoreBE32(base + 0x83800C38u, next);
    StoreBE32(base + self + 88u, next);
    sub_8264A7C0(ctx, base);
    ctx.r4.u64 = ctx.r3.u32;
    ctx.r3.u64 = sp + 88u;
    ctx.r5.u64 = sp + 80u;
    sub_8264AF78(ctx, base);
    sub_8264A758(ctx, base);
    ctx.r4.u64 = self + 4u;
    ctx.r5.u64 = sp + 156u;
    sub_8264ADF8(ctx, base);
  }
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82B334D8 (crackdown2_recomp.80.cpp:22715, 96L, 297 callers)
REX_HOOK_RAW(sub_82B334D8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82B334D8(ctx, base);
    return;
  }
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t list_ptr = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const uint32_t a8 = ctx.r8.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = a3;
  ctx.r4.u64 = a6;
  ctx.r5.u64 = a7;
  ctx.r6.u64 = a8;
  sub_82A6ED98(ctx, base);
  ctx.r4.u64 = ctx.r3.u32;
  ctx.r3.u64 = a3;
  ctx.r5.s64 = 35;
  sub_82A774D8(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  ctx.r4.u64 = a3;
  ctx.r5.u64 = a4;
  ctx.r6.u64 = a6;
  ctx.r7.u64 = a7;
  ctx.r8.u64 = a8;
  sub_82B32E58(ctx, base);
  if (list_ptr != 0u) {
    const uint32_t link = (obj & 0xFFFFFFFEu) + 36u;
    const uint32_t old_head = LoadBE32(base + list_ptr);
    const uint32_t tagged_prev = (list_ptr - 36u) | 1u;
    const uint32_t back_ptr = link - 36u;
    const uint32_t new_head = link + 4u;
    StoreBE32(base + link, old_head);
    const uint32_t next_untagged = LoadBE32(base + list_ptr) & 0xFFFFFFFEu;
    StoreBE32(base + next_untagged, back_ptr);
    StoreBE32(base + link + 4u, tagged_prev);
    StoreBE32(base + list_ptr, new_head);
  }
  ctx.r3.u64 = obj;
  ctx.r1.u32 = old_r1;
}

// sub_82CBC9F0 (crackdown2_recomp.151.cpp:25824, 98L, 293 callers)
REX_HOOK_RAW(sub_82CBC9F0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82CBC9F0(ctx, base);
    return;
  }
  const uint32_t pool_idx = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  if (size == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t pool = LoadBE32(base + 0x832E1238u) + (((pool_idx + (pool_idx << 2)) << 4));
  const uint32_t cs = pool + 36u;
  ctx.r3.u64 = cs;
  __imp__RtlEnterCriticalSection(ctx, base);
  const uint32_t mode = LoadBE32(base + pool + 68u);
  const uint32_t heap = LoadBE32(base + pool + 64u);
  ctx.r3.u64 = heap;
  if (mode != 0u) {
    ctx.r4.u64 = mode;
    ctx.r5.u64 = size;
    sub_82CBDED8(ctx, base);
  } else {
    ctx.r4.u64 = size;
    sub_82CBDE60(ctx, base);
  }
  const uint32_t ptr = ctx.r3.u32;
  if (ptr != 0u) {
    sub_82CBDD90(ctx, base);
    StoreBE32(base + pool + 72u, LoadBE32(base + pool + 72u) + (ctx.r3.u32 + 8u));
  }
  ctx.r3.u64 = cs;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = ptr;
  ctx.r1.u32 = old_r1;
}

// sub_82BA4B18 (crackdown2_recomp.218.cpp:21060, 88L, 275 callers)
REX_HOOK_RAW(sub_82BA4B18) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82BA4B18(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t elem_sz = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t cur_cnt = LoadBE32(base + vec + 4u);
  const uint32_t new_cap = (cur_cnt != 0u) ? (cur_cnt << 1) : 1u;
  const uint32_t tls = LoadBE32(base + ctx.r13.u32);
  const uint32_t alloc = LoadBE32(base + tls + 4u);
  ctx.r3.u64 = alloc;
  ctx.r4.u64 = new_cap * elem_sz;
  ctx.r5.s64 = 20;
  sub_82BA4508(ctx, base);
  const uint32_t new_buf = ctx.r3.u32;
  const uint32_t copy_cnt = LoadBE32(base + vec + 4u);
  ctx.r4.u64 = LoadBE32(base + vec);
  ctx.r5.u64 = copy_cnt * elem_sz;
  sub_82ED8078(ctx, base);
  const uint32_t flags = LoadBE32(base + vec + 8u);
  if ((flags & 0x80000000u) == 0u) {
    const uint32_t old_cap = flags & 0x3FFFFFFFu;
    ctx.r3.u64 = LoadBE32(base + tls + 4u);
    ctx.r4.u64 = LoadBE32(base + vec);
    ctx.r5.u64 = old_cap * elem_sz;
    ctx.r6.s64 = 20;
    sub_82BA45A8(ctx, base);
  }
  const uint32_t flags2 = LoadBE32(base + vec + 8u);
  StoreBE32(base + vec, new_buf);
  StoreBE32(base + vec + 8u, (flags2 & 0x40000000u) | new_cap);
  ctx.r1.u32 = old_r1;
}

// sub_82BA4A90 (crackdown2_recomp.72.cpp:23016, 79L, 271 callers)
REX_HOOK_RAW(sub_82BA4A90) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82BA4A90(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t new_cap = ctx.r4.u32;
  const uint32_t elem_sz = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t tls = LoadBE32(base + ctx.r13.u32);
  ctx.r3.u64 = LoadBE32(base + tls + 4u);
  ctx.r4.u64 = new_cap * elem_sz;
  ctx.r5.s64 = 20;
  sub_82BA4508(ctx, base);
  const uint32_t new_buf = ctx.r3.u32;
  const uint32_t copy_cnt = LoadBE32(base + vec + 4u);
  ctx.r4.u64 = LoadBE32(base + vec);
  ctx.r5.u64 = copy_cnt * elem_sz;
  sub_82ED8078(ctx, base);
  const uint32_t flags = LoadBE32(base + vec + 8u);
  if ((flags & 0x80000000u) == 0u) {
    const uint32_t old_cap = flags & 0x3FFFFFFFu;
    ctx.r3.u64 = LoadBE32(base + tls + 4u);
    ctx.r4.u64 = LoadBE32(base + vec);
    ctx.r5.u64 = old_cap * elem_sz;
    ctx.r6.s64 = 20;
    sub_82BA45A8(ctx, base);
  }
  const uint32_t flags2 = LoadBE32(base + vec + 8u);
  StoreBE32(base + vec, new_buf);
  StoreBE32(base + vec + 8u, (flags2 & 0x40000000u) | new_cap);
  ctx.r1.u32 = old_r1;
}

// sub_82B6F7C8 (crackdown2_recomp.222.cpp:23167, 79L, 266 callers)
REX_HOOK_RAW(sub_82B6F7C8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82B6F7C8(ctx, base);
    return;
  }
  const uint32_t vec = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t needed = idx + 1u;
  if (needed > LoadBE32(base + vec + 4u)) {
    StoreBE32(base + vec + 4u, needed);
  }
  uint32_t cap = LoadBE32(base + vec);
  while (idx >= cap) {
    cap <<= 1;
    StoreBE32(base + vec, cap);
  }
  const uint32_t old_buf = LoadBE32(base + vec + 8u);
  ctx.r3.u64 = LoadBE32(base + vec + 12u);
  ctx.r4.u64 = cap << 2;
  sub_82B2AFF0(ctx, base);
  const uint32_t new_buf = ctx.r3.u32;
  StoreBE32(base + vec + 8u, new_buf);
  ctx.r4.u64 = old_buf;
  ctx.r5.u64 = LoadBE32(base + vec + 4u) << 2;
  sub_82F1E480(ctx, base);
  ctx.r3.u64 = LoadBE32(base + vec + 12u);
  ctx.r4.u64 = old_buf;
  sub_82B2B178(ctx, base);
  ctx.r3.u64 = LoadBE32(base + vec + 8u) + (idx << 2);
  ctx.r1.u32 = old_r1;
}

// sub_8245C7F0 (crackdown2_recomp.17.cpp:5633, 105L, 249 callers)
REX_HOOK_RAW(sub_8245C7F0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8245C7F0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t prev_slot = LoadBE32(base + self + 288u);
  if (prev_slot != 0u) {
    const uint32_t next_obj = LoadBE32(base + self + 292u);
    if (next_obj != 0u) {
      StoreBE32(base + next_obj + 288u, prev_slot);
    }
    const uint32_t ps = LoadBE32(base + self + 288u);
    const uint32_t no = LoadBE32(base + self + 292u);
    StoreBE32(base + ps, no);
  }
  ctx.r3.u64 = self;
  sub_822BB700(ctx, base);
  const uint32_t shared = LoadBE32(base + self + 64u);
  const uint32_t rc = LoadBE32(base + shared + 28u) - 1u;
  StoreBE32(base + shared + 28u, rc);
  if ((rc & 0x7FFFFFFFu) == 0u) {
    ctx.r3.u64 = shared;
    sub_827EDE20(ctx, base);
    ctx.r3.u64 = shared;
    sub_8264DCF8(ctx, base);
  }
  const uint32_t buf = LoadBE32(base + self + 140u);
  if (buf != 0u) {
    ctx.r3.u64 = buf;
    sub_8264DCF8(ctx, base);
    StoreBE32(base + self + 140u, 0u);
  }
  ctx.r3.u64 = self;
  sub_8264DCF8(ctx, base);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82255748 (crackdown2_recomp.19.cpp:598, 174L, 243 callers)
REX_HOOK_RAW(sub_82255748) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82255748(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint8_t tag = base[self];
  if (tag != 5u && tag != 6u && tag != 7u && tag != 8u && tag != 9u && tag != 11u && tag != 12u) {
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (tag == 8u || tag == 12u) {
    const uint32_t p = self + 4u;
    const uint32_t o0 = LoadBE32(base + p);
    if (o0 != 0u) {
      if ((base[p + 8u] & 2u) == 0u) {
        const uint32_t cur0 = LoadBE32(base + p);
        if (cur0 != 0u) {
          ctx.r3.u64 = cur0;
          sub_82D9FB58(ctx, base);
        }
      }
      const uint8_t flags = base[p + 8u];
      StoreBE32(base + p, 0u);
      if ((flags & 1u) == 0u) {
        const uint32_t cur1 = LoadBE32(base + p + 4u);
        if (cur1 != 0u) {
          ctx.r3.u64 = cur1;
          sub_82D9FB58(ctx, base);
        }
      }
      StoreBE32(base + p + 4u, 0u);
    }
  } else if (tag == 7u) {
    const uint32_t obj = LoadBE32(base + self + 4u);
    if (obj != 0u) {
      const int32_t rc = static_cast<int32_t>(LoadBE32(base + obj) - 1u);
      StoreBE32(base + obj, static_cast<uint32_t>(rc));
      if (rc <= 0) {
        ctx.r3.u64 = obj;
        sub_82DB69F0(ctx, base);
        ctx.r3.u64 = obj;
        sub_82D988C0(ctx, base);
      }
      StoreBE32(base + self + 4u, 0u);
    }
  } else if (tag == 6u || tag == 9u) {
    const uint32_t obj = LoadBE32(base + self + 4u);
    if (obj != 0u) {
      ctx.r3.u64 = obj;
      sub_82D9FB58(ctx, base);
      StoreBE32(base + self + 4u, 0u);
    }
  } else {
    // tag == 5 || tag == 11
    const uint32_t obj = LoadBE32(base + self + 4u);
    const uint32_t rc = LoadBE32(base + obj + 8u) - 1u;
    StoreBE32(base + obj + 8u, rc);
    if (rc == 0u) {
      ctx.r3.u64 = obj;
      sub_82229A88(ctx, base);
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F38D40 (crackdown2_recomp.110.cpp:34087, 5L, 225 callers)
REX_HOOK_RAW(sub_82F38D40) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F38D40(ctx, base);
    return;
  }
  REX_MUSTTAIL return __imp__DbgBreakPoint(ctx, base);
}

// sub_8264D988 (crackdown2_recomp.210.cpp:9885, 158L, 224 callers)
REX_HOOK_RAW(sub_8264D988) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8264D988(ctx, base);
    return;
  }
  const uint32_t size = ctx.r3.u32;
  uint32_t align = ctx.r4.u32;
  const int32_t kind = ctx.r5.s32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  bool use_default = false;
  if (kind == 39 || kind == 53 || kind == 65 || kind == 75) {
    use_default = true;
  } else if (kind < 39) {
    const uint32_t idx = static_cast<uint32_t>(kind - 20);
    if (idx <= 12u && idx != 4u && idx != 6u && idx != 8u) {
      use_default = true;
    }
  }
  if (use_default) {
    ctx.r3.u64 = size;
    ctx.r4.s64 = 4;
    sub_8264DA90(ctx, base);
    ctx.r1.u32 = old_r1;
    return;
  }
  if (align == 0u) align = 16u;
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.u64 = align;
  ctx.r4.u64 = size;
  sub_8264CF78(ctx, base);
  const uint32_t mem = ctx.r3.u32;
  sub_8264D4C8(ctx, base);
  const uint32_t sz = ctx.r3.u32;
  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = sz;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = size;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r1.u32 = old_r1;
}

// sub_829E4FD0 (crackdown2_recomp.227.cpp:18107, 103L, 201 callers)
REX_HOOK_RAW(sub_829E4FD0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_829E4FD0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const double f_arg = ctx.f1.f64;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.s64 = 128;
  sub_829E4AD0(ctx, base);
  uint32_t obj = 0u;
  if (ctx.r3.u32 != 0u) {
    obj = ctx.r3.u32;
    sub_82580578(ctx, base);
  }
  if (obj == 0u) {
    ctx.r3.s64 = -1;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = obj;
  ctx.r4.u64 = a4;
  ctx.r5.u64 = a5;
  ctx.r6.u64 = a6;
  ctx.f1.f64 = f_arg;
  sub_829E48C8(ctx, base);
  if (ctx.r3.s32 < 0) {
    ctx.r3.u64 = obj;
    sub_82580578(ctx, base);
    ctx.r3.u64 = obj;
    sub_829E4B28(ctx, base);
    ctx.r3.s64 = -1;
  } else {
    ctx.r3.u64 = self;
    ctx.r4.u64 = obj;
    sub_829E4CA8(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82760628 (crackdown2_recomp.83.cpp:13809, 79L, 189 callers)
REX_HOOK_RAW(sub_82760628) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82760628(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t flags = LoadBE32(base + 0x83A3EAF0u);
  if ((flags & 1u) == 0u) {
    StoreBE32(base + 0x83A3EAF0u, flags | 1u);
    ctx.r3.u64 = 0x83A3D500u;
    sub_827598E0(ctx, base);
    ctx.r3.u64 = 0x83041E20u;
    sub_82F17DC8(ctx, base);
  }
  sub_82840610(ctx, base);
  if (ctx.r3.s32 == 9) {
    ctx.r3.u64 = 0x83A3D500u;
  } else {
    ctx.r3.u64 = LoadBE32(base + 0x83800FD4u);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82D98DA0 (crackdown2_recomp.114.cpp:25140, 32L, 188 callers)
REX_HOOK_RAW(sub_82D98DA0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D98DA0(ctx, base);
    return;
  }
  PpcAtomicAddBE32(base + ctx.r3.u32 + 4u, 1u);
}

// sub_82DA1F60 (crackdown2_recomp.34.cpp:26681, 98L, 183 callers)
REX_HOOK_RAW(sub_82DA1F60) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82DA1F60(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_rc = PpcAtomicAddBE32(base + self + 4u, 0xFFFFFFFFu);
  std::atomic_thread_fence(std::memory_order_acq_rel);
  if (old_rc != 1u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t cb = LoadBE32(base + self + 8u);
  if (cb != 0u) {
    const uint32_t cb_vtbl = LoadBE32(base + cb);
    ctx.r3.u64 = cb;
    ctx.r4.u64 = self;
    ctx.ctr.u64 = LoadBE32(base + cb_vtbl + 4u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    StoreBE32(base + self + 8u, 0u);
  }
  const uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 1;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r1.u32 = old_r1;
}

// ============================================================================
// Part 2: Top-caller functions w14_p2.txt (32 functions, 177..90 callers)
// ============================================================================

// sub_827728E0 (crackdown2_recomp.116.cpp:12149, 122L, 177 callers)
REX_HOOK_RAW(sub_827728E0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_827728E0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + self, 0x82147460u);
  const uint32_t h1 = LoadBE32(base + self + 16u);
  uint32_t cur = LoadBE32(base + h1);
  while (cur != h1) {
    const uint32_t p = LoadBE32(base + cur + 8u);
    if (p != 0u) {
      ctx.r3.u64 = p;
      sub_8264DCF8(ctx, base);
    }
    cur = LoadBE32(base + cur);
    if (cur == LoadBE32(base + self + 16u)) break;
  }
  const uint32_t h2 = LoadBE32(base + self + 28u);
  cur = LoadBE32(base + h2);
  while (cur != h2) {
    const uint32_t p = LoadBE32(base + cur + 8u);
    if (p != 0u) {
      ctx.r3.u64 = p;
      sub_8264DCF8(ctx, base);
    }
    cur = LoadBE32(base + cur);
    if (cur == LoadBE32(base + self + 28u)) break;
  }
  ctx.r3.u64 = self + 12u;
  sub_8252BDE8(ctx, base);
  ctx.r3.u64 = self + 24u;
  sub_8252BDE8(ctx, base);
  ctx.r3.u64 = self + 24u;
  sub_8252BDE8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + self + 28u);
  sub_8264DCF8(ctx, base);
  StoreBE32(base + self + 28u, 0u);
  ctx.r3.u64 = self + 12u;
  sub_8252BDE8(ctx, base);
  ctx.r3.u64 = LoadBE32(base + self + 16u);
  sub_8264DCF8(ctx, base);
  StoreBE32(base + self + 16u, 0u);
  ctx.r1.u32 = old_r1;
}

// sub_8231E3C8 (crackdown2_recomp.167.cpp:2775, 168L, 177 callers)
REX_HOOK_RAW(sub_8231E3C8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8231E3C8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t len = ctx.r5.u32;
  const uint32_t needed = LoadBE32(base + self + 44u) + len;
  if (needed > 0x00019000u) {
    base[self + 60u] = 0u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (LoadBE32(base + self + 36u) == 0u || needed > LoadBE32(base + self + 40u)) {
    uint32_t new_cap = LoadBE32(base + self + 40u) << 1;
    if (needed > new_cap) new_cap = needed;
    sub_8264D680(ctx, base);
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.s64 = 16;
    ctx.r4.u64 = new_cap;
    sub_8264CF78(ctx, base);
    const uint32_t new_buf = ctx.r3.u32;
    sub_8264D4C8(ctx, base);
    const uint32_t sz = ctx.r3.u32;
    sub_8264D680(ctx, base);
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 0;
    ctx.r6.u64 = sz;
    sub_8264D770(ctx, base);
    sub_8264D680(ctx, base);
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.r3.u64 = new_buf;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = new_cap;
    sub_82954CA0(ctx, base);
    const uint32_t old_buf = LoadBE32(base + self + 36u);
    if (old_buf != 0u) {
      ctx.r3.u64 = new_buf;
      ctx.r4.u64 = old_buf;
      ctx.r5.u64 = LoadBE32(base + self + 40u);
      sub_82F1E480(ctx, base);
      const uint32_t old_buf2 = LoadBE32(base + self + 36u);
      if (old_buf2 != 0u) {
        ctx.r3.u64 = old_buf2;
        sub_8264DCF8(ctx, base);
        StoreBE32(base + self + 36u, 0u);
      }
    }
    StoreBE32(base + self + 36u, new_buf);
    StoreBE32(base + self + 40u, new_cap);
  }
  ctx.r3.u64 = LoadBE32(base + self + 36u) + LoadBE32(base + self + 44u);
  ctx.r4.u64 = src;
  ctx.r5.u64 = len;
  sub_82F1E480(ctx, base);
  StoreBE32(base + self + 44u, len + LoadBE32(base + self + 44u));
  ctx.r1.u32 = old_r1;
}

// sub_82772828 (crackdown2_recomp.64.cpp:13945, 110L, 176 callers)
REX_HOOK_RAW(sub_82772828) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82772828(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + self + 4u, ctx.r4.u32);
  StoreBE32(base + self + 8u, ctx.r5.u32);
  StoreBE32(base + self, 0x82147460u);
  sub_8245A558(ctx, base);
  const uint32_t n1 = ctx.r3.u32;
  if (n1 != 0u) StoreBE32(base + n1, n1);
  if (n1 + 4u != 0u) StoreBE32(base + (n1 + 4u), n1);
  StoreBE32(base + self + 16u, n1);
  StoreBE32(base + self + 20u, 0u);
  sub_8245A558(ctx, base);
  const uint32_t n2 = ctx.r3.u32;
  if (n2 != 0u) StoreBE32(base + n2, n2);
  if (n2 + 4u != 0u) StoreBE32(base + (n2 + 4u), n2);
  StoreBE32(base + self + 28u, n2);
  StoreBE32(base + self + 32u, 0u);
  sub_82771FD8(ctx, base);
  const uint32_t slot_ptr = ctx.r3.u32 + 32u;
  const uint32_t slot = LoadBE32(base + slot_ptr);
  if (slot != 0u) StoreBE32(base + slot, self);
  StoreBE32(base + slot_ptr, LoadBE32(base + slot_ptr) + 4u);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_828D25C8 (crackdown2_recomp.195.cpp:16672, 7L, 169 callers)
REX_HOOK_RAW(sub_828D25C8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828D25C8(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 16u);
}

// sub_82F25748 (crackdown2_recomp.4.cpp:32899, 44L, 169 callers)
REX_HOOK_RAW(sub_82F25748) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F25748(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t fn = LoadBE32(base + 0x83A484E0u);
  if (fn != 0u) {
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  } else {
    ctx.r3.s64 = 2;
    sub_82F34BE8(ctx, base);
    ppc_trap(ctx, base, 22);
  }
  ctx.r1.u32 = old_r1;
}

// sub_828D25B0 (crackdown2_recomp.190.cpp:16644, 7L, 158 callers)
REX_HOOK_RAW(sub_828D25B0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828D25B0(ctx, base);
    return;
  }
  ctx.r3.u64 = LoadBE32(base + ctx.r3.u32 + 20u);
}

// sub_82D9FE58 (crackdown2_recomp.144.cpp:24333, 107L, 153 callers)
REX_HOOK_RAW(sub_82D9FE58) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D9FE58(ctx, base);
    return;
  }
  const uint32_t desc = ctx.r4.u32;
  const uint32_t obj = ctx.r5.u32;
  const uint32_t tag = LoadBE32(base + desc + 4u) & 0x8Fu;
  if (tag < 4u || tag > 8u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (tag == 4u) {
    const uint32_t rc = LoadBE32(base + obj + 8u) - 1u;
    StoreBE32(base + obj + 8u, rc);
    if (rc == 0u) {
      ctx.r3.u64 = obj;
      sub_82229A88(ctx, base);
    }
  } else if (tag == 5u) {
    ctx.r3.u64 = obj - 12u;
    sub_82D98DC8(ctx, base);
  } else if (tag == 6u || tag == 7u) {
    ctx.r3.u64 = obj;
    sub_82DCCD80(ctx, base);
    sub_82D9FB58(ctx, base);
  } else {
    // tag == 8
    const int32_t rc = static_cast<int32_t>(LoadBE32(base + obj) - 1u);
    StoreBE32(base + obj, static_cast<uint32_t>(rc));
    if (rc <= 0) {
      ctx.r3.u64 = obj;
      sub_82DB69F0(ctx, base);
      ctx.r3.u64 = obj;
      sub_82D988C0(ctx, base);
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_8267D138 (crackdown2_recomp.39.cpp:11055, 101L, 144 callers)
REX_HOOK_RAW(sub_8267D138) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8267D138(ctx, base);
    return;
  }
  const uint32_t key = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 160u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = key;
  sub_8267D4B0(ctx, base);
  const uint32_t end_node = LoadBE32(base + 0x83840AD4u + 4u);
  uint32_t node = LoadBE32(base + sp + 80u);
  bool need_insert = (node == end_node);
  if (!need_insert) {
    ctx.r3.u64 = key;
    ctx.r4.u64 = node + 12u;
    sub_8267B540(ctx, base);
    need_insert = ((ctx.r3.u32 & 0xFFu) != 0u);
  }
  if (need_insert) {
    StoreBE32(base + sp + 116u, 0u);
    StoreBE32(base + sp + 120u, 7u);
    StoreBE16(base + sp + 100u, 0u);
    ctx.r3.u64 = sp + 96u;
    ctx.r4.u64 = key;
    ctx.r5.s64 = 0;
    ctx.r6.s64 = -1;
    sub_82438418(ctx, base);
    StoreBE32(base + sp + 124u, 0u);
    ctx.r3.u64 = sp + 80u;
    ctx.r4.u64 = node;
    ctx.r5.u64 = sp + 96u;
    sub_8267D298(ctx, base);
    node = LoadBE32(base + ctx.r3.u32);
    if (LoadBE32(base + sp + 120u) >= 8u) {
      ctx.r3.u64 = LoadBE32(base + sp + 100u);
      sub_8264DCF8(ctx, base);
    }
  }
  ctx.r3.u64 = node + 40u;
  ctx.r1.u32 = old_r1;
}

// sub_824319C8 (crackdown2_recomp.166.cpp:4954, 70L, 136 callers)
REX_HOOK_RAW(sub_824319C8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_824319C8(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 176u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = 0x820F9C58u;
  sub_823CD588(ctx, base);
  ctx.r3.u64 = sp + 112u;
  ctx.r4.u64 = sp + 80u;
  sub_823CD978(ctx, base);
  StoreBE32(base + sp + 112u, 0x820FAA24u);
  ctx.r3.u64 = sp + 112u;
  sub_823CDB90(ctx, base);
  StoreBE32(base + sp + 112u, 0x820FAA24u);
  ctx.r3.u64 = sp + 112u;
  sub_823CDA98(ctx, base);
  if (LoadBE32(base + sp + 104u) >= 16u) {
    ctx.r3.u64 = LoadBE32(base + sp + 84u);
    sub_8264DCF8(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_828F2E88 (crackdown2_recomp.1.cpp:17362, 107L, 126 callers)
REX_HOOK_RAW(sub_828F2E88) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828F2E88(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const int32_t idx = ctx.r8.s32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if ((a7 & 0xFFu) != 0u) {
    ctx.r5.s64 = 0;
    sub_828F2F40(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) == 0u) {
      constexpr uint32_t kMgr = 0x83A052C0u;
      ctx.r3.u64 = kMgr;
      ctx.r4.s64 = 2;
      sub_82887B90(ctx, base);
      base[kMgr + 8u] = 0u;
      ctx.r3.u64 = kMgr;
      ctx.r1.u32 = old_r1;
      return;
    }
  }
  constexpr uint32_t kMgr = 0x83A052C0u;
  const uint32_t arr_end = LoadBE32(base + self + 68u);
  const uint32_t arr_beg = LoadBE32(base + self + 64u);
  const int32_t count = static_cast<int32_t>(arr_end - arr_beg) >> 2;
  if (idx < count) {
    const uint32_t elem = LoadBE32(base + arr_beg + (static_cast<uint32_t>(idx) << 2));
    ctx.r3.u64 = LoadBE32(base + elem + 4u);
    ctx.r4.u64 = a4;
    ctx.r5.u64 = kMgr;
    ctx.r6.u64 = a5;
    ctx.r7.u64 = a6;
    sub_828D24C8(ctx, base);
  }
  ctx.r3.u64 = kMgr;
  ctx.r1.u32 = old_r1;
}

// sub_82F1A2E8 (crackdown2_recomp.252.cpp:30534, 7L, 123 callers)
REX_HOOK_RAW(sub_82F1A2E8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F1A2E8(ctx, base);
    return;
  }
  ctx.r4.s64 = 0;
  REX_MUSTTAIL return sub_82F1A1F0(ctx, base);
}

// sub_828B0400 (crackdown2_recomp.215.cpp:15910, 101L, 117 callers)
REX_HOOK_RAW(sub_828B0400) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828B0400(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  if (base[0x8380167Bu] == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 176u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = sp + 112u;
  ctx.r4.u64 = 0x82163E48u;
  ctx.r5.u64 = LoadBE32(base + 0x83092100u + (idx << 2));
  sub_8264EDF8(ctx, base);
  const uint32_t str_obj = ctx.r3.u32;
  const uint32_t cstr = (LoadBE32(base + str_obj + 24u) < 16u) ? (str_obj + 4u) : LoadBE32(base + str_obj + 4u);
  ctx.r3.u64 = LoadBE32(base + 0x83801694u);
  ctx.r4.u64 = cstr;
  ctx.r5.u64 = a4;
  ctx.r6.s64 = 0;
  sub_828F2C10(ctx, base);
  ctx.r3.u64 = sp + 112u;
  sub_823D0E80(ctx, base);
  const uint32_t obj = LoadBE32(base + 0x83801694u);
  if (base[obj + idx + 439u] == 0u) {
    base[obj + idx + 439u] = 1u;
    if (base[obj + 436u] != 0u) {
      sub_828B04F8(ctx, base);
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F187A0 (crackdown2_recomp.148.cpp:28915, 9L, 111 callers)
REX_HOOK_RAW(sub_82F187A0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F187A0(ctx, base);
    return;
  }
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 10;
  REX_MUSTTAIL return sub_82F1F0E8(ctx, base);
}

// sub_8245A558 (crackdown2_recomp.193.cpp:5960, 77L, 110 callers)
REX_HOOK_RAW(sub_8245A558) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8245A558(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_8264D680(ctx, base);
  __imp__RtlEnterCriticalSection(ctx, base);
  ctx.r3.s64 = 4;
  ctx.r4.s64 = 12;
  sub_8264CF78(ctx, base);
  const uint32_t mem = ctx.r3.u32;
  sub_8264D4C8(ctx, base);
  const uint32_t sz = ctx.r3.u32;
  sub_8264D680(ctx, base);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 0;
  ctx.r6.u64 = sz;
  sub_8264D770(ctx, base);
  sub_8264D680(ctx, base);
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 12;
  sub_82954CA0(ctx, base);
  ctx.r3.u64 = mem;
  ctx.r1.u32 = old_r1;
}

// sub_82D9D9D0 (crackdown2_recomp.203.cpp:27576, 38L, 109 callers)
REX_HOOK_RAW(sub_82D9D9D0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D9D9D0(ctx, base);
    return;
  }
  constexpr uint32_t kGlobal = 0x8308A3A4u;
  StoreBE32(base + ctx.r3.u32, kGlobal);
  PpcAtomicAddBE32(base + kGlobal + 4u, 1u);
}

// sub_82438A70 (crackdown2_recomp.138.cpp:5269, 145L, 103 callers)
REX_HOOK_RAW(sub_82438A70) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82438A70(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t pos = ctx.r5.u32;
  const uint32_t max_len = ctx.r6.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (LoadBE32(base + src + 20u) < pos) {
    sub_82F15FD0(ctx, base);
  }
  const uint32_t rem = LoadBE32(base + src + 20u) - pos;
  const uint32_t count = (max_len < rem) ? max_len : rem;
  if (dst == src) {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = count + pos;
    ctx.r5.s64 = -1;
    sub_82438B68(ctx, base);
    ctx.r3.u64 = dst;
    ctx.r4.s64 = 0;
    ctx.r5.u64 = pos;
    sub_82438B68(ctx, base);
  } else {
    ctx.r3.u64 = dst;
    ctx.r4.u64 = count;
    ctx.r5.s64 = 0;
    sub_82438DF0(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      const uint32_t src_cap = LoadBE32(base + src + 24u);
      const uint32_t src_ptr = (src_cap < 16u) ? (src + 4u) : LoadBE32(base + src + 4u);
      const uint32_t dst_cap = LoadBE32(base + dst + 24u);
      const uint32_t dst_buf = dst + 4u;
      const uint32_t dst_ptr = (dst_cap < 16u) ? dst_buf : LoadBE32(base + dst_buf);
      ctx.r3.u64 = dst_ptr;
      ctx.r4.u64 = dst_cap;
      ctx.r5.u64 = src_ptr + pos;
      ctx.r6.u64 = count;
      sub_82F17BE0(ctx, base);
      StoreBE32(base + dst + 20u, count);
      const uint32_t final_cap = LoadBE32(base + dst + 24u);
      const uint32_t final_ptr = (final_cap < 16u) ? dst_buf : LoadBE32(base + dst_buf);
      base[final_ptr + count] = 0u;
    }
  }
  ctx.r3.u64 = dst;
  ctx.r1.u32 = old_r1;
}

// sub_82DB4820 (crackdown2_recomp.86.cpp:28526, 140L, 101 callers)
REX_HOOK_RAW(sub_82DB4820) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82DB4820(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t obj = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (obj != 0u) {
    const uint32_t iface = obj + 16u;
    const uint32_t ivtbl = LoadBE32(base + iface);
    ctx.r3.u64 = iface;
    ctx.ctr.u64 = LoadBE32(base + ivtbl + 8u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (ctx.r3.s32 == 23) {
      const uint32_t ivtbl2 = LoadBE32(base + iface);
      ctx.r3.u64 = sp + 80u;
      ctx.r4.u64 = iface;
      ctx.ctr.u64 = LoadBE32(base + ivtbl2 + 48u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      ctx.r4.u64 = ctx.r3.u32;
      ctx.r3.u64 = dst;
      sub_82DB44A8(ctx, base);
      if ((base[sp + 88u] & 2u) == 0u) {
        const uint32_t p0 = LoadBE32(base + sp + 80u);
        if (p0 != 0u) {
          ctx.r3.u64 = p0;
          sub_82D9FB58(ctx, base);
        }
      }
      const uint8_t flags = base[sp + 88u];
      StoreBE32(base + sp + 80u, 0u);
      if ((flags & 1u) == 0u) {
        const uint32_t p1 = LoadBE32(base + sp + 84u);
        if (p1 != 0u) {
          ctx.r3.u64 = p1;
          sub_82D9FB58(ctx, base);
        }
      }
      ctx.r1.u32 = old_r1;
      return;
    }
  }
  if (base[dst] != 6u || LoadBE32(base + dst + 4u) != obj) {
    ctx.r3.u64 = dst;
    sub_82255748(ctx, base);
    StoreBE32(base + dst + 4u, obj);
    base[dst] = 6u;
    if (obj != 0u) {
      const uint32_t rc = (LoadBE32(base + obj + 8u) + 1u) & 0x8FFFFFFFu;
      StoreBE32(base + obj + 8u, rc);
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_8282C3C0 (crackdown2_recomp.125.cpp:16221, 96L, 100 callers)
REX_HOOK_RAW(sub_8282C3C0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8282C3C0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (base[self + 136u] == 199u) {
    ctx.r4.u64 = arg5;
    sub_8282DAB8(ctx, base);
    if (ctx.r3.u32 == arg5) {
      ctx.r3.u64 = self + 32u;
      ctx.r4.s64 = 1;
      sub_828187C8(ctx, base);
      base[out_ptr] = (ctx.r3.u32 != 0u) ? 1u : 0u;
      ctx.r3.s64 = 1;
    } else {
      if (base[self + 139u] == 1u) {
        const uint32_t cur = LoadBE32(base + self + 36u);
        StoreBE32(base + self + 36u, cur - static_cast<uint32_t>(base[self + 134u]));
      }
      ctx.r3.s64 = 0;
    }
  } else {
    ctx.r4.u64 = base[out_ptr];
    ctx.r5.u64 = arg5;
    sub_8282D170(ctx, base);
    ctx.r3.s64 = 1;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82656550 (crackdown2_recomp.97.cpp:10083, 99L, 100 callers)
REX_HOOK_RAW(sub_82656550) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82656550(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (obj == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  uint32_t g = LoadBE32(base + 0x83800944u);
  if (g == 0u) {
    sub_822C4D18(ctx, base);
    g = LoadBE32(base + 0x83800944u);
  }
  uint32_t key = LoadBE32(base + obj + 96u);
  if (key == 0u) key = 0x831F6700u;
  ctx.r3.u64 = g;
  ctx.r4.u64 = key;
  ctx.r6.u64 = g;
  sub_823CC8C0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0u) {
    if (ctx.r6.u32 == 0u) {
      sub_822C4D18(ctx, base);
    }
    if (base[obj + 122u] != 0u) {
      base[obj + 122u] = 0u;
    }
  }
  ctx.r3.u64 = LoadBE32(base + 0x83800C58u);
  ctx.r4.u64 = obj;
  sub_826564D8(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_822C4D18 (crackdown2_recomp.48.cpp:1673, 76L, 97 callers)
REX_HOOK_RAW(sub_822C4D18) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_822C4D18(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.s64 = 11328;
  sub_8264DDA0(ctx, base);
  uint32_t obj = 0u;
  if (ctx.r3.u32 != 0u) {
    sub_821D4C40(ctx, base);
    obj = ctx.r3.u32;
  }
  StoreBE32(base + 0x83800944u, obj);
  ctx.r3.u64 = obj + 10360u;
  sub_823DA448(ctx, base);
  const uint32_t vtbl = LoadBE32(base + obj);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = obj;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 64u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = LoadBE32(base + 0x83800944u);
  ctx.r1.u32 = old_r1;
}

// sub_82D4F8A8 (crackdown2_recomp.237.cpp:27487, 103L, 97 callers)
REX_HOOK_RAW(sub_82D4F8A8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D4F8A8(ctx, base);
    return;
  }
  const uint32_t heap = ctx.r3.u32;
  const uint32_t size = ctx.r4.u32;
  const uint32_t tag = ctx.r5.u32;
  const uint32_t align = ctx.r6.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  constexpr uint32_t kCS = 0x832E2018u + 84u;
  ctx.r3.u64 = kCS;
  __imp__RtlEnterCriticalSection(ctx, base);
  const uint32_t total = size + align + 8u;
  ctx.r3.u64 = heap;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = total;
  sub_82D4F5C0(ctx, base);
  uint32_t result = 0u;
  const uint32_t raw = ctx.r3.u32;
  if (raw != 0u) {
    uint32_t aligned = raw + 8u;
    if (align != 0u) {
      aligned = (aligned / align + 1u) * align;
    }
    StoreBE32(base + aligned - 8u, tag);
    StoreBE32(base + aligned - 4u, aligned - raw);
    result = aligned;
    const uint32_t bucket_off = ((tag & 0x1FFFu) + 5u) << 2;
    StoreBE32(base + heap + bucket_off, LoadBE32(base + heap + bucket_off) + total);
    StoreBE32(base + heap + 16u, LoadBE32(base + heap + 16u) + total);
  }
  ctx.r3.u64 = kCS;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.u64 = result;
  ctx.r1.u32 = old_r1;
}

// sub_82F02110 (crackdown2_recomp.253.cpp:27806, 100L, 96 callers)
REX_HOOK_RAW(sub_82F02110) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F02110(ctx, base);
    return;
  }
  const uint32_t node = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t owner = LoadBE32(base + node);
  constexpr uint32_t kG = 0x833E3E74u;
  if (owner != LoadBE32(base + kG)) {
    if (LoadBE16(base + node + 6u) == 0u) {
      ctx.r4.u64 = kG;
      sub_82F01680(ctx, base);
    } else {
      if (LoadBE32(base + owner + 92u) != 0u) {
        ctx.r3.u64 = LoadBE32(base + owner);
        sub_82F017E0(ctx, base);
      }
      ctx.r3.u64 = node;
      sub_82F014E8(ctx, base);
      if (LoadBE32(base + owner + 88u) == 0u && LoadBE32(base + owner) == 0u) {
        ctx.r3.u64 = 0x833E3E80u;
        ctx.r4.u64 = owner + 20u;
        sub_82F01E78(ctx, base);
        ctx.r3.u64 = node;
        ctx.r4.u64 = kG;
        sub_82F01680(ctx, base);
        ctx.r3.u64 = owner;
        sub_82771620(ctx, base);
      }
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_822C12E0 (crackdown2_recomp.226.cpp:1616, 51L, 95 callers)
REX_HOOK_RAW(sub_822C12E0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_822C12E0(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) + 1u);
  ctx.r4.u64 = LoadBE32(base + 0x820E50A0u + (idx << 3));
  ctx.r5.s64 = 0;
  sub_82380118(ctx, base);
  StoreBE32(base + 0x838015E0u, LoadBE32(base + 0x838015E0u) - 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82896020 (crackdown2_recomp.174.cpp:15642, 45L, 94 callers)
REX_HOOK_RAW(sub_82896020) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82896020(ctx, base);
    return;
  }
  const bool active = base[0x838016F1u] != 0u ||
                      base[0x838016F2u] != 0u ||
                      base[0x838016F0u] != 0u ||
                      base[0x8380165Bu] != 0u;
  ctx.r3.u64 = active ? 1u : 0u;
}

// sub_828F2898 (crackdown2_recomp.160.cpp:16336, 117L, 94 callers)
REX_HOOK_RAW(sub_828F2898) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828F2898(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t a7 = ctx.r7.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.s64 = 276;
  sub_8264DDA0(ctx, base);
  uint32_t inner = 0u;
  if (ctx.r3.u32 != 0u) {
    ctx.r4.u64 = a4;
    sub_828D21C8(ctx, base);
    inner = ctx.r3.u32;
  }
  ctx.r3.s64 = 40;
  sub_8264DDA0(ctx, base);
  const uint32_t wrapper = ctx.r3.u32;
  if (wrapper != 0u) {
    StoreBE32(base + wrapper, 0x8216A79Cu);
  }
  StoreBE32(base + wrapper + 4u, inner);
  StoreBE32(base + wrapper + 8u, 0u);
  StoreBE32(base + wrapper + 12u, a5);
  base[wrapper + 16u] = 1u;
  StoreBE32(base + wrapper + 20u, 100u);
  StoreBE32(base + wrapper + 24u, a6);
  StoreBE32(base + wrapper + 28u, a7);
  StoreBE32(base + wrapper + 32u, 0u);
  StoreBE32(base + wrapper + 36u, 0u);
  StoreBE32(base + sp + 80u, wrapper);
  ctx.r3.u64 = self + 60u;
  ctx.r4.u64 = sp + 80u;
  sub_82904988(ctx, base);
  const int32_t count = static_cast<int32_t>(LoadBE32(base + self + 68u) - LoadBE32(base + self + 64u)) >> 2;
  ctx.r3.s64 = count - 1;
  ctx.r1.u32 = old_r1;
}

// sub_82DF6B38 (crackdown2_recomp.72.cpp:29315, 84L, 93 callers)
REX_HOOK_RAW(sub_82DF6B38) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82DF6B38(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t cnt = LoadBE32(base + self + 4u);
  if (cnt != 0u) {
    uint32_t it = LoadBE32(base + self + 12u) + (cnt << 2);
    do {
      StoreBE32(base + self + 4u, LoadBE32(base + self + 4u) - 1u);
      it -= 4u;
      ctx.r3.u64 = LoadBE32(base + it);
      sub_82D988C0(ctx, base);
    } while (LoadBE32(base + self + 4u) != 0u);
    StoreBE32(base + self + 4u, 0xFFFFFFFFu);
    ctx.r3.u64 = LoadBE32(base + self + 12u);
    sub_82D988C0(ctx, base);
  }
  StoreBE32(base + self + 0u, 0u);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);
  ctx.r1.u32 = old_r1;
}

// sub_82459BE0 (crackdown2_recomp.78.cpp:5194, 153L, 93 callers)
REX_HOOK_RAW(sub_82459BE0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82459BE0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t new_val = ctx.r4.u32;
  const uint32_t notify = ctx.r5.u32;
  const uint8_t old_val = base[self + 896u];
  if (old_val == static_cast<uint8_t>(new_val)) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  uint8_t changed = 0u;
  if ((notify & 0xFFu) != 0u) {
    ctx.r3.s64 = 2;
    sub_827677B0(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      base[sp + 82u] = old_val;
      base[sp + 81u] = static_cast<uint8_t>(new_val);
      base[sp + 80u] = static_cast<uint8_t>(LoadBE32(base + self + 848u));
      uint32_t vtbl = LoadBE32(base + self);
      ctx.r3.u64 = self;
      ctx.r4.u64 = sp + 80u;
      ctx.r5.u64 = sp + 82u;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 144u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      vtbl = LoadBE32(base + self);
      ctx.r3.u64 = self;
      ctx.r4.u64 = sp + 80u;
      ctx.r5.u64 = sp + 81u;
      ctx.ctr.u64 = LoadBE32(base + vtbl + 144u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
      if (base[sp + 82u] != base[sp + 81u]) changed = 1u;
    }
  }
  uint32_t vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = base[self + 896u];
  ctx.ctr.u64 = LoadBE32(base + vtbl + 116u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = new_val;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 120u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  vtbl = LoadBE32(base + self);
  ctx.r3.u64 = self;
  ctx.r4.u64 = new_val;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 124u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  if (changed != 0u) {
    ctx.r3.s64 = 2;
    ctx.r4.s64 = 0;
    sub_82767CA0(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82A67F10 (crackdown2_recomp.156.cpp:19716, 64L, 92 callers)
REX_HOOK_RAW(sub_82A67F10) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A67F10(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (idx >= LoadBE32(base + self + 68u)) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82055110u;
    ctx.r6.u64 = 0x82055158u;
    ctx.r7.s64 = 309;
    sub_82A625A0(ctx, base);
  }
  ctx.r3.u64 = LoadBE32(base + LoadBE32(base + self + 8u) + (idx << 2));
  ctx.r1.u32 = old_r1;
}

// sub_82399980 (crackdown2_recomp.223.cpp:3462, 72L, 92 callers)
REX_HOOK_RAW(sub_82399980) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82399980(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 60u) == 3u) {
    ctx.r3.u64 = (base[self + 3532u] >> 6) & 1u;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t vtbl = LoadBE32(base + self);
  const uint32_t tbl = LoadBE32(base + 0x83800AC8u);
  ctx.ctr.u64 = LoadBE32(base + vtbl + 1332u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t idx = ctx.r3.u32;
  const uint32_t entry = tbl + ((idx + (idx << 1)) << 2);
  ctx.r3.u64 = ((~static_cast<uint32_t>(base[entry + 10u])) >> 6) & 1u;
  ctx.r1.u32 = old_r1;
}

// sub_82A58BB0 (crackdown2_recomp.93.cpp:19592, 50L, 90 callers)
REX_HOOK_RAW(sub_82A58BB0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A58BB0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 12u) == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t arg = ctx.r4.u32;
  StoreBE32(base + self + 16u, 0u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = 0x8210F610u;
  ctx.r5.u64 = arg;
  sub_82A58120(ctx, base);
  StoreBE32(base + self + 16u, 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82B2B178 (crackdown2_recomp.158.cpp:22327, 70L, 90 callers)
REX_HOOK_RAW(sub_82B2B178) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82B2B178(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  if (base[self + 40u] == 0u) return;
  const uint32_t last = LoadBE32(base + self + 20u);
  if (ptr != last) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t cur = LoadBE32(base + self + 8u);
  ctx.r3.u64 = ptr;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = cur - last;
  sub_82F21F60(ctx, base);
  StoreBE32(base + self + 24u, LoadBE32(base + self + 24u) + 1u);
  const uint32_t used = LoadBE32(base + self + 32u);
  const uint32_t cur2 = LoadBE32(base + self + 8u);
  const uint32_t last2 = LoadBE32(base + self + 20u);
  StoreBE32(base + self + 8u, last2);
  StoreBE32(base + self + 32u, (used - last2) + cur2);
  ctx.r1.u32 = old_r1;
}

// sub_82B930E8 (crackdown2_recomp.55.cpp:23518, 129L, 90 callers)
REX_HOOK_RAW(sub_82B930E8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82B930E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t owner = ctx.r4.u32;
  const uint32_t kind = ctx.r5.u32;
  const uint32_t flags = ctx.r6.u32;
  const uint32_t param = ctx.r7.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 52;
  sub_82F21F60(ctx, base);
  uint32_t cap = 0u;
  switch (kind) {
    case 1u: cap = 512u; break;
    case 2u: cap = 256u; break;
    case 3u: cap = 1024u; break;
    case 4u: cap = 2048u; break;
    case 5u: cap = 4096u; break;
    default: cap = 0u; break;
  }
  StoreBE32(base + self + 0u, cap | flags);
  StoreBE32(base + self + 4u, param);
  StoreBE32(base + self + 16u, 0x82B92ED8u);
  StoreBE32(base + self + 36u, owner);
  StoreBE32(base + self + 40u, 1u);
  StoreBE32(base + self + 44u, 0u);
  ctx.r3.u64 = owner;
  ctx.r4.u64 = self;
  sub_82B936E8(ctx, base);
  ctx.r1.u32 = old_r1;
}

// ============================================================================
// Part 3: Top-caller functions w14_p3.txt (47 functions, 89..75 callers)
// ============================================================================

// sub_82A5BF10 (crackdown2_recomp.49.cpp:20561, 50L, 89 callers)
REX_HOOK_RAW(sub_82A5BF10) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A5BF10(ctx, base);
    return;
  }
  const uint32_t page = ctx.r3.u32 & 0xFFFFF000u;
  const uint32_t ptr = ctx.r4.u32;
  const uint32_t size = ctx.r5.u32;
  const uint32_t tbl = LoadBE32(base + page);
  if (size > 132u) {
    const uint32_t hdr = ptr - 12u;
    const uint32_t node = hdr & 0xFFFFFFFEu;
    const uint32_t next1 = LoadBE32(base + node + 4u) & 0xFFFFFFFEu;
    StoreBE32(base + next1, LoadBE32(base + node));
    const uint32_t next2 = LoadBE32(base + node + 4u);
    const uint32_t prev2 = LoadBE32(base + node) & 0xFFFFFFFEu;
    StoreBE32(base + prev2, next2);
    ctx.r3.u64 = hdr;
    ctx.r4.u64 = 0x618D0000u;
    REX_MUSTTAIL return sub_8264DEF8(ctx, base);
  }
  const uint32_t off = ((size >> 2) - 1u) << 2;
  const uint32_t head = LoadBE32(base + tbl + off);
  StoreBE32(base + ptr, head);
  StoreBE32(base + tbl + off, ptr);
}

// sub_8221AD80 (crackdown2_recomp.6.cpp:313, 126L, 89 callers)
REX_HOOK_RAW(sub_8221AD80) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8221AD80(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t cnt = base[self + 1494u];
  if (cnt != 0u) {
    uint32_t i = 0u;
    uint32_t slot = self + 164u;
    for (;;) {
      if (LoadBE32(base + slot + 76u) == static_cast<uint32_t>(base[arg + 24u])) {
        const uint32_t obj = LoadBE32(base + slot);
        const uint32_t vtbl = LoadBE32(base + obj);
        ctx.r3.u64 = obj;
        ctx.r4.u64 = arg;
        ctx.ctr.u64 = LoadBE32(base + vtbl + 48u);
        REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
        if (base[arg + 26u] == 0u) {
          const uint32_t obj2 = LoadBE32(base + self + ((i + 41u) << 2));
          const uint32_t vtbl2 = LoadBE32(base + obj2);
          ctx.r3.u64 = obj2;
          ctx.r4.u64 = self + 1501u;
          ctx.ctr.u64 = LoadBE32(base + vtbl2 + 28u);
          REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
          break;
        }
      }
      ++i;
      slot += 4u;
      if (i >= static_cast<uint32_t>(base[self + 1494u])) break;
    }
  }
  if (base[arg + 26u] == 1u && base[arg + 24u] == 1u) {
    ctx.r3.u64 = self;
    sub_8257DA80(ctx, base);
    StoreBE16(base + self + 1498u, 1u);
    StoreBE32(base + self + 324u, 0xFFFFFFFFu);
    base[arg + 26u] = 0u;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82F02ED0 (crackdown2_recomp.94.cpp:31455, 27L, 88 callers)
REX_HOOK_RAW(sub_82F02ED0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F02ED0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const bool ok = (LoadBE32(base + self) != 0u) && (LoadBE32(base + self + 4u) == 0x20000000u);
  ctx.r3.u64 = ok ? 1u : 0u;
}

// sub_82B3E6D0 (crackdown2_recomp.34.cpp:20761, 61L, 88 callers)
REX_HOOK_RAW(sub_82B3E6D0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82B3E6D0(ctx, base);
    return;
  }
  const uint32_t a = ctx.r3.u32;
  const uint32_t b = ctx.r4.u32;
  const uint32_t pool = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = pool;
  ctx.r4.s64 = 20;
  ctx.r5.s64 = 24;
  sub_82A774D8(ctx, base);
  const uint32_t node = ctx.r3.u32;
  StoreBE32(base + node + 4u, a);
  StoreBE32(base + node + 0u, b);
  StoreBE32(base + node + 8u, LoadBE32(base + a + 12u));
  StoreBE32(base + a + 12u, node);
  StoreBE32(base + node + 12u, LoadBE32(base + b + 8u));
  StoreBE32(base + b + 8u, node);
  StoreBE32(base + node + 16u, 1u);
  ctx.r1.u32 = old_r1;
}

// sub_82456188 (crackdown2_recomp.118.cpp:6245, 60L, 87 callers)
REX_HOOK_RAW(sub_82456188) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82456188(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t cstr = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + self + 20u, 0u);
  StoreBE32(base + self + 24u, 15u);
  base[self + 4u] = 0u;
  uint32_t p = cstr;
  while (base[p] != 0u) ++p;
  ctx.r3.u64 = self;
  ctx.r4.u64 = cstr;
  ctx.r5.u64 = p - cstr;
  sub_82456070(ctx, base);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_823251A0 (crackdown2_recomp.226.cpp:2595, 74L, 87 callers)
REX_HOOK_RAW(sub_823251A0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_823251A0(ctx, base);
    return;
  }
  uint32_t hay = ctx.r3.u32;
  const uint32_t needle = ctx.r4.u32;
  if (base[needle] == 0u) {
    ctx.r3.u64 = hay;
    return;
  }
  while (base[hay] != 0u) {
    uint32_t h = hay;
    uint32_t n = needle;
    while (base[n] != 0u && base[h] != 0u && base[h] == base[n]) {
      ++h;
      ++n;
    }
    if (base[n] == 0u) {
      ctx.r3.u64 = hay;
      return;
    }
    ++hay;
  }
  ctx.r3.s64 = 0;
}

// sub_82AAB0E8 (crackdown2_recomp.99.cpp:16582, 88L, 87 callers)
REX_HOOK_RAW(sub_82AAB0E8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82AAB0E8(ctx, base);
    return;
  }
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t item = ctx.r4.u32;
  const uint32_t flags = LoadBE32(base + item + 8u);
  if ((flags & 0x04000000u) != 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + item + 8u, flags | 0x04000000u);
  const uint32_t list = LoadBE32(base + mgr + 652u);
  uint32_t blk = 0u;
  bool need_alloc = true;
  if ((LoadBE32(base + list + 4u) & 1u) == 0u) {
    const uint32_t cand = (LoadBE32(base + list) & 0xFFFFFFFEu) - 4u;
    if (cand != 0u && (LoadBE32(base + cand + 8u) + 1u) <= LoadBE32(base + cand + 12u)) {
      blk = cand;
      need_alloc = false;
    }
  }
  if (need_alloc) {
    ctx.r3.u64 = list;
    ctx.r4.s64 = 1;
    sub_82AFC528(ctx, base);
    blk = ctx.r3.u32;
  }
  const uint32_t cnt = LoadBE32(base + blk + 8u);
  StoreBE32(base + blk + 8u, cnt + 1u);
  StoreBE32(base + blk + ((cnt + 4u) << 2), item);
  ctx.r1.u32 = old_r1;
}

// sub_8282B3B0 (crackdown2_recomp.171.cpp:14047, 117L, 87 callers)
REX_HOOK_RAW(sub_8282B3B0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8282B3B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t tag = ctx.r6.u32;
  const uint32_t slot_off = (idx + (idx << 2)) << 2;
  if ((base[self + 135u] & 2u) == 0u) {
    const uint32_t data_base = LoadBE32(base + self + 20u);
    const uint32_t wpos = LoadBE16(base + self + 128u);
    StoreBE32(base + data_base + wpos, val);
    const uint32_t rpos = LoadBE16(base + self + 130u);
    const uint32_t slots1 = LoadBE32(base + self + 48u);
    StoreBE16(base + slots1 + slot_off + 16u, static_cast<uint16_t>(rpos));
    const uint32_t slots2 = LoadBE32(base + self + 48u);
    base[slots2 + slot_off + 18u] = static_cast<uint8_t>(tag);
    const int32_t next_idx = static_cast<int32_t>(idx + 1u);
    if (next_idx > static_cast<int32_t>(LoadBE16(base + self + 132u))) {
      StoreBE16(base + self + 132u, static_cast<uint16_t>(next_idx));
    }
    StoreBE16(base + self + 128u, static_cast<uint16_t>(LoadBE16(base + self + 128u) + 4u));
    StoreBE16(base + self + 130u, static_cast<uint16_t>(LoadBE16(base + self + 130u) + 4u));
  }
  const uint32_t slots3 = LoadBE32(base + self + 48u);
  const uint32_t data_base2 = LoadBE32(base + self + 20u);
  const uint32_t off = LoadBE16(base + slots3 + slot_off + 16u);
  StoreBE32(base + data_base2 + off, val);
  const uint32_t byte_off = LoadBE32(base + self + 16u) & 0xFFu;
  const uint32_t entry = LoadBE32(base + self + 48u) + slot_off;
  const uint8_t b = base[entry + byte_off];
  if ((b & 0x18u) != 0u) {
    base[entry + byte_off] = static_cast<uint8_t>(b & ~0x08u);
    return;
  }
  REX_MUSTTAIL return sub_8282D4A8(ctx, base);
}

// sub_82955B00 (crackdown2_recomp.155.cpp:16749, 5L, 86 callers)
REX_HOOK_RAW(sub_82955B00) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82955B00(ctx, base);
    return;
  }
  REX_MUSTTAIL return sub_82958A10(ctx, base);
}

// sub_82DC05A8 (crackdown2_recomp.218.cpp:26827, 13L, 86 callers)
REX_HOOK_RAW(sub_82DC05A8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82DC05A8(ctx, base);
    return;
  }
  const uint32_t child = LoadBE32(base + ctx.r3.u32 + 116u);
  const uint32_t vtbl = LoadBE32(base + child);
  ctx.r3.u64 = child;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 64u);
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// sub_82657AD0 (crackdown2_recomp.203.cpp:9933, 52L, 86 callers)
REX_HOOK_RAW(sub_82657AD0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82657AD0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  StoreBE32(base + self, 0x8212D2D4u);
  const uint32_t child = LoadBE32(base + self + 28u);
  if (child == 0u) return;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t vtbl = LoadBE32(base + child);
  ctx.r3.u64 = child;
  ctx.ctr.u64 = LoadBE32(base + vtbl);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  StoreBE32(base + self + 28u, 0u);
  ctx.r1.u32 = old_r1;
}

// sub_823CD978 (crackdown2_recomp.7.cpp:4353, 59L, 86 callers)
REX_HOOK_RAW(sub_823CD978) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_823CD978(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + self + 4u, 0x82000954u);
  StoreBE32(base + self + 0u, 0x820F9A78u);
  StoreBE32(base + self + 28u, 0u);
  StoreBE32(base + self + 32u, 15u);
  base[self + 12u] = 0u;
  ctx.r3.u64 = self + 8u;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_823CD830(ctx, base);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_8282BBE8 (crackdown2_recomp.184.cpp:16254, 117L, 86 callers)
REX_HOOK_RAW(sub_8282BBE8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8282BBE8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t val = ctx.r4.u32;
  const uint32_t idx = ctx.r5.u32;
  const uint32_t tag = ctx.r6.u32;
  const uint32_t slot_off = (idx + (idx << 2)) << 2;
  if ((base[self + 135u] & 2u) == 0u) {
    const uint32_t data_base = LoadBE32(base + self + 20u);
    const uint32_t wpos = LoadBE16(base + self + 128u);
    base[data_base + wpos] = static_cast<uint8_t>(val);
    const uint32_t rpos = LoadBE16(base + self + 130u);
    const uint32_t slots1 = LoadBE32(base + self + 48u);
    StoreBE16(base + slots1 + slot_off + 16u, static_cast<uint16_t>(rpos));
    const uint32_t slots2 = LoadBE32(base + self + 48u);
    base[slots2 + slot_off + 18u] = static_cast<uint8_t>(tag);
    const int32_t next_idx = static_cast<int32_t>(idx + 1u);
    if (next_idx > static_cast<int32_t>(LoadBE16(base + self + 132u))) {
      StoreBE16(base + self + 132u, static_cast<uint16_t>(next_idx));
    }
    StoreBE16(base + self + 128u, static_cast<uint16_t>(LoadBE16(base + self + 128u) + 4u));
    StoreBE16(base + self + 130u, static_cast<uint16_t>(LoadBE16(base + self + 130u) + 4u));
  }
  const uint32_t slots3 = LoadBE32(base + self + 48u);
  const uint32_t data_base2 = LoadBE32(base + self + 20u);
  const uint32_t off = LoadBE16(base + slots3 + slot_off + 16u);
  base[data_base2 + off] = static_cast<uint8_t>(val);
  const uint32_t byte_off = LoadBE32(base + self + 16u) & 0xFFu;
  const uint32_t entry = LoadBE32(base + self + 48u) + slot_off;
  const uint8_t b = base[entry + byte_off];
  if ((b & 0x18u) != 0u) {
    base[entry + byte_off] = static_cast<uint8_t>(b & ~0x08u);
    return;
  }
  REX_MUSTTAIL return sub_8282D888(ctx, base);
}

// sub_828F0B30 (crackdown2_recomp.38.cpp:16754, 150L, 86 callers)
REX_HOOK_RAW(sub_828F0B30) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828F0B30(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + self + 12u, ctx.r4.u32);
  StoreBE32(base + self + 16u, ctx.r5.u32);
  StoreBE32(base + self + 8u, ctx.r6.u32);
  StoreBE32(base + self + 20u, ctx.r7.u32);
  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 0u, 0x82169808u);
  base[self + 24u] = 0u;
  base[self + 25u] = 1u;
  base[self + 26u] = 0u;
  base[self + 27u] = 0u;
  StoreBE32(base + self + 28u, 0u);
  StoreBE32(base + self + 32u, 0u);
  StoreBE32(base + self + 36u, 0u);
  StoreBE32(base + self + 48u, 0u);
  StoreBE32(base + self + 52u, 0u);
  StoreBE32(base + self + 56u, 0u);
  StoreBE32(base + self + 64u, 0u);
  StoreBE32(base + self + 68u, 0u);
  StoreBE32(base + self + 72u, 0u);
  StoreBE32(base + self + 76u, 0u);
  StoreBE32(base + self + 80u, self + 76u);
  ctx.r3.u64 = self + 84u;
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 176;
  sub_82F21F60(ctx, base);
  StoreBE32(base + self + 260u, 0u);
  StoreBE32(base + self + 264u, 0u);
  StoreBE32(base + self + 268u, 100u);
  const float f0 = LoadBEF32(base + 0x820F7680u);
  StoreBEF32(base + self + 272u, f0);
  StoreBE32(base + self + 276u, 0x8200276Cu);
  StoreBEF32(base + self + 280u, f0);
  StoreBEF32(base + self + 284u, f0);
  base[self + 296u] = 0u;
  const float f13 = LoadBEF32(base + 0x8208E84Cu);
  base[self + 297u] = 1u;
  StoreBEF32(base + self + 292u, f0);
  base[self + 298u] = 0u;
  StoreBEF32(base + self + 288u, f13);
  base[self + 299u] = 0u;
  base[self + 300u] = 0u;
  const float f0b = LoadBEF32(base + 0x820F1D60u);
  StoreBE32(base + self + 308u, 0u);
  StoreBE32(base + self + 312u, 0u);
  StoreBE32(base + self + 316u, 0u);
  StoreBEF32(base + self + 320u, f0b);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82DAD308 (crackdown2_recomp.253.cpp:24562, 55L, 85 callers)
REX_HOOK_RAW(sub_82DAD308) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82DAD308(ctx, base);
    return;
  }
  const uint32_t item = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = 0x832EBA80u;
  ctx.r4.u64 = item;
  sub_821D8E90(ctx, base);
  constexpr uint32_t kList = 0x832ECE84u;
  const uint32_t tail = LoadBE32(base + kList + 4u);
  StoreBE32(base + kList + 4u, item);
  if (tail != 0u) {
    StoreBE32(base + tail + 20u, item);
  } else {
    StoreBE32(base + kList, item);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82767258 (crackdown2_recomp.164.cpp:13508, 58L, 85 callers)
REX_HOOK_RAW(sub_82767258) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82767258(ctx, base);
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  uint32_t ticks = 0u;
  if (base[0x83800FB9u] != 0u) {
    ticks = LoadBE32(base + 0x8377ADD0u);
  } else {
    sub_82954E48(ctx, base);
    ticks = ctx.r3.u32;
  }
  ctx.fpscr.DisableFlushMode();
  const float f_ticks = static_cast<float>(static_cast<double>(ticks));
  const float scale = LoadBEF32(base + 0x820EAE50u);
  ctx.f1.f64 = static_cast<double>(static_cast<float>(static_cast<double>(f_ticks) * static_cast<double>(scale)));
  ctx.r1.u32 = old_r1;
}

// sub_82546808 (crackdown2_recomp.162.cpp:7646, 70L, 85 callers)
REX_HOOK_RAW(sub_82546808) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82546808(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t obj = LoadBE32(base + self + 5408u);
  if (obj == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t iface = obj + 48u;
  const uint32_t ivtbl = LoadBE32(base + iface);
  ctx.r3.u64 = iface;
  ctx.r4.u64 = LoadBE32(base + 0x8380343Cu);
  ctx.ctr.u64 = LoadBE32(base + ivtbl + 4u);
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  ctx.r3.u64 = ((ctx.r3.u32 & 0xFFu) != 0u) ? LoadBE32(base + self + 5408u) : 0u;
  ctx.r1.u32 = old_r1;
}

// sub_828F3400 (crackdown2_recomp.210.cpp:16506, 91L, 85 callers)
REX_HOOK_RAW(sub_828F3400) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828F3400(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.s64 = 652;
  sub_8264DDA0(ctx, base);
  const uint32_t item = ctx.r3.u32;
  StoreBE32(base + sp + 80u, item);
  ctx.r4.s64 = 0;
  ctx.r5.s64 = 652;
  sub_82F21F60(ctx, base);
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + self + 28u) - LoadBE32(base + self + 24u)) >> 2;
  ctx.r3.u64 = self + 20u;
  ctx.r4.u64 = sp + 80u;
  sub_82904988(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 0;
  ctx.r5.u64 = a4;
  ctx.r6.s64 = idx;
  sub_821E9E70(ctx, base);
  ctx.r3.u64 = self;
  ctx.r4.s64 = 1;
  ctx.r5.u64 = a5;
  ctx.r6.s64 = idx;
  sub_821E9E70(ctx, base);
  base[LoadBE32(base + sp + 80u)] = 1u;
  if (static_cast<int32_t>(LoadBE32(base + self + 16u)) < 0) {
    StoreBE32(base + self + 16u, static_cast<uint32_t>(idx));
  }
  ctx.r1.u32 = old_r1;
}

// sub_82219228 (crackdown2_recomp.16.cpp:286, 58L, 84 callers)
REX_HOOK_RAW(sub_82219228) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82219228(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32 + 4u + (ctx.r5.u32 << 4);
  const uint32_t w0 = _byteswap_ulong(LoadBE32(base + src + 0u));
  const uint32_t w1 = _byteswap_ulong(LoadBE32(base + src + 4u));
  const uint32_t w2 = _byteswap_ulong(LoadBE32(base + src + 8u));
  const uint32_t w3 = _byteswap_ulong(LoadBE32(base + src + 12u));
  StoreBE32(base + dst + 0u, w0);
  StoreBE32(base + dst + 4u, w1);
  StoreBE32(base + dst + 8u, w2);
  StoreBE32(base + dst + 12u, w3);
}

// sub_82D9FD50 (crackdown2_recomp.246.cpp:28377, 92L, 84 callers)
REX_HOOK_RAW(sub_82D9FD50) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D9FD50(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  uint32_t blk = LoadBE32(base + self + 28u);
  if (blk != 0u) {
    StoreBE32(base + self + 28u, LoadBE32(base + blk + 512u));
  } else {
    ctx.r3.u64 = self;
    ctx.r4.s64 = 520;
    ctx.r5.s64 = 0;
    sub_82D98958(ctx, base);
    blk = ctx.r3.u32;
  }
  StoreBE32(base + sp + 80u, blk);
  if (blk != 0u) {
    ctx.r3.u64 = self + 16u;
    ctx.r4.u64 = sp + 80u;
    sub_82DBBB68(ctx, base);
    const uint32_t prev_end = LoadBE32(base + self + 8u);
    StoreBE32(base + self + 4u, blk);
    StoreBE32(base + self + 0u, blk);
    StoreBE32(base + self + 8u, blk + 512u);
    StoreBE32(base + self + 12u, prev_end - 16u);
  } else {
    StoreBE32(base + self, LoadBE32(base + self) - 16u);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82833E30 (crackdown2_recomp.15.cpp:15939, 92L, 84 callers)
REX_HOOK_RAW(sub_82833E30) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82833E30(ctx, base);
    return;
  }
  const uint32_t a3 = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  uint32_t val = 0u;
  const uint32_t g = LoadBE32(base + 0x838009CCu);
  if (g != 0u) {
    const uint32_t obj = LoadBE32(base + g + 68u);
    if (obj != 0u) {
      const uint32_t s = obj + 56u;
      ctx.r3.u64 = (LoadBE32(base + s + 24u) < 16u) ? (s + 4u) : LoadBE32(base + s + 4u);
      sub_82CD7AF0(ctx, base);
      val = ctx.r3.u32;
    }
  }
  StoreBE32(base + sp + 84u, val);
  StoreBE32(base + sp + 80u, a3);
  ctx.r3.u64 = 0x44C0E991u;
  ctx.r4.u64 = sp + 80u;
  ctx.r5.s64 = 2;
  ctx.r6.u64 = a4;
  ctx.r7.s64 = 0;
  sub_82834BF0(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_82246B20 (crackdown2_recomp.223.cpp:642, 86L, 83 callers)
REX_HOOK_RAW(sub_82246B20) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82246B20(ctx, base);
    return;
  }
  const uint32_t handle = ctx.r3.u32;
  const uint32_t arg4 = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t table = LoadBE32(base + 0x832F4E9Cu);
  const uint32_t outer_off = std::rotl(handle, 15) & 0x7FF8u;
  const uint32_t inner_off = std::rotl(handle, 22) & 0x3FCu;
  const uint32_t bucket = LoadBE32(base + (table + outer_off) + 4u);
  const uint32_t slot = LoadBE32(base + (bucket + inner_off));
  const uint32_t mgr = LoadBE32(base + slot + 20u);
  if (base[mgr + 100u] != 0u) {
    const uint32_t cs = mgr + 72u;
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = LoadBE32(base + mgr + 104u);
    ctx.r4.u64 = slot;
    ctx.r5.u64 = handle;
    ctx.r6.u64 = arg4;
    sub_82DB19E8(ctx, base);
    const uint32_t res = ctx.r3.u32;
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.r3.u64 = res;
  } else {
    ctx.r3.u64 = LoadBE32(base + mgr + 104u);
    ctx.r4.u64 = slot;
    ctx.r5.u64 = handle;
    ctx.r6.u64 = arg4;
    sub_82DB19E8(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_8282BFA8 (crackdown2_recomp.187.cpp:14735, 88L, 83 callers)
REX_HOOK_RAW(sub_8282BFA8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8282BFA8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t out_ptr = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (base[self + 136u] == 199u) {
    ctx.r4.u64 = arg5;
    sub_8282DAB8(ctx, base);
    if (ctx.r3.u32 == arg5) {
      ctx.r3.u64 = self + 32u;
      ctx.r4.s64 = 32;
      sub_828187C8(ctx, base);
      StoreBE32(base + out_ptr, ctx.r3.u32);
      ctx.r3.s64 = 1;
    } else {
      if (base[self + 139u] == 1u) {
        const uint32_t cur = LoadBE32(base + self + 36u);
        StoreBE32(base + self + 36u, cur - static_cast<uint32_t>(base[self + 134u]));
      }
      ctx.r3.s64 = 0;
    }
  } else {
    ctx.r4.u64 = LoadBE32(base + out_ptr);
    ctx.r5.u64 = arg5;
    sub_8282C940(ctx, base);
    ctx.r3.s64 = 1;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82765818 (crackdown2_recomp.103.cpp:11677, 169L, 83 callers)
REX_HOOK_RAW(sub_82765818) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82765818(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t buf = ctx.r4.u32;
  uint32_t len = ctx.r5.u32;
  const uint32_t kind = LoadBE32(base + self);
  if (kind < 1u || kind > 5u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (kind == 1u || kind == 2u) {
    const uint32_t stream = LoadBE32(base + self + 12u);
    const uint32_t vtbl = LoadBE32(base + stream + 56u);
    ctx.r3.u64 = stream;
    ctx.r4.u64 = buf;
    ctx.r5.u64 = len;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 48u);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    const uint32_t got = ctx.r3.u32;
    if (got != len) {
      const uint32_t vtbl2 = LoadBE32(base + stream + 56u);
      ctx.r3.u64 = stream;
      ctx.ctr.u64 = LoadBE32(base + vtbl2 + 68u);
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
    ctx.r3.u64 = got;
  } else if (kind == 3u) {
    const uint32_t pos = LoadBE32(base + self + 12u);
    const uint32_t avail = LoadBE32(base + self + 16u) - pos;
    if (len > avail) len = avail;
    ctx.r3.u64 = buf;
    ctx.r4.u64 = LoadBE32(base + self + 20u) + pos;
    ctx.r5.u64 = len;
    sub_82F1E480(ctx, base);
    StoreBE32(base + self + 12u, LoadBE32(base + self + 12u) + len);
    ctx.r3.u64 = len;
  } else if (kind == 4u) {
    const uint32_t fn = LoadBE32(base + self + 16u);
    ctx.r3.u64 = LoadBE32(base + self + 28u);
    ctx.r4.u64 = buf;
    ctx.r5.u64 = len;
    ctx.ctr.u64 = fn;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  } else {
    // kind == 5
    if (buf == 0u || len == 0u) {
      ctx.r3.s64 = 0;
    } else {
      ctx.r3.u64 = buf;
      ctx.r4.u64 = len;
      sub_827656D0(ctx, base);
      ctx.r3.u64 = len;
    }
  }
  ctx.r1.u32 = old_r1;
}

// sub_829E3C48 (crackdown2_recomp.227.cpp:18065, 41L, 82 callers)
REX_HOOK_RAW(sub_829E3C48) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_829E3C48(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  std::memset(base + p, 0, 48);
  StoreBE32(base + p + 48u, 0xFFFFFFFFu);
  StoreBE32(base + p + 52u, 0xFFFFFFFFu);
  StoreBE32(base + p + 56u, 0u);
  StoreBE32(base + p + 60u, 0u);
}

// sub_82457748 (crackdown2_recomp.97.cpp:5198, 85L, 82 callers)
REX_HOOK_RAW(sub_82457748) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82457748(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 160u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + sp + 100u, 0u);
  StoreBE32(base + sp + 104u, 7u);
  StoreBE16(base + sp + 84u, 0u);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = a4;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  ctx.r3.u64 = sp + 80u;
  ctx.r4.u64 = a5;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_8243F028(ctx, base);
  StoreBE32(base + self + 24u, 7u);
  StoreBE32(base + self + 20u, 0u);
  StoreBE16(base + self + 4u, 0u);
  ctx.r4.u64 = ctx.r3.u32;
  ctx.r3.u64 = self;
  ctx.r5.s64 = 0;
  ctx.r6.s64 = -1;
  sub_82438418(ctx, base);
  if (LoadBE32(base + sp + 104u) >= 8u) {
    ctx.r3.u64 = LoadBE32(base + sp + 84u);
    sub_8264DCF8(ctx, base);
  }
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}

// sub_82D77CB8 (crackdown2_recomp.176.cpp:28234, 9L, 81 callers)
REX_HOOK_RAW(sub_82D77CB8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82D77CB8(ctx, base);
    return;
  }
  ctx.r4.u64 = 0x248C8000u;
  REX_MUSTTAIL return sub_8264DEF8(ctx, base);
}

// sub_829E4340 (crackdown2_recomp.191.cpp:19248, 54L, 81 callers)
REX_HOOK_RAW(sub_829E4340) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_829E4340(ctx, base);
    return;
  }
  const uint32_t arg = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  sub_829B5978(ctx, base);
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t free_node = LoadBE32(base + mgr + 12u);
  if (free_node != 0u) {
    StoreBE32(base + mgr + 12u, LoadBE32(base + free_node + 112u));
    ctx.r3.u64 = free_node;
  } else {
    ctx.r3.u64 = LoadBE32(base + mgr + 16u);
    ctx.r4.u64 = arg;
    ctx.r5.s64 = 16;
    sub_829B19E0(ctx, base);
  }
  ctx.r1.u32 = old_r1;
}

// sub_82A831A0 (crackdown2_recomp.41.cpp:20685, 57L, 81 callers)
REX_HOOK_RAW(sub_82A831A0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A831A0(ctx, base);
    return;
  }
  uint32_t link1 = ctx.r3.u32;
  const uint32_t node = ctx.r4.u32;
  const uint32_t pool = ctx.r5.u32;
  StoreBE32(base + node + 16u, 0u);
  uint32_t cur1 = LoadBE32(base + link1);
  while (cur1 != node) {
    link1 = cur1 + 4u;
    cur1 = LoadBE32(base + cur1 + 4u);
  }
  StoreBE32(base + link1, LoadBE32(base + cur1 + 4u));
  const uint32_t base2 = LoadBE32(base + node + 12u);
  uint32_t link2 = base2 + 4u;
  uint32_t cur2 = LoadBE32(base + base2 + 4u);
  while (cur2 != node) {
    link2 = cur2 + 8u;
    cur2 = LoadBE32(base + cur2 + 8u);
  }
  StoreBE32(base + link2, LoadBE32(base + cur2 + 8u));
  ctx.r3.u64 = pool;
  ctx.r4.u64 = node;
  ctx.r5.s64 = 20;
  ctx.r6.s64 = 26;
  REX_MUSTTAIL return sub_82A6F600(ctx, base);
}

// sub_82EEA5A8 (crackdown2_recomp.208.cpp:30015, 13L, 80 callers)
REX_HOOK_RAW(sub_82EEA5A8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82EEA5A8(ctx, base);
    return;
  }
  const uint32_t tag = LoadBE32(base + 0x8308C364u);
  if (tag == 0u) return;
  ctx.r4.u64 = tag;
  REX_MUSTTAIL return sub_8264DEF8(ctx, base);
}

// sub_82BD1460 (crackdown2_recomp.226.cpp:24130, 48L, 80 callers)
REX_HOOK_RAW(sub_82BD1460) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82BD1460(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t sub = LoadBE32(base + self + 84u);
  if (sub != 0u && base[sub + 40u] != 0u) return;
  if (base[self + 145u] != 0u) return;
  const uint32_t target = LoadBE32(base + self + 8u);
  if (target == 0u) return;
  ctx.r3.u64 = target;
  ctx.r4.u64 = sub;
  REX_MUSTTAIL return sub_82BDDF70(ctx, base);
}

// sub_82A8E1E8 (crackdown2_recomp.90.cpp:19114, 68L, 80 callers)
REX_HOOK_RAW(sub_82A8E1E8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A8E1E8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t idx = ctx.r4.u32;
  uint32_t arr = LoadBE32(base + self + 680u);
  const uint32_t slot_off = idx << 2;
  uint32_t cur = LoadBE32(base + arr + slot_off);
  if (cur == 0u || cur >= 65535u) {
    ctx.r3.u64 = idx;
    return;
  }
  uint32_t prev = cur;
  if (cur != idx) {
    cur = LoadBE32(base + (cur << 2) + arr);
    while (cur != 0u) {
      if (cur >= 65535u) break;
      if (cur == prev) {
        ctx.r4.s64 = 4800;
        REX_MUSTTAIL return sub_82A5BF70(ctx, base);
      }
      StoreBE32(base + arr + slot_off, cur);
      arr = LoadBE32(base + self + 680u);
      prev = cur;
      cur = LoadBE32(base + (cur << 2) + arr);
    }
  }
  ctx.r3.u64 = prev;
}

// sub_824914B0 (crackdown2_recomp.117.cpp:5996, 80L, 80 callers)
REX_HOOK_RAW(sub_824914B0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_824914B0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t flag = ctx.r4.u32;
  if ((flag & 0xFFu) != 0u && base[self + 84u] == 0u) {
    const uint32_t idx = LoadBE32(base + self + 44u);
    if (static_cast<int32_t>(idx) < 32) {
      base[self + idx + 126u] = 1u;
    }
    base[self + idx + 158u] = 1u;
    if (static_cast<int32_t>(LoadBE32(base + self + 44u)) < 32) {
      const uint32_t old_r1 = ctx.r1.u32;
      const uint32_t sp = old_r1 - 96u;
      StoreBE32(base + sp, old_r1);
      ctx.r1.u32 = sp;
      ctx.r3.s64 = 0;
      ctx.r4.s64 = 0;
      sub_82767CA0(ctx, base);
      ctx.r3.s64 = 2;
      ctx.r4.s64 = 0;
      sub_82767CA0(ctx, base);
      ctx.r1.u32 = old_r1;
    }
  }
  StoreBE32(base + self + 44u, 0u);
}

// sub_82A68520 (crackdown2_recomp.25.cpp:20939, 108L, 80 callers)
REX_HOOK_RAW(sub_82A68520) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A68520(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t a6 = ctx.r6.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (self == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x8205891Cu;
    ctx.r6.u64 = 0x82058C60u;
    ctx.r7.s64 = 1177;
    sub_82A625A0(ctx, base);
  }
  const uint32_t fn = LoadBE32(base + self + 4u);
  ctx.r3.u64 = LoadBE32(base + self);
  ctx.r4.s64 = 16;
  ctx.ctr.u64 = fn;
  REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  const uint32_t node = ctx.r3.u32;
  if (node == 0u) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x82058F00u;
    ctx.r6.u64 = 0x82058C60u;
    ctx.r7.s64 = 1186;
    sub_82A625A0(ctx, base);
    ctx.r3.s64 = 16;
  } else {
    StoreBE32(base + node + 4u, a4);
    StoreBE32(base + node + 8u, a5);
    StoreBE32(base + node + 0u, 0u);
    StoreBE32(base + node + 12u, a6);
    ctx.r3.u64 = LoadBE32(base + self + 2436u);
    ctx.r4.u64 = node;
    sub_82A67390(ctx, base);
    ctx.r3.s64 = 0;
  }
  ctx.r1.u32 = old_r1;
}

// sub_82656808 (crackdown2_recomp.220.cpp:10371, 156L, 80 callers)
REX_HOOK_RAW(sub_82656808) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82656808(ctx, base);
    return;
  }
  const uint32_t name = ctx.r3.u32;
  const uint32_t expected_type = ctx.r4.u32;
  const uint32_t tbl_root = LoadBE32(base + 0x83800C58u) + 0x00019040u;
  uint32_t hash = 0x811C9DC5u;
  uint32_t p = name;
  for (uint8_t c = base[p]; c != 0u; c = base[++p]) {
    hash = (hash * 0x01000193u) ^ static_cast<uint32_t>(c);
  }
  const uint32_t mask = LoadBE32(base + tbl_root + 0x00013024u);
  const uint32_t idx = hash & mask;
  uint32_t node = LoadBE32(base + tbl_root + ((idx + (idx << 2)) << 2) + 0x0000E028u);
  while (node != 0u) {
    if (LoadBE32(base + node + 8u) == hash) {
      uint32_t s1 = LoadBE32(base + node + 16u);
      uint32_t s2 = name;
      int32_t diff = 0;
      for (;;) {
        const uint8_t c1 = base[s1];
        const uint8_t c2 = base[s2];
        diff = static_cast<int32_t>(c1) - static_cast<int32_t>(c2);
        if (c1 == 0u || diff != 0) break;
        ++s1;
        ++s2;
      }
      if (diff == 0) {
        const uint32_t val_ptr = node + 20u;
        if (val_ptr == 0u) {
          ctx.r3.s64 = 0;
          return;
        }
        const uint32_t want = LoadBE32(base + expected_type);
        const uint32_t base_type = LoadBE32(base + 0x831F6700u);
        const uint32_t obj = LoadBE32(base + val_ptr);
        if (want != base_type) {
          const uint32_t obj_type_ptr = LoadBE32(base + obj + 56u);
          if (want != LoadBE32(base + obj_type_ptr)) {
            ctx.r3.s64 = 0;
            return;
          }
        }
        ctx.r3.u64 = obj;
        return;
      }
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.s64 = 0;
}

// sub_82A68218 (crackdown2_recomp.232.cpp:21374, 99L, 79 callers)
REX_HOOK_RAW(sub_82A68218) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82A68218(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t a4 = ctx.r4.u32;
  const uint32_t a5 = ctx.r5.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  if (a4 >= LoadBE32(base + self + 72u)) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x820551F0u;
    ctx.r6.u64 = 0x82055158u;
    ctx.r7.s64 = 634;
    sub_82A625A0(ctx, base);
  }
  const uint32_t entry_off = a4 * 12u;
  if (a5 >= LoadBE32(base + LoadBE32(base + self + 84u) + entry_off + 8u)) {
    ctx.r3.s64 = 0;
    ctx.r4.u64 = 0x82055000u;
    ctx.r5.u64 = 0x820551A8u;
    ctx.r6.u64 = 0x82055158u;
    ctx.r7.s64 = 634;
    sub_82A625A0(ctx, base);
  }
  const uint32_t entry = LoadBE32(base + self + 84u) + entry_off;
  const uint32_t base_idx = LoadBE32(base + entry);
  const uint32_t stride = LoadBE32(base + entry + 4u);
  ctx.r3.u64 = self;
  ctx.r4.u64 = stride * a5 + base_idx;
  sub_82A67F10(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_823D2788 (crackdown2_recomp.55.cpp:4079, 102L, 79 callers)
REX_HOOK_RAW(sub_823D2788) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_823D2788(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  uint32_t cur = ctx.r4.u32;
  StoreBE32(base + dst + 0u, LoadBE32(base + 0x834146C4u));
  StoreBE32(base + dst + 4u, LoadBE32(base + 0x834146C8u));
  StoreBE32(base + dst + 8u, LoadBE32(base + 0x834146CCu));
  StoreBE32(base + dst + 12u, LoadBE32(base + 0x834146D0u));
  if (LoadBE32(base + cur) == 0u) return;
  for (;;) {
    if (LoadBE32(base + cur + 4u) == 0x40000000u) {
      StoreBE32(base + dst + 0u, _byteswap_ulong(LoadBE32(base + cur + 8u)));
      StoreBE32(base + dst + 4u, _byteswap_ulong(LoadBE32(base + cur + 12u)));
      StoreBE32(base + dst + 8u, _byteswap_ulong(LoadBE32(base + cur + 16u)));
      StoreBE32(base + dst + 12u, _byteswap_ulong(LoadBE32(base + cur + 20u)));
      return;
    }
    cur += LoadBE32(base + cur);
    if (LoadBE32(base + cur) == 0u) return;
  }
}

// sub_82887D38 (crackdown2_recomp.183.cpp:15833, 134L, 79 callers)
REX_HOOK_RAW(sub_82887D38) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82887D38(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t arg = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 144u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const uint32_t vec_off = idx << 4;
  constexpr uint32_t kArr1 = 0x83A023C8u;
  uint32_t it = LoadBE32(base + kArr1 + vec_off + 4u);
  const uint32_t end = LoadBE32(base + kArr1 + vec_off + 8u);
  bool found = false;
  uint32_t elem = 0u;
  while (it != end) {
    elem = LoadBE32(base + it);
    ctx.r3.u64 = elem;
    ctx.r4.u64 = arg;
    sub_821FBDD8(ctx, base);
    if ((ctx.r3.u32 & 0xFFu) != 0u) {
      found = true;
      break;
    }
    it += 4u;
  }
  if (!found) {
    ctx.r3.s64 = 0;
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = 0x83A01CBCu + idx * 44u;
  ctx.r4.u64 = elem;
  sub_822C5020(ctx, base);
  if (elem != 0u) {
    const uint32_t vtbl = LoadBE32(base + elem);
    ctx.r3.u64 = elem;
    ctx.r4.s64 = 1;
    ctx.ctr.u64 = LoadBE32(base + vtbl);
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  const uint32_t vec = kArr1 + vec_off;
  const uint32_t next = it + 4u;
  const int32_t rem = static_cast<int32_t>(LoadBE32(base + vec + 8u) - next) >> 2;
  if (rem > 0) {
    const uint32_t nbytes = static_cast<uint32_t>(rem) << 2;
    ctx.r3.u64 = it;
    ctx.r4.u64 = nbytes;
    ctx.r5.u64 = next;
    ctx.r6.u64 = nbytes;
    sub_82F17B20(ctx, base);
  }
  StoreBE32(base + vec + 8u, LoadBE32(base + vec + 8u) - 4u);
  ctx.r3.s64 = 1;
  ctx.r1.u32 = old_r1;
}

// sub_8245C7A8 (crackdown2_recomp.87.cpp:6609, 40L, 78 callers)
REX_HOOK_RAW(sub_8245C7A8) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8245C7A8(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  if (LoadBE32(base + self + 132u) == 0u || LoadBE32(base + self + 288u) != 0u) return;
  constexpr uint32_t kHead = 0x838012F0u;
  const uint32_t old_head = LoadBE32(base + kHead);
  StoreBE32(base + self + 292u, old_head);
  if (old_head != 0u) {
    StoreBE32(base + old_head + 288u, self + 292u);
  }
  StoreBE32(base + self + 288u, kHead);
  StoreBE32(base + kHead, self);
}

// sub_824E10D0 (crackdown2_recomp.201.cpp:6584, 76L, 78 callers)
REX_HOOK_RAW(sub_824E10D0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_824E10D0(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t off = (ctx.r4.u32 + 15u) << 2;
  const uint32_t hit = LoadBE32(base + self + off);
  if (hit != 0u) {
    ctx.r3.u64 = hit;
    return;
  }
  const uint32_t parent = LoadBE32(base + self + 260u);
  if (parent == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t p_hit = LoadBE32(base + parent + off);
  if (p_hit != 0u) {
    ctx.r3.u64 = p_hit;
    return;
  }
  const uint32_t grand = LoadBE32(base + parent + 260u);
  if (grand == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 96u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  ctx.r3.u64 = grand;
  sub_824E1090(ctx, base);
  ctx.r1.u32 = old_r1;
}

// sub_82286958 (crackdown2_recomp.66.cpp:1040, 89L, 78 callers)
REX_HOOK_RAW(sub_82286958) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82286958(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + sp + 140u, key);
  const uint32_t map = self + 632u;
  ctx.r3.u64 = map;
  ctx.r4.u64 = sp + 140u;
  sub_82DC6F00(ctx, base);
  uint32_t val_ptr = (ctx.r3.u32 != 0u) ? (ctx.r3.u32 + 4u) : 0u;
  if (val_ptr != 0u) {
    ctx.r3.u64 = LoadBE32(base + val_ptr);
    ctx.r1.u32 = old_r1;
    return;
  }
  ctx.r3.u64 = self;
  ctx.r4.u64 = self + ((key + 2u) << 2);
  sub_82DC8728(ctx, base);
  ctx.r3.u64 = map;
  ctx.r4.u64 = sp + 140u;
  sub_82DC6F00(ctx, base);
  val_ptr = (ctx.r3.u32 != 0u) ? (ctx.r3.u32 + 4u) : 0u;
  ctx.r3.u64 = (val_ptr != 0u) ? LoadBE32(base + val_ptr) : 0u;
  ctx.r1.u32 = old_r1;
}

// sub_828F3260 (crackdown2_recomp.49.cpp:17060, 112L, 78 callers)
REX_HOOK_RAW(sub_828F3260) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_828F3260(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 128u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  const int32_t idx = static_cast<int32_t>(LoadBE32(base + self + 48u) - LoadBE32(base + self + 44u)) >> 2;
  ctx.r3.s64 = 308;
  sub_8264DDA0(ctx, base);
  const uint32_t obj = ctx.r3.u32;
  if (obj != 0u) {
    StoreBE32(base + obj + 4u, static_cast<uint32_t>(idx));
    base[obj + 9u] = 0u;
    base[obj + 11u] = 0u;
    base[obj + 8u] = 1u;
    base[obj + 10u] = 1u;
    StoreBE32(base + obj + 0u, 0x8216A7A4u);
    StoreBE32(base + obj + 12u, 0u);
    StoreBE32(base + obj + 16u, 0u);
    StoreBE32(base + obj + 24u, 0u);
    StoreBE32(base + obj + 28u, 0u);
    StoreBE32(base + obj + 32u, 0u);
    StoreBE32(base + obj + 36u, 3u);
    StoreBE32(base + obj + 40u, 0xFFFFFFFFu);
    StoreBE32(base + obj + 44u, 0u);
    base[obj + 48u] = 0u;
    base[obj + 49u] = 0u;
    StoreBE32(base + sp + 80u, obj);
  } else {
    StoreBE32(base + sp + 80u, 0u);
  }
  if (static_cast<int32_t>(LoadBE32(base + self + 20u)) < 0) {
    StoreBE32(base + self + 20u, static_cast<uint32_t>(idx));
  }
  ctx.r3.u64 = self + 40u;
  ctx.r4.u64 = sp + 80u;
  sub_82904988(ctx, base);
  ctx.r3.u64 = LoadBE32(base + sp + 80u);
  ctx.r1.u32 = old_r1;
}

// sub_82AF84D0 (crackdown2_recomp.62.cpp:21628, 49L, 77 callers)
REX_HOOK_RAW(sub_82AF84D0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82AF84D0(ctx, base);
    return;
  }
  const uint32_t iter = ctx.r3.u32;
  const uint32_t idx = LoadBE32(base + iter + 8u);
  const uint32_t blk = LoadBE32(base + iter + 4u);
  const uint32_t next_idx = idx + 1u;
  StoreBE32(base + iter + 8u, next_idx);
  const uint32_t cap = LoadBE32(base + blk + 8u);
  ctx.r3.u64 = blk + ((idx + 2u) << 3);
  if (next_idx == cap) {
    const uint32_t next_blk = LoadBE32(base + (blk & 0xFFFFFFFEu) + 4u);
    StoreBE32(base + iter + 8u, 0u);
    StoreBE32(base + iter + 4u, ((next_blk & 1u) == 0u) ? next_blk : 0u);
  }
}

// sub_82938280 (crackdown2_recomp.192.cpp:16844, 64L, 77 callers)
REX_HOOK_RAW(sub_82938280) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82938280(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const int32_t idx = ctx.r4.s32;
  if (idx < 0) {
    const uint32_t delta = static_cast<uint32_t>(idx + 1) << 3;
    StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + delta);
    return;
  }
  const uint32_t byte_off = static_cast<uint32_t>(idx) << 3;
  const uint32_t target = LoadBE32(base + self + 12u) + byte_off;
  while (LoadBE32(base + self + 8u) < target) {
    const uint32_t cur = LoadBE32(base + self + 8u);
    StoreBE32(base + cur, 0u);
    StoreBE32(base + self + 8u, LoadBE32(base + self + 8u) + 8u);
  }
  StoreBE32(base + self + 8u, LoadBE32(base + self + 12u) + byte_off);
}

// sub_8291BE28 (crackdown2_recomp.139.cpp:16885, 69L, 77 callers)
REX_HOOK_RAW(sub_8291BE28) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_8291BE28(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  uint32_t v = (LoadBE32(base + self + 12024u) & ~0x1F00u) | ((ctx.r4.u32 & 0x1Fu) << 8);
  const uint32_t ctrl = LoadBE32(base + self + 12028u);
  StoreBE32(base + self + 12024u, v);
  if ((ctrl & 0x80000000u) == 0u) return;
  if ((ctrl & 0x40000000u) == 0u) {
    const uint32_t hi = (std::rotl((v & 0x1010u) | ((v << 4) & 0xFFFF0u), 12) & 0xFFFF0000u) & 0xEFEFFFFFu;
    v = hi | (v & 0xFFFFu);
  }
  StoreBE32(base + self + 10552u, v);
  StoreBE32(base + self + 10584u, v);
  StoreBE32(base + self + 10588u, v);
  StoreBE32(base + self + 10592u, v);
  uint64_t dirty = LoadBE64(base + self + 16u);
  dirty |= 0x400ull;
  StoreBE64(base + self + 16u, dirty);
  dirty |= 0x4ull;
  StoreBE64(base + self + 16u, dirty);
  dirty |= 0x2ull;
  StoreBE64(base + self + 16u, dirty);
  dirty |= 0x1ull;
  StoreBE64(base + self + 16u, dirty);
}

// sub_82886178 (crackdown2_recomp.219.cpp:15342, 98L, 76 callers)
REX_HOOK_RAW(sub_82886178) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82886178(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 112u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;
  StoreBE32(base + self, 0x82139BA8u);
  const uint32_t guid = self + 4u;
  constexpr uint32_t kDef = 0x834146C4u;
  const bool is_def = LoadBE32(base + guid + 0u) == LoadBE32(base + kDef + 0u) &&
                      LoadBE32(base + guid + 4u) == LoadBE32(base + kDef + 4u) &&
                      LoadBE32(base + guid + 8u) == LoadBE32(base + kDef + 8u) &&
                      LoadBE32(base + guid + 12u) == LoadBE32(base + kDef + 12u);
  if (!is_def) {
    ctx.r3.u64 = guid;
    sub_828864A8(ctx, base);
    StoreBE32(base + guid + 0u, 0u);
    StoreBE32(base + guid + 4u, 0u);
    StoreBE32(base + guid + 8u, 0u);
    StoreBE32(base + guid + 12u, 0u);
  }
  StoreBE32(base + self, 0x820F9A84u);
  ctx.r1.u32 = old_r1;
}

// sub_82F231E0 (crackdown2_recomp.151.cpp:32170, 26L, 75 callers)
// Exact PPC truncating uint64 -> IEEE-754 double conversion (no round-to-nearest-even).
REX_HOOK_RAW(sub_82F231E0) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82F231E0(ctx, base);
    return;
  }
  const uint64_t x = ctx.r3.u64;
  uint64_t bits = 0;
  if (x != 0) {
    const uint32_t lz = static_cast<uint32_t>(std::countl_zero(x));
    const uint64_t norm = x << lz;
    const uint64_t exp = 1086u - lz;
    bits = (std::rotl(exp, 52) & 0x7FF0000000000000ull) |
           (std::rotl(norm, 53) & 0x000FFFFFFFFFFFFFull);
  }
  StoreBE64(base + ctx.r1.u32 - 8u, bits);
  ctx.fpscr.DisableFlushMode();
  ctx.f1.u64 = bits;
}

// ============================================================================
// Part 4: Deferred large Wave 11 callees (2 functions)
//   - sub_82660C18 (579L, 4 callers): frustum plane extraction leaf
//   - sub_82280230 (645L, 1 caller): constructor with 12x alloc + init loops
// ============================================================================

// sub_82660C18 (crackdown2_recomp.201.cpp:10657, 579L, 4 callers)
REX_HOOK_RAW(sub_82660C18) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82660C18(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  float proj[16];
  for (uint32_t i = 0; i < 16u; ++i) {
    proj[i] = LoadBEF32(base + 0x832BEAA0u + (i << 2));
  }
  ctx.fpscr.DisableFlushMode();
  const float f12_in = LoadBEF32(base + 0x8309D09Cu);
  const float f0 = LoadBEF32(base + 0x8208E84Cu);
  if (f12_in > f0) {
    const int32_t mode = static_cast<int32_t>(LoadBE32(base + self + 108u));
    const float f13_in = LoadBEF32(base + self + 112u);
    constexpr uint32_t kCfg = 0x831F75ECu;
    float f12 = f12_in;
    float f11 = 0.0f;
    if (mode == 2) {
      const float f10 = static_cast<float>(static_cast<double>(f12) - static_cast<double>(f13_in));
      f12 = LoadBEF32(base + kCfg + 20u);
      proj[15] = f12;
      f11 = LoadBEF32(base + kCfg + 16u);
      f12 = static_cast<float>(static_cast<double>(f12) / static_cast<double>(f10));
    } else {
      const float f9 = static_cast<float>(static_cast<double>(f12) - static_cast<double>(f13_in));
      const float f10 = LoadBEF32(base + kCfg + 16u);
      f11 = LoadBEF32(base + kCfg + 20u);
      proj[15] = f10;
      f12 = static_cast<float>(static_cast<double>(f12) / static_cast<double>(f9));
    }
    const float f13_scaled = static_cast<float>(static_cast<double>(f13_in) * static_cast<double>(f12));
    proj[10] = f12;
    proj[11] = f11;
    proj[14] = std::bit_cast<float>(std::bit_cast<uint32_t>(f13_scaled) ^ 0x80000000u);
  }

  // 4x4 matrix multiply: m = A * proj (row-major VMX order matching lines 10780..10896).
  ctx.fpscr.SetFlushMode(ctx.vscr.nj);
  const __m128 p0 = _mm_loadu_ps(&proj[0]);
  const __m128 p1 = _mm_loadu_ps(&proj[4]);
  const __m128 p2 = _mm_loadu_ps(&proj[8]);
  const __m128 p3 = _mm_loadu_ps(&proj[12]);

  auto mul_row = [&](uint32_t ea) -> __m128 {
    const __m128 a = LoadBEVec4(base, ea);
    const __m128 r0 = _mm_mul_ps(_mm_shuffle_ps(a, a, 0x00), p0);
    const __m128 r1 = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(a, a, 0x55), p1), r0);
    const __m128 r2 = _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(a, a, 0xAA), p2), r1);
    return _mm_add_ps(_mm_mul_ps(_mm_shuffle_ps(a, a, 0xFF), p3), r2);
  };
  constexpr uint32_t kMat = 0x832BEA60u;
  alignas(16) float m[16];
  _mm_store_ps(&m[0], mul_row(kMat + 0u));
  _mm_store_ps(&m[4], mul_row(kMat + 16u));
  _mm_store_ps(&m[8], mul_row(kMat + 32u));
  _mm_store_ps(&m[12], mul_row(kMat + 48u));

  // Gribb-Hartmann 6 frustum planes written to 0x8383F400 + {0, 16, 32, 48, 64, 80}.
  ctx.fpscr.DisableFlushModeUnconditional();
  auto fadd = [](float a, float b) -> float {
    return static_cast<float>(static_cast<double>(a) + static_cast<double>(b));
  };
  auto fsub = [](float a, float b) -> float {
    return static_cast<float>(static_cast<double>(a) - static_cast<double>(b));
  };
  auto fmul = [](float a, float b) -> float {
    return static_cast<float>(static_cast<double>(a) * static_cast<double>(b));
  };
  auto fdiv = [](float a, float b) -> float {
    return static_cast<float>(static_cast<double>(a) / static_cast<double>(b));
  };
  auto fmadd = [](float a, float b, float c) -> float {
    return static_cast<float>(std::fma(static_cast<double>(a), static_cast<double>(b), static_cast<double>(c)));
  };
  auto fsqrt = [](float a) -> float {
    return static_cast<float>(std::sqrt(static_cast<double>(a)));
  };

  auto store_norm_plane = [&](uint32_t dst_ea, float px, float py, float pz, float pw) {
    // Exact evaluation order of lines 10954..11202: len2 = fmadd(pz, pz, fmadd(px, px, py * py))
    const float len2 = fmadd(pz, pz, fmadd(px, px, fmul(py, py)));
    const float inv = fdiv(f0, fsqrt(len2));
    StoreBEF32(base + dst_ea + 0u, fmul(inv, px));
    StoreBEF32(base + dst_ea + 4u, fmul(inv, py));
    StoreBEF32(base + dst_ea + 8u, fmul(inv, pz));
    StoreBEF32(base + dst_ea + 12u, fmul(inv, pw));
  };

  constexpr uint32_t kDst = 0x8383F400u;
  // Plane 0 (left): row3 + row0  (f11, f4, f8, f24)
  store_norm_plane(kDst + 0u,
                   fadd(m[0], m[3]), fadd(m[4], m[7]), fadd(m[8], m[11]), fadd(m[12], m[15]));
  // Plane 1 (right): row3 - row0 (f10, f3, f7, f25)
  store_norm_plane(kDst + 16u,
                   fsub(m[3], m[0]), fsub(m[7], m[4]), fsub(m[11], m[8]), fsub(m[15], m[12]));
  // Plane 2 (top): row3 - row1   (f2, f1, f6, f22)
  store_norm_plane(kDst + 32u,
                   fsub(m[3], m[1]), fsub(m[7], m[5]), fsub(m[11], m[9]), fsub(m[15], m[13]));
  // Plane 3 (bottom): row3 + row1 (f31, f30, f5, f23)
  store_norm_plane(kDst + 48u,
                   fadd(m[1], m[3]), fadd(m[5], m[7]), fadd(m[9], m[11]), fadd(m[13], m[15]));
  // Plane 4 (near): row2         (f29, f28, f26, f21)
  store_norm_plane(kDst + 64u,
                   m[2], m[6], m[10], m[14]);
  // Plane 5 (far): row3 - row2   (f12, f27, f9, f13)
  store_norm_plane(kDst + 80u,
                   fsub(m[3], m[2]), fsub(m[7], m[6]), fsub(m[11], m[10]), fsub(m[15], m[14]));
}

// sub_82280230 (crackdown2_recomp.149.cpp:1224, 645L, 1 caller)
REX_HOOK_RAW(sub_82280230) {
  if (!Wave14NativeHooksEnabled() || !base) {
    __imp__sub_82280230(ctx, base);
    return;
  }
  const uint32_t self = ctx.r3.u32;
  const uint32_t old_r1 = ctx.r1.u32;
  const uint32_t sp = old_r1 - 192u;
  StoreBE32(base + sp, old_r1);
  ctx.r1.u32 = sp;

  auto alloc_arr4 = [&](uint32_t count) -> uint32_t {
    ctx.r3.u64 = (count > 0x3FFFFFFFu) ? 0xFFFFFFFFu : (count << 2);
    sub_82403B10(ctx, base);
    return ctx.r3.u32;
  };

  constexpr uint32_t kG19096 = 0x83084A98u;
  constexpr uint32_t kG19100 = 0x83084A9Cu;
  constexpr uint32_t kG19104 = 0x83084AA0u;
  constexpr uint32_t kG17200 = 0x832D4330u;

  StoreBE32(base + self, 0x820806B4u);
  ctx.fpscr.DisableFlushMode();
  StoreBEF32(base + self + 28u, LoadBEF32(base + 0x82094E8Cu));
  const float f31 = LoadBEF32(base + 0x8211499Cu);
  StoreBEF32(base + 0x832D5078u, f31);
  StoreBEF32(base + 0x832D507Cu, f31);
  StoreBE32(base + 0x83084A94u, 0xFFFFFFFFu);
  StoreBE32(base + kG19096, 30u);
  StoreBEF32(base + 0x832D5084u, f31);
  StoreBE32(base + kG19100, 30u);
  StoreBEF32(base + 0x832D5088u, f31);
  StoreBE32(base + kG19104, 30u);
  StoreBEF32(base + 0x832D508Cu, f31);
  StoreBE32(base + 0x832D5080u, 0u);

  ctx.r3.s64 = 120;
  sub_82403B10(ctx, base);
  StoreBE32(base + self + 32u, ctx.r3.u32);
  StoreBE32(base + self + 36u, alloc_arr4(LoadBE32(base + kG19096)));
  StoreBE32(base + self + 40u, alloc_arr4(LoadBE32(base + kG19096)));
  StoreBE32(base + self + 64u, alloc_arr4(LoadBE32(base + kG19096)));
  StoreBE32(base + self + 68u, alloc_arr4(LoadBE32(base + kG19096)));
  StoreBE32(base + self + 20u, alloc_arr4(LoadBE32(base + kG19096)));
  StoreBE32(base + self + 60u, alloc_arr4(LoadBE32(base + kG19096)));

  if (LoadBE32(base + kG19100) != 0u) {
    StoreBE32(base + self + 16u, alloc_arr4(LoadBE32(base + kG19100)));
    StoreBE32(base + self + 44u, alloc_arr4(LoadBE32(base + kG19100)));
  } else {
    StoreBE32(base + self + 16u, 0u);
    StoreBE32(base + self + 44u, 0u);
  }

  if (LoadBE32(base + kG19104) != 0u) {
    StoreBE32(base + self + 24u, alloc_arr4(LoadBE32(base + kG19104)));
    StoreBE32(base + self + 48u, alloc_arr4(LoadBE32(base + kG19104)));
    uint32_t i = 0u;
    uint32_t off = 0u;
    while (i < LoadBE32(base + kG19104)) {
      StoreBE32(base + LoadBE32(base + self + 24u) + off, 0u);
      StoreBEF32(base + LoadBE32(base + self + 48u) + off, f31);
      ++i;
      off += 4u;
    }
  } else {
    StoreBE32(base + self + 24u, 0u);
    StoreBE32(base + self + 48u, 0u);
  }

  const uint32_t n28 = LoadBE32(base + LoadBE32(base + kG17200) + 16u);
  if (n28 != 0u) {
    uint32_t bytes = (n28 > 0x09249249u) ? 0xFFFFFFFFu : (n28 * 28u);
    bytes = (bytes > 0xFFFFFFFBu) ? 0xFFFFFFFFu : (bytes + 4u);
    ctx.r3.u64 = bytes;
    sub_82403B10(ctx, base);
    const uint32_t raw = ctx.r3.u32;
    uint32_t arr = 0u;
    if (raw != 0u) {
      arr = raw + 4u;
      StoreBE32(base + raw, n28);
      int32_t rem = static_cast<int32_t>(n28 - 1u);
      uint32_t elem = arr;
      if (rem >= 0) {
        do {
          ctx.r3.u64 = elem;
          sub_82C3B350(ctx, base);
          elem += 28u;
        } while (--rem >= 0);
      }
    }
    StoreBE32(base + self + 52u, arr);
    StoreBE32(base + self + 72u, alloc_arr4(LoadBE32(base + LoadBE32(base + kG17200) + 16u)));
  } else {
    StoreBE32(base + self + 52u, 0u);
    StoreBE32(base + self + 72u, 0u);
  }

  const uint32_t n12 = LoadBE32(base + LoadBE32(base + kG17200) + 24u);
  if (n12 != 0u) {
    uint32_t bytes = (n12 > 0x15555555u) ? 0xFFFFFFFFu : (n12 * 12u);
    bytes = (bytes > 0xFFFFFFFBu) ? 0xFFFFFFFFu : (bytes + 4u);
    ctx.r3.u64 = bytes;
    sub_82403B10(ctx, base);
    const uint32_t raw = ctx.r3.u32;
    uint32_t arr = 0u;
    if (raw != 0u) {
      arr = raw + 4u;
      StoreBE32(base + raw, n12);
      int32_t rem = static_cast<int32_t>(n12 - 1u);
      uint32_t elem = arr;
      if (rem >= 0) {
        do {
          ctx.r3.u64 = elem;
          sub_82C3B588(ctx, base);
          elem += 12u;
        } while (--rem >= 0);
      }
    }
    StoreBE32(base + self + 56u, arr);
  } else {
    StoreBE32(base + self + 56u, 0u);
  }

  StoreBE32(base + self + 4u, 0u);
  StoreBE32(base + self + 8u, 0u);
  StoreBE32(base + self + 12u, 0u);

  if (LoadBE32(base + kG19096) != 0u) {
    const float f_init = LoadBEF32(base + 0x82128A54u);
    uint32_t i = 0u;
    uint32_t off = 0u;
    while (i < LoadBE32(base + kG19096)) {
      StoreBE32(base + LoadBE32(base + self + 20u) + off, 0u);
      StoreBEF32(base + LoadBE32(base + self + 32u) + off, f_init);
      StoreBE32(base + LoadBE32(base + self + 36u) + off, 10u);
      StoreBEF32(base + LoadBE32(base + self + 40u) + off, f31);
      ++i;
      off += 4u;
    }
  }

  if (LoadBE32(base + kG19100) != 0u) {
    const float f_init = LoadBEF32(base + 0x820982F4u);
    uint32_t i = 0u;
    uint32_t off = 0u;
    while (i < LoadBE32(base + kG19100)) {
      StoreBE32(base + LoadBE32(base + self + 16u) + off, 0u);
      StoreBEF32(base + LoadBE32(base + self + 44u) + off, f_init);
      ++i;
      off += 4u;
    }
  }

  const uint32_t cnt16 = LoadBE32(base + LoadBE32(base + kG17200) + 16u);
  if (cnt16 != 0u) {
    uint32_t i = 0u;
    uint32_t off = 0u;
    while (i < cnt16) {
      StoreBE32(base + LoadBE32(base + self + 72u) + off, i);
      ++i;
      off += 4u;
    }
  }

  StoreBE32(base + 0x832D5080u, 0x82C3C830u);
  ctx.r3.u64 = self;
  ctx.r1.u32 = old_r1;
}
