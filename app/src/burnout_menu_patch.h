// burnout-nx (2026-11-30, releases 0.4.0 and 0.4.1): the port's rows in the game's own menus (burnout_menu_patch.cpp):
// Pause > Options (JUKEBOX, MODS, EXTERNAL SETTINGS, ACHIEVEMENTS) and Driver Details > Settings (EXTERNAL SETTINGS,
// ACHIEVEMENTS); the game's own button icons for the port's pages.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace burnout::menu_patch {

// Before the runtime is set up (OnPreSetup): asks the mod loader to lay the patched menus over the game's files.
void Install();

// The game's button texture (b4buttontextures' "Buttons.tif", read from the player's own bundle at start) as RGBA,
// and where each of its exported icons (A, B, X, Y, LB, RB, LT, RT, Start ...) sits in it.
struct ButtonAtlas {
  struct Icon {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;  // texture coordinates
    float aspect = 1.0f;                   // width / height
  };
  uint32_t width = 0, height = 0;
  std::vector<uint8_t> rgba;
  std::map<std::string, Icon> icons;
  std::vector<uint8_t> tiled;  // the texels as the bundle has them (8_8_8_8, tiled), and their pitch
  uint32_t pitch = 0;
};
// Null until the start has read it, or when the bundle has no such texture.
const ButtonAtlas* Buttons();
// burnout_360_icons (2026-12-19, the owner: CONFIGURATION > 360 ICONS, on by default): the prompts of the menus show the
// Xbox 360's buttons, as the game draws them. Off: the Switch button that presses each. The port's pages and the
// game's own menus follow at once (the game's: painted into its button sheet in memory, burnout_menu_patch.cpp).
bool Icons360();
// 0.5.1: the game's own EA TRAX plate (the texture "EATrax" of the player's data\Global.txd: the EA disc on its left
// half, the plate's black end, gold band and TRAX tab on its right half), read at start as RGBA. Null when the
// player's file has no such texture: the pages then draw their plain plate.
struct PlateArt {
  uint32_t width = 0, height = 0;
  std::vector<uint8_t> rgba;
};
const PlateArt* TraxPlate();
// A part of one of the player's game files ("fe/FeMain.bin"), exactly `size` bytes; false when the file has less.
bool ReadGameFile(const std::string& path, std::vector<uint8_t>* out, size_t offset, size_t size);

// MP-B 0.3.0: a listener for the options the game's own menus dispatch (MenuScreenManager.SelectedOption), called on
// the game's thread before the game acts on one. It returns true when it has taken the option (the game's dispatch is
// then not run). One listener; null: none.
using OptionListenerFn = bool (*)(uint32_t option);
OptionListenerFn& OptionListener();

// MP-B 0.3.0: the front end is up (its background movie is among the game's menus, or the menus are not made yet:
// the start). False in a race. Sampled on the game's drawing thread a few times a second; safe from any thread.
bool FrontEndShown();

// MP-B 0.3.0: the front end's current screen (the game's screen manager, +0xE0; 0 before the first menu choice).
// PC run x16_diag: 4 the main menu, 0x19 BURNOUT CLIPS (also under its popups). Safe from any thread.
constexpr uint32_t kScreenMainMenu = 0x04;
constexpr uint32_t kScreenTourRank = 0x0A, kScreenTourEvent = 0x0C;  // World Tour: rank, location (0x0B), event
constexpr uint32_t kScreenClips = 0x19, kScreenClipViewer = 0x1B;
uint32_t CurrentScreen();
// MP-B 0.3.1. The game's online main menu (QUICK MATCH ...), and the screens of the start flow (the start screen and
// the loading of the player file), where the port's credits line is shown. The ids were read from the game's own
// screen manager in PC runs of this revision (the "[pages] the game's screen is" lines).
// PC runs y03_ids to y06_ids: 0x5b, 6, 7, 8 (the opening), 9 (the start screen), 0x44 (the player file), then 4 (the
// main menu); ONLINE: 0x5a (signing in), then 0x36 (the online main menu); from it 0x3a (custom match), 0x3f
// (scoreboards), 0x39 (options). Only the opening and the start screen count as "back at the start" (0x44 is not
// taken for it: nothing shows that it is the player file's screen alone).
constexpr uint32_t kScreenOnlineMain = 0x36;
// MP-B 0.3.2: one of the game's own message boxes is up (its front-end popup object's flag; any thread).
bool PopupUp();
inline bool IsStartFlowScreen(uint32_t screen) { return screen >= 6 && screen <= 9; }

}  // namespace burnout::menu_patch
