// burnout-nx (2026-12-29): the cars' reflections drawn in turns.
//
// Taken from Xerenge by shipa-2 (https://github.com/shipa-2/Xerenge), rexglue/src/reflection_faces.cpp and its two hooks
// in rexglue/functions.toml (commit e738de5), GPL-3.0, and used with its owner's permission. The idea, the two loops,
// their addresses and the order of the faces are Xerenge's. Added here: a turn of its own for each player, a second cube
// for split screen, the setting that can be changed while the game runs, and the in-run A/B.
//
// The game draws the surroundings six times more for the reflection cube, at 128x128, before each player's picture:
// 0x8216A448 in an event (the loop over the faces at 0x8216A5F8), 0x8216A7B8 in the garage (0x8216A93C), the face in
// r26. The hook is asked at the top of the loop; a face left out goes straight to the loop's increment, so neither the
// game nor the renderer does anything for it, and the cube keeps what that face showed last.
//
// Split screen draws the cube once for each player (0x820F2DC8 calls the player's whole picture twice), into the same
// texture. A face left out would then show the other player's surroundings, so the second player gets a cube of its own:
// its pointer stands in the scene object while that player's picture is drawn, and the game's own is put back after it.
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "renut_engine/gpu/banjo_renut_tuning.h"  // g_ab_off
#include "renut_engine/gpu/d3d/d3d_native.h"      // CreateTexture
#include "renut_engine/gpu/guest/guest_memory.h"

REXCVAR_DEFINE_INT32(burnout_reflection_faces, 2, "Burnout/Graphics",
                     "The cars' reflections: how many of the six sides of the surroundings are drawn anew in each frame, for "
                     "each player. 6: all, as the Xbox 360 game does. 3, 2 or 1: in turns, so a reflection is up to one, two "
                     "or five frames old and the frame costs less. Changes at once. In-run A/B 100001 (its off half: 6)")
    .range(1, 6);

namespace {

constexpr int kAbTarget = 100001;  // (a port's own targets start at 100000)
constexpr uint32_t kScene = 0x82923170;             // the object with the cube, its camera and the faces' matrices
constexpr uint32_t kCube = kScene + 4416;           // word: the cube texture
constexpr uint32_t kCubeFormat = 0x18280186;        // as 0x821514D8 makes the game's own
constexpr uint32_t kSplitViews = 2;

struct View {
  uint32_t turn = 0;
  uint32_t fresh = 0;  // full turns still to draw, so that no side is empty or from another place
  std::chrono::steady_clock::time_point last{};
};
// The game's own thread alone draws.
View g_views[kSplitViews + 1];  // the players', and the garage's
uint32_t g_second_cube = 0, g_game_cube = 0;
bool g_second_failed = false;

uint32_t Word(uint32_t va) {
  uint32_t v;
  std::memcpy(&v, renut::gpu::GuestPtr<uint8_t>(va), 4);
  return __builtin_bswap32(v);
}
void SetWord(uint32_t va, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(renut::gpu::GuestPtr<uint8_t>(va), &v, 4);
}

// The groups the six faces are drawn in: 1 (all at once), 2, 3 or 6.
uint32_t Groups() {
  if (banjo::renut_gpu::g_ab_off.load(std::memory_order_relaxed) == kAbTarget) return 1;
  const int32_t faces = REXCVAR_GET(burnout_reflection_faces);
  return faces <= 1 ? 6u : faces == 2 ? 3u : faces <= 5 ? 2u : 1u;
}

void BeginTurn(View& view, uint32_t groups) {
  const auto now = std::chrono::steady_clock::now();
  // Every side after a break (a loading screen, the first event) and when the setting changes back to all.
  if (groups == 1 || now - view.last > std::chrono::milliseconds(500)) view.fresh = 2;
  else if (view.fresh) --view.fresh;
  view.last = now;
  ++view.turn;
}

bool LeftOut(const View& view, uint32_t face, uint32_t groups) {
  return groups != 1 && !view.fresh && face < 6 && face % groups != view.turn % groups;
}

uint32_t g_groups_now = 1;  // kept for the six faces of one turn

}  // namespace

// In an event: r26 the face, r20 the player.
bool BurnoutReflectionFaceSkipped(PPCRegister& r26, PPCRegister& r20) {
  const uint32_t face = r26.u32, player = r20.u32 < kSplitViews ? r20.u32 : 0;
  View& view = g_views[player];
  if (face == 0) {
    g_groups_now = Groups();
    if (player == 1 && g_groups_now != 1 && !g_second_failed) {
      if (!g_second_cube) {
        g_second_cube = renut::gpu::native::CreateTexture(128, 128, 6, 1, 0, kCubeFormat, 0, 5);
        g_second_failed = !g_second_cube;
        view.last = {};  // its sides are empty
        REXLOG_INFO("[burnout] split screen's second reflection cube: {:#x}", g_second_cube);
      }
      if (g_second_cube && Word(kCube) != g_second_cube) {
        g_game_cube = Word(kCube);
        SetWord(kCube, g_second_cube);
      }
    }
    // Without a cube of its own the second player would leave its surroundings in the first one's: all faces, both.
    if (g_second_failed) g_groups_now = 1;
    BeginTurn(view, g_groups_now);
  }
  return LeftOut(view, face, g_groups_now);
}

// In the garage and the car pictures: r26 the face.
bool BurnoutReflectionFaceSkippedGarage(PPCRegister& r26) {
  View& view = g_views[kSplitViews];
  if (r26.u32 == 0) {
    g_groups_now = Groups();
    BeginTurn(view, g_groups_now);
  }
  return LeftOut(view, r26.u32, g_groups_now);
}

// Split screen: both players' pictures are drawn. The game's own cube goes back before anything else can look for it.
void BurnoutReflectionSplitDone() {
  if (g_game_cube && Word(kCube) == g_second_cube) SetWord(kCube, g_game_cube);
  g_game_cube = 0;
}
