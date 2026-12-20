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

struct CompiledShader {
  uint64_t hash = 0;
  bool is_pixel = false;
  bool uses_programmable_vfetch = false;
  uint32_t max_const_bytes = 4096;  // 256-aligned bytes of b0/b1 actually read by this shader
  std::vector<VFetchSlot> vfetch_slots;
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
