#pragma once
/**
 * burnout-nx (2026-11-29, release 0.3.3): the state of the console's music player for a title's playlists, without
 * any file, audio or kernel work, so a host test can drive it (sdk/tests/xmp_title_player_test.cpp). XmpApp
 * (xmp_app.cpp) asks it what each XMP call does and carries the answer out: start or stop a song, broadcast
 * XN_XMP_STATECHANGED.
 *
 * Rules kept here (each one is what the title can see):
 * - A state change notification is sent when the state changes, and on every play and stop. XMPContinue and
 *   XMPPause on a player already in that state change nothing and send nothing. (Burnout Revenge calls XMPContinue
 *   every frame on some screens; each idle notification made it start its next song.)
 * - At a song's end the next song comes from the playback behaviour (in order or shuffled, no immediate repeat when
 *   there is more than one song), or the player goes idle at the playlist's end when the repeat mode is "no repeat".
 * - A song that cannot be read or decoded ends like a played song, but only after a delay that doubles with each
 *   failure in a row (2 s up to 60 s), so a title that asks for its next song at every end cannot spin on files
 *   that are missing.
 */

#include <cstddef>
#include <cstdint>

namespace rex {
namespace kernel {
namespace xam {
namespace apps {

class XmpTitlePlayer {
 public:
  enum class State : uint32_t { kIdle = 0, kPlaying = 1, kPaused = 2 };
  static constexpr uint32_t kPlaybackModeInOrder = 0;
  static constexpr uint32_t kPlaybackModeShuffle = 1;
  static constexpr uint32_t kRepeatModePlaylist = 0;
  static constexpr uint32_t kRepeatModeNoRepeat = 1;

  // What a call asks of the caller.
  struct Effects {
    bool notify = false;      // broadcast XN_XMP_STATECHANGED with state()
    bool start_song = false;  // start song() of the playlist (from its beginning)
    bool stop_song = false;   // stop what is playing or loading
  };

  void SetBehavior(uint32_t playback_mode, uint32_t repeat_mode) {
    playback_mode_ = playback_mode;
    repeat_mode_ = repeat_mode;
  }
  uint32_t playback_mode() const { return playback_mode_; }
  uint32_t repeat_mode() const { return repeat_mode_; }

  // A playlist of song_count songs played from song index (out of range: its first song).
  Effects Play(size_t song_count, int index) {
    Effects e;
    e.notify = true;
    e.stop_song = true;
    song_count_ = song_count;
    if (!song_count) {  // nothing to play: idle, so a title waiting for the end is told at once
      state_ = State::kIdle;
      song_ = 0;
      return e;
    }
    song_ = (index >= 0 && size_t(index) < song_count) ? index : 0;
    state_ = State::kPlaying;
    e.start_song = true;
    return e;
  }

  Effects Pause() {
    Effects e;
    if (state_ == State::kPlaying) {
      state_ = State::kPaused;
      e.notify = true;
    }
    return e;
  }

  Effects Continue() {
    Effects e;
    if (state_ == State::kPaused) {
      state_ = State::kPlaying;
      e.notify = true;
    }
    return e;
  }

  // Always notifies (as before): a title that stops to skip a song waits for the idle notification.
  Effects Stop() {
    Effects e;
    e.notify = true;
    e.stop_song = true;
    state_ = State::kIdle;
    song_ = 0;
    song_count_ = 0;
    return e;
  }

  // 0.4.0 (the Jukebox): the song the title started has nothing to play (no eligible song in the Jukebox's mode). The
  // player goes idle without a notice, so the title, which asks for its next song at an idle notice, does not spin;
  // XmpApp sends that notice once the Jukebox has songs again.
  void Park() {
    state_ = State::kIdle;
    song_ = 0;
    song_count_ = 0;
  }

  // The title's next/previous song of the playlist played (XMPNext/XMPPrevious).
  Effects Step(int delta) {
    Effects e;
    if (!song_count_) return e;
    const int count = int(song_count_);
    song_ = ((song_ + delta) % count + count) % count;
    state_ = State::kPlaying;
    e.notify = true;
    e.stop_song = true;
    e.start_song = true;
    return e;
  }

  // The song playing came to its end (played, or given up on after a failure). random: any 32-bit number.
  Effects SongEnded(uint32_t random) {
    Effects e;
    if (state_ != State::kPlaying || !song_count_) return e;
    const int count = int(song_count_);
    int next = song_ + 1;
    if (playback_mode_ == kPlaybackModeShuffle && count > 1) {
      next = int(random % uint32_t(count - 1));  // any song but the one that ended
      if (next >= song_) ++next;
    } else if (next >= count) {
      if (repeat_mode_ == kRepeatModeNoRepeat) {
        state_ = State::kIdle;
        song_ = 0;
        e.notify = true;
        e.stop_song = true;
        return e;
      }
      next = 0;
    }
    song_ = next;
    e.stop_song = true;
    e.start_song = true;
    return e;
  }

  // The wait before a song that failed to load counts as ended, by the failures in a row (1 = the first).
  static uint32_t FailureDelayMs(uint32_t failures_in_a_row) {
    if (failures_in_a_row == 0) return 0;
    const uint32_t shift = failures_in_a_row - 1 < 5 ? failures_in_a_row - 1 : 5;
    const uint32_t ms = 2000u << shift;  // 2, 4, 8, 16, 32, 64 s
    return ms < 60000u ? ms : 60000u;
  }

  State state() const { return state_; }
  int song() const { return song_; }
  size_t song_count() const { return song_count_; }

 private:
  State state_ = State::kIdle;
  size_t song_count_ = 0;
  int song_ = 0;
  uint32_t playback_mode_ = kPlaybackModeInOrder;
  uint32_t repeat_mode_ = kRepeatModePlaylist;
};

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
