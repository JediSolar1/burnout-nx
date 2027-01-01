// burnout-nx (2026-12-29): burnout_menu_style.h.
#include "burnout_menu_style.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>

#include <rex/graphics/pipeline/texture/util.h>
#include <rex/logging.h>
#include <rex/ui/immediate_drawer.h>

#include "burnout_controls_page.h"
#include "burnout_menu_patch.h"

namespace burnout::menu_style {
namespace {

struct Source {
  uint32_t at, w, h;  // the texture's place in FeMain.bin and the size its header must say
};
constexpr Source kSources[kArtCount] = {
    {0x5000, 512, 128},    {0x46000, 128, 128},   {0x57000, 128, 256},  {0xac5000, 512, 256},  {0xabc000, 128, 256},
    {0xa9b000, 512, 256},  {0xa92000, 128, 256},  {0x788000, 64, 64},   {0x78d000, 64, 64},    {0x792000, 64, 64},
    {0x797000, 64, 64},    {0x79c000, 64, 64},    {0x7a1000, 64, 64},   {0xb49000, 512, 128},  {0xb38000, 512, 128},
    {0xb27000, 512, 128},  {0xb16000, 512, 128},  {0x28e000, 512, 128}, {0x27d000, 512, 128},  {0x332000, 512, 64},
    {0x321000, 512, 64},   {0x507000, 256, 128},  {0xb5a000, 64, 64},   {0x513000, 128, 128},  {0x1b6c000, 128, 256},
    {0x75a000, 0, 0},      {0x755000, 0, 0},      {0x769000, 0, 0},     {0xa71000, 512, 256},  {0xcf5000, 512, 256},
    {0x1917000, 256, 256}, {0x18e4000, 256, 256}, {0x1a1b000, 256, 256}, {0x196c000, 256, 256}, {0x17e8000, 256, 256},
    {0x1906000, 256, 256}, {0xa4a000, 0, 0},      {0x531000, 0, 0},       {0x226000, 0, 0},       {0, 0, 0},
    {0x1870000, 0, 0},     {0x1a3d000, 0, 0}};

struct Texture {
  std::unique_ptr<rex::ui::ImmediateTexture> tex;
  float w = 1, h = 1;
};
Texture g_art[kArtCount];

// The letters, each laid out anew with room for its outline: the upper half of a sheet has the outlines, the lower the
// letters. Three sizes, because the drawer has no smaller pictures of its own to pick from when text is drawn small.
struct Glyph {
  float x = 0, y = 0, w = 0, h = 0;  // in the sheet, in texels of the largest one, the outline's room included
  float dx = 0, dy = 0, advance = 0;
};
constexpr int kSheets = 3, kPad = 5;
constexpr float kFontTexels = 512.0f, kCap = 0.0859f * 512.0f;
Texture g_font[kSheets];
std::array<Glyph, 256> g_glyphs;
bool g_tried = false, g_ready = false;
rex::ui::ImmediateDrawer* g_drawer = nullptr;
bool g_late_tried[kArtCount] = {};

uint32_t U32(const std::vector<uint8_t>& b, size_t o) {
  return uint32_t(b[o]) << 24 | uint32_t(b[o + 1]) << 16 | uint32_t(b[o + 2]) << 8 | b[o + 3];
}

// A texture of the game's (its D3D header at `at`, the texels one page behind it) as RGBA. Formats 8_8_8_8 and DXT1 to 5.
bool Decode(const std::string& file, uint32_t at, uint32_t want_w, uint32_t want_h, std::vector<uint8_t>* out, uint32_t* pw,
            uint32_t* ph) {
  std::vector<uint8_t> e;
  if (!menu_patch::ReadGameFile(file, &e, at, 0x60)) return false;
  const uint32_t f0 = U32(e, 0x44), f1 = U32(e, 0x48), f2 = U32(e, 0x4C), format = f1 & 0x3F;
  const uint32_t w = (f2 & 0x1FFF) + 1, h = ((f2 >> 13) & 0x1FFF) + 1, pitch = ((f0 >> 22) & 0x1FF) * 32;
  if ((f0 & 3) != 2 || !(f0 >> 31) || (want_w && (w != want_w || h != want_h)) || w > 1024 || h > 1024 || pitch < w) return false;
  const bool plain = format == 6;
  if (!plain && (format < 0x12 || format > 0x14)) return false;
  const uint32_t unit = plain ? 1 : 4, bytes = plain ? 4 : format == 0x12 ? 8 : 16, log = plain ? 2 : format == 0x12 ? 3 : 4;
  const uint32_t bw = (w + unit - 1) / unit, bh = (h + unit - 1) / unit, bp = (pitch / unit + 31) & ~31u, rows = (bh + 31) & ~31u;
  std::vector<uint8_t> t;
  if (!menu_patch::ReadGameFile(file, &t, at + 0x1000, size_t(bp) * rows * bytes)) return false;
  out->assign(size_t(w) * h * 4, 0);
  *pw = w, *ph = h;
  for (uint32_t by = 0; by < bh; ++by)
    for (uint32_t bx = 0; bx < bw; ++bx) {
      const size_t o = size_t(rex::graphics::texture_util::GetTiledOffset2D(int32_t(bx), int32_t(by), bp, log));
      if (o + bytes > t.size()) return false;
      if (plain) {  // A R G B
        uint8_t* d = &(*out)[(size_t(by) * w + bx) * 4];
        d[0] = t[o + 1], d[1] = t[o + 2], d[2] = t[o + 3], d[3] = t[o];
        continue;
      }
      auto word = [&](size_t i) { return uint32_t(t[o + i * 2]) << 8 | t[o + i * 2 + 1]; };
      const size_t c = format == 0x12 ? 0 : 4;
      const uint32_t c0 = word(c), c1 = word(c + 1), idx = word(c + 2) | word(c + 3) << 16;
      const bool four = format != 0x12 || c0 > c1;
      int pal[4][3];
      for (int k = 0; k < 2; ++k) {
        const uint32_t v = k ? c1 : c0;
        pal[k][0] = int((v >> 11) * 255 / 31), pal[k][1] = int(((v >> 5) & 63) * 255 / 63), pal[k][2] = int((v & 31) * 255 / 31);
      }
      for (int k = 0; k < 3; ++k) {
        pal[2][k] = four ? (2 * pal[0][k] + pal[1][k]) / 3 : (pal[0][k] + pal[1][k]) / 2;
        pal[3][k] = four ? (pal[0][k] + 2 * pal[1][k]) / 3 : 0;
      }
      int ramp[8] = {};
      uint64_t bits = 0;
      if (format == 0x14) {
        const int a0 = int(word(0) & 255), a1 = int(word(0) >> 8);
        ramp[0] = a0, ramp[1] = a1;
        for (int i = 1; i < 7; ++i) ramp[i + 1] = a0 > a1 ? ((7 - i) * a0 + i * a1) / 7 : i < 5 ? ((5 - i) * a0 + i * a1) / 5 : i == 5 ? 0 : 255;
        bits = uint64_t(word(1)) | uint64_t(word(2)) << 16 | uint64_t(word(3)) << 32;
      }
      for (uint32_t k = 0; k < 16; ++k) {
        const uint32_t x = bx * 4 + (k & 3), y = by * 4 + (k >> 2);
        if (x >= w || y >= h) continue;
        const uint32_t s = (idx >> (2 * k)) & 3;
        uint8_t* d = &(*out)[(size_t(y) * w + x) * 4];
        d[0] = uint8_t(pal[s][0]), d[1] = uint8_t(pal[s][1]), d[2] = uint8_t(pal[s][2]);
        d[3] = format == 0x12 ? (!four && s == 3 ? 0 : 255)
               : format == 0x13 ? uint8_t(((word(k / 4) >> (4 * (k & 3))) & 15) * 17)
                                : uint8_t(ramp[(bits >> (3 * k)) & 7]);
      }
    }
  return true;
}

Texture Upload(rex::ui::ImmediateDrawer* drawer, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
  return {drawer->CreateTexture(w, h, rex::ui::ImmediateTextureFilter::kLinear, false, rgba.data()), float(w), float(h)};
}

// The case folder, in six pieces in the game's file.
bool ComposeFolder(std::vector<uint8_t>* out, uint32_t* w, uint32_t* h) {
  static const struct {
    uint32_t at, x, y;
  } kPieces[] = {{0x1b12000, 0, 0}, {0x1b01000, 512, 0}, {0x1af8000, 768, 0}, {0x1ad7000, 0, 256}, {0x1ac6000, 512, 256}, {0x1abd000, 768, 256}};
  *w = 840, *h = 520;
  out->assign(size_t(*w) * *h * 4, 0);
  for (const auto& p : kPieces) {
    std::vector<uint8_t> t;
    uint32_t tw = 0, th = 0;
    if (!Decode("fe/FeMain.bin", p.at, 0, 0, &t, &tw, &th)) return false;
    for (uint32_t y = 0; y < th && p.y + y < *h; ++y)
      std::memcpy(&(*out)[(size_t(p.y + y) * *w + p.x) * 4], &t[size_t(y) * tw * 4], size_t(std::min(tw, *w - p.x)) * 4);
  }
  return true;
}

constexpr int kStickerIcon = 160, kStickerRoom = 16, kStickerSide = kStickerIcon + 2 * kStickerRoom;

bool LoadFont(rex::ui::ImmediateDrawer* drawer) {
  const char* const file = "language/fonts/BigDistressed.bin";
  std::vector<uint8_t> table, sheet;
  uint32_t w = 0, h = 0;
  // 188 letters of 40 bytes from 0x220: place, size, offset and advance in parts of the sheet, then up to six characters.
  if (!menu_patch::ReadGameFile(file, &table, 0, 0x1F30) || !Decode(file, 0x2000, 512, 512, &sheet, &w, &h)) return false;
  struct Cell {
    int sx, sy, w, h;
    uint8_t code;
  };
  std::vector<Cell> cells;
  int x = 0, y = 0, row = 0;
  constexpr int kWide = 1024;
  for (size_t o = 0x220; o + 40 <= table.size(); o += 40) {
    float f[7];
    for (int i = 0; i < 7; ++i) {
      const uint32_t v = U32(table, o + size_t(i) * 4);
      std::memcpy(&f[i], &v, 4);
    }
    uint32_t code = 0;
    for (int i = 0; i < 3 && !code; ++i)
      if (const uint32_t v = U32(table, o + 28 + size_t(i) * 4)) code = (v & 0xFFFF) ? v & 0xFFFF : v >> 16;
    if (!code || code > 255 || !std::isfinite(f[6])) continue;
    Glyph& g = g_glyphs[code];
    g.advance = f[6] * kFontTexels;
    if (f[0] < 0 || code == ' ') continue;
    const Cell c{int(f[0] * 512.0f), int(f[1] * 512.0f), int(std::ceil(f[2] * 512.0f)) + 1, int(std::ceil(f[3] * 512.0f)) + 1, uint8_t(code)};
    if (c.w > 200 || c.h > 200) return false;
    if (x + c.w + 2 * kPad > kWide) x = 0, y += row, row = 0;
    g.x = float(x), g.y = float(y), g.w = float(c.w + 2 * kPad), g.h = float(c.h + 2 * kPad);
    g.dx = f[4] * kFontTexels - kPad, g.dy = f[5] * kFontTexels - kPad;
    cells.push_back(c);
    x += c.w + 2 * kPad, row = std::max(row, c.h + 2 * kPad);
  }
  const int half = (y + row + 3) & ~3;
  if (cells.size() < 60 || half > 512) return false;
  std::vector<uint8_t> big(size_t(kWide) * half * 2 * 4, 255);
  auto alpha = [&](int px, int py) -> uint8_t& { return big[(size_t(py) * kWide + px) * 4 + 3]; };
  for (size_t i = 3; i < big.size(); i += 4) big[i] = 0;
  std::vector<ImVec2> ring;  // the outline: 0.075 of a capital's height all round, a little more below right
  for (int k = 0; k < 16; ++k) ring.push_back(ImVec2(std::cos(k * 0.3927f) * 3.3f, std::sin(k * 0.3927f) * 3.3f));
  ring.push_back(ImVec2(3.6f, 4.3f));
  for (const Cell& c : cells) {
    const Glyph& g = g_glyphs[c.code];
    auto from = [&](int px, int py) -> uint8_t {
      px += c.sx, py += c.sy;
      return px < c.sx || py < c.sy || px >= std::min(c.sx + c.w, 512) || py >= std::min(c.sy + c.h, 512)
                 ? 0 : sheet[(size_t(py) * 512 + px) * 4 + 3];
    };
    for (int py = 0; py < int(g.h); ++py)
      for (int px = 0; px < int(g.w); ++px) {
        alpha(int(g.x) + px, half + int(g.y) + py) = from(px - kPad, py - kPad);
        uint8_t most = 0;
        for (const ImVec2& r : ring) most = std::max(most, from(px - kPad - int(std::lround(r.x)), py - kPad - int(std::lround(r.y))));
        alpha(int(g.x) + px, int(g.y) + py) = most;
      }
  }
  int sw = kWide, sh = half * 2;
  for (int i = 0; i < kSheets; ++i) {
    g_font[i] = Upload(drawer, big, uint32_t(sw), uint32_t(sh));
    if (!g_font[i].tex) return false;
    std::vector<uint8_t> next(size_t(sw / 2) * (sh / 2) * 4, 255);
    for (int py = 0; py < sh / 2; ++py)
      for (int px = 0; px < sw / 2; ++px) {
        auto a = [&](int qx, int qy) { return int(big[(size_t(py * 2 + qy) * sw + px * 2 + qx) * 4 + 3]); };
        next[(size_t(py) * (sw / 2) + px) * 4 + 3] = uint8_t((a(0, 0) + a(1, 0) + a(0, 1) + a(1, 1) + 2) / 4);
      }
    big.swap(next);
    sw /= 2, sh /= 2;
  }
  return true;
}

const Glyph& GlyphOf(char ch) {
  const Glyph& g = g_glyphs[uint8_t(ch)];
  return g.advance > 0 ? g : g_glyphs[uint8_t('?')];
}
// shortcut: Latin-1 only, as the game's own font sheet; other characters show as "?", add a second font for them.
std::string Latin1(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    const uint8_t c = uint8_t(s[i]);
    if (c < 0x80) out += char(c);
    else if ((c == 0xC2 || c == 0xC3) && i + 1 < s.size()) out += char(uint8_t(s[++i]) | (c == 0xC3 ? 0x40 : 0));
    else if ((c & 0xC0) != 0x80) out += '?';
  }
  return out;
}
ImU32 Faded(ImU32 c, float a) {
  return (c & ~IM_COL32_A_MASK) | ImU32(float(c >> IM_COL32_A_SHIFT) * std::clamp(a, 0.0f, 1.0f) + 0.5f) << IM_COL32_A_SHIFT;
}

}  // namespace

bool Load(rex::ui::ImmediateDrawer* drawer) {
  if (g_tried || !drawer) return g_ready;
  g_tried = true;
  size_t bytes = 0;
  g_drawer = drawer;
  for (int i = 0; i < kFirstLate; ++i) {
    std::vector<uint8_t> rgba;
    uint32_t w = 0, h = 0;
    if (Decode("fe/FeMain.bin", kSources[i].at, kSources[i].w, kSources[i].h, &rgba, &w, &h)) g_art[i] = Upload(drawer, rgba, w, h);
    if (!g_art[i].tex) {
      REXLOG_WARN("[style] the game's picture at {:#x} of FeMain.bin is not the one expected: the plain pages stay", kSources[i].at);
      return false;
    }
    bytes += rgba.size();
  }
  g_ready = LoadFont(drawer);
  if (g_ready) REXLOG_INFO("[style] the game's menu art is loaded ({} pictures, {} KB, and its font)", int(kFirstLate), bytes / 1024);
  else REXLOG_WARN("[style] the game's font was not read: the plain pages stay");
  return g_ready;
}

bool Loaded() { return g_ready; }
void Release() {
  for (Texture& t : g_art) t = {};
  for (Texture& t : g_font) t = {};
  g_glyphs.fill({});
  for (bool& t : g_late_tried) t = false;
  g_tried = g_ready = false;
}

std::unique_ptr<rex::ui::ImmediateTexture> MakeSticker(const std::vector<uint8_t>& rgba, int w, int h, bool on, bool pale) {
  if (!g_drawer || w < 16 || h < 16 || rgba.size() < size_t(w) * h * 4) return nullptr;
  // The black tile is what can be reached from the picture's edge over dark or, near the edge, grey texels.
  std::vector<uint8_t> gone(size_t(w) * h, 0);
  std::vector<int> todo;
  const auto visit = [&](int x, int y) {
    if (!gone[size_t(y) * w + x]) gone[size_t(y) * w + x] = 1, todo.push_back(y * w + x);
  };
  for (int x = 0; x < w; ++x) visit(x, 0), visit(x, h - 1);
  for (int y = 0; y < h; ++y) visit(0, y), visit(w - 1, y);
  while (!todo.empty()) {
    const int at = todo.back(), x0 = at % w, y0 = at / w;
    todo.pop_back();
    for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
      const int x = x0 + dx, y = y0 + dy;
      if (x < 0 || y < 0 || x >= w || y >= h) continue;
      const uint8_t* c = &rgba[(size_t(y) * w + x) * 4];
      const int most = std::max({c[0], c[1], c[2]}), grey = most - std::min({c[0], c[1], c[2]});
      const int edge = std::min({x, y, w - 1 - x, h - 1 - y}) * 64 / w;
      if (most < 62 || edge < 4 || (edge < 11 && grey < 45 && most < 205) || (pale && grey < 14 && most > 120)) visit(x, y);
    }
  }
  // Larger, with smooth edges (Catmull-Rom on colours already multiplied by their alpha).
  const auto texel = [&](int x, int y, int c) -> float {
    x = std::clamp(x, 0, w - 1), y = std::clamp(y, 0, h - 1);
    const float a = gone[size_t(y) * w + x] ? 0.0f : 1.0f;
    return c == 3 ? a * 255.0f : a * float(rgba[(size_t(y) * w + x) * 4 + c]);
  };
  const auto weight = [](float t, float* k) {
    k[0] = ((-0.5f * t + 1) * t - 0.5f) * t, k[1] = (1.5f * t - 2.5f) * t * t + 1;
    k[2] = ((-1.5f * t + 2) * t + 0.5f) * t, k[3] = (0.5f * t - 0.5f) * t * t;
  };
  constexpr int n = kStickerSide;
  std::vector<float> icon(size_t(n) * n * 4, 0.0f), away(size_t(n) * n, 1e6f);
  for (int y = 0; y < kStickerIcon; ++y)
    for (int x = 0; x < kStickerIcon; ++x) {
      const float sx = (float(x) + 0.5f) * float(w) / kStickerIcon - 0.5f, sy = (float(y) + 0.5f) * float(h) / kStickerIcon - 0.5f;
      const int ix = int(std::floor(sx)), iy = int(std::floor(sy));
      float kx[4], ky[4], sum[4] = {};
      weight(sx - float(ix), kx), weight(sy - float(iy), ky);
      for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i)
          for (int c = 0; c < 4; ++c) sum[c] += texel(ix - 1 + i, iy - 1 + j, c) * kx[i] * ky[j];
      const size_t to = size_t(y + kStickerRoom) * n + x + kStickerRoom;
      for (int c = 0; c < 3; ++c) icon[to * 4 + c] = sum[3] > 1 ? std::clamp(sum[c] * 255.0f / sum[3], 0.0f, 255.0f) : 0.0f;
      icon[to * 4 + 3] = std::clamp((sum[3] - 90) * 2.2f / 255.0f, 0.0f, 1.0f);
      if (icon[to * 4 + 3] > 0.5f) away[to] = 0;
    }
  // How far each texel is from the picture (two passes over the neighbours): the white border, then a black line.
  const auto nearer = [&](int x, int y, int dx, int dy) {
    const int px = x + dx, py = y + dy;
    if (px >= 0 && py >= 0 && px < n && py < n)
      away[size_t(y) * n + x] = std::min(away[size_t(y) * n + x], away[size_t(py) * n + px] + (dx && dy ? 1.4142f : 1.0f));
  };
  for (int y = 0; y < n; ++y)
    for (int x = 0; x < n; ++x) nearer(x, y, -1, 0), nearer(x, y, 0, -1), nearer(x, y, -1, -1), nearer(x, y, 1, -1);
  for (int y = n - 1; y >= 0; --y)
    for (int x = n - 1; x >= 0; --x) nearer(x, y, 1, 0), nearer(x, y, 0, 1), nearer(x, y, 1, 1), nearer(x, y, -1, 1);
  std::vector<uint8_t> out(size_t(n) * n * 4);
  for (size_t i = 0; i < size_t(n) * n; ++i) {
    const float a = icon[i * 4 + 3];
    if (!on) {
      const float l = std::clamp(((icon[i * 4] * 0.3f + icon[i * 4 + 1] * 0.59f + icon[i * 4 + 2] * 0.11f) - 128) * 0.66f + 141, 0.0f, 255.0f);
      out[i * 4] = out[i * 4 + 1] = out[i * 4 + 2] = uint8_t(l), out[i * 4 + 3] = uint8_t(a * 255);
      continue;
    }
    const float white = std::clamp(5.7f - away[i], 0.0f, 1.0f), black = std::clamp(7.6f - away[i], 0.0f, 1.0f);
    static constexpr float kPaper[3] = {0xF7, 0xF4, 0xEC}, kEdgeInk[3] = {0x17, 0x12, 0x0D};
    for (int c = 0; c < 3; ++c) {
      const float under = kEdgeInk[c] + (kPaper[c] - kEdgeInk[c]) * white;
      out[i * 4 + c] = uint8_t(under + (icon[i * 4 + c] - under) * a);
    }
    out[i * 4 + 3] = uint8_t(black * 255);
  }
  return g_drawer->CreateTexture(n, n, rex::ui::ImmediateTextureFilter::kLinear, false, out.data());
}

Page::Page(ImDrawList* list, ImVec2 display) : dl(list) {
  s = std::min(display.x / 1280.0f, display.y / 720.0f);
  ox = (display.x - 1280.0f * s) * 0.5f, oy = (display.y - 720.0f * s) * 0.5f;
}

void Page::Image(Art art, float x, float y, float w, float h, const ImageStyle& o) const {
  Texture& t = g_art[art];
  if (!t.tex && art >= kFirstLate && !g_late_tried[art]) {
    g_late_tried[art] = true;
    std::vector<uint8_t> rgba;
    uint32_t tw = 0, th = 0;
    if (art == kFolder ? ComposeFolder(&rgba, &tw, &th) : Decode("fe/FeMain.bin", kSources[art].at, kSources[art].w, kSources[art].h, &rgba, &tw, &th))
      t = Upload(g_drawer, rgba, tw, th);
  }
  if (!t.tex) return;
  ImVec4 q = o.part;
  if (q.z <= 0) q = ImVec4(0, 0, t.w, t.h);
  float u0 = q.x / t.w, v0 = q.y / t.h, u1 = (q.x + q.z) / t.w, v1 = (q.y + q.w) / t.h;
  if (o.flip_x) std::swap(u0, u1);
  if (o.flip_y) std::swap(v0, v1);
  const float cx = x + w * 0.5f, cy = y + h * 0.5f, r = o.degrees * 0.01745329f, cs = std::cos(r), sn = std::sin(r);
  auto at = [&](float dx, float dy) { return P(cx + dx * cs - dy * sn, cy + dx * sn + dy * cs); };
  dl->AddImageQuad(reinterpret_cast<ImTextureID>(t.tex.get()), at(-w / 2, -h / 2), at(w / 2, -h / 2), at(w / 2, h / 2), at(-w / 2, h / 2),
                   ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1), ImVec2(u0, v1), Faded(o.tint, alpha));
}

void Page::Fill(float x, float y, float w, float h, ImU32 colour) const { dl->AddRectFilled(P(x, y), P(x + w, y + h), Faded(colour, alpha)); }

void Page::Shade(float x, float y, float w, float h, float a) const {
  const ImU32 dark = Faded(IM_COL32(6, 5, 4, int(a * 255)), alpha), none = IM_COL32(6, 5, 4, 0);
  dl->AddRectFilledMultiColor(P(x, y), P(x + w * 0.15f, y + h), none, dark, dark, none);
  dl->AddRectFilled(P(x + w * 0.15f, y), P(x + w * 0.85f, y + h), dark);
  dl->AddRectFilledMultiColor(P(x + w * 0.85f, y), P(x + w, y + h), dark, none, none, dark);
}

float Page::Width(const std::string& text, float cap) const {
  float w = 0;
  for (char ch : Latin1(text)) w += GlyphOf(ch).advance;
  return w * cap / kCap;
}

float Page::Text(const std::string& full, float x, float y, float cap, const TextStyle& o) const {
  std::string utf8 = full;
  float w = Width(utf8, cap);
  if (o.max_w > 0 && w * 0.6f > o.max_w) {
    std::string cut = utf8;
    while (!cut.empty() && Width(cut + "...", cap) * 0.6f > o.max_w) {
      while (cut.size() > 1 && (uint8_t(cut.back()) & 0xC0) == 0x80) cut.pop_back();  // a whole UTF-8 letter
      cut.pop_back();
    }
    while (!cut.empty() && cut.back() == ' ') cut.pop_back();
    utf8 = cut + "...";
    w = Width(utf8, cap);
  }
  if (o.max_w > 0 && w > o.max_w) {  // smaller, on the same middle line
    const float fit = cap * o.max_w / w;
    y += (cap - fit) * 0.5f, cap = fit, w = o.max_w;
  }
  if (o.align == Align::kCentre) x -= w * 0.5f;
  if (o.align == Align::kRight) x -= w;
  const std::string text = Latin1(utf8);
  const float k = cap / kCap, pixels = k * s;  // screen pixels a texel of the largest sheet
  const Texture& t = g_font[pixels > 0.6f ? 0 : pixels > 0.3f ? 1 : 2];
  if (!t.tex) return w;
  const float sheet_w = g_font[0].w, sheet_h = g_font[0].h;
  const float r = o.degrees * 0.01745329f, cs = std::cos(r), sn = std::sin(r);
  const float by = y + cap;  // turned and slanted about the start of the line the letters stand on
  auto at = [&](float px, float py) {
    px -= py * o.slant;
    return P(x + px * cs - py * sn, by + px * sn + py * cs);
  };
  dl->PushTextureID(reinterpret_cast<ImTextureID>(t.tex.get()));
  for (int layer = o.outline ? 0 : 1; layer < 2; ++layer) {
    const ImU32 col = Faded(layer ? o.colour : (kInk & ~IM_COL32_A_MASK) | (o.colour & IM_COL32_A_MASK), alpha);
    float pen = 0;
    for (char ch : text) {
      const Glyph& g = GlyphOf(ch);
      if (g.w > 0) {
        const float x0 = pen + g.dx * k, y0 = g.dy * k - cap, x1 = x0 + g.w * k, y1 = y0 + g.h * k;
        const float u0 = g.x / sheet_w, u1 = (g.x + g.w) / sheet_w, v0 = g.y / sheet_h + layer * 0.5f, v1 = v0 + g.h / sheet_h;
        dl->PrimReserve(6, 4);
        dl->PrimQuadUV(at(x0, y0), at(x1, y0), at(x1, y1), at(x0, y1), ImVec2(u0, v0), ImVec2(u1, v0), ImVec2(u1, v1), ImVec2(u0, v1), col);
      }
      pen += g.advance * k;
    }
  }
  dl->PopTextureID();
  return w;
}

std::vector<std::string> Page::Wrap(const std::string& text, float cap, float w) const {
  std::vector<std::string> out;
  std::string line, word;
  auto flush = [&] {
    if (word.empty()) return;
    const std::string longer = line.empty() ? word : line + " " + word;
    if (!line.empty() && Width(longer, cap) > w) out.push_back(line), line = word;
    else line = longer;
    word.clear();
  };
  for (char ch : text) {
    if (ch == ' ' || ch == '\n') flush();
    else word += ch;
    if (ch == '\n') out.push_back(line), line.clear();
  }
  flush();
  if (!line.empty()) out.push_back(line);
  return out;
}

float Page::Paragraph(const std::string& text, float x, float y, float cap, float w, const TextStyle& o, size_t max_lines) const {
  std::vector<std::string> lines = Wrap(text, cap, w);
  while (lines.size() > max_lines && cap > 9.0f) lines = Wrap(text, cap -= 0.5f, w);  // smaller sooner than cut off
  TextStyle st = o;
  st.max_w = w;
  for (const std::string& line : lines) Text(line, x, y, cap, st), y += cap * 1.62f;
  return y;
}

void Page::Backdrop(float dim) const {
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(ox * 2 + 1280 * s, oy * 2 + 720 * s), Faded(IM_COL32(8, 6, 4, int(dim * 255)), alpha));
  for (const bool down : {false, true}) {
    const float y = down ? 592.0f : 0.0f;
    Image(kEdge, 128, y, 512, 128, {.flip_y = down});
    Image(kEdge, 640, y, 512, 128, {.flip_x = true, .flip_y = down});
    for (const bool right : {false, true}) {
      Image(kCorner, right ? 1152.0f : 0.0f, y, 128, 128, {.flip_x = right, .flip_y = down});
      Image(kSide, right ? 1152.0f : 0.0f, down ? 360.0f : 128.0f, 128, 232, {.flip_x = right, .flip_y = down, .part = {0, 0, 128, 232}});
    }
  }
}

void Page::Ticker(const std::string& text, float cx, float y, float cap, float w) const {
  const float full = Width(text, cap);
  if (full <= w) return void(Text(text, cx, y, cap, {.align = Align::kCentre}));
  static std::string shown;  // one help line is on screen at a time
  static double since = 0;
  const double now = ImGui::GetTime();
  if (shown != text) shown = text, since = now;
  // Out at the left, then in again from the right edge.
  const float run = full + w, moved = std::fmod(std::max(0.0f, float(now - since) - 1.0f) * 67.0f, run), x = cx - w / 2;
  dl->PushClipRect(P(x, y - cap), P(x + w, y + cap * 2), true);
  Text(text, x - moved, y, cap);
  Text(text, x - moved + run, y, cap);
  dl->PopClipRect();
}

void Page::Title(const std::string& title, const std::string& subtitle) const {
  const Page& p = *this;
  p.Image(kHeadL, 0, 0, 512, 256);
  p.Image(kHeadR, 512, 0, 128, 256);
  for (int i = 0; i < 9; ++i)
    p.Image(Art(kTread0 + i % 6), float(i) * 26 - 18, 84 - float(i) * 0.95f, 46, 43,
            {.tint = IM_COL32(0xE8, 0xA5, 0x1F, i > 7 ? 153 : 235), .degrees = -2, .part = {8, 0, 48, 62}});
  p.Image(kTreadL, 0, 0, 512, 256);
  p.Image(kTreadR, 512, 0, 128, 256);
  p.Text(title, 228, 86, 38, {.slant = 0.2f, .degrees = -2.2f, .max_w = 520});
  p.Text("[" + subtitle + "]", 226, 136, 22, {.colour = IM_COL32(0xEB, 0xA5, 0x2A, 255), .slant = 0.2f, .degrees = -2.2f, .max_w = 460});
}

float Page::Button(const char* name, float x, float y, float h) const {
  if (burnout::controls_page::HasPromptGlyph(name))
    return burnout::controls_page::PromptGlyph(dl, name, P(x, y), h * s, Faded(kWhite, alpha)) / s;
  static const struct {
    const char* name;
    ImVec4 part;
  } kIcons[] = {{"A", {2, 3, 30, 30}},  {"B", {48, 2, 30, 30}},  {"X", {94, 2, 30, 30}},      {"Y", {2, 36, 30, 30}},
                {"LB", {6, 68, 51, 39}}, {"RB", {68, 68, 51, 39}}, {"DPad", {12, 196, 38, 38}}};
  for (const auto& i : kIcons)
    if (!std::strcmp(i.name, name)) {
      const float w = i.part.z * h / i.part.w;
      Image(kButtons, x, y, w, h, {.part = i.part});
      return w;
    }
  if (const auto* atlas = menu_patch::Buttons(); atlas && atlas->icons.count(name)) {  // the others, where the game's menu shows them
    const auto& i = atlas->icons.at(name);
    const float u0 = std::min(i.u0, i.u1) * 128, v0 = std::min(i.v0, i.v1) * 256, w = std::fabs(i.u1 - i.u0) * 128, d = std::fabs(i.v1 - i.v0) * 256;
    if (w > 0 && d > 0) {
      Image(kButtons, x, y, w * h / d, h, {.part = {u0, v0, w, d}});
      return w * h / d;
    }
  }
  return Text(name, x, y + h * 0.2f, h * 0.6f);
}

std::vector<float> Page::Prompts(const std::vector<Prompt>& prompts, float y, float x) const {
  std::vector<float> starts{x};
  Page hidden = *this;
  hidden.alpha = 0;  // measures a button without showing it
  for (auto p = prompts.rbegin(); p != prompts.rend(); ++p) {
    for (auto b = p->buttons.rbegin(); b != p->buttons.rend(); ++b) {
      const float h = std::strlen(*b) == 2 ? 27.0f : 29.0f;
      x -= hidden.Button(*b, 0, 0, h);
      Button(*b, x, y - 5 + (29 - h) * 0.5f, h);
      x -= 4;
    }
    x -= 5;
    x -= Text(p->text, x, y, 17, {.align = Align::kRight, .slant = 0.2f}) + 26;
    starts.push_back(x + 26);
  }
  std::reverse(starts.begin(), starts.end());
  return starts;
}

void Page::Pair(Art l, Art r, ImVec4 pl, ImVec4 pr, float x, float y, float w, float h, ImU32 tint) const {
  pl.z -= 1, pr.x += 1, pr.z -= 1;  // the seam's texel is each half's own
  Image(l, x, y, w * 0.5f, h, {.tint = tint, .part = pl});
  Image(r, x + w * 0.5f, y, w * 0.5f, h, {.tint = tint, .part = pr});
}
void Page::Selected(float cx, float cy, float w, float h) const {
  const float k = h / 57;
  Pair(kSelL, kSelR, {0, 20, 512, 77}, {0, 20, 512, 77}, cx - w / 2, cy - 35 * k, w, 77 * k, kWhite);
}
void Page::Dark(float cx, float cy, float w, float h, float a) const {
  const float k = h / 62;
  Pair(kDarkL, kDarkR, {0, 0, 512, 70}, {0, 0, 512, 70}, cx - w / 2, cy - 34 * k, w, 70 * k, Faded(kWhite, a));
}
void Page::Strip(float cy, float h, float x0, float x1) const {
  const float k = h / 106;
  Pair(kStripL, kStripR, {0, 1, 512, 126}, {0, 5.25f, 512, 122.4f}, x0, cy - 62 * k, x1 - x0, 126 * k, kWhite);
}
void Page::Brush(float cx, float cy, float w, float h, ImU32 tint, float a) const {
  Pair(kBrushL, kBrushR, {36, 3, 476, 50}, {0, 4, 462, 50}, cx - w / 2, cy - h / 2, w, h, Faded(tint, a));
}
void Page::YellowLine(float cx, float y, float w) const {
  Image(kLine, cx - w / 2, y - 7, w / 2, 14, {.part = {0, 18, 256, 19}});
  Image(kLine, cx, y - 7, w / 2, 14, {.flip_x = true, .part = {0, 18, 256, 19}});
}
void Page::Chevron(float cx, float cy, float h, bool left, float a) const {
  Image(kChevron, cx - h * 0.45f, cy - h / 2, h * 0.9f, h, {.tint = Faded(kWhite, a), .flip_x = left, .part = {6, 6, 52, 54}});
}
void Page::Wheel(Art wheel, float x, float y, float size, bool lit) const {
  Image(wheel, x, y, size, size, {.tint = lit ? kWhite : IM_COL32(105, 105, 105, 255)});
}
void Page::Segments(float x, float y, float w, int count, int on, float h) const {
  const float gap = 4, q = (w - float(count - 1) * gap) / float(count);
  for (int i = 0; i < count; ++i, x += q + gap) {
    Fill(x - 1.5f, y - 1.5f, q + 3, h + 3, IM_COL32(0, 0, 0, 191));
    Fill(x, y, q, h, IM_COL32(0xB9, 0xB2, 0xA4, 255));
    Fill(x + 2, y + 2, q - 4, h - 4, i < on ? kOrange : IM_COL32(0x1A, 0x16, 0x13, 255));
  }
}
void Page::Progress(float x, float y, float w, float part, float h) const {
  Fill(x - 2, y - 2, w + 4, h + 4, IM_COL32(0, 0, 0, 204));
  Fill(x, y, w, h, IM_COL32(0xB9, 0xB2, 0xA4, 255));
  Fill(x + 2, y + 2, w - 4, h - 4, IM_COL32(0x1A, 0x16, 0x13, 255));
  Fill(x + 2, y + 2, (w - 4) * std::clamp(part, 0.0f, 1.0f), h - 4, kOrange);
}

void Page::Folder(float x, float y, float w, float h, const std::vector<std::string>& tabs, int on) const {
  std::vector<std::pair<float, float>> at;  // each tab's left and width
  float tx = x + 18;
  for (const std::string& t : tabs) {
    const float tw = std::max(140.0f, Width(t, 14.5f) + 70);
    at.push_back({tx, tw});
    tx += tw - 12;
  }
  const auto tab = [&](size_t i) {
    Image(kFolder, at[i].first, y - 38, at[i].second, 42, {.tint = int(i) == on ? kWhite : IM_COL32(120, 112, 104, 255), .part = {38, 18, 88, 41}});
  };
  for (size_t i = 0; i < tabs.size(); ++i)
    if (int(i) != on) tab(i);
  const ImVec4 paper(20, 57, 778, 449);
  Image(kFolder, x - 4, y + 8, w + 8, h, {.tint = IM_COL32(0, 0, 0, 130), .part = paper});  // its shadow
  Image(kFolder, x, y, w, h, {.part = paper});
  if (on >= 0 && size_t(on) < tabs.size()) tab(size_t(on));
  for (size_t i = 0; i < tabs.size(); ++i)
    Text(tabs[i], at[i].first + at[i].second * 0.42f, y - 24, 14.5f, {.colour = int(i) == on ? kWhite : IM_COL32(0xC9, 0xB7, 0xA0, 255), .align = Align::kCentre, .max_w = at[i].second * 0.62f});
  dl->PushClipRect(P(x, y + 30), P(x + w - 8, y + h - 12), true);  // dirt, kept on the paper
  Image(kSplat, x + w - 300, y + h - 250, 330, 300, {.tint = IM_COL32(60, 50, 40, 90), .degrees = 180});
  Image(kSplat, x - 60, y + 40, 260, 230, {.tint = IM_COL32(60, 50, 40, 50)});
  for (int i = 0; i < 5; ++i)
    Image(kTyre, x + w * 0.42f + float(i) * 158, y + h - 70 - float(i) * 86.3f, 256, 96, {.tint = IM_COL32(20, 16, 12, 24), .degrees = -28.6f, .part = {0, 0, 250, 122}});
  dl->PopClipRect();
}
void Page::Sticker(rex::ui::ImmediateTexture* tex, float cx, float cy, float w, float degrees, bool on) const {
  if (!on) {  // an empty place: a dashed outline, the picture's grey print, a padlock
    const float q = w * 0.438f, my = cy - 2;
    const ImVec2 corner[4] = {{cx, my - q}, {cx + q, my}, {cx, my + q}, {cx - q, my}};
    dl->AddQuadFilled(P(cx, my - q), P(cx + q, my), P(cx, my + q), P(cx - q, my), Faded(IM_COL32(90, 78, 62, 26), alpha));
    const int dashes = 6;
    for (int e = 0; e < 4; ++e)
      for (int i = 0; i < dashes; ++i) {
        const ImVec2 a = corner[e], b = corner[(e + 1) & 3];
        const float t0 = float(i) / dashes, t1 = t0 + 0.57f / dashes;
        dl->AddLine(P(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0), P(a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1),
                    Faded(IM_COL32(0x8D, 0x82, 0x73, 255), alpha), 2.4f * s);
      }
  }
  if (tex) {
    const float half = w * (on ? 1.0f : 0.84f) * 0.5f * kStickerSide / kStickerIcon, r = degrees * 0.01745329f;
    const float cs = std::cos(r) * half, sn = std::sin(r) * half;
    const auto put = [&](float dx, float dy, ImU32 tint) {
      const float x = cx + dx, y = cy + dy;
      dl->AddImageQuad(reinterpret_cast<ImTextureID>(tex), P(x - cs + sn, y - sn - cs), P(x + cs + sn, y + sn - cs), P(x + cs - sn, y + sn + cs),
                       P(x - cs - sn, y - sn + cs), ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 1), ImVec2(0, 1), Faded(tint, alpha));
    };
    if (on) put(2, 5, IM_COL32(0, 0, 0, 110)), put(0, 0, kWhite);
    else put(0, -w * 0.02f, IM_COL32(255, 255, 255, 77));
  }
  if (!on) Image(kLock, cx + w * 0.12f, cy - w * 0.48f, w * 0.38f, w * 0.38f);
}
void Page::Stamp(const std::string& text, float cx, float cy, float cap, float degrees, ImU32 colour) const {
  const float tw = Width(text, cap), hw = (tw + cap * 1.5f) / 2, hh = cap, r = degrees * 0.01745329f, cs = std::cos(r), sn = std::sin(r);
  const auto at = [&](float x, float y) { return ImVec2(cx + x * cs - y * sn, cy + x * sn + y * cs); };
  const auto on = [&](float x, float y) { const ImVec2 q = at(x, y); return P(q.x, q.y); };
  dl->AddQuad(on(-hw, -hh), on(hw, -hh), on(hw, hh), on(-hw, hh), Faded(colour, alpha), cap * 0.17f * s);
  const ImVec2 q = at(-tw / 2, cap / 2);
  Text(text, q.x, q.y - cap, cap, {.colour = colour, .degrees = degrees, .outline = false});
}
void Page::Rank(const std::string& a, const std::string& b, const std::string& c, int rank) const {
  Image(kRankBack, 768, 0, 512, 256);
  if (rank >= 0 && rank < 10)
    Image(kRankPlates, 972, 72, 90, 90, {.degrees = 45, .part = {float(rank % 5) * 101.6f + 2, float(rank / 5) * 101.4f + 2, 99, 99}});
  if (rank == 10) {  // Elite: the sheet has its plate in two halves, side by side at the bottom
    constexpr float k = 90.0f / 99, w = 93 * k, top = 48 * k, bottom = 46 * k;  // (the other plates' scale)
    const auto half = [&](float px, float py, float rows, float h, float middle) {  // `middle`: along the turned plate
      Image(kRankPlates, 1017 - middle * 0.70711f - w / 2, 117 + middle * 0.70711f - h / 2, w, h, {.degrees = 45, .part = {px, py, 93, rows}});
    };
    half(6, 204, 48, top, -bottom / 2);
    half(107, 206, 46, bottom, top / 2);
  }
  if (rank >= 0 && rank < 10) {  // the top star glints as on the game's own badge: every 6.6 s, 0.9 s up and 1.2 s down
    const float t = float(std::fmod(ImGui::GetTime(), 6.6)), k = t < 0.9f ? t / 0.9f : std::max(0.0f, 1 - (t - 0.9f) / 1.2f);
    const ImVec2 c = P(1023, 81);
    for (int i = 0; i < 8 && k > 0; ++i) {
      const float a = float(i) * 0.7854f, len = (i % 2 ? 9.0f : 21.0f) * k * s, thick = 2.4f * k * s, x = std::cos(a), y2 = std::sin(a);
      dl->AddTriangleFilled(ImVec2(c.x - y2 * thick, c.y + x * thick), ImVec2(c.x + x * len, c.y + y2 * len), ImVec2(c.x + y2 * thick, c.y - x * thick), Faded(IM_COL32(255, 252, 232, 200), alpha));
    }
    dl->AddCircleFilled(c, 7 * k * s, Faded(IM_COL32(255, 252, 232, 90), alpha));
    dl->AddCircleFilled(c, 4.5f * k * s, Faded(kWhite, alpha));
  }
  const auto line = [&](const std::string& t, float x, float y, float cap, ImU32 col) {
    Text(t, x, y, cap, {.colour = col, .align = Align::kRight, .slant = 0.2f, .degrees = -2.2f, .max_w = 260});
  };
  static constexpr uint32_t kOfRank[11] = {0xA9D2E6, 0x86BFE0, 0x86C9B4, 0xA3C48F, 0xC2B96E, 0xD3B65A, 0xE0B548, 0xE08C4A, 0xEE5A63, 0xE2464D,
                                             0xE6C95C};  // (Elite: its star's gold; the game writes ELITE in near black)
  const uint32_t of = rank >= 0 && rank <= 10 ? kOfRank[rank] : 0xFFFFFF;
  line(a, 970, 74, 24, IM_COL32(of >> 16, (of >> 8) & 255, of & 255, 255));
  line(b, 948, 113, 20, kOrange);
  line(c, 968, 148, 20, kOrange);
}
void Page::Polaroid(ImTextureID cover, const std::string& caption, float x, float y, float w, float degrees) const {
  const float k = w / 256, r = degrees * 0.01745329f, cs = std::cos(r), sn = std::sin(r), cx = x + w / 2, cy = y + w / 2;
  auto turn = [&](float px, float py) {  // a point of the 256 x 256 card, turned about its middle
    const float dx = (px - 128) * k, dy = (py - 128) * k;
    return ImVec2(cx + dx * cs - dy * sn, cy + dx * sn + dy * cs);
  };
  auto at = [&](float px, float py) { const ImVec2 q = turn(px, py); return P(q.x, q.y); };
  for (int i = 3; i >= 0; --i) {  // a soft shadow
    const float g = float(i) * 4;
    dl->AddQuadFilled(at(12 - g, 14 - g), at(244 + g, 14 - g), at(244 + g, 250 + g), at(12 - g, 250 + g), Faded(IM_COL32(0, 0, 0, 60), alpha));
  }
  dl->AddQuadFilled(at(16, 14), at(240, 14), at(240, 202), at(16, 202), Faded(IM_COL32(0x16, 0x13, 0x10, 255), alpha));
  if (cover)
    dl->AddImageQuad(cover, at(16, 14), at(240, 14), at(240, 202), at(16, 202), ImVec2(0, 0), ImVec2(1, 0), ImVec2(1, 0.839f), ImVec2(0, 0.839f), Faded(kWhite, alpha));
  else {
    const ImVec2 m = turn(128, 108);
    Image(kTyre, m.x - 90 * k, m.y - 90 * k, 180 * k, 180 * k, {.tint = IM_COL32(255, 255, 255, 60), .degrees = degrees});
    Text("NO COVER", m.x, m.y - 9 * k, 18 * k, {.colour = kGrey, .align = Align::kCentre, .degrees = degrees, .outline = false});
  }
  Image(kPolaroid, x, y, w, w, {.degrees = degrees});
  const ImVec2 c = turn(128, 214);
  Text(caption, c.x, c.y, 15 * k, {.colour = kInk, .align = Align::kCentre, .degrees = degrees, .max_w = 206 * k, .outline = false});
  Image(kTape, x + w * 0.413f, y - w * 0.107f, w * 0.24f, w * 0.393f, {.tint = IM_COL32(255, 255, 255, 217), .degrees = 64, .part = {0, 0, 110, 250}});
}
ImVec2 Page::Tilted::At(float bx, float by) const {
  const float r = degrees * 0.01745329f, cs = std::cos(r), sn = std::sin(r);
  bx -= w / 2, by -= h / 2;
  return ImVec2(x + w / 2 + bx * cs - by * sn, y + h / 2 + bx * sn + by * cs);
}
void Page::BoardText(const Tilted& b, const std::string& text, float bx, float by, float cap, TextStyle o) const {
  float tw = Width(text, cap);
  if (o.max_w > 0 && tw > o.max_w) by += cap * (1 - o.max_w / tw) / 2, cap *= o.max_w / tw, tw = o.max_w;
  if (o.align == Align::kCentre) bx -= tw / 2;
  if (o.align == Align::kRight) bx -= tw;
  const ImVec2 at = b.At(bx, by + cap);
  Text(text, at.x, at.y - cap, cap, {.colour = o.colour, .degrees = b.degrees});
}
void Page::BoardLine(const Tilted& b, float by, float w) const {
  for (int i = 0; i < 2; ++i) {  // the two halves, as YellowLine's
    const ImVec2 at = b.At(b.w / 2 + (i ? w : -w) / 4, by);
    Image(kLine, at.x - w / 4, at.y - 7, w / 2, 14, {.degrees = b.degrees, .flip_x = i == 1, .part = {0, 18, 256, 19}});
  }
}
void Page::Photo(Art photo, float x, float y, float w, float h) const {
  Fill(x - 2, y - 2, w + 4, h + 4, IM_COL32(0, 0, 0, 150));
  Fill(x, y, w, h, IM_COL32(0xEF, 0xEC, 0xE4, 255));
  Image(photo, x + 5, y + 5, w - 10, h - 10, {.part = {16, 40, 226, std::min(126.0f, 226 * (h - 10) / (w - 10))}});  // the picture inside the game's own frame
}
void Page::Board(float x, float y, float w, float h, float degrees) const {
  const float r = degrees * 0.01745329f, cs = std::cos(r), sn = std::sin(r), cx = x + w / 2, cy = y + h / 2;
  // A piece at (px, py) of the board, itself turned by `quarter` turns about its own middle.
  auto piece = [&](float px, float py, float pw, float ph, float quarter, const ImVec4& part, bool fx, bool fy) {
    const float mx = px + pw / 2 - w / 2, my = py + ph / 2 - h / 2;
    Image(kTorn, cx + mx * cs - my * sn - pw / 2, cy + mx * sn + my * cs - ph / 2, pw, ph,
          {.degrees = degrees + quarter * 90, .flip_x = fx, .flip_y = fy, .part = part});
  };
  auto at = [&](float px, float py) { return P(cx + (px - w / 2) * cs - (py - h / 2) * sn, cy + (px - w / 2) * sn + (py - h / 2) * cs); };
  for (int i = 3; i >= 0; --i) {  // a soft shadow, then the board
    const float g = float(i) * 5 - 4;
    dl->AddQuadFilled(at(-g, -g), at(w + g, -g), at(w + g, h + g), at(-g, h + g), Faded(IM_COL32(9, 8, 7, i ? 38 : 226), alpha));
  }
  constexpr float kStep = 128, kEdgeH = 12;
  for (float i = 0; i < w; i += kStep) {
    const float ww = std::min(kStep, w - i), cut = i > 0 ? 8.0f : 0.0f;
    piece(i, -2, ww, kEdgeH, 0, {cut, 17, ww - cut, 17}, false, false);
    piece(w - i - ww, h - kEdgeH + 2, ww, kEdgeH, 0, {cut, 17, ww - cut, 17}, true, true);
  }
  for (float i = 0; i < h; i += kStep) {
    const float hh = std::min(kStep, h - i), len = std::max(hh - 8, 8.0f);
    piece(-2 + kEdgeH / 2 - hh / 2, i + hh / 2 - kEdgeH / 2, hh, kEdgeH, -1, {8, 17, len, 17}, false, false);
    piece(w + 2 - kEdgeH / 2 - hh / 2, i + hh / 2 - kEdgeH / 2, hh, kEdgeH, 1, {8, 17, len, 17}, false, false);
  }
}

float Glide::Step(float target, double now, double seconds) {
  if (start < 0) at = from = to = target, start = now;
  if (target != to) from = at, to = target, start = now;
  const float t = float(std::clamp((now - start) / seconds, 0.0, 1.0)), e = 1 - (1 - t) * (1 - t);
  return at = from + (to - from) * e;
}

}  // namespace burnout::menu_style
