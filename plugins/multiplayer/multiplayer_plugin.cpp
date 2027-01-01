// burnout-nx MP-B 0.2.0 (2026-12-07; first version MP-B 0.1.0, 2026-12-06): the multiplayer plugin (mods/multiplayer).
// EXPERIMENTAL.
//
// What it does:
//   - its page, ONLINE, opens when the player picks XBOX LIVE in the game's menu (the main program opens it, see
//     app/src/mp/burnout_online.cpp), from Pause > Options, and with the Back button while online;
//   - ONLINE NAME: the player's own choice (X or A: the keyboard), shown with its four-digit tag ("burn567#0042").
//     It is kept in multiplayer.ini; the player file and its name are never touched;
//   - SERVER: Xerenge's community server or a saved preset (name, address, port);
//   - CONNECT TO SERVER, HOST A ROOM (a lobby of this console's own, room.cpp, Xerenge's ealobby);
//   - OPEN LOBBIES: the rooms found on this network (LAN beacons) and the rooms the server lists;
//   - MY ROOMS: open, or with a password the server checks (a burnout-nx lobby only);
//   - before going online, a notice about mods and online play, with the mods that are on;
//   - DIAGNOSTICS: what the console, the directory and the lobby answer, and a log file;
//   - while online, it answers the game's Xbox Live questions (BnxOnline): the online name, the lobby's address
//     and port, this console's address, the installation's number.
// Without this plugin, or with it off, the game stays offline exactly as before.
//
// Xerenge (https://github.com/shipa-2/Xerenge) is GPL-3.0-or-later; its protocol knowledge and its lobby server are
// used here with credit. burnout-nx is GPL-3.0.
#include <bnx_runtime.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "multiplayer_core.h"
#include "room.h"

namespace {

const BnxHost* H = nullptr;
bnx::Mutex g_mutex;  // the state below, between the page (drawing thread), tasks and the game's threads

constexpr char kSettingsFile[] = "multiplayer.ini";
constexpr char kDiagFile[] = "diagnostics.txt";
constexpr char kVersion[] = "0.3.3";
constexpr char kBuild[] = "MP-B-0.3.3";
constexpr char kServersFile[] = "servers.ini";  // MP-B 0.3.0: where COMMUNITY and TALLY are

// MP-B 0.3.1: the four screens of the owner's concepts (see "The pages" below) and their steps.
enum class Screen { kBrowser, kNotice, kOnlineMenu, kRooms, kSettings, kDiag, kClips };
enum class Want { kNone, kConnect, kHost };
enum class Phase { kOffline, kBusy, kOnline, kHosting };

// MP-B 0.3.1: what a look at a listed server found (a TCP connection to its directory, timed; a burnout-nx lobby is
// also asked for its room count). Nothing is assumed: a server not looked at yet says so.
struct Probe {
  int choice = 0;        // -1 COMMUNITY, -2 TALLY, else a preset's index
  int state = 0;         // 0 being checked, 1 it answered, 2 no answer (why)
  int ping_ms = 0;       // the time the connection took
  int rooms = -1;        // -1: not known (the server does not list them)
  std::string why;
};
// The rows of "Online Play".
enum class BKind { kHeadServers, kServer, kAddServer, kHeadLocal, kLocalRoom, kLocalNone, kHost, kRefresh, kSettings };

struct Mod {
  std::string name, id;
  bool plugin = false;
  bool running = false;
};

// Work that waits on the network or the keyboard. A plugin's tasks run one at a time, and a room on this console
// is one task for as long as it is open: while hosting, a job is handed to the room's own loop instead.
enum class Job { kNone, kRefresh, kJoin, kDiag };

struct BRow {
  BKind kind;
  int choice;     // kServer
  mp::Room room;  // kLocalRoom
};

struct State {
  mp::Settings settings;
  // MP-B 0.3.1
  std::vector<Probe> probes;
  std::vector<BRow> brows;            // the browser's rows as last shown
  int ask_next = -1;                  // a keyboard to open after the one that just closed (an Ask), -1: none
  uint32_t action = 0, action_serial = 0;  // BnxPageView.action
  bool auto_quick = false;            // a room was picked before connecting: the game's quick match enters it
  // MP-B 0.3.2
  uint32_t menu_row = 0;              // the online main menu's row to come back to (after OPTIONS, a game item)
  bool clips_busy = false;            // RECONNECT (the clip server chooser) is asking the server
  Screen settings_from = Screen::kBrowser;
  bool settings_close = false;        // the settings were opened by the game's own button: B closes the page
  std::string s_sub, s_extra, s_help, s_px[2];
  mp::BuiltinServers servers;         // MP-B 0.3.0: servers.ini
  // 2026-12-29: LOCALHOST, the lobby and clip server inside the game. Its host is this console's address.
  mp::Preset local{mp::kLocalName, "", mp::kDirectoryPort};
  std::string local_error;            // why it did not start
  bool clips_connecting = false;      // MP-B 0.3.0: the connection under way is Burnout Clips' (no page, one round)
  uint64_t clips_give_up = 0;         // ... and when the game stops waiting for it (H->time_ms)
  Screen screen = Screen::kBrowser;
  Want want = Want::kNone;            // what the notice leads to
  uint32_t select_serial = 1, select_row = 0;
  uint32_t highlight = 0;             // the chosen row (BNX_PAGE_HIGHLIGHT)
  Phase phase = Phase::kOffline;
  std::string busy_text;              // "CONNECTING TO ..."
  std::string message;                // the last result or problem, one line
  bool message_bad = false;
  std::string server_label;           // the server online play goes to ("HOME PC", "THIS CONSOLE")
  uint32_t server_address = 0;        // ... its address (network order) and directory port
  uint16_t server_port = mp::kDirectoryPort;
  bool server_bnx = false;            // it answers burnout-nx's questions (names, passwords, the room list)
  std::vector<Mod> mods;              // the mods that are on, for the notice
  std::string mods_word;              // mp::ModsWord of the ones that may change the game
  BnxNetStatus net{};
  bool cancel = false;                // B while busy
  bool keyboard_open = false;
  bool remove_armed = false;          // REMOVE PRESET pressed once
  // Rooms of one's own: open, or with a password (memory only: never written to a file or a log).
  bool private_rooms = false;
  std::string room_password;
  // OPEN LOBBIES
  std::vector<mp::Room> rooms;
  std::string rooms_status;           // "SEARCHING...", "NO ROOMS FOUND", ...
  bool rooms_busy = false;
  uint64_t rooms_time = 0;            // when the list was last asked for
  // A room picked in OPEN LOBBIES: where it is and what to give.
  uint32_t join_server = 0;           // offline: the lobby to connect to (0: the selected server)
  uint32_t join_id = 0;
  std::string join_host, join_password;
  bool join_needs_password = false;
  Job room_job = Job::kNone;          // for the room's loop while hosting
  // DIAGNOSTICS
  std::vector<std::pair<std::string, std::string>> diag;
  bool diag_busy = false;
  uint32_t diag_step = 0;             // the step of the route being checked while diag_busy
  std::string last_connect = "NOT TRIED", last_discovery = "NOT TRIED", last_join = "NOT TRIED";
  // Strings handed to the host (valid until the next callback).
  std::string s_text, s_tag, s_value, s_note, s_line[3], s_heading, s_source, s_panel_note, s_empty, s_alt;
  std::string s_badge[3];
};
State g;

// What the game's threads read: no lock, no waits.
std::atomic<uint32_t> g_active{0};
std::atomic<uint32_t> g_service{0};  // the lobby's IPv4, network order
std::atomic<uint32_t> g_port{0};     // its directory port
std::atomic<uint32_t> g_local{0};
std::atomic<uint64_t> g_identity{0};
char g_online_name[mp::kNameMax + 1] = {};

std::atomic<bool> g_room_loop{false};
// 2026-12-29: LOCALHOST's thread (BnxHost::service_run). It owns the server while it runs, so a room hosted meanwhile is
// this same lobby (g_room_on_local): the ports are fixed, and a console has one lobby.
enum LocalState : uint32_t { kLocalOff, kLocalStarting, kLocalRunning, kLocalStopping };
std::atomic<uint32_t> g_local_state{kLocalOff};
std::atomic<bool> g_local_stop{false};
std::atomic<bool> g_room_on_local{false};
// MP-B 0.3.0: Burnout Clips' quiet connection (BnxOnline::clips_state), the Locker port of the active server, and
// the screen the next opening of the page shows (BnxOnline::page_mode).
std::atomic<uint32_t> g_clips_state{0};
std::atomic<uint32_t> g_locker_port{0};
std::atomic<uint32_t> g_page_mode{0};
std::atomic<uint32_t> g_login_ended{0};  // set on a game thread: BnxOnline::login_ended's value + 1 (0: nothing)

void SaveSettings() {
  const std::string text = mp::FormatSettings(g.settings);
  if (!H->file_write(H, kSettingsFile, text.data(), text.size()))
    bnx::Log(BNX_LOG_WARN, "[multiplayer] %s not written", kSettingsFile);
}

void SetMessage(const std::string& text, bool bad) {
  g.message = text;
  g.message_bad = bad;
  bnx::Log(bad ? BNX_LOG_WARN : BNX_LOG_INFO, "[multiplayer] %s", text.c_str());
}

std::string WireName() { return mp::WireName(g.settings.online_name, uint32_t(g.settings.tag)); }

void ReadNetwork() {
  BnxNetStatus s{};
  s.size = uint32_t(sizeof(s));
  if (!H->net_status(H, &s)) {
    s.link = 0;
    mp::CopyText(s.error, sizeof(s.error), "the network status cannot be read");
  }
  g.net = s;
  g.local.host = s.link && s.address ? mp::DottedAddress(s.address) : std::string();
}

// Which mods count for "the same game on both sides": every mod that is on except this one and the Jukebox (music
// only; raced online with it on, console run 9 of MP-B 0.1.0).
bool ModChangesGame(const Mod& m) { return m.id != "multiplayer" && m.id != "jukebox"; }

void ReadMods() {
  g.mods.clear();
  H->mods_list(
      H,
      [](void*, const BnxModInfo* m) {
        if (!m || !m->enabled) return;
        Mod mod;
        mod.name = m->name && *m->name ? m->name : (m->folder ? m->folder : "?");
        mod.id = m->id && *m->id ? m->id : (m->folder ? m->folder : "");
        mod.plugin = m->plugin != 0;
        mod.running = m->running != 0;
        g.mods.push_back(std::move(mod));
      },
      nullptr);
  std::vector<std::string> ids;
  for (const Mod& m : g.mods)
    if (ModChangesGame(m)) ids.push_back(m.id);
  g.mods_word = mp::ModsWord(ids);
}

void Select(uint32_t row) {
  g.select_row = row;
  ++g.select_serial;
}
// MP-B 0.3.1: the host does `action` once (BnxPageView.action: an item of the game's online menu, its Back, the
// CONFIGURATION page). (g_mutex held)
void HostDo(uint32_t action) {
  g.action = action;
  ++g.action_serial;
}

// The player's own saved server when one is selected (COMMUNITY and TALLY are not presets: servers.ini names them).
const mp::Preset* SelectedPreset() {
  return g.settings.selected >= 0 && size_t(g.settings.selected) < g.settings.presets.size()
             ? &g.settings.presets[size_t(g.settings.selected)]
             : nullptr;
}
// MP-B 0.3.0: the server a choice names: -1 COMMUNITY, -2 TALLY, -3 LOCALHOST, else a preset.
const mp::Preset& ServerAt(int choice) {
  if (choice >= 0 && size_t(choice) < g.settings.presets.size()) return g.settings.presets[size_t(choice)];
  return choice == -3 ? g.local : choice == -2 ? g.servers.tally : g.servers.community;
}
const mp::Preset& SelectedServer() { return ServerAt(g.settings.selected); }
bool IsCommunity() { return g.settings.selected == -1; }
std::string SelectedName() { return mp::UpperText(SelectedServer().name); }
std::string SelectedHost() { return SelectedServer().host; }
uint16_t SelectedPort() { return SelectedServer().port; }
// Burnout Clips' server (Settings::clips): -1 COMMUNITY, -2 TALLY, -3 LOCALHOST, or a preset's index.
int ClipsChoice() {
  const std::string want = mp::UpperText(g.settings.clips);
  if (want == mp::kTallyName) return -2;
  if (want == mp::kLocalName) return -3;
  for (size_t i = 0; i < g.settings.presets.size(); ++i)
    if (mp::UpperText(g.settings.presets[i].name) == want) return int(i);
  return -1;
}
// A dotted IPv4 address is shown only when the player asks (owner, 2026-12-09: no addresses on screen by default).
std::string Shown(const std::string& host) {
  int dots = 0;
  bool digits = !host.empty();
  for (char c : host) {
    if (c == '.') ++dots;
    else if (c < '0' || c > '9') digits = false;
  }
  return digits && dots == 3 ? std::string("SET (A: SHOW AND EDIT)") : host;
}

// ---- The game's Xbox Live answers ----------------------------------------------------------------------------

uint32_t OnlineActive(void*) { return g_active.load(); }
uint32_t OnlineService(void*, uint32_t) { return g_service.load(); }
uint32_t OnlineLocal(void*) { return g_local.load(); }
uint32_t OnlineName(void*, char* out, size_t size) {
  if (!g_active.load() || !out || !size || !g_online_name[0]) return 0;
  mp::CopyText(out, size, g_online_name);
  return 1;
}
uint32_t OnlinePort(void*) { return g_active.load() ? g_port.load() : 0; }
uint64_t OnlineIdentity(void*) { return g_identity.load(); }
// A game thread: flags only. A room on this console stays (the game goes back into it); a server is left, so
// the next XBOX LIVE shows this page again (PageEvent, BNX_PAGE_OPENED, tidies the rest and says why).
void OnlineLoginEnded(void*, uint32_t how) {
  if (!g_active.load() || g_room_loop.load() || g_room_on_local.load()) return;
  g_active.store(0);
  g_locker_port.store(0);
  g_clips_state.store(0);
  g_login_ended.store(how + 1);
}
void ClipsTask(void*);
bool StartLocal();
// MP-B 0.3.0 (BnxOnline::clips_connect): a game thread, when BURNOUT CLIPS is chosen offline.
uint32_t OnlineClipsConnect(void*, uint32_t give_up_ms) {
  bnx::Lock lock(g_mutex);
  if (g_login_ended.load() && g.phase == Phase::kOnline) {  // the last online play ended: tidy as the page would
    g_login_ended.store(0);
    g_active.store(0);
    g_service.store(0);
    g.server_label.clear();
    g.server_address = 0;
    g.phase = Phase::kOffline;
  }
  if (g.phase != Phase::kOffline || g_active.load()) return 0;
  // The page reads these when it opens; Clips opens no page. This console's own address (g.net) is what the game's
  // XNet answers with once online: left at 0, its login stops at "connecting to Live" (PC run x11_clips: 'macx' 0).
  ReadNetwork();
  ReadMods();
  const mp::Preset& server = ServerAt(ClipsChoice());
  if (!g.net.link || !g.net.address) {
    bnx::Log(BNX_LOG_INFO, "[multiplayer] Burnout Clips: no network (%s)", g.net.error);
    return 0;
  }
  if (server.host.empty() || mp::CheckOnlineName(g.settings.online_name) != mp::NameProblem::kNone) {
    bnx::Log(BNX_LOG_INFO, "[multiplayer] Burnout Clips: no clip server (%s)",
             server.host.empty() ? "its address is not set" : "no online name yet");
    return 0;
  }
  if (ClipsChoice() == -3 && !StartLocal()) {  // chosen before: it runs again when Clips are opened
    bnx::Log(BNX_LOG_WARN, "[multiplayer] Burnout Clips: LOCALHOST did not start (%s)", g.local_error.c_str());
    return 0;
  }
  g.cancel = false;
  g.clips_connecting = true;
  g.clips_give_up = H->time_ms(H) + give_up_ms;
  g.phase = Phase::kBusy;
  g.busy_text = "BURNOUT CLIPS: CONNECTING TO " + mp::UpperText(server.name) + "...";
  g_clips_state.store(1);
  if (!H->task_run(H, &ClipsTask, nullptr)) {
    g.clips_connecting = false;
    g.phase = Phase::kOffline;
    g_clips_state.store(0);
    return 0;
  }
  return 1;
}
uint32_t OnlineClipsState(void*) { return g_clips_state.load(); }
void OnlinePageMode(void*, uint32_t mode) { g_page_mode.store(mode); }
uint32_t OnlineLockerPort(void*) { return g_active.load() ? g_locker_port.load() : 0; }
const BnxOnline kOnline = {uint32_t(sizeof(BnxOnline)), nullptr,      &OnlineActive, &OnlineService,
                           &OnlineLocal,                &OnlineName,  &OnlineLoginEnded, &OnlinePort,
                           &OnlineIdentity,             &OnlineClipsConnect, &OnlineClipsState, &OnlinePageMode,
                           &OnlineLockerPort};

void GoOnline(uint32_t service, uint16_t port, const std::string& label, bool bnx_server) {
  g.menu_row = 0;
  mp::CopyText(g_online_name, sizeof(g_online_name), WireName());
  g_identity.store(g.settings.install_id);
  g_local.store(g.net.address);
  g_service.store(service);
  g_port.store(port);
  g_login_ended.store(0);
  g_locker_port.store(0);  // only Burnout Clips' connection names one (set after this)
  g_active.store(1);
  g.server_label = label;
  g.server_address = service;
  g.server_port = port;
  g.server_bnx = bnx_server;
}

void GoOffline() {
  g_room_on_local.store(false);
  g_active.store(0);
  g_service.store(0);
  g_locker_port.store(0);
  g_clips_state.store(0);
  g.server_label.clear();
  g.server_address = 0;
  g.server_bnx = false;
}

// ---- Asking a lobby's directory ---------------------------------------------------------------------------------

using Pump = void (*)();  // run while waiting (the room's own loop, when the question goes to this console's room)

// Waits for one socket (BNX_NET_READ / WRITE) up to `ms`, in short steps so that B can cancel. 1 ready, 0 timed
// out, -1 cancelled or failed.
int WaitFor(int32_t s, uint32_t want, uint32_t ms, Pump pump) {
  const uint64_t end = H->time_ms(H) + ms;
  for (;;) {
    {
      bnx::Lock lock(g_mutex);
      if (g.cancel) return -1;
    }
    if (BNX_HOST_HAS(H, stopping) && H->stopping(H)) return -1;
    if (pump) pump();
    BnxNetPoll p{s, want, 0};
    const int32_t r = H->net_poll(H, &p, 1, pump ? 5 : 100);
    if (r < 0) return -1;
    if (r > 0 && p.ready) return (p.ready & want) ? 1 : -1;
    if (H->time_ms(H) >= end) return 0;
  }
}

std::string NetErrorText(int32_t e) {
  switch (e) {
    case BNX_NET_ECONNREFUSED: return "the connection was refused (no lobby server is running there on that port)";
    case BNX_NET_ETIMEDOUT: return "no answer (timed out)";
    case BNX_NET_EUNREACH: return "that address cannot be reached from this network";
    case BNX_NET_ERESET: return "the server closed the connection";
    case BNX_NET_EDOWN: return "the network is down";
    default: return "the connection failed (error " + std::to_string(-e) + ")";
  }
}

struct Answer {
  bool ok = false;        // an ealobby directory answered
  std::string why;        // when not
  std::string body;       // its KEY=VALUE lines
  bool bnx = false;       // it knows burnout-nx's questions
  uint16_t lobby_port = 0;
};

// One question to the directory at address:port, as the game asks ('@dir'), with burnout-nx's own fields added.
// A server that answers is an ealobby; one that also says BNX knows the added fields.
Answer AskDirectory(uint32_t address, uint16_t port, const std::string& fields, Pump pump = nullptr) {
  Answer result;
  const int32_t s = H->net_open(H, BNX_NET_TCP);
  if (s < 0) {
    result.why = "no socket could be opened";
    return result;
  }
  int32_t r = H->net_connect(H, s, address, port);
  if (r < 0 && r != BNX_NET_EINPROGRESS && r != BNX_NET_EAGAIN) {
    result.why = NetErrorText(r);
    H->net_close(H, s);
    return result;
  }
  int w = WaitFor(s, BNX_NET_WRITE, 8000, pump);
  if (w <= 0) {
    result.why = w == 0 ? "no answer within 8 seconds (timed out)" : "cancelled";
    H->net_close(H, s);
    return result;
  }
  if (const int32_t e = H->net_error(H, s); e < 0) {
    result.why = NetErrorText(e);
    H->net_close(H, s);
    return result;
  }
  const std::vector<uint8_t> ask =
      mp::AriesEncode("@dir", std::string("PROD=burnout-nx-mp-probe\nVERS=") + kBuild + "\n" + fields);
  r = H->net_send(H, s, ask.data(), uint32_t(ask.size()));
  if (r != int32_t(ask.size())) {
    result.why = r < 0 ? NetErrorText(r) : "the question could not be sent";
    H->net_close(H, s);
    return result;
  }
  std::vector<uint8_t> in;
  const uint64_t end = H->time_ms(H) + 8000;
  for (;;) {
    const uint64_t now = H->time_ms(H);
    if (now >= end) {
      result.why = "the server took the connection but did not answer as a lobby server (timed out)";
      break;
    }
    w = WaitFor(s, BNX_NET_READ, uint32_t(end - now), pump);
    if (w < 0) {
      result.why = "cancelled";
      break;
    }
    if (w == 0) continue;
    uint8_t buffer[2048];
    r = H->net_recv(H, s, buffer, sizeof(buffer));
    if (r == BNX_NET_EAGAIN) continue;
    if (r <= 0) {
      result.why = r == 0 ? "the server closed the connection without answering" : NetErrorText(r);
      break;
    }
    in.insert(in.end(), buffer, buffer + r);
    std::string command, body;
    size_t used = 0;
    if (mp::AriesTake(in, &command, &body, &used)) {
      uint16_t lobby_port = 0;
      if (mp::IsDirectoryAnswer(command, body, &lobby_port)) {
        result.ok = true;
        result.body = body;
        result.lobby_port = lobby_port;
        result.bnx = !mp::AriesField(body, "BNX").empty();
      } else {
        result.why = "incompatible: the server answered, but not as Xerenge's lobby server (ealobby)";
      }
      break;
    }
    if (in.size() > 65536) {
      result.why = "incompatible: the server's answer is not EA's lobby protocol";
      break;
    }
  }
  H->net_close(H, s);
  return result;
}

// The fields that say who asks. `with_claims` adds what is set for this player on the server: the password of its
// rooms, the password it gives, the room it wants.
std::string IdentityFields(bool with_claims) {
  // (g_mutex held)
  std::string f = "NAME=" + WireName() + "\nIDENT=" + mp::IdentWord(g.settings.install_id) + "\nMODS=" + g.mods_word + "\n";
  if (with_claims) {
    f += "SPAS=" + (g.private_rooms ? g.room_password : std::string()) + "\n";
    f += "JPAS=" + g.join_password + "\n";
    f += "JOIN=" + std::to_string(g.join_id) + "\n";
  }
  return f;
}

// ---- LOCALHOST: the lobby and clip server inside the game -------------------------------------------------------

// Waits on nothing for `ms` (a plugin has no sleep of its own: a socket nobody writes to).
void WaitABit(uint32_t ms) {
  const int32_t s = H->net_open(H, BNX_NET_UDP);
  if (s < 0) return;
  H->net_bind(H, s, 0, 0, 0);
  BnxNetPoll p{s, BNX_NET_READ, 0};
  H->net_poll(H, &p, 1, ms);
  H->net_close(H, s);
}

void LocalService(void*) {
  uint32_t self = 0;
  {
    bnx::Lock lock(g_mutex);
    self = g.net.address;
  }
  std::string error;
  const bool open = mp::room::Start(self, &error, true);
  {
    bnx::Lock lock(g_mutex);
    g.local_error = open ? std::string() : error;
    if (!open) SetMessage("LOCALHOST could not start: " + error + ".", true);
    else SetMessage("LOCALHOST is running. Players on your network can use it as their server.", false);
  }
  if (open) g_local_state.store(kLocalRunning);
  while (open && !g_local_stop.load() && !H->stopping(H)) mp::room::Step(100);
  mp::room::Stop();
  if (open) bnx::Log(BNX_LOG_INFO, "[multiplayer] LOCALHOST stopped");
  g_local_state.store(kLocalOff);
}

// (g_mutex held) True when it runs or is starting; else local_error says why.
bool StartLocal() {
  const uint32_t state = g_local_state.load();
  if (state == kLocalRunning || state == kLocalStarting) return true;
  g.local_error.clear();
  if (!BNX_HOST_HAS(H, service_run) || !BNX_HOST_HAS(H, disk_free)) g.local_error = "this version of the game cannot run it";
  else if (state == kLocalStopping) g.local_error = "it is still stopping: try again in a moment";
  else if (g_room_loop.load()) g.local_error = "you are hosting a game: close it first, then start LOCALHOST";
  else if (!g.net.link || !g.net.address) g.local_error = "there is no network";
  if (!g.local_error.empty()) return false;
  g_local_stop.store(false);
  g_local_state.store(kLocalStarting);
  if (H->service_run(H, &LocalService, nullptr)) return true;
  g_local_state.store(kLocalOff);
  g.local_error = "no thread could be started";
  return false;
}

// (g_mutex held)
void StopLocal() {
  if (g_local_state.load() != kLocalRunning) return;
  if (g_room_on_local.load()) {
    SetMessage("Your game is open on LOCALHOST: close it first (Online Play, Close my game).", true);
    return;
  }
  if (g.phase == Phase::kOnline && g.server_address == g.net.address) {  // Burnout Clips here use it
    GoOffline();
    g.phase = Phase::kOffline;
  }
  g_local_state.store(kLocalStopping);
  g_local_stop.store(true);
  SetMessage("LOCALHOST is stopping. The clips stay on the card.", false);
}

// ---- Connecting -----------------------------------------------------------------------------------------------

void ConnectTask(void*) {
  std::string host, label;
  uint16_t port = mp::kDirectoryPort;
  uint32_t address = 0;
  bool clips = false;
  {
    bnx::Lock lock(g_mutex);
    clips = g.clips_connecting;
    if (clips) {  // MP-B 0.3.0: Burnout Clips' server, not the one ONLINE has selected
      const mp::Preset& server = ServerAt(ClipsChoice());
      host = server.host;
      port = server.port;
      label = mp::UpperText(server.name);
    } else if (g.join_server) {  // a room found on this network: its own lobby
      address = g.join_server;
      host = mp::DottedAddress(address);
      label = g.join_host.empty() ? host : g.join_host + "'S ROOM";
    } else {
      host = SelectedHost();
      port = SelectedPort();
      label = SelectedName();
    }
  }
  std::string why, tag_note;
  bool bnx_server = false;
  if (clips) {  // LOCALHOST was asked to start a moment ago
    for (int k = 0; k < 40 && g_local_state.load() == kLocalStarting; ++k) WaitABit(50);
  }
  if (!address) {
    mp::Address parsed;
    const mp::AddressProblem problem = mp::ParseAddress(host, &parsed);
    if (problem != mp::AddressProblem::kNone) {
      why = mp::AddressProblemText(problem);
    } else if (!H->net_resolve(H, parsed.host.c_str(), &address) || !address) {
      why = "the name " + parsed.host + " could not be found (check the address and the console's internet)";
    }
  }
  if (why.empty()) {
    bnx::Log(BNX_LOG_INFO, "[multiplayer] %s is %s; asking its directory (TCP %u)", host.c_str(),
             mp::DottedAddress(address).c_str(), unsigned(port));
    // The name is asked for; a server that knows the question says when another installation holds it and which
    // tag is free. At most a few rounds: a tag that is taken between the answer and the next question.
    for (int round = 0; round < (clips ? 1 : 4); ++round) {
      std::string fields;
      {
        bnx::Lock lock(g_mutex);
        fields = IdentityFields(true);
      }
      const Answer a = AskDirectory(address, port, fields);
      if (!a.ok) {
        why = a.why;
        break;
      }
      bnx_server = a.bnx;
      if (mp::AriesField(a.body, "INUSE") != "1") break;
      uint32_t tag = 0;
      if (!mp::ParseTag(mp::AriesField(a.body, "FREETAG"), &tag) || round == 3) {
        why = "another player on this server already uses your name and tag: change the name or the tag (ONLINE NAME)";
        break;
      }
      bnx::Lock lock(g_mutex);
      tag_note = "YOUR TAG IS NOW #" + mp::TagText(tag) + ": #" + mp::TagText(uint32_t(g.settings.tag)) +
                 " WAS IN USE ON THIS SERVER. ";
      g.settings.tag = int(tag);
      SaveSettings();
    }
  }
  bool close_page = false;
  {
    bnx::Lock lock(g_mutex);
    if (clips) {
      // MP-B 0.3.0: no page, no notice; the game's Clips log in to this server and its Locker (port + 2).
      g.clips_connecting = false;
      g.cancel = false;
      if (why.empty() && H->time_ms(H) > g.clips_give_up) why = "no answer before the game went on offline";
      if (why.empty()) {
        GoOnline(address, port, label, bnx_server);
        g_locker_port.store(uint32_t(port) + 2);
        g.phase = Phase::kOnline;
        g.last_connect = "BURNOUT CLIPS: THE DIRECTORY ANSWERED";
        SetMessage("BURNOUT CLIPS: CONNECTED TO " + label + " AS " + WireName() + ".", false);
        g_clips_state.store(2);
      } else {
        g.phase = Phase::kOffline;
        g.last_connect = "BURNOUT CLIPS FAILED: " + why;
        SetMessage("BURNOUT CLIPS COULD NOT CONNECT TO " + label + ": " + why, true);
        g_clips_state.store(0);
      }
      return;
    }
    if (g.cancel) {
      g.phase = Phase::kOffline;
      g.last_connect = "CANCELLED";
      g.auto_quick = false;
      SetMessage("Connection cancelled.", false);
    } else if (!why.empty()) {
      g.phase = Phase::kOffline;
      g.last_connect = "FAILED: " + why;
      g.auto_quick = false;
      // MP-B 0.3.1 (console report: a server that never answered looked like a menu that would not open): what failed
      // and what to do about it.
      SetMessage("Could not connect to " + label + ": " + why +
                     ". Check that the server is running, its address (Right) and port (Left), or choose another server.",
                 true);
    } else {
      GoOnline(address, port, label, bnx_server);
      g.phase = Phase::kOnline;
      g.last_connect = "THE DIRECTORY ANSWERED" + std::string(bnx_server ? " (A BURNOUT-NX LOBBY)" : " (A XERENGE LOBBY)");
      std::string text = tag_note + "CONNECTED TO " + label + " AS " + WireName() + ". The game logs in now.";
      if (g.join_id) text += " QUICK MATCH then enters " + g.join_host + "'s game.";
      else g.auto_quick = false;
      if (!bnx_server && g.private_rooms) text += " This server has no room passwords: your rooms are open.";
      SetMessage(text, false);
      close_page = true;
    }
    g.cancel = false;
    g.join_server = 0;
    g.join_id = 0;
    g.join_password.clear();
  }
  if (close_page && BNX_HOST_HAS(H, page_close)) H->page_close(H);
}

// ---- OPEN LOBBIES ---------------------------------------------------------------------------------------------

uint32_t Ip(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
  uint32_t v = 0;
  const uint8_t bytes[4] = {a, b, c, d};
  std::memcpy(&v, bytes, 4);
  return v;  // network order
}

// Rooms announced on this network (Xerenge's seamless multiplayer beacon, UDP 31859), heard for `ms`.
bool ScanLan(uint32_t ms, std::vector<mp::Room>* rooms, std::string* why) {
  const int32_t s = H->net_open(H, BNX_NET_UDP);
  if (s < 0) {
    *why = "no socket could be opened";
    return false;
  }
  const int32_t b = H->net_bind(H, s, 0, mp::kBeaconPort, BNX_NET_REUSE | BNX_NET_BROADCAST);
  if (b < 0) {
    *why = b == BNX_NET_EINUSE ? "port 31859 is in use on this device (another lobby runs here)" : NetErrorText(b);
    H->net_close(H, s);
    return false;
  }
  if (BNX_HOST_HAS(H, net_multicast)) H->net_multicast(H, s, Ip(239, 255, 77, 77), 1);
  const uint64_t end = H->time_ms(H) + ms;
  for (;;) {
    const uint64_t now = H->time_ms(H);
    if (now >= end) break;
    const int w = WaitFor(s, BNX_NET_READ, uint32_t(end - now), nullptr);
    if (w < 0) break;
    if (w == 0) continue;
    char in[2048];
    uint32_t from = 0;
    uint16_t from_port = 0;
    const int32_t r = H->net_recvfrom(H, s, in, sizeof(in), &from, &from_port);
    if (r <= 0) continue;
    mp::Room room;
    std::string server;
    if (!mp::ParseBeacon(std::string(in, size_t(r)), &room, &server)) continue;
    room.server = from;  // where the beacon came from (the text names the same lobby)
    bool known = false;
    for (mp::Room& have : *rooms)
      if (have.server == room.server && have.id == room.id) {
        have = room;
        known = true;
      }
    if (!known) rooms->push_back(room);
  }
  H->net_close(H, s);
  return true;
}

void TakeList(const Answer& a, std::vector<mp::Room>* rooms, uint32_t server) {
  const uint32_t n = mp::NumberText(mp::AriesField(a.body, "GAMES"));
  for (uint32_t i = 0; i < n && i < 64; ++i) {
    mp::Room room;
    if (!mp::ParseRoom(mp::AriesField(a.body, "G" + std::to_string(i)), &room)) continue;
    room.server = room.lan ? 0 : server;
    rooms->push_back(room);
  }
}

// MP-B 0.3.1: looks at every listed server: a TCP connection to its directory, timed (the ping shown), and for a
// server other than COMMUNITY the room list's count. Xerenge's community lobby is not asked a question without the
// player's CONNECT, as before; the connection alone says whether it is up.
void ProbeServers() {
  struct Target {
    int choice;
    std::string host;
    uint16_t port;
  };
  std::vector<Target> targets;
  {
    bnx::Lock lock(g_mutex);
    if (g.settings.list_community) targets.push_back({-1, g.servers.community.host, g.servers.community.port});
    if (g.settings.list_tally) targets.push_back({-2, g.servers.tally.host, g.servers.tally.port});
    for (size_t i = 0; i < g.settings.presets.size(); ++i)
      targets.push_back({int(i), g.settings.presets[i].host, g.settings.presets[i].port});
    std::vector<Probe> fresh;
    for (const Target& t : targets) {
      Probe p;
      p.choice = t.choice;
      fresh.push_back(p);
    }
    g.probes = std::move(fresh);
  }
  for (const Target& t : targets) {
    Probe p;
    p.choice = t.choice;
    p.state = 2;
    mp::Address parsed;
    uint32_t address = 0;
    if (t.host.empty()) {
      p.why = "no address is set";
    } else if (mp::ParseAddress(t.host, &parsed) != mp::AddressProblem::kNone) {
      p.why = "its address is not valid";
    } else if (!H->net_resolve(H, parsed.host.c_str(), &address) || !address) {
      p.why = "its name could not be found";
    } else {
      const int32_t s = H->net_open(H, BNX_NET_TCP);
      if (s < 0) {
        p.why = "no socket could be opened";
      } else {
        const uint64_t start = H->time_ms(H);
        const int32_t r = H->net_connect(H, s, address, t.port);
        if (r < 0 && r != BNX_NET_EINPROGRESS && r != BNX_NET_EAGAIN) {
          p.why = NetErrorText(r);
        } else {
          const int w = WaitFor(s, BNX_NET_WRITE, 3000, nullptr);
          const int32_t e = w > 0 ? H->net_error(H, s) : 0;
          if (w == 0) p.why = "no answer within 3 seconds";
          else if (w < 0) p.why = "the check was cancelled";
          else if (e < 0) p.why = NetErrorText(e);
          else {
            p.state = 1;
            p.ping_ms = int(H->time_ms(H) - start);
          }
        }
        H->net_close(H, s);
      }
      if (p.state == 1 && t.choice != -1) {
        const Answer a = AskDirectory(address, t.port, "LIST=1\n", nullptr);
        if (!a.ok) {
          p.state = 2;
          p.why = a.why;
        } else if (a.bnx) {
          p.rooms = int(mp::NumberText(mp::AriesField(a.body, "GAMES")));
        }
      }
    }
    bnx::Lock lock(g_mutex);
    for (Probe& have : g.probes)
      if (have.choice == p.choice) have = p;
  }
}

// Fills the list. Online: what the connected lobby lists (its own rooms and those it hears on its network).
// Offline: the rooms announced on this network, and what the selected server lists without a login.
void RefreshRooms(Pump pump) {
  Phase phase;
  uint32_t address = 0;
  uint16_t port = 0;
  std::string host, label;
  bool preset = false;
  {
    bnx::Lock lock(g_mutex);
    phase = g.phase;
    address = g.server_address;
    port = g.server_port;
    host = SelectedHost();
    label = SelectedName();
    preset = !IsCommunity();  // MP-B 0.3.0: TALLY lists its rooms like a preset's burnout-nx lobby
    if (phase == Phase::kOffline || phase == Phase::kBusy) port = SelectedPort();
  }
  std::vector<mp::Room> rooms;
  std::string status;
  if (phase == Phase::kOnline || phase == Phase::kHosting) {
    const Answer a = AskDirectory(address, port, "LIST=1\n", pump);
    if (!a.ok) status = "THE SERVER DID NOT ANSWER: " + a.why;
    else if (!a.bnx) status = "THIS SERVER DOES NOT LIST ITS ROOMS (NOT A BURNOUT-NX LOBBY). USE THE GAME'S CUSTOM MATCH.";
    else TakeList(a, &rooms, address);
  } else {
    // MP-B 0.3.1 (Online Play): the listed servers are looked at (ProbeServers), and this network is searched for
    // games. The servers' own rooms are shown once connected (Available Games), not here.
    (void)host, (void)label, (void)preset;
    ProbeServers();
    std::string lan_why;
    const bool lan = ScanLan(1500, &rooms, &lan_why);
    if (!lan) status = "This network could not be searched: " + lan_why + ".";
  }
  bnx::Lock lock(g_mutex);
  g.rooms = std::move(rooms);
  g.rooms_busy = false;
  g.rooms_time = H->time_ms(H);
  if (g.rooms.empty() && status.empty()) status = "NO ROOMS FOUND";
  g.rooms_status = status;
  g.last_discovery = g.rooms.empty() ? (status.empty() ? std::string("NO ROOMS FOUND") : status)
                                     : std::to_string(g.rooms.size()) + " ROOM(S) FOUND";
  if (g.cancel) g.cancel = false;
}

void RefreshTask(void*) { RefreshRooms(nullptr); }
void ClipsTask(void*) { ConnectTask(nullptr); }

// The room picked while online: the password is checked and the room becomes the next quick match's.
void JoinOnline(Pump pump) {
  std::string fields, host;
  uint32_t address = 0, id = 0;
  uint16_t port = 0;
  {
    bnx::Lock lock(g_mutex);
    fields = IdentityFields(false) + "JPAS=" + g.join_password + "\nJOIN=" + std::to_string(g.join_id) + "\nCHECK=" +
             std::to_string(g.join_id) + "\n";
    address = g.server_address;
    port = g.server_port;
    host = g.join_host;
    id = g.join_id;
  }
  const Answer a = AskDirectory(address, port, fields, pump);
  bool close_page = false;
  {
    bnx::Lock lock(g_mutex);
    g.rooms_busy = false;
    g.join_password.clear();
    g.join_id = 0;
    if (!a.ok) {
      g.last_join = "FAILED: " + a.why;
      SetMessage("COULD NOT JOIN: " + a.why, true);
    } else if (mp::AriesField(a.body, "FOUND") != "1") {
      g.last_join = "THE ROOM HAS CLOSED";
      SetMessage(host + "'S ROOM HAS CLOSED. REFRESH THE LIST.", true);
    } else if (mp::AriesField(a.body, "PASSOK") != "1") {
      g.last_join = "WRONG PASSWORD";
      SetMessage("WRONG PASSWORD FOR " + host + "'S ROOM.", true);
    } else {
      // MP-B 0.3.1: the room is the next quick match's on the server; the game's own QUICK MATCH is run for the player.
      g.last_join = "ROOM " + std::to_string(id) + " CHOSEN (THE GAME JOINS IT ON QUICK MATCH)";
      SetMessage("Joining " + host + "'s game.", false);
      g.screen = Screen::kOnlineMenu;
      HostDo(BNX_ACTION_GAME_MENU + 0);
    }
  }
  if (close_page && BNX_HOST_HAS(H, page_close)) H->page_close(H);
}

void JoinTask(void*) { JoinOnline(nullptr); }

// ---- DIAGNOSTICS ----------------------------------------------------------------------------------------------

// 0.2.0 (owner's design): the checks are shown as the route from this console to a race.
enum DiagStep : uint32_t { kStepConsole, kStepNetwork, kStepDirectory, kStepLobby, kStepRooms, kStepRace, kSteps };

void DiagAdd(std::vector<std::pair<std::string, std::string>>* out, const std::string& what, const std::string& value) {
  out->push_back({what, value});
}

void RunDiagnostics(Pump pump) {
  std::vector<std::pair<std::string, std::string>> d;
  std::string host, label, name;
  uint16_t port = 0;
  Phase phase;
  uint32_t online_address = 0;
  bool private_rooms = false;
  std::string last_connect, last_discovery, last_join;
  {
    bnx::Lock lock(g_mutex);
    ReadNetwork();
    phase = g.phase;
    host = SelectedHost();
    label = SelectedName();
    port = (phase == Phase::kOnline || phase == Phase::kHosting) ? g.server_port : SelectedPort();
    online_address = g.server_address;
    name = WireName();
    private_rooms = g.private_rooms;
    last_connect = g.last_connect;
    last_discovery = g.last_discovery;
    last_join = g.last_join;
    DiagAdd(&d, "ONLINE NAME", name);
    DiagAdd(&d, "MODE", phase == Phase::kHosting ? "HOSTING A ROOM" : phase == Phase::kOnline ? "CONNECTED TO " + g.server_label
                                                                                             : std::string("OFFLINE"));
    DiagAdd(&d, "SERVER", label);
    DiagAdd(&d, "ADDRESS", host.empty() ? std::string("NOT SET") : host);
    DiagAdd(&d, "PORT", std::to_string(port));
    DiagAdd(&d, "NETWORK", g.net.link ? "CONNECTED (" + mp::DottedAddress(g.net.address) + ")" : std::string("NONE: ") + g.net.error);
    DiagAdd(&d, "MY ROOMS", private_rooms ? "PASSWORD" : "OPEN");
  }
  const auto checking = [&](uint32_t step) {  // the page follows the checks from step to step
    bnx::Lock lock(g_mutex);
    g.diag = d;
    g.diag_step = step;
    if (g.screen == Screen::kDiag) Select(step);
  };
  checking(kStepDirectory);
  uint32_t address = online_address;
  std::string directory = "NOT TRIED", lobby = "NOT TRIED", list = "NOT TRIED";
  if (!address) {
    mp::Address parsed;
    if (host.empty()) directory = "NO ADDRESS SET";
    else if (mp::ParseAddress(host, &parsed) != mp::AddressProblem::kNone) directory = "THE ADDRESS IS NOT VALID";
    else if (!H->net_resolve(H, parsed.host.c_str(), &address) || !address) directory = "THE NAME COULD NOT BE FOUND";
  }
  if (address) {
    const Answer a = AskDirectory(address, port, "LIST=1\n", pump);
    if (!a.ok) {
      directory = "NO ANSWER: " + a.why;
    } else {
      directory = std::string("ANSWERED: ") + (a.bnx ? "BURNOUT-NX LOBBY (ADDITIONS " + mp::AriesField(a.body, "BNX") + ")"
                                                     : "XERENGE LOBBY");
      list = a.bnx ? mp::AriesField(a.body, "GAMES") + " ROOM(S) LISTED" : std::string("NOT SUPPORTED BY THIS SERVER");
      DiagAdd(&d, "DIRECTORY", directory);
      checking(kStepLobby);
      d.pop_back();
      // The lobby's own port: a connection only (the login is the game's).
      uint32_t lobby_address = 0;
      const std::string lobby_host = mp::AriesField(a.body, "ADDR");
      if (!H->net_resolve(H, lobby_host.c_str(), &lobby_address) || !lobby_address) lobby_address = address;
      const int32_t s = H->net_open(H, BNX_NET_TCP);
      if (s < 0) {
        lobby = "NO SOCKET";
      } else {
        const int32_t r = H->net_connect(H, s, lobby_address, a.lobby_port);
        if (r < 0 && r != BNX_NET_EINPROGRESS && r != BNX_NET_EAGAIN) {
          lobby = "PORT " + std::to_string(a.lobby_port) + ": " + NetErrorText(r);
        } else {
          const int w = WaitFor(s, BNX_NET_WRITE, 6000, pump);
          const int32_t e = w > 0 ? H->net_error(H, s) : 0;
          lobby = "PORT " + std::to_string(a.lobby_port) + (w > 0 && e >= 0 ? ": ACCEPTS CONNECTIONS" : w == 0 ? ": NO ANSWER" : ": " + NetErrorText(e));
        }
        H->net_close(H, s);
      }
    }
  }
  DiagAdd(&d, "DIRECTORY", directory);
  DiagAdd(&d, "LOBBY", lobby);
  DiagAdd(&d, "ROOM LIST", list);
  DiagAdd(&d, "LAST CONNECT", last_connect);
  DiagAdd(&d, "LAST SEARCH", last_discovery);
  DiagAdd(&d, "LAST JOIN", last_join);
  DiagAdd(&d, "RACE LINK", "ONLY A GAME WITH ANOTHER PLAYER TESTS IT");
  DiagAdd(&d, "PLUGIN", std::string(kBuild) + " (PLUGIN INTERFACE " + std::to_string(BNX_PLUGIN_ABI) + ")");
  DiagAdd(&d, "GAME", std::string(H->host_name ? H->host_name : "?") + " " + (H->host_version ? H->host_version : "?") + " (" +
                          (H->platform ? H->platform : "?") + ")");
  DiagAdd(&d, "PROTOCOL", "EA LOBBY (XERENGE EALOBBY), ADDITIONS 2");
  // The log file: the same lines. No password is in them; the addresses are this network's own.
  std::string text = "burnout-nx multiplayer diagnostics (" + std::string(kBuild) + ")\n";
  for (const auto& [what, value] : d) text += what + ": " + value + "\n";
  const bool written = H->file_write(H, kDiagFile, text.data(), text.size()) != 0;
  for (const auto& [what, value] : d) bnx::Log(BNX_LOG_INFO, "[multiplayer] diagnostics: %s: %s", what.c_str(), value.c_str());
  bnx::Lock lock(g_mutex);
  g.diag = std::move(d);
  g.diag_busy = false;
  if (g.cancel) g.cancel = false;
  SetMessage(written ? std::string("Checks done. Saved to ") + (BNX_HOST_HAS(H, folder_display) ? H->folder_display(H) : "the mod's folder") +
                           "/" + kDiagFile + "."
                     : "Checks done. The log file could not be written.",
             !written);
}

void DiagTask(void*) { RunDiagnostics(nullptr); }

// ---- Hosting ------------------------------------------------------------------------------------------------

void RoomPump() { mp::room::Step(5); }

// The room's task: opens the lobby, then serves it until CLOSE THE ROOM, a failure or the game's exit. While it
// runs no other task of this plugin does, so the page's jobs are done here, between the server's turns.
void RoomTask(void*) {
  uint32_t self = 0;
  {
    bnx::Lock lock(g_mutex);
    self = g.net.address;
  }
  std::string error;
  const bool open = mp::room::Start(self, &error);
  {
    bnx::Lock lock(g_mutex);
    if (!open || g.cancel) {
      g_room_loop.store(false);
      g.phase = Phase::kOffline;
      if (!open) SetMessage("THE ROOM COULD NOT OPEN: " + error, true);
      else SetMessage("Cancelled.", false);
      g.cancel = false;
    } else {
      GoOnline(self, mp::kDirectoryPort, "THIS CONSOLE", true);
      g.phase = Phase::kHosting;
      SetMessage("Your game is open as " + WireName() + ". Players on this network find it under LOCAL GAMES.", false);
    }
  }
  if (open && g_room_loop.load()) {  // this player's name, mods and room password, told to the room's own lobby
    std::string fields;
    {
      bnx::Lock lock(g_mutex);
      fields = IdentityFields(true);
    }
    AskDirectory(self, mp::kDirectoryPort, fields, &RoomPump);
  }
  while (open && g_room_loop.load()) {
    if (BNX_HOST_HAS(H, stopping) && H->stopping(H)) break;
    mp::room::Step(100);
    Job job = Job::kNone;
    {
      bnx::Lock lock(g_mutex);
      job = g.room_job;
      g.room_job = Job::kNone;
    }
    if (job == Job::kRefresh) RefreshRooms(&RoomPump);
    else if (job == Job::kDiag) RunDiagnostics(&RoomPump);
    else if (job == Job::kJoin) JoinOnline(&RoomPump);
  }
  mp::room::Stop();
  g_room_loop.store(false);
  if (open) bnx::Log(BNX_LOG_INFO, "[multiplayer] the room is closed");
}

// HOST A GAME while LOCALHOST runs: the room opens in that lobby.
void RoomOnLocalTask(void*) {
  uint32_t self = 0;
  std::string fields;
  {
    bnx::Lock lock(g_mutex);
    self = g.net.address;
    fields = IdentityFields(true);
  }
  const Answer a = AskDirectory(self, mp::kDirectoryPort, fields);
  bnx::Lock lock(g_mutex);
  g.phase = Phase::kOffline;
  if (g.cancel) {
    SetMessage("Cancelled.", false);
  } else if (!a.ok) {
    SetMessage("THE ROOM COULD NOT OPEN: LOCALHOST: " + a.why, true);
  } else {
    GoOnline(self, mp::kDirectoryPort, "THIS CONSOLE", true);
    g_room_on_local.store(true);
    g.phase = Phase::kHosting;
    SetMessage("Your game is open on LOCALHOST as " + WireName() + ". Players on this network find it under LOCAL GAMES.", false);
  }
  g.cancel = false;
}

// Starts a job: on a task, or in the room's loop while hosting. (g_mutex held)
bool StartJob(Job job) {
  if (g.phase == Phase::kHosting && !g_room_on_local.load()) {
    g.room_job = job;
    return true;
  }
  BnxTaskFn fn = job == Job::kRefresh ? &RefreshTask : job == Job::kJoin ? &JoinTask : &DiagTask;
  return H->task_run(H, fn, nullptr) != 0;
}

void StartRoom() {
  // (called with g_mutex held)
  g.cancel = false;
  g.phase = Phase::kBusy;
  g.busy_text = "OPENING A ROOM ON THIS NETWORK...";
  g.message.clear();
  if (g_local_state.load() == kLocalStarting || g_local_state.load() == kLocalStopping) {
    g.phase = Phase::kOffline;
    SetMessage("LOCALHOST is starting or stopping: try again in a moment.", true);
    return;
  }
  const bool local = g_local_state.load() == kLocalRunning;
  g_room_loop.store(!local);
  if (!H->task_run(H, local ? &RoomOnLocalTask : &RoomTask, nullptr)) {
    g_room_loop.store(false);
    g.phase = Phase::kOffline;
    SetMessage("THE ROOM COULD NOT OPEN: no task could be started", true);
  }
}

void StopOnline() {
  // (called with g_mutex held)
  if (g.phase == Phase::kHosting) g_room_loop.store(false);
  GoOffline();
  g.phase = Phase::kOffline;
  SetMessage("Offline. Leave the game's online menus to go back to offline play.", false);
}

void StartRefresh() {
  // (g_mutex held)
  if (g.rooms_busy) return;
  g.rooms_busy = true;
  g.rooms_status = "SEARCHING...";
  g.cancel = false;
  if (!StartJob(Job::kRefresh)) {
    g.rooms_busy = false;
    g.rooms_status = "THE SEARCH COULD NOT START";
  }
}

// ---- Keyboard ---------------------------------------------------------------------------------------------------

enum class Ask { kName, kAddress, kPort, kPresetName, kNewPreset, kRoomPassword, kJoinPassword };

// Opens the keyboard (a task: it blocks until the player is done). False when there is none or a task cannot start.
bool AskText(Ask what);

// After a room's password was typed (or none was needed): go to it.
void JoinPicked() {
  // (g_mutex held)
  if (g.phase == Phase::kOnline || g.phase == Phase::kHosting) {
    g.rooms_busy = true;
    g.rooms_status = "ASKING THE SERVER...";
    if (!StartJob(Job::kJoin)) {
      g.rooms_busy = false;
      SetMessage("The join could not start (no task).", true);
    }
    return;
  }
  // Offline: connect first (the notice, then the lobby); the room is asked for with the connection, and the game's
  // quick match enters it once its online menu is up.
  ReadMods();
  g.want = Want::kConnect;
  g.auto_quick = true;
  g.screen = Screen::kNotice;
  Select(uint32_t(g.mods.size()) + 2);  // CONTINUE
}

void KeyboardTask(void* user) {
  const Ask what = Ask(reinterpret_cast<uintptr_t>(user));
  std::string header, guide, initial;
  uint32_t max = 32;
  {
    bnx::Lock lock(g_mutex);
    const mp::Preset* p = SelectedPreset();
    switch (what) {
      case Ask::kName:
        header = "ONLINE NAME";
        guide = "1 to 10 letters, digits, spaces, - _ .";
        initial = g.settings.online_name;
        max = uint32_t(mp::kOnlineNameMax);
        break;
      case Ask::kAddress:
        header = "SERVER ADDRESS";
        guide = "A name or address, like 192.168.1.20";
        initial = p ? p->host : "";
        max = 64;
        break;
      case Ask::kPort:
        header = "SERVER PORT";
        guide = "The directory port. Empty: 31860";
        initial = p ? std::to_string(p->port) : "";
        max = 5;
        break;
      case Ask::kPresetName:
        header = "PRESET NAME";
        guide = "1 to 16 letters, digits, spaces, - _ .";
        initial = p ? p->name : "";
        max = uint32_t(mp::kPresetNameMax);
        break;
      case Ask::kNewPreset:
        header = "NEW PRESET";
        guide = "A name for this server, like HOME PC";
        max = uint32_t(mp::kPresetNameMax);
        break;
      case Ask::kRoomPassword:
        header = "ROOM PASSWORD";
        guide = "1 to 16 letters, digits, - _ .";
        max = uint32_t(mp::kPasswordMax);
        break;
      case Ask::kJoinPassword:
        header = "PASSWORD FOR " + g.join_host;
        guide = "The room's password";
        max = uint32_t(mp::kPasswordMax);
        break;
    }
  }
  char out[300] = {};
  const uint32_t r = H->text_input(H, header.c_str(), guide.c_str(), initial.c_str(), max, out, sizeof(out));
  bnx::Lock lock(g_mutex);
  g.keyboard_open = false;
  const std::string text = mp::TrimText(out);
  if (r == 2) {
    SetMessage("No keyboard here: edit mods/multiplayer/multiplayer.ini while the game is closed.", true);
    return;
  }
  if (r != 1) {  // cancelled: nothing changes
    if (what == Ask::kJoinPassword) {
      g.join_id = 0;
      SetMessage("Not joined: no password was entered.", false);
    } else if (what == Ask::kRoomPassword) {
      if (g.room_password.empty()) g.private_rooms = false;
      SetMessage(g.private_rooms ? "Cancelled: the password is unchanged." : "Cancelled: your rooms stay open.", false);
    } else {
      SetMessage(what == Ask::kName ? "Name unchanged." : "Nothing changed.", false);
    }
    return;
  }
  mp::Preset* p = g.settings.selected >= 0 && size_t(g.settings.selected) < g.settings.presets.size()
                      ? &g.settings.presets[size_t(g.settings.selected)]
                      : nullptr;
  switch (what) {
    case Ask::kName: {
      const mp::NameProblem problem = mp::CheckOnlineName(text);
      if (problem != mp::NameProblem::kNone) {
        SetMessage(std::string("NAME NOT CHANGED: ") + mp::OnlineNameProblemText(problem), true);
        return;
      }
      g.settings.online_name = text;
      SaveSettings();
      const bool online = g.phase == Phase::kOnline || g.phase == Phase::kHosting;
      SetMessage("Your online name is " + WireName() + "." +
                     (online ? " It takes effect after you disconnect and connect again." : ""),
                 false);
      return;
    }
    case Ask::kAddress: {
      if (!p) return;
      mp::Address parsed;
      const mp::AddressProblem problem = mp::ParseAddress(text, &parsed);
      if (problem != mp::AddressProblem::kNone) {
        SetMessage(std::string("ADDRESS NOT CHANGED: ") + mp::AddressProblemText(problem), true);
        return;
      }
      p->host = parsed.host;
      if (text.find(':') != std::string::npos) p->port = parsed.port;  // "host:port" sets both
      SaveSettings();
      SetMessage(mp::UpperText(p->name) + (g.settings.show_ip ? " is " + p->host + ", port " + std::to_string(p->port) + "."
                                                              : std::string(": address saved, port ") + std::to_string(p->port) + "."),
                 false);
      g.probes.clear();
      StartRefresh();
      return;
    }
    case Ask::kPort: {
      if (!p) return;
      uint16_t port = 0;
      if (!mp::ParsePort(text, &port)) {
        SetMessage("PORT NOT CHANGED: a port is a number from 1 to 65535 (empty: 31860).", true);
        return;
      }
      p->port = port;
      SaveSettings();
      SetMessage("Port " + std::to_string(port) + ": the server's directory. The lobby's port is the server's own answer.", false);
      return;
    }
    case Ask::kPresetName:
    case Ask::kNewPreset: {
      const bool fresh = what == Ask::kNewPreset;
      if (!fresh && !p) return;
      if (fresh && g.settings.presets.size() >= mp::kPresetsMax) {
        SetMessage("There are 16 presets already: remove one first.", true);
        return;
      }
      const mp::PresetProblem problem = mp::CheckPresetName(text, g.settings.presets, fresh ? -1 : g.settings.selected);
      if (problem != mp::PresetProblem::kNone) {
        SetMessage(std::string(fresh ? "PRESET NOT ADDED: " : "NAME NOT CHANGED: ") + mp::PresetProblemText(problem), true);
        return;
      }
      if (fresh) {
        g.settings.presets.push_back({text, "", mp::kDirectoryPort});
        g.settings.selected = int(g.settings.presets.size()) - 1;
        SaveSettings();
        SetMessage(mp::UpperText(text) + " added. Now its address.", false);
        g.probes.clear();
        Select(uint32_t(g.settings.presets.size()) + (g.settings.list_community ? 1u : 0u) + (g.settings.list_tally ? 1u : 0u));
        g.ask_next = int(Ask::kAddress);  // (the page opens it: one keyboard at a time)
      } else {
        p->name = text;
        SaveSettings();
        SetMessage("The preset is now " + mp::UpperText(text) + ".", false);
      }
      return;
    }
    case Ask::kRoomPassword:
      if (!mp::CheckPassword(text)) {
        if (g.room_password.empty()) g.private_rooms = false;
        SetMessage("PASSWORD NOT SET: use 1 to 16 letters, digits, - _ . (no spaces).", true);
        return;
      }
      g.room_password = text;
      g.private_rooms = true;
      SetMessage("Your rooms ask for the password on a burnout-nx server (Tally, a hosted game); Xerenge's community "
                 "server has no room passwords. Kept until the game closes.",
                 false);
      return;
    case Ask::kJoinPassword:
      if (!mp::CheckPassword(text)) {
        g.join_id = 0;
        SetMessage("Not joined: a password has 1 to 16 letters, digits, - _ .", true);
        return;
      }
      g.join_password = text;
      JoinPicked();
      return;
  }
}

bool AskText(Ask what) {
  // (g_mutex held)
  if (!BNX_HOST_HAS(H, text_input) || g_room_loop.load()) return false;
  g.keyboard_open = true;
  if (!H->task_run(H, &KeyboardTask, reinterpret_cast<void*>(uintptr_t(what)))) {
    g.keyboard_open = false;
    return false;
  }
  return true;
}

// ---- The pages (MP-B 0.3.1: the owner's four concepts replace the 0.3.0 page) -----------------------------------
//
//   kBrowser     "Online Play": the servers (COMMUNITY, TALLY, the player's own), the games found on this network,
//                the chosen one's details. Opens when the player picks ONLINE while offline.
//   kOnlineMenu  the online main menu: AVAILABLE GAMES, then the game's own items, each handed to the game.
//                Opens by itself over the game's online main menu once the login is done.
//   kRooms       "Available Games": the rooms the connected server lists.
//   kSettings    "Online Settings": which built-in servers are listed, the address privacy switch, the online name,
//                the rooms' password, the diagnostics, the game options.
//   kNotice, kDiag, kClips: steps of those (the mod notice before going online, the checks, the clip server).
//
// One server is connected at a time: the settings' ON / OFF only says whether a built-in server is listed.

bool Busy() { return g.phase == Phase::kBusy; }
bool Online() { return g.phase == Phase::kOnline || g.phase == Phase::kHosting; }

std::string RoomState(const mp::Room& r) {
  return r.racing ? "IN PROGRESS" : (r.capacity && r.players >= r.capacity) ? "FULL" : "IN LOBBY";
}
uint32_t RoomFlags(const mp::Room& r) {
  return r.racing ? BNX_ROW_BAD : (r.capacity && r.players >= r.capacity) ? BNX_ROW_WARN : BNX_ROW_GOOD;
}

// An address as the pages show it: hidden unless the player turned SHOW IP ADDRESSES on. A host NAME is not an IP
// address of a person, but a preset may hold one's home address, so every address follows the one switch.
std::string ShownAddress(const std::string& host, uint16_t port) {
  if (host.empty()) return "NOT SET";
  return g.settings.show_ip ? host + ":" + std::to_string(port) : std::string("HIDDEN");
}

// The clip server page's rows: COMMUNITY, TALLY, the player's own servers, LOCALHOST; then RECONNECT.
uint32_t ClipsRows() { return 3 + uint32_t(g.settings.presets.size()); }
int ClipsRow(uint32_t row) { return row == 0 ? -1 : row == 1 ? -2 : row + 1 == ClipsRows() ? -3 : int(row) - 2; }
std::string LocalWord() {
  switch (g_local_state.load()) {
    case kLocalRunning: return "RUNNING";
    case kLocalStarting: return "STARTING";
    case kLocalStopping: return "STOPPING";
    default: return "OFF";
  }
}

const Probe* ProbeOf(int choice) {
  for (const Probe& p : g.probes)
    if (p.choice == choice) return &p;
  return nullptr;
}

// The browser's rows, made anew at every view (the servers that are listed, the games found on this network).
void BuildBrowser() {
  g.brows.clear();
  g.brows.push_back({BKind::kHeadServers, 0, {}});
  if (g.settings.list_community) g.brows.push_back({BKind::kServer, -1, {}});
  if (g.settings.list_tally) g.brows.push_back({BKind::kServer, -2, {}});
  for (size_t i = 0; i < g.settings.presets.size(); ++i) g.brows.push_back({BKind::kServer, int(i), {}});
  g.brows.push_back({BKind::kAddServer, 0, {}});
  g.brows.push_back({BKind::kHeadLocal, 0, {}});
  bool any = false;
  for (const mp::Room& r : g.rooms)
    if (r.lan) {
      g.brows.push_back({BKind::kLocalRoom, 0, r});
      any = true;
    }
  if (!any) g.brows.push_back({BKind::kLocalNone, 0, {}});
  g.brows.push_back({BKind::kHost, 0, {}});
  g.brows.push_back({BKind::kSettings, 0, {}});
}
uint32_t BrowserRowOf(BKind kind, int choice = 0) {
  BuildBrowser();
  for (size_t i = 0; i < g.brows.size(); ++i)
    if (g.brows[i].kind == kind && (kind != BKind::kServer || g.brows[i].choice == choice)) return uint32_t(i);
  return 1;
}
void ShowBrowser(BKind kind = BKind::kServer, int choice = -3) {
  g.screen = Screen::kBrowser;
  if (choice == -3) choice = g.settings.selected;
  Select(BrowserRowOf(kind, choice));
}

const char* kMenuText[6] = {"AVAILABLE GAMES", "QUICK MATCH", "CUSTOM MATCH", "CREATE MATCH", "SCOREBOARDS", "OPTIONS"};
const char* kMenuHelp[6] = {"Browse open lobbies and games already underway.",
                            "Jump straight into a game against similarly matched opponents.",
                            "Search for a game with the settings you choose.",
                            "Host a game of your own on this server.",
                            "See how you rank against other drivers.",
                            "The game's online options."};

const char* const kStepName[kSteps] = {"CONSOLE", "NETWORK", "DIRECTORY", "LOBBY", "ROOMS", "RACE LINK"};
std::string DiagValue(const char* what) {  // (g_mutex held)
  for (const auto& [name, value] : g.diag)
    if (name == what) return value;
  return {};
}

enum SettingsRow : uint32_t {
  kSetHeadServers, kSetCommunity, kSetTally, kSetHeadPrivacy, kSetShowIp,
  kSetHeadIdentity, kSetName, kSetRooms, kSetDiag, kSetGameOptions, kSettingsRows
};
const char* const kSettingsHelp[kSettingsRows] = {
    "", "Lists the Community server in Online Play. You are connected to one server at a time.",
    "Lists the Tally server in Online Play. You are connected to one server at a time.", "",
    "Server and player addresses stay hidden on every online screen until you turn this on.", "",
    "The name other players see. The number after it is this console's own.",
    "Open rooms can be joined by anyone. With a password, players have to type it first.",
    "Checks each step from this console to a race, one after the other.",
    "Jukebox, mods, configuration, achievements and controls."};
const char kExampleAddress[] = "203.0.113.42 (AN EXAMPLE)";  // never a real address on the settings page

void PageView(void*, BnxPageView* out) {
  bnx::Lock lock(g_mutex);
  if (g.screen == Screen::kBrowser || g.screen == Screen::kOnlineMenu || g.screen == Screen::kRooms) {
    g.s_badge[0] = g.screen != Screen::kBrowser ? (g.phase == Phase::kHosting ? "THIS CONSOLE" : SelectedName())
                   : g.phase == Phase::kOnline ? "ONLINE" : g.phase == Phase::kHosting ? "HOSTING" : g.phase == Phase::kBusy ? "CONNECTING" : "OFFLINE";
    g.s_badge[1] = g.screen == Screen::kRooms ? std::to_string(g.rooms.size()) + (g.rooms.size() == 1 ? " GAME" : " GAMES") : WireName();
    g.s_badge[2] = g.screen == Screen::kBrowser ? "YOUR NAME" : g.screen == Screen::kRooms ? "ONLINE" : "CONNECTED";
    for (int k = 0; k < 3; ++k) out->badge[k] = g.s_badge[k].c_str();
  }
  out->layout = BNX_PAGE_LAYOUT_PANEL;
  out->back_event = 1;
  out->select_serial = g.select_serial;
  out->select_row = g.select_row;
  out->action = g.action;
  out->action_serial = g.action_serial;
  g.s_help = g.message;  // the last result or problem takes the help line's place
  if (g.ask_next >= 0 && !g.keyboard_open) {  // a keyboard that follows another (a new server's address)
    const int next = g.ask_next;
    g.ask_next = -1;
    AskText(Ask(next));
  }
  switch (g.screen) {
    case Screen::kNotice: {
      out->style = BNX_PAGE_STYLE_NOTICE;
      out->title = "ONLINE PLAY";
      out->subtitle = "[MOD NOTICE]";
      out->rows = uint32_t(g.mods.size()) + 4;
      out->row_action = "SELECT";
      if (g.s_help.empty())
        g.s_help = "Some mods may be incompatible with online play and could cause crashes or synchronization problems.";
      break;
    }
    case Screen::kOnlineMenu: {
      if (!g_active.load()) {  // the game left its online menus (or the login ended): nothing to show
        if (BNX_HOST_HAS(H, page_close)) H->page_close(H);
      } else if (g.auto_quick) {  // a room was picked before connecting: the game's quick match enters it
        g.auto_quick = false;
        HostDo(BNX_ACTION_GAME_MENU + 0);
        out->action = g.action;
        out->action_serial = g.action_serial;
      }
      out->style = BNX_PAGE_STYLE_MENU;
      out->credits = 1;
      out->title = "ONLINE";
      out->subtitle = "[MAIN MENU]";
      out->rows = 6;
      out->row_action = "SELECT";
      out->alt_button = "Y";
      out->alt_action = "SETTINGS";
      if (g.s_help.empty() && g.highlight < 6) g.s_help = kMenuHelp[g.highlight];
      break;
    }
    case Screen::kRooms: {
      // The list is asked for again by itself while the screen is up: a room that closed goes.
      if (!g.rooms_busy && !g.keyboard_open && H->time_ms(H) - g.rooms_time > 8000) StartRefresh();
      out->style = BNX_PAGE_STYLE_TABLE;
      out->credits = 1;
      out->title = "ONLINE";
      out->subtitle = "[AVAILABLE GAMES]";
      out->rows = g.rooms.empty() ? 3 : uint32_t(g.rooms.size()) + 1;  // REFRESH only under an empty list: Y does it too
      out->row_action = "JOIN";
      out->alt_button = "Y";
      out->alt_action = "REFRESH";
      if (g.s_help.empty())
        g.s_help = "Select a session to join its lobby. A game in progress can be joined once its race ends.";
      break;
    }
    case Screen::kSettings: {
      out->style = BNX_PAGE_STYLE_OPTIONS;
      out->credits = 1;
      out->title = "GAME OPTIONS";
      out->subtitle = "[ONLINE SETTINGS]";
      out->rows = kSettingsRows;
      out->row_action = g.highlight == kSetName ? "CHANGE NAME" : g.highlight == kSetRooms ? (g.private_rooms ? "CHANGE PASSWORD" : "SET PASSWORD") : g.highlight >= kSetDiag ? "SELECT" : "CHANGE";
      // 0.2.0 (owner's design): what the row does stands in the details, a result or a problem in its place.
      g.s_help = !g.message.empty() ? g.message : g.highlight < kSettingsRows ? kSettingsHelp[g.highlight] : "";
      if (g.highlight == kSetShowIp) {
        g.s_heading = g.settings.show_ip ? kExampleAddress : "HIDDEN";
        g.s_line[0] = std::string("ON: ") + kExampleAddress;
        g.s_line[1] = "OFF: HIDDEN";
        out->panel.show = 1;
        out->panel.source = "PREVIEW";
        out->panel.heading = g.s_heading.c_str();
        for (int k = 0; k < 2; ++k) out->panel.line[k] = g.s_line[k].c_str();
      }
      if (g.highlight == kSetRooms && g.private_rooms && !Busy() && !Online()) {
        out->alt_button = "Y";
        out->alt_action = "REMOVE PASSWORD";
      }
      break;
    }
    case Screen::kDiag: {
      const uint32_t step = std::min<uint32_t>(g.highlight, kSteps - 1);
      const auto found = [](const char* what) { return DiagValue(what).empty() ? std::string("not checked yet") : DiagValue(what); };
      out->style = BNX_PAGE_STYLE_ROUTE;
      out->title = "GAME OPTIONS";
      out->subtitle = "[NETWORK DIAGNOSTICS]";
      out->rows = kSteps;
      out->row_action = "RUN THE CHECKS";
      g.s_heading = kStepName[step];
      switch (step) {
        case kStepConsole:
          g.s_help = std::string(H->host_name ? H->host_name : "?") + " " + (H->host_version ? H->host_version : "?") + ", this mod " + kBuild + ", mode: " +
                     (g.phase == Phase::kHosting ? "hosting a room" : g.phase == Phase::kOnline ? "connected" : "offline") + ". Your rooms: " +
                     (g.private_rooms ? "with a password." : "open.");
          break;
        case kStepNetwork: g.s_help = g.net.link ? "This console is on a network." : std::string("No network: ") + g.net.error; break;
        case kStepDirectory:
          g.s_heading += ": PORT " + std::to_string(Online() ? g.server_port : SelectedPort());
          g.s_help = "The server's list of services: " + found("DIRECTORY") + ".";
          break;
        case kStepLobby: g.s_help = "The part of the server that puts players together: " + found("LOBBY") + "."; break;
        case kStepRooms: g.s_help = "Room list: " + found("ROOM LIST") + ". Last search: " + g.last_discovery + ". Last join: " + g.last_join + "."; break;
        default: g.s_help = "A server that answers is not yet a race link: only a game with another player tests that."; break;
      }
      g.s_line[0] = "SERVER: " + mp::UpperText(SelectedName());
      g.s_line[1] = "ADDRESS: " + ShownAddress(SelectedHost(), SelectedPort());
      g.s_line[2] = "PLAYING AS: " + WireName();
      for (int k = 0; k < 3; ++k) out->panel.line[k] = g.s_line[k].c_str();
      out->panel.heading = g.s_heading.c_str();
      out->panel.note = g.message.empty() ? nullptr : g.message.c_str();
      break;
    }
    case Screen::kClips: {
      const uint32_t n = ClipsRows();
      const bool local = g.highlight + 1 == n;
      out->style = BNX_PAGE_STYLE_CLIPS;
      out->title = "BURNOUT CLIPS";
      out->subtitle = "[CLIP SERVER]";
      out->rows = n + 1;
      out->row_action = g.highlight == n ? "RECONNECT" : "USE THIS";
      out->alt_button = "Y";
      out->alt_action = local && g_local_state.load() == kLocalRunning ? "STOP SERVER" : "REFRESH";
      if (local) {
        g.s_heading = mp::kLocalName;
        g.s_line[0] = "SERVER: " + LocalWord();
        g.s_line[1] = "ADDRESS: " + ShownAddress(g.local.host, g.local.port);
        g.s_line[2] = g_local_state.load() == kLocalRunning
                          ? "CLIPS STORED: " + std::to_string(mp::room::ClipsStored()) + " (" + std::to_string((mp::room::ClipBytes() + 0xFFFFF) >> 20) + " MB)"
                          : std::string("BURNOUT CLIPS: ") + (ClipsChoice() == -3 ? "IN USE" : "NOT IN USE");
        for (int k = 0; k < 3; ++k) out->panel.line[k] = g.s_line[k].c_str();
        if (g.s_help.empty())
          g.s_help = "Hosts the lobby and clips server inside the game itself. Players on your network can connect to this console.";
      } else if (g.highlight < n) {
        const int choice = ClipsRow(g.highlight);
        const mp::Preset& server = ServerAt(choice);
        const Probe* p = ProbeOf(choice);
        g.s_heading = choice == -2 ? "TALLY (FEATURED)" : mp::UpperText(server.name);
        g.s_line[0] = std::string("SERVER: ") + (server.host.empty() ? "NO ADDRESS" : !p || p->state == 0 ? "CHECKING" : p->state == 1 ? "ONLINE" : "NO ANSWER");
        g.s_line[1] = "ADDRESS: " + ShownAddress(server.host, server.port);
        g.s_line[2] = std::string("BURNOUT CLIPS: ") + (choice == ClipsChoice() ? "IN USE" : "NOT IN USE");
        for (int k = 0; k < 3; ++k) out->panel.line[k] = g.s_line[k].c_str();
      } else {
        g.s_heading = "RECONNECT";
      }
      out->panel.heading = g.s_heading.c_str();
      if (g.s_help.empty())
        g.s_help = g.highlight == n ? "Connects Burnout Clips again, for a server that dropped or did not answer."
                                    : "A new choice is used the next time you open BURNOUT CLIPS.";
      break;
    }
    case Screen::kBrowser: {
      BuildBrowser();
      out->style = BNX_PAGE_STYLE_BROWSER;
      out->credits = 1;
      out->title = "ONLINE PLAY";
      out->subtitle = "[SERVERS AND LOCAL GAMES]";
      out->rows = uint32_t(g.brows.size());
      const BRow* row = g.highlight < g.brows.size() ? &g.brows[g.highlight] : nullptr;
      const bool server = row && row->kind == BKind::kServer;
      out->row_action = server ? (Online() ? "CONTINUE" : "CONNECT") : row && row->kind == BKind::kLocalRoom ? "JOIN" : "SELECT";
      out->alt_button = "Y";
      out->alt_action = "REFRESH";
      if (server && row->choice >= 0 && !Busy() && !Online()) {
        out->shortcut_button = "X";
        out->shortcut_action = g.remove_armed ? "DELETE: X AGAIN" : "DELETE";
      }
      // DETAILS
      out->panel.show = 1;
      g.s_heading = "DETAILS";
      out->panel.heading = g.s_heading.c_str();
      for (std::string& s : g.s_line) s.clear();
      g.s_px[0].clear();
      g.s_px[1].clear();
      if (server) {
        const mp::Preset& s = ServerAt(row->choice);
        const Probe* p = ProbeOf(row->choice);
        const bool mine = Online() && g.server_label == mp::UpperText(s.name);
        g.s_source = row->choice == -2 ? std::string("Tally (Featured)") : row->choice == -1 ? std::string("Community") : s.name;
        g.s_line[0] = std::string("Status:  ") + (mine ? "Connected" : s.host.empty() ? "No address" : !p ? "Not checked" : p->state == 0 ? "Checking..." : p->state == 1 ? "Online" : "No answer");
        g.s_line[2] = "Rooms:  " + (p && p->state == 1 && p->rooms >= 0 ? std::to_string(p->rooms) : std::string("-"));
        g.s_line[1] = "Ping:  " + (p && p->state == 1 ? std::to_string(p->ping_ms) + " ms" : std::string("-"));
        g.s_px[0] = "Address:  " + ShownAddress(s.host, s.port);
        g.s_px[1] = "Playing as  " + WireName();
        if (g.s_help.empty())
          g.s_help = row->choice >= 0 ? "A: connect.  Right: edit its address.  Left: edit its port."
                     : row->choice == -2 ? "The Tally server: rooms, passwords and Burnout Clips. Its address: servers.ini."
                                         : "Xerenge's community server. Its address: servers.ini.";
        if (p && p->state == 2 && g.message.empty()) g.s_help = g.s_source + " did not answer: " + p->why + ".";
      } else if (row && row->kind == BKind::kLocalRoom) {
        const mp::Room& r = row->room;
        g.s_source = r.host + "'s game";
        g.s_line[0] = "Status:  " + std::string(r.racing ? "In a race" : "In lobby");
        g.s_line[1] = "Players:  " + std::to_string(r.players) + " / " + std::to_string(r.capacity);
        g.s_line[2] = std::string("Password:  ") + (r.locked ? "Yes" : "No");
        g.s_px[0] = "Address:  " + (g.settings.show_ip ? mp::DottedAddress(r.server) : std::string("HIDDEN"));
        g.s_px[1] = "Playing as  " + WireName();
        if (g.s_help.empty()) g.s_help = "A game hosted on this network. A: join its lobby.";
      } else {
        g.s_source = g.phase == Phase::kHosting ? "Hosting" : g.phase == Phase::kOnline ? "Connected" : Busy() ? "Busy" : "Offline";
        g.s_line[0] = "Playing as  " + WireName();
        g.s_line[1] = Online() ? "Server:  " + g.server_label : std::string("Not connected");
        g.s_line[2] = g.net.link ? std::string("Network:  OK") : std::string("Network:  none");
        if (g.s_help.empty() && row) {
          switch (row->kind) {
            case BKind::kAddServer: g.s_help = "Add a server of your own: a name, then its address (name or address, :port optional)."; break;
            case BKind::kHost: g.s_help = g.phase == Phase::kHosting ? "Close the game you are hosting on this network." : "Host a game on this network: players nearby find it under LOCAL GAMES."; break;
            case BKind::kRefresh: g.s_help = "Check the servers again and search this network for games."; break;
            case BKind::kSettings: g.s_help = "Online name, listed servers, address privacy, diagnostics, game options."; break;
            default: g.s_help = "Browse and join online servers, or host your own."; break;
          }
        }
      }
      if (Busy()) {
        g.s_line[0] = g.busy_text;
        g.s_help = g.busy_text + "  B: cancel.";
      }
      out->panel.source = g.s_source.c_str();
      for (int k = 0; k < 3; ++k) out->panel.line[k] = g.s_line[k].c_str();
      for (int k = 0; k < 2; ++k) out->panel_extra[k] = g.s_px[k].empty() ? nullptr : g.s_px[k].c_str();
      g.s_panel_note = g.message == g.s_help ? "" : g.message;  // once is enough
      if (g.s_panel_note.empty() && !g.net.link) g.s_panel_note = std::string("NO NETWORK: ") + g.net.error;
      out->panel.note = g.s_panel_note.empty() ? nullptr : g.s_panel_note.c_str();
      break;
    }
  }
  out->help = g.s_help.empty() ? nullptr : g.s_help.c_str();
}

void PageRow(void*, uint32_t index, BnxPageRow* out) {
  bnx::Lock lock(g_mutex);
  g.s_text.clear();
  g.s_tag.clear();
  g.s_value.clear();
  g.s_sub.clear();
  g.s_extra.clear();
  out->flags = 0;
  switch (g.screen) {
    case Screen::kNotice: {
      const uint32_t mods = uint32_t(g.mods.size());
      if (index == 0) {
        g.s_text = mods ? "MODS THAT ARE ON" : "NO MODS ARE ON";
        out->flags = BNX_ROW_HEADING;
      } else if (index <= mods) {
        const Mod& m = g.mods[index - 1];
        g.s_text = mp::UpperText(m.name);
        // What is known, from runs: this mod, and the Jukebox (music only; a Switch raced online with it on). No
        // mod is known to break online play yet; every other one is untested.
        g.s_value = m.id == "multiplayer" ? "THIS MOD" : m.id == "jukebox" ? "VERIFIED" : "UNTESTED";
        out->flags = BNX_ROW_INFO;
      } else if (index == mods + 1) {
        g.s_text = "To turn a mod off: MODS, then restart.";
        out->flags = BNX_ROW_INFO;
      } else {
        g.s_text = index == mods + 2 ? (g.want == Want::kHost ? "CONTINUE: HOST A GAME" : "CONTINUE: CONNECT") : "GO BACK";
        out->flags = BNX_ROW_CENTER;
      }
      break;
    }
    case Screen::kOnlineMenu:
      if (index < 6) g.s_text = kMenuText[index];
      break;
    case Screen::kRooms: {
      const uint32_t n = uint32_t(g.rooms.size());
      const uint32_t body = std::max<uint32_t>(n, 1);
      if (index == 0) {
        g.s_text = "SESSION / HOST";
        g.s_tag = "PLAYERS";
        g.s_value = "PING";
        g.s_extra = "STATUS";
        out->flags = BNX_ROW_HEADING;
      } else if (index <= body) {
        if (!n) {
          g.s_text = g.rooms_busy ? "SEARCHING..." : g.rooms_status.empty() ? "NO GAMES FOUND" : g.rooms_status;
          out->flags = BNX_ROW_INFO;
        } else {
          const mp::Room& r = g.rooms[index - 1];
          g.s_text = r.host + "'s game";
          g.s_sub = "Host: " + r.host + (r.lan ? "  (near the server)" : "") + (r.locked ? "  -  password" : "");
          g.s_tag = std::to_string(r.players) + " of " + std::to_string(r.capacity);
          // No ping per room: the protocol has none, and the server's own is in Online Play's DETAILS.
          g.s_extra = RoomState(r);
          out->flags = RoomFlags(r);
        }
      } else {
        g.s_text = "REFRESH";
        out->flags = BNX_ROW_CENTER | (g.rooms_busy ? BNX_ROW_DIM : 0);
      }
      break;
    }
    case Screen::kSettings: {
      const auto on_off = [](bool on) { return std::string(on ? "ON" : "OFF"); };
      switch (index) {
        case kSetHeadServers: g.s_text = "ONLINE SERVERS"; out->flags = BNX_ROW_HEADING; break;
        case kSetCommunity: g.s_text = "COMMUNITY SERVER"; g.s_value = on_off(g.settings.list_community); out->flags = BNX_ROW_SELECTOR; break;
        case kSetTally: g.s_text = "TALLY (FEATURED) SERVER"; g.s_value = on_off(g.settings.list_tally); out->flags = BNX_ROW_SELECTOR; break;
        case kSetHeadPrivacy: g.s_text = "PRIVACY"; out->flags = BNX_ROW_HEADING; break;
        case kSetShowIp: g.s_text = "SHOW IP ADDRESSES"; g.s_value = on_off(g.settings.show_ip); out->flags = BNX_ROW_SELECTOR; break;
        case kSetHeadIdentity: g.s_text = "IDENTITY AND ROOMS"; out->flags = BNX_ROW_HEADING; break;
        // MP-B 0.3.2 (owner): no < > on these two: A opens the keyboard. The tag is the installation's and is not
        // changed here (only a collision on a server changes it).
        case kSetName: g.s_text = "ONLINE NAME"; g.s_value = WireName(); break;
        case kSetRooms: g.s_text = "MY ROOMS"; g.s_value = g.private_rooms ? "PASSWORD SET" : "OPEN"; break;
        case kSetDiag: g.s_text = "NETWORK DIAGNOSTICS"; break;
        case kSetGameOptions: g.s_text = "GAME OPTIONS"; break;
        default: break;
      }
      break;
    }
    case Screen::kDiag: {
      if (index >= kSteps) break;
      g.s_text = kStepName[index];
      g.s_value = "WAITING";
      out->flags = BNX_ROW_BAD;
      const auto passed = [&](const std::string& word) { g.s_value = word, out->flags = BNX_ROW_GOOD; };
      const std::string found = DiagValue(index == kStepDirectory ? "DIRECTORY" : index == kStepLobby ? "LOBBY" : "ROOM LIST");
      if (index == kStepConsole) passed("READY");
      else if (index == kStepNetwork) g.net.link ? passed("CONNECTED") : void(g.s_value = "NO NETWORK");
      else if (g.diag_busy && index >= g.diag_step) {
        if (index == g.diag_step) g.s_value = "CHECKING", out->flags = BNX_ROW_WARN;
      } else if (index != kStepRace && !found.empty() && found != "NOT TRIED") {
        if (index == kStepDirectory && found.rfind("ANSWERED", 0) == 0) passed("ANSWERED");
        else if (index == kStepLobby && found.find("ACCEPTS") != std::string::npos) passed("ANSWERED");
        else if (index == kStepRooms && found.find("ROOM(S) LISTED") != std::string::npos) passed(found);
        else g.s_value = index == kStepRooms ? "NOT LISTED" : "NO ANSWER";
      }
      break;
    }
    case Screen::kClips: {
      const uint32_t n = ClipsRows();
      if (index + 1 == n) {
        g.s_text = mp::kLocalName;
        if (ClipsChoice() == -3) g.s_tag = "IN USE";
        const uint32_t state = g_local_state.load();
        g.s_value = LocalWord();
        out->flags = state == kLocalRunning ? BNX_ROW_GOOD : state == kLocalOff ? BNX_ROW_BAD : BNX_ROW_WARN;
      } else if (index < n) {
        const int choice = ClipsRow(index);
        const mp::Preset& server = ServerAt(choice);
        const Probe* p = ProbeOf(choice);
        g.s_text = choice == -2 ? "TALLY (FEATURED)" : mp::UpperText(server.name);
        if (choice == ClipsChoice()) g.s_tag = "IN USE";
        const bool pending = !server.host.empty() && (!p || p->state == 0);
        const bool online = p && p->state == 1;
        g.s_value = server.host.empty() ? "NO ADDRESS" : pending ? "CONNECTING" : online ? std::to_string(p->ping_ms) + " ms" : std::string("NO ANSWER");
        out->flags = pending ? BNX_ROW_WARN : online ? BNX_ROW_GOOD : BNX_ROW_BAD;
      } else {
        // MP-B 0.3.2 (owner): RECONNECT, for a clip server that dropped or failed.
        g.s_text = g.clips_busy ? "RECONNECTING... (B: CANCEL)" : "RECONNECT";
        out->flags = BNX_ROW_CENTER | BNX_ROW_BUTTON | (g.clips_busy ? BNX_ROW_DIM : 0);
      }
      break;
    }
    case Screen::kBrowser: {
      if (index >= g.brows.size()) break;
      const BRow& row = g.brows[index];
      switch (row.kind) {
        case BKind::kHeadServers:
          g.s_text = "ONLINE SERVERS";
          g.s_tag = "STATUS";
          g.s_value = "PING";
          out->flags = BNX_ROW_HEADING;
          break;
        case BKind::kServer: {
          const mp::Preset& s = ServerAt(row.choice);
          const Probe* p = ProbeOf(row.choice);
          g.s_text = row.choice == -2 ? std::string("Tally (Featured)") : row.choice == -1 ? std::string("Community") : s.name;
          if (Online() && g.server_label == mp::UpperText(s.name)) {
            g.s_tag = "Connected";
            out->flags = BNX_ROW_GOOD;
          } else if (s.host.empty()) {
            g.s_tag = "No address";
            out->flags = BNX_ROW_BAD;
          } else if (!p || p->state == 0) {
            g.s_tag = "Checking";
            out->flags = BNX_ROW_WARN;
          } else if (p->state == 1) {
            g.s_tag = "Online";
            out->flags = BNX_ROW_GOOD;
          } else {
            g.s_tag = "No answer";
            out->flags = BNX_ROW_BAD;
          }
          g.s_value = p && p->state == 1 ? std::to_string(p->ping_ms) + " ms" : std::string("-");
          break;
        }
        case BKind::kAddServer:
          g.s_text = "+ Add Server";
          g.s_tag = "-";
          g.s_value = "-";
          if (Busy() || Online()) out->flags = BNX_ROW_DIM;
          break;
        case BKind::kHeadLocal:
          g.s_text = "LOCAL GAMES";
          g.s_tag = "PLAYERS";
          g.s_value = "STATUS";
          out->flags = BNX_ROW_HEADING;
          break;
        case BKind::kLocalRoom:
          g.s_text = row.room.host + "'s game";
          g.s_tag = std::to_string(row.room.players) + "/" + std::to_string(row.room.capacity);
          g.s_value = row.room.racing ? "In race" : row.room.locked ? "Locked" : "Open";
          break;
        case BKind::kLocalNone:
          g.s_text = g.rooms_busy ? "Searching this network..." : "No games found on this network";
          out->flags = BNX_ROW_INFO;
          break;
        case BKind::kHost:
          g.s_text = g.phase == Phase::kHosting ? "Close my game" : "Host a game";
          g.s_value = g.phase == Phase::kHosting ? "Host" : "";
          if (Busy() || g.phase == Phase::kOnline) out->flags = BNX_ROW_DIM;
          break;
        case BKind::kRefresh:
          g.s_text = "Refresh";
          if (g.rooms_busy) out->flags = BNX_ROW_DIM;
          break;
        case BKind::kSettings:
          g.s_text = "Settings";
          break;
      }
      break;
    }
  }
  out->text = g.s_text.c_str();
  out->tag = g.s_tag.empty() ? nullptr : g.s_tag.c_str();
  out->value = g.s_value.empty() ? nullptr : g.s_value.c_str();
  out->sub = g.s_sub.empty() ? nullptr : g.s_sub.c_str();
  out->extra = g.s_extra.empty() ? nullptr : g.s_extra.c_str();
}

// MP-B 0.3.2: RECONNECT in the clip server chooser. Burnout Clips' connection has two parts: this plugin's (which
// server the game's Live calls are answered for, and where its Locker is) and the game's own login to that server's
// lobby and Locker. RECONNECT drops this plugin's part if it is Burnout Clips' (never an online game's: that is
// refused), asks the chosen clip server's directory again and, only when it answers, goes online to it again. The
// game's own part is made anew when BURNOUT CLIPS is opened from the main menu: the page says so.
void ClipsReconnectTask(void*) {
  std::string host, label, fields;
  uint16_t port = 0;
  {
    bnx::Lock lock(g_mutex);
    const mp::Preset& server = ServerAt(ClipsChoice());
    host = server.host;
    port = server.port;
    label = mp::UpperText(server.name);
    fields = IdentityFields(true);
  }
  std::string why;
  uint32_t address = 0;
  bool bnx_server = false;
  mp::Address parsed;
  if (host.empty()) why = "it has no address";
  else if (mp::ParseAddress(host, &parsed) != mp::AddressProblem::kNone) why = "its address is not valid";
  else if (!H->net_resolve(H, parsed.host.c_str(), &address) || !address) why = "its name could not be found";
  if (why.empty()) {
    const Answer a = AskDirectory(address, port, fields);
    if (!a.ok) why = a.why;
    bnx_server = a.bnx;
  }
  bnx::Lock lock(g_mutex);
  g.clips_busy = false;
  if (g.cancel) {
    g.cancel = false;
    g.last_connect = "BURNOUT CLIPS: RECONNECT CANCELLED";
    SetMessage("Reconnect cancelled. Burnout Clips is offline until you reconnect or open it again.", false);
  } else if (!why.empty()) {
    g.last_connect = "BURNOUT CLIPS: RECONNECT FAILED: " + why;
    SetMessage("Could not reconnect to " + label + ": " + why + ". Choose another clip server, or try RECONNECT again.", true);
  } else if (g.phase != Phase::kOffline) {
    SetMessage("Not reconnected: something else went online meanwhile.", true);
  } else {
    GoOnline(address, port, label, bnx_server);
    g_locker_port.store(uint32_t(port) + 2);
    g.phase = Phase::kOnline;
    g_clips_state.store(2);
    g.last_connect = "BURNOUT CLIPS: RECONNECTED";
    SetMessage("Connected to " + label + " as " + WireName() + ". Go back to the main menu and open BURNOUT CLIPS again: its lists "
               "load from this connection.", false);
  }
}
void StartClipsReconnect() {
  // (g_mutex held)
  if (g.clips_busy || Busy()) return;
  if (g.phase == Phase::kHosting || (g.phase == Phase::kOnline && !g_locker_port.load())) {
    SetMessage("You are in online play on " + g.server_label + ": leave it first. RECONNECT is for Burnout Clips' own connection.", true);
    return;
  }
  ReadNetwork();
  if (!g.net.link) {
    SetMessage(std::string("NO NETWORK: ") + g.net.error + ".", true);
    return;
  }
  if (ClipsChoice() == -3 && !StartLocal()) {
    SetMessage("LOCALHOST could not start: " + g.local_error + ".", true);
    return;
  }
  if (g.phase == Phase::kOnline) {  // Burnout Clips' connection: dropped first
    GoOffline();
    g.phase = Phase::kOffline;
  }
  g.cancel = false;
  g.clips_busy = true;
  SetMessage("Reconnecting to " + mp::UpperText(ServerAt(ClipsChoice()).name) + "...", false);
  if (!H->task_run(H, &ClipsReconnectTask, nullptr)) {
    g.clips_busy = false;
    SetMessage("The reconnect could not start (no task).", true);
  }
}

// Can online play start? Says why not.
bool ReadyToGo() {
  ReadNetwork();
  if (mp::CheckOnlineName(g.settings.online_name) != mp::NameProblem::kNone) {
    SetMessage("Choose an online name first: Settings > ONLINE NAME.", true);
    return false;
  }
  if (!g.net.link) {
    SetMessage(std::string("NO NETWORK: ") + g.net.error + ". Connect the console to a network in System Settings.", true);
    return false;
  }
  return true;
}

void Begin(Want want) {
  // (g_mutex held) the notice first, every time
  if (!ReadyToGo()) return;
  g.join_server = 0;
  g.join_id = 0;
  g.join_password.clear();
  if (g.private_rooms && g.room_password.empty()) g.private_rooms = false;
  ReadMods();
  g.want = want;
  g.screen = Screen::kNotice;
  Select(uint32_t(g.mods.size()) + 2);  // CONTINUE
}

void Continue() {
  // (g_mutex held) from the notice's CONTINUE
  ShowBrowser(g.want == Want::kHost ? BKind::kHost : BKind::kServer);
  if (g.want == Want::kHost) {
    StartRoom();
    return;
  }
  g.cancel = false;
  g.phase = Phase::kBusy;
  g.busy_text = "Connecting to " + (g.join_server ? g.join_host + "'s game" : SelectedName()) + "...";
  g.message.clear();
  if (!H->task_run(H, &ConnectTask, nullptr)) {
    g.phase = Phase::kOffline;
    SetMessage("The connection could not start (no task).", true);
  }
}

void NotStarted() {
  g.join_id = 0;
  g.join_server = 0;
  g.join_password.clear();
  g.auto_quick = false;
  ShowBrowser(g.want == Want::kHost ? BKind::kHost : BKind::kServer);
  SetMessage("Not started.", false);
}

// A room picked: in "Available Games" (online) or under LOCAL GAMES (offline).
void PickRoom(const mp::Room& r) {
  if (g.rooms_busy && Online()) return;
  if (r.racing) {
    SetMessage(r.host + "'s game is in a race. Wait for it to end, then refresh.", true);
    return;
  }
  if (r.capacity && r.players >= r.capacity) {
    SetMessage(r.host + "'s game is full.", true);
    return;
  }
  if (Online() && r.lan) {
    SetMessage("That game is on another console near the server. QUICK MATCH may find it; to pick it, leave the online "
               "menus and join it under LOCAL GAMES.",
               true);
    return;
  }
  if (g.phase == Phase::kHosting) {
    SetMessage("You are hosting: players join your game from their own LOCAL GAMES.", false);
    return;
  }
  if (!Online() && !ReadyToGo()) return;
  g.join_id = r.id;
  g.join_host = r.host;
  g.join_password.clear();
  g.join_server = Online() ? 0 : r.lan ? r.server : 0;
  if (!Online() && !r.lan && r.mods != g.mods_word)
    bnx::Log(BNX_LOG_WARN, "[multiplayer] the host's mods (%s) differ from this console's (%s)", r.mods.c_str(), g.mods_word.c_str());
  if (r.locked) {
    if (!AskText(Ask::kJoinPassword)) {
      g.join_id = 0;
      SetMessage("The game needs a password and no keyboard could open.", true);
    }
    return;
  }
  JoinPicked();
}

void LeaveSettings() {
  if (g.settings_close) {  // opened by the game's own button (Y in its online menus): back to the game
    g.settings_close = false;
    g.screen = Screen::kBrowser;
    if (BNX_HOST_HAS(H, page_close)) H->page_close(H);
  } else if (g.settings_from == Screen::kOnlineMenu) {
    g.screen = Screen::kOnlineMenu;
    Select(0);
  } else {
    ShowBrowser(BKind::kSettings);
  }
}

void BrowserEvent(uint32_t event, uint32_t index) {
  if (index >= g.brows.size()) return;
  const BRow row = g.brows[index];
  if (event == BNX_PAGE_ALT) {  // Y: refresh, from any row
    g.message.clear();
    StartRefresh();
    return;
  }
  const bool activate = event == BNX_PAGE_ACTIVATE;
  if (!(event == BNX_PAGE_SHORTCUT && row.kind == BKind::kServer)) g.remove_armed = false;
  switch (row.kind) {
    case BKind::kServer: {
      const mp::Preset server = ServerAt(row.choice);
      const std::string name = row.choice == -2 ? "TALLY" : mp::UpperText(server.name);
      if (Busy()) return;
      if (Online()) {
        if (!activate) return;
        if (g.server_label == mp::UpperText(server.name)) {
          if (BNX_HOST_HAS(H, page_close)) H->page_close(H);  // connected already: on to the game's login
        } else {
          SetMessage("You are connected to " + g.server_label + ". Leave the online menus (B) before choosing another server.", false);
        }
        return;
      }
      if (event == BNX_PAGE_SHORTCUT) {  // X: delete one of the player's own servers
        if (row.choice < 0) return;
        if (!g.remove_armed) {
          g.remove_armed = true;
          SetMessage("Press X again to delete " + name + ". Only this server goes; nothing else changes.", false);
          return;
        }
        g.remove_armed = false;
        g.settings.presets.erase(g.settings.presets.begin() + row.choice);
        if (g.settings.selected == row.choice) g.settings.selected = -1;
        else if (g.settings.selected > row.choice) --g.settings.selected;
        if (mp::UpperText(g.settings.clips) == name) g.settings.clips = "community";
        SaveSettings();
        g.probes.clear();
        SetMessage(name + " deleted.", false);
        Select(BrowserRowOf(BKind::kAddServer));
        StartRefresh();
        return;
      }
      if (event == BNX_PAGE_LEFT || event == BNX_PAGE_RIGHT) {
        if (row.choice < 0) {
          SetMessage(name + " is built in: its address and port are in mods/multiplayer/servers.ini.", false);
          return;
        }
        g.settings.selected = row.choice;
        SaveSettings();
        if (!AskText(event == BNX_PAGE_RIGHT ? Ask::kAddress : Ask::kPort)) SetMessage("The keyboard could not open.", true);
        return;
      }
      if (!activate) return;
      g.settings.selected = row.choice;
      SaveSettings();
      if (server.host.empty()) {
        if (row.choice >= 0) {
          if (!AskText(Ask::kAddress)) SetMessage("The keyboard could not open: set the address in mods/multiplayer/multiplayer.ini.", true);
        } else {
          SetMessage(name + " has no address yet: set it in mods/multiplayer/servers.ini (" +
                         (row.choice == -2 ? "tally" : "community") + " = address | port).",
                     true);
        }
        return;
      }
      Begin(Want::kConnect);
      return;
    }
    case BKind::kAddServer:
      if (!activate || Busy() || Online()) return;
      if (g.settings.presets.size() >= mp::kPresetsMax) {
        SetMessage("There are 16 servers of your own already: delete one first (X).", true);
        return;
      }
      if (!AskText(Ask::kNewPreset)) SetMessage("The keyboard could not open: add \"preset = NAME | address | port\" to multiplayer.ini.", true);
      return;
    case BKind::kLocalRoom:
      if (activate) PickRoom(row.room);
      return;
    case BKind::kHost:
      if (!activate) return;
      if (g.phase == Phase::kHosting) StopOnline();
      else if (g.phase == Phase::kOffline) Begin(Want::kHost);
      return;
    case BKind::kRefresh:
      if (!activate) return;
      g.message.clear();
      StartRefresh();
      return;
    case BKind::kSettings:
      if (!activate) return;
      g.settings_from = Screen::kBrowser;
      g.settings_close = false;
      g.screen = Screen::kSettings;
      g.message.clear();
      Select(kSetCommunity);
      return;
    default:
      return;
  }
}

void SettingsEvent(uint32_t event, uint32_t index) {
  const bool activate = event == BNX_PAGE_ACTIVATE;
  if (event == BNX_PAGE_ALT) {  // Y on MY ROOMS: the password is removed
    if (index == kSetRooms && g.private_rooms && !Busy() && !Online()) {
      g.private_rooms = false;
      g.room_password.clear();
      SetMessage("Password removed: your rooms are open to anyone on the server or this network.", false);
    }
    return;
  }
  const bool change = activate || event == BNX_PAGE_LEFT || event == BNX_PAGE_RIGHT;
  if (!change) return;
  if (!activate && (index == kSetName || index == kSetRooms)) return;  // A only (MP-B 0.3.2)
  switch (index) {
    case kSetCommunity:
      g.settings.list_community = !g.settings.list_community;
      SaveSettings();
      SetMessage(g.settings.list_community ? "COMMUNITY is listed in Online Play." : "COMMUNITY is no longer listed. Burnout Clips' server is chosen on its own screen (X).", false);
      break;
    case kSetTally:
      g.settings.list_tally = !g.settings.list_tally;
      SaveSettings();
      SetMessage(g.settings.list_tally ? "TALLY is listed in Online Play." : "TALLY is no longer listed.", false);
      break;
    case kSetShowIp:
      g.settings.show_ip = !g.settings.show_ip;
      SaveSettings();
      SetMessage(g.settings.show_ip ? "Addresses are shown on these pages. Mind who can see your screen." : "Addresses are hidden.", false);
      break;
    case kSetName:
      if (Busy()) break;
      if (g.phase == Phase::kHosting) {
        SetMessage("Close your game to change the name.", false);
        break;
      }
      if (!AskText(Ask::kName)) SetMessage("The keyboard could not open: set online_name in mods/multiplayer/multiplayer.ini.", true);
      break;
    case kSetRooms:
      if (Busy() || Online()) {
        SetMessage("This can change once you have left the online menus.", false);
        break;
      }
      // A: set a password, or change the one that is set (cancelling keeps what was there). Y removes it.
      if (!AskText(Ask::kRoomPassword)) SetMessage("The keyboard could not open.", true);
      break;
    case kSetDiag:
      if (!activate || Busy()) break;
      g.screen = Screen::kDiag;
      g.message.clear();
      Select(kStepConsole);
      break;
    case kSetGameOptions:
      if (activate) HostDo(BNX_ACTION_OPTIONS);  // MP-B 0.3.2: the whole OPTIONS menu, not CONFIGURATION alone
      break;
    default:
      break;
  }
}

void PageEvent(void*, uint32_t event, uint32_t index) {
  bnx::Lock lock(g_mutex);
  if (event == BNX_PAGE_HIGHLIGHT) {
    if (g.highlight != index) {
      g.remove_armed = false;
      if (!g.message_bad || g.screen != Screen::kBrowser) g.message.clear();  // a result is read, then the help is back
    }
    g.highlight = index;
    return;
  }
  if (event == BNX_PAGE_OPENED) {
    ReadNetwork();
    ReadMods();
    g.remove_armed = false;
    const uint32_t mode = g_page_mode.exchange(0);
    if (mode == 1) {  // X on the Burnout Clips screens
      g.screen = Screen::kClips;
      g.message.clear();
      const int c = ClipsChoice();
      Select(c == -1 ? 0 : c == -2 ? 1 : c == -3 ? ClipsRows() - 1 : uint32_t(c) + 2);
      StartRefresh();  // asks the servers: the wheels show who answers
      return;
    }
    if (mode == 2) {  // the game's online main menu is up
      g_login_ended.store(0);
      g.screen = Screen::kOnlineMenu;
      if (g.message_bad) g.message.clear();
      Select(g.menu_row < 6 ? g.menu_row : 0);  // MP-B 0.3.2: the row the player left it on
      return;
    }
    if (mode == 3) {  // the game's own button (Y in its online menus), or back from CONFIGURATION
      if (g.screen != Screen::kSettings) {
        g.settings_close = true;
        g.message.clear();
      }
      g.screen = Screen::kSettings;
      Select(g.settings_close ? uint32_t(kSetCommunity) : uint32_t(kSetGameOptions));
      return;
    }
    if (g.phase == Phase::kOffline && g.message_bad) g.message.clear();
    if (const uint32_t ended = g_login_ended.exchange(0); ended && g.phase == Phase::kOnline) {
      const std::string server = g.server_label;
      GoOffline();
      g.phase = Phase::kOffline;
      if (ended == 1)
        SetMessage("The game could not log in to " + server + ": no answer from its lobby. Check that the server is running and "
                   "its port (Left on its row), or run Settings > NETWORK DIAGNOSTICS.", true);
      else if (ended == 3)
        SetMessage("The game asked this controller to sign in. Connect again, or start the game from controller 1.", true);
      else
        SetMessage("You left " + server + ".", false);
    }
    ShowBrowser(g.phase == Phase::kHosting ? BKind::kHost : BKind::kServer);
    StartRefresh();
    return;
  }
  if (event == BNX_PAGE_CLOSED) {
    if (Busy()) g.cancel = true;
    if (g.screen != Screen::kSettings) g.screen = Screen::kBrowser;  // (CONFIGURATION comes back to the settings)
    return;
  }
  if (event == BNX_PAGE_BACK) {
    if (g.keyboard_open) return;
    switch (g.screen) {
      case Screen::kNotice: NotStarted(); break;
      case Screen::kOnlineMenu: HostDo(BNX_ACTION_GAME_BACK); break;  // the game's own Back: leaving its online menus
      case Screen::kRooms:
        g.screen = Screen::kOnlineMenu;
        g.message.clear();
        Select(0);
        break;
      case Screen::kSettings: LeaveSettings(); break;
      case Screen::kDiag:
        g.screen = Screen::kSettings;
        Select(kSetDiag);
        break;
      case Screen::kClips:
        if (g.clips_busy) {  // B while RECONNECT asks the server: it is cancelled, the screen stays
          g.cancel = true;
          SetMessage("Cancelling...", false);
          break;
        }
        g.screen = Screen::kBrowser;
        if (BNX_HOST_HAS(H, page_close)) H->page_close(H);
        break;
      case Screen::kBrowser:
        if (Busy()) {
          g.cancel = true;
          g.busy_text = "Cancelling...";
        } else if (BNX_HOST_HAS(H, page_close)) {
          H->page_close(H);
        }
        break;
    }
    return;
  }
  if (g.keyboard_open) return;
  switch (g.screen) {
    case Screen::kNotice: {
      if (event != BNX_PAGE_ACTIVATE) return;
      const uint32_t mods = uint32_t(g.mods.size());
      if (index == mods + 2) Continue();
      else if (index == mods + 3) NotStarted();
      return;
    }
    case Screen::kOnlineMenu:
      if (event == BNX_PAGE_ALT) {
        g.settings_from = Screen::kOnlineMenu;
        g.settings_close = false;
        g.screen = Screen::kSettings;
        g.message.clear();
        Select(kSetCommunity);
        return;
      }
      if (event != BNX_PAGE_ACTIVATE || index >= 6) return;
      g.menu_row = index;
      if (index == 0) {
        g.screen = Screen::kRooms;
        g.message.clear();
        g.rooms.clear();
        Select(1);
        StartRefresh();
      } else if (index == 5) {
        // MP-B 0.3.2 (owner): OPTIONS is the port's whole OPTIONS menu, with the game's own online options and its
        // INFORMATION in it.
        HostDo(BNX_ACTION_OPTIONS + 1);
      } else {
        HostDo(BNX_ACTION_GAME_MENU + (index - 1));
      }
      return;
    case Screen::kRooms: {
      const uint32_t body = std::max<uint32_t>(uint32_t(g.rooms.size()), 1);
      if (event == BNX_PAGE_ALT || (event == BNX_PAGE_ACTIVATE && index == body + 1)) {
        g.message.clear();
        StartRefresh();
      } else if (event == BNX_PAGE_ACTIVATE && index >= 1 && index - 1 < g.rooms.size()) {
        PickRoom(g.rooms[index - 1]);
      }
      return;
    }
    case Screen::kSettings:
      SettingsEvent(event, index);
      return;
    case Screen::kDiag: {
      if (event == BNX_PAGE_LEFT || event == BNX_PAGE_RIGHT) Select((index + (event == BNX_PAGE_LEFT ? kSteps - 1 : 1)) % kSteps);
      if (event != BNX_PAGE_ACTIVATE || g.diag_busy) return;
      g.diag_busy = true;
      g.diag_step = kStepNetwork;
      g.diag.clear();
      g.cancel = false;
      g.message.clear();
      if (!StartJob(Job::kDiag)) {
        g.diag_busy = false;
        SetMessage("The checks could not start (no task).", true);
      }
      return;
    }
    case Screen::kClips: {
      const uint32_t n = ClipsRows();
      if (event == BNX_PAGE_ALT) {
        if (index + 1 == n && g_local_state.load() == kLocalRunning && !g.clips_busy) StopLocal();
        else StartRefresh();
      }
      if (event != BNX_PAGE_ACTIVATE) return;
      if (g.clips_busy) return;
      if (index >= n) {
        StartClipsReconnect();
        return;
      }
      const int choice = ClipsRow(index);
      if (choice == -3) {
        ReadNetwork();
        if (!StartLocal()) {
          SetMessage("LOCALHOST could not start: " + g.local_error + ".", true);
          return;
        }
      }
      const mp::Preset& server = ServerAt(choice);
      if (server.host.empty()) {
        SetMessage(mp::UpperText(server.name) + " has no address: set it in " +
                       (choice < 0 ? std::string("mods/multiplayer/servers.ini") : std::string("Online Play (Right on its row)")) + ".",
                   true);
        return;
      }
      g.settings.clips = choice == -1 ? std::string("community") : choice == -2 ? std::string("tally") : choice == -3 ? std::string("localhost") : server.name;
      SaveSettings();
      SetMessage("Burnout Clips will use " + mp::UpperText(server.name) +
                     (Online() ? ". Go back and open BURNOUT CLIPS again to switch." : "."),
                 false);
      return;
    }
    case Screen::kBrowser:
      if (event == BNX_PAGE_ACTIVATE || event == BNX_PAGE_LEFT || event == BNX_PAGE_RIGHT || event == BNX_PAGE_ALT ||
          event == BNX_PAGE_SHORTCUT)
        BrowserEvent(event, index);
      return;
  }
}

const BnxPage kPage = {uint32_t(sizeof(BnxPage)), "multiplayer", "ONLINE", "[ONLINE PLAY]", nullptr, &PageView,
                       &PageRow, &PageEvent};

int32_t Init(const BnxHost* host) {
  H = host;
  if (!BNX_HOST_HAS(host, page_close) || !BNX_HOST_HAS(host, stopping)) {
    bnx::Log(BNX_LOG_ERROR, "[multiplayer] this game has no network interface for plugins (needs burnout-nx MP-B 0.1.0)");
    return 1;
  }
  g_mutex.Create();
  void* data = nullptr;
  size_t size = 0;
  std::string data_copy;
  if (host->file_read(host, kSettingsFile, &data, &size)) {
    data_copy.assign(static_cast<const char*>(data), size);
    g.settings = mp::ParseSettings(data_copy);
    host->free(host, data);
  }
  // The installation's number and its first tag, made once.
  bool made = false;
  if (!g.settings.install_id) {
    uint64_t id = host->random(host) ^ (host->time_ms(host) * 0x9E3779B97F4A7C15ull);
    g.settings.install_id = id ? id : 1;
    made = true;
  }
  // MP-B 0.3.2: the tag is three digits, the installation's own (made from its random number, so no two
  // installations are given one at build time). A file with a four-digit tag is copied aside before it is rewritten.
  if (g.settings.tag_migrated) {
    if (data_copy.empty() || !host->file_write(host, "multiplayer.ini.bak-4digit-tag", data_copy.data(), data_copy.size()))
      bnx::Log(BNX_LOG_WARN, "[multiplayer] the copy of multiplayer.ini with the four-digit tag could not be written");
    made = true;
  }
  if (g.settings.tag < 0) {
    g.settings.tag = int(mp::TagFromId(g.settings.install_id));
    made = true;
  }
  if (g.settings.tag_migrated)
    bnx::Log(BNX_LOG_INFO, "[multiplayer] the online tag is three digits now: #%s (the old file is multiplayer.ini.bak-4digit-tag)",
             mp::TagText(uint32_t(g.settings.tag)).c_str());
  if (made) SaveSettings();
  // MP-B 0.3.0: servers.ini (COMMUNITY and TALLY), written with the defaults when it is not there.
  if (host->file_read(host, kServersFile, &data, &size)) {
    g.servers = mp::ParseServers(std::string(static_cast<const char*>(data), size));
    host->free(host, data);
  } else {
    const std::string text = mp::FormatServers(g.servers);
    if (!host->file_write(host, kServersFile, text.data(), text.size()))
      bnx::Log(BNX_LOG_WARN, "[multiplayer] %s not written", kServersFile);
  }
  if (!host->page_register(host, &kPage)) {
    bnx::Log(BNX_LOG_ERROR, "[multiplayer] the page could not be registered");
    return 1;
  }
  if (!host->online_set(host, &kOnline)) {
    bnx::Log(BNX_LOG_ERROR, "[multiplayer] another plugin already answers for Xbox Live");
    return 1;
  }
  bnx::Log(BNX_LOG_INFO, "[multiplayer] %s ready (offline until CONNECT or HOST); online name %s, server %s", kBuild,
           WireName().c_str(), SelectedName().c_str());
  (void)kVersion;
  return 0;
}

void Shutdown() {
  g_active.store(0);
  g_room_loop.store(false);
  if (g_local_state.load() == kLocalOff) mp::room::Stop();  // (its own thread closes it otherwise)
}

}  // namespace

BNX_PLUGIN_DEFINE("multiplayer", "Multiplayer (MP-B)", "0.3.3", Init, Shutdown)
