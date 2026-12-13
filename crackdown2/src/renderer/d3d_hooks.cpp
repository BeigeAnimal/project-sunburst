// Crackdown 2 native D3D12 renderer hooks.
// All Xbox 360 D3D9x (d3d9ltcg.lib) guest functions are hooked using REX_HOOK
// from <rex/hook.h> without modifying RexGlue (sdk/).

#include "generated/default/crackdown2_init.h"

#include <atomic>
#include <cstdint>
#include <rex/logging/macros.h>

#include <rex/hook.h>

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
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  return NativeD3DDevice::Instance().InsertFence(device_addr);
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
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetRenderTarget(device_addr, index, surface_addr);
}

void Hook_D3DDevice_SetDepthStencilSurface(uint32_t device_addr, uint32_t surface_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetDepthStencilSurface(device_addr, surface_addr);
}

void Hook_D3DDevice_SetViewport(uint32_t device_addr, uint32_t viewport_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetViewport(device_addr, viewport_addr);
}

void Hook_D3DDevice_SetViewportInternal(uint32_t device_addr, float x, float y, float w, float h,
                                        float min_z, float max_z) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetViewportFloat(device_addr, x, y, w, h, min_z, max_z);
}

void Hook_D3DDevice_SetScissorRect(uint32_t device_addr, uint32_t rect_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetScissorRect(device_addr, rect_addr);
}

void Hook_D3DDevice_SetStreamSource(uint32_t device_addr, uint32_t stream, uint32_t vb_addr,
                                    uint32_t offset_bytes, uint32_t stride) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetStreamSource(device_addr, stream, vb_addr, offset_bytes, stride);
}

void Hook_D3DDevice_SetIndices(uint32_t device_addr, uint32_t ib_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetIndices(device_addr, ib_addr);
}

void Hook_D3DDevice_SetTexture(uint32_t device_addr, uint32_t sampler, uint32_t tex_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetTexture(device_addr, sampler, tex_addr);
}

void Hook_D3DDevice_SetVertexDeclaration(uint32_t device_addr, uint32_t decl_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetVertexDeclaration(device_addr, decl_addr);
}

void Hook_D3DDevice_SetVertexShader(uint32_t device_addr, uint32_t shader_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetVertexShader(device_addr, shader_addr);
}

void Hook_D3DDevice_SetPixelShader(uint32_t device_addr, uint32_t shader_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetPixelShader(device_addr, shader_addr);
}

// ---------------------------------------------------------------------------
// Shader constants
// ---------------------------------------------------------------------------

void Hook_D3DDevice_SetVertexShaderConstantF(uint32_t device_addr, uint32_t start_reg,
                                             uint32_t data_addr, uint32_t count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetVertexShaderConstantF(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetPixelShaderConstantF(uint32_t device_addr, uint32_t start_reg,
                                            uint32_t data_addr, uint32_t count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetPixelShaderConstantF(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetVertexShaderConstantB(uint32_t device_addr, uint32_t start_reg,
                                             uint32_t data_addr, uint32_t count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetVertexShaderConstantB(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetPixelShaderConstantB(uint32_t device_addr, uint32_t start_reg,
                                            uint32_t data_addr, uint32_t count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetPixelShaderConstantB(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetVertexShaderConstantI(uint32_t device_addr, uint32_t start_reg,
                                             uint32_t data_addr, uint32_t count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetVertexShaderConstantI(device_addr, start_reg, data_addr, count);
}

void Hook_D3DDevice_SetPixelShaderConstantI(uint32_t device_addr, uint32_t start_reg,
                                            uint32_t data_addr, uint32_t count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().SetPixelShaderConstantI(device_addr, start_reg, data_addr, count);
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
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().Clear(device_addr, count, rects_addr, flags, color, z, stencil);
}

void Hook_D3DDevice_ClearF(uint32_t device_addr, uint32_t flags, uint32_t rect_addr,
                           uint32_t color_addr, float z, uint32_t /*r7_pad*/, uint32_t stencil) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().ClearF(device_addr, flags, rect_addr, color_addr, z, stencil);
}

void Hook_D3DDevice_DrawVertices(uint32_t device_addr, uint32_t prim_type,
                                 uint32_t start_vertex, uint32_t vertex_count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().DrawVertices(device_addr, prim_type, start_vertex, vertex_count);
}

void Hook_D3DDevice_DrawIndexedVertices(uint32_t device_addr, uint32_t prim_type,
                                        int32_t base_vertex, uint32_t start_index,
                                        uint32_t index_count) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().DrawIndexedVertices(device_addr, prim_type, base_vertex,
                                                  start_index, index_count);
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
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().DrawVerticesUP(device_addr, prim_type, vertex_count, data_addr,
                                             stride);
}

void Hook_D3DDevice_DrawIndexedVerticesUP(uint32_t device_addr, uint32_t prim_type,
                                          uint32_t min_vertex, uint32_t num_vertices,
                                          uint32_t index_count, uint32_t index_data_addr,
                                          uint32_t index_format, uint32_t vertex_data_addr,
                                          uint32_t stride) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().DrawIndexedVerticesUP(device_addr, prim_type, min_vertex,
                                                    num_vertices, index_count, index_data_addr,
                                                    index_format, vertex_data_addr, stride);
}

void Hook_D3DDevice_Resolve(uint32_t device_addr, uint32_t flags, uint32_t src_rect_addr,
                            uint32_t dest_tex_addr, uint32_t dest_point_addr,
                            uint32_t dest_level, uint32_t dest_slice,
                            uint32_t clear_color_addr, float clear_z, uint32_t /*stack0_pad*/,
                            uint32_t clear_stencil, uint32_t params_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().Resolve(device_addr, flags, src_rect_addr, dest_tex_addr,
                                      dest_point_addr, dest_level, dest_slice, clear_color_addr,
                                      clear_z, clear_stencil, params_addr);
}

uint32_t Hook_D3DDevice_CreateQuery(uint32_t device_addr, uint32_t type) {
  return NativeD3DDevice::Instance().CreateQuery(device_addr, type);
}

uint32_t Hook_D3DQuery_Release(uint32_t query_addr) {
  return NativeD3DDevice::Instance().QueryRelease(query_addr);
}

void Hook_D3DQuery_Issue(uint32_t query_addr, uint32_t flags) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().QueryIssue(query_addr, flags);
}

uint32_t Hook_D3DQuery_GetData(uint32_t query_addr, uint32_t data_addr) {
  // LTCG specialized sub_821EDE10 to 2 arguments (r3=query, r4=pData); r5/r6 are not passed!
  return NativeD3DDevice::Instance().QueryGetData(query_addr, data_addr, 4u, 0u);
}

void Hook_D3DDevice_BeginTiling(uint32_t device_addr, uint32_t flags, uint32_t count,
                                uint32_t tile_rects_addr, uint32_t clear_color_addr,
                                float clear_z, uint32_t /*r8_pad*/, uint32_t clear_stencil) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().BeginTiling(device_addr, flags, count, tile_rects_addr,
                                          clear_color_addr, clear_z, clear_stencil);
}

void Hook_D3DDevice_EndTiling(uint32_t device_addr, uint32_t resolve_flags,
                              uint32_t resolve_rects_addr, uint32_t dest_tex_addr,
                              uint32_t clear_color_addr, float clear_z, uint32_t /*r8_pad*/,
                              uint32_t clear_stencil, uint32_t params_addr) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  NativeD3DDevice::Instance().pred_mask_ = 0;
  NativeD3DDevice::Instance().tiling_count_ = 0;
  if (dest_tex_addr) {
    NativeD3DDevice::Instance().Resolve(device_addr, resolve_flags, resolve_rects_addr,
                                        dest_tex_addr, 0, 0, 0, clear_color_addr, clear_z,
                                        clear_stencil, params_addr);
  }
}

void Hook_D3DDevice_SetPredication(uint32_t /*device_addr*/, uint32_t mask) {
  NativeD3DDevice::Instance().FlushPendingBeginVertices();
  // Predicated tiling is unnecessary on native D3D12 (we render the whole frame in one pass).
  // DIAG: log the first calls and every distinct mask so we can see how the game tiles.
  static std::atomic<uint32_t> s_calls{0};
  static std::atomic<uint32_t> s_seen{0};
  NativeD3DDevice::Instance().pred_mask_ = mask;
  const uint32_t n = s_calls.fetch_add(1);
  const uint32_t bit = 1u << (mask & 31u);
  const bool is_new = (s_seen.fetch_or(bit) & bit) == 0;
  if (is_new || n < 40) {
    REXLOG_INFO("SetPredication#{}: mask=0x{:X}{}", n, mask, is_new ? " (new)" : "");
  }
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
    WriteBE32(base, device_addr + 52u, ring + 60 * 1024);
    WriteBE32(base, device_addr + CDeviceOffset::kRingLimit, ring + 60 * 1024);
    WriteBE32(base, device_addr + 13580u, ring);
  }
  return ring;
}

void Hook_D3DDevice_RunCommandBuffer(uint32_t /*device_addr*/, uint32_t /*cmd_buf_addr*/) {
  // Command buffer playback is disabled via g_EnableCommandBuffers (0x8309CF0C = 0) so
  // 3D world geometry renders via Crackdown 2's direct D3D9 draw path.
}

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
