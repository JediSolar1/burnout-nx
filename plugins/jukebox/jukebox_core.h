#pragma once
/**
 * burnout-nx (2026-11-30, the Jukebox mod, release 0.4.0; 2026-12-02, 0.5.0: part of the Jukebox plugin, no longer of
 * the game's program): which song plays, without any file, audio or host work, so a PC test can drive it
 * (plugins/jukebox/jukebox_core_test.cpp). The plugin asks it at every song the game starts; the Jukebox page changes
 * its mode and its switches.
 *
 * The title still decides WHEN a song starts (its own rotation: a song's end, a skip, its pause and volume); the
 * Jukebox decides WHICH file is played then:
 *   NORMAL  the song the title asked for, always (the game's own EA Trax, its own on/off switches and shuffle).
 *   SHUFFLE the title's songs only, from a shuffled queue of the ones switched on in the Jukebox.
 *   CUSTOM  the player's own songs only (mods/jukebox/custom_tracks), shuffled. None on: silence, never the game's.
 *   ALL     both, one shuffled queue: every switched-on song once a round, whatever its source.
 * A queue plays every eligible song before it is shuffled again, and the first of a new round is never the song that
 * just played when there are two or more. Songs are known by stable ids ("ea:07", "custom:<folder/name>"), never by
 * their place in a list, so settings survive rescans.
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace jukebox {

enum class Mode : uint32_t { kNormal = 0, kShuffle = 1, kCustom = 2, kAll = 3 };
enum class Source : uint32_t { kOriginal = 0, kCustom = 1 };

inline const char* ModeName(Mode m) {
  switch (m) {
    case Mode::kShuffle: return "SHUFFLE";
    case Mode::kCustom: return "CUSTOM TRACKS";
    case Mode::kAll: return "ALL MUSIC";
    default: return "NORMAL";
  }
}
inline const char* ModeKey(Mode m) {
  switch (m) {
    case Mode::kShuffle: return "shuffle";
    case Mode::kCustom: return "custom";
    case Mode::kAll: return "all";
    default: return "normal";
  }
}
inline bool ParseMode(const std::string& text, Mode* out) {
  for (Mode m : {Mode::kNormal, Mode::kShuffle, Mode::kCustom, Mode::kAll}) {
    if (text == ModeKey(m)) {
      *out = m;
      return true;
    }
  }
  return false;
}

struct Track {
  std::string id;          // "ea:07" or "custom:<relative path without extension, lower case, / separators>"
  Source source = Source::kOriginal;
  int original = -1;       // the title's song number (its playlist's file eatrax\NN), for an original
  std::string path;        // what is opened: the title's path, or the custom file's full host path
  std::string title, artist, album;
  bool enabled = true;     // the Jukebox's switch (SHUFFLE, CUSTOM, ALL)
  bool valid = true;       // false: the file failed to open or decode (skipped until a rescan)
};

// ---- Custom-file names and metadata --------------------------------------------------------------------------------

// A custom file's extension, lower case, with its preference when two files share an id (higher wins): the lossless
// forms first.
inline int FormatRank(const std::string& ext) {
  if (ext == ".flac") return 3;
  if (ext == ".wav") return 2;
  if (ext == ".wma") return 1;
  return 0;  // not supported
}

inline std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
  return s;
}

// The id of a custom file from its path relative to custom_tracks/ ("Artist/Song.flac" -> "custom:artist/song").
// The extension is left out, so a song converted from one format to another keeps its settings.
inline std::string CustomId(std::string relative) {
  for (char& c : relative)
    if (c == '\\') c = '/';
  const size_t slash = relative.find_last_of('/');
  const size_t dot = relative.find_last_of('.');
  if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) relative.resize(dot);
  return "custom:" + Lower(relative);
}

// A title from a file name when the file has none: the name without its extension, underscores as spaces, trimmed.
inline std::string TitleFromFileName(std::string name) {
  const size_t slash = name.find_last_of("/\\");
  if (slash != std::string::npos) name = name.substr(slash + 1);
  const size_t dot = name.find_last_of('.');
  if (dot != std::string::npos && dot > 0) name.resize(dot);
  for (char& c : name)
    if (c == '_') c = ' ';
  const size_t a = name.find_first_not_of(" \t");
  const size_t b = name.find_last_not_of(" \t");
  return a == std::string::npos ? std::string("Untitled") : name.substr(a, b - a + 1);
}

constexpr const char* kUnknownArtist = "Unknown Artist";
constexpr const char* kUnknownAlbum = "Unknown Album";

inline void FillMissingTags(Track& t) {
  if (t.title.empty()) t.title = TitleFromFileName(t.path);
  if (t.artist.empty()) t.artist = kUnknownArtist;
  if (t.album.empty()) t.album = kUnknownAlbum;
}

// ---- The queue -----------------------------------------------------------------------------------------------------

// A shuffled round of song ids: each eligible song once, then a new round. Songs that stop being eligible leave the
// round; songs that become eligible join its remaining part at a random place.
class ShuffleQueue {
 public:
  // The next song of `eligible` (ids), "" when there is none. `last` is the song that played before it.
  std::string Next(const std::vector<std::string>& eligible, const std::string& last, std::mt19937& rng) {
    if (eligible.empty()) {
      round_.clear();
      pos_ = 0;
      return {};
    }
    if (!round_.empty()) Refresh(eligible, rng);
    if (pos_ >= round_.size()) NewRound(eligible, last, rng);
    return round_[pos_++];
  }
  void Clear() {
    round_.clear();
    pos_ = 0;
  }
  // The songs still to come in this round, in order (for the test and the log).
  std::vector<std::string> Remaining() const { return {round_.begin() + std::min(pos_, round_.size()), round_.end()}; }

 private:
  void NewRound(const std::vector<std::string>& eligible, const std::string& last, std::mt19937& rng) {
    round_ = eligible;
    std::shuffle(round_.begin(), round_.end(), rng);
    if (round_.size() > 1 && round_[0] == last) {
      std::uniform_int_distribution<size_t> pick(1, round_.size() - 1);
      std::swap(round_[0], round_[pick(rng)]);
    }
    pos_ = 0;
  }
  void Refresh(const std::vector<std::string>& eligible, std::mt19937& rng) {
    const std::unordered_set<std::string> now(eligible.begin(), eligible.end());
    std::unordered_set<std::string> in_round;
    std::vector<std::string> kept(round_.begin(), round_.begin() + std::min(pos_, round_.size()));
    for (const auto& id : kept) in_round.insert(id);
    std::vector<std::string> rest;
    for (size_t i = std::min(pos_, round_.size()); i < round_.size(); ++i) {
      in_round.insert(round_[i]);
      if (now.count(round_[i])) rest.push_back(round_[i]);
    }
    for (const auto& id : eligible) {
      if (in_round.count(id)) continue;
      std::uniform_int_distribution<size_t> at(0, rest.size());
      rest.insert(rest.begin() + at(rng), id);
    }
    pos_ = kept.size();
    kept.insert(kept.end(), rest.begin(), rest.end());
    round_ = std::move(kept);
  }
  std::vector<std::string> round_;
  size_t pos_ = 0;
};

// ---- The Jukebox ---------------------------------------------------------------------------------------------------

class Jukebox {
 public:
  explicit Jukebox(uint32_t seed = 0x4A42u) : rng_(seed) {}

  // The library: the title's songs and the custom ones, replaced as a whole (a rescan). Switches already set for an
  // id are kept; a song not seen before is switched on.
  void SetTracks(std::vector<Track> tracks) {
    for (auto& t : tracks) {
      auto it = switches_.find(t.id);
      if (it != switches_.end()) t.enabled = it->second;
    }
    tracks_ = std::move(tracks);
    index_.clear();
    for (size_t i = 0; i < tracks_.size(); ++i) index_[tracks_[i].id] = i;
  }
  const std::vector<Track>& tracks() const { return tracks_; }
  const Track* Find(const std::string& id) const {
    auto it = index_.find(id);
    return it == index_.end() ? nullptr : &tracks_[it->second];
  }
  Track* FindMutable(const std::string& id) {
    auto it = index_.find(id);
    return it == index_.end() ? nullptr : &tracks_[it->second];
  }
  const Track* Original(int number) const { return Find(OriginalId(number)); }
  static std::string OriginalId(int number) {
    // "ea:07" (written out by hand: the plugin has no printf on the Switch)
    std::string id = "ea:";
    if (number < 0) return id + "-";
    if (number < 10) id += '0';
    return id + std::to_string(number);
  }

  Mode mode() const { return mode_; }
  // The switch of a song (kept for ids not in the library too: a custom song taken out and put back keeps it).
  void SetEnabled(const std::string& id, bool on) {
    switches_[id] = on;
    if (Track* t = FindMutable(id)) t->enabled = on;
  }
  const std::unordered_map<std::string, bool>& switches() const { return switches_; }
  void SetSwitches(std::unordered_map<std::string, bool> s) {
    switches_ = std::move(s);
    for (auto& t : tracks_) {
      auto it = switches_.find(t.id);
      t.enabled = it == switches_.end() ? true : it->second;
    }
  }
  void MarkInvalid(const std::string& id) {
    if (Track* t = FindMutable(id)) t->valid = false;
  }

  bool Eligible(const Track& t, Mode m) const {
    if (!t.valid) return false;
    switch (m) {
      case Mode::kNormal: return t.source == Source::kOriginal;  // the title's own switches decide
      case Mode::kShuffle: return t.source == Source::kOriginal && t.enabled;
      case Mode::kCustom: return t.source == Source::kCustom && t.enabled;
      case Mode::kAll: return t.enabled;
    }
    return false;
  }
  std::vector<std::string> EligibleIds(Mode m) const {
    std::vector<std::string> ids;
    for (const auto& t : tracks_)
      if (Eligible(t, m)) ids.push_back(t.id);
    return ids;
  }

  // The title starts its song number `requested` (eatrax\NN). The song to play instead, or nullptr for silence (no
  // eligible song: the player parks, see XmpApp). NORMAL gives the asked song back whatever the Jukebox switches.
  const Track* Resolve(int requested) {
    const Track* t = nullptr;
    if (mode_ == Mode::kNormal) {
      t = Original(requested);
      if (t && !t->valid) t = nullptr;
    } else {
      const std::string id = queue_.Next(EligibleIds(mode_), current_, rng_);
      t = id.empty() ? nullptr : Find(id);
    }
    current_ = t ? t->id : std::string();
    return t;
  }

  // A mode change. True when the song playing may go on (it is eligible in the new mode, or nothing plays); false
  // when it must be replaced by the next eligible song.
  bool SetMode(Mode m) {
    if (m != mode_) queue_.Clear();
    mode_ = m;
    if (current_.empty()) return true;
    const Track* t = Find(current_);
    return t && Eligible(*t, m);
  }
  // After a switch change: whether the song playing may go on.
  bool CurrentStillEligible() const {
    if (current_.empty()) return true;
    const Track* t = Find(current_);
    return t && Eligible(*t, mode_);
  }

  const std::string& current() const { return current_; }
  void SetCurrent(std::string id) { current_ = std::move(id); }
  void ClearCurrent() { current_.clear(); }
  bool HasEligible() const { return !EligibleIds(mode_).empty() || mode_ == Mode::kNormal; }

  // ---- Settings text (mods/jukebox/config/jukebox.ini) ----
  //   mode = all
  //   ea:07 = off
  //   custom:artist/song = on
  // 0.5.0: `skip` leaves a song's line out (the game's own songs whose switch the game keeps itself, see the
  // plugin: EA TRAX and the Jukebox show one switch, the game's).
  template <typename Skip>
  std::string WriteSettings(Skip skip) const {
    std::string out = "# Jukebox mod settings (written by the game). mode: normal, shuffle, custom or all.\n";
    out += "mode = " + std::string(ModeKey(mode_)) + "\n";
    std::vector<std::string> ids;
    for (const auto& [id, on] : switches_)
      if (!skip(id)) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    for (const auto& id : ids) out += id + " = " + (switches_.at(id) ? "on" : "off") + "\n";
    return out;
  }
  std::string WriteSettings() const {
    return WriteSettings([](const std::string&) { return false; });
  }
  // Reads settings text; damaged lines are skipped. False when nothing usable was found.
  bool ReadSettings(const std::string& text) {
    bool any = false;
    std::unordered_map<std::string, bool> sw;
    size_t start = 0;
    while (start <= text.size()) {
      size_t end = text.find('\n', start);
      if (end == std::string::npos) end = text.size();
      std::string line = text.substr(start, end - start);
      start = end + 1;
      if (!line.empty() && line.back() == '\r') line.pop_back();
      const size_t hash = line.find('#');
      if (hash != std::string::npos) line.resize(hash);
      const size_t eq = line.find('=');
      if (eq == std::string::npos) continue;
      auto trim = [](std::string s) {
        const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
      };
      const std::string key = trim(line.substr(0, eq)), value = Lower(trim(line.substr(eq + 1)));
      if (key.empty()) continue;
      if (key == "mode") {
        Mode m;
        if (ParseMode(value, &m)) {
          mode_ = m;
          any = true;
        }
      } else if ((key.rfind("ea:", 0) == 0 || key.rfind("custom:", 0) == 0) && (value == "on" || value == "off")) {
        sw[key] = value == "on";
        any = true;
      }
    }
    SetSwitches(std::move(sw));
    return any;
  }

 private:
  std::vector<Track> tracks_;
  std::unordered_map<std::string, size_t> index_;
  std::unordered_map<std::string, bool> switches_;
  Mode mode_ = Mode::kNormal;
  ShuffleQueue queue_;
  std::string current_;
  std::mt19937 rng_;
};

}  // namespace jukebox
