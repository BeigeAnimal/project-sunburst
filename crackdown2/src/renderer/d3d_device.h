#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "renderer/d3d12_backend.h"
#include "renderer/d3d_types.h"
#include "renderer/shader_cache.h"

namespace crackdown2::renderer {

struct GuestVertexBuffer {
  uint32_t guest_obj = 0;
  uint32_t data_addr = 0;
  uint32_t size_bytes = 0;
  uint32_t usage = 0;
};

struct GuestIndexBuffer {
  uint32_t guest_obj = 0;
  uint32_t data_addr = 0;
  uint32_t size_bytes = 0;
  bool is_32bit = false;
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
  uint64_t uploaded_hash = 0;
  uint64_t last_checked_frame = UINT64_MAX;
  uint64_t resolve_gen = 0;
  uint64_t stitched_gen = 0;
  ComPtr<ID3D12Resource> resource;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
  DescriptorHandle srv{};
  DescriptorHandle rtv{};
  // Per-tile snapshots for tile-sized textures reused across predicated tiles (e.g. 1280x484 normals).
  struct TileVariant {
    ComPtr<ID3D12Resource> resource;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    DescriptorHandle srv{};
    DescriptorHandle rtv{};
  };
  std::array<TileVariant, 2> tile_variants{};
  bool has_tile_variants = false;
};

struct GuestSurface {
  uint32_t guest_obj = 0;
  uint32_t width = 1280;
  uint32_t height = 720;
  uint32_t tile_height = 0;  // Original per-tile height (e.g. 242) when upgraded to full half-res (360)
  uint32_t xenos_format = GPUTEXTUREFORMAT_8_8_8_8;
  DXGI_FORMAT dxgi_format = DXGI_FORMAT_R8G8B8A8_UNORM;
  bool is_depth = false;
  bool cleared_by_resolve = false;
  float last_clear_z = -1.0f;
  ComPtr<ID3D12Resource> resource;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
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
  uint64_t hash = 0;
};

struct GuestShader {
  uint32_t guest_obj = 0;
  bool is_pixel = false;
  std::shared_ptr<CompiledShader> compiled;
};

struct GuestQuery {
  uint32_t guest_obj = 0;
  uint32_t type = 0;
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
};

// Native D3D9x state machine & resource tracker translating Crackdown 2's
// hooked D3D calls into D3D12 commands via D3D12Backend + ShaderCache.
class NativeD3DDevice {
 public:
  static NativeD3DDevice& Instance();

  void SetGuestMemoryBase(uint8_t* base) { guest_base_ = base; }
  void SetPhysicalMemoryBase(uint8_t* base) { phys_base_ = base; }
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
  void SetStreamSource(uint32_t device_addr, uint32_t stream, uint32_t vb_addr,
                       uint32_t offset_bytes, uint32_t stride);
  void SetIndices(uint32_t device_addr, uint32_t ib_addr);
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

 private:
  NativeD3DDevice() = default;

  uint32_t AllocGuestStruct(uint32_t size, uint32_t res_type);
  GuestTexture* GetOrDiscoverTexture(uint32_t tex_addr);
  GuestSurface* GetOrDiscoverSurface(uint32_t surf_addr, bool is_depth);
  void EnsureSurfaceMinSize(GuestSurface& surf, uint32_t min_w, uint32_t min_h);
  GuestShader* GetOrDiscoverShader(uint32_t shader_addr, bool is_pixel);
  const GuestVertexDecl* GetOrDiscoverVertexDecl(uint32_t decl_addr);
  void EnsureTextureUploaded(GuestTexture& tex);
  bool PrepareDrawPipeline(uint32_t device_addr, uint32_t prim_type);
  ID3D12PipelineState* GetOrCreatePso(const CompiledShader& vs, const CompiledShader* ps,
                                      const GuestVertexDecl* decl, uint32_t prim_type,
                                      const DXGI_FORMAT rt_formats[4], uint32_t num_rts,
                                      DXGI_FORMAT ds_format);
  void BindRenderTargetsAndViewport();
  void EnsureDefaultSamplers();
  void BindProgrammableVFetch(ID3D12GraphicsCommandList* cmd, const CompiledShader& vs,
                              const GuestVertexDecl* decl, uint32_t min_vtx_span,
                              D3D12_GPU_VIRTUAL_ADDRESS override_s0_gpu = 0,
                              uint32_t override_s0_bytes = 0, uint32_t override_s0_stride = 0);
  bool EnsureBlitPipeline();
  ID3D12PipelineState* GetBlitPso(DXGI_FORMAT rtv_format);
  void BlitSrvToTarget(DescriptorHandle src_srv, D3D12_CPU_DESCRIPTOR_HANDLE dst_rtv,
                       uint32_t dst_w, uint32_t dst_h, DXGI_FORMAT dst_format,
                       uint32_t dst_x = 0, uint32_t dst_y = 0,
                       float u0 = 0.0f, float v0 = 0.0f, float du = 1.0f, float dv = 1.0f,
                       bool use_point = false);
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
  uint64_t resolve_gen_counter_ = 0;
  GuestTexture* ResolveTextureAlias(GuestTexture* tex);
  std::unordered_map<uint32_t, GuestSurface> surfaces_;
  std::unordered_map<uint32_t, GuestVertexDecl> vertex_decls_;
  std::unordered_map<uint32_t, GuestShader> shaders_;
  std::unordered_map<uint32_t, GuestQuery> queries_;
  std::unordered_map<uint64_t, ComPtr<ID3D12PipelineState>> pso_cache_;

  struct CachedGpuBuffer {
    ComPtr<ID3D12Resource> resource;
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    uint32_t data_addr = 0;
    uint32_t capacity = 0;
    uint32_t hashed_src_bytes = 0;
    uint64_t content_hash = 0;
    uint64_t last_checked_frame = UINT64_MAX;
    uint64_t last_changed_frame = UINT64_MAX;
    bool is_dynamic = false;
    std::unordered_map<uint64_t, uint32_t> max_vtx_cache;
  };
  std::unordered_map<uint64_t, CachedGpuBuffer> static_ib_cache_;
  std::unordered_map<uint64_t, CachedGpuBuffer> static_vb_cache_;
  std::unordered_map<uint32_t, std::vector<uint64_t>> static_ib_keys_by_addr_;
  std::unordered_map<uint32_t, std::vector<uint64_t>> static_vb_keys_by_addr_;
  std::unordered_map<uint32_t, uint32_t> buffer_lock_counts_;
  void InvalidateBufferCaches(uint32_t data_addr, bool mark_dynamic);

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
  DescriptorHandle default_sampler_{};
  DescriptorHandle point_sampler_{};
  // Per-fetch-constant samplers (address modes + filters from CDevice texture fetch constants).
  std::unordered_map<uint32_t, DescriptorHandle> sampler_cache_;
  std::array<uint32_t, 20> last_sampler_key_{};
  std::array<uint32_t, 20> last_sampler_idx_{};
  std::array<bool, 20> last_sampler_valid_{};
  uint32_t GetFetchSamplerIndex(uint32_t fetch_slot);
  DescriptorHandle default_null_srv_{};
  DescriptorHandle default_null_srv_3d_{};
  DescriptorHandle default_null_srv_cube_{};
  ComPtr<ID3D12Resource> dummy_zero_vb_;
  D3D12_GPU_VIRTUAL_ADDRESS dummy_zero_vb_addr_ = 0;
  bool defaults_created_ = false;

  // Fullscreen blit pipeline for scaling guest front-buffer / RT0 / Resolve targets
  ComPtr<ID3D12RootSignature> blit_root_sig_;
  std::vector<uint8_t> blit_vs_dxil_;
  std::vector<uint8_t> blit_ps_dxil_;
  std::unordered_map<uint32_t, ComPtr<ID3D12PipelineState>> blit_psos_;
  bool blit_ready_ = false;

  // Per-frame constant-buffer deduplication cache (avoids redundant 8.5 KB uploads per draw)
  uint64_t cb_cache_frame_ = UINT64_MAX;
  std::array<uint8_t, 256 * 16> last_vs_cb_raw_{};
  std::array<uint8_t, 224 * 16> last_ps_cb_raw_{};
  std::array<uint32_t, 128> last_sh_cb_raw_{};
  D3D12_GPU_VIRTUAL_ADDRESS last_vs_cb_gpu_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_ps_cb_gpu_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_sh_cb_gpu_ = 0;
  uint64_t xenos_state_frame_ = UINT64_MAX;
  bool xenos_state_bound_ = false;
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
  float last_blend_factor_[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
  D3D12_GPU_VIRTUAL_ADDRESS last_bound_vs_cb_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_bound_ps_cb_ = 0;
  D3D12_GPU_VIRTUAL_ADDRESS last_bound_sh_cb_ = 0;

  struct TexSlotCache {
    uint32_t addr = 0;
    uint64_t frame = UINT64_MAX;
    uint64_t resolve_gen = UINT64_MAX;
    uint32_t pred_mask = 0;
    uint32_t tiling_count = 0;
    uint32_t srv_2d = 0;
    uint32_t srv_cube = 0;
    uint32_t bias_bits = 0;
  };
  std::array<TexSlotCache, 20> tex_slot_cache_{};
  const GuestShader* last_prepared_vs_ = nullptr;
  const GuestVertexDecl* last_prepared_decl_ = nullptr;

  struct FrameVFetchVb {
    D3D12_GPU_VIRTUAL_ADDRESS gpu_addr = 0;
    uint32_t bytes = 0;
    uint64_t sample_hash = 0;
  };
  uint64_t frame_vfetch_vb_frame_ = UINT64_MAX;
  std::unordered_map<uint64_t, FrameVFetchVb> frame_vfetch_vb_cache_;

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
};

}  // namespace crackdown2::renderer
