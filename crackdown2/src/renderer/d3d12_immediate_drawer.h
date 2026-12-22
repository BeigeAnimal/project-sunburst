#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <imgui.h>
#include <rex/overlay_renderer.h>

#include "prompt_glyphs.h"
#include "renderer/d3d12_backend.h"

namespace crackdown2::renderer {

// Native D3D12 overlay renderer implementing rex::IOverlayRenderer for ImGui overlays and RexLiveless Guide.
class D3D12ImmediateDrawer final : public rex::IOverlayRenderer {
 public:
  D3D12ImmediateDrawer() = default;
  ~D3D12ImmediateDrawer() override;

  // rex::IOverlayRenderer: called on the present thread inside D3D12Backend::EndFrameAndPresent().
  void RenderOverlays(ImDrawData& draw_data) override;

  // Renders Kenney KB&M outline button prompts when KB&M input is active.
  // Returns true if UI pipeline state, root signature, descriptor heaps, viewport, scissor,
  // constants, and sampler remain bound on the command list.
  bool RenderPromptGlyphs();

  // Renders a single prompt group directly into the guest's R8G8B8A8_UNORM render target
  // mid-frame (using already-cached textures only, zero mid-frame uploads) so later game
  // UI like the white Agent save icon naturally draws on top.
  bool RenderPromptGroupInScene(uint32_t group_id, D3D12_CPU_DESCRIPTOR_HANDLE rtv,
                                uint32_t rt_w, uint32_t rt_h);

  // Renders Crackdown 2's custom Agency HUD cursor directly onto the backbuffer.
  void RenderCustomCursor(bool state_already_bound = false);

  // Thread-safe texture API for RexLiveless Guide (callable from UI thread or render thread).
  ImTextureID CreateTexture(uint32_t width, uint32_t height, const uint8_t* rgba);
  void DestroyTexture(ImTextureID texture);

 private:
  struct OverlayTexture {
    uint32_t width = 0;
    uint32_t height = 0;
    ComPtr<ID3D12Resource> resource;
    DescriptorHandle srv{};
    std::vector<uint8_t> pending_rgba;  // Uploaded on next RenderOverlays()
    bool uploaded = false;
  };

  struct RetiredTexture {
    uint64_t retire_frame = 0;
    std::unique_ptr<OverlayTexture> tex;
  };

  bool EnsurePipeline();
  bool DrawPromptQuadList(uint32_t rt_w, uint32_t rt_h);
  void UploadTextureOnRenderThread(OverlayTexture& tex);
  void ProcessPendingTextureOps();
  void ProcessImGuiTextureUpdates(ImDrawData& draw_data);

  ComPtr<ID3D12RootSignature> root_sig_;
  ComPtr<ID3D12PipelineState> pso_triangles_;
  DescriptorHandle default_white_srv_{};
  ComPtr<ID3D12Resource> default_white_tex_;
  DescriptorHandle sampler_linear_clamp_{};

  std::mutex tex_mutex_;
  uint64_t next_tex_id_ = 1;
  std::unordered_map<ImTextureID, std::unique_ptr<OverlayTexture>> textures_;
  std::vector<ImTextureID> pending_upload_ids_;
  std::vector<ImTextureID> pending_destroy_ids_;
  std::deque<RetiredTexture> retired_textures_;

  struct TransparentStringHash {
    using is_transparent = void;
    size_t operator()(std::string_view sv) const noexcept {
      return std::hash<std::string_view>{}(sv);
    }
  };
  struct GlyphDecodeRequest {
    std::string key;
    std::filesystem::path path;
  };
  struct GlyphDecodeResult {
    std::string key;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
    bool ok = false;
  };
  void EnsureGlyphWorkerStarted();
  void StopGlyphWorker();
  void GlyphWorkerLoop();

  std::unordered_map<std::string, ImTextureID, TransparentStringHash, std::equal_to<>>
      glyph_tex_cache_;
  std::unordered_set<std::string, TransparentStringHash, std::equal_to<>> glyph_missing_cache_;
  std::unordered_set<std::string, TransparentStringHash, std::equal_to<>> glyph_inflight_cache_;
  std::mutex glyph_io_mutex_;
  std::condition_variable glyph_io_cv_;
  std::deque<GlyphDecodeRequest> glyph_decode_queue_;
  std::vector<GlyphDecodeResult> glyph_decode_results_;
  std::thread glyph_worker_;
  bool glyph_worker_stop_ = false;
  bool glyph_worker_started_ = false;
  std::vector<crackdown2::PromptRenderQuad> prompt_quads_;
  std::vector<ImTextureID> prompt_tex_ids_;

  bool pipeline_ready_ = false;
  uint64_t overlay_frame_ = 0;
};

}  // namespace crackdown2::renderer
