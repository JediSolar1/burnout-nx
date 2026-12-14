// burnout-nx MP-B 0.1.0: the multiplayer plugin's rules (multiplayer_core.h) as a plain PC program.
// Built and run by plugins/test/run_pc_tests.py. Exit code 0: every check passed.
#include <cstdio>
#include <string>

#include "multiplayer_core.h"

static int g_failed = 0;
#define CHECK(x)                                                   \
  do {                                                             \
    if (!(x)) {                                                    \
      std::printf("FAILED line %d: %s\n", __LINE__, #x);           \
      ++g_failed;                                                  \
    }                                                              \
  } while (0)

int main() {
  using namespace mp;
  // Names: 1-15 printable ASCII characters, no space at either end; never cut.
  CHECK(CheckName("Jeff-nx") == NameProblem::kNone);
  CHECK(CheckName("A") == NameProblem::kNone);
  CHECK(CheckName("123456789012345") == NameProblem::kNone);
  CHECK(CheckName("1234567890123456") == NameProblem::kTooLong);
  CHECK(CheckName("") == NameProblem::kEmpty);
  CHECK(CheckName("   ") == NameProblem::kSpaces || CheckName("   ") == NameProblem::kEmpty);
  CHECK(CheckName(" Jeff") == NameProblem::kSpaces);
  CHECK(CheckName("Jeff ") == NameProblem::kSpaces);
  CHECK(CheckName("Je ff") == NameProblem::kNone);
  CHECK(CheckName("J\xC3\xA9rome") == NameProblem::kCharacters);  // UTF-8 e-acute
  CHECK(CheckName("Tab\there") == NameProblem::kCharacters);
  CHECK(CheckName("a=b") == NameProblem::kNone);  // '=' is safe in an Aries value
  CHECK(CountCharacters("J\xC3\xA9rome") == 6);
  // Player ids: Xerenge's values (FNV-1a, positive, non-zero).
  CHECK(PlayerId("Shipa") != PlayerId("Shipa_2"));
  CHECK((PlayerId("Jeff-nx") & 0x80000000u) == 0 && PlayerId("Jeff-nx") != 0);
  CHECK(PlayerId("") == (2166136261u & 0x7FFFFFFFu));

  // Addresses.
  Address a;
  CHECK(ParseAddress("94639.snk.wtf", &a) == AddressProblem::kNone && a.host == "94639.snk.wtf" && a.port == 31860);
  CHECK(ParseAddress(" 192.168.1.20 ", &a) == AddressProblem::kNone && a.host == "192.168.1.20");
  CHECK(ParseAddress("192.168.1.20:31860", &a) == AddressProblem::kNone);
  CHECK(ParseAddress("192.168.1.20:3074", &a) == AddressProblem::kNone && a.port == 3074);
  CHECK(ParseAddress("192.168.1.20:", &a) == AddressProblem::kPort);
  CHECK(ParseAddress("192.168.1.20:x", &a) == AddressProblem::kPort);
  CHECK(ParseAddress("192.168.1.256", &a) == AddressProblem::kBadNumber);
  CHECK(ParseAddress("192.168.1", &a) == AddressProblem::kBadNumber);
  CHECK(ParseAddress("lobby_server", &a) == AddressProblem::kCharacters);
  CHECK(ParseAddress("http://x.org", &a) == AddressProblem::kCharacters);
  CHECK(ParseAddress("", &a) == AddressProblem::kEmpty);
  CHECK(ParseAddress("   ", &a) == AddressProblem::kEmpty);
  CHECK(ParseAddress(".x.org", &a) == AddressProblem::kCharacters);
  CHECK(ParseAddress("localhost", &a) == AddressProblem::kNone);

  // Aries: what Xerenge's ealobby answers to @dir.
  const std::vector<uint8_t> m = AriesEncode("@dir", "ADDR=192.168.1.20\nPORT=31861\nSESS=100000\nMASK=00\n");
  CHECK(m.size() == 12 + 49 + 1);
  CHECK(m[11] == m.size());
  std::string command, body;
  size_t used = 0;
  std::vector<uint8_t> half(m.begin(), m.begin() + 20);
  CHECK(!AriesTake(half, &command, &body, &used));
  CHECK(AriesTake(m, &command, &body, &used) && used == m.size());
  uint16_t port = 0;
  CHECK(IsDirectoryAnswer(command, body, &port) && port == 31861);
  CHECK(AriesField(body, "ADDR") == "192.168.1.20");
  CHECK(AriesField(body, "NOPE").empty());
  CHECK(!IsDirectoryAnswer("@dir", "PORT=31861\n", &port));  // no ADDR
  CHECK(!IsDirectoryAnswer("auth", "ADDR=1.2.3.4\nPORT=1\n", &port));

  // MP-B 0.2.0: the online name is the player's own (1 to 10 characters), with a four-digit tag.
  CHECK(CheckOnlineName("burn567") == NameProblem::kNone);
  CHECK(CheckOnlineName("1234567890") == NameProblem::kNone);
  CHECK(CheckOnlineName("12345678901") == NameProblem::kTooLong);
  CHECK(CheckOnlineName("") == NameProblem::kEmpty);
  CHECK(CheckOnlineName("   ") == NameProblem::kEmpty);
  CHECK(CheckOnlineName(" a") == NameProblem::kSpaces);
  CHECK(CheckOnlineName("a#1") == NameProblem::kCharacters);   // '#' is the tag's mark
  CHECK(CheckOnlineName("a|b") == NameProblem::kCharacters);
  CHECK(CheckOnlineName("a=b") == NameProblem::kCharacters);
  CHECK(CheckOnlineName("J\xC3\xA9") == NameProblem::kCharacters);
  CHECK(CheckOnlineName("Je ff_-.") == NameProblem::kNone);
  CHECK(TagText(42) == "042" && TagText(7) == "007" && TagText(999) == "999" && TagText(1000) == "000");
  CHECK(WireName("burn567", 42) == "burn567#042");
  CHECK(CheckName(WireName("1234567890", 999)) == NameProblem::kNone);  // 14 characters: fits the game's 15
  CHECK(WireName("1234567890", 999).size() == kNameMax - 1);
  uint32_t tag = 0;
  CHECK(ParseTag("042", &tag) && tag == 42);
  CHECK(!ParseTag("0042", &tag) && !ParseTag("42", &tag) && !ParseTag("a42", &tag));
  // MP-B 0.3.2: a four-digit tag of MP-B 0.2.0 to 0.3.1 is noted; "0042" stays 042, any other is made anew.
  CHECK(ParseSettings("tag = 0042\n").tag == 42 && ParseSettings("tag = 0042\n").tag_migrated);
  CHECK(ParseSettings("tag = 2307\n").tag == -1 && ParseSettings("tag = 2307\n").tag_migrated);
  CHECK(ParseSettings("tag = 042\n").tag == 42 && !ParseSettings("tag = 042\n").tag_migrated);
  // Two players of one name differ by tag, and so by the id the game uses for them.
  CHECK(PlayerId(WireName("Burnout", 42)) != PlayerId(WireName("Burnout", 43)));
  CHECK(PlayerId(WireName("Burnout", 42)) == PlayerId(WireName("Burnout", 42)));  // same name and tag: a collision
  uint64_t id = 0;
  CHECK(ParseHex64("0123456789abcdef", &id) && id == 0x0123456789abcdefull && Hex64(id) == "0123456789abcdef");
  CHECK(!ParseHex64("", &id) && !ParseHex64("xyz", &id) && !ParseHex64("00000000000000000", &id));
  CHECK(TagFromId(0x1234) < 1000 && TagFromId(0x1234) == TagFromId(0x1234));
  CHECK(IdentWord(1) != IdentWord(2) && IdentWord(1).size() == 16 && IdentWord(1) != Hex64(1));

  // Ports.
  uint16_t pt = 0;
  CHECK(ParsePort("", &pt) && pt == 31860);
  CHECK(ParsePort(" 41860 ", &pt) && pt == 41860);
  CHECK(ParsePort("1", &pt) && pt == 1);
  CHECK(ParsePort("65535", &pt) && pt == 65535);
  CHECK(!ParsePort("0", &pt) && !ParsePort("65536", &pt) && !ParsePort("12a", &pt) && !ParsePort("123456", &pt));
  CHECK(ParseAddress("192.168.1.20:41860", &a) == AddressProblem::kNone && a.port == 41860);

  // Presets.
  std::vector<Preset> presets = {{"HOME PC", "192.168.1.20", 31860}};
  CHECK(CheckPresetName("Friends", presets, -1) == PresetProblem::kNone);
  CHECK(CheckPresetName("home pc", presets, -1) == PresetProblem::kDuplicate);
  CHECK(CheckPresetName("home pc", presets, 0) == PresetProblem::kNone);  // renaming itself
  CHECK(CheckPresetName("community", presets, -1) == PresetProblem::kReserved);
  CHECK(CheckPresetName("", presets, -1) == PresetProblem::kEmpty);
  CHECK(CheckPresetName("12345678901234567", presets, -1) == PresetProblem::kTooLong);
  CHECK(CheckPresetName("a|b", presets, -1) == PresetProblem::kCharacters);

  // Settings.
  Settings s = ParseSettings("online_name = burn567\ntag = 042\ninstall_id = 00000000000000ff\nselected = Home PC\n"
                             "preset = HOME PC | 192.168.1.20 | 31860\npreset = TEST | 10.0.0.5 | 41860\n");
  CHECK(s.online_name == "burn567" && s.tag == 42 && s.install_id == 0xFF && s.presets.size() == 2 && s.selected == 0);
  CHECK(s.presets[1].name == "TEST" && s.presets[1].host == "10.0.0.5" && s.presets[1].port == 41860);
  const Settings back = ParseSettings(FormatSettings(s));
  CHECK(back.online_name == "burn567" && back.tag == 42 && back.install_id == 0xFF && back.presets.size() == 2 &&
        back.selected == 0 && back.presets[1].port == 41860);
  // Invalid values stay at their defaults; nothing is cut to fit.
  s = ParseSettings("online_name = this name is too long\ntag = 42\npreset = BAD | not an address! | 99999\nselected = BAD\n");
  CHECK(s.online_name == kDefaultOnlineName && s.tag == -1 && s.presets.size() == 1 && s.presets[0].host.empty() &&
        s.presets[0].port == 31860 && s.selected == 0);
  CHECK(ParseSettings("").selected == -1 && ParseSettings("").presets.empty());
  // MP-B 0.1.0's file becomes a preset.
  s = ParseSettings("server = private\nprivate_address = 10.0.0.5\nremember_address = on\n");
  CHECK(s.presets.size() == 1 && s.presets[0].name == "PRIVATE" && s.presets[0].host == "10.0.0.5" && s.selected == 0);
  s = ParseSettings("server = community\r\nprivate_address = 10.0.0.5\r\n");
  CHECK(s.presets.size() == 1 && s.selected == -1);
  // Removing a preset leaves the others and the name alone.
  s = ParseSettings("online_name = A\npreset = ONE | 1.2.3.4 | 31860\npreset = TWO | 1.2.3.5 | 31860\nselected = TWO\n");
  s.presets.erase(s.presets.begin() + s.selected);
  s.selected = -1;
  const Settings after = ParseSettings(FormatSettings(s));
  CHECK(after.presets.size() == 1 && after.presets[0].name == "ONE" && after.online_name == "A" && after.selected == -1);

  // Rooms: the server's list and the LAN beacon.
  Room r;
  CHECK(ParseRoom("11;burn567#042;2;6;open;1;here;0,0,0,6364;ab12cd34", &r) && r.id == 11 && r.host == "burn567#042" &&
        r.players == 2 && r.capacity == 6 && !r.racing && r.locked && !r.lan && r.mods == "ab12cd34");
  CHECK(ParseRoom("12;Jeff#001;6;6;racing;0;lan;;", &r) && r.racing && r.lan && !r.locked && r.mods.empty());
  CHECK(!ParseRoom("", &r) && !ParseRoom("0;x;1;6;open;0;here", &r) && !ParseRoom("5;;1;6;open;0;here", &r));
  std::string server;
  const std::string record = "COUNT=2\nHOST=Jeff#001\nMAXSIZE=6\nSYSFLAGS=262464\nPARAMS=0,0\n";
  std::string hex;
  for (unsigned char c : record) {
    hex += "0123456789abcdef"[c >> 4];
    hex += "0123456789abcdef"[c & 15];
  }
  CHECK(ParseBeacon("XERENGE-GAME 1 192.168.1.30 7 " + hex, &r, &server) && server == "192.168.1.30" && r.id == 7 &&
        r.host == "Jeff#001" && r.players == 2 && r.capacity == 6 && r.lan && !r.racing);
  CHECK(!ParseBeacon("XERENGE-GAME 2 x 7 00", &r, &server) && !ParseBeacon("hello", &r, &server));
  // Mods words: the same set in any order is the same word; none is "".
  CHECK(ModsWord({}).empty());
  CHECK(ModsWord({"a", "b"}) == ModsWord({"b", "a"}) && ModsWord({"a"}) != ModsWord({"b"}) && ModsWord({"a"}).size() == 8);
  // Room passwords.
  CHECK(CheckPassword("race-night_1") && !CheckPassword("") && !CheckPassword("two words") && !CheckPassword("a|b") &&
        !CheckPassword("12345678901234567"));

  std::printf("multiplayer_core_test: %s\n", g_failed ? "FAILED" : "all checks passed");
  return g_failed ? 1 : 0;
}
