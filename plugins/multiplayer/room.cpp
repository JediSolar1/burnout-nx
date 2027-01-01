// burnout-nx MP-B 0.1.0 (2026-12-06): a room on this network (room.h): Xerenge's ealobby server, the plugin's copy
// (ealobby/, made by tools/mp/port_ealobby.py), run one turn at a time by the room's task.
#include "room.h"

#include <bnx_runtime.h>

#include <memory>

#include "ealobby/server.h"

namespace mp::room {
namespace {

bnx::Mutex g_mutex;                       // the snapshot below (the page reads it on the drawing thread)
std::unique_ptr<ealobby::Server> g_server;  // the room's task only, after Start
std::vector<Player> g_players;
uint32_t g_games = 0, g_lobbies = 0, g_clips = 0;
uint64_t g_clip_bytes = 0;
bool g_running = false;

void Snapshot() {
  std::vector<Player> players;
  if (g_server)
    for (auto& [name, address] : g_server->PlayerList()) players.push_back({name, address});
  const ealobby::Locker* locker = g_server ? g_server->Clips() : nullptr;
  const uint32_t clips = locker ? uint32_t(locker->Clips().size()) : 0;
  const uint64_t bytes = locker ? locker->Bytes() : 0;
  bnx::Lock lock(g_mutex);
  g_clips = clips;
  g_clip_bytes = bytes;
  g_players = std::move(players);
  g_games = g_server ? uint32_t(g_server->GameCount()) : 0;
  g_lobbies = g_server ? uint32_t(g_server->LobbyCount()) : 0;
  g_running = g_server && g_server->Running();
}

}  // namespace

bool Start(uint32_t self, std::string* error, bool clips) {
  if (g_server && g_server->Running()) return true;
  if (!self) {
    *error = "this console has no network address";
    return false;
  }
  ealobby::shim::SetSelfAddress(self);
  ealobby::Options options;
  options.host = "0.0.0.0";
  char dotted[16];
  ealobby::inet_ntop(ealobby::AF_INET, &self, dotted, sizeof(dotted));
  options.self_address = dotted;  // seamless multiplayer: announced to the LAN's other lobbies (UDP 31859)
  options.advertise = dotted;     // where @dir sends the players (this console)
  options.locker_port = clips ? options.directory_port + 2 : 0;  // no Burnout Clips in a room
  options.locker_dir = "clips";
  ealobby::shim::SetHomeOnly(clips);
  auto server = std::make_unique<ealobby::Server>(
      options, [](const std::string& line) { bnx::Log(BNX_LOG_INFO, "[multiplayer] room: %s", line.c_str()); });
  if (!server->Start()) {
    *error = "ports 31860/31861 could not be opened (is another lobby running on this console?)";
    return false;
  }
  if (clips && !server->Clips()) {
    server->Stop();
    *error = "port 31862 could not be opened (is another clip server running on this console?)";
    return false;
  }
  g_server = std::move(server);
  Snapshot();
  return true;
}

void Step(uint32_t timeout_ms) {
  if (!g_server) return;
  g_server->Step(int(timeout_ms));
  Snapshot();
}

void Stop() {
  if (g_server) {
    g_server->Stop();
    g_server.reset();
  }
  bnx::Lock lock(g_mutex);
  g_players.clear();
  g_games = g_lobbies = g_clips = 0;
  g_clip_bytes = 0;
  g_running = false;
}

bool Running() {
  bnx::Lock lock(g_mutex);
  return g_running;
}

std::vector<Player> Players() {
  bnx::Lock lock(g_mutex);
  return g_players;
}

uint32_t Games() {
  bnx::Lock lock(g_mutex);
  return g_games;
}

uint32_t LanServers() {
  bnx::Lock lock(g_mutex);
  return g_lobbies;
}

uint32_t ClipsStored() {
  bnx::Lock lock(g_mutex);
  return g_clips;
}

uint64_t ClipBytes() {
  bnx::Lock lock(g_mutex);
  return g_clip_bytes;
}

}  // namespace mp::room
