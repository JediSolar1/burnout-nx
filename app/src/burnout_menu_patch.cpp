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

#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/filesystem/entry.h>
#include <rex/filesystem/file.h>
#include <rex/filesystem/mods.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/func.h>

#include "burnout_mod_pages.h"

namespace burnout::menu_patch {
namespace {

constexpr uint32_t kJukeboxOption = 19010;
constexpr uint32_t kModsOption = 19011;
constexpr float kRowGap = 42.0f;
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

// Adds the rows to the bundle's pauseoptions package. Throws Fail when the bundle is not as expected.
void PatchPauseOptions(std::vector<uint8_t>& b, const std::vector<Row>& rows) {
  if (b.size() < 16 || U32(b, 0) != 0x9592E537) throw Fail{"not an FE bundle"};
  const uint32_t count = U32(b, 8), table = U32(b, 12);
  size_t pkg = 0;
  std::vector<size_t> starts;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t e = U32(b, table + i * 4);
    starts.push_back(U32(b, e + 4));
    if (CStr(b, U32(b, e)) == "pauseoptions") pkg = U32(b, e + 4);
  }
  if (!pkg) throw Fail{"no pauseoptions package"};
  size_t next = b.size();
  for (size_t s : starts)
    if (s > pkg && s < next) next = s;
  const size_t apt = pkg + U32(b, pkg + 12), con = pkg + U32(b, pkg + 16), con_end = pkg + U32(b, pkg + 20);
  const size_t pkg_end = pkg + U32(b, pkg + 8);
  if (std::memcmp(&b[apt], "Apt Data:7", 10) || std::memcmp(&b[con], "Apt constant file", 17))
    throw Fail{"unexpected package layout"};
  if (pkg_end - con_end != 16) throw Fail{"unexpected package end"};
  for (size_t i = pkg_end; i < next; ++i)
    if (b[i]) throw Fail{"no free room after the package"};
  const std::vector<uint8_t> trailer(b.begin() + con_end, b.begin() + pkg_end);
  std::fill(b.begin() + con_end, b.begin() + pkg_end, 0);
  const size_t movie = apt + U32(b, con + 0x14);
  const uint32_t ncon = U32(b, con + 0x18), items_off = U32(b, con + 0x1C);
  if (U32(b, movie) != 9 || U32(b, movie + 8) != 1) throw Fail{"unexpected movie"};

  // ---- Constants: found, or added (the table grows in place; the strings it grows over move to the free room) ----
  struct Const {
    uint32_t type, value;
    std::string text;  // a new string
    bool fresh = false;
  };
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
    row_tab.push_back(V(7, uint32_t(2 + n)));
  }
  const uint32_t old_end = items_off + ncon * 8, grown_end = items_off + uint32_t(consts.size()) * 8;
  uint32_t at = uint32_t(con_end - con);
  auto put_string = [&](const std::string& s) {
    if (con + at + s.size() + 1 > b.size()) throw Fail{"bundle too small"};
    std::memcpy(&b[con + at], s.c_str(), s.size() + 1);
    const uint32_t o = at;
    at += uint32_t(s.size() + 1);
    return o;
  };
  for (uint32_t i = 0; i < ncon; ++i)
    if (consts[i].type == 1 && consts[i].value >= old_end && consts[i].value < grown_end)
      consts[i].value = put_string(CStr(b, con + consts[i].value));
  for (auto& c : consts)
    if (c.fresh) c.value = put_string(c.text);
  const uint32_t new_con_end = (at + 15) & ~15u;
  if (con + new_con_end + trailer.size() > next) throw Fail{"the constants do not fit before the next package"};
  std::fill(b.begin() + con + old_end, b.begin() + con + grown_end, 0);
  for (size_t i = 0; i < consts.size(); ++i) {
    P32(b, con + items_off + i * 8, consts[i].type);
    P32(b, con + items_off + i * 8 + 4, consts[i].value);
  }
  P32(b, con + 0x18, uint32_t(consts.size()));
  const uint32_t grow = uint32_t(con + new_con_end - con_end);
  P32(b, pkg + 20, U32(b, pkg + 20) + grow);
  P32(b, pkg + 8, U32(b, pkg + 8) + grow);
  std::memcpy(&b[con + new_con_end], trailer.data(), trailer.size());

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
  const uint32_t imp_movie = put(bytes_of("b4Components/B4GameMenuOption"));
  const uint32_t imp_name = put(bytes_of("GameMenuOption"));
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
  if (!places.count("btn_volume_music") || !places.count("btn_volume_effects")) throw Fail{"volume rows missing"};
  const size_t music = places["btn_volume_music"], effects = places["btn_volume_effects"];
  const float y_music = F32(b, music + 36);
  const size_t ca = apt + U32(b, apt + U32(b, music + 60) + 4);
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
    P32(place, 4, U32(b, music + 4));
    uint32_t depth = 200 + uint32_t(n) * 2;
    while (std::find(depths.begin(), depths.end(), depth) != depths.end()) ++depth;
    depths.push_back(depth);
    P32(place, 8, depth);
    P32(place, 12, new_char);
    PF(place, 16, 1.0f);
    PF(place, 28, 1.0f);
    PF(place, 32, kRowX);
    PF(place, 36, y_music + kRowGap * float(n + 1));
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
  auto pos = std::find(order.begin(), order.end(), uint32_t(effects - apt));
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
}

bool ReadDeviceFile(rex::filesystem::HostPathDevice* device, const std::string& path, std::vector<uint8_t>* out) {
  rex::filesystem::Entry* entry = device->ResolvePath(path);
  if (!entry) return false;
  rex::filesystem::File* file = nullptr;
  if (XFAILED(entry->Open(rex::filesystem::FileAccess::kGenericRead, &file)) || !file) return false;
  out->assign(entry->size(), 0);
  size_t done = 0;
  while (done < out->size()) {
    size_t got = 0;
    const size_t want = std::min<size_t>(out->size() - done, 1u << 20);
    if (XFAILED(file->ReadSync(std::span<uint8_t>(out->data() + done, want), done, &got)) || !got) break;
    done += got;
  }
  file->Destroy();
  return done == out->size();
}

std::filesystem::path MakeFiles(rex::filesystem::HostPathDevice* device) {
  const auto exe = rex::filesystem::GetExecutableFolder();
  if (exe.empty() || !device) return {};
  const auto root = exe / "cache" / "menu_patch";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);  // our own copies only: made again each start from the player's files
  std::filesystem::create_directories(root / "fe", ec);
  std::vector<Row> rows;
  const bool jukebox = rex::filesystem::ModRunning("jukebox");
  if (jukebox) rows.push_back({"btn_jukebox", "JUKEBOX", kJukeboxOption});
  rows.push_back({"btn_mods", "MODS", kModsOption});
  int made = 0;
  for (const char* bundle : {"InGameSP.bin", "InGameCR.bin", "InGameGP.bin", "InGameM2.bin", "InGameMP.bin"}) {
    std::vector<uint8_t> data;
    if (!ReadDeviceFile(device, std::string("fe\\") + bundle, &data) &&
        !ReadDeviceFile(device, std::string("fe/") + bundle, &data)) {
      REXLOG_WARN("[menu] fe/{} not read: its Pause > Options stays the game's", bundle);
      continue;
    }
    try {
      PatchPauseOptions(data, rows);
    } catch (const Fail& f) {
      REXLOG_WARN("[menu] fe/{}: {}; its Pause > Options stays the game's", bundle, f.why);
      continue;
    }
    std::ofstream o(root / "fe" / bundle, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    if (!o) {
      REXLOG_WARN("[menu] cache/menu_patch/fe/{} not written", bundle);
      continue;
    }
    ++made;
  }
  REXLOG_INFO("[menu] Pause > Options: {}MODS rows added to {} bundle(s)", jukebox ? "JUKEBOX and " : "", made);
  return made ? root : std::filesystem::path();
}

}  // namespace

void Install() { rex::filesystem::SetGeneratedFiles(&MakeFiles); }

}  // namespace burnout::menu_patch

REX_EXTERN(__imp__sub_821EC580);  // the game's dispatch of a screen's option (r3: the screen manager, r4: the option)

// The game's option dispatch (MenuScreenManager.SelectedOption of every screen, sub_821D04F0 and sub_821ADF30 call
// it with the screen manager and the number): our rows' numbers open the port's pages, the rest go to the game.
REX_HOOK_RAW(sub_821EC580) {
  const uint32_t option = ctx.r4.u32;
  if (option == burnout::menu_patch::kJukeboxOption || option == burnout::menu_patch::kModsOption) {
    REXLOG_INFO("[menu] {} chosen in Pause > Options", option == burnout::menu_patch::kJukeboxOption ? "JUKEBOX" : "MODS");
    burnout::mod_pages::Open(option == burnout::menu_patch::kJukeboxOption ? burnout::mod_pages::Page::kJukebox
                                                                          : burnout::mod_pages::Page::kMods);
    return;
  }
  __imp__sub_821EC580(ctx, base);
}
