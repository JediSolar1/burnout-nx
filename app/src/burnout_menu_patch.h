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
};
// Null until the start has read it, or when the bundle has no such texture.
const ButtonAtlas* Buttons();
// 0.5.1: the game's own EA TRAX plate (the texture "EATrax" of the player's data\Global.txd: the EA disc on its left
// half, the plate's black end, gold band and TRAX tab on its right half), read at start as RGBA. Null when the
// player's file has no such texture: the pages then draw their plain plate.
struct PlateArt {
  uint32_t width = 0, height = 0;
  std::vector<uint8_t> rgba;
};
const PlateArt* TraxPlate();

}  // namespace burnout::menu_patch
