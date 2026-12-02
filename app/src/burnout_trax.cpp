// burnout-nx (2026-12-02, release 0.5.0): the game's own EA TRAX song switches (burnout_trax.h).
//
// Read from the recompiled code of this default.xex (docs/burnout-notes.md, "EA Trax"):
//  - the music manager is the object at 0x8268748C; +732 is its song count (41 once it has listed its songs), +736
//    the number switched on, +192 the list of the songs that are on (the rotation), +740 the place in it;
//  - the switches are bit 0 of one byte per song at 0x828465E0 (the game's options, saved with the profile);
//  - sub_822AD828(manager, song, on) is the EA TRAX menu's toggle: it sets the bit and keeps +736 in step;
//  - sub_822BF618(manager) makes the rotation again from the switches (the menu calls it when it closes after a
//    change, sub_821EBD98);
//  - sub_822CB4F0 is the manager's update, once a frame on the game's thread.
// The update is hooked: a change asked for by a plugin is made there by calling the game's own two functions, so the
// game's data is only ever written on the game's thread by the game's code. The same hook compares the 41 bits with
// what it saw last and tells the observer of each change, so a change made in the game's menu reaches the plugin too.
#include "burnout_trax.h"

#include <array>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_STRING(trax_test_game_toggle, "", "Burnout/Mods",
                      "Test runs only: EA TRAX songs (numbers 0 to 40, comma separated) whose switch is changed by the "
                      "game's own toggle, as its EA TRAX screen does, about 45 s after the songs are listed. Not through "
                      "the plugins' queue: this tests that a change made in the game reaches a plugin. Empty: none");

namespace burnout::trax {
namespace {

constexpr uint32_t kManager = 0x8268748C;
constexpr uint32_t kSongCount = 732;
constexpr uint32_t kSwitches = 0x828465E0;

std::mutex g_mutex;
std::vector<std::pair<int, bool>> g_pending;       // asked for, not yet made
std::function<void(int, bool)> g_observer;
bool g_announce_all = true;                        // the observer has not been told every switch yet
std::array<int8_t, kSongs> g_seen;                 // the game thread's last look (-1: none)
bool g_seen_valid = false;

uint8_t* Host(uint32_t va) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(va); }
bool Ready() {
  uint32_t count;
  std::memcpy(&count, Host(kManager + kSongCount), 4);
  return __builtin_bswap32(count) == uint32_t(kSongs);
}

}  // namespace

int Enabled(int number) {
  if (number < 0 || number >= kSongs || !REX_KERNEL_MEMORY() || !Ready()) return -1;
  return *Host(kSwitches + uint32_t(number)) & 1;
}

bool SetEnabled(int number, bool on) {
  if (number < 0 || number >= kSongs || !REX_KERNEL_MEMORY() || !Ready()) return false;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_pending.emplace_back(number, on);
  return true;
}

void SetObserver(std::function<void(int number, bool on)> observer) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_observer = std::move(observer);
  g_announce_all = true;
}

// The game's thread, before the manager's update. Returns the changes to make (taken from the queue).
std::vector<std::pair<int, bool>> TakePending() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return std::exchange(g_pending, {});
}

// The game's thread, after any change was made: tells the observer what differs from the last look.
void Publish() {
  if (!Ready()) return;
  std::function<void(int, bool)> observer;
  bool all;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    observer = g_observer;
    all = g_announce_all;
    if (observer) g_announce_all = false;
  }
  if (!g_seen_valid) {
    g_seen.fill(-1);
    g_seen_valid = true;
    // The switches as the game has them at its first listing (from the profile's options once it is loaded).
    std::string off;
    for (int n = 0; n < kSongs; ++n)
      if (!(*Host(kSwitches + uint32_t(n)) & 1)) off += (off.empty() ? "" : ", ") + std::to_string(n);
    REXLOG_INFO("[trax] the game's switches at the first listing: off: {}", off.empty() ? std::string("none") : off);
  }
  for (int n = 0; n < kSongs; ++n) {
    const int8_t now = int8_t(*Host(kSwitches + uint32_t(n)) & 1);
    const bool changed = now != g_seen[size_t(n)];
    g_seen[size_t(n)] = now;
    if (observer && (all || changed)) observer(n, now != 0);
  }
}

bool ReadyForHook() { return REX_KERNEL_MEMORY() && Ready(); }

// trax_test_game_toggle: the songs to toggle now (once, about 45 s of updates after the songs were listed).
std::vector<int> TestToggles() {
  static int frames = 0;
  static bool done = false;
  std::vector<int> out;
  if (done || ++frames < 45 * 60) return out;
  done = true;
  const std::string list = REXCVAR_GET(trax_test_game_toggle);
  int value = -1;
  for (size_t i = 0; i <= list.size(); ++i) {
    const char c = i < list.size() ? list[i] : ',';
    if (c >= '0' && c <= '9') {
      value = (value < 0 ? 0 : value * 10) + (c - '0');
    } else {
      if (value >= 0 && value < kSongs) out.push_back(value);
      value = -1;
    }
  }
  return out;
}

}  // namespace burnout::trax

REX_EXTERN(__imp__sub_822CB4F0);  // the music manager's update (once a frame)
REX_EXTERN(__imp__sub_822AD828);  // the EA TRAX menu's toggle: r3 manager, r4 song, r5 1 on / 0 off
REX_EXTERN(__imp__sub_822BF618);  // the rotation made again from the switches: r3 manager

REX_HOOK_RAW(sub_822CB4F0) {
  namespace trax = burnout::trax;
  {  // one line each: the update is reached, and the game has listed its songs (what a log needs to tell the two apart)
    static bool first = true, listed = false;
    if (first) {
      first = false;
      REXLOG_INFO("[trax] the music manager's update is hooked (first call)");
    }
    if (!listed && trax::ReadyForHook()) {
      listed = true;
      REXLOG_INFO("[trax] the game's {} EA TRAX songs are listed: the switches are shared with plugins from now on",
                  burnout::trax::kSongs);
    }
  }
  if (trax::ReadyForHook()) {
    const auto pending = trax::TakePending();
    if (!pending.empty()) {
      const PPCContext saved = ctx;  // the game's registers, as its update expects them
      bool changed = false;
      for (const auto& [number, on] : pending) {
        if (trax::Enabled(number) == (on ? 1 : 0)) continue;
        ctx.r3.u64 = 0x8268748Cu;
        ctx.r4.u64 = uint32_t(number);
        ctx.r5.u64 = on ? 1u : 0u;
        __imp__sub_822AD828(ctx, base);
        changed = true;
        REXLOG_INFO("[trax] the game's EA TRAX switch of song {} set {}", number, on ? "on" : "off");
      }
      if (changed) {
        ctx = saved;
        ctx.r3.u64 = 0x8268748Cu;
        __imp__sub_822BF618(ctx, base);  // as the game's menu does when it closes after a change
      }
      ctx = saved;
    }
    const auto test = trax::TestToggles();
    if (!test.empty()) {
      const PPCContext saved = ctx;
      for (int number : test) {
        const bool on = trax::Enabled(number) != 1;
        ctx.r3.u64 = 0x8268748Cu;
        ctx.r4.u64 = uint32_t(number);
        ctx.r5.u64 = on ? 1u : 0u;
        __imp__sub_822AD828(ctx, base);
        REXLOG_INFO("[trax] test: song {} set {} by the game's own toggle (trax_test_game_toggle)", number, on ? "on" : "off");
      }
      ctx = saved;
      ctx.r3.u64 = 0x8268748Cu;
      __imp__sub_822BF618(ctx, base);
      ctx = saved;
    }
    trax::Publish();
  }
  __imp__sub_822CB4F0(ctx, base);
}
