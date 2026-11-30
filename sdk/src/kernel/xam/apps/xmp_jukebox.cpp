/**
 * burnout-nx (2026-11-30, the Jukebox mod, release 0.4.0): see xmp_jukebox.h.
 */

#include <rex/kernel/xam/apps/xmp_jukebox.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include <rex/audio/custom_music.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/thread.h>

REXCVAR_DEFINE_BOOL(jukebox, false, "Kernel",
                    "burnout-nx: the Jukebox mod's song choice (NORMAL, SHUFFLE, CUSTOM TRACKS, ALL MUSIC). Set at "
                    "start from the mod's switch (mods/mods.ini); false: the title's songs exactly as it asks for them");

namespace rex {
namespace kernel {
namespace xam {
namespace apps {

namespace jb = jukebox;

namespace {
std::filesystem::path PathFromUtf8(const std::string& s) {
  return std::filesystem::u8path(s);  // (C++17 here)
}
std::string Utf8(const std::filesystem::path& p) {
  return p.generic_u8string();
}
}  // namespace

struct XmpJukebox::Scan {
  std::unique_ptr<rex::thread::Thread> thread;
  std::unique_ptr<rex::thread::Event> wake;
};

XmpJukebox& XmpJukebox::Get() {
  static XmpJukebox instance;
  return instance;
}

bool XmpJukebox::enabled() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return enabled_;
}

int XmpJukebox::SongNumber(const std::string& title_path) {
  // ...\NN.wma: the digits before the extension.
  const size_t dot = title_path.find_last_of('.');
  const size_t slash = title_path.find_last_of("\\/");
  const size_t begin = slash == std::string::npos ? 0 : slash + 1;
  const size_t end = dot == std::string::npos || dot < begin ? title_path.size() : dot;
  if (end <= begin || end - begin > 4) return -1;
  int n = 0;
  for (size_t i = begin; i < end; ++i) {
    if (title_path[i] < '0' || title_path[i] > '9') return -1;
    n = n * 10 + (title_path[i] - '0');
  }
  return n;
}

void XmpJukebox::Configure(const std::string& root) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!REXCVAR_GET(jukebox)) {
      REXKRNL_INFO("[jukebox] off (the mod is switched off): the title's songs as it asks for them");
      return;
    }
    enabled_ = true;
    root_ = root;
    std::error_code ec;
    std::filesystem::create_directories(PathFromUtf8(root) / "custom_tracks", ec);
    std::filesystem::create_directories(PathFromUtf8(root) / "config", ec);
    std::ifstream in(PathFromUtf8(root) / "config" / "jukebox.ini", std::ios::binary);
    if (in) {
      std::stringstream text;
      text << in.rdbuf();
      if (!jukebox_.ReadSettings(text.str()))
        REXKRNL_WARN("[jukebox] config/jukebox.ini has nothing usable: the defaults (NORMAL, every song on)");
    }
    REXKRNL_INFO("[jukebox] on: mode {}, folder {}", jb::ModeName(jukebox_.mode()), root);
  }
  Rescan();
}

void XmpJukebox::AddOriginal(const std::string& title_path, const std::string& title, const std::string& artist,
                             const std::string& album) {
  const int number = SongNumber(title_path);
  if (number < 0) return;
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto& t : originals_)
    if (t.original == number) return;
  jb::Track t;
  t.id = jb::Jukebox::OriginalId(number);
  t.source = jb::Source::kOriginal;
  t.original = number;
  t.path = title_path;
  t.title = title;
  t.artist = artist;
  t.album = album;
  if (t.title.empty()) t.title = "EA Trax " + std::to_string(number + 1);
  if (t.artist.empty()) t.artist = jb::kUnknownArtist;
  if (t.album.empty()) t.album = jb::kUnknownAlbum;
  originals_.push_back(std::move(t));
  std::sort(originals_.begin(), originals_.end(), [](const jb::Track& a, const jb::Track& b) {
    return a.original < b.original;
  });
  PublishLibraryLocked();
}

void XmpJukebox::PublishLibraryLocked() {
  std::vector<jb::Track> all = originals_;
  all.insert(all.end(), customs_.begin(), customs_.end());
  // Keep what the player learnt about songs that failed.
  for (auto& t : all)
    if (const jb::Track* old = jukebox_.Find(t.id); old && !old->valid && t.source == jb::Source::kOriginal)
      t.valid = false;
  jukebox_.SetTracks(std::move(all));
}

JukeboxSong XmpJukebox::Choose(const std::string& title_path) {
  JukeboxSong s;
  s.requested = SongNumber(title_path);
  std::lock_guard<std::mutex> lock(mutex_);
  if (!enabled_) return s;
  const jb::Track* t = jukebox_.Resolve(s.requested);
  if (!t) {
    if (jukebox_.mode() == jb::Mode::kNormal) return s;  // a song the library does not know: as asked
    s.as_asked = false;
    s.silence = true;
    REXKRNL_INFO("[jukebox] mode {}: no eligible song; silence until the library or the switches change",
                 jb::ModeName(jukebox_.mode()));
    return s;
  }
  s.as_asked = jukebox_.mode() == jb::Mode::kNormal;
  s.host = t->source == jb::Source::kCustom;
  s.path = t->path;
  s.id = t->id;
  s.title = t->title;
  s.artist = t->artist;
  s.album = t->album;
  s.source = t->source;
  REXKRNL_INFO("[jukebox] mode {}: the title asked for song {}, playing {} ({} / {} / {})", jb::ModeName(jukebox_.mode()),
               s.requested, s.id, s.artist, s.title, s.album);
  return s;
}

void XmpJukebox::SongFailed(const std::string& id, const std::string& why) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (!enabled_ || id.empty()) return;
  jukebox_.MarkInvalid(id);
  skipped_.push_back(id + ": " + why);
  REXKRNL_WARN("[jukebox] {} left out until a rescan: {}", id, why);
}

void XmpJukebox::SetPlayerState(bool playing, bool paused, bool parked) {
  std::lock_guard<std::mutex> lock(mutex_);
  playing_ = playing;
  paused_ = paused;
  parked_ = parked;
  if (!playing && !paused && !parked) jukebox_.ClearCurrent();
}

void XmpJukebox::ClearCurrent() {
  std::lock_guard<std::mutex> lock(mutex_);
  jukebox_.ClearCurrent();
}

bool XmpJukebox::CurrentEligible() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return !enabled_ || jukebox_.CurrentStillEligible();
}

bool XmpJukebox::HasEligible() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return !enabled_ || jukebox_.HasEligible();
}

JukeboxView XmpJukebox::View() {
  std::lock_guard<std::mutex> lock(mutex_);
  JukeboxView v;
  v.enabled = enabled_;
  v.mode = jukebox_.mode();
  v.tracks = jukebox_.tracks();
  v.current = jukebox_.current();
  v.playing = playing_;
  v.paused = paused_;
  v.parked = parked_;
  v.scanning = scanning_;
  v.custom_folder = root_.empty() ? std::string() : root_ + "/custom_tracks";
  v.custom_found = custom_found_;
  v.custom_skipped = uint32_t(skipped_.size());
  v.skipped = skipped_;
  return v;
}

void XmpJukebox::SaveSettingsLocked() {
  if (root_.empty()) return;
  const auto dir = PathFromUtf8(root_) / "config";
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  // Written beside, then renamed over: a power cut leaves the old file or the new one, never half of one.
  const auto tmp = dir / "jukebox.ini.new";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << jukebox_.WriteSettings();
    if (!out) {
      REXKRNL_WARN("[jukebox] config/jukebox.ini not written");
      return;
    }
  }
  std::filesystem::rename(tmp, dir / "jukebox.ini", ec);
  if (ec) {
    std::filesystem::remove(dir / "jukebox.ini", ec);
    std::filesystem::rename(tmp, dir / "jukebox.ini", ec);
  }
  if (ec) REXKRNL_WARN("[jukebox] config/jukebox.ini not replaced: {}", ec.message());
}

void XmpJukebox::SetMode(jb::Mode mode) {
  std::function<void()> hook;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!enabled_ || mode == jukebox_.mode()) return;
    const bool keep = jukebox_.SetMode(mode);
    REXKRNL_INFO("[jukebox] mode {} (the song playing {})", jb::ModeName(mode),
                 jukebox_.current().empty() ? "none" : keep ? "goes on" : "is replaced");
    SaveSettingsLocked();
    hook = change_hook_;
  }
  if (hook) hook();
}

void XmpJukebox::SetEnabled(const std::string& id, bool on) {
  std::function<void()> hook;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!enabled_) return;
    jukebox_.SetEnabled(id, on);
    REXKRNL_INFO("[jukebox] {} {}", id, on ? "on" : "off");
    SaveSettingsLocked();
    hook = change_hook_;
  }
  if (hook) hook();
}

void XmpJukebox::SetChangeHook(std::function<void()> hook) {
  std::lock_guard<std::mutex> lock(mutex_);
  change_hook_ = std::move(hook);
}

void XmpJukebox::SetSongObserver(std::function<void(const JukeboxSong&)> observer) {
  std::lock_guard<std::mutex> lock(mutex_);
  observer_ = std::move(observer);
}

void XmpJukebox::NotifySongStarted(const JukeboxSong& song) {
  std::function<void(const JukeboxSong&)> observer;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    observer = observer_;
  }
  if (observer) observer(song);
}

void XmpJukebox::Rescan() {
  std::shared_ptr<Scan> scan;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!enabled_) return;
    scanning_ = true;
    if (!scan_) {
      scan_ = std::make_shared<Scan>();
      scan_->wake = rex::thread::Event::CreateAutoResetEvent(false);
      rex::thread::Thread::CreationParameters params;
      params.stack_size = 256 * 1024;
      // An SDK thread (a std::thread cannot be made on the Switch, see xmp_app.cpp).
      scan_->thread = rex::thread::Thread::Create(params, [this]() { ScanMain(); });
      if (!scan_->thread) {
        REXKRNL_WARN("[jukebox] the library thread was not made: no custom songs this run");
        scanning_ = false;
        return;
      }
      scan_->thread->set_name("Jukebox Library");  // (priority left as made: the song loader's is not set either)
    }
    scan = scan_;
  }
  scan->wake->Set();
}

void XmpJukebox::ScanMain() {
  for (;;) {
    std::shared_ptr<Scan> scan;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      scan = scan_;
    }
    rex::thread::Wait(scan->wake.get(), false);
    std::string root;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      root = root_;
    }
    const auto start = std::chrono::steady_clock::now();
    const auto folder = PathFromUtf8(root) / "custom_tracks";
    struct Found {
      jb::Track track;
      int rank = 0;
    };
    std::vector<Found> found;
    std::vector<std::string> skipped;
    uint32_t files = 0;
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(folder, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (!it->is_regular_file(ec)) continue;
      ++files;
      const auto rel = std::filesystem::relative(it->path(), folder, ec);
      const std::string rel_utf8 = Utf8(rel);
      const std::string ext = jb::Lower(Utf8(it->path().extension()));
      const int rank = jb::FormatRank(ext);
      if (rank == 0 || ext == ".wma") {  // WMA is the title's own format; custom songs are FLAC or WAV
        if (ext != ".txt" && ext != ".md" && ext != ".ini" && ext != ".json") {
          skipped.push_back(rel_utf8 + ": not a supported format (FLAC or WAV; tools/convert_tracks converts others)");
        }
        continue;
      }
      rex::audio::CustomTrackInfo info;
      std::string error;
      if (!rex::audio::ReadCustomTrackInfo(Utf8(it->path()), &info, &error)) {
        skipped.push_back(rel_utf8 + ": " + error);
        continue;
      }
      Found f;
      f.rank = rank;
      f.track.id = jb::CustomId(rel_utf8);
      f.track.source = jb::Source::kCustom;
      f.track.path = Utf8(it->path());
      f.track.title = info.title;
      f.track.artist = info.artist;
      f.track.album = info.album;
      jb::FillMissingTags(f.track);
      if (f.track.title == "Untitled") f.track.title = jb::TitleFromFileName(rel_utf8);
      auto same = std::find_if(found.begin(), found.end(), [&](const Found& o) { return o.track.id == f.track.id; });
      if (same != found.end()) {  // the same song in two formats: the lossless one, the other skipped
        const bool replace = f.rank > same->rank;
        skipped.push_back((replace ? Utf8(std::filesystem::relative(PathFromUtf8(same->track.path), folder, ec))
                                   : rel_utf8) +
                          ": the same song as another file; that one is played");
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
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    for (const auto& s : skipped) REXKRNL_WARN("[jukebox] skipped {}", s);
    REXKRNL_INFO("[jukebox] library: {} custom song(s) of {} file(s) in {}, {} skipped, {} ms", customs.size(), files,
                 Utf8(folder), skipped.size(), ms);
    std::function<void()> hook;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      customs_ = std::move(customs);
      custom_found_ = uint32_t(customs_.size());
      skipped_ = std::move(skipped);
      PublishLibraryLocked();
      scanning_ = false;
      hook = change_hook_;
    }
    if (hook) hook();  // a player parked for lack of songs may play now
  }
}

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
