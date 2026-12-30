#include "renderer/d3d_device.h"
#include "host_tuning.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <unordered_set>
#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#include <intrin.h>
#include <tmmintrin.h>
#endif

#include <xxhash.h>
#include <xxh_x86dispatch.h>

#include "cd2_log.h"
#include "custom_agent/custom_agent_renderer.h"
#include "prompt_glyphs.h"
#include "renderer/d3d12_immediate_drawer.h"
#include <rex/gpu/graphics_system.h>
#include <rex/kernel/heap.h>
#include <rex/kernel/thread_state.h>
#include <rex/kernel/title_runtime.h>

namespace crackdown2::renderer {

namespace {

// Opt-in verification of hardware dirty bitmasks (CDevice+0 / +8) via CD2_VERIFY_CB_DIRTY=1.
bool VerifyCbDirtyEnabled() {
  static const bool enabled = []() {
#if defined(_WIN32)
    char* val = nullptr;
    size_t len = 0;
    bool on = false;
    if (_dupenv_s(&val, &len, "CD2_VERIFY_CB_DIRTY") == 0 && val) {
      on = (val[0] == '1');
      std::free(val);
    }
    return on;
#else
    const char* val = std::getenv("CD2_VERIFY_CB_DIRTY");
    return val && val[0] == '1';
#endif
  }();
  return enabled;
}

// Opt-in stutter telemetry via CD2_PERF_LOG=1 (zero overhead when disabled).
bool PerfLogEnabled() {
  static const bool enabled = []() {
#if defined(_WIN32)
    char* val = nullptr;
    size_t len = 0;
    bool on = false;
    if (_dupenv_s(&val, &len, "CD2_PERF_LOG") == 0 && val) {
      on = (val[0] == '1');
      std::free(val);
    }
    return on;
#else
    const char* val = std::getenv("CD2_PERF_LOG");
    return val && val[0] == '1';
#endif
  }();
  return enabled;
}

static bool g_guest_saw_first_draw = false;
static std::chrono::steady_clock::time_point g_guest_first_draw_t{};
static std::chrono::steady_clock::time_point g_guest_swap_end_t{};
static bool g_dump_resolve_frame = false;
static bool g_did_dump_menu_resolve = true;
static bool g_did_dump_game_resolve = true;
static uint32_t g_dump_resolve_idx = 0;
static bool g_dump_next_draw_after_resolve = false;
static uint32_t g_dump_draw_count_since_res = 0;

struct ReplayProf {
  uint64_t lookup = 0;
  uint64_t tex = 0;
  uint64_t cb = 0;
  uint64_t pso = 0;
  uint64_t rt = 0;
  uint64_t vb = 0;
  uint64_t vb_ff = 0;
  uint64_t ib = 0;
  uint64_t draw = 0;
  uint64_t pkt = 0;
  uint64_t d3d_pso = 0;
  uint64_t d3d_cbv = 0;
  uint64_t res = 0;
  uint64_t clear = 0;
  uint64_t frames = 0;
  uint64_t draws = 0;
  uint64_t cb_vs_up = 0;
  uint64_t cb_ps_up = 0;
  uint64_t cb_sh_up = 0;
  uint64_t pso_binds = 0;
  uint64_t vb_dyn_up = 0;
  uint64_t ib_dyn_up = 0;
  double tsc_per_ms = 0.0;
};
static ReplayProf g_rprof{};
static inline uint64_t RprofNow() { return __rdtsc(); }
static void RprofMaybeReport(bool enabled) {
  if (!enabled) return;
  if (++g_rprof.frames < 120u) return;
  if (g_rprof.tsc_per_ms == 0.0) {
    LARGE_INTEGER f0{}, f1{};
    QueryPerformanceFrequency(&f0);
    const uint64_t t0 = __rdtsc();
    QueryPerformanceCounter(&f1);
    const int64_t target = f1.QuadPart + f0.QuadPart / 100;  // 10ms
    while (f1.QuadPart < target) QueryPerformanceCounter(&f1);
    const uint64_t t1 = __rdtsc();
    const double dt_ms =
        static_cast<double>(f1.QuadPart - (target - f0.QuadPart / 100)) * 1000.0 /
        static_cast<double>(f0.QuadPart);
    if (dt_ms > 0.1 && t1 > t0) g_rprof.tsc_per_ms = static_cast<double>(t1 - t0) / dt_ms;
    else g_rprof.tsc_per_ms = 3000000.0;
  }
  const double inv = 1.0 / (g_rprof.tsc_per_ms * static_cast<double>(g_rprof.frames));
  const double tot = (g_rprof.lookup + g_rprof.tex + g_rprof.cb + g_rprof.pso + g_rprof.rt +
                      g_rprof.vb + g_rprof.vb_ff + g_rprof.ib + g_rprof.draw + g_rprof.pkt +
                      g_rprof.d3d_pso + g_rprof.d3d_cbv + g_rprof.res + g_rprof.clear) *
                     inv;
  REXLOG_INFO(
      "NativeD3DDevice [replay_prof]: dr/f={} tot={:.2f}ms [lkp={:.2f} tex={:.2f} cb={:.2f} "
      "pso={:.2f} rt={:.2f} vb={:.2f} vbff={:.2f} ib={:.2f} dw={:.2f} pkt={:.2f} "
      "dpso={:.2f} dcbv={:.2f} res={:.2f} clr={:.2f}] "
      "up/f [vs={} ps={} sh={} vbd={} ibd={} psoc={}]",
      g_rprof.draws / g_rprof.frames, tot, g_rprof.lookup * inv, g_rprof.tex * inv,
      g_rprof.cb * inv, g_rprof.pso * inv, g_rprof.rt * inv, g_rprof.vb * inv,
      g_rprof.vb_ff * inv, g_rprof.ib * inv, g_rprof.draw * inv, g_rprof.pkt * inv,
      g_rprof.d3d_pso * inv, g_rprof.d3d_cbv * inv, g_rprof.res * inv, g_rprof.clear * inv,
      g_rprof.cb_vs_up / g_rprof.frames, g_rprof.cb_ps_up / g_rprof.frames,
      g_rprof.cb_sh_up / g_rprof.frames, g_rprof.vb_dyn_up / g_rprof.frames,
      g_rprof.ib_dyn_up / g_rprof.frames, g_rprof.pso_binds / g_rprof.frames);
  const double saved_tsc = g_rprof.tsc_per_ms;
  g_rprof = {};
  g_rprof.tsc_per_ms = saved_tsc;
}

static bool ResolveDedupEnabled() {
  static const bool enabled = []() {
#if defined(_WIN32)
    char* val = nullptr;
    size_t len = 0;
    bool off = false;
    if (_dupenv_s(&val, &len, "CD2_NO_RESOLVE_DEDUP") == 0 && val) {
      off = (val[0] == '1');
      std::free(val);
    }
    return !off;
#else
    const char* val = std::getenv("CD2_NO_RESOLVE_DEDUP");
    return !(val && val[0] == '1');
#endif
  }();
  return enabled;
}

struct StutterDiag {
  std::chrono::steady_clock::time_point last_swap{};
  double sum_ms = 0.0;
  double max_ms = 0.0;
  uint32_t frames = 0;
  uint32_t gt25 = 0;
  uint32_t gt50 = 0;
  double win_wait_ms = 0.0;
  double win_pres_ms = 0.0;
  double win_pso_ms = 0.0;
  double win_tex_ms = 0.0;
  double win_ser_ms = 0.0;
  uint64_t win_pso_new = 0;
  uint64_t win_tex_new = 0;
  uint64_t win_dyn_vf = 0;
  uint64_t prev_vf_bytes = 0;
  uint64_t prev_draws = 0;
  uint64_t frame_pso_us = 0;
  uint64_t frame_tex_us = 0;
  uint64_t frame_ser_us = 0;
  uint32_t frame_pso_new = 0;
  uint32_t frame_tex_new = 0;
  uint32_t frame_dyn_vf = 0;
  uint32_t frame_log_budget = 200;
} g_stutter;

// Validate a 4x4 row-major perspective ViewProj matrix (VS c12..c15) and optionally extract
// exact view-space reconstruction parameters (FOV tangents, off-center projection shift, and
// reversed-Z depth linearization constants). Handles arbitrarily large world translations in row3.w.
bool ExtractPerspectiveParams(const float vp[16], AOPassInputs* out_ao = nullptr) {
  for (int i = 0; i < 16; ++i) {
    if (!std::isfinite(vp[i])) return false;
  }
  const float r0_sq = vp[0] * vp[0] + vp[1] * vp[1] + vp[2] * vp[2];
  const float r1_sq = vp[4] * vp[4] + vp[5] * vp[5] + vp[6] * vp[6];
  const float r3_sq = vp[12] * vp[12] + vp[13] * vp[13] + vp[14] * vp[14];
  if (r3_sq < 0.25f || r3_sq > 4.0f) return false;
  if (r0_sq < 0.15f || r0_sq > 2500.0f || r1_sq < 0.15f || r1_sq > 2500.0f) return false;

  const float off_x = (vp[0] * vp[12] + vp[1] * vp[13] + vp[2] * vp[14]) / r3_sq;
  const float off_y = (vp[4] * vp[12] + vp[5] * vp[13] + vp[6] * vp[14]) / r3_sq;
  if (std::fabs(off_x) > 0.75f || std::fabs(off_y) > 0.75f) return false;

  const float p0x = vp[0] - off_x * vp[12];
  const float p0y = vp[1] - off_x * vp[13];
  const float p0z = vp[2] - off_x * vp[14];
  const float p1x = vp[4] - off_y * vp[12];
  const float p1y = vp[5] - off_y * vp[13];
  const float p1z = vp[6] - off_y * vp[14];
  const float p0_len = std::sqrt(p0x * p0x + p0y * p0y + p0z * p0z);
  const float p1_len = std::sqrt(p1x * p1x + p1y * p1y + p1z * p1z);
  if (p0_len < 0.25f || p1_len < 0.25f) return false;

  // Row 0 and Row 1 (after removing off-center projection shift) must be orthogonal.
  const float cos01 = std::fabs((p0x * p1x + p0y * p1y + p0z * p1z) / (p0_len * p1_len));
  if (cos01 > 0.05f) return false;

  // Row 2 xyz must be nearly parallel to Row 3 xyz (perspective depth plane).
  const float r2_dot_r3 = vp[8] * vp[12] + vp[9] * vp[13] + vp[10] * vp[14];
  const float p22_over_p32 = r2_dot_r3 / r3_sq;
  const float r2px = vp[8] - p22_over_p32 * vp[12];
  const float r2py = vp[9] - p22_over_p32 * vp[13];
  const float r2pz = vp[10] - p22_over_p32 * vp[14];
  if (r2px * r2px + r2py * r2py + r2pz * r2pz > 0.02f * r3_sq) return false;

  const float p23 = vp[11] - p22_over_p32 * vp[15];
  if (!std::isfinite(p23) || std::fabs(p23) < 0.02f || std::fabs(p23) > 20.0f) return false;

  if (out_ao) {
    const float r3_len = std::sqrt(r3_sq);
    out_ao->tan_half_fov_x = std::clamp(r3_len / p0_len, 0.05f, 3.0f);
    out_ao->tan_half_fov_y = std::clamp(r3_len / p1_len, 0.05f, 3.0f);
    out_ao->proj_offset_x = off_x;
    out_ao->proj_offset_y = off_y;
    out_ao->proj_p23 = std::fabs(p23);
    out_ao->proj_p22_over_p32 = p22_over_p32;
    out_ao->has_valid_proj = true;
  }
  return true;
}

// Region-walk VirtualQuery check: avoids clang++ -O3 / RexGlue VEH bypassing __try/__except
// on uncommitted guest-arena pages (e.g. partial virtual VB/texture ranges) and skips touching
// thousands of cache lines across multi-MB committed pools.
std::atomic<const uint8_t*> g_phys_base{nullptr};
// heaps_.physical (0x00000000..0x1FFF0000) is precommitted RW at init and IsRawPhysicalView
// prevents BaseHeap from ever calling VirtualProtect on it (sdk/src/kernel/memory.cpp:355,363,927).
constexpr uintptr_t kPhysPrecommittedSize = 0x1FFF0000ull;

bool IsHostRangeReadable(const void* ptr, size_t bytes) {
  if (!ptr || bytes == 0) return false;
  const auto* p = static_cast<const uint8_t*>(ptr);
  const uint8_t* phys = g_phys_base.load(std::memory_order_acquire);
  if (phys) {
    const uintptr_t addr = reinterpret_cast<uintptr_t>(p);
    const uintptr_t pbase = reinterpret_cast<uintptr_t>(phys);
    if (addr >= pbase && addr < pbase + kPhysPrecommittedSize &&
        bytes <= (pbase + kPhysPrecommittedSize) - addr) {
      return true;
    }
  }
  size_t rem = bytes;
  while (rem > 0) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    const DWORD prot = mbi.Protect & 0xFFu;
    if (prot == PAGE_NOACCESS || (mbi.Protect & PAGE_GUARD)) return false;
    const auto* reg_end = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
    if (reg_end <= p) return false;
    const size_t avail = static_cast<size_t>(reg_end - p);
    if (avail >= rem) return true;
    p += avail;
    rem -= avail;
  }
  return true;
}

bool TryHashTextureMemory(const uint8_t* src_mem, uint32_t src_bytes, bool is_physical,
                          uint64_t& out_hash, bool skip_vq = false) {
  if (!skip_vq && !IsHostRangeReadable(src_mem, src_bytes)) return false;
  if (!is_physical) {
    const uint32_t n = src_bytes < (4u * 1024u * 1024u) ? src_bytes : (4u * 1024u * 1024u);
    out_hash = XXH3_64bits(src_mem, n);
  } else if (src_bytes <= 12288u) {
    out_hash = XXH3_64bits(src_mem, src_bytes);
  } else {
    const uint64_t h0 = XXH3_64bits(src_mem, 4096u);
    const uint64_t h1 = XXH3_64bits(src_mem + (src_bytes / 2u - 2048u), 4096u);
    const uint64_t h2 = XXH3_64bits(src_mem + (src_bytes - 4096u), 4096u);
    out_hash = h0 ^ (h1 * 0x9E3779B97F4A7C15ull) ^ (h2 * 0xBF58476D1CE4E5B9ull);
  }
  return true;
}

// Swap 32-bit big-endian words into little-endian (for vertex/index/constant uploads).
// Dispatches AVX2 (128 bytes/iter) on supported x86-64 CPUs, falling back to SSSE3 then scalar.
#if defined(__x86_64__) || defined(_M_X64)
bool CpuHasSsse3() {
  static const bool supported = [] {
    int info[4]{};
    __cpuid(info, 1);
    return (info[2] & (1 << 9)) != 0;
  }();
  return supported;
}

bool CpuHasAvx2() {
  static const bool supported = [] {
    int info1[4]{};
    __cpuid(info1, 1);
    const bool osxsave = (info1[2] & (1 << 27)) != 0;
    const bool avx = (info1[2] & (1 << 28)) != 0;
    if (!osxsave || !avx) return false;
    uint32_t xcr0_lo = 0;
#if defined(__clang__) || defined(__GNUC__)
    uint32_t xcr0_hi = 0;
    __asm__ volatile("xgetbv" : "=a"(xcr0_lo), "=d"(xcr0_hi) : "c"(0));
#else
    xcr0_lo = static_cast<uint32_t>(_xgetbv(0));
#endif
    if ((xcr0_lo & 0x6u) != 0x6u) return false;
    int info7[4]{};
    __cpuidex(info7, 7, 0);
    return (info7[1] & (1 << 5)) != 0;
  }();
  return supported;
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx2")))
#endif
void CopySwap32Avx2(uint8_t* dst, const uint8_t* src, uint32_t byte_count) {
  const __m256i mask = _mm256_setr_epi8(
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  uint32_t i = 0;
  for (; i + 128u <= byte_count; i += 128u) {
    __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 0));
    __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
    __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 64));
    __m256i v3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 96));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 0), _mm256_shuffle_epi8(v0, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), _mm256_shuffle_epi8(v1, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 64), _mm256_shuffle_epi8(v2, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 96), _mm256_shuffle_epi8(v3, mask));
  }
  for (; i + 32u <= byte_count; i += 32u) {
    __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v, mask));
  }
  const __m128i mask128 = _mm256_castsi256_si128(mask);
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask128));
  }
  for (; i + 4u <= byte_count; i += 4u) {
    uint32_t w;
    std::memcpy(&w, src + i, 4);
    w = BSwap32(w);
    std::memcpy(dst + i, &w, 4);
  }
  if (i < byte_count) {
    std::memcpy(dst + i, src + i, byte_count - i);
  }
}

static inline uint64_t Mix64(uint64_t x) {
  x ^= x >> 30;
  x *= 0xBF58476D1CE4E5B9ull;
  x ^= x >> 27;
  x *= 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("sse4.2")))
#endif
static inline uint64_t FastChunkHash64Sse42(const uint8_t* p64) {
  uint64_t w[8];
  std::memcpy(w, p64, 64u);
  uint64_t c0 = 0x9E3779B9ull;
  uint64_t c1 = 0xBF58476Dull;
  c0 = _mm_crc32_u64(c0, w[0]);
  c1 = _mm_crc32_u64(c1, w[1]);
  c0 = _mm_crc32_u64(c0, w[2]);
  c1 = _mm_crc32_u64(c1, w[3]);
  c0 = _mm_crc32_u64(c0, w[4]);
  c1 = _mm_crc32_u64(c1, w[5]);
  c0 = _mm_crc32_u64(c0, w[6]);
  c1 = _mm_crc32_u64(c1, w[7]);
  return (c0 << 32) | (c1 & 0xFFFFFFFFull);
}

static inline uint64_t FastChunkHash64Scalar(const uint8_t* p64) {
  uint64_t w[8];
  std::memcpy(w, p64, 64u);
  const uint64_t a = (w[0] ^ 0x9E3779B97F4A7C15ull) * (w[1] ^ 0xBF58476D1CE4E5B9ull);
  const uint64_t b = (w[2] ^ 0x94D049BB133111EBull) * (w[3] ^ 0xD6E8FEB86659FD93ull);
  const uint64_t c = (w[4] ^ 0xA24BAED4963EE407ull) * (w[5] ^ 0x9FB21C651E98DF25ull);
  const uint64_t d = (w[6] ^ 0xC2B2AE3D27D4EB4Full) * (w[7] ^ 0x165667B19E3779F9ull);
  return Mix64((a ^ b) + (c ^ d));
}

static inline uint64_t FastChunkHash64(const uint8_t* p64) {
  if (CpuHasAvx2()) {
    return FastChunkHash64Sse42(p64);
  }
  return FastChunkHash64Scalar(p64);
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("sse4.2")))
#endif
static inline uint64_t CombineChunkHashesSse42(const uint64_t* hashes, uint32_t n_chunks) {
  uint64_t c0 = 0x243F6A88ull ^ static_cast<uint64_t>(n_chunks);
  uint64_t c1 = 0xBF58476Dull;
  uint32_t i = 0;
#if defined(__clang__)
#pragma clang loop vectorize(disable)
#endif
  for (; i + 2u <= n_chunks; i += 2u) {
    c0 = _mm_crc32_u64(c0, hashes[i + 0u]);
    c1 = _mm_crc32_u64(c1, hashes[i + 1u]);
  }
  if (i < n_chunks) {
    c0 = _mm_crc32_u64(c0, hashes[i]);
  }
  return Mix64((c0 << 32) | (c1 & 0xFFFFFFFFull));
}

static inline uint64_t CombineChunkHashes(const uint64_t* hashes, uint32_t n_chunks) {
  if (CpuHasAvx2()) {
    return CombineChunkHashesSse42(hashes, n_chunks);
  }
  uint64_t h0 = 0x243F6A8885A308D3ull ^ (static_cast<uint64_t>(n_chunks) * 0x9E3779B97F4A7C15ull);
  uint64_t h1 = 0xBF58476D1CE4E5B9ull;
  uint64_t h2 = 0x94D049BB133111EBull;
  uint64_t h3 = 0xD6E8FEB86659FD93ull;
  uint32_t i = 0;
#if defined(__clang__)
#pragma clang loop vectorize(disable)
#endif
  for (; i + 4u <= n_chunks; i += 4u) {
    h0 = (h0 ^ hashes[i + 0u]) * 0x9E3779B97F4A7C15ull;
    h1 = (h1 ^ hashes[i + 1u]) * 0xBF58476D1CE4E5B9ull;
    h2 = (h2 ^ hashes[i + 2u]) * 0x94D049BB133111EBull;
    h3 = (h3 ^ hashes[i + 3u]) * 0xC2B2AE3D27D4EB4Full;
  }
  if (i < n_chunks) {
    h0 = (h0 ^ hashes[i++]) * 0x9E3779B97F4A7C15ull;
    if (i < n_chunks) {
      h1 = (h1 ^ hashes[i++]) * 0xBF58476D1CE4E5B9ull;
      if (i < n_chunks) {
        h2 = (h2 ^ hashes[i++]) * 0x94D049BB133111EBull;
      }
    }
  }
  return Mix64((h0 ^ h1) + (h2 ^ h3));
}

static inline uint64_t FastBytesHash64(const void* data, uint32_t bytes) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  uint64_t a = 0x9E3779B97F4A7C15ull ^ bytes;
  uint64_t b = 0xBF58476D1CE4E5B9ull;
  uint64_t c = 0x94D049BB133111EBull;
  uint64_t d = 0xD6E8FEB86659FD93ull;
  while (bytes >= 32u) {
    uint64_t w[4];
    std::memcpy(w, p, 32u);
    a = (a ^ w[0]) * 0xC2B2AE3D27D4EB4Full;
    b = (b ^ w[1]) * 0x165667B19E3779F9ull;
    c = (c ^ w[2]) * 0x9E3779B97F4A7C15ull;
    d = (d ^ w[3]) * 0x9FB21C651E98DF25ull;
    p += 32u;
    bytes -= 32u;
  }
  while (bytes >= 8u) {
    uint64_t w = 0;
    std::memcpy(&w, p, 8u);
    a = (a ^ w) * 0x9E3779B97F4A7C15ull;
    p += 8u;
    bytes -= 8u;
  }
  if (bytes > 0u) {
    uint64_t tail = 0;
    std::memcpy(&tail, p, bytes);
    b ^= tail * 0xBF58476D1CE4E5B9ull;
  }
  return Mix64((a ^ b) + (c ^ d));
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx2,sse4.2")))
#endif
void SwapDirtyChunksAvx2(uint8_t* dst, const uint8_t* src, uint64_t dirty_mask, uint32_t max_bytes,
                         uint64_t* chunk_hashes) {
  const __m256i mask = _mm256_setr_epi8(
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  while (dirty_mask != 0ull) {
    const uint32_t c = static_cast<uint32_t>(__builtin_clzll(dirty_mask));
    const uint32_t off = c << 6;
    if (off >= max_bytes) break;
    const uint64_t shifted = dirty_mask << c;
    const uint32_t run = (shifted == ~0ull) ? (64u - c) : static_cast<uint32_t>(__builtin_clzll(~shifted));
    const uint32_t end = std::min<uint32_t>(off + (run << 6), max_bytes);
    for (uint32_t i = off; i + 64u <= end; i += 64u) {
      __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
      __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v0, mask));
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), _mm256_shuffle_epi8(v1, mask));
      if (chunk_hashes) chunk_hashes[i >> 6] = FastChunkHash64Sse42(dst + i);
    }
    dirty_mask = (c + run >= 64u) ? 0ull : (dirty_mask & (~0ull >> (c + run)));
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx2,sse4.2")))
#endif
void SwapAndHashRunAvx2(uint8_t* dst, const uint8_t* src, uint32_t bytes, uint64_t* chunk_hashes) {
  const __m256i mask = _mm256_setr_epi8(
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  for (uint32_t i = 0; i + 64u <= bytes; i += 64u) {
    __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
    __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v0, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), _mm256_shuffle_epi8(v1, mask));
    if (chunk_hashes) chunk_hashes[i >> 6] = FastChunkHash64Sse42(dst + i);
  }
}

void CopySwap32(void* dst, const void* src, uint32_t byte_count);

static inline void SwapAndHashRun(uint8_t* dst, const uint8_t* src, uint32_t bytes,
                                  uint64_t* chunk_hashes) {
  if (CpuHasAvx2()) {
    SwapAndHashRunAvx2(dst, src, bytes, chunk_hashes);
    return;
  }
  CopySwap32(dst, src, bytes);
  if (chunk_hashes) {
    for (uint32_t i = 0; i + 64u <= bytes; i += 64u) {
      chunk_hashes[i >> 6] = FastChunkHash64Scalar(dst + i);
    }
  }
}

void SwapDirtyChunks(uint8_t* dst, const uint8_t* src, uint64_t dirty_mask, uint32_t max_bytes,
                     uint64_t* chunk_hashes = nullptr) {
  if (CpuHasAvx2()) {
    SwapDirtyChunksAvx2(dst, src, dirty_mask, max_bytes, chunk_hashes);
    return;
  }
  while (dirty_mask != 0ull) {
    const uint32_t c = static_cast<uint32_t>(__builtin_clzll(dirty_mask));
    const uint32_t off = c << 6;
    if (off >= max_bytes) break;
    CopySwap32(dst + off, src + off, 64u);
    if (chunk_hashes) chunk_hashes[c] = FastChunkHash64Scalar(dst + off);
    dirty_mask &= ~(0x8000000000000000ull >> c);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx2")))
#endif
void CopyRawAndSwap32Avx2(uint8_t* dst_swapped, uint8_t* dst_raw, const uint8_t* src,
                          uint32_t byte_count) {
  const __m256i mask = _mm256_setr_epi8(
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
      3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  uint32_t i = 0;
  for (; i + 128u <= byte_count; i += 128u) {
    __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 0));
    __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
    __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 64));
    __m256i v3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 96));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_raw + i + 0), v0);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_raw + i + 32), v1);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_raw + i + 64), v2);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_raw + i + 96), v3);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_swapped + i + 0), _mm256_shuffle_epi8(v0, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_swapped + i + 32), _mm256_shuffle_epi8(v1, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_swapped + i + 64), _mm256_shuffle_epi8(v2, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_swapped + i + 96), _mm256_shuffle_epi8(v3, mask));
  }
  for (; i + 32u <= byte_count; i += 32u) {
    __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_raw + i), v);
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst_swapped + i), _mm256_shuffle_epi8(v, mask));
  }
  const __m128i mask128 = _mm256_castsi256_si128(mask);
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_raw + i), v);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_swapped + i), _mm_shuffle_epi8(v, mask128));
  }
  for (; i + 4u <= byte_count; i += 4u) {
    uint32_t w;
    std::memcpy(&w, src + i, 4);
    std::memcpy(dst_raw + i, &w, 4);
    w = BSwap32(w);
    std::memcpy(dst_swapped + i, &w, 4);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx2")))
#endif
void CopySwap16Avx2(uint8_t* dst, const uint8_t* src, uint32_t byte_count) {
  const __m256i mask = _mm256_setr_epi8(
      1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14,
      1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
  uint32_t i = 0;
  for (; i + 128u <= byte_count; i += 128u) {
    __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 0));
    __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
    __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 64));
    __m256i v3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 96));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 0), _mm256_shuffle_epi8(v0, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), _mm256_shuffle_epi8(v1, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 64), _mm256_shuffle_epi8(v2, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 96), _mm256_shuffle_epi8(v3, mask));
  }
  for (; i + 32u <= byte_count; i += 32u) {
    __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v, mask));
  }
  const __m128i mask128 = _mm256_castsi256_si128(mask);
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask128));
  }
  for (; i + 2u <= byte_count; i += 2u) {
    uint16_t w;
    std::memcpy(&w, src + i, 2);
    w = BSwap16(w);
    std::memcpy(dst + i, &w, 2);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("avx2")))
#endif
void CopySwap16In32Avx2(uint8_t* dst, const uint8_t* src, uint32_t byte_count) {
  const __m256i mask = _mm256_setr_epi8(
      2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13,
      2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
  uint32_t i = 0;
  for (; i + 128u <= byte_count; i += 128u) {
    __m256i v0 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 0));
    __m256i v1 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 32));
    __m256i v2 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 64));
    __m256i v3 = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i + 96));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 0), _mm256_shuffle_epi8(v0, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 32), _mm256_shuffle_epi8(v1, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 64), _mm256_shuffle_epi8(v2, mask));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i + 96), _mm256_shuffle_epi8(v3, mask));
  }
  for (; i + 32u <= byte_count; i += 32u) {
    __m256i v = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i), _mm256_shuffle_epi8(v, mask));
  }
  const __m128i mask128 = _mm256_castsi256_si128(mask);
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask128));
  }
  for (; i + 4u <= byte_count; i += 4u) {
    uint32_t w;
    std::memcpy(&w, src + i, 4);
    w = (w >> 16) | (w << 16);
    std::memcpy(dst + i, &w, 4);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("ssse3")))
#endif
void CopySwap32Ssse3(uint8_t* dst, const uint8_t* src, uint32_t byte_count) {
  const __m128i mask = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  uint32_t i = 0;
  for (; i + 64u <= byte_count; i += 64u) {
    __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 0));
    __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 16));
    __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 32));
    __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 48));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 0), _mm_shuffle_epi8(v0, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 16), _mm_shuffle_epi8(v1, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 32), _mm_shuffle_epi8(v2, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 48), _mm_shuffle_epi8(v3, mask));
  }
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask));
  }
  for (; i + 4u <= byte_count; i += 4u) {
    uint32_t w;
    std::memcpy(&w, src + i, 4);
    w = BSwap32(w);
    std::memcpy(dst + i, &w, 4);
  }
  if (i < byte_count) {
    std::memcpy(dst + i, src + i, byte_count - i);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("ssse3")))
#endif
void CopyRawAndSwap32Ssse3(uint8_t* dst_swapped, uint8_t* dst_raw, const uint8_t* src,
                           uint32_t byte_count) {
  const __m128i mask = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
  uint32_t i = 0;
  for (; i + 64u <= byte_count; i += 64u) {
    __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 0));
    __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 16));
    __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 32));
    __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 48));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_raw + i + 0), v0);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_raw + i + 16), v1);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_raw + i + 32), v2);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_raw + i + 48), v3);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_swapped + i + 0), _mm_shuffle_epi8(v0, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_swapped + i + 16), _mm_shuffle_epi8(v1, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_swapped + i + 32), _mm_shuffle_epi8(v2, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_swapped + i + 48), _mm_shuffle_epi8(v3, mask));
  }
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_raw + i), v);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst_swapped + i), _mm_shuffle_epi8(v, mask));
  }
  for (; i + 4u <= byte_count; i += 4u) {
    uint32_t w;
    std::memcpy(&w, src + i, 4);
    std::memcpy(dst_raw + i, &w, 4);
    w = BSwap32(w);
    std::memcpy(dst_swapped + i, &w, 4);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("ssse3")))
#endif
void CopySwap16Ssse3(uint8_t* dst, const uint8_t* src, uint32_t byte_count) {
  const __m128i mask = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
  uint32_t i = 0;
  for (; i + 64u <= byte_count; i += 64u) {
    __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 0));
    __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 16));
    __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 32));
    __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 48));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 0), _mm_shuffle_epi8(v0, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 16), _mm_shuffle_epi8(v1, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 32), _mm_shuffle_epi8(v2, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 48), _mm_shuffle_epi8(v3, mask));
  }
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask));
  }
  for (; i + 2u <= byte_count; i += 2u) {
    uint16_t w;
    std::memcpy(&w, src + i, 2);
    w = BSwap16(w);
    std::memcpy(dst + i, &w, 2);
  }
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("ssse3")))
#endif
void CopySwap16In32Ssse3(uint8_t* dst, const uint8_t* src, uint32_t byte_count) {
  const __m128i mask = _mm_setr_epi8(2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
  uint32_t i = 0;
  for (; i + 64u <= byte_count; i += 64u) {
    __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 0));
    __m128i v1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 16));
    __m128i v2 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 32));
    __m128i v3 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i + 48));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 0), _mm_shuffle_epi8(v0, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 16), _mm_shuffle_epi8(v1, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 32), _mm_shuffle_epi8(v2, mask));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i + 48), _mm_shuffle_epi8(v3, mask));
  }
  for (; i + 16u <= byte_count; i += 16u) {
    __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), _mm_shuffle_epi8(v, mask));
  }
  for (; i + 4u <= byte_count; i += 4u) {
    uint32_t w;
    std::memcpy(&w, src + i, 4);
    w = (w >> 16) | (w << 16);
    std::memcpy(dst + i, &w, 4);
  }
}
#endif

void CopySwap32(void* dst, const void* src, uint32_t byte_count) {
#if defined(__x86_64__) || defined(_M_X64)
  if (byte_count >= 32u && CpuHasAvx2()) {
    CopySwap32Avx2(static_cast<uint8_t*>(dst), static_cast<const uint8_t*>(src), byte_count);
    return;
  }
  if (byte_count >= 16u && CpuHasSsse3()) {
    CopySwap32Ssse3(static_cast<uint8_t*>(dst), static_cast<const uint8_t*>(src), byte_count);
    return;
  }
#endif
  const uint32_t words = byte_count / 4;
  auto* d = static_cast<uint32_t*>(dst);
  const auto* s = static_cast<const uint32_t*>(src);
  for (uint32_t i = 0; i < words; ++i) {
    d[i] = BSwap32(s[i]);
  }
  const uint32_t rem = byte_count & 3u;
  if (rem) {
    std::memcpy(static_cast<uint8_t*>(dst) + words * 4,
                static_cast<const uint8_t*>(src) + words * 4, rem);
  }
}

void CopyRawAndSwap32(void* dst_swapped, void* dst_raw, const void* src, uint32_t byte_count) {
#if defined(__x86_64__) || defined(_M_X64)
  if (byte_count >= 32u && CpuHasAvx2()) {
    CopyRawAndSwap32Avx2(static_cast<uint8_t*>(dst_swapped), static_cast<uint8_t*>(dst_raw),
                         static_cast<const uint8_t*>(src), byte_count);
    return;
  }
  if (byte_count >= 16u && CpuHasSsse3()) {
    CopyRawAndSwap32Ssse3(static_cast<uint8_t*>(dst_swapped), static_cast<uint8_t*>(dst_raw),
                          static_cast<const uint8_t*>(src), byte_count);
    return;
  }
#endif
  CopySwap32(dst_swapped, src, byte_count);
  std::memcpy(dst_raw, src, byte_count);
}

void CopySwap16(void* dst, const void* src, uint32_t byte_count) {
#if defined(__x86_64__) || defined(_M_X64)
  if (byte_count >= 32u && CpuHasAvx2()) {
    CopySwap16Avx2(static_cast<uint8_t*>(dst), static_cast<const uint8_t*>(src), byte_count);
    return;
  }
  if (byte_count >= 16u && CpuHasSsse3()) {
    CopySwap16Ssse3(static_cast<uint8_t*>(dst), static_cast<const uint8_t*>(src), byte_count);
    return;
  }
#endif
  const uint32_t count = byte_count / 2;
  auto* d = static_cast<uint16_t*>(dst);
  const auto* s = static_cast<const uint16_t*>(src);
  for (uint32_t i = 0; i < count; ++i) {
    d[i] = BSwap16(s[i]);
  }
}

void CopySwap16In32(void* dst, const void* src, uint32_t byte_count) {
#if defined(__x86_64__) || defined(_M_X64)
  if (byte_count >= 32u && CpuHasAvx2()) {
    CopySwap16In32Avx2(static_cast<uint8_t*>(dst), static_cast<const uint8_t*>(src), byte_count);
    return;
  }
  if (byte_count >= 16u && CpuHasSsse3()) {
    CopySwap16In32Ssse3(static_cast<uint8_t*>(dst), static_cast<const uint8_t*>(src), byte_count);
    return;
  }
#endif
  const uint32_t words = byte_count / 4;
  auto* d = static_cast<uint32_t*>(dst);
  const auto* s = static_cast<const uint32_t*>(src);
  for (uint32_t i = 0; i < words; ++i) {
    const uint32_t w = s[i];
    d[i] = (w >> 16) | (w << 16);
  }
}

void ComputeDeclSwapMasks(GuestVertexDecl& decl) {
  decl.sw_pos = decl.sw_tc = decl.sw_nrm = decl.sw_bin = decl.sw_tan = decl.sw_bw = decl.sint_tc = 0u;
  for (const auto& e : decl.elements) {
    if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage) && e.stream == 0) continue;
    const uint32_t fmt = e.type & 0x3Fu;
    const bool is_16bit_pair =
        (fmt == GPUTEXTUREFORMAT_16_16 || fmt == GPUTEXTUREFORMAT_16_16_16_16 ||
         fmt == GPUTEXTUREFORMAT_16_16_FLOAT || fmt == GPUTEXTUREFORMAT_16_16_16_16_FLOAT);
    const uint32_t bit = (e.usage_index < 32) ? (1u << e.usage_index) : 0u;
    if (is_16bit_pair) {
      switch (e.usage) {
        case D3DDECLUSAGE_POSITION:
        case D3DDECLUSAGE_POSITIONT: decl.sw_pos |= bit; break;
        case D3DDECLUSAGE_TEXCOORD: decl.sw_tc |= bit; break;
        case D3DDECLUSAGE_NORMAL: decl.sw_nrm |= bit; break;
        case D3DDECLUSAGE_BINORMAL: decl.sw_bin |= bit; break;
        case D3DDECLUSAGE_TANGENT: decl.sw_tan |= bit; break;
        case D3DDECLUSAGE_BLENDWEIGHT: decl.sw_bw |= bit; break;
        default: break;
      }
    }
  }
}

void CopySwapByEndian(uint8_t endian, bool is_bc, void* dst, const void* src, uint32_t byte_count) {
  // Xbox 360 GPUTEXTURE_FETCH_CONSTANT::Endian (dw1 bits 6..7):
  //   0 = kNone, 1 = k8in16, 2 = k8in32, 3 = k16in32
  uint8_t mode = endian & 3u;
  if (mode == 0 && is_bc) mode = 1u;
  switch (mode) {
    case 1:
      CopySwap16(dst, src, byte_count);
      break;
    case 2:
      CopySwap32(dst, src, byte_count);
      break;
    case 3:
      CopySwap16In32(dst, src, byte_count);
      break;
    default:
      if (dst != src) std::memcpy(dst, src, byte_count);
      break;
  }
}

void ExpandAndSwapVertices(void* __restrict dst_buf, const uint8_t* __restrict src_buf,
                           uint32_t vertex_count, uint32_t src_stride,
                           const GuestVertexDecl& decl) {
  auto* __restrict dst = static_cast<uint8_t*>(dst_buf);
  const uint32_t dst_stride = decl.expanded_stride;
  const size_t elem_count = decl.elements.size();
  if (vertex_count == 0u || elem_count == 0u) return;

  enum : uint8_t {
    kCopy4,
    kCopy8,
    kCopy12,
    kCopy16,
    kCopyN,
    kExp16_2U,
    kExp16_2S,
    kExp16_4U,
    kExp16_4S,
    kExp8_4U,
    kExp8_4S,
    kExp2101010S,
    kExp2101010U,
    kExp101111S,
    kExp101111U,
    kExp111110S,
    kExp111110U,
    kSkip,
  };
  struct ElemPlan {
    uint16_t src_off;
    uint16_t dst_off;
    uint16_t copy_sz;
    uint8_t kind;
    uint8_t flags;  // bit0=is_int, bit1=w_one, bit2=w_zero
  };

  constexpr float kInv3 = 1.0f / 3.0f;
  constexpr float kInv511 = 1.0f / 511.0f;
  constexpr float kInv1023 = 1.0f / 1023.0f;
  constexpr float kInv2047 = 1.0f / 2047.0f;

  constexpr size_t kMaxPlans = 32u;
  if (elem_count <= kMaxPlans) {
    ElemPlan plans[kMaxPlans];
    size_t n_plans = 0u;
    for (size_t i = 0; i < elem_count; ++i) {
      const auto& e = decl.elements[i];
      if (e.stream != 0) continue;
      ElemPlan p{};
      p.src_off = static_cast<uint16_t>(e.offset);
      p.dst_off = static_cast<uint16_t>(decl.expanded_offsets[i]);
      const uint32_t fmt = e.type & 0x3Fu;
      const bool is_signed = (e.type & 0x100u) != 0;
      if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage)) {
        if (fmt == GPUTEXTUREFORMAT_16_16) {
          p.kind = is_signed ? kExp16_2S : kExp16_2U;
        } else if (fmt == GPUTEXTUREFORMAT_16_16_16_16) {
          p.kind = is_signed ? kExp16_4S : kExp16_4U;
        } else if (fmt == GPUTEXTUREFORMAT_8_8_8_8) {
          p.kind = is_signed ? kExp8_4S : kExp8_4U;
        } else if (fmt == GPUTEXTUREFORMAT_2_10_10_10) {
          const uint32_t w_swz = (e.type >> 19) & 7u;
          p.flags = static_cast<uint8_t>(((e.type & 0x200u) ? 1u : 0u) |
                                         ((w_swz == 5u) ? 2u : 0u) |
                                         ((w_swz == 4u) ? 4u : 0u));
          p.kind = is_signed ? kExp2101010S : kExp2101010U;
        } else if (fmt == GPUTEXTUREFORMAT_10_11_11) {
          p.kind = is_signed ? kExp101111S : kExp101111U;
        } else if (fmt == GPUTEXTUREFORMAT_11_11_10) {
          p.kind = is_signed ? kExp111110S : kExp111110U;
        } else {
          p.kind = kSkip;
        }
      } else {
        const uint32_t sz = XenosDeclTypeByteSize(e.type);
        p.copy_sz = static_cast<uint16_t>(sz);
        if (sz == 4u) p.kind = kCopy4;
        else if (sz == 8u) p.kind = kCopy8;
        else if (sz == 12u) p.kind = kCopy12;
        else if (sz == 16u) p.kind = kCopy16;
        else p.kind = kCopyN;
      }
      if (p.kind != kSkip) plans[n_plans++] = p;
    }

    auto SwapCopyW = [](uint8_t* d, const uint8_t* s) {
      uint32_t w;
      std::memcpy(&w, s, 4);
      w = BSwap32(w);
      std::memcpy(d, &w, 4);
    };
    const uint8_t* sv = src_buf;
    uint8_t* dv = dst;
    for (uint32_t v = 0; v < vertex_count; ++v, sv += src_stride, dv += dst_stride) {
      for (size_t i = 0; i < n_plans; ++i) {
        const ElemPlan& p = plans[i];
        const uint8_t* se = sv + p.src_off;
        uint8_t* de = dv + p.dst_off;
        switch (p.kind) {
          case kCopy4:
            SwapCopyW(de, se);
            break;
          case kCopy8:
            SwapCopyW(de + 0, se + 0);
            SwapCopyW(de + 4, se + 4);
            break;
          case kCopy12:
            SwapCopyW(de + 0, se + 0);
            SwapCopyW(de + 4, se + 4);
            SwapCopyW(de + 8, se + 8);
            break;
          case kCopy16:
            SwapCopyW(de + 0, se + 0);
            SwapCopyW(de + 4, se + 4);
            SwapCopyW(de + 8, se + 8);
            SwapCopyW(de + 12, se + 12);
            break;
          case kCopyN:
            CopySwap32(de, se, p.copy_sz);
            break;
          case kExp16_2U: {
            uint16_t r0, r1;
            std::memcpy(&r0, se + 0, 2);
            std::memcpy(&r1, se + 2, 2);
            const float out[2] = {static_cast<float>(BSwap16(r0)),
                                  static_cast<float>(BSwap16(r1))};
            std::memcpy(de, out, 8);
            break;
          }
          case kExp16_2S: {
            uint16_t r0, r1;
            std::memcpy(&r0, se + 0, 2);
            std::memcpy(&r1, se + 2, 2);
            const float out[2] = {static_cast<float>(static_cast<int16_t>(BSwap16(r0))),
                                  static_cast<float>(static_cast<int16_t>(BSwap16(r1)))};
            std::memcpy(de, out, 8);
            break;
          }
          case kExp16_4U: {
            float out[4];
            for (int k = 0; k < 4; ++k) {
              uint16_t r;
              std::memcpy(&r, se + k * 2, 2);
              out[k] = static_cast<float>(BSwap16(r));
            }
            std::memcpy(de, out, 16);
            break;
          }
          case kExp16_4S: {
            float out[4];
            for (int k = 0; k < 4; ++k) {
              uint16_t r;
              std::memcpy(&r, se + k * 2, 2);
              out[k] = static_cast<float>(static_cast<int16_t>(BSwap16(r)));
            }
            std::memcpy(de, out, 16);
            break;
          }
          case kExp8_4U: {
            const float out[4] = {static_cast<float>(se[0]), static_cast<float>(se[1]),
                                  static_cast<float>(se[2]), static_cast<float>(se[3])};
            std::memcpy(de, out, 16);
            break;
          }
          case kExp8_4S: {
            const float out[4] = {
                static_cast<float>(static_cast<int8_t>(se[0])),
                static_cast<float>(static_cast<int8_t>(se[1])),
                static_cast<float>(static_cast<int8_t>(se[2])),
                static_cast<float>(static_cast<int8_t>(se[3])),
            };
            std::memcpy(de, out, 16);
            break;
          }
          case kExp2101010S: {
            uint32_t raw = 0;
            std::memcpy(&raw, se, 4);
            const uint32_t w = BSwap32(raw);
            const int32_t sx = static_cast<int32_t>(w << 22) >> 22;
            const int32_t sy = static_cast<int32_t>(w << 12) >> 22;
            const int32_t sz = static_cast<int32_t>(w << 2) >> 22;
            if ((p.flags & 1u) == 0u) {
              static constexpr float kSwNorm[4] = {0.0f, 1.0f, -1.0f, -1.0f};
              const float wf = (p.flags & 2u) ? 1.0f
                               : ((p.flags & 4u) ? 0.0f : kSwNorm[(w >> 30) & 3u]);
              const __m128i vi = _mm_setr_epi32(sx, sy, sz, 0);
              const __m128 vf = _mm_max_ps(_mm_set1_ps(-1.0f),
                                           _mm_mul_ps(_mm_cvtepi32_ps(vi), _mm_set1_ps(kInv511)));
              _mm_storeu_ps(reinterpret_cast<float*>(de), vf);
              std::memcpy(de + 12, &wf, 4);
            } else {
              const int32_t sw = static_cast<int32_t>(w) >> 30;
              const float out[4] = {
                  static_cast<float>(sx),
                  static_cast<float>(sy),
                  static_cast<float>(sz),
                  (p.flags & 2u) ? 1.0f : ((p.flags & 4u) ? 0.0f : static_cast<float>(sw)),
              };
              std::memcpy(de, out, 16);
            }
            break;
          }
          case kExp2101010U: {
            uint32_t raw = 0;
            std::memcpy(&raw, se, 4);
            const uint32_t w = BSwap32(raw);
            const uint32_t ux = w & 0x3FFu;
            const uint32_t uy = (w >> 10) & 0x3FFu;
            const uint32_t uz = (w >> 20) & 0x3FFu;
            const uint32_t uw = (w >> 30) & 3u;
            const bool is_int = (p.flags & 1u) != 0u;
            float out[4];
            if (is_int) {
              out[0] = static_cast<float>(ux);
              out[1] = static_cast<float>(uy);
              out[2] = static_cast<float>(uz);
              out[3] = (p.flags & 2u) ? 1.0f : ((p.flags & 4u) ? 0.0f : static_cast<float>(uw));
            } else {
              out[0] = static_cast<float>(ux) * kInv1023;
              out[1] = static_cast<float>(uy) * kInv1023;
              out[2] = static_cast<float>(uz) * kInv1023;
              out[3] = (p.flags & 2u) ? 1.0f
                       : ((p.flags & 4u) ? 0.0f : (static_cast<float>(uw) * kInv3));
            }
            std::memcpy(de, out, 16);
            break;
          }
          case kExp101111S: {
            // Xbox 360 GPUTEXTUREFORMAT_10_11_11 (HEND3N / Z10_Y11_X11).
            uint32_t raw = 0;
            std::memcpy(&raw, se, 4);
            const uint32_t w = BSwap32(raw);
            const int32_t sx = static_cast<int32_t>(w << 21) >> 21;
            const int32_t sy = static_cast<int32_t>(w << 10) >> 21;
            const int32_t sz = static_cast<int32_t>(w) >> 22;
            const float out[4] = {
                std::max(-1.0f, static_cast<float>(sx) * kInv1023),
                std::max(-1.0f, static_cast<float>(sy) * kInv1023),
                std::max(-1.0f, static_cast<float>(sz) * kInv511),
                1.0f,
            };
            std::memcpy(de, out, 16);
            break;
          }
          case kExp101111U: {
            uint32_t raw = 0;
            std::memcpy(&raw, se, 4);
            const uint32_t w = BSwap32(raw);
            const float out[4] = {
                static_cast<float>(w & 0x7FFu) * kInv2047,
                static_cast<float>((w >> 11) & 0x7FFu) * kInv2047,
                static_cast<float>((w >> 22) & 0x3FFu) * kInv1023,
                1.0f,
            };
            std::memcpy(de, out, 16);
            break;
          }
          case kExp111110S: {
            // Xbox 360 GPUTEXTUREFORMAT_11_11_10 (DHEN3N / Z11_Y11_X10).
            uint32_t raw = 0;
            std::memcpy(&raw, se, 4);
            const uint32_t w = BSwap32(raw);
            const int32_t sx = static_cast<int32_t>(w << 22) >> 22;
            const int32_t sy = static_cast<int32_t>(w << 11) >> 21;
            const int32_t sz = static_cast<int32_t>(w) >> 21;
            const float out[4] = {
                std::max(-1.0f, static_cast<float>(sx) * kInv511),
                std::max(-1.0f, static_cast<float>(sy) * kInv1023),
                std::max(-1.0f, static_cast<float>(sz) * kInv1023),
                1.0f,
            };
            std::memcpy(de, out, 16);
            break;
          }
          case kExp111110U: {
            uint32_t raw = 0;
            std::memcpy(&raw, se, 4);
            const uint32_t w = BSwap32(raw);
            const float out[4] = {
                static_cast<float>(w & 0x3FFu) * kInv1023,
                static_cast<float>((w >> 10) & 0x7FFu) * kInv2047,
                static_cast<float>((w >> 21) & 0x7FFu) * kInv2047,
                1.0f,
            };
            std::memcpy(de, out, 16);
            break;
          }
          default:
            break;
        }
      }
    }
    return;
  }

  for (uint32_t v = 0; v < vertex_count; ++v) {
    const uint8_t* sv = src_buf + v * src_stride;
    uint8_t* dv = dst + v * dst_stride;
    for (size_t i = 0; i < elem_count; ++i) {
      const auto& e = decl.elements[i];
      if (e.stream != 0) continue;
      const uint8_t* se = sv + e.offset;
      uint8_t* de = dv + decl.expanded_offsets[i];
      const uint32_t fmt = e.type & 0x3Fu;
      const bool is_signed = (e.type & 0x100u) != 0;
      if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage)) {
        if (fmt == GPUTEXTUREFORMAT_16_16) {
          uint16_t r0, r1;
          std::memcpy(&r0, se + 0, 2);
          std::memcpy(&r1, se + 2, 2);
          r0 = BSwap16(r0);
          r1 = BSwap16(r1);
          float out[2] = {
              is_signed ? static_cast<float>(static_cast<int16_t>(r0)) : static_cast<float>(r0),
              is_signed ? static_cast<float>(static_cast<int16_t>(r1)) : static_cast<float>(r1),
          };
          std::memcpy(de, out, 8);
        } else if (fmt == GPUTEXTUREFORMAT_16_16_16_16) {
          float out[4];
          for (int k = 0; k < 4; ++k) {
            uint16_t r;
            std::memcpy(&r, se + k * 2, 2);
            r = BSwap16(r);
            out[k] = is_signed ? static_cast<float>(static_cast<int16_t>(r)) : static_cast<float>(r);
          }
          std::memcpy(de, out, 16);
        } else if (fmt == GPUTEXTUREFORMAT_8_8_8_8) {
          float out[4];
          for (int k = 0; k < 4; ++k) {
            out[k] = is_signed ? static_cast<float>(static_cast<int8_t>(se[k]))
                               : static_cast<float>(se[k]);
          }
          std::memcpy(de, out, 16);
        } else if (fmt == GPUTEXTUREFORMAT_2_10_10_10) {
          uint32_t raw = 0;
          std::memcpy(&raw, se, 4);
          uint32_t w = BSwap32(raw);
          const bool is_int = (e.type & 0x200u) != 0;
          const uint32_t w_swz = (e.type >> 19) & 7u;
          float out[4];
          if (is_signed) {
            auto s10 = [is_int](uint32_t v) -> float {
              int32_t s = static_cast<int32_t>(v << 22) >> 22;
              return is_int ? static_cast<float>(s) : std::max(-1.0f, static_cast<float>(s) * kInv511);
            };
            int32_t sw = static_cast<int32_t>(w) >> 30;
            out[0] = s10(w & 0x3FFu);
            out[1] = s10((w >> 10) & 0x3FFu);
            out[2] = s10((w >> 20) & 0x3FFu);
            out[3] = (w_swz == 5u) ? 1.0f
                     : (w_swz == 4u) ? 0.0f
                     : (is_int ? static_cast<float>(sw) : (sw == 1 ? 1.0f : (sw < 0 ? -1.0f : 0.0f)));
          } else {
            auto u10 = [is_int](uint32_t v) -> float {
              uint32_t u = v & 0x3FFu;
              return is_int ? static_cast<float>(u) : (static_cast<float>(u) * kInv1023);
            };
            uint32_t uw = (w >> 30) & 3u;
            out[0] = u10(w);
            out[1] = u10(w >> 10);
            out[2] = u10(w >> 20);
            out[3] = (w_swz == 5u) ? 1.0f
                     : (w_swz == 4u) ? 0.0f
                     : (is_int ? static_cast<float>(uw) : (static_cast<float>(uw) * kInv3));
          }
          std::memcpy(de, out, 16);
        } else if (fmt == GPUTEXTUREFORMAT_10_11_11) {
          uint32_t raw = 0;
          std::memcpy(&raw, se, 4);
          uint32_t w = BSwap32(raw);
          float out[4];
          if (is_signed) {
            int32_t sx = static_cast<int32_t>(w << 21) >> 21;
            int32_t sy = static_cast<int32_t>(w << 10) >> 21;
            int32_t sz = static_cast<int32_t>(w) >> 22;
            out[0] = std::max(-1.0f, static_cast<float>(sx) * kInv1023);
            out[1] = std::max(-1.0f, static_cast<float>(sy) * kInv1023);
            out[2] = std::max(-1.0f, static_cast<float>(sz) * kInv511);
            out[3] = 1.0f;
          } else {
            out[0] = static_cast<float>(w & 0x7FFu) * kInv2047;
            out[1] = static_cast<float>((w >> 11) & 0x7FFu) * kInv2047;
            out[2] = static_cast<float>((w >> 22) & 0x3FFu) * kInv1023;
            out[3] = 1.0f;
          }
          std::memcpy(de, out, 16);
        } else if (fmt == GPUTEXTUREFORMAT_11_11_10) {
          uint32_t raw = 0;
          std::memcpy(&raw, se, 4);
          uint32_t w = BSwap32(raw);
          float out[4];
          if (is_signed) {
            int32_t sx = static_cast<int32_t>(w << 22) >> 22;
            int32_t sy = static_cast<int32_t>(w << 11) >> 21;
            int32_t sz = static_cast<int32_t>(w) >> 21;
            out[0] = std::max(-1.0f, static_cast<float>(sx) * kInv511);
            out[1] = std::max(-1.0f, static_cast<float>(sy) * kInv1023);
            out[2] = std::max(-1.0f, static_cast<float>(sz) * kInv1023);
            out[3] = 1.0f;
          } else {
            out[0] = static_cast<float>(w & 0x3FFu) * kInv1023;
            out[1] = static_cast<float>((w >> 10) & 0x7FFu) * kInv2047;
            out[2] = static_cast<float>((w >> 21) & 0x7FFu) * kInv2047;
            out[3] = 1.0f;
          }
          std::memcpy(de, out, 16);
        }
      } else {
        const uint32_t sz = XenosDeclTypeByteSize(e.type);
        CopySwap32(de, se, sz);
      }
    }
  }
}

uint32_t BytesPerPixelOrBlock(DXGI_FORMAT fmt, bool& is_bc) {
  is_bc = false;
  switch (fmt) {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC4_UNORM:
      is_bc = true;
      return 8;
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC5_UNORM:
      is_bc = true;
      return 16;
    case DXGI_FORMAT_R8_UNORM:
      return 1;
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R16_UNORM:
    case DXGI_FORMAT_R16_FLOAT:
    case DXGI_FORMAT_B5G6R5_UNORM:
    case DXGI_FORMAT_B5G5R5A1_UNORM:
    case DXGI_FORMAT_B4G4R4A4_UNORM:
      return 2;
    case DXGI_FORMAT_R16G16B16A16_UNORM:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R32G32_FLOAT:
      return 8;
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
      return 16;
    default:
      return 4;
  }
}

DXGI_FORMAT ToSrgbFormat(DXGI_FORMAT fmt) {
  switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case DXGI_FORMAT_B8G8R8A8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case DXGI_FORMAT_BC1_UNORM: return DXGI_FORMAT_BC1_UNORM_SRGB;
    case DXGI_FORMAT_BC2_UNORM: return DXGI_FORMAT_BC2_UNORM_SRGB;
    case DXGI_FORMAT_BC3_UNORM: return DXGI_FORMAT_BC3_UNORM_SRGB;
    default: return fmt;
  }
}

DXGI_FORMAT ToSnormFormat(DXGI_FORMAT fmt) {
  switch (fmt) {
    case DXGI_FORMAT_R8_UNORM: return DXGI_FORMAT_R8_SNORM;
    case DXGI_FORMAT_R8G8_UNORM: return DXGI_FORMAT_R8G8_SNORM;
    case DXGI_FORMAT_R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_SNORM;
    case DXGI_FORMAT_R16_UNORM: return DXGI_FORMAT_R16_SNORM;
    case DXGI_FORMAT_R16G16_UNORM: return DXGI_FORMAT_R16G16_SNORM;
    case DXGI_FORMAT_R16G16B16A16_UNORM: return DXGI_FORMAT_R16G16B16A16_SNORM;
    case DXGI_FORMAT_BC4_UNORM: return DXGI_FORMAT_BC4_SNORM;
    case DXGI_FORMAT_BC5_UNORM: return DXGI_FORMAT_BC5_SNORM;
    default: return fmt;
  }
}

static bool XenosFormatNeedsCpuBlockDecode(uint32_t xenos_fmt) {
  return xenos_fmt == GPUTEXTUREFORMAT_DXT3A || xenos_fmt == GPUTEXTUREFORMAT_CTX1 ||
         xenos_fmt == GPUTEXTUREFORMAT_DXT3A_AS_1_1_1_1;
}

static uint32_t XenosSrcBytesPerPixelOrBlock(uint32_t xenos_fmt, DXGI_FORMAT dxgi_fmt,
                                             bool& is_bc) {
  if (XenosFormatNeedsCpuBlockDecode(xenos_fmt)) {
    is_bc = true;
    return 8;
  }
  return BytesPerPixelOrBlock(dxgi_fmt, is_bc);
}

static void DecodeXenosBlockRow(uint32_t xenos_fmt, const uint8_t* blocks, uint32_t mbw,
                                uint32_t mw, uint32_t mh, uint32_t by, uint8_t* dst,
                                uint32_t dst_row_pitch, bool is_signed = false) {
  const uint32_t base_y = by * 4u;
  if (xenos_fmt == GPUTEXTUREFORMAT_DXT3A) {
    for (uint32_t bx = 0; bx < mbw; ++bx) {
      const uint8_t* b = blocks + bx * 8u;
      const uint32_t base_x = bx * 4u;
      for (uint32_t r = 0; r < 4u && base_y + r < mh; ++r) {
        const uint16_t row_bits =
            static_cast<uint16_t>(b[r * 2u]) | (static_cast<uint16_t>(b[r * 2u + 1u]) << 8);
        uint8_t* out = dst + (base_y + r) * dst_row_pitch + base_x;
        for (uint32_t c = 0; c < 4u && base_x + c < mw; ++c) {
          const uint8_t nib = static_cast<uint8_t>((row_bits >> (c * 4u)) & 0xFu);
          out[c] = static_cast<uint8_t>((nib << 4) | nib);
        }
      }
    }
  } else if (xenos_fmt == GPUTEXTUREFORMAT_DXT3A_AS_1_1_1_1) {
    for (uint32_t bx = 0; bx < mbw; ++bx) {
      const uint8_t* b = blocks + bx * 8u;
      const uint32_t base_x = bx * 4u;
      for (uint32_t r = 0; r < 4u && base_y + r < mh; ++r) {
        const uint16_t row_bits =
            static_cast<uint16_t>(b[r * 2u]) | (static_cast<uint16_t>(b[r * 2u + 1u]) << 8);
        uint8_t* out = dst + (base_y + r) * dst_row_pitch + base_x * 4u;
        for (uint32_t c = 0; c < 4u && base_x + c < mw; ++c) {
          const uint8_t nib = static_cast<uint8_t>((row_bits >> (c * 4u)) & 0xFu);
          out[c * 4u + 0] = (nib & 1u) ? 255u : 0u;
          out[c * 4u + 1] = (nib & 2u) ? 255u : 0u;
          out[c * 4u + 2] = (nib & 4u) ? 255u : 0u;
          out[c * 4u + 3] = (nib & 8u) ? 255u : 0u;
        }
      }
    }
  } else if (xenos_fmt == GPUTEXTUREFORMAT_CTX1) {
    for (uint32_t bx = 0; bx < mbw; ++bx) {
      const uint8_t* b = blocks + bx * 8u;
      const uint32_t base_x = bx * 4u;
      uint8_t pr[4], pg[4];
      if (is_signed) {
        const int32_t r0 = static_cast<int8_t>(b[0]), g0 = static_cast<int8_t>(b[1]);
        const int32_t r1 = static_cast<int8_t>(b[2]), g1 = static_cast<int8_t>(b[3]);
        pr[0] = static_cast<uint8_t>(r0);
        pr[1] = static_cast<uint8_t>(r1);
        pr[2] = static_cast<uint8_t>((2 * r0 + r1) / 3);
        pr[3] = static_cast<uint8_t>((r0 + 2 * r1) / 3);
        pg[0] = static_cast<uint8_t>(g0);
        pg[1] = static_cast<uint8_t>(g1);
        pg[2] = static_cast<uint8_t>((2 * g0 + g1) / 3);
        pg[3] = static_cast<uint8_t>((g0 + 2 * g1) / 3);
      } else {
        const uint8_t r0 = b[0], g0 = b[1], r1 = b[2], g1 = b[3];
        pr[0] = r0;
        pr[1] = r1;
        pr[2] = static_cast<uint8_t>((2u * r0 + r1 + 1u) / 3u);
        pr[3] = static_cast<uint8_t>((r0 + 2u * r1 + 1u) / 3u);
        pg[0] = g0;
        pg[1] = g1;
        pg[2] = static_cast<uint8_t>((2u * g0 + g1 + 1u) / 3u);
        pg[3] = static_cast<uint8_t>((g0 + 2u * g1 + 1u) / 3u);
      }
      const uint32_t idx = static_cast<uint32_t>(b[4]) | (static_cast<uint32_t>(b[5]) << 8) |
                           (static_cast<uint32_t>(b[6]) << 16) |
                           (static_cast<uint32_t>(b[7]) << 24);
      for (uint32_t r = 0; r < 4u && base_y + r < mh; ++r) {
        uint8_t* out = dst + (base_y + r) * dst_row_pitch + base_x * 2u;
        for (uint32_t c = 0; c < 4u && base_x + c < mw; ++c) {
          const uint32_t code = (idx >> (2u * (r * 4u + c))) & 3u;
          out[c * 2u + 0] = pr[code];
          out[c * 2u + 1] = pg[code];
        }
      }
    }
  }
}

// Xbox 360 tiled address calculation (2D macro/micro tiling, standard Xenos layout)
uint32_t XenosTile2DOffset(uint32_t x, uint32_t y, uint32_t width_blocks, uint32_t bpb) {
  const uint32_t log_bpb = (bpb <= 1) ? 0 : (bpb <= 2) ? 1 : (bpb <= 4) ? 2 : (bpb <= 8) ? 3 : 4;
  const uint32_t aligned_w = (width_blocks + 31u) & ~31u;
  const uint32_t macro = ((x >> 5) + (y >> 5) * (aligned_w >> 5)) << (log_bpb + 7);
  const uint32_t micro = (((x & 7) + ((y & 6) << 2)) << log_bpb);
  const uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15u) + ((y & 8) << (3 + log_bpb)) +
                          ((y & 1) << 4);
  return (((offset & ~511u) << 3) + ((offset & 448u) << 2) + (offset & 63u) +
          ((y & 16) << 7) + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >>
         log_bpb;
}

#if defined(__x86_64__) || defined(_M_X64)
#if defined(__clang__) || defined(__GNUC__)
__attribute__((target("ssse3")))
#endif
inline void CopySwap16BRunSsse3(uint8_t* dst, const uint8_t* src, uint8_t mode) {
  const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src));
  __m128i out = v;
  if (mode == 1u) {
    const __m128i mask = _mm_setr_epi8(1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
    out = _mm_shuffle_epi8(v, mask);
  } else if (mode == 2u) {
    const __m128i mask = _mm_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    out = _mm_shuffle_epi8(v, mask);
  } else if (mode == 3u) {
    const __m128i mask = _mm_setr_epi8(2, 3, 0, 1, 6, 7, 4, 5, 10, 11, 8, 9, 14, 15, 12, 13);
    out = _mm_shuffle_epi8(v, mask);
  }
  _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), out);
}
#endif

// Untile one row of a Xenos 2D tiled texture and fuse endian byte-swapping directly into `dst`.
// Eliminates the intermediate scratch pass and second memcpy when writing to upload memory.
void UntileAndSwapRow(uint8_t* dst, const uint8_t* src, uint32_t src_bytes, uint32_t px,
                      uint32_t py, uint32_t width_blocks, uint32_t src_width_blocks, uint32_t bpb,
                      uint8_t endian, bool is_bc) {
  uint8_t mode = endian & 3u;
  if (mode == 0u && is_bc) mode = 1u;
  const bool pow2_bpb = (bpb == 1u || bpb == 2u || bpb == 4u || bpb == 8u || bpb == 16u);
  if (!pow2_bpb) {
    for (uint32_t x = 0; x < width_blocks; ++x) {
      const uint32_t off = XenosTile2DOffset(px + x, py, src_width_blocks, bpb) * bpb;
      if (off + bpb <= src_bytes) {
        CopySwapByEndian(endian, is_bc, dst + x * bpb, src + off, bpb);
      } else {
        std::memset(dst + x * bpb, 0, bpb);
      }
    }
    return;
  }

  const uint32_t log_bpb = (bpb == 1u) ? 0u : (bpb == 2u) ? 1u : (bpb == 4u) ? 2u : (bpb == 8u) ? 3u : 4u;
  const uint32_t aligned_w = (src_width_blocks + 31u) & ~31u;
  const uint32_t macro_y = (py >> 5) * (aligned_w >> 5);
  const uint32_t micro_y = ((py & 6u) << 2) << log_bpb;
  const uint32_t y_add = ((py & 8u) << (3u + log_bpb)) + ((py & 1u) << 4);
  const uint32_t y16 = (py & 16u) << 7;
  const uint32_t bank_y = (py & 8u) >> 2;
  const uint32_t chunk_elems = (bpb == 1u) ? 8u : (16u / bpb);
  const uint32_t chunk_bytes = chunk_elems * bpb;
  const uint32_t chunk_mask = chunk_elems - 1u;
#if defined(__x86_64__) || defined(_M_X64)
  const bool use_ssse3 = (chunk_bytes == 16u) && CpuHasSsse3();
#endif

  auto BlockByteOff = [&](uint32_t x_eff) -> uint32_t {
    const uint32_t macro = ((x_eff >> 5) + macro_y) << (log_bpb + 7u);
    const uint32_t micro = micro_y + ((x_eff & 7u) << log_bpb);
    const uint32_t offset = macro + ((micro & ~15u) << 1) + (micro & 15u) + y_add;
    return ((offset & ~511u) << 3) + ((offset & 448u) << 2) + (offset & 63u) + y16 +
           (((bank_y + (x_eff >> 3)) & 3u) << 6);
  };

  uint32_t x = 0;
  while (x < width_blocks) {
    const uint32_t x_eff = px + x;
    if ((x_eff & chunk_mask) == 0u && x + chunk_elems <= width_blocks) {
      const uint32_t off = BlockByteOff(x_eff);
      uint8_t* out = dst + x * bpb;
      if (off + chunk_bytes <= src_bytes) {
#if defined(__x86_64__) || defined(_M_X64)
        if (use_ssse3) {
          CopySwap16BRunSsse3(out, src + off, mode);
          x += chunk_elems;
          continue;
        }
#endif
        CopySwapByEndian(endian, is_bc, out, src + off, chunk_bytes);
      } else {
        std::memset(out, 0, chunk_bytes);
      }
      x += chunk_elems;
    } else {
      const uint32_t off = BlockByteOff(x_eff);
      uint8_t* out = dst + x * bpb;
      if (off + bpb <= src_bytes) {
        CopySwapByEndian(endian, is_bc, out, src + off, bpb);
      } else {
        std::memset(out, 0, bpb);
      }
      ++x;
    }
  }
}

// Computes block offset (x_blocks, y_blocks) of mip level `mip` inside Xbox 360's packed mip tail
// tile (active when packed_mips is set and min(width, height) >> mip <= 16).
static bool XenosPackedMipOffset(uint32_t width, uint32_t height, bool is_bc, uint32_t mip,
                                 uint32_t& x_blocks, uint32_t& y_blocks) {
  auto log2_ceil = [](uint32_t v) -> uint32_t {
    uint32_t l = 0;
    uint32_t p = 1;
    while (p < v && l < 16u) {
      p <<= 1;
      ++l;
    }
    return l;
  };
  const uint32_t log2_w = log2_ceil(width);
  const uint32_t log2_h = log2_ceil(height);
  const uint32_t log2_min = std::min(log2_w, log2_h);
  if (log2_min > 4u + mip) {
    x_blocks = 0;
    y_blocks = 0;
    return false;
  }
  const uint32_t packed_base = (log2_min > 4u) ? (log2_min - 4u) : 0u;
  const uint32_t packed_mip = mip - packed_base;
  uint32_t px = 0, py = 0;
  if (packed_mip < 3u) {
    if (log2_w > log2_h) {
      py = 16u >> packed_mip;
    } else {
      px = 16u >> packed_mip;
    }
  } else {
    if (log2_w > log2_h) {
      px = (1u << (log2_w - packed_base)) >> (packed_mip - 2u);
    } else {
      py = (1u << (log2_h - packed_base)) >> (packed_mip - 2u);
    }
  }
  x_blocks = is_bc ? (px >> 2) : px;
  y_blocks = is_bc ? (py >> 2) : py;
  return true;
}

uint32_t SystemHeapAllocGuest(uint32_t size) {
  auto* rt = REX_RUNTIME();
  return rt ? rt->GetGuestHeap().SystemHeapAlloc(size) : 0u;
}

void SystemHeapFreeGuest(uint32_t addr) {
  if (!addr) return;
  auto* rt = REX_RUNTIME();
  if (rt) rt->GetGuestHeap().SystemHeapFree(addr);
}

uint32_t CurrentGuestLR() {
  auto* ts = rex::kernel::ThreadState::Get();
  return (ts && ts->GetContext()) ? static_cast<uint32_t>(ts->GetContext()->lr) : 0u;
}

std::atomic<uint32_t> g_last_op_lr{0};
std::atomic<rex::kernel::ThreadState*> g_render_thread_state{nullptr};

struct OpGuard {
  std::atomic<const char*>& op;
  std::atomic<bool>& in;
  OpGuard(std::atomic<const char*>& o, std::atomic<bool>& i, const char* name) : op(o), in(i) {
    op.store(name, std::memory_order_relaxed);
    g_last_op_lr.store(CurrentGuestLR(), std::memory_order_relaxed);
    in.store(true, std::memory_order_relaxed);
  }
  ~OpGuard() { in.store(false, std::memory_order_relaxed); }
};

}  // namespace

NativeD3DDevice& NativeD3DDevice::Instance() {
  static NativeD3DDevice instance;
  return instance;
}

uint32_t NativeD3DDevice::AllocGuestStruct(uint32_t size, uint32_t res_type) {
  uint32_t addr = SystemHeapAllocGuest(size);
  if (addr && guest_base_) {
    std::memset(guest_base_ + addr, 0, size);
    // D3DResource::Common = res_type | 0x00010000 (CPU cached/valid)
    WriteBE32(guest_base_, addr + 0, (res_type & 0xFu) | 0x00010000u);
    // D3DResource::ReferenceCount = 1
    WriteBE32(guest_base_, addr + 4, 1);
  }
  return addr;
}

uint32_t NativeD3DDevice::GetFetchSamplerIndex(uint32_t fetch_slot,
                                               uint32_t aniso_preset_override,
                                               const uint8_t* dev_ptr_override) {
  const uint8_t* dp = dev_ptr_override ? dev_ptr_override : ActiveCDevicePtr();
  if (!dp) return default_sampler_.index;
  // Texture fetch constants live at CDevice + 1152 + slot * 24 (6 DWORDs each), verified from
  // D3DDevice_SetTexture (sub_8291B6E0: (slot + 48) * 24). The sampler-state setters write the
  // clamp bits (dw0[10..18]) and filter bits (dw3[19..27]) there directly.
  const uint8_t* fc_p = dp + CDeviceOffset::kFetchConstants + fetch_slot * 24u;
  auto LoadBE = [](const uint8_t* p) -> uint32_t {
    uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return BSwap32(v);
  };
  const uint32_t dw0 = LoadBE(fc_p + 0);
  const uint32_t dw3 = LoadBE(fc_p + 12);
  const uint32_t dw4 = LoadBE(fc_p + 16);
  const uint32_t clamp_x = (dw0 >> 10) & 7u;
  const uint32_t clamp_y = (dw0 >> 13) & 7u;
  const uint32_t clamp_z = (dw0 >> 16) & 7u;
  const uint32_t mag = (dw3 >> 19) & 3u;
  const uint32_t min = (dw3 >> 21) & 3u;
  const uint32_t mip = (dw3 >> 23) & 3u;
  const uint32_t lod_bias_bits = (dw4 >> 12) & 0x3FFu;
  const uint32_t guest_aniso = (dw4 >> 19) & 7u;
  const uint32_t aniso_preset = (aniso_preset_override != UINT32_MAX)
                                    ? aniso_preset_override
                                    : aniso_preset_.load(std::memory_order_acquire);
  const uint64_t key = static_cast<uint64_t>(clamp_x) | (static_cast<uint64_t>(clamp_y) << 3) |
                       (static_cast<uint64_t>(clamp_z) << 6) | (static_cast<uint64_t>(mag) << 9) |
                       (static_cast<uint64_t>(min) << 11) | (static_cast<uint64_t>(mip) << 13) |
                       (static_cast<uint64_t>(lod_bias_bits) << 15) |
                       (static_cast<uint64_t>(guest_aniso) << 25) |
                       (static_cast<uint64_t>(aniso_preset) << 28);
  if (fetch_slot < 20u && last_sampler_valid_[fetch_slot] && last_sampler_key_[fetch_slot] == key) {
    return last_sampler_idx_[fetch_slot];
  }
  if (auto it = sampler_cache_.find(key); it != sampler_cache_.end()) {
    if (fetch_slot < 20u) {
      last_sampler_key_[fetch_slot] = key;
      last_sampler_idx_[fetch_slot] = it->second.index;
      last_sampler_valid_[fetch_slot] = true;
    }
    return it->second.index;
  }

  auto& backend = D3D12Backend::Instance();
  DescriptorHandle h = backend.AllocateSampler();
  if (!h.valid()) return default_sampler_.index;
  auto addr = [](uint32_t c) {
    switch (c) {
      case 0: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
      case 1: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
      case 2:
      case 4: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
      case 6: return D3D12_TEXTURE_ADDRESS_MODE_BORDER;
      default: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR_ONCE;
    }
  };
  // 0 = point, 1 = linear, 2 = basemap (mip only), 3 = use fetch-constant default (linear).
  const bool mag_lin = (mag == 1 || mag == 3);
  const bool min_lin = (min == 1 || min == 3);
  const bool mip_lin = (mip == 1 || mip == 3);
  uint32_t max_aniso = 1u;
  if (mag_lin && min_lin && mip != 2u) {
    switch (aniso_preset) {
      case 1: max_aniso = 2u; break;
      case 2: max_aniso = 4u; break;
      case 3: max_aniso = 8u; break;
      case 4: max_aniso = 16u; break;
      default:  // 0 = XBOX (use guest fetch constant's AnisoFilter)
        switch (guest_aniso) {
          case 2: max_aniso = 2u; break;
          case 3: max_aniso = 4u; break;
          case 4: max_aniso = 8u; break;
          case 5: max_aniso = 16u; break;
          default: max_aniso = 1u; break;
        }
        break;
    }
  }
  D3D12_SAMPLER_DESC sd{};
  if (max_aniso > 1u) {
    sd.Filter = D3D12_FILTER_ANISOTROPIC;
    sd.MaxAnisotropy = max_aniso;
  } else {
    sd.Filter = D3D12_ENCODE_BASIC_FILTER(
        min_lin ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT,
        mag_lin ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT,
        mip_lin ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT,
        D3D12_FILTER_REDUCTION_TYPE_STANDARD);
    sd.MaxAnisotropy = 1;
  }
  sd.AddressU = addr(clamp_x);
  sd.AddressV = addr(clamp_y);
  sd.AddressW = addr(clamp_z);
  const int32_t lod_bias_signed = static_cast<int32_t>(lod_bias_bits << 22) >> 22;
  sd.MipLODBias = std::clamp(static_cast<float>(lod_bias_signed) * (1.0f / 32.0f), -16.0f, 15.99f);
  sd.MaxLOD = (mip == 2) ? 0.0f : D3D12_FLOAT32_MAX;  // basemap = top level only
  backend.device()->CreateSampler(&sd, h.cpu);
  sampler_cache_[key] = h;
  if (fetch_slot < 20u) {
    last_sampler_key_[fetch_slot] = key;
    last_sampler_idx_[fetch_slot] = h.index;
    last_sampler_valid_[fetch_slot] = true;
  }
  return h.index;
}

void NativeD3DDevice::EnsureDefaultSamplers() {
  if (defaults_created_) return;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized()) return;

  default_sampler_ = backend.AllocateSampler();
  D3D12_SAMPLER_DESC sd{};
  sd.Filter = D3D12_FILTER_ANISOTROPIC;
  sd.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  sd.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  sd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
  sd.MaxAnisotropy = 16;
  sd.MaxLOD = D3D12_FLOAT32_MAX;
  if (default_sampler_.valid()) {
    backend.device()->CreateSampler(&sd, default_sampler_.cpu);
  }

  point_sampler_ = backend.AllocateSampler();
  D3D12_SAMPLER_DESC psd{};
  psd.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
  psd.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  psd.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  psd.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
  psd.MaxLOD = D3D12_FLOAT32_MAX;
  if (point_sampler_.valid()) {
    backend.device()->CreateSampler(&psd, point_sampler_.cpu);
  }

  default_null_srv_ = backend.AllocateSrv();
  D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
  srvd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
  srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srvd.Texture2D.MipLevels = 1;
  if (default_null_srv_.valid()) {
    backend.device()->CreateShaderResourceView(nullptr, &srvd, default_null_srv_.cpu);
  }

  default_null_srv_3d_ = backend.AllocateSrv();
  D3D12_SHADER_RESOURCE_VIEW_DESC srvd3d{};
  srvd3d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  srvd3d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
  srvd3d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srvd3d.Texture3D.MipLevels = 1;
  if (default_null_srv_3d_.valid()) {
    backend.device()->CreateShaderResourceView(nullptr, &srvd3d, default_null_srv_3d_.cpu);
  }

  default_null_srv_cube_ = backend.AllocateSrv();
  D3D12_SHADER_RESOURCE_VIEW_DESC srvdcube{};
  srvdcube.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  srvdcube.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
  srvdcube.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  srvdcube.TextureCube.MipLevels = 1;
  if (default_null_srv_cube_.valid()) {
    backend.device()->CreateShaderResourceView(nullptr, &srvdcube, default_null_srv_cube_.cpu);
  }

  // Zero-filled 64-byte dummy VB bound on slot 15 to satisfy any VS input semantic
  // not provided by the guest D3DVertexDeclaration (e.g. TEXCOORD2 on Xbox 360).
  {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = 64;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (SUCCEEDED(backend.device()->CreateCommittedResource(
            &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&dummy_zero_vb_)))) {
      void* p = nullptr;
      D3D12_RANGE rr{0, 0};
      if (SUCCEEDED(dummy_zero_vb_->Map(0, &rr, &p)) && p) {
        std::memset(p, 0, 64);
        dummy_zero_vb_->Unmap(0, nullptr);
      }
      dummy_zero_vb_addr_ = dummy_zero_vb_->GetGPUVirtualAddress();
    }
  }

  defaults_created_ = true;
}

uint32_t NativeD3DDevice::CreateDevice(uint32_t /*adapter*/, uint32_t /*device_type*/,
                                       uint32_t /*focus_window*/, uint32_t /*behavior_flags*/,
                                       uint32_t present_params_addr, uint32_t pp_device_addr) {
  std::lock_guard<std::mutex> lock(mutex_);

  uint32_t bb_w = 1280, bb_h = 720;
  if (present_params_addr && guest_base_) {
    uint32_t w = ReadBE32(guest_base_, present_params_addr + 0);
    uint32_t h = ReadBE32(guest_base_, present_params_addr + 4);
    if (w >= 320 && w <= 4096) bb_w = w;
    if (h >= 240 && h <= 4096) bb_h = h;
  }

  // Allocate guest CDevice struct (24448 bytes) so inlined d3d9ltcg writes never fault.
  if (!device_guest_addr_) {
    device_guest_addr_ = SystemHeapAllocGuest(CDeviceOffset::kSize);
    if (device_guest_addr_ && guest_base_) {
      std::memset(guest_base_ + device_guest_addr_, 0, CDeviceOffset::kSize);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRefCount, 1);
      // Give inlined ring-buffer checks a valid dummy scratch range so they don't null-deref or spin
      dummy_ring_addr_ = SystemHeapAllocGuest(64 * 1024);
      if (dummy_ring_addr_) {
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRingPtr, dummy_ring_addr_);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRingWriteLimit, dummy_ring_addr_ + 60 * 1024);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRingLimit, dummy_ring_addr_ + 60 * 1024);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRingAltPtr, dummy_ring_addr_);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRingAltLimit, dummy_ring_addr_ + 60 * 1024);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRingAltBase, dummy_ring_addr_);
      } else {
        REXLOG_ERROR("NativeD3DDevice: failed to allocate dummy ring buffer");
      }

      // Disable pre-recorded Xbox 360 D3DCommandBuffer playback (g_EnableCommandBuffers at 0x8309CF0C)
      // so Crackdown 2 renders 3D world geometry through its built-in direct D3D9 draw path.
      WriteBE32(guest_base_, 0x8309CF0Cu, 0u);

      // Populate Xbox 360 kernel VdGlobalDevice (*(*(uint32_t*)0x82000660)) with our CDevice*
      // so any unhooked d3d9ltcg helper (e.g. IsFencePending / IsBusy) never reads NULL+10908.
      const uint32_t vd_global_dev_slot = ReadBE32(guest_base_, 0x82000660u);
      if (vd_global_dev_slot >= 0x10000u && vd_global_dev_slot < 0xF0000000u) {
        WriteBE32(guest_base_, vd_global_dev_slot, device_guest_addr_);
      }

      // Point CDevice + 10896 (m_pLastCompletedFence) at a live 4-byte fence word so inlined
      // IsFencePending / IsBusy checks never null-deref or spin forever.
      completed_fence_addr_ = SystemHeapAllocGuest(16);
      if (completed_fence_addr_) {
        WriteBE32(guest_base_, completed_fence_addr_, 0);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kCompletedFencePtr, completed_fence_addr_);
      }

      // Initialize hardware RB_BLENDCONTROL0..3 and software blend cache to default (ONE, ADD, ZERO)
      // so both unhooked d3d9ltcg setters and inlined CDevice blend writes stay 100% consistent.
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendControl0, 0x00010001u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendControl1, 0x00010001u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendControl2, 0x00010001u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendControl3, 0x00010001u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kBlendControl, 0x00010001u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kAlphaBlendEnable, 0u);
      // Initialize RB_BLEND_RED/GREEN/BLUE/ALPHA (+10464..10476: 1.0f = D3DRS_BLENDFACTOR 0xFFFFFFFF),
      // RB_STENCILREFMASK_BF (+10492) & RB_STENCILREFMASK (+10496: ref=0, mask=0xFF, writemask=0xFF),
      // and RB_COLOR_MASK (+10460: 0xFFFF = RGBA enabled on all 4 RTs; +12036..12048 = 0xF).
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendRed, 0x3F800000u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendGreen, 0x3F800000u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendBlue, 0x3F800000u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbBlendAlpha, 0x3F800000u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbStencilRefMaskBf, 0x00FFFF00u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbStencilRefMask, 0x00FFFF00u);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbAlphaRef, 0x00000000u);  // RB_ALPHA_REF = 0.0f
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbColorControlReg, 0x00000007u);  // RB_COLORCONTROL: alpha test off, ALWAYS
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRbColorMask, 0x0000FFFFu);
      // PA_SU_SC_MODE_CNTL (+10568): 0x6 = CULL_BACK | FACE_CW (D3DCULL_CCW default)
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kPaSuScModeCntl, 0x00000006u);
      // PA_CL_VTE_CNTL (+10572): 0x43F (1087) = D3DRS_VIEWPORTENABLE TRUE (0x400 = FALSE)
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kPaClVteCntl, 0x0000043Fu);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kColorWriteEnable0, 0xFu);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kColorWriteEnable1, 0xFu);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kColorWriteEnable2, 0xFu);
      WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kColorWriteEnable3, 0xFu);

      // Populate CDevice's RenderState (101 entries) and SamplerState (20 entries)
      // function-pointer dispatch tables from Crackdown 2's static .rdata tables
      // (matching sub_82927940) so indirect SetRenderState/SetSamplerState calls succeed.
      constexpr uint32_t kRenderStateTableAddr = 0x8308F8C8u;
      for (uint32_t i = 0; i < 101; ++i) {
        const uint32_t entry = kRenderStateTableAddr + i * 12u;
        const uint32_t getter = ReadBE32(guest_base_, entry + 0);
        const uint32_t setter = ReadBE32(guest_base_, entry + 4);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRenderStateSetters + i * 4u, setter);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kRenderStateGetters + i * 4u, getter);
      }
      constexpr uint32_t kSamplerStateTableAddr = 0x8308FD88u;
      for (uint32_t i = 0; i < 20; ++i) {
        const uint32_t entry = kSamplerStateTableAddr + i * 12u;
        const uint32_t getter = ReadBE32(guest_base_, entry + 0);
        const uint32_t setter = ReadBE32(guest_base_, entry + 4);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kSamplerStateSetters + i * 4u, setter);
        WriteBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kSamplerStateGetters + i * 4u, getter);
      }
    }
  }

  if (pp_device_addr && guest_base_) {
    WriteBE32(guest_base_, pp_device_addr, device_guest_addr_);
  }

  guest_width_ = bb_w;
  guest_height_ = bb_h;
  viewport_ = {0.0f, 0.0f, static_cast<float>(bb_w), static_cast<float>(bb_h), 0.0f, 1.0f};
  scissor_ = {0, 0, static_cast<int32_t>(bb_w), static_cast<int32_t>(bb_h), false};

  if (!D3D12Backend::Instance().EnsureInitialized()) {
    REXLOG_ERROR("NativeD3DDevice: D3D12Backend::EnsureInitialized failed");
  } else {
    D3D12Backend::Instance().SetGuestHeapFreeCallback(SystemHeapFreeGuest);
    EnsurePhaseBInitialized();
    EnsurePsoLibraryInitialized();
  }
  REXLOG_INFO("NativeD3DDevice: CreateDevice -> guest 0x{:08X} ({}x{})", device_guest_addr_, bb_w, bb_h);
  return 0;  // D3D_OK
}

void NativeD3DDevice::SetPhysicalMemoryBase(uint8_t* base) {
  phys_base_ = base;
  g_phys_base.store(base, std::memory_order_release);
}

uint32_t NativeD3DDevice::ReleaseDevice(uint32_t /*device_addr*/) {
  std::lock_guard<std::mutex> lock(mutex_);
  REXLOG_INFO("NativeD3DDevice: ReleaseDevice");
  return 0;
}

uint32_t NativeD3DDevice::CreateVertexBuffer(uint32_t length, uint32_t usage) {
  uint32_t obj = AllocGuestStruct(32, D3DRTYPE_VERTEXBUFFER);
  if (!obj) return 0;
  uint32_t alloc_size = std::max(length, 64u);
  if (alloc_size > 0xFFFFFFFCu) {
    SystemHeapFreeGuest(obj);
    return 0;
  }
  uint32_t data = SystemHeapAllocGuest(alloc_size);
  if (!data || !guest_base_) {
    if (data) SystemHeapFreeGuest(data);
    SystemHeapFreeGuest(obj);
    return 0;
  }
  std::memset(guest_base_ + data, 0, alloc_size);
  WriteBE32(guest_base_, obj + 24, (data & ~3u) | 3u);
  WriteBE32(guest_base_, obj + 28, (alloc_size + 3u) / 4u);
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      guest_vbs_[obj] = {data, alloc_size, false, true, true};
      guest_vbs_count_.store(static_cast<uint32_t>(guest_vbs_.size()), std::memory_order_release);
      WriteGuestBufCacheSlot(guest_vb_lookup_cache_[GuestVbCacheSlot(obj)], obj, data, alloc_size,
                             1u, 0u);
    }
    backend.cmd_ring().PushUnlocked(CmdOp::kDevRegisterVb,
                                    CmdDevRegisterVb{obj, data, alloc_size, usage, 1u, 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  vertex_buffers_[obj] = {obj, data, alloc_size, usage, true, true};
  {
    const size_t hvi = HotVbIndex(obj);
    if (hot_vb_addr_[hvi] == obj) { hot_vb_addr_[hvi] = 0; hot_vb_ptr_[hvi] = nullptr; }
  }
  return obj;
}

uint32_t NativeD3DDevice::CreateIndexBuffer(uint32_t length, uint32_t usage, uint32_t format) {
  (void)usage;
  uint32_t obj = AllocGuestStruct(32, D3DRTYPE_INDEXBUFFER);
  if (!obj) return 0;
  uint32_t alloc_size = std::max(length, 64u);
  uint32_t data = SystemHeapAllocGuest(alloc_size);
  if (!data || !guest_base_) {
    if (data) SystemHeapFreeGuest(data);
    SystemHeapFreeGuest(obj);
    return 0;
  }
  std::memset(guest_base_ + data, 0, alloc_size);
  WriteBE32(guest_base_, obj + 24, data);
  WriteBE32(guest_base_, obj + 28, alloc_size);
  // Xbox 360 D3DFMT_INDEX16 = 0x1 (bit 2 == 0), D3DFMT_INDEX32 = 0x4 / 102 (bit 2 == 1)
  bool is_32 = (format & 4u) != 0;
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      guest_ibs_[obj] = {data, alloc_size, is_32, true, true};
      guest_ibs_count_.store(static_cast<uint32_t>(guest_ibs_.size()), std::memory_order_release);
      WriteGuestBufCacheSlot(guest_ib_lookup_cache_[GuestIbCacheSlot(obj)], obj, data, alloc_size,
                             1u, static_cast<uint8_t>(is_32 ? 1u : 0u));
    }
    backend.cmd_ring().PushUnlocked(
        CmdOp::kDevRegisterIb,
        CmdDevRegisterIb{obj, data, alloc_size, static_cast<uint8_t>(is_32 ? 1u : 0u), 1u, 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  index_buffers_[obj] = {obj, data, alloc_size, is_32, true, true};
  if (hot_ib_addr_ == obj) { hot_ib_addr_ = 0; hot_ib_ptr_ = nullptr; }
  return obj;
}

uint32_t NativeD3DDevice::CreateTexture(uint32_t width, uint32_t height, uint32_t depth,
                                        uint32_t levels, uint32_t /*usage*/, uint32_t format,
                                        uint32_t /*res_type*/) {
  uint32_t obj = AllocGuestStruct(56, D3DRTYPE_TEXTURE);
  if (!obj) return 0;

  width = std::max(width, 1u);
  height = std::max(height, 1u);
  depth = std::max(depth, 1u);
  levels = std::max(levels, 1u);
  DXGI_FORMAT dxgi = XenosTextureFormatToDXGI(format, false);
  bool is_bc = false;
  uint32_t bpb = BytesPerPixelOrBlock(dxgi, is_bc);
  uint32_t bw = is_bc ? std::max(1u, (width + 3u) / 4u) : width;
  uint32_t bh = is_bc ? std::max(1u, (height + 3u) / 4u) : height;
  // Align up to 32-block Xenos tile boundaries and account for mip chain + cubemap faces
  uint64_t aligned_bw = (static_cast<uint64_t>(bw) + 31u) & ~31ull;
  uint64_t aligned_bh = (static_cast<uint64_t>(bh) + 31u) & ~31ull;
  uint64_t total = aligned_bw * aligned_bh * depth * bpb;
  if (levels > 1) total = (total * 3) / 2;
  uint32_t data_bytes = static_cast<uint32_t>(std::clamp<uint64_t>(total, 4096u, 32u * 1024u * 1024u));

  const bool is_tiled = ((format >> 8) & 1u) != 0;
  const uint8_t sign_mask = static_cast<uint8_t>((format >> 9) & 0xFFu);
  uint32_t data = SystemHeapAllocGuest(data_bytes);
  if (data && guest_base_) {
    std::memset(guest_base_ + data, 0, data_bytes);
    const uint32_t pitch_blocks = (width + 31u) / 32u;
    const uint32_t dw0 = 2u | (static_cast<uint32_t>(sign_mask) << 2) |
                         ((pitch_blocks & 0x1FFu) << 22) | (is_tiled ? 0x80000000u : 0u);
    const uint32_t dw1 = (data & 0xFFFFF000u) | (format & 0xFFu);
    const uint32_t dw2 = ((width - 1u) & 0x1FFFu) | (((height - 1u) & 0x1FFFu) << 13);
    const uint32_t dw3 = ((format >> 18) & 0xFFFu) << 1;
    const uint32_t dw5 = (1u << 9);  // Dimension = 2D (bits 9..10)
    WriteBE32(guest_base_, obj + 28, dw0);
    WriteBE32(guest_base_, obj + 32, dw1);
    WriteBE32(guest_base_, obj + 36, dw2);
    WriteBE32(guest_base_, obj + 40, dw3);
    WriteBE32(guest_base_, obj + 44, 0);
    WriteBE32(guest_base_, obj + 48, dw5);
  }

  const uint32_t swizzle = XenosD3DFormatToComponentMapping(format);
  const uint8_t endian = static_cast<uint8_t>((format >> 6) & 3u);
  const bool owns_data = (data != 0);
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      guest_texs_.insert(obj);
    }
    backend.cmd_ring().PushUnlocked(
        CmdOp::kDevRegisterTex,
        CmdDevRegisterTex{obj, data, width, height, depth, levels, format & 0x3Fu,
                          static_cast<uint32_t>(dxgi), swizzle, endian, sign_mask,
                          static_cast<uint8_t>(is_tiled ? 1u : 0u), 1u,
                          static_cast<uint8_t>(owns_data ? 1u : 0u),
                          owns_data ? data_bytes : 0u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  GuestTexture tex{};
  tex.guest_obj = obj;
  tex.data_addr = data;
  tex.width = width;
  tex.height = height;
  tex.depth = depth;
  tex.levels = levels;
  tex.xenos_format = format & 0x3Fu;
  tex.dxgi_format = dxgi;
  tex.swizzle = swizzle;
  tex.endian = endian;
  tex.sign_mask = sign_mask;
  tex.tiled = is_tiled;
  tex.is_physical = false;
  tex.owns_guest_obj = true;
  tex.owns_guest_data = owns_data;
  tex.owned_data_bytes = owns_data ? data_bytes : 0u;
  textures_[obj] = std::move(tex);
  return obj;
}

uint32_t NativeD3DDevice::CreateSurface(uint32_t width, uint32_t height, uint32_t format,
                                        uint32_t /*multisample*/, uint32_t /*params_addr*/) {
  uint32_t obj = AllocGuestStruct(48, D3DRTYPE_SURFACE);
  if (!obj) return 0;

  width = std::max(width, 1u);
  height = std::max(height, 1u);
  uint32_t gpu_fmt = format & 0x3Fu;
  bool is_depth = (gpu_fmt == GPUTEXTUREFORMAT_24_8 || gpu_fmt == GPUTEXTUREFORMAT_24_8_FLOAT);
  DXGI_FORMAT dxgi = XenosTextureFormatToDXGI(format, is_depth);

  // Populate Xbox 360 D3DSurface header fields (+36 = encoded width/height, +40 = D3DFORMAT)
  // matching XGSetSurfaceHeader (sub_8291AB98) so guest inspection and GetOrDiscoverSurface match.
  if (guest_base_) {
    const uint32_t size_word =
        (((width - 1u) & 0x3FFFu) << 18) | (((height - 1u) & 0x7FFFu) << 3);
    WriteBE32(guest_base_, obj + 36, size_word);
    WriteBE32(guest_base_, obj + 40, format);
  }

  uint32_t surf_h = height;
  uint32_t tile_h = 0;
  if (width == guest_width_ / 2u && height < guest_height_ / 2u && height >= 200u) {
    tile_h = height;
    surf_h = guest_height_ / 2u;
  }
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      guest_surfs_[obj] = {width, surf_h, tile_h};
    }
    backend.cmd_ring().PushUnlocked(
        CmdOp::kDevRegisterSurf,
        CmdDevRegisterSurf{obj, width, surf_h, tile_h, gpu_fmt, static_cast<uint32_t>(dxgi),
                           static_cast<uint8_t>(is_depth ? 1u : 0u), 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  GuestSurface surf{};
  surf.guest_obj = obj;
  surf.width = width;
  surf.height = surf_h;
  surf.tile_height = tile_h;
  surf.xenos_format = gpu_fmt;
  surf.dxgi_format = dxgi;
  surf.is_depth = is_depth;
  surf.owns_guest_obj = true;
  surfaces_[obj] = std::move(surf);
  depth_mirror_dirty_ = true;
  return obj;
}

uint32_t NativeD3DDevice::CreateVertexDeclaration(uint32_t elements_addr) {
  if (!elements_addr || !guest_base_) return 0;

  std::vector<VertexElementDesc> elems;
  uint32_t cursor = elements_addr;
  for (uint32_t i = 0; i < 64; ++i) {
    uint16_t stream = ReadBE16(guest_base_, cursor + 0);
    if (stream == 0x00FFu) break;
    VertexElementDesc e{};
    e.stream = stream;
    e.offset = ReadBE16(guest_base_, cursor + 2);
    e.type = ReadBE32(guest_base_, cursor + 4);
    e.method = *GuestVirtPtr(guest_base_, cursor + 8);
    e.usage = *GuestVirtPtr(guest_base_, cursor + 9);
    e.usage_index = *GuestVirtPtr(guest_base_, cursor + 10);
    elems.push_back(e);
    cursor += 12;  // Xbox 360 D3DVERTEXELEMENT9 is 12 bytes
  }

  const uint32_t struct_size = 52u + static_cast<uint32_t>(elems.size() + 1) * 12u;
  uint32_t obj = AllocGuestStruct(struct_size, D3DRTYPE_VERTEXDECLARATION);
  if (!obj) return 0;
  WriteBE32(guest_base_, obj + 24, static_cast<uint32_t>(elems.size()));
  const size_t copy_elems = elems.size() < 64u ? (elems.size() + 1u) : 64u;
  std::memcpy(GuestVirtPtr(guest_base_, obj + 52), GuestVirtPtr(guest_base_, elements_addr),
              copy_elems * 12u);

  GuestVertexDecl decl{};
  decl.guest_obj = obj;
  decl.owns_guest_obj = true;
  decl.elements = std::move(elems);
  decl.expanded_offsets.resize(decl.elements.size(), 0);
  decl.used_stream_mask = 0u;
  uint32_t cur_off = 0;
  for (size_t i = 0; i < decl.elements.size(); ++i) {
    const auto& e = decl.elements[i];
    if (e.stream < 4u) decl.used_stream_mask |= static_cast<uint8_t>(1u << e.stream);
    if (e.stream == 0) {
      if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage)) {
        decl.has_int_elements = true;
      }
      decl.expanded_offsets[i] = cur_off;
      const uint32_t fmt = e.type & 0x3Fu;
      if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage)) {
        cur_off += (fmt == GPUTEXTUREFORMAT_16_16) ? 8u : 16u;
      } else {
        cur_off += XenosDeclTypeByteSize(e.type);
      }
    } else {
      decl.expanded_offsets[i] = e.offset;
    }
  }
  decl.expanded_stride = cur_off;
  ComputeDeclSwapMasks(decl);
  decl.hash = XXH3_64bits(decl.elements.data(), decl.elements.size() * sizeof(VertexElementDesc));
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> rl(dev_reg_mutex_);
      pending_decl_regs_.push_back({obj, true, std::move(decl)});
    }
    backend.cmd_ring().PushUnlocked(CmdOp::kDevRegisterDecl, CmdDevRegisterDecl{obj, 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  vertex_decls_[obj] = std::move(decl);
  if (hot_decl_addr_ == obj) hot_decl_addr_ = 0;
  {
    auto& hs = hot_decl_table_[HotObjIndex(obj)];
    if (hs.addr == obj) { hs.addr = 0; hs.ptr = nullptr; }
  }
  return obj;
}

uint32_t NativeD3DDevice::GetVertexDeclaration(uint32_t decl_addr, uint32_t out_elements_addr,
                                               uint32_t p_num_elements_addr) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    if (!decl_addr || !guest_base_) return 0x80004005u;
    const uint32_t elem_count = ReadBE32(guest_base_, decl_addr + 24);
    if (elem_count > 64u) return 0x80004005u;
    const uint32_t count = elem_count + 1u;
    if (p_num_elements_addr) WriteBE32(guest_base_, p_num_elements_addr, count);
    if (out_elements_addr) {
      std::memcpy(GuestVirtPtr(guest_base_, out_elements_addr),
                  GuestVirtPtr(guest_base_, decl_addr + 52), count * 12u);
    }
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = vertex_decls_.find(decl_addr);
  if (it == vertex_decls_.end() || !guest_base_) return 0x80004005u;
  const uint32_t count = static_cast<uint32_t>(it->second.elements.size()) + 1u;
  if (p_num_elements_addr) WriteBE32(guest_base_, p_num_elements_addr, count);
  if (out_elements_addr) {
    std::memcpy(GuestVirtPtr(guest_base_, out_elements_addr),
                GuestVirtPtr(guest_base_, decl_addr + 52), count * 12u);
  }
  return 0;
}

const GuestVertexDecl* NativeD3DDevice::GetOrDiscoverVertexDecl(uint32_t decl_addr) {
  if (!decl_addr || !guest_base_) return nullptr;
  if (decl_addr == hot_decl_addr_ && hot_decl_ptr_) return hot_decl_ptr_;
  auto& hslot = hot_decl_table_[HotObjIndex(decl_addr)];
  if (hslot.addr == decl_addr && hslot.ptr) {
    hot_decl_addr_ = decl_addr;
    hot_decl_ptr_ = hslot.ptr;
    return hslot.ptr;
  }
  if (auto it = vertex_decls_.find(decl_addr); it != vertex_decls_.end()) {
    hot_decl_addr_ = decl_addr;
    hot_decl_ptr_ = &it->second;
    hslot = {decl_addr, &it->second};
    return &it->second;
  }

  // Xbox 360 in-place D3DVertexDeclaration (verified from sub_8291DF08):
  //   +24: element count (excluding 0xFF terminator)
  //   +52: array of 12-byte D3DVERTEXELEMENT9 entries
  const uint32_t count = ReadBE32(guest_base_, decl_addr + 24);
  if (count == 0 || count > 64) return nullptr;

  std::vector<VertexElementDesc> elems;
  elems.reserve(count);
  uint32_t cursor = decl_addr + 52;
  for (uint32_t i = 0; i < count; ++i) {
    uint16_t stream = ReadBE16(guest_base_, cursor + 0);
    if (stream == 0x00FFu) break;
    VertexElementDesc e{};
    e.stream = stream;
    e.offset = ReadBE16(guest_base_, cursor + 2);
    e.type = ReadBE32(guest_base_, cursor + 4);
    e.method = *GuestVirtPtr(guest_base_, cursor + 8);
    e.usage = *GuestVirtPtr(guest_base_, cursor + 9);
    e.usage_index = *GuestVirtPtr(guest_base_, cursor + 10);
    elems.push_back(e);
    cursor += 12;
  }
  if (elems.empty()) return nullptr;

  GuestVertexDecl decl{};
  decl.guest_obj = decl_addr;
  decl.elements = std::move(elems);
  decl.expanded_offsets.resize(decl.elements.size(), 0);
  decl.used_stream_mask = 0u;
  uint32_t cur_off = 0;
  for (size_t i = 0; i < decl.elements.size(); ++i) {
    const auto& e = decl.elements[i];
    if (e.stream < 4u) decl.used_stream_mask |= static_cast<uint8_t>(1u << e.stream);
    if (e.stream == 0) {
      if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage)) {
        decl.has_int_elements = true;
      }
      decl.expanded_offsets[i] = cur_off;
      const uint32_t fmt = e.type & 0x3Fu;
      if (XenosDeclTypeNeedsIntToFloatExpand(e.type, e.usage)) {
        cur_off += (fmt == GPUTEXTUREFORMAT_16_16) ? 8u : 16u;
      } else {
        cur_off += XenosDeclTypeByteSize(e.type);
      }
    } else {
      decl.expanded_offsets[i] = e.offset;
    }
  }
  decl.expanded_stride = cur_off;
  ComputeDeclSwapMasks(decl);
  decl.hash = XXH3_64bits(decl.elements.data(), decl.elements.size() * sizeof(VertexElementDesc));
  auto [inserted, _] = vertex_decls_.emplace(decl_addr, std::move(decl));
  hot_decl_addr_ = decl_addr;
  hot_decl_ptr_ = &inserted->second;
  hslot = {decl_addr, &inserted->second};
  return &inserted->second;
}

uint32_t NativeD3DDevice::CreateVertexShader(uint32_t func_addr) {
  uint32_t obj = AllocGuestStruct(64, D3DRTYPE_VERTEXSHADER);
  if (!obj) return 0;
  std::shared_ptr<CompiledShader> compiled;
  if (func_addr && guest_base_) {
    compiled = ShaderCache::Instance().GetOrCompileXenosShader(
        GuestVirtPtr(guest_base_, func_addr), 256 * 1024, false);
  }
  pub_stat_vs_created_.fetch_add(1u, std::memory_order_relaxed);
  if (compiled && compiled->valid()) pub_stat_vs_valid_.fetch_add(1u, std::memory_order_relaxed);
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> rl(dev_reg_mutex_);
      pending_shader_regs_.push_back({obj, false, true, std::move(compiled)});
    }
    backend.cmd_ring().PushUnlocked(CmdOp::kDevRegisterShader, CmdDevRegisterShader{obj, 0u, 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  GuestShader sh{};
  sh.guest_obj = obj;
  sh.is_pixel = false;
  sh.owns_guest_obj = true;
  ++stat_vs_created_;
  if (compiled && compiled->valid()) ++stat_vs_valid_;
  sh.compiled = std::move(compiled);
  shaders_[obj] = std::move(sh);
  return obj;
}

uint32_t NativeD3DDevice::CreatePixelShader(uint32_t func_addr) {
  uint32_t obj = AllocGuestStruct(64, D3DRTYPE_PIXELSHADER);
  if (!obj) return 0;
  std::shared_ptr<CompiledShader> compiled;
  if (func_addr && guest_base_) {
    compiled = ShaderCache::Instance().GetOrCompileXenosShader(
        GuestVirtPtr(guest_base_, func_addr), 256 * 1024, true);
  }
  pub_stat_ps_created_.fetch_add(1u, std::memory_order_relaxed);
  if (compiled && compiled->valid()) pub_stat_ps_valid_.fetch_add(1u, std::memory_order_relaxed);
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> rl(dev_reg_mutex_);
      pending_shader_regs_.push_back({obj, true, true, std::move(compiled)});
    }
    backend.cmd_ring().PushUnlocked(CmdOp::kDevRegisterShader, CmdDevRegisterShader{obj, 1u, 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  GuestShader sh{};
  sh.guest_obj = obj;
  sh.is_pixel = true;
  sh.owns_guest_obj = true;
  ++stat_ps_created_;
  if (compiled && compiled->valid()) ++stat_ps_valid_;
  sh.compiled = std::move(compiled);
  shaders_[obj] = std::move(sh);
  return obj;
}

uint32_t NativeD3DDevice::CreateQuery(uint32_t /*device_addr*/, uint32_t type) {
  uint32_t obj = AllocGuestStruct(156, D3DRTYPE_NONE);
  if (!obj || !guest_base_) return 0;
  WriteBE32(guest_base_, obj + 4, type);  // D3DQUERYTYPE at +4 (9 = D3DQUERYTYPE_OCCLUSION)
  WriteBE32(guest_base_, obj + 12, 1);  // RefCount at +12 for D3DQuery
  auto pub = std::make_shared<GuestQueryResult>();
  pub->type.store(type, std::memory_order_relaxed);
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      guest_query_results_[obj] = std::move(pub);
    }
    backend.cmd_ring().PushUnlocked(CmdOp::kDevRegisterQuery, CmdDevRegisterQuery{obj, type, 1u});
    return obj;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  GuestQuery q{};
  q.guest_obj = obj;
  q.type = type;
  q.owns_guest_obj = true;
  q.pub = std::move(pub);
  queries_[obj] = std::move(q);
  return obj;
}

uint32_t NativeD3DDevice::ResourceAddRef(uint32_t res_addr) {
  if (!res_addr || !guest_base_) return 0;
  uint32_t rc = ReadBE32(guest_base_, res_addr + 4) + 1;
  WriteBE32(guest_base_, res_addr + 4, rc);
  return rc;
}

uint32_t NativeD3DDevice::ResourceRelease(uint32_t res_addr) {
  if (!res_addr || !guest_base_) return 0;
  uint32_t rc = ReadBE32(guest_base_, res_addr + 4);
  if (rc > 0) --rc;
  WriteBE32(guest_base_, res_addr + 4, rc);
  if (rc == 0) {
    auto& backend = D3D12Backend::Instance();
    if (backend.phase_b_enabled()) {
      auto plk = backend.cmd_ring().LockProducer();
      {
        std::lock_guard<std::mutex> gl(guest_meta_mutex_);
        if (guest_vbs_.erase(res_addr) > 0u) {
          guest_vbs_count_.store(static_cast<uint32_t>(guest_vbs_.size()), std::memory_order_release);
          InvalidateGuestBufCacheSlot(guest_vb_lookup_cache_[GuestVbCacheSlot(res_addr)], res_addr);
        }
        if (guest_ibs_.erase(res_addr) > 0u) {
          guest_ibs_count_.store(static_cast<uint32_t>(guest_ibs_.size()), std::memory_order_release);
          InvalidateGuestBufCacheSlot(guest_ib_lookup_cache_[GuestIbCacheSlot(res_addr)], res_addr);
        }
        guest_texs_.erase(res_addr);
        guest_surfs_.erase(res_addr);
        guest_pending_unlocks_.erase(res_addr);
      }
      backend.cmd_ring().PushUnlocked(CmdOp::kDevResourceRelease,
                                      CmdDevResourceRelease{res_addr, 0u});
      return rc;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    ResourceReleaseWorkerLocked(res_addr, false);
  }
  return rc;
}

void NativeD3DDevice::ResetFrameVFetchTable() {
  ++frame_vfetch_gen_;
  if (frame_vfetch_gen_ == 0u) {
    frame_vfetch_gen_ = 1u;
    for (auto& e : frame_vfetch_table_) e.gen = 0u;
  }
}

const GuestVertexBuffer* NativeD3DDevice::FindVertexBuffer(uint32_t vb_addr) {
  if (!vb_addr || vertex_buffers_.empty()) return nullptr;
  const size_t hvi = HotVbIndex(vb_addr);
  if (hot_vb_addr_[hvi] == vb_addr && hot_vb_ptr_[hvi]) return hot_vb_ptr_[hvi];
  auto it = vertex_buffers_.find(vb_addr);
  if (it == vertex_buffers_.end()) return nullptr;
  const GuestVertexBuffer* ptr = &it->second;
  hot_vb_addr_[hvi] = vb_addr;
  hot_vb_ptr_[hvi] = ptr;
  return ptr;
}

const GuestIndexBuffer* NativeD3DDevice::FindIndexBuffer(uint32_t ib_addr) {
  if (!ib_addr || index_buffers_.empty()) return nullptr;
  if (hot_ib_addr_ == ib_addr && hot_ib_ptr_) return hot_ib_ptr_;
  auto it = index_buffers_.find(ib_addr);
  if (it == index_buffers_.end()) return nullptr;
  const GuestIndexBuffer* ptr = &it->second;
  hot_ib_addr_ = ib_addr;
  hot_ib_ptr_ = ptr;
  return ptr;
}

void NativeD3DDevice::InvalidateFrameVFetchRange(uint32_t start_addr, uint32_t size_bytes) {
  if (size_bytes == 0u) {
    ResetFrameVFetchTable();
    return;
  }
  const uint32_t gen = frame_vfetch_gen_;
  for (auto& e : frame_vfetch_table_) {
    if (e.gen == gen && static_cast<uint32_t>(e.key - start_addr) < size_bytes) {
      e.gen = 0u;
    }
  }
}

void NativeD3DDevice::InvalidateBufferCaches(uint32_t data_addr, bool mark_dynamic,
                                             uint32_t size_bytes) {
  if (!data_addr) return;
  if (mark_dynamic) PublishDynamicPhysAddr(data_addr);
  for (auto& lp : last_pool_vb_) {
    if (lp.data_addr == data_addr) lp = {};
  }
  if (auto vit = static_vb_keys_by_addr_.find(data_addr); vit != static_vb_keys_by_addr_.end()) {
    for (uint64_t k : vit->second) {
      if (auto* entry = static_vb_cache_.Find(k)) {
        if (mark_dynamic) {
          entry->is_dynamic = true;
        } else {
          entry->content_hash = 0;
          entry->last_checked_frame = UINT64_MAX;
        }
      }
    }
  }
  if (auto iit = static_ib_keys_by_addr_.find(data_addr); iit != static_ib_keys_by_addr_.end()) {
    for (uint64_t k : iit->second) {
      if (auto* entry = static_ib_cache_.Find(k)) {
        if (mark_dynamic) {
          entry->is_dynamic = true;
        } else {
          entry->content_hash = 0;
          entry->last_checked_frame = UINT64_MAX;
          entry->max_vtx_cache.Clear();
        }
      }
    }
  }
  InvalidateFrameVFetchRange(data_addr, size_bytes);
}

uint32_t NativeD3DDevice::ResourceLock(uint32_t res_addr, uint32_t /*type*/, uint32_t offset,
                                       uint32_t p_data, uint32_t size, uint32_t p_base_data,
                                       uint32_t total_size, uint32_t flags) {
  if (!res_addr || !guest_base_) return 0;
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    bool is_tex = false;
    uint32_t base_ptr = p_data ? p_data : p_base_data;
    uint32_t buf_span = total_size ? total_size : (size ? (offset + size) : 0u);
    bool publish_dyn = false;
    uint32_t locks = 0;
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      is_tex = (guest_texs_.find(res_addr) != guest_texs_.end());
      if (!is_tex) {
        if (auto vit = guest_vbs_.find(res_addr); vit != guest_vbs_.end()) {
          if (!base_ptr) base_ptr = vit->second.data_addr;
          if (!buf_span) buf_span = vit->second.size_bytes;
        } else if (auto iit = guest_ibs_.find(res_addr); iit != guest_ibs_.end()) {
          if (!base_ptr) base_ptr = iit->second.data_addr;
          if (!buf_span) buf_span = iit->second.size_bytes;
        } else if (!base_ptr) {
          base_ptr = ReadBE32(guest_base_, res_addr + 24) & ~3u;
          if (!buf_span) {
            buf_span = (ReadBE32(guest_base_, res_addr + 28) & 0x00FFFFFFu) * 4u;
          }
        }
        if (base_ptr && (flags & 0x10u) == 0) {
          guest_pending_unlocks_.insert(res_addr);
          locks = ++guest_buf_lock_counts_[base_ptr];
          if (locks == 2u) publish_dyn = true;
        }
      } else if (!base_ptr) {
        base_ptr = ReadBE32(guest_base_, res_addr + 32) & 0xFFFFF000u;
      }
    }
    if (is_tex) {
      backend.cmd_ring().PushUnlocked(CmdOp::kDevInvalidateTex,
                                      CmdDevInvalidateTex{res_addr, 0u, 0u, 0u});
    } else if (base_ptr && (flags & 0x10u) == 0 && locks <= 2u) {
      if (publish_dyn) PublishDynamicPhysAddr(base_ptr);
      backend.cmd_ring().PushUnlocked(
          CmdOp::kDevInvalidateBuf,
          CmdDevInvalidateBuf{base_ptr, static_cast<uint8_t>(locks == 2u ? 1u : 0u), buf_span});
    }
    return base_ptr + offset;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  bool is_tex = false;
  if (auto it = textures_.find(res_addr); it != textures_.end()) {
    it->second.uploaded_hash = 0;  // mark dirty
    it->second.gpu_owned = false;
    InvalidateHotTex(res_addr);
    is_tex = true;
  }
  uint32_t base_ptr = p_data ? p_data : p_base_data;
  uint32_t buf_span = total_size ? total_size : (size ? (offset + size) : 0u);
  if (!base_ptr) {
    if (const auto* vb = FindVertexBuffer(res_addr)) {
      base_ptr = vb->data_addr;
      if (!buf_span) buf_span = vb->size_bytes;
    } else if (const auto* ib = FindIndexBuffer(res_addr)) {
      base_ptr = ib->data_addr;
      if (!buf_span) buf_span = ib->size_bytes;
    } else if (auto it = textures_.find(res_addr); it != textures_.end()) {
      base_ptr = it->second.data_addr;
    } else {
      base_ptr = ReadBE32(guest_base_, res_addr + 24) & ~3u;
      if (!buf_span) {
        buf_span = (ReadBE32(guest_base_, res_addr + 28) & 0x00FFFFFFu) * 4u;
      }
    }
  }
  if (!is_tex && base_ptr && (flags & 0x10u) == 0) {
    pending_write_unlocks_.insert(res_addr);
    const uint32_t locks = ++buffer_lock_counts_[base_ptr];
    if (locks <= 2u) {
      InvalidateBufferCaches(base_ptr, locks == 2u, buf_span);
    }
  }
  return base_ptr + offset;
}

void NativeD3DDevice::ResourceUnlock(uint32_t res_addr) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    bool is_tex = false;
    uint32_t base_ptr = 0;
    uint32_t buf_span = 0;
    uint32_t locks = 0;
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      if (guest_texs_.find(res_addr) != guest_texs_.end()) {
        is_tex = true;
      } else if (guest_pending_unlocks_.erase(res_addr) == 0) {
        return;
      } else {
        if (auto vit = guest_vbs_.find(res_addr); vit != guest_vbs_.end()) {
          base_ptr = vit->second.data_addr;
          buf_span = vit->second.size_bytes;
        } else if (auto iit = guest_ibs_.find(res_addr); iit != guest_ibs_.end()) {
          base_ptr = iit->second.data_addr;
          buf_span = iit->second.size_bytes;
        } else if (res_addr && guest_base_) {
          base_ptr = ReadBE32(guest_base_, res_addr + 24) & ~3u;
          buf_span = (ReadBE32(guest_base_, res_addr + 28) & 0x00FFFFFFu) * 4u;
        }
        if (base_ptr) {
          if (auto lit = guest_buf_lock_counts_.find(base_ptr); lit != guest_buf_lock_counts_.end()) {
            locks = lit->second;
          }
        }
      }
    }
    if (is_tex) {
      backend.cmd_ring().PushUnlocked(CmdOp::kDevInvalidateTex,
                                      CmdDevInvalidateTex{res_addr, 0u, 0u, 0u});
    } else if (base_ptr && locks <= 2u) {
      if (locks == 2u) PublishDynamicPhysAddr(base_ptr);
      backend.cmd_ring().PushUnlocked(
          CmdOp::kDevInvalidateBuf,
          CmdDevInvalidateBuf{base_ptr, static_cast<uint8_t>(locks == 2u ? 1u : 0u), buf_span});
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (auto it = textures_.find(res_addr); it != textures_.end()) {
    it->second.uploaded_hash = 0;
    it->second.gpu_owned = false;
    InvalidateHotTex(res_addr);
    ++resolve_gen_counter_;
    return;
  }
  if (pending_write_unlocks_.erase(res_addr) == 0) {
    return;  // Readonly lock or already invalidated — skip global cache churn.
  }
  uint32_t base_ptr = 0;
  uint32_t buf_span = 0;
  if (const auto* vb = FindVertexBuffer(res_addr)) {
    base_ptr = vb->data_addr;
    buf_span = vb->size_bytes;
  } else if (const auto* ib = FindIndexBuffer(res_addr)) {
    base_ptr = ib->data_addr;
    buf_span = ib->size_bytes;
  } else if (res_addr && guest_base_) {
    base_ptr = ReadBE32(guest_base_, res_addr + 24) & ~3u;
    buf_span = (ReadBE32(guest_base_, res_addr + 28) & 0x00FFFFFFu) * 4u;
  }
  if (base_ptr) {
    auto lit = buffer_lock_counts_.find(base_ptr);
    if (lit != buffer_lock_counts_.end() && lit->second <= 2u) {
      InvalidateBufferCaches(base_ptr, lit->second == 2u, buf_span);
    }
  }
}

void NativeD3DDevice::TextureLockRect(uint32_t tex_addr, uint32_t /*level*/, uint32_t /*slice*/,
                                      uint32_t /*flags*/, uint32_t p_out_bits,
                                      uint32_t p_out_row_pitch, uint32_t p_out_slice_pitch,
                                      uint32_t p_out_offset) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (!tex_addr || !guest_base_) return;
    const uint32_t dw1 = ReadBE32(guest_base_, tex_addr + 32);
    const uint32_t dw2 = ReadBE32(guest_base_, tex_addr + 36);
    const uint32_t dw5 = ReadBE32(guest_base_, tex_addr + 48);
    const uint32_t tex_dim = (dw5 >> 9) & 3u;
    const uint32_t width = std::clamp((dw2 & 0x1FFFu) + 1u, 1u, 8192u);
    const uint32_t height = (tex_dim == 3u)
                                ? width
                                : ((tex_dim == 0u) ? 1u
                                                   : std::clamp(((dw2 >> 13) & 0x1FFFu) + 1u, 1u, 8192u));
    const DXGI_FORMAT dxgi = XenosTextureFormatToDXGI(dw1 & 0x3Fu, false);
    bool is_bc = false;
    const uint32_t bpb = BytesPerPixelOrBlock(dxgi, is_bc);
    const uint32_t bw = is_bc ? std::max(1u, (width + 3u) / 4u) : width;
    const uint32_t bh = is_bc ? std::max(1u, (height + 3u) / 4u) : height;
    uint32_t data_addr = dw1 & 0xFFFFF000u;
    bool new_owns = false;
    uint32_t new_bytes = 0;
    if (!data_addr) {
      const uint32_t bytes = std::max(bw * bh * bpb, 256u);
      data_addr = SystemHeapAllocGuest(bytes);
      if (data_addr) {
        std::memset(guest_base_ + data_addr, 0, bytes);
        new_owns = true;
        new_bytes = bytes;
      }
    }
    const uint32_t row_pitch = bw * bpb;
    const uint32_t slice_pitch = row_pitch * bh;
    if (p_out_bits) WriteBE32(guest_base_, p_out_bits, data_addr);
    if (p_out_row_pitch) WriteBE32(guest_base_, p_out_row_pitch, row_pitch);
    if (p_out_slice_pitch) WriteBE32(guest_base_, p_out_slice_pitch, slice_pitch);
    if (p_out_offset) WriteBE32(guest_base_, p_out_offset, 0);
    backend.cmd_ring().Push(
        CmdOp::kDevInvalidateTex,
        CmdDevInvalidateTex{tex_addr, data_addr, static_cast<uint8_t>(new_owns ? 1u : 0u),
                            static_cast<uint8_t>(new_owns ? 1u : 0u), new_bytes});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  GuestTexture* tex = GetOrDiscoverTexture(tex_addr);
  if (!tex || !guest_base_) return;
  if (!tex->data_addr) {
    bool is_bc = false;
    uint32_t bpb = BytesPerPixelOrBlock(tex->dxgi_format, is_bc);
    uint32_t bw = is_bc ? std::max(1u, (tex->width + 3u) / 4u) : tex->width;
    uint32_t bh = is_bc ? std::max(1u, (tex->height + 3u) / 4u) : tex->height;
    uint32_t bytes = std::max(bw * bh * bpb, 256u);
    tex->data_addr = SystemHeapAllocGuest(bytes);
    if (tex->data_addr) {
      std::memset(guest_base_ + tex->data_addr, 0, bytes);
      tex->owns_guest_data = true;
      tex->owned_data_bytes = bytes;
    }
  }
  bool is_bc = false;
  uint32_t bpb = BytesPerPixelOrBlock(tex->dxgi_format, is_bc);
  uint32_t bw = is_bc ? std::max(1u, (tex->width + 3u) / 4u) : tex->width;
  uint32_t bh = is_bc ? std::max(1u, (tex->height + 3u) / 4u) : tex->height;
  uint32_t row_pitch = bw * bpb;
  uint32_t slice_pitch = row_pitch * bh;
  if (p_out_bits) WriteBE32(guest_base_, p_out_bits, tex->data_addr);
  if (p_out_row_pitch) WriteBE32(guest_base_, p_out_row_pitch, row_pitch);
  if (p_out_slice_pitch) WriteBE32(guest_base_, p_out_slice_pitch, slice_pitch);
  if (p_out_offset) WriteBE32(guest_base_, p_out_offset, 0);
  tex->uploaded_hash = 0;
  tex->last_checked_frame = UINT64_MAX;
  tex->gpu_owned = false;
  InvalidateHotTex(tex_addr);
  ++resolve_gen_counter_;
}

GuestTexture* NativeD3DDevice::GetOrDiscoverTexture(uint32_t tex_addr,
                                                     const uint32_t* snap_hdr_be) {
  if (!tex_addr || !guest_base_) return nullptr;
  const uint8_t* hdr_bytes = snap_hdr_be ? reinterpret_cast<const uint8_t*>(snap_hdr_be)
                                         : (GuestVirtPtr(guest_base_, tex_addr) + 28);
  auto LoadHdrRaw = [&](uint32_t byte_off) -> uint32_t {
    uint32_t v = 0;
    std::memcpy(&v, hdr_bytes + byte_off, 4);
    return v;
  };
  auto LogBadHdr = [&](uint32_t dw0, uint32_t dw1, uint32_t dw2, uint32_t dw3) {
    static uint32_t s_bad_tex_logs = 0;
    if (s_bad_tex_logs < 32u) {
      ++s_bad_tex_logs;
      REXLOG_INFO(
          "TEX_BAD_HDR: addr=0x{:08X} dw0=0x{:08X} dw1=0x{:08X} dw2=0x{:08X} dw3=0x{:08X} snap={}",
          tex_addr, dw0, dw1, dw2, dw3, snap_hdr_be ? 1 : 0);
    }
  };
  auto& hslot = hot_tex_cache_[HotTexIndex(tex_addr)];
  if (hslot.ptr && hslot.addr == tex_addr) {
    const uint32_t raw_dw1 = LoadHdrRaw(4u);
    if (hslot.ptr->gpu_owned) {
      if (raw_dw1 == hslot.raw_dw1) return hslot.ptr;
    } else if (raw_dw1 == hslot.raw_dw1) {
      const uint32_t raw_dw0 = LoadHdrRaw(0u);
      const uint32_t raw_dw2 = LoadHdrRaw(8u);
      const uint32_t raw_dw5 = LoadHdrRaw(20u);
      if (raw_dw0 == hslot.raw_dw0 && raw_dw2 == hslot.raw_dw2 && raw_dw5 == hslot.raw_dw5) {
        return hslot.ptr;
      }
    }
  }
  bool carried_owns_obj = false;
  auto it = textures_.find(tex_addr);
  if (it != textures_.end()) {
    const uint32_t raw_dw1 = LoadHdrRaw(4u);
    const uint32_t live_dw1 = BSwap32(raw_dw1);
    const uint32_t live_data = live_dw1 & 0xFFFFF000u;
    if (!it->second.gpu_owned) {
      const uint32_t raw_dw0 = LoadHdrRaw(0u);
      const uint32_t raw_dw2 = LoadHdrRaw(8u);
      const uint32_t raw_dw5 = LoadHdrRaw(20u);
      const uint32_t live_dw0 = BSwap32(raw_dw0);
      if ((live_dw0 & 3u) != 2u) {
        LogBadHdr(live_dw0, live_dw1, BSwap32(raw_dw2), BSwap32(LoadHdrRaw(12u)));
        return nullptr;
      }
      const uint8_t live_sign = static_cast<uint8_t>((live_dw0 >> 2) & 0xFFu);
      const uint32_t live_dw2 = BSwap32(raw_dw2);
      const uint32_t live_fmt = live_dw1 & 0x3Fu;
      const uint32_t live_dim = (BSwap32(raw_dw5) >> 9) & 3u;
      const uint32_t live_w = std::clamp((live_dw2 & 0x1FFFu) + 1u, 1u, 8192u);
      const uint32_t live_h =
          it->second.is_cube ? live_w
                             : ((live_dim == 0u) ? 1u
                                                 : std::clamp(((live_dw2 >> 13) & 0x1FFFu) + 1u, 1u, 8192u));
      if ((live_data && live_data != it->second.data_addr) || live_fmt != it->second.xenos_format ||
          live_sign != it->second.sign_mask || live_w != it->second.width ||
          live_h != it->second.height) {
        if (it->second.resource) {
          D3D12Backend::Instance().TrackFrameResource(std::move(it->second.resource));
        }
        for (auto& tv : it->second.tile_variants) {
          if (tv.resource) D3D12Backend::Instance().TrackFrameResource(std::move(tv.resource));
        }
        if (it->second.owns_guest_data && it->second.data_addr) {
          D3D12Backend::Instance().DeferFreeGuestHeap(it->second.data_addr);
        }
        carried_owns_obj = it->second.owns_guest_obj;
        textures_.erase(it);
        hslot = {};
        ++resolve_gen_counter_;
      } else {
        hslot = {tex_addr, raw_dw0, raw_dw1, raw_dw2, raw_dw5, &it->second};
        return &it->second;
      }
    } else {
      if (live_data && it->second.data_addr && live_data != it->second.data_addr) {
        if (it->second.owns_guest_data) {
          D3D12Backend::Instance().DeferFreeGuestHeap(it->second.data_addr);
          it->second.owns_guest_data = false;
          it->second.owned_data_bytes = 0u;
        }
        it->second.data_addr = live_data;
        it->second.gpu_owned = false;
        it->second.resolve_gen = 0;
        it->second.uploaded_hash = 0;
        it->second.last_checked_frame = UINT64_MAX;
        hslot = {};
      } else {
        hslot = {tex_addr, 0u, raw_dw1, 0u, 0u, &it->second};
      }
      return &it->second;
    }
  }

  // Lazily discover in-place XGSetTextureHeader D3DBaseTexture (GPUTEXTURE_FETCH_CONSTANT at +28)
  const uint32_t dw0 = BSwap32(LoadHdrRaw(0u));
  const uint32_t dw1 = BSwap32(LoadHdrRaw(4u));
  const uint32_t dw2 = BSwap32(LoadHdrRaw(8u));
  const uint32_t dw3 = BSwap32(LoadHdrRaw(12u));
  const uint32_t dw4 = BSwap32(LoadHdrRaw(16u));
  const uint32_t dw5 = BSwap32(LoadHdrRaw(20u));
  if ((dw0 & 3u) != 2u) {
    LogBadHdr(dw0, dw1, dw2, dw3);
    return nullptr;
  }

  GuestTexture tex{};
  tex.guest_obj = tex_addr;
  tex.tiled = ((dw0 >> 31) & 1u) != 0;
  tex.xenos_format = dw1 & 0x3Fu;
  tex.endian = static_cast<uint8_t>((dw1 >> 6) & 3u);
  tex.sign_mask = static_cast<uint8_t>((dw0 >> 2) & 0xFFu);
  tex.dxgi_format = XenosTextureFormatToDXGI(tex.xenos_format, false);
  {
    static uint64_t s_seen_fmt_mask = 0;
    const uint64_t bit = 1ull << (tex.xenos_format & 63u);
    if (!(s_seen_fmt_mask & bit)) {
      s_seen_fmt_mask |= bit;
      if (XenosFormatNeedsCpuBlockDecode(tex.xenos_format) ||
          (tex.dxgi_format == DXGI_FORMAT_R8G8B8A8_UNORM &&
           tex.xenos_format != GPUTEXTUREFORMAT_8_8_8_8 &&
           tex.xenos_format != GPUTEXTUREFORMAT_8_8_8_8_A &&
           tex.xenos_format != GPUTEXTUREFORMAT_8_8_8_8_GAMMA_EDRAM &&
           tex.xenos_format != GPUTEXTUREFORMAT_8_8_8_8_AS_16_16_16_16)) {
        REXLOG_INFO("TEX_FMT_SEEN: xenos_fmt={} dxgi={} {}x{} tiled={} sign=0x{:02X} dw3=0x{:08X}",
                    tex.xenos_format, static_cast<uint32_t>(tex.dxgi_format),
                    (dw2 & 0x1FFFu) + 1u, ((dw2 >> 13) & 0x1FFFu) + 1u, tex.tiled ? 1 : 0,
                    tex.sign_mask, dw3);
      }
    }
  }
  const bool is_single_ch =
      (tex.dxgi_format == DXGI_FORMAT_BC4_UNORM || tex.dxgi_format == DXGI_FORMAT_R8_UNORM ||
       tex.dxgi_format == DXGI_FORMAT_R16_UNORM || tex.dxgi_format == DXGI_FORMAT_R16_FLOAT ||
       tex.dxgi_format == DXGI_FORMAT_R32_FLOAT);
  tex.swizzle = dw3 ? XenosFetchDw3ToComponentMapping(dw3, is_single_ch)
                    : XenosD3DFormatToComponentMapping(tex.xenos_format);
  tex.data_addr = dw1 & 0xFFFFF000u;
  tex.mip_addr = dw5 & 0xFFFFF000u;
  tex.packed_mips = ((dw5 >> 11) & 1u) != 0;
  const uint32_t tex_dim = (dw5 >> 9) & 3u;
  tex.is_cube = (tex_dim == 3u);
  tex.is_physical = (tex.data_addr < 0x20000000u || tex.data_addr >= 0xA0000000u);
  tex.width = std::clamp((dw2 & 0x1FFFu) + 1u, 1u, 8192u);
  tex.height = tex.is_cube ? tex.width
                           : ((tex_dim == 0u) ? 1u : std::clamp(((dw2 >> 13) & 0x1FFFu) + 1u, 1u, 8192u));
  tex.depth = tex.is_cube ? 6u : 1u;
  uint32_t levels = 1;
  const uint32_t max_mip = (dw4 >> 6) & 0xFu;
  const bool is_pow2 = ((tex.width & (tex.width - 1u)) == 0) && ((tex.height & (tex.height - 1u)) == 0);
  if (!tex.is_cube && is_pow2 && tex.is_physical && tex.mip_addr != 0 && max_mip > 0 &&
      (tex.mip_addr < 0x20000000u || tex.mip_addr >= 0xA0000000u)) {
    bool is_bc = false;
    const uint32_t bpb = XenosSrcBytesPerPixelOrBlock(tex.xenos_format, tex.dxgi_format, is_bc);
    uint32_t mip_byte_off = 0;
    bool in_packed_tail = false;
    for (uint32_t m = 1; m <= max_mip && m < 12u; ++m) {
      const uint32_t mw = std::max(1u, tex.width >> m);
      const uint32_t mh = std::max(1u, tex.height >> m);
      const uint32_t mbw = is_bc ? std::max(1u, (mw + 3u) / 4u) : mw;
      const uint32_t mbh = is_bc ? std::max(1u, (mh + 3u) / 4u) : mh;
      const bool is_packed_level = tex.packed_mips && (mw <= 16u || mh <= 16u);
      if (is_packed_level) {
        if (tex.width <= 16u || tex.height <= 16u) break;
        if (!in_packed_tail) {
          const uint32_t m_src_bw = tex.tiled ? ((mbw + 31u) & ~31u) : mbw;
          const uint32_t m_src_bh = tex.tiled ? ((mbh + 31u) & ~31u) : mbh;
          uint32_t m_src_bytes = m_src_bw * m_src_bh * bpb;
          if (tex.tiled) m_src_bytes = (m_src_bytes + 4095u) & ~4095u;
          const uint32_t m_addr = tex.mip_addr + mip_byte_off;
          const uint32_t po = m_addr & 0x1FFFFFFFu;
          if (m_src_bytes == 0 || po >= 0x20000000u || po + m_src_bytes > 0x20000000u) break;
          const uint8_t* m_src = GuestGpuPtr(guest_base_, phys_base_, m_addr, false);
          if (!IsHostRangeReadable(m_src, m_src_bytes)) break;
          in_packed_tail = true;
        }
        ++levels;
        if (mw == 1u && mh == 1u) break;
        continue;
      }
      if (is_bc && (mw < 4u || mh < 4u)) break;
      const uint32_t m_src_bw = tex.tiled ? ((mbw + 31u) & ~31u) : mbw;
      const uint32_t m_src_bh = tex.tiled ? ((mbh + 31u) & ~31u) : mbh;
      uint32_t m_src_bytes = m_src_bw * m_src_bh * bpb;
      if (tex.tiled) m_src_bytes = (m_src_bytes + 4095u) & ~4095u;
      const uint32_t m_addr = tex.mip_addr + mip_byte_off;
      const uint32_t po = m_addr & 0x1FFFFFFFu;
      if (m_src_bytes == 0 || po >= 0x20000000u || po + m_src_bytes > 0x20000000u) break;
      const uint8_t* m_src = GuestGpuPtr(guest_base_, phys_base_, m_addr, false);
      if (!IsHostRangeReadable(m_src, m_src_bytes)) break;
      mip_byte_off += (m_src_bytes + 4095u) & ~4095u;
      ++levels;
    }
  }
  tex.levels = levels;
  tex.owns_guest_obj = carried_owns_obj;
  auto [inserted, _] = textures_.emplace(tex_addr, std::move(tex));
  return &inserted->second;
}

GuestShader* NativeD3DDevice::GetOrDiscoverShader(uint32_t shader_addr, bool is_pixel) {
  if (!shader_addr || !guest_base_) return nullptr;
  if (!is_pixel && shader_addr == hot_vs_addr_ && hot_vs_ptr_) return hot_vs_ptr_;
  if (is_pixel && shader_addr == hot_ps_addr_ && hot_ps_ptr_) return hot_ps_ptr_;
  auto& hslot = (is_pixel ? hot_ps_table_ : hot_vs_table_)[HotObjIndex(shader_addr)];
  if (hslot.addr == shader_addr && hslot.ptr) {
    if (is_pixel) { hot_ps_addr_ = shader_addr; hot_ps_ptr_ = hslot.ptr; }
    else { hot_vs_addr_ = shader_addr; hot_vs_ptr_ = hslot.ptr; }
    return hslot.ptr;
  }
  auto it = shaders_.find(shader_addr);
  if (it != shaders_.end()) {
    if (is_pixel) { hot_ps_addr_ = shader_addr; hot_ps_ptr_ = &it->second; }
    else { hot_vs_addr_ = shader_addr; hot_vs_ptr_ = &it->second; }
    hslot = {shader_addr, &it->second};
    return &it->second;
  }

  GuestShader sh{};
  sh.guest_obj = shader_addr;
  sh.is_pixel = is_pixel;

  // Xbox 360 in-place D3DVertexShader/D3DPixelShader:
  //   D3DVertexShader (sub_8291D900): +32 = physical microcode ptr, +872 = ShaderContainerHeader
  //   D3DPixelShader  (sub_8291D5C0): +24 = physical microcode ptr, +40  = ShaderContainerHeader
  const uint32_t phys_addr = ReadBE32(guest_base_, shader_addr + (is_pixel ? 24u : 32u));
  const uint32_t offsets[2] = {is_pixel ? 40u : 872u, is_pixel ? 872u : 40u};
  for (uint32_t hdr_off : offsets) {
    const uint32_t hdr = shader_addr + hdr_off;
    const uint32_t flags = ReadBE32(guest_base_, hdr + 0);
    const uint32_t virt_size = ReadBE32(guest_base_, hdr + 4);
    const uint32_t phys_size = ReadBE32(guest_base_, hdr + 8);
    if ((flags & 0xFFFF0000u) == 0x102A0000u &&
        virt_size >= 32 && virt_size <= 256 * 1024 && phys_size >= 12 && phys_size <= 256 * 1024) {
      std::vector<uint8_t> combined(virt_size + phys_size);
      std::memcpy(combined.data(), GuestVirtPtr(guest_base_, hdr), virt_size);
      if (phys_addr) {
        std::memcpy(combined.data() + virt_size,
                    GuestGpuPtr(guest_base_, phys_base_, phys_addr, false), phys_size);
      } else {
        std::memcpy(combined.data() + virt_size, GuestVirtPtr(guest_base_, hdr + virt_size),
                    phys_size);
      }
      sh.compiled = ShaderCache::Instance().GetOrCompileXenosShader(
          combined.data(), static_cast<uint32_t>(combined.size()), is_pixel);
      if (!sh.compiled || !sh.compiled->valid()) {
        REXLOG_WARN(
            "NativeD3DDevice: in-place {} shader 0x{:08X} failed (phys=0x{:08X} hdr_off={} "
            "flags=0x{:08X} virt={} phys_sz={})",
            is_pixel ? "PS" : "VS", shader_addr, phys_addr, hdr_off, flags, virt_size, phys_size);
      }
      if (is_pixel) {
        ++stat_ps_created_;
        if (sh.compiled && sh.compiled->valid()) ++stat_ps_valid_;
      } else {
        ++stat_vs_created_;
        if (sh.compiled && sh.compiled->valid()) ++stat_vs_valid_;
      }
      break;
    }
  }

  auto [inserted, _] = shaders_.emplace(shader_addr, std::move(sh));
  if (is_pixel) { hot_ps_addr_ = shader_addr; hot_ps_ptr_ = &inserted->second; }
  else { hot_vs_addr_ = shader_addr; hot_vs_ptr_ = &inserted->second; }
  hslot = {shader_addr, &inserted->second};
  return &inserted->second;
}

GuestSurface* NativeD3DDevice::GetOrDiscoverSurface(uint32_t surf_addr, bool is_depth) {
  if (!surf_addr || !guest_base_) return nullptr;
  for (uint32_t k = 0; k < 5u; ++k) {
    if (hot_surf_addr_[k] == surf_addr && hot_surf_ptr_[k] && hot_surf_ptr_[k]->resource) {
      return hot_surf_ptr_[k];
    }
  }
  auto it = surfaces_.find(surf_addr);
  if (it != surfaces_.end()) {
    // Ensure backing D3D12 resource exists
    auto& surf = it->second;
    if (surf.resource) {
      const uint32_t slot = is_depth ? 4u : (hot_surf_cursor_++ & 3u);
      hot_surf_addr_[slot] = surf_addr;
      hot_surf_ptr_[slot] = &surf;
    }
    if (!surf.resource && D3D12Backend::Instance().IsInitialized()) {
      auto& backend = D3D12Backend::Instance();
      D3D12_HEAP_PROPERTIES hp{};
      hp.Type = D3D12_HEAP_TYPE_DEFAULT;
      D3D12_RESOURCE_DESC rd{};
      if (IsShadowMapSurface(surf.width, surf.height, surf.is_depth)) {
        const float ss = EffectiveShadowScale();
        surf.scale_x = ss;
        surf.scale_y = ss;
        surf.scaled = (ss != 1.0f);
        surf.phys_width = ScaleDim(surf.width, ss);
        surf.phys_height = ScaleDim(surf.height, ss);
      } else if (ShouldScaleSurface(surf.width, surf.height)) {
        surf.scale_x = render_scale_x_;
        surf.scale_y = render_scale_y_;
        surf.scaled = true;
        surf.phys_width = ScaleX(surf.width);
        surf.phys_height = ScaleY(surf.height);
      } else {
        surf.scale_x = 1.0f;
        surf.scale_y = 1.0f;
        surf.scaled = false;
        surf.phys_width = surf.width;
        surf.phys_height = surf.height;
      }
      rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
      rd.Width = surf.phys_width;
      rd.Height = surf.phys_height;
      rd.DepthOrArraySize = 1;
      rd.MipLevels = 1;
      rd.Format = surf.is_depth ? DXGI_FORMAT_R32G8X24_TYPELESS : surf.dxgi_format;
      rd.SampleDesc.Count = 1;
      rd.Flags = surf.is_depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
                               : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
      D3D12_CLEAR_VALUE cv{};
      cv.Format = surf.dxgi_format;
      if (surf.is_depth) {
        cv.DepthStencil.Depth = 0.0f;
        cv.DepthStencil.Stencil = 0;
      }
      D3D12_RESOURCE_STATES init_state = surf.is_depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE
                                                       : D3D12_RESOURCE_STATE_RENDER_TARGET;
      if (SUCCEEDED(backend.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                              init_state, &cv,
                                                              IID_PPV_ARGS(&surf.resource)))) {
        surf.state = init_state;
        surf.res_format = rd.Format;
        surf.res_w = static_cast<uint32_t>(rd.Width);
        surf.res_h = rd.Height;
        surf.res_flags = rd.Flags;
        depth_mirror_dirty_ = true;
        if (surf.is_depth) {
          if (!surf.dsv.valid()) surf.dsv = backend.AllocateDsv();
          if (surf.dsv.valid()) {
            D3D12_DEPTH_STENCIL_VIEW_DESC dsvd{};
            dsvd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            dsvd.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
            backend.device()->CreateDepthStencilView(surf.resource.Get(), &dsvd, surf.dsv.cpu);
          }
          if (!surf.srv.valid()) surf.srv = backend.AllocateSrv();
          if (surf.srv.valid()) {
            D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
            srvd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srvd.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 0, 0, 5);
            srvd.Texture2D.MipLevels = 1;
            backend.device()->CreateShaderResourceView(surf.resource.Get(), &srvd, surf.srv.cpu);
          }
        } else {
          if (!surf.rtv.valid()) surf.rtv = backend.AllocateRtv();
          if (surf.rtv.valid()) {
            backend.device()->CreateRenderTargetView(surf.resource.Get(), nullptr, surf.rtv.cpu);
          }
          if (!surf.srv.valid()) surf.srv = backend.AllocateSrv();
          if (surf.srv.valid()) {
            D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
            srvd.Format = surf.dxgi_format;
            srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            srvd.Texture2D.MipLevels = 1;
            backend.device()->CreateShaderResourceView(surf.resource.Get(), &srvd, surf.srv.cpu);
          }
        }
      }
    }
    return &surf;
  }

  // Lazily discover in-place XGSetSurfaceHeader D3DSurface (verified from sub_8291AB98):
  //   +36: ((width - 1) << 18) | ((height - 1) << 3)
  //   +40: D3DFORMAT
  const uint32_t dw36 = ReadBE32(guest_base_, surf_addr + 36);
  const uint32_t dw40 = ReadBE32(guest_base_, surf_addr + 40);
  uint32_t w = ((dw36 >> 18) & 0x3FFFu) + 1u;
  uint32_t h = ((dw36 >> 3) & 0x7FFFu) + 1u;
  if (dw36 == 0 || w > 4096u || h > 4096u) {
    w = guest_width_;
    h = guest_height_;
  }
  const uint32_t gpu_fmt = dw40 & 0x3Fu;
  const bool fmt_is_depth =
      is_depth || (gpu_fmt == GPUTEXTUREFORMAT_24_8 || gpu_fmt == GPUTEXTUREFORMAT_24_8_FLOAT);

  GuestSurface surf{};
  surf.guest_obj = surf_addr;
  surf.width = w;
  surf.height = h;
  // Upgrade half-res tiled surfaces (e.g. 640x242 deferred light target for 1280x720) to full
  // half-res (640x360) so Tile 0 (Y=0..242) and Tile 1 (Y=240..360) don't stomp on each other.
  if (w == guest_width_ / 2u && h < guest_height_ / 2u && h >= 200u) {
    surf.tile_height = h;
    surf.height = guest_height_ / 2u;
  }
  surf.xenos_format = gpu_fmt;
  surf.is_depth = fmt_is_depth;
  surf.dxgi_format = fmt_is_depth
                         ? DXGI_FORMAT_D32_FLOAT_S8X24_UINT
                         : (dw40 ? XenosTextureFormatToDXGI(dw40, false) : DXGI_FORMAT_R8G8B8A8_UNORM);
  surfaces_[surf_addr] = std::move(surf);
  depth_mirror_dirty_ = true;
  return GetOrDiscoverSurface(surf_addr, is_depth);
}

void NativeD3DDevice::EnsureSurfaceMinSize(GuestSurface& surf, uint32_t min_w, uint32_t min_h) {
  if (min_w == 0 || min_h == 0) return;
  if (surf.width >= min_w && surf.height >= min_h) return;
  const uint32_t new_w = std::clamp(std::max(surf.width, min_w), 1u, 4096u);
  const uint32_t new_h = std::clamp(std::max(surf.height, min_h), 1u, 4096u);
  auto& backend = D3D12Backend::Instance();
  if (surf.resource) {
    backend.TrackFrameResource(std::move(surf.resource));
  }
  surf.width = new_w;
  surf.height = new_h;
  surf.state = D3D12_RESOURCE_STATE_COMMON;
  surf.res_w = 0;
  surf.res_h = 0;
  surf.res_format = DXGI_FORMAT_UNKNOWN;
  surf.res_flags = D3D12_RESOURCE_FLAG_NONE;
  depth_mirror_dirty_ = true;
  rt_state_valid_ = false;
  last_rt_fast_.valid = false;
  if (guest_base_ && surf.guest_obj) {
    const uint32_t size_word =
        (((new_w - 1u) & 0x3FFFu) << 18) | (((new_h - 1u) & 0x7FFFu) << 3);
    WriteBE32(guest_base_, surf.guest_obj + 36, size_word);
  }
  {
    std::lock_guard<std::mutex> gl(guest_meta_mutex_);
    if (auto git = guest_surfs_.find(surf.guest_obj); git != guest_surfs_.end()) {
      git->second.width = new_w;
      git->second.height = new_h;
    }
  }
  GetOrDiscoverSurface(surf.guest_obj, surf.is_depth);
}

void NativeD3DDevice::EnsureTextureUploaded(GuestTexture& tex) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open()) return;
  if (tex.gpu_owned && tex.resource) {
    if (tex.state != D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE) {
      backend.TransitionResource(tex.resource.Get(), tex.state,
                                 D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
      tex.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    }
    return;
  }
  if (!tex.data_addr || !guest_base_) return;
  // Depth-stencil resolve targets (R24_UNORM_X8_TYPELESS / D24_UNORM_S8_UINT) are planar formats
  // that cannot be uploaded via CopyTextureRegion from CPU RAM; Resolve() creates them as R32_FLOAT.
  if (tex.dxgi_format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS ||
      tex.dxgi_format == DXGI_FORMAT_D24_UNORM_S8_UINT ||
      tex.dxgi_format == DXGI_FORMAT_R24G8_TYPELESS) {
    return;
  }
  // Open-world streaming reuses fixed physical slots (e.g. 704x704 DXT5A sector lightmaps),
  // so periodically verify physical textures with a fast 3-slice sample hash (<=12 KB).
  // Also throttle unreadable/uncommitted textures so we don't spam VirtualQuery every draw!
  if (tex.last_checked_frame != UINT64_MAX) {
    if (tex.is_physical) {
      const uint64_t period = (tex.resource && tex.xenos_format == GPUTEXTUREFORMAT_DXT5A) ? 4ull : 30ull;
      if (stat_swaps_ < tex.last_checked_frame + period) return;
    } else if (tex.last_checked_frame == stat_swaps_) {
      return;
    }
  }

  bool is_bc = false;
  const bool cpu_decode = XenosFormatNeedsCpuBlockDecode(tex.xenos_format);
  uint32_t bpb = XenosSrcBytesPerPixelOrBlock(tex.xenos_format, tex.dxgi_format, is_bc);
  bool dst_is_bc = false;
  const uint32_t dst_bpp = BytesPerPixelOrBlock(tex.dxgi_format, dst_is_bc);
  uint32_t bw = is_bc ? std::max(1u, (tex.width + 3u) / 4u) : tex.width;
  uint32_t bh = is_bc ? std::max(1u, (tex.height + 3u) / 4u) : tex.height;
  uint32_t src_bw = tex.tiled ? ((bw + 31u) & ~31u) : bw;
  uint32_t src_bh = tex.tiled ? ((bh + 31u) & ~31u) : bh;
  uint32_t src_bytes = src_bw * src_bh * bpb;
  // Xenos 2D tiled surfaces occupy whole 4 KB tile pages: rows y=16..31 of 1-bpp/2-bpp
  // tiles live in the upper 2 KB half (offset >= 2048) via ((y & 16) << 7).
  if (tex.tiled) src_bytes = (src_bytes + 4095u) & ~4095u;
  if (src_bytes == 0 || src_bytes > 64 * 1024 * 1024) {
    tex.last_checked_frame = stat_swaps_;
    return;
  }
  if (tex.is_physical) {
    const uint32_t phys_off = tex.data_addr & 0x1FFFFFFFu;
    if (phys_off >= 0x20000000u) {
      tex.last_checked_frame = stat_swaps_;
      return;
    }
    if (phys_off + src_bytes > 0x20000000u) src_bytes = 0x20000000u - phys_off;
  }

  const uint8_t* src_mem = GuestGpuPtr(guest_base_, phys_base_, tex.data_addr, !tex.is_physical);
  // Stagger physical re-check frames across textures so only a small fraction hash per frame.
  tex.last_checked_frame =
      tex.is_physical ? (stat_swaps_ + ((tex.guest_obj >> 5) & 7u)) : stat_swaps_;
  auto IsTexRangeReadable = [&](uint32_t gaddr, const uint8_t* ptr, uint32_t n) -> bool {
    if (tex.owns_guest_data && !tex.is_physical && tex.data_addr && gaddr >= tex.data_addr) {
      const uint32_t rel = gaddr - tex.data_addr;
      if (rel <= tex.owned_data_bytes && n <= tex.owned_data_bytes - rel) return true;
    }
    return IsHostRangeReadable(ptr, n);
  };
  const bool skip_base_vq =
      tex.owns_guest_data && !tex.is_physical && tex.owned_data_bytes >= src_bytes;
  uint64_t h = 0;
  if (!TryHashTextureMemory(src_mem, src_bytes, tex.is_physical, h, skip_base_vq)) {
    return;
  }
  if (tex.resource && tex.uploaded_hash == h) return;
  const bool perf_log = PerfLogEnabled();
  const auto diag_tex_t0 = perf_log ? std::chrono::steady_clock::now()
                                    : std::chrono::steady_clock::time_point{};
  struct DiagTexGuard {
    bool active;
    std::chrono::steady_clock::time_point t0;
    uint32_t w, h;
    bool is_new;
    ~DiagTexGuard() {
      if (!active) return;
      const uint64_t us = static_cast<uint64_t>(
          std::chrono::duration_cast<std::chrono::microseconds>(
              std::chrono::steady_clock::now() - t0)
              .count());
      g_stutter.frame_tex_us += us;
      g_stutter.win_tex_ms += static_cast<double>(us) / 1000.0;
      if (is_new) ++g_stutter.frame_tex_new, ++g_stutter.win_tex_new;
      if (us >= 8000ull && g_stutter.frame_log_budget > 0) {
        --g_stutter.frame_log_budget;
        REXLOG_INFO("STUTTER tex_upload: {}x{} new={} took={:.1f}ms", w, h, is_new ? 1 : 0,
                    static_cast<double>(us) / 1000.0);
      }
    }
  } diag_tex_guard{perf_log, diag_tex_t0, tex.width, tex.height, !tex.resource};

  const uint32_t mip_levels = tex.is_cube ? 1u : std::max(1u, tex.levels);
  const uint32_t array_slices = tex.is_cube ? 6u : 1u;
  // Xbox 360 GPUSIGN_GAMMA (3) on SignX/SignY/SignZ ((sign_mask & 0x3F) == 0x3F) requests
  // hardware sRGB->linear decode on texture fetch while keeping alpha linear.
  // GPUSIGN_SIGNED (1) on SignX (and SignY for multi-channel formats) requests SNORM decoding.
  const bool is_srgb = ((tex.sign_mask & 0x3Fu) == 0x3Fu);
  const bool is_snorm =
      !is_srgb && ((tex.sign_mask & 0x3u) == 1u) &&
      (tex.dxgi_format == DXGI_FORMAT_R8_UNORM || tex.dxgi_format == DXGI_FORMAT_R16_UNORM ||
       tex.dxgi_format == DXGI_FORMAT_BC4_UNORM || ((tex.sign_mask & 0xFu) == 0x5u));
  const DXGI_FORMAT upload_fmt =
      is_srgb ? ToSrgbFormat(tex.dxgi_format)
              : (is_snorm ? ToSnormFormat(tex.dxgi_format) : tex.dxgi_format);
  const bool is_new_tex = !tex.resource;
  if (is_new_tex) {
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = tex.width;
    rd.Height = tex.height;
    rd.DepthOrArraySize = static_cast<UINT16>(array_slices);
    rd.MipLevels = static_cast<UINT16>(mip_levels);
    rd.Format = upload_fmt;
    rd.SampleDesc.Count = 1;
    // Sub-allocate immutable/streamed textures from 32 MB placed heaps (Tier-1 compatible) to
    // cut per-texture CreateCommittedResource latency during world-load and streaming bursts.
    bool placed_ok = false;
    constexpr uint64_t kTexHeapBytes = 32ull * 1024ull * 1024ull;
    constexpr uint64_t kMaxPlacedTexBytes = 8ull * 1024ull * 1024ull;
    D3D12_RESOURCE_ALLOCATION_INFO ai = backend.device()->GetResourceAllocationInfo(0, 1, &rd);
    if (ai.SizeInBytes > 0 && ai.SizeInBytes <= kMaxPlacedTexBytes && ai.Alignment > 0) {
      PlacedTexHeap* pool = nullptr;
      const uint64_t align_mask = ai.Alignment - 1ull;
      for (auto& h_entry : tex_heaps_) {
        const uint64_t off = (h_entry.cursor + align_mask) & ~align_mask;
        if (off + ai.SizeInBytes <= h_entry.capacity) {
          pool = &h_entry;
          break;
        }
      }
      if (!pool) {
        D3D12_HEAP_DESC hd{};
        hd.SizeInBytes = kTexHeapBytes;
        hd.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
        hd.Alignment = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        hd.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
        ComPtr<ID3D12Heap> new_heap;
        if (SUCCEEDED(backend.device()->CreateHeap(&hd, IID_PPV_ARGS(&new_heap)))) {
          tex_heaps_.push_back({std::move(new_heap), kTexHeapBytes, 0});
          pool = &tex_heaps_.back();
        }
      }
      if (pool) {
        const uint64_t off = (pool->cursor + align_mask) & ~align_mask;
        if (SUCCEEDED(backend.device()->CreatePlacedResource(
                pool->heap.Get(), off, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                IID_PPV_ARGS(&tex.resource)))) {
          pool->cursor = off + ai.SizeInBytes;
          placed_ok = true;
        }
      }
    }
    if (!placed_ok) {
      D3D12_HEAP_PROPERTIES hp{};
      hp.Type = D3D12_HEAP_TYPE_DEFAULT;
      if (FAILED(backend.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                           D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                           IID_PPV_ARGS(&tex.resource)))) {
        return;
      }
    }
    tex.state = D3D12_RESOURCE_STATE_COPY_DEST;
    tex.res_format = rd.Format;
    tex.res_w = static_cast<uint32_t>(rd.Width);
    tex.res_h = rd.Height;
    tex.res_flags = rd.Flags;
    if (!tex.srv.valid()) tex.srv = backend.AllocateSrv();
    if (tex.srv.valid()) {
      D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
      srvd.Format = upload_fmt;
      srvd.Shader4ComponentMapping = tex.swizzle;
      if (tex.is_cube) {
        srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        srvd.TextureCube.MipLevels = mip_levels;
      } else {
        srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvd.Texture2D.MipLevels = mip_levels;
      }
      backend.device()->CreateShaderResourceView(tex.resource.Get(), &srvd, tex.srv.cpu);
    }
  }

  // New textures record CopyTextureRegion + batched COPY_DEST -> ALL_SHADER_RESOURCE on the
  // frame preamble upload list; mid-frame re-uploads stay inline so earlier draws see old data.
  const bool use_preamble = is_new_tex;
  bool any_preamble_copy = false;
  if (!use_preamble && tex.state != D3D12_RESOURCE_STATE_COPY_DEST) {
    backend.TransitionResource(tex.resource.Get(), tex.state, D3D12_RESOURCE_STATE_COPY_DEST);
    tex.state = D3D12_RESOURCE_STATE_COPY_DEST;
  }

  bool upload_ok = true;
  if (tex.is_cube) {
    const uint32_t face_stride = (src_bytes + 4095u) & ~4095u;
    const uint32_t row_bytes = bw * bpb;
    const uint32_t row_pitch = (row_bytes + 255u) & ~255u;
    for (uint32_t face = 0; face < 6u; ++face) {
      const uint32_t f_addr = tex.data_addr + face * face_stride;
      uint32_t f_bytes = src_bytes;
      if (tex.is_physical) {
        const uint32_t po = f_addr & 0x1FFFFFFFu;
        if (po >= 0x20000000u) { upload_ok = false; break; }
        if (po + f_bytes > 0x20000000u) f_bytes = 0x20000000u - po;
      }
      const uint8_t* f_src = GuestGpuPtr(guest_base_, phys_base_, f_addr, !tex.is_physical);
      if (!IsTexRangeReadable(f_addr, f_src, f_bytes)) { upload_ok = false; break; }
      auto up = backend.AllocateUpload(row_pitch * bh, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT,
                                       UploadTag::kTex);
      if (!up.cpu_ptr) { upload_ok = false; break; }
      auto* dst = static_cast<uint8_t*>(up.cpu_ptr);
      if (tex.tiled) {
        for (uint32_t y = 0; y < bh; ++y) {
          UntileAndSwapRow(dst + y * row_pitch, f_src, f_bytes, 0u, y, bw, bw, bpb, tex.endian,
                           is_bc);
        }
      } else {
        for (uint32_t y = 0; y < bh; ++y) {
          if ((y + 1u) * row_bytes > f_bytes) break;
          uint8_t* dst_row = dst + y * row_pitch;
          const uint8_t* src_row = f_src + y * row_bytes;
          CopySwapByEndian(tex.endian, is_bc, dst_row, src_row, row_bytes);
        }
      }
      const uint32_t fw = is_bc ? std::max(4u, (tex.width + 3u) & ~3u) : tex.width;
      const uint32_t fh = is_bc ? std::max(4u, (tex.height + 3u) & ~3u) : tex.height;
      if (use_preamble) {
        if (backend.RecordTextureUpload(tex.resource.Get(), face, up.buffer, up.offset, upload_fmt,
                                        fw, fh, row_pitch)) {
          any_preamble_copy = true;
        }
      } else {
        D3D12_TEXTURE_COPY_LOCATION dloc{}, sloc{};
        dloc.pResource = tex.resource.Get();
        dloc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        dloc.SubresourceIndex = face;
        sloc.pResource = up.buffer;
        sloc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        sloc.PlacedFootprint.Offset = up.offset;
        sloc.PlacedFootprint.Footprint.Format = upload_fmt;
        sloc.PlacedFootprint.Footprint.Width = fw;
        sloc.PlacedFootprint.Footprint.Height = fh;
        sloc.PlacedFootprint.Footprint.Depth = 1;
        sloc.PlacedFootprint.Footprint.RowPitch = row_pitch;
        backend.cmd()->CopyTextureRegion(&dloc, 0, 0, 0, &sloc, nullptr);
      }
    }
  } else {
  uint32_t mip_byte_off = 0;
  bool in_packed_tail = false;
  uint32_t packed_tile_addr = 0;
  uint32_t packed_tile_bw = 0;
  uint32_t packed_tile_bytes = 0;
  for (uint32_t mip = 0; mip < mip_levels; ++mip) {
    const uint32_t mw = std::max(1u, tex.width >> mip);
    const uint32_t mh = std::max(1u, tex.height >> mip);
    const uint32_t mbw = is_bc ? std::max(1u, (mw + 3u) / 4u) : mw;
    const uint32_t mbh = is_bc ? std::max(1u, (mh + 3u) / 4u) : mh;
    // On Xbox 360 (Xenos), when PackedMips is set and min(mw, mh) <= 16, even mip 0
    // (e.g. 16x16 BC1 detail/mask textures) is stored at a non-zero offset inside the
    // 32x32 packed mip tail tile (at data_addr for mip 0, or mip_addr + mip_byte_off for mip > 0).
    const bool is_packed = (tex.packed_mips && (mw <= 16u || mh <= 16u));
    uint32_t px_blocks = 0, py_blocks = 0;
    uint32_t m_addr = 0;
    uint32_t m_src_bw = 0;
    uint32_t m_src_bytes = 0;
    if (is_packed) {
      if (!in_packed_tail) {
        packed_tile_addr = (mip == 0) ? tex.data_addr : (tex.mip_addr + mip_byte_off);
        packed_tile_bw = tex.tiled ? ((mbw + 31u) & ~31u) : std::max(mbw * 2u, 8u);
        const uint32_t packed_tile_bh = tex.tiled ? ((mbh + 31u) & ~31u) : std::max(mbh * 2u, 8u);
        packed_tile_bytes = packed_tile_bw * packed_tile_bh * bpb;
        if (tex.tiled) packed_tile_bytes = (packed_tile_bytes + 4095u) & ~4095u;
        in_packed_tail = true;
      }
      XenosPackedMipOffset(tex.width, tex.height, is_bc, mip, px_blocks, py_blocks);
      m_addr = packed_tile_addr;
      m_src_bw = packed_tile_bw;
      m_src_bytes = packed_tile_bytes;
    } else {
      m_src_bw = tex.tiled ? ((mbw + 31u) & ~31u) : mbw;
      const uint32_t m_src_bh = tex.tiled ? ((mbh + 31u) & ~31u) : mbh;
      m_src_bytes = m_src_bw * m_src_bh * bpb;
      if (tex.tiled) m_src_bytes = (m_src_bytes + 4095u) & ~4095u;
      m_addr = (mip == 0) ? tex.data_addr : (tex.mip_addr + mip_byte_off);
    }
    if (m_src_bytes == 0 || m_src_bytes > 64 * 1024 * 1024) break;
    if (tex.is_physical) {
      const uint32_t po = m_addr & 0x1FFFFFFFu;
      if (po >= 0x20000000u) { upload_ok = false; break; }
      if (po + m_src_bytes > 0x20000000u) m_src_bytes = 0x20000000u - po;
    }
    const uint8_t* m_src = GuestGpuPtr(guest_base_, phys_base_, m_addr, !tex.is_physical);
    if (!IsTexRangeReadable(m_addr, m_src, m_src_bytes)) { upload_ok = false; break; }

    const uint32_t m_row_bytes = mbw * bpb;
    const uint32_t dst_row_bytes = cpu_decode ? (mw * dst_bpp) : m_row_bytes;
    const uint32_t dst_rows = cpu_decode ? mh : mbh;
    const uint32_t m_row_pitch = (dst_row_bytes + 255u) & ~255u;
    auto up = backend.AllocateUpload(m_row_pitch * dst_rows, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT,
                                     UploadTag::kTex);
    if (!up.cpu_ptr) { upload_ok = false; break; }

    auto* dst = static_cast<uint8_t*>(up.cpu_ptr);
    if (cpu_decode && tex_block_scratch_.size() < m_row_bytes) {
      tex_block_scratch_.resize(m_row_bytes);
    }
    if (tex.tiled) {
      for (uint32_t y = 0; y < mbh; ++y) {
        uint8_t* row_out = cpu_decode ? tex_block_scratch_.data() : (dst + y * m_row_pitch);
        UntileAndSwapRow(row_out, m_src, m_src_bytes, px_blocks, py_blocks + y, mbw, m_src_bw, bpb,
                         tex.endian, is_bc);
        if (cpu_decode) {
          DecodeXenosBlockRow(tex.xenos_format, row_out, mbw, mw, mh, y, dst, m_row_pitch, is_snorm);
        }
      }
    } else if (is_packed) {
      const uint32_t packed_row_pitch_bytes = (m_src_bw * bpb + 255u) & ~255u;
      for (uint32_t y = 0; y < mbh; ++y) {
        const uint32_t src_off = (py_blocks + y) * packed_row_pitch_bytes + px_blocks * bpb;
        if (src_off + m_row_bytes > m_src_bytes) break;
        uint8_t* row_buf = cpu_decode ? tex_block_scratch_.data() : (dst + y * m_row_pitch);
        CopySwapByEndian(tex.endian, is_bc, row_buf, m_src + src_off, m_row_bytes);
        if (cpu_decode) {
          DecodeXenosBlockRow(tex.xenos_format, row_buf, mbw, mw, mh, y, dst, m_row_pitch, is_snorm);
        }
      }
    } else {
      for (uint32_t y = 0; y < mbh; ++y) {
        if ((y + 1u) * m_row_bytes > m_src_bytes) break;
        uint8_t* row_buf = cpu_decode ? tex_block_scratch_.data() : (dst + y * m_row_pitch);
        const uint8_t* src_row = m_src + y * m_row_bytes;
        CopySwapByEndian(tex.endian, is_bc, row_buf, src_row, m_row_bytes);
        if (cpu_decode) {
          DecodeXenosBlockRow(tex.xenos_format, row_buf, mbw, mw, mh, y, dst, m_row_pitch, is_snorm);
        }
      }
    }

    const uint32_t fp_w = dst_is_bc ? std::max(4u, (mw + 3u) & ~3u) : mw;
    const uint32_t fp_h = dst_is_bc ? std::max(4u, (mh + 3u) & ~3u) : mh;
    if (use_preamble) {
      if (backend.RecordTextureUpload(tex.resource.Get(), mip, up.buffer, up.offset, upload_fmt,
                                      fp_w, fp_h, m_row_pitch)) {
        any_preamble_copy = true;
      }
    } else {
      D3D12_TEXTURE_COPY_LOCATION dloc{}, sloc{};
      dloc.pResource = tex.resource.Get();
      dloc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      dloc.SubresourceIndex = mip;
      sloc.pResource = up.buffer;
      sloc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
      sloc.PlacedFootprint.Offset = up.offset;
      sloc.PlacedFootprint.Footprint.Format = upload_fmt;
      sloc.PlacedFootprint.Footprint.Width = fp_w;
      sloc.PlacedFootprint.Footprint.Height = fp_h;
      sloc.PlacedFootprint.Footprint.Depth = 1;
      sloc.PlacedFootprint.Footprint.RowPitch = m_row_pitch;
      backend.cmd()->CopyTextureRegion(&dloc, 0, 0, 0, &sloc, nullptr);
    }

    if (mip >= 1 && !is_packed) {
      mip_byte_off += (m_src_bytes + 4095u) & ~4095u;
    }
  }
  }

  if (use_preamble) {
    if (any_preamble_copy) {
      backend.FinalizeNewTextureUpload(tex.resource.Get());
      tex.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    } else {
      backend.TransitionResource(tex.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                 D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
      tex.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
    }
  } else {
    backend.TransitionResource(tex.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
    tex.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
  }
  if (upload_ok) {
    tex.uploaded_hash = h;
  }
}

void NativeD3DDevice::SetRenderTarget(uint32_t device_addr, uint32_t index, uint32_t surface_addr) {
  OpGuard og(last_op_, in_op_, "SetRenderTarget");
  auto& backend = D3D12Backend::Instance();
  uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  if (backend.phase_b_enabled()) {
    uint32_t hw_mask_out = 0xFFFFu;
    if (dev && guest_base_ && index < 4) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kRenderTarget0 + index * 4, surface_addr);
      const uint32_t sw_mask = surface_addr ? (ReadBE32(guest_base_, dev + CDeviceOffset::kColorWriteEnable0 + index * 4u) & 0xFu) : 0u;
      uint32_t hw_mask = ReadBE32(guest_base_, dev + CDeviceOffset::kRbColorMask);
      hw_mask = (hw_mask & ~(0xFu << (index * 4u))) | (sw_mask << (index * 4u));
      WriteBE32(guest_base_, dev + CDeviceOffset::kRbColorMask, hw_mask);
      hw_mask_out = hw_mask;
    }
    if (index < 4) guest_render_targets_[index] = surface_addr;
    uint8_t reset_vp = 0u;
    float vp_w = 0.0f, vp_h = 0.0f;
    if (index == 0) {
      GuestSurfMeta sm{};
      const uint32_t target = surface_addr ? surface_addr : guest_depth_stencil_;
      if (target && QueryGuestSurfDims(target, sm)) {
        const uint32_t h = sm.tile_height ? sm.tile_height : sm.height;
        vp_w = static_cast<float>(sm.width);
        vp_h = static_cast<float>(h);
        reset_vp = 1u;
        if (dev && guest_base_) {
          auto WriteF = [&](uint32_t off, float v) {
            uint32_t u = 0;
            std::memcpy(&u, &v, 4);
            WriteBE32(guest_base_, dev + off, u);
          };
          WriteF(CDeviceOffset::kViewportX, 0.0f);
          WriteF(CDeviceOffset::kViewportY, 0.0f);
          WriteF(CDeviceOffset::kViewportWidth, vp_w);
          WriteF(CDeviceOffset::kViewportHeight, vp_h);
          WriteF(CDeviceOffset::kViewportMinZ, 0.0f);
          WriteF(CDeviceOffset::kViewportMaxZ, 1.0f);
          WriteBE32(guest_base_, dev + CDeviceOffset::kScissorLeft, 0);
          WriteBE32(guest_base_, dev + CDeviceOffset::kScissorTop, 0);
          WriteBE32(guest_base_, dev + CDeviceOffset::kScissorRight, sm.width);
          WriteBE32(guest_base_, dev + CDeviceOffset::kScissorBottom, h);
        }
      }
    }
    backend.cmd_ring().Push(
        CmdOp::kDevSetRenderTarget,
        CmdDevSetRenderTarget{index, surface_addr, hw_mask_out, reset_vp, vp_w, vp_h});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (index < 4) render_targets_[index] = surface_addr;
  if (dev && guest_base_ && index < 4) {
    WriteBE32(guest_base_, dev + CDeviceOffset::kRenderTarget0 + index * 4, surface_addr);
    // Keep hardware RB_COLOR_MASK (+10460) in sync with software D3DRS_COLORWRITEENABLE (+12036..12048)
    const uint32_t sw_mask = surface_addr ? (ReadBE32(guest_base_, dev + CDeviceOffset::kColorWriteEnable0 + index * 4u) & 0xFu) : 0u;
    uint32_t hw_mask = ReadBE32(guest_base_, dev + CDeviceOffset::kRbColorMask);
    hw_mask = (hw_mask & ~(0xFu << (index * 4u))) | (sw_mask << (index * 4u));
    WriteBE32(guest_base_, dev + CDeviceOffset::kRbColorMask, hw_mask);
  }
  // Direct3D 9 / Xbox 360 D3D9x (sub_823621C8 -> sub_8291B870 -> SetViewport):
  // Setting RT0 automatically resets viewport and scissor rect to the active target size.
  if (index == 0) {
    GuestSurface* s = surface_addr ? GetOrDiscoverSurface(surface_addr, false)
                                   : (depth_stencil_ ? GetOrDiscoverSurface(depth_stencil_, true) : nullptr);
    if (s) {
      const uint32_t vp_h = s->tile_height ? s->tile_height : s->height;
      viewport_ = {0.0f, 0.0f, static_cast<float>(s->width), static_cast<float>(vp_h), 0.0f, 1.0f};
      scissor_ = {0, 0, static_cast<int32_t>(s->width), static_cast<int32_t>(vp_h), false};
      if (dev && guest_base_) {
        auto WriteF = [&](uint32_t off, float v) {
          uint32_t u = 0;
          std::memcpy(&u, &v, 4);
          WriteBE32(guest_base_, dev + off, u);
        };
        WriteF(CDeviceOffset::kViewportX, viewport_.x);
        WriteF(CDeviceOffset::kViewportY, viewport_.y);
        WriteF(CDeviceOffset::kViewportWidth, viewport_.width);
        WriteF(CDeviceOffset::kViewportHeight, viewport_.height);
        WriteF(CDeviceOffset::kViewportMinZ, viewport_.min_z);
        WriteF(CDeviceOffset::kViewportMaxZ, viewport_.max_z);
        WriteBE32(guest_base_, dev + CDeviceOffset::kScissorLeft, 0);
        WriteBE32(guest_base_, dev + CDeviceOffset::kScissorTop, 0);
        WriteBE32(guest_base_, dev + CDeviceOffset::kScissorRight, s->width);
        WriteBE32(guest_base_, dev + CDeviceOffset::kScissorBottom, vp_h);
      }
    }
  }
}

void NativeD3DDevice::SetDepthStencilSurface(uint32_t device_addr, uint32_t surface_addr) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    guest_depth_stencil_ = surface_addr;
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kDepthStencil, surface_addr);
    }
    uint8_t reset_vp = 0u;
    float vp_w = 0.0f, vp_h = 0.0f;
    if (!guest_render_targets_[0] && surface_addr) {
      GuestSurfMeta sm{};
      if (QueryGuestSurfDims(surface_addr, sm)) {
        reset_vp = 1u;
        vp_w = static_cast<float>(sm.width);
        vp_h = static_cast<float>(sm.height);
      }
    }
    backend.cmd_ring().Push(CmdOp::kDevSetDepthStencil,
                            CmdDevSetDepthStencil{surface_addr, reset_vp, vp_w, vp_h});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  depth_stencil_ = surface_addr;
  uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  if (dev && guest_base_) {
    WriteBE32(guest_base_, dev + CDeviceOffset::kDepthStencil, surface_addr);
  }
  if (!render_targets_[0] && surface_addr) {
    if (GuestSurface* ds = GetOrDiscoverSurface(surface_addr, true)) {
      viewport_ = {0.0f, 0.0f, static_cast<float>(ds->width), static_cast<float>(ds->height), 0.0f, 1.0f};
      scissor_ = {0, 0, static_cast<int32_t>(ds->width), static_cast<int32_t>(ds->height), false};
    }
  }
}

void NativeD3DDevice::SetViewportFloat(uint32_t device_addr, float x, float y, float w, float h,
                                       float min_z, float max_z) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_) {
      auto WriteF = [&](uint32_t off, float v) {
        uint32_t u = 0;
        std::memcpy(&u, &v, 4);
        WriteBE32(guest_base_, dev + off, u);
      };
      WriteF(CDeviceOffset::kViewportX, x);
      WriteF(CDeviceOffset::kViewportY, y);
      WriteF(CDeviceOffset::kViewportWidth, w);
      WriteF(CDeviceOffset::kViewportHeight, h);
      WriteF(CDeviceOffset::kViewportMinZ, min_z);
      WriteF(CDeviceOffset::kViewportMaxZ, max_z);
    }
    backend.cmd_ring().Push(CmdOp::kDevSetViewportFloat,
                            CmdDevSetViewportFloat{x, y, w, h, min_z, max_z});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  viewport_.x = x;
  viewport_.y = y;
  viewport_.width = w;
  viewport_.height = h;
  viewport_.min_z = min_z;
  viewport_.max_z = max_z;
  uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  if (dev && guest_base_) {
    auto WriteF = [&](uint32_t off, float v) {
      uint32_t u = 0;
      std::memcpy(&u, &v, 4);
      WriteBE32(guest_base_, dev + off, u);
    };
    WriteF(CDeviceOffset::kViewportX, x);
    WriteF(CDeviceOffset::kViewportY, y);
    WriteF(CDeviceOffset::kViewportWidth, w);
    WriteF(CDeviceOffset::kViewportHeight, h);
    WriteF(CDeviceOffset::kViewportMinZ, min_z);
    WriteF(CDeviceOffset::kViewportMaxZ, max_z);
  }
}

void NativeD3DDevice::SetViewport(uint32_t device_addr, uint32_t viewport_addr) {
  if (!viewport_addr || !guest_base_) return;
  float x = static_cast<float>(ReadBE32(guest_base_, viewport_addr + 0));
  float y = static_cast<float>(ReadBE32(guest_base_, viewport_addr + 4));
  float w = static_cast<float>(ReadBE32(guest_base_, viewport_addr + 8));
  float h = static_cast<float>(ReadBE32(guest_base_, viewport_addr + 12));
  float min_z = ReadBEFloat(guest_base_, viewport_addr + 16);
  float max_z = ReadBEFloat(guest_base_, viewport_addr + 20);
  SetViewportFloat(device_addr, x, y, w, h, min_z, max_z);
}

void NativeD3DDevice::SetScissorRect(uint32_t device_addr, uint32_t rect_addr) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (!rect_addr || !guest_base_) return;
    const int32_t l = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 0));
    const int32_t t = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 4));
    const int32_t r = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 8));
    const int32_t b = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 12));
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kScissorLeft, static_cast<uint32_t>(l));
      WriteBE32(guest_base_, dev + CDeviceOffset::kScissorTop, static_cast<uint32_t>(t));
      WriteBE32(guest_base_, dev + CDeviceOffset::kScissorRight, static_cast<uint32_t>(r));
      WriteBE32(guest_base_, dev + CDeviceOffset::kScissorBottom, static_cast<uint32_t>(b));
    }
    backend.cmd_ring().Push(CmdOp::kDevSetScissor, CmdDevSetScissor{l, t, r, b});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (!rect_addr || !guest_base_) return;
  scissor_.left = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 0));
  scissor_.top = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 4));
  scissor_.right = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 8));
  scissor_.bottom = static_cast<int32_t>(ReadBE32(guest_base_, rect_addr + 12));
  uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  if (dev) {
    WriteBE32(guest_base_, dev + CDeviceOffset::kScissorLeft, static_cast<uint32_t>(scissor_.left));
    WriteBE32(guest_base_, dev + CDeviceOffset::kScissorTop, static_cast<uint32_t>(scissor_.top));
    WriteBE32(guest_base_, dev + CDeviceOffset::kScissorRight, static_cast<uint32_t>(scissor_.right));
    WriteBE32(guest_base_, dev + CDeviceOffset::kScissorBottom, static_cast<uint32_t>(scissor_.bottom));
  }
}

void NativeD3DDevice::BeginTiling(uint32_t device_addr, uint32_t flags, uint32_t count,
                                  uint32_t tile_rects_addr, uint32_t clear_color_addr,
                                  float clear_z, uint32_t clear_stencil) {
  OpGuard og(last_op_, in_op_, "BeginTiling");
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    CmdDevBeginTiling p{};
    p.flags = flags;
    p.count = (count > 0 && count <= 16) ? count : 0u;
    p.clear_z = clear_z;
    p.clear_stencil = clear_stencil;
    uint32_t union_w = 0, union_h = 0;
    if (guest_base_ && tile_rects_addr && p.count > 0) {
      for (uint32_t i = 0; i < p.count; ++i) {
        const uint32_t x1 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 0u);
        const uint32_t y1 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 4u);
        const uint32_t x2 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 8u);
        const uint32_t y2 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 12u);
        p.tile_rects[i][0] = static_cast<LONG>(x1);
        p.tile_rects[i][1] = static_cast<LONG>(y1);
        p.tile_rects[i][2] = static_cast<LONG>(x2);
        p.tile_rects[i][3] = static_cast<LONG>(y2);
        if (x2 <= 4096u) union_w = std::max(union_w, x2);
        if (y2 <= 4096u) union_h = std::max(union_h, y2);
      }
    }
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kTileCount, count);
      if (union_w && union_h) {
        WriteBE32(guest_base_, dev + CDeviceOffset::kTileUnionWidth, union_w);
        WriteBE32(guest_base_, dev + CDeviceOffset::kTileUnionHeight, union_h);
      }
    }
    if ((flags & 0x1u) == 0 && clear_color_addr && guest_base_) {
      float r = std::clamp(ReadBEFloat(guest_base_, clear_color_addr + 0), 0.0f, 1.0f);
      float g = std::clamp(ReadBEFloat(guest_base_, clear_color_addr + 4), 0.0f, 1.0f);
      float b = std::clamp(ReadBEFloat(guest_base_, clear_color_addr + 8), 0.0f, 1.0f);
      float a = std::clamp(ReadBEFloat(guest_base_, clear_color_addr + 12), 0.0f, 1.0f);
      p.has_clear_col = 1u;
      p.clear_col_argb = (static_cast<uint32_t>(a * 255.0f) << 24) |
                         (static_cast<uint32_t>(r * 255.0f) << 16) |
                         (static_cast<uint32_t>(g * 255.0f) << 8) |
                         static_cast<uint32_t>(b * 255.0f);
    }
    guest_last_pred_mask_ = 0u;
    if ((flags & 0x1u) == 0 && !backend.BeginFrame()) return;
    backend.cmd_ring().Push(CmdOp::kDevBeginTiling, p);
    return;
  }
  uint32_t union_w = 0, union_h = 0;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    tiling_count_ = (count > 0 && count <= 16) ? count : 0;
    pred_mask_ = 0;
    if (guest_base_ && tile_rects_addr && count > 0 && count <= 16) {
      for (uint32_t i = 0; i < count; ++i) {
        uint32_t x1 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 0u);
        uint32_t y1 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 4u);
        uint32_t x2 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 8u);
        uint32_t y2 = ReadBE32(guest_base_, tile_rects_addr + i * 16u + 12u);
        tile_rects_[i] = {static_cast<LONG>(x1), static_cast<LONG>(y1),
                          static_cast<LONG>(x2), static_cast<LONG>(y2)};
        if (x2 <= 4096u) union_w = std::max(union_w, x2);
        if (y2 <= 4096u) union_h = std::max(union_h, y2);
      }
    }
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kTileCount, count);
      if (union_w && union_h) {
        WriteBE32(guest_base_, dev + CDeviceOffset::kTileUnionWidth, union_w);
        WriteBE32(guest_base_, dev + CDeviceOffset::kTileUnionHeight, union_h);
      }
    }
    // Expand any EDRAM tile-sized render targets / depth stencil to the full tiled union extent
    // so native D3D12 renders the entire scene in one pass without tile clipping.
    if (union_w > 0 && union_h > 0) {
      for (uint32_t i = 0; i < 4; ++i) {
        if (render_targets_[i]) {
          if (GuestSurface* s = GetOrDiscoverSurface(render_targets_[i], false)) {
            EnsureSurfaceMinSize(*s, union_w, union_h);
          }
        }
      }
      if (depth_stencil_) {
        if (GuestSurface* ds = GetOrDiscoverSurface(depth_stencil_, true)) {
          EnsureSurfaceMinSize(*ds, union_w, union_h);
        }
      }
      if (viewport_.width < static_cast<float>(union_w) ||
          viewport_.height < static_cast<float>(union_h)) {
        viewport_.x = 0.0f;
        viewport_.y = 0.0f;
        viewport_.width = static_cast<float>(union_w);
        viewport_.height = static_cast<float>(union_h);
      }
    }
  }
  // Match Xbox 360 BeginTiling (sub_829238A0): unless D3DTILING_NO_FIRST_TILE_CLEAR (bit 0) is set,
  // clear all bound color targets and depth/stencil (0x3F).
  if ((flags & 0x1u) == 0) {
    const uint32_t cflags = D3DCLEAR_TARGET0 | D3DCLEAR_TARGET1 | D3DCLEAR_TARGET2 |
                            D3DCLEAR_TARGET3 | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    ClearF(device_addr, cflags, 0, clear_color_addr, clear_z, clear_stencil);
  }
}

void NativeD3DDevice::EndTiling() {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    guest_last_pred_mask_ = 0u;
    backend.cmd_ring().PushEmpty(CmdOp::kDevEndTiling);
    return;
  }
  pred_mask_ = 0;
  tiling_count_ = 0;
}

void NativeD3DDevice::SetPredication(uint32_t mask) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (guest_last_pred_mask_ != mask) {
      guest_last_pred_mask_ = mask;
      backend.cmd_ring().Push(CmdOp::kDevSetPredication, CmdUint{mask});
    }
    return;
  }
  pred_mask_ = mask;
}

void NativeD3DDevice::SetStreamSource(uint32_t device_addr, uint32_t stream, uint32_t vb_addr,
                                      uint32_t offset_bytes, uint32_t stride) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (stream < 4u) guest_streams_[stream] = {vb_addr, offset_bytes, stride};
    if (device_addr && guest_base_ && stream < streams_.size()) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kStreamSource0 + stream * 4, vb_addr);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (stream < streams_.size()) {
    streams_[stream] = {vb_addr, offset_bytes, stride};
    if (device_addr && guest_base_) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kStreamSource0 + stream * 4, vb_addr);
    }
  }
}

void NativeD3DDevice::SetIndices(uint32_t device_addr, uint32_t ib_addr) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    guest_index_buffer_ = ib_addr;
    if (device_addr && guest_base_) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kIndexBuffer, ib_addr);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  index_buffer_ = ib_addr;
  if (device_addr && guest_base_) {
    WriteBE32(guest_base_, device_addr + CDeviceOffset::kIndexBuffer, ib_addr);
  }
}

void NativeD3DDevice::SubmitMeshDrawFast(uint32_t device_addr, const MeshStreamBind* binds,
                                         uint32_t bind_count, bool update_ib, uint32_t ib_addr,
                                         bool do_draw, uint32_t prim_type, uint32_t start_index,
                                         uint32_t index_count, uint32_t vertex_count) {
  FlushPendingBeginVertices();
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    for (uint32_t i = 0; i < bind_count; ++i) {
      const auto& b = binds[i];
      if (b.stream < 4u) guest_streams_[b.stream] = {b.vb_addr, 0u, b.stride};
    }
    if (update_ib) {
      guest_index_buffer_ = ib_addr;
      if (device_addr && guest_base_) {
        WriteBE32(guest_base_, device_addr + CDeviceOffset::kIndexBuffer, ib_addr);
      }
    }
    if (!do_draw) return;
    if (ib_addr) {
      SnapshotGuestDrawIndexedVertices(device_addr, prim_type, 0, start_index, index_count);
    } else {
      SnapshotGuestDrawVertices(device_addr, prim_type, 0u, vertex_count);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  for (uint32_t i = 0; i < bind_count; ++i) {
    const auto& b = binds[i];
    if (b.stream < streams_.size()) {
      streams_[b.stream] = {b.vb_addr, 0u, b.stride};
    }
  }
  if (update_ib) {
    index_buffer_ = ib_addr;
    if (device_addr && guest_base_) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kIndexBuffer, ib_addr);
    }
  }
  if (!do_draw) return;
  if (ib_addr) {
    DrawIndexedVerticesLocked(device_addr, prim_type, 0, start_index, index_count);
  } else {
    DrawVerticesLocked(device_addr, prim_type, 0u, vertex_count);
  }
}

void NativeD3DDevice::SetTexture(uint32_t device_addr, uint32_t sampler, uint32_t tex_addr) {
  // Xbox 360 D3DVERTEXTEXTURESAMPLER0..3 = 256..259 (or 257..260 on PC D3D9) -> slots 16..19.
  if (sampler >= 256u && sampler <= 259u) {
    sampler = 16u + (sampler - 256u);
  } else if (sampler == 260u) {
    sampler = 19u;
  }
  if (D3D12Backend::Instance().phase_b_enabled()) {
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_ && sampler < 20u) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kTexture0 + sampler * 4u, tex_addr);
      guest_tex_hdr_valid_mask_ &= ~(1u << sampler);
      guest_tex_hdr_checked_mask_ &= ~(1u << sampler);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (sampler < bound_textures_.size()) {
    bound_textures_[sampler] = tex_addr;
    uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_ && sampler < 20u) {
      WriteBE32(guest_base_, dev + CDeviceOffset::kTexture0 + sampler * 4u, tex_addr);
    }
  }
}

void NativeD3DDevice::SetVertexDeclaration(uint32_t device_addr, uint32_t decl_addr) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    if (device_addr && guest_base_) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kVertexDecl, decl_addr);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  vertex_decl_ = decl_addr;
  if (device_addr && guest_base_) {
    WriteBE32(guest_base_, device_addr + CDeviceOffset::kVertexDecl, decl_addr);
  }
}

void NativeD3DDevice::SetVertexShader(uint32_t device_addr, uint32_t shader_addr) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    if (device_addr && guest_base_) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kVertexShader, shader_addr);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  vertex_shader_ = shader_addr;
  if (device_addr && guest_base_) {
    WriteBE32(guest_base_, device_addr + CDeviceOffset::kVertexShader, shader_addr);
  }
}

void NativeD3DDevice::SetPixelShader(uint32_t device_addr, uint32_t shader_addr) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    if (device_addr && guest_base_) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kPixelShader, shader_addr);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  pixel_shader_ = shader_addr;
  if (device_addr && guest_base_) {
    WriteBE32(guest_base_, device_addr + CDeviceOffset::kPixelShader, shader_addr);
  }
}

static inline uint64_t DiffCopyShaderConstants(uint8_t* dst, const uint8_t* src,
                                                 uint32_t start_reg, uint32_t count) {
  uint64_t dirty = 0ull;
  uint32_t reg = start_reg;
  uint32_t rem = count;
  while (rem > 0u) {
    const uint32_t chunk = reg >> 2;
    const uint32_t reg_in_chunk = reg & 3u;
    const uint32_t take = std::min(rem, 4u - reg_in_chunk);
    bool changed = false;
#if defined(__x86_64__) || defined(_M_X64)
    for (uint32_t i = 0; i < take; ++i) {
      const __m128i s = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i * 16u));
      const __m128i d = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dst + i * 16u));
      if (_mm_movemask_epi8(_mm_cmpeq_epi32(s, d)) != 0xFFFF) {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i * 16u), s);
        changed = true;
      }
    }
#else
    if (std::memcmp(dst, src, take * 16u) != 0) {
      std::memcpy(dst, src, take * 16u);
      changed = true;
    }
#endif
    if (changed) {
      dirty |= (0x8000000000000000ull >> chunk);
    }
    dst += take * 16u;
    src += take * 16u;
    reg += take;
    rem -= take;
  }
  return dirty;
}

void NativeD3DDevice::SetVertexShaderConstantF(uint32_t device_addr, uint32_t start_reg,
                                               uint32_t data_addr, uint32_t count) {
  if (!data_addr || !guest_base_ || count == 0u || start_reg >= 256u) return;
  count = std::min(count, 256u - start_reg);
  const uint8_t* src = GuestVirtPtr(guest_base_, data_addr);
  const uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  if (phase_b_cached_) {
    if (dev) {
      uint8_t* dst = GuestVirtPtr(guest_base_, dev + CDeviceOffset::kVsConstants + start_reg * 16u);
      guest_vs_dirty_ |= DiffCopyShaderConstants(dst, src, start_reg, count);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (dev) {
    uint8_t* dst = GuestVirtPtr(guest_base_, dev + CDeviceOffset::kVsConstants + start_reg * 16u);
    const uint64_t mbits = DiffCopyShaderConstants(dst, src, start_reg, count);
    vs_dirty_bits_ |= mbits;
    guest_vs_dirty_ |= mbits;
  } else {
    CopySwap32(&vs_const_f_[start_reg * 4], src, count * 16u);
  }
}

void NativeD3DDevice::SetPixelShaderConstantF(uint32_t device_addr, uint32_t start_reg,
                                              uint32_t data_addr, uint32_t count) {
  if (!data_addr || !guest_base_ || count == 0u || start_reg >= 224u) return;
  count = std::min(count, 224u - start_reg);
  const uint8_t* src = GuestVirtPtr(guest_base_, data_addr);
  const uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  if (phase_b_cached_) {
    if (dev) {
      uint8_t* dst = GuestVirtPtr(guest_base_, dev + CDeviceOffset::kPsConstants + start_reg * 16u);
      guest_ps_dirty_ |= DiffCopyShaderConstants(dst, src, start_reg, count);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (dev) {
    uint8_t* dst = GuestVirtPtr(guest_base_, dev + CDeviceOffset::kPsConstants + start_reg * 16u);
    const uint64_t mbits = DiffCopyShaderConstants(dst, src, start_reg, count);
    ps_dirty_bits_ |= mbits;
    guest_ps_dirty_ |= mbits;
  } else {
    CopySwap32(&ps_const_f_[start_reg * 4], src, count * 16u);
  }
}

void NativeD3DDevice::SetVertexShaderConstantB(uint32_t /*device_addr*/, uint32_t start_reg,
                                               uint32_t data_addr, uint32_t count) {
  if (D3D12Backend::Instance().phase_b_enabled()) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (!data_addr || !guest_base_) return;
  for (uint32_t i = 0; i < count && (start_reg + i) < 32; ++i) {
    if (ReadBE32(guest_base_, data_addr + i * 4)) vs_const_b_ |= (1u << (start_reg + i));
    else vs_const_b_ &= ~(1u << (start_reg + i));
  }
}

void NativeD3DDevice::SetPixelShaderConstantB(uint32_t /*device_addr*/, uint32_t start_reg,
                                              uint32_t data_addr, uint32_t count) {
  if (D3D12Backend::Instance().phase_b_enabled()) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (!data_addr || !guest_base_) return;
  for (uint32_t i = 0; i < count && (start_reg + i) < 32; ++i) {
    if (ReadBE32(guest_base_, data_addr + i * 4)) ps_const_b_ |= (1u << (start_reg + i));
    else ps_const_b_ &= ~(1u << (start_reg + i));
  }
}

void NativeD3DDevice::SetVertexShaderConstantI(uint32_t /*device_addr*/, uint32_t start_reg,
                                               uint32_t data_addr, uint32_t count) {
  if (D3D12Backend::Instance().phase_b_enabled()) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (!data_addr || !guest_base_ || start_reg >= 16) return;
  count = std::min(count, 16u - start_reg);
  CopySwap32(&vs_const_i_[start_reg * 4], GuestVirtPtr(guest_base_, data_addr), count * 16u);
}

void NativeD3DDevice::SetPixelShaderConstantI(uint32_t /*device_addr*/, uint32_t start_reg,
                                              uint32_t data_addr, uint32_t count) {
  if (D3D12Backend::Instance().phase_b_enabled()) return;
  std::lock_guard<std::mutex> lock(mutex_);
  if (!data_addr || !guest_base_ || start_reg >= 16) return;
  count = std::min(count, 16u - start_reg);
  CopySwap32(&ps_const_i_[start_reg * 4], GuestVirtPtr(guest_base_, data_addr), count * 16u);
}

void NativeD3DDevice::SetAlphaBlendEnable(uint32_t device_addr, uint32_t value) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    if (device_addr && guest_base_) {
      uint32_t cur = ReadBE32(guest_base_, device_addr + CDeviceOffset::kAlphaBlendEnable);
      cur = (cur & 0x7FFFFFFFu) | ((value != 0) ? 0x80000000u : 0u);
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kAlphaBlendEnable, cur);
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  alpha_blend_enable_ = (value != 0);
  if (device_addr && guest_base_) {
    uint32_t cur = ReadBE32(guest_base_, device_addr + CDeviceOffset::kAlphaBlendEnable);
    cur = (cur & 0x7FFFFFFFu) | (alpha_blend_enable_ ? 0x80000000u : 0u);
    WriteBE32(guest_base_, device_addr + CDeviceOffset::kAlphaBlendEnable, cur);
  }
}

uint32_t NativeD3DDevice::GetAlphaBlendEnable(uint32_t device_addr) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    const uint32_t dev = device_addr ? device_addr : device_guest_addr_;
    if (dev && guest_base_) {
      return (ReadBE32(guest_base_, dev + CDeviceOffset::kAlphaBlendEnable) & 0x80000000u) ? 1u : 0u;
    }
    return 0u;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return alpha_blend_enable_ ? 1u : 0u;
}

void NativeD3DDevice::SetBlendOp(uint32_t /*d*/, uint32_t v) { if (D3D12Backend::Instance().phase_b_enabled()) return; std::lock_guard<std::mutex> l(mutex_); blend_op_ = v; }
void NativeD3DDevice::SetSrcBlend(uint32_t /*d*/, uint32_t v) { if (D3D12Backend::Instance().phase_b_enabled()) return; std::lock_guard<std::mutex> l(mutex_); src_blend_ = v; }
void NativeD3DDevice::SetDestBlend(uint32_t /*d*/, uint32_t v) { if (D3D12Backend::Instance().phase_b_enabled()) return; std::lock_guard<std::mutex> l(mutex_); dest_blend_ = v; }
void NativeD3DDevice::SetBlendOpAlpha(uint32_t /*d*/, uint32_t v) { if (D3D12Backend::Instance().phase_b_enabled()) return; std::lock_guard<std::mutex> l(mutex_); blend_op_alpha_ = v; }
void NativeD3DDevice::SetSrcBlendAlpha(uint32_t /*d*/, uint32_t v) { if (D3D12Backend::Instance().phase_b_enabled()) return; std::lock_guard<std::mutex> l(mutex_); src_blend_alpha_ = v; }
void NativeD3DDevice::SetDestBlendAlpha(uint32_t /*d*/, uint32_t v) { if (D3D12Backend::Instance().phase_b_enabled()) return; std::lock_guard<std::mutex> l(mutex_); dest_blend_alpha_ = v; }

void NativeD3DDevice::BindRenderTargetsAndViewport(GuestSurface* const rt_surfs[4],
                                                   GuestSurface* ds_surf,
                                                   bool viewport_disabled,
                                                   const uint8_t* dev_ptr) {
  auto& backend = D3D12Backend::Instance();
  const uint8_t* dp = dev_ptr ? dev_ptr : ActiveCDevicePtr();
  uint32_t raw_scissor_en = 0u;
  if (dp) std::memcpy(&raw_scissor_en, dp + CDeviceOffset::kScissorTestEnable, 4);
  const bool scissor_en = (raw_scissor_en != 0u);
  const uint32_t bb_w = backend.width();
  const uint32_t bb_h = backend.height();
  if (rt_state_valid_ && last_rt_fast_.valid && rt_state_frame_ == stat_swaps_ &&
      last_rt_fast_.frame == stat_swaps_ && last_rt_fast_.vp_disabled == viewport_disabled &&
      last_rt_fast_.scissor_en == scissor_en && last_rt_fast_.pred_mask == pred_mask_ &&
      last_rt_fast_.tiling_count == tiling_count_ &&
      last_rt_fast_.tile1_top == tile_rects_[1].top && last_rt_fast_.bb_w == bb_w &&
      last_rt_fast_.bb_h == bb_h && last_rt_fast_.ds_ptr == ds_surf &&
      last_rt_fast_.rt_ptrs[0] == rt_surfs[0] && last_rt_fast_.rt_ptrs[1] == rt_surfs[1] &&
      last_rt_fast_.rt_ptrs[2] == rt_surfs[2] && last_rt_fast_.rt_ptrs[3] == rt_surfs[3] &&
      std::memcmp(last_rt_fast_.vp_bytes, &viewport_, 24) == 0 &&
      std::memcmp(last_rt_fast_.sc_bytes, &scissor_, 16) == 0) {
    bool states_ok = true;
    for (uint32_t i = 0; i < 4; ++i) {
      if (const GuestSurface* s = rt_surfs[i]) {
        if (s->resource && s->rtv.cpu.ptr &&
            (s->state != D3D12_RESOURCE_STATE_RENDER_TARGET || s->cleared_by_resolve)) {
          states_ok = false;
          break;
        }
      }
    }
    if (states_ok && ds_surf && ds_surf->resource && ds_surf->dsv.cpu.ptr &&
        (ds_surf->state != D3D12_RESOURCE_STATE_DEPTH_WRITE || ds_surf->cleared_by_resolve)) {
      states_ok = false;
    }
    if (states_ok) return;
  }
  ReplayCmdList* cmd = backend.cmd();

  D3D12_CPU_DESCRIPTOR_HANDLE rtvs[4]{};
  uint32_t num_rts = 0;
  uint32_t active_rt_w = 0;
  uint32_t active_rt_h = 0;
  uint32_t active_rt_phys_w = 0;
  uint32_t active_rt_phys_h = 0;
  bool active_rt_scaled = false;
  float active_rt_sx = 1.0f;
  float active_rt_sy = 1.0f;
  uint32_t active_rt_tile_h = 0;
  D3D12_RESOURCE_BARRIER rt_barriers[5]{};
  uint32_t rt_barrier_count = 0;
  auto QueueBarrier = [&](ID3D12Resource* res, D3D12_RESOURCE_STATES before,
                          D3D12_RESOURCE_STATES after) {
    if (!res || before == after) return;
    D3D12_RESOURCE_BARRIER& b = rt_barriers[rt_barrier_count++];
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  };
  for (uint32_t i = 0; i < 4; ++i) {
    if (GuestSurface* s = rt_surfs[i]) {
      if (s->resource && s->rtv.cpu.ptr) {
        if (s->state != D3D12_RESOURCE_STATE_RENDER_TARGET) {
          QueueBarrier(s->resource.Get(), s->state, D3D12_RESOURCE_STATE_RENDER_TARGET);
          s->state = D3D12_RESOURCE_STATE_RENDER_TARGET;
        }
        s->cleared_by_resolve = false;
        if (num_rts == 0) {
          active_rt_w = s->width;
          active_rt_h = s->height;
          active_rt_phys_w = s->phys_width ? s->phys_width : s->width;
          active_rt_phys_h = s->phys_height ? s->phys_height : s->height;
          active_rt_scaled = s->scaled;
          active_rt_sx = s->scale_x;
          active_rt_sy = s->scale_y;
          active_rt_tile_h = s->tile_height;
        }
        rtvs[num_rts++] = s->rtv.cpu;
      }
    }
  }
  D3D12_CPU_DESCRIPTOR_HANDLE dsv_handle{};
  D3D12_CPU_DESCRIPTOR_HANDLE* p_dsv = nullptr;
  if (GuestSurface* ds = ds_surf) {
    if (ds->resource && ds->dsv.cpu.ptr) {
      if (ds->state != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
        QueueBarrier(ds->resource.Get(), ds->state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        ds->state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
      }
      ds->cleared_by_resolve = false;
      if (active_rt_w == 0) {
        active_rt_w = ds->width;
        active_rt_h = ds->height;
        active_rt_phys_w = ds->phys_width ? ds->phys_width : ds->width;
        active_rt_phys_h = ds->phys_height ? ds->phys_height : ds->height;
        active_rt_scaled = ds->scaled;
        active_rt_sx = ds->scale_x;
        active_rt_sy = ds->scale_y;
        dsv_handle = ds->dsv.cpu;
        p_dsv = &dsv_handle;
      } else {
        const uint32_t ds_pw = ds->phys_width ? ds->phys_width : ds->width;
        const uint32_t ds_ph = ds->phys_height ? ds->phys_height : ds->height;
        // D3D12 OMSetRenderTargets returns E_INVALIDARG if bound DSV dimensions don't match RTV0.
        if (ds_pw == active_rt_phys_w && ds_ph == active_rt_phys_h) {
          dsv_handle = ds->dsv.cpu;
          p_dsv = &dsv_handle;
        }
      }
    }
  }
  if (rt_barrier_count > 0) {
    backend.GpuProfAddBarrierCall(rt_barrier_count);
    cmd->ResourceBarrier(rt_barrier_count, rt_barriers);
  }

  bool drawing_to_swapchain = false;
  if (num_rts == 0 && !p_dsv) {
    rtvs[0].ptr = static_cast<SIZE_T>(-1);
    num_rts = 1;
    active_rt_w = backend.width();
    active_rt_h = backend.height();
    active_rt_phys_w = backend.width();
    active_rt_phys_h = backend.height();
    drawing_to_swapchain = true;
  }

  if (rt_state_frame_ != stat_swaps_) {
    rt_state_frame_ = stat_swaps_;
    rt_state_valid_ = false;
  }
  const SIZE_T cur_dsv = p_dsv ? p_dsv->ptr : 0u;
  bool rts_changed = (!rt_state_valid_ || num_rts != last_num_rts_ || cur_dsv != last_dsv_);
  if (!rts_changed) {
    for (uint32_t i = 0; i < num_rts; ++i) {
      if (rtvs[i].ptr != last_rtvs_[i]) {
        rts_changed = true;
        break;
      }
    }
  }
  if (rts_changed) {
    if (drawing_to_swapchain) {
      backend.CmdOMSetBackbufferTarget();
    } else {
      cmd->OMSetRenderTargets(num_rts, num_rts ? rtvs : nullptr, FALSE, p_dsv);
    }
    last_num_rts_ = num_rts;
    for (uint32_t i = 0; i < 4; ++i) last_rtvs_[i] = (i < num_rts) ? rtvs[i].ptr : 0u;
    last_dsv_ = cur_dsv;
  }

  const float rt_sx = active_rt_scaled ? active_rt_sx : 1.0f;
  const float rt_sy = active_rt_scaled ? active_rt_sy : 1.0f;
  D3D12_VIEWPORT vp{};
  if (viewport_disabled) {
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(active_rt_phys_w ? active_rt_phys_w : guest_width_);
    vp.Height = static_cast<float>(active_rt_phys_h ? active_rt_phys_h : guest_height_);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
  } else {
    vp.TopLeftX = viewport_.x;
    vp.TopLeftY = viewport_.y;
    vp.Width = viewport_.width > 0.0f ? viewport_.width : static_cast<float>(backend.width());
    vp.Height = viewport_.height > 0.0f ? viewport_.height : static_cast<float>(backend.height());
    if (drawing_to_swapchain && (backend.width() != 1280u || backend.height() != 720u)) {
      const float sx = static_cast<float>(backend.width()) / 1280.0f;
      const float sy = static_cast<float>(backend.height()) / 720.0f;
      vp.TopLeftX *= sx;
      vp.TopLeftY *= sy;
      vp.Width *= sx;
      vp.Height *= sy;
    } else if (active_rt_scaled) {
      vp.TopLeftX *= rt_sx;
      vp.TopLeftY *= rt_sy;
      vp.Width *= rt_sx;
      vp.Height *= rt_sy;
    }
    float min_z = std::clamp(viewport_.min_z, 0.0f, 1.0f);
    float max_z = std::clamp(viewport_.max_z, 0.0f, 1.0f);
    if (min_z > max_z) {
      static bool s_logged_inv_z = false;
      if (!s_logged_inv_z) {
        s_logged_inv_z = true;
        REXLOG_WARN("NativeD3DDevice: inverted viewport Z ({}..{}), swapping for D3D12 RSSetViewports",
                    min_z, max_z);
      }
      std::swap(min_z, max_z);
    }
    vp.MinDepth = min_z;
    vp.MaxDepth = max_z;
  }
  if (!std::isfinite(vp.TopLeftX)) vp.TopLeftX = 0.0f;
  if (!std::isfinite(vp.TopLeftY)) vp.TopLeftY = 0.0f;
  if (!std::isfinite(vp.Width) || vp.Width < 0.0f) vp.Width = 0.0f;
  if (!std::isfinite(vp.Height) || vp.Height < 0.0f) vp.Height = 0.0f;
  vp.TopLeftX = std::clamp(vp.TopLeftX, -16384.0f, 16384.0f);
  vp.TopLeftY = std::clamp(vp.TopLeftY, -16384.0f, 16384.0f);
  vp.Width = std::clamp(vp.Width, 0.0f, 16384.0f);
  vp.Height = std::clamp(vp.Height, 0.0f, 16384.0f);
  const bool half_res_tile1 =
      (active_rt_tile_h > 0u && active_rt_h > active_rt_tile_h && tiling_count_ > 1u &&
       pred_mask_ == 0xCu && tile_rects_[1].top > 0);
  const int32_t half_res_y_off =
      half_res_tile1 ? static_cast<int32_t>(std::lround((tile_rects_[1].top / 2.0) * rt_sy)) : 0;
  if (half_res_y_off > 0) {
    vp.TopLeftY += static_cast<float>(half_res_y_off);
  }
  if (!rt_state_valid_ || std::memcmp(&vp, &last_vp_, sizeof(vp)) != 0) {
    cmd->RSSetViewports(1, &vp);
    last_vp_ = vp;
  }

  D3D12_RECT sc{};
  if (scissor_en && scissor_.right > scissor_.left && scissor_.bottom > scissor_.top) {
    sc = {static_cast<LONG>(std::lround(scissor_.left * rt_sx)),
          static_cast<LONG>(std::lround(scissor_.top * rt_sy)) + half_res_y_off,
          static_cast<LONG>(std::lround(scissor_.right * rt_sx)),
          static_cast<LONG>(std::lround(scissor_.bottom * rt_sy)) + half_res_y_off};
  } else {
    sc = {static_cast<LONG>(vp.TopLeftX), static_cast<LONG>(vp.TopLeftY),
          static_cast<LONG>(vp.TopLeftX + vp.Width), static_cast<LONG>(vp.TopLeftY + vp.Height)};
  }
  // When drawing under single-tile predication (0x3 = Tile 0, 0xC = Tile 1), clip to that tile's
  // screen rect so per-tile deferred shadow/decal passes never bleed or double-draw across tiles.
  // Apply to both full-screen targets and upgraded half-res tiled targets (e.g. 640x242 -> 640x360)
  // so rows 480..483 (240..241 at half-res) never double-blend into a bright horizontal seam.
  const bool is_upgraded_half_res =
      (active_rt_tile_h > 0u && active_rt_h > active_rt_tile_h && active_rt_w == guest_width_ / 2u);
  if (tiling_count_ > 1 && pred_mask_ != 0 &&
      ((active_rt_w >= guest_width_ && active_rt_h >= guest_height_) || is_upgraded_half_res)) {
    const int single_tile = (pred_mask_ == 0x3u) ? 0 : (pred_mask_ == 0xCu ? 1 : -1);
    if (single_tile >= 0 && static_cast<uint32_t>(single_tile) < tiling_count_) {
      D3D12_RECT tr = tile_rects_[single_tile];
      // Xbox 360 Tile 0 includes a 4-pixel EDRAM guard band overlapping Tile 1 (0..484 vs 480..720).
      // Trim Tile 0 at Tile 1's top edge so additive passes (e.g. deferred point/spot lights) don't
      // double-blend rows 480..483 into a bright horizontal seam across the screen.
      if (single_tile == 0 && tile_rects_[1].top > tr.top && tr.bottom > tile_rects_[1].top) {
        tr.bottom = tile_rects_[1].top;
      }
      const double coord_sx = (is_upgraded_half_res ? 0.5 : 1.0) * (active_rt_scaled ? rt_sx : 1.0);
      const double coord_sy = (is_upgraded_half_res ? 0.5 : 1.0) * (active_rt_scaled ? rt_sy : 1.0);
      if (is_upgraded_half_res || active_rt_scaled) {
        tr.left = static_cast<LONG>(std::lround(tr.left * coord_sx));
        tr.top = static_cast<LONG>(std::lround(tr.top * coord_sy));
        tr.right = static_cast<LONG>(std::lround(tr.right * coord_sx));
        tr.bottom = static_cast<LONG>(std::lround(tr.bottom * coord_sy));
      }
      if (tr.right > tr.left && tr.bottom > tr.top) {
        sc.left = std::max(sc.left, tr.left);
        sc.top = std::max(sc.top, tr.top);
        sc.right = std::min(sc.right, tr.right);
        sc.bottom = std::min(sc.bottom, tr.bottom);
      }
    }
  }
  sc.left = std::clamp<LONG>(sc.left, 0, 16384);
  sc.top = std::clamp<LONG>(sc.top, 0, 16384);
  sc.right = std::clamp<LONG>(sc.right, sc.left, 16384);
  sc.bottom = std::clamp<LONG>(sc.bottom, sc.top, 16384);
  if (!rt_state_valid_ || std::memcmp(&sc, &last_sc_, sizeof(sc)) != 0) {
    cmd->RSSetScissorRects(1, &sc);
    last_sc_ = sc;
  }
  rt_state_valid_ = true;
  last_rt_fast_.valid = true;
  last_rt_fast_.frame = stat_swaps_;
  for (uint32_t i = 0; i < 4; ++i) last_rt_fast_.rt_ptrs[i] = rt_surfs[i];
  last_rt_fast_.ds_ptr = ds_surf;
  last_rt_fast_.vp_disabled = viewport_disabled;
  last_rt_fast_.scissor_en = scissor_en;
  last_rt_fast_.pred_mask = pred_mask_;
  last_rt_fast_.tiling_count = tiling_count_;
  last_rt_fast_.tile1_top = tile_rects_[1].top;
  last_rt_fast_.bb_w = bb_w;
  last_rt_fast_.bb_h = bb_h;
  std::memcpy(last_rt_fast_.vp_bytes, &viewport_, 24);
  std::memcpy(last_rt_fast_.sc_bytes, &scissor_, 16);
}

ID3D12PipelineState* NativeD3DDevice::GetOrCreatePso(const CompiledShader& vs,
                                                     const CompiledShader* ps,
                                                     const GuestVertexDecl* decl,
                                                     uint32_t prim_type,
                                                     const DXGI_FORMAT rt_formats[4],
                                                     uint32_t num_rts,
                                                     DXGI_FORMAT ds_format,
                                                     const GuestSurface* ds_surf,
                                                     const uint8_t* dev_ptr,
                                                     uint32_t* out_stencil_ref) {
  // Read hardware RB_DEPTHCONTROL (+10548), RB_STENCILREFMASK (+10496), RB_COLOR_MASK (+10460),
  // and RB_BLENDCONTROL0..3 (+10552, 10584, 10588, 10592) directly so BOTH unhooked d3d9ltcg
  // setters and inlined game register writes are honored 100%.
  const uint8_t* dp = dev_ptr ? dev_ptr : ActiveCDevicePtr();
  auto LoadRaw32 = [](const uint8_t* p, uint32_t off) -> uint32_t {
    uint32_t v = 0;
    std::memcpy(&v, p + off, 4);
    return v;
  };
  uint32_t raw_depth_ctrl = 0u;
  uint32_t raw_stencil_rm = BSwap32(0x00FFFF00u);
  uint32_t raw_color_mask = BSwap32(0x0000FFFFu);
  uint32_t raw_rb_blend[4]{};
  uint32_t raw_sc_mode = 0u;
  uint32_t raw_scale_bits = 0u, raw_offset_bits = 0u, raw_clamp_bits = 0u;
  if (dp) {
    raw_depth_ctrl = LoadRaw32(dp, CDeviceOffset::kRbDepthControl);
    raw_stencil_rm = LoadRaw32(dp, CDeviceOffset::kRbStencilRefMask);
    raw_color_mask = LoadRaw32(dp, CDeviceOffset::kRbColorMask);
    static constexpr uint32_t kRbBlendOff[4] = {
        CDeviceOffset::kRbBlendControl0, CDeviceOffset::kRbBlendControl1,
        CDeviceOffset::kRbBlendControl2, CDeviceOffset::kRbBlendControl3};
    const uint32_t blend_count = std::min<uint32_t>(num_rts, 4u);
    for (uint32_t i = 0; i < blend_count; ++i) {
      raw_rb_blend[i] = LoadRaw32(dp, kRbBlendOff[i]);
    }
    raw_sc_mode = LoadRaw32(dp, CDeviceOffset::kPaSuScModeCntl);
    raw_scale_bits = LoadRaw32(dp, CDeviceOffset::kPaSuPolyOffsetFrontScale);
    raw_offset_bits = LoadRaw32(dp, CDeviceOffset::kPaSuPolyOffsetFrontOffset);
    raw_clamp_bits = LoadRaw32(dp, CDeviceOffset::kPaSuPolyOffsetFrontClamp);
  }
  const uint64_t ps_hash = ps ? ps->hash : 0ull;
  const uint64_t eff_decl_hash = vs.uses_programmable_vfetch ? 0ull : (decl ? decl->hash : 0ull);
  const bool is_depth_only_fast = (num_rts == 0 || (BSwap32(raw_color_mask) & 0xFu) == 0u);
  bool is_shadow_cast = false;
  if (is_depth_only_fast && ds_format != DXGI_FORMAT_UNKNOWN && depth_stencil_) {
    const GuestSurface* ds = ds_surf ? ds_surf : GetOrDiscoverSurface(depth_stencil_, true);
    if (ds) {
      is_shadow_cast = (ds->width == ds->height && ds->width >= 256u) ||
                       (ds->width == 1024u && ds->height == 2048u);
    }
  }
  if (last_pso_fast_.valid && last_pso_fast_.pso &&
      last_pso_fast_.vs_hash == vs.hash && last_pso_fast_.ps_hash == ps_hash &&
      last_pso_fast_.decl_hash == eff_decl_hash && last_pso_fast_.prim_type == prim_type &&
      last_pso_fast_.num_rts == num_rts && last_pso_fast_.ds_fmt == ds_format &&
      last_pso_fast_.is_shadow_cast == is_shadow_cast &&
      last_pso_fast_.raw_depth_ctrl == raw_depth_ctrl &&
      last_pso_fast_.raw_stencil_rm == raw_stencil_rm &&
      last_pso_fast_.raw_color_mask == raw_color_mask &&
      last_pso_fast_.raw_sc_mode == raw_sc_mode &&
      (is_shadow_cast || (last_pso_fast_.raw_scale == raw_scale_bits &&
                          last_pso_fast_.raw_offset == raw_offset_bits &&
                          last_pso_fast_.raw_clamp == raw_clamp_bits)) &&
      last_pso_fast_.rt_fmts[0] == rt_formats[0] && last_pso_fast_.rt_fmts[1] == rt_formats[1] &&
      last_pso_fast_.rt_fmts[2] == rt_formats[2] && last_pso_fast_.rt_fmts[3] == rt_formats[3] &&
      last_pso_fast_.raw_rb_blend[0] == raw_rb_blend[0] &&
      last_pso_fast_.raw_rb_blend[1] == raw_rb_blend[1] &&
      last_pso_fast_.raw_rb_blend[2] == raw_rb_blend[2] &&
      last_pso_fast_.raw_rb_blend[3] == raw_rb_blend[3]) {
    if (out_stencil_ref) *out_stencil_ref = last_pso_fast_.stencil_ref;
    return last_pso_fast_.pso;
  }

  uint32_t depth_ctrl = BSwap32(raw_depth_ctrl);
  uint32_t stencil_rm = BSwap32(raw_stencil_rm);
  uint32_t color_mask = BSwap32(raw_color_mask);
  uint32_t rb_blend[4] = {0x00010001u, 0x00010001u, 0x00010001u, 0x00010001u};
  if (dp) {
    const uint32_t blend_count = std::min<uint32_t>(num_rts, 4u);
    for (uint32_t i = 0; i < blend_count; ++i) {
      uint32_t v = BSwap32(raw_rb_blend[i]);
      rb_blend[i] = v ? v : 0x00010001u;
    }
  }
  if (out_stencil_ref) *out_stencil_ref = stencil_rm & 0xFFu;
  const bool stencil_enable = (ds_format != DXGI_FORMAT_UNKNOWN) && ((depth_ctrl & 1u) != 0);
  const bool z_enable = (ds_format != DXGI_FORMAT_UNKNOWN) && (((depth_ctrl >> 1) & 1u) != 0);
  const bool z_write = ((depth_ctrl >> 2) & 1u) != 0;
  const uint32_t z_func_raw = (depth_ctrl >> 4) & 7u;
  const D3D12_COMPARISON_FUNC z_func =
      static_cast<D3D12_COMPARISON_FUNC>(std::clamp<uint32_t>(z_func_raw + 1u, 1u, 8u));

  const uint32_t sc_mode = BSwap32(raw_sc_mode);
  const uint32_t cull_bits = (prim_type == D3DPT_RECTLIST) ? 0u : (sc_mode & 0x7u);
  int32_t depth_bias = 0;
  float slope_depth_bias = 0.0f;
  float depth_bias_clamp = 0.0f;
  if (is_shadow_cast) {
    // Standard positive depth bias for directional shadow cascades (D32_FLOAT, standard-Z
    // cleared to 1.0, shadowed when pixel_z > map_z) to prevent grazing self-shadowing.
    depth_bias = 64;
    slope_depth_bias = 2.0f;
    depth_bias_clamp = 0.0f;
  } else if (dp) {
    const uint32_t s_u = BSwap32(raw_scale_bits);
    const uint32_t o_u = BSwap32(raw_offset_bits);
    const uint32_t c_u = BSwap32(raw_clamp_bits);
    float raw_scale = 0.0f, raw_offset = 0.0f, raw_clamp = 0.0f;
    std::memcpy(&raw_scale, &s_u, 4);
    std::memcpy(&raw_offset, &o_u, 4);
    std::memcpy(&raw_clamp, &c_u, 4);
    if (std::isfinite(raw_scale) && raw_scale != 0.0f) {
      slope_depth_bias = std::clamp(raw_scale * (1.0f / 16.0f), -64.0f, 64.0f);
    }
    if (std::isfinite(raw_offset) && raw_offset != 0.0f) {
      // D3DRS_DEPTHBIAS in [0, 1] normalized depth units vs hardware ULP units:
      const float scaled =
          (std::fabs(raw_offset) < 1.0f) ? (raw_offset * 8388608.0f) : raw_offset;
      depth_bias = static_cast<int32_t>(std::clamp(std::round(scaled), -100000.0f, 100000.0f));
    }
    if (std::isfinite(raw_clamp) && raw_clamp != 0.0f) {
      depth_bias_clamp = std::clamp(raw_clamp, -1.0f, 1.0f);
    }
    if (depth_bias != 0 || slope_depth_bias != 0.0f) {
      static uint32_t s_poly_log = 0;
      if (s_poly_log < 12) {
        ++s_poly_log;
        REXLOG_INFO("POLY_OFFSET: sc_mode=0x{:08X} raw_scale={:.6f} raw_off={:.8f} -> bias={} slope={:.4f} z_func={}",
                    sc_mode, raw_scale, raw_offset, depth_bias, slope_depth_bias,
                    static_cast<uint32_t>(z_func));
      }
    }
  }

  PsoKey key{};
  key.vs_hash = vs.hash;
  key.ps_hash = ps_hash;
  key.decl_hash = eff_decl_hash;
  key.topo_type = static_cast<uint32_t>(XenosPrimTypeToTopologyType(prim_type)) |
                  ((prim_type == D3DPT_TRIANGLESTRIP) ? 0x100u : 0u);
  key.num_rts = num_rts;
  for (uint32_t i = 0; i < 4; ++i) {
    key.rt_fmts[i] = static_cast<uint32_t>(rt_formats[i]);
    key.rb_blend[i] = rb_blend[i];
  }
  key.ds_fmt = static_cast<uint32_t>(ds_format);
  if (ds_format == DXGI_FORMAT_UNKNOWN) {
    key.depth_ctrl = 0u;
  } else {
    uint32_t dc = depth_ctrl & 0x3u;
    if (z_enable) dc |= (depth_ctrl & 0x000000F4u);
    if (stencil_enable) dc |= (depth_ctrl & 0xFFFFFF80u);  // bit 7 = BACKFACE_ENABLE
    key.depth_ctrl = dc;
  }
  key.stencil_masks = stencil_enable ? (stencil_rm & 0x00FFFF00u) : 0u;
  key.color_mask = color_mask & 0x0000FFFFu;
  key.cull_bits = cull_bits | (is_shadow_cast ? 0x10u : 0u);
  key.depth_bias = depth_bias;
  if (depth_bias != 0 || slope_depth_bias != 0.0f) {
    std::memcpy(&key.slope_bias_bits, &slope_depth_bias, 4);
    std::memcpy(&key.clamp_bias_bits, &depth_bias_clamp, 4);
  } else {
    key.slope_bias_bits = 0u;
    key.clamp_bias_bits = 0u;
  }

  static_assert(sizeof(PsoKey) <= sizeof(HotPsoEntry::key_words),
                "PsoKey exceeds HotPsoEntry::key_words");
  auto RecordLastPsoFast = [&](ID3D12PipelineState* pso) {
    last_pso_fast_.valid = (pso != nullptr);
    last_pso_fast_.vs_hash = vs.hash;
    last_pso_fast_.ps_hash = ps_hash;
    last_pso_fast_.decl_hash = eff_decl_hash;
    last_pso_fast_.prim_type = prim_type;
    last_pso_fast_.num_rts = num_rts;
    for (uint32_t i = 0; i < 4; ++i) {
      last_pso_fast_.rt_fmts[i] = rt_formats[i];
      last_pso_fast_.raw_rb_blend[i] = raw_rb_blend[i];
    }
    last_pso_fast_.ds_fmt = ds_format;
    last_pso_fast_.is_shadow_cast = is_shadow_cast;
    last_pso_fast_.raw_depth_ctrl = raw_depth_ctrl;
    last_pso_fast_.raw_stencil_rm = raw_stencil_rm;
    last_pso_fast_.raw_color_mask = raw_color_mask;
    last_pso_fast_.raw_sc_mode = raw_sc_mode;
    last_pso_fast_.raw_scale = raw_scale_bits;
    last_pso_fast_.raw_offset = raw_offset_bits;
    last_pso_fast_.raw_clamp = raw_clamp_bits;
    last_pso_fast_.stencil_ref = stencil_rm & 0xFFu;
    last_pso_fast_.pso = pso;
  };
  uint64_t mix = key.vs_hash ^ (key.ps_hash * 0x9E3779B97F4A7C15ull) ^ (key.decl_hash >> 4) ^
                 (static_cast<uint64_t>(key.rb_blend[0]) << 1) ^
                 (static_cast<uint64_t>(key.depth_ctrl) << 17) ^
                 (static_cast<uint64_t>(key.cull_bits) << 29) ^
                 (static_cast<uint64_t>(key.color_mask) << 33) ^
                 (static_cast<uint64_t>(key.rt_fmts[0]) << 41) ^
                 (static_cast<uint64_t>(key.ds_fmt) << 49) ^
                 static_cast<uint64_t>(key.topo_type);
  const size_t hot_slot =
      static_cast<size_t>((mix * 11400714819323198485ull) >> 52) & (kHotPsoSlots - 1u);
  auto& hot_entry = hot_pso_cache_[hot_slot];
  if (hot_entry.pso && hot_entry.key_size == sizeof(PsoKey) &&
      std::memcmp(&key, hot_entry.key_words, sizeof(PsoKey)) == 0) {
    RecordLastPsoFast(hot_entry.pso);
    return hot_entry.pso;
  }
  const uint64_t pso_hash = XXH3_64bits(&key, sizeof(key));
  {
    std::lock_guard<std::mutex> lock(pso_cache_mutex_);
    auto it = pso_cache_.find(pso_hash);
    if (it != pso_cache_.end()) {
      std::memcpy(hot_entry.key_words, &key, sizeof(PsoKey));
      hot_entry.key_size = sizeof(PsoKey);
      hot_entry.pso = it->second.Get();
      RecordLastPsoFast(hot_entry.pso);
      return hot_entry.pso;
    }
  }

  std::vector<D3D12_INPUT_ELEMENT_DESC> layout;
  if (!vs.uses_programmable_vfetch && decl) {
    layout.reserve(decl->elements.size());
    for (size_t i = 0; i < decl->elements.size(); ++i) {
      const auto& e = decl->elements[i];
      D3D12_INPUT_ELEMENT_DESC ie{};
      ie.SemanticName = XenosDeclUsageToSemantic(e.usage);
      ie.SemanticIndex = e.usage_index;
      ie.Format = XenosDeclTypeToDXGI(e.type, e.usage);
      ie.InputSlot = e.stream;
      ie.AlignedByteOffset =
          (decl->has_int_elements && e.stream == 0) ? decl->expanded_offsets[i] : e.offset;
      ie.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
      layout.push_back(ie);
    }
  }

  // Use VS DXIL ISG1 inputs cached on CompiledShader so any semantic expected by the VS but
  // omitted from the Xbox 360 D3DVertexDeclaration (e.g. TEXCOORD2) is backed by our zero-filled
  // slot-15 dummy VB, preventing D3D12 CreateInputLayout E_INVALIDARG (0x80070057).
  if (!vs.uses_programmable_vfetch && !vs.isg1_inputs.empty()) {
    for (const auto& inp : vs.isg1_inputs) {
      bool found = false;
      for (const auto& existing : layout) {
        if (existing.SemanticIndex == inp.sem_idx &&
            _stricmp(existing.SemanticName, inp.name.c_str()) == 0) {
          found = true;
          break;
        }
      }
      if (!found) {
        D3D12_INPUT_ELEMENT_DESC ie{};
        ie.SemanticName = inp.name.c_str();
        ie.SemanticIndex = inp.sem_idx;
        ie.Format = (inp.comp_type == 1u) ? DXGI_FORMAT_R32G32B32A32_UINT
                    : (inp.comp_type == 2u) ? DXGI_FORMAT_R32G32B32A32_SINT
                                            : DXGI_FORMAT_R32G32B32A32_FLOAT;
        ie.InputSlot = 15;
        ie.AlignedByteOffset = 0;
        ie.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
        ie.InstanceDataStepRate = 0;
        layout.push_back(ie);
      }
    }
  }

  auto& backend = D3D12Backend::Instance();
  D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
  desc.pRootSignature = backend.xenos_root_signature();
  desc.VS = {vs.dxil.data(), vs.dxil.size()};
  if (ps && !ps->dxil.empty()) {
    desc.PS = {ps->dxil.data(), ps->dxil.size()};
  }
  desc.InputLayout = {layout.data(), static_cast<UINT>(layout.size())};
  desc.SampleMask = UINT_MAX;
  desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  desc.RasterizerState.FrontCounterClockwise = ((cull_bits & 0x4u) == 0) ? TRUE : FALSE;
  if ((cull_bits & 0x3u) == 0) {
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  } else if ((cull_bits & 0x1u) != 0) {
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
  } else {
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
  }
  desc.RasterizerState.DepthClipEnable = is_shadow_cast ? FALSE : TRUE;
  desc.RasterizerState.DepthBias = depth_bias;
  desc.RasterizerState.SlopeScaledDepthBias = slope_depth_bias;
  desc.RasterizerState.DepthBiasClamp = depth_bias_clamp;
  desc.DepthStencilState.DepthEnable = z_enable ? TRUE : FALSE;
  desc.DepthStencilState.DepthWriteMask =
      z_write ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
  desc.DepthStencilState.DepthFunc = z_func;
  desc.DepthStencilState.StencilEnable = stencil_enable ? TRUE : FALSE;
  if (stencil_enable) {
    desc.DepthStencilState.StencilReadMask = static_cast<UINT8>((stencil_rm >> 8) & 0xFFu);
    desc.DepthStencilState.StencilWriteMask = static_cast<UINT8>((stencil_rm >> 16) & 0xFFu);
    auto MapCmp = [](uint32_t v) {
      return static_cast<D3D12_COMPARISON_FUNC>(std::clamp<uint32_t>((v & 7u) + 1u, 1u, 8u));
    };
    auto MapOp = [](uint32_t v) {
      return static_cast<D3D12_STENCIL_OP>(std::clamp<uint32_t>((v & 7u) + 1u, 1u, 8u));
    };
    desc.DepthStencilState.FrontFace.StencilFunc = MapCmp(depth_ctrl >> 8);
    desc.DepthStencilState.FrontFace.StencilFailOp = MapOp(depth_ctrl >> 11);
    desc.DepthStencilState.FrontFace.StencilPassOp = MapOp(depth_ctrl >> 14);
    desc.DepthStencilState.FrontFace.StencilDepthFailOp = MapOp(depth_ctrl >> 17);
    if ((depth_ctrl >> 7) & 1u) {
      desc.DepthStencilState.BackFace.StencilFunc = MapCmp(depth_ctrl >> 20);
      desc.DepthStencilState.BackFace.StencilFailOp = MapOp(depth_ctrl >> 23);
      desc.DepthStencilState.BackFace.StencilPassOp = MapOp(depth_ctrl >> 26);
      desc.DepthStencilState.BackFace.StencilDepthFailOp = MapOp(depth_ctrl >> 29);
    } else {
      desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
    }
  }
  const uint32_t rt_count = std::min<uint32_t>(num_rts, 4u);
  desc.BlendState.IndependentBlendEnable = (rt_count > 1) ? TRUE : FALSE;
  for (uint32_t i = 0; i < rt_count; ++i) {
    const uint32_t rb = rb_blend[i];
    const bool rt_blend_en = (rb != 0x00010001u);
    const uint32_t c_src = rb & 0x1Fu;
    const uint32_t c_op = (rb >> 5) & 0x7u;
    const uint32_t c_dst = (rb >> 8) & 0x1Fu;
    const uint32_t a_src = (rb >> 16) & 0x1Fu;
    const uint32_t a_op = (rb >> 21) & 0x7u;
    const uint32_t a_dst = (rb >> 24) & 0x1Fu;
    desc.BlendState.RenderTarget[i].BlendEnable = rt_blend_en ? TRUE : FALSE;
    desc.BlendState.RenderTarget[i].SrcBlend = XenosBlendToD3D12(c_src);
    desc.BlendState.RenderTarget[i].DestBlend = XenosBlendToD3D12(c_dst);
    desc.BlendState.RenderTarget[i].BlendOp = XenosBlendOpToD3D12(c_op);
    desc.BlendState.RenderTarget[i].SrcBlendAlpha = XenosBlendToD3D12Alpha(a_src);
    desc.BlendState.RenderTarget[i].DestBlendAlpha = XenosBlendToD3D12Alpha(a_dst);
    desc.BlendState.RenderTarget[i].BlendOpAlpha = XenosBlendOpToD3D12(a_op);
    desc.BlendState.RenderTarget[i].RenderTargetWriteMask =
        static_cast<UINT8>((color_mask >> (i * 4u)) & 0xFu);
    desc.RTVFormats[i] = rt_formats[i];
  }
  desc.NumRenderTargets = num_rts;
  desc.DSVFormat = ds_format;
  desc.SampleDesc.Count = 1;
  desc.PrimitiveTopologyType = XenosPrimTypeToTopologyType(prim_type);
  if (prim_type == D3DPT_TRIANGLESTRIP) {
    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF;
  }

  EnsurePsoLibraryInitialized();

  ComPtr<ID3D12PipelineState> pso;
  wchar_t pso_name[24]{};
  swprintf(pso_name, 24, L"P%016llX", static_cast<unsigned long long>(pso_hash));

  HRESULT hr = E_FAIL;
  bool loaded_from_lib = false;
  const bool perf_log = PerfLogEnabled();
  const auto diag_pso_t0 = perf_log ? std::chrono::steady_clock::now()
                                    : std::chrono::steady_clock::time_point{};
  if (pso_library_) {
    std::lock_guard<std::mutex> lock(pso_lib_mutex_);
    hr = pso_library_->LoadGraphicsPipeline(pso_name, &desc, IID_PPV_ARGS(&pso));
    if (SUCCEEDED(hr) && pso) {
      loaded_from_lib = true;
      stat_pso_lib_hits_.fetch_add(1, std::memory_order_relaxed);
    }
  }
  if (!loaded_from_lib) {
    hr = backend.device()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
    if (SUCCEEDED(hr) && pso) {
      stat_pso_lib_misses_.fetch_add(1, std::memory_order_relaxed);
      if (pso_library_) {
        std::lock_guard<std::mutex> lock(pso_lib_mutex_);
        HRESULT shr = pso_library_->StorePipeline(pso_name, pso.Get());
        if (SUCCEEDED(shr)) {
          pso_library_dirty_.store(true, std::memory_order_release);
          pso_library_dirty_swap_.store(stat_swaps_, std::memory_order_relaxed);
        }
      }
    }
  }
  if (perf_log) {
    const uint64_t pso_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - diag_pso_t0)
            .count());
    g_stutter.frame_pso_us += pso_us;
    g_stutter.win_pso_ms += static_cast<double>(pso_us) / 1000.0;
    ++g_stutter.frame_pso_new;
    ++g_stutter.win_pso_new;
    if (pso_us >= 8000ull && g_stutter.frame_log_budget > 0) {
      --g_stutter.frame_log_budget;
      REXLOG_INFO("STUTTER pso: VS={:016X} PS={:016X} lib_hit={} took={:.1f}ms", vs.hash,
                  ps ? ps->hash : 0ull, loaded_from_lib ? 1 : 0,
                  static_cast<double>(pso_us) / 1000.0);
    }
  }
  if (FAILED(hr)) {
    HRESULT reason = (hr == DXGI_ERROR_DEVICE_REMOVED) ? backend.device()->GetDeviceRemovedReason() : S_OK;
    REXLOG_WARN(
        "NativeD3DDevice: CreateGraphicsPipelineState failed (0x{:08X}, reason=0x{:08X}) for "
        "VS={:016X}(isp={}) PS={:016X}(isp={}) prim={} rts={} rt0={} ds={} elems={}",
        static_cast<uint32_t>(hr), static_cast<uint32_t>(reason), vs.hash, vs.is_pixel ? 1 : 0,
        ps ? ps->hash : 0ull, (ps && ps->is_pixel) ? 1 : 0, prim_type, num_rts,
        static_cast<uint32_t>(rt_formats[0]), static_cast<uint32_t>(ds_format), layout.size());
    for (size_t i = 0; i < layout.size(); ++i) {
      const uint32_t raw_t = (decl && i < decl->elements.size()) ? decl->elements[i].type : 0u;
      REXLOG_WARN("  PSO elem[{}]: sem={}{} fmt={} slot={} off={} raw_type=0x{:08X}", i,
                  layout[i].SemanticName, layout[i].SemanticIndex,
                  static_cast<uint32_t>(layout[i].Format), layout[i].InputSlot,
                  layout[i].AlignedByteOffset, raw_t);
    }
    if (!vs.main_sig.empty()) REXLOG_WARN("  PSO VS sig: {}", vs.main_sig);
    if (ps && !ps->main_sig.empty()) REXLOG_WARN("  PSO PS sig: {}", ps->main_sig);
    std::lock_guard<std::mutex> lock(pso_cache_mutex_);
    pso_cache_[pso_hash] = nullptr;
    return nullptr;
  }
  {
    std::lock_guard<std::mutex> lock(pso_cache_mutex_);
    pso_cache_[pso_hash] = pso;
  }
  {
    std::lock_guard<std::mutex> mlock(pso_manifest_mutex_);
    if (pso_manifest_seen_.insert(pso_hash).second) {
      PsoManifestEntry me{};
      me.pso_hash = pso_hash;
      me.key = key;
      me.layout.reserve(layout.size());
      for (const auto& ie : layout) {
        ManifestInputElem mie{};
        if (ie.SemanticName) {
          const size_t slen = std::min(std::strlen(ie.SemanticName), sizeof(mie.semantic_name) - 1u);
          std::memcpy(mie.semantic_name, ie.SemanticName, slen);
          mie.semantic_name[slen] = '\0';
        }
        mie.semantic_index = ie.SemanticIndex;
        mie.dxgi_format = static_cast<uint32_t>(ie.Format);
        mie.input_slot = ie.InputSlot;
        mie.aligned_byte_offset = ie.AlignedByteOffset;
        mie.input_slot_class = static_cast<uint32_t>(ie.InputSlotClass);
        mie.instance_data_step_rate = ie.InstanceDataStepRate;
        me.layout.push_back(mie);
      }
      pso_manifest_entries_.push_back(std::move(me));
    }
  }
  std::memcpy(hot_entry.key_words, &key, sizeof(PsoKey));
  hot_entry.key_size = sizeof(PsoKey);
  hot_entry.pso = pso.Get();
  return pso.Get();
}

void NativeD3DDevice::StopBackgroundThreads() {
  pso_prewarm_stop_.store(true, std::memory_order_release);
  if (pso_prewarm_thread_.joinable()) {
    pso_prewarm_thread_.join();
  }
}

void NativeD3DDevice::Shutdown() {
  const auto t0 = std::chrono::steady_clock::now();
  StopBackgroundThreads();
  auto& backend = D3D12Backend::Instance();
  backend.DrainRenderThread();
  backend.WaitForGpuIdle();
  backend.SetDevPacketHandler({});

  const auto pso_t0 = std::chrono::steady_clock::now();
  {
    std::lock_guard<std::mutex> lk(mutex_);
    FlushPsoLibrary(/*sync=*/true);
  }
  {
    std::lock_guard<std::mutex> tlk(pso_save_thread_mutex_);
    if (pso_save_thread_.joinable()) {
      pso_save_thread_.join();
    }
  }
  const auto pso_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - pso_t0)
                          .count();

  const auto aa_t0 = std::chrono::steady_clock::now();
  crackdown2::custom_agent::CustomAgentRenderer::Instance().Shutdown();
  ao_pass_.Shutdown();
  aa_pass_.Shutdown();
  const auto aa_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - aa_t0)
                         .count();

  {
    std::lock_guard<std::mutex> lk(mutex_);
    {
      std::lock_guard<std::mutex> clock(pso_cache_mutex_);
      pso_cache_.clear();
      for (auto& e : hot_pso_cache_) e = {};
      last_pso_fast_ = {};
    }
    {
      std::lock_guard<std::mutex> llock(pso_lib_mutex_);
      pso_library_.Reset();
      pso_library_blob_.clear();
    }
    blit_psos_.clear();
    blit_root_sig_.Reset();
    blit_ready_ = false;
    blit_gamma_psos_.clear();
    blit_gamma_root_sig_.Reset();
    blit_gamma_ready_ = false;
    gamma_lut_res_.Reset();
    gamma_lut_srv_ = {};
    gamma_lut_state_ = D3D12_RESOURCE_STATE_COMMON;
    gamma_uploaded_gen_ = 0;
    dummy_zero_vb_.Reset();
    dummy_zero_vb_addr_ = 0;
    static_quad_ib_res_.Reset();
    static_quad_ib_addr_ = 0;
    static_quad_ib_bytes_ = 0;
    static_quad_ib_cap_quads_ = 0;
    static_fan_ib_res_.Reset();
    static_fan_ib_addr_ = 0;
    static_fan_ib_bytes_ = 0;
    static_fan_ib_cap_verts_ = 0;
    defaults_created_ = false;
    surfaces_.clear();
    textures_.clear();
    hot_tex_cache_.fill({});
    resolved_by_data_addr_.clear();
    static_buffer_arenas_.clear();
    tex_heaps_.clear();
    static_ib_cache_.chunks.clear();
    static_ib_cache_.table.clear();
    static_ib_cache_.count = 0;
    hot_ib_cache_.fill({});
    static_vb_cache_.chunks.clear();
    static_vb_cache_.table.clear();
    static_vb_cache_.count = 0;
    hot_vb_cache_.fill({});
    last_pool_vb_.fill({});
    vfetch_slice_cache_.pool.clear();
    vfetch_slice_cache_.free_list.clear();
    vfetch_slice_cache_.table.clear();
    vfetch_slice_cache_.count = 0;
    hot_vf_slice_cache_.fill({});
    retired_vfetch_slices_.clear();
    free_vfetch_slices_.clear();
  }
  const auto total_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
  REXLOG_INFO("NativeD3DDevice: shutdown complete (pso_flush={}ms aa_ao_agent={}ms total={}ms)",
              pso_ms, aa_ms, total_ms);
}

void NativeD3DDevice::StartPsoPrewarmThread() {
  if (pso_prewarm_thread_.joinable()) return;
  const auto cache_dir = ShaderCache::Instance().cache_dir();
  if (cache_dir.empty()) return;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.device() || !backend.xenos_root_signature()) return;

  pso_prewarm_stop_.store(false, std::memory_order_release);
  pso_prewarm_thread_ = std::thread([this, cache_dir]() {
#ifdef _WIN32
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
    const auto t0 = std::chrono::steady_clock::now();
    const auto manifest_path = cache_dir / "pso_manifest.bin";
    std::ifstream in(manifest_path, std::ios::binary);
    if (!in.is_open()) return;
    uint32_t hdr[4]{};
    if (!in.read(reinterpret_cast<char*>(hdr), sizeof(hdr))) return;
    if (hdr[0] != 0x314D5350u || hdr[1] != 1u || hdr[2] != sizeof(PsoKey) || hdr[3] > 65536u) {
      return;
    }
    const uint32_t count = hdr[3];
    std::vector<PsoManifestEntry> entries;
    entries.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
      PsoManifestEntry me{};
      uint32_t layout_count = 0;
      if (!in.read(reinterpret_cast<char*>(&me.pso_hash), sizeof(me.pso_hash)) ||
          !in.read(reinterpret_cast<char*>(&me.key), sizeof(me.key)) ||
          !in.read(reinterpret_cast<char*>(&layout_count), sizeof(layout_count)) ||
          layout_count > 64u) {
        break;
      }
      me.layout.resize(layout_count);
      if (layout_count > 0 &&
          !in.read(reinterpret_cast<char*>(me.layout.data()),
                   static_cast<std::streamsize>(layout_count * sizeof(ManifestInputElem)))) {
        break;
      }
      entries.push_back(std::move(me));
    }
    if (entries.empty() || pso_prewarm_stop_.load(std::memory_order_relaxed)) return;

    {
      std::lock_guard<std::mutex> mlock(pso_manifest_mutex_);
      for (const auto& me : entries) {
        if (pso_manifest_seen_.insert(me.pso_hash).second) {
          pso_manifest_entries_.push_back(me);
        }
      }
    }

    auto& be = D3D12Backend::Instance();
    ID3D12Device* dev = be.device();
    ID3D12RootSignature* root_sig = be.xenos_root_signature();
    if (!dev || !root_sig) return;

    std::vector<uint8_t> vs_dxil;
    std::vector<uint8_t> ps_dxil;
    std::vector<D3D12_INPUT_ELEMENT_DESC> layout_descs;
    uint32_t warmed_hits = 0;
    uint32_t warmed_created = 0;
    for (const auto& me : entries) {
      if (pso_prewarm_stop_.load(std::memory_order_relaxed)) break;
      {
        std::lock_guard<std::mutex> lock(pso_cache_mutex_);
        if (pso_cache_.find(me.pso_hash) != pso_cache_.end()) continue;
      }
      if (!ShaderCache::Instance().LoadCachedDxilByHash(me.key.vs_hash, false, vs_dxil)) continue;
      if (me.key.ps_hash != 0ull) {
        if (!ShaderCache::Instance().LoadCachedDxilByHash(me.key.ps_hash, true, ps_dxil)) continue;
      } else {
        ps_dxil.clear();
      }
      if (pso_prewarm_stop_.load(std::memory_order_relaxed)) break;

      layout_descs.clear();
      layout_descs.reserve(me.layout.size());
      for (const auto& mie : me.layout) {
        D3D12_INPUT_ELEMENT_DESC ie{};
        ie.SemanticName = mie.semantic_name;
        ie.SemanticIndex = mie.semantic_index;
        ie.Format = static_cast<DXGI_FORMAT>(mie.dxgi_format);
        ie.InputSlot = mie.input_slot;
        ie.AlignedByteOffset = mie.aligned_byte_offset;
        ie.InputSlotClass = static_cast<D3D12_INPUT_CLASSIFICATION>(mie.input_slot_class);
        ie.InstanceDataStepRate = mie.instance_data_step_rate;
        layout_descs.push_back(ie);
      }

      const PsoKey& k = me.key;
      D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
      desc.pRootSignature = root_sig;
      desc.VS = {vs_dxil.data(), vs_dxil.size()};
      if (!ps_dxil.empty()) desc.PS = {ps_dxil.data(), ps_dxil.size()};
      desc.InputLayout = {layout_descs.data(), static_cast<UINT>(layout_descs.size())};
      desc.SampleMask = UINT_MAX;
      desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
      desc.RasterizerState.FrontCounterClockwise = ((k.cull_bits & 0x4u) == 0u) ? TRUE : FALSE;
      if ((k.cull_bits & 0x3u) == 0u) {
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
      } else if ((k.cull_bits & 0x1u) != 0u) {
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
      } else {
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
      }
      desc.RasterizerState.DepthClipEnable = (k.cull_bits & 0x10u) ? FALSE : TRUE;
      desc.RasterizerState.DepthBias = k.depth_bias;
      std::memcpy(&desc.RasterizerState.SlopeScaledDepthBias, &k.slope_bias_bits, 4);
      std::memcpy(&desc.RasterizerState.DepthBiasClamp, &k.clamp_bias_bits, 4);
      const DXGI_FORMAT ds_fmt = static_cast<DXGI_FORMAT>(k.ds_fmt);
      const bool stencil_en = (ds_fmt != DXGI_FORMAT_UNKNOWN) && ((k.depth_ctrl & 1u) != 0u);
      const bool z_en = (ds_fmt != DXGI_FORMAT_UNKNOWN) && (((k.depth_ctrl >> 1) & 1u) != 0u);
      const bool z_wr = ((k.depth_ctrl >> 2) & 1u) != 0u;
      desc.DepthStencilState.DepthEnable = z_en ? TRUE : FALSE;
      desc.DepthStencilState.DepthWriteMask =
          z_wr ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
      desc.DepthStencilState.DepthFunc =
          static_cast<D3D12_COMPARISON_FUNC>(std::clamp<uint32_t>(((k.depth_ctrl >> 4) & 7u) + 1u, 1u, 8u));
      desc.DepthStencilState.StencilEnable = stencil_en ? TRUE : FALSE;
      if (stencil_en) {
        desc.DepthStencilState.StencilReadMask = static_cast<UINT8>((k.stencil_masks >> 8) & 0xFFu);
        desc.DepthStencilState.StencilWriteMask = static_cast<UINT8>((k.stencil_masks >> 16) & 0xFFu);
        auto MapCmp = [](uint32_t v) {
          return static_cast<D3D12_COMPARISON_FUNC>(std::clamp<uint32_t>((v & 7u) + 1u, 1u, 8u));
        };
        auto MapOp = [](uint32_t v) {
          return static_cast<D3D12_STENCIL_OP>(std::clamp<uint32_t>((v & 7u) + 1u, 1u, 8u));
        };
        desc.DepthStencilState.FrontFace.StencilFunc = MapCmp(k.depth_ctrl >> 8);
        desc.DepthStencilState.FrontFace.StencilFailOp = MapOp(k.depth_ctrl >> 11);
        desc.DepthStencilState.FrontFace.StencilPassOp = MapOp(k.depth_ctrl >> 14);
        desc.DepthStencilState.FrontFace.StencilDepthFailOp = MapOp(k.depth_ctrl >> 17);
        if ((k.depth_ctrl >> 7) & 1u) {
          desc.DepthStencilState.BackFace.StencilFunc = MapCmp(k.depth_ctrl >> 20);
          desc.DepthStencilState.BackFace.StencilFailOp = MapOp(k.depth_ctrl >> 23);
          desc.DepthStencilState.BackFace.StencilPassOp = MapOp(k.depth_ctrl >> 26);
          desc.DepthStencilState.BackFace.StencilDepthFailOp = MapOp(k.depth_ctrl >> 29);
        } else {
          desc.DepthStencilState.BackFace = desc.DepthStencilState.FrontFace;
        }
      }
      const uint32_t rt_count = std::min<uint32_t>(k.num_rts, 4u);
      desc.BlendState.IndependentBlendEnable = (rt_count > 1u) ? TRUE : FALSE;
      for (uint32_t ri = 0; ri < rt_count; ++ri) {
        const uint32_t rb = k.rb_blend[ri];
        const bool rt_blend_en = (rb != 0x00010001u);
        desc.BlendState.RenderTarget[ri].BlendEnable = rt_blend_en ? TRUE : FALSE;
        desc.BlendState.RenderTarget[ri].SrcBlend = XenosBlendToD3D12(rb & 0x1Fu);
        desc.BlendState.RenderTarget[ri].DestBlend = XenosBlendToD3D12((rb >> 8) & 0x1Fu);
        desc.BlendState.RenderTarget[ri].BlendOp = XenosBlendOpToD3D12((rb >> 5) & 0x7u);
        desc.BlendState.RenderTarget[ri].SrcBlendAlpha = XenosBlendToD3D12Alpha((rb >> 16) & 0x1Fu);
        desc.BlendState.RenderTarget[ri].DestBlendAlpha = XenosBlendToD3D12Alpha((rb >> 24) & 0x1Fu);
        desc.BlendState.RenderTarget[ri].BlendOpAlpha = XenosBlendOpToD3D12((rb >> 21) & 0x7u);
        desc.BlendState.RenderTarget[ri].RenderTargetWriteMask =
            static_cast<UINT8>((k.color_mask >> (ri * 4u)) & 0xFu);
        desc.RTVFormats[ri] = static_cast<DXGI_FORMAT>(k.rt_fmts[ri]);
      }
      desc.NumRenderTargets = k.num_rts;
      desc.DSVFormat = ds_fmt;
      desc.SampleDesc.Count = 1;
      desc.PrimitiveTopologyType = static_cast<D3D12_PRIMITIVE_TOPOLOGY_TYPE>(k.topo_type & 0xFFu);
      if (k.topo_type & 0x100u) {
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF;
      }

      wchar_t pso_name[24]{};
      swprintf(pso_name, 24, L"P%016llX", static_cast<unsigned long long>(me.pso_hash));
      ComPtr<ID3D12PipelineState> pso;
      bool hit = false;
      if (pso_library_) {
        std::lock_guard<std::mutex> llock(pso_lib_mutex_);
        if (SUCCEEDED(pso_library_->LoadGraphicsPipeline(pso_name, &desc, IID_PPV_ARGS(&pso))) && pso) {
          hit = true;
          ++warmed_hits;
          stat_pso_lib_hits_.fetch_add(1, std::memory_order_relaxed);
        }
      }
      if (!hit && !pso_prewarm_stop_.load(std::memory_order_relaxed)) {
        if (SUCCEEDED(dev->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso))) && pso) {
          ++warmed_created;
          stat_pso_lib_misses_.fetch_add(1, std::memory_order_relaxed);
          if (pso_library_) {
            std::lock_guard<std::mutex> llock(pso_lib_mutex_);
            if (SUCCEEDED(pso_library_->StorePipeline(pso_name, pso.Get()))) {
              pso_library_dirty_.store(true, std::memory_order_release);
              pso_library_dirty_swap_.store(stat_swaps_, std::memory_order_relaxed);
            }
          }
        }
      }
      if (pso) {
        std::lock_guard<std::mutex> lock(pso_cache_mutex_);
        pso_cache_.try_emplace(me.pso_hash, std::move(pso));
      }
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    REXLOG_INFO("NativeD3DDevice: PSO prewarm done ({}/{} entries: {} lib hits, {} compiled, {} ms)",
                warmed_hits + warmed_created, entries.size(), warmed_hits, warmed_created, ms);
  });
}

void NativeD3DDevice::EnsurePsoLibraryInitialized() {
  if (pso_library_init_tried_) return;
  pso_library_init_tried_ = true;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.device()) return;
  backend.SetPreShutdownCallback([this]() { StopBackgroundThreads(); });
  ComPtr<ID3D12Device1> dev1;
  if (FAILED(backend.device()->QueryInterface(IID_PPV_ARGS(&dev1))) || !dev1) return;

  const auto& cache_dir = ShaderCache::Instance().cache_dir();
  if (cache_dir.empty()) return;
  const auto lib_path = cache_dir / "pso_library.bin";

  std::error_code ec;
  bool loaded = false;
  if (std::filesystem::is_regular_file(lib_path, ec)) {
    std::ifstream in(lib_path, std::ios::binary | std::ios::ate);
    if (in) {
      const auto sz = in.tellg();
      if (sz > 0 && sz < 512 * 1024 * 1024) {
        pso_library_blob_.resize(static_cast<size_t>(sz));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(pso_library_blob_.data()), sz);
        if (in) {
          HRESULT hr = dev1->CreatePipelineLibrary(
              pso_library_blob_.data(), pso_library_blob_.size(), IID_PPV_ARGS(&pso_library_));
          if (SUCCEEDED(hr) && pso_library_) {
            REXLOG_INFO("NativeD3DDevice: loaded D3D12 PSO cache ({} KB) from {}",
                        pso_library_blob_.size() / 1024, lib_path.string());
            loaded = true;
          } else {
            REXLOG_INFO("NativeD3DDevice: discarding stale D3D12 PSO cache (hr=0x{:08X})",
                        static_cast<uint32_t>(hr));
          }
        }
        if (!loaded) pso_library_blob_.clear();
      }
    }
  }

  if (!loaded) {
    HRESULT hr = dev1->CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&pso_library_));
    if (SUCCEEDED(hr) && pso_library_) {
      REXLOG_INFO("NativeD3DDevice: initialized empty D3D12 PSO cache at {}", lib_path.string());
    }
  }
  StartPsoPrewarmThread();
}

void NativeD3DDevice::FlushPsoLibrary(bool sync) {
  if (!pso_library_ || !pso_library_dirty_.load(std::memory_order_acquire)) return;
  const auto& cache_dir = ShaderCache::Instance().cache_dir();
  if (cache_dir.empty()) return;
  const bool perf_log = PerfLogEnabled();
  const auto diag_ser_t0 = perf_log ? std::chrono::steady_clock::now()
                                    : std::chrono::steady_clock::time_point{};
  std::vector<uint8_t> out_blob;
  {
    std::lock_guard<std::mutex> llock(pso_lib_mutex_);
    const SIZE_T sz = pso_library_->GetSerializedSize();
    if (sz == 0 || sz > 512 * 1024 * 1024) return;
    out_blob.resize(sz);
    if (FAILED(pso_library_->Serialize(out_blob.data(), out_blob.size()))) return;
  }
  if (perf_log) {
    const uint64_t ser_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - diag_ser_t0)
            .count());
    g_stutter.frame_ser_us += ser_us;
    g_stutter.win_ser_ms += static_cast<double>(ser_us) / 1000.0;
    if (ser_us >= 4000ull) {
      REXLOG_INFO("STUTTER pso_serialize: {}KB took={:.1f}ms (on render thread)",
                  out_blob.size() / 1024, static_cast<double>(ser_us) / 1000.0);
    }
  }

  std::vector<PsoManifestEntry> manifest_snapshot;
  {
    std::lock_guard<std::mutex> mlock(pso_manifest_mutex_);
    manifest_snapshot = pso_manifest_entries_;
  }
  pso_library_dirty_.store(false, std::memory_order_release);
  const uint64_t hits = stat_pso_lib_hits_.load(std::memory_order_relaxed);
  const uint64_t misses = stat_pso_lib_misses_.load(std::memory_order_relaxed);
  uint64_t my_gen = 0;
  {
    std::lock_guard<std::mutex> iolock(pso_io_mutex_);
    my_gen = ++pso_save_gen_;
  }
  // Write pso_library.bin + pso_manifest.bin under pso_io_mutex_ via a tracked thread
  // (or synchronously on shutdown) so saves never collide on *.tmp or outlive `this`.
  auto write_fn = [this, blob = std::move(out_blob), manifest = std::move(manifest_snapshot),
                   dir = cache_dir, hits, misses, my_gen]() {
    std::lock_guard<std::mutex> iolock(pso_io_mutex_);
    if (my_gen < pso_save_gen_) return;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto lib_path = dir / "pso_library.bin";
    const auto tmp_path = dir / "pso_library.bin.tmp";
    {
      std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
      if (!out) return;
      out.write(reinterpret_cast<const char*>(blob.data()),
                static_cast<std::streamsize>(blob.size()));
      if (!out) return;
    }
    std::filesystem::rename(tmp_path, lib_path, ec);
    if (ec) {
      std::filesystem::remove(lib_path, ec);
      ec.clear();
      std::filesystem::rename(tmp_path, lib_path, ec);
    }
    if (!ec) {
      REXLOG_INFO("NativeD3DDevice: saved D3D12 PSO cache ({} KB, hits={} misses={})",
                  blob.size() / 1024, hits, misses);
    }
    if (!manifest.empty()) {
      const auto man_path = dir / "pso_manifest.bin";
      const auto man_tmp = dir / "pso_manifest.bin.tmp";
      bool man_ok = false;
      {
        std::ofstream mout(man_tmp, std::ios::binary | std::ios::trunc);
        if (mout) {
          const uint32_t hdr[4] = {0x314D5350u, 1u, static_cast<uint32_t>(sizeof(PsoKey)),
                                   static_cast<uint32_t>(manifest.size())};
          mout.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));
          for (const auto& me : manifest) {
            const uint32_t lc = static_cast<uint32_t>(me.layout.size());
            mout.write(reinterpret_cast<const char*>(&me.pso_hash), sizeof(me.pso_hash));
            mout.write(reinterpret_cast<const char*>(&me.key), sizeof(me.key));
            mout.write(reinterpret_cast<const char*>(&lc), sizeof(lc));
            if (lc > 0) {
              mout.write(reinterpret_cast<const char*>(me.layout.data()),
                         static_cast<std::streamsize>(lc * sizeof(ManifestInputElem)));
            }
          }
          man_ok = static_cast<bool>(mout);
        }
      }
      if (man_ok) {
        std::error_code mec;
        std::filesystem::rename(man_tmp, man_path, mec);
        if (mec) {
          std::filesystem::remove(man_path, mec);
          mec.clear();
          std::filesystem::rename(man_tmp, man_path, mec);
        }
      }
    }
  };
  if (sync) {
    write_fn();
    return;
  }
  std::lock_guard<std::mutex> tlk(pso_save_thread_mutex_);
  if (pso_save_thread_.joinable()) {
    pso_save_thread_.join();
  }
  pso_save_thread_ = std::thread(std::move(write_fn));
}

GuestTexture* NativeD3DDevice::ResolveTextureAlias(GuestTexture* tex) {
  if (!tex || !tex->data_addr || resolved_by_data_addr_.empty()) return tex;
  if (tex->data_addr < resolved_data_addr_min_ || tex->data_addr > resolved_data_addr_max_) {
    return tex;
  }
  auto rit = resolved_by_data_addr_.find(tex->data_addr);
  if (rit == resolved_by_data_addr_.end()) return tex;
  auto tit = textures_.find(rit->second);
  if (tit == textures_.end() || !tit->second.gpu_owned || !tit->second.resource) return tex;
  GuestTexture& top = tit->second;
  if (top.width == tex->width && top.height == tex->height &&
      top.dxgi_format == tex->dxgi_format) {
    if (!tex->gpu_owned || top.resolve_gen > tex->resolve_gen) {
      return &top;
    }
    return tex;
  }
  if (tex->gpu_owned && tex->resource && tex->stitched_gen == 0) return tex;
  // Vertical 2x atlas alias over two contiguous resolved textures in Xbox 360 unified memory
  // (e.g. 1024x2048 near shadow atlas aliasing Cascade 0 at data_addr + Cascade 1 at +4 MB).
  if (top.width == tex->width && top.height * 2u == tex->height) {
    const uint32_t slice_bytes = top.width * top.height * 4u;
    auto brit = resolved_by_data_addr_.find(tex->data_addr + slice_bytes);
    if (brit != resolved_by_data_addr_.end()) {
      auto bit = textures_.find(brit->second);
      if (bit != textures_.end() && bit->second.gpu_owned && bit->second.resource &&
          bit->second.width == top.width && bit->second.height == top.height) {
        GuestTexture& bot = bit->second;
        auto& backend = D3D12Backend::Instance();
        const uint32_t tw = top.res_w, th = top.res_h;
        const DXGI_FORMAT tfmt = top.res_format;
        if (bot.res_w != tw || bot.res_h != th || bot.res_format != tfmt) {
          return tex;
        }
        if (tex->resource) {
          if (tex->res_w != tw || tex->res_h != th * 2u || tex->res_format != tfmt) {
            backend.TrackFrameResource(std::move(tex->resource));
            tex->state = D3D12_RESOURCE_STATE_COMMON;
            tex->res_w = 0;
            tex->res_h = 0;
            tex->res_format = DXGI_FORMAT_UNKNOWN;
            tex->res_flags = D3D12_RESOURCE_FLAG_NONE;
            tex->stitched_gen = 0;
          }
        }
        if (!tex->resource) {
          D3D12_HEAP_PROPERTIES hp{};
          hp.Type = D3D12_HEAP_TYPE_DEFAULT;
          D3D12_RESOURCE_DESC rd = top.resource->GetDesc();
          rd.Width = tw;
          rd.Height = th * 2u;
          rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
          if (SUCCEEDED(backend.device()->CreateCommittedResource(
                  &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                  IID_PPV_ARGS(&tex->resource)))) {
            tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
            tex->res_format = rd.Format;
            tex->res_w = static_cast<uint32_t>(rd.Width);
            tex->res_h = rd.Height;
            tex->res_flags = rd.Flags;
            if (!tex->srv.valid()) tex->srv = backend.AllocateSrv();
            if (tex->srv.valid()) {
              D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
              srvd.Format = rd.Format;
              srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
              srvd.Shader4ComponentMapping =
                  (rd.Format == DXGI_FORMAT_R32_FLOAT)
                      ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 0, 0, 5)
                      : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
              srvd.Texture2D.MipLevels = 1;
              backend.device()->CreateShaderResourceView(tex->resource.Get(), &srvd, tex->srv.cpu);
            }
            if (tex->rtv.valid()) {
              backend.device()->CreateRenderTargetView(tex->resource.Get(), nullptr, tex->rtv.cpu);
            }
          }
        }
        const uint64_t cur_gen =
            (top.resolve_gen * 0x9E3779B97F4A7C15ull) ^ (bot.resolve_gen + 1ull);
        if (tex->resource && tex->stitched_gen != cur_gen) {
          D3D12_RESOURCE_BARRIER pre_b[3]{};
          uint32_t pre_n = 0u;
          auto push_bar = [](D3D12_RESOURCE_BARRIER* arr, uint32_t& n, ID3D12Resource* r,
                             D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
            if (!r || before == after) return;
            D3D12_RESOURCE_BARRIER& b = arr[n++];
            b = {};
            b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition.pResource = r;
            b.Transition.StateBefore = before;
            b.Transition.StateAfter = after;
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          };
          push_bar(pre_b, pre_n, top.resource.Get(), top.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
          top.state = D3D12_RESOURCE_STATE_COPY_SOURCE;
          push_bar(pre_b, pre_n, bot.resource.Get(), bot.state, D3D12_RESOURCE_STATE_COPY_SOURCE);
          bot.state = D3D12_RESOURCE_STATE_COPY_SOURCE;
          push_bar(pre_b, pre_n, tex->resource.Get(), tex->state, D3D12_RESOURCE_STATE_COPY_DEST);
          tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
          if (pre_n > 0u) backend.TransitionResources(pre_b, pre_n);
          D3D12_TEXTURE_COPY_LOCATION dst_loc{}, src_loc{};
          dst_loc.pResource = tex->resource.Get();
          dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
          src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
          src_loc.pResource = top.resource.Get();
          backend.cmd()->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
          src_loc.pResource = bot.resource.Get();
          backend.cmd()->CopyTextureRegion(&dst_loc, 0, static_cast<UINT>(th), 0,
                                                &src_loc, nullptr);
          D3D12_RESOURCE_BARRIER post_b[3]{};
          uint32_t post_n = 0u;
          push_bar(post_b, post_n, top.resource.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                   D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
          top.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          push_bar(post_b, post_n, bot.resource.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                   D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
          bot.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          push_bar(post_b, post_n, tex->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
          tex->state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          if (post_n > 0u) backend.TransitionResources(post_b, post_n);
          tex->stitched_gen = cur_gen;
          tex->gpu_owned = true;
          tex->uploaded_hash = 0x5245534F4C564544ull;
        }
        return tex;
      }
    }
  }
  return tex;
}

bool NativeD3DDevice::PrepareDrawPipeline(uint32_t /*device_addr*/, uint32_t prim_type) {
  // Xbox 360 SetPredication uses 2 bits per tile (render + ZPass): Tile 0 = 0x3, Tile 1 = 0xC.
  if (tiling_count_ && tiling_count_ < 16u && pred_mask_) {
    const uint32_t valid_bits = (1u << (tiling_count_ * 2u)) - 1u;
    if ((pred_mask_ & valid_bits) == 0) {
      ++stat_pred_skipped_;
      return false;
    }
  }
  ++stat_draws_;
  auto& backend = D3D12Backend::Instance();
  const bool rprof_on = backend.gpu_prof_enabled();
  const uint64_t rp_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) ++g_rprof.draws;
  if (!backend.BeginFrame()) return false;
  EnsureDefaultSamplers();

  // Sync shaders, vertex_decl_, and textures (0..19) from CDevice shadow state in case setters were inlined
  const uint8_t* dev_ptr = ActiveCDevicePtr();
  auto LoadBE32Fast = [](const uint8_t* p, uint32_t off) -> uint32_t {
    uint32_t v = 0;
    std::memcpy(&v, p + off, 4);
    return BSwap32(v);
  };
  if (dev_ptr && !worker_cdev_active_) {
    uint32_t live_vs = LoadBE32Fast(dev_ptr, CDeviceOffset::kVertexShader);
    uint32_t live_ps = LoadBE32Fast(dev_ptr, CDeviceOffset::kPixelShader);
    uint32_t live_decl = LoadBE32Fast(dev_ptr, CDeviceOffset::kVertexDecl);
    if (live_vs) vertex_shader_ = live_vs;
    pixel_shader_ = live_ps;
    if (live_decl) vertex_decl_ = live_decl;
    for (uint32_t ti = 0; ti < 20u; ++ti) {
      bound_textures_[ti] = LoadBE32Fast(dev_ptr, CDeviceOffset::kTexture0 + ti * 4u);
    }
  }

  GuestShader* vs_sh = GetOrDiscoverShader(vertex_shader_, false);
  if (!vs_sh || !vs_sh->compiled || !vs_sh->compiled->valid()) {
    ++stat_draws_no_shader_;
    return false;
  }
  const CompiledShader* ps_compiled = nullptr;
  if (pixel_shader_ != 0) {
    GuestShader* ps_sh = GetOrDiscoverShader(pixel_shader_, true);
    if (!ps_sh || !ps_sh->compiled || !ps_sh->compiled->valid()) {
      ++stat_draws_no_shader_;
      return false;
    }
    ps_compiled = ps_sh->compiled.get();
  }

  const GuestVertexDecl* decl = GetOrDiscoverVertexDecl(vertex_decl_);
  if (worker_cdev_active_) {
    PublishVsVFetchInfo(vertex_shader_, vertex_decl_, *vs_sh->compiled, decl);
  }
  last_prepared_vs_ = vs_sh;
  last_prepared_decl_ = decl;

  DXGI_FORMAT rt_formats[4] = {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN,
                               DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN};
  uint32_t num_rts = 0;
  GuestSurface* rt_surfs[4]{};
  GuestSurface* rt0_surf = nullptr;
  for (uint32_t i = 0; i < 4; ++i) {
    if (render_targets_[i]) {
      GuestSurface* s = GetOrDiscoverSurface(render_targets_[i], false);
      rt_surfs[i] = s;
      if (i == 0) rt0_surf = s;
      if (s && s->resource) rt_formats[num_rts++] = s->dxgi_format;
    }
  }
  DXGI_FORMAT ds_format = DXGI_FORMAT_UNKNOWN;
  GuestSurface* ds_surf = nullptr;
  if (depth_stencil_) {
    ds_surf = GetOrDiscoverSurface(depth_stencil_, true);
    if (ds_surf && ds_surf->resource) ds_format = ds_surf->dxgi_format;
  }
  if (num_rts == 0 && ds_format == DXGI_FORMAT_UNKNOWN) {
    rt_formats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    num_rts = 1;
  }

  uint32_t cached_stencil_ref = 0u;
  const uint64_t rp_pso_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.lookup += (rp_pso_t0 - rp_t0);
  ID3D12PipelineState* pso = GetOrCreatePso(*vs_sh->compiled, ps_compiled, decl, prim_type,
                                            rt_formats, num_rts, ds_format, ds_surf, dev_ptr,
                                            &cached_stencil_ref);
  const uint64_t rp_pso_t1 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.pso += (rp_pso_t1 - rp_pso_t0);
  if (!pso) {
    ++stat_draws_no_pso_;
    return false;
  }
  ++stat_draws_submitted_;
  if (g_dump_resolve_frame) {
    ++g_dump_draw_count_since_res;
    if (g_dump_next_draw_after_resolve) {
      g_dump_next_draw_after_resolve = false;
      REXLOG_INFO(
          "  RES_DRAW vs=0x{:08X} ps=0x{:08X} rt0=0x{:08X} vp=({:.0f},{:.0f},{:.0f}x{:.0f}) "
          "t0=0x{:08X} t1=0x{:08X} t2=0x{:08X} t3=0x{:08X}",
          vertex_shader_, pixel_shader_, render_targets_[0], viewport_.x, viewport_.y,
          viewport_.width, viewport_.height, bound_textures_[0], bound_textures_[1],
          bound_textures_[2], bound_textures_[3]);
    }
  }
  const uint64_t wseq = ++surface_write_seq_;
  for (uint32_t i = 0; i < 4u; ++i) {
    if (rt_surfs[i]) rt_surfs[i]->content_gen = wseq;
  }
  if (ds_surf) ds_surf->content_gen = wseq;
  if (backend.gpu_prof_enabled()) {
    const bool prof_depth_only = (num_rts == 0 && ds_surf != nullptr);
    const bool prof_shadow =
        prof_depth_only &&
        ((ds_surf->width == ds_surf->height && ds_surf->width >= 256u) ||
         (ds_surf->width == 1024u && ds_surf->height == 2048u));
    const bool prof_full =
        (rt0_surf && rt0_surf->width == guest_width_ && rt0_surf->height == guest_height_);
    const bool prof_half =
        (rt0_surf && rt0_surf->width == guest_width_ / 2u &&
         rt0_surf->height <= guest_height_ / 2u);
    backend.GpuProfAddDraw(prof_shadow, prof_depth_only, prof_full, prof_half);
  }

  // Upload any dirty bound textures before drawing.
  // Layout matches REBLUE_RECOMP SharedConstants (cbuffer b2, space4):
  //   c0..c3   (uint32[0..15]):  Texture2D descriptor indices for samplers 0..15
  //   c4..c7   (uint32[16..31]): Texture3D descriptor indices for samplers 0..15
  //   c8..c11  (uint32[32..47]): TextureCube descriptor indices for samplers 0..15
  //   c12..c15 (uint32[48..63]): SamplerState descriptor indices for samplers 0..15
  //   c16..c17 (uint32[64..71]): g_BooleansArr[2] (VS bools in [0], PS bools in [4])
  //   c18.x    (uint32[72]):     g_SwappedTexcoords
  //   c18.yz   (float[73..74]):  g_HalfPixelOffset
  //   c18.w    (float[75]):      g_AlphaThreshold
  //   c19.xyzw (uint32[76..79]): g_SwappedNormals/Binormals/Tangents/BlendWeights
  //   c20.xy   (uint32[80..81]): g_SwappedPositions, g_SintTexcoords
  //   c20.z    (float[82]):      g_ShadowPcfScale
  //   c21.zw   (float[86..87]):  g_PixelScaleInv
  //   c22.x    (uint32[88]):     g_ScaledFetchSlots
  //   c22.yz   (float[89..90]):  g_FetchScale
  const uint64_t rp_tex_t0 = rp_pso_t1;
  uint32_t* shared_cb = shared_cb_buf_;
  if (!worker_cdev_active_) std::memset(shared_cb, 0, sizeof(shared_cb_buf_));
  auto EncodeBiasBits = [](const GuestTexture* tex) -> uint32_t {
    if (!tex) return 0u;
    uint32_t bits = 0u;
    if ((tex->sign_mask & 0x3u) == 2u) bits |= 0x80000000u;         // GPUSIGN_BIAS on XYZ
    if (((tex->sign_mask >> 6) & 0x3u) == 2u) bits |= 0x40000000u;  // GPUSIGN_BIAS on W
    return bits;
  };
  const uint32_t aniso_preset = aniso_preset_.load(std::memory_order_acquire);
  auto GetCachedSamplerIndex = [&](uint32_t slot, TexSlotCache& tc) -> uint32_t {
    if (!dev_ptr) return default_sampler_.index;
    const uint32_t fc_off = CDeviceOffset::kFetchConstants + slot * 24u;
    uint32_t dw0 = 0, dw3 = 0, dw4 = 0;
    std::memcpy(&dw0, dev_ptr + fc_off + 0, 4);
    std::memcpy(&dw3, dev_ptr + fc_off + 12, 4);
    std::memcpy(&dw4, dev_ptr + fc_off + 16, 4);
    if (tc.aniso_preset == aniso_preset && tc.fc_dw0 == dw0 && tc.fc_dw3 == dw3 &&
        tc.fc_dw4 == dw4) {
      return tc.sampler_idx;
    }
    const uint32_t idx = GetFetchSamplerIndex(slot, aniso_preset, dev_ptr);
    tc.fc_dw0 = dw0;
    tc.fc_dw3 = dw3;
    tc.fc_dw4 = dw4;
    tc.aniso_preset = aniso_preset;
    tc.sampler_idx = idx;
    return idx;
  };
  const bool rt_is_upgraded_half_res =
      (rt0_surf && rt0_surf->tile_height > 0u && rt0_surf->height > rt0_surf->tile_height &&
       rt0_surf->width == guest_width_ / 2u);
  const uint8_t rt_half_u8 = static_cast<uint8_t>(rt_is_upgraded_half_res);
  const bool tex_ctx_match =
      (worker_cdev_active_ && tex_cb_valid_ && cached_tex_cb_frame_ == stat_swaps_ &&
       cached_tex_cb_resolve_gen_ == resolve_gen_counter_ &&
       cached_tex_cb_aniso_ == aniso_preset && cached_tex_cb_pred_mask_ == pred_mask_ &&
       cached_tex_cb_tiling_count_ == tiling_count_ &&
       cached_tex_cb_rt_half_res_ == rt_half_u8);
  uint32_t dirty_slots = tex_ctx_match ? (tex_dirty_mask_ & 0xFFFFFu) : 0xFFFFFu;
  while (dirty_slots != 0u) {
    const uint32_t slot = static_cast<uint32_t>(__builtin_ctz(dirty_slots));
    dirty_slots &= dirty_slots - 1u;
    if (slot < 16u) {
      const uint32_t i = slot;
      uint32_t srv_2d = default_null_srv_.index;
      uint32_t srv_cube = default_null_srv_cube_.index;
      uint32_t bias_bits = 0u;
      uint32_t sampler_idx = default_sampler_.index;
      const uint32_t tex_addr = bound_textures_[i];
      if (tex_addr) {
        auto& tc = tex_slot_cache_[i];
        if (tc.addr == tex_addr && tc.frame == stat_swaps_ && tc.resolve_gen == resolve_gen_counter_ &&
            tc.pred_mask == pred_mask_ && tc.tiling_count == tiling_count_ &&
            tc.rt_half_res == rt_half_u8) {
          srv_2d = tc.srv_2d;
          srv_cube = tc.srv_cube;
          bias_bits = tc.bias_bits;
        } else {
          const bool has_snap = (worker_tex_hdr_valid_mask_ & (1u << i)) != 0u;
          if (worker_cdev_active_ && !has_snap) {
            static uint32_t s_no_snap_logs = 0;
            if (s_no_snap_logs < 16u) {
              ++s_no_snap_logs;
              REXLOG_INFO("TEX_NO_SNAP: slot={} addr=0x{:08X}", i, tex_addr);
            }
          }
          GuestTexture* tex =
              (!worker_cdev_active_ || has_snap)
                  ? GetOrDiscoverTexture(tex_addr, has_snap ? worker_tex_hdr_[i] : nullptr)
                  : nullptr;
          if (tex) {
            bias_bits = EncodeBiasBits(tex);
            // Resolve aliased D3DTexture headers sharing the same physical data_addr (e.g. a
            // GPUSIGN_BIAS normal-map header aliasing the UNORM resolve target header).
            GuestTexture* src_tex = ResolveTextureAlias(tex);
            EnsureTextureUploaded(*src_tex);
            if (src_tex->resource && src_tex->srv.valid()) {
              if (src_tex->is_cube) {
                srv_cube = src_tex->srv.index;
              } else {
                srv_2d = src_tex->srv.index;
                if (src_tex->has_tile_variants) {
                  // Upgraded half-res tiled passes (e.g. 640x360 normal/depth downsample) sample
                  // full-res tile-variant G-buffers with global screen-space UVs (screen_y / 484.0),
                  // NOT tile-local UVs. Sampling tile_variants[1] (1280x484 with only rows 0..240
                  // filled) reads black rows 480..483 at the tile seam (normal = (-1,-1,-1) bright
                  // headlight stripe) and wraps with a 4-pixel shift below. Use the stitched base
                  // resource with bit 29 (v * 484/720) so Tile 1 maps 1:1 to screen_y / 720.0.
                  const bool sample_full_stitched =
                      rt_is_upgraded_half_res && src_tex->width >= guest_width_;
                  const int tv_idx =
                      (!sample_full_stitched && tiling_count_ > 1)
                          ? ((pred_mask_ == 0x3u) ? 0 : (pred_mask_ == 0xCu ? 1 : -1))
                          : -1;
                  if (tv_idx >= 0 && src_tex->tile_variants[tv_idx].resource &&
                      src_tex->tile_variants[tv_idx].srv.valid()) {
                    srv_2d = src_tex->tile_variants[tv_idx].srv.index;
                  } else {
                    // Sample the full-screen stitched 1280x720 base resource using tile-height UVs
                    // (VPOS.y / 484.0); bit 29 rescales V to (VPOS.y / 720.0).
                    bias_bits |= 0x20000000u;
                  }
                }
              }
            }
          }
          tc.addr = tex_addr;
          tc.frame = stat_swaps_;
          tc.resolve_gen = resolve_gen_counter_;
          tc.pred_mask = pred_mask_;
          tc.tiling_count = tiling_count_;
          tc.rt_half_res = rt_half_u8;
          tc.srv_2d = srv_2d;
          tc.srv_cube = srv_cube;
          tc.bias_bits = bias_bits;
        }
        sampler_idx = GetCachedSamplerIndex(i, tc);
      }
      shared_cb[0 * 16 + i] = srv_2d;
      shared_cb[1 * 16 + i] = default_null_srv_3d_.index;
      shared_cb[2 * 16 + i] = srv_cube;
      shared_cb[3 * 16 + i] = sampler_idx | bias_bits;
    } else {
      // Vertex texture fetch samplers s16..s19 at c23..c26 (shared_cb[92..107])
      const uint32_t vi = slot - 16u;
      uint32_t srv_idx = default_null_srv_.index;
      uint32_t bias_bits = 0u;
      uint32_t sampler_idx = default_sampler_.index;
      const uint32_t tex_addr = bound_textures_[slot];
      if (tex_addr) {
        auto& tc = tex_slot_cache_[slot];
        if (tc.addr == tex_addr && tc.frame == stat_swaps_ && tc.resolve_gen == resolve_gen_counter_) {
          srv_idx = tc.srv_2d;
          bias_bits = tc.bias_bits;
        } else {
          const bool has_snap = (worker_tex_hdr_valid_mask_ & (1u << slot)) != 0u;
          if (worker_cdev_active_ && !has_snap) {
            static uint32_t s_no_snap_v_logs = 0;
            if (s_no_snap_v_logs < 16u) {
              ++s_no_snap_v_logs;
              REXLOG_INFO("TEX_NO_SNAP: slot={} addr=0x{:08X}", slot, tex_addr);
            }
          }
          GuestTexture* tex =
              (!worker_cdev_active_ || has_snap)
                  ? GetOrDiscoverTexture(tex_addr, has_snap ? worker_tex_hdr_[slot] : nullptr)
                  : nullptr;
          if (tex) {
            bias_bits = EncodeBiasBits(tex);
            GuestTexture* src_tex = ResolveTextureAlias(tex);
            EnsureTextureUploaded(*src_tex);
            if (src_tex->resource && src_tex->srv.valid()) srv_idx = src_tex->srv.index;
          }
          tc.addr = tex_addr;
          tc.frame = stat_swaps_;
          tc.resolve_gen = resolve_gen_counter_;
          tc.pred_mask = 0u;
          tc.tiling_count = 0u;
          tc.srv_2d = srv_idx;
          tc.srv_cube = 0u;
          tc.bias_bits = bias_bits;
        }
        sampler_idx = GetCachedSamplerIndex(slot, tc);
      }
      shared_cb[92u + vi] = srv_idx;
      shared_cb[96u + vi] = default_null_srv_3d_.index;
      shared_cb[100u + vi] = default_null_srv_cube_.index;
      shared_cb[104u + vi] = sampler_idx | bias_bits;
    }
  }
  if (worker_cdev_active_) {
    tex_dirty_mask_ = 0u;
    if (!tex_ctx_match) {
      cached_tex_cb_frame_ = stat_swaps_;
      cached_tex_cb_resolve_gen_ = resolve_gen_counter_;
      cached_tex_cb_aniso_ = aniso_preset;
      cached_tex_cb_pred_mask_ = pred_mask_;
      cached_tex_cb_tiling_count_ = tiling_count_;
      cached_tex_cb_rt_half_res_ = rt_half_u8;
      tex_cb_valid_ = true;
    }
  }

  // Precomputed per-usage 16-bit pair swap masks (CopySwap32 swaps adjacent 16-bit lanes).
  const uint64_t rp_cb_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.tex += (rp_cb_t0 - rp_tex_t0);
  // Skip for programmable vfetch shaders (VFetchAttr decodes directly).
  uint32_t sw_tc = 0, sw_nrm = 0, sw_bin = 0, sw_tan = 0, sw_bw = 0, sw_pos = 0, sint_tc = 0;
  if (decl && !vs_sh->compiled->uses_programmable_vfetch) {
    sw_tc = decl->sw_tc;
    sw_nrm = decl->sw_nrm;
    sw_bin = decl->sw_bin;
    sw_tan = decl->sw_tan;
    sw_bw = decl->sw_bw;
    sw_pos = decl->sw_pos;
    sint_tc = decl->sint_tc;
  }
  // Upload all 256 VS+PS bool constants (8 DWORDs) directly from CDevice + 10112..10143
  // (VS bools 0..127 at +10112..10124, PS bools 128..255 at +10128..10140) so BOTH
  // unhooked SetVertexShaderConstantB/SetPixelShaderConstantB and inlined writes work.
  if (dev_ptr) {
    for (uint32_t bi = 0; bi < 8; ++bi) {
      shared_cb[64 + bi] = LoadBE32Fast(dev_ptr, CDeviceOffset::kVsBoolConstants + bi * 4u);
    }
  } else {
    shared_cb[64] = vs_const_b_;
    shared_cb[68] = ps_const_b_;
  }
  shared_cb[72] = sw_tc;
  shared_cb[76] = sw_nrm;
  shared_cb[77] = sw_bin;
  shared_cb[78] = sw_tan;
  shared_cb[79] = sw_bw;
  shared_cb[80] = sw_pos;
  shared_cb[81] = sint_tc;
  auto WriteF32 = [&](uint32_t idx, float v) { std::memcpy(&shared_cb[idx], &v, 4); };
  // c27: D3DRS_VIEWPORTENABLE == FALSE (PA_CL_VTE_CNTL +10572 bit 0 == 0) screen-space pixel -> NDC
  const bool viewport_disabled =
      dev_ptr && ((LoadBE32Fast(dev_ptr, CDeviceOffset::kPaClVteCntl) & 1u) == 0);
  uint32_t rt_w = guest_width_, rt_h = guest_height_;
  float draw_sx = 1.0f;
  float draw_sy = 1.0f;
  if (rt0_surf && rt0_surf->width && rt0_surf->height) {
    rt_w = rt0_surf->width;
    rt_h = rt0_surf->height;
    draw_sx = rt0_surf->scale_x;
    draw_sy = rt0_surf->scale_y;
  } else if (ds_surf && ds_surf->width && ds_surf->height) {
    rt_w = ds_surf->width;
    rt_h = ds_surf->height;
    draw_sx = ds_surf->scale_x;
    draw_sy = ds_surf->scale_y;
  }
  WriteF32(82, 1.0f / std::max(EffectiveShadowScale(), 0.25f));  // g_ShadowPcfScale
  WriteF32(86, 1.0f / draw_sx);  // g_PixelScaleInv.x
  WriteF32(87, 1.0f / draw_sy);  // g_PixelScaleInv.y
  WriteF32(89, 1.0f);            // g_FetchScale.x
  WriteF32(90, 1.0f);            // g_FetchScale.y
  shared_cb[108] = viewport_disabled ? 1u : 0u;
  WriteF32(109, 1.0f / static_cast<float>(std::max(rt_w, 1u)));
  WriteF32(110, 1.0f / static_cast<float>(std::max(rt_h, 1u)));
  // D3D9 -> D3D12 half-pixel center adjustment (+1/vpW, -1/vpH) when viewport transform is enabled.
  // When temporal AA (DLAA / FSRAA / XeSS AA) or AO is active, capture the main-scene depth
  // surface and perspective ViewProj matrix on true 3D draws only (excluding Scaleform HUD/menu
  // draws, which bind D32S8 for stencil masking with a flat Z range or depth testing disabled,
  // as well as any post-AA HUD draws), and inject Halton(2, 3) sub-pixel jitter on 3D draws.
  const auto cur_aa_mode =
      static_cast<AntiAliasingMode>(aa_preset_.load(std::memory_order_relaxed));
  const bool is_temporal_aa =
      (cur_aa_mode == AntiAliasingMode::kDlaa ||
       cur_aa_mode == AntiAliasingMode::kFsraa ||
       cur_aa_mode == AntiAliasingMode::kXessAa);
  const bool need_scene_depth_vp =
      is_temporal_aa || (ao_preset_.load(std::memory_order_relaxed) != 0u);
  bool is_main_3d_draw = false;
  if (!viewport_disabled) {
    const float vp_w =
        std::max(1e-3f, (viewport_.width > 0.0f ? viewport_.width : static_cast<float>(std::max(rt_w, 1u))) * draw_sx);
    const float vp_h =
        std::max(1e-3f, (viewport_.height > 0.0f ? viewport_.height : static_cast<float>(std::max(rt_h, 1u))) * draw_sy);
    float jx = 0.0f, jy = 0.0f;
    const bool has_3d_z_range = (std::fabs(viewport_.max_z - viewport_.min_z) > 1e-4f);
    const bool z_enable =
        !dev_ptr || ((LoadBE32Fast(dev_ptr, CDeviceOffset::kRbDepthControl) & 2u) != 0u);
    is_main_3d_draw =
        (prim_type != D3DPT_RECTLIST && depth_stencil_ != 0 && num_rts > 0 &&
         rt_w == guest_width_ && rt_h == guest_height_ &&
         !cur_frame_aa_applied_ && has_3d_z_range && z_enable);
    if (is_main_3d_draw && !cur_frame_ao_applied_ && need_scene_depth_vp) {
      cur_frame_depth_surf_ = depth_stencil_;
    }
    if (is_main_3d_draw && dlaa_jitter_active_) {
      jx = (dlaa_jitter_x_ * 2.0f) / vp_w;
      jy = (-dlaa_jitter_y_ * 2.0f) / vp_h;
    }
    WriteF32(73, 1.0f / vp_w + jx);
    WriteF32(74, -1.0f / vp_h + jy);
  } else {
    shared_cb[73] = 0u;
    shared_cb[74] = 0u;
  }

  // Hardware alpha test (RB_COLORCONTROL +10556: bit 3 = enable, bits 0..2 = func; RB_ALPHA_REF +10500 = float).
  uint32_t spec_flags = 0u;
  float alpha_thresh = 0.0f;
  if (dev_ptr) {
    const uint32_t rb_cc = LoadBE32Fast(dev_ptr, CDeviceOffset::kRbColorControlReg);
    if ((rb_cc & 0x8u) != 0u) {
      const uint32_t afunc = rb_cc & 0x7u;
      if (afunc != 7u) {  // != ALWAYS
        const uint32_t abits = LoadBE32Fast(dev_ptr, CDeviceOffset::kRbAlphaRef);
        float aref = 0.0f;
        std::memcpy(&aref, &abits, 4);
        spec_flags |= 2u | (afunc << 3u);  // SPEC_CONSTANT_ALPHA_TEST + exact D3DCMPFUNC
        alpha_thresh = aref;
      }
    }
  }
  // Emulate Xbox 360 7e3 unsigned HDR + [0,1] alpha clamping ONLY on true 2_10_10_10_FLOAT_EDRAM
  // RTs (e.g. 0x30844000) so INV_SRC_ALPHA / INV_SRC_COLOR never go negative on bright VFX,
  // while preserving negative IEEE float16 values on 16_16_16_16_FLOAT RTs (e.g. ocean FFT).
  if (rt0_surf && rt0_surf->xenos_format == GPUTEXTUREFORMAT_2_10_10_10_FLOAT_EDRAM) {
    spec_flags |= 4u;  // SPEC_CONSTANT_CLAMP_7E3
  }
  WriteF32(75, alpha_thresh);
  shared_cb[111] = spec_flags;

  // Deduplicate VS / PS / Shared constant buffer uploads across multi-slot per-frame rings
  // and trim each upload to the exact 256-aligned range read by the active shader.
  const uint8_t* vs_src_ptr =
      dev_ptr ? (dev_ptr + CDeviceOffset::kVsConstants)
              : reinterpret_cast<const uint8_t*>(vs_const_f_.data());
  // Capture main-scene perspective ViewProj matrix (VS c12..c15) once per frame for AO / DLAA / FSRAA / XeSS AA.
  if (need_scene_depth_vp && !cur_frame_has_vp_ && dev_ptr &&
      is_main_3d_draw && !cur_frame_ao_applied_) {
    float vp_m[16]{};
    if (worker_cdev_active_ && !VerifyCbDirtyEnabled()) {
      std::memcpy(vp_m, vs_shadow_le_ + 12u * 16u, sizeof(vp_m));
    } else {
      const uint8_t* vp_ptr = dev_ptr + CDeviceOffset::kVsConstants + 12u * 16u;
      for (uint32_t k = 0; k < 16u; ++k) {
        uint32_t raw = 0;
        std::memcpy(&raw, vp_ptr + k * 4u, 4);
        raw = BSwap32(raw);
        std::memcpy(&vp_m[k], &raw, 4);
      }
    }
    if (ExtractPerspectiveParams(vp_m)) {
      std::memcpy(cur_frame_vp_, vp_m, sizeof(vp_m));
      cur_frame_has_vp_ = true;
    }
  }
  const uint8_t* ps_src_ptr =
      dev_ptr ? (dev_ptr + CDeviceOffset::kPsConstants)
              : reinterpret_cast<const uint8_t*>(ps_const_f_.data());

  uint8_t* dev_mut = (!worker_cdev_active_ && device_guest_addr_ && guest_base_)
                         ? (guest_base_ + device_guest_addr_)
                         : nullptr;

  const uint32_t vs_need_bytes =
      std::min<uint32_t>(vs_sh->compiled->max_const_bytes, static_cast<uint32_t>(sizeof(vs_const_f_)));
  D3D12_GPU_VIRTUAL_ADDRESS vs_gpu_addr = 0;
  if (dev_mut || worker_cdev_active_) {
    if (dev_mut) {
      uint64_t raw_vs_dirty = 0ull;
      std::memcpy(&raw_vs_dirty, dev_mut, 8);
      if (raw_vs_dirty != 0ull) {
        vs_dirty_bits_ |= _byteswap_uint64(raw_vs_dirty);
        std::memset(dev_mut, 0, 8);
      }
    }
    const uint32_t n_chunks = (vs_need_bytes + 63u) >> 6;
    const uint64_t need_mask =
        (n_chunks == 0u) ? 0ull : ((n_chunks >= 64u) ? ~0ull : (~0ull << (64u - n_chunks)));
    const uint64_t active_dirty = vs_dirty_bits_ & need_mask;
    if (active_dirty == 0ull && vs_last_frame_ == stat_swaps_ &&
        vs_last_need_bytes_ >= vs_need_bytes && vs_last_gpu_addr_) {
      vs_gpu_addr = vs_last_gpu_addr_;
      if (VerifyCbDirtyEnabled() && vs_need_bytes > 0u) {
        alignas(32) uint8_t chk[256 * 16];
        CopySwap32(chk, vs_src_ptr, vs_need_bytes);
        if (std::memcmp(chk, vs_shadow_le_, vs_need_bytes) != 0) {
          static bool warned = false;
          if (!warned) {
            warned = true;
            REXLOG_ERROR("CB_DIRTY MISMATCH (VS): unhooked guest write missed CDevice+0!");
          }
          std::memcpy(vs_shadow_le_, chk, vs_need_bytes);
          for (uint32_t ci = 0; ci < (vs_need_bytes >> 6); ++ci) {
            vs_chunk_hash_[ci] = FastChunkHash64(vs_shadow_le_ + (ci << 6));
          }
          vs_gpu_addr = 0;
        }
      }
    } else {
      if (!worker_cdev_active_ || VerifyCbDirtyEnabled()) {
        SwapDirtyChunks(vs_shadow_le_, vs_src_ptr, active_dirty, sizeof(vs_shadow_le_),
                        vs_chunk_hash_.data());
      }
      vs_dirty_bits_ &= ~need_mask;
      if (VerifyCbDirtyEnabled() && vs_need_bytes > 0u) {
        alignas(32) uint8_t chk[256 * 16];
        CopySwap32(chk, vs_src_ptr, vs_need_bytes);
        if (std::memcmp(chk, vs_shadow_le_, vs_need_bytes) != 0) {
          static bool warned = false;
          if (!warned) {
            warned = true;
            REXLOG_ERROR("CB_DIRTY MISMATCH (VS dirty): unhooked guest write missed CDevice+0!");
          }
          std::memcpy(vs_shadow_le_, chk, vs_need_bytes);
          for (uint32_t ci = 0; ci < (vs_need_bytes >> 6); ++ci) {
            vs_chunk_hash_[ci] = FastChunkHash64(vs_shadow_le_ + (ci << 6));
          }
        }
      }
      if (vs_miss_frame_ != stat_swaps_) {
        vs_miss_frame_ = stat_swaps_;
        vs_miss_streak_ = 0u;
      }
      const bool skip_vs_ring_probe =
          (vs_need_bytes >= 256u && vs_miss_streak_ >= 2u && (vs_miss_streak_ & 15u) != 0u);
      const bool skip_vs_ring_all =
          (vs_need_bytes >= 256u && vs_miss_streak_ >= 4u && (vs_miss_streak_ & 15u) != 0u);
      uint64_t h = 0;
      uint32_t hb = 0;
      if (!skip_vs_ring_all) {
        h = ((vs_need_bytes & 63u) == 0u && vs_need_bytes <= sizeof(vs_shadow_le_))
                ? CombineChunkHashes(vs_chunk_hash_.data(), vs_need_bytes >> 6)
                : FastBytesHash64(vs_shadow_le_, vs_need_bytes);
        hb = static_cast<uint32_t>(h) & 255u;
        const uint8_t hint = vs_cb_ht_[hb];
        if (hint != 0u) {
          const uint32_t k = hint - 1u;
          auto& s = vs_cb_ring_[k];
          if (s.frame == stat_swaps_ && s.bytes == vs_need_bytes && s.hash == h &&
              std::memcmp(vs_shadow_le_, s.raw.data(), vs_need_bytes) == 0) {
            vs_gpu_addr = s.gpu_addr;
            last_vs_cb_slot_ = k;
            vs_miss_streak_ = 0u;
          }
        }
      }
      if (!vs_gpu_addr && !skip_vs_ring_probe) {
        for (uint32_t p = 1u; p < 8u; ++p) {
          const uint8_t h2 = vs_cb_ht_[(hb + p) & 255u];
          if (h2 == 0u) break;
          const uint32_t k = h2 - 1u;
          auto& s = vs_cb_ring_[k];
          if (s.frame == stat_swaps_ && s.bytes == vs_need_bytes && s.hash == h &&
              std::memcmp(vs_shadow_le_, s.raw.data(), vs_need_bytes) == 0) {
            vs_gpu_addr = s.gpu_addr;
            last_vs_cb_slot_ = k;
            vs_miss_streak_ = 0u;
            break;
          }
        }
      }
      if (!vs_gpu_addr) {
        auto vs_up = backend.AllocateUpload(vs_need_bytes, 256);
        if (!vs_up.cpu_ptr) return false;
        if (rprof_on) ++g_rprof.cb_vs_up;
        std::memcpy(vs_up.cpu_ptr, vs_shadow_le_, vs_need_bytes);
        if (!skip_vs_ring_probe) {
          const uint32_t idx = vs_cb_cursor_++ & (kVsCbRingSlots - 1u);
          auto& dst = vs_cb_ring_[idx];
          std::memcpy(dst.raw.data(), vs_shadow_le_, vs_need_bytes);
          dst.frame = stat_swaps_;
          dst.hash = h;
          dst.bytes = vs_need_bytes;
          dst.gpu_addr = vs_up.gpu_addr;
          last_vs_cb_slot_ = idx;
          vs_cb_ht_[hb] = static_cast<uint8_t>(idx + 1u);
        }
        ++vs_miss_streak_;
        vs_gpu_addr = vs_up.gpu_addr;
      }
      vs_last_frame_ = stat_swaps_;
      vs_last_need_bytes_ = vs_need_bytes;
      vs_last_gpu_addr_ = vs_gpu_addr;
    }
  } else {
    auto& last = vs_cb_ring_[last_vs_cb_slot_];
    if (last.frame == stat_swaps_ && last.bytes == vs_need_bytes &&
        std::memcmp(vs_src_ptr, last.raw.data(), vs_need_bytes) == 0) {
      vs_gpu_addr = last.gpu_addr;
    } else {
      auto vs_up = backend.AllocateUpload(vs_need_bytes, 256);
      if (!vs_up.cpu_ptr) return false;
      const uint32_t idx = vs_cb_cursor_++ & (kVsCbRingSlots - 1u);
      auto& dst = vs_cb_ring_[idx];
      std::memcpy(vs_up.cpu_ptr, vs_src_ptr, vs_need_bytes);
      std::memcpy(dst.raw.data(), vs_src_ptr, vs_need_bytes);
      dst.frame = stat_swaps_;
      dst.hash = 0;
      dst.bytes = vs_need_bytes;
      dst.gpu_addr = vs_up.gpu_addr;
      vs_gpu_addr = vs_up.gpu_addr;
      last_vs_cb_slot_ = idx;
    }
  }

  const uint32_t ps_need_bytes =
      ps_compiled ? std::min<uint32_t>(ps_compiled->max_const_bytes,
                                       static_cast<uint32_t>(sizeof(ps_const_f_)))
                  : 256u;
  D3D12_GPU_VIRTUAL_ADDRESS ps_gpu_addr = 0;
  if (dev_mut || worker_cdev_active_) {
    if (dev_mut) {
      uint64_t raw_ps_dirty = 0ull;
      std::memcpy(&raw_ps_dirty, dev_mut + 8, 8);
      if (raw_ps_dirty != 0ull) {
        ps_dirty_bits_ |= _byteswap_uint64(raw_ps_dirty);
        std::memset(dev_mut + 8, 0, 8);
      }
    }
    const uint32_t n_chunks = (ps_need_bytes + 63u) >> 6;
    const uint64_t need_mask =
        (n_chunks == 0u) ? 0ull : ((n_chunks >= 64u) ? ~0ull : (~0ull << (64u - n_chunks)));
    const uint64_t active_dirty = ps_dirty_bits_ & need_mask;
    if (active_dirty == 0ull && ps_last_frame_ == stat_swaps_ &&
        ps_last_need_bytes_ >= ps_need_bytes && ps_last_gpu_addr_) {
      ps_gpu_addr = ps_last_gpu_addr_;
      if (VerifyCbDirtyEnabled() && ps_need_bytes > 0u) {
        alignas(32) uint8_t chk[224 * 16];
        CopySwap32(chk, ps_src_ptr, ps_need_bytes);
        if (std::memcmp(chk, ps_shadow_le_, ps_need_bytes) != 0) {
          static bool warned = false;
          if (!warned) {
            warned = true;
            REXLOG_ERROR("CB_DIRTY MISMATCH (PS): unhooked guest write missed CDevice+8!");
          }
          std::memcpy(ps_shadow_le_, chk, ps_need_bytes);
          for (uint32_t ci = 0; ci < (ps_need_bytes >> 6); ++ci) {
            ps_chunk_hash_[ci] = FastChunkHash64(ps_shadow_le_ + (ci << 6));
          }
          ps_gpu_addr = 0;
        }
      }
    } else {
      if (!worker_cdev_active_ || VerifyCbDirtyEnabled()) {
        SwapDirtyChunks(ps_shadow_le_, ps_src_ptr, active_dirty, sizeof(ps_shadow_le_),
                        ps_chunk_hash_.data());
      }
      ps_dirty_bits_ &= ~need_mask;
      if (VerifyCbDirtyEnabled() && ps_need_bytes > 0u) {
        alignas(32) uint8_t chk[224 * 16];
        CopySwap32(chk, ps_src_ptr, ps_need_bytes);
        if (std::memcmp(chk, ps_shadow_le_, ps_need_bytes) != 0) {
          static bool warned = false;
          if (!warned) {
            warned = true;
            REXLOG_ERROR("CB_DIRTY MISMATCH (PS dirty): unhooked guest write missed CDevice+8!");
          }
          std::memcpy(ps_shadow_le_, chk, ps_need_bytes);
          for (uint32_t ci = 0; ci < (ps_need_bytes >> 6); ++ci) {
            ps_chunk_hash_[ci] = FastChunkHash64(ps_shadow_le_ + (ci << 6));
          }
        }
      }
      const uint64_t h = ((ps_need_bytes & 63u) == 0u && ps_need_bytes <= sizeof(ps_shadow_le_))
                             ? CombineChunkHashes(ps_chunk_hash_.data(), ps_need_bytes >> 6)
                             : FastBytesHash64(ps_shadow_le_, ps_need_bytes);
      const uint32_t hb = static_cast<uint32_t>(h) & 511u;
      const uint8_t hint = ps_cb_ht_[hb];
      if (hint != 0u) {
        const uint32_t k = hint - 1u;
        auto& s = ps_cb_ring_[k];
        if (s.frame == stat_swaps_ && s.bytes == ps_need_bytes && s.hash == h &&
            std::memcmp(ps_shadow_le_, s.raw.data(), ps_need_bytes) == 0) {
          ps_gpu_addr = s.gpu_addr;
          last_ps_cb_slot_ = k;
        }
      }
      if (!ps_gpu_addr) {
        for (uint32_t p = 1u; p < 8u; ++p) {
          const uint8_t h2 = ps_cb_ht_[(hb + p) & 511u];
          if (h2 == 0u) break;
          const uint32_t k = h2 - 1u;
          auto& s = ps_cb_ring_[k];
          if (s.frame == stat_swaps_ && s.bytes == ps_need_bytes && s.hash == h &&
              std::memcmp(ps_shadow_le_, s.raw.data(), ps_need_bytes) == 0) {
            ps_gpu_addr = s.gpu_addr;
            last_ps_cb_slot_ = k;
            break;
          }
        }
      }
      if (!ps_gpu_addr) {
        auto ps_up = backend.AllocateUpload(ps_need_bytes, 256);
        if (!ps_up.cpu_ptr) return false;
        if (rprof_on) ++g_rprof.cb_ps_up;
        const uint32_t idx = ps_cb_cursor_++ & (kPsCbRingSlots - 1u);
        auto& dst = ps_cb_ring_[idx];
        std::memcpy(ps_up.cpu_ptr, ps_shadow_le_, ps_need_bytes);
        std::memcpy(dst.raw.data(), ps_shadow_le_, ps_need_bytes);
        dst.frame = stat_swaps_;
        dst.hash = h;
        dst.bytes = ps_need_bytes;
        dst.gpu_addr = ps_up.gpu_addr;
        ps_gpu_addr = ps_up.gpu_addr;
        last_ps_cb_slot_ = idx;
        ps_cb_ht_[hb] = static_cast<uint8_t>(idx + 1u);
      }
      ps_last_frame_ = stat_swaps_;
      ps_last_need_bytes_ = ps_need_bytes;
      ps_last_gpu_addr_ = ps_gpu_addr;
    }
  } else {
    auto& last = ps_cb_ring_[last_ps_cb_slot_];
    if (last.frame == stat_swaps_ && last.bytes == ps_need_bytes &&
        std::memcmp(ps_src_ptr, last.raw.data(), ps_need_bytes) == 0) {
      ps_gpu_addr = last.gpu_addr;
    } else {
      auto ps_up = backend.AllocateUpload(ps_need_bytes, 256);
      if (!ps_up.cpu_ptr) return false;
      const uint32_t idx = ps_cb_cursor_++ & (kPsCbRingSlots - 1u);
      auto& dst = ps_cb_ring_[idx];
      std::memcpy(ps_up.cpu_ptr, ps_src_ptr, ps_need_bytes);
      std::memcpy(dst.raw.data(), ps_src_ptr, ps_need_bytes);
      dst.frame = stat_swaps_;
      dst.hash = 0;
      dst.bytes = ps_need_bytes;
      dst.gpu_addr = ps_up.gpu_addr;
      ps_gpu_addr = ps_up.gpu_addr;
      last_ps_cb_slot_ = idx;
    }
  }

  D3D12_GPU_VIRTUAL_ADDRESS sh_gpu_addr = 0;
  {
    auto& last = sh_cb_ring_[last_sh_cb_slot_];
    if (last.frame == stat_swaps_ &&
        std::memcmp(shared_cb, last.raw.data(), sizeof(shared_cb_buf_)) == 0) {
      sh_gpu_addr = last.gpu_addr;
    } else {
      const uint64_t h = FastBytesHash64(shared_cb, sizeof(shared_cb_buf_));
      const uint32_t hb = static_cast<uint32_t>(h) & 511u;
      const uint8_t hint = sh_cb_ht_[hb];
      if (hint != 0u) {
        const uint32_t k = hint - 1u;
        auto& s = sh_cb_ring_[k];
        if (s.frame == stat_swaps_ && s.hash == h &&
            std::memcmp(shared_cb, s.raw.data(), sizeof(shared_cb_buf_)) == 0) {
          sh_gpu_addr = s.gpu_addr;
          last_sh_cb_slot_ = k;
        }
      }
      if (!sh_gpu_addr) {
        for (uint32_t p = 1u; p < 8u; ++p) {
          const uint8_t h2 = sh_cb_ht_[(hb + p) & 511u];
          if (h2 == 0u) break;
          const uint32_t k = h2 - 1u;
          auto& s = sh_cb_ring_[k];
          if (s.frame == stat_swaps_ && s.hash == h &&
              std::memcmp(shared_cb, s.raw.data(), sizeof(shared_cb_buf_)) == 0) {
            sh_gpu_addr = s.gpu_addr;
            last_sh_cb_slot_ = k;
            break;
          }
        }
      }
      if (!sh_gpu_addr) {
        auto sh_up = backend.AllocateUpload(sizeof(shared_cb_buf_), 256);
        if (!sh_up.cpu_ptr) return false;
        if (rprof_on) ++g_rprof.cb_sh_up;
        const uint32_t idx = sh_cb_cursor_++ & (kShCbRingSlots - 1u);
        auto& dst = sh_cb_ring_[idx];
        std::memcpy(sh_up.cpu_ptr, shared_cb, sizeof(shared_cb_buf_));
        std::memcpy(dst.raw.data(), shared_cb, sizeof(shared_cb_buf_));
        dst.frame = stat_swaps_;
        dst.hash = h;
        dst.gpu_addr = sh_up.gpu_addr;
        sh_gpu_addr = sh_up.gpu_addr;
        last_sh_cb_slot_ = idx;
        sh_cb_ht_[hb] = static_cast<uint8_t>(idx + 1u);
      }
    }
  }

  const uint64_t rp_rt_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.cb += (rp_rt_t0 - rp_cb_t0);
  BindRenderTargetsAndViewport(rt_surfs, ds_surf, viewport_disabled, dev_ptr);
  const uint64_t rp_d3d_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.rt += (rp_d3d_t0 - rp_rt_t0);
  ReplayCmdList* cmd = backend.cmd();
  const bool new_frame_state = (xenos_state_frame_ != stat_swaps_);
  if (!xenos_root_bound_ || new_frame_state) {
    xenos_root_bound_ = true;
    backend.SetDescriptorHeapsIfChanged();
    cmd->SetGraphicsRootSignature(backend.xenos_root_signature());
    const auto srv_base = backend.srv_gpu_start();
    const auto samp_base = backend.sampler_gpu_start();
    cmd->SetGraphicsRootDescriptorTable(3, srv_base);
    cmd->SetGraphicsRootDescriptorTable(4, srv_base);
    cmd->SetGraphicsRootDescriptorTable(5, srv_base);
    cmd->SetGraphicsRootDescriptorTable(6, samp_base);
    last_pso_ = nullptr;
    last_topo_ = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
    last_bound_vs_cb_ = 0;
    last_bound_ps_cb_ = 0;
    last_bound_sh_cb_ = 0;
    last_vf_cb_ = 0;
    last_vf_srv_.fill(0);
  }
  if (!xenos_ia_bound_ || new_frame_state) {
    xenos_ia_bound_ = true;
    if (dummy_zero_vb_addr_) {
      D3D12_VERTEX_BUFFER_VIEW dummy_vbv{};
      dummy_vbv.BufferLocation = dummy_zero_vb_addr_;
      dummy_vbv.SizeInBytes = 64;
      dummy_vbv.StrideInBytes = 16;
      cmd->IASetVertexBuffers(15, 1, &dummy_vbv);
    }
    last_stencil_ref_ = UINT32_MAX;
    last_blend_factor_valid_ = false;
    last_ibv_ = {};
    last_vbv_.fill({});
  }
  xenos_state_frame_ = stat_swaps_;
  const uint64_t rp_dpso_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.d3d_cbv += (rp_dpso_t0 - rp_d3d_t0);
  if (pso != last_pso_) {
    cmd->SetPipelineState(pso);
    last_pso_ = pso;
    if (rprof_on) ++g_rprof.pso_binds;
  }
  const D3D_PRIMITIVE_TOPOLOGY topo = XenosPrimTypeToTopology(prim_type);
  if (topo != last_topo_) {
    cmd->IASetPrimitiveTopology(topo);
    last_topo_ = topo;
  }
  if (dev_ptr) {
    if (cached_stencil_ref != last_stencil_ref_) {
      cmd->OMSetStencilRef(cached_stencil_ref);
      last_stencil_ref_ = cached_stencil_ref;
    }
    const uint32_t br = LoadBE32Fast(dev_ptr, CDeviceOffset::kRbBlendRed);
    const uint32_t bg = LoadBE32Fast(dev_ptr, CDeviceOffset::kRbBlendGreen);
    const uint32_t bb = LoadBE32Fast(dev_ptr, CDeviceOffset::kRbBlendBlue);
    const uint32_t ba = LoadBE32Fast(dev_ptr, CDeviceOffset::kRbBlendAlpha);
    if (!last_blend_factor_valid_ || br != last_blend_factor_bits_[0] ||
        bg != last_blend_factor_bits_[1] || bb != last_blend_factor_bits_[2] ||
        ba != last_blend_factor_bits_[3]) {
      float blend_factor[4]{};
      std::memcpy(&blend_factor[0], &br, 4);
      std::memcpy(&blend_factor[1], &bg, 4);
      std::memcpy(&blend_factor[2], &bb, 4);
      std::memcpy(&blend_factor[3], &ba, 4);
      cmd->OMSetBlendFactor(blend_factor);
      last_blend_factor_bits_[0] = br;
      last_blend_factor_bits_[1] = bg;
      last_blend_factor_bits_[2] = bb;
      last_blend_factor_bits_[3] = ba;
      last_blend_factor_valid_ = true;
    }
  }
  const uint64_t rp_dcbv_t0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.d3d_pso += (rp_dcbv_t0 - rp_dpso_t0);

  if (vs_gpu_addr != last_bound_vs_cb_) {
    cmd->SetGraphicsRootConstantBufferView(0, vs_gpu_addr);
    last_bound_vs_cb_ = vs_gpu_addr;
  }
  if (ps_gpu_addr != last_bound_ps_cb_) {
    cmd->SetGraphicsRootConstantBufferView(1, ps_gpu_addr);
    last_bound_ps_cb_ = ps_gpu_addr;
  }
  if (sh_gpu_addr != last_bound_sh_cb_) {
    cmd->SetGraphicsRootConstantBufferView(2, sh_gpu_addr);
    last_bound_sh_cb_ = sh_gpu_addr;
  }
  if (rprof_on) g_rprof.d3d_cbv += (RprofNow() - rp_dcbv_t0);

  return true;
}

void NativeD3DDevice::Clear(uint32_t device_addr, uint32_t count, uint32_t rects_addr,
                            uint32_t flags, uint32_t color, float z, uint32_t stencil) {
  OpGuard og(last_op_, in_op_, "Clear");
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (!backend.BeginFrame()) return;
    backend.cmd_ring().Push(CmdOp::kDevClear, CmdDevClear{flags, color, z, stencil});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ClearLocked(device_addr, count, rects_addr, flags, color, z, stencil);
}

void NativeD3DDevice::ClearLocked(uint32_t device_addr, uint32_t /*count*/, uint32_t /*rects_addr*/,
                                  uint32_t flags, uint32_t color, float z, uint32_t stencil) {
  (void)device_addr;
  ++stat_clears_;
  auto& backend = D3D12Backend::Instance();
  if (!backend.BeginFrame()) return;

  float rgba[4] = {
      static_cast<float>((color >> 16) & 0xFFu) / 255.0f,
      static_cast<float>((color >> 8) & 0xFFu) / 255.0f,
      static_cast<float>(color & 0xFFu) / 255.0f,
      static_cast<float>((color >> 24) & 0xFFu) / 255.0f,
  };

  ReplayCmdList* cmd = backend.cmd();
  constexpr uint32_t kClearTargetFlags[4] = {
      D3DCLEAR_TARGET0, D3DCLEAR_TARGET1, D3DCLEAR_TARGET2, D3DCLEAR_TARGET3};
  // Collect RT + DS transitions into a single batched ResourceBarrier (reduces Arc/Maxwell flush overhead).
  D3D12_RESOURCE_BARRIER clr_barriers[16]{};
  uint32_t clr_bar_n = 0u;
  auto queue_clr_bar = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES& state,
                           D3D12_RESOURCE_STATES target) {
    if (!r || state == target) return;
    if (clr_bar_n >= 16u) {
      backend.TransitionResources(clr_barriers, clr_bar_n);
      clr_bar_n = 0u;
    }
    D3D12_RESOURCE_BARRIER& b = clr_barriers[clr_bar_n++];
    b = {};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.StateBefore = state;
    b.Transition.StateAfter = target;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    state = target;
  };
  GuestSurface* clr_rts[4]{};
  for (uint32_t ti = 0; ti < 4; ++ti) {
    if (!(flags & kClearTargetFlags[ti]) || !render_targets_[ti]) continue;
    GuestSurface* s = GetOrDiscoverSurface(render_targets_[ti], false);
    if (s && s->resource && s->rtv.cpu.ptr) {
      clr_rts[ti] = s;
      queue_clr_bar(s->resource.Get(), s->state, D3D12_RESOURCE_STATE_RENDER_TARGET);
    }
  }
  GuestSurface* clr_ds = nullptr;
  GuestSurface* clr_mirrors[16]{};
  uint32_t clr_mirror_n = 0u;
  if ((flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && depth_stencil_) {
    GuestSurface* ds = GetOrDiscoverSurface(depth_stencil_, true);
    if (ds && ds->resource && ds->dsv.cpu.ptr) {
      clr_ds = ds;
      queue_clr_bar(ds->resource.Get(), ds->state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
      if (ds->width == guest_width_ && ds->height == guest_height_) {
        if (depth_mirror_dirty_) {
          depth_mirror_addrs_.clear();
          for (const auto& [other_addr, other] : surfaces_) {
            if (!other.is_depth || !other.resource || !other.dsv.cpu.ptr) continue;
            const bool is_full_res = (other.width == guest_width_ && other.height == guest_height_);
            const bool is_half_res =
                (other.width == guest_width_ / 2u && other.height == guest_height_ / 2u);
            if (is_full_res || is_half_res) depth_mirror_addrs_.push_back(other_addr);
          }
          depth_mirror_dirty_ = false;
        }
        for (uint32_t other_addr : depth_mirror_addrs_) {
          if (other_addr == depth_stencil_) continue;
          auto oit = surfaces_.find(other_addr);
          if (oit == surfaces_.end()) continue;
          auto& other = oit->second;
          if (!other.resource || !other.dsv.cpu.ptr) continue;
          queue_clr_bar(other.resource.Get(), other.state, D3D12_RESOURCE_STATE_DEPTH_WRITE);
          if (clr_mirror_n < 16u) clr_mirrors[clr_mirror_n++] = &other;
        }
      }
    }
  }
  if (clr_bar_n > 0u) backend.TransitionResources(clr_barriers, clr_bar_n);

  for (uint32_t ti = 0; ti < 4; ++ti) {
    if (!(flags & kClearTargetFlags[ti])) continue;
    if (clr_rts[ti]) {
      clr_rts[ti]->content_gen = ++surface_write_seq_;
      cmd->ClearRenderTargetView(clr_rts[ti]->rtv.cpu, rgba, 0, nullptr);
    } else if (!render_targets_[ti] && ti == 0 && !depth_stencil_) {
      backend.CmdClearBackbufferRtv(rgba);
    }
  }
  if (clr_ds) {
    D3D12_CLEAR_FLAGS cf{};
    if (flags & D3DCLEAR_ZBUFFER) {
      cf |= D3D12_CLEAR_FLAG_DEPTH;
      clr_ds->last_clear_z = z;
    }
    if (flags & D3DCLEAR_STENCIL) cf |= D3D12_CLEAR_FLAG_STENCIL;
    clr_ds->content_gen = ++surface_write_seq_;
    cmd->ClearDepthStencilView(clr_ds->dsv.cpu, cf, z, static_cast<UINT8>(stencil), 0, nullptr);
    // On Xbox 360, full-screen EDRAM depth surfaces (e.g. 0x30845000 and 0x832BCB20) and
    // half-res deferred light depth surfaces (e.g. 640x360) alias the same EDRAM tiles. Mirror
    // full-screen depth/stencil clears across both so post-tiling and half-res spotlight passes
    // never fail depth tests against stale geometry from previous frames.
    for (uint32_t mi = 0; mi < clr_mirror_n; ++mi) {
      GuestSurface* other = clr_mirrors[mi];
      if (flags & D3DCLEAR_ZBUFFER) other->last_clear_z = z;
      other->content_gen = ++surface_write_seq_;
      cmd->ClearDepthStencilView(other->dsv.cpu, cf, z, static_cast<UINT8>(stencil), 0, nullptr);
    }
  }
}

void NativeD3DDevice::ClearF(uint32_t device_addr, uint32_t flags, uint32_t rect_addr,
                             uint32_t color_addr, float z, uint32_t stencil) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (!backend.BeginFrame()) return;
    uint32_t argb = 0;
    if (color_addr && guest_base_) {
      float r = std::clamp(ReadBEFloat(guest_base_, color_addr + 0), 0.0f, 1.0f);
      float g = std::clamp(ReadBEFloat(guest_base_, color_addr + 4), 0.0f, 1.0f);
      float b = std::clamp(ReadBEFloat(guest_base_, color_addr + 8), 0.0f, 1.0f);
      float a = std::clamp(ReadBEFloat(guest_base_, color_addr + 12), 0.0f, 1.0f);
      argb = (static_cast<uint32_t>(a * 255.0f) << 24) |
             (static_cast<uint32_t>(r * 255.0f) << 16) |
             (static_cast<uint32_t>(g * 255.0f) << 8) | static_cast<uint32_t>(b * 255.0f);
    }
    backend.cmd_ring().Push(CmdOp::kDevClearF, CmdDevClearF{flags, argb, z, stencil});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ClearFLocked(device_addr, flags, rect_addr, color_addr, z, stencil);
}

void NativeD3DDevice::ClearFLocked(uint32_t device_addr, uint32_t flags, uint32_t /*rect_addr*/,
                                   uint32_t color_addr, float z, uint32_t stencil) {
  uint32_t argb = 0;
  if (color_addr && guest_base_) {
    float r = std::clamp(ReadBEFloat(guest_base_, color_addr + 0), 0.0f, 1.0f);
    float g = std::clamp(ReadBEFloat(guest_base_, color_addr + 4), 0.0f, 1.0f);
    float b = std::clamp(ReadBEFloat(guest_base_, color_addr + 8), 0.0f, 1.0f);
    float a = std::clamp(ReadBEFloat(guest_base_, color_addr + 12), 0.0f, 1.0f);
    argb = (static_cast<uint32_t>(a * 255.0f) << 24) | (static_cast<uint32_t>(r * 255.0f) << 16) |
           (static_cast<uint32_t>(g * 255.0f) << 8) | static_cast<uint32_t>(b * 255.0f);
  }
  ClearLocked(device_addr, 0, 0, flags, argb, z, stencil);
}

static uint64_t SafePhys3PointHash(uint32_t phys_addr, const uint8_t* ptr, uint32_t len) {
  if (!ptr || len == 0) return 0;
  const uint32_t po = phys_addr & 0x1FFFFFFFu;
  if (po >= 0x20000000u) return 0;
  const uint32_t safe_len = std::min<uint32_t>(len, 0x20000000u - po);
  if (safe_len == 0) return 0;
  uint64_t h = XXH3_64bits(ptr, std::min<uint32_t>(safe_len, 64u));
  if (safe_len > 128u) {
    const uint32_t mid = safe_len / 2u;
    h ^= XXH3_64bits(ptr + mid, std::min<uint32_t>(safe_len - mid, 64u)) * 0x9E3779B97F4A7C15ull;
    const uint32_t tail = safe_len - 64u;
    h ^= XXH3_64bits(ptr + tail, 64u) * 0xBF58476D1CE4E5B9ull;
  }
  return h;
}

static uint64_t SafePhysSliceHash(uint32_t phys_addr, const uint8_t* ptr, uint32_t len) {
  if (!ptr || len == 0) return 0;
  const uint32_t po = phys_addr & 0x1FFFFFFFu;
  if (po >= 0x20000000u) return 0;
  const uint32_t safe_len = std::min<uint32_t>(len, 0x20000000u - po);
  if (safe_len == 0) return 0;
  if (safe_len <= 16384u) return XXH3_64bits(ptr, safe_len);
  // Sample 16 evenly-spaced 64-byte windows (1 KB total) plus tail for fast, low-collision checks.
  uint64_t h = XXH3_64bits(ptr, 64u);
  const uint32_t max_off = safe_len - 64u;
  for (uint32_t i = 1; i < 16u; ++i) {
    const uint32_t off = static_cast<uint32_t>((static_cast<uint64_t>(max_off) * i) / 15u);
    h = (h * 0x9E3779B97F4A7C15ull) ^ XXH3_64bits(ptr + off, 64u);
  }
  return h ^ (static_cast<uint64_t>(safe_len) * 0xBF58476D1CE4E5B9ull);
}

bool NativeD3DDevice::AllocateStaticBuffer(ReplayCmdList* cmd, uint32_t alloc_bytes,
                                           ID3D12Resource* src_upload_buf, uint64_t src_upload_off,
                                           uint32_t copy_bytes, ComPtr<ID3D12Resource>& out_owned,
                                           D3D12_GPU_VIRTUAL_ADDRESS& out_gpu_addr) {
  auto& backend = D3D12Backend::Instance();
  constexpr uint32_t kArenaMaxSuballoc = 4u * 1024u * 1024u;
  constexpr uint32_t kArenaChunkBytes = 32u * 1024u * 1024u;
  if (alloc_bytes <= kArenaMaxSuballoc) {
    const uint32_t aligned_sz = (alloc_bytes + 255u) & ~255u;
    StaticBufferArena* arena = nullptr;
    if (!static_buffer_arenas_.empty()) {
      auto& back = static_buffer_arenas_.back();
      if (back.capacity - back.cursor >= aligned_sz) {
        arena = &back;
      }
    }
    bool new_arena = false;
    if (!arena) {
      D3D12_HEAP_PROPERTIES hp{};
      hp.Type = D3D12_HEAP_TYPE_DEFAULT;
      D3D12_RESOURCE_DESC rd{};
      rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      rd.Width = kArenaChunkBytes;
      rd.Height = 1;
      rd.DepthOrArraySize = 1;
      rd.MipLevels = 1;
      rd.SampleDesc.Count = 1;
      rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      ComPtr<ID3D12Resource> res;
      if (FAILED(backend.device()->CreateCommittedResource(
              &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
              IID_PPV_ARGS(&res)))) {
        return false;
      }
      StaticBufferArena a;
      a.gpu_base = res->GetGPUVirtualAddress();
      a.resource = std::move(res);
      a.capacity = kArenaChunkBytes;
      a.cursor = 0;
      static_buffer_arenas_.push_back(std::move(a));
      arena = &static_buffer_arenas_.back();
      new_arena = true;
    }
    const uint32_t off = arena->cursor;
    arena->cursor += aligned_sz;
    // Record copy on the preamble upload command list so all arena copies share one batched
    // COPY_DEST -> GENERIC_READ barrier per frame instead of 2 barriers per suballocation.
    (void)cmd;
    backend.RecordArenaUpload(arena->resource.Get(), off, src_upload_buf, src_upload_off, copy_bytes,
                              new_arena);
    if (out_owned) backend.TrackFrameResource(std::move(out_owned));
    out_gpu_addr = arena->gpu_base + off;
    return true;
  }

  D3D12_HEAP_PROPERTIES hp{};
  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
  D3D12_RESOURCE_DESC rd{};
  rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  rd.Width = (alloc_bytes + 4095u) & ~4095u;
  rd.Height = 1;
  rd.DepthOrArraySize = 1;
  rd.MipLevels = 1;
  rd.SampleDesc.Count = 1;
  rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  ComPtr<ID3D12Resource> new_res;
  if (FAILED(backend.device()->CreateCommittedResource(
          &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
          IID_PPV_ARGS(&new_res)))) {
    return false;
  }
  backend.RecordArenaUpload(new_res.Get(), 0, src_upload_buf, src_upload_off, copy_bytes, true);
  if (out_owned) backend.TrackFrameResource(std::move(out_owned));
  out_owned = std::move(new_res);
  out_gpu_addr = out_owned->GetGPUVirtualAddress();
  return true;
}

void NativeD3DDevice::BindProgrammableVFetch(ReplayCmdList* cmd,
                                             const CompiledShader& vs,
                                             const GuestVertexDecl* decl,
                                             uint32_t min_vtx_span,
                                             D3D12_GPU_VIRTUAL_ADDRESS override_s0_gpu,
                                             uint32_t override_s0_bytes,
                                             uint32_t override_s0_stride,
                                             uint32_t first_vtx) {
  ++stat_vf_draws_;
  auto& backend = D3D12Backend::Instance();
  if (frame_vfetch_vb_frame_ != stat_swaps_) {
    frame_vfetch_vb_frame_ = stat_swaps_;
    ResetFrameVFetchTable();
    // Drain retired arena-backed vfetch slices once their in-flight GPU frames have completed.
    if (!retired_vfetch_slices_.empty()) {
      for (size_t ri = 0; ri < retired_vfetch_slices_.size();) {
        if (stat_swaps_ >=
            retired_vfetch_slices_[ri].retire_frame + D3D12Backend::kFrameCount + 1ull) {
          if (free_vfetch_slices_.size() < 1024u) {
            free_vfetch_slices_.push_back(retired_vfetch_slices_[ri]);
          }
          retired_vfetch_slices_[ri] = retired_vfetch_slices_.back();
          retired_vfetch_slices_.pop_back();
        } else {
          ++ri;
        }
      }
    }
    if ((vfetch_slice_cache_.size() > 8192u ||
         stat_vfetch_slice_static_bytes_ >= 160ull * 1024ull * 1024ull) &&
        vfetch_slice_last_prune_frame_ != stat_swaps_) {
      vfetch_slice_last_prune_frame_ = stat_swaps_;
      const size_t nslots = vfetch_slice_cache_.table.size();
      if (nslots > 0u) {
        if (vfetch_slice_prune_cursor_ >= nslots) vfetch_slice_prune_cursor_ = 0u;
        size_t scanned = 0u;
        size_t erased = 0u;
        const size_t max_scan = std::min<size_t>(nslots, 512u);
        size_t idx = vfetch_slice_prune_cursor_;
        while (scanned < max_scan && erased < 64u) {
          const auto slot = vfetch_slice_cache_.table[idx];
          if (slot.idx_plus_1 != 0u) {
            auto& e = vfetch_slice_cache_.pool[slot.idx_plus_1 - 1u];
            const bool prune_dyn = (!e.static_gpu_addr && stat_swaps_ > e.last_seen_frame + 120ull);
            const bool prune_promo = (e.static_gpu_addr && stat_swaps_ > e.last_seen_frame + 600ull);
            if (prune_dyn || prune_promo) {
              const uint32_t ek = slot.key;
              if (e.static_gpu_addr) {
                const uint32_t acap = e.arena_capacity ? e.arena_capacity : e.capacity;
                stat_vfetch_slice_static_bytes_ -=
                    std::min<uint64_t>(stat_vfetch_slice_static_bytes_, acap);
                if (e.resource) {
                  backend.TrackFrameResource(std::move(e.resource));
                } else {
                  for (const auto& a : static_buffer_arenas_) {
                    if (e.static_gpu_addr >= a.gpu_base &&
                        e.static_gpu_addr < a.gpu_base + a.capacity) {
                      retired_vfetch_slices_.push_back(
                          {stat_swaps_, a.resource.Get(), e.static_gpu_addr - a.gpu_base,
                           e.static_gpu_addr, e.arena_capacity ? e.arena_capacity : e.capacity});
                      break;
                    }
                  }
                }
              }
              auto& hs = hot_vf_slice_cache_[HotVfSliceIndex(ek)];
              if (hs.idx_plus_1 == slot.idx_plus_1 || hs.key == ek) {
                hs.key = 0;
                hs.idx_plus_1 = 0;
              }
              vfetch_slice_cache_.EraseAtTableSlot(idx);
              ++erased;
              continue;  // backward-shift may have moved a new entry into idx
            }
          }
          idx = (idx + 1u) & (nslots - 1u);
          ++scanned;
        }
        vfetch_slice_prune_cursor_ = idx;
      }
    }
  }
  const CachedVFetchMapping* map_ptr = nullptr;
  if (decl && !vs.vfetch_slots.empty()) {
    if (last_vf_map_ptr_ && last_vf_map_vs_ == vs.hash && last_vf_map_decl_ == decl->hash) {
      map_ptr = last_vf_map_ptr_;
    } else {
      const uint64_t mkey =
          (vs.hash * 0x9E3779B97F4A7C15ull) ^ (decl->hash * 0xBF58476D1CE4E5B9ull);
      auto mit = vfetch_map_cache_.find(mkey);
      if (mit == vfetch_map_cache_.end() || mit->second.vs_hash != vs.hash ||
          mit->second.decl_hash != decl->hash) {
        CachedVFetchMapping built{};
        built.vs_hash = vs.hash;
        built.decl_hash = decl->hash;
        built.count = static_cast<uint8_t>(std::min<size_t>(vs.vfetch_slots.size(), 16u));
        for (size_t si = 0; si < built.count; ++si) {
          const auto& slot = vs.vfetch_slots[si];
          for (const auto& e : decl->elements) {
            if (e.usage == slot.usage && e.usage_index == slot.usage_index) {
              if (e.stream >= 4u) {
                static bool s_logged_hi_stream = false;
                if (!s_logged_hi_stream) {
                  s_logged_hi_stream = true;
                  REXLOG_WARN("NativeD3DDevice: prog vfetch VS {:016X} uses stream {} >= 4!",
                              vs.hash, e.stream);
                }
                break;
              }
              built.slots[si] = {1u, static_cast<uint8_t>(e.stream),
                                 static_cast<uint16_t>(e.type), static_cast<uint32_t>(e.offset)};
              break;
            }
          }
        }
        mit = vfetch_map_cache_.insert_or_assign(mkey, built).first;
      }
      map_ptr = &mit->second;
      last_vf_map_vs_ = vs.hash;
      last_vf_map_decl_ = decl->hash;
      last_vf_map_ptr_ = map_ptr;
    }
  }
  bool used_stream[4] = {true, true, true, true};
  uint32_t stream_vtx_span[4] = {min_vtx_span, min_vtx_span, min_vtx_span, min_vtx_span};
  uint32_t stream_first_vtx[4] = {0u, 0u, 0u, 0u};
  if (map_ptr) {
    used_stream[0] = used_stream[1] = used_stream[2] = used_stream[3] = false;
    for (uint32_t si = 0; si < map_ptr->count; ++si) {
      const auto& ms = map_ptr->slots[si];
      if (ms.valid && ms.stream < 4u) used_stream[ms.stream] = true;
    }
    if (!vs.vfetch_bounds.empty() && min_vtx_span > 0u) {
      auto ReadVsConstFloat = [&](uint32_t reg, uint32_t comp) -> float {
        if (reg >= 256u || comp >= 4u) return 0.0f;
        if (worker_cdev_active_ && !VerifyCbDirtyEnabled()) {
          float v = 0.0f;
          std::memcpy(&v, vs_shadow_le_ + reg * 16u + comp * 4u, 4);
          return v;
        }
        if (const uint8_t* dp = ActiveCDevicePtr()) {
          uint32_t raw = 0;
          std::memcpy(&raw, dp + CDeviceOffset::kVsConstants + reg * 16u + comp * 4u, 4);
          raw = BSwap32(raw);
          float v = 0.0f;
          std::memcpy(&v, &raw, 4);
          return v;
        }
        return vs_const_f_[reg * 4u + comp];
      };
      uint32_t max_span[4]{};
      uint32_t min_start[4] = {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX};
      for (uint32_t si = 0; si < map_ptr->count; ++si) {
        const auto& ms = map_ptr->slots[si];
        if (!ms.valid || ms.stream >= 4u) continue;
        uint32_t eff_max = min_vtx_span;
        uint32_t eff_min = 0u;
        if (si < vs.vfetch_bounds.size()) {
          const auto& bd = vs.vfetch_bounds[si];
          if (bd.mode == 4u) {
            eff_max = min_vtx_span;
            eff_min = first_vtx;
          } else if (bd.mode == 1u || bd.mode == 2u) {
            const float scale =
                (bd.mode == 1u) ? bd.literal_scale : ReadVsConstFloat(bd.const_reg, bd.const_comp);
            if (std::isfinite(scale) && scale > 0.0f && scale <= 1.0f) {
              const double max_idx =
                  static_cast<double>(min_vtx_span - 1u) * static_cast<double>(scale);
              const uint32_t bound_span = static_cast<uint32_t>(std::floor(max_idx + 1e-3)) + 2u;
              eff_max = std::min(min_vtx_span, bound_span);
              const uint32_t lo = static_cast<uint32_t>(
                  std::floor(static_cast<double>(first_vtx) * static_cast<double>(scale)));
              eff_min = (lo > 1u) ? (lo - 1u) : 0u;
            }
          } else if (bd.mode == 3u) {
            const float a = (bd.bound_flags & 1u) ? bd.literal_scale
                                                  : ReadVsConstFloat(bd.const_reg, bd.const_comp);
            const float b = (bd.bound_flags & 2u) ? bd.literal_bias
                                                  : ReadVsConstFloat(bd.bias_reg, bd.bias_comp);
            if (std::isfinite(a) && std::isfinite(b) && a >= 0.0f && b >= 0.0f &&
                (a + b) >= 1.0f && (a + b) <= 65536.0f) {
              const uint32_t bound_span =
                  static_cast<uint32_t>(std::floor(static_cast<double>(a) + b + 1e-3)) + 2u;
              eff_max = std::min(min_vtx_span, bound_span);
            }
            eff_min = 0u;
          } else if (bd.mode == 5u) {
            const float vpr = ReadVsConstFloat(bd.const_reg, 3u);
            const float rcap = ReadVsConstFloat(bd.const_reg, 1u);
            if (std::isfinite(vpr) && std::isfinite(rcap) && vpr >= 1.0f && rcap >= 1.0f) {
              const uint32_t max_ribbon = static_cast<uint32_t>(std::floor(
                  (static_cast<double>(min_vtx_span - 1u) + 0.5) / static_cast<double>(vpr)));
              const double max_verts_d =
                  static_cast<double>(max_ribbon + 1u) * static_cast<double>(rcap);
              if (std::isfinite(max_verts_d) && max_verts_d >= 1.0 && max_verts_d <= 65536.0) {
                eff_max = std::max(min_vtx_span,
                                   static_cast<uint32_t>(std::ceil(max_verts_d)) + 2u);
              }
            }
            eff_min = 0u;
          }
        }
        if (eff_max > max_span[ms.stream]) max_span[ms.stream] = eff_max;
        if (eff_min < min_start[ms.stream]) min_start[ms.stream] = eff_min;
      }
      for (uint32_t s = 0; s < 4u; ++s) {
        if (used_stream[s]) {
          stream_vtx_span[s] = max_span[s];
          stream_first_vtx[s] = (min_start[s] == UINT32_MAX) ? 0u : min_start[s];
        }
      }
    }
  }
  auto LookupFrameVFetch = [&](uint32_t key) -> FrameVFetchVb* {
    constexpr uint32_t kMask = kFrameVFetchTableSize - 1u;
    const uint32_t start = (key * 2654435761u) >> 20;
    for (uint32_t p = 0; p < 16u; ++p) {
      auto& e = frame_vfetch_table_[(start + p) & kMask];
      if (e.gen != frame_vfetch_gen_) return nullptr;
      if (e.key == key) return &e;
    }
    return nullptr;
  };
  auto InsertFrameVFetch = [&](uint32_t key, D3D12_GPU_VIRTUAL_ADDRESS addr, uint32_t sz,
                               uint64_t sh, bool is_promoted, bool preserve_larger = false) {
    constexpr uint32_t kMask = kFrameVFetchTableSize - 1u;
    const uint32_t start = (key * 2654435761u) >> 20;
    for (uint32_t p = 0; p < 16u; ++p) {
      auto& e = frame_vfetch_table_[(start + p) & kMask];
      if (e.gen == frame_vfetch_gen_ && e.key == key) {
        if ((e.is_promoted && !is_promoted && e.bytes > sz) ||
            (preserve_larger && e.bytes > sz)) {
          return;
        }
        e = {key, frame_vfetch_gen_, addr, sz, sh, is_promoted};
        return;
      }
      if (e.gen != frame_vfetch_gen_) {
        e = {key, frame_vfetch_gen_, addr, sz, sh, is_promoted};
        return;
      }
    }
    frame_vfetch_table_[start & kMask] = {key, frame_vfetch_gen_, addr, sz, sh, is_promoted};
  };
  auto RetireStaticVFetchSlice = [&](VFetchSliceEntry& sl) {
    if (!sl.static_gpu_addr) return;
    const uint32_t acap = sl.arena_capacity ? sl.arena_capacity : sl.capacity;
    stat_vfetch_slice_static_bytes_ -=
        std::min<uint64_t>(stat_vfetch_slice_static_bytes_, acap);
    if (sl.resource) {
      backend.TrackFrameResource(std::move(sl.resource));
    } else {
      for (const auto& a : static_buffer_arenas_) {
        if (sl.static_gpu_addr >= a.gpu_base && sl.static_gpu_addr < a.gpu_base + a.capacity) {
          retired_vfetch_slices_.push_back(
              {stat_swaps_, a.resource.Get(), sl.static_gpu_addr - a.gpu_base, sl.static_gpu_addr,
               sl.arena_capacity ? sl.arena_capacity : sl.capacity});
          break;
        }
      }
    }
    sl.static_gpu_addr = 0;
    sl.arena_capacity = 0;
  };
  uint32_t stream_bytes[4]{};
  uint32_t stream_strides[4]{};
  uint32_t stream_base_bytes[4]{};
  for (uint32_t s = 0; s < 4; ++s) {
    stream_strides[s] = streams_[s].stride;
    if (s == 0 && override_s0_gpu != 0) {
      if (last_vf_srv_[0] != override_s0_gpu) {
        cmd->SetGraphicsRootShaderResourceView(8u, override_s0_gpu);
        last_vf_srv_[0] = override_s0_gpu;
      }
      stream_bytes[0] = override_s0_bytes;
      stream_strides[0] = override_s0_stride;
      continue;
    }
    if (!used_stream[s]) {
      if (last_vf_srv_[s] != dummy_zero_vb_addr_) {
        cmd->SetGraphicsRootShaderResourceView(8u + s, dummy_zero_vb_addr_);
        last_vf_srv_[s] = dummy_zero_vb_addr_;
      }
      continue;
    }
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = dummy_zero_vb_addr_;
    if (streams_[s].vb_addr && streams_[s].stride > 0) {
      const auto& ov = worker_vb_override_[s];
      uint32_t data_addr = 0;
      uint32_t total_vb_bytes = 0;
      bool known_virtual = false;
      const auto& vm = worker_vb_meta_[s];
      if (vm.valid) {
        data_addr = vm.data_addr;
        total_vb_bytes = vm.size_bytes;
        known_virtual = vm.is_virtual;
      } else if (!worker_cdev_active_) {
        if (const auto* vb = FindVertexBuffer(streams_[s].vb_addr)) {
          data_addr = vb->data_addr;
          total_vb_bytes = vb->size_bytes;
          known_virtual = true;
        }
        if (!known_virtual && guest_base_) {
          data_addr = ReadBE32(guest_base_, streams_[s].vb_addr + 24) & ~3u;
          total_vb_bytes = (ReadBE32(guest_base_, streams_[s].vb_addr + 28) & 0x00FFFFFFu) * 4u;
        }
      }
      const bool use_ov = (ov.ptr != nullptr);
      if (use_ov || data_addr) {
        const uint32_t off = streams_[s].offset;
        const uint32_t min_span_bytes = stream_vtx_span[s] * streams_[s].stride;
        bool is_virt_addr = false;
        uint32_t avail = 0u;
        const uint8_t* base_src = nullptr;
        const uint8_t* vb_src = nullptr;
        bool use_dynamic = false;
        if (use_ov) {
          known_virtual = ov.is_known_virtual;
          is_virt_addr = ov.is_known_virtual;
          avail = ov.bytes;
          vb_src = ov.ptr;
          use_dynamic = true;
        } else {
          is_virt_addr =
              known_virtual || (data_addr >= 0x20000000u && data_addr < 0xA0000000u);
          avail = (total_vb_bytes > off) ? (total_vb_bytes - off) : min_span_bytes;
          if (!is_virt_addr) {
            const uint32_t phys_off = (data_addr + off) & 0x1FFFFFFFu;
            avail = (phys_off < 0x20000000u) ? std::min(avail, 0x20000000u - phys_off) : 0u;
          }
          if (avail >= 4u) {
            base_src = GuestGpuPtr(guest_base_, phys_base_, data_addr, known_virtual);
            vb_src = base_src + off;
            use_dynamic = is_virt_addr;
          }
        }
        if (avail >= 4u) {
          if (!use_ov && !is_virt_addr) {
            // Cache by base `data_addr` (offset 0) so multiple meshes sharing one Xbox 360
            // physical VB pool reuse a single GPU buffer instead of cloning the pool per offset.
            const uint32_t base_phys = data_addr & 0x1FFFFFFFu;
            uint32_t base_bytes = std::max(total_vb_bytes, off + min_span_bytes);
            if (base_phys < 0x20000000u) {
              base_bytes = std::min(base_bytes, 0x20000000u - base_phys);
            } else {
              base_bytes = 0;
            }
            base_bytes = std::min(base_bytes, 16u * 1024u * 1024u) & ~3u;

            uint64_t vb_key = (static_cast<uint64_t>(data_addr) << 32) ^ 0x564645544348ull;
            vb_key = (vb_key ^ (vb_key >> 30)) * 0xBF58476D1CE4E5B9ull;
            vb_key = (vb_key ^ (vb_key >> 27)) * 0x94D049BB133111EBull;
            vb_key ^= (vb_key >> 31);
            auto& entry = *LookupStaticVb(vb_key);
            if (entry.is_dynamic) {
              use_dynamic = true;
            } else if (base_bytes >= off + 4u) {
              auto HashPhysPool = [&](uint32_t len) -> uint64_t {
                if (len <= 65536u) {
                  const uint32_t po = data_addr & 0x1FFFFFFFu;
                  const uint32_t safe_len =
                      (po < 0x20000000u) ? std::min<uint32_t>(len, 0x20000000u - po) : 0u;
                  return safe_len ? XXH3_64bits(base_src, safe_len) : 0ull;
                }
                return SafePhysSliceHash(data_addr, base_src, len);
              };
              // Check vfetch pools once per frame for the first 8 frames (and every draw on frame 0
              // for small <= 64 KB pools), then back off to every 16 frames if genuinely static.
              // On any mutation, immediately mark dynamic: previously a 2-strike rule with a
              // 16-frame check period made `stat_swaps_ <= last_changed_frame + 4` unreachable for
              // >64 KB pools, freezing dynamic particle rings (e.g. the 16 MB FX VB pool) and
              // causing smoke/FX strobing. Static sub-slices inside dynamic pools are re-promoted
              // to DEFAULT-heap VRAM by vfetch_slice_cache_.
              const bool is_small_pool = (base_bytes <= 65536u);
              const bool need_hash_check =
                  (is_small_pool && stat_swaps_ == entry.created_frame) ||
                  (entry.unchanged_frames < 8u && stat_swaps_ != entry.last_checked_frame) ||
                  (entry.last_checked_frame == UINT64_MAX) ||
                  (stat_swaps_ >= entry.last_checked_frame + 16ull);
              if (entry.gpu_addr && entry.capacity >= base_bytes && need_hash_check) {
                const uint64_t cur_h = HashPhysPool(entry.capacity);
                if (cur_h != entry.content_hash) {
                  entry.is_dynamic = true;
                  PublishDynamicPhysAddr(data_addr);
                  use_dynamic = true;
                } else if (entry.unchanged_frames < 8u) {
                  if (stat_swaps_ != entry.last_checked_frame) {
                    ++entry.unchanged_frames;
                    entry.last_checked_frame = stat_swaps_;
                  }
                } else {
                  entry.last_checked_frame = stat_swaps_ + ((data_addr >> 6) & 15u);
                }
              }
              if (!use_dynamic && (!entry.gpu_addr || entry.capacity < base_bytes)) {
                const bool skip_unreadable =
                    (!entry.gpu_addr && entry.last_checked_frame == stat_swaps_);
                if (!skip_unreadable) {
                  uint32_t alloc_bytes = base_bytes;
                  if (entry.gpu_addr != 0u) {
                    const uint32_t max_phys_cap =
                        std::min<uint32_t>(16u * 1024u * 1024u,
                                           (base_phys < 0x20000000u) ? (0x20000000u - base_phys) : 0u) &
                        ~3u;
                    const uint32_t doubled = static_cast<uint32_t>(std::min<uint64_t>(
                        static_cast<uint64_t>(entry.capacity) * 2ull, max_phys_cap)) & ~3u;
                    if (doubled > alloc_bytes && IsHostRangeReadable(base_src, doubled)) {
                      alloc_bytes = doubled;
                    }
                  }
                  if (IsHostRangeReadable(base_src, alloc_bytes)) {
                    const uint32_t stg_align = (alloc_bytes >= 64u) ? 32u : 16u;
                    auto stg = backend.AllocateUpload(alloc_bytes, stg_align, UploadTag::kVfStatic);
                    if (stg.cpu_ptr) {
                      CopySwap32(stg.cpu_ptr, base_src, alloc_bytes);
                      if (AllocateStaticBuffer(cmd, alloc_bytes, stg.buffer, stg.offset, alloc_bytes,
                                               entry.resource, entry.gpu_addr)) {
                        stat_vf_bytes_ += alloc_bytes;
                        if (entry.data_addr != data_addr) {
                          static_vb_keys_by_addr_[data_addr].push_back(vb_key);
                        }
                        entry.data_addr = data_addr;
                        entry.capacity = alloc_bytes;
                        entry.content_hash = HashPhysPool(alloc_bytes);
                        entry.created_frame = stat_swaps_;
                        entry.last_checked_frame = stat_swaps_;
                        entry.unchanged_frames = 0;
                      }
                    }
                  } else if (!entry.gpu_addr) {
                    entry.last_checked_frame = stat_swaps_;
                  }
                }
              }
              if (!use_dynamic && entry.gpu_addr && entry.capacity > off) {
                gpu_addr = entry.gpu_addr + off;
                stream_bytes[s] = entry.capacity - off;
              }
            }
          }
          if (use_dynamic) {
            uint32_t slice_vtx = stream_first_vtx[s];
            uint32_t slice_base_bytes = 0u;
            uint32_t dyn_avail = avail;
            const uint8_t* dyn_src = vb_src;
            if (use_ov) {
              if (slice_vtx >= ov.first_vtx) {
                const uint32_t rel_bytes = (slice_vtx - ov.first_vtx) * streams_[s].stride;
                if (rel_bytes < ov.bytes) {
                  dyn_src = ov.ptr + rel_bytes;
                  dyn_avail = ov.bytes - rel_bytes;
                  slice_base_bytes = slice_vtx * streams_[s].stride;
                } else {
                  dyn_avail = 0u;
                }
              } else {
                // Defensive fallback if Phase B snapshot started after the required lower bound.
                slice_vtx = 0u;
                slice_base_bytes = 0u;
                if (data_addr != 0u) {
                  base_src = GuestGpuPtr(guest_base_, phys_base_, data_addr, known_virtual);
                  dyn_src = base_src + off;
                  dyn_avail = (total_vb_bytes > off) ? (total_vb_bytes - off)
                                                     : (stream_vtx_span[s] * streams_[s].stride);
                  if (!is_virt_addr) {
                    const uint32_t phys_off = (data_addr + off) & 0x1FFFFFFFu;
                    dyn_avail = (phys_off < 0x20000000u)
                                    ? std::min(dyn_avail, 0x20000000u - phys_off)
                                    : 0u;
                  }
                } else {
                  dyn_avail = 0u;
                }
              }
            } else {
              slice_base_bytes = slice_vtx * streams_[s].stride;
              if (slice_base_bytes > 0u && dyn_avail > slice_base_bytes) {
                dyn_src += slice_base_bytes;
                dyn_avail -= slice_base_bytes;
              } else {
                slice_vtx = 0u;
                slice_base_bytes = 0u;
              }
            }
            const uint32_t slice_verts =
                (stream_vtx_span[s] > slice_vtx) ? (stream_vtx_span[s] - slice_vtx) : 1u;
            const uint32_t slice_span_bytes = slice_verts * streams_[s].stride;
            const uint32_t dyn_cap = std::max(slice_span_bytes, 4096u);
            const uint32_t bytes = std::min(dyn_avail, dyn_cap) & ~3u;
            if (bytes >= 4u &&
                (!is_virt_addr || known_virtual || IsHostRangeReadable(dyn_src, bytes))) {
              auto HashDynSlice = [&](uint32_t len) -> uint64_t {
                if (is_virt_addr) {
                  if (len <= 4096u) return XXH3_64bits(dyn_src, len);
                  uint64_t h = XXH3_64bits(dyn_src, std::min(len, 64u));
                  if (len > 128u) {
                    h ^= XXH3_64bits(dyn_src + len / 2u, 64u) * 0x9E3779B97F4A7C15ull;
                    h ^= XXH3_64bits(dyn_src + len - 64u, 64u) * 0xBF58476D1CE4E5B9ull;
                  }
                  return h;
                }
                return SafePhysSliceHash(data_addr + off + slice_base_bytes, dyn_src, len);
              };
              uint32_t memo_hash_len = 0;
              uint64_t memo_hash_val = 0;
              auto GetDynHash = [&](uint32_t len) -> uint64_t {
                if (memo_hash_len == len) return memo_hash_val;
                uint64_t h = HashDynSlice(len);
                memo_hash_len = len;
                memo_hash_val = h;
                return h;
              };
              const uint32_t fkey = data_addr + off + slice_base_bytes;
              FrameVFetchVb* fit = LookupFrameVFetch(fkey);
              if (fit && fit->bytes >= bytes &&
                  (fit->is_promoted ||
                   (fit->bytes <= dyn_avail && fit->sample_hash == GetDynHash(fit->bytes)))) {
                gpu_addr = fit->gpu_addr;
                stream_bytes[s] = fit->bytes;
                stream_base_bytes[s] = slice_base_bytes;
              } else if (!is_virt_addr && bytes <= 4u * 1024u * 1024u) {
                auto& hs = hot_vf_slice_cache_[HotVfSliceIndex(fkey)];
                uint32_t sl_idx_plus_1 = (hs.idx_plus_1 != 0u && hs.key == fkey) ? hs.idx_plus_1 : 0u;
                if (sl_idx_plus_1 == 0u) {
                  sl_idx_plus_1 = vfetch_slice_cache_.GetOrCreateIdxPlus1(fkey);
                  hs.key = fkey;
                  hs.idx_plus_1 = sl_idx_plus_1;
                }
                auto& sl = vfetch_slice_cache_.pool[sl_idx_plus_1 - 1u];
                const bool cap_covers = (sl.capacity >= bytes);
                const bool size_ok = (cap_covers && sl.capacity <= dyn_avail);
                const uint32_t check_bytes = size_ok ? sl.capacity : bytes;
                const uint64_t check_period = (sl.unchanged_frames < 8u)
                                                  ? 1ull
                                                  : ((sl.unchanged_frames < 32u) ? 4ull : 8ull);
                const bool promo_skip_hash =
                    cap_covers && sl.static_gpu_addr && sl.last_hash_check_frame != UINT64_MAX &&
                    stat_swaps_ < sl.last_hash_check_frame + check_period;
                if (promo_skip_hash) {
                  sl.last_seen_frame = stat_swaps_;
                  gpu_addr = sl.static_gpu_addr;
                  stream_bytes[s] = sl.capacity;
                  stream_base_bytes[s] = slice_base_bytes;
                  InsertFrameVFetch(fkey, sl.static_gpu_addr, sl.capacity, sl.content_hash, true);
                } else if (cap_covers && sl.capacity > dyn_avail) {
                  // Smaller Phase B snapshot of a larger tracked/promoted slice: upload just
                  // this draw's bytes without retiring, shrinking, or penalizing the larger entry.
                  const uint32_t up_align = (bytes >= 64u) ? 32u : 16u;
                  auto up = backend.AllocateUpload(bytes, up_align, UploadTag::kVfDyn);
                  if (up.cpu_ptr) {
                    CopySwap32(up.cpu_ptr, dyn_src, bytes);
                    stat_vf_bytes_ += bytes;
                    if (PerfLogEnabled()) {
                      ++g_stutter.frame_dyn_vf;
                      ++g_stutter.win_dyn_vf;
                    }
                    gpu_addr = up.gpu_addr;
                    stream_bytes[s] = bytes;
                    stream_base_bytes[s] = slice_base_bytes;
                    InsertFrameVFetch(fkey, up.gpu_addr, bytes, GetDynHash(bytes), false, true);
                  }
                } else {
                  const uint64_t cur_h = GetDynHash(check_bytes);
                  if (size_ok && sl.static_gpu_addr && cur_h == sl.content_hash) {
                    if (sl.last_seen_frame != stat_swaps_ && sl.unchanged_frames < 1000u) {
                      ++sl.unchanged_frames;
                    }
                    sl.last_seen_frame = stat_swaps_;
                    const uint64_t stagger = (sl.unchanged_frames < 8u)
                                                 ? 0ull
                                                 : ((fkey >> 4) &
                                                    ((sl.unchanged_frames < 32u) ? 3u : 7u));
                    sl.last_hash_check_frame = stat_swaps_ + stagger;
                    gpu_addr = sl.static_gpu_addr;
                    stream_bytes[s] = sl.capacity;
                    stream_base_bytes[s] = slice_base_bytes;
                    InsertFrameVFetch(fkey, sl.static_gpu_addr, sl.capacity, cur_h, true);
                  } else {
                    const bool matched_prev =
                        (sl.last_seen_frame != UINT64_MAX && size_ok && cur_h == sl.content_hash);
                    if (matched_prev) {
                      if (sl.last_seen_frame != stat_swaps_ && sl.unchanged_frames < 1000u) {
                        ++sl.unchanged_frames;
                      }
                    } else {
                      if (sl.last_seen_frame != UINT64_MAX && size_ok) {
                        // Content actually mutated (do not penalize pure size growth).
                        ++sl.changes;
                      }
                      if (sl.static_gpu_addr) {
                        RetireStaticVFetchSlice(sl);
                      }
                      uint32_t new_cap = bytes;
                      if (sl.changes == 0u && sl.last_seen_frame != UINT64_MAX &&
                          sl.capacity > 0u && bytes > sl.capacity) {
                        const uint32_t max_safe =
                            std::min<uint32_t>(dyn_avail, 4u * 1024u * 1024u) & ~3u;
                        const uint32_t doubled = static_cast<uint32_t>(std::min<uint64_t>(
                            static_cast<uint64_t>(sl.capacity) * 2ull, max_safe));
                        if (doubled > new_cap) new_cap = doubled & ~3u;
                      }
                      sl.capacity = new_cap;
                      sl.content_hash = GetDynHash(new_cap);
                      sl.unchanged_frames = 0;
                      sl.last_hash_check_frame = UINT64_MAX;
                    }
                    sl.last_seen_frame = stat_swaps_;

                    // Avoid uploading doubled padding for mutating dynamic slices; keep doubled
                    // uploads only for growing non-mutating slices (sl.changes == 0) to stop O(N^2).
                    const bool use_cap_up = (sl.changes == 0u) && (sl.capacity <= dyn_avail);
                    const uint32_t up_bytes = use_cap_up ? sl.capacity : bytes;
                    const uint32_t up_align = (up_bytes >= 64u) ? 32u : 16u;
                    auto up = backend.AllocateUpload(up_bytes, up_align, UploadTag::kVfDyn);
                    if (up.cpu_ptr) {
                      CopySwap32(up.cpu_ptr, dyn_src, up_bytes);
                      stat_vf_bytes_ += up_bytes;
                      if (PerfLogEnabled()) {
                        ++g_stutter.frame_dyn_vf;
                        ++g_stutter.win_dyn_vf;
                      }
                      gpu_addr = up.gpu_addr;
                      stream_bytes[s] = up_bytes;
                      stream_base_bytes[s] = slice_base_bytes;

                      // Progressive cooldown allows previously mutated slices that stabilize to
                      // re-promote to DEFAULT-heap VRAM while preventing thrashing.
                      constexpr uint64_t kMaxStaticSliceTotalBytes = 192ull * 1024ull * 1024ull;
                      const uint32_t needed_unchanged =
                          (sl.changes <= 1u) ? 4u : ((sl.changes == 2u) ? 16u : 60u);
                      bool promoted_now = false;
                      if (sl.unchanged_frames >= needed_unchanged &&
                          stat_vfetch_slice_static_bytes_ + up_bytes <= kMaxStaticSliceTotalBytes) {
                        D3D12_GPU_VIRTUAL_ADDRESS promoted_addr = 0;
                        bool reused = false;
                        // Reuse a matured retired arena slice (best fit <= 2x) to avoid VRAM creep.
                        size_t best_idx = SIZE_MAX;
                        uint32_t best_cap = UINT32_MAX;
                        for (size_t fi = 0; fi < free_vfetch_slices_.size(); ++fi) {
                          const auto& fr = free_vfetch_slices_[fi];
                          if (fr.arena_res && fr.capacity >= up_bytes &&
                              fr.capacity <= up_bytes * 2u && fr.capacity < best_cap) {
                            best_cap = fr.capacity;
                            best_idx = fi;
                          }
                        }
                        if (best_idx != SIZE_MAX) {
                          const auto fr = free_vfetch_slices_[best_idx];
                          free_vfetch_slices_[best_idx] = free_vfetch_slices_.back();
                          free_vfetch_slices_.pop_back();
                          backend.RecordArenaUpload(fr.arena_res, fr.arena_off, up.buffer,
                                                    up.offset, up_bytes, false);
                          promoted_addr = fr.gpu_addr;
                          sl.arena_capacity = fr.capacity;
                          reused = true;
                        } else if (AllocateStaticBuffer(cmd, up_bytes, up.buffer, up.offset,
                                                        up_bytes, sl.resource, promoted_addr)) {
                          sl.arena_capacity = (up_bytes + 255u) & ~255u;
                          reused = true;
                        }
                        if (reused && promoted_addr) {
                          sl.static_gpu_addr = promoted_addr;
                          sl.capacity = up_bytes;
                          sl.content_hash = GetDynHash(up_bytes);
                          sl.last_hash_check_frame = stat_swaps_;
                          stat_vfetch_slice_static_bytes_ += sl.arena_capacity;
                          gpu_addr = promoted_addr;
                          stream_bytes[s] = up_bytes;
                          promoted_now = true;
                        }
                      }
                      const uint64_t fhash = GetDynHash(stream_bytes[s]);
                      InsertFrameVFetch(fkey, gpu_addr, stream_bytes[s], fhash, promoted_now);
                    }
                  }
                }
              } else {
                const uint64_t sh = GetDynHash(bytes);
                const uint32_t up_align = (bytes >= 64u) ? 32u : 16u;
                auto up = backend.AllocateUpload(bytes, up_align, UploadTag::kVfDyn);
                if (up.cpu_ptr) {
                  CopySwap32(up.cpu_ptr, dyn_src, bytes);
                  stat_vf_bytes_ += bytes;
                  if (PerfLogEnabled()) {
                    ++g_stutter.frame_dyn_vf;
                    ++g_stutter.win_dyn_vf;
                  }
                  gpu_addr = up.gpu_addr;
                  stream_bytes[s] = bytes;
                  stream_base_bytes[s] = slice_base_bytes;
                  InsertFrameVFetch(fkey, up.gpu_addr, bytes, sh, false);
                }
              }
            }
          }
        }
      }
    }
    if (last_vf_srv_[s] != gpu_addr) {
      cmd->SetGraphicsRootShaderResourceView(8u + s, gpu_addr);
      last_vf_srv_[s] = gpu_addr;
    }
  }

  uint32_t vfetch_cb[68]{};
  if (map_ptr) {
    for (uint32_t si = 0; si < map_ptr->count; ++si) {
      const auto& ms = map_ptr->slots[si];
      if (!ms.valid) continue;
      vfetch_cb[si * 4 + 0] = ms.type;
      vfetch_cb[si * 4 + 1] = (static_cast<uint32_t>(ms.stream) & 0xFu) | (ms.offset << 4);
      vfetch_cb[si * 4 + 2] = stream_strides[ms.stream];
      vfetch_cb[si * 4 + 3] = stream_bytes[ms.stream];
    }
  }
  for (uint32_t s = 0; s < 4u; ++s) {
    vfetch_cb[64u + s] = stream_base_bytes[s];
  }
  D3D12_GPU_VIRTUAL_ADDRESS vf_gpu_addr = 0;
  {
    auto& last = vf_cb_ring_[last_vf_cb_slot_];
    if (last.frame == stat_swaps_ &&
        std::memcmp(vfetch_cb, last.raw.data(), sizeof(vfetch_cb)) == 0) {
      vf_gpu_addr = last.gpu_addr;
    } else {
      const uint64_t h = FastBytesHash64(vfetch_cb, sizeof(vfetch_cb));
      const uint32_t hb = static_cast<uint32_t>(h) & 127u;
      const uint8_t hint = vf_cb_ht_[hb];
      if (hint != 0u) {
        const uint32_t k = hint - 1u;
        auto& s = vf_cb_ring_[k];
        if (s.frame == stat_swaps_ && s.hash == h &&
            std::memcmp(vfetch_cb, s.raw.data(), sizeof(vfetch_cb)) == 0) {
          vf_gpu_addr = s.gpu_addr;
          last_vf_cb_slot_ = k;
        }
      }
      if (!vf_gpu_addr) {
        for (uint32_t p = 1u; p < 8u; ++p) {
          const uint8_t h2 = vf_cb_ht_[(hb + p) & 127u];
          if (h2 == 0u) break;
          const uint32_t k = h2 - 1u;
          auto& s = vf_cb_ring_[k];
          if (s.frame == stat_swaps_ && s.hash == h &&
              std::memcmp(vfetch_cb, s.raw.data(), sizeof(vfetch_cb)) == 0) {
            vf_gpu_addr = s.gpu_addr;
            last_vf_cb_slot_ = k;
            break;
          }
        }
      }
      if (!vf_gpu_addr) {
        auto vf_up = backend.AllocateUpload(sizeof(vfetch_cb), 256);
        if (vf_up.cpu_ptr) {
          const uint32_t idx = vf_cb_cursor_++ & (kVfCbRingSlots - 1u);
          auto& dst = vf_cb_ring_[idx];
          std::memcpy(vf_up.cpu_ptr, vfetch_cb, sizeof(vfetch_cb));
          std::memcpy(dst.raw.data(), vfetch_cb, sizeof(vfetch_cb));
          dst.frame = stat_swaps_;
          dst.hash = h;
          dst.gpu_addr = vf_up.gpu_addr;
          vf_gpu_addr = vf_up.gpu_addr;
          last_vf_cb_slot_ = idx;
          vf_cb_ht_[hb] = static_cast<uint8_t>(idx + 1u);
        }
      }
    }
  }
  if (vf_gpu_addr && last_vf_cb_ != vf_gpu_addr) {
    cmd->SetGraphicsRootConstantBufferView(7u, vf_gpu_addr);
    last_vf_cb_ = vf_gpu_addr;
  }
}

void NativeD3DDevice::DrawVertices(uint32_t device_addr, uint32_t prim_type,
                                   uint32_t start_vertex, uint32_t vertex_count) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    SnapshotGuestDrawVertices(device_addr, prim_type, start_vertex, vertex_count);
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  DrawVerticesLocked(device_addr, prim_type, start_vertex, vertex_count);
}

void NativeD3DDevice::DrawVerticesLocked(uint32_t device_addr, uint32_t prim_type,
                                         uint32_t start_vertex, uint32_t vertex_count) {
  OpGuard og(last_op_, in_op_, "DrawVertices");
  if (vertex_count == 0 || !guest_base_) return;
  if (!PrepareDrawPipeline(device_addr, prim_type)) return;

  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();

  // Reuse decl & VS already resolved by PrepareDrawPipeline
  const GuestVertexDecl* decl = last_prepared_decl_;
  const GuestShader* vs_sh_vf = last_prepared_vs_;
  const bool prog_vfetch = (vs_sh_vf && vs_sh_vf->compiled && vs_sh_vf->compiled->uses_programmable_vfetch);

  const bool rprof_on = backend.gpu_prof_enabled();
  const uint64_t rp_dv_vb0 = rprof_on ? RprofNow() : 0ull;
  if (prog_vfetch) {
    BindProgrammableVFetch(cmd, *vs_sh_vf->compiled, decl, start_vertex + vertex_count, 0, 0, 0,
                           start_vertex);
    if (rp_dv_vb0) g_rprof.vb += (RprofNow() - rp_dv_vb0);
  } else {
    const uint8_t stream_mask = decl ? decl->used_stream_mask : 0xFu;
    for (uint32_t s = 0; s < 4; ++s) {
    if (!(stream_mask & (1u << s)) || !streams_[s].vb_addr || streams_[s].stride == 0) continue;
    const uint8_t* slice_src = nullptr;
    const auto& ov = worker_vb_override_[s];
    if (ov.ptr != nullptr) {
      const uint32_t need_bytes = vertex_count * streams_[s].stride;
      if (ov.first_vtx > 0u) {
        if (ov.bytes < need_bytes) continue;
        slice_src = ov.ptr;
      } else {
        const size_t start_off = static_cast<size_t>(start_vertex) * streams_[s].stride;
        if (ov.bytes < start_off + need_bytes) continue;
        slice_src = ov.ptr + start_off;
      }
    } else {
      uint32_t data_addr = 0;
      bool known_virtual = false;
      const auto& vm = worker_vb_meta_[s];
      if (vm.valid) {
        data_addr = vm.data_addr;
        known_virtual = vm.is_virtual;
      } else if (!worker_cdev_active_) {
        if (const auto* vb = FindVertexBuffer(streams_[s].vb_addr)) {
          data_addr = vb->data_addr;
          known_virtual = true;
        } else {
          data_addr = ReadBE32(guest_base_, streams_[s].vb_addr + 24) & ~3u;
        }
      }
      if (!data_addr) continue;
      const uint8_t* vb_src =
          GuestGpuPtr(guest_base_, phys_base_, data_addr, known_virtual) + streams_[s].offset;
      // Only upload the active [start_vertex .. start_vertex + vertex_count) slice instead of
      // copying 0..start_vertex-1 dead ring-buffer vertices on every draw (was ~13.3% total CPU
      // and hundreds of MB/frame of upload overflow chunks during city traversal!).
      slice_src = vb_src + static_cast<size_t>(start_vertex) * streams_[s].stride;
    }
    if (s == 0 && decl && decl->has_int_elements) {
      const uint32_t bytes = vertex_count * decl->expanded_stride;
      auto up = backend.AllocateUpload(bytes, 16);
      if (!up.cpu_ptr) continue;
      vb_expand_scratch_.resize(bytes);
      ExpandAndSwapVertices(vb_expand_scratch_.data(), slice_src, vertex_count, streams_[s].stride,
                            *decl);
      std::memcpy(up.cpu_ptr, vb_expand_scratch_.data(), bytes);
      D3D12_VERTEX_BUFFER_VIEW vbv{up.gpu_addr, bytes, decl->expanded_stride};
      BindVbvIfChanged(cmd, s, vbv);
    } else {
      const uint32_t bytes = vertex_count * streams_[s].stride;
      auto up = backend.AllocateUpload(bytes, 16);
      if (!up.cpu_ptr) continue;
      CopySwap32(up.cpu_ptr, slice_src, bytes);
      D3D12_VERTEX_BUFFER_VIEW vbv{up.gpu_addr, bytes, streams_[s].stride};
      BindVbvIfChanged(cmd, s, vbv);
    }
    }
    if (rp_dv_vb0) g_rprof.vb_ff += (RprofNow() - rp_dv_vb0);
  }

  const uint64_t rp_dv_dw0 = rprof_on ? RprofNow() : 0ull;
  const uint32_t draw_start = prog_vfetch ? start_vertex : 0u;
  if (prim_type == D3DPT_TRIANGLEFAN && vertex_count >= 3) {
    const uint32_t out_idx = (vertex_count - 2) * 3;
    constexpr uint32_t kStaticFanCapVerts = 4096u;
    if (draw_start <= static_cast<uint32_t>(INT32_MAX) && vertex_count <= kStaticFanCapVerts) {
      if (!static_fan_ib_addr_) {
        const uint32_t fan_bytes = (kStaticFanCapVerts - 2u) * 3u * 4u;
        auto stg = backend.AllocateUpload(fan_bytes, 32u, UploadTag::kIb);
        if (stg.cpu_ptr) {
          auto* d = static_cast<uint32_t*>(stg.cpu_ptr);
          for (uint32_t i = 0; i < kStaticFanCapVerts - 2u; ++i) {
            d[i * 3 + 0] = 0u;
            d[i * 3 + 1] = i + 1u;
            d[i * 3 + 2] = i + 2u;
          }
          if (AllocateStaticBuffer(cmd, fan_bytes, stg.buffer, stg.offset, fan_bytes,
                                   static_fan_ib_res_, static_fan_ib_addr_)) {
            static_fan_ib_bytes_ = fan_bytes;
            static_fan_ib_cap_verts_ = kStaticFanCapVerts;
          }
        }
      }
      if (static_fan_ib_addr_ && vertex_count <= static_fan_ib_cap_verts_) {
        D3D12_INDEX_BUFFER_VIEW ibv{static_fan_ib_addr_, static_fan_ib_bytes_,
                                    DXGI_FORMAT_R32_UINT};
        BindIbvIfChanged(cmd, ibv);
        cmd->DrawIndexedInstanced(out_idx, 1, 0, static_cast<INT>(draw_start), 0);
        if (rp_dv_dw0) g_rprof.draw += (RprofNow() - rp_dv_dw0);
        return;
      }
    }
    auto ib_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!ib_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(ib_up.cpu_ptr);
    for (uint32_t i = 0; i < vertex_count - 2; ++i) {
      d[i * 3 + 0] = draw_start;
      d[i * 3 + 1] = draw_start + i + 1;
      d[i * 3 + 2] = draw_start + i + 2;
    }
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, 0, 0);
    if (rp_dv_dw0) g_rprof.draw += (RprofNow() - rp_dv_dw0);
    return;
  } else if (prim_type == D3DPT_QUADLIST && vertex_count >= 4) {
    const uint32_t quads = vertex_count / 4;
    const uint32_t out_idx = quads * 6;
    constexpr uint32_t kStaticQuadCap = 16380u;
    if (draw_start <= static_cast<uint32_t>(INT32_MAX) && quads <= kStaticQuadCap) {
      if (!static_quad_ib_addr_) {
        const uint32_t quad_bytes = kStaticQuadCap * 6u * 2u;
        auto stg = backend.AllocateUpload(quad_bytes, 32u, UploadTag::kIb);
        if (stg.cpu_ptr) {
          auto* d = static_cast<uint16_t*>(stg.cpu_ptr);
          for (uint32_t q = 0; q < kStaticQuadCap; ++q) {
            const uint16_t b = static_cast<uint16_t>(q * 4u);
            d[q * 6u + 0] = static_cast<uint16_t>(b + 0u);
            d[q * 6u + 1] = static_cast<uint16_t>(b + 1u);
            d[q * 6u + 2] = static_cast<uint16_t>(b + 2u);
            d[q * 6u + 3] = static_cast<uint16_t>(b + 0u);
            d[q * 6u + 4] = static_cast<uint16_t>(b + 2u);
            d[q * 6u + 5] = static_cast<uint16_t>(b + 3u);
          }
          if (AllocateStaticBuffer(cmd, quad_bytes, stg.buffer, stg.offset, quad_bytes,
                                   static_quad_ib_res_, static_quad_ib_addr_)) {
            static_quad_ib_bytes_ = quad_bytes;
            static_quad_ib_cap_quads_ = kStaticQuadCap;
          }
        }
      }
      if (static_quad_ib_addr_ && quads <= static_quad_ib_cap_quads_) {
        D3D12_INDEX_BUFFER_VIEW ibv{static_quad_ib_addr_, static_quad_ib_bytes_,
                                    DXGI_FORMAT_R16_UINT};
        BindIbvIfChanged(cmd, ibv);
        cmd->DrawIndexedInstanced(out_idx, 1, 0, static_cast<INT>(draw_start), 0);
        if (rp_dv_dw0) g_rprof.draw += (RprofNow() - rp_dv_dw0);
        return;
      }
    }
    auto ib_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!ib_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(ib_up.cpu_ptr);
    for (uint32_t q = 0; q < quads; ++q) {
      uint32_t b = draw_start + q * 4;
      d[q * 6 + 0] = b + 0;
      d[q * 6 + 1] = b + 1;
      d[q * 6 + 2] = b + 2;
      d[q * 6 + 3] = b + 0;
      d[q * 6 + 4] = b + 2;
      d[q * 6 + 5] = b + 3;
    }
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, 0, 0);
    if (rp_dv_dw0) g_rprof.draw += (RprofNow() - rp_dv_dw0);
    return;
  }

  cmd->DrawInstanced(vertex_count, 1, draw_start, 0);
  if (rp_dv_dw0) g_rprof.draw += (RprofNow() - rp_dv_dw0);
}

void NativeD3DDevice::DrawIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                          int32_t base_vertex, uint32_t start_index,
                                          uint32_t index_count) {
  if (D3D12Backend::Instance().phase_b_enabled()) {
    SnapshotGuestDrawIndexedVertices(device_addr, prim_type, base_vertex, start_index, index_count);
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  DrawIndexedVerticesLocked(device_addr, prim_type, base_vertex, start_index, index_count);
}

void NativeD3DDevice::DrawIndexedVerticesLocked(uint32_t device_addr, uint32_t prim_type,
                                                int32_t base_vertex, uint32_t start_index,
                                                uint32_t index_count) {
  OpGuard og(last_op_, in_op_, "DrawIndexedVertices");
  if (index_count == 0 || !guest_base_) return;
  if (!worker_cdev_active_) {
    auto& custom_agent = crackdown2::custom_agent::CustomAgentRenderer::Instance();
    if (custom_agent.IsGuestDrawActive()) {
      uint32_t ca_owner = 0, ca_bid = 0, ca_pass = 0, ca_lv = 0, ca_tint = 0xFFFFFFFFu, ca_bones = 0;
      float ca_world[16]{};
      float ca_pal[crackdown2::custom_agent::kCanonicalBoneCount * 12]{};
      if (custom_agent.ConsumeGuestDrawOnce(ca_owner, ca_bid, ca_pass, ca_lv, ca_tint, ca_world,
                                            ca_pal, ca_bones)) {
        DrawCustomAgentLocked(ca_owner, ca_bid, ca_pass, ca_lv, ca_tint, ca_world, ca_pal,
                              ca_bones);
      }
      return;
    }
  }
  if (!worker_cdev_active_ && device_guest_addr_) {
    uint32_t live_ib = ReadBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kIndexBuffer);
    if (live_ib) index_buffer_ = live_ib;
  }
  if (!worker_ib_override_.ptr && !index_buffer_) return;
  if (!PrepareDrawPipeline(device_addr, prim_type)) return;

  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();
  const bool rprof_on = backend.gpu_prof_enabled();
  const uint64_t rp_ib0 = rprof_on ? RprofNow() : 0ull;

  uint32_t ib_data = 0;
  bool is_32 = false;
  bool ib_known_virtual = false;
  const bool have_ib_override = (worker_ib_override_.ptr != nullptr);
  const uint8_t* ib_src = nullptr;
  uint32_t start_idx_eff = start_index;
  if (have_ib_override) {
    is_32 = worker_ib_override_.is_32bit;
    ib_known_virtual = worker_ib_override_.is_known_virtual;
    ib_src = worker_ib_override_.ptr;
    start_idx_eff = 0u;
  } else {
    if (worker_ib_meta_.valid) {
      ib_data = worker_ib_meta_.data_addr;
      is_32 = worker_ib_meta_.is_32bit;
      ib_known_virtual = worker_ib_meta_.is_virtual;
    } else if (!worker_cdev_active_) {
      if (!index_buffers_.empty()) {
        if (const auto* ib = FindIndexBuffer(index_buffer_)) {
          ib_data = ib->data_addr;
          is_32 = ib->is_32bit;
          ib_known_virtual = true;
        }
      }
      if (!ib_known_virtual) {
        ib_data = ReadBE32(guest_base_, index_buffer_ + 24);
        is_32 = (ReadBE32(guest_base_, index_buffer_ + 0) & 0x04000000u) != 0;
      }
    }
    if (!ib_data) return;
    ib_src = GuestGpuPtr(guest_base_, phys_base_, ib_data, ib_known_virtual);
  }
  auto ReadSrcIdx = [&](uint32_t idx) -> uint32_t {
    if (is_32) {
      uint32_t raw = 0;
      std::memcpy(&raw, ib_src + idx * 4u, 4);
      return BSwap32(raw);
    }
    uint16_t raw = 0;
    std::memcpy(&raw, ib_src + idx * 2u, 2);
    return BSwap16(raw);
  };

  auto SafeSampleHash = [&](uint32_t phys_addr, const uint8_t* ptr, uint32_t len) -> uint64_t {
    const uint32_t phys_off = phys_addr & 0x1FFFFFFFu;
    const uint32_t max_avail = (phys_off < 0x20000000u) ? (0x20000000u - phys_off) : 0u;
    const uint32_t n = std::min<uint32_t>({len, 64u, max_avail});
    return n ? XXH3_64bits(ptr, n) : 0ull;
  };

  const uint32_t idx_size = is_32 ? 4u : 2u;
  const uint64_t ib_bytes64 = (static_cast<uint64_t>(start_idx_eff) + index_count) * idx_size;
  if (ib_bytes64 > 0x20000000ull) return;
  if (have_ib_override && ib_bytes64 > worker_ib_override_.bytes) return;
  const uint32_t ib_bytes = static_cast<uint32_t>(ib_bytes64);
  if (!have_ib_override && !ib_known_virtual &&
      ((static_cast<uint64_t>(ib_data & 0x1FFFFFFFu) + ib_bytes64) > 0x20000000ull)) {
    return;
  }
  bool use_dynamic_ib = have_ib_override || ib_known_virtual;
  CachedGpuBuffer* static_ib_entry = nullptr;
  if (!have_ib_override && !ib_known_virtual) {
    const uint64_t ib_key = (static_cast<uint64_t>(ib_data) << 1) | (is_32 ? 1ull : 0ull);
    auto& entry = *LookupStaticIb(ib_key);
    if (entry.is_dynamic) {
      use_dynamic_ib = true;
    } else {
      bool need_reupload = false;
      const uint64_t ib_period = (entry.last_changed_frame == UINT64_MAX) ? 16ull : 1ull;
      if (entry.gpu_addr && entry.capacity >= ib_bytes &&
          (entry.last_checked_frame == UINT64_MAX ||
           stat_swaps_ >= entry.last_checked_frame + ib_period)) {
        entry.last_checked_frame =
            stat_swaps_ + ((entry.last_changed_frame == UINT64_MAX) ? ((ib_data >> 6) & 15u) : 0ull);
        const uint32_t hlen = entry.hashed_src_bytes ? entry.hashed_src_bytes : entry.capacity;
        const uint64_t cur_h = SafePhys3PointHash(ib_data, ib_src, hlen);
        if (cur_h != entry.content_hash) {
          if (entry.last_changed_frame != UINT64_MAX && stat_swaps_ <= entry.last_changed_frame + 4) {
            entry.is_dynamic = true;
            PublishDynamicPhysAddr(ib_data);
            use_dynamic_ib = true;
          } else {
            entry.last_changed_frame = stat_swaps_;
            need_reupload = true;
          }
        }
      }
      if (!use_dynamic_ib && (!entry.gpu_addr || entry.capacity < ib_bytes || need_reupload)) {
        const uint32_t alloc_bytes = std::max(entry.capacity, ib_bytes);
        const uint32_t copy_bytes =
            ((ib_data & 0x1FFFFFFFu) + alloc_bytes <= 0x20000000u) ? alloc_bytes : ib_bytes;
        auto stg = backend.AllocateUpload(copy_bytes, (copy_bytes >= 64u) ? 32u : 16u, UploadTag::kIb);
        if (!stg.cpu_ptr) return;
        if (is_32) CopySwap32(stg.cpu_ptr, ib_src, copy_bytes);
        else CopySwap16(stg.cpu_ptr, ib_src, copy_bytes);
        if (!AllocateStaticBuffer(cmd, alloc_bytes, stg.buffer, stg.offset, copy_bytes,
                                  entry.resource, entry.gpu_addr)) {
          return;
        }
        if (entry.data_addr != ib_data) {
          static_ib_keys_by_addr_[ib_data].push_back(ib_key);
        }
        entry.data_addr = ib_data;
        entry.capacity = copy_bytes;
        entry.hashed_src_bytes = copy_bytes;
        entry.content_hash = SafePhys3PointHash(ib_data, ib_src, copy_bytes);
        entry.last_checked_frame = stat_swaps_;
        entry.max_vtx_cache.Clear();
      }
      if (!use_dynamic_ib) {
        static_ib_entry = &entry;
        D3D12_INDEX_BUFFER_VIEW ibv{entry.gpu_addr, entry.capacity,
                                    is_32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
        BindIbvIfChanged(cmd, ibv);
      }
    }
  }
  if (use_dynamic_ib) {
    if (backend.gpu_prof_enabled()) ++g_rprof.ib_dyn_up;
    const uint32_t dyn_ib_bytes = index_count * idx_size;
    auto ib_up = backend.AllocateUpload(dyn_ib_bytes, (dyn_ib_bytes >= 64u) ? 32u : 16u, UploadTag::kIb);
    if (!ib_up.cpu_ptr) return;
    const uint8_t* dyn_ib_src = ib_src + start_idx_eff * idx_size;
    if (is_32) CopySwap32(ib_up.cpu_ptr, dyn_ib_src, dyn_ib_bytes);
    else CopySwap16(ib_up.cpu_ptr, dyn_ib_src, dyn_ib_bytes);
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, dyn_ib_bytes,
                                is_32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
    BindIbvIfChanged(cmd, ibv);
  }

  // Lazily compute [min_vtx, max_vtx] referenced by this slice (cached per static IB slice)
  // so pooled static-VB draws skip max_vtx_cache lookups entirely.
  uint32_t min_vtx = 0;
  uint32_t max_vtx = 0;
  bool minmax_ready = false;
  uint32_t vtx_span = 0;
  int64_t first_vtx_i64 = 0;
  uint32_t first_vtx = 0;
  uint32_t dyn_vtx_count = 1u;
  auto EnsureMinMax = [&]() {
    if (minmax_ready) return;
    minmax_ready = true;
    min_vtx = UINT32_MAX;
    max_vtx = 0;
    bool have_minmax = false;
    const uint64_t slice_key = (static_cast<uint64_t>(start_idx_eff) << 32) | index_count;
    if (static_ib_entry) {
      uint64_t packed = 0;
      if (static_ib_entry->max_vtx_cache.Find(slice_key, packed)) {
        min_vtx = static_cast<uint32_t>(packed >> 32);
        max_vtx = static_cast<uint32_t>(packed & 0xFFFFFFFFu);
        have_minmax = true;
      }
    }
    if (!have_minmax) {
      const uint32_t cut_val = is_32 ? 0xFFFFFFFFu : 0xFFFFu;
      for (uint32_t i = start_idx_eff; i < start_idx_eff + index_count; ++i) {
        const uint32_t v = ReadSrcIdx(i);
        if (v != cut_val) {
          if (v < min_vtx) min_vtx = v;
          if (v > max_vtx) max_vtx = v;
        }
      }
      if (min_vtx == UINT32_MAX) min_vtx = 0;
      if (static_ib_entry) {
        const uint64_t packed = (static_cast<uint64_t>(min_vtx) << 32) | max_vtx;
        static_ib_entry->max_vtx_cache.Insert(slice_key, packed);
      }
    }
    vtx_span = static_cast<uint32_t>(
        std::max<int64_t>(0, static_cast<int64_t>(base_vertex) + max_vtx + 1));
    first_vtx_i64 = std::max<int64_t>(0, static_cast<int64_t>(base_vertex) + min_vtx);
    first_vtx = static_cast<uint32_t>(first_vtx_i64);
    dyn_vtx_count = (vtx_span > first_vtx) ? (vtx_span - first_vtx) : 1u;
  };

  // Reuse decl & VS already resolved by PrepareDrawPipeline
  const GuestVertexDecl* decl = last_prepared_decl_;
  const GuestShader* vs_sh_vf = last_prepared_vs_;
  const bool prog_vfetch = (vs_sh_vf && vs_sh_vf->compiled && vs_sh_vf->compiled->uses_programmable_vfetch);

  int32_t draw_base_vertex = base_vertex;
  const uint64_t rp_vb0 = rprof_on ? RprofNow() : 0ull;
  if (rprof_on) g_rprof.ib += (rp_vb0 - rp_ib0);
  if (prog_vfetch) {
    EnsureMinMax();
    BindProgrammableVFetch(cmd, *vs_sh_vf->compiled, decl, vtx_span, 0, 0, 0, first_vtx);
    if (rprof_on) g_rprof.vb += (RprofNow() - rp_vb0);
  } else {
    struct ResolvedStream {
      bool known_virtual = false;
      bool expand = false;
      bool use_dynamic_vb = false;
      uint32_t data_addr = 0;
      uint32_t out_stride = 0;
      uint32_t vb_off = 0;
      const uint8_t* vb_src = nullptr;
      CachedGpuBuffer* static_entry = nullptr;
      uint64_t vb_key = 0;
    } rstreams[4];
    uint32_t active_mask = 0u;
    const uint8_t stream_mask = decl ? decl->used_stream_mask : 0xFu;
    bool any_active = false;
    bool all_dynamic = true;
    for (uint32_t s = 0; s < 4; ++s) {
      if (!(stream_mask & (1u << s)) || !streams_[s].vb_addr || streams_[s].stride == 0) continue;
      const auto& ov = worker_vb_override_[s];
      if (ov.ptr != nullptr) {
        EnsureMinMax();
        const bool expand = (s == 0 && decl && decl->has_int_elements);
        const uint32_t out_stride = expand ? decl->expanded_stride : streams_[s].stride;
        const uint32_t expected_verts = (ov.first_vtx > 0u) ? dyn_vtx_count : vtx_span;
        if (static_cast<uint64_t>(expected_verts) * streams_[s].stride > ov.bytes) {
          if (s == 0) return;
          continue;
        }
        auto& rs = rstreams[s];
        rs.known_virtual = ov.is_known_virtual;
        rs.expand = expand;
        rs.use_dynamic_vb = true;
        rs.data_addr = 0;
        rs.out_stride = out_stride;
        rs.vb_off = 0;
        rs.vb_src = ov.ptr;
        rs.static_entry = nullptr;
        rs.vb_key = 0;
        active_mask |= (1u << s);
        any_active = true;
        continue;
      }
      uint32_t data_addr = 0;
      uint32_t total_vb_bytes = 0;
      bool known_virtual = false;
      const auto& vm = worker_vb_meta_[s];
      if (vm.valid) {
        data_addr = vm.data_addr;
        total_vb_bytes = vm.size_bytes;
        known_virtual = vm.is_virtual;
      } else if (!worker_cdev_active_) {
        if (const auto* vb = FindVertexBuffer(streams_[s].vb_addr)) {
          data_addr = vb->data_addr;
          total_vb_bytes = vb->size_bytes;
          known_virtual = true;
        }
        if (!known_virtual) {
          data_addr = ReadBE32(guest_base_, streams_[s].vb_addr + 24) & ~3u;
          total_vb_bytes = (ReadBE32(guest_base_, streams_[s].vb_addr + 28) & 0x00FFFFFFu) * 4u;
        }
      }
      if (!data_addr) continue;
      const uint32_t off = streams_[s].offset;
      const uint8_t* base_src = GuestGpuPtr(guest_base_, phys_base_, data_addr, known_virtual);
      const uint8_t* vb_src = base_src + off;
      const bool expand = (s == 0 && decl && decl->has_int_elements);
      const uint32_t out_stride = expand ? decl->expanded_stride : streams_[s].stride;
      auto& rs = rstreams[s];
      rs.known_virtual = known_virtual;
      rs.expand = expand;
      rs.data_addr = data_addr;
      rs.out_stride = out_stride;
      rs.vb_off = 0;
      rs.vb_src = vb_src;
      rs.static_entry = nullptr;
      rs.vb_key = 0;
      const bool is_virt_addr =
          known_virtual || (data_addr >= 0x20000000u && data_addr < 0xA0000000u);
      rs.use_dynamic_vb = is_virt_addr;
      bool stream_active = true;
      if (!is_virt_addr) {
        const uint32_t base_phys = data_addr & 0x1FFFFFFFu;
        const uint32_t max_phys_bytes = (base_phys < 0x20000000u) ? (0x20000000u - base_phys) : 0u;
        const uint32_t capped_pool_bytes =
            std::min<uint32_t>(std::min(total_vb_bytes, max_phys_bytes), 16u * 1024u * 1024u) & ~3u;
        const bool can_pool_shape =
            !expand && ((off & 3u) == 0u) && total_vb_bytes > 0u &&
            total_vb_bytes <= 16u * 1024u * 1024u && capped_pool_bytes >= 4u &&
            (off < capped_pool_bytes);
        CachedGpuBuffer* pooled_vb = nullptr;
        uint64_t pooled_key = 0;
        bool can_pool = false;
        if (can_pool_shape) {
          // Fast-path unchanged static VB pool per stream (skips SplitMix64 + cache lookup + check).
          const auto& lpv = last_pool_vb_[s];
          const bool is_small_pool_fast = (capped_pool_bytes <= 65536u);
          if (lpv.data_addr == data_addr && lpv.entry && !lpv.entry->is_dynamic &&
              lpv.entry->gpu_addr && lpv.entry->capacity >= capped_pool_bytes &&
              lpv.entry->unchanged_frames >= 8u && lpv.entry->last_checked_frame != UINT64_MAX &&
              stat_swaps_ < lpv.entry->last_checked_frame + 16ull &&
              !(is_small_pool_fast && stat_swaps_ == lpv.entry->created_frame)) {
            pooled_vb = lpv.entry;
            can_pool = true;
          } else {
            // Pool non-expanded physical VBs by base `data_addr` so meshes sharing an Xbox 360
            // physical VB pool upload once instead of cloning overlapping slices per offset.
            uint64_t vb_key = (static_cast<uint64_t>(data_addr) << 32) ^ 0x5354415449435642ull;
            vb_key = (vb_key ^ (vb_key >> 30)) * 0xBF58476D1CE4E5B9ull;
            vb_key = (vb_key ^ (vb_key >> 27)) * 0x94D049BB133111EBull;
            pooled_key = vb_key ^ (vb_key >> 31);
            pooled_vb = LookupStaticVb(pooled_key);
            if (pooled_vb->is_dynamic ||
                (pooled_vb->gpu_addr && pooled_vb->capacity >= capped_pool_bytes)) {
              can_pool = true;
            } else if (pooled_vb->gpu_addr || pooled_vb->last_checked_frame != stat_swaps_) {
              can_pool = IsHostRangeReadable(base_src, capped_pool_bytes);
              if (!can_pool && !pooled_vb->gpu_addr) {
                pooled_vb->last_checked_frame = stat_swaps_;
              }
            }
          }
        }
        if (can_pool) {
          rs.vb_key = pooled_key;
          CachedGpuBuffer* vb_ptr = pooled_vb;
          auto& entry = *vb_ptr;
          rs.static_entry = vb_ptr;
          rs.vb_off = off;
          if (!entry.is_dynamic && entry.gpu_addr && entry.capacity >= capped_pool_bytes) {
            last_pool_vb_[s] = {data_addr, entry.capacity, vb_ptr};
          }
          if (entry.is_dynamic) {
            rs.use_dynamic_vb = true;
            EnsureMinMax();
          } else {
            const bool is_small_pool = (capped_pool_bytes <= 65536u);
            const bool need_hash_check =
                (is_small_pool && stat_swaps_ == entry.created_frame) ||
                (entry.unchanged_frames < 8u && stat_swaps_ != entry.last_checked_frame) ||
                (entry.last_checked_frame == UINT64_MAX) ||
                (stat_swaps_ >= entry.last_checked_frame + 16ull);
            bool need_reupload = false;
            if (entry.gpu_addr && entry.capacity >= capped_pool_bytes && need_hash_check) {
              const uint64_t cur_h = SafePhysSliceHash(data_addr, base_src, entry.capacity);
              if (cur_h != entry.content_hash) {
                if (entry.last_changed_frame != UINT64_MAX &&
                    stat_swaps_ <= entry.last_changed_frame + 4) {
                  entry.is_dynamic = true;
                  PublishDynamicPhysAddr(data_addr);
                  rs.use_dynamic_vb = true;
                  EnsureMinMax();
                } else {
                  entry.last_changed_frame = stat_swaps_;
                  entry.unchanged_frames = 0;
                  need_reupload = true;
                }
              } else if (entry.unchanged_frames < 8u) {
                if (stat_swaps_ != entry.last_checked_frame) {
                  ++entry.unchanged_frames;
                  entry.last_checked_frame = stat_swaps_;
                }
              } else {
                entry.last_checked_frame = stat_swaps_ + ((data_addr >> 6) & 15u);
              }
            }
            if (!rs.use_dynamic_vb &&
                (!entry.gpu_addr || entry.capacity < capped_pool_bytes || need_reupload)) {
              auto stg = backend.AllocateUpload(
                  capped_pool_bytes, (capped_pool_bytes >= 64u) ? 32u : 16u, UploadTag::kVbStatic);
              if (!stg.cpu_ptr) {
                stream_active = false;
                continue;
              }
              CopySwap32(stg.cpu_ptr, base_src, capped_pool_bytes);
              if (!AllocateStaticBuffer(cmd, capped_pool_bytes, stg.buffer, stg.offset,
                                        capped_pool_bytes, entry.resource, entry.gpu_addr)) {
                stream_active = false;
                continue;
              }
              if (entry.data_addr != data_addr) {
                static_vb_keys_by_addr_[data_addr].push_back(rs.vb_key);
              }
              entry.data_addr = data_addr;
              entry.capacity = capped_pool_bytes;
              entry.hashed_src_bytes = capped_pool_bytes;
              entry.content_hash = SafePhysSliceHash(data_addr, base_src, capped_pool_bytes);
              entry.created_frame = stat_swaps_;
              entry.last_checked_frame = stat_swaps_;
              entry.unchanged_frames = 0;
            }
          }
        } else {
          EnsureMinMax();
          const uint64_t bytes64 = static_cast<uint64_t>(vtx_span) * out_stride;
          if (bytes64 == 0 || bytes64 > 32ull * 1024ull * 1024ull) {
            if (s == 0) return;
            continue;
          }
          const uint32_t bytes = static_cast<uint32_t>(bytes64);
          const uint64_t src_bytes64 = static_cast<uint64_t>(vtx_span) * streams_[s].stride;
          if ((static_cast<uint64_t>((data_addr + off) & 0x1FFFFFFFu) + src_bytes64) > 0x20000000ull) {
            if (s == 0) return;
            continue;
          }
          const uint32_t src_bytes = static_cast<uint32_t>(src_bytes64);
          uint64_t vb_key = (static_cast<uint64_t>(data_addr) << 32) | static_cast<uint64_t>(off);
          vb_key ^= (static_cast<uint64_t>(streams_[s].stride) << 48) ^ (expand ? decl->hash : 0ull);
          vb_key = (vb_key ^ (vb_key >> 30)) * 0xBF58476D1CE4E5B9ull;
          vb_key = (vb_key ^ (vb_key >> 27)) * 0x94D049BB133111EBull;
          rs.vb_key = vb_key ^ (vb_key >> 31);
          CachedGpuBuffer* vb_ptr = LookupStaticVb(rs.vb_key);
          auto& entry = *vb_ptr;
          rs.static_entry = vb_ptr;
          if (entry.is_dynamic) {
            rs.use_dynamic_vb = true;
          } else {
            const uint64_t vb_period = (entry.last_changed_frame == UINT64_MAX) ? 16ull : 1ull;
            bool need_reupload = false;
            if (entry.gpu_addr && entry.capacity >= bytes &&
                (entry.last_checked_frame == UINT64_MAX ||
                 stat_swaps_ >= entry.last_checked_frame + vb_period)) {
              entry.last_checked_frame =
                  stat_swaps_ + ((entry.last_changed_frame == UINT64_MAX) ? ((data_addr >> 6) & 15u) : 0ull);
              const uint32_t hlen = entry.hashed_src_bytes ? entry.hashed_src_bytes : src_bytes;
              const uint64_t cur_h = SafePhysSliceHash(data_addr + off, vb_src, hlen);
              if (cur_h != entry.content_hash) {
                if (entry.last_changed_frame != UINT64_MAX && stat_swaps_ <= entry.last_changed_frame + 4) {
                  entry.is_dynamic = true;
                  PublishDynamicPhysAddr(data_addr);
                  rs.use_dynamic_vb = true;
                } else {
                  entry.last_changed_frame = stat_swaps_;
                  need_reupload = true;
                }
              }
            }
            if (!rs.use_dynamic_vb && (!entry.gpu_addr || entry.capacity < bytes || need_reupload)) {
              // Avoid O(N^2) prefix re-expansion on growing off=0 sub-meshes (especially exp=1):
              // expand up to total_vb_bytes once when <= 16 MB, else grow geometrically 2x.
              uint32_t upload_verts = vtx_span;
              uint32_t upload_bytes = bytes;
              uint32_t upload_src_bytes = src_bytes;
              const uint32_t slice_phys = (data_addr + off) & 0x1FFFFFFFu;
              const uint32_t max_phys = (slice_phys < 0x20000000u) ? (0x20000000u - slice_phys) : 0u;
              constexpr uint64_t kMaxSliceAllocBytes = 16ull * 1024ull * 1024ull;
              constexpr uint64_t kMaxEagerExpandBytes = 1ull * 1024ull * 1024ull;
              if (expand) {
                uint32_t target_verts = vtx_span;
                if (total_vb_bytes > off) {
                  const uint32_t avail_src = std::min(total_vb_bytes - off, max_phys);
                  const uint32_t full_verts = avail_src / streams_[s].stride;
                  if (full_verts > target_verts &&
                      static_cast<uint64_t>(full_verts) * out_stride <= kMaxEagerExpandBytes &&
                      IsHostRangeReadable(vb_src, full_verts * streams_[s].stride)) {
                    target_verts = full_verts;
                  }
                }
                if (target_verts == vtx_span && entry.capacity > 0u && bytes > entry.capacity) {
                  const uint64_t doubled_bytes = std::min<uint64_t>(
                      static_cast<uint64_t>(entry.capacity) * 2ull, kMaxSliceAllocBytes);
                  const uint32_t doubled_verts =
                      std::max(vtx_span, static_cast<uint32_t>(doubled_bytes / out_stride));
                  const uint64_t doubled_src =
                      static_cast<uint64_t>(doubled_verts) * streams_[s].stride;
                  if (doubled_verts > target_verts && doubled_src <= max_phys &&
                      static_cast<uint64_t>(doubled_verts) * out_stride <= kMaxSliceAllocBytes &&
                      IsHostRangeReadable(vb_src, static_cast<uint32_t>(doubled_src))) {
                    target_verts = doubled_verts;
                  }
                }
                upload_verts = target_verts;
                upload_bytes = upload_verts * out_stride;
                upload_src_bytes = upload_verts * streams_[s].stride;
              } else if (entry.capacity > 0u && bytes > entry.capacity) {
                const uint64_t doubled_bytes = std::min<uint64_t>(
                    static_cast<uint64_t>(entry.capacity) * 2ull,
                    std::min<uint64_t>(kMaxSliceAllocBytes, max_phys));
                const uint32_t doubled_verts =
                    static_cast<uint32_t>(doubled_bytes / streams_[s].stride);
                if (doubled_verts > vtx_span &&
                    IsHostRangeReadable(vb_src, doubled_verts * streams_[s].stride)) {
                  upload_verts = doubled_verts;
                  upload_bytes = upload_verts * out_stride;
                  upload_src_bytes = upload_verts * streams_[s].stride;
                }
              }
              auto stg = backend.AllocateUpload(
                  upload_bytes, (upload_bytes >= 64u) ? 32u : 16u, UploadTag::kVbStatic);
              if (!stg.cpu_ptr) { stream_active = false; continue; }
              if (expand) {
                // Stage scalar vertex expansion in cacheable memory, then stream sequentially to WC.
                vb_expand_scratch_.resize(upload_bytes);
                ExpandAndSwapVertices(vb_expand_scratch_.data(), vb_src, upload_verts,
                                      streams_[s].stride, *decl);
                std::memcpy(stg.cpu_ptr, vb_expand_scratch_.data(), upload_bytes);
              } else {
                CopySwap32(stg.cpu_ptr, vb_src, upload_bytes);
              }
              if (!AllocateStaticBuffer(cmd, upload_bytes, stg.buffer, stg.offset, upload_bytes,
                                        entry.resource, entry.gpu_addr)) {
                stream_active = false;
                continue;
              }
              if (entry.data_addr != data_addr) {
                static_vb_keys_by_addr_[data_addr].push_back(rs.vb_key);
              }
              entry.data_addr = data_addr;
              entry.capacity = upload_bytes;
              entry.hashed_src_bytes = upload_src_bytes;
              entry.content_hash = SafePhysSliceHash(data_addr + off, vb_src, upload_src_bytes);
              entry.last_checked_frame = stat_swaps_;
            }
          }
        }
      } else {
        EnsureMinMax();
        const uint64_t bytes64 = static_cast<uint64_t>(vtx_span) * out_stride;
        if (bytes64 == 0 || bytes64 > 32ull * 1024ull * 1024ull) {
          if (s == 0) return;
          continue;
        }
        const uint64_t src_bytes64 = static_cast<uint64_t>(vtx_span) * streams_[s].stride;
        if (!known_virtual &&
            ((static_cast<uint64_t>((data_addr + off) & 0x1FFFFFFFu) + src_bytes64) > 0x20000000ull)) {
          if (s == 0) return;
          continue;
        }
      }
      if (stream_active) {
        active_mask |= (1u << s);
        any_active = true;
        if (!rs.use_dynamic_vb) all_dynamic = false;
      }
    }

    const bool slice_dyn = any_active && all_dynamic && (first_vtx > 0u) && (dyn_vtx_count < vtx_span);
    if (slice_dyn) {
      draw_base_vertex = static_cast<int32_t>(static_cast<int64_t>(base_vertex) - first_vtx_i64);
    }
    for (uint32_t s = 0; s < 4; ++s) {
      if (!(active_mask & (1u << s))) continue;
      const auto& rs = rstreams[s];
      if (!rs.use_dynamic_vb && rs.static_entry && rs.static_entry->gpu_addr &&
          rs.static_entry->capacity > rs.vb_off) {
        D3D12_VERTEX_BUFFER_VIEW vbv{rs.static_entry->gpu_addr + rs.vb_off,
                                     rs.static_entry->capacity - rs.vb_off, rs.out_stride};
        BindVbvIfChanged(cmd, s, vbv);
      } else {
        const auto& ov = worker_vb_override_[s];
        if (ov.ptr != nullptr && ov.first_vtx > 0u && !slice_dyn) {
          static int s_stale_vb_warn = 0;
          if (s_stale_vb_warn < 5) {
            ++s_stale_vb_warn;
            REXLOG_WARN(
                "NativeD3DDevice: skipped VB override rebind s={} first_vtx={} dyn={} span={} "
                "all_dyn={} active={} (prev VB left bound!)",
                s, ov.first_vtx, dyn_vtx_count, vtx_span, all_dynamic ? 1 : 0, any_active ? 1 : 0);
          }
          continue;
        }
        const uint32_t upload_count = slice_dyn ? dyn_vtx_count : vtx_span;
        const uint32_t upload_bytes = upload_count * rs.out_stride;
        const uint8_t* slice_ptr =
            slice_dyn ? ((ov.ptr != nullptr && ov.first_vtx > 0u)
                             ? rs.vb_src
                             : (rs.vb_src + static_cast<size_t>(first_vtx) * streams_[s].stride))
                      : rs.vb_src;
        if (!ov.ptr && !rs.known_virtual && rs.data_addr >= 0x20000000u &&
            rs.data_addr < 0xA0000000u &&
            !IsHostRangeReadable(slice_ptr, upload_count * streams_[s].stride)) {
          continue;
        }
        auto up = backend.AllocateUpload(upload_bytes, (upload_bytes >= 64u) ? 32u : 16u, UploadTag::kVbDyn);
        if (!up.cpu_ptr) continue;
        if (rs.expand) {
          vb_expand_scratch_.resize(upload_bytes);
          ExpandAndSwapVertices(vb_expand_scratch_.data(), slice_ptr, upload_count,
                                streams_[s].stride, *decl);
          std::memcpy(up.cpu_ptr, vb_expand_scratch_.data(), upload_bytes);
        } else {
          CopySwap32(up.cpu_ptr, slice_ptr, upload_bytes);
        }
        D3D12_VERTEX_BUFFER_VIEW vbv{up.gpu_addr, upload_bytes, rs.out_stride};
        BindVbvIfChanged(cmd, s, vbv);
      }
    }
    if (rprof_on) g_rprof.vb_ff += (RprofNow() - rp_vb0);
  }

  const uint64_t rp_dw0 = rprof_on ? RprofNow() : 0ull;
  if (prim_type == D3DPT_QUADLIST && index_count >= 4) {
    const uint32_t quads = index_count / 4;
    const uint32_t out_idx = quads * 6;
    auto exp_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!exp_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(exp_up.cpu_ptr);
    if (is_32) {
      const uint8_t* src = ib_src + start_idx_eff * 4u;
      for (uint32_t q = 0; q < quads; ++q) {
        uint32_t r[4];
        std::memcpy(r, src + q * 16u, 16u);
        const uint32_t i0 = BSwap32(r[0]);
        const uint32_t i1 = BSwap32(r[1]);
        const uint32_t i2 = BSwap32(r[2]);
        const uint32_t i3 = BSwap32(r[3]);
        d[q * 6 + 0] = i0;
        d[q * 6 + 1] = i1;
        d[q * 6 + 2] = i2;
        d[q * 6 + 3] = i0;
        d[q * 6 + 4] = i2;
        d[q * 6 + 5] = i3;
      }
    } else {
      const uint8_t* src = ib_src + start_idx_eff * 2u;
      for (uint32_t q = 0; q < quads; ++q) {
        uint16_t r[4];
        std::memcpy(r, src + q * 8u, 8u);
        const uint32_t i0 = BSwap16(r[0]);
        const uint32_t i1 = BSwap16(r[1]);
        const uint32_t i2 = BSwap16(r[2]);
        const uint32_t i3 = BSwap16(r[3]);
        d[q * 6 + 0] = i0;
        d[q * 6 + 1] = i1;
        d[q * 6 + 2] = i2;
        d[q * 6 + 3] = i0;
        d[q * 6 + 4] = i2;
        d[q * 6 + 5] = i3;
      }
    }
    D3D12_INDEX_BUFFER_VIEW exp_ibv{exp_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, exp_ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, draw_base_vertex, 0);
    if (rprof_on) g_rprof.draw += (RprofNow() - rp_dw0);
    return;
  } else if (prim_type == D3DPT_TRIANGLEFAN && index_count >= 3) {
    const uint32_t out_idx = (index_count - 2) * 3;
    auto exp_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!exp_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(exp_up.cpu_ptr);
    if (is_32) {
      const uint8_t* src = ib_src + start_idx_eff * 4u;
      uint32_t r0 = 0;
      std::memcpy(&r0, src, 4u);
      const uint32_t i0 = BSwap32(r0);
      for (uint32_t i = 0; i < index_count - 2; ++i) {
        uint32_t r[2];
        std::memcpy(r, src + (i + 1u) * 4u, 8u);
        d[i * 3 + 0] = i0;
        d[i * 3 + 1] = BSwap32(r[0]);
        d[i * 3 + 2] = BSwap32(r[1]);
      }
    } else {
      const uint8_t* src = ib_src + start_idx_eff * 2u;
      uint16_t r0 = 0;
      std::memcpy(&r0, src, 2u);
      const uint32_t i0 = BSwap16(r0);
      for (uint32_t i = 0; i < index_count - 2; ++i) {
        uint16_t r[2];
        std::memcpy(r, src + (i + 1u) * 2u, 4u);
        d[i * 3 + 0] = i0;
        d[i * 3 + 1] = BSwap16(r[0]);
        d[i * 3 + 2] = BSwap16(r[1]);
      }
    }
    D3D12_INDEX_BUFFER_VIEW exp_ibv{exp_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, exp_ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, draw_base_vertex, 0);
    if (rprof_on) g_rprof.draw += (RprofNow() - rp_dw0);
    return;
  }
  cmd->DrawIndexedInstanced(index_count, 1, use_dynamic_ib ? 0u : start_idx_eff, draw_base_vertex, 0);
  if (rprof_on) g_rprof.draw += (RprofNow() - rp_dw0);
}

namespace {
// Hardware CDevice shadow registers snapshotted at BeginVertices/BeginIndexedVertices time.
// On Xbox 360 D3D9x, BeginVertices flushes render state into the ring buffer immediately and
// EndVertices is often inlined, so callers frequently restore ALPHABLENDENABLE/ZWRITEENABLE
// before our deferred FlushPendingBeginVertices fires (which otherwise turned bullet tracers
// and other BeginVertices VFX solid opaque).
constexpr uint32_t kBeginVerticesRegOffsets[24] = {
    CDeviceOffset::kRbColorMask,
    CDeviceOffset::kRbBlendRed,
    CDeviceOffset::kRbBlendGreen,
    CDeviceOffset::kRbBlendBlue,
    CDeviceOffset::kRbBlendAlpha,
    CDeviceOffset::kRbStencilRefMaskBf,
    CDeviceOffset::kRbStencilRefMask,
    CDeviceOffset::kRbAlphaRef,
    CDeviceOffset::kRbDepthControl,
    CDeviceOffset::kRbBlendControl0,
    CDeviceOffset::kRbColorControlReg,
    CDeviceOffset::kPaSuScModeCntl,
    CDeviceOffset::kPaClVteCntl,
    CDeviceOffset::kRbBlendControl1,
    CDeviceOffset::kRbBlendControl2,
    CDeviceOffset::kRbBlendControl3,
    CDeviceOffset::kVsBoolConstants + 0u,
    CDeviceOffset::kVsBoolConstants + 4u,
    CDeviceOffset::kVsBoolConstants + 8u,
    CDeviceOffset::kVsBoolConstants + 12u,
    CDeviceOffset::kPsBoolConstants + 0u,
    CDeviceOffset::kPsBoolConstants + 4u,
    CDeviceOffset::kPsBoolConstants + 8u,
    CDeviceOffset::kPsBoolConstants + 12u,
};
}  // namespace

uint32_t NativeD3DDevice::BeginVertices(uint32_t device_addr, uint32_t prim_type,
                                        uint32_t vertex_count, uint32_t vertex_size) {
  FlushPendingBeginVertices();
  std::lock_guard<std::mutex> lock(mutex_);
  constexpr uint64_t kMaxVertexStagingBytes = 4ull * 1024ull * 1024ull;
  const uint64_t req_bytes = static_cast<uint64_t>(vertex_count) * static_cast<uint64_t>(vertex_size);
  if (req_bytes > kMaxVertexStagingBytes) {
    REXLOG_ERROR("NativeD3DDevice::BeginVertices: {} bytes exceeds 4MB staging buffer", req_bytes);
    return 0;
  }
  if (!begin_vertices_.guest_staging_addr) {
    begin_vertices_.guest_staging_addr = SystemHeapAllocGuest(static_cast<uint32_t>(kMaxVertexStagingBytes));
    if (!begin_vertices_.guest_staging_addr) {
      REXLOG_ERROR("NativeD3DDevice::BeginVertices: failed to allocate 4MB staging buffer");
      return 0;
    }
  }
  begin_vertices_.active = true;
  begin_vertices_.indexed = false;
  begin_vertices_.device_addr = device_addr;
  begin_vertices_.prim_type = prim_type;
  begin_vertices_.vertex_count = vertex_count;
  begin_vertices_.vertex_size = vertex_size;
  const uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  begin_vertices_.has_saved_regs = (dev && guest_base_);
  if (begin_vertices_.has_saved_regs) {
    for (uint32_t i = 0; i < 24u; ++i) {
      begin_vertices_.saved_regs[i] = ReadBE32(guest_base_, dev + kBeginVerticesRegOffsets[i]);
    }
    begin_vertices_.saved_vs = ReadBE32(guest_base_, dev + CDeviceOffset::kVertexShader);
    begin_vertices_.saved_ps = ReadBE32(guest_base_, dev + CDeviceOffset::kPixelShader);
    begin_vertices_.saved_decl = ReadBE32(guest_base_, dev + CDeviceOffset::kVertexDecl);
    for (uint32_t ti = 0; ti < 20u; ++ti) {
      begin_vertices_.saved_textures[ti] =
          ReadBE32(guest_base_, dev + CDeviceOffset::kTexture0 + ti * 4u);
    }
    std::memcpy(begin_vertices_.saved_fetch_consts.data(),
                guest_base_ + dev + CDeviceOffset::kFetchConstants,
                begin_vertices_.saved_fetch_consts.size());
    std::memcpy(begin_vertices_.saved_vs_const_f.data(),
                guest_base_ + dev + CDeviceOffset::kVsConstants,
                begin_vertices_.saved_vs_const_f.size());
    std::memcpy(begin_vertices_.saved_ps_const_f.data(),
                guest_base_ + dev + CDeviceOffset::kPsConstants,
                begin_vertices_.saved_ps_const_f.size());
  }
  begin_vertices_active_.store(true, std::memory_order_release);
  return begin_vertices_.guest_staging_addr;
}

uint32_t NativeD3DDevice::BeginIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                               int32_t base_vertex, uint32_t num_vertices,
                                               uint32_t index_count, uint32_t index_format,
                                               uint32_t vertex_size, uint32_t pp_index_data,
                                               uint32_t pp_vertex_data) {
  FlushPendingBeginVertices();
  std::lock_guard<std::mutex> lock(mutex_);
  constexpr uint64_t kMaxVertexStagingBytes = 4ull * 1024ull * 1024ull;
  constexpr uint64_t kMaxIndexStagingBytes = 2ull * 1024ull * 1024ull;
  const uint64_t idx_elem_bytes = ((index_format & 4u) != 0) ? 4ull : 2ull;
  const uint64_t req_vtx_bytes = static_cast<uint64_t>(num_vertices) * static_cast<uint64_t>(vertex_size);
  const uint64_t req_idx_bytes = static_cast<uint64_t>(index_count) * idx_elem_bytes;
  if (req_vtx_bytes > kMaxVertexStagingBytes || req_idx_bytes > kMaxIndexStagingBytes) {
    REXLOG_ERROR("NativeD3DDevice::BeginIndexedVertices: request ({} VB, {} IB bytes) exceeds staging buffers",
                 req_vtx_bytes, req_idx_bytes);
    return 0;
  }
  if (!begin_vertices_.guest_staging_addr) {
    begin_vertices_.guest_staging_addr = SystemHeapAllocGuest(static_cast<uint32_t>(kMaxVertexStagingBytes));
  }
  if (!begin_vertices_.guest_index_staging_addr) {
    begin_vertices_.guest_index_staging_addr = SystemHeapAllocGuest(static_cast<uint32_t>(kMaxIndexStagingBytes));
  }
  if (!begin_vertices_.guest_staging_addr || !begin_vertices_.guest_index_staging_addr) {
    REXLOG_ERROR("NativeD3DDevice::BeginIndexedVertices: failed to allocate staging buffers");
    return 0;
  }
  begin_vertices_.active = true;
  begin_vertices_.indexed = true;
  begin_vertices_.device_addr = device_addr;
  begin_vertices_.prim_type = prim_type;
  begin_vertices_.base_vertex = base_vertex;
  begin_vertices_.vertex_count = num_vertices;
  begin_vertices_.vertex_size = vertex_size;
  begin_vertices_.index_count = index_count;
  begin_vertices_.index_format = index_format;
  const uint32_t dev = device_addr ? device_addr : device_guest_addr_;
  begin_vertices_.has_saved_regs = (dev && guest_base_);
  if (begin_vertices_.has_saved_regs) {
    for (uint32_t i = 0; i < 24u; ++i) {
      begin_vertices_.saved_regs[i] = ReadBE32(guest_base_, dev + kBeginVerticesRegOffsets[i]);
    }
    begin_vertices_.saved_vs = ReadBE32(guest_base_, dev + CDeviceOffset::kVertexShader);
    begin_vertices_.saved_ps = ReadBE32(guest_base_, dev + CDeviceOffset::kPixelShader);
    begin_vertices_.saved_decl = ReadBE32(guest_base_, dev + CDeviceOffset::kVertexDecl);
    for (uint32_t ti = 0; ti < 20u; ++ti) {
      begin_vertices_.saved_textures[ti] =
          ReadBE32(guest_base_, dev + CDeviceOffset::kTexture0 + ti * 4u);
    }
    std::memcpy(begin_vertices_.saved_fetch_consts.data(),
                guest_base_ + dev + CDeviceOffset::kFetchConstants,
                begin_vertices_.saved_fetch_consts.size());
    std::memcpy(begin_vertices_.saved_vs_const_f.data(),
                guest_base_ + dev + CDeviceOffset::kVsConstants,
                begin_vertices_.saved_vs_const_f.size());
    std::memcpy(begin_vertices_.saved_ps_const_f.data(),
                guest_base_ + dev + CDeviceOffset::kPsConstants,
                begin_vertices_.saved_ps_const_f.size());
  }
  begin_vertices_active_.store(true, std::memory_order_release);
  if (pp_index_data && guest_base_) {
    WriteBE32(guest_base_, pp_index_data, begin_vertices_.guest_index_staging_addr);
  }
  if (pp_vertex_data && guest_base_) {
    WriteBE32(guest_base_, pp_vertex_data, begin_vertices_.guest_staging_addr);
  }
  return 0;  // D3D_OK
}

void NativeD3DDevice::EndVertices(uint32_t device_addr) {
  bool indexed = false;
  uint32_t st_device_addr = 0;
  uint32_t prim_type = 0;
  uint32_t vertex_count = 0;
  uint32_t vertex_size = 0;
  uint32_t index_count = 0;
  uint32_t index_format = 0;
  uint32_t guest_staging_addr = 0;
  uint32_t guest_index_staging_addr = 0;
  bool has_saved_regs = false;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!begin_vertices_.active) {
      begin_vertices_active_.store(false, std::memory_order_release);
      return;
    }
    indexed = begin_vertices_.indexed;
    st_device_addr = begin_vertices_.device_addr;
    prim_type = begin_vertices_.prim_type;
    vertex_count = begin_vertices_.vertex_count;
    vertex_size = begin_vertices_.vertex_size;
    index_count = begin_vertices_.index_count;
    index_format = begin_vertices_.index_format;
    guest_staging_addr = begin_vertices_.guest_staging_addr;
    guest_index_staging_addr = begin_vertices_.guest_index_staging_addr;
    has_saved_regs = begin_vertices_.has_saved_regs;
    begin_vertices_.active = false;
    begin_vertices_active_.store(false, std::memory_order_release);
    if (device_addr == 0) {
      if (D3D12Backend::Instance().phase_b_enabled()) {
        pub_stat_bv_flushed_.fetch_add(1u, std::memory_order_relaxed);
      } else {
        ++stat_bv_flushed_;
      }
    }
  }
  const uint32_t dev = device_addr ? device_addr : st_device_addr;
  const uint32_t reg_dev = dev ? dev : device_guest_addr_;
  const bool restore_regs = (has_saved_regs && reg_dev && guest_base_);
  bool diff_regs = false, diff_sh = false, diff_tex = false;
  bool diff_fc = false, diff_vs_cf = false, diff_ps_cf = false;
  uint32_t live_vs = 0, live_ps = 0, live_decl = 0;
  if (restore_regs) {
    for (uint32_t i = 0; i < 24u; ++i) {
      const uint32_t cur = ReadBE32(guest_base_, reg_dev + kBeginVerticesRegOffsets[i]);
      bv_live_regs_[i] = cur;
      if (cur != begin_vertices_.saved_regs[i]) diff_regs = true;
    }
    if (diff_regs) {
      for (uint32_t i = 0; i < 24u; ++i) {
        if (bv_live_regs_[i] != begin_vertices_.saved_regs[i]) {
          WriteBE32(guest_base_, reg_dev + kBeginVerticesRegOffsets[i],
                    begin_vertices_.saved_regs[i]);
        }
      }
    }
    live_vs = ReadBE32(guest_base_, reg_dev + CDeviceOffset::kVertexShader);
    live_ps = ReadBE32(guest_base_, reg_dev + CDeviceOffset::kPixelShader);
    live_decl = ReadBE32(guest_base_, reg_dev + CDeviceOffset::kVertexDecl);
    diff_sh = (live_vs != begin_vertices_.saved_vs || live_ps != begin_vertices_.saved_ps ||
               live_decl != begin_vertices_.saved_decl);
    if (diff_sh) {
      WriteBE32(guest_base_, reg_dev + CDeviceOffset::kVertexShader, begin_vertices_.saved_vs);
      WriteBE32(guest_base_, reg_dev + CDeviceOffset::kPixelShader, begin_vertices_.saved_ps);
      WriteBE32(guest_base_, reg_dev + CDeviceOffset::kVertexDecl, begin_vertices_.saved_decl);
    }
    for (uint32_t ti = 0; ti < 20u; ++ti) {
      const uint32_t cur = ReadBE32(guest_base_, reg_dev + CDeviceOffset::kTexture0 + ti * 4u);
      bv_live_textures_[ti] = cur;
      if (cur != begin_vertices_.saved_textures[ti]) diff_tex = true;
    }
    if (diff_tex) {
      for (uint32_t ti = 0; ti < 20u; ++ti) {
        if (bv_live_textures_[ti] != begin_vertices_.saved_textures[ti]) {
          WriteBE32(guest_base_, reg_dev + CDeviceOffset::kTexture0 + ti * 4u,
                    begin_vertices_.saved_textures[ti]);
        }
      }
    }
    uint8_t* fc_ptr = guest_base_ + reg_dev + CDeviceOffset::kFetchConstants;
    if (std::memcmp(fc_ptr, begin_vertices_.saved_fetch_consts.data(),
                    begin_vertices_.saved_fetch_consts.size()) != 0) {
      diff_fc = true;
      std::memcpy(bv_live_fetch_consts_.data(), fc_ptr, bv_live_fetch_consts_.size());
      std::memcpy(fc_ptr, begin_vertices_.saved_fetch_consts.data(),
                  begin_vertices_.saved_fetch_consts.size());
    }
    uint8_t* vs_cf_ptr = guest_base_ + reg_dev + CDeviceOffset::kVsConstants;
    if (std::memcmp(vs_cf_ptr, begin_vertices_.saved_vs_const_f.data(),
                    begin_vertices_.saved_vs_const_f.size()) != 0) {
      diff_vs_cf = true;
      std::memcpy(bv_live_vs_const_f_.data(), vs_cf_ptr, bv_live_vs_const_f_.size());
      std::memcpy(vs_cf_ptr, begin_vertices_.saved_vs_const_f.data(),
                  begin_vertices_.saved_vs_const_f.size());
      if (D3D12Backend::Instance().phase_b_enabled()) guest_vs_dirty_ = ~0ull;
      else vs_dirty_bits_ = ~0ull;
    }
    uint8_t* ps_cf_ptr = guest_base_ + reg_dev + CDeviceOffset::kPsConstants;
    if (std::memcmp(ps_cf_ptr, begin_vertices_.saved_ps_const_f.data(),
                    begin_vertices_.saved_ps_const_f.size()) != 0) {
      diff_ps_cf = true;
      std::memcpy(bv_live_ps_const_f_.data(), ps_cf_ptr, bv_live_ps_const_f_.size());
      std::memcpy(ps_cf_ptr, begin_vertices_.saved_ps_const_f.data(),
                  begin_vertices_.saved_ps_const_f.size());
      if (D3D12Backend::Instance().phase_b_enabled()) guest_ps_dirty_ = ~0ull;
      else ps_dirty_bits_ = ~0ull;
    }
  }
  if (indexed) {
    DrawIndexedVerticesUP(dev, prim_type, 0, vertex_count, index_count,
                          guest_index_staging_addr, index_format, guest_staging_addr, vertex_size);
  } else {
    DrawVerticesUP(dev, prim_type, vertex_count, guest_staging_addr, vertex_size);
  }
  if (restore_regs) {
    if (diff_regs) {
      for (uint32_t i = 0; i < 24u; ++i) {
        WriteBE32(guest_base_, reg_dev + kBeginVerticesRegOffsets[i], bv_live_regs_[i]);
      }
    }
    if (diff_sh) {
      WriteBE32(guest_base_, reg_dev + CDeviceOffset::kVertexShader, live_vs);
      WriteBE32(guest_base_, reg_dev + CDeviceOffset::kPixelShader, live_ps);
      WriteBE32(guest_base_, reg_dev + CDeviceOffset::kVertexDecl, live_decl);
    }
    if (diff_tex) {
      for (uint32_t ti = 0; ti < 20u; ++ti) {
        WriteBE32(guest_base_, reg_dev + CDeviceOffset::kTexture0 + ti * 4u,
                  bv_live_textures_[ti]);
      }
    }
    if (diff_fc) {
      std::memcpy(guest_base_ + reg_dev + CDeviceOffset::kFetchConstants,
                  bv_live_fetch_consts_.data(), bv_live_fetch_consts_.size());
    }
    if (diff_vs_cf) {
      std::memcpy(guest_base_ + reg_dev + CDeviceOffset::kVsConstants, bv_live_vs_const_f_.data(),
                  bv_live_vs_const_f_.size());
      if (D3D12Backend::Instance().phase_b_enabled()) guest_vs_dirty_ = ~0ull;
      else vs_dirty_bits_ = ~0ull;
    }
    if (diff_ps_cf) {
      std::memcpy(guest_base_ + reg_dev + CDeviceOffset::kPsConstants, bv_live_ps_const_f_.data(),
                  bv_live_ps_const_f_.size());
      if (D3D12Backend::Instance().phase_b_enabled()) guest_ps_dirty_ = ~0ull;
      else ps_dirty_bits_ = ~0ull;
    }
  }
}

void NativeD3DDevice::DrawVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                     uint32_t vertex_count, uint32_t data_addr, uint32_t stride) {
  OpGuard og(last_op_, in_op_, "DrawVerticesUP");
  if (D3D12Backend::Instance().phase_b_enabled()) {
    SnapshotGuestDrawVerticesUP(device_addr, prim_type, vertex_count, data_addr, stride);
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (vertex_count == 0 || !data_addr || stride == 0 || !guest_base_) return;
  const uint64_t vb_bytes64 = static_cast<uint64_t>(vertex_count) * stride;
  if (vb_bytes64 == 0 || vb_bytes64 > 64ull * 1024ull * 1024ull) return;
  DrawVerticesUPWorkerLocked(prim_type, vertex_count, stride, GuestVirtPtr(guest_base_, data_addr),
                             static_cast<uint32_t>(vb_bytes64));
}

void NativeD3DDevice::DrawVerticesUPWorkerLocked(uint32_t prim_type, uint32_t vertex_count,
                                                 uint32_t stride, const uint8_t* vb_src,
                                                 uint32_t vb_bytes) {
  if (vertex_count == 0 || !vb_src || stride == 0) return;
  const uint64_t need64 = static_cast<uint64_t>(vertex_count) * stride;
  if (need64 == 0 || need64 > vb_bytes) return;
  if (!PrepareDrawPipeline(0u, prim_type)) return;

  auto& backend = D3D12Backend::Instance();
  if (prim_type == D3DPT_RECTLIST && vertex_count >= 3 && (vertex_count % 3) == 0) {
    // Expand Xbox 360 D3DPT_RECTLIST (3 verts/rect) -> 6 verts/rect (2 triangles)
    const uint32_t rects = vertex_count / 3;
    const uint32_t out_verts = rects * 6;
    const uint32_t out_bytes = out_verts * stride;
    rectlist_swap_scratch_.resize(vertex_count * stride);
    CopySwap32(rectlist_swap_scratch_.data(), vb_src, vertex_count * stride);
    auto up = backend.AllocateUpload(out_bytes, 16);
    if (!up.cpu_ptr) return;
    auto* dst = static_cast<uint8_t*>(up.cpu_ptr);
    rectlist_v3_scratch_.resize(stride);
    for (uint32_t r = 0; r < rects; ++r) {
      const uint8_t* v0 = rectlist_swap_scratch_.data() + (r * 3 + 0) * stride;
      const uint8_t* v1 = rectlist_swap_scratch_.data() + (r * 3 + 1) * stride;
      const uint8_t* v2 = rectlist_swap_scratch_.data() + (r * 3 + 2) * stride;
      std::memcpy(rectlist_v3_scratch_.data(), v0, stride);
      // Synthesize 4th corner for float4/float2 fields: v3 = v1 + v2 - v0
      for (uint32_t off = 0; off + 4 <= stride; off += 4) {
        float f0, f1, f2;
        std::memcpy(&f0, v0 + off, 4);
        std::memcpy(&f1, v1 + off, 4);
        std::memcpy(&f2, v2 + off, 4);
        if (std::isfinite(f0) && std::isfinite(f1) && std::isfinite(f2) &&
            std::fabs(f0) < 1e6f && std::fabs(f1) < 1e6f && std::fabs(f2) < 1e6f) {
          float f3 = f1 + f2 - f0;
          std::memcpy(rectlist_v3_scratch_.data() + off, &f3, 4);
        }
      }
      uint8_t* out = dst + r * 6 * stride;
      std::memcpy(out + 0 * stride, v0, stride);
      std::memcpy(out + 1 * stride, v1, stride);
      std::memcpy(out + 2 * stride, v2, stride);
      std::memcpy(out + 3 * stride, v1, stride);
      std::memcpy(out + 4 * stride, rectlist_v3_scratch_.data(), stride);
      std::memcpy(out + 5 * stride, v2, stride);
    }
    const GuestVertexDecl* rdecl = last_prepared_decl_;
    const GuestShader* rvs = last_prepared_vs_;
    if (rvs && rvs->compiled && rvs->compiled->uses_programmable_vfetch) {
      BindProgrammableVFetch(backend.cmd(), *rvs->compiled, rdecl, out_verts, up.gpu_addr,
                             out_bytes, stride);
    } else {
      D3D12_VERTEX_BUFFER_VIEW vbv{up.gpu_addr, out_bytes, stride};
      BindVbvIfChanged(backend.cmd(), 0, vbv);
    }
    backend.cmd()->DrawInstanced(out_verts, 1, 0, 0);
    return;
  }

  const GuestVertexDecl* decl = last_prepared_decl_;
  const GuestShader* vs_sh_vf = last_prepared_vs_;
  const bool prog_vfetch = (vs_sh_vf && vs_sh_vf->compiled && vs_sh_vf->compiled->uses_programmable_vfetch);
  if (prog_vfetch) {
    const uint32_t bytes = vertex_count * stride;
    auto up = backend.AllocateUpload(bytes, 16);
    if (!up.cpu_ptr) return;
    CopySwap32(up.cpu_ptr, vb_src, bytes);
    BindProgrammableVFetch(backend.cmd(), *vs_sh_vf->compiled, decl, vertex_count, up.gpu_addr,
                           bytes, stride);
  } else if (decl && decl->has_int_elements) {
    const uint32_t bytes = vertex_count * decl->expanded_stride;
    auto up = backend.AllocateUpload(bytes, 16);
    if (!up.cpu_ptr) return;
    vb_expand_scratch_.resize(bytes);
    ExpandAndSwapVertices(vb_expand_scratch_.data(), vb_src, vertex_count, stride, *decl);
    std::memcpy(up.cpu_ptr, vb_expand_scratch_.data(), bytes);
    D3D12_VERTEX_BUFFER_VIEW vbv{up.gpu_addr, bytes, decl->expanded_stride};
    BindVbvIfChanged(backend.cmd(), 0, vbv);
  } else {
    const uint32_t bytes = vertex_count * stride;
    auto up = backend.AllocateUpload(bytes, 16);
    if (!up.cpu_ptr) return;
    CopySwap32(up.cpu_ptr, vb_src, bytes);
    D3D12_VERTEX_BUFFER_VIEW vbv{up.gpu_addr, bytes, stride};
    BindVbvIfChanged(backend.cmd(), 0, vbv);
  }

  ReplayCmdList* cmd = backend.cmd();
  if (prim_type == D3DPT_TRIANGLEFAN && vertex_count >= 3) {
    const uint32_t out_idx = (vertex_count - 2) * 3;
    auto ib_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!ib_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(ib_up.cpu_ptr);
    for (uint32_t i = 0; i < vertex_count - 2; ++i) {
      d[i * 3 + 0] = 0;
      d[i * 3 + 1] = i + 1;
      d[i * 3 + 2] = i + 2;
    }
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, 0, 0);
    return;
  } else if (prim_type == D3DPT_QUADLIST && vertex_count >= 4) {
    const uint32_t quads = vertex_count / 4;
    const uint32_t out_idx = quads * 6;
    auto ib_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!ib_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(ib_up.cpu_ptr);
    for (uint32_t q = 0; q < quads; ++q) {
      uint32_t b = q * 4;
      d[q * 6 + 0] = b + 0;
      d[q * 6 + 1] = b + 1;
      d[q * 6 + 2] = b + 2;
      d[q * 6 + 3] = b + 0;
      d[q * 6 + 4] = b + 2;
      d[q * 6 + 5] = b + 3;
    }
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, 0, 0);
    return;
  }
  cmd->DrawInstanced(vertex_count, 1, 0, 0);
}

void NativeD3DDevice::DrawIndexedVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                            uint32_t min_vertex, uint32_t num_vertices,
                                            uint32_t index_count, uint32_t index_data_addr,
                                            uint32_t index_format, uint32_t vertex_data_addr,
                                            uint32_t stride) {
  OpGuard og(last_op_, in_op_, "DrawIndexedVerticesUP");
  if (D3D12Backend::Instance().phase_b_enabled()) {
    SnapshotGuestDrawIndexedVerticesUP(device_addr, prim_type, min_vertex, num_vertices,
                                       index_count, index_data_addr, index_format, vertex_data_addr,
                                       stride);
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (index_count == 0 || num_vertices == 0 || !index_data_addr || !vertex_data_addr ||
      stride == 0 || !guest_base_) {
    return;
  }
  const bool is_32 = (index_format & 4u) != 0;
  const uint64_t ib_bytes64 = static_cast<uint64_t>(index_count) * (is_32 ? 4u : 2u);
  const uint64_t vb_bytes64 = static_cast<uint64_t>(min_vertex + num_vertices) * stride;
  if (ib_bytes64 == 0 || vb_bytes64 == 0 || ib_bytes64 > 64ull * 1024ull * 1024ull ||
      vb_bytes64 > 64ull * 1024ull * 1024ull) {
    return;
  }
  DrawIndexedVerticesUPWorkerLocked(
      prim_type, min_vertex, num_vertices, index_count, index_format, stride,
      GuestVirtPtr(guest_base_, index_data_addr), static_cast<uint32_t>(ib_bytes64),
      GuestVirtPtr(guest_base_, vertex_data_addr), static_cast<uint32_t>(vb_bytes64));
}

void NativeD3DDevice::DrawIndexedVerticesUPWorkerLocked(
    uint32_t prim_type, uint32_t min_vertex, uint32_t num_vertices, uint32_t index_count,
    uint32_t index_format, uint32_t stride, const uint8_t* ib_src, uint32_t ib_bytes_avail,
    const uint8_t* vb_src, uint32_t vb_bytes_avail) {
  if (index_count == 0 || num_vertices == 0 || !ib_src || !vb_src || stride == 0) return;
  const bool is_32 = (index_format & 4u) != 0;
  const uint32_t total_verts = min_vertex + num_vertices;
  const uint64_t src_vb_need64 = static_cast<uint64_t>(total_verts) * stride;
  const uint64_t ib_need64 = static_cast<uint64_t>(index_count) * (is_32 ? 4u : 2u);
  if (src_vb_need64 > vb_bytes_avail || ib_need64 > ib_bytes_avail) return;
  if (!PrepareDrawPipeline(0u, prim_type)) return;

  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();
  const bool rprof_on = backend.gpu_prof_enabled();
  const uint64_t rp_ib0 = rprof_on ? RprofNow() : 0ull;

  // Reuse decl & VS already resolved by PrepareDrawPipeline
  const GuestVertexDecl* decl = last_prepared_decl_;
  const GuestShader* vs_sh_vf = last_prepared_vs_;
  const bool prog_vfetch = (vs_sh_vf && vs_sh_vf->compiled && vs_sh_vf->compiled->uses_programmable_vfetch);

  // Xbox 360 D3DFMT_INDEX16 = 0x1 (bit 2 == 0), D3DFMT_INDEX32 = 0x4 / 102 (bit 2 == 1)
  const uint32_t out_stride = (!prog_vfetch && decl && decl->has_int_elements) ? decl->expanded_stride : stride;
  const uint32_t vb_bytes = total_verts * out_stride;
  auto vb_up = backend.AllocateUpload(vb_bytes, 16);
  if (!vb_up.cpu_ptr) return;

  if (prog_vfetch) {
    CopySwap32(vb_up.cpu_ptr, vb_src, vb_bytes);
    BindProgrammableVFetch(cmd, *vs_sh_vf->compiled, decl, total_verts, vb_up.gpu_addr, vb_bytes, stride);
  } else {
    if (decl && decl->has_int_elements) {
      vb_expand_scratch_.resize(vb_bytes);
      ExpandAndSwapVertices(vb_expand_scratch_.data(), vb_src, total_verts, stride, *decl);
      std::memcpy(vb_up.cpu_ptr, vb_expand_scratch_.data(), vb_bytes);
    } else {
      CopySwap32(vb_up.cpu_ptr, vb_src, vb_bytes);
    }
    D3D12_VERTEX_BUFFER_VIEW vbv{vb_up.gpu_addr, vb_bytes, out_stride};
    BindVbvIfChanged(cmd, 0, vbv);
  }

  auto ReadIdx = [&](uint32_t i) -> uint32_t {
    if (is_32) {
      uint32_t raw = 0;
      std::memcpy(&raw, ib_src + i * 4u, 4);
      return BSwap32(raw);
    }
    uint16_t raw = 0;
    std::memcpy(&raw, ib_src + i * 2u, 2);
    return BSwap16(raw);
  };
  if (prim_type == D3DPT_TRIANGLEFAN && index_count >= 3) {
    const uint32_t out_idx = (index_count - 2) * 3;
    auto ib_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!ib_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(ib_up.cpu_ptr);
    const uint32_t i0 = ReadIdx(0);
    for (uint32_t i = 0; i < index_count - 2; ++i) {
      d[i * 3 + 0] = i0;
      d[i * 3 + 1] = ReadIdx(i + 1);
      d[i * 3 + 2] = ReadIdx(i + 2);
    }
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, 0, 0);
    return;
  } else if (prim_type == D3DPT_QUADLIST && index_count >= 4) {
    const uint32_t quads = index_count / 4;
    const uint32_t out_idx = quads * 6;
    auto ib_up = backend.AllocateUpload(out_idx * 4, 16);
    if (!ib_up.cpu_ptr) return;
    auto* d = static_cast<uint32_t*>(ib_up.cpu_ptr);
    for (uint32_t q = 0; q < quads; ++q) {
      const uint32_t i0 = ReadIdx(q * 4 + 0);
      const uint32_t i1 = ReadIdx(q * 4 + 1);
      const uint32_t i2 = ReadIdx(q * 4 + 2);
      const uint32_t i3 = ReadIdx(q * 4 + 3);
      d[q * 6 + 0] = i0;
      d[q * 6 + 1] = i1;
      d[q * 6 + 2] = i2;
      d[q * 6 + 3] = i0;
      d[q * 6 + 4] = i2;
      d[q * 6 + 5] = i3;
    }
    D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, out_idx * 4, DXGI_FORMAT_R32_UINT};
    BindIbvIfChanged(cmd, ibv);
    cmd->DrawIndexedInstanced(out_idx, 1, 0, 0, 0);
    return;
  }

  const uint32_t ib_bytes = index_count * (is_32 ? 4u : 2u);
  auto ib_up = backend.AllocateUpload(ib_bytes, 16);
  if (!ib_up.cpu_ptr) return;
  if (is_32) CopySwap32(ib_up.cpu_ptr, ib_src, ib_bytes);
  else CopySwap16(ib_up.cpu_ptr, ib_src, ib_bytes);

  D3D12_INDEX_BUFFER_VIEW ibv{ib_up.gpu_addr, ib_bytes,
                              is_32 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
  BindIbvIfChanged(cmd, ibv);
  if (stat_swaps_ == 600) {
  }
  cmd->DrawIndexedInstanced(index_count, 1, 0, 0, 0);
}

static bool InvertMat4(const float m[16], float invOut[16]) {
  double inv[16]{};
  double a[16]{};
  for (int i = 0; i < 16; ++i) a[i] = static_cast<double>(m[i]);
  inv[0] = a[5]*a[10]*a[15] - a[5]*a[11]*a[14] - a[9]*a[6]*a[15] + a[9]*a[7]*a[14] + a[13]*a[6]*a[11] - a[13]*a[7]*a[10];
  inv[4] = -a[4]*a[10]*a[15] + a[4]*a[11]*a[14] + a[8]*a[6]*a[15] - a[8]*a[7]*a[14] - a[12]*a[6]*a[11] + a[12]*a[7]*a[10];
  inv[8] = a[4]*a[9]*a[15] - a[4]*a[11]*a[13] - a[8]*a[5]*a[15] + a[8]*a[7]*a[13] + a[12]*a[5]*a[11] - a[12]*a[7]*a[9];
  inv[12] = -a[4]*a[9]*a[14] + a[4]*a[10]*a[13] + a[8]*a[5]*a[14] - a[8]*a[6]*a[13] - a[12]*a[5]*a[10] + a[12]*a[6]*a[9];
  inv[1] = -a[1]*a[10]*a[15] + a[1]*a[11]*a[14] + a[9]*a[2]*a[15] - a[9]*a[3]*a[14] - a[13]*a[2]*a[11] + a[13]*a[3]*a[10];
  inv[5] = a[0]*a[10]*a[15] - a[0]*a[11]*a[14] - a[8]*a[2]*a[15] + a[8]*a[3]*a[14] + a[12]*a[2]*a[11] - a[12]*a[3]*a[10];
  inv[9] = -a[0]*a[9]*a[15] + a[0]*a[11]*a[13] + a[8]*a[1]*a[15] - a[8]*a[3]*a[13] - a[12]*a[1]*a[11] + a[12]*a[3]*a[9];
  inv[13] = a[0]*a[9]*a[14] - a[0]*a[10]*a[13] - a[8]*a[1]*a[14] + a[8]*a[2]*a[13] + a[12]*a[1]*a[10] - a[12]*a[2]*a[9];
  inv[2] = a[1]*a[6]*a[15] - a[1]*a[7]*a[14] - a[5]*a[2]*a[15] + a[5]*a[3]*a[14] + a[13]*a[2]*a[7] - a[13]*a[3]*a[6];
  inv[6] = -a[0]*a[6]*a[15] + a[0]*a[7]*a[14] + a[4]*a[2]*a[15] - a[4]*a[3]*a[14] - a[12]*a[2]*a[7] + a[12]*a[3]*a[6];
  inv[10] = a[0]*a[5]*a[15] - a[0]*a[7]*a[13] - a[4]*a[1]*a[15] + a[4]*a[3]*a[13] + a[12]*a[1]*a[7] - a[12]*a[3]*a[5];
  inv[14] = -a[0]*a[5]*a[14] + a[0]*a[6]*a[13] + a[4]*a[1]*a[14] - a[4]*a[2]*a[13] - a[12]*a[1]*a[6] + a[12]*a[2]*a[5];
  inv[3] = -a[1]*a[6]*a[11] + a[1]*a[7]*a[10] + a[5]*a[2]*a[11] - a[5]*a[3]*a[10] - a[9]*a[2]*a[7] + a[9]*a[3]*a[6];
  inv[7] = a[0]*a[6]*a[11] - a[0]*a[7]*a[10] - a[4]*a[2]*a[11] + a[4]*a[3]*a[10] + a[8]*a[2]*a[7] - a[8]*a[3]*a[6];
  inv[11] = -a[0]*a[5]*a[11] + a[0]*a[7]*a[9] + a[4]*a[1]*a[11] - a[4]*a[3]*a[9] - a[8]*a[1]*a[7] + a[8]*a[3]*a[5];
  inv[15] = a[0]*a[5]*a[10] - a[0]*a[6]*a[9] - a[4]*a[1]*a[10] + a[4]*a[2]*a[9] + a[8]*a[1]*a[6] - a[8]*a[2]*a[5];
  const double det = a[0]*inv[0] + a[1]*inv[4] + a[2]*inv[8] + a[3]*inv[12];
  if (!std::isfinite(det) || std::fabs(det) < 1e-12) return false;
  const double rcp = 1.0 / det;
  for (int i = 0; i < 16; ++i) invOut[i] = static_cast<float>(inv[i] * rcp);
  return true;
}

void NativeD3DDevice::Resolve(uint32_t /*device_addr*/, uint32_t flags, uint32_t src_rect_addr,
                              uint32_t dest_tex_addr, uint32_t dest_point_addr,
                              uint32_t dest_level, uint32_t dest_slice,
                              uint32_t clear_color_addr, float clear_z, uint32_t clear_stencil,
                              uint32_t /*params_addr*/) {
  OpGuard og(last_op_, in_op_, "Resolve");
  CmdDevResolve p{};
  p.flags = flags;
  if (src_rect_addr && guest_base_) {
    p.has_src_rect = 1u;
    p.src_rect[0] = static_cast<int32_t>(ReadBE32(guest_base_, src_rect_addr + 0));
    p.src_rect[1] = static_cast<int32_t>(ReadBE32(guest_base_, src_rect_addr + 4));
    p.src_rect[2] = static_cast<int32_t>(ReadBE32(guest_base_, src_rect_addr + 8));
    p.src_rect[3] = static_cast<int32_t>(ReadBE32(guest_base_, src_rect_addr + 12));
  }
  p.dest_tex_addr = dest_tex_addr;
  if (dest_tex_addr && guest_base_ && dest_tex_addr >= 0x10000u &&
      dest_tex_addr <= 0xFFFFFFC0u) {
    const uint8_t* tp = GuestVirtPtr(guest_base_, dest_tex_addr) + 28;
    std::memcpy(p.dest_hdr, tp, sizeof(p.dest_hdr));
    p.has_dest_hdr = 1u;
  }
  if (dest_point_addr && guest_base_) {
    p.has_dest_point = 1u;
    p.dest_point[0] = static_cast<int32_t>(ReadBE32(guest_base_, dest_point_addr + 0));
    p.dest_point[1] = static_cast<int32_t>(ReadBE32(guest_base_, dest_point_addr + 4));
  }
  p.dest_level = dest_level;
  p.dest_slice = dest_slice;
  if (clear_color_addr && guest_base_) {
    p.has_clear_color = 1u;
    p.clear_color[0] = ReadBEFloat(guest_base_, clear_color_addr + 0);
    p.clear_color[1] = ReadBEFloat(guest_base_, clear_color_addr + 4);
    p.clear_color[2] = ReadBEFloat(guest_base_, clear_color_addr + 8);
    p.clear_color[3] = ReadBEFloat(guest_base_, clear_color_addr + 12);
  }
  p.clear_z = clear_z;
  p.clear_stencil = clear_stencil;
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (!backend.BeginFrame()) return;
    backend.cmd_ring().Push(CmdOp::kDevResolve, p);
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ResolveWorkerLocked(p);
}

void NativeD3DDevice::ResolveWorkerLocked(const CmdDevResolve& p) {
  const uint32_t flags = p.flags;
  const uint32_t dest_tex_addr = p.dest_tex_addr;
  const uint32_t dest_level = p.dest_level;
  const uint32_t dest_slice = p.dest_slice;
  const float clear_z = p.clear_z;
  const uint32_t clear_stencil = p.clear_stencil;
  (void)dest_level;
  (void)dest_slice;
  ++stat_resolves_;
  auto& backend = D3D12Backend::Instance();
  if (!backend.BeginFrame()) return;

  const bool is_depth_resolve = (flags & D3DRESOLVE_DEPTHSTENCIL) != 0;
  const uint32_t rt_idx = flags & 0x3u;
  GuestSurface* src_surf =
      is_depth_resolve
          ? (depth_stencil_ ? GetOrDiscoverSurface(depth_stencil_, true) : nullptr)
          : (render_targets_[rt_idx] ? GetOrDiscoverSurface(render_targets_[rt_idx], false) : nullptr);
  GuestTexture* dst_tex =
      dest_tex_addr
          ? ((!worker_cdev_active_ || p.has_dest_hdr)
                 ? GetOrDiscoverTexture(dest_tex_addr, p.has_dest_hdr ? p.dest_hdr : nullptr)
                 : nullptr)
          : nullptr;
  // During predicated tiling, post-resolve clears are deferred until the last tile resolves so
  // earlier tiles never wipe EDRAM before later tiles copy their sub-rects out of the same RT.
  const uint32_t last_tile_mask =
      (tiling_count_ > 1) ? (0x3u << ((tiling_count_ - 1u) * 2u)) : 0u;
  const bool is_non_last_tile =
      (tiling_count_ > 1 && pred_mask_ != 0 && (pred_mask_ & last_tile_mask) == 0);
  const bool skip_tile_resolve =
      src_surf && src_surf->cleared_by_resolve && tiling_count_ > 1 && pred_mask_ == 0;
  if (src_surf && src_surf->resource && dst_tex && !skip_tile_resolve) {
    // If dst_tex was previously created by EnsureTextureUploaded from CPU RAM (e.g. sampled on
    // Frame 1 before its first Resolve), it lacks ALLOW_RENDER_TARGET and has a CPU-endian BGRA
    // SRV swizzle. Replace it so GPU-resolved contents always use standard RGBA mapping.
    if (dst_tex->resource &&
        (!dst_tex->gpu_owned ||
         (dst_tex->res_flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0)) {
      backend.TrackFrameResource(std::move(dst_tex->resource));
      dst_tex->state = D3D12_RESOURCE_STATE_COMMON;
      dst_tex->res_w = 0;
      dst_tex->res_h = 0;
      dst_tex->res_format = DXGI_FORMAT_UNKNOWN;
      dst_tex->res_flags = D3D12_RESOURCE_FLAG_NONE;
      dst_tex->last_res_valid = false;
    }
    if (!dst_tex->resource) {
      D3D12_HEAP_PROPERTIES hp{};
      hp.Type = D3D12_HEAP_TYPE_DEFAULT;
      D3D12_RESOURCE_DESC rd = src_surf->resource->GetDesc();
      if (dst_tex->width > 1 && dst_tex->height > 1) {
        if (IsShadowMapSurface(dst_tex->width, dst_tex->height, is_depth_resolve)) {
          const float ss = EffectiveShadowScale();
          rd.Width = ScaleDim(dst_tex->width, ss);
          rd.Height = ScaleDim(dst_tex->height, ss);
        } else {
          const bool scale_dst = ShouldScaleSurface(dst_tex->width, dst_tex->height);
          rd.Width = scale_dst ? ScaleX(dst_tex->width) : dst_tex->width;
          rd.Height = scale_dst ? ScaleY(dst_tex->height) : dst_tex->height;
        }
      }
      if (is_depth_resolve || dst_tex->dxgi_format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS) {
        rd.Format = DXGI_FORMAT_R32_FLOAT;
      } else if (dst_tex->dxgi_format != DXGI_FORMAT_UNKNOWN &&
                 !(dst_tex->dxgi_format >= DXGI_FORMAT_BC1_TYPELESS &&
                   dst_tex->dxgi_format <= DXGI_FORMAT_BC5_SNORM)) {
        rd.Format = dst_tex->dxgi_format;
      }
      rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
      if (SUCCEEDED(backend.device()->CreateCommittedResource(
              &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
              IID_PPV_ARGS(&dst_tex->resource)))) {
        dst_tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
        dst_tex->res_format = rd.Format;
        dst_tex->res_w = static_cast<uint32_t>(rd.Width);
        dst_tex->res_h = rd.Height;
        dst_tex->res_flags = rd.Flags;
        if (!dst_tex->srv.valid()) dst_tex->srv = backend.AllocateSrv();
        if (dst_tex->srv.valid()) {
          D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
          srvd.Format = rd.Format;
          srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
          srvd.Shader4ComponentMapping =
              is_depth_resolve ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 0, 0, 5)
                               : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
          srvd.Texture2D.MipLevels = 1;
          backend.device()->CreateShaderResourceView(dst_tex->resource.Get(), &srvd, dst_tex->srv.cpu);
        }
        if (!dst_tex->rtv.valid()) dst_tex->rtv = backend.AllocateRtv();
        if (dst_tex->rtv.valid()) {
          backend.device()->CreateRenderTargetView(dst_tex->resource.Get(), nullptr, dst_tex->rtv.cpu);
        }
      }
    }
    if (dst_tex->resource) {
      const uint32_t sdesc_w = src_surf->res_w;
      const uint32_t sdesc_h = src_surf->res_h;
      const DXGI_FORMAT sdesc_fmt = src_surf->res_format;
      uint32_t ddesc_w = dst_tex->res_w;
      uint32_t ddesc_h = dst_tex->res_h;
      DXGI_FORMAT ddesc_fmt = dst_tex->res_format;
      D3D12_RESOURCE_FLAGS ddesc_flags = dst_tex->res_flags;
      int32_t sr_l = 0, sr_t = 0, sr_r = 0, sr_b = 0;
      if (p.has_src_rect) {
        sr_l = p.src_rect[0];
        sr_t = p.src_rect[1];
        sr_r = p.src_rect[2];
        sr_b = p.src_rect[3];
      }
      int32_t dp_x = 0, dp_y = 0;
      if (p.has_dest_point) {
        dp_x = p.dest_point[0];
        dp_y = p.dest_point[1];
      }
      if (src_surf->scaled) {
        sr_l = static_cast<int32_t>(std::lround(sr_l * src_surf->scale_x));
        sr_r = static_cast<int32_t>(std::lround(sr_r * src_surf->scale_x));
        sr_t = static_cast<int32_t>(std::lround(sr_t * src_surf->scale_y));
        sr_b = static_cast<int32_t>(std::lround(sr_b * src_surf->scale_y));
        dp_x = static_cast<int32_t>(std::lround(dp_x * src_surf->scale_x));
        dp_y = static_cast<int32_t>(std::lround(dp_y * src_surf->scale_y));
      }
      const uint32_t src_addr = is_depth_resolve ? depth_stencil_ : render_targets_[rt_idx];
      const bool has_valid_sr = (sr_r > sr_l && sr_b > sr_t);
      const bool can_dedup_skip =
          ResolveDedupEnabled() && tiling_count_ <= 1u && !dst_tex->has_tile_variants &&
          dst_tex->last_res_valid && dst_tex->last_res_src_addr == src_addr &&
          dst_tex->last_res_src_gen == src_surf->content_gen &&
          dst_tex->last_res_src_w == sdesc_w && dst_tex->last_res_src_h == sdesc_h &&
          dst_tex->last_res_is_depth == static_cast<uint8_t>(is_depth_resolve ? 1 : 0) &&
          dst_tex->last_res_sr[0] == sr_l && dst_tex->last_res_sr[1] == sr_t &&
          dst_tex->last_res_sr[2] == sr_r && dst_tex->last_res_sr[3] == sr_b &&
          dst_tex->last_res_dp[0] == dp_x && dst_tex->last_res_dp[1] == dp_y;
      const bool dst_scaled =
          IsShadowMapSurface(dst_tex->width, dst_tex->height, is_depth_resolve)
              ? (EffectiveShadowScale() != 1.0f)
              : ShouldScaleSurface(dst_tex->width, dst_tex->height);
      const bool scale_matches = (src_surf->scaled == dst_scaled);
      const bool exact_full_copy =
          (!has_valid_sr && sdesc_w == ddesc_w && sdesc_h == ddesc_h && sdesc_fmt == ddesc_fmt);
      if (can_dedup_skip) {
        backend.GpuProfAddResolveSkipped();
        if (g_dump_resolve_frame) {
          REXLOG_INFO(
              "RESOLVE_DUMP[{}] SKIP src=0x{:08X}(gen={} {}x{} f{}) dst=0x{:08X}({}x{} f{}) "
              "sr=[{},{},{},{}] dp=[{},{}] fl=0x{:X}",
              g_dump_resolve_idx++, src_addr, src_surf->content_gen, sdesc_w, sdesc_h,
              static_cast<uint32_t>(sdesc_fmt), dest_tex_addr, ddesc_w, ddesc_h,
              static_cast<uint32_t>(ddesc_fmt), sr_l, sr_t, sr_r, sr_b, dp_x, dp_y, flags);
        }
        if (!is_depth_resolve) last_resolved_tex_ = dest_tex_addr;
      } else if (!is_depth_resolve && sdesc_fmt == ddesc_fmt &&
                 (exact_full_copy || (scale_matches && has_valid_sr))) {
        // When resolving a tile-sized texture (e.g. 1280x484 G-buffer normals / lighting) under
        // single-tile predication (0x3 = Tile 0, 0xC = Tile 1), store each tile in its own
        // 1280x484 snapshot for predicated readers AND stitch all tiles into a full-screen
        // 1280x720 base resource for unpredicated world passes (s15).
        const bool is_half_res_upgraded =
            (src_surf->tile_height > 0u && src_surf->height > dst_tex->height &&
             src_surf->width == dst_tex->width);
        const bool is_tile_sized =
            !is_half_res_upgraded &&
            (tiling_count_ > 1 && has_valid_sr &&
             (dst_tex->height < src_surf->height || dst_tex->width < src_surf->width));
        const int single_tile =
            is_tile_sized ? ((pred_mask_ == 0x3u) ? 0 : (pred_mask_ == 0xCu ? 1 : -1)) : -1;
        ID3D12Resource* target_res = dst_tex->resource.Get();
        D3D12_RESOURCE_STATES* target_state = &dst_tex->state;
        uint32_t target_w = ddesc_w;
        uint32_t target_h = ddesc_h;
        DXGI_FORMAT target_fmt = ddesc_fmt;
        if (is_half_res_upgraded) {
          dst_tex->has_tile_variants = true;
          if (ddesc_h < sdesc_h) {
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC frd = dst_tex->resource->GetDesc();
            frd.Width = sdesc_w;
            frd.Height = sdesc_h;
            frd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            ComPtr<ID3D12Resource> full_res;
            if (SUCCEEDED(backend.device()->CreateCommittedResource(
                    &hp, D3D12_HEAP_FLAG_NONE, &frd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                    IID_PPV_ARGS(&full_res)))) {
              backend.TrackFrameResource(std::move(dst_tex->resource));
              dst_tex->resource = std::move(full_res);
              dst_tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
              dst_tex->res_format = frd.Format;
              dst_tex->res_w = static_cast<uint32_t>(frd.Width);
              dst_tex->res_h = frd.Height;
              dst_tex->res_flags = frd.Flags;
              if (!dst_tex->srv.valid()) dst_tex->srv = backend.AllocateSrv();
              if (dst_tex->srv.valid()) {
                D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
                srvd.Format = frd.Format;
                srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srvd.Texture2D.MipLevels = 1;
                backend.device()->CreateShaderResourceView(dst_tex->resource.Get(), &srvd, dst_tex->srv.cpu);
              }
              if (dst_tex->rtv.valid()) {
                backend.device()->CreateRenderTargetView(dst_tex->resource.Get(), nullptr, dst_tex->rtv.cpu);
              }
              ddesc_w = dst_tex->res_w;
              ddesc_h = dst_tex->res_h;
              ddesc_fmt = dst_tex->res_format;
              ddesc_flags = dst_tex->res_flags;
              target_res = dst_tex->resource.Get();
              target_state = &dst_tex->state;
              target_w = ddesc_w;
              target_h = ddesc_h;
              target_fmt = ddesc_fmt;
            }
          }
        } else if (single_tile >= 0) {
          dst_tex->has_tile_variants = true;
          // Upgrade base resource to full-screen RT dimensions (e.g. 1280x720) so Tile 0 + Tile 1
          // stitch seamlessly at their source coordinates (0, 0) and (0, 480).
          if (ddesc_w < sdesc_w || ddesc_h < sdesc_h) {
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC frd = dst_tex->resource->GetDesc();
            frd.Width = sdesc_w;
            frd.Height = sdesc_h;
            frd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            ComPtr<ID3D12Resource> full_res;
            if (SUCCEEDED(backend.device()->CreateCommittedResource(
                    &hp, D3D12_HEAP_FLAG_NONE, &frd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                    IID_PPV_ARGS(&full_res)))) {
              backend.TrackFrameResource(std::move(dst_tex->resource));
              dst_tex->resource = std::move(full_res);
              dst_tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
              dst_tex->res_format = frd.Format;
              dst_tex->res_w = static_cast<uint32_t>(frd.Width);
              dst_tex->res_h = frd.Height;
              dst_tex->res_flags = frd.Flags;
              if (!dst_tex->srv.valid()) dst_tex->srv = backend.AllocateSrv();
              if (dst_tex->srv.valid()) {
                D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
                srvd.Format = frd.Format;
                srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srvd.Texture2D.MipLevels = 1;
                backend.device()->CreateShaderResourceView(dst_tex->resource.Get(), &srvd, dst_tex->srv.cpu);
              }
              if (dst_tex->rtv.valid()) {
                backend.device()->CreateRenderTargetView(dst_tex->resource.Get(), nullptr, dst_tex->rtv.cpu);
              }
              ddesc_w = dst_tex->res_w;
              ddesc_h = dst_tex->res_h;
              ddesc_fmt = dst_tex->res_format;
              ddesc_flags = dst_tex->res_flags;
              target_res = dst_tex->resource.Get();
              target_state = &dst_tex->state;
              target_w = ddesc_w;
              target_h = ddesc_h;
              target_fmt = ddesc_fmt;
            }
          }
          auto& tv = dst_tex->tile_variants[single_tile];
          if (!tv.resource) {
            D3D12_HEAP_PROPERTIES hp{};
            hp.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC trd = dst_tex->resource->GetDesc();
            trd.Width = src_surf->scaled ? ScaleX(dst_tex->width) : dst_tex->width;
            trd.Height = src_surf->scaled ? ScaleY(dst_tex->height) : dst_tex->height;
            trd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            if (SUCCEEDED(backend.device()->CreateCommittedResource(
                    &hp, D3D12_HEAP_FLAG_NONE, &trd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                    IID_PPV_ARGS(&tv.resource)))) {
              tv.state = D3D12_RESOURCE_STATE_COPY_DEST;
              tv.res_format = trd.Format;
              tv.res_w = static_cast<uint32_t>(trd.Width);
              tv.res_h = trd.Height;
              tv.res_flags = trd.Flags;
              if (!tv.srv.valid()) tv.srv = backend.AllocateSrv();
              if (tv.srv.valid()) {
                D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
                srvd.Format = trd.Format;
                srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srvd.Texture2D.MipLevels = 1;
                backend.device()->CreateShaderResourceView(tv.resource.Get(), &srvd, tv.srv.cpu);
              }
            }
          }
          if (tv.resource) {
            target_res = tv.resource.Get();
            target_state = &tv.state;
            target_w = tv.res_w;
            target_h = tv.res_h;
            target_fmt = tv.res_format;
          }
        }
        {
          const uint32_t prof_res_idx = backend.GpuProfBeginResolve(1u);
          D3D12_RESOURCE_BARRIER rbars[2]{};
          uint32_t rbc = 0;
          if (src_surf->state != D3D12_RESOURCE_STATE_COPY_SOURCE) {
            rbars[rbc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            rbars[rbc].Transition.pResource = src_surf->resource.Get();
            rbars[rbc].Transition.StateBefore = src_surf->state;
            rbars[rbc].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            rbars[rbc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            src_surf->state = D3D12_RESOURCE_STATE_COPY_SOURCE;
            ++rbc;
          }
          if (*target_state != D3D12_RESOURCE_STATE_COPY_DEST) {
            rbars[rbc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            rbars[rbc].Transition.pResource = target_res;
            rbars[rbc].Transition.StateBefore = *target_state;
            rbars[rbc].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
            rbars[rbc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            *target_state = D3D12_RESOURCE_STATE_COPY_DEST;
            ++rbc;
          }
          if (rbc > 0) {
            backend.GpuProfAddBarrierCall(rbc);
            backend.cmd()->ResourceBarrier(rbc, rbars);
          }
          if (has_valid_sr && !is_half_res_upgraded) {
            const UINT sw = sdesc_w;
            const UINT sh = sdesc_h;
            const UINT dw = target_w;
            const UINT dh = target_h;
            UINT sx0 = static_cast<UINT>(std::clamp<int32_t>(sr_l, 0, static_cast<int32_t>(sw)));
            UINT sy0 = static_cast<UINT>(std::clamp<int32_t>(sr_t, 0, static_cast<int32_t>(sh)));
            UINT sx1 = static_cast<UINT>(std::clamp<int32_t>(sr_r, 0, static_cast<int32_t>(sw)));
            UINT sy1 = static_cast<UINT>(std::clamp<int32_t>(sr_b, 0, static_cast<int32_t>(sh)));
            UINT dx0 = static_cast<UINT>(std::clamp<int32_t>(dp_x, 0, static_cast<int32_t>(dw)));
            UINT dy0 = static_cast<UINT>(std::clamp<int32_t>(dp_y, 0, static_cast<int32_t>(dh)));
            UINT cw = std::min(sx1 > sx0 ? sx1 - sx0 : 0u, dw > dx0 ? dw - dx0 : 0u);
            UINT ch = std::min(sy1 > sy0 ? sy1 - sy0 : 0u, dh > dy0 ? dh - dy0 : 0u);
            if (cw > 0 && ch > 0) {
              D3D12_TEXTURE_COPY_LOCATION src_loc{};
              src_loc.pResource = src_surf->resource.Get();
              src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
              src_loc.SubresourceIndex = 0;
              D3D12_TEXTURE_COPY_LOCATION dst_loc{};
              dst_loc.pResource = target_res;
              dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
              dst_loc.SubresourceIndex = 0;
              D3D12_BOX box{sx0, sy0, 0, sx0 + cw, sy0 + ch, 1};
              backend.cmd()->CopyTextureRegion(&dst_loc, dx0, dy0, 0, &src_loc, &box);
              if (single_tile >= 0 && target_res != dst_tex->resource.Get()) {
                // Stitch this tile at its screen-space origin (sx0, sy0) in the full-screen base
                // resource so unpredicated world passes sample the exact pixel across all 720 rows.
                const UINT fw = ddesc_w;
                const UINT fh = ddesc_h;
                const UINT fcw = std::min(cw, fw > sx0 ? fw - sx0 : 0u);
                const UINT fch = std::min(ch, fh > sy0 ? fh - sy0 : 0u);
                if (fcw > 0 && fch > 0) {
                  backend.TransitionResource(dst_tex->resource.Get(), dst_tex->state,
                                             D3D12_RESOURCE_STATE_COPY_DEST);
                  dst_tex->state = D3D12_RESOURCE_STATE_COPY_DEST;
                  dst_loc.pResource = dst_tex->resource.Get();
                  D3D12_BOX fbox{sx0, sy0, 0, sx0 + fcw, sy0 + fch, 1};
                  backend.cmd()->CopyTextureRegion(&dst_loc, sx0, sy0, 0, &src_loc, &fbox);
                  backend.TransitionResource(dst_tex->resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                                             D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
                  dst_tex->state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                }
              }
            }
          } else {
            if (target_w == sdesc_w && target_h == sdesc_h && target_fmt == sdesc_fmt) {
              D3D12_TEXTURE_COPY_LOCATION src_loc{};
              src_loc.pResource = src_surf->resource.Get();
              src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
              src_loc.SubresourceIndex = 0;
              D3D12_TEXTURE_COPY_LOCATION dst_loc{};
              dst_loc.pResource = target_res;
              dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
              dst_loc.SubresourceIndex = 0;
              backend.cmd()->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
            }
          }
          // For upgraded half-res tiled targets (640x242 / 640x120 -> 640x360), also snapshot the
          // active tile slice into tile_variants[hr_tile] so predicated Tile 1 readers sample rows
          // 480..720 directly instead of having bit 29 rescale tile-local UVs into rows 0..484.
          if (is_half_res_upgraded && tiling_count_ > 1) {
            const int hr_tile = (pred_mask_ == 0x3u) ? 0 : (pred_mask_ == 0xCu ? 1 : -1);
            if (hr_tile >= 0) {
              const uint32_t sw = sdesc_w;
              const uint32_t sh = sdesc_h;
              const uint32_t tv_y0 =
                  (hr_tile == 1 && tile_rects_[1].top > 0)
                      ? static_cast<uint32_t>(
                            std::lround((tile_rects_[1].top / 2.0) * src_surf->scale_y))
                      : 0u;
              const uint32_t tv_h =
                  (hr_tile == 1)
                      ? (sh > tv_y0 ? sh - tv_y0 : 0u)
                      : std::min(sh, src_surf->scaled ? ScaleY(dst_tex->height) : dst_tex->height);
              if (sw > 0 && tv_h > 0 && tv_y0 + tv_h <= sh) {
                auto& tv = dst_tex->tile_variants[hr_tile];
                if (tv.resource) {
                  if (tv.res_w != sw || tv.res_h != tv_h || tv.res_format != sdesc_fmt) {
                    backend.TrackFrameResource(std::move(tv.resource));
                    tv.state = D3D12_RESOURCE_STATE_COMMON;
                    tv.res_w = 0;
                    tv.res_h = 0;
                    tv.res_format = DXGI_FORMAT_UNKNOWN;
                    tv.res_flags = D3D12_RESOURCE_FLAG_NONE;
                  }
                }
                if (!tv.resource) {
                  D3D12_HEAP_PROPERTIES hp{};
                  hp.Type = D3D12_HEAP_TYPE_DEFAULT;
                  D3D12_RESOURCE_DESC trd = dst_tex->resource->GetDesc();
                  trd.Width = sw;
                  trd.Height = tv_h;
                  trd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
                  if (SUCCEEDED(backend.device()->CreateCommittedResource(
                          &hp, D3D12_HEAP_FLAG_NONE, &trd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                          IID_PPV_ARGS(&tv.resource)))) {
                    tv.state = D3D12_RESOURCE_STATE_COPY_DEST;
                    tv.res_format = trd.Format;
                    tv.res_w = static_cast<uint32_t>(trd.Width);
                    tv.res_h = trd.Height;
                    tv.res_flags = trd.Flags;
                    if (!tv.srv.valid()) tv.srv = backend.AllocateSrv();
                    if (tv.srv.valid()) {
                      D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
                      srvd.Format = trd.Format;
                      srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                      srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                      srvd.Texture2D.MipLevels = 1;
                      backend.device()->CreateShaderResourceView(tv.resource.Get(), &srvd, tv.srv.cpu);
                    }
                  }
                }
                if (tv.resource) {
                  backend.TransitionResource(tv.resource.Get(), tv.state,
                                             D3D12_RESOURCE_STATE_COPY_DEST);
                  tv.state = D3D12_RESOURCE_STATE_COPY_DEST;
                  D3D12_TEXTURE_COPY_LOCATION src_loc{};
                  src_loc.pResource = src_surf->resource.Get();
                  src_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                  src_loc.SubresourceIndex = 0;
                  D3D12_TEXTURE_COPY_LOCATION dst_loc{};
                  dst_loc.pResource = tv.resource.Get();
                  dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                  dst_loc.SubresourceIndex = 0;
                  D3D12_BOX box{0u, tv_y0, 0u, sw, tv_y0 + tv_h, 1u};
                  backend.cmd()->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, &box);
                  D3D12_RESOURCE_BARRIER end_bars[2]{};
                  end_bars[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                  end_bars[0].Transition.pResource = tv.resource.Get();
                  end_bars[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
                  end_bars[0].Transition.StateAfter = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                  end_bars[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                  tv.state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                  UINT ebc = 1u;
                  if (*target_state == D3D12_RESOURCE_STATE_COPY_DEST &&
                      target_res != tv.resource.Get()) {
                    end_bars[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    end_bars[1].Transition.pResource = target_res;
                    end_bars[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
                    end_bars[1].Transition.StateAfter = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                    end_bars[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                    *target_state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
                    ebc = 2u;
                  }
                  backend.GpuProfAddBarrierCall(ebc);
                  backend.cmd()->ResourceBarrier(ebc, end_bars);
                }
              }
            }
          }
          if (*target_state != D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE) {
            backend.TransitionResource(target_res, *target_state,
                                       D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
            *target_state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          }
          if (g_dump_resolve_frame) {
            REXLOG_INFO(
                "RESOLVE_DUMP[{}] COPY src=0x{:08X}(gen={} {}x{} f{}) dst=0x{:08X}({}x{} f{}) "
                "sr=[{},{},{},{}] dp=[{},{}] fl=0x{:X} tc={} pm=0x{:X} st={} hr={} dr_gap={}",
                g_dump_resolve_idx++, src_addr, src_surf->content_gen, sdesc_w, sdesc_h,
                static_cast<uint32_t>(sdesc_fmt), dest_tex_addr, ddesc_w, ddesc_h,
                static_cast<uint32_t>(ddesc_fmt), sr_l, sr_t, sr_r, sr_b, dp_x, dp_y, flags,
                tiling_count_, pred_mask_, single_tile, is_half_res_upgraded ? 1 : 0,
                g_dump_draw_count_since_res);
            g_dump_draw_count_since_res = 0;
            g_dump_next_draw_after_resolve = true;
          }
          if (tiling_count_ <= 1u && !dst_tex->has_tile_variants) {
            dst_tex->last_res_src_addr = src_addr;
            dst_tex->last_res_src_gen = src_surf->content_gen;
            dst_tex->last_res_src_w = sdesc_w;
            dst_tex->last_res_src_h = sdesc_h;
            dst_tex->last_res_sr[0] = sr_l;
            dst_tex->last_res_sr[1] = sr_t;
            dst_tex->last_res_sr[2] = sr_r;
            dst_tex->last_res_sr[3] = sr_b;
            dst_tex->last_res_dp[0] = dp_x;
            dst_tex->last_res_dp[1] = dp_y;
            dst_tex->last_res_is_depth = 0u;
            dst_tex->last_res_valid = true;
          } else {
            dst_tex->last_res_valid = false;
          }
          backend.GpuProfEndResolve(prof_res_idx);
        }
        dst_tex->gpu_owned = true;
        dst_tex->resolve_gen = ++tex_resolve_seq_;
        dst_tex->uploaded_hash = 0x5245534F4C564544ull;
        bool alias_changed = false;
        if (dst_tex->data_addr) {
          auto rit = resolved_by_data_addr_.find(dst_tex->data_addr);
          if (rit == resolved_by_data_addr_.end() || rit->second != dest_tex_addr) {
            resolved_by_data_addr_[dst_tex->data_addr] = dest_tex_addr;
            if (dst_tex->data_addr < resolved_data_addr_min_) {
              resolved_data_addr_min_ = dst_tex->data_addr;
            }
            if (dst_tex->data_addr > resolved_data_addr_max_) {
              resolved_data_addr_max_ = dst_tex->data_addr;
            }
            alias_changed = true;
          }
        }
        if (alias_changed || is_depth_resolve || dst_tex->has_tile_variants) {
          ++resolve_gen_counter_;
        }
        if (!is_depth_resolve) last_resolved_tex_ = dest_tex_addr;
      } else if (src_surf->srv.valid()) {
        // Format/depth/resolution mismatch: re-create dst_tex as RT if needed and fullscreen-blit!
        bool recreated_dst = false;
        if (!dst_tex->rtv.valid() ||
            (ddesc_flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) == 0) {
          D3D12_HEAP_PROPERTIES hp{};
          hp.Type = D3D12_HEAP_TYPE_DEFAULT;
          D3D12_RESOURCE_DESC rd = dst_tex->resource->GetDesc();
          if (is_depth_resolve || rd.Format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS) {
            rd.Format = DXGI_FORMAT_R32_FLOAT;
          } else if (rd.Format >= DXGI_FORMAT_BC1_TYPELESS && rd.Format <= DXGI_FORMAT_BC5_SNORM) {
            rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
          }
          rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
          ComPtr<ID3D12Resource> new_res;
          if (SUCCEEDED(backend.device()->CreateCommittedResource(
                  &hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                  IID_PPV_ARGS(&new_res)))) {
            backend.TrackFrameResource(std::move(dst_tex->resource));
            dst_tex->resource = std::move(new_res);
            dst_tex->state = D3D12_RESOURCE_STATE_RENDER_TARGET;
            dst_tex->res_format = rd.Format;
            dst_tex->res_w = static_cast<uint32_t>(rd.Width);
            dst_tex->res_h = rd.Height;
            dst_tex->res_flags = rd.Flags;
            ddesc_w = dst_tex->res_w;
            ddesc_h = dst_tex->res_h;
            ddesc_fmt = dst_tex->res_format;
            ddesc_flags = dst_tex->res_flags;
            recreated_dst = true;
            if (!dst_tex->srv.valid()) dst_tex->srv = backend.AllocateSrv();
            if (dst_tex->srv.valid()) {
              D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
              srvd.Format = rd.Format;
              srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
              srvd.Shader4ComponentMapping =
                  is_depth_resolve ? D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(0, 0, 0, 5)
                                   : D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
              srvd.Texture2D.MipLevels = 1;
              backend.device()->CreateShaderResourceView(dst_tex->resource.Get(), &srvd, dst_tex->srv.cpu);
            }
            if (!dst_tex->rtv.valid()) dst_tex->rtv = backend.AllocateRtv();
            if (dst_tex->rtv.valid()) {
              backend.device()->CreateRenderTargetView(dst_tex->resource.Get(), nullptr, dst_tex->rtv.cpu);
            }
          }
        }
        if (dst_tex->rtv.valid()) {
          const uint32_t prof_res_idx = backend.GpuProfBeginResolve(2u);
          D3D12_RESOURCE_BARRIER rbars[2]{};
          uint32_t rbc = 0;
          if (src_surf->state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
            rbars[rbc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            rbars[rbc].Transition.pResource = src_surf->resource.Get();
            rbars[rbc].Transition.StateBefore = src_surf->state;
            rbars[rbc].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            rbars[rbc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            src_surf->state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            ++rbc;
          }
          if (dst_tex->state != D3D12_RESOURCE_STATE_RENDER_TARGET) {
            rbars[rbc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            rbars[rbc].Transition.pResource = dst_tex->resource.Get();
            rbars[rbc].Transition.StateBefore = dst_tex->state;
            rbars[rbc].Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            rbars[rbc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            dst_tex->state = D3D12_RESOURCE_STATE_RENDER_TARGET;
            ++rbc;
          }
          if (rbc > 0) {
            backend.GpuProfAddBarrierCall(rbc);
            backend.cmd()->ResourceBarrier(rbc, rbars);
          }
          const uint32_t sw = sdesc_w;
          const uint32_t sh = sdesc_h;
          const uint32_t dw = ddesc_w;
          const uint32_t dh = ddesc_h;
          uint32_t dst_x = 0, dst_y = 0, dst_w = dw, dst_h = dh;
          float u0 = 0.0f, v0 = 0.0f, du = 1.0f, dv = 1.0f;
          const bool is_half_res_upgraded =
              (src_surf->tile_height > 0u && src_surf->height > dst_tex->height &&
               src_surf->width == dst_tex->width);
          const float hr_sy = src_surf->scaled ? src_surf->scale_y : 1.0f;
          const uint32_t hr_y_off =
              (is_half_res_upgraded && tiling_count_ > 1u && pred_mask_ == 0xCu &&
               tile_rects_[1].top > 0)
                  ? static_cast<uint32_t>(std::lround((tile_rects_[1].top / 2.0) * hr_sy))
                  : 0u;
          // For same-size depth resolves with sr_origin == dp_origin (e.g. shadow cascades
          // resolving a tight caster bounding box from a cleared 1024x1024 DSV), blit the full
          // surface so cleared border texels (1.0) are preserved in dst_tex instead of 0.0.
          const bool same_size_in_place =
              (is_depth_resolve && sw == dw && sh == dh && tiling_count_ <= 1 &&
               (!has_valid_sr || (sr_l == dp_x && sr_t == dp_y)));
          if (!same_size_in_place && (has_valid_sr || dp_x > 0 || dp_y > 0 || is_half_res_upgraded)) {
            const uint32_t dx0 =
                static_cast<uint32_t>(std::clamp<int32_t>(dp_x, 0, static_cast<int32_t>(dw)));
            const uint32_t dy0 =
                static_cast<uint32_t>(std::clamp<int32_t>(dp_y, 0, static_cast<int32_t>(dh)));
            const uint32_t sx0 = has_valid_sr
                                     ? static_cast<uint32_t>(std::clamp<int32_t>(sr_l, 0, static_cast<int32_t>(sw)))
                                     : 0u;
            const uint32_t base_sy0 =
                has_valid_sr
                    ? static_cast<uint32_t>(std::clamp<int32_t>(sr_t, 0, static_cast<int32_t>(sh)))
                    : 0u;
            const uint32_t sx1 = has_valid_sr
                                     ? static_cast<uint32_t>(std::clamp<int32_t>(sr_r, 0, static_cast<int32_t>(sw)))
                                     : std::min(sw, dw > dx0 ? dw - dx0 : 0u);
            const uint32_t base_sy1 =
                has_valid_sr
                    ? static_cast<uint32_t>(std::clamp<int32_t>(sr_b, 0, static_cast<int32_t>(sh)))
                    : std::min(sh, dh > dy0 ? dh - dy0 : 0u);
            const uint32_t apply_y_off = (hr_y_off > 0u && base_sy0 < hr_y_off) ? hr_y_off : 0u;
            const uint32_t sy0 = std::min(sh, base_sy0 + apply_y_off);
            const uint32_t sy1 = std::min(sh, base_sy1 + apply_y_off);
            const uint32_t cw = std::min(sx1 > sx0 ? sx1 - sx0 : 0u, dw > dx0 ? dw - dx0 : 0u);
            const uint32_t ch = std::min(sy1 > sy0 ? sy1 - sy0 : 0u, dh > dy0 ? dh - dy0 : 0u);
            if (cw > 0 && ch > 0 && sw > 0 && sh > 0) {
              dst_x = dx0;
              dst_y = dy0;
              dst_w = cw;
              dst_h = ch;
              u0 = static_cast<float>(sx0) / static_cast<float>(sw);
              v0 = static_cast<float>(sy0) / static_cast<float>(sh);
              du = static_cast<float>(cw) / static_cast<float>(sw);
              dv = static_cast<float>(ch) / static_cast<float>(sh);
            }
          }
          BlitSrvToTarget(src_surf->srv, dst_tex->rtv.cpu, dst_w, dst_h, ddesc_fmt,
                          dst_x, dst_y, u0, v0, du, dv, is_depth_resolve);
          backend.TransitionResource(dst_tex->resource.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                                     D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
          dst_tex->state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          if (g_dump_resolve_frame) {
            REXLOG_INFO(
                "RESOLVE_DUMP[{}] BLIT src=0x{:08X}(gen={} {}x{} f{}) dst=0x{:08X}({}x{} f{}) "
                "dw={} dh={} sr=[{},{},{},{}] dp=[{},{}] fl=0x{:X} tc={} pm=0x{:X} d={}",
                g_dump_resolve_idx++, src_addr, src_surf->content_gen, sdesc_w, sdesc_h,
                static_cast<uint32_t>(sdesc_fmt), dest_tex_addr, ddesc_w, ddesc_h,
                static_cast<uint32_t>(ddesc_fmt), dst_w, dst_h, sr_l, sr_t, sr_r, sr_b, dp_x, dp_y,
                flags, tiling_count_, pred_mask_, is_depth_resolve ? 1 : 0);
          }
          if (tiling_count_ <= 1u && !dst_tex->has_tile_variants) {
            dst_tex->last_res_src_addr = src_addr;
            dst_tex->last_res_src_gen = src_surf->content_gen;
            dst_tex->last_res_src_w = sdesc_w;
            dst_tex->last_res_src_h = sdesc_h;
            dst_tex->last_res_sr[0] = sr_l;
            dst_tex->last_res_sr[1] = sr_t;
            dst_tex->last_res_sr[2] = sr_r;
            dst_tex->last_res_sr[3] = sr_b;
            dst_tex->last_res_dp[0] = dp_x;
            dst_tex->last_res_dp[1] = dp_y;
            dst_tex->last_res_is_depth = static_cast<uint8_t>(is_depth_resolve ? 1 : 0);
            dst_tex->last_res_valid = true;
          } else {
            dst_tex->last_res_valid = false;
          }
          backend.GpuProfEndResolve(prof_res_idx);
          dst_tex->gpu_owned = true;
          dst_tex->resolve_gen = ++tex_resolve_seq_;
          dst_tex->uploaded_hash = 0x5245534F4C564544ull;
          bool alias_changed = false;
          if (dst_tex->data_addr) {
            auto rit = resolved_by_data_addr_.find(dst_tex->data_addr);
            if (rit == resolved_by_data_addr_.end() || rit->second != dest_tex_addr) {
              resolved_by_data_addr_[dst_tex->data_addr] = dest_tex_addr;
              if (dst_tex->data_addr < resolved_data_addr_min_) {
                resolved_data_addr_min_ = dst_tex->data_addr;
              }
              if (dst_tex->data_addr > resolved_data_addr_max_) {
                resolved_data_addr_max_ = dst_tex->data_addr;
              }
              alias_changed = true;
            }
          }
          if (alias_changed || recreated_dst || is_depth_resolve || dst_tex->has_tile_variants) {
            ++resolve_gen_counter_;
          }
          if (!is_depth_resolve) last_resolved_tex_ = dest_tex_addr;
        }
      }
    }
  }

  // Optional post-resolve clear: defer until the last predicated tile ONLY for full-screen
  // expanded tiled surfaces (e.g. 1280x720 lighting/G-buffer) so earlier tiles don't wipe the
  // shared RT before Tile 1 copies its sub-rect. Non-expanded half-res tile targets (e.g.
  // 640x242 volumetric light buffer 0x307AF000) MUST clear immediately so downsampled normals
  // don't bleed into the subsequent additive volumetric light pass as red/green rectangles!
  const bool defer_tiled_clear =
      is_non_last_tile && src_surf && src_surf->width >= guest_width_ && src_surf->height >= guest_height_;

  // Apply post-process Ambient Occlusion and temporal Anti-Aliasing (DLAA / FSRAA / XeSS AA)
  // directly to the resolved main 3D scene color (before HUD, minimap, and pause menu are drawn)
  // while the full-precision 3D depth buffer is still intact prior to the post-resolve clear.
  // Running temporal AA pre-HUD prevents camera motion vectors from ghosting/smearing 2D HUD elements.
  const auto ao_mode =
      static_cast<AmbientOcclusionMode>(ao_preset_.load(std::memory_order_acquire));
  const auto aa_mode =
      static_cast<AntiAliasingMode>(aa_preset_.load(std::memory_order_acquire));
  const float sharpness = GetSharpnessAmount();
  const bool want_pre_hud_ao = (ao_mode != AmbientOcclusionMode::kOff && !cur_frame_ao_applied_);
  const bool want_pre_hud_aa =
      ((aa_mode == AntiAliasingMode::kDlaa || aa_mode == AntiAliasingMode::kFsraa ||
        aa_mode == AntiAliasingMode::kXessAa) &&
       !cur_frame_aa_applied_);
  const bool want_pre_hud_sharp =
      (aa_mode == AntiAliasingMode::kOff && sharpness > 0.001f && !cur_frame_sharp_applied_);
  if ((want_pre_hud_ao || want_pre_hud_aa || want_pre_hud_sharp) && cur_frame_has_vp_ &&
      !is_depth_resolve && !skip_tile_resolve && !defer_tiled_clear &&
      (flags & D3DRESOLVE_CLEARRENDERTARGET) != 0 &&
      src_surf && src_surf->resource && dst_tex && dst_tex->resource && dst_tex->srv.valid() &&
      !dst_tex->has_tile_variants &&
      src_surf->width == guest_width_ && src_surf->height == guest_height_ &&
      dst_tex->width == guest_width_ && dst_tex->height == guest_height_) {
    const uint32_t ds_addr = depth_stencil_ ? depth_stencil_ : cur_frame_depth_surf_;
    auto dit = ds_addr ? surfaces_.find(ds_addr) : surfaces_.end();
    if (dit != surfaces_.end() && dit->second.resource && dit->second.srv.valid() &&
        dst_tex->res_format == DXGI_FORMAT_R8G8B8A8_UNORM &&
        dit->second.phys_width == dst_tex->res_w &&
        dit->second.phys_height == dst_tex->res_h) {
      GuestSurface* depth_s = &dit->second;
      const D3D12_RESOURCE_STATES prev_depth_state = depth_s->state;
      if (depth_s->state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
        backend.TransitionResource(depth_s->resource.Get(), depth_s->state,
                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        depth_s->state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
      }

      const auto aoaa_cpu_t0 = backend.gpu_prof_enabled()
                                   ? std::chrono::steady_clock::now()
                                   : std::chrono::steady_clock::time_point{};
      ID3D12Resource* cur_post_res = dst_tex->resource.Get();
      DescriptorHandle cur_post_srv = dst_tex->srv;
      ID3D12Resource* final_post_out = nullptr;

      if (want_pre_hud_ao) {
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAoStart);
        AOPassInputs ao_in{};
        ao_in.color_res = cur_post_res;
        ao_in.color_srv = cur_post_srv;
        ao_in.width = dst_tex->res_w;
        ao_in.height = dst_tex->res_h;
        ao_in.depth_res = depth_s->resource.Get();
        ao_in.depth_srv = depth_s->srv;
        ao_in.depth_width = depth_s->phys_width;
        ao_in.depth_height = depth_s->phys_height;
        ExtractPerspectiveParams(cur_frame_vp_, &ao_in);

        ID3D12Resource* ao_out_res = nullptr;
        DescriptorHandle ao_srv = ao_pass_.Apply(ao_mode, ao_in, &ao_out_res);
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAoEnd);
        if (ao_srv.valid() && ao_out_res) {
          cur_post_res = ao_out_res;
          cur_post_srv = ao_srv;
          final_post_out = ao_out_res;
          cur_frame_ao_applied_ = true;
        }
      }

      if (want_pre_hud_aa) {
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAaStart);
        // RunDlaa expects inputs.color_res in PIXEL_SHADER_RESOURCE before transitioning to
        // NON_PIXEL_SHADER_RESOURCE; dst_tex starts in ALL_SHADER_RESOURCE after Resolve.
        if (cur_post_res == dst_tex->resource.Get() &&
            dst_tex->state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
          backend.TransitionResource(dst_tex->resource.Get(), dst_tex->state,
                                     D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
          dst_tex->state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        }
        AAPassInputs aa_in{};
        aa_in.color_res = cur_post_res;
        aa_in.color_srv = cur_post_srv;
        aa_in.width = dst_tex->res_w;
        aa_in.height = dst_tex->res_h;
        aa_in.jitter_x = dlaa_jitter_x_;
        aa_in.jitter_y = dlaa_jitter_y_;
        aa_in.reset_history = aa_reset_history_.exchange(false, std::memory_order_acq_rel);
        aa_in.sharpness = sharpness;
        aa_in.depth_res = depth_s->resource.Get();
        aa_in.depth_srv = depth_s->srv;
        aa_in.depth_width = depth_s->phys_width;
        aa_in.depth_height = depth_s->phys_height;
        if (prev_frame_has_vp_) {
          float inv_cur[16]{};
          if (InvertMat4(cur_frame_vp_, inv_cur)) {
            for (int r = 0; r < 4; ++r) {
              for (int c = 0; c < 4; ++c) {
                double s = 0.0;
                for (int k = 0; k < 4; ++k) {
                  s += static_cast<double>(prev_frame_vp_[r * 4 + k]) *
                       static_cast<double>(inv_cur[k * 4 + c]);
                }
                aa_in.cur_to_prev_clip[r * 4 + c] = static_cast<float>(s);
              }
            }
            aa_in.has_valid_reproj = true;
          }
        }
        ID3D12Resource* aa_out_res = nullptr;
        DescriptorHandle aa_srv = aa_pass_.Apply(aa_mode, aa_in, &aa_out_res);
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAaEnd);
        if (aa_srv.valid() && aa_out_res) {
          final_post_out = aa_out_res;
          cur_frame_aa_applied_ = true;
          cur_frame_sharp_applied_ = (sharpness > 0.001f);
        }
      } else if (want_pre_hud_sharp) {
        if (cur_post_res == dst_tex->resource.Get() &&
            dst_tex->state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
          backend.TransitionResource(dst_tex->resource.Get(), dst_tex->state,
                                     D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
          dst_tex->state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        }
        ID3D12Resource* sharp_out_res = nullptr;
        DescriptorHandle sharp_srv = aa_pass_.ApplySharpness(
            cur_post_res, cur_post_srv, dst_tex->res_w, dst_tex->res_h,
            sharpness, &sharp_out_res);
        if (sharp_srv.valid() && sharp_out_res) {
          final_post_out = sharp_out_res;
          cur_frame_sharp_applied_ = true;
        }
      }

      if (final_post_out) {
        dst_tex->last_res_valid = false;
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kPostCopyStart);
        D3D12_RESOURCE_BARRIER pb[3]{};
        pb[0].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        pb[0].Transition.pResource = final_post_out;
        pb[0].Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        pb[0].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        pb[0].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        pb[1].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        pb[1].Transition.pResource = dst_tex->resource.Get();
        pb[1].Transition.StateBefore = dst_tex->state;
        pb[1].Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
        pb[1].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        backend.GpuProfAddBarrierCall(2u);
        backend.cmd()->ResourceBarrier(2u, pb);
        backend.cmd()->CopyResource(dst_tex->resource.Get(), final_post_out);
        UINT pc = 2u;
        pb[0].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        pb[0].Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        pb[1].Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        pb[1].Transition.StateAfter = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
        dst_tex->state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
        if (depth_s->state != prev_depth_state) {
          pb[pc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          pb[pc].Transition.pResource = depth_s->resource.Get();
          pb[pc].Transition.StateBefore = depth_s->state;
          pb[pc].Transition.StateAfter = prev_depth_state;
          pb[pc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          depth_s->state = prev_depth_state;
          ++pc;
        }
        backend.GpuProfAddBarrierCall(pc);
        backend.cmd()->ResourceBarrier(pc, pb);
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kPostCopyEnd);
      } else {
        D3D12_RESOURCE_BARRIER pb[2]{};
        UINT pc = 0u;
        if (dst_tex->state != D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE) {
          pb[pc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          pb[pc].Transition.pResource = dst_tex->resource.Get();
          pb[pc].Transition.StateBefore = dst_tex->state;
          pb[pc].Transition.StateAfter = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          pb[pc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          dst_tex->state = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
          ++pc;
        }
        if (depth_s->state != prev_depth_state) {
          pb[pc].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          pb[pc].Transition.pResource = depth_s->resource.Get();
          pb[pc].Transition.StateBefore = depth_s->state;
          pb[pc].Transition.StateAfter = prev_depth_state;
          pb[pc].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          depth_s->state = prev_depth_state;
          ++pc;
        }
        if (pc > 0u) {
          backend.GpuProfAddBarrierCall(pc);
          backend.cmd()->ResourceBarrier(pc, pb);
        }
      }
      xenos_root_bound_ = false;
      xenos_ia_bound_ = false;
      rt_state_valid_ = false;
      if (backend.gpu_prof_enabled()) {
        backend.GpuProfRecordAoAaCpu(static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - aoaa_cpu_t0)
                .count()));
      }
    }
  }

  if ((flags & (D3DRESOLVE_CLEARRENDERTARGET | D3DRESOLVE_CLEARDEPTHSTENCIL)) && !defer_tiled_clear) {
    constexpr uint32_t kClearTargetFlags[4] = {
        D3DCLEAR_TARGET0, D3DCLEAR_TARGET1, D3DCLEAR_TARGET2, D3DCLEAR_TARGET3};
    uint32_t cflags = 0;
    if (flags & D3DRESOLVE_CLEARRENDERTARGET) cflags |= kClearTargetFlags[rt_idx];
    if (flags & D3DRESOLVE_CLEARDEPTHSTENCIL) cflags |= D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
    uint32_t argb = 0;
    if (p.has_clear_color) {
      const float r = std::clamp(p.clear_color[0], 0.0f, 1.0f);
      const float g = std::clamp(p.clear_color[1], 0.0f, 1.0f);
      const float b = std::clamp(p.clear_color[2], 0.0f, 1.0f);
      const float a = std::clamp(p.clear_color[3], 0.0f, 1.0f);
      argb = (static_cast<uint32_t>(a * 255.0f) << 24) |
             (static_cast<uint32_t>(r * 255.0f) << 16) |
             (static_cast<uint32_t>(g * 255.0f) << 8) | static_cast<uint32_t>(b * 255.0f);
    }
    ClearFWorkerLocked(cflags, argb, clear_z, clear_stencil);
    if ((flags & D3DRESOLVE_CLEARRENDERTARGET) && render_targets_[rt_idx]) {
      if (auto* s = GetOrDiscoverSurface(render_targets_[rt_idx], false)) {
        s->cleared_by_resolve = true;
      }
    }
    if ((flags & D3DRESOLVE_CLEARDEPTHSTENCIL) && depth_stencil_) {
      if (auto* ds = GetOrDiscoverSurface(depth_stencil_, true)) {
        ds->cleared_by_resolve = true;
      }
    }
  }
}

bool NativeD3DDevice::EnsureBlitPipeline() {
  if (blit_ready_) return true;
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized()) return false;
  ID3D12Device* dev = backend.device();

  D3D12_DESCRIPTOR_RANGE1 srv_range{};
  srv_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  srv_range.NumDescriptors = 1;
  srv_range.BaseShaderRegister = 0;

  D3D12_DESCRIPTOR_RANGE1 samp_range{};
  samp_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  samp_range.NumDescriptors = 1;
  samp_range.BaseShaderRegister = 0;

  D3D12_ROOT_PARAMETER1 params[3]{};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[0].DescriptorTable.NumDescriptorRanges = 1;
  params[0].DescriptorTable.pDescriptorRanges = &srv_range;
  params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[1].DescriptorTable.NumDescriptorRanges = 1;
  params[1].DescriptorTable.pDescriptorRanges = &samp_range;
  params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  params[2].Constants.ShaderRegister = 0;
  params[2].Constants.RegisterSpace = 0;
  params[2].Constants.Num32BitValues = 4;
  params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

  D3D12_VERSIONED_ROOT_SIGNATURE_DESC rsd{};
  rsd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
  rsd.Desc_1_1.NumParameters = 3;
  rsd.Desc_1_1.pParameters = params;

  ComPtr<ID3DBlob> sig, err;
  if (FAILED(D3D12SerializeVersionedRootSignature(&rsd, &sig, &err))) return false;
  if (FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                                      IID_PPV_ARGS(&blit_root_sig_)))) {
    return false;
  }

  static const char* kBlitVs = R"HLSL(
cbuffer BlitRect : register(b0) { float4 g_UvRect; };
struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
VSOut main(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    o.uv = g_UvRect.xy + uv * g_UvRect.zw;
    return o;
}
)HLSL";
  static const char* kBlitPs = R"HLSL(
Texture2D<float4> g_Src : register(t0);
SamplerState g_Samp : register(s0);
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    return g_Src.Sample(g_Samp, uv);
}
)HLSL";
  blit_vs_dxil_ = ShaderCache::Instance().CompileHlsl(kBlitVs, false);
  blit_ps_dxil_ = ShaderCache::Instance().CompileHlsl(kBlitPs, true);
  if (blit_vs_dxil_.empty() || blit_ps_dxil_.empty()) return false;

  blit_ready_ = true;
  return true;
}

ID3D12PipelineState* NativeD3DDevice::GetBlitPso(DXGI_FORMAT rtv_format) {
  if (!EnsureBlitPipeline()) return nullptr;
  auto it = blit_psos_.find(static_cast<uint32_t>(rtv_format));
  if (it != blit_psos_.end()) return it->second.Get();

  D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
  pso.pRootSignature = blit_root_sig_.Get();
  pso.VS = {blit_vs_dxil_.data(), blit_vs_dxil_.size()};
  pso.PS = {blit_ps_dxil_.data(), blit_ps_dxil_.size()};
  pso.SampleMask = UINT_MAX;
  pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  pso.NumRenderTargets = 1;
  pso.RTVFormats[0] = rtv_format;
  pso.SampleDesc.Count = 1;
  pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  ComPtr<ID3D12PipelineState> out;
  if (FAILED(D3D12Backend::Instance().device()->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&out)))) {
    return nullptr;
  }
  blit_psos_[static_cast<uint32_t>(rtv_format)] = out;
  return out.Get();
}

void NativeD3DDevice::SetGammaRamp(const uint8_t* guest_base, uint32_t ramp_addr) {
  std::array<uint16_t, 256 * 4> lut{};
  bool is_id = true;
  if (!guest_base || !ramp_addr) {
    for (uint32_t i = 0; i < 256u; ++i) {
      const uint16_t v = static_cast<uint16_t>(i * 257u);
      lut[i * 4u + 0u] = v;
      lut[i * 4u + 1u] = v;
      lut[i * 4u + 2u] = v;
      lut[i * 4u + 3u] = 0xFFFFu;
    }
  } else {
    const uint8_t* src = guest_base + ramp_addr;
    for (uint32_t i = 0; i < 256u; ++i) {
      uint16_t r_be = 0, g_be = 0, b_be = 0;
      std::memcpy(&r_be, src + i * 2u, 2);
      std::memcpy(&g_be, src + 512u + i * 2u, 2);
      std::memcpy(&b_be, src + 1024u + i * 2u, 2);
      const uint16_t r = _byteswap_ushort(r_be);
      const uint16_t g = _byteswap_ushort(g_be);
      const uint16_t b = _byteswap_ushort(b_be);
      lut[i * 4u + 0u] = r;
      lut[i * 4u + 1u] = g;
      lut[i * 4u + 2u] = b;
      lut[i * 4u + 3u] = 0xFFFFu;
      const int exp_v = static_cast<int>(i * 257u);
      if (std::abs(static_cast<int>(r) - exp_v) > 16 ||
          std::abs(static_cast<int>(g) - exp_v) > 16 ||
          std::abs(static_cast<int>(b) - exp_v) > 16) {
        is_id = false;
      }
    }
  }
  bool changed = false;
  {
    std::lock_guard<std::mutex> lock(gamma_mutex_);
    if (std::memcmp(gamma_lut_rgba_.data(), lut.data(), sizeof(lut)) != 0) {
      gamma_lut_rgba_ = lut;
      gamma_is_identity_.store(is_id, std::memory_order_release);
      gamma_gen_.fetch_add(1u, std::memory_order_release);
      changed = true;
    }
  }
  if (changed) {
    static uint32_t s_gamma_logs = 0;
    if (s_gamma_logs < 32u) {
      ++s_gamma_logs;
      REXLOG_INFO("NativeD3DDevice: SetGammaRamp updated (identity={} mid={}/{}/{})",
                  is_id ? 1 : 0, lut[128 * 4 + 0], lut[128 * 4 + 1], lut[128 * 4 + 2]);
    }
  }
}

bool NativeD3DDevice::EnsureGammaBlitPipeline() {
  if (blit_gamma_ready_) return true;
  if (!EnsureBlitPipeline()) return false;
  auto& backend = D3D12Backend::Instance();
  ID3D12Device* dev = backend.device();

  D3D12_DESCRIPTOR_RANGE1 srv_src{};
  srv_src.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  srv_src.NumDescriptors = 1;
  srv_src.BaseShaderRegister = 0;

  D3D12_DESCRIPTOR_RANGE1 srv_lut{};
  srv_lut.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
  srv_lut.NumDescriptors = 1;
  srv_lut.BaseShaderRegister = 1;

  D3D12_DESCRIPTOR_RANGE1 samp_range{};
  samp_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  samp_range.NumDescriptors = 1;
  samp_range.BaseShaderRegister = 0;

  D3D12_ROOT_PARAMETER1 params[4]{};
  params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[0].DescriptorTable.NumDescriptorRanges = 1;
  params[0].DescriptorTable.pDescriptorRanges = &srv_src;
  params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[1].DescriptorTable.NumDescriptorRanges = 1;
  params[1].DescriptorTable.pDescriptorRanges = &srv_lut;
  params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  params[2].DescriptorTable.NumDescriptorRanges = 1;
  params[2].DescriptorTable.pDescriptorRanges = &samp_range;
  params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
  params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  params[3].Constants.ShaderRegister = 0;
  params[3].Constants.RegisterSpace = 0;
  params[3].Constants.Num32BitValues = 4;
  params[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

  D3D12_VERSIONED_ROOT_SIGNATURE_DESC rsd{};
  rsd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
  rsd.Desc_1_1.NumParameters = 4;
  rsd.Desc_1_1.pParameters = params;

  ComPtr<ID3DBlob> sig, err;
  if (FAILED(D3D12SerializeVersionedRootSignature(&rsd, &sig, &err))) return false;
  if (FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(),
                                      IID_PPV_ARGS(&blit_gamma_root_sig_)))) {
    return false;
  }

  static const char* kBlitGammaPs = R"HLSL(
Texture2D<float4> g_Src : register(t0);
Texture2D<float4> g_Lut : register(t1);
SamplerState g_Samp : register(s0);
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = saturate(g_Src.Sample(g_Samp, uv));
    float r = g_Lut.SampleLevel(g_Samp, float2((c.r * 255.0 + 0.5) / 256.0, 0.5), 0).r;
    float g = g_Lut.SampleLevel(g_Samp, float2((c.g * 255.0 + 0.5) / 256.0, 0.5), 0).g;
    float b = g_Lut.SampleLevel(g_Samp, float2((c.b * 255.0 + 0.5) / 256.0, 0.5), 0).b;
    return float4(r, g, b, c.a);
}
)HLSL";
  blit_gamma_ps_dxil_ = ShaderCache::Instance().CompileHlsl(kBlitGammaPs, true);
  if (blit_gamma_ps_dxil_.empty()) return false;
  blit_gamma_ready_ = true;
  return true;
}

ID3D12PipelineState* NativeD3DDevice::GetBlitGammaPso(DXGI_FORMAT rtv_format) {
  if (!EnsureGammaBlitPipeline()) return nullptr;
  auto it = blit_gamma_psos_.find(static_cast<uint32_t>(rtv_format));
  if (it != blit_gamma_psos_.end()) return it->second.Get();

  D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
  pso.pRootSignature = blit_gamma_root_sig_.Get();
  pso.VS = {blit_vs_dxil_.data(), blit_vs_dxil_.size()};
  pso.PS = {blit_gamma_ps_dxil_.data(), blit_gamma_ps_dxil_.size()};
  pso.SampleMask = UINT_MAX;
  pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
  pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
  pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
  pso.NumRenderTargets = 1;
  pso.RTVFormats[0] = rtv_format;
  pso.SampleDesc.Count = 1;
  pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
  ComPtr<ID3D12PipelineState> out;
  if (FAILED(D3D12Backend::Instance().device()->CreateGraphicsPipelineState(
          &pso, IID_PPV_ARGS(&out)))) {
    return nullptr;
  }
  blit_gamma_psos_[static_cast<uint32_t>(rtv_format)] = out;
  return out.Get();
}

bool NativeD3DDevice::EnsureGammaLutUploaded(ReplayCmdList* cmd) {
  auto& backend = D3D12Backend::Instance();
  if (!gamma_lut_res_) {
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = 256;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    if (FAILED(backend.device()->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                         D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                         IID_PPV_ARGS(&gamma_lut_res_)))) {
      return false;
    }
    gamma_lut_state_ = D3D12_RESOURCE_STATE_COPY_DEST;
    if (!gamma_lut_srv_.valid()) gamma_lut_srv_ = backend.AllocateSrv();
    if (!gamma_lut_srv_.valid()) return false;
    D3D12_SHADER_RESOURCE_VIEW_DESC srvd{};
    srvd.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    srvd.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srvd.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srvd.Texture2D.MipLevels = 1;
    backend.device()->CreateShaderResourceView(gamma_lut_res_.Get(), &srvd, gamma_lut_srv_.cpu);
  }
  const uint64_t cur_gen = gamma_gen_.load(std::memory_order_acquire);
  if (gamma_uploaded_gen_ != cur_gen) {
    constexpr uint32_t kRowBytes = 256u * 8u;
    auto up = backend.AllocateUpload(kRowBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT,
                                     UploadTag::kTex);
    if (!up.cpu_ptr) return false;
    {
      std::lock_guard<std::mutex> lock(gamma_mutex_);
      std::memcpy(up.cpu_ptr, gamma_lut_rgba_.data(), kRowBytes);
    }
    if (gamma_lut_state_ != D3D12_RESOURCE_STATE_COPY_DEST) {
      backend.TransitionResource(gamma_lut_res_.Get(), gamma_lut_state_,
                                 D3D12_RESOURCE_STATE_COPY_DEST);
      gamma_lut_state_ = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    D3D12_TEXTURE_COPY_LOCATION dst_loc{};
    dst_loc.pResource = gamma_lut_res_.Get();
    dst_loc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION src_loc{};
    src_loc.pResource = up.buffer;
    src_loc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src_loc.PlacedFootprint.Offset = up.offset;
    src_loc.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R16G16B16A16_UNORM;
    src_loc.PlacedFootprint.Footprint.Width = 256;
    src_loc.PlacedFootprint.Footprint.Height = 1;
    src_loc.PlacedFootprint.Footprint.Depth = 1;
    src_loc.PlacedFootprint.Footprint.RowPitch = kRowBytes;
    cmd->CopyTextureRegion(&dst_loc, 0, 0, 0, &src_loc, nullptr);
    backend.TransitionResource(gamma_lut_res_.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    gamma_lut_state_ = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    gamma_uploaded_gen_ = cur_gen;
  }
  return gamma_lut_srv_.valid();
}

void NativeD3DDevice::BlitSrvToTarget(DescriptorHandle src_srv,
                                      D3D12_CPU_DESCRIPTOR_HANDLE dst_rtv, uint32_t dst_w,
                                      uint32_t dst_h, DXGI_FORMAT dst_format,
                                      uint32_t dst_x, uint32_t dst_y,
                                      float u0, float v0, float du, float dv,
                                      bool use_point, bool dst_is_backbuffer) {
  if (!src_srv.valid()) return;
  auto& backend = D3D12Backend::Instance();
  ReplayCmdList* cmd = backend.cmd();
  const bool want_gamma =
      dst_is_backbuffer && !gamma_is_identity_.load(std::memory_order_acquire);
  bool use_gamma = false;
  ID3D12PipelineState* pso = nullptr;
  if (want_gamma && EnsureGammaLutUploaded(cmd)) {
    pso = GetBlitGammaPso(dst_format);
    use_gamma = (pso != nullptr);
  }
  if (!pso) pso = GetBlitPso(dst_format);
  if (!pso) return;
  EnsureDefaultSamplers();
  xenos_root_bound_ = false;
  rt_state_valid_ = false;
  last_pso_ = nullptr;
  last_topo_ = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
  const bool rprof_on = backend.gpu_prof_enabled();
  const uint64_t rp_ib0 = rprof_on ? RprofNow() : 0ull;
  if (dst_is_backbuffer) {
    backend.CmdOMSetBackbufferTarget();
  } else {
    cmd->OMSetRenderTargets(1, &dst_rtv, FALSE, nullptr);
  }
  D3D12_VIEWPORT vp{static_cast<float>(dst_x), static_cast<float>(dst_y),
                    static_cast<float>(dst_w), static_cast<float>(dst_h), 0.0f, 1.0f};
  D3D12_RECT sc{static_cast<LONG>(dst_x), static_cast<LONG>(dst_y),
                static_cast<LONG>(dst_x + dst_w), static_cast<LONG>(dst_y + dst_h)};
  cmd->RSSetViewports(1, &vp);
  cmd->RSSetScissorRects(1, &sc);
  backend.SetDescriptorHeapsIfChanged();
  const float uv_rect[4] = {u0, v0, du, dv};
  if (use_gamma) {
    cmd->SetGraphicsRootSignature(blit_gamma_root_sig_.Get());
    cmd->SetPipelineState(pso);
    cmd->SetGraphicsRootDescriptorTable(0, src_srv.gpu);
    cmd->SetGraphicsRootDescriptorTable(1, gamma_lut_srv_.gpu);
    cmd->SetGraphicsRootDescriptorTable(2, use_point ? point_sampler_.gpu : default_sampler_.gpu);
    cmd->SetGraphicsRoot32BitConstants(3, 4, uv_rect, 0);
  } else {
    cmd->SetGraphicsRootSignature(blit_root_sig_.Get());
    cmd->SetPipelineState(pso);
    cmd->SetGraphicsRootDescriptorTable(0, src_srv.gpu);
    cmd->SetGraphicsRootDescriptorTable(1, use_point ? point_sampler_.gpu : default_sampler_.gpu);
    cmd->SetGraphicsRoot32BitConstants(2, 4, uv_rect, 0);
  }
  cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  cmd->DrawInstanced(3, 1, 0, 0);
}

void NativeD3DDevice::DrawPromptGroupInScene(uint32_t group_id) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (!backend.frame_open()) return;
    backend.cmd_ring().Push(CmdOp::kDevDrawPrompt, CmdDevDrawPrompt{group_id});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  DrawPromptGroupWorkerLocked(group_id);
}

void NativeD3DDevice::DrawPromptGroupWorkerLocked(uint32_t group_id) {
  auto& backend = D3D12Backend::Instance();
  auto* drawer = backend.cursor_drawer();
  if (!drawer || !backend.IsInitialized() || !backend.frame_open() || !render_targets_[0]) return;
  auto it = surfaces_.find(render_targets_[0]);
  if (it == surfaces_.end()) return;
  auto& surf = it->second;
  if (!surf.resource || !surf.rtv.valid() || surf.is_depth ||
      surf.dxgi_format != DXGI_FORMAT_R8G8B8A8_UNORM ||
      surf.phys_width < 640u || surf.phys_height < 360u) {
    return;
  }
  if (surf.state != D3D12_RESOURCE_STATE_RENDER_TARGET) {
    backend.TransitionResource(surf.resource.Get(), surf.state,
                               D3D12_RESOURCE_STATE_RENDER_TARGET);
    surf.state = D3D12_RESOURCE_STATE_RENDER_TARGET;
  }
  if (drawer->RenderPromptGroupInScene(group_id, surf.rtv.cpu, surf.phys_width,
                                       surf.phys_height)) {
    surf.content_gen = ++surface_write_seq_;
    crackdown2::PromptGlyphs::Instance().MarkGroupRenderedInScene(group_id);
    xenos_root_bound_ = false;
    xenos_ia_bound_ = false;
    rt_state_valid_ = false;
  }
}

void NativeD3DDevice::GetPresentViewportRect(uint32_t bw, uint32_t bh, float& dst_x, float& dst_y,
                                             float& dst_w, float& dst_h) const {
  dst_x = 0.0f;
  dst_y = 0.0f;
  dst_w = static_cast<float>(bw);
  dst_h = static_cast<float>(bh);
  if (bw == 0 || bh == 0) return;

  const float target_aspect = GetEffectiveAspectRatio();
  const float win_aspect = static_cast<float>(bw) / static_cast<float>(bh);
  if (std::fabs(win_aspect - target_aspect) > 0.005f) {
    if (win_aspect > target_aspect) {
      const uint32_t w = std::clamp<uint32_t>(
          static_cast<uint32_t>(std::lround(static_cast<double>(bh) * target_aspect)), 1u, bw);
      dst_w = static_cast<float>(w);
      dst_x = static_cast<float>((bw - w) / 2u);
    } else {
      const uint32_t h = std::clamp<uint32_t>(
          static_cast<uint32_t>(std::lround(static_cast<double>(bw) / target_aspect)), 1u, bh);
      dst_h = static_cast<float>(h);
      dst_y = static_cast<float>((bh - h) / 2u);
    }
  }
}

void NativeD3DDevice::BlitSrvToBackbuffer(DescriptorHandle src_srv) {
  auto& backend = D3D12Backend::Instance();
  const uint32_t bw = backend.width();
  const uint32_t bh = backend.height();
  if (bw == 0 || bh == 0) return;

  const float target_aspect = GetEffectiveAspectRatio();
  const float win_aspect = static_cast<float>(bw) / static_cast<float>(bh);
  uint32_t dst_x = 0, dst_y = 0, dst_w = bw, dst_h = bh;
  if (std::fabs(win_aspect - target_aspect) > 0.005f) {
    const float clear_black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    backend.CmdClearBackbufferRtv(clear_black);
    if (win_aspect > target_aspect) {
      dst_w = std::clamp<uint32_t>(
          static_cast<uint32_t>(std::lround(static_cast<double>(bh) * target_aspect)), 1u, bw);
      dst_x = (bw - dst_w) / 2u;
    } else {
      dst_h = std::clamp<uint32_t>(
          static_cast<uint32_t>(std::lround(static_cast<double>(bw) / target_aspect)), 1u, bh);
      dst_y = (bh - dst_h) / 2u;
    }
  }
  BlitSrvToTarget(src_srv, D3D12_CPU_DESCRIPTOR_HANDLE{}, dst_w, dst_h,
                  DXGI_FORMAT_R8G8B8A8_UNORM, dst_x, dst_y, 0.0f, 0.0f, 1.0f, 1.0f, false, true);
}

void NativeD3DDevice::LogStats(const char* reason) {
  auto& backend = D3D12Backend::Instance();
  HRESULT dev_reason = (backend.IsInitialized() && backend.device())
                           ? backend.device()->GetDeviceRemovedReason()
                           : S_OK;
  size_t pso_count = 0;
  {
    std::lock_guard<std::mutex> lock(pso_cache_mutex_);
    pso_count = pso_cache_.size();
  }
  const bool use_pub = backend.phase_b_enabled();
  const uint64_t l_swaps = use_pub ? pub_stat_swaps_.load(std::memory_order_relaxed) : stat_swaps_;
  const uint64_t l_clears = use_pub ? pub_stat_clears_.load(std::memory_order_relaxed) : stat_clears_;
  const uint64_t l_draws = use_pub ? pub_stat_draws_.load(std::memory_order_relaxed) : stat_draws_;
  const uint64_t l_sub = use_pub ? pub_stat_draws_submitted_.load(std::memory_order_relaxed) : stat_draws_submitted_;
  const uint64_t l_vf = use_pub ? pub_stat_vf_draws_.load(std::memory_order_relaxed) : stat_vf_draws_;
  const uint64_t l_vf_b = use_pub ? pub_stat_vf_bytes_.load(std::memory_order_relaxed) : stat_vf_bytes_;
  const uint64_t l_no_sh = use_pub ? pub_stat_draws_no_shader_.load(std::memory_order_relaxed) : stat_draws_no_shader_;
  const uint64_t l_no_pso = use_pub ? pub_stat_draws_no_pso_.load(std::memory_order_relaxed) : stat_draws_no_pso_;
  const uint64_t l_res = use_pub ? pub_stat_resolves_.load(std::memory_order_relaxed) : stat_resolves_;
  const uint64_t l_vs_v = use_pub ? pub_stat_vs_valid_.load(std::memory_order_relaxed) : stat_vs_valid_;
  const uint64_t l_vs_c = use_pub ? pub_stat_vs_created_.load(std::memory_order_relaxed) : stat_vs_created_;
  const uint64_t l_ps_v = use_pub ? pub_stat_ps_valid_.load(std::memory_order_relaxed) : stat_ps_valid_;
  const uint64_t l_ps_c = use_pub ? pub_stat_ps_created_.load(std::memory_order_relaxed) : stat_ps_created_;
  const uint64_t l_pred = use_pub ? pub_stat_pred_skipped_.load(std::memory_order_relaxed) : stat_pred_skipped_;
  const uint64_t l_bv = use_pub ? pub_stat_bv_flushed_.load(std::memory_order_relaxed) : stat_bv_flushed_;
  REXLOG_INFO(
      "NativeD3DDevice [{}]: swaps={} clears={} draws={} (submitted={} vf={} vf_mb={} no_shader={} no_pso={}) "
      "resolves={} vs={}/{} ps={}/{} psos={} pred_skip={} bv_flush={} last_op={}({}) last_lr=0x{:08X} dev_err=0x{:08X}",
      reason, l_swaps, l_clears, l_draws, l_sub, l_vf,
      l_vf_b / (1024ull * 1024ull), l_no_sh, l_no_pso, l_res, l_vs_v, l_vs_c, l_ps_v, l_ps_c,
      pso_count, l_pred, l_bv, last_op_.load(std::memory_order_relaxed),
      in_op_.load(std::memory_order_relaxed) ? "IN" : "OUT",
      g_last_op_lr.load(std::memory_order_relaxed), static_cast<uint32_t>(dev_reason));
  if (std::strcmp(reason, "shutdown") == 0) {
    // LogStats("shutdown") is called before TitleApp::OnStop(); leave the final PSO library
    // flush to NativeD3DDevice::Shutdown() once guest threads have stopped.
    auto* rts = g_render_thread_state.load(std::memory_order_relaxed);
    if (rts && rts->GetContext() && guest_base_) {
      auto* ctx = rts->GetContext();
      uint32_t sp = static_cast<uint32_t>(ctx->r1.u32);
      uint32_t bt[8]{};
      for (int i = 0; i < 8; ++i) {
        if (sp < 0x10000u || sp >= 0xF0000000u || (sp & 3u)) break;
        uint32_t next_sp = ReadBE32(guest_base_, sp);
        if (next_sp <= sp || next_sp - sp > 0x100000u || next_sp >= 0xF0000000u) break;
        bt[i] = ReadBE32(guest_base_, next_sp - 8u);
        sp = next_sp;
      }
      REXLOG_INFO(
          "NativeD3DDevice [rt_stack]: lr=0x{:08X} ctr=0x{:08X} sp=0x{:08X} "
          "bt=[{:08X}, {:08X}, {:08X}, {:08X}, {:08X}, {:08X}, {:08X}, {:08X}]",
          static_cast<uint32_t>(ctx->lr), static_cast<uint32_t>(ctx->ctr.u32),
          static_cast<uint32_t>(ctx->r1.u32), bt[0], bt[1], bt[2], bt[3], bt[4], bt[5], bt[6],
          bt[7]);
    }
  }
}

static void ComputeEffectiveRenderScale(uint32_t res_preset, float target_aspect, float& sx,
                                        float& sy);

void NativeD3DDevice::Swap(uint32_t /*device_addr*/, uint32_t front_buffer_addr,
                           uint32_t /*video_status_addr*/) {
  g_render_thread_state.store(rex::kernel::ThreadState::Get(), std::memory_order_relaxed);
  OpGuard og(last_op_, in_op_, "Swap");
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if (guest_base_) {
      WriteBE32(guest_base_, 0x8309CF0Cu, 0u);  // keep g_EnableCommandBuffers disabled
    }
    ++guest_swaps_;
    if (!backend.BeginFrame()) {
      if (backend.device_lost()) Sleep(16);
      return;
    }
    backend.cmd_ring().Push(CmdOp::kDevSwapBlit,
                            CmdDevSwapBlit{front_buffer_addr, backend.pending_fence_value()});
    // Ensure the replay worker finishes all frame-N guest-RAM reads (non-dynamic VBs/IBs,
    // static pool hashes, etc.) before frame N+1 begins reusing Xbox 360 frame buffers,
    // while still keeping intra-frame draw replay and Present asynchronous.
    const auto drain_t0 = std::chrono::steady_clock::now();
    const uint64_t guest_us =
        (g_guest_swap_end_t != std::chrono::steady_clock::time_point{})
            ? static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                        drain_t0 - g_guest_swap_end_t)
                                        .count())
            : 0ull;
    const uint64_t guest_pre_us =
        (g_guest_saw_first_draw && g_guest_swap_end_t != std::chrono::steady_clock::time_point{} &&
         g_guest_first_draw_t >= g_guest_swap_end_t)
            ? static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                        g_guest_first_draw_t - g_guest_swap_end_t)
                                        .count())
            : 0ull;
    const uint64_t guest_dr_us =
        (g_guest_saw_first_draw && drain_t0 >= g_guest_first_draw_t)
            ? static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                        drain_t0 - g_guest_first_draw_t)
                                        .count())
            : 0ull;
    g_guest_saw_first_draw = false;
    backend.DrainRenderThread();
    const auto drain_t1 = std::chrono::steady_clock::now();
    const uint64_t drain_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(drain_t1 - drain_t0).count());
    backend.GpuProfRecordGuestSwap(guest_us, drain_us, guest_pre_us, guest_dr_us);
    const bool vsync = (vsync_preset_.load(std::memory_order_acquire) != 0u);
    backend.EndFrameAndPresent(vsync);
    g_guest_swap_end_t = std::chrono::steady_clock::now();

    const bool preset_changed =
        (pending_monitor_preset_.load(std::memory_order_acquire) != monitor_preset_) ||
        (pending_res_preset_.load(std::memory_order_acquire) != res_preset_) ||
        (pending_shadow_preset_.load(std::memory_order_acquire) != shadow_preset_) ||
        (pending_aspect_preset_.load(std::memory_order_acquire) != aspect_preset_);
    uint32_t mon_w = last_auto_mon_w_, mon_h = last_auto_mon_h_, mon_hz = 60u;
    if (!preset_changed && res_preset_ == 0u) {
      backend.GetTargetMonitorMode(mon_w, mon_h, mon_hz);
    }
    const bool mon_changed =
        (res_preset_ == 0u) && (mon_w != last_auto_mon_w_ || mon_h != last_auto_mon_h_);
    if (preset_changed || mon_changed) {
      backend.DrainRenderThread();
      ApplyPendingResolutionChange();
      backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
      HandleGuestSyncReset();
    } else if (aspect_preset_ == 0u) {
      const uint32_t bw = backend.width();
      const uint32_t bh = backend.height();
      if (bw != last_observed_win_w_ || bh != last_observed_win_h_) {
        last_observed_win_w_ = bw;
        last_observed_win_h_ = bh;
        last_win_resize_swap_ = guest_swaps_;
      } else if (guest_swaps_ >= last_win_resize_swap_ + 15u) {
        float tsx = 1.0f, tsy = 1.0f;
        ComputeEffectiveRenderScale(res_preset_, GetEffectiveAspectRatio(), tsx, tsy);
        if (std::fabs(tsx - render_scale_x_) > 0.015f) {
          backend.DrainRenderThread();
          ApplyPendingResolutionChange();
          backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
          HandleGuestSyncReset();
        }
      }
    }
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (guest_base_) {
    WriteBE32(guest_base_, 0x8309CF0Cu, 0u);  // keep g_EnableCommandBuffers disabled
  }
  if (!backend.BeginFrame()) {
    if (backend.device_lost()) Sleep(16);
    return;
  }
  SwapBlitWorkerLocked(front_buffer_addr, backend.pending_fence_value());
  const bool vsync = (vsync_preset_.load(std::memory_order_acquire) != 0u);
  backend.EndFrameAndPresent(vsync);
  ApplyPendingResolutionChange();
}

void NativeD3DDevice::SwapBlitWorkerLocked(uint32_t front_buffer_addr, uint64_t next_fence_val) {
  (void)next_fence_val;
  ++stat_swaps_;
  auto& backend = D3D12Backend::Instance();
  const bool frame_open = backend.BeginFrame();

  auto PresentWithAA = [&](ID3D12Resource* src_res, DescriptorHandle src_srv) {
    const auto ao_mode =
        static_cast<AmbientOcclusionMode>(ao_preset_.load(std::memory_order_acquire));
    const auto aa_mode =
        static_cast<AntiAliasingMode>(aa_preset_.load(std::memory_order_acquire));
    const bool aa_needs_depth =
        (aa_mode == AntiAliasingMode::kDlaa || aa_mode == AntiAliasingMode::kFsraa ||
         aa_mode == AntiAliasingMode::kXessAa);
    ID3D12Resource* cur_res = src_res;
    DescriptorHandle final_srv = src_srv;

    const float swap_sharpness = GetSharpnessAmount();
    const bool want_swap_ao = (ao_mode != AmbientOcclusionMode::kOff && !cur_frame_ao_applied_);
    const bool want_swap_aa =
        (aa_mode != AntiAliasingMode::kOff && !aa_needs_depth && !cur_frame_aa_applied_);
    const bool want_swap_sharp =
        (aa_mode == AntiAliasingMode::kOff && swap_sharpness > 0.001f && !cur_frame_sharp_applied_);
    if (aa_needs_depth && !cur_frame_aa_applied_) {
      // Pure 2D menus / loading screens / Agent Setup (no pre-HUD 3D resolve):
      // never run temporal AA over HUD/menu elements, and reset history for the next 3D frame.
      aa_reset_history_.store(true, std::memory_order_release);
    }
    if ((want_swap_ao || want_swap_aa || want_swap_sharp) && src_res && src_srv.valid()) {
      const auto desc = src_res->GetDesc();
      const uint32_t w = static_cast<uint32_t>(desc.Width);
      const uint32_t h = desc.Height;

      GuestSurface* depth_s = nullptr;
      D3D12_RESOURCE_STATES prev_depth_state = D3D12_RESOURCE_STATE_COMMON;
      const bool swap_needs_depth = want_swap_ao;
      if (swap_needs_depth && cur_frame_depth_surf_) {
        auto dit = surfaces_.find(cur_frame_depth_surf_);
        if (dit != surfaces_.end() && dit->second.resource && dit->second.srv.valid() &&
            dit->second.phys_width == w && dit->second.phys_height == h) {
          depth_s = &dit->second;
          prev_depth_state = depth_s->state;
          if (depth_s->state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
            backend.TransitionResource(depth_s->resource.Get(), depth_s->state,
                                       D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            depth_s->state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
          }
        }
      }

      // 1. Ambient Occlusion fallback (only if pre-HUD Resolve AO did not already run this frame).
      if (ao_mode != AmbientOcclusionMode::kOff && !cur_frame_ao_applied_ && depth_s &&
          cur_frame_has_vp_) {
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAoStart);
        AOPassInputs ao_in{};
        ao_in.color_res = cur_res;
        ao_in.color_srv = final_srv;
        ao_in.width = w;
        ao_in.height = h;
        ao_in.depth_res = depth_s->resource.Get();
        ao_in.depth_srv = depth_s->srv;
        ao_in.depth_width = depth_s->phys_width;
        ao_in.depth_height = depth_s->phys_height;
        ExtractPerspectiveParams(cur_frame_vp_, &ao_in);
        ID3D12Resource* ao_out_res = nullptr;
        DescriptorHandle ao_srv = ao_pass_.Apply(ao_mode, ao_in, &ao_out_res);
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAoEnd);
        if (ao_srv.valid() && ao_out_res) {
          cur_res = ao_out_res;
          final_srv = ao_srv;
        }
      }

      // 2. Anti-Aliasing pass (spatial FXAA / SMAA only; temporal AA runs strictly pre-HUD).
      if (want_swap_aa) {
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAaStart);
        AAPassInputs aa_in{};
        aa_in.color_res = cur_res;
        aa_in.color_srv = final_srv;
        aa_in.width = w;
        aa_in.height = h;
        aa_in.jitter_x = 0.0f;
        aa_in.jitter_y = 0.0f;
        aa_in.reset_history = aa_reset_history_.exchange(false, std::memory_order_acq_rel);
        aa_in.sharpness = swap_sharpness;
        DescriptorHandle aa_srv = aa_pass_.Apply(aa_mode, aa_in);
        backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kAaEnd);
        if (aa_srv.valid()) {
          final_srv = aa_srv;
          cur_frame_sharp_applied_ = (swap_sharpness > 0.001f);
        }
      } else if (want_swap_sharp) {
        DescriptorHandle sharp_srv =
            aa_pass_.ApplySharpness(cur_res, final_srv, w, h, swap_sharpness);
        if (sharp_srv.valid()) {
          final_srv = sharp_srv;
          cur_frame_sharp_applied_ = true;
        }
      }

      if (depth_s && depth_s->state != prev_depth_state) {
        backend.TransitionResource(depth_s->resource.Get(), depth_s->state, prev_depth_state);
        depth_s->state = prev_depth_state;
      }
      xenos_root_bound_ = false;
      xenos_ia_bound_ = false;
      rt_state_valid_ = false;
    }
    backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kPresentBlitStart);
    BlitSrvToBackbuffer(final_srv);
    backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kPresentBlitEnd);
    backend.GpuProfMark(D3D12Backend::GpuProfMarkId::kUiStart);
  };

  bool blitted = false;
  if (frame_open) {
    uint32_t src_addr = front_buffer_addr ? front_buffer_addr : last_resolved_tex_;
    if (src_addr) {
      auto it = textures_.find(src_addr);
      if (it != textures_.end() && it->second.resource && it->second.srv.valid()) {
        if (it->second.state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
          backend.TransitionResource(it->second.resource.Get(), it->second.state,
                                     D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
          it->second.state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        }
        PresentWithAA(it->second.resource.Get(), it->second.srv);
        blitted = true;
      }
    }
    if (!blitted && last_resolved_tex_ && last_resolved_tex_ != src_addr) {
      auto it = textures_.find(last_resolved_tex_);
      if (it != textures_.end() && it->second.resource && it->second.srv.valid() &&
          it->second.width >= guest_width_ && it->second.height >= guest_height_) {
        if (it->second.state != D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) {
          backend.TransitionResource(it->second.resource.Get(), it->second.state,
                                     D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
          it->second.state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        }
        PresentWithAA(it->second.resource.Get(), it->second.srv);
        blitted = true;
      }
    }
    if (!blitted && render_targets_[0]) {
      auto it = surfaces_.find(render_targets_[0]);
      if (it != surfaces_.end() && it->second.resource && it->second.srv.valid() &&
          !it->second.cleared_by_resolve) {
        backend.TransitionResource(it->second.resource.Get(), it->second.state,
                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        it->second.state = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        PresentWithAA(it->second.resource.Get(), it->second.srv);
        blitted = true;
      }
    }
    if (!blitted) {
      static uint32_t s_miss_logs = 0;
      if (s_miss_logs < 10) {
        ++s_miss_logs;
        REXLOG_WARN("NativeD3DDevice: SwapBlit skipped (front=0x{:08X} last_res=0x{:08X} rt0=0x{:08X})",
                    front_buffer_addr, last_resolved_tex_, render_targets_[0]);
      }
    }
  }

  // Advance DLAA temporal state & next-frame Halton(2, 3) sub-pixel jitter.
  if (cur_frame_has_vp_) {
    std::memcpy(prev_frame_vp_, cur_frame_vp_, sizeof(cur_frame_vp_));
    prev_frame_has_vp_ = true;
  } else {
    prev_frame_has_vp_ = false;
  }
  cur_frame_has_vp_ = false;
  cur_frame_depth_surf_ = 0;
  const bool had_pre_hud_aa = cur_frame_aa_applied_;
  if (g_dump_resolve_frame) {
    REXLOG_INFO("RESOLVE_DUMP_END swap={} count={}", stat_swaps_, g_dump_resolve_idx);
    g_dump_resolve_frame = false;
    g_dump_resolve_idx = 0;
    g_dump_next_draw_after_resolve = false;
    g_dump_draw_count_since_res = 0;
  }
  if (backend.gpu_prof_enabled()) {
    if (!g_did_dump_menu_resolve && stat_swaps_ == 120u) {
      g_did_dump_menu_resolve = true;
      g_dump_resolve_frame = true;
      g_dump_resolve_idx = 0;
    } else if (!g_did_dump_game_resolve && cur_frame_ao_applied_ && stat_swaps_ > 1500u &&
               stat_draws_submitted_ > 1000000u) {
      g_did_dump_game_resolve = true;
      g_dump_resolve_frame = true;
      g_dump_resolve_idx = 0;
    }
  }
  cur_frame_ao_applied_ = false;
  cur_frame_aa_applied_ = false;
  cur_frame_sharp_applied_ = false;
  const auto next_aa_mode =
      static_cast<AntiAliasingMode>(aa_preset_.load(std::memory_order_acquire));
  const bool want_jitter =
      had_pre_hud_aa && !aa_reset_history_.load(std::memory_order_acquire) &&
      ((next_aa_mode == AntiAliasingMode::kFsraa) ||
       (next_aa_mode == AntiAliasingMode::kDlaa && aa_pass_.IsDlaaAvailable()) ||
       (next_aa_mode == AntiAliasingMode::kXessAa && aa_pass_.IsXessAvailable()));
  if (want_jitter) {
    AAPass::ComputeHaltonJitter(stat_swaps_, dlaa_jitter_x_, dlaa_jitter_y_);
    dlaa_jitter_active_ = true;
  } else {
    dlaa_jitter_x_ = 0.0f;
    dlaa_jitter_y_ = 0.0f;
    dlaa_jitter_active_ = false;
  }

  PublishWorkerStats();
  RprofMaybeReport(backend.gpu_prof_enabled());
  if (stat_swaps_ <= 5 || stat_swaps_ == 15 || stat_swaps_ == 30 || (stat_swaps_ % 120) == 0) {
    LogStats("swap");
  }
  if (PerfLogEnabled()) {
    const auto now_swap = std::chrono::steady_clock::now();
    const double wait_ms = static_cast<double>(backend.last_wait_us()) / 1000.0;
    const double pres_ms = static_cast<double>(backend.last_present_us()) / 1000.0;
    g_stutter.win_wait_ms += wait_ms;
    g_stutter.win_pres_ms += pres_ms;
    if (g_stutter.last_swap != std::chrono::steady_clock::time_point{}) {
      const double frame_ms =
          std::chrono::duration<double, std::milli>(now_swap - g_stutter.last_swap).count();
      g_stutter.sum_ms += frame_ms;
      if (frame_ms > g_stutter.max_ms) g_stutter.max_ms = frame_ms;
      ++g_stutter.frames;
      if (frame_ms > 25.0) ++g_stutter.gt25;
      if (frame_ms > 50.0) ++g_stutter.gt50;
      if (frame_ms >= 45.0 && g_stutter.frame_log_budget > 0) {
        --g_stutter.frame_log_budget;
        REXLOG_INFO(
            "STUTTER frame#{}: {:.1f}ms (wait={:.1f} pres={:.1f} pso={:.1f}/{} tex={:.1f}/{} "
            "ser={:.1f} dyn_vf={})",
            stat_swaps_, frame_ms, wait_ms, pres_ms,
            static_cast<double>(g_stutter.frame_pso_us) / 1000.0, g_stutter.frame_pso_new,
            static_cast<double>(g_stutter.frame_tex_us) / 1000.0, g_stutter.frame_tex_new,
            static_cast<double>(g_stutter.frame_ser_us) / 1000.0, g_stutter.frame_dyn_vf);
      }
    }
    g_stutter.last_swap = now_swap;
    g_stutter.frame_pso_us = 0;
    g_stutter.frame_tex_us = 0;
    g_stutter.frame_ser_us = 0;
    g_stutter.frame_pso_new = 0;
    g_stutter.frame_tex_new = 0;
    g_stutter.frame_dyn_vf = 0;
    if ((stat_swaps_ % 120) == 0 && g_stutter.frames > 0) {
      const uint64_t vf_delta_mb = (stat_vf_bytes_ - g_stutter.prev_vf_bytes) / (1024ull * 1024ull);
      const uint64_t dr_delta = (stat_draws_ - g_stutter.prev_draws) / g_stutter.frames;
      REXLOG_INFO(
          "NativeD3DDevice [perf]: swaps={} avg={:.1f}ms max={:.1f}ms >25={} >50={} "
          "wait={:.0f}ms pres={:.0f}ms pso={:.1f}ms({}) tex={:.1f}ms({}) ser={:.1f}ms "
          "dr/f={} vf_mb={} dyn_vf={}",
          stat_swaps_, g_stutter.sum_ms / g_stutter.frames, g_stutter.max_ms, g_stutter.gt25,
          g_stutter.gt50, g_stutter.win_wait_ms, g_stutter.win_pres_ms, g_stutter.win_pso_ms,
          g_stutter.win_pso_new, g_stutter.win_tex_ms, g_stutter.win_tex_new,
          g_stutter.win_ser_ms, dr_delta, vf_delta_mb, g_stutter.win_dyn_vf);
      g_stutter.sum_ms = 0.0;
      g_stutter.max_ms = 0.0;
      g_stutter.frames = 0;
      g_stutter.gt25 = 0;
      g_stutter.gt50 = 0;
      g_stutter.win_wait_ms = 0.0;
      g_stutter.win_pres_ms = 0.0;
      g_stutter.win_pso_ms = 0.0;
      g_stutter.win_tex_ms = 0.0;
      g_stutter.win_ser_ms = 0.0;
      g_stutter.win_pso_new = 0;
      g_stutter.win_tex_new = 0;
      g_stutter.win_dyn_vf = 0;
      g_stutter.prev_vf_bytes = stat_vf_bytes_;
      g_stutter.prev_draws = stat_draws_;
    }
  }
  if (pso_library_dirty_.load(std::memory_order_acquire) &&
      stat_swaps_ >= pso_library_dirty_swap_.load(std::memory_order_relaxed) + 300) {
    FlushPsoLibrary();
  }

  // Auto-close any unclosed hardware occlusion queries before closing the command list.
  const uint32_t cur_slot = backend.active_frame_slot();
  if (frame_open && backend.current_occ_query_heap() && backend.current_occ_readback()) {
    for (auto& kv : queries_) {
      auto& q = kv.second;
      if (q.active && q.active_slot != UINT32_MAX) {
        backend.CmdEndOcclusionQuery(cur_slot, q.active_slot);
        backend.CmdResolveOcclusionQuery(cur_slot, q.active_slot);
        q.pending_slot = q.active_slot;
        q.pending_frame_idx = q.active_frame_idx;
        q.pending_fence = q.active_fence;
        q.has_pending = true;
        q.active = false;
        if (q.pub) q.pub->pending.store(1u, std::memory_order_release);
      }
    }
  }

  // Harvest any completed occlusion queries from earlier frames before their readback slots
  // can be recycled in future frames. Normalize physical pixel counts back to 720p space so
  // sun/lens flares and occlusion thresholds match 720p at 480p/1080p/1440p/4K.
  const double occ_area_scale =
      std::max(0.01, static_cast<double>(render_scale_x_) * static_cast<double>(render_scale_y_));
  for (auto& kv : queries_) {
    auto& q = kv.second;
    if (q.has_pending) {
      uint64_t samples = 0;
      if (backend.TryReadOcclusionQuery(q.pending_frame_idx, q.pending_slot, q.pending_fence,
                                        samples)) {
        if (samples > 0 && occ_area_scale != 1.0) {
          samples = std::max<uint64_t>(
              1ull, static_cast<uint64_t>(std::lround(static_cast<double>(samples) / occ_area_scale)));
        }
        q.last_result = static_cast<uint32_t>(std::min<uint64_t>(samples, UINT32_MAX));
        q.has_pending = false;
        q.has_result = true;
        if (q.pub) {
          q.pub->last_result.store(q.last_result, std::memory_order_relaxed);
          q.pub->has_result.store(1u, std::memory_order_release);
          q.pub->pending.store(0u, std::memory_order_release);
        }
      }
    }
  }
}

uint32_t NativeD3DDevice::InsertFence(uint32_t device_addr) {
  OpGuard og(last_op_, in_op_, "InsertFence");
  std::lock_guard<std::mutex> lock(mutex_);
  uint32_t f = next_fence_++;
  if (guest_base_) {
    if (device_addr) {
      WriteBE32(guest_base_, device_addr + CDeviceOffset::kPendingFence, f);
    }
    if (completed_fence_addr_) {
      WriteBE32(guest_base_, completed_fence_addr_, f);
    }
  }
  return f;
}

void NativeD3DDevice::BlockOnFence(uint32_t /*fence*/) {
  OpGuard og(last_op_, in_op_, "BlockOnFence");
  // Native D3D12 frame ring handles GPU sync automatically on BeginFrame.
}

void NativeD3DDevice::BlockUntilNotBusy(uint32_t /*res_addr*/) {}

void NativeD3DDevice::SynchronizeToPresentationInterval(uint32_t /*device_addr*/) {}

uint32_t NativeD3DDevice::QueryRelease(uint32_t query_addr) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    auto plk = backend.cmd_ring().LockProducer();
    {
      std::lock_guard<std::mutex> gl(guest_meta_mutex_);
      guest_query_results_.erase(query_addr);
    }
    backend.cmd_ring().PushUnlocked(CmdOp::kDevResourceRelease,
                                    CmdDevResourceRelease{query_addr, 1u});
    return 0;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ResourceReleaseWorkerLocked(query_addr, true);
  return 0;
}

void NativeD3DDevice::QueryIssue(uint32_t query_addr, uint32_t flags) {
  auto& backend = D3D12Backend::Instance();
  if (backend.phase_b_enabled()) {
    if ((flags & 2u) != 0u && !backend.BeginFrame()) return;
    if ((flags & 3u) != 0u) {
      std::shared_ptr<GuestQueryResult> pub;
      {
        std::lock_guard<std::mutex> gl(guest_meta_mutex_);
        if (auto it = guest_query_results_.find(query_addr); it != guest_query_results_.end()) {
          pub = it->second;
        }
      }
      if (pub) {
        if ((flags & 2u) != 0u) pub->ever_began.store(1u, std::memory_order_release);
        pub->pending.store(1u, std::memory_order_release);
      }
    }
    backend.cmd_ring().Push(CmdOp::kDevQueryIssue, CmdDevQueryIssue{query_addr, flags});
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  QueryIssueWorkerLocked(query_addr, flags);
}

void NativeD3DDevice::QueryIssueWorkerLocked(uint32_t query_addr, uint32_t flags) {
  auto it = queries_.find(query_addr);
  if (it == queries_.end()) return;
  auto& q = it->second;
  auto& backend = D3D12Backend::Instance();

  // D3DISSUE_BEGIN = 2, D3DISSUE_END = 1
  if (flags & 2u) {
    if (backend.BeginFrame()) {
      const uint32_t cur_slot = backend.active_frame_slot();
      if (q.active && q.active_slot != UINT32_MAX && backend.current_occ_query_heap()) {
        backend.CmdEndOcclusionQuery(cur_slot, q.active_slot);
        q.active = false;
      }
      uint32_t fidx = 0;
      uint64_t fence = 0;
      uint32_t slot = backend.AllocateOcclusionQuery(fidx, fence);
      if (slot != UINT32_MAX && backend.current_occ_query_heap()) {
        backend.CmdBeginOcclusionQuery(fidx, slot);
        q.active = true;
        q.ever_began = true;
        q.active_slot = slot;
        q.active_frame_idx = fidx;
        q.active_fence = fence;
        if (q.pub) q.pub->ever_began.store(1u, std::memory_order_release);
      } else if (!q.has_pending && q.pub) {
        q.pub->pending.store(0u, std::memory_order_release);
      }
    } else if (!q.has_pending && q.pub) {
      q.pub->pending.store(0u, std::memory_order_release);
    }
  }
  if (flags & 1u) {
    q.issued = true;
    const uint32_t cur_slot = backend.active_frame_slot();
    if (q.active && q.active_slot != UINT32_MAX && backend.frame_open() &&
        backend.current_occ_query_heap() && backend.current_occ_readback()) {
      backend.CmdEndOcclusionQuery(cur_slot, q.active_slot);
      backend.CmdResolveOcclusionQuery(cur_slot, q.active_slot);
      q.pending_slot = q.active_slot;
      q.pending_frame_idx = q.active_frame_idx;
      q.pending_fence = q.active_fence;
      q.has_pending = true;
      q.active = false;
      if (q.pub) q.pub->pending.store(1u, std::memory_order_release);
    } else if (!q.has_pending && q.pub) {
      q.pub->pending.store(0u, std::memory_order_release);
    }
  }
}

uint32_t NativeD3DDevice::QueryGetData(uint32_t query_addr, uint32_t data_addr, uint32_t size,
                                       uint32_t /*flags*/) {
  OpGuard og(last_op_, in_op_, "QueryGetData");
  uint32_t hr = 0u;  // S_OK
  if (data_addr && size >= 4 && size <= 64 && guest_base_) {
    uint32_t value = 1u;
    uint32_t type = 0;
    bool pending = false;
    if (D3D12Backend::Instance().phase_b_enabled()) {
      std::shared_ptr<GuestQueryResult> pub;
      {
        std::lock_guard<std::mutex> gl(guest_meta_mutex_);
        if (auto it = guest_query_results_.find(query_addr); it != guest_query_results_.end()) {
          pub = it->second;
        }
      }
      if (pub) {
        type = pub->type.load(std::memory_order_relaxed);
        if (pub->ever_began.load(std::memory_order_acquire) != 0u) {
          if (pub->pending.load(std::memory_order_acquire) != 0u) {
            pending = true;
          }
          value = (pub->has_result.load(std::memory_order_acquire) != 0u)
                      ? pub->last_result.load(std::memory_order_relaxed)
                      : 0u;
        } else {
          value = (type == 9u) ? 0u : 1u;
        }
      }
    } else {
      std::lock_guard<std::mutex> lock(mutex_);
      if (auto it = queries_.find(query_addr); it != queries_.end()) {
        auto& q = it->second;
        type = q.type;
        if (q.ever_began) {
          if (q.has_pending) {
            uint64_t samples = 0;
            if (D3D12Backend::Instance().TryReadOcclusionQuery(q.pending_frame_idx, q.pending_slot,
                                                               q.pending_fence, samples)) {
              const double occ_area_scale =
                  std::max(0.01, static_cast<double>(render_scale_x_) * static_cast<double>(render_scale_y_));
              if (samples > 0 && occ_area_scale != 1.0) {
                samples = std::max<uint64_t>(
                    1ull,
                    static_cast<uint64_t>(std::lround(static_cast<double>(samples) / occ_area_scale)));
              }
              q.last_result = static_cast<uint32_t>(std::min<uint64_t>(samples, UINT32_MAX));
              q.has_pending = false;
              q.has_result = true;
            } else {
              pending = true;
            }
          }
          value = q.has_result ? q.last_result : 0u;
        } else {
          // Event / timestamp query (never received D3DISSUE_BEGIN): report signaled.
          value = (type == 9u) ? 0u : 1u;
        }
      }
    }
    if (pending) {
      // Xbox 360 D3DQuery_GetData (sub_821EDE10) writes {1, 0, 0, 1} and returns S_FALSE (1)
      // when a type-9 occlusion query is still in flight on the GPU so callers wait instead of
      // popping the query with 0 samples and overwriting it next frame.
      if (type == 9u) {
        if (size >= 16u) {
          WriteBE32(guest_base_, data_addr + 0, 1u);
          WriteBE32(guest_base_, data_addr + 4, 0u);
          WriteBE32(guest_base_, data_addr + 8, 0u);
          WriteBE32(guest_base_, data_addr + 12, 1u);
        } else {
          WriteBE32(guest_base_, data_addr + 0, 1u);
        }
      } else {
        WriteBE32(guest_base_, data_addr, 0u);
      }
      hr = 1u;  // S_FALSE (not ready)
    } else if (type == 9u) {
      // Xbox 360 type-9 query writes 4 DWORDs: [samples, zfail, cpass, samples] (16 bytes).
      if (size >= 16u) {
        WriteBE32(guest_base_, data_addr + 0, value);
        WriteBE32(guest_base_, data_addr + 4, 0u);
        WriteBE32(guest_base_, data_addr + 8, 0u);
        WriteBE32(guest_base_, data_addr + 12, value);
      } else {
        WriteBE32(guest_base_, data_addr + 0, value);
      }
    } else {
      WriteBE32(guest_base_, data_addr, value);
    }
  }
  return hr;
}

const char* NativeD3DDevice::GetResolutionPresetName(uint32_t preset) {
  static constexpr const char* kNames[kResolutionPresetCount] = {
      "AUTO", "480P", "720P", "1080P", "1440P", "4K",
  };
  return kNames[preset < kResolutionPresetCount ? preset : 0u];
}

bool NativeD3DDevice::ShouldScaleSurface(uint32_t w, uint32_t h) const {
  if (render_scale_x_ == 1.0f && render_scale_y_ == 1.0f) return false;
  if (w == h) return false;  // leave square shadow maps, cubemaps, ocean FFT, and LUTs at 1x
  if (w < 64u || h < 32u) return false;  // leave tiny 1x1 / 16x16 / 32x16 luminance probes & LUTs at 1x
  // Scale all widescreen/screen-proportional RTs (1280x720, 1280x484, 640x360, 512x288,
  // 320x180, 256x144, 160x90, 128x72, 64x36, etc.) uniformly so bloom/glare/post-fx chains
  // never mix 1x and scaled targets.
  return (w > h);
}

bool NativeD3DDevice::IsShadowMapSurface(uint32_t w, uint32_t h, bool is_depth) const {
  // Crackdown 2 shadow cascades are 1024x1024 depth-only passes; leave 256x256/512x512
  // cubemap/UI depth targets at 1x so they always match their color RTs.
  return is_depth && w == h && w >= 1024u;
}

float NativeD3DDevice::EffectiveShadowScale() const {
  switch (shadow_preset_) {
    case 1:  // XBOX
      return 1.0f;
    case 2:  // 2X
      return 2.0f;
    case 3:  // 3X
      return 3.0f;
    case 4:  // 4X
      return 4.0f;
    default:  // 0 = DEFAULT (matches vertical internal resolution scale)
      return render_scale_y_;
  }
}

uint32_t NativeD3DDevice::ScaleDim(uint32_t v, float s) {
  return std::clamp<uint32_t>(
      static_cast<uint32_t>(std::lround(static_cast<double>(v) * s)), 1u, 8192u);
}

uint32_t NativeD3DDevice::ScaleX(uint32_t v) const {
  return ScaleDim(v, render_scale_x_);
}

uint32_t NativeD3DDevice::ScaleY(uint32_t v) const {
  return ScaleDim(v, render_scale_y_);
}

static void ComputePresetScale(uint32_t preset, float& sx, float& sy) {
  switch (preset) {
    case 0: {  // AUTO (selected/current monitor native height)
      uint32_t mw = 1280u, mh = 720u, mhz = 60u;
      D3D12Backend::Instance().GetTargetMonitorMode(mw, mh, mhz);
      sy = std::clamp(static_cast<float>(mh) / 720.0f, 0.5f, 4.0f);
      sx = sy;
      break;
    }
    case 1:  // 480p (854x480)
      sx = 854.0f / 1280.0f;
      sy = 480.0f / 720.0f;
      break;
    case 3:  // 1080p (1920x1080)
      sx = 1.5f;
      sy = 1.5f;
      break;
    case 4:  // 1440p (2560x1440)
      sx = 2.0f;
      sy = 2.0f;
      break;
    case 5:  // 4K (3840x2160)
      sx = 3.0f;
      sy = 3.0f;
      break;
    default:  // 2 = 720p (1280x720)
      sx = 1.0f;
      sy = 1.0f;
      break;
  }
}

static void ComputeEffectiveRenderScale(uint32_t res_preset, float target_aspect, float& sx,
                                        float& sy) {
  ComputePresetScale(res_preset, sx, sy);
  constexpr float kBaseAspect = 16.0f / 9.0f;
  const float aspect_mult = std::clamp(target_aspect / kBaseAspect, 0.5f, 2.25f);
  sx = sy * aspect_mult;
  if (std::fabs(sx - 1.0f) < 0.002f && std::fabs(sy - 1.0f) < 0.002f) {
    sx = 1.0f;
    sy = 1.0f;
  }
}

const char* NativeD3DDevice::GetAspectRatioPresetName(uint32_t preset) {
  static constexpr const char* kNames[kAspectRatioPresetCount] = {
      "AUTO", "4:3", "16:9", "16:10", "21:9", "32:9",
  };
  return (preset < kAspectRatioPresetCount) ? kNames[preset] : "AUTO";
}

float NativeD3DDevice::GetEffectiveAspectRatio() const {
  const uint32_t preset = pending_aspect_preset_.load(std::memory_order_acquire);
  switch (preset) {
    case 1:
      return 4.0f / 3.0f;
    case 2:
      return 16.0f / 9.0f;
    case 3:
      return 16.0f / 10.0f;
    case 4:
      return 21.0f / 9.0f;
    case 5:
      return 32.0f / 9.0f;
    default: {
      auto& backend = D3D12Backend::Instance();
      const uint32_t bw = backend.width();
      const uint32_t bh = backend.height();
      if (bw > 0 && bh > 0) {
        return std::clamp(static_cast<float>(bw) / static_cast<float>(bh), 0.75f, 4.0f);
      }
      return 16.0f / 9.0f;
    }
  }
}

void NativeD3DDevice::SetAspectRatioPreset(uint32_t preset) {
  if (preset >= kAspectRatioPresetCount) preset = 0u;
  pending_aspect_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: queued live aspect ratio -> {} ({:.4f})",
              GetAspectRatioPresetName(preset), GetEffectiveAspectRatio());
}

const char* NativeD3DDevice::GetFovPresetName(uint32_t preset) {
  static constexpr const char* kNames[kFovPresetCount] = {
      "90%", "95%", "DEFAULT", "105%", "110%", "115%", "120%", "130%",
  };
  return (preset < kFovPresetCount) ? kNames[preset] : "DEFAULT";
}

float NativeD3DDevice::GetFovMultiplier() const {
  static constexpr float kMults[kFovPresetCount] = {
      0.90f, 0.95f, 1.00f, 1.05f, 1.10f, 1.15f, 1.20f, 1.30f,
  };
  const uint32_t p = fov_preset_.load(std::memory_order_acquire);
  return (p < kFovPresetCount) ? kMults[p] : 1.00f;
}

void NativeD3DDevice::SetFovPreset(uint32_t preset) {
  if (preset >= kFovPresetCount) preset = 2u;
  fov_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live FOV -> {} ({:.2f}x)", GetFovPresetName(preset),
              GetFovMultiplier());
}

const char* NativeD3DDevice::GetRenderDistancePresetName(uint32_t preset) {
  static constexpr const char* kNames[kRenderDistancePresetCount] = {
      "DEFAULT", "2X", "4X", "6X", "8X",
  };
  return (preset < kRenderDistancePresetCount) ? kNames[preset] : "DEFAULT";
}

float NativeD3DDevice::GetRenderDistanceMultiplier() const {
  static constexpr float kMults[kRenderDistancePresetCount] = {
      1.0f, 2.0f, 4.0f, 6.0f, 8.0f,
  };
  const uint32_t p = render_distance_preset_.load(std::memory_order_acquire);
  return (p < kRenderDistancePresetCount) ? kMults[p] : 1.0f;
}

void NativeD3DDevice::SetRenderDistancePreset(uint32_t preset) {
  if (preset >= kRenderDistancePresetCount) preset = 0u;
  render_distance_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live render distance -> {} ({:.1f}x)",
              GetRenderDistancePresetName(preset), GetRenderDistanceMultiplier());
}

const char* NativeD3DDevice::GetShadowResPresetName(uint32_t preset) {
  static constexpr const char* kNames[kShadowResPresetCount] = {
      "DEFAULT", "XBOX", "2X", "3X", "4X",
  };
  return (preset < kShadowResPresetCount) ? kNames[preset] : "DEFAULT";
}

void NativeD3DDevice::SetShadowResPreset(uint32_t preset) {
  if (preset >= kShadowResPresetCount) preset = 0u;
  pending_shadow_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: queued live shadow resolution -> {}",
              GetShadowResPresetName(preset));
}

const char* NativeD3DDevice::GetShadowDistPresetName(uint32_t preset) {
  static constexpr const char* kNames[kShadowDistPresetCount] = {
      "AUTO", "1X", "1.5X", "2X", "3X", "4X",
  };
  return (preset < kShadowDistPresetCount) ? kNames[preset] : "AUTO";
}

float NativeD3DDevice::GetShadowDistMultiplier() const {
  static constexpr float kMults[kShadowDistPresetCount] = {
      0.0f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f,
  };
  const uint32_t p = shadow_dist_preset_.load(std::memory_order_acquire);
  if (p == 0u || p >= kShadowDistPresetCount) {
    // AUTO: track the active draw distance multiplier (clamped to 4X so
    // 6X/8X draw distance doesn't over-stretch shadow cascade texel density).
    return std::clamp(GetRenderDistanceMultiplier(), 1.0f, 4.0f);
  }
  return kMults[p];
}

void NativeD3DDevice::SetShadowDistPreset(uint32_t preset) {
  if (preset >= kShadowDistPresetCount) preset = 0u;
  shadow_dist_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live shadow distance -> {} ({:.1f}x)",
              GetShadowDistPresetName(preset), GetShadowDistMultiplier());
}

const char* NativeD3DDevice::GetAnisoPresetName(uint32_t preset) {
  static constexpr const char* kNames[kAnisoPresetCount] = {
      "XBOX", "2X", "4X", "8X", "16X",
  };
  return (preset < kAnisoPresetCount) ? kNames[preset] : "XBOX";
}

void NativeD3DDevice::SetAnisoPreset(uint32_t preset) {
  if (preset >= kAnisoPresetCount) preset = 0u;
  aniso_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live anisotropic filtering -> {}", GetAnisoPresetName(preset));
}

const char* NativeD3DDevice::GetAntiAliasingPresetName(uint32_t preset) {
  static constexpr const char* kNames[kAntiAliasingPresetCount] = {
      "OFF", "FXAA", "SMAA", "DLAA", "FSRAA", "XESS AA",
  };
  return (preset < kAntiAliasingPresetCount) ? kNames[preset] : "OFF";
}

void NativeD3DDevice::SetAntiAliasingPreset(uint32_t preset) {
  if (preset >= kAntiAliasingPresetCount) preset = 0u;
  aa_preset_.store(preset, std::memory_order_release);
  aa_reset_history_.store(true, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live anti-aliasing -> {}", GetAntiAliasingPresetName(preset));
}

const char* NativeD3DDevice::GetSharpnessPresetName(uint32_t preset) {
  static constexpr const char* kNames[kSharpnessPresetCount] = {
      "OFF", "20%", "40%", "60%", "80%", "100%",
  };
  return (preset < kSharpnessPresetCount) ? kNames[preset] : "OFF";
}

float NativeD3DDevice::GetSharpnessAmount() const {
  static constexpr float kAmounts[kSharpnessPresetCount] = {
      0.0f, 0.20f, 0.40f, 0.60f, 0.80f, 1.00f,
  };
  const uint32_t p = sharpness_preset_.load(std::memory_order_acquire);
  return (p < kSharpnessPresetCount) ? kAmounts[p] : 0.0f;
}

void NativeD3DDevice::SetSharpnessPreset(uint32_t preset) {
  if (preset >= kSharpnessPresetCount) preset = 0u;
  sharpness_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live sharpness -> {} ({:.2f})", GetSharpnessPresetName(preset),
              GetSharpnessAmount());
}

const char* NativeD3DDevice::GetAoPresetName(uint32_t preset) {
  static constexpr const char* kNames[kAoPresetCount] = {
      "OFF", "SSAO", "CACAO", "HBAO+",
  };
  return (preset < kAoPresetCount) ? kNames[preset] : "OFF";
}

void NativeD3DDevice::SetAoPreset(uint32_t preset) {
  if (preset >= kAoPresetCount) preset = 0u;
  ao_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live ambient occlusion -> {}", GetAoPresetName(preset));
}

const char* NativeD3DDevice::GetDisplayModePresetName(uint32_t preset) {
  static constexpr const char* kNames[kDisplayModePresetCount] = {
      "FULLSCREEN", "BORDERLESS", "WINDOWED",
  };
  return (preset < kDisplayModePresetCount) ? kNames[preset] : "WINDOWED";
}

void NativeD3DDevice::SetDisplayModePreset(uint32_t preset) {
  if (preset >= kDisplayModePresetCount) preset = 2u;
  display_mode_preset_.store(preset, std::memory_order_release);
  D3D12Backend::Instance().SetDisplayMode(static_cast<DisplayMode>(preset));
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live display mode -> {}", GetDisplayModePresetName(preset));
}

uint32_t NativeD3DDevice::GetMonitorCount() const {
  const uint32_t count = D3D12Backend::Instance().GetMonitorCount();
  return std::clamp(count, 1u, kMaxMonitorPresets);
}

std::string NativeD3DDevice::GetMonitorPresetLabel(uint32_t preset) const {
  MonitorInfo info{};
  if (D3D12Backend::Instance().GetMonitorInfo(preset, info)) {
    char buf[32];
    if (info.height == 2160u) {
      std::snprintf(buf, sizeof(buf), "MONITOR: %u (4K)", preset + 1u);
    } else {
      std::snprintf(buf, sizeof(buf), "MONITOR: %u (%uP)", preset + 1u, info.height);
    }
    return buf;
  }
  char buf[32];
  std::snprintf(buf, sizeof(buf), "MONITOR: %u", preset + 1u);
  return buf;
}

void NativeD3DDevice::SetMonitorPreset(uint32_t preset) {
  auto& backend = D3D12Backend::Instance();
  backend.RefreshMonitors();
  const uint32_t count = GetMonitorCount();
  if (preset >= count) preset = count - 1u;
  pending_monitor_preset_.store(preset, std::memory_order_release);
  backend.SetTargetMonitor(preset);
  if (refresh_rate_preset_.load(std::memory_order_acquire) == 0u) {
    const int32_t hz = GetRefreshRatePresetHz(0u);
    crackdown2::SetLiveFpsCap(hz);
    REXLOG_INFO("NativeD3DDevice: auto refresh rate updated for monitor {} -> {} Hz", preset + 1u,
                hz);
  }
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: queued live monitor -> {}", GetMonitorPresetLabel(preset));
}

const char* NativeD3DDevice::GetRefreshRatePresetName(uint32_t preset) {
  static constexpr const char* kNames[kRefreshRatePresetCount] = {
      "AUTO", "30", "60", "90", "120", "144", "165", "240", "UNCAPPED",
  };
  return (preset < kRefreshRatePresetCount) ? kNames[preset] : "AUTO";
}

int32_t NativeD3DDevice::GetRefreshRatePresetHz(uint32_t preset) {
  if (preset == 0u) {
    uint32_t mw = 1280u, mh = 720u, mhz = 60u;
    D3D12Backend::Instance().GetTargetMonitorMode(mw, mh, mhz);
    return std::clamp<int32_t>(static_cast<int32_t>(mhz), 30, 500);
  }
  static constexpr int32_t kHz[kRefreshRatePresetCount] = {
      60, 30, 60, 90, 120, 144, 165, 240, 0,
  };
  return (preset < kRefreshRatePresetCount) ? kHz[preset] : 60;
}

void NativeD3DDevice::SetRefreshRatePreset(uint32_t preset) {
  if (preset >= kRefreshRatePresetCount) preset = 0u;
  refresh_rate_preset_.store(preset, std::memory_order_release);
  const int32_t hz = GetRefreshRatePresetHz(preset);
  crackdown2::SetLiveFpsCap(hz);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live refresh rate -> {} ({} Hz)",
              GetRefreshRatePresetName(preset), hz);
}

const char* NativeD3DDevice::GetVsyncPresetName(uint32_t preset) {
  return (preset != 0u) ? "ON" : "OFF";
}

void NativeD3DDevice::SetVsyncPreset(uint32_t preset) {
  preset = (preset != 0u) ? 1u : 0u;
  vsync_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: live VSync -> {}", GetVsyncPresetName(preset));
}

void NativeD3DDevice::LoadGraphicsSettings(const std::filesystem::path& user_data_root) {
  auto& backend = D3D12Backend::Instance();
  backend.RefreshMonitors();

  auto apply_default_refresh = [&]() {
    const uint32_t preset = 0u;  // AUTO (detect monitor refresh rate)
    refresh_rate_preset_.store(preset, std::memory_order_release);
    const int32_t hz = GetRefreshRatePresetHz(preset);
    crackdown2::SetLiveFpsCap(hz);
    REXLOG_INFO("NativeD3DDevice: auto refresh rate -> {} Hz", hz);
  };
  auto sync_display_mode_from_window = [&]() {
    uint32_t inferred = backend.IsWindowFullscreen() ? 1u : 2u;
#if defined(_WIN32)
    {
      char* rl_mode = nullptr;
      size_t rl_len = 0;
      if (_dupenv_s(&rl_mode, &rl_len, "RECOMPLAUNCHER_MODE") == 0 && rl_mode) {
        if (std::string_view(rl_mode) == "bigpicture") {
          inferred = 1u;  // Borderless fullscreen in RecompLauncher Big Picture mode
        }
        std::free(rl_mode);
      }
    }
#else
    if (const char* rl_mode = std::getenv("RECOMPLAUNCHER_MODE");
        rl_mode && std::string_view(rl_mode) == "bigpicture") {
      inferred = 1u;  // Borderless fullscreen in RecompLauncher Big Picture mode
    }
#endif
    display_mode_preset_.store(inferred, std::memory_order_release);
    backend.SetDisplayMode(static_cast<DisplayMode>(inferred));
  };
  auto cache_auto_mode = [&]() {
    uint32_t mw = 1280u, mh = 720u, mhz = 60u;
    backend.GetTargetMonitorMode(mw, mh, mhz);
    last_auto_mon_w_ = mw;
    last_auto_mon_h_ = mh;
  };

  if (user_data_root.empty()) {
    sync_display_mode_from_window();
    apply_default_refresh();
    ComputeEffectiveRenderScale(res_preset_, GetEffectiveAspectRatio(), render_scale_x_,
                                render_scale_y_);
    cache_auto_mode();
    return;
  }
  graphics_ini_path_ = user_data_root / "graphics.ini";
  std::error_code ec;
  if (!std::filesystem::is_regular_file(graphics_ini_path_, ec)) {
    sync_display_mode_from_window();
    apply_default_refresh();
    ComputeEffectiveRenderScale(res_preset_, GetEffectiveAspectRatio(), render_scale_x_,
                                render_scale_y_);
    cache_auto_mode();
    return;
  }

  bool has_monitor = false;
  uint32_t loaded_monitor_val = 0u;
  bool has_display_mode = false;
  uint32_t loaded_display_mode_val = 2u;
  bool has_refresh = false;
  uint32_t loaded_refresh_val = 0u;

  std::ifstream in(graphics_ini_path_);
  std::string line;
  while (std::getline(in, line)) {
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq);
    const std::string val = line.substr(eq + 1);
    if (key == "monitor_index") {
      try {
        loaded_monitor_val = static_cast<uint32_t>(std::stoul(val));
        has_monitor = true;
      } catch (...) {
      }
    } else if (key == "resolution_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kResolutionPresetCount) {
          res_preset_ = p;
          pending_res_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded resolution preset {} ({})", p,
                      GetResolutionPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "aspect_ratio_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kAspectRatioPresetCount) {
          aspect_preset_ = p;
          pending_aspect_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded aspect ratio preset {} ({})", p,
                      GetAspectRatioPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "render_distance_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kRenderDistancePresetCount) {
          render_distance_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded render distance preset {} ({})", p,
                      GetRenderDistancePresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "shadow_res_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kShadowResPresetCount) {
          shadow_preset_ = p;
          pending_shadow_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded shadow resolution preset {} ({})", p,
                      GetShadowResPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "shadow_dist_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kShadowDistPresetCount) {
          shadow_dist_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded shadow distance preset {} ({})", p,
                      GetShadowDistPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "aniso_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kAnisoPresetCount) {
          aniso_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded anisotropic filtering preset {} ({})", p,
                      GetAnisoPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "aa_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kAntiAliasingPresetCount) {
          aa_preset_.store(p, std::memory_order_release);
          aa_reset_history_.store(true, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded anti-aliasing preset {} ({})", p,
                      GetAntiAliasingPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "ao_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kAoPresetCount) {
          ao_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded ambient occlusion preset {} ({})", p,
                      GetAoPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "display_mode_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kDisplayModePresetCount) {
          loaded_display_mode_val = p;
          has_display_mode = true;
        }
      } catch (...) {
      }
    } else if (key == "refresh_rate_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kRefreshRatePresetCount) {
          loaded_refresh_val = p;
          has_refresh = true;
        }
      } catch (...) {
      }
    } else if (key == "vsync_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kVsyncPresetCount) {
          vsync_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded VSync preset {} ({})", p, GetVsyncPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "fov_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kFovPresetCount) {
          fov_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded FOV preset {} ({})", p, GetFovPresetName(p));
        }
      } catch (...) {
      }
    } else if (key == "sharpness_preset") {
      try {
        uint32_t p = static_cast<uint32_t>(std::stoul(val));
        if (p < kSharpnessPresetCount) {
          sharpness_preset_.store(p, std::memory_order_release);
          REXLOG_INFO("NativeD3DDevice: loaded sharpness preset {} ({})", p,
                      GetSharpnessPresetName(p));
        }
      } catch (...) {
      }
    }
  }

  // Apply monitor first so display mode positioning, auto refresh rate, and auto resolution
  // all read the selected monitor.
  if (has_monitor) {
    const uint32_t count = GetMonitorCount();
    const uint32_t clamped = std::min(loaded_monitor_val, count - 1u);
    monitor_preset_ = clamped;
    pending_monitor_preset_.store(clamped, std::memory_order_release);
    backend.SetTargetMonitor(clamped);
    REXLOG_INFO("NativeD3DDevice: loaded monitor index {} ({})", clamped,
                GetMonitorPresetLabel(clamped));
  }

  if (has_display_mode) {
    display_mode_preset_.store(loaded_display_mode_val, std::memory_order_release);
    backend.SetDisplayMode(static_cast<DisplayMode>(loaded_display_mode_val));
    REXLOG_INFO("NativeD3DDevice: loaded display mode preset {} ({})", loaded_display_mode_val,
                GetDisplayModePresetName(loaded_display_mode_val));
  } else {
    sync_display_mode_from_window();
  }

  if (has_refresh) {
    refresh_rate_preset_.store(loaded_refresh_val, std::memory_order_release);
    const int32_t hz = GetRefreshRatePresetHz(loaded_refresh_val);
    crackdown2::SetLiveFpsCap(hz);
    REXLOG_INFO("NativeD3DDevice: loaded refresh rate preset {} ({}, {} Hz)", loaded_refresh_val,
                GetRefreshRatePresetName(loaded_refresh_val), hz);
  } else {
    apply_default_refresh();
  }

  ComputeEffectiveRenderScale(res_preset_, GetEffectiveAspectRatio(), render_scale_x_,
                              render_scale_y_);
  cache_auto_mode();
  last_observed_win_w_ = backend.width();
  last_observed_win_h_ = backend.height();
}

void NativeD3DDevice::SaveGraphicsSettings() const {
  if (graphics_ini_path_.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(graphics_ini_path_.parent_path(), ec);
  std::ofstream out(graphics_ini_path_, std::ios::trunc);
  if (out) {
    out << "display_mode_preset=" << display_mode_preset_.load(std::memory_order_acquire) << "\n";
    out << "monitor_index=" << pending_monitor_preset_.load(std::memory_order_acquire) << "\n";
    out << "resolution_preset=" << pending_res_preset_.load(std::memory_order_acquire) << "\n";
    out << "aspect_ratio_preset=" << pending_aspect_preset_.load(std::memory_order_acquire) << "\n";
    out << "render_distance_preset=" << render_distance_preset_.load(std::memory_order_acquire)
        << "\n";
    out << "shadow_res_preset=" << pending_shadow_preset_.load(std::memory_order_acquire) << "\n";
    out << "shadow_dist_preset=" << shadow_dist_preset_.load(std::memory_order_acquire) << "\n";
    out << "aniso_preset=" << aniso_preset_.load(std::memory_order_acquire) << "\n";
    out << "aa_preset=" << aa_preset_.load(std::memory_order_acquire) << "\n";
    out << "sharpness_preset=" << sharpness_preset_.load(std::memory_order_acquire) << "\n";
    out << "ao_preset=" << ao_preset_.load(std::memory_order_acquire) << "\n";
    out << "refresh_rate_preset=" << refresh_rate_preset_.load(std::memory_order_acquire) << "\n";
    out << "vsync_preset=" << vsync_preset_.load(std::memory_order_acquire) << "\n";
    out << "fov_preset=" << fov_preset_.load(std::memory_order_acquire) << "\n";
  }
}

void NativeD3DDevice::SetResolutionPreset(uint32_t preset) {
  if (preset >= kResolutionPresetCount) preset = 0u;
  pending_res_preset_.store(preset, std::memory_order_release);
  SaveGraphicsSettings();
  REXLOG_INFO("NativeD3DDevice: queued live resolution change -> {}",
              GetResolutionPresetName(preset));
}

void NativeD3DDevice::ApplyPendingResolutionChange() {
  const uint32_t target_mon = pending_monitor_preset_.load(std::memory_order_acquire);
  const uint32_t target_res = pending_res_preset_.load(std::memory_order_acquire);
  const uint32_t target_shadow = pending_shadow_preset_.load(std::memory_order_acquire);
  const uint32_t target_aspect_preset = pending_aspect_preset_.load(std::memory_order_acquire);
  const float target_aspect = GetEffectiveAspectRatio();

  auto& backend = D3D12Backend::Instance();
  uint32_t mon_w = 1280u, mon_h = 720u, mon_hz = 60u;
  backend.GetTargetMonitorMode(mon_w, mon_h, mon_hz);

  float target_sx = 1.0f, target_sy = 1.0f;
  ComputeEffectiveRenderScale(target_res, target_aspect, target_sx, target_sy);

  const bool explicit_change = (target_mon != monitor_preset_) || (target_res != res_preset_) ||
                               (target_shadow != shadow_preset_) ||
                               (target_aspect_preset != aspect_preset_);
  bool auto_change = false;
  if (!explicit_change && target_res == 0u &&
      (mon_w != last_auto_mon_w_ || mon_h != last_auto_mon_h_)) {
    auto_change = true;
  }
  if (!explicit_change && !auto_change && target_aspect_preset == 0u) {
    const uint64_t cur_swap = backend.phase_b_enabled() ? guest_swaps_ : stat_swaps_;
    const uint32_t bw = backend.width();
    const uint32_t bh = backend.height();
    if (bw != last_observed_win_w_ || bh != last_observed_win_h_) {
      last_observed_win_w_ = bw;
      last_observed_win_h_ = bh;
      last_win_resize_swap_ = cur_swap;
    }
    if (std::fabs(target_sx - render_scale_x_) > 0.015f &&
        cur_swap >= last_win_resize_swap_ + 15u) {
      auto_change = true;
    }
  }
  if (!explicit_change && !auto_change) return;

  const bool rt_size_changed = (std::fabs(target_sx - render_scale_x_) > 0.001f) ||
                               (std::fabs(target_sy - render_scale_y_) > 0.001f);
  const bool shadow_changed = (target_shadow != shadow_preset_) ||
                              (target_shadow == 0u &&
                               std::fabs(target_sy - render_scale_y_) > 0.001f);
  monitor_preset_ = target_mon;
  res_preset_ = target_res;
  shadow_preset_ = target_shadow;
  aspect_preset_ = target_aspect_preset;
  last_auto_mon_w_ = mon_w;
  last_auto_mon_h_ = mon_h;

  if (!rt_size_changed && !shadow_changed) {
    aa_reset_history_.store(true, std::memory_order_release);
    REXLOG_INFO("NativeD3DDevice: applied live aspect={} ({:.4f})",
                GetAspectRatioPresetName(aspect_preset_), target_aspect);
    return;
  }

  backend.WaitForGpuIdle();
  if (rt_size_changed) {
    ao_pass_.ReleaseTargets();
    aa_pass_.ReleaseTargets();
  }
  aa_reset_history_.store(true, std::memory_order_release);

  render_scale_x_ = target_sx;
  render_scale_y_ = target_sy;

  // Release all RT/DS and GPU-resolved textures (preserving descriptor slots) so they
  // lazily recreate at the new resolution / aspect / shadow scale on the very next frame.
  for (auto& kv : surfaces_) {
    auto& s = kv.second;
    s.resource.Reset();
    s.state = D3D12_RESOURCE_STATE_COMMON;
    s.res_w = 0;
    s.res_h = 0;
    s.res_format = DXGI_FORMAT_UNKNOWN;
    s.res_flags = D3D12_RESOURCE_FLAG_NONE;
    s.scaled = false;
    s.scale_x = 1.0f;
    s.scale_y = 1.0f;
    s.phys_width = s.width;
    s.phys_height = s.height;
  }
  depth_mirror_dirty_ = true;
  for (auto& kv : textures_) {
    auto& t = kv.second;
    if (t.gpu_owned) {
      t.resource.Reset();
      t.state = D3D12_RESOURCE_STATE_COMMON;
      t.res_w = 0;
      t.res_h = 0;
      t.res_format = DXGI_FORMAT_UNKNOWN;
      t.res_flags = D3D12_RESOURCE_FLAG_NONE;
      t.stitched_gen = 0;
      for (auto& tv : t.tile_variants) {
        tv.resource.Reset();
        tv.state = D3D12_RESOURCE_STATE_COMMON;
        tv.res_w = 0;
        tv.res_h = 0;
        tv.res_format = DXGI_FORMAT_UNKNOWN;
        tv.res_flags = D3D12_RESOURCE_FLAG_NONE;
      }
      t.has_tile_variants = false;
    }
  }
  for (auto& tc : tex_slot_cache_) tc = TexSlotCache{};
  tex_cb_valid_ = false;
  tex_dirty_mask_ = 0xFFFFFu;
  hot_tex_cache_.fill({});
  hot_surf_addr_.fill(0);
  hot_surf_ptr_.fill(nullptr);
  rt_state_valid_ = false;
  last_rt_fast_.valid = false;
  last_pso_fast_.valid = false;
  vs_dirty_bits_ = ~0ull;
  ps_dirty_bits_ = ~0ull;
  vs_last_frame_ = UINT64_MAX;
  ps_last_frame_ = UINT64_MAX;
  REXLOG_INFO(
      "NativeD3DDevice: applied live graphics res={} aspect={} ({:.4f}, {}x{}) shadows={} ({:.2f}x)",
      GetResolutionPresetName(res_preset_), GetAspectRatioPresetName(aspect_preset_), target_aspect,
      ScaleX(guest_width_), ScaleY(guest_height_), GetShadowResPresetName(shadow_preset_),
      EffectiveShadowScale());
}

// ============================================================================
// Tier 3 Phase B: replay-worker execution & guest command snapshotting
// ============================================================================

bool NativeD3DDevice::GuestDynRing::Init() {
  if (buf_) return true;
  buf_ = std::make_unique<uint8_t[]>(kCapacity);
  pending_write_pos_ = 0;
  cached_read_pos_ = 0;
  local_read_pos_ = 0;
  read_pos_.store(0, std::memory_order_relaxed);
  return static_cast<bool>(buf_);
}

void NativeD3DDevice::GuestDynRing::Destroy() {
  buf_.reset();
  pending_write_pos_ = 0;
  cached_read_pos_ = 0;
  local_read_pos_ = 0;
  read_pos_.store(0, std::memory_order_relaxed);
}

void NativeD3DDevice::GuestDynRing::WaitForSpace(size_t needed, SpscCmdRing& cmd_ring) {
  auto& backend = D3D12Backend::Instance();
  if (backend.shutting_down()) return;
  if (kCapacity - static_cast<size_t>(pending_write_pos_ - cached_read_pos_) >= needed) return;
  cmd_ring.FlushProducer(true);
  for (uint32_t iter = 0;; ++iter) {
    if (backend.shutting_down()) return;
    cached_read_pos_ = read_pos_.load(std::memory_order_acquire);
    if (kCapacity - static_cast<size_t>(pending_write_pos_ - cached_read_pos_) >= needed) return;
    if (iter < 256u) {
#if defined(__x86_64__) || defined(_M_X64)
      _mm_pause();
#endif
    } else if (iter < 1024u) {
      SwitchToThread();
    } else {
      if ((iter & 31u) == 0u) cmd_ring.FlushProducer(true);
      Sleep(1);
    }
  }
}

bool NativeD3DDevice::GuestDynRing::AllocateAndCopy(const uint8_t* src, uint32_t bytes,
                                                    SpscCmdRing& cmd_ring, uint64_t& out_pos) {
  if (!buf_ || !src || bytes == 0u) return false;
  const size_t aligned = (static_cast<size_t>(bytes) + 15u) & ~15u;
  if (aligned > 8u * 1024u * 1024u || aligned >= kCapacity / 2u) return false;
  const size_t write_off = static_cast<size_t>(pending_write_pos_ & kMask);
  if (write_off + aligned > kCapacity) {
    const size_t pad = kCapacity - write_off;
    WaitForSpace(pad + aligned, cmd_ring);
    pending_write_pos_ += pad;
    out_pos = pending_write_pos_;
    std::memcpy(buf_.get(), src, bytes);
    pending_write_pos_ += aligned;
    return true;
  }
  WaitForSpace(aligned, cmd_ring);
  out_pos = pending_write_pos_;
  std::memcpy(buf_.get() + write_off, src, bytes);
  pending_write_pos_ += aligned;
  return true;
}

void NativeD3DDevice::EnsurePhaseBInitialized() {
  if (phase_b_hook_installed_) return;
  auto& backend = D3D12Backend::Instance();
  if (!backend.phase_b_enabled()) return;
  if (!dyn_ring_.Init()) {
    REXLOG_WARN("NativeD3DDevice: failed to allocate GuestDynRing (64 MB)");
  }
  if (device_guest_addr_ && guest_base_) {
    std::memcpy(worker_cdev_buf_, guest_base_ + device_guest_addr_, CDeviceOffset::kSize);
  }
  backend.SetDevPacketHandler([this](const CmdPacketHeader& hdr, const uint8_t* payload) {
    ExecuteWorkerPacket(hdr, payload);
  });
  phase_b_cached_ = true;
  phase_b_hook_installed_ = true;
}

const uint8_t* NativeD3DDevice::ActiveCDevicePtr() const {
  if (worker_cdev_active_) return worker_cdev_buf_;
  if (device_guest_addr_ && guest_base_) {
    return GuestVirtPtr(guest_base_, device_guest_addr_);
  }
  return nullptr;
}

static inline void DynBloomBits(uint32_t addr, uint32_t& w0, uint64_t& m0,
                                uint32_t& w1, uint64_t& m1) {
  const uint32_t b0 = (addr * 2654435761u) >> 23;
  const uint32_t b1 = ((addr ^ (addr >> 13)) * 0x85EBCA6Bu) >> 23;
  w0 = b0 >> 6;
  m0 = 1ull << (b0 & 63u);
  w1 = b1 >> 6;
  m1 = 1ull << (b1 & 63u);
}

void NativeD3DDevice::PublishDynamicPhysAddr(uint32_t addr) {
  if (!addr) return;
  const size_t start = static_cast<size_t>((addr * 2654435761u) >> 20) & (kDynPhysSlots - 1u);
  for (size_t p = 0; p < 16u; ++p) {
    auto& slot = guest_dyn_phys_[(start + p) & (kDynPhysSlots - 1u)];
    uint32_t cur = slot.load(std::memory_order_relaxed);
    if (cur == addr) return;
    if (cur == 0u) {
      if (slot.compare_exchange_strong(cur, addr, std::memory_order_release,
                                       std::memory_order_relaxed)) {
        uint32_t w0 = 0, w1 = 0;
        uint64_t m0 = 0, m1 = 0;
        DynBloomBits(addr, w0, m0, w1, m1);
        if ((guest_dyn_bloom_[w0].load(std::memory_order_relaxed) & m0) == 0ull) {
          guest_dyn_bloom_[w0].fetch_or(m0, std::memory_order_release);
        }
        if ((guest_dyn_bloom_[w1].load(std::memory_order_relaxed) & m1) == 0ull) {
          guest_dyn_bloom_[w1].fetch_or(m1, std::memory_order_release);
        }
        return;
      }
      if (cur == addr) return;
    }
  }
}

bool NativeD3DDevice::IsDynamicPhysAddr(uint32_t addr) const {
  if (!addr) return false;
  if (guest_dyn_mru_[0] == addr || guest_dyn_mru_[1] == addr ||
      guest_dyn_mru_[2] == addr || guest_dyn_mru_[3] == addr) {
    return true;
  }
  uint32_t w0 = 0, w1 = 0;
  uint64_t m0 = 0, m1 = 0;
  DynBloomBits(addr, w0, m0, w1, m1);
  if ((guest_dyn_bloom_[w0].load(std::memory_order_acquire) & m0) == 0ull ||
      (guest_dyn_bloom_[w1].load(std::memory_order_acquire) & m1) == 0ull) {
    return false;
  }
  const size_t start = static_cast<size_t>((addr * 2654435761u) >> 20) & (kDynPhysSlots - 1u);
  for (size_t p = 0; p < 16u; ++p) {
    const uint32_t cur = guest_dyn_phys_[(start + p) & (kDynPhysSlots - 1u)].load(std::memory_order_relaxed);
    if (cur == addr) {
      guest_dyn_mru_[guest_dyn_mru_pos_ & 3u] = addr;
      ++guest_dyn_mru_pos_;
      return true;
    }
    if (cur == 0u) return false;
  }
  return false;
}

bool NativeD3DDevice::ComputeGuestVFetchStreamSlice(const GuestStreamBound& b, uint32_t first_in,
                                                    uint32_t span_in, const uint8_t* guest_base,
                                                    uint32_t dev_addr, uint32_t& out_fv,
                                                    uint32_t& out_cnt) {
  if (b.mode == 4u) return false;
  if (b.mode == 1u) {
    out_fv = first_in;
    out_cnt = (span_in > first_in) ? (span_in - first_in) : 1u;
    return true;
  }
  if (b.mode == 2u) {
    float min_s = b.min_scale;
    float max_s = b.max_scale;
    bool ok = true;
    if ((b.bound_flags & 1u) != 0u) {
      if (dev_addr != 0u && guest_base != nullptr) {
        const uint32_t raw =
            ReadBE32(guest_base, dev_addr + CDeviceOffset::kVsConstants +
                                     b.const_reg * 16u + b.const_comp * 4u);
        float cs = 0.0f;
        std::memcpy(&cs, &raw, 4);
        if (std::isfinite(cs) && cs > 0.0f && cs <= 1.0f) {
          min_s = std::min(min_s, cs);
          max_s = std::max(max_s, cs);
        } else {
          ok = false;
        }
      } else {
        ok = false;
      }
    }
    if (ok && min_s > 0.0f && max_s >= min_s) {
      const uint32_t lo = static_cast<uint32_t>(
          std::floor(static_cast<double>(first_in) * static_cast<double>(min_s)));
      out_fv = (lo > 1u) ? (lo - 1u) : 0u;
      const uint32_t hi = std::min(
          span_in,
          static_cast<uint32_t>(
              std::floor(static_cast<double>(span_in > 0u ? (span_in - 1u) : 0u) *
                             static_cast<double>(max_s) +
                         1e-3)) +
              2u);
      out_cnt = (hi > out_fv) ? (hi - out_fv) : 1u;
      return true;
    }
    out_fv = 0u;
    out_cnt = span_in;
    return true;
  }
  if (b.mode == 3u) {
    auto ReadConstF = [&](uint16_t reg, uint8_t comp) -> float {
      if (!dev_addr || !guest_base || reg >= 256u || comp >= 4u) return -1.0f;
      const uint32_t raw =
          ReadBE32(guest_base, dev_addr + CDeviceOffset::kVsConstants + reg * 16u + comp * 4u);
      float v = 0.0f;
      std::memcpy(&v, &raw, 4);
      return v;
    };
    const float a = ((b.bound_flags & 1u) != 0u) ? b.min_scale : ReadConstF(b.const_reg, b.const_comp);
    const float bval =
        ((b.bound_flags & 2u) != 0u) ? b.max_scale : ReadConstF(b.bias_reg, b.bias_comp);
    if (std::isfinite(a) && std::isfinite(bval) && a >= 0.0f && bval >= 0.0f &&
        (a + bval) >= 1.0f && (a + bval) <= 65536.0f) {
      out_fv = 0u;
      out_cnt = std::min(
          span_in,
          static_cast<uint32_t>(std::floor(static_cast<double>(a) + bval + 1e-3)) + 2u);
      return true;
    }
    out_fv = 0u;
    out_cnt = span_in;
    return true;
  }
  if (b.mode == 5u) {
    auto ReadConstF = [&](uint16_t reg, uint8_t comp) -> float {
      if (!dev_addr || !guest_base || reg >= 256u || comp >= 4u) return -1.0f;
      const uint32_t raw =
          ReadBE32(guest_base, dev_addr + CDeviceOffset::kVsConstants + reg * 16u + comp * 4u);
      float v = 0.0f;
      std::memcpy(&v, &raw, 4);
      return v;
    };
    const float vpr = ReadConstF(b.const_reg, 3u);
    const float rcap = ReadConstF(b.const_reg, 1u);
    if (std::isfinite(vpr) && std::isfinite(rcap) && vpr >= 1.0f && rcap >= 1.0f && span_in > 0u) {
      const uint32_t max_ribbon = static_cast<uint32_t>(std::floor(
          (static_cast<double>(span_in - 1u) + 0.5) / static_cast<double>(vpr)));
      const double max_verts_d =
          static_cast<double>(max_ribbon + 1u) * static_cast<double>(rcap);
      if (std::isfinite(max_verts_d) && max_verts_d >= 1.0 && max_verts_d <= 65536.0) {
        out_fv = 0u;
        out_cnt = std::max(span_in, static_cast<uint32_t>(std::ceil(max_verts_d)) + 2u);
        return true;
      }
    }
    out_fv = 0u;
    out_cnt = span_in;
    return true;
  }
  out_fv = 0u;
  out_cnt = span_in;
  return true;
}

void NativeD3DDevice::PublishVsVFetchInfo(uint32_t vs_addr, uint32_t decl_addr,
                                          const CompiledShader& vs,
                                          const GuestVertexDecl* decl) {
  if (!vs_addr) return;
  const uint64_t key = (static_cast<uint64_t>(vs_addr) << 32) | decl_addr;
  const uint64_t chash = vs.hash ^ (decl ? (decl->hash * 0x9E3779B97F4A7C15ull) : 0ull);
  if (last_published_vf_key_ == key && last_published_vf_hash_ == chash) return;
  const size_t memo_idx =
      static_cast<size_t>(((vs_addr ^ (decl_addr * 0x9E3779B1u)) * 2654435761u) >> 23) &
      (kPublishedVfMemoSlots - 1u);
  if (published_vf_memo_[memo_idx].key == key &&
      published_vf_memo_[memo_idx].content_hash == chash) {
    last_published_vf_key_ = key;
    last_published_vf_hash_ = chash;
    return;
  }

  const size_t start =
      static_cast<size_t>(((vs_addr ^ (decl_addr * 0x9E3779B1u)) * 2654435761u) >> 22) &
      (kVsProgVfSlots - 1u);
  size_t target = start;
  for (size_t p = 0; p < 4u; ++p) {
    const size_t idx = (start + p) & (kVsProgVfSlots - 1u);
    auto& slot = guest_vs_vfetch_slots_[idx];
    const uint32_t seq = slot.seq.load(std::memory_order_relaxed);
    if (seq != 0u && slot.key == key && slot.content_hash == chash) {
      published_vf_memo_[memo_idx] = {key, chash};
      last_published_vf_key_ = key;
      last_published_vf_hash_ = chash;
      return;
    }
    if (seq == 0u || slot.key == key) {
      target = idx;
      break;
    }
  }

  GuestStreamBound st[4]{};
  if (!vs.uses_programmable_vfetch) {
    for (uint32_t s = 0; s < 4u; ++s) st[s].mode = 1u;
  } else if (decl && !decl->elements.empty() && !vs.vfetch_slots.empty() &&
             !vs.vfetch_bounds.empty()) {
    uint32_t slot_count_s[4]{};
    bool all_direct[4] = {true, true, true, true};
    bool all_scale[4] = {true, true, true, true};
    bool has_const[4]{};
    uint16_t s_creg[4]{};
    uint8_t s_ccomp[4]{};
    float s_min_s[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float s_max_s[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    bool all_m3[4] = {true, true, true, true};
    bool all_m3_lit[4] = {true, true, true, true};
    bool all_m5[4] = {true, true, true, true};
    bool s_m5_has[4]{};
    uint16_t s_m5_creg[4]{};
    float s_m3_max_sum[4]{};
    bool s_m3_first[4] = {true, true, true, true};
    uint8_t s_m3_flags[4]{};
    uint16_t s_m3_creg[4]{}, s_m3_breg[4]{};
    uint8_t s_m3_ccomp[4]{}, s_m3_bcomp[4]{};
    float s_m3_lita[4]{}, s_m3_litb[4]{};

    const size_t nslots = std::min<size_t>(vs.vfetch_slots.size(), 16u);
    int8_t slot_stream[16]{};
    for (size_t i = 0; i < 16u; ++i) slot_stream[i] = -1;

    for (size_t si = 0; si < nslots; ++si) {
      const auto& vfs = vs.vfetch_slots[si];
      uint32_t s = 4u;
      for (const auto& e : decl->elements) {
        if (e.usage == vfs.usage && e.usage_index == vfs.usage_index) {
          if (e.stream < 4u) s = e.stream;
          break;
        }
      }
      if (s >= 4u) continue;
      slot_stream[si] = static_cast<int8_t>(s);
      ++slot_count_s[s];
      if (si >= vs.vfetch_bounds.size()) {
        all_direct[s] = false;
        all_scale[s] = false;
        all_m3[s] = false;
        all_m5[s] = false;
        continue;
      }
      const auto& bd = vs.vfetch_bounds[si];
      if (bd.mode == 5u && bd.const_reg < 256u) {
        all_direct[s] = false;
        all_scale[s] = false;
        all_m3[s] = false;
        if (!s_m5_has[s]) {
          s_m5_has[s] = true;
          s_m5_creg[s] = bd.const_reg;
        } else if (s_m5_creg[s] != bd.const_reg) {
          all_m5[s] = false;
        }
      } else if (bd.mode == 4u) {
        all_m5[s] = false;
        s_min_s[s] = std::min(s_min_s[s], 1.0f);
        s_max_s[s] = std::max(s_max_s[s], 1.0f);
        all_m3[s] = false;
      } else if (bd.mode == 1u && std::isfinite(bd.literal_scale) && bd.literal_scale > 0.0f &&
                 bd.literal_scale <= 1.0f) {
        all_direct[s] = false;
        all_m5[s] = false;
        s_min_s[s] = std::min(s_min_s[s], bd.literal_scale);
        s_max_s[s] = std::max(s_max_s[s], bd.literal_scale);
        all_m3[s] = false;
      } else if (bd.mode == 2u && bd.const_reg < 256u && bd.const_comp < 4u) {
        all_direct[s] = false;
        all_m3[s] = false;
        all_m5[s] = false;
        if (!has_const[s]) {
          has_const[s] = true;
          s_creg[s] = bd.const_reg;
          s_ccomp[s] = bd.const_comp;
        } else if (s_creg[s] != bd.const_reg || s_ccomp[s] != bd.const_comp) {
          all_scale[s] = false;
        }
      } else if (bd.mode == 3u) {
        all_direct[s] = false;
        all_scale[s] = false;
        all_m5[s] = false;
        const bool lit_a = (bd.bound_flags & 1u) != 0u;
        const bool lit_b = (bd.bound_flags & 2u) != 0u;
        if (lit_a && (!std::isfinite(bd.literal_scale) || bd.literal_scale < 0.0f)) {
          all_m3[s] = false;
        } else if (lit_b && (!std::isfinite(bd.literal_bias) || bd.literal_bias < 0.0f)) {
          all_m3[s] = false;
        } else {
          if (lit_a && lit_b) {
            s_m3_max_sum[s] = std::max(s_m3_max_sum[s], bd.literal_scale + bd.literal_bias);
          } else {
            all_m3_lit[s] = false;
          }
          if (s_m3_first[s]) {
            s_m3_first[s] = false;
            s_m3_flags[s] = bd.bound_flags;
            s_m3_creg[s] = bd.const_reg;
            s_m3_ccomp[s] = bd.const_comp;
            s_m3_breg[s] = bd.bias_reg;
            s_m3_bcomp[s] = bd.bias_comp;
            s_m3_lita[s] = bd.literal_scale;
            s_m3_litb[s] = bd.literal_bias;
          } else if (s_m3_flags[s] != bd.bound_flags || s_m3_creg[s] != bd.const_reg ||
                     s_m3_ccomp[s] != bd.const_comp || s_m3_breg[s] != bd.bias_reg ||
                     s_m3_bcomp[s] != bd.bias_comp ||
                     (lit_a && s_m3_lita[s] != bd.literal_scale) ||
                     (lit_b && s_m3_litb[s] != bd.literal_bias)) {
            if (!all_m3_lit[s]) all_m3[s] = false;
          }
        }
      } else {
        all_direct[s] = false;
        all_scale[s] = false;
        all_m3[s] = false;
        all_m5[s] = false;
      }
    }

    bool any_sm0 = false;
    for (uint32_t s = 0; s < 4u; ++s) {
      if (slot_count_s[s] == 0u) {
        st[s].mode = 4u;
      } else if (all_direct[s]) {
        st[s].mode = 1u;
      } else if (all_scale[s] && (has_const[s] || (s_min_s[s] > 0.0f && s_max_s[s] >= s_min_s[s]))) {
        st[s].mode = 2u;
        st[s].bound_flags = has_const[s] ? 1u : 0u;
        st[s].const_reg = s_creg[s];
        st[s].const_comp = s_ccomp[s];
        st[s].min_scale = s_min_s[s];
        st[s].max_scale = s_max_s[s];
      } else if (all_m3[s] && all_m3_lit[s] && s_m3_max_sum[s] >= 1.0f &&
                 s_m3_max_sum[s] <= 65536.0f) {
        st[s].mode = 3u;
        st[s].bound_flags = 3u;
        st[s].min_scale = s_m3_max_sum[s];
        st[s].max_scale = 0.0f;
      } else if (all_m3[s] && !s_m3_first[s]) {
        st[s].mode = 3u;
        st[s].bound_flags = s_m3_flags[s];
        st[s].const_reg = s_m3_creg[s];
        st[s].const_comp = s_m3_ccomp[s];
        st[s].bias_reg = s_m3_breg[s];
        st[s].bias_comp = s_m3_bcomp[s];
        st[s].min_scale = s_m3_lita[s];
        st[s].max_scale = s_m3_litb[s];
      } else if (all_m5[s] && s_m5_has[s]) {
        st[s].mode = 5u;
        st[s].const_reg = s_m5_creg[s];
      } else {
        st[s].mode = 0u;
        any_sm0 = true;
      }
    }

    if (any_sm0) {
      static std::array<std::atomic<uint64_t>, 16> s_sm0_logged{};
      for (auto& lslot : s_sm0_logged) {
        uint64_t cur = lslot.load(std::memory_order_relaxed);
        if (cur == key) break;
        if (cur == 0ull && lslot.compare_exchange_strong(cur, key, std::memory_order_relaxed)) {
          char bbuf[224]{};
          size_t boff = 0;
          for (size_t i = 0; i < vs.vfetch_bounds.size() && boff + 28 < sizeof(bbuf); ++i) {
            const auto& bd = vs.vfetch_bounds[i];
            boff += static_cast<size_t>(std::snprintf(
                bbuf + boff, sizeof(bbuf) - boff, "%s%zu(s%d):m%u(f%u,r%u.%u,%.2f)",
                i ? " " : "", i, (i < 16u) ? static_cast<int>(slot_stream[i]) : -1, bd.mode,
                bd.bound_flags, bd.const_reg, bd.const_comp, bd.literal_scale));
          }
          REXLOG_INFO("NativeD3DDevice [vf_sm0]: vs=0x{:08X} decl=0x{:08X} hash={:016X} n={} [{}]",
                      vs_addr, decl_addr, vs.hash, vs.vfetch_bounds.size(), bbuf);
          break;
        }
      }
    }
  } else {
    for (uint32_t s = 0; s < 4u; ++s) st[s].mode = 0u;
  }

  auto& slot = guest_vs_vfetch_slots_[target];
  const uint32_t s0 = slot.seq.load(std::memory_order_relaxed);
  slot.seq.store(s0 + 1u, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  slot.key = key;
  slot.content_hash = chash;
  slot.prog_vfetch = vs.uses_programmable_vfetch ? 1u : 0u;
  for (uint32_t s = 0; s < 4u; ++s) slot.stream[s] = st[s];
  slot.seq.store(s0 + 2u, std::memory_order_release);
  last_published_vf_key_ = key;
  last_published_vf_hash_ = chash;
  const size_t memo_slot =
      static_cast<size_t>(((vs_addr ^ (decl_addr * 0x9E3779B1u)) * 2654435761u) >> 23) &
      (kPublishedVfMemoSlots - 1u);
  published_vf_memo_[memo_slot] = {key, chash};
}

NativeD3DDevice::GuestVsVFetchInfo NativeD3DDevice::QueryVsVFetchInfo(uint32_t vs_addr,
                                                                      uint32_t decl_addr) const {
  GuestVsVFetchInfo info{};
  if (!vs_addr) return info;
  const uint64_t target_key = (static_cast<uint64_t>(vs_addr) << 32) | decl_addr;
  const size_t start =
      static_cast<size_t>(((vs_addr ^ (decl_addr * 0x9E3779B1u)) * 2654435761u) >> 22) &
      (kVsProgVfSlots - 1u);
  for (size_t p = 0; p < 4u; ++p) {
    const size_t idx = (start + p) & (kVsProgVfSlots - 1u);
    const auto& slot = guest_vs_vfetch_slots_[idx];
    const uint32_t s0 = slot.seq.load(std::memory_order_acquire);
    if (s0 == 0u) return info;
    if ((s0 & 1u) != 0u) continue;
    const uint64_t k = slot.key;
    const uint8_t pf = slot.prog_vfetch;
    GuestStreamBound st[4];
    for (uint32_t s = 0; s < 4u; ++s) st[s] = slot.stream[s];
    std::atomic_thread_fence(std::memory_order_acquire);
    if (slot.seq.load(std::memory_order_relaxed) == s0 && k == target_key) {
      info.valid = true;
      info.prog_vfetch = (pf != 0u);
      for (uint32_t s = 0; s < 4u; ++s) info.stream[s] = st[s];
      return info;
    }
  }
  return info;
}

bool NativeD3DDevice::QueryGuestSurfDims(uint32_t surf_addr, GuestSurfMeta& out) {
  if (!surf_addr) return false;
  {
    std::lock_guard<std::mutex> gl(guest_meta_mutex_);
    if (auto it = guest_surfs_.find(surf_addr); it != guest_surfs_.end()) {
      out = it->second;
      return true;
    }
  }
  if (!guest_base_) return false;
  // Fallback for in-place XGSetSurfaceHeader D3DSurface objects (matches GetOrDiscoverSurface).
  const uint32_t dw36 = ReadBE32(guest_base_, surf_addr + 36);
  uint32_t w = ((dw36 >> 18) & 0x3FFFu) + 1u;
  uint32_t h = ((dw36 >> 3) & 0x7FFFu) + 1u;
  if (dw36 == 0 || w > 4096u || h > 4096u) {
    w = guest_width_;
    h = guest_height_;
  }
  uint32_t tile_h = 0u;
  if (w == guest_width_ / 2u && h < guest_height_ / 2u && h >= 200u) {
    tile_h = h;
    h = guest_height_ / 2u;
  }
  out = {w, h, tile_h};
  return true;
}

bool NativeD3DDevice::LookupGuestVb(uint32_t vb_addr, uint32_t& out_data, uint32_t& out_size,
                                    bool& out_virtual) {
  out_data = 0;
  out_size = 0;
  out_virtual = false;
  if (!vb_addr || !guest_base_) return false;
  auto& slot = guest_vb_lookup_cache_[GuestVbCacheSlot(vb_addr)];
  const uint32_t s0 = slot.seq.load(std::memory_order_acquire);
  if (s0 != 0u && (s0 & 1u) == 0u) {
    const uint32_t ca = slot.addr;
    const uint32_t cd = slot.data;
    const uint32_t cs = slot.size;
    const uint8_t cv = slot.is_virtual;
    std::atomic_thread_fence(std::memory_order_acquire);
    if (slot.seq.load(std::memory_order_relaxed) == s0 && ca == vb_addr) {
      if (cv) {
        out_data = cd;
        out_size = cs;
        out_virtual = true;
        return out_data != 0u;
      }
      out_data = ReadBE32(guest_base_, vb_addr + 24) & ~3u;
      out_size = (ReadBE32(guest_base_, vb_addr + 28) & 0x00FFFFFFu) * 4u;
      return out_data != 0u;
    }
  }
  if (guest_vbs_count_.load(std::memory_order_acquire) != 0u) {
    std::lock_guard<std::mutex> gl(guest_meta_mutex_);
    if (auto it = guest_vbs_.find(vb_addr); it != guest_vbs_.end()) {
      out_data = it->second.data_addr;
      out_size = it->second.size_bytes;
      out_virtual = true;
      WriteGuestBufCacheSlot(slot, vb_addr, out_data, out_size, 1u, 0u);
      return out_data != 0u;
    }
    WriteGuestBufCacheSlot(slot, vb_addr, 0u, 0u, 0u, 0u);
  }
  out_data = ReadBE32(guest_base_, vb_addr + 24) & ~3u;
  out_size = (ReadBE32(guest_base_, vb_addr + 28) & 0x00FFFFFFu) * 4u;
  return out_data != 0u;
}

bool NativeD3DDevice::LookupGuestIb(uint32_t ib_addr, uint32_t& out_data, uint32_t& out_size,
                                    bool& out_32, bool& out_virtual) {
  out_data = 0;
  out_size = 0;
  out_32 = false;
  out_virtual = false;
  if (!ib_addr || !guest_base_) return false;
  auto& slot = guest_ib_lookup_cache_[GuestIbCacheSlot(ib_addr)];
  const uint32_t s0 = slot.seq.load(std::memory_order_acquire);
  if (s0 != 0u && (s0 & 1u) == 0u) {
    const uint32_t ca = slot.addr;
    const uint32_t cd = slot.data;
    const uint32_t cs = slot.size;
    const uint8_t cv = slot.is_virtual;
    const uint8_t c32 = slot.is_32bit;
    std::atomic_thread_fence(std::memory_order_acquire);
    if (slot.seq.load(std::memory_order_relaxed) == s0 && ca == ib_addr) {
      if (cv) {
        out_data = cd;
        out_size = cs;
        out_32 = (c32 != 0u);
        out_virtual = true;
        return out_data != 0u;
      }
      out_data = ReadBE32(guest_base_, ib_addr + 24);
      out_32 = (ReadBE32(guest_base_, ib_addr + 0) & 0x04000000u) != 0;
      return out_data != 0u;
    }
  }
  if (guest_ibs_count_.load(std::memory_order_acquire) != 0u) {
    std::lock_guard<std::mutex> gl(guest_meta_mutex_);
    if (auto it = guest_ibs_.find(ib_addr); it != guest_ibs_.end()) {
      out_data = it->second.data_addr;
      out_size = it->second.size_bytes;
      out_32 = it->second.is_32bit;
      out_virtual = true;
      WriteGuestBufCacheSlot(slot, ib_addr, out_data, out_size, 1u,
                             static_cast<uint8_t>(out_32 ? 1u : 0u));
      return out_data != 0u;
    }
    WriteGuestBufCacheSlot(slot, ib_addr, 0u, 0u, 0u, 0u);
  }
  out_data = ReadBE32(guest_base_, ib_addr + 24);
  out_32 = (ReadBE32(guest_base_, ib_addr + 0) & 0x04000000u) != 0;
  return out_data != 0u;
}

void NativeD3DDevice::HandleGuestSyncReset() {
  guest_has_tex_ = false;
  guest_tex_hdr_valid_mask_ = 0u;
  guest_tex_hdr_checked_mask_ = 0u;
  guest_tex_nonzero_mask_ = 0u;
  guest_tex_hdr_last_swap_ = UINT64_MAX;
  guest_has_fc_ = false;
  guest_has_regs_ = false;
  guest_has_streams_ = false;
  guest_vs_dirty_ = ~0ull;
  guest_ps_dirty_ = ~0ull;
}

void NativeD3DDevice::SyncAndPushGuestState(bool need_regs_and_consts, bool need_streams,
                                            uint32_t live_ib) {
  auto& ring = D3D12Backend::Instance().cmd_ring();
  auto plk = ring.LockProducer();
  SyncAndPushGuestStateUnlocked(ring, need_regs_and_consts, need_streams, live_ib);
}

void NativeD3DDevice::SyncAndPushGuestStateUnlocked(SpscCmdRing& ring, bool need_regs_and_consts,
                                                    bool need_streams, uint32_t live_ib) {
  if (!g_guest_saw_first_draw && need_streams && D3D12Backend::Instance().gpu_prof_enabled()) {
    g_guest_saw_first_draw = true;
    g_guest_first_draw_t = std::chrono::steady_clock::now();
  }
  if (need_regs_and_consts && device_guest_addr_ && guest_base_) {
    uint8_t* dev_mut = guest_base_ + device_guest_addr_;

    // 1. VS float constants (64 chunks of 64B, MSB-first dirty mask)
    uint64_t raw_vs_dirty = 0ull;
    std::memcpy(&raw_vs_dirty, dev_mut, 8);
    uint64_t vs_mask = guest_vs_dirty_;
    if (raw_vs_dirty != 0ull) {
      vs_mask |= _byteswap_uint64(raw_vs_dirty);
      std::memset(dev_mut, 0, 8);
    }
    guest_vs_dirty_ = 0ull;
    if (vs_mask != 0ull) {
      const uint32_t n = static_cast<uint32_t>(__builtin_popcountll(vs_mask));
      const uint32_t pbytes = static_cast<uint32_t>(sizeof(CmdDevConstChunksHdr)) + n * 64u;
      if (uint8_t* dst = ring.ReserveUnlocked(CmdOp::kDevSetVsConstChunks, pbytes)) {
        const CmdDevConstChunksHdr hdr{vs_mask};
        std::memcpy(dst, &hdr, sizeof(hdr));
        dst += sizeof(hdr);
        const uint8_t* src_base = dev_mut + CDeviceOffset::kVsConstants;
        uint64_t m = vs_mask;
        while (m != 0ull) {
          const uint32_t c = static_cast<uint32_t>(__builtin_clzll(m));
          const uint64_t shifted = m << c;
          const uint32_t run = (shifted == ~0ull) ? (64u - c) : static_cast<uint32_t>(__builtin_clzll(~shifted));
          const uint32_t bytes = run << 6;
          std::memcpy(dst, src_base + (c << 6), bytes);
          dst += bytes;
          m = (c + run >= 64u) ? 0ull : (m & (~0ull >> (c + run)));
        }
        ring.CommitUnlocked(pbytes);
      }
    }

    // 2. PS float constants (56 chunks of 64B = 3584B, MSB-first dirty mask)
    uint64_t raw_ps_dirty = 0ull;
    std::memcpy(&raw_ps_dirty, dev_mut + 8, 8);
    uint64_t ps_mask = guest_ps_dirty_;
    if (raw_ps_dirty != 0ull) {
      ps_mask |= _byteswap_uint64(raw_ps_dirty);
      std::memset(dev_mut + 8, 0, 8);
    }
    guest_ps_dirty_ = 0ull;
    ps_mask &= 0xFFFFFFFFFFFFFF00ull;  // clamp to 56 chunks (224 float4s)
    if (ps_mask != 0ull) {
      const uint32_t n = static_cast<uint32_t>(__builtin_popcountll(ps_mask));
      const uint32_t pbytes = static_cast<uint32_t>(sizeof(CmdDevConstChunksHdr)) + n * 64u;
      if (uint8_t* dst = ring.ReserveUnlocked(CmdOp::kDevSetPsConstChunks, pbytes)) {
        const CmdDevConstChunksHdr hdr{ps_mask};
        std::memcpy(dst, &hdr, sizeof(hdr));
        dst += sizeof(hdr);
        const uint8_t* src_base = dev_mut + CDeviceOffset::kPsConstants;
        uint64_t m = ps_mask;
        while (m != 0ull) {
          const uint32_t c = static_cast<uint32_t>(__builtin_clzll(m));
          const uint64_t shifted = m << c;
          const uint32_t run = (shifted == ~0ull) ? (64u - c) : static_cast<uint32_t>(__builtin_clzll(~shifted));
          const uint32_t bytes = run << 6;
          std::memcpy(dst, src_base + (c << 6), bytes);
          dst += bytes;
          m = (c + run >= 64u) ? 0ull : (m & (~0ull >> (c + run)));
        }
        ring.CommitUnlocked(pbytes);
      }
    }

    // 3. Bound textures (0..19) as raw BE bytes + snapshot in-place D3DTexture headers (dw0..dw5)
    if (guest_tex_hdr_last_swap_ != guest_swaps_) {
      guest_tex_hdr_last_swap_ = guest_swaps_;
      guest_tex_hdr_checked_mask_ = 0u;
    }
    const uint8_t* tex_src = dev_mut + CDeviceOffset::kTexture0;
    const bool tex_dirty =
        !guest_has_tex_ ||
        std::memcmp(tex_src, guest_last_tex_.tex, sizeof(guest_last_tex_.tex)) != 0;
    uint32_t nz_mask = guest_tex_nonzero_mask_;
    if (tex_dirty) {
      nz_mask = 0u;
      for (uint32_t i = 0; i < 20u; ++i) {
        uint32_t w = 0;
        std::memcpy(&w, tex_src + i * 4u, 4u);
        if (w != 0u) nz_mask |= (1u << i);
        if (!guest_has_tex_ || w != guest_last_tex_.tex[i]) {
          guest_last_tex_.tex[i] = w;
          guest_tex_hdr_valid_mask_ &= ~(1u << i);
          guest_tex_hdr_checked_mask_ &= ~(1u << i);
        }
      }
      guest_tex_nonzero_mask_ = nz_mask;
      guest_has_tex_ = true;
      ring.PushUnlocked(CmdOp::kDevSetTextures, guest_last_tex_);
    }
    uint32_t need_check = guest_tex_nonzero_mask_ & ~guest_tex_hdr_checked_mask_;
    if (need_check != 0u) {
      uint32_t hdr_dirty_mask = 0u;
      uint32_t hdr_buf[20][6];
      while (need_check != 0u) {
        const uint32_t i = static_cast<uint32_t>(__builtin_ctz(need_check));
        need_check &= need_check - 1u;
        const uint32_t taddr = BSwap32(guest_last_tex_.tex[i]);
        if (taddr < 0x10000u || taddr > 0xFFFFFFC0u) {
          static uint32_t s_skip_addr_logs = 0;
          if (s_skip_addr_logs < 16u) {
            ++s_skip_addr_logs;
            REXLOG_INFO("TEX_SKIP_ADDR: slot={} addr=0x{:08X}", i, taddr);
          }
          guest_tex_hdr_valid_mask_ &= ~(1u << i);
          guest_tex_hdr_checked_mask_ |= (1u << i);
          continue;
        }
        const bool was_valid = (guest_tex_hdr_valid_mask_ & (1u << i)) != 0u;
        const uint8_t* tp = GuestVirtPtr(guest_base_, taddr) + 28;
        std::memcpy(hdr_buf[i], tp, 24u);
        guest_tex_hdr_checked_mask_ |= (1u << i);
        if (!was_valid || std::memcmp(hdr_buf[i], guest_last_tex_hdr_[i], 24u) != 0) {
          std::memcpy(guest_last_tex_hdr_[i], hdr_buf[i], 24u);
          guest_tex_hdr_valid_mask_ |= (1u << i);
          hdr_dirty_mask |= (1u << i);
        }
      }
      if (hdr_dirty_mask != 0u) {
        const uint32_t n = static_cast<uint32_t>(__builtin_popcount(hdr_dirty_mask));
        const uint32_t pbytes = static_cast<uint32_t>(sizeof(CmdDevTexHeadersHdr)) + n * 24u;
        if (uint8_t* dst = ring.ReserveUnlocked(CmdOp::kDevSetTexHeaders, pbytes)) {
          const CmdDevTexHeadersHdr hdr{hdr_dirty_mask};
          std::memcpy(dst, &hdr, sizeof(hdr));
          dst += sizeof(hdr);
          uint32_t m = hdr_dirty_mask;
          while (m != 0u) {
            const uint32_t i = static_cast<uint32_t>(__builtin_ctz(m));
            m &= m - 1u;
            std::memcpy(dst, hdr_buf[i], 24u);
            dst += 24u;
          }
          ring.CommitUnlocked(pbytes);
        }
      }
    }

    // 4. Fetch constant sampler DWORDs (dw0, dw3, dw4 for slots 0..19) as raw BE bytes
    bool fc_dirty = !guest_has_fc_;
    const uint8_t* fc_base = dev_mut + CDeviceOffset::kFetchConstants;
    for (uint32_t slot = 0; slot < 20u; ++slot) {
      const uint8_t* fp = fc_base + slot * 24u;
      uint32_t d0 = 0, d3 = 0, d4 = 0;
      std::memcpy(&d0, fp + 0u, 4u);
      std::memcpy(&d3, fp + 12u, 4u);
      std::memcpy(&d4, fp + 16u, 4u);
      uint32_t* dst = &guest_last_fc_.dw034[slot * 3u];
      if (((d0 ^ dst[0]) | (d3 ^ dst[1]) | (d4 ^ dst[2])) != 0u) {
        dst[0] = d0;
        dst[1] = d3;
        dst[2] = d4;
        fc_dirty = true;
      }
    }
    if (fc_dirty) {
      guest_has_fc_ = true;
      ring.PushUnlocked(CmdOp::kDevSetFetchConsts, guest_last_fc_);
    }

    // 5. Draw registers (raw BE bytes) - compare in place to skip zero-init/memcmp when unchanged.
    auto LoadRaw = [&](uint32_t off) -> uint32_t {
      uint32_t v = 0;
      std::memcpy(&v, dev_mut + off, 4u);
      return v;
    };
    const uint32_t r_vs = LoadRaw(CDeviceOffset::kVertexShader);
    const uint32_t r_ps = LoadRaw(CDeviceOffset::kPixelShader);
    const uint32_t r_decl = LoadRaw(CDeviceOffset::kVertexDecl);
    const uint32_t r_ib = live_ib ? BSwap32(live_ib) : LoadRaw(CDeviceOffset::kIndexBuffer);
    const uint32_t r_cmask = LoadRaw(CDeviceOffset::kRbColorMask);
    const uint32_t r_srm_bf = LoadRaw(CDeviceOffset::kRbStencilRefMaskBf);
    const uint32_t r_srm = LoadRaw(CDeviceOffset::kRbStencilRefMask);
    const uint32_t r_aref = LoadRaw(CDeviceOffset::kRbAlphaRef);
    const uint32_t r_dctrl = LoadRaw(CDeviceOffset::kRbDepthControl);
    const uint32_t r_b0 = LoadRaw(CDeviceOffset::kRbBlendControl0);
    const uint32_t r_b1 = LoadRaw(CDeviceOffset::kRbBlendControl1);
    const uint32_t r_b2 = LoadRaw(CDeviceOffset::kRbBlendControl2);
    const uint32_t r_b3 = LoadRaw(CDeviceOffset::kRbBlendControl3);
    const uint32_t r_cctrl = LoadRaw(CDeviceOffset::kRbColorControlReg);
    const uint32_t r_sc = LoadRaw(CDeviceOffset::kPaSuScModeCntl);
    const uint32_t r_vte = LoadRaw(CDeviceOffset::kPaClVteCntl);
    const uint32_t r_pscale = LoadRaw(CDeviceOffset::kPaSuPolyOffsetFrontScale);
    const uint32_t r_poff = LoadRaw(CDeviceOffset::kPaSuPolyOffsetFrontOffset);
    const uint32_t r_pclamp = LoadRaw(CDeviceOffset::kPaSuPolyOffsetFrontClamp);
    const uint32_t r_scis = LoadRaw(CDeviceOffset::kScissorTestEnable);
    const uint8_t* bools_src = dev_mut + CDeviceOffset::kVsBoolConstants;
    const uint8_t* rgba_src = dev_mut + CDeviceOffset::kRbBlendRed;
    const bool regs_dirty =
        !guest_has_regs_ || r_vs != guest_last_regs_.vs || r_ps != guest_last_regs_.ps ||
        r_decl != guest_last_regs_.decl || r_ib != guest_last_regs_.ib ||
        r_cmask != guest_last_regs_.rb_color_mask ||
        r_srm_bf != guest_last_regs_.rb_stencil_rm_bf ||
        r_srm != guest_last_regs_.rb_stencil_rm || r_aref != guest_last_regs_.rb_alpha_ref ||
        r_dctrl != guest_last_regs_.rb_depth_ctrl || r_b0 != guest_last_regs_.rb_blend[0] ||
        r_b1 != guest_last_regs_.rb_blend[1] || r_b2 != guest_last_regs_.rb_blend[2] ||
        r_b3 != guest_last_regs_.rb_blend[3] || r_cctrl != guest_last_regs_.rb_color_ctrl ||
        r_sc != guest_last_regs_.pa_su_sc_mode || r_vte != guest_last_regs_.pa_cl_vte ||
        r_pscale != guest_last_regs_.poly_scale || r_poff != guest_last_regs_.poly_offset ||
        r_pclamp != guest_last_regs_.poly_clamp || r_scis != guest_last_regs_.scissor_test_en ||
        std::memcmp(bools_src, guest_last_regs_.bools, sizeof(guest_last_regs_.bools)) != 0 ||
        std::memcmp(rgba_src, guest_last_regs_.rb_blend_rgba,
                    sizeof(guest_last_regs_.rb_blend_rgba)) != 0;
    if (regs_dirty) {
      guest_last_regs_.vs = r_vs;
      guest_last_regs_.ps = r_ps;
      guest_last_regs_.decl = r_decl;
      guest_last_regs_.ib = r_ib;
      std::memcpy(guest_last_regs_.bools, bools_src, sizeof(guest_last_regs_.bools));
      guest_last_regs_.rb_color_mask = r_cmask;
      std::memcpy(guest_last_regs_.rb_blend_rgba, rgba_src, sizeof(guest_last_regs_.rb_blend_rgba));
      guest_last_regs_.rb_stencil_rm_bf = r_srm_bf;
      guest_last_regs_.rb_stencil_rm = r_srm;
      guest_last_regs_.rb_alpha_ref = r_aref;
      guest_last_regs_.rb_depth_ctrl = r_dctrl;
      guest_last_regs_.rb_blend[0] = r_b0;
      guest_last_regs_.rb_blend[1] = r_b1;
      guest_last_regs_.rb_blend[2] = r_b2;
      guest_last_regs_.rb_blend[3] = r_b3;
      guest_last_regs_.rb_color_ctrl = r_cctrl;
      guest_last_regs_.pa_su_sc_mode = r_sc;
      guest_last_regs_.pa_cl_vte = r_vte;
      guest_last_regs_.poly_scale = r_pscale;
      guest_last_regs_.poly_offset = r_poff;
      guest_last_regs_.poly_clamp = r_pclamp;
      guest_last_regs_.scissor_test_en = r_scis;
      guest_has_regs_ = true;
      ring.PushUnlocked(CmdOp::kDevSetDrawRegs, guest_last_regs_);
    }
  }
  if (need_streams) {
    bool streams_dirty = !guest_has_streams_;
    for (uint32_t s = 0; s < 4u; ++s) {
      if (guest_last_streams_.s[s].vb_addr != guest_streams_[s].vb_addr ||
          guest_last_streams_.s[s].offset != guest_streams_[s].offset ||
          guest_last_streams_.s[s].stride != guest_streams_[s].stride) {
        guest_last_streams_.s[s] = {guest_streams_[s].vb_addr, guest_streams_[s].offset,
                                    guest_streams_[s].stride};
        streams_dirty = true;
      }
    }
    if (streams_dirty) {
      guest_has_streams_ = true;
      ring.PushUnlocked(CmdOp::kDevSetStreams, guest_last_streams_);
    }
  }
}

namespace {
// Serializes GuestDynRing allocations with command-ring submission order (dyn_end_pos)
// without holding SpscCmdRing::producer_mutex_ across WaitForSpace()->FlushProducer().
std::mutex g_dyn_ring_producer_mtx;
}  // namespace

void NativeD3DDevice::SnapshotGuestDrawVertices(uint32_t device_addr, uint32_t prim_type,
                                                uint32_t start_vertex, uint32_t vertex_count) {
  if (vertex_count == 0u || !guest_base_) return;
  auto& backend = D3D12Backend::Instance();
  if (!backend.BeginFrame()) return;

  uint32_t live_vs = 0u;
  uint32_t live_decl = 0u;
  GuestVsVFetchInfo vs_info{};
  bool queried_vs_info = false;

  CmdDevDraw p{};
  p.prim_type = prim_type;
  p.start_vertex = start_vertex;
  p.vertex_count = vertex_count;
  p.dyn_vb_mask = 0u;
  p.dyn_end_pos = 0u;

  std::unique_lock<std::mutex> dyn_lock(g_dyn_ring_producer_mtx);
  bool need_fallback = false;
  for (uint32_t s = 0; s < 4u; ++s) {
    const auto& sb = guest_streams_[s];
    if (!sb.vb_addr || sb.stride == 0u) continue;
    uint32_t data_addr = 0, total_bytes = 0;
    bool known_virt = false;
    if (!LookupGuestVb(sb.vb_addr, data_addr, total_bytes, known_virt)) continue;
    p.vb_data[s] = data_addr;
    p.vb_size[s] = total_bytes;
    if (known_virt) p.vb_virt_mask |= static_cast<uint8_t>(1u << s);
    p.vb_meta_mask |= static_cast<uint8_t>(1u << s);
    if (!known_virt && !IsDynamicPhysAddr(data_addr)) continue;

    if (!queried_vs_info) {
      queried_vs_info = true;
      live_vs = device_guest_addr_
                    ? ReadBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kVertexShader)
                    : 0u;
      live_decl = device_guest_addr_
                      ? ReadBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kVertexDecl)
                      : 0u;
      vs_info = live_vs ? QueryVsVFetchInfo(live_vs, live_decl) : GuestVsVFetchInfo{};
    }

    uint32_t first_v = 0u;
    uint32_t count_v = start_vertex + vertex_count;
    if (vs_info.valid && !vs_info.prog_vfetch) {
      first_v = start_vertex;
      count_v = vertex_count;
    } else if (vs_info.valid && vs_info.prog_vfetch) {
      if (!ComputeGuestVFetchStreamSlice(vs_info.stream[s], start_vertex,
                                         start_vertex + vertex_count, guest_base_,
                                         device_guest_addr_, first_v, count_v)) {
        continue;
      }
    }

    const uint32_t base_off = sb.offset + first_v * sb.stride;
    uint64_t need64 = static_cast<uint64_t>(count_v) * sb.stride;
    if (!vs_info.valid || (vs_info.prog_vfetch && vs_info.stream[s].mode == 0u)) {
      need64 = std::max<uint64_t>(need64, 4096ull);
    }
    uint64_t avail = (total_bytes > base_off) ? static_cast<uint64_t>(total_bytes - base_off) : need64;
    if (!known_virt) {
      const uint32_t phys_off = (data_addr + base_off) & 0x1FFFFFFFu;
      avail = (phys_off < 0x20000000u) ? std::min<uint64_t>(avail, 0x20000000u - phys_off) : 0ull;
    }
    const uint64_t copy64 = std::min<uint64_t>(need64, avail);
    if (copy64 == 0ull) continue;
    if (copy64 >= 262144ull) {
      static std::array<std::atomic<uint64_t>, 16> s_big_dv_keys{};
      const uint64_t dkey =
          (static_cast<uint64_t>(live_vs) << 32) ^
          (static_cast<uint64_t>(sb.stride) << 16) ^
          (static_cast<uint64_t>(vs_info.stream[s].mode) << 8) ^
          (static_cast<uint64_t>(s) << 2) ^
          (static_cast<uint64_t>(vs_info.valid ? 1u : 0u) << 1) ^
          (vs_info.prog_vfetch ? 1ull : 0ull);
      for (auto& slot : s_big_dv_keys) {
        uint64_t cur = slot.load(std::memory_order_relaxed);
        if (cur == dkey) break;
        if (cur == 0ull && slot.compare_exchange_strong(cur, dkey, std::memory_order_relaxed)) {
          REXLOG_INFO(
              "NativeD3DDevice [snap_dv_big]: vs=0x{:08X} decl=0x{:08X} valid={} prog_vf={} "
              "sm={} s={} stride={} start_v={} count_v={} fv={} cv={} bytes={} KB",
              live_vs, live_decl, vs_info.valid ? 1 : 0, vs_info.prog_vfetch ? 1 : 0,
              vs_info.stream[s].mode, s, sb.stride, start_vertex, vertex_count, first_v,
              count_v, copy64 / 1024ull);
          break;
        }
      }
    }
    if (copy64 > 8ull * 1024ull * 1024ull) {
      need_fallback = true;
      break;
    }
    const uint8_t* src = GuestGpuPtr(guest_base_, phys_base_, data_addr, known_virt) + base_off;
    uint64_t pos = 0;
    if (!dyn_ring_.AllocateAndCopy(src, static_cast<uint32_t>(copy64), backend.cmd_ring(), pos)) {
      need_fallback = true;
      break;
    }
    p.dyn_vb_mask |= static_cast<uint8_t>(1u << s);
    p.dyn_vb[s] = {pos, static_cast<uint32_t>(copy64), known_virt ? 1u : 0u, first_v, 0u};
  }

  if (need_fallback) {
    dyn_lock.unlock();
    backend.DrainRenderThread();
    std::lock_guard<std::mutex> lock(mutex_);
    worker_cdev_active_ = false;
    for (uint32_t s = 0; s < 4u; ++s) streams_[s] = guest_streams_[s];
    DrawVerticesLocked(device_addr, prim_type, start_vertex, vertex_count);
    backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
    HandleGuestSyncReset();
    return;
  }

  {
    auto& ring = backend.cmd_ring();
    auto plk = ring.LockProducer();
    SyncAndPushGuestStateUnlocked(ring, true, true, 0u);
    p.dyn_end_pos = dyn_ring_.write_pos();
    ring.PushUnlocked(CmdOp::kDevDraw, p);
  }
}

void NativeD3DDevice::DrawCustomAgentLocked(uint32_t owner_obj, uint32_t bundle_id,
                                            uint32_t pass, uint32_t armor_lv,
                                            uint32_t tint_argb, const float world[16],
                                            const float* bone_pal, uint32_t bone_count) {
  auto& backend = D3D12Backend::Instance();
  if (!backend.IsInitialized() || !backend.frame_open()) return;
  ID3D12GraphicsCommandList* cmd = backend.cmd_list();
  if (!cmd) return;

  const uint8_t* dp = ActiveCDevicePtr();
  if (!dp) return;

  GuestSurface* rt_surfs[4]{};
  GuestSurface* packed_rts[4]{};
  uint32_t num_rts = 0u;
  crackdown2::custom_agent::CustomAgentDrawParams params{};
  params.owner_obj = owner_obj;
  params.bundle_id = bundle_id;
  params.pass = pass;
  params.armor_lv = armor_lv;
  params.tint_argb = tint_argb;
  std::memcpy(params.world, world, 16u * sizeof(float));
  params.bone_pal = bone_pal;
  params.bone_count = bone_count;

  for (uint32_t i = 0; i < 4u; ++i) {
    if (render_targets_[i]) {
      rt_surfs[i] = GetOrDiscoverSurface(render_targets_[i], false);
      if (rt_surfs[i] && rt_surfs[i]->resource && rt_surfs[i]->rtv.cpu.ptr) {
        packed_rts[num_rts] = rt_surfs[i];
        params.rtv_formats[num_rts] = rt_surfs[i]->res_format;
        ++num_rts;
      }
    }
  }
  GuestSurface* ds_surf = depth_stencil_ ? GetOrDiscoverSurface(depth_stencil_, true) : nullptr;
  DXGI_FORMAT dsv_fmt =
      (ds_surf && ds_surf->resource && ds_surf->dsv.cpu.ptr) ? ds_surf->dxgi_format
                                                             : DXGI_FORMAT_UNKNOWN;
  if (num_rts > 0u && dsv_fmt != DXGI_FORMAT_UNKNOWN) {
    const uint32_t rt_pw = packed_rts[0]->phys_width ? packed_rts[0]->phys_width : packed_rts[0]->width;
    const uint32_t rt_ph = packed_rts[0]->phys_height ? packed_rts[0]->phys_height : packed_rts[0]->height;
    const uint32_t ds_pw = ds_surf->phys_width ? ds_surf->phys_width : ds_surf->width;
    const uint32_t ds_ph = ds_surf->phys_height ? ds_surf->phys_height : ds_surf->height;
    if (ds_pw != rt_pw || ds_ph != rt_ph) {
      dsv_fmt = DXGI_FORMAT_UNKNOWN;
    }
  }

  if (num_rts == 0u && dsv_fmt == DXGI_FORMAT_UNKNOWN) {
    params.num_rts = 1u;
    params.rtv_formats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    params.dsv_format = DXGI_FORMAT_UNKNOWN;
    params.is_shadow_cast = false;
  } else {
    params.num_rts = num_rts;
    params.dsv_format = dsv_fmt;
    params.is_shadow_cast = (num_rts == 0u && dsv_fmt != DXGI_FORMAT_UNKNOWN);
  }

  if (worker_cdev_active_ && !VerifyCbDirtyEnabled()) {
    std::memcpy(params.view_proj, vs_shadow_le_ + 12u * 16u, sizeof(params.view_proj));
  } else {
    const uint8_t* vp_ptr = dp + CDeviceOffset::kVsConstants + 12u * 16u;
    for (uint32_t k = 0; k < 16u; ++k) {
      uint32_t raw = 0;
      std::memcpy(&raw, vp_ptr + k * 4u, 4u);
      raw = BSwap32(raw);
      std::memcpy(&params.view_proj[k], &raw, 4u);
    }
  }

  uint32_t raw_dc = 0u, raw_vte = 0u;
  std::memcpy(&raw_dc, dp + CDeviceOffset::kRbDepthControl, 4u);
  std::memcpy(&raw_vte, dp + CDeviceOffset::kPaClVteCntl, 4u);
  const uint32_t dc = BSwap32(raw_dc);
  const bool has_dsv = (params.dsv_format != DXGI_FORMAT_UNKNOWN);
  params.z_enable = has_dsv && ((dc & 2u) != 0u);
  params.z_write = has_dsv && ((dc & 4u) != 0u);
  const uint32_t zf_raw = (dc >> 4u) & 7u;
  params.z_func = static_cast<D3D12_COMPARISON_FUNC>(std::clamp(zf_raw + 1u, 1u, 8u));

  const bool viewport_disabled = ((BSwap32(raw_vte) & 1u) == 0u);
  if (!viewport_disabled && !params.is_shadow_cast && !cur_frame_aa_applied_ &&
      dlaa_jitter_active_ && num_rts > 0u && packed_rts[0]->width == guest_width_ &&
      packed_rts[0]->height == guest_height_) {
    const float sx = packed_rts[0]->scaled ? packed_rts[0]->scale_x : 1.0f;
    const float sy = packed_rts[0]->scaled ? packed_rts[0]->scale_y : 1.0f;
    const float vp_w = std::max(
        1e-3f, (viewport_.width > 0.0f ? viewport_.width
                                       : static_cast<float>(std::max(packed_rts[0]->width, 1u))) * sx);
    const float vp_h = std::max(
        1e-3f, (viewport_.height > 0.0f ? viewport_.height
                                        : static_cast<float>(std::max(packed_rts[0]->height, 1u))) * sy);
    params.jitter_ndc_x = (dlaa_jitter_x_ * 2.0f) / vp_w;
    params.jitter_ndc_y = (-dlaa_jitter_y_ * 2.0f) / vp_h;
  }

  BindRenderTargetsAndViewport(rt_surfs, ds_surf, viewport_disabled, dp);
  // In Phase A (replay thread ON, Phase B OFF) or the Phase B fallback path,
  // BindRenderTargetsAndViewport records onto cmd_ring_ asynchronously while
  // DrawOnCommandList records directly onto backend.cmd_list(). Drain so the
  // RTs/viewport are bound and the replay worker is idle before direct recording.
  if (backend.render_thread_enabled() && !backend.IsOnReplayWorker()) {
    backend.DrainRenderThread();
  }
  crackdown2::custom_agent::CustomAgentRenderer::Instance().DrawOnCommandList(cmd, params);
  if (backend.render_thread_enabled() && !backend.IsOnReplayWorker()) {
    backend.InvalidateDescriptorHeaps();
  }

  xenos_root_bound_ = false;
  xenos_ia_bound_ = false;
  rt_state_valid_ = false;
  last_pso_ = nullptr;
  last_topo_ = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
  last_bound_vs_cb_ = 0;
  last_bound_ps_cb_ = 0;
  last_bound_sh_cb_ = 0;
  last_vf_cb_ = 0;
  last_vf_srv_.fill(0);
  last_ibv_ = {};
  last_vbv_.fill({});
}

void NativeD3DDevice::SnapshotGuestDrawIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                                       int32_t base_vertex, uint32_t start_index,
                                                       uint32_t index_count) {
  if (index_count == 0u || !guest_base_) return;
  auto& custom_agent = crackdown2::custom_agent::CustomAgentRenderer::Instance();
  if (custom_agent.IsGuestDrawActive()) {
    uint32_t ca_owner = 0, ca_bid = 0, ca_pass = 0, ca_lv = 0, ca_tint = 0xFFFFFFFFu, ca_bones = 0;
    float ca_world[16]{};
    float ca_pal[crackdown2::custom_agent::kCanonicalBoneCount * 12]{};
    if (custom_agent.ConsumeGuestDrawOnce(ca_owner, ca_bid, ca_pass, ca_lv, ca_tint, ca_world,
                                          ca_pal, ca_bones)) {
      auto& backend = D3D12Backend::Instance();
      if (!backend.BeginFrame()) return;
      constexpr uint32_t kPayloadFloats = 16u + crackdown2::custom_agent::kCanonicalBoneCount * 12u;
      constexpr uint32_t kPayloadBytes = kPayloadFloats * sizeof(float);
      float packed[kPayloadFloats]{};
      std::memcpy(packed, ca_world, 16u * sizeof(float));
      std::memcpy(packed + 16u, ca_pal,
                  crackdown2::custom_agent::kCanonicalBoneCount * 12u * sizeof(float));
      uint64_t pos = 0;
      auto& ring = backend.cmd_ring();
      bool pushed_ca = false;
      {
        std::lock_guard<std::mutex> dyn_lock(g_dyn_ring_producer_mtx);
        if (dyn_ring_.AllocateAndCopy(reinterpret_cast<const uint8_t*>(packed), kPayloadBytes,
                                      ring, pos)) {
          auto plk = ring.LockProducer();
          SyncAndPushGuestStateUnlocked(ring, true, true, 0u);
          CmdDevCustomAgentDraw p{};
          p.owner_obj = ca_owner;
          p.bundle_id = ca_bid;
          p.pass = ca_pass;
          p.armor_lv = ca_lv;
          p.tint_argb = ca_tint;
          p.bone_count = ca_bones;
          p.dyn_pos = pos;
          p.dyn_bytes = kPayloadBytes;
          p.dyn_end_pos = dyn_ring_.write_pos();
          ring.PushUnlocked(CmdOp::kDevCustomAgentDraw, p);
          pushed_ca = true;
        }
      }
      if (!pushed_ca) {
        backend.DrainRenderThread();
        std::lock_guard<std::mutex> lock(mutex_);
        worker_cdev_active_ = false;
        DrawCustomAgentLocked(ca_owner, ca_bid, ca_pass, ca_lv, ca_tint, ca_world, ca_pal,
                              ca_bones);
        backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
        HandleGuestSyncReset();
      }
    }
    return;
  }
  uint32_t live_ib =
      device_guest_addr_ ? ReadBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kIndexBuffer) : 0u;
  if (!live_ib) live_ib = guest_index_buffer_;
  if (!live_ib) return;

  uint32_t ib_data = 0, ib_total = 0;
  bool is_32 = false, ib_known_virt = false;
  if (!LookupGuestIb(live_ib, ib_data, ib_total, is_32, ib_known_virt)) return;
  (void)ib_total;

  const uint32_t idx_size = is_32 ? 4u : 2u;
  const uint64_t ib_end64 = (static_cast<uint64_t>(start_index) + index_count) * idx_size;
  if (ib_end64 > 0x20000000ull) return;
  if (!ib_known_virt && ((static_cast<uint64_t>(ib_data & 0x1FFFFFFFu) + ib_end64) > 0x20000000ull)) {
    return;
  }

  auto& backend = D3D12Backend::Instance();
  if (!backend.BeginFrame()) return;

  const bool dyn_ib = ib_known_virt || IsDynamicPhysAddr(ib_data);
  uint32_t vb_data[4]{}, vb_total[4]{};
  bool vb_known_virt[4]{}, vb_dyn[4]{};
  bool any_dyn_vb = false;
  bool all_nonnull_dyn = true;
  for (uint32_t s = 0; s < 4u; ++s) {
    const auto& sb = guest_streams_[s];
    if (!sb.vb_addr || sb.stride == 0u) continue;
    if (!LookupGuestVb(sb.vb_addr, vb_data[s], vb_total[s], vb_known_virt[s])) continue;
    vb_dyn[s] = vb_known_virt[s] || IsDynamicPhysAddr(vb_data[s]);
    if (vb_dyn[s]) any_dyn_vb = true;
    else all_nonnull_dyn = false;
  }

  uint32_t first_vtx = 0u, vtx_span = 0u, dyn_vtx_count = 0u;
  GuestVsVFetchInfo vs_info{};
  if (any_dyn_vb) {
    const uint8_t* ib_src = GuestGpuPtr(guest_base_, phys_base_, ib_data, ib_known_virt);
    uint32_t min_vtx = UINT32_MAX, max_vtx = 0u;
    const uint8_t* ib_slice = ib_src + static_cast<size_t>(start_index) * idx_size;
    uint32_t fp0 = 0, fp1 = 0, fp2 = 0;
    GuestIbMinMaxEntry* mm_slot = nullptr;
    bool mm_hit = false;
    if (!dyn_ib && index_count > 0u) {
      if (!is_32) {
        uint16_t t0 = 0, t1 = 0, t2 = 0;
        std::memcpy(&t0, ib_slice, 2u);
        std::memcpy(&t1, ib_slice + static_cast<size_t>(index_count >> 1) * 2u, 2u);
        std::memcpy(&t2, ib_slice + static_cast<size_t>(index_count - 1u) * 2u, 2u);
        fp0 = t0; fp1 = t1; fp2 = t2;
      } else {
        std::memcpy(&fp0, ib_slice, 4u);
        std::memcpy(&fp1, ib_slice + static_cast<size_t>(index_count >> 1) * 4u, 4u);
        std::memcpy(&fp2, ib_slice + static_cast<size_t>(index_count - 1u) * 4u, 4u);
      }
      const size_t mm_idx =
          static_cast<size_t>(((ib_data ^ (start_index * 0x9E3779B1u) ^
                                (index_count * 0x85EBCA6Bu) ^ (is_32 ? 1u : 0u)) *
                               2654435761u) >>
                              22) &
          (kGuestIbMinMaxSlots - 1u);
      mm_slot = &guest_ib_minmax_cache_[mm_idx];
      if (mm_slot->swap_gen == guest_swaps_ && mm_slot->ib_data == ib_data &&
          mm_slot->start_index == start_index && mm_slot->index_count == index_count &&
          mm_slot->is_32 == (is_32 ? 1u : 0u) && mm_slot->sample_first == fp0 &&
          mm_slot->sample_mid == fp1 && mm_slot->sample_last == fp2) {
        min_vtx = mm_slot->min_vtx;
        max_vtx = mm_slot->max_vtx;
        mm_hit = true;
      }
    }
    if (!mm_hit && !is_32) {
      const uint8_t* p = ib_slice;
      uint32_t rem = index_count;
      if (rem >= 16u) {
        const __m256i bswap = _mm256_setr_epi8(
            1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14,
            1, 0, 3, 2, 5, 4, 7, 6, 9, 8, 11, 10, 13, 12, 15, 14);
        const __m256i vcut = _mm256_set1_epi16(static_cast<short>(0xFFFFu));
        __m256i vmin = vcut;
        __m256i vmax = _mm256_setzero_si256();
        while (rem >= 16u) {
          const __m256i v = _mm256_shuffle_epi8(
              _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p)), bswap);
          const __m256i is_cut = _mm256_cmpeq_epi16(v, vcut);
          vmin = _mm256_min_epu16(vmin, v);
          vmax = _mm256_max_epu16(vmax, _mm256_andnot_si256(is_cut, v));
          p += 32;
          rem -= 16u;
        }
        alignas(32) uint16_t lo_arr[16], hi_arr[16];
        _mm256_store_si256(reinterpret_cast<__m256i*>(lo_arr), vmin);
        _mm256_store_si256(reinterpret_cast<__m256i*>(hi_arr), vmax);
        for (int k = 0; k < 16; ++k) {
          if (lo_arr[k] < min_vtx) min_vtx = lo_arr[k];
          if (hi_arr[k] > max_vtx) max_vtx = hi_arr[k];
        }
      }
      while (rem-- > 0u) {
        uint16_t raw = 0;
        std::memcpy(&raw, p, 2u);
        p += 2;
        const uint32_t v = BSwap16(raw);
        if (v != 0xFFFFu) {
          if (v < min_vtx) min_vtx = v;
          if (v > max_vtx) max_vtx = v;
        }
      }
    } else if (!mm_hit) {
      const uint8_t* p = ib_slice;
      uint32_t rem = index_count;
      if (rem >= 8u) {
        const __m256i bswap = _mm256_setr_epi8(
            3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
            3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
        const __m256i vcut = _mm256_set1_epi32(-1);
        __m256i vmin = vcut;
        __m256i vmax = _mm256_setzero_si256();
        while (rem >= 8u) {
          const __m256i v = _mm256_shuffle_epi8(
              _mm256_loadu_si256(reinterpret_cast<const __m256i*>(p)), bswap);
          const __m256i is_cut = _mm256_cmpeq_epi32(v, vcut);
          vmin = _mm256_min_epu32(vmin, v);
          vmax = _mm256_max_epu32(vmax, _mm256_andnot_si256(is_cut, v));
          p += 32;
          rem -= 8u;
        }
        alignas(32) uint32_t lo_arr[8], hi_arr[8];
        _mm256_store_si256(reinterpret_cast<__m256i*>(lo_arr), vmin);
        _mm256_store_si256(reinterpret_cast<__m256i*>(hi_arr), vmax);
        for (int k = 0; k < 8; ++k) {
          if (lo_arr[k] < min_vtx) min_vtx = lo_arr[k];
          if (hi_arr[k] > max_vtx) max_vtx = hi_arr[k];
        }
      }
      while (rem-- > 0u) {
        uint32_t raw = 0;
        std::memcpy(&raw, p, 4u);
        p += 4;
        const uint32_t v = BSwap32(raw);
        if (v != 0xFFFFFFFFu) {
          if (v < min_vtx) min_vtx = v;
          if (v > max_vtx) max_vtx = v;
        }
      }
    }
    if (mm_slot && !mm_hit) {
      *mm_slot = {guest_swaps_, ib_data, start_index, index_count, is_32 ? 1u : 0u,
                  fp0, fp1, fp2, min_vtx, max_vtx};
    }
    if (min_vtx == UINT32_MAX) min_vtx = 0u;
    vtx_span = static_cast<uint32_t>(std::max<int64_t>(0, static_cast<int64_t>(base_vertex) + max_vtx + 1));
    first_vtx = static_cast<uint32_t>(std::max<int64_t>(0, static_cast<int64_t>(base_vertex) + min_vtx));
    dyn_vtx_count = (vtx_span > first_vtx) ? (vtx_span - first_vtx) : 1u;

    const uint32_t live_vs =
        device_guest_addr_ ? ReadBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kVertexShader) : 0u;
    const uint32_t live_decl =
        device_guest_addr_ ? ReadBE32(guest_base_, device_guest_addr_ + CDeviceOffset::kVertexDecl) : 0u;
    vs_info = live_vs ? QueryVsVFetchInfo(live_vs, live_decl) : GuestVsVFetchInfo{};
  }

  CmdDevDrawIndexed p{};
  p.prim_type = prim_type;
  p.base_vertex = base_vertex;
  p.start_index = start_index;
  p.index_count = index_count;
  p.live_ib = live_ib;
  p.dyn_ib = dyn_ib ? 1u : 0u;
  p.dyn_ib_is_32 = is_32 ? 1u : 0u;
  p.dyn_ib_is_virtual = ib_known_virt ? 1u : 0u;
  p.dyn_vb_mask = 0u;
  p.ib_data = ib_data;
  p.ib_size = ib_total;
  p.ib_is_32 = is_32 ? 1u : 0u;
  p.ib_is_virt = ib_known_virt ? 1u : 0u;
  p.ib_meta_valid = 1u;
  for (uint32_t s = 0; s < 4u; ++s) {
    if (vb_data[s] != 0u) {
      p.vb_data[s] = vb_data[s];
      p.vb_size[s] = vb_total[s];
      if (vb_known_virt[s]) p.vb_virt_mask |= static_cast<uint8_t>(1u << s);
      p.vb_meta_mask |= static_cast<uint8_t>(1u << s);
    }
  }
  p.dyn_end_pos = 0u;

  std::unique_lock<std::mutex> dyn_lock(g_dyn_ring_producer_mtx);
  bool need_fallback = false;
  if (dyn_ib) {
    const uint64_t ib_slice_bytes = static_cast<uint64_t>(index_count) * idx_size;
    if (ib_slice_bytes > 8ull * 1024ull * 1024ull) {
      need_fallback = true;
    } else {
      const uint8_t* ib_src =
          GuestGpuPtr(guest_base_, phys_base_, ib_data, ib_known_virt) +
          static_cast<size_t>(start_index) * idx_size;
      uint64_t pos = 0;
      if (!dyn_ring_.AllocateAndCopy(ib_src, static_cast<uint32_t>(ib_slice_bytes),
                                     backend.cmd_ring(), pos)) {
        need_fallback = true;
      } else {
        p.dyn_ib_pos = pos;
        p.dyn_ib_bytes = static_cast<uint32_t>(ib_slice_bytes);
      }
    }
  }
  if (!need_fallback && any_dyn_vb) {
    for (uint32_t s = 0; s < 4u; ++s) {
      if (!vb_dyn[s]) continue;
      const auto& sb = guest_streams_[s];
      uint32_t fv = 0u;
      uint32_t cnt = vtx_span;
      if (vs_info.valid && vs_info.prog_vfetch) {
        if (!ComputeGuestVFetchStreamSlice(vs_info.stream[s], first_vtx, vtx_span, guest_base_,
                                           device_guest_addr_, fv, cnt)) {
          continue;
        }
      } else if (vs_info.valid && !vs_info.prog_vfetch && all_nonnull_dyn && (first_vtx > 0u) &&
                 (dyn_vtx_count < vtx_span)) {
        fv = first_vtx;
        cnt = dyn_vtx_count;
      }
      const uint32_t base_off = sb.offset + fv * sb.stride;
      uint64_t need64 = static_cast<uint64_t>(cnt) * sb.stride;
      if (!vs_info.valid || (vs_info.prog_vfetch && vs_info.stream[s].mode == 0u)) {
        need64 = std::max<uint64_t>(need64, 4096ull);
      }
      uint64_t avail = (vb_total[s] > base_off) ? static_cast<uint64_t>(vb_total[s] - base_off) : need64;
      if (!vb_known_virt[s]) {
        const uint32_t phys_off = (vb_data[s] + base_off) & 0x1FFFFFFFu;
        avail = (phys_off < 0x20000000u) ? std::min<uint64_t>(avail, 0x20000000u - phys_off) : 0ull;
      }
      const uint64_t copy64 = std::min<uint64_t>(need64, avail);
      if (copy64 == 0ull) continue;
      if (copy64 > 8ull * 1024ull * 1024ull) {
        need_fallback = true;
        break;
      }
      const uint8_t* vb_src =
          GuestGpuPtr(guest_base_, phys_base_, vb_data[s], vb_known_virt[s]) + base_off;
      uint64_t pos = 0;
      if (!dyn_ring_.AllocateAndCopy(vb_src, static_cast<uint32_t>(copy64), backend.cmd_ring(), pos)) {
        need_fallback = true;
        break;
      }
      p.dyn_vb_mask |= static_cast<uint8_t>(1u << s);
      p.dyn_vb[s] = {pos, static_cast<uint32_t>(copy64), vb_known_virt[s] ? 1u : 0u, fv, 0u};
    }
  }

  if (need_fallback) {
    dyn_lock.unlock();
    backend.DrainRenderThread();
    std::lock_guard<std::mutex> lock(mutex_);
    worker_cdev_active_ = false;
    for (uint32_t s = 0; s < 4u; ++s) streams_[s] = guest_streams_[s];
    index_buffer_ = live_ib;
    DrawIndexedVerticesLocked(device_addr, prim_type, base_vertex, start_index, index_count);
    backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
    HandleGuestSyncReset();
    return;
  }

  {
    auto& ring = backend.cmd_ring();
    auto plk = ring.LockProducer();
    SyncAndPushGuestStateUnlocked(ring, true, true, live_ib);
    p.dyn_end_pos = dyn_ring_.write_pos();
    ring.PushUnlocked(CmdOp::kDevDrawIndexed, p);
  }
}

void NativeD3DDevice::SnapshotGuestDrawVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                                  uint32_t vertex_count, uint32_t data_addr,
                                                  uint32_t stride) {
  if (vertex_count == 0u || !data_addr || stride == 0u || !guest_base_) return;
  const uint64_t vb_bytes64 = static_cast<uint64_t>(vertex_count) * stride;
  if (vb_bytes64 == 0ull || vb_bytes64 > 64ull * 1024ull * 1024ull) return;
  auto& backend = D3D12Backend::Instance();
  if (!backend.BeginFrame()) return;

  const uint8_t* vb_src = GuestVirtPtr(guest_base_, data_addr);
  uint64_t vb_pos = 0;
  std::unique_lock<std::mutex> dyn_lock(g_dyn_ring_producer_mtx);
  if (vb_bytes64 > 8ull * 1024ull * 1024ull ||
      !dyn_ring_.AllocateAndCopy(vb_src, static_cast<uint32_t>(vb_bytes64), backend.cmd_ring(), vb_pos)) {
    dyn_lock.unlock();
    backend.DrainRenderThread();
    std::lock_guard<std::mutex> lock(mutex_);
    DrawVerticesUPWorkerLocked(prim_type, vertex_count, stride, vb_src,
                               static_cast<uint32_t>(vb_bytes64));
    backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
    HandleGuestSyncReset();
    return;
  }
  (void)device_addr;
  {
    auto& ring = backend.cmd_ring();
    auto plk = ring.LockProducer();
    SyncAndPushGuestStateUnlocked(ring, true, false, 0u);
    CmdDevDrawUP p{};
    p.prim_type = prim_type;
    p.vertex_count = vertex_count;
    p.stride = stride;
    p.dyn_vb_pos = vb_pos;
    p.dyn_vb_bytes = static_cast<uint32_t>(vb_bytes64);
    p.dyn_end_pos = dyn_ring_.write_pos();
    ring.PushUnlocked(CmdOp::kDevDrawVerticesUP, p);
  }
}

void NativeD3DDevice::SnapshotGuestDrawIndexedVerticesUP(
    uint32_t device_addr, uint32_t prim_type, uint32_t min_vertex, uint32_t num_vertices,
    uint32_t index_count, uint32_t index_data_addr, uint32_t index_format,
    uint32_t vertex_data_addr, uint32_t stride) {
  if (index_count == 0u || num_vertices == 0u || !index_data_addr || !vertex_data_addr ||
      stride == 0u || !guest_base_) {
    return;
  }
  const bool is_32 = (index_format & 4u) != 0;
  const uint64_t ib_bytes64 = static_cast<uint64_t>(index_count) * (is_32 ? 4u : 2u);
  const uint64_t vb_bytes64 = static_cast<uint64_t>(min_vertex + num_vertices) * stride;
  if (ib_bytes64 == 0ull || vb_bytes64 == 0ull || ib_bytes64 > 64ull * 1024ull * 1024ull ||
      vb_bytes64 > 64ull * 1024ull * 1024ull) {
    return;
  }
  auto& backend = D3D12Backend::Instance();
  if (!backend.BeginFrame()) return;

  const uint8_t* ib_src = GuestVirtPtr(guest_base_, index_data_addr);
  const uint8_t* vb_src = GuestVirtPtr(guest_base_, vertex_data_addr);
  uint64_t ib_pos = 0, vb_pos = 0;
  std::unique_lock<std::mutex> dyn_lock(g_dyn_ring_producer_mtx);
  const bool fit = (ib_bytes64 <= 8ull * 1024ull * 1024ull &&
                    vb_bytes64 <= 8ull * 1024ull * 1024ull &&
                    dyn_ring_.AllocateAndCopy(ib_src, static_cast<uint32_t>(ib_bytes64),
                                              backend.cmd_ring(), ib_pos) &&
                    dyn_ring_.AllocateAndCopy(vb_src, static_cast<uint32_t>(vb_bytes64),
                                              backend.cmd_ring(), vb_pos));
  if (!fit) {
    dyn_lock.unlock();
    backend.DrainRenderThread();
    std::lock_guard<std::mutex> lock(mutex_);
    DrawIndexedVerticesUPWorkerLocked(prim_type, min_vertex, num_vertices, index_count,
                                      index_format, stride, ib_src,
                                      static_cast<uint32_t>(ib_bytes64), vb_src,
                                      static_cast<uint32_t>(vb_bytes64));
    backend.cmd_ring().PushEmpty(CmdOp::kDevSyncReset);
    HandleGuestSyncReset();
    return;
  }
  (void)device_addr;
  {
    auto& ring = backend.cmd_ring();
    auto plk = ring.LockProducer();
    SyncAndPushGuestStateUnlocked(ring, true, false, 0u);
    CmdDevDrawIndexedUP p{};
    p.prim_type = prim_type;
    p.min_vertex = min_vertex;
    p.num_vertices = num_vertices;
    p.index_count = index_count;
    p.index_format = index_format;
    p.stride = stride;
    p.dyn_ib_pos = ib_pos;
    p.dyn_ib_bytes = static_cast<uint32_t>(ib_bytes64);
    p.dyn_vb_pos = vb_pos;
    p.dyn_vb_bytes = static_cast<uint32_t>(vb_bytes64);
    p.dyn_end_pos = dyn_ring_.write_pos();
    ring.PushUnlocked(CmdOp::kDevDrawIndexedVerticesUP, p);
  }
}

void NativeD3DDevice::PublishWorkerStats() {
  pub_stat_swaps_.store(stat_swaps_, std::memory_order_relaxed);
  pub_stat_clears_.store(stat_clears_, std::memory_order_relaxed);
  pub_stat_draws_.store(stat_draws_, std::memory_order_relaxed);
  pub_stat_draws_submitted_.store(stat_draws_submitted_, std::memory_order_relaxed);
  pub_stat_draws_no_shader_.store(stat_draws_no_shader_, std::memory_order_relaxed);
  pub_stat_draws_no_pso_.store(stat_draws_no_pso_, std::memory_order_relaxed);
  pub_stat_resolves_.store(stat_resolves_, std::memory_order_relaxed);
  pub_stat_vf_draws_.store(stat_vf_draws_, std::memory_order_relaxed);
  pub_stat_vf_bytes_.store(stat_vf_bytes_, std::memory_order_relaxed);
  pub_stat_pred_skipped_.store(stat_pred_skipped_, std::memory_order_relaxed);
}

void NativeD3DDevice::ClearWorkerLocked(uint32_t flags, uint32_t color, float z, uint32_t stencil) {
  if (D3D12Backend::Instance().gpu_prof_enabled()) {
    const uint64_t t0 = RprofNow();
    ClearLocked(0u, 0u, 0u, flags, color, z, stencil);
    g_rprof.clear += (RprofNow() - t0);
    return;
  }
  ClearLocked(0u, 0u, 0u, flags, color, z, stencil);
}

void NativeD3DDevice::ClearFWorkerLocked(uint32_t flags, uint32_t argb, float z, uint32_t stencil) {
  if (D3D12Backend::Instance().gpu_prof_enabled()) {
    const uint64_t t0 = RprofNow();
    ClearLocked(0u, 0u, 0u, flags, argb, z, stencil);
    g_rprof.clear += (RprofNow() - t0);
    return;
  }
  ClearLocked(0u, 0u, 0u, flags, argb, z, stencil);
}

void NativeD3DDevice::ResourceReleaseWorkerLocked(uint32_t res_addr, bool is_query) {
  auto& backend = D3D12Backend::Instance();
  if (is_query) {
    auto it = queries_.find(res_addr);
    if (it != queries_.end()) {
      auto& q = it->second;
      if (q.active && q.active_slot != UINT32_MAX && backend.frame_open() &&
          backend.current_occ_query_heap()) {
        backend.CmdEndOcclusionQuery(backend.active_frame_slot(), q.active_slot);
      }
      if (q.owns_guest_obj) backend.DeferFreeGuestHeap(res_addr);
      queries_.erase(it);
    }
    return;
  }
  bool free_obj = false;
  if (auto vit = vertex_buffers_.find(res_addr); vit != vertex_buffers_.end()) {
    if (vit->second.owns_guest_data && vit->second.data_addr) {
      backend.DeferFreeGuestHeap(vit->second.data_addr);
    }
    if (vit->second.owns_guest_obj) free_obj = true;
    vertex_buffers_.erase(vit);
  }
  if (auto iit = index_buffers_.find(res_addr); iit != index_buffers_.end()) {
    if (iit->second.owns_guest_data && iit->second.data_addr) {
      backend.DeferFreeGuestHeap(iit->second.data_addr);
    }
    if (iit->second.owns_guest_obj) free_obj = true;
    index_buffers_.erase(iit);
  }
  if (auto tit = textures_.find(res_addr); tit != textures_.end()) {
    if (tit->second.resource) {
      backend.TrackFrameResource(std::move(tit->second.resource));
    }
    for (auto& tv : tit->second.tile_variants) {
      if (tv.resource) backend.TrackFrameResource(std::move(tv.resource));
    }
    if (tit->second.owns_guest_data && tit->second.data_addr) {
      backend.DeferFreeGuestHeap(tit->second.data_addr);
    }
    if (tit->second.owns_guest_obj) free_obj = true;
    textures_.erase(tit);
    InvalidateHotTex(res_addr);
    ++resolve_gen_counter_;
  }
  if (auto sit = surfaces_.find(res_addr); sit != surfaces_.end()) {
    if (sit->second.resource) {
      backend.TrackFrameResource(std::move(sit->second.resource));
    }
    if (sit->second.owns_guest_obj) free_obj = true;
    surfaces_.erase(sit);
    depth_mirror_dirty_ = true;
    rt_state_valid_ = false;
    last_rt_fast_.valid = false;
  }
  if (auto dit = vertex_decls_.find(res_addr); dit != vertex_decls_.end()) {
    if (last_prepared_decl_ == &dit->second) last_prepared_decl_ = nullptr;
    if (dit->second.owns_guest_obj) free_obj = true;
    vertex_decls_.erase(dit);
  }
  if (auto shit = shaders_.find(res_addr); shit != shaders_.end()) {
    if (last_prepared_vs_ == &shit->second) last_prepared_vs_ = nullptr;
    if (shit->second.owns_guest_obj) free_obj = true;
    shaders_.erase(shit);
  }
  if (free_obj) {
    backend.DeferFreeGuestHeap(res_addr);
  }
  if (hot_decl_addr_ == res_addr) { hot_decl_addr_ = 0; hot_decl_ptr_ = nullptr; }
  {
    auto& hs = hot_decl_table_[HotObjIndex(res_addr)];
    if (hs.addr == res_addr) { hs.addr = 0; hs.ptr = nullptr; }
  }
  if (hot_vs_addr_ == res_addr) { hot_vs_addr_ = 0; hot_vs_ptr_ = nullptr; }
  {
    auto& hs = hot_vs_table_[HotObjIndex(res_addr)];
    if (hs.addr == res_addr) { hs.addr = 0; hs.ptr = nullptr; }
  }
  if (hot_ps_addr_ == res_addr) { hot_ps_addr_ = 0; hot_ps_ptr_ = nullptr; }
  {
    auto& hs = hot_ps_table_[HotObjIndex(res_addr)];
    if (hs.addr == res_addr) { hs.addr = 0; hs.ptr = nullptr; }
  }
  for (uint32_t k = 0; k < 5u; ++k) {
    if (hot_surf_addr_[k] == res_addr) { hot_surf_addr_[k] = 0; hot_surf_ptr_[k] = nullptr; }
  }
  {
    const size_t hvi = HotVbIndex(res_addr);
    if (hot_vb_addr_[hvi] == res_addr) { hot_vb_addr_[hvi] = 0; hot_vb_ptr_[hvi] = nullptr; }
  }
  if (hot_ib_addr_ == res_addr) { hot_ib_addr_ = 0; hot_ib_ptr_ = nullptr; }
  pending_write_unlocks_.erase(res_addr);
}

void NativeD3DDevice::InvalidateTexWorkerLocked(uint32_t tex_addr, uint32_t new_data_addr,
                                                bool set_data_addr, bool new_owns_data,
                                                uint32_t new_data_bytes) {
  auto it = textures_.find(tex_addr);
  if (it == textures_.end()) return;
  if (set_data_addr && new_data_addr && it->second.data_addr != new_data_addr) {
    if (it->second.owns_guest_data && it->second.data_addr) {
      D3D12Backend::Instance().DeferFreeGuestHeap(it->second.data_addr);
    }
    it->second.data_addr = new_data_addr;
    it->second.owns_guest_data = new_owns_data;
    it->second.owned_data_bytes = new_owns_data ? new_data_bytes : 0u;
  }
  it->second.uploaded_hash = 0;
  it->second.gpu_owned = false;
  it->second.last_res_valid = false;
  it->second.last_checked_frame = UINT64_MAX;
  InvalidateHotTex(tex_addr);
  ++resolve_gen_counter_;
}

void NativeD3DDevice::ExecuteWorkerPacket(const CmdPacketHeader& hdr, const uint8_t* payload) {
  worker_cdev_active_ = true;
  auto StoreBE = [&](uint32_t off, uint32_t host_val) {
    const uint32_t be = BSwap32(host_val);
    std::memcpy(worker_cdev_buf_ + off, &be, 4u);
  };
  const bool pkt_prof_on = D3D12Backend::Instance().gpu_prof_enabled();
  switch (hdr.op) {
    case CmdOp::kDevSetVsConstChunks: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevConstChunksHdr ch{};
      std::memcpy(&ch, payload, sizeof(ch));
      const uint8_t* src = payload + sizeof(ch);
      const bool keep_raw_be = VerifyCbDirtyEnabled();
      uint64_t m = ch.dirty_mask;
      while (m != 0ull) {
        const uint32_t c = static_cast<uint32_t>(__builtin_clzll(m));
        const uint64_t shifted = m << c;
        const uint32_t run = (shifted == ~0ull) ? (64u - c) : static_cast<uint32_t>(__builtin_clzll(~shifted));
        const uint32_t off = c << 6;
        const uint32_t bytes = run << 6;
        if (off + bytes <= sizeof(vs_shadow_le_)) {
          if (keep_raw_be) {
            std::memcpy(worker_cdev_buf_ + CDeviceOffset::kVsConstants + off, src, bytes);
          }
          SwapAndHashRun(vs_shadow_le_ + off, src, bytes, vs_chunk_hash_.data() + c);
          src += bytes;
        }
        m = (c + run >= 64u) ? 0ull : (m & (~0ull >> (c + run)));
      }
      vs_dirty_bits_ |= ch.dirty_mask;
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetPsConstChunks: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevConstChunksHdr ch{};
      std::memcpy(&ch, payload, sizeof(ch));
      const uint8_t* src = payload + sizeof(ch);
      const bool keep_raw_be = VerifyCbDirtyEnabled();
      uint64_t m = ch.dirty_mask;
      while (m != 0ull) {
        const uint32_t c = static_cast<uint32_t>(__builtin_clzll(m));
        const uint64_t shifted = m << c;
        const uint32_t run = (shifted == ~0ull) ? (64u - c) : static_cast<uint32_t>(__builtin_clzll(~shifted));
        const uint32_t off = c << 6;
        const uint32_t bytes = run << 6;
        if (off + bytes <= sizeof(ps_shadow_le_)) {
          if (keep_raw_be) {
            std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPsConstants + off, src, bytes);
          }
          SwapAndHashRun(ps_shadow_le_ + off, src, bytes, ps_chunk_hash_.data() + c);
          src += bytes;
        }
        m = (c + run >= 64u) ? 0ull : (m & (~0ull >> (c + run)));
      }
      ps_dirty_bits_ |= ch.dirty_mask;
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetTextures: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevTextures p{};
      std::memcpy(&p, payload, sizeof(p));
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kTexture0, p.tex, sizeof(p.tex));
      for (uint32_t i = 0; i < 20u; ++i) {
        const uint32_t addr = BSwap32(p.tex[i]);
        if (addr != bound_textures_[i]) {
          bound_textures_[i] = addr;
          worker_tex_hdr_valid_mask_ &= ~(1u << i);
          tex_slot_cache_[i].addr = 0u;
          tex_dirty_mask_ |= (1u << i);
        }
      }
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetTexHeaders: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevTexHeadersHdr ch{};
      std::memcpy(&ch, payload, sizeof(ch));
      const uint8_t* src = payload + sizeof(ch);
      for (uint32_t i = 0; i < 20u; ++i) {
        if ((ch.slot_mask & (1u << i)) != 0u) {
          std::memcpy(worker_tex_hdr_[i], src, 24u);
          src += 24u;
          worker_tex_hdr_valid_mask_ |= (1u << i);
          tex_slot_cache_[i].addr = 0u;
          tex_dirty_mask_ |= (1u << i);
        }
      }
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetFetchConsts: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevFetchConsts p{};
      std::memcpy(&p, payload, sizeof(p));
      for (uint32_t slot = 0; slot < 20u; ++slot) {
        uint8_t* fp = worker_cdev_buf_ + CDeviceOffset::kFetchConstants + slot * 24u;
        uint32_t cur0 = 0, cur3 = 0, cur4 = 0;
        std::memcpy(&cur0, fp + 0u, 4u);
        std::memcpy(&cur3, fp + 12u, 4u);
        std::memcpy(&cur4, fp + 16u, 4u);
        const uint32_t d0 = p.dw034[slot * 3u + 0u];
        const uint32_t d3 = p.dw034[slot * 3u + 1u];
        const uint32_t d4 = p.dw034[slot * 3u + 2u];
        if (((cur0 ^ d0) | (cur3 ^ d3) | (cur4 ^ d4)) != 0u) {
          std::memcpy(fp + 0u, &d0, 4u);
          std::memcpy(fp + 12u, &d3, 4u);
          std::memcpy(fp + 16u, &d4, 4u);
          tex_dirty_mask_ |= (1u << slot);
        }
      }
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetDrawRegs: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevDrawRegs p{};
      std::memcpy(&p, payload, sizeof(p));
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kVertexShader, &p.vs, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPixelShader, &p.ps, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kVertexDecl, &p.decl, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kIndexBuffer, &p.ib, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kVsBoolConstants, p.bools, sizeof(p.bools));
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbColorMask, &p.rb_color_mask, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbBlendRed, p.rb_blend_rgba, sizeof(p.rb_blend_rgba));
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbStencilRefMaskBf, &p.rb_stencil_rm_bf, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbStencilRefMask, &p.rb_stencil_rm, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbAlphaRef, &p.rb_alpha_ref, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbDepthControl, &p.rb_depth_ctrl, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbBlendControl0, &p.rb_blend[0], 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbBlendControl1, &p.rb_blend[1], 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbBlendControl2, &p.rb_blend[2], 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbBlendControl3, &p.rb_blend[3], 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kRbColorControlReg, &p.rb_color_ctrl, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPaSuScModeCntl, &p.pa_su_sc_mode, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPaClVteCntl, &p.pa_cl_vte, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPaSuPolyOffsetFrontScale, &p.poly_scale, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPaSuPolyOffsetFrontOffset, &p.poly_offset, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kPaSuPolyOffsetFrontClamp, &p.poly_clamp, 4u);
      std::memcpy(worker_cdev_buf_ + CDeviceOffset::kScissorTestEnable, &p.scissor_test_en, 4u);
      vertex_shader_ = BSwap32(p.vs);
      pixel_shader_ = BSwap32(p.ps);
      vertex_decl_ = BSwap32(p.decl);
      index_buffer_ = BSwap32(p.ib);
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetStreams: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevStreams p{};
      std::memcpy(&p, payload, sizeof(p));
      for (uint32_t s = 0; s < 4u; ++s) {
        streams_[s] = {p.s[s].vb_addr, p.s[s].offset, p.s[s].stride};
      }
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetRenderTarget: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevSetRenderTarget p{};
      std::memcpy(&p, payload, sizeof(p));
      if (p.index < 4u) {
        render_targets_[p.index] = p.surface_addr;
        StoreBE(CDeviceOffset::kRenderTarget0 + p.index * 4u, p.surface_addr);
        StoreBE(CDeviceOffset::kRbColorMask, p.rb_color_mask);
      }
      if (p.index == 0u) {
        GuestSurface* s = p.surface_addr
                              ? GetOrDiscoverSurface(p.surface_addr, false)
                              : (depth_stencil_ ? GetOrDiscoverSurface(depth_stencil_, true) : nullptr);
        if (s) {
          const uint32_t vp_h = s->tile_height ? s->tile_height : s->height;
          viewport_ = {0.0f, 0.0f, static_cast<float>(s->width), static_cast<float>(vp_h), 0.0f,
                       1.0f};
          scissor_ = {0, 0, static_cast<int32_t>(s->width), static_cast<int32_t>(vp_h), false};
        } else if (p.reset_vp) {
          viewport_ = {0.0f, 0.0f, p.vp_w, p.vp_h, 0.0f, 1.0f};
          scissor_ = {0, 0, static_cast<int32_t>(p.vp_w), static_cast<int32_t>(p.vp_h), false};
        }
      }
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetDepthStencil: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevSetDepthStencil p{};
      std::memcpy(&p, payload, sizeof(p));
      depth_stencil_ = p.surface_addr;
      StoreBE(CDeviceOffset::kDepthStencil, p.surface_addr);
      if (!render_targets_[0] && p.surface_addr) {
        if (GuestSurface* ds = GetOrDiscoverSurface(p.surface_addr, true)) {
          viewport_ = {0.0f, 0.0f, static_cast<float>(ds->width), static_cast<float>(ds->height),
                       0.0f, 1.0f};
          scissor_ = {0, 0, static_cast<int32_t>(ds->width), static_cast<int32_t>(ds->height),
                      false};
        } else if (p.reset_vp) {
          viewport_ = {0.0f, 0.0f, p.vp_w, p.vp_h, 0.0f, 1.0f};
          scissor_ = {0, 0, static_cast<int32_t>(p.vp_w), static_cast<int32_t>(p.vp_h), false};
        }
      }
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetViewportFloat: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevSetViewportFloat p{};
      std::memcpy(&p, payload, sizeof(p));
      viewport_ = {p.x, p.y, p.w, p.h, p.min_z, p.max_z};
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevSetScissor: {
      const uint64_t rp_p0 = pkt_prof_on ? RprofNow() : 0ull;
      CmdDevSetScissor p{};
      std::memcpy(&p, payload, sizeof(p));
      scissor_ = {p.left, p.top, p.right, p.bottom, false};
      if (rp_p0) g_rprof.pkt += (RprofNow() - rp_p0);
      return;
    }
    case CmdOp::kDevBeginTiling: {
      CmdDevBeginTiling p{};
      std::memcpy(&p, payload, sizeof(p));
      tiling_count_ = p.count;
      pred_mask_ = 0u;
      uint32_t union_w = 0u, union_h = 0u;
      for (uint32_t i = 0; i < p.count && i < 16u; ++i) {
        tile_rects_[i] = {p.tile_rects[i][0], p.tile_rects[i][1],
                          p.tile_rects[i][2], p.tile_rects[i][3]};
        if (static_cast<uint32_t>(p.tile_rects[i][2]) <= 4096u) {
          union_w = std::max(union_w, static_cast<uint32_t>(p.tile_rects[i][2]));
        }
        if (static_cast<uint32_t>(p.tile_rects[i][3]) <= 4096u) {
          union_h = std::max(union_h, static_cast<uint32_t>(p.tile_rects[i][3]));
        }
      }
      if (union_w > 0u && union_h > 0u) {
        for (uint32_t i = 0; i < 4u; ++i) {
          if (render_targets_[i]) {
            if (GuestSurface* s = GetOrDiscoverSurface(render_targets_[i], false)) {
              EnsureSurfaceMinSize(*s, union_w, union_h);
            }
          }
        }
        if (depth_stencil_) {
          if (GuestSurface* ds = GetOrDiscoverSurface(depth_stencil_, true)) {
            EnsureSurfaceMinSize(*ds, union_w, union_h);
          }
        }
        if (viewport_.width < static_cast<float>(union_w) ||
            viewport_.height < static_cast<float>(union_h)) {
          viewport_.x = 0.0f;
          viewport_.y = 0.0f;
          viewport_.width = static_cast<float>(union_w);
          viewport_.height = static_cast<float>(union_h);
        }
      }
      if ((p.flags & 0x1u) == 0u) {
        const uint32_t cflags = D3DCLEAR_TARGET0 | D3DCLEAR_TARGET1 | D3DCLEAR_TARGET2 |
                                D3DCLEAR_TARGET3 | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
        ClearFWorkerLocked(cflags, p.clear_col_argb, p.clear_z, p.clear_stencil);
      }
      return;
    }
    case CmdOp::kDevEndTiling:
      pred_mask_ = 0u;
      tiling_count_ = 0u;
      return;
    case CmdOp::kDevSetPredication: {
      CmdUint p{};
      std::memcpy(&p, payload, sizeof(p));
      pred_mask_ = p.value;
      return;
    }
    case CmdOp::kDevDraw: {
      CmdDevDraw p{};
      std::memcpy(&p, payload, sizeof(p));
      worker_ib_meta_ = {};
      for (uint32_t s = 0; s < 4u; ++s) {
        if ((p.dyn_vb_mask & (1u << s)) != 0u) {
          worker_vb_override_[s] = {dyn_ring_.PtrAt(p.dyn_vb[s].pos), p.dyn_vb[s].bytes,
                                    p.dyn_vb[s].is_known_virtual != 0u, false,
                                    p.dyn_vb[s].first_vtx};
        } else {
          worker_vb_override_[s] = {};
        }
        if ((p.vb_meta_mask & (1u << s)) != 0u) {
          worker_vb_meta_[s] = {p.vb_data[s], p.vb_size[s], (p.vb_virt_mask & (1u << s)) != 0u,
                                false, true};
        } else {
          worker_vb_meta_[s] = {};
        }
      }
      DrawVerticesLocked(0u, p.prim_type, p.start_vertex, p.vertex_count);
      worker_vb_override_.fill({});
      worker_vb_meta_.fill({});
      dyn_ring_.ConsumeUpTo(p.dyn_end_pos);
      return;
    }
    case CmdOp::kDevDrawIndexed: {
      CmdDevDrawIndexed p{};
      std::memcpy(&p, payload, sizeof(p));
      if (p.live_ib) index_buffer_ = p.live_ib;
      if (p.dyn_ib) {
        worker_ib_override_ = {dyn_ring_.PtrAt(p.dyn_ib_pos), p.dyn_ib_bytes,
                               p.dyn_ib_is_virtual != 0u, p.dyn_ib_is_32 != 0u, 0u};
      } else {
        worker_ib_override_ = {};
      }
      if (p.ib_meta_valid) {
        worker_ib_meta_ = {p.ib_data, p.ib_size, p.ib_is_virt != 0u, p.ib_is_32 != 0u, true};
      } else {
        worker_ib_meta_ = {};
      }
      for (uint32_t s = 0; s < 4u; ++s) {
        if ((p.dyn_vb_mask & (1u << s)) != 0u) {
          worker_vb_override_[s] = {dyn_ring_.PtrAt(p.dyn_vb[s].pos), p.dyn_vb[s].bytes,
                                    p.dyn_vb[s].is_known_virtual != 0u, false,
                                    p.dyn_vb[s].first_vtx};
        } else {
          worker_vb_override_[s] = {};
        }
        if ((p.vb_meta_mask & (1u << s)) != 0u) {
          worker_vb_meta_[s] = {p.vb_data[s], p.vb_size[s], (p.vb_virt_mask & (1u << s)) != 0u,
                                false, true};
        } else {
          worker_vb_meta_[s] = {};
        }
      }
      DrawIndexedVerticesLocked(0u, p.prim_type, p.base_vertex, p.start_index, p.index_count);
      worker_ib_override_ = {};
      worker_ib_meta_ = {};
      worker_vb_override_.fill({});
      worker_vb_meta_.fill({});
      dyn_ring_.ConsumeUpTo(p.dyn_end_pos);
      return;
    }
    case CmdOp::kDevDrawVerticesUP: {
      CmdDevDrawUP p{};
      std::memcpy(&p, payload, sizeof(p));
      DrawVerticesUPWorkerLocked(p.prim_type, p.vertex_count, p.stride,
                                 dyn_ring_.PtrAt(p.dyn_vb_pos), p.dyn_vb_bytes);
      dyn_ring_.ConsumeUpTo(p.dyn_end_pos);
      return;
    }
    case CmdOp::kDevDrawIndexedVerticesUP: {
      CmdDevDrawIndexedUP p{};
      std::memcpy(&p, payload, sizeof(p));
      DrawIndexedVerticesUPWorkerLocked(p.prim_type, p.min_vertex, p.num_vertices, p.index_count,
                                        p.index_format, p.stride, dyn_ring_.PtrAt(p.dyn_ib_pos),
                                        p.dyn_ib_bytes, dyn_ring_.PtrAt(p.dyn_vb_pos),
                                        p.dyn_vb_bytes);
      dyn_ring_.ConsumeUpTo(p.dyn_end_pos);
      return;
    }
    case CmdOp::kDevClear: {
      CmdDevClear p{};
      std::memcpy(&p, payload, sizeof(p));
      ClearWorkerLocked(p.flags, p.color, p.z, p.stencil);
      return;
    }
    case CmdOp::kDevClearF: {
      CmdDevClearF p{};
      std::memcpy(&p, payload, sizeof(p));
      ClearFWorkerLocked(p.flags, p.argb, p.z, p.stencil);
      return;
    }
    case CmdOp::kDevResolve: {
      CmdDevResolve p{};
      std::memcpy(&p, payload, sizeof(p));
      if (D3D12Backend::Instance().gpu_prof_enabled()) {
        const uint64_t t0 = RprofNow();
        ResolveWorkerLocked(p);
        g_rprof.res += (RprofNow() - t0);
      } else {
        ResolveWorkerLocked(p);
      }
      return;
    }
    case CmdOp::kDevSwapBlit: {
      CmdDevSwapBlit p{};
      std::memcpy(&p, payload, sizeof(p));
      SwapBlitWorkerLocked(p.front_buffer_addr, p.next_fence_val);
      return;
    }
    case CmdOp::kDevDrawPrompt: {
      CmdDevDrawPrompt p{};
      std::memcpy(&p, payload, sizeof(p));
      DrawPromptGroupWorkerLocked(p.group_id);
      return;
    }
    case CmdOp::kDevRegisterVb: {
      CmdDevRegisterVb p{};
      std::memcpy(&p, payload, sizeof(p));
      GuestVertexBuffer vb{};
      vb.guest_obj = p.obj;
      vb.data_addr = p.data_addr;
      vb.size_bytes = p.size_bytes;
      vb.usage = p.usage;
      vb.owns_guest_obj = p.owns_obj != 0u;
      vb.owns_guest_data = p.owns_data != 0u;
      vertex_buffers_[p.obj] = vb;
      const size_t hvi = HotVbIndex(p.obj);
      if (hot_vb_addr_[hvi] == p.obj) { hot_vb_addr_[hvi] = 0; hot_vb_ptr_[hvi] = nullptr; }
      return;
    }
    case CmdOp::kDevRegisterIb: {
      CmdDevRegisterIb p{};
      std::memcpy(&p, payload, sizeof(p));
      GuestIndexBuffer ib{};
      ib.guest_obj = p.obj;
      ib.data_addr = p.data_addr;
      ib.size_bytes = p.size_bytes;
      ib.is_32bit = p.is_32bit != 0u;
      ib.owns_guest_obj = p.owns_obj != 0u;
      ib.owns_guest_data = p.owns_data != 0u;
      index_buffers_[p.obj] = ib;
      if (hot_ib_addr_ == p.obj) { hot_ib_addr_ = 0; hot_ib_ptr_ = nullptr; }
      return;
    }
    case CmdOp::kDevRegisterTex: {
      CmdDevRegisterTex p{};
      std::memcpy(&p, payload, sizeof(p));
      GuestTexture tex{};
      tex.guest_obj = p.obj;
      tex.data_addr = p.data_addr;
      tex.width = p.width;
      tex.height = p.height;
      tex.depth = p.depth;
      tex.levels = p.levels;
      tex.xenos_format = p.xenos_format;
      tex.dxgi_format = static_cast<DXGI_FORMAT>(p.dxgi_format);
      tex.swizzle = p.swizzle;
      tex.endian = p.endian;
      tex.sign_mask = p.sign_mask;
      tex.tiled = p.tiled != 0u;
      tex.is_physical = false;
      tex.owns_guest_obj = p.owns_obj != 0u;
      tex.owns_guest_data = p.owns_data != 0u;
      tex.owned_data_bytes = p.owns_data != 0u ? p.data_bytes : 0u;
      textures_[p.obj] = std::move(tex);
      InvalidateHotTex(p.obj);
      return;
    }
    case CmdOp::kDevRegisterSurf: {
      CmdDevRegisterSurf p{};
      std::memcpy(&p, payload, sizeof(p));
      GuestSurface surf{};
      surf.guest_obj = p.obj;
      surf.width = p.width;
      surf.height = p.height;
      surf.tile_height = p.tile_height;
      surf.xenos_format = p.xenos_format;
      surf.dxgi_format = static_cast<DXGI_FORMAT>(p.dxgi_format);
      surf.is_depth = p.is_depth != 0u;
      surf.owns_guest_obj = p.owns_obj != 0u;
      surfaces_[p.obj] = std::move(surf);
      depth_mirror_dirty_ = true;
      return;
    }
    case CmdOp::kDevRegisterDecl: {
      CmdDevRegisterDecl p{};
      std::memcpy(&p, payload, sizeof(p));
      PendingDeclReg reg{};
      bool found = false;
      {
        std::lock_guard<std::mutex> rl(dev_reg_mutex_);
        if (!pending_decl_regs_.empty() && pending_decl_regs_.front().obj == p.obj) {
          reg = std::move(pending_decl_regs_.front());
          pending_decl_regs_.pop_front();
          found = true;
        } else {
          for (auto it = pending_decl_regs_.begin(); it != pending_decl_regs_.end(); ++it) {
            if (it->obj == p.obj) {
              reg = std::move(*it);
              pending_decl_regs_.erase(it);
              found = true;
              break;
            }
          }
        }
      }
      if (found) {
        reg.decl.owns_guest_obj = reg.owns_obj || (p.owns_obj != 0u);
        vertex_decls_[p.obj] = std::move(reg.decl);
        if (hot_decl_addr_ == p.obj) { hot_decl_addr_ = 0; hot_decl_ptr_ = nullptr; }
        {
          auto& hs = hot_decl_table_[HotObjIndex(p.obj)];
          if (hs.addr == p.obj) { hs.addr = 0; hs.ptr = nullptr; }
        }
      }
      return;
    }
    case CmdOp::kDevRegisterShader: {
      CmdDevRegisterShader p{};
      std::memcpy(&p, payload, sizeof(p));
      PendingShaderReg reg{};
      bool found = false;
      {
        std::lock_guard<std::mutex> rl(dev_reg_mutex_);
        if (!pending_shader_regs_.empty() && pending_shader_regs_.front().obj == p.obj) {
          reg = std::move(pending_shader_regs_.front());
          pending_shader_regs_.pop_front();
          found = true;
        } else {
          for (auto it = pending_shader_regs_.begin(); it != pending_shader_regs_.end(); ++it) {
            if (it->obj == p.obj) {
              reg = std::move(*it);
              pending_shader_regs_.erase(it);
              found = true;
              break;
            }
          }
        }
      }
      if (found) {
        GuestShader sh{};
        sh.guest_obj = p.obj;
        sh.is_pixel = reg.is_pixel;
        sh.owns_guest_obj = reg.owns_obj || (p.owns_obj != 0u);
        sh.compiled = std::move(reg.compiled);
        if (sh.is_pixel) {
          ++stat_ps_created_;
          if (sh.compiled && sh.compiled->valid()) ++stat_ps_valid_;
          if (hot_ps_addr_ == p.obj) { hot_ps_addr_ = 0; hot_ps_ptr_ = nullptr; }
          {
            auto& hs = hot_ps_table_[HotObjIndex(p.obj)];
            if (hs.addr == p.obj) { hs.addr = 0; hs.ptr = nullptr; }
          }
        } else {
          ++stat_vs_created_;
          if (sh.compiled && sh.compiled->valid()) ++stat_vs_valid_;
          if (hot_vs_addr_ == p.obj) { hot_vs_addr_ = 0; hot_vs_ptr_ = nullptr; }
          {
            auto& hs = hot_vs_table_[HotObjIndex(p.obj)];
            if (hs.addr == p.obj) { hs.addr = 0; hs.ptr = nullptr; }
          }
        }
        shaders_[p.obj] = std::move(sh);
      }
      return;
    }
    case CmdOp::kDevRegisterQuery: {
      CmdDevRegisterQuery p{};
      std::memcpy(&p, payload, sizeof(p));
      std::shared_ptr<GuestQueryResult> pub;
      {
        std::lock_guard<std::mutex> gl(guest_meta_mutex_);
        if (auto it = guest_query_results_.find(p.obj); it != guest_query_results_.end()) {
          pub = it->second;
        }
      }
      GuestQuery q{};
      q.guest_obj = p.obj;
      q.type = p.type;
      q.owns_guest_obj = p.owns_obj != 0u;
      q.pub = std::move(pub);
      queries_[p.obj] = std::move(q);
      return;
    }
    case CmdOp::kDevResourceRelease: {
      CmdDevResourceRelease p{};
      std::memcpy(&p, payload, sizeof(p));
      ResourceReleaseWorkerLocked(p.res_addr, p.is_query != 0u);
      return;
    }
    case CmdOp::kDevInvalidateTex: {
      CmdDevInvalidateTex p{};
      std::memcpy(&p, payload, sizeof(p));
      InvalidateTexWorkerLocked(p.tex_addr, p.new_data_addr, p.set_data_addr != 0u,
                                p.new_owns_data != 0u, p.new_data_bytes);
      return;
    }
    case CmdOp::kDevInvalidateBuf: {
      CmdDevInvalidateBuf p{};
      std::memcpy(&p, payload, sizeof(p));
      InvalidateBufferCaches(p.data_addr, p.mark_dynamic != 0u, p.size_bytes);
      return;
    }
    case CmdOp::kDevQueryIssue: {
      CmdDevQueryIssue p{};
      std::memcpy(&p, payload, sizeof(p));
      QueryIssueWorkerLocked(p.query_addr, p.flags);
      return;
    }
    case CmdOp::kDevCustomAgentDraw: {
      CmdDevCustomAgentDraw p{};
      std::memcpy(&p, payload, sizeof(p));
      const float* packed = reinterpret_cast<const float*>(dyn_ring_.PtrAt(p.dyn_pos));
      constexpr uint32_t kMinBytes =
          (16u + crackdown2::custom_agent::kCanonicalBoneCount * 12u) * sizeof(float);
      if (p.dyn_bytes >= kMinBytes) {
        DrawCustomAgentLocked(p.owner_obj, p.bundle_id, p.pass, p.armor_lv, p.tint_argb, packed,
                              packed + 16u, p.bone_count);
      }
      dyn_ring_.ConsumeUpTo(p.dyn_end_pos);
      return;
    }
    case CmdOp::kDevSyncReset: {
      worker_tex_hdr_valid_mask_ = 0u;
      for (auto& tc : tex_slot_cache_) tc = TexSlotCache{};
      tex_cb_valid_ = false;
      tex_dirty_mask_ = 0xFFFFFu;
      rt_state_valid_ = false;
      last_rt_fast_.valid = false;
      last_pso_fast_.valid = false;
      vs_dirty_bits_ = ~0ull;
      ps_dirty_bits_ = ~0ull;
      vs_last_frame_ = UINT64_MAX;
      ps_last_frame_ = UINT64_MAX;
      if (device_guest_addr_ && guest_base_) {
        std::memcpy(worker_cdev_buf_, guest_base_ + device_guest_addr_, CDeviceOffset::kSize);
        SwapDirtyChunks(vs_shadow_le_, worker_cdev_buf_ + CDeviceOffset::kVsConstants, ~0ull,
                        sizeof(vs_shadow_le_), vs_chunk_hash_.data());
        SwapDirtyChunks(ps_shadow_le_, worker_cdev_buf_ + CDeviceOffset::kPsConstants, ~0ull,
                        sizeof(ps_shadow_le_), ps_chunk_hash_.data());
        for (uint32_t ti = 0; ti < 20u; ++ti) {
          uint32_t raw = 0u;
          std::memcpy(&raw, worker_cdev_buf_ + CDeviceOffset::kTexture0 + ti * 4u, 4u);
          bound_textures_[ti] = BSwap32(raw);
        }
      }
      return;
    }
    default:
      return;
  }
}

}  // namespace crackdown2::renderer
