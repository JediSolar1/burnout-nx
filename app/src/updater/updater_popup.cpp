// burnout-nx (the in-game updater): the popup's picture (updater_popup.h). Shapes and the menu font only: no textures,
// no ImGui window, no SDK code, so tools/tests/updater_popup_render.cpp can draw it on a PC without the game.
//
// An angular gunmetal panel with a steel rim and an orange inner line; BURNOUT / REVENGE in bold slanted type; an
// orange band with the heading and three slashes; the message; the two versions on dark slanted plates with an arrow
// between them; the four prompts in the controllers' colours; hazard stripes and a green shield at the foot.
#include "updater_popup.h"

#include <rex/input/player_controls.h>

#include "../burnout_controls_page.h"  // PromptGlyph
#include "../burnout_menu_patch.h"  // Icons360

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>

namespace burnout::updater {
namespace {

// The palette: gunmetal, Burnout orange, the controllers' colours.
const ImU32 kPanel = IM_COL32(24, 26, 30, 242);
const ImU32 kEdge = IM_COL32(96, 102, 110, 255);
const ImU32 kOrange = IM_COL32(255, 122, 18, 255);
const ImU32 kOrangeDark = IM_COL32(196, 72, 8, 255);
const ImU32 kAmber = IM_COL32(255, 176, 40, 255);
const ImU32 kInk = IM_COL32(18, 14, 10, 255);
const ImU32 kWhite = IM_COL32(244, 244, 244, 255);
const ImU32 kGrey = IM_COL32(170, 174, 180, 255);
const ImU32 kHazard = IM_COL32(240, 150, 20, 255);
const ImU32 kGreen = IM_COL32(60, 176, 64, 255);
const ImU32 kYellow = IM_COL32(236, 190, 28, 255);
const ImU32 kRed = IM_COL32(214, 44, 40, 255);
const ImU32 kBlue = IM_COL32(30, 120, 220, 255);
constexpr float kShear = 0.21f;  // the menus' italic slant

// ---- Drawing helpers ------------------------------------------------------------------------------------------------
float TextW(ImFont* f, float size, const std::string& t) { return f->CalcTextSizeA(size, FLT_MAX, 0.0f, t.c_str()).x; }

void Italic(ImDrawList* dl, ImFont* f, float size, ImVec2 at, ImU32 col, const std::string& text, bool shadow = true) {
  auto draw = [&](ImVec2 p, ImU32 c) {
    const int first = dl->VtxBuffer.Size;
    dl->AddText(f, size, p, c, text.c_str());
    const float base = p.y + size;
    for (int i = first; i < dl->VtxBuffer.Size; ++i) dl->VtxBuffer[i].pos.x += (base - dl->VtxBuffer[i].pos.y) * kShear;
  };
  if (shadow) draw(ImVec2(at.x + size * 0.06f, at.y + size * 0.06f), IM_COL32(0, 0, 0, 200));
  draw(at, col);
}

// Bold: the text drawn three times a hair apart (the menu font has one weight).
void Bold(ImDrawList* dl, ImFont* f, float size, ImVec2 at, ImU32 col, const std::string& text) {
  Italic(dl, f, size, ImVec2(at.x + size * 0.05f, at.y + size * 0.05f), IM_COL32(0, 0, 0, 220), text, false);
  Italic(dl, f, size, ImVec2(at.x + size * 0.025f, at.y), col, text, false);
  Italic(dl, f, size, at, col, text, false);
}

// A slanted quad from x0 to x1 (the slant leaning right like the type).
void Slant(ImDrawList* dl, float x0, float x1, float y0, float y1, ImU32 col) {
  const float s = (y1 - y0) * kShear;
  dl->AddQuadFilled(ImVec2(x0 + s, y0), ImVec2(x1 + s, y0), ImVec2(x1, y1), ImVec2(x0, y1), col);
}

void HazardStripes(ImDrawList* dl, float x0, float x1, float y0, float y1, float alpha) {
  const float h = y1 - y0, w = h * 0.7f;
  dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y1), true);
  dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), IM_COL32(12, 12, 12, int(220 * alpha)));
  const ImU32 c = (kHazard & 0x00FFFFFF) | (ImU32(255 * alpha) << 24);
  for (float x = x0 - h; x < x1; x += w * 2.0f)
    dl->AddQuadFilled(ImVec2(x + h, y0), ImVec2(x + h + w, y0), ImVec2(x + w, y1), ImVec2(x, y1), c);
  dl->PopClipRect();
}

// A round button in its colour with its letter, then the action. Returns the room taken.
float Prompt(ImDrawList* dl, ImFont* f, float size, ImVec2 at, const char* letter, ImU32 col, const char* action,
             bool measure_only = false) {
  const float r = size * 0.62f;
  const float w = 2.0f * r + size * 0.4f + TextW(f, size, action) + size * 0.4f;
  if (measure_only) return w;
  const ImVec2 c(at.x + r, at.y + size * 0.5f);
  // 2026-12-19: the Switch button that presses it, as on every page (the player's bindings).
  if (burnout::controls_page::PromptGlyph(dl, letter, ImVec2(c.x - r * 1.1f, c.y - r * 1.1f), r * 2.2f) > 0.0f) {
    Italic(dl, f, size, ImVec2(at.x + 2.0f * r + size * 0.4f, at.y), kWhite, action);
    return w;
  }
  const std::string named = burnout::menu_patch::Icons360()
                                ? std::string()
                                : rex::input::controls::MenuButton(rex::input::controls::ControlByXboxName(letter));
  if (!named.empty()) letter = named.c_str();
  dl->AddCircleFilled(ImVec2(c.x + 1.5f, c.y + 2.0f), r, IM_COL32(0, 0, 0, 160));
  dl->AddCircleFilled(c, r, col);
  dl->AddCircle(c, r, IM_COL32(255, 255, 255, 150), 0, std::max(1.0f, size * 0.07f));
  const float lw = TextW(f, size * 0.85f, letter);
  dl->AddText(f, size * 0.85f, ImVec2(c.x - lw * 0.5f, c.y - size * 0.45f), kWhite, letter);
  Italic(dl, f, size, ImVec2(at.x + 2.0f * r + size * 0.4f, at.y), kWhite, action);
  return w;
}

void Shield(ImDrawList* dl, ImVec2 at, float h) {
  const float w = h * 0.82f;
  const ImVec2 pts[] = {ImVec2(at.x, at.y + h * 0.12f), ImVec2(at.x + w * 0.5f, at.y), ImVec2(at.x + w, at.y + h * 0.12f),
                        ImVec2(at.x + w, at.y + h * 0.5f), ImVec2(at.x + w * 0.5f, at.y + h),
                        ImVec2(at.x, at.y + h * 0.5f)};
  dl->AddConvexPolyFilled(pts, 6, kGreen);
  dl->AddPolyline(pts, 6, IM_COL32(255, 255, 255, 170), ImDrawFlags_Closed, std::max(1.0f, h * 0.07f));
  dl->AddLine(ImVec2(at.x + w * 0.25f, at.y + h * 0.5f), ImVec2(at.x + w * 0.45f, at.y + h * 0.68f), kWhite, h * 0.12f);
  dl->AddLine(ImVec2(at.x + w * 0.45f, at.y + h * 0.68f), ImVec2(at.x + w * 0.78f, at.y + h * 0.3f), kWhite, h * 0.12f);
}

// A version plate: a dark slanted strip with "LABEL: vX.Y.Z".
void VersionPlate(ImDrawList* dl, ImFont* f, float size, float x0, float x1, float y, const char* label,
                  const std::string& version, ImU32 version_col) {
  const float h = size * 1.7f;
  Slant(dl, x0, x1, y, y + h, IM_COL32(8, 8, 10, 220));
  Slant(dl, x0, x1, y, y + 2.0f, kEdge);
  const std::string l = std::string(label) + ":  ", v = "v" + version;
  const float tw = TextW(f, size * 0.8f, l) + TextW(f, size * 1.15f, v);
  const float tx = (x0 + x1) * 0.5f - tw * 0.5f + h * kShear * 0.5f;
  Italic(dl, f, size * 0.8f, ImVec2(tx, y + (h - size * 0.8f) * 0.5f), kGrey, l);
  Bold(dl, f, size * 1.15f, ImVec2(tx + TextW(f, size * 0.8f, l), y + (h - size * 1.15f) * 0.5f), version_col, v);
}

}  // namespace

void DrawPopup(ImDrawList* dl, ImFont* font, float W, float H, const PopupView& v) {
  const Phase phase = v.phase;
  const OfferInfo& info_ = v.info;
  const float u = H / 720.0f;
  const float size = 22.0f * u;  // the popup's own scale; the menu font gives the face only
  const float pw = std::min(W - 40.0f * u, 800.0f * u), ph = 300.0f * u;
  const float x0 = (W - pw) * 0.5f, y0 = (H - ph) * 0.5f, x1 = x0 + pw, y1 = y0 + ph;
  const float cut = 22.0f * u;
  const float in = std::min(1.0f, std::max(0.0f, v.seconds_shown / 0.18f));
  dl->AddRectFilled(ImVec2(0, 0), ImVec2(W, H), IM_COL32(0, 0, 0, int(110 * in)));

  // The panel: clipped corners, a lighter top half, a steel rim and an orange inner line.
  const ImVec2 outline[] = {ImVec2(x0 + cut, y0), ImVec2(x1, y0), ImVec2(x1, y1 - cut), ImVec2(x1 - cut, y1),
                            ImVec2(x0, y1), ImVec2(x0, y0 + cut)};
  const ImVec2 shadow[] = {ImVec2(x0 + cut + 8 * u, y0 + 8 * u), ImVec2(x1 + 8 * u, y0 + 8 * u),
                           ImVec2(x1 + 8 * u, y1 - cut + 8 * u), ImVec2(x1 - cut + 8 * u, y1 + 8 * u),
                           ImVec2(x0 + 8 * u, y1 + 8 * u), ImVec2(x0 + 8 * u, y0 + cut + 8 * u)};
  dl->AddConvexPolyFilled(shadow, 6, IM_COL32(0, 0, 0, 120));
  dl->AddConvexPolyFilled(outline, 6, kPanel);
  dl->PushClipRect(ImVec2(x0, y0), ImVec2(x1, y0 + ph * 0.45f), true);
  const ImVec2 top[] = {ImVec2(x0 + cut, y0), ImVec2(x1, y0), ImVec2(x1, y0 + ph * 0.45f),
                        ImVec2(x0, y0 + ph * 0.45f), ImVec2(x0, y0 + cut)};
  dl->AddConvexPolyFilled(top, 5, IM_COL32(40, 43, 49, 120));
  dl->PopClipRect();
  for (int k = 0; k < 14; ++k) {  // brushed-metal streaks
    const float sy = y0 + 12 * u + float((k * 37) % 270) * u, sx = x0 + float((k * 113) % 700) * u * pw / (800 * u);
    dl->AddLine(ImVec2(sx, sy), ImVec2(std::min(sx + 90 * u, x1 - 4 * u), sy - 2 * u), IM_COL32(255, 255, 255, 10),
                1.0f);
  }
  dl->AddPolyline(outline, 6, kEdge, ImDrawFlags_Closed, 3.0f * u);
  const float m = 6.0f * u;
  const ImVec2 inner[] = {ImVec2(x0 + cut + m * 0.6f, y0 + m), ImVec2(x1 - m, y0 + m), ImVec2(x1 - m, y1 - cut - m * 0.6f),
                          ImVec2(x1 - cut - m * 0.6f, y1 - m), ImVec2(x0 + m, y1 - m), ImVec2(x0 + m, y0 + cut + m * 0.6f)};
  dl->AddPolyline(inner, 6, IM_COL32(255, 122, 18, 110), ImDrawFlags_Closed, 1.5f * u);

  // The title block: BURNOUT over REVENGE, then the orange band with UPDATE AVAILABLE and its slashes.
  const float tx = x0 + 34 * u, ty = y0 + 18 * u;
  Bold(dl, font, size * 2.0f, ImVec2(tx, ty), kOrange, "BURNOUT");
  const float bw = TextW(font, size * 2.0f, "BURNOUT");
  Italic(dl, font, size * 1.05f, ImVec2(tx + bw - TextW(font, size * 1.05f, "REVENGE") + 8 * u, ty + size * 1.95f),
         kWhite, "REVENGE");
  const float band_x0 = tx + bw + 36 * u, band_x1 = x1 - 70 * u, band_y0 = y0 + 22 * u, band_y1 = band_y0 + 52 * u;
  Slant(dl, band_x0, band_x1, band_y0, band_y1, kOrangeDark);
  Slant(dl, band_x0 + 3 * u, band_x1 - 3 * u, band_y0 + 3 * u, band_y1 - 3 * u, kOrange);
  Slant(dl, band_x0 + 3 * u, band_x1 - 3 * u, band_y0 + 3 * u, band_y0 + 12 * u, IM_COL32(255, 170, 90, 120));
  const char* heading = phase == Phase::kFailed ? "UPDATE FAILED"
                        : phase == Phase::kDownloading ? "UPDATING"
                        : phase == Phase::kRestart ? "RESTARTING"
                                                   : "UPDATE AVAILABLE";
  const float hs = size * 1.5f;
  Bold(dl, font, hs, ImVec2((band_x0 + band_x1) * 0.5f - TextW(font, hs, heading) * 0.5f, band_y0 + (52 * u - hs) * 0.5f),
       kInk, heading);
  for (int k = 0; k < 3; ++k) {
    const float sx = band_x1 + 8 * u + float(k) * 16 * u;
    Slant(dl, sx, sx + 9 * u, band_y0, band_y1, kOrange);
  }
  if (info_.preview) Italic(dl, font, size * 0.7f, ImVec2(band_x1 - 70 * u, band_y1 + 4 * u), kAmber, "PREVIEW");

  // The message and the two versions.
  const float my = y0 + 96 * u;
  std::string line = "A newer build of the port is ready to install.";
  if (phase == Phase::kDownloading) line = "Downloading and checking the update...";
  else if (phase == Phase::kRestart) line = "Installed. Starting the new version...";
  else if (phase == Phase::kFailed) line = "Nothing was changed.";
  else if (phase == Phase::kPreviewDone) line = "Preview only: nothing was downloaded or changed.";
  Italic(dl, font, size * 1.2f, ImVec2((x0 + x1) * 0.5f - TextW(font, size * 1.2f, line) * 0.5f, my), kWhite, line);
  const float vy = my + 44 * u, gap = 70 * u, plate = (pw - 120 * u - gap) * 0.5f;
  VersionPlate(dl, font, size, x0 + 60 * u, x0 + 60 * u + plate, vy, "CURRENT", info_.current, kWhite);
  VersionPlate(dl, font, size, x1 - 60 * u - plate, x1 - 60 * u, vy, "AVAILABLE", info_.available, kAmber);
  {  // the arrow between them
    const float ax = (x0 + x1) * 0.5f, ay = vy + size * 0.85f, ah = 16 * u;
    dl->AddTriangleFilled(ImVec2(ax, ay - ah), ImVec2(ax + ah * 0.8f, ay), ImVec2(ax - ah * 0.8f, ay), kOrange);
    dl->AddRectFilled(ImVec2(ax - ah * 0.28f, ay), ImVec2(ax + ah * 0.28f, ay + ah * 0.9f), kOrange);
  }

  // The buttons, or the progress, or the reason.
  const float py = vy + size * 1.7f + 28 * u;
  dl->AddLine(ImVec2(x0 + 30 * u, py - 12 * u), ImVec2(x1 - 30 * u, py - 12 * u), IM_COL32(255, 255, 255, 30), 1.0f);
  const float ps = size * 0.9f;
  if (phase == Phase::kOffer) {
    struct P {
      const char* letter;
      ImU32 col;
      const char* action;
    };
    const P prompts[] = {{"A", kGreen, "INSTALL & RESTART"}, {"Y", kYellow, "INSTALL + KEEP BACKUP"},
                         {"B", kRed, "NOT NOW"}, {"X", kBlue, "SKIP THIS VERSION"}};
    float total = 0.0f;
    for (const P& p : prompts) total += Prompt(dl, font, ps, ImVec2(), p.letter, p.col, p.action, true);
    const float sep = 22 * u;
    total += sep * 3;
    float scale = 1.0f;
    if (total > pw - 50 * u) scale = (pw - 50 * u) / total;  // narrow screens: the row shrinks
    float px = (x0 + x1) * 0.5f - total * scale * 0.5f;
    for (int k = 0; k < 4; ++k) {
      px += Prompt(dl, font, ps * scale, ImVec2(px, py), prompts[k].letter, prompts[k].col, prompts[k].action);
      if (k < 3) {
        const float sx = px + sep * scale * 0.5f;
        Slant(dl, sx - 1 * u, sx + 1 * u, py - 2 * u, py + ps * scale + 2 * u, IM_COL32(255, 255, 255, 70));
        px += sep * scale;
      }
    }
  } else if (phase == Phase::kDownloading || phase == Phase::kRestart) {
    const float p = phase == Phase::kRestart ? 1.0f : std::clamp(v.progress, 0.0f, 1.0f);
    const float bx0 = x0 + 60 * u, bx1 = x1 - 60 * u, by0 = py, by1 = py + 22 * u;
    Slant(dl, bx0, bx1, by0, by1, IM_COL32(8, 8, 10, 230));
    if (p > 0.0f) Slant(dl, bx0, bx0 + (bx1 - bx0) * p, by0, by1, kOrange);
    char pct[48];
    std::snprintf(pct, sizeof(pct), "%d%%", int(p * 100.0f + 0.5f));
    Italic(dl, font, ps, ImVec2((bx0 + bx1) * 0.5f - TextW(font, ps, pct) * 0.5f, by0 + (22 * u - ps) * 0.5f), kWhite,
           pct);
  } else {  // failed, or the preview's note: the reason and B
    const std::string& why = v.message;
    std::string shown = why;
    while (shown.size() > 8 && TextW(font, ps * 0.85f, shown) > pw - 260 * u) shown = shown.substr(0, shown.size() - 4) + "...";
    Italic(dl, font, ps * 0.85f, ImVec2(x0 + 40 * u, py + 2 * u), phase == Phase::kFailed ? kAmber : kGrey, shown);
    Prompt(dl, font, ps, ImVec2(x1 - 40 * u - Prompt(dl, font, ps, ImVec2(), "B", kRed, "CLOSE", true), py), "B", kRed,
           "CLOSE");
  }

  // The foot: hazard stripes, and the promise that nothing is downloaded before a choice.
  const float fy0 = y1 - 40 * u, fy1 = y1 - 18 * u;
  HazardStripes(dl, x0 + 16 * u, x0 + 200 * u, fy0, fy1, 0.85f);
  const char* foot = phase == Phase::kDownloading ? "Do not turn off the console or remove the SD card"
                                                  : "Download begins only after you choose an install option";
  const float fs = size * 0.78f, sh = 20 * u;
  const float fx = x1 - 50 * u - sh - TextW(font, fs, foot);
  Italic(dl, font, fs, ImVec2(fx, fy0 + (fy1 - fy0 - fs) * 0.5f), kGrey, foot);
  Slant(dl, x1 - 44 * u - sh, x1 - 42 * u - sh, fy0, fy1, IM_COL32(255, 255, 255, 70));
  Shield(dl, ImVec2(x1 - 30 * u - sh, fy0 - 1 * u), sh + 3 * u);
}


}  // namespace burnout::updater
