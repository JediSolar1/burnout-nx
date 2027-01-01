// burnout-nx (2026-12-29, the 0.2.0 menus): the game's own menu look for every page of the port. The art comes out of the
// player's own files when the first page opens (fe/FeMain.bin, language/fonts/BigDistressed.bin); nothing of it is in the
// program. Everything is laid out on a 1280 x 720 page, scaled and centred on the display.
#pragma once

#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#include <imgui.h>

namespace rex::ui {
class ImmediateDrawer;
class ImmediateTexture;
}

namespace burnout::menu_style {

// Textures of FeMain.bin, by what they show.
enum Art {
  kEdge, kCorner, kSide,                                       // the dirty screen edge
  kHeadL, kHeadR, kTreadL, kTreadR, kTread0, kTread1, kTread2, kTread3, kTread4, kTread5,  // the title's block
  kSelL, kSelR, kDarkL, kDarkR, kStripL, kStripR, kBrushL, kBrushR, kLine, kChevron, kTorn,
  kButtons, kWheelGold, kWheelSilver, kWheelBronze, kRankBack, kRankPlates,
  kFirstLate, kPhoto0 = kFirstLate, kPhoto1, kPhoto2, kPhoto3, kPhoto4, kPhoto5,  // read when a page first shows them
  kSplat, kTyre, kLock, kFolder, kPolaroid, kTape,
  kArtCount
};

constexpr ImU32 kOrange = IM_COL32(0xF0, 0xA4, 0x28, 255), kWhite = IM_COL32_WHITE, kYellow = IM_COL32(0xF6, 0xC2, 0x1C, 255),
                kGrey = IM_COL32(0xA9, 0xA3, 0x9A, 255), kCream = IM_COL32(0xF3, 0xD9, 0xA6, 255), kInk = IM_COL32(0x0A, 0x08, 0x06, 255),
                kGold = IM_COL32(0xB8, 0x92, 0x1A, 255), kGood = IM_COL32(0x78, 0xD6, 0x3C, 255), kBad = IM_COL32(0xE8, 0x3E, 0x34, 255);

// Loads the art once; false while there is none (a file missing or of another version): the pages then keep their plain look.
bool Load(rex::ui::ImmediateDrawer* drawer);
// Gives the art's memory back. Only when no page has been drawn for some frames (the GPU may still read it).
bool Loaded();
void Release();

// A picture of an achievement (RGBA) as a texture to put on the folder's paper: cut out of its black tile, `on` with the
// white border of a sticker, else a grey print. For Page::Sticker. `pale`: its symbol is as grey as its tile.
std::unique_ptr<rex::ui::ImmediateTexture> MakeSticker(const std::vector<uint8_t>& rgba, int w, int h, bool on, bool pale);

enum class Align { kLeft, kCentre, kRight };
struct TextStyle {
  ImU32 colour = kWhite;
  Align align = Align::kLeft;
  float slant = 0.0f, degrees = 0.0f;
  float max_w = 0.0f;  // smaller text sooner than wider, down to 60 %; then it is cut
  bool outline = true;
};
struct ImageStyle {
  ImU32 tint = kWhite;
  float degrees = 0.0f;
  bool flip_x = false, flip_y = false;
  ImVec4 part{0, 0, 0, 0};  // x, y, w, h in texels; w 0: all of it
};
struct Prompt {
  std::string text;
  std::vector<const char*> buttons;  // the Xbox names: "A", "LB" ...
};

struct Page {
  ImDrawList* dl = nullptr;
  float s = 1, ox = 0, oy = 0, alpha = 1;
  Page(ImDrawList* list, ImVec2 display);

  void Image(Art art, float x, float y, float w, float h, const ImageStyle& o = {}) const;
  void Fill(float x, float y, float w, float h, ImU32 colour) const;
  void Shade(float x, float y, float w, float h, float a) const;  // a dark field, its left and right ends fading out
  float Width(const std::string& text, float cap) const;
  // `y` is the top of the capitals, `cap` their height. Returns the width it took.
  float Text(const std::string& text, float x, float y, float cap, const TextStyle& o = {}) const;
  // One centred line of help; longer than `w`, it stands for a second and then scrolls through, as the game's own does.
  void Ticker(const std::string& text, float cx, float y, float cap, float w) const;
  std::vector<std::string> Wrap(const std::string& text, float cap, float w) const;
  float Paragraph(const std::string& text, float x, float y, float cap, float w, const TextStyle& o = {}, size_t max_lines = 99) const;

  void Backdrop(float dim) const;                       // darkens what is behind and draws the dirty edge
  void Title(const std::string& title, const std::string& subtitle) const;
  // Returns where each prompt starts, and the end of the last one: for a tap.
  std::vector<float> Prompts(const std::vector<Prompt>& prompts, float y = 640, float right = 1100) const;
  void Selected(float cx, float cy, float w, float h) const;    // the chosen row's strip with its two yellow lines
  void Dark(float cx, float cy, float w, float h, float a = 1) const;
  void Strip(float cy, float h, float x0, float x1) const;
  void Brush(float cx, float cy, float w, float h, ImU32 tint = kGold, float a = 0.9f) const;
  void YellowLine(float cx, float y, float w) const;
  void Chevron(float cx, float cy, float h, bool left, float a = 1) const;
  void Wheel(Art wheel, float x, float y, float size, bool lit = true) const;
  void Segments(float x, float y, float w, int count, int on, float h = 20) const;
  void Progress(float x, float y, float w, float part, float h = 16) const;
  void Board(float x, float y, float w, float h, float degrees) const;  // the popups' torn black board
  // A taped polaroid, `w` wide and high: a cover (none: a plain stand-in) and a line of ink under it.
  void Polaroid(ImTextureID cover, const std::string& caption, float x, float y, float w, float degrees) const;
  // On a turned board: a place on it (from its top left corner), a line of text and a yellow line there.
  struct Tilted {
    float x, y, w, h, degrees;
    ImVec2 At(float bx, float by) const;
  };
  void BoardText(const Tilted& b, const std::string& text, float bx, float by, float cap, TextStyle o = {}) const;
  void BoardLine(const Tilted& b, float by, float w) const;
  void Photo(Art photo, float x, float y, float w, float h) const;  // one of the game's crash photos in a white frame
  float Button(const char* xbox_name, float x, float y, float h) const;

  // The case folder with its tabs; returns nothing: the paper is what is left below y + 26.
  void Folder(float x, float y, float w, float h, const std::vector<std::string>& tabs, int on) const;
  void Sticker(rex::ui::ImmediateTexture* tex, float cx, float cy, float w, float degrees, bool on) const;
  void Stamp(const std::string& text, float cx, float cy, float cap, float degrees, ImU32 colour) const;
  // Top right: three lines of text, and the badge of the player's rank (0 to 9, 10: Elite; -1: not known, no badge).
  void Rank(const std::string& a, const std::string& b, const std::string& c, int rank) const;

 private:
  ImVec2 P(float x, float y) const { return ImVec2(ox + x * s, oy + y * s); }
  void Pair(Art l, Art r, ImVec4 pl, ImVec4 pr, float x, float y, float w, float h, ImU32 tint) const;
};

// A place that glides: a sideways row of pictures, as the game's rank badges (a quarter of a second, slowing down).
struct Glide {
  float at = 0, from = 0, to = 0;
  double start = -1;
  float Step(float target, double now, double seconds = 0.25);
};

}  // namespace burnout::menu_style
