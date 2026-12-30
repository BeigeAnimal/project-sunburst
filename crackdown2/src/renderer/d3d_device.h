#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "renderer/aa_pass.h"
#include "renderer/ao_pass.h"
#include "renderer/d3d12_backend.h"
#include "renderer/d3d_types.h"
#include "renderer/shader_cache.h"

namespace crackdown2::renderer {

struct GuestVertexBuffer {
  uint32_t guest_obj = 0;
  uint32_t data_addr = 0;
  uint32_t size_bytes = 0;
  uint32_t usage = 0;
  bool owns_guest_obj = false;
  bool owns_guest_data = false;
};

struct GuestIndexBuffer {
  uint32_t guest_obj = 0;
  uint32_t data_addr = 0;
  uint32_t size_bytes = 0;
  bool is_32bit = false;
  bool owns_guest_obj = false;
  bool owns_guest_data = false;
};

struct GuestTexture {
  uint32_t guest_obj = 0;
  uint32_t data_addr = 0;
  uint32_t mip_addr = 0;
  uint32_t width = 1;
  uint32_t height = 1;
  uint32_t depth = 1;
  uint32_t levels = 1;
  uint32_t xenos_format = GPUTEXTUREFORMAT_8_8_8_8;
  DXGI_FORMAT dxgi_format = DXGI_FORMAT_R8G8B8A8_UNORM;
  uint32_t swizzle = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  uint8_t endian = 0;
  uint8_t sign_mask = 0;
  bool tiled = false;
  bool packed_mips = false;
  bool is_cube = false;
  bool is_physical = false;
  bool gpu_owned = false;
  bool owns_guest_obj = false;
  bool owns_guest_data = false;
  uint32_t owned_data_bytes = 0;
  uint64_t uploaded_hash = 0;
  uint64_t last_checked_frame = UINT64_MAX;
  uint64_t resolve_gen = 0;
  uint64_t stitched_gen = 0;
  ComPtr<ID3D12Resource> resource;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
  DXGI_FORMAT res_format = DXGI_FORMAT_UNKNOWN;
  uint32_t res_w = 0;
  uint32_t res_h = 0;
  D3D12_RESOURCE_FLAGS res_flags = D3D12_RESOURCE_FLAG_NONE;
  DescriptorHandle srv{};
  DescriptorHandle rtv{};
  // Per-tile snapshots for tile-sized textures reused across predicated tiles (e.g. 1280x484 normals).
  struct TileVariant {
    ComPtr<ID3D12Resource> resource;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    DXGI_FORMAT res_format = DXGI_FORMAT_UNKNOWN;
    uint32_t res_w = 0;
    uint32_t res_h = 0;
    D3D12_RESOURCE_FLAGS res_flags = D3D12_RESOURCE_FLAG_NONE;
    DescriptorHandle srv{};
    DescriptorHandle rtv{};
  };
  std::array<TileVariant, 2> tile_variants{};
  bool has_tile_variants = false;
  uint32_t last_res_src_addr = 0;
  uint64_t last_res_src_gen = 0;
  uint32_t last_res_src_w = 0;
  uint32_t last_res_src_h = 0;
  int32_t last_res_sr[4]{};
  int32_t last_res_dp[2]{};
  uint8_t last_res_is_depth = 0;
  bool last_res_valid = false;
};

struct GuestSurface {
  uint32_t guest_obj = 0;
  uint32_t width = 1280;
  uint32_t height = 720;
  uint32_t phys_width = 1280;
  uint32_t phys_height = 720;
  float scale_x = 1.0f;
  float scale_y = 1.0f;
  bool scaled = false;
  uint32_t tile_height = 0;  // Original per-tile height (e.g. 242) when upgraded to full half-res (360)
  uint32_t xenos_format = GPUTEXTUREFORMAT_8_8_8_8;
  DXGI_FORMAT dxgi_format = DXGI_FORMAT_R8G8B8A8_UNORM;
  bool is_depth = false;
  bool owns_guest_obj = false;
  bool cleared_by_resolve = false;
  float last_clear_z = -1.0f;
  uint64_t content_gen = 1;
  ComPtr<ID3D12Resource> resource;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
  DXGI_FORMAT res_format = DXGI_FORMAT_UNKNOWN;
  uint32_t res_w = 0;
  uint32_t res_h = 0;
  D3D12_RESOURCE_FLAGS res_flags = D3D12_RESOURCE_FLAG_NONE;
  DescriptorHandle rtv{};
  DescriptorHandle dsv{};
  DescriptorHandle srv{};
};

struct GuestVertexDecl {
  uint32_t guest_obj = 0;
  std::vector<VertexElementDesc> elements;
  std::vector<uint32_t> expanded_offsets;
  uint32_t expanded_stride = 0;
  bool has_int_elements = false;
  bool owns_guest_obj = false;
  uint8_t used_stream_mask = 0xFu;
  uint64_t hash = 0;
  // Precomputed 16-bit pair swap masks (CopySwap32 swaps adjacent 16-bit lanes).
  uint32_t sw_pos = 0;
  uint32_t sw_tc = 0;
  uint32_t sw_nrm = 0;
  uint32_t sw_bin = 0;
  uint32_t sw_tan = 0;
  uint32_t sw_bw = 0;
  uint32_t sint_tc = 0;
};

struct GuestShader {
  uint32_t guest_obj = 0;
  bool is_pixel = false;
  bool owns_guest_obj = false;
  std::shared_ptr<CompiledShader> compiled;
};

struct GuestQueryResult {
  std::atomic<uint32_t> type{0};
  std::atomic<uint8_t> ever_began{0};
  std::atomic<uint8_t> pending{0};
  std::atomic<uint8_t> has_result{0};
  std::atomic<uint32_t> last_result{0};
};

struct GuestQuery {
  uint32_t guest_obj = 0;
  uint32_t type = 0;
  bool owns_guest_obj = false;
  bool issued = false;
  bool ever_began = false;
  bool active = false;
  uint32_t active_slot = UINT32_MAX;
  uint32_t active_frame_idx = 0;
  uint64_t active_fence = 0;
  bool has_pending = false;
  uint32_t pending_slot = UINT32_MAX;
  uint32_t pending_frame_idx = 0;
  uint64_t pending_fence = 0;
  bool has_result = false;
  uint32_t last_result = 0;
  std::shared_ptr<GuestQueryResult> pub;
};

// Native D3D9x state machine & resource tracker translating Crackdown 2's
// hooked D3D calls into D3D12 commands via D3D12Backend + ShaderCache.
class NativeD3DDevice {
 public:
  static NativeD3DDevice& Instance();

  void SetGuestMemoryBase(uint8_t* base) { guest_base_ = base; }
  void SetPhysicalMemoryBase(uint8_t* base);
  uint8_t* guest_base() const { return guest_base_; }
  uint32_t dummy_ring_addr() const { return dummy_ring_addr_; }

  // Device lifecycle
  uint32_t CreateDevice(uint32_t adapter, uint32_t device_type, uint32_t focus_window,
                        uint32_t behavior_flags, uint32_t present_params_addr,
                        uint32_t pp_device_addr);
  uint32_t ReleaseDevice(uint32_t device_addr);

  // Resource creation & lifecycle
  uint32_t CreateVertexBuffer(uint32_t length, uint32_t usage);
  uint32_t CreateIndexBuffer(uint32_t length, uint32_t usage, uint32_t format);
  uint32_t CreateTexture(uint32_t width, uint32_t height, uint32_t depth, uint32_t levels,
                         uint32_t usage, uint32_t format, uint32_t res_type);
  uint32_t CreateSurface(uint32_t width, uint32_t height, uint32_t format,
                         uint32_t multisample, uint32_t params_addr);
  uint32_t CreateVertexDeclaration(uint32_t elements_addr);
  uint32_t GetVertexDeclaration(uint32_t decl_addr, uint32_t out_elements_addr,
                                uint32_t p_num_elements_addr);
  uint32_t CreateVertexShader(uint32_t func_addr);
  uint32_t CreatePixelShader(uint32_t func_addr);
  uint32_t CreateQuery(uint32_t device_addr, uint32_t type);

  uint32_t ResourceAddRef(uint32_t res_addr);
  uint32_t ResourceRelease(uint32_t res_addr);
  uint32_t ResourceLock(uint32_t res_addr, uint32_t type, uint32_t offset, uint32_t p_data,
                        uint32_t size, uint32_t p_base_data, uint32_t total_size, uint32_t flags);
  void ResourceUnlock(uint32_t res_addr);
  void TextureLockRect(uint32_t tex_addr, uint32_t level, uint32_t slice, uint32_t flags,
                       uint32_t p_out_bits, uint32_t p_out_row_pitch,
                       uint32_t p_out_slice_pitch, uint32_t p_out_offset);

  // State binding
  void SetRenderTarget(uint32_t device_addr, uint32_t index, uint32_t surface_addr);
  void SetDepthStencilSurface(uint32_t device_addr, uint32_t surface_addr);
  void SetViewport(uint32_t device_addr, uint32_t viewport_addr);
  void SetViewportFloat(uint32_t device_addr, float x, float y, float w, float h, float min_z,
                        float max_z);
  void SetScissorRect(uint32_t device_addr, uint32_t rect_addr);
  // Predicated tiling state: draws whose predication mask selects only tiles that do not exist
  // in the current BeginTiling/EndTiling pair never execute on real hardware, so we skip them.
  uint32_t pred_mask_ = 0;
  uint32_t tiling_count_ = 0;
  std::array<D3D12_RECT, 16> tile_rects_{};
  uint32_t stat_pred_skipped_ = 0;
  void BeginTiling(uint32_t device_addr, uint32_t flags, uint32_t count, uint32_t tile_rects_addr,
                   uint32_t clear_color_addr, float clear_z, uint32_t clear_stencil);
  void EndTiling();
  void SetPredication(uint32_t mask);
  struct MeshStreamBind {
    uint32_t stream = 0;
    uint32_t vb_addr = 0;
    uint32_t stride = 0;
  };
  void SetStreamSource(uint32_t device_addr, uint32_t stream, uint32_t vb_addr,
                       uint32_t offset_bytes, uint32_t stride);
  void SetIndices(uint32_t device_addr, uint32_t ib_addr);
  // Batched fast path for decompiled guest mesh draw emitters (sub_8224F1D8 / sub_8266E3B8):
  // flushes pending BeginVertices and locks mutex_ once for all stream, IB, and draw updates.
  void SubmitMeshDrawFast(uint32_t device_addr, const MeshStreamBind* binds, uint32_t bind_count,
                          bool update_ib, uint32_t ib_addr, bool do_draw, uint32_t prim_type,
                          uint32_t start_index, uint32_t index_count, uint32_t vertex_count);
  void SetTexture(uint32_t device_addr, uint32_t sampler, uint32_t tex_addr);
  void SetVertexDeclaration(uint32_t device_addr, uint32_t decl_addr);
  void SetVertexShader(uint32_t device_addr, uint32_t shader_addr);
  void SetPixelShader(uint32_t device_addr, uint32_t shader_addr);

  // Shader constants
  void SetVertexShaderConstantF(uint32_t device_addr, uint32_t start_reg, uint32_t data_addr,
                                uint32_t count);
  void SetPixelShaderConstantF(uint32_t device_addr, uint32_t start_reg, uint32_t data_addr,
                               uint32_t count);
  void SetVertexShaderConstantB(uint32_t device_addr, uint32_t start_reg, uint32_t data_addr,
                                uint32_t count);
  void SetPixelShaderConstantB(uint32_t device_addr, uint32_t start_reg, uint32_t data_addr,
                               uint32_t count);
  void SetVertexShaderConstantI(uint32_t device_addr, uint32_t start_reg, uint32_t data_addr,
                                uint32_t count);
  void SetPixelShaderConstantI(uint32_t device_addr, uint32_t start_reg, uint32_t data_addr,
                               uint32_t count);

  // Render states (explicitly hooked common setters)
  void SetAlphaBlendEnable(uint32_t device_addr, uint32_t value);
  uint32_t GetAlphaBlendEnable(uint32_t device_addr);
  void SetBlendOp(uint32_t device_addr, uint32_t value);
  void SetSrcBlend(uint32_t device_addr, uint32_t value);
  void SetDestBlend(uint32_t device_addr, uint32_t value);
  void SetBlendOpAlpha(uint32_t device_addr, uint32_t value);
  void SetSrcBlendAlpha(uint32_t device_addr, uint32_t value);
  void SetDestBlendAlpha(uint32_t device_addr, uint32_t value);
  void SetGammaRamp(const uint8_t* guest_base, uint32_t ramp_addr);

  // Clear, Draw, Resolve, Present, Sync
  void Clear(uint32_t device_addr, uint32_t count, uint32_t rects_addr, uint32_t flags,
             uint32_t color, float z, uint32_t stencil);
  void ClearF(uint32_t device_addr, uint32_t flags, uint32_t rect_addr, uint32_t color_addr,
              float z, uint32_t stencil);
  void DrawVertices(uint32_t device_addr, uint32_t prim_type, uint32_t start_vertex,
                    uint32_t vertex_count);
  void DrawIndexedVertices(uint32_t device_addr, uint32_t prim_type, int32_t base_vertex,
                           uint32_t start_index, uint32_t index_count);
  uint32_t BeginVertices(uint32_t device_addr, uint32_t prim_type, uint32_t vertex_count,
                         uint32_t vertex_size);
  uint32_t BeginIndexedVertices(uint32_t device_addr, uint32_t prim_type, int32_t base_vertex,
                                uint32_t num_vertices, uint32_t index_count, uint32_t index_format,
                                uint32_t vertex_size, uint32_t pp_index_data,
                                uint32_t pp_vertex_data);
  void EndVertices(uint32_t device_addr);
  // Flush any BeginVertices/BeginIndexedVertices whose EndVertices was inlined by d3d9ltcg.
  inline void FlushPendingBeginVertices() {
    if (begin_vertices_active_.load(std::memory_order_acquire)) {
      EndVertices(0);
    }
  }
  void DrawVerticesUP(uint32_t device_addr, uint32_t prim_type, uint32_t vertex_count,
                      uint32_t data_addr, uint32_t stride);
  void DrawIndexedVerticesUP(uint32_t device_addr, uint32_t prim_type, uint32_t min_vertex,
                             uint32_t num_vertices, uint32_t index_count, uint32_t index_data_addr,
                             uint32_t index_format, uint32_t vertex_data_addr, uint32_t stride);
  void Resolve(uint32_t device_addr, uint32_t flags, uint32_t src_rect_addr, uint32_t dest_tex_addr,
               uint32_t dest_point_addr, uint32_t dest_level, uint32_t dest_slice,
               uint32_t clear_color_addr, float clear_z, uint32_t clear_stencil,
               uint32_t params_addr);
  void Swap(uint32_t device_addr, uint32_t front_buffer_addr, uint32_t video_status_addr);

  uint32_t InsertFence(uint32_t device_addr);
  void BlockOnFence(uint32_t fence);
  void BlockUntilNotBusy(uint32_t res_addr);
  void SynchronizeToPresentationInterval(uint32_t device_addr);

  // Queries
  uint32_t QueryRelease(uint32_t query_addr);
  void QueryIssue(uint32_t query_addr, uint32_t flags);
  uint32_t QueryGetData(uint32_t query_addr, uint32_t data_addr, uint32_t size, uint32_t flags);

  void LogStats(const char* reason);

  // Live display mode presets: 0=FULLSCREEN, 1=BORDERLESS, 2=WINDOWED.
  static constexpr uint32_t kDisplayModePresetCount = 3;
  // Maximum selectable monitors in the in-game graphics menu.
  static constexpr uint32_t kMaxMonitorPresets = 8;
  // Live internal rendering resolution presets: 0=AUTO, 1=480p, 2=720p, 3=1080p, 4=1440p, 5=4K.
  static constexpr uint32_t kResolutionPresetCount = 6;
  // Live aspect ratio presets: 0=AUTO (window), 1=4:3, 2=16:9, 3=16:10, 4=21:9, 5=32:9.
  static constexpr uint32_t kAspectRatioPresetCount = 6;
  // Live FOV presets: 0=90%, 1=95%, 2=DEFAULT (100%), 3=105%, 4=110%, 5=115%, 6=120%, 7=130%.
  static constexpr uint32_t kFovPresetCount = 8;
  // Live render distance presets: 0=DEFAULT (1x), 1=2X, 2=4X, 3=6X, 4=8X.
  static constexpr uint32_t kRenderDistancePresetCount = 5;
  // Live shadow resolution presets: 0=DEFAULT (matches internal res), 1=XBOX (1x), 2=2X, 3=3X, 4=4X.
  static constexpr uint32_t kShadowResPresetCount = 5;
  // Live shadow distance presets: 0=AUTO (matches draw dist up to 4X), 1=1X, 2=1.5X, 3=2X, 4=3X, 5=4X.
  static constexpr uint32_t kShadowDistPresetCount = 6;
  // Live anisotropic filtering presets: 0=XBOX, 1=2X, 2=4X, 3=8X, 4=16X.
  static constexpr uint32_t kAnisoPresetCount = 5;
  // Live anti-aliasing presets: 0=OFF, 1=FXAA, 2=SMAA, 3=DLAA (NVIDIA RTX DLAA), 4=FSRAA,
  // 5=XESS AA (Intel XeSS Native AA).
  static constexpr uint32_t kAntiAliasingPresetCount = 6;
  // Live RCAS sharpness presets: 0=OFF, 1=20%, 2=40%, 3=60%, 4=80%, 5=100%.
  static constexpr uint32_t kSharpnessPresetCount = 6;
  // Live ambient occlusion presets: 0=OFF, 1=SSAO, 2=CACAO, 3=HBAO+.
  static constexpr uint32_t kAoPresetCount = 4;
  // Live refresh rate presets: 0=AUTO, 1=30, 2=60, 3=90, 4=120, 5=144, 6=165, 7=240, 8=UNCAPPED.
  static constexpr uint32_t kRefreshRatePresetCount = 9;
  // Live VSync presets: 0=OFF, 1=ON.
  static constexpr uint32_t kVsyncPresetCount = 2;
  void LoadGraphicsSettings(const std::filesystem::path& user_data_root);
  void SetDisplayModePreset(uint32_t preset);
  uint32_t GetDisplayModePreset() const {
    return display_mode_preset_.load(std::memory_order_acquire);
  }
  static const char* GetDisplayModePresetName(uint32_t preset);
  void SetMonitorPreset(uint32_t preset);
  uint32_t GetMonitorPreset() const {
    return pending_monitor_preset_.load(std::memory_order_acquire);
  }
  uint32_t GetMonitorCount() const;
  std::string GetMonitorPresetLabel(uint32_t preset) const;
  void SetResolutionPreset(uint32_t preset);
  uint32_t GetResolutionPreset() const {
    return pending_res_preset_.load(std::memory_order_acquire);
  }
  static const char* GetResolutionPresetName(uint32_t preset);
  void SetAspectRatioPreset(uint32_t preset);
  uint32_t GetAspectRatioPreset() const {
    return pending_aspect_preset_.load(std::memory_order_acquire);
  }
  static const char* GetAspectRatioPresetName(uint32_t preset);
  void SetFovPreset(uint32_t preset);
  uint32_t GetFovPreset() const {
    return fov_preset_.load(std::memory_order_acquire);
  }
  float GetFovMultiplier() const;
  static const char* GetFovPresetName(uint32_t preset);
  float GetEffectiveAspectRatio() const;
  void GetPresentViewportRect(uint32_t bw, uint32_t bh, float& dst_x, float& dst_y,
                              float& dst_w, float& dst_h) const;
  // Draws a PromptGlyphs group directly into the current guest color RT mid-frame
  // so subsequent game draws (e.g. the Agent save icon) naturally overlap it.
  void DrawPromptGroupInScene(uint32_t group_id);
  void SetRenderDistancePreset(uint32_t preset);
  uint32_t GetRenderDistancePreset() const {
    return render_distance_preset_.load(std::memory_order_acquire);
  }
  float GetRenderDistanceMultiplier() const;
  static const char* GetRenderDistancePresetName(uint32_t preset);
  void SetShadowResPreset(uint32_t preset);
  uint32_t GetShadowResPreset() const {
    return pending_shadow_preset_.load(std::memory_order_acquire);
  }
  static const char* GetShadowResPresetName(uint32_t preset);
  void SetShadowDistPreset(uint32_t preset);
  uint32_t GetShadowDistPreset() const {
    return shadow_dist_preset_.load(std::memory_order_acquire);
  }
  float GetShadowDistMultiplier() const;
  static const char* GetShadowDistPresetName(uint32_t preset);
  void SetAnisoPreset(uint32_t preset);
  uint32_t GetAnisoPreset() const {
    return aniso_preset_.load(std::memory_order_acquire);
  }
  static const char* GetAnisoPresetName(uint32_t preset);
  void SetAntiAliasingPreset(uint32_t preset);
  uint32_t GetAntiAliasingPreset() const {
    return aa_preset_.load(std::memory_order_acquire);
  }
  static const char* GetAntiAliasingPresetName(uint32_t preset);
  void SetSharpnessPreset(uint32_t preset);
  uint32_t GetSharpnessPreset() const {
    return sharpness_preset_.load(std::memory_order_acquire);
  }
  float GetSharpnessAmount() const;
  static const char* GetSharpnessPresetName(uint32_t preset);
  void SetAoPreset(uint32_t preset);
  uint32_t GetAoPreset() const {
    return ao_preset_.load(std::memory_order_acquire);
  }
  static const char* GetAoPresetName(uint32_t preset);
  void SetRefreshRatePreset(uint32_t preset);
  uint32_t GetRefreshRatePreset() const {
    return refresh_rate_preset_.load(std::memory_order_acquire);
  }
  static const char* GetRefreshRatePresetName(uint32_t preset);
  static int32_t GetRefreshRatePresetHz(uint32_t preset);
  void SetVsyncPreset(uint32_t preset);
  uint32_t GetVsyncPreset() const {
    return vsync_preset_.load(std::memory_order_acquire);
  }
  static const char* GetVsyncPresetName(uint32_t preset);
  void StopBackgroundThreads();
  void Shutdown();

 private:
  NativeD3DDevice() = default;

  uint32_t AllocGuestStruct(uint32_t size, uint32_t res_type);
  GuestTexture* GetOrDiscoverTexture(uint32_t tex_addr, const uint32_t* snap_hdr_be = nullptr);
  GuestSurface* GetOrDiscoverSurface(uint32_t surf_addr, bool is_depth);
  void EnsureSurfaceMinSize(GuestSurface& surf, uint32_t min_w, uint32_t min_h);
  GuestShader* GetOrDiscoverShader(uint32_t shader_addr, bool is_pixel);
  const GuestVertexDecl* GetOrDiscoverVertexDecl(uint32_t decl_addr);
  void EnsureTextureUploaded(GuestTexture& tex);
  bool PrepareDrawPipeline(uint32_t device_addr, uint32_t prim_type);
  ID3D12PipelineState* GetOrCreatePso(const CompiledShader& vs, const CompiledShader* ps,
                                      const GuestVertexDecl* decl, uint32_t prim_type,
                                      const DXGI_FORMAT rt_formats[4], uint32_t num_rts,
                                      DXGI_FORMAT ds_format,
                                      const GuestSurface* ds_surf = nullptr,
                                      const uint8_t* dev_ptr = nullptr,
                                      uint32_t* out_stencil_ref = nullptr);
  void EnsurePsoLibraryInitialized();
  void StartPsoPrewarmThread();
  void FlushPsoLibrary(bool sync = false);
  void DrawVerticesLocked(uint32_t device_addr, uint32_t prim_type, uint32_t start_vertex,
                          uint32_t vertex_count);
  void DrawIndexedVerticesLocked(uint32_t device_addr, uint32_t prim_type, int32_t base_vertex,
                                 uint32_t start_index, uint32_t index_count);
  void DrawCustomAgentLocked(uint32_t owner_obj, uint32_t bundle_id, uint32_t pass,
                             uint32_t armor_lv, uint32_t tint_argb, const float world[16],
                             const float* bone_pal, uint32_t bone_count);
  void ClearLocked(uint32_t device_addr, uint32_t count, uint32_t rects_addr, uint32_t flags,
                   uint32_t color, float z, uint32_t stencil);
  void ClearFLocked(uint32_t device_addr, uint32_t flags, uint32_t rect_addr, uint32_t color_addr,
                    float z, uint32_t stencil);
  bool ShouldScaleSurface(uint32_t w, uint32_t h) const;
  bool IsShadowMapSurface(uint32_t w, uint32_t h, bool is_depth) const;
  float EffectiveShadowScale() const;
  static uint32_t ScaleDim(uint32_t v, float s);
  uint32_t ScaleX(uint32_t v) const;
  uint32_t ScaleY(uint32_t v) const;
  void ApplyPendingResolutionChange();
  void SaveGraphicsSettings() const;
  void BindRenderTargetsAndViewport(GuestSurface* const rt_surfs[4], GuestSurface* ds_surf,
                                    bool viewport_disabled, const uint8_t* dev_ptr = nullptr);
  bool AllocateStaticBuffer(ReplayCmdList* cmd, uint32_t alloc_bytes,
                            ID3D12Resource* src_upload_buf, uint64_t src_upload_off,
                            uint32_t copy_bytes, ComPtr<ID3D12Resource>& out_owned,
                            D3D12_GPU_VIRTUAL_ADDRESS& out_gpu_addr);
  void EnsureDefaultSamplers();
  void BindProgrammableVFetch(ReplayCmdList* cmd, const CompiledShader& vs,
                              const GuestVertexDecl* decl, uint32_t min_vtx_span,
                              D3D12_GPU_VIRTUAL_ADDRESS override_s0_gpu = 0,
                              uint32_t override_s0_bytes = 0, uint32_t override_s0_stride = 0,
                              uint32_t first_vtx = 0);
  bool EnsureBlitPipeline();
  ID3D12PipelineState* GetBlitPso(DXGI_FORMAT rtv_format);
  bool EnsureGammaBlitPipeline();
  ID3D12PipelineState* GetBlitGammaPso(DXGI_FORMAT rtv_format);
  bool EnsureGammaLutUploaded(ReplayCmdList* cmd);
  void BlitSrvToTarget(DescriptorHandle src_srv, D3D12_CPU_DESCRIPTOR_HANDLE dst_rtv,
                       uint32_t dst_w, uint32_t dst_h, DXGI_FORMAT dst_format,
                       uint32_t dst_x = 0, uint32_t dst_y = 0,
                       float u0 = 0.0f, float v0 = 0.0f, float du = 1.0f, float dv = 1.0f,
                       bool use_point = false, bool dst_is_backbuffer = false);
  void BlitSrvToBackbuffer(DescriptorHandle src_srv);

  struct StreamBinding {
    uint32_t vb_addr = 0;
    uint32_t offset = 0;
    uint32_t stride = 0;
  };

  struct BeginVerticesState {
    bool active = false;
    bool indexed = false;
    uint32_t device_addr = 0;
    uint32_t prim_type = 0;
    int32_t base_vertex = 0;
    uint32_t vertex_count = 0;
    uint32_t vertex_size = 0;
    uint32_t index_count = 0;
    uint32_t index_format = 0;
    uint32_t guest_staging_addr = 0;
    uint32_t guest_index_staging_addr = 0;
    bool has_saved_regs = false;
    uint32_t saved_regs[24]{};
    uint32_t saved_vs = 0;
    uint32_t saved_ps = 0;
    uint32_t saved_decl = 0;
    uint32_t saved_textures[20]{};
    std::array<uint8_t, 20 * 24> saved_fetch_consts{};
    std::array<uint8_t, 256 * 16> saved_vs_const_f{};
    std::array<uint8_t, 224 * 16> saved_ps_const_f{};
  };

  std::mutex mutex_;
  uint8_t* guest_base_ = nullptr;
  uint8_t* phys_base_ = nullptr;
  uint32_t device_guest_addr_ = 0;
  uint32_t dummy_ring_addr_ = 0;
  uint32_t completed_fence_addr_ = 0;
  uint32_t guest_width_ = 1280;
  uint32_t guest_height_ = 720;
  std::filesystem::path graphics_ini_path_;
  uint32_t monitor_preset_ = 0;
  std::atomic<uint32_t> pending_monitor_preset_{0};
  uint32_t res_preset_ = 0;  // 0=AUTO, 1=480p, 2=720p, 3=1080p, 4=1440p, 5=4K
  std::atomic<uint32_t> pending_res_preset_{0};
  uint32_t last_auto_mon_w_ = 0;
  uint32_t last_auto_mon_h_ = 0;
  uint32_t aspect_preset_ = 0;  // 0=AUTO, 1=4:3, 2=16:9, 3=16:10, 4=21:9, 5=32:9
  std::atomic<uint32_t> pending_aspect_preset_{0};
  uint32_t last_observed_win_w_ = 0;
  uint32_t last_observed_win_h_ = 0;
  uint64_t last_win_resize_swap_ = 0;
  std::atomic<uint32_t> render_distance_preset_{0};  // 0=DEFAULT, 1=2X, 2=4X, 3=6X, 4=8X
  uint32_t shadow_preset_ = 0;  // 0=DEFAULT, 1=XBOX, 2=2X, 3=3X, 4=4X
  std::atomic<uint32_t> pending_shadow_preset_{0};
  std::atomic<uint32_t> shadow_dist_preset_{0};  // 0=AUTO, 1=1X, 2=1.5X, 3=2X, 4=3X, 5=4X
  std::atomic<uint32_t> aniso_preset_{0};  // 0=XBOX, 1=2X, 2=4X, 3=8X, 4=16X
  float render_scale_x_ = 1.0f;
  float render_scale_y_ = 1.0f;
  uint32_t next_fence_ = 1;
  uint32_t last_resolved_tex_ = 0;

  // Resource maps keyed by guest address
  std::unordered_map<uint32_t, GuestVertexBuffer> vertex_buffers_;
  std::unordered_map<uint32_t, GuestIndexBuffer> index_buffers_;
  std::unordered_map<uint32_t, GuestTexture> textures_;
  // Maps physical/virtual data_addr -> canonical resolved D3DTexture guest_obj so aliased
  // D3DTexture headers pointing at the same resolve buffer (e.g. UNORM write + GPUSIGN_BIAS read)
  // share the live GPU resolve target and its per-tile snapshots.
  std::unordered_map<uint32_t, uint32_t> resolved_by_data_addr_;
  uint32_t resolved_data_addr_min_ = UINT32_MAX;
  uint32_t resolved_data_addr_max_ = 0;
  uint64_t resolve_gen_counter_ = 0;
  uint64_t surface_write_seq_ = 1;
  uint64_t tex_resolve_seq_ = 0;
  GuestTexture* ResolveTextureAlias(GuestTexture* tex);
  std::unordered_map<uint32_t, GuestSurface> surfaces_;
  std::unordered_map<uint32_t, GuestVertexDecl> vertex_decls_;
  std::unordered_map<uint32_t, GuestShader> shaders_;
  std::unordered_map<uint32_t, GuestQuery> queries_;
  struct PsoKey {
    uint64_t vs_hash;
    uint64_t ps_hash;
    uint64_t decl_hash;
    uint32_t topo_type;
    uint32_t num_rts;
    uint32_t rt_fmts[4];
    uint32_t ds_fmt;
    uint32_t rb_blend[4];
    uint32_t depth_ctrl;
    uint32_t stencil_masks;
    uint32_t color_mask;
    uint32_t cull_bits;
    int32_t depth_bias;
    uint32_t slope_bias_bits;
    uint32_t clamp_bias_bits;
  };
  struct ManifestInputElem {
    char semantic_name[32]{};
    uint32_t semantic_index = 0;
    uint32_t dxgi_format = 0;
    uint32_t input_slot = 0;
    uint32_t aligned_byte_offset = 0;
    uint32_t input_slot_class = 0;
    uint32_t instance_data_step_rate = 0;
  };
  struct PsoManifestEntry {
    uint64_t pso_hash = 0;
    PsoKey key{};
    std::vector<ManifestInputElem> layout;
  };

  std::vector<uint8_t> pso_library_blob_;  // must outlive pso_library_
  ComPtr<ID3D12PipelineLibrary> pso_library_;
  std::mutex pso_lib_mutex_;
  std::mutex pso_cache_mutex_;
  std::mutex pso_manifest_mutex_;
  std::mutex pso_io_mutex_;
  std::mutex pso_save_thread_mutex_;
  std::thread pso_save_thread_;
  uint64_t pso_save_gen_ = 0;
  std::vector<PsoManifestEntry> pso_manifest_entries_;
  std::unordered_set<uint64_t> pso_manifest_seen_;
  std::atomic<bool> pso_prewarm_stop_{false};
  std::thread pso_prewarm_thread_;
  bool pso_library_init_tried_ = false;
  std::atomic<bool> pso_library_dirty_{false};
  std::atomic<uint64_t> pso_library_dirty_swap_{0};
  std::atomic<uint64_t> stat_pso_lib_hits_{0};
  std::atomic<uint64_t> stat_pso_lib_misses_{0};
  std::unordered_map<uint64_t, ComPtr<ID3D12PipelineState>> pso_cache_;
  struct HotPsoEntry {
    uint64_t key_words[16]{};
    size_t key_size = 0;
    ID3D12PipelineState* pso = nullptr;
  };
  static constexpr size_t kHotPsoSlots = 4096;
  HotPsoEntry hot_pso_cache_[kHotPsoSlots]{};
  struct LastPsoFast {
    bool valid = false;
    uint64_t vs_hash = 0;
    uint64_t ps_hash = 0;
    uint64_t decl_hash = 0;
    uint32_t prim_type = 0;
    uint32_t num_rts = 0;
    DXGI_FORMAT rt_fmts[4]{};
    DXGI_FORMAT ds_fmt = DXGI_FORMAT_UNKNOWN;
    bool is_shadow_cast = false;
    uint32_t raw_depth_ctrl = 0;
    uint32_t raw_stencil_rm = 0;
    uint32_t raw_color_mask = 0;
    uint32_t raw_rb_blend[4]{};
    uint32_t raw_sc_mode = 0;
    uint32_t raw_scale = 0;
    uint32_t raw_offset = 0;
    uint32_t raw_clamp = 0;
    uint32_t stencil_ref = 0;
    ID3D12PipelineState* pso = nullptr;
  };
  LastPsoFast last_pso_fast_{};
  struct HotTexSlot {
    uint32_t addr = 0;
    uint32_t raw_dw0 = 0;
    uint32_t raw_dw1 = 0;
    uint32_t raw_dw2 = 0;
    uint32_t raw_dw5 = 0;
    GuestTexture* ptr = nullptr;
  };
  static constexpr size_t kHotTexSlots = 2048;
  std::array<HotTexSlot, kHotTexSlots> hot_tex_cache_{};
  static size_t HotTexIndex(uint32_t addr) {
    return static_cast<size_t>((addr * 2654435761u) >> 21) & (kHotTexSlots - 1u);
  }
  void InvalidateHotTex(uint32_t addr) {
    auto& slot = hot_tex_cache_[HotTexIndex(addr)];
    if (slot.addr == addr) slot = {};
  }
  struct LastRtFast {
    bool valid = false;
    uint64_t frame = UINT64_MAX;
    const GuestSurface* rt_ptrs[4]{};
    const GuestSurface* ds_ptr = nullptr;
    bool vp_disabled = false;
    bool scissor_en = false;
    uint32_t pred_mask = 0;
    uint32_t tiling_count = 0;
    LONG tile1_top = 0;
    uint32_t bb_w = 0;
    uint32_t bb_h = 0;
    uint8_t vp_bytes[24]{};
    uint8_t sc_bytes[16]{};
  };
  LastRtFast last_rt_fast_{};

  struct StaticBufferArena {
    ComPtr<ID3D12Resource> resource;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_base = 0;
    uint32_t capacity = 0;
    uint32_t cursor = 0;
  };
  std::vector<StaticBufferArena> static_buffer_arenas_;
  struct PlacedTexHeap {
    ComPtr<ID3D12Heap> heap;
    uint64_t capacity = 0;
    uint64_t cursor = 0;
  };
  std::vector<PlacedTexHeap> tex_heaps_;

  struct SliceMinMaxCache {
    static constexpr uint32_t kInlineCap = 4u;
    uint64_t last_key = UINT64_MAX;
    uint64_t last_val = 0;
    uint64_t inline_keys[kInlineCap]{};
    uint64_t inline_vals[kInlineCap]{};
    uint32_t inline_count = 0;
    struct Slot {
      uint64_t key = 0;  // empty iff (key & 0xFFFFFFFFull) == 0 (index_count > 0 for valid entries)
      uint64_t val = 0;
    };
    std::vector<Slot> overflow;
    uint32_t overflow_count = 0;
    bool Find(uint64_t key, uint64_t& out_val) {
      if (key == last_key) {
        out_val = last_val;
        return true;
      }
      for (uint32_t i = 0; i < inline_count; ++i) {
        if (inline_keys[i] == key) {
          last_key = key;
          last_val = inline_vals[i];
          out_val = last_val;
          return true;
        }
      }
      if (!overflow.empty()) {
        const size_t mask = overflow.size() - 1u;
        size_t idx = static_cast<size_t>((key * 11400714819323198485ull) >> 32) & mask;
        for (;;) {
          const auto& s = overflow[idx];
          if ((s.key & 0xFFFFFFFFull) == 0ull) return false;
          if (s.key == key) {
            last_key = key;
            last_val = s.val;
            out_val = s.val;
            return true;
          }
          idx = (idx + 1u) & mask;
        }
      }
      return false;
    }
    void Insert(uint64_t key, uint64_t val) {
      last_key = key;
      last_val = val;
      for (uint32_t i = 0; i < inline_count; ++i) {
        if (inline_keys[i] == key) {
          inline_vals[i] = val;
          return;
        }
      }
      if (inline_count < kInlineCap) {
        inline_keys[inline_count] = key;
        inline_vals[inline_count] = val;
        ++inline_count;
        return;
      }
      if (overflow.empty()) {
        overflow.resize(32u);
      } else if ((overflow_count + 1u) * 10u >= overflow.size() * 6u) {
        Rehash(overflow.size() * 2u);
      }
      const size_t mask = overflow.size() - 1u;
      size_t idx = static_cast<size_t>((key * 11400714819323198485ull) >> 48) & mask;
      for (;;) {
        auto& s = overflow[idx];
        if ((s.key & 0xFFFFFFFFull) == 0ull) {
          s.key = key;
          s.val = val;
          ++overflow_count;
          return;
        }
        if (s.key == key) {
          s.val = val;
          return;
        }
        idx = (idx + 1u) & mask;
      }
    }
    void Clear() {
      last_key = UINT64_MAX;
      last_val = 0;
      inline_count = 0;
      overflow.clear();
      overflow_count = 0;
    }
    void Rehash(size_t new_cap) {
      std::vector<Slot> nt(new_cap);
      const size_t mask = new_cap - 1u;
      for (const auto& s : overflow) {
        if ((s.key & 0xFFFFFFFFull) == 0ull) continue;
        size_t idx = static_cast<size_t>((s.key * 11400714819323198485ull) >> 32) & mask;
        while ((nt[idx].key & 0xFFFFFFFFull) != 0ull) idx = (idx + 1u) & mask;
        nt[idx] = s;
      }
      overflow.swap(nt);
    }
  };
  struct CachedGpuBuffer {
    ComPtr<ID3D12Resource> resource;  // non-null only for oversized (>4 MB) dedicated buffers
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    uint32_t data_addr = 0;
    uint32_t capacity = 0;
    uint32_t hashed_src_bytes = 0;
    uint64_t content_hash = 0;
    uint64_t created_frame = UINT64_MAX;
    uint64_t last_checked_frame = UINT64_MAX;
    uint64_t last_changed_frame = UINT64_MAX;
    uint32_t unchanged_frames = 0;
    bool is_dynamic = false;
    SliceMinMaxCache max_vtx_cache;
  };
  struct FlatGpuBufMap {
    struct Slot {
      uint64_t key = 0;
      uint32_t idx_plus_1 = 0;
    };
    static constexpr size_t kChunkSize = 256u;
    std::vector<std::unique_ptr<std::array<CachedGpuBuffer, kChunkSize>>> chunks;
    size_t count = 0;
    std::vector<Slot> table;
    CachedGpuBuffer* At(size_t i) {
      return &(*chunks[i >> 8])[i & (kChunkSize - 1u)];
    }
    static size_t HashSlot(uint64_t key, size_t mask) {
      return static_cast<size_t>((key * 11400714819323198485ull) >> 40) & mask;
    }
    CachedGpuBuffer* Find(uint64_t key) {
      if (table.empty()) return nullptr;
      const size_t mask = table.size() - 1u;
      size_t idx = HashSlot(key, mask);
      for (;;) {
        const auto& s = table[idx];
        if (s.idx_plus_1 == 0u) return nullptr;
        if (s.key == key) return At(s.idx_plus_1 - 1u);
        idx = (idx + 1u) & mask;
      }
    }
    CachedGpuBuffer* GetOrCreate(uint64_t key) {
      if (table.empty()) {
        table.resize(256u);
      } else if ((count + 1u) * 10u >= table.size() * 6u) {
        Rehash(table.size() * 2u);
      }
      const size_t mask = table.size() - 1u;
      size_t idx = HashSlot(key, mask);
      for (;;) {
        auto& s = table[idx];
        if (s.idx_plus_1 == 0u) {
          const size_t ci = count >> 8;
          if (ci >= chunks.size()) {
            chunks.push_back(std::make_unique<std::array<CachedGpuBuffer, kChunkSize>>());
          }
          CachedGpuBuffer* ptr = &(*chunks[ci])[count & (kChunkSize - 1u)];
          ++count;
          s.key = key;
          s.idx_plus_1 = static_cast<uint32_t>(count);
          return ptr;
        }
        if (s.key == key) return At(s.idx_plus_1 - 1u);
        idx = (idx + 1u) & mask;
      }
    }
    void Rehash(size_t new_cap) {
      std::vector<Slot> nt(new_cap);
      const size_t mask = new_cap - 1u;
      for (const auto& s : table) {
        if (s.idx_plus_1 == 0u) continue;
        size_t idx = HashSlot(s.key, mask);
        while (nt[idx].idx_plus_1 != 0u) idx = (idx + 1u) & mask;
        nt[idx] = s;
      }
      table.swap(nt);
    }
  };
  FlatGpuBufMap static_ib_cache_;
  FlatGpuBufMap static_vb_cache_;
  struct HotBufSlot {
    uint64_t key = UINT64_MAX;
    CachedGpuBuffer* entry = nullptr;
  };
  static constexpr size_t kHotBufSlots = 4096u;
  std::array<HotBufSlot, kHotBufSlots> hot_ib_cache_{};
  std::array<HotBufSlot, kHotBufSlots> hot_vb_cache_{};
  struct LastPoolVbSlot {
    uint32_t data_addr = 0;
    uint32_t capacity = 0;
    CachedGpuBuffer* entry = nullptr;
  };
  std::array<LastPoolVbSlot, 4> last_pool_vb_{};
  CachedGpuBuffer* LookupStaticIb(uint64_t key) {
    auto& slot = hot_ib_cache_[static_cast<size_t>((key * 11400714819323198485ull) >> 52)];
    if (slot.entry && slot.key == key) return slot.entry;
    CachedGpuBuffer* ptr = static_ib_cache_.GetOrCreate(key);
    slot.key = key;
    slot.entry = ptr;
    return ptr;
  }
  CachedGpuBuffer* LookupStaticVb(uint64_t key) {
    auto& slot = hot_vb_cache_[static_cast<size_t>((key * 11400714819323198485ull) >> 52)];
    if (slot.entry && slot.key == key) return slot.entry;
    CachedGpuBuffer* ptr = static_vb_cache_.GetOrCreate(key);
    slot.key = key;
    slot.entry = ptr;
    return ptr;
  }
  std::unordered_map<uint32_t, std::vector<uint64_t>> static_ib_keys_by_addr_;
  std::unordered_map<uint32_t, std::vector<uint64_t>> static_vb_keys_by_addr_;
  std::unordered_map<uint32_t, uint32_t> buffer_lock_counts_;
  std::unordered_set<uint32_t> pending_write_unlocks_;
  void InvalidateBufferCaches(uint32_t data_addr, bool mark_dynamic, uint32_t size_bytes = 0);
  void InvalidateFrameVFetchRange(uint32_t start_addr, uint32_t size_bytes);
  void ResetFrameVFetchTable();
  const GuestVertexBuffer* FindVertexBuffer(uint32_t vb_addr);
  const GuestIndexBuffer* FindIndexBuffer(uint32_t ib_addr);

  // Bound pipeline state
  std::array<uint32_t, 4> render_targets_{};
  uint32_t depth_stencil_ = 0;
  ViewportState viewport_{};
  ScissorRectState scissor_{};
  std::array<StreamBinding, 16> streams_{};
  uint32_t index_buffer_ = 0;
  std::array<uint32_t, 32> bound_textures_{};
  uint32_t vertex_decl_ = 0;
  uint32_t vertex_shader_ = 0;
  uint32_t pixel_shader_ = 0;

  // Shader constants (little-endian floats/ints ready for D3D12 upload)
  std::array<float, 256 * 4> vs_const_f_{};
  std::array<float, 224 * 4> ps_const_f_{};
  uint32_t vs_const_b_ = 0;
  uint32_t ps_const_b_ = 0;
  std::array<int32_t, 16 * 4> vs_const_i_{};
  std::array<int32_t, 16 * 4> ps_const_i_{};

  // Blend / depth / raster state
  bool alpha_blend_enable_ = false;
  uint32_t blend_op_ = 0;
  uint32_t src_blend_ = 1;
  uint32_t dest_blend_ = 0;
  uint32_t blend_op_alpha_ = 0;
  uint32_t src_blend_alpha_ = 1;
  uint32_t dest_blend_alpha_ = 0;

  BeginVerticesState begin_vertices_{};
  // Reusable scratch storage for EndVertices so we don't zero-init ~17 KB on the stack per call.
  uint32_t bv_live_regs_[24]{};
  uint32_t bv_live_textures_[20]{};
  std::array<uint8_t, 20 * 24> bv_live_fetch_consts_{};
  std::array<uint8_t, 256 * 16> bv_live_vs_const_f_{};
  std::array<uint8_t, 224 * 16> bv_live_ps_const_f_{};
  DescriptorHandle default_sampler_{};
  DescriptorHandle point_sampler_{};
  // Per-fetch-constant samplers (address modes + filters from CDevice texture fetch constants).
  std::unordered_map<uint64_t, DescriptorHandle> sampler_cache_;
  std::array<uint64_t, 20> last_sampler_key_{};
  std::array<uint32_t, 20> last_sampler_idx_{};
  std::array<bool, 20> last_sampler_valid_{};
  uint32_t GetFetchSamplerIndex(uint32_t fetch_slot, uint32_t aniso_preset_override = UINT32_MAX,
                                const uint8_t* dev_ptr_override = nullptr);
  DescriptorHandle default_null_srv_{};
  DescriptorHandle default_null_srv_3d_{};
  DescriptorHandle default_null_srv_cube_{};
  ComPtr<ID3D12Resource> dummy_zero_vb_;
  D3D12_GPU_VIRTUAL_ADDRESS dummy_zero_vb_addr_ = 0;
  ComPtr<ID3D12Resource> static_quad_ib_res_;
  D3D12_GPU_VIRTUAL_ADDRESS static_quad_ib_addr_ = 0;
  uint32_t static_quad_ib_bytes_ = 0;
  uint32_t static_quad_ib_cap_quads_ = 0;
  ComPtr<ID3D12Resource> static_fan_ib_res_;
  D3D12_GPU_VIRTUAL_ADDRESS static_fan_ib_addr_ = 0;
  uint32_t static_fan_ib_bytes_ = 0;
  uint32_t static_fan_ib_cap_verts_ = 0;
  bool defaults_created_ = false;

  // Fullscreen blit pipeline for scaling guest front-buffer / RT0 / Resolve targets
  ComPtr<ID3D12RootSignature> blit_root_sig_;
  std::vector<uint8_t> blit_vs_dxil_;
  std::vector<uint8_t> blit_ps_dxil_;
  std::unordered_map<uint32_t, ComPtr<ID3D12PipelineState>> blit_psos_;
  bool blit_ready_ = false;
  ComPtr<ID3D12RootSignature> blit_gamma_root_sig_;
  std::vector<uint8_t> blit_gamma_ps_dxil_;
  std::unordered_map<uint32_t, ComPtr<ID3D12PipelineState>> blit_gamma_psos_;
  bool blit_gamma_ready_ = false;
  std::mutex gamma_mutex_;
  std::array<uint16_t, 256 * 4> gamma_lut_rgba_{};
  std::atomic<uint64_t> gamma_gen_{0};
  std::atomic<bool> gamma_is_identity_{true};
  uint64_t gamma_uploaded_gen_ = 0;
  ComPtr<ID3D12Resource> gamma_lut_res_;
  DescriptorHandle gamma_lut_srv_{};
  D3D12_RESOURCE_STATES gamma_lut_state_ = D3D12_RESOURCE_STATE_COMMON;

  // Live post-process Ambient Occlusion (SSAO / CACAO / HBAO+) & Anti-Aliasing (FXAA / SMAA / DLAA / FSRAA / XeSS AA)
  AOPass ao_pass_;
  std::atomic<uint32_t> ao_preset_{0u};  // 0=OFF, 1=SSAO, 2=CACAO, 3=HBAO+
  std::atomic<uint32_t> display_mode_preset_{2u};  // 0=FULLSCREEN, 1=BORDERLESS, 2=WINDOWED
  std::atomic<uint32_t> refresh_rate_preset_{0u};  // 0=AUTO, 1=30..7=240, 8=UNCAPPED
  std::atomic<uint32_t> vsync_preset_{0u};         // 0=OFF, 1=ON
  std::atomic<uint32_t> fov_preset_{2u};           // 2=DEFAULT (1.0x)
  AAPass aa_pass_;
  std::atomic<uint32_t> aa_preset_{0u};  // 0=OFF, 1=FXAA, 2=SMAA, 3=DLAA, 4=FSRAA, 5=XESS AA
  std::atomic<uint32_t> sharpness_preset_{0u};  // 0=OFF, 1=20%..5=100%
  std::atomic<bool> aa_reset_history_{true};
  bool dlaa_jitter_active_ = false;
  float dlaa_jitter_x_ = 0.0f;
  float dlaa_jitter_y_ = 0.0f;
  uint32_t cur_frame_depth_surf_ = 0;
  bool cur_frame_ao_applied_ = false;
  bool cur_frame_aa_applied_ = false;
  bool cur_frame_sharp_applied_ = false;
  bool cur_frame_has_vp_ = false;
  bool prev_frame_has_vp_ = false;
  float cur_frame_vp_[16]{};
  float prev_frame_vp_[16]{};

  // Per-frame hash-indexed multi-slot constant-buffer deduplication ring caches
  static constexpr uint32_t kVsCbRingSlots = 64u;
  static constexpr uint32_t kPsCbRingSlots = 128u;
  static constexpr uint32_t kShCbRingSlots = 128u;
  static constexpr uint32_t kVfCbRingSlots = 32u;
  std::array<uint8_t, 256> vs_cb_ht_{};
  std::array<uint8_t, 512> ps_cb_ht_{};
  std::array<uint8_t, 512> sh_cb_ht_{};
  std::array<uint8_t, 128> vf_cb_ht_{};
  struct VsCbSlot {
    uint64_t frame = UINT64_MAX;
    uint64_t hash = 0;
    uint32_t bytes = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    std::array<uint8_t, 256 * 16> raw{};
  };
  struct PsCbSlot {
    uint64_t frame = UINT64_MAX;
    uint64_t hash = 0;
    uint32_t bytes = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    std::array<uint8_t, 224 * 16> raw{};
  };
  struct ShCbSlot {
    uint64_t frame = UINT64_MAX;
    uint64_t hash = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    std::array<uint32_t, 128> raw{};
  };
  struct VfCbSlot {
    uint64_t frame = UINT64_MAX;
    uint64_t hash = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    std::array<uint32_t, 68> raw{};
  };
  std::array<VsCbSlot, kVsCbRingSlots> vs_cb_ring_{};
  std::array<PsCbSlot, kPsCbRingSlots> ps_cb_ring_{};
  std::array<ShCbSlot, kShCbRingSlots> sh_cb_ring_{};
  std::array<VfCbSlot, kVfCbRingSlots> vf_cb_ring_{};
  // Per-frame dirty-chunk shadow state for Xbox 360 VS/PS float constants (CDevice+0 / +8).
  uint64_t vs_dirty_bits_ = ~0ull;
  uint64_t ps_dirty_bits_ = ~0ull;
  alignas(32) uint8_t vs_shadow_le_[256 * 16]{};
  alignas(32) uint8_t ps_shadow_le_[224 * 16]{};
  std::array<uint64_t, 64> vs_chunk_hash_{};
  std::array<uint64_t, 56> ps_chunk_hash_{};
  uint64_t vs_last_frame_ = UINT64_MAX;
  uint64_t ps_last_frame_ = UINT64_MAX;
  uint32_t vs_last_need_bytes_ = 0;
  uint32_t ps_last_need_bytes_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS vs_last_gpu_addr_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS ps_last_gpu_addr_ = 0;
  uint32_t last_vs_cb_slot_ = 0;
  uint32_t vs_cb_cursor_ = 0;
  uint32_t vs_miss_streak_ = 0;
  uint64_t vs_miss_frame_ = UINT64_MAX;
  uint32_t last_ps_cb_slot_ = 0;
  uint32_t ps_cb_cursor_ = 0;
  uint32_t last_sh_cb_slot_ = 0;
  uint32_t sh_cb_cursor_ = 0;
  uint32_t last_vf_cb_slot_ = 0;
  uint32_t vf_cb_cursor_ = 0;
  // L0 1-slot + L1 64-slot direct-mapped hot lookup caches (invalidated on ResourceRelease).
  static constexpr size_t kHotShaderSlots = 64u;
  struct HotShaderSlot {
    uint32_t addr = 0;
    GuestShader* ptr = nullptr;
  };
  struct HotDeclSlot {
    uint32_t addr = 0;
    const GuestVertexDecl* ptr = nullptr;
  };
  static size_t HotObjIndex(uint32_t addr) {
    return static_cast<size_t>((addr * 2654435761u) >> 26) & (kHotShaderSlots - 1u);
  }
  uint32_t hot_vs_addr_ = 0;
  GuestShader* hot_vs_ptr_ = nullptr;
  std::array<HotShaderSlot, kHotShaderSlots> hot_vs_table_{};
  uint32_t hot_ps_addr_ = 0;
  GuestShader* hot_ps_ptr_ = nullptr;
  std::array<HotShaderSlot, kHotShaderSlots> hot_ps_table_{};
  uint32_t hot_decl_addr_ = 0;
  const GuestVertexDecl* hot_decl_ptr_ = nullptr;
  std::array<HotDeclSlot, kHotShaderSlots> hot_decl_table_{};
  std::array<uint32_t, 5> hot_surf_addr_{};  // 0..3 rotating color RTs, 4 = depth
  std::array<GuestSurface*, 5> hot_surf_ptr_{};
  uint32_t hot_surf_cursor_ = 0;
  static constexpr size_t kHotVbSlots = 256u;
  std::array<uint32_t, kHotVbSlots> hot_vb_addr_{};
  std::array<const GuestVertexBuffer*, kHotVbSlots> hot_vb_ptr_{};
  static size_t HotVbIndex(uint32_t addr) {
    return static_cast<size_t>((addr * 2654435761u) >> 24) & (kHotVbSlots - 1u);
  }
  uint32_t hot_ib_addr_ = 0;
  const GuestIndexBuffer* hot_ib_ptr_ = nullptr;
  // Reusable scratch buffers for DrawVerticesUP(D3DPT_RECTLIST) and texture uploads.
  std::vector<uint8_t> rectlist_swap_scratch_;
  std::vector<uint8_t> rectlist_v3_scratch_;
  std::vector<uint8_t> tex_row_scratch_;
  std::vector<uint8_t> tex_block_scratch_;
  std::vector<uint8_t> vb_expand_scratch_;
  // Cached list of full-res / half-res depth surfaces for Clear() mirroring.
  std::vector<uint32_t> depth_mirror_addrs_;
  bool depth_mirror_dirty_ = true;
  uint64_t xenos_state_frame_ = UINT64_MAX;
  bool xenos_root_bound_ = false;
  bool xenos_ia_bound_ = false;
  uint64_t rt_state_frame_ = UINT64_MAX;
  bool rt_state_valid_ = false;
  uint32_t last_num_rts_ = 0;
  std::array<SIZE_T, 4> last_rtvs_{};
  SIZE_T last_dsv_ = 0;
  D3D12_VIEWPORT last_vp_{};
  D3D12_RECT last_sc_{};
  ID3D12PipelineState* last_pso_ = nullptr;
  D3D_PRIMITIVE_TOPOLOGY last_topo_ = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
  uint32_t last_stencil_ref_ = UINT32_MAX;
  uint32_t last_blend_factor_bits_[4]{};
  bool last_blend_factor_valid_ = false;
  D3D12_GPU_VIRTUAL_ADDRESS last_bound_vs_cb_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_bound_ps_cb_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_bound_sh_cb_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_vf_cb_ = 0;
  std::array<D3D12_GPU_VIRTUAL_ADDRESS, 4> last_vf_srv_{};
  D3D12_INDEX_BUFFER_VIEW last_ibv_{};
  std::array<D3D12_VERTEX_BUFFER_VIEW, 4> last_vbv_{};
  inline void BindVbvIfChanged(ReplayCmdList* cmd, uint32_t slot,
                               const D3D12_VERTEX_BUFFER_VIEW& vbv) {
    if (slot < 4u) {
      auto& cur = last_vbv_[slot];
      if (cur.BufferLocation == vbv.BufferLocation && cur.SizeInBytes == vbv.SizeInBytes &&
          cur.StrideInBytes == vbv.StrideInBytes) {
        return;
      }
      cur = vbv;
    }
    cmd->IASetVertexBuffers(slot, 1, &vbv);
  }
  inline void BindIbvIfChanged(ReplayCmdList* cmd,
                               const D3D12_INDEX_BUFFER_VIEW& ibv) {
    if (last_ibv_.BufferLocation == ibv.BufferLocation &&
        last_ibv_.SizeInBytes == ibv.SizeInBytes && last_ibv_.Format == ibv.Format) {
      return;
    }
    last_ibv_ = ibv;
    cmd->IASetIndexBuffer(&ibv);
  }

  struct TexSlotCache {
    uint32_t addr = 0;
    uint64_t frame = UINT64_MAX;
    uint64_t resolve_gen = UINT64_MAX;
    uint32_t pred_mask = 0;
    uint32_t tiling_count = 0;
    uint8_t rt_half_res = 0;
    uint32_t srv_2d = 0;
    uint32_t srv_cube = 0;
    uint32_t bias_bits = 0;
    uint32_t fc_dw0 = 0;
    uint32_t fc_dw3 = 0;
    uint32_t fc_dw4 = 0;
    uint32_t aniso_preset = UINT32_MAX;
    uint32_t sampler_idx = 0;
  };
  std::array<TexSlotCache, 20> tex_slot_cache_{};
  bool tex_cb_valid_ = false;
  uint32_t tex_dirty_mask_ = 0xFFFFFu;
  uint64_t cached_tex_cb_frame_ = UINT64_MAX;
  uint64_t cached_tex_cb_resolve_gen_ = UINT64_MAX;
  uint32_t cached_tex_cb_aniso_ = UINT32_MAX;
  uint32_t cached_tex_cb_pred_mask_ = 0;
  uint32_t cached_tex_cb_tiling_count_ = 0;
  uint8_t cached_tex_cb_rt_half_res_ = 0;
  alignas(32) uint32_t shared_cb_buf_[128]{};
  const GuestShader* last_prepared_vs_ = nullptr;
  const GuestVertexDecl* last_prepared_decl_ = nullptr;

  struct ResolvedVFetchSlot {
    uint8_t valid = 0;
    uint8_t stream = 0;
    uint16_t type = 0;
    uint32_t offset = 0;
  };
  struct CachedVFetchMapping {
    uint64_t vs_hash = 0;
    uint64_t decl_hash = 0;
    uint8_t count = 0;
    ResolvedVFetchSlot slots[16]{};
  };
  std::unordered_map<uint64_t, CachedVFetchMapping> vfetch_map_cache_;
  uint64_t last_vf_map_vs_ = 0;
  uint64_t last_vf_map_decl_ = 0;
  const CachedVFetchMapping* last_vf_map_ptr_ = nullptr;

  struct FrameVFetchVb {
    uint32_t key = 0;
    uint32_t gen = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    uint32_t bytes = 0;
    uint64_t sample_hash = 0;
    bool is_promoted = false;
  };
  static constexpr uint32_t kFrameVFetchTableSize = 4096u;  // power of 2
  uint64_t frame_vfetch_vb_frame_ = UINT64_MAX;
  uint32_t frame_vfetch_gen_ = 1u;
  std::array<FrameVFetchVb, kFrameVFetchTableSize> frame_vfetch_table_{};

  // Persistent per-slice cache for programmable-vfetch draws whose parent physical VB pool
  // was marked dynamic (e.g. shared pool mixing static meshes and dynamic/streamed data).
  // Slices that stay unchanged across frames are promoted to DEFAULT-heap VRAM and stop
  // re-uploading every frame; slices that keep mutating stay in the per-frame upload ring.
  struct VFetchSliceEntry {
    ComPtr<ID3D12Resource> resource;
    D3D12_GPU_VIRTUAL_ADDRESS static_gpu_addr = 0;
    uint32_t capacity = 0;
    uint32_t arena_capacity = 0;
    uint64_t content_hash = 0;
    uint32_t unchanged_frames = 0;
    uint32_t changes = 0;
    uint64_t last_seen_frame = UINT64_MAX;
    uint64_t last_hash_check_frame = UINT64_MAX;
  };
  struct HotVfSliceSlot {
    uint32_t key = 0;
    uint32_t idx_plus_1 = 0;
  };
  struct RetiredVFetchSlice {
    uint64_t retire_frame = 0;
    ID3D12Resource* arena_res = nullptr;
    uint64_t arena_off = 0;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    uint32_t capacity = 0;
  };
  struct FlatVfSliceMap {
    struct Slot {
      uint32_t key = 0;
      uint32_t idx_plus_1 = 0;
    };
    std::vector<VFetchSliceEntry> pool;
    std::vector<uint32_t> free_list;
    std::vector<Slot> table;
    size_t count = 0;
    static size_t HashSlot(uint32_t key, size_t mask) {
      return static_cast<size_t>((static_cast<uint64_t>(key) * 11400714819323198485ull) >> 32) &
             mask;
    }
    size_t size() const { return count; }
    uint32_t GetOrCreateIdxPlus1(uint32_t key) {
      if (table.empty()) {
        table.resize(1024u);
      } else if ((count + 1u) * 10u >= table.size() * 6u) {
        Rehash(table.size() * 2u);
      }
      const size_t mask = table.size() - 1u;
      size_t idx = HashSlot(key, mask);
      for (;;) {
        auto& s = table[idx];
        if (s.idx_plus_1 == 0u) {
          uint32_t pool_idx = 0u;
          if (!free_list.empty()) {
            pool_idx = free_list.back();
            free_list.pop_back();
            pool[pool_idx] = VFetchSliceEntry{};
          } else {
            pool_idx = static_cast<uint32_t>(pool.size());
            pool.emplace_back();
          }
          ++count;
          s.key = key;
          s.idx_plus_1 = pool_idx + 1u;
          return s.idx_plus_1;
        }
        if (s.key == key) return s.idx_plus_1;
        idx = (idx + 1u) & mask;
      }
    }
    void EraseAtTableSlot(size_t hole) {
      const uint32_t pool_idx = table[hole].idx_plus_1 - 1u;
      pool[pool_idx] = VFetchSliceEntry{};
      free_list.push_back(pool_idx);
      --count;
      const size_t mask = table.size() - 1u;
      size_t cur = (hole + 1u) & mask;
      while (table[cur].idx_plus_1 != 0u) {
        const size_t ideal = HashSlot(table[cur].key, mask);
        if ((hole <= cur) ? (ideal <= hole || ideal > cur) : (ideal <= hole && ideal > cur)) {
          table[hole] = table[cur];
          hole = cur;
        }
        cur = (cur + 1u) & mask;
      }
      table[hole] = {};
    }
    void Rehash(size_t new_cap) {
      std::vector<Slot> nt(new_cap);
      const size_t mask = new_cap - 1u;
      for (const auto& s : table) {
        if (s.idx_plus_1 == 0u) continue;
        size_t idx = HashSlot(s.key, mask);
        while (nt[idx].idx_plus_1 != 0u) idx = (idx + 1u) & mask;
        nt[idx] = s;
      }
      table.swap(nt);
    }
  };
  static constexpr size_t kHotVfSliceSlots = 4096u;
  static size_t HotVfSliceIndex(uint32_t key) {
    return static_cast<size_t>((static_cast<uint64_t>(key) * 11400714819323198485ull) >> 52) &
           (kHotVfSliceSlots - 1u);
  }
  FlatVfSliceMap vfetch_slice_cache_;
  std::array<HotVfSliceSlot, kHotVfSliceSlots> hot_vf_slice_cache_{};
  std::vector<RetiredVFetchSlice> retired_vfetch_slices_;
  std::vector<RetiredVFetchSlice> free_vfetch_slices_;
  size_t vfetch_slice_prune_cursor_ = 0;
  uint64_t stat_vfetch_slice_static_bytes_ = 0;
  uint64_t vfetch_slice_last_prune_frame_ = UINT64_MAX;

  // Diagnostic counters
  uint64_t stat_swaps_ = 0;
  uint64_t stat_clears_ = 0;
  uint64_t stat_draws_ = 0;
  uint64_t stat_draws_submitted_ = 0;
  uint64_t stat_draws_no_shader_ = 0;
  uint64_t stat_draws_no_pso_ = 0;
  uint64_t stat_resolves_ = 0;
  uint64_t stat_vs_created_ = 0;
  uint64_t stat_ps_created_ = 0;
  uint64_t stat_vs_valid_ = 0;
  uint64_t stat_ps_valid_ = 0;
  uint64_t stat_vf_draws_ = 0;
  uint64_t stat_vf_bytes_ = 0;
  uint64_t stat_bv_flushed_ = 0;
  std::atomic<bool> begin_vertices_active_{false};
  std::atomic<const char*> last_op_{"init"};
  std::atomic<bool> in_op_{false};

  // Tier 3 Phase B: replay-worker execution of PrepareDrawPipeline / PSO / texture / VB / IB / CB.
  struct DynSliceOverride {
    const uint8_t* ptr = nullptr;
    uint32_t bytes = 0;
    bool is_known_virtual = false;
    bool is_32bit = false;
    uint32_t first_vtx = 0;
  };
  class GuestDynRing {
   public:
    static constexpr size_t kCapacity = 64u * 1024u * 1024u;  // 64 MB power-of-2
    static constexpr size_t kMask = kCapacity - 1u;
    bool Init();
    void Destroy();
    bool AllocateAndCopy(const uint8_t* src, uint32_t bytes, SpscCmdRing& cmd_ring,
                         uint64_t& out_pos);
    const uint8_t* PtrAt(uint64_t pos) const {
      return buf_.get() + static_cast<size_t>(pos & kMask);
    }
    uint64_t write_pos() const { return pending_write_pos_; }
    void ConsumeUpTo(uint64_t end_pos) {
      if (end_pos > local_read_pos_) {
        local_read_pos_ = end_pos;
        read_pos_.store(local_read_pos_, std::memory_order_release);
      }
    }
   private:
    void WaitForSpace(size_t needed, SpscCmdRing& cmd_ring);
    std::unique_ptr<uint8_t[]> buf_;
    alignas(64) uint64_t pending_write_pos_ = 0;
    uint64_t cached_read_pos_ = 0;
    alignas(64) uint64_t local_read_pos_ = 0;
    std::atomic<uint64_t> read_pos_{0};
  };
  struct GuestBufMeta {
    uint32_t data_addr = 0;
    uint32_t size_bytes = 0;
    bool is_32bit = false;
    bool owns_obj = false;
    bool owns_data = false;
  };
  struct GuestSurfMeta {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t tile_height = 0;
  };
  struct PendingDeclReg {
    uint32_t obj = 0;
    bool owns_obj = false;
    GuestVertexDecl decl;
  };
  struct PendingShaderReg {
    uint32_t obj = 0;
    bool is_pixel = false;
    bool owns_obj = false;
    std::shared_ptr<CompiledShader> compiled;
  };
  void EnsurePhaseBInitialized();
  const uint8_t* ActiveCDevicePtr() const;
  void PublishDynamicPhysAddr(uint32_t addr);
  bool IsDynamicPhysAddr(uint32_t addr) const;
  struct GuestStreamBound {
    uint8_t mode = 0;         // 0=full, 1=direct, 2=scaled, 3=const_bounded, 4=unused, 5=ribbon_ring
    uint8_t bound_flags = 0;  // mode 2: bit0=has_const_scale; mode 3: bit0=lit_a, bit1=lit_b
    uint8_t const_comp = 0;
    uint8_t bias_comp = 0;
    uint16_t const_reg = 0;
    uint16_t bias_reg = 0;
    float min_scale = 1.0f;   // mode 2: literal min_scale; mode 3: literal a
    float max_scale = 0.0f;   // mode 2: literal max_scale; mode 3: literal b
  };
  struct GuestVsVFetchInfo {
    bool valid = false;
    bool prog_vfetch = false;
    GuestStreamBound stream[4]{};
  };
  struct GuestVsVFetchSlot {
    std::atomic<uint32_t> seq{0};  // 0=empty, odd=writing, even=stable
    uint64_t key = 0;              // (uint64_t(vs_addr) << 32) | decl_addr
    uint64_t content_hash = 0;     // vs.hash ^ (decl ? decl->hash : 0)
    uint8_t prog_vfetch = 0;
    GuestStreamBound stream[4]{};
  };
  void PublishVsVFetchInfo(uint32_t vs_addr, uint32_t decl_addr, const CompiledShader& vs,
                           const GuestVertexDecl* decl);
  GuestVsVFetchInfo QueryVsVFetchInfo(uint32_t vs_addr, uint32_t decl_addr) const;
  static bool ComputeGuestVFetchStreamSlice(const GuestStreamBound& b, uint32_t first_in,
                                            uint32_t span_in, const uint8_t* guest_base,
                                            uint32_t dev_addr, uint32_t& out_fv,
                                            uint32_t& out_cnt);
  void SyncAndPushGuestState(bool need_regs_and_consts, bool need_streams, uint32_t live_ib);
  void SyncAndPushGuestStateUnlocked(SpscCmdRing& ring, bool need_regs_and_consts,
                                     bool need_streams, uint32_t live_ib);
  void ExecuteWorkerPacket(const CmdPacketHeader& hdr, const uint8_t* payload);
  void PublishWorkerStats();
  void ClearWorkerLocked(uint32_t flags, uint32_t color, float z, uint32_t stencil);
  void ClearFWorkerLocked(uint32_t flags, uint32_t argb, float z, uint32_t stencil);
  void ResolveWorkerLocked(const CmdDevResolve& p);
  void SwapBlitWorkerLocked(uint32_t front_buffer_addr, uint64_t next_fence_val);
  void DrawPromptGroupWorkerLocked(uint32_t group_id);
  void ResourceReleaseWorkerLocked(uint32_t res_addr, bool is_query);
  void QueryIssueWorkerLocked(uint32_t query_addr, uint32_t flags);
  void InvalidateTexWorkerLocked(uint32_t tex_addr, uint32_t new_data_addr, bool set_data_addr,
                                 bool new_owns_data, uint32_t new_data_bytes = 0u);
  void DrawVerticesUPWorkerLocked(uint32_t prim_type, uint32_t vertex_count, uint32_t stride,
                                  const uint8_t* vb_src, uint32_t vb_bytes);
  void DrawIndexedVerticesUPWorkerLocked(uint32_t prim_type, uint32_t min_vertex,
                                         uint32_t num_vertices, uint32_t index_count,
                                         uint32_t index_format, uint32_t stride,
                                         const uint8_t* ib_src, uint32_t ib_bytes,
                                         const uint8_t* vb_src, uint32_t vb_bytes);
  void SnapshotGuestDrawVertices(uint32_t device_addr, uint32_t prim_type, uint32_t start_vertex,
                                 uint32_t vertex_count);
  void SnapshotGuestDrawIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                        int32_t base_vertex, uint32_t start_index,
                                        uint32_t index_count);
  void SnapshotGuestDrawVerticesUP(uint32_t device_addr, uint32_t prim_type, uint32_t vertex_count,
                                   uint32_t data_addr, uint32_t stride);
  void SnapshotGuestDrawIndexedVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                          uint32_t min_vertex, uint32_t num_vertices,
                                          uint32_t index_count, uint32_t index_data_addr,
                                          uint32_t index_format, uint32_t vertex_data_addr,
                                          uint32_t stride);
  bool QueryGuestSurfDims(uint32_t surf_addr, GuestSurfMeta& out);
  bool LookupGuestVb(uint32_t vb_addr, uint32_t& out_data, uint32_t& out_size, bool& out_virtual);
  bool LookupGuestIb(uint32_t ib_addr, uint32_t& out_data, uint32_t& out_size, bool& out_32,
                     bool& out_virtual);
  void HandleGuestSyncReset();

  bool phase_b_hook_installed_ = false;
  bool phase_b_cached_ = false;
  GuestDynRing dyn_ring_;
  std::mutex guest_meta_mutex_;
  std::unordered_map<uint32_t, GuestBufMeta> guest_vbs_;
  std::unordered_map<uint32_t, GuestBufMeta> guest_ibs_;
  std::unordered_set<uint32_t> guest_texs_;
  std::unordered_map<uint32_t, GuestSurfMeta> guest_surfs_;
  std::unordered_map<uint32_t, std::shared_ptr<GuestQueryResult>> guest_query_results_;
  std::unordered_map<uint32_t, uint32_t> guest_buf_lock_counts_;
  std::unordered_set<uint32_t> guest_pending_unlocks_;
  alignas(64) std::array<std::atomic<uint64_t>, 8> guest_dyn_bloom_{};
  mutable std::array<uint32_t, 4> guest_dyn_mru_{};  // guest render thread only
  mutable uint32_t guest_dyn_mru_pos_ = 0;
  static constexpr size_t kDynPhysSlots = 4096u;
  std::array<std::atomic<uint32_t>, kDynPhysSlots> guest_dyn_phys_{};
  static constexpr size_t kVsProgVfSlots = 1024u;
  std::array<GuestVsVFetchSlot, kVsProgVfSlots> guest_vs_vfetch_slots_{};
  struct PublishedVfMemo {
    uint64_t key = 0;
    uint64_t content_hash = 0;
  };
  static constexpr size_t kPublishedVfMemoSlots = 512u;
  std::array<PublishedVfMemo, kPublishedVfMemoSlots> published_vf_memo_{};
  uint64_t last_published_vf_key_ = 0;
  uint64_t last_published_vf_hash_ = 0;
  struct GuestIbMinMaxEntry {
    uint64_t swap_gen = UINT64_MAX;
    uint32_t ib_data = 0;
    uint32_t start_index = 0;
    uint32_t index_count = 0;
    uint32_t is_32 = 0;
    uint32_t sample_first = 0;
    uint32_t sample_mid = 0;
    uint32_t sample_last = 0;
    uint32_t min_vtx = 0;
    uint32_t max_vtx = 0;
  };
  static constexpr size_t kGuestIbMinMaxSlots = 1024u;
  std::array<GuestIbMinMaxEntry, kGuestIbMinMaxSlots> guest_ib_minmax_cache_{};
  std::atomic<uint32_t> guest_vbs_count_{0};
  std::atomic<uint32_t> guest_ibs_count_{0};
  struct GuestBufLookupCacheEntry {
    std::atomic<uint32_t> seq{0};  // 0=empty, odd=writing, even>0=valid
    uint32_t addr = 0;
    uint32_t data = 0;
    uint32_t size = 0;
    uint8_t is_virtual = 0;
    uint8_t is_32bit = 0;
  };
  static constexpr size_t kGuestVbLookupSlots = 4096u;
  static constexpr size_t kGuestIbLookupSlots = 2048u;
  static size_t GuestVbCacheSlot(uint32_t addr) {
    return static_cast<size_t>((addr * 2654435761u) >> 20) & (kGuestVbLookupSlots - 1u);
  }
  static size_t GuestIbCacheSlot(uint32_t addr) {
    return static_cast<size_t>((addr * 2654435761u) >> 21) & (kGuestIbLookupSlots - 1u);
  }
  static void WriteGuestBufCacheSlot(GuestBufLookupCacheEntry& slot, uint32_t addr, uint32_t data,
                                     uint32_t size, uint8_t is_virtual, uint8_t is_32bit) {
    const uint32_t s0 = slot.seq.load(std::memory_order_relaxed);
    slot.seq.store(s0 + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot.addr = addr;
    slot.data = data;
    slot.size = size;
    slot.is_virtual = is_virtual;
    slot.is_32bit = is_32bit;
    slot.seq.store(s0 + 2u, std::memory_order_release);
  }
  static void InvalidateGuestBufCacheSlot(GuestBufLookupCacheEntry& slot, uint32_t addr) {
    const uint32_t s0 = slot.seq.load(std::memory_order_relaxed);
    if (s0 == 0u || slot.addr != addr) return;
    slot.seq.store(s0 + 1u, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    slot.addr = 0u;
    slot.seq.store(s0 + 2u, std::memory_order_release);
  }
  std::array<GuestBufLookupCacheEntry, kGuestVbLookupSlots> guest_vb_lookup_cache_{};
  std::array<GuestBufLookupCacheEntry, kGuestIbLookupSlots> guest_ib_lookup_cache_{};
  std::mutex dev_reg_mutex_;
  std::deque<PendingDeclReg> pending_decl_regs_;
  std::deque<PendingShaderReg> pending_shader_regs_;
  std::array<StreamBinding, 4> guest_streams_{};
  uint32_t guest_index_buffer_ = 0;
  std::array<uint32_t, 4> guest_render_targets_{};
  uint32_t guest_depth_stencil_ = 0;
  uint32_t guest_last_pred_mask_ = UINT32_MAX;
  uint64_t guest_swaps_ = 0;
  uint64_t guest_vs_dirty_ = ~0ull;
  uint64_t guest_ps_dirty_ = ~0ull;
  bool guest_has_tex_ = false;
  bool guest_has_fc_ = false;
  bool guest_has_regs_ = false;
  bool guest_has_streams_ = false;
  CmdDevTextures guest_last_tex_{};
  uint32_t guest_last_tex_hdr_[20][6]{};
  uint32_t guest_tex_hdr_valid_mask_ = 0u;
  uint32_t guest_tex_hdr_checked_mask_ = 0u;
  uint32_t guest_tex_nonzero_mask_ = 0u;
  uint64_t guest_tex_hdr_last_swap_ = UINT64_MAX;
  CmdDevFetchConsts guest_last_fc_{};
  CmdDevDrawRegs guest_last_regs_{};
  CmdDevStreams guest_last_streams_{};
  alignas(16) uint8_t worker_cdev_buf_[CDeviceOffset::kSize]{};
  bool worker_cdev_active_ = false;
  uint32_t worker_tex_hdr_[20][6]{};
  uint32_t worker_tex_hdr_valid_mask_ = 0u;
  DynSliceOverride worker_ib_override_{};
  std::array<DynSliceOverride, 4> worker_vb_override_{};
  struct HeaderMetaOverride {
    uint32_t data_addr = 0;
    uint32_t size_bytes = 0;
    bool is_virtual = false;
    bool is_32bit = false;
    bool valid = false;
  };
  HeaderMetaOverride worker_ib_meta_{};
  std::array<HeaderMetaOverride, 4> worker_vb_meta_{};
  std::atomic<uint64_t> pub_stat_swaps_{0};
  std::atomic<uint64_t> pub_stat_clears_{0};
  std::atomic<uint64_t> pub_stat_draws_{0};
  std::atomic<uint64_t> pub_stat_draws_submitted_{0};
  std::atomic<uint64_t> pub_stat_draws_no_shader_{0};
  std::atomic<uint64_t> pub_stat_draws_no_pso_{0};
  std::atomic<uint64_t> pub_stat_resolves_{0};
  std::atomic<uint64_t> pub_stat_vs_created_{0};
  std::atomic<uint64_t> pub_stat_ps_created_{0};
  std::atomic<uint64_t> pub_stat_vs_valid_{0};
  std::atomic<uint64_t> pub_stat_ps_valid_{0};
  std::atomic<uint64_t> pub_stat_vf_draws_{0};
  std::atomic<uint64_t> pub_stat_vf_bytes_{0};
  std::atomic<uint64_t> pub_stat_pred_skipped_{0};
  std::atomic<uint64_t> pub_stat_bv_flushed_{0};
};

}  // namespace crackdown2::renderer
