#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <type_traits>

#if defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <windows.h>

namespace crackdown2::renderer {

enum class CmdOp : uint16_t {
  kWrapPad = 0,
  kBeginFrame,
  kEndFrameAndPresent,
  kBindBackbufferTarget,
  kOMSetBackbufferTarget,
  kSetDescriptorHeapsIfChanged,
  kInvalidateDescriptorHeaps,
  kSetGraphicsRootSignature,
  kSetPipelineState,
  kIASetPrimitiveTopology,
  kOMSetStencilRef,
  kOMSetBlendFactor,
  kOMSetRenderTargets,
  kRSSetViewports,
  kRSSetScissorRects,
  kSetGraphicsRootConstantBufferView,
  kSetGraphicsRootShaderResourceView,
  kSetGraphicsRootDescriptorTable,
  kSetGraphicsRoot32BitConstants,
  kIASetVertexBuffers,
  kIASetIndexBuffer,
  kDrawInstanced,
  kDrawIndexedInstanced,
  kClearRenderTargetView,
  kClearBackbufferRtv,
  kClearDepthStencilView,
  kResourceBarrier,
  kCopyTextureRegion,
  kCopyResource,
  kBeginQuery,
  kEndQuery,
  kResolveQueryData,
  kRecordArenaUpload,
  kRecordTextureUpload,
  kFinalizeNewTextureUpload,
  kRunCallback,
  kFenceSync,
  // Tier 3 Phase B: high-level NativeD3DDevice packets executed on the replay worker.
  kDevFirst,
  kDevSetVsConstChunks = kDevFirst,
  kDevSetPsConstChunks,
  kDevSetTextures,
  kDevSetTexHeaders,
  kDevSetFetchConsts,
  kDevSetDrawRegs,
  kDevSetStreams,
  kDevSetRenderTarget,
  kDevSetDepthStencil,
  kDevSetViewportFloat,
  kDevSetScissor,
  kDevBeginTiling,
  kDevEndTiling,
  kDevSetPredication,
  kDevDraw,
  kDevDrawIndexed,
  kDevDrawVerticesUP,
  kDevDrawIndexedVerticesUP,
  kDevClear,
  kDevClearF,
  kDevResolve,
  kDevSwapBlit,
  kDevDrawPrompt,
  kDevRegisterVb,
  kDevRegisterIb,
  kDevRegisterTex,
  kDevRegisterSurf,
  kDevRegisterDecl,
  kDevRegisterShader,
  kDevRegisterQuery,
  kDevResourceRelease,
  kDevInvalidateTex,
  kDevInvalidateBuf,
  kDevQueryIssue,
  kDevCustomAgentDraw,
  kDevSyncReset,
};

struct CmdPacketHeader {
  CmdOp op;
  uint16_t payload_bytes;
};
static_assert(sizeof(CmdPacketHeader) == 4, "CmdPacketHeader must be 4 bytes");

// POD packet payloads copied by value into SpscCmdRing (no pointers to caller stack memory).
struct CmdBeginFrame {
  uint32_t slot;
  uint64_t guest_seq;
};

struct CmdEndFrameAndPresent {
  uint32_t slot;
  uint64_t guest_seq;
  uint64_t fence_val;
  uint8_t vsync;
};

struct CmdBindBackbufferTarget {
  uint32_t width;
  uint32_t height;
};

struct CmdPtr {
  void* ptr;
};

struct CmdUint {
  uint32_t value;
};

struct CmdBlendFactor {
  float rgba[4];
};

struct CmdOMSetRenderTargets {
  uint32_t num_rtvs;
  uint8_t has_dsv;
  D3D12_CPU_DESCRIPTOR_HANDLE rtvs[8];
  D3D12_CPU_DESCRIPTOR_HANDLE dsv;
};

struct CmdRootGpuAddr {
  UINT slot;
  D3D12_GPU_VIRTUAL_ADDRESS addr;
};

struct CmdRootTable {
  UINT slot;
  D3D12_GPU_DESCRIPTOR_HANDLE handle;
};

struct CmdRoot32BitConstantsHdr {
  UINT slot;
  UINT num_vals;
  UINT dest_offset;
};

struct CmdIASetVertexBuffersHdr {
  UINT start_slot;
  UINT num_views;
};

struct CmdIASetIndexBuffer {
  D3D12_INDEX_BUFFER_VIEW view;
};

struct CmdDrawInstanced {
  UINT vertex_count;
  UINT instance_count;
  UINT start_vertex;
  UINT start_instance;
};

struct CmdDrawIndexedInstanced {
  UINT index_count;
  UINT instance_count;
  UINT start_index;
  INT base_vertex;
  UINT start_instance;
};

struct CmdClearRtv {
  D3D12_CPU_DESCRIPTOR_HANDLE rtv;
  float rgba[4];
};

struct CmdClearBackbufferRtv {
  float rgba[4];
};

struct CmdClearDsv {
  D3D12_CPU_DESCRIPTOR_HANDLE dsv;
  D3D12_CLEAR_FLAGS flags;
  float depth;
  UINT8 stencil;
};

struct CmdCopyTextureRegion {
  D3D12_TEXTURE_COPY_LOCATION dst;
  UINT dst_x;
  UINT dst_y;
  UINT dst_z;
  D3D12_TEXTURE_COPY_LOCATION src;
  D3D12_BOX box;
  uint8_t has_box;
};

struct CmdCopyResource {
  ID3D12Resource* dst;
  ID3D12Resource* src;
};

struct CmdQuery {
  uint32_t frame_slot;
  uint32_t query_idx;
};

struct CmdRecordArenaUpload {
  uint32_t frame_slot;
  ID3D12Resource* dst;
  uint64_t dst_off;
  ID3D12Resource* src;
  uint64_t src_off;
  uint64_t bytes;
  uint8_t is_new;
};

struct CmdRecordTextureUpload {
  uint32_t frame_slot;
  ID3D12Resource* dst;
  uint32_t subresource;
  ID3D12Resource* src;
  uint64_t src_off;
  DXGI_FORMAT format;
  uint32_t width;
  uint32_t height;
  uint32_t row_pitch;
};

struct CmdFenceSync {
  uint64_t sync_id;
};

// Tier 3 Phase B packet payloads (all trivially copyable POD structs).
struct CmdDevConstChunksHdr {
  uint64_t dirty_mask;
};

struct CmdDevTextures {
  uint32_t tex[20];
};

struct CmdDevTexHeadersHdr {
  uint32_t slot_mask;
};

struct CmdDevFetchConsts {
  uint32_t dw034[20 * 3];
};

struct CmdDevDrawRegs {
  uint32_t vs;
  uint32_t ps;
  uint32_t decl;
  uint32_t ib;
  uint32_t bools[8];
  uint32_t rb_color_mask;
  uint32_t rb_blend_rgba[4];
  uint32_t rb_stencil_rm_bf;
  uint32_t rb_stencil_rm;
  uint32_t rb_alpha_ref;
  uint32_t rb_depth_ctrl;
  uint32_t rb_blend[4];
  uint32_t rb_color_ctrl;
  uint32_t pa_su_sc_mode;
  uint32_t pa_cl_vte;
  uint32_t poly_scale;
  uint32_t poly_offset;
  uint32_t poly_clamp;
  uint32_t scissor_test_en;
};

struct CmdDevStreamItem {
  uint32_t vb_addr;
  uint32_t offset;
  uint32_t stride;
};

struct CmdDevStreams {
  CmdDevStreamItem s[4];
};

struct CmdDevSetRenderTarget {
  uint32_t index;
  uint32_t surface_addr;
  uint32_t rb_color_mask;
  uint8_t reset_vp;
  float vp_w;
  float vp_h;
};

struct CmdDevSetDepthStencil {
  uint32_t surface_addr;
  uint8_t reset_vp;
  float vp_w;
  float vp_h;
};

struct CmdDevSetViewportFloat {
  float x, y, w, h, min_z, max_z;
};

struct CmdDevSetScissor {
  int32_t left, top, right, bottom;
};

struct CmdDevBeginTiling {
  uint32_t flags;
  uint32_t count;
  LONG tile_rects[16][4];
  uint8_t has_clear_col;
  uint32_t clear_col_argb;
  float clear_z;
  uint32_t clear_stencil;
};

struct CmdDevDynSlice {
  uint64_t pos;
  uint32_t bytes;
  uint32_t is_known_virtual;
  uint32_t first_vtx;
  uint32_t reserved;
};

struct CmdDevDraw {
  uint32_t prim_type;
  uint32_t start_vertex;
  uint32_t vertex_count;
  uint8_t dyn_vb_mask;
  uint8_t vb_virt_mask;
  uint8_t vb_meta_mask;
  uint8_t pad0;
  uint64_t dyn_end_pos;
  CmdDevDynSlice dyn_vb[4];
  uint32_t vb_data[4];
  uint32_t vb_size[4];
};

struct CmdDevDrawIndexed {
  uint32_t prim_type;
  int32_t base_vertex;
  uint32_t start_index;
  uint32_t index_count;
  uint32_t live_ib;
  uint8_t dyn_ib;
  uint8_t dyn_ib_is_32;
  uint8_t dyn_ib_is_virtual;
  uint8_t dyn_vb_mask;
  uint8_t vb_virt_mask;
  uint8_t vb_meta_mask;
  uint8_t ib_is_32;
  uint8_t ib_is_virt;
  uint8_t ib_meta_valid;
  uint8_t pad0[3];
  uint64_t dyn_end_pos;
  uint64_t dyn_ib_pos;
  uint32_t dyn_ib_bytes;
  uint32_t ib_data;
  uint32_t ib_size;
  CmdDevDynSlice dyn_vb[4];
  uint32_t vb_data[4];
  uint32_t vb_size[4];
};

struct CmdDevDrawUP {
  uint32_t prim_type;
  uint32_t vertex_count;
  uint32_t stride;
  uint64_t dyn_vb_pos;
  uint32_t dyn_vb_bytes;
  uint64_t dyn_end_pos;
};

struct CmdDevDrawIndexedUP {
  uint32_t prim_type;
  uint32_t min_vertex;
  uint32_t num_vertices;
  uint32_t index_count;
  uint32_t index_format;
  uint32_t stride;
  uint64_t dyn_ib_pos;
  uint32_t dyn_ib_bytes;
  uint64_t dyn_vb_pos;
  uint32_t dyn_vb_bytes;
  uint64_t dyn_end_pos;
};

struct CmdDevClear {
  uint32_t flags;
  uint32_t color;
  float z;
  uint32_t stencil;
};

struct CmdDevClearF {
  uint32_t flags;
  uint32_t argb;
  float z;
  uint32_t stencil;
};

struct CmdDevResolve {
  uint32_t flags;
  uint8_t has_src_rect;
  int32_t src_rect[4];
  uint32_t dest_tex_addr;
  uint8_t has_dest_point;
  int32_t dest_point[2];
  uint32_t dest_level;
  uint32_t dest_slice;
  uint8_t has_clear_color;
  uint8_t has_dest_hdr;
  float clear_color[4];
  float clear_z;
  uint32_t clear_stencil;
  uint32_t dest_hdr[6];
};

struct CmdDevSwapBlit {
  uint32_t front_buffer_addr;
  uint64_t next_fence_val;
};

struct CmdDevDrawPrompt {
  uint32_t group_id;
};

struct CmdDevRegisterVb {
  uint32_t obj;
  uint32_t data_addr;
  uint32_t size_bytes;
  uint32_t usage;
  uint8_t owns_obj;
  uint8_t owns_data;
};

struct CmdDevRegisterIb {
  uint32_t obj;
  uint32_t data_addr;
  uint32_t size_bytes;
  uint8_t is_32bit;
  uint8_t owns_obj;
  uint8_t owns_data;
};

struct CmdDevRegisterTex {
  uint32_t obj;
  uint32_t data_addr;
  uint32_t width;
  uint32_t height;
  uint32_t depth;
  uint32_t levels;
  uint32_t xenos_format;
  uint32_t dxgi_format;
  uint32_t swizzle;
  uint8_t endian;
  uint8_t sign_mask;
  uint8_t tiled;
  uint8_t owns_obj;
  uint8_t owns_data;
  uint32_t data_bytes;
};

struct CmdDevRegisterSurf {
  uint32_t obj;
  uint32_t width;
  uint32_t height;
  uint32_t tile_height;
  uint32_t xenos_format;
  uint32_t dxgi_format;
  uint8_t is_depth;
  uint8_t owns_obj;
};

struct CmdDevRegisterDecl {
  uint32_t obj;
  uint8_t owns_obj;
};

struct CmdDevRegisterShader {
  uint32_t obj;
  uint8_t is_pixel;
  uint8_t owns_obj;
};

struct CmdDevRegisterQuery {
  uint32_t obj;
  uint32_t type;
  uint8_t owns_obj;
};

struct CmdDevResourceRelease {
  uint32_t res_addr;
  uint8_t is_query;
};

struct CmdDevInvalidateTex {
  uint32_t tex_addr;
  uint32_t new_data_addr;
  uint8_t new_owns_data;
  uint8_t set_data_addr;
  uint32_t new_data_bytes;
};

struct CmdDevInvalidateBuf {
  uint32_t data_addr;
  uint8_t mark_dynamic;
  uint32_t size_bytes;
};

struct CmdDevQueryIssue {
  uint32_t query_addr;
  uint32_t flags;
};

struct CmdDevCustomAgentDraw {
  uint32_t owner_obj;
  uint32_t bundle_id;
  uint32_t pass;
  uint32_t armor_lv;
  uint32_t tint_argb;
  uint32_t bone_count;
  uint64_t dyn_pos;
  uint32_t dyn_bytes;
  uint64_t dyn_end_pos;
};

// Multi-producer, single-consumer command ring for D3D12 command replay.
// Producer writes are serialized by producer_mutex_ because guest streaming threads call
// Create*/Lock/Unlock/Release concurrently with the guest render thread; the single replay
// worker consumes lock-free. Batches write_pos_ publication every 32 KB.
class SpscCmdRing {
 public:
  static constexpr size_t kCapacity = 16u * 1024u * 1024u;  // 16 MB (power of 2)
  static constexpr size_t kMask = kCapacity - 1u;
  static constexpr uint64_t kPublishBatchBytes = 32768u;
  static constexpr uint64_t kConsumeBatchBytes = 16384u;
  static constexpr uint32_t Align8(uint32_t v) { return (v + 7u) & ~7u; }

  SpscCmdRing() = default;
  ~SpscCmdRing() { Destroy(); }

  SpscCmdRing(const SpscCmdRing&) = delete;
  SpscCmdRing& operator=(const SpscCmdRing&) = delete;

  // Acquire the producer lock when pairing metadata updates with PushUnlocked().
  // Never hold guest_meta_mutex_ / dev_reg_mutex_ while calling Push* (WaitForSpace may block).
  std::unique_lock<std::mutex> LockProducer() { return std::unique_lock<std::mutex>(producer_mutex_); }

  bool Init() {
    if (buf_) return true;
    buf_ = std::make_unique<uint8_t[]>(kCapacity);
    consumer_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    producer_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    pending_write_pos_ = 0;
    published_write_pos_ = 0;
    cached_read_pos_ = 0;
    write_pos_.store(0, std::memory_order_relaxed);
    producer_waiting_.store(0, std::memory_order_relaxed);
    local_read_pos_ = 0;
    published_read_pos_ = 0;
    cached_write_pos_ = 0;
    read_pos_.store(0, std::memory_order_relaxed);
    consumer_waiting_.store(0, std::memory_order_relaxed);
    aborted_.store(false, std::memory_order_release);
    if (buf_) UpdateFastBudget();
    return buf_ && consumer_event_ && producer_event_;
  }

  void Destroy() {
    if (consumer_event_) {
      CloseHandle(consumer_event_);
      consumer_event_ = nullptr;
    }
    if (producer_event_) {
      CloseHandle(producer_event_);
      producer_event_ = nullptr;
    }
    buf_.reset();
    write_ptr_ = nullptr;
    fast_remaining_ = 0;
  }

  uint8_t* Reserve(CmdOp op, uint32_t payload_bytes) {
    producer_mutex_.lock();
    uint8_t* ptr = ReserveUnlocked(op, payload_bytes);
    if (!ptr) producer_mutex_.unlock();
    return ptr;
  }

  void Commit(uint32_t payload_bytes, bool force_flush = false) {
    CommitUnlocked(payload_bytes, force_flush);
    producer_mutex_.unlock();
  }

  template <typename T>
  __forceinline void Push(CmdOp op, const T& payload, bool force_flush = false) {
    std::lock_guard<std::mutex> lock(producer_mutex_);
    PushUnlocked(op, payload, force_flush);
  }

  __forceinline void PushEmpty(CmdOp op, bool force_flush = false) {
    std::lock_guard<std::mutex> lock(producer_mutex_);
    PushEmptyUnlocked(op, force_flush);
  }

  template <typename T>
  __forceinline void PushUnlocked(CmdOp op, const T& payload, bool force_flush = false) {
    static_assert(std::is_trivially_copyable_v<T>);
    constexpr uint32_t kTotal =
        Align8(static_cast<uint32_t>(sizeof(CmdPacketHeader)) + static_cast<uint32_t>(sizeof(T)));
    if (!force_flush && fast_remaining_ >= kTotal) {
      uint8_t* slot = write_ptr_;
      const CmdPacketHeader hdr{op, static_cast<uint16_t>(sizeof(T))};
      std::memcpy(slot, &hdr, sizeof(hdr));
      std::memcpy(slot + sizeof(hdr), &payload, sizeof(T));
      write_ptr_ = slot + kTotal;
      pending_write_pos_ += kTotal;
      fast_remaining_ -= kTotal;
      return;
    }
    PushSlow(op, &payload, static_cast<uint32_t>(sizeof(T)), force_flush);
  }

  __forceinline void PushEmptyUnlocked(CmdOp op, bool force_flush = false) {
    constexpr uint32_t kTotal = Align8(static_cast<uint32_t>(sizeof(CmdPacketHeader)));
    if (!force_flush && fast_remaining_ >= kTotal) {
      uint8_t* slot = write_ptr_;
      const CmdPacketHeader hdr{op, 0u};
      std::memcpy(slot, &hdr, sizeof(hdr));
      write_ptr_ = slot + kTotal;
      pending_write_pos_ += kTotal;
      fast_remaining_ -= kTotal;
      return;
    }
    PushSlow(op, nullptr, 0u, force_flush);
  }

  void FlushProducer(bool force_wake = false) {
    std::lock_guard<std::mutex> lock(producer_mutex_);
    FlushProducerLocked(force_wake);
  }

  void WakeConsumer() {
    if (consumer_event_) SetEvent(consumer_event_);
  }

  void AbortWaiters() {
    aborted_.store(true, std::memory_order_release);
    if (consumer_event_) SetEvent(consumer_event_);
    if (producer_event_) SetEvent(producer_event_);
  }

  bool PopPacket(CmdPacketHeader& out_hdr, const uint8_t*& out_payload,
                 const std::atomic<bool>& stop_flag) {
    for (;;) {
      if (stop_flag.load(std::memory_order_acquire) || aborted_.load(std::memory_order_acquire)) {
        return false;
      }
      if (static_cast<int64_t>(cached_write_pos_ - local_read_pos_) <= 0) {
        FlushConsumer();
        cached_write_pos_ = write_pos_.load(std::memory_order_acquire);
        if (static_cast<int64_t>(cached_write_pos_ - local_read_pos_) <= 0) {
          if (stop_flag.load(std::memory_order_acquire)) return false;
          bool got_data = false;
          for (int i = 0; i < 512; ++i) {
            Pause();
            cached_write_pos_ = write_pos_.load(std::memory_order_acquire);
            if (static_cast<int64_t>(cached_write_pos_ - local_read_pos_) > 0) {
              got_data = true;
              break;
            }
            if ((i & 63) == 63 && stop_flag.load(std::memory_order_acquire)) return false;
          }
          if (!got_data) {
            consumer_waiting_.store(1u, std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_seq_cst);
            cached_write_pos_ = write_pos_.load(std::memory_order_acquire);
            if (static_cast<int64_t>(cached_write_pos_ - local_read_pos_) <= 0 &&
                !stop_flag.load(std::memory_order_acquire)) {
              WaitForSingleObject(consumer_event_, 2);
            }
            consumer_waiting_.store(0u, std::memory_order_relaxed);
            continue;
          }
        }
      }
      const uint8_t* slot = buf_.get() + static_cast<size_t>(local_read_pos_ & kMask);
      std::memcpy(&out_hdr, slot, sizeof(out_hdr));
      if (out_hdr.op == CmdOp::kWrapPad) {
        local_read_pos_ += kCapacity - static_cast<size_t>(local_read_pos_ & kMask);
        FlushConsumer();
        continue;
      }
      out_payload = slot + sizeof(CmdPacketHeader);
      return true;
    }
  }

  void AdvancePacket(const CmdPacketHeader& hdr, bool force_flush = false) {
    const uint32_t total =
        Align8(static_cast<uint32_t>(sizeof(CmdPacketHeader)) + hdr.payload_bytes);
    local_read_pos_ += total;
    if (force_flush || (local_read_pos_ - published_read_pos_) >= kConsumeBatchBytes) {
      FlushConsumer();
    }
  }

  void FlushConsumer() {
    if (local_read_pos_ == published_read_pos_) return;
    published_read_pos_ = local_read_pos_;
    read_pos_.store(published_read_pos_, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (producer_waiting_.load(std::memory_order_relaxed) != 0u) {
      SetEvent(producer_event_);
    }
  }

  uint8_t* ReserveUnlocked(CmdOp op, uint32_t payload_bytes) {
    const uint32_t total = Align8(static_cast<uint32_t>(sizeof(CmdPacketHeader)) + payload_bytes);
    if (fast_remaining_ >= total) {
      uint8_t* slot = write_ptr_;
      const CmdPacketHeader hdr{op, static_cast<uint16_t>(payload_bytes)};
      std::memcpy(slot, &hdr, sizeof(hdr));
      return slot + sizeof(CmdPacketHeader);
    }
    return ReserveSlow(op, payload_bytes, total);
  }

  void CommitUnlocked(uint32_t payload_bytes, bool force_flush = false) {
    const uint32_t total = Align8(static_cast<uint32_t>(sizeof(CmdPacketHeader)) + payload_bytes);
    if (!force_flush && fast_remaining_ >= total) {
      write_ptr_ += total;
      pending_write_pos_ += total;
      fast_remaining_ -= total;
      return;
    }
    pending_write_pos_ += total;
    if (force_flush || (pending_write_pos_ - published_write_pos_) >= kPublishBatchBytes) {
      FlushProducerLocked(force_flush);
    }
    UpdateFastBudget();
  }

 private:
  static inline void Pause() {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#endif
  }

  void FlushProducerLocked(bool /*force_wake*/ = false) {
    if (pending_write_pos_ == published_write_pos_) return;
    published_write_pos_ = pending_write_pos_;
    write_pos_.store(published_write_pos_, std::memory_order_release);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (consumer_waiting_.load(std::memory_order_relaxed) != 0u) {
      SetEvent(consumer_event_);
    }
    UpdateFastBudget();
  }

  void UpdateFastBudget() {
    if (!buf_) {
      write_ptr_ = nullptr;
      fast_remaining_ = 0;
      return;
    }
    const size_t off = static_cast<size_t>(pending_write_pos_ & kMask);
    const size_t tail = kCapacity - off;
    const size_t used = static_cast<size_t>(pending_write_pos_ - cached_read_pos_);
    const size_t free_bytes = (used < kCapacity) ? (kCapacity - used) : 0u;
    const size_t unpub = static_cast<size_t>(pending_write_pos_ - published_write_pos_);
    const size_t batch = (unpub < kPublishBatchBytes) ? (kPublishBatchBytes - unpub) : 0u;
    write_ptr_ = buf_.get() + off;
    fast_remaining_ = std::min({tail, free_bytes, batch});
  }

  __declspec(noinline) uint8_t* ReserveSlow(CmdOp op, uint32_t payload_bytes, uint32_t total) {
    const size_t offset = static_cast<size_t>(pending_write_pos_ & kMask);
    const size_t tail_space = kCapacity - offset;
    if (tail_space < total) {
      WaitForSpace(tail_space);
      auto* pad = reinterpret_cast<CmdPacketHeader*>(buf_.get() + offset);
      pad->op = CmdOp::kWrapPad;
      pad->payload_bytes = 0;
      pending_write_pos_ += tail_space;
      FlushProducerLocked(false);
    }
    WaitForSpace(total);
    uint8_t* slot = buf_.get() + static_cast<size_t>(pending_write_pos_ & kMask);
    const CmdPacketHeader hdr{op, static_cast<uint16_t>(payload_bytes)};
    std::memcpy(slot, &hdr, sizeof(hdr));
    return slot + sizeof(CmdPacketHeader);
  }

  __declspec(noinline) void PushSlow(CmdOp op, const void* payload, uint32_t payload_bytes,
                                     bool force_flush) {
    const uint32_t total = Align8(static_cast<uint32_t>(sizeof(CmdPacketHeader)) + payload_bytes);
    uint8_t* dst = ReserveSlow(op, payload_bytes, total);
    if (payload && payload_bytes > 0) {
      std::memcpy(dst, payload, payload_bytes);
    }
    pending_write_pos_ += total;
    if (force_flush || (pending_write_pos_ - published_write_pos_) >= kPublishBatchBytes) {
      FlushProducerLocked(force_flush);
    } else {
      UpdateFastBudget();
    }
  }

  void WaitForSpace(size_t needed) {
    if (aborted_.load(std::memory_order_acquire)) return;
    if ((pending_write_pos_ - cached_read_pos_) + needed <= kCapacity) return;
    FlushProducerLocked(true);
    cached_read_pos_ = read_pos_.load(std::memory_order_acquire);
    if ((pending_write_pos_ - cached_read_pos_) + needed <= kCapacity) return;

    for (int i = 0; i < 2048; ++i) {
      if (aborted_.load(std::memory_order_acquire)) return;
      Pause();
      cached_read_pos_ = read_pos_.load(std::memory_order_acquire);
      if ((pending_write_pos_ - cached_read_pos_) + needed <= kCapacity) return;
    }
    for (;;) {
      if (aborted_.load(std::memory_order_acquire)) return;
      producer_waiting_.store(1u, std::memory_order_relaxed);
      std::atomic_thread_fence(std::memory_order_seq_cst);
      cached_read_pos_ = read_pos_.load(std::memory_order_acquire);
      if ((pending_write_pos_ - cached_read_pos_) + needed <= kCapacity ||
          aborted_.load(std::memory_order_acquire)) {
        producer_waiting_.store(0u, std::memory_order_relaxed);
        return;
      }
      WaitForSingleObject(producer_event_, 5);
      producer_waiting_.store(0u, std::memory_order_relaxed);
    }
  }

  std::unique_ptr<uint8_t[]> buf_;
  HANDLE consumer_event_ = nullptr;
  HANDLE producer_event_ = nullptr;

  alignas(64) std::mutex producer_mutex_;
  uint64_t pending_write_pos_ = 0;
  uint64_t published_write_pos_ = 0;
  uint64_t cached_read_pos_ = 0;
  uint8_t* write_ptr_ = nullptr;
  size_t fast_remaining_ = 0;
  std::atomic<uint64_t> write_pos_{0};
  std::atomic<uint32_t> producer_waiting_{0};

  alignas(64) uint64_t local_read_pos_ = 0;
  uint64_t published_read_pos_ = 0;
  uint64_t cached_write_pos_ = 0;
  std::atomic<uint64_t> read_pos_{0};
  std::atomic<uint32_t> consumer_waiting_{0};
  std::atomic<bool> aborted_{false};
};

// Lightweight command recorder mirroring ID3D12GraphicsCommandList methods.
// Dispatches straight to direct_cmd_ when CD2_NO_RENDER_THREAD=1; otherwise enqueues into ring_.
class ReplayCmdList {
 public:
  void Configure(SpscCmdRing* ring, ID3D12GraphicsCommandList* direct_cmd) {
    ring_ = ring;
    direct_cmd_ = direct_cmd;
  }

  bool is_inline() const { return ring_ == nullptr; }

  void SetGraphicsRootSignature(ID3D12RootSignature* rs) {
    if (!ring_) {
      direct_cmd_->SetGraphicsRootSignature(rs);
      return;
    }
    ring_->Push(CmdOp::kSetGraphicsRootSignature, CmdPtr{rs});
  }

  void SetPipelineState(ID3D12PipelineState* pso) {
    if (!ring_) {
      direct_cmd_->SetPipelineState(pso);
      return;
    }
    ring_->Push(CmdOp::kSetPipelineState, CmdPtr{pso});
  }

  void IASetPrimitiveTopology(D3D12_PRIMITIVE_TOPOLOGY topo) {
    if (!ring_) {
      direct_cmd_->IASetPrimitiveTopology(topo);
      return;
    }
    ring_->Push(CmdOp::kIASetPrimitiveTopology, CmdUint{static_cast<uint32_t>(topo)});
  }

  void OMSetStencilRef(UINT ref) {
    if (!ring_) {
      direct_cmd_->OMSetStencilRef(ref);
      return;
    }
    ring_->Push(CmdOp::kOMSetStencilRef, CmdUint{ref});
  }

  void OMSetBlendFactor(const float rgba[4]) {
    if (!ring_) {
      direct_cmd_->OMSetBlendFactor(rgba);
      return;
    }
    CmdBlendFactor p{};
    std::memcpy(p.rgba, rgba, sizeof(p.rgba));
    ring_->Push(CmdOp::kOMSetBlendFactor, p);
  }

  void OMSetRenderTargets(UINT num_rtvs, const D3D12_CPU_DESCRIPTOR_HANDLE* rtvs,
                          BOOL single_handle, const D3D12_CPU_DESCRIPTOR_HANDLE* dsv) {
    if (!ring_) {
      direct_cmd_->OMSetRenderTargets(num_rtvs, rtvs, single_handle, dsv);
      return;
    }
    CmdOMSetRenderTargets p{};
    p.num_rtvs = std::min<uint32_t>(num_rtvs, 8u);
    if (rtvs && p.num_rtvs > 0) {
      std::memcpy(p.rtvs, rtvs, static_cast<size_t>(p.num_rtvs) * sizeof(D3D12_CPU_DESCRIPTOR_HANDLE));
    }
    if (dsv) {
      p.has_dsv = 1;
      p.dsv = *dsv;
    }
    ring_->Push(CmdOp::kOMSetRenderTargets, p);
  }

  void RSSetViewports(UINT count, const D3D12_VIEWPORT* vps) {
    if (!ring_) {
      direct_cmd_->RSSetViewports(count, vps);
      return;
    }
    if (count == 0 || !vps) return;
    const UINT n = std::min<UINT>(count, 8u);
    const uint32_t bytes =
        static_cast<uint32_t>(sizeof(uint32_t) + n * sizeof(D3D12_VIEWPORT));
    uint8_t* dst = ring_->Reserve(CmdOp::kRSSetViewports, bytes);
    std::memcpy(dst, &n, sizeof(uint32_t));
    std::memcpy(dst + sizeof(uint32_t), vps, n * sizeof(D3D12_VIEWPORT));
    ring_->Commit(bytes);
  }

  void RSSetScissorRects(UINT count, const D3D12_RECT* rects) {
    if (!ring_) {
      direct_cmd_->RSSetScissorRects(count, rects);
      return;
    }
    if (count == 0 || !rects) return;
    const UINT n = std::min<UINT>(count, 8u);
    const uint32_t bytes = static_cast<uint32_t>(sizeof(uint32_t) + n * sizeof(D3D12_RECT));
    uint8_t* dst = ring_->Reserve(CmdOp::kRSSetScissorRects, bytes);
    std::memcpy(dst, &n, sizeof(uint32_t));
    std::memcpy(dst + sizeof(uint32_t), rects, n * sizeof(D3D12_RECT));
    ring_->Commit(bytes);
  }

  void SetGraphicsRootConstantBufferView(UINT slot, D3D12_GPU_VIRTUAL_ADDRESS addr) {
    if (!ring_) {
      direct_cmd_->SetGraphicsRootConstantBufferView(slot, addr);
      return;
    }
    ring_->Push(CmdOp::kSetGraphicsRootConstantBufferView, CmdRootGpuAddr{slot, addr});
  }

  void SetGraphicsRootShaderResourceView(UINT slot, D3D12_GPU_VIRTUAL_ADDRESS addr) {
    if (!ring_) {
      direct_cmd_->SetGraphicsRootShaderResourceView(slot, addr);
      return;
    }
    ring_->Push(CmdOp::kSetGraphicsRootShaderResourceView, CmdRootGpuAddr{slot, addr});
  }

  void SetGraphicsRootDescriptorTable(UINT slot, D3D12_GPU_DESCRIPTOR_HANDLE handle) {
    if (!ring_) {
      direct_cmd_->SetGraphicsRootDescriptorTable(slot, handle);
      return;
    }
    ring_->Push(CmdOp::kSetGraphicsRootDescriptorTable, CmdRootTable{slot, handle});
  }

  void SetGraphicsRoot32BitConstants(UINT slot, UINT num_vals, const void* data, UINT dest_offset) {
    if (!ring_) {
      direct_cmd_->SetGraphicsRoot32BitConstants(slot, num_vals, data, dest_offset);
      return;
    }
    if (num_vals == 0 || !data) return;
    UINT offset = 0;
    const auto* words = static_cast<const uint32_t*>(data);
    while (offset < num_vals) {
      const UINT chunk = std::min<UINT>(num_vals - offset, 32u);
      const uint32_t data_bytes = chunk * sizeof(uint32_t);
      const uint32_t bytes =
          static_cast<uint32_t>(sizeof(CmdRoot32BitConstantsHdr)) + data_bytes;
      uint8_t* dst = ring_->Reserve(CmdOp::kSetGraphicsRoot32BitConstants, bytes);
      CmdRoot32BitConstantsHdr hdr{slot, chunk, dest_offset + offset};
      std::memcpy(dst, &hdr, sizeof(hdr));
      std::memcpy(dst + sizeof(hdr), words + offset, data_bytes);
      ring_->Commit(bytes);
      offset += chunk;
    }
  }

  void IASetVertexBuffers(UINT start_slot, UINT num_views, const D3D12_VERTEX_BUFFER_VIEW* views) {
    if (!ring_) {
      direct_cmd_->IASetVertexBuffers(start_slot, num_views, views);
      return;
    }
    if (num_views == 0 || !views) return;
    UINT offset = 0;
    while (offset < num_views) {
      const UINT chunk = std::min<UINT>(num_views - offset, 8u);
      const uint32_t vbytes = chunk * static_cast<uint32_t>(sizeof(D3D12_VERTEX_BUFFER_VIEW));
      const uint32_t bytes = static_cast<uint32_t>(sizeof(CmdIASetVertexBuffersHdr)) + vbytes;
      uint8_t* dst = ring_->Reserve(CmdOp::kIASetVertexBuffers, bytes);
      CmdIASetVertexBuffersHdr hdr{start_slot + offset, chunk};
      std::memcpy(dst, &hdr, sizeof(hdr));
      std::memcpy(dst + sizeof(hdr), views + offset, vbytes);
      ring_->Commit(bytes);
      offset += chunk;
    }
  }

  void IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW* view) {
    if (!ring_) {
      direct_cmd_->IASetIndexBuffer(view);
      return;
    }
    if (!view) return;
    ring_->Push(CmdOp::kIASetIndexBuffer, CmdIASetIndexBuffer{*view});
  }

  void DrawInstanced(UINT vc, UINT ic, UINT sv, UINT si) {
    if (!ring_) {
      direct_cmd_->DrawInstanced(vc, ic, sv, si);
      return;
    }
    ring_->Push(CmdOp::kDrawInstanced, CmdDrawInstanced{vc, ic, sv, si});
  }

  void DrawIndexedInstanced(UINT ic, UINT inst, UINT si, INT bv, UINT inst_start) {
    if (!ring_) {
      direct_cmd_->DrawIndexedInstanced(ic, inst, si, bv, inst_start);
      return;
    }
    ring_->Push(CmdOp::kDrawIndexedInstanced,
                CmdDrawIndexedInstanced{ic, inst, si, bv, inst_start});
  }

  void ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE rtv, const float rgba[4], UINT num_rects,
                             const D3D12_RECT* rects) {
    if (!ring_) {
      direct_cmd_->ClearRenderTargetView(rtv, rgba, num_rects, rects);
      return;
    }
    CmdClearRtv p{};
    p.rtv = rtv;
    std::memcpy(p.rgba, rgba, sizeof(p.rgba));
    ring_->Push(CmdOp::kClearRenderTargetView, p);
  }

  void ClearDepthStencilView(D3D12_CPU_DESCRIPTOR_HANDLE dsv, D3D12_CLEAR_FLAGS flags, float depth,
                             UINT8 stencil, UINT num_rects, const D3D12_RECT* rects) {
    if (!ring_) {
      direct_cmd_->ClearDepthStencilView(dsv, flags, depth, stencil, num_rects, rects);
      return;
    }
    ring_->Push(CmdOp::kClearDepthStencilView, CmdClearDsv{dsv, flags, depth, stencil});
  }

  void ResourceBarrier(UINT count, const D3D12_RESOURCE_BARRIER* barriers) {
    if (!ring_) {
      direct_cmd_->ResourceBarrier(count, barriers);
      return;
    }
    if (count == 0 || !barriers) return;
    UINT offset = 0;
    while (offset < count) {
      const UINT chunk = std::min<UINT>(count - offset, 8u);
      const uint32_t bbytes = chunk * static_cast<uint32_t>(sizeof(D3D12_RESOURCE_BARRIER));
      const uint32_t bytes = static_cast<uint32_t>(sizeof(uint32_t)) + bbytes;
      uint8_t* dst = ring_->Reserve(CmdOp::kResourceBarrier, bytes);
      std::memcpy(dst, &chunk, sizeof(uint32_t));
      std::memcpy(dst + sizeof(uint32_t), barriers + offset, bbytes);
      ring_->Commit(bytes);
      offset += chunk;
    }
  }

  void CopyTextureRegion(const D3D12_TEXTURE_COPY_LOCATION* dst, UINT dx, UINT dy, UINT dz,
                         const D3D12_TEXTURE_COPY_LOCATION* src, const D3D12_BOX* box) {
    if (!ring_) {
      direct_cmd_->CopyTextureRegion(dst, dx, dy, dz, src, box);
      return;
    }
    CmdCopyTextureRegion p{};
    p.dst = *dst;
    p.dst_x = dx;
    p.dst_y = dy;
    p.dst_z = dz;
    p.src = *src;
    if (box) {
      p.box = *box;
      p.has_box = 1;
    }
    ring_->Push(CmdOp::kCopyTextureRegion, p);
  }

  void CopyResource(ID3D12Resource* dst, ID3D12Resource* src) {
    if (!ring_) {
      direct_cmd_->CopyResource(dst, src);
      return;
    }
    ring_->Push(CmdOp::kCopyResource, CmdCopyResource{dst, src});
  }

 private:
  SpscCmdRing* ring_ = nullptr;
  ID3D12GraphicsCommandList* direct_cmd_ = nullptr;
};

}  // namespace crackdown2::renderer
