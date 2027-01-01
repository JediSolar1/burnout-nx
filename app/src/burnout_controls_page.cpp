// burnout-nx (2026-12-19): burnout_controls_page.h. Everything is drawn in the design's own units, a canvas of
// 1280 x 720 (the owner's handoff), scaled to the display; text is placed by its baseline, as there.
//
// The actions are the game's, on the Xbox 360 pad's controls; which Switch button presses each is read from
// rex::input::controls, the same map the Switch driver plays with, and a change here is written to the same keys
// (input_p1_a ...). Nothing on these screens is a picture of a screen: the controller photos and the button glyphs come
// from app/ui/controls.

#include "burnout_controls_page.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <rex/cvar.h>
#include <rex/input/player_controls.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ui/image_decode.h>
#include <rex/ui/immediate_drawer.h>

#include "burnout_menu_patch.h"  // Icons360
#include "burnout_menu_style.h"
#include "controls_art.h"  // the atlas, embedded by CMake (app/CMakeLists.txt)
#include "game_menu.h"
#include "game_menu_rumble.h"

REXCVAR_DEFINE_STRING(controls_test_capture, "", "Burnout/Mods",
                      "Test runs only: what is pressed while a capture of the CONTROLS page is open, one part for each "
                      "capture: \"X|L+R|ZL+ZR+DOWN\". \"hold\" keeps a capture open. Empty: the controllers only");

namespace burnout::controls_page {
namespace {

namespace ctl = rex::input::controls;
namespace btn = rex::input::controls::button;
using ctl::Control;

// ---- The design's colours ----
constexpr ImU32 Rgb(uint32_t rgb, float alpha = 1.0f) {
  return IM_COL32(rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF, int(alpha * 255.0f + 0.5f));
}
constexpr uint32_t kCharcoal = 0x131214, kBorder = 0x80705A, kAmber = 0xFFC54B, kCream = 0xFFF9ED, kSand = 0xE3D4BD;

// ---- The artwork ----
struct Picture {
  const char* name;
  int x, y, w, h;
};
const Picture kPictures[] = {
#include "controls_atlas.inc"
};
const Picture* FindPicture(const std::string& name) {
  for (const Picture& p : kPictures)
    if (name == p.name) return &p;
  return nullptr;
}

// ---- The actions ----
enum class Group { kDriving, kView, kMenu };
const char* const kGroupNames[] = {"DRIVING", "VIEW & AUDIO", "MENU"};
struct Action {
  Group group;
  const char* name;
  Control control;      // kCount: a stick, which cannot be changed
  const char* stick;    // its glyph then
  bool on_overlay;      // one of the game's own actions: the Race Overlay shows it, bound or not
};
const Action kActions[] = {
    {Group::kDriving, "Accelerate", Control::kRT, nullptr, true},
    {Group::kDriving, "Brake / reverse", Control::kLT, nullptr, true},
    {Group::kDriving, "Steer / Aftertouch", Control::kCount, "LS", true},
    {Group::kDriving, "Boost / Impact Time", Control::kA, nullptr, true},
    {Group::kDriving, "Crashbreaker", Control::kB, nullptr, true},
    {Group::kView, "Change camera", Control::kY, nullptr, true},
    {Group::kView, "Look back", Control::kX, nullptr, true},
    {Group::kView, "Next music track", Control::kRB, nullptr, true},
    {Group::kView, "Replay camera (LB)", Control::kLB, nullptr, false},
    {Group::kMenu, "Pause", Control::kStart, nullptr, true},
    {Group::kMenu, "Back button", Control::kBack, nullptr, false},
    {Group::kMenu, "Menu up", Control::kUp, nullptr, false},
    {Group::kMenu, "Menu down", Control::kDown, nullptr, false},
    {Group::kMenu, "Menu left", Control::kLeft, nullptr, false},
    {Group::kMenu, "Menu right", Control::kRight, nullptr, false},
    {Group::kMenu, "Left stick press", Control::kLS, nullptr, false},
    {Group::kMenu, "Right stick press", Control::kRS, nullptr, false},
};
constexpr int kActionCount = int(std::size(kActions));

enum SettingRow { kPlayer, kXbox, kSideways, kSidewaysStick, kThrottle, kHotkey, kRumble, kRumbleStrength, kReset, kSettingCount };
const char* const kSettingNames[kSettingCount] = {"Player Select",        "Xbox button layout",  "Joy-Con sideways",
                                                  "Joy-Con sideways stick", "Right stick throttle", "Options menu hotkey",
                                                  "Rumble",               "Rumble strength",      "Reset to defaults"};

// Rumble (owner, 2026-12-29: here, not in CONFIGURATION): the six-button menu's own two rows, one value for every player.
// That menu keeps, applies and writes them, and gives the short buzz.
constexpr const char* kRumbleKeys[] = {"input_rumble", "input_rumble_intensity"};
size_t RumbleAt(int row) {
  auto* menu = blur::GameMenuDialog::Instance();
  size_t i = 0;
  if (menu)
    while (const auto* r = menu->ConfigAt(i)) {
      if (r->key == kRumbleKeys[row - kRumble]) return i;
      ++i;
    }
  return size_t(-1);
}
bool RumbleOn() { return rex::cvar::GetFlagByName(kRumbleKeys[0]) == "true"; }
std::string RumbleValue(int row) {
  return row == kRumble ? RumbleOn() ? "ON" : "OFF" : rex::cvar::GetFlagByName(kRumbleKeys[1]) + " %";
}

// ---- The Race Overlay's callouts (the handoff's layout.json) ----
struct Callout {
  uint64_t button;  // 0: the left stick
  const char* glyph;
  ImVec2 box;                 // its top left; 282 x 34
  std::vector<ImVec2> joycon, pro;  // the leader, from the button to the box
};
const std::vector<Callout>& Callouts() {
  static const std::vector<Callout> kCallouts = {
      {btn::kPlus, "PLUS", {63, 180},
       {{696.24f, 205.24f}, {638, 205.24f}, {638, 148}, {390, 148}, {390, 201}, {345, 201}},
       {{687.85f, 251.12f}, {668.85f, 226.12f}, {668.85f, 150}, {390, 150}, {390, 201}, {345, 201}}},
      {btn::kZL, "ZL", {63, 261},
       {{529.36f, 173.92f}, {430, 173.92f}, {390, 282}, {345, 282}},
       {{520.69f, 200.84f}, {430, 200.84f}, {390, 282}, {345, 282}}},
      {0, "LS", {63, 344},
       {{547.36f, 260.32f}, {430, 260.32f}, {390, 365}, {345, 365}},
       {{521.34f, 283.77f}, {430, 283.77f}, {390, 365}, {345, 365}}},
      {btn::kZR, "ZR", {928, 162},
       {{729.0f, 169.96f}, {828, 169.96f}, {905, 183}, {928, 183}},
       {{742.70f, 200.84f}, {828, 200.84f}, {905, 183}, {928, 183}}},
      {btn::kR, "R", {928, 213},
       {{778.68f, 200.92f}, {842, 200.92f}, {905, 234}, {928, 234}},
       {{776.66f, 215.86f}, {842, 215.86f}, {905, 234}, {928, 234}}},
      {btn::kX, "X", {928, 265},
       {{731.88f, 233.32f}, {854, 233.32f}, {905, 286}, {928, 286}},
       {{746.62f, 255.04f}, {854, 255.04f}, {905, 286}, {928, 286}}},
      {btn::kA, "A", {928, 317},
       {{759.96f, 260.32f}, {892, 260.32f}, {905, 338}, {928, 338}},
       {{779.93f, 283.11f}, {892, 283.11f}, {905, 338}, {928, 338}}},
      {btn::kY, "Y", {928, 369},
       {{704.16f, 260.32f}, {717.16f, 275.32f}, {882, 275.32f}, {905, 390}, {928, 390}},
       {{713.97f, 283.77f}, {726.97f, 298.77f}, {882, 298.77f}, {905, 390}, {928, 390}}},
      {btn::kB, "B", {928, 421},
       {{731.88f, 286.24f}, {847, 286.24f}, {905, 442}, {928, 442}},
       {{746.62f, 311.19f}, {847, 311.19f}, {905, 442}, {928, 442}}},
  };
  return kCallouts;
}
// The buttons the design has no callout for, shown when an action was moved to one of them: where each sits.
struct ExtraButton {
  uint64_t button;
  const char* glyph;
  ImVec2 joycon, pro;
  bool right;
};
const ExtraButton kExtraButtons[] = {
    {btn::kL, "L", {501.6f, 200.9f}, {498.0f, 215.9f}, false},
    {btn::kMinus, "MINUS", {582.7f, 205.5f}, {585.0f, 251.1f}, false},
    {btn::kStickL, "LSTICK", {547.4f, 260.3f}, {521.3f, 283.8f}, false},
    {btn::kUp, "UP", {547.3f, 332.0f}, {572.0f, 320.0f}, false},
    {btn::kLeft, "LEFT", {519.3f, 358.7f}, {552.0f, 341.0f}, false},
    {btn::kRight, "RIGHT", {575.3f, 358.7f}, {593.0f, 341.0f}, false},
    {btn::kDown, "DOWN", {547.3f, 385.3f}, {572.0f, 361.0f}, false},
    {btn::kStickR, "RSTICK", {731.9f, 358.7f}, {691.0f, 341.0f}, true},
    {btn::kSL, "SL", {0, 0}, {0, 0}, false},
    {btn::kSR, "SR", {0, 0}, {0, 0}, true},
};

// ---- The page's state ----
enum class Screen { kOverlay, kBindings };
enum class Modal { kNone, kConfirmSideways, kConfirmStick, kCaptureBinding, kCaptureHotkey };
struct State {
  Screen screen = Screen::kOverlay;
  Modal modal = Modal::kNone;
  bool pro = false;    // the layout shown
  int player = 0;
  int focus = kPlayer;  // Controller Bindings: a SettingRow, then the actions
  float overlay_scroll = 0.0f, list_scroll = 0.0f;
  bool scroll_to_focus = true;
  std::string notice;  // the last change's note, in the details panel, until the focus moves
  // Captures
  bool capture_ready = false;  // every button was up since it opened
  int capture_pad = -1;
  uint64_t capture_seen = 0, capture_first = 0;
  double capture_back_since = 0.0, capture_opened = 0.0;
  std::string capture_error;
  int captures = 0;
  bool wait_release = false;  // after a capture: its own presses are not the page's
  std::vector<std::pair<std::string, std::string>> unsaved;  // key, value ("" removes it)
  // The atlas
  std::unique_ptr<rex::ui::ImmediateTexture> texture;
  bool texture_tried = false;
  float texture_w = 1.0f, texture_h = 1.0f;
} s;

std::string Prefix(int player) { return "input_p" + std::to_string(player + 1) + "_"; }

// ---- Drawing, in the design's units ----
struct Style {
  int bold = 0;  // 0 the font's own weight, 1 heavier, 2 a title's
  float spacing = 0.0f;
  bool italic = false;
};
struct Canvas {
  ImDrawList* dl = nullptr;
  float scale = 1.0f, ox = 0.0f, oy = 0.0f;
  float dy = 0.0f;  // the scrolled part's offset
  ImVec2 At(float x, float y) const { return {ox + x * scale, oy + (y + dy) * scale}; }

  void Fill(float x, float y, float w, float h, ImU32 col, float r = 0.0f) const {
    dl->AddRectFilled(At(x, y), At(x + w, y + h), col, r * scale);
  }
  void Box(float x, float y, float w, float h, ImU32 fill, ImU32 edge, float r = 4.0f) const {
    dl->AddRectFilled(At(x, y), At(x + w, y + h), fill, r * scale);
    dl->AddRect(At(x, y), At(x + w, y + h), edge, r * scale, 0, std::max(1.0f, scale));
  }
  void Line(ImVec2 a, ImVec2 b, ImU32 col, float width) const {
    dl->AddLine(At(a.x, a.y), At(b.x, b.y), col, width * scale);
  }

  // Text in the design's font size, placed by its baseline.
  static constexpr float kEm = 1.12f;  // the menu font's line for a design size (its letters as high as the design's)
  float Width(const std::string& text, float px, Style st = {}) const {
    ImFont* font = blur::ControlsFont(px * kEm * scale);
    return font->CalcTextSizeA(px * kEm * scale, FLT_MAX, 0.0f, text.c_str()).x / scale + st.spacing * float(text.size());
  }
  // align: 0 left, 0.5 centre, 1 right. Returns the width.
  float Text(float x, float y, const std::string& text, float px, uint32_t rgb, Style st = {}, float align = 0.0f) const {
    ImFont* font = blur::ControlsFont(px * kEm * scale);
    const float size = px * kEm * scale;
    const float width = Width(text, px, st);
    ImVec2 at = At(x - width * align, y);
    at.y -= size * 0.79f;  // the font's ascent
    at.x = std::floor(at.x), at.y = std::floor(at.y + 0.5f);
    const ImU32 col = Rgb(rgb);
    const int first = dl->VtxBuffer.Size;
    const int copies = st.bold == 2 ? 4 : st.bold == 1 ? 2 : 1;
    const float step = st.bold == 2 ? size * 0.018f : size * 0.03f;
    for (int c = 0; c < copies; ++c) {
      ImVec2 pen(at.x + step * float(c), at.y);
      if (st.spacing == 0.0f) {
        dl->AddText(font, size, pen, col, text.c_str());
      } else {
        for (const char& ch : text) {
          dl->AddText(font, size, pen, col, &ch, &ch + 1);
          pen.x += font->CalcTextSizeA(size, FLT_MAX, 0.0f, &ch, &ch + 1).x + st.spacing * scale;
        }
      }
    }
    if (st.italic) {
      const float base = at.y + size * 0.79f;
      for (int i = first; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        v.pos.x += (base - v.pos.y) * 0.2f;
      }
    }
    return width;
  }

  void Image(const char* name, float x, float y, float w, float h, ImU32 tint = IM_COL32_WHITE) const {
    const Picture* p = FindPicture(name);
    if (!p || !s.texture) return;
    dl->AddImage(reinterpret_cast<ImTextureID>(s.texture.get()), At(x, y), At(x + w, y + h),
                 ImVec2(float(p->x) / s.texture_w, float(p->y) / s.texture_h),
                 ImVec2(float(p->x + p->w) / s.texture_w, float(p->y + p->h) / s.texture_h), tint);
  }
  // A glyph of the 64-unit set at the design's scale.
  void Glyph(const std::string& name, float x, float y, float k, uint32_t rgb) const {
    const float size = 64.0f * k;
    const std::string sized = "glyph_" + name + (size * scale > 42.5f ? "_64" : "_42");
    if (s.texture && FindPicture(sized)) Image(sized.c_str(), x, y, size, size, Rgb(rgb));
    else Text(x + size * 0.5f, y + size * 0.62f, name, size * 0.34f, rgb, {1}, 0.5f);  // no texture: the name
  }
  // The glyphs of several buttons side by side; returns the width. "or" between alternatives, "+" in a combination.
  float Glyphs(uint64_t buttons, float x, float y, float k, uint32_t rgb, const char* between, bool measure = false) const {
    const float size = 64.0f * k, gap = between ? Width(between, 12.0f) + 6.0f : 2.0f;
    float at = x;
    std::string names = ctl::ButtonsText(buttons, " ");
    size_t from = 0;
    while (from < names.size()) {
      size_t to = names.find(' ', from);
      if (to == std::string::npos) to = names.size();
      if (from) {
        if (!measure && between) Text(at + gap * 0.5f, y + size * 0.62f, between, 12.0f, kSand, {}, 0.5f);
        at += gap;
      }
      if (!measure) Glyph(names.substr(from, to - from), at, y, k, rgb);
      at += size;
      from = to + 1;
    }
    return at - x;
  }
};

// Which Switch buttons press an action.
uint64_t BoundTo(const ctl::ButtonMap& map, const Action& a) {
  return a.control == Control::kCount ? 0 : map[size_t(a.control)];
}
bool IsThrottleStick() { return ctl::GetSettings(s.player).stick_throttle; }

// The menu's own buttons, for the controller in use: the player's bindings, as in every menu.
std::string ConfirmGlyph() { return ctl::MenuButton(Control::kA); }
std::string BackGlyph() { return ctl::MenuButton(Control::kB); }
uint64_t BackButton() { return ctl::ParseButtons(BackGlyph()); }

// A tap of the touch screen (a click on the PC) inside a rectangle of the design.
bool Tapped(const Canvas& c, float x, float y, float w, float h) {
  return ImGui::IsMouseHoveringRect(c.At(x, y), c.At(x + w, y + h), true) && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
}

// ---- Changes ----
void Store(const std::string& key, const std::string& value) {
  if (!rex::cvar::SetFlagByName(key, value)) REXLOG_WARN("[controls] {} = \"{}\" not taken", key, value);
  for (auto& [k, v] : s.unsaved)
    if (k == key) {
      v = value;
      return;
    }
  s.unsaved.emplace_back(key, value);
}
void Save() {
  if (auto* menu = blur::GameMenuDialog::Instance()) menu->ConfigEnd();  // rumble
  if (s.unsaved.empty()) return;
  std::vector<blur::ConfigKey> keys;
  for (const auto& [key, value] : s.unsaved) {
    const bool flag = value == "true" || value == "false";
    keys.push_back({key, value.empty() ? std::string() : flag ? value : "\"" + value + "\""});
  }
  const bool ok = blur::WriteConfigKeys(keys);
  REXLOG_INFO("[controls] {} key(s) written{}", keys.size(), ok ? "" : ": FAILED");
  if (ok) s.unsaved.clear();
}

// A player's switch. The default (off) is no line in the file, unless the key for all players says on: then "false".
void SetSwitch(int player, const char* name, bool on) {
  const std::string shared = std::string("input_") + name;
  const bool shared_on = rex::cvar::GetFlagByName(shared) == "true";
  Store(Prefix(player) + name, on ? "true" : shared_on ? "false" : "");
  ctl::Rebuild();
  REXLOG_INFO("[controls] player {}: {} {}", player + 1, name, on ? "on" : "off");
}

void ResetPlayer(int player) {
  for (size_t i = 0; i < ctl::kControlCount; ++i) {
    const std::string key = Prefix(player) + ctl::ControlSuffix(Control(i));
    if (!rex::cvar::GetFlagByName(key).empty()) Store(key, "");
  }
  for (const char* name : {"xbox_layout", "joycon_sideways", "joycon_sideways_stick", "right_stick_throttle"})
    SetSwitch(player, name, false);
  Store(Prefix(player) + "options_combo", "");
  for (int row : {int(kRumble), int(kRumbleStrength)})
    if (const size_t at = RumbleAt(row); at != size_t(-1)) {
      auto* menu = blur::GameMenuDialog::Instance();
      menu->ConfigSet(at, menu->ConfigAt(at)->default_choice);
    }
  ctl::Rebuild();
  REXLOG_INFO("[controls] player {} reset to defaults", player + 1);
}

// Binds `button` to an action. An action that had the button gets this one's old buttons: every action stays reachable
// (the menu's accept and back too), and the note says what moved.
std::string Bind(int player, const Action& action, uint64_t button) {
  const ctl::ButtonMap map = ctl::GetMap(player);
  const ctl::ButtonMap plain = ctl::DefaultMap(ctl::GetSettings(player).xbox_layout);
  const uint64_t old = map[size_t(action.control)];
  auto write = [&](Control control, uint64_t buttons) {
    Store(Prefix(player) + ctl::ControlSuffix(control),
          buttons == plain[size_t(control)] ? "" : buttons ? ctl::ButtonsText(buttons, ", ") : "NONE");
  };
  std::string moved;
  for (const Action& other : kActions) {
    if (&other == &action || other.control == Control::kCount || !(map[size_t(other.control)] & button)) continue;
    const uint64_t left = map[size_t(other.control)] & ~button;
    write(other.control, left ? left : old & ~button);
    moved = other.name;
  }
  write(action.control, button);
  ctl::Rebuild();
  REXLOG_INFO("[controls] player {}: {} = {}{}", player + 1, action.name, ctl::ButtonsText(button),
              moved.empty() ? "" : " (swapped with " + moved + ")");
  return moved.empty() ? std::string() : "Swapped with " + moved + ".";
}

void Focus(int row) {
  s.focus = std::clamp(row, 0, int(kSettingCount) + kActionCount - 1);
  s.scroll_to_focus = true;
  s.notice.clear();
}

void OpenCapture(Modal modal) {
  s.modal = modal;
  s.capture_ready = false;
  s.capture_pad = -1;
  s.capture_seen = s.capture_first = 0;
  s.capture_back_since = 0.0;
  s.capture_error.clear();
  s.capture_opened = ImGui::GetTime();
  ++s.captures;
}

void Activate() {
  if (s.focus >= kSettingCount) {
    const Action& a = kActions[s.focus - kSettingCount];
    if (a.control == Control::kCount) s.notice = "The sticks cannot be changed.";
    else OpenCapture(Modal::kCaptureBinding);
    return;
  }
  const ctl::Settings now = ctl::GetSettings(s.player);
  switch (s.focus) {
    case kPlayer: s.player = (s.player + 1) % ctl::kPlayers; break;
    case kXbox: SetSwitch(s.player, "xbox_layout", !now.xbox_layout); break;
    case kSideways:
      if (now.sideways) SetSwitch(s.player, "joycon_sideways", false);
      else s.modal = Modal::kConfirmSideways;
      break;
    case kSidewaysStick:
      if (now.sideways_stick) SetSwitch(s.player, "joycon_sideways_stick", false);
      else s.modal = Modal::kConfirmStick;
      break;
    case kThrottle: SetSwitch(s.player, "right_stick_throttle", !now.stick_throttle); break;
    case kHotkey: OpenCapture(Modal::kCaptureHotkey); break;
    case kRumble:
      if (const size_t at = RumbleAt(kRumble); at != size_t(-1)) blur::GameMenuDialog::Instance()->ConfigChange(at, 1);
      break;
    case kRumbleStrength:  // Left and Right move between the columns, so A steps: 20, 40 ... 100 %, then 0 %
      if (const size_t at = RumbleAt(kRumbleStrength); at != size_t(-1)) {
        const int now_at = std::atoi(rex::cvar::GetFlagByName(kRumbleKeys[1]).c_str());
        blur::GameMenuDialog::Instance()->ConfigSet(at, now_at >= 100 ? 0 : (now_at / 20 + 1) * 20 / blur::kRumbleStep);
      }
      break;
    case kReset:
      ResetPlayer(s.player);
      s.notice = "Player " + std::to_string(s.player + 1) + "'s settings and bindings are the defaults again.";
      break;
  }
}

// ---- The parts both screens share ----
void Backdrop(const Canvas& c, const ImGuiIO& io, float alpha) {
  c.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, Rgb(0x130D0B, alpha));
}
void Header(const Canvas& c, const char* path, const char* title, float title_px, float alpha) {
  c.Box(39, 33, 1202, 81, Rgb(kCharcoal, alpha), Rgb(kBorder, alpha));
  c.Fill(39, 33, 7, 81, Rgb(kAmber), 2.0f);
  for (int i = 0; i < 7; ++i) {
    const float x = 62.0f + 11.0f * float(i);
    c.dl->AddQuadFilled(c.At(x, 46), c.At(x + 5, 46), c.At(x, 56), c.At(x - 5, 56), Rgb(kAmber));
  }
  c.Text(140, 59, path, 13, kAmber, {1, 1.2f});
  c.Text(61, 97, title, title_px, kCream, {2, 0.0f, true});
  c.Box(464, 56, 173, 39, Rgb(kCharcoal, 0.94f), Rgb(kBorder, 0.94f));
  c.Glyph(ctl::MenuButton(Control::kLB), 469, 54, 0.65f, kCream);
  c.Text(517, 81, "Previous", 15, kCream, {1});
  c.Box(647, 56, 145, 39, Rgb(kCharcoal, 0.94f), Rgb(kBorder, 0.94f));
  c.Glyph(ctl::MenuButton(Control::kRB), 653, 54, 0.65f, kCream);
  c.Text(701, 81, "Next", 15, kCream, {1});
  for (int i = 0; i < 2; ++i) {
    const bool on = s.pro == (i == 1);
    const float x = i ? 1068.0f : 913.0f;
    c.Box(x, 70, 145, 30, Rgb(on ? kAmber : 0x252125), Rgb(on ? kAmber : 0x89785A), 3.0f);
    c.Text(x + 72.5f, 90, i ? "PRO CONTROLLER" : "JOY-CON PAIR", 13, on ? kCharcoal : kCream, {1}, 0.5f);
  }
}
// The amber button at the bottom right.
void ActionButton(const Canvas& c, float y, const char* text) {
  c.Fill(981, y, 259, 38, Rgb(kAmber), 3.0f);
  c.Glyph(ConfirmGlyph(), 987, y - 2, 0.65f, kCharcoal);
  c.Text(1038, y + 25, text, 16, kCharcoal, {1});
}
void ScrollBar(const Canvas& c, float x, float y, float h, float scroll, float view, float content) {
  if (content <= view + 0.5f) return;
  c.Fill(x, y, 4, h, Rgb(0x2B2726), 2.0f);
  const float bar = std::max(24.0f, h * view / content);
  c.Fill(x, y + (h - bar) * std::clamp(scroll / (content - view), 0.0f, 1.0f), 4, bar, Rgb(kAmber), 2.0f);
}
void SwitchTab() {
  s.pro = !s.pro;
  REXLOG_INFO("[controls] {} shown", s.pro ? "PRO CONTROLLER" : "JOY-CON PAIR");
}

struct ListRow {
  int action;  // -1: a group's heading
  Group group;
  float y, h;
};
std::vector<ListRow> ListRows(float* height) {
  std::vector<ListRow> rows;
  float y = 0.0f;
  for (int i = 0; i < kActionCount; ++i) {
    if (!i || kActions[i].group != kActions[i - 1].group) {
      rows.push_back({-1, kActions[i].group, y, 20.0f});
      y += 24.0f;
    }
    rows.push_back({i, kActions[i].group, y, 23.0f});
    y += 26.0f;
    if (i + 1 < kActionCount && kActions[i + 1].group != kActions[i].group) y += 1.0f;
  }
  *height = y;
  return rows;
}

// What a setting does, in the details panel.
std::vector<std::string> SettingText(int row) {
  switch (row) {
    case kPlayer: return {"Choose whose controls to view and change.", "Each player keeps their own settings", "and bindings."};
    case kXbox: return {"On: the face buttons go by their place,", "as on an Xbox 360 controller.", "Off: they go by their letter."};
    case kSideways: return {"For one Joy-Con held sideways.", "Likely incompatible with this game:", "it has too few buttons."};
    case kSidewaysStick: return {"Turns the stick for the sideways grip.", "It has an effect only while", "Joy-Con sideways is on."};
    case kThrottle:
      return {"Push the right stick right to accelerate.", "Full right is full throttle. Halfway is half.",
              "The right stick no longer moves the camera.", "ZR still accelerates fully."};
    case kHotkey:
      return {"Hold these buttons together in a race to", "open the Options page.", "Three buttons at least."};
    case kRumble: return {"The controller shakes in crashes and takedowns.", "For every player."};
    case kRumbleStrength:
      return {"How strongly the controller shakes.", "It buzzes once when you change it.", "For every player. No effect while Rumble is off."};
    default: return {"Resets this player's settings, bindings and", "hotkey, and the rumble settings.", "Other players keep theirs."};
  }
}

// ---- 2026-12-29 (0.2.0): the same screens in the game's own look (burnout_menu_style.h, the owner's pictures 15 to
// 15h). What the page does, its rows and its boxes are those above and below; only the drawing is here. The plain
// screens stay for a game whose art is not the one expected. These screens name the Switch's own buttons always; the
// prompts follow 360 ICONS.
namespace ms = burnout::menu_style;
bool g_styled = false;
std::vector<float> g_prompt_starts;  // of the prompts last drawn

std::string Upper(std::string text) {
  for (char& ch : text) ch = char(std::toupper(uint8_t(ch)));
  return text;
}
bool TapPrompt(const Canvas& c, size_t i) {
  return i + 1 < g_prompt_starts.size() && Tapped(c, g_prompt_starts[i] - 13, 636, g_prompt_starts[i + 1] - g_prompt_starts[i], 48);
}
// The two layouts' names at the top right, and the taps on them in either look.
int TapTab(const Canvas& c) {  // -1: none, 0 and 1 a layout, 2 the other one
  if (g_styled) return Tapped(c, 750, 98, 196, 44) ? 0 : Tapped(c, 952, 98, 196, 44) ? 1 : Tapped(c, 696, 98, 50, 44) || Tapped(c, 1152, 98, 50, 44) ? 2 : -1;
  return Tapped(c, 464, 56, 173, 39) || Tapped(c, 647, 56, 145, 39) ? 2 : Tapped(c, 913, 70, 145, 30) ? 0 : Tapped(c, 1068, 70, 145, 30) ? 1 : -1;
}

ms::Page BeginPage(const Canvas& c, const char* subtitle, float dim, const std::vector<ms::Prompt>& prompts) {
  ms::Page p(c.dl, ImGui::GetIO().DisplaySize);
  p.Backdrop(dim);
  p.Title("CONTROLS", subtitle);
  for (int i = 0; i < 2; ++i) {
    const bool on = s.pro == (i == 1);
    const float x = i ? 1050.0f : 848.0f;
    if (on) p.Brush(x, 120, 196, 38, IM_COL32(0xB8, 0x92, 0x1A, 255), 0.95f);
    p.Text(i ? "PRO CONTROLLER" : "JOY-CON PAIR", x, 111, 17, {.colour = on ? ms::kWhite : ms::kGrey, .align = ms::Align::kCentre});
  }
  p.Button("LB", 704, 107, 26);
  p.Button("RB", 1160, 107, 26);
  g_prompt_starts = p.Prompts(prompts, 652, 1110);
  return p;
}

// A symbol about its middle, with the dark edge of the menus' letters.
void Symbol(const Canvas& c, const std::string& name, float x, float y, float size, uint32_t rgb) {
  for (int i = 0; i < 8; ++i)
    c.Glyph(name, x - size / 2 + 1.6f * std::cos(float(i) * 0.7854f), y - size / 2 + 1.6f * std::sin(float(i) * 0.7854f), size / 64, 0x0A0806);
  c.Glyph(name, x - size / 2, y - size / 2, size / 64, rgb);
}
// Several of them, ending at `right`, or about it.
void Symbols(const Canvas& c, const ms::Page& p, uint64_t buttons, float right, float y, float size, uint32_t rgb, const char* between, bool centre = false) {
  std::vector<std::string> names;
  const std::string all = ctl::ButtonsText(buttons, " ");
  for (size_t from = 0; from < all.size();) {
    const size_t to = std::min(all.find(' ', from), all.size());
    names.push_back(all.substr(from, to - from));
    from = to + 1;
  }
  const float cap = size * 0.42f, gap = p.Width(between, cap) + 4, width = float(names.size()) * size + float(names.size() - 1) * gap;
  float x = centre ? right - width / 2 : right - width;
  for (size_t i = 0; i < names.size(); ++i, x += size + gap) {
    if (i) p.Text(between, x - gap / 2, y - cap / 2, cap, {.colour = ms::kCream, .align = ms::Align::kCentre});
    Symbol(c, names[i], x + size / 2, y, size, rgb);
  }
}

// The controller shown: where each button of it is when it is drawn `h` high, its top at `y`, its middle at `cx`.
struct PadShape {
  float cx, y, h, k, x0, x1, right_x;
  PadShape(float cx_, float y_, float h_) : cx(cx_), y(y_), h(h_) {
    if (s.pro) k = h / 446, x0 = cx - 317 * k, x1 = x0 + 635 * k, right_x = x0;
    else k = h / 543, x0 = cx - 211 * k, right_x = cx + 17 * k, x1 = right_x + 195 * k;
  }
  void Draw(const Canvas& c, bool little) const {
    if (s.pro) return c.Image(little ? "pro_small" : "pro", x0, y, 635 * k, h);
    c.Image(little ? "joycon_left_small" : "joycon_left", x0, y, 194 * k, h);
    c.Image(little ? "joycon_right_small" : "joycon_right", right_x, y, 195 * k, h);
  }
  bool At(const std::string& name, ImVec2* at) const {
    static const struct {
      const char *name, *also;
      ImVec2 joycon, pro;
      bool right;
    } kPlaces[] = {{"LS", "LSTICK", {95, 141}, {145, 136}, false}, {"MINUS", "", {148, 60}, {240, 89}, false}, {"ZL", "", {60, 14}, {128, 24}, false},
                   {"L", "", {22, 42}, {74, 58}, false},           {"UP", "", {95, 249}, {221, 190}, false},   {"LEFT", "", {53, 289}, {191, 221}, false},
                   {"RIGHT", "", {137, 289}, {252, 221}, false},   {"DOWN", "", {95, 329}, {221, 252}, false}, {"X", "", {99, 102}, {482, 95}, true},
                   {"A", "", {141, 141}, {531, 136}, true},        {"Y", "", {57, 141}, {433, 136}, true},     {"B", "", {99, 181}, {482, 178}, true},
                   {"PLUS", "", {46, 60}, {394, 89}, true},        {"ZR", "", {135, 14}, {505, 24}, true},     {"R", "", {174, 42}, {560, 58}, true},
                   {"RS", "RSTICK", {99, 289}, {400, 222}, true}};
    for (const auto& place : kPlaces)
      if (name == place.name || name == place.also) {
        const ImVec2 v = s.pro ? place.pro : place.joycon;
        *at = ImVec2((place.right ? right_x : x0) + v.x * k, y + v.y * k);
        return true;
      }
    return false;  // SL and SR: on the rails, not to be seen here
  }
};

struct Call {
  std::string glyph, text;
  bool bound;
};
void DrawOverlayStyled(const Canvas& c, const std::vector<Call>& left, const std::vector<Call>& right) {
  const ms::Page p = BeginPage(c, "NINTENDO SWITCH", 0.5f, {{"Previous / Next", {"LB", "RB"}}, {"Back", {"B"}}, {"View All Bindings", {"A"}}});
  p.Strip(392, 412, 10, 1270);
  const PadShape pad = s.pro ? PadShape(640, 262, 268) : PadShape(640, 226, 336);
  pad.Draw(c, false);
  const float ex = s.pro ? 8.0f : 26.0f;
  auto lead = [&](const std::vector<ImVec2>& points) {
    std::vector<ImVec2> px;
    for (const ImVec2& q : points) px.push_back(c.At(q.x, q.y));
    c.dl->AddPolyline(px.data(), int(px.size()), IM_COL32(8, 6, 4, 230), 0, 6.0f * c.scale);
    c.dl->AddCircleFilled(px[0], 6.5f * c.scale, IM_COL32(8, 6, 4, 230), 20);
    c.dl->AddPolyline(px.data(), int(px.size()), ms::kYellow, 0, 2.6f * c.scale);
    c.dl->AddCircleFilled(px[0], 4.5f * c.scale, ms::kYellow, 20);
  };
  for (int side = 0; side < 2; ++side) {
    const std::vector<Call>& calls = side ? right : left;
    const float top = side ? 226.0f : 246.0f, widest = side ? 58.0f : 90.0f;
    const float step = calls.size() > 1 ? std::min(widest, (516.0f - top) / float(calls.size() - 1)) : widest;
    const float h = std::min(42.0f, step - 3), cap = std::min(18.0f, h * 0.45f);
    for (int pass = 0; pass < 2; ++pass)  // the lines first, under every row
      for (size_t i = 0; i < calls.size(); ++i) {
        const Call& call = calls[i];
        const float y = top + float(i) * step, x = side ? 918.0f : 64.0f;
        if (pass) {
          p.Dark(x + 146, y, 292, h);
          if (!call.glyph.empty()) Symbol(c, call.glyph, x + 26, y, std::min(36.0f, h), call.bound ? 0xF3D9A6 : 0xA9A39A);
          p.Text(call.text, x + 54, y - cap / 2, cap, {.colour = call.bound ? ms::kOrange : ms::kGrey, .max_w = 232});
          continue;
        }
        ImVec2 at;
        if (call.glyph.empty() || !pad.At(call.glyph, &at)) continue;
        if (!side && call.glyph == "PLUS") {  // from the other half: over the controller
          lead({at, {at.x, 214}, {392, 214}, {378, y}, {362, y}});
        } else if (!side) {
          lead({at, {pad.x0 - ex, at.y}, {pad.x0 - ex - 18, y}, {362, y}});
        } else {
          std::vector<ImVec2> path{at};
          float hy = at.y;
          if (call.glyph == "Y") hy = pad.y + (s.pro ? 157 : 161) * pad.k, path.push_back({at.x + hy - at.y, hy});  // between A and B
          path.insert(path.end(), {{pad.x1 + ex, hy}, {pad.x1 + ex + 18, y}, {912, y}});
          lead(path);
        }
      }
  }
  p.Text("One Joy-Con pair per player. Up to two pairs.", 84, 560, 14, {.colour = ms::kCream});
  p.Text("Full-size controller supported.", 1196, 560, 14, {.colour = ms::kCream, .align = ms::Align::kRight});
}

ImVec2 StyledSettingAt(int row) { return {row % 2 ? 650.0f : 66.0f, 214.0f + 23.0f * float(row / 2)}; }  // five rows in the board's height
void SettingsStyled(const Canvas& c, const ms::Page& p, bool active) {
  const ctl::Settings now = ctl::GetSettings(s.player);
  p.Shade(22, 176, 1236, 144, 0.66f);
  p.YellowLine(640, 177, 1216);
  p.YellowLine(640, 319, 1216);
  p.Text("PLAYER SETTINGS", 72, 182, 14, {.colour = ms::kYellow});
  const float w = 562;
  if (s.focus < kSettingCount) {
    const ImVec2 at = StyledSettingAt(s.focus);
    p.Selected(at.x + w / 2, at.y, w + 24, 25);
  }
  for (int row = 0; row < kSettingCount; ++row) {
    const ImVec2 at = StyledSettingAt(row);
    const bool focus = s.focus == row;
    if (!focus) p.Dark(at.x + w / 2, at.y, w, 21);
    p.Text(Upper(kSettingNames[row]), at.x + 38, at.y - 8, 16, {.colour = focus ? ms::kWhite : ms::kOrange, .max_w = 300});
    const float right = at.x + w - 46;
    if (active && row != kPlayer && Tapped(c, at.x, at.y - 12, w, 24)) Focus(row), Activate();
    if (row == kPlayer) {
      for (int i = 0; i < ctl::kPlayers; ++i) {
        const float x = right - 98 + float(i) * 34;
        const bool on = i == s.player;
        if (on) p.Brush(x, at.y, 34, 20, ms::kOrange, 1.0f);
        p.Text("P" + std::to_string(i + 1), x, at.y - 7, 14, {.colour = on ? ms::kWhite : ms::kGrey, .align = ms::Align::kCentre});
        if (active && Tapped(c, x - 17, at.y - 12, 34, 24)) Focus(kPlayer), s.player = i;
      }
    } else if (row == kHotkey) {
      Symbols(c, p, now.options_combo, right + 42, at.y, ctl::ButtonCount(now.options_combo) > 5 ? 17.0f : 22.0f, focus ? 0xF6C21C : 0xF3D9A6, "+");
    } else if (row == kRumbleStrength) {
      p.Text(RumbleValue(row), right, at.y - 8, 16, {.colour = focus ? ms::kWhite : RumbleOn() ? ms::kCream : ms::kGrey, .align = ms::Align::kCentre});
    } else if (row == kReset) {
      p.Text("RESET", right, at.y - 8, 16, {.colour = ms::kYellow, .align = ms::Align::kCentre});
    } else {
      const bool on = row == kXbox ? now.xbox_layout : row == kSideways ? now.sideways : row == kSidewaysStick ? now.sideways_stick : row == kRumble ? RumbleOn() : now.stick_throttle;
      p.Wheel(on ? ms::kWheelGold : ms::kWheelBronze, at.x + 8, at.y - 10, 20);
      p.Text(on ? "ON" : "OFF", right, at.y - 8, 16, {.colour = focus ? ms::kWhite : ms::kCream, .align = ms::Align::kCentre});
    }
  }
}

void ListStyled(const Canvas& c, const ms::Page& p, bool active) {
  constexpr float kTop = 330, kStep = 26.5f;
  constexpr int kVisible = 9;
  const ctl::ButtonMap map = ctl::GetMap(s.player);
  p.Shade(22, kTop, 767, 292, 0.66f);
  p.YellowLine(405, kTop + 1, 747);
  p.YellowLine(405, kTop + 291, 747);
  p.Text("ACTION", 72, kTop + 8, 13, {.colour = ms::kYellow});
  p.Text("CURRENT INPUT", 664, kTop + 8, 13, {.colour = ms::kYellow, .align = ms::Align::kCentre});
  float unused = 0.0f;
  const std::vector<ListRow> rows = ListRows(&unused);
  int first = int(s.list_scroll), chosen = 0;  // (here a count of rows)
  for (int i = 0; i < int(rows.size()); ++i)
    if (rows[size_t(i)].action == s.focus - kSettingCount) chosen = i;
  if (s.focus < kSettingCount) chosen = 0;
  const int above = chosen && rows[size_t(chosen - 1)].action < 0 ? chosen - 1 : chosen;  // with its heading
  first = std::clamp(std::clamp(first, chosen - kVisible + 1, above), 0, std::max(0, int(rows.size()) - kVisible));
  s.list_scroll = float(first);
  if (s.focus >= kSettingCount) p.Selected(400, kTop + 41 + float(chosen - first) * kStep, 700, kStep);
  for (int i = first; i < int(rows.size()) && i < first + kVisible; ++i) {
    const ListRow& r = rows[size_t(i)];
    const float y = kTop + 41 + float(i - first) * kStep;
    if (r.action < 0) {
      p.Brush(400, y, 676, 24, IM_COL32(0xB8, 0x89, 0x0F, 255), 0.95f);
      p.Text(kGroupNames[int(r.group)], 76, y - 6, 13);
      continue;
    }
    const Action& a = kActions[r.action];
    const bool focus = s.focus == kSettingCount + r.action;
    if (!focus) p.Dark(400, y, 676, kStep - 3);
    p.Text(Upper(a.name), 82, y - 8, 16, {.colour = focus ? ms::kWhite : ms::kOrange, .max_w = 420});
    const uint32_t ink = focus ? 0xF6C21C : 0xF3D9A6;
    if (a.stick) Symbol(c, a.stick, 664, y, 25, ink);
    else if (const uint64_t bound = BoundTo(map, a)) Symbols(c, p, bound, 664, y, focus ? 28.0f : 25.0f, ink, "OR", true);
    else p.Text("NOT BOUND", 664, y - 7, 14, {.colour = ms::kGrey, .align = ms::Align::kCentre});
    if (active && Tapped(c, 62, y - kStep / 2, 676, kStep)) {
      Focus(kSettingCount + r.action);
      if (focus) Activate();
    }
  }
  p.Fill(750, kTop + 30, 5, 250, IM_COL32(0, 0, 0, 153));
  p.Fill(750, kTop + 30 + 250 * float(first) / float(rows.size()), 5, 250 * float(kVisible) / float(rows.size()), ms::kOrange);
}

// What a button does in a race, on a map.
std::string DoesNow(const ctl::ButtonMap& map, uint64_t button) {
  for (const Action& a : kActions)
    if (BoundTo(map, a) & button) return Upper(std::string(a.name).substr(0, std::string_view(a.name).find(" /")));
  return "NOTHING";
}
void DetailsStyled(const Canvas& c, const ms::Page& p) {
  constexpr float X = 810, W = 404, kTop = 330;
  const std::string who = "P" + std::to_string(s.player + 1);
  p.Shade(764, kTop, 494, 292, 0.66f);
  p.YellowLine(1011, kTop + 1, 474);
  p.YellowLine(1011, kTop + 291, 474);
  const ctl::ButtonMap map = ctl::GetMap(s.player);
  if (s.focus >= kSettingCount) {
    const Action& a = kActions[s.focus - kSettingCount];
    p.Text(who + " / SELECTED ACTION", X, kTop + 14, 14, {.colour = ms::kYellow});
    p.Text(Upper(a.name), X, kTop + 40, 25, {.max_w = W});
    const PadShape pad(1011, kTop + 74, 128);
    pad.Draw(c, true);
    const uint64_t bound = BoundTo(map, a);
    const std::string names = a.stick ? a.stick : ctl::ButtonsText(bound, " ");
    for (size_t from = 0; from < names.size();) {
      const size_t to = std::min(names.find(' ', from), names.size());
      if (ImVec2 at; pad.At(names.substr(from, to - from), &at)) {
        c.dl->AddCircle(c.At(at.x, at.y), 11 * c.scale, IM_COL32(10, 8, 6, 255), 28, 6 * c.scale);
        c.dl->AddCircle(c.At(at.x, at.y), 11 * c.scale, ms::kYellow, 28, 3.4f * c.scale);
      }
      from = to + 1;
    }
    p.YellowLine(1011, kTop + 214, W + 20);
    p.Text("CURRENT INPUT", X, kTop + 228, 16, {.colour = ms::kOrange});
    if (a.stick) Symbol(c, a.stick, X + W - 24, kTop + 236, 40, 0xF6C21C);
    else if (bound) Symbols(c, p, bound, X + W - 4, kTop + 236, ctl::ButtonCount(bound) > 3 ? 28.0f : 40.0f, 0xF6C21C, "OR");
    else p.Text("NOT BOUND", X + W, kTop + 228, 16, {.colour = ms::kGrey, .align = ms::Align::kRight});
    const bool note = !s.notice.empty();
    p.Paragraph(note ? s.notice : "Changing a binding applies to the selected player.", X, kTop + 257, 13, W, {.colour = note ? ms::kYellow : ms::kCream}, 1);
    return;
  }
  p.Text(who + " / PLAYER SETTING", X, kTop + 13, 14, {.colour = ms::kYellow});
  p.Text(Upper(kSettingNames[s.focus]), X, kTop + 36, 25, {.max_w = W});
  const ctl::Settings now = ctl::GetSettings(s.player);
  // What each button does with the setting off and on, the one in use marked.
  struct Line {
    const char* glyph;
    std::string off, on;
  };
  std::vector<Line> lines;
  bool on = false;
  if (s.focus == kXbox) {
    on = now.xbox_layout;
    // The player's own bindings stay in both; the rest is the layout's.
    const ctl::ButtonMap plain = ctl::DefaultMap(on), other = ctl::DefaultMap(!on);
    ctl::ButtonMap swapped = map;
    for (size_t i = 0; i < map.size(); ++i)
      if (map[i] == plain[i]) swapped[i] = other[i];
    for (const auto& [glyph, button] : {std::pair<const char*, uint64_t>{"A", btn::kA}, {"B", btn::kB}, {"X", btn::kX}, {"Y", btn::kY}})
      lines.push_back({glyph, DoesNow(on ? swapped : map, button), DoesNow(on ? map : swapped, button)});
  } else if (s.focus == kThrottle) {
    on = now.stick_throttle;
    const std::string zr = DoesNow(map, btn::kZR);
    lines = {{"RS", "CAMERA", "ACCELERATE"}, {"ZR", zr, zr}};
  } else if (s.focus == kSideways) {
    on = now.sideways;
    lines = {{"SL", DoesNow(map, btn::kSL), DoesNow(map, btn::kZL)}, {"SR", DoesNow(map, btn::kSR), DoesNow(map, btn::kZR)}};
  } else if (s.focus == kSidewaysStick) {
    on = now.sideways_stick;
    lines = {{"LS", "AS IT IS BUILT", "TURNED A QUARTER"}};
  }
  float y = kTop + 88;
  if (!lines.empty()) {
    const float step = lines.size() > 2 ? 29.0f : 36.0f, a = X + 168, b = X + 322;
    p.Fill((on ? b : a) - 76, y - 17, 152, 30 + step * float(lines.size()), IM_COL32(240, 164, 40, 51));
    for (int i = 0; i < 2; ++i) {
      const float x = i ? b : a;
      const bool used = on == (i == 1);
      p.Wheel(i ? ms::kWheelGold : ms::kWheelBronze, x - 52, y - 13, 26);
      p.Text(std::string(i ? "ON" : "OFF") + (used ? ": NOW" : ""), x - 18, y - 8, 16, {.colour = used ? ms::kWhite : ms::kGrey});
    }
    y += 31;
    for (const Line& line : lines) {
      Symbol(c, line.glyph, X + 40, y, 30, 0xF3D9A6);
      const auto cell = [&](const std::string& text, float x) {
        p.Text(text, x, y - 7, 14, {.colour = line.off == line.on ? ms::kCream : ms::kYellow, .align = ms::Align::kCentre, .max_w = 146});
      };
      cell(line.off, a), cell(line.on, b);
      y += step;
    }
  } else if (s.focus == kHotkey) {
    Symbols(c, p, now.options_combo, 1011, y + 24, ctl::ButtonCount(now.options_combo) > 5 ? 34.0f : 48.0f, 0xF6C21C, "+", true);
    y += 66;
  } else {
    if (s.focus == kRumble || s.focus == kRumbleStrength) p.Text(RumbleValue(s.focus), X, y - 6, 18, {.colour = ms::kOrange});
    if (s.focus == kPlayer) p.Text("PLAYER " + std::to_string(s.player + 1), X, y - 6, 18, {.colour = ms::kOrange});
    y += 26;
  }
  std::string text;
  for (const std::string& line : SettingText(s.focus)) text += (text.empty() ? "" : " ") + line;
  const bool note = !s.notice.empty();
  p.Paragraph(note ? s.notice : text, X, std::max(y + 2, kTop + (lines.size() > 2 ? 232.0f : 200.0f)), lines.size() > 2 ? 13.0f : 14.0f, W, {.colour = note ? ms::kYellow : ms::kWhite},
              lines.size() > 2 ? 3 : 4);
}

void DrawBindingsStyled(const Canvas& c, bool active) {
  const char* change = s.focus >= kSettingCount ? "Change Binding" : s.focus == kPlayer ? "Next Player" : s.focus == kHotkey ? "Change Hotkey" : s.focus == kReset ? "Reset" : s.focus == kRumbleStrength ? "Change Strength" : "Toggle Setting";
  const ms::Page p = BeginPage(c, "CONTROLLER BINDINGS", 0.5f, {{"Previous / Next", {"LB", "RB"}}, {"Back", {"B"}}, {change, {"A"}}});
  SettingsStyled(c, p, active);
  ListStyled(c, p, active);
  DetailsStyled(c, p);
}

// The band of a box over the dimmed page, 684 wide from x 298.
ms::Page BeginBox(const Canvas& c, float h) {
  const ImGuiIO& io = ImGui::GetIO();
  c.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(6, 5, 4, 168));
  ms::Page p(c.dl, io.DisplaySize);
  p.Shade(-60, 236, 1400, h, 0.94f);
  p.YellowLine(640, 236, 1000);
  p.YellowLine(640, 236 + h, 1000);
  return p;
}
void ConfirmStyled(const Canvas& c, bool stick, bool enable) {
  const ms::Page p = BeginBox(c, 220);
  p.Text(stick ? "ENABLE JOY-CON SIDEWAYS STICK?" : "ENABLE JOY-CON SIDEWAYS?", 640, 270, 30, {.align = ms::Align::kCentre, .max_w = 660});
  p.Text("Single Joy-Con play is likely incompatible", 640, 322, 17, {.align = ms::Align::kCentre});
  p.Text("with this game. It has too few buttons.", 640, 349, 17, {.align = ms::Align::kCentre});
  p.Brush(enable ? 778 : 494, 410, 250, 42, IM_COL32(0xB8, 0x92, 0x1A, 255), 0.98f);
  p.Text("CANCEL", 494, 399, enable ? 20.0f : 22.0f, {.colour = enable ? ms::kOrange : ms::kWhite, .align = ms::Align::kCentre});
  p.Text("ENABLE ANYWAY", 778, 399, enable ? 22.0f : 20.0f, {.colour = enable ? ms::kWhite : ms::kOrange, .align = ms::Align::kCentre});
}
void CaptureStyled(const Canvas& c, const std::string& title, bool hotkey, float cancel, uint64_t shown, bool pressed) {
  const ms::Page p = BeginBox(c, 246);
  p.Text(hotkey ? "CHANGE HOTKEY" : "CHANGE BINDING", 640, 260, 16, {.colour = ms::kYellow, .align = ms::Align::kCentre});
  p.YellowLine(640, 290, 500);
  p.Text(title, 640, 306, 30, {.align = ms::Align::kCentre, .max_w = 660});
  const bool refused = !s.capture_error.empty();
  p.Text(refused ? s.capture_error : hotkey ? "Hold at least three buttons together, then let go." : "Press the new input on the active controller.", 640, 354, 17,
         {.colour = refused ? ms::kYellow : ms::kWhite, .align = ms::Align::kCentre, .max_w = 900});
  p.Button("B", 358, 412, 32);
  p.Text("HOLD TO CANCEL", 402, 418, 17);
  p.Progress(402, 444, 150, cancel, 7);
  if (!hotkey) p.Text(pressed ? "NEW" : "NOW", 838, 418, 16, {.colour = ms::kGrey, .align = ms::Align::kRight});
  const int n = ctl::ButtonCount(shown);
  if (shown) Symbols(c, p, shown, hotkey ? 960 : 884, 428, n > 4 ? 34.0f : n > 3 ? 44.0f : hotkey ? 54.0f : 60.0f, 0xF6C21C, hotkey ? "+" : "OR", !hotkey);
  else p.Text("NOT BOUND", 860, 418, 16, {.colour = ms::kCream});
}

// ---- The Race Overlay ----
bool DrawOverlay(Canvas c, const ImGuiIO& io, const Keys& k, bool active) {
  constexpr float kTop = 130.0f, kView = 481.0f;
  const ctl::ButtonMap map = ctl::GetMap(s.player);
  // What each button does: the game's actions in their order, then the others'.
  auto actions_of = [&](uint64_t button) {
    std::string text;
    for (int pass = 0; pass < 2; ++pass)
      for (const Action& a : kActions)
        if (a.on_overlay == (pass == 0) && (BoundTo(map, a) & button) && (pass == 0 || text.empty()))
          text += (text.empty() ? "" : " + ") + std::string(a.name);
    return text;
  };
  // Below the design's callouts: the game's actions on other buttons, the right stick's throttle, and those on none.
  struct Extra {
    const char* glyph;
    std::string text;
    ImVec2 anchor;
    bool right, bound;
  };
  std::vector<Extra> extras;
  for (const ExtraButton& e : kExtraButtons) {
    std::string text;
    for (const Action& a : kActions)
      if (a.on_overlay && (BoundTo(map, a) & e.button)) text += (text.empty() ? "" : " + ") + std::string(a.name);
    if (!text.empty()) extras.push_back({e.glyph, text, s.pro ? e.pro : e.joycon, e.right, true});
  }
  if (IsThrottleStick())
    extras.push_back({"RS", "Accelerate (push right)", s.pro ? ImVec2(691, 341) : ImVec2(731.9f, 358.7f), true, true});
  for (const Action& a : kActions)
    if (a.on_overlay && a.control != Control::kCount && !BoundTo(map, a))
      extras.push_back({"", std::string(a.name) + ": no button", ImVec2(0, 0), false, false});

  if (g_styled) {
    std::vector<Call> left, right;
    for (const Callout& co : Callouts()) {
      const std::string text = co.button ? actions_of(co.button) : std::string("Steer / Aftertouch");
      (co.box.x < 640 ? left : right).push_back({co.glyph, text.empty() ? "NO ACTION" : Upper(text), !text.empty()});
    }
    for (const Extra& e : extras) (e.right ? right : left).push_back({e.glyph, Upper(e.text), e.bound});
    DrawOverlayStyled(c, left, right);
  } else {
  Backdrop(c, io, 0.24f);
  Header(c, "OPTIONS  /  NINTENDO SWITCH", "CONTROLS", 36, 0.93f);
  c.Box(42, kTop, 1196, kView, Rgb(kCharcoal, 0.5f), Rgb(kBorder, 0.5f));
  float left_y = 427.0f, right_y = 473.0f, bottom = 560.0f;
  std::vector<ImVec2> extra_at;
  for (const Extra& e : extras) {
    float& y = e.right ? right_y : left_y;
    extra_at.push_back({e.right ? 928.0f : 63.0f, y});
    bottom = std::max(bottom, y + 34.0f + 17.0f);
    y += 52.0f;
  }
  const float content = bottom + 16.0f - kTop, max_scroll = std::max(0.0f, content - kView);
  if (active) {
    if (k.down) s.overlay_scroll += 52.0f;
    if (k.up) s.overlay_scroll -= 52.0f;
  }
  s.overlay_scroll = std::clamp(s.overlay_scroll, 0.0f, max_scroll);

  // The controller, its leaders and its callouts move together.
  c.dl->PushClipRect(c.At(43, kTop + 1), c.At(1237, kTop + kView - 1), true);
  c.dy = -s.overlay_scroll;
  c.Box(411, 148, 477, 412, Rgb(kCharcoal, 0.47f), Rgb(kBorder, 0.47f));
  if (s.pro) {
    c.Image("pro", 425.35f, 192.35f, 423.14f, 297.12f);
  } else {
    c.Image("joycon_left", 484, 166, 129.6f, 361.8f);
    c.Image("joycon_right", 666, 166, 130.32f, 361.8f);
  }
  auto leader = [&c](const std::vector<ImVec2>& points) {
    std::vector<ImVec2> px;
    for (const ImVec2& p : points) px.push_back(c.At(p.x, p.y));
    c.dl->AddPolyline(px.data(), int(px.size()), Rgb(0x171211), 0, 4.0f * c.scale);
    c.dl->AddPolyline(px.data(), int(px.size()), Rgb(kAmber), 0, 1.5f * c.scale);
    c.dl->AddCircleFilled(px[0], 4.3f * c.scale, Rgb(kCharcoal), 20);
    c.dl->AddCircleFilled(px[0], 3.0f * c.scale, Rgb(kAmber), 20);
  };
  auto box = [&c](ImVec2 at, const char* glyph, const std::string& text, bool bound) {
    c.Box(at.x, at.y, 282, 34, Rgb(kCharcoal, 0.88f), Rgb(kBorder, 0.88f), 2.0f);
    if (glyph[0]) c.Glyph(glyph, at.x + 5, at.y - 2, 0.53f, bound ? kCream : kBorder);
    else c.Line({at.x + 14, at.y + 17}, {at.x + 30, at.y + 17}, Rgb(kAmber), 2.0f);
    float px = 17.0f;  // a text of several actions is made smaller before it would leave the box
    while (px > 12.0f && c.Width(text, px, {1}) > 232.0f) px -= 1.0f;
    c.Text(at.x + 43, at.y + 22, text, px, bound ? kCream : 0x9C8F7D, {1});
  };
  for (const Callout& co : Callouts()) leader(s.pro ? co.pro : co.joycon);
  for (size_t i = 0; i < extras.size(); ++i) {
    const Extra& e = extras[i];
    if (e.anchor.x == 0.0f) continue;
    const float y = extra_at[i].y + 21.0f;
    if (e.right) leader({e.anchor, {830, e.anchor.y}, {905, y}, {928, y}});
    else leader({e.anchor, {430, e.anchor.y}, {390, y}, {345, y}});
  }
  for (const Callout& co : Callouts()) {
    const std::string text = co.button ? actions_of(co.button) : std::string("Steer / Aftertouch");
    box(co.box, co.glyph, text.empty() ? std::string("No action") : text, !text.empty());
  }
  for (size_t i = 0; i < extras.size(); ++i) box(extra_at[i], extras[i].glyph, extras[i].text, extras[i].bound);
  c.dy = 0.0f;
  c.dl->PopClipRect();
  ScrollBar(c, 1228, kTop + 8, kView - 16, s.overlay_scroll, kView, content);

  c.Box(40, 649, 1200, 33, Rgb(kCharcoal, 0.91f), Rgb(kBorder, 0.91f));
  c.Text(55, 671, "One Joy-Con pair per player  /  Up to two pairs", 14, kCream, {1});
  c.Text(735, 671, "Full-size controller supported", 14, kCream, {1}, 1.0f);
  ActionButton(c, 642, "View all bindings");
  }

  if (!active) return true;
  if (const int tab = TapTab(c); k.previous || k.next || tab == 2 || tab == int(!s.pro)) SwitchTab();
  if (k.confirm || (g_styled ? TapPrompt(c, 2) : Tapped(c, 981, 642, 259, 38))) {
    s.screen = Screen::kBindings;
    s.notice.clear();
    REXLOG_INFO("[controls] Controller Bindings (player {})", s.player + 1);
    return true;
  }
  return !(k.back || (g_styled && TapPrompt(c, 1)));
}

// ---- Controller Bindings ----
// The settings: two columns of rows, 31 units apart.
ImVec2 SettingAt(int row) { return {row % 2 ? 647.0f : 61.0f, 154.0f + 31.0f * float(row / 2)}; }

void DrawSettings(const Canvas& c, bool active) {
  const ctl::Settings now = ctl::GetSettings(s.player);
  c.Box(42, 125, 1196, 186, Rgb(kCharcoal, 0.99f), Rgb(kBorder, 0.99f));
  c.Text(61, 148, "PLAYER SETTINGS", 13, kAmber, {1, 1.3f});
  for (int row = 0; row < kSettingCount; ++row) {
    const ImVec2 at = SettingAt(row);
    const bool focus = s.focus == row;
    c.Box(at.x, at.y, 570, 29, Rgb(focus ? 0x43331E : 0x212124), Rgb(focus ? kAmber : 0x575047), 3.0f);
    c.Text(at.x + 14, at.y + 21, kSettingNames[row], 16, kCream, {1});
    if (active && Tapped(c, at.x, at.y, 570, 30) && row != kPlayer) {
      Focus(row);
      Activate();
    }
    if (row == kPlayer) {
      for (int p = 0; p < ctl::kPlayers; ++p) {
        const float x = at.x + 340.0f + 52.0f * float(p);
        const bool on = p == s.player;
        c.Box(x, at.y + 4, 46, 23, Rgb(on ? kAmber : 0x2B2726), Rgb(on ? kAmber : 0x726855), 2.0f);
        c.Text(x + 23, at.y + 20, "P" + std::to_string(p + 1), 13, on ? kCharcoal : kCream, {1}, 0.5f);
        if (active && Tapped(c, x, at.y, 52, 30)) {
          Focus(kPlayer);
          s.player = p;
        }
      }
      continue;
    }
    if (row == kHotkey) {
      const float w = c.Glyphs(now.options_combo, 0, 0, 0.43f, kCream, "+", true);
      c.Glyphs(now.options_combo, at.x + 552.0f - w, at.y + 2, 0.43f, focus ? kAmber : kCream, "+");
      continue;
    }
    const bool on = row == kXbox ? now.xbox_layout : row == kSideways ? now.sideways
                    : row == kSidewaysStick ? now.sideways_stick : row == kThrottle ? now.stick_throttle : row == kRumble && RumbleOn();
    const bool reset = row == kReset;
    c.Box(at.x + 462, at.y + 4, 90, 23, Rgb(reset ? 0x332B24 : on ? kAmber : 0x181719), Rgb(on ? kAmber : 0x74634B), 2.0f);
    c.Text(at.x + 507, at.y + 20, reset ? "RESET" : row == kRumbleStrength ? RumbleValue(row) : on ? "ON" : "OFF", 13, reset ? kAmber : on ? kCharcoal : kSand, {1}, 0.5f);
  }
}

void DrawList(Canvas c, bool active) {
  constexpr float kTop = 354.0f, kView = 268.0f;  // the rows' window, under the column names
  const ctl::ButtonMap map = ctl::GetMap(s.player);
  c.Box(42, 322, 727, 306, Rgb(kCharcoal, 0.99f), Rgb(kBorder, 0.99f));
  c.Text(63, 345, "ACTION", 13, kSand, {1, 1.1f});
  c.Text(650, 345, "CURRENT INPUT", 13, kSand, {1, 1.0f}, 0.5f);
  float height = 0.0f;
  const std::vector<ListRow> rows = ListRows(&height);
  if (s.scroll_to_focus) {
    s.scroll_to_focus = false;
    if (s.focus < kSettingCount) {
      s.list_scroll = 0.0f;
    } else {
      for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].action == s.focus - kSettingCount) {
          const float top = i && rows[i - 1].action < 0 ? rows[i - 1].y : rows[i].y;  // with its heading
          if (top < s.list_scroll) s.list_scroll = top;
          if (rows[i].y + rows[i].h + 4.0f > s.list_scroll + kView) s.list_scroll = rows[i].y + rows[i].h + 4.0f - kView;
        }
    }
  }
  s.list_scroll = std::clamp(s.list_scroll, 0.0f, std::max(0.0f, height - kView));
  c.dl->PushClipRect(c.At(43, kTop), c.At(768, kTop + kView), true);
  c.dy = -s.list_scroll;
  for (const ListRow& r : rows) {
    const float y = kTop + r.y;
    if (y + r.h < kTop + s.list_scroll || y > kTop + kView + s.list_scroll) continue;
    if (r.action < 0) {
      c.Fill(62, y, 685, r.h, Rgb(0x322B22), 2.0f);
      c.Fill(62, y, 3, r.h, Rgb(kAmber));
      c.Text(74, y + 14, kGroupNames[int(r.group)], 12, kAmber, {1, 1.1f});
      continue;
    }
    const Action& a = kActions[r.action];
    const bool focus = s.focus == kSettingCount + r.action;
    c.Box(62, y, 685, r.h, Rgb(focus ? 0x46341F : 0x222124), Rgb(focus ? kAmber : 0x514A42), 2.0f);
    if (focus) c.Fill(62, y, 3, r.h, Rgb(kAmber));
    c.Text(80, y + 16, a.name, 14, kCream, {focus ? 1 : 0});
    const uint32_t ink = focus ? kAmber : kCream;
    if (a.stick) {
      c.Glyph(a.stick, 637, y - 2.5f, 0.43f, ink);
    } else if (const uint64_t bound = BoundTo(map, a)) {
      const float w = c.Glyphs(bound, 0, 0, 0.43f, ink, "or", true);
      c.Glyphs(bound, 650.5f - w * 0.5f, y - 2.5f, 0.43f, ink, "or");
    } else {
      c.Text(650, y + 16, "Not bound", 13, 0x9C8F7D, {}, 0.5f);
    }
    if (active && Tapped(c, 62, y, 685, r.h)) {
      const bool again = focus;
      Focus(kSettingCount + r.action);
      s.scroll_to_focus = false;
      if (again) Activate();
    }
  }
  c.dy = 0.0f;
  c.dl->PopClipRect();
  ScrollBar(c, 756, kTop + 2, kView - 4, s.list_scroll, kView, height);
}

void DrawDetails(const Canvas& c) {
  const std::string who = "P" + std::to_string(s.player + 1);
  c.Box(784, 322, 454, 306, Rgb(kCharcoal, 0.94f), Rgb(kBorder, 0.94f));
  if (s.focus < kSettingCount) {
    const ctl::Settings now = ctl::GetSettings(s.player);
    c.Text(806, 350, who + "  /  PLAYER SETTING", 13, kAmber, {1, 1.1f});
    c.Text(806, 382, kSettingNames[s.focus], 24, kCream, {1});
    float y = 424.0f;
    if (s.focus == kHotkey) {
      c.Glyphs(now.options_combo, 802, 396, 0.64f, kAmber, "+");
      y = 440.0f;
    } else if (s.focus != kReset) {
      const bool on = s.focus == kXbox ? now.xbox_layout : s.focus == kSideways ? now.sideways
                      : s.focus == kSidewaysStick ? now.sideways_stick : s.focus == kRumble ? RumbleOn() : now.stick_throttle;
      c.Text(806, y, s.focus == kRumbleStrength ? RumbleValue(s.focus) : s.focus == kPlayer ? "PLAYER " + std::to_string(s.player + 1) : on ? "ON" : "OFF", 16, kAmber, {1});
    }
    y += 40.0f;
    for (const std::string& line : SettingText(s.focus)) {
      c.Text(806, y, line, 16, kCream);
      y += 30.0f;
    }
    if (!s.notice.empty()) c.Text(806, 612, s.notice, 14, kAmber, {});
    return;
  }
  const Action& a = kActions[s.focus - kSettingCount];
  const ctl::ButtonMap map = ctl::GetMap(s.player);
  c.Text(806, 350, who + "  /  SELECTED ACTION", 13, kAmber, {1, 1.1f});
  c.Text(806, 382, a.name, 24, kCream, {1});
  if (s.pro) {
    c.Image("pro_small", 935.5f, 394, 150.0f, 105.3f);
  } else {
    c.Image("joycon_left_small", 951, 394, 42.7f, 120);
    c.Image("joycon_right_small", 1027, 394, 43.2f, 120);
  }
  c.Line({805, 530}, {1217, 530}, Rgb(kSand, 0.43f), 1.0f);
  c.Text(807, 561, "Current input", 16, kSand);
  if (a.stick) {
    c.Glyph(a.stick, 1138, 537, 0.64f, kCream);
  } else if (const uint64_t bound = BoundTo(map, a)) {
    const float w = c.Glyphs(bound, 0, 0, 0.64f, kCream, "or", true);
    c.Glyphs(bound, 1179.0f - w, 537, 0.64f, kCream, "or");
  } else {
    c.Text(1179, 561, "Not bound", 16, 0x9C8F7D, {}, 1.0f);
  }
  c.Text(807, 602, s.notice.empty() ? std::string("Changing a binding applies to the selected player.") : s.notice, 14,
         s.notice.empty() ? kCream : kAmber);
}

bool DrawBindings(const Canvas& c, const ImGuiIO& io, const Keys& k, bool active) {
  if (active) {
    const int f = s.focus, last = kSettingCount + kActionCount - 1;
    if (f < kSettingCount) {
      if (k.left && f % 2) Focus(f - 1);
      if (k.right && !(f % 2) && f + 1 < kSettingCount) Focus(f + 1);
      if (k.up && f >= 2) Focus(f - 2);
      if (k.down) Focus(f + 2 < kSettingCount ? f + 2 : int(kSettingCount));
    } else {
      if (k.up) Focus(f == kSettingCount ? int(kReset) : f - 1);
      if (k.down && f < last) Focus(f + 1);
    }
    if (const int tab = TapTab(c); k.previous || k.next || tab == 2 || tab == int(!s.pro)) SwitchTab();
    if (k.back || (g_styled ? TapPrompt(c, 1) : Tapped(c, 42, 646, 160, 43))) {  // to the Race Overlay, its layout, player and scroll as they are
      s.screen = Screen::kOverlay;
      Save();
      REXLOG_INFO("[controls] back to the Race Overlay");
    } else if (k.confirm || (g_styled ? TapPrompt(c, 2) : Tapped(c, 981, 648, 255, 38))) {
      Activate();
    }
  }
  if (g_styled) {
    DrawBindingsStyled(c, active && s.modal == Modal::kNone);
    return true;
  }
  Backdrop(c, io, 0.27f);
  Header(c, "OPTIONS  /  CONTROLS", "CONTROLLER BINDINGS", 29, 0.96f);
  DrawSettings(c, active && s.modal == Modal::kNone);
  DrawList(c, active && s.modal == Modal::kNone);
  DrawDetails(c);
  c.Box(42, 646, 1196, 43, Rgb(kCharcoal, 0.94f), Rgb(kBorder, 0.94f));
  c.Glyph(BackGlyph(), 55, 645, 0.66f, kCream);
  c.Text(105, 674, "Back", 16, kCream, {1});
  ActionButton(c, 648, s.focus >= kSettingCount ? "Change binding" : s.focus == kPlayer ? "Next player"
                       : s.focus == kHotkey ? "Change hotkey" : s.focus == kReset ? "Reset" : s.focus == kRumbleStrength ? "Change strength" : "Toggle setting");
  return true;
}

// ---- The boxes over Controller Bindings ----
void DrawConfirm(const Canvas& c, const ImGuiIO& io, const Keys& k, bool active) {
  // Cancel is the choice the box opens on: A takes it, and Enable anyway is chosen with Right first.
  static bool enable = false;
  static Modal shown = Modal::kNone;
  static int shown_frame = -1;
  if (shown != s.modal || ImGui::GetFrameCount() > shown_frame + 1) enable = false;
  shown = s.modal;
  shown_frame = ImGui::GetFrameCount();
  const bool stick = s.modal == Modal::kConfirmStick;
  if (active) {
    if (k.left) enable = false;
    if (k.right) enable = true;
  }
  if (g_styled) {
    ConfirmStyled(c, stick, enable);
  } else {
  c.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, Rgb(kCharcoal, 0.64f));
  c.Box(298, 251, 684, 218, Rgb(kCharcoal), Rgb(kBorder), 6.0f);
  c.Fill(298, 251, 684, 4, Rgb(kAmber));
  c.Text(327, 298, stick ? "Enable Joy-Con sideways stick?" : "Enable Joy-Con sideways?", 27, kCream, {1});
  c.Text(327, 344, "Single Joy-Con play is likely incompatible with this game.", 18, kCream);
  auto choice = [&c](float x, float w, const std::string& glyph, const char* text, bool on) {
    c.Box(x, 393, w, 38, Rgb(on ? kAmber : 0x252125), Rgb(on ? kAmber : 0x89785A), 3.0f);
    c.Glyph(glyph, x + 6, 391, 0.65f, on ? kCharcoal : kCream);
    c.Text(x + 57, 418, text, 16, on ? kCharcoal : kCream, {1});
  };
  choice(327, 170, enable ? BackGlyph() : ConfirmGlyph(), "Cancel", !enable);
  choice(723, 225, enable ? ConfirmGlyph() : ctl::MenuButton(Control::kRight), "Enable anyway", enable);
  }
  if (!active) return;
  const bool tap_cancel = g_styled ? Tapped(c, 369, 386, 250, 48) : Tapped(c, 327, 393, 170, 38);
  const bool tap_enable = g_styled ? Tapped(c, 653, 386, 250, 48) : Tapped(c, 723, 393, 225, 38);
  if (tap_enable || (k.confirm && enable)) {
    SetSwitch(s.player, stick ? "joycon_sideways_stick" : "joycon_sideways", true);
    if (stick && !ctl::GetSettings(s.player).sideways) s.notice = "It has no effect until Joy-Con sideways is on.";
    s.modal = Modal::kNone;
  } else if (tap_cancel || k.confirm || k.back) {
    REXLOG_INFO("[controls] {} stays off", stick ? "joycon_sideways_stick" : "joycon_sideways");
    s.modal = Modal::kNone;
  }
}

// The buttons held on one controller, for a capture: the first that is pressed has it until it is let go.
uint64_t CaptureHeld() {
  // controls_test_capture: its part for this capture, pressed from 1 s to 1.8 s (again every 4 s after a refusal).
  if (const std::string script = rex::cvar::GetFlagByName("controls_test_capture"); !script.empty()) {
    std::string part = script;
    for (int i = 1; i < s.captures && !part.empty(); ++i) {
      const size_t bar = part.find('|');
      part = bar == std::string::npos ? std::string() : part.substr(bar + 1);
    }
    part = part.substr(0, part.find('|'));
    const double t = ImGui::GetTime() - s.capture_opened;
    s.capture_pad = 0;
    return part != "hold" && t > 1.0 && t < 1.8 ? ctl::ParseButtons(part) : 0;
  }
#if !REX_PLATFORM_SWITCH
  if (rex::cvar::GetFlagByName("input_live_file").empty()) {  // the PC: the window's own reading of the pad, by place as the Switch's; Escape is the menu's back
    static constexpr std::pair<ImGuiKey, uint64_t> kKeys[] = {
        {ImGuiKey_GamepadFaceRight, btn::kA}, {ImGuiKey_GamepadFaceDown, btn::kB}, {ImGuiKey_GamepadFaceUp, btn::kX},
        {ImGuiKey_GamepadFaceLeft, btn::kY}, {ImGuiKey_GamepadL1, btn::kL}, {ImGuiKey_GamepadR1, btn::kR},
        {ImGuiKey_GamepadL2, btn::kZL}, {ImGuiKey_GamepadR2, btn::kZR}, {ImGuiKey_GamepadL3, btn::kStickL},
        {ImGuiKey_GamepadR3, btn::kStickR}, {ImGuiKey_GamepadStart, btn::kPlus}, {ImGuiKey_GamepadBack, btn::kMinus},
        {ImGuiKey_GamepadDpadUp, btn::kUp}, {ImGuiKey_GamepadDpadDown, btn::kDown},
        {ImGuiKey_GamepadDpadLeft, btn::kLeft}, {ImGuiKey_GamepadDpadRight, btn::kRight}};
    uint64_t held = ImGui::IsKeyDown(ImGuiKey_Escape) ? BackButton() : 0;
    for (const auto& [key, button] : kKeys)
      if (ImGui::IsKeyDown(key)) held |= button;
    if (held) {
      s.capture_pad = 0;
      return held;
    }
  }
#endif
  if (s.capture_pad >= 0 && ctl::PadHeld(s.capture_pad)) return ctl::PadHeld(s.capture_pad);
  for (int pad = 0; pad < ctl::kPads; ++pad)
    if (const uint64_t held = ctl::PadHeld(pad)) {
      if (s.capture_pad != pad && s.capture_ready) s.capture_seen = s.capture_first = 0;  // never two controllers' buttons
      s.capture_pad = pad;
      return held;
    }
  return 0;
}

void DrawCapture(const Canvas& c, const ImGuiIO& io, bool active) {
  constexpr double kCancelHold = 0.8;
  const bool hotkey = s.modal == Modal::kCaptureHotkey;
  const Action* action = hotkey ? nullptr : &kActions[s.focus - kSettingCount];
  const uint64_t held = CaptureHeld();
  const double now = ImGui::GetTime();
  bool done = false;
  if (active) {
    if (!s.capture_ready) {
      s.capture_ready = held == 0;  // the press that opened the box is not an answer
    } else {
      // Back alone, held: cancel. A short press of it is an input like any other.
      if (held && held == BackButton() && (s.capture_seen | held) == BackButton()) {
        if (s.capture_back_since == 0.0) s.capture_back_since = now;
        if (now - s.capture_back_since >= kCancelHold) {
          REXLOG_INFO("[controls] capture cancelled");
          done = true;
        }
      } else {
        s.capture_back_since = 0.0;
      }
      if (held && !s.capture_first) {
        s.capture_first = held & (~held + 1);  // one button: the lowest bit of the first press
        if (held & btn::kSL) s.capture_first = btn::kSL;
        if (held & btn::kSR) s.capture_first = btn::kSR;
      }
      // The hotkey: the most buttons that were down at one time.
      if (ctl::ButtonCount(held) > ctl::ButtonCount(s.capture_seen)) {
        s.capture_seen = held;
        s.capture_error.clear();
      }
      if (!done && !held && s.capture_first) {  // all up again: take it
        if (hotkey) {
          if (const char* problem = ctl::OptionsComboProblem(s.capture_seen)) {
            s.capture_error = problem;  // the box stays, the hotkey is as it was
            REXLOG_INFO("[controls] hotkey {} refused: {}", ctl::ButtonsText(s.capture_seen), problem);
          } else {
            const std::string text = ctl::ButtonsText(s.capture_seen);
            Store(Prefix(s.player) + "options_combo",
                  s.capture_seen == ctl::ParseButtons(ctl::kDefaultOptionsCombo) ? std::string() : text);
            ctl::Rebuild();
            REXLOG_INFO("[controls] player {}: options hotkey = {}", s.player + 1, text);
            done = true;
          }
        } else {
          s.notice = Bind(s.player, *action, s.capture_first);
          done = true;
        }
        s.capture_seen = s.capture_first = 0;
        s.capture_pad = -1;
      }
    }
  }
  // What is held now; before any press, the buttons in force.
  const uint64_t shown = s.capture_seen ? s.capture_seen : held && s.capture_ready ? held
                         : hotkey ? ctl::GetSettings(s.player).options_combo : BoundTo(ctl::GetMap(s.player), *action);
  if (g_styled) {
    CaptureStyled(c, Upper(hotkey ? "Options menu hotkey" : action->name), hotkey,
                  s.capture_back_since > 0.0 ? float(std::min(1.0, (now - s.capture_back_since) / kCancelHold)) : 0.0f, shown, s.capture_seen || (held && s.capture_ready));
  } else {
  c.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, Rgb(kCharcoal, 0.6f));
  c.Box(337, 246, 606, 228, Rgb(kCharcoal), Rgb(kBorder), 6.0f);
  c.Fill(337, 246, 606, 4, Rgb(kAmber));
  c.Text(366, 289, hotkey ? "CHANGE HOTKEY" : "CHANGE BINDING", 16, kAmber, {1, 1.35f});
  c.Text(366, 335, hotkey ? "Options menu hotkey" : action->name, 29, kCream, {1});
  if (!s.capture_error.empty()) c.Text(366, 370, s.capture_error, 17, kAmber);
  else c.Text(366, 370, hotkey ? "Hold at least three buttons together, then let go."
                               : "Press the new input on the active controller.", 17, kCream);
  c.Glyph(BackGlyph(), 365, 404, 0.66f, kCream);
  c.Text(414, 433, "Hold to cancel", 16, kCream, {1});
  if (s.capture_back_since > 0.0)
    c.Fill(414, 439, 110.0f * float(std::min(1.0, (now - s.capture_back_since) / kCancelHold)), 2, Rgb(kAmber));
  const float w = c.Glyphs(shown, 0, 0, 0.66f, kCream, hotkey ? "+" : "or", true);
  c.Glyphs(shown, 914.0f - w, 404, 0.66f, s.capture_seen ? kAmber : kCream, hotkey ? "+" : "or");
  }
  if (done) {
    s.modal = Modal::kNone;
    s.wait_release = true;
  }
}

}  // namespace

void Open() {
  ctl::Rebuild();  // (the PC has no controller driver that does it)
  if (auto* menu = blur::GameMenuDialog::Instance()) menu->ConfigBegin();
  s.screen = Screen::kOverlay;
  s.modal = Modal::kNone;
  s.focus = kPlayer;
  s.overlay_scroll = s.list_scroll = 0.0f;
  s.scroll_to_focus = true;
  s.notice.clear();
  s.captures = 0;
  s.wait_release = false;
}

void Close() {
  s.modal = Modal::kNone;
  Save();
}

void LoadArt(rex::ui::ImmediateDrawer* drawer) {
  if (s.texture_tried || !drawer) return;
  s.texture_tried = true;
  int w = 0, h = 0;
  const std::vector<uint8_t> rgba = rex::ui::DecodeImageRGBA(kControlsAtlasPng, sizeof(kControlsAtlasPng), w, h);
  if (!rgba.empty())
    s.texture = drawer->CreateTexture(uint32_t(w), uint32_t(h), rex::ui::ImmediateTextureFilter::kLinear, false, rgba.data());
  s.texture_w = float(std::max(w, 1)), s.texture_h = float(std::max(h, 1));
  REXLOG_INFO("[controls] the artwork {} ({} x {})", s.texture ? "is loaded" : "is not available: names instead", w, h);
}

bool HasPromptGlyph(const char* name) {
  return !burnout::menu_patch::Icons360() && s.texture && ctl::ControlByXboxName(name) != Control::kCount;
}

float PromptGlyph(ImDrawList* dl, const char* name, ImVec2 at, float h, ImU32 tint) {
  if (!HasPromptGlyph(name)) return 0.0f;
  // The set's round buttons fill three quarters of their square: a little larger, they are as high as the game's icons.
  const float size = h * 1.16f, out = (size - h) * 0.5f;
  const Picture* p = FindPicture("glyph_" + ctl::MenuButton(ctl::ControlByXboxName(name)) + (size > 42.5f ? "_64" : "_42"));
  if (!p) return 0.0f;
  dl->AddImage(reinterpret_cast<ImTextureID>(s.texture.get()), ImVec2(at.x - out, at.y - out),
               ImVec2(at.x - out + size, at.y - out + size),
               ImVec2(float(p->x) / s.texture_w, float(p->y) / s.texture_h),
               ImVec2(float(p->x + p->w) / s.texture_w, float(p->y + p->h) / s.texture_h), tint);
  return h;
}

std::vector<uint8_t> GlyphCoverage(const std::string& name) {
  const Picture* p = FindPicture("glyph_" + name + "_64");
  int w = 0, h = 0;
  const std::vector<uint8_t> rgba = p ? rex::ui::DecodeImageRGBA(kControlsAtlasPng, sizeof(kControlsAtlasPng), w, h)
                                      : std::vector<uint8_t>();
  if (rgba.empty() || p->x + p->w > w || p->y + p->h > h) return {};
  std::vector<uint8_t> out(64 * 64);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) out[size_t(y) * 64 + x] = rgba[(size_t(p->y + y) * w + size_t(p->x + x)) * 4 + 3];
  return out;
}

bool Draw(const ImGuiIO& io, ImDrawList* dl, rex::ui::ImmediateDrawer* drawer, const Keys& keys, bool active) {
  LoadArt(drawer);
  g_styled = ms::Load(drawer);
  Canvas c;
  c.dl = dl;
  c.scale = std::min(io.DisplaySize.x / 1280.0f, io.DisplaySize.y / 720.0f);
  c.ox = (io.DisplaySize.x - 1280.0f * c.scale) * 0.5f;
  c.oy = (io.DisplaySize.y - 720.0f * c.scale) * 0.5f;
  Keys k = keys;
  if (s.wait_release) {  // a capture's last buttons must be up before the page takes presses again
    bool any = false;
    for (int pad = 0; pad < ctl::kPads; ++pad) any = any || ctl::PadHeld(pad);
    s.wait_release = any;
    k = {};
  }
  const Modal modal = s.modal;
  if (s.screen == Screen::kOverlay) return DrawOverlay(c, io, k, active);
  DrawBindings(c, io, k, active && modal == Modal::kNone);
  // (A box opened by this frame's press is drawn with the next one, which no longer has that press.)
  if (modal == Modal::kConfirmSideways || modal == Modal::kConfirmStick) DrawConfirm(c, io, k, active);
  else if (modal != Modal::kNone) DrawCapture(c, io, active);
  return true;
}

}  // namespace burnout::controls_page
