// burnout-nx (2026-12-02, release 0.5.0): the game's side of the plugin system (burnout_plugins.h).
//
// Until 0.4.2 the one "code" mod, the Jukebox, was part of this program and only its switch was a mod. From 0.5.0 a
// mod of kind = plugin brings its own code (a module in its folder), and this file is all the program keeps of any of
// them: it loads the modules (plugins/host) and lends them
//   - the music player's choice of song (rex XmpChooser) and its FLAC / WAV decoder's view of a file,
//   - the game's own EA TRAX switches (burnout_trax.h),
//   - a page in the game's menus, drawn by the program in the game's manner (burnout_mod_pages.h),
//   - the game's memory, checked against the game's heaps before every access.
// With no plugin mod on, nothing here runs after Start and the game is as without mods.
#include "burnout_plugins.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include <rex/audio/custom_music.h>
#include <rex/filesystem.h>
#include <rex/filesystem/burnout_mods.h>
#include <rex/input/agent_pads.h>
#include <rex/kernel/xam/apps/xmp_chooser.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/system/kernel_state.h>
#include <rex/thread.h>

#include <bnx_plugin_host.h>

#include "burnout_menu_patch.h"
#include "burnout_mod_pages.h"
#include "burnout_trax.h"
#include "mp/mp_online.h"
#include "renut_engine/dlc_install.h"

#include <fstream>
#include <string>

#include <rex/string/utf8.h>

namespace rex::ui {
bool GameInputBlocked();
}

#if defined(__SWITCH__)
namespace rex::kernel::xam {
enum class SwitchKeyboardResult { kAccepted, kCancelled, kUnavailable };
SwitchKeyboardResult ShowSwitchKeyboard(const std::u16string& title, const std::u16string& description,
                                        const std::u16string& default_text, uint32_t flags, uint32_t max_chars,
                                        std::u16string& out_text);
}  // namespace rex::kernel::xam
#endif

#ifndef BURNOUT_NX_VERSION
#define BURNOUT_NX_VERSION "0.0.0"
#endif

namespace burnout::plugins {
namespace {

using rex::kernel::xam::apps::XmpChoice;
using rex::kernel::xam::apps::XmpChooser;
using rex::kernel::xam::apps::XmpChooserFunctions;

bool g_started = false;
std::mutex g_mutex;
std::vector<std::unique_ptr<rex::thread::Thread>> g_threads;  // the plugins' task workers (kept for the run)
std::string g_trax_owner;                                     // the plugin told of the EA TRAX switches

void Put(char* dst, size_t room, const std::string& s) {
  const size_t n = std::min(room - 1, s.size());
  std::memcpy(dst, s.data(), n);
  dst[n] = 0;
}
template <size_t N>
std::string Get(const char (&field)[N]) {
  return std::string(field, strnlen(field, N));
}

// A range of the game's memory a plugin may touch: inside one of the game's heaps, with the access asked for.
bool GuestRange(uint32_t address, uint32_t size, bool write) {
  auto* memory = REX_KERNEL_MEMORY();
  if (!memory || !size || size > (16u << 20) || address + size < address) return false;
  const auto* heap = memory->LookupHeap(address);
  if (!heap || memory->LookupHeap(address + size - 1) != heap) return false;
  const auto access = const_cast<rex::memory::BaseHeap*>(heap)->QueryRangeAccess(address, address + size - 1);
  if (write) return access == rex::memory::PageAccess::kReadWrite;
  return access == rex::memory::PageAccess::kReadOnly || access == rex::memory::PageAccess::kReadWrite ||
         access == rex::memory::PageAccess::kExecuteReadOnly || access == rex::memory::PageAccess::kExecuteReadWrite;
}

// MP-B 0.1.0: the active player file's name, as last saved: <user data root>/<profile>/454107DC/00000001/
// Player Files/Player Files, an MC02 file whose name is a NUL-ended string at offset 0x1C. The newest of the
// profiles' files when there are several.
bool ReadPlayerName(std::string* name) {
  std::error_code ec;
  const std::filesystem::path& root = renut::dlc::UserDataRoot();
  if (root.empty()) return false;
  std::filesystem::path best;
  std::filesystem::file_time_type best_time{};
  for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
    const auto file = entry.path() / "454107DC" / "00000001" / "Player Files" / "Player Files";
    if (!std::filesystem::is_regular_file(file, ec)) continue;
    const auto when = std::filesystem::last_write_time(file, ec);
    if (best.empty() || when > best_time) {
      best = file;
      best_time = when;
    }
  }
  if (best.empty()) return false;
  std::ifstream in(best, std::ios::binary);
  char head[0xE0] = {};
  in.read(head, sizeof(head));
  if (in.gcount() < std::streamsize(sizeof(head)) || std::memcmp(head, "MC02", 4) != 0) return false;
  const char* text = head + 0x1C;
  *name = std::string(text, strnlen(text, sizeof(head) - 0x1C));
  return true;
}

bnx::GameServices Services() {
  bnx::GameServices s;
  s.log = [](int level, const std::string& text) {
    if (level == BNX_LOG_ERROR) REXLOG_ERROR("{}", text);
    else if (level == BNX_LOG_WARN) REXLOG_WARN("{}", text);
    else REXLOG_INFO("{}", text);
  };
  // An SDK thread: a std::thread cannot be made in the Switch build (see xmp_app.cpp).
  s.start_thread = [](const std::string& name, std::function<void()> body) {
    rex::thread::Thread::CreationParameters params;
    params.stack_size = 512 * 1024;
    auto thread = rex::thread::Thread::Create(params, std::move(body));
    if (!thread) return false;
    thread->set_name(name);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_threads.push_back(std::move(thread));
    return true;
  };
  s.track_probe = [](const std::filesystem::path& file, BnxTrackTags* tags, std::string* error) {
    rex::audio::CustomTrackInfo info;
    if (!rex::audio::ReadCustomTrackInfo(rex::path_to_utf8(file), &info, error)) return false;
    Put(tags->title, sizeof(tags->title), info.title);
    Put(tags->artist, sizeof(tags->artist), info.artist);
    Put(tags->album, sizeof(tags->album), info.album);
    return true;
  };
  s.music_set_chooser = [](const std::string& id, const std::filesystem::path& folder, const BnxMusicChooser* c, void* user) {
    XmpChooserFunctions f;
    if (c->on_original)
      f.on_original = [c, user](int number, const std::string& path, const std::string& title, const std::string& artist,
                                const std::string& album) {
        c->on_original(user, number, path.c_str(), title.c_str(), artist.c_str(), album.c_str());
      };
    f.choose = [c, user, folder, id](const std::string& title_path, int requested) {
      BnxSongChoice out{};
      out.as_asked = 1;
      out.requested = requested;
      c->choose(user, title_path.c_str(), &out);
      XmpChoice choice;
      choice.requested = requested;
      choice.as_asked = out.as_asked != 0;
      choice.silence = out.silence != 0;
      choice.id = Get(out.id);
      choice.title = Get(out.title);
      choice.artist = Get(out.artist);
      choice.album = Get(out.album);
      const std::string path = Get(out.path);
      if (out.mod_file && !path.empty()) {
        std::filesystem::path full;
        if (!bnx::ResolveInFolder(folder, path, &full)) {
          REXLOG_WARN("[plugins] {}: the song '{}' is not a file of its folder: the game's song is played", id, path);
          XmpChoice asked;
          asked.requested = requested;
          return asked;
        }
        choice.host = true;
        choice.path = rex::path_to_utf8(full);
      } else {
        choice.path = path;
      }
      return choice;
    };
    if (c->on_song_failed)
      f.song_failed = [c, user](const std::string& song, const std::string& why) { c->on_song_failed(user, song.c_str(), why.c_str()); };
    if (c->on_player_state)
      f.player_state = [c, user](bool playing, bool paused, bool parked) { c->on_player_state(user, playing, paused, parked); };
    if (c->current_eligible) f.current_eligible = [c, user] { return c->current_eligible(user) != 0; };
    if (c->has_eligible) f.has_eligible = [c, user] { return c->has_eligible(user) != 0; };
    if (c->on_song_started)
      f.song_started = [c, user](const XmpChoice& song) {
        BnxSongChoice b{};
        b.as_asked = song.as_asked;
        b.silence = song.silence;
        b.mod_file = song.host;
        b.requested = song.requested;
        Put(b.path, sizeof(b.path), song.path);
        Put(b.id, sizeof(b.id), song.id);
        Put(b.title, sizeof(b.title), song.title);
        Put(b.artist, sizeof(b.artist), song.artist);
        Put(b.album, sizeof(b.album), song.album);
        c->on_song_started(user, &b);
      };
    if (!XmpChooser::Get().Set(id, std::move(f))) return false;
    if (c->size >= offsetof(BnxMusicChooser, on_original_enabled) + sizeof(c->on_original_enabled) && c->on_original_enabled) {
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_trax_owner = id;
      }
      burnout::trax::SetObserver([c, user](int number, bool on) { c->on_original_enabled(user, number, on ? 1u : 0u); });
    }
    return true;
  };
  s.music_reevaluate = [] { XmpChooser::Get().Changed(); };
  s.original_enabled = [](int number) { return burnout::trax::Enabled(number); };
  s.set_original_enabled = [](int number, bool on) { return burnout::trax::SetEnabled(number, on); };
  // 0.5.1: the player's state and controls, for a page's media area.
  s.music_status = [](BnxMusicStatus* out) {
    const auto st = XmpChooser::Get().Status();
    out->playing = st.playing;
    out->paused = st.paused;
    out->user_paused = st.user_paused;
    out->loaded = st.loaded;
    out->elapsed_ms = st.elapsed_ms;
    out->duration_ms = st.duration_ms;
    return true;
  };
  s.music_control = [](uint32_t action) {
    using rex::kernel::xam::apps::XmpControl;
    return XmpChooser::Get().Control(action == BNX_MUSIC_NEXT ? XmpControl::kNext
                                     : action == BNX_MUSIC_PAUSE ? XmpControl::kPause : XmpControl::kResume);
  };
  s.guest_read = [](uint32_t address, void* dst, uint32_t size) {
    if (!GuestRange(address, size, false)) return false;
    std::memcpy(dst, REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(address), size);
    return true;
  };
  s.guest_write = [](uint32_t address, const void* src, uint32_t size) {
    if (!GuestRange(address, size, true)) return false;
    std::memcpy(REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(address), src, size);
    return true;
  };
  s.guest_alloc = [](uint32_t size) -> uint32_t {
    auto* memory = REX_KERNEL_MEMORY();
    if (!memory || !size || size > (1u << 20)) return 0;
    return memory->SystemHeapAlloc(size);
  };
  s.page_register = [](const std::string& id, const BnxPage* page) { return burnout::mod_pages::RegisterPluginPage(id, page); };
  // `requires`: a mod of files (or any mod that is not a plugin) that was loaded at this start.
  s.mod_present = [](const std::string& id, std::string* version) {
    for (const rex::filesystem::ModInfo& mod : rex::filesystem::ListMods())
      if (mod.running && !mod.plugin && mod.id == id) {
        *version = mod.version;
        return true;
      }
    return false;
  };
  s.drop = [](const std::string& id) {
    bool trax;
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      trax = g_trax_owner == id;
      if (trax) g_trax_owner.clear();
    }
    if (trax) burnout::trax::SetObserver({});
    XmpChooser::Get().Clear(id);
    burnout::mod_pages::DropPluginPages(id);
  };
  // MP-B 0.1.0
  s.text_input = [](const std::string& header, const std::string& guide, const std::string& initial, uint32_t max_chars,
                    std::string* out) -> uint32_t {
#if defined(__SWITCH__)
    std::u16string text;
    const auto r = rex::kernel::xam::ShowSwitchKeyboard(rex::string::to_utf16(header), rex::string::to_utf16(guide),
                                                        rex::string::to_utf16(initial), 0, max_chars, text);
    if (r == rex::kernel::xam::SwitchKeyboardResult::kUnavailable) return 2;
    if (r != rex::kernel::xam::SwitchKeyboardResult::kAccepted) return 0;
    *out = rex::string::to_utf8(text);
    return 1;
#else
    (void)header, (void)guide, (void)initial, (void)max_chars;
    // The PC build has no keyboard page: the plugin's settings file instead (2). Test runs only: BNX_TEST_TEXT
    // holds the answers of the keyboards a run opens, in order, separated by '|'; "<cancel>" is a cancelled one.
    const char* answers = std::getenv("BNX_TEST_TEXT");
    if (!answers) return 2;
    static std::mutex mutex;
    static size_t next = 0;
    std::lock_guard lock(mutex);
    std::vector<std::string> parts;
    for (const char* at = answers;;) {
      const char* end = std::strchr(at, '|');
      parts.emplace_back(at, end ? size_t(end - at) : std::strlen(at));
      if (!end) break;
      at = end + 1;
    }
    if (next >= parts.size() || parts[next] == "<cancel>") {
      ++next;
      REXLOG_INFO("[plugins] test keyboard '{}': cancelled", header);
      return 0;
    }
    *out = parts[next++];
    REXLOG_INFO("[plugins] test keyboard '{}': answered", header);
    return 1;
#endif
  };
  s.online_set = [](const void* owner, const BnxOnline* online) { return burnout::mp::SetPluginOnline(owner, online); };
  s.player_name = [](std::string* name) { return ReadPlayerName(name); };
  s.mods_list = [](std::vector<bnx::ModEntry>* mods) {
    for (const rex::filesystem::ModInfo& m : rex::filesystem::ListMods())
      mods->push_back({m.folder, m.id, m.name, m.version, m.enabled, m.plugin, m.running});
    return true;
  };
  s.page_open = [](const std::string& id) {
    if (!burnout::mod_pages::HasPluginPage(id)) return false;
    burnout::mod_pages::OpenPlugin(id, id, burnout::mod_pages::From::kOverlay);
    return true;
  };
  s.page_close = [](const std::string& id) { burnout::mod_pages::ClosePlugin(id); };
  s.pad_connect = [](uint32_t user, bool on) { return rex::input::ConnectAgentPad(user, on); };
  s.pad_set = [](uint32_t user, const BnxPad& p, uint32_t hold_ms) {
    return rex::input::SetAgentPad(user, {p.buttons, p.left_trigger, p.right_trigger, p.lx, p.ly, p.rx, p.ry}, hold_ms);
  };
  s.game_state = [](BnxGameState* out) {
    out->screen = burnout::menu_patch::CurrentScreen();
    out->popup = burnout::menu_patch::PopupUp() ? 1 : 0;
    out->input_blocked = rex::ui::GameInputBlocked() ? 1 : 0;
    out->pads = rex::input::AgentPadStatus();
    return true;
  };
  return s;
}

}  // namespace

void Start() {
  if (g_started) return;
  g_started = true;
  auto& host = bnx::PluginHost::Get();
  host.Configure(BURNOUT_NX_VERSION, Services());
  const auto root = rex::filesystem::ModsRoot();
  int plugins = 0, running = 0;
  for (const rex::filesystem::ModInfo& mod : rex::filesystem::ListMods()) {
    if (!mod.running || !mod.code) continue;  // off, a need not met, or a mod of files
    const auto folder = root / rex::to_path(mod.folder);
    if (!mod.plugin) {
      // kind = code: a mod that was part of the program up to 0.4.2 (the Jukebox). The program has none now.
      const std::string why = "this version has no built-in mod '" + mod.id + "': install the mod's own 0.5.0 files (its plugin module)";
      REXLOG_WARN("[plugins] {}: not loaded: {}", mod.folder, why);
      rex::filesystem::ReportModNotRunning(mod.folder, why);
      continue;
    }
    ++plugins;
    if (host.Load(folder, rex::path_to_utf8(folder))) {
      ++running;
    } else {
      rex::filesystem::ReportModNotRunning(mod.folder, host.Status(mod.folder).problem);
    }
  }
  REXLOG_INFO("[plugins] host {} (interface {}): {} of {} plugin mod(s) running", BURNOUT_NX_VERSION, BNX_PLUGIN_ABI, running, plugins);
}

void Shutdown() {
  if (g_started) bnx::PluginHost::Get().Shutdown();
}

bool Running(const std::string& id) { return bnx::PluginHost::Get().Running(id); }

}  // namespace burnout::plugins
