// burnout-nx (2026-11-26): single events (burnout_single_event.h).
//
// The executable still holds the developers' event menu: fifteen rows ("Game Mode", "Track", "Number of Cars",
// "Traffic" ...) built by sub_822023D8, their choices applied to a small block at 0x825F7A80 by sub_822026E8, and a
// menu state whose Action handler (sub_82206500, action 5 with r6 = 0) turns that block into the game's menu choices
// (0x82A52D50: track, one-player mode, AI cars, the player's car and colour, five rivals, traffic) and asks the menu
// flow for the game state (MF_GAMESTATE). Nothing in the retail flow reaches that state. Here the block is filled as
// sub_822026E8 fills it and the handler is called, from the main menu state's own update (sub_8220E140, action 4), so
// on the game's thread and with the main menu current, which is where the developers' menu sat.
//
// The ids are the game's 12-character names packed base 40; a track's is its location's plus its route's, a car's its
// class's plus its number's. They are read from the executable's own tables, as sub_822026E8 reads them.
//
// STATUS: written from static reading of the executable. Not yet built or run.
#include "burnout_single_event.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>

#include <fmt/format.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>

REXCVAR_DEFINE_BOOL(burnout_single_event, true, "Mods",
                    "The Single Event mod (built in): one-player events of any mode on any track, outside the World "
                    "Tour. The game menu's Mods tab switches it.");
REXCVAR_DEFINE_STRING(burnout_single_event_autostart, "", "Mods",
                      "A test aid: an event started by itself the first time the main menu is reached, as "
                      "\"mode,location,route,class,car,colour,rivals,traffic\" in the Singleplayer tab's row numbers "
                      "from 0 (traffic 1 or 0), e.g. \"0,1,0,0,0,0,5,1\". Empty: none.");

REX_EXTERN(__imp__sub_8220E140);  // CB4MainMenuState::Action (this, action, owner, data, user)
REX_EXTERN(__imp__sub_82206500);  // the developers' event menu state's Action
REX_EXTERN(__imp__sub_822D2568);  // car list: is this id a car (list, id)
REX_EXTERN(__imp__sub_822D2710);  // car list: may this car be used (list, id)
REX_EXTERN(__imp__sub_822D64E0);  // track list: is this id a track (list, id)

namespace burnout::single_event {
namespace {

constexpr uint32_t kDebugBlock = 0x825F7A80;   // +4 mode, +8 track, +16 car, +24 colour, +28 AI cars, +32..35 flags, +36 event
constexpr uint32_t kTables = 0x82037884;       // r29 of sub_822026E8
constexpr uint32_t kLocationIds = kTables - 2020;
constexpr uint32_t kRouteIds = kTables - 1924;
constexpr uint32_t kClassIds = kTables - 1876;
constexpr uint32_t kCarIds = kTables - 1804;
constexpr uint32_t kGame = 0x828465E0;         // r28 of sub_822026E8
constexpr uint32_t kCarList = kGame + 0x30000 + 12464;
constexpr uint32_t kTrackList = kGame + 0x30000 + 20656;
// The developers' menu's mode numbers for Mode's values.
constexpr int kDebugMode[kModeCount] = {0, 3, 2, 4, 5, 1, 7};
constexpr const char* kModeName[kModeCount] = {"Race", "Road Rage", "Traffic Attack", "Burning Lap", "Eliminator",
                                               "Crash", "Race (no Crashbreaker)"};

inline uint8_t* Host(uint8_t* base, uint32_t va) {
#if REX_PLATFORM_WIN32
  return base + va + (va >= 0xE0000000u ? 0x1000u : 0u);  // as cpu/burnout_wmv_ffmpeg.cpp
#else
  return base + va;
#endif
}
uint64_t Ld64(uint8_t* base, uint32_t va) {
  uint64_t v;
  std::memcpy(&v, Host(base, va), 8);
  return __builtin_bswap64(v);
}
void St64(uint8_t* base, uint32_t va, uint64_t v) {
  v = __builtin_bswap64(v);
  std::memcpy(Host(base, va), &v, 8);
}
void St32(uint8_t* base, uint32_t va, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(Host(base, va), &v, 4);
}
void St8(uint8_t* base, uint32_t va, uint8_t v) { *Host(base, va) = v; }

std::mutex g_mutex;
Request g_request;
bool g_pending = false;
std::atomic<bool> g_menu_entry{false};
std::atomic<uint8_t*> g_base{nullptr};
std::string g_result;
std::atomic<int64_t> g_menu_update_ms{-100000};

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void SetResult(std::string text) {
  REXLOG_INFO("single event: {}", text);
  std::lock_guard lock(g_mutex);
  g_result = std::move(text);
}

bool GuestBool(PPCFunc* function, PPCContext& ctx, uint8_t* base, uint32_t list, uint64_t id) {
  ctx.r3.u64 = list;
  ctx.r4.u64 = id;
  function(ctx, base);
  return (ctx.r3.u32 & 0xFF) != 0;
}

// On the game's thread, the main menu current.
void Run(PPCContext& ctx, uint8_t* base, const Request& r) {
  auto in = [](int v, int count) { return v >= 0 && v < count; };
  if (!in(r.mode, kModeCount) || !in(r.location, kLocations) || !in(r.route, kRoutes) ||
      !in(r.car_class, kCarClasses) || !in(r.car, kCars) || !in(r.colour, kColours) || !in(r.rivals, kMaxRivals + 1)) {
    SetResult("not started: a value out of range");
    return;
  }
  const uint64_t track = Ld64(base, kLocationIds + 8 * uint32_t(r.location)) + Ld64(base, kRouteIds + 8 * uint32_t(r.route));
  const uint64_t car = Ld64(base, kCarIds + 8 * uint32_t(r.car)) + Ld64(base, kClassIds + 8 * uint32_t(r.car_class));
  // The developers' menu's own checks (sub_822026E8): without them a missing car or track is asked of the loader.
  if (!GuestBool(__imp__sub_822D2568, ctx, base, kCarList, car) ||
      !GuestBool(__imp__sub_822D2710, ctx, base, kCarList, car)) {
    SetResult("not started: this class has no such car (or it is locked)");
    return;
  }
  if (!GuestBool(__imp__sub_822D64E0, ctx, base, kTrackList, track)) {
    SetResult("not started: this location has no such route");
    return;
  }
  St32(base, kDebugBlock + 4, uint32_t(kDebugMode[r.mode]));
  St64(base, kDebugBlock + 8, track);
  St64(base, kDebugBlock + 16, car);
  St32(base, kDebugBlock + 24, uint32_t(r.colour));
  St32(base, kDebugBlock + 28, uint32_t(r.rivals));
  St8(base, kDebugBlock + 32, 0);  // "New Flow" off
  St8(base, kDebugBlock + 33, r.traffic ? 1 : 0);
  St8(base, kDebugBlock + 34, 0);
  St8(base, kDebugBlock + 35, 0);
  St32(base, kDebugBlock + 36, 0);  // event number
  ctx.r3.u64 = kDebugBlock;
  ctx.r4.u64 = 5;  // eGtStateActionEvent
  ctx.r5.u64 = 0;
  ctx.r6.u64 = 0;
  ctx.r7.u64 = 0;
  __imp__sub_82206500(ctx, base);
  SetResult(fmt::format("started: {}, location {}, route {}, class {}, car {}, {} rival(s), traffic {}", kModeName[r.mode],
                        r.location, r.route, r.car_class, r.car, r.rivals, r.traffic ? "on" : "off"));
}

}  // namespace

bool Enabled() { return REXCVAR_GET(burnout_single_event); }

bool AtMainMenu() { return NowMs() - g_menu_update_ms.load(std::memory_order_relaxed) < 500; }

void Start(const Request& request) {
  std::lock_guard lock(g_mutex);
  g_request = request;
  g_pending = true;
  g_result = "waiting for the main menu";
}

void Cancel() {
  std::lock_guard lock(g_mutex);
  if (g_pending) g_result = "cancelled";
  g_pending = false;
}

bool Pending() {
  std::lock_guard lock(g_mutex);
  return g_pending;
}

// Diagnostics for the event start (2026-11-27, the freeze of the first console test): the menu flow's current
// state by name whenever it changes, with two flags the retail starts set. Read from the UI thread; a torn read
// costs one odd line.
void Poll() {
  uint8_t* base = g_base.load(std::memory_order_relaxed);
  if (!base) return;
  static uint64_t last_id = 0;
  static uint32_t last_flags = ~0u;
  uint32_t state;
  std::memcpy(&state, Host(base, 0x82A59E98u + 4), 4);
  state = __builtin_bswap32(state);
  const uint64_t id = state >= 0x82000000u && state < 0x90000000u ? Ld64(base, state) : 0;
  const uint32_t flags = uint32_t(*Host(base, 0x828465E0u + 0x73FA6u)) | uint32_t(*Host(base, 0x828D3170u + 99)) << 8 |
                         uint32_t(*Host(base, 0x82A52D50u + 319)) << 16;
  if (id == last_id && flags == last_flags) return;
  last_id = id, last_flags = flags;
  static const char kAlphabet[] = " -/0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_";
  char name[13] = {};
  uint64_t v = id;
  for (int i = 11; i >= 0; --i) name[i] = kAlphabet[v % 40], v /= 40;
  REXLOG_INFO("single event: menu state '{}' ({:08X}), start flag {}, in-game flag {}, players type {}", name, state,
              flags & 0xFF, (flags >> 8) & 0xFF, (flags >> 16) & 0xFF);
}

bool TakeMenuEntry() {
  return g_menu_entry.exchange(false, std::memory_order_relaxed);
}

std::string LastResult() {
  std::lock_guard lock(g_mutex);
  return g_result;
}

}  // namespace burnout::single_event

// The main menu state's Action. Reached through the state's table only (0x8203948C), so no direct call bypasses this.
REX_HOOK_RAW(sub_8220E140) {
  using namespace burnout::single_event;
  const uint32_t action = ctx.r4.u32;
  g_base.store(base, std::memory_order_relaxed);
  // Action 5 with r6 == 2 is a button of the page: 0 World Tour, 1 Multiplayer, 2 Xbox Live, 3 Driver Details,
  // 4 Burnout Clips; the game ignores any other. 5 is the SINGLEPLAYER button of the patched menu movie.
  const bool single_button = action == 5 && ctx.r6.u32 == 2 && ctx.r7.u32 == 5;
  if (action == 5 && ctx.r6.u32 == 2 && ctx.r7.u32 > 4)
    REXLOG_INFO("single event: main menu option {}", ctx.r7.u32);
  __imp__sub_8220E140(ctx, base);
  if (single_button && Enabled())
    g_menu_entry.store(true, std::memory_order_relaxed);
  if (action != 4) {  // eGtStateActionUpdate
    return;
  }
  g_menu_update_ms.store(NowMs(), std::memory_order_relaxed);
  if (!Enabled()) {
    return;
  }
  static bool autostart_done = false;
  if (!autostart_done) {
    autostart_done = true;
    const std::string text = REXCVAR_GET(burnout_single_event_autostart);
    int v[8] = {};
    if (!text.empty() &&
        std::sscanf(text.c_str(), "%d,%d,%d,%d,%d,%d,%d,%d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8) {
      Request r;
      r.mode = v[0], r.location = v[1], r.route = v[2], r.car_class = v[3], r.car = v[4], r.colour = v[5];
      r.rivals = v[6], r.traffic = v[7] != 0;
      Start(r);
    }
  }
  Request request;
  {
    std::lock_guard lock(g_mutex);
    if (!g_pending) return;
    g_pending = false;
    request = g_request;
  }
  Run(ctx, base, request);
}
