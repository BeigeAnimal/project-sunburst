#pragma once

#include "renderer/d3d12_backend.h"

#include <cstdint>
#include <vector>

struct NVSDK_NGX_Handle;
struct NVSDK_NGX_Parameter;
struct _xess_context_handle_t;

namespace crackdown2::renderer {

enum class AntiAliasingMode : uint32_t {
  kOff = 0,
  kFxaa = 1,
  kSmaa = 2,
  kDlaa = 3,
  kFsraa = 4,
  kXessAa = 5,
};

struct AAPassInputs {
  ID3D12Resource* color_res = nullptr;
  DescriptorHandle color_srv{};
  uint32_t width = 0;
  uint32_t height = 0;

  // Optional main-scene depth buffer (for DLAA motion vector synthesis + depth input).
  ID3D12Resource* depth_res = nullptr;
  DescriptorHandle depth_srv{};
  uint32_t depth_width = 0;
  uint32_t depth_height = 0;

  // 4x4 row-major current-clip -> previous-clip reprojection matrix (prevVP * inv(curVP)).
  float cur_to_prev_clip[16]{};
  bool has_valid_reproj = false;
  float jitter_x = 0.0f;  // pixel-space jitter in [-0.5, 0.5]
  float jitter_y = 0.0f;
  bool reset_history = false;
  float sharpness = 0.0f;  // 0.0..1.0 RCAS sharpening intensity
};

class AAPass {
 public:
  AAPass() = default;
  ~AAPass();

  void Shutdown();

  // Release resolution-dependent targets and NGX feature handle (call while GPU is idle).
  void ReleaseTargets();

  // Apply the requested AA mode to inputs.color_res and return the SRV of the AA output
  // texture (transitioned to PIXEL_SHADER_RESOURCE). Returns invalid handle if mode == kOff
  // or if AA could not run (caller should fall back to blitting inputs.color_srv directly).
  DescriptorHandle Apply(AntiAliasingMode mode, const AAPassInputs& inputs,
                         ID3D12Resource** out_res = nullptr);

  // Standalone FidelityFX RCAS sharpening pass (used when AA is OFF and sharpness > 0).
  DescriptorHandle ApplySharpness(ID3D12Resource* color_res, DescriptorHandle color_srv,
                                  uint32_t width, uint32_t height, float sharpness,
                                  ID3D12Resource** out_res = nullptr);

  // Returns true if NVIDIA RTX DLAA is supported and initialized on this GPU.
  bool IsDlaaAvailable();

  // Returns true if Intel XeSS Native AA is supported and initialized on this GPU.
  bool IsXessAvailable();

  // 16-phase Halton(2, 3) sub-pixel jitter in [-0.5, +0.5] pixels for temporal AA.
  static void ComputeHaltonJitter(uint64_t frame_index, float& out_x, float& out_y);

 private:
  bool EnsureRootSigAndSamplers();
  bool EnsureFxaaPipeline();
  bool EnsureSmaaPipelines();
  bool EnsureMvPipelines();
  bool EnsureFsraaPipelines();
  bool EnsureRcasPipeline();
  bool EnsureTargets(uint32_t width, uint32_t height, bool need_smaa, bool need_mv,
                     bool need_dlaa_depth, bool need_fsraa, bool need_sharp, bool need_uav);
  void RunRcas(ID3D12GraphicsCommandList* cmd, DescriptorHandle src_srv, uint32_t width,
               uint32_t height, float sharpness);
  bool EnsureNgxInitialized();
  bool EnsureDlaaFeature(ID3D12GraphicsCommandList* cmd, uint32_t width, uint32_t height);
  void ReleaseDlaaFeature();
  bool EnsureXessInitialized();
  bool EnsureXessFeature(uint32_t width, uint32_t height);
  void ReleaseXessContext();

  void RunFxaa(ID3D12GraphicsCommandList* cmd, const AAPassInputs& inputs);
  void RunSmaa(ID3D12GraphicsCommandList* cmd, const AAPassInputs& inputs);
  bool RunDlaa(ID3D12GraphicsCommandList* cmd, const AAPassInputs& inputs);
  void RunFsraa(ID3D12GraphicsCommandList* cmd, const AAPassInputs& inputs);
  bool RunXess(ID3D12GraphicsCommandList* cmd, const AAPassInputs& inputs);

  // Common fullscreen triangle root signature & VS/PS PSOs
  bool root_sig_ready_ = false;
  std::vector<uint8_t> fs_vs_bc_;
  ComPtr<ID3D12RootSignature> root_sig_;
  ComPtr<ID3D12PipelineState> fxaa_pso_;
  ComPtr<ID3D12PipelineState> smaa_edge_pso_;
  ComPtr<ID3D12PipelineState> smaa_weight_pso_;
  ComPtr<ID3D12PipelineState> smaa_blend_pso_;
  ComPtr<ID3D12PipelineState> mv_depth_pso_;
  ComPtr<ID3D12PipelineState> mv_only_pso_;
  ComPtr<ID3D12PipelineState> fsraa_resolve_pso_;
  ComPtr<ID3D12PipelineState> fsraa_rcas_pso_;
  DescriptorHandle linear_sampler_{};
  DescriptorHandle point_sampler_{};

  // Resolution-dependent resources
  uint32_t cur_width_ = 0;
  uint32_t cur_height_ = 0;

  // Shared AA output (R8G8B8A8_UNORM, ALLOW_RENDER_TARGET; ALLOW_UNORDERED_ACCESS only when DLAA/XeSS need it)
  ComPtr<ID3D12Resource> aa_output_;
  D3D12_RESOURCE_STATES aa_output_state_ = D3D12_RESOURCE_STATE_COMMON;
  bool aa_output_has_uav_ = false;
  DescriptorHandle aa_output_rtv_{};
  DescriptorHandle aa_output_srv_{};

  // Dedicated RCAS sharpening output (R8G8B8A8_UNORM) to avoid aliasing aa_output_
  ComPtr<ID3D12Resource> sharp_output_;
  D3D12_RESOURCE_STATES sharp_output_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle sharp_output_rtv_{};
  DescriptorHandle sharp_output_srv_{};

  // SMAA intermediates
  ComPtr<ID3D12Resource> smaa_edges_;
  D3D12_RESOURCE_STATES smaa_edges_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle smaa_edges_rtv_{};
  DescriptorHandle smaa_edges_srv_{};

  ComPtr<ID3D12Resource> smaa_weights_;
  D3D12_RESOURCE_STATES smaa_weights_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle smaa_weights_rtv_{};
  DescriptorHandle smaa_weights_srv_{};

  // DLAA / FSRAA motion vectors (R16G16_FLOAT) + clean single-plane depth (R32_FLOAT)
  ComPtr<ID3D12Resource> mv_tex_;
  D3D12_RESOURCE_STATES mv_tex_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle mv_tex_rtv_{};
  DescriptorHandle mv_tex_srv_{};

  ComPtr<ID3D12Resource> dlaa_depth_tex_;
  D3D12_RESOURCE_STATES dlaa_depth_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle dlaa_depth_rtv_{};

  // FSRAA temporal history ping-pong buffers (R8G8B8A8_UNORM)
  ComPtr<ID3D12Resource> fsraa_hist_[2];
  D3D12_RESOURCE_STATES fsraa_hist_state_[2] = {D3D12_RESOURCE_STATE_COMMON,
                                                D3D12_RESOURCE_STATE_COMMON};
  DescriptorHandle fsraa_hist_rtv_[2]{};
  DescriptorHandle fsraa_hist_srv_[2]{};
  uint32_t fsraa_hist_idx_ = 0;
  bool fsraa_hist_valid_ = false;

  // NVIDIA NGX / DLAA state
  bool ngx_init_attempted_ = false;
  bool ngx_available_ = false;
  bool dlaa_fallback_logged_ = false;
  NVSDK_NGX_Parameter* ngx_params_ = nullptr;
  NVSDK_NGX_Handle* dlss_handle_ = nullptr;
  uint32_t dlss_w_ = 0;
  uint32_t dlss_h_ = 0;

  // Intel XeSS Native AA state (dynamically loaded from libxess.dll)
  bool xess_init_attempted_ = false;
  bool xess_available_ = false;
  bool xess_initialized_ = false;
  bool xess_fallback_logged_ = false;
  void* xess_module_ = nullptr;
  _xess_context_handle_t* xess_ctx_ = nullptr;
  uint32_t xess_w_ = 0;
  uint32_t xess_h_ = 0;
};

}  // namespace crackdown2::renderer
