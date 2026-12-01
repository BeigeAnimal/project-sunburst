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

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging/macros.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xevent.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/ui_event.h>
#include <rexglue_guide/guide.h>

extern "C" {
REX_FUNC(__imp__XMsgStartIORequest);
REX_FUNC(__imp__NetDll_recvfrom);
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
  auto* mem = REX_KERNEL_MEMORY();
  return (addr && mem) ? mem->TranslateVirtual(addr) : nullptr;
}

inline uint32_t Load32(const uint8_t* p) { return rex::memory::load_and_swap<uint32_t>(p); }
inline uint16_t Load16(const uint8_t* p) { return rex::memory::load_and_swap<uint16_t>(p); }
inline void Store32(uint8_t* p, uint32_t v) { rex::memory::store_and_swap<uint32_t>(p, v); }
inline void Store64(uint8_t* p, uint64_t v) { rex::memory::store_and_swap<uint64_t>(p, v); }

void SignalWsaEvent(uint32_t handle, bool set) {
  if (!handle) return;
  auto* objs = REX_KERNEL_OBJECTS();
  if (!objs) return;
  if (auto ev = objs->LookupObject<rex::system::XEvent>(handle)) {
    if (set) ev->Set(0, false);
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
  std::atomic_thread_fence(std::memory_order_release);
  Store32(ov + 0, status);
  SignalWsaEvent(ev, true);
}

void OpenGuideFromTitle() {
  if (rexglue_guide::IsOpen()) return;
  const std::string bind_name = rex::cvar::Query<std::string>("bind_guide");
  const auto vk = rex::ui::ParseVirtualKey(bind_name.empty() ? "F10" : bind_name);
  if (vk == rex::ui::VirtualKey::kNone) return;
  rex::ui::KeyEvent ev(nullptr, vk, 1, false, false, false, false, false);
  rex::ui::ProcessKeyEvent(ev);
}

struct PendingRecv {
  uint32_t sock = 0;
  uint32_t ov = 0;
  uint32_t from_ptr = 0;
  uint32_t fromlen_ptr = 0;
  std::vector<std::pair<uint32_t, uint32_t>> buffers;  // guest ptr, len
};

std::mutex g_pending_mutex;
std::condition_variable g_pending_cv;
std::deque<PendingRecv> g_pending;
bool g_poll_started = false;

// Calls unmodified RexLiveless's NetDll_recvfrom into guest memory.
// Returns bytes received (>= 0), or -1 with *out_err set.
int TryRecvFromLiveless(const PendingRecv& op, uint32_t* out_err) {
  auto* mem = REX_KERNEL_MEMORY();
  if (!mem) {
    *out_err = kWsaEInval;
    return -1;
  }
  uint8_t* base = mem->virtual_membase();
  uint32_t total = 0;
  for (const auto& b : op.buffers) total += b.second;
  uint32_t recv_buf = 0;
  uint32_t heap_buf = 0;
  if (op.buffers.size() == 1) {
    recv_buf = op.buffers[0].first;
  } else if (total > 0) {
    heap_buf = mem->SystemHeapAlloc(total);
    recv_buf = heap_buf;
  }

  PPCContext call{};
  call.r3.u64 = 1;  // XNCALLER_TITLE
  call.r4.u64 = op.sock;
  call.r5.u64 = recv_buf;
  call.r6.u64 = total;
  call.r7.u64 = 0;  // flags
  call.r8.u64 = op.from_ptr;
  call.r9.u64 = op.fromlen_ptr;
  __imp__NetDll_recvfrom(call, base);
  const int32_t n = call.r3.s32;

  uint32_t err = 0;
  if (n < 0) {
    PPCContext err_ctx{};
    __imp__NetDll_WSAGetLastError(err_ctx, base);
    err = err_ctx.r3.u32;
  } else if (n == 0 && op.from_ptr) {
    // RexLiveless's ReceiveDatagram returns 0 with 0.0.0.0:0 when a duplicate or
    // self-broadcast datagram was dropped and nothing else is queued; treat as empty.
    if (const uint8_t* from = GuestAt(op.from_ptr)) {
      if (Load16(from + 2) == 0 && Load32(from + 4) == 0) {
        if (heap_buf) mem->SystemHeapFree(heap_buf);
        *out_err = kWsaEWouldBlock;
        return -1;
      }
    }
  } else if (n > 0 && heap_buf) {
    const uint8_t* src = GuestAt(heap_buf);
    uint32_t at = 0;
    for (const auto& b : op.buffers) {
      const uint32_t c = std::min(b.second, uint32_t(n) - at);
      if (c && src) {
        if (uint8_t* dst = GuestAt(b.first)) std::memcpy(dst, src + at, c);
      }
      at += c;
    }
  }
  if (heap_buf) mem->SystemHeapFree(heap_buf);
  *out_err = err;
  return n;
}

void PendingRecvThread() {
  std::unique_lock lock(g_pending_mutex);
  for (;;) {
    if (g_pending.empty()) {
      g_pending_cv.wait(lock);
      continue;
    }
    bool progressed = false;
    for (size_t i = 0; i < g_pending.size();) {
      PendingRecv op = g_pending[i];
      lock.unlock();
      uint32_t err = 0;
      const int n = TryRecvFromLiveless(op, &err);
      lock.lock();
      // Re-verify the entry wasn't cancelled by closesocket while unlocked.
      auto it = std::find_if(g_pending.begin(), g_pending.end(),
                             [&](const PendingRecv& p) { return p.sock == op.sock && p.ov == op.ov; });
      if (it == g_pending.end()) {
        progressed = true;
        break;
      }
      if (n < 0 && err == kWsaEWouldBlock) {
        ++i;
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
  auto* ks = REX_KERNEL_STATE();
  ctx.r3.u64 = ks ? ks->title_id() : 0;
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
  for (int i = 0; i < 8; ++i) id[i] = uint8_t(rd());
  id[0] &= 0x0F;
  id[7] |= 0x01;
  for (int i = 0; i < 16; ++i) key[i] = uint8_t(rd());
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
  for (uint32_t i = 0; bufs && i < ctx.r5.u32; ++i) {
    op.buffers.push_back({Load32(bufs + i * 8 + 4), Load32(bufs + i * 8)});
  }
  const uint32_t received_ptr = ctx.r6.u32;
  const uint32_t flags_ptr = ctx.r7.u32;

  {
    std::lock_guard lock(g_pending_mutex);
    for (auto& existing : g_pending) {
      if (existing.sock == op.sock && existing.ov == op.ov) {
        existing.from_ptr = op.from_ptr;
        existing.fromlen_ptr = op.fromlen_ptr;
        existing.buffers = std::move(op.buffers);
        if (uint8_t* fl = GuestAt(flags_ptr)) Store32(fl, 0);
        if (uint8_t* ov_mem = GuestAt(ov)) {
          Store32(ov_mem + 0, kStatusPending);
          Store32(ov_mem + 4, 0);
          Store32(ov_mem + 0xC, 0);
          SignalWsaEvent(Load32(ov_mem + 0x10), false);
        }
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
    if (uint8_t* ov_mem = GuestAt(ov)) {
      Store32(ov_mem + 0, kStatusPending);
      Store32(ov_mem + 4, 0);
      Store32(ov_mem + 0xC, 0);
      SignalWsaEvent(Load32(ov_mem + 0x10), false);
    }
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
  while (Load32(ov) == kStatusPending) {
    if (!wait) {
      t_wsa_override_error = kWsaIoIncomplete;
      ctx.r3.u64 = 0;
      return;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  std::atomic_thread_fence(std::memory_order_acquire);
  if (uint8_t* bytes = GuestAt(ctx.r5.u32)) Store32(bytes, Load32(ov + 4));
  if (uint8_t* flags = GuestAt(ctx.r7.u32)) Store32(flags, Load32(ov + 0xC));
  const uint32_t status = Load32(ov);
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

// sub_82B82D90: Crackdown 2's XDK closesocket(s)
REX_HOOK_RAW(sub_82B82D90) {
  t_wsa_override_error = 0;
  const uint32_t sock = ctx.r3.u32;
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
