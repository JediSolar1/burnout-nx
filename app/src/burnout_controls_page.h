// burnout-nx (2026-12-19, the owner's design): the CONTROLS screens, the Race Overlay (a controller with its actions
// called out) and Controller Bindings (the player's settings and the list of actions). One page for both of the game's
// menus that open it (Driver Details > Settings and Pause > Options); burnout_mod_pages.cpp opens and closes it, holds
// the game's input and keeps the game's own menus hidden under it.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <imgui.h>

namespace rex::ui {
class ImmediateDrawer;
}  // namespace rex::ui

namespace burnout::controls_page {

// This frame's presses, as the page's host reads them for all its pages.
struct Keys {
  bool up = false, down = false, left = false, right = false;
  bool confirm = false, back = false;
  bool previous = false, next = false;  // L and R
};

// The page was opened from a menu: the Race Overlay, at its top.
void Open();
// One frame. `active`: the page has the controllers (not while it opens). False: the player left the page.
bool Draw(const ImGuiIO& io, ImDrawList* dl, rex::ui::ImmediateDrawer* drawer, const Keys& keys, bool active);
// The page closes, by the player or by anything else: changes not yet written go to the player's file.
void Close();

// ---- The Switch's button symbols, for every page of the port ----
// The artwork as a texture; once, the first time there is a drawer.
void LoadArt(rex::ui::ImmediateDrawer* drawer);
// The symbol of the Switch button that presses the Xbox button `name` ("A", "LB" ...) in the menus, `h` high with its top
// left at `at`: the room it takes. 0 when there is no such button, no artwork yet, or
// the prompts show the Xbox 360's buttons (menu_patch::Icons360). The CONTROLS screens themselves always show the Switch's.
float PromptGlyph(ImDrawList* dl, const char* name, ImVec2 at, float h, ImU32 tint = IM_COL32_WHITE);
bool HasPromptGlyph(const char* name);
// A symbol's shape ("A", "ZR", "PLUS", "RS" ...), 64 x 64 bytes of coverage; empty when there is none. Any thread.
std::vector<uint8_t> GlyphCoverage(const std::string& name);

}  // namespace burnout::controls_page
