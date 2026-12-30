#include "renderer/d3d12_backend.h"
#include "renderer/d3d12_immediate_drawer.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>

#include "cd2_log.h"
#include <rex/gpu/graphics_system.h>
#include <rex/overlay_renderer.h>
#include <rex/ui/ui_system.h>

namespace crackdown2::renderer {

namespace {
bool NoRenderThreadEnv() {
#if defined(_WIN32)
  char* val = nullptr;
  size_t len = 0;
  bool off = false;
  if (_dupenv_s(&val, &len, "CD2_NO_RENDER_THREAD") == 0 && val) {
    off = (val[0] == '1');
    std::free(val);
  }
  return off;
#else
  const char* val = std::getenv("CD2_NO_RENDER_THREAD");
  return val && val[0] == '1';
#endif
}

bool NoPhaseBEnv() {
#if defined(_WIN32)
  char* val = nullptr;
  size_t len = 0;
  bool off = false;
  if (_dupenv_s(&val, &len, "CD2_NO_PHASE_B") == 0 && val) {
    off = (val[0] == '1');
    std::free(val);
  }
  return off;
#else
  const char* val = std::getenv("CD2_NO_PHASE_B");
  return val && val[0] == '1';
#endif
}

bool GpuProfEnvEnabled() {
#if defined(_WIN32)
  char* val = nullptr;
  size_t len = 0;
  bool on = false;
  if (_dupenv_s(&val, &len, "CD2_GPU_PROF") == 0 && val) {
    on = (val[0] == '1');
    std::free(val);
  }
  return on;
#else
  const char* val = std::getenv("CD2_GPU_PROF");
  return val && val[0] == '1';
#endif
}

thread_local bool t_is_replay_worker = false;
}  // namespace

bool D3D12Backend::IsOnReplayWorker() const { return t_is_replay_worker; }

uint32_t D3D12Backend::active_frame_slot() const {
  return (t_is_replay_worker && render_thread_enabled_) ? worker_frame_slot_ : frame_index_;
}

ReplayCmdList* D3D12Backend::cmd() {
  return (t_is_replay_worker || !render_thread_enabled_) ? &worker_cmd_recorder_ : &cmd_recorder_;
}

void D3D12Backend::DeferFreeGuestHeap(uint32_t addr) {
  if (!addr) return;
  if (shutting_down_.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(deferred_guest_free_mutex_);
  pending_free_guest_addrs_.push_back(addr);
}

D3D12Backend& D3D12Backend::InitInstance() {
  static D3D12Backend instance;
  s_instance_ = &instance;
  return instance;
}

D3D12Backend::~D3D12Backend() { Shutdown(); }

void D3D12Backend::SetPendingWindow(HWND hwnd, uint32_t width, uint32_t height) {
  std::lock_guard<std::mutex> lock(mutex_);
  hwnd_ = hwnd;
  if (width > 0) width_ = width;
  if (height > 0) height_ = height;
  RefreshMonitors();
}

bool D3D12Backend::IsWindowFullscreen() const {
  return ui_system_ && ui_system_->GetSettings().fullscreen.Get();
}

bool D3D12Backend::EnsureInitialized() {
  if (shutting_down_.load(std::memory_order_acquire)) return false;
  if (initialized_.load(std::memory_order_acquire)) return true;
  HWND hwnd = nullptr;
  uint32_t w = 1280, h = 720;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    hwnd = hwnd_;
    w = width_;
    h = height_;
  }
  if (!hwnd) return false;
  return Initialize(hwnd, w, h);
}

bool D3D12Backend::Initialize(HWND hwnd, uint32_t width, uint32_t height) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (initialized_.load(std::memory_order_acquire)) return true;

  hwnd_ = hwnd;
  width_ = std::max(width, 1u);
  height_ = std::max(height, 1u);
  if (hwnd_) {
    RECT rc{};
    if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
      width_ = static_cast<uint32_t>(rc.right - rc.left);
      height_ = static_cast<uint32_t>(rc.bottom - rc.top);
    }
  }

  HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_));
  if (FAILED(hr)) {
    REXLOG_ERROR("D3D12Backend: CreateDXGIFactory2 failed: 0x{:08X}", static_cast<uint32_t>(hr));
    return false;
  }

  // Opt-in D3D12 debug layer via CD2_D3D12_DEBUG=1 (off by default for full 60 FPS).
  bool enable_debug = false;
#if defined(_WIN32)
  {
    char* dbg = nullptr;
    size_t dbg_len = 0;
    if (_dupenv_s(&dbg, &dbg_len, "CD2_D3D12_DEBUG") == 0 && dbg) {
      enable_debug = (dbg[0] == '1');
      std::free(dbg);
    }
  }
#else
  if (const char* dbg = std::getenv("CD2_D3D12_DEBUG"); dbg && dbg[0] == '1') {
    enable_debug = true;
  }
#endif
  if (enable_debug) {
    ComPtr<ID3D12Debug> debug_ctrl;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug_ctrl)))) {
      debug_ctrl->EnableDebugLayer();
      REXLOG_INFO("D3D12Backend: debug layer enabled");
    }
  }
  // DRED (Device Removed Extended Data) auto-breadcrumbs & page-fault reporting add
  // per-command CPU/GPU overhead on some drivers; default OFF and allow opt-in via
  // CD2_DRED=1 when diagnosing a GPU hang/fault (CD2_NO_DRED=1 overrides to off).
  bool enable_dred = false;
#if defined(_WIN32)
  {
    char* dred_env = nullptr;
    size_t dred_len = 0;
    if (_dupenv_s(&dred_env, &dred_len, "CD2_DRED") == 0 && dred_env) {
      enable_dred = (dred_env[0] == '1');
      std::free(dred_env);
    }
    char* nodred = nullptr;
    size_t nodred_len = 0;
    if (_dupenv_s(&nodred, &nodred_len, "CD2_NO_DRED") == 0 && nodred) {
      if (nodred[0] == '1') enable_dred = false;
      std::free(nodred);
    }
  }
#else
  if (const char* dred_env = std::getenv("CD2_DRED"); dred_env && dred_env[0] == '1') {
    enable_dred = true;
  }
  if (const char* nodred = std::getenv("CD2_NO_DRED"); nodred && nodred[0] == '1') {
    enable_dred = false;
  }
#endif
  if (enable_dred) {
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred_settings;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dred_settings)))) {
      dred_settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      REXLOG_INFO("D3D12Backend: DRED enabled via CD2_DRED=1");
    }
  }

  // Prefer high-performance discrete GPU (Optimus laptops: pick GTX 965M over Intel iGPU).
  ComPtr<IDXGIAdapter1> adapter;
  DXGI_ADAPTER_DESC1 chosen_desc{};
  const char* chosen_fl = "11_0";
  auto try_create_device = [&](IDXGIAdapter1* cand, const DXGI_ADAPTER_DESC1& desc) -> bool {
    if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) return false;
    if (SUCCEEDED(D3D12CreateDevice(cand, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)))) {
      chosen_desc = desc;
      chosen_fl = "12_0";
      return true;
    }
    if (SUCCEEDED(D3D12CreateDevice(cand, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) {
      chosen_desc = desc;
      chosen_fl = "11_0";
      return true;
    }
    return false;
  };
  ComPtr<IDXGIFactory6> factory6;
  if (SUCCEEDED(factory_.As(&factory6))) {
    for (UINT i = 0;
         factory6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                              IID_PPV_ARGS(&adapter)) != DXGI_ERROR_NOT_FOUND;
         ++i) {
      DXGI_ADAPTER_DESC1 desc{};
      adapter->GetDesc1(&desc);
      if (try_create_device(adapter.Get(), desc)) break;
      adapter.Reset();
    }
  }
  if (!device_) {
    // Fallback: pick hardware adapter with the largest dedicated VRAM.
    struct CandAdapter {
      ComPtr<IDXGIAdapter1> ptr;
      DXGI_ADAPTER_DESC1 desc{};
    };
    std::vector<CandAdapter> cands;
    for (UINT i = 0; factory_->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
      DXGI_ADAPTER_DESC1 desc{};
      adapter->GetDesc1(&desc);
      if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
        cands.push_back({adapter, desc});
      }
      adapter.Reset();
    }
    std::stable_sort(cands.begin(), cands.end(), [](const CandAdapter& a, const CandAdapter& b) {
      return a.desc.DedicatedVideoMemory > b.desc.DedicatedVideoMemory;
    });
    for (auto& c : cands) {
      if (try_create_device(c.ptr.Get(), c.desc)) {
        adapter = c.ptr;
        break;
      }
    }
  }
  if (!device_) {
    hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_));
    if (FAILED(hr)) {
      REXLOG_ERROR("D3D12Backend: D3D12CreateDevice failed: 0x{:08X}", static_cast<uint32_t>(hr));
      return false;
    }
  }
  vendor_id_ = chosen_desc.VendorId;
  device_id_ = chosen_desc.DeviceId;
  dedicated_vram_mb_ = static_cast<uint64_t>(chosen_desc.DedicatedVideoMemory / (1024ull * 1024ull));
  {
    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_0};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm)))) {
      shader_model_ = static_cast<uint32_t>(sm.HighestShaderModel);
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS opts{};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &opts, sizeof(opts)))) {
      binding_tier_ = static_cast<uint32_t>(opts.ResourceBindingTier);
    }
    D3D12_FEATURE_DATA_ARCHITECTURE1 arch{};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE1, &arch, sizeof(arch)))) {
      is_uma_ = arch.UMA != FALSE;
      is_cache_coherent_uma_ = arch.CacheCoherentUMA != FALSE;
    }
  }
  // VRAM-aware primary upload ring sizing (override via CD2_UPLOAD_RING_MB).
  if (dedicated_vram_mb_ > 0 && dedicated_vram_mb_ <= 4096ull) {
    upload_ring_bytes_ = 64u * 1024u * 1024u;
  } else if (dedicated_vram_mb_ > 0 && dedicated_vram_mb_ <= 6144ull) {
    upload_ring_bytes_ = 128u * 1024u * 1024u;
  } else {
    upload_ring_bytes_ = kUploadRingBytesPerFrame;
  }
  {
    uint32_t override_mb = 0;
#if defined(_WIN32)
    char* val = nullptr;
    size_t len = 0;
    if (_dupenv_s(&val, &len, "CD2_UPLOAD_RING_MB") == 0 && val) {
      if (val[0] != '\0') override_mb = static_cast<uint32_t>(std::strtoul(val, nullptr, 10));
      std::free(val);
    }
#else
    if (const char* val = std::getenv("CD2_UPLOAD_RING_MB"); val && val[0] != '\0') {
      override_mb = static_cast<uint32_t>(std::strtoul(val, nullptr, 10));
    }
#endif
    if (override_mb > 0u) {
      override_mb = std::clamp<uint32_t>(override_mb, 32u, 512u);
      upload_ring_bytes_ = override_mb * 1024u * 1024u;
    }
  }
  {
    char gpu_name[128]{};
    WideCharToMultiByte(CP_UTF8, 0, chosen_desc.Description, -1, gpu_name, sizeof(gpu_name) - 1,
                        nullptr, nullptr);
    REXLOG_INFO(
        "D3D12Backend: adapter='{}' vid=0x{:04X} did=0x{:04X} vram={}MB fl={} sm=0x{:X} "
        "tier={} uma={}/{} upload_ring={}MB dred={}",
        gpu_name[0] ? gpu_name : "default", vendor_id_, device_id_, dedicated_vram_mb_, chosen_fl,
        shader_model_, binding_tier_, is_uma_ ? 1 : 0, is_cache_coherent_uma_ ? 1 : 0,
        upload_ring_bytes_ / (1024u * 1024u), enable_dred ? 1 : 0);
    if (shader_model_ != 0u && shader_model_ < static_cast<uint32_t>(D3D_SHADER_MODEL_6_0)) {
      REXLOG_WARN("D3D12Backend: adapter reports highest SM 0x{:X} (< 6.0); update GPU driver!",
                  shader_model_);
    }
  }
  device_.As(&info_queue_);

  D3D12_COMMAND_QUEUE_DESC qdesc{};
  qdesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  qdesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
  hr = device_->CreateCommandQueue(&qdesc, IID_PPV_ARGS(&queue_));
  if (FAILED(hr)) {
    REXLOG_ERROR("D3D12Backend: CreateCommandQueue failed: 0x{:08X}", static_cast<uint32_t>(hr));
    return false;
  }
  gpu_prof_enabled_ = GpuProfEnvEnabled();
  if (gpu_prof_enabled_) {
    if (FAILED(queue_->GetTimestampFrequency(&ts_freq_)) || ts_freq_ == 0) {
      ts_freq_ = 0;
      gpu_prof_enabled_ = false;
    }
  }

  // Create descriptor heaps
  auto create_heap = [&](D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool shader_visible,
                         ComPtr<ID3D12DescriptorHeap>& out, uint32_t& stride) -> bool {
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = type;
    hd.NumDescriptors = count;
    hd.Flags = shader_visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&out)))) return false;
    stride = device_->GetDescriptorHandleIncrementSize(type);
    return true;
  };

  if (!create_heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kSrvHeapCapacity, true, srv_heap_, srv_stride_) ||
      !create_heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, kSamplerHeapCapacity, true, sampler_heap_, sampler_stride_) ||
      !create_heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kRtvHeapCapacity, false, rtv_heap_, rtv_stride_) ||
      !create_heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kDsvHeapCapacity, false, dsv_heap_, dsv_stride_)) {
    REXLOG_ERROR("D3D12Backend: failed to create descriptor heaps");
    return false;
  }
  srv_cpu_start_ = srv_heap_->GetCPUDescriptorHandleForHeapStart();
  srv_gpu_start_ = srv_heap_->GetGPUDescriptorHandleForHeapStart();
  sampler_cpu_start_ = sampler_heap_->GetCPUDescriptorHandleForHeapStart();
  sampler_gpu_start_ = sampler_heap_->GetGPUDescriptorHandleForHeapStart();
  rtv_cpu_start_ = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
  dsv_cpu_start_ = dsv_heap_->GetCPUDescriptorHandleForHeapStart();

  // Create swapchain
  DXGI_SWAP_CHAIN_DESC1 scd{};
  scd.Width = width_;
  scd.Height = height_;
  scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  scd.SampleDesc.Count = 1;
  scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  scd.BufferCount = kFrameCount;
  scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  scd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;

  allow_tearing_ = true;
  ComPtr<IDXGISwapChain1> sc1;
  hr = factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd_, &scd, nullptr, nullptr, &sc1);
  if (FAILED(hr)) {
    allow_tearing_ = false;
    scd.Flags = 0;
    hr = factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd_, &scd, nullptr, nullptr, &sc1);
    if (FAILED(hr)) {
      REXLOG_ERROR("D3D12Backend: CreateSwapChainForHwnd failed: 0x{:08X}", static_cast<uint32_t>(hr));
      return false;
    }
  }
  factory_->MakeWindowAssociation(hwnd_, DXGI_MWA_NO_ALT_ENTER);
  sc1.As(&swapchain_);
  backbuffer_index_ = swapchain_->GetCurrentBackBufferIndex();

  if (!CreateSwapChainResources()) return false;

  // Frame allocators & upload rings
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frames_[i].allocator));
    if (FAILED(hr)) return false;
    hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&frames_[i].upload_allocator));
    if (FAILED(hr)) return false;

    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = upload_ring_bytes_;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                          nullptr, IID_PPV_ARGS(&frames_[i].upload_buffer));
    if (FAILED(hr) && i == 0u) {
      while (FAILED(hr) && upload_ring_bytes_ > 32u * 1024u * 1024u) {
        upload_ring_bytes_ /= 2u;
        rd.Width = upload_ring_bytes_;
        REXLOG_WARN("D3D12Backend: retrying upload ring allocation at {} MB",
                    upload_ring_bytes_ / (1024u * 1024u));
        hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                              D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                              IID_PPV_ARGS(&frames_[i].upload_buffer));
      }
    }
    if (FAILED(hr)) return false;

    D3D12_RANGE read_range{0, 0};
    hr = frames_[i].upload_buffer->Map(0, &read_range, reinterpret_cast<void**>(&frames_[i].upload_cpu_ptr));
    if (FAILED(hr)) return false;
    frames_[i].upload_gpu_base = frames_[i].upload_buffer->GetGPUVirtualAddress();

    D3D12_QUERY_HEAP_DESC qhd{};
    qhd.Type = D3D12_QUERY_HEAP_TYPE_OCCLUSION;
    qhd.Count = kOcclusionQueryCapacity;
    if (SUCCEEDED(device_->CreateQueryHeap(&qhd, IID_PPV_ARGS(&frames_[i].occ_query_heap)))) {
      D3D12_HEAP_PROPERTIES rhp{};
      rhp.Type = D3D12_HEAP_TYPE_READBACK;
      D3D12_RESOURCE_DESC rrd{};
      rrd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      rrd.Width = static_cast<UINT64>(kOcclusionQueryCapacity) * sizeof(uint64_t);
      rrd.Height = 1;
      rrd.DepthOrArraySize = 1;
      rrd.MipLevels = 1;
      rrd.SampleDesc.Count = 1;
      rrd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      if (SUCCEEDED(device_->CreateCommittedResource(&rhp, D3D12_HEAP_FLAG_NONE, &rrd,
                                                     D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                     IID_PPV_ARGS(&frames_[i].occ_readback)))) {
        void* mapped = nullptr;
        if (SUCCEEDED(frames_[i].occ_readback->Map(0, nullptr, &mapped))) {
          frames_[i].occ_cpu_ptr = static_cast<const uint64_t*>(mapped);
        }
      }
    }

    if (gpu_prof_enabled_) {
      D3D12_QUERY_HEAP_DESC thd{};
      thd.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
      thd.Count = kTimestampQueryCapacity;
      if (SUCCEEDED(device_->CreateQueryHeap(&thd, IID_PPV_ARGS(&frames_[i].ts_query_heap)))) {
        D3D12_HEAP_PROPERTIES rhp{};
        rhp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rrd{};
        rrd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rrd.Width = static_cast<UINT64>(kTimestampQueryCapacity) * sizeof(uint64_t);
        rrd.Height = 1;
        rrd.DepthOrArraySize = 1;
        rrd.MipLevels = 1;
        rrd.SampleDesc.Count = 1;
        rrd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (SUCCEEDED(device_->CreateCommittedResource(&rhp, D3D12_HEAP_FLAG_NONE, &rrd,
                                                       D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                       IID_PPV_ARGS(&frames_[i].ts_readback)))) {
          void* mapped = nullptr;
          if (SUCCEEDED(frames_[i].ts_readback->Map(0, nullptr, &mapped))) {
            frames_[i].ts_cpu_ptr = static_cast<const uint64_t*>(mapped);
          }
        }
      }
    }
  }

  hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames_[0].allocator.Get(), nullptr,
                                  IID_PPV_ARGS(&cmd_list_));
  if (FAILED(hr)) return false;
  cmd_list_->Close();
  hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames_[0].upload_allocator.Get(), nullptr,
                                  IID_PPV_ARGS(&upload_cmd_list_));
  if (FAILED(hr)) return false;
  upload_cmd_list_->Close();

  hr = device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
  if (FAILED(hr)) return false;
  fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  if (!CreateXenosRootSignature()) return false;

  worker_cmd_recorder_.Configure(nullptr, cmd_list_.Get());
  render_thread_enabled_ = !NoRenderThreadEnv();
  if (render_thread_enabled_) {
    if (cmd_ring_.Init()) {
      sync_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
      if (sync_event_) {
        phase_b_enabled_ = !NoPhaseBEnv();
        cmd_recorder_.Configure(&cmd_ring_, nullptr);
        StartRenderThread();
      } else {
        cmd_ring_.Destroy();
        render_thread_enabled_ = false;
      }
    } else {
      render_thread_enabled_ = false;
    }
  }
  if (!render_thread_enabled_) {
    phase_b_enabled_ = false;
    cmd_recorder_.Configure(nullptr, cmd_list_.Get());
  }

  initialized_.store(true, std::memory_order_release);
  REXLOG_INFO(
      "D3D12Backend: initialized native D3D12 renderer ({}x{}, replay_thread={}, phase_b={})",
      width_, height_, render_thread_enabled_ ? "ON" : "OFF", phase_b_enabled_ ? "ON" : "OFF");
  return true;
}

void D3D12Backend::Shutdown() {
  const auto shutdown_t0 = std::chrono::steady_clock::now();
  shutting_down_.store(true, std::memory_order_release);
  std::function<void()> pre_cb;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    pre_cb = std::move(pre_shutdown_cb_);
  }
  if (pre_cb) pre_cb();
  const auto rt_t0 = std::chrono::steady_clock::now();
  StopRenderThread();
  const auto rt_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - rt_t0)
                         .count();
  std::lock_guard<std::mutex> lock(mutex_);
  if (!initialized_.exchange(false, std::memory_order_acq_rel)) return;
  cmd_recorder_.Configure(nullptr, nullptr);
  worker_cmd_recorder_.Configure(nullptr, nullptr);
  {
    std::lock_guard<std::mutex> plock(pending_res_mutex_);
    pending_transient_resources_.clear();
    pending_free_srvs_.clear();
  }
  {
    std::lock_guard<std::mutex> flock(deferred_guest_free_mutex_);
    pending_free_guest_addrs_.clear();
  }
  {
    std::lock_guard<std::mutex> cblock(cb_mutex_);
    cb_queue_.clear();
  }
  if (sync_event_) {
    CloseHandle(sync_event_);
    sync_event_ = nullptr;
  }
  cmd_ring_.Destroy();

  const auto gpu_t0 = std::chrono::steady_clock::now();
  if (queue_ && fence_ && fence_event_) {
    const uint64_t val = next_fence_value_++;
    queue_->Signal(fence_.Get(), val);
    if (fence_->GetCompletedValue() < val) {
      fence_->SetEventOnCompletion(val, fence_event_);
      const DWORD wr = WaitForSingleObject(fence_event_, 5000);
      if (wr == WAIT_TIMEOUT) {
        REXLOG_WARN("D3D12Backend: shutdown GPU idle wait timed out after 5000ms (completed={} target={})",
                    fence_->GetCompletedValue(), val);
      }
    }
  }
  const auto gpu_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - gpu_t0)
                          .count();

  // Exit DXGI exclusive fullscreen cleanly while HWND is still valid and GPU is idle.
  const auto fs_t0 = std::chrono::steady_clock::now();
  if (swapchain_) {
    BOOL is_fs = FALSE;
    if (dxgi_exclusive_active_ ||
        (SUCCEEDED(swapchain_->GetFullscreenState(&is_fs, nullptr)) && is_fs)) {
      const HRESULT fs_hr = swapchain_->SetFullscreenState(FALSE, nullptr);
      if (FAILED(fs_hr)) {
        REXLOG_WARN("D3D12Backend: SetFullscreenState(FALSE) failed 0x{:08X}",
                    static_cast<uint32_t>(fs_hr));
      }
    }
    dxgi_exclusive_active_ = false;
  }
  const auto fs_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::steady_clock::now() - fs_t0)
                         .count();

  for (auto& f : frames_) {
    if (f.upload_buffer && f.upload_cpu_ptr) {
      f.upload_buffer->Unmap(0, nullptr);
      f.upload_cpu_ptr = nullptr;
    }
    if (f.occ_readback && f.occ_cpu_ptr) {
      f.occ_readback->Unmap(0, nullptr);
      f.occ_cpu_ptr = nullptr;
    }
    f.occ_readback.Reset();
    f.occ_query_heap.Reset();
    if (f.pooled_overflow_buffer && f.pooled_overflow_cpu_ptr) {
      f.pooled_overflow_buffer->Unmap(0, nullptr);
    }
    f.pooled_overflow_buffer.Reset();
    f.pooled_overflow_cpu_ptr = nullptr;
    f.pooled_overflow_gpu_base = 0;
    f.pooled_overflow_capacity = 0;
    f.pooled_overflow_idle_frames = 0;
    f.overflow_buffer = nullptr;
    f.overflow_cpu_ptr = nullptr;
    f.overflow_gpu_base = 0;
    f.overflow_offset = 0;
    f.overflow_capacity = 0;
    f.transient_resources.clear();
    f.deferred_free_srvs.clear();
    f.deferred_free_guest_addrs.clear();
    f.upload_buffer.Reset();
    f.upload_allocator.Reset();
    f.allocator.Reset();
  }
  ReleaseSwapChainResources();
  xenos_root_sig_.Reset();
  upload_dirty_arenas_.clear();
  upload_dirty_textures_.clear();
  upload_barriers_.clear();
  upload_cmd_open_ = false;
  upload_cmd_list_.Reset();
  cmd_list_.Reset();
  swapchain_.Reset();
  srv_heap_.Reset();
  sampler_heap_.Reset();
  rtv_heap_.Reset();
  dsv_heap_.Reset();
  fence_.Reset();
  last_completed_fence_.store(0, std::memory_order_relaxed);
  if (fence_event_) {
    CloseHandle(fence_event_);
    fence_event_ = nullptr;
  }
  queue_.Reset();
  info_queue_.Reset();
  device_.Reset();
  factory_.Reset();
  frame_open_ = false;
  worker_frame_open_ = false;
  bound_heaps_valid_ = false;
  render_thread_enabled_ = false;
  const auto total_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - shutdown_t0)
                            .count();
  REXLOG_INFO(
      "D3D12Backend: shutdown complete (stop_rt={}ms gpu_idle={}ms exit_fs={}ms total={}ms)",
      rt_ms, gpu_ms, fs_ms, total_ms);
}

bool D3D12Backend::CreateSwapChainResources() {
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu_start_;
  for (uint32_t i = 0; i < kFrameCount; ++i) {
    if (FAILED(swapchain_->GetBuffer(i, IID_PPV_ARGS(&backbuffers_[i])))) return false;
    device_->CreateRenderTargetView(backbuffers_[i].Get(), nullptr, rtv);
    rtv.ptr += rtv_stride_;
  }
  return true;
}

void D3D12Backend::ReleaseSwapChainResources() {
  for (auto& bb : backbuffers_) bb.Reset();
}

bool D3D12Backend::CreateXenosRootSignature() {
  // Matches XenosRecomp DXIL shader_common.h + shader_recompiler.cpp:
  //   Root 0: CBV (b0, space4) VertexShaderConstants
  //   Root 1: CBV (b1, space4) PixelShaderConstants
  //   Root 2: CBV (b2, space4) SharedConstants
  //   Root 3: SRV table (t0, space0, unbounded) Texture2D[]
  //   Root 4: SRV table (t0, space1, unbounded) Texture3D[]
  //   Root 5: SRV table (t0, space2, unbounded) TextureCube[]
  //   Root 6: Sampler table (s0, space3, unbounded) SamplerState[]
  //   Root 7: CBV (b3, space4) VFetchConstants (programmable vfetch descriptors)
  //   Root 8..11: SRV (t0..t3, space5) ByteAddressBuffer g_VbStream0..3
  D3D12_DESCRIPTOR_RANGE1 ranges[4]{};
  for (int i = 0; i < 3; ++i) {
    ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[i].NumDescriptors = kSrvHeapCapacity;
    ranges[i].BaseShaderRegister = 0;
    ranges[i].RegisterSpace = static_cast<UINT>(i);
    ranges[i].Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
    ranges[i].OffsetInDescriptorsFromTableStart = 0;
  }
  ranges[3].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
  ranges[3].NumDescriptors = kSamplerHeapCapacity;
  ranges[3].BaseShaderRegister = 0;
  ranges[3].RegisterSpace = 3;
  ranges[3].Flags = D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE;
  ranges[3].OffsetInDescriptorsFromTableStart = 0;

  D3D12_ROOT_PARAMETER1 params[12]{};
  for (UINT i = 0; i < 3; ++i) {
    params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[i].Descriptor.ShaderRegister = i;
    params[i].Descriptor.RegisterSpace = 4;
    params[i].Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE;
    params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  }
  for (UINT i = 0; i < 4; ++i) {
    params[3 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[3 + i].DescriptorTable.NumDescriptorRanges = 1;
    params[3 + i].DescriptorTable.pDescriptorRanges = &ranges[i];
    params[3 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
  }
  // Root 7: VFetchConstants (b3, space4)
  params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
  params[7].Descriptor.ShaderRegister = 3;
  params[7].Descriptor.RegisterSpace = 4;
  params[7].Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE;
  params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
  // Roots 8..11: g_VbStream0..3 (t0..t3, space5)
  for (UINT i = 0; i < 4; ++i) {
    params[8 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[8 + i].Descriptor.ShaderRegister = i;
    params[8 + i].Descriptor.RegisterSpace = 5;
    params[8 + i].Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE;
    params[8 + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
  }

  D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
  desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
  desc.Desc_1_1.NumParameters = 12;
  desc.Desc_1_1.pParameters = params;
  desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

  ComPtr<ID3DBlob> serialized, error;
  HRESULT hr = D3D12SerializeVersionedRootSignature(&desc, &serialized, &error);
  if (FAILED(hr)) {
    REXLOG_ERROR("D3D12Backend: root signature serialize failed: {}",
                 error ? static_cast<const char*>(error->GetBufferPointer()) : "unknown");
    return false;
  }
  hr = device_->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(),
                                    IID_PPV_ARGS(&xenos_root_sig_));
  if (FAILED(hr)) {
    REXLOG_ERROR("D3D12Backend: CreateRootSignature failed: 0x{:08X}", static_cast<uint32_t>(hr));
    return false;
  }
  return true;
}

void D3D12Backend::RequestResize(uint32_t width, uint32_t height) {
  if (width == 0 || height == 0) return;
  pending_width_.store(width, std::memory_order_relaxed);
  pending_height_.store(height, std::memory_order_relaxed);
}

static BOOL CALLBACK EnumMonitorCallback(HMONITOR hmon, HDC, LPRECT, LPARAM lparam) {
  auto* list = reinterpret_cast<std::vector<MonitorInfo>*>(lparam);
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(hmon, &mi)) return TRUE;

  MonitorInfo info{};
  info.left = mi.rcMonitor.left;
  info.top = mi.rcMonitor.top;
  info.right = mi.rcMonitor.right;
  info.bottom = mi.rcMonitor.bottom;
  info.work_left = mi.rcWork.left;
  info.work_top = mi.rcWork.top;
  info.work_right = mi.rcWork.right;
  info.work_bottom = mi.rcWork.bottom;
  info.is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
  wcsncpy_s(info.device_name, mi.szDevice, _TRUNCATE);

  const int32_t rc_w = info.right - info.left;
  const int32_t rc_h = info.bottom - info.top;
  info.width = rc_w > 0 ? static_cast<uint32_t>(rc_w) : 1280u;
  info.height = rc_h > 0 ? static_cast<uint32_t>(rc_h) : 720u;
  info.refresh_hz = 60u;

  DEVMODEW dm{};
  dm.dmSize = sizeof(dm);
  if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
    if (dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0) {
      info.width = static_cast<uint32_t>(dm.dmPelsWidth);
      info.height = static_cast<uint32_t>(dm.dmPelsHeight);
    }
    if (dm.dmDisplayFrequency >= 30u && dm.dmDisplayFrequency <= 500u) {
      info.refresh_hz = static_cast<uint32_t>(dm.dmDisplayFrequency);
    }
  }
  list->push_back(info);
  return TRUE;
}

void D3D12Backend::EnsureMonitorsLocked() const {
  if (!monitors_.empty()) return;
  EnumDisplayMonitors(nullptr, nullptr, EnumMonitorCallback,
                      reinterpret_cast<LPARAM>(&monitors_));
  std::sort(monitors_.begin(), monitors_.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
    if (a.is_primary != b.is_primary) return a.is_primary > b.is_primary;
    if (a.left != b.left) return a.left < b.left;
    return a.top < b.top;
  });
}

void D3D12Backend::RefreshMonitors() {
  std::vector<MonitorInfo> list;
  EnumDisplayMonitors(nullptr, nullptr, EnumMonitorCallback, reinterpret_cast<LPARAM>(&list));
  std::sort(list.begin(), list.end(), [](const MonitorInfo& a, const MonitorInfo& b) {
    if (a.is_primary != b.is_primary) return a.is_primary > b.is_primary;
    if (a.left != b.left) return a.left < b.left;
    return a.top < b.top;
  });
  std::lock_guard<std::mutex> lock(monitors_mutex_);
  monitors_ = std::move(list);
}

uint32_t D3D12Backend::GetMonitorCount() const {
  std::lock_guard<std::mutex> lock(monitors_mutex_);
  EnsureMonitorsLocked();
  return static_cast<uint32_t>(monitors_.size());
}

bool D3D12Backend::GetMonitorInfo(uint32_t index, MonitorInfo& out) const {
  std::lock_guard<std::mutex> lock(monitors_mutex_);
  EnsureMonitorsLocked();
  if (monitors_.empty()) return false;
  if (index >= monitors_.size()) index = static_cast<uint32_t>(monitors_.size() - 1u);
  out = monitors_[index];
  return true;
}

bool D3D12Backend::GetTargetMonitorInfo(MonitorInfo& out, uint32_t target_idx) const {
  return GetMonitorInfo(target_idx, out);
}

bool D3D12Backend::GetTargetMonitorMode(uint32_t& out_w, uint32_t& out_h, uint32_t& out_hz) const {
  MonitorInfo info{};
  if (GetMonitorInfo(desired_monitor_index_.load(std::memory_order_acquire), info)) {
    out_w = info.width;
    out_h = info.height;
    out_hz = info.refresh_hz;
    return true;
  }
  out_w = 1280u;
  out_h = 720u;
  out_hz = 60u;
  return false;
}

uint32_t D3D12Backend::GetTargetMonitor() const {
  return desired_monitor_index_.load(std::memory_order_acquire);
}

void D3D12Backend::SetTargetMonitor(uint32_t index) {
  RefreshMonitors();
  const uint32_t count = GetMonitorCount();
  if (count > 0 && index >= count) index = count - 1u;
  const uint32_t prev = desired_monitor_index_.exchange(index, std::memory_order_acq_rel);
  const uint64_t gen = display_mode_request_gen_.fetch_add(1, std::memory_order_acq_rel) + 1;
  if (!initialized_.load(std::memory_order_acquire) && ui_system_ && ui_system_->IsUIThread()) {
    const auto mode =
        static_cast<DisplayMode>(desired_display_mode_.load(std::memory_order_acquire));
    ui_dispatched_gen_ = gen;
    DispatchWindowFullscreenState(mode, index, gen);
    applied_monitor_index_ = index;
    if (hwnd_) {
      RECT rc{};
      if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
        std::lock_guard<std::mutex> lock(mutex_);
        width_ = static_cast<uint32_t>(rc.right - rc.left);
        height_ = static_cast<uint32_t>(rc.bottom - rc.top);
      }
    }
  } else if (prev != index) {
    REXLOG_INFO("D3D12Backend: queued monitor switch {} -> {}", prev, index);
  }
}

void D3D12Backend::SetDisplayMode(DisplayMode mode) {
  desired_display_mode_.store(static_cast<uint32_t>(mode), std::memory_order_release);
  const uint32_t target_mon = desired_monitor_index_.load(std::memory_order_acquire);
  const uint64_t gen = display_mode_request_gen_.fetch_add(1, std::memory_order_acq_rel) + 1;
  // Before D3D12 initialization (called on UI thread from OnPreLaunchModule -> LoadGraphicsSettings),
  // apply the SDL3 window state synchronously so Initialize() creates the swapchain at the exact
  // monitor/window dimensions on frame 0.
  if (!initialized_.load(std::memory_order_acquire) && ui_system_ && ui_system_->IsUIThread()) {
    ui_dispatched_gen_ = gen;
    DispatchWindowFullscreenState(mode, target_mon, gen);
    applied_monitor_index_ = target_mon;
    if (hwnd_) {
      RECT rc{};
      if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
        std::lock_guard<std::mutex> lock(mutex_);
        width_ = static_cast<uint32_t>(rc.right - rc.left);
        height_ = static_cast<uint32_t>(rc.bottom - rc.top);
      }
    }
  }
}

void D3D12Backend::OnWindowFocusGained() {
  verify_fullscreen_state_.store(true, std::memory_order_release);
  if (static_cast<DisplayMode>(desired_display_mode_.load(std::memory_order_acquire)) ==
      DisplayMode::kFullscreen) {
    reenter_fullscreen_requested_.store(true, std::memory_order_release);
  }
}

bool D3D12Backend::ResizeSwapChainBuffers(uint32_t nw, uint32_t nh) {
  if (!swapchain_ || nw == 0 || nh == 0) return false;
  WaitForGpuIdle();
  ReleaseSwapChainResources();
  const UINT flags = allow_tearing_ ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
  HRESULT hr = swapchain_->ResizeBuffers(kFrameCount, nw, nh, DXGI_FORMAT_R8G8B8A8_UNORM, flags);
  if (FAILED(hr)) {
    REXLOG_WARN("D3D12Backend: ResizeBuffers({}x{}, flags=0x{:X}) failed 0x{:08X}",
                nw, nh, flags, static_cast<uint32_t>(hr));
    hr = swapchain_->ResizeBuffers(kFrameCount, 0, 0, DXGI_FORMAT_UNKNOWN, flags);
  }
  DXGI_SWAP_CHAIN_DESC1 desc{};
  if (SUCCEEDED(swapchain_->GetDesc1(&desc)) && desc.Width > 0 && desc.Height > 0) {
    width_ = desc.Width;
    height_ = desc.Height;
  } else if (SUCCEEDED(hr)) {
    width_ = nw;
    height_ = nh;
  }
  backbuffer_index_ = swapchain_->GetCurrentBackBufferIndex();
  return CreateSwapChainResources();
}

void D3D12Backend::DispatchWindowFullscreenState(DisplayMode desired, uint32_t target_mon,
                                                 uint64_t gen) {
  auto* ui = ui_system_;
  if (!ui || window_closing_.load(std::memory_order_acquire)) {
    ui_window_applied_gen_.store(gen, std::memory_order_release);
    return;
  }
  const bool want_fs = (desired != DisplayMode::kWindowed);
  auto apply_fn = [this, ui, want_fs, desired, target_mon, gen]() {
    if (!window_closing_.load(std::memory_order_acquire) && ui->HasWindow()) {
      MonitorInfo mon{};
      const bool has_mon = GetTargetMonitorInfo(mon, target_mon);
      const bool was_fs = ui->GetSettings().fullscreen.Get();

      auto is_on_target_mon = [&]() -> bool {
        if (!hwnd_ || !has_mon) return true;
        HMONITOR cur_mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW cur_mi{};
        cur_mi.cbSize = sizeof(cur_mi);
        if (!cur_mon || !GetMonitorInfoW(cur_mon, &cur_mi)) return false;
        return wcscmp(cur_mi.szDevice, mon.device_name) == 0;
      };

      if (want_fs) {
        // Place the window on the target monitor BEFORE SDL enters fullscreen so SDL targets
        // the selected monitor on first transition.
        if (hwnd_ && has_mon && !is_on_target_mon()) {
          if (was_fs) {
            (void)ui->GetSettings().fullscreen.Set(false);
          }
          SetWindowPos(hwnd_, nullptr, mon.left, mon.top, 0, 0,
                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (ui->GetSettings().fullscreen.Get() != true) {
          (void)ui->GetSettings().fullscreen.Set(true);
        }
        // Assert exact target-monitor bounds for borderless (and pre-exclusive fullscreen).
        if (hwnd_ && has_mon) {
          const int mw = mon.right - mon.left;
          const int mh = mon.bottom - mon.top;
          SetWindowPos(hwnd_, HWND_NOTOPMOST, mon.left, mon.top, mw, mh,
                       SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        }
      } else {
        const bool need_move = hwnd_ && has_mon && (was_fs || !is_on_target_mon());
        if (was_fs) {
          (void)ui->GetSettings().fullscreen.Set(false);
        }
        if (need_move) {
          RECT wr{};
          int ww = 1280;
          int wh = 720;
          if (GetWindowRect(hwnd_, &wr) && wr.right > wr.left && wr.bottom > wr.top) {
            ww = wr.right - wr.left;
            wh = wr.bottom - wr.top;
          }
          const int work_w = std::max(1, mon.work_right - mon.work_left);
          const int work_h = std::max(1, mon.work_bottom - mon.work_top);
          ww = std::min(ww, work_w);
          wh = std::min(wh, work_h);
          const int x = mon.work_left + (work_w - ww) / 2;
          const int y = mon.work_top + (work_h - wh) / 2;
          SetWindowPos(hwnd_, HWND_NOTOPMOST, x, y, ww, wh,
                       SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        }
      }
      if (hwnd_) {
        RECT rc{};
        if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
          RequestResize(static_cast<uint32_t>(rc.right - rc.left),
                        static_cast<uint32_t>(rc.bottom - rc.top));
        }
      }
    }
    ui_window_applied_gen_.store(gen, std::memory_order_release);
  };
  if (ui->IsUIThread()) {
    apply_fn();
  } else {
    ui->PostTask(std::move(apply_fn));
  }
}

void D3D12Backend::EnterDxgiExclusiveFullscreen(uint32_t target_mon) {
  if (!swapchain_ || !hwnd_ || IsIconic(hwnd_)) return;
  WaitForGpuIdle();

  pending_width_.exchange(0, std::memory_order_relaxed);
  pending_height_.exchange(0, std::memory_order_relaxed);
  RECT rc{};
  if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
    const uint32_t cw = static_cast<uint32_t>(rc.right - rc.left);
    const uint32_t ch = static_cast<uint32_t>(rc.bottom - rc.top);
    if (cw != width_ || ch != height_) {
      ResizeSwapChainBuffers(cw, ch);
    }
  }

  ComPtr<IDXGIOutput> output;
  MonitorInfo mon{};
  if (factory_ && GetTargetMonitorInfo(mon, target_mon)) {
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT ai = 0; !output && factory_->EnumAdapters1(ai, &adapter) != DXGI_ERROR_NOT_FOUND;
         ++ai) {
      ComPtr<IDXGIOutput> cand;
      for (UINT oi = 0; adapter->EnumOutputs(oi, &cand) != DXGI_ERROR_NOT_FOUND; ++oi) {
        DXGI_OUTPUT_DESC od{};
        if (SUCCEEDED(cand->GetDesc(&od)) && wcscmp(od.DeviceName, mon.device_name) == 0) {
          output = cand;
          break;
        }
        cand.Reset();
      }
      adapter.Reset();
    }
  }
  if (!output) {
    swapchain_->GetContainingOutput(&output);
  }
  HRESULT hr = swapchain_->SetFullscreenState(TRUE, output.Get());
  if (FAILED(hr) && output) {
    hr = swapchain_->SetFullscreenState(TRUE, nullptr);
  }
  BOOL is_fs = FALSE;
  if (SUCCEEDED(hr) && SUCCEEDED(swapchain_->GetFullscreenState(&is_fs, nullptr)) && is_fs) {
    dxgi_exclusive_active_ = true;
    uint32_t rw = width_;
    uint32_t rh = height_;
    if (GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
      rw = static_cast<uint32_t>(rc.right - rc.left);
      rh = static_cast<uint32_t>(rc.bottom - rc.top);
    }
    // DXGI requires ResizeBuffers after SetFullscreenState(TRUE) even when dimensions match.
    ResizeSwapChainBuffers(rw, rh);
    REXLOG_INFO("D3D12Backend: entered exclusive fullscreen on monitor {} ({}x{})", target_mon,
                width_, height_);
  } else {
    dxgi_exclusive_active_ = false;
    REXLOG_WARN("D3D12Backend: SetFullscreenState(TRUE) failed 0x{:08X} — staying in borderless",
                static_cast<uint32_t>(hr));
  }
}

void D3D12Backend::ApplyPendingDisplayMode() {
  const uint64_t req_gen = display_mode_request_gen_.load(std::memory_order_acquire);
  const bool reenter_fs = reenter_fullscreen_requested_.exchange(false, std::memory_order_acq_rel);
  const auto desired =
      static_cast<DisplayMode>(desired_display_mode_.load(std::memory_order_acquire));
  const uint32_t desired_mon = desired_monitor_index_.load(std::memory_order_acquire);

  if (swapchain_ && dxgi_exclusive_active_ &&
      (verify_fullscreen_state_.exchange(false, std::memory_order_acq_rel) || reenter_fs ||
       req_gen != applied_display_mode_gen_)) {
    BOOL is_fs = FALSE;
    if (SUCCEEDED(swapchain_->GetFullscreenState(&is_fs, nullptr)) && !is_fs) {
      dxgi_exclusive_active_ = false;
    }
  }

  if (req_gen == applied_display_mode_gen_) {
    if (reenter_fs && desired == DisplayMode::kFullscreen && !dxgi_exclusive_active_ &&
        swapchain_ && hwnd_ && !IsIconic(hwnd_)) {
      EnterDxgiExclusiveFullscreen(desired_mon);
    }
    return;
  }

  const bool monitor_changed = (desired_mon != applied_monitor_index_);

  // Step 1: Exit DXGI exclusive fullscreen BEFORE updating SDL window styles or switching monitor.
  if ((desired != DisplayMode::kFullscreen || monitor_changed) && swapchain_) {
    BOOL is_fs = FALSE;
    if (dxgi_exclusive_active_ ||
        (SUCCEEDED(swapchain_->GetFullscreenState(&is_fs, nullptr)) && is_fs)) {
      WaitForGpuIdle();
      swapchain_->SetFullscreenState(FALSE, nullptr);
      dxgi_exclusive_active_ = false;
      RECT rc{};
      if (hwnd_ && GetClientRect(hwnd_, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
        ResizeSwapChainBuffers(static_cast<uint32_t>(rc.right - rc.left),
                               static_cast<uint32_t>(rc.bottom - rc.top));
      }
      REXLOG_INFO("D3D12Backend: exited exclusive fullscreen");
    }
  }

  // Step 2: Apply SDL3 window state and target monitor position on the UI thread.
  if (ui_dispatched_gen_ < req_gen) {
    ui_dispatched_gen_ = req_gen;
    DispatchWindowFullscreenState(desired, desired_mon, req_gen);
  }
  if (ui_window_applied_gen_.load(std::memory_order_acquire) < req_gen) {
    return;
  }

  // Step 3: Enter DXGI exclusive fullscreen once the window covers the target monitor.
  if (desired == DisplayMode::kFullscreen) {
    EnterDxgiExclusiveFullscreen(desired_mon);
  }

  applied_display_mode_ = desired;
  applied_monitor_index_ = desired_mon;
  applied_display_mode_gen_ = req_gen;
}

void D3D12Backend::ApplyPendingResize() {
  uint32_t nw = pending_width_.exchange(0, std::memory_order_relaxed);
  uint32_t nh = pending_height_.exchange(0, std::memory_order_relaxed);
  if (nw == 0 || nh == 0 || (nw == width_ && nh == height_)) return;
  ResizeSwapChainBuffers(nw, nh);
}

uint64_t D3D12Backend::GetCompletedFenceValue(uint64_t min_needed) const {
  uint64_t cached = last_completed_fence_.load(std::memory_order_acquire);
  if (cached >= min_needed) return cached;
  const uint64_t completed = fence_->GetCompletedValue();
  if (completed != UINT64_MAX && completed > cached) {
    while (completed > cached &&
           !last_completed_fence_.compare_exchange_weak(
               cached, completed, std::memory_order_release, std::memory_order_relaxed)) {
    }
  }
  return completed;
}

void D3D12Backend::WaitForFrame(uint32_t frame_idx) {
  const uint64_t val = frames_[frame_idx].fence_value;
  uint64_t wait_us = 0;
  if (val != 0 && GetCompletedFenceValue(val) < val) {
    const auto t0 = std::chrono::steady_clock::now();
    fence_->SetEventOnCompletion(val, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
    (void)GetCompletedFenceValue(val);
    wait_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - t0)
            .count());
  }
  last_wait_us_.store(wait_us, std::memory_order_relaxed);
}

void D3D12Backend::StartRenderThread() {
  if (worker_running_.load(std::memory_order_acquire)) return;
  worker_stop_.store(false, std::memory_order_release);
  worker_running_.store(true, std::memory_order_release);
  worker_thread_ = std::thread([this]() { RenderThreadMain(); });
}

void D3D12Backend::BeginShutdown() {
  shutting_down_.store(true, std::memory_order_release);
  window_closing_.store(true, std::memory_order_release);
  worker_stop_.store(true, std::memory_order_release);
  cmd_ring_.AbortWaiters();
  NotifySyncWaiter();
  if (worker_thread_.joinable()) {
    worker_thread_.join();
  }
  worker_running_.store(false, std::memory_order_release);
  NotifySyncWaiter();
}

void D3D12Backend::StopRenderThread() {
  if (!worker_running_.load(std::memory_order_acquire)) return;
  if (!shutting_down_.load(std::memory_order_acquire)) {
    DrainRenderThread();
  }
  worker_stop_.store(true, std::memory_order_release);
  cmd_ring_.FlushProducer(true);
  cmd_ring_.AbortWaiters();
  if (worker_thread_.joinable()) {
    worker_thread_.join();
  }
  worker_running_.store(false, std::memory_order_release);
}

void D3D12Backend::NotifySyncWaiter() {
  std::atomic_thread_fence(std::memory_order_seq_cst);
  if (sync_waiting_.load(std::memory_order_relaxed) != 0u && sync_event_) {
    SetEvent(sync_event_);
  }
}

void D3D12Backend::WaitForWorkerFrameSeq(uint64_t needed_seq) {
  if (needed_seq == 0 || !render_thread_enabled_ ||
      shutting_down_.load(std::memory_order_acquire) ||
      !worker_running_.load(std::memory_order_acquire)) {
    return;
  }
  if (worker_done_frame_seq_.load(std::memory_order_acquire) >= needed_seq) return;
  cmd_ring_.FlushProducer(true);
  for (int i = 0; i < 2048; ++i) {
    if (shutting_down_.load(std::memory_order_acquire)) return;
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#endif
    if (worker_done_frame_seq_.load(std::memory_order_acquire) >= needed_seq) return;
  }
  for (;;) {
    if (shutting_down_.load(std::memory_order_acquire)) return;
    sync_waiting_.store(1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (worker_done_frame_seq_.load(std::memory_order_acquire) >= needed_seq ||
        shutting_down_.load(std::memory_order_acquire)) {
      sync_waiting_.store(0u, std::memory_order_relaxed);
      return;
    }
    if (sync_event_) {
      WaitForSingleObject(sync_event_, 5);
    }
    sync_waiting_.store(0u, std::memory_order_relaxed);
  }
}

void D3D12Backend::DrainRenderThread() {
  if (!render_thread_enabled_ || shutting_down_.load(std::memory_order_acquire) ||
      !worker_running_.load(std::memory_order_acquire)) {
    return;
  }
  // Called from the replay worker itself (e.g. AAPass::EnsureDlaaFeature during AA replay): everything
  // queued before this point has already executed in order on this thread, and pushing a fence sync and
  // waiting for ourselves would deadlock (DLAA black screen / hang, crackdown2_050).
  if (t_is_replay_worker) return;
  const uint64_t id = ++guest_sync_seq_;
  cmd_ring_.Push(CmdOp::kFenceSync, CmdFenceSync{id}, true);
  if (worker_done_sync_seq_.load(std::memory_order_acquire) >= id) return;
  for (int i = 0; i < 2048; ++i) {
#if defined(__x86_64__) || defined(_M_X64)
    _mm_pause();
#endif
    if (worker_done_sync_seq_.load(std::memory_order_acquire) >= id) return;
  }
  for (;;) {
    sync_waiting_.store(1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (worker_done_sync_seq_.load(std::memory_order_acquire) >= id) {
      sync_waiting_.store(0u, std::memory_order_relaxed);
      return;
    }
    if (sync_event_) {
      WaitForSingleObject(sync_event_, 5);
    }
    sync_waiting_.store(0u, std::memory_order_relaxed);
  }
}

bool D3D12Backend::HasPendingDisplayOrResize() const {
  return display_mode_request_gen_.load(std::memory_order_acquire) != applied_display_mode_gen_ ||
         reenter_fullscreen_requested_.load(std::memory_order_acquire) ||
         verify_fullscreen_state_.load(std::memory_order_acquire) ||
         pending_width_.load(std::memory_order_acquire) != 0u ||
         pending_height_.load(std::memory_order_acquire) != 0u;
}

void D3D12Backend::RenderThreadMain() {
#if defined(_WIN32)
  SetThreadDescription(GetCurrentThread(), L"CD2 D3D12 Replay");
#endif
  t_is_replay_worker = true;
  CmdPacketHeader hdr{};
  const uint8_t* payload = nullptr;
  while (cmd_ring_.PopPacket(hdr, payload, worker_stop_)) {
    if (gpu_prof_enabled_) {
      // Avoid 50k+ steady_clock::now() syscalls/frame: time only frame boundaries + E2P.
      if (hdr.op == CmdOp::kBeginFrame) {
        CmdBeginFrame bf{};
        std::memcpy(&bf, payload, sizeof(bf));
        const uint64_t now_ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
        ExecutePacket(hdr, payload);
        if (bf.slot < kFrameCount) {
          frames_[bf.slot].prof_worker_frame_start_ns = now_ns;
        }
      } else if (hdr.op == CmdOp::kFenceSync) {
        const uint64_t now_ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
        if (worker_frame_open_) {
          auto& f = frames_[active_frame_slot()];
          if (f.prof_worker_frame_start_ns > 0 && now_ns >= f.prof_worker_frame_start_ns) {
            f.prof_replay_us = (now_ns - f.prof_worker_frame_start_ns) / 1000ull;
          }
        }
        ExecutePacket(hdr, payload);
      } else if (hdr.op == CmdOp::kEndFrameAndPresent) {
        const uint32_t pre_slot = active_frame_slot();
        const auto t0 = std::chrono::steady_clock::now();
        ExecutePacket(hdr, payload);
        frames_[pre_slot].prof_e2p_cpu_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - t0)
                .count());
      } else {
        ExecutePacket(hdr, payload);
      }
    } else {
      ExecutePacket(hdr, payload);
    }
    const bool flush = (hdr.op == CmdOp::kEndFrameAndPresent || hdr.op == CmdOp::kFenceSync);
    cmd_ring_.AdvancePacket(hdr, flush);
  }
  cmd_ring_.FlushConsumer();
  t_is_replay_worker = false;
}

void D3D12Backend::ExecutePacket(const CmdPacketHeader& hdr, const uint8_t* payload) {
  if (static_cast<uint16_t>(hdr.op) >= static_cast<uint16_t>(CmdOp::kDevFirst)) {
    if (dev_packet_handler_) dev_packet_handler_(hdr, payload);
    return;
  }
  switch (hdr.op) {
    case CmdOp::kBeginFrame: {
      CmdBeginFrame p{};
      std::memcpy(&p, payload, sizeof(p));
      WorkerBeginFrame(p.slot);
      return;
    }
    case CmdOp::kEndFrameAndPresent: {
      CmdEndFrameAndPresent p{};
      std::memcpy(&p, payload, sizeof(p));
      WorkerEndFrameAndPresent(p.slot, p.guest_seq, p.fence_val, p.vsync != 0u);
      return;
    }
    case CmdOp::kBindBackbufferTarget: {
      struct CmdBindBackbufferTarget p{};
      std::memcpy(&p, payload, sizeof(p));
      if (worker_frame_open_) WorkerBindBackbufferTarget(p.width, p.height);
      return;
    }
    case CmdOp::kOMSetBackbufferTarget: {
      if (worker_frame_open_) {
        D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu_start_;
        rtv.ptr += static_cast<SIZE_T>(worker_backbuffer_index_) * rtv_stride_;
        cmd_list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
      }
      return;
    }
    case CmdOp::kSetDescriptorHeapsIfChanged:
      if (worker_frame_open_) WorkerSetDescriptorHeapsIfChanged();
      return;
    case CmdOp::kInvalidateDescriptorHeaps:
      bound_heaps_valid_ = false;
      return;
    case CmdOp::kSetGraphicsRootSignature: {
      if (!worker_frame_open_) return;
      CmdPtr p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->SetGraphicsRootSignature(static_cast<ID3D12RootSignature*>(p.ptr));
      return;
    }
    case CmdOp::kSetPipelineState: {
      if (!worker_frame_open_) return;
      CmdPtr p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->SetPipelineState(static_cast<ID3D12PipelineState*>(p.ptr));
      return;
    }
    case CmdOp::kIASetPrimitiveTopology: {
      if (!worker_frame_open_) return;
      CmdUint p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->IASetPrimitiveTopology(static_cast<D3D12_PRIMITIVE_TOPOLOGY>(p.value));
      return;
    }
    case CmdOp::kOMSetStencilRef: {
      if (!worker_frame_open_) return;
      CmdUint p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->OMSetStencilRef(p.value);
      return;
    }
    case CmdOp::kOMSetBlendFactor: {
      if (!worker_frame_open_) return;
      CmdBlendFactor p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->OMSetBlendFactor(p.rgba);
      return;
    }
    case CmdOp::kOMSetRenderTargets: {
      if (!worker_frame_open_) return;
      CmdOMSetRenderTargets p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->OMSetRenderTargets(p.num_rtvs, p.num_rtvs ? p.rtvs : nullptr, FALSE,
                                    p.has_dsv ? &p.dsv : nullptr);
      return;
    }
    case CmdOp::kRSSetViewports: {
      if (!worker_frame_open_) return;
      uint32_t count = 0;
      std::memcpy(&count, payload, sizeof(count));
      D3D12_VIEWPORT vps[8]{};
      std::memcpy(vps, payload + sizeof(count),
                  static_cast<size_t>(count) * sizeof(D3D12_VIEWPORT));
      cmd_list_->RSSetViewports(count, vps);
      return;
    }
    case CmdOp::kRSSetScissorRects: {
      if (!worker_frame_open_) return;
      uint32_t count = 0;
      std::memcpy(&count, payload, sizeof(count));
      D3D12_RECT rects[8]{};
      std::memcpy(rects, payload + sizeof(count), static_cast<size_t>(count) * sizeof(D3D12_RECT));
      cmd_list_->RSSetScissorRects(count, rects);
      return;
    }
    case CmdOp::kSetGraphicsRootConstantBufferView: {
      if (!worker_frame_open_) return;
      CmdRootGpuAddr p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->SetGraphicsRootConstantBufferView(p.slot, p.addr);
      return;
    }
    case CmdOp::kSetGraphicsRootShaderResourceView: {
      if (!worker_frame_open_) return;
      CmdRootGpuAddr p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->SetGraphicsRootShaderResourceView(p.slot, p.addr);
      return;
    }
    case CmdOp::kSetGraphicsRootDescriptorTable: {
      if (!worker_frame_open_) return;
      CmdRootTable p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->SetGraphicsRootDescriptorTable(p.slot, p.handle);
      return;
    }
    case CmdOp::kSetGraphicsRoot32BitConstants: {
      if (!worker_frame_open_) return;
      CmdRoot32BitConstantsHdr h{};
      std::memcpy(&h, payload, sizeof(h));
      uint32_t vals[32]{};
      std::memcpy(vals, payload + sizeof(h), static_cast<size_t>(h.num_vals) * sizeof(uint32_t));
      cmd_list_->SetGraphicsRoot32BitConstants(h.slot, h.num_vals, vals, h.dest_offset);
      return;
    }
    case CmdOp::kIASetVertexBuffers: {
      if (!worker_frame_open_) return;
      CmdIASetVertexBuffersHdr h{};
      std::memcpy(&h, payload, sizeof(h));
      D3D12_VERTEX_BUFFER_VIEW views[8]{};
      std::memcpy(views, payload + sizeof(h),
                  static_cast<size_t>(h.num_views) * sizeof(D3D12_VERTEX_BUFFER_VIEW));
      cmd_list_->IASetVertexBuffers(h.start_slot, h.num_views, views);
      return;
    }
    case CmdOp::kIASetIndexBuffer: {
      if (!worker_frame_open_) return;
      CmdIASetIndexBuffer p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->IASetIndexBuffer(&p.view);
      return;
    }
    case CmdOp::kDrawInstanced: {
      if (!worker_frame_open_) return;
      CmdDrawInstanced p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->DrawInstanced(p.vertex_count, p.instance_count, p.start_vertex, p.start_instance);
      return;
    }
    case CmdOp::kDrawIndexedInstanced: {
      if (!worker_frame_open_) return;
      CmdDrawIndexedInstanced p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->DrawIndexedInstanced(p.index_count, p.instance_count, p.start_index, p.base_vertex,
                                      p.start_instance);
      return;
    }
    case CmdOp::kClearRenderTargetView: {
      if (!worker_frame_open_) return;
      CmdClearRtv p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->ClearRenderTargetView(p.rtv, p.rgba, 0, nullptr);
      return;
    }
    case CmdOp::kClearBackbufferRtv: {
      if (!worker_frame_open_) return;
      struct CmdClearBackbufferRtv p{};
      std::memcpy(&p, payload, sizeof(p));
      D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu_start_;
      rtv.ptr += static_cast<SIZE_T>(worker_backbuffer_index_) * rtv_stride_;
      cmd_list_->ClearRenderTargetView(rtv, p.rgba, 0, nullptr);
      return;
    }
    case CmdOp::kClearDepthStencilView: {
      if (!worker_frame_open_) return;
      CmdClearDsv p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->ClearDepthStencilView(p.dsv, p.flags, p.depth, p.stencil, 0, nullptr);
      return;
    }
    case CmdOp::kResourceBarrier: {
      if (!worker_frame_open_) return;
      uint32_t count = 0;
      std::memcpy(&count, payload, sizeof(count));
      D3D12_RESOURCE_BARRIER barriers[8]{};
      std::memcpy(barriers, payload + sizeof(count),
                  static_cast<size_t>(count) * sizeof(D3D12_RESOURCE_BARRIER));
      cmd_list_->ResourceBarrier(count, barriers);
      return;
    }
    case CmdOp::kCopyTextureRegion: {
      if (!worker_frame_open_) return;
      CmdCopyTextureRegion p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->CopyTextureRegion(&p.dst, p.dst_x, p.dst_y, p.dst_z, &p.src,
                                   p.has_box ? &p.box : nullptr);
      return;
    }
    case CmdOp::kCopyResource: {
      if (!worker_frame_open_) return;
      CmdCopyResource p{};
      std::memcpy(&p, payload, sizeof(p));
      cmd_list_->CopyResource(p.dst, p.src);
      return;
    }
    case CmdOp::kBeginQuery: {
      if (!worker_frame_open_) return;
      CmdQuery p{};
      std::memcpy(&p, payload, sizeof(p));
      if (p.frame_slot < kFrameCount && frames_[p.frame_slot].occ_query_heap) {
        cmd_list_->BeginQuery(frames_[p.frame_slot].occ_query_heap.Get(),
                              D3D12_QUERY_TYPE_OCCLUSION, p.query_idx);
      }
      return;
    }
    case CmdOp::kEndQuery: {
      if (!worker_frame_open_) return;
      CmdQuery p{};
      std::memcpy(&p, payload, sizeof(p));
      if (p.frame_slot < kFrameCount && frames_[p.frame_slot].occ_query_heap) {
        cmd_list_->EndQuery(frames_[p.frame_slot].occ_query_heap.Get(), D3D12_QUERY_TYPE_OCCLUSION,
                            p.query_idx);
      }
      return;
    }
    case CmdOp::kResolveQueryData: {
      if (!worker_frame_open_) return;
      CmdQuery p{};
      std::memcpy(&p, payload, sizeof(p));
      if (p.frame_slot < kFrameCount && frames_[p.frame_slot].occ_query_heap &&
          frames_[p.frame_slot].occ_readback) {
        cmd_list_->ResolveQueryData(
            frames_[p.frame_slot].occ_query_heap.Get(), D3D12_QUERY_TYPE_OCCLUSION, p.query_idx, 1,
            frames_[p.frame_slot].occ_readback.Get(),
            static_cast<UINT64>(p.query_idx) * sizeof(uint64_t));
      }
      return;
    }
    case CmdOp::kRecordArenaUpload: {
      if (!worker_frame_open_) return;
      CmdRecordArenaUpload p{};
      std::memcpy(&p, payload, sizeof(p));
      WorkerRecordArenaUpload(p.frame_slot, p.dst, p.dst_off, p.src, p.src_off, p.bytes,
                              p.is_new != 0u);
      return;
    }
    case CmdOp::kRecordTextureUpload: {
      if (!worker_frame_open_) return;
      CmdRecordTextureUpload p{};
      std::memcpy(&p, payload, sizeof(p));
      WorkerRecordTextureUpload(p.frame_slot, p.dst, p.subresource, p.src, p.src_off, p.format,
                                p.width, p.height, p.row_pitch);
      return;
    }
    case CmdOp::kFinalizeNewTextureUpload: {
      if (!worker_frame_open_) return;
      CmdPtr p{};
      std::memcpy(&p, payload, sizeof(p));
      WorkerFinalizeNewTextureUpload(static_cast<ID3D12Resource*>(p.ptr));
      return;
    }
    case CmdOp::kRunCallback: {
      std::function<void(ID3D12GraphicsCommandList*)> fn;
      {
        std::lock_guard<std::mutex> cblock(cb_mutex_);
        if (!cb_queue_.empty()) {
          fn = std::move(cb_queue_.front());
          cb_queue_.pop_front();
        }
      }
      if (fn && worker_frame_open_) fn(cmd_list_.Get());
      return;
    }
    case CmdOp::kFenceSync: {
      CmdFenceSync p{};
      std::memcpy(&p, payload, sizeof(p));
      worker_done_sync_seq_.store(p.sync_id, std::memory_order_release);
      NotifySyncWaiter();
      return;
    }
    default:
      return;
  }
}

void D3D12Backend::WaitForGpuIdle() {
  DrainRenderThread();
  if (device_lost_.load(std::memory_order_acquire)) return;
  if (!queue_ || !fence_ || !fence_event_) return;
  const uint64_t val = next_fence_value_++;
  queue_->Signal(fence_.Get(), val);
  if (GetCompletedFenceValue(val) < val) {
    fence_->SetEventOnCompletion(val, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
    (void)GetCompletedFenceValue(val);
  }
}

void D3D12Backend::WorkerBeginFrame(uint32_t slot) {
  if (device_lost_.load(std::memory_order_acquire)) {
    worker_frame_open_ = false;
    return;
  }
  auto& f = frames_[slot];
  upload_cmd_open_ = false;
  upload_dirty_arenas_.clear();
  upload_dirty_textures_.clear();
  f.ts_used_mask = 0;
  f.ts_resolve_count = 0;
  f.ts_has_pending = false;
  f.prof_draws = 0;
  f.prof_shadow_draws = 0;
  f.prof_depth_draws = 0;
  f.prof_full_draws = 0;
  f.prof_half_draws = 0;
  f.prof_res_copy = 0;
  f.prof_res_blit = 0;
  f.prof_res_other = 0;
  f.prof_res_skip = 0;
  f.prof_barrier_calls = 0;
  f.prof_barriers = 0;
  f.prof_replay_us = 0;
  f.prof_pop_wait_us = 0;
  f.prof_aoaa_cpu_us = 0;
  f.prof_e2p_cpu_us = 0;
  f.prof_sync_lag_us = 0;
  f.prof_worker_frame_start_ns = 0;
  const HRESULT alloc_hr = f.allocator->Reset();
  if (FAILED(alloc_hr)) {
    static int s_alloc_err = 0;
    if (s_alloc_err < 5) {
      ++s_alloc_err;
      REXLOG_ERROR("D3D12Backend: allocator->Reset() failed slot={} hr=0x{:08X}", slot,
                   static_cast<uint32_t>(alloc_hr));
    }
    worker_frame_open_ = false;
    return;
  }
  const HRESULT cl_hr = cmd_list_->Reset(f.allocator.Get(), nullptr);
  if (FAILED(cl_hr)) {
    static int s_reset_err = 0;
    if (s_reset_err < 5) {
      ++s_reset_err;
      REXLOG_ERROR("D3D12Backend: cmd_list_->Reset() failed slot={} hr=0x{:08X}", slot,
                   static_cast<uint32_t>(cl_hr));
    }
    worker_frame_open_ = false;
    return;
  }

  bound_heaps_valid_ = false;
  WorkerSetDescriptorHeapsIfChanged();

  worker_frame_slot_ = slot;
  worker_backbuffer_index_ = swapchain_->GetCurrentBackBufferIndex();
  if (!render_thread_enabled_) backbuffer_index_ = worker_backbuffer_index_;
  if (!backbuffers_[worker_backbuffer_index_]) {
    cmd_list_->Close();
    worker_frame_open_ = false;
    return;
  }
  TransitionResource(backbuffers_[worker_backbuffer_index_].Get(), D3D12_RESOURCE_STATE_PRESENT,
                     D3D12_RESOURCE_STATE_RENDER_TARGET);
  if (gpu_prof_enabled_ && f.ts_query_heap && f.ts_readback) {
    cmd_list_->EndQuery(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    f.ts_used_mask |= 1u;
  }
  worker_frame_number_.fetch_add(1u, std::memory_order_release);
  worker_frame_open_ = true;
}

void D3D12Backend::WorkerBindBackbufferTarget(uint32_t width, uint32_t height) {
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu_start_;
  rtv.ptr += static_cast<SIZE_T>(worker_backbuffer_index_) * rtv_stride_;
  cmd_list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
  D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
  D3D12_RECT sc{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
  cmd_list_->RSSetViewports(1, &vp);
  cmd_list_->RSSetScissorRects(1, &sc);
}

bool D3D12Backend::BeginFrame() {
  if (t_is_replay_worker) return worker_frame_open_;
  if (shutting_down_.load(std::memory_order_acquire)) return false;
  if (device_lost_.load(std::memory_order_acquire)) return false;
  if (!EnsureInitialized()) return false;
  if (frame_open_) return true;

  if (render_thread_enabled_) {
    if (HasPendingDisplayOrResize()) {
      DrainRenderThread();
      ApplyPendingDisplayMode();
      ApplyPendingResize();
    }
    WaitForWorkerFrameSeq(slot_last_guest_seq_[frame_index_]);
    WaitForFrame(frame_index_);
  } else {
    ApplyPendingDisplayMode();
    ApplyPendingResize();
    WaitForFrame(frame_index_);
  }

  auto& f = frames_[frame_index_];
  if (gpu_prof_enabled_ && f.ts_has_pending && f.ts_cpu_ptr && ts_freq_ > 0) {
    const double tick_to_ms = 1000.0 / static_cast<double>(ts_freq_);
    auto span_ms = [&](uint32_t s, uint32_t e) -> double {
      const uint64_t a = f.ts_cpu_ptr[s];
      const uint64_t b = f.ts_cpu_ptr[e];
      return (b >= a) ? (static_cast<double>(b - a) * tick_to_ms) : 0.0;
    };
    const double tot_ms = ((f.ts_used_mask & 3u) == 3u) ? span_ms(0, 1) : 0.0;
    prof_gpu_total_ms_ += tot_ms;
    if (tot_ms > prof_gpu_total_max_ms_) prof_gpu_total_max_ms_ = tot_ms;
    if ((f.ts_used_mask & (3u << 2)) == (3u << 2)) prof_gpu_ao_ms_ += span_ms(2, 3);
    if ((f.ts_used_mask & (3u << 4)) == (3u << 4)) prof_gpu_aa_ms_ += span_ms(4, 5);
    if ((f.ts_used_mask & ((1u << 4) | (1u << 11))) == ((1u << 4) | (1u << 11))) {
      prof_gpu_aa_mv_ms_ += span_ms(4, 11);
    }
    if ((f.ts_used_mask & (3u << 6)) == (3u << 6)) prof_gpu_post_copy_ms_ += span_ms(6, 7);
    if ((f.ts_used_mask & (3u << 8)) == (3u << 8)) prof_gpu_blit_ms_ += span_ms(8, 9);
    if ((f.ts_used_mask & ((1u << 10) | (1u << 1))) == ((1u << 10) | (1u << 1))) {
      prof_gpu_ui_ms_ += span_ms(10, 1);
    }
    for (uint32_t ri = 0; ri < f.ts_resolve_count; ++ri) {
      const double rm = span_ms(12u + ri * 2u, 13u + ri * 2u);
      const uint8_t rk = f.ts_resolve_kind[ri];
      if (rk == 1u) prof_gpu_res_copy_ms_ += rm;
      else if (rk == 2u) prof_gpu_res_blit_ms_ += rm;
      else prof_gpu_res_other_ms_ += rm;
    }
    prof_wait_ms_ += static_cast<double>(last_wait_us_.load(std::memory_order_relaxed)) / 1000.0;
    prof_present_ms_ +=
        static_cast<double>(last_present_us_.load(std::memory_order_relaxed)) / 1000.0;
    prof_replay_ms_ += static_cast<double>(f.prof_replay_us) / 1000.0;
    prof_pop_wait_ms_ += static_cast<double>(f.prof_pop_wait_us) / 1000.0;
    prof_aoaa_cpu_ms_ += static_cast<double>(f.prof_aoaa_cpu_us) / 1000.0;
    prof_e2p_cpu_ms_ += static_cast<double>(f.prof_e2p_cpu_us) / 1000.0;
    prof_sum_draws_ += f.prof_draws;
    prof_sum_shadow_ += f.prof_shadow_draws;
    prof_sum_depth_ += f.prof_depth_draws;
    prof_sum_full_ += f.prof_full_draws;
    prof_sum_half_ += f.prof_half_draws;
    prof_sum_res_copy_ += f.prof_res_copy;
    prof_sum_res_blit_ += f.prof_res_blit;
    prof_sum_res_other_ += f.prof_res_other;
    prof_sum_res_skip_ += f.prof_res_skip;
    prof_sum_bar_calls_ += f.prof_barrier_calls;
    prof_sum_bars_ += f.prof_barriers;
    f.ts_has_pending = false;
    ++prof_frames_;
    if (prof_frames_ >= 120u) {
      const double nf = static_cast<double>(prof_frames_);
      const double gpu_tot = prof_gpu_total_ms_ / nf;
      const double gpu_ao = prof_gpu_ao_ms_ / nf;
      const double gpu_aa = prof_gpu_aa_ms_ / nf;
      const double gpu_aa_mv = prof_gpu_aa_mv_ms_ / nf;
      const double gpu_pc = prof_gpu_post_copy_ms_ / nf;
      const double gpu_rc = prof_gpu_res_copy_ms_ / nf;
      const double gpu_rb = prof_gpu_res_blit_ms_ / nf;
      const double gpu_ro = prof_gpu_res_other_ms_ / nf;
      const double gpu_bl = prof_gpu_blit_ms_ / nf;
      const double gpu_ui = prof_gpu_ui_ms_ / nf;
      const double gpu_sc = gpu_tot - (gpu_ao + gpu_aa + gpu_pc + gpu_rc + gpu_rb + gpu_ro + gpu_bl + gpu_ui);
      REXLOG_INFO(
          "D3D12Backend [gpu_prof]: n={} gpu={:.2f}ms(max={:.2f}) [scene={:.2f} ao={:.2f} aa={:.2f}(mv={:.2f}) "
          "pcopy={:.2f} rcopy={:.2f} rblit={:.2f} roth={:.2f} pblit={:.2f} ui={:.2f}] "
          "cpu/f [guest={:.2f}(pre={:.2f} dr={:.2f}) drain={:.2f} replay={:.2f}(popw={:.2f} aoaa={:.2f} e2p={:.2f}) gwait={:.2f} pres={:.2f}] "
          "cnt/f [dr={} sh={} dp={} full={} half={} rc={} rb={} rsk={} bar={}/{}]",
          prof_frames_, gpu_tot, prof_gpu_total_max_ms_, gpu_sc, gpu_ao, gpu_aa, gpu_aa_mv, gpu_pc,
          gpu_rc, gpu_rb, gpu_ro, gpu_bl, gpu_ui, prof_guest_ms_ / nf, prof_guest_pre_ms_ / nf,
          prof_guest_draw_ms_ / nf, prof_drain_ms_ / nf, prof_replay_ms_ / nf,
          prof_pop_wait_ms_ / nf, prof_aoaa_cpu_ms_ / nf, prof_e2p_cpu_ms_ / nf, prof_wait_ms_ / nf,
          prof_present_ms_ / nf, prof_sum_draws_ / prof_frames_, prof_sum_shadow_ / prof_frames_,
          prof_sum_depth_ / prof_frames_, prof_sum_full_ / prof_frames_,
          prof_sum_half_ / prof_frames_, prof_sum_res_copy_ / prof_frames_,
          prof_sum_res_blit_ / prof_frames_, prof_sum_res_skip_ / prof_frames_,
          prof_sum_bar_calls_ / prof_frames_, prof_sum_bars_ / prof_frames_);
      prof_frames_ = 0;
      prof_gpu_total_ms_ = 0.0;
      prof_gpu_total_max_ms_ = 0.0;
      prof_gpu_ao_ms_ = 0.0;
      prof_gpu_aa_ms_ = 0.0;
      prof_gpu_aa_mv_ms_ = 0.0;
      prof_gpu_post_copy_ms_ = 0.0;
      prof_gpu_res_copy_ms_ = 0.0;
      prof_gpu_res_blit_ms_ = 0.0;
      prof_gpu_res_other_ms_ = 0.0;
      prof_gpu_blit_ms_ = 0.0;
      prof_gpu_ui_ms_ = 0.0;
      prof_guest_ms_ = 0.0;
      prof_guest_pre_ms_ = 0.0;
      prof_guest_draw_ms_ = 0.0;
      prof_drain_ms_ = 0.0;
      prof_wait_ms_ = 0.0;
      prof_present_ms_ = 0.0;
      prof_replay_ms_ = 0.0;
      prof_pop_wait_ms_ = 0.0;
      prof_aoaa_cpu_ms_ = 0.0;
      prof_e2p_cpu_ms_ = 0.0;
      prof_sum_draws_ = 0;
      prof_sum_shadow_ = 0;
      prof_sum_depth_ = 0;
      prof_sum_full_ = 0;
      prof_sum_half_ = 0;
      prof_sum_res_copy_ = 0;
      prof_sum_res_blit_ = 0;
      prof_sum_res_other_ = 0;
      prof_sum_res_skip_ = 0;
      prof_sum_bar_calls_ = 0;
      prof_sum_bars_ = 0;
    }
  }
  f.transient_resources.clear();
  {
    std::lock_guard<std::mutex> plock(pending_res_mutex_);
    if (!pending_transient_resources_.empty()) {
      f.transient_resources.swap(pending_transient_resources_);
    }
    if (!f.deferred_free_srvs.empty()) {
      free_srv_indices_.insert(free_srv_indices_.end(), f.deferred_free_srvs.begin(),
                               f.deferred_free_srvs.end());
      f.deferred_free_srvs.clear();
    }
    if (!pending_free_srvs_.empty()) {
      free_srv_indices_.insert(free_srv_indices_.end(), pending_free_srvs_.begin(),
                               pending_free_srvs_.end());
      pending_free_srvs_.clear();
    }
  }
  {
    std::vector<uint32_t> to_free;
    std::function<void(uint32_t)> free_cb;
    {
      std::lock_guard<std::mutex> flock(deferred_guest_free_mutex_);
      if (!f.deferred_free_guest_addrs.empty()) {
        to_free.swap(f.deferred_free_guest_addrs);
      }
      if (!pending_free_guest_addrs_.empty()) {
        f.deferred_free_guest_addrs.swap(pending_free_guest_addrs_);
      }
      free_cb = guest_heap_free_cb_;
    }
    if (free_cb) {
      for (uint32_t addr : to_free) free_cb(addr);
    }
  }
  f.ui_upload_offset = 0;
  f.upload_offset = phase_b_enabled_ ? kUiUploadBytesPerFrame : 0u;
  if (f.overflow_offset > 0u) {
    f.pooled_overflow_idle_frames = 0u;
  } else if (f.pooled_overflow_buffer) {
    if (++f.pooled_overflow_idle_frames >= 120u) {
      if (f.pooled_overflow_cpu_ptr) {
        f.pooled_overflow_buffer->Unmap(0, nullptr);
      }
      f.pooled_overflow_buffer.Reset();
      f.pooled_overflow_cpu_ptr = nullptr;
      f.pooled_overflow_gpu_base = 0;
      f.pooled_overflow_capacity = 0;
      f.pooled_overflow_idle_frames = 0;
    }
  }
  f.overflow_buffer = f.pooled_overflow_buffer.Get();
  f.overflow_cpu_ptr = f.pooled_overflow_cpu_ptr;
  f.overflow_gpu_base = f.pooled_overflow_gpu_base;
  f.overflow_offset = 0;
  f.overflow_capacity = f.pooled_overflow_capacity;
  f.occ_cursor = 0;
  f.upload_bytes.fill(0);
  f.upload_calls.fill(0);

  if (render_thread_enabled_) {
    const uint64_t seq = ++guest_frame_seq_;
    slot_last_guest_seq_[frame_index_] = seq;
    cmd_ring_.Push(CmdOp::kBeginFrame, CmdBeginFrame{frame_index_, seq}, true);
    frame_open_ = true;
    return true;
  }

  WorkerBeginFrame(frame_index_);
  if (!worker_frame_open_) return false;
  frame_open_ = true;
  return true;
}

void D3D12Backend::WorkerSetDescriptorHeapsIfChanged() {
  if (bound_heaps_valid_ || !cmd_list_ || !srv_heap_ || !sampler_heap_) return;
  ID3D12DescriptorHeap* heaps[2] = {srv_heap_.Get(), sampler_heap_.Get()};
  cmd_list_->SetDescriptorHeaps(2, heaps);
  bound_heaps_valid_ = true;
}

void D3D12Backend::SetDescriptorHeapsIfChanged() {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.PushEmpty(CmdOp::kSetDescriptorHeapsIfChanged);
    return;
  }
  WorkerSetDescriptorHeapsIfChanged();
}

void D3D12Backend::InvalidateDescriptorHeaps() {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.PushEmpty(CmdOp::kInvalidateDescriptorHeaps);
    return;
  }
  bound_heaps_valid_ = false;
}

void D3D12Backend::CmdBindBackbufferTarget(uint32_t width, uint32_t height) {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    struct CmdBindBackbufferTarget p{width, height};
    cmd_ring_.Push(CmdOp::kBindBackbufferTarget, p);
    return;
  }
  WorkerBindBackbufferTarget(width, height);
}

void D3D12Backend::CmdOMSetBackbufferTarget() {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.PushEmpty(CmdOp::kOMSetBackbufferTarget);
    return;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu_start_;
  const uint32_t bb = render_thread_enabled_ ? worker_backbuffer_index_ : backbuffer_index_;
  rtv.ptr += static_cast<SIZE_T>(bb) * rtv_stride_;
  cmd_list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
}

void D3D12Backend::CmdClearBackbufferRtv(const float rgba[4]) {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    struct CmdClearBackbufferRtv p{};
    std::memcpy(p.rgba, rgba, sizeof(p.rgba));
    cmd_ring_.Push(CmdOp::kClearBackbufferRtv, p);
    return;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_cpu_start_;
  const uint32_t bb = render_thread_enabled_ ? worker_backbuffer_index_ : backbuffer_index_;
  rtv.ptr += static_cast<SIZE_T>(bb) * rtv_stride_;
  cmd_list_->ClearRenderTargetView(rtv, rgba, 0, nullptr);
}

void D3D12Backend::CmdBeginOcclusionQuery(uint32_t frame_slot, uint32_t query_idx) {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.Push(CmdOp::kBeginQuery, CmdQuery{frame_slot, query_idx});
    return;
  }
  if (frame_slot < kFrameCount && frames_[frame_slot].occ_query_heap) {
    cmd_list_->BeginQuery(frames_[frame_slot].occ_query_heap.Get(), D3D12_QUERY_TYPE_OCCLUSION,
                          query_idx);
  }
}

void D3D12Backend::CmdEndOcclusionQuery(uint32_t frame_slot, uint32_t query_idx) {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.Push(CmdOp::kEndQuery, CmdQuery{frame_slot, query_idx});
    return;
  }
  if (frame_slot < kFrameCount && frames_[frame_slot].occ_query_heap) {
    cmd_list_->EndQuery(frames_[frame_slot].occ_query_heap.Get(), D3D12_QUERY_TYPE_OCCLUSION,
                        query_idx);
  }
}

void D3D12Backend::CmdResolveOcclusionQuery(uint32_t frame_slot, uint32_t query_idx) {
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.Push(CmdOp::kResolveQueryData, CmdQuery{frame_slot, query_idx});
    return;
  }
  if (frame_slot < kFrameCount && frames_[frame_slot].occ_query_heap &&
      frames_[frame_slot].occ_readback) {
    cmd_list_->ResolveQueryData(
        frames_[frame_slot].occ_query_heap.Get(), D3D12_QUERY_TYPE_OCCLUSION, query_idx, 1,
        frames_[frame_slot].occ_readback.Get(), static_cast<UINT64>(query_idx) * sizeof(uint64_t));
  }
}

void D3D12Backend::SubmitCallback(std::function<void(ID3D12GraphicsCommandList*)> fn) {
  if (!fn) return;
  if (render_thread_enabled_ && !t_is_replay_worker) {
    {
      std::lock_guard<std::mutex> cblock(cb_mutex_);
      cb_queue_.push_back(std::move(fn));
    }
    cmd_ring_.PushEmpty(CmdOp::kRunCallback);
    return;
  }
  fn(cmd_list_.Get());
}

void D3D12Backend::WorkerRecordArenaUpload(uint32_t slot, ID3D12Resource* dst_arena,
                                           uint64_t dst_off, ID3D12Resource* src_upload,
                                           uint64_t src_off, uint64_t bytes,
                                           bool is_new_copy_dest) {
  if (!dst_arena || !src_upload || bytes == 0 || !upload_cmd_list_) return;
  if (!upload_cmd_open_) {
    auto& f = frames_[slot];
    if (FAILED(f.upload_allocator->Reset())) return;
    if (FAILED(upload_cmd_list_->Reset(f.upload_allocator.Get(), nullptr))) return;
    upload_cmd_open_ = true;
  }
  bool seen = false;
  for (ID3D12Resource* r : upload_dirty_arenas_) {
    if (r == dst_arena) {
      seen = true;
      break;
    }
  }
  if (!seen) {
    if (!is_new_copy_dest) {
      D3D12_RESOURCE_BARRIER b{};
      b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      b.Transition.pResource = dst_arena;
      b.Transition.StateBefore = D3D12_RESOURCE_STATE_GENERIC_READ;
      b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
      b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
      upload_cmd_list_->ResourceBarrier(1, &b);
    }
    upload_dirty_arenas_.push_back(dst_arena);
  }
  upload_cmd_list_->CopyBufferRegion(dst_arena, dst_off, src_upload, src_off, bytes);
}

void D3D12Backend::RecordArenaUpload(ID3D12Resource* dst_arena, uint64_t dst_off,
                                     ID3D12Resource* src_upload, uint64_t src_off, uint64_t bytes,
                                     bool is_new_copy_dest) {
  const bool open = t_is_replay_worker ? worker_frame_open_ : frame_open_;
  if (!initialized_.load(std::memory_order_acquire) || !open || !dst_arena || !src_upload ||
      bytes == 0 || !upload_cmd_list_) {
    return;
  }
  const uint32_t slot = active_frame_slot();
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.Push(CmdOp::kRecordArenaUpload,
                   CmdRecordArenaUpload{slot, dst_arena, dst_off, src_upload, src_off,
                                        bytes, static_cast<uint8_t>(is_new_copy_dest ? 1 : 0)});
    return;
  }
  WorkerRecordArenaUpload(slot, dst_arena, dst_off, src_upload, src_off, bytes, is_new_copy_dest);
}

void D3D12Backend::WorkerRecordTextureUpload(uint32_t slot, ID3D12Resource* dst_tex,
                                             uint32_t subresource, ID3D12Resource* src_upload,
                                             uint64_t src_off, DXGI_FORMAT format, uint32_t width,
                                             uint32_t height, uint32_t row_pitch) {
  if (!dst_tex || !src_upload || !upload_cmd_list_) return;
  if (!upload_cmd_open_) {
    auto& f = frames_[slot];
    if (FAILED(f.upload_allocator->Reset())) return;
    if (FAILED(upload_cmd_list_->Reset(f.upload_allocator.Get(), nullptr))) return;
    upload_cmd_open_ = true;
  }
  D3D12_TEXTURE_COPY_LOCATION dloc{}, sloc{};
  dloc.pResource = dst_tex;
  dloc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  dloc.SubresourceIndex = subresource;
  sloc.pResource = src_upload;
  sloc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  sloc.PlacedFootprint.Offset = src_off;
  sloc.PlacedFootprint.Footprint.Format = format;
  sloc.PlacedFootprint.Footprint.Width = width;
  sloc.PlacedFootprint.Footprint.Height = height;
  sloc.PlacedFootprint.Footprint.Depth = 1;
  sloc.PlacedFootprint.Footprint.RowPitch = row_pitch;
  upload_cmd_list_->CopyTextureRegion(&dloc, 0, 0, 0, &sloc, nullptr);
}

bool D3D12Backend::RecordTextureUpload(ID3D12Resource* dst_tex, uint32_t subresource,
                                       ID3D12Resource* src_upload, uint64_t src_off,
                                       DXGI_FORMAT format, uint32_t width, uint32_t height,
                                       uint32_t row_pitch) {
  const bool open = t_is_replay_worker ? worker_frame_open_ : frame_open_;
  if (!initialized_.load(std::memory_order_acquire) || !open || !dst_tex || !src_upload ||
      !upload_cmd_list_) {
    return false;
  }
  const uint32_t slot = active_frame_slot();
  if (render_thread_enabled_ && !t_is_replay_worker) {
    cmd_ring_.Push(CmdOp::kRecordTextureUpload,
                   CmdRecordTextureUpload{slot, dst_tex, subresource, src_upload, src_off,
                                          format, width, height, row_pitch});
    return true;
  }
  WorkerRecordTextureUpload(slot, dst_tex, subresource, src_upload, src_off, format, width,
                            height, row_pitch);
  return upload_cmd_open_;
}

void D3D12Backend::WorkerFinalizeNewTextureUpload(ID3D12Resource* dst_tex) {
  if (!dst_tex || !upload_cmd_open_) return;
  upload_dirty_textures_.push_back(dst_tex);
}

void D3D12Backend::FinalizeNewTextureUpload(ID3D12Resource* dst_tex) {
  if (!dst_tex) return;
  if (render_thread_enabled_ && !t_is_replay_worker) {
    if (!frame_open_) return;
    cmd_ring_.Push(CmdOp::kFinalizeNewTextureUpload, CmdPtr{dst_tex});
    return;
  }
  WorkerFinalizeNewTextureUpload(dst_tex);
}

void D3D12Backend::WorkerEndFrameAndPresent(uint32_t /*slot*/, uint64_t guest_seq,
                                            uint64_t fence_val, bool vsync) {
  if (!worker_frame_open_) {
    queue_->Signal(fence_.Get(), fence_val);
    if (guest_seq != 0) {
      worker_done_frame_seq_.store(guest_seq, std::memory_order_release);
      NotifySyncWaiter();
    }
    return;
  }

  TransitionResource(backbuffers_[worker_backbuffer_index_].Get(),
                     D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
  {
    auto& f = frames_[active_frame_slot()];
    if (gpu_prof_enabled_ && f.ts_query_heap && f.ts_readback) {
      cmd_list_->EndQuery(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
      f.ts_used_mask |= 2u;
      if ((f.ts_used_mask & 3u) == 3u) {
        cmd_list_->ResolveQueryData(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2,
                                    f.ts_readback.Get(), 0);
      }
      for (uint32_t pair_base = 2u; pair_base <= 8u; pair_base += 2u) {
        if ((f.ts_used_mask & (3u << pair_base)) == (3u << pair_base)) {
          cmd_list_->ResolveQueryData(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, pair_base,
                                      2, f.ts_readback.Get(),
                                      static_cast<UINT64>(pair_base) * sizeof(uint64_t));
        }
      }
      if ((f.ts_used_mask & (1u << 10)) != 0u) {
        cmd_list_->ResolveQueryData(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 10, 1,
                                    f.ts_readback.Get(), 10ull * sizeof(uint64_t));
      }
      if ((f.ts_used_mask & (1u << 11)) != 0u) {
        cmd_list_->ResolveQueryData(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 11, 1,
                                    f.ts_readback.Get(), 11ull * sizeof(uint64_t));
      }
      if (f.ts_resolve_count > 0u) {
        cmd_list_->ResolveQueryData(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 12,
                                    f.ts_resolve_count * 2u, f.ts_readback.Get(),
                                    12ull * sizeof(uint64_t));
      }
      f.ts_has_pending = true;
    }
  }

  HRESULT close_hr = cmd_list_->Close();
  if (FAILED(close_hr)) {
    static int s_close_err = 0;
    if (s_close_err < 5) {
      ++s_close_err;
      const HRESULT dev_hr = device_ ? device_->GetDeviceRemovedReason() : S_OK;
      REXLOG_ERROR("D3D12Backend: cmd_list_->Close() failed 0x{:08X} (dev_reason=0x{:08X})",
                   static_cast<uint32_t>(close_hr), static_cast<uint32_t>(dev_hr));
    }
  }
  bool submit_upload_list = false;
  if (upload_cmd_open_) {
    if (!upload_dirty_arenas_.empty() || !upload_dirty_textures_.empty()) {
      upload_barriers_.clear();
      upload_barriers_.reserve(upload_dirty_arenas_.size() + upload_dirty_textures_.size());
      for (ID3D12Resource* r : upload_dirty_arenas_) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = r;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_GENERIC_READ;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        upload_barriers_.push_back(b);
      }
      for (ID3D12Resource* t : upload_dirty_textures_) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = t;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        upload_barriers_.push_back(b);
      }
      upload_cmd_list_->ResourceBarrier(static_cast<UINT>(upload_barriers_.size()),
                                        upload_barriers_.data());
    }
    const HRESULT up_close_hr = upload_cmd_list_->Close();
    upload_cmd_open_ = false;
    upload_dirty_arenas_.clear();
    upload_dirty_textures_.clear();
    if (SUCCEEDED(up_close_hr)) {
      submit_upload_list = true;
    } else {
      REXLOG_ERROR("D3D12Backend: upload_cmd_list_->Close() failed 0x{:08X}",
                   static_cast<uint32_t>(up_close_hr));
    }
  }
  {
    static int s_iq_logged = 0;
    if (s_iq_logged < 40 && info_queue_) {
      const UINT64 n = info_queue_->GetNumStoredMessages();
      for (UINT64 i = 0; i < n && s_iq_logged < 40; ++i) {
        SIZE_T len = 0;
        info_queue_->GetMessage(i, nullptr, &len);
        if (len > 0) {
          std::vector<uint8_t> buf(len);
          auto* msg = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
          if (SUCCEEDED(info_queue_->GetMessage(i, msg, &len)) &&
              (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
               msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR)) {
            ++s_iq_logged;
            REXLOG_ERROR("D3D12_DEBUG[{}]: id={} {}", s_iq_logged, static_cast<int>(msg->ID),
                         msg->pDescription ? msg->pDescription : "");
          }
        }
      }
      info_queue_->ClearStoredMessages();
      if (s_iq_logged >= 40) info_queue_.Reset();
    }
  }
  if (SUCCEEDED(close_hr)) {
    if (submit_upload_list) {
      ID3D12CommandList* lists[2] = {upload_cmd_list_.Get(), cmd_list_.Get()};
      queue_->ExecuteCommandLists(2, lists);
    } else {
      ID3D12CommandList* lists[1] = {cmd_list_.Get()};
      queue_->ExecuteCommandLists(1, lists);
    }
  } else {
    queue_->Signal(fence_.Get(), fence_val);
    worker_pending_fence_val_ = fence_val + 1u;
    worker_frame_open_ = false;
    if (guest_seq != 0) {
      worker_done_frame_seq_.store(guest_seq, std::memory_order_release);
      NotifySyncWaiter();
    }
    return;
  }

  UINT sync_interval = vsync ? 1 : 0;
  bool is_dxgi_fs = dxgi_exclusive_active_;
  UINT present_flags =
      (vsync || !allow_tearing_ || is_dxgi_fs) ? 0 : DXGI_PRESENT_ALLOW_TEARING;
  const auto p_t0 = std::chrono::steady_clock::now();
  HRESULT phr = swapchain_->Present(sync_interval, present_flags);
  if (FAILED(phr) && present_flags != 0) {
    phr = swapchain_->Present(sync_interval, 0);
  }
  if (phr == DXGI_STATUS_OCCLUDED || phr == DXGI_ERROR_INVALID_CALL ||
      phr == DXGI_ERROR_MODE_CHANGE_IN_PROGRESS) {
    verify_fullscreen_state_.store(true, std::memory_order_release);
  }
  last_present_us_.store(
      static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - p_t0)
                                .count()),
      std::memory_order_relaxed);
  if (FAILED(phr) && (phr == DXGI_ERROR_DEVICE_REMOVED || phr == DXGI_ERROR_DEVICE_RESET)) {
    static bool s_dred_logged = false;
    if (!s_dred_logged && device_) {
      s_dred_logged = true;
      const HRESULT reason = device_->GetDeviceRemovedReason();
      REXLOG_ERROR("D3D12Backend: Present failed 0x{:08X} (reason=0x{:08X})",
                   static_cast<uint32_t>(phr), static_cast<uint32_t>(reason));
      ComPtr<ID3D12DeviceRemovedExtendedData> dred;
      if (SUCCEEDED(device_.As(&dred))) {
        D3D12_DRED_PAGE_FAULT_OUTPUT pf{};
        if (SUCCEEDED(dred->GetPageFaultAllocationOutput(&pf))) {
          REXLOG_ERROR("D3D12Backend DRED: PageFaultVA=0x{:016X}", pf.PageFaultVA);
        }
        D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT ab{};
        if (SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&ab))) {
          const D3D12_AUTO_BREADCRUMB_NODE* node = ab.pHeadAutoBreadcrumbNode;
          int ni = 0;
          while (node && ni < 4) {
            const uint32_t completed = node->pLastBreadcrumbValue ? *node->pLastBreadcrumbValue : 0u;
            const uint32_t total = node->BreadcrumbCount;
            const uint32_t last_op =
                (completed > 0 && completed <= total)
                    ? static_cast<uint32_t>(node->pCommandHistory[completed - 1])
                    : 0u;
            const uint32_t next_op =
                (completed < total) ? static_cast<uint32_t>(node->pCommandHistory[completed]) : 0u;
            REXLOG_ERROR("D3D12Backend DRED node[{}]: completed={}/{} last_op={} next_op={}",
                         ni, completed, total, last_op, next_op);
            node = node->pNext;
            ++ni;
          }
        }
      }
      device_lost_.store(true, std::memory_order_release);
    }
  }

  queue_->Signal(fence_.Get(), fence_val);
  worker_pending_fence_val_ = fence_val + 1u;
  worker_frame_open_ = false;
  if (guest_seq != 0) {
    worker_done_frame_seq_.store(guest_seq, std::memory_order_release);
    NotifySyncWaiter();
  }
}

void D3D12Backend::EndFrameAndPresent(bool vsync) {
  if (!initialized_.load(std::memory_order_acquire) ||
      shutting_down_.load(std::memory_order_acquire)) {
    return;
  }
  if (!frame_open_) {
    if (!BeginFrame()) return;
  }

  // Render ImGui overlays and custom Crackdown 2 menu cursor on top of the backbuffer.
  // Draw calls go through cmd() so they serialize cleanly ahead of Present on the replay worker.
  if (!window_closing_.load(std::memory_order_acquire) &&
      ((ui_system_ && overlay_renderer_) || cursor_drawer_)) {
    CmdBindBackbufferTarget(width_, height_);
    if (ui_system_ && overlay_renderer_) {
      ui_system_->DrawOverlays(*overlay_renderer_);
    }
    if (cursor_drawer_) {
      CmdBindBackbufferTarget(width_, height_);
      const bool ui_bound = cursor_drawer_->RenderPromptGlyphs();
      cursor_drawer_->RenderCustomCursor(ui_bound);
    }
  }
  if (graphics_system_) {
    graphics_system_->ReportFrame();
  }

  const uint64_t fval = next_fence_value_.fetch_add(1u, std::memory_order_relaxed);
  frames_[frame_index_].fence_value = fval;
  if (render_thread_enabled_) {
    cmd_ring_.Push(CmdOp::kEndFrameAndPresent,
                   CmdEndFrameAndPresent{frame_index_, guest_frame_seq_, fval,
                                         static_cast<uint8_t>(vsync ? 1 : 0)},
                   true);
  } else {
    WorkerEndFrameAndPresent(frame_index_, 0u, fval, vsync);
  }
  frame_index_ = (frame_index_ + 1) % kFrameCount;
  frame_open_ = false;
}

uint32_t D3D12Backend::AllocateOcclusionQuery(uint32_t& out_frame_idx, uint64_t& out_fence) {
  if (!t_is_replay_worker && !frame_open_ && !BeginFrame()) return UINT32_MAX;
  if (t_is_replay_worker && !worker_frame_open_) return UINT32_MAX;
  const uint32_t slot_idx = active_frame_slot();
  auto& f = frames_[slot_idx];
  if (!f.occ_query_heap || !f.occ_readback || f.occ_cursor >= kOcclusionQueryCapacity) {
    return UINT32_MAX;
  }
  const uint32_t slot = f.occ_cursor++;
  out_frame_idx = slot_idx;
  out_fence = pending_fence_value();
  return slot;
}

bool D3D12Backend::TryReadOcclusionQuery(uint32_t frame_idx, uint32_t slot, uint64_t fence_val,
                                         uint64_t& out_samples) const {
  if (!fence_ || frame_idx >= kFrameCount || slot >= kOcclusionQueryCapacity) return false;
  if (GetCompletedFenceValue(fence_val) < fence_val) return false;
  const auto& f = frames_[frame_idx];
  if (!f.occ_cpu_ptr) return false;
  out_samples = f.occ_cpu_ptr[slot];
  return true;
}

UploadAllocation D3D12Backend::AllocateUpload(uint32_t size, uint32_t alignment, UploadTag tag) {
  UploadAllocation out{};
  if (!initialized_.load(std::memory_order_acquire) || size == 0) return out;
  // Keep a 4 KB mapped safety tail at the end of every upload buffer so trimmed root CBVs
  // bound to shaders declaring float4 g_C[256] can never trigger an OOB GPU prefetch fault.
  constexpr uint32_t kCbTailGuardBytes = 4096u;
  const bool on_worker = t_is_replay_worker;
  auto& f = frames_[active_frame_slot()];
  const size_t ti = std::min<size_t>(static_cast<size_t>(tag),
                                     static_cast<size_t>(UploadTag::kCount) - 1u);
  if (phase_b_enabled_ && !on_worker) {
    const uint32_t ui_aligned = (f.ui_upload_offset + alignment - 1u) & ~(alignment - 1u);
    if (ui_aligned + size <= kUiUploadBytesPerFrame) {
      out.cpu_ptr = f.upload_cpu_ptr + ui_aligned;
      out.gpu_addr = f.upload_gpu_base + ui_aligned;
      out.offset = ui_aligned;
      out.size = size;
      out.buffer = f.upload_buffer.Get();
      f.ui_upload_offset = ui_aligned + size;
      return out;
    }
  } else {
    f.upload_bytes[ti] += size;
    ++f.upload_calls[ti];
    const uint32_t aligned = (f.upload_offset + alignment - 1u) & ~(alignment - 1u);
    if (aligned + size + kCbTailGuardBytes <= upload_ring_bytes_) {
      out.cpu_ptr = f.upload_cpu_ptr + aligned;
      out.gpu_addr = f.upload_gpu_base + aligned;
      out.offset = aligned;
      out.size = size;
      out.buffer = f.upload_buffer.Get();
      f.upload_offset = aligned + size;
      return out;
    }
  }
  // Overflow fallback (rare burst >248 MB/frame or UI >8 MB/frame).
  std::lock_guard<std::mutex> olock(upload_overflow_mutex_);
  uint32_t ov_aligned =
      f.overflow_buffer ? ((f.overflow_offset + alignment - 1u) & ~(alignment - 1u)) : 0u;
  if (!f.overflow_buffer || ov_aligned + size + kCbTailGuardBytes > f.overflow_capacity) {
    constexpr uint32_t kOverflowChunkBytes = 64u * 1024u * 1024u;
    const uint32_t chunk_bytes = std::max(kOverflowChunkBytes, size + kCbTailGuardBytes);
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = chunk_bytes;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> chunk;
    if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                IID_PPV_ARGS(&chunk)))) {
      return out;
    }
    D3D12_RANGE rr{0, 0};
    void* mapped = nullptr;
    if (FAILED(chunk->Map(0, &rr, &mapped))) return out;
    f.overflow_buffer = chunk.Get();
    f.overflow_cpu_ptr = static_cast<uint8_t*>(mapped);
    f.overflow_gpu_base = chunk->GetGPUVirtualAddress();
    f.overflow_offset = 0;
    f.overflow_capacity = chunk_bytes;
    if (!f.pooled_overflow_buffer || chunk_bytes > f.pooled_overflow_capacity) {
      if (f.pooled_overflow_buffer) {
        // Still referenced by earlier draws in this same frame; retire safely with the frame.
        f.transient_resources.push_back(std::move(f.pooled_overflow_buffer));
      }
      f.pooled_overflow_buffer = std::move(chunk);
      f.pooled_overflow_cpu_ptr = f.overflow_cpu_ptr;
      f.pooled_overflow_gpu_base = f.overflow_gpu_base;
      f.pooled_overflow_capacity = chunk_bytes;
      f.pooled_overflow_idle_frames = 0u;
    } else {
      f.transient_resources.push_back(std::move(chunk));
    }
    ov_aligned = 0;
    static int s_overflow_warns = 0;
    if (s_overflow_warns < 10) {
      ++s_overflow_warns;
      const auto mb = [&](UploadTag t) -> double {
        return static_cast<double>(f.upload_bytes[static_cast<size_t>(t)]) / (1024.0 * 1024.0);
      };
      REXLOG_INFO(
          "D3D12Backend: allocated {} MB upload overflow chunk (primary={} MB, req={}, "
          "tex={:.1f}MB vf_s={:.1f}MB vf_d={:.1f}MB vf_d_n={} vb_s={:.1f}MB vb_d={:.1f}MB ib={:.1f}MB oth={:.1f}MB)",
          chunk_bytes / (1024u * 1024u), upload_ring_bytes_ / (1024u * 1024u), size,
          mb(UploadTag::kTex), mb(UploadTag::kVfStatic), mb(UploadTag::kVfDyn),
          f.upload_calls[static_cast<size_t>(UploadTag::kVfDyn)],
          mb(UploadTag::kVbStatic), mb(UploadTag::kVbDyn), mb(UploadTag::kIb),
          mb(UploadTag::kOther));
    }
  }
  out.cpu_ptr = f.overflow_cpu_ptr + ov_aligned;
  out.gpu_addr = f.overflow_gpu_base + ov_aligned;
  out.offset = ov_aligned;
  out.size = size;
  out.buffer = f.overflow_buffer;
  f.overflow_offset = ov_aligned + size;
  return out;
}

DescriptorHandle D3D12Backend::AllocateSrv() {
  DescriptorHandle h{};
  uint32_t idx = UINT32_MAX;
  if (!free_srv_indices_.empty()) {
    idx = free_srv_indices_.back();
    free_srv_indices_.pop_back();
  } else if (next_srv_index_ < kSrvHeapCapacity) {
    idx = next_srv_index_++;
  }
  if (idx == UINT32_MAX) return h;
  h.index = idx;
  h.cpu = srv_cpu_start_;
  h.cpu.ptr += static_cast<SIZE_T>(idx) * srv_stride_;
  h.gpu = srv_gpu_start_;
  h.gpu.ptr += static_cast<UINT64>(idx) * srv_stride_;
  return h;
}

void D3D12Backend::FreeSrv(uint32_t index) {
  if (index >= kSrvHeapCapacity) return;
  if (render_thread_enabled_ && initialized_.load(std::memory_order_acquire)) {
    if (t_is_replay_worker) {
      frames_[worker_frame_slot_].deferred_free_srvs.push_back(index);
      return;
    }
    if (frame_open_ && !phase_b_enabled_) {
      frames_[frame_index_].deferred_free_srvs.push_back(index);
    } else {
      std::lock_guard<std::mutex> plock(pending_res_mutex_);
      pending_free_srvs_.push_back(index);
    }
    return;
  }
  free_srv_indices_.push_back(index);
}

DescriptorHandle D3D12Backend::AllocateSampler() {
  DescriptorHandle h{};
  if (next_sampler_index_ >= kSamplerHeapCapacity) return h;
  uint32_t idx = next_sampler_index_++;
  h.index = idx;
  h.cpu = sampler_cpu_start_;
  h.cpu.ptr += static_cast<SIZE_T>(idx) * sampler_stride_;
  h.gpu = sampler_gpu_start_;
  h.gpu.ptr += static_cast<UINT64>(idx) * sampler_stride_;
  return h;
}

DescriptorHandle D3D12Backend::AllocateRtv() {
  DescriptorHandle h{};
  if (next_rtv_index_ >= kRtvHeapCapacity) return h;
  uint32_t idx = next_rtv_index_++;
  h.index = idx;
  h.cpu = rtv_cpu_start_;
  h.cpu.ptr += static_cast<SIZE_T>(idx) * rtv_stride_;
  return h;
}

DescriptorHandle D3D12Backend::AllocateDsv() {
  DescriptorHandle h{};
  if (next_dsv_index_ >= kDsvHeapCapacity) return h;
  uint32_t idx = next_dsv_index_++;
  h.index = idx;
  h.cpu = dsv_cpu_start_;
  h.cpu.ptr += static_cast<SIZE_T>(idx) * dsv_stride_;
  return h;
}

D3D12_CPU_DESCRIPTOR_HANDLE D3D12Backend::current_backbuffer_rtv() const {
  D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_cpu_start_;
  h.ptr += static_cast<SIZE_T>(backbuffer_index_) * rtv_stride_;
  return h;
}

void D3D12Backend::TransitionResources(const D3D12_RESOURCE_BARRIER* barriers, uint32_t count) {
  if (!barriers || count == 0u) return;
  if (render_thread_enabled_ && !t_is_replay_worker) {
    uint32_t off = 0u;
    while (off < count) {
      const uint32_t n = std::min<uint32_t>(count - off, 8u);
      cmd_recorder_.ResourceBarrier(n, barriers + off);
      off += n;
    }
    return;
  }
  if (gpu_prof_enabled_) {
    auto& f = frames_[active_frame_slot()];
    ++f.prof_barrier_calls;
    f.prof_barriers += count;
  }
  cmd_list_->ResourceBarrier(count, barriers);
}

void D3D12Backend::TransitionResource(ID3D12Resource* res, D3D12_RESOURCE_STATES before,
                                      D3D12_RESOURCE_STATES after) {
  if (!res || before == after) return;
  D3D12_RESOURCE_BARRIER b{};
  b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  b.Transition.pResource = res;
  b.Transition.StateBefore = before;
  b.Transition.StateAfter = after;
  b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  TransitionResources(&b, 1u);
}

void D3D12Backend::GpuProfMark(GpuProfMarkId mark) {
  if (!gpu_prof_enabled_ || !worker_frame_open_ || !cmd_list_) return;
  auto& f = frames_[active_frame_slot()];
  if (!f.ts_query_heap || !f.ts_readback) return;
  const uint32_t idx = static_cast<uint32_t>(mark);
  if (idx >= 12u) return;
  cmd_list_->EndQuery(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, idx);
  f.ts_used_mask |= (1u << idx);
}

uint32_t D3D12Backend::GpuProfBeginResolve(uint8_t kind) {
  if (!gpu_prof_enabled_ || !worker_frame_open_ || !cmd_list_) return UINT32_MAX;
  auto& f = frames_[active_frame_slot()];
  if (kind == 1u) ++f.prof_res_copy;
  else if (kind == 2u) ++f.prof_res_blit;
  else ++f.prof_res_other;
  if (!f.ts_query_heap || !f.ts_readback || f.ts_resolve_count >= kMaxTimedResolves) {
    return UINT32_MAX;
  }
  const uint32_t idx = f.ts_resolve_count++;
  f.ts_resolve_kind[idx] = kind;
  cmd_list_->EndQuery(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 12u + idx * 2u);
  return idx;
}

void D3D12Backend::GpuProfEndResolve(uint32_t idx) {
  if (idx == UINT32_MAX || !gpu_prof_enabled_ || !worker_frame_open_ || !cmd_list_) return;
  auto& f = frames_[active_frame_slot()];
  if (!f.ts_query_heap || idx >= kMaxTimedResolves) return;
  cmd_list_->EndQuery(f.ts_query_heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 13u + idx * 2u);
}

void D3D12Backend::GpuProfAddDraw(bool is_shadow, bool is_depth_only, bool is_full_res,
                                  bool is_half_res) {
  if (!gpu_prof_enabled_) return;
  auto& f = frames_[active_frame_slot()];
  ++f.prof_draws;
  if (is_shadow) ++f.prof_shadow_draws;
  else if (is_depth_only) ++f.prof_depth_draws;
  else if (is_full_res) ++f.prof_full_draws;
  else if (is_half_res) ++f.prof_half_draws;
}

void D3D12Backend::GpuProfAddBarrierCall(uint32_t count) {
  if (!gpu_prof_enabled_) return;
  auto& f = frames_[active_frame_slot()];
  ++f.prof_barrier_calls;
  f.prof_barriers += count;
}

void D3D12Backend::GpuProfAddResolveSkipped() {
  if (!gpu_prof_enabled_) return;
  ++frames_[active_frame_slot()].prof_res_skip;
}

void D3D12Backend::GpuProfRecordAoAaCpu(uint64_t aoaa_us) {
  if (!gpu_prof_enabled_) return;
  frames_[active_frame_slot()].prof_aoaa_cpu_us += aoaa_us;
}

void D3D12Backend::GpuProfRecordGuestSwap(uint64_t guest_work_us, uint64_t drain_wait_us,
                                          uint64_t guest_pre_draw_us,
                                          uint64_t guest_draw_span_us) {
  if (!gpu_prof_enabled_) return;
  prof_guest_ms_ += static_cast<double>(guest_work_us) / 1000.0;
  prof_guest_pre_ms_ += static_cast<double>(guest_pre_draw_us) / 1000.0;
  prof_guest_draw_ms_ += static_cast<double>(guest_draw_span_us) / 1000.0;
  prof_drain_ms_ += static_cast<double>(drain_wait_us) / 1000.0;
}

void D3D12Backend::GpuProfRecordReplayTime(uint64_t replay_us) {
  if (!gpu_prof_enabled_) return;
  frames_[active_frame_slot()].prof_replay_us += replay_us;
}

void D3D12Backend::TrackFrameResource(ComPtr<ID3D12Resource> res) {
  if (!res) return;
  if (t_is_replay_worker && render_thread_enabled_) {
    frames_[worker_frame_slot_].transient_resources.push_back(std::move(res));
    return;
  }
  if (frame_open_ && !phase_b_enabled_) {
    frames_[frame_index_].transient_resources.push_back(std::move(res));
  } else if (render_thread_enabled_) {
    std::lock_guard<std::mutex> plock(pending_res_mutex_);
    pending_transient_resources_.push_back(std::move(res));
  } else {
    const uint32_t slot = (frame_index_ + kFrameCount - 1u) % kFrameCount;
    frames_[slot].transient_resources.push_back(std::move(res));
  }
}

}  // namespace crackdown2::renderer
