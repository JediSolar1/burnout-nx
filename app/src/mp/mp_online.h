// burnout-nx MP-B 0.1.0 (2026-12-06): the main program's side of online play.
//
// Online play is off unless the multiplayer plugin (mods/multiplayer) registers a BnxOnline through online_set and
// reports itself active. While it is off, every SDK export and game hook answers exactly as the offline game does.
// This file is the bridge: plugin (BnxOnline) -> SDK (rex::kernel::xam::OnlineProvider) -> game hooks
// (burnout_online.cpp, ported from Xerenge).
#pragma once

#include <cstdint>
#include <string>

#include <bnx_plugin.h>

namespace burnout::mp {

// The plugin's provider (NULL clears it). False when another plugin already holds it.
bool SetPluginOnline(const void* owner, const BnxOnline* online);
// Is online play active now (a provider registered and active)?
bool OnlineActive();
// The game's login went back to its start while online (failed, timed out, or the player left): tells the plugin.
void NotifyLoginEnded(uint32_t how);  // BnxOnline::login_ended's values

// MP-B 0.3.0 (BnxOnline's 0.3.0 fields; a 0.2.x plugin has none: false / 0 / nothing).
bool ClipsConnect(uint32_t give_up_ms);  // start the plugin's quiet connection to the clip server
uint32_t ClipsState();      // 0 none or failed, 1 under way, 2 connected
bool SetPageMode(uint32_t mode);  // the plugin's next page: 0 its first screen, 1 the clip server chooser
uint32_t LockerPort();      // the active server's Locker port, 0 none
bool ClipsScreenUp();       // the screens BURNOUT CLIPS opened are up (burnout_online.cpp); any thread
// MP-B 0.3.1 (burnout_online.cpp). The game's online login is done and online play is active: its online main menu
// can be shown. Any thread.
bool OnlineMenuReady();
// An item of the game's own online main menu, run on the game's thread as if chosen there (0 QUICK MATCH, 1 CUSTOM
// MATCH, 2 CREATE MATCH, 3 SCOREBOARDS, 4 OPTIONS), once no page of the port is open. Any thread.
void RequestGameMenu(uint32_t item);
// When the game last put up one of its own message boxes while online (steady clock, ms; 0: never). Any thread.
int64_t LastPopupMs();

// The lobby server's address as dotted text when the player connected to a server (Locker and news live there),
// "" when there is none (offline, or this console's own room).
std::string LockerServerAddress();

// A plain HTTP GET (blocking, a few seconds at most): the body when the answer is 200, else "".
std::string HttpGet(const std::string& host_port, const std::string& path);

// A game record's player at `public_be` (its router) whose XNADDR names `local_be` (its own network). Kept for the
// SDK's XNet address translation.
void NoteLobbyAddress(uint32_t local_be, uint32_t public_be);
// The public address noted for a local one, or the address itself.
uint32_t PublicFor(uint32_t local_be);

// The id a player goes by in a game: FNV-1a of the whole name, positive and non-zero (Xerenge's ealobby::PlayerId,
// aries.h, GPL-3.0-or-later; the lobby server computes the same, so both must agree).
inline uint32_t PlayerId(const std::string& name) {
  uint32_t h = 2166136261u;
  for (unsigned char c : name) {
    h = (h ^ c) * 16777619u;
  }
  h &= 0x7FFFFFFFu;
  return h ? h : 1;
}

}  // namespace burnout::mp
