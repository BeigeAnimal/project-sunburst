// Crackdown 2 native D3D12 renderer hooks.
// All Xbox 360 D3D9x (d3d9ltcg.lib) guest functions are hooked using REX_HOOK
// from <rex/hook.h> without modifying RexGlue (sdk/).

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "cd2_log.h"

#include <rex/ppc/hook.h>

#include "host_tuning.h"
#include "renderer/d3d_device.h"

namespace crackdown2::renderer {

namespace {

// ---------------------------------------------------------------------------
// Device lifecycle
// ---------------------------------------------------------------------------

uint32_t Hook_Direct3D_CreateDevice(uint32_t adapter, uint32_t device_type,
                                    uint32_t focus_window, uint32_t behavior_flags,
                                    uint32_t present_params_addr, uint32_t pp_device_addr) {
  return NativeD3DDevice::Instance().CreateDevice(adapter, device_type, focus_window,
                                                  behavior_flags, present_params_addr,
                                                  pp_device_addr);
}

uint32_t Hook_D3DDevice_Release(uint32_t device_addr) {
  return NativeD3DDevice::Instance().ReleaseDevice(device_addr);
}

void Hook_D3DDevice_Swap(uint32_t device_addr, uint32_t front_buffer_addr,
                         uint32_t video_status_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  crackdown2::OnGuestFramePresent(dev.guest_base());
  dev.Swap(device_addr, front_buffer_addr, video_status_addr);
}

// ---------------------------------------------------------------------------
// Fences & synchronization
// ---------------------------------------------------------------------------

uint32_t Hook_D3DDevice_InsertFence(uint32_t device_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  return dev.InsertFence(device_addr);
}

void Hook_D3DDevice_BlockOnFence(uint32_t fence) {
  NativeD3DDevice::Instance().BlockOnFence(fence);
}

uint32_t Hook_D3DDevice_IsFencePending(uint32_t /*fence*/) {
  return 0;  // Synchronous D3D12 submission: fences are never pending
}

void Hook_CDevice_BlockWaitNoop() {}

uint32_t Hook_CDevice_SpinWaitTick(uint32_t /*wait_ctx_addr*/) {
  // Returning 0 tells all 6 d3d9ltcg GPU spin-wait loops to exit immediately.
  return 0;
}

void Hook_D3DDevice_InsertCallback(uint32_t /*device_addr*/, uint32_t /*flags*/,
                                   uint32_t /*callback_addr*/, uint32_t /*context*/) {}

uint32_t Hook_CDevice_EmitInsertCallback(uint32_t /*device_addr*/, uint32_t ring_ptr,
                                         uint32_t /*flags*/, uint32_t /*callback_addr*/,
                                         uint32_t /*context*/) {
  return ring_ptr ? ring_ptr : NativeD3DDevice::Instance().dummy_ring_addr();
}

void Hook_D3DResource_BlockUntilNotBusy(uint32_t res_addr) {
  NativeD3DDevice::Instance().BlockUntilNotBusy(res_addr);
}

void Hook_D3DDevice_SynchronizeToPresentationInterval(uint32_t device_addr) {
  NativeD3DDevice::Instance().SynchronizeToPresentationInterval(device_addr);
}

// ---------------------------------------------------------------------------
// Resource creation, refcounting & locking
// ---------------------------------------------------------------------------

uint32_t Hook_D3DResource_AddRef(uint32_t res_addr) {
  return NativeD3DDevice::Instance().ResourceAddRef(res_addr);
}

uint32_t Hook_D3DResource_Release(uint32_t res_addr) {
  return NativeD3DDevice::Instance().ResourceRelease(res_addr);
}

uint32_t Hook_D3DResource_Lock(uint32_t res_addr, uint32_t type, uint32_t offset,
                               uint32_t p_data, uint32_t size, uint32_t p_base_data,
                               uint32_t total_size, uint32_t flags) {
  return NativeD3DDevice::Instance().ResourceLock(res_addr, type, offset, p_data, size,
                                                  p_base_data, total_size, flags);
}

void Hook_D3DResource_Unlock(uint32_t res_addr) {
  NativeD3DDevice::Instance().ResourceUnlock(res_addr);
}

void Hook_D3DTexture_LockRect(uint32_t tex_addr, uint32_t level, uint32_t slice,
                              uint32_t flags, uint32_t p_out_bits, uint32_t p_out_row_pitch,
                              uint32_t p_out_slice_pitch, uint32_t p_out_offset) {
  NativeD3DDevice::Instance().TextureLockRect(tex_addr, level, slice, flags, p_out_bits,
                                              p_out_row_pitch, p_out_slice_pitch, p_out_offset);
}

uint32_t Hook_Direct3D_CreateVertexBuffer(uint32_t length, uint32_t usage) {
  return NativeD3DDevice::Instance().CreateVertexBuffer(length, usage);
}

uint32_t Hook_Direct3D_CreateIndexBuffer(uint32_t length, uint32_t usage, uint32_t format) {
  return NativeD3DDevice::Instance().CreateIndexBuffer(length, usage, format);
}

uint32_t Hook_Direct3D_CreateTexture(uint32_t width, uint32_t height, uint32_t depth,
                                     uint32_t levels, uint32_t usage, uint32_t format,
                                     uint32_t res_type) {
  return NativeD3DDevice::Instance().CreateTexture(width, height, depth, levels, usage,
                                                   format, res_type);
}

uint32_t Hook_Direct3D_CreateSurface(uint32_t width, uint32_t height, uint32_t format,
                                     uint32_t multisample, uint32_t params_addr) {
  return NativeD3DDevice::Instance().CreateSurface(width, height, format, multisample,
                                                   params_addr);
}

uint32_t Hook_Direct3D_CreateVertexDeclaration(uint32_t elements_addr) {
  return NativeD3DDevice::Instance().CreateVertexDeclaration(elements_addr);
}

uint32_t Hook_D3DVertexDeclaration_GetDeclaration(uint32_t decl_addr,
                                                  uint32_t out_elements_addr,
                                                  uint32_t p_num_elements_addr) {
  return NativeD3DDevice::Instance().GetVertexDeclaration(decl_addr, out_elements_addr,
                                                          p_num_elements_addr);
}

uint32_t Hook_Direct3D_CreateVertexShader(uint32_t func_addr) {
  return NativeD3DDevice::Instance().CreateVertexShader(func_addr);
}

uint32_t Hook_Direct3D_CreatePixelShader(uint32_t func_addr) {
  return NativeD3DDevice::Instance().CreatePixelShader(func_addr);
}

// ---------------------------------------------------------------------------
// Pipeline state binding
// ---------------------------------------------------------------------------

void Hook_D3DDevice_SetRenderTarget(uint32_t device_addr, uint32_t index,
                                    uint32_t surface_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetRenderTarget(device_addr, index, surface_addr);
}

void Hook_D3DDevice_SetDepthStencilSurface(uint32_t device_addr, uint32_t surface_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetDepthStencilSurface(device_addr, surface_addr);
}

void Hook_D3DDevice_SetViewport(uint32_t device_addr, uint32_t viewport_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetViewport(device_addr, viewport_addr);
}

void Hook_D3DDevice_SetViewportInternal(uint32_t device_addr, float x, float y, float w, float h,
                                        float min_z, float max_z) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetViewportFloat(device_addr, x, y, w, h, min_z, max_z);
}

void Hook_D3DDevice_SetScissorRect(uint32_t device_addr, uint32_t rect_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetScissorRect(device_addr, rect_addr);
}

void Hook_D3DDevice_SetStreamSource(uint32_t device_addr, uint32_t stream, uint32_t vb_addr,
                                    uint32_t offset_bytes, uint32_t stride) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetStreamSource(device_addr, stream, vb_addr, offset_bytes, stride);
}

void Hook_D3DDevice_SetIndices(uint32_t device_addr, uint32_t ib_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetIndices(device_addr, ib_addr);
}

void Hook_D3DDevice_SetTexture(uint32_t device_addr, uint32_t sampler, uint32_t tex_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetTexture(device_addr, sampler, tex_addr);
}

void Hook_D3DDevice_SetVertexDeclaration(uint32_t device_addr, uint32_t decl_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetVertexDeclaration(device_addr, decl_addr);
}

void Hook_D3DDevice_SetVertexShader(uint32_t device_addr, uint32_t shader_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetVertexShader(device_addr, shader_addr);
}

void Hook_D3DDevice_SetPixelShader(uint32_t device_addr, uint32_t shader_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetPixelShader(device_addr, shader_addr);
}

// ---------------------------------------------------------------------------
// Shader constants
// ---------------------------------------------------------------------------

void Hook_D3DDevice_SetVertexShaderConstantF(uint32_t device_addr, uint32_t start_reg,
                                             uint32_t data_addr, uint32_t count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetVertexShaderConstantF(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetPixelShaderConstantF(uint32_t device_addr, uint32_t start_reg,
                                            uint32_t data_addr, uint32_t count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetPixelShaderConstantF(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetVertexShaderConstantB(uint32_t device_addr, uint32_t start_reg,
                                             uint32_t data_addr, uint32_t count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetVertexShaderConstantB(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetPixelShaderConstantB(uint32_t device_addr, uint32_t start_reg,
                                            uint32_t data_addr, uint32_t count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetPixelShaderConstantB(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetVertexShaderConstantI(uint32_t device_addr, uint32_t start_reg,
                                             uint32_t data_addr, uint32_t count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetVertexShaderConstantI(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetPixelShaderConstantI(uint32_t device_addr, uint32_t start_reg,
                                            uint32_t data_addr, uint32_t count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.SetPixelShaderConstantI(device_addr, start_reg, data_addr, count);
}

// ---------------------------------------------------------------------------
// Clear, Draw, Resolve & Queries
// ---------------------------------------------------------------------------
// NOTE on PPC64 ABI vs rex::ppc::HostToGuestFunction:
// On Xbox 360 PPC64, each float argument passed in f1..f13 ALSO consumes one
// GPR/stack slot (e.g. Clear passes z in f1 and skips r8, putting stencil in r9).
// Dummy uint32_t pad args right after float params keep all following GPR/stack
// arguments aligned with the exact PPC64 ABI slots.

void Hook_D3DDevice_Clear(uint32_t device_addr, uint32_t count, uint32_t rects_addr,
                          uint32_t flags, uint32_t color, float z, uint32_t /*r8_pad*/,
                          uint32_t stencil) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.Clear(device_addr, count, rects_addr, flags, color, z, stencil);
}

void Hook_D3DDevice_ClearF(uint32_t device_addr, uint32_t flags, uint32_t rect_addr,
                           uint32_t color_addr, float z, uint32_t /*r7_pad*/, uint32_t stencil) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.ClearF(device_addr, flags, rect_addr, color_addr, z, stencil);
}

void Hook_D3DDevice_DrawVertices(uint32_t device_addr, uint32_t prim_type,
                                 uint32_t start_vertex, uint32_t vertex_count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.DrawVertices(device_addr, prim_type, start_vertex, vertex_count);
}

void Hook_D3DDevice_DrawIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                        int32_t base_vertex, uint32_t start_index,
                                        uint32_t index_count) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.DrawIndexedVertices(device_addr, prim_type, base_vertex, start_index, index_count);
}

uint32_t Hook_D3DDevice_BeginVertices(uint32_t device_addr, uint32_t prim_type,
                                      uint32_t vertex_count, uint32_t vertex_size) {
  return NativeD3DDevice::Instance().BeginVertices(device_addr, prim_type, vertex_count,
                                                   vertex_size);
}

uint32_t Hook_D3DDevice_BeginIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                             int32_t base_vertex, uint32_t num_vertices,
                                             uint32_t index_count, uint32_t index_format,
                                             uint32_t vertex_size, uint32_t pp_index_data,
                                             uint32_t pp_vertex_data) {
  return NativeD3DDevice::Instance().BeginIndexedVertices(
      device_addr, prim_type, base_vertex, num_vertices, index_count, index_format, vertex_size,
      pp_index_data, pp_vertex_data);
}

void Hook_D3DDevice_EndVertices(uint32_t device_addr) {
  NativeD3DDevice::Instance().EndVertices(device_addr);
}

void Hook_D3DDevice_DrawVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                   uint32_t vertex_count, uint32_t data_addr, uint32_t stride) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.DrawVerticesUP(device_addr, prim_type, vertex_count, data_addr, stride);
}

void Hook_D3DDevice_DrawIndexedVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                          uint32_t min_vertex, uint32_t num_vertices,
                                          uint32_t index_count, uint32_t index_data_addr,
                                          uint32_t index_format, uint32_t vertex_data_addr,
                                          uint32_t stride) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.DrawIndexedVerticesUP(device_addr, prim_type, min_vertex, num_vertices, index_count,
                            index_data_addr, index_format, vertex_data_addr, stride);
}

void Hook_D3DDevice_Resolve(uint32_t device_addr, uint32_t flags, uint32_t src_rect_addr,
                            uint32_t dest_tex_addr, uint32_t dest_point_addr,
                            uint32_t dest_level, uint32_t dest_slice,
                            uint32_t clear_color_addr, float clear_z, uint32_t /*stack0_pad*/,
                            uint32_t clear_stencil, uint32_t params_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.Resolve(device_addr, flags, src_rect_addr, dest_tex_addr, dest_point_addr, dest_level,
              dest_slice, clear_color_addr, clear_z, clear_stencil, params_addr);
}

uint32_t Hook_D3DDevice_CreateQuery(uint32_t device_addr, uint32_t type) {
  return NativeD3DDevice::Instance().CreateQuery(device_addr, type);
}

uint32_t Hook_D3DQuery_Release(uint32_t query_addr) {
  return NativeD3DDevice::Instance().QueryRelease(query_addr);
}

void Hook_D3DQuery_Issue(uint32_t query_addr, uint32_t flags) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.QueryIssue(query_addr, flags);
}

uint32_t Hook_D3DQuery_GetData(uint32_t query_addr, uint32_t data_addr) {
  // LTCG specialized sub_821EDE10 to 2 arguments (r3=query, r4=pData); r5/r6 are not passed!
  return NativeD3DDevice::Instance().QueryGetData(query_addr, data_addr, 4u, 0u);
}

void Hook_D3DDevice_BeginTiling(uint32_t device_addr, uint32_t flags, uint32_t count,
                                uint32_t tile_rects_addr, uint32_t clear_color_addr,
                                float clear_z, uint32_t /*r8_pad*/, uint32_t clear_stencil) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.BeginTiling(device_addr, flags, count, tile_rects_addr, clear_color_addr, clear_z,
                  clear_stencil);
}

void Hook_D3DDevice_EndTiling(uint32_t device_addr, uint32_t resolve_flags,
                              uint32_t resolve_rects_addr, uint32_t dest_tex_addr,
                              uint32_t clear_color_addr, float clear_z, uint32_t /*r8_pad*/,
                              uint32_t clear_stencil, uint32_t params_addr) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.pred_mask_ = 0;
  dev.tiling_count_ = 0;
  if (dest_tex_addr) {
    dev.Resolve(device_addr, resolve_flags, resolve_rects_addr, dest_tex_addr, 0, 0, 0,
                clear_color_addr, clear_z, clear_stencil, params_addr);
  }
}

void Hook_D3DDevice_SetPredication(uint32_t /*device_addr*/, uint32_t mask) {
  auto& dev = NativeD3DDevice::Instance();
  dev.FlushPendingBeginVertices();
  dev.pred_mask_ = mask;
}

uint32_t Hook_D3DDevice_SetShaderGPRAllocation(uint32_t /*device_addr*/, uint32_t /*flags*/,
                                               uint32_t /*vs_gprs*/, uint32_t /*ps_gprs*/) {
  return 0;  // D3D_OK (no Xenos GPR split on D3D12)
}

// Ring-buffer flush no-op: resets CDevice ring pointers back to start of dummy_ring so
// any inlined d3d9ltcg PM4 writes never overflow, null-deref, or spin forever.
uint32_t Hook_CDevice_FlushRingBuffer(uint32_t device_addr) {
  auto& dev = NativeD3DDevice::Instance();
  auto* base = dev.guest_base();
  const uint32_t ring = dev.dummy_ring_addr();
  if (device_addr && base && ring) {
    WriteBE32(base, device_addr + CDeviceOffset::kRingPtr, ring);
    WriteBE32(base, device_addr + CDeviceOffset::kRingWriteLimit, ring + 60 * 1024);
    WriteBE32(base, device_addr + CDeviceOffset::kRingLimit, ring + 60 * 1024);
    WriteBE32(base, device_addr + CDeviceOffset::kRingAltPtr, ring);
  }
  return ring;
}

void Hook_D3DDevice_RunCommandBuffer(uint32_t /*device_addr*/, uint32_t /*cmd_buf_addr*/) {
  // Command buffer playback is disabled via g_EnableCommandBuffers (0x8309CF0C = 0) so
  // 3D world geometry renders via Crackdown 2's direct D3D9 draw path.
}

// Guest globals used by Crackdown 2's hot mesh draw emitters and command-stream
// state appliers (sub_8224F1D8, sub_8266E3B8, sub_82B91B08, sub_8266F070, sub_8266F490).
namespace MeshEmitAddr {
constexpr uint32_t kDeviceHolder = 0x832BCBB8u;   // device ptr at +4 (0x832BCBBC)
constexpr uint32_t kMatMode = 0x832BD698u;
constexpr uint32_t kMatPtr = 0x832BD69Cu;
constexpr uint32_t kMatMeta0 = 0x832BD6A0u;
constexpr uint32_t kMatMeta1 = 0x832BD6A4u;
constexpr uint32_t kCurObj = 0x832BD6ACu;
constexpr uint32_t kPrevObjHdr = 0x832BD6B0u;
constexpr uint32_t kFlushDirtyFn = 0x832BD6B4u;   // void (*)(uint32_t dirty_mask)
constexpr uint32_t kVec4AllOne = 0x832BD6B8u;
constexpr uint32_t kVec3AllZero = 0x832BD6BCu;
constexpr uint32_t kVec4Val = 0x832BD6C0u;        // 16B (0x1000 / 0x2000)
constexpr uint32_t kVec3Val = 0x832BD6D0u;        // 12B (0x4000)
constexpr uint32_t kScalar8000 = 0x832BD6E0u;     // u32 (0x8000)
constexpr uint32_t kScalar20000 = 0x832BD6E4u;    // f32 (0x20000)
constexpr uint32_t kScalar40000 = 0x832BD6E8u;    // f32 (0x40000)
constexpr uint32_t kMaxB = 0x832BD6ECu;           // u8
constexpr uint32_t kVec3_10000 = 0x832BD6F0u;     // 12B (0x10000)
constexpr uint32_t kMask80000 = 0x832BD700u;
constexpr uint32_t kArr80000 = 0x832BD704u;       // 20B
constexpr uint32_t kSlotObjCount = 0x832BD718u;
constexpr uint32_t kSlotObjs = 0x832BD71Cu;       // 8x u32
constexpr uint32_t kCumMask = 0x832BD73Cu;
constexpr uint32_t kBuckets = 0x832BD740u;        // 5x { u32 count; u32 items[8]; } (stride 36)
constexpr uint32_t kDirtyMask = 0x832BD7F4u;
constexpr uint32_t kDirtyMask2 = 0x832BD7F8u;
constexpr uint32_t kDirty128 = 0x832BD800u;       // 128-byte dirty table cleared via dcbzl
constexpr uint32_t kParamTable = 0x832BD880u;
constexpr uint32_t kRsDirty = 0x832BE880u;        // 3x uint32_t render-state dirty masks
constexpr uint32_t kRsRestoreMask = 0x832BE88Cu;  // 3x uint32_t
constexpr uint32_t kSsDirty = 0x832BE898u;        // uint32_t sampler-state dirty mask[sampler]
constexpr uint32_t kSsRestoreMask = 0x832BE8E8u;  // 20x uint32_t
constexpr uint32_t kPrimType = 0x832BE93Cu;
constexpr uint32_t kCachedTex = 0x832BE940u;      // uint32_t cached texture ptr[sampler]
constexpr uint32_t kCachedDecl = 0x832BE990u;
constexpr uint32_t kCachedIb = 0x832BE994u;
constexpr uint32_t kCachedStreamCount = 0x832BE998u;
constexpr uint32_t kCullPredMode = 0x832BE99Cu;   // 0=draw, 1=draw if !flag, 2=draw if flag
constexpr uint32_t kCachedStreams = 0x832BE9A0u;  // { uint32_t vb; uint32_t offset; }[]
constexpr uint32_t kMatOut = 0x832BEA20u;         // 48B transposed matrix
constexpr uint32_t kLast91BD08 = 0x832BEB60u;
constexpr uint32_t kPrevRsDirty = 0x832BD534u;    // 3x u32
constexpr uint32_t kSavedDefTex = 0x832BD560u;    // 20x u32
constexpr uint32_t kPrevTexMask = 0x832BD5B0u;
constexpr uint32_t kPrevCumMask = 0x832BD5E8u;
constexpr uint32_t kPrevSsDirty = 0x832BD350u;    // 20x u32
constexpr uint32_t kRsRestoreVals = 0x832BD3A0u;  // u32[]
constexpr uint32_t kSsRestoreVals = 0x832BCD10u;  // 20 * 20 u32
constexpr uint32_t kParamCount = 0x832C1C10u;
constexpr uint32_t kSamplerFilterLut = 0x820087B0u;
constexpr uint32_t kLastCanDraw = 0x830806FCu;
constexpr uint32_t kDefFlag700 = 0x83080700u;
constexpr uint32_t kDefFlag704 = 0x83080704u;
constexpr uint32_t kDefMatFill = 0x83080738u;
constexpr uint32_t kDefMatSrc = 0x8308073Cu;
constexpr uint32_t kSavedTexCur = 0x83800D7Cu;
constexpr uint32_t kOrthoEps = 0x8211499Cu;       // float threshold in sub_82B8B6E0
constexpr uint32_t kCDevAlphaFlag = 12028u;       // sub_8291BD08: (val >> 31) & 1
constexpr uint32_t kCDevStreamPtrs = 12636u;      // cleared when unbinding null stream in sub_8266E3B8
constexpr uint32_t kCDevStreamFlags = 12704u;
}  // namespace MeshEmitAddr

inline bool EvalMeshDrawPredicate(uint8_t* base, uint32_t dev) {
  const uint32_t flag = (ReadBE32(base, dev + MeshEmitAddr::kCDevAlphaFlag) >> 31) & 1u;
  WriteBE32(base, MeshEmitAddr::kLast91BD08, flag);
  const uint32_t mode = ReadBE32(base, MeshEmitAddr::kCullPredMode);
  const bool can_draw = (mode == 0u) || (mode == 1u && flag == 0u) || (mode == 2u && flag != 0u);
  base[MeshEmitAddr::kLastCanDraw] = can_draw ? 1u : 0u;
  return can_draw;
}

inline void SetCachedTextureDirect(uint8_t* base, uint32_t dev, uint32_t sampler, uint32_t tex) {
  const uint32_t slot_addr = MeshEmitAddr::kCachedTex + sampler * 4u;
  const uint32_t prev = ReadBE32(base, slot_addr);
  if (prev == tex) return;
  if (prev == 0u) {
    WriteBE32(base, MeshEmitAddr::kDirtyMask,
              ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x02000000u);
  }
  WriteBE32(base, slot_addr, tex);
  NativeD3DDevice::Instance().SetTexture(dev, sampler, tex);
}

inline bool DeclPktsEqual(const uint8_t* base, uint32_t a, uint32_t b) {
  if (ReadBE32(base, a + 4u) != ReadBE32(base, b + 4u)) return false;
  const uint32_t count = base[a + 8u];
  if (count != base[b + 8u]) return false;
  if (base[a + 9u] != base[b + 9u]) return false;
  if (base[a + 10u] != base[b + 10u]) return false;
  if (count != 0u &&
      std::memcmp(base + a + 12u, base + b + 12u, static_cast<size_t>(count) * 12u) != 0) {
    return false;
  }
  return true;
}

inline uint32_t DiffMeshStreams(uint8_t* base, uint32_t dev, uint32_t cmd,
                                bool clear_guest_null_streams,
                                NativeD3DDevice::MeshStreamBind (&out_binds)[16]) {
  const uint32_t stream_count = ReadBE16(base, cmd + 2u);
  const uint32_t prev_count = ReadBE32(base, MeshEmitAddr::kCachedStreamCount);
  uint32_t bind_count = 0u;
  for (uint32_t i = 0u; i < stream_count; ++i) {
    const uint32_t vb = ReadBE32(base, cmd + 20u + i * 4u);
    const uint32_t slot_addr = MeshEmitAddr::kCachedStreams + i * 8u;
    const uint32_t cached_vb = ReadBE32(base, slot_addr);
    const uint32_t cached_off = ReadBE32(base, slot_addr + 4u);
    if (cached_vb != vb || cached_off != 0u) {
      WriteBE32(base, slot_addr, vb);
      WriteBE32(base, slot_addr + 4u, 0u);
      const uint32_t stride = vb ? ReadBE16(base, vb + 32u) : 0u;
      if (clear_guest_null_streams && !vb) {
        WriteBE32(base, dev + MeshEmitAddr::kCDevStreamPtrs + i * 4u, 0u);
        base[dev + MeshEmitAddr::kCDevStreamFlags + i] = 0u;
      }
      if (i < 16u && bind_count < 16u) {
        out_binds[bind_count++] = {i, vb, stride};
      }
    }
  }
  for (uint32_t i = stream_count; i < prev_count; ++i) {
    const uint32_t slot_addr = MeshEmitAddr::kCachedStreams + i * 8u;
    if (ReadBE32(base, slot_addr) != 0u) {
      WriteBE32(base, slot_addr, 0u);
      WriteBE32(base, slot_addr + 4u, 0u);
      if (clear_guest_null_streams) {
        WriteBE32(base, dev + MeshEmitAddr::kCDevStreamPtrs + i * 4u, 0u);
        base[dev + MeshEmitAddr::kCDevStreamFlags + i] = 0u;
      }
      if (i < 16u && bind_count < 16u) {
        out_binds[bind_count++] = {i, 0u, 0u};
      }
    }
  }
  WriteBE32(base, MeshEmitAddr::kCachedStreamCount, stream_count);
  return bind_count;
}

inline void OrBE64(uint8_t* base, uint32_t addr, uint64_t bits) {
  uint64_t raw = 0ull;
  std::memcpy(&raw, base + addr, 8);
  raw |= std::byteswap(bits);
  std::memcpy(base + addr, &raw, 8);
}

inline void ApplySamplerFilterSetter(uint8_t* base, uint32_t dev, uint32_t sampler, uint32_t val,
                                     bool is_mag) {
  const uint32_t entry = dev + (sampler + 48u) * 24u;
  uint32_t dw3 = ReadBE32(base, entry + 12u);
  uint32_t dw4 = ReadBE32(base, entry + 16u);
  const uint8_t b0 = base[dev + sampler + 12100u];
  const uint32_t lut =
      ReadBE32(base, MeshEmitAddr::kSamplerFilterLut + static_cast<uint32_t>(b0) * 4u);
  const uint32_t q = val >> 2;
  const uint32_t d4_bit = is_mag ? 11u : 10u;
  const uint32_t d3_shift = is_mag ? 21u : 19u;
  const uint32_t d3_lo_mask = is_mag ? 0x00600000u : 0x00180000u;
  const uint32_t lut_shift = is_mag ? 4u : 6u;
  const uint32_t other_bit = (dw4 >> d4_bit) & 1u;
  dw4 = (dw4 & ~(1u << d4_bit)) | ((q & 1u) << d4_bit);
  const uint32_t cond_mask = (other_bit | q) - 1u;
  const uint32_t f = ((lut & ~cond_mask) << lut_shift) | q | val;
  const uint32_t f_sh = f << d3_shift;
  dw3 = (dw3 & ~(d3_lo_mask | 0x0E000000u)) | (f_sh & d3_lo_mask) | (f_sh & 0x0E000000u);
  WriteBE32(base, entry + 12u, dw3);
  const uint8_t aniso = base[dev + sampler + 12178u];
  const uint32_t a_mask = (static_cast<uint32_t>(aniso) >> 2) - 1u;
  const uint32_t f_bits = ((dw3 >> 19) & 1u) | ((dw3 >> 20) & 0xFFEu);
  const uint32_t aniso_out = (f_bits & a_mask) + (static_cast<uint32_t>(aniso) & ~a_mask);
  dw4 = (dw4 & 0xFFFFFFFCu) | (aniso_out & 3u);
  WriteBE32(base, entry + 16u, dw4);
  const uint32_t sh = sampler + 32u;
  const uint64_t dirty_bit = (sh & 0x40u) ? 0ull : (0x8000000000000000ull >> (sh & 0x7Fu));
  OrBE64(base, dev + 24u, dirty_bit);
}

inline void InvokeRenderStateSetter(PPCContext& ctx, uint8_t* base, uint32_t dev, uint32_t fn,
                                    uint32_t val) {
  switch (fn) {
    case 0x8291C248u: {  // ZWRITEENABLE
      uint32_t dw = ReadBE32(base, dev + 10548u);
      dw = (dw & ~4u) | ((val & 1u) << 2);
      WriteBE32(base, dev + 10548u, dw);
      OrBE64(base, dev + 16u, 0x800ull);
      return;
    }
    case 0x8291C208u: {  // ZENABLE
      WriteBE32(base, dev + 12052u, val);
      const uint32_t ds = ReadBE32(base, dev + 12632u);
      uint32_t dw = ReadBE32(base, dev + 10548u);
      dw = (dw & ~2u) | (ds ? ((val & 1u) << 1) : 0u);
      WriteBE32(base, dev + 10548u, dw);
      OrBE64(base, dev + 16u, 0x20800ull);
      return;
    }
    case 0x8291BC88u: {  // ALPHABLENDENABLE (preserves val == 0 override quirk)
      const uint32_t en = (ReadBE32(base, dev + 12028u) & 0x7FFFFFFFu) | ((val & 1u) << 31);
      WriteBE32(base, dev + 12028u, en);
      uint32_t bc = ReadBE32(base, dev + 12024u);
      if (!(en & 0x40000000u)) {
        bc = (bc & 0xFFFFu) | ((((bc & 0x1010u) << 12) | (bc << 16)) & 0xEFEF0000u);
      }
      if (val == 0u) bc = 0x00010001u;
      WriteBE32(base, dev + 10588u, bc);
      WriteBE32(base, dev + 10552u, bc);
      WriteBE32(base, dev + 10584u, bc);
      WriteBE32(base, dev + 10592u, bc);
      OrBE64(base, dev + 16u, 0x407ull);
      return;
    }
    case 0x822F5278u: {  // ZFUNC
      uint32_t dw = ReadBE32(base, dev + 10548u);
      dw = (dw & ~0x70u) | ((val & 7u) << 4);
      WriteBE32(base, dev + 10548u, dw);
      OrBE64(base, dev + 16u, 0x20800ull);
      return;
    }
    case 0x8291C510u: {  // COLORWRITEENABLE
      WriteBE32(base, dev + 12036u, val);
      const uint32_t rt0 = ReadBE32(base, dev + 12616u);
      uint32_t cm = ReadBE32(base, dev + 10460u);
      cm = (cm & ~0xFu) | (rt0 ? (val & 0xFu) : 0u);
      WriteBE32(base, dev + 10460u, cm);
      OrBE64(base, dev + 16u, 1ull << 37);
      return;
    }
    default:
      ctx.r3.u64 = dev;
      ctx.r4.u64 = val;
      ctx.ctr.u64 = fn;
      REX_CALL_INDIRECT_FUNC(fn);
      return;
  }
}

inline void InvokeSamplerStateSetter(PPCContext& ctx, uint8_t* base, uint32_t dev, uint32_t fn,
                                     uint32_t sampler, uint32_t val) {
  switch (fn) {
    case 0x8238A998u:  // MINFILTER
      ApplySamplerFilterSetter(base, dev, sampler, val, false);
      return;
    case 0x822A88E0u:  // MAGFILTER
      ApplySamplerFilterSetter(base, dev, sampler, val, true);
      return;
    default:
      ctx.r3.u64 = dev;
      ctx.r4.u64 = sampler;
      ctx.r5.u64 = val;
      ctx.ctr.u64 = fn;
      REX_CALL_INDIRECT_FUNC(fn);
      return;
  }
}

inline void RebuildSlotBuckets(uint8_t* base) {
  WriteBE32(base, MeshEmitAddr::kSlotObjCount, 0u);
  for (uint32_t b = 0u; b < 5u; ++b) {
    WriteBE32(base, MeshEmitAddr::kBuckets + b * 36u, 0u);
  }
  uint32_t total = 0u;
  for (uint32_t i = 0u; i < 8u; ++i) {
    const uint32_t obj = ReadBE32(base, MeshEmitAddr::kSlotObjs + i * 4u);
    if (!obj) continue;
    const uint32_t kind = ReadBE32(base, obj);
    if (kind <= 4u) {
      const uint32_t b_addr = MeshEmitAddr::kBuckets + kind * 36u;
      const uint32_t cnt = ReadBE32(base, b_addr);
      WriteBE32(base, b_addr + 4u + cnt * 4u, obj);
      WriteBE32(base, b_addr, cnt + 1u);
    }
    ++total;
  }
  WriteBE32(base, MeshEmitAddr::kSlotObjCount, total);
}

inline uint32_t RunSub82B91DB0(uint8_t* base, uint32_t pkt) {
  const uint32_t hdr = ReadBE32(base, pkt);
  uint32_t mask = hdr & 0xFFFFFu;
  uint32_t cur = pkt + 32u;
  WriteBE32(base, MeshEmitAddr::kDirtyMask,
            ReadBE32(base, MeshEmitAddr::kDirtyMask) | (hdr & 0x000FD7FFu));
  if (mask & 0x400u) {
    const uint32_t mode = (hdr >> 28) & 0xFu;
    WriteBE32(base, MeshEmitAddr::kMatMode, mode);
    uint32_t mat_ptr = 0u;
    if (mask & 0x800u) {
      mat_ptr = ReadBE32(base, cur);
      cur += 4u;
    } else {
      mat_ptr = cur;
      cur += 64u;
    }
    WriteBE32(base, MeshEmitAddr::kMatPtr, mat_ptr);
    if (mode == 4u) {
      const uint32_t fill = ReadBE32(base, MeshEmitAddr::kDefMatFill);
      const uint32_t src = ReadBE32(base, MeshEmitAddr::kDefMatSrc) & ~0xFu;
      WriteBE32(base, MeshEmitAddr::kMatMeta0, fill);
      WriteBE32(base, MeshEmitAddr::kMatMeta1, fill);
      std::memcpy(base + MeshEmitAddr::kMatOut, base + src, 48);
    } else {
      const uint32_t src = mat_ptr & ~0xFu;
      WriteBE32(base, MeshEmitAddr::kMatMeta0, 0u);
      WriteBE32(base, MeshEmitAddr::kMatMeta1, 0u);
      for (uint32_t c = 0u; c < 3u; ++c) {
        for (uint32_t r = 0u; r < 4u; ++r) {
          std::memcpy(base + MeshEmitAddr::kMatOut + c * 16u + r * 4u,
                      base + src + r * 16u + c * 4u, 4);
        }
      }
    }
    WriteBE32(base, MeshEmitAddr::kDirtyMask, ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x400u);
    mask &= ~0xC00u;
    if (!mask) return cur;
  }
  if (mask & 0x200u) {
    uint32_t p = cur;
    cur = p + 8u;
    for (;;) {
      const uint32_t idx = ReadBE16(base, p);
      const uint32_t skip = ReadBE16(base, p + 2u);
      const uint32_t word_addr = MeshEmitAddr::kDirty128 + ((idx >> 5) * 4u);
      WriteBE32(base, word_addr, ReadBE32(base, word_addr) | (1u << (idx & 31u)));
      if (skip != 0u) {
        const uint32_t val = cur + ReadBE16(base, p + 4u);
        WriteBE32(base, MeshEmitAddr::kParamTable + idx * 4u, val);
        p = val + skip;
      } else {
        WriteBE32(base, MeshEmitAddr::kParamTable + idx * 4u, ReadBE32(base, cur));
        p = cur + 4u;
      }
      const uint32_t next_idx = ReadBE16(base, p);
      cur = p + 8u;
      if (next_idx == 0u) break;
    }
    mask &= ~0x200u;
    if (!mask) return cur;
  }
  if (mask & 0x1000u) {
    uint32_t src = 0u;
    if (mask & 0x2000u) {
      src = ReadBE32(base, cur);
      cur += 4u;
    } else {
      src = cur;
      cur += 16u;
    }
    std::memcpy(base + MeshEmitAddr::kVec4Val, base + src, 16);
    const bool all_one = (ReadBE32(base, src) == 0x3F800000u) &&
                         (ReadBE32(base, src + 4u) == 0x3F800000u) &&
                         (ReadBE32(base, src + 8u) == 0x3F800000u) &&
                         (ReadBE32(base, src + 12u) == 0x3F800000u);
    WriteBE32(base, MeshEmitAddr::kVec4AllOne, all_one ? 1u : 0u);
    mask &= ~0x3000u;
    if (!mask) return cur;
  }
  if (mask & 0x100u) {
    const uint32_t obj = ReadBE32(base, pkt + 8u);
    const uint32_t prev = ReadBE32(base, MeshEmitAddr::kCurObj);
    WriteBE32(base, MeshEmitAddr::kDirtyMask, ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x100u);
    WriteBE32(base, MeshEmitAddr::kPrevObjHdr, ReadBE32(base, prev));
    std::memset(base + MeshEmitAddr::kDirty128, 0, 128);
    const uint32_t words = (ReadBE32(base, MeshEmitAddr::kParamCount) + 31u) >> 5;
    for (uint32_t i = 0u; i < words; ++i) {
      WriteBE32(base, MeshEmitAddr::kDirty128 + i * 4u, 0xFFFFFFFFu);
    }
    WriteBE32(base, MeshEmitAddr::kCurObj, obj);
    WriteBE32(base, MeshEmitAddr::kDefFlag704, 0xFFFFFFFFu);
    WriteBE32(base, MeshEmitAddr::kDefFlag700, 0xFFFFFFFFu);
    WriteBE32(base, MeshEmitAddr::kFlushDirtyFn, ReadBE32(base, obj + 16u));
    mask &= ~0x100u;
    if (!mask) return cur;
  }
  if (mask & 0x4000u) {
    std::memcpy(base + MeshEmitAddr::kVec3Val, base + cur, 12);
    const bool all_zero = (std::bit_cast<float>(ReadBE32(base, cur)) == 0.0f) &&
                          (std::bit_cast<float>(ReadBE32(base, cur + 4u)) == 0.0f) &&
                          (std::bit_cast<float>(ReadBE32(base, cur + 8u)) == 0.0f);
    WriteBE32(base, MeshEmitAddr::kVec3AllZero, all_zero ? 1u : 0u);
    cur += 16u;
    mask &= ~0x4000u;
    if (!mask) return cur;
  }
  if (mask & 0x78000u) {
    if (mask & 0x8000u) {
      std::memcpy(base + MeshEmitAddr::kScalar8000, base + cur, 4);
      cur += 4u;
    }
    if (mask & 0x10000u) {
      std::memcpy(base + MeshEmitAddr::kVec3_10000, base + cur, 12);
      cur += 16u;
    }
    if (mask & 0x20000u) {
      std::memcpy(base + MeshEmitAddr::kScalar20000, base + cur, 4);
      cur += 4u;
    }
    if (mask & 0x40000u) {
      std::memcpy(base + MeshEmitAddr::kScalar40000, base + cur, 4);
      cur += 4u;
    }
    mask &= ~0x78000u;
    if (!mask) return cur;
  }
  if (mask & 0x80000u) {
    std::memcpy(base + MeshEmitAddr::kArr80000, base + cur, 20);
    cur += 20u;
    const uint32_t old_mask = ReadBE32(base, MeshEmitAddr::kMask80000);
    uint32_t new_mask = 0u;
    uint8_t max_b = 0u;
    for (uint32_t i = 0u; i < 20u; ++i) {
      const uint8_t b = base[MeshEmitAddr::kArr80000 + i];
      if (b) {
        if (b > max_b) max_b = b;
        if (static_cast<uint32_t>(b) + 5u < 32u) new_mask |= (1u << (b + 5u));
      }
    }
    WriteBE32(base, MeshEmitAddr::kMask80000, new_mask);
    base[MeshEmitAddr::kMaxB] = max_b;
    if (old_mask != new_mask) {
      WriteBE32(base, MeshEmitAddr::kDirtyMask,
                ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x00100000u);
    }
    mask &= ~0x80000u;
    if (!mask) return cur;
  }
  if (uint32_t m = mask & 0xFFu) {
    WriteBE32(base, MeshEmitAddr::kDirtyMask, ReadBE32(base, MeshEmitAddr::kDirtyMask) | m);
    for (uint32_t i = 0u; m != 0u; m >>= 1u, ++i) {
      if (m & 1u) {
        WriteBE32(base, MeshEmitAddr::kSlotObjs + i * 4u, ReadBE32(base, cur));
        cur += 4u;
      }
    }
    RebuildSlotBuckets(base);
  }
  return cur;
}

inline uint32_t RunSub82B91FB8(PPCContext& ctx, uint8_t* base, uint32_t pkt) {
  WriteBE32(base, MeshEmitAddr::kPrimType, ReadBE32(base, pkt + 20u));
  uint32_t cur = pkt + 32u;
  if (ReadBE32(base, pkt) & 0xFFFFFu) {
    cur = RunSub82B91DB0(base, pkt);
  }
  uint32_t tex_mask = ReadBE32(base, pkt + 12u);
  if (tex_mask != 0u) {
    auto& d3d = NativeD3DDevice::Instance();
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    for (uint32_t sampler = 0u; tex_mask != 0u; tex_mask >>= 1u, ++sampler) {
      if (tex_mask & 1u) {
        const uint32_t tex = ReadBE32(base, cur);
        cur += 4u;
        const uint32_t slot_addr = MeshEmitAddr::kCachedTex + sampler * 4u;
        if (ReadBE32(base, slot_addr) == 0u) {
          WriteBE32(base, MeshEmitAddr::kDirtyMask,
                    ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x02000000u);
        }
        WriteBE32(base, slot_addr, tex);
        d3d.FlushPendingBeginVertices();
        d3d.SetTexture(dev, sampler, tex);
      }
    }
  }
  if (ReadBE32(base, pkt) & 0x400000u) {
    cur += 12u;
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    uint32_t id = ReadBE32(base, cur);
    while (id < 404u) {
      const uint32_t fn = ReadBE32(base, dev + id + 64u);
      const uint32_t val = ReadBE32(base, cur + 4u);
      cur += 8u;
      InvokeRenderStateSetter(ctx, base, dev, fn, val);
      id = ReadBE32(base, cur);
    }
    cur += 4u;
  }
  if (ReadBE32(base, pkt) & 0x800000u) {
    uint32_t ss_mask = ReadBE32(base, cur);
    cur += 4u;
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    for (uint32_t sampler = 0u; ss_mask != 0u; ss_mask >>= 1u, ++sampler) {
      if (!(ss_mask & 1u)) continue;
      cur += 4u;
      uint32_t id = ReadBE32(base, cur);
      while (id < 80u) {
        const uint32_t fn = ReadBE32(base, dev + id + 468u);
        const uint32_t val = ReadBE32(base, cur + 4u);
        cur += 8u;
        InvokeSamplerStateSetter(ctx, base, dev, fn, sampler, val);
        id = ReadBE32(base, cur);
      }
      cur += 4u;
    }
  }
  if (ReadBE32(base, pkt) & 0x100000u) {
    WriteBE32(base, MeshEmitAddr::kCachedDecl, cur);
    WriteBE32(base, MeshEmitAddr::kDirtyMask,
              ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x00100000u);
    auto& d3d = NativeD3DDevice::Instance();
    d3d.FlushPendingBeginVertices();
    d3d.SetVertexDeclaration(ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u), ReadBE32(base, cur));
    cur += (static_cast<uint32_t>(base[cur + 8u]) + 1u) * 12u;
  }
  return cur;
}

inline uint32_t RunSub8266EF18(PPCContext& ctx, uint8_t* base, uint32_t cur, uint32_t flags) {
  const bool apply_all = (flags & 0x40000000u) != 0u;
  if (apply_all) {
    WriteBE32(base, MeshEmitAddr::kRsDirty,
              ReadBE32(base, MeshEmitAddr::kRsDirty) | ReadBE32(base, cur));
    WriteBE32(base, MeshEmitAddr::kRsDirty + 4u,
              ReadBE32(base, MeshEmitAddr::kRsDirty + 4u) | ReadBE32(base, cur + 4u));
    WriteBE32(base, MeshEmitAddr::kRsDirty + 8u,
              ReadBE32(base, MeshEmitAddr::kRsDirty + 8u) | ReadBE32(base, cur + 8u));
  } else {
    WriteBE32(base, MeshEmitAddr::kRsDirty + 8u,
              ReadBE32(base, MeshEmitAddr::kRsDirty + 8u) | (ReadBE32(base, cur + 8u) & 0x180000u));
  }
  cur += 12u;
  const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
  uint32_t id = ReadBE32(base, cur);
  while (id < 404u) {
    const uint32_t val = ReadBE32(base, cur + 4u);
    cur += 8u;
    if (apply_all) {
      InvokeRenderStateSetter(ctx, base, dev, ReadBE32(base, dev + id + 64u), val);
    } else if (id == 328u) {
      uint32_t dw = ReadBE32(base, dev + 10568u);
      dw = (dw & ~0x200000u) | ((val & 1u) << 21);
      WriteBE32(base, dev + 10568u, dw);
      OrBE64(base, dev + 16u, 64ull);
    } else if (id == 332u) {
      WriteBE32(base, dev + 10456u, val);
      OrBE64(base, dev + 16u, 1ull << 38);
    }
    id = ReadBE32(base, cur);
  }
  if (!(flags & 0x40u)) {
    InvokeRenderStateSetter(ctx, base, dev, 0x8291BC88u, 0u);
  }
  if (!(flags & 0x80u)) {
    InvokeRenderStateSetter(ctx, base, dev, 0x8291BC88u, 1u);
    ctx.r3.u64 = dev;
    ctx.r4.u64 = 6u;
    sub_8291BD98(ctx, base);
    ctx.r3.u64 = dev;
    ctx.r4.u64 = 7u;
    sub_8291BE28(ctx, base);
  }
  return cur + 4u;
}

inline void RunSub82B89AF8(PPCContext& ctx, uint8_t* base) {
  const uint32_t cur_d2 = ReadBE32(base, MeshEmitAddr::kDirtyMask2);
  const uint32_t cur_cum = ReadBE32(base, MeshEmitAddr::kCumMask) & 0x000FD7FFu;
  const uint32_t restore_tex = ReadBE32(base, MeshEmitAddr::kPrevTexMask) & ~cur_d2;
  const uint32_t restore_cum = ReadBE32(base, MeshEmitAddr::kPrevCumMask) & ~cur_cum;
  WriteBE32(base, MeshEmitAddr::kDirtyMask2, 0u);
  WriteBE32(base, MeshEmitAddr::kPrevTexMask, cur_d2);
  WriteBE32(base, MeshEmitAddr::kPrevCumMask, cur_cum);
  WriteBE32(base, MeshEmitAddr::kCumMask, 0u);

  uint32_t rs_any = 0u;
  for (uint32_t i = 0u; i < 12u; i += 4u) {
    const uint32_t cur_rs = ReadBE32(base, MeshEmitAddr::kRsDirty + i);
    const uint32_t prev_rs = ReadBE32(base, MeshEmitAddr::kPrevRsDirty + i);
    WriteBE32(base, MeshEmitAddr::kRsDirty + i, 0u);
    const uint32_t diff = prev_rs & ~cur_rs;
    WriteBE32(base, MeshEmitAddr::kRsRestoreMask + i, diff);
    rs_any |= diff;
    WriteBE32(base, MeshEmitAddr::kPrevRsDirty + i, cur_rs);
  }

  uint32_t ss_any = 0u;
  for (uint32_t off = 0u; off < 80u; off += 4u) {
    if (ReadBE32(base, MeshEmitAddr::kCachedTex + off) != 0u) {
      const uint32_t cur_ss = ReadBE32(base, MeshEmitAddr::kSsDirty + off);
      const uint32_t prev_ss = ReadBE32(base, MeshEmitAddr::kPrevSsDirty + off);
      const uint32_t diff = prev_ss & ~cur_ss;
      WriteBE32(base, MeshEmitAddr::kSsRestoreMask + off, diff);
      ss_any |= diff;
      WriteBE32(base, MeshEmitAddr::kPrevSsDirty + off, cur_ss);
    } else {
      WriteBE32(base, MeshEmitAddr::kSsRestoreMask + off, 0u);
    }
    WriteBE32(base, MeshEmitAddr::kSsDirty + off, 0u);
  }

  if (restore_cum != 0u) {
    ctx.r3.u64 = restore_cum;
    sub_821ED418(ctx, base);
  }
  const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
  if (restore_tex != 0u) {
    auto& d3d = NativeD3DDevice::Instance();
    uint32_t tm = restore_tex;
    for (uint32_t sampler = 0u; tm != 0u; tm >>= 1u, ++sampler) {
      if (tm & 1u) {
        const uint32_t tex = ReadBE32(base, MeshEmitAddr::kSavedDefTex + sampler * 4u);
        const uint32_t slot_addr = MeshEmitAddr::kCachedTex + sampler * 4u;
        const uint32_t prev = ReadBE32(base, slot_addr);
        if (prev != tex) {
          if (prev == 0u) {
            WriteBE32(base, MeshEmitAddr::kDirtyMask,
                      ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x02000000u);
          }
          WriteBE32(base, slot_addr, tex);
          d3d.FlushPendingBeginVertices();
          d3d.SetTexture(dev, sampler, tex);
        }
      }
    }
  }
  if (rs_any != 0u) {
    for (uint32_t w = 0u; w < 3u; ++w) {
      uint32_t mask = ReadBE32(base, MeshEmitAddr::kRsRestoreMask + w * 4u);
      while (mask != 0u) {
        const uint32_t local_bit = 31u - static_cast<uint32_t>(__builtin_clz(mask));
        mask ^= (1u << local_bit);
        const uint32_t bit = w * 32u + local_bit;
        InvokeRenderStateSetter(ctx, base, dev, ReadBE32(base, dev + bit * 4u + 64u),
                                ReadBE32(base, MeshEmitAddr::kRsRestoreVals + bit * 4u));
      }
    }
  }
  if (ss_any != 0u) {
    for (uint32_t sampler = 0u; sampler < 20u; ++sampler) {
      uint32_t mask = ReadBE32(base, MeshEmitAddr::kSsRestoreMask + sampler * 4u);
      while (mask != 0u) {
        const uint32_t local_bit = 31u - static_cast<uint32_t>(__builtin_clz(mask));
        mask ^= (1u << local_bit);
        InvokeSamplerStateSetter(
            ctx, base, dev, ReadBE32(base, dev + local_bit * 4u + 468u), sampler,
            ReadBE32(base, MeshEmitAddr::kSsRestoreVals + sampler * 80u + local_bit * 4u));
      }
    }
  }
}

inline void RunSub8224F1D8(PPCContext& ctx, uint8_t* base, uint32_t cmd) {
  const uint32_t flush_fn = ReadBE32(base, MeshEmitAddr::kFlushDirtyFn);
  if (flush_fn) {
    ctx.r3.u64 = ReadBE32(base, MeshEmitAddr::kDirtyMask);
    ctx.ctr.u64 = flush_fn;
    REX_CALL_INDIRECT_FUNC(flush_fn);
  }
  const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
  NativeD3DDevice::MeshStreamBind binds[16];
  const uint32_t bind_count = DiffMeshStreams(base, dev, cmd, false, binds);
  WriteBE32(base, MeshEmitAddr::kDirtyMask, 0u);
  std::memset(base + MeshEmitAddr::kDirty128, 0, 128);
  const bool can_draw = EvalMeshDrawPredicate(base, dev);
  const uint32_t ib = ReadBE32(base, cmd + 16u);
  if (ib) {
    const bool update_ib = (ReadBE32(base, MeshEmitAddr::kCachedIb) != ib);
    if (update_ib) WriteBE32(base, MeshEmitAddr::kCachedIb, ib);
    if (update_ib || can_draw || bind_count != 0u) {
      NativeD3DDevice::Instance().SubmitMeshDrawFast(
          dev, binds, bind_count, update_ib, ib, can_draw,
          ReadBE32(base, MeshEmitAddr::kPrimType),
          ReadBE32(base, cmd + 8u), ReadBE32(base, cmd + 12u), 0u);
    }
  } else if (can_draw || bind_count != 0u) {
    NativeD3DDevice::Instance().SubmitMeshDrawFast(
        dev, binds, bind_count, false, 0u, can_draw,
        ReadBE32(base, MeshEmitAddr::kPrimType),
        0u, 0u, ReadBE32(base, cmd + 4u));
  }
}

inline uint32_t RunSub82B91B08(PPCContext& ctx, uint8_t* base, uint32_t pkt) {
  WriteBE32(base, MeshEmitAddr::kPrimType, ReadBE32(base, pkt + 20u));
  uint32_t cur = pkt + 32u;
  if (ReadBE32(base, pkt) & 0xFFFFFu) {
    ctx.r3.u64 = pkt;
    sub_82B91740(ctx, base);
    cur = ctx.r3.u32;
  }
  WriteBE32(base, MeshEmitAddr::kCumMask,
            ReadBE32(base, MeshEmitAddr::kCumMask) | ReadBE32(base, pkt + 4u));
  uint32_t tex_mask = ReadBE32(base, pkt + 12u);
  if (tex_mask != 0u) {
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    for (uint32_t sampler = 0u; tex_mask != 0u; tex_mask >>= 1u, ++sampler) {
      if (tex_mask & 1u) {
        SetCachedTextureDirect(base, dev, sampler, ReadBE32(base, cur));
        cur += 4u;
      }
    }
    WriteBE32(base, MeshEmitAddr::kDirtyMask2,
              ReadBE32(base, MeshEmitAddr::kDirtyMask2) | ReadBE32(base, pkt + 16u));
  }
  // Inlined sub_82B905D8 (render states)
  if (ReadBE32(base, pkt) & 0x400000u) {
    WriteBE32(base, MeshEmitAddr::kRsDirty,
              ReadBE32(base, MeshEmitAddr::kRsDirty) | ReadBE32(base, cur));
    WriteBE32(base, MeshEmitAddr::kRsDirty + 4u,
              ReadBE32(base, MeshEmitAddr::kRsDirty + 4u) | ReadBE32(base, cur + 4u));
    WriteBE32(base, MeshEmitAddr::kRsDirty + 8u,
              ReadBE32(base, MeshEmitAddr::kRsDirty + 8u) | ReadBE32(base, cur + 8u));
    cur += 12u;
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    uint32_t id = ReadBE32(base, cur);
    while (id < 404u) {
      const uint32_t fn = ReadBE32(base, dev + id + 64u);
      const uint32_t val = ReadBE32(base, cur + 4u);
      cur += 8u;
      InvokeRenderStateSetter(ctx, base, dev, fn, val);
      id = ReadBE32(base, cur);
    }
    cur += 4u;
  }
  // Inlined sub_82B90690 (sampler states)
  if (ReadBE32(base, pkt) & 0x800000u) {
    uint32_t ss_mask = ReadBE32(base, cur);
    cur += 4u;
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    uint32_t ss_dirty_addr = MeshEmitAddr::kSsDirty;
    for (uint32_t sampler = 0u; ss_mask != 0u; ss_mask >>= 1u, ++sampler, ss_dirty_addr += 4u) {
      if (!(ss_mask & 1u)) continue;
      WriteBE32(base, ss_dirty_addr, ReadBE32(base, ss_dirty_addr) | ReadBE32(base, cur));
      cur += 4u;
      uint32_t id = ReadBE32(base, cur);
      while (id < 80u) {
        const uint32_t fn = ReadBE32(base, dev + id + 468u);
        const uint32_t val = ReadBE32(base, cur + 4u);
        cur += 8u;
        InvokeSamplerStateSetter(ctx, base, dev, fn, sampler, val);
        id = ReadBE32(base, cur);
      }
      cur += 4u;
    }
  }
  if (ReadBE32(base, pkt) & 0x100000u) {
    const uint32_t cached_decl = ReadBE32(base, MeshEmitAddr::kCachedDecl);
    if (!cached_decl || !DeclPktsEqual(base, cached_decl, cur)) {
      WriteBE32(base, MeshEmitAddr::kCachedDecl, cur);
      WriteBE32(base, MeshEmitAddr::kDirtyMask,
                ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x00100000u);
      NativeD3DDevice::Instance().SetVertexDeclaration(
          ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u), ReadBE32(base, cur));
    }
    cur += (static_cast<uint32_t>(base[cur + 8u]) + 1u) * 12u;
  }
  return cur;
}

inline uint32_t RunSub8266F070(PPCContext& ctx, uint8_t* base, uint32_t pkt, uint32_t flags) {
  WriteBE32(base, MeshEmitAddr::kPrimType, ReadBE32(base, pkt + 20u));
  uint32_t cur = pkt + 32u;
  if (ReadBE32(base, pkt) & 0xFFFFFu) {
    ctx.r3.u64 = pkt;
    ctx.r4.u64 = flags;
    sub_8266EA48(ctx, base);
    cur = ctx.r3.u32;
  }
  WriteBE32(base, MeshEmitAddr::kCumMask,
            ReadBE32(base, MeshEmitAddr::kCumMask) | ReadBE32(base, pkt + 4u));
  uint32_t tex_mask = ReadBE32(base, pkt + 12u);
  if (tex_mask != 0u) {
    WriteBE32(base, MeshEmitAddr::kSavedTexCur, cur);
    const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
    const bool apply_tex = (flags & 0x20u) != 0u;
    for (uint32_t sampler = 0u; tex_mask != 0u; tex_mask >>= 1u, ++sampler) {
      if (tex_mask & 1u) {
        if (apply_tex) SetCachedTextureDirect(base, dev, sampler, ReadBE32(base, cur));
        cur += 4u;
      }
    }
    WriteBE32(base, MeshEmitAddr::kDirtyMask2,
              ReadBE32(base, MeshEmitAddr::kDirtyMask2) | ReadBE32(base, pkt + 16u));
  }
  if (ReadBE32(base, pkt) & 0x400000u) {
    cur = RunSub8266EF18(ctx, base, cur, flags);
  }
  if (ReadBE32(base, pkt) & 0x800000u) {
    uint32_t ss_mask = ReadBE32(base, cur);
    cur += 4u;
    const bool apply_ss = (flags & 0x40000000u) != 0u;
    uint32_t ss_dirty_addr = MeshEmitAddr::kSsDirty;
    for (uint32_t sampler = 0u; ss_mask != 0u; ss_mask >>= 1u, ++sampler, ss_dirty_addr += 4u) {
      if (!(ss_mask & 1u)) continue;
      WriteBE32(base, ss_dirty_addr, ReadBE32(base, ss_dirty_addr) | ReadBE32(base, cur));
      cur += 4u;
      uint32_t id = ReadBE32(base, cur);
      while (id < 80u) {
        const uint32_t val = ReadBE32(base, cur + 4u);
        cur += 8u;
        if (apply_ss) {
          const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
          InvokeSamplerStateSetter(ctx, base, dev, ReadBE32(base, dev + id + 468u), sampler, val);
        }
        id = ReadBE32(base, cur);
      }
      cur += 4u;
    }
  }
  if (ReadBE32(base, pkt) & 0x100000u) {
    const uint32_t cached_decl = ReadBE32(base, MeshEmitAddr::kCachedDecl);
    if (!cached_decl || !DeclPktsEqual(base, cached_decl, cur)) {
      WriteBE32(base, MeshEmitAddr::kCachedDecl, cur);
      WriteBE32(base, MeshEmitAddr::kDirtyMask,
                ReadBE32(base, MeshEmitAddr::kDirtyMask) | 0x00100000u);
      NativeD3DDevice::Instance().SetVertexDeclaration(
          ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u), ReadBE32(base, cur));
    }
    cur += (static_cast<uint32_t>(base[cur + 8u]) + 1u) * 12u;
  }
  return cur;
}

struct Vec4f {
  float x, y, z, w;
};

inline Vec4f LoadBEVec4(const uint8_t* base, uint32_t addr) {
  return {
      std::bit_cast<float>(ReadBE32(base, addr)),
      std::bit_cast<float>(ReadBE32(base, addr + 4u)),
      std::bit_cast<float>(ReadBE32(base, addr + 8u)),
      std::bit_cast<float>(ReadBE32(base, addr + 12u)),
  };
}

inline void StoreBEVec4(uint8_t* base, uint32_t addr, const Vec4f& v) {
  WriteBE32(base, addr, std::bit_cast<uint32_t>(v.x));
  WriteBE32(base, addr + 4u, std::bit_cast<uint32_t>(v.y));
  WriteBE32(base, addr + 8u, std::bit_cast<uint32_t>(v.z));
  WriteBE32(base, addr + 12u, std::bit_cast<uint32_t>(v.w));
}

inline float Dot3(const Vec4f& a, const Vec4f& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec4f Cross3W0(const Vec4f& a, const Vec4f& b) {
  return {
      a.y * b.z - a.z * b.y,
      a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x,
      0.0f,
  };
}

inline Vec4f NormAll4(const Vec4f& v, float len_sq) {
  if (len_sq == 0.0f) return {0.0f, 0.0f, 0.0f, 0.0f};
  const float inv = 1.0f / std::sqrt(len_sq);
  return {v.x * inv, v.y * inv, v.z * inv, v.w * inv};
}

}  // namespace
}  // namespace crackdown2::renderer

// Fast native replacement for sub_8224F1D8 (~66.5% of DrawIndexedVertices calls).
// Bypasses PPC ABI frames, bitmask math, SetStreamSource/SetIndices/Draw trampolines,
// per-call BeginVertices flushes, per-stream mutex locks, and unused guest VB writes.
REX_HOOK_RAW(sub_8224F1D8) {
  crackdown2::renderer::RunSub8224F1D8(ctx, base, ctx.r3.u32);
}

// Fast native replacement for sub_82B91B08 (inlines sub_82B8FBF0, sub_82B905D8, sub_82B90690,
// sub_82385398, sub_82B8AA88, and sub_82B8A938).
REX_HOOK_RAW(sub_82B91B08) {
  ctx.r3.u64 = crackdown2::renderer::RunSub82B91B08(ctx, base, ctx.r3.u32);
}

// Fast native replacement for sub_82B91FB8 (direct-mode packet applier + inlined sub_82B91DB0).
REX_HOOK_RAW(sub_82B91FB8) {
  ctx.r3.u64 = crackdown2::renderer::RunSub82B91FB8(ctx, base, ctx.r3.u32);
}

// Fast native replacement for sub_8266EF18 (masked render-state applier).
REX_HOOK_RAW(sub_8266EF18) {
  ctx.r3.u64 = crackdown2::renderer::RunSub8266EF18(ctx, base, ctx.r3.u32, ctx.r4.u32);
}

// Fast native replacement for sub_82B89AF8 (inlines sub_82B899B0, sub_82B89A50, and sub_82B8AA88).
REX_HOOK_RAW(sub_82B89AF8) {
  crackdown2::renderer::RunSub82B89AF8(ctx, base);
}

// Fast native replacement for sub_8266F070 (masked command-stream state applier).
REX_HOOK_RAW(sub_8266F070) {
  ctx.r3.u64 = crackdown2::renderer::RunSub8266F070(ctx, base, ctx.r3.u32, ctx.r4.u32);
}

// Fast native replacement for sub_8266F490 (command-stream draw batch loop; inlines sub_82B8ACB0
// and calls RunSub8224F1D8 / RunSub82B91B08 / RunSub82B91FB8 / RunSub8266F070 directly).
REX_HOOK_RAW(sub_8266F490) {
  using namespace crackdown2::renderer;
  uint32_t r26 = ctx.r3.u32;
  uint32_t cur = ctx.r4.u32;
  const uint32_t end = ctx.r5.u32;
  const uint32_t flags = ctx.r6.u32;
  const uint32_t ctx_pair = ctx.r7.u32;
  const bool direct_mode = (flags & 0x40000000u) != 0u;
  do {
    const uint32_t hdr_ptr = (cur + 15u) & ~15u;
    const uint32_t flag_200k = ReadBE32(base, hdr_ptr) & 0x200000u;
    if (direct_mode) {
      cur = RunSub82B91FB8(ctx, base, hdr_ptr);
    } else {
      RunSub82B91B08(ctx, base, ReadBE32(base, ctx_pair));
      WriteBE32(base, MeshEmitAddr::kSavedTexCur, 0u);
      cur = RunSub8266F070(ctx, base, hdr_ptr, flags);
      const uint32_t cb = ReadBE32(base, ctx_pair + 4u);
      if (cb) {
        ctx.r3.u64 = 0u;
        ctx.r4.u64 = hdr_ptr;
        ctx.r5.u64 = ReadBE32(base, MeshEmitAddr::kSavedTexCur);
        ctx.ctr.u64 = cb;
        REX_CALL_INDIRECT_FUNC(cb);
      }
    }
    if (flag_200k) {
      WriteBE32(base, MeshEmitAddr::kDirtyMask,
                ReadBE32(base, MeshEmitAddr::kDirtyMask) | flag_200k);
      r26 = cur;
      const uint32_t draw_cmd = cur;
      cur += ReadBE16(base, cur);
      RunSub8224F1D8(ctx, base, draw_cmd);
    } else {
      // Inlined sub_82B8ACB0(r26)
      const uint32_t flush_fn = ReadBE32(base, MeshEmitAddr::kFlushDirtyFn);
      if (flush_fn) {
        ctx.r3.u64 = ReadBE32(base, MeshEmitAddr::kDirtyMask);
        ctx.ctr.u64 = flush_fn;
        REX_CALL_INDIRECT_FUNC(flush_fn);
      }
      WriteBE32(base, MeshEmitAddr::kDirtyMask, 0u);
      std::memset(base + MeshEmitAddr::kDirty128, 0, 128);
      const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
      if (EvalMeshDrawPredicate(base, dev)) {
        const uint32_t ib = ReadBE32(base, r26 + 16u);
        if (ib) {
          NativeD3DDevice::Instance().SubmitMeshDrawFast(
              dev, nullptr, 0u, false, ib, true,
              ReadBE32(base, MeshEmitAddr::kPrimType),
              ReadBE32(base, r26 + 8u), ReadBE32(base, r26 + 12u), 0u);
        } else {
          NativeD3DDevice::Instance().SubmitMeshDrawFast(
              dev, nullptr, 0u, false, 0u, true,
              ReadBE32(base, MeshEmitAddr::kPrimType),
              0u, 0u, ReadBE32(base, r26 + 4u));
        }
      }
    }
  } while (cur < end);
}

// Fast native replacement for sub_82B8B6E0 (pure leaf 4x4 matrix upper-3x3 orthonormalizer).
REX_HOOK_RAW(sub_82B8B6E0) {
  using namespace crackdown2::renderer;
  const uint32_t out_addr = ctx.r3.u32;
  const uint32_t in_addr = ctx.r4.u32;
  const Vec4f r0 = LoadBEVec4(base, in_addr);
  const Vec4f r1 = LoadBEVec4(base, in_addr + 16u);
  const Vec4f r2 = LoadBEVec4(base, in_addr + 32u);
  const Vec4f r3 = LoadBEVec4(base, in_addr + 48u);
  const float ls0 = Dot3(r0, r0);
  const float ls1 = Dot3(r1, r1);
  const float ls2 = Dot3(r2, r2);
  const float len0 = std::sqrt(ls0);
  const float len1 = std::sqrt(ls1);
  const float len2 = std::sqrt(ls2);
  const float eps = std::bit_cast<float>(ReadBE32(base, MeshEmitAddr::kOrthoEps));

  Vec4f row[3] = {NormAll4(r0, ls0), NormAll4(r1, ls1), NormAll4(r2, ls2)};

  uint32_t ia = 1u, ib = 2u, ic = 0u;
  if (len0 > eps) {
    if (!(len1 > eps)) {
      ia = 2u; ib = 0u; ic = 1u;
    } else if (!(len2 > eps)) {
      ia = 0u; ib = 1u; ic = 2u;
    } else {
      const float d12 = std::fabs(Dot3(row[1], row[2]));
      const float d20 = std::fabs(Dot3(row[2], row[0]));
      const float d01 = std::fabs(Dot3(row[0], row[1]));
      if (d12 < d20) {
        if (d12 < d01) {
          ia = 1u; ib = 2u; ic = 0u;
        } else {
          ia = 0u; ib = 1u; ic = 2u;
        }
      } else if (d20 < d01) {
        ia = 2u; ib = 0u; ic = 1u;
      } else {
        ia = 0u; ib = 1u; ic = 2u;
      }
    }
  }

  const Vec4f c = Cross3W0(row[ia], row[ib]);
  row[ic] = NormAll4(c, Dot3(c, c));
  const Vec4f b = Cross3W0(row[ic], row[ia]);
  row[ib] = NormAll4(b, Dot3(b, b));

  StoreBEVec4(base, out_addr, row[0]);
  StoreBEVec4(base, out_addr + 16u, row[1]);
  StoreBEVec4(base, out_addr + 32u, row[2]);
  StoreBEVec4(base, out_addr + 48u, r3);
}

// Fast native replacement for sub_8266E3B8 (~27.2% of DrawIndexedVertices calls).
// Also eliminates the inlined dead PM4 ring-buffer writes on null stream unbinds while
// keeping NativeD3DDevice stream state and guest CDevice null-stream slots synchronized.
REX_HOOK_RAW(sub_8266E3B8) {
  using namespace crackdown2::renderer;
  const uint32_t cmd = ctx.r3.u32;
  RunSub82B89AF8(ctx, base);
  const uint32_t flush_fn = ReadBE32(base, MeshEmitAddr::kFlushDirtyFn);
  if (flush_fn) {
    ctx.r3.u64 = ReadBE32(base, MeshEmitAddr::kDirtyMask);
    ctx.ctr.u64 = flush_fn;
    REX_CALL_INDIRECT_FUNC(flush_fn);
  }
  const uint32_t dev = ReadBE32(base, MeshEmitAddr::kDeviceHolder + 4u);
  NativeD3DDevice::MeshStreamBind binds[16];
  const uint32_t bind_count = DiffMeshStreams(base, dev, cmd, true, binds);
  WriteBE32(base, MeshEmitAddr::kDirtyMask, 0u);
  std::memset(base + MeshEmitAddr::kDirty128, 0, 128);
  const uint32_t ib = ReadBE32(base, cmd + 16u);
  bool update_ib = false;
  if (ib && ReadBE32(base, MeshEmitAddr::kCachedIb) != ib) {
    WriteBE32(base, MeshEmitAddr::kCachedIb, ib);
    update_ib = true;
  }
  const bool can_draw = EvalMeshDrawPredicate(base, dev);
  if (update_ib || can_draw || bind_count != 0u) {
    const uint32_t index_count = ib ? ReadBE32(base, ib + 32u) : 0u;
    const uint32_t vertex_count = ib ? 0u : ReadBE32(base, cmd + 4u);
    NativeD3DDevice::Instance().SubmitMeshDrawFast(
        dev, binds, bind_count, update_ib, ib, can_draw,
        ReadBE32(base, MeshEmitAddr::kPrimType),
        0u, index_count, vertex_count);
  }
}

namespace crackdown2::renderer {
namespace {


uint32_t Hook_CDevice_EmitWindowScissor(uint32_t /*device_addr*/, uint32_t ring_ptr) {
  return ring_ptr ? ring_ptr : NativeD3DDevice::Instance().dummy_ring_addr();
}

uint32_t Hook_D3DDevice_SetRingBufferParameters(uint32_t /*device_addr*/, uint32_t /*params_addr*/) {
  return 0;  // D3D_OK (no Xenos GPU ring buffer in native D3D12 mode)
}

}  // namespace
}  // namespace crackdown2::renderer

// ============================================================================
// Crackdown 2 Xbox 360 D3D9x (d3d9ltcg.lib) REX_HOOK registrations
// ============================================================================


// Device lifecycle & Swap
REX_HOOK(sub_82918AE8, crackdown2::renderer::Hook_Direct3D_CreateDevice)
REX_HOOK(sub_82918C90, crackdown2::renderer::Hook_D3DDevice_Release)
REX_HOOK(sub_82385DA8, crackdown2::renderer::Hook_D3DDevice_Swap)
REX_HOOK(sub_8235BC58, crackdown2::renderer::Hook_CDevice_FlushRingBuffer)
REX_HOOK(sub_8291B900, crackdown2::renderer::Hook_CDevice_EmitWindowScissor)
REX_HOOK(sub_8235B6F0, crackdown2::renderer::Hook_D3DDevice_SetRingBufferParameters)

// Fences & Sync
REX_HOOK(sub_82919838, crackdown2::renderer::Hook_D3DDevice_InsertFence)
REX_HOOK(sub_82919870, crackdown2::renderer::Hook_D3DDevice_BlockOnFence)
REX_HOOK(sub_8236F498, crackdown2::renderer::Hook_D3DDevice_IsFencePending)
REX_HOOK(sub_829191B8, crackdown2::renderer::Hook_CDevice_BlockWaitNoop)
REX_HOOK(sub_829196A8, crackdown2::renderer::Hook_CDevice_BlockWaitNoop)
REX_HOOK(sub_82918A10, crackdown2::renderer::Hook_CDevice_SpinWaitTick)
REX_HOOK(sub_82919940, crackdown2::renderer::Hook_D3DDevice_InsertCallback)
REX_HOOK(sub_8235B4D0, crackdown2::renderer::Hook_CDevice_EmitInsertCallback)
REX_HOOK(sub_829198D8, crackdown2::renderer::Hook_D3DResource_BlockUntilNotBusy)
REX_HOOK(sub_82919F88, crackdown2::renderer::Hook_D3DDevice_SynchronizeToPresentationInterval)

// Resource lifecycle & creation
REX_HOOK(sub_82917C98, crackdown2::renderer::Hook_D3DResource_AddRef)
REX_HOOK(sub_82917D10, crackdown2::renderer::Hook_D3DResource_Release)
REX_HOOK(sub_82917780, crackdown2::renderer::Hook_D3DResource_Lock)
REX_HOOK(sub_82917A80, crackdown2::renderer::Hook_D3DResource_Unlock)
REX_HOOK(sub_8291A6A8, crackdown2::renderer::Hook_D3DTexture_LockRect)
REX_HOOK(sub_82917E88, crackdown2::renderer::Hook_Direct3D_CreateVertexBuffer)
REX_HOOK(sub_82918030, crackdown2::renderer::Hook_Direct3D_CreateIndexBuffer)
REX_HOOK(sub_8291B158, crackdown2::renderer::Hook_Direct3D_CreateTexture)
REX_HOOK(sub_8291B400, crackdown2::renderer::Hook_Direct3D_CreateSurface)
REX_HOOK(sub_8291DE68, crackdown2::renderer::Hook_Direct3D_CreateVertexDeclaration)
REX_HOOK(sub_8291DF08, crackdown2::renderer::Hook_D3DVertexDeclaration_GetDeclaration)
REX_HOOK(sub_8291D5F8, crackdown2::renderer::Hook_Direct3D_CreatePixelShader)
REX_HOOK(sub_8291D9F8, crackdown2::renderer::Hook_Direct3D_CreateVertexShader)

// Pipeline state binding
REX_HOOK(sub_823621C8, crackdown2::renderer::Hook_D3DDevice_SetRenderTarget)
REX_HOOK(sub_82362518, crackdown2::renderer::Hook_D3DDevice_SetDepthStencilSurface)
REX_HOOK(sub_8291CC38, crackdown2::renderer::Hook_D3DDevice_SetViewport)
REX_HOOK(sub_8230B8B8, crackdown2::renderer::Hook_D3DDevice_SetViewportInternal)
REX_HOOK(sub_82312F38, crackdown2::renderer::Hook_D3DDevice_SetScissorRect)
REX_HOOK(sub_82282518, crackdown2::renderer::Hook_D3DDevice_SetStreamSource)
REX_HOOK(sub_82270A78, crackdown2::renderer::Hook_D3DDevice_SetIndices)
REX_HOOK(sub_8291B6E0, crackdown2::renderer::Hook_D3DDevice_SetTexture)
REX_HOOK(sub_8291DD60, crackdown2::renderer::Hook_D3DDevice_SetVertexDeclaration)
REX_HOOK(sub_8291D740, crackdown2::renderer::Hook_D3DDevice_SetPixelShader)
REX_HOOK(sub_8291DB40, crackdown2::renderer::Hook_D3DDevice_SetVertexShader)
REX_HOOK(sub_8291DF88, crackdown2::renderer::Hook_D3DDevice_SetShaderGPRAllocation)

// Shader constants
// NOTE: SetVertexShaderConstantB (sub_8291D410) and SetPixelShaderConstantB (sub_8291D470)
// are pure RAM stores into CDevice + 10112..10143 (256 bool bits), intentionally left
// unhooked so hooked and inlined bool writes stay 100% in sync in CDevice shadow state.
REX_HOOK(sub_8291D260, crackdown2::renderer::Hook_D3DDevice_SetVertexShaderConstantF)
REX_HOOK(sub_8291D338, crackdown2::renderer::Hook_D3DDevice_SetPixelShaderConstantF)
REX_HOOK(sub_8291D4D0, crackdown2::renderer::Hook_D3DDevice_SetVertexShaderConstantI)
REX_HOOK(sub_8291D520, crackdown2::renderer::Hook_D3DDevice_SetPixelShaderConstantI)

// Render states: blend/depth/scissor setters (sub_8291BC88..BFA8) are intentionally
// NOT hooked because they are pure RAM stores into CDevice hardware register shadow
// state (RB_BLENDCONTROL0..3 at +10552/+10584/+10588/+10592, RB_DEPTHCONTROL at +10548,
// ScissorTestEnable at +12032), matching inlined callers 100%.

// Clear, Draw, Resolve & Queries
REX_HOOK(sub_82923730, crackdown2::renderer::Hook_D3DDevice_SetPredication)
REX_HOOK(sub_829238A0, crackdown2::renderer::Hook_D3DDevice_BeginTiling)
REX_HOOK(sub_821ED780, crackdown2::renderer::Hook_D3DDevice_EndTiling)
REX_HOOK(sub_82924DB8, crackdown2::renderer::Hook_D3DDevice_Clear)
REX_HOOK(sub_82924E78, crackdown2::renderer::Hook_D3DDevice_ClearF)
REX_HOOK(sub_8230B380, crackdown2::renderer::Hook_D3DDevice_DrawVertices)
REX_HOOK(sub_829257F8, crackdown2::renderer::Hook_D3DDevice_DrawIndexedVertices)
REX_HOOK(sub_82925268, crackdown2::renderer::Hook_D3DDevice_BeginVertices)
REX_HOOK(sub_82296C88, crackdown2::renderer::Hook_D3DDevice_BeginIndexedVertices)
REX_HOOK(sub_82925700, crackdown2::renderer::Hook_D3DDevice_EndVertices)
REX_HOOK(sub_82925710, crackdown2::renderer::Hook_D3DDevice_DrawVerticesUP)
REX_HOOK(sub_82925758, crackdown2::renderer::Hook_D3DDevice_DrawIndexedVerticesUP)
REX_HOOK(sub_8223B6A0, crackdown2::renderer::Hook_D3DDevice_Resolve)
REX_HOOK(sub_82925E00, crackdown2::renderer::Hook_D3DDevice_CreateQuery)
REX_HOOK(sub_82925EE8, crackdown2::renderer::Hook_D3DQuery_Release)
REX_HOOK(sub_82926130, crackdown2::renderer::Hook_D3DQuery_Issue)
REX_HOOK(sub_821EDE10, crackdown2::renderer::Hook_D3DQuery_GetData)
REX_HOOK(sub_82926AC8, crackdown2::renderer::Hook_D3DDevice_RunCommandBuffer)
