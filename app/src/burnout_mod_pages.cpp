// burnout-nx (2026-11-30, release 0.4.0): the JUKEBOX and MODS pages (burnout_mod_pages.h).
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
#include <rex/kernel/xam/apps/xmp_jukebox.h>
#include <rex/logging.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>

#include "burnout_jukebox.h"
#include "burnout_menu_patch.h"
#include "game_menu.h"

REXCVAR_DEFINE_STRING(mod_pages_test_keys, "", "Burnout/Mods",
                      "Test runs only: keys pressed on an open JUKEBOX or MODS page, one every 0.8 s, from the page's "
                      "opening: U D L R A B, T for LT (a scripted pad does not reach the pages). Empty: the pad only");

namespace burnout::mod_pages {
namespace {

namespace jb = rex::kernel::xam::apps::jukebox;
using rex::kernel::xam::apps::JukeboxView;
using rex::kernel::xam::apps::XmpJukebox;

std::atomic<int> g_request{0};   // a Page to open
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
                      : a == ImGuiKey_GamepadL2 ? 'T' : 0;
    if (want == g_test_key) return true;
  }
  return ImGui::IsKeyPressed(a, repeat) || (b != ImGuiKey_None && ImGui::IsKeyPressed(b, repeat));
}
bool AnyDown() {
  for (ImGuiKey k : {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,
                     ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown,
                     ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadStart, ImGuiKey_GamepadL2,
                     ImGuiKey_Escape, ImGuiKey_Enter})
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
float Prompt(ImDrawList* dl, ImFont* font, float size, ImVec2 at, const char* button, const char* action) {
  if (const float w = GameIcon(dl, button, ImVec2(at.x, at.y - size * 0.25f), size * 1.5f)) {
    ItalicText(dl, font, size, ImVec2(at.x + w + 8.0f, at.y), kWhite, action);
    return w + 14.0f + TextW(font, size, action) + 28.0f;
  }
  const float r = size * 0.55f;
  const ImVec2 c(at.x + r, at.y + size * 0.55f);
  dl->AddCircleFilled(c, r, IM_COL32(40, 40, 40, 255));
  dl->AddCircle(c, r, kWhite, 0, 2.0f);
  const float bw = TextW(font, size * 0.8f, button);
  dl->AddText(font, size * 0.8f, ImVec2(c.x - bw * 0.5f, c.y - size * 0.42f), kWhite, button);
  ItalicText(dl, font, size, ImVec2(at.x + 2.0f * r + 8.0f, at.y), kWhite, action);
  return 2.0f * r + 14.0f + TextW(font, size, action) + 28.0f;
}

}  // namespace

void Open(Page page) { g_request.store(int(page)); }
bool IsOpen() { return g_open.load() || g_request.load() != 0; }
bool Covering() { return g_covering.load(); }
Page TakeClosed() { return Page(g_closed.exchange(0)); }

struct ModPagesDialog::State {
  enum class Phase { kClosed, kOpening, kOpen, kClosing } phase = Phase::kClosed;
  Page page = Page::kNone;
  int row = 0;          // the chosen row
  int scroll = 0;       // the first list row shown
  double opened = 0.0;  // when (mod_pages_test_keys)
  size_t test_key = 0;
  // Jukebox
  JukeboxView view;
  double view_time = -10.0;
  // Mods
  std::vector<rex::filesystem::ModInfo> mods;
  std::string message;  // a dependency conflict, a save failure
  double message_time = -10.0;
  // The game's button icons as a texture (made at the first page that needs them).
  std::unique_ptr<rex::ui::ImmediateTexture> icons;
  bool icons_tried = false;
};

ModPagesDialog::ModPagesDialog(rex::ui::ImGuiDrawer* drawer,
                               std::function<rex::ui::ImmediateDrawer*()> immediate_drawer)
    : ImGuiDialog(drawer), s_(std::make_unique<State>()), immediate_drawer_(std::move(immediate_drawer)) {}
ModPagesDialog::~ModPagesDialog() = default;

bool ModPagesDialog::WantsFrame() const { return s_->phase != State::Phase::kClosed || g_request.load() != 0; }

void ModPagesDialog::OnDraw(ImGuiIO& io) {
  State& s = *s_;
  if (const int want = g_request.exchange(0)) {
    s.page = Page(want);
    s.phase = State::Phase::kOpening;
    s.row = 0;
    s.scroll = 0;
    s.message.clear();
    s.view_time = -10.0;
    s.opened = ImGui::GetTime();
    s.test_key = 0;
    if (s.page == Page::kMods) s.mods = rex::filesystem::ListMods();
    rex::ui::SetGameInputBlocked(true);
    g_open = true;
    REXLOG_INFO("[pages] {} opened", s.page == Page::kJukebox ? "JUKEBOX" : "MODS");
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
    REXLOG_INFO("[pages] the game's button icons {}", s.icons ? "in use" : "not available: drawn prompts");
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
  ItalicText(dl, font, big, ImVec2(205 * u, title_y), kWhite, "PAUSED");
  ItalicText(dl, font, mid, ImVec2(215 * u, title_y + big + 2 * u), kYellow,
             s.page == Page::kJukebox ? "[JUKEBOX]" : "[MODS]");
  dl->AddLine(ImVec2(205 * u, title_y + big + mid + 10 * u), ImVec2(W * 0.55f, title_y + big + mid + 4 * u),
              kBlack, 5.0f * u);

  // The pad is the page's while it is open, unless the game menu (A+B+X+Y+L+R) is up over it.
  const bool open = s.phase == State::Phase::kOpen && !blur::GameMenuShown();
  const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  const ImGuiKey back = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
  const double now = ImGui::GetTime();
  const float x0 = 170 * u, x1 = W - 170 * u, list_top = title_y + big + mid + 30 * u;
  const float row_h = mid * 1.45f;

  if (s.page == Page::kJukebox) {
    auto& jbx = XmpJukebox::Get();
    if (now - s.view_time > 0.25) {  // the library and what plays, four times a second (a rescan may be running)
      s.view = jbx.View();
      s.view_time = now;
    }
    const JukeboxView& v = s.view;
    // Rows: the songs, then PLAYBACK, then RESCAN.
    const int songs = int(v.tracks.size());
    const int playback_row = songs, rescan_row = songs + 1, rows = songs + 2;
    if (open) {
      if (Pressed(back, ImGuiKey_Escape, false)) {
        s.phase = State::Phase::kClosing;
      } else {
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow)) s.row = (s.row + rows - 1) % rows;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow)) s.row = (s.row + 1) % rows;
        s.row = std::clamp(s.row, 0, rows - 1);
        const bool a = Pressed(confirm, ImGuiKey_Enter, false);
        const int lr = Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow) ? 1
                       : Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow) ? -1 : 0;
        // LT (ZL on the Switch: the input driver's LT): the next PLAYBACK mode from any row, once per press (no
        // repeat while held). NORMAL > SHUFFLE > CUSTOM TRACKS > ALL MUSIC > NORMAL.
        if (Pressed(ImGuiKey_GamepadL2, ImGuiKey_None, false)) {
          const int m = (int(v.mode) + 1) % 4;
          jbx.SetMode(jb::Mode(m));
          s.view.mode = jb::Mode(m);  // the label at once; the view is read again next frame
          s.view_time = -10.0;
          REXLOG_INFO("[pages] LT: PLAYBACK {}", jb::ModeName(jb::Mode(m)));
        }
        if (s.row == playback_row && (a || lr)) {
          const int m = (int(v.mode) + (lr ? lr : 1) + 4) % 4;
          jbx.SetMode(jb::Mode(m));
          s.view_time = -10.0;
        } else if (s.row == rescan_row && a) {
          jbx.Rescan();
          s.view_time = -10.0;
        } else if (s.row < songs && a) {
          const auto& t = v.tracks[size_t(s.row)];
          jbx.SetEnabled(t.id, !t.enabled);
          s.view_time = -10.0;
        }
      }
    }
    // The header line.
    ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_top), kYellow, "TRACK");
    ItalicText(dl, font, mid, ImVec2(x1 - 330 * u, list_top), kYellow, "SOURCE");
    ItalicText(dl, font, mid, ImVec2(x1 - 200 * u, list_top), kYellow, "ENABLED");
    ScratchedRule(dl, x0, x1, list_top + mid + 8 * u, 11);
    // The list: as many whole rows as fit above the PLAYBACK selector.
    const float list_y = list_top + mid + 16 * u;
    const int visible = std::max(3, int((H * 0.62f - list_y) / row_h));
    const int chosen_song = std::min(s.row, songs - 1);
    if (chosen_song >= 0) {
      if (chosen_song < s.scroll) s.scroll = chosen_song;
      if (chosen_song >= s.scroll + visible) s.scroll = chosen_song - visible + 1;
    }
    s.scroll = std::clamp(s.scroll, 0, std::max(0, songs - visible));
    if (!songs) {
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, list_y + 6 * u), kGrey,
                 v.scanning ? "READING THE LIBRARY..." : "NO SONGS YET");
    }
    for (int i = s.scroll; i < std::min(songs, s.scroll + visible); ++i) {
      const auto& t = v.tracks[size_t(i)];
      const float y = list_y + float(i - s.scroll) * row_h;
      const bool chosen = i == s.row;
      if (chosen) BrushStrip(dl, ImVec2(x0, y - 4 * u), ImVec2(x1, y + row_h - 6 * u), kBlack, uint32_t(i));
      if (chosen) ScratchedRule(dl, x0, x1, y + row_h - 5 * u, uint32_t(i) + 5);
      const bool playing = t.id == v.current && (v.playing || v.paused);
      const ImU32 col = !t.valid ? kGrey : chosen ? kWhite : kYellow;
      std::string name = Upper(t.artist) + " / " + Upper(t.title);
      if (playing) name = "> " + name;
      // The name ends well before the SOURCE column (its slant leans right by up to a fifth of its height).
      ItalicText(dl, font, mid, ImVec2(x0 + 20 * u, y), col, name, x1 - x0 - 380 * u - mid * kShear);
      ItalicText(dl, font, small_sz, ImVec2(x1 - 330 * u, y + (mid - small_sz) * 0.6f), kGrey,
                 t.source == jb::Source::kCustom ? "CUSTOM" : "EA TRAX");
      const char* state = !t.valid ? "CAN'T PLAY" : t.enabled ? "ON" : "OFF";
      ItalicText(dl, font, mid, ImVec2(x1 - 200 * u, y), chosen ? kWhite : kYellow, state);
    }
    if (songs > visible) {  // a scroll bar at the right
      const float bar_y0 = list_y, bar_y1 = list_y + float(visible) * row_h;
      dl->AddRectFilled(ImVec2(x1 + 12 * u, bar_y0), ImVec2(x1 + 18 * u, bar_y1), IM_COL32(0, 0, 0, 160));
      const float t0 = float(s.scroll) / float(songs), t1 = float(s.scroll + visible) / float(songs);
      dl->AddRectFilled(ImVec2(x1 + 12 * u, bar_y0 + (bar_y1 - bar_y0) * t0),
                        ImVec2(x1 + 18 * u, bar_y0 + (bar_y1 - bar_y0) * t1), kYellow);
    }
    // PLAYBACK and RESCAN.
    const float pb_y = list_y + float(visible) * row_h + 14 * u;
    for (int r : {playback_row, rescan_row}) {
      const float y = r == playback_row ? pb_y : pb_y + row_h;
      const bool chosen = s.row == r;
      if (chosen) BrushStrip(dl, ImVec2(W * 0.28f, y - 4 * u), ImVec2(W * 0.72f, y + row_h - 6 * u), kBlack, 99u + r);
      ScratchedRule(dl, W * 0.28f, W * 0.72f, y + row_h - 5 * u, 50u + r);
      if (r == playback_row) {
        const std::string label = std::string("PLAYBACK:  ") + jb::ModeName(v.mode);
        const float w = TextW(font, mid, label);
        ItalicText(dl, font, mid, ImVec2(W * 0.5f - w * 0.5f, y), chosen ? kWhite : kYellow, label);
        // The game's LT beside it (ZL on the Switch): the shortcut to the next mode.
        const float ih = mid * 1.35f;
        const float iw = burnout::menu_patch::Buttons() && g_icons ? ih * 1.45f : 0.0f;
        if (!GameIcon(dl, "LT", ImVec2(W * 0.5f - w * 0.5f - iw - 14 * u, y - mid * 0.2f), ih))
          ItalicText(dl, font, small_sz, ImVec2(W * 0.5f - w * 0.5f - 60 * u, y + (mid - small_sz) * 0.5f), kGrey,
                     "ZL");
        ItalicText(dl, font, mid, ImVec2(W * 0.31f, y), kYellow, "<");
        ItalicText(dl, font, mid, ImVec2(W * 0.68f, y), kYellow, ">");
      } else {
        const std::string label = v.scanning ? "RESCANNING..." : "RESCAN CUSTOM TRACKS";
        const float w = TextW(font, mid, label);
        ItalicText(dl, font, mid, ImVec2(W * 0.5f - w * 0.5f, y), chosen ? kWhite : kYellow, label);
      }
    }
    // A line on the mode, and the empty-library messages.
    std::string note;
    int custom_on = 0, custom_all = 0;
    for (const auto& t : v.tracks)
      if (t.source == jb::Source::kCustom) {
        ++custom_all;
        custom_on += t.enabled && t.valid;
      }
    if (v.mode == jb::Mode::kNormal)
      note = "NORMAL: the game's own EA Trax rotation, with its own song switches and shuffle (Driver Details).";
    else if (v.mode == jb::Mode::kCustom && !custom_all)
      note = "No custom tracks found. Add FLAC or WAV songs to " + v.custom_folder + " and choose RESCAN.";
    else if (v.mode == jb::Mode::kCustom && !custom_on)
      note = "All custom tracks are switched off: switch one ON. The music stays silent until then.";
    else if (v.mode == jb::Mode::kShuffle)
      note = "SHUFFLE: the game's songs switched ON here, in a new random order each round.";
    else if (v.mode == jb::Mode::kAll)
      note = "ALL MUSIC: every song switched ON, game and custom, in one random order.";
    if (v.custom_skipped) {
      char b[64];
      std::snprintf(b, sizeof(b), "  (%u file(s) skipped: see the log)", unsigned(v.custom_skipped));
      note += b;
    }
    const float note_y = pb_y + 2.0f * row_h + 4 * u;
    ItalicText(dl, font, small_sz, ImVec2(x0, note_y), kWhite, note, W - 2.0f * x0);

    // The NOW PLAYING card (the EA Trax box's three lines: artist, song, album).
    const float card_x = 60 * u, card_y = H - 175 * u, card_w = 430 * u, card_h = 105 * u;
    ItalicText(dl, font, small_sz, ImVec2(card_x + 70 * u, card_y - small_sz - 6 * u), kWhite, "NOW PLAYING");
    const jb::Track* playing = nullptr;
    for (const auto& t : v.tracks)
      if (t.id == v.current && (v.playing || v.paused)) playing = &t;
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
    const float ew = TextW(font, mid, playing && playing->source == jb::Source::kCustom ? "MY" : "EA");
    ItalicText(dl, font, mid, ImVec2(disc.x - ew * 0.5f, disc.y - mid * 0.55f), kCardInk,
               playing && playing->source == jb::Source::kCustom ? "MY" : "EA");
    const float tx = card_x + 105 * u, tw = card_w - 125 * u;
    if (playing) {
      ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 10 * u), kCardInk, playing->artist, tw);
      ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 10 * u + small_sz * 1.2f), kCardInk, playing->title, tw);
      ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 10 * u + small_sz * 2.4f), kCardInk, playing->album, tw);
      if (v.paused) ItalicText(dl, font, small_sz * 0.8f, ImVec2(card_x + card_w - 90 * u, card_y + card_h - small_sz), kCardInk, "PAUSED");
    } else {
      ItalicText(dl, font, small_sz, ImVec2(tx, card_y + 30 * u), kCardInk,
                 v.parked ? "Nothing to play in this mode" : "No song playing", tw);
    }
    // TRAX tab at the card's right edge.
    dl->AddRectFilled(ImVec2(card_x + card_w, card_y + 8 * u), ImVec2(card_x + card_w + 22 * u, card_y + card_h - 8 * u),
                      kBlack);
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
      const std::string now_state = m.running ? "LOADED" : !m.problem.empty() ? "NOT LOADED (NEEDS)" : "OFF";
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
  std::vector<P> prompts = {{"A", "CHANGE"}};
  if (s.page == Page::kJukebox) prompts.push_back({"LT", "PLAYBACK"});
  prompts.push_back({"B", "BACK"});
  float total = 0.0f;
  for (const P& p : prompts) total += PromptWidth(font, mid, p.button, p.action);
  float px = std::max(20 * u, W - 60 * u - total);
  for (const P& p : prompts) px += Prompt(dl, font, mid, ImVec2(px, py), p.button, p.action);
  ImGui::End();
}

}  // namespace burnout::mod_pages
