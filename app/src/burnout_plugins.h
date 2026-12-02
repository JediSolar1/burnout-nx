// burnout-nx (2026-12-02, release 0.5.0): the game's side of the plugin system (burnout_plugins.cpp). The loader and
// the interface are in plugins/ (plugins/README.md); this gives the plugins the game's own services (the music
// player, the menus' pages, the game's memory, the EA TRAX switches) and loads the plugin mods that are on.
#pragma once

#include <string>

namespace burnout::plugins {

// At start, after the mods are laid and before the game runs (OnPostSetup): loads every mod of kind = plugin that is
// on. A plugin that cannot be loaded is reported (the log, the MODS page) and the game goes on without it.
void Start();
// At the game's exit.
void Shutdown();
// Whether the plugin with this id runs in this start.
bool Running(const std::string& id);

}  // namespace burnout::plugins
