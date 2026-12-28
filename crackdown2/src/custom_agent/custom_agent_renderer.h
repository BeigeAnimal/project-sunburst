#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <wrl/client.h>

#include "custom_agent/cd2agent_bundle.h"
#include "renderer/d3d12_backend.h"

namespace crackdown2::custom_agent {

using Microsoft::WRL::ComPtr;
using crackdown2::renderer::DescriptorHandle;

struct CustomAgentDrawParams {
  uint32_t owner_obj = 0;
  uint32_t bundle_id = 0;
  uint32_t pass = 0;
  uint32_t armor_lv = 0;
  uint32_t tint_argb = 0xFFFFFFFFu;
  uint32_t num_rts = 1;
  DXGI_FORMAT rtv_formats[4] = {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN,
                                DXGI_FORMAT_UNKNOWN};
  DXGI_FORMAT dsv_format = DXGI_FORMAT_UNKNOWN;
  bool is_shadow_cast = false;
  bool z_enable = true;
  bool z_write = true;
  D3D12_COMPARISON_FUNC z_func = D3D12_COMPARISON_FUNC_LESS_EQUAL;
  float jitter_ndc_x = 0.0f;
  float jitter_ndc_y = 0.0f;
  float world[16]{};
  float view_proj[16]{};            // live Xenos VS c12..c15 (dot(row, worldPos))
  const float* bone_pal = nullptr;  // 54 * 12 floats (3x4 row-major skinning matrices)
  uint32_t bone_count = 0;
};

struct BendyParticle {
  float prev_anchor[3]{};
  float cur_tip[3]{};
  float vel[3]{};
  bool initialized = false;
};

class CustomAgentRenderer {
 public:
  static CustomAgentRenderer& Instance();

  // Returns true when local custom agent (or env override) is active.
  bool IsLocalEnabled() const;
  bool HasEnvOverride() const;
  std::string GetEnvOverridePath() const;
  // Sets the active local bundle path from CustomAgentRegistry (empty = VANILLA).
  void SetActiveBundlePath(const std::string& path);

  // Registers (or retrieves) a stable numeric ID for a bundle path (0 = invalid/empty).
  uint32_t GetOrLoadBundleId(const std::string& path, bool p2p_mode);
  uint32_t GetLocalBundleId();
  void Shutdown();

  // Guest-thread scoped draw interception state.
  void BeginGuestDraw(uint32_t owner_obj, uint32_t bundle_id, uint32_t pass, uint32_t armor_lv,
                      uint32_t tint_argb, const float world[16], const float bone_pal[54 * 12],
                      uint32_t bone_count);
  void EndGuestDraw();
  bool IsGuestDrawActive() const;
  bool ConsumeGuestDrawOnce(uint32_t& out_owner_obj, uint32_t& out_bundle_id, uint32_t& out_pass,
                            uint32_t& out_armor_lv, uint32_t& out_tint_argb, float out_world[16],
                            float out_bone_pal[54 * 12], uint32_t& out_bone_count);

  // Replay-worker (or direct-mode) D3D12 draw. Assumes RT/DSV/viewport/scissor are already bound.
  // Caller must invalidate NativeD3DDevice's cached xenos root signature / IA / PSO state afterward.
  bool DrawOnCommandList(ID3D12GraphicsCommandList* cmd, const CustomAgentDrawParams& params);

 private:
  CustomAgentRenderer() = default;

  struct GpuTexture {
    ComPtr<ID3D12Resource> resource;
    DescriptorHandle srv{};
  };

  struct GpuMeshStatic {
    ComPtr<ID3D12Resource> vb;
    ComPtr<ID3D12Resource> ib;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    D3D12_INDEX_BUFFER_VIEW ibv{};
    uint32_t vertex_count = 0;
    uint32_t index_count = 0;
    bool ready = false;
  };

  struct LoadedBundle {
    uint32_t id = 0;
    std::string path;
    bool p2p_mode = false;
    Cd2AgentBundle data;
    std::unordered_map<std::string, GpuTexture> gpu_textures;
    std::vector<GpuMeshStatic> gpu_meshes;
    bool gpu_ready = false;
    bool gpu_failed = false;
    uint32_t draw_log_count = 0;
    uint32_t shadow_log_count = 0;
  };

  struct AgentMorphMesh {
    ComPtr<ID3D12Resource> vb;
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    std::vector<Cd2Vertex> morphed_cpu;
    std::vector<float> current_weights;
    std::vector<float> target_weights;
    bool weights_dirty = false;
    bool vb_ready = false;
  };

  struct AgentInstance {
    std::vector<AgentMorphMesh> morph_meshes;
    std::vector<BendyParticle> bendy_particles;
    float bendy_pal_cache[kMaxExtraBones * 12]{};
    bool bendy_pal_valid = false;
    uint64_t bendy_frame_id = 0u;
    float bendy_sim_time = 0.0f;
    uint64_t last_bendy_us = 0;
    uint64_t last_draw_tick_ms = 0;
    uint32_t last_tier = ~0u;
  };

  struct PsoKey {
    DXGI_FORMAT rtv_fmts[4] = {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN,
                               DXGI_FORMAT_UNKNOWN};
    DXGI_FORMAT dsv_fmt = DXGI_FORMAT_UNKNOWN;
    uint32_t num_rts = 1;
    uint8_t alpha_mode = 0;
    uint8_t double_sided = 0;
    uint8_t z_enable = 1;
    uint8_t z_write = 1;
    uint8_t z_func = 0;
    uint8_t shadow = 0;
    uint8_t outline = 0;
    bool operator==(const PsoKey& o) const {
      return rtv_fmts[0] == o.rtv_fmts[0] && rtv_fmts[1] == o.rtv_fmts[1] &&
             rtv_fmts[2] == o.rtv_fmts[2] && rtv_fmts[3] == o.rtv_fmts[3] &&
             dsv_fmt == o.dsv_fmt && num_rts == o.num_rts &&
             alpha_mode == o.alpha_mode && double_sided == o.double_sided &&
             z_enable == o.z_enable && z_write == o.z_write && z_func == o.z_func &&
             shadow == o.shadow && outline == o.outline;
    }
  };
  struct PsoKeyHash {
    size_t operator()(const PsoKey& k) const {
      size_t h = static_cast<size_t>(k.rtv_fmts[0]) * 1315423911u;
      h ^= static_cast<size_t>(k.rtv_fmts[1]) + 0x9e3779b9u + (h << 6) + (h >> 2);
      h ^= static_cast<size_t>(k.rtv_fmts[2]) + 0x9e3779b9u + (h << 6) + (h >> 2);
      h ^= static_cast<size_t>(k.rtv_fmts[3]) + 0x9e3779b9u + (h << 6) + (h >> 2);
      h ^= static_cast<size_t>(k.dsv_fmt) + 0x9e3779b9u + (h << 6) + (h >> 2);
      h ^= static_cast<size_t>(k.num_rts | (k.alpha_mode << 4) | (k.double_sided << 7) |
                               (k.z_enable << 8) | (k.z_write << 9) | (k.z_func << 10) |
                               (k.shadow << 14) | (k.outline << 15)) +
           0x9e3779b9u + (h << 6) + (h >> 2);
      return h;
    }
  };

  bool EnsurePipelineResources(ID3D12GraphicsCommandList* cmd);
  ID3D12PipelineState* GetOrCreatePso(const PsoKey& key);
  bool CreateDefaultTexture(ID3D12GraphicsCommandList* cmd, const uint8_t rgba[4],
                            DXGI_FORMAT fmt, GpuTexture& out);
  bool UploadDdsTexture(ID3D12GraphicsCommandList* cmd, const DdsTextureData& tex,
                        GpuTexture& out);
  bool EnsureBundleGpuUploaded(ID3D12GraphicsCommandList* cmd, LoadedBundle& lb);
  bool EnsureMorphVbInitialized(ID3D12GraphicsCommandList* cmd, const Cd2MeshData& mesh,
                                AgentMorphMesh& mm);
  void UpdateMorphsForInstance(ID3D12GraphicsCommandList* cmd, const Cd2AgentBundle& bundle,
                               const Cd2MeshData& mesh, AgentMorphMesh& mm,
                               const std::vector<MorphWeightDef>& desired, float dt);

  mutable std::mutex mu_;
  std::string local_desired_path_;
  std::atomic<bool> local_enabled_{false};
  uint32_t next_bundle_id_ = 1u;
  std::unordered_map<std::string, uint32_t> path_to_id_;
  std::unordered_map<std::string, uint32_t> failed_paths_;
  std::unordered_map<uint32_t, std::unique_ptr<LoadedBundle>> bundles_;
  std::unordered_map<uint64_t, AgentInstance> instances_;

  bool gpu_init_ = false;
  ComPtr<ID3D12RootSignature> root_sig_;
  std::vector<uint8_t> vs_dxil_;
  std::vector<uint8_t> ps_dxil_;
  std::vector<uint8_t> vs_shadow_dxil_;
  std::unordered_map<PsoKey, ComPtr<ID3D12PipelineState>, PsoKeyHash> psos_;
  GpuTexture default_white_;
  GpuTexture default_black_;
  GpuTexture default_normal_;
};

}  // namespace crackdown2::custom_agent
