/**
 * @file    gpu/d3d/hooks/state.cpp
 * @brief   N&B's D3D state calls, hooked with the native ports (d3d_native.h).
 *
 * The render and sampler state setters are the ones N&B's state tables name
 * (D3D::InitializeApiState puts them into every device's dispatch table,
 * which the game's inline SetRenderState / SetSamplerState call through).
 * The rest are D3DDevice_Set* and the CDevice internals that write the ring.
 */
#include "renut_engine/gpu/ssasr_host50.h"  // ssasr-nx (2026-11-26, batch 4)
#include <rex/latched_switch.h>  // port 459
#include <cstring>

#include <rex/hook.h>

#include "renut_engine/gpu/banjo_renut_select.h"
#include <rex/types.h>

#include "renut_engine/gpu/d3d/d3d_native.h"
#include "renut_engine/gpu/d3d/d3d_native_setters.h"  // port 1402
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/guest/guest_records.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"  // blur-nx (2026-11-10, port 76; its key 213): OcclusionQueriesOn
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/surfaces.h"  // blur-nx (2026-11-10, port 76; its key 215): NoteSurfaceHeader
#include "renut_engine/gpu/backend/queued.h"  // dmc_devil-nx: FlushDeferredVertices (D3DDevice_EndIndexedVertices_hook)
// Port 395 (Gears-NX): real occlusion queries (renut_occlusion_real)
#include "renut_engine/gpu/backend/backend.h"
#include "renut_engine/gpu/banjo_renut_record.h"  // record::ReportCounter
#include "renut_engine/gpu/banjo_renut_checks.h"  // port 1091: QueueKickFlush
#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/guest/command_buffers.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <plume_render_interface.h>
#if defined(PLUME_DEKO3D)
#include <plume_deko3d.h>
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>  // port 1091

#include <rex/cvar.h>
#include "renut_engine/gpu/d3d/gpu_constants_rule.h"  // port 2022 (tested)
#include "renut_engine/gpu/occlusion_count_rule.h"  // port 550 (tested)

// dmc_devil-nx (527367bb, its D3DDevice_EndVertices_hook; BUGLOG DMC-02): see D3DDevice_EndIndexedVertices_hook.
REXCVAR_DEFINE_BOOL(dmc_end_vertices_flush, true, "Banjo/Enhancements",
                    "dmc_devil-nx: the end of a Begin*Vertices draw (EndIndexedVertices, or XDK 21119's called "
                    "EndVertices, where a port binds the same body) queues the device's deferred draw at once, with "
                    "its vertices and indices as the game has written them, as an ordinary draw is queued at its call "
                    "(on the 360 the inline data is complete in the ring at End). Exact: the device's next hook "
                    "copied the same bytes. "
                    "Inert until a port binds the hook. false: the ring pointer restored only, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

using namespace renut::gpu;

namespace {

// Port 1402 (host code round, 2026-12-27): the function of a hook with a short way (QuickHook, below the hooks) is a call of its
// own, not part of the hook: what the short way leaves.
#define QUICK_HOOKS_REST [[gnu::noinline]]
// (Port 1402: the drawing device's calls take the short way, QuickHook below the hooks; these are what is left.)
template <u32 State>
void SetRenderStateHook(u32 device, u32 value) {
  native::SetRenderStateHooked(device, State, value);
}

template <u32 State>
void SetSamplerStateHook(u32 device, u32 sampler, u32 value) {
  native::SetSamplerStateHooked(device, sampler, State, value);
}

template <u32 State>
u32 GetRenderStateHook(u32 device) {
  return native::GetRenderState(device, State);
}

template <u32 State>
u32 GetSamplerStateHook(u32 device, u32 sampler) {
  return native::GetSamplerState(device, sampler, State);
}

// The device's AddRef of a resource it hands out (D3DResource_AddRef,
// resource.cpp).
u32 AddRefResource(u32 resource) {
  return native::AddRefResource(resource);
}

// D3DSurface *GetRenderTarget(D3DDevice*, DWORD Index) [0x82636ED0]
u32 D3DDevice_GetRenderTarget_hook(u32 device, u32 index) {
  const native::Device d = native::ReadDevice(device);
  const u32 surface = d && index < 4 ? d.W(native::off::RenderTargets + index * 4) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DSurface *GetDepthStencilSurface(D3DDevice*) [0x82636F10]
u32 D3DDevice_GetDepthStencilSurface_hook(u32 device) {
  const native::Device d = native::ReadDevice(device);
  const u32 surface = d ? d.W(native::off::DepthStencil) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DVertexBuffer *GetStreamSource(D3DDevice*, UINT StreamNumber,
//     UINT *pOffsetInBytes, UINT *pStride) [0x82636E40]: the offset is the
// stream's fetch constant address less the buffer's.
u32 D3DDevice_GetStreamSource_hook(u32 device, u32 stream, mapped_u32 offset, mapped_u32 stride) {
  const native::Device d = native::ReadDevice(device);
  if (!d || stream >= 16)
    return 0;
  const u32 buffer = d.W(native::off::StreamSources + stream * 4);
  u32 bytes = 0;
  if (buffer) {
    const u32 fetch = d.W(native::off::TextureFetch + (95 - stream) * 8);
    bytes = fetch - native::GpuAddress(GuestPtr<const be_u32>(buffer)[6]);
  }
  // burnout-nx (2026-11-24): the game gets its own header back, not the shadow the slot holds.
  const u32 origin = native::BurnoutHeaderOrigin(buffer);
  if (origin)
    AddRefResource(origin);
  if (offset)
    *offset = bytes;
  if (stride)
    *stride = u32(d.B(native::off::StreamStrides + stream)) << 2;
  return origin;
}

// void D3DDevice_GetViewport(D3DDevice*, D3DVIEWPORT9*) [0x82244B18]
void D3DDevice_GetViewport_hook(u32 device, mapped_u32 viewport) {
  const native::Device d = native::ReadDevice(device);
  if (!d || !viewport)
    return;
  for (u32 i = 0; i < 4; ++i)  // fctidz, the low word
    viewport[i] = u32(native::TruncateToI64(d.F(d3d::kDeviceOffsetViewport + i * 4)));  // dmc_devil-nx: d3d.h's (katamari-nx: 0x3170->0x3160)
  viewport[4] = d.W(d3d::kDeviceOffsetViewport + 16);  // min z, 0x3170 (katamari-nx: 0x3180->0x3170)
  viewport[5] = d.W(d3d::kDeviceOffsetViewport + 20);  // max z, 0x3174 (katamari-nx: 0x3184->0x3174)
}

// void D3DDevice_SetClipPlane(D3DDevice*, DWORD Index, const float *pPlane) [0x826370E8]
void D3DDevice_SetClipPlane_hook(u32 device, u32 index, mapped_u32 plane) {
  native::Device d = native::DeviceOf(device);
  if (!d || !plane || index >= 6)
    return;
  const u32 words[4] = {plane[0], plane[1], plane[2], plane[3]};
  d.SetWords(0x2820 + index * 16, words);
  d.Dirty(4, u64(1) << (54 - index));
}

// void D3DDevice_SetVertexFetchConstant(D3DDevice*, UINT VertexFetchRegister,
//     D3DVertexBuffer*, UINT Offset) [0x82637138]: a vertex fetch slot of the
// 3 in a fetch constant, made a vertex fetch constant first.
void D3DDevice_SetVertexFetchConstant_hook(u32 device, u32 reg, u32 vertex_buffer, u32 offset) {
  native::Device d = native::DeviceOf(device);
  const auto *vb = vertex_buffer ? GuestPtr<const be_u32>(vertex_buffer) : nullptr;
  if (!d || !vb || reg > 0x5F)
    return;
  const u32 slot = (0x5F - reg) / 3;
  const u32 part = (0x5F - reg) - slot * 3;
  const u32 constant = native::off::TextureFetch + slot * 24;
  const u32 type = d.W(constant) & 3;
  if (type == 0 || type == 2)
    std::memset(d.bytes + constant, 0, 24);
  d.TouchRange(constant, 24);  // banjo-nx (2026-10-26, banjo_renut_tags)
  d.SetW(constant, native::Insert(d.W(constant), 1, 0, 2));
  d.Dirty(3, u64(1) << (31 - slot));
  d.SetW(constant + part * 8, native::GpuAddress(u32(vb[6]) + offset));
  d.SetW(constant + part * 8 + 4, native::Insert(u32(vb[7]) - offset, 1, 28, 2));
}

// The boolean and integer shader constants (D3DDevice_Set{Vertex,Pixel}
// ShaderConstant{B,I}): bits from 0x2780 (vertex) / 0x2790 (pixel), a word
// of x, y, z bytes each from 0x27A0 / 0x27E0.
void SetShaderConstantsB(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceOf(device);
  if (!d || !data)
    return;
  // pgr4-nx (2026-12-10, the main game thread's host code): each word's bits gathered and set once (SetW's
  // compare-on-set and mark once a word, not once a bool). The same words, the same marks.
  for (u32 i = 0; i < count;) {
    const u32 first = start & 31;
    const u32 n = std::min<u32>(32 - first, count - i);
    u32 mask = 0, bits = 0;
    for (u32 k = 0; k < n; ++k) {
      mask |= 1u << (first + k);
      bits |= (u32(data[i + k]) & 1) << (first + k);
    }
    const u32 word = base + (start >> 5) * 4;
    d.SetW(word, (d.W(word) & ~mask) | bits);
    i += n;
    start += n;
  }
  d.Dirty(4, u64(1) << 56);
}

void SetShaderConstantsI(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceOf(device);
  if (!d || !data)
    return;
  for (u32 i = 0; i < count; ++i) {
    const u32 x = u32(data[i * 4]) & 0xFF, y = u32(data[i * 4 + 1]) & 0xFF;
    const u32 z = u32(data[i * 4 + 2]) & 0xFF;
    d.SetW(base + (start + i) * 4, (z << 16) | (y << 8) | x);
  }
  d.Dirty(4, u64(1) << 56);
}

// void D3DDevice_SetVertexShaderConstantB(D3DDevice*, UINT StartRegister,
//     const BOOL*, UINT BoolCount) [0x821F0B40], and the others alike.
void D3DDevice_SetVertexShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2780, start, data, count);
}
void D3DDevice_SetPixelShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2790, start, data, count);
}
void D3DDevice_SetVertexShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27A0, start, data, count);
}
void D3DDevice_SetPixelShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27E0, start, data, count);
}

// burnout-nx (2026-11-22): XDK 2.0.2417's D3DDevice_SetVertexShaderConstantF / SetPixelShaderConstantF are real
// functions (sub_8237A088 / sub_8237A1D0; N&B's XDK inlines them in the game's code, so Renut had no hook). The
// game's own copies store the registers where N&B's inline code does (m_Constants +0x780 / +0x1780, 16 bytes a
// register) but set their dirty tags in THIS XDK's tag words (+16 / +24), which in Renut's device image are other
// tags. So: the same copy, and N&B's tags: m_Pending[0] (vertex) / [1] (pixel), one bit per group of four
// registers, the first group the top bit.
void SetShaderConstantsF(u32 device, u32 base, u32 pending_word, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data || !count || start >= 256)
    return;
  if (count > 256 - start)
    count = 256 - start;
  for (u32 i = 0; i < count * 4; ++i)
    d.SetW(base + start * 16 + i * 4, u32(data[i]));
  const u32 first = start >> 2, last = (start + count - 1) >> 2;
  u64 mask = 0;
  for (u32 g = first; g <= last; ++g)
    mask |= u64(1) << (63 - g);
  d.Dirty(pending_word, mask);
}
void D3DDevice_SetVertexShaderConstantF_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsF(device, 0x780, 0, start, data, count);
}
void D3DDevice_SetPixelShaderConstantF_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsF(device, 0x1780, 1, start, data, count);
}

// void D3DDevice_EndIndexedVertices(D3DDevice*) [0x8263ED90]: the inline end
// of BeginIndexedVertices, back to the ring pointer it saved.
// dmc_devil-nx (527367bb): XDK 21119 ends both Begin*Vertices forms with a called D3DDevice_EndVertices (DmC's
// sub_8253A390, "D3DDevice_EndVertices / EndIndexedVertices"); a port at such an XDK binds this body there:
//   BANJO_RENUT_HOOK(sub_<its address>, D3DDevice_EndIndexedVertices_hook);
// The saved ring pointer is d3d.h's kDeviceOffsetVerticesRingEnd (0x3474 here, the literal before), the one
// BeginVertices / BeginIndexedVertices store, so a port's remap of d3d.h moves both.
void D3DDevice_EndIndexedVertices_hook(u32 device) {
  native::Device d = native::DeviceOf(device);
  if (d)
    d.SetW(native::off::Ring, d.W(d3d::kDeviceOffsetVerticesRingEnd));  // katamari-nx: 0x3484->0x3474
  // dmc_devil-nx (dmc_end_vertices_flush): the draw's data is complete here; queued now rather than at the device's
  // next hook (the same bytes: the game writes a Begin*Vertices draw's data only between Begin and End).
  static std::atomic<int8_t> flush_latch{0};  // port 459: latched without a guard
  const bool flush = ::rex::LatchedFlag(flush_latch, [&] { return bool(REXCVAR_GET(dmc_end_vertices_flush)); });
  if (flush && d)
    FlushDeferredVertices(device);
}

// void D3DDevice_SetTexture(D3DDevice*, DWORD Sampler, D3DBaseTexture*,
//     UINT64 PendingMask3) [0x821FE558]; the mask is the sampler's fetch
// constant bit, which the port derives from Sampler.
QUICK_HOOKS_REST void D3DDevice_SetTexture_hook(u32 device, u32 sampler, u32 texture) {
  // burnout-nx (2026-11-24): a header the game built itself goes in as its shadow of N&B's layout (hooks/resource.cpp).
  const u32 header = native::BurnoutTextureHeader(texture);
  native::SetTexture(native::DeviceAt(device), sampler, header);
  if (sampler < 32)
    native::BurnoutBind(sampler, header);  // burnout-nx: this XDK keeps what is bound alive (hooks/resource.cpp)
}

// void D3DDevice_SetStreamSource(D3DDevice*, UINT StreamNumber, D3DVertexBuffer*,
//     UINT OffsetInBytes, UINT Stride, UINT64 PendingMask3) [0x821F9438]
QUICK_HOOKS_REST void D3DDevice_SetStreamSource_hook(u32 device, u32 stream, u32 vertex_buffer, u32 offset,
                                    u32 stride) {
  const u32 header = native::BurnoutVertexBufferHeader(vertex_buffer);
  native::SetStreamSource(native::DeviceAt(device), stream, header, offset, stride);
  if (stream < 16)
    native::BurnoutBind(32 + stream, header);  // burnout-nx
}

// void D3DDevice_SetIndices(D3DDevice*, D3DIndexBuffer*) [0x821DE438]
QUICK_HOOKS_REST void D3DDevice_SetIndices_hook(u32 device, u32 index_buffer) {
  const u32 header = native::BurnoutIndexBufferHeader(index_buffer);
  native::SetIndices(native::DeviceAt(device), header);
  native::BurnoutBind(48, header);  // burnout-nx
}

// void D3DDevice_SetVertexDeclaration(D3DDevice*, D3DVertexDeclaration*) [0x821D5060]
QUICK_HOOKS_REST void D3DDevice_SetVertexDeclaration_hook(u32 device, u32 declaration) {
  native::SetVertexDeclaration(native::DeviceAt(device), declaration);
}

// void D3DDevice_SetViewport(D3DDevice*, const D3DVIEWPORT9*) [0x821F2090]
QUICK_HOOKS_REST void D3DDevice_SetViewport_hook(u32 device, u32 viewport) {
  native::SetViewport(native::DeviceAt(device), viewport);
}

// void D3D::SetViewport(D3DDevice*, float X, float Y, float Width, float Height,
//     float MinZ, float MaxZ) [0x821F2110]
void D3D_SetViewport_hook(u32 device, float x, float y, float width, float height, float min_z,
                          float max_z) {
  native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
}

// void D3DDevice_SetScissorRect(D3DDevice*, const RECT*) [0x821F2368]
QUICK_HOOKS_REST void D3DDevice_SetScissorRect_hook(u32 device, mapped_u32 rect) {
  if (!rect)
    return;
  native::SetScissorRect(native::DeviceAt(device), i32(u32(rect[0])), i32(u32(rect[1])),
                         i32(u32(rect[2])), i32(u32(rect[3])));
}

// void D3D::SetSurfaceClip(CDevice*, int, int, int, int) [0x821F2460]: the
// window scissor and per-tile clip packets, nothing else.
void D3D_SetSurfaceClip_hook(u32 /*device*/, u32, u32, u32, u32) {}

// void D3DDevice_SetRenderTarget(D3DDevice*, DWORD Index, D3DSurface*) [0x82248BD0]
QUICK_HOOKS_REST void D3DDevice_SetRenderTarget_hook(u32 device, u32 index, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetRenderTarget(native::DeviceOf(device), index, surface);
  if (index < 4)
    native::BurnoutBind(49 + index, surface);  // burnout-nx
}

// void D3DDevice_SetDepthStencilSurface(D3DDevice*, D3DSurface*) [0x82248FB0]
QUICK_HOOKS_REST void D3DDevice_SetDepthStencilSurface_hook(u32 device, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetDepthStencilSurface(native::DeviceOf(device), surface);
  native::BurnoutBind(53, surface);  // burnout-nx
}

// void D3D::SetSurfaceInfo(CDevice*, D3DSurface*) [0x82248F20]
void D3D_SetSurfaceInfo_hook(u32 device, u32 surface) {
  native::SetSurfaceInfo(native::DeviceOf(device), surface);
}

// void D3DDevice_SetPredication(D3DDevice*, DWORD PredicationMask) [0x821F9A48]
QUICK_HOOKS_REST void D3DDevice_SetPredication_hook(u32 device, u32 mask) {
  native::SetPredication(native::DeviceOf(device), mask);
}

// void D3DDevice_SetCommandBufferPredication(D3DDevice*, DWORD TilePredication,
//     DWORD RunPredication) [0x826411C0]
void D3DDevice_SetCommandBufferPredication_hook(u32 device, u32 tile_predication,
                                                u32 run_predication) {
  native::SetCommandBufferPredication(native::DeviceOf(device), tile_predication,
                                      run_predication);
}

// void D3DDevice_SetShaderGPRAllocation(D3DDevice*, DWORD Flags,
//     DWORD VertexShaderCount, DWORD PixelShaderCount) [0x821EFD38]
void D3DDevice_SetShaderGPRAllocation_hook(u32 device, u32 flags, u32 vertex_count,
                                           u32 pixel_count) {
  native::SetShaderGPRAllocation(native::DeviceOf(device), flags, vertex_count, pixel_count);
}

// void D3D::CleanupGprAllocationSetup(CDevice*) [0x82637208]
void D3D_CleanupGprAllocationSetup_hook(u32 device) {
  native::CleanupGprAllocationSetup(native::DeviceOf(device));
}

// void D3DDevice_SetScreenExtentQueryMode(D3DDevice*, D3DSCREENEXTENTQUERYMODE)
// [0x826414C0]
void D3DDevice_SetScreenExtentQueryMode_hook(u32 device, u32 mode) {
  native::SetScreenExtentQueryMode(native::DeviceOf(device), mode);
}

// void D3DDevice_UnsetAll(D3DDevice*) [0x82634C10]
void D3DDevice_UnsetAll_hook(u32 device) {
  native::UnsetAll(native::DeviceOf(device));
}

// void D3D::ResetAllState(CDevice*, BOOL) [0x82255C98]
void D3D_ResetAllState_hook(u32 device, u32 /*skip_packets*/) {
  native::ResetAllState(native::DeviceOf(device));
}

// void D3D::InvalidateConstants(D3DDevice*) [0x82634B90]
void D3D_InvalidateConstants_hook(u32 device) {
  native::InvalidateConstants(native::DeviceOf(device));
}

// void D3DDevice_BlockUntilIdle(D3DDevice*) [0x82640010] (IDA: the second
// D3D::InvalidateConstants): waits for the device's current fence (N&B calls
// it before releasing a device).
void D3DDevice_BlockUntilIdle_hook(u32 device) {
  native::InvalidateConstantsAndWait(native::DeviceOf(device));
}

} // namespace

// blur-nx (2026-11-10/11, port 76; its key 213: blur_renut_occlusion_queries): D3DQuery_GetData's answer. Renut runs no
// GPU packets, so the counts an occlusion query waits for never come: under Renut, Issue(END) leaves the sample blocks
// as they were (zeros, then whatever the memory held) and GetData said "not ready" to every query for ever, so whatever
// a game hides by a query was never drawn (Blur's light glows, the tail lights' red glow). AnswerOcclusionQuery, called
// before the game's own GetData runs, writes into every block of an issued occlusion query what the reference's GPU
// writes at the ZPASS event (the SDK's command_processor.cpp, ExecutePacketType3_EVENT_WRITE_ZPD): the block zeroed,
// Total_A and ZPass_A = 1000 samples passed (little-endian, as the GPU writes them), and clears the issue's fence word,
// which GetData compares with the GPU's read pointer: the counts are in.
// The query object as XDK 2.0.11164's GetData reads it (blur-nx, burnout_unbound_handler_069; D3DQuery_Issue is burnout_unbound_handler_068, the two
// functions holding the 0xFFFFFEED sentinel): type 9 (occlusion) at +4, issued (bit 0x40) in the byte at +20, the fence
// at +24, up to 30 sample-block pointers from +28 and their number at +148, 64-byte blocks (END counts at +0, BEGIN at
// +32). A game at another XDK checks its own GetData against this before it registers it.
// Port 2021: XDK 2.0.5632's object marks an issued query elsewhere (occlusion_count_rule.h QueryForm): a game of that XDK
// registers RENUT_D3DQUERY_GETDATA_HOOK_5632 instead (Juiced 2: sub_82394C98).
// Not hooked in the base: Beautiful Katamari's XDK 2.0.5632 image links no D3DQuery_Issue / GetData (no instruction or
// data word of it holds 0xFFFFFEED). A game whose image has GetData adds RENUT_D3DQUERY_GETDATA_HOOK(sub_<address>) to
// the hook list below (or calls AnswerOcclusionQuery from a GetData hook of its own), and runs post-codegen again
// (tools/post_codegen.py: direct_calls.py --redo) so GetData's callers go through the hooked entry.
namespace renut::gpu::native {
namespace {
constexpr u32 kQueryFakeSamples = 1000;  // the SDK's query_occlusion_fake_sample_count
u32 QueryBe(const u8 *p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | u32(p[3]); }
void QueryLe(u8 *p, u32 v) {
  p[0] = u8(v);
  p[1] = u8(v >> 8);
  p[2] = u8(v >> 16);
  p[3] = u8(v >> 24);
}
}  // namespace

// blur-nx (2026-11-11, port 76; its key 213): a query block's physical address as the game's GetData forms it from a
// pointer at query +28: (p & 0x1FFFFFFF) + (((p >> 20) + 0x200) & 0x1000), read through the 0xC0000000 mapping. A
// pointer in the 0xE0000000 range (Blur's blocks: E6D8DFC0) is a page further on (the console's 4 KB offset of that
// range). Answers written at the pointer's own page were never read: GetData read the sentinel there and said not ready.
u32 QueryBlockPhysical(u32 p) { return (p & 0x1FFFFFFFu) + ((((p >> 20) + 0x200u) & 0x1000u)); }

// Port 395 (Gears-NX, StevensND/Gears-NX 1.0.0, 2026-11-20; renut_occlusion_real, off): real occlusion queries. A game
// that culls by occlusion queries (Gears' UE3 culls nearly everything it draws by them) read "1000 samples passed" for
// every one, so nothing behind a wall was ever culled. With this on (deko3d), the game's D3DQuery_Issue (a port's
// RENUT_D3DQUERY_ISSUE_HOOK) puts a samples-passed report of the GPU (DkCounter_SamplesPassed) into the render
// thread's stream at BEGIN and END, in order with the draws, into a ring of report pairs; AnswerOcclusionQuery (the
// port's RENUT_D3DQUERY_GETDATA_HOOK, blur_renut_occlusion_queries on) answers END minus BEGIN once the GPU has written
// both (each report's timestamp word, zeroed when its pair is handed out, no longer 0), and 1000 until then, as before:
// never a wait (UE3 spins on GetData until it is ready, so a query the GPU has not run yet reads visible instead of
// stalling the game on the GPU). Gears' console: 442,000 -> 317,000-335,000 draws a 10 s, GPU 28.5 -> 24.1 ms, render
// thread 23.2 -> 16.4 ms, 23 -> 26-27 fps; a picture change only in that culled primitives are not drawn, as on the 360.
// The query object's layout (the type at +4, the issued state, the fence, the blocks and their count) is the XDK's:
// this file's is Blur's XDK; Gears' 2.0.3529 had to change AnswerOcclusionQuery's offsets (its docs/gears-notes.md).
REXCVAR_DEFINE_BOOL(renut_occlusion_real, false, "Banjo/Renut",
                    "deko3d, with blur_renut_occlusion_queries and a port's D3DQuery_Issue and GetData hooks: occlusion "
                    "queries answered with the GPU's real count of samples passed when it is in by the time the game "
                    "asks (visible until then): primitives behind walls culled as on the 360 (Gears-NX: 23 -> 26-27 "
                    "fps). false: every query reads 1000 samples passed, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

// Port 1089 (clos2-nx's renut_occlusion_guest_samples in OcclusionSamples, BAO-NX's memo; 2026-12-26; reworked).
// (a) OcclusionSamples gave the host's samples where OcclusionLatest gave the guest's: with MSAA or a render scale the
// count was that many times too high, and a game that takes a ratio of it (a lens flare's strength) drew it wrong.
// (b) An answer read a pair's reports from CPU-uncached memory up to six times, and UE3 asks for each query about four
// times (115,000 answers for 28,071 pairs in one of BAO-NX's windows): a pair's answer is kept from its first, and a pair
// not in yet costs one read (its END report's timestamp).
REXCVAR_DEFINE_BOOL(renut_occlusion_guest_samples, true, "Renut",
                    "renut_occlusion_real: a query's count is given in the guest's samples (the host's divided by the "
                    "render scale squared and the extra MSAA samples), as on the 360 (clos2-nx). false: the host's, as "
                    "before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(renut_occlusion_memo, true, "Renut",
                    "renut_occlusion_real: a query's answer is kept once the GPU's count is in, instead of read again "
                    "from uncached memory each time the game asks (the same answer; BAO-NX). false: read every time")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// Port 1090 (clos2-nx, 2026-12-26; its default there: on): a query whose count is not in yet is answered with the newest
// count of the same query object that is, not with "1000 samples passed": Castlevania's flares flashed through the walls
// for the frame or two the GPU is behind. OFF by default: it holds only where a query object always asks about the same
// thing. Unreal hands its query objects round a pool, so an older count there is another primitive's, and one seen now
// would stay culled for a frame.
REXCVAR_DEFINE_BOOL(renut_occlusion_last_known, false, "Renut",
                    "renut_occlusion_real: a query whose count is not in yet is answered with the last count the same "
                    "query object had, not as visible (clos2-nx: no light flashing through walls). Off by default: a "
                    "game that reuses its query objects for other things (Unreal's pool) would read another object's "
                    "count and hide something in view for a frame")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// Port 1091 (Enslaved-NX, 2026-12-26; reworked): the console's GetData lets the game wait for the GPU's count. Here a
// count not in yet reads visible, and in Enslaved's heavy views the counts always came after the question, so nothing was
// culled just where it matters. With a bound on the wait, and kicks that let the GPU work beside the CPU
// (renut_kick_draws, backend/queued.cpp), 1,760 -> 948 draws and 22.9 -> 27.9 fps on its console. Off by default: it is
// timing, and only a game whose reports are submitted by the time it asks gains; the wait stops itself where they are not
// (gpu/occlusion_count_rule.h OcclusionWaitBudget).
REXCVAR_DEFINE_INT32(renut_occlusion_wait_us, 0, "Renut",
                     "renut_occlusion_real: how long all of a frame's occlusion answers together may wait for the GPU's "
                     "counts, in microseconds (Enslaved-NX: 60000, with renut_kick_draws 300); past it a query reads "
                     "visible. 0: never wait. Off by default: timing, per game")
    .range(0, 100000)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
constexpr u32 kOcclusionPairs = 4096;  // ~100 queries a frame: a pair is handed out again ~40 frames later
// Port 550 (fnxf_xiii-2, renut_edram_stencil): report pairs of the renderer's own draws inside an open query, after the
// query pairs in the same pool (OcclusionExcludeBeginLocked); a query pair keeps up to kExclusionsPerPair of them.
constexpr u32 kExcludePairs = 1024, kExclusionsPerPair = 4;  // (port 1988: up to four a query, for as long as its answer is out)
std::unique_ptr<plume::RenderQueryPool> g_occlusion_pool;           // render thread
std::atomic<const volatile uint64_t *> g_occlusion_words{nullptr};  // its memory (CPU uncached), 2 words a report
std::atomic<bool> g_occlusion_pool_asked{false};
std::mutex g_occlusion_mutex;
struct OcclusionPair {
  u32 pair = 0;
  bool ended = false;
  // pgr3-nx (2026-12-01, OcclusionLatest): the ended pairs this query object had before, newest first. A game that
  // issues the same query every frame and reads it before issuing it again (PGR3's sun glare) would never find its
  // newest pair in: under Renut the render thread and the GPU run a frame or two behind the game.
  u32 older[3] = {};
  u32 older_count = 0;
  uint64_t begun_ns = 0;  // pgr3-nx: when the newest pair's BEGIN was issued (steady clock), for OcclusionLatest
  u32 serial = 0;  // port 1089: this BEGIN's number
};
std::unordered_map<u32, OcclusionPair> g_occlusion_queries;  // by query object; g_occlusion_mutex
u32 g_occlusion_next = 0;
std::atomic<uint64_t> g_occlusion_counts[4];  // answered with a count above 0, with 0, not in yet, without a pair
// pgr3-nx (2026-12-01): host samples per guest sample of each pair's draws (the render thread's
// g_occlusion_draw_ratio at its END; 0: no draw between, taken as 1).
std::atomic<float> g_occlusion_ratio[kOcclusionPairs];
std::atomic<uint64_t> g_occlusion_memo[kOcclusionPairs];  // port 1089: OcclusionMemo of the pair's last answered BEGIN
// Port 550: each query pair's exclusions (the renderer's own draws while it was open: the numbers of their exclusion pairs);
// g_occlusion_mutex. Render thread: the open pair and the exclusion pairs' ring.
struct OcclusionExclusions {
  u32 number[kExclusionsPerPair] = {};
  u32 count = 0;
};
OcclusionExclusions g_occlusion_excl[kOcclusionPairs];
u32 g_occlusion_open_pair = UINT32_MAX;
OcclusionOwnPairs<kExcludePairs> g_occlusion_excl_pairs;
int64_t g_occlusion_excl_pending = -1;  // the number of the exclusion pair begun and not ended (-1: none)
}  // namespace
bool g_occlusion_query_open = false;  // render thread: between a BEGIN and its END (draw.cpp keeps such draws)
float g_occlusion_draw_ratio = 0.0f;  // render thread: render/draw.cpp's draws inside a query (pgr3-nx, port 1250)

bool RealOcclusionOn() {
#if defined(PLUME_DEKO3D)
  static std::atomic<int8_t> on_slot{0};  // port 1178
  const bool on = ::rex::LatchedFlag(on_slot, [] {
    return REXCVAR_GET(renut_occlusion_real) && IsDeko3D() && banjo::renut_gpu::OcclusionQueriesOn();
  });
  return on;
#else
  return false;
#endif
}

namespace {
void OcclusionReportLocked(u32 index) {
#if defined(PLUME_DEKO3D)
  VideoState &s = State();
  // Through the record wrapper: with the deko3d command stage (port 251) the list is the stage's proxy (plume's own call
  // on it aborted deko3d at the first query in Gears-NX).
  if (s.command_list && g_occlusion_pool)
    banjo::renut_gpu::record::ReportCounter(s.command_list, g_occlusion_pool.get(), index, 2);  // DkCounter_SamplesPassed
#else
  (void)index;
#endif
}
}  // namespace

// D3DQuery_Issue(query, flags), on the game's thread, after the game's own: BEGIN (flags bit 2) hands the query a pair
// and queues its first report, END (bit 1) its second; the draws between went into the stream in between (the deferred
// Begin*Vertices ones are flushed first).
void NoteOcclusionIssue(u32 query, u32 flags) {
  if (!RealOcclusionOn())
    return;
  const u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(flags & 3))
    return;
  const u32 device_va = QueryBe(q);
  if (IsRecordingCommandBuffer(device_va))
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words) {
    if (!g_occlusion_pool_asked.exchange(true)) {
      render_thread::Queue([] {
        VideoState &s = State();
        g_occlusion_pool = s.device ? s.device->createQueryPool((kOcclusionPairs + kExcludePairs) * 2) : nullptr;
#if defined(PLUME_DEKO3D)
        if (g_occlusion_pool)
          g_occlusion_words.store(plume::Deko3DQueryPoolWords(g_occlusion_pool.get()), std::memory_order_release);
#endif
        RGPU_INFO("[renut] occlusion queries: a ring of {} report pairs {} (renut_occlusion_real)", kOcclusionPairs,
                  g_occlusion_pool ? "made" : "NOT made");
      });
    }
    return;
  }
  FlushDeferredVertices(device_va);
  u32 index;
  {
    std::lock_guard lock(g_occlusion_mutex);
    if (flags & 2) {  // BEGIN
      const u32 serial = g_occlusion_next++;
      const u32 pair = serial % kOcclusionPairs;
      auto *w = const_cast<uint64_t *>(words) + size_t(pair) * 4;  // both reports' value and timestamp words
      w[0] = w[1] = w[2] = w[3] = 0;
      OcclusionPair next{pair, false};
      next.serial = serial;  // port 1089
      next.begun_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch()).count());
      // pgr3-nx (2026-12-01): the query's earlier pairs kept, newest first (OcclusionLatest); OcclusionSamples (Gears)
      // reads only the newest, as before.
      if (const auto it = g_occlusion_queries.find(query); it != g_occlusion_queries.end()) {
        const OcclusionPair &was = it->second;
        if (was.ended)
          next.older[next.older_count++] = was.pair;
        for (u32 i = 0; i < was.older_count && next.older_count < 3; ++i)
          next.older[next.older_count++] = was.older[i];
      }
      g_occlusion_queries[query] = next;
      g_occlusion_excl[pair].count = 0;  // port 550: the pair's exclusions start again
      index = pair * 2;
    } else {  // END
      const auto it = g_occlusion_queries.find(query);
      if (it == g_occlusion_queries.end() || it->second.ended)
        return;
      it->second.ended = true;
      index = it->second.pair * 2 + 1;
    }
  }
  const bool begin = (flags & 2) != 0;
  render_thread::Queue([index, begin] {
    OcclusionReportLocked(index);
    // pgr3-nx (2026-12-01): the units of the pair's count, from the targets its draws went to (draw.cpp).
    if (begin)
      g_occlusion_draw_ratio = 0.0f;
    else
      g_occlusion_ratio[index / 2].store(g_occlusion_draw_ratio, std::memory_order_release);
    g_occlusion_query_open = begin;
    SteadyOffLocked();  // port 1600
    g_occlusion_open_pair = begin ? index / 2 : UINT32_MAX;  // port 550: the pair the renderer's own draws are taken off
  });
}

// Port 550 (fnxf_xiii-2, renut_edram_stencil; gpu/occlusion_count_rule.h): the renderer's own samples inside a query
// pair (its exclusions' report pairs); false while any of them is not written yet, or for good when one has gone to a later draw.
bool PairOwnSamples(u32 pair, const volatile uint64_t *words, uint64_t &own) {
  own = 0;
  OcclusionExclusions excl;
  {
    std::lock_guard lock(g_occlusion_mutex);
    excl = g_occlusion_excl[pair % kOcclusionPairs];
  }
  for (u32 i = 0; i < excl.count && i < kExclusionsPerPair; ++i) {
    const volatile uint64_t *w = words + size_t(kOcclusionPairs + g_occlusion_excl_pairs.Place(excl.number[i])) * 4;
    if (!w[1] || !w[3])
      return false;
    std::atomic_thread_fence(std::memory_order_acquire);  // port 1089: the counts after the timestamps
    own += OcclusionOwnSamples(w[0], w[2]);
    if (!g_occlusion_excl_pairs.Held(excl.number[i])) [[unlikely]]
      return false;
  }
  return true;
}

// Port 550 (renut_edram_stencil, render/draw.cpp EdramStencilFromColourLocked): render thread, State().mutex held. The
// renderer's own draws between these two, while a game query is open, are kept out of its count: a pair of reports of
// their own around them, taken off the query's when it is answered. Nothing while no query is open.
void OcclusionExcludeBeginLocked() {
  g_occlusion_excl_pending = -1;
  if (!RealOcclusionOn() || !g_occlusion_query_open || g_occlusion_open_pair >= kOcclusionPairs)
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words)
    return;
  const u32 number = g_occlusion_excl_pairs.Take(), e = g_occlusion_excl_pairs.Place(number);
  auto *w = const_cast<uint64_t *>(words) + size_t(kOcclusionPairs + e) * 4;
  w[0] = w[1] = w[2] = w[3] = 0;
  OcclusionReportLocked((kOcclusionPairs + e) * 2);
  g_occlusion_excl_pending = int64_t(number);
}

// Port 1988: the open query can have one more pair taken off it (or there is none that counts).
bool OcclusionExcludeRoomLocked() {
  if (!RealOcclusionOn() || !g_occlusion_query_open || g_occlusion_open_pair >= kOcclusionPairs)
    return true;
  std::lock_guard lock(g_occlusion_mutex);
  return g_occlusion_excl[g_occlusion_open_pair].count < kExclusionsPerPair;
}

void OcclusionExcludeEndLocked() {
  if (g_occlusion_excl_pending < 0)
    return;
  const u32 number = u32(g_occlusion_excl_pending);
  g_occlusion_excl_pending = -1;
  OcclusionReportLocked((kOcclusionPairs + g_occlusion_excl_pairs.Place(number)) * 2 + 1);
  if (g_occlusion_open_pair >= kOcclusionPairs)
    return;
  std::lock_guard lock(g_occlusion_mutex);
  OcclusionExclusions &x = g_occlusion_excl[g_occlusion_open_pair];
  if (x.count < kExclusionsPerPair) {
    x.number[x.count++] = number;
  } else {
    static std::atomic<bool> told{false};
    if (!told.exchange(true))
      RGPU_INFO("[renut] occlusion queries: more than {} renderer draws in one query: the rest counted as the game's "
                "(renut_edram_stencil)", kExclusionsPerPair);
  }
}

// pgr3-nx (2026-12-01, the user: "please fix the sun glare"; renut_occlusion_real): the newest of a query object's
// pairs (its last BEGIN / END, then up to three before it) that the GPU has written both reports of, its count in
// guest samples (divided by g_occlusion_ratio: the render scale squared and the host's samples per pixel over the
// guest's). Unlike OcclusionSamples (Gears: the newest pair or visible), a game reading a query each frame before it
// issues it again gets a count a frame or two old.
// The answer (d3d_native.h OcclusionAnswer): kOcclusionIn with the count; kOcclusionPending while the query was issued
// under a second ago and no pair is in (a GetData hook answers "not ready", S_FALSE, as the console's D3D does while its
// GPU has not written the counts); kOcclusionNever for a query never issued (the console's GetData then sums blocks
// holding no counts: S_OK, 0 samples; PGR3's glare issues a query only after a GetData that said S_OK, so answering
// S_FALSE there stopped every glare query for good: Ryujinx run ryuglare4); kOcclusionStale when it has been pending
// for a second (a GPU that writes no reports: the hook answers as without real queries); kOcclusionOff.
int OcclusionLatest(u32 query, u32 &samples) {
  if (!RealOcclusionOn())
    return kOcclusionOff;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words)
    return kOcclusionNever;  // the pool is being made: its first query is issued after this answer
  u32 pairs[4];
  u32 count = 0;
  bool known = false;
  uint64_t begun_ns = 0;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end()) {
      known = true;
      begun_ns = it->second.begun_ns;
      if (it->second.ended)
        pairs[count++] = it->second.pair;
      for (u32 i = 0; i < it->second.older_count; ++i)
        pairs[count++] = it->second.older[i];
    }
  }
  bool in = false;
  for (u32 i = 0; i < count && !in; ++i) {
    const volatile uint64_t *w = words + size_t(pairs[i]) * 4;
    if (!w[1] || !w[3])
      continue;
    const uint64_t a = w[0], b = w[2];
    if (b < a)
      continue;
    uint64_t own = 0;  // port 550: the renderer's own draws inside it
    if (!PairOwnSamples(pairs[i], words, own))
      continue;
    float ratio = g_occlusion_ratio[pairs[i]].load(std::memory_order_acquire);
    if (!(ratio > 0.0f))
      ratio = 1.0f;
    samples = u32(std::min(double(OcclusionGameSamples(a, b, own)) / double(ratio) + 0.5, double(0xFFFFFFFFu)));
    g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    in = true;
  }
  int answer = kOcclusionIn;
  if (!in) {
    const uint64_t now_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch()).count());
    answer = !known ? kOcclusionNever : now_ns - begun_ns < 1'000'000'000ull ? kOcclusionPending : kOcclusionStale;
    g_occlusion_counts[answer == kOcclusionPending ? 2 : 3].fetch_add(1, std::memory_order_relaxed);
  }
  static std::atomic<uint32_t> calls{0};
  const uint32_t n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 2000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real, OcclusionLatest), so far: {} with the GPU's count ({} "
              "of them 0 samples), {} not in yet, {} never issued or stale; this one {:08X}: {}",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load(), query,
              in ? fmt::format("{} samples", samples)
                 : std::string(answer == kOcclusionPending ? "not in yet"
                               : answer == kOcclusionNever ? "never issued" : "stale"));
  return answer;
}

// Port 1089: the count of a pair whose reports are both in (the renderer's own draws off, in the guest's samples); false
// while they are not, or when the counter went back. The END report's timestamp is read first: the reports lie in memory
// the CPU reads uncached, and most questions asked too early end there. The fence keeps the counts from being read ahead
// of the timestamps that say they are written.
bool OcclusionPairCount(const volatile uint64_t *words, u32 pair, u32 &samples, bool &in) {
  static const bool guest = REXCVAR_GET(renut_occlusion_guest_samples);
  const volatile uint64_t *w = words + size_t(pair) * 4;
  uint64_t own = 0;  // port 550: the renderer's own draws inside it
  in = w[3] && w[1] && PairOwnSamples(pair, words, own);
  if (!in)
    return false;
  std::atomic_thread_fence(std::memory_order_acquire);
  const uint64_t a = w[0], b = w[2];
  if (b < a)
    return false;
  samples = OcclusionGuestCount(OcclusionGameSamples(a, b, own),
                                guest ? g_occlusion_ratio[pair].load(std::memory_order_acquire) : 1.0f);
  return true;
}

// Port 1091 (renut_occlusion_wait_us): waits for a pair's two reports within the burst's budget. The game's thread that asks. The burst's first wait asks for a kick, as the reports may still sit in the open list.
void OcclusionWaitIn(const volatile uint64_t *w, u32 device_va) {
  static const int64_t budget_us = REXCVAR_GET(renut_occlusion_wait_us);
  if (!budget_us || (w[3] && w[1]))
    return;
  const auto now = [] {
    return int64_t(std::chrono::duration_cast<std::chrono::microseconds>(
                       std::chrono::steady_clock::now().time_since_epoch()).count());
  };
  thread_local OcclusionWaitBudget budget;
  thread_local uint64_t bursts = 0, waited_us = 0, late = 0;
  budget.budget_us = budget_us;
  const int64_t start = now();
  bool first = false;
  const int64_t may = budget.Ask(start, first);
  if (first && ++bursts % 600 == 0)
    RGPU_INFO("[renut] renut_occlusion_wait_us: {} bursts of answers so far, {:.2f} ms waited in each, {} waits in vain",
              bursts, double(waited_us) / 1000.0 / double(bursts), late);
  if (!may)
    return;
  if (first) {
    FlushDeferredVertices(device_va);
    banjo::renut_gpu::checks::QueueKickFlush();
  }
  bool in = false;
  int64_t us = 0;
  while (us < may) {
    std::this_thread::sleep_for(std::chrono::microseconds(50));
    us = now() - start;
    if (w[3] && w[1]) {
      in = true;
      break;
    }
  }
  budget.Waited(start + us, us, in);
  waited_us += uint64_t(us);
  late += in ? 0 : 1;
}

// The samples GetData reads for an issued query: the GPU's count once both reports are in, else the fallback.
u32 OcclusionSamples(u32 query, u32 fallback) {
  if (!RealOcclusionOn())
    return fallback;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  static const bool memo_on = REXCVAR_GET(renut_occlusion_memo);              // port 1089
  static const bool last_known = REXCVAR_GET(renut_occlusion_last_known);    // port 1090
  OcclusionPair q;
  bool have = false;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end() && it->second.ended) {
      q = it->second;
      have = true;
    }
  }
  u32 samples = fallback;
  if (!have || !words) {
    g_occlusion_counts[3].fetch_add(1, std::memory_order_relaxed);
  } else if (u32 kept = 0; memo_on && OcclusionMemoOf(g_occlusion_memo[q.pair].load(std::memory_order_relaxed), q.serial, kept)) {
    samples = kept;  // port 1089: answered before
    g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
  } else {
    OcclusionWaitIn(words + size_t(q.pair) * 4, QueryBe(GuestPtr<const u8>(query)));  // port 1091 (0: no wait)
    bool in = false;
    if (OcclusionPairCount(words, q.pair, samples, in) && memo_on)
      g_occlusion_memo[q.pair].store(OcclusionMemo(q.serial, samples), std::memory_order_relaxed);
    if (in) {
      g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    } else {
      g_occlusion_counts[2].fetch_add(1, std::memory_order_relaxed);
      for (u32 i = 0; last_known && !in && i < q.older_count; ++i)  // port 1090: the newest that is in
        OcclusionPairCount(words, q.older[i], samples, in);
    }
  }
  static std::atomic<uint32_t> calls{0};
  if ((calls.fetch_add(1, std::memory_order_relaxed) + 1) % 5000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real), so far: {} answered with the GPU's count ({} of them 0 "
              "samples: culled), {} not in yet (visible), {} without a pair (visible)",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load());
  return samples;
}

bool AnswerOcclusionQuery(u32 query, QueryForm form) {
  if (!banjo::renut_gpu::OcclusionQueriesOn())
    return false;
  u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !QueryIssued(q, form))
    return false;
  const u32 blocks = std::min<u32>(QueryBe(q + 148), 30);
  // Port 395 (Gears-NX): the GPU's count in the first block and 0 in the rest with renut_occlusion_real; off, 1000 in
  // every block, as before.
  const bool real = RealOcclusionOn();
  u32 samples = real ? OcclusionSamples(query, kQueryFakeSamples) : kQueryFakeSamples;
  bool answered = false;
  for (u32 i = 0; i < blocks; ++i) {
    const u32 pointer = QueryBe(q + 28 + 4 * i);
    if (!pointer)
      continue;
    // Every issued query, not only blocks holding the sentinel (under Renut they hold zeros or leftover memory): the
    // reference's answer for every query is 1000 passed.
    u8 *block = GuestPhysicalPtr<u8>(QueryBlockPhysical(pointer));
    std::memset(block, 0, 64);
    QueryLe(block + 0, samples);   // Total_A
    QueryLe(block + 16, samples);  // ZPass_A
    if (real)
      samples = 0;  // port 395: the later blocks add nothing (the count is the first block's)
    answered = true;
  }
  if (answered) {
    std::memset(q + 24, 0, 4);
    static uint32_t logged = 0;
    if (logged++ < 4)
      RGPU_INFO("[renut] occlusion query {:08X}: {} block(s) answered with {} samples passed, as the reference's GPU "
                "does (blur_renut_occlusion_queries)", query, blocks, kQueryFakeSamples);
  }
  return answered;
}

// Port 1092 (Street12-NX, 2026-12-26; hardened): the XDK's occlusion query batches (resource type 12,
// D3DDevice_CreateOcclusionQueryBatch). The object keeps the number of queries at +24, the records of a query at +28, their
// bytes together at +32 (32 a record), the records issued at +36 and the data at +40, which it fills with 0xFFFFFEED; the
// batch's GetData locks the data and waits until the last issued record no longer holds that, which only the GPU's ZPASS
// events write: under Renut it waited for ever, and FIFA Street's loading of a match hung with it. As
// AnswerOcclusionQuery, called before the game's own GetData: each issued record that still holds the sentinel is zeroed
// and gets Total_A (+0) and ZPass_A (+16), little-endian, as the reference's GPU answers one (1000 samples each). A game
// takes the difference of two records, so every query then reads 0 samples; renut_occlusion_query_batches = 2 counts up by
// 1000 a record instead (every query seen) for a game that hides what a batch says is covered. Guarded: the type, the
// stride a whole number of records and at most 64 KB, at most 65,536 records, the data all in guest memory.
REXCVAR_DEFINE_INT32(renut_occlusion_query_batches, 1, "Renut",
                     "Answers to the XDK's occlusion query batches in a port that hooks their GetData "
                     "(RENUT_D3D_OCCLUSION_BATCH_GETDATA; without them it waits for ever, Street12-NX): 1 the "
                     "reference GPU's (1000 samples in each record), 2 a count rising by 1000 a record (every query "
                     "seen). 0: none, as before")
    .range(0, 2)
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
[[maybe_unused]] void AnswerOcclusionQueryBatch(u32 batch) {
  static const int mode = REXCVAR_GET(renut_occlusion_query_batches);
  const u8 *b = mode ? GuestPtr<const u8>(batch) : nullptr;
  if (!b || (QueryBe(b) & 0xF) != 12)
    return;
  const u32 stride = QueryBe(b + 32), issued = QueryBe(b + 36), data_va = QueryBe(b + 40);
  if (!data_va || !stride || stride % kOcclusionRecordBytes || stride > 0x10000 || !issued || issued > 0x10000)
    return;
  const uint64_t bytes = uint64_t(stride) * issued;
  u8 *data = GuestPtr<u8>(data_va);
  if (!data || bytes > 0x10000000u || uint64_t(data_va) + bytes > 0xFFFFFFFFull)
    return;
  const u32 answered = AnswerOcclusionRecords(data, u32(bytes / kOcclusionRecordBytes), kQueryFakeSamples, mode == 2);
  static uint32_t logged = 0;
  if (answered && logged++ < 4)
    RGPU_INFO("[renut] occlusion query batch {:08X}: {} record(s) answered (renut_occlusion_query_batches = {})", batch,
              answered, mode);
}
}  // namespace renut::gpu::native

// Port 1092: the batch's GetData at the game's own address (FIFA Street: 82703DA0 in its module, XDK 2.0.20764): the
// records answered, then the game's own. The batch comes first; the other registers go through as they are. The base
// registers none; two lines here, the second written out in full (the post-codegen tools find hooks by their text):
//   RENUT_D3D_OCCLUSION_BATCH_GETDATA(sub_XXXXXXXX)
//   BANJO_RENUT_HOOK(sub_XXXXXXXX, renut_batch_get_data_sub_XXXXXXXX);
#define RENUT_D3D_OCCLUSION_BATCH_GETDATA(subroutine)                                                             \
  REX_IMPORT(__imp__##subroutine, renut_batch_get_data_original_##subroutine, u32(u32, u32, u32, u32, u32, u32)); \
  static u32 renut_batch_get_data_##subroutine(u32 batch, u32 a, u32 b, u32 c, u32 d, u32 e) {                    \
    ::renut::gpu::native::AnswerOcclusionQueryBatch(batch);                                                       \
    return renut_batch_get_data_original_##subroutine(batch, a, b, c, d, e);                                      \
  }

// blur-nx (2026-11-10/11, port 76; its key 213): D3DQuery_GetData(query, data, size, flags) at the game's own address:
// the answer above, then the game's GetData (its __imp__), whose result the game gets. Under the emulated renderer the
// game's GetData alone (BANJO_RENUT_HOOK). One line in the hook list: RENUT_D3DQUERY_GETDATA_HOOK(sub_8224CD70);
// (blur-nx's address; the base registers none, see AnswerOcclusionQuery). Port 2021: _5632 for a game of XDK 2.0.5632, whose
// query object marks an issued query in another byte.
#define RENUT_D3DQUERY_GETDATA_FORM(subroutine, form)                                                             \
  REX_IMPORT(__imp__##subroutine, renut_query_get_data_original_##subroutine, u32(u32, u32, u32, u32));          \
  static u32 renut_query_get_data_##subroutine(u32 query, u32 data, u32 size, u32 flags) {                        \
    ::renut::gpu::native::AnswerOcclusionQuery(query, ::renut::gpu::QueryForm::form);                             \
    return renut_query_get_data_original_##subroutine(query, data, size, flags);                                  \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_get_data_##subroutine)
#define RENUT_D3DQUERY_GETDATA_HOOK(subroutine) RENUT_D3DQUERY_GETDATA_FORM(subroutine, kBitAt20)
#define RENUT_D3DQUERY_GETDATA_HOOK_5632(subroutine) RENUT_D3DQUERY_GETDATA_FORM(subroutine, kByteAt16)

// Port 395 (Gears-NX; renut_occlusion_real): a port's D3DQuery_Issue (the device at query +0, flags bit 2 BEGIN, bit 1
// END), the game's own first, then the query's report into the render thread's stream. One line in the hook list:
// RENUT_D3DQUERY_ISSUE_HOOK(sub_82242AC0); (Gears' address; the base registers none).
#define RENUT_D3DQUERY_ISSUE_HOOK(subroutine)                                                                     \
  REX_IMPORT(__imp__##subroutine, renut_query_issue_original_##subroutine, void(u32, u32));                       \
  static void renut_query_issue_##subroutine(u32 query, u32 flags) {                                              \
    renut_query_issue_original_##subroutine(query, flags);                                                        \
    ::renut::gpu::native::NoteOcclusionIssue(query, flags);                                                       \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_issue_##subroutine)

// Port 629 (nier-nx dc28b744, 2026-12-08; LoLrD/nier-nx): the XDK's D3DDevice_GpuLoadShaderConstantF4Pointer(device,
// pixel, start, count, constant buffer, offset in vectors) loads a shader's float constants from a constant buffer by a
// LOAD_ALU_CONSTANT packet the game's own code writes into its ring, past every SetShaderConstantF: Renut never saw them
// (NieR's sky, many of its materials and every effect pass drew with the constants before). At the game's own address the
// constants are copied from the buffer (its data address at +24, as a vertex buffer's) into the device's m_Constants and
// their groups marked in m_Pending, as SetVertexShaderConstantF / SetPixelShaderConstantF do. Hardened: at most 256
// registers, the device, the buffer and its data checked. renut_gpu_load_shader_constants = false: the game's own
// function, as before. One line in the hook list: RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK(sub_8260C7D0); (NieR's address;
// the base registers none: Katamari does not call it).
REXCVAR_DEFINE_BOOL(renut_gpu_load_shader_constants, true, "Renut",
                    "A port's D3DDevice_GpuLoadShaderConstantF4Pointer (RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK) copies "
                    "the constants into the device as SetShaderConstantF does (nier-nx). false: the game's own "
                    "function, whose ring packet Renut does not read")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
namespace renut::gpu::native {
bool GpuLoadShaderConstantsOn() {
  static std::atomic<int8_t> on_slot{0};  // port 1178
  const bool on = ::rex::LatchedFlag(on_slot, [] { return bool(REXCVAR_GET(renut_gpu_load_shader_constants)); });
  return on;
}
void GpuLoadShaderConstantF4Pointer(u32 device_va, u32 pixel, u32 start, u32 count, u32 buffer_va, u32 offset) {
  auto *device = GuestPtr<d3d::Device>(device_va);
  const auto *buffer = GuestPtr<const be_u32>(buffer_va);
  if (!device || !buffer || !count || start >= 256)
    return;
  count = std::min(count, 256u - start);
  const u32 data_va = u32(buffer[6]) + offset * 16;
  const auto *data = GuestPtr<const u8>(data_va);
  if (!data)
    return;
  auto *registers = pixel ? device->m_Constants.PixelShaderF : device->m_Constants.VertexShaderF;
  std::memcpy(registers[start], data, size_t(count) * 16);
  const uint64_t mask = d3d::FloatConstantGroups(start, count);
  device->m_Pending[pixel ? 1 : 0] = uint64_t(device->m_Pending[pixel ? 1 : 0]) | mask;
  static uint32_t logged = 0;
  if (logged++ < 4)
    RGPU_INFO("[renut] GpuLoadShaderConstantF4Pointer: {} constants {}-{} from {:08X} (renut_gpu_load_shader_constants)",
              pixel ? "pixel" : "vertex", start, start + count - 1, data_va);
}
}  // namespace renut::gpu::native
#define RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK(subroutine)                                                           \
  REX_IMPORT(__imp__##subroutine, renut_gpu_load_constants_original_##subroutine,                                 \
             void(u32, u32, u32, u32, u32, u32));                                                                \
  static void renut_gpu_load_constants_##subroutine(u32 device, u32 pixel, u32 start, u32 count, u32 buffer,        \
                                                    u32 offset) {                                                   \
    if (::renut::gpu::native::GpuLoadShaderConstantsOn()) {                                                         \
      ::renut::gpu::native::GpuLoadShaderConstantF4Pointer(device, pixel, start, count, buffer, offset);            \
      return;                                                                                                       \
    }                                                                                                               \
    renut_gpu_load_constants_original_##subroutine(device, pixel, start, count, buffer, offset);                    \
  }                                                                                                                 \
  BANJO_RENUT_HOOK(subroutine, renut_gpu_load_constants_##subroutine)

// Port 2022 (juiced2-nx, EN07Z, 2026-12-28): the XDK's D3DDevice_GpuBeginShaderConstantF4(device, pixel, start, count) opens a
// packet of 'count' float constants in the ring and hands the game a pointer into it: the constants the game then writes there
// reach the GPU alone, past every SetShaderConstantF, and Renut drew with the ones before (all of Juiced 2's vertex and pixel
// constants go this way). At the game's own address the pointer is to the registers in the device's m_Constants instead, and their
// groups are marked in m_Pending; the next draw reads them there, after the game's writes. A call that names no registers of the
// 256 goes to the game's own function (the peer handed the game a null pointer to write through). One line in the hook list:
// RENUT_GPU_BEGIN_SHADER_CONSTANTS_HOOK(sub_82397038); (Juiced 2's address, XDK 2.0.5632; the base registers none: Katamari does
// not call it).
REXCVAR_DEFINE_BOOL(renut_gpu_begin_shader_constants, true, "Renut",
                    "A port's D3DDevice_GpuBeginShaderConstantF4 (RENUT_GPU_BEGIN_SHADER_CONSTANTS_HOOK) hands the game the "
                    "device's own constants to write (juiced2-nx). false: the game's own function, whose ring packet Renut does "
                    "not read")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
namespace renut::gpu::native {
// Where the game writes the constants; 0: the game's own function is to answer.
u32 GpuBeginShaderConstantF4(u32 device_va, u32 pixel, u32 start, u32 count) {
  static std::atomic<int8_t> on_slot{0};
  if (!::rex::LatchedFlag(on_slot, [] { return bool(REXCVAR_GET(renut_gpu_begin_shader_constants)); }))
    return 0;
  auto *device = GuestPtr<d3d::Device>(device_va);
  if (!device || !d3d::GpuConstantsInRange(pixel, start, count)) [[unlikely]] {
    static uint32_t logged = 0;
    if (logged++ < 4)
      RGPU_WARN("[renut] GpuBeginShaderConstantF4: device {:08X}, stage {}, {} constants from {}: left to the game's own function",
                device_va, pixel, count, start);
    return 0;
  }
  const uint64_t mask = d3d::FloatConstantGroups(start, count), pending = device->m_Pending[pixel];
  if (mask & ~pending)
    device->m_Pending[pixel] = pending | mask;
  constexpr u32 kFirst[2] = {u32(offsetof(d3d::Device, m_Constants) + offsetof(d3d::Constants, VertexShaderF)),
                             u32(offsetof(d3d::Device, m_Constants) + offsetof(d3d::Constants, PixelShaderF))};
  return device_va + kFirst[pixel] + start * 16;
}
}  // namespace renut::gpu::native
#define RENUT_GPU_BEGIN_SHADER_CONSTANTS_HOOK(subroutine)                                                          \
  REX_IMPORT(__imp__##subroutine, renut_gpu_begin_constants_original_##subroutine, u32(u32, u32, u32, u32));       \
  static u32 renut_gpu_begin_constants_##subroutine(u32 device, u32 pixel, u32 start, u32 count) {                 \
    const u32 at = ::renut::gpu::native::GpuBeginShaderConstantF4(device, pixel, start, count);                    \
    return at ? at : renut_gpu_begin_constants_original_##subroutine(device, pixel, start, count);                 \
  }                                                                                                                 \
  BANJO_RENUT_HOOK(subroutine, renut_gpu_begin_constants_##subroutine)

// Port 1402-1404 (host code round, 2026-12-27): the hooks' short way (QuickHook, banjo_renut_select.h): a call for the drawing
// device while SetterHot::plain names it (d3d_native.h) is done here, in the hook itself, with the setter's own body for
// that device (d3d_native_setters.h): one test for everything the general way asks, then the words compared and, when one
// differs, written and marked. The arguments are read as HostToGuestFunction reads them for the hook's function (r3 on; a
// float from f1 on). Any other device, or any switch off its default: false, and the hook's function runs as before.
namespace banjo::renut_gpu {
namespace {
namespace setters = ::renut::gpu::native::setters;
}  // namespace
#define RENUT_QUICK_STATE(state)                                                                         \
  RENUT_QUICK_HOOK(SetRenderStateHook<state>,                                                            \
                   setters::kRenderStateFns<setters::PlainDevice>[state](d, ctx.r4.u32); return true;)
#define RENUT_QUICK_SAMPLER(state)                                                                       \
  RENUT_QUICK_HOOK(SetSamplerStateHook<state>,                                                           \
                   if (ctx.r4.u32 >= setters::kTextureSamplers) [[unlikely]] return false;               \
                   setters::kSamplerStateFns<setters::PlainDevice>[state](d, ctx.r4.u32, ctx.r5.u32);    \
                   return true;)
// The states games set draw by draw; the others are set seldom and stay on the general way alone.
RENUT_QUICK_STATE(10) RENUT_QUICK_STATE(11) RENUT_QUICK_STATE(12) RENUT_QUICK_STATE(13) RENUT_QUICK_STATE(14)
RENUT_QUICK_STATE(15) RENUT_QUICK_STATE(16) RENUT_QUICK_STATE(18) RENUT_QUICK_STATE(19) RENUT_QUICK_STATE(20)
RENUT_QUICK_STATE(21) RENUT_QUICK_STATE(22) RENUT_QUICK_STATE(23) RENUT_QUICK_STATE(24) RENUT_QUICK_STATE(25)
RENUT_QUICK_STATE(26) RENUT_QUICK_STATE(27) RENUT_QUICK_STATE(28) RENUT_QUICK_STATE(29) RENUT_QUICK_STATE(30)
RENUT_QUICK_STATE(31) RENUT_QUICK_STATE(32) RENUT_QUICK_STATE(33) RENUT_QUICK_STATE(34) RENUT_QUICK_STATE(35)
RENUT_QUICK_STATE(50) RENUT_QUICK_STATE(51) RENUT_QUICK_STATE(52) RENUT_QUICK_STATE(53) RENUT_QUICK_STATE(76)
RENUT_QUICK_STATE(96) RENUT_QUICK_STATE(97)
RENUT_QUICK_SAMPLER(0) RENUT_QUICK_SAMPLER(1) RENUT_QUICK_SAMPLER(2) RENUT_QUICK_SAMPLER(4) RENUT_QUICK_SAMPLER(5)
RENUT_QUICK_SAMPLER(6) RENUT_QUICK_SAMPLER(7) RENUT_QUICK_SAMPLER(8) RENUT_QUICK_SAMPLER(9) RENUT_QUICK_SAMPLER(13)
// burnout-nx: a header the game built itself goes in as its shadow, and what is bound is kept alive, as in the hooks above.
namespace native = ::renut::gpu::native;
RENUT_QUICK_HOOK(D3DDevice_SetTexture_hook, const u32 header = native::BurnoutTextureHeader(ctx.r5.u32);
                 if (!setters::PlainSetTexture(d, ctx.r4.u32, header)) return false;
                 if (ctx.r4.u32 < 32) native::BurnoutBind(ctx.r4.u32, header);
                 return true;)
RENUT_QUICK_HOOK(D3DDevice_SetStreamSource_hook,
                 const u32 header = native::BurnoutVertexBufferHeader(ctx.r5.u32);
                 if (!setters::PlainSetStreamSource(d, ctx.r4.u32, header, ctx.r6.u32, ctx.r7.u32)) return false;
                 if (ctx.r4.u32 < 16) native::BurnoutBind(32 + ctx.r4.u32, header);
                 return true;)
RENUT_QUICK_HOOK(D3DDevice_SetIndices_hook, const u32 header = native::BurnoutIndexBufferHeader(ctx.r4.u32);
                 if (!setters::PlainSetIndices(d, header)) return false;
                 native::BurnoutBind(48, header); return true;)
RENUT_QUICK_HOOK(D3DDevice_SetVertexDeclaration_hook,
                 if (d.ChangeW(setters::kVertexDeclaration, ctx.r4.u32) && setters::AsksForRecords())  // port 1831
                   ::renut::gpu::ask_ahead::Declaration(ctx.r4.u32);
                 return true;)
RENUT_QUICK_HOOK(D3DDevice_SetPredication_hook, setters::SetPredication(d.id, d.base, ctx.r4.u32); return true;)
RENUT_QUICK_HOOK(D3DDevice_SetViewport_hook, if (!ctx.r4.u32) [[unlikely]] return false;
                 setters::SetViewportWords(d.id, d.base, d.Guest(ctx.r4.u32)); return true;)
RENUT_QUICK_HOOK(D3DDevice_SetScissorRect_hook, if (!ctx.r4.u32) [[unlikely]] return false;
                 const be_u32 *const r = d.Guest(ctx.r4.u32);
                 setters::SetScissorRect(d, i32(u32(r[0])), i32(u32(r[1])), i32(u32(r[2])), i32(u32(r[3]))); return true;)
RENUT_QUICK_HOOK(D3DDevice_SetRenderTarget_hook, NoteSurfaceHeader(ctx.r5.u32);
                 setters::SetRenderTarget(d.id, d.base, ctx.r4.u32, ctx.r5.u32);
                 if (ctx.r4.u32 < 4) native::BurnoutBind(49 + ctx.r4.u32, ctx.r5.u32);
                 return true;)
RENUT_QUICK_HOOK(D3DDevice_SetDepthStencilSurface_hook, NoteSurfaceHeader(ctx.r4.u32);
                 setters::SetDepthStencilSurface(d.id, d.base, ctx.r4.u32);
                 native::BurnoutBind(53, ctx.r4.u32); return true;)
RENUT_QUICK_HOOK(D3D_SetSurfaceInfo_hook, setters::SetSurfaceInfo(d.id, d.base, ctx.r4.u32); return true;)
}  // namespace banjo::renut_gpu

// Render states, by their index in N&B's table (off_82E506F0).
BANJO_RENUT_HOOK(sub_8237B758, SetRenderStateHook<10>);  // D3DDevice_SetRenderState_ZEnable  // katamari-nx: N&B burnout_unbound_handler_458, render state 10 setter (state tables, this game index 10)  // burnout-nx: was burnout_unbound_handler_194 (render table record 10)
BANJO_RENUT_HOOK(sub_8237B7E0, SetRenderStateHook<11>);  // D3DDevice_SetRenderState_ZFunc  // katamari-nx: N&B burnout_unbound_handler_005, render state 11 setter (state tables, this game index 11)  // burnout-nx: was burnout_unbound_handler_198 (render table record 11)
BANJO_RENUT_HOOK(sub_8237B7A8, SetRenderStateHook<12>);  // D3DDevice_SetRenderState_ZWriteEnable  // katamari-nx: N&B burnout_unbound_handler_460, render state 12 setter (state tables, this game index 12)  // burnout-nx: was burnout_unbound_handler_196 (render table record 12)
BANJO_RENUT_HOOK(sub_8237B0A0, SetRenderStateHook<13>);  // D3DDevice_SetRenderState_FillMode  // katamari-nx: N&B burnout_unbound_handler_079, render state 13 setter (state tables, this game index 13)  // burnout-nx: was burnout_unbound_handler_162 (render table record 13)
BANJO_RENUT_HOOK(sub_8237B068, SetRenderStateHook<14>);  // D3DDevice_SetRenderState_CullMode  // katamari-nx: N&B burnout_unbound_handler_080, render state 14 setter (state tables, this game index 14)  // burnout-nx: was burnout_unbound_handler_160 (render table record 14)
BANJO_RENUT_HOOK(sub_8237B120, SetRenderStateHook<15>);  // D3DDevice_SetRenderState_AlphaBlendEnable  // katamari-nx: N&B burnout_unbound_handler_039, render state 15 setter (state tables, this game index 15)  // burnout-nx: was burnout_unbound_handler_166 (render table record 15)
BANJO_RENUT_HOOK(sub_8237B4F0, SetRenderStateHook<16>);  // D3DDevice_SetRenderState_SeparateAlphaBlendEnable  // katamari-nx: N&B burnout_unbound_handler_038, render state 16 setter (state tables, this game index 16)  // burnout-nx: was burnout_unbound_handler_180 (render table record 16)
BANJO_RENUT_HOOK(sub_8237B638, SetRenderStateHook<17>);  // D3DDevice_SetRenderState_BlendFactor  // katamari-nx: N&B burnout_unbound_handler_061, render state 17 setter (state tables, this game index 17)  // burnout-nx: was burnout_unbound_handler_186 (render table record 17)
BANJO_RENUT_HOOK(sub_8237B258, SetRenderStateHook<18>);  // D3DDevice_SetRenderState_SrcBlend  // katamari-nx: N&B burnout_unbound_handler_051, render state 18 setter (state tables, this game index 18)  // burnout-nx: was burnout_unbound_handler_170 (render table record 18)
BANJO_RENUT_HOOK(sub_8237B2F0, SetRenderStateHook<19>);  // D3DDevice_SetRenderState_DestBlend  // katamari-nx: N&B burnout_unbound_handler_052, render state 19 setter (state tables, this game index 19)  // burnout-nx: was burnout_unbound_handler_172 (render table record 19)
BANJO_RENUT_HOOK(sub_8237B1C0, SetRenderStateHook<20>);  // D3DDevice_SetRenderState_BlendOp  // katamari-nx: N&B burnout_unbound_handler_034, render state 20 setter (state tables, this game index 20)  // burnout-nx: was burnout_unbound_handler_168 (render table record 20)
BANJO_RENUT_HOOK(sub_8237B400, SetRenderStateHook<21>);  // D3DDevice_SetRenderState_SrcBlendAlpha  // katamari-nx: N&B burnout_unbound_handler_055, render state 21 setter (state tables, this game index 21)  // burnout-nx: was burnout_unbound_handler_176 (render table record 21)
BANJO_RENUT_HOOK(sub_8237B478, SetRenderStateHook<22>);  // D3DDevice_SetRenderState_DestBlendAlpha  // katamari-nx: N&B burnout_unbound_handler_026, render state 22 setter (state tables, this game index 22)  // burnout-nx: was burnout_unbound_handler_178 (render table record 22)
BANJO_RENUT_HOOK(sub_8237B388, SetRenderStateHook<23>);  // D3DDevice_SetRenderState_BlendOpAlpha  // katamari-nx: N&B burnout_unbound_handler_025, render state 23 setter (state tables, this game index 23)  // burnout-nx: was burnout_unbound_handler_174 (render table record 23)
BANJO_RENUT_HOOK(sub_8237B0D8, SetRenderStateHook<24>);  // D3DDevice_SetRenderState_AlphaTestEnable  // katamari-nx: N&B burnout_unbound_handler_437, render state 24 setter (state tables, this game index 24)  // burnout-nx: was burnout_unbound_handler_164 (render table record 24)
BANJO_RENUT_HOOK(sub_8237B590, SetRenderStateHook<25>);  // D3DDevice_SetRenderState_AlphaRef  // katamari-nx: N&B burnout_unbound_handler_447, render state 25 setter (state tables, this game index 25)  // burnout-nx: was burnout_unbound_handler_182 (render table record 25)
BANJO_RENUT_HOOK(sub_8237B600, SetRenderStateHook<26>);  // D3DDevice_SetRenderState_AlphaFunc  // katamari-nx: N&B burnout_unbound_handler_449, render state 26 setter (state tables, this game index 26)  // burnout-nx: was burnout_unbound_handler_184 (render table record 26)
BANJO_RENUT_HOOK(sub_8237B828, SetRenderStateHook<27>);  // D3DDevice_SetRenderState_StencilEnable  // katamari-nx: N&B burnout_unbound_handler_463, render state 27 setter (state tables, this game index 27)  // burnout-nx: was burnout_unbound_handler_200 (render table record 27)
BANJO_RENUT_HOOK(sub_8237B878, SetRenderStateHook<28>);  // D3DDevice_SetRenderState_TwoSidedStencilMode  // katamari-nx: N&B burnout_unbound_handler_465, render state 28 setter (state tables, this game index 28)  // burnout-nx: was burnout_unbound_handler_202 (render table record 28)
BANJO_RENUT_HOOK(sub_8237B8F8, SetRenderStateHook<29>);  // D3DDevice_SetRenderState_StencilFail  // katamari-nx: N&B burnout_unbound_handler_469, render state 29 setter (state tables, this game index 29)  // burnout-nx: was burnout_unbound_handler_206 (render table record 29)
BANJO_RENUT_HOOK(sub_8237B940, SetRenderStateHook<30>);  // D3DDevice_SetRenderState_StencilZFail  // katamari-nx: N&B burnout_unbound_handler_471, render state 30 setter (state tables, this game index 30)  // burnout-nx: was burnout_unbound_handler_208 (render table record 30)
BANJO_RENUT_HOOK(sub_8237B988, SetRenderStateHook<31>);  // D3DDevice_SetRenderState_StencilPass  // katamari-nx: N&B burnout_unbound_handler_473, render state 31 setter (state tables, this game index 31)  // burnout-nx: was burnout_unbound_handler_210 (render table record 31)
BANJO_RENUT_HOOK(sub_8237B8C0, SetRenderStateHook<32>);  // D3DDevice_SetRenderState_StencilFunc  // katamari-nx: N&B burnout_unbound_handler_467, render state 32 setter (state tables, this game index 32)  // burnout-nx: was burnout_unbound_handler_204 (render table record 32)
BANJO_RENUT_HOOK(sub_8237BAC0, SetRenderStateHook<33>);  // D3DDevice_SetRenderState_StencilRef  // katamari-nx: N&B burnout_unbound_handler_483, render state 33 setter (state tables, this game index 33)  // burnout-nx: was burnout_unbound_handler_220 (render table record 33)
BANJO_RENUT_HOOK(sub_8237BAE8, SetRenderStateHook<34>);  // D3DDevice_SetRenderState_StencilMask  // katamari-nx: N&B burnout_unbound_handler_485, render state 34 setter (state tables, this game index 34)  // burnout-nx: was burnout_unbound_handler_222 (render table record 34)
BANJO_RENUT_HOOK(sub_8237BB10, SetRenderStateHook<35>);  // D3DDevice_SetRenderState_StencilWriteMask  // katamari-nx: N&B burnout_unbound_handler_487, render state 35 setter (state tables, this game index 35)  // burnout-nx: was burnout_unbound_handler_224 (render table record 35)
BANJO_RENUT_HOOK(sub_8237B9F8, SetRenderStateHook<36>);  // D3DDevice_SetRenderState_CCWStencilFail  // katamari-nx: N&B burnout_unbound_handler_477, render state 36 setter (state tables, this game index 36)  // burnout-nx: was burnout_unbound_handler_214 (render table record 36)
BANJO_RENUT_HOOK(sub_8237BA40, SetRenderStateHook<37>);  // D3DDevice_SetRenderState_CCWStencilZFail  // katamari-nx: N&B burnout_unbound_handler_479, render state 37 setter (state tables, this game index 37)  // burnout-nx: was burnout_unbound_handler_216 (render table record 37)
BANJO_RENUT_HOOK(sub_8237BA88, SetRenderStateHook<38>);  // D3DDevice_SetRenderState_CCWStencilPass  // katamari-nx: N&B burnout_unbound_handler_481, render state 38 setter (state tables, this game index 38)  // burnout-nx: was burnout_unbound_handler_218 (render table record 38)
BANJO_RENUT_HOOK(sub_8237B9C0, SetRenderStateHook<39>);  // D3DDevice_SetRenderState_CCWStencilFunc  // katamari-nx: N&B burnout_unbound_handler_475, render state 39 setter (state tables, this game index 39)  // burnout-nx: was burnout_unbound_handler_212 (render table record 39)
BANJO_RENUT_HOOK(sub_8237BB38, SetRenderStateHook<40>);  // D3DDevice_SetRenderState_CCWStencilRef  // katamari-nx: N&B burnout_unbound_handler_489, render state 40 setter (state tables, this game index 40)  // burnout-nx: was burnout_unbound_handler_226 (render table record 40)
BANJO_RENUT_HOOK(sub_8237BB60, SetRenderStateHook<41>);  // D3DDevice_SetRenderState_CCWStencilMask  // katamari-nx: N&B burnout_unbound_handler_491, render state 41 setter (state tables, this game index 41)  // burnout-nx: was burnout_unbound_handler_228 (render table record 41)
BANJO_RENUT_HOOK(sub_8237BB88, SetRenderStateHook<42>);  // D3DDevice_SetRenderState_CCWStencilWriteMask  // katamari-nx: N&B burnout_unbound_handler_493, render state 42 setter (state tables, this game index 42)  // burnout-nx: was burnout_unbound_handler_230 (render table record 42)
BANJO_RENUT_HOOK(sub_8237BBB0, SetRenderStateHook<43>);  // D3DDevice_SetRenderState_ClipPlaneEnable  // katamari-nx: N&B burnout_unbound_handler_081, render state 43 setter (state tables, this game index 43)  // burnout-nx: was burnout_unbound_handler_232 (render table record 43)
BANJO_RENUT_HOOK(sub_8237BEF8, SetRenderStateHook<44>);  // D3DDevice_SetRenderState_PointSize  // katamari-nx: N&B burnout_unbound_handler_514, render state 44 setter (state tables, this game index 44)  // burnout-nx: was burnout_unbound_handler_253 (render table record 44)
BANJO_RENUT_HOOK(sub_8237BF50, SetRenderStateHook<45>);  // D3DDevice_SetRenderState_PointSizeMin  // katamari-nx: N&B burnout_unbound_handler_516, render state 45 setter (state tables, this game index 45)  // burnout-nx: was burnout_unbound_handler_255 (render table record 45)
BANJO_RENUT_HOOK(sub_8237BEE8, SetRenderStateHook<46>);  // D3DDevice_SetRenderState_PointSpriteEnable  // katamari-nx: N&B burnout_unbound_handler_512, render state 46 setter (state tables, this game index 46)  // burnout-nx: was burnout_unbound_handler_251 (render table record 46)
BANJO_RENUT_HOOK(sub_8237BFA0, SetRenderStateHook<47>);  // D3DDevice_SetRenderState_PointSizeMax  // katamari-nx: N&B burnout_unbound_handler_056, render state 47 setter (state tables, this game index 47)  // burnout-nx: was burnout_unbound_handler_257 (render table record 47)
BANJO_RENUT_HOOK(sub_8237BD60, SetRenderStateHook<48>);  // D3DDevice_SetRenderState_MultiSampleAntiAlias  // katamari-nx: N&B burnout_unbound_handler_501, render state 48 setter (state tables, this game index 48)  // burnout-nx: was burnout_unbound_handler_239 (render table record 48)
BANJO_RENUT_HOOK(sub_8237BD98, SetRenderStateHook<49>);  // D3DDevice_SetRenderState_MultiSampleMask  // katamari-nx: N&B burnout_unbound_handler_503, render state 49 setter (state tables, this game index 49)  // burnout-nx: was burnout_unbound_handler_241 (render table record 49)
BANJO_RENUT_HOOK(sub_8237DDC0, SetRenderStateHook<50>);  // D3DDevice_SetRenderState_ScissorTestEnable  // katamari-nx: N&B burnout_unbound_handler_496, render state 50 setter (state tables, this game index 50)  // burnout-nx: was burnout_unbound_handler_389 (render table record 50)
BANJO_RENUT_HOOK(sub_8237BBF8, SetRenderStateHook<51>);  // D3DDevice_SetRenderState_SlopeScaleDepthBias  // katamari-nx: N&B burnout_unbound_handler_498, render state 51 setter (state tables, this game index 51)  // burnout-nx: was burnout_unbound_handler_235 (render table record 51)
BANJO_RENUT_HOOK(sub_8237BCB8, SetRenderStateHook<52>);  // D3DDevice_SetRenderState_DepthBias  // katamari-nx: N&B burnout_unbound_handler_004, render state 52 setter (state tables, this game index 52)  // burnout-nx: was burnout_unbound_handler_237 (render table record 52)
BANJO_RENUT_HOOK(sub_8237BDC8, SetRenderStateHook<53>);  // D3DDevice_SetRenderState_ColorWriteEnable  // katamari-nx: N&B burnout_unbound_handler_003, render state 53 setter (state tables, this game index 53)  // burnout-nx: was burnout_unbound_handler_243 (render table record 53)
BANJO_RENUT_HOOK(sub_8237BE10, SetRenderStateHook<54>);  // D3DDevice_SetRenderState_ColorWriteEnable1  // katamari-nx: N&B burnout_unbound_handler_506, render state 54 setter (state tables, this game index 54)  // burnout-nx: was burnout_unbound_handler_245 (render table record 54)
BANJO_RENUT_HOOK(sub_8237BE58, SetRenderStateHook<55>);  // D3DDevice_SetRenderState_ColorWriteEnable2  // katamari-nx: N&B burnout_unbound_handler_508, render state 55 setter (state tables, this game index 55)  // burnout-nx: was burnout_unbound_handler_247 (render table record 55)
BANJO_RENUT_HOOK(sub_8237BEA0, SetRenderStateHook<56>);  // D3DDevice_SetRenderState_ColorWriteEnable3  // katamari-nx: N&B burnout_unbound_handler_510, render state 56 setter (state tables, this game index 56)  // burnout-nx: was burnout_unbound_handler_249 (render table record 56)
BANJO_RENUT_HOOK(sub_8237C740, SetRenderStateHook<57>);  // D3DDevice_SetRenderState_TessellationMode  // katamari-nx: N&B burnout_unbound_handler_564, render state 57 setter (state tables, this game index 57)  // burnout-nx: was burnout_unbound_handler_305 (render table record 58)
BANJO_RENUT_HOOK(sub_8237C6E0, SetRenderStateHook<58>);  // D3DDevice_SetRenderState_MinTessellationLevel  // katamari-nx: N&B burnout_unbound_handler_560, render state 58 setter (state tables, this game index 58)  // burnout-nx: was burnout_unbound_handler_301 (render table record 59)
BANJO_RENUT_HOOK(sub_8237C710, SetRenderStateHook<59>);  // D3DDevice_SetRenderState_MaxTessellationLevel  // katamari-nx: N&B burnout_unbound_handler_562, render state 59 setter (state tables, this game index 59)  // burnout-nx: was burnout_unbound_handler_303 (render table record 60)
BANJO_RENUT_HOOK(sub_8237BFF0, SetRenderStateHook<60>);  // D3DDevice_SetRenderState_Wrap0  // katamari-nx: N&B burnout_unbound_handler_519, render state 60 setter (state tables, this game index 60)  // burnout-nx: was burnout_unbound_handler_259 (render table record 61)
BANJO_RENUT_HOOK(sub_8237C020, SetRenderStateHook<61>);  // D3DDevice_SetRenderState_Wrap1  // katamari-nx: N&B burnout_unbound_handler_520, render state 61 setter (state tables, this game index 61)  // burnout-nx: was burnout_unbound_handler_260 (render table record 62)
BANJO_RENUT_HOOK(sub_8237C050, SetRenderStateHook<62>);  // D3DDevice_SetRenderState_Wrap2  // katamari-nx: N&B burnout_unbound_handler_521, render state 62 setter (state tables, this game index 62)  // burnout-nx: was burnout_unbound_handler_261 (render table record 63)
BANJO_RENUT_HOOK(sub_8237C080, SetRenderStateHook<63>);  // D3DDevice_SetRenderState_Wrap3  // katamari-nx: N&B burnout_unbound_handler_522, render state 63 setter (state tables, this game index 63)  // burnout-nx: was burnout_unbound_handler_262 (render table record 64)
BANJO_RENUT_HOOK(sub_8237C0B0, SetRenderStateHook<64>);  // D3DDevice_SetRenderState_Wrap4  // katamari-nx: N&B burnout_unbound_handler_523, render state 64 setter (state tables, this game index 64)  // burnout-nx: was burnout_unbound_handler_263 (render table record 65)
BANJO_RENUT_HOOK(sub_8237C0E0, SetRenderStateHook<65>);  // D3DDevice_SetRenderState_Wrap5  // katamari-nx: N&B burnout_unbound_handler_524, render state 65 setter (state tables, this game index 65)  // burnout-nx: was burnout_unbound_handler_264 (render table record 66)
BANJO_RENUT_HOOK(sub_8237C110, SetRenderStateHook<66>);  // D3DDevice_SetRenderState_Wrap6  // katamari-nx: N&B burnout_unbound_handler_525, render state 66 setter (state tables, this game index 66)  // burnout-nx: was burnout_unbound_handler_265 (render table record 67)
BANJO_RENUT_HOOK(sub_8237C140, SetRenderStateHook<67>);  // D3DDevice_SetRenderState_Wrap7  // katamari-nx: N&B burnout_unbound_handler_526, render state 67 setter (state tables, this game index 67)  // burnout-nx: was burnout_unbound_handler_266 (render table record 68)
BANJO_RENUT_HOOK(sub_8237C168, SetRenderStateHook<68>);  // D3DDevice_SetRenderState_Wrap8  // katamari-nx: N&B burnout_unbound_handler_527, render state 68 setter (state tables, this game index 68)  // burnout-nx: was burnout_unbound_handler_267 (render table record 69)
BANJO_RENUT_HOOK(sub_8237C198, SetRenderStateHook<69>);  // D3DDevice_SetRenderState_Wrap9  // katamari-nx: N&B burnout_unbound_handler_528, render state 69 setter (state tables, this game index 69)  // burnout-nx: was burnout_unbound_handler_268 (render table record 70)
BANJO_RENUT_HOOK(sub_8237C1C8, SetRenderStateHook<70>);  // D3DDevice_SetRenderState_Wrap10  // katamari-nx: N&B burnout_unbound_handler_529, render state 70 setter (state tables, this game index 70)  // burnout-nx: was burnout_unbound_handler_269 (render table record 71)
BANJO_RENUT_HOOK(sub_8237C1F8, SetRenderStateHook<71>);  // D3DDevice_SetRenderState_Wrap11  // katamari-nx: N&B burnout_unbound_handler_530, render state 71 setter (state tables, this game index 71)  // burnout-nx: was burnout_unbound_handler_270 (render table record 72)
BANJO_RENUT_HOOK(sub_8237C228, SetRenderStateHook<72>);  // D3DDevice_SetRenderState_Wrap12  // katamari-nx: N&B burnout_unbound_handler_531, render state 72 setter (state tables, this game index 72)  // burnout-nx: was burnout_unbound_handler_271 (render table record 73)
BANJO_RENUT_HOOK(sub_8237C258, SetRenderStateHook<73>);  // D3DDevice_SetRenderState_Wrap13  // katamari-nx: N&B burnout_unbound_handler_532, render state 73 setter (state tables, this game index 73)  // burnout-nx: was burnout_unbound_handler_272 (render table record 74)
BANJO_RENUT_HOOK(sub_8237C288, SetRenderStateHook<74>);  // D3DDevice_SetRenderState_Wrap14  // katamari-nx: N&B burnout_unbound_handler_533, render state 74 setter (state tables, this game index 74)  // burnout-nx: was burnout_unbound_handler_273 (render table record 75)
BANJO_RENUT_HOOK(sub_8237C2B8, SetRenderStateHook<75>);  // D3DDevice_SetRenderState_Wrap15  // katamari-nx: N&B burnout_unbound_handler_534, render state 75 setter (state tables, this game index 75)  // burnout-nx: was burnout_unbound_handler_274 (render table record 76)
BANJO_RENUT_HOOK(sub_8237C3A0, SetRenderStateHook<76>);  // D3DDevice_SetRenderState_ViewportEnable  // katamari-nx: N&B burnout_unbound_handler_007, render state 76 setter (state tables, this game index 76)  // burnout-nx: was burnout_unbound_handler_291 (render table record 77)
BANJO_RENUT_HOOK(sub_8237C400, SetRenderStateHook<77>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable  // katamari-nx: N&B burnout_unbound_handler_552, render state 77 setter (state tables, this game index 77)  // burnout-nx: was burnout_unbound_handler_293 (render table record 78)
BANJO_RENUT_HOOK(sub_8237C4B8, SetRenderStateHook<78>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable1  // katamari-nx: N&B burnout_unbound_handler_554, render state 78 setter (state tables, this game index 78)  // burnout-nx: was burnout_unbound_handler_295 (render table record 79)
BANJO_RENUT_HOOK(sub_8237C570, SetRenderStateHook<79>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable2  // katamari-nx: N&B burnout_unbound_handler_556, render state 79 setter (state tables, this game index 79)  // burnout-nx: was burnout_unbound_handler_297 (render table record 80)
BANJO_RENUT_HOOK(sub_8237C628, SetRenderStateHook<80>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable3  // katamari-nx: N&B burnout_unbound_handler_558, render state 80 setter (state tables, this game index 80)  // burnout-nx: was burnout_unbound_handler_299 (render table record 81)
BANJO_RENUT_HOOK(sub_8237C770, SetRenderStateHook<81>);  // D3DDevice_SetRenderState_HalfPixelOffset  // katamari-nx: N&B burnout_unbound_handler_566, render state 81 setter (state tables, this game index 81)  // burnout-nx: was burnout_unbound_handler_307 (render table record 82)
BANJO_RENUT_HOOK(sub_8237C7A8, SetRenderStateHook<82>);  // D3DDevice_SetRenderState_PrimitiveResetEnable  // katamari-nx: N&B burnout_unbound_handler_568, render state 82 setter (state tables, this game index 82)  // burnout-nx: was burnout_unbound_handler_309 (render table record 83)
BANJO_RENUT_HOOK(sub_8237C7E0, SetRenderStateHook<83>);  // D3DDevice_SetRenderState_PrimitiveResetIndex  // katamari-nx: N&B burnout_unbound_handler_570, render state 83 setter (state tables, this game index 83)  // burnout-nx: was burnout_unbound_handler_311 (render table record 84)
BANJO_RENUT_HOOK(sub_8237C808, SetRenderStateHook<84>);  // D3DDevice_SetRenderState_AlphaToMaskEnable  // katamari-nx: N&B burnout_unbound_handler_572, render state 84 setter (state tables, this game index 84)  // burnout-nx: was burnout_unbound_handler_313 (render table record 85)
BANJO_RENUT_HOOK(sub_8237C840, SetRenderStateHook<85>);  // D3DDevice_SetRenderState_AlphaToMaskOffsets  // katamari-nx: N&B burnout_unbound_handler_574, render state 85 setter (state tables, this game index 85)  // burnout-nx: was burnout_unbound_handler_315 (render table record 86)
BANJO_RENUT_HOOK(sub_8237C880, SetRenderStateHook<86>);  // D3DDevice_SetRenderState_GuardBand_X  // katamari-nx: N&B burnout_unbound_handler_576, render state 86 setter (state tables, this game index 86)  // burnout-nx: was burnout_unbound_handler_317 (render table record 87)
BANJO_RENUT_HOOK(sub_8237C8B0, SetRenderStateHook<87>);  // D3DDevice_SetRenderState_GuardBand_Y  // katamari-nx: N&B burnout_unbound_handler_578, render state 87 setter (state tables, this game index 87)  // burnout-nx: was burnout_unbound_handler_319 (render table record 88)
BANJO_RENUT_HOOK(sub_8237C8E0, SetRenderStateHook<88>);  // D3DDevice_SetRenderState_DiscardBand_X  // katamari-nx: N&B burnout_unbound_handler_580, render state 88 setter (state tables, this game index 88)  // burnout-nx: was burnout_unbound_handler_321 (render table record 89)
BANJO_RENUT_HOOK(sub_8237C910, SetRenderStateHook<89>);  // D3DDevice_SetRenderState_DiscardBand_Y  // katamari-nx: N&B burnout_unbound_handler_582, render state 89 setter (state tables, this game index 89)  // burnout-nx: was burnout_unbound_handler_323 (render table record 90)
BANJO_RENUT_HOOK(sub_8237C940, SetRenderStateHook<90>);  // D3DDevice_SetRenderState_HiStencilEnable  // katamari-nx: N&B burnout_unbound_handler_587, render state 90 setter (state tables, this game index 90)  // burnout-nx: was burnout_unbound_handler_329 (render table record 91)
BANJO_RENUT_HOOK(sub_8237C978, SetRenderStateHook<91>);  // D3DDevice_SetRenderState_HiStencilWriteEnable  // katamari-nx: N&B burnout_unbound_handler_589, render state 91 setter (state tables, this game index 91)  // burnout-nx: was burnout_unbound_handler_331 (render table record 92)
BANJO_RENUT_HOOK(sub_8237C9B0, SetRenderStateHook<92>);  // D3DDevice_SetRenderState_HiStencilFunc  // katamari-nx: N&B burnout_unbound_handler_591, render state 92 setter (state tables, this game index 92)  // burnout-nx: was burnout_unbound_handler_333 (render table record 93)
BANJO_RENUT_HOOK(sub_8237C9E8, SetRenderStateHook<93>);  // D3DDevice_SetRenderState_HiStencilRef  // katamari-nx: N&B burnout_unbound_handler_593, render state 93 setter (state tables, this game index 93)  // burnout-nx: was burnout_unbound_handler_335 (render table record 94)
BANJO_RENUT_HOOK(sub_8237CA10, SetRenderStateHook<94>);  // D3DDevice_SetRenderState_PresentInterval  // katamari-nx: N&B burnout_unbound_handler_595, render state 94 setter (state tables, this game index 94)  // burnout-nx: was burnout_unbound_handler_337 (render table record 95)
BANJO_RENUT_HOOK(sub_8237CA20, SetRenderStateHook<95>);  // D3DDevice_SetRenderState_PresentImmediateThreshold  // katamari-nx: N&B burnout_unbound_handler_597, render state 95 setter (state tables, this game index 95)  // burnout-nx: was burnout_unbound_handler_339 (render table record 96)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_325, SetRenderStateHook<96>);  // D3DDevice_SetRenderState_HiZEnable  // katamari-nx: N&B burnout_unbound_handler_584, render state 96 setter (state tables, this game index 96)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_327, SetRenderStateHook<97>);  // D3DDevice_SetRenderState_HiZWriteEnable  // katamari-nx: N&B burnout_unbound_handler_075, render state 97 setter (state tables, this game index 97)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_188, SetRenderStateHook<98>);  // D3DDevice_SetRenderState_LastPixel  // katamari-nx: N&B burnout_unbound_handler_452, render state 98 setter (state tables, this game index 98)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_190, SetRenderStateHook<99>);  // D3DDevice_SetRenderState_LineWidth  // katamari-nx: N&B burnout_unbound_handler_454, render state 99 setter (state tables, this game index 99)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_192, SetRenderStateHook<100>);  // D3DDevice_SetRenderState_Buffer2Frames  // katamari-nx: N&B burnout_unbound_handler_456, render state 100 setter (state tables, this game index 100)

// Sampler states, by their index in N&B's table (off_82E50BD0).
BANJO_RENUT_HOOK(sub_8237D180, SetSamplerStateHook<0>);  // D3DDevice_SetSamplerState_AddressU  // katamari-nx: N&B burnout_unbound_handler_067, sampler state 0 setter (state tables, this game index 0)  // burnout-nx: was burnout_unbound_handler_365 (sampler table record 0)
BANJO_RENUT_HOOK(sub_8237D1D0, SetSamplerStateHook<1>);  // D3DDevice_SetSamplerState_AddressV  // katamari-nx: N&B burnout_unbound_handler_019, sampler state 1 setter (state tables, this game index 1)  // burnout-nx: was burnout_unbound_handler_367 (sampler table record 1)
BANJO_RENUT_HOOK(sub_8237D220, SetSamplerStateHook<2>);  // D3DDevice_SetSamplerState_AddressW  // katamari-nx: N&B burnout_unbound_handler_621, sampler state 2 setter (state tables, this game index 2)  // burnout-nx: was burnout_unbound_handler_369 (sampler table record 2)
BANJO_RENUT_HOOK(sub_8237D110, SetSamplerStateHook<3>);  // D3DDevice_SetSamplerState_BorderColor  // katamari-nx: N&B burnout_unbound_handler_617, sampler state 3 setter (state tables, this game index 3)  // burnout-nx: was burnout_unbound_handler_363 (sampler table record 3)
BANJO_RENUT_HOOK(sub_8237CBD0, SetSamplerStateHook<4>);  // D3DDevice_SetSamplerState_MagFilter  // katamari-nx: N&B burnout_unbound_handler_047, sampler state 4 setter (state tables, this game index 4)  // burnout-nx: was burnout_unbound_handler_345 (sampler table record 4)
BANJO_RENUT_HOOK(sub_8237CA40, SetSamplerStateHook<5>);  // D3DDevice_SetSamplerState_MinFilter  // katamari-nx: N&B burnout_unbound_handler_048, sampler state 5 setter (state tables, this game index 5)  // burnout-nx: was burnout_unbound_handler_341 (sampler table record 5)
BANJO_RENUT_HOOK(sub_8237CD60, SetSamplerStateHook<6>);  // D3DDevice_SetSamplerState_MipFilter  // katamari-nx: N&B burnout_unbound_handler_078, sampler state 6 setter (state tables, this game index 6)  // burnout-nx: was burnout_unbound_handler_349 (sampler table record 6)
BANJO_RENUT_HOOK(sub_8237CF70, SetSamplerStateHook<7>);  // D3DDevice_SetSamplerState_MipMapLodBias  // katamari-nx: N&B burnout_unbound_handler_612, sampler state 7 setter (state tables, this game index 7)  // burnout-nx: was burnout_unbound_handler_357 (sampler table record 7)
BANJO_RENUT_HOOK(sub_8237D010, SetSamplerStateHook<8>);  // D3DDevice_SetSamplerState_MaxMipLevel  // katamari-nx: N&B burnout_unbound_handler_050, sampler state 8 setter (state tables, this game index 8)  // burnout-nx: was burnout_unbound_handler_359 (sampler table record 8)
BANJO_RENUT_HOOK(sub_8237CE50, SetSamplerStateHook<9>);  // D3DDevice_SetSamplerState_MaxAnisotropy  // katamari-nx: N&B burnout_unbound_handler_608, sampler state 9 setter (state tables, this game index 9)  // burnout-nx: was burnout_unbound_handler_353 (sampler table record 9)
BANJO_RENUT_HOOK(sub_8237CCC8, SetSamplerStateHook<10>);  // D3DDevice_SetSamplerState_MagFilterZ  // katamari-nx: N&B burnout_unbound_handler_603, sampler state 10 setter (state tables, this game index 10)  // burnout-nx: was burnout_unbound_handler_347 (sampler table record 10)
BANJO_RENUT_HOOK(sub_8237CB38, SetSamplerStateHook<11>);  // D3DDevice_SetSamplerState_MinFilterZ  // katamari-nx: N&B burnout_unbound_handler_600, sampler state 11 setter (state tables, this game index 11)  // burnout-nx: was burnout_unbound_handler_343 (sampler table record 11)
BANJO_RENUT_HOOK(sub_8237CDB8, SetSamplerStateHook<12>);  // D3DDevice_SetSamplerState_SeparateZFilterEnable  // katamari-nx: N&B burnout_unbound_handler_606, sampler state 12 setter (state tables, this game index 12)  // burnout-nx: was burnout_unbound_handler_351 (sampler table record 12)
BANJO_RENUT_HOOK(sub_8237D090, SetSamplerStateHook<13>);  // D3DDevice_SetSamplerState_MinMipLevel  // katamari-nx: N&B burnout_unbound_handler_615, sampler state 13 setter (state tables, this game index 13)  // burnout-nx: was burnout_unbound_handler_361 (sampler table record 13)
BANJO_RENUT_HOOK(sub_8237D270, SetSamplerStateHook<14>);  // D3DDevice_SetSamplerState_TrilinearThreshold  // katamari-nx: N&B burnout_unbound_handler_623, sampler state 14 setter (state tables, this game index 14)  // burnout-nx: was burnout_unbound_handler_371 (sampler table record 14)
BANJO_RENUT_HOOK(sub_8237CEC8, SetSamplerStateHook<15>);  // D3DDevice_SetSamplerState_AnisotropyBias  // katamari-nx: N&B burnout_unbound_handler_610, sampler state 15 setter (state tables, this game index 15)  // burnout-nx: was burnout_unbound_handler_355 (sampler table record 15)
BANJO_RENUT_HOOK(sub_8237D2C8, SetSamplerStateHook<16>);  // D3DDevice_SetSamplerState_HGradientExpBias  // katamari-nx: N&B burnout_unbound_handler_625, sampler state 16 setter (state tables, this game index 16)  // burnout-nx: was burnout_unbound_handler_373 (sampler table record 16)
BANJO_RENUT_HOOK(sub_8237D320, SetSamplerStateHook<17>);  // D3DDevice_SetSamplerState_VGradientExpBias  // katamari-nx: N&B burnout_unbound_handler_627, sampler state 17 setter (state tables, this game index 17)  // burnout-nx: was burnout_unbound_handler_375 (sampler table record 17)
BANJO_RENUT_HOOK(sub_8237D378, SetSamplerStateHook<18>);  // D3DDevice_SetSamplerState_WhiteBorderColorW  // katamari-nx: N&B burnout_unbound_handler_629, sampler state 18 setter (state tables, this game index 18)  // burnout-nx: was burnout_unbound_handler_377 (sampler table record 18)
BANJO_RENUT_HOOK(sub_8237D3D0, SetSamplerStateHook<19>);  // D3DDevice_SetSamplerState_PointBorderEnable  // katamari-nx: N&B burnout_unbound_handler_631, sampler state 19 setter (state tables, this game index 19)  // burnout-nx: was burnout_unbound_handler_379 (sampler table record 19)

BANJO_RENUT_HOOK(sub_82380388, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture  // katamari-nx: N&B burnout_unbound_handler_049, signature 0.82 (next 0.39)  // burnout-nx: was burnout_unbound_handler_128 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_089, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture_Inline  // katamari-nx: N&B burnout_unbound_handler_703, signature 1.00 (next 0.71)
BANJO_RENUT_HOOK(sub_8237D790, D3DDevice_SetStreamSource_hook);  // D3DDevice_SetStreamSource  // katamari-nx: N&B burnout_unbound_handler_037, signature 0.83 (next 0.38)  // burnout-nx: was burnout_unbound_handler_382 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237D890, D3DDevice_SetIndices_hook);  // D3DDevice_SetIndices  // katamari-nx: N&B burnout_unbound_handler_020, signature 0.76 (next 0.34)  // burnout-nx: was burnout_unbound_handler_384 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237AD28, D3DDevice_SetVertexDeclaration_hook);  // D3DDevice_SetVertexDeclaration  // katamari-nx: N&B burnout_unbound_handler_006, D3DDevice_SetVertexDeclaration: 5 instructions, VertexDeclaration +11812 (N&B +11824); sig 0.67/0.43  // burnout-nx: was burnout_unbound_handler_136 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237D520, D3DDevice_SetViewport_hook);  // D3DDevice_SetViewport  // katamari-nx: N&B burnout_unbound_handler_030, D3DDevice_SetViewport: sig 0.63/0.30  // burnout-nx: was burnout_unbound_handler_390 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_388, D3D_SetViewport_hook);  // D3D_SetViewport  // katamari-nx: N&B burnout_unbound_handler_031, D3D_SetViewport: sig 0.64/0.27
BANJO_RENUT_HOOK(sub_8237D430, D3DDevice_SetScissorRect_hook);  // D3DDevice_SetScissorRect  // katamari-nx: N&B burnout_unbound_handler_032, D3DDevice_SetScissorRect: Present's tail calls it; sig 0.49/0.24  // burnout-nx: was burnout_unbound_handler_381 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_159, D3D_SetSurfaceClip_hook);  // D3D_SetSurfaceClip  // katamari-nx: N&B burnout_unbound_handler_033, signature 0.83 (next 0.37)
BANJO_RENUT_HOOK(sub_8237DDD0, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget  // katamari-nx: N&B burnout_unbound_handler_064, D3DDevice_SetRenderTarget: InitializePresentationParameters calls it after CreateSurface, as N&B's; sig 0.62/0.31  // burnout-nx: was burnout_unbound_handler_392 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237E138, D3DDevice_SetDepthStencilSurface_hook);  // D3DDevice_SetDepthStencilSurface  // katamari-nx: N&B burnout_unbound_handler_066, D3DDevice_SetDepthStencilSurface: likewise after the depth surface; sig 0.71/0.30  // burnout-nx: was burnout_unbound_handler_393 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_391, D3D_SetSurfaceInfo_hook);  // D3D_SetSurfaceInfo  // katamari-nx: N&B burnout_unbound_handler_065, D3D_SetSurfaceInfo: sig 0.57/0.19; full viewport 0x820FAEB4
BANJO_RENUT_HOOK(sub_82383588, D3DDevice_SetPredication_hook);  // D3DDevice_SetPredication  // katamari-nx: N&B burnout_unbound_handler_040, D3DDevice_SetPredication: sig 0.69 (SetCommandBufferPredication's best is the same function at 0.63: XDK 2.0.5632 has one)  // burnout-nx: was burnout_unbound_handler_416 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK_SHARED(burnout_unbound_handler_688, D3DDevice_SetCommandBufferPredication_hook);  // D3DDevice_SetCommandBufferPredication  // katamari-nx: not hooked (D3DDevice_SetCommandBufferPredication: see SetPredication)
BANJO_RENUT_HOOK(sub_8237AAB0, D3DDevice_SetShaderGPRAllocation_hook);  // D3DDevice_SetShaderGPRAllocation  // katamari-nx: N&B burnout_unbound_handler_027, signature 0.78 (next 0.30)  // burnout-nx: was burnout_unbound_handler_138 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_129, D3D_CleanupGprAllocationSetup_hook);  // D3D_CleanupGprAllocationSetup  // katamari-nx: N&B burnout_unbound_handler_641, signature 0.98 (next 0.13)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_410, D3DDevice_SetScreenExtentQueryMode_hook);  // D3DDevice_SetScreenExtentQueryMode  // katamari-nx: N&B burnout_unbound_handler_691, signature 1.00 (next 0.75)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_099, D3DDevice_UnsetAll_hook);  // D3DDevice_UnsetAll  // katamari-nx: N&B burnout_unbound_handler_433, signature 0.81 (next 0.34)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_387, D3D_ResetAllState_hook);  // D3D_ResetAllState  // katamari-nx: N&B burnout_unbound_handler_073, D3D_ResetAllState: sig 0.73/0.33; the device init burnout_unbound_handler_406 calls it last
BANJO_RENUT_UNHOOKED_HOOK_SHARED(burnout_unbound_handler_432, D3D_InvalidateConstants_hook);  // D3D_InvalidateConstants  // katamari-nx: not hooked (D3D_InvalidateConstants: ambiguous (0.65 / 0.61))
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_401, D3DDevice_BlockUntilIdle_hook);  // D3DDevice_BlockUntilIdle  // katamari-nx: N&B burnout_unbound_handler_684, signature 0.87 (next 0.63)
// Through a thunk (j_D3DDevice_SetRenderTarget 0x82636EC8).
BANJO_RENUT_HOOK(sub_8237E308, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget_Thunk  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_424 1.00, next 1.00))  // burnout-nx: was burnout_unbound_handler_634 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237D910, D3DDevice_GetRenderTarget_hook);  // D3DDevice_GetRenderTarget  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_090 0.63, next 0.63))  // burnout-nx: was burnout_unbound_handler_635 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237D958, D3DDevice_GetDepthStencilSurface_hook);  // D3DDevice_GetDepthStencilSurface  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_090 0.69, next 0.69))  // burnout-nx: was burnout_unbound_handler_636 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237D830, D3DDevice_GetStreamSource_hook);  // D3DDevice_GetStreamSource  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_383 0.56, next 0.42))  // burnout-nx: was burnout_unbound_handler_633 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237D768, D3DDevice_GetViewport_hook);  // D3DDevice_GetViewport  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_187 0.20, next 0.11))  // burnout-nx: was burnout_unbound_handler_062 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_639, D3DDevice_SetClipPlane_hook);  // D3DDevice_SetClipPlane  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_139 0.34, next 0.33))
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_640, D3DDevice_SetVertexFetchConstant_hook);  // D3DDevice_SetVertexFetchConstant  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_383 0.38, next 0.29))
BANJO_RENUT_HOOK(sub_8237A318, D3DDevice_SetVertexShaderConstantB_hook);  // D3DDevice_SetVertexShaderConstantB  // katamari-nx: N&B burnout_unbound_handler_028, signature 0.84 (next 0.77)  // burnout-nx: was burnout_unbound_handler_130 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237A370, D3DDevice_SetPixelShaderConstantB_hook);  // D3DDevice_SetPixelShaderConstantB  // katamari-nx: N&B burnout_unbound_handler_057, signature 0.84 (next 0.77)  // burnout-nx: was burnout_unbound_handler_131 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237A3C8, D3DDevice_SetVertexShaderConstantI_hook);  // D3DDevice_SetVertexShaderConstantI  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_132 0.33, next 0.33))  // burnout-nx: was burnout_unbound_handler_642 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237A418, D3DDevice_SetPixelShaderConstantI_hook);  // D3DDevice_SetPixelShaderConstantI  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_132 0.33, next 0.33))  // burnout-nx: was burnout_unbound_handler_643 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_680, D3DDevice_EndIndexedVertices_hook);  // D3DDevice_EndIndexedVertices  // katamari-nx: not hooked (signature too weak or ambiguous (burnout_unbound_handler_422 0.63, next 0.31))

// Render state getters, by their index in N&B's table (off_82E506F0, field 0).
BANJO_RENUT_HOOK(sub_8237B7A0, GetRenderStateHook<10>);  // D3DDevice_GetRenderState_ZEnable  // katamari-nx: N&B burnout_unbound_handler_459, render state 10 getter (state tables, this game index 10)  // burnout-nx: was burnout_unbound_handler_195 (render table record 10)
BANJO_RENUT_HOOK(sub_8237B818, GetRenderStateHook<11>);  // D3DDevice_GetRenderState_ZFunc  // katamari-nx: N&B burnout_unbound_handler_462, render state 11 getter (state tables, this game index 11)  // burnout-nx: was burnout_unbound_handler_199 (render table record 11)
BANJO_RENUT_HOOK(sub_8237B7D0, GetRenderStateHook<12>);  // D3DDevice_GetRenderState_ZWriteEnable  // katamari-nx: N&B burnout_unbound_handler_461, render state 12 getter (state tables, this game index 12)  // burnout-nx: was burnout_unbound_handler_197 (render table record 12)
BANJO_RENUT_HOOK(sub_8237B0C8, GetRenderStateHook<13>);  // D3DDevice_GetRenderState_FillMode  // katamari-nx: N&B burnout_unbound_handler_436, render state 13 getter (state tables, this game index 13)  // burnout-nx: was burnout_unbound_handler_163 (render table record 13)
BANJO_RENUT_HOOK(sub_8237B090, GetRenderStateHook<14>);  // D3DDevice_GetRenderState_CullMode  // katamari-nx: N&B burnout_unbound_handler_435, render state 14 getter (state tables, this game index 14)  // burnout-nx: was burnout_unbound_handler_161 (render table record 14)
BANJO_RENUT_HOOK(sub_8237B1B0, GetRenderStateHook<15>);  // D3DDevice_GetRenderState_AlphaBlendEnable  // katamari-nx: N&B burnout_unbound_handler_439, render state 15 getter (state tables, this game index 15)  // burnout-nx: was burnout_unbound_handler_167 (render table record 15)
BANJO_RENUT_HOOK(sub_8237B580, GetRenderStateHook<16>);  // D3DDevice_GetRenderState_SeparateAlphaBlendEnable  // katamari-nx: N&B burnout_unbound_handler_446, render state 16 getter (state tables, this game index 16)  // burnout-nx: was burnout_unbound_handler_181 (render table record 16)
BANJO_RENUT_HOOK(sub_8237B6D8, GetRenderStateHook<17>);  // D3DDevice_GetRenderState_BlendFactor  // katamari-nx: N&B burnout_unbound_handler_451, render state 17 getter (state tables, this game index 17)  // burnout-nx: was burnout_unbound_handler_187 (render table record 17)
BANJO_RENUT_HOOK(sub_8237B2E0, GetRenderStateHook<18>);  // D3DDevice_GetRenderState_SrcBlend  // katamari-nx: N&B burnout_unbound_handler_441, render state 18 getter (state tables, this game index 18)  // burnout-nx: was burnout_unbound_handler_171 (render table record 18)
BANJO_RENUT_HOOK(sub_8237B378, GetRenderStateHook<19>);  // D3DDevice_GetRenderState_DestBlend  // katamari-nx: N&B burnout_unbound_handler_442, render state 19 getter (state tables, this game index 19)  // burnout-nx: was burnout_unbound_handler_173 (render table record 19)
BANJO_RENUT_HOOK(sub_8237B248, GetRenderStateHook<20>);  // D3DDevice_GetRenderState_BlendOp  // katamari-nx: N&B burnout_unbound_handler_440, render state 20 getter (state tables, this game index 20)  // burnout-nx: was burnout_unbound_handler_169 (render table record 20)
BANJO_RENUT_HOOK(sub_8237B468, GetRenderStateHook<21>);  // D3DDevice_GetRenderState_SrcBlendAlpha  // katamari-nx: N&B burnout_unbound_handler_444, render state 21 getter (state tables, this game index 21)  // burnout-nx: was burnout_unbound_handler_177 (render table record 21)
BANJO_RENUT_HOOK(sub_8237B4E0, GetRenderStateHook<22>);  // D3DDevice_GetRenderState_DestBlendAlpha  // katamari-nx: N&B burnout_unbound_handler_445, render state 22 getter (state tables, this game index 22)  // burnout-nx: was burnout_unbound_handler_179 (render table record 22)
BANJO_RENUT_HOOK(sub_8237B3F0, GetRenderStateHook<23>);  // D3DDevice_GetRenderState_BlendOpAlpha  // katamari-nx: N&B burnout_unbound_handler_443, render state 23 getter (state tables, this game index 23)  // burnout-nx: was burnout_unbound_handler_175 (render table record 23)
BANJO_RENUT_HOOK(sub_8237B110, GetRenderStateHook<24>);  // D3DDevice_GetRenderState_AlphaTestEnable  // katamari-nx: N&B burnout_unbound_handler_438, render state 24 getter (state tables, this game index 24)  // burnout-nx: was burnout_unbound_handler_165 (render table record 24)
BANJO_RENUT_HOOK(sub_8237B5D0, GetRenderStateHook<25>);  // D3DDevice_GetRenderState_AlphaRef  // katamari-nx: N&B burnout_unbound_handler_448, render state 25 getter (state tables, this game index 25)  // burnout-nx: was burnout_unbound_handler_183 (render table record 25)
BANJO_RENUT_HOOK(sub_8237B628, GetRenderStateHook<26>);  // D3DDevice_GetRenderState_AlphaFunc  // katamari-nx: N&B burnout_unbound_handler_450, render state 26 getter (state tables, this game index 26)  // burnout-nx: was burnout_unbound_handler_185 (render table record 26)
BANJO_RENUT_HOOK(sub_8237B870, GetRenderStateHook<27>);  // D3DDevice_GetRenderState_StencilEnable  // katamari-nx: N&B burnout_unbound_handler_464, render state 27 getter (state tables, this game index 27)  // burnout-nx: was burnout_unbound_handler_201 (render table record 27)
BANJO_RENUT_HOOK(sub_8237B8B0, GetRenderStateHook<28>);  // D3DDevice_GetRenderState_TwoSidedStencilMode  // katamari-nx: N&B burnout_unbound_handler_466, render state 28 getter (state tables, this game index 28)  // burnout-nx: was burnout_unbound_handler_203 (render table record 28)
BANJO_RENUT_HOOK(sub_8237B930, GetRenderStateHook<29>);  // D3DDevice_GetRenderState_StencilFail  // katamari-nx: N&B burnout_unbound_handler_470, render state 29 getter (state tables, this game index 29)  // burnout-nx: was burnout_unbound_handler_207 (render table record 29)
BANJO_RENUT_HOOK(sub_8237B978, GetRenderStateHook<30>);  // D3DDevice_GetRenderState_StencilZFail  // katamari-nx: N&B burnout_unbound_handler_472, render state 30 getter (state tables, this game index 30)  // burnout-nx: was burnout_unbound_handler_209 (render table record 30)
BANJO_RENUT_HOOK(sub_8237B9B0, GetRenderStateHook<31>);  // D3DDevice_GetRenderState_StencilPass  // katamari-nx: N&B burnout_unbound_handler_474, render state 31 getter (state tables, this game index 31)  // burnout-nx: was burnout_unbound_handler_211 (render table record 31)
BANJO_RENUT_HOOK(sub_8237B8E8, GetRenderStateHook<32>);  // D3DDevice_GetRenderState_StencilFunc  // katamari-nx: N&B burnout_unbound_handler_468, render state 32 getter (state tables, this game index 32)  // burnout-nx: was burnout_unbound_handler_205 (render table record 32)
BANJO_RENUT_HOOK(sub_8237BAE0, GetRenderStateHook<33>);  // D3DDevice_GetRenderState_StencilRef  // katamari-nx: N&B burnout_unbound_handler_484, render state 33 getter (state tables, this game index 33)  // burnout-nx: was burnout_unbound_handler_221 (render table record 33)
BANJO_RENUT_HOOK(sub_8237BB08, GetRenderStateHook<34>);  // D3DDevice_GetRenderState_StencilMask  // katamari-nx: N&B burnout_unbound_handler_486, render state 34 getter (state tables, this game index 34)  // burnout-nx: was burnout_unbound_handler_223 (render table record 34)
BANJO_RENUT_HOOK(sub_8237BB30, GetRenderStateHook<35>);  // D3DDevice_GetRenderState_StencilWriteMask  // katamari-nx: N&B burnout_unbound_handler_488, render state 35 getter (state tables, this game index 35)  // burnout-nx: was burnout_unbound_handler_225 (render table record 35)
BANJO_RENUT_HOOK(sub_8237BA30, GetRenderStateHook<36>);  // D3DDevice_GetRenderState_CCWStencilFail  // katamari-nx: N&B burnout_unbound_handler_478, render state 36 getter (state tables, this game index 36)  // burnout-nx: was burnout_unbound_handler_215 (render table record 36)
BANJO_RENUT_HOOK(sub_8237BA78, GetRenderStateHook<37>);  // D3DDevice_GetRenderState_CCWStencilZFail  // katamari-nx: N&B burnout_unbound_handler_480, render state 37 getter (state tables, this game index 37)  // burnout-nx: was burnout_unbound_handler_217 (render table record 37)
BANJO_RENUT_HOOK(sub_8237BAB0, GetRenderStateHook<38>);  // D3DDevice_GetRenderState_CCWStencilPass  // katamari-nx: N&B burnout_unbound_handler_482, render state 38 getter (state tables, this game index 38)  // burnout-nx: was burnout_unbound_handler_219 (render table record 38)
BANJO_RENUT_HOOK(sub_8237B9E8, GetRenderStateHook<39>);  // D3DDevice_GetRenderState_CCWStencilFunc  // katamari-nx: N&B burnout_unbound_handler_476, render state 39 getter (state tables, this game index 39)  // burnout-nx: was burnout_unbound_handler_213 (render table record 39)
BANJO_RENUT_HOOK(sub_8237BB58, GetRenderStateHook<40>);  // D3DDevice_GetRenderState_CCWStencilRef  // katamari-nx: N&B burnout_unbound_handler_490, render state 40 getter (state tables, this game index 40)  // burnout-nx: was burnout_unbound_handler_227 (render table record 40)
BANJO_RENUT_HOOK(sub_8237BB80, GetRenderStateHook<41>);  // D3DDevice_GetRenderState_CCWStencilMask  // katamari-nx: N&B burnout_unbound_handler_492, render state 41 getter (state tables, this game index 41)  // burnout-nx: was burnout_unbound_handler_229 (render table record 41)
BANJO_RENUT_HOOK(sub_8237BBA8, GetRenderStateHook<42>);  // D3DDevice_GetRenderState_CCWStencilWriteMask  // katamari-nx: N&B burnout_unbound_handler_494, render state 42 getter (state tables, this game index 42)  // burnout-nx: was burnout_unbound_handler_231 (render table record 42)
BANJO_RENUT_HOOK(sub_8237BBE0, GetRenderStateHook<43>);  // D3DDevice_GetRenderState_ClipPlaneEnable  // katamari-nx: N&B burnout_unbound_handler_495, render state 43 getter (state tables, this game index 43)  // burnout-nx: was burnout_unbound_handler_233 (render table record 43)
BANJO_RENUT_HOOK(sub_8237BF40, GetRenderStateHook<44>);  // D3DDevice_GetRenderState_PointSize  // katamari-nx: N&B burnout_unbound_handler_515, render state 44 getter (state tables, this game index 44)  // burnout-nx: was burnout_unbound_handler_254 (render table record 44)
BANJO_RENUT_HOOK(sub_8237BF90, GetRenderStateHook<45>);  // D3DDevice_GetRenderState_PointSizeMin  // katamari-nx: N&B burnout_unbound_handler_517, render state 45 getter (state tables, this game index 45)  // burnout-nx: was burnout_unbound_handler_256 (render table record 45)
BANJO_RENUT_HOOK(sub_8237BEF0, GetRenderStateHook<46>);  // D3DDevice_GetRenderState_PointSpriteEnable  // katamari-nx: N&B burnout_unbound_handler_513, render state 46 getter (state tables, this game index 46)  // burnout-nx: was burnout_unbound_handler_252 (render table record 46)
BANJO_RENUT_HOOK(sub_8237BFE0, GetRenderStateHook<47>);  // D3DDevice_GetRenderState_PointSizeMax  // katamari-nx: N&B burnout_unbound_handler_518, render state 47 getter (state tables, this game index 47)  // burnout-nx: was burnout_unbound_handler_258 (render table record 47)
BANJO_RENUT_HOOK(sub_8237BD88, GetRenderStateHook<48>);  // D3DDevice_GetRenderState_MultiSampleAntiAlias  // katamari-nx: N&B burnout_unbound_handler_502, render state 48 getter (state tables, this game index 48)  // burnout-nx: was burnout_unbound_handler_240 (render table record 48)
BANJO_RENUT_HOOK(sub_8237BDC0, GetRenderStateHook<49>);  // D3DDevice_GetRenderState_MultiSampleMask  // katamari-nx: N&B burnout_unbound_handler_504, render state 49 getter (state tables, this game index 49)  // burnout-nx: was burnout_unbound_handler_242 (render table record 49)
BANJO_RENUT_HOOK(sub_8237BBF0, GetRenderStateHook<50>);  // D3DDevice_GetRenderState_ScissorTestEnable  // katamari-nx: N&B burnout_unbound_handler_497, render state 50 getter (state tables, this game index 50)  // burnout-nx: was burnout_unbound_handler_234 (render table record 50)
BANJO_RENUT_HOOK(sub_8237BC98, GetRenderStateHook<51>);  // D3DDevice_GetRenderState_SlopeScaleDepthBias  // katamari-nx: N&B burnout_unbound_handler_499, render state 51 getter (state tables, this game index 51)  // burnout-nx: was burnout_unbound_handler_236 (render table record 51)
BANJO_RENUT_HOOK(sub_8237BD50, GetRenderStateHook<52>);  // D3DDevice_GetRenderState_DepthBias  // katamari-nx: N&B burnout_unbound_handler_500, render state 52 getter (state tables, this game index 52)  // burnout-nx: was burnout_unbound_handler_238 (render table record 52)
BANJO_RENUT_HOOK(sub_8237BE08, GetRenderStateHook<53>);  // D3DDevice_GetRenderState_ColorWriteEnable  // katamari-nx: N&B burnout_unbound_handler_505, render state 53 getter (state tables, this game index 53)  // burnout-nx: was burnout_unbound_handler_244 (render table record 53)
BANJO_RENUT_HOOK(sub_8237BE50, GetRenderStateHook<54>);  // D3DDevice_GetRenderState_ColorWriteEnable1  // katamari-nx: N&B burnout_unbound_handler_507, render state 54 getter (state tables, this game index 54)  // burnout-nx: was burnout_unbound_handler_246 (render table record 54)
BANJO_RENUT_HOOK(sub_8237BE98, GetRenderStateHook<55>);  // D3DDevice_GetRenderState_ColorWriteEnable2  // katamari-nx: N&B burnout_unbound_handler_509, render state 55 getter (state tables, this game index 55)  // burnout-nx: was burnout_unbound_handler_248 (render table record 55)
BANJO_RENUT_HOOK(sub_8237BEE0, GetRenderStateHook<56>);  // D3DDevice_GetRenderState_ColorWriteEnable3  // katamari-nx: N&B burnout_unbound_handler_511, render state 56 getter (state tables, this game index 56)  // burnout-nx: was burnout_unbound_handler_250 (render table record 56)
BANJO_RENUT_HOOK(sub_8237C760, GetRenderStateHook<57>);  // D3DDevice_GetRenderState_TessellationMode  // katamari-nx: N&B burnout_unbound_handler_565, render state 57 getter (state tables, this game index 57)  // burnout-nx: was burnout_unbound_handler_306 (render table record 58)
BANJO_RENUT_HOOK(sub_8237C700, GetRenderStateHook<58>);  // D3DDevice_GetRenderState_MinTessellationLevel  // katamari-nx: N&B burnout_unbound_handler_561, render state 58 getter (state tables, this game index 58)  // burnout-nx: was burnout_unbound_handler_302 (render table record 59)
BANJO_RENUT_HOOK(sub_8237C730, GetRenderStateHook<59>);  // D3DDevice_GetRenderState_MaxTessellationLevel  // katamari-nx: N&B burnout_unbound_handler_563, render state 59 getter (state tables, this game index 59)  // burnout-nx: was burnout_unbound_handler_304 (render table record 60)
BANJO_RENUT_HOOK(sub_8237C2E0, GetRenderStateHook<60>);  // D3DDevice_GetRenderState_Wrap0  // katamari-nx: N&B burnout_unbound_handler_535, render state 60 getter (state tables, this game index 60)  // burnout-nx: was burnout_unbound_handler_275 (render table record 61)
BANJO_RENUT_HOOK(sub_8237C2F0, GetRenderStateHook<61>);  // D3DDevice_GetRenderState_Wrap1  // katamari-nx: N&B burnout_unbound_handler_536, render state 61 getter (state tables, this game index 61)  // burnout-nx: was burnout_unbound_handler_276 (render table record 62)
BANJO_RENUT_HOOK(sub_8237C300, GetRenderStateHook<62>);  // D3DDevice_GetRenderState_Wrap2  // katamari-nx: N&B burnout_unbound_handler_537, render state 62 getter (state tables, this game index 62)  // burnout-nx: was burnout_unbound_handler_277 (render table record 63)
BANJO_RENUT_HOOK(sub_8237C310, GetRenderStateHook<63>);  // D3DDevice_GetRenderState_Wrap3  // katamari-nx: N&B burnout_unbound_handler_538, render state 63 getter (state tables, this game index 63)  // burnout-nx: was burnout_unbound_handler_278 (render table record 64)
BANJO_RENUT_HOOK(sub_8237C320, GetRenderStateHook<64>);  // D3DDevice_GetRenderState_Wrap4  // katamari-nx: N&B burnout_unbound_handler_539, render state 64 getter (state tables, this game index 64)  // burnout-nx: was burnout_unbound_handler_279 (render table record 65)
BANJO_RENUT_HOOK(sub_8237C330, GetRenderStateHook<65>);  // D3DDevice_GetRenderState_Wrap5  // katamari-nx: N&B burnout_unbound_handler_540, render state 65 getter (state tables, this game index 65)  // burnout-nx: was burnout_unbound_handler_280 (render table record 66)
BANJO_RENUT_HOOK(sub_8237C340, GetRenderStateHook<66>);  // D3DDevice_GetRenderState_Wrap6  // katamari-nx: N&B burnout_unbound_handler_541, render state 66 getter (state tables, this game index 66)  // burnout-nx: was burnout_unbound_handler_281 (render table record 67)
BANJO_RENUT_HOOK(sub_8237C350, GetRenderStateHook<67>);  // D3DDevice_GetRenderState_Wrap7  // katamari-nx: N&B burnout_unbound_handler_542, render state 67 getter (state tables, this game index 67)  // burnout-nx: was burnout_unbound_handler_282 (render table record 68)
BANJO_RENUT_HOOK(sub_8237C360, GetRenderStateHook<68>);  // D3DDevice_GetRenderState_Wrap8  // katamari-nx: N&B burnout_unbound_handler_543, render state 68 getter (state tables, this game index 68)  // burnout-nx: was burnout_unbound_handler_283 (render table record 69)
BANJO_RENUT_HOOK(sub_8237C370, GetRenderStateHook<69>);  // D3DDevice_GetRenderState_Wrap9  // katamari-nx: N&B burnout_unbound_handler_544, render state 69 getter (state tables, this game index 69)  // burnout-nx: was burnout_unbound_handler_284 (render table record 70)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_285, GetRenderStateHook<70>);  // D3DDevice_GetRenderState_Wrap10  // katamari-nx: N&B burnout_unbound_handler_545, render state 70 getter (state tables, this game index 70)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_286, GetRenderStateHook<71>);  // D3DDevice_GetRenderState_Wrap11  // katamari-nx: N&B burnout_unbound_handler_546, render state 71 getter (state tables, this game index 71)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_287, GetRenderStateHook<72>);  // D3DDevice_GetRenderState_Wrap12  // katamari-nx: N&B burnout_unbound_handler_547, render state 72 getter (state tables, this game index 72)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_288, GetRenderStateHook<73>);  // D3DDevice_GetRenderState_Wrap13  // katamari-nx: N&B burnout_unbound_handler_548, render state 73 getter (state tables, this game index 73)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_289, GetRenderStateHook<74>);  // D3DDevice_GetRenderState_Wrap14  // katamari-nx: N&B burnout_unbound_handler_549, render state 74 getter (state tables, this game index 74)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_290, GetRenderStateHook<75>);  // D3DDevice_GetRenderState_Wrap15  // katamari-nx: N&B burnout_unbound_handler_550, render state 75 getter (state tables, this game index 75)
BANJO_RENUT_HOOK(sub_8237C3F0, GetRenderStateHook<76>);  // D3DDevice_GetRenderState_ViewportEnable  // katamari-nx: N&B burnout_unbound_handler_551, render state 76 getter (state tables, this game index 76)  // burnout-nx: was burnout_unbound_handler_292 (render table record 77)
BANJO_RENUT_HOOK(sub_8237C4B0, GetRenderStateHook<77>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable  // katamari-nx: N&B burnout_unbound_handler_553, render state 77 getter (state tables, this game index 77)  // burnout-nx: was burnout_unbound_handler_294 (render table record 78)
BANJO_RENUT_HOOK(sub_8237C568, GetRenderStateHook<78>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable1  // katamari-nx: N&B burnout_unbound_handler_555, render state 78 getter (state tables, this game index 78)  // burnout-nx: was burnout_unbound_handler_296 (render table record 79)
BANJO_RENUT_HOOK(sub_8237C620, GetRenderStateHook<79>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable2  // katamari-nx: N&B burnout_unbound_handler_557, render state 79 getter (state tables, this game index 79)  // burnout-nx: was burnout_unbound_handler_298 (render table record 80)
BANJO_RENUT_HOOK(sub_8237C6D8, GetRenderStateHook<80>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable3  // katamari-nx: N&B burnout_unbound_handler_559, render state 80 getter (state tables, this game index 80)  // burnout-nx: was burnout_unbound_handler_300 (render table record 81)
BANJO_RENUT_HOOK(sub_8237C798, GetRenderStateHook<81>);  // D3DDevice_GetRenderState_HalfPixelOffset  // katamari-nx: N&B burnout_unbound_handler_567, render state 81 getter (state tables, this game index 81)  // burnout-nx: was burnout_unbound_handler_308 (render table record 82)
BANJO_RENUT_HOOK(sub_8237C7D0, GetRenderStateHook<82>);  // D3DDevice_GetRenderState_PrimitiveResetEnable  // katamari-nx: N&B burnout_unbound_handler_569, render state 82 getter (state tables, this game index 82)  // burnout-nx: was burnout_unbound_handler_310 (render table record 83)
BANJO_RENUT_HOOK(sub_8237C800, GetRenderStateHook<83>);  // D3DDevice_GetRenderState_PrimitiveResetIndex  // katamari-nx: N&B burnout_unbound_handler_571, render state 83 getter (state tables, this game index 83)  // burnout-nx: was burnout_unbound_handler_312 (render table record 84)
BANJO_RENUT_HOOK(sub_8237C830, GetRenderStateHook<84>);  // D3DDevice_GetRenderState_AlphaToMaskEnable  // katamari-nx: N&B burnout_unbound_handler_573, render state 84 getter (state tables, this game index 84)  // burnout-nx: was burnout_unbound_handler_314 (render table record 85)
BANJO_RENUT_HOOK(sub_8237C868, GetRenderStateHook<85>);  // D3DDevice_GetRenderState_AlphaToMaskOffsets  // katamari-nx: N&B burnout_unbound_handler_575, render state 85 getter (state tables, this game index 85)  // burnout-nx: was burnout_unbound_handler_316 (render table record 86)
BANJO_RENUT_HOOK(sub_8237C8A8, GetRenderStateHook<86>);  // D3DDevice_GetRenderState_GuardBand_X  // katamari-nx: N&B burnout_unbound_handler_577, render state 86 getter (state tables, this game index 86)  // burnout-nx: was burnout_unbound_handler_318 (render table record 87)
BANJO_RENUT_HOOK(sub_8237C8D8, GetRenderStateHook<87>);  // D3DDevice_GetRenderState_GuardBand_Y  // katamari-nx: N&B burnout_unbound_handler_579, render state 87 getter (state tables, this game index 87)  // burnout-nx: was burnout_unbound_handler_320 (render table record 88)
BANJO_RENUT_HOOK(sub_8237C908, GetRenderStateHook<88>);  // D3DDevice_GetRenderState_DiscardBand_X  // katamari-nx: N&B burnout_unbound_handler_581, render state 88 getter (state tables, this game index 88)  // burnout-nx: was burnout_unbound_handler_322 (render table record 89)
BANJO_RENUT_HOOK(sub_8237C938, GetRenderStateHook<89>);  // D3DDevice_GetRenderState_DiscardBand_Y  // katamari-nx: N&B burnout_unbound_handler_583, render state 89 getter (state tables, this game index 89)  // burnout-nx: was burnout_unbound_handler_324 (render table record 90)
BANJO_RENUT_HOOK(sub_8237C968, GetRenderStateHook<90>);  // D3DDevice_GetRenderState_HiStencilEnable  // katamari-nx: N&B burnout_unbound_handler_588, render state 90 getter (state tables, this game index 90)  // burnout-nx: was burnout_unbound_handler_330 (render table record 91)
BANJO_RENUT_HOOK(sub_8237C9A0, GetRenderStateHook<91>);  // D3DDevice_GetRenderState_HiStencilWriteEnable  // katamari-nx: N&B burnout_unbound_handler_590, render state 91 getter (state tables, this game index 91)  // burnout-nx: was burnout_unbound_handler_332 (render table record 92)
BANJO_RENUT_HOOK(sub_8237C9D8, GetRenderStateHook<92>);  // D3DDevice_GetRenderState_HiStencilFunc  // katamari-nx: N&B burnout_unbound_handler_592, render state 92 getter (state tables, this game index 92)  // burnout-nx: was burnout_unbound_handler_334 (render table record 93)
BANJO_RENUT_HOOK(sub_8237CA08, GetRenderStateHook<93>);  // D3DDevice_GetRenderState_HiStencilRef  // katamari-nx: N&B burnout_unbound_handler_594, render state 93 getter (state tables, this game index 93)  // burnout-nx: was burnout_unbound_handler_336 (render table record 94)
BANJO_RENUT_HOOK(sub_8237CA18, GetRenderStateHook<94>);  // D3DDevice_GetRenderState_PresentInterval  // katamari-nx: N&B burnout_unbound_handler_596, render state 94 getter (state tables, this game index 94)  // burnout-nx: was burnout_unbound_handler_338 (render table record 95)
BANJO_RENUT_HOOK(sub_8237CA30, GetRenderStateHook<95>);  // D3DDevice_GetRenderState_PresentImmediateThreshold  // katamari-nx: N&B burnout_unbound_handler_598, render state 95 getter (state tables, this game index 95)  // burnout-nx: was burnout_unbound_handler_340 (render table record 96)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_326, GetRenderStateHook<96>);  // D3DDevice_GetRenderState_HiZEnable  // katamari-nx: N&B burnout_unbound_handler_585, render state 96 getter (state tables, this game index 96)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_328, GetRenderStateHook<97>);  // D3DDevice_GetRenderState_HiZWriteEnable  // katamari-nx: N&B burnout_unbound_handler_586, render state 97 getter (state tables, this game index 97)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_189, GetRenderStateHook<98>);  // D3DDevice_GetRenderState_LastPixel  // katamari-nx: N&B burnout_unbound_handler_453, render state 98 getter (state tables, this game index 98)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_191, GetRenderStateHook<99>);  // D3DDevice_GetRenderState_LineWidth  // katamari-nx: N&B burnout_unbound_handler_455, render state 99 getter (state tables, this game index 99)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_193, GetRenderStateHook<100>);  // D3DDevice_GetRenderState_Buffer2Frames  // katamari-nx: N&B burnout_unbound_handler_457, render state 100 getter (state tables, this game index 100)

// Sampler state getters (off_82E50BD0, field 0).
BANJO_RENUT_HOOK(sub_8237D1B8, GetSamplerStateHook<0>);  // D3DDevice_GetSamplerState_AddressU  // katamari-nx: N&B burnout_unbound_handler_619, sampler state 0 getter (state tables, this game index 0)  // burnout-nx: was burnout_unbound_handler_366 (sampler table record 0)
BANJO_RENUT_HOOK(sub_8237D208, GetSamplerStateHook<1>);  // D3DDevice_GetSamplerState_AddressV  // katamari-nx: N&B burnout_unbound_handler_620, sampler state 1 getter (state tables, this game index 1)  // burnout-nx: was burnout_unbound_handler_368 (sampler table record 1)
BANJO_RENUT_HOOK(sub_8237D258, GetSamplerStateHook<2>);  // D3DDevice_GetSamplerState_AddressW  // katamari-nx: N&B burnout_unbound_handler_622, sampler state 2 getter (state tables, this game index 2)  // burnout-nx: was burnout_unbound_handler_370 (sampler table record 2)
BANJO_RENUT_HOOK(sub_8237D160, GetSamplerStateHook<3>);  // D3DDevice_GetSamplerState_BorderColor  // katamari-nx: N&B burnout_unbound_handler_618, sampler state 3 getter (state tables, this game index 3)  // burnout-nx: was burnout_unbound_handler_364 (sampler table record 3)
BANJO_RENUT_HOOK(sub_8237CC90, GetSamplerStateHook<4>);  // D3DDevice_GetSamplerState_MagFilter  // katamari-nx: N&B burnout_unbound_handler_602, sampler state 4 getter (state tables, this game index 4)  // burnout-nx: was burnout_unbound_handler_346 (sampler table record 4)
BANJO_RENUT_HOOK(sub_8237CB00, GetSamplerStateHook<5>);  // D3DDevice_GetSamplerState_MinFilter  // katamari-nx: N&B burnout_unbound_handler_599, sampler state 5 getter (state tables, this game index 5)  // burnout-nx: was burnout_unbound_handler_342 (sampler table record 5)
BANJO_RENUT_HOOK(sub_8237CDA0, GetSamplerStateHook<6>);  // D3DDevice_GetSamplerState_MipFilter  // katamari-nx: N&B burnout_unbound_handler_605, sampler state 6 getter (state tables, this game index 6)  // burnout-nx: was burnout_unbound_handler_350 (sampler table record 6)
BANJO_RENUT_HOOK(sub_8237CFD0, GetSamplerStateHook<7>);  // D3DDevice_GetSamplerState_MipMapLodBias  // katamari-nx: N&B burnout_unbound_handler_613, sampler state 7 getter (state tables, this game index 7)  // burnout-nx: was burnout_unbound_handler_358 (sampler table record 7)
BANJO_RENUT_HOOK(sub_8237D080, GetSamplerStateHook<8>);  // D3DDevice_GetSamplerState_MaxMipLevel  // katamari-nx: N&B burnout_unbound_handler_614, sampler state 8 getter (state tables, this game index 8)  // burnout-nx: was burnout_unbound_handler_360 (sampler table record 8)
BANJO_RENUT_HOOK(sub_8237CEB8, GetSamplerStateHook<9>);  // D3DDevice_GetSamplerState_MaxAnisotropy  // katamari-nx: N&B burnout_unbound_handler_609, sampler state 9 getter (state tables, this game index 9)  // burnout-nx: was burnout_unbound_handler_354 (sampler table record 9)
BANJO_RENUT_HOOK(sub_8237CD50, GetSamplerStateHook<10>);  // D3DDevice_GetSamplerState_MagFilterZ  // katamari-nx: N&B burnout_unbound_handler_604, sampler state 10 getter (state tables, this game index 10)  // burnout-nx: was burnout_unbound_handler_348 (sampler table record 10)
BANJO_RENUT_HOOK(sub_8237CBC0, GetSamplerStateHook<11>);  // D3DDevice_GetSamplerState_MinFilterZ  // katamari-nx: N&B burnout_unbound_handler_601, sampler state 11 getter (state tables, this game index 11)  // burnout-nx: was burnout_unbound_handler_344 (sampler table record 11)
BANJO_RENUT_HOOK(sub_8237CE40, GetSamplerStateHook<12>);  // D3DDevice_GetSamplerState_SeparateZFilterEnable  // katamari-nx: N&B burnout_unbound_handler_607, sampler state 12 getter (state tables, this game index 12)  // burnout-nx: was burnout_unbound_handler_352 (sampler table record 12)
BANJO_RENUT_HOOK(sub_8237D100, GetSamplerStateHook<13>);  // D3DDevice_GetSamplerState_MinMipLevel  // katamari-nx: N&B burnout_unbound_handler_616, sampler state 13 getter (state tables, this game index 13)  // burnout-nx: was burnout_unbound_handler_362 (sampler table record 13)
BANJO_RENUT_HOOK(sub_8237D2B0, GetSamplerStateHook<14>);  // D3DDevice_GetSamplerState_TrilinearThreshold  // katamari-nx: N&B burnout_unbound_handler_624, sampler state 14 getter (state tables, this game index 14)  // burnout-nx: was burnout_unbound_handler_372 (sampler table record 14)
BANJO_RENUT_HOOK(sub_8237CF28, GetSamplerStateHook<15>);  // D3DDevice_GetSamplerState_AnisotropyBias  // katamari-nx: N&B burnout_unbound_handler_611, sampler state 15 getter (state tables, this game index 15)  // burnout-nx: was burnout_unbound_handler_356 (sampler table record 15)
BANJO_RENUT_HOOK(sub_8237D308, GetSamplerStateHook<16>);  // D3DDevice_GetSamplerState_HGradientExpBias  // katamari-nx: N&B burnout_unbound_handler_626, sampler state 16 getter (state tables, this game index 16)  // burnout-nx: was burnout_unbound_handler_374 (sampler table record 16)
BANJO_RENUT_HOOK(sub_8237D360, GetSamplerStateHook<17>);  // D3DDevice_GetSamplerState_VGradientExpBias  // katamari-nx: N&B burnout_unbound_handler_628, sampler state 17 getter (state tables, this game index 17)  // burnout-nx: was burnout_unbound_handler_376 (sampler table record 17)
BANJO_RENUT_HOOK(sub_8237D3B8, GetSamplerStateHook<18>);  // D3DDevice_GetSamplerState_WhiteBorderColorW  // katamari-nx: N&B burnout_unbound_handler_630, sampler state 18 getter (state tables, this game index 18)  // burnout-nx: was burnout_unbound_handler_378 (sampler table record 18)
BANJO_RENUT_HOOK(sub_8237D418, GetSamplerStateHook<19>);  // D3DDevice_GetSamplerState_PointBorderEnable  // katamari-nx: N&B burnout_unbound_handler_632, sampler state 19 getter (state tables, this game index 19)  // burnout-nx: was burnout_unbound_handler_380 (sampler table record 19)

// burnout-nx (2026-11-22): functions of XDK 2.0.2417 without a hook line above (docs/burnout-notes.md).
BANJO_RENUT_HOOK(sub_8237A088, D3DDevice_SetVertexShaderConstantF_hook);  // D3DDevice_SetVertexShaderConstantF (38 callers)
BANJO_RENUT_HOOK(sub_8237A1D0, D3DDevice_SetPixelShaderConstantF_hook);  // D3DDevice_SetPixelShaderConstantF (6 callers)
// Burnout's render state 57 (default 0; its own setter stores the value into four words of ITS device layout, which
// in Renut's device image are other fields): nothing to set, 0 to get.
void BurnoutRenderState57Set_hook(u32 /*device*/, u32 /*value*/) {}
u32 BurnoutRenderState57Get_hook(u32 /*device*/) { return 0; }
BANJO_RENUT_HOOK(sub_8237C380, BurnoutRenderState57Set_hook);  // render state 57 of XDK 2.0.2417, setter
BANJO_RENUT_HOOK(sub_8237C398, BurnoutRenderState57Get_hook);  // render state 57, getter

// void D3DDevice_SetBlendState(D3DDevice*, DWORD RenderTargetIndex, D3DBLENDSTATE) (sub_8237DB88, 29 callers):
// the packed RB_BLENDCONTROL value of one render target, stored as the register itself. The game's own function
// writes BlendControl0 (target 0) or BlendControl1-3 at THIS XDK's offsets and tags; here Renut's fields and N&B's
// tags (the ones its blend setters raise: d3d_native_state.cpp StoreBlendControl). The separate blend render
// states' shadows are not updated: a GetRenderState of one after a SetBlendState reads the old value, as it does
// on the console's own Direct3D.
void D3DDevice_SetBlendState_hook(u32 device, u32 target, u32 blend) {
  native::Device d = native::DeviceAt(device);
  if (!d || target > 3)
    return;
  static constexpr u32 kBlendControl[4] = {native::off::BlendControl0, native::off::BlendControl1,
                                           native::off::BlendControl2, native::off::BlendControl3};
  d.SetW(kBlendControl[target], blend);
  d.Dirty(2, 0x400 | 4 | 2 | 1);
}
BANJO_RENUT_HOOK(sub_8237DB88, D3DDevice_SetBlendState_hook);  // D3DDevice_SetBlendState

// void D3DDevice_QueryBufferSpace(D3DDevice*, DWORD *pUsed, DWORD *pRemaining) (sub_82382A00, 9 callers): how full
// the ring and its secondary buffer are, from ring fields Renut's device does not keep. Renut's ring never fills:
// nothing used, plenty left (the game only compares them with what it is about to draw).
void D3DDevice_QueryBufferSpace_hook(u32 /*device*/, mapped_u32 used, mapped_u32 remaining) {
  if (used)
    *used = 0u;
  if (remaining)
    *remaining = 0x00400000u;
}
BANJO_RENUT_HOOK(sub_82382A00, D3DDevice_QueryBufferSpace_hook);  // D3DDevice_QueryBufferSpace

// HRESULT D3DDevice_BeginShaderConstantF4(D3DDevice*, BOOL PixelShader, UINT StartRegister,
//     D3DVECTOR4 **ppCachedConstantData, D3DVECTOR4 **ppWriteCombinedConstantData, DWORD Vector4fCount)
// (sub_82379F58, 4 callers; the body the XDK's BeginVertexShaderConstantF4 / BeginPixelShaderConstantF4 inlines
// reach). The game's own function reserves ring space and hands back two places to write the registers: the
// device's cached copy (+ (StartRegister + 256 * PixelShader + 120) * 16, the same m_Constants as N&B) and the ring.
// Renut has no ring to write to: both pointers are the device's cached registers, so whatever the game stores
// through either lands where the draw reads it, and the groups are tagged dirty now (the game writes before it
// draws). Returns S_OK.
u32 D3DDevice_BeginShaderConstantF4_hook(u32 device, u32 pixel, u32 start, mapped_u32 cached, mapped_u32 write,
                                         u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !count || start >= 256)
    return 0x8007000Eu;  // E_OUTOFMEMORY, as the original on a failed reservation
  if (count > 256 - start)
    count = 256 - start;
  const u32 address = device + (pixel ? 0x1780u : 0x780u) + start * 16;
  if (cached)
    *cached = address;
  if (write)
    *write = address;
  const u32 first = start >> 2, last = (start + count - 1) >> 2;
  u64 mask = 0;
  for (u32 g = first; g <= last; ++g)
    mask |= u64(1) << (63 - g);
  d.Dirty(pixel ? 1 : 0, mask);
  return 0;
}
BANJO_RENUT_HOOK(sub_82379F58, D3DDevice_BeginShaderConstantF4_hook);  // D3DDevice_BeginShaderConstantF4

// void D3DDevice_GetScissorRect(D3DDevice*, RECT*) (sub_8237D4F8, 1 caller): the game's own copies four words of
// ITS device layout; here Renut's scissor rectangle.
void D3DDevice_GetScissorRect_hook(u32 device, mapped_u32 rect) {
  native::Device d = native::DeviceAt(device);
  if (!d || !rect)
    return;
  for (u32 i = 0; i < 4; ++i)
    rect[i] = d.W(native::off::ScissorRect + i * 4);
}
BANJO_RENUT_HOOK(sub_8237D4F8, D3DDevice_GetScissorRect_hook);  // D3DDevice_GetScissorRect
