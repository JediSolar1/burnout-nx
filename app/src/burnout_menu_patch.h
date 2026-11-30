// burnout-nx (2026-11-30, release 0.4.0): JUKEBOX and MODS rows in the game's own Pause > Options menu
// (burnout_menu_patch.cpp).
#pragma once

namespace burnout::menu_patch {

// Before the runtime is set up (OnPreSetup): asks the mod loader to lay the patched menus over the game's files.
void Install();

}  // namespace burnout::menu_patch
