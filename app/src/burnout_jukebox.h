// burnout-nx (2026-11-30, the Jukebox mod, release 0.4.0): the game's side of the Jukebox (burnout_jukebox.cpp).
#pragma once

namespace burnout::jukebox {

// At start, after the mods are laid (OnPostSetup): runs the Jukebox when its mod was loaded.
void Start();
// Whether the Jukebox runs in this start (its page and its menu entry are shown only then).
bool Running();

}  // namespace burnout::jukebox
