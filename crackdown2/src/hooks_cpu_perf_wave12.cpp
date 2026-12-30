// crackdown2 - Wave 12 native C++/AVX2 replacements (85 strictly verified functions).
//
// Staged standalone drop-in file — compiles cleanly with -std=c++23 -march=x86-64-v3
// (add to CRACKDOWN2_SOURCES in crackdown2/CMakeLists.txt, or append body into
// crackdown2/src/hooks_cpu_perf.cpp after removing the duplicate anonymous-namespace helpers).
//
// Progress against total generated guest code (74,987 unique DEFINE_REX_FUNC definitions
// across crackdown2/generated/default/crackdown2_recomp.0..254.cpp):
//   - Existing hooks across all crackdown2/src/*.cpp: 244 (0.325%)
//       - hooks_cpu_perf.cpp (Waves 4-11): 35 (0.047%)
//       - other hook files (d3d, graphics menu, framerate, etc.): 209 (0.279%)
//   - Wave 12 staged here: +85 unique unhooked functions (0.113%)
//       - 27 direct callees of Wave 4-11 hooks_cpu_perf.cpp hot functions
//       - 58 highest-caller-count CRT, math, container, hash, and engine leaves
//   - New total if integrated: 329 / 74,987 (0.439%) [120 / 74,987 (0.160%) in CPU-perf]
//   - 5% target by function count = 3,749 functions (3,420 remaining after Wave 12).
//
// NOTE: Parent brain scratch ETL/CSV files were inaccessible in this sandbox, so targets were
// ranked using (a) direct call graph of WPR-profiled Wave 4-11 hooks_cpu_perf.cpp functions and
// (b) static caller count across all 255 generated recomp files.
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

inline bool Wave12NativeHooksEnabled() {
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
    return !is_set("CD2_NO_CPU_PERF_HOOKS") && !is_set("CD2_NO_WAVE12");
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

inline int64_t Fctidz(double x) {
  if (std::isnan(x)) return INT64_MIN;
  if (x >= 0x1p63) return LLONG_MAX;
  return _mm_cvttsd_si64(_mm_set_sd(x));
}

inline int64_t Fctid(double x) {
  if (std::isnan(x)) return INT64_MIN;
  if (x >= 0x1p63) return LLONG_MAX;
  return _mm_cvtsd_si64(_mm_set_sd(x));
}

inline uint32_t PpcShl32(uint32_t v, uint32_t s) {
  return (s & 0x20u) ? 0u : (v << (s & 0x3Fu));
}

inline uint32_t PpcShr32(uint32_t v, uint32_t s) {
  return (s & 0x20u) ? 0u : (v >> (s & 0x3Fu));
}

inline void SetCmdParam82B8FE60(uint8_t* base, uint32_t cmd_va, uint32_t key, uint32_t val) {
  uint32_t entry_va = cmd_va + LoadBE32(base + cmd_va + 24u) + 12u;
  for (;;) {
    const uint32_t cur_key = LoadBE32(base + entry_va);
    if (cur_key >= 404u) return;
    if (cur_key == key) {
      StoreBE32(base + entry_va + 4u, val);
      return;
    }
    entry_va += 8u;
  }
}

inline uint32_t GetCmdParam82B8FE98(const uint8_t* base, uint32_t cmd_va, uint32_t key) {
  uint32_t entry_va = cmd_va + LoadBE32(base + cmd_va + 24u) + 12u;
  for (;;) {
    const uint32_t cur_key = LoadBE32(base + entry_va);
    if (cur_key >= 404u) return 0u;
    if (cur_key == key) return LoadBE32(base + entry_va + 4u);
    entry_va += 8u;
  }
}

inline uint32_t RBMapGet824E1318(PPCContext& ctx, uint8_t* base, uint32_t map_va, uint32_t key_u32) {
  const uint32_t head = LoadBE32(base + map_va + 4u);
  uint32_t best = head;
  uint32_t node = LoadBE32(base + head + 4u);
  const int32_t key = static_cast<int32_t>(key_u32);
  if (base[node + 25u] == 0u) {
    do {
      if (static_cast<int32_t>(LoadBE32(base + node + 12u)) < key) {
        node = LoadBE32(base + node + 8u);
      } else {
        best = node;
        node = LoadBE32(base + node + 0u);
      }
    } while (base[node + 25u] == 0u);
  }

  if (best != LoadBE32(base + map_va + 4u) &&
      key >= static_cast<int32_t>(LoadBE32(base + best + 12u))) {
    return best + 16u;
  }

  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t frame_r1 = saved_r1 - 128u;
  const float scaled = static_cast<float>(
      static_cast<double>(LoadBEF32(base + 0x830BD000u + 20u)) *
      static_cast<double>(LoadBEF32(base + 0x820F1D60u)));
  const uint16_t low16 = static_cast<uint16_t>(Fctidz(static_cast<double>(scaled)));
  StoreBE32(base + frame_r1 + 88u, 0xFFFFFFFFu);
  StoreBE16(base + frame_r1 + 92u, low16);
  base[frame_r1 + 94u] = base[0x830BD000u];
  base[frame_r1 + 95u] = 0u;
  StoreBE32(base + frame_r1 + 96u, key_u32);
  StoreBE64(base + frame_r1 + 100u, LoadBE64(base + frame_r1 + 88u));

  ctx.r1.u32 = frame_r1;
  ctx.r3.u64 = frame_r1 + 80u;
  ctx.r4.u64 = map_va;
  ctx.r5.u64 = best;
  ctx.r6.u64 = frame_r1 + 96u;
  sub_824E1568(ctx, base);
  const uint32_t inserted = LoadBE32(base + ctx.r3.u32);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
  return inserted + 16u;
}

inline double EvalPoly822047D0(const uint8_t* base, double ax, double& out_f12, uint32_t& out_r11) {
  constexpr uint32_t kTbl = 0x8308C870u;
  out_r11 = kTbl;
  const double one = LoadBEF64(base + 0x82023958u);
  const double c0 = LoadBEF64(base + kTbl + 0u);
  const double inv_pi_2 = LoadBEF64(base + kTbl + 8u);
  const double bias = static_cast<double>(LoadBEF32(base + kTbl + 36u));
  const double hi_pi = LoadBEF64(base + kTbl + 40u);
  const double lo_pi = LoadBEF64(base + kTbl + 48u);
  const double p7 = LoadBEF64(base + kTbl + 112u);
  const double p6 = LoadBEF64(base + kTbl + 104u);
  const double p5 = LoadBEF64(base + kTbl + 96u);
  const double p4 = LoadBEF64(base + kTbl + 88u);
  const double p3 = LoadBEF64(base + kTbl + 80u);
  const double p2 = LoadBEF64(base + kTbl + 72u);
  const double p1 = LoadBEF64(base + kTbl + 64u);
  const double p0 = LoadBEF64(base + kTbl + 56u);

  const double f12 = c0 + ax;
  out_f12 = f12;
  const double n = static_cast<double>(Fctid(inv_pi_2 * f12));
  const double k = n - bias;
  const int64_t n_int = Fctidz(n);
  double r = -std::fma(hi_pi, k, -ax);
  r = -std::fma(lo_pi, k, -r);
  const double r2 = r * r;
  double p = std::fma(p7, r2, p6);
  p = std::fma(p, r2, p5);
  p = std::fma(p, r2, p4);
  p = std::fma(p, r2, p3);
  p = std::fma(p, r2, p2);
  p = std::fma(p, r2, p1);
  p = std::fma(p, r2, p0);
  p = std::fma(p, r2, one);
  double res = p * r;
  if ((static_cast<uint64_t>(n_int) & 1ULL) != 0ULL) {
    res = std::bit_cast<double>(std::bit_cast<uint64_t>(res) ^ 0x8000000000000000ULL);
  }
  return res;
}

inline uint32_t ResolveEntity2E7(const uint8_t* base, uint32_t obj_va, uint32_t p) {
  if (p != 0u && p - 28u != 0u) {
    return LoadBE32(base + obj_va + 1468u);
  }
  return LoadBE32(base + obj_va + 1436u);
}

}  // namespace

// ============================================================================
// Group A: Direct callees of hooks_cpu_perf.cpp (Waves 4-11) — 27 functions
// ============================================================================

// [01] sub_82B88F40 (crackdown2_recomp.202.cpp:21866, 25 callers)
REX_HOOK_RAW(sub_82B88F40) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B88F40(ctx, base);
    return;
  }
  StoreBE32(base + 0x832BCCE4u, 0u);
  ctx.r3.s64 = 1;
}

// [02] sub_82B8A368 (crackdown2_recomp.116.cpp:21779, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_82B8A368) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B8A368(ctx, base);
    return;
  }
  const uint32_t v = ((ctx.r3.u32 & 0xFFu) == 0u) ? 0u : ((ctx.r4.u32 & 0xFFu) != 0u ? 2u : 1u);
  StoreBE32(base + 0x832BE99Cu, v);
}

// [03] sub_82B8FE60 (crackdown2_recomp.37.cpp:22536, 15 callers, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_82B8FE60) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B8FE60(ctx, base);
    return;
  }
  SetCmdParam82B8FE60(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
}

// [04] sub_82B8FE98 (crackdown2_recomp.40.cpp:20074, 5 callers, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_82B8FE98) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B8FE98(ctx, base);
    return;
  }
  ctx.r3.u64 = GetCmdParam82B8FE98(base, ctx.r3.u32, ctx.r4.u32);
}

// [05] sub_825D4F20 (crackdown2_recomp.153.cpp:8957, 21 callers, callee of sub_82668AF0)
REX_HOOK_RAW(sub_825D4F20) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_825D4F20(ctx, base);
    return;
  }
  const int32_t idx = ctx.r3.s32 >> 2;
  const int32_t word_idx = idx >> 5;
  const uint32_t mask_va = 0x832BD534u + ((static_cast<uint32_t>(word_idx) << 2) & 0xFFFFFFFCu);
  const uint32_t val_va = 0x832BD3A0u + ((static_cast<uint32_t>(idx) << 2) & 0xFFFFFFFCu);
  const uint32_t bit = PpcShl32(1u, static_cast<uint32_t>(idx) & 0x1Fu);
  StoreBE32(base + mask_va, LoadBE32(base + mask_va) | bit);
  StoreBE32(base + val_va, ctx.r4.u32);
}

// [06] sub_82D1D018 (crackdown2_recomp.111.cpp:25916, callee of sub_82D07280)
REX_HOOK_RAW(sub_82D1D018) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D1D018(ctx, base);
    return;
  }
  const uint32_t begin = LoadBE32(base + ctx.r3.u32 + 16u);
  const uint32_t end = LoadBE32(base + ctx.r3.u32 + 20u);
  for (uint32_t p = begin; p != end; p += 24u) {
    const uint32_t obj = LoadBE32(base + p + 8u);
    if (obj != 0u && LoadBE16(base + obj + 24u) != 0u) {
      ctx.r3.s64 = 1;
      return;
    }
  }
  ctx.r3.s64 = 0;
}

// [07] sub_82CD9FE0 (crackdown2_recomp.243.cpp:25112, 13 callers, callee of sub_82D04478)
REX_HOOK_RAW(sub_82CD9FE0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82CD9FE0(ctx, base);
    return;
  }
  const uint32_t curve_va = ctx.r3.u32;
  const uint32_t tbl_va = LoadBE32(base + curve_va + 4u);
  const double d = static_cast<double>(
      static_cast<float>(ctx.f1.f64 - static_cast<double>(LoadBEF32(base + curve_va + 16u))));
  const float u = static_cast<float>(d * static_cast<double>(LoadBEF32(base + curve_va + 24u)));
  const uint32_t idx = static_cast<uint32_t>(Fctidz(static_cast<double>(u)));
  const float idx_f = static_cast<float>(static_cast<double>(static_cast<int64_t>(idx)));
  const uint32_t elem_va = tbl_va + (idx << 2);
  const double v0 = static_cast<double>(LoadBEF32(base + elem_va));
  const double v1 = static_cast<double>(LoadBEF32(base + elem_va + 4u));
  const double dv = static_cast<double>(static_cast<float>(v1 - v0));
  const double frac = static_cast<double>(static_cast<float>(static_cast<double>(u) - static_cast<double>(idx_f)));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(std::fma(frac, dv, v0)));
}

// [08] sub_82CDA2D0 (crackdown2_recomp.214.cpp:26679, 20 callers, callee of sub_82D04478)
REX_HOOK_RAW(sub_82CDA2D0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82CDA2D0(ctx, base);
    return;
  }
  const uint32_t curve_va = ctx.r3.u32;
  const double x = ctx.f1.f64;
  const uint32_t tbl_va = LoadBE32(base + curve_va + 4u);
  const double hi = static_cast<double>(LoadBEF32(base + curve_va + 12u));
  if (!(x < hi)) {
    const uint32_t cnt = LoadBE32(base + curve_va + 20u);
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + tbl_va + (cnt << 2) - 4u));
    return;
  }
  const double lo = static_cast<double>(LoadBEF32(base + curve_va + 16u));
  if (!(x > lo)) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + tbl_va));
    return;
  }
  const double d = static_cast<double>(static_cast<float>(x - lo));
  const float u = static_cast<float>(d * static_cast<double>(LoadBEF32(base + curve_va + 24u)));
  const uint32_t idx = static_cast<uint32_t>(Fctidz(static_cast<double>(u)));
  const float idx_f = static_cast<float>(static_cast<double>(static_cast<int64_t>(idx)));
  const uint32_t elem_va = tbl_va + (idx << 2);
  const double v0 = static_cast<double>(LoadBEF32(base + elem_va));
  const double v1 = static_cast<double>(LoadBEF32(base + elem_va + 4u));
  const double dv = static_cast<double>(static_cast<float>(v1 - v0));
  const double frac = static_cast<double>(static_cast<float>(static_cast<double>(u) - static_cast<double>(idx_f)));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(std::fma(frac, dv, v0)));
}

// [09] sub_82CDAF60 (crackdown2_recomp.116.cpp:24937, 2 callers, callee of sub_82D07280)
REX_HOOK_RAW(sub_82CDAF60) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82CDAF60(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 52u);
  if (obj != 0u) {
    const int16_t cmd = static_cast<int16_t>(ctx.r4.u16);
    const double val = static_cast<double>(LoadBEF32(base + ctx.r5.u32));
    if (cmd == 13 || cmd == 14) {
      const uint32_t saved_r1 = ctx.r1.u32;
      const uint64_t saved_lr = ctx.lr;
      ctx.r1.u32 = saved_r1 - 96u;
      ctx.r3.u64 = obj;
      ctx.f1.f64 = val;
      if (cmd == 13) {
        sub_82D0F510(ctx, base);
      } else {
        sub_82D0F520(ctx, base);
      }
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
    }
  }
  ctx.r3.s64 = 1;
}

// [10] sub_82B908F8 (crackdown2_recomp.67.cpp:22547, 3 callers, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_82B908F8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B908F8(ctx, base);
    return;
  }
  const uint32_t cmd_va = ctx.r3.u32;
  const uint32_t src_va = ctx.r4.u32;
  const uint32_t mode = ctx.r5.u32;
  const uint32_t is_copy = ctx.r6.u32;
  const uint32_t hdr = (LoadBE32(base + cmd_va) & 0x0FFFFFFFu) | ((mode & 0xFu) << 28);
  StoreBE32(base + cmd_va, hdr);
  const uint32_t dst_va = cmd_va + 32u;
  if ((hdr & 0x800u) != 0u) {
    if (is_copy == 0u) StoreBE32(base + dst_va, src_va);
  } else if (is_copy != 0u) {
    std::memmove(base + (dst_va & ~0xFu), base + (src_va & ~0xFu), 64u);
  }
}

// [11] sub_82CBCB20 (crackdown2_recomp.178.cpp:24788, 422 callers, callee of sub_82D07280)
REX_HOOK_RAW(sub_82CBCB20) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82CBCB20(ctx, base);
    return;
  }
  const uint32_t ptr = ctx.r4.u32;
  if (ptr != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    const uint32_t pool = LoadBE32(base + 0x832E1238u) + ctx.r3.u32 * 80u;
    const uint32_t cs = pool + 36u;
    ctx.r1.u32 = saved_r1 - 112u;
    ctx.r3.u64 = cs;
    __imp__RtlEnterCriticalSection(ctx, base);
    ctx.r3.u64 = ptr;
    sub_82CBDD90(ctx, base);
    const uint32_t sz = ctx.r3.u32 + 8u;
    StoreBE32(base + pool + 72u, LoadBE32(base + pool + 72u) - sz);
    ctx.r3.u64 = LoadBE32(base + pool + 64u);
    ctx.r4.u64 = ptr;
    sub_82CBDFF0(ctx, base);
    ctx.r3.u64 = cs;
    __imp__RtlLeaveCriticalSection(ctx, base);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  }
  ctx.r3.s64 = 1;
}

// [12] sub_82D1D698 (crackdown2_recomp.143.cpp:27855, callee of sub_82D07280)
REX_HOOK_RAW(sub_82D1D698) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D1D698(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t frame_r1 = saved_r1 - 144u;
  const uint32_t obj = ctx.r3.u32;
  const uint32_t arg_r5 = ctx.r5.u32;
  const uint32_t arg_r8 = ctx.r8.u32;
  const uint32_t batch = ctx.r9.u32;
  const double in_f1 = ctx.f1.f64;

  StoreBE32(base + frame_r1 + 80u, arg_r5);
  StoreBE32(base + frame_r1 + 84u, arg_r8);
  base[frame_r1 + 88u] = 0u;

  ctx.r1.u32 = frame_r1;
  ctx.r3.u64 = LoadBE32(base + 0x832E12B8u);
  ctx.r5.u64 = arg_r8;
  sub_82D064A0(ctx, base);

  StoreBEF32(base + frame_r1 + 96u, static_cast<float>(in_f1 - ctx.f1.f64));
  StoreBE32(base + frame_r1 + 92u, batch);
  ctx.r3.u64 = obj;
  ctx.r4.u64 = frame_r1 + 80u;
  sub_82D1CFB0(ctx, base);

  ctx.r3.s64 = 1;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [13] sub_8276D220 (crackdown2_recomp.38.cpp:12917, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_8276D220) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8276D220(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  if (idx == LoadBE32(base + 0x83097AECu)) return;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t dev_va = LoadBE32(base + 0x832BCBB8u + 4u);
  ctx.r1.u32 = saved_r1 - 112u;
  sub_8266D0B8(ctx, base);
  const uint32_t p = ctx.r3.u32;
  uint32_t tbl = 0u;
  if (LoadBE32(base + p + 8u) != 0u) {
    tbl = LoadBE32(base + LoadBE32(base + LoadBE32(base + p + 4u) + 4u) + 8u);
  }
  ctx.r3.u64 = dev_va;
  ctx.r4.s64 = 108;
  ctx.r5.u64 = tbl + idx * 208u + 4416u;
  ctx.r6.s64 = 13;
  ctx.r7.u64 = 0x1E00000000ULL;
  sub_8291D338(ctx, base);
  StoreBE32(base + 0x83097AECu, idx);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [14] sub_82B8A8B0 (crackdown2_recomp.136.cpp:23478, 4 callers)
REX_HOOK_RAW(sub_82B8A8B0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B8A8B0(ctx, base);
    return;
  }
  const uint32_t new_ptr = ctx.r3.u32;
  const uint32_t prev = LoadBE32(base + 0x832BD6ACu);
  StoreBE32(base + 0x832BD7F4u, LoadBE32(base + 0x832BD7F4u) | 256u);
  StoreBE32(base + 0x832BD6B0u, LoadBE32(base + prev));
  std::memset(base + 0x832BD800u, 0, 128u);
  const uint32_t cnt = (LoadBE32(base + 0x832C1C10u) + 31u) >> 5;
  if (cnt != 0u) {
    std::memset(base + 0x832BD800u, 0xFF, cnt * 4u);
  }
  StoreBE32(base + 0x832BD6ACu, new_ptr);
  StoreBE32(base + 0x83080704u, 0xFFFFFFFFu);
  StoreBE32(base + 0x83080700u, 0xFFFFFFFFu);
  StoreBE32(base + 0x832BD6B4u, LoadBE32(base + new_ptr + 16u));
}

// [15] sub_826678A0 (crackdown2_recomp.107.cpp:10833, 2 callers, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_826678A0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_826678A0(ctx, base);
    return;
  }
  const uint32_t end_va = LoadBE32(base + ctx.r3.u32 + 8u);
  const uint32_t new_tex = ctx.r4.u32;
  uint32_t cur = (ctx.r3.u32 + 127u) & ~0xFu;
  for (;;) {
    const uint32_t hdr = LoadBE32(base + cur);
    const uint32_t ext_va = (hdr & 0x200000u) ? (cur + LoadBE32(base + cur + 28u)) : 0u;
    const uint32_t old_tex = LoadBE32(base + ext_va + 20u);
    if (LoadBE32(base + old_tex + 36u) == LoadBE32(base + new_tex + 36u)) {
      StoreBE32(base + ext_va + 20u, new_tex);
      StoreBE32(base + ext_va + 4u, LoadBE32(base + new_tex + 36u));
    }
    uint32_t next = cur + LoadBE32(base + cur + 28u);
    if ((LoadBE32(base + cur) & 0x200000u) != 0u) {
      next += LoadBE16(base + next);
    }
    if (next >= end_va) return;
    cur = (next + 15u) & ~0xFu;
  }
}

// [16] sub_82D050C8 (crackdown2_recomp.167.cpp:27535, 11 callers, callee of sub_82D07280)
REX_HOOK_RAW(sub_82D050C8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D050C8(ctx, base);
    return;
  }
  const uint32_t vec_va = ctx.r3.u32;
  const uint32_t target = ctx.r4.u32;
  const uint32_t out_found = ctx.r5.u32;
  const uint32_t begin = LoadBE32(base + vec_va);
  const uint32_t end = LoadBE32(base + vec_va + 4u);
  int32_t lo = 0;
  int32_t hi = (static_cast<int32_t>(end - begin) >> 3) - 1;
  while (lo <= hi) {
    const int32_t mid = lo + ((hi - lo) / 2);
    const uint32_t off = (static_cast<uint32_t>(mid) << 3) & 0xFFFFFFF8u;
    const uint32_t key = LoadBE32(base + begin + off);
    if (key > target) {
      hi = mid - 1;
    } else if (key < target) {
      lo = mid + 1;
    } else {
      base[out_found] = 1u;
      ctx.r3.u64 = LoadBE32(base + vec_va) + off;
      return;
    }
  }
  base[out_found] = 0u;
  const uint32_t base_ptr = LoadBE32(base + vec_va);
  ctx.r3.u64 = (base_ptr != 0u) ? (base_ptr + ((static_cast<uint32_t>(lo) << 3) & 0xFFFFFFF8u)) : 0u;
}

// [17] sub_8238ABF8 (crackdown2_recomp.160.cpp:3166, 13 callers, callee of sub_82668AF0)
REX_HOOK_RAW(sub_8238ABF8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8238ABF8(ctx, base);
    return;
  }
  const uint32_t dev = ctx.r3.u32;
  const float val = std::bit_cast<float>(ctx.r4.u32);
  const float zero = LoadBEF32(base + 0x820F7680u);
  uint32_t flags = LoadBE32(base + dev + 10568u);
  const uint32_t b0 = (LoadBEF32(base + dev + 10832u) != zero || val != zero) ? 1u : 0u;
  flags = (flags & ~0x800u) | (b0 << 11);
  const uint32_t b1 = (LoadBEF32(base + dev + 10840u) != zero || val != zero) ? 1u : 0u;
  flags = (flags & ~0x1000u) | (b1 << 12);
  StoreBEF32(base + dev + 10836u, val);
  StoreBEF32(base + dev + 10844u, val);
  StoreBE32(base + dev + 10568u, flags);
  StoreBE64(base + dev + 32u, LoadBE64(base + dev + 32u) | (1ULL << 44) | (1ULL << 42));
  StoreBE64(base + dev + 16u, LoadBE64(base + dev + 16u) | 64ULL);
}

// [18] sub_8236B3B8 (crackdown2_recomp.64.cpp:3308, 4 callers, callee of sub_82668AF0)
REX_HOOK_RAW(sub_8236B3B8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8236B3B8(ctx, base);
    return;
  }
  const uint32_t dev = ctx.r3.u32;
  const float val = static_cast<float>(
      static_cast<double>(std::bit_cast<float>(ctx.r4.u32)) *
      static_cast<double>(LoadBEF32(base + 0x82160430u)));
  const float zero = LoadBEF32(base + 0x820F7680u);
  uint32_t flags = LoadBE32(base + dev + 10568u);
  const uint32_t b0 = (val != zero || LoadBEF32(base + dev + 10836u) != zero) ? 1u : 0u;
  flags = (flags & ~0x800u) | (b0 << 11);
  const uint32_t b1 = (val != zero || LoadBEF32(base + dev + 10844u) != zero) ? 1u : 0u;
  flags = (flags & ~0x1000u) | (b1 << 12);
  StoreBEF32(base + dev + 10832u, val);
  StoreBEF32(base + dev + 10840u, val);
  StoreBE32(base + dev + 10568u, flags);
  StoreBE64(base + dev + 32u, LoadBE64(base + dev + 32u) | (1ULL << 45) | (1ULL << 43));
  StoreBE64(base + dev + 16u, LoadBE64(base + dev + 16u) | 64ULL);
}

// [19] sub_82668A48 (crackdown2_recomp.74.cpp:11013, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_82668A48) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82668A48(ctx, base);
    return;
  }
  const uint32_t end_va = LoadBE32(base + ctx.r3.u32 + 8u);
  uint32_t p4 = ctx.r4.u32;
  uint32_t p5 = ctx.r5.u32;
  uint32_t p6 = ctx.r6.u32;
  uint32_t cur_raw = ctx.r3.u32 + 127u;
  for (;;) {
    const uint32_t cur = cur_raw & ~0xFu;
    if (cur != 0u && (LoadBE32(base + cur) & 0x400000u) != 0u) {
      SetCmdParam82B8FE60(base, cur, 60u, LoadBE32(base + p4));
      SetCmdParam82B8FE60(base, cur, 72u, LoadBE32(base + p5));
      SetCmdParam82B8FE60(base, cur, 76u, LoadBE32(base + p6));
      p4 += 4u;
      p5 += 4u;
      p6 += 4u;
    }
    const uint32_t hdr = LoadBE32(base + cur);
    uint32_t next = cur + LoadBE32(base + cur + 28u);
    if ((hdr & 0x200000u) != 0u) next += LoadBE16(base + next);
    if (next >= end_va) return;
    cur_raw = next + 15u;
  }
}

// [20] sub_82668970 (crackdown2_recomp.114.cpp:9907, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_82668970) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82668970(ctx, base);
    return;
  }
  const uint32_t end_va = LoadBE32(base + ctx.r3.u32 + 8u);
  uint32_t p4 = ctx.r4.u32;
  uint32_t p5 = ctx.r5.u32;
  uint32_t p6 = ctx.r6.u32;
  uint32_t cur_raw = ctx.r3.u32 + 127u;
  for (;;) {
    const uint32_t cur = cur_raw & ~0xFu;
    if (cur != 0u && (LoadBE32(base + cur) & 0x400000u) != 0u) {
      StoreBE32(base + p4, GetCmdParam82B8FE98(base, cur, 60u));
      StoreBE32(base + p5, GetCmdParam82B8FE98(base, cur, 72u));
      StoreBE32(base + p6, GetCmdParam82B8FE98(base, cur, 76u));
      SetCmdParam82B8FE60(base, cur, 60u, 1u);
      SetCmdParam82B8FE60(base, cur, 72u, 6u);
      SetCmdParam82B8FE60(base, cur, 76u, 7u);
      p4 += 4u;
      p5 += 4u;
      p6 += 4u;
    }
    const uint32_t hdr = LoadBE32(base + cur);
    uint32_t next = cur + LoadBE32(base + cur + 28u);
    if ((hdr & 0x200000u) != 0u) next += LoadBE16(base + next);
    if (next >= end_va) return;
    cur_raw = next + 15u;
  }
}

// [21] sub_822A6EA8 (crackdown2_recomp.12.cpp:1535, 2 callers, callee of sub_82668AF0)
REX_HOOK_RAW(sub_822A6EA8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_822A6EA8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t frame_id = LoadBE32(base + 0x83800CCCu);
  if (LoadBE32(base + obj + 120u) == frame_id) {
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t q = 0u;
  const uint32_t free_cnt = LoadBE32(base + 0x83800CC8u);
  if (free_cnt != 0u) {
    StoreBE32(base + 0x83800CC8u, free_cnt - 1u);
    const uint32_t head = LoadBE32(base + 0x83800CC4u);
    const uint32_t slot_va = LoadBE32(base + 0x83764B88u) + (head << 3);
    StoreBE32(base + 0x83800CC4u, (head + 1u) & 0xFFu);
    q = LoadBE32(base + slot_va + 4u);
    StoreBE32(base + slot_va, obj);
  } else {
    base[0x83800CD1u] = 1u;
  }
  if (q != 0u) {
    StoreBE32(base + obj + 120u, frame_id);
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 96u;
    ctx.r3.u64 = q;
    ctx.r4.s64 = 2;
    sub_82926130(ctx, base);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  }
  ctx.r3.u64 = q;
}

// [22] sub_8265B1C8 (crackdown2_recomp.42.cpp:10919, 2 callers)
REX_HOOK_RAW(sub_8265B1C8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8265B1C8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t p10 = LoadBE32(base + ctx.r4.u32 + 20u);
  const uint32_t sk = LoadBE32(base + obj + 96u);
  if (sk == 0u || p10 == 0u || base[p10] == 0u) return;

  const uint32_t raw_idx = LoadBE32(base + obj + 80u);
  const uint32_t clamped = (static_cast<int32_t>(raw_idx) < 0) ? 0u : raw_idx;
  const uint32_t a = LoadBE32(base + p10 + ((clamped + 271u) << 2));
  const uint32_t b = LoadBE32(base + p10 + ((clamped + 277u) << 2));
  StoreBE32(base + sk + 16u, a);
  StoreBE32(base + LoadBE32(base + obj + 96u) + 24u, b);

  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 112u;
  ctx.r3.u64 = LoadBE32(base + obj + 96u);
  sub_825F5510(ctx, base);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;

  StoreBE32(base + LoadBE32(base + obj + 96u) + 16u, 0u);
  StoreBE32(base + LoadBE32(base + obj + 96u) + 24u, 0u);
}

// [23] sub_825F8060 (crackdown2_recomp.177.cpp:9196, 2 callers)
REX_HOOK_RAW(sub_825F8060) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_825F8060(ctx, base);
    return;
  }
  if (LoadBE32(base + 0x83800F88u) == 0u) return;
  if (LoadBE32(base + 0x8373CD90u + 12u) == 0u) return;
  if (LoadBE32(base + 0x8382F170u + 484u) != 0xACED0FF0u) return;
  if (base[0x830A0559u] == 0u) return;
  if (LoadBE32(base + 0x83740D28u) == 0u) return;
  const uint32_t p = LoadBE32(base + 0x83800BC8u);
  if (p != 0u) {
    const uint32_t cur = LoadBE32(base + p + 0x367150u);
    if (cur == LoadBE32(base + p + 0x367154u)) return;
    StoreBE32(base + p + 0x367154u, cur);
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 96u;
  sub_825F8358(ctx, base);
  sub_822063C0(ctx, base);
  ctx.r3.s64 = 1;
  sub_825ED378(ctx, base);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [24] sub_82662CA0 (crackdown2_recomp.132.cpp:10333, callee of hooks_cpu_perf)
REX_HOOK_RAW(sub_82662CA0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82662CA0(ctx, base);
    return;
  }
  if (base[0x83800CD0u] == 0u) return;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t frame_r1 = saved_r1 - 144u;
  ctx.r1.u32 = frame_r1;
  while (LoadBE32(base + 0x83800CC8u) < 256u) {
    const uint32_t tail = LoadBE32(base + 0x83800CC0u);
    const uint32_t slot_va = LoadBE32(base + 0x83764B88u) + (tail << 3);
    ctx.r3.u64 = LoadBE32(base + slot_va + 4u);
    ctx.r4.u64 = frame_r1 + 80u;
    sub_821EDE10(ctx, base);
    if (ctx.r3.s32 != 0) break;
    const uint32_t obj0 = LoadBE32(base + slot_va);
    if (obj0 != 0u) {
      StoreBE32(base + obj0 + 112u, LoadBE32(base + frame_r1 + 80u));
      const uint32_t obj1 = LoadBE32(base + slot_va);
      StoreBE32(base + obj1 + 116u, LoadBE32(base + frame_r1 + 92u));
    }
    const uint32_t next_tail = (LoadBE32(base + 0x83800CC0u) + 1u) & 0xFFu;
    StoreBE32(base + 0x83800CC8u, LoadBE32(base + 0x83800CC8u) + 1u);
    StoreBE32(base + 0x83800CC0u, next_tail);
  }
  if (base[0x83800CD1u] == 0u) {
    uint32_t fc = LoadBE32(base + 0x83800CCCu) + 1u;
    if (fc == 0xFFFFFFFFu) fc = 0u;
    StoreBE32(base + 0x83800CCCu, fc);
  }
  base[0x83800CD1u] = 0u;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [25] sub_8276D8F0 (crackdown2_recomp.114.cpp:12329, callee of sub_82668AF0)
REX_HOOK_RAW(sub_8276D8F0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8276D8F0(ctx, base);
    return;
  }
  const uint8_t flag = ctx.r3.u8;
  if (flag == base[0x8380101Du]) return;
  const uint32_t dev_va = LoadBE32(base + 0x832BCBB8u + 4u);
  if (flag != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 128u;
    sub_8266D0B8(ctx, base);
    const uint32_t p = ctx.r3.u32;
    uint32_t tbl = 0u;
    if (LoadBE32(base + p + 8u) != 0u) {
      tbl = LoadBE32(base + LoadBE32(base + LoadBE32(base + p + 4u) + 4u) + 8u);
    }
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
    base[0x8380101Du] = flag;
    std::memcpy(base + dev_va + 2352u, base + ((tbl + 6608u) & ~0xFu), 16u);
  } else {
    base[0x8380101Du] = flag;
    const uint32_t zero_bits = LoadBE32(base + 0x820F7680u);
    StoreBE32(base + dev_va + 2352u, zero_bits);
    StoreBE32(base + dev_va + 2356u, zero_bits);
    StoreBE32(base + dev_va + 2360u, zero_bits);
    StoreBE32(base + dev_va + 2364u, zero_bits);
  }
  StoreBE64(base + dev_va, LoadBE64(base + dev_va) | (1ULL << 57));
}

// [26] sub_82B8A3C0 (crackdown2_recomp.160.cpp:22340, 4 callers)
REX_HOOK_RAW(sub_82B8A3C0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B8A3C0(ctx, base);
    return;
  }
  const uint32_t prev_mask = LoadBE32(base + 0x832BD700u);
  uint32_t mask = 0u;
  uint8_t max_val = 0u;
  for (uint32_t i = 0; i < 20u; ++i) {
    const uint8_t v = base[0x832BD704u + i];
    if (v != 0u) {
      if (max_val < v) max_val = v;
      mask |= PpcShl32(1u, static_cast<uint32_t>(v) + 5u);
    }
  }
  StoreBE32(base + 0x832BD700u, mask);
  base[0x832BD6ECu] = max_val;
  if (prev_mask != mask) {
    StoreBE32(base + 0x832BD7F4u, LoadBE32(base + 0x832BD7F4u) | 0x100000u);
  }
}

// [27] sub_8266F670 (crackdown2_recomp.90.cpp:9697, hot callee of sub_82668AF0)
REX_HOOK_RAW(sub_8266F670) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8266F670(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t sub_ptr = ctx.r3.u32;
  uint32_t arg4 = ctx.r4.u32;
  const uint32_t arg5 = ctx.r5.u32;
  if (arg5 == 0u) arg4 |= 0x40000000u;

  uint32_t cur = (sub_ptr + 127u) & ~0xFu;
  const uint32_t flag11 = (LoadBE32(base + cur) & 0x200000u) != 0u ? 1u : 0u;
  ctx.r1.u32 = saved_r1 - 128u;
  ctx.r3.u64 = cur;
  if ((arg4 & 0x40000000u) != 0u) {
    sub_82B91B08(ctx, base);
    cur = ctx.r3.u32;
  } else {
    ctx.r4.u64 = arg4;
    ctx.r5.u64 = arg5;
    sub_8266F268(ctx, base);
    cur = cur + LoadBE32(base + cur + 28u);
  }
  if (flag11 != 0u) {
    const uint32_t next_off = LoadBE16(base + cur) + cur;
    ctx.r3.u64 = cur;
    sub_8266E3B8(ctx, base);
    if (LoadBE32(base + sub_ptr + 4u) > 1u) {
      const uint32_t hdr = LoadBE32(base + sub_ptr);
      ctx.r3.u64 = cur;
      ctx.r4.u64 = next_off;
      ctx.r5.u64 = LoadBE32(base + sub_ptr + 8u);
      ctx.r6.u64 = arg4;
      ctx.r7.u64 = arg5;
      if ((hdr & 0x8u) != 0u) {
        sub_8266F490(ctx, base);
      } else if ((hdr & 0x10u) == 0u) {
        sub_8266F588(ctx, base);
      } else {
        sub_8266F3A8(ctx, base);
      }
      ctx.r3.u64 = sub_ptr;
      sub_8266F2D0(ctx, base);
    }
  }
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// ============================================================================
// Group B: High-caller-count CRT, math, container, hash, and engine leaves (58 functions)
// ============================================================================

// [28] sub_82D06250 (crackdown2_recomp.65.cpp:27816, 2 callers, callee of sub_82D07280)
REX_HOOK_RAW(sub_82D06250) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D06250(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t group_va = ctx.r4.u32;
  const uint32_t out_vec = ctx.r5.u32;
  ctx.r1.u32 = saved_r1 - 128u;
  const int32_t count = static_cast<int32_t>(LoadBE32(base + group_va + 16u) - LoadBE32(base + group_va + 12u)) >> 3;
  if (count != 0) {
    ctx.r3.u64 = LoadBE32(base + 0x83085B00u);
    ctx.r4.u64 = (static_cast<uint32_t>(count) << 2) & 0xFFFFFFFCu;
    sub_82CBC9F0(ctx, base);
    const uint32_t buf = ctx.r3.u32;
    StoreBE32(base + out_vec + 0u, buf);
    StoreBE32(base + out_vec + 4u, buf);
    if (buf != 0u) StoreBE32(base + out_vec + 8u, static_cast<uint32_t>(count));
  }
  const uint32_t end = LoadBE32(base + group_va + 16u);
  for (uint32_t it = LoadBE32(base + group_va + 12u); it != end; it += 8u) {
    const uint32_t val = LoadBE32(base + it);
    if (val == 0u) continue;
    const uint32_t cur_sz = static_cast<uint32_t>(
        static_cast<int32_t>(LoadBE32(base + out_vec + 4u) - LoadBE32(base + out_vec + 0u)) >> 2);
    if (cur_sz >= LoadBE32(base + out_vec + 8u)) {
      ctx.r3.u64 = out_vec;
      ctx.r4.s64 = 16;
      sub_82D08AC8(ctx, base);
      if ((ctx.r3.u32 & 0xFFu) == 0u) continue;
    }
    if (cur_sz < LoadBE32(base + out_vec + 8u)) {
      const uint32_t tail = LoadBE32(base + out_vec + 4u);
      StoreBE32(base + out_vec + 4u, tail + 4u);
      if (tail != 0u) StoreBE32(base + tail, val);
    }
  }
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [29] sub_82664E80 (crackdown2_recomp.37.cpp:10273, Wave 11 render-cluster helper)
REX_HOOK_RAW(sub_82664E80) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82664E80(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t new_val = ctx.r4.u32;
  int32_t idx = static_cast<int8_t>(base[0x83800CD3u]);
  const uint32_t slot = LoadBE32(base + obj + (static_cast<uint32_t>(idx + 22) << 2));
  if (slot != 0u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 128u;
    const uint32_t tbl_base = LoadBE32(base + 0x83800CD4u);
    const uint32_t off = LoadBE32(base + tbl_base + (static_cast<uint32_t>(idx + 6816) << 2));
    ctx.r3.u64 = LoadBE32(base + obj + 108u);
    ctx.r4.s64 = 0;
    ctx.r5.s64 = 1;
    ctx.r6.u64 = off + new_val;
    ctx.r7.u64 = slot;
    sub_82A49998(ctx, base);
    const uint32_t child = LoadBE32(base + slot + 24u) & 0xFFFFFFFCu;
    if (child != 0u) {
      ctx.r3.u64 = child;
      sub_82955A58(ctx, base);
      const uint32_t flags = LoadBE32(base + slot);
      StoreBE32(base + slot, ((ctx.r3.u32 & 0x600u) == 0u) ? (flags | 0x200000u) : (flags & ~0x200000u));
    }
    const int32_t cur_idx = static_cast<int8_t>(base[0x83800CD3u]);
    const int32_t alt_idx = static_cast<int8_t>(1 - cur_idx);
    ctx.r3.u64 = LoadBE32(base + obj + (static_cast<uint32_t>(cur_idx + 22) << 2));
    ctx.r4.u64 = LoadBE32(base + obj + (static_cast<uint32_t>(alt_idx + 22) << 2));
    sub_825260D8(ctx, base);
    base[obj + 121u] = 0u;
    idx = static_cast<int8_t>(base[0x83800CD3u]);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  }
  StoreBE32(base + obj + (static_cast<uint32_t>(idx + 24) << 2), new_val);
}

// [30] sub_82F21F60 (crackdown2_recomp.141.cpp:32945, 994 callers): scalar CRT memset
REX_HOOK_RAW(sub_82F21F60) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F21F60(ctx, base);
    return;
  }
  if (ctx.r5.u32 != 0u) {
    std::memset(base + ctx.r3.u32, static_cast<int>(ctx.r4.u32 & 0xFFu), ctx.r5.u32);
  }
}

// [31] sub_82954CA0 (crackdown2_recomp.55.cpp:18860, 478 callers): VMX/dcbzl memset
REX_HOOK_RAW(sub_82954CA0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82954CA0(ctx, base);
    return;
  }
  if (ctx.r5.u32 != 0u) {
    std::memset(base + ctx.r3.u32, static_cast<int>(ctx.r4.u32 & 0xFFu), ctx.r5.u32);
  }
}

// [32] sub_827651A8 (crackdown2_recomp.46.cpp:13150, 1,671 callers): in-place bswap32 array
REX_HOOK_RAW(sub_827651A8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_827651A8(ctx, base);
    return;
  }
  uint32_t count = ctx.r4.u32 >> 2;
  uint8_t* p = base + ctx.r3.u32;
  if (count >= 8u) {
    const __m256i mask = _mm256_setr_epi8(
        3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
        3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    while (count >= 8u) {
      const __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p));
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(p), _mm256_shuffle_epi8(v, mask));
      p += 32;
      count -= 8u;
    }
  }
  while (count-- != 0u) {
    uint32_t raw = 0;
    std::memcpy(&raw, p, 4);
    raw = _byteswap_ulong(raw);
    std::memcpy(p, &raw, 4);
    p += 4;
  }
}

// [33] sub_82F1D770 (crackdown2_recomp.191.cpp:31937, 360 callers): ASCII _stricmp
REX_HOOK_RAW(sub_82F1D770) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1D770(ctx, base);
    return;
  }
  const uint8_t* s1 = base + ctx.r3.u32;
  const uint8_t* s2 = base + ctx.r4.u32;
  for (;;) {
    uint32_t c2 = *s2++;
    uint32_t c1 = *s1++;
    int32_t diff = static_cast<int32_t>(c1 - c2);
    if (c2 == 0u) {
      ctx.r3.s64 = diff;
      return;
    }
    if (diff != 0) {
      if (c2 >= 65u && c2 <= 90u) c2 |= 32u;
      if (c1 >= 65u && c1 <= 90u) c1 |= 32u;
      diff = static_cast<int32_t>(c1 - c2);
      if (diff != 0) {
        ctx.r3.s64 = diff;
        return;
      }
    }
  }
}

// [34] sub_82B990F0 (crackdown2_recomp.197.cpp:23732, 315 callers): copy cstr without NUL
REX_HOOK_RAW(sub_82B990F0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B990F0(ctx, base);
    return;
  }
  uint32_t dst_va = ctx.r3.u32;
  const uint32_t diff = ctx.r4.u32 - dst_va;
  for (;;) {
    const uint8_t c = base[dst_va + diff];
    if (c == 0u) break;
    base[dst_va++] = c;
  }
  ctx.r3.u64 = dst_va;
}

// [35] sub_82F18020 (crackdown2_recomp.76.cpp:31919, 115 callers): BE UTF-16 wcslen
REX_HOOK_RAW(sub_82F18020) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F18020(ctx, base);
    return;
  }
  const uint8_t* p = base + ctx.r3.u32;
  uint32_t len = 0u;
  while (p[0] != 0u || p[1] != 0u) {
    p += 2;
    ++len;
  }
  ctx.r3.u64 = len;
}

// [36] sub_82F1B8D0 (crackdown2_recomp.17.cpp:31942, 61 callers): strchr (full i32 compare)
REX_HOOK_RAW(sub_82F1B8D0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1B8D0(ctx, base);
    return;
  }
  uint32_t cur = ctx.r3.u32;
  const int32_t ch = ctx.r4.s32;
  if (ch == 0) {
    while (base[cur] != 0u) ++cur;
    ctx.r3.u64 = cur;
    return;
  }
  for (;;) {
    const uint8_t c = base[cur];
    if (c == 0u) {
      ctx.r3.s64 = 0;
      return;
    }
    if (static_cast<int32_t>(c) == ch) {
      ctx.r3.u64 = cur;
      return;
    }
    ++cur;
  }
}

// [37] sub_82F1BDA8 (crackdown2_recomp.254.cpp:30240, 47 callers): BE UTF-16 wcsncpy
REX_HOOK_RAW(sub_82F1BDA8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1BDA8(ctx, base);
    return;
  }
  uint32_t n = ctx.r5.u32;
  if (n == 0u) return;
  uint32_t dst = ctx.r3.u32;
  uint32_t src = ctx.r4.u32;
  for (;;) {
    const uint16_t ch = LoadBE16(base + src);
    src += 2u;
    StoreBE16(base + dst, ch);
    dst += 2u;
    if (ch == 0u) break;
    if (--n == 0u) return;
  }
  if (n > 1u) {
    std::memset(base + dst, 0, static_cast<size_t>(n - 1u) * 2u);
  }
}

// [38] sub_82F18A08 (crackdown2_recomp.126.cpp:31180, 47 callers): strncpy
REX_HOOK_RAW(sub_82F18A08) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F18A08(ctx, base);
    return;
  }
  uint32_t n = ctx.r5.u32;
  if (n == 0u) return;
  uint32_t dst = ctx.r3.u32;
  uint32_t src = ctx.r4.u32;
  for (;;) {
    const uint8_t ch = base[src++];
    base[dst++] = ch;
    if (ch == 0u) break;
    if (--n == 0u) return;
  }
  if (n > 1u) {
    std::memset(base + dst, 0, n - 1u);
  }
}

// [39] sub_82F1CB90 (crackdown2_recomp.142.cpp:32835, 30 callers): ASCII tolower
REX_HOOK_RAW(sub_82F1CB90) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1CB90(ctx, base);
    return;
  }
  const int32_t c = ctx.r3.s32;
  if (c >= 65 && c <= 90) {
    ctx.r3.s64 = static_cast<int64_t>(c) + 32;
  }
}

// [40] sub_82F1B850 (crackdown2_recomp.253.cpp:28097, 77 callers): CRT _pctype & 4 (isdigit)
REX_HOOK_RAW(sub_82F1B850) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1B850(ctx, base);
    return;
  }
  const uint32_t tbl = LoadBE32(base + 0x8308D1A8u);
  const uint32_t off = (ctx.r3.u32 << 1) & 0xFFFFFFFEu;
  ctx.r3.u64 = LoadBE16(base + tbl + off) & 4u;
}

// [41] sub_82F1BC20 (crackdown2_recomp.229.cpp:30516, 27 callers): IEEE-754 isfinite(double)
REX_HOOK_RAW(sub_82F1BC20) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1BC20(ctx, base);
    return;
  }
  const uint16_t hi16 = static_cast<uint16_t>(std::bit_cast<uint64_t>(ctx.f1.f64) >> 48);
  ctx.r3.u64 = ((hi16 & 0x7FF0u) != 0x7FF0u) ? 1u : 0u;
}

// [42] sub_82F17E40 (crackdown2_recomp.133.cpp:31311, 202 callers): CRT floor(double)
REX_HOOK_RAW(sub_82F17E40) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F17E40(ctx, base);
    return;
  }
  const double x = ctx.f1.f64;
  const double ax = std::bit_cast<double>(std::bit_cast<uint64_t>(x) & ~0x8000000000000000ULL);
  const double one = LoadBEF64(base + 0x82023958u);
  const double max_v = LoadBEF64(base + 0x82004AA0u);
  const double td = static_cast<double>(Fctidz(x));
  const double f13 = ((x - td) >= 0.0) ? td : (td - one);
  const double f0 = ((max_v - ax) >= 0.0) ? f13 : x;
  ctx.f1.f64 = ((-ax) >= 0.0) ? x : f0;
}

// [43] sub_82F17FE0 (crackdown2_recomp.73.cpp:32400, 53 callers): CRT ceil(double)
REX_HOOK_RAW(sub_82F17FE0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F17FE0(ctx, base);
    return;
  }
  const double x = ctx.f1.f64;
  const double ax = std::bit_cast<double>(std::bit_cast<uint64_t>(x) & ~0x8000000000000000ULL);
  const double one = LoadBEF64(base + 0x82023958u);
  const double max_v = LoadBEF64(base + 0x82004AA0u);
  const double td = static_cast<double>(Fctidz(x));
  const double f13 = ((td - x) >= 0.0) ? td : (td + one);
  const double f0 = ((max_v - ax) >= 0.0) ? f13 : x;
  ctx.f1.f64 = ((-ax) >= 0.0) ? x : f0;
}

// [44] sub_822047D0 (crackdown2_recomp.27.cpp:160, 3,203 callers): trig poly helper (cos-like)
REX_HOOK_RAW(sub_822047D0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_822047D0(ctx, base);
    return;
  }
  const double ax = std::bit_cast<double>(std::bit_cast<uint64_t>(ctx.f1.f64) & ~0x8000000000000000ULL);
  double f12 = 0.0;
  uint32_t tbl = 0u;
  const double res = EvalPoly822047D0(base, ax, f12, tbl);
  if (ax == static_cast<double>(LoadBEF32(base + tbl + 24u))) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + tbl + 28u));
    return;
  }
  const double limit = LoadBEF64(base + tbl + 16u);
  const double fallback = LoadBEF64(base + 0x8308D000u);
  ctx.f1.f64 = ((f12 - limit) >= 0.0) ? fallback : res;
}

// [45] sub_82F17A40 (crackdown2_recomp.120.cpp:31233, 150 callers): trig poly helper (sin-like)
REX_HOOK_RAW(sub_82F17A40) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F17A40(ctx, base);
    return;
  }
  constexpr uint32_t kTbl = 0x8308C870u;
  const double x = ctx.f1.f64;
  const uint64_t ax_bits = std::bit_cast<uint64_t>(x) & ~0x8000000000000000ULL;
  const double ax = std::bit_cast<double>(ax_bits);
  const double one = LoadBEF64(base + 0x82023958u);
  const double inv_pi_2 = LoadBEF64(base + kTbl + 8u);
  const double sgn_neg = static_cast<double>(LoadBEF32(base + kTbl + 32u));
  const double sgn_pos = static_cast<double>(LoadBEF32(base + kTbl + 28u));
  const double sgn = (x >= 0.0) ? sgn_pos : sgn_neg;
  const double hi_pi = LoadBEF64(base + kTbl + 40u);
  const double lo_pi = LoadBEF64(base + kTbl + 48u);
  const double p7 = LoadBEF64(base + kTbl + 112u);
  const double p6 = LoadBEF64(base + kTbl + 104u);
  const double p5 = LoadBEF64(base + kTbl + 96u);
  const double p4 = LoadBEF64(base + kTbl + 88u);
  const double p3 = LoadBEF64(base + kTbl + 80u);
  const double p2 = LoadBEF64(base + kTbl + 72u);
  const double p1 = LoadBEF64(base + kTbl + 64u);
  const double p0 = LoadBEF64(base + kTbl + 56u);

  const double n = static_cast<double>(Fctid(inv_pi_2 * ax));
  const int64_t n_int = Fctidz(n);
  double r = -std::fma(hi_pi, n, -ax);
  r = -std::fma(lo_pi, n, -r);
  const double r2 = r * r;
  double p = std::fma(p7, r2, p6);
  p = std::fma(p, r2, p5);
  p = std::fma(p, r2, p4);
  p = std::fma(p, r2, p3);
  p = std::fma(p, r2, p2);
  p = std::fma(p, r2, p1);
  p = std::fma(p, r2, p0);
  p = std::fma(p, r2, one);
  double res = p * r;
  if ((static_cast<uint64_t>(n_int) & 1ULL) != 0ULL) {
    res = std::bit_cast<double>(std::bit_cast<uint64_t>(res) ^ 0x8000000000000000ULL);
  }
  const double signed_res = res * sgn;
  if (ax_bits != 0ULL) {
    const double limit = LoadBEF64(base + kTbl + 16u);
    const double fallback = LoadBEF64(base + 0x8308D000u);
    ctx.f1.f64 = ((ax - limit) >= 0.0) ? fallback : signed_res;
  }
}

// [46] sub_82BE1EB8 (crackdown2_recomp.127.cpp:23528, 1,036 callers): quat -> 3x3 mat4x3
REX_HOOK_RAW(sub_82BE1EB8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82BE1EB8(ctx, base);
    return;
  }
  const uint32_t out_va = ctx.r3.u32;
  const uint32_t q_va = ctx.r4.u32;
  const float qx = LoadBEF32(base + q_va + 0u);
  const float qy = LoadBEF32(base + q_va + 4u);
  const float qz = LoadBEF32(base + q_va + 8u);
  const float qw = LoadBEF32(base + q_va + 12u);
  const float zero = LoadBEF32(base + 0x8211499Cu);
  const float two = LoadBEF32(base + 0x820008C8u);
  const float one = LoadBEF32(base + 0x8208E84Cu);

  const float tx = qx * two;
  const float ty = qy * two;
  const float tz = qz * two;
  const float xx = qx * tx;
  const float yy = qy * ty;
  const float zz = qz * tz;
  const float yz = qy * tz;
  const float wx = qw * tx;
  const float xy = qx * ty;
  const float xz = qx * tz;
  const float wy = qw * ty;
  const float wz = qw * tz;

  uint8_t* r0 = base + (out_va & ~0xFu);
  uint8_t* r1 = base + ((out_va + 16u) & ~0xFu);
  uint8_t* r2 = base + ((out_va + 32u) & ~0xFu);
  StoreBEF32(r0 + 0u, one - (zz + yy));
  StoreBEF32(r0 + 4u, wz + xy);
  StoreBEF32(r0 + 8u, xz - wy);
  StoreBEF32(r0 + 12u, zero);
  StoreBEF32(r1 + 0u, xy - wz);
  StoreBEF32(r1 + 4u, one - (zz + xx));
  StoreBEF32(r1 + 8u, wx + yz);
  StoreBEF32(r1 + 12u, zero);
  StoreBEF32(r2 + 0u, wy + xz);
  StoreBEF32(r2 + 4u, yz - wx);
  StoreBEF32(r2 + 8u, one - (yy + xx));
  StoreBEF32(r2 + 12u, zero);
}

// [47] sub_823CDD98 (crackdown2_recomp.243.cpp:3676, 368 callers): 64-byte row-wise copy
REX_HOOK_RAW(sub_823CDD98) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_823CDD98(ctx, base);
    return;
  }
  const uint8_t* src = base + ctx.r4.u32;
  uint8_t* dst = base + ctx.r3.u32;
  std::memmove(dst, src, 16u);
  uint8_t tmp[16];
  std::memcpy(tmp, src + 16, 16u);
  std::memcpy(dst + 16, tmp, 16u);
  std::memcpy(tmp, src + 32, 16u);
  std::memcpy(dst + 32, tmp, 16u);
  std::memcpy(tmp, src + 48, 16u);
  std::memcpy(dst + 48, tmp, 16u);
}

// [48] sub_82D98D70 (crackdown2_recomp.201.cpp:25934, 611 callers): non-atomic Release()
REX_HOOK_RAW(sub_82D98D70) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D98D70(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t ref = LoadBE32(base + obj + 4u) - 1u;
  StoreBE32(base + obj + 4u, ref);
  if (LoadBE32(base + obj + 4u) == 0u) {
    const uint32_t vtbl = LoadBE32(base + obj);
    ctx.r4.s64 = 1;
    ctx.ctr.u64 = LoadBE32(base + vtbl);
    REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
  }
}

// [49] sub_82DB3EB8 (crackdown2_recomp.227.cpp:27609, 499 callers): paged deque lookup (stride 16)
REX_HOOK_RAW(sub_82DB3EB8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82DB3EB8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t meta = LoadBE32(base + obj + 24u);
  const uint32_t n_chunks = LoadBE32(base + meta + 28u) - 1u;
  const uint32_t span = LoadBE32(base + meta + 8u) - LoadBE32(base + meta + 12u);
  const uint32_t max_idx = (n_chunks << 5) + static_cast<uint32_t>(static_cast<int32_t>(span) >> 4);
  const uint32_t idx = LoadBE32(base + obj + 32u) - ctx.r4.u32;
  if (idx > max_idx) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t tbl = LoadBE32(base + meta + 24u);
  const uint32_t chunk = LoadBE32(base + tbl + ((idx >> 3) & 0x1FFFFFFCu));
  ctx.r3.u64 = chunk + ((idx << 4) & 0x1F0u);
}

// [50] sub_82BA45A8 (crackdown2_recomp.27.cpp:25175, 483 callers): Havok small-block pool free
REX_HOOK_RAW(sub_82BA45A8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82BA45A8(ctx, base);
    return;
  }
  const uint32_t pool = ctx.r3.u32;
  const uint32_t ptr = ctx.r4.u32;
  const int32_t sz = ctx.r5.s32;
  const int32_t cap = static_cast<int32_t>(LoadBE32(base + pool + 48u));
  if (sz > 8192 || cap == 0) {
    const uint32_t alloc = LoadBE32(base + pool + 16u);
    const uint32_t vtbl = LoadBE32(base + alloc);
    ctx.r3.u64 = alloc;
    ctx.ctr.u64 = LoadBE32(base + vtbl + 20u);
    REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
  }
  int32_t cls = 0;
  if (sz <= 512) {
    cls = static_cast<int8_t>(base[pool + static_cast<uint32_t>(sz) + 256u]);
  } else {
    const int32_t bucket = (sz - 1) >> 10;
    cls = static_cast<int32_t>(LoadBE32(base + pool + ((static_cast<uint32_t>(bucket + 193) << 2) & 0xFFFFFFFCu)));
  }
  const uint32_t cnt_va = pool + ((static_cast<uint32_t>(cls + 30) << 2) & 0xFFFFFFFCu);
  const int32_t cnt = static_cast<int32_t>(LoadBE32(base + cnt_va));
  if (cnt < cap) {
    const uint32_t head_va = pool + ((static_cast<uint32_t>(cls + 13) << 2) & 0xFFFFFFFCu);
    StoreBE32(base + cnt_va, static_cast<uint32_t>(cnt + 1));
    StoreBE32(base + ptr, LoadBE32(base + head_va));
    StoreBE32(base + head_va, ptr);
    return;
  }
  const uint32_t alloc = LoadBE32(base + pool + 16u);
  const uint32_t vtbl = LoadBE32(base + alloc);
  ctx.r3.u64 = alloc;
  ctx.r5.s64 = cls;
  ctx.ctr.u64 = LoadBE32(base + vtbl + 28u);
  REX_TAIL_INDIRECT_FUNC(ctx.ctr.u32);
}

// [51] sub_82938EC8 (crackdown2_recomp.45.cpp:18018, 397 callers): append (tag=3, float)
REX_HOOK_RAW(sub_82938EC8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82938EC8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + obj + 8u);
  StoreBEF32(base + p + 4u, static_cast<float>(ctx.f1.f64));
  StoreBE32(base + p + 0u, 3u);
  StoreBE32(base + obj + 8u, LoadBE32(base + obj + 8u) + 8u);
}

// [52] sub_82954E48 (crackdown2_recomp.47.cpp:19552, 359 callers): read global+16
REX_HOOK_RAW(sub_82954E48) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82954E48(ctx, base);
    return;
  }
  const uint32_t p = LoadBE32(base + 0x820007DCu);
  ctx.r3.u64 = LoadBE32(base + p + 16u);
}

// [53] sub_828187C8 (crackdown2_recomp.12.cpp:14914, 273 callers): bitstream read_bits
REX_HOOK_RAW(sub_828187C8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_828187C8(ctx, base);
    return;
  }
  const uint32_t st = ctx.r3.u32;
  const uint32_t nbits = ctx.r4.u32;
  const uint32_t bitpos = LoadBE32(base + st + 4u);
  const uint32_t bitoff = bitpos & 0x1Fu;
  StoreBE32(base + st + 4u, bitpos + nbits);
  const uint32_t data = LoadBE32(base + st);
  const uint32_t word_off = (bitpos >> 3) & 0x1FFFFFFCu;
  if (bitoff + nbits <= 32u) {
    const uint32_t w = LoadBE32(base + data + word_off);
    ctx.r3.u64 = PpcShr32(PpcShl32(w, (32u - bitoff) - nbits), 32u - nbits);
    return;
  }
  const uint32_t p = data + word_off;
  const uint32_t w0 = LoadBE32(base + p);
  const uint32_t w1 = LoadBE32(base + p + 4u);
  const uint32_t hi = PpcShr32(PpcShl32(w1, (64u - bitoff) - nbits), 32u - nbits);
  const uint32_t lo = PpcShr32(w0, bitoff);
  ctx.r3.u64 = hi | lo;
}

// [54] sub_8264D4C8 (crackdown2_recomp.220.cpp:10227, 170 callers): heap prev-chunk header
REX_HOOK_RAW(sub_8264D4C8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8264D4C8(ctx, base);
    return;
  }
  const uint32_t p = ctx.r3.u32;
  if (p == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t hdr = LoadBE32(base + p - 4u);
  if ((hdr & 2u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t sub = 4u;
  if ((hdr & 1u) == 0u && (LoadBE32(base + p - 8u) & 1u) == 0u) {
    sub = 8u;
  }
  ctx.r3.u64 = (hdr & 0xFFFFFFFCu) - sub;
}

// [55] sub_825780A8 (crackdown2_recomp.227.cpp:8403, 155 callers): list node unlink + dtor
REX_HOOK_RAW(sub_825780A8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_825780A8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + obj + 0u, 0x82109968u);
  const uint32_t flag = LoadBE32(base + obj + 20u);
  StoreBE32(base + obj + 8u, 0x82155680u);
  if (flag != 0u) {
    const uint32_t next0 = LoadBE32(base + obj + 16u);
    const uint32_t prev0 = LoadBE32(base + obj + 12u);
    StoreBE32(base + next0 + 4u, prev0);
    const uint32_t next1 = LoadBE32(base + obj + 16u);
    const uint32_t prev1 = LoadBE32(base + obj + 12u);
    StoreBE32(base + prev1 + 8u, next1);
  }
  StoreBE32(base + obj + 8u, 0x820F9A84u);
}

// [56] sub_822CA300 (crackdown2_recomp.79.cpp:1755, 195 callers): intrusive list find
REX_HOOK_RAW(sub_822CA300) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_822CA300(ctx, base);
    return;
  }
  const uint32_t list_va = ctx.r3.u32;
  if (LoadBE32(base + list_va + 20u) == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  uint32_t node = LoadBE32(base + list_va + 16u);
  const uint32_t sentinel = LoadBE32(base + node);
  if (node == sentinel) {
    ctx.r3.s64 = 0;
    return;
  }
  for (;;) {
    node = LoadBE32(base + node + 4u);
    const uint32_t item = LoadBE32(base + node + 8u);
    bool match = true;
    if (static_cast<int32_t>(LoadBE32(base + item + 564u)) == 3) {
      const int32_t idx = static_cast<int32_t>(LoadBE32(base + item + 60u));
      match = (idx != 255) && (LoadBE32(base + item + ((static_cast<uint32_t>(idx + 151) << 2) & 0xFFFFFFFCu)) != 0u);
    }
    if (match) {
      ctx.r3.u64 = item;
      return;
    }
    if (node == sentinel) {
      ctx.r3.s64 = 0;
      return;
    }
  }
}

// [57] sub_823D0010 (crackdown2_recomp.115.cpp:4362, 230 callers): 16-byte bswap32 copy r4+8 -> r3
REX_HOOK_RAW(sub_823D0010) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_823D0010(ctx, base);
    return;
  }
  const uint8_t* src = base + ctx.r4.u32 + 8u;
  uint8_t* dst = base + ctx.r3.u32;
  uint32_t w[4];
  std::memcpy(w, src, 16u);
  w[0] = _byteswap_ulong(w[0]);
  w[1] = _byteswap_ulong(w[1]);
  w[2] = _byteswap_ulong(w[2]);
  w[3] = _byteswap_ulong(w[3]);
  std::memcpy(dst, w, 16u);
}

// [58] sub_8245F698 (crackdown2_recomp.214.cpp:5841, 145 callers): 12-byte bswap32 copy r4+8 -> r3
REX_HOOK_RAW(sub_8245F698) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8245F698(ctx, base);
    return;
  }
  const uint8_t* src = base + ctx.r4.u32 + 8u;
  uint8_t* dst = base + ctx.r3.u32;
  uint32_t w[3];
  std::memcpy(w, src, 12u);
  w[0] = _byteswap_ulong(w[0]);
  w[1] = _byteswap_ulong(w[1]);
  w[2] = _byteswap_ulong(w[2]);
  std::memcpy(dst, w, 12u);
}

// [59] sub_828860B8 (crackdown2_recomp.131.cpp:15850, 209 callers): 128-bit key hash lookup
REX_HOOK_RAW(sub_828860B8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_828860B8(ctx, base);
    return;
  }
  const uint32_t key_va = ctx.r3.u32;
  const uint32_t k3 = LoadBE32(base + key_va + 12u);
  const uint32_t bucket = k3 & LoadBE32(base + 0x83A01C14u);
  uint32_t node = LoadBE32(base + 0x839FCC18u + bucket * 20u);
  while (node != 0u) {
    if (LoadBE32(base + node + 8u) == k3 &&
        LoadBE32(base + node + 16u) == LoadBE32(base + key_va + 0u) &&
        LoadBE32(base + node + 20u) == LoadBE32(base + key_va + 4u) &&
        LoadBE32(base + node + 24u) == LoadBE32(base + key_va + 8u) &&
        LoadBE32(base + node + 28u) == k3) {
      const uint32_t val_va = node + 32u;
      ctx.r3.u64 = (val_va != 0u) ? LoadBE32(base + val_va) : 0u;
      return;
    }
    node = LoadBE32(base + node + 4u);
  }
  ctx.r3.s64 = 0;
}

// [60] sub_82F014B0 (crackdown2_recomp.221.cpp:31502, 148 callers): zero 8-byte struct
REX_HOOK_RAW(sub_82F014B0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F014B0(ctx, base);
    return;
  }
  std::memset(base + ctx.r3.u32, 0, 8u);
}

// [61] sub_82D98D60 (crackdown2_recomp.254.cpp:26323, 137 callers): set vtbl 0x820F9D20
REX_HOOK_RAW(sub_82D98D60) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D98D60(ctx, base);
    return;
  }
  StoreBE32(base + ctx.r3.u32, 0x820F9D20u);
}

// [62] sub_82BA96B0 (crackdown2_recomp.154.cpp:23330, 209 callers): 9-word struct init
REX_HOOK_RAW(sub_82BA96B0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82BA96B0(ctx, base);
    return;
  }
  const uint32_t dst = ctx.r3.u32;
  const uint32_t sp = ctx.r1.u32;
  StoreBE32(base + dst + 0u, ctx.r4.u32);
  StoreBE32(base + dst + 4u, ctx.r5.u32);
  StoreBE32(base + dst + 8u, ctx.r6.u32);
  StoreBE32(base + dst + 12u, ctx.r8.u32);
  StoreBE32(base + dst + 16u, ctx.r9.u32);
  StoreBE32(base + dst + 20u, ctx.r10.u32);
  StoreBE32(base + dst + 24u, LoadBE32(base + sp + 84u));
  StoreBE32(base + dst + 28u, LoadBE32(base + sp + 92u));
  StoreBE32(base + dst + 32u, LoadBE32(base + sp + 100u));
}

// [63] sub_82B84958 (crackdown2_recomp.231.cpp:22630, 53 callers): FNV-1a string hash
REX_HOOK_RAW(sub_82B84958) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B84958(ctx, base);
    return;
  }
  const uint8_t* p = base + ctx.r3.u32;
  uint32_t h = ctx.r4.u32;
  while (const uint8_t c = *p++) {
    h = (h * 0x01000193u) ^ c;
  }
  ctx.r3.u64 = h;
}

// [64] sub_82B852E8 (crackdown2_recomp.2.cpp:22017, 26 callers): 2-level paged array lookup
REX_HOOK_RAW(sub_82B852E8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B852E8(ctx, base);
    return;
  }
  const uint32_t obj = LoadBE32(base + ctx.r3.u32 + 60u);
  const uint32_t id = ctx.r4.u32;
  const uint32_t page_tbl = LoadBE32(base + obj + 8u);
  const uint32_t page = LoadBE32(base + page_tbl + ((id >> 20) & 0xFFCu));
  const uint32_t entry_off = ((id & 0x3FFFFFu) * 5u) << 2;
  ctx.r3.u64 = LoadBE32(base + page + entry_off);
}

// [65] sub_82B8CBA8 (crackdown2_recomp.29.cpp:21696, 41 callers): copy 64 bytes from 0x832BEAE0
REX_HOOK_RAW(sub_82B8CBA8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B8CBA8(ctx, base);
    return;
  }
  std::memmove(base + ctx.r3.u32, base + 0x832BEAE0u, 64u);
}

// [66] sub_82B97950 (crackdown2_recomp.251.cpp:23614, 34 callers): D3D state slot setter A
REX_HOOK_RAW(sub_82B97950) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B97950(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t sp = ctx.r1.u32;
  const uint32_t arg_r9 = ctx.r9.u32;
  const uint32_t arg_r10 = ctx.r10.u32;
  const uint32_t ext = LoadBE32(base + sp + 92u);
  const uint32_t slot_va = 0x832CAFE8u + ((idx << 4) & 0xFFFFFFF0u);
  StoreBE32(base + slot_va + 0u, ctx.r4.u32);
  StoreBE32(base + slot_va + 4u, ctx.r5.u32);
  StoreBE32(base + slot_va + 8u, arg_r9);
  StoreBE32(base + slot_va + 12u, arg_r10);
  base[0x832CBFE8u + idx] = ctx.r6.u8;
  const uint32_t idx4 = (idx << 2) & 0xFFFFFFFCu;
  if (ext != 0u) {
    StoreBE32(base + 0x832CC0E8u + idx4, ext);
    StoreBE32(base + 0x832CC4E8u + idx4, LoadBE32(base + sp + 84u));
  } else {
    StoreBE32(base + 0x832CC0E8u + idx4, 0u);
    StoreBE32(base + 0x832CC4E8u + idx4, 0u);
  }
  base[0x832CAEE8u + idx] = ctx.r7.u8;
  base[0x832CADE8u + idx] = ctx.r8.u8;
}

// [67] sub_82B963F0 (crackdown2_recomp.37.cpp:22655, 20 callers): D3D state slot setter B
REX_HOOK_RAW(sub_82B963F0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82B963F0(ctx, base);
    return;
  }
  const uint32_t idx = ctx.r3.u32;
  const uint32_t ext = LoadBE32(base + ctx.r1.u32 + 84u);
  const uint32_t slot_va = 0x832C94E8u + ((idx << 4) & 0xFFFFFFF0u);
  StoreBE32(base + slot_va + 0u, ctx.r4.u32);
  StoreBE32(base + slot_va + 4u, ctx.r5.u32);
  StoreBE32(base + slot_va + 8u, ctx.r8.u32);
  StoreBE32(base + slot_va + 12u, ctx.r9.u32);
  base[0x832CA4E8u + idx] = ctx.r6.u8;
  base[0x832C93E8u + idx] = ctx.r7.u8;
  const uint32_t idx4 = (idx << 2) & 0xFFFFFFFCu;
  if (ext != 0u) {
    StoreBE32(base + 0x832CA5E8u + idx4, ext);
    StoreBE32(base + 0x832CA9E8u + idx4, ctx.r10.u32);
  } else {
    StoreBE32(base + 0x832CA5E8u + idx4, 0u);
    StoreBE32(base + 0x832CA9E8u + idx4, 0u);
  }
}

// [68] sub_82D0C7F0 (crackdown2_recomp.45.cpp:27189, 31 callers): clamped LUT lerp curve
REX_HOOK_RAW(sub_82D0C7F0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82D0C7F0(ctx, base);
    return;
  }
  const double x = ctx.f1.f64;
  if (!(x > static_cast<double>(LoadBEF32(base + 0x820878F4u)))) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8211499Cu));
    return;
  }
  if (!(x < static_cast<double>(LoadBEF32(base + 0x8211499Cu)))) {
    ctx.f1.f64 = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
    return;
  }
  const float u = static_cast<float>(x + static_cast<double>(LoadBEF32(base + 0x82086C44u)));
  const uint32_t idx = static_cast<uint32_t>(Fctidz(static_cast<double>(u)));
  const float idx_f = static_cast<float>(static_cast<double>(static_cast<int64_t>(idx)));
  const uint32_t off = idx << 2;
  const double v0 = static_cast<double>(LoadBEF32(base + 0x82096928u + off));
  const double v1 = static_cast<double>(LoadBEF32(base + 0x8209692Cu + off));
  const double one = static_cast<double>(LoadBEF32(base + 0x8208E84Cu));
  const double frac = static_cast<double>(static_cast<float>(static_cast<double>(u) - static_cast<double>(idx_f)));
  const double inv = static_cast<double>(static_cast<float>(one - frac));
  const double t1 = static_cast<double>(static_cast<float>(v1 * frac));
  ctx.f1.f64 = static_cast<double>(static_cast<float>(std::fma(v0, inv, t1)));
}

// [69] sub_8266CE08 (crackdown2_recomp.75.cpp:11483, 14 callers): LOD bitmask fallback selector
REX_HOOK_RAW(sub_8266CE08) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8266CE08(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const int32_t start_lod = ctx.r4.s32;
  const uint32_t slot_off = LoadBE32(base + 0x8309CF28u) * 800u;
  const uint8_t mask = base[obj + slot_off + 202u];

  int32_t lod = start_lod;
  do {
    const uint32_t b = static_cast<uint32_t>(lod) & 0xFFu;
    if (b < 4u && (mask & PpcShl32(1u, b)) != 0u) {
      ctx.r3.s64 = lod;
      return;
    }
    --lod;
  } while (lod >= 0);

  for (int32_t up = start_lod; up < 3; ++up) {
    const uint32_t b = static_cast<uint32_t>(up) & 0xFFu;
    if (b < 4u && (mask & PpcShl32(1u, b)) != 0u) {
      ctx.r3.s64 = up;
      return;
    }
  }
  ctx.r3.s64 = -1;
}

// [70] sub_822E7B78 (crackdown2_recomp.220.cpp:1690, 39 callers): entity state == 3 check A
REX_HOOK_RAW(sub_822E7B78) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_822E7B78(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t p0 = ResolveEntity2E7(base, obj, LoadBE32(base + obj + 1468u));
  if (p0 == 0u || p0 - 28u == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t p1 = ResolveEntity2E7(base, obj, LoadBE32(base + obj + 1468u));
  const uint32_t ent = (p1 != 0u) ? (p1 - 28u) : 0u;
  ctx.r3.u64 = (static_cast<int32_t>(LoadBE32(base + ent + 2016u)) == 3) ? 1u : 0u;
}

// [71] sub_822E7F60 (crackdown2_recomp.9.cpp:1781, 28 callers): entity state == 3 check B
REX_HOOK_RAW(sub_822E7F60) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_822E7F60(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t p0 = LoadBE32(base + obj + 1452u);
  if (p0 == 0u || p0 - 28u == 0u) {
    ctx.r3.s64 = 0;
    return;
  }
  const uint32_t p1 = LoadBE32(base + obj + 1452u);
  const uint32_t ent = (p1 != 0u) ? (p1 - 28u) : 0u;
  ctx.r3.u64 = (static_cast<int32_t>(LoadBE32(base + ent + 2016u)) == 3) ? 1u : 0u;
}

// [72] sub_825FEAC0 (crackdown2_recomp.154.cpp:9357, 22 callers): slot array filtered search
REX_HOOK_RAW(sub_825FEAC0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_825FEAC0(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t match = ctx.r4.u32 & 0xFFu;
  const uint32_t count = base[obj + 897u];
  const uint32_t begin = obj + 188u;
  const uint32_t end = obj + ((count + 47u) << 2);
  for (uint32_t it = begin; it != end; it += 4u) {
    const uint32_t elem = LoadBE32(base + it);
    if (base[elem + 144u] == match) {
      const uint32_t sub = LoadBE32(base + elem + 4u);
      if (sub != 0u && static_cast<int8_t>(base[sub + 276u]) != -1) {
        ctx.r3.u64 = elem;
        return;
      }
    }
  }
  ctx.r3.s64 = 0;
}

// [73] sub_824E1318 (crackdown2_recomp.114.cpp:5981, 1,408 callers): RB-tree map operator[]
REX_HOOK_RAW(sub_824E1318) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_824E1318(ctx, base);
    return;
  }
  ctx.r3.u64 = RBMapGet824E1318(ctx, base, ctx.r3.u32, LoadBE32(base + ctx.r4.u32));
}

// [74] sub_824E0378 (crackdown2_recomp.63.cpp:5346, 898 callers): RB-map u8 setter
REX_HOOK_RAW(sub_824E0378) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_824E0378(ctx, base);
    return;
  }
  const uint32_t map_va = ctx.r3.u32 + (((ctx.r4.u32 + 3u) * 3u) << 2);
  const float scaled = static_cast<float>(ctx.f1.f64 * static_cast<double>(LoadBEF32(base + 0x820F1D60u)));
  const uint8_t val = static_cast<uint8_t>(Fctidz(static_cast<double>(scaled)));
  const uint32_t slot = RBMapGet824E1318(ctx, base, map_va, ctx.r5.u32);
  base[slot + 6u] = val;
  ctx.r3.u64 = slot;
}

// [75] sub_824E0320 (crackdown2_recomp.70.cpp:6645, 751 callers): RB-map u16 setter
REX_HOOK_RAW(sub_824E0320) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_824E0320(ctx, base);
    return;
  }
  const uint32_t map_va = ctx.r3.u32 + (((ctx.r4.u32 + 3u) * 3u) << 2);
  const float scaled = static_cast<float>(ctx.f1.f64 * static_cast<double>(LoadBEF32(base + 0x820F1D60u)));
  const uint16_t val = static_cast<uint16_t>(Fctidz(static_cast<double>(scaled)));
  const uint32_t slot = RBMapGet824E1318(ctx, base, map_va, ctx.r5.u32);
  StoreBE16(base + slot + 4u, val);
  ctx.r3.u64 = slot;
}

// [76] sub_824E02D0 (crackdown2_recomp.154.cpp:7099, 359 callers): RB-map u32 setter
REX_HOOK_RAW(sub_824E02D0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_824E02D0(ctx, base);
    return;
  }
  const uint32_t map_va = ctx.r3.u32 + (((ctx.r4.u32 + 3u) * 3u) << 2);
  const uint32_t val = ctx.r6.u32;
  const uint32_t slot = RBMapGet824E1318(ctx, base, map_va, ctx.r5.u32);
  StoreBE32(base + slot, val);
  ctx.r3.u64 = slot;
}

// [77] sub_8264D680 (crackdown2_recomp.182.cpp:10478, 920 callers): lazy CS/TLS singleton getter
REX_HOOK_RAW(sub_8264D680) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_8264D680(ctx, base);
    return;
  }
  const uint32_t flag = LoadBE32(base + 0x83A29C74u);
  if ((flag & 1u) != 0u) {
    ctx.r3.u64 = LoadBE32(base + 0x83A29C70u);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  constexpr uint32_t kObj = 0x83762F98u;
  StoreBE32(base + 0x83A29C74u, flag | 1u);
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = kObj;
  __imp__RtlInitializeCriticalSection(ctx, base);
  ctx.r3.u64 = kObj + 28u;
  __imp__RtlInitializeCriticalSection(ctx, base);
  ctx.r3.u64 = kObj + 2664u;
  __imp__RtlInitializeCriticalSection(ctx, base);
  ctx.r3.u64 = kObj + 2692u;
  __imp__RtlInitializeCriticalSection(ctx, base);
  __imp__KeTlsAlloc(ctx, base);
  StoreBE32(base + kObj + 2720u, ctx.r3.u32);
  std::memset(base + kObj + 56u, 0, 2600u);
  StoreBE32(base + 0x83A29C70u, kObj);
  ctx.r3.u64 = kObj;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [78] sub_82679B78 (crackdown2_recomp.89.cpp:11458, 933 callers): SSO wstring reset (cap >= 8)
REX_HOOK_RAW(sub_82679B78) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82679B78(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (LoadBE32(base + obj + 24u) >= 8u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 96u;
    ctx.r3.u64 = LoadBE32(base + obj + 4u);
    sub_8264DCF8(ctx, base);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  }
  StoreBE32(base + obj + 20u, 0u);
  StoreBE32(base + obj + 24u, 7u);
  StoreBE16(base + obj + 4u, 0u);
}

// [79] sub_823D0E80 (crackdown2_recomp.181.cpp:4331, 535 callers): SSO string reset (cap >= 16)
REX_HOOK_RAW(sub_823D0E80) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_823D0E80(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  if (LoadBE32(base + obj + 24u) >= 16u) {
    const uint32_t saved_r1 = ctx.r1.u32;
    const uint64_t saved_lr = ctx.lr;
    ctx.r1.u32 = saved_r1 - 96u;
    ctx.r3.u64 = LoadBE32(base + obj + 4u);
    sub_8264DCF8(ctx, base);
    ctx.r1.u32 = saved_r1;
    ctx.lr = saved_lr;
  }
  StoreBE32(base + obj + 20u, 0u);
  StoreBE32(base + obj + 24u, 15u);
  base[obj + 4u] = 0u;
}

// [80] sub_82DB4370 (crackdown2_recomp.220.cpp:29638, 824 callers): guarded tail call
REX_HOOK_RAW(sub_82DB4370) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82DB4370(ctx, base);
    return;
  }
  if (base[ctx.r3.u32] < 5u) return;
  REX_MUSTTAIL return sub_82255748(ctx, base);
}

// [81] sub_82F02DF0 (crackdown2_recomp.119.cpp:31597, 465 callers): arg-shift call wrapper
REX_HOOK_RAW(sub_82F02DF0) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F02DF0(ctx, base);
    return;
  }
  const uint32_t ret_ptr = ctx.r3.u32;
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r3.u64 = ctx.r4.u64;
  ctx.r4.u64 = ctx.r5.u64;
  ctx.r5.u64 = ctx.r6.u64;
  ctx.r6.u64 = ctx.r7.u64;
  sub_82F02C68(ctx, base);
  ctx.r3.u64 = ret_ptr;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [82] sub_82F032D8 (crackdown2_recomp.144.cpp:27778, 428 callers): init 2 words + call
REX_HOOK_RAW(sub_82F032D8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F032D8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  StoreBE32(base + obj + 0u, ctx.r4.u32);
  StoreBE32(base + obj + 4u, ctx.r5.u32);
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r4.s64 = 0;
  sub_82F02F08(ctx, base);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [83] sub_82F02FD8 (crackdown2_recomp.204.cpp:30116, 416 callers): deref-advance + call
REX_HOOK_RAW(sub_82F02FD8) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F02FD8(ctx, base);
    return;
  }
  const uint32_t obj = ctx.r3.u32;
  const uint32_t p = LoadBE32(base + obj);
  StoreBE32(base + obj, p + LoadBE32(base + p));
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 96u;
  ctx.r4.s64 = 1;
  sub_82F02F08(ctx, base);
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [84] sub_82F1EB18 (crackdown2_recomp.41.cpp:31702, 336 callers): CRT TLS slot getter
REX_HOOK_RAW(sub_82F1EB18) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82F1EB18(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  ctx.r1.u32 = saved_r1 - 96u;
  sub_82F220A8(ctx, base);
  const uint32_t p = ctx.r3.u32;
  ctx.r3.u64 = (p != 0u) ? (p + 8u) : 0x8308CF00u;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}

// [85] sub_82CD9E28 (crackdown2_recomp.213.cpp:24945, 104 callers): locked hash lookup + refcount++
REX_HOOK_RAW(sub_82CD9E28) {
  if (!Wave12NativeHooksEnabled() || !base) {
    __imp__sub_82CD9E28(ctx, base);
    return;
  }
  const uint32_t saved_r1 = ctx.r1.u32;
  const uint64_t saved_lr = ctx.lr;
  const uint32_t tbl_va = ctx.r3.u32;
  const uint32_t key = ctx.r4.u32;
  ctx.r1.u32 = saved_r1 - 112u;
  ctx.r3.u64 = tbl_va;
  __imp__RtlEnterCriticalSection(ctx, base);

  const uint32_t q = static_cast<uint32_t>((static_cast<uint64_t>(key) * 0x15390949ULL) >> 32) >> 4;
  const uint32_t bucket = key - q * 193u;
  uint32_t node = LoadBE32(base + tbl_va + ((bucket + 7u) << 2));
  while (node != 0u) {
    if (LoadBE32(base + node + 12u) == key) {
      StoreBE32(base + node + 4u, LoadBE32(base + node + 4u) + 1u);
      ctx.r3.u64 = tbl_va;
      __imp__RtlLeaveCriticalSection(ctx, base);
      ctx.r3.u64 = node;
      ctx.r1.u32 = saved_r1;
      ctx.lr = saved_lr;
      return;
    }
    node = LoadBE32(base + node + 8u);
  }
  ctx.r3.u64 = tbl_va;
  __imp__RtlLeaveCriticalSection(ctx, base);
  ctx.r3.s64 = 0;
  ctx.r1.u32 = saved_r1;
  ctx.lr = saved_lr;
}
