// burnout-nx (2026-11-30, the Jukebox mod, release 0.4.0): the game's side of the Jukebox (the SDK's side is
// sdk/src/kernel/xam/apps/xmp_jukebox.cpp).
//
// - Start: the Jukebox runs when its mod (id "jukebox", mods/jukebox/mod.ini, kind = code) was loaded at this start.
//   Off, nothing here runs and the game's EA Trax are 0.3.3's.
// - The song banner and the menus' TRAX box show the song the game started, from its own table: the music manager
//   (0x8268748C) keeps, for each of its 41 songs, three pointers at +236 + 12 * n (title, artist, album; sub_822AD928
//   fills them, sub_822ADAD0 passes them to the banner). When the Jukebox plays another song than the one the game
//   asked for, the asked song's three pointers are pointed at the playing song's names (guest memory of our own) and
//   put back at the next song, so the banner and the box name what is heard. Checked before every write: the manager's
//   song count (+732) is 41 and the pointers are guest addresses.
#include "burnout_jukebox.h"

#include <array>
#include <cstring>
#include <mutex>
#include <string>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/mods.h>
#include <rex/kernel/xam/apps/xmp_jukebox.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/string/utf8.h>
#include <rex/system/kernel_state.h>

REXCVAR_DECLARE(bool, jukebox);

namespace burnout::jukebox {
namespace {

using rex::kernel::xam::apps::JukeboxSong;
using rex::kernel::xam::apps::XmpJukebox;

constexpr uint32_t kManager = 0x8268748C;  // the EA Trax manager (0x825FB780 + 0x90000 - 17140)
constexpr uint32_t kSongCount = 732;       // +732: the songs found (41)
constexpr uint32_t kNames = 236;           // +236 + 12 * n: title, artist, album (string pointers)
constexpr uint32_t kSongs = 41;
constexpr uint32_t kNameChars = 96;        // a name's room in our strings (UTF-16, the end included)

std::mutex g_mutex;
bool g_started = false;
uint32_t g_strings = 0;           // 3 * kNameChars UTF-16 code units of guest memory
int g_patched = -1;               // the song whose pointers are ours now
std::array<uint32_t, 3> g_saved{};  // its own pointers

uint8_t* Mem(uint32_t va) { return REX_KERNEL_MEMORY()->TranslateVirtual<uint8_t*>(va); }
uint32_t Ld32(uint32_t va) {
  uint32_t v;
  std::memcpy(&v, Mem(va), 4);
  return __builtin_bswap32(v);
}
void St32(uint32_t va, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(Mem(va), &v, 4);
}
bool GuestPointer(uint32_t p) { return p >= 0x40000000u; }  // (the strings live in the 0xF... heaps on the PC)

bool ManagerReady() {
  if (Ld32(kManager + kSongCount) != kSongs) return false;
  for (uint32_t n = 0; n < kSongs; ++n)
    for (uint32_t k = 0; k < 3; ++k)
      if (!GuestPointer(Ld32(kManager + kNames + 12 * n + 4 * k)) && Ld32(kManager + kNames + 12 * n + 4 * k) != 0)
        return false;
  return true;
}

// UTF-8 to big-endian UTF-16 in our string slot k (cut to fit; the game's font draws what it has glyphs for).
uint32_t PutName(int k, const std::string& utf8) {
  const uint32_t at = g_strings + uint32_t(k) * kNameChars * 2;
  std::u16string w = rex::string::to_utf16(utf8);
  if (w.size() > kNameChars - 1) {
    w.resize(kNameChars - 4);
    w += u"...";
  }
  uint8_t* p = Mem(at);
  for (size_t i = 0; i < w.size(); ++i) {
    p[i * 2] = uint8_t(w[i] >> 8);
    p[i * 2 + 1] = uint8_t(w[i]);
  }
  p[w.size() * 2] = p[w.size() * 2 + 1] = 0;
  return at;
}

void RestoreLocked() {
  if (g_patched < 0) return;
  const uint32_t slot = kManager + kNames + 12 * uint32_t(g_patched);
  for (uint32_t k = 0; k < 3; ++k) St32(slot + 4 * k, g_saved[k]);
  g_patched = -1;
}

void OnSongStarted(const JukeboxSong& song) {
  std::lock_guard<std::mutex> lock(g_mutex);
  RestoreLocked();
  if (song.as_asked || song.requested < 0 || song.requested >= int(kSongs)) return;
  if (!g_strings) {
    g_strings = REX_KERNEL_MEMORY()->SystemHeapAlloc(3 * kNameChars * 2);
    if (!g_strings) return;
  }
  if (!ManagerReady()) {
    static bool said = false;
    if (!said) {
      const uint32_t slot0 = kManager + kNames;
      REXLOG_WARN("[jukebox] the EA Trax manager is not where expected (songs {}, song 0's names {:08X} {:08X} "
                  "{:08X}): the banner keeps the game's names",
                  Ld32(kManager + kSongCount), Ld32(slot0), Ld32(slot0 + 4), Ld32(slot0 + 8));
    }
    said = true;
    return;
  }
  const uint32_t slot = kManager + kNames + 12 * uint32_t(song.requested);
  for (uint32_t k = 0; k < 3; ++k) g_saved[k] = Ld32(slot + 4 * k);
  // The table's order: title, artist, album (sub_822ADAD0: r5 = +0, r4 = +4, r6 = +8 to the banner).
  St32(slot + 0, PutName(0, song.title));
  St32(slot + 4, PutName(1, song.artist));
  St32(slot + 8, PutName(2, song.album));
  g_patched = song.requested;
}

}  // namespace

void Start() {
  if (g_started) return;
  g_started = true;
  if (!rex::filesystem::ModRunning("jukebox")) {
    REXLOG_INFO("[jukebox] the Jukebox mod is not loaded at this start: the game's EA Trax as they are (0.3.3)");
    return;
  }
  REXCVAR_SET(jukebox, true);
  const std::string root = rex::path_to_utf8(rex::filesystem::ModFolder("jukebox"));
  XmpJukebox::Get().SetSongObserver(&OnSongStarted);
  XmpJukebox::Get().Configure(root);
}

bool Running() { return XmpJukebox::Get().enabled(); }

}  // namespace burnout::jukebox
