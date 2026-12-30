#pragma once

#include "renderer/d3d12_backend.h"

#include <cstdint>
#include <vector>

namespace crackdown2::renderer {

enum class AmbientOcclusionMode : uint32_t {
  kOff = 0,
  kSsao = 1,
  kCacao = 2,
  kHbaoPlus = 3,
};

struct AOPassInputs {
  ID3D12Resource* color_res = nullptr;
  DescriptorHandle color_srv{};
  uint32_t width = 0;
  uint32_t height = 0;

  // Main-scene reversed-Z depth buffer (D32_FLOAT_S8X24_UINT viewed as R32_FLOAT SRV).
  ID3D12Resource* depth_res = nullptr;
  DescriptorHandle depth_srv{};
  uint32_t depth_width = 0;
  uint32_t depth_height = 0;

  // View-projection parameters extracted from cur_frame_vp_ for view-space reconstruction.
  // Reversed-Z linear depth: z_view = proj_p23 / max(depth - proj_p22_over_p32, 1e-6)
  // Off-center projection offset (P[0][2], P[1][2]) shifts NDC before scaling by tan_half_fov.
  float tan_half_fov_x = 0.694f;
  float tan_half_fov_y = 0.390f;
  float proj_p23 = 0.5f;
  float proj_p22_over_p32 = 0.0f;
  float proj_offset_x = 0.0f;
  float proj_offset_y = 0.0f;
  bool has_valid_proj = false;
};

class AOPass {
 public:
  AOPass() = default;
  ~AOPass();

  void Shutdown();

  // Release resolution-dependent targets (call while GPU is idle).
  void ReleaseTargets();

  // Apply the requested AO mode using inputs.color_srv and inputs.depth_srv.
  // Returns the SRV of the AO-composited color texture (transitioned to PIXEL_SHADER_RESOURCE)
  // and writes its ID3D12Resource* to out_color_res.
  // Returns invalid handle if mode == kOff or if AO could not run.
  DescriptorHandle Apply(AmbientOcclusionMode mode, const AOPassInputs& inputs,
                         ID3D12Resource** out_color_res = nullptr);

 private:
  bool EnsurePipelines(AmbientOcclusionMode mode);
  bool EnsureTargets(uint32_t width, uint32_t height);

  bool root_sig_ready_ = false;
  bool use_half_depth_ = true;
  std::vector<uint8_t> fs_vs_bc_;
  ComPtr<ID3D12RootSignature> root_sig_;
  ComPtr<ID3D12PipelineState> depth_ds_pso_;
  ComPtr<ID3D12PipelineState> ssao_pso_;
  ComPtr<ID3D12PipelineState> cacao_pso_;
  ComPtr<ID3D12PipelineState> hbao_pso_;
  ComPtr<ID3D12PipelineState> blur_pso_;
  ComPtr<ID3D12PipelineState> composite_pso_;

  uint32_t cur_width_ = 0;
  uint32_t cur_height_ = 0;
  uint32_t ao_width_ = 0;
  uint32_t ao_height_ = 0;

  // Half-res pre-linearized depth buffer (R32_FLOAT, 8x smaller than full-res D32S8).
  ComPtr<ID3D12Resource> ao_depth_;
  D3D12_RESOURCE_STATES ao_depth_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle ao_depth_rtv_{};
  DescriptorHandle ao_depth_srv_{};

  // AO intermediate buffers (R8_UNORM, half-res with depth-aware bilateral upsample in composite).
  ComPtr<ID3D12Resource> ao_raw_;
  D3D12_RESOURCE_STATES ao_raw_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle ao_raw_rtv_{};
  DescriptorHandle ao_raw_srv_{};

  ComPtr<ID3D12Resource> ao_blur_tmp_;
  D3D12_RESOURCE_STATES ao_blur_tmp_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle ao_blur_tmp_rtv_{};
  DescriptorHandle ao_blur_tmp_srv_{};

  // Final AO-composited color output (R8G8B8A8_UNORM).
  ComPtr<ID3D12Resource> color_out_;
  D3D12_RESOURCE_STATES color_out_state_ = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle color_out_rtv_{};
  DescriptorHandle color_out_srv_{};
};

}  // namespace crackdown2::renderer
