// burnout-nx MP-B 0.1.0 (2026-12-06): a room on this network: Xerenge's lobby server (ealobby, GPL-3.0-or-later)
// run inside the multiplayer plugin over the host's sockets, in the manner of Xerenge's local multiplayer (every
// copy runs a lobby of its own and the copies find each other on the LAN, UDP 31859). See room.cpp.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mp::room {

// Opens the lobby on TCP 31860 / 31861 of every address and the LAN beacon on UDP 31859. `self` is this console's
// IPv4 (network order), announced to the other lobbies. False with the reason.
// `clips`: LOCALHOST, the same lobby with Burnout Clips' store (TCP 31862, files in the plugin's folder "clips"), for a
// home network's addresses only.
bool Start(uint32_t self, std::string* error, bool clips = false);
// One turn of the server: waits for the sockets up to timeout_ms, then serves what came. Call it from one task.
void Step(uint32_t timeout_ms);
// Closes every socket. The game's own connection to the room ends with it.
void Stop();
bool Running();

struct Player {
  std::string name;
  std::string address;
};
// The players logged in to this room, and the games it knows (its own and the LAN's), for the page.
std::vector<Player> Players();
uint32_t Games();
uint32_t LanServers();
// What LOCALHOST stores.
uint32_t ClipsStored();
uint64_t ClipBytes();

}  // namespace mp::room
