// PC test of the Jukebox plugin's song choice (plugins/jukebox/jukebox_core.h; release 0.4.0, the plugin's from 0.5.0).
//   clang++ -O2 -std=c++20 plugins/jukebox/jukebox_core_test.cpp -o out/plugins/test/jukebox_core_test.exe
// (plugins/test/run_pc_tests.py builds and runs it.)
#include "jukebox_core.h"

#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

using namespace jukebox;

namespace {
int g_failures = 0;
#define CHECK(cond, ...)                                                \
  do {                                                                  \
    if (!(cond)) {                                                      \
      ++g_failures;                                                     \
      std::printf("  FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond);    \
      std::printf(__VA_ARGS__);                                         \
      std::printf("\n");                                                \
    }                                                                   \
  } while (0)

std::vector<Track> Library(int originals, int customs) {
  std::vector<Track> v;
  for (int i = 0; i < originals; ++i) {
    Track t;
    t.id = Jukebox::OriginalId(i);
    t.original = i;
    t.source = Source::kOriginal;
    t.path = "GAME:\\eatrax\\" + std::to_string(i) + ".wma";
    t.title = "Song " + std::to_string(i);
    v.push_back(t);
  }
  for (int i = 0; i < customs; ++i) {
    Track t;
    t.source = Source::kCustom;
    t.path = "custom/c" + std::to_string(i) + ".flac";
    t.id = CustomId("c" + std::to_string(i) + ".flac");
    v.push_back(t);
  }
  return v;
}

bool IsOriginal(const std::string& id) { return id.rfind("ea:", 0) == 0; }

void TestNormal() {
  std::printf("NORMAL: the song the title asks for, whatever the Jukebox switches\n");
  Jukebox j;
  j.SetTracks(Library(41, 3));
  j.SetEnabled("ea:05", false);
  for (int asked : {4, 5, 40, 0}) {
    const Track* t = j.Resolve(asked);
    CHECK(t && t->original == asked, "asked %d got %s", asked, t ? t->id.c_str() : "none");
  }
}

std::vector<std::string> Play(Jukebox& j, int n) {
  std::vector<std::string> out;
  for (int i = 0; i < n; ++i) {
    const Track* t = j.Resolve(i % 41);
    out.push_back(t ? t->id : "");
  }
  return out;
}

void CheckRounds(const std::vector<std::string>& played, size_t round, const char* what) {
  for (size_t r = 0; r + round <= played.size(); r += round) {
    std::set<std::string> s(played.begin() + r, played.begin() + r + round);
    CHECK(s.size() == round, "%s: round %zu has %zu different songs of %zu", what, r / round, s.size(), round);
  }
  for (size_t i = 1; i < played.size(); ++i)
    CHECK(played[i] != played[i - 1], "%s: %s twice in a row at %zu", what, played[i].c_str(), i);
}

void TestShuffle() {
  std::printf("SHUFFLE: originals only, every one once a round, no repeat across rounds\n");
  Jukebox j;
  j.SetTracks(Library(41, 5));
  j.SetMode(Mode::kShuffle);
  j.SetEnabled("ea:03", false);
  const auto played = Play(j, 40 * 6);
  for (const auto& id : played) CHECK(IsOriginal(id) && id != "ea:03", "%s in SHUFFLE", id.c_str());
  CheckRounds(played, 40, "shuffle");
  // Not the game's order.
  int in_order = 0;
  for (size_t i = 0; i < 40; ++i) in_order += played[i] == Jukebox::OriginalId(int(i));
  CHECK(in_order < 10, "%d of 40 in the game's order", in_order);
}

void TestCustom() {
  std::printf("CUSTOM: custom songs only; none -> silence, never an original\n");
  Jukebox j;
  j.SetTracks(Library(41, 4));
  j.SetMode(Mode::kCustom);
  const auto played = Play(j, 4 * 5);
  for (const auto& id : played) CHECK(id.rfind("custom:", 0) == 0, "%s in CUSTOM", id.c_str());
  CheckRounds(played, 4, "custom");
  Jukebox empty;
  empty.SetTracks(Library(41, 0));
  empty.SetMode(Mode::kCustom);
  CHECK(empty.Resolve(3) == nullptr, "no custom songs gave a song");
  Jukebox off;
  off.SetTracks(Library(41, 2));
  off.SetMode(Mode::kCustom);
  off.SetEnabled(CustomId("c0.flac"), false);
  off.SetEnabled(CustomId("c1.flac"), false);
  CHECK(off.Resolve(3) == nullptr, "all custom songs off gave a song");
  Jukebox one;
  one.SetTracks(Library(41, 1));
  one.SetMode(Mode::kCustom);
  for (int i = 0; i < 5; ++i) {
    const Track* t = one.Resolve(0);
    CHECK(t && t->id == CustomId("c0.flac"), "one custom song: %s", t ? t->id.c_str() : "none");
  }
}

void TestAll() {
  std::printf("ALL MUSIC: one queue of both sources, equal chances, every song once a round\n");
  Jukebox j;
  j.SetTracks(Library(41, 9));
  j.SetMode(Mode::kAll);
  const auto played = Play(j, 50 * 8);
  CheckRounds(played, 50, "all");
  int customs_first_half = 0, n = 0;
  for (size_t r = 0; r < 8; ++r) {
    for (size_t i = 0; i < 25; ++i) customs_first_half += !IsOriginal(played[r * 50 + i]);
    ++n;
  }
  // 9 customs of 50: about 4.5 in each half round; not all at one end.
  CHECK(customs_first_half > 8 * 1 && customs_first_half < 8 * 8, "%d customs in 8 first halves", customs_first_half);
  Jukebox no_custom;
  no_custom.SetTracks(Library(41, 0));
  no_custom.SetMode(Mode::kAll);
  CHECK(no_custom.Resolve(0) != nullptr, "ALL with no custom songs is silent");
  Jukebox nothing;
  nothing.SetTracks(Library(2, 0));
  nothing.SetMode(Mode::kAll);
  nothing.SetEnabled("ea:00", false);
  nothing.SetEnabled("ea:01", false);
  CHECK(nothing.Resolve(0) == nullptr, "everything off gave a song");
}

void TestModeChange() {
  std::printf("mode change: the song goes on when eligible, else it is replaced\n");
  Jukebox j;
  j.SetTracks(Library(41, 3));
  j.Resolve(7);  // NORMAL: ea:07
  CHECK(j.SetMode(Mode::kAll), "ea:07 is eligible in ALL");
  CHECK(j.SetMode(Mode::kShuffle), "ea:07 is eligible in SHUFFLE");
  CHECK(!j.SetMode(Mode::kCustom), "ea:07 is not eligible in CUSTOM");
  const Track* t = j.Resolve(9);
  CHECK(t && t->source == Source::kCustom, "after the change: %s", t ? t->id.c_str() : "none");
  CHECK(j.SetMode(Mode::kAll), "a custom song is eligible in ALL");
  CHECK(!j.SetMode(Mode::kNormal), "a custom song is not eligible in NORMAL");
  j.SetMode(Mode::kShuffle);
  j.Resolve(0);
  const std::string cur = j.current();
  j.SetEnabled(cur, false);
  CHECK(!j.CurrentStillEligible(), "a song switched off is still eligible");
}

void TestRescanAndSettings() {
  std::printf("rescans and settings: stable ids, switches kept, damaged lines skipped\n");
  Jukebox j;
  j.SetTracks(Library(41, 3));
  j.SetMode(Mode::kAll);
  j.SetEnabled("ea:01", false);
  j.SetEnabled(CustomId("c2.flac"), false);
  const std::string text = j.WriteSettings();
  Jukebox k;
  CHECK(k.ReadSettings(text + "garbage line\nea:02 = maybe\n= on\n"), "settings not read");
  k.SetTracks(Library(41, 3));
  CHECK(k.mode() == Mode::kAll, "mode %u", uint32_t(k.mode()));
  CHECK(!k.Find("ea:01")->enabled && !k.Find(CustomId("c2.flac"))->enabled && k.Find("ea:02")->enabled,
        "switches not restored");
  // A rescan that loses c2 and adds c3: c3 is on, and c2's switch is remembered when it comes back.
  auto lib = Library(41, 2);
  Track c3;
  c3.source = Source::kCustom;
  c3.id = CustomId("c3.flac");
  lib.push_back(c3);
  k.SetTracks(lib);
  CHECK(k.Find(CustomId("c3.flac"))->enabled, "new song off");
  k.SetTracks(Library(41, 3));
  CHECK(!k.Find(CustomId("c2.flac"))->enabled, "c2's switch lost across the rescan");
  Jukebox broken;
  CHECK(!broken.ReadSettings("\x01\x02 nonsense\n"), "damaged file read as settings");
  CHECK(broken.mode() == Mode::kNormal, "damaged file changed the mode");
}

void TestNamesAndIds() {
  std::printf("names: ids without extension, title fallback, placeholders, unicode kept\n");
  CHECK(CustomId("Twenty One Pilots\\The Contract.flac") == "custom:twenty one pilots/the contract", "%s",
        CustomId("Twenty One Pilots\\The Contract.flac").c_str());
  CHECK(CustomId("a/b.mp3") == CustomId("A/B.flac"), "converted file changes id");
  CHECK(TitleFromFileName("dir/My_Song  .flac") == "My Song", "[%s]", TitleFromFileName("dir/My_Song  .flac").c_str());
  CHECK(TitleFromFileName("Ünïcödé 曲.wav") == "Ünïcödé 曲", "[%s]", TitleFromFileName("Ünïcödé 曲.wav").c_str());
  Track t;
  t.path = "x/Long name with spaces and more.flac";
  FillMissingTags(t);
  CHECK(t.title == "Long name with spaces and more" && t.artist == kUnknownArtist && t.album == kUnknownAlbum,
        "%s/%s/%s", t.title.c_str(), t.artist.c_str(), t.album.c_str());
  CHECK(FormatRank(".flac") > FormatRank(".wav") && FormatRank(".wav") > FormatRank(".wma") && FormatRank(".mp3") == 0,
        "format ranks");
}

void TestInvalid() {
  std::printf("a song that fails is left out until a rescan; all failing -> silence, no spin\n");
  Jukebox j;
  j.SetTracks(Library(0, 3));
  j.SetMode(Mode::kCustom);
  for (int i = 0; i < 3; ++i) {
    const Track* t = j.Resolve(0);
    CHECK(t != nullptr, "song %d", i);
    if (t) j.MarkInvalid(t->id);
  }
  CHECK(j.Resolve(0) == nullptr, "an invalid song was given again");
}
}  // namespace

int main() {
  TestNormal();
  TestShuffle();
  TestCustom();
  TestAll();
  TestModeChange();
  TestRescanAndSettings();
  TestNamesAndIds();
  TestInvalid();
  std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
  return g_failures ? 1 : 0;
}
