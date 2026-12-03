// burnout-nx (2026-11-30, release 0.4.0): the MODS page and the plugins' pages (burnout_mod_pages.h).
// 0.5.0: the JUKEBOX page's content comes from the Jukebox plugin (plugins/jukebox); what is drawn here for it is the
// same picture as 0.4.2's, from the plugin's description of it (BnxPage) instead of the built-in Jukebox.
//
// Drawn with ImGui's draw lists over the game's paused picture, in Burnout Revenge's own manner as far as plain
// shapes allow: a yellow-and-black hazard strip and a white italic title, yellow brush strips with ragged edges behind
// the chosen row, scratched yellow rules, yellow names (the chosen one white), the EA Trax card for the song playing.
// Not the game's own Apt screens: the port draws these (the game's frontend has no list of this kind to reuse).
//
// Controls (Switch): Up/Down choose, A change, Left/Right change a selector, ZL (the game's LT) the next PLAYBACK mode
// on the JUKEBOX page, B back (to the game's Options menu, its row still chosen). The game's input is held while a
// page is open, so the game stays in its pause menu; the game's menus are not drawn while a page is (0.4.1: the owner
// saw the Options rows, sliders, headings and prompts through 0.4.0's pages). The prompts and the LT beside PLAYBACK
// are the game's own button icons (its Buttons texture, burnout_menu_patch.cpp), plain drawn buttons without it.
#include "burnout_mod_pages.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/mod_rules.h>
#include <rex/filesystem/mods.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include "burnout_achievement_categories.h"
#include "burnout_menu_patch.h"
#include "game_menu.h"

REXCVAR_DEFINE_STRING(mod_pages_test_keys, "", "Burnout/Mods",
                      "Test runs only: keys pressed on an open JUKEBOX or MODS page, one every 0.8 s, from the page's "
                      "opening: U D L R A B, T for LT, Q and E for L and R (a scripted pad does not reach the pages). "
                      "Empty: the pad only");
REXCVAR_DEFINE_STRING(mod_pages_test_open, "", "Burnout/Mods",
                      "Test runs only: a page opened by itself 20 s after the start, with no menu: 'mods', or a "
                      "plugin's id ('jukebox'), or 'achievements'. Empty: pages open from the game's menus only");
REXCVAR_DEFINE_INT32(mod_pages_test_open_at, 20, "Burnout/Mods",
                     "Test runs only: the second mod_pages_test_open opens its page (20; later to have the front end "
                     "behind the page instead of the opening movies)");

#if BANJO_RENUT_RENDERER
namespace renut::gpu {
std::string OverlayDiag();  // overlay/overlay_drawer.cpp (base port 436)
}
#endif

namespace burnout::mod_pages {
namespace {

// The plugins' pages (one per plugin), and the one asked for.
struct PluginPage {
  std::string plugin;
  BnxPage page;
};
std::mutex g_pages_mutex;
std::vector<PluginPage> g_pages;
std::string g_request_plugin, g_request_label;  // (g_pages_mutex)

// What a plugin's page shows, copied from it a few times a second.
struct PluginRow {
  std::string text, tag, value;
  uint32_t flags = 0;
};
struct PluginView {
  std::string heading_text, heading_tag, heading_value, empty_text, note, shortcut_button, shortcut_action;
  int list = 0, footers = 0;
  std::vector<PluginRow> rows;  // the list's, then the fixed rows
  bool card_show = false;
  std::string card_heading, card_badge, card_corner, card_line[3];
  bool card_has[3] = {};
  // 0.5.1: the plate's art and the media area (BnxPagePlayer)
  uint32_t card_art = 0;
  bool player_show = false, player_paused = false, player_dim[3] = {};
  uint32_t elapsed_ms = 0, duration_ms = 0;
  double read_time = 0.0;  // when elapsed_ms was read (the time runs on between two readings)
  std::string player_state, player_button[3], player_action[3];
};

ImGuiKey ButtonKey(const std::string& name) {
  return name == "LT" ? ImGuiKey_GamepadL2 : name == "RT" ? ImGuiKey_GamepadR2 : name == "LB" ? ImGuiKey_GamepadL1
         : name == "RB" ? ImGuiKey_GamepadR1 : name == "X" ? ImGuiKey_GamepadFaceLeft : name == "Y" ? ImGuiKey_GamepadFaceUp
         : ImGuiKey_None;
}
std::string Clock(uint32_t ms) {
  const uint32_t s = ms / 1000;
  char text[24];
  std::snprintf(text, sizeof(text), "%u:%02u", s / 60, s % 60);
  return text;
}

std::atomic<int> g_request{0};   // a Page to open
std::atomic<int> g_request_from{0};        // a From (the ACHIEVEMENTS page)
std::atomic<bool> g_ach_changed{false};    // the achievement manager reported an unlock
std::atomic<bool> g_open{false};
std::atomic<bool> g_covering{false};  // a page is drawn (opening or open)
std::atomic<int> g_closed{0};

// Burnout Revenge's colours (the menus' yellow, its dark strip, white for the chosen line).
const ImU32 kYellow = IM_COL32(246, 186, 18, 255);
const ImU32 kYellowDim = IM_COL32(246, 186, 18, 150);
const ImU32 kBlack = IM_COL32(10, 10, 10, 235);
const ImU32 kWhite = IM_COL32(250, 250, 250, 255);
const ImU32 kGrey = IM_COL32(150, 150, 150, 255);
const ImU32 kCardInk = IM_COL32(25, 20, 10, 255);
constexpr float kShear = 0.21f;  // the menus' italic slant

char g_test_key = 0;  // this frame's key of mod_pages_test_keys
bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, bool repeat = true) {
  if (g_test_key) {
    const char want = a == ImGuiKey_GamepadDpadUp ? 'U' : a == ImGuiKey_GamepadDpadDown ? 'D' : a == ImGuiKey_GamepadDpadLeft ? 'L'
                      : a == ImGuiKey_GamepadDpadRight ? 'R' : a == ImGuiKey_GamepadFaceDown ? 'A' : a == ImGuiKey_GamepadFaceRight ? 'B'
                      : a == ImGuiKey_GamepadL2 ? 'T' : a == ImGuiKey_GamepadL1 ? 'Q' : a == ImGuiKey_GamepadR1 ? 'E'
                      : a == ImGuiKey_GamepadFaceLeft ? 'X' : a == ImGuiKey_GamepadFaceUp ? 'Y' : 0;
    if (want == g_test_key) return true;
  }
  return ImGui::IsKeyPressed(a, repeat) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, repeat));
}
bool AnyDown() {
  for (ImGuiKey k : {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,
                     ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown,
                     ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadStart, ImGuiKey_GamepadL2,
                     ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_Escape, ImGuiKey_Enter})
    if (ImGui::IsKeyDown(k)) return true;
  return false;
}

std::string Upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
  return s;
}

// A deterministic wobble for ragged edges.
float Wobble(float x, uint32_t seed) {
  uint32_t h = uint32_t(x * 7.0f) * 2654435761u ^ seed * 40503u;
  h ^= h >> 13;
  return float(h % 1000) / 1000.0f;
}

// Text slanted like the game's menus: drawn, then its vertices sheared about its baseline.
void ItalicText(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 col, const std::string& text,
                float max_w = 0.0f) {
  std::string t = text;
  if (max_w > 0.0f && font) {
    while (t.size() > 3 && font->CalcTextSizeA(size, FLT_MAX, 0.0f, t.c_str()).x > max_w) {
      t.resize(t.size() - 4);
      while (!t.empty() && (uint8_t(t.back()) & 0xC0) == 0x80) t.pop_back();  // not inside a UTF-8 character
      t += "...";
    }
  }
  const int first = dl->VtxBuffer.Size;
  dl->AddText(font, size, at, col, t.c_str());
  const float base = at.y + size;
  for (int i = first; i < dl->VtxBuffer.Size; ++i) {
    ImDrawVert& v = dl->VtxBuffer[i];
    v.pos.x += (base - v.pos.y) * kShear;
  }
}

float TextW(ImFont* font, float size, const std::string& t) {
  return font ? font->CalcTextSizeA(size, FLT_MAX, 0.0f, t.c_str()).x : float(t.size()) * size * 0.5f;
}

// A yellow brush strip with ragged top and bottom edges (the chosen row's band).
void BrushStrip(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, uint32_t seed) {
  const float step = 14.0f;
  std::vector<ImVec2> top, bottom;
  for (float x = a.x; x <= b.x + step; x += step) {
    const float xx = std::min(x, b.x);
    top.push_back(ImVec2(xx, a.y + Wobble(xx, seed) * 3.0f));
    bottom.push_back(ImVec2(xx, b.y - Wobble(xx, seed + 7) * 3.0f));
  }
  for (size_t i = 0; i + 1 < top.size(); ++i) {
    dl->AddQuadFilled(top[i], top[i + 1], bottom[i + 1], bottom[i], col);
  }
}

// A scratched yellow rule: a thin line with breaks.
void ScratchedRule(ImDrawList* dl, float x0, float x1, float y, uint32_t seed) {
  for (float x = x0; x < x1; x += 26.0f) {
    const float len = 18.0f + Wobble(x, seed) * 10.0f;
    dl->AddLine(ImVec2(x, y + Wobble(x, seed + 3) * 1.5f), ImVec2(std::min(x + len, x1), y), kYellow, 2.0f);
  }
}

// Hazard chevrons: slanted yellow bars on black.
void Chevrons(ImDrawList* dl, ImVec2 a, ImVec2 b) {
  dl->AddRectFilled(a, b, kBlack);
  const float h = b.y - a.y, w = h * 0.55f;
  for (float x = a.x; x < b.x; x += w * 2.0f) {
    const float x1 = std::min(x + w, b.x);
    dl->AddQuadFilled(ImVec2(x + h * 0.5f, a.y), ImVec2(x1 + h * 0.5f, a.y), ImVec2(x1, b.y), ImVec2(x, b.y), kYellow);
  }
}

// The game's button icon `name` (A, B, LT ...) with its top left at `at`, `h` high: its width, 0 when there is none.
ImTextureID g_icons = ImTextureID{};
float GameIcon(ImDrawList* dl, const char* name, ImVec2 at, float h) {
  const auto* atlas = burnout::menu_patch::Buttons();
  if (!atlas || !g_icons) return 0.0f;
  auto it = atlas->icons.find(name);
  if (it == atlas->icons.end()) return 0.0f;
  const auto& ic = it->second;
  const float w = h * ic.aspect;
  dl->AddImage(g_icons, at, ImVec2(at.x + w, at.y + h), ImVec2(ic.u0, ic.v0), ImVec2(ic.u1, ic.v1));
  return w;
}

// The room a prompt takes (Prompt below returns the same).
float PromptWidth(ImFont* font, float size, const char* button, const char* action) {
  const auto* atlas = burnout::menu_patch::Buttons();
  if (atlas && g_icons) {
    auto it = atlas->icons.find(button);
    if (it != atlas->icons.end()) return size * 1.5f * it->second.aspect + 14.0f + TextW(font, size, action) + 28.0f;
  }
  return 2.0f * size * 0.55f + 14.0f + TextW(font, size, action) + 28.0f;
}

// A button prompt as the game's: its icon (the game's own), then the action. Without the icons: a drawn round button
// with the letter. Returns the room it took.
float Prompt(ImDrawList* dl, ImFont* font, float size, ImVec2 at, const char* button, const char* action,
             ImU32 text_col = kWhite) {
  if (const float w = GameIcon(dl, button, ImVec2(at.x, at.y - size * 0.25f), size * 1.5f)) {
    ItalicText(dl, font, size, ImVec2(at.x + w + 8.0f, at.y), text_col, action);
    return w + 14.0f + TextW(font, size, action) + 28.0f;
  }
  const float r = size * 0.55f;
  const ImVec2 c(at.x + r, at.y + size * 0.55f);
  dl->AddCircleFilled(c, r, IM_COL32(40, 40, 40, 255));
  dl->AddCircle(c, r, kWhite, 0, 2.0f);
  const float bw = TextW(font, size * 0.8f, button);
  dl->AddText(font, size * 0.8f, ImVec2(c.x - bw * 0.5f, c.y - size * 0.42f), kWhite, button);
  ItalicText(dl, font, size, ImVec2(at.x + 2.0f * r + 8.0f, at.y), text_col, action);
  return 2.0f * r + 14.0f + TextW(font, size, action) + 28.0f;
}

// `text` in lines no wider than `max_w`, `max_lines` at most (the last takes what is left; ItalicText shortens it).
std::vector<std::string> WrapLines(ImFont* font, float size, const std::string& text, float max_w, size_t max_lines) {
  std::vector<std::string> lines;
  std::string line;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find(' ', at);
    if (end == std::string::npos) end = text.size();
    const std::string word = text.substr(at, end - at);
    at = end + 1;
    if (word.empty()) continue;
    const std::string tried = line.empty() ? word : line + " " + word;
    if (!line.empty() && lines.size() + 1 < max_lines && TextW(font, size, tried) > max_w) {
      lines.push_back(line);
      line = word;
    } else {
      line = tried;
    }
  }
  if (!line.empty()) lines.push_back(line);
  return lines;
}

// A small padlock (the locked rows' mark), `h` high with its top left at `at`.
void Padlock(ImDrawList* dl, ImVec2 at, float h, ImU32 col) {
  const float w = h * 0.8f, body = h * 0.55f;
  dl->PathArcTo(ImVec2(at.x + w * 0.5f, at.y + h - body), w * 0.3f, 3.14159265f, 2.0f * 3.14159265f);
  dl->PathStroke(col, 0, std::max(1.5f, h * 0.12f));
  dl->AddRectFilled(ImVec2(at.x, at.y + h - body), ImVec2(at.x + w, at.y + h), col, h * 0.08f);
}

// The first of `names` the game's button icons have, else the last (the letter drawn in place of an icon).
const char* IconName(std::initializer_list<const char*> names) {
  const auto* atlas = burnout::menu_patch::Buttons();
  const char* last = "";
  for (const char* n : names) {
    last = n;
    if (atlas && g_icons && atlas->icons.count(n)) return n;
  }
  return last;
}

}  // namespace

void Open(Page page, From from) {
  g_request_from.store(int(from));
  g_request.store(int(page));
}
void OpenAchievements(From from) {
  g_request_from.store(int(from));
  g_request.store(int(Page::kAchievements));
}
void OpenPlugin(const std::string& plugin_id, const std::string& menu_label, From from) {
  g_request_from.store(int(from));
  {
    std::lock_guard<std::mutex> lock(g_pages_mutex);
    g_request_plugin = plugin_id;
    g_request_label = menu_label;
  }
  g_request.store(int(Page::kPlugin));
}
bool RegisterPluginPage(const std::string& plugin_id, const BnxPage* page) {
  std::lock_guard<std::mutex> lock(g_pages_mutex);
  for (const auto& p : g_pages)
    if (p.plugin == plugin_id) return false;  // one page per plugin
  g_pages.push_back({plugin_id, *page});
  REXLOG_INFO("[pages] {}: page '{}' registered", plugin_id, page->title ? page->title : "");
  return true;
}
void DropPluginPages(const std::string& plugin_id) {
  std::lock_guard<std::mutex> lock(g_pages_mutex);
  std::erase_if(g_pages, [&](const PluginPage& p) { return p.plugin == plugin_id; });
}
bool IsOpen() { return g_open.load() || g_request.load() != 0; }
bool Covering() { return g_covering.load(); }
Page TakeClosed() { return Page(g_closed.exchange(0)); }

struct ModPagesDialog::State {
  enum class Phase { kClosed, kOpening, kOpen, kClosing } phase = Phase::kClosed;
  int draws_since_open = 0;
  Page page = Page::kNone;
  int row = 0;          // the chosen row
  int scroll = 0;       // the first list row shown
  double opened = 0.0;  // when (mod_pages_test_keys)
  size_t test_key = 0;
  // A plugin's page
  std::string plugin;  // its id
  std::string title;   // "[JUKEBOX]"
  PluginView view;
  double view_time = -10.0;
  bool announce_open = false;
  bool test_opened = false;
  // Mods
  std::vector<rex::filesystem::ModInfo> mods;
  std::string message;  // a dependency conflict, a save failure
  double message_time = -10.0;
  // Achievements: the manager's list, sorted by id and split by burnout_achievement_categories.h. Read when the page
  // opens and when the manager reports an unlock; never per frame.
  struct AchRow {
    rex::system::AchievementInfo info;
    bool unlocked = false;
  };
  std::vector<AchRow> ach_rows[2];  // REGULAR, ONLINE ONLY
  int ach_tab = 0, ach_row[2] = {}, ach_scroll[2] = {};
  int ach_count = 0, ach_unlocked = 0, ach_g = 0, ach_g_earned = 0;
  bool ach_loaded = false, ach_stale = true, ach_listening = false;
  From from = From::kPause;
  // The game's button icons as a texture (made at the first page that needs them).
  std::unique_ptr<rex::ui::ImmediateTexture> icons;
  bool icons_tried = false;
  // 0.5.1: the game's EA TRAX plate as a texture (made at the first page that asks for it).
  std::unique_ptr<rex::ui::ImmediateTexture> plate;
  bool plate_tried = false;
  std::unique_ptr<rex::ui::AchievementIconCache> ach_icons;  // the achievements' own pictures (made once, kept)
};

ModPagesDialog::ModPagesDialog(rex::ui::ImGuiDrawer* drawer,
                               std::function<rex::ui::ImmediateDrawer*()> immediate_drawer,
                               std::function<rex::Runtime*()> runtime)
    : ImGuiDialog(drawer),
      s_(std::make_unique<State>()),
      immediate_drawer_(std::move(immediate_drawer)),
      runtime_(std::move(runtime)) {}
ModPagesDialog::~ModPagesDialog() = default;

bool ModPagesDialog::WantsFrame() const {
  if (s_->phase != State::Phase::kClosed || g_request.load() != 0) return true;
  return !s_->test_opened && !REXCVAR_GET(mod_pages_test_open).empty();  // (test runs: until the page was opened)
}

void ModPagesDialog::OnDraw(ImGuiIO& io) {
  State& s = *s_;
  if (!s.test_opened && ImGui::GetTime() > double(REXCVAR_GET(mod_pages_test_open_at))) {  // mod_pages_test_open
    s.test_opened = true;
    const std::string test = REXCVAR_GET(mod_pages_test_open);
    if (test == "mods") Open(Page::kMods, From::kDriverDetails);
    else if (test == "achievements") OpenAchievements(From::kDriverDetails);
    else if (!test.empty()) OpenPlugin(test, test, From::kDriverDetails);
  }
  if (const int want = g_request.exchange(0)) {
    s.page = Page(want);
    if (s.page == Page::kPlugin) {
      std::lock_guard<std::mutex> lock(g_pages_mutex);
      s.plugin = g_request_plugin;
      s.title = "[" + Upper(g_request_label) + "]";
      for (const auto& p : g_pages)
        if (p.plugin == s.plugin && p.page.title) s.title = p.page.title;
      s.view = {};
      s.announce_open = true;
    }
    s.phase = State::Phase::kOpening;
    s.row = 0;
    s.scroll = 0;
    s.message.clear();
    s.view_time = -10.0;
    s.opened = ImGui::GetTime();
    s.draws_since_open = 0;
    s.test_key = 0;
    if (s.page == Page::kMods) s.mods = rex::filesystem::ListMods();
    s.from = From(g_request_from.load());
    if (s.page == Page::kAchievements) {
      s.ach_tab = 0;
      s.ach_row[0] = s.ach_row[1] = s.ach_scroll[0] = s.ach_scroll[1] = 0;
      s.ach_stale = true;  // the profile's state as it is now
    }
    rex::ui::SetGameInputBlocked(true);
    g_open = true;
    REXLOG_INFO("[pages] {} opened", s.page == Page::kPlugin ? s.title
                                     : s.page == Page::kAchievements ? std::string("ACHIEVEMENTS") : std::string("MODS"));
  }
  g_covering.store(s.phase == State::Phase::kOpening || s.phase == State::Phase::kOpen);
  if (s.phase == State::Phase::kClosed) return;
  if (s.phase == State::Phase::kClosing) {
    if (!AnyDown()) {  // the game gets its pad back once every button is up (the B that closed the page too)
      rex::ui::SetGameInputBlocked(false);
      s.phase = State::Phase::kClosed;
      g_closed = int(s.page);
      g_open = false;
    }
    return;
  }
  if (s.phase == State::Phase::kOpening && !AnyDown()) s.phase = State::Phase::kOpen;
  if (!s.icons_tried) {
    s.icons_tried = true;
    const auto* atlas = burnout::menu_patch::Buttons();
    rex::ui::ImmediateDrawer* idraw = immediate_drawer_ ? immediate_drawer_() : nullptr;
    if (atlas && idraw)
      s.icons = idraw->CreateTexture(atlas->width, atlas->height, rex::ui::ImmediateTextureFilter::kLinear, false,
                                     atlas->rgba.data());
    std::string names;
    if (atlas)
      for (const auto& [name, icon] : atlas->icons) names += " " + name;
    REXLOG_INFO("[pages] the game's button icons {} ({})", s.icons ? "in use" : "not available: drawn prompts", names);
  }
  g_icons = s.icons ? reinterpret_cast<ImTextureID>(s.icons.get()) : ImTextureID{};
  g_test_key = 0;
  {
    const std::string keys = REXCVAR_GET(mod_pages_test_keys);
    if (s.test_key < keys.size() && ImGui::GetTime() - s.opened > 0.8 * double(s.test_key + 1)) {
      g_test_key = keys[s.test_key++];
      REXLOG_INFO("[pages] test key {}", g_test_key);
    }
  }

  float size = 0.0f;
  ImFont* font = blur::GameMenuFont(io, &size);
  if (!font) {
    font = ImGui::GetFont();
    size = std::max(18.0f, io.DisplaySize.y / 720.0f * 26.0f);
  }
  const float W = io.DisplaySize.x, H = io.DisplaySize.y, u = H / 720.0f;
  const float big = size * 1.55f, mid = size * 1.05f, small_sz = size * 0.8f;

#if BANJO_RENUT_RENDERER
  // Whether the presents draw the page (the base's port 436 counters), on the first and the 120th frame of an opening.
  if (const int n = ++s.draws_since_open; n == 1 || n == 120)
    REXLOG_INFO("[pages] frame {} of this opening, {:.0f} x {:.0f}; overlay: {}", n, io.DisplaySize.x, io.DisplaySize.y,
                renut::gpu::OverlayDiag());
#endif

  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::Begin("##burnout_mod_pages", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs |
                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 150));  // the game's picture, dimmed

  // ---- The title: the hazard strip, PAUSED, [JUKEBOX] / [MODS] ----
  const float title_y = 60.0f * u;
  Chevrons(dl, ImVec2(0, title_y + 6 * u), ImVec2(190 * u, title_y + 34 * u));
  const bool ach_page = s.page == Page::kAchievements;
  ItalicText(dl, font, big, ImVec2(205 * u, title_y), kWhite,
             s.from == From::kPause ? "PAUSED" : s.from == From::kDriverDetails ? "DRIVER DETAILS" : "BURNOUT REVENGE");
  ItalicText(dl, font, mid, ImVec2(215 * u, title_y + big + 2 * u), kYellow,
             s.page == Page::kPlugin ? s.title : ach_page ? std::string("[ACHIEVEMENTS]") : std::string("[MODS]"));
  dl->AddLine(ImVec2(205 * u, title_y + big + mid + 10 * u), ImVec2(W * 0.55f, title_y + big + mid + 4 * u),
              kBlack, 5.0f * u);

  // The pad is the page's while it is open, unless the game menu (A+B+X+Y+L+R) is up over it.
  const bool open = s.phase == State::Phase::kOpen && !blur::GameMenuShown();
  const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  const ImGuiKey back = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
  const double now = ImGui::GetTime();
  const float x0 = 170 * u, x1 = W - 170 * u, list_top = title_y + big + mid + 30 * u;
  const float row_h = mid * 1.45f;

  if (s.page == Page::kPlugin) {
    // ---- A plugin's page ----
    BnxPage page{};
    bool have = false;
    {
      std::lock_guard<std::mutex> lock(g_pages_mutex);
      for (const auto& p : g_pages)
        if (p.plugin == s.plugin) {
          page = p.page;
          have = true;
        }
    }
    if (!have) {
      // The row is in the menu (its mod is on) but the plugin is not running: say why, B goes back.
      if (open && (Pressed(back, ImGuiKey_Escape, false) || Pressed(confirm, ImGuiKey_Enter, false))) s.phase = State::Phase::kClosing;
      std::string why = "This mod's plugin is not running.";
      for (const auto& m : rex::filesystem::ListMods())
        if (m.id == s.plugin && !m.problem.empty()) why = m.problem;
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_top), kYellow, "NOT LOADED AT THIS START");
      ScratchedRule(dl, x0, x1, list_top + mid + 8 * u, 11);
      ItalicText(dl, font, small_sz, ImVec2(x0 + 20 * u, list_top + mid + 22 * u), kWhite, why, x1 - x0 - 40 * u);
      ItalicText(dl, font, small_sz, ImVec2(x0 + 20 * u, list_top + mid + 22 * u + small_sz * 1.5f), kGrey,
                 "See Pause > Options > MODS and the mod's README.", x1 - x0 - 40 * u);
    } else {
      if (s.announce_open) {
        s.announce_open = false;
        page.event(page.user, BNX_PAGE_OPENED, 0);
      }
      if (now - s.view_time > 0.25) {  // what the plugin shows, four times a second and after every press
        BnxPageView view{};
        page.view(page.user, &view);
        PluginView& v = s.view;
        const auto text = [](const char* t) { return t ? std::string(t, strnlen(t, 400)) : std::string(); };
        v.heading_text = text(view.heading_text);
        v.heading_tag = text(view.heading_tag);
        v.heading_value = text(view.heading_value);
        v.empty_text = text(view.empty_text);
        v.note = text(view.note);
        v.shortcut_button = text(view.shortcut_button);
        v.shortcut_action = text(view.shortcut_action);
        v.card_show = view.card.show != 0;
        v.card_heading = text(view.card.heading);
        v.card_badge = text(view.card.badge);
        v.card_corner = text(view.card.corner);
        for (int k = 0; k < 3; ++k) {
          v.card_has[k] = view.card.line[k] != nullptr;
          v.card_line[k] = text(view.card.line[k]);
        }
        v.card_art = view.card_art;
        v.player_show = view.player.show != 0;
        v.player_paused = view.player.paused != 0;
        v.elapsed_ms = view.player.elapsed_ms;
        v.duration_ms = view.player.duration_ms;
        v.read_time = now;
        v.player_state = text(view.player.state);
        for (int k = 0; k < 3; ++k) {
          v.player_button[k] = text(view.player.button[k]);
          v.player_action[k] = text(view.player.action[k]);
          v.player_dim[k] = view.player.dim[k] != 0;
        }
        v.list = int(std::min<uint32_t>(view.rows, 4096));
        v.footers = int(std::min<uint32_t>(view.footers, 6));
        v.rows.assign(size_t(v.list + v.footers), {});
        for (int i = 0; i < v.list + v.footers; ++i) {
          BnxPageRow row{};
          page.row(page.user, uint32_t(i), &row);
          v.rows[size_t(i)] = {text(row.text), text(row.tag), text(row.value), row.flags};
        }
        s.view_time = now;
      }
      const PluginView& v = s.view;
      const int songs = v.list, rows = v.list + v.footers;
      if (open) {
        const ImGuiKey shortcut = ButtonKey(v.shortcut_button);
        int media = -1;  // 0.5.1: a button of the media area, from any row, once per press
        if (v.player_show)
          for (int k = 0; k < 3 && media < 0; ++k)
            if (const ImGuiKey key = ButtonKey(v.player_button[k]); key != ImGuiKey_None && Pressed(key, ImGuiKey_None, false))
              media = k;
        if (Pressed(back, ImGuiKey_Escape, false)) {
          s.phase = State::Phase::kClosing;
          page.event(page.user, BNX_PAGE_CLOSED, 0);
        } else if (media >= 0) {
          page.event(page.user, BNX_PAGE_BUTTON, uint32_t(media));
          s.view_time = -10.0;  // read again next frame
          REXLOG_INFO("[pages] {}: media button {} ({})", s.plugin, media, v.player_action[media]);
        } else if (rows) {
          if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow)) s.row = (s.row + rows - 1) % rows;
          if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow)) s.row = (s.row + 1) % rows;
          s.row = std::clamp(s.row, 0, rows - 1);
          const bool a = Pressed(confirm, ImGuiKey_Enter, false);
          const int lr = Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow) ? 1
                         : Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow) ? -1 : 0;
          uint32_t event = 0;
          // The shortcut (LT is ZL on the Switch) from any row, once per press (no repeat while held).
          if (shortcut != ImGuiKey_None && Pressed(shortcut, ImGuiKey_None, false)) event = BNX_PAGE_SHORTCUT;
          else if (a) event = BNX_PAGE_ACTIVATE;
          else if (lr) event = lr > 0 ? BNX_PAGE_RIGHT : BNX_PAGE_LEFT;
          if (event) {
            page.event(page.user, event, uint32_t(s.row));
            s.view_time = -10.0;  // read again next frame
            REXLOG_INFO("[pages] {}: event {} on row {}", s.plugin, event, s.row);
          }
        }
      }
      // The header line.
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_top), kYellow, v.heading_text);
      ItalicText(dl, font, mid, ImVec2(x1 - 330 * u, list_top), kYellow, v.heading_tag);
      ItalicText(dl, font, mid, ImVec2(x1 - 200 * u, list_top), kYellow, v.heading_value);
      ScratchedRule(dl, x0, x1, list_top + mid + 8 * u, 11);
      // The list: as many whole rows as fit above the fixed rows.
      const float list_y = list_top + mid + 16 * u;
      const int visible = std::max(3, int((H * 0.62f - list_y) / row_h));
      const int chosen_song = std::min(s.row, songs - 1);
      if (chosen_song >= 0) {
        if (chosen_song < s.scroll) s.scroll = chosen_song;
        if (chosen_song >= s.scroll + visible) s.scroll = chosen_song - visible + 1;
      }
      s.scroll = std::clamp(s.scroll, 0, std::max(0, songs - visible));
      if (!songs) ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_y + 6 * u), kGrey, v.empty_text);
      for (int i = s.scroll; i < std::min(songs, s.scroll + visible); ++i) {
        const PluginRow& t = v.rows[size_t(i)];
        const float y = list_y + float(i - s.scroll) * row_h;
        const bool chosen = i == s.row;
        if (chosen) BrushStrip(dl, ImVec2(x0, y - 4 * u), ImVec2(x1, y + row_h - 6 * u), kBlack, uint32_t(i));
        if (chosen) ScratchedRule(dl, x0, x1, y + row_h - 5 * u, uint32_t(i) + 5);
        const bool dim = (t.flags & BNX_ROW_DIM) != 0;
        const ImU32 col = dim ? kGrey : chosen ? kWhite : kYellow;
        const std::string name = (t.flags & BNX_ROW_MARK) ? "> " + t.text : t.text;
        // The name ends well before the middle column (its slant leans right by up to a fifth of its height).
        ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, y), col, name, x1 - x0 - 380 * u - mid * kShear);
        ItalicText(dl, font, small_sz, ImVec2(x1 - 330 * u, y + (mid - small_sz) * 0.6f), kGrey, t.tag);
        ItalicText(dl, font, mid, ImVec2(x1 - 200 * u, y), chosen ? kWhite : kYellow, t.value);
      }
      if (songs > visible) {  // a scroll bar at the right
        const float bar_y0 = list_y, bar_y1 = list_y + float(visible) * row_h;
        dl->AddRectFilled(ImVec2(x1 + 12 * u, bar_y0), ImVec2(x1 + 18 * u, bar_y1), IM_COL32(0, 0, 0, 160));
        const float t0 = float(s.scroll) / float(songs), t1 = float(s.scroll + visible) / float(songs);
        dl->AddRectFilled(ImVec2(x1 + 12 * u, bar_y0 + (bar_y1 - bar_y0) * t0),
                          ImVec2(x1 + 18 * u, bar_y0 + (bar_y1 - bar_y0) * t1), kYellow);
      }
      // The fixed rows under the list (PLAYBACK and RESCAN on the Jukebox's page).
      const float pb_y = list_y + float(visible) * row_h + 14 * u;
      bool shortcut_drawn = false;
      for (int f = 0; f < v.footers; ++f) {
        const int r = songs + f;
        const PluginRow& t = v.rows[size_t(r)];
        const float y = pb_y + float(f) * row_h;
        const bool chosen = s.row == r;
        if (chosen) BrushStrip(dl, ImVec2(W * 0.28f, y - 4 * u), ImVec2(W * 0.72f, y + row_h - 6 * u), kBlack, 99u + uint32_t(r));
        ScratchedRule(dl, W * 0.28f, W * 0.72f, y + row_h - 5 * u, 50u + uint32_t(r));
        const float w = TextW(font, mid, t.text);
        ItalicText(dl, font, mid, ImVec2(W * 0.5f - w * 0.5f, y), (t.flags & BNX_ROW_DIM) ? kGrey : chosen ? kWhite : kYellow, t.text);
        if (t.flags & BNX_ROW_SELECTOR) {
          if (!shortcut_drawn && !v.shortcut_button.empty()) {
            // The game's own icon of the shortcut beside the first selector (LT: ZL on the Switch).
            shortcut_drawn = true;
            const float ih = mid * 1.35f;
            const float iw = burnout::menu_patch::Buttons() && g_icons ? ih * 1.45f : 0.0f;
            if (!GameIcon(dl, v.shortcut_button.c_str(), ImVec2(W * 0.5f - w * 0.5f - iw - 14 * u, y - mid * 0.2f), ih))
              ItalicText(dl, font, small_sz, ImVec2(W * 0.5f - w * 0.5f - 60 * u, y + (mid - small_sz) * 0.5f), kGrey,
                         v.shortcut_button == "LT" ? "ZL" : v.shortcut_button == "RT" ? "ZR" : v.shortcut_button);
          }
          ItalicText(dl, font, mid, ImVec2(W * 0.31f, y), kYellow, "<");
          ItalicText(dl, font, mid, ImVec2(W * 0.68f, y), kYellow, ">");
        }
      }
      const float note_y = pb_y + float(v.footers) * row_h + 4 * u;
      ItalicText(dl, font, small_sz, ImVec2(x0, note_y), kWhite, v.note, W - 2.0f * x0);

      // The plate at the bottom left (the EA Trax box's three lines on the Jukebox's page: artist, song, album).
      // 0.5.1: with the game's own plate where the plugin asks for it and the player's files give it.
      if (v.card_show && v.card_art == BNX_CARD_ART_TRAX && !s.plate_tried) {
        s.plate_tried = true;
        const auto* art = burnout::menu_patch::TraxPlate();
        rex::ui::ImmediateDrawer* idraw = immediate_drawer_ ? immediate_drawer_() : nullptr;
        if (art && idraw)
          s.plate = idraw->CreateTexture(art->width, art->height, rex::ui::ImmediateTextureFilter::kLinear, false,
                                         art->rgba.data());
        REXLOG_INFO("[pages] the game's EA TRAX plate {}", s.plate ? "in use" : "not available: the drawn plate");
      }
      const float card_x = 60 * u, card_y = H - 175 * u, card_w = 430 * u, card_h = 105 * u;
      if (v.card_show && v.card_art == BNX_CARD_ART_TRAX && s.plate) {
        // The texture (256 x 128): the EA disc at x 2 to 104; the plate's black round end at 110 to 174, its gold
        // band (stretched to the plate's length) at 176 to 202, and its end with the TRAX tab at 202 to 240.
        const ImTextureID tex = reinterpret_cast<ImTextureID>(s.plate.get());
        const float k = card_h / 128.0f;  // the texture's scale on the screen
        const float left_w = 64 * k, right_w = 38 * k;
        const float px0 = card_x, px1 = card_x + card_w;
        ItalicText(dl, font, small_sz, ImVec2(card_x + 70 * u, card_y - small_sz - 6 * u), kWhite, v.card_heading);
        dl->AddImage(tex, ImVec2(px0, card_y), ImVec2(px0 + left_w, card_y + card_h), ImVec2(110 / 256.0f, 0), ImVec2(174 / 256.0f, 1));
        dl->AddImage(tex, ImVec2(px0 + left_w, card_y), ImVec2(px1 - right_w, card_y + card_h), ImVec2(178 / 256.0f, 0), ImVec2(200 / 256.0f, 1));
        dl->AddImage(tex, ImVec2(px1 - right_w, card_y), ImVec2(px1, card_y + card_h), ImVec2(202 / 256.0f, 0), ImVec2(240 / 256.0f, 1));
        // The disc over the plate's round end: the game's EA disc for the game's songs, a plain one with the
        // plugin's letters for the others (a custom song is not an EA TRAX song).
        const float disc_d = card_h * 0.86f;
        const ImVec2 disc_at(px0 + 6 * k, card_y + (card_h - disc_d) * 0.5f);
        if (v.card_badge == "EA" || v.card_badge.empty()) {
          dl->AddImage(tex, disc_at, ImVec2(disc_at.x + disc_d, disc_at.y + disc_d), ImVec2(2 / 256.0f, 13 / 128.0f), ImVec2(104 / 256.0f, 115 / 128.0f));
        } else {
          const ImVec2 c(disc_at.x + disc_d * 0.5f, disc_at.y + disc_d * 0.5f);
          dl->AddCircleFilled(c, disc_d * 0.5f, IM_COL32(222, 176, 60, 255));
          dl->AddCircle(c, disc_d * 0.5f, kBlack, 0, 3.0f * u);
          const float ew = TextW(font, mid, v.card_badge);
          ItalicText(dl, font, mid, ImVec2(c.x - ew * 0.5f, c.y - mid * 0.55f), kCardInk, v.card_badge);
        }
        const float tx = px0 + disc_d + 22 * k, tw = px1 - right_w - 10 * k - tx;
        if (v.card_has[1] || v.card_has[2]) {
          for (int n = 0; n < 3; ++n)
            ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 12 * u + small_sz * 1.2f * float(n)), kCardInk, v.card_line[n], tw);
        } else {  // one line: a message
          ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 34 * u), kCardInk, v.card_line[0], tw);
        }
        if (!v.card_corner.empty())
          ItalicText(dl, font, small_sz * 0.8f, ImVec2(px1 - right_w - 90 * u, card_y + card_h - small_sz - 4 * u), kCardInk, v.card_corner);
      } else if (v.card_show) {
        ItalicText(dl, font, small_sz, ImVec2(card_x + 70 * u, card_y - small_sz - 6 * u), kWhite, v.card_heading);
        dl->AddRectFilled(ImVec2(card_x, card_y), ImVec2(card_x + card_w, card_y + card_h), IM_COL32(222, 196, 90, 245));
        for (int k = 0; k < 40; ++k) {  // the plate's scuffs
          const float sx = card_x + Wobble(float(k), 3) * card_w, sy = card_y + Wobble(float(k), 9) * card_h;
          dl->AddLine(ImVec2(sx, sy), ImVec2(sx + 12 * u, sy + 2 * u), IM_COL32(150, 120, 40, 120), 1.0f);
        }
        dl->AddRect(ImVec2(card_x, card_y), ImVec2(card_x + card_w, card_y + card_h), kBlack, 0.0f, 0, 4.0f * u);
        const ImVec2 disc(card_x + 50 * u, card_y + card_h * 0.5f);
        dl->AddCircleFilled(disc, 42 * u, IM_COL32(60, 60, 60, 255));
        dl->AddCircle(disc, 42 * u, IM_COL32(200, 200, 200, 255), 0, 4.0f * u);
        dl->AddCircleFilled(disc, 30 * u, IM_COL32(222, 196, 90, 255));
        const float ew = TextW(font, mid, v.card_badge);
        ItalicText(dl, font, mid, ImVec2(disc.x - ew * 0.5f, disc.y - mid * 0.55f), kCardInk, v.card_badge);
        const float tx = card_x + 105 * u, tw = card_w - 125 * u;
        if (v.card_has[1] || v.card_has[2]) {
          for (int k = 0; k < 3; ++k)
            ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 10 * u + small_sz * 1.2f * float(k)), kCardInk, v.card_line[k], tw);
        } else {  // one line: a message
          ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 30 * u), kCardInk, v.card_line[0], tw);
        }
        if (!v.card_corner.empty())
          ItalicText(dl, font, small_sz * 0.8f, ImVec2(card_x + card_w - 90 * u, card_y + card_h - small_sz), kCardInk, v.card_corner);
        // The tab at the plate's right edge.
        dl->AddRectFilled(ImVec2(card_x + card_w, card_y + 8 * u), ImVec2(card_x + card_w + 22 * u, card_y + card_h - 8 * u),
                          kBlack);
      }
      // 0.5.1: the media area, right of the plate: the state, the song's time (a bar only when its length is known)
      // and the buttons. Only what the plugin was given is shown; nothing here is guessed.
      if (v.player_show) {
        const float mx0 = card_x + card_w + 50 * u, mx1 = W - 60 * u;
        ItalicText(dl, font, small_sz, ImVec2(mx0, card_y - small_sz - 6 * u), kWhite, v.player_state);
        // The time runs on between two readings of the plugin (four a second) while the song plays.
        uint32_t elapsed = v.elapsed_ms;
        if (!v.player_paused && v.elapsed_ms > 0) elapsed += uint32_t(std::clamp(now - v.read_time, 0.0, 1.0) * 1000.0);
        if (v.duration_ms) elapsed = std::min(elapsed, v.duration_ms);
        const float by = card_y + 14 * u, bh = 14 * u;
        // The play mark, or the pause mark.
        if (v.player_paused) {
          dl->AddRectFilled(ImVec2(mx0, by - 3 * u), ImVec2(mx0 + 6 * u, by + bh + 3 * u), kYellow);
          dl->AddRectFilled(ImVec2(mx0 + 11 * u, by - 3 * u), ImVec2(mx0 + 17 * u, by + bh + 3 * u), kYellow);
        } else {
          dl->AddTriangleFilled(ImVec2(mx0, by - 3 * u), ImVec2(mx0, by + bh + 3 * u), ImVec2(mx0 + 17 * u, by + bh * 0.5f), kYellow);
        }
        const std::string time = v.duration_ms ? Clock(elapsed) + " / " + Clock(v.duration_ms) : Clock(elapsed);
        const float time_w = TextW(font, small_sz, v.duration_ms ? "00:00 / 00:00" : "00:00") + 8 * u;
        const float bx0 = mx0 + 32 * u, bx1 = std::max(bx0 + 40 * u, mx1 - time_w - 14 * u);
        if (v.duration_ms) {
          dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx1, by + bh), IM_COL32(0, 0, 0, 200));
          dl->AddRect(ImVec2(bx0, by), ImVec2(bx1, by + bh), kYellow, 0.0f, 0, 2.0f * u);
          const float t = float(elapsed) / float(v.duration_ms);
          dl->AddRectFilled(ImVec2(bx0 + 3 * u, by + 3 * u), ImVec2(bx0 + 3 * u + (bx1 - bx0 - 6 * u) * t, by + bh - 3 * u), kYellow);
          ItalicText(dl, font, small_sz, ImVec2(bx1 + 14 * u, by + bh * 0.5f - small_sz * 0.55f), kWhite, time);
        } else {
          ItalicText(dl, font, small_sz, ImVec2(bx0, by + bh * 0.5f - small_sz * 0.55f), kWhite, time);
        }
        float bx = mx0;
        const float bsz = small_sz * 1.05f;
        for (int n = 0; n < 3; ++n)
          if (!v.player_button[n].empty())
            bx += Prompt(dl, font, bsz, ImVec2(bx, card_y + card_h - bsz * 1.5f), v.player_button[n].c_str(),
                         v.player_action[n].c_str(), v.player_dim[n] ? kGrey : kWhite);
      }
    }
  } else if (s.page == Page::kAchievements) {
    // ---- ACHIEVEMENTS: the game's own list on two tabs ----
    rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
    rex::system::AchievementManager* manager =
        runtime && runtime->kernel_state() ? &runtime->kernel_state()->achievements() : nullptr;
    if (manager && !s.ach_listening) {
      // Told of every unlock from now on (never unregistered: the flag is the program's, and the manager outlives
      // nothing that reads it).
      s.ach_listening = true;
      manager->RegisterUnlockCallback([](const rex::system::AchievementEvent&) { g_ach_changed.store(true); });
    }
    if (g_ach_changed.exchange(false)) s.ach_stale = true;
    if (s.ach_stale) {
      s.ach_stale = false;
      s.ach_rows[0].clear();
      s.ach_rows[1].clear();
      s.ach_count = s.ach_unlocked = s.ach_g = s.ach_g_earned = 0;
      s.ach_loaded = manager != nullptr;
      if (manager) {
        auto list = manager->ListAchievements();
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        std::string unknown;
        for (auto& a : list) {
          State::AchRow r;
          r.unlocked = manager->IsUnlocked(a.id);
          const int cat = burnout::achievements::CategoryOf(a.id);
          if (cat < 0) unknown += " " + std::to_string(a.id);
          ++s.ach_count;  // each achievement once, whatever its tab
          s.ach_g += int(a.gamerscore);
          if (r.unlocked) {
            ++s.ach_unlocked;
            s.ach_g_earned += int(a.gamerscore);
          }
          r.info = std::move(a);
          s.ach_rows[cat == burnout::achievements::kOnlineOnly ? 1 : 0].push_back(std::move(r));
        }
        REXLOG_INFO("[pages] achievements: {} ({} G), {} unlocked ({} G); REGULAR {}, ONLINE ONLY {}{}", s.ach_count,
                    s.ach_g, s.ach_unlocked, s.ach_g_earned, s.ach_rows[0].size(), s.ach_rows[1].size(),
                    unknown.empty() ? std::string() : "; ids not in the category table, shown as REGULAR:" + unknown);
      }
    }
    if (!s.ach_icons && manager) {
      rex::ui::ImmediateDrawer* idraw = immediate_drawer_ ? immediate_drawer_() : nullptr;
      if (idraw && runtime) s.ach_icons = std::make_unique<rex::ui::AchievementIconCache>(idraw, runtime);
    }
    if (open) {
      if (Pressed(back, ImGuiKey_Escape, false)) {
        s.phase = State::Phase::kClosing;
      } else {
        // Two tabs: L and R both go to the other one.
        if (Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, false) || Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, false)) {
          s.ach_tab ^= 1;
          REXLOG_INFO("[pages] achievements: tab {}", s.ach_tab ? "ONLINE ONLY" : "REGULAR");
        }
        const int rows = int(s.ach_rows[s.ach_tab].size());
        int& row = s.ach_row[s.ach_tab];
        // No wrap at the ends: holding a direction stops at the first and the last row.
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp)) --row;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown)) ++row;
        row = std::clamp(row, 0, std::max(0, rows - 1));
      }
    }
    const int tab = s.ach_tab;
    const auto& list = s.ach_rows[tab];
    const int rows = int(list.size());
    int& row = s.ach_row[tab];
    int& scroll = s.ach_scroll[tab];

    // The whole game's progress, top right: the same on both tabs.
    {
      char line[96];
      std::snprintf(line, sizeof(line), "%d / %d UNLOCKED   |   %dG / %dG", s.ach_unlocked, s.ach_count, s.ach_g_earned, s.ach_g);
      const float lw = TextW(font, small_sz, line);
      ItalicText(dl, font, small_sz, ImVec2(x1 - lw - small_sz * kShear, title_y + 10 * u), kYellow, line);
      const float bx0 = std::max(W * 0.57f, x1 - 440 * u), by = title_y + 10 * u + small_sz + 10 * u, bh = 10 * u;
      dl->AddRectFilled(ImVec2(bx0, by), ImVec2(x1, by + bh), kBlack);
      const float frac = s.ach_count ? float(s.ach_unlocked) / float(s.ach_count) : 0.0f;
      if (frac > 0.0f) dl->AddRectFilled(ImVec2(bx0, by), ImVec2(bx0 + (x1 - bx0) * frac, by + bh), kYellow);
      dl->AddRect(ImVec2(bx0, by), ImVec2(x1, by + bh), kYellowDim, 0.0f, 0, 1.5f * u);
    }

    // The tabs, L and R at their ends, and what the chosen one holds.
    {
      const char* l_name = IconName({"LB", "L1", "L"});
      const char* r_name = IconName({"RB", "R1", "R"});
      float tx = x0 + 14 * u;
      const float ih = mid * 1.3f;
      float w = GameIcon(dl, l_name, ImVec2(tx, list_top - mid * 0.12f), ih);
      if (w == 0.0f) {
        ItalicText(dl, font, mid, ImVec2(tx, list_top), kGrey, "L");
        w = TextW(font, mid, "L");
      }
      tx += w + 22 * u;
      const char* names[2] = {"REGULAR", "ONLINE ONLY"};
      for (int t = 0; t < 2; ++t) {
        const float tw = TextW(font, mid, names[t]);
        if (t == tab) BrushStrip(dl, ImVec2(tx - 16 * u, list_top - 5 * u), ImVec2(tx + tw + 24 * u, list_top + mid + 9 * u), kYellow, 200u + uint32_t(t));
        ItalicText(dl, font, mid, ImVec2(tx, list_top), t == tab ? kCardInk : kWhite, names[t]);
        tx += tw + 26 * u;
        if (t == 0) {
          ItalicText(dl, font, mid, ImVec2(tx, list_top), kGrey, "|");
          tx += 26 * u;
        }
      }
      if (GameIcon(dl, r_name, ImVec2(tx, list_top - mid * 0.12f), ih) == 0.0f) ItalicText(dl, font, mid, ImVec2(tx, list_top), kGrey, "R");
      int got = 0;
      for (const auto& r : list) got += r.unlocked ? 1 : 0;
      char sub[96];
      std::snprintf(sub, sizeof(sub), "%s   %d / %d", tab ? "ONLINE MULTIPLAYER & BURNOUT CLIPS" : "SINGLE PLAYER, NO ONLINE SERVICE NEEDED", got, rows);
      const float ss = small_sz * 0.8f, sw = TextW(font, ss, sub), sy = list_top + mid + 13 * u;
      ItalicText(dl, font, ss, ImVec2(W * 0.5f - sw * 0.5f, sy), kWhite, sub);
      ScratchedRule(dl, x0, W * 0.5f - sw * 0.5f - 16 * u, sy + ss * 0.6f, 31);
      ScratchedRule(dl, W * 0.5f + sw * 0.5f + 16 * u + ss * kShear, x1, sy + ss * 0.6f, 32);
    }

    // The list: whole rows, each high enough for a name and a description of two lines.
    const float list_y = list_top + mid + 13 * u + small_sz * 0.8f + 12 * u, list_bottom = H - 104 * u;
    const float name_sz = size, desc_sz = size * 0.68f;
    const float need = name_sz + 2.0f * desc_sz * 1.15f + 16 * u;
    const int visible = std::clamp(int((list_bottom - list_y) / need), 2, 6);
    const float arow = (list_bottom - list_y) / float(visible);
    if (row < scroll) scroll = row;
    if (row >= scroll + visible) scroll = row - visible + 1;
    scroll = std::clamp(scroll, 0, std::max(0, rows - visible));
    if (!rows)
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_y + 6 * u), kGrey,
                 !s.ach_loaded ? "THE ACHIEVEMENTS ARE NOT LOADED YET" : "NO ACHIEVEMENTS IN THIS CATEGORY");
    for (int i = scroll; i < std::min(rows, scroll + visible); ++i) {
      const State::AchRow& r = list[size_t(i)];
      const float y = list_y + float(i - scroll) * arow;
      const bool chosen = i == row;
      if (chosen) {
        // The selection: the black brush strip and a yellow bar at its left (the unlock state is the right column's).
        BrushStrip(dl, ImVec2(x0 - 30 * u, y + 1 * u), ImVec2(x1 + 4 * u, y + arow - 4 * u), IM_COL32(60, 46, 6, 225), 300u + uint32_t(i));
        ScratchedRule(dl, x0 - 30 * u, x1 + 4 * u, y + 1 * u, 350u + uint32_t(i));
        ScratchedRule(dl, x0 - 30 * u, x1 + 4 * u, y + arow - 3 * u, 400u + uint32_t(i));
      } else {
        dl->AddLine(ImVec2(x0, y + arow - 3 * u), ImVec2(x1, y + arow - 3 * u), IM_COL32(246, 186, 18, 55), 1.0f);
      }
      // The game's own picture of the achievement, dark while locked; a frame alone when there is none.
      const float isz = arow - 18 * u;
      const ImVec2 ia(x0 + 20 * u, y + 8 * u), ib(ia.x + isz, ia.y + isz);
      rex::ui::ImmediateTexture* tex = s.ach_icons ? s.ach_icons->GetIcon(r.info) : nullptr;
      if (tex)
        dl->AddImage(reinterpret_cast<ImTextureID>(tex), ia, ib, ImVec2(0, 0), ImVec2(1, 1),
                     r.unlocked ? IM_COL32_WHITE : IM_COL32(85, 85, 85, 255));
      else
        dl->AddRectFilled(ia, ib, IM_COL32(30, 30, 30, 220));
      dl->AddRect(ia, ib, r.unlocked ? kYellow : kGrey, 0.0f, 0, (r.unlocked ? 2.5f : 1.5f) * u);
      const float right_w = 190 * u;
      const float tx = ib.x + 18 * u, tw = x1 - right_w - tx - name_sz * kShear;
      // The name and the description are the game's own words (the name drawn in capitals, as the game's menus).
      ItalicText(dl, font, name_sz, ImVec2(tx, y + 6 * u), chosen || r.unlocked ? kWhite : IM_COL32(215, 215, 215, 255), Upper(r.info.label), tw);
      const std::string& desc = r.unlocked && !r.info.description.empty() ? r.info.description
                                : !r.info.unachieved_description.empty() ? r.info.unachieved_description : r.info.description;
      const auto lines = WrapLines(font, desc_sz, Upper(desc), tw, 2);  // drawn in capitals; the game's text is not changed
      for (size_t k = 0; k < lines.size(); ++k)
        ItalicText(dl, font, desc_sz, ImVec2(tx, y + 6 * u + name_sz + 3 * u + float(k) * desc_sz * 1.15f),
                   chosen || r.unlocked ? kWhite : IM_COL32(200, 200, 200, 255), lines[k], tw);
      // The right column: the G value, then UNLOCKED or a padlock.
      char score[16];
      std::snprintf(score, sizeof(score), "%uG", r.info.gamerscore);
      const float right = x1 - 22 * u;
      ItalicText(dl, font, name_sz, ImVec2(right - TextW(font, name_sz, score) - name_sz * kShear, y + 6 * u),
                 kYellow, score);
      const float sy = y + 6 * u + name_sz + 5 * u;
      if (r.unlocked) {
        ItalicText(dl, font, desc_sz, ImVec2(right - TextW(font, desc_sz, "UNLOCKED") - desc_sz * kShear, sy), kYellow, "UNLOCKED");
      } else {
        const float lw = TextW(font, desc_sz, "LOCKED");
        ItalicText(dl, font, desc_sz, ImVec2(right - lw - desc_sz * kShear, sy), kGrey, "LOCKED");
        Padlock(dl, ImVec2(right - lw - desc_sz * kShear - desc_sz * 1.1f, sy), desc_sz, kGrey);
      }
    }
    if (rows > visible) {  // a scroll bar at the right
      const float bar_y0 = list_y, bar_y1 = list_y + float(visible) * arow;
      dl->AddRectFilled(ImVec2(x1 + 12 * u, bar_y0), ImVec2(x1 + 18 * u, bar_y1), IM_COL32(0, 0, 0, 160));
      const float t0 = float(scroll) / float(rows), t1 = float(scroll + visible) / float(rows);
      dl->AddRectFilled(ImVec2(x1 + 12 * u, bar_y0 + (bar_y1 - bar_y0) * t0),
                        ImVec2(x1 + 18 * u, bar_y0 + (bar_y1 - bar_y0) * t1), kYellow);
    }
    // The port has no online service: said under the ONLINE ONLY list, which stays whole (and keeps what was earned).
    if (tab == 1)
      ItalicText(dl, font, small_sz * 0.85f, ImVec2(x0, list_bottom + 6 * u), kGrey,
                 "This port has no online service: these cannot be earned here. Unlocks already in the profile are kept.",
                 x1 - x0);  // the whole list's width: the prompts are a line lower
  } else {
    // ---- MODS ----
    const int rows = int(s.mods.size());
    auto rules = [&]() {
      std::vector<rex::filesystem::ModRule> r;
      for (const auto& m : s.mods) r.push_back({m.id, m.name, m.needs, m.enabled});
      return r;
    };
    if (open) {
      if (Pressed(back, ImGuiKey_Escape, false)) {
        s.phase = State::Phase::kClosing;
      } else if (rows) {
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow)) s.row = (s.row + rows - 1) % rows;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow)) s.row = (s.row + 1) % rows;
        s.row = std::clamp(s.row, 0, rows - 1);
        if (Pressed(confirm, ImGuiKey_Enter, false) || Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow) ||
            Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow)) {
          auto& m = s.mods[size_t(s.row)];
          std::string why;
          if (!rex::filesystem::CanSwitchMod(rules(), size_t(s.row), !m.enabled, &why)) {
            s.message = why;
          } else {
            m.enabled = !m.enabled;
            const bool saved = rex::filesystem::SaveMods(s.mods);  // at once: mods.ini, the next start's switches
            s.message = saved ? std::string() : "Could not save mods/mods.ini: the change is not kept.";
            if (!saved) m.enabled = !m.enabled;
            REXLOG_INFO("[pages] mod {} set {} for the next start{}", m.id, m.enabled ? "on" : "off",
                        saved ? "" : " (NOT SAVED)");
          }
          s.message_time = now;
        }
      }
    }
    ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_top), kYellow, "MOD");
    ItalicText(dl, font, mid, ImVec2(x1 - 470 * u, list_top), kYellow, "NOW");
    ItalicText(dl, font, mid, ImVec2(x1 - 230 * u, list_top), kYellow, "NEXT BOOT");
    ScratchedRule(dl, x0, x1, list_top + mid + 8 * u, 21);
    const float list_y = list_top + mid + 16 * u;
    if (!rows) {
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_y + 6 * u), kGrey,
                 "NO MODS INSTALLED: put mod folders in " + rex::path_to_utf8(rex::filesystem::ModsRoot()));
    }
    bool pending = false;
    for (int i = 0; i < rows; ++i) {
      const auto& m = s.mods[size_t(i)];
      const float y = list_y + float(i) * row_h * 1.6f;
      const bool chosen = i == s.row;
      if (chosen) BrushStrip(dl, ImVec2(x0, y - 4 * u), ImVec2(x1, y + row_h * 1.6f - 8 * u), kBlack, uint32_t(i) + 40);
      ScratchedRule(dl, x0, x1, y + row_h * 1.6f - 6 * u, uint32_t(i) + 60);
      std::string name = Upper(m.name) + (m.version.empty() ? "" : "  " + m.version);
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, y), chosen ? kWhite : kYellow, name, x1 - x0 - 520 * u);
      const std::string now_state = m.running ? "LOADED" : !m.problem.empty() ? "NOT LOADED" : "OFF";
      ItalicText(dl, font, mid, ImVec2(x1 - 470 * u, y), m.running ? kWhite : kGrey, now_state);
      ItalicText(dl, font, mid, ImVec2(x1 - 230 * u, y), chosen ? kWhite : kYellow, m.enabled ? "ENABLED" : "DISABLED");
      std::string sub = m.description;
      if (!m.problem.empty()) sub = "Not loaded at this start: " + m.problem;
      ItalicText(dl, font, small_sz * 0.9f, ImVec2(x0 + 30 * u, y + mid + 2 * u), kGrey, sub, x1 - x0 - 60 * u);
      pending |= m.enabled != m.running;
    }
    float y = list_y + float(rows) * row_h * 1.6f + 16 * u;
    if (pending) {
      ItalicText(dl, font, mid, ImVec2(x0, y), kWhite, "RESTART REQUIRED - CHANGES APPLY NEXT BOOT");
      y += mid * 1.4f;
    }
    if (!s.message.empty() && now - s.message_time < 6.0)
      ItalicText(dl, font, small_sz, ImVec2(x0, y), kYellow, s.message, W - 2.0f * x0);
  }

  // ---- The prompts (bottom right, as the game's): measured off screen, then drawn right-aligned ----
  const float py = H - 70 * u;
  struct P {
    const char* button;
    const char* action;
  };
  std::vector<P> prompts;
  if (s.page == Page::kAchievements) {
    prompts.push_back({IconName({"LB", "L1", "L"}), ""});
    prompts.push_back({IconName({"RB", "R1", "R"}), "CATEGORY"});
    if (const auto* atlas = burnout::menu_patch::Buttons(); atlas && g_icons)
      for (const char* n : {"DPad", "DPAD", "Dpad", "DPadUD", "UpDown"})
        if (atlas->icons.count(n)) {
          prompts.push_back({n, "SCROLL"});
          break;
        }
  } else {
    prompts.push_back({"A", "CHANGE"});
  }
  if (s.page == Page::kPlugin && !s.view.shortcut_button.empty() && !s.view.shortcut_action.empty())
    prompts.push_back({s.view.shortcut_button.c_str(), s.view.shortcut_action.c_str()});
  prompts.push_back({"B", "BACK"});
  float total = 0.0f;
  for (const P& p : prompts) total += PromptWidth(font, mid, p.button, p.action);
  float px = std::max(20 * u, W - 60 * u - total);
  for (const P& p : prompts) px += Prompt(dl, font, mid, ImVec2(px, py), p.button, p.action);
  ImGui::End();
}

}  // namespace burnout::mod_pages
