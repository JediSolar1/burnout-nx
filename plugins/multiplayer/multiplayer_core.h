// burnout-nx MP-B 0.1.0 (2026-12-06): the multiplayer plugin's rules that need no host (tested on the PC by
// multiplayer_core_test.cpp): online names, server addresses, the lobby's directory answer, the settings file.
// MP-B 0.2.0 (2026-12-07): the online name is the player's own choice (not the player file's), with a four-digit
// tag; server presets with a port; the room list.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace mp {

// ---- Online names ----------------------------------------------------------------------------------------------
// The game hands a signed-in player's name to Xbox Live calls in X_USER_SIGNIN_INFO.name (16 bytes: 15 characters
// and the terminator), and EA's lobby protocol (Aries) carries it as text lines of KEY=VALUE. So the name on the
// wire is 1 to 15 characters of printable ASCII, no space at either end (CheckName). A name outside these rules is
// never cut or changed.
//
// MP-B 0.2.0: the lobby and the game tell players apart by that name alone (a player's id in a game is PlayerId of
// it, below), so it has to differ for every player in a game. The name on the wire is therefore the player's chosen
// online name (1 to 10 characters), '#', and a four-digit tag: "burn567#0042" - 15 characters at most. The tag
// starts from a number made once for this installation and changes only when a server reports that another
// installation holds the same name and tag (or when the player changes it).
constexpr size_t kNameMax = 15;

enum class NameProblem { kNone, kEmpty, kTooLong, kCharacters, kSpaces };

inline NameProblem CheckName(const std::string& name) {
  if (name.empty()) return NameProblem::kEmpty;
  for (unsigned char c : name)
    if (c < 0x20 || c > 0x7E) return NameProblem::kCharacters;  // (also any byte of a UTF-8 sequence)
  if (name.size() > kNameMax) return NameProblem::kTooLong;
  if (name.front() == ' ' || name.back() == ' ') return NameProblem::kSpaces;
  bool all_spaces = true;
  for (char c : name) all_spaces = all_spaces && c == ' ';
  if (all_spaces) return NameProblem::kEmpty;
  return NameProblem::kNone;
}

inline const char* NameProblemText(NameProblem p) {
  switch (p) {
    case NameProblem::kNone: return "";
    case NameProblem::kEmpty: return "The player file has no name.";
    case NameProblem::kTooLong: return "The name is longer than 15 characters.";
    case NameProblem::kCharacters: return "Only letters, digits, spaces and plain symbols (A-Z 0-9 . - _ ...) work online.";
    case NameProblem::kSpaces: return "The name cannot start or end with a space.";
  }
  return "";
}

constexpr size_t kOnlineNameMax = 10;
constexpr char kDefaultOnlineName[] = "Player";

// Letters, digits, space, '-', '_' and '.': what every font of the game shows and no protocol field splits on.
inline bool IsOnlineNameChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_' ||
         c == '.';
}

inline NameProblem CheckOnlineName(const std::string& name) {
  if (name.empty()) return NameProblem::kEmpty;
  bool all_spaces = true;
  for (char c : name) {
    if (!IsOnlineNameChar(c)) return NameProblem::kCharacters;
    all_spaces = all_spaces && c == ' ';
  }
  if (all_spaces) return NameProblem::kEmpty;
  if (name.size() > kOnlineNameMax) return NameProblem::kTooLong;
  if (name.front() == ' ' || name.back() == ' ') return NameProblem::kSpaces;
  return NameProblem::kNone;
}

inline const char* OnlineNameProblemText(NameProblem p) {
  switch (p) {
    case NameProblem::kNone: return "";
    case NameProblem::kEmpty: return "A name needs at least one letter or digit.";
    case NameProblem::kTooLong: return "An online name has 10 characters at most (the tag takes the other five).";
    case NameProblem::kCharacters: return "Use letters, digits, spaces and - _ . only.";
    case NameProblem::kSpaces: return "The name cannot start or end with a space.";
  }
  return "";
}

// The tag: three digits, 000 to 999 (the owner's choice, 2026-12-09; four from MP-B 0.2.0 to 0.3.1, three at first).
// It only tells two players of one name apart on screen. What a lobby and the game tell players apart by is the
// installation's number (install_id, IdentWord): never the tag alone, never an address.
constexpr size_t kTagDigits = 3;
constexpr uint32_t kTagCount = 1000;
inline std::string TagText(uint32_t tag) {
  tag %= kTagCount;
  std::string t = std::to_string(tag);
  return std::string(kTagDigits - t.size(), '0') + t;
}
// The name the lobby and the other players see: "burn567#0042".
inline std::string WireName(const std::string& name, uint32_t tag) { return name + "#" + TagText(tag); }
// A tag from "042" (exactly three digits); false otherwise.
inline bool ParseTag(const std::string& text, uint32_t* tag) {
  if (text.size() != kTagDigits) return false;
  uint32_t v = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + uint32_t(c - '0');
  }
  *tag = v;
  return true;
}

// The installation's number: 64 random bits made once and kept in the settings file. It is never shown, never an
// address, and only a word made from it (IdentWord) is sent to a lobby, to tell two installations apart.
inline std::string Hex64(uint64_t v) {
  static const char digits[] = "0123456789abcdef";
  std::string out(16, '0');
  for (int i = 15; i >= 0; --i, v >>= 4) out[size_t(i)] = digits[v & 0xF];
  return out;
}
inline bool ParseHex64(const std::string& text, uint64_t* out) {
  if (text.empty() || text.size() > 16) return false;
  uint64_t v = 0;
  for (char c : text) {
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) return false;
    v = (v << 4) | uint64_t(d);
  }
  *out = v;
  return true;
}
inline uint64_t Mix64(uint64_t v) {
  v ^= v >> 33;
  v *= 0xFF51AFD7ED558CCDull;
  v ^= v >> 33;
  v *= 0xC4CEB9FE1A85EC53ull;
  v ^= v >> 33;
  return v;
}
inline uint32_t TagFromId(uint64_t id) { return uint32_t(Mix64(id) % kTagCount); }
inline std::string IdentWord(uint64_t id) { return Hex64(Mix64(id ^ 0x6D702D62ull)); }

// Characters counted as the player sees them (UTF-8 sequences as one), for "16 CHARACTERS" style messages.
inline size_t CountCharacters(const std::string& s) {
  size_t n = 0;
  for (unsigned char c : s)
    if ((c & 0xC0) != 0x80) ++n;
  return n;
}

// The id a player goes by in a game: FNV-1a of the whole name (Xerenge's ealobby::PlayerId, GPL-3.0-or-later;
// the lobby computes the same). Two names with the same id cannot be in one game.
inline uint32_t PlayerId(const std::string& name) {
  uint32_t h = 2166136261u;
  for (unsigned char c : name) h = (h ^ c) * 16777619u;
  h &= 0x7FFFFFFFu;
  return h ? h : 1;
}

// ---- Server addresses ------------------------------------------------------------------------------------------
// The game reaches a lobby in two steps: the directory on TCP 31860, whose answer names the lobby's own address
// and port (TCP 31861 on Xerenge's ealobby). An address is a host name or a dotted IPv4 address, optionally with
// ":port". MP-B 0.2.0: a directory on another port works too (the main program sends the game's directory
// connection there, BnxOnline::service_port); the lobby's port is whatever the directory answers.
constexpr uint16_t kDirectoryPort = 31860;
constexpr uint16_t kLobbyPort = 31861;
constexpr uint16_t kBeaconPort = 31859;
constexpr char kCommunityServer[] = "94639.snk.wtf";  // Xerenge's server everyone plays on (Xerenge SETUP.md)

struct Address {
  std::string host;  // a name or a dotted address
  uint16_t port = kDirectoryPort;
};

enum class AddressProblem { kNone, kEmpty, kTooLong, kCharacters, kPort, kBadNumber };

inline bool IsHostChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

// Parses "host", "host:port", " host " (spaces at the ends are dropped).
inline AddressProblem ParseAddress(const std::string& text, Address* out) {
  size_t a = 0, b = text.size();
  while (a < b && text[a] == ' ') ++a;
  while (b > a && text[b - 1] == ' ') --b;
  const std::string t = text.substr(a, b - a);
  if (t.empty()) return AddressProblem::kEmpty;
  if (t.size() > 253 + 6) return AddressProblem::kTooLong;
  const size_t colon = t.find(':');
  // One ':' at most, and none of a URL's other marks ("http://host" is not an address).
  if (colon != std::string::npos && t.find_first_of(":/", colon + 1) != std::string::npos) return AddressProblem::kCharacters;
  if (t.find('/') != std::string::npos) return AddressProblem::kCharacters;
  const std::string host = t.substr(0, colon);
  if (host.empty()) return AddressProblem::kEmpty;
  if (host.size() > 253) return AddressProblem::kTooLong;
  for (char c : host)
    if (!IsHostChar(c)) return AddressProblem::kCharacters;
  if (host.front() == '.' || host.back() == '.' || host.front() == '-' || host.find("..") != std::string::npos)
    return AddressProblem::kCharacters;
  // All digits and dots: it must be four numbers 0-255.
  bool numeric = true;
  for (char c : host) numeric = numeric && ((c >= '0' && c <= '9') || c == '.');
  if (numeric) {
    int parts = 0;
    size_t at = 0;
    while (at <= host.size()) {
      size_t end = host.find('.', at);
      if (end == std::string::npos) end = host.size();
      const std::string part = host.substr(at, end - at);
      if (part.empty() || part.size() > 3) return AddressProblem::kBadNumber;
      int value = 0;
      for (char c : part) value = value * 10 + (c - '0');
      if (value > 255) return AddressProblem::kBadNumber;
      ++parts;
      at = end + 1;
    }
    if (parts != 4) return AddressProblem::kBadNumber;
  }
  uint16_t port = kDirectoryPort;
  if (colon != std::string::npos) {
    const std::string p = t.substr(colon + 1);
    if (p.empty() || p.size() > 5) return AddressProblem::kPort;
    uint32_t v = 0;
    for (char c : p) {
      if (c < '0' || c > '9') return AddressProblem::kPort;
      v = v * 10 + uint32_t(c - '0');
    }
    if (v == 0 || v > 65535) return AddressProblem::kPort;
    port = uint16_t(v);
  }
  if (out) {
    out->host = host;
    out->port = port;
  }
  return AddressProblem::kNone;
}

inline const char* AddressProblemText(AddressProblem p) {
  switch (p) {
    case AddressProblem::kNone: return "";
    case AddressProblem::kEmpty: return "No address was entered.";
    case AddressProblem::kTooLong: return "The address is too long.";
    case AddressProblem::kCharacters: return "An address has letters, digits, '-' and '.' only (like lobby.example.org or 192.168.1.20).";
    case AddressProblem::kPort: return "The port after ':' must be a number from 1 to 65535.";
    case AddressProblem::kBadNumber: return "A numeric address is four numbers 0-255 (like 192.168.1.20).";
  }
  return "";
}

// A port field: "" is the default (31860); else a number from 1 to 65535.
inline bool ParsePort(const std::string& text, uint16_t* out) {
  size_t a = 0, b = text.size();
  while (a < b && text[a] == ' ') ++a;
  while (b > a && text[b - 1] == ' ') --b;
  if (a == b) {
    *out = kDirectoryPort;
    return true;
  }
  if (b - a > 5) return false;
  uint32_t v = 0;
  for (size_t i = a; i < b; ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    v = v * 10 + uint32_t(text[i] - '0');
  }
  if (v == 0 || v > 65535) return false;
  *out = uint16_t(v);
  return true;
}

inline std::string DottedAddress(uint32_t network_order) {
  const auto* b = reinterpret_cast<const uint8_t*>(&network_order);
  return std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." + std::to_string(b[3]);
}

// A string into a fixed buffer, cut to fit (the plugin's C library has no snprintf).
inline void CopyText(char* out, size_t size, const std::string& text) {
  if (!out || !size) return;
  const size_t n = text.size() < size - 1 ? text.size() : size - 1;
  for (size_t i = 0; i < n; ++i) out[i] = text[i];
  out[n] = 0;
}

// ---- EA's lobby protocol (Aries), as Xerenge's ealobby speaks it -----------------------------------------------
// A message: the command (4 bytes), a code (4 bytes), the whole length (4 bytes, big-endian, header included),
// then KEY=VALUE lines and a terminating 0.
inline std::vector<uint8_t> AriesEncode(const char* command, const std::string& body) {
  std::vector<uint8_t> out(12 + body.size() + 1, 0);
  for (int i = 0; i < 4 && command[i]; ++i) out[size_t(i)] = uint8_t(command[i]);
  const uint32_t length = uint32_t(out.size());
  out[8] = uint8_t(length >> 24);
  out[9] = uint8_t(length >> 16);
  out[10] = uint8_t(length >> 8);
  out[11] = uint8_t(length);
  for (size_t i = 0; i < body.size(); ++i) out[12 + i] = uint8_t(body[i]);
  return out;
}

// A whole message at the front of `buffer`: its command and body; false while more bytes are needed.
inline bool AriesTake(const std::vector<uint8_t>& buffer, std::string* command, std::string* body, size_t* used) {
  if (buffer.size() < 12) return false;
  size_t length = (size_t(buffer[8]) << 24) | (size_t(buffer[9]) << 16) | (size_t(buffer[10]) << 8) | buffer[11];
  if (length < 12) length = 12;
  if (buffer.size() < length) return false;
  command->assign(reinterpret_cast<const char*>(buffer.data()), 4);
  body->assign(reinterpret_cast<const char*>(buffer.data() + 12), length - 12);
  *used = length;
  return true;
}

// One field of a KEY=VALUE body ("" when absent).
inline std::string AriesField(const std::string& body, const std::string& key) {
  size_t at = 0;
  while (at < body.size()) {
    size_t end = body.find_first_of("\n", at);
    if (end == std::string::npos) end = body.size();
    const std::string line = body.substr(at, end - at);
    const size_t eq = line.find('=');
    if (eq != std::string::npos && line.compare(0, eq, key) == 0 && eq == key.size()) {
      std::string v = line.substr(eq + 1);
      while (!v.empty() && v.back() == '\0') v.pop_back();
      return v;
    }
    at = end + 1;
  }
  return "";
}

// Is this the answer of an ealobby directory (Xerenge's server or our room)? It names the lobby's port.
inline bool IsDirectoryAnswer(const std::string& command, const std::string& body, uint16_t* lobby_port) {
  if (command != "@dir") return false;
  const std::string port = AriesField(body, "PORT");
  if (port.empty() || AriesField(body, "ADDR").empty()) return false;
  uint32_t v = 0;
  for (char c : port) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + uint32_t(c - '0');
  }
  if (v == 0 || v > 65535) return false;
  if (lobby_port) *lobby_port = uint16_t(v);
  return true;
}

// ---- Server presets and settings (mods/multiplayer/multiplayer.ini) --------------------------------------------
struct Preset {
  std::string name;  // the player's name for it ("HOME PC")
  std::string host;  // a name or a dotted address; "" until set
  uint16_t port = kDirectoryPort;
};
constexpr size_t kPresetsMax = 16;
constexpr size_t kPresetNameMax = 16;
constexpr char kCommunityName[] = "COMMUNITY";
// MP-B 0.3.0: the Tally server (the owner's own lobby, in Docker), a built-in choice like COMMUNITY. Its address is
// never built in: servers.ini names it (see BuiltinServers).
constexpr char kTallyName[] = "TALLY";
// 2026-12-29: the lobby and clip server inside the game itself (Burnout Clips' server only).
constexpr char kLocalName[] = "LOCALHOST";
constexpr uint16_t kTallyPort = 32860;

inline std::string UpperText(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

enum class PresetProblem { kNone, kEmpty, kTooLong, kCharacters, kReserved, kDuplicate };

// A preset's name: 1 to 16 letters, digits, spaces, '-', '_' or '.', not COMMUNITY, not another preset's (case
// ignored). `except` is the index of the preset being renamed (-1: a new one).
inline PresetProblem CheckPresetName(const std::string& name, const std::vector<Preset>& all, int except) {
  if (name.empty()) return PresetProblem::kEmpty;
  if (name.size() > kPresetNameMax) return PresetProblem::kTooLong;
  bool all_spaces = true;
  for (char c : name) {
    if (!IsOnlineNameChar(c)) return PresetProblem::kCharacters;
    all_spaces = all_spaces && c == ' ';
  }
  if (all_spaces || name.front() == ' ' || name.back() == ' ') return PresetProblem::kEmpty;
  if (UpperText(name) == kCommunityName || UpperText(name) == kTallyName || UpperText(name) == kLocalName) return PresetProblem::kReserved;
  for (size_t i = 0; i < all.size(); ++i)
    if (int(i) != except && UpperText(all[i].name) == UpperText(name)) return PresetProblem::kDuplicate;
  return PresetProblem::kNone;
}

inline const char* PresetProblemText(PresetProblem p) {
  switch (p) {
    case PresetProblem::kNone: return "";
    case PresetProblem::kEmpty: return "A preset needs a name (no space at either end).";
    case PresetProblem::kTooLong: return "A preset's name has 16 characters at most.";
    case PresetProblem::kCharacters: return "Use letters, digits, spaces and - _ . only.";
    case PresetProblem::kReserved: return "COMMUNITY, TALLY and LOCALHOST are built in: choose another name.";
    case PresetProblem::kDuplicate: return "Another preset already has that name.";
  }
  return "";
}

struct Settings {
  std::string online_name = kDefaultOnlineName;  // the player's choice (CheckOnlineName)
  uint64_t install_id = 0;                       // 0: not made yet
  int tag = -1;                                  // 0 to 999; -1: not made yet (TagFromId)
  std::vector<Preset> presets;
  int selected = -1;                             // -1: the community server; -2: Tally; else an index into presets
  std::string clips = "community";               // MP-B 0.3.0: Burnout Clips' server: community, tally or a preset
  // MP-B 0.3.2: the file held a four-digit tag (MP-B 0.2.0 to 0.3.1). "0042" is kept as 042 (the same number);
  // any other is replaced by the installation's own three-digit tag, and the caller keeps a copy of the old file.
  bool tag_migrated = false;
  // MP-B 0.3.1 (Online Settings): whether the two built-in servers are listed in Online Play (one server is
  // connected at a time either way), and whether addresses are shown on the pages (off: hidden everywhere).
  bool list_community = true, list_tally = true;
  bool show_ip = false;
};

// MP-B 0.3.0: where the built-in servers are (mods/multiplayer/servers.ini), so that the player can point them
// elsewhere: "community = address | port" and "tally = address | port". A line that does not read keeps the default.
struct BuiltinServers {
  Preset community{kCommunityName, kCommunityServer, kDirectoryPort};
  Preset tally{kTallyName, "", kTallyPort};
};

inline std::string TrimText(std::string v) {
  while (!v.empty() && (v.back() == ' ' || v.back() == '\r')) v.pop_back();
  size_t a = 0;
  while (a < v.size() && v[a] == ' ') ++a;
  return v.substr(a);
}

// Reads the file. Anything invalid is left at its default (never guessed at). The MP-B 0.1.0 file (server,
// private_address) becomes a preset named PRIVATE.
inline Settings ParseSettings(const std::string& text) {
  Settings s;
  std::string selected, old_private;
  bool old_private_on = false;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    std::string line = TrimText(text.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == ';') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = TrimText(line.substr(0, eq)), value = TrimText(line.substr(eq + 1));
    if (key == "online_name") {
      if (CheckOnlineName(value) == NameProblem::kNone) s.online_name = value;
    } else if (key == "install_id") {
      uint64_t id = 0;
      if (ParseHex64(value, &id)) s.install_id = id;
    } else if (key == "tag") {
      uint32_t tag = 0;
      if (ParseTag(value, &tag)) {
        s.tag = int(tag);
      } else if (value.size() == 4 && value.find_first_not_of("0123456789") == std::string::npos) {
        s.tag_migrated = true;
        if (value[0] == '0' && ParseTag(value.substr(1), &tag)) s.tag = int(tag);
      }
    } else if (key == "selected") {
      selected = value;
    } else if (key == "clips") {
      if (!value.empty()) s.clips = value;
    } else if (key == "list_community") {
      s.list_community = value != "off";
    } else if (key == "list_tally") {
      s.list_tally = value != "off";
    } else if (key == "show_ip") {
      s.show_ip = value == "on";
    } else if (key == "preset") {
      // NAME | host | port
      const size_t a = value.find('|'), b = a == std::string::npos ? a : value.find('|', a + 1);
      if (a == std::string::npos || s.presets.size() >= kPresetsMax) continue;
      Preset p;
      p.name = TrimText(value.substr(0, a));
      const std::string host = TrimText(value.substr(a + 1, b == std::string::npos ? b : b - a - 1));
      Address parsed;
      if (!host.empty() && ParseAddress(host, &parsed) == AddressProblem::kNone) p.host = parsed.host;
      if (b != std::string::npos && !ParsePort(value.substr(b + 1), &p.port)) p.port = kDirectoryPort;
      if (CheckPresetName(p.name, s.presets, -1) == PresetProblem::kNone) s.presets.push_back(p);
    } else if (key == "server") {
      old_private_on = value == "private";
    } else if (key == "private_address") {
      old_private = value;
    }
  }
  if (!old_private.empty() && s.presets.empty()) {  // MP-B 0.1.0's file
    Address parsed;
    if (ParseAddress(old_private, &parsed) == AddressProblem::kNone) {
      s.presets.push_back({"PRIVATE", parsed.host, kDirectoryPort});
      if (old_private_on) selected = "PRIVATE";
    }
  }
  for (size_t i = 0; i < s.presets.size(); ++i)
    if (UpperText(s.presets[i].name) == UpperText(selected)) s.selected = int(i);
  if (UpperText(selected) == kTallyName) s.selected = -2;
  return s;
}

inline BuiltinServers ParseServers(const std::string& text) {
  BuiltinServers s;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = TrimText(text.substr(at, end - at));
    at = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == ';') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = TrimText(line.substr(0, eq)), value = TrimText(line.substr(eq + 1));
    Preset* p = key == "community" ? &s.community : key == "tally" ? &s.tally : nullptr;
    if (!p) continue;
    const size_t bar = value.find('|');
    const std::string host = TrimText(value.substr(0, bar));
    Address parsed;
    if (host.empty()) p->host.clear();
    else if (ParseAddress(host, &parsed) == AddressProblem::kNone) p->host = parsed.host;
    uint16_t port = 0;
    if (bar != std::string::npos && ParsePort(value.substr(bar + 1), &port)) p->port = port;
  }
  return s;
}

inline std::string FormatServers(const BuiltinServers& s) {
  return "# burnout-nx multiplayer mod (MP-B 0.3.1): where the built-in servers are. Edit while the game is closed.\n"
         "# community: Xerenge's community lobby (online play and Burnout Clips).\n"
         "# tally: the Tally lobby server (a burnout-nx lobby with Burnout Clips' Locker on its port + 2).\n"
         "# Each line is  name = address | port   (the directory's TCP port). An empty address turns that server off.\n"
         "community = " + s.community.host + " | " + std::to_string(s.community.port) + "\n"
         "tally = " + s.tally.host + " | " + std::to_string(s.tally.port) + "\n";
}

inline std::string FormatSettings(const Settings& s) {
  std::string out =
      "# burnout-nx multiplayer mod (MP-B 0.3.1). Written by the game; safe to edit while the game is closed.\n"
      "# online_name: 1 to 10 letters, digits, spaces, - _ .   tag: three digits (the name online is NAME#TAG).\n"
      "# install_id: this installation's own number (made once; do not copy it to another console).\n"
      "# selected: community, tally (see servers.ini) or a preset's name.  clips: Burnout Clips' server, the same way.\n"
      "# preset = NAME | address | port     (one line per saved server; port 31860 unless the server says otherwise)\n"
      "# list_community, list_tally: on or off (listed in Online Play).  show_ip: on shows addresses on the pages.\n";
  out += "online_name = " + s.online_name + "\n";
  out += "tag = " + (s.tag >= 0 ? TagText(uint32_t(s.tag)) : std::string()) + "\n";
  out += "install_id = " + (s.install_id ? Hex64(s.install_id) : std::string()) + "\n";
  out += "selected = " + (s.selected >= 0 && size_t(s.selected) < s.presets.size() ? s.presets[size_t(s.selected)].name
                                                                                 : s.selected == -2 ? std::string("tally") : std::string("community")) + "\n";
  out += "clips = " + s.clips + "\n";
  out += std::string("list_community = ") + (s.list_community ? "on" : "off") + "\n";
  out += std::string("list_tally = ") + (s.list_tally ? "on" : "off") + "\n";
  out += std::string("show_ip = ") + (s.show_ip ? "on" : "off") + "\n";
  for (const Preset& p : s.presets) out += "preset = " + p.name + " | " + p.host + " | " + std::to_string(p.port) + "\n";
  return out;
}

// ---- Rooms (the server's LIST answer and the LAN beacon) -------------------------------------------------------
struct Room {
  uint32_t id = 0;
  std::string host;       // the host's online name ("burn567#042")
  uint32_t players = 0, capacity = 0;
  bool racing = false;    // a race is on: nobody can join now
  bool locked = false;    // it has a password
  bool lan = false;       // found on this network (another console's room), not on the server itself
  std::string params;     // the game's own settings string, as sent
  std::string mods;       // the host's mods word, "" when none or unknown
  uint32_t server = 0;    // LAN scan: the lobby that hosts it (IPv4, network order)
};

inline uint32_t NumberText(const std::string& text) {
  uint32_t v = 0;
  for (char c : text) {
    if (c < '0' || c > '9') break;
    v = v * 10 + uint32_t(c - '0');
  }
  return v;
}

// One G<n> value of the LIST answer: number;host;players;room for;state;lock;source;PARAMS;MODS
inline bool ParseRoom(const std::string& text, Room* out) {
  std::vector<std::string> f;
  size_t at = 0;
  for (;;) {
    const size_t end = text.find(';', at);
    f.push_back(text.substr(at, end == std::string::npos ? end : end - at));
    if (end == std::string::npos) break;
    at = end + 1;
  }
  if (f.size() < 7 || NumberText(f[0]) == 0 || f[1].empty()) return false;
  Room r;
  r.id = NumberText(f[0]);
  r.host = f[1];
  r.players = NumberText(f[2]);
  r.capacity = NumberText(f[3]);
  r.racing = f[4] == "racing";
  r.locked = f[5] == "1";
  r.lan = f[6] == "lan";
  if (f.size() > 7) r.params = f[7];
  if (f.size() > 8) r.mods = f[8];
  *out = r;
  return true;
}

// A LAN beacon of a lobby that hosts a game (Xerenge's seamless multiplayer, UDP 31859):
// "XERENGE-GAME 1 <server address> <game id> <hex of the game's record>".
inline bool ParseBeacon(const std::string& datagram, Room* out, std::string* server) {
  static const char prefix[] = "XERENGE-GAME 1 ";
  const size_t n = sizeof(prefix) - 1;
  if (datagram.compare(0, n, prefix) != 0) return false;
  const size_t a = datagram.find(' ', n), b = a == std::string::npos ? a : datagram.find(' ', a + 1);
  if (b == std::string::npos) return false;
  *server = datagram.substr(n, a - n);
  Room r;
  r.id = NumberText(datagram.substr(a + 1, b - a - 1));
  std::string record;
  const auto value = [](char c) { return c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'; };
  for (size_t i = b + 1; i + 1 < datagram.size(); i += 2) record += char(value(datagram[i]) << 4 | value(datagram[i + 1]));
  r.host = AriesField(record, "HOST");
  r.players = NumberText(AriesField(record, "COUNT"));
  r.capacity = NumberText(AriesField(record, "MAXSIZE"));
  r.racing = (NumberText(AriesField(record, "SYSFLAGS")) & 0x1000) != 0;
  r.params = AriesField(record, "PARAMS");
  r.lan = true;
  if (!r.id || r.host.empty()) return false;
  *out = r;
  return true;
}

// A word for the mods that change the game (their ids, sorted): two players with different words may not see the
// same race. "" when there are none.
inline std::string ModsWord(std::vector<std::string> ids) {
  if (ids.empty()) return "";
  for (size_t i = 0; i < ids.size(); ++i)
    for (size_t j = i + 1; j < ids.size(); ++j)
      if (ids[j] < ids[i]) std::swap(ids[i], ids[j]);
  uint32_t h = 2166136261u;
  for (const std::string& id : ids) {
    for (unsigned char c : id) h = (h ^ c) * 16777619u;
    h = (h ^ '/') * 16777619u;
  }
  return Hex64(h).substr(8);
}

// A room password: 1 to 16 letters, digits, - _ . (no spaces: easy to say and to type).
constexpr size_t kPasswordMax = 16;
inline bool CheckPassword(const std::string& text) {
  if (text.empty() || text.size() > kPasswordMax) return false;
  for (char c : text)
    if (!IsOnlineNameChar(c) || c == ' ') return false;
  return true;
}

}  // namespace mp
