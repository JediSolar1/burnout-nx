#pragma once
/**
 * burnout-nx (2026-12-02, release 0.5.0): the music player's one question to the outside.
 *
 * XmpApp (xmp_app.cpp) plays the title's playlists. At each song the title starts it asks the chooser, when there is
 * one, which file to play; with none it plays what the title asked for. Until 0.4.2 the chooser was the Jukebox,
 * built in (xmp_jukebox.h); the Jukebox is now a plugin (plugins/jukebox) and this is what is left of it in the
 * program: a place to register a chooser, with no song logic of its own. The program registers one on a plugin's
 * behalf (app/src/burnout_plugins.cpp).
 */

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace rex {
namespace kernel {
namespace xam {
namespace apps {

struct XmpChoice {
  bool as_asked = true;   // play what the title asked for (no chooser, or the chooser says so)
  bool silence = false;   // nothing to play: the player parks (idle, no notice) until Changed()
  bool host = false;      // path is a file of the host (a plugin's own song), else a title path
  std::string path, id, title, artist, album;
  int requested = -1;     // the title's song number it asked for (eatrax\NN), -1 when not one of those
};

// A chooser's functions. Any may be empty. choose, current_eligible and has_eligible are called with the player's
// lock held: they must not call XmpChooser::Changed.
struct XmpChooserFunctions {
  std::function<void(int number, const std::string& title_path, const std::string& title, const std::string& artist,
                     const std::string& album)>
      on_original;
  std::function<XmpChoice(const std::string& title_path, int requested)> choose;
  std::function<void(const std::string& id, const std::string& why)> song_failed;
  std::function<void(bool playing, bool paused, bool parked)> player_state;
  std::function<bool()> current_eligible;
  std::function<bool()> has_eligible;
  std::function<void(const XmpChoice& song)> song_started;
};

// 0.5.1: what the player is doing, for a page that shows it. Times are of the song as it is heard (48 kHz out).
struct XmpMusicStatus {
  bool playing = false;      // the title's player is playing (a song may still be loading)
  bool paused = false;       // held: by the title (its own pause) or by Control(kPause)
  bool user_paused = false;  // held by Control(kPause)
  bool loaded = false;       // a song is open and decoding
  uint32_t elapsed_ms = 0;
  uint32_t duration_ms = 0;  // 0: not known
};
// What a page may ask of the player. There is no seek and no "previous" in the title's player: a chooser that wants
// "previous" asks for kNext and answers the title's next question with the earlier song.
enum class XmpControl { kNext = 1, kPause = 2, kResume = 3 };

class XmpChooser {
 public:
  static XmpChooser& Get();

  // 0.5.1: the player's state and its three controls (XmpApp gives them; empty until the player exists).
  XmpMusicStatus Status() const;
  bool Control(XmpControl what);
  void SetControlHooks(std::function<XmpMusicStatus()> status, std::function<bool(XmpControl)> control);

  // One chooser for the run. False when there is one already. The title's songs seen so far are told to it at once.
  bool Set(const std::string& owner, XmpChooserFunctions functions);
  // The owner's chooser is forgotten (its plugin failed to start): the title's songs as it asks for them again.
  void Clear(const std::string& owner);
  bool active() const;
  // Something changed for the chooser (a mode, a switch, its library): the player replaces a song that is no longer
  // eligible, or starts one when it was parked for lack of songs. Any thread, but not from inside choose,
  // current_eligible or has_eligible.
  void Changed();

  // ---- XmpApp ----
  // As the title makes its playlists: one of its songs (its playlist's file and the names it gives).
  void AddOriginal(const std::string& title_path, const std::string& title, const std::string& artist,
                   const std::string& album);
  // Under its lock, when the title starts a song (title_path: the playlist's file).
  XmpChoice Choose(const std::string& title_path);
  void SongFailed(const std::string& id, const std::string& why);
  void SetPlayerState(bool playing, bool paused, bool parked);
  bool CurrentEligible() const;
  bool HasEligible() const;
  void NotifySongStarted(const XmpChoice& song);
  // What to do at Changed().
  void SetChangeHook(std::function<void()> hook);

  static int SongNumber(const std::string& title_path);  // eatrax\07.wma -> 7, else -1

 private:
  XmpChooser() = default;
  struct Original {
    int number;
    std::string path, title, artist, album;
  };
  std::shared_ptr<const XmpChooserFunctions> Functions() const;

  mutable std::mutex mutex_;
  std::string owner_;
  std::shared_ptr<const XmpChooserFunctions> functions_;
  std::vector<Original> originals_;
  std::function<void()> change_hook_;
  std::function<XmpMusicStatus()> status_hook_;
  std::function<bool(XmpControl)> control_hook_;
};

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
