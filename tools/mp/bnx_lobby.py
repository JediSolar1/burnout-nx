#!/usr/bin/env python3
"""burnout-nx MP-B 0.2.0 (2026-12-07): burnout-nx's additions to Xerenge's lobby server (ealobby, GPL-3.0-or-later).

    python tools/mp/bnx_lobby.py <Xerenge checkout> <output folder>

writes a copy of Xerenge's standalone server source (rexglue/src/ealobby and tools/ealobby/main.cpp) with the
additions below, for tools/mp/build_ealobby.bat and the Docker files. tools/mp/port_ealobby.py applies the same
additions to the copy that runs inside the multiplayer plugin (a room on a console).

Nothing of the game's own protocol changes: a game that does not know the additions (Xerenge, MP-B 0.1.0) is served
as before. The additions are questions the multiplayer plugin asks on the directory port, beside the game's own
connection, in the same message format ('@dir' with PROD=burnout-nx...):

  NAME, IDENT   "this installation (IDENT, a number, never an address) wants to play as NAME". The lobby tells
                players apart by name only (a player's id in a game is a hash of the name), so two players under
                one name cannot share a game. The answer has INUSE=1 when another installation is logged in under
                that name or asked for it in the last 45 seconds, with FREETAG, the next free tag (four digits; three for a name that has three).
  SPAS          the password of the rooms NAME creates (empty: open). Kept in memory only, never logged.
  JPAS          the password NAME gives when it joins a room.
  JOIN          the room (its number) NAME wants: its next quick match goes there.
  MODS          a word for the mods that change the game on NAME's installation (a hash; empty: none).
  LIST=1        every room the server knows: G<n> = number;host;players;room for;state;lock;source;PARAMS;MODS
  CHECK         a room's number: PASSOK=1/0, whether JPAS fits it.

A room with a password refuses a join (gjoi, gqwk) from a player who did not give it. That is a check on the
server, not encryption: the lobby's messages are plain text on the network, as EA's protocol is.

Every change is a text replacement that must match exactly once.
"""
import os
import sys

STATE = r'''
// ---- burnout-nx MP-B 0.2.0 (tools/mp/bnx_lobby.py): names, room passwords and the room list ----------------------
namespace {

struct BnxClaim {
  std::string ident;  // the installation that asked for the name last
  std::chrono::steady_clock::time_point when;
  std::string mods;   // a word for the mods that change the game on that installation (MODS), "" for none
};
std::map<std::string, BnxClaim> g_bnx_claims;        // online name -> who asked for it
std::map<std::string, std::string> g_bnx_room_pass;  // host's name -> the password of its rooms
std::map<std::string, std::string> g_bnx_join_pass;  // player's name -> the password it gives
std::map<std::string, uint32_t> g_bnx_join_want;     // player's name -> the room its next quick match takes

// A message's text with the passwords' values taken out, for the log.
std::string BnxMasked(std::string body) {
  for (const char* key : {"SPAS=", "JPAS="}) {
    size_t at = 0;
    while ((at = body.find(key, at)) != std::string::npos) {
      if (at != 0 && body[at - 1] != '\n' && body[at - 1] != '|') {
        at += 5;
        continue;
      }
      size_t end = body.find_first_of(std::string("\n|\0", 3), at + 5);
      if (end == std::string::npos) {
        end = body.size();
      }
      body.replace(at + 5, end - (at + 5), end > at + 5 ? "(hidden)" : "");
      at += 5;
    }
  }
  return body;
}

// May `player` enter the rooms of `host`? Yes when they have no password or the player gave it.
bool BnxPassFits(const std::string& host, const std::string& player) {
  const auto pass = g_bnx_room_pass.find(host);
  if (pass == g_bnx_room_pass.end() || pass->second.empty() || host == player) {
    return true;
  }
  const auto given = g_bnx_join_pass.find(player);
  return given != g_bnx_join_pass.end() && given->second == pass->second;
}

uint32_t BnxNumber(const std::string& text) {
  uint32_t v = 0;
  for (char c : text) {
    if (c < '0' || c > '9') {
      break;
    }
    v = v * 10 + static_cast<uint32_t>(c - '0');
  }
  return v;
}

std::string BnxListSafe(std::string text) {
  for (char& c : text) {
    if (c == ';' || c == '|' || c == '\n' || c == '\r') {
      c = '_';
    }
  }
  return text;
}

}  // namespace

'''

DIRECTORY = r'''  if (message.command == "@dir") {
    Fields reply;
    // burnout-nx MP-B 0.2.0: the multiplayer plugin's questions (tools/mp/bnx_lobby.py).
    {
      const Fields asked = ParseFields(message.body);
      const auto ask = [&](const char* key) {
        const auto it = asked.find(key);
        return it != asked.end() ? it->second : std::string();
      };
      if (ask("PROD").rfind("burnout-nx", 0) == 0) {
        reply["BNX"] = "2";
        const std::string name = ask("NAME"), ident = ask("IDENT");
        const auto now = std::chrono::steady_clock::now();
        const auto taken = [&](const std::string& n) {
          bool live = false;
          for (const auto& [fd, other] : connections_) {
            live = live || (other->role == Role::kLobby && other->user == n);
          }
          const auto claim = g_bnx_claims.find(n);
          if (claim == g_bnx_claims.end()) {
            return live;  // someone logged in under it without asking (an older build)
          }
          return claim->second.ident != ident && (live || now - claim->second.when < std::chrono::seconds(45));
        };
        bool owner = false;
        if (!name.empty() && !ident.empty()) {
          if (taken(name)) {
            reply["INUSE"] = "1";
            const size_t hash = name.rfind('#');
            const size_t width = hash == std::string::npos ? 0 : name.size() - hash - 1;
            if (width == 3 || width == 4) {
              const uint32_t count = width == 4 ? 10000 : 1000;
              const std::string base = name.substr(0, hash + 1);
              uint32_t tag = BnxNumber(name.substr(hash + 1));
              for (uint32_t tries = 0; tries + 1 < count; ++tries) {
                tag = (tag + 1) % count;
                const std::string digits = std::to_string(tag);
                const std::string next = base + std::string(width - digits.size(), '0') + digits;
                if (!taken(next)) {
                  reply["FREETAG"] = next.substr(hash + 1);
                  break;
                }
              }
            }
            Log("directory: the name " + Printable(name) + " is in use by another installation");
          } else {
            g_bnx_claims[name] = BnxClaim{ident, now, ask("MODS")};
            owner = true;
          }
        }
        if (owner && asked.count("SPAS") != 0) {
          if (ask("SPAS").empty()) {
            g_bnx_room_pass.erase(name);
          } else {
            g_bnx_room_pass[name] = ask("SPAS");
          }
        }
        if (owner && asked.count("JPAS") != 0) {
          if (ask("JPAS").empty()) {
            g_bnx_join_pass.erase(name);
          } else {
            g_bnx_join_pass[name] = ask("JPAS");
          }
        }
        if (owner && asked.count("JOIN") != 0) {
          if (BnxNumber(ask("JOIN")) == 0) {
            g_bnx_join_want.erase(name);
          } else {
            g_bnx_join_want[name] = BnxNumber(ask("JOIN"));
          }
        }
        if (!ask("CHECK").empty()) {
          const auto it = games_.find(BnxNumber(ask("CHECK")));
          reply["FOUND"] = it != games_.end() ? "1" : "0";
          reply["PASSOK"] = it != games_.end() && BnxPassFits(it->second.host, name) ? "1" : "0";
        }
        if (ask("LIST") == "1") {
          size_t n = 0;
          const auto has_pass = [&](const std::string& host) {
            const auto pass = g_bnx_room_pass.find(host);
            return pass != g_bnx_room_pass.end() && !pass->second.empty();
          };
          for (const auto& [id, game] : games_) {
            const bool racing = (BnxNumber(game.sysflags) & 0x1000) != 0;
            reply["G" + std::to_string(n++)] =
                std::to_string(id) + ";" + BnxListSafe(game.host) + ";" + std::to_string(game.players.size()) + ";" +
                BnxListSafe(game.maxsize) + ";" + (racing ? "racing" : "open") + ";" + (has_pass(game.host) ? "1" : "0") +
                ";here;" + BnxListSafe(game.params) + ";" +
                (g_bnx_claims.count(game.host) != 0 ? BnxListSafe(g_bnx_claims[game.host].mods) : std::string());
          }
          for (const auto& [id, remote] : remote_games_) {
            if (now - remote.seen > kRemoteGameLifetime) {
              continue;
            }
            const auto field_of = [&](const char* key) {
              const auto it = remote.record.find(key);
              return it != remote.record.end() ? it->second : std::string();
            };
            const bool racing = (BnxNumber(field_of("SYSFLAGS")) & 0x1000) != 0;
            reply["G" + std::to_string(n++)] =
                std::to_string(id) + ";" + BnxListSafe(field_of("HOST")) + ";" + BnxListSafe(field_of("COUNT")) + ";" +
                BnxListSafe(field_of("MAXSIZE")) + ";" + (racing ? "racing" : "open") + ";0;lan;" +
                BnxListSafe(field_of("PARAMS")) + ";";
          }
          reply["GAMES"] = std::to_string(n);
        }
      }
    }
'''


def replace(text, old, new, what):
    n = text.count(old)
    if n != 1:
        sys.exit(f"bnx_lobby: {what}: found {n} times, expected 1")
    return text.replace(old, new)


SILENT = r'''
// ---- burnout-nx MP-B 0.2.0 (tools/mp/bnx_lobby.py): a player whose connection died without closing ---------------
// (Wi-Fi lost, the console asleep or switched off.) The server pings every lobby connection each 20 s and the game
// answers; Xerenge never looked at the answer, so such a player stayed in the room until TCP gave up, which takes
// minutes. A logged-in lobby connection heard nothing from for this long is closed: the player leaves the room and
// the others are told, exactly as when the game closes the connection itself.
namespace {
constexpr int kBnxSilentSeconds = 75;
std::map<long long, std::chrono::steady_clock::time_point> g_bnx_heard;
}  // namespace

'''


HEARD_ACCEPT = "    g_bnx_heard[static_cast<long long>(fd)] = std::chrono::steady_clock::now();"
HEARD_RECEIVE = "      g_bnx_heard[static_cast<long long>(connection.fd)] = std::chrono::steady_clock::now();"
PING = '        Send(*connection, Encode("~png", Fields{{"REF", std::to_string(next_ping_++)}}));'
DROP = r"""
      if (connection->role == Role::kLobby && connection->id != 0 && connection->fd >= 0) {
        const auto heard = g_bnx_heard.try_emplace(static_cast<long long>(fd), now).first;
        if (now - heard->second >= std::chrono::seconds(kBnxSilentSeconds)) {
          Log("lobby: " + connection->peer + " (" + Printable(connection->user) + ") silent for " +
              std::to_string(kBnxSilentSeconds) + " s: the connection is lost, dropped");
          heard->second = now;
          shutdown(ToNative(connection->fd),
#ifdef _WIN32
                   SD_BOTH
#else
                   SHUT_RDWR
#endif
          );
        }
      }
"""
NL = chr(10)


def apply(c):
    """Xerenge's server.cpp with burnout-nx's additions."""
    c = replace(c, "void Server::Run() {" + NL, SILENT.lstrip(NL) + "void Server::Run() {" + NL, "Run")
    old = "    connections_[fd] = std::move(connection);" + NL + "  }" + NL + "}" + NL
    c = replace(c, old, HEARD_ACCEPT + NL + old, "Accept")
    old = "      connection.in.insert(connection.in.end(), chunk, chunk + received);" + NL
    c = replace(c, old + "      continue;" + NL, old + HEARD_RECEIVE + NL + "      continue;" + NL, "Receive")
    old = PING + NL + "      }" + NL
    c = replace(c, old, old + DROP.lstrip(NL), "the keepalive")
    c = replace(c, "void Server::Handle(Connection& connection, const Message& message) {\n",
                STATE.lstrip("\n") + "void Server::Handle(Connection& connection, const Message& message) {\n",
                "Handle")
    c = replace(c, '      "] " + Printable(message.body));\n', '      "] " + Printable(BnxMasked(message.body)));\n',
                "the incoming message's log line")
    c = replace(c, '  if (message.command == "@dir") {\n    Fields reply;\n', DIRECTORY, "the directory's answer")
    c = replace(c,
                "    if (locked(*game) && connection.game != game->id) {\n"
                '      Log("lobby: gjoi - game " + std::to_string(game->id) + " is locked (race in progress)");\n',
                "    if (connection.game != game->id && !BnxPassFits(game->host, connection.user)) {\n"
                '      Log("lobby: gjoi - game " + std::to_string(game->id) + " has a password and " +\n'
                '          Printable(connection.user) + " did not give it");\n'
                '      Send(connection, Encode(message.command, Fields{}, "gjnf"));\n'
                "      return;\n"
                "    }\n"
                "    if (locked(*game) && connection.game != game->id) {\n"
                '      Log("lobby: gjoi - game " + std::to_string(game->id) + " is locked (race in progress)");\n',
                "gjoi's password check")
    c = replace(c,
                "    Game* game = nullptr;\n    for (auto& [id, g] : games_) {\n"
                "      if (id != connection.game && !locked(g) && kind_fits(g.sysflags) && ",
                "    Game* game = nullptr;\n"
                "    // burnout-nx: the room the player picked in OPEN LOBBIES goes first; a room with a password is\n"
                "    // skipped unless the player gave it.\n"
                "    if (const auto want = g_bnx_join_want.find(connection.user); want != g_bnx_join_want.end()) {\n"
                "      const auto it = games_.find(want->second);\n"
                "      g_bnx_join_want.erase(want);\n"
                "      if (it != games_.end() && it->first != connection.game && !locked(it->second) &&\n"
                "          BnxPassFits(it->second.host, connection.user) &&\n"
                "          BnxNumber(it->second.maxsize) > it->second.players.size()) {\n"
                "        game = &it->second;\n"
                "      }\n"
                "    }\n"
                "    for (auto& [id, g] : games_) {\n"
                "      if (!game && BnxPassFits(g.host, connection.user) && id != connection.game && !locked(g) && "
                "kind_fits(g.sysflags) && ",
                "gqwk's choice")
    return c


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    xr = os.path.join(sys.argv[1], "rexglue")
    out = sys.argv[2]
    os.makedirs(os.path.join(out, "ealobby"), exist_ok=True)
    note = ("// burnout-nx MP-B 0.2.0: Xerenge's {name} (https://github.com/shipa-2/Xerenge, GPL-3.0-or-later, credit to\n"
            "// its authors){what}. Made by tools/mp/bnx_lobby.py; do not edit.\n")
    for name in ("aries.cpp", "aries.h", "locker.cpp", "locker.h", "news.cpp", "news.h", "server.cpp", "server.h"):
        text = open(os.path.join(xr, "src", "ealobby", name), encoding="utf-8").read().replace("\r\n", "\n")
        changed = name == "server.cpp"
        if changed:
            text = apply(text)
        with open(os.path.join(out, "ealobby", name), "w", encoding="utf-8", newline="\n") as f:
            f.write(note.format(name=name, what=" with burnout-nx's additions" if changed else ", unchanged") + text)
    text = open(os.path.join(xr, "tools", "ealobby", "main.cpp"), encoding="utf-8").read().replace("\r\n", "\n")
    with open(os.path.join(out, "main.cpp"), "w", encoding="utf-8", newline="\n") as f:
        f.write(note.format(name="tools/ealobby/main.cpp", what=", unchanged") + text)
    lic = os.path.join(sys.argv[1], "LICENSE")
    if os.path.exists(lic):
        with open(lic, "rb") as a, open(os.path.join(out, "LICENSE-Xerenge-GPL.txt"), "wb") as b:
            b.write(a.read())
    print("bnx_lobby: wrote", out)


if __name__ == "__main__":
    main()
