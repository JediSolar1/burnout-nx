/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2020 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>

#include <rex/audio/audio_system.h>
#include <rex/audio/custom_music.h>
#include <rex/audio/wma_music.h>
#include <rex/cvar.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/vfs.h>
#include <rex/kernel/xam/apps/xmp_app.h>
#include <rex/kernel/xam/apps/xmp_chooser.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/xthread.h>
#include <rex/thread.h>

// burnout-nx (2026-11-29): the console's music player plays a title's playlists itself (XMPCreateTitlePlaylist names
// the files, XMPPlayTitlePlaylist starts them); Xenia's XMP only kept the state, so Burnout Revenge's EA Trax
// (eatrax\NN.wma) were never heard. On: the songs are read, decoded (rex/audio/wma_music.h) and played through a
// host client of the audio system, whichever of the title or the system holds the playback controller (a Switch
// has no music of the user's own to give way to).
REXCVAR_DEFINE_BOOL(xmp_title_playback, true, "Kernel",
                    "burnout-nx: play the title's XMP playlists (Burnout Revenge's EA Trax soundtrack). false: the "
                    "playlists are kept and report playing, but nothing is heard (Xenia's behaviour)");
REXCVAR_DEFINE_DOUBLE(xmp_music_volume, 1.0, "Kernel",
                      "burnout-nx: the XMP music's loudness, on top of the title's own XMPSetVolume (1.0: as the "
                      "title sets it; 0.0 silent)");
// Port 896 (upstream rexglue-sdk 3dcc18b, NCAAFootball14Recomp, via ncaa14-nx, 2026-12-07).
REXCVAR_DEFINE_BOOL(xmp_create_title_playlist_enumerator, true, "Audio",
                    "XMPCreateTitlePlaylistEnumerator (message 0x00070025: the XMP side of a title playlist enumerator, "
                    "built after XamCreateEnumeratorHandle) answers success: a host has no custom soundtrack, so the "
                    "enumerator is empty. false: the message is not handled, as before");

// renut-ultimate (2026-11-16, port 143; tw2de_nx's, from nx-mod/rexglue-sdk-nx; ON at the user's word: "port the speed ups as on by default").
REXCVAR_DEFINE_BOOL(xmp_poll_throttle, true, "Kernel",
                    "tw2de_nx: the delay Xenia puts on XMPGetStatus (1 ms) and XMPGetPlaybackController (10 ms) from "
                    "any thread but the title's main one, kept only for a real tight loop: more than 8 calls from one "
                    "thread within 16 ms. A game that calls it from its loop a few times a frame on another thread "
                    "lost the delay every call (Halo 3: a third of its frame). false: the delay on every such call, "
                    "as before");

namespace {
// Port 143 (xmp_poll_throttle): the sleep only past kCallsPerWindow calls of this thread in a window.
void XmpPollDelay(std::chrono::milliseconds delay) {
  static const bool throttle = REXCVAR_GET(xmp_poll_throttle);
  if (throttle) {
    constexpr auto kWindow = std::chrono::milliseconds(16);
    constexpr uint32_t kCallsPerWindow = 8;
    thread_local std::chrono::steady_clock::time_point window_start;
    thread_local uint32_t calls = 0;
    const auto now = std::chrono::steady_clock::now();
    if (now - window_start >= kWindow) {
      window_start = now;
      calls = 0;
    }
    if (++calls <= kCallsPerWindow)
      return;
  }
  rex::thread::Sleep(delay);
}
}  // namespace

namespace rex {
namespace kernel {
namespace xam {
using namespace rex::system;
using namespace rex::system::xam;
namespace apps {
using namespace rex::system;

// ---- burnout-nx (2026-11-29): the title playlists played for real (xmp_title_playback) ----

namespace {
constexpr size_t kFramePairs = 256;  // an audio system frame: 6 channels of 256 samples, big-endian float, 48 kHz
constexpr size_t kFrameChannels = 6;
// The first playlist calls are logged at info level (Burnout Revenge makes 41 playlists at start-up). Songs are
// always logged (0.3.3: a song's start, load and end, a few lines a song), so a tester's log shows the rotation.
std::atomic<uint32_t> g_xmp_log_budget{48};
bool XmpLog() { return g_xmp_log_budget.load(std::memory_order_relaxed) > 0 && g_xmp_log_budget.fetch_sub(1) > 0; }
constexpr double kFramesPerSecond = 48000.0 / kFramePairs;  // audio system frames a second (187.5)

// The song's bytes through the title's own file system (game:\eatrax\00.wma, d:\..., or a path without a device).
std::vector<uint8_t> ReadTitleFile(const std::string& path, std::string* error) {
  auto* fs = REX_KERNEL_FS();
  rex::filesystem::Entry* entry = fs ? fs->ResolvePath(path) : nullptr;
  if (!entry && fs && path.find(':') == std::string::npos) {
    entry = fs->ResolvePath("game:\\" + path);
  }
  if (!entry) {
    *error = "not found";
    return {};
  }
  rex::filesystem::File* file = nullptr;
  if (XFAILED(entry->Open(rex::filesystem::FileAccess::kGenericRead, &file)) || !file) {
    *error = "did not open";
    return {};
  }
  std::vector<uint8_t> bytes(entry->size());
  size_t done = 0;
  while (done < bytes.size()) {
    size_t got = 0;
    const size_t want = std::min<size_t>(bytes.size() - done, 1u << 20);
    if (XFAILED(file->ReadSync(std::span<uint8_t>(bytes.data() + done, want), done, &got)) || !got) break;
    done += got;
  }
  file->Destroy();
  if (done != bytes.size()) {
    *error = "read " + std::to_string(done) + " of " + std::to_string(bytes.size()) + " bytes";
    return {};
  }
  return bytes;
}
}  // namespace

struct XmpApp::Music {
  std::mutex mutex;
  std::unique_ptr<rex::audio::WmaMusicStream> stream;  // the song playing (guarded by mutex)
  // 0.4.0: or one of the Jukebox's own songs (mutex; shared with the loader, which reads it ahead)
  std::shared_ptr<rex::audio::CustomMusicStream> custom;
  XmpChoice song;  // what plays now (mutex)
  uint64_t generation = 0;  // raised by every start and stop (mutex): a load finished for an older one is dropped
  bool client_tried = false;
  bool client = false;
  size_t client_index = 0;
  uint32_t frame_ptr = 0;  // one frame in guest memory, for SubmitFrame
  std::atomic<float> gain{1.0f};
  // The loader: one thread of the SDK's own (a std::thread cannot be made on the Switch: its constructor fails and
  // detach() then throws, which ended 0.3.0 when the first song was started), woken for the newest song asked for.
  std::unique_ptr<rex::thread::Thread> loader;
  std::unique_ptr<rex::thread::Event> wake;
  std::string pending_path;  // (mutex)
  bool pending_host = false;  // a host file (a custom song) (mutex)
  std::string pending_id;  // the Jukebox's id of it (mutex)
  uint64_t pending_generation = 0;
  bool pending = false;
  // 0.3.3: a song that did not load (mutex). It counts as ended after fail_frames frames of silence while playing
  // (XmpTitlePlayer::FailureDelayMs), so missing files cannot make the title and the player spin.
  uint64_t failed_generation = 0;
  int64_t fail_frames = 0;
  uint32_t failures_in_a_row = 0;
  // 0.5.1: for a page that shows the player. The pairs handed to the mixer for this song (48 kHz), its length when
  // something says it (the title's playlist entry, a custom file's header), and a hold asked by the page: the song
  // is silent and stands still, and the title's player state is not touched (the game still thinks it plays, so
  // nothing of the game's is confused, and the game's own pause and continue work as before over it).
  std::atomic<uint64_t> played_pairs{0};
  std::atomic<uint32_t> duration_ms{0};
  std::atomic<bool> user_pause{false};
  std::atomic<bool> loaded{false};
};

// (Here, after Music: the constructor needs its type complete too.)
XmpApp::XmpApp(KernelState* kernel_state)
    : App(kernel_state, 0xFA),
      state_(State::kIdle),
      playback_client_(PlaybackClient::kTitle),
      playback_mode_(PlaybackMode::kUnknown),
      repeat_mode_(RepeatMode::kUnknown),
      unknown_flags_(0),
      volume_(1.0f),
      active_playlist_(nullptr),
      next_playlist_handle_(1),
      next_song_handle_(1) {
  XmpChooser::Get().SetChangeHook([this]() { ChooserChanged(); });  // 0.4.0
  XmpChooser::Get().SetControlHooks([this]() { return MusicStatus(); },  // 0.5.1
                                    [this](XmpControl what) { return MusicControl(what); });
}

XmpApp::~XmpApp() = default;

// 0.3.3: the title's storage first. The handle word Xenia writes into that storage does not stay there (Burnout
// Revenge's later plays read 96000000, FFFFFFFF and 00000000 from it, run xmp_trace1), and a stale word that
// happened to equal another playlist's small handle would play the wrong song.
XmpApp::Playlist* XmpApp::FindPlaylist(uint32_t playlist_handle, uint32_t storage_ptr) {
  if (storage_ptr) {
    Playlist* newest = nullptr;  // (the newest, should a storage have been reused)
    for (auto& [handle, playlist] : playlists_) {
      if (playlist->storage_ptr == storage_ptr && (!newest || handle > newest->handle)) newest = playlist;
    }
    if (newest) return newest;
  }
  auto it = playlists_.find(playlist_handle);
  if (it != playlists_.end()) return it->second;
  return nullptr;
}

void XmpApp::MusicFill(void* user) {
  auto* self = static_cast<XmpApp*>(user);
  Music& m = *self->music_;
  // Base sync to port 512: the base's host client (hexic2-nx's HostFrameCallback) passes only its argument. The
  // index is the one RegisterHostClient wrote under the audio system's lock, which the worker takes before it calls.
  const size_t client_index = m.client_index;
  float pcm[kFramePairs * 2] = {};
  bool ended = false, failed = false;
  {
    std::lock_guard<std::mutex> lock(m.mutex);
    const bool playing = self->state_.load(std::memory_order_relaxed) == State::kPlaying &&
                         !m.user_pause.load(std::memory_order_relaxed);
    m.loaded.store(m.stream || m.custom, std::memory_order_relaxed);
    if ((m.stream || m.custom) && playing) m.played_pairs.fetch_add(kFramePairs, std::memory_order_relaxed);
    if (m.stream && playing) {
      m.stream->Read(pcm, kFramePairs);
      if (m.stream->finished()) {
        ended = true;
        m.stream.reset();
        ++m.generation;
      }
    } else if (m.custom && playing) {  // 0.4.0: a Jukebox song (no file access here: the loader reads ahead)
      m.custom->Read(pcm, kFramePairs);
      if (m.custom->finished()) {
        ended = true;
        if (m.custom->underruns() || m.custom->decode_errors()) {
          REXKRNL_INFO("XMP: custom song '{}' ended with {} read-ahead underrun(s), {} decode error(s)", m.song.id,
                       m.custom->underruns(), m.custom->decode_errors());
        }
        m.custom.reset();
        ++m.generation;
      }
    } else if (!m.stream && !m.custom && playing && m.failed_generation && m.failed_generation == m.generation &&
               --m.fail_frames <= 0) {
      ended = failed = true;  // the song that did not load: given up on now
      m.failed_generation = 0;
      ++m.generation;
    }
  }
  const float gain = std::clamp(self->volume_, 0.0f, 1.0f) * m.gain.load(std::memory_order_relaxed);
  // The music's level over each 10 s (1875 frames), in the first minutes: the proof a song is heard, in a log.
  {
    static uint32_t frames = 0, windows = 0;
    static double sum = 0.0;
    static float peak = 0.0f;
    for (float v : pcm) {
      sum += double(v) * v;
      peak = std::max(peak, std::fabs(v));
    }
    if (++frames == 1875) {
      if (windows++ < 30 && peak > 0.0f) {
        REXKRNL_INFO("XMP: music over 10 s: peak {:.3f}, RMS {:.4f}, gain {:.2f} (state {})", peak,
                     std::sqrt(sum / (1875.0 * kFramePairs * 2)), gain, uint32_t(self->state_.load()));
      }
      frames = 0;
      sum = 0.0;
      peak = 0.0f;
    }
  }
  uint8_t* frame = self->memory_->TranslateVirtual(m.frame_ptr);
  for (size_t i = 0; i < kFramePairs; ++i) {
    memory::store_and_swap<float>(frame + i * 4, pcm[i * 2 + 0] * gain);
    memory::store_and_swap<float>(frame + (kFramePairs + i) * 4, pcm[i * 2 + 1] * gain);
  }
  auto* audio_system = static_cast<rex::audio::AudioSystem*>(self->kernel_state_->emulator()->audio_system());
  audio_system->SubmitFrame(client_index, m.frame_ptr);
  if (ended) self->MusicSongEnded(failed);
}

void XmpApp::MusicStart(const Playlist* playlist, int song_index) {
  if (!REXCVAR_GET(xmp_title_playback)) return;
  if (!music_) music_ = std::make_unique<Music>();
  Music& m = *music_;
  m.gain.store(float(std::clamp(REXCVAR_GET(xmp_music_volume), 0.0, 4.0)), std::memory_order_relaxed);
  if (!m.client_tried) {
    m.client_tried = true;
    auto* audio_system = static_cast<rex::audio::AudioSystem*>(kernel_state_->emulator()->audio_system());
    m.frame_ptr = memory_->SystemHeapAlloc(uint32_t(kFramePairs * kFrameChannels * sizeof(float)));
    if (audio_system && m.frame_ptr) {
      std::memset(memory_->TranslateVirtual(m.frame_ptr), 0, kFramePairs * kFrameChannels * sizeof(float));
      m.client = XSUCCEEDED(audio_system->RegisterHostClient(&XmpApp::MusicFill, this, &m.client_index));
    }
    if (!m.client) REXKRNL_WARN("XMP: no audio client for the title playlists; the music stays silent");
  }
  if (!m.client || !playlist || song_index < 0 || size_t(song_index) >= playlist->songs.size()) return;
  const std::string title_path = rex::string::to_utf8(playlist->songs[song_index]->file_path);
  // 0.4.0: the Jukebox may play another file (its off state and NORMAL answer "as asked"); Apply has already handled
  // its "nothing to play".
  XmpChoice song = chooser_choice_;
  const std::string path = song.as_asked || song.path.empty() ? title_path : song.path;
  if (song.as_asked) {
    song.path = title_path;
    song.host = false;
  }
  REXKRNL_INFO("XMP: song '{}' started (song {} of {}, playlist {:08X}{}{})", path, song_index + 1,
               playlist->songs.size(), playlist->handle, song.as_asked ? "" : ", the chooser's choice ",
               song.as_asked ? "" : song.id);
  // 0.5.1: the song's length. The title gives one for each of its own songs; a custom file's comes from its header
  // when the loader has opened it.
  uint32_t duration_ms = 0;
  if (!song.host) {
    if (song.as_asked) {
      duration_ms = playlist->songs[song_index]->duration_ms;
    } else {
      for (const auto& [handle, other] : playlists_)
        for (const auto& s : other->songs)
          if (!duration_ms && rex::string::to_utf8(s->file_path) == path) duration_ms = s->duration_ms;
    }
  }
  uint64_t generation;
  {
    std::lock_guard<std::mutex> lock(m.mutex);
    m.stream.reset();
    m.custom.reset();
    m.failed_generation = 0;
    m.song = song;
    generation = ++m.generation;
    m.played_pairs.store(0, std::memory_order_relaxed);
    m.duration_ms.store(duration_ms, std::memory_order_relaxed);
    m.user_pause.store(false, std::memory_order_relaxed);  // a hold is of one song: the next one plays
  }
  // The song is read and opened away from the title's thread and the audio worker (a few MB from the card), by the
  // loader thread, made on the first song.
  {
    std::lock_guard<std::mutex> lock(m.mutex);
    m.pending_path = path;
    m.pending_host = song.host;
    m.pending_id = song.id;
    m.pending_generation = generation;
    m.pending = true;
  }
  XmpChooser::Get().NotifySongStarted(song);
  if (!m.loader) {
    m.wake = rex::thread::Event::CreateAutoResetEvent(false);
    rex::thread::Thread::CreationParameters params;
    params.stack_size = 256 * 1024;
    m.loader = rex::thread::Thread::Create(params, [this]() { MusicLoaderMain(); });
    if (!m.loader) {
      REXKRNL_WARN("XMP: the song loader thread was not made; the music stays silent");
      return;
    }
    m.loader->set_name("XMP Music Loader");
  }
  m.wake->Set();
}

void XmpApp::MusicLoaderMain() {
  Music& m = *music_;
  for (;;) {
    // 0.4.0: woken for a new song, and every 100 ms to read a custom song's file ahead (custom_music.h).
    rex::thread::Wait(m.wake.get(), false, std::chrono::milliseconds(100));
    for (int ahead = 0; ahead < 4; ++ahead) {
      std::shared_ptr<rex::audio::CustomMusicStream> custom;
      {
        std::lock_guard<std::mutex> lock(m.mutex);
        custom = m.custom;
      }
      if (!custom || !custom->Prefetch()) break;
    }
    {  // 0.4.0: a custom song's decoding, every 10 s for its first two minutes (the first Switch tests)
      static auto last = std::chrono::steady_clock::now();
      static int said = 0;
      std::shared_ptr<rex::audio::CustomMusicStream> custom;
      {
        std::lock_guard<std::mutex> lock(m.mutex);
        custom = m.custom;
      }
      const auto now = std::chrono::steady_clock::now();
      if (custom && said < 12 && now - last > std::chrono::seconds(10)) {
        last = now;
        ++said;
        REXKRNL_INFO("XMP: custom song: {}", custom->Diagnostics());
      }
    }
    for (;;) {
      std::string path, id;
      bool host = false;
      uint64_t generation;
      {
        std::lock_guard<std::mutex> lock(m.mutex);
        if (!m.pending) break;
        m.pending = false;
        path = std::move(m.pending_path);
        host = m.pending_host;
        id = m.pending_id;
        generation = m.pending_generation;
        if (generation != m.generation) continue;  // already replaced or stopped
      }
      std::string error;
      const auto start = std::chrono::steady_clock::now();
      std::unique_ptr<rex::audio::WmaMusicStream> stream;
      std::shared_ptr<rex::audio::CustomMusicStream> custom;
      if (host) {
        custom = rex::audio::CustomMusicStream::Open(path, &error);
      } else {
        std::vector<uint8_t> bytes = ReadTitleFile(path, &error);
        if (!bytes.empty()) stream = rex::audio::WmaMusicStream::Open(std::move(bytes), &error);
      }
      const auto ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
      if (custom) {
        REXKRNL_INFO("XMP: custom song '{}' ({} Hz, {} bits, {} channels) opened in {} ms", path,
                     custom->source_rate(), custom->source_bits(), custom->source_channels(), ms.count());
        std::lock_guard<std::mutex> lock(m.mutex);
        m.failures_in_a_row = 0;
        if (m.generation == generation) {
          m.duration_ms.store(uint32_t(custom->seconds() * 1000.0), std::memory_order_relaxed);
          m.custom = std::move(custom);
        }
        continue;
      }
      if (!stream) {
        if (!id.empty()) XmpChooser::Get().SongFailed(id, error);
        // 0.3.3: the song counts as ended after a wait (it used to stay "playing" in silence for ever, so the
        // title never asked for another).
        std::lock_guard<std::mutex> lock(m.mutex);
        const uint32_t delay_ms = XmpTitlePlayer::FailureDelayMs(++m.failures_in_a_row);
        REXKRNL_WARN("XMP: song '{}' not played: {}; it ends in {} ms ({} failure(s) in a row)", path, error,
                     delay_ms, m.failures_in_a_row);
        if (m.generation == generation) {
          m.failed_generation = generation;
          m.fail_frames = std::max<int64_t>(1, int64_t(delay_ms * kFramesPerSecond / 1000.0));
        }
        continue;
      }
      REXKRNL_INFO("XMP: song '{}' ({} Hz, {} channels) loaded in {} ms", path, stream->source_rate(),
                   stream->source_channels(), ms.count());
      std::lock_guard<std::mutex> lock(m.mutex);
      m.failures_in_a_row = 0;
      if (m.generation == generation) {
        // 0.5.1: the title's playlists give no length for these songs; the file's own header does.
        if (!m.duration_ms.load(std::memory_order_relaxed)) {
          m.duration_ms.store(stream->duration_ms(), std::memory_order_relaxed);
        }
        m.stream = std::move(stream);
      }
    }
  }
}

void XmpApp::MusicStop() {
  if (!music_) return;
  std::lock_guard<std::mutex> lock(music_->mutex);
  music_->stream.reset();
  music_->custom.reset();
  music_->song = XmpChoice{};
  ++music_->generation;
  music_->played_pairs.store(0, std::memory_order_relaxed);
  music_->duration_ms.store(0, std::memory_order_relaxed);
  music_->user_pause.store(false, std::memory_order_relaxed);
  music_->loaded.store(false, std::memory_order_relaxed);
}

// 0.5.1: for a page (any thread; atomics only).
XmpMusicStatus XmpApp::MusicStatus() {
  XmpMusicStatus s;
  if (!music_) return s;
  const State state = state_.load(std::memory_order_relaxed);
  s.user_paused = music_->user_pause.load(std::memory_order_relaxed);
  s.playing = state == State::kPlaying;
  s.paused = state == State::kPaused || (s.playing && s.user_paused);
  s.loaded = music_->loaded.load(std::memory_order_relaxed);
  s.elapsed_ms = uint32_t(music_->played_pairs.load(std::memory_order_relaxed) * 1000 / 48000);
  s.duration_ms = music_->duration_ms.load(std::memory_order_relaxed);
  return s;
}

// 0.5.1: a page's three controls. Pause and resume only hold the sound (see Music::user_pause). Next ends the song
// the way its own end does: with the title's one-song playlists (Burnout Revenge) the playlist is then done, the
// title hears "idle" and starts its next song, which the chooser may answer as it likes.
bool XmpApp::MusicControl(XmpControl what) {
  if (!music_) return false;
  switch (what) {
    case XmpControl::kPause:
      if (state_.load(std::memory_order_relaxed) != State::kPlaying) return false;
      music_->user_pause.store(true, std::memory_order_relaxed);
      REXKRNL_INFO("XMP: held by the page (the title's player state is unchanged)");
      return true;
    case XmpControl::kResume:
      if (!music_->user_pause.exchange(false, std::memory_order_relaxed)) return false;
      REXKRNL_INFO("XMP: the page's hold is over");
      return true;
    case XmpControl::kNext: {
      auto global_lock = global_critical_region_.Acquire();
      if (!active_playlist_ || player_.state() != XmpTitlePlayer::State::kPlaying) return false;
      static std::minstd_rand random(uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()) ^ 0x5bd1e995u);
      music_->user_pause.store(false, std::memory_order_relaxed);
      const int ended = player_.song();
      const auto effects = player_.SongEnded(uint32_t(random()));
      REXKRNL_INFO("XMP: song {} of playlist {:08X} skipped by the page; {}", ended + 1, active_playlist_->handle,
                   effects.start_song ? "the next one" : "the playlist is done");
      Apply(effects);
      return true;
    }
  }
  return false;
}

// 0.3.3: what the player state asks for, done (under global_critical_region_).
void XmpApp::Apply(XmpTitlePlayer::Effects effects) {
  if (effects.start_song) {
    // 0.4.0: the Jukebox's choice for the song the title starts.
    chooser_choice_ = XmpChoice{};
    const int index = player_.song();
    if (active_playlist_ && index >= 0 && size_t(index) < active_playlist_->songs.size() &&
        REXCVAR_GET(xmp_title_playback)) {
      chooser_choice_ =
          XmpChooser::Get().Choose(rex::string::to_utf8(active_playlist_->songs[index]->file_path));
    }
    if (chooser_choice_.silence) {
      // Nothing eligible: idle with no notice (the title would ask for its next song at once, and again).
      MusicStop();
      player_.Park();
      parked_ = true;
      effects.notify = false;
    } else {
      parked_ = false;
      MusicStart(active_playlist_, index);  // (replaces what was playing)
    }
    pending_skip_ = false;
  } else if (effects.stop_song) {
    MusicStop();
    parked_ = false;
    pending_skip_ = false;
  }
  state_.store(static_cast<State>(uint32_t(player_.state())), std::memory_order_relaxed);
  PublishChooserState();
  if (effects.notify) OnStateChanged();
}

void XmpApp::PublishChooserState() {
  const auto s = player_.state();
  XmpChooser::Get().SetPlayerState(s == XmpTitlePlayer::State::kPlaying, s == XmpTitlePlayer::State::kPaused,
                                   parked_);
}

// 0.4.0: a change of the Jukebox (the page, a rescan). Its effects on the song playing, the title's way: a song
// that is no longer eligible is stopped, and the idle notice makes the title start its next one, which the Jukebox
// then chooses; a paused song is only silenced, and skipped when the title continues (its pause is kept); a player
// parked for lack of songs is woken the same way once there are some.
void XmpApp::ChooserChanged() {
  auto global_lock = global_critical_region_.Acquire();
  auto& jb = XmpChooser::Get();
  if (parked_) {
    if (jb.HasEligible()) {
      parked_ = false;
      REXKRNL_INFO("XMP: the Jukebox has songs again: the title is told the player is idle");
      PublishChooserState();
      OnStateChanged();
    }
    return;
  }
  if (jb.CurrentEligible()) return;
  const auto s = player_.state();
  if (s == XmpTitlePlayer::State::kPlaying) {
    REXKRNL_INFO("XMP: the song playing is no longer eligible: stopped, the title starts its next");
    active_playlist_ = nullptr;
    Apply(player_.Stop());
  } else if (s == XmpTitlePlayer::State::kPaused) {
    REXKRNL_INFO("XMP: the paused song is no longer eligible: silenced, skipped when the title continues");
    MusicStop();
    pending_skip_ = true;
  }
}

// The audio worker thread, at a song's end (or when a song that did not load is given up on): the next song by the
// playback behaviour, or the playlist's end.
void XmpApp::MusicSongEnded(bool failed) {
  auto global_lock = global_critical_region_.Acquire();
  if (!active_playlist_ || player_.state() != XmpTitlePlayer::State::kPlaying) return;
  static std::minstd_rand random(uint32_t(std::chrono::steady_clock::now().time_since_epoch().count()));
  const int ended = player_.song();
  const auto effects = player_.SongEnded(uint32_t(random()));
  REXKRNL_INFO("XMP: song {} of playlist {:08X} {}; {}", ended + 1, active_playlist_->handle,
               failed ? "given up on" : "ended",
               effects.start_song ? "the next one" : "the playlist is done");
  Apply(effects);
}

X_HRESULT XmpApp::XMPGetStatus(uint32_t state_ptr) {
  if (!XThread::GetCurrentThread()->main_thread()) {
    // Some stupid games will hammer this on a thread - induce a delay
    // here to keep from starving real threads.
    XmpPollDelay(std::chrono::milliseconds(1));  // port 143
  }

  REXKRNL_TRACE("XMPGetStatus({:08X})", state_ptr);
  memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(state_ptr),
                                   static_cast<uint32_t>(state_.load(std::memory_order_relaxed)));
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPCreateTitlePlaylist(uint32_t songs_ptr, uint32_t song_count,
                                         uint32_t playlist_name_ptr,
                                         const std::u16string& playlist_name, uint32_t flags,
                                         uint32_t out_song_handles, uint32_t out_playlist_handle) {
  REXKRNL_DEBUG(
      "XMPCreateTitlePlaylist({:08X}, {:08X}, {:08X}({}), {:08X}, {:08X}, "
      "{:08X})",
      songs_ptr, song_count, playlist_name_ptr, rex::string::to_utf8(playlist_name), flags,
      out_song_handles, out_playlist_handle);
  auto playlist = std::make_unique<Playlist>();
  playlist->handle = ++next_playlist_handle_;
  playlist->name = playlist_name;
  playlist->flags = flags;
  if (songs_ptr) {
    for (uint32_t i = 0; i < song_count; ++i) {
      auto song = std::make_unique<Song>();
      song->handle = ++next_song_handle_;
      uint8_t* song_base = memory_->TranslateVirtual(songs_ptr + (i * 36));
      song->file_path = memory::load_and_swap<std::u16string>(
          memory_->TranslateVirtual(memory::load_and_swap<uint32_t>(song_base + 0)));
      song->name = memory::load_and_swap<std::u16string>(
          memory_->TranslateVirtual(memory::load_and_swap<uint32_t>(song_base + 4)));
      song->artist = memory::load_and_swap<std::u16string>(
          memory_->TranslateVirtual(memory::load_and_swap<uint32_t>(song_base + 8)));
      song->album = memory::load_and_swap<std::u16string>(
          memory_->TranslateVirtual(memory::load_and_swap<uint32_t>(song_base + 12)));
      song->album_artist = memory::load_and_swap<std::u16string>(
          memory_->TranslateVirtual(memory::load_and_swap<uint32_t>(song_base + 16)));
      song->genre = memory::load_and_swap<std::u16string>(
          memory_->TranslateVirtual(memory::load_and_swap<uint32_t>(song_base + 20)));
      song->track_number = memory::load_and_swap<uint32_t>(song_base + 24);
      song->duration_ms = memory::load_and_swap<uint32_t>(song_base + 28);
      song->format = static_cast<Song::Format>(memory::load_and_swap<uint32_t>(song_base + 32));
      if (out_song_handles) {
        memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(out_song_handles + (i * 4)),
                                         song->handle);
      }
      // 0.4.0: the Jukebox's list of the title's songs, with the names the title gives XMP.
      XmpChooser::Get().AddOriginal(rex::string::to_utf8(song->file_path), rex::string::to_utf8(song->name),
                                    rex::string::to_utf8(song->artist), rex::string::to_utf8(song->album));
      playlist->songs.emplace_back(std::move(song));
    }
  }
  if (out_playlist_handle) {
    memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(out_playlist_handle),
                                     playlist->handle);
  }
  playlist->storage_ptr = out_playlist_handle;
  if (XmpLog()) {
    REXKRNL_INFO("XMP: playlist {:08X} '{}' created at {:08X}: {} songs, the first '{}'", playlist->handle,
                 rex::string::to_utf8(playlist_name), out_playlist_handle, playlist->songs.size(),
                 playlist->songs.empty() ? std::string() : rex::string::to_utf8(playlist->songs[0]->file_path));
  }

  auto global_lock = global_critical_region_.Acquire();
  playlists_.insert({playlist->handle, playlist.get()});
  playlist.release();
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPDeleteTitlePlaylist(uint32_t playlist_handle, uint32_t storage_ptr) {
  REXKRNL_DEBUG("XMPDeleteTitlePlaylist({:08X}, storage {:08X})", playlist_handle, storage_ptr);
  auto global_lock = global_critical_region_.Acquire();
  Playlist* playlist = FindPlaylist(playlist_handle, storage_ptr);
  if (!playlist) {
    // burnout-nx: Burnout Revenge deletes before it creates, with handles it never had: not an error of ours.
    REXKRNL_DEBUG("Playlist {:08X} not found (delete)", playlist_handle);
    return X_E_NOTFOUND;
  }
  if (XmpLog()) REXKRNL_INFO("XMP: playlist {:08X} deleted", playlist->handle);
  if (playlist == active_playlist_) {
    XMPStop(0);
  }
  playlists_.erase(playlist->handle);
  delete playlist;
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPPlayTitlePlaylist(uint32_t playlist_handle, uint32_t song_handle, uint32_t storage_ptr) {
  REXKRNL_DEBUG("XMPPlayTitlePlaylist({:08X}, {:08X}, storage {:08X})", playlist_handle, song_handle, storage_ptr);
  auto global_lock = global_critical_region_.Acquire();
  Playlist* playlist = FindPlaylist(playlist_handle, storage_ptr);
  if (!playlist) {
    if (XmpLog()) REXKRNL_INFO("XMP: play of playlist {:08X} (storage {:08X}): not found", playlist_handle, storage_ptr);
    return X_E_NOTFOUND;
  }

  // burnout-nx: Xenia stopped here while the system held the playback controller (the title gives it back with
  // XMPSetPlaybackController at start-up). A console with no music of the user's own playing still plays the
  // title's playlist; so does this one (xmp_title_playback).
  if (playback_client_ == PlaybackClient::kSystem && !REXCVAR_GET(xmp_title_playback)) {
    REXKRNL_WARN("XMPPlayTitlePlaylist: System playback is enabled!");
    return X_E_SUCCESS;
  }

  int index = 0;
  for (size_t i = 0; song_handle && i < playlist->songs.size(); ++i) {
    if (playlist->songs[i]->handle == song_handle) index = int(i);
  }
  if (XmpLog()) {
    REXKRNL_INFO("XMP: playlist {:08X} played from song {} of {} (behaviour {}, repeat {})", playlist->handle, index,
                 playlist->songs.size(), uint32_t(playback_mode_), uint32_t(repeat_mode_));
  }
  active_playlist_ = playlist;
  Apply(player_.Play(playlist->songs.size(), index));
  kernel_state_->BroadcastNotification(kMsgPlaybackBehaviorChanged, 1);
  return X_E_SUCCESS;
}

// 0.3.3: XMPContinue and XMPPause notify only when they change the state. Burnout Revenge calls XMPContinue every
// frame on some screens (175 calls in a race route on the PC, run xmp_trace1); each call broadcast the state, and
// the game answers an idle notification by starting its next song (sub_822CB4F0).
X_HRESULT XmpApp::XMPContinue() {
  REXKRNL_DEBUG("XMPContinue()");
  auto global_lock = global_critical_region_.Acquire();
  if (pending_skip_ && player_.state() == XmpTitlePlayer::State::kPaused) {
    // 0.4.0: the song paused was taken out of the Jukebox's choice meanwhile: the title starts its next one.
    REXKRNL_INFO("XMP: continue after a Jukebox change: the title starts its next song");
    active_playlist_ = nullptr;
    Apply(player_.Stop());
    return X_E_SUCCESS;
  }
  Apply(player_.Continue());
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPStop(uint32_t unk) {
  assert_zero(unk);
  REXKRNL_DEBUG("XMPStop({:08X})", unk);
  auto global_lock = global_critical_region_.Acquire();
  active_playlist_ = nullptr;  // ?
  Apply(player_.Stop());  // burnout-nx: the song stopped too
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPPause() {
  REXKRNL_DEBUG("XMPPause()");
  auto global_lock = global_critical_region_.Acquire();
  Apply(player_.Pause());
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPNext() {
  REXKRNL_DEBUG("XMPNext()");
  auto global_lock = global_critical_region_.Acquire();
  if (!active_playlist_ || active_playlist_->songs.empty()) return X_E_NOTFOUND;
  Apply(player_.Step(+1));  // burnout-nx: the song played too
  return X_E_SUCCESS;
}

X_HRESULT XmpApp::XMPPrevious() {
  REXKRNL_DEBUG("XMPPrevious()");
  auto global_lock = global_critical_region_.Acquire();
  if (!active_playlist_ || active_playlist_->songs.empty()) return X_E_NOTFOUND;
  Apply(player_.Step(-1));  // burnout-nx: the song played too
  return X_E_SUCCESS;
}

void XmpApp::OnStateChanged() {
  kernel_state_->BroadcastNotification(kMsgStateChanged,
                                       static_cast<uint32_t>(state_.load(std::memory_order_relaxed)));
}

X_HRESULT XmpApp::DispatchMessageSync(uint32_t message, uint32_t buffer_ptr,
                                      uint32_t buffer_length) {
  // NOTE: buffer_length may be zero or valid.
  auto buffer = memory_->TranslateVirtual(buffer_ptr);
  switch (message) {
    case 0x00070002: {
      assert_true(!buffer_length || buffer_length == 12);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      uint32_t storage_ptr = memory::load_and_swap<uint32_t>(buffer + 4);
      uint32_t song_handle = memory::load_and_swap<uint32_t>(buffer + 8);  // 0?
      uint32_t playlist_handle =
          memory::load_and_swap<uint32_t>(memory_->TranslateVirtual(storage_ptr));
      assert_true(xmp_client == 0x00000002);
      return XMPPlayTitlePlaylist(playlist_handle, song_handle, storage_ptr);
    }
    case 0x00070003: {
      assert_true(!buffer_length || buffer_length == 4);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      assert_true(xmp_client == 0x00000002);
      return XMPContinue();
    }
    case 0x00070004: {
      assert_true(!buffer_length || buffer_length == 8);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      uint32_t unk = memory::load_and_swap<uint32_t>(buffer + 4);
      assert_true(xmp_client == 0x00000002);
      return XMPStop(unk);
    }
    case 0x00070005: {
      assert_true(!buffer_length || buffer_length == 4);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      assert_true(xmp_client == 0x00000002);
      return XMPPause();
    }
    case 0x00070006: {
      assert_true(!buffer_length || buffer_length == 4);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      assert_true(xmp_client == 0x00000002);
      return XMPNext();
    }
    case 0x00070007: {
      assert_true(!buffer_length || buffer_length == 4);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      assert_true(xmp_client == 0x00000002);
      return XMPPrevious();
    }
    case 0x00070008: {
      assert_true(!buffer_length || buffer_length == 16);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> playback_mode;
        rex::be<uint32_t> repeat_mode;
        rex::be<uint32_t> flags;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 16);

      assert_true(args->xmp_client == 0x00000002 || args->xmp_client == 0x00000000);
      REXKRNL_DEBUG("XMPSetPlaybackBehavior({:08X}, {:08X}, {:08X})", uint32_t(args->playback_mode),
                    uint32_t(args->repeat_mode), uint32_t(args->flags));
      playback_mode_ = static_cast<PlaybackMode>(uint32_t(args->playback_mode));
      repeat_mode_ = static_cast<RepeatMode>(uint32_t(args->repeat_mode));
      unknown_flags_ = args->flags;
      {
        auto global_lock = global_critical_region_.Acquire();
        player_.SetBehavior(uint32_t(args->playback_mode), uint32_t(args->repeat_mode));
      }
      kernel_state_->BroadcastNotification(kMsgPlaybackBehaviorChanged, 0);
      return X_E_SUCCESS;
    }
    case 0x00070009: {
      assert_true(!buffer_length || buffer_length == 8);
      uint32_t xmp_client = memory::load_and_swap<uint32_t>(buffer + 0);
      uint32_t state_ptr = memory::load_and_swap<uint32_t>(buffer + 4);  // out ptr to 4b - expect 0
      assert_true(xmp_client == 0x00000002);
      return XMPGetStatus(state_ptr);
    }
    case 0x0007000B: {
      assert_true(!buffer_length || buffer_length == 8);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> volume_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 8);

      assert_true(args->xmp_client == 0x00000002);
      REXKRNL_DEBUG("XMPGetVolume({:08X})", uint32_t(args->volume_ptr));
      memory::store_and_swap<float>(memory_->TranslateVirtual(args->volume_ptr), volume_);
      return X_E_SUCCESS;
    }
    case 0x0007000C: {
      assert_true(!buffer_length || buffer_length == 8);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<float> value;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 8);

      assert_true(args->xmp_client == 0x00000002);
      REXKRNL_DEBUG("XMPSetVolume({:g})", float(args->value));
      volume_ = args->value;
      return X_E_SUCCESS;
    }
    case 0x0007000D: {
      assert_true(!buffer_length || buffer_length == 36);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> storage_ptr;
        rex::be<uint32_t> storage_size;
        rex::be<uint32_t> songs_ptr;
        rex::be<uint32_t> song_count;
        rex::be<uint32_t> playlist_name_ptr;
        rex::be<uint32_t> flags;
        rex::be<uint32_t> song_handles_ptr;
        rex::be<uint32_t> playlist_handle_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 36);

      memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->playlist_handle_ptr),
                                       args->storage_ptr);
      assert_true(args->xmp_client == 0x00000002 || args->xmp_client == 0x00000000);
      std::u16string playlist_name;
      if (!args->playlist_name_ptr) {
        playlist_name = u"";
      } else {
        playlist_name = memory::load_and_swap<std::u16string>(
            memory_->TranslateVirtual(args->playlist_name_ptr));
      }
      // dummy_alloc_ptr is the result of a XamAlloc of storage_size.
      assert_true(uint32_t(args->storage_size) == 4 + uint32_t(args->song_count) * 128);
      return XMPCreateTitlePlaylist(args->songs_ptr, args->song_count, args->playlist_name_ptr,
                                    playlist_name, args->flags, args->song_handles_ptr,
                                    args->storage_ptr);
    }
    case 0x0007000E: {
      assert_true(!buffer_length || buffer_length == 12);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> unk_ptr;  // 0
        rex::be<uint32_t> info_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 12);

      auto info = memory_->TranslateVirtual(args->info_ptr);
      assert_true(args->xmp_client == 0x00000002);
      assert_zero(args->unk_ptr);
      REXKRNL_DEBUG("XMPGetInfo?({:08X}, {:08X})", uint32_t(args->unk_ptr),
                    uint32_t(args->info_ptr));  // burnout-nx: was an error line at every call
      auto global_lock = global_critical_region_.Acquire();
      const int song_index = player_.song();
      if (!active_playlist_ || size_t(song_index) >= active_playlist_->songs.size()) {
        return X_E_FAIL;
      }
      auto& song = active_playlist_->songs[song_index];
      memory::store_and_swap<uint32_t>(info + 0, song->handle);
      memory::store_and_swap<std::u16string>(info + 4 + 572 + 0, song->name);
      memory::store_and_swap<std::u16string>(info + 4 + 572 + 40, song->artist);
      memory::store_and_swap<std::u16string>(info + 4 + 572 + 80, song->album);
      memory::store_and_swap<std::u16string>(info + 4 + 572 + 120, song->album_artist);
      memory::store_and_swap<std::u16string>(info + 4 + 572 + 160, song->genre);
      memory::store_and_swap<uint32_t>(info + 4 + 572 + 200, song->track_number);
      memory::store_and_swap<uint32_t>(info + 4 + 572 + 204, song->duration_ms);
      memory::store_and_swap<uint32_t>(info + 4 + 572 + 208, static_cast<uint32_t>(song->format));
      return X_E_SUCCESS;
    }
    case 0x00070013: {
      assert_true(!buffer_length || buffer_length == 8);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> storage_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 8);

      uint32_t playlist_handle =
          memory::load_and_swap<uint32_t>(memory_->TranslateVirtual(args->storage_ptr));
      assert_true(args->xmp_client == 0x00000002 || args->xmp_client == 0x00000000);
      return XMPDeleteTitlePlaylist(playlist_handle, args->storage_ptr);
    }
    case 0x0007001A: {
      // XMPSetPlaybackController
      assert_true(!buffer_length || buffer_length == 12);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> controller;
        rex::be<uint32_t> playback_client;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 12);

      // burnout-nx 0.3.3: Burnout Revenge's XMPRestoreBackgroundMusic passes 4 when the controller it read before its
      // override was not 0 (now that XMPGetPlaybackController reports 1).
      assert_true((args->xmp_client == 0x00000002 &&
                   (args->controller == 0x00000000 || args->controller == 0x00000004)) ||
                  (args->xmp_client == 0x00000000 && args->controller == 0x00000001));
      REXKRNL_DEBUG("XMPSetPlaybackController({:08X}, {:08X})", uint32_t(args->controller),
                    uint32_t(args->playback_client));

      playback_client_ = PlaybackClient(uint32_t(args->playback_client));
      kernel_state_->BroadcastNotification(kMsgPlaybackControllerChanged, !args->playback_client);
      return X_E_SUCCESS;
    }
    case 0x0007001B: {
      // XMPGetPlaybackController
      assert_true(!buffer_length || buffer_length == 12);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> controller_ptr;
        rex::be<uint32_t> locked_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 12);

      assert_true(args->xmp_client == 0x00000002);
      REXKRNL_DEBUG("XMPGetPlaybackController({:08X}, {:08X}, {:08X})", uint32_t(args->xmp_client),
                    uint32_t(args->controller_ptr), uint32_t(args->locked_ptr));
      // burnout-nx 0.4.0: 0 again, as Xenia has it. 0.3.3 answered 1, reading Burnout Revenge's "IsInControl" as
      // "the title is in control"; it is the other way round. With 1 the game greys out MUSIC VOLUME in its Pause >
      // Options (the player's own music would be in control): PC runs cmp032_opts (0.3.2, 0: MUSIC VOLUME chosen and
      // changed) and jb_pages2 (1: MUSIC VOLUME skipped by the cursor). 1 is right only while a user's own music
      // plays, which a Switch never has.
      const uint32_t controller = 0;
      memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->controller_ptr), controller);
      memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->locked_ptr), 0);

      if (!XThread::GetCurrentThread()->main_thread()) {
        // Atrain spawns a thread 82437FD0 to call this in a tight loop forever.
        XmpPollDelay(std::chrono::milliseconds(10));  // port 143
      }

      return X_E_SUCCESS;
    }
    case 0x00070025: {
      // Port 896: XMPCreateTitlePlaylistEnumerator(xmp_client, unk_1, scratch_ptr): the XMP side of a title playlist
      // enumerator. The result is empty (see XamCreateEnumeratorHandle); the buffer is read for its three words only
      // when it is there and large enough, and a short or missing one is refused.
      static const bool enumerator_on = REXCVAR_GET(xmp_create_title_playlist_enumerator);
      if (!enumerator_on) {
        break;
      }
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> unk_1;
        rex::be<uint32_t> scratch_ptr;
      }* args = buffer_ptr ? memory_->TranslateVirtual<decltype(args)>(buffer_ptr) : nullptr;
      static_assert_size(decltype(*args), 12);
      if (!args || (buffer_length && buffer_length < 12)) {
        return X_E_INVALIDARG;
      }

      REXKRNL_DEBUG("XMPCreateTitlePlaylistEnumerator({:08X}, {:08X}, {:08X}) -> 0 entries",
                    uint32_t(args->xmp_client), uint32_t(args->unk_1), uint32_t(args->scratch_ptr));
      return X_E_SUCCESS;
    }
    case 0x00070029: {
      // XMPGetPlaybackBehavior
      assert_true(!buffer_length || buffer_length == 16);
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> playback_mode_ptr;
        rex::be<uint32_t> repeat_mode_ptr;
        rex::be<uint32_t> unk3_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 16);

      assert_true(args->xmp_client == 0x00000002 || args->xmp_client == 0x00000000);
      REXKRNL_DEBUG("XMPGetPlaybackBehavior({:08X}, {:08X}, {:08X})",
                    uint32_t(args->playback_mode_ptr), uint32_t(args->repeat_mode_ptr),
                    uint32_t(args->unk3_ptr));
      if (args->playback_mode_ptr) {
        memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->playback_mode_ptr),
                                         static_cast<uint32_t>(playback_mode_));
      }
      if (args->repeat_mode_ptr) {
        memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->repeat_mode_ptr),
                                         static_cast<uint32_t>(repeat_mode_));
      }
      if (args->unk3_ptr) {
        memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->unk3_ptr), unknown_flags_);
      }
      return X_E_SUCCESS;
    }
    case 0x0007002E: {
      assert_true(!buffer_length || buffer_length == 12);
      // Query of size for XamAlloc - the result of the alloc is passed to
      // 0x0007000D.
      struct {
        rex::be<uint32_t> xmp_client;
        rex::be<uint32_t> song_count;
        rex::be<uint32_t> size_ptr;
      }* args = memory_->TranslateVirtual<decltype(args)>(buffer_ptr);
      static_assert_size(decltype(*args), 12);

      assert_true(args->xmp_client == 0x00000002 || args->xmp_client == 0x00000000);
      // We don't use the storage, so just fudge the number.
      memory::store_and_swap<uint32_t>(memory_->TranslateVirtual(args->size_ptr),
                                       4 + uint32_t(args->song_count) * 128);
      return X_E_SUCCESS;
    }
    case 0x0007003D: {
      // XMPCaptureOutput - not sure how this works :/
      REXKRNL_DEBUG("XMPCaptureOutput(...)");
      assert_always("XMP output not unimplemented");
      return X_E_FAIL;
    }
  }
  REXKRNL_ERROR(
      "Unimplemented XMP message app={:08X}, msg={:08X}, arg1={:08X}, "
      "arg2={:08X}",
      app_id(), message, buffer_ptr, buffer_length);
  return X_E_FAIL;
}

}  // namespace apps
}  // namespace xam
}  // namespace kernel
}  // namespace rex
