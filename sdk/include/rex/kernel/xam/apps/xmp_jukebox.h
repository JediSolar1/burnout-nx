#pragma once
/**
 * burnout-nx (2026-11-30, the Jukebox mod, release 0.4.0): the Jukebox inside the console's music player.
 *
 * One music system: XmpApp (xmp_app.cpp) still plays the title's playlists the way 0.3.3 does, and asks this class at
 * each song the title starts which file to play (jukebox_core.h decides). With the Jukebox off (the `jukebox` key, set
 * from the mod's switch at start) Choose answers "as asked" and nothing here runs: the 0.3.3 behaviour exactly.
 *
 * The library: the title's songs as its playlists name them (eatrax\NN.wma, with the names the title gives XMP), and
 * the player's FLAC and WAV files under <root>/custom_tracks/ (any depth), read on a thread of their own at start and
 * on a rescan. The settings (mode, song switches) are <root>/config/jukebox.ini, written at each change.
 */

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <rex/kernel/xam/apps/jukebox_core.h>

namespace rex {
namespace kernel {
namespace xam {
namespace apps {

struct JukeboxSong {
  bool as_asked = true;   // play what the title asked for (the Jukebox off, or NORMAL)
  bool silence = false;   // no eligible song: the player parks (idle, no notice) until the Jukebox changes
  bool host = false;      // path is a file of the host (a custom song), else a title path
  std::string path, id, title, artist, album;
  jukebox::Source source = jukebox::Source::kOriginal;
  int requested = -1;     // the title's song number it asked for (eatrax\NN), -1 when not one of those
};

struct JukeboxView {
  bool enabled = false;
  jukebox::Mode mode = jukebox::Mode::kNormal;
  std::vector<jukebox::Track> tracks;  // originals first (by number), then custom songs (by artist, title)
  std::string current;                 // the id playing (or paused), "" when none
  bool playing = false, paused = false, parked = false;
  bool scanning = false;
  std::string custom_folder;           // where custom songs are read from, as the player sees it
  uint32_t custom_found = 0, custom_skipped = 0;
  std::vector<std::string> skipped;    // "file: why", for the page and the log
};

class XmpJukebox {
 public:
  static XmpJukebox& Get();

  bool enabled() const;
  // The app, at start, when the mod is on: the mod's folder (UTF-8). Reads the settings, starts the library scan.
  void Configure(const std::string& root);

  // XmpApp, as the title makes its playlists: one of the title's songs (its playlist's file and the names it gives).
  void AddOriginal(const std::string& title_path, const std::string& title, const std::string& artist,
                   const std::string& album);
  // XmpApp, under its lock, when the title starts a song (title_path: the playlist's file).
  JukeboxSong Choose(const std::string& title_path);
  // XmpApp: the song chosen last did not load (it is left out until a rescan).
  void SongFailed(const std::string& id, const std::string& why);
  // XmpApp: what plays now, for the page.
  void SetPlayerState(bool playing, bool paused, bool parked);
  void ClearCurrent();
  // XmpApp, after a change: may the song playing go on; is there any song to play in the mode.
  bool CurrentEligible() const;
  bool HasEligible() const;

  // The page (any thread).
  JukeboxView View();
  void SetMode(jukebox::Mode mode);
  void SetEnabled(const std::string& id, bool on);
  void Rescan();

  // XmpApp registers what to do after a change that may concern the song playing (a mode or a switch): replace a
  // song that is no longer eligible, or start one when the player was parked for lack of songs.
  void SetChangeHook(std::function<void()> hook);
  // The app registers what to do when a song starts (its banner, its page): called on the thread that starts it.
  void SetSongObserver(std::function<void(const JukeboxSong&)> observer);
  void NotifySongStarted(const JukeboxSong& song);

  static int SongNumber(const std::string& title_path);  // eatrax\07.wma -> 7, else -1

 private:
  XmpJukebox() = default;
  void ScanMain();
  void SaveSettingsLocked();
  void PublishLibraryLocked();

  struct Scan;
  mutable std::mutex mutex_;
  bool enabled_ = false;
  std::string root_;
  jukebox::Jukebox jukebox_;
  std::vector<jukebox::Track> originals_;
  std::vector<jukebox::Track> customs_;
  std::vector<std::string> skipped_;
  uint32_t custom_found_ = 0;
  bool scanning_ = false;
  bool playing_ = false, paused_ = false, parked_ = false;
  std::function<void()> change_hook_;
  std::function<void(const JukeboxSong&)> observer_;
  std::shared_ptr<Scan> scan_;
};

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
