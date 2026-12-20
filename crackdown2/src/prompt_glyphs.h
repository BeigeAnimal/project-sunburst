// crackdown2 - KB&M outline prompt glyph manager (Kenney Input Prompts 1.5A, CC0).
//
// Maps live KbmBinding / Xbox 360 menu button IDs to Kenney *_outline.png glyphs, decodes PNGs via
// Windows WIC, tracks active KB&M vs controller mode, and feeds screen-space quads to
// D3D12ImmediateDrawer::RenderPromptGlyphs() with viewport-aware scaling.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "kbm_input.h"

namespace crackdown2 {

struct PromptGlyphSubmit {
  const char* filename = nullptr;
  float stage_x = 0.0f;       // Center X in 1280x720 Scaleform stage space
  float stage_y = 0.0f;       // Center Y in 1280x720 Scaleform stage space
  float stage_size = 30.0f;   // Square draw size in 1280x720 stage px (~22.5px visible keycap)
  uint32_t tint_rgba = 0xFFFFFFFFu;
  float alpha = 1.0f;
};

struct PromptRenderQuad {
  const char* filename = nullptr;
  float x = 0.0f;             // Physical backbuffer center X
  float y = 0.0f;             // Physical backbuffer center Y
  float size = 0.0f;          // Physical backbuffer square size
  uint32_t tint_rgba = 0xFFFFFFFFu;
};

class PromptGlyphs {
 public:
  static constexpr uint32_t kGroupFooter = 0u;
  static constexpr uint32_t kGroupPopup = 1u;
  static constexpr uint32_t kGroupSocialBar = 2u;
  static constexpr uint32_t kGroupCount = 3u;

  static PromptGlyphs& Instance();

  void Initialize(const std::filesystem::path& exe_dir);
  void Shutdown();

  // Tracks whether KB&M prompts should replace native Xbox 360 glyphs.
  void SetKbmActive(bool active);
  bool IsKbmActive() const;

  // Submit a group of prompt glyphs in 1280x720 stage space with a short expiry TTL.
  void SubmitGroup(uint32_t group_id, const PromptGlyphSubmit* items, size_t count,
                   int64_t ttl_ms = 140);
  void ClearGroup(uint32_t group_id);
  void ClearAll();

  // Bumps a generation counter when a guest layout pass resets button visibility so hooks re-apply.
  void InvalidateNativeVisibilityCache();
  uint32_t GetVisibilityCacheGen() const {
    return vis_cache_gen_.load(std::memory_order_relaxed);
  }

  // Maps any live keyboard/mouse binding to a Kenney *_outline.png filename.
  static const char* FilenameForBinding(KbmBinding b);
  // Maps an Xbox 360 button mask in Crackdown 2 menus to its PC menu key glyph filename.
  static const char* FilenameForMenuXboxButton(uint16_t btn_mask);
  // Subtle Crackdown 2-matched outline tint for each menu button mask (RGBA packed as ImU32).
  static uint32_t TintForMenuXboxButton(uint16_t btn_mask);

  // Resolves a glyph filename to its full path on disk (empty if not initialized).
  std::filesystem::path ResolveGlyphPath(const char* filename) const;

  // Collects active, non-expired prompt quads transformed to physical backbuffer pixels.
  void CollectRenderQuads(uint32_t rt_w, uint32_t rt_h,
                          std::vector<PromptRenderQuad>& out_quads) const;

  // Loads a PNG file from disk into tightly-packed 32-bit RGBA via Windows WIC.
  static bool LoadPngRgba(const std::filesystem::path& path, uint32_t& out_w, uint32_t& out_h,
                          std::vector<uint8_t>& out_rgba);

 private:
  PromptGlyphs() = default;

  struct GroupState {
    std::vector<PromptGlyphSubmit> items;
    int64_t expire_ms = 0;
  };

  mutable std::mutex mtx_;
  std::filesystem::path glyphs_dir_;
  std::atomic<bool> kbm_active_{true};
  std::atomic<uint32_t> vis_cache_gen_{1};
  std::array<GroupState, kGroupCount> groups_{};
};

}  // namespace crackdown2
