#pragma once

#include <memory>

#include <rex/ui/immediate_drawer.h>

#include "renderer/d3d12_backend.h"

namespace crackdown2::renderer {

// Detached-mode ImmediateDrawer for ReXGlue's ImGui overlays on top of native D3D12.
class D3D12ImmediateDrawer final : public rex::ui::ImmediateDrawer {
 public:
  D3D12ImmediateDrawer() = default;
  ~D3D12ImmediateDrawer() override;

  std::unique_ptr<rex::ui::ImmediateTexture> CreateTexture(
      uint32_t width, uint32_t height, rex::ui::ImmediateTextureFilter filter,
      bool is_repeated, const uint8_t* data) override;

  void Begin(rex::ui::UIDrawContext& ui_draw_context, float coordinate_space_width,
             float coordinate_space_height) override;
  void BeginDrawBatch(const rex::ui::ImmediateDrawBatch& batch) override;
  void Draw(const rex::ui::ImmediateDraw& draw) override;
  void EndDrawBatch() override;
  void End() override;

 private:
  bool EnsurePipeline();

  ComPtr<ID3D12RootSignature> root_sig_;
  ComPtr<ID3D12PipelineState> pso_triangles_;
  ComPtr<ID3D12PipelineState> pso_lines_;
  DescriptorHandle default_white_srv_{};
  ComPtr<ID3D12Resource> default_white_tex_;
  DescriptorHandle sampler_linear_clamp_{};
  DescriptorHandle sampler_linear_wrap_{};
  DescriptorHandle sampler_point_clamp_{};
  DescriptorHandle sampler_point_wrap_{};

  bool batch_has_indices_ = false;
  bool pipeline_ready_ = false;
  float proj_scale_x_ = 0.0f;
  float proj_scale_y_ = 0.0f;
};

}  // namespace crackdown2::renderer
