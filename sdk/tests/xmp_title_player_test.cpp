// Host test of the XMP title player state (sdk/include/rex/kernel/xam/apps/xmp_title_player.h, release 0.3.3) driven
// by a model of Burnout Revenge's own EA Trax manager, so the two are checked together the way the game uses them.
//
// The game model repeats the manager's logic as read from the executable (docs/burnout-notes.md, "EA Trax"): 41
// one-song title playlists; a per-song on/off flag (bit 0 of the table at 0x828465E0) and a shuffle switch (byte
// +53); an eligible list it shuffles itself (no song first that was next before); one XNotifyGetNext a frame, and
// XMPGetStatus only on XN_XMP_STATECHANGED; at idle the next eligible song (sub_822CB4F0, sub_822BF560); the skip
// (sub_822AD778: XMPStop, then the idle notification starts the next one); the pause menu (sub_822B3848 /
// sub_822ADD90: XMPPause only when the playback controller reads 1; sub_822ADE70: XMPContinue). It is a model: a
// detail of the game it leaves out is not tested here.
//
//   clang++ -O2 -std=c++20 -I sdk/include sdk/tests/xmp_title_player_test.cpp -o out/tools/xmp_title_player_test.exe
//   xmp_title_player_test
#include <rex/kernel/xam/apps/xmp_title_player.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <set>
#include <string>
#include <vector>

using rex::kernel::xam::apps::XmpTitlePlayer;
using State = XmpTitlePlayer::State;

namespace {

int g_failures = 0;
#define CHECK(cond, ...)                                       \
  do {                                                         \
    if (!(cond)) {                                             \
      ++g_failures;                                            \
      std::printf("  FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
      std::printf(__VA_ARGS__);                                \
      std::printf("\n");                                       \
    }                                                          \
  } while (0)

// The XMP side as XmpApp runs it: one title playlist of one song per file (Burnout's way), a song "playing" for a
// number of frames, a load that may fail (then given up on after FailureDelayMs), the notification queue.
struct Xmp {
  XmpTitlePlayer player;
  int playlist = -1;            // the active playlist (= the song file), -1 none
  int64_t frames_left = 0;      // of the song playing
  int64_t fail_frames = -1;     // >= 0: the song did not load; counts down while playing
  uint32_t failures_in_a_row = 0;
  std::deque<uint32_t> notifications;  // XN_XMP_STATECHANGED states
  std::vector<int> started;            // songs started, in order
  std::set<int> missing;               // files that do not load
  int64_t song_frames = 1000;          // length of every song
  std::minstd_rand random{12345};
  int notifications_sent = 0;

  void Apply(const XmpTitlePlayer::Effects& e) {
    if (e.start_song) {
      started.push_back(playlist);
      if (missing.count(playlist)) {
        // 0.3.2: a song that did not load stayed "playing" in silence for ever.
        fail_frames = g_control ? INT64_MAX
                                : int64_t(XmpTitlePlayer::FailureDelayMs(++failures_in_a_row) * 187.5 / 1000.0);
        frames_left = 0;
      } else {
        failures_in_a_row = 0;
        fail_frames = -1;
        frames_left = song_frames;
      }
    } else if (e.stop_song) {
      frames_left = 0;
      fail_frames = -1;
    }
    if (e.notify) {
      notifications.push_back(uint32_t(player.state()));
      ++notifications_sent;
    }
  }
  void Play(int song) {
    playlist = song;
    Apply(player.Play(1, 0));
  }
  void Stop() {
    playlist = -1;
    Apply(player.Stop());
  }
  void Pause() { Apply(player.Pause()); }
  void Continue() {
    auto e = player.Continue();
    if (g_control) e.notify = true;  // 0.3.2: every XMPContinue broadcast the state
    Apply(e);
  }
  static inline bool g_control = false;  // "control": the 0.3.2 behaviours, which the tests must catch
  // XMPGetPlaybackController: 0, the title's music in control (xmp_app.cpp; 0.3.3's 1 greyed out MUSIC VOLUME).
  uint32_t Controller() const { return 0; }
  // One audio frame.
  void Frame() {
    if (player.state() != State::kPlaying) return;
    if (fail_frames >= 0) {
      if (--fail_frames <= 0) {
        fail_frames = -1;
        Apply(player.SongEnded(random()));
      }
    } else if (frames_left > 0 && --frames_left == 0) {
      Apply(player.SongEnded(random()));
    }
  }
};

// The game's EA Trax manager (model).
struct Game {
  Xmp& xmp;
  uint8_t flags[41] = {};
  bool shuffle = true;
  std::vector<int> order;  // eligible songs (this+192)
  uint32_t pos = 0;        // this+740
  int mode = 0;            // this+20: 0 none, 1 EA Trax, 2 one song chosen
  int chosen = 0;          // this+744
  bool paused = false;     // this+24
  bool overridden = false; // this+25
  bool force_idle = false; // this+756
  std::minstd_rand random{777};

  explicit Game(Xmp& x) : xmp(x) {
    std::fill(std::begin(flags), std::end(flags), uint8_t(1));
    // sub_822AD590: XMPSetPlaybackBehavior(in order, no repeat), as the game sets it at start-up.
    xmp.player.SetBehavior(XmpTitlePlayer::kPlaybackModeInOrder, XmpTitlePlayer::kRepeatModeNoRepeat);
  }

  void Shuffle() {  // sub_822AE210 + the swap of sub_822BF618 / sub_822AE530
    if (!shuffle || order.size() <= 1) return;
    const int before = order[std::min<size_t>(pos, order.size() - 1)];
    std::shuffle(order.begin(), order.end(), random);
    if (order.size() > 2 && order[0] == before) std::swap(order[0], order[order.size() - 2]);
  }
  void Rebuild() {  // sub_822BF618
    order.clear();
    for (int i = 0; i < 41; ++i)
      if (flags[i] & 1) order.push_back(i);
    if (order.empty() && mode != 0) {
      mode = 0;
      xmp.Stop();
    }
    Shuffle();
    pos = 0;
  }
  void PlayNext() {  // sub_822BF560
    int song;
    bool ok = true;
    if (mode == 2) {
      song = chosen;
    } else {
      ok = !order.empty();
      song = ok ? order[pos] : 0;
    }
    if (!ok) return;
    xmp.Play(song);
    if (mode != 2) {  // sub_822AE5C0
      if (pos + 1 < order.size()) {
        ++pos;
      } else {
        Shuffle();
        pos = 0;
      }
    }
    mode = 1;
  }
  void Frame() {  // sub_822CB4F0 (one notification a frame)
    bool have = false;
    uint32_t status = 0;
    if (!xmp.notifications.empty()) {
      xmp.notifications.pop_front();
      status = uint32_t(xmp.player.state());  // XMPGetStatus
      have = true;
    } else if (force_idle) {
      force_idle = false;
      status = 0;
      have = true;
    }
    if (!have) return;
    if (status == 0) {
      if (overridden) return;
      if (mode == 1) {
        if (!order.empty()) {
          PlayNext();
        } else {
          mode = 0;
          xmp.Stop();
        }
      } else if (mode == 2) {
        PlayNext();
      }
    } else if (status == 1) {
      paused = false;
    } else if (status == 2) {
      paused = true;
    }
  }
  void Skip() {  // sub_822AD778
    if (paused) return;
    if (mode == 0) {
      force_idle = true;
    } else {
      mode = 0;
      xmp.Stop();
    }
    mode = 1;
  }
  void PauseMenu() {  // sub_822B3848 -> sub_822ADD90 with this+776 = 1: pauses only the user's own music
    if (xmp.Controller() == 1) xmp.Pause();
  }
  void PauseForScreen() { xmp.Pause(); }  // sub_822ADD90 with this+776 = 2 (XMPPause and the override)
  void ResumeFromPause() { xmp.Continue(); }  // sub_822B3990 -> sub_822ADE70
  void Boot() {        // profile loaded: rebuild and play (sub_821EBD98)
    Rebuild();
    if (mode == 0) PlayNext();
  }
};

void Run(Xmp& xmp, Game& game, int64_t frames, bool continue_every_frame = false) {
  for (int64_t i = 0; i < frames; ++i) {
    xmp.Frame();
    if (continue_every_frame) xmp.Continue();  // what the game does on some screens (xmp_trace1)
    game.Frame();
  }
}

void TestShuffleRotation() {
  std::printf("shuffle: rotation through all songs, no immediate repeat\n");
  Xmp xmp;
  Game game(xmp);
  game.Boot();
  Run(xmp, game, 1000 * 82 + 500);  // 82 songs
  CHECK(xmp.started.size() >= 82, "%zu songs started", xmp.started.size());
  for (size_t i = 1; i < xmp.started.size(); ++i)
    CHECK(xmp.started[i] != xmp.started[i - 1], "song %d twice in a row at %zu", xmp.started[i], i);
  std::set<int> first41(xmp.started.begin(), xmp.started.begin() + 41);
  CHECK(first41.size() == 41, "the first 41 songs are %zu different ones", first41.size());
  CHECK(xmp.started[0] != xmp.started[1] && xmp.started[1] != xmp.started[2], "variety at start");
}

void TestSequential() {
  std::printf("in order: the eligible songs one after another, then again from the first\n");
  Xmp xmp;
  Game game(xmp);
  game.shuffle = false;
  game.Boot();
  Run(xmp, game, 1000 * 45 + 500);
  CHECK(xmp.started.size() >= 45, "%zu songs started", xmp.started.size());
  for (size_t i = 0; i < 45 && i < xmp.started.size(); ++i)
    CHECK(xmp.started[i] == int(i % 41), "song %zu was %d", i, xmp.started[i]);
}

void TestDisabledTracks() {
  std::printf("per-song switches: switched-off songs are never played\n");
  Xmp xmp;
  Game game(xmp);
  for (int i = 0; i < 41; ++i) game.flags[i] = (i % 3 == 0) ? 1 : 0;  // 14 songs on
  game.Boot();
  Run(xmp, game, 1000 * 30 + 500);
  CHECK(!xmp.started.empty(), "nothing played");
  for (int s : xmp.started) CHECK(s % 3 == 0, "song %d is switched off", s);
  std::set<int> seen(xmp.started.begin(), xmp.started.end());
  CHECK(seen.size() == 14, "%zu of the 14 songs played in 30 ends", seen.size());
}

void TestOneTrack() {
  std::printf("one song on: it plays again at each end, nothing hangs\n");
  Xmp xmp;
  Game game(xmp);
  std::fill(std::begin(game.flags), std::end(game.flags), uint8_t(0));
  game.flags[7] = 1;
  game.Boot();
  Run(xmp, game, 1000 * 5 + 500);
  CHECK(xmp.started.size() == 6, "%zu starts", xmp.started.size());
  for (int s : xmp.started) CHECK(s == 7, "song %d", s);
}

void TestEmptyPlaylist() {
  std::printf("every song off: silence, no song started, no spinning\n");
  Xmp xmp;
  Game game(xmp);
  std::fill(std::begin(game.flags), std::end(game.flags), uint8_t(0));
  game.Boot();
  Run(xmp, game, 20000);
  CHECK(xmp.started.empty(), "%zu starts", xmp.started.size());
  CHECK(xmp.notifications_sent <= 1, "%d notifications", xmp.notifications_sent);
  // Songs switched off while one plays (the EA Trax menu): the song in hand ends, then the game stops.
  Xmp xmp2;
  Game game2(xmp2);
  game2.Boot();
  Run(xmp2, game2, 100);
  std::fill(std::begin(game2.flags), std::end(game2.flags), uint8_t(0));
  game2.Rebuild();
  Run(xmp2, game2, 5000);
  CHECK(xmp2.player.state() == State::kIdle, "state %u", uint32_t(xmp2.player.state()));
  CHECK(xmp2.started.size() == 1, "%zu starts", xmp2.started.size());
}

void TestPauseResume() {
  std::printf("pause: the pause menu leaves the music playing; a pausing screen pauses it and it continues where it was\n");
  Xmp xmp;
  Game game(xmp);
  game.Boot();
  Run(xmp, game, 300);
  const int song = xmp.started.back();
  const int64_t left = xmp.frames_left;
  game.PauseMenu();  // the title's own music: the pause menu leaves it playing
  CHECK(xmp.player.state() == State::kPlaying, "the pause menu paused the title's music");
  game.PauseForScreen();
  Run(xmp, game, 2000);  // longer than the rest of the song: a paused song does not end
  CHECK(xmp.player.state() == State::kPaused, "state %u", uint32_t(xmp.player.state()));
  CHECK(xmp.frames_left == left, "the paused song moved on (%lld -> %lld)", (long long)left, (long long)xmp.frames_left);
  game.ResumeFromPause();
  Run(xmp, game, 10);
  CHECK(xmp.player.state() == State::kPlaying, "state %u", uint32_t(xmp.player.state()));
  CHECK(xmp.started.back() == song && xmp.started.size() == 1, "the song started again or changed");
  // Restart and results are screens of the game that call nothing of XMP: the song plays on through them.
  Run(xmp, game, 500);
  CHECK(xmp.started.size() == 1, "%zu starts", xmp.started.size());
}

void TestContinueEveryFrame() {
  std::printf("XMPContinue every frame (some screens): no notification, so no extra song\n");
  Xmp xmp;
  Game game(xmp);
  game.Boot();
  Run(xmp, game, 1000 * 3 + 500, /*continue_every_frame=*/true);
  CHECK(xmp.started.size() == 4, "%zu starts in 3.5 songs", xmp.started.size());
  CHECK(xmp.notifications_sent == 4 + 3, "%d notifications", xmp.notifications_sent);
}

void TestSkip() {
  std::printf("skip: each one starts a different song\n");
  Xmp xmp;
  Game game(xmp);
  game.Boot();
  for (int i = 0; i < 10; ++i) {
    Run(xmp, game, 50);
    game.Skip();
  }
  Run(xmp, game, 5);
  CHECK(xmp.started.size() == 11, "%zu starts", xmp.started.size());
  for (size_t i = 1; i < xmp.started.size(); ++i)
    CHECK(xmp.started[i] != xmp.started[i - 1], "song %d twice in a row", xmp.started[i]);
}

void TestMissingTracks() {
  std::printf("missing files: skipped after a wait, no spinning, the others play\n");
  Xmp xmp;
  Game game(xmp);
  for (int i = 0; i < 41; ++i)
    if (i % 2) xmp.missing.insert(i);
  game.Boot();
  Run(xmp, game, int64_t(187.5 * 600));  // ten minutes
  int good = 0;
  for (int s : xmp.started) good += xmp.missing.count(s) ? 0 : 1;
  CHECK(good >= 20, "%d good songs played in ten minutes", good);
  // Every file missing: a bounded number of tries.
  Xmp all;
  Game game2(all);
  for (int i = 0; i < 41; ++i) all.missing.insert(i);
  game2.Boot();
  Run(all, game2, int64_t(187.5 * 600));
  CHECK(all.started.size() >= 5 && all.started.size() <= 16, "%zu tries in ten minutes", all.started.size());
  CHECK(XmpTitlePlayer::FailureDelayMs(1) == 2000 && XmpTitlePlayer::FailureDelayMs(2) == 4000 &&
            XmpTitlePlayer::FailureDelayMs(6) == 60000 && XmpTitlePlayer::FailureDelayMs(40) == 60000,
        "delays %u %u %u", XmpTitlePlayer::FailureDelayMs(1), XmpTitlePlayer::FailureDelayMs(2),
        XmpTitlePlayer::FailureDelayMs(6));
}

void TestPlayerRules() {
  std::printf("player rules: idle controller, no-repeat end, repeat, shuffle in a multi-song playlist\n");
  XmpTitlePlayer p;
  CHECK(!p.Continue().notify && !p.Pause().notify, "a no-op notified");
  p.SetBehavior(XmpTitlePlayer::kPlaybackModeInOrder, XmpTitlePlayer::kRepeatModeNoRepeat);
  auto e = p.Play(3, 1);
  CHECK(e.start_song && e.notify && p.song() == 1, "play");
  e = p.SongEnded(0);
  CHECK(e.start_song && !e.notify && p.song() == 2, "next");
  e = p.SongEnded(0);
  CHECK(!e.start_song && e.notify && p.state() == State::kIdle, "end of a no-repeat playlist");
  p.SetBehavior(XmpTitlePlayer::kPlaybackModeInOrder, XmpTitlePlayer::kRepeatModePlaylist);
  p.Play(2, 1);
  e = p.SongEnded(0);
  CHECK(e.start_song && p.song() == 0, "repeat wraps");
  p.SetBehavior(XmpTitlePlayer::kPlaybackModeShuffle, XmpTitlePlayer::kRepeatModePlaylist);
  p.Play(5, 2);
  std::minstd_rand r(1);
  for (int i = 0; i < 200; ++i) {
    const int before = p.song();
    p.SongEnded(r());
    CHECK(p.song() != before && p.song() >= 0 && p.song() < 5, "shuffle %d -> %d", before, p.song());
  }
  p.Play(1, 0);
  e = p.SongEnded(r());
  CHECK(e.start_song && p.song() == 0, "a one-song shuffle playlist repeats its song");
  e = p.Play(0, 0);
  CHECK(!e.start_song && e.notify && p.state() == State::kIdle, "an empty playlist is idle at once");
  // 0.4.0: parked (the Jukebox has nothing to play): idle, no song, and nothing it does afterwards notifies.
  p.Play(3, 1);
  p.Park();
  CHECK(p.state() == State::kIdle && p.song_count() == 0, "park");
  CHECK(!p.Continue().notify && !p.Pause().notify && !p.SongEnded(0).notify, "a parked player notified");
  CHECK(p.Step(1).start_song == false, "next of nothing");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && std::string(argv[1]) == "control") {
    // Negative control: the 0.3.2 behaviours. Both tests must fail, which shows they reach what was changed.
    Xmp::g_control = true;
    TestContinueEveryFrame();
    TestMissingTracks();
    std::printf("control: %d failures (expected > 0)\n", g_failures);
    return g_failures ? 0 : 1;
  }
  TestPlayerRules();
  TestShuffleRotation();
  TestSequential();
  TestDisabledTracks();
  TestOneTrack();
  TestEmptyPlaylist();
  TestPauseResume();
  TestContinueEveryFrame();
  TestSkip();
  TestMissingTracks();
  std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
  return g_failures ? 1 : 0;
}
