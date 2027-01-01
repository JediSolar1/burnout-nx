// burnout-nx (2026-11-30, release 0.4.0): JUKEBOX and MODS rows in the game's own Pause > Options menu.
//
// The pause menus are Apt (EA's Flash) movies in the in-game FE bundles (fe/InGame*.bin): a bundle of named packages
// (magic 9592E537), each an Apt movie ("Apt Data:7", big endian, the layout OpenSAGE documents) and its constant file.
// The package "pauseoptions" places two volume rows (EFFECTS VOLUME, MUSIC VOLUME). At start, before the game runs,
// this reads the player's own bundles through the game folder's device, adds to each one's pauseoptions:
//   - an import of b4Components/B4GameMenuOption (the button the pause menu itself uses: CONTINUE, OPTIONS, ...),
//   - one placed button a row below MUSIC VOLUME for JUKEBOX (only when the Jukebox mod runs) and one for MODS (always,
//     so mod management never depends on an optional mod), each with the init the pause menu's buttons have,
//   - a frame script whose A handler calls MenuScreenManager.SelectedOption(19010 or 19011);
// writes the bundles to cache/menu_patch/fe/ next to the program and lays that folder over the game's files the way a
// mod is laid (rex::filesystem::SetGeneratedFiles). The game's own files are never changed; the copies are made from
// the player's files on their device and are not distributed. The hook on the game's option dispatch
// (sub_821EC580, MenuScreenManager.SelectedOption of every screen) opens the port's pages for those two numbers.
// Crash Tour's bundle (InGameCT) has no B4GameMenuOption to import and online play has its own menu: both unchanged.
#include "burnout_menu_patch.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/burnout_mods.h>
#include <rex/graphics/pipeline/texture/util.h>
#include <rex/hook.h>
#include <rex/input/player_controls.h>  // 2026-12-19: the Options menu hotkey
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc/func.h>

#include "burnout_controls_page.h"  // GlyphCoverage
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/render/texture_notes.h"
#include <rex/system/xmemory.h>  // MarkExportWritePhysical
#include <mutex>
#include "burnout_mod_pages.h"
#include <rex/kernel/xam/online_provider.h>  // MP-B 0.3.2 (the test script's B)
#include "mp/mp_online.h"  // MP-B 0.3.2: OnlineMenuReady (the online main menu movie is not drawn)
#include "game_menu.h"
#include "updater/updater.h"  // Covering

REXCVAR_DEFINE_BOOL(burnout_360_icons, true, "Burnout/Menus",
                    "The menus' prompts show the Xbox 360's buttons. false: the Switch button that presses each one now. "
                    "Changes at once");

namespace burnout::menu_patch {

bool Icons360() { return REXCVAR_GET(burnout_360_icons); }

// Guest memory as the hooks see it (the PC build maps 0xE0000000 and up a page further, as burnout_dlc_unlock.cpp).
static uint8_t* GuestHost(uint8_t* base, uint32_t va) {
#if REX_PLATFORM_WIN32
  return base + va + (va >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + va;
#endif
}
static uint32_t GuestWord(uint8_t* base, uint32_t va) {
  uint32_t v;
  std::memcpy(&v, GuestHost(base, va), 4);
  return __builtin_bswap32(v);
}
static void GuestHalfAdd(uint8_t* base, uint32_t va, int add) {
  uint16_t v;
  std::memcpy(&v, GuestHost(base, va), 2);
  v = uint16_t(__builtin_bswap16(v) + add);
  v = __builtin_bswap16(v);
  std::memcpy(GuestHost(base, va), &v, 2);
}

namespace {

constexpr uint32_t kModsOption = 19011;
// 0.5.0: the plugins' rows (a plugin mod that is on and names a row: mod.ini's menu_label). Two at most. One row (the
// Jukebox's) is what 0.4 had and what has been seen on a screen; a second makes five rows under MUSIC VOLUME, which
// has not been seen yet. 19010 was the built-in Jukebox's row up to 0.4.2.
constexpr uint32_t kPluginOption = 19020;
constexpr size_t kPluginRowsMax = 2;
struct PluginRowInfo {
  std::string id, label;
};
std::vector<PluginRowInfo>& PluginRows() {
  static std::vector<PluginRowInfo> rows;  // made once, at the start (MakeFiles), read by the option hook after
  return rows;
}
constexpr uint32_t kExternalSettingsOption = 19012;
constexpr uint32_t kAchievementsOption = 19013;
// 0.5.0: Driver Details > Settings' ACHIEVEMENTS row has a number of its own, so the page knows where it was opened
// from (its heading: PAUSED or DRIVER DETAILS).
constexpr uint32_t kAchievementsFrontOption = 19015;
// 0.5.1: Driver Details > Settings has the MODS row and the plugins' rows too, with numbers of their own for the same
// reason (the page's heading, and the background the front end keeps behind it).
constexpr uint32_t kModsFrontOption = 19016;
constexpr uint32_t kPluginFrontOption = 19030;
// 0.5.2: MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS in both menus; no plugin rows (a plugin's page opens from MODS).
// CONFIGURATION takes EXTERNAL SETTINGS' number in Pause (19012).
constexpr uint32_t kConfigOption = kExternalSettingsOption;
constexpr uint32_t kControlsOption = 19014;
constexpr uint32_t kConfigFrontOption = 19017;
constexpr uint32_t kControlsFrontOption = 19018;
constexpr float kRowX = 217.8f;  // the pause menu's buttons' x

uint32_t U32(const std::vector<uint8_t>& b, size_t o) {
  return (uint32_t(b[o]) << 24) | (uint32_t(b[o + 1]) << 16) | (uint32_t(b[o + 2]) << 8) | b[o + 3];
}
void P32(std::vector<uint8_t>& b, size_t o, uint32_t v) {
  b[o] = uint8_t(v >> 24);
  b[o + 1] = uint8_t(v >> 16);
  b[o + 2] = uint8_t(v >> 8);
  b[o + 3] = uint8_t(v);
}
void PF(std::vector<uint8_t>& b, size_t o, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  P32(b, o, v);
}
float F32(const std::vector<uint8_t>& b, size_t o) {
  const uint32_t v = U32(b, o);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
std::string CStr(const std::vector<uint8_t>& b, size_t o) {
  std::string s;
  while (o < b.size() && b[o]) s += char(b[o++]);
  return s;
}

struct Fail {
  std::string why;
};

// ActionScript for Apt: operands on 4-byte boundaries, pushes through arrays of constant indices.
struct Asm {
  uint32_t base;
  std::vector<uint8_t> b;
  std::vector<std::pair<size_t, std::vector<uint32_t>>> fix;
  explicit Asm(uint32_t at) : base(at) {}
  void Align() {
    while (b.size() % 4) b.push_back(0);
  }
  void Op(uint8_t c) { b.push_back(c); }
  void Word(uint32_t v) {
    for (int i = 3; i >= 0; --i) b.push_back(uint8_t(v >> (i * 8)));
  }
  void Push(std::vector<uint32_t> consts) {
    Op(0x96);
    Align();
    Word(uint32_t(consts.size()));
    fix.push_back({b.size(), std::move(consts)});
    Word(0);
  }
  template <typename Body>
  void Function(Body body, uint32_t empty) {  // DefineFunction2, no name or arguments, register 1 = _global
    Op(0x8E);
    Align();
    Word(empty);
    Word(0);
    for (uint8_t x : {2, 0x01, 0x2A, 0}) b.push_back(x);
    Word(empty);
    const size_t size_at = b.size();
    Word(0);
    Word(0x98765432);
    Word(0x12345678);
    const size_t start = b.size();
    body(*this);
    const uint32_t size = uint32_t(b.size() - start);
    for (int i = 0; i < 4; ++i) b[size_at + i] = uint8_t(size >> ((3 - i) * 8));
  }
  std::vector<uint8_t> Finish() {
    // One array per push, never shared: the game's loader turns each array's indices into pointers in place.
    Align();
    for (auto& [at, consts] : fix) {
      const uint32_t here = base + uint32_t(b.size());
      for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(here >> ((3 - i) * 8));
      for (uint32_t c : consts) Word(c);
    }
    return b;
  }
};
constexpr uint8_t kGetVar = 0x1C, kGetMember = 0x4E, kSetVar = 0x1D, kCallMethod = 0x52, kPop = 0x17, kEnd = 0x00;

struct Row {
  std::string name, label;
  uint32_t option;
};

struct Const {
  uint32_t type, value;
  std::string text;  // a new string
  bool fresh = false;
};

// Every push (0x96) and constant pool (0x88) element of a movie, as the offset of its word in b, in the order the
// game's loader and unloader visit them (sub_82460C00 / sub_82461060 over the characters, sub_8247F028 /
// sub_8247E790 over each sprite's or movie's frames, sub_8243CE50 over one action stream).
std::vector<size_t> PushElements(const std::vector<uint8_t>& b, size_t apt, size_t movie) {
  std::vector<size_t> out;
  auto in = [&](size_t o, size_t n) {
    if (o + n > b.size()) throw Fail{"a movie offset leaves the bundle"};
  };
  auto walk = [&](uint32_t off) {
    if (!off) return;
    size_t p = apt + off;
    for (;;) {
      in(p, 1);
      const uint8_t op = b[p++];
      if (!op) return;
      auto aligned = [&](size_t n) {
        const size_t q = apt + ((p - apt + 3) & ~size_t(3));
        in(q, n);
        p = q + n;
        return q;
      };
      switch (op) {
        case 0xA2: case 0xAE: case 0xAF: case 0xB0: case 0xB1: case 0xB2: case 0xB3: case 0xB5:
          p += 1;
          break;
        case 0xA3: case 0xB6:
          p += 2;
          break;
        case 0xB4: case 0xB7:
          p += 4;
          break;
        case 0xA1: case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0x99: case 0x9D: case 0xB8:
        case 0x81: case 0x87: case 0x9F: case 0x8B: case 0x8C: case 0x94:
          aligned(4);
          break;
        case 0x83: aligned(8); break;
        case 0x9B: aligned(24); break;
        case 0x8E: aligned(28); break;  // DefineFunction2: the body follows inline
        case 0x8F: aligned(20); break;
        case 0x88: case 0x96: {
          const size_t q = aligned(8);
          const uint32_t n = U32(b, q), arr = U32(b, q + 4);
          in(apt + arr, size_t(n) * 4);
          for (uint32_t k = 0; k < n; ++k) out.push_back(apt + arr + k * 4);
          break;
        }
        default:
          break;  // no operand
      }
    }
  };
  auto frames = [&](size_t fr) {
    const uint32_t n = U32(b, fr), ptr = U32(b, fr + 4);
    for (uint32_t f = 0; f < n; ++f) {
      const uint32_t ni = U32(b, apt + ptr + f * 8), items = U32(b, apt + ptr + f * 8 + 4);
      for (uint32_t i = 0; i < ni; ++i) {
        const size_t it = apt + U32(b, apt + items + i * 4);
        in(it, 64);
        switch (U32(b, it)) {
          case 1: walk(U32(b, it + 4)); break;
          case 8: walk(U32(b, it + 8)); break;
          case 3:
            if (const uint32_t poa = U32(b, it + 60)) {
              const uint32_t m = U32(b, apt + poa), list = U32(b, apt + poa + 4);
              for (uint32_t k = 0; k < m; ++k) walk(U32(b, apt + list + k * 12 + 8));
            }
            break;
          default: break;
        }
      }
    }
  };
  const uint32_t nchar = U32(b, movie + 20), chars = U32(b, movie + 24);
  const uint32_t nimp = U32(b, movie + 40), imps = U32(b, movie + 44);
  for (uint32_t c = 0; c < nchar; ++c) {
    bool imported = false;
    for (uint32_t i = 0; i < nimp; ++i) imported |= U32(b, apt + imps + i * 16 + 8) == c;
    const uint32_t p = U32(b, apt + chars + c * 4);
    if (imported || !p) continue;
    const uint32_t type = U32(b, apt + p);
    if (type == 5 || type == 9) frames(apt + p + 8);
  }
  return out;
}

// Writes the constant table (it grows in place: the strings it grows over, and new strings, go to the free room after
// the constant file), the count, the package's sizes and its 16-byte trailer after the new end.
void WriteConstants(std::vector<uint8_t>& b, size_t pkg, size_t con, size_t con_end, size_t next,
                    const std::vector<uint8_t>& trailer, uint32_t items_off, uint32_t ncon,
                    std::vector<Const> table) {
  const uint32_t old_end = items_off + ncon * 8, new_end = items_off + uint32_t(table.size()) * 8;
  uint32_t at = uint32_t(con_end - con);
  auto put_string = [&](const std::string& s) {
    if (con + at + s.size() + 1 + trailer.size() > next) throw Fail{"the constants do not fit before the next package"};
    std::memcpy(&b[con + at], s.c_str(), s.size() + 1);
    const uint32_t o = at;
    at += uint32_t(s.size() + 1);
    return o;
  };
  std::map<uint32_t, uint32_t> moved;
  std::map<std::string, uint32_t> added;
  for (auto& c : table) {
    if (c.type != 1) continue;
    if (c.fresh) {
      auto [it, inserted] = added.emplace(c.text, 0);
      if (inserted) it->second = put_string(c.text);
      c.value = it->second;
      c.fresh = false;
    } else if (c.value >= old_end && c.value < new_end) {
      auto [it, inserted] = moved.emplace(c.value, 0);
      if (inserted) it->second = put_string(CStr(b, con + c.value));
      c.value = it->second;
    } else if (c.value < old_end) {
      throw Fail{"a string inside the constant table"};
    }
  }
  const uint32_t new_con_end = (at + 15) & ~15u;
  if (con + new_con_end + trailer.size() > next) throw Fail{"the constants do not fit before the next package"};
  if (new_end > old_end) std::fill(b.begin() + con + old_end, b.begin() + con + new_end, 0);
  for (size_t i = 0; i < table.size(); ++i) {
    P32(b, con + items_off + i * 8, table[i].type);
    P32(b, con + items_off + i * 8 + 4, table[i].value);
  }
  P32(b, con + 0x18, uint32_t(table.size()));
  const uint32_t grow = uint32_t(con + new_con_end - con_end);
  P32(b, pkg + 20, U32(b, pkg + 20) + grow);
  P32(b, pkg + 8, U32(b, pkg + 8) + grow);
  std::memcpy(&b[con + new_con_end], trailer.data(), trailer.size());
}

// Which menu and how its rows sit. The game's own rows keep their places unless `moves` names them.
struct MenuSpec {
  const char* bundle_kind;   // for the log
  const char* package;       // the Apt package in the bundle
  const char* import_movie;  // the button component the rows use
  const char* import_name;
  const char* after;         // the rows go after this placement in the frame's display list
  float x;                   // the rows' x
  float first_y, gap;        // the first new row's y and the step (the movie's units: 640 x 480)
  uint32_t first_tab;        // the first new row's m_tabIndex (the game's focus order)
  std::vector<std::pair<std::string, float>> moves;  // game rows given a new y
  uint32_t more_room = 0;    // bytes of room to add to the movie's tail and to the constants (the package moves)
};

// Adds the rows to one menu movie of the bundle. Throws Fail when the bundle is not as expected.
void PatchMenu(std::vector<uint8_t>& b, const MenuSpec& spec, const std::vector<Row>& rows) {
  if (b.size() < 16 || U32(b, 0) != 0x9592E537) throw Fail{"not an FE bundle"};
  const uint32_t count = U32(b, 8), table = U32(b, 12);
  size_t pkg = 0;
  uint32_t pkg_entry = 0;
  std::vector<size_t> starts;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t e = U32(b, table + i * 4);
    starts.push_back(U32(b, e + 4));
    if (CStr(b, U32(b, e)) == spec.package) {
      pkg = U32(b, e + 4);
      pkg_entry = e;
    }
  }
  if (!pkg) throw Fail{std::string("no ") + spec.package + " package"};
  size_t next = b.size();
  for (size_t s : starts)
    if (s > pkg && s < next) next = s;
  {
    const size_t apt0 = pkg + U32(b, pkg + 12), con0 = pkg + U32(b, pkg + 16), con_end0 = pkg + U32(b, pkg + 20);
    const size_t pkg_end0 = pkg + U32(b, pkg + 8);
    if (pkg_end0 > next || con0 >= con_end0 || con_end0 > pkg_end0 || apt0 >= con0) throw Fail{"unexpected package layout"};
    if (std::memcmp(&b[apt0], "Apt Data:7", 10) || std::memcmp(&b[con0], "Apt constant file", 17))
      throw Fail{"unexpected package layout"};
    if (pkg_end0 - con_end0 != 16) throw Fail{"unexpected package end"};
    for (size_t i = pkg_end0; i < next; ++i)
      if (b[i]) throw Fail{"no free room after the package"};
    if (spec.more_room) {
      // 0.5.1: more rows than the movie's free tail and the room before the next package hold (Driver Details >
      // Settings: 1,888 and 1,680 bytes; four rows need about 4,400). The package has no textures (its count at +4
      // is 0) and every offset in it is its own, so a copy at the bundle's end, with the constant file moved up by
      // `more_room`, is the same package with a longer tail; the bundle's table names the copy.
      if (U32(b, pkg + 4) != 0) throw Fail{"the package has textures: it stays where it is"};
      const size_t len = pkg_end0 - pkg;
      const size_t at = (b.size() + 0xFFF) & ~size_t(0xFFF);
      const size_t room = (size_t(spec.more_room) + 15) & ~size_t(15);
      b.resize((at + len + 2 * room + 0xFFF) & ~size_t(0xFFF), 0);
      std::memcpy(&b[at], &b[pkg], len);
      const size_t con_rel = con0 - pkg;
      std::memmove(&b[at + con_rel + room], &b[at + con_rel], len - con_rel);
      std::fill(b.begin() + at + con_rel, b.begin() + at + con_rel + room, 0);
      P32(b, at + 16, U32(b, at + 16) + uint32_t(room));
      P32(b, at + 20, U32(b, at + 20) + uint32_t(room));
      P32(b, at + 8, U32(b, at + 8) + uint32_t(room));
      P32(b, pkg_entry + 4, uint32_t(at));
      pkg = at;
      next = b.size();
    }
  }
  const size_t apt = pkg + U32(b, pkg + 12), con = pkg + U32(b, pkg + 16), con_end = pkg + U32(b, pkg + 20);
  const size_t pkg_end = pkg + U32(b, pkg + 8);
  const size_t movie = apt + U32(b, con + 0x14);
  const uint32_t ncon = U32(b, con + 0x18), items_off = U32(b, con + 0x1C);
  if (U32(b, movie) != 9 || U32(b, movie + 8) != 1) throw Fail{"unexpected movie"};
  {
    // The game's own movie as the game keeps it: element n on constant n (else this reading of the format is wrong).
    const std::vector<size_t> before = PushElements(b, apt, movie);
    if (before.size() != ncon) throw Fail{"the movie's pushes and constants differ in number"};
    for (size_t n = 0; n < before.size(); ++n)
      if (U32(b, before[n]) != n) throw Fail{"the movie's constants are not in walk order"};
  }
  const std::vector<uint8_t> trailer(b.begin() + con_end, b.begin() + pkg_end);
  std::fill(b.begin() + con_end, b.begin() + pkg_end, 0);

  // ---- Constants: found, or added. These indices are provisional: the table is rebuilt in walk order at the end ----
  std::vector<Const> consts;
  for (uint32_t i = 0; i < ncon; ++i)
    consts.push_back({U32(b, con + items_off + i * 8), U32(b, con + items_off + i * 8 + 4)});
  auto text_of = [&](size_t i) -> std::optional<std::string> {
    if (consts[i].type != 1) return std::nullopt;
    if (consts[i].fresh) return consts[i].text;
    if (consts[i].value >= con_end - con) return std::nullopt;
    return CStr(b, con + consts[i].value);
  };
  auto S = [&](const std::string& s) -> uint32_t {
    for (size_t i = 0; i < consts.size(); ++i)
      if (auto t = text_of(i); t && *t == s) return uint32_t(i);
    consts.push_back({1, 0, s, true});
    return uint32_t(consts.size() - 1);
  };
  auto V = [&](uint32_t type, uint32_t value) -> uint32_t {
    for (size_t i = 0; i < consts.size(); ++i)
      if (consts[i].type == type && consts[i].value == value && !consts[i].fresh) return uint32_t(i);
    consts.push_back({type, value});
    return uint32_t(consts.size() - 1);
  };
  const uint32_t up_down = S("Up/Down"), focus_dirs = S("m_focusDirs"), m_label = S("m_label"),
                 m_enabled = S("m_bEnabled"), m_ref_fm = S("m_refFM"), root_gfm = S("_root.gFM"),
                 m_init_sel = S("m_initiallySelected"), m_tab = S("m_tabIndex"), m_visible = S("m_bVisible"),
                 global = S("_global"), msm = S("MenuScreenManager"), selected = S("SelectedOption"),
                 inputcode = S("INPUTCODE"), forward = S("MENUPAGEFORWARD"), forward2 = S("MENUPAGEFORWARD2"),
                 self = S("this"), set_on_input = S("setOnInput");
  const uint32_t yes = V(5, 1), no = V(5, 0), one = V(7, 1), two = V(7, 2);
  std::vector<uint32_t> row_name, row_label, row_option, row_tab;
  for (size_t n = 0; n < rows.size(); ++n) {
    row_name.push_back(S(rows[n].name));
    row_label.push_back(S(rows[n].label));
    row_option.push_back(V(7, rows[n].option));
    row_tab.push_back(V(7, spec.first_tab + uint32_t(n)));
  }

  // ---- The movie's free tail ----
  size_t used = con - apt;
  while (used && !b[apt + used - 1]) --used;
  const uint32_t base = uint32_t((used + 15) & ~size_t(15));
  std::vector<uint8_t> out;
  auto put = [&](const std::vector<uint8_t>& blob) {
    while (out.size() % 4) out.push_back(0);
    const uint32_t o = base + uint32_t(out.size());
    out.insert(out.end(), blob.begin(), blob.end());
    return o;
  };
  auto bytes_of = [](const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end() + 1); };
  auto words = [](std::initializer_list<uint32_t> w) {
    std::vector<uint8_t> v;
    for (uint32_t x : w)
      for (int i = 3; i >= 0; --i) v.push_back(uint8_t(x >> (i * 8)));
    return v;
  };
  const uint32_t nchar = U32(b, movie + 20), chars = U32(b, movie + 24);
  const uint32_t nimp = U32(b, movie + 40), imps = U32(b, movie + 44);
  const uint32_t new_char = nchar;
  const uint32_t imp_movie = put(bytes_of(spec.import_movie));
  const uint32_t imp_name = put(bytes_of(spec.import_name));
  std::vector<uint8_t> imp_table(b.begin() + apt + imps, b.begin() + apt + imps + nimp * 16);
  const auto added = words({imp_movie, imp_name, new_char, 0});
  imp_table.insert(imp_table.end(), added.begin(), added.end());
  const uint32_t imps_at = put(imp_table);
  std::vector<uint8_t> char_table(b.begin() + apt + chars, b.begin() + apt + chars + nchar * 4);
  char_table.insert(char_table.end(), 4, 0);
  const uint32_t chars_at = put(char_table);
  P32(b, movie + 20, nchar + 1);
  P32(b, movie + 24, chars_at);
  P32(b, movie + 40, nimp + 1);
  P32(b, movie + 44, imps_at);
  const uint32_t empty_at = put(words({0}));

  const size_t frame = apt + U32(b, movie + 12);
  const uint32_t nitems = U32(b, frame);
  const size_t items = apt + U32(b, frame + 4);
  std::map<std::string, size_t> places;
  std::vector<uint32_t> depths;
  for (uint32_t i = 0; i < nitems; ++i) {
    const size_t it = apt + U32(b, items + i * 4);
    if (U32(b, it) != 3) continue;
    depths.push_back(U32(b, it + 8));
    if (U32(b, it + 52)) places[CStr(b, apt + U32(b, it + 52))] = it;
  }
  if (!places.count(spec.after)) throw Fail{std::string("no ") + spec.after + " row"};
  const size_t after = places[spec.after];
  if (!U32(b, after + 60)) throw Fail{"the anchor row has no clip actions"};
  for (const auto& [name, y] : spec.moves) {
    if (!places.count(name)) throw Fail{"no " + name + " row"};
    PF(b, places[name] + 36, y);
  }
  const size_t ca = apt + U32(b, apt + U32(b, after + 60) + 4);
  const std::vector<uint8_t> ca_flags(b.begin() + ca, b.begin() + ca + 8);
  std::vector<uint32_t> new_places;
  for (size_t n = 0; n < rows.size(); ++n) {
    const uint32_t name_at = put(bytes_of(rows[n].name));
    Asm a(base + ((uint32_t(out.size()) + 3) & ~3u));
    const std::pair<uint32_t, uint32_t> init[] = {{focus_dirs, up_down}, {m_label, row_label[n]}, {m_enabled, yes},
                                                  {m_ref_fm, root_gfm},  {m_init_sel, no},          {m_tab, row_tab[n]},
                                                  {m_visible, yes}};
    for (auto [k, v] : init) {
      a.Push({k, v});
      a.Op(kSetVar);
    }
    a.Op(kEnd);
    const uint32_t init_at = put(a.Finish());
    std::vector<uint8_t> clip = ca_flags;
    const auto ptr = words({init_at});
    clip.insert(clip.end(), ptr.begin(), ptr.end());
    const uint32_t ca_at = put(clip);
    const uint32_t poa_at = put(words({1, ca_at}));
    std::vector<uint8_t> place(64, 0);
    P32(place, 0, 3);
    P32(place, 4, U32(b, after + 4));
    uint32_t depth = 200 + uint32_t(n) * 2;
    while (std::find(depths.begin(), depths.end(), depth) != depths.end()) ++depth;
    depths.push_back(depth);
    P32(place, 8, depth);
    P32(place, 12, new_char);
    PF(place, 16, 1.0f);
    PF(place, 28, 1.0f);
    PF(place, 32, spec.x);
    PF(place, 36, spec.first_y + spec.gap * float(n));
    P32(place, 40, 0xFFFFFFFF);
    P32(place, 52, name_at);
    P32(place, 56, 0xFFFFFFFF);
    P32(place, 60, poa_at);
    new_places.push_back(put(place));
  }
  // The frame script: A on a row reports its option to the game.
  Asm a(base + ((uint32_t(out.size()) + 3) & ~3u));
  for (size_t n = 0; n < rows.size(); ++n) {
    for (uint32_t code : {forward, forward2}) {
      const uint32_t opt = row_option[n];
      a.Function(
          [&](Asm& f) {
            f.Push({opt, one, global});
            f.Op(kGetVar);
            f.Push({msm});
            f.Op(kGetMember);
            f.Push({selected});
            f.Op(kCallMethod);
            f.Op(kPop);
          },
          empty_at);
      a.Push({global});
      a.Op(kGetVar);
      a.Push({inputcode});
      a.Op(kGetMember);
      a.Push({code});
      a.Op(kGetMember);
      a.Push({two, self});
      a.Op(kGetVar);
      a.Push({row_name[n]});
      a.Op(kGetMember);
      a.Push({set_on_input});
      a.Op(kCallMethod);
      a.Op(kPop);
    }
  }
  a.Op(kEnd);
  const uint32_t script_at = put(a.Finish());
  const uint32_t act_at = put(words({1, script_at}));
  std::vector<uint32_t> order;
  for (uint32_t i = 0; i < nitems; ++i) order.push_back(U32(b, items + i * 4));
  auto pos = std::find(order.begin(), order.end(), uint32_t(after - apt));
  pos = pos == order.end() ? order.end() : pos + 1;
  order.insert(pos, new_places.begin(), new_places.end());
  order.push_back(act_at);
  std::vector<uint8_t> list;
  for (uint32_t x : order) {
    const auto w = words({x});
    list.insert(list.end(), w.begin(), w.end());
  }
  const uint32_t list_at = put(list);
  if (base + out.size() > con - apt) throw Fail{"no room in the movie"};
  std::memcpy(&b[apt + base], out.data(), out.size());
  P32(b, frame, uint32_t(order.size()));
  P32(b, frame + 4, list_at);

  // ---- The constants, one per pushed value in the game's walk order ----
  // The game unloads a movie by writing each push element's ordinal back into its array (sub_8247E790 through
  // sub_8243CE50, a counter that runs over the whole movie), and loads it by reading that number as the element's
  // constant. The game's own movies keep element n on constant n (all 440 in each pauseoptions). Rows placed among
  // the game's items shift every later element, so the table is rebuilt in that order: one entry for every element.
  // (0.4.0 kept the game's table and added 6 entries: the first load read the right constants, the unload renumbered,
  // and the second load read entries past the table's end: the null call at 0x8243D618 on the second Options.)
  const std::vector<size_t> elements = PushElements(b, apt, movie);
  std::vector<Const> walked;
  walked.reserve(elements.size());
  for (size_t at : elements) {
    const uint32_t i = U32(b, at);
    if (i >= consts.size()) throw Fail{"a push names no constant"};
    P32(b, at, uint32_t(walked.size()));
    walked.push_back(consts[i]);
  }
  WriteConstants(b, pkg, con, con_end, next, trailer, items_off, ncon, std::move(walked));
  // What the game will see on every load from now on: element n on constant n, each of a type its loader converts
  // (sub_8243CE50 knows 1 and 3 to 8; any other gives the null value object the 0.4.0 crash called).
  const std::vector<size_t> check = PushElements(b, apt, movie);
  if (check.size() != U32(b, con + 0x18)) throw Fail{"constants and pushes differ in number"};
  for (size_t n = 0; n < check.size(); ++n) {
    const uint32_t type = U32(b, con + items_off + n * 8);
    if (U32(b, check[n]) != n || type < 1 || type > 8 || type == 2) throw Fail{"constants out of order"};
  }
}

// The menus and their rows. Pause > Options: the two volume rows move up to make room (the game's prompts sit at the
// bottom); Driver Details > Settings: under MUSIC VOLUME, where AUDIO OUTPUT sits (the screen hides that row on the Xbox 360,
// and so here: the rows take its place; it is still the focus order's 3).
constexpr float kPauseTop = 196.0f;  // Pause > Options: EFFECTS VOLUME's new y (the game's: 256, MUSIC 298)
constexpr float kPauseGap = 40.0f;
const MenuSpec kPauseOptions{"in-race",
                             "pauseoptions",
                             "b4Components/B4GameMenuOption",
                             "GameMenuOption",
                             "btn_volume_effects",
                             kRowX,
                             kPauseTop + 2.0f * kPauseGap,
                             kPauseGap,
                             2,
                             {{"btn_volume_effects", kPauseTop}, {"btn_volume_music", kPauseTop + kPauseGap}}};
const MenuSpec kDriverSettings{"front end", "driverdetailssettings", "b4Components/B4LongMenuOption",
                               "B4LongMenuOption", "takedown_btn", 17.6f, 265.0f, 40.0f, 4, {}};

bool ReadDeviceFile(rex::filesystem::HostPathDevice* device, const std::string& path, std::vector<uint8_t>* out,
                    size_t offset = 0, size_t size = SIZE_MAX) {
  rex::filesystem::Entry* entry = device->ResolvePath(path);
  if (!entry || offset > entry->size()) return false;
  rex::filesystem::File* file = nullptr;
  if (XFAILED(entry->Open(rex::filesystem::FileAccess::kGenericRead, &file)) || !file) return false;
  out->assign(std::min(size, entry->size() - offset), 0);
  size_t done = 0;
  while (done < out->size()) {
    size_t got = 0;
    const size_t want = std::min<size_t>(out->size() - done, 1u << 20);
    if (XFAILED(file->ReadSync(std::span<uint8_t>(out->data() + done, want), offset + done, &got)) || !got) break;
    done += got;
  }
  file->Destroy();
  return done == out->size();
}

// The source's identity for the stamp: its size and write time as the device (with any data mod laid over) gives them.
std::string Identity(rex::filesystem::HostPathDevice* device, const std::string& path) {
  rex::filesystem::Entry* entry = device->ResolvePath(path);
  if (!entry) return "absent";
  return std::to_string(entry->size()) + ":" + std::to_string(entry->write_timestamp());
}

// ---- The game's button icons (b4buttontextures: an Apt movie of one 8888 texture, "Buttons.tif") ----
std::atomic<const ButtonAtlas*> g_buttons{nullptr};  // made once at start, kept for the run

// The texture of one bundle's package (`head` is the whole bundle).
std::unique_ptr<ButtonAtlas> ReadButtons(const std::vector<uint8_t>& head) {
  if (head.size() < 16 || U32(head, 0) != 0x9592E537) throw Fail{"step 1"};
  const uint32_t count = U32(head, 8), table = U32(head, 12);
  if (table + count * 4 > head.size()) throw Fail{"step 2"};
  size_t pkg = 0, next = SIZE_MAX;
  std::vector<size_t> starts;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t e = U32(head, table + i * 4);
    if (e + 8 > head.size()) throw Fail{"step 3"};
    starts.push_back(U32(head, e + 4));
    if (CStr(head, U32(head, e)) == "b4buttontextures") pkg = U32(head, e + 4);
  }
  if (!pkg || pkg >= head.size()) throw Fail{"step 4"};
  for (size_t s : starts)
    if (s > pkg && s < next) next = s;
  const std::vector<uint8_t> b(head.begin() + pkg, next < head.size() ? head.begin() + next : head.end());
  auto R32 = [&](size_t o) {
    if (o + 4 > b.size()) throw Fail{"short"};
    return U32(b, o);
  };
  auto RF = [&](size_t o) {
    if (o + 4 > b.size()) throw Fail{"short"};
    return F32(b, o);
  };
  if (b.size() < 0x3000)
    throw Fail{"step 5"};
  const size_t apt = R32(12), con = R32(16), con_end = R32(20), size = R32(8);
  // (this package is "Apt Data:6", the menus "Apt Data:7"; the parts read here are laid out alike in both)
  if (con + 0x20 > b.size() || std::memcmp(&b[apt], "Apt Data:", 9)) throw Fail{"not an Apt package"};
  const size_t movie = apt + R32(con + 0x14);
  const uint32_t chars = R32(movie + 24), nexp = R32(movie + 48), exps = R32(movie + 52);
  // The texture: its header a page after the package, the fetch constant at +0x44, the texels a page later.
  const size_t hdr = (size + 0xFFF) & ~size_t(0xFFF);
  if (hdr + 0x1000 > b.size()) throw Fail{"step 7"};
  const uint32_t f0 = R32(hdr + 0x44), f1 = R32(hdr + 0x48), f2 = R32(hdr + 0x4C);
  const uint32_t w = (f2 & 0x1FFF) + 1, h = ((f2 >> 13) & 0x1FFF) + 1;
  if ((f1 & 0x3F) != 6 || !(f0 & 0x80000000u) || w > 1024 || h > 1024) throw Fail{"step 8"};  // 8_8_8_8, tiled
  const size_t texels = hdr + 0x1000;
  const uint32_t pitch = (w + 31) & ~31u, rows = (h + 31) & ~31u;
  if (texels + size_t(pitch) * rows * 4 > b.size()) throw Fail{"step 9"};
  auto atlas = std::make_unique<ButtonAtlas>();
  atlas->width = w;
  atlas->height = h;
  atlas->tiled.assign(b.begin() + texels, b.begin() + texels + size_t(pitch) * rows * 4);
  atlas->pitch = pitch;
  atlas->rgba.resize(size_t(w) * h * 4);
  for (uint32_t y = 0; y < h; ++y)
    for (uint32_t x = 0; x < w; ++x) {
      const size_t o = texels + size_t(rex::graphics::texture_util::GetTiledOffset2D(int32_t(x), int32_t(y), pitch, 2));
      uint8_t* d = &atlas->rgba[(size_t(y) * w + x) * 4];
      d[0] = b[o + 1];  // A R G B in the texture (8in32)
      d[1] = b[o + 2];
      d[2] = b[o + 3];
      d[3] = b[o];
    }
  // Each export (A, B, LT ...) is a sprite placing one shape; the shape's geometry record (after the constant file)
  // holds its six vertices (the shape's bounds) and the texture matrix that maps them into the texture.
  for (uint32_t k = 0; k < nexp; ++k) {
    const std::string name = CStr(b, apt + R32(apt + exps + k * 8));
    const size_t sprite = apt + R32(apt + chars + R32(apt + exps + k * 8 + 4) * 4);
    if (R32(sprite) != 5) continue;
    const size_t fr = apt + R32(sprite + 12);
    const size_t place = apt + R32(apt + R32(fr + 4));
    if (R32(place) != 3) continue;
    const size_t shape = apt + R32(apt + chars + R32(place + 12) * 4);
    if (R32(shape) != 1) continue;
    const float x0 = RF(shape + 8), y0 = RF(shape + 12), x1 = RF(shape + 16), y1 = RF(shape + 20);
    for (size_t o = con_end; o + 0x78 <= std::min(b.size(), size_t(size)); o += 4) {
      if (R32(o) != 8 || R32(o + 4) != 0x10000 || R32(o + 0x1C) != 0x60000) continue;
      float lo_x = 1e9f, lo_y = 1e9f, hi_x = -1e9f, hi_y = -1e9f;
      for (int v = 0; v < 6; ++v) {
        lo_x = std::min(lo_x, RF(o + 0x48 + v * 8));
        hi_x = std::max(hi_x, RF(o + 0x48 + v * 8));
        lo_y = std::min(lo_y, RF(o + 0x4C + v * 8));
        hi_y = std::max(hi_y, RF(o + 0x4C + v * 8));
      }
      if (std::fabs(lo_x - x0) > 0.05f || std::fabs(lo_y - y0) > 0.05f || std::fabs(hi_x - x1) > 0.05f ||
          std::fabs(hi_y - y1) > 0.05f)
        continue;
      const float a = RF(o + 0x20), bb = RF(o + 0x24), c = RF(o + 0x28), d = RF(o + 0x2C),
                  tx = RF(o + 0x30), ty = RF(o + 0x34);
      ButtonAtlas::Icon icon;
      icon.u0 = a * x0 + c * y0 + tx;
      icon.v0 = bb * x0 + d * y0 + ty;
      icon.u1 = a * x1 + c * y1 + tx;
      icon.v1 = bb * x1 + d * y1 + ty;
      icon.aspect = (y1 - y0) > 0.0f ? (x1 - x0) / (y1 - y0) : 1.0f;
      atlas->icons[name] = icon;
      break;
    }
  }
  if (!atlas->icons.count("LT")) throw Fail{"step 10"};
  return atlas;
}
std::unique_ptr<ButtonAtlas> ReadButtons(rex::filesystem::HostPathDevice* device, const std::string& bundle) {
  std::vector<uint8_t> whole;
  if (!ReadDeviceFile(device, bundle, &whole)) throw Fail{"step 5a"};
  return ReadButtons(whole);
}

// The game's icon and the Switch button that presses it now for player 1 ("A=B LB=L ..."), as the stamp has them.
std::vector<std::pair<std::string, std::string>> SwitchIcons() {
  namespace ctl = rex::input::controls;
  std::vector<std::pair<std::string, std::string>> out;
  const ctl::ButtonMap map = ctl::MenuMap(0);
  for (const char* icon : {"A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Start"}) {
    const std::string names = ctl::ButtonsText(map[size_t(ctl::ControlByXboxName(icon))], " ");
    if (!names.empty()) out.emplace_back(icon, names.substr(0, names.find(' ')));
  }
  out.emplace_back("R", "RS");  // the right stick
  return out;
}

// 2026-12-19 (the owner: the prompts of all the menus show the Switch's buttons and follow the bindings): the game's own
// icons painted over with the port's symbols (white on dark, app/ui/controls). Only the texels inside each icon's own
// rectangle change. `sheet` is a copy of atlas->tiled. Returns how many were painted.
int PaintButtons(const ButtonAtlas* atlas, std::vector<uint8_t>& sheet) {
  int painted = 0;
  for (const auto& [icon, button] : SwitchIcons()) {
    const auto it = atlas->icons.find(icon);
    const std::vector<uint8_t> shape = burnout::controls_page::GlyphCoverage(button);
    if (it == atlas->icons.end() || shape.empty()) continue;
    const ButtonAtlas::Icon& ic = it->second;
    const float w = float(atlas->width), h = float(atlas->height);
    const int x0 = std::max(0, int(std::lround(std::min(ic.u0, ic.u1) * w))), x1 = std::min(int(w), int(std::lround(std::max(ic.u0, ic.u1) * w)));
    const int y0 = std::max(0, int(std::lround(std::min(ic.v0, ic.v1) * h))), y1 = std::min(int(h), int(std::lround(std::max(ic.v0, ic.v1) * h)));
    if (x1 - x0 < 8 || y1 - y0 < 8) continue;
    // Inside the symbol's outline but not on it (the letter): dark, so that it reads on any background.
    std::vector<uint8_t> inside(64 * 64);
    for (int y = 0; y < 64; ++y)
      for (int x = 0; x < 64; ++x) {
        bool l = false, r = false, u = false, d = false;
        for (int k = 0; k <= x; ++k) l |= shape[size_t(y) * 64 + k] > 127;
        for (int k = x; k < 64; ++k) r |= shape[size_t(y) * 64 + k] > 127;
        for (int k = 0; k <= y; ++k) u |= shape[size_t(k) * 64 + x] > 127;
        for (int k = y; k < 64; ++k) d |= shape[size_t(k) * 64 + x] > 127;
        inside[size_t(y) * 64 + x] = l && r && u && d ? 255 : 0;
      }
    auto sample = [](const std::vector<uint8_t>& v, float x, float y, float step) {  // the mean over a texel of the icon
      float sum = 0.0f;
      int n = 0;
      for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i, ++n) {
          const int sx = int(x + (float(i) + 0.5f) * step * 0.25f), sy = int(y + (float(j) + 0.5f) * step * 0.25f);
          if (sx >= 0 && sy >= 0 && sx < 64 && sy < 64) sum += v[size_t(sy) * 64 + sx];
        }
      return sum / float(n) / 255.0f;
    };
    // The symbol's 48 units of a round button fill the icon's shorter side.
    const float step = 50.0f / float(std::min(x1 - x0, y1 - y0));
    const float cx = float(x0 + x1) * 0.5f, cy = float(y0 + y1) * 0.5f;
    for (int y = y0; y < y1; ++y)
      for (int x = x0; x < x1; ++x) {
        const float sx = 32.0f + (float(x) - cx) * step, sy = 32.0f + (float(y) - cy) * step;
        const float white = sample(shape, sx, sy, step), alpha = std::max(white, sample(inside, sx, sy, step));
        const uint8_t level = alpha > 0.0f ? uint8_t(24.0f + 231.0f * std::min(1.0f, white / alpha)) : 0;
        const size_t o = size_t(rex::graphics::texture_util::GetTiledOffset2D(x, y, atlas->pitch, 2));
        if (o + 4 > sheet.size()) continue;
        sheet[o] = uint8_t(alpha * 255.0f + 0.5f);  // A R G B
        sheet[o + 1] = sheet[o + 2] = sheet[o + 3] = level;
      }
    ++painted;
  }
  return painted;
}

// 2026-12-29 (the owner: 360 ICONS and another binding show at once). Every menu bundle has the same button sheet. When
// the renderer is about to upload a texture whose bytes are exactly that sheet, it is painted in the game's memory first
// and its place is kept; when the setting or player 1's buttons change, the sheets that still hold what was painted last
// are painted again and the renderer is told. Any other bytes are left alone.
struct LiveSheets {
  std::mutex mutex;
  std::vector<uint8_t> shown;  // the sheet as it should be now
  std::map<uint32_t, uint32_t> places;  // physical address: the texture
};
LiveSheets g_live;

uint8_t* PhysicalHost(uint32_t physical) { return renut::gpu::GuestPhysicalPtr<uint8_t>(physical); }

void WriteSheet(uint32_t physical, const std::vector<uint8_t>& sheet) {
  std::memcpy(PhysicalHost(physical), sheet.data(), sheet.size());
  rex::memory::MarkExportWritePhysical(physical, sheet.size());
}

void OnBeforeUpload(uint32_t resource, uint32_t physical, uint32_t format, bool tiled, uint32_t width, uint32_t height) {
  const ButtonAtlas* atlas = g_buttons.load();
  if (!atlas || width != atlas->width || height != atlas->height || format != 6 || !tiled) return;
  std::lock_guard<std::mutex> lock(g_live.mutex);
  if (g_live.shown.empty()) return;
  const uint8_t* now = PhysicalHost(physical);
  if (!std::memcmp(now, g_live.shown.data(), g_live.shown.size())) {
    g_live.places[physical] = resource;
  } else if (!std::memcmp(now, atlas->tiled.data(), atlas->tiled.size())) {
    WriteSheet(physical, g_live.shown);
    g_live.places[physical] = resource;
    REXLOG_INFO("[menu] the button sheet at {:#x} shows the {}", physical, Icons360() ? "Xbox 360's buttons" : "Switch's buttons");
  }
}

// Every frame the menus are drawn (the game's drawing thread): nothing but a compare while nothing changed.
void UpdateSheets() {
  const ButtonAtlas* atlas = g_buttons.load(std::memory_order_acquire);
  if (!atlas) return;
  static rex::input::controls::ButtonMap map{};
  static int icons360 = -1;
  const auto map_now = rex::input::controls::MenuMap(0);
  const int icons_now = Icons360();
  if (icons_now == icons360 && map_now == map) return;
  icons360 = icons_now;
  map = map_now;
  std::vector<uint8_t> next = atlas->tiled;
  if (!icons_now) PaintButtons(atlas, next);
  std::lock_guard<std::mutex> lock(g_live.mutex);
  if (next == g_live.shown) return;
  int painted = 0;
  for (auto it = g_live.places.begin(); it != g_live.places.end();) {
    const auto [physical, resource] = *it;
    if (std::memcmp(PhysicalHost(physical), g_live.shown.data(), g_live.shown.size())) {
      it = g_live.places.erase(it);  // the game has put something else there
      continue;
    }
    WriteSheet(physical, next);
    renut::gpu::NoteTextureWritten(resource, physical, uint32_t(next.size()));
    ++it;
    ++painted;
  }
  g_live.shown = std::move(next);
  REXLOG_INFO("[menu] the menus' buttons are the {} now ({} sheet(s) painted again)", icons_now ? "Xbox 360's" : "Switch's", painted);
}

// ---- The game's EA TRAX plate (0.5.1): data\Global.txd, texture "EATrax", 256 x 128 DXT3, tiled ----
// The file is a table of 16-byte records from 0x10 (count at +8; each record's third word is a texture's offset); a
// texture is a 32-byte name, its width and height (two halfwords at +0x20), its D3D format (+0x28), the offset of
// its texels (+0x30) and a D3D texture header whose fetch constant starts at +0x44. Read with small reads only: the
// table, then the one texture (about 33 KB); the file itself is 22 MB and is never read whole.
std::atomic<const PlateArt*> g_plate{nullptr};

std::unique_ptr<PlateArt> ReadPlate(rex::filesystem::HostPathDevice* device, const std::string& path) {
  std::vector<uint8_t> head;
  if (!ReadDeviceFile(device, path, &head, 0, 0x10) || U32(head, 0) != 0xBCDEED81u) throw Fail{"not a texture file"};
  const uint32_t count = U32(head, 8), first = U32(head, 12);
  if (!count || count > 4096 || first != 0x10) throw Fail{"unexpected table"};
  std::vector<uint8_t> table;
  if (!ReadDeviceFile(device, path, &table, first, size_t(count) * 16)) throw Fail{"short table"};
  // This game's file has it at 0x2C8000: that record first, then the others in order.
  std::vector<uint32_t> offsets;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t at = U32(table, size_t(i) * 16 + 8);
    if (at == 0x2C8000u) offsets.insert(offsets.begin(), at);
    else offsets.push_back(at);
  }
  for (uint32_t at : offsets) {
    std::vector<uint8_t> e;
    if (!ReadDeviceFile(device, path, &e, at, 0x60) || std::memcmp(e.data(), "EATrax\0", 7)) continue;
    const uint32_t w = (U32(e, 0x20) >> 16), h = (U32(e, 0x20) & 0xFFFF), texels = U32(e, 0x30);
    const uint32_t f0 = U32(e, 0x44), f1 = U32(e, 0x48), f2 = U32(e, 0x4C);
    if (U32(e, 0x28) != 0x1A200153u || (f1 & 0x3F) != 0x13 || !(f0 & 0x80000000u) || (f2 & 0x1FFF) + 1 != w ||
        ((f2 >> 13) & 0x1FFF) + 1 != h || w != 256 || h != 128 || texels < 0x60 || texels > 0x10000)
      throw Fail{"the EATrax texture is not the 256 x 128 DXT3 one"};
    const uint32_t bw = w / 4, bh = h / 4, pitch = (bw + 31) & ~31u, rows = (bh + 31) & ~31u;
    std::vector<uint8_t> t;
    if (!ReadDeviceFile(device, path, &t, size_t(at) + texels, size_t(pitch) * rows * 16)) throw Fail{"short texels"};
    auto art = std::make_unique<PlateArt>();
    art->width = w;
    art->height = h;
    art->rgba.resize(size_t(w) * h * 4);
    auto word = [&](size_t o) { return uint32_t(t[o]) << 8 | t[o + 1]; };  // 8in16: the block's words, big-endian
    auto rgb = [](uint32_t c, uint8_t* out) {
      out[0] = uint8_t((c >> 11) * 255 / 31);
      out[1] = uint8_t(((c >> 5) & 63) * 255 / 63);
      out[2] = uint8_t((c & 31) * 255 / 31);
    };
    for (uint32_t by = 0; by < bh; ++by)
      for (uint32_t bx = 0; bx < bw; ++bx) {
        const size_t o = size_t(rex::graphics::texture_util::GetTiledOffset2D(int32_t(bx), int32_t(by), pitch, 4));
        if (o + 16 > t.size()) throw Fail{"a block outside the texels"};
        uint8_t pal[4][3];
        rgb(word(o + 8), pal[0]);
        rgb(word(o + 10), pal[1]);
        for (int k = 0; k < 3; ++k) {
          pal[2][k] = uint8_t((2 * pal[0][k] + pal[1][k]) / 3);
          pal[3][k] = uint8_t((pal[0][k] + 2 * pal[1][k]) / 3);
        }
        const uint32_t idx = word(o + 12) | word(o + 14) << 16;
        for (uint32_t py = 0; py < 4; ++py) {
          const uint32_t alpha = word(o + py * 2);
          for (uint32_t px = 0; px < 4; ++px) {
            uint8_t* d = &art->rgba[(size_t(by * 4 + py) * w + bx * 4 + px) * 4];
            const uint8_t* c = pal[(idx >> (2 * (py * 4 + px))) & 3];
            d[0] = c[0];
            d[1] = c[1];
            d[2] = c[2];
            d[3] = uint8_t(((alpha >> (4 * px)) & 15) * 17);
          }
        }
      }
    return art;
  }
  throw Fail{"no EATrax texture"};
}

constexpr int kPatchVersion = 11;  // 11: the icons are painted in memory, not in the files. 10: burnout_360_icons. 9: the Switch's buttons on the prompts. 0.4.1: constants in walk order; four rows; Driver Details > Settings.
                                  // 8 (0.5.2): MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS; no plugin rows
                                  // 0.5.1 (7): Driver Details > Settings has JUKEBOX and MODS too (its package moves).
                                  // 6 (0.5.1): Driver Details > Settings has the plugins' rows and MODS
                                  // 5 (0.5.0): Driver Details' ACHIEVEMENTS row has its own number
                                  // 0.5.0 (4): the plugins' rows, by their labels

// MP-B 0.3.0: the game's text table (language/strings/MainUS.bin): magic 766BF591, a word, the count, 0x10, then one
// big-endian offset per entry; an entry is a 4-byte key and a NUL-ended UTF-16BE text. Entries whose whole text is one
// of `swaps`' first strings get a copy with the second at the file's end, and their offset names the copy; nothing
// else moves. Returns the number of entries changed; throws Fail when the file is not laid out like that.
int PatchStrings(std::vector<uint8_t>& b, const std::vector<std::pair<std::string, std::string>>& swaps) {
  if (b.size() < 16 || U32(b, 0) != 0x766BF591u || U32(b, 12) != 0x10) throw Fail{"not a string table"};
  const uint32_t n = U32(b, 8);
  if (16 + size_t(n) * 4 > b.size()) throw Fail{"the string table's count runs past its end"};
  auto text_at = [&](size_t o) {
    std::string s;
    for (size_t e = o + 4;; e += 2) {
      if (e + 1 >= b.size()) throw Fail{"a string runs past the file's end"};
      const uint16_t c = uint16_t(b[e] << 8 | b[e + 1]);
      if (!c) return s;
      s += c < 0x80 ? char(c) : '\x7F';
    }
  };
  int changed = 0;
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t o = U32(b, 16 + size_t(i) * 4);
    if (o + 4 > b.size()) throw Fail{"an entry's offset is past the file's end"};
    const std::string text = text_at(o);
    for (const auto& [from, to] : swaps) {
      if (text != from) continue;
      while (b.size() % 4) b.push_back(0);
      const size_t at = b.size();
      b.insert(b.end(), b.begin() + o, b.begin() + o + 4);  // the key
      for (char c : to) {
        b.push_back(0);
        b.push_back(uint8_t(c));
      }
      b.push_back(0);
      b.push_back(0);
      P32(b, 16 + size_t(i) * 4, uint32_t(at));
      ++changed;
      break;
    }
  }
  return changed;
}

// The swaps, when the multiplayer mod runs (owner, 2026-12-09: "Online" for "Xbox Live" on the main menu and its
// screens; "Server Configuration" for the online menus' "Friends" prompt, whose Y opens it).
const std::vector<std::pair<std::string, std::string>>& OnlineSwaps() {
  static const std::vector<std::pair<std::string, std::string>> swaps = {
      {"XBOX LIVE", "ONLINE"},
      {"Friends", "Online Settings"},  // MP-B 0.3.1 (was "Server Configuration"): Y opens the Online Settings
      {"Play race and crash events online - target other Xbox Live gamers for Revenge!",
       "Play race and crash events online - target other players for Revenge!"},
  };
  return swaps;
}

rex::filesystem::HostPathDevice* g_device = nullptr;  // the game folder's, set once at the start; it lives as long as the game

std::filesystem::path MakeFiles(rex::filesystem::HostPathDevice* device) {
  g_device = device;
  const auto exe = rex::filesystem::GetExecutableFolder();
  if (exe.empty() || !device) return {};
  // The game's own button icons for the Jukebox page (read whatever the stamp says: a few hundred KB).
  for (const char* bundle : {"fe\\InGameSP.bin", "fe/InGameSP.bin", "fe\\FeMain.bin", "fe/FeMain.bin"}) {
    std::unique_ptr<ButtonAtlas> atlas;
    try {
      atlas = ReadButtons(device, bundle);
    } catch (const Fail& f) {
      REXLOG_INFO("[menu] {}: no button icons ({})", bundle, f.why);
    }
    if (atlas) {
      REXLOG_INFO("[menu] the game's button icons read ({} of them, {}x{})", atlas->icons.size(), atlas->width,
                  atlas->height);
      g_buttons.store(atlas.release());
      break;
    }
  }
  if (!g_buttons.load()) REXLOG_WARN("[menu] the game's button icons not read: the pages draw plain prompts");
  // 0.5.1: the game's EA TRAX plate for the Jukebox's page (two small reads and one of 33 KB).
  for (const char* file : {"data\\Global.txd", "data/Global.txd"}) {
    try {
      auto art = ReadPlate(device, file);
      REXLOG_INFO("[menu] the game's EA TRAX plate read ({}x{}, from {})", art->width, art->height, file);
      g_plate.store(art.release());
      break;
    } catch (const Fail& f) {
      REXLOG_INFO("[menu] {}: no EA TRAX plate ({})", file, f.why);
    }
  }

  const auto root = exe / "cache" / "menu_patch";
  // Beside the folder, not in it: the folder is laid over the game's files whole.
  const auto stamp_path = exe / "cache" / "menu_patch.stamp";
  std::vector<Row> pause_rows, front_rows;
  std::string plugin_labels;
  for (const rex::filesystem::ModInfo& mod : rex::filesystem::ListMods()) {
    if (kPatchVersion >= 8) break;  // 0.5.2: no plugin rows (MODS > the mod > A opens its page)
    if (!mod.running || !mod.plugin || mod.menu_label.empty()) continue;
    if (PluginRows().size() >= kPluginRowsMax) {
      REXLOG_WARN("[menu] no room for a row for '{}': {} plugin rows at most", mod.id, kPluginRowsMax);
      continue;
    }
    const size_t n = PluginRows().size();
    PluginRows().push_back({mod.id, mod.menu_label});
    pause_rows.push_back({"btn_plugin" + std::to_string(n), mod.menu_label, kPluginOption + uint32_t(n)});
    front_rows.push_back({"btn_plugin" + std::to_string(n), mod.menu_label, kPluginFrontOption + uint32_t(n)});
    plugin_labels += mod.menu_label + ", ";
  }
  pause_rows.push_back({"btn_mods", "MODS", kModsOption});
  front_rows.push_back({"btn_mods", "MODS", kModsFrontOption});
  // Driver Details > Settings: the rows end above the game's "Back" prompt whatever their number (four at the game's
  // own step of 40; a fifth, with two plugins, brings them closer).
  MenuSpec front_spec = kDriverSettings;
  if (front_rows.size() + 2 > 4) front_spec.gap = 120.0f / float(front_rows.size() + 1);
  if (!front_rows.empty()) front_spec.more_room = 0x1000;  // more than the two rows of 0.5.0: see PatchMenu
  for (auto* rows : {&pause_rows, &front_rows}) {
    const bool front = rows == &front_rows;
    rows->push_back({"btn_external_settings", "CONFIGURATION", front ? kConfigFrontOption : kConfigOption});
    rows->push_back({"btn_achievements", "ACHIEVEMENTS", front ? kAchievementsFrontOption : kAchievementsOption});
    rows->push_back({"btn_controls", "CONTROLS", front ? kControlsFrontOption : kControlsOption});
  }
  struct Job {
    const char* bundle;
    const MenuSpec* spec;
    const std::vector<Row>* rows;
  };
  const Job jobs[] = {{"InGameSP.bin", &kPauseOptions, &pause_rows}, {"InGameCR.bin", &kPauseOptions, &pause_rows},
                      {"InGameGP.bin", &kPauseOptions, &pause_rows}, {"InGameM2.bin", &kPauseOptions, &pause_rows},
                      {"InGameMP.bin", &kPauseOptions, &pause_rows}, {"FeMain.bin", &front_spec, &front_rows}};

  // The stamp: this patch's version, the rows (the Jukebox's switch among them) and each source's identity. Files made
  // under another stamp (an older release, the Jukebox on at the last start, a changed or modded bundle) are never
  // laid over the game: the folder is emptied and made again. Made but unchanged: used as they are (no 40 MB write
  // to the SD card at every start).
  std::string stamp = "version " + std::to_string(kPatchVersion) + "\nrows";
  for (const Row& r : pause_rows) stamp += " " + r.name + "=" + r.label;
  stamp += "\nfront";
  for (const Row& r : front_rows) stamp += " " + r.name + "=" + r.label;
  stamp += "\n";
  for (const Job& j : jobs) stamp += std::string(j.bundle) + " " + Identity(device, std::string("fe\\") + j.bundle) + "\n";
  // MP-B 0.3.0: the text table's swaps, with the multiplayer mod only.
  bool online_mod = false;
  for (const rex::filesystem::ModInfo& mod : rex::filesystem::ListMods())
    online_mod = online_mod || (mod.running && mod.plugin && mod.id == "multiplayer");
  const char* kStrings = "language\\strings\\MainUS.bin";
  if (online_mod) {
    stamp += "strings";
    for (const auto& [from, to] : OnlineSwaps()) stamp += " " + from + "=" + to;
    stamp += "\nMainUS.bin " + Identity(device, kStrings) + "\n";
  }
  std::error_code ec;
  {
    std::ifstream in(stamp_path, std::ios::binary);
    std::string old((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.good() || in.eof()) {
      if (old == stamp) {
        int present = 0;
        for (const Job& j : jobs) present += std::filesystem::is_regular_file(root / "fe" / j.bundle, ec);
        if (present) {
          REXLOG_INFO("[menu] patched menus up to date ({} file(s), version {})", present, kPatchVersion);
          return root;
        }
      }
    }
  }
  std::filesystem::remove(stamp_path, ec);
  // Our own copies only, made again from the player's files. File by file: on the Switch std::filesystem::remove_all
  // leaves a folder that has files in it (0.4.1's first console run kept 0.4.0's files and patched nothing). A folder
  // that stays (empty) is harmless; a file that stays is not, and then nothing is laid over the game.
  {
    std::vector<std::filesystem::path> files, dirs;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      std::error_code e2;
      if (it->is_directory(e2))
        dirs.push_back(it->path());
      else
        files.push_back(it->path());
    }
    ec.clear();
    for (const Job& j : jobs) files.push_back(root / "fe" / j.bundle);
    for (const auto& f : files) std::filesystem::remove(f, ec);
    std::sort(dirs.begin(), dirs.end(), [](const auto& a, const auto& b) { return a.native().size() > b.native().size(); });
    for (const auto& d : dirs) std::filesystem::remove(d, ec);
    std::filesystem::remove(root, ec);
    ec.clear();
    int left = 0;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      std::error_code e2;
      if (!it->is_directory(e2)) {
        // One of the bundles made below is overwritten whole (or, if it cannot be, nothing is laid over: see below).
        bool ours = false;
        for (const Job& j : jobs) ours |= it->path() == root / "fe" / j.bundle;
        if (ours) continue;
        ++left;
        REXLOG_WARN("[menu] {} could not be removed", rex::path_to_utf8(it->path()));
      }
    }
    ec.clear();
    if (left) {
      REXLOG_WARN("[menu] cache/menu_patch still holds {} old file(s): the game's own menus are used", left);
      return {};
    }
  }
  std::filesystem::create_directories(root / "fe", ec);
  int made = 0;
  for (const Job& j : jobs) {
    std::vector<uint8_t> data;
    if (!ReadDeviceFile(device, std::string("fe\\") + j.bundle, &data) &&
        !ReadDeviceFile(device, std::string("fe/") + j.bundle, &data)) {
      REXLOG_WARN("[menu] fe/{} not read: its {} menu stays the game's", j.bundle, j.spec->package);
      if (std::filesystem::exists(root / "fe" / j.bundle, ec)) {
        REXLOG_WARN("[menu] an old fe/{} stays in cache/menu_patch: the game's own menus are used", j.bundle);
        return {};
      }
      continue;
    }
    try {
      PatchMenu(data, *j.spec, *j.rows);
    } catch (const Fail& f) {
      REXLOG_WARN("[menu] fe/{}: {}; its {} menu stays the game's", j.bundle, f.why, j.spec->package);
      if (std::filesystem::exists(root / "fe" / j.bundle, ec)) {
        REXLOG_WARN("[menu] an old fe/{} stays in cache/menu_patch: the game's own menus are used", j.bundle);
        return {};
      }
      continue;
    }
    if (std::filesystem::exists(root / "fe" / j.bundle, ec)) REXLOG_INFO("[menu] fe/{}: the old copy is overwritten", j.bundle);
    std::ofstream o(root / "fe" / j.bundle, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    o.close();
    if (!o) {
      REXLOG_WARN("[menu] cache/menu_patch/fe/{} not written", j.bundle);
      std::filesystem::remove(root / "fe" / j.bundle, ec);
      if (std::filesystem::exists(root / "fe" / j.bundle, ec)) {
        REXLOG_WARN("[menu] an old fe/{} stays in cache/menu_patch: the game's own menus are used", j.bundle);
        return {};
      }
      continue;
    }
    ++made;
  }
  if (online_mod) {
    std::vector<uint8_t> data;
    try {
      if (!ReadDeviceFile(device, kStrings, &data) && !ReadDeviceFile(device, "language/strings/MainUS.bin", &data))
        throw Fail{"not read"};
      const int changed = PatchStrings(data, OnlineSwaps());
      std::filesystem::create_directories(root / "language" / "strings", ec);
      std::ofstream o(root / "language" / "strings" / "MainUS.bin", std::ios::binary | std::ios::trunc);
      o.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
      o.close();
      if (!o) {
        std::filesystem::remove(root / "language" / "strings" / "MainUS.bin", ec);
        throw Fail{"not written"};
      }
      REXLOG_INFO("[menu] language/strings/MainUS.bin: {} text(s) changed for the multiplayer mod (XBOX LIVE is ONLINE)",
                  changed);
      ++made;
    } catch (const Fail& f) {
      REXLOG_WARN("[menu] language/strings/MainUS.bin: {}; the game's own texts stay", f.why);
    }
  }
  if (!made) return {};  // nothing written: nothing laid over
  {
    std::ofstream s(stamp_path, std::ios::binary | std::ios::trunc);  // last: a cut-short run makes them again
    s << stamp;
  }
  REXLOG_INFO("[menu] menus patched (version {}): Pause > Options {}MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS; "
              "Driver Details > Settings {}MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS; {} bundle(s)",
              kPatchVersion, plugin_labels, plugin_labels, made);
  return root;
}

}  // namespace

void OnOptionsHotkey(int player);  // below
void Install() {
  rex::filesystem::SetGeneratedFiles(&MakeFiles);
  rex::input::controls::SetOptionsHotkeyHook(&OnOptionsHotkey);
  renut::gpu::g_before_upload.store(&OnBeforeUpload, std::memory_order_release);
}

const ButtonAtlas* Buttons() { return g_buttons.load(); }
const PlateArt* TraxPlate() { return g_plate.load(); }
bool ReadGameFile(const std::string& path, std::vector<uint8_t>* out, size_t offset, size_t size) {
  std::string other = path;
  std::replace(other.begin(), other.end(), '/', '\\');
  for (const std::string& p : {other, path})
    if (g_device && ReadDeviceFile(g_device, p, out, offset, size) && out->size() == size) return true;
  return false;
}
OptionListenerFn& OptionListener() {
  static OptionListenerFn listener = nullptr;
  return listener;
}
// MP-B 0.3.1: the screen manager is one object of the game's (every log since MP-B 0.3.0 has it at this address), so
// the screen can be read before the first option is chosen (the credits line's rule needs the start screens).
std::atomic<uint32_t> g_screen_manager{0x82A52AD0};
std::atomic<uint8_t*> g_guest_base{nullptr};
uint32_t CurrentScreen() {
  const uint32_t manager = g_screen_manager.load(std::memory_order_relaxed);
  uint8_t* base = g_guest_base.load(std::memory_order_relaxed);
  return manager && base ? GuestWord(base, manager + 0xE0) : 0;
}
// MP-B 0.3.2. The front end's popup object is at 0x82A528B0 (the r3 of every call of its "show" function,
// sub_821E6928). The show function keeps the box's answer callback at +520 and sets the byte at +536 until the menu
// movie has taken the box. PC run z05_probe: a box that waits for the player (QUICK MATCH's ranked question, "no
// games found") has its callback there until the player answers, then 0; a box the game takes down by itself
// (signing in, searching) has none and only the byte, for a frame or two.
bool PopupUp() {
  uint8_t* base = g_guest_base.load(std::memory_order_relaxed);
  return base && (GuestWord(base, 0x82A528B0 + 520) != 0 || *GuestHost(base, 0x82A528B0 + 536) != 0);
}

bool OpenPluginRow(uint32_t option) {
  const bool front = option >= kPluginFrontOption;
  const uint32_t first = front ? kPluginFrontOption : kPluginOption;
  if (option < first || option - first >= PluginRows().size()) return false;
  const PluginRowInfo& row = PluginRows()[option - first];
  REXLOG_INFO("[menu] {} chosen ({})", row.label, front ? "Driver Details" : "Pause");
  burnout::mod_pages::OpenPlugin(row.id, row.label,
                                 front ? burnout::mod_pages::From::kDriverDetails : burnout::mod_pages::From::kPause);
  return true;
}

// 2026-12-29 (owner: split screen feels like twice the speed). The Xbox 360 game holds split screen at 30 frames a
// second and moves it two 60ths of a second or more a frame. Nothing holds it here, so its clock ran at frames / 30
// (PC: 2.00 at 60 fps, 1.00 at 24). Split screen is kept on the single player's timing instead: as many 60ths as real
// time asks for. The game asks for two steps again after each of its steps; the request is taken back here, once a
// frame, before the next frame reads it (sub_821152D0). A single player's crash asks for the same and is left alone.
void SplitScreenRealTime(uint8_t* base) {
  constexpr uint32_t kLocalPlayers = 0x82CE000C;    // the ones on this console only (online rivals are counted apart)
  constexpr uint32_t kTwoStepsWanted = 0x828BA557;  // byte
  constexpr uint32_t kStepMode = 0x828BA55C;        // word: 0 a fixed count a frame, 1 real time
  if (GuestWord(base, kLocalPlayers) < 2 || !*GuestHost(base, kTwoStepsWanted)) return;
  *GuestHost(base, kTwoStepsWanted) = 0;
  if (!GuestWord(base, kStepMode)) *GuestHost(base, kStepMode + 3) = 1;
}

}  // namespace burnout::menu_patch

REX_EXTERN(__imp__sub_821EC580);  // the game's dispatch of a screen's option (r3: the screen manager, r4: the option)
REX_EXTERN(__imp__sub_82426FC0);  // the game's draw of its menus (the Apt root movie), once a frame
REX_EXTERN(__imp__sub_8245E0A0);  // its first step: the menus' draw depth +1 and their per-frame pass

// The game's option dispatch (MenuScreenManager.SelectedOption of every screen, sub_821D04F0 and sub_821ADF30 call
// it with the screen manager and the number): our rows' numbers open the port's pages and menus, the rest go to the
// game. The game's screen stays as it is (its row chosen): the port's page takes the pad until it closes, then the
// game has it back once every button is up.
REX_HOOK_RAW(sub_821EC580) {
  namespace mp = burnout::menu_patch;
  const uint32_t option = ctx.r4.u32;
  if (mp::OpenPluginRow(option)) return;
  switch (option) {
    case mp::kModsOption:
    case mp::kModsFrontOption:
      REXLOG_INFO("[menu] MODS chosen ({})", option == mp::kModsFrontOption ? "Driver Details" : "Pause");
      burnout::mod_pages::Open(burnout::mod_pages::Page::kMods, option == mp::kModsFrontOption
                                                                    ? burnout::mod_pages::From::kDriverDetails
                                                                    : burnout::mod_pages::From::kPause);
      return;
    case mp::kConfigOption:
    case mp::kConfigFrontOption:
      // 0.5.2: the port's CONFIGURATION page in the game's manner (was EXTERNAL SETTINGS: the green game menu).
      REXLOG_INFO("[menu] CONFIGURATION chosen ({})", option == mp::kConfigFrontOption ? "Driver Details" : "Pause");
      burnout::mod_pages::Open(burnout::mod_pages::Page::kConfig, option == mp::kConfigFrontOption
                                                                      ? burnout::mod_pages::From::kDriverDetails
                                                                      : burnout::mod_pages::From::kPause);
      return;
    case mp::kControlsOption:
    case mp::kControlsFrontOption:
      // 2026-12-19: the owner's CONTROLS screens (burnout_controls_page.cpp), one page for both of the game's menus (was
      // the game menu's P1 to P4 tabs). The game's menu under it keeps its screen and its chosen row.
      REXLOG_INFO("[menu] CONTROLS chosen ({})", option == mp::kControlsFrontOption ? "Driver Details" : "Pause");
      burnout::mod_pages::Open(burnout::mod_pages::Page::kControls, option == mp::kControlsFrontOption
                                                                        ? burnout::mod_pages::From::kDriverDetails
                                                                        : burnout::mod_pages::From::kPause);
      return;
    case mp::kAchievementsOption:
    case mp::kAchievementsFrontOption:
      // 0.5.0: the port's own page in the game's manner (burnout_mod_pages.cpp), not the overlay's green list.
      REXLOG_INFO("[menu] ACHIEVEMENTS chosen ({})", option == mp::kAchievementsFrontOption ? "Driver Details" : "Pause");
      burnout::mod_pages::OpenAchievements(option == mp::kAchievementsFrontOption ? burnout::mod_pages::From::kDriverDetails
                                                                                  : burnout::mod_pages::From::kPause);
      return;
    default:
      // MP-B 0.3.0: every option the game's own menus dispatch is logged (the online gate tells XBOX LIVE from
      // BURNOUT CLIPS by it) and handed to whoever listens before the game acts on it.
      REXLOG_INFO("[menu] option {} chosen (screen manager {:08X})", option, ctx.r3.u32);
      mp::g_screen_manager.store(ctx.r3.u32, std::memory_order_relaxed);
      mp::g_guest_base.store(base, std::memory_order_relaxed);
      if (mp::OptionListener() && mp::OptionListener()(option)) return;
      __imp__sub_821EC580(ctx, base);
  }
}

#include <rex/cvar.h>
#include <rex/memory.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_STRING(burnout_test_screen_script, "", "Burnout/Mods",
                      "Test runs only (MP-B 0.3.1): menu choices made for the player by the game's screen, not by the "
                      "clock: \"8:0,9:0,44:0,4:2\" chooses option 0 once screen 0x8 has been up for 2.5 s, then option 0 "
                      "on screen 0x9, and so on, each through the game's own option dispatch (screens in hex). An "
                      "emulator's speed varies too much for timed presses to reach the same menu twice.");
REXCVAR_DEFINE_INT32(burnout_diag_apt_tree, 0, "Burnout/Mods",
                     "Diagnosis only: when a page of the port opens, the game's menu tree is written to the log down "
                     "to this depth (0: off). The game stands still while it is written.");

namespace burnout::menu_patch {
namespace {
// The game's menu tree as sub_82477078 draws it (read from that function and its callees, 2026-12-02):
//   root = *(0x82D397E0); the root's display list is at root + 24: A = *(list), B = *A, first node = *(B + 80);
//   a node: +4 flags (bits 0-6 its type; 0x08000000 = drawn), +72 its data, +80 the next node of the same list;
//   a sprite's or movie's own list is at data + 36, read the same way.
// Every address is checked against the game's heaps before it is read: the tree is the game's, and it changes.
constexpr uint32_t kNodeShown = 0x08000000u;
std::atomic<bool> g_front_end{true};
bool Readable(uint32_t va, uint32_t size) {
  auto* memory = REX_KERNEL_MEMORY();
  if (!memory || va < 0x10000u || va + size < va) return false;
  const auto* heap = memory->LookupHeap(va);
  if (!heap || memory->LookupHeap(va + size - 1) != heap) return false;
  const auto access = const_cast<rex::memory::BaseHeap*>(heap)->QueryRangeAccess(va, va + size - 1);
  return access == rex::memory::PageAccess::kReadOnly || access == rex::memory::PageAccess::kReadWrite ||
         access == rex::memory::PageAccess::kExecuteReadOnly || access == rex::memory::PageAccess::kExecuteReadWrite;
}
void GuestWordSet(uint8_t* base, uint32_t va, uint32_t value) {
  value = __builtin_bswap32(value);
  std::memcpy(GuestHost(base, va), &value, 4);
}
// The first node of the list at `list` (a root's +24, a sprite's data +36), or 0.
uint32_t FirstNode(uint8_t* base, uint32_t list) {
  if (!Readable(list, 4)) return 0;
  const uint32_t a = GuestWord(base, list);
  if (!Readable(a, 4)) return 0;
  const uint32_t b2 = GuestWord(base, a);
  if (!Readable(b2, 96)) return 0;
  return GuestWord(base, b2 + 80);
}
uint32_t FirstChild(uint8_t* base, uint32_t node) {
  if (!Readable(node, 96)) return 0;
  const uint32_t data = GuestWord(base, node + 72);
  return Readable(data, 64) ? FirstNode(base, data + 36) : 0;
}
bool StringIs(uint8_t* base, uint32_t va, const char* text) {
  const uint32_t n = uint32_t(std::strlen(text)) + 1;
  return Readable(va, n) && !std::memcmp(GuestHost(base, va), text, n);
}
// Whether this node is the front end's background movie's player: the sprite whose class has the members
// lsVideoName and lbLoop (the bgvideo package of FeMain.bin; its data + 32 is the record that names them at +48, +56).
bool IsVideoSprite(uint8_t* base, uint32_t node) {
  if (!Readable(node, 96)) return false;
  const uint32_t data = GuestWord(base, node + 72);
  if (!Readable(data, 64)) return false;
  const uint32_t rec = GuestWord(base, data + 32);
  if (!Readable(rec, 64)) return false;
  return StringIs(base, GuestWord(base, rec + 48), "lsVideoName");
}
bool HoldsVideo(uint8_t* base, uint32_t node, int depth) {
  if (IsVideoSprite(base, node)) return true;
  if (depth <= 0) return false;
  int guard = 0;
  for (uint32_t c = FirstChild(base, node); c && guard < 16; ++guard) {
    if (HoldsVideo(base, c, depth - 1)) return true;
    if (!Readable(c, 96)) break;
    c = GuestWord(base, c + 80);
  }
  return false;
}
// The menus the game has loaded are the children of the root's one node, the lowest first. Fills `over` with the
// ones drawn over the background movie; false when there is no background movie (a race: the menus are the pause's).
bool MenusOverBackground(uint8_t* base, uint32_t root, std::vector<uint32_t>* over) {
  over->clear();
  const uint32_t top = FirstNode(base, root + 24);
  bool found = false;
  int guard = 0;
  for (uint32_t c = FirstChild(base, top); c && guard < 48; ++guard) {
    if (!Readable(c, 96)) return false;
    if (found) over->push_back(c);
    else if (HoldsVideo(base, c, 2)) found = true;
    c = GuestWord(base, c + 80);
  }
  return found;
}
std::string DiagString(uint8_t* base, uint32_t va) {
  if (!Readable(va, 48)) return {};
  std::string s;
  for (uint32_t i = 0; i < 40; ++i) {
    const char c = char(*GuestHost(base, va + i));
    if (!c) break;
    if (c < 32 || c > 126) return {};
    s += c;
  }
  return s.size() >= 3 && s.size() < 40 ? s : std::string();
}
void DiagNode(uint8_t* base, uint32_t node, int depth, int max_depth, int* budget) {
  for (int guard = 0; node && guard < 64 && *budget > 0; ++guard) {
    if (!Readable(node, 96)) return;
    --*budget;
    const uint32_t flags = GuestWord(base, node + 4), data = GuestWord(base, node + 72);
    std::string line = fmt::format("{:{}}node {:08X} flags {:08X} type {} {} data {:08X}", "", depth * 2, node, flags,
                                   flags & 0x7F, (flags & kNodeShown) ? "shown" : "HIDDEN", data);
    if (Readable(data, 64))
      for (uint32_t o = 0; o < 64; o += 4) {
        const uint32_t w = GuestWord(base, data + o);
        if (const std::string s = DiagString(base, w); !s.empty()) line += fmt::format(" d+{}='{}'", o, s);
        if (Readable(w, 64))
          for (uint32_t q = 0; q < 64; q += 4)
            if (const std::string s2 = DiagString(base, GuestWord(base, w + q)); !s2.empty())
              line += fmt::format(" d+{}>{}='{}'", o, q, s2);
      }
    REXLOG_INFO("[menu] tree: {}", line);
    if (depth + 1 < max_depth)
      if (const uint32_t first = FirstChild(base, node)) DiagNode(base, first, depth + 1, max_depth, budget);
    node = GuestWord(base, node + 80);
  }
}
}  // namespace
bool FrontEndShown() { return g_front_end.load(std::memory_order_relaxed); }

// ---- The Options menu hotkey (2026-12-19) ----
// It goes the way the player's hands go: Start pauses the race, then the pause menu's own OPTIONS (option 2 on its
// screen 0x21) is dispatched as its A does; Options is screen 0x24. Read on the PC, 2026-12-19: the screen's number
// stays 0x21 after RESUME, so it does not say whether the race is paused; the byte at 0x829242D4 does. It was 0 from
// the pause to the resume (Options included) at every one of 12 pauses, and 1 in the race, on the start card, in
// the replay (paused too), the results and the front end.
namespace {
constexpr uint32_t kRunningFlag = 0x829242D4, kScreenRace = 0x1f, kScreenPause = 0x21, kOptionOptions = 2;
std::atomic<int64_t> g_hotkey_ms{0};  // when the hotkey pressed Start (0: nothing waits)
int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
bool Paused(uint8_t* base) { return *GuestHost(base, kRunningFlag) == 0; }
bool MenuUp() { return burnout::mod_pages::IsOpen() || blur::GameMenuShown() || PopupUp(); }
// Once a drawn frame of the game's menus. True: the pause menu the hotkey asked for is up, choose its OPTIONS now.
bool OptionsHotkeyStep(uint8_t* base) {
  static int64_t paused_ms = 0;
  const int64_t asked = g_hotkey_ms.load(), now = NowMs();
  if (!asked) return false;
  if (MenuUp() || now - asked > 2500) {  // the game did not pause (a start card, a crash's camera)
    REXLOG_INFO("[menu] options hotkey: the game did not pause, given up");
    g_hotkey_ms.store(0);
    paused_ms = 0;
    return false;
  }
  if (!Paused(base) || CurrentScreen() != kScreenPause) {
    paused_ms = 0;
    return false;
  }
  if (!paused_ms) paused_ms = now;
  if (now - paused_ms < 350) return false;  // the pause menu comes in first
  g_hotkey_ms.store(0);
  paused_ms = 0;
  REXLOG_INFO("[menu] options hotkey: the pause menu's OPTIONS");
  return true;
}
}  // namespace
// On the thread that read the pad. The menus' draw hook does not run in a race without a menu (PC, 2026-12-19: a request
// left for it was found at the replay), so Start is pressed here and the hook goes on from the pause menu.
void OnOptionsHotkey(int player) {
  uint8_t* base = g_guest_base.load(std::memory_order_relaxed);
  if (!base) return;
  const uint32_t screen = CurrentScreen();
  // In a race that runs; a menu that is up (the pause menu too) keeps the controllers.
  if (MenuUp() || Paused(base) || (screen != kScreenRace && screen != kScreenPause)) {
    REXLOG_INFO("[menu] options hotkey (player {}): not in a running race (screen {:#x}), nothing done", player + 1, screen);
    return;
  }
  REXLOG_INFO("[menu] options hotkey (player {}): pausing", player + 1);
  g_hotkey_ms.store(NowMs());
  rex::kernel::xam::InjectFirstControllerButtons(0x0010, 6);  // Start
}
}  // namespace burnout::menu_patch

// While a page or the game menu opened from a row covers the screen, the game's menus are not drawn: only the paused
// race (or the front end's background) and the port's page are seen.
//  - In a race the scene is not part of the menus: the whole tree's draw (sub_82477078) is left out. Everything else
//    the draw does is kept: the depth count +1 and the per-frame pass (sub_8245E0A0), then the count -1, as the
//    original does around the tree's draw. (0.4.0)
//  - In the front end (Driver Details) the background movie IS one of the tree's menus, so leaving the tree out left
//    the page on black (0.5.0, seen on the console). 0.5.1: there the tree is drawn, with the menus over the
//    background movie marked "not drawn" for the length of this one draw. Nothing is copied or drawn twice: it is the
//    game's own draw of its own movie, and the marks are put back before the game runs its menus again.
// The game's menus stay loaded and keep their state; they are drawn again from the next frame after the page.
REX_HOOK_RAW(sub_82426FC0) {
  namespace mp = burnout::menu_patch;
  mp::g_guest_base.store(base, std::memory_order_relaxed);  // MP-B 0.3.1 (CurrentScreen before any option)
  mp::SplitScreenRealTime(base);
  mp::UpdateSheets();
  {
    // burnout_test_screen_script (test runs only): the next step's option once its screen has stood for 2.5 s.
    static const std::string script = REXCVAR_GET(burnout_test_screen_script);
    static size_t at = 0;
    static uint32_t stood_screen = ~0u;
    static auto stood_since = std::chrono::steady_clock::now();
    if (at < script.size()) {
      const uint32_t screen = mp::CurrentScreen();
      const auto now = std::chrono::steady_clock::now();
      if (screen != stood_screen) {
        stood_screen = screen;
        stood_since = now;
      }
      const size_t colon = script.find(':', at);
      size_t end = script.find(',', at);
      if (end == std::string::npos) end = script.size();
      const size_t next_colon = end < script.size() ? script.find(':', end + 1) : std::string::npos;
      if (colon == std::string::npos || colon > end) {
        at = script.size();
      } else if (next_colon != std::string::npos &&
                 screen == uint32_t(std::strtoul(script.substr(end + 1, next_colon - end - 1).c_str(), nullptr, 16))) {
        at = end + 1;  // the next step's screen is up
        stood_since = now;
      } else if (screen == uint32_t(std::strtoul(script.substr(at, colon - at).c_str(), nullptr, 16)) &&
                 now - stood_since > std::chrono::milliseconds(2500) && !burnout::mod_pages::IsOpen()) {
        const std::string what = script.substr(colon + 1, end - colon - 1);
        const bool wait_only = what == "-";  // "36:-": only wait for the screen (MP-B 0.3.2)
        if (what == "b") {  // "3a:b": the pad's B for the game, once the screen has stood for 6 s
          if (now - stood_since > std::chrono::milliseconds(6000)) {
            REXLOG_INFO("[menu] burnout_test_screen_script: B on screen {:#x} after 6 s on it", screen);
            rex::kernel::xam::InjectFirstControllerButtons(0x2000, 6);
            stood_since = now;
            if (end >= script.size()) at = end;
          }
        } else {
        const uint32_t option = uint32_t(std::strtoul(what.c_str(), nullptr, 10));
        // A step is repeated (every 2.5 s) while its screen stays up and goes on once the next step's screen shows
        // (below); the last step is done once.
        if (end >= script.size()) at = end;
        stood_since = now;
        if (!wait_only) {
          REXLOG_INFO("[menu] burnout_test_screen_script: option {} on screen {:#x}", option, screen);
          const PPCContext saved = ctx;
          ctx.r3.u64 = mp::g_screen_manager.load(std::memory_order_relaxed);
          ctx.r4.u64 = option;
          rex::ppc::CallGuest(&sub_821EC580, ctx, base);  // (a hook wraps it: tools/fixed_ctx_check.py wants none called plainly)
          ctx = saved;
        }
        }
      }
    }
  }
  if (mp::OptionsHotkeyStep(base)) {  // 2026-12-19: the Options menu hotkey
    const PPCContext saved = ctx;
    ctx.r3.u64 = mp::g_screen_manager.load(std::memory_order_relaxed);
    ctx.r4.u64 = mp::kOptionOptions;
    rex::ppc::CallGuest(&sub_821EC580, ctx, base);
    ctx = saved;
  }
  static bool was_covering = false;
  {
    // MP-B 0.3.0: the front end or a race (the port credits line is drawn in the front end only).
    static uint32_t frames = 0;
    if (frames++ % 15 == 0) {
      const uint32_t root = mp::GuestWord(base, 0x82D397E0);
      static std::vector<uint32_t> scratch;
      mp::g_front_end.store(!root || mp::MenusOverBackground(base, root, &scratch), std::memory_order_relaxed);
    }
  }
  {
    static bool popup_was = false;  // (the log: when the game's own message boxes come and go)
    if (const bool up = mp::PopupUp(); up != popup_was) {
      popup_was = up;
      REXLOG_INFO("[menu] the game's message box is {}", up ? "up" : "down");
    }

  }
  // MP-B 0.3.2 (owner: "the old Xbox Live menu does not appear as an intermediate menu"): while the port's online
  // main menu stands for the game's (the login done, the game's online main menu its screen), the game's own menu
  // movie for that screen is not drawn, whether the port's page is up or one of the game's message boxes is (QUICK
  // MATCH's questions): the first menu over the background movie is the screen's own; the boxes are later ones.
  const bool page_covers = burnout::mod_pages::Covering() || blur::GameMenuCoveringGame() || burnout::updater::Covering();
  const bool hide_main = !page_covers && burnout::mp::OnlineMenuReady() && mp::CurrentScreen() == mp::kScreenOnlineMain;
  if (!page_covers && !hide_main) {
    was_covering = false;
    __imp__sub_82426FC0(ctx, base);
    return;
  }
  constexpr uint32_t kRoot = 0x82D397E0;   // -26656 from 0x82D40000: the menus' root object (0 before the menus)
  constexpr uint32_t kDepth = 0x82D3A538;  // -23240: the draw depth count (halfword)
  const uint32_t root = mp::GuestWord(base, kRoot);
  if (!root) return;
  static std::vector<uint32_t> over;  // this thread's alone (the game draws its menus on one thread)
  const bool background = mp::MenusOverBackground(base, root, &over);
  if (hide_main) {
    if (!background || over.empty()) {
      __imp__sub_82426FC0(ctx, base);
      return;
    }
    over.resize(1);
  }
  if (!was_covering && !hide_main) {
    was_covering = true;
    REXLOG_INFO("[menu] a page covers the game's menus: {}", background
                    ? fmt::format("the background movie stays drawn, {} menu(s) over it are not", over.size())
                    : std::string("no background movie among them (a race): the menus are not drawn"));
    if (const int depth = REXCVAR_GET(burnout_diag_apt_tree); depth > 0) {
      const uint32_t first = mp::FirstNode(base, root + 24);
      REXLOG_INFO("[menu] tree: root {:08X}, first node {:08X}", root, first);
      int budget = 400;
      mp::DiagNode(base, first, 0, depth, &budget);
    }
  }
  if (background) {
    uint32_t was[48];
    size_t n = 0;
    for (uint32_t node : over) {
      if (n == 48) break;
      was[n] = mp::GuestWord(base, node + 4);
      mp::GuestWordSet(base, node + 4, was[n] & ~mp::kNodeShown);
      ++n;
    }
    __imp__sub_82426FC0(ctx, base);
    for (size_t i = 0; i < n; ++i) {
      // Only the mark is put back: the game may have changed the word's other bits while it drew.
      const uint32_t now = mp::GuestWord(base, over[i] + 4);
      mp::GuestWordSet(base, over[i] + 4, (now & ~mp::kNodeShown) | (was[i] & mp::kNodeShown));
    }
    return;
  }
  __imp__sub_8245E0A0(ctx, base);
  burnout::menu_patch::GuestHalfAdd(base, kDepth, -1);
}
