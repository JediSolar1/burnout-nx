/**
 * @file    gpu/d3d/hooks/resource.cpp
 * @brief   Resource creation (surfaces), locking and lifetime, natively from
 *          N&B's D3D (d3d_native.h).
 *
 * Surfaces are the renderer's records, with EDRAM allocated by a port of
 * D3D's allocator (burnout_unbound_handler_696 / MarkBits). The other resources D3D creates
 * (CreateTexture, CreateVertexBuffer, CreateIndexBuffer, the level surfaces
 * and volumes) get their headers from the records heap and their data from
 * the guest physical heap, where N&B's XMemAlloc would put them (its physical
 * allocations are XPhysicalAlloc's). D3DResource_Destroy frees those. N&B's
 * own code also builds resources D3D destroys (its command buffers, a header
 * and data from its XMemAlloc): their memory goes back to N&B's allocator
 * (XMemFree), the only call into game code here, for memory only the game's
 * heap knows.
 *
 * Locks wait for the resource's fence and track the CPU-written range, as
 * D3D does; the GPU cache flushes they would queue are left out (the host
 * reads guest memory directly).
 */
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
// ilomilo-nx (2026-11-25): ilomilo_physical_census
#include <chrono>
#include <map>
#include <memory>  // port 618: std::make_shared
#include <string>
#include <unordered_map>
#include <vector>
#include <fmt/format.h>
#include <rex/cvar.h>
#include <rex/latched_switch.h>  // port 1178
#include <rex/runtime.h>

#include <rex/hook.h>

#include "renut_engine/gpu/ab_word.h"  // port 2027
#include "renut_engine/gpu/banjo_renut_select.h"
#include <rex/types.h>

#include "renut_engine/gpu/guest/command_buffers.h"
#include "renut_engine/gpu/render/draw.h"  // banjo-nx (2026-10-26): the Unleashed census
#include "renut_engine/gpu/d3d/d3d.h"
#include "renut_engine/gpu/d3d/d3d_native.h"
#include "renut_engine/gpu/d3d/header_seq.h"
#include "renut_engine/gpu/d3d/state_census.h"  // port 1726
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/guest/guest_records.h"
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/queued.h"  // port 618: FlushDeferredVertices (f3_resolve_lock_readback)
#include "renut_engine/gpu/guest/callbacks.h"  // port 618: RunReadyCallbacks
#include "renut_engine/gpu/guest/resources.h"
#include "renut_engine/gpu/render/surfaces.h"
#include "renut_engine/gpu/render/textures.h"
#include "renut_engine/gpu/render/resolved_va_table.h"  // port 618: GuestPixelWord
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/host30_ab.h"  // renut-ultimate (2026-12-18): group A/B targets 695-699

using namespace renut::gpu;

// N&B's XMemFree (0x822089F0), its own allocator (not D3D code): for the
// memory of resources N&B's code allocated itself.
// katamari-nx: Beautiful Katamari's XMemFree is burnout_unbound_handler_092 (the hardware-device init frees with
// `lis r4,0xB1800000; li r3,0; bl` to it where N&B's calls burnout_unbound_handler_054).
// burnout-nx (2026-11-22): sub_821FE818 (pointer, allocation attributes): what every Direct3D release of this game
// calls with its tag (`lis r4,0x24800000; bl`); the matching allocation is sub_821F8968 (size, attributes).
REX_IMPORT(__imp__sub_821FE818, GameXMemFree, void(u32, u32));
// burnout-nx (2026-11-22): the game's XMemAlloc (size, attributes). This game takes the console's physical memory for
// its own heaps at start-up and its Direct3D allocates every resource through this function: asking the kernel
// directly, as N&B's XPhysicalAlloc path does, found no room at all in the first Renut run ("BaseHeap::Alloc failed
// to find contiguous range" for 128 KB).
REX_IMPORT(__imp__sub_821F8968, GameXMemAlloc, u32(u32, u32));
// burnout-nx (2026-11-24): this XDK's own D3DResource_GetType, for headers the game built itself (see the hook).
REX_IMPORT(__imp__sub_82383ED0, GameResourceGetType, u32(u32));
// The kernel's physical memory, as XPhysicalAlloc / XPhysicalFree use it.
REX_IMPORT(__imp__MmAllocatePhysicalMemoryEx, MmAllocatePhysicalMemoryEx,
           u32(u32, u32, u32, u32, u32, u32));
REX_IMPORT(__imp__MmFreePhysicalMemory, MmFreePhysicalMemory, void(u32, u32));

// ilomilo-nx (2026-11-25, two players: guest physical memory ran out after two minutes on the menus): the live D3D
// physical allocations by size and the game's caller (the hooked call's LR), the largest groups logged every 10 s.
REXCVAR_DEFINE_BOOL(ilomilo_physical_census, false, "Nuts&Bolts/Debug",
                    "Diagnostic: every 10 s, the D3D physical allocations still live, by size and the game's caller "
                    "(a leak's caller grows)");

namespace {

namespace census {
std::mutex g_mutex;
std::unordered_map<u32, std::pair<u32, u32>> g_live;            // va -> (size, caller)
std::map<std::pair<u32, u32>, std::pair<int64_t, uint64_t>> g_by;  // (size, caller) -> (live, made)
int64_t g_next_ms = 0;

void Add(u32 va, u32 size) {
  // renut-ultimate (port 288's hardening): a call from a host thread (no guest context) is counted with caller 0.
  const auto *ctx = rex::runtime::current_ppc_context();
  const u32 caller = ctx ? u32(ctx->lr) : 0u;
  const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now().time_since_epoch()).count();
  std::lock_guard lock(g_mutex);
  g_live[va] = {size, caller};
  auto &group = g_by[{size, caller}];
  ++group.first;
  ++group.second;
  if (now < g_next_ms)
    return;
  g_next_ms = now + 10000;
  std::vector<std::pair<std::pair<u32, u32>, std::pair<int64_t, uint64_t>>> groups(g_by.begin(), g_by.end());
  std::sort(groups.begin(), groups.end(), [](const auto &a, const auto &b) {
    return int64_t(a.first.first) * a.second.first > int64_t(b.first.first) * b.second.first;
  });
  uint64_t total = 0;
  for (const auto &[va_, item] : g_live)
    total += item.first;
  std::string line;
  for (size_t i = 0; i < groups.size() && i < 8; ++i)
    line += fmt::format("{}{} B from {:08X}: {} live ({} made)", i ? "; " : "", groups[i].first.first,
                        groups[i].first.second, groups[i].second.first, groups[i].second.second);
  RGPU_INFO("[physical census] {} live, {:.1f} MB: {}", g_live.size(), total / 1048576.0, line);
}

void Remove(u32 va) {
  std::lock_guard lock(g_mutex);
  const auto it = g_live.find(va);
  if (it == g_live.end())
    return;
  --g_by[it->second].first;
  g_live.erase(it);
}
}  // namespace census

constexpr u32 kAllocPhysical = 0xB1800000u;  // XMemFree attributes of resource data
constexpr u32 kAllocHeader = 0x24800000u;    // ... of resource headers

// ---------------------------------------------------------------------------
// Resource memory (what D3D's XMemAlloc calls get)
// ---------------------------------------------------------------------------

std::mutex g_owned_mutex;
std::unordered_set<u32> g_owned_headers;  // headers the native D3D allocated

// A zeroed header (XMemAlloc 0x64800000: heap, 16-byte aligned, zeroed).
u32 AllocHeader(u32 size) {
  void *host = records::AllocRaw(size);
  if (!host)
    return 0;
  std::memset(host, 0, size);
  const u32 va = REX_KERNEL_MEMORY()->HostToGuestVirtual(host);
  std::lock_guard lock(g_owned_mutex);
  if (g_owned_headers.insert(va).second)
    records::MarkOwned(va, true);  // rr6-nx (2026-11-08, rr6_records_lockfree)
  return va;
}

bool OwnsHeader(u32 va) {
  if (const int fast = records::OwnedFast(va); fast >= 0)  // rr6-nx (2026-11-08, rr6_records_lockfree)
    return fast != 0;
  std::lock_guard lock(g_owned_mutex);
  return g_owned_headers.count(va) != 0;
}

void FreeHeader(u32 va) {
  {
    std::lock_guard lock(g_owned_mutex);
    if (!g_owned_headers.erase(va))
      return;
    records::MarkOwned(va, false);  // rr6-nx (2026-11-08, rr6_records_lockfree)
  }
  records::FreeRaw(GuestPtr<void>(va));
}

// Resource data: XMemAlloc's physical path for its attributes (0x822346A8:
// the alignment from bits 24-27, the protection from bits 28-29), then
// XPhysicalAlloc (0x826F1FB8), which asks the kernel. 0 on failure.
constexpr u32 kGameNoLargePagesVa = 0;  // XPhysicalAlloc drops MEM_LARGE_PAGES while set; burnout-nx: not located, 0 = never read (Katamari 0x8315DFE0 is outside this image)

std::mutex g_physical_mutex;
std::unordered_map<u32, u32> g_physical_attributes;  // burnout-nx: data address -> the attributes it was allocated with

u32 AllocPhysical(u32 size, u32 attributes) {
  static constexpr u32 kAlignment[16] = {4,    4,    4,     8,     16,    32,     64,     128,
                                         256,  512,  0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000};
  static constexpr u32 kProtect[4] = {0x20000404, 0x204, 4, 0x404};
  if (!size)
    return 0;
  u32 protect = kProtect[(attributes >> 28) & 3];
  // burnout-nx (2026-11-22): this game's XPhysicalAlloc flag is not located (kGameNoLargePagesVa is 0): large pages stay as asked.
  if (const auto *no_large_pages = kGameNoLargePagesVa ? GuestPtr<const be_u32>(kGameNoLargePagesVa) : nullptr;
      no_large_pages && u32(*no_large_pages))
    protect &= ~0x20000000u;
  // burnout-nx (2026-11-22): from the game's own allocator, with the attributes the caller built (allocator id,
  // alignment, protection, physical); the same attributes go back to its free.
  (void)protect;
  (void)kAlignment;
  const u32 va = GameXMemAlloc(size, attributes);
  if (!va) {
    RGPU_ERROR("D3D: {} bytes not available from the game's allocator (attributes {:#010x})", size, attributes);
    return 0;
  }
  if (REXCVAR_GET(ilomilo_physical_census))
    census::Add(va, size);
  {
    std::lock_guard lock(g_physical_mutex);
    g_physical_attributes[va] = attributes;
  }
  return va;
}

// XPhysicalFree (0x826F2048); here the game's XMemFree with the allocation's attributes.
void FreePhysical(u32 va) {
  if (!va)
    return;
  if (REXCVAR_GET(ilomilo_physical_census))
    census::Remove(va);
  u32 attributes = kAllocPhysical;
  {
    std::lock_guard lock(g_physical_mutex);
    if (const auto it = g_physical_attributes.find(va); it != g_physical_attributes.end()) {
      attributes = it->second;
      g_physical_attributes.erase(it);
    }
  }
  GameXMemFree(va, attributes);
}

// The GPU format table (word_82005200): per D3D format low 6 bits, bits per
// pixel in the low byte, flags in the high one.
constexpr u32 kFormatTable = 0x820482D0;  // burnout-nx: 64 words, 8-8-8-8 is 0x3020, DXT1 0x0004 (D3D_Lock2DSurface sub_8237F830 indexes it; Katamari 0x820FA9D0)

u16 FormatTableEntry(u32 format) {
  const auto *table = GuestPtr<const be_u16>(kFormatTable);
  return table ? u16(table[format & 0x3F]) : 0;
}

u32 FormatBitsPerPixel(u32 format) {
  return FormatTableEntry(format) & 0xFF;
}

// The word at 0x82E108A0: set while a depth surface owns the HiZ memory.
// burnout-nx (2026-11-22): this XDK's word is not located, and with every surface function hooked only Renut reads
// it: kept on the host (Katamari's 0x8315E830 is outside this game's image).
std::atomic<u32> g_hiz_owner{0};

u32 LoadU32(u32 va) {
  const auto *p = GuestPtr<const be_u32>(va);
  return p ? u32(*p) : 0;
}

void StoreU32(u32 va, u32 value) {
  if (auto *p = GuestPtr<be_u32>(va))
    *p = value;
}

// renut-ultimate (2026-12-18, Katamari's draw thread: AddRef + Release 0.164 ms a frame of 2.47 of host code on
// gameplay, 61 % of AddRef's samples on its first load of the resource's header, a line the game's code between two
// calls pushed out). renut_refcount_prefetch_ahead (A/B 701): the setters' header sequence (A/B 598) for the game's
// AddRef and Release calls: a frame repeats the last one's calls, so each call notes its resource and asks for the
// header line of the one that followed it a frame ago. A hint only (prfm): a wrong guess fetches a line nobody reads.
// Several threads may call these: the list's words are read and written relaxed (plain loads and stores), and a
// count lost to a race only makes a guess miss. renut_refcount_relaxed (A/B 703): AddRef's add without the acquire /
// release order (the 360's InterlockedIncrement, which D3D's AddRef is, carries no barrier; an acq_rel exclusive store
// waits for every store before it, the setters' among them); Release keeps it (its last one destroys the resource).
// Both read once a frame onto the sequence's first line (RefSeqFrame, at the Swap). Off: as before.
REXCVAR_DEFINE_BOOL(renut_refcount_prefetch_ahead, true, "Renut",
                    "Renut's renderer: D3D's AddRef / Release ask for the header of the resource the next call took a "
                    "frame ago (a hint). Exact. In-run A/B 701")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(renut_refcount_relaxed, true, "Renut",
                    "Renut's renderer: D3D's AddRef adds to the guest count without a memory barrier, as the 360's "
                    "InterlockedIncrement. Exact. In-run A/B 703")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// renut-ultimate (2026-12-18): 704 Release's subtract without the barriers (the 360's InterlockedDecrement), an acquire
// fence before the last one destroys the resource; 717 AddRef / Release through the hook's own guest base (a register)
// instead of GuestPtr's base, a load from a line of its own (checked equal at each frame); 718 the sequence's next two
// calls' headers asked for, not one (the game's code between two calls is short: one ahead can land late).
REXCVAR_DEFINE_BOOL(renut_refcount_release_relaxed, true, "Renut",
                    "Renut's renderer: D3D's Release subtracts from the guest count without a memory barrier, as the "
                    "360's InterlockedDecrement (an acquire fence before a destroy). Exact. In-run A/B 704")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(renut_refcount_hook_base, true, "Renut",
                    "Renut's renderer: D3D's AddRef / Release reach the guest count through the hook's guest base. "
                    "Exact. In-run A/B 717")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_BOOL(renut_refcount_prefetch_two, true, "Renut",
                    "Renut's renderer: renut_refcount_prefetch_ahead asks for the next two calls' headers. A hint. "
                    "In-run A/B 718")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
// Port 1405 (host code round, 2026-12-27): the list and its steps are header_seq.h's, the setters' own. The hooks' short way (the
// QuickHooks at the end) stands for all five switches with their defaults. Any switch off: the general way, AddRef and
// Release below, as before. Port 1643: it asks for that only when the list's step does not find the call: with a switch off
// the step finds none (HeaderList::Short), and before Renut's first frame the lists are empty.
struct RefSwitches {
  bool prefetch = false;         // renut_refcount_prefetch_ahead, less A/B 701's off half
  bool relaxed = false;          // renut_refcount_relaxed, less A/B 703's off half
  bool release_relaxed = false;  // A/B 704
  bool two = false;              // A/B 718
  uint8_t stay = 1;              // port 1643: 0 in A/B 1141's off half (port 1725's 2 is the setters' alone)
  bool quick = false;            // the hooks' short way may be taken (asked only where the list has not the call)
};
native::HeaderWords g_ref_words;
constinit native::HeaderList<RefSwitches, true> g_ref_seq(g_ref_words);
// Port 1726: what the list has of a call (header_seq.h): the header's address, and one more when it is a Release.
constexpr u32 RefEntry(u32 resource, bool up) { return up ? resource : resource + 1; }
void RefSeqNote(u32 entry) {
  if (!g_ref_seq.is.prefetch)
    return;
  const auto ahead = g_ref_seq.Note(entry);
  for (const u32 next : {ahead.next, ahead.next2})
    if (next && (next ^ entry) > 1)  // (the same resource again: its line is here)
      __builtin_prefetch(GuestPtr<const u8>(next), 1);  // the common word, the count (port 1643: it will be written), a level's texture
}

// lwarx/stwcx. add on a guest word; returns the old value.
u32 AtomicAddGuest(u32 va, u32 delta) {
  auto *p = GuestPtr<u32>(va);
  if (!p)
    return 0;
  std::atomic_ref<u32> word(*p);
  u32 raw = word.load(std::memory_order_relaxed);
  for (;;) {
    const u32 old = __builtin_bswap32(raw);
    if (word.compare_exchange_weak(raw, __builtin_bswap32(old + delta),
                                   std::memory_order_acq_rel))
      return old;
  }
}

// ---------------------------------------------------------------------------
// EDRAM (D3D's Edram allocator: burnout_unbound_handler_696 and MarkBits 0x8264A020)
// ---------------------------------------------------------------------------

// 0x1800 tiles of 5120 bytes, a bit each (most significant first); the word
// after the bitmap is a sentinel the searches stop at.
constexpr u32 kEdramTiles = 0x1800;
constexpr u32 kEdramWords = kEdramTiles / 32;

struct Edram {
  std::mutex mutex;
  u32 free_tiles = kEdramTiles;
  u32 bits[kEdramWords + 1] = {};
  Edram() { bits[kEdramWords] = 0x55555555u; }
};

Edram &EdramState() {
  static Edram edram;
  return edram;
}

u32 Shr(u32 value, u32 shift) {  // srw: 0 for shifts of 32 and up
  return shift >= 32 ? 0 : value >> shift;
}

void MarkBits(Edram &edram, u32 first, u32 end, bool set) {
  const u32 first_word = first >> 5, last_word = end >> 5;
  const u32 first_bit = first & 31, end_bit = end & 31;
  u32 *p = edram.bits + first_word;
  u32 *const last = edram.bits + last_word;
  if (set) {
    if (first_word == last_word) {
      *p |= Shr(~0u, first_bit) & ~Shr(~0u, end_bit);
      return;
    }
    *p++ |= Shr(~0u, first_bit);
    while (p < last)
      *p++ = ~0u;
    *p |= ~Shr(~0u, end_bit);
  } else {
    if (first_word == last_word) {
      *p &= ~(Shr(~0u, first_bit) & ~Shr(~0u, end_bit));
      return;
    }
    *p++ &= ~Shr(~0u, first_bit);
    while (p < last)
      *p++ = 0;
    *p &= Shr(~0u, end_bit);
  }
}

u32 CountLeadingZeros(u32 v) {
  return v ? u32(__builtin_clz(v)) : 32;
}

// The smallest free run of at least 'tiles', or -1.
i32 AllocateEdram(u32 tiles) {
  Edram &edram = EdramState();
  std::lock_guard lock(edram.mutex);
  if (tiles > edram.free_tiles)
    return -1;
  const u32 *const words = edram.bits;
  const u32 *const sentinel = edram.bits + kEdramWords;
  u32 cursor = 0, best_start = 0, best_length = ~0u;
  for (;;) {
    const u32 *w = words + (cursor >> 5);
    if (w == sentinel)
      break;
    u32 word = *w;
    u32 free_bit = CountLeadingZeros(Shr(~0u, cursor & 31) & ~word);
    if (free_bit == 32) {
      do {
        ++w;
        word = *w;
      } while (word == ~0u);
      if (w == sentinel)
        break;
      free_bit = CountLeadingZeros(~word);
    }
    const u32 *end_word = w;
    u32 end_bit = CountLeadingZeros(Shr(~0u, free_bit) & word);
    if (end_bit == 32) {
      ++end_word;
      while (*end_word == 0)
        ++end_word;
      end_bit = end_word == sentinel ? 0 : CountLeadingZeros(*end_word);
    }
    const u32 start = u32(w - words) * 32 + free_bit;
    const u32 length = u32(end_word - words) * 32 - start + end_bit;
    if (!length)
      break;
    if (length >= tiles && length < best_length) {
      best_start = start;
      best_length = length;
    }
    cursor = start + length;
  }
  if (best_length == ~0u)
    return -1;
  edram.free_tiles -= tiles;
  MarkBits(edram, best_start, best_start + tiles, true);
  return i32(best_start);
}

void FreeEdram(u32 base, u32 tiles) {
  Edram &edram = EdramState();
  std::lock_guard lock(edram.mutex);
  edram.free_tiles += tiles;
  MarkBits(edram, base, base + tiles, false);
}

// ---------------------------------------------------------------------------
// Surfaces
// ---------------------------------------------------------------------------

struct SurfaceRecord {
  d3d::Surface x360;  // D3DSurface header

  RecordKind kind = RecordKind::Surface;
  u32 self_va = 0;
};

// The EDRAM tiles a surface takes (burnout_unbound_handler_086).
u32 EdramTileCount(u32 width, u32 height, u32 format, u32 multisample) {
  const u32 f = format & 0x3F;
  u32 w = width, h = height;
  if (i32(multisample) >= 1)
    h = 2 * height;
  if (multisample == 2)
    w = 2 * width;
  const u32 units = (f == 21 || f == 32 || f == 37) ? 8 : 4;
  return ((h + 15) & ~15u) * 80 * ((w + 79) / 80) * units / 0x1400;
}

// D3D::SetSurfaceHeader(Width, Height, D3DFORMAT, D3DMULTISAMPLE_TYPE,
//     const D3DSURFACE_PARAMETERS*, D3DSurface*, DWORD *pEdramTiles,
//     DWORD *pHiZSize) [0x8263E618]
void SetSurfaceHeader(u32 width, u32 height, u32 format, u32 multisample, u32 parameters_va,
                      be_u32 *s, u32 &edram_tiles, u32 &hiz_size) {
  u32 f = format & 0x3F;
  const bool depth = f == 22 || f == 23;
  if (f == 54)
    f = 7;
  s[1] = 1u;            // ReferenceCount
  s[0] = 4u;            // Common: D3DRTYPE_SURFACE
  s[5] = 0xFFFF0000u;   // BaseFlush
  i32 hiz_base = -1;
  const u32 tiles = EdramTileCount(width, height, format, multisample);
  hiz_size = 0;
  if (depth) {
    u32 w = width, h = height;
    if (i32(multisample) >= 1)
      h = 2 * height;
    if (multisample == 2)
      w = 2 * width;
    hiz_size = (((w + 31) >> 5) * ((h + 15) >> 4)) & 0x7FFFFF;
  }
  const auto *parameters = GuestPtr<const be_u32>(parameters_va);
  u32 base = 0, color_exp_bias = 0;
  if (parameters) {
    base = parameters[0];
    hiz_base = i32(u32(parameters[1]));
    color_exp_bias = parameters[2];
  } else if (depth && !g_hiz_owner.load(std::memory_order_relaxed)) {
    hiz_base = 0;
  }
  u32 pitch_tiles, pitch;
  if (multisample == 0 || multisample == 1) {
    pitch_tiles = 80 * ((width + 79) / 80);
    pitch = (width + 31) & ~31u;
  } else {
    pitch_tiles = 40 * ((width + 39) / 40);
    pitch = (width + 15) & ~15u;
  }
  s[10] = format;  // +0x28 Format
  u32 size = ((width - 1) << 18) | (u32(s[9]) & 7);
  size = native::Insert(size, height - 1, 3, 15);
  s[9] = size;  // +0x24 Size
  s[6] = (((pitch << 2) | (multisample & 3)) << 16) | (pitch_tiles & 0x3FFF);  // +0x18 SurfaceInfo
  u32 format_flags = native::Extract(FormatTableEntry(f), 8, 4);
  if (depth) {
    s[7] = ((format_flags & 1) << 16) | (base & 0xFFF);  // +0x1C DepthInfo
    if (hiz_base == -1) {
      s[8] = 0u;  // +0x20 HiControl
    } else {
      u32 hiz_flag;
      if (parameters && u32(parameters[3]))
        hiz_flag = u32(parameters[3]) - 1;
      else
        hiz_flag = f != 22 ? 1 : 0;
      s[8] = (((hiz_flag & 1) | (u32(hiz_base) << 13)) << 4) | 1;
    }
  } else {
    if (!format_flags && !(format & 0x20000) && (format & 0x600) == 0x600 &&
        (format & 0x1800) == 0x1800 && (format & 0x6000) == 0x6000 && !(format & 0x18000))
      format_flags = 1;
    format_flags = native::Insert(format_flags, color_exp_bias, 4, 6);
    s[7] = ((format_flags & 0x3FF) << 16) | (base & 0xFFF);  // +0x1C ColorInfo
  }
  s[11] = tiles * 0x1400;  // +0x2C EDRAM size
  edram_tiles = tiles;
}

} // namespace

namespace renut::gpu::native {

// D3DSurface *D3DDevice_CreateSurface(UINT Width, UINT Height, D3DFORMAT,
//     D3DMULTISAMPLE_TYPE, const D3DSURFACE_PARAMETERS *pParameters) [0x8263EB88]
// Without parameters the surface gets EDRAM (and the first depth surface HiZ).
u32 CreateSurface(u32 width, u32 height, u32 format, u32 multisample, u32 parameters_va) {
  auto *record = CreateRecord<SurfaceRecord>(RecordKind::Surface);
  if (!record)
    return 0;
  auto *s = reinterpret_cast<be_u32 *>(&record->x360);
  u32 tiles = 0, hiz_size = 0;
  SetSurfaceHeader(width, height, format, multisample, parameters_va, s, tiles, hiz_size);
  s[0] = u32(s[0]) | kCommonD3DCreated;
  if (!parameters_va) {
    const u32 f = u32(s[10]) & 0x3F;
    const bool depth = f == 22 || f == 23;
    const i32 base = AllocateEdram(tiles);
    if (base < 0) {
      DestroyRecord(record);
      return 0;
    }
    if (u32(base) + tiles > 0x800) {
      FreeEdram(u32(base), tiles);
      DestroyRecord(record);
      return 0;
    }
    s[0] = u32(s[0]) | 0x80000000u;  // owns its EDRAM
    s[7] = Insert(s[7], u32(base), 0, 12);
    if (depth && !g_hiz_owner.load(std::memory_order_relaxed)) {
      g_hiz_owner.store(1, std::memory_order_relaxed);
      s[8] = u32(s[8]) & 0x1FFFF;
    }
  }
  return record->self_va;
}

} // namespace renut::gpu::native

namespace {

// ---------------------------------------------------------------------------
// Subresource layout
// ---------------------------------------------------------------------------

// BlockSizeOfGpuFormat (0x821D70A8).
void BlockSize(u32 format, u32 &width, u32 &height) {
  const u32 f = format;
  if (f <= 0x2C) {
    if (f == 0x2C) {
      width = 4, height = 1;
    } else if (f < 0xB) {
      width = height = 1;
    } else if (f <= 0xC) {
      width = 2, height = 1;
    } else if (f <= 0x11) {
      width = height = 1;
    } else if (f <= 0x14) {
      width = height = 4;
    } else if (f == 0x27) {
      width = 4, height = 1;
    } else if (f == 0x28) {
      width = 2, height = 1;
    } else {
      width = height = 1;
    }
  } else if (f == 0x31 || (f > 0x32 && f <= 0x35) || (f > 0x39 && f <= 0x3D)) {
    width = height = 4;
  } else {
    width = height = 1;
  }
}

// AlignTextureDimensions (0x821D7140).
u32 AlignTextureDimensions(u32 &width, u32 &height, u32 &depth, u32 bpp, u32 format,
                           u32 dimension, bool tiled) {
  u32 row_blocks = 32;
  const u32 column_blocks = dimension == 0 ? 1 : 32;
  const u32 depth_align = dimension == 2 ? 4 : 1;
  u32 block_width, block_height;
  BlockSize(format, block_width, block_height);
  if (!tiled) {
    const u32 block_bytes = (block_width * block_height * bpp) >> 3;
    if (block_bytes && 0x100 / block_bytes >= 32)
      row_blocks = 0x100 / block_bytes;
  }
  const u32 wa = block_width * row_blocks, ha = block_height * column_blocks;
  width = (width + wa - 1) & ~(wa - 1);
  height = (height + ha - 1) & ~(ha - 1);
  depth = (depth + depth_align - 1) & ~(depth_align - 1);
  const u32 plane = ((width * bpp) >> 3) * height;
  return dimension == 2 ? (depth * plane + 0xFFF) & ~0xFFFu : ((plane + 0xFFF) & ~0xFFFu) * depth;
}

u32 CeilLog2(u32 v) {
  return 32 - CountLeadingZeros(v - 1);
}

// GetMipTailLevelOffsetCoords (0x8263DD48): bytes from the tail level to
// 'level' within it, and its block coordinates.
u32 MipTailOffset(u32 level, u32 width, u32 height, u32 depth, u32 row_pitch, u32 slice_pitch,
                  u32 format, u32 &x_blocks, u32 &y_blocks, u32 &z) {
  const u32 bpp = FormatBitsPerPixel(format);
  u32 block_width, block_height;
  BlockSize(format, block_width, block_height);
  const u32 log2_width = CeilLog2(width);
  const u32 log2_height = CeilLog2(height);
  const u32 log2_depth = CeilLog2(depth);
  const u32 size[2] = {1u << log2_width, 1u << log2_height};
  u32 coords[2] = {0, 0};
  z = 0;
  const u32 index = log2_height < log2_width ? 1 : 0;
  if (level < 3) {
    coords[index] = u32(16 >> level);
  } else {
    const u32 other = index ^ 1;
    coords[other] = Shr(size[other], level - 2);
    if (coords[other] < 4) {
      u32 slices = log2_depth - level;
      if (slices <= 1)
        slices = 1;
      z = 4 * slices;
    }
  }
  x_blocks = coords[0] / block_width;
  y_blocks = coords[1] / block_height;
  return ((block_width * bpp * coords[0]) >> 3) + coords[1] * row_pitch + z * slice_pitch;
}

// What burnout_unbound_handler_661 reports for one level and array slice of a texture.
struct Subresource {
  u32 address = 0;      // CPU address of the slice of the level
  u32 row_pitch = 0;    // bytes per row of blocks... of texels for the base
  u32 slice_bytes = 0;  // bytes per 2D slice
  u32 level_bytes = 0;  // bytes of the level (all its depth slices)
  u32 tail_offset = 0;  // bytes into the packed mip tail
  u32 width = 0, height = 0, depth = 0;
};

// D3D's subresource layout (burnout_unbound_handler_661), on a texture header.
Subresource SubresourceLayout(u32 texture, u32 slice, u32 level) {
  Subresource out;
  const auto *t = GuestPtr<const be_u32>(texture);
  if (!t)
    return out;
  const u32 dword0 = t[7], dword1 = t[8], dword2 = t[9], dword3 = t[10], dword4 = t[11],
            dword5 = t[12];
  const u32 border = dword3 >> 31;
  const bool tiled = (dword0 >> 31) != 0;
  const u32 dimension = native::Extract(dword5, 9, 2);
  const u32 bpp = FormatBitsPerPixel(dword1);
  const u32 format = dword1 & 0x3F;
  // GetTextureDimensions (0x821D7010).
  const u32 add = ((dword3 >> 30) & 2) + 1;
  u32 width, height, depth = 1;
  if (dimension == 0) {
    width = (dword2 & 0xFFFFFF) + add;
    height = 1;
  } else if (dimension == 2) {
    width = (dword2 & 0x7FF) + add;
    height = ((dword2 >> 11) & 0x7FF) + add;
    depth = (dword2 >> 22) + add;
  } else {
    width = (dword2 & 0x1FFF) + add;
    height = ((dword2 >> 13) & 0x1FFF) + add;
  }
  const u32 b2 = border * 2;
  auto pow2 = [border](u32 v) {
    const u32 shift = border + 32 - CountLeadingZeros(v - 1);
    return shift >= 32 ? 0u : 1u << shift;
  };
  const u32 inner_height = height - b2, inner_width = width - b2;
  u32 pow2_height = pow2(inner_height);
  const u32 pow2_width = pow2(inner_width);
  u32 pow2_depth = dimension == 2 ? pow2(depth - b2) : 1;
  const bool packed_base = (pow2_width <= 16 || pow2_height <= 16) && (dword5 & 0x800);
  u32 address = (level == 0 || packed_base) ? (dword1 & ~0xFFFu) : (dword5 & ~0xFFFu);
  u32 row_pitch = 0, rows = 0, slices_of_level = 1;
  u32 out_width = width, out_height = height, out_depth = depth;
  if (level == 0 && !packed_base) {
    u32 w = width, h = height, d = depth;
    AlignTextureDimensions(w, h, d, bpp, format, dimension, tiled);
    rows = h;
    if (!tiled && !(dword1 & 0x400) && !(dword5 & 0x800) && dimension == 1 && !(dword4 & 0x3C0) &&
        !border) {
      u32 block_width, block_height;
      BlockSize(format, block_width, block_height);
      rows = (block_height + height - 1) & ~(block_height - 1);
    }
    slices_of_level = d;
    row_pitch = dimension == 0 ? (w * bpp) >> 3 : ((native::Extract(dword0, 22, 9) * bpp) << 2) & 0x1FFFFFFCu;
  } else {
    out_width = std::max(Shr(inner_width, level), 1u) + b2;
    out_height = std::max(Shr(inner_height, level), 1u) + b2;
    out_depth = dimension == 2 ? std::max(Shr(depth - b2, level), 1u) + b2 : 1;
    // Slices each level stores: cube faces, or stacked array slices in 4s.
    u32 stored_slices = 1;
    const u32 type = u32(t[0]) & 0xF;
    const bool cube = type == 3 && dimension == 3;
    const bool array = type == 3 && dimension == 1 && (dword1 & 0x400);
    if (cube || array) {
      const u32 align = 1u << ((dword1 >> 9) & 2);
      stored_slices = ((dword2 >> 26) + align) & ~(align - 1);
    }
    u32 log2_width = 31 - CountLeadingZeros(pow2_width);
    u32 log2_height = 31 - CountLeadingZeros(pow2_height);
    u32 log2_depth = 31 - CountLeadingZeros(pow2_depth);
    i32 remaining = i32(level);
    if (packed_base) {
      ++log2_width, ++log2_height, ++log2_depth;
    } else {
      --remaining;
    }
    while (remaining >= 0) {
      if (log2_width)
        --log2_width;
      if (log2_height)
        --log2_height;
      if (log2_depth)
        --log2_depth;
      u32 w = 1u << log2_width, h = 1u << log2_height, d = 1u << log2_depth;
      AlignTextureDimensions(w, h, d, bpp, format, dimension, tiled);
      row_pitch = (w * bpp) >> 3;
      if (((1u << log2_width) <= 16 || (1u << log2_height) <= 16) && (dword5 & 0x800)) {
        rows = h;
        slices_of_level = d;
        u32 x, y, z;
        out.tail_offset = MipTailOffset(u32(remaining), 1u << log2_width, 1u << log2_height,
                                        1u << log2_depth, row_pitch, row_pitch * h, format, x, y,
                                        z);
        address += out.tail_offset;
        break;
      }
      rows = h;
      slices_of_level = d;
      if (remaining > 0) {
        const u32 bytes = dimension == 2 ? (row_pitch * d * h + 0xFFF) & ~0xFFFu
                                         : ((row_pitch * h + 0xFFF) & ~0xFFFu) * d;
        address += bytes * stored_slices;
      }
      --remaining;
    }
  }
  const u32 plane = row_pitch * rows;
  const u32 plane_aligned = (plane + 0xFFF) & ~0xFFFu;
  out.address = plane_aligned * slice + address;
  out.row_pitch = row_pitch;
  if ((dword5 & 0x600) == 0x400) {  // 3D
    out.slice_bytes = plane;
    out.level_bytes = (plane * slices_of_level + 0xFFF) & ~0xFFFu;
  } else {
    out.slice_bytes = plane_aligned;
    out.level_bytes = plane_aligned * slices_of_level;
  }
  out.width = out_width;
  out.height = out_height;
  out.depth = out_depth;
  return out;
}

// ---------------------------------------------------------------------------
// Locks
// ---------------------------------------------------------------------------

// D3D's resource lock (burnout_unbound_handler_649): waits for the GPU to be done with the
// resource (its read fence for a read-only lock), notes the range the CPU
// writes (BaseFlush / MipFlush, in 128-byte lines) and counts the lock.
// Returns the address the CPU writes at.
u32 LockResource(u32 resource, u32 mip_lock, u32 base_address, u32 mip_address, u32 address,
                 u32 size, u32 flags) {
  if (UnleashedCensusOn())
    NoteResourceLock(resource, size);  // banjo-nx (2026-10-26)
  auto *r = GuestPtr<be_u32>(resource);
  if (!r)
    return address;
  const u32 common = r[0];
  // katamari-nx (2026-10-30): does Beautiful Katamari read a texture on the CPU (a resolve result, which Renut does not
  // write back to guest memory: sasrt-nx's resolve readback)? The first 24 READ-ONLY texture / surface locks (flag
  // 0x10, a CPU read), to compare with the resolve destinations of the trace (banjo_renut_diag_resolve_trace). The
  // first version logged every lock: at load time they are all writes (flags 0, the textures' uploads).
  if (((common & 0xF) == 3 || (common & 0xF) == 4) && (flags & 0x10)) {
    static std::atomic<uint32_t> logged{0};
    if (logged.fetch_add(1, std::memory_order_relaxed) < 24)
      RGPU_INFO("[katamari] texture lock: resource {:08X} type {} address {:08X} size {} flags {:X}", resource,
                common & 0xF, address, size, flags);
  }
  if ((common & 0xF) == 3 || (common & 0xF) == 4)
    NoteTextureLockRange(resource, address, size, (flags & 0x10) != 0);  // port 407: a tiled texture it overlaps is hashed whole
  u32 fenced = resource;
  if ((common & 0xF) == 4 && (common & 0x40000000u) && u32(r[6]))
    fenced = r[6];  // a texture level: its texture
  const u32 fence = LoadU32(fenced + ((flags & 0x1010) ? 0xC : 0x8));
  if (fence)
    native::BlockOnFence(native::GlobalDevice(), fence);
  // Unless the lock is read-only or no-overwrite, D3D would then queue a GPU
  // cache invalidation of the range (into the ring, or for another thread a
  // range at device +0x2E38); the host has no GPU caches over guest memory.
  if ((flags & 0x10) || (common & 0x200000u)) {
    if (!(flags & 1)) {
      u32 base, flush_offset;
      if (mip_lock && mip_address) {
        base = mip_address & ~0x7Fu;
        flush_offset = 0x18;
      } else {
        base = base_address & ~0x7Fu;
        flush_offset = 0x14;
      }
      const u32 relative = address - base;
      const u32 first = relative >> 7;
      const u32 end = (relative + size + 0x7F) >> 7;
      const u32 range = LoadU32(resource + flush_offset);
      u32 new_end = range & 0xFFFF;
      u32 new_first = range >> 16;
      if (end > new_end)
        new_end = end;
      if (first < new_first)
        new_first = first;
      StoreU32(resource + flush_offset, (new_first << 16) | new_end);
    }
    if (flags & 0x10)
      address = native::GpuAddress(address) - 0x40000000u;  // the write-combined view
  }
  AtomicAddGuest(resource, 0x100);
  return address;
}

// The lock (burnout_unbound_handler_425) as N&B's code calls it: (resource, blocker type,
// mip lock, base, mip, address, size, flags, cache flags). TU3's build
// dropped the first release's unused second argument (always 0).
u32 LockResource_hook(u32 resource, u32 /*type*/, u32 mip_lock, u32 base_address, u32 mip_address,
                      u32 address, u32 size, u32 flags, u32 /*cache_flags*/) {
  return LockResource(resource, mip_lock, base_address, mip_address, address, size, flags);
}

// void *D3DVertexBuffer_Lock(D3DVertexBuffer*, UINT OffsetToLock, UINT SizeToLock,
//     DWORD Flags) [0x8263D5E8]: the whole buffer.
u32 D3DVertexBuffer_Lock_hook(u32 buffer, u32 /*offset*/, u32 /*size*/, u32 flags) {
  buffer = native::BurnoutVertexBufferHeader(buffer);  // burnout-nx
  const u32 base = LoadU32(buffer + 0x18) & ~3u;
  return LockResource(buffer, 0, base, 0, base, LoadU32(buffer + 0x1C) & 0x3FFFFFC, flags);
}

// void *D3DIndexBuffer_Lock(D3DIndexBuffer*, UINT OffsetToLock, UINT SizeToLock,
//     DWORD Flags) [0x8263D6F8]
u32 D3DIndexBuffer_Lock_hook(u32 buffer, u32 /*offset*/, u32 /*size*/, u32 flags) {
  buffer = native::BurnoutIndexBufferHeader(buffer);  // burnout-nx
  const u32 base = LoadU32(buffer + 0x18);
  return LockResource(buffer, 0, base, 0, base, LoadU32(buffer + 0x1C), flags | 2);
}

// Port 618 (f3-nx v1.0.0 / v1.0.1, YottaImoto/F3NX 5c276b60, its resource.cpp; the save thumbnails; f3_resolve_lock_readback,
// textures.cpp, off): Fallout 3 resolves the frame into its "Screenshot RT" texture and locks the texture's surface
// (D3DSurface_LockRect) to read the pixels on the CPU: the save's thumbnail. Renut keeps a resolve on the host, so the CPU
// read what the memory held before (noise). A lock of the base level of a 32-bit 2D texture a resolve has written now
// reads its texels back into guest memory first (ReadResolvedTextureLocked, after the work queued before the lock), in the
// texture's layout (tiled or linear) and byte order, as the 360's resolve would have written them. Only the addresses
// resolves wrote are looked at (MaybeResolvedTextureVa); each resolve is read back once. Hardened: no write outside the
// level's bytes (GetTextureDataSizes) or past the guest's physical memory; a lock while a command buffer is recorded or the
// renderer is not up reads nothing back.
// Port 2023 (juiced2-nx, EN07Z, 2026-12-28; renut_resolve_lock_by_memory): a lock of a resolve's memory through any header of it, of any
// format: the texels the resolves wrote, in the layout of the header they were resolved through, for the memory is one. Nothing is
// written when the CPU has written there since the resolve (ReadResolvedMemoryLocked). Once per resolve. False: no resolve of the
// memory that can be read so. The way below, for a lock of the resolved texture itself, wrote all of it, also the parts no resolve had
// written, and over what the CPU had put there since: it is left for the larger textures.
[[gnu::noinline]] bool ReadBackResolvedMemoryForLock(u32 texture) {
  const auto *header = GuestPtr<const d3d::BaseTexture>(texture);
  if (!header)
    return false;
  const u32 page = TextureFetch::FromHeader(header->Format).BasePage();
  auto &s = State();
  const u32 device = native::GlobalDevice();
  if (!MaybeResolvedMemory(page) || !s.host_ready || s.shutting_down.load(std::memory_order_acquire) ||
      (device && IsRecordingCommandBuffer(device)))
    return false;
  if (device)
    FlushDeferredVertices(device);
  RunReadyCallbacks();
  struct Readback {
    ResolvedMemory memory;
    bool done = false;
  };
  auto readback = std::make_shared<Readback>();
  render_thread::Queue([readback, page] { readback->done = ReadResolvedMemoryLocked(page, readback->memory); });
  render_thread::Drain();
  ForgetResolvedMemory(page);
  const ResolvedMemory &m = readback->memory;
  if (!readback->done && !m.cpu_wrote)
    return false;
  ForgetResolvedTextureVa(m.texture_va);
  ForgetResolvedTextureVa(texture);
  if (!readback->done)
    return true;
  TextureFetch fetch;
  std::memcpy(fetch.dword, m.fetch, sizeof(m.fetch));
  const TextureLevelLayout layout = GetTextureLevelLayout(fetch, 0);
  u32 base_bytes = 0, mip_bytes = 0;
  GetTextureDataSizes(fetch, base_bytes, mip_bytes);
  const u32 physical = (layout.page << 12) + layout.offset;
  if (layout.in_tail || !layout.pitch_texels || layout.offset >= base_bytes ||
      uint64_t(physical) + (base_bytes - layout.offset) > 0x20000000ull)
    return true;
  const u32 level_bytes = base_bytes - layout.offset;
  const u32 outside = thumbnail::StoreTexels(GuestPhysicalPtr<u8>(physical), level_bytes, m.words.data(), m.width, m.x1, m.y1, m.x2, m.y2,
                                             fetch.Endian(), [&, tiled = fetch.Tiled()](u32 x, u32 y) {
                                               return tiled ? TiledOffset2D(x, y, layout.pitch_texels, 2)
                                                            : (y * layout.pitch_texels + x) * 4u;
                                             });
  rex::memory::MarkStoreCardsAt(REX_KERNEL_MEMORY()->virtual_membase(), 0xA0000000u + physical, level_bytes);  // port 1251
  static std::atomic<uint32_t> logged{0};
  if (logged.fetch_add(1, std::memory_order_relaxed) < 8)
    RGPU_INFO("[thumbnail] resolved texture {:08X} read back for a CPU lock of {:08X}, a header of its memory (page {:05X}): "
              "[{},{},{},{}] of {}x{}, {} pixels outside the level skipped (renut_resolve_lock_by_memory)", m.texture_va, texture, page,
              m.x1, m.y1, m.x2, m.y2, m.width, m.height, outside);
  return true;
}
void ReadBackResolvedForLock(u32 texture) {
  if (!ResolveLockReadbackOn())
    return;
  const bool own = MaybeResolvedTextureVa(texture) && FormatBitsPerPixel(LoadU32(texture + 0x20)) == 32;
  if (ReadBackResolvedMemoryForLock(texture) || !own)
    return;
  const auto *header = GuestPtr<const d3d::BaseTexture>(texture);
  if (!header)
    return;
  const TextureFetch fetch = TextureFetch::FromHeader(header->Format);
  if (fetch.Dimension() != TextureDimension::Tex2D)
    return;
  u32 width = 0, height = 0, depth = 0;
  fetch.Size(width, height, depth);
  if (!width || !height || width > 2048 || height > 2048)
    return;
  const TextureLevelLayout layout = GetTextureLevelLayout(fetch, 0);
  if (layout.in_tail || !layout.pitch_texels || layout.pitch_texels < width)
    return;
  u32 base_bytes = 0, mip_bytes = 0;
  GetTextureDataSizes(fetch, base_bytes, mip_bytes);
  const u32 physical = (layout.page << 12) + layout.offset;
  if (layout.offset >= base_bytes || uint64_t(physical) + (base_bytes - layout.offset) > 0x20000000ull)
    return;
  const u32 level_bytes = base_bytes - layout.offset;
  auto *dest = GuestPhysicalPtr<u8>(physical);
  auto &s = State();
  const u32 device = native::GlobalDevice();
  if (!dest || !s.host_ready || s.shutting_down.load(std::memory_order_acquire) ||
      (device && IsRecordingCommandBuffer(device)))
    return;
  // After the draws and the resolve queued before the lock.
  if (device)
    FlushDeferredVertices(device);
  RunReadyCallbacks();
  struct Readback {
    u32 texture = 0, width = 0, height = 0;
    std::vector<u32> words;
    bool done = false;
  };
  auto readback = std::make_shared<Readback>();
  readback->texture = texture;
  readback->width = width;
  readback->height = height;
  render_thread::Queue([readback] {  // (port 2023: not when another texture was resolved there later)
    readback->done = (!ResolveLockByMemoryOn() || LastResolvedThereLocked(readback->texture)) &&
                     ReadResolvedTextureLocked(readback->texture, readback->width, readback->height, readback->words);
  });
  render_thread::Drain();
  // Once per resolve: its next resolve notes it again (a texture freed and its address reused is not read back for a
  // resolve of the old one).
  ForgetResolvedTextureVa(texture);
  ForgetResolvedMemory(fetch.BasePage());  // port 2023: nor through another header
  if (!readback->done || readback->words.size() < size_t(readback->width) * readback->height) {
    static std::atomic<uint32_t> failed{0};
    if (failed.fetch_add(1, std::memory_order_relaxed) < 8)
      RGPU_INFO("[thumbnail] resolved texture {:08X} ({}x{}) not read back: no readable host texture for it "
                "(f3_resolve_lock_readback)", texture, width, height);
    return;
  }
  // The words are the bytes FF RR GG BB: the guest pixel as an 8in32 texture holds it; stored in the texture's own byte
  // order (resolved_va_table.h GuestPixelWord).
  const u32 endian = fetch.Endian();
  const bool tiled = fetch.Tiled();
  const uint32_t outside = thumbnail::StoreTexels(dest, level_bytes, readback->words.data(), readback->width, 0, 0, readback->width,
                                                  readback->height, endian, [&](u32 x, u32 y) {
                                                    return tiled ? TiledOffset2D(x, y, layout.pitch_texels, 2)
                                                                 : (y * layout.pitch_texels + x) * 4u;
                                                  });
  // Port 1251: the pages written, for Renut's own checks of what it made from them. (Written inside the game's own lock, by the
  // header as the lock found it: not late, so nothing here asks whose memory it is.)
  rex::memory::MarkStoreCardsAt(REX_KERNEL_MEMORY()->virtual_membase(), 0xA0000000u + physical, level_bytes);
  static std::atomic<uint32_t> logged{0};
  if (logged.fetch_add(1, std::memory_order_relaxed) < 8)
    RGPU_INFO("[thumbnail] resolved texture {:08X} read back for a CPU lock: {}x{} ({}, pitch {}, endian {}), first "
              "pixel {:08X}, {} pixels outside the level skipped (f3_resolve_lock_readback)", texture, readback->width,
              readback->height, tiled ? "tiled" : "linear", layout.pitch_texels, endian, readback->words[0], outside);
}

// D3D::LockSurface(D3DBaseTexture*, ArrayIndex, Level, Flags, DWORD *pAddress,
//     DWORD *pRowPitch, DWORD *pSliceBytes, DWORD *pTailOffset) [0x8263E420]:
// the row pitch reported is per row of blocks. (The first release had an
// unused 0 second argument, which TU3's build dropped.)
void LockSurface(u32 texture, u32 slice, u32 level, u32 flags, u32 &address, u32 &row_pitch,
                 u32 &slice_bytes, u32 &tail_offset) {
  if (level == 0 && slice == 0)
    ReadBackResolvedForLock(texture);  // port 618 (f3_resolve_lock_readback, off: nothing)
  const Subresource sub = SubresourceLayout(texture, slice, level);
  const u32 dword1 = LoadU32(texture + 0x20);
  u32 block_width, block_height;
  BlockSize(dword1 & 0x3F, block_width, block_height);
  row_pitch = sub.row_pitch * block_height;
  slice_bytes = sub.slice_bytes;
  tail_offset = sub.tail_offset;
  address = LockResource(texture, level, dword1 & ~0xFFFu, LoadU32(texture + 0x30) & ~0xFFFu,
                         sub.address - sub.tail_offset, sub.level_bytes, flags) +
            sub.tail_offset;
}

void D3D_LockSurface_hook(u32 texture, u32 slice, u32 level, u32 flags, mapped_u32 address,
                          mapped_u32 row_pitch, mapped_u32 slice_bytes, mapped_u32 tail_offset) {
  u32 a, p, s, t;
  LockSurface(texture, slice, level, flags, a, p, s, t);
  if (address)
    *address = a;
  if (row_pitch)
    *row_pitch = p;
  if (slice_bytes)
    *slice_bytes = s;
  if (tail_offset)
    *tail_offset = t;
}

// D3D::Lock2DSurface(D3DBaseTexture*, ArrayIndex, Level, D3DLOCKED_RECT*,
//     const RECT*, DWORD Flags) [0x82626EB0] (TU3: no unused 0 second argument)
void D3D_Lock2DSurface_hook(u32 texture, u32 slice, u32 level, mapped_u32 locked_rect,
                            mapped_u32 rect, u32 flags) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  u32 address, row_pitch, slice_bytes, tail_offset;
  LockSurface(texture, slice, level, flags, address, row_pitch, slice_bytes, tail_offset);
  if (rect) {
    const u32 bpp = FormatBitsPerPixel(LoadU32(texture + 0x20));
    address += ((bpp * u32(rect[0])) >> 3) + u32(rect[1]) * row_pitch;
  }
  if (locked_rect) {
    locked_rect[0] = row_pitch;  // Pitch
    locked_rect[1] = address;    // pBits
  }
}

// D3D::Lock3DSurface(D3DBaseTexture*, UINT Level, D3DLOCKED_BOX*, const D3DBOX*,
//     DWORD Flags) [0x8263E570]
void D3D_Lock3DSurface_hook(u32 texture, u32 level, mapped_u32 locked_box, mapped_u32 box,
                            u32 flags) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  u32 address, row_pitch, slice_bytes, tail_offset;
  LockSurface(texture, 0, level, flags, address, row_pitch, slice_bytes, tail_offset);
  if (box) {
    const u32 bpp = FormatBitsPerPixel(LoadU32(texture + 0x20));
    address += ((bpp * u32(box[0])) >> 3) + u32(box[1]) * row_pitch + u32(box[4]) * slice_bytes;
  }
  if (locked_box) {
    locked_box[0] = row_pitch;    // RowPitch
    locked_box[1] = slice_bytes;  // SlicePitch
    locked_box[2] = address;      // pBits
  }
}

// ilomilo-nx (2026-11-24; renut-ultimate port 287): the forms of a later XDK, which keep the first release's unused
// second argument (docs/xdk-notes.md: there at 11164, 20209 and 21250). Not bound here (Katamari's XDK 2.0.5632 has
// the base's forms); a port at such an XDK binds these at the three functions' addresses in place of the base's hooks
// (BANJO_RENUT_HOOK(sub_<address>, LockResource_unused_hook), and the two surface locks), after checking the registers
// each reads (tools/arg_regs_compare.py). ilomilo's (XDK 2.0.20209): D3D_Lock2DSurface reads r3 and r5-r9 (r4 unused)
// and calls D3D_LockSurface with (texture, r4, slice r5, level r6, flags r7, the four outputs r8-r10 and +84 on the
// stack); D3D_LockResource reads r3-r10, one more than the base's form. Lock3DSurface keeps the base's form (it calls
// LockSurface with 0, 0 for the unused argument and the slice).
[[maybe_unused]] u32 LockResource_unused_hook(u32 resource, u32 /*unused*/, u32 type, u32 mip_lock, u32 base_address,
                                              u32 mip_address, u32 address, u32 size, u32 flags, u32 cache_flags) {
  return LockResource_hook(resource, type, mip_lock, base_address, mip_address, address, size, flags, cache_flags);
}
[[maybe_unused]] void D3D_LockSurface_unused_hook(u32 texture, u32 /*unused*/, u32 slice, u32 level, u32 flags,
                                                  mapped_u32 address, mapped_u32 row_pitch, mapped_u32 slice_bytes,
                                                  mapped_u32 tail_offset) {
  D3D_LockSurface_hook(texture, slice, level, flags, address, row_pitch, slice_bytes, tail_offset);
}
[[maybe_unused]] void D3D_Lock2DSurface_unused_hook(u32 texture, u32 /*unused*/, u32 slice, u32 level,
                                                    mapped_u32 locked_rect, mapped_u32 rect, u32 flags) {
  D3D_Lock2DSurface_hook(texture, slice, level, locked_rect, rect, flags);
}
// Port 2051 (brazuca-nx, xsaja, 2026-12-28): at XDK 2.0.21250 the entry points above D3D_Lock2DSurface pass that argument on as well:
// D3DLineTexture_LockRect (texture r3, unused r4, level r5, locked rect r6, rect r7, flags r8) and D3DSurface_LockRect (surface r3, unused r4,
// locked rect r5, rect r6, flags r7). With the base's forms the game got its pBits through the wrong pointer: the peer's first start on the
// Switch crashed on it. Bound as those above; not here.
void D3DLineTexture_LockRect_hook(u32 texture, u32 level, mapped_u32 locked_rect, mapped_u32 rect, u32 flags);
void D3DSurface_LockRect_hook(u32 surface, mapped_u32 locked_rect, mapped_u32 rect, u32 flags);
[[maybe_unused]] void D3DLineTexture_LockRect_unused_hook(u32 texture, u32 /*unused*/, u32 level, mapped_u32 locked_rect,
                                                          mapped_u32 rect, u32 flags) {
  D3DLineTexture_LockRect_hook(texture, level, locked_rect, rect, flags);
}
[[maybe_unused]] void D3DSurface_LockRect_unused_hook(u32 surface, u32 /*unused*/, mapped_u32 locked_rect, mapped_u32 rect,
                                                      u32 flags) {
  D3DSurface_LockRect_hook(surface, locked_rect, rect, flags);
}

// The lock entry points, which only pick the texture, slice and level.
void D3DArrayTexture_LockRect_hook(u32 texture, u32 slice, u32 level, mapped_u32 locked_rect,
                                   mapped_u32 rect, u32 flags) {  // 0x8263E958
  D3D_Lock2DSurface_hook(texture, slice, level, locked_rect, rect, flags);
}
void D3DLineTexture_LockRect_hook(u32 texture, u32 level, mapped_u32 locked_rect, mapped_u32 rect,
                                  u32 flags) {  // 0x8263EA50
  D3D_Lock2DSurface_hook(texture, 0, level, locked_rect, rect, flags);
}
void D3DSurface_LockRect_hook(u32 surface, mapped_u32 locked_rect, mapped_u32 rect,
                              u32 flags) {  // 0x8263ECF0: a texture level's surface
  const u32 info = LoadU32(surface + 0x1C);
  D3D_Lock2DSurface_hook(LoadU32(surface + 0x18), native::Extract(info, 22, 6), info >> 28,
                         locked_rect, rect, flags);
}
void D3DVolume_LockBox_hook(u32 volume, mapped_u32 locked_box, mapped_u32 box,
                            u32 flags) {  // 0x8263ED58
  D3D_Lock3DSurface_hook(LoadU32(volume + 0x18), LoadU32(volume + 0x1C) >> 28, locked_box, box,
                         flags);
}

// void D3D::UnlockResource(D3DResource *pResource, DWORD BaseAddress,
//     DWORD MipAddress) [0x8263D360]: the end of every Lock (D3DVertexBuffer_Unlock,
// D3DSurface_UnlockRect, D3DArrayTexture_UnlockRect...), after the CPU has
// written the data. The last unlock clears the written ranges, which D3D
// flushes from the CPU cache first. N&B's font cache (burnout_unbound_handler_702) writes
// each glyph between D3DLineTexture_LockRect and D3DArrayTexture_UnlockRect.
void D3D_UnlockResource_hook(u32 resource, u32 /*base_address*/, u32 mip_address) {
  resource = native::BurnoutHeaderShadow(resource);  // burnout-nx: never count locks in a game-built header
  const u32 old = AtomicAddGuest(resource, ~0xFFu);  // -0x100
  if ((old & 0xF00) == 0x100) {
    if (LoadU32(resource + 0x14) != 0xFFFF0000u)
      StoreU32(resource + 0x14, 0xFFFF0000u);
    if (mip_address && LoadU32(resource + 0x18) != 0xFFFF0000u)
      StoreU32(resource + 0x18, 0xFFFF0000u);
  }
  // Port 459 (2026-11-30; a sweep of the tree for hot-path costs): port 407's lock-range scan only for a texture or a
  // surface (the types LockResource notes ranges for); every unlock is noted for the textures' check as before.
  const auto *r = GuestPtr<const be_u32>(resource);
  const u32 type = r ? u32(r[0]) & 0xF : 0u;
  NoteTextureUnlocked(resource, type == 3 || type == 4);
}

// void D3DVertexBuffer_Unlock(D3DVertexBuffer*) [0x8263D638]
void D3DVertexBuffer_Unlock_hook(u32 buffer) {
  buffer = native::BurnoutHeaderShadow(buffer);  // burnout-nx: its shadow, when it has one
  D3D_UnlockResource_hook(buffer, LoadU32(buffer + 0x18) & ~3u, 0);
}

// void D3DSurface_UnlockRect(D3DSurface*) [0x8263ED78]
void D3DSurface_UnlockRect_hook(u32 surface) {
  const u32 texture = LoadU32(surface + 0x18);
  D3D_UnlockResource_hook(texture, LoadU32(texture + 0x20) & ~0xFFFu,
                          LoadU32(texture + 0x30) & ~0xFFFu);
}

// ---------------------------------------------------------------------------
// Destruction
// ---------------------------------------------------------------------------

// D3D's teardown of a resource (the per-type cases of D3DResource_Destroy
// 0x821D7A00): wait for the GPU to be done with it, free its data, then the
// header. The native D3D frees what it allocated; memory N&B's code
// allocated goes back to N&B's allocator.
void DestroyGuestResource(u32 resource) {
  auto *r = GuestPtr<be_u32>(resource);
  if (!r)
    return;
  const bool owned = OwnsHeader(resource);
  auto free_data = [owned](u32 va) {
    if (!va)
      return;
    if (owned)
      FreePhysical(va);
    else
      GameXMemFree(va, kAllocPhysical);
  };
  const u32 common = r[0];
  auto wait = [&] {
    if (const u32 fence = r[2])
      native::BlockOnFence(native::GlobalDevice(), fence);
  };
  switch (common & 0xF) {
  case 1:  // vertex buffer
    wait();
    free_data(u32(r[6]) & ~3u);
    break;
  case 2:  // index buffer
  case 7:  // pixel shader: its physical part
  case 8:  // constant buffer
    wait();
    free_data(r[6]);
    break;
  case 3:  // texture: base and mip data
    wait();
    free_data(u32(r[8]) & ~0xFFFu);
    free_data(u32(r[12]) & ~0xFFFu);
    break;
  case 4:  // surface (a texture level's: nothing of its own)
    if (!(common & 0x40000000u)) {
      if (common & 0x80000000u)
        FreeEdram(u32(r[7]) & 0xFFF, u32(r[11]) / 0x1400);
      if (u32(r[8]) & 1)
        g_hiz_owner.store(0, std::memory_order_relaxed);
    }
    break;
  case 6:  // vertex shader: its physical part
    wait();
    free_data(r[8]);
    break;
  case 9:  // command buffer: its memory, unless the caller owns it. Its
           // allocator's segments: none, it records on the host.
    wait();
    if (u32(r[0x98 / 4]) && !(u32(r[0x6C / 4]) & 0x10000))
      free_data(r[0x98 / 4]);
    break;
  default:
    // Port 1273 (MPayne3-nx, 2026-12-26): types 10 to 12 of a late XDK, which leaked. Renut makes none of them.
    if (constexpr bool late = d3d::kLateDestroyTypes; late) {
      if (const d3d::late::DestroyWords words = d3d::late::DestroyWordsOf(common & 0xF, late); words.physical) {
        wait();
        free_data(r[words.physical / 4]);
        if (const u32 header = words.header ? u32(r[words.header / 4]) : 0u; header && !owned)
          GameXMemFree(header, kAllocHeader);
      }
    }
    break;
  }
  if (owned)
    FreeHeader(resource);
  else
    GameXMemFree(resource, kAllocHeader);
}

// void D3DResource_Destroy(D3DResource *pThis) [0x821D7A00]
void D3DResource_Destroy_hook(u32 resource) {
  if (UnleashedCensusOn())
    ForgetHookResource(resource);  // banjo-nx (2026-10-26)
  RecordKind kind;
  if (!records::Lookup(resource, &kind)) {
    // Resources N&B's D3D created: drop any host object attached to them
    // (surfaces, every texture variant, command buffer recordings and
    // in-place shaders; each is a no-op otherwise), after the work queued
    // before that uses them. The teardown waits for the resource's fence,
    // so the game reuses the memory only once the render thread is past it.
    ReleaseCommandBuffer(resource);
    render_thread::Queue([resource] {
      ReleaseHostSurfaceLocked(resource);
      ReleaseHostTextureLocked(resource);
      ReleaseGuestShaderLocked(resource);
    });
    ForgetInPlaceShader(resource);  // blur-nx (2026-11-13, #13's fix): after the item above is queued
    DestroyGuestResource(resource);
    return;
  }
  // The renderer's own objects: destroyed after the draws queued before that
  // use them (the destroy functions take State().mutex themselves).
  switch (kind) {
  case RecordKind::VertexShader:
  case RecordKind::PixelShader:
    if (auto *shader = FindRecord<ShaderRecord>(resource, kind)) {
      // Port 1572 (tabletennis-nx, 2026-12-11; its hand-off of 2026-12-27, reworked): a shader whose destroy is queued already is
      // not queued again. A run of 740 s crashed destroying one twice on the render thread: the game's effect pass keeps references
      // of its own in line, and the count reached 0 a second time before the first destroy ran. The mark goes with the record.
      if (__atomic_exchange_n(&shader->destroy_queued, uint8_t(1), __ATOMIC_ACQ_REL)) [[unlikely]] {
        RGPU_WARN("Shader record {:#010x} released to 0 again before its destroy ran: destroyed once", resource);
        break;
      }
      render_thread::QueueUnlocked([shader] { DestroyShaderRecord(shader); });
    }
    break;
  case RecordKind::VertexDeclaration:
    if (auto *declaration = FindRecord<VertexDeclarationRecord>(resource, kind))
      render_thread::QueueUnlocked([declaration] { DestroyVertexDeclarationRecord(declaration); });
    break;
  case RecordKind::Surface:
    if (auto *surface = FindRecord<SurfaceRecord>(resource, kind)) {
      auto *s = reinterpret_cast<be_u32 *>(&surface->x360);
      const u32 common = s[0];
      if (common & 0x80000000u)
        FreeEdram(u32(s[7]) & 0xFFF, u32(s[11]) / 0x1400);
      if (u32(s[8]) & 1)
        g_hiz_owner.store(0, std::memory_order_relaxed);
      render_thread::Queue([resource] { ReleaseHostSurfaceLocked(resource); });
      render_thread::QueueUnlocked([surface] { DestroyRecord(surface); });
    }
    break;
  default:
    break;
  }
}

// D3DSurface *D3DDevice_CreateSurface(...) [0x8263EB88]
u32 D3DDevice_CreateSurface_hook(u32 width, u32 height, u32 format, u32 multisample,
                                 u32 parameters) {
  return native::CreateSurface(width, height, format, multisample, parameters);
}

// ---------------------------------------------------------------------------
// Reference counts and descriptions
// ---------------------------------------------------------------------------

constexpr u32 kCommonTextureLevel = 0x40000000u;  // a surface or volume of a texture's level

u32 Slw(u32 value, u32 amount) {  // slw: 6-bit amount, 32 and up gives 0
  amount &= 63;
  return amount >= 32 ? 0 : value << amount;
}

bool IsTextureLevel(u32 common) {
  return (common & 0xF) == 4 && (common & kCommonTextureLevel);
}

// ULONG D3DResource_AddRef(D3DResource*) [0x821D7DB0]: a texture level's first
// reference is also one on its texture.
// burnout-nx (2026-11-24): headers the GAME builds itself (its statically linked XGraphics: XGSetTextureHeader and
// kin, or its streaming loader) have XDK 2.0.2417's layout, not N&B's, which Renut's records and every reader in it
// use. Found with RenderDoc (run renut11): every movie draw sampled a 1x1 placeholder, because SetTexture read the
// format words of a game-built texture header 12 bytes too far.
//   2417:  +0 Common (type in bits 16-18, the reference count in the low byte, bit 31 an index buffer's 32-bit
//          indices), +8 Fence; a texture: +12 ReadFence, +16 the six format words; a vertex buffer: +12, +16 its two
//          fetch words; an index buffer: +12 Address, +16 Size (D3DDevice_CreateVertexBuffer sub_823844D0 and
//          CreateIndexBuffer sub_82384600 fill them so; SetTexture sub_82380388 reads +16..+36).
//   N&B:   +0 Common (type in the low four bits), +4 ReferenceCount, ... +0x14 BaseFlush, a texture: +0x18
//          MipFlush, +0x1C the format words; a vertex buffer: +0x18 its fetch words; an index buffer: +0x18, +0x1C.
// A game-built header gets a SHADOW header of N&B's layout in Renut's own memory, refreshed from the game's at every
// bind; the device's slots hold the shadow, so the render side reads one layout only.
std::mutex g_shadow_mutex;
std::unordered_map<u32, u32> g_shadow_of;      // the game's header -> its shadow
std::unordered_map<u32, u32> g_shadow_origin;  // a shadow -> the game's header

bool ForeignHeader(u32 va) {
  RecordKind kind;
  return va && !OwnsHeader(va) && !records::Lookup(va, &kind);
}

// burnout-nx (2026-11-25, the console profile of a split-screen session: ShadowHeader 8.3 % of the game's main
// thread, with the lock's calls and the map's another 5 %): the common path of a bind without a lock. A header's
// shadow never changes and is never freed, so the pair (header, shadow) is kept in a direct-mapped table of
// atomic words read first; a miss takes the locked path below and fills the entry.
constexpr u32 kShadowCacheSize = 8192;
std::atomic<uint64_t> g_shadow_cache[kShadowCacheSize];
inline u32 ShadowCacheIndex(u32 foreign) { return ((foreign >> 2) * 0x9E3779B1u) >> 19; }
// burnout-nx (2026-11-27, the console profile of the owner's split-screen session on the PGO build: the three
// Burnout...Header functions 7.0 % of the game's main thread at about 2,800 draws a frame): a header that has a
// shadow is a game-built one and stays one. Renut's own records all come from its record heap (AllocHeader,
// records::Make), never from the game's memory, so an address in the table cannot turn into a record of Renut's
// own; the table answers before the two registry lookups of ForeignHeader.
inline bool ForeignHeaderFast(u32 va) {
  if (va && u32(g_shadow_cache[ShadowCacheIndex(va)].load(std::memory_order_relaxed) >> 32) == va)
    return true;
  return ForeignHeader(va);
}

u32 ShadowFor(u32 foreign, u32 size) {
  const uint64_t cached = g_shadow_cache[ShadowCacheIndex(foreign)].load(std::memory_order_relaxed);
  if (foreign && u32(cached >> 32) == foreign)
    return u32(cached);
  std::lock_guard lock(g_shadow_mutex);
  if (const auto it = g_shadow_of.find(foreign); it != g_shadow_of.end()) {
    g_shadow_cache[ShadowCacheIndex(foreign)].store(uint64_t(foreign) << 32 | it->second, std::memory_order_relaxed);
    return it->second;
  }
  // Every shadow has the size of the largest kind (a texture's 0x34, rounded up): the game frees its own headers
  // without telling Direct3D and builds another kind at the same address, so a shadow made for a vertex buffer
  // (0x20) was later filled as a texture and wrote past its block: the record heap's lists broke and the next
  // allocation crashed (the race's loading, 2026-11-24; the stack is in docs/burnout-progress.md).
  (void)size;
  const u32 shadow = AllocHeader(0x40);
  if (shadow) {
    g_shadow_of[foreign] = shadow;
    g_shadow_origin[shadow] = foreign;
    // burnout-nx (2026-11-25): shadows are never freed (one per distinct game-built header address). Their count is
    // logged at every power of two from 256 on, to measure the growth over a long session (docs/known-issues.md, 7).
    const size_t n = g_shadow_of.size();
    if (n >= 256 && (n & (n - 1)) == 0)
      RGPU_INFO("[burnout] shadow headers: {} ({} KiB of the record heap)", n, n * 0x40 / 1024);
  }
  return shadow;
}

// The shadow of a game-built header, with its fixed words written when it is new or when the game has built another
// kind of resource at that address since (Common differs). The reference count is set ONCE and far from zero:
// Renut's own binds add and release references on the shadow, and a count rewritten to 1 at every bind (the first
// form of this code) let an unbind release the last one, so the shadow was destroyed while the maps still named it:
// later writes went into freed blocks of the record heap and its next allocation crashed (the race's loading).
// A shadow is never destroyed; the game's header and its data are the game's to free.
std::unordered_map<u32, u32> g_shadow_common;  // a shadow -> the Common it was last initialised with
constexpr u32 kShadowReferences = 0x40000000u;
// burnout-nx (2026-11-25): the Common a shadow was last initialised with is also kept in the shadow's last word
// (word 15 of its 0x40 bytes: the largest record, a texture's, ends at 0x34), so a bind whose kind has not
// changed is answered by one load. Anything else, a word overwritten included, takes the locked path as before.
constexpr u32 kShadowMarkWord = 15;
constexpr u32 kShadowMark = 0x5AD0C0DEu;
be_u32 *ShadowHeader(u32 foreign, u32 common, bool texture, u32 *shadow_out) {
  const u32 shadow = ShadowFor(foreign, 0x40);
  auto *h = GuestPtr<be_u32>(shadow);
  *shadow_out = h ? shadow : 0;
  if (!h)
    return nullptr;
  if (u32(h[kShadowMarkWord]) == (common ^ kShadowMark))
    return h;
  std::lock_guard lock(g_shadow_mutex);
  const auto it = g_shadow_common.find(shadow);
  if (it == g_shadow_common.end() || it->second != common) {
    for (u32 i = 0; i < 0x40 / 4; ++i)
      h[i] = 0u;
    h[0] = common;
    h[1] = kShadowReferences;
    h[5] = 0xFFFF0000u;    // BaseFlush: not flushed
    if (texture)
      h[6] = 0xFFFF0000u;  // MipFlush
    g_shadow_common[shadow] = common;
  }
  h[kShadowMarkWord] = common ^ kShadowMark;
  return h;
}

// The binds of Renut's own records (BindSwap, after Release).
std::mutex g_bind_mutex;
constexpr u32 kBindSlots = 54;
std::atomic<u32> g_bind_slot[kBindSlots];
std::unordered_map<u32, u32> g_bind_count;
std::unordered_set<u32> g_bind_deferred;  // released by the game while bound: destroyed at the last unbind

u32 AddRef(u32 resource, bool noted = false) {  // noted: in the refcount list already (port 1405)
  if (!GuestPtr<u8>(resource))
    return 0;
  // burnout-nx: a game-built header counts in the low byte of its Common, as this XDK's own AddRef does.
  if (ForeignHeader(resource)) {
    const u32 common = LoadU32(resource);
    StoreU32(resource, (common & ~0xFFu) | ((common + 1) & 0xFF));
    return (common + 1) & 0xFF;
  }
  if (!noted)
    RefSeqNote(RefEntry(resource, true));  // renut-ultimate (A/B 701)
  u32 count;
  if (g_ref_seq.is.relaxed) {  // renut-ultimate (A/B 703): no barrier, as the 360's InterlockedIncrement
    std::atomic_ref<u32> word(*GuestPtr<u32>(resource + 4));
    u32 raw = word.load(std::memory_order_relaxed);
    while (!word.compare_exchange_weak(raw, __builtin_bswap32(__builtin_bswap32(raw) + 1u), std::memory_order_relaxed)) {
    }
    count = __builtin_bswap32(raw) + 1u;
  } else {
    count = AtomicAddGuest(resource + 4, 1) + 1;
  }
  if (count == 1) {  // burnout-nx: referenced again while its destroy waited for the last unbind
    std::lock_guard lock(g_bind_mutex);
    g_bind_deferred.erase(resource);
  }
  if (count == 1 && IsTextureLevel(LoadU32(resource)))
    AddRef(LoadU32(resource + 0x18));
  return count;
}

// ULONG D3DResource_Release(D3DResource*) [0x821D7C20]: the last release
// destroys it, and a texture level's releases its texture.
u32 Release(u32 resource, bool noted = false) {
  if (!GuestPtr<u8>(resource))
    return 0;
  // burnout-nx: a game-built header (see above): its own count; the memory is the game's, so nothing is destroyed.
  if (ForeignHeader(resource)) {
    const u32 common = LoadU32(resource);
    const u32 count = common & 0xFF;
    if (count > 1) {
      StoreU32(resource, (common & ~0xFFu) | (count - 1));
      return count - 1;
    }
    return 0;
  }
  if (!noted)
    RefSeqNote(RefEntry(resource, false));  // renut-ultimate (A/B 701)
  u32 count;
  if (g_ref_seq.is.release_relaxed) {  // renut-ultimate (A/B 704): no barrier, as the 360's InterlockedDecrement
    std::atomic_ref<u32> word(*GuestPtr<u32>(resource + 4));
    u32 raw = word.load(std::memory_order_relaxed);
    while (!word.compare_exchange_weak(raw, __builtin_bswap32(__builtin_bswap32(raw) - 1u), std::memory_order_relaxed)) {
    }
    count = __builtin_bswap32(raw) - 1u;
    if (!count)
      std::atomic_thread_fence(std::memory_order_acquire);
  } else {
    count = AtomicAddGuest(resource + 4, ~0u) - 1;
  }
  if (count)
    return count;
  {
    // burnout-nx (2026-11-24): still bound to the device: destroyed at its last unbind (see BurnoutBind below).
    std::lock_guard lock(g_bind_mutex);
    if (const auto it = g_bind_count.find(resource); it != g_bind_count.end() && it->second) {
      g_bind_deferred.insert(resource);
      return 0;
    }
  }
  if (IsTextureLevel(LoadU32(resource)))
    Release(LoadU32(resource + 0x18));
  D3DResource_Destroy_hook(resource);
  return 0;
}

// burnout-nx (2026-11-24): XDK 2.0.2417 keeps a resource alive while it is bound. Its SetTexture (sub_82380388),
// SetStreamSource (sub_8237D790), SetIndices (sub_8237D890) and SetRenderTarget (sub_8237DDD0) add 0x80000 to the
// Common of what they bind and take it off what they unbind, and destroy the unbound resource (sub_82383F80) when
// that count and the application's (the low byte) are both zero. N&B's XDK, whose behaviour Renut's records have, keeps
// no such count: there a title must not release what is bound. This game does: it releases the intro movie's textures
// and buffers while they are bound, and Renut then destroyed them at once, so the next SetTexture's fence stamp on the
// "previous" texture went into a freed record and broke the record heap (the crash at the race's loading; found by
// keeping freed records filled and watched). So: a count of binds per record of Renut's own, kept on the host, and
// the destroy put off to the last unbind. Slots: 0-31 textures, 32-47 streams, 48 the index buffer, 49-52 render
// targets, 53 the depth surface.
void BindSwap(u32 slot, u32 now) {
  if (slot >= kBindSlots)
    return;
  // burnout-nx (2026-11-25, the console profiles of the race and of a split-screen session: this lock, the count's
  // map and its allocations were about 5 % of the game's main thread): a shadow of a game-built header is never
  // destroyed, so its binds need no count, and most binds are of shadows. A shadow is known by its reference word,
  // set once far from zero (kShadowReferences; a record of Renut's own never comes near it). A bind that neither
  // brings nor displaces a counted record now takes no lock and touches no map; the slot is an atomic word, so each
  // caller settles the record its own exchange displaced.
  const auto uncounted = [](u32 r) { return !r || LoadU32(r + 4) >= (kShadowReferences >> 1); };
  if (g_bind_slot[slot].load(std::memory_order_relaxed) == now)
    return;
  u32 destroy = 0;
  if (uncounted(now)) {
    const u32 previous = g_bind_slot[slot].exchange(now, std::memory_order_acq_rel);
    if (previous == now || uncounted(previous))
      return;
    std::lock_guard lock(g_bind_mutex);
    if (const auto it = g_bind_count.find(previous); it != g_bind_count.end()) {
      if (it->second && --it->second == 0) {
        g_bind_count.erase(it);
        if (g_bind_deferred.erase(previous))
          destroy = previous;
      }
    }
  } else {
    std::lock_guard lock(g_bind_mutex);
    const u32 previous = g_bind_slot[slot].exchange(now, std::memory_order_acq_rel);
    if (previous == now)
      return;
    if (OwnsHeader(now))
      ++g_bind_count[now];
    if (!uncounted(previous)) {
      if (const auto it = g_bind_count.find(previous); it != g_bind_count.end()) {
        if (it->second && --it->second == 0) {
          g_bind_count.erase(it);
          if (g_bind_deferred.erase(previous))
            destroy = previous;
        }
      }
    }
  }
  if (destroy) {
    if (IsTextureLevel(LoadU32(destroy)))
      Release(LoadU32(destroy + 0x18));
    D3DResource_Destroy_hook(destroy);
  }
}

// D3DRESOURCETYPE D3DResource_GetType(D3DResource*) [0x821D7630]: textures
// by dimension (line 0x14, 2D 3 or array 0x13, volume 0x11, cube 0x12), a
// volume texture's level 0x10, otherwise the Common type.
u32 ResourceType(u32 resource) {
  const u32 common = LoadU32(resource);
  const u32 type = common & 0xF;
  if (type == 3) {
    switch (native::Extract(LoadU32(resource + 0x30), 9, 2)) {
      case 3: return 0x12;
      case 2: return 0x11;
      case 0: return 0x14;
      default: return (LoadU32(resource + 0x20) & 0x400) ? 0x13 : 3;
    }
  }
  if (type == 4 && (common & kCommonTextureLevel) &&
      (LoadU32(LoadU32(resource + 0x18) + 0x30) & 0x600) == 0x400)
    return 0x10;
  return type;
}

// _GetTextureDimensions (0x821D7010): from dword 2, by dimension, with the
// border's two texels.
void TextureDimensions(u32 texture, u32 &width, u32 &height, u32 &depth) {
  const u32 size = LoadU32(texture + 0x24);
  const u32 add = ((LoadU32(texture + 0x28) >> 31) << 1) + 1;
  switch (native::Extract(LoadU32(texture + 0x30), 9, 2)) {
    case 0:
      width = (size & 0xFFFFFF) + add;
      height = depth = 1;
      break;
    case 2:
      width = (size & 0x7FF) + add;
      height = ((size >> 11) & 0x7FF) + add;
      depth = (size >> 22) + add;
      break;
    default:
      width = (size & 0x1FFF) + add;
      height = ((size >> 13) & 0x1FFF) + add;
      depth = 1;
      break;
  }
}

// _GetGpuTextureDimensions (0x8263DCA8): the same from a fetch constant; a
// 2D one's depth is its array size.
void GpuTextureDimensions(u32 fetch, u32 &width, u32 &height, u32 &depth) {
  const u32 size = LoadU32(fetch + 8);
  const u32 add = ((LoadU32(fetch + 0xC) >> 31) << 1) + 1;
  switch (native::Extract(LoadU32(fetch + 0x14), 9, 2)) {
    case 0:
      width = (size & 0xFFFFFF) + add;
      height = depth = 1;
      break;
    case 2:
      width = (size & 0x7FF) + add;
      height = ((size >> 11) & 0x7FF) + add;
      depth = (size >> 22) + add;
      break;
    default:
      width = (size & 0x1FFF) + add;
      height = ((size >> 13) & 0x1FFF) + add;
      depth = (size >> 26) + 1;
      break;
  }
}

struct LevelSize {
  u32 width = 0, height = 0, depth = 0, pitch = 0, size = 0;
};

// burnout_unbound_handler_011(D3DBaseTexture*, UINT Level, ...): a level's dimensions, its
// row pitch and its size, as the descriptions report them.
LevelSize LevelLayout(u32 texture, u32 level) {
  LevelSize out;
  const auto *t = GuestPtr<const be_u32>(texture);
  if (!t)
    return out;
  const u32 dword0 = t[7], dword1 = t[8], dword3 = t[10], dword4 = t[11], dword5 = t[12];
  const u32 format = dword1 & 0x3F;
  const u32 bpp = FormatBitsPerPixel(dword1);
  const u32 type = ResourceType(texture);
  const u32 dimension = native::Extract(dword5, 9, 2);
  const bool tiled = (dword0 >> 31) != 0;
  u32 width, height, depth;
  TextureDimensions(texture, width, height, depth);
  u32 aw, ah, ad, pitch;
  auto header_pitch = [&] { return ((native::Extract(dword0, 22, 9) * bpp) & 0x07FFFFFFu) << 2; };
  if (type == 4) {
    aw = width, ah = height, ad = depth;
    AlignTextureDimensions(aw, ah, ad, bpp, format, dimension, tiled);
    pitch = header_pitch();
  } else {
    const u32 border = dword3 >> 31;
    const u32 b2 = border * 2;
    auto pow2 = [border](u32 v) { return Slw(1, border + 32 - CountLeadingZeros(v - 1)); };
    const u32 pow2_width = pow2(width - b2);
    const u32 pow2_height = pow2(height - b2);
    const u32 pow2_depth = dimension == 2 ? pow2(depth - b2) : 1;
    if (level == 0) {
      if ((pow2_width <= 16 || pow2_height <= 16) && (dword5 & 0x800)) {
        aw = pow2_width, ah = pow2_height, ad = pow2_depth;
      } else {
        aw = width, ah = height, ad = depth;
      }
      AlignTextureDimensions(aw, ah, ad, bpp, format, dimension, tiled);
      if (!tiled && !(dword1 & 0x400) && !(dword5 & 0x800) && dimension == 1 && !(dword4 & 0x3C0) &&
          !border) {
        u32 block_width, block_height;
        BlockSize(format, block_width, block_height);
        ah = (block_height + height - 1) & ~(block_height - 1);
      }
      pitch = header_pitch();
    } else {
      const u32 level_width = std::max(Shr(width - b2, level), 1u) + b2;
      const u32 level_height = std::max(Shr(height - b2, level), 1u) + b2;
      const u32 level_depth = dimension == 2 ? std::max(Shr(depth - b2, level), 1u) + b2 : 1;
      if (dword5 & 0x800) {  // packed mips: the tail's level at most
        const i32 log_width = i32(border + 32 - CountLeadingZeros(width - b2 - 1));
        const i32 log_height = i32(border + 32 - CountLeadingZeros(height - b2 - 1));
        const i32 tail = std::max(std::min(log_width, log_height) - 4, 0);
        if (level >= u32(tail))
          level = u32(tail);
      }
      width = level_width, height = level_height, depth = level_depth;
      aw = std::max(Shr(pow2_width, level), 1u);
      ah = std::max(Shr(pow2_height, level), 1u);
      ad = std::max(Shr(pow2_depth, level), 1u);
      AlignTextureDimensions(aw, ah, ad, bpp, format, dimension, tiled);
      pitch = (aw * bpp) >> 3;
    }
  }
  out.width = width;
  out.height = height;
  out.depth = depth;
  out.pitch = pitch;
  out.size = pitch * ah;
  if (!(!tiled && level <= 1 && (type == 3 || type == 0x14)) && dimension != 2)
    out.size = (out.size + 0xFFF) & ~0xFFFu;
  return out;
}

// The D3DFORMAT a texture header describes (Get2DSurfaceDesc's): the GPU
// format and its flags from dword 1, the swizzle from dword 3, the sign and
// endian bits from dword 0.
u32 HeaderFormat(u32 texture) {
  const u32 dword0 = LoadU32(texture + 0x1C), dword1 = LoadU32(texture + 0x20);
  const u32 dword3 = LoadU32(texture + 0x28);
  u32 swizzle = (((dword3 >> 10) & 7) << 3) | ((dword3 >> 7) & 7);
  swizzle = (swizzle << 3) | ((dword3 >> 4) & 7);
  swizzle = (swizzle << 3) | ((dword3 >> 1) & 7);
  u32 f = (swizzle << 1) | (dword3 & 1);
  f = (f << 2) | ((dword0 >> 8) & 3);
  f = (f << 2) | ((dword0 >> 6) & 3);
  f = (f << 2) | ((dword0 >> 4) & 3);
  f = (f << 2) | ((dword0 >> 2) & 3);
  f = (f << 1) | (dword0 >> 31);
  f = (f << 2) | ((dword1 >> 6) & 3);
  return (f << 6) | (dword1 & 0x3F);
}

// void Get2DSurfaceDesc(D3DBaseTexture*, UINT Level, D3DSURFACE_DESC*) [0x821D76C0]
void Get2DSurfaceDesc(u32 texture, u32 level, mapped_u32 desc) {
  if (!desc)
    return;
  const LevelSize layout = LevelLayout(texture, level);
  desc[0] = HeaderFormat(texture);
  desc[1] = d3d::early::TextureTypeOut(ResourceType(texture), d3d::kEarlyTextureTypes);  // port 1107
  desc[2] = 0u;  // Usage
  desc[3] = 0u;  // Pool
  desc[5] = 0u;  // MultiSampleQuality
  desc[6] = layout.width;
  desc[7] = layout.height;
  desc[4] = 0u;  // MultiSampleType
}

// void Get3DSurfaceDesc(D3DBaseTexture*, UINT Level, D3DVOLUME_DESC*) [0x8263DEA0]
void Get3DSurfaceDesc(u32 texture, u32 level, mapped_u32 desc) {
  if (!desc)
    return;
  const LevelSize layout = LevelLayout(texture, level);
  desc[0] = HeaderFormat(texture);
  desc[1] = d3d::early::TextureTypeOut(ResourceType(texture), d3d::kEarlyTextureTypes);  // port 1107
  desc[2] = 0u;
  desc[3] = 0u;
  desc[4] = layout.width;
  desc[5] = layout.height;
  desc[6] = layout.depth;
}

// void D3DSurface_GetDesc(D3DSurface*, D3DSURFACE_DESC*) [0x821D77C0]
void D3DSurface_GetDesc_hook(u32 surface, mapped_u32 desc) {
  if (!desc)
    return;
  const u32 common = LoadU32(surface);
  if (common & kCommonTextureLevel) {
    Get2DSurfaceDesc(LoadU32(surface + 0x18), LoadU32(surface + 0x1C) >> 28, desc);
  } else {
    const u32 size = LoadU32(surface + 0x24);
    desc[2] = 0u;
    desc[3] = 0u;
    desc[5] = 0u;
    desc[0] = LoadU32(surface + 0x28);
    desc[6] = (size >> 18) + 1;
    desc[7] = native::Extract(size, 3, 15) + 1;
    desc[4] = (LoadU32(surface + 0x18) >> 16) & 3;
  }
  desc[1] = 4u;  // D3DRTYPE_SURFACE
}

// void D3DVolume_GetDesc(D3DVolume*, D3DVOLUME_DESC*) [0x8263ED10]
void D3DVolume_GetDesc_hook(u32 volume, mapped_u32 desc) {
  if (!desc)
    return;
  Get3DSurfaceDesc(LoadU32(volume + 0x18), LoadU32(volume + 0x1C) >> 28, desc);
  desc[1] = 0x10u;  // D3DRTYPE_VOLUME
}

// UINT D3DBaseTexture_GetLevelCount(D3DBaseTexture*) [0x821BF500]
u32 D3DBaseTexture_GetLevelCount_hook(u32 texture) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  return native::Extract(LoadU32(texture + 0x2C), 6, 4) + 1;
}

// UINT D3DArrayTexture_GetArraySize(D3DArrayTexture*) [0x8263E960]
u32 D3DArrayTexture_GetArraySize_hook(u32 texture) {
  return (LoadU32(texture + 0x24) >> 26) + 1;
}

// A level's header (0x30 bytes for a surface, 0x20 for a volume) over a
// texture, which it references: the texture levels' Common (0x40100004,
// the texture's 0x200000 bit), the level in dword 7's top nibble.
u32 LevelHeader(u32 texture, u32 size, u32 info) {
  if (!GuestPtr<u8>(texture))
    return 0;
  const u32 header = AllocHeader(size);
  if (!header)
    return 0;
  auto *h = GuestPtr<be_u32>(header);
  h[0] = 0x40100004u | (LoadU32(texture) & 0x200000u);
  h[1] = 1u;
  h[5] = 0xFFFF0000u;
  h[6] = texture;
  h[7] = info;
  AddRef(texture);
  return header;
}

// D3DSurface *D3DTexture_GetSurfaceLevel(D3DTexture*, UINT Level) [0x821D7E28]
u32 D3DTexture_GetSurfaceLevel_hook(u32 texture, u32 level) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  return LevelHeader(texture, 0x30, level << 28);
}

// D3DSurface *D3DCubeTexture_GetCubeMapSurface(D3DCubeTexture*, D3DCUBEMAP_FACES,
//     UINT Level) [0x8263E8A0]
u32 D3DCubeTexture_GetCubeMapSurface_hook(u32 texture, u32 face, u32 level) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  return LevelHeader(texture, 0x30, (level << 28) | ((face & 0x3F) << 22));
}

// D3DVolume *D3DVolumeTexture_GetVolumeLevel(D3DVolumeTexture*, UINT Level) [0x8263E980]
u32 D3DVolumeTexture_GetVolumeLevel_hook(u32 texture, u32 level) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  return LevelHeader(texture, 0x20, level << 28);
}

// void D3DArrayTexture_UnlockRect(D3DArrayTexture*, ...) [0x8263E888]
void D3DArrayTexture_UnlockRect_hook(u32 texture) {
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  D3D_UnlockResource_hook(texture, LoadU32(texture + 0x20) & ~0xFFFu,
                          LoadU32(texture + 0x30) & ~0xFFFu);
}

// void D3DConstantBuffer_Unlock(D3DConstantBuffer*) [0x82237D70]
void D3DConstantBuffer_Unlock_hook(u32 buffer) {
  D3D_UnlockResource_hook(buffer, LoadU32(buffer + 0x18), 0);
}

// ---------------------------------------------------------------------------
// Buffers and textures
// ---------------------------------------------------------------------------

// The XMemAlloc attributes of buffer data (0x827DABE8, write-combined, or
// cached for D3DUSAGE_CPU_CACHED_MEMORY) and Common's usage bits.
u32 BufferAttributes(u32 usage) {
  return 0x82800000u | ((usage & 4) ? 0x20000000u : 0x30000000u);
}

// D3DVertexBuffer *D3DDevice_CreateVertexBuffer(UINT Length, DWORD Usage,
//     D3DPOOL) [0x8263D520]
u32 D3DDevice_CreateVertexBuffer_hook(u32 length, u32 usage, u32 /*pool*/) {
  const u32 header = AllocHeader(0x20);
  if (!header)
    return 0;
  u32 common = (usage & 4) ? 0x300001u : 0x100001u;
  if (usage & 0x200)
    common |= 0x400000u;
  const u32 data = AllocPhysical(length, BufferAttributes(usage));
  if (!data) {
    FreeHeader(header);
    return 0;
  }
  auto *h = GuestPtr<be_u32>(header);
  h[0] = common;
  h[6] = data | 3;  // the data, endian 8in32
  h[1] = 1u;
  h[5] = 0xFFFF0000u;
  h[7] = (length & 0x03FFFFFCu) | (u32(h[7]) & 0x08000000u) | 0x10000002u;
  if (UnleashedCensusOn())
    NoteHookResource(header, 1);  // banjo-nx (2026-10-26)
  return header;
}

// D3DIndexBuffer *D3DDevice_CreateIndexBuffer(UINT Length, DWORD Usage,
//     D3DFORMAT, D3DPOOL) [0x8263D648]
u32 D3DDevice_CreateIndexBuffer_hook(u32 length, u32 usage, u32 format) {
  const u32 header = AllocHeader(0x20);
  if (!header)
    return 0;
  u32 common = (d3d::early::IndexFormat(format, d3d::kEarlyIndexFormats) << 29) | 0x100002u;  // port 1107
  if (usage & 4)
    common |= 0x200000u;
  if (usage & 0x200)
    common |= 0x400000u;
  const u32 data = AllocPhysical(length, BufferAttributes(usage));
  if (!data) {
    FreeHeader(header);
    return 0;
  }
  auto *h = GuestPtr<be_u32>(header);
  h[7] = length;
  h[0] = common;
  h[1] = 1u;
  h[5] = 0xFFFF0000u;
  h[6] = data;
  if (UnleashedCensusOn())
    NoteHookResource(header, 2);  // banjo-nx (2026-10-26)
  return header;
}

// _GetMaxMipLevels (0x8263DC20): the levels down to 1x1x1 of the largest
// dimension, without the border.
u32 GetMaxMipLevels(u32 width, u32 height, u32 depth, u32 border) {
  const u32 b2 = border * 2;
  const u32 d = depth - b2;
  const u32 dm = i32(d) > 1 ? d : 1;
  const u32 h = height - b2;
  const u32 hm = h > dm ? h : dm;
  const u32 w = width - b2;
  return 32 - CountLeadingZeros(w > hm ? w : hm);
}

// _FindTextureSize (0x82255DC0): the aligned width of the base level (in
// texels), its bytes and the mip levels' bytes. Returns the level count (all
// of them for 0).
u32 FindTextureSize(u32 width, u32 height, u32 depth, u32 levels, u32 format, u32 dimension,
                    bool tiled, bool packed, u32 border, u32 pitch, u32 &out_width,
                    u32 &out_base, u32 &out_mips) {
  const bool array = dimension == 1 && depth > 1;
  const bool slices = array || dimension == 3;  // array slices or cube faces
  const u32 base_depth = slices ? 1 : depth;
  const u32 bpp = FormatBitsPerPixel(format);
  const u32 b2 = border * 2;
  const u32 inner_width = width - b2, inner_height = height - b2;
  u32 log_width = border + 32 - CountLeadingZeros(inner_width - 1);
  u32 log_height = border + 32 - CountLeadingZeros(inner_height - 1);
  u32 inner_depth = 1, log_depth = 0;
  if (dimension == 2) {
    inner_depth = base_depth - b2;
    log_depth = border + 32 - CountLeadingZeros(inner_depth - 1);
  }
  u32 aw = Slw(1, log_width), ah = Slw(1, log_height), ad = Slw(1, log_depth);
  if (!((aw <= 16 || ah <= 16) && packed)) {
    aw = pitch && bpp ? (pitch * 8) / bpp : width;  // (the original traps on 0 bits per pixel)
    ah = height;
    ad = base_depth;
  }
  AlignTextureDimensions(aw, ah, ad, bpp, format, dimension, tiled);
  out_width = aw;
  if (!pitch)
    pitch = (aw * bpp) >> 3;
  u32 base;
  u32 mips = 0;
  bool linear_2d = false;
  if (dimension == 2) {
    base = (pitch * ad * ah + 0xFFF) & ~0xFFFu;
  } else if (!tiled && !slices) {
    if (dimension == 1 && levels == 1 && !packed && !border) {
      u32 block_width, block_height;
      BlockSize(format, block_width, block_height);
      base = ((block_height + height - 1) & ~(block_height - 1)) * pitch;
      linear_2d = true;
    } else {
      base = pitch * ad * ah;
    }
  } else {
    base = ((pitch * ah + 0xFFF) & ~0xFFFu) * ad;
  }
  if (!linear_2d) {
    if (slices)
      base *= depth;
    if (levels > 1 || levels == 0) {
      const u32 hd = inner_height > inner_depth ? inner_height : inner_depth;
      const u32 largest = inner_width > hd ? inner_width : hd;
      if (!levels)
        levels = 32 - CountLeadingZeros(largest);
      u32 level_depth = base_depth;
      for (u32 n = levels - 1; n; --n) {
        if (packed && (log_width <= 4 || log_height <= 4))
          break;  // the rest are in the packed tail
        if (log_width)
          --log_width;
        if (log_height)
          --log_height;
        if (level_depth > 1)
          level_depth >>= 1;
        u32 mw = Slw(1, log_width), mh = Slw(1, log_height), md = level_depth;
        mips += AlignTextureDimensions(mw, mh, md, bpp, format, dimension, tiled);
      }
      if (slices) {
        const u32 align = array ? 4 : 1;
        mips *= (depth + align - 1) & ~(align - 1);
      }
    }
  }
  out_base = base;
  out_mips = mips;
  return levels;
}

// D3D::SetTextureHeader(D3DRESOURCETYPE, Width, Height, Depth, Levels, Usage,
//     D3DFORMAT, MIPPACKINGTYPE, Border, ExpAdjust, Pitch, D3DBaseTexture*,
//     DWORD *pBaseSize, DWORD *pMipSize) [0x8225C878]: the header and fetch
// constant of a texture; the sizes of its base and mip data.
void SetTextureHeader(u32 type, u32 width, u32 height, u32 depth, u32 levels, u32 usage,
                      u32 format, u32 packing, u32 border, u32 exp_adjust, u32 pitch,
                      u32 header_va, u32 &base_size, u32 &mip_size) {
  auto *t = GuestPtr<be_u32>(header_va);
  if (!t)
    return;
  const u32 add = border * 2 + 1;
  u32 dimension = 1, max_depth = 1;
  switch (type) {
    case 0x11: dimension = 2; max_depth = depth; break;  // volume
    case 0x12: dimension = 3; break;                     // cube
    case 0x14: dimension = 0; packing = 0; break;        // line
    // burnout-nx (2026-11-29, the matte cars): this XDK numbers its resource types the older way. Its own
    // D3D::SetTextureHeader (sub_8237F968) takes 3 and 8 as 2D (8 the array texture), 4 as a volume and 5 as a cube
    // (dimension 3, max depth 1), and its D3DResource_GetType (sub_82383ED0) answers 5 for a cube. The game makes its
    // 128x128 reflection cube with D3DDevice_CreateTexture(128, 128, 6, ..., type 5): taken as 2D with six slices, its
    // fetch constant said 2D, the car paint and glass shaders' cube fetch found the renderer's null cube (black), and
    // the paint lost its reflection and the windows went black. Volumes (4) and arrays (8) keep the 2D reading here
    // as before (not shown to be wrong in a capture; the type log below names any the game makes).
    case 5: dimension = 3; break;  // this XDK's D3DRTYPE_CUBETEXTURE
    default: dimension = 1; break;                       // 2D and array
  }
  {
    // burnout-nx (2026-11-29): the first texture of each resource type, and how it was read.
    static std::atomic<u32> logged_types{0};
    if (type < 32 && !(logged_types.fetch_or(1u << type, std::memory_order_relaxed) & (1u << type)))
      RGPU_INFO("[burnout] first texture header of resource type {} ({}x{}x{}, {} levels, format {:08X}): dimension {}{}",
                type, width, height, depth, levels, format, dimension,
                type == 5 ? " (this XDK's cube texture)" : type == 4 ? " (this XDK's volume, read as 2D)"
                : type == 8 ? " (this XDK's array texture)" : "");
  }
  if (!levels)
    levels = GetMaxMipLevels(width, height, max_depth, border);
  const u32 packed = packing == 2 ? (levels > 1 ? 1u : 0u) : packing;
  u32 aligned_width = 0, base = 0, mips = 0;
  FindTextureSize(width, height, depth, levels, format & 0x3F, dimension, (format >> 8) & 1,
                  packed != 0, border, pitch, aligned_width, base, mips);

  u32 common = (usage & 4) ? 0x300003u : 0x100003u;
  if (usage & 0x200)
    common |= 0x400000u;
  t[5] = 0xFFFF0000u;  // BaseFlush
  u32 dword5 = native::Insert(t[12], dimension, 9, 2);
  t[0] = common;
  t[1] = 1u;
  t[6] = 0xFFFF0000u;  // MipFlush
  t[2] = 0u;
  t[12] = dword5;
  // dword 2: the size, by dimension.
  if (dimension == 0) {
    t[9] = (u32(t[9]) & 0xFF000000u) | ((width - add) & 0x00FFFFFFu);
  } else if (dimension == 1) {
    const u32 size = (u32(t[9]) & 0xFFFFE000u) | ((width - add) & 0x1FFF);
    t[9] = (((height - add) & 0x1FFF) << 13) | ((depth - 1) << 26) | (size & 0x1FFF);
  } else if (dimension == 2) {
    const u32 size = (u32(t[9]) & 0xFFFFF800u) | ((width - add) & 0x7FF);
    t[9] = (((height - add) & 0x7FF) << 11) | ((depth - add) << 22) | (size & 0x7FF);
  } else {
    t[9] = native::Insert(native::Insert(width - add, height - add, 13, 13), depth - 1, 26, 6);
  }
  // dwords 0, 1, 3, 4: the format's fields (sign, endian, swizzle...), the
  // pitch, the levels, the border and ExpAdjust.
  using native::Insert;
  const i32 f = i32(format);
  u32 r9 = u32(f >> 15), r8 = aligned_width, r7 = u32(f >> 13), r6 = t[7], r5 = u32(f >> 11);
  const u32 r4 = t[8];
  u32 r3 = u32(f >> 9);
  const u32 r30 = t[10];
  u32 r29 = u32(f >> 8), r28 = t[11], r27 = u32(f >> 6), r24 = u32(f >> 27) & 7;
  u32 r20 = border << 21;
  r7 = Insert(r7, r9, 2, 2);
  r24 |= r20;
  u32 is_array = CountLeadingZeros(type - 0x13);
  r8 = Insert(r8, r29, 14, 18);
  r7 &= 0xF;
  r20 = u32(f >> 24);
  r24 = Insert(r24, exp_adjust, 3, 6);
  r5 = Insert(r5, r7, 2, 30);
  r6 = (r6 & 0x003FFFFFu) | (std::rotl(r8, 17) & 0xFFC00000u);
  is_array = (is_array >> 5) & 1;
  r29 = u32(f >> 21);
  r20 = Insert(r20, r24, 3, 29);
  r27 = Insert(r27, is_array, 4, 1);
  r3 = Insert(r3, r5, 2, 30);
  r7 = r6;
  r8 = u32(f >> 18);
  r29 = Insert(r29, r20, 3, 29);
  u32 dword1 = r4 & ~0x3Fu;
  r8 = Insert(r8, r29, 3, 29);
  r6 = r3 << 2;
  r7 &= ~0x3FFu;
  r5 = u32(f >> 17);
  dword1 |= format & 0x3F;
  r7 |= r6;
  r5 = Insert(r5, r8, 1, 31);
  dword1 = Insert(dword1, r27, 6, 2);
  r8 = r30 & 0x7FF80000u;
  r7 |= 2;
  r28 = Insert(r28, levels - 1, 6, 4);
  dword1 = (dword1 & ~0x400u) | (std::rotl(r27, 6) & 0x400u);
  t[7] = r7;
  dword5 = Insert(dword5, packed, 11, 1);
  t[11] = r28;
  t[8] = dword1;
  t[12] = dword5;
  t[10] = r8 | r5;
  base_size = base;
  mip_size = mips;
}

// D3DBaseTexture *D3DDevice_CreateTexture(UINT Width, UINT Height, UINT Depth,
//     UINT Levels, DWORD Usage, D3DFORMAT, D3DPOOL, D3DRESOURCETYPE) [0x8263EA68]
u32 D3DDevice_CreateTexture_hook(u32 width, u32 height, u32 depth, u32 levels, u32 usage,
                                 u32 format, u32 /*pool*/, u32 type) {
  type = d3d::early::TextureTypeIn(type, d3d::kEarlyTextureTypes);  // port 1107
  const u32 header = AllocHeader(0x34);
  if (!header)
    return 0;
  u32 base_size = 0, mip_size = 0;
  SetTextureHeader(type, width, height, depth, levels, usage, format, 2, 0, 0, 0, header, base_size,
                   mip_size);
  // Write-combined, or cached for D3DUSAGE_CPU_CACHED_MEMORY; 4 KiB aligned.
  const u32 attributes = 0x8C800000u | ((((~usage >> 2) & 1) | 2) << 28);
  const u32 base = AllocPhysical(base_size, attributes);
  if (!base) {
    FreeHeader(header);
    return 0;
  }
  u32 mips = 0;
  if (mip_size) {
    mips = AllocPhysical(mip_size, attributes);
    if (!mips) {
      FreeHeader(header);
      FreePhysical(base);
      return 0;
    }
  }
  auto *t = GuestPtr<be_u32>(header);
  t[8] = (u32(t[8]) & 0xFFFu) | (base & ~0xFFFu);
  t[12] = (mips & ~0xFFFu) | (u32(t[12]) & 0xFFFu);
  if (UnleashedCensusOn())
    NoteHookResource(header, 3);  // banjo-nx (2026-10-26)
  return header;
}

// ---------------------------------------------------------------------------
// D3D's layout helpers, as other code (XGraphics) calls them
// ---------------------------------------------------------------------------

void GetTextureDimensions_hook(u32 texture, mapped_u32 width, mapped_u32 height,
                               mapped_u32 depth) {  // 0x821D7010
  texture = native::BurnoutTextureHeader(texture);  // burnout-nx: a game-built header's shadow
  u32 w, h, d;
  TextureDimensions(texture, w, h, d);
  if (width)
    *width = w;
  if (height)
    *height = h;
  if (depth)
    *depth = d;
}

void GetGpuTextureDimensions_hook(u32 fetch, mapped_u32 width, mapped_u32 height,
                                  mapped_u32 depth) {  // 0x8263DCA8
  u32 w, h, d;
  GpuTextureDimensions(fetch, w, h, d);
  if (width)
    *width = w;
  if (height)
    *height = h;
  if (depth)
    *depth = d;
}

void BlockSizeOfGpuFormat_hook(u32 format, mapped_u32 width, mapped_u32 height) {  // 0x821D70A8
  u32 w, h;
  BlockSize(format, w, h);
  if (width)
    *width = w;
  if (height)
    *height = h;
}

u32 AlignTextureDimensions_hook(mapped_u32 width, mapped_u32 height, mapped_u32 depth, u32 bpp,
                                u32 format, u32 dimension, u32 tiled) {  // 0x821D7140
  u32 w = width ? u32(*width) : 0, h = height ? u32(*height) : 0, d = depth ? u32(*depth) : 0;
  const u32 size = AlignTextureDimensions(w, h, d, bpp, format, dimension, tiled != 0);
  if (width)
    *width = w;
  if (height)
    *height = h;
  if (depth)
    *depth = d;
  return size;
}

// (Level, Width, Height, Depth, RowPitch, SlicePitch, Format, *pX, *pY, *pZ) [0x8263DD48]
u32 GetMipTailLevelOffsetCoords_hook(u32 level, u32 width, u32 height, u32 depth, u32 row_pitch,
                                     u32 slice_pitch, u32 format, mapped_u32 x, mapped_u32 y,
                                     mapped_u32 z) {
  u32 bx, by, bz;
  const u32 offset =
      MipTailOffset(level, width, height, depth, row_pitch, slice_pitch, format, bx, by, bz);
  if (x)
    *x = bx;
  if (y)
    *y = by;
  if (z)
    *z = bz;
  return offset;
}

// (Width, Height, Depth, Levels, Format, Dimension, Tiled, Packed, Border,
//  unused, Pitch, *pWidth, *pBaseSize, *pMipSize) [0x82255DC0]
u32 FindTextureSize_hook(u32 width, u32 height, u32 depth, u32 levels, u32 format, u32 dimension,
                         u32 tiled, u32 packed, u32 border, u32 /*unused*/, u32 pitch,
                         mapped_u32 out_width, mapped_u32 out_base, mapped_u32 out_mips) {
  u32 w = 0, b = 0, m = 0;
  const u32 result = FindTextureSize(width, height, depth, levels, format, dimension, tiled != 0,
                                     packed != 0, border, pitch, w, b, m);
  if (out_width)
    *out_width = w;
  if (out_base)
    *out_base = b;
  if (out_mips)
    *out_mips = m;
  return result;
}

void SetTextureHeader_hook(u32 type, u32 width, u32 height, u32 depth, u32 levels, u32 usage,
                           u32 format, u32 packing, u32 border, u32 exp_adjust, u32 pitch,
                           u32 texture, mapped_u32 base_size, mapped_u32 mip_size) {  // 0x8225C878
  if (UnleashedCensusOn())
    NoteHookResource(texture, 4);  // banjo-nx (2026-10-26)
  u32 b = 0, m = 0;
  type = d3d::early::TextureTypeIn(type, d3d::kEarlyTextureTypes);  // port 1107
  SetTextureHeader(type, width, height, depth, levels, usage, format, packing, border, exp_adjust,
                   pitch, texture, b, m);
  if (base_size)
    *base_size = b;
  if (mip_size)
    *mip_size = m;
}

u32 GetMaxMipLevels_hook(u32 width, u32 height, u32 depth, u32 border) {  // 0x8263DC20
  return GetMaxMipLevels(width, height, depth, border);
}

// burnout_unbound_handler_661(D3DBaseTexture*, UINT ArraySlice, UINT Level, *pRowPitch,
//     *pSliceBytes, *pLevelBytes, *pTailOffset, *pWidth, *pHeight, *pDepth,
//     *pAddress)
void SubresourceLayout_hook(u32 texture, u32 slice, u32 level, mapped_u32 row_pitch,
                            mapped_u32 slice_bytes, mapped_u32 level_bytes, mapped_u32 tail_offset,
                            mapped_u32 width, mapped_u32 height, mapped_u32 depth,
                            mapped_u32 address) {
  const Subresource s = SubresourceLayout(texture, slice, level);
  if (row_pitch)
    *row_pitch = s.row_pitch;
  if (slice_bytes)
    *slice_bytes = s.slice_bytes;
  if (level_bytes)
    *level_bytes = s.level_bytes;
  if (tail_offset)
    *tail_offset = s.tail_offset;
  if (width)
    *width = s.width;
  if (height)
    *height = s.height;
  if (depth)
    *depth = s.depth;
  if (address)
    *address = s.address;
}

// burnout_unbound_handler_011(D3DBaseTexture*, UINT Level, *pWidth, *pHeight, *pDepth,
//     *pPitch, *pSize)
void LevelLayout_hook(u32 texture, u32 level, mapped_u32 width, mapped_u32 height, mapped_u32 depth,
                      mapped_u32 pitch, mapped_u32 size) {
  const LevelSize l = LevelLayout(texture, level);
  if (width)
    *width = l.width;
  if (height)
    *height = l.height;
  if (depth)
    *depth = l.depth;
  if (pitch)
    *pitch = l.pitch;
  if (size)
    *size = l.size;
}

u32 D3DResource_AddRef_hook(u32 resource) {
  return AddRef(resource);
}
u32 D3DResource_Release_hook(u32 resource) {
  return Release(resource);
}
// Port 1405 (host code round, 2026-12-27; renut-ultimate's A/B 717 before it): the usual AddRef and Release, whole in the hook: the
// header list's step, then the count through the hook's guest base. Never the first reference (a texture level's reaches
// its texture) or the last one (Release destroys): those go to the general functions, noted already. The same count, the
// same word, no barrier (A/B 703, 704).
// What the short way leaves to them (its last call: the hook needs no frame). 'noted': the list has the call already.
template <bool Up>
[[gnu::noinline]] void GeneralRefCount(PPCContext &ctx, u32 resource, bool noted) {
  ctx.r3.u64 = Up ? AddRef(resource, noted) : Release(resource, noted);
}
// Port 1643 (speed round, 2026-12-27): 45 instructions -> 27. The header is asked for as one that will be written (prfm pstl1keep):
// the count is, and a line another core has too (the helpers read ahead of this thread) had to be taken from it at the
// store, which this thread waits for: 6 of Release's 11 samples stood there. The count's new value is kept from the loop.
// Port 1724 (speed round, 2026-12-27; A/B 1143): the count comes first and the list after it. An exclusive store is not done ahead:
// it waits for every load before it, and those were the list's places and its entry, lines the game's code between two calls pushes
// out of the first cache (34 of 127 samples of both hooks stood at them, run C74_AB). Behind the count they are waited for while
// the game's code goes on. The same count and the same list; the list is a hint, so nothing asks which of the two was first.
// SetterHot::count_first says that every switch has its default (RefSwitches::quick), on a line every setter reads; without it
// the order is the old one, below, which asks for the switches as before.
#if defined(__SWITCH__)
// One reference more or less on the resource at 'at' (its count is the second word); false, and nothing done: the first or the last.
template <bool Up>
[[gnu::always_inline]] inline bool CountReference(uint8_t *at, u64 *now) {
  u32 *const word = reinterpret_cast<u32 *>(at) + 1;
  u32 raw, failed;
  u64 count;  // (its w register is written: the upper half is 0)
  if constexpr (Up)
    asm goto("1: ldxr %w[raw], %[word]\n"
             "   cbz %w[raw], %l[edge]\n"
             "   rev %w[count], %w[raw]\n"
             "   add %w[count], %w[count], #1\n"
             "   rev %w[raw], %w[count]\n"
             "   stxr %w[failed], %w[raw], %[word]\n"
             "   cbnz %w[failed], 1b\n"
             : [raw] "=&r"(raw), [count] "=&r"(count), [failed] "=&r"(failed), [word] "+Q"(*word)::: edge);
  else
    asm goto("1: ldxr %w[raw], %[word]\n"
             "   rev %w[count], %w[raw]\n"
             "   subs %w[count], %w[count], #1\n"
             "   b.eq %l[edge]\n"
             "   rev %w[raw], %w[count]\n"
             "   stxr %w[failed], %w[raw], %[word]\n"
             "   cbnz %w[failed], 1b\n"
             : [raw] "=&r"(raw), [count] "=&r"(count), [failed] "=&r"(failed), [word] "+Q"(*word):: "cc" : edge);
  *now = count;
  return true;
edge:
  return false;
}
// A call the last frame's list does not have where it stands, counted already: noted, and its place looked for.
[[gnu::noinline]] void NoteLostReference(u32 entry) {
  state_census::Add(state_census::kRefLooked);
  RefSeqNote(entry);
}
#endif
template <bool Up>
[[gnu::always_inline]] inline bool QuickRefCount(PPCContext &ctx, uint8_t *base) {
#if defined(__SWITCH__)
  const u32 resource = ctx.r3.u32;
  // burnout-nx: a header the game built itself counts in its Common, not in its second word: the hook does those.
  if (!OwnsHeader(resource)) [[unlikely]]
    return false;
  u64 count;
  u32 ahead;
  if (native::g_setter_hot.count_first && resource) [[likely]] {
    if (!CountReference<Up>(base + resource, &count)) [[unlikely]] {
      GeneralRefCount<Up>(ctx, resource, false);  // (it notes the call)
      return true;
    }
    ctx.r3.u64 = count;
    state_census::Add(state_census::kRefCalls);
    auto *list = &g_ref_seq;
    asm("" : "+r"(list));  // (its address made once)
    if (!list->Step(RefEntry(resource, Up), &ahead)) [[unlikely]] {
      NoteLostReference(RefEntry(resource, Up));
      return true;
    }
    __builtin_prefetch(base + ahead, 1);  // the common word, the count, a level's texture (0 at the list's end: no fault, a hint)
    return true;
  }
  auto *list = &g_ref_seq;
  asm("" : "+r"(list));
  if (!resource || !list->Step(RefEntry(resource, Up), &ahead)) [[unlikely]] {
    if (!list->is.quick)
      return false;  // (a switch off, or not Renut's renderer: the hook asks)
    GeneralRefCount<Up>(ctx, resource, false);  // it looks for the place in the list
    return true;
  }
  __builtin_prefetch(base + ahead, 1);
  if (!CountReference<Up>(base + resource, &count)) [[unlikely]] {
    GeneralRefCount<Up>(ctx, resource, true);
    return true;
  }
  ctx.r3.u64 = count;
  return true;
#else
  (void)ctx, (void)base;
  return false;
#endif
}
u32 D3DResource_GetType_hook(u32 resource) {
  // burnout-nx (2026-11-24): a header the game built itself has this XDK's layout (the type in Common's bits 16-18),
  // so the game's own function answers for it. Found at the intro movie: the game's XGOffsetResourceAddress
  // (sub_823991C0) asks the type to know where a header keeps its address; N&B's reading called the movie's two
  // resolve textures vertex buffers, their address stayed 0, and half of the movie's frames came out black.
  if (ForeignHeader(resource))
    return GameResourceGetType(resource);
  return d3d::early::TextureTypeOut(ResourceType(resource), d3d::kEarlyTextureTypes);  // port 1107
}

} // namespace

namespace renut::gpu::native {

u32 AddRefResource(u32 resource) {
  return AddRef(resource);
}

// Port 951 (hydro-thunder-nx): the texture the game's own CreateTexture makes, for the device's automatic front buffer.
u32 CreateTexture(u32 width, u32 height, u32 depth, u32 levels, u32 usage, u32 format, u32 pool, u32 type) {
  return D3DDevice_CreateTexture_hook(width, height, depth, levels, usage, format, pool, type);
}

// Port 1405 (host code round, 2026-12-27): the switches follow from keys read once, the A/B target and the setter line's bit alone,
// so they are worked out when one of the last two is another than at the frame before (RefSeqFrame), not at every Swap.
[[gnu::cold, gnu::noinline]] static void RefreshRefSwitches(int ab, bool list_once) {
  RefSwitches &w = g_ref_seq.is;
  static std::atomic<int8_t> prefetch_key_slot{0};  // port 1178
  const bool prefetch_key =
      ::rex::LatchedFlag(prefetch_key_slot, [] { return bool(REXCVAR_GET(renut_refcount_prefetch_ahead)); });
  static std::atomic<int8_t> relaxed_key_slot{0};  // port 1178
  const bool relaxed_key =
      ::rex::LatchedFlag(relaxed_key_slot, [] { return bool(REXCVAR_GET(renut_refcount_relaxed)); });
  w.prefetch = prefetch_key && !banjo::renut_gpu::H30AbOff(ab, 701);
  w.relaxed = relaxed_key && !banjo::renut_gpu::H30AbOff(ab, 703);
  static std::atomic<int8_t> release_key_slot{0};  // port 1178
  const bool release_key =
      ::rex::LatchedFlag(release_key_slot, [] { return bool(REXCVAR_GET(renut_refcount_release_relaxed)); });
  static std::atomic<int8_t> base_key_slot{0};  // port 1178
  const bool base_key = ::rex::LatchedFlag(base_key_slot, [] { return bool(REXCVAR_GET(renut_refcount_hook_base)); });
  static std::atomic<int8_t> two_key_slot{0};  // port 1178
  const bool two_key = ::rex::LatchedFlag(two_key_slot, [] { return bool(REXCVAR_GET(renut_refcount_prefetch_two)); });
  w.release_relaxed = release_key && !banjo::renut_gpu::H30AbOff(ab, 704);
  w.two = two_key && !banjo::renut_gpu::H30AbOff(ab, 718);
  w.stay = ab != 1141 ? 1 : 0;  // port 1643
  const bool hook_base = base_key && !banjo::renut_gpu::H30AbOff(ab, 717);
  // Port 1405: the short way with everything on (and where one guest base serves every address: not Windows, which has none).
  w.quick = hook_base && list_once && w.prefetch && w.relaxed && w.release_relaxed && w.two;
  g_ref_seq.Short(w.quick);
  native::g_setter_hot.count_first = w.quick && ab != 1143;  // port 1724
}
// renut-ultimate (2026-12-18, A/B 701 / 703): the refcount sequence a frame on, and its switches, at the Swap.
void RefSeqFrame() {
  static int seen_ab = -1;
  static bool seen_lines = false;
  const int ab = banjo::renut_gpu::g_ab_off_plain;
  const bool list_once = (native::g_setter_hot.round4 & native::kRound4ListLines) != 0;  // (A/B 758)
  if (ab != seen_ab || list_once != seen_lines) [[unlikely]] {
    RefreshRefSwitches(ab, list_once);
    seen_ab = ab;
    seen_lines = list_once;
  }
  g_ref_seq.Frame();
}

} // namespace renut::gpu::native

// Port 1405: the two hooks' short way.
namespace banjo::renut_gpu {
template <>
struct QuickHook<D3DResource_AddRef_hook> {
  static constexpr bool kHas = true;
  [[gnu::always_inline]] static bool Run(PPCContext &ctx, uint8_t *base) { return QuickRefCount<true>(ctx, base); }
};
template <>
struct QuickHook<D3DResource_Release_hook> {
  static constexpr bool kHas = true;
  [[gnu::always_inline]] static bool Run(PPCContext &ctx, uint8_t *base) { return QuickRefCount<false>(ctx, base); }
};
}  // namespace banjo::renut_gpu

BANJO_RENUT_HOOK(sub_8237FF98, D3DDevice_CreateSurface_hook);  // D3DDevice_CreateSurface  // katamari-nx: N&B burnout_unbound_handler_675, D3DDevice_CreateSurface: InitializePresentationParameters calls it twice for the auto surfaces, as N&B's; sig 0.61/0.41  // burnout-nx: was burnout_unbound_handler_123 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_148, D3DResource_Destroy_hook);  // D3DResource_Destroy  // katamari-nx: N&B burnout_unbound_handler_015, D3DResource_Destroy: HiZ owner 0x8315E830 (N&B 0x82E108A0), VdGlobalDevice record 0x82000750; sig 0.59/0.33
BANJO_RENUT_HOOK(sub_82384300, D3D_UnlockResource_hook);  // D3D_UnlockResource  // katamari-nx: N&B burnout_unbound_handler_650, D3D_UnlockResource: sig 0.61/0.26  // burnout-nx: was burnout_unbound_handler_150 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_823845F0, D3DVertexBuffer_Unlock_hook);  // D3DVertexBuffer_Unlock  // katamari-nx: N&B burnout_unbound_handler_654, signature 1.00 (next 0.72)  // burnout-nx: was burnout_unbound_handler_155 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237E3D0, D3DSurface_UnlockRect_hook);  // D3DSurface_UnlockRect  // katamari-nx: N&B burnout_unbound_handler_679, signature 1.00 (next 0.81)  // burnout-nx: was burnout_unbound_handler_103 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_149, LockResource_hook);  // D3D_LockResource  // katamari-nx: N&B burnout_unbound_handler_649, D3D_LockResource: VdGlobalDevice record 0x82000750 twice (N&B 0x820007F8); sig 0.65/0.30
BANJO_RENUT_HOOK(sub_82384580, D3DVertexBuffer_Lock_hook);  // D3DVertexBuffer_Lock  // katamari-nx: N&B burnout_unbound_handler_653, signature 0.94 (next 0.60)  // burnout-nx: was burnout_unbound_handler_154 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_823846B0, D3DIndexBuffer_Lock_hook);  // D3DIndexBuffer_Lock  // katamari-nx: N&B burnout_unbound_handler_656, signature 0.89 (next 0.64)  // burnout-nx: was burnout_unbound_handler_157 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_113, D3D_LockSurface_hook);  // D3D_LockSurface  // katamari-nx: N&B burnout_unbound_handler_662, signature 0.92 (next 0.32)
BANJO_RENUT_HOOK(sub_8237F830, D3D_Lock2DSurface_hook);  // D3D_Lock2DSurface  // katamari-nx: N&B burnout_unbound_handler_663, signature 0.89 (next 0.73)  // burnout-nx: was burnout_unbound_handler_114 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237F8C0, D3D_Lock3DSurface_hook);  // D3D_Lock3DSurface  // katamari-nx: N&B burnout_unbound_handler_664, signature 0.91 (next 0.73)  // burnout-nx: was burnout_unbound_handler_115 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_667, D3DArrayTexture_LockRect_hook);  // D3DArrayTexture_LockRect  // katamari-nx: not hooked (D3DArrayTexture_LockRect: a one-instruction thunk, not identifiable by signature)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_119, D3DLineTexture_LockRect_hook);  // D3DLineTexture_LockRect  // katamari-nx: N&B burnout_unbound_handler_673, signature 1.00 (next 0.67)
BANJO_RENUT_HOOK(sub_823802F8, D3DSurface_LockRect_hook);  // D3DSurface_LockRect  // katamari-nx: N&B burnout_unbound_handler_676, signature 1.00 (next 0.86)  // burnout-nx: was burnout_unbound_handler_125 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_82380368, D3DVolume_LockBox_hook);  // D3DVolume_LockBox  // katamari-nx: N&B burnout_unbound_handler_678, signature 1.00 (next 0.86)  // burnout-nx: was burnout_unbound_handler_127 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_672, D3D_Lock3DSurface_hook);  // D3D_Lock3DSurface_Thunk  // katamari-nx: not hooked (D3D_Lock3DSurface_Thunk: as above)
BANJO_RENUT_HOOK(sub_82383E68, D3DResource_AddRef_hook);  // D3DResource_AddRef  // katamari-nx: N&B burnout_unbound_handler_017, signature 1.00 (next 0.78)  // burnout-nx: was burnout_unbound_handler_151 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_823843E8, D3DResource_Release_hook);  // D3DResource_Release  // katamari-nx: N&B burnout_unbound_handler_016, signature 1.00 (next 0.78)  // burnout-nx: was burnout_unbound_handler_152 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_82383ED0, D3DResource_GetType_hook);  // D3DResource_GetType  // katamari-nx: N&B burnout_unbound_handler_012, signature 1.00 (next 0.25)  // burnout-nx: was burnout_unbound_handler_147 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_823802A0, D3DSurface_GetDesc_hook);  // D3DSurface_GetDesc  // katamari-nx: N&B burnout_unbound_handler_014, signature 1.00 (next 0.43)  // burnout-nx: was burnout_unbound_handler_124 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_82380320, D3DVolume_GetDesc_hook);  // D3DVolume_GetDesc  // katamari-nx: N&B burnout_unbound_handler_677, signature 1.00 (next 0.67)  // burnout-nx: was burnout_unbound_handler_126 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237F160, Get2DSurfaceDesc);  // D3D_Get2DSurfaceDesc  // katamari-nx: N&B burnout_unbound_handler_013, D3D_Get2DSurfaceDesc: sig 1.00 (the 3D form takes burnout_unbound_handler_111 at 1.00)  // burnout-nx: was burnout_unbound_handler_110 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_669, Get2DSurfaceDesc);  // D3D_Get2DSurfaceDesc_Thunk  // katamari-nx: not hooked (D3D_Get2DSurfaceDesc_Thunk: as above)
BANJO_RENUT_HOOK(sub_8237F208, Get3DSurfaceDesc);  // D3D_Get3DSurfaceDesc  // katamari-nx: N&B burnout_unbound_handler_660, D3D_Get3DSurfaceDesc: sig 1.00  // burnout-nx: was burnout_unbound_handler_111 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_670, Get3DSurfaceDesc);  // D3D_Get3DSurfaceDesc_Thunk  // katamari-nx: not hooked (D3D_Get3DSurfaceDesc_Thunk: as above)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_109, LevelLayout_hook);  // D3D_GetLevelLayout  // katamari-nx: N&B burnout_unbound_handler_011, signature 0.80 (next 0.43)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_112, SubresourceLayout_hook);  // D3D_GetSubresourceLayout  // katamari-nx: N&B burnout_unbound_handler_661, signature 0.88 (next 0.43)
BANJO_RENUT_HOOK(sub_8237FC38, D3DBaseTexture_GetLevelCount_hook);  // D3DBaseTexture_GetLevelCount  // katamari-nx: N&B burnout_unbound_handler_000, signature 1.00 (next 0.46)  // burnout-nx: was burnout_unbound_handler_117 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_668, D3DArrayTexture_GetArraySize_hook);  // D3DArrayTexture_GetArraySize  // katamari-nx: not hooked (D3DArrayTexture_GetArraySize: no counterpart (sig 0.33))
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_102, D3DArrayTexture_UnlockRect_hook);  // D3DArrayTexture_UnlockRect  // katamari-nx: N&B burnout_unbound_handler_665, signature 1.00 (next 0.81)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_158, D3DConstantBuffer_Unlock_hook);  // D3DConstantBuffer_Unlock  // katamari-nx: N&B burnout_unbound_handler_058, signature 1.00 (next 0.72)
BANJO_RENUT_HOOK(sub_8237FC48, D3DTexture_GetSurfaceLevel_hook);  // D3DTexture_GetSurfaceLevel  // katamari-nx: N&B burnout_unbound_handler_018, D3DTexture_GetSurfaceLevel: (texture, level, out), frame 176; the three getters read in the image  // burnout-nx: was burnout_unbound_handler_118 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237FD08, D3DCubeTexture_GetCubeMapSurface_hook);  // D3DCubeTexture_GetCubeMapSurface  // katamari-nx: N&B burnout_unbound_handler_666, D3DCubeTexture_GetCubeMapSurface: keeps a third argument (mr r28,r5: the face), frame 192  // burnout-nx: was burnout_unbound_handler_120 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237FDC8, D3DVolumeTexture_GetVolumeLevel_hook);  // D3DVolumeTexture_GetVolumeLevel  // katamari-nx: N&B burnout_unbound_handler_671, D3DVolumeTexture_GetVolumeLevel: sig 0.75/0.65, the third of the three  // burnout-nx: was burnout_unbound_handler_121 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_823844D0, D3DDevice_CreateVertexBuffer_hook);  // D3DDevice_CreateVertexBuffer  // katamari-nx: N&B burnout_unbound_handler_652, signature 0.89 (next 0.64)  // burnout-nx: was burnout_unbound_handler_153 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_82384600, D3DDevice_CreateIndexBuffer_hook);  // D3DDevice_CreateIndexBuffer  // katamari-nx: N&B burnout_unbound_handler_655, signature 0.88 (next 0.64)  // burnout-nx: was burnout_unbound_handler_156 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_HOOK(sub_8237FE78, D3DDevice_CreateTexture_hook);  // D3DDevice_CreateTexture  // katamari-nx: N&B burnout_unbound_handler_674, signature 0.89 (next 0.38)  // burnout-nx: was burnout_unbound_handler_122 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_116, SetTextureHeader_hook);  // D3D_SetTextureHeader  // katamari-nx: N&B burnout_unbound_handler_077, signature 0.91 (next 0.25)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_107, FindTextureSize_hook);  // D3D_FindTextureSize  // katamari-nx: N&B burnout_unbound_handler_074, signature 0.98 (next 0.45)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_105, GetMaxMipLevels_hook);  // D3D_GetMaxMipLevels  // katamari-nx: N&B burnout_unbound_handler_657, signature 1.00 (next 0.21)
BANJO_RENUT_HOOK(sub_8237E310, GetTextureDimensions_hook);  // D3D_GetTextureDimensions  // katamari-nx: N&B burnout_unbound_handler_008, signature 1.00 (next 0.23)  // burnout-nx: was burnout_unbound_handler_101 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_658, GetGpuTextureDimensions_hook);  // D3D_GetGpuTextureDimensions  // katamari-nx: not hooked (D3D_GetGpuTextureDimensions: its best match burnout_unbound_handler_101 is GetTextureDimensions' (1.00))
BANJO_RENUT_HOOK(sub_8237E458, BlockSizeOfGpuFormat_hook);  // D3D_BlockSizeOfGpuFormat  // katamari-nx: N&B burnout_unbound_handler_009, signature 1.00 (next 0.26)  // burnout-nx: was burnout_unbound_handler_104 (tools/renut_hook_map_burnout.txt)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_106, AlignTextureDimensions_hook);  // D3D_AlignTextureDimensions  // katamari-nx: N&B burnout_unbound_handler_010, signature 1.00 (next 0.29)
BANJO_RENUT_UNHOOKED_HOOK(burnout_unbound_handler_108, GetMipTailLevelOffsetCoords_hook);  // D3D_GetMipTailLevelOffsetCoords  // katamari-nx: N&B burnout_unbound_handler_659, signature 0.95 (next 0.28)

// burnout-nx (2026-11-22): entry points of XDK 2.0.2417 that N&B's XDK has under another shape. The thunks that
// only branch to a hooked body (D3DTexture_LockRect sub_8237FCF0, D3DCubeTexture_LockRect sub_8237FDB0,
// D3DTexture_GetLevelDesc sub_8237FDB8, D3DVolumeTexture_GetLevelDesc sub_8237FDC0, D3DVolumeTexture_LockBox
// sub_8237FE70) need no hook of their own: their arguments are the body's. These read a field of the resource in
// this XDK's layout before they branch, so they get Renut's handler for the whole call:
BANJO_RENUT_HOOK(sub_8237E3A8, D3DArrayTexture_UnlockRect_hook);  // D3DTexture_UnlockRect (16 callers): the texture's own base and mip addresses
BANJO_RENUT_HOOK(sub_82384718, D3DVertexBuffer_Unlock_hook);      // D3DIndexBuffer_Unlock (3 callers)
// The typed releases (this XDK keeps one per shader type and for declarations): Renut's records are released by
// its own count, whatever the type.
BANJO_RENUT_HOOK(sub_8237A468, D3DResource_Release_hook);  // D3DPixelShader_Release
BANJO_RENUT_HOOK(sub_8237A520, D3DResource_Release_hook);  // D3DVertexShader_Release
BANJO_RENUT_HOOK(sub_8237AA70, D3DResource_Release_hook);  // D3DVertexDeclaration_Release

// burnout-nx (2026-11-22): Direct3D queries. The game makes them at one site (sub_821483F8), issues and reads them
// in sub_82161F80. This XDK's own functions reserve ring space through the device's ring fields, which Renut's
// device does not have, so they are replaced whole. NOT EXACT: nothing is counted. An occlusion query (type 9)
// answers "many pixels", an event query (type 8) "done", anything else 0, always at the first GetData. What the game
// uses them for (likely light flares or streaming hints) is not read yet: docs/burnout-notes.md lists it as open.
constexpr u32 kQuerySize = 152;
u32 D3DDevice_CreateQuery_hook(u32 device, u32 type, u32 arg) {  // sub_82384AF0
  if (type != 8 && type != 9 && type != 10)
    return 0;
  const u32 query = GameXMemAlloc(kQuerySize, kAllocHeader);
  auto *words = GuestPtr<be_u32>(query);
  if (!words)
    return 0;
  for (u32 i = 0; i < kQuerySize / 4; ++i)
    words[i] = 0u;
  words[0] = device;
  words[1] = type;
  words[3] = 1u;   // the reference count the original sets
  words[36] = 1u;  // +144
  words[37] = arg; // +148
  return query;
}
u32 D3DQuery_Release_hook(u32 query) {  // sub_82384BE0
  auto *words = GuestPtr<be_u32>(query);
  if (!words)
    return 0;
  const u32 count = u32(words[3]);
  if (count > 1) {
    words[3] = count - 1;
    return count - 1;
  }
  GameXMemFree(query, kAllocHeader);
  return 0;
}
void D3DQuery_Issue_hook(u32 /*query*/, u32 /*flags*/) {}  // sub_82384D28
u32 D3DQuery_GetData_hook(u32 query, mapped_u32 data, u32 size, u32 /*flags*/) {  // sub_82384ED0
  const auto *words = GuestPtr<const be_u32>(query);
  if (words && data && size >= 4) {
    const u32 type = u32(words[1]);
    *data = type == 9 ? 0x00010000u : type == 8 ? 1u : 0u;
  }
  return 0;  // S_OK: the data is there
}
BANJO_RENUT_HOOK(sub_82384AF0, D3DDevice_CreateQuery_hook);  // D3DDevice_CreateQuery
BANJO_RENUT_HOOK(sub_82384BE0, D3DQuery_Release_hook);       // D3DQuery_Release
BANJO_RENUT_HOOK(sub_82384D28, D3DQuery_Issue_hook);         // D3DQuery_Issue
BANJO_RENUT_HOOK(sub_82384ED0, D3DQuery_GetData_hook);       // D3DQuery_GetData

// burnout-nx (2026-11-24): the shadows of game-built headers (see ForeignHeader above), for the binding hooks.
namespace renut::gpu::native {

u32 BurnoutTextureHeader(u32 texture) {
  if (!ForeignHeaderFast(texture))
    return texture;
  const auto *f = GuestPtr<const be_u32>(texture);
  u32 shadow = 0;
  auto *h = f ? ShadowHeader(texture, 3u, true, &shadow) : nullptr;  // Common: a texture
  if (!h)
    return 0;
  for (u32 i = 0; i < 6; ++i) {  // the format words: +16 there, +0x1C here (written only when they differ)
    if (u32(h[7 + i]) != u32(f[4 + i]))
      h[7 + i] = u32(f[4 + i]);
  }
  return shadow;
}

u32 BurnoutVertexBufferHeader(u32 buffer) {
  if (!ForeignHeaderFast(buffer))
    return buffer;
  const auto *f = GuestPtr<const be_u32>(buffer);
  u32 shadow = 0;
  auto *h = f ? ShadowHeader(buffer, 1u, false, &shadow) : nullptr;
  if (!h)
    return 0;
  for (u32 i = 0; i < 2; ++i) {  // the two vertex fetch words: +12, +16 there, +0x18 here
    if (u32(h[6 + i]) != u32(f[3 + i]))
      h[6 + i] = u32(f[3 + i]);
  }
  return shadow;
}

u32 BurnoutIndexBufferHeader(u32 buffer) {
  if (!ForeignHeaderFast(buffer))
    return buffer;
  const auto *f = GuestPtr<const be_u32>(buffer);
  if (!f)
    return 0;
  // N&B's Common of an index buffer: the format in bits 29-31 (1 = 16-bit, 6 = 32-bit: bit 31 with its endian mode),
  // as D3DDevice_CreateIndexBuffer_hook writes it.
  const bool is32 = (u32(f[0]) & 0x80000000u) != 0;
  u32 shadow = 0;
  auto *h = ShadowHeader(buffer, ((is32 ? 6u : 1u) << 29) | 0x100002u, false, &shadow);
  if (!h)
    return 0;
  for (u32 i = 0; i < 2; ++i) {  // Address, Size
    if (u32(h[6 + i]) != u32(f[3 + i]))
      h[6 + i] = u32(f[3 + i]);
  }
  return shadow;
}

// What the device's slot now holds (0 = nothing), for the binds this XDK keeps alive (see BindSwap). Call it after
// the native setter, which stamps the previous resource's fence.
void BurnoutBind(u32 slot, u32 now) {
  BindSwap(slot, now);
}

// The shadow a game-built header already has, or the address itself (for the unlocks: no layout is known there).
u32 BurnoutHeaderShadow(u32 header) {
  std::lock_guard lock(g_shadow_mutex);
  const auto it = g_shadow_of.find(header);
  return it != g_shadow_of.end() ? it->second : header;
}

// A shadow's own header back (for a getter that hands the game a pointer it bound), or the address itself.
u32 BurnoutHeaderOrigin(u32 header) {
  std::lock_guard lock(g_shadow_mutex);
  const auto it = g_shadow_origin.find(header);
  return it != g_shadow_origin.end() ? it->second : header;
}

}  // namespace renut::gpu::native
