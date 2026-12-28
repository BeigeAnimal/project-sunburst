#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "agent_project.h"
#include "bone_mapper.h"
#include "game_anims.h"

namespace agent_builder {

using Microsoft::WRL::ComPtr;

struct PreviewOptions {
  int active_tier = 0;  // 0..4 (L1..L5)
  PreviewPose pose = PreviewPose::kAPose;
  const GameAnimLibrary* game_anims = nullptr;
  int game_anim_index = -1;
  bool show_skeleton = true;
  bool show_grid = true;
  bool wireframe = false;
  int ref_agent_mode = 0;        // 0=Off, 1=Overlay at origin, 2=Beside (-0.95m X)
  int highlight_champ1_bone = -1;  // -1 = none, 0..53 = gold highlight in 3D skeleton
  bool show_bendy_bones = false;   // Draw live simulated Bendy Bone chains
  int selected_bendy_profile = -1; // -1 = none, else highlight profile chains + radii
  bool bendy_sim_enabled = true;   // Live physics sim in preview viewport
  float tint_rgb[3]{0.15f, 0.45f, 0.90f};
  float bg_color[3]{0.110f, 0.114f, 0.149f};  // Viewport clear color (#1C1D26)
  bool override_morphs = false;
  // keyed by (source_idx << 32) | (mesh_idx << 16) | target_id
  std::unordered_map<uint64_t, float> morph_overrides;
};

struct PreviewCamera {
  float yaw_rad = 0.35f;
  float pitch_rad = 0.14f;
  float distance = 3.1f;
  float target[3]{0.0f, 0.95f, 0.0f};
};

class D3D12PreviewApp {
 public:
  bool Initialize(HWND hwnd, uint32_t width, uint32_t height, std::string& err);
  void Shutdown();
  void ResizeSwapchain(uint32_t width, uint32_t height);

  // Marks baked meshes/textures dirty so GPU buffers reload before next frame.
  void InvalidateMeshes() { meshes_dirty_ = true; }
  void InvalidateTextures() { textures_dirty_ = true; }

  // Thumbnail GPU preview & live viewport capture.
  void SetThumbnailImage(const RgbaImage& img);
  void ClearThumbnailImage();
  bool HasThumbnail() const { return thumbnail_tex_.srv.valid() && !clear_thumb_; }
  D3D12_GPU_DESCRIPTOR_HANDLE GetThumbnailGpuHandle() const { return thumbnail_tex_.srv.gpu; }
  D3D12_GPU_DESCRIPTOR_HANDLE GetMaterialTexGpuHandle(int mat_idx, TexUsage usage) const;
  bool CapturePreviewRgba(RgbaImage& out_img, std::string& err);

  // Renders the 3D preview into the offscreen RT and returns its ImGui texture handle.
  D3D12_GPU_DESCRIPTOR_HANDLE RenderPreview(const AgentProject& proj, const PreviewOptions& opts,
                                            const PreviewCamera& cam, uint32_t vp_w, uint32_t vp_h,
                                            float time_sec, float dt_sec = 0.016f);

  void ResetBendySim() { bendy_sim_.Reset(); }
  void TriggerBendyImpulse(float ix, float iy, float iz) { bendy_sim_.AddImpulse(ix, iy, iz); }

  // Presents ImGui frame to swapchain.
  void BeginFrame();
  void EndFrameAndPresent(ID3D12GraphicsCommandList* cmd);
  void PresentFrame();

  ID3D12Device* device() const { return device_.Get(); }
  ID3D12CommandQueue* queue() const { return queue_.Get(); }
  ID3D12GraphicsCommandList* cmd_list() const { return cmd_list_.Get(); }
  ID3D12DescriptorHeap* srv_heap() const { return srv_heap_.Get(); }
  uint32_t frame_index() const { return frame_index_; }
  static constexpr uint32_t kNumFrames = 2u;

  // Simple descriptor slot allocator shared with ImGui_ImplDX12.
  bool AllocSrv(D3D12_CPU_DESCRIPTOR_HANDLE& out_cpu, D3D12_GPU_DESCRIPTOR_HANDLE& out_gpu);
  void FreeSrv(D3D12_CPU_DESCRIPTOR_HANDLE cpu);

 private:
  struct SrvSlot {
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    uint32_t index = UINT32_MAX;
    bool valid() const { return index != UINT32_MAX; }
  };

  struct GpuTex {
    ComPtr<ID3D12Resource> res;
    SrvSlot srv{};
    SrvSlot ui_srv{};  // Optional UNORM view for sRGB textures displayed directly in ImGui.
  };

  struct GpuMesh {
    ComPtr<ID3D12Resource> vb;
    ComPtr<ID3D12Resource> ib;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    D3D12_INDEX_BUFFER_VIEW ibv{};
    std::vector<BakedVertex> morphed_cpu;
    bool ready = false;
  };

  struct PsoKey {
    uint8_t alpha_mode = 0;
    uint8_t double_sided = 0;
    uint8_t wireframe = 0;
    uint8_t outline = 0;
    bool operator==(const PsoKey& o) const {
      return alpha_mode == o.alpha_mode && double_sided == o.double_sided &&
             wireframe == o.wireframe && outline == o.outline;
    }
  };
  struct PsoKeyHash {
    size_t operator()(const PsoKey& k) const {
      return static_cast<size_t>(k.alpha_mode | (k.double_sided << 2) | (k.wireframe << 3) |
                                 (k.outline << 4));
    }
  };

  void WaitForGpu();
  bool CreatePipeline(std::string& err);
  bool EnsurePreviewRt(uint32_t w, uint32_t h);
  void SyncProjectAssets(ID3D12GraphicsCommandList* cmd, const AgentProject& proj);
  void UploadTextureRgba(ID3D12GraphicsCommandList* cmd, const RgbaImage& img, bool is_srgb,
                         bool flip_y, GpuTex& dst, bool is_normal = false,
                         bool alpha_is_transparency = false, bool invert_alpha = false);
  void FreeTex(GpuTex& t);
  void RetireTex(GpuTex& t);
  void RetireResource(ComPtr<ID3D12Resource>& res);
  void DrainRetired(uint32_t slot);
  ID3D12PipelineState* GetMeshPso(const PsoKey& k);
  void ResetUploadRing() { upload_cursor_ = 0u; }
  bool AllocUpload(size_t bytes, size_t align, void*& out_cpu, D3D12_GPU_VIRTUAL_ADDRESS& out_gpu,
                   size_t& out_offset);
  void DrawLineList(ID3D12GraphicsCommandList* cmd, const float view_proj[16],
                    const float* verts_xyz_rgba, uint32_t vertex_count, bool depth_test);

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<IDXGISwapChain3> swapchain_;
  ComPtr<ID3D12CommandAllocator> allocators_[kNumFrames];
  ComPtr<ID3D12GraphicsCommandList> cmd_list_;
  ComPtr<ID3D12Fence> fence_;
  HANDLE fence_event_ = nullptr;
  uint64_t fence_vals_[kNumFrames]{};
  uint64_t next_fence_ = 1u;
  uint32_t frame_index_ = 0u;
  uint32_t swap_w_ = 0u;
  uint32_t swap_h_ = 0u;

  ComPtr<ID3D12DescriptorHeap> rtv_heap_;
  uint32_t rtv_inc_ = 0u;
  ComPtr<ID3D12DescriptorHeap> dsv_heap_;
  ComPtr<ID3D12DescriptorHeap> srv_heap_;
  uint32_t srv_inc_ = 0u;
  std::vector<uint32_t> free_srvs_;
  uint32_t next_srv_ = 0u;
  static constexpr uint32_t kMaxSrvs = 2048u;
  std::vector<ComPtr<ID3D12Resource>> retired_res_[kNumFrames];
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> retired_srvs_[kNumFrames];

  ComPtr<ID3D12Resource> backbuffers_[kNumFrames];
  D3D12_CPU_DESCRIPTOR_HANDLE bb_rtvs_[kNumFrames]{};

  // Offscreen preview RT + DSV
  ComPtr<ID3D12Resource> preview_rt_;
  ComPtr<ID3D12Resource> preview_ds_;
  D3D12_CPU_DESCRIPTOR_HANDLE preview_rtv_{};
  D3D12_CPU_DESCRIPTOR_HANDLE preview_dsv_{};
  SrvSlot preview_srv_{};
  uint32_t preview_w_ = 0u;
  uint32_t preview_h_ = 0u;

  // Upload ring (per-frame reset after wait).
  ComPtr<ID3D12Resource> upload_bufs_[kNumFrames];
  uint8_t* upload_ptrs_[kNumFrames]{};
  static constexpr size_t kUploadSize = 128u * 1024u * 1024u;
  size_t upload_cursor_ = 0u;

  // Shaders / root sigs / PSOs
  ComPtr<ID3D12RootSignature> mesh_rs_;
  ComPtr<ID3DBlob> mesh_vs_;
  ComPtr<ID3DBlob> mesh_ps_;
  std::unordered_map<PsoKey, ComPtr<ID3D12PipelineState>, PsoKeyHash> mesh_psos_;

  ComPtr<ID3D12RootSignature> line_rs_;
  ComPtr<ID3D12PipelineState> line_pso_depth_;
  ComPtr<ID3D12PipelineState> line_pso_overlay_;

  GpuTex def_white_;
  GpuTex def_black_;
  GpuTex def_normal_;
  bool defs_ready_ = false;

  GpuTex thumbnail_tex_;
  std::optional<RgbaImage> pending_thumb_;
  bool thumb_dirty_ = false;
  bool clear_thumb_ = false;

  // Procedural CHAMP1 54-bone scale reference mannequin.
  GpuMesh ref_agent_mesh_;
  ComPtr<ID3D12PipelineState> ref_pso_overlay_;
  ComPtr<ID3D12PipelineState> ref_pso_beside_;
  bool ref_ready_ = false;

  bool meshes_dirty_ = true;
  bool textures_dirty_ = true;
  std::vector<std::vector<GpuMesh>> gpu_meshes_;  // [source_idx][mesh_idx]
  struct GpuMatSet {
    GpuTex albedo;
    GpuTex normal;
    GpuTex mask;
    GpuTex emissive;
  };
  std::vector<GpuMatSet> gpu_mats_;
  BendySimState bendy_sim_{};
};

}  // namespace agent_builder
