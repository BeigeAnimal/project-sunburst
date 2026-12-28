#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace crackdown2::renderer {

struct VFetchSlot {
  uint8_t usage = 0;        // D3DDECLUSAGE_*
  uint8_t usage_index = 0;  // 0..15
  uint8_t src_reg = 0;      // 0..63
  uint8_t src_swz = 0;      // 0=x, 1=y, 2=z, 3=w
  bool is_rounded = false;  // VertexFetchInstruction::isIndexRounded
};

struct Isg1Input {
  std::string name;
  uint32_t sem_idx = 0;
  uint32_t comp_type = 0;
};

struct VFetchIndexBound {
  uint8_t mode = 0;        // 0=unknown (full span), 1=literal float scale, 2=runtime g_C(reg).comp scale, 3=const-bounded frac(x)*a+b, 4=direct SV_VertexID (exact [first_vtx, vtx_span) range), 5=multi-ribbon ring buffer trunc((id+0.5)/g_C(r).w)*g_C(r).y+wrap(g_C(r).y)
  uint8_t const_comp = 0;  // 0=x, 1=y, 2=z, 3=w
  uint16_t const_reg = 0;  // 0..255
  float literal_scale = 1.0f;
  uint16_t bias_reg = 0;    // mode 3: additive bias g_C register
  uint8_t bias_comp = 0;    // mode 3: additive bias component (0..3)
  uint8_t bound_flags = 0;  // mode 3: bit0=scale is literal_scale, bit1=bias is literal_bias
  float literal_bias = 0.0f;
};

struct CompiledShader {
  uint64_t hash = 0;
  bool is_pixel = false;
  bool uses_programmable_vfetch = false;
  uint32_t max_const_bytes = 4096;  // 256-aligned bytes of b0/b1 actually read by this shader
  std::vector<VFetchSlot> vfetch_slots;
  std::vector<VFetchIndexBound> vfetch_bounds;
  std::vector<Isg1Input> isg1_inputs;
  std::vector<uint8_t> dxil;
  std::string main_sig;
  bool valid() const { return !dxil.empty(); }
};

// Runtime Xbox 360 Xenos -> HLSL -> DXIL shader translator backed by
// thirdparty/XenosRecomp (reblue-XenosRecomp) + DXC with an on-disk cache.
class ShaderCache {
 public:
  static ShaderCache& Instance();

  void Initialize(const std::filesystem::path& cache_dir);
  const std::filesystem::path& cache_dir() const { return cache_dir_; }
  void Shutdown();

  // Translates an Xbox 360 shader container (D3DVertexShader / D3DPixelShader bytecode)
  // to DXIL, using in-memory and on-disk cache (<cache_dir>/<hash>.dxil).
  std::shared_ptr<CompiledShader> GetOrCompileXenosShader(const uint8_t* shader_data,
                                                          uint32_t max_bytes,
                                                          bool is_pixel);

  // Compiles raw HLSL (used by D3D12ImmediateDrawer for ImGui overlays).
  std::vector<uint8_t> CompileHlsl(const std::string& hlsl_source, bool is_pixel);

  // Loads a previously cached DXIL blob by shader hash without invoking XenosRecomp/DXC.
  bool LoadCachedDxilByHash(uint64_t hash, bool is_pixel, std::vector<uint8_t>& out_dxil);

  // Scans Crackdown 2 shader packs (vfx_shaders.spk, RTWUberShader.bin, DLC .spk, XEX) for
  // uncached Xenos shaders. If any are missing from the on-disk DXIL cache, prompts the user
  // with an optional Yes/No button dialog and compiles them in parallel with a progress window.
  void RunStartupPrecompilePrompt(void* parent_hwnd,
                                  const std::filesystem::path& game_data_root,
                                  const std::filesystem::path& user_data_root,
                                  const uint8_t* xex_base = nullptr,
                                  uint32_t xex_size = 0);

 private:
  ShaderCache() = default;
  ~ShaderCache();

  void EnsureDxcInitialized();
  std::string BuildShaderCommonInclude() const;
  std::shared_ptr<CompiledShader> CompileXenosShaderImpl(const uint8_t* shader_data,
                                                         uint32_t max_bytes,
                                                         bool is_pixel,
                                                         void* external_dxc);

  std::mutex cache_mutex_;
  std::mutex dxc_mutex_;
  std::filesystem::path cache_dir_;
  std::string shader_common_include_;
  struct DxcState;
  std::unique_ptr<DxcState> dxc_;
  std::unordered_map<uint64_t, std::shared_ptr<CompiledShader>> cache_;
};

}  // namespace crackdown2::renderer
