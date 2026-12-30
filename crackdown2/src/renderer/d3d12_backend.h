#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <dxgi1_6.h>
#include <windows.h>
#include <wrl/client.h>

#include "renderer/d3d12_cmd_ring.h"

namespace rex {
class IOverlayRenderer;
namespace gpu {
class IGraphicsSystem;
}
namespace ui {
class IUISystem;
}
}  // namespace rex

namespace crackdown2::renderer {

class D3D12ImmediateDrawer;

enum class DisplayMode : uint32_t {
  kFullscreen = 0,
  kBorderless = 1,
  kWindowed = 2,
};

using Microsoft::WRL::ComPtr;

enum class UploadTag : uint8_t {
  kOther = 0,
  kTex,
  kVfStatic,
  kVfDyn,
  kVbStatic,
  kVbDyn,
  kIb,
  kCount,
};

struct UploadAllocation {
  void* cpu_ptr = nullptr;
  D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
  uint32_t offset = 0;
  uint32_t size = 0;
  ID3D12Resource* buffer = nullptr;
};

struct DescriptorHandle {
  D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
  D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
  uint32_t index = UINT32_MAX;
  bool valid() const { return index != UINT32_MAX; }
};

struct MonitorInfo {
  int32_t left = 0;
  int32_t top = 0;
  int32_t right = 0;
  int32_t bottom = 0;
  int32_t work_left = 0;
  int32_t work_top = 0;
  int32_t work_right = 0;
  int32_t work_bottom = 0;
  uint32_t width = 1280;
  uint32_t height = 720;
  uint32_t refresh_hz = 60;
  bool is_primary = false;
  wchar_t device_name[32]{};
};

class D3D12Backend {
 public:
  static constexpr uint32_t kFrameCount = 3;
  static constexpr uint32_t kSrvHeapCapacity = 16384;
  static constexpr uint32_t kSamplerHeapCapacity = 2048;
  static constexpr uint32_t kRtvHeapCapacity = 1024;
  static constexpr uint32_t kDsvHeapCapacity = 256;
  static constexpr uint32_t kUploadRingBytesPerFrame = 256 * 1024 * 1024;  // 256 MB
  static constexpr uint32_t kUiUploadBytesPerFrame = 8 * 1024 * 1024;      // 8 MB reserved for guest UI/cursor
  static constexpr uint32_t kOcclusionQueryCapacity = 4096;
  static constexpr uint32_t kTimestampQueryCapacity = 256;
  static constexpr uint32_t kMaxTimedResolves = 122;

  enum class GpuProfMarkId : uint32_t {
    kAoStart = 2,
    kAoEnd = 3,
    kAaStart = 4,
    kAaEnd = 5,
    kPostCopyStart = 6,
    kPostCopyEnd = 7,
    kPresentBlitStart = 8,
    kPresentBlitEnd = 9,
    kUiStart = 10,
    kAaMvEnd = 11,
  };

  bool gpu_prof_enabled() const { return gpu_prof_enabled_; }
  void GpuProfMark(GpuProfMarkId mark);
  uint32_t GpuProfBeginResolve(uint8_t kind);  // 1=copy, 2=blit, 3=other; UINT32_MAX if disabled/full
  void GpuProfEndResolve(uint32_t idx);
  void GpuProfAddDraw(bool is_shadow, bool is_depth_only, bool is_full_res, bool is_half_res);
  void GpuProfAddBarrierCall(uint32_t count = 1u);
  void GpuProfAddResolveSkipped();
  void GpuProfRecordGuestSwap(uint64_t guest_work_us, uint64_t drain_wait_us,
                              uint64_t guest_pre_draw_us = 0,
                              uint64_t guest_draw_span_us = 0);
  void GpuProfRecordReplayTime(uint64_t replay_us);
  void GpuProfRecordAoAaCpu(uint64_t aoaa_us);

  static D3D12Backend& Instance() {
    if (s_instance_) return *s_instance_;
    return InitInstance();
  }

  bool Initialize(HWND hwnd, uint32_t width, uint32_t height);
  void BeginShutdown();
  void Shutdown();

  void SetUISystem(rex::ui::IUISystem* ui) { ui_system_ = ui; }
  void SetGraphicsSystem(rex::gpu::IGraphicsSystem* gfx) { graphics_system_ = gfx; }
  void SetWindowClosing() { window_closing_.store(true, std::memory_order_release); }
  bool shutting_down() const { return shutting_down_.load(std::memory_order_acquire); }
  bool IsWindowFullscreen() const;
  void SetPendingWindow(HWND hwnd, uint32_t width, uint32_t height);
  bool EnsureInitialized();
  bool IsInitialized() const { return initialized_.load(std::memory_order_acquire); }
  bool device_lost() const { return device_lost_.load(std::memory_order_acquire); }

  void RequestResize(uint32_t width, uint32_t height);
  void SetDisplayMode(DisplayMode mode);
  void RefreshMonitors();
  uint32_t GetMonitorCount() const;
  bool GetMonitorInfo(uint32_t index, MonitorInfo& out) const;
  bool GetTargetMonitorMode(uint32_t& out_w, uint32_t& out_h, uint32_t& out_hz) const;
  void SetTargetMonitor(uint32_t index);
  uint32_t GetTargetMonitor() const;
  void OnWindowFocusGained();
  void SetOverlayRenderer(rex::IOverlayRenderer* renderer) { overlay_renderer_ = renderer; }
  void SetCursorDrawer(D3D12ImmediateDrawer* drawer) { cursor_drawer_ = drawer; }
  void SetPreShutdownCallback(std::function<void()> cb) {
    std::lock_guard<std::mutex> lock(mutex_);
    pre_shutdown_cb_ = std::move(cb);
  }
  void SetGuestHeapFreeCallback(std::function<void(uint32_t)> cb) {
    std::lock_guard<std::mutex> lock(deferred_guest_free_mutex_);
    guest_heap_free_cb_ = std::move(cb);
  }
  void DeferFreeGuestHeap(uint32_t addr);
  using DevPacketHandler = std::function<void(const CmdPacketHeader&, const uint8_t*)>;
  void SetDevPacketHandler(DevPacketHandler fn) {
    dev_packet_handler_ = std::move(fn);
  }
  D3D12ImmediateDrawer* cursor_drawer() const { return cursor_drawer_; }
  HWND hwnd() const { return hwnd_; }

  // Frame lifecycle (called on guest render thread)
  bool BeginFrame();
  void EndFrameAndPresent(bool vsync);
  void WaitForGpuIdle();
  void DrainRenderThread();
  bool render_thread_enabled() const { return render_thread_enabled_; }
  bool phase_b_enabled() const { return phase_b_enabled_; }
  bool IsOnReplayWorker() const;
  SpscCmdRing& cmd_ring() { return cmd_ring_; }

  // Upload ring allocation (256-byte aligned by default)
  UploadAllocation AllocateUpload(uint32_t size, uint32_t alignment = 256,
                                  UploadTag tag = UploadTag::kOther);

  // Hardware occlusion queries (per-frame heap + readback buffer, zero-stall async read)
  uint32_t AllocateOcclusionQuery(uint32_t& out_frame_idx, uint64_t& out_fence);
  ID3D12QueryHeap* current_occ_query_heap() const {
    return frames_[active_frame_slot()].occ_query_heap.Get();
  }
  ID3D12Resource* current_occ_readback() const {
    return frames_[active_frame_slot()].occ_readback.Get();
  }
  bool TryReadOcclusionQuery(uint32_t frame_idx, uint32_t slot, uint64_t fence_val,
                             uint64_t& out_samples) const;

  // Descriptor allocators
  DescriptorHandle AllocateSrv();
  void FreeSrv(uint32_t index);
  DescriptorHandle AllocateSampler();
  DescriptorHandle AllocateRtv();
  DescriptorHandle AllocateDsv();

  // Helpers for texture/buffer upload on active command list
  void TransitionResource(ID3D12Resource* res, D3D12_RESOURCE_STATES before,
                          D3D12_RESOURCE_STATES after);
  void TransitionResources(const D3D12_RESOURCE_BARRIER* barriers, uint32_t count);
  uint32_t upload_ring_bytes() const { return upload_ring_bytes_; }
  uint32_t vendor_id() const { return vendor_id_; }
  uint64_t dedicated_vram_mb() const { return dedicated_vram_mb_; }
  bool is_uma() const { return is_uma_; }
  void TrackFrameResource(ComPtr<ID3D12Resource> res);

  ID3D12Device* device() const { return device_.Get(); }
  ID3D12CommandQueue* queue() const { return queue_.Get(); }
  ID3D12GraphicsCommandList* cmd_list() const { return cmd_list_.Get(); }
  ReplayCmdList* cmd();
  ID3D12RootSignature* xenos_root_signature() const { return xenos_root_sig_.Get(); }
  ID3D12DescriptorHeap* srv_heap() const { return srv_heap_.Get(); }
  ID3D12DescriptorHeap* sampler_heap() const { return sampler_heap_.Get(); }
  D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu_start() const { return srv_gpu_start_; }
  D3D12_GPU_DESCRIPTOR_HANDLE sampler_gpu_start() const { return sampler_gpu_start_; }
  void SetDescriptorHeapsIfChanged();
  void InvalidateDescriptorHeaps();
  void CmdBindBackbufferTarget(uint32_t width, uint32_t height);
  void CmdOMSetBackbufferTarget();
  void CmdClearBackbufferRtv(const float rgba[4]);
  void CmdBeginOcclusionQuery(uint32_t frame_slot, uint32_t query_idx);
  void CmdEndOcclusionQuery(uint32_t frame_slot, uint32_t query_idx);
  void CmdResolveOcclusionQuery(uint32_t frame_slot, uint32_t query_idx);
  void SubmitCallback(std::function<void(ID3D12GraphicsCommandList*)> fn);
  void RecordArenaUpload(ID3D12Resource* dst_arena, uint64_t dst_off,
                         ID3D12Resource* src_upload, uint64_t src_off, uint64_t bytes,
                         bool is_new_copy_dest);
  bool RecordTextureUpload(ID3D12Resource* dst_tex, uint32_t subresource,
                           ID3D12Resource* src_upload, uint64_t src_off, DXGI_FORMAT format,
                           uint32_t width, uint32_t height, uint32_t row_pitch);
  void FinalizeNewTextureUpload(ID3D12Resource* dst_tex);

  ID3D12Resource* current_backbuffer() const { return backbuffers_[backbuffer_index_].Get(); }
  D3D12_CPU_DESCRIPTOR_HANDLE current_backbuffer_rtv() const;
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }
  uint32_t frame_index() const { return frame_index_; }
  uint64_t worker_frame_number() const {
    return worker_frame_number_.load(std::memory_order_acquire);
  }
  uint32_t active_frame_slot() const;
  bool frame_open() const { return IsOnReplayWorker() ? worker_frame_open_ : frame_open_; }
  uint64_t pending_fence_value() const {
    return IsOnReplayWorker() ? worker_pending_fence_val_ : next_fence_value_.load(std::memory_order_relaxed);
  }
  uint64_t last_wait_us() const { return last_wait_us_.load(std::memory_order_relaxed); }
  uint64_t last_present_us() const { return last_present_us_.load(std::memory_order_relaxed); }

  std::mutex& mutex() { return mutex_; }

 private:
  static D3D12Backend& InitInstance();
  static inline D3D12Backend* s_instance_ = nullptr;
  D3D12Backend() = default;
  ~D3D12Backend();

  bool CreateSwapChainResources();
  void ReleaseSwapChainResources();
  bool ResizeSwapChainBuffers(uint32_t width, uint32_t height);
  bool CreateXenosRootSignature();
  void EnsureMonitorsLocked() const;
  bool GetTargetMonitorInfo(MonitorInfo& out, uint32_t target_idx) const;
  void DispatchWindowFullscreenState(DisplayMode desired, uint32_t target_mon, uint64_t gen);
  void EnterDxgiExclusiveFullscreen(uint32_t target_mon);
  void ApplyPendingDisplayMode();
  void ApplyPendingResize();
  void WaitForFrame(uint32_t frame_idx);
  void StartRenderThread();
  void StopRenderThread();
  void RenderThreadMain();
  void ExecutePacket(const CmdPacketHeader& hdr, const uint8_t* payload);
  void WorkerBeginFrame(uint32_t slot);
  void WorkerEndFrameAndPresent(uint32_t slot, uint64_t guest_seq, uint64_t fence_val, bool vsync);
  void WorkerBindBackbufferTarget(uint32_t width, uint32_t height);
  void WorkerSetDescriptorHeapsIfChanged();
  void WorkerRecordArenaUpload(uint32_t slot, ID3D12Resource* dst_arena, uint64_t dst_off,
                               ID3D12Resource* src_upload, uint64_t src_off, uint64_t bytes,
                               bool is_new_copy_dest);
  void WorkerRecordTextureUpload(uint32_t slot, ID3D12Resource* dst_tex, uint32_t subresource,
                                 ID3D12Resource* src_upload, uint64_t src_off, DXGI_FORMAT format,
                                 uint32_t width, uint32_t height, uint32_t row_pitch);
  void WorkerFinalizeNewTextureUpload(ID3D12Resource* dst_tex);
  void WaitForWorkerFrameSeq(uint64_t needed_seq);
  void NotifySyncWaiter();
  bool HasPendingDisplayOrResize() const;

  struct FrameContext {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12CommandAllocator> upload_allocator;
    ComPtr<ID3D12Resource> upload_buffer;
    uint8_t* upload_cpu_ptr = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS upload_gpu_base = 0;
    uint32_t upload_offset = 0;
    uint32_t ui_upload_offset = 0;
    ComPtr<ID3D12Resource> pooled_overflow_buffer;
    uint8_t* pooled_overflow_cpu_ptr = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS pooled_overflow_gpu_base = 0;
    uint32_t pooled_overflow_capacity = 0;
    uint32_t pooled_overflow_idle_frames = 0;
    ID3D12Resource* overflow_buffer = nullptr;  // owned by pooled_overflow_buffer or transient_resources
    uint8_t* overflow_cpu_ptr = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS overflow_gpu_base = 0;
    uint32_t overflow_offset = 0;
    uint32_t overflow_capacity = 0;
    uint64_t fence_value = 0;
    ComPtr<ID3D12QueryHeap> occ_query_heap;
    ComPtr<ID3D12Resource> occ_readback;
    const uint64_t* occ_cpu_ptr = nullptr;
    uint32_t occ_cursor = 0;
    ComPtr<ID3D12QueryHeap> ts_query_heap;
    ComPtr<ID3D12Resource> ts_readback;
    const uint64_t* ts_cpu_ptr = nullptr;
    uint32_t ts_used_mask = 0;
    uint32_t ts_resolve_count = 0;
    std::array<uint8_t, kMaxTimedResolves> ts_resolve_kind{};
    bool ts_has_pending = false;
    uint32_t prof_draws = 0;
    uint32_t prof_shadow_draws = 0;
    uint32_t prof_depth_draws = 0;
    uint32_t prof_full_draws = 0;
    uint32_t prof_half_draws = 0;
    uint32_t prof_res_copy = 0;
    uint32_t prof_res_blit = 0;
    uint32_t prof_res_other = 0;
    uint32_t prof_res_skip = 0;
    uint32_t prof_barrier_calls = 0;
    uint32_t prof_barriers = 0;
    uint64_t prof_replay_us = 0;
    uint64_t prof_pop_wait_us = 0;
    uint64_t prof_aoaa_cpu_us = 0;
    uint64_t prof_e2p_cpu_us = 0;
    uint64_t prof_sync_lag_us = 0;
    uint64_t prof_worker_frame_start_ns = 0;
    std::vector<ComPtr<ID3D12Resource>> transient_resources;
    std::vector<uint32_t> deferred_free_srvs;
    std::vector<uint32_t> deferred_free_guest_addrs;
    std::array<uint64_t, static_cast<size_t>(UploadTag::kCount)> upload_bytes{};
    std::array<uint32_t, static_cast<size_t>(UploadTag::kCount)> upload_calls{};
  };

  std::mutex mutex_;
  std::atomic<bool> initialized_{false};
  std::atomic<bool> shutting_down_{false};
  std::atomic<bool> window_closing_{false};
  std::atomic<bool> device_lost_{false};
  rex::ui::IUISystem* ui_system_ = nullptr;
  rex::gpu::IGraphicsSystem* graphics_system_ = nullptr;
  HWND hwnd_ = nullptr;
  uint32_t width_ = 1280;
  uint32_t height_ = 720;
  bool allow_tearing_ = false;
  std::atomic<uint32_t> pending_width_{0};
  std::atomic<uint32_t> pending_height_{0};
  mutable std::mutex monitors_mutex_;
  mutable std::vector<MonitorInfo> monitors_;
  std::atomic<uint32_t> desired_monitor_index_{0};
  uint32_t applied_monitor_index_ = 0;
  std::atomic<uint32_t> desired_display_mode_{static_cast<uint32_t>(DisplayMode::kWindowed)};
  std::atomic<uint64_t> display_mode_request_gen_{0};
  std::atomic<uint64_t> ui_window_applied_gen_{0};
  std::atomic<bool> reenter_fullscreen_requested_{false};
  std::atomic<bool> verify_fullscreen_state_{false};
  uint64_t ui_dispatched_gen_ = 0;
  uint64_t applied_display_mode_gen_ = 0;
  DisplayMode applied_display_mode_ = DisplayMode::kWindowed;
  bool dxgi_exclusive_active_ = false;
  rex::IOverlayRenderer* overlay_renderer_ = nullptr;
  D3D12ImmediateDrawer* cursor_drawer_ = nullptr;
  std::function<void()> pre_shutdown_cb_;

  ComPtr<IDXGIFactory4> factory_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue> info_queue_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<IDXGISwapChain3> swapchain_;
  ComPtr<ID3D12GraphicsCommandList> cmd_list_;
  ComPtr<ID3D12GraphicsCommandList> upload_cmd_list_;
  bool upload_cmd_open_ = false;
  std::vector<ID3D12Resource*> upload_dirty_arenas_;
  std::vector<ID3D12Resource*> upload_dirty_textures_;
  std::vector<D3D12_RESOURCE_BARRIER> upload_barriers_;
  ComPtr<ID3D12RootSignature> xenos_root_sig_;

  ComPtr<ID3D12Fence> fence_;
  HANDLE fence_event_ = nullptr;
  std::atomic<uint64_t> next_fence_value_{1};
  uint64_t worker_pending_fence_val_ = 1;
  mutable std::atomic<uint64_t> last_completed_fence_{0};
  uint64_t GetCompletedFenceValue(uint64_t min_needed) const;

  std::atomic<uint64_t> last_wait_us_{0};
  std::atomic<uint64_t> last_present_us_{0};
  bool gpu_prof_enabled_ = false;
  uint64_t ts_freq_ = 0;
  uint64_t prof_frames_ = 0;
  double prof_gpu_total_ms_ = 0.0;
  double prof_gpu_total_max_ms_ = 0.0;
  double prof_gpu_ao_ms_ = 0.0;
  double prof_gpu_aa_ms_ = 0.0;
  double prof_gpu_aa_mv_ms_ = 0.0;
  double prof_gpu_post_copy_ms_ = 0.0;
  double prof_gpu_res_copy_ms_ = 0.0;
  double prof_gpu_res_blit_ms_ = 0.0;
  double prof_gpu_res_other_ms_ = 0.0;
  double prof_gpu_blit_ms_ = 0.0;
  double prof_gpu_ui_ms_ = 0.0;
  double prof_guest_ms_ = 0.0;
  double prof_guest_pre_ms_ = 0.0;
  double prof_guest_draw_ms_ = 0.0;
  double prof_drain_ms_ = 0.0;
  double prof_wait_ms_ = 0.0;
  double prof_present_ms_ = 0.0;
  double prof_replay_ms_ = 0.0;
  double prof_pop_wait_ms_ = 0.0;
  double prof_aoaa_cpu_ms_ = 0.0;
  double prof_e2p_cpu_ms_ = 0.0;
  double prof_sync_lag_ms_ = 0.0;
  uint64_t prof_sum_draws_ = 0;
  uint64_t prof_sum_shadow_ = 0;
  uint64_t prof_sum_depth_ = 0;
  uint64_t prof_sum_full_ = 0;
  uint64_t prof_sum_half_ = 0;
  uint64_t prof_sum_res_copy_ = 0;
  uint64_t prof_sum_res_blit_ = 0;
  uint64_t prof_sum_res_other_ = 0;
  uint64_t prof_sum_res_skip_ = 0;
  uint64_t prof_sum_bar_calls_ = 0;
  uint64_t prof_sum_bars_ = 0;
  std::array<FrameContext, kFrameCount> frames_{};
  std::array<ComPtr<ID3D12Resource>, kFrameCount> backbuffers_{};
  uint32_t frame_index_ = 0;
  std::atomic<uint64_t> worker_frame_number_{0};
  uint32_t backbuffer_index_ = 0;
  bool frame_open_ = false;
  bool bound_heaps_valid_ = false;
  bool worker_frame_open_ = false;
  uint32_t worker_frame_slot_ = 0;
  uint32_t worker_backbuffer_index_ = 0;

  // Decoupled D3D12 command replay worker (Tier 3 Phase A/B; toggles: CD2_NO_RENDER_THREAD=1, CD2_NO_PHASE_B=1).
  bool render_thread_enabled_ = false;
  bool phase_b_enabled_ = false;
  std::atomic<bool> worker_running_{false};
  std::atomic<bool> worker_stop_{false};
  std::thread worker_thread_;
  SpscCmdRing cmd_ring_;
  ReplayCmdList cmd_recorder_;
  ReplayCmdList worker_cmd_recorder_;
  DevPacketHandler dev_packet_handler_;
  HANDLE sync_event_ = nullptr;
  std::atomic<uint32_t> sync_waiting_{0};
  uint64_t guest_frame_seq_ = 0;
  std::array<uint64_t, kFrameCount> slot_last_guest_seq_{};
  std::atomic<uint64_t> worker_done_frame_seq_{0};
  uint64_t guest_sync_seq_ = 0;
  std::atomic<uint64_t> worker_done_sync_seq_{0};
  std::vector<ComPtr<ID3D12Resource>> pending_transient_resources_;
  std::vector<uint32_t> pending_free_srvs_;
  std::mutex pending_res_mutex_;
  std::mutex upload_overflow_mutex_;
  std::mutex deferred_guest_free_mutex_;
  std::vector<uint32_t> pending_free_guest_addrs_;
  std::function<void(uint32_t)> guest_heap_free_cb_;
  std::mutex cb_mutex_;
  std::deque<std::function<void(ID3D12GraphicsCommandList*)>> cb_queue_;

  // Descriptor heaps
  ComPtr<ID3D12DescriptorHeap> srv_heap_;
  ComPtr<ID3D12DescriptorHeap> sampler_heap_;
  ComPtr<ID3D12DescriptorHeap> rtv_heap_;
  ComPtr<ID3D12DescriptorHeap> dsv_heap_;
  uint32_t srv_stride_ = 0;
  uint32_t sampler_stride_ = 0;
  uint32_t rtv_stride_ = 0;
  uint32_t dsv_stride_ = 0;
  D3D12_CPU_DESCRIPTOR_HANDLE srv_cpu_start_{};
  D3D12_CPU_DESCRIPTOR_HANDLE sampler_cpu_start_{};
  D3D12_CPU_DESCRIPTOR_HANDLE rtv_cpu_start_{};
  D3D12_CPU_DESCRIPTOR_HANDLE dsv_cpu_start_{};
  D3D12_GPU_DESCRIPTOR_HANDLE srv_gpu_start_{};
  D3D12_GPU_DESCRIPTOR_HANDLE sampler_gpu_start_{};

  uint32_t next_srv_index_ = 0;
  std::vector<uint32_t> free_srv_indices_;
  uint32_t next_sampler_index_ = 0;
  uint32_t next_rtv_index_ = kFrameCount;  // 0..kFrameCount-1 reserved for backbuffers
  uint32_t next_dsv_index_ = 0;

  // Adapter capabilities & VRAM-aware sizing
  uint32_t vendor_id_ = 0;
  uint32_t device_id_ = 0;
  uint64_t dedicated_vram_mb_ = 0;
  uint32_t binding_tier_ = 0;
  uint32_t shader_model_ = 0;
  bool is_uma_ = false;
  bool is_cache_coherent_uma_ = false;
  uint32_t upload_ring_bytes_ = kUploadRingBytesPerFrame;
};

}  // namespace crackdown2::renderer
