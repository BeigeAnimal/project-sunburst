#include "renderer/d3d12_backend.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include <rex/logging/macros.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/presenter.h>

namespace crackdown2::renderer {

namespace {
class NativeD3D12UIDrawContext : public rex::ui::AppUIDrawContext {
 public:
  NativeD3D12UIDrawContext(uint32_t width, uint32_t height, ID3D12GraphicsCommandList* cmd_list)
      : rex::ui::AppUIDrawContext(width, height), cmd_list_(cmd_list) {}
  ID3D12GraphicsCommandList* cmd_list() const { return cmd_list_; }

 private:
  ID3D12GraphicsCommandList* cmd_list_;
};
}  // namespace

D3D12Backend& D3D12Backend::Instance() {
  static D3D12Backend instance;
  return instance;
}

D3D12Backend::~D3D12Backend() { Shutdown(); }

void D3D12Backend::SetPendingWindow(HWND hwnd, uint32_t width, uint32_t height) {
  std::lock_guard<std::mutex> lock(mutex_);
  hwnd_ = hwnd;
  if (width > 0) width_ = width;
  if (height > 0) height_ = height;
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

  HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_));
  if (FAILED(hr)) {
    REXLOG_ERROR("D3D12Backend: CreateDXGIFactory2 failed: 0x{:08X}", static_cast<uint32_t>(hr));
    return false;
  }

  // Opt-in D3D12 debug layer via CD2_D3D12_DEBUG=1 (off by default for full 60 FPS).
  if (const char* dbg = std::getenv("CD2_D3D12_DEBUG"); dbg && dbg[0] == '1') {
    ComPtr<ID3D12Debug> debug_ctrl;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug_ctrl)))) {
      debug_ctrl->EnableDebugLayer();
      REXLOG_INFO("D3D12Backend: debug layer enabled");
    }
  }
  // Enable DRED (Device Removed Extended Data) auto-breadcrumbs & page-fault reporting
  // before device creation so any GPU hang/fault logs the exact offending op & VA.
  {
    ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred_settings;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&dred_settings)))) {
      dred_settings->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred_settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    }
  }

  // Pick first hardware adapter supporting D3D12 feature level 12_0 (fallback 11_0).
  ComPtr<IDXGIAdapter1> adapter;
  for (UINT i = 0; factory_->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
    DXGI_ADAPTER_DESC1 desc{};
    adapter->GetDesc1(&desc);
    if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) {
      adapter.Reset();
      continue;
    }
    if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)))) {
      break;
    }
    if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) {
      break;
    }
    adapter.Reset();
  }
  if (!device_) {
    hr = D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_));
    if (FAILED(hr)) {
      REXLOG_ERROR("D3D12Backend: D3D12CreateDevice failed: 0x{:08X}", static_cast<uint32_t>(hr));
      return false;
    }
  }

  D3D12_COMMAND_QUEUE_DESC qdesc{};
  qdesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
  qdesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
  hr = device_->CreateCommandQueue(&qdesc, IID_PPV_ARGS(&queue_));
  if (FAILED(hr)) {
    REXLOG_ERROR("D3D12Backend: CreateCommandQueue failed: 0x{:08X}", static_cast<uint32_t>(hr));
    return false;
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

  ComPtr<IDXGISwapChain1> sc1;
  hr = factory_->CreateSwapChainForHwnd(queue_.Get(), hwnd_, &scd, nullptr, nullptr, &sc1);
  if (FAILED(hr)) {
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

    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = kUploadRingBytesPerFrame;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                          nullptr, IID_PPV_ARGS(&frames_[i].upload_buffer));
    if (FAILED(hr)) return false;

    D3D12_RANGE read_range{0, 0};
    hr = frames_[i].upload_buffer->Map(0, &read_range, reinterpret_cast<void**>(&frames_[i].upload_cpu_ptr));
    if (FAILED(hr)) return false;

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
  }

  hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames_[0].allocator.Get(), nullptr,
                                  IID_PPV_ARGS(&cmd_list_));
  if (FAILED(hr)) return false;
  cmd_list_->Close();

  hr = device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
  if (FAILED(hr)) return false;
  fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);

  if (!CreateXenosRootSignature()) return false;

  initialized_.store(true, std::memory_order_release);
  REXLOG_INFO("D3D12Backend: initialized native D3D12 renderer ({}x{})", width_, height_);
  return true;
}

void D3D12Backend::Shutdown() {
  shutting_down_.store(true, std::memory_order_release);
  std::lock_guard<std::mutex> lock(mutex_);
  if (!initialized_.exchange(false, std::memory_order_acq_rel)) return;

  if (queue_ && fence_ && fence_event_) {
    const uint64_t val = next_fence_value_++;
    queue_->Signal(fence_.Get(), val);
    if (fence_->GetCompletedValue() < val) {
      fence_->SetEventOnCompletion(val, fence_event_);
      WaitForSingleObject(fence_event_, INFINITE);
    }
  }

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
    f.transient_resources.clear();
    f.upload_buffer.Reset();
    f.allocator.Reset();
  }
  ReleaseSwapChainResources();
  xenos_root_sig_.Reset();
  cmd_list_.Reset();
  swapchain_.Reset();
  srv_heap_.Reset();
  sampler_heap_.Reset();
  rtv_heap_.Reset();
  dsv_heap_.Reset();
  fence_.Reset();
  if (fence_event_) {
    CloseHandle(fence_event_);
    fence_event_ = nullptr;
  }
  queue_.Reset();
  device_.Reset();
  factory_.Reset();
  frame_open_ = false;
}

bool D3D12Backend::CreateSwapChainResources() {
  D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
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

void D3D12Backend::ApplyPendingResize() {
  uint32_t nw = pending_width_.exchange(0, std::memory_order_relaxed);
  uint32_t nh = pending_height_.exchange(0, std::memory_order_relaxed);
  if (nw == 0 || nh == 0 || (nw == width_ && nh == height_)) return;

  WaitForGpuIdle();
  ReleaseSwapChainResources();
  HRESULT hr = swapchain_->ResizeBuffers(kFrameCount, nw, nh, DXGI_FORMAT_R8G8B8A8_UNORM,
                                         DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING);
  if (FAILED(hr)) {
    hr = swapchain_->ResizeBuffers(kFrameCount, nw, nh, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
  }
  if (SUCCEEDED(hr)) {
    width_ = nw;
    height_ = nh;
    backbuffer_index_ = swapchain_->GetCurrentBackBufferIndex();
    CreateSwapChainResources();
  }
}

void D3D12Backend::WaitForFrame(uint32_t frame_idx) {
  const uint64_t val = frames_[frame_idx].fence_value;
  if (val != 0 && fence_->GetCompletedValue() < val) {
    fence_->SetEventOnCompletion(val, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
  }
}

void D3D12Backend::WaitForGpuIdle() {
  if (!queue_ || !fence_ || !fence_event_) return;
  const uint64_t val = next_fence_value_++;
  queue_->Signal(fence_.Get(), val);
  if (fence_->GetCompletedValue() < val) {
    fence_->SetEventOnCompletion(val, fence_event_);
    WaitForSingleObject(fence_event_, INFINITE);
  }
}

bool D3D12Backend::BeginFrame() {
  if (!EnsureInitialized()) return false;
  if (frame_open_) return true;

  ApplyPendingResize();
  WaitForFrame(frame_index_);

  auto& f = frames_[frame_index_];
  f.transient_resources.clear();
  f.upload_offset = 0;
  f.occ_cursor = 0;
  f.allocator->Reset();
  cmd_list_->Reset(f.allocator.Get(), nullptr);

  ID3D12DescriptorHeap* heaps[2] = {srv_heap_.Get(), sampler_heap_.Get()};
  cmd_list_->SetDescriptorHeaps(2, heaps);

  backbuffer_index_ = swapchain_->GetCurrentBackBufferIndex();
  TransitionResource(backbuffers_[backbuffer_index_].Get(), D3D12_RESOURCE_STATE_PRESENT,
                     D3D12_RESOURCE_STATE_RENDER_TARGET);

  frame_open_ = true;
  return true;
}

void D3D12Backend::EndFrameAndPresent(bool vsync) {
  if (!initialized_.load(std::memory_order_acquire)) return;
  if (!frame_open_) {
    if (!BeginFrame()) return;
  }

  // Render detached ImGui overlay on top of the backbuffer
  if (imgui_drawer_) {
    auto rtv = current_backbuffer_rtv();
    cmd_list_->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_), 0.0f, 1.0f};
    D3D12_RECT sc{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    cmd_list_->RSSetViewports(1, &vp);
    cmd_list_->RSSetScissorRects(1, &sc);
    NativeD3D12UIDrawContext ui_ctx(width_, height_, cmd_list_.Get());
    imgui_drawer_->Draw(ui_ctx);
  }

  TransitionResource(backbuffers_[backbuffer_index_].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                     D3D12_RESOURCE_STATE_PRESENT);

  HRESULT close_hr = cmd_list_->Close();
  if (FAILED(close_hr)) {
    static int s_close_err = 0;
    if (s_close_err < 5) {
      ++s_close_err;
      REXLOG_ERROR("D3D12Backend: cmd_list_->Close() failed 0x{:08X}", static_cast<uint32_t>(close_hr));
    }
  }
  {
    static int s_iq_logged = 0;
    ComPtr<ID3D12InfoQueue> iq;
    if (s_iq_logged < 40 && device_ && SUCCEEDED(device_.As(&iq))) {
      const UINT64 n = iq->GetNumStoredMessages();
      for (UINT64 i = 0; i < n && s_iq_logged < 40; ++i) {
        SIZE_T len = 0;
        iq->GetMessage(i, nullptr, &len);
        if (len > 0) {
          std::vector<uint8_t> buf(len);
          auto* msg = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
          if (SUCCEEDED(iq->GetMessage(i, msg, &len)) &&
              (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
               msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR)) {
            ++s_iq_logged;
            REXLOG_ERROR("D3D12_DEBUG[{}]: id={} {}", s_iq_logged, static_cast<int>(msg->ID),
                         msg->pDescription ? msg->pDescription : "");
          }
        }
      }
      iq->ClearStoredMessages();
    }
  }
  ID3D12CommandList* lists[1] = {cmd_list_.Get()};
  queue_->ExecuteCommandLists(1, lists);

  UINT sync_interval = vsync ? 1 : 0;
  UINT present_flags = vsync ? 0 : DXGI_PRESENT_ALLOW_TEARING;
  HRESULT phr = swapchain_->Present(sync_interval, present_flags);
  if (FAILED(phr)) {
    phr = swapchain_->Present(sync_interval, 0);
  }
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
    }
  }

  const uint64_t val = next_fence_value_++;
  queue_->Signal(fence_.Get(), val);
  frames_[frame_index_].fence_value = val;
  frame_index_ = (frame_index_ + 1) % kFrameCount;
  frame_open_ = false;
}

uint32_t D3D12Backend::AllocateOcclusionQuery(uint32_t& out_frame_idx, uint64_t& out_fence) {
  if (!frame_open_ && !BeginFrame()) return UINT32_MAX;
  auto& f = frames_[frame_index_];
  if (!f.occ_query_heap || !f.occ_readback || f.occ_cursor >= kOcclusionQueryCapacity) {
    return UINT32_MAX;
  }
  const uint32_t slot = f.occ_cursor++;
  out_frame_idx = frame_index_;
  out_fence = next_fence_value_;
  return slot;
}

bool D3D12Backend::TryReadOcclusionQuery(uint32_t frame_idx, uint32_t slot, uint64_t fence_val,
                                         uint64_t& out_samples) const {
  if (!fence_ || frame_idx >= kFrameCount || slot >= kOcclusionQueryCapacity) return false;
  if (fence_->GetCompletedValue() < fence_val) return false;
  const auto& f = frames_[frame_idx];
  if (!f.occ_cpu_ptr) return false;
  out_samples = f.occ_cpu_ptr[slot];
  return true;
}

UploadAllocation D3D12Backend::AllocateUpload(uint32_t size, uint32_t alignment) {
  UploadAllocation out{};
  if (!initialized_.load(std::memory_order_acquire) || size == 0) return out;
  auto& f = frames_[frame_index_];
  const uint32_t aligned = (f.upload_offset + alignment - 1) & ~(alignment - 1);
  if (aligned + size > kUploadRingBytesPerFrame) {
    static int s_overflow_warns = 0;
    if (s_overflow_warns < 10) {
      ++s_overflow_warns;
      REXLOG_WARN("D3D12Backend: upload ring overflow (used={} req={} cap={}), using slow transient buffer",
                  aligned, size, kUploadRingBytesPerFrame);
    }
    // Fallback: allocate a transient committed upload buffer for oversized transfers
    D3D12_HEAP_PROPERTIES hp{};
    hp.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = size;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> tmp;
    if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd,
                                                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                IID_PPV_ARGS(&tmp)))) {
      return out;
    }
    D3D12_RANGE rr{0, 0};
    void* mapped = nullptr;
    if (FAILED(tmp->Map(0, &rr, &mapped))) return out;
    out.cpu_ptr = mapped;
    out.gpu_addr = tmp->GetGPUVirtualAddress();
    out.offset = 0;
    out.size = size;
    out.buffer = tmp.Get();
    f.transient_resources.push_back(std::move(tmp));
    return out;
  }

  out.cpu_ptr = f.upload_cpu_ptr + aligned;
  out.gpu_addr = f.upload_buffer->GetGPUVirtualAddress() + aligned;
  out.offset = aligned;
  out.size = size;
  out.buffer = f.upload_buffer.Get();
  f.upload_offset = aligned + size;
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
  h.cpu = srv_heap_->GetCPUDescriptorHandleForHeapStart();
  h.cpu.ptr += static_cast<SIZE_T>(idx) * srv_stride_;
  h.gpu = srv_heap_->GetGPUDescriptorHandleForHeapStart();
  h.gpu.ptr += static_cast<UINT64>(idx) * srv_stride_;
  return h;
}

void D3D12Backend::FreeSrv(uint32_t index) {
  if (index < kSrvHeapCapacity) free_srv_indices_.push_back(index);
}

DescriptorHandle D3D12Backend::AllocateSampler() {
  DescriptorHandle h{};
  if (next_sampler_index_ >= kSamplerHeapCapacity) return h;
  uint32_t idx = next_sampler_index_++;
  h.index = idx;
  h.cpu = sampler_heap_->GetCPUDescriptorHandleForHeapStart();
  h.cpu.ptr += static_cast<SIZE_T>(idx) * sampler_stride_;
  h.gpu = sampler_heap_->GetGPUDescriptorHandleForHeapStart();
  h.gpu.ptr += static_cast<UINT64>(idx) * sampler_stride_;
  return h;
}

DescriptorHandle D3D12Backend::AllocateRtv() {
  DescriptorHandle h{};
  if (next_rtv_index_ >= kRtvHeapCapacity) return h;
  uint32_t idx = next_rtv_index_++;
  h.index = idx;
  h.cpu = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
  h.cpu.ptr += static_cast<SIZE_T>(idx) * rtv_stride_;
  return h;
}

DescriptorHandle D3D12Backend::AllocateDsv() {
  DescriptorHandle h{};
  if (next_dsv_index_ >= kDsvHeapCapacity) return h;
  uint32_t idx = next_dsv_index_++;
  h.index = idx;
  h.cpu = dsv_heap_->GetCPUDescriptorHandleForHeapStart();
  h.cpu.ptr += static_cast<SIZE_T>(idx) * dsv_stride_;
  return h;
}

D3D12_CPU_DESCRIPTOR_HANDLE D3D12Backend::current_backbuffer_rtv() const {
  D3D12_CPU_DESCRIPTOR_HANDLE h = rtv_heap_->GetCPUDescriptorHandleForHeapStart();
  h.ptr += static_cast<SIZE_T>(backbuffer_index_) * rtv_stride_;
  return h;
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
  cmd_list_->ResourceBarrier(1, &b);
}

void D3D12Backend::TrackFrameResource(ComPtr<ID3D12Resource> res) {
  if (!res) return;
  const uint32_t slot = frame_open_ ? frame_index_ : ((frame_index_ + kFrameCount - 1u) % kFrameCount);
  frames_[slot].transient_resources.push_back(std::move(res));
}

}  // namespace crackdown2::renderer
