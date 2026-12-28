// crackdown2 - Crackdown 2-specific XAM / XLive / XNet hooks on top of unmodified RexLiveless
//
// Keeps thirdparty/rexglue_guide (SolarCookies/RexLiveless) completely unmodified so upstream
// updates can be pulled directly via git submodule update.

#include "generated/default/crackdown2_init.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "cd2_log.h"
#include "custom_agent/custom_agent_p2p.h"
#include <rex/kernel/heap.h>
#include <rex/kernel/object/event_object.h>
#include <rex/kernel/object/object_table.h>
#include <rex/kernel/title_runtime.h>
#include <rex/memory/endian.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>
#include <rexglue_guide/guide.h>

extern "C" {
REX_FUNC(__imp__XMsgStartIORequest);
REX_FUNC(__imp__NetDll_recvfrom);
REX_FUNC(__imp__NetDll_sendto);
REX_FUNC(__imp__NetDll_WSAGetLastError);
}

namespace {

constexpr uint32_t kSocketError = 0xFFFFFFFFu;
constexpr uint32_t kWsaEInval = 10022;
constexpr uint32_t kWsaEWouldBlock = 10035;
constexpr uint32_t kWsaEMsgSize = 10040;
constexpr uint32_t kWsaOperationAborted = 995;
constexpr uint32_t kWsaIoIncomplete = 996;
constexpr uint32_t kWsaIoPending = 997;
constexpr uint32_t kStatusPending = 0x00000103;  // STATUS_PENDING in WSAOVERLAPPED.Internal

thread_local uint32_t t_wsa_override_error = 0;

inline uint8_t* GuestAt(uint32_t addr) {
  auto* rt = REX_RUNTIME();
  return (addr && rt) ? rt->GetMembase().TranslateVirtual(addr) : nullptr;
}

inline uint32_t Load32(const uint8_t* p) { return rex::memory::load_and_swap<uint32_t>(p); }
inline uint16_t Load16(const uint8_t* p) { return rex::memory::load_and_swap<uint16_t>(p); }
inline void Store32(uint8_t* p, uint32_t v) { rex::memory::store_and_swap<uint32_t>(p, v); }
inline void Store64(uint8_t* p, uint64_t v) { rex::memory::store_and_swap<uint64_t>(p, v); }
inline uint32_t Load32Acquire(const uint8_t* p) {
  uint32_t be = 0;
  if ((reinterpret_cast<uintptr_t>(p) & 3u) == 0u) {
    be = std::atomic_ref<const uint32_t>(*reinterpret_cast<const uint32_t*>(p))
             .load(std::memory_order_acquire);
  } else {
    std::memcpy(&be, p, 4);
    std::atomic_thread_fence(std::memory_order_acquire);
  }
  return rex::memory::load_and_swap<uint32_t>(&be);
}
inline void Store32Release(uint8_t* p, uint32_t v) {
  uint32_t be = 0;
  rex::memory::store_and_swap<uint32_t>(&be, v);
  if ((reinterpret_cast<uintptr_t>(p) & 3u) == 0u) {
    std::atomic_ref<uint32_t>(*reinterpret_cast<uint32_t*>(p)).store(be, std::memory_order_release);
  } else {
    std::atomic_thread_fence(std::memory_order_release);
    std::memcpy(p, &be, 4);
  }
}

void SignalWsaEvent(uint32_t handle, bool set) {
  if (!handle) return;
  auto* rt = REX_RUNTIME();
  if (!rt) return;
  if (auto ev = rt->GetObjectTable().Get<rex::kernel::IGuestEvent>(handle)) {
    if (set) ev->Set();
    else ev->Reset();
  }
}

// Completes a guest XWSAOVERLAPPED (+0x00 Internal, +0x04 InternalHigh, +0x0C OffsetHigh, +0x10 hEvent).
void CompleteWsaOverlapped(uint32_t ov_addr, uint32_t status, uint32_t bytes) {
  uint8_t* ov = GuestAt(ov_addr);
  if (!ov) return;
  Store32(ov + 4, bytes);
  Store32(ov + 0xC, 0);
  const uint32_t ev = Load32(ov + 0x10);
  Store32Release(ov + 0, status);
  SignalWsaEvent(ev, true);
}

void SetWsaOverlappedPending(uint32_t ov_addr) {
  if (uint8_t* ov_mem = GuestAt(ov_addr)) {
    Store32Release(ov_mem + 0, kStatusPending);
    Store32(ov_mem + 4, 0);
    Store32(ov_mem + 0xC, 0);
    SignalWsaEvent(Load32(ov_mem + 0x10), false);
  }
}

void OpenGuideFromTitle() {
  if (rexglue_guide::IsOpen()) return;
  static std::atomic<uint64_t> s_guide_press_gen{0};
  const uint64_t gen = s_guide_press_gen.fetch_add(1u, std::memory_order_acq_rel) + 1u;
  rexglue_guide::SetKeyboardPad(0, 0x0400, 0.0f, 0.0f);
  std::thread([gen] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (s_guide_press_gen.load(std::memory_order_acquire) == gen) {
      rexglue_guide::ClearKeyboardPad();
    }
  }).detach();
}

struct PendingRecv {
  uint64_t id = 0;
  uint32_t sock = 0;
  uint32_t ov = 0;
  uint32_t from_ptr = 0;
  uint32_t fromlen_ptr = 0;
  std::vector<std::pair<uint32_t, uint32_t>> buffers;  // guest ptr, len
};

std::mutex g_pending_mutex;
std::condition_variable g_pending_cv;
std::deque<PendingRecv> g_pending;
uint64_t g_next_pending_id = 1;
bool g_poll_started = false;

std::mutex g_p2p_send_mtx;
uint32_t g_p2p_send_buf = 0;
uint32_t g_p2p_addr_buf = 0;
bool g_p2p_send_cb_installed = false;

bool SendCd2aViaLiveless(uint32_t sock, uint32_t addr_token, uint16_t port, const uint8_t* data,
                         uint32_t len) {
  constexpr uint32_t kMaxDgram = 1400u;
  if (!sock || !addr_token || !port || !data || len == 0u || len > kMaxDgram) return false;
  auto* rt = REX_RUNTIME();
  if (!rt) return false;
  uint8_t* base = rt->GetMembase().GetBase();
  std::lock_guard<std::mutex> lock(g_p2p_send_mtx);
  if (!g_p2p_send_buf) g_p2p_send_buf = rt->GetGuestHeap().SystemHeapAlloc(kMaxDgram);
  if (!g_p2p_addr_buf) g_p2p_addr_buf = rt->GetGuestHeap().SystemHeapAlloc(16u);
  if (!g_p2p_send_buf || !g_p2p_addr_buf) return false;

  uint8_t* dst = GuestAt(g_p2p_send_buf);
  uint8_t* sa = GuestAt(g_p2p_addr_buf);
  if (!dst || !sa) return false;
  std::memcpy(dst, data, len);
  std::memset(sa, 0, 16u);
  sa[1] = 2u;  // AF_INET
  sa[2] = static_cast<uint8_t>((port >> 8) & 0xFFu);
  sa[3] = static_cast<uint8_t>(port & 0xFFu);
  Store32(sa + 4, addr_token);

  PPCContext call{};
  call.r3.u64 = 1;  // XNCALLER_TITLE
  call.r4.u64 = sock;
  call.r5.u64 = g_p2p_send_buf;
  call.r6.u64 = len;
  call.r7.u64 = 0;  // flags
  call.r8.u64 = g_p2p_addr_buf;
  call.r9.u64 = 16;
  __imp__NetDll_sendto(call, base);
  if (call.r3.s32 < 0) {
    static std::atomic<uint32_t> s_send_fail_logs{0u};
    if (s_send_fail_logs.fetch_add(1u, std::memory_order_relaxed) < 8u) {
      PPCContext err_ctx{};
      __imp__NetDll_WSAGetLastError(err_ctx, base);
      REXLOG_WARN(
          "CustomAgentP2P: NetDll_sendto failed sock={} token={:08X} port={} len={} ret={} err={}",
          sock, addr_token, port, len, call.r3.s32, err_ctx.r3.u32);
    }
    return false;
  }
  return true;
}

void EnsureP2pSendCallbackInstalled() {
  std::lock_guard<std::mutex> lock(g_p2p_send_mtx);
  if (!g_p2p_send_cb_installed) {
    g_p2p_send_cb_installed = true;
    crackdown2::custom_agent::CustomAgentP2P::Instance().SetSendCallback(&SendCd2aViaLiveless);
  }
}

// Calls unmodified RexLiveless's NetDll_recvfrom into guest memory.
// Intercepts "CD2A" custom-agent sync datagrams transparently before the title sees them.
// Returns bytes received (>= 0), or -1 with *out_err set.
int TryRecvFromLiveless(const PendingRecv& op, uint32_t* out_err) {
  auto* rt = REX_RUNTIME();
  if (!rt) {
    *out_err = kWsaEInval;
    return -1;
  }
  EnsureP2pSendCallbackInstalled();
  uint8_t* base = rt->GetMembase().GetBase();
  uint32_t total = 0;
  for (const auto& b : op.buffers) {
    if (b.second > UINT32_MAX - total) {
      *out_err = kWsaEInval;
      return -1;
    }
    total += b.second;
  }
  uint32_t recv_buf = 0;
  uint32_t heap_buf = 0;
  if (op.buffers.size() == 1) {
    recv_buf = op.buffers[0].first;
  } else if (total > 0) {
    heap_buf = rt->GetGuestHeap().SystemHeapAlloc(total);
    if (!heap_buf) {
      *out_err = kWsaEInval;
      return -1;
    }
    recv_buf = heap_buf;
  }

  int32_t n = -1;
  uint32_t err = 0;
  for (int iter = 0; iter < 64; ++iter) {
    PPCContext call{};
    call.r3.u64 = 1;  // XNCALLER_TITLE
    call.r4.u64 = op.sock;
    call.r5.u64 = recv_buf;
    call.r6.u64 = total;
    call.r7.u64 = 0;  // flags
    call.r8.u64 = op.from_ptr;
    call.r9.u64 = op.fromlen_ptr;
    __imp__NetDll_recvfrom(call, base);
    n = call.r3.s32;

    if (n < 0) {
      PPCContext err_ctx{};
      __imp__NetDll_WSAGetLastError(err_ctx, base);
      err = err_ctx.r3.u32;
      break;
    }
    uint32_t from_addr = 0u;
    uint16_t from_port = 0u;
    if (op.from_ptr) {
      if (const uint8_t* from = GuestAt(op.from_ptr)) {
        from_port = Load16(from + 2);
        from_addr = Load32(from + 4);
      }
    }
    if (n == 0 && op.from_ptr && from_port == 0u && from_addr == 0u) {
      if (heap_buf) rt->GetGuestHeap().SystemHeapFree(heap_buf);
      *out_err = kWsaEWouldBlock;
      return -1;
    }
    if (n >= 8 && recv_buf) {
      if (const uint8_t* pkt = GuestAt(recv_buf); pkt && std::memcmp(pkt, "CD2A", 4) == 0) {
        crackdown2::custom_agent::CustomAgentP2P::Instance().HandleIncomingDatagram(
            op.sock, from_addr, from_port, pkt, static_cast<uint32_t>(n));
        continue;
      }
    }
    if (n > 0 && from_addr != 0u && from_port != 0u) {
      crackdown2::custom_agent::CustomAgentP2P::Instance().NotePeerEndpoint(op.sock, from_addr,
                                                                            from_port);
    }
    break;
  }
  if (n > 0 && heap_buf) {
    const uint8_t* src = GuestAt(heap_buf);
    uint32_t at = 0;
    for (const auto& b : op.buffers) {
      if (at >= uint32_t(n)) break;
      const uint32_t c = std::min(b.second, uint32_t(n) - at);
      if (c && src) {
        if (uint8_t* dst = GuestAt(b.first)) std::memcpy(dst, src + at, c);
      }
      at += c;
    }
  }
  if (heap_buf) rt->GetGuestHeap().SystemHeapFree(heap_buf);
  *out_err = err;
  return n;
}

void PendingRecvThread() {
  std::vector<uint32_t> blocked_socks;
  std::vector<uint64_t> seen_ids;
  PendingRecv op;
  std::unique_lock lock(g_pending_mutex);
  for (;;) {
    if (g_pending.empty()) {
      g_pending_cv.wait(lock);
      continue;
    }
    bool progressed = false;
    blocked_socks.clear();
    seen_ids.clear();
    for (;;) {
      size_t pick = g_pending.size();
      for (size_t i = 0; i < g_pending.size(); ++i) {
        const auto& cand = g_pending[i];
        if (std::find(seen_ids.begin(), seen_ids.end(), cand.id) != seen_ids.end()) continue;
        // Preserve per-socket FIFO order: do not poll a later recv after an earlier one blocked.
        if (std::find(blocked_socks.begin(), blocked_socks.end(), cand.sock) !=
            blocked_socks.end()) {
          continue;
        }
        pick = i;
        break;
      }
      if (pick >= g_pending.size()) break;
      op.id = g_pending[pick].id;
      op.sock = g_pending[pick].sock;
      op.ov = g_pending[pick].ov;
      op.from_ptr = g_pending[pick].from_ptr;
      op.fromlen_ptr = g_pending[pick].fromlen_ptr;
      op.buffers = g_pending[pick].buffers;
      seen_ids.push_back(op.id);
      lock.unlock();
      uint32_t err = 0;
      const int n = TryRecvFromLiveless(op, &err);
      lock.lock();
      // Re-verify the exact request generation wasn't cancelled or re-armed while unlocked.
      auto it = std::find_if(g_pending.begin(), g_pending.end(),
                             [&](const PendingRecv& p) { return p.id == op.id; });
      if (it == g_pending.end()) {
        progressed = true;
        break;
      }
      if (n < 0 && err == kWsaEWouldBlock) {
        blocked_socks.push_back(op.sock);
        continue;
      }
      const uint32_t status = n < 0 ? (err ? err : kWsaOperationAborted) : 0;
      const uint32_t bytes = n < 0 ? 0u : uint32_t(n);
      CompleteWsaOverlapped(it->ov, status, bytes);
      g_pending.erase(it);
      progressed = true;
    }
    if (!progressed) {
      g_pending_cv.wait_for(lock, std::chrono::milliseconds(1));
    }
  }
}

void EnsurePendingThreadLocked() {
  if (!g_poll_started) {
    g_poll_started = true;
    std::thread(PendingRecvThread).detach();
  }
}

bool HasPendingForSockLocked(uint32_t sock) {
  for (const auto& p : g_pending) {
    if (p.sock == sock) return true;
  }
  return false;
}

}  // namespace

// --- XAM / XNet imports not defined by RexLiveless ---

extern "C" REX_FUNC(__imp__XamShowFriendsUI) {
  OpenGuideFromTitle();
  ctx.r3.u64 = 0;
}

extern "C" REX_FUNC(__imp__XamShowPlayersUI) {
  OpenGuideFromTitle();
  ctx.r3.u64 = 0;
}

extern "C" REX_FUNC(__imp__XamShowAchievementsUI) {
  OpenGuideFromTitle();
  ctx.r3.u64 = 0;
}

extern "C" REX_FUNC(__imp__XNetLogonGetTitleID) {
  auto* rt = REX_RUNTIME();
  ctx.r3.u64 = rt ? rt->GetTitleID() : 0;
}

// XMsgStartIORequestEx(app, message, overlapped, buffer, length, extra):
// Remap Crackdown 2's XSessionSearch (0x000B0016 -> 0x000B001C) and
// XGISessionLeave* (0x000B0019/0x000B001A -> 0x000B0013) onto RexLiveless's handler.
extern "C" REX_FUNC(__imp__XMsgStartIORequestEx) {
  if (ctx.r3.u32 == 0xFB) {
    switch (ctx.r4.u32) {
      case 0x000B0016: ctx.r4.u64 = 0x000B001C; break;
      case 0x000B0019:
      case 0x000B001A: ctx.r4.u64 = 0x000B0013; break;
      default: break;
    }
  }
  __imp__XMsgStartIORequest(ctx, base);
}

// XNetCreateKey(caller, XNKID*, XNKEY*)
extern "C" REX_FUNC(__imp__NetDll_XNetCreateKey) {
  uint8_t* id = GuestAt(ctx.r4.u32);
  uint8_t* key = GuestAt(ctx.r5.u32);
  if (!id || !key) {
    ctx.r3.u64 = kWsaEInval;
    return;
  }
  thread_local std::random_device rd;
  uint32_t words[6];
  for (uint32_t& w : words) w = rd();
  std::memcpy(id, words, 8);
  id[0] &= 0x0F;
  id[7] |= 0x01;
  std::memcpy(key, words + 2, 16);
  ctx.r3.u64 = 0;
}

// XNetRegisterKey(caller, XNKID*, XNKEY*): accept online LIVE (0x80..0xE0) and System Link keys.
extern "C" REX_FUNC(__imp__NetDll_XNetRegisterKey) {
  ctx.r3.u64 = (GuestAt(ctx.r4.u32) && GuestAt(ctx.r5.u32)) ? 0 : kWsaEInval;
}

// XNetUnregisterKey(caller, XNKID*)
extern "C" REX_FUNC(__imp__NetDll_XNetUnregisterKey) {
  ctx.r3.u64 = GuestAt(ctx.r4.u32) ? 0 : kWsaEInval;
}

// XNetXnAddrToMachineId(caller, XNADDR*, ULONGLONG*)
extern "C" REX_FUNC(__imp__NetDll_XNetXnAddrToMachineId) {
  const uint8_t* in = GuestAt(ctx.r4.u32);
  uint8_t* out = GuestAt(ctx.r5.u32);
  if (!in || !out) {
    ctx.r3.u64 = kWsaEInval;
    return;
  }
  uint64_t id = 0xFA00000000000000ULL;
  for (int i = 0; i < 6; ++i) id |= uint64_t(in[10 + i]) << (8 * (5 - i));
  if ((id & 0x0000FFFFFFFFFFFFULL) == 0) {
    id |= (uint64_t(Load32(in)) << 16) | Load16(in + 8);
  }
  Store64(out, id);
  ctx.r3.u64 = 0;
}

// XNetGetOpt(caller, opt_id, buf, size*): answer NIC xmit/recv byte counters (2 & 4).
extern "C" REX_FUNC(__imp__NetDll_XNetGetOpt) {
  const uint32_t opt_id = ctx.r4.u32;
  uint8_t* buf = GuestAt(ctx.r5.u32);
  uint8_t* size_ptr = GuestAt(ctx.r6.u32);
  if ((opt_id == 2 || opt_id == 4) && buf && size_ptr) {
    if (Load32(size_ptr) >= 8) {
      Store64(buf, 0);
      Store32(size_ptr, 8);
      ctx.r3.u64 = 0;
      return;
    }
    Store32(size_ptr, 8);
    ctx.r3.u64 = kWsaEMsgSize;
    return;
  }
  ctx.r3.u64 = kWsaEInval;
}

// --- Guest XDK wrapper hooks for async overlapped WSARecvFrom on Crackdown 2 ---

// sub_82B82EB8: Crackdown 2's XDK WSARecvFrom(s, bufs, count, received, flags, from, fromlen, ov, routine)
REX_HOOK_RAW(sub_82B82EB8) {
  t_wsa_override_error = 0;
  const uint32_t ov = ctx.r10.u32;
  if (!ov) {
    __imp__sub_82B82EB8(ctx, base);
    return;
  }

  PendingRecv op;
  op.sock = ctx.r3.u32;
  op.ov = ov;
  op.from_ptr = ctx.r8.u32;
  op.fromlen_ptr = ctx.r9.u32;
  const uint8_t* bufs = GuestAt(ctx.r4.u32);
  constexpr uint32_t kMaxWsaBufs = 1024;
  if (bufs && ctx.r5.u32 > kMaxWsaBufs) {
    t_wsa_override_error = kWsaEInval;
    ctx.r3.u64 = kSocketError;
    return;
  }
  if (bufs && ctx.r5.u32 > 0) {
    op.buffers.reserve(ctx.r5.u32);
    for (uint32_t i = 0; i < ctx.r5.u32; ++i) {
      op.buffers.push_back({Load32(bufs + i * 8 + 4), Load32(bufs + i * 8)});
    }
  }
  const uint32_t received_ptr = ctx.r6.u32;
  const uint32_t flags_ptr = ctx.r7.u32;

  {
    std::lock_guard lock(g_pending_mutex);
    for (auto& existing : g_pending) {
      if (existing.sock == op.sock && existing.ov == op.ov) {
        existing.id = g_next_pending_id++;
        existing.from_ptr = op.from_ptr;
        existing.fromlen_ptr = op.fromlen_ptr;
        existing.buffers = std::move(op.buffers);
        if (uint8_t* fl = GuestAt(flags_ptr)) Store32(fl, 0);
        SetWsaOverlappedPending(ov);
        t_wsa_override_error = kWsaIoPending;
        ctx.r3.u64 = kSocketError;
        return;
      }
    }
    if (!HasPendingForSockLocked(op.sock)) {
      uint32_t err = 0;
      const int n = TryRecvFromLiveless(op, &err);
      if (n >= 0) {
        if (uint8_t* got = GuestAt(received_ptr)) Store32(got, uint32_t(n));
        if (uint8_t* fl = GuestAt(flags_ptr)) Store32(fl, 0);
        CompleteWsaOverlapped(ov, 0, uint32_t(n));
        ctx.r3.u64 = 0;
        return;
      }
      if (err != kWsaEWouldBlock) {
        t_wsa_override_error = err;
        ctx.r3.u64 = kSocketError;
        return;
      }
    }
    if (uint8_t* fl = GuestAt(flags_ptr)) Store32(fl, 0);
    SetWsaOverlappedPending(ov);
    op.id = g_next_pending_id++;
    g_pending.push_back(std::move(op));
    EnsurePendingThreadLocked();
  }
  g_pending_cv.notify_one();
  t_wsa_override_error = kWsaIoPending;
  ctx.r3.u64 = kSocketError;
}

// sub_82B82E60: Crackdown 2's XDK WSAGetOverlappedResult(s, ov, transferred, wait, flags)
REX_HOOK_RAW(sub_82B82E60) {
  t_wsa_override_error = 0;
  const uint8_t* ov = GuestAt(ctx.r4.u32);
  if (!ov) {
    t_wsa_override_error = kWsaEInval;
    ctx.r3.u64 = 0;
    return;
  }
  const bool wait = ctx.r6.u32 != 0;
  uint32_t status = Load32Acquire(ov);
  while (status == kStatusPending) {
    if (!wait) {
      t_wsa_override_error = kWsaIoIncomplete;
      ctx.r3.u64 = 0;
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    status = Load32Acquire(ov);
  }
  if (uint8_t* bytes = GuestAt(ctx.r5.u32)) Store32(bytes, Load32(ov + 4));
  if (uint8_t* flags = GuestAt(ctx.r7.u32)) Store32(flags, Load32(ov + 0xC));
  if (status != 0) {
    t_wsa_override_error = status;
    ctx.r3.u64 = 0;
    return;
  }
  ctx.r3.u64 = 1;
}

// sub_82B82FA8: Crackdown 2's XDK WSAGetLastError()
REX_HOOK_RAW(sub_82B82FA8) {
  if (const uint32_t err = t_wsa_override_error) {
    t_wsa_override_error = 0;
    ctx.r3.u64 = err;
    return;
  }
  __imp__sub_82B82FA8(ctx, base);
}

// sub_82955050: Crackdown 2's XDK wrapper for XamContentCreateEx(user, root_name, content_data, ...).
// Two unpatched-SDK bugs fixed here without modifying sdk/:
// 1. RexGlue's XamContentCreateEx captures root_name as a std::string_view into guest memory and
//    runs the mount lambda 100 ms later on the Dispatch thread, after Crackdown 2 has reused its
//    stack buffer! That caused both:
//      - dlc0:/dlc1:/dlc2: mounting as "" -> "DLC needs a more recent Title Update" on the main menu
//      - garbage non-UTF-8 stack bytes -> Dispatch thread fatal 'Invalid UTF-8' crash.
//    Copying root_name into a persistent guest ring buffer keeps the string_view valid forever.
// 2. Also sanitize XCONTENT_DATA.file_name[42] and root_name to valid ASCII/UTF-8.
REX_HOOK_RAW(sub_82955050) {
  auto IsValidUtf8 = [](const uint8_t* s, size_t max_len) -> bool {
    size_t i = 0;
    while (i < max_len && s[i] != 0) {
      const uint8_t c = s[i];
      if (c < 0x80) {
        ++i;
      } else if ((c & 0xE0) == 0xC0) {
        if (i + 1 >= max_len || (s[i + 1] & 0xC0) != 0x80 || c < 0xC2) return false;
        i += 2;
      } else if ((c & 0xF0) == 0xE0) {
        if (i + 2 >= max_len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80) return false;
        i += 3;
      } else if ((c & 0xF8) == 0xF0) {
        if (i + 3 >= max_len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80 ||
            (s[i + 3] & 0xC0) != 0x80 || c > 0xF4) return false;
        i += 4;
      } else {
        return false;
      }
    }
    return true;
  };
  auto SanitizeAscii = [&](uint8_t* s, size_t max_len, const char* label) {
    if (!s || IsValidUtf8(s, max_len)) return;
    REXLOG_WARN("hooks_live: sanitizing invalid UTF-8 in XamContentCreateEx {}", label);
    for (size_t i = 0; i < max_len && s[i] != 0; ++i) {
      if (s[i] >= 0x80) s[i] = '_';
    }
  };

  if (uint8_t* root = GuestAt(ctx.r4.u32)) {
    SanitizeAscii(root, 64, "root_name");
    // Copy root_name into a persistent guest ring buffer so RexGlue's deferred
    // overlapped lambda (which captures root_name as std::string_view) never reads
    // reclaimed guest stack memory.
    static std::mutex s_root_mtx;
    static uint32_t s_root_ring_guest = 0;
    static uint32_t s_root_ring_idx = 0;
    constexpr uint32_t kRootRingSlots = 64;
    constexpr uint32_t kRootRingSlotSize = 64;
    std::lock_guard<std::mutex> lock(s_root_mtx);
    if (!s_root_ring_guest) {
      if (auto* rt = REX_RUNTIME()) {
        s_root_ring_guest = rt->GetGuestHeap().SystemHeapAlloc(kRootRingSlots * kRootRingSlotSize);
      }
    }
    if (s_root_ring_guest) {
      const uint32_t slot_guest =
          s_root_ring_guest + (s_root_ring_idx++ % kRootRingSlots) * kRootRingSlotSize;
      if (uint8_t* dst = GuestAt(slot_guest)) {
        size_t len = 0;
        while (len + 1 < kRootRingSlotSize && root[len] != 0) {
          dst[len] = root[len];
          ++len;
        }
        dst[len] = 0;
        ctx.r4.u64 = slot_guest;
      }
    }
  }
  if (uint8_t* cdata = GuestAt(ctx.r5.u32)) {
    // XCONTENT_DATA: +0 device_id, +4 content_type, +8 display_name[128] (256B), +264 file_name[42]
    SanitizeAscii(cdata + 264, 42, "file_name");
    cdata[306] = 0;
    cdata[307] = 0;
  }
  __imp__sub_82955050(ctx, base);
}

// sub_82B82F28: Crackdown 2's XDK sendto(s, buf, len, flags, to, tolen).
REX_HOOK_RAW(sub_82B82F28) {
  EnsureP2pSendCallbackInstalled();
  if (const uint8_t* to = GuestAt(ctx.r7.u32)) {
    const uint16_t to_port = Load16(to + 2);
    const uint32_t to_addr = Load32(to + 4);
    crackdown2::custom_agent::CustomAgentP2P::Instance().NotePeerEndpoint(ctx.r3.u32, to_addr,
                                                                          to_port);
  }
  __imp__sub_82B82F28(ctx, base);
}

// sub_82B82D90: Crackdown 2's XDK closesocket(s)
REX_HOOK_RAW(sub_82B82D90) {
  t_wsa_override_error = 0;
  const uint32_t sock = ctx.r3.u32;
  crackdown2::custom_agent::CustomAgentP2P::Instance().OnSocketClosed(sock);
  {
    std::lock_guard lock(g_pending_mutex);
    for (auto it = g_pending.begin(); it != g_pending.end();) {
      if (it->sock == sock) {
        CompleteWsaOverlapped(it->ov, kWsaOperationAborted, 0);
        it = g_pending.erase(it);
      } else {
        ++it;
      }
    }
  }
  __imp__sub_82B82D90(ctx, base);
}

namespace {
bool IsBenignDrivelessProbeSlice(const char* p, size_t len) {
  if (!p || len < 3) return false;
  // Crackdown 2's Scaleform/Bink asset loader probes loose dev folders ("HUD\", "UI\", "dUI\",
  // "Video\") without a drive prefix (no ':') before falling back to game:\UI\*.pack.
  // Short-circuiting these guaranteed-to-fail probes eliminates [error] [fs] ResolvePath spam.
  auto starts_icase = [&](const char* prefix) {
    size_t i = 0;
    while (prefix[i]) {
      if (i >= len) return false;
      char ca = (p[i] >= 'A' && p[i] <= 'Z') ? static_cast<char>(p[i] + 32) : p[i];
      char cb = (prefix[i] >= 'A' && prefix[i] <= 'Z') ? static_cast<char>(prefix[i] + 32) : prefix[i];
      if (ca == '/') ca = '\\';
      if (ca != cb) return false;
      ++i;
    }
    return true;
  };
  return starts_icase("hud\\") || starts_icase("ui\\") || starts_icase("dui\\") ||
         starts_icase("video\\");
}

bool IsBenignDrivelessProbe(uint32_t path_addr) {
  const char* p = reinterpret_cast<const char*>(GuestAt(path_addr));
  if (!p) return false;
  size_t len = 0;
  while (len < 16 && p[len] != 0) ++len;
  return IsBenignDrivelessProbeSlice(p, len);
}
}  // namespace

// sub_82959B90: XDK FindFirstFileA directory-open helper (r3 = POBJECT_ATTRIBUTES).
// Strips "HUD\foo.swf" -> "HUD\" and calls NtOpenFile; short-circuit benign driveless probes.
REX_HOOK_RAW(sub_82959B90) {
  if (const uint8_t* oa = GuestAt(ctx.r3.u32)) {
    const uint32_t root_dir = Load32(oa + 0);
    const uint32_t name_ptr = Load32(oa + 4);
    if ((root_dir == 0u || root_dir == 0xFFFFFFFDu) && name_ptr) {
      if (const uint8_t* ansi = GuestAt(name_ptr)) {
        const uint16_t len = Load16(ansi + 0);
        const uint32_t buf = Load32(ansi + 4);
        if (len >= 3 && buf) {
          if (const char* s = reinterpret_cast<const char*>(GuestAt(buf))) {
            if (IsBenignDrivelessProbeSlice(s, len)) {
              ctx.r3.u64 = 0xFFFFFFFFC000000Full;  // STATUS_NO_SUCH_FILE
              return;
            }
          }
        }
      }
    }
  }
  __imp__sub_82959B90(ctx, base);
}

// sub_82F388F0: XDK directory probe (NtOpenFile with FILE_DIRECTORY_FILE).
REX_HOOK_RAW(sub_82F388F0) {
  if (IsBenignDrivelessProbe(ctx.r3.u32)) {
    const uint64_t saved_lr = ctx.lr;
    ctx.r3.u64 = 3u;  // ERROR_PATH_NOT_FOUND
    sub_82959EA0(ctx, base);
    ctx.lr = saved_lr;
    ctx.r3.u64 = 0u;
    return;
  }
  __imp__sub_82F388F0(ctx, base);
}

// sub_829560E8: XDK CreateDirectoryA / directory existence probe.
REX_HOOK_RAW(sub_829560E8) {
  if (IsBenignDrivelessProbe(ctx.r3.u32)) {
    const uint64_t saved_lr = ctx.lr;
    ctx.r3.u64 = 0xC000000Fu;  // STATUS_NO_SUCH_FILE
    sub_829589D8(ctx, base);
    ctx.lr = saved_lr;
    ctx.r3.u64 = 0u;
    return;
  }
  __imp__sub_829560E8(ctx, base);
}

// sub_82B841E8: XSessionWriteStats(session, xuid, num_views, views, overlapped).
// Leaderboard submissions are disabled across all builds until explicitly re-enabled.
// Returning ERROR_FUNCTION_FAILED (1627) here blocks RexLiveless uploads silently (no toast popup).
REX_HOOK_RAW(sub_82B841E8) {
  (void)base;
  constexpr uint32_t kErrorFunctionFailed = 1627u;
  if (ctx.r7.u32) {
    CompleteWsaOverlapped(ctx.r7.u32, kErrorFunctionFailed, 0u);
  }
  ctx.r3.u64 = kErrorFunctionFailed;
}

// sub_82F392F0: XDK GetFileAttributesExA / file existence probe.
REX_HOOK_RAW(sub_82F392F0) {
  if (IsBenignDrivelessProbe(ctx.r3.u32)) {
    const uint64_t saved_lr = ctx.lr;
    ctx.r3.u64 = 0xC000000Fu;  // STATUS_NO_SUCH_FILE
    sub_82959EA8(ctx, base);
    ctx.lr = saved_lr;
    ctx.r3.u64 = 0u;
    return;
  }
  __imp__sub_82F392F0(ctx, base);
}
