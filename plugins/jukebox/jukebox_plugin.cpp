// burnout-nx Jukebox plugin (2026-12-02, release 0.5.0). Until 0.4.2 this code was part of the game's program
// (sdk/src/kernel/xam/apps/xmp_jukebox.cpp, app/src/burnout_jukebox.cpp, the JUKEBOX half of
// app/src/burnout_mod_pages.cpp); it is now a module of its own, built apart (plugins/build_plugin.py) and loaded from
// mods/jukebox/ at start. Without it the game plays its EA TRAX exactly as it does with no mods.
//
// What it does, all through the host's interface (plugins/include/bnx_plugin.h):
//  - music: the game still decides WHEN a song starts; the plugin answers WHICH file plays (jukebox_core.h: NORMAL,
//    SHUFFLE, CUSTOM TRACKS, ALL MUSIC), from the game's own songs and the player's FLAC and WAV files under
//    custom_tracks/ (any depth), read on a host task at start and on RESCAN;
//  - settings: config/jukebox.ini (the mode and the custom songs' switches), written at each change;
//  - the game's own songs' switches are the game's (EA TRAX in Driver Details): the plugin shows and changes that one
//    switch through the host and keeps no copy of it in its file when the host can reach the game's (0.5.0);
//  - the JUKEBOX page of Pause > Options: described here, drawn by the host;
//  - the song banner and the menus' TRAX box: when the plugin plays another song than the one the game asked for, the
//    asked song's three name pointers in the game's music manager are pointed at the playing song's names and put back
//    at the next song (see "The banner" below).
// 0.5.1: the page's plate is the game's own EA TRAX plate (the host draws it from the player's game files), and a
// media area beside it shows the song's time and takes three buttons: pause / play, previous and next. The game's
// player has no "previous": the plugin keeps the songs it chose and, for PREVIOUS, ends the song and answers the
// game's next question with the earlier one. There is no seek (the player cannot), so none is shown.
// 0.5.2: the page's panel layout (the list framed on the left, the chosen song's album cover, its names and the player
// on the right): A plays the chosen song, Y switches it on or off, X pause / play, LB / RB previous / next, ZL the
// playback mode. Covers are the player's own files, read only when a song is first chosen and kept decoded (a few):
//   - the game's songs: covers/ea_NN.jpg (or .png) in this mod's folder, NN the game's own song number (00 to 40);
//   - a custom song: a picture beside it with the same name (Song.jpg / Song.png, as tools/convert_tracks.py writes
//     from the song's embedded picture), else cover.jpg / folder.jpg / cover.png in its folder.
// No picture: the host's standalone EA disc (never a claim that a custom song is the game's). The small EA badge on a
// cover is for the game's own songs only. Nothing is fetched from a network.
#include <bnx_runtime.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "jukebox_core.h"

// The picture decoder (stb_image, public domain; JPEG and PNG only, no files opened by it, size limits below).
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ASSERT(x) ((void)0)
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "../../sdk/thirdparty/stb/stb_image.h"

namespace {

namespace jb = jukebox;

constexpr const char* kTracksFolder = "custom_tracks";
constexpr const char* kSettingsFile = "config/jukebox.ini";
constexpr int kGameSongs = 41;

struct RowText {
  std::string text, tag, value;
  uint32_t flags = 0;
};

struct State {
  explicit State(uint32_t seed) : jukebox(seed) {}
  bnx::Mutex mutex;  // everything below
  jb::Jukebox jukebox;
  std::vector<jb::Track> originals, customs;
  std::vector<std::string> skipped;
  bool scanning = false, scan_again = false;
  bool playing = false, paused = false, parked = false;
  // The game's own switch of each of its songs, once the host has told it (EA TRAX): then the game's is the one switch.
  bool game_switch_known[kGameSongs] = {};

  // The page's strings, valid from one view() to the next.
  std::vector<RowText> rows;
  std::vector<std::string> row_ids;  // the list rows' song ids
  std::string note, empty_text, card_line[3];
  const char* card_badge = "EA";
  const char* card_corner = nullptr;
  int songs = 0;
  // 0.5.1: the songs chosen, the newest last (for PREVIOUS), and the one the next choose() must answer with.
  std::vector<std::string> history;
  std::string force_id;
  // 0.5.2: the chosen row (BNX_PAGE_HIGHLIGHT), the panel's strings, a short message after a press.
  int highlight = 0;
  std::string panel_line[3], panel_note, flash;
  uint64_t flash_until = 0;
};

// 0.5.2: decoded covers (the drawing thread's only: view() is their one user, so no lock). The host keeps its own
// texture per key; these are kept so that the same key always has the same pixels.
struct Cover {
  std::string id;
  uint64_t key = 0;  // 0: no picture for this song
  uint32_t w = 0, h = 0;
  std::vector<uint8_t> rgba;
  uint64_t used = 0;
};
std::vector<Cover> g_covers;
uint64_t g_cover_clock = 0;
constexpr size_t kCoversKept = 12;
constexpr uint32_t kCoverSide = 320;          // decoded covers are scaled down to this at most (the host takes 512)
constexpr size_t kCoverFileMax = 6u << 20;   // a bigger picture file is not read
State* g = nullptr;
const BnxHost* H = nullptr;

std::string Upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

int OriginalNumber(const std::string& id) {  // "ea:07" -> 7, else -1
  if (id.size() != 5 || id.compare(0, 3, "ea:") != 0) return -1;
  if (id[3] < '0' || id[3] > '9' || id[4] < '0' || id[4] > '9') return -1;
  return (id[3] - '0') * 10 + (id[4] - '0');
}
bool GameSwitchKnown(const std::string& id) {
  const int n = OriginalNumber(id);
  return n >= 0 && n < kGameSongs && g->game_switch_known[n];
}

// ---- Settings --------------------------------------------------------------------------------------------------------

void SaveSettingsLocked() {
  // The game's songs whose switch the game keeps are not written: the game saves those with the player's profile.
  const std::string text = g->jukebox.WriteSettings([](const std::string& id) { return GameSwitchKnown(id); });
  if (!H->file_write(H, kSettingsFile, text.data(), text.size())) bnx::Log(BNX_LOG_WARN, "[jukebox] %s not written", kSettingsFile);
}

void PublishLibraryLocked() {
  std::vector<jb::Track> all = g->originals;
  all.insert(all.end(), g->customs.begin(), g->customs.end());
  // Keep what the player learnt about songs that failed.
  for (auto& t : all)
    if (const jb::Track* old = g->jukebox.Find(t.id); old && !old->valid && t.source == jb::Source::kOriginal) t.valid = false;
  g->jukebox.SetTracks(std::move(all));
}

void Reevaluate(void*) { H->music_reevaluate(H); }

// ---- The library scan (a host task) ----------------------------------------------------------------------------------

struct Listed {
  std::string path;  // relative to the plugin's folder: custom_tracks/Artist/Song.flac
};
void OnEntry(void* user, const char* relative_path, uint64_t, uint32_t is_dir) {
  if (!is_dir) static_cast<std::vector<Listed>*>(user)->push_back({relative_path});
}

std::string Extension(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  const size_t dot = path.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return {};
  return jb::Lower(path.substr(dot));
}

void ScanTask(void*) {
  for (;;) {
    const uint64_t start = H->time_ms(H);
    std::vector<Listed> files;
    H->dir_make(H, kTracksFolder);
    H->dir_list(H, kTracksFolder, 1, &OnEntry, &files);
    std::sort(files.begin(), files.end(), [](const Listed& a, const Listed& b) { return a.path < b.path; });

    struct Found {
      jb::Track track;
      int rank = 0;
      std::string shown;
    };
    std::vector<Found> found;
    std::vector<std::string> skipped;
    const size_t prefix = std::strlen(kTracksFolder) + 1;
    for (const Listed& file : files) {
      const std::string shown = file.path.size() > prefix ? file.path.substr(prefix) : file.path;  // Artist/Song.flac
      const std::string ext = Extension(file.path);
      const int rank = jb::FormatRank(ext);
      if (rank == 0 || ext == ".wma") {  // WMA is the game's own format; custom songs are FLAC or WAV
        if (ext != ".txt" && ext != ".md" && ext != ".ini" && ext != ".json")
          skipped.push_back(shown + ": not a supported format (FLAC or WAV; tools/convert_tracks converts others)");
        continue;
      }
      BnxTrackTags tags;
      char error[200];
      if (!H->track_probe(H, file.path.c_str(), &tags, error, sizeof(error))) {
        skipped.push_back(shown + ": " + error);
        continue;
      }
      Found f;
      f.rank = rank;
      f.shown = shown;
      f.track.id = jb::CustomId(shown);
      f.track.source = jb::Source::kCustom;
      f.track.path = file.path;
      f.track.title = tags.title;
      f.track.artist = tags.artist;
      f.track.album = tags.album;
      jb::FillMissingTags(f.track);
      if (f.track.title == "Untitled") f.track.title = jb::TitleFromFileName(shown);
      auto same = std::find_if(found.begin(), found.end(), [&](const Found& o) { return o.track.id == f.track.id; });
      if (same != found.end()) {  // the same song in two formats: the lossless one, the other skipped
        const bool replace = f.rank > same->rank;
        skipped.push_back((replace ? same->shown : shown) + ": the same song as another file; that one is played");
        if (replace) *same = std::move(f);
        continue;
      }
      found.push_back(std::move(f));
    }
    std::vector<jb::Track> customs;
    for (auto& f : found) customs.push_back(std::move(f.track));
    std::sort(customs.begin(), customs.end(), [](const jb::Track& a, const jb::Track& b) {
      return jb::Lower(a.artist + "\x01" + a.title) < jb::Lower(b.artist + "\x01" + b.title);
    });
    for (const auto& s : skipped) bnx::Log(BNX_LOG_WARN, "[jukebox] skipped %s", s.c_str());
    bnx::Log(BNX_LOG_INFO, "[jukebox] library: %u custom song(s) of %u file(s) in %s/%s, %u skipped, %u ms",
             unsigned(customs.size()), unsigned(files.size()), H->folder_display(H), kTracksFolder, unsigned(skipped.size()),
             unsigned(H->time_ms(H) - start));
    bool again;
    {
      bnx::Lock lock(g->mutex);
      g->customs = std::move(customs);
      g->skipped = std::move(skipped);
      PublishLibraryLocked();
      again = g->scan_again;
      g->scan_again = false;
      if (!again) g->scanning = false;
    }
    H->music_reevaluate(H);  // a player parked for lack of songs may play now
    if (!again) return;
  }
}

void Rescan() {
  {
    bnx::Lock lock(g->mutex);
    if (g->scanning) {
      g->scan_again = true;
      return;
    }
    g->scanning = true;
  }
  if (!H->task_run(H, &ScanTask, nullptr)) {
    bnx::Log(BNX_LOG_WARN, "[jukebox] the library task could not be started: no custom songs this run");
    bnx::Lock lock(g->mutex);
    g->scanning = false;
  }
}

// ---- The banner ------------------------------------------------------------------------------------------------------
// The game's music manager (0x8268748C) keeps, for each of its 41 songs, three pointers at +236 + 12 * n (title,
// artist, album). Checked before every write: the manager's song count (+732) is 41 and the pointers are the game's.

constexpr uint32_t kManager = 0x8268748C;
constexpr uint32_t kSongCount = 732;
constexpr uint32_t kNames = 236;
constexpr uint32_t kNameChars = 96;  // a name's room in our strings (UTF-16 units, the end included)

uint32_t g_strings = 0;      // 3 * kNameChars UTF-16 units of the game's memory, ours
int g_patched = -1;          // the song whose pointers are ours now
uint32_t g_saved[3] = {};    // its own pointers
bool g_manager_warned = false;

bool Ld32(uint32_t va, uint32_t* out) {
  uint8_t b[4];
  if (!H->guest_read(H, va, b, 4)) return false;
  *out = uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3];  // the game's memory is big-endian
  return true;
}
bool St32(uint32_t va, uint32_t v) {
  const uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
  return H->guest_write(H, va, b, 4) != 0;
}

bool ManagerReady() {
  uint32_t count = 0;
  if (!Ld32(kManager + kSongCount, &count) || count != uint32_t(kGameSongs)) return false;
  for (uint32_t n = 0; n < uint32_t(kGameSongs); ++n)
    for (uint32_t k = 0; k < 3; ++k) {
      uint32_t p = 0;
      if (!Ld32(kManager + kNames + 12 * n + 4 * k, &p)) return false;
      if (p != 0 && p < 0x40000000u) return false;  // (the game's strings live in its heaps, high addresses)
    }
  return true;
}

// UTF-8 to big-endian UTF-16 in our string slot k, cut to fit.
uint32_t PutName(int k, const std::string& utf8) {
  uint16_t units[kNameChars];
  size_t n = 0;
  const size_t room = kNameChars - 1;
  bool cut = false;
  for (size_t i = 0; i < utf8.size();) {
    uint32_t c = uint8_t(utf8[i]);
    size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!len || i + len > utf8.size()) {  // not UTF-8: shown as a question mark
      c = '?';
      len = 1;
    } else if (len > 1) {
      c &= 0xFFu >> (len + 1);
      for (size_t j = 1; j < len; ++j) c = c << 6 | (uint8_t(utf8[i + j]) & 0x3F);
    }
    i += len;
    const size_t need = c >= 0x10000 ? 2 : 1;
    if (n + need > room) {
      cut = true;
      break;
    }
    if (c >= 0x10000) {
      c -= 0x10000;
      units[n++] = uint16_t(0xD800 + (c >> 10));
      units[n++] = uint16_t(0xDC00 + (c & 0x3FF));
    } else {
      units[n++] = uint16_t(c);
    }
  }
  if (cut && n >= 3) {
    if (n > room - 3) n = room - 3;
    if (n && units[n - 1] >= 0xD800 && units[n - 1] < 0xDC00) --n;  // not half of a pair
    units[n++] = '.';
    units[n++] = '.';
    units[n++] = '.';
  }
  uint8_t bytes[kNameChars * 2];
  for (size_t i = 0; i < n; ++i) {
    bytes[i * 2] = uint8_t(units[i] >> 8);
    bytes[i * 2 + 1] = uint8_t(units[i]);
  }
  bytes[n * 2] = bytes[n * 2 + 1] = 0;
  const uint32_t at = g_strings + uint32_t(k) * kNameChars * 2;
  H->guest_write(H, at, bytes, uint32_t(n * 2 + 2));
  return at;
}

void RestoreBannerLocked() {
  if (g_patched < 0) return;
  const uint32_t slot = kManager + kNames + 12 * uint32_t(g_patched);
  for (uint32_t k = 0; k < 3; ++k) St32(slot + 4 * k, g_saved[k]);
  g_patched = -1;
}

// ---- The music chooser -------------------------------------------------------------------------------------------------

void OnOriginal(void*, int32_t number, const char* game_path, const char* title, const char* artist, const char* album) {
  if (number < 0) return;
  bnx::Lock lock(g->mutex);
  for (const auto& t : g->originals)
    if (t.original == number) return;
  jb::Track t;
  t.id = jb::Jukebox::OriginalId(number);
  t.source = jb::Source::kOriginal;
  t.original = number;
  t.path = game_path ? game_path : "";
  t.title = title ? title : "";
  t.artist = artist ? artist : "";
  t.album = album ? album : "";
  if (t.title.empty()) t.title = "EA Trax " + std::to_string(number + 1);
  if (t.artist.empty()) t.artist = jb::kUnknownArtist;
  if (t.album.empty()) t.album = jb::kUnknownAlbum;
  g->originals.push_back(std::move(t));
  std::sort(g->originals.begin(), g->originals.end(), [](const jb::Track& a, const jb::Track& b) { return a.original < b.original; });
  PublishLibraryLocked();
}

void Copy(char* dst, size_t room, const std::string& s) {
  const size_t n = std::min(room - 1, s.size());
  std::memcpy(dst, s.data(), n);
  dst[n] = 0;
}

void Choose(void*, const char*, BnxSongChoice* out) {
  bnx::Lock lock(g->mutex);
  const jb::Mode mode = g->jukebox.mode();
  const jb::Track* t = nullptr;
  bool forced = false;
  if (!g->force_id.empty()) {  // PREVIOUS: the earlier song, if it may still be played
    const jb::Track* f = g->jukebox.Find(g->force_id);
    g->force_id.clear();
    if (f && f->valid && f->enabled) {
      t = f;
      forced = true;
      g->jukebox.SetCurrent(f->id);
    }
  }
  if (!t) t = g->jukebox.Resolve(out->requested);
  if (!t) {
    if (mode == jb::Mode::kNormal) return;  // a song the library does not know: as asked
    out->as_asked = 0;
    out->silence = 1;
    bnx::Log(BNX_LOG_INFO, "[jukebox] mode %s: no eligible song; silence until the library or the switches change", jb::ModeName(mode));
    return;
  }
  out->as_asked = mode == jb::Mode::kNormal && !forced ? 1 : 0;
  if (g->history.empty() || g->history.back() != t->id) g->history.push_back(t->id);
  if (g->history.size() > 64) g->history.erase(g->history.begin());
  out->mod_file = t->source == jb::Source::kCustom ? 1 : 0;
  Copy(out->path, sizeof(out->path), t->path);
  Copy(out->id, sizeof(out->id), t->id);
  Copy(out->title, sizeof(out->title), t->title);
  Copy(out->artist, sizeof(out->artist), t->artist);
  Copy(out->album, sizeof(out->album), t->album);
  bnx::Log(BNX_LOG_INFO, "[jukebox] mode %s: the game asked for song %d, playing %s%s (%s / %s / %s)", jb::ModeName(mode),
           int(out->requested), t->id.c_str(), forced ? " (PREVIOUS)" : "", t->artist.c_str(), t->title.c_str(),
           t->album.c_str());
}

void OnSongFailed(void*, const char* id, const char* why) {
  if (!id || !*id) return;
  bnx::Lock lock(g->mutex);
  g->jukebox.MarkInvalid(id);
  g->skipped.push_back(std::string(id) + ": " + (why ? why : ""));
  bnx::Log(BNX_LOG_WARN, "[jukebox] %s left out until a rescan: %s", id, why ? why : "");
}

void OnPlayerState(void*, uint32_t playing, uint32_t paused, uint32_t parked) {
  bnx::Lock lock(g->mutex);
  g->playing = playing != 0;
  g->paused = paused != 0;
  g->parked = parked != 0;
  if (!playing && !paused && !parked) g->jukebox.ClearCurrent();
}

uint32_t CurrentEligible(void*) {
  bnx::Lock lock(g->mutex);
  return g->jukebox.CurrentStillEligible() ? 1 : 0;
}
uint32_t HasEligible(void*) {
  bnx::Lock lock(g->mutex);
  return g->jukebox.HasEligible() ? 1 : 0;
}

void OnSongStarted(void*, const BnxSongChoice* song) {
  bnx::Lock lock(g->mutex);
  RestoreBannerLocked();
  if (song->as_asked || song->requested < 0 || song->requested >= kGameSongs) return;
  if (!g_strings) {
    g_strings = H->guest_alloc(H, 3 * kNameChars * 2);
    if (!g_strings) return;
  }
  if (!ManagerReady()) {
    if (!g_manager_warned) bnx::Log(BNX_LOG_WARN, "[jukebox] the EA Trax manager is not where expected: the banner keeps the game's names");
    g_manager_warned = true;
    return;
  }
  const uint32_t slot = kManager + kNames + 12 * uint32_t(song->requested);
  for (uint32_t k = 0; k < 3; ++k)
    if (!Ld32(slot + 4 * k, &g_saved[k])) return;
  // The table's order: title, artist, album.
  St32(slot + 0, PutName(0, song->title));
  St32(slot + 4, PutName(1, song->artist));
  St32(slot + 8, PutName(2, song->album));
  g_patched = song->requested;
}

// The game's own switch of one of its songs (EA TRAX), told by the host whenever it changes and once at the start.
// The game's is the one switch: it is taken as it is, never written back (so the two cannot chase each other).
void OnOriginalEnabled(void*, int32_t number, uint32_t enabled) {
  if (number < 0 || number >= kGameSongs) return;
  bool changed, first;
  {
    bnx::Lock lock(g->mutex);
    const std::string id = jb::Jukebox::OriginalId(number);
    const auto& switches = g->jukebox.switches();
    const auto it = switches.find(id);
    const bool before = it == switches.end() ? true : it->second;
    first = !g->game_switch_known[number];
    g->game_switch_known[number] = true;
    changed = before != (enabled != 0);
    g->jukebox.SetEnabled(id, enabled != 0);
  }
  if (changed) {
    if (!first) bnx::Log(BNX_LOG_INFO, "[jukebox] ea:%02d %s (the game's EA TRAX switch)", int(number), enabled ? "on" : "off");
    H->task_run(H, &Reevaluate, nullptr);  // not from inside this callback
  }
}

const BnxMusicChooser kChooser = {uint32_t(sizeof(BnxMusicChooser)), &OnOriginal, &Choose, &OnSongFailed, &OnPlayerState,
                                  &CurrentEligible, &HasEligible, &OnSongStarted, &OnOriginalEnabled};

// ---- Changes from the page -----------------------------------------------------------------------------------------------

void SetMode(jb::Mode mode) {
  {
    bnx::Lock lock(g->mutex);
    if (mode == g->jukebox.mode()) return;
    const bool keep = g->jukebox.SetMode(mode);
    bnx::Log(BNX_LOG_INFO, "[jukebox] mode %s (the song playing %s)", jb::ModeName(mode),
             g->jukebox.current().empty() ? "none" : keep ? "goes on" : "is replaced");
    SaveSettingsLocked();
  }
  H->music_reevaluate(H);
}

void ToggleSong(const std::string& id) {
  bool on;
  int number;
  {
    bnx::Lock lock(g->mutex);
    const jb::Track* t = g->jukebox.Find(id);
    if (!t) return;
    on = !t->enabled;
    number = t->source == jb::Source::kOriginal ? t->original : -1;
  }
  // One of the game's songs: the game's own switch is the one changed (outside our lock: the host may tell us of the
  // change before it returns). Where the host cannot reach it, the Jukebox keeps the switch itself, as 0.4 did.
  bool game_took = false;
  if (number >= 0 && number < kGameSongs && BNX_HOST_HAS(H, set_original_enabled))
    game_took = H->set_original_enabled(H, number, on ? 1u : 0u) != 0;
  {
    bnx::Lock lock(g->mutex);
    if (game_took) g->game_switch_known[number] = true;
    g->jukebox.SetEnabled(id, on);
    bnx::Log(BNX_LOG_INFO, "[jukebox] %s %s%s", id.c_str(), on ? "on" : "off", game_took ? " (the game's EA TRAX switch)" : "");
    SaveSettingsLocked();
  }
  H->music_reevaluate(H);
}

// ---- The media buttons (0.5.1) -----------------------------------------------------------------------------------------

bool HasPlayer() { return BNX_HOST_HAS(H, music_status) && BNX_HOST_HAS(H, music_control); }

void PlayerPauseToggle() {
  BnxMusicStatus st{};
  st.size = uint32_t(sizeof(st));
  if (!HasPlayer() || !H->music_status(H, &st)) return;
  const bool done = H->music_control(H, st.user_paused ? BNX_MUSIC_RESUME : BNX_MUSIC_PAUSE) != 0;
  bnx::Log(BNX_LOG_INFO, "[jukebox] %s: %s", st.user_paused ? "PLAY" : "PAUSE", done ? "done" : "nothing to do (no song is playing)");
}

void PlayerNext() {
  if (!HasPlayer()) return;
  const bool done = H->music_control(H, BNX_MUSIC_NEXT) != 0;
  bnx::Log(BNX_LOG_INFO, "[jukebox] NEXT: %s", done ? "the song is ended; the game starts its next" : "nothing to do (no song is playing)");
}

void PlayerPrevious() {
  if (!HasPlayer()) return;
  std::string now, before;
  {
    bnx::Lock lock(g->mutex);
    if (g->history.size() < 2) {
      bnx::Log(BNX_LOG_INFO, "[jukebox] PREVIOUS: no earlier song in this run");
      return;
    }
    now = g->history.back();
    g->history.pop_back();
    before = g->history.back();
    g->history.pop_back();  // (choose() puts it back as the newest)
    g->force_id = before;
  }
  if (H->music_control(H, BNX_MUSIC_NEXT)) {
    bnx::Log(BNX_LOG_INFO, "[jukebox] PREVIOUS: %s again at the game's next song", before.c_str());
    return;
  }
  bnx::Lock lock(g->mutex);  // nothing was playing: as before the press
  g->force_id.clear();
  g->history.push_back(before);
  g->history.push_back(now);
  bnx::Log(BNX_LOG_INFO, "[jukebox] PREVIOUS: nothing to do (no song is playing)");
}

// ---- Covers (0.5.2) --------------------------------------------------------------------------------------------------

uint64_t Fnv(const std::string& s) {
  uint64_t h = 1469598103934665603ull;
  for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
  return h ? h : 1;
}

// The picture files to try for a song, in order.
std::vector<std::string> CoverPaths(const std::string& id, const std::string& path, int original) {
  std::vector<std::string> paths;
  if (original >= 0) {
    // (no snprintf: the plugin's C library has no stdio)
    const std::string name = std::string("covers/ea_") + char('0' + original / 10 % 10) + char('0' + original % 10);
    paths.push_back(std::string(name) + ".jpg");
    paths.push_back(std::string(name) + ".png");
    return paths;
  }
  (void)id;
  const size_t slash = path.find_last_of('/');
  const size_t dot = path.find_last_of('.');
  const std::string base = dot != std::string::npos && (slash == std::string::npos || dot > slash) ? path.substr(0, dot) : path;
  const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
  for (const char* ext : {".jpg", ".jpeg", ".png"}) paths.push_back(base + ext);
  for (const char* name : {"cover.jpg", "folder.jpg", "cover.png", "folder.png", "front.jpg"}) paths.push_back(dir + name);
  return paths;
}

// The decoded, scaled-down picture of a song (a miss is kept too, so a song without one costs nothing again).
const Cover& CoverFor(const std::string& id, const std::string& path, int original) {
  ++g_cover_clock;
  for (auto& c : g_covers)
    if (c.id == id) {
      c.used = g_cover_clock;
      return c;
    }
  if (g_covers.size() >= kCoversKept) {  // the least recently used goes (its key is not handed out again: see Fnv)
    auto old = std::min_element(g_covers.begin(), g_covers.end(), [](const Cover& a, const Cover& b) { return a.used < b.used; });
    g_covers.erase(old);
  }
  Cover c;
  c.id = id;
  c.used = g_cover_clock;
  for (const std::string& file : CoverPaths(id, path, original)) {
    void* data = nullptr;
    size_t size = 0;
    if (!H->file_read(H, file.c_str(), &data, &size) || !data) continue;
    int w = 0, h = 0, comp = 0;
    uint8_t* px = nullptr;
    if (size > 0 && size <= kCoverFileMax &&
        stbi_info_from_memory(static_cast<const stbi_uc*>(data), int(size), &w, &h, &comp) && w > 0 && h > 0 &&
        w <= 4096 && h <= 4096)
      px = stbi_load_from_memory(static_cast<const stbi_uc*>(data), int(size), &w, &h, &comp, 4);
    H->free(H, data);
    if (!px) {
      bnx::Log(BNX_LOG_WARN, "[jukebox] cover %s could not be read (%s): the EA placeholder is shown", file.c_str(),
               stbi_failure_reason() ? stbi_failure_reason() : "too big or not a picture");
      continue;
    }
    // Scaled down by area (box filter) to kCoverSide at most.
    const uint32_t side = uint32_t(std::max(w, h));
    const uint32_t ow = side > kCoverSide ? std::max(1u, uint32_t(uint64_t(w) * kCoverSide / side)) : uint32_t(w);
    const uint32_t oh = side > kCoverSide ? std::max(1u, uint32_t(uint64_t(h) * kCoverSide / side)) : uint32_t(h);
    c.rgba.assign(size_t(ow) * oh * 4, 0);
    for (uint32_t y = 0; y < oh; ++y) {
      const uint32_t y0 = y * uint32_t(h) / oh, y1 = std::max(y0 + 1, (y + 1) * uint32_t(h) / oh);
      for (uint32_t x = 0; x < ow; ++x) {
        const uint32_t x0 = x * uint32_t(w) / ow, x1 = std::max(x0 + 1, (x + 1) * uint32_t(w) / ow);
        uint32_t sum[4] = {};
        for (uint32_t sy = y0; sy < y1; ++sy)
          for (uint32_t sx = x0; sx < x1; ++sx)
            for (int k = 0; k < 4; ++k) sum[k] += px[(size_t(sy) * uint32_t(w) + sx) * 4 + k];
        const uint32_t n = (y1 - y0) * (x1 - x0);
        for (int k = 0; k < 4; ++k) c.rgba[(size_t(y) * ow + x) * 4 + k] = uint8_t(sum[k] / n);
      }
    }
    stbi_image_free(px);
    c.w = ow;
    c.h = oh;
    c.key = Fnv(id + "|" + file + "|" + std::to_string(size));
    bnx::Log(BNX_LOG_INFO, "[jukebox] cover for %s: %s (%dx%d, shown %ux%u)", id.c_str(), file.c_str(), w, h, ow, oh);
    break;
  }
  g_covers.push_back(std::move(c));
  return g_covers.back();
}

void Flash(const std::string& text) {  // under g->mutex
  g->flash = text;
  g->flash_until = H->time_ms(H) + 4000;
}

// A: the chosen song now (the song playing ends and the game's next question is answered with it, as PREVIOUS does).
void PlaySong(const std::string& id) {
  {
    bnx::Lock lock(g->mutex);
    const jb::Track* t = g->jukebox.Find(id);
    if (!t) return;
    if (!t->valid) {
      Flash("This song cannot be played (see the log).");
      return;
    }
    if (!t->enabled) {
      Flash("This song is switched OFF: press Y to switch it on first.");
      return;
    }
    g->force_id = id;
  }
  if (HasPlayer() && H->music_control(H, BNX_MUSIC_NEXT)) {
    bnx::Log(BNX_LOG_INFO, "[jukebox] PLAY SONG: %s next", id.c_str());
    return;
  }
  bnx::Lock lock(g->mutex);  // nothing playing now: it is the next song the game starts
  Flash("No song is playing now: this one starts with the game's next song.");
  bnx::Log(BNX_LOG_INFO, "[jukebox] PLAY SONG: %s at the game's next song (nothing is playing)", id.c_str());
}

// ---- The JUKEBOX page --------------------------------------------------------------------------------------------------

void PageViewLocked(BnxPageView* out, const Cover* cover);

void PageView(void*, BnxPageView* out) {
  // 0.5.2: the cover of the song the panel shows, read outside the lock (its file is read once, on this thread).
  std::string cover_id, cover_path;
  int cover_original = -1;
  {
    bnx::Lock lock(g->mutex);
    const auto& tracks = g->jukebox.tracks();
    const jb::Track* shown = nullptr;
    if (g->highlight >= 0 && g->highlight < int(tracks.size())) shown = &tracks[size_t(g->highlight)];
    else
      for (const auto& t : tracks)
        if ((g->playing || g->paused) && t.id == g->jukebox.current()) shown = &t;
    if (shown) {
      cover_id = shown->id;
      cover_path = shown->path;
      cover_original = shown->source == jb::Source::kOriginal ? shown->original : -1;
    }
  }
  const Cover* cover = cover_id.empty() ? nullptr : &CoverFor(cover_id, cover_path, cover_original);
  PageViewLocked(out, cover);
}

void PageViewLocked(BnxPageView* out, const Cover* cover) {
  bnx::Lock lock(g->mutex);
  const auto& tracks = g->jukebox.tracks();
  const jb::Mode mode = g->jukebox.mode();
  const std::string& current = g->jukebox.current();
  const bool sounding = g->playing || g->paused;

  g->rows.clear();
  g->row_ids.clear();
  const jb::Track* now = nullptr;
  int custom_on = 0, custom_all = 0;
  for (const auto& t : tracks) {
    RowText r;
    r.text = Upper(t.artist) + " / " + Upper(t.title);
    r.tag = t.source == jb::Source::kCustom ? "CUSTOM" : "EA TRAX";
    r.value = !t.valid ? "CAN'T PLAY" : t.enabled ? "ON" : "OFF";
    if (!t.valid) r.flags |= BNX_ROW_DIM;
    if (sounding && t.id == current) {
      r.flags |= BNX_ROW_MARK;
      now = &t;
    }
    if (t.source == jb::Source::kCustom) {
      ++custom_all;
      custom_on += t.enabled && t.valid;
    }
    g->rows.push_back(std::move(r));
    g->row_ids.push_back(t.id);
  }
  g->songs = int(tracks.size());
  RowText playback;
  playback.text = std::string("PLAYBACK:  ") + jb::ModeName(mode);
  playback.flags = BNX_ROW_SELECTOR;
  g->rows.push_back(std::move(playback));
  RowText rescan;
  rescan.text = g->scanning ? "RESCANNING..." : "RESCAN CUSTOM TRACKS";
  g->rows.push_back(std::move(rescan));

  g->note.clear();
  if (mode == jb::Mode::kNormal)
    g->note = "NORMAL: the game's own EA Trax rotation, with its own song switches and shuffle (Driver Details).";
  else if (mode == jb::Mode::kCustom && !custom_all)
    g->note = std::string("No custom tracks found. Add FLAC or WAV songs to ") + H->folder_display(H) + "/" + kTracksFolder + " and choose RESCAN.";
  else if (mode == jb::Mode::kCustom && !custom_on)
    g->note = "All custom tracks are switched off: switch one ON. The music stays silent until then.";
  else if (mode == jb::Mode::kShuffle)
    g->note = "SHUFFLE: the game's songs switched ON here or in EA TRAX, in a new random order each round.";
  else if (mode == jb::Mode::kAll)
    g->note = "ALL MUSIC: every song switched ON, game and custom, in one random order.";
  if (!g->skipped.empty()) g->note += "  (" + std::to_string(g->skipped.size()) + " file(s) skipped: see the log)";
  g->empty_text = g->scanning ? "READING THE LIBRARY..." : "NO SONGS YET";

  out->heading_text = "TRACK";
  out->heading_tag = "SOURCE";
  out->heading_value = "ENABLED";
  out->rows = uint32_t(g->songs);
  out->footers = 2;
  out->empty_text = g->empty_text.c_str();
  out->note = g->note.c_str();
  out->shortcut_button = "LT";
  out->shortcut_action = "PLAYBACK";
  out->card.show = 1;
  out->card.heading = "NOW PLAYING";
  if (now) {
    g->card_line[0] = now->artist;
    g->card_line[1] = now->title;
    g->card_line[2] = now->album;
    g->card_badge = now->source == jb::Source::kCustom ? "MY" : "EA";
    g->card_corner = g->paused ? "PAUSED" : nullptr;
    out->card.line[0] = g->card_line[0].c_str();
    out->card.line[1] = g->card_line[1].c_str();
    out->card.line[2] = g->card_line[2].c_str();
  } else {
    g->card_line[0] = g->parked ? "Nothing to play in this mode" : "No song playing";
    g->card_badge = "EA";
    g->card_corner = nullptr;
    out->card.line[0] = g->card_line[0].c_str();
    out->card.line[1] = out->card.line[2] = nullptr;
  }
  out->card.badge = g->card_badge;
  out->card.corner = g->card_corner;

  // 0.5.1: the game's plate and the media area. Only what the host's player gives is shown: no length, no bar.
  out->card_art = BNX_CARD_ART_TRAX;
  BnxMusicStatus st{};
  st.size = uint32_t(sizeof(st));
  if (HasPlayer() && H->music_status(H, &st)) {
    BnxPagePlayer& p = out->player;
    p.show = 1;
    const bool song = now != nullptr;
    const bool game_pause = st.paused && !st.user_paused;
    p.paused = st.paused ? 1 : 0;
    p.elapsed_ms = song ? st.elapsed_ms : 0;
    p.duration_ms = song ? st.duration_ms : 0;
    p.state = !song ? (g->parked ? "NOTHING TO PLAY" : "NO SONG") : st.user_paused ? "PAUSED" : game_pause ? "PAUSED BY THE GAME"
              : !st.loaded ? "LOADING" : "PLAYING";
    p.button[0] = "X";
    p.action[0] = st.user_paused ? "PLAY" : "PAUSE";
    p.dim[0] = !st.playing ? 1 : 0;  // (the game's own pause is the game's to end)
    p.button[1] = "LB";
    p.action[1] = "PREVIOUS";
    p.dim[1] = !st.playing || g->history.size() < 2 ? 1 : 0;
    p.button[2] = "RB";
    p.action[2] = "NEXT";
    p.dim[2] = !st.playing ? 1 : 0;
    if (song) g->card_corner = nullptr;  // the state is in the media area
    out->card.corner = g->card_corner;
  }

  // 0.5.2: the panel layout. The panel shows the chosen song (its cover, its names); when another song is the one
  // heard, the heading says SELECTED and the note names the song playing, so the two are never confused.
  out->layout = BNX_PAGE_LAYOUT_PANEL;
  out->row_action = "PLAY SONG";
  out->alt_button = "Y";
  out->alt_action = "ON / OFF";
  const jb::Track* shown = nullptr;
  if (g->highlight >= 0 && g->highlight < int(tracks.size())) shown = &tracks[size_t(g->highlight)];
  else shown = now;
  BnxPagePanel& p = out->panel;
  p.show = 1;
  p.heading = !shown || shown == now ? "NOW PLAYING" : "SELECTED";
  g->panel_note.clear();
  if (shown) {
    p.source = shown->source == jb::Source::kCustom ? "CUSTOM" : "EA TRAX";
    g->panel_line[0] = shown->artist;
    g->panel_line[1] = shown->title;
    g->panel_line[2] = shown->album == jb::kUnknownAlbum ? std::string() : shown->album;
    for (int k = 0; k < 3; ++k) p.line[k] = g->panel_line[k].c_str();
    if (now && shown != now) g->panel_note = "NOW PLAYING: " + Upper(now->artist) + " / " + Upper(now->title);
    else if (!now) g->panel_note = g->parked ? "NOTHING TO PLAY IN THIS MODE" : "NO SONG IS PLAYING";
  } else {
    g->panel_line[0] = g->parked ? "Nothing to play in this mode" : "No song playing";
    p.line[0] = g->panel_line[0].c_str();
  }
  if (!g->flash.empty() && H->time_ms(H) < g->flash_until) g->panel_note = g->flash;
  p.note = g->panel_note.empty() ? nullptr : g->panel_note.c_str();
  if (cover && shown && cover->id == shown->id && cover->key && !cover->rgba.empty()) {
    p.art_key = cover->key;
    p.art_width = cover->w;
    p.art_height = cover->h;
    p.art_rgba = cover->rgba.data();
    p.art_badge = shown->source == jb::Source::kOriginal ? 1 : 0;  // the game's own songs only
  }
}

void PageRow(void*, uint32_t index, BnxPageRow* out) {
  bnx::Lock lock(g->mutex);
  if (index >= g->rows.size()) return;
  const RowText& r = g->rows[index];
  out->text = r.text.c_str();
  out->tag = r.tag.empty() ? nullptr : r.tag.c_str();
  out->value = r.value.empty() ? nullptr : r.value.c_str();
  out->flags = r.flags;
}

void PageEvent(void*, uint32_t event, uint32_t index) {
  if (event == BNX_PAGE_OPENED || event == BNX_PAGE_CLOSED) return;
  if (event == BNX_PAGE_HIGHLIGHT) {  // 0.5.2: the panel shows this row's song (a footer row: the song playing)
    bnx::Lock lock(g->mutex);
    g->highlight = int(index) < g->songs ? int(index) : -1;
    return;
  }
  if (event == BNX_PAGE_BUTTON) {  // 0.5.1: the media area's buttons, from any row
    if (index == 0) PlayerPauseToggle();
    else if (index == 1) PlayerPrevious();
    else if (index == 2) PlayerNext();
    return;
  }
  int songs;
  jb::Mode mode;
  std::string id;
  {
    bnx::Lock lock(g->mutex);
    songs = g->songs;
    mode = g->jukebox.mode();
    if (index < g->row_ids.size()) id = g->row_ids[index];
  }
  const auto step = [&](int by) { SetMode(jb::Mode((int(mode) + by + 4) % 4)); };
  if (event == BNX_PAGE_SHORTCUT) {  // LT from any row: NORMAL > SHUFFLE > CUSTOM TRACKS > ALL MUSIC > NORMAL
    step(1);
    return;
  }
  const int row = int(index);
  if (row == songs) {  // PLAYBACK
    if (event == BNX_PAGE_ACTIVATE || event == BNX_PAGE_RIGHT) step(1);
    else if (event == BNX_PAGE_LEFT) step(-1);
  } else if (row == songs + 1) {  // RESCAN
    if (event == BNX_PAGE_ACTIVATE) Rescan();
  } else if (row < songs && event == BNX_PAGE_ACTIVATE && !id.empty()) {
    PlaySong(id);  // 0.5.2: A plays the chosen song (choosing alone never starts one)
  } else if (row < songs && event == BNX_PAGE_ALT && !id.empty()) {
    ToggleSong(id);  // 0.5.2: Y switches it on or off
  }
}

const BnxPage kPage = {uint32_t(sizeof(BnxPage)), "jukebox", "JUKEBOX", "[JUKEBOX]", nullptr, &PageView, &PageRow, &PageEvent};

// ---- Start and stop ------------------------------------------------------------------------------------------------------

int32_t Init(const BnxHost* host) {
  H = host;
  if (!BNX_HOST_HAS(host, music_set_chooser) || !BNX_HOST_HAS(host, track_probe) || !BNX_HOST_HAS(host, music_reevaluate) ||
      !BNX_HOST_HAS(host, page_register) || !BNX_HOST_HAS(host, guest_alloc))
    return 2;  // a host without the services the Jukebox is made of
  g = new State(uint32_t(host->random(host)));
  g->mutex.Create();
  host->dir_make(host, kTracksFolder);
  host->dir_make(host, "config");
  void* data = nullptr;
  size_t size = 0;
  if (host->file_read(host, kSettingsFile, &data, &size)) {
    if (!g->jukebox.ReadSettings(std::string(static_cast<const char*>(data), size)))
      bnx::Log(BNX_LOG_WARN, "[jukebox] %s has nothing usable: the defaults (NORMAL, every song on)", kSettingsFile);
    host->free(host, data);
  }
  if (!host->music_set_chooser(host, &kChooser, nullptr)) {
    bnx::Log(BNX_LOG_ERROR, "[jukebox] the game's music player is not available to plugins (or another plugin has it)");
    return 3;
  }
  if (!host->page_register(host, &kPage))
    bnx::Log(BNX_LOG_WARN, "[jukebox] no JUKEBOX page in this game's menus: the mode stays %s", jb::ModeName(g->jukebox.mode()));
  bnx::Log(BNX_LOG_INFO, "[jukebox] on: mode %s, folder %s", jb::ModeName(g->jukebox.mode()), host->folder_display(host));
  Rescan();
  return 0;
}

void Shutdown() {
  bnx::Lock lock(g->mutex);
  RestoreBannerLocked();
}

}  // namespace

BNX_PLUGIN_DEFINE("jukebox", "Jukebox", "0.5.2", Init, Shutdown)
