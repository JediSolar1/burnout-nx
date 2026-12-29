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

#include "renut_engine/gpu/overlay/sdk_context_scope.h"
#include <rex/input/player_controls.h>
#include <rex/platform.h>
#include "burnout_controls_page.h"  // 2026-12-19: the CONTROLS screens

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/mod_rules.h>
#include <rex/filesystem/burnout_mods.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/image_decode.h>
#include <rex/ui/overlay/achievement_icon_cache.h>

#include "burnout_achievement_categories.h"
#include "burnout_menu_patch.h"
#include "burnout_menu_style.h"
#include "updater/updater_popup.h"
#include "game_menu.h"
#include "mp/mp_online.h"
#include <rex/kernel/xam/online_provider.h>

// Not in a build for players (CMake: BURNOUT_TEST_PAGES=OFF).
#if BURNOUT_TEST_PAGES
REXCVAR_DEFINE_STRING(mod_pages_test_keys, "", "Burnout/Mods",
                      "Test runs only: keys pressed on an open JUKEBOX or MODS page, one every 0.8 s, from the page's "
                      "opening: U D L R A B, T for LT, Q and E for L and R (a scripted pad does not reach the pages). "
                      "Empty: the pad only");
REXCVAR_DEFINE_STRING(mod_pages_test_open, "", "Burnout/Mods",
                      "Test runs only: a page opened by itself 20 s after the start, with no menu: 'mods', or a "
                      "plugin's id ('jukebox'), or 'achievements', 'config', 'controls' or 'options'. Empty: pages open from the game's menus only");
REXCVAR_DEFINE_INT32(mod_pages_test_open_at, 20, "Burnout/Mods",
                     "Test runs only: the second mod_pages_test_open opens its page (20; later to have the front end "
                     "behind the page instead of the opening movies)");
#define TEST_PAGE(name) REXCVAR_GET(mod_pages_test_##name)
#else
#define TEST_PAGE(name) Test_##name()
static std::string Test_open() { return {}; }
static std::string Test_keys() { return {}; }
static int Test_open_at() { return 0; }
#endif

#if BANJO_RENUT_RENDERER
namespace renut::gpu {
std::string OverlayDiag();  // overlay/overlay_drawer.cpp (base port 436)
}
#endif

namespace burnout::mod_pages {
namespace {
namespace ms = burnout::menu_style;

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
  std::string sub, extra;  // MP-B 0.3.1 (styled pages)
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
  bool back_event = false;      // MP-B 0.1.0: B goes to the page (BNX_PAGE_BACK)
  uint32_t select_serial = 0;   // the page's last cursor request
  // 0.5.2: the panel layout (BnxPageView.layout and what follows it)
  uint32_t layout = 0;
  std::string row_action, alt_button, alt_action;
  bool panel_show = false;
  std::string panel_heading, panel_source, panel_line[3], panel_note;
  uint64_t art_key = 0;
  bool art_badge = false;
  // MP-B 0.3.1: the online menus' own layouts (BnxPageView.style and what follows it)
  uint32_t style = 0;
  std::string title, subtitle, help, panel_extra[2];
  bool credits = false;
  uint32_t action_serial = 0;
  std::vector<std::pair<std::string, std::string>> details;  // 0.2.0: OPTIONS: what is inside the chosen menu
  std::string badge[3];        // 0.2.0: the lines beside the rank badge
  bool action_primed = false;  // the serial of this opening's first reading is taken without acting on it
};

// 0.5.2: a page's pictures (the Jukebox's album covers), made once per key and kept; six at most, the oldest unused
// one given up for a new one (never one drawn in the last second: the GPU may still read it).
struct ArtTexture {
  uint64_t key = 0;
  std::unique_ptr<rex::ui::ImmediateTexture> tex;
  double used = 0.0;
};
constexpr size_t kArtTextures = 6;
constexpr uint32_t kArtMaxSide = 512;

// 0.5.2: the CONFIGURATION page's rows: the game menu's Settings rows with these keys, in the menu's order. The others
// (rumble, the Xbox layout, the menu's look and buttons, the Joy-Con keys) stay in the game menu and in the file.
const char* const kConfigKeys[] = {"language", "frame_cap", "banjo_renut_render_height_handheld",
                                   "banjo_renut_dynamic_resolution_handheld", "banjo_renut_render_height_docked",
                                   "banjo_renut_dynamic_resolution_docked", "ssasr_brightness", "banjo_renut_smaa",
                                   // MP-B 0.3.4 (owner, 2026-12-11: "the new settings options from this new base like
                                   // LSFG"): the rows ports 728-731 gave the game menu's Settings: anti-aliasing per
                                   // console mode (Off / SMAA / FXAA, in place of the SMAA row), the upscale filter
                                   // (Nearest / Bilinear / FSR Full / FSR Lite), frame generation and its network.
                                   "renut_aa_handheld", "renut_aa_docked",
                                   // The base's port 1866: what adjusts TAA, one of the anti-aliasing choices.
                                   "renut_taa_frames", "renut_taa_motion", "renut_taa_ghost_removal",
                                   "renut_taa_flicker", "renut_taa_sharpness", "renut_taa_jitter", "renut_taa_objects",
                                   "banjo_renut_upscale_filter", "renut_mako_sharpness",
                                   "renut_lsfg_mode", "renut_lsfg_performance", "renut_lsfg_flow",
                                   "renut_lsfg_height_handheld", "renut_lsfg_height_docked",
                                   "msaa_level", "msaa_level_handheld", "msaa_level_docked", "four_core_mode",
                                   "banjo_show_fps", "burnout_360_icons"};
// The rows that are not here on purpose: CONTROLS has them, or they are about the six-button menu itself. Any other row
// a later base brings is put at the end of the page by itself (owner, 2026-12-29: the page has the base's new settings).
bool ConfigElsewhere(const std::string& key) {
  return key == "input_xbox_layout" || key.starts_with("input_joycon_") || key == "input_right_stick_throttle" ||
         key == "input_rumble" || key == "input_rumble_intensity" || key == "input_menu_combo" || key.starts_with("menu_");
}
// The concept's names for them (upper case, as the game's menus).
const char* ConfigLabel(const std::string& key, const std::string& fallback) {
  static const std::pair<const char*, const char*> kNames[] = {
      {"language", "LANGUAGE"}, {"frame_cap", "FRAMERATE CAP"},
      {"banjo_renut_render_height_handheld", "FIXED HANDHELD RESOLUTION"},
      {"banjo_renut_dynamic_resolution_handheld", "HANDHELD DYNAMIC RESOLUTION"},
      {"banjo_renut_render_height_docked", "FIXED DOCKED RESOLUTION"},
      {"banjo_renut_dynamic_resolution_docked", "DOCKED DYNAMIC RESOLUTION"}, {"ssasr_brightness", "BRIGHTNESS"},
      {"banjo_renut_smaa", "SMAA"}, {"msaa_level", "MSAA"}, {"four_core_mode", "4-CORE MODE"},
      {"renut_aa_handheld", "HANDHELD ANTI-ALIASING"}, {"renut_aa_docked", "DOCKED ANTI-ALIASING"},
      {"renut_taa_frames", "TAA FRAMES BLENDED"}, {"renut_taa_motion", "TAA CLEARNESS IN MOTION"},
      {"renut_taa_ghost_removal", "TAA GHOST REMOVAL"}, {"renut_taa_flicker", "TAA FLICKER REDUCTION"},
      {"renut_taa_sharpness", "TAA SHARPNESS"}, {"renut_taa_jitter", "TAA PIXEL SHIFT"},
      {"renut_taa_objects", "TAA MOVING OBJECTS"},
      {"banjo_renut_upscale_filter", "UPSCALE FILTER"}, {"renut_lsfg_mode", "FRAME GENERATION (LSFG)"},
      {"renut_lsfg_performance", "FRAME GENERATION MODEL"}, {"renut_lsfg_flow", "FRAME GENERATION DETAIL"},
      {"renut_lsfg_height_handheld", "HANDHELD GENERATED FRAME SIZE"},
      {"renut_lsfg_height_docked", "DOCKED GENERATED FRAME SIZE"}, {"renut_mako_sharpness", "MAKO SHARPNESS"},
      {"msaa_level_handheld", "HANDHELD MSAA"}, {"msaa_level_docked", "DOCKED MSAA"},
     
      {"banjo_show_fps", "FPS COUNTER"}, {"burnout_360_icons", "360 ICONS"}};
  for (const auto& [k, n] : kNames)
    if (key == k) return n;
  return fallback.c_str();
}

// 2026-12-19 (the owner: "simple details below descriptions for what each option does ... how it affects performance,
// whats best for performance, quality and whats default"): in plain words, for each row. The values are the keys' own
// (as GameMenuDialog::Choice::raw). `def` is what this game ships with (app/burnout_switch*.toml, else the key's own
// default), which is not always the base menu's default_choice. Empty: no such line.
struct ConfigInfo {
  const char *key, *what, *speed;
  const char *fastest, *best, *def;
};
const ConfigInfo* FindConfigInfo(const std::string& key) {
  static const ConfigInfo kInfo[] = {
      {"language", "The game's language. System uses the language of your Switch.", "No effect.", "", "", "System"},
      {"frame_cap", "The most frames per second the game may show.",
       "A cap does not make the game faster. A low cap can feel steadier.", "Off", "", "Off"},
      {"banjo_renut_render_height_handheld",
       "Size of the 3D picture in handheld mode. Used while handheld dynamic resolution is off.",
       "Lower is faster but blurrier. SSAA is drawn larger than the screen: sharpest, and slow.", "540", "1080", "720"},
      {"banjo_renut_dynamic_resolution_handheld",
       "Makes the 3D picture smaller for a moment when the game gets busy.",
       "On is steadier but can look blurrier.", "true", "false", "false"},
      {"banjo_renut_render_height_docked",
       "Size of the 3D picture on the TV. Used while docked dynamic resolution is off.",
       "Lower is faster but blurrier.", "720", "1080", "720"},
      {"banjo_renut_dynamic_resolution_docked",
       "Lets the 3D picture change size on the TV, always near full size.",
       "On is sharper but slower than the fixed 1280x720.", "false", "true", "false"},
      {"ssasr_brightness", "Makes the picture darker or brighter. 0 is the game's own look.", "No effect.", "", "", "0"},
      {"renut_aa_handheld",
       "Smooths jagged edges in handheld mode. CMAA2 smooths only clear edges, so small text stays sharp. TAA blends "
       "several frames for the calmest picture.",
       "Off is free. FXAA is the cheapest of the others.", "Off", "SMAA", "SMAA"},
      {"renut_aa_docked",
       "Smooths jagged edges on the TV. CMAA2 smooths only clear edges, so small text stays sharp. TAA blends several "
       "frames for the calmest picture.",
       "Off is free. FXAA is the cheapest of the others.", "Off", "SMAA", "SMAA"},
      {"renut_taa_frames", "How many frames TAA blends. More is steadier, fewer smears less. Only used with TAA.",
       "No effect.", "", "", "8"},
      {"renut_taa_motion", "How quickly TAA renews the picture where it moves. Higher is clearer, lower is smoother.",
       "No effect.", "", "", "80"},
      {"renut_taa_ghost_removal", "Higher leaves no trails behind moving things. Lower keeps fine detail smoother.",
       "No effect.", "", "", "70"},
      {"renut_taa_flicker", "Keeps thin lines from flickering where nothing moves. Only used with TAA.", "No effect.",
       "", "", "50"},
      {"renut_taa_sharpness", "Sharpens the picture after TAA, which softens it a little. 0 is none.",
       "Almost no effect.", "", "", "40"},
      {"renut_taa_jitter", "The tiny shift that lets TAA smooth edges. Lower it only if something trembles.",
       "No effect.", "", "100", "100"},
      {"renut_taa_objects", "TAA also follows cars and other things that move by themselves.",
       "Off is a little cheaper, but they can leave a short trail.", "false", "true", "true"},
      {"banjo_renut_smaa", "Smooths jagged edges.", "On costs a little speed.", "false", "true", "true"},
      {"banjo_renut_upscale_filter", "How a small 3D picture is stretched to fill the screen.",
       "Only matters when the resolution is lower than the screen. FSR 3.1 also smooths edges, in place of MSAA and the "
       "anti-aliasing above, and costs the most.", "3", "2", "0"},
      {"renut_lsfg_mode",
       "Adds generated frames between the real ones, so motion looks smoother. Needs files from your own copy of "
       "Lossless Scaling.",
       "Costs speed, and the controls react a little later.", "0", "1", "0"},
      {"renut_lsfg_performance", "How carefully the generated frames are made. Only used with frame generation.",
       "Quality costs more speed.", "true", "false", "true"},
      {"renut_lsfg_flow", "How finely frame generation follows movement. Full follows small, fast things best.",
       "Full costs the most speed. Only used with frame generation.", "4", "1", "4"},
      {"renut_lsfg_height_handheld", "Size of the generated frames in handheld mode. The real frames stay as they are.",
       "Lower is faster but softer. Only used with frame generation.", "360", "720", "720"},
      {"renut_lsfg_height_docked", "Size of the generated frames on the TV. The real frames stay as they are.",
       "Lower is faster but softer. Only used with frame generation.", "360", "1080", "720"},
      {"renut_mako_sharpness", "How much the MAKO upscale filter sharpens the picture.",
       "No effect. Only used when UPSCALE FILTER is MAKO.", "", "", "0.8"},
      {"msaa_level", "The game's own edge smoothing.", "Higher is smoother but slower.", "1", "8", "1"},
      {"msaa_level_handheld", "The game's own edge smoothing in handheld mode.", "Higher is smoother but slower.", "1", "8", "1"},
      {"msaa_level_docked", "The game's own edge smoothing on the TV.", "Higher is smoother but slower.", "1", "8", "1"},
      {"four_core_mode", "Lets the game use all four processor cores when started from its Home Menu icon.",
       "On is much faster. Leave it on.", "true", "", "true"},
      {"banjo_show_fps", "Shows the frames per second in the top left corner.", "Almost no effect.", "", "", "true"},
      {"burnout_360_icons",
       "On shows Xbox 360 button icons in the menus. Off shows the Switch buttons you press.",
       "No effect.", "", "", "true"},
  };
  for (const ConfigInfo& i : kInfo)
    if (key == i.key) return &i;
  return nullptr;
}
// The choice of a row with this value, or -1.
int ChoiceOf(const blur::GameMenuDialog::Setting& st, const std::string& raw) {
  for (size_t i = 0; i < st.choices.size(); ++i)
    if (st.choices[i].raw == raw) return int(i);
  return -1;
}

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
const char* const kAchTabNames[] = {"RANKS", "EVENTS", "TAKEDOWNS", "ONLINE"};  // burnout::achievements::Category

char g_test_key = 0;  // this frame's key of mod_pages_test_keys
bool Pressed(ImGuiKey a, ImGuiKey b = ImGuiKey_None, bool repeat = true) {
  if (g_test_key) {
    const char want = a == ImGuiKey_GamepadDpadUp ? 'U' : a == ImGuiKey_GamepadDpadDown ? 'D' : a == ImGuiKey_GamepadDpadLeft ? 'L'
                      : a == ImGuiKey_GamepadDpadRight ? 'R' : a == ImGuiKey_GamepadFaceDown ? 'A' : a == ImGuiKey_GamepadFaceRight ? 'B'
                      : a == ImGuiKey_GamepadL2 ? 'T' : a == ImGuiKey_GamepadL1 ? 'Q' : a == ImGuiKey_GamepadR1 ? 'E'
                      : a == ImGuiKey_GamepadFaceLeft ? 'X' : a == ImGuiKey_GamepadFaceUp ? 'Y' : 0;
    if (want == g_test_key) return true;
  }
  // 0.5.2: FaceLeft and FaceUp here are the Xbox X and Y the prompts show. ImGui gets the Switch buttons by position
  // (X on top) and the Switch Y as F24 (switch_imgui_input.h); with the game's mapping by letter (A accepts, the
  // swapped navigation buttons) the Switch X is the Xbox X and the Switch Y the Xbox Y, as in the race.
  const bool by_letter = ImGui::GetIO().ConfigNavSwapGamepadButtons;
  auto press = [&](ImGuiKey k) {
    if (k == ImGuiKey_GamepadFaceLeft || k == ImGuiKey_GamepadFaceUp) {
      const bool left = (k == ImGuiKey_GamepadFaceLeft) != by_letter;  // the left face button, physically
      return left ? ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, repeat) || ImGui::IsKeyPressed(ImGuiKey_F24, repeat)
                  : ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, repeat);
    }
    return ImGui::IsKeyPressed(k, repeat);
  };
  return press(a) || (b != ImGuiKey_None && press(b));
}
bool AnyDown() {
#if !REX_PLATFORM_SWITCH
  rex::input::controls::PublishTestPad();
  if (rex::input::controls::PadHeld(0)) return true;  // the PC's test pad (input_live_file)
#endif
  for (ImGuiKey k : {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,
                     ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown,
                     ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadStart, ImGuiKey_GamepadL2,
                     ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_Escape, ImGuiKey_Enter, ImGuiKey_F24})
    if (ImGui::IsKeyDown(k)) return true;
  return false;
}

#if !REX_PLATFORM_SWITCH
// The PC's test pad (input_live_file) as the window's pad, by the same rule as the Switch's (switch_imgui_input.h).
void FeedTestPad(ImGuiIO& io) {
  namespace ctl = rex::input::controls;
  static ctl::MenuPad pad;
  static uint32_t was = 0;
  static const bool on = !rex::cvar::GetFlagByName("input_live_file").empty();
  if (!on) return;
  io.BackendFlags |= ImGuiBackendFlags_HasGamepad;  // without it ImGui lets go of every gamepad key each frame
  ctl::PublishTestPad();
  const uint32_t now = pad.Update(ctl::PadHeld(0), ctl::MenuMap(ctl::ActivePlayer()));
  static constexpr std::pair<ctl::Control, ImGuiKey> kKeys[] = {
      {ctl::Control::kA, ImGuiKey_GamepadFaceDown},   {ctl::Control::kB, ImGuiKey_GamepadFaceRight},
      {ctl::Control::kX, ImGuiKey_GamepadFaceLeft},   {ctl::Control::kY, ImGuiKey_GamepadFaceUp},
      {ctl::Control::kLB, ImGuiKey_GamepadL1},        {ctl::Control::kRB, ImGuiKey_GamepadR1},
      {ctl::Control::kLT, ImGuiKey_GamepadL2},        {ctl::Control::kUp, ImGuiKey_GamepadDpadUp},
      {ctl::Control::kDown, ImGuiKey_GamepadDpadDown}, {ctl::Control::kLeft, ImGuiKey_GamepadDpadLeft},
      {ctl::Control::kRight, ImGuiKey_GamepadDpadRight}};
  for (const auto& [control, key] : kKeys)
    if (const uint32_t bit = 1u << uint32_t(control); (now ^ was) & bit) io.AddKeyEvent(key, (now & bit) != 0);
  was = now;
}
#endif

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
  // 2026-12-19 (the owner: the menus' buttons follow the bindings "and display as such following the switch's controller
  // layout"): the Switch button that presses it now; the game's own icon only for what has none (the D-pad).
  if (const float w = burnout::controls_page::PromptGlyph(dl, name, at, h)) return w;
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
  if (burnout::controls_page::HasPromptGlyph(button)) return size * 1.5f + 14.0f + TextW(font, size, action) + 28.0f;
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
  std::string named = burnout::menu_patch::Icons360()
                          ? std::string()
                          : rex::input::controls::MenuButton(rex::input::controls::ControlByXboxName(button));
  if (!named.empty()) button = named.c_str();
  dl->AddCircleFilled(c, r, IM_COL32(40, 40, 40, 255));
  dl->AddCircle(c, r, kWhite, 0, 2.0f);
  const float bw = TextW(font, size * 0.8f, button);
  dl->AddText(font, size * 0.8f, ImVec2(c.x - bw * 0.5f, c.y - size * 0.42f), kWhite, button);
  ItalicText(dl, font, size, ImVec2(at.x + 2.0f * r + 8.0f, at.y), text_col, action);
  return 2.0f * r + 14.0f + TextW(font, size, action) + 28.0f;
}

// `text` in lines no wider than `max_w`, `max_lines` at most (a text that needs more ends in "...").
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
    if (TextW(font, size, tried) <= max_w || (line.empty() && lines.size() + 1 < max_lines)) {
      line = tried;
    } else if (lines.size() + 1 < max_lines) {
      lines.push_back(line);
      line = word;
    } else {  // 2026-12-19: the last line ends in "..." inside the room (all the rest went on it, off the screen)
      line = tried;
      while (!line.empty() && TextW(font, size, line + "...") > max_w) line.pop_back();
      while (!line.empty() && line.back() == ' ') line.pop_back();
      line += "...";
      break;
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

// ---- MP-B 0.3.1: the online menus' own layouts (BnxPageView.style; the owner's four concepts, 2026-12-09) ----------
// BROWSER: "Online Play" (sections of servers and local games on the left, DETAILS on the right, a bar of buttons
// and help at the bottom). MENU: the game's own centred menu (the online main menu). TABLE: "Available Games".
// OPTIONS: "Online Settings". The plugin describes rows as for any page; only the drawing differs. Everything is
// laid out in 720ths of the height, so handheld (720p) and docked (1080p) show the same picture.
struct StyledArgs {
  ImDrawList* dl;
  ImFont* font;
  float size, W, H, u;
  const PluginView* v;
  int row;
  int* scroll;
  ImTextureID art, plate;
  std::string title;  // the opener's, when the page names none
  const std::vector<ms::Prompt>* prompts = nullptr;  // in place of the view's
  std::string subtitle = {};  // the same as `title`
};

ImU32 StatusColour(uint32_t flags, ImU32 none) {
  return (flags & BNX_ROW_GOOD) ? IM_COL32(120, 214, 60, 255) : (flags & BNX_ROW_WARN) ? IM_COL32(250, 190, 40, 255)
         : (flags & BNX_ROW_BAD) ? IM_COL32(232, 62, 52, 255) : none;
}
bool RowChoosable(const PluginRow& r) { return !(r.flags & (BNX_ROW_HEADING | BNX_ROW_INFO)); }

// A black brush band (the concepts' row backgrounds).
void DarkBand(ImDrawList* dl, ImVec2 a, ImVec2 b, uint32_t seed, int alpha = 215) {
  BrushStrip(dl, a, b, IM_COL32(8, 8, 8, alpha), seed);
}

// The title block at the top left: the hazard strip, the title, the yellow line under it.
void StyledTitle(const StyledArgs& a, float y) {
  const float u = a.u, big = a.size * 1.7f, mid = a.size * 1.05f;
  const std::string title = a.v->title.empty() ? a.title : a.v->title;
  Chevrons(a.dl, ImVec2(0, y + 8 * u), ImVec2(196 * u, y + 36 * u));
  const float tw = TextW(a.font, big, title);
  DarkBand(a.dl, ImVec2(196 * u, y - 4 * u), ImVec2(230 * u + tw + 70 * u, y + big + 8 * u), 3, 170);
  ItalicText(a.dl, a.font, big, ImVec2(212 * u, y), kWhite, title);
  for (int k = 0; k < 2; ++k) {  // the two slashes after the title
    const float sx = 232 * u + tw + float(k) * 18 * u;
    a.dl->AddQuadFilled(ImVec2(sx + 14 * u, y + 6 * u), ImVec2(sx + 24 * u, y + 6 * u), ImVec2(sx + 10 * u, y + big),
                        ImVec2(sx, y + big), kYellow);
  }
  if (!a.v->subtitle.empty()) ItalicText(a.dl, a.font, mid, ImVec2(222 * u, y + big + 4 * u), kYellow, a.v->subtitle);
}

// The buttons at the bottom right, in the game's order (the least used first, Select last), and the help strip.
void StyledButtons(const StyledArgs& a, bool bar) {
  const PluginView& v = *a.v;
  const float u = a.u, W = a.W, H = a.H, psz = a.size * 0.95f;
  struct P {
    const char* button;
    std::string action;
  };
  std::vector<P> prompts;
  if (bar) {  // BROWSER: Select first, as its concept
    prompts.push_back({"A", v.row_action.empty() ? "SELECT" : v.row_action});
    prompts.push_back({"B", "BACK"});
    if (!v.alt_button.empty()) prompts.push_back({v.alt_button.c_str(), v.alt_action});
    if (!v.shortcut_button.empty()) prompts.push_back({v.shortcut_button.c_str(), v.shortcut_action});
  } else {
    prompts.push_back({"B", "BACK"});
    if (!v.shortcut_button.empty()) prompts.push_back({v.shortcut_button.c_str(), v.shortcut_action});
    if (!v.alt_button.empty()) prompts.push_back({v.alt_button.c_str(), v.alt_action});
    prompts.push_back({"A", v.row_action.empty() ? "SELECT" : v.row_action});
  }
  float total = 0.0f;
  for (const P& p : prompts) total += PromptWidth(a.font, psz, p.button, p.action.c_str());
  if (bar) {
    const float by0 = H - 62 * u, by1 = H - 18 * u;
    a.dl->AddRectFilled(ImVec2(0, by0), ImVec2(W, by1), IM_COL32(6, 6, 6, 205));
    float px = 110 * u;
    const float py = (by0 + by1) * 0.5f - psz * 0.55f;
    for (const P& p : prompts) px += Prompt(a.dl, a.font, psz, ImVec2(px, py), p.button, p.action.c_str());
    if (!v.help.empty()) {  // one line, or two smaller ones
      const float hx = std::max(px + 10 * u, W * 0.52f), hw = W - 36 * u - hx;
      a.dl->AddLine(ImVec2(hx - 16 * u, by0 + 7 * u), ImVec2(hx - 16 * u, by1 - 7 * u), kYellow, 2.0f * u);
      const float one = psz * 0.9f;
      if (TextW(a.font, one, v.help) <= hw) {
        ItalicText(a.dl, a.font, one, ImVec2(hx, py + 1 * u), kWhite, v.help, hw);
      } else {
        const float two = psz * 0.68f;
        const std::vector<std::string> lines = WrapLines(a.font, two, v.help, hw, 2);
        float ly = (by0 + by1) * 0.5f - two * 1.12f;
        for (const std::string& line : lines) {
          ItalicText(a.dl, a.font, two, ImVec2(hx, ly), kWhite, line, hw);
          ly += two * 1.15f;
        }
      }
    }
    return;
  }
  if (!v.help.empty()) {  // the game's help strip: a worn yellow band, the line in white
    const float room = W - 340 * u;
    float hs = a.size * 0.92f;
    std::vector<std::string> lines = WrapLines(a.font, hs, v.help, room, 2);
    if (lines.size() > 1) {  // two lines: a little smaller, the strip a little taller
      hs = a.size * 0.76f;
      lines = WrapLines(a.font, hs, v.help, room, 2);
    }
    const float lh = hs * 1.15f, th = lh * float(lines.size());
    const float hy1 = H - 136 * u, hy0 = hy1 - std::max(38 * u, th + 12 * u);
    BrushStrip(a.dl, ImVec2(150 * u, hy0), ImVec2(W - 150 * u, hy1), IM_COL32(214, 170, 40, 150), 21);
    float ly = hy0 + (hy1 - hy0 - th) * 0.5f;
    for (const std::string& line : lines) {
      const float hw = std::min(TextW(a.font, hs, line), room);
      ItalicText(a.dl, a.font, hs, ImVec2((W - hw) * 0.5f + 1.5f * u, ly + 1.5f * u), IM_COL32(0, 0, 0, 200), line, room);
      ItalicText(a.dl, a.font, hs, ImVec2((W - hw) * 0.5f, ly), kWhite, line, room);
      ly += lh;
    }
  }
  float px = std::max(20 * u, W - 70 * u - total);
  const float py = H - 108 * u;
  for (const P& p : prompts) px += Prompt(a.dl, a.font, psz, ImVec2(px, py), p.button, p.action.c_str());
}

// Keeps the chosen row in view: the first row drawn.
int StyledScroll(int* scroll, int row, int rows, int visible) {
  if (row < *scroll) *scroll = row;
  if (row >= *scroll + visible) *scroll = row - visible + 1;
  // A heading just above the first row shown stays in view with it.
  *scroll = std::clamp(*scroll, 0, std::max(0, rows - visible));
  return *scroll;
}

void DrawBrowser(const StyledArgs& a) {
  const PluginView& v = *a.v;
  ImDrawList* dl = a.dl;
  ImFont* font = a.font;
  const float u = a.u, W = a.W, H = a.H, mid = a.size * 1.02f, small_sz = a.size * 0.82f;
  StyledTitle(a, 26 * u);
  // Left: the sections.
  const float lx0 = 150 * u, lx1 = W * 0.625f, top = 112 * u, bottom = H - 76 * u;
  const float row_h = 38 * u;
  const float tag_x = lx0 + (lx1 - lx0) * 0.60f, val_x = lx0 + (lx1 - lx0) * 0.84f;
  const int rows = int(v.rows.size());
  const int visible = std::max(1, int((bottom - top) / row_h));
  int first = StyledScroll(a.scroll, a.row, rows, visible);
  if (first > 0 && first < rows && (v.rows[size_t(first - 1)].flags & BNX_ROW_HEADING) && a.row < first + visible - 1) --first;
  float y = top;
  for (int i = first; i < rows && i < first + visible; ++i, y += row_h) {
    const PluginRow& r = v.rows[size_t(i)];
    const bool chosen = i == a.row;
    const ImVec2 ra(lx0, y + 2 * u), rb(lx1, y + row_h - 2 * u);
    if (r.flags & BNX_ROW_HEADING) {
      DarkBand(dl, ImVec2(lx0 - 16 * u, y + 1 * u), ImVec2(lx1 + 10 * u, y + row_h - 1 * u), uint32_t(i) + 50, 225);
      ItalicText(dl, font, mid * 1.12f, ImVec2(lx0 + 20 * u, y + (row_h - mid * 1.12f) * 0.5f), kYellow, r.text, tag_x - lx0 - 40 * u);
      ItalicText(dl, font, small_sz, ImVec2(tag_x, y + (row_h - small_sz) * 0.5f), kWhite, r.tag);
      ItalicText(dl, font, small_sz, ImVec2(val_x, y + (row_h - small_sz) * 0.5f), kWhite, r.value);
      dl->AddLine(ImVec2(lx0, y + row_h - 1 * u), ImVec2(lx1, y + row_h - 1 * u), IM_COL32(246, 186, 18, 110), 1.5f * u);
      continue;
    }
    if (r.flags & BNX_ROW_INFO) {
      ItalicText(dl, font, small_sz, ImVec2(lx0 + 44 * u, y + (row_h - small_sz) * 0.5f), kGrey, r.text, lx1 - lx0 - 60 * u);
      continue;
    }
    if (chosen) BrushStrip(dl, ra, rb, kYellow, uint32_t(i) + 9);
    else DarkBand(dl, ra, rb, uint32_t(i) + 9, 190);
    const bool dim = (r.flags & BNX_ROW_DIM) != 0;
    const ImU32 ink = chosen ? kCardInk : dim ? kGrey : kWhite;
    const float ty = y + (row_h - mid) * 0.5f;
    if (chosen) ItalicText(dl, font, mid, ImVec2(lx0 + 14 * u, ty), kCardInk, ">");
    ItalicText(dl, font, mid, ImVec2(lx0 + 44 * u, ty), ink, r.text, tag_x - lx0 - 60 * u);
    if (!r.tag.empty()) {
      float tx = tag_x;
      if (const ImU32 dot = StatusColour(r.flags, 0)) {
        const ImVec2 c(tag_x + 7 * u, y + row_h * 0.5f);
        dl->AddCircleFilled(c, 7 * u, IM_COL32(10, 10, 10, 255));
        dl->AddCircleFilled(c, 5 * u, dot);
        tx += 22 * u;
      }
      ItalicText(dl, font, small_sz * 1.05f, ImVec2(tx, y + (row_h - small_sz * 1.05f) * 0.5f), ink, r.tag, val_x - tx - 8 * u);
    }
    if (!r.value.empty())
      ItalicText(dl, font, small_sz * 1.05f, ImVec2(val_x, y + (row_h - small_sz * 1.05f) * 0.5f), ink, r.value, lx1 - val_x - 6 * u);
  }
  // Right: DETAILS.
  if (v.panel_show) {
    const float rx0 = W * 0.658f, rx1 = W - 44 * u, py0 = 104 * u, py1 = H - 84 * u;
    dl->AddRectFilled(ImVec2(rx0, py0), ImVec2(rx1, py1), IM_COL32(8, 8, 8, 215), 8 * u);
    dl->AddRect(ImVec2(rx0, py0), ImVec2(rx1, py1), IM_COL32(214, 196, 150, 200), 8 * u, 0, 2.5f * u);
    ItalicText(dl, font, mid * 1.2f, ImVec2(rx0 + 22 * u, py0 + 10 * u), kYellow, v.panel_heading.empty() ? "DETAILS" : v.panel_heading);
    const float ry = py0 + 14 * u + mid * 1.2f + 6 * u;
    ScratchedRule(dl, rx0 + 10 * u, rx1 - 10 * u, ry, 31);
    const float cs = std::min(128 * u, (rx1 - rx0) * 0.34f);
    const ImVec2 ca(rx0 + 22 * u, ry + 14 * u), cb(ca.x + cs, ca.y + cs);
    if (a.art) {
      dl->AddRectFilled(ImVec2(ca.x - 3 * u, ca.y - 3 * u), ImVec2(cb.x + 3 * u, cb.y + 3 * u), IM_COL32(235, 235, 235, 255), 4 * u);
      dl->AddImage(a.art, ca, cb);
    } else {
      dl->AddRectFilled(ca, cb, IM_COL32(20, 18, 12, 230), 6 * u);
      dl->AddRect(ca, cb, kYellowDim, 6 * u, 0, 2.0f * u);
      const float d = cs * 0.8f;
      const ImVec2 da(ca.x + (cs - d) * 0.5f, ca.y + (cs - d) * 0.5f);
      if (a.plate) {
        dl->AddImage(a.plate, da, ImVec2(da.x + d, da.y + d), ImVec2(2 / 256.0f, 13 / 128.0f), ImVec2(104 / 256.0f, 115 / 128.0f));
      } else {
        const ImVec2 c(da.x + d * 0.5f, da.y + d * 0.5f);
        dl->AddCircleFilled(c, d * 0.5f, IM_COL32(222, 176, 60, 255));
        const float es = d * 0.42f;
        ItalicText(dl, font, es, ImVec2(c.x - TextW(font, es, "EA") * 0.5f, c.y - es * 0.55f), kCardInk, "EA");
      }
    }
    const float tx = cb.x + 18 * u, tw = rx1 - 16 * u - tx;
    float ty = ca.y;
    {  // the name, made smaller to fit
      float ns = mid * 1.25f;
      const float nw = TextW(font, ns, v.panel_source);
      if (nw > tw && nw > 0) ns = std::max(mid * 0.7f, ns * tw / nw);
      ItalicText(dl, font, ns, ImVec2(tx, ty), kWhite, v.panel_source, tw);
      ty += mid * 1.25f + 8 * u;
    }
    const std::string* lines[5] = {&v.panel_line[0], &v.panel_line[1], &v.panel_line[2], &v.panel_extra[0], &v.panel_extra[1]};
    for (int k = 0; k < 5; ++k) {
      if (lines[k]->empty()) continue;
      if (k == 3) {  // the lines under the picture start a new block
        ty = std::max(ty, cb.y + 12 * u);
        ScratchedRule(dl, rx0 + 10 * u, rx1 - 10 * u, ty, 37);
        ty += 12 * u;
      }
      const float lx = k >= 3 ? rx0 + 24 * u : tx;
      ItalicText(dl, font, small_sz * 1.05f, ImVec2(lx, ty), k >= 3 ? kWhite : IM_COL32(225, 225, 225, 255), *lines[k], rx1 - 16 * u - lx);
      ty += small_sz * 1.45f;
    }
    if (!v.panel_note.empty()) {
      ty = std::max(ty, cb.y + 12 * u) + 6 * u;
      const float ns = small_sz * 0.92f;
      const size_t room = size_t(std::max(1.0f, (py1 - 10 * u - ty) / (ns * 1.3f)));
      for (const std::string& line : WrapLines(font, ns, v.panel_note, rx1 - rx0 - 48 * u, room)) {
        ItalicText(dl, font, ns, ImVec2(rx0 + 24 * u, ty), kYellow, line, rx1 - rx0 - 44 * u);
        ty += ns * 1.3f;
      }
    }
  }
  StyledButtons(a, true);
}

void DrawMenu(const StyledArgs& a) {
  const PluginView& v = *a.v;
  ImDrawList* dl = a.dl;
  ImFont* font = a.font;
  const float u = a.u, W = a.W, H = a.H, big = a.size * 1.5f, mid = a.size * 1.02f;
  StyledTitle(a, 48 * u);
  const int rows = int(v.rows.size());
  const float top = 176 * u, room = H - 190 * u - top;
  const float row_h = std::min(50 * u, room / float(std::max(1, rows)));
  float y = top;
  for (int i = 0; i < rows; ++i, y += row_h) {
    const PluginRow& r = v.rows[size_t(i)];
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    const float ts = chosen ? std::min(big, row_h * 0.82f) : mid;
    const float tw = TextW(font, ts, r.text);
    if (chosen) {
      const float half = std::max(190 * u, tw * 0.5f + 60 * u);
      DarkBand(dl, ImVec2(W * 0.5f - half, y + 2 * u), ImVec2(W * 0.5f + half, y + row_h - 2 * u), uint32_t(i) + 70, 150);
      ScratchedRule(dl, W * 0.5f - half, W * 0.5f + half, y + 3 * u, uint32_t(i) + 71);
      ScratchedRule(dl, W * 0.5f - half, W * 0.5f + half, y + row_h - 3 * u, uint32_t(i) + 72);
    } else {
      dl->AddLine(ImVec2(W * 0.5f - 170 * u, y + row_h - 2 * u), ImVec2(W * 0.5f + 170 * u, y + row_h - 2 * u), IM_COL32(0, 0, 0, 170),
                  2.0f * u);
    }
    const ImVec2 at((W - tw) * 0.5f - ts * kShear * 0.5f, y + (row_h - ts) * 0.5f);
    ItalicText(dl, font, ts, ImVec2(at.x + 2 * u, at.y + 2 * u), IM_COL32(0, 0, 0, 190), r.text);
    ItalicText(dl, font, ts, at, dim ? kGrey : chosen ? kWhite : kYellow, r.text);
    if (!r.value.empty()) {  // a small word beside the row ("NOT AVAILABLE")
      const float vs = a.size * 0.7f;
      ItalicText(dl, font, vs, ImVec2((W + tw) * 0.5f + 18 * u, y + (row_h - vs) * 0.5f), kGrey, r.value);
    }
  }
  StyledButtons(a, false);
}

void DrawTable(const StyledArgs& a) {
  const PluginView& v = *a.v;
  ImDrawList* dl = a.dl;
  ImFont* font = a.font;
  const float u = a.u, W = a.W, H = a.H, big = a.size * 1.4f, mid = a.size * 1.02f, small_sz = a.size * 0.78f;
  StyledTitle(a, 40 * u);
  // The table's own heading, centred between two rules.
  const float hy = 132 * u;
  if (!v.heading_text.empty()) {
    const float hw = TextW(font, big, v.heading_text), half = hw * 0.5f + 60 * u;
    DarkBand(dl, ImVec2(W * 0.5f - half, hy - 2 * u), ImVec2(W * 0.5f + half, hy + big + 6 * u), 81, 150);
    ScratchedRule(dl, W * 0.5f - half, W * 0.5f + half, hy - 1 * u, 82);
    ScratchedRule(dl, W * 0.5f - half, W * 0.5f + half, hy + big + 5 * u, 83);
    ItalicText(dl, font, big, ImVec2((W - hw) * 0.5f, hy + 1 * u), kWhite, v.heading_text);
  }
  const float x0 = 110 * u, x1 = W - 110 * u, top = hy + big + 20 * u, bottom = H - 182 * u;
  const float c1 = x0 + (x1 - x0) * 0.54f, c2 = x0 + (x1 - x0) * 0.70f, c3 = x0 + (x1 - x0) * 0.86f;  // column centres
  const float row_h = 54 * u, head_h = 30 * u;
  const int rows = int(v.rows.size());
  const auto centred = [&](const std::string& t, float cx, float y, float sz, ImU32 col) {
    ItalicText(dl, font, sz, ImVec2(cx - TextW(font, sz, t) * 0.5f, y), col, t);
  };
  // Row heights differ: the first row shown is found by walking back from the chosen one.
  const auto height = [&](int i) { return (v.rows[size_t(i)].flags & (BNX_ROW_HEADING | BNX_ROW_INFO | BNX_ROW_CENTER)) ? (v.rows[size_t(i)].flags & BNX_ROW_CENTER ? 40 * u : head_h) : row_h; };
  int first = std::clamp(*a.scroll, 0, std::max(0, rows - 1));
  if (a.row < first) first = a.row;
  for (;;) {
    float used = 0.0f;
    for (int i = first; i <= a.row && i < rows; ++i) used += height(i);
    if (used <= bottom - top || first >= a.row) break;
    ++first;
  }
  if (first == 1 && rows && (v.rows[0].flags & BNX_ROW_HEADING)) {
    float used = 0.0f;
    for (int i = 0; i <= a.row && i < rows; ++i) used += height(i);
    if (used <= bottom - top) first = 0;
  }
  *a.scroll = first;
  float y = top;
  for (int i = first; i < rows; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float h = height(i);
    if (y + h > bottom + 1.0f) break;
    const bool chosen = i == a.row;
    if (r.flags & BNX_ROW_HEADING) {
      const float ty = y + (h - small_sz) * 0.5f;
      ItalicText(dl, font, small_sz, ImVec2(x0 + 34 * u, ty), kYellow, r.text);
      centred(r.tag, c1, ty, small_sz, kYellow);
      centred(r.value, c2, ty, small_sz, kYellow);
      centred(r.extra, c3, ty, small_sz, kYellow);
    } else if (r.flags & BNX_ROW_INFO) {
      centred(r.text, W * 0.5f, y + (h - small_sz * 1.1f) * 0.5f, small_sz * 1.1f, kGrey);
    } else if (r.flags & BNX_ROW_CENTER) {
      if (chosen) {
        const float half = TextW(font, mid, r.text) * 0.5f + 70 * u;
        BrushStrip(dl, ImVec2(W * 0.5f - half, y + 3 * u), ImVec2(W * 0.5f + half, y + h - 3 * u), IM_COL32(8, 8, 8, 200), uint32_t(i) + 90);
        ScratchedRule(dl, W * 0.5f - half, W * 0.5f + half, y + 3 * u, uint32_t(i) + 91);
        ScratchedRule(dl, W * 0.5f - half, W * 0.5f + half, y + h - 3 * u, uint32_t(i) + 92);
      }
      centred(r.text, W * 0.5f, y + (h - mid) * 0.5f, mid, (r.flags & BNX_ROW_DIM) ? kGrey : chosen ? kWhite : kYellow);
    } else {
      const ImVec2 ra(x0, y + 3 * u), rb(x1, y + h - 3 * u);
      DarkBand(dl, ra, rb, uint32_t(i) + 100, chosen ? 225 : 170);
      if (chosen) dl->AddRect(ImVec2(ra.x - 2 * u, ra.y - 1 * u), ImVec2(rb.x + 2 * u, rb.y + 1 * u), kYellow, 9 * u, 0, 3.0f * u);
      const bool dim = (r.flags & BNX_ROW_DIM) != 0;
      const ImU32 ink = dim ? IM_COL32(200, 200, 200, 255) : kWhite;
      const float name_w = c1 - 70 * u - (x0 + 34 * u);
      if (r.sub.empty()) {
        ItalicText(dl, font, mid, ImVec2(x0 + 34 * u, y + (h - mid) * 0.5f), ink, r.text, name_w);
      } else {
        ItalicText(dl, font, mid, ImVec2(x0 + 34 * u, y + 7 * u), ink, r.text, name_w);
        ItalicText(dl, font, small_sz, ImVec2(x0 + 44 * u, y + 9 * u + mid), IM_COL32(225, 225, 225, 255), r.sub, name_w);
      }
      const float cy = y + (h - mid) * 0.5f;
      centred(r.tag, c1, cy, mid, ink);
      centred(r.value.empty() ? std::string("-") : r.value, c2, cy, mid, ink);
      if (!r.extra.empty()) {  // the status, as a badge
        const ImU32 col = StatusColour(r.flags, kGrey);
        const float bs = small_sz * 0.98f, bw = TextW(font, bs, r.extra) + 26 * u, bh = bs + 12 * u;
        const ImVec2 ba(c3 - bw * 0.5f, y + (h - bh) * 0.5f), bb(c3 + bw * 0.5f, y + (h + bh) * 0.5f);
        dl->AddRectFilled(ba, bb, IM_COL32(12, 12, 12, 235), 4 * u);
        dl->AddRect(ba, bb, col, 4 * u, 0, 2.0f * u);
        ItalicText(dl, font, bs, ImVec2(ba.x + 12 * u, ba.y + 6 * u), col, r.extra);
      }
    }
    y += h;
  }
  StyledButtons(a, false);
}

void DrawOptions(const StyledArgs& a) {
  const PluginView& v = *a.v;
  ImDrawList* dl = a.dl;
  ImFont* font = a.font;
  const float u = a.u, W = a.W, H = a.H, mid = a.size * 1.05f, small_sz = a.size * 0.8f;
  StyledTitle(a, 34 * u);
  const float x0 = 128 * u, x1 = W - 128 * u, top = 132 * u, bottom = H - (v.help.empty() ? 122 * u : 184 * u);
  const int rows = int(v.rows.size());
  // Every row on one screen where they fit at 30 units or more (the settings' thirteen do: emulator run emu_mpb031_f
  // showed seven and scrolled), else scrolled.
  const float row_h = std::clamp((bottom - top) / float(std::max(1, rows)), 30 * u, 41 * u);
  const float val_c = x0 + (x1 - x0) * 0.76f;
  const int visible = std::max(1, int((bottom - top) / row_h));
  int first = StyledScroll(a.scroll, a.row, rows, visible);
  if (first > 0 && (v.rows[size_t(first - 1)].flags & BNX_ROW_HEADING) && a.row < first + visible - 1) --first;
  float y = top;
  for (int i = first; i < rows && i < first + visible; ++i, y += row_h) {
    const PluginRow& r = v.rows[size_t(i)];
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    if (r.flags & BNX_ROW_HEADING) {
      ItalicText(dl, font, mid * 1.05f, ImVec2(x0 + 14 * u, y + row_h - mid * 1.05f - 8 * u), kYellow, r.text);
      ScratchedRule(dl, x0, x1, y + row_h - 3 * u, uint32_t(i) + 120);
      continue;
    }
    if (r.flags & BNX_ROW_INFO) {
      const float ty = y + (row_h - small_sz) * 0.5f;
      if (r.value.empty()) {  // MP-B 0.3.2: a note alone (a result, a problem): centred, in yellow
        const float tw = std::min(TextW(font, small_sz, r.text), x1 - x0);
        ItalicText(dl, font, small_sz, ImVec2((x0 + x1 - tw) * 0.5f, ty), kYellow, r.text, x1 - x0);
        continue;
      }
      ItalicText(dl, font, small_sz, ImVec2(x0 + (x1 - x0) * 0.20f, ty), kGrey, r.text);
      ItalicText(dl, font, small_sz, ImVec2(val_c - TextW(font, small_sz, r.value) * 0.5f, ty), kGrey, r.value);
      continue;
    }
    const ImVec2 ra(x0, y + 3 * u), rb(x1, y + row_h - 3 * u);
    // MP-B 0.3.2 (owner): a button row (GAME OPTIONS) is the framed band whether chosen or not; a plain centred row
    // (BACK) is its text alone until it is chosen.
    const bool button = (r.flags & BNX_ROW_BUTTON) != 0, centre = (r.flags & BNX_ROW_CENTER) != 0;
    if (!centre || button || chosen) DarkBand(dl, ra, rb, uint32_t(i) + 130, chosen ? 225 : 185);
    if (chosen || button) {
      ScratchedRule(dl, x0 - 6 * u, x1 + 6 * u, y + 2 * u, uint32_t(i) + 131);
      ScratchedRule(dl, x0 - 6 * u, x1 + 6 * u, y + row_h - 2 * u, uint32_t(i) + 132);
      dl->AddLine(ImVec2(x0 - 6 * u, y + row_h - 2 * u), ImVec2(x0 + 12 * u, y + 2 * u), kYellow, 2.5f * u);
    }
    const float ty = y + (row_h - mid) * 0.5f;
    if (r.flags & BNX_ROW_CENTER) {
      const float tw = TextW(font, mid, r.text);
      ItalicText(dl, font, mid, ImVec2((x0 + x1 - tw) * 0.5f, ty), dim ? kGrey : chosen ? kWhite : kYellow, r.text);
      continue;
    }
    ItalicText(dl, font, mid, ImVec2(x0 + 60 * u, ty), dim ? kGrey : kWhite, r.text, val_c - 150 * u - (x0 + 60 * u));
    if (!r.value.empty()) {
      float vs = mid;
      float vw = TextW(font, vs, r.value);
      const float room = 2.0f * (x1 - 60 * u - val_c);
      if (vw > room && vw > 0) {
        vs = std::max(mid * 0.6f, vs * room / vw);
        vw = TextW(font, vs, r.value);
      }
      const ImU32 col = StatusColour(r.flags, dim ? kGrey : kWhite);
      ItalicText(dl, font, vs, ImVec2(val_c - vw * 0.5f, y + (row_h - vs) * 0.5f), col, r.value, room);
      if (r.flags & BNX_ROW_SELECTOR) {
        const ImU32 arrow = chosen ? kYellow : kGrey;
        const float ax = std::max(vw * 0.5f + 26 * u, 96 * u), ah = 9 * u, cy = y + row_h * 0.5f;
        dl->AddTriangleFilled(ImVec2(val_c - ax - 9 * u, cy), ImVec2(val_c - ax, cy - ah), ImVec2(val_c - ax, cy + ah), arrow);
        dl->AddTriangleFilled(ImVec2(val_c + ax + 9 * u, cy), ImVec2(val_c + ax, cy - ah), ImVec2(val_c + ax, cy + ah), arrow);
      }
    }
  }
  StyledButtons(a, false);
}

// ---- 2026-12-29 (0.2.0): the same four layouts in the game's own look (burnout_menu_style.h; the owner's pictures of
// 2026-12-28), on a 1280 x 720 page. The functions above stay for a game whose art is not the one expected.
bool g_style = false;    // the art is there
// The movement is the game's own, measured frame by frame on the PC build (docs/burnout-notes.md): a new row or screen is
// there at once, only a sideways row of pictures slides, long help scrolls, and a star of the rank badge glints.

ms::Prompt PromptOf(const char* button, const std::string& action) {
  std::string text;  // the pages' words are in capitals; the game's own prompts are not
  for (size_t i = 0; i < action.size(); ++i)
    text += i && action[i - 1] != ' ' && action[i - 1] != '/' ? char(std::tolower(uint8_t(action[i]))) : char(std::toupper(uint8_t(action[i])));
  return {text, {button}};
}

// The rank of the player's World Tour, 0 (Harmless) to 9 (Dominator) and 10 (Elite), or -1: the word the game's own GetRank reads
// (sub_820FBE68), counted from 1. Checked with two player files, see docs/burnout-notes.md.
// Elite's plate: the owner's picture of the game's own CAR SELECT, 2026-12-29; the word was not read with such a file.
bool g_player_known = false;  // the main menu has come up: before that the word is 1 for everyone
int PlayerRank() {
  auto* memory = REX_KERNEL_MEMORY();
  if (!memory || !g_player_known) return -1;
  uint32_t rank = 0;
  std::memcpy(&rank, memory->TranslateVirtual<uint8_t*>(0x8281FA7C), 4);
  rank = rex::byte_swap(rank);
  return rank >= 1 && rank <= 11 ? int(rank) - 1 : -1;
}

// The page's frame: what is behind it darkened, the title, the prompts. Returns the page to draw on.
ms::Page BeginStyled(const StyledArgs& a, float dim, float prompt_y) {
  const PluginView& v = *a.v;
  std::string title = v.title.empty() ? a.title : v.title, sub = v.subtitle.empty() ? a.subtitle : v.subtitle;
  if (sub.size() > 2 && sub.front() == '[') sub = sub.substr(1, sub.size() - 2);
  if (v.style == BNX_PAGE_STYLE_TABLE && !v.heading_text.empty()) sub = v.heading_text;
  ms::Page p(a.dl, ImVec2(a.W, a.H));
  p.Backdrop(dim);
  p.Title(title, sub);
  if (!v.badge[0].empty()) p.Rank(v.badge[0], v.badge[1], v.badge[2], PlayerRank());
  std::vector<ms::Prompt> prompts;
  if (a.prompts) {
    p.Prompts(*a.prompts, prompt_y, 1110);
    return p;
  }
  if (!v.shortcut_button.empty()) prompts.push_back(PromptOf(v.shortcut_button.c_str(), v.shortcut_action));
  if (!v.alt_button.empty()) prompts.push_back(PromptOf(v.alt_button.c_str(), v.alt_action));
  if (v.row_action == "OK") prompts.push_back({"OK", {"A"}});  // a notice: one way out
  else prompts.push_back({"Back", {"B"}}), prompts.push_back(PromptOf("A", v.row_action.empty() ? "SELECT" : v.row_action));
  p.Prompts(prompts, prompt_y, 1110);
  return p;
}

bool WheelOf(uint32_t flags, ms::Art* wheel) {
  if (flags & BNX_ROW_GOOD) *wheel = ms::kWheelGold;
  else if (flags & BNX_ROW_WARN) *wheel = ms::kWheelSilver;
  else if (flags & BNX_ROW_BAD) *wheel = ms::kWheelBronze;
  else return false;
  return true;
}
ImU32 StateColour(uint32_t flags, ImU32 none) {
  return (flags & BNX_ROW_GOOD) ? ms::kGood : (flags & BNX_ROW_WARN) ? ms::kYellow : (flags & BNX_ROW_BAD) ? ms::kBad : none;
}
void ScrollBar(const ms::Page& p, float x, float y, float h, int first, int visible, int rows) {
  if (rows <= visible) return;
  p.Fill(x, y, 5, h, IM_COL32(0, 0, 0, 178));
  p.Fill(x, y + h * float(first) / float(rows), 5, h * float(visible) / float(rows), ms::kOrange);
}
void HelpStrip(const ms::Page& p, const std::string& help, float cy, float w) {
  if (help.empty()) return;
  p.Brush(640, cy, w, 36, ms::kGold, 0.8f);
  p.Ticker(help, 640, cy - 8, 16, w - 120);
}

// The details at the right: a heading between two lines, the text, the rows (a wheel each where they have one), and the
// small rows at the foot.
struct DetailRow {
  std::string name, value;
  int wheel = -1;  // ms::Art
  bool lit = true;
};
void Details(const ms::Page& p, float cx, float top, float bottom, const std::string& title, const std::string& text,
             const std::vector<DetailRow>& rows, const std::vector<DetailRow>& foot, const std::string& note = {},
             const std::string& preview_name = {}, const std::string& preview = {}, const std::string& tag = {}) {
  const float x0 = cx - 196, x1 = cx + 208;
  p.Shade(cx - 306, top - 8, 612, bottom - top + 14, 0.72f);
  p.YellowLine(cx, top, 500);
  const float tag_w = tag.empty() ? 0.0f : p.Width(tag, 15) + 16, title_w = std::min(470.0f - tag_w, p.Width(title, 22));
  p.Text(title, cx - tag_w / 2, top + 12, 22, {.align = ms::Align::kCentre, .max_w = 470 - tag_w});
  if (!tag.empty()) p.Text(tag, cx - tag_w / 2 + title_w / 2 + 16, top + 19, 15, {.colour = ms::kYellow});
  p.YellowLine(cx, top + 46, 500);
  float y = top + 68;
  if (!text.empty()) y = p.Paragraph(text, cx, y, 16, 430, {.align = ms::Align::kCentre}, rows.empty() && foot.empty() ? 12 : 5) + 10;
  if (!note.empty()) y = p.Paragraph(note, cx, y, 14, 430, {.colour = ms::kCream, .align = ms::Align::kCentre}, 4) + 8;
  if (!preview.empty()) {
    p.YellowLine(cx, y + 6, 500);
    p.Text(preview_name, cx, y + 28, 16, {.colour = ms::kOrange, .align = ms::Align::kCentre});
    p.Text(preview, cx, y + 58, 28, {.align = ms::Align::kCentre, .max_w = 440});
    y += 118;
  }
  const float foot_h = foot.empty() ? 0.0f : 30.0f * float(foot.size()) + 14.0f;
  if (!rows.empty()) {
    if (y > top + 80) p.YellowLine(cx, y, 500), y += 14;
    const float step = std::min(60.0f, (bottom - foot_h - y - 6) / float(rows.size())), size = std::min(48.0f, step - 4);
    const float cap = std::min(19.0f, step * 0.42f);
    for (const DetailRow& r : rows) {
      if (r.wheel >= 0) p.Wheel(ms::Art(r.wheel), x0, y + (step - size) * 0.5f, size, r.lit);
      const bool wheels = std::any_of(rows.begin(), rows.end(), [](const DetailRow& d) { return d.wheel >= 0; });
      const float nx = wheels ? x0 + 64 : x0, ty = y + (step - cap) * 0.5f;
      const float nw = p.Text(r.name, nx, ty, cap, {.colour = r.lit ? ms::kOrange : IM_COL32(125, 117, 104, 255), .max_w = (x1 - nx) * 0.62f});
      p.Text(r.value, x1, ty, cap, {.colour = r.lit ? ms::kWhite : IM_COL32(141, 134, 122, 255), .align = ms::Align::kRight, .max_w = x1 - nx - nw - 16});
      y += step;
    }
  }
  if (!foot.empty()) {
    y = bottom - foot_h;
    p.YellowLine(cx, y, 500);
    y += 14;
    for (const DetailRow& r : foot) {
      const float nw = p.Text(r.name, x0, y, 16, {.colour = ms::kOrange, .max_w = 200});
      p.Text(r.value, x1, y, 16, {.align = ms::Align::kRight, .max_w = x1 - x0 - nw - 16});
      y += 30;
    }
  }
  p.YellowLine(cx, bottom, 500);
}
// The game's menus are in capitals; an online name ("burn567#042") and "31 ms" stay as they are.
std::string Caps(const std::string& s) {
  const bool keep = s.find('#') != std::string::npos || (s.size() > 3 && s.compare(s.size() - 3, 3, " ms") == 0);
  return keep ? s : Upper(s);
}
// "Status:  Online" or "Playing as  burn567#042" as a row of the details.
DetailRow DetailOf(const std::string& line) {
  size_t cut = line.find(": ");
  if (cut == std::string::npos) cut = line.find("  ");
  if (cut == std::string::npos) return {Caps(line), ""};
  const size_t value = line.find_first_not_of(' ', cut + 1);
  return {Upper(line.substr(0, cut)), value == std::string::npos ? "" : Caps(line.substr(value))};
}
// The wheel of a ping: up to 80 ms good, up to 200 ms bad, more (or none) terrible.
ms::Art PingWheel(const std::string& ping) {
  const int value = !ping.empty() && std::isdigit(uint8_t(ping[0])) ? std::atoi(ping.c_str()) : 1000;
  return value <= 80 ? ms::kWheelGold : value <= 200 ? ms::kWheelSilver : ms::kWheelBronze;
}

// 04 ONLINE PLAY: sections of rows with two columns at the left, the chosen one's details at the right.
void DrawBrowserStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const ms::Page p = BeginStyled(a, 0.5f, 652);
  const int rows = int(v.rows.size()), visible = 10;
  int first = StyledScroll(a.scroll, a.row, rows, visible);
  if (first > 0 && (v.rows[size_t(first - 1)].flags & BNX_ROW_HEADING) && a.row < first + visible - 1) --first;
  const float step = 43, top = 204;
  if (a.row >= first && a.row < first + visible) p.Selected(382, top + float(a.row - first) * step, 660, 44);
  for (int i = first; i < rows && i < first + visible; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float y = top + float(i - first) * step;
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    if (r.flags & BNX_ROW_HEADING) {
      p.Brush(382, y + 2, 640, 32, IM_COL32(0xB8, 0x89, 0x0F, 255), 0.95f);
      p.Text(r.text, 96, y - 7, 17, {.max_w = 300});
      p.Text(r.tag, 484, y - 5, 14, {.align = ms::Align::kCentre});
      p.Text(r.value, 628, y - 5, 14, {.align = ms::Align::kCentre});
      continue;
    }
    if (r.flags & BNX_ROW_INFO) {
      p.Text(r.text, 96, y - 8, 15, {.colour = ms::kGrey, .max_w = 580});
      continue;
    }
    if (!chosen) p.Dark(382, y, 620, 36);
    ms::Art wheel;
    const bool has = WheelOf(r.flags, &wheel);
    if (has && (r.flags & BNX_ROW_GOOD) && r.value.find(" ms") != std::string::npos) wheel = PingWheel(r.value);
    if (has) p.Wheel(wheel, 92, y - 14, 28);
    p.Text(Upper(r.text), has ? 132.0f : 96.0f, y - 9, chosen ? 18.0f : 17.0f,
           {.colour = chosen ? ms::kWhite : dim ? ms::kGrey : ms::kOrange, .slant = chosen ? 0.12f : 0.0f, .max_w = has ? 260.0f : 300.0f});
    p.Text(r.tag == "-" ? "" : Caps(r.tag), 484, y - 8, 15, {.colour = StateColour(r.flags, dim ? ms::kGrey : ms::kCream), .align = ms::Align::kCentre, .max_w = 170});
    p.Text(r.value == "-" && !has ? "" : Caps(r.value), 628, y - 8, 15, {.colour = chosen ? ms::kWhite : ms::kCream, .align = ms::Align::kCentre, .max_w = 100});
  }
  ScrollBar(p, 712, 190, 420, first, visible, rows);
  if (!v.panel_show) return;
  std::vector<DetailRow> big, foot;
  for (const std::string& line : v.panel_line)
    if (!line.empty()) big.push_back(DetailOf(line));
  for (const std::string& line : v.panel_extra)
    if (!line.empty()) foot.push_back(DetailOf(line));
  if (a.row < rows)  // the wheels: the state's own colour on STATUS, the ping's on PING
    for (DetailRow& d : big) {
      ms::Art wheel;
      if (d.name == "STATUS" && WheelOf(v.rows[size_t(a.row)].flags, &wheel)) d.wheel = wheel;
      if (d.name == "PING" && !d.value.empty()) d.wheel = PingWheel(d.value);
    }
  Details(p, 966, 194, 614, Upper(v.panel_source.empty() ? v.panel_heading : v.panel_source), v.help, big, foot, v.panel_note);
}

// 06 the online main menu, 11 OPTIONS (with details: the list at the left), and the notices: centred rows.
void DrawMenuStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const bool side = v.panel_show;
  const ms::Page p = BeginStyled(a, side ? 0.35f : 0.48f, side ? 652.0f : 648.0f);
  const int rows = int(v.rows.size());
  const float cx = side ? 350.0f : 640.0f, w = side ? 480.0f : 520.0f, top = side ? 226.0f : 238.0f;
  const float room = side ? 380.0f : 320.0f, step = std::min(51.0f, room / float(std::max(1, rows)));
  const auto at = [&](int i) { return top + float(i) * step + (i > a.row ? 8.0f : 0.0f) + (i >= a.row && i ? 8.0f : 0.0f); };
  p.Selected(cx, at(a.row), w + 120, std::min(58.0f, step + 12));
  for (int i = 0; i < rows; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    const float y = at(i), cap = chosen ? std::min(26.0f, step * 0.55f) : std::min(18.0f, step * 0.4f);
    if (!chosen) p.Dark(cx, y, w, step - 8);
    const float tw = p.Text(r.text, cx, y - cap * 0.5f, cap,
                            {.colour = dim ? ms::kGrey : chosen ? ms::kWhite : ms::kOrange, .align = ms::Align::kCentre, .slant = chosen ? 0.12f : 0.0f, .max_w = w - 40});
    if (!r.value.empty()) p.Text(r.value, cx + tw * 0.5f + 18, y - 6, 12, {.colour = ms::kGrey});
  }
  if (!side) return HelpStrip(p, v.help, 588, 860);
  std::vector<DetailRow> details;
  for (const auto& [name, value] : v.details) details.push_back({name, value});
  Details(p, 950, 194, 588, v.panel_heading, v.help, details, {});
}

// 07 AVAILABLE GAMES: a wheel, the session with its host under it, six boxes for the players, the ping, the state.
void DrawTableStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const ms::Page p = BeginStyled(a, 0.5f, 642);
  const int rows = int(v.rows.size());
  int first_row = 0;
  if (rows && (v.rows[0].flags & BNX_ROW_HEADING)) {
    const PluginRow& r = v.rows[0];
    p.Text(r.text, 150, 204, 15, {.colour = ms::kYellow});
    p.Text(r.tag, 690, 204, 15, {.colour = ms::kYellow, .align = ms::Align::kCentre});
    p.Text(r.value, 866, 204, 15, {.colour = ms::kYellow, .align = ms::Align::kCentre});
    p.Text(r.extra, 1062, 204, 15, {.colour = ms::kYellow, .align = ms::Align::kCentre});
    p.YellowLine(640, 232, 1120);
    first_row = 1;
  }
  const int visible = 4, count = rows - first_row;
  const int first = first_row + StyledScroll(a.scroll, std::max(0, a.row - first_row), count, visible);
  if (a.row >= first) p.Selected(640, 276 + float(a.row - first) * 68, 1130, 64);
  for (int i = first; i < rows && i < first + visible; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float y = 276 + float(i - first) * 68;
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    const ImU32 ink = chosen ? ms::kWhite : dim ? ms::kGrey : ms::kOrange;
    if (r.flags & (BNX_ROW_INFO | BNX_ROW_CENTER | BNX_ROW_HEADING)) {
      p.Text(r.text, 640, y - 9, 18, {.colour = (r.flags & BNX_ROW_INFO) ? ms::kCream : ink, .align = ms::Align::kCentre, .max_w = 1000});
      continue;
    }
    if (!chosen) p.Dark(640, y, 1080, 58);
    ms::Art wheel;
    if (WheelOf(r.flags, &wheel)) p.Wheel(wheel, 96, y - 20, 40);
    p.Text(r.text, 150, y - (r.sub.empty() ? 10.0f : 19.0f), chosen ? 21.0f : 19.0f, {.colour = ink, .slant = chosen ? 0.12f : 0.0f, .max_w = 440});
    p.Text(r.sub, 152, y + 8, 12.5f, {.colour = ms::kCream, .max_w = 440});
    int in = 0, of = 0;
    if (std::sscanf(r.tag.c_str(), "%d / %d", &in, &of) == 2 && of > 0 && of <= 8) p.Segments(690 - float(of) * 8.5f, y - 9, float(of) * 17 - 4, of, in);
    else p.Text(r.tag, 690, y - 8, 17, {.align = ms::Align::kCentre});
    p.Text(r.value.empty() ? "-" : r.value, 866, y - 8, 17, {.align = ms::Align::kCentre});
    p.Text(r.extra, 1062, y - 9, 18, {.colour = StateColour(r.flags, ms::kCream), .align = ms::Align::kCentre, .max_w = 190});
  }
  ScrollBar(p, 1204, 244, 268, first - first_row, visible, count);
  HelpStrip(p, v.help, 566, 1000);
}

// 08 ONLINE SETTINGS: sections of settings at the left (gold on, bronze off), the chosen one's text at the right.
void DrawOptionsStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const ms::Page p = BeginStyled(a, 0.55f, 652);
  const int rows = int(v.rows.size());
  const float top = 200, step = std::clamp(420.0f / float(std::max(1, rows)), 34.0f, 43.0f);
  const int visible = int(424.0f / step);
  int first = StyledScroll(a.scroll, a.row, rows, visible);
  if (first > 0 && (v.rows[size_t(first - 1)].flags & BNX_ROW_HEADING) && a.row < first + visible - 1) --first;
  const auto at = [&](int i) { return top + float(i - first) * step; };
  if (a.row >= first && a.row < first + visible) p.Selected(374, at(a.row), 660, step + 5);
  for (int i = first; i < rows && i < first + visible; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float y = at(i);
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    if (r.flags & BNX_ROW_HEADING) {
      p.Brush(374, y + 2, 630, std::min(30.0f, step - 4), IM_COL32(0xB8, 0x89, 0x0F, 255), 0.95f);
      p.Text(r.text, 92, y - 7, 16, {.max_w = 560});
      continue;
    }
    if (r.flags & BNX_ROW_INFO) {
      if (r.value.empty()) p.Text(r.text, 374, y - 7, 14, {.colour = ms::kYellow, .align = ms::Align::kCentre, .max_w = 600});
      else p.Text(r.text, 92, y - 7, 15, {.colour = ms::kGrey, .max_w = 330}), p.Text(r.value, 566, y - 7, 15, {.colour = ms::kGrey, .align = ms::Align::kCentre, .max_w = 230});
      continue;
    }
    if (!chosen) p.Dark(374, y, 610, step - 5);
    const ImU32 ink = chosen ? ms::kWhite : dim ? ms::kGrey : ms::kOrange;
    if (r.flags & BNX_ROW_CENTER) {
      p.Text(r.text, 374, y - 9, chosen ? 18.0f : 17.0f, {.colour = ink, .align = ms::Align::kCentre, .max_w = 560});
      continue;
    }
    ms::Art wheel;
    bool has = WheelOf(r.flags, &wheel);
    if (!has && (r.value == "ON" || r.value == "OFF")) has = true, wheel = r.value == "ON" ? ms::kWheelGold : ms::kWheelBronze;
    if (has) p.Wheel(wheel, 88, y - 14, 28, !dim);
    p.Text(r.text, has ? 128.0f : 92.0f, y - 9, chosen ? 18.0f : 17.0f, {.colour = ink, .max_w = has ? 320.0f : 350.0f});
    const float vw = p.Text(r.value, 566, y - 8, 16, {.colour = chosen ? ms::kWhite : ms::kCream, .align = ms::Align::kCentre, .max_w = 170});
    if (chosen && (r.flags & BNX_ROW_SELECTOR)) {
      const float d = std::max(66.0f, vw * 0.5f + 20);
      p.Chevron(566 - d, y, 20, true);
      p.Chevron(566 + d, y, 20, false);
    }
  }
  ScrollBar(p, 712, 186, 424, first, visible, rows);
  const PluginRow none, &r = a.row < rows ? v.rows[size_t(a.row)] : none;
  std::vector<DetailRow> now;
  if (r.value == "ON" || r.value == "OFF")
    now = {{"ON", r.value == "ON" ? "NOW" : "", ms::kWheelGold, r.value == "ON"}, {"OFF", r.value == "OFF" ? "NOW" : "", ms::kWheelBronze, r.value == "OFF"}};
  else if (!r.value.empty()) now = {{"NOW", r.value}};
  if (v.panel_show)  // the page's own words beside ON and OFF
    for (const std::string& line : v.panel_line)
      for (DetailRow& d : now)
        if (const DetailRow own = DetailOf(line); own.name == d.name) d.value = own.value;
  Details(p, 966, 194, 604, r.text, v.help, now, {}, {}, v.panel_show ? v.panel_source : "", v.panel_show ? v.panel_heading : "");
}

// 05 the mod notice and 10 a notice: the message on the tilted board, the choices on brush strips under it.
void DrawNoticeStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const ms::Page p = BeginStyled(a, 0.35f, 645);
  std::vector<const PluginRow*> list, buttons;
  std::string heading, last;
  int chosen = -1;
  for (size_t i = 0; i < v.rows.size(); ++i) {
    const PluginRow& r = v.rows[i];
    if (r.flags & BNX_ROW_HEADING) heading = r.text;
    else if (!(r.flags & BNX_ROW_INFO)) {
      if (int(i) == a.row) chosen = int(buttons.size());
      buttons.push_back(&r);
    } else if (r.value.empty()) last = r.text;
    else list.push_back(&r);
  }
  const bool plain = heading.empty();
  const float w = plain ? 620.0f : 680.0f, cap = plain ? 23.0f : 17.0f, line = plain ? 38.0f : 27.0f;
  const std::vector<std::string> text = p.Wrap(v.help, cap, w - 90);
  const float h = plain ? std::max(210.0f, float(text.size()) * line + 100) : 296.0f;
  const float x = 640 - w / 2, y = plain ? 222.0f : 190.0f, degrees = plain ? -2.0f : -1.6f;
  p.Board(x, y, w, h, degrees);
  const ms::Page::Tilted board{x, y, w, h, degrees};
  const auto turned = [&](float bx, float by) { return board.At(bx, by); };
  const auto put = [&](const std::string& s, float bx, float by, float size, const ms::TextStyle& o) { p.BoardText(board, s, bx, by, size, o); };
  const auto rule = [&](float by) { p.BoardLine(board, by, 560); };
  float by = plain ? h / 2 - (float(text.size()) * line - (line - cap)) / 2 : 30.0f;
  for (const std::string& s : text) put(s, w / 2, by, cap, {.align = ms::Align::kCentre}), by += line;
  if (!plain) {
    rule(98);
    put(heading, w / 2, 112, 16, {.colour = ms::kYellow, .align = ms::Align::kCentre});
    const size_t shown = list.size() > 6 ? 5 : list.size();  // more than fit: the first five and how many are left
    const float step = std::min(44.0f, 96.0f / float(std::max<size_t>(1, shown + (shown < list.size()))));
    const float size = std::min(17.0f, step * 0.7f);
    float ry = 144;
    for (size_t i = 0; i < shown; ++i, ry += step) {
      const ImVec2 at = turned(66 + 17, ry + step / 2);
      const float q = std::min(34.0f, step);
      p.Wheel(ms::kWheelGold, at.x - q / 2, at.y - q / 2, q);
      put(list[i]->text, 112, ry + (step - size) / 2, size, {.colour = ms::kOrange, .max_w = 330});
      put(list[i]->value, 616, ry + (step - size) / 2, size, {.align = ms::Align::kRight, .max_w = 160});
    }
    if (shown < list.size()) put("AND " + std::to_string(list.size() - shown) + " MORE", 112, ry + (step - size) / 2, size, {.colour = ms::kCream});
    rule(246);
    put(last, w / 2, 260, 15, {.colour = ms::kCream, .align = ms::Align::kCentre, .max_w = w - 60});
  }
  float cy = y + h + (plain ? 68.0f : 46.0f);
  for (int i = 0; i < int(buttons.size()); ++i, cy += 50) {
    const bool on = i == chosen;
    p.Brush(640, cy, on ? (plain ? 420.0f : 600.0f) : 500.0f, on ? 46.0f : 34.0f, on ? ms::kGold : IM_COL32(0x57, 0x53, 0x4A, 255), on ? 0.95f : 0.85f);
    const float size = on ? (plain ? 27.0f : 24.0f) : 18.0f;
    p.Text(buttons[size_t(i)]->text, 640, cy - size / 2, size, {.colour = on ? ms::kWhite : ms::kOrange, .align = ms::Align::kCentre, .slant = 0.2f, .max_w = 480});
  }
}

// 12 NETWORK DIAGNOSTICS: the route's steps in a row, the chosen one larger, its details below.
void DrawRouteStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const ms::Page p = BeginStyled(a, 0.4f, 648);
  p.Selected(640, 226, 620, 52);
  p.Text("YOUR ROUTE ONLINE", 640, 214, 23, {.align = ms::Align::kCentre, .slant = 0.12f, .max_w = 560});
  p.Strip(350, 176, 20, 1260);
  const int steps = int(v.rows.size());
  const float gap = 1020.0f / float(std::max(1, steps - 1));
  for (int i = 0; i < steps; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float x = 130 + float(i) * gap;
    const bool chosen = i == a.row, good = (r.flags & BNX_ROW_GOOD) != 0;
    for (int k = 0; k < 3 && i + 1 < steps; ++k) p.Chevron(x + gap / 2 - 22 + float(k) * 22, 338, 28, false, good ? 1.0f : 0.35f);
    ms::Art wheel = ms::kWheelBronze;
    WheelOf(r.flags, &wheel);
    const float q = chosen ? 104.0f : 82.0f;
    p.Wheel(wheel, x - q / 2, 338 - q / 2, q);
    p.Text(r.text, x, 404, chosen ? 18.0f : 15.0f, {.colour = chosen ? ms::kWhite : ms::kOrange, .align = ms::Align::kCentre, .max_w = 180});
    p.Text(r.value, x, 452, 15, {.colour = StateColour(r.flags, ms::kCream), .align = ms::Align::kCentre, .max_w = 190});
  }
  p.Shade(190, 488, 900, 112, 0.6f);
  p.Text(v.panel_heading, 640, 498, 20, {.colour = ms::kYellow, .align = ms::Align::kCentre, .max_w = 840});
  const float y = p.Paragraph(v.help, 640, 530, 16, 900, {.align = ms::Align::kCentre}, 2);
  std::string foot;
  for (const std::string& line : v.panel_line)
    if (!line.empty()) foot += (foot.empty() ? "" : "     ") + line;
  p.Text(foot, 640, y + 8, 15, {.colour = ms::kCream, .align = ms::Align::kCentre, .max_w = 1000});
  if (!v.panel_note.empty()) p.Text(v.panel_note, 640, y + 32, 13, {.colour = ms::kCream, .align = ms::Align::kCentre, .max_w = 1000});
}

// 09 CLIP SERVER: six of the game's crash photos, the servers at the left, the chosen one's details at the right.
void DrawClipsStyled(const StyledArgs& a) {
  const PluginView& v = *a.v;
  const ms::Page p = BeginStyled(a, 0.45f, 652);
  p.Strip(270, 132, 20, 1260);
  for (int i = 0; i < 6; ++i) p.Photo(ms::Art(ms::kPhoto0 + i), 62 + float(i) * 196, 214, 184, 112);
  const int rows = int(v.rows.size()), visible = std::min(rows, 6);
  const float step = std::min(52.0f, 250.0f / float(std::max(1, visible)));
  const int first = StyledScroll(a.scroll, a.row, rows, visible);
  if (a.row >= first && a.row < first + visible) p.Selected(340, 384 + float(a.row - first) * step, 600, step - 2);
  for (int i = first; i < first + visible; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float y = 384 + float(i - first) * step;
    const bool chosen = i == a.row, dim = (r.flags & BNX_ROW_DIM) != 0;
    const ImU32 ink = chosen ? ms::kWhite : dim ? ms::kGrey : ms::kOrange;
    if (!chosen) p.Dark(340, y, (r.flags & BNX_ROW_CENTER) ? 360.0f : 560.0f, step - 8);
    if (r.flags & BNX_ROW_CENTER) {
      p.Text(r.text, 340, y - 9, 18, {.colour = ink, .align = ms::Align::kCentre, .max_w = 480});
      continue;
    }
    ms::Art wheel;
    if (WheelOf(r.flags, &wheel)) p.Wheel(wheel, 82, y - 17, 34);
    const float w = p.Text(r.text, 130, y - (chosen ? 10.0f : 9.0f), chosen ? 21.0f : 18.0f, {.colour = ink, .slant = chosen ? 0.12f : 0.0f, .max_w = r.tag.empty() ? 300.0f : 220.0f});
    if (!r.tag.empty()) p.Text(r.tag, 142 + w, y - 5, 12, {.colour = ms::kCream});
    p.Text(r.value, 528, y - 8, 16, {.colour = StateColour(r.flags, ms::kCream), .align = ms::Align::kCentre, .max_w = 170});
  }
  ScrollBar(p, 648, 360, 250, first, visible, rows);
  std::vector<DetailRow> now;
  for (const std::string& line : v.panel_line)
    if (!line.empty()) now.push_back(DetailOf(line));
  ms::Art wheel;
  if (!now.empty() && a.row < rows && WheelOf(v.rows[size_t(a.row)].flags, &wheel)) now[0].wheel = wheel;
  Details(p, 934, 358, 606, v.panel_heading, v.help, now, {});
}

// 14 JUKEBOX: the songs (gold on, bronze off) and the fixed rows at the left; at the right the chosen song's cover on a
// taped polaroid, its names and the player.
void DrawJukeboxStyled(StyledArgs a) {
  const PluginView& v = *a.v;
  const int songs = v.list, rows = v.list + v.footers;
  std::vector<ms::Prompt> prompts;
  if (a.row < songs) prompts.push_back(PromptOf(v.alt_button.c_str(), v.alt_action));
  if (v.player_show && !v.player_dim[0]) prompts.push_back(PromptOf(v.player_button[0].c_str(), v.player_action[0]));
  prompts.push_back({"Back", {"B"}});
  prompts.push_back({a.row < songs ? "Play Song" : (v.rows[size_t(a.row)].flags & BNX_ROW_SELECTOR) ? "Change" : "Select", {"A"}});
  a.prompts = &prompts;
  const ms::Page p = BeginStyled(a, 0.45f, 652);
  p.Text(v.heading_text, 136, 190, 14, {.colour = ms::kYellow});
  p.Text(v.heading_tag, 540, 190, 14, {.colour = ms::kYellow, .align = ms::Align::kCentre});
  p.Text("ON", 640, 190, 14, {.colour = ms::kYellow, .align = ms::Align::kCentre});
  p.YellowLine(376, 214, 640);
  const int visible = 8, first = StyledScroll(a.scroll, a.row < songs ? a.row : *a.scroll, songs, visible);
  const auto foot = [&](int i) { return 572 + float(i - songs) * 38; };
  if (rows) p.Selected(376, a.row < songs ? 244 + float(a.row - first) * 41 : foot(a.row), 660, 44);
  if (!songs) p.Text(v.empty_text, 376, 380, 18, {.colour = ms::kGrey, .align = ms::Align::kCentre, .max_w = 560});
  for (int i = first; i < songs && i < first + visible; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float y = 244 + float(i - first) * 41;
    const bool chosen = i == a.row, on = r.value == "ON", bad = (r.flags & BNX_ROW_DIM) != 0;
    if (!chosen) p.Dark(376, y, 620, 35);
    if (r.flags & BNX_ROW_MARK) p.Chevron(75, y, 20, false);  // the song that is heard
    p.Text(r.text, 96, y - (chosen ? 9.0f : 8.0f), chosen ? 18.0f : 16.5f,
           {.colour = chosen ? ms::kWhite : on ? ms::kOrange : ms::kGrey, .slant = chosen ? 0.12f : 0.0f, .max_w = 380});
    p.Text(bad ? r.value : r.tag, 540, y - 7, 14, {.colour = bad ? ms::kBad : r.tag == "CUSTOM" ? ms::kYellow : ms::kCream, .align = ms::Align::kCentre, .max_w = 110});
    p.Wheel(on ? ms::kWheelGold : ms::kWheelBronze, 626, y - 14, 28);
  }
  ScrollBar(p, 706, 228, 312, first, visible, songs);
  for (int i = songs; i < rows; ++i) {
    const PluginRow& r = v.rows[size_t(i)];
    const float y = foot(i);
    const bool chosen = i == a.row;
    const ImU32 ink = chosen ? ms::kWhite : (r.flags & BNX_ROW_DIM) ? ms::kGrey : ms::kOrange;
    if (!chosen) p.Dark(376, y, 600, 34);
    const size_t colon = r.text.find(':');
    if (!(r.flags & BNX_ROW_SELECTOR) || colon == std::string::npos) {
      p.Text(r.text, 376, y - 8, 17, {.colour = ink, .align = ms::Align::kCentre, .max_w = 560});
      continue;
    }
    const float w = p.Text(r.text.substr(0, colon), 240, y - 8, 17, {.colour = ink, .align = ms::Align::kCentre});
    const size_t value = r.text.find_first_not_of(' ', colon + 1);
    p.Text(value == std::string::npos ? "" : r.text.substr(value), 480, y - 8, 17, {.align = ms::Align::kCentre, .max_w = 150});
    p.Chevron(392, y, 20, true);
    p.Chevron(568, y, 20, false);
    if (!v.shortcut_button.empty() && p.Button(v.shortcut_button.c_str(), 240 - w / 2 - 50, y - 13, 26) <= 0)
      p.Text(v.shortcut_button == "LT" ? "ZL" : v.shortcut_button, 240 - w / 2 - 40, y - 7, 14, {.colour = ms::kCream});
  }
  p.Paragraph(v.note, 86, 642, 12.5f, 480, {.colour = ms::kCream}, 3);

  if (!v.panel_show) return;
  p.Shade(970 - 313, 468, 626, 148, 0.72f);
  p.Polaroid(a.art, Upper(v.panel_line[2]), 806, 164, 300, 4);
  p.YellowLine(970, 474, 480);
  p.Text(Upper(v.panel_line[0]), 970, 486, 24, {.align = ms::Align::kCentre, .max_w = 440});
  p.Text(Upper(v.panel_line[1]), 970, 520, 18, {.colour = ms::kOrange, .align = ms::Align::kCentre, .max_w = 440});
  if (v.player_show) {
    uint32_t elapsed = v.elapsed_ms;  // the time runs on between two readings of the plugin
    if (!v.player_paused && elapsed) elapsed += uint32_t(std::clamp(ImGui::GetTime() - v.read_time, 0.0, 1.0) * 1000.0);
    if (v.duration_ms) elapsed = std::min(elapsed, v.duration_ms);
    if (v.duration_ms) p.Segments(766, 556, 320, 20, int(uint64_t(elapsed) * 20 / v.duration_ms), 16);
    p.Text(v.duration_ms ? Clock(elapsed) + " / " + Clock(v.duration_ms) : Clock(elapsed), v.duration_ms ? 1104.0f : 766.0f, 557, 15, {});
    p.Text(v.player_state, 766, 586, 15, {.colour = ms::kYellow, .max_w = 250});
    ms::Page faint = p;
    if (!v.player_dim[1]) p.Button("LB", 1056, 580, 24);
    else faint.alpha *= 0.35f, faint.Button("LB", 1056, 580, 24);
    p.Text("SONG", 1096, 586, 14, {.colour = ms::kCream});
    faint.alpha = p.alpha * 0.35f;
    (v.player_dim[2] ? faint : p).Button("RB", 1152, 580, 24);
  }
  p.YellowLine(970, 618, 480);
  // The heading matters only while the song shown is not the one heard: the note then names that one.
  p.Text(v.panel_note, 970, 628, 12.5f, {.colour = ms::kCream, .align = ms::Align::kCentre, .max_w = 480});
}

void DrawStyledPage(const StyledArgs& a) {
  if (g_style) {
    switch (a.v->style) {
      case BNX_PAGE_STYLE_BROWSER: DrawBrowserStyled(a); break;
      case BNX_PAGE_STYLE_MENU: DrawMenuStyled(a); break;
      case BNX_PAGE_STYLE_TABLE: DrawTableStyled(a); break;
      case BNX_PAGE_STYLE_NOTICE: DrawNoticeStyled(a); break;
      case BNX_PAGE_STYLE_ROUTE: DrawRouteStyled(a); break;
      case BNX_PAGE_STYLE_CLIPS: DrawClipsStyled(a); break;
      default: DrawOptionsStyled(a); break;
    }
    return;
  }
  switch (a.v->style) {
    case BNX_PAGE_STYLE_BROWSER: DrawBrowser(a); break;
    case BNX_PAGE_STYLE_MENU: DrawMenu(a); break;
    case BNX_PAGE_STYLE_TABLE: DrawTable(a); break;
    default: DrawOptions(a); break;
  }
}

// The cursor's next row in a styled page: headings and information lines are passed over.
#if !REX_PLATFORM_SWITCH
// The PC's test pictures (mod_pages_test_open=sample_menu / sample_games): the two pages that need a server, with
// made-up rows, to look at their layout without one.
PluginView SampleView(const std::string& test, int* row) {
  PluginView v;
  v.title = "ONLINE";
  if (test == "sample_menu") {
    v.style = BNX_PAGE_STYLE_MENU;
    v.subtitle = "[MAIN MENU]";
    v.help = "Browse open lobbies and games already underway.";
    v.alt_button = "Y", v.alt_action = "SETTINGS";
    v.badge[0] = "TALLY", v.badge[1] = "burn567#042", v.badge[2] = "CONNECTED";
    for (const char* t : {"AVAILABLE GAMES", "QUICK MATCH", "CUSTOM MATCH", "CREATE MATCH", "SCOREBOARDS", "OPTIONS"}) v.rows.emplace_back().text = t;
    *row = 0;
    return v;
  }
  v.style = BNX_PAGE_STYLE_TABLE;
  v.subtitle = "[AVAILABLE GAMES]";
  v.help = "Select a session to join its lobby. A game in progress can be joined once its race ends.";
  v.alt_button = "Y", v.alt_action = "REFRESH", v.row_action = "JOIN";
  v.badge[0] = "TALLY", v.badge[1] = "4 GAMES", v.badge[2] = "ONLINE";
  const auto add = [&](const char* text, const char* sub, const char* tag, const char* value, const char* extra, uint32_t flags) {
    PluginRow& r = v.rows.emplace_back();
    r.text = text, r.sub = sub, r.tag = tag, r.value = value, r.extra = extra, r.flags = flags;
  };
  add("SESSION / HOST", "", "PLAYERS", "PING", "STATUS", BNX_ROW_HEADING);
  add("JEFF'S GAME", "HOST: JEFF#001", "2 / 6", "-", "IN LOBBY", BNX_ROW_GOOD);
  add("SHIPA'S GAME", "HOST: SHIPA#118   PASSWORD", "4 / 6", "-", "IN LOBBY", BNX_ROW_GOOD);
  add("THE LONGEST NAME A SESSION CAN HAVE HERE'S GAME", "HOST: TESTDRIVER#305", "6 / 6", "180 ms", "FULL", BNX_ROW_WARN);
  add("ROADRAGE'S GAME", "HOST: ROADRAGE#777", "3 / 6", "-", "IN PROGRESS", BNX_ROW_BAD);
  add("A FIFTH GAME", "HOST: FIVE#005", "1 / 6", "-", "IN LOBBY", BNX_ROW_GOOD);
  *row = 1;
  return v;
}
#endif

int StyledStep(const PluginView& v, int row, int dir) {
  const int rows = int(v.rows.size());
  for (int n = 0; n < rows; ++n) {
    row = (row + dir + rows) % rows;
    if (RowChoosable(v.rows[size_t(row)])) return row;
  }
  return row;
}

}  // namespace

void Open(Page page, From from) {
  g_request_from.store(int(from));
  g_request.store(int(page));
}
std::string g_notice_title, g_notice_text;  // (g_pages_mutex)
void ShowNotice(const std::string& title, const std::string& text) {
  {
    std::lock_guard<std::mutex> lock(g_pages_mutex);
    g_notice_title = title;
    g_notice_text = text;
  }
  Open(Page::kNotice, From::kOverlay);
}

void OpenAchievements(From from) {
  g_request_from.store(int(from));
  g_request.store(int(Page::kAchievements));
}
std::string g_close_plugin;  // MP-B 0.1.0: a plugin asked to close its page (g_pages_mutex)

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
void ClosePlugin(const std::string& plugin_id) {
  std::lock_guard<std::mutex> lock(g_pages_mutex);
  g_close_plugin = plugin_id;
}
bool HasPluginPage(const std::string& plugin_id) {
  std::lock_guard<std::mutex> lock(g_pages_mutex);
  for (const auto& p : g_pages)
    if (p.plugin == plugin_id) return true;
  return false;
}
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
  static constexpr int kAchTabs = burnout::achievements::kCategoryCount;
  std::vector<AchRow> ach_rows[kAchTabs];
  int ach_tab = 0, ach_row[kAchTabs] = {}, ach_scroll[kAchTabs] = {};
  std::map<uint32_t, std::unique_ptr<rex::ui::ImmediateTexture>> ach_stickers;  // by id * 2 + unlocked, made once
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
  // 0.5.2: a plugin's page opened from MODS (its A, MOD OPTIONS) goes back to MODS, on the same row.
  bool plugin_from_mods = false;
  int mods_return_row = 0;
  int last_highlight = -1;    // the row the plugin was last told of (BNX_PAGE_HIGHLIGHT)
  double keys_start = 0.0;    // mod_pages_test_keys' clock (from the first page of an opening)
  std::vector<ArtTexture> art;
  // 0.5.2: CONFIGURATION: indexes into the game menu's Settings rows
  std::vector<size_t> cfg;
  int cfg_ask = 0;             // the question before the reset: 1 on Cancel, 2 on Reset, 0 not asked
  bool cfg_was_reset = false;  // the reset was done (its note, until another row is chosen)
  int cfg_scroll = 0;
  // MP-B 0.3.1
  bool inject_back = false;         // the page closed for the game's own Back: pressed for the game once it is closed
  // MP-B 0.3.2: the online main menu is the port's whenever the game's is up, the login is done and the game shows
  // no message box of its own; after an item was handed to the game it waits until hold_until_ms (the game's time to
  // change its screen or raise its box).
  int64_t hold_until_ms = 0, popup_ms = 0;
  // The OPTIONS menu (Page::kOptions): opened by the online menus, B comes back to them.
  std::vector<std::pair<std::string, std::string>> hub_details[5];  // by Item::kind: what is inside, read once an opening
  int hub_read = -1;                                               // the opening they were read in
  int test_update = 0;  // the PC's test pictures of the update popup: 1 + its Phase
  bool hub = false, hub_online = false, hub_return = false;
  std::string hub_badge[3];
  int hub_row = 0;
  uint32_t hub_mode = 3;  // the multiplayer page to come back to: 2 the online main menu, 3 the online settings
  int openings = 0;  // pages opened so far (mod_pages_test_keys' parts)  // ... when, and the player's last press since (steady clock)
  bool config_return = false;       // CONFIGURATION was opened from the online settings: B goes back to them
  bool main_menu_reached = false;   // the credits line's rule (see OnDraw)
  uint32_t last_screen = ~0u;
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
  // MP-B 0.3.0: the port credits line in the front end, and the X prompt on the Burnout Clips screens.
  // MP-B 0.3.1: the line is shown only until the main menu is reached (and on the online menus' pages); the online
  // main menu opens by itself when the game's own comes up.
  if ((burnout::menu_patch::FrontEndShown() && !s_->main_menu_reached) || burnout::mp::ClipsScreenUp() ||
      burnout::mp::OnlineMenuReady())
    return true;
  if (ms::Loaded() && !burnout::menu_patch::FrontEndShown()) return true;  // (one frame: a race has no use for the menu art)
  if (burnout::menu_patch::CurrentScreen() != s_->last_screen) return true;  // (one frame: the screen's change is noted)
  return !s_->test_opened && !TEST_PAGE(open).empty();  // (test runs: until the page was opened)
}

void ModPagesDialog::OnDraw(ImGuiIO& io) {
  const SdkContextScope context;  // 2026-12-19: the PC build shows the pages too
  burnout::controls_page::LoadArt(immediate_drawer_ ? immediate_drawer_() : nullptr);
  State& s = *s_;
  if (!s.test_opened && ImGui::GetTime() > double(TEST_PAGE(open_at))) {  // mod_pages_test_open
    s.test_opened = true;
    const std::string test = TEST_PAGE(open);
    if (test == "mods") Open(Page::kMods, From::kDriverDetails);
    else if (test == "achievements" || test == "sample_achievements") OpenAchievements(From::kDriverDetails);
    else if (test == "config") Open(Page::kConfig, From::kDriverDetails);
    else if (test == "controls") Open(Page::kControls, From::kDriverDetails);
    else if (test == "options") s.hub = s.hub_online = true, Open(Page::kOptions, From::kDriverDetails);
    else if (test == "clips") burnout::mp::SetPageMode(1), OpenPlugin("multiplayer", "", From::kDriverDetails);
    else if (test == "notice" || test.rfind("sample", 0) == 0) {
      ShowNotice("ONLINE", "Multiplayer is not currently supported for this build.");
      if (test.starts_with("sample_update")) s.test_update = 1 + std::atoi(test.c_str() + 13);
    }
    else if (!test.empty()) OpenPlugin(test, test, From::kDriverDetails);
  }
  // MP-B 0.3.1 (emulator run emu_mpb031_b): IsOpen() is the request OR the open flag, and the request was taken
  // here before the flag was set further down. The game's thread (the online gate, which holds the login while
  // the page is open) read "not open" in between, took the page for closed and let the login go on offline: the
  // page then stood over the main menu and CONNECT led nowhere. The flag is set before the request is taken.
  if (g_request.load() != 0) g_open = true;
  if (const int want = g_request.exchange(0)) {
    s.page = Page(want);
    if (s.page == Page::kPlugin) {
      std::lock_guard<std::mutex> lock(g_pages_mutex);
      s.plugin = g_request_plugin;
      s.title = "[" + Upper(g_request_label) + "]";
      for (const auto& p : g_pages)  // MP-B 0.3.0: a label other than the page's own row keeps its own title
        if (p.plugin == s.plugin && p.page.title && (!p.page.menu_label || Upper(g_request_label) == p.page.menu_label))
          s.title = p.page.title;
      s.view = {};
      s.announce_open = true;
    }
    s.phase = State::Phase::kOpening;
    s.row = 0;
    s.scroll = 0;
    s.message.clear();
    s.view_time = -10.0;
    s.opened = ImGui::GetTime();
    s.keys_start = s.opened;
    ++s.openings;
    s.draws_since_open = 0;
    s.test_key = 0;
    s.plugin_from_mods = false;
    s.last_highlight = -1;
    if (s.page == Page::kMods) s.mods = rex::filesystem::ListMods();
    if (s.page == Page::kConfig) {
      s.cfg.clear();
      s.cfg_ask = 0;
      s.cfg_was_reset = false;
      s.cfg_scroll = 0;
      if (auto* menu = blur::GameMenuDialog::Instance())
        if (menu->ConfigBegin()) {
          for (const char* key : kConfigKeys)
            for (size_t i = 0; const auto* row = menu->ConfigAt(i); ++i)
              if (row->key == key) s.cfg.push_back(i);
          for (size_t i = 0; const auto* row = menu->ConfigAt(i); ++i)  // the sticks, and what a later base adds
            if (!ConfigElsewhere(row->key) && std::find(s.cfg.begin(), s.cfg.end(), i) == s.cfg.end()) s.cfg.push_back(i);
        }
    }
    s.from = From(g_request_from.load());
    if (s.page == Page::kControls) burnout::controls_page::Open();
    if (s.page == Page::kOptions) s.row = s.hub_row;
    else if (s.page == Page::kPlugin && !s.hub_return) s.hub = false;  // a page opened by anything else ends OPTIONS
    if (s.page == Page::kAchievements) {
      s.ach_tab = 0;
      for (int t = 0; t < State::kAchTabs; ++t) s.ach_row[t] = s.ach_scroll[t] = 0;
      s.ach_stale = true;  // the profile's state as it is now
    }
    rex::ui::SetGameInputBlocked(true);
    g_open = true;
    REXLOG_INFO("[pages] {} opened", s.page == Page::kPlugin ? s.title
                                     : s.page == Page::kAchievements ? std::string("ACHIEVEMENTS")
                                     : s.page == Page::kOptions ? std::string("OPTIONS")
                                     : s.page == Page::kNotice ? std::string("a notice")
                                     : s.page == Page::kControls ? std::string("CONTROLS")
                                     : s.page == Page::kConfig ? "CONFIGURATION (" + std::to_string(s.cfg.size()) + " rows)"
                                                               : std::string("MODS"));
  }
  // Read before the page covers the game's menu: that one stays on screen for as long as it takes.
  if (s.phase == State::Phase::kOpening) ms::Load(immediate_drawer_ ? immediate_drawer_() : nullptr);
  g_covering.store(s.phase == State::Phase::kOpening || s.phase == State::Phase::kOpen);
  {
    // MP-B 0.3.0 (owner, 2026-12-09): "PORT CREDITS:JediSolar1 (Github)" at the top left from the start screen through
    // the front end and on every page of the port (not in a race), above everything and clear of the game's own
    // titles; and, on the Burnout Clips screens, X CHANGE CLIP SERVER beside the game's Back prompt.
    const bool page_up = s.phase != State::Phase::kClosed;
    const bool clips = !page_up && burnout::mp::ClipsScreenUp();
    static uint32_t seen_x = 0;
    if (!clips) seen_x = rex::kernel::xam::FirstControllerXPresses();
    // MP-B 0.3.1 (owner, 2026-12-09: "the port credits are appearing on every menu"): the line is shown from the start
    // screen through the loading of the player file, and no longer once the game's main menu (World Tour, Online ...)
    // has come up; after that only on the four online menus of the port (their pages ask for it, BnxPageView.credits).
    // The rule reads the game's own screen id, not a clock; going back to the start screen shows the line again.
    const uint32_t screen = burnout::menu_patch::CurrentScreen();
    if (screen != s.last_screen) {
      REXLOG_INFO("[pages] the game's screen is {:#x} (was {:#x})", screen, s.last_screen);
      s.last_screen = screen;
      if (screen == burnout::menu_patch::kScreenMainMenu) s.main_menu_reached = true;
      else if (burnout::menu_patch::IsStartFlowScreen(screen)) s.main_menu_reached = false;
      g_player_known = s.main_menu_reached;
    }
    // MP-B 0.3.2 (owner's report on 0.3.1: "a match option opens the old Xbox Live menu; a few seconds later the game
    // returns to the new Online menu"). 0.3.1 gave the port's menu back 2 s after an item was handed to the game unless
    // a message box came later than that item's time, which it had set 0.6 s too late: QUICK MATCH's question box
    // counted as "none", and the menu came back over it (PC run z01_tree). Now the game's own state decides: its
    // message box object says whether a box is up (burnout::menu_patch::PopupUp), and the port's menu is shown only
    // while none is, never on a timer over a box the player is still reading.
    const int64_t now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now().time_since_epoch()).count();
    if (burnout::menu_patch::PopupUp()) s.popup_ms = now_ms;
    // The online main menu (the owner's concept, AVAILABLE GAMES first) opens over the game's own when that comes up.
    if (!page_up && g_request.load() == 0 && screen == burnout::menu_patch::kScreenOnlineMain &&
        now_ms > s.hold_until_ms && now_ms - s.popup_ms > 350 &&
        burnout::mp::OnlineMenuReady() && HasPluginPage("multiplayer") && burnout::mp::SetPageMode(2)) {
      REXLOG_INFO("[pages] the game's online main menu is up: the port's online main menu over it");
      OpenPlugin("multiplayer", "ONLINE", From::kXboxLive);
    }
    const bool credit_page = page_up && s.page == Page::kPlugin && s.view.credits;
    const bool credit_start = !page_up && burnout::menu_patch::FrontEndShown() && !s.main_menu_reached;
    if (credit_page || credit_start || clips) {
      float fsize = 0.0f;
      ImFont* ffont = blur::GameMenuFont(io, &fsize);
      if (!ffont) {
        ffont = ImGui::GetFont();
        fsize = std::max(18.0f, io.DisplaySize.y / 720.0f * 26.0f);
      }
      const float fu = io.DisplaySize.y / 720.0f;
      ImDrawList* fg = ImGui::GetForegroundDrawList();
      static constexpr char kCredit[] = "PORT CREDITS:JediSolar1 (Github)";
      const float cs = 15.0f * fu;
      // Right of the FPS counter's box (renut_engine/Fps.h: at 10,10 in pixels, unscaled; about 60 wide), which is on
      // by default: on the emulator the line was drawn over it (emu_mpb030_h).
      const float cx = std::max(8.0f * fu, 82.0f);
      if (credit_page || credit_start) {
        fg->AddText(ffont, cs, ImVec2(cx + 1.0f, 5.0f * fu), IM_COL32(0, 0, 0, 200), kCredit);
        fg->AddText(ffont, cs, ImVec2(cx, 4.0f * fu), IM_COL32(255, 255, 255, 220), kCredit);
      }
      if (clips) {
        const float ps = fsize * 0.8f;
        const float pw = PromptWidth(ffont, ps, "X", "CHANGE CLIP SERVER");
        Prompt(fg, ffont, ps, ImVec2(io.DisplaySize.x * 0.60f - pw, io.DisplaySize.y * 0.885f), "X",
               "CHANGE CLIP SERVER");
        if (const uint32_t x = rex::kernel::xam::FirstControllerXPresses(); x != seen_x) {
          seen_x = x;
          if (HasPluginPage("multiplayer") && burnout::mp::SetPageMode(1)) {
            REXLOG_INFO("[pages] X on the Burnout Clips screens: the clip server chooser");
            OpenPlugin("multiplayer", "CLIP SERVER", From::kClips);
          }
        }
      }
    }
  }
  if (s.phase == State::Phase::kClosed) {
    if (ms::Loaded() && !burnout::menu_patch::FrontEndShown()) {  // read again if a page is opened from the pause menu
      ms::Release();
      s.ach_stickers.clear();
      REXLOG_INFO("[pages] the menu art is freed for the race");
    }
    return;
  }
#if !REX_PLATFORM_SWITCH
  FeedTestPad(io);
#endif
  if (s.phase == State::Phase::kClosing) {
    if (!AnyDown()) {  // the game gets its pad back once every button is up (the B that closed the page too)
      if (s.hub && s.hub_return && g_request.load() == 0) {  // MP-B 0.3.2: one level up: back to OPTIONS, its row chosen
        s.hub_return = false;
        s.page = Page::kOptions;
        s.phase = State::Phase::kOpening;
        s.row = s.hub_row;
        s.plugin_from_mods = false;
        s.keys_start = ImGui::GetTime();  // (mod_pages_test_keys: this counts as an opening)
        s.test_key = 0;
        ++s.openings;
        REXLOG_INFO("[pages] back to OPTIONS (row {})", s.hub_row);
        return;
      }
      rex::ui::SetGameInputBlocked(false);
      s.phase = State::Phase::kClosed;
      g_closed = int(s.page);
      g_open = false;
      if (s.inject_back) {  // MP-B 0.3.1: the online main menu's Back is the game's own Back on its menu under it
        s.inject_back = false;
        rex::kernel::xam::InjectFirstControllerButtons(0x2000, 6);
        REXLOG_INFO("[pages] the game's own Back (B) pressed for it");
      }
    }
    return;
  }
  // MP-B 0.3.2 (owner's report: "pressing B can close all menus"; base port 524, taken with ports 513-662). The
  // block of the game's pad lapses when the menu that set it has not reported a draw for 500 ms, once any menu has
  // reported one. Only the game menu (CONTROLS, the button-combination menu) reported; from its first opening on,
  // every page here lost the block half a second after it opened, and a press went to the page AND to the game's
  // menu under it (a B closed both; an A on the online main menu chose the game's own item too). The pages report
  // their draws now, and take the block again when the game menu over them gave it up as it closed.
  rex::ui::SetGameInputBlocked(true);
  rex::ui::NoteGameInputBlockDrawn();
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
  g_style = burnout::menu_style::Load(immediate_drawer_ ? immediate_drawer_() : nullptr);
  g_icons = s.icons ? reinterpret_cast<ImTextureID>(s.icons.get()) : ImTextureID{};
  g_test_key = 0;
  {
    // MP-B 0.3.1: "abc|def|..." gives each opening of a page its own keys (the last part for every later one).
    std::string keys = TEST_PAGE(keys);
    for (int part = 1; part < s.openings; ++part) {
      const size_t bar = keys.find('|');
      if (bar == std::string::npos) break;
      keys.erase(0, bar + 1);
    }
    if (const size_t bar = keys.find('|'); bar != std::string::npos) keys.resize(bar);
    if (s.test_key < keys.size() && ImGui::GetTime() - s.keys_start > 0.8 * double(s.test_key + 1)) {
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
  if (s.page == Page::kControls) {  // 2026-12-19: the CONTROLS screens draw everything themselves
    burnout::controls_page::Keys keys;
    const bool active = s.phase == State::Phase::kOpen;
    if (active) {
      keys.up = Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp);
      keys.down = Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown);
      keys.left = Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, false) || Pressed(ImGuiKey_GamepadLStickLeft, ImGuiKey_None, false);
      keys.right = Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow, false) || Pressed(ImGuiKey_GamepadLStickRight, ImGuiKey_None, false);
      const bool swapped = io.ConfigNavSwapGamepadButtons;  // the navigation's accept and back, as the other pages'
      keys.confirm = Pressed(g_test_key || !swapped ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight, ImGuiKey_Enter, false);
      keys.back = Pressed(g_test_key || !swapped ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown, ImGuiKey_Escape, false);
      keys.previous = Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, false);
      keys.next = Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, false);
    }
    if (!burnout::controls_page::Draw(io, dl, immediate_drawer_ ? immediate_drawer_() : nullptr, keys, active)) {
      burnout::controls_page::Close();
      REXLOG_INFO("[pages] CONTROLS closed");
      s.phase = State::Phase::kClosing;
    }
    ImGui::End();
    g_test_key = 0;
    return;
  }
  dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 150));  // the game's picture, dimmed

  // ---- The title: the hazard strip, PAUSED, [JUKEBOX] / [MODS] ----
  const float title_y = 60.0f * u;
  const bool ach_page = s.page == Page::kAchievements;
  const bool styled = (s.page == Page::kPlugin && (s.view.style != BNX_PAGE_STYLE_PLAIN || (g_style && s.view.layout == BNX_PAGE_LAYOUT_PANEL))) ||  // MP-B 0.3.1: its own title
                      s.page == Page::kOptions || s.page == Page::kNotice || (g_style && (s.page == Page::kConfig || s.page == Page::kMods || ach_page));
  if (styled) {
  } else if (s.page == Page::kConfig) {
    // 0.5.2: CONFIGURATION's own heading (the concept's): a yellow band across the top, the name in black.
    const float by0 = 24 * u, by1 = 84 * u;
    dl->AddQuadFilled(ImVec2(150 * u, by0), ImVec2(W - 150 * u, by0 + 6 * u), ImVec2(W - 170 * u, by1),
                      ImVec2(130 * u, by1 - 4 * u), kYellow);
    for (int k = 0; k < 2; ++k) {  // the slashes at both ends
      const float lx = 30 * u + float(k) * 50 * u, rx = W - 130 * u + float(k) * 50 * u;
      dl->AddQuadFilled(ImVec2(lx + 30 * u, by0), ImVec2(lx + 62 * u, by0), ImVec2(lx + 32 * u, by1), ImVec2(lx, by1), kYellow);
      dl->AddQuadFilled(ImVec2(rx + 30 * u, by0), ImVec2(rx + 62 * u, by0), ImVec2(rx + 32 * u, by1), ImVec2(rx, by1), kYellow);
    }
    ItalicText(dl, font, big * 1.15f, ImVec2(170 * u, by0 + (by1 - by0 - big * 1.15f) * 0.5f), kCardInk, "CONFIGURATION");
    const char* where = s.from == From::kPause ? "PAUSED" : s.from == From::kDriverDetails ? "DRIVER DETAILS" : "";
    ItalicText(dl, font, small_sz, ImVec2(W - 190 * u - TextW(font, small_sz, where), by0 + (by1 - by0 - small_sz) * 0.5f),
               kCardInk, where);
  } else {
  Chevrons(dl, ImVec2(0, title_y + 6 * u), ImVec2(190 * u, title_y + 34 * u));
  ItalicText(dl, font, big, ImVec2(205 * u, title_y), kWhite,
             s.from == From::kPause ? "PAUSED" : s.from == From::kDriverDetails ? "DRIVER DETAILS"
             : s.from == From::kXboxLive ? "ONLINE" : s.from == From::kClips ? "BURNOUT CLIPS" : "BURNOUT REVENGE");  // MP-B 0.3.0: "Online", not "Xbox Live"
  ItalicText(dl, font, mid, ImVec2(215 * u, title_y + big + 2 * u), kYellow,
             s.page == Page::kPlugin ? s.title : ach_page ? std::string("[ACHIEVEMENTS]") : std::string("[MODS]"));
  dl->AddLine(ImVec2(205 * u, title_y + big + mid + 10 * u), ImVec2(W * 0.55f, title_y + big + mid + 4 * u),
              kBlack, 5.0f * u);
  }

  // The pad is the page's while it is open, unless the game menu (A+B+X+Y+L+R) is up over it.
  const bool open = s.phase == State::Phase::kOpen && !blur::GameMenuShown();
  const ImGuiKey confirm = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  const ImGuiKey back = io.ConfigNavSwapGamepadButtons ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
  const double now = ImGui::GetTime();
  const float x0 = 170 * u, x1 = W - 170 * u, list_top = title_y + big + mid + 30 * u;
  const float row_h = mid * 1.45f;

  if (s.page == Page::kNotice) {
    // ---- MP-B 0.3.4: a message of the port's own with OK (ShowNotice): A or B closes it ----
    if (open && (Pressed(confirm, ImGuiKey_Enter, false) || Pressed(back, ImGuiKey_Escape, false))) s.phase = State::Phase::kClosing;
#if !REX_PLATFORM_SWITCH
    if (s.test_update && g_style) {
      burnout::updater::PopupView popup;
      popup.phase = burnout::updater::Phase(s.test_update - 1);
      popup.info = {"0.1.1", "0.2.0", "v0.2.0"};
      popup.progress = 0.62f;
      popup.message = "The download was interrupted. Check the internet connection and try again.";
      popup.row = 1;
      burnout::updater::DrawPopupStyled(dl, W, H, popup);
      ImGui::End();
      return;
    }
#endif
    PluginView box;
    box.style = g_style ? BNX_PAGE_STYLE_NOTICE : BNX_PAGE_STYLE_MENU;
    if (g_style) box.subtitle = "[NOTICE]";
    {
      std::lock_guard<std::mutex> lock(g_pages_mutex);
      box.title = g_notice_title;
      box.help = g_notice_text;
    }
    box.row_action = "OK";
    PluginRow ok;
    ok.text = "OK";
    box.rows.push_back(ok);
#if !REX_PLATFORM_SWITCH
    if (const std::string test = TEST_PAGE(open); test.rfind("sample", 0) == 0) box = SampleView(test, &s.row);
#endif
    StyledArgs args{};
    args.dl = dl;
    args.font = font;
    args.size = size;
    args.W = W;
    args.H = H;
    args.u = u;
    args.v = &box;
    args.row = box.rows.size() > 1 ? s.row : 0;
    args.scroll = &s.scroll;
    DrawStyledPage(args);
    ImGui::End();
    return;
  }
  if (s.page == Page::kOptions) {
    // ---- MP-B 0.3.2: OPTIONS, opened from the online settings (GAME OPTIONS) and the online main menu (OPTIONS).
    // The same pages the port's rows open from the game's own Options (Driver Details, a race's pause): the plugins'
    // pages (JUKEBOX), MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS. From the online main menu also the game's own
    // online options and its INFORMATION, each handed to the game's own menu item. B: back to the caller.
    struct Item {
      std::string text, help, plugin;
      int kind;  // 0 plugin page, 1 MODS, 2 CONFIGURATION, 3 ACHIEVEMENTS, 4 CONTROLS, 5 the game's online options, 6 INFORMATION, 7 BACK
    };
    std::vector<Item> items;
    {
      std::lock_guard<std::mutex> lock(g_pages_mutex);
      for (const auto& p : g_pages)
        if (p.plugin != "multiplayer" && p.page.menu_label)
          items.push_back({Upper(p.page.menu_label), "This mod's own page.", p.plugin, 0});
    }
    items.push_back({"MODS", "Turn mods on or off and open their options.", "", 1});
    items.push_back({"CONFIGURATION", "Resolution, frame rate, brightness, FPS counter and more.", "", 2});
    items.push_back({"ACHIEVEMENTS", "The game's achievements and which are unlocked.", "", 3});
    items.push_back({"CONTROLS", "The players' button maps.", "", 4});
    if (s.hub_online) {
      items.push_back({"ONLINE OPTIONS", "The game's own online options screen.", "", 5});
      items.push_back({"INFORMATION", "The game's own online information screen.", "", 6});
    }
    items.push_back({"BACK", "", "", 7});
    const int rows = int(items.size());
    s.row = std::clamp(s.row, 0, rows - 1);
    bool leave = false;
    if (open) {
      if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp)) s.row = (s.row + rows - 1) % rows;
      if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown)) s.row = (s.row + 1) % rows;
      const bool a = Pressed(confirm, ImGuiKey_Enter, false), b = Pressed(back, ImGuiKey_Escape, false);
      const Item& it = items[size_t(s.row)];
      if (b || (a && it.kind == 7)) {
        leave = true;
      } else if (a) {
        s.hub_row = s.row;
        REXLOG_INFO("[pages] OPTIONS: {}", it.text);
        if (it.kind == 4) {
          s.hub_return = true;
          Open(Page::kControls, s.from);
        } else if (it.kind == 5 || it.kind == 6) {
          s.hub = false;
          s.hold_until_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count() + 1500;
          burnout::mp::RequestGameMenu(it.kind == 5 ? 4u : 5u);
          s.phase = State::Phase::kClosing;
        } else {
          s.hub_return = true;
          if (it.kind == 0) OpenPlugin(it.plugin, it.text, s.from);
          else if (it.kind == 3) OpenAchievements(s.from);
          else Open(it.kind == 1 ? Page::kMods : Page::kConfig, s.from);
        }
      }
    }
    if (leave) {  // back to the online page that opened it, on the row it was opened from
      s.hub = false;
      s.hub_return = false;
      REXLOG_INFO("[pages] OPTIONS: back to the online {}", s.hub_mode == 2 ? "main menu" : "settings");
      if (HasPluginPage("multiplayer") && burnout::mp::SetPageMode(s.hub_mode)) OpenPlugin("multiplayer", "ONLINE", s.from);
      else s.phase = State::Phase::kClosing;
    }
    if (s.hub_read != s.openings) {
      s.hub_read = s.openings;
      for (auto& d : s.hub_details) d.clear();
      for (const auto& m : rex::filesystem::ListMods())
        if (s.hub_details[1].size() < 6) s.hub_details[1].push_back({Upper(m.name), m.enabled ? "ON" : "OFF"});
      if (auto* menu = blur::GameMenuDialog::Instance())
        if (auto* all = menu->ConfigBegin())
          for (const char* key : {"language", "frame_cap", "ssasr_brightness", "renut_aa_docked", "banjo_show_fps"})
            for (const auto& st : *all)
              if (st.key == key)
                s.hub_details[2].push_back({ConfigLabel(st.key, Upper(st.label)),
                                            st.value >= 0 && st.value < int(st.choices.size()) ? Upper(st.choices[size_t(st.value)].label) : Upper(st.custom)});
      rex::Runtime* runtime = runtime_ ? runtime_() : nullptr;
      if (runtime && runtime->kernel_state()) {
        auto& manager = runtime->kernel_state()->achievements();
        int count = 0, unlocked = 0, g = 0, earned = 0;
        for (const auto& a : manager.ListAchievements()) {
          const bool has = manager.IsUnlocked(a.id);
          ++count, unlocked += has, g += int(a.gamerscore), earned += has ? int(a.gamerscore) : 0;
        }
        s.hub_details[3] = {{"UNLOCKED", std::to_string(unlocked) + " / " + std::to_string(count)},
                            {"GAMERSCORE", std::to_string(earned) + "G / " + std::to_string(g) + "G"}};
      }
      s.hub_details[4] = {{"XBOX BUTTON LAYOUT", rex::cvar::GetFlagByName("input_xbox_layout") == "true" ? "ON" : "OFF"},
                          {"OPTIONS MENU HOTKEY", rex::cvar::GetFlagByName("input_menu_combo")}};
    }
    PluginView hub;
    hub.style = BNX_PAGE_STYLE_MENU;
    if (g_style) {
      const Item& it = items[size_t(s.row)];
      hub.panel_show = true;
      hub.panel_heading = it.text;
      if (it.kind < 5) hub.details = s.hub_details[it.kind];
    }
    hub.title = "OPTIONS";
    hub.subtitle = s.hub_online ? "[ONLINE]" : "[ONLINE SETTINGS]";
    hub.help = items[size_t(s.row)].help;
    for (int k = 0; k < 3; ++k) hub.badge[k] = s.hub_badge[k];
    for (const Item& it : items) {
      PluginRow r;
      r.text = it.text;
      hub.rows.push_back(r);
    }
    StyledArgs args{};
    args.dl = dl;
    args.font = font;
    args.size = size;
    args.W = W;
    args.H = H;
    args.u = u;
    args.v = &hub;
    args.row = s.row;
    args.scroll = &s.scroll;
    DrawStyledPage(args);
    ImGui::End();
    return;
  }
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
        for (int k = 0; k < 3; ++k) v.badge[k] = text(view.badge[k]);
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
        // 0.5.2: the panel layout; the picture is made into a texture now, while its pixels are valid.
        v.layout = view.layout;
        v.row_action = text(view.row_action);
        v.alt_button = text(view.alt_button);
        v.alt_action = text(view.alt_action);
        v.panel_show = view.panel.show != 0;
        v.panel_heading = text(view.panel.heading);
        v.panel_source = text(view.panel.source);
        for (int k = 0; k < 3; ++k) v.panel_line[k] = text(view.panel.line[k]);
        v.panel_note = text(view.panel.note);
        v.art_key = view.panel.art_key;
        v.art_badge = view.panel.art_badge != 0;
        if (v.art_key) {
          auto it = std::find_if(s.art.begin(), s.art.end(), [&](const ArtTexture& a) { return a.key == v.art_key; });
          const bool fits = view.panel.art_rgba && view.panel.art_width && view.panel.art_height &&
                            view.panel.art_width <= kArtMaxSide && view.panel.art_height <= kArtMaxSide;
          rex::ui::ImmediateDrawer* idraw = immediate_drawer_ ? immediate_drawer_() : nullptr;
          if (it == s.art.end() && fits && idraw) {
            if (s.art.size() >= kArtTextures) {  // give up the oldest one not drawn in the last second
              auto old = std::min_element(s.art.begin(), s.art.end(), [](const ArtTexture& a, const ArtTexture& b) { return a.used < b.used; });
              if (old != s.art.end() && now - old->used > 1.0) s.art.erase(old);
            }
            if (s.art.size() < kArtTextures) {
              ArtTexture a;
              a.key = v.art_key;
              a.used = now;
              a.tex = idraw->CreateTexture(view.panel.art_width, view.panel.art_height,
                                           rex::ui::ImmediateTextureFilter::kLinear, false, view.panel.art_rgba);
              if (a.tex) s.art.push_back(std::move(a));
            }
          }
        }
        v.back_event = view.back_event != 0;  // MP-B 0.1.0
        // MP-B 0.3.1: the online menus' layouts, and what the page asks the host for
        v.style = view.style;
        v.title = text(view.title);
        v.subtitle = text(view.subtitle);
        v.help = text(view.help);
        v.credits = view.credits != 0;
        for (int k = 0; k < 2; ++k) v.panel_extra[k] = text(view.panel_extra[k]);
        uint32_t action = BNX_ACTION_NONE;
        if (!v.action_primed) {
          v.action_primed = true;
          v.action_serial = view.action_serial;
        } else if (view.action_serial != v.action_serial) {
          v.action_serial = view.action_serial;
          action = view.action;
        }
        if (view.select_serial != v.select_serial) {
          v.select_serial = view.select_serial;
          s.row = int(view.select_row);  // (clamped to the rows below)
          s.last_highlight = -1;
        }
        v.list = int(std::min<uint32_t>(view.rows, 4096));
        v.footers = int(std::min<uint32_t>(view.footers, 6));
        v.rows.assign(size_t(v.list + v.footers), {});
        for (int i = 0; i < v.list + v.footers; ++i) {
          BnxPageRow row{};
          page.row(page.user, uint32_t(i), &row);
          v.rows[size_t(i)] = {text(row.text), text(row.tag), text(row.value), row.flags, text(row.sub), text(row.extra)};
        }
        s.view_time = now;
        if (action != BNX_ACTION_NONE) {
          // MP-B 0.3.1: the page hands over to the game (an item of its online main menu, or its Back) or to the
          // port's CONFIGURATION page. The page is told it closed; the game acts once the pad is its own again.
          REXLOG_INFO("[pages] {}: action {:#x}", s.plugin, action);
          page.event(page.user, BNX_PAGE_CLOSED, 0);
          if (action == BNX_ACTION_CONFIGURATION) {
            s.config_return = true;
            Open(Page::kConfig, s.from);
          } else if ((action & ~0xFFu) == BNX_ACTION_OPTIONS) {
            // MP-B 0.3.2: the OPTIONS menu; B there comes back to the page that asked (hub_mode).
            s.hub = true;
            s.hub_online = (action & 1u) != 0;
            for (int k = 0; k < 3; ++k) s.hub_badge[k] = s.hub_online ? s.view.badge[k] : std::string();
            s.hub_mode = s.hub_online ? 2u : 3u;
            s.hub_row = 0;
            s.hub_return = false;
            Open(Page::kOptions, s.from);
          } else {
            s.hold_until_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now().time_since_epoch()).count() +
                              (action == BNX_ACTION_GAME_BACK ? 2500 : 1500);
            if (action == BNX_ACTION_GAME_BACK) s.inject_back = true;
            else if ((action & ~0xFFu) == BNX_ACTION_GAME_MENU) burnout::mp::RequestGameMenu(action & 0xFFu);
            s.phase = State::Phase::kClosing;
          }
          ImGui::End();
          return;
        }
      }
      const PluginView& v = s.view;
      const bool panel_styled = g_style && v.style == BNX_PAGE_STYLE_PLAIN && v.layout == BNX_PAGE_LAYOUT_PANEL;  // the Jukebox
      const int songs = v.list, rows = v.list + v.footers;
      if (rows) s.row = std::clamp(s.row, 0, rows - 1);
      bool close_asked = false;  // MP-B 0.1.0: the plugin closes its own page (page_close)
      {
        std::lock_guard<std::mutex> lock(g_pages_mutex);
        if (!g_close_plugin.empty()) {
          close_asked = g_close_plugin == s.plugin;
          g_close_plugin.clear();
        }
      }
      if (open) {
        const ImGuiKey shortcut = ButtonKey(v.shortcut_button);
        int media = -1;  // 0.5.1: a button of the media area, from any row, once per press
        if (v.player_show)
          for (int k = 0; k < 3 && media < 0; ++k)
            if (const ImGuiKey key = ButtonKey(v.player_button[k]); key != ImGuiKey_None && Pressed(key, ImGuiKey_None, false))
              media = k;
        const ImGuiKey alt = ButtonKey(v.alt_button);
        const bool back_pressed = Pressed(back, ImGuiKey_Escape, false);
        if (back_pressed && v.back_event && !close_asked) {
          page.event(page.user, BNX_PAGE_BACK, uint32_t(s.row));  // MP-B 0.1.0: the page goes up a level itself
          s.view_time = -10.0;
          REXLOG_INFO("[pages] {}: B (to the page)", s.plugin);
        } else if (back_pressed || close_asked) {
          page.event(page.user, BNX_PAGE_CLOSED, 0);
          if (s.plugin_from_mods) {  // 0.5.2: back to MODS, its row chosen again (the buttons up first)
            s.page = Page::kMods;
            s.phase = State::Phase::kOpening;
            s.mods = rex::filesystem::ListMods();
            s.row = std::clamp(s.mods_return_row, 0, std::max(0, int(s.mods.size()) - 1));
            s.plugin_from_mods = false;
            s.message.clear();
            REXLOG_INFO("[pages] {}: back to MODS", s.plugin);
          } else {
            s.phase = State::Phase::kClosing;
          }
        } else if (alt != ImGuiKey_None && (s.row < songs || v.style != BNX_PAGE_STYLE_PLAIN) && Pressed(alt, ImGuiKey_None, false)) {
          page.event(page.user, BNX_PAGE_ALT, uint32_t(s.row));  // 0.5.2: Y on a list row (ON / OFF)
          s.view_time = -10.0;
          REXLOG_INFO("[pages] {}: {} on row {}", s.plugin, v.alt_button, s.row);
        } else if (media >= 0) {
          page.event(page.user, BNX_PAGE_BUTTON, uint32_t(media));
          s.view_time = -10.0;  // read again next frame
          REXLOG_INFO("[pages] {}: media button {} ({})", s.plugin, media, v.player_action[media]);
        } else if (rows) {
          if (v.style != BNX_PAGE_STYLE_PLAIN) {  // MP-B 0.3.1: headings and information lines are passed over
            if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp)) s.row = StyledStep(v, s.row, -1);
            if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown)) s.row = StyledStep(v, s.row, 1);
            if (s.row < rows && !RowChoosable(v.rows[size_t(s.row)])) s.row = StyledStep(v, s.row, 1);
          } else {
          if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow)) s.row = (s.row + rows - 1) % rows;
          if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow)) s.row = (s.row + 1) % rows;
          }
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
        // 0.5.2: the plugin is told which row is chosen (the panel shows that song), at the opening and at each move.
        if (s.page == Page::kPlugin && s.row != s.last_highlight) {
          s.last_highlight = s.row;
          page.event(page.user, BNX_PAGE_HIGHLIGHT, uint32_t(s.row));
          s.view_time = -10.0;
        }
      }
      if (s.page != Page::kPlugin) {  // went back to MODS: drawn from the next frame
        ImGui::End();
        return;
      }
      if (v.style != BNX_PAGE_STYLE_PLAIN || panel_styled) {
        // ---- MP-B 0.3.1: one of the online menus' own layouts, with its own title and buttons ----
        if (!s.plate_tried) {
          s.plate_tried = true;
          const auto* art = burnout::menu_patch::TraxPlate();
          rex::ui::ImmediateDrawer* idraw = immediate_drawer_ ? immediate_drawer_() : nullptr;
          if (art && idraw)
            s.plate = idraw->CreateTexture(art->width, art->height, rex::ui::ImmediateTextureFilter::kLinear, false,
                                           art->rgba.data());
        }
        StyledArgs args{};
        args.dl = dl;
        args.font = font;
        args.size = size;
        args.W = W;
        args.H = H;
        args.u = u;
        args.v = &v;
        args.row = s.row;
        args.scroll = &s.scroll;
        args.plate = s.plate ? reinterpret_cast<ImTextureID>(s.plate.get()) : ImTextureID{};
        if (v.art_key)
          for (auto& art : s.art)
            if (art.key == v.art_key && art.tex) {
              art.used = now;
              args.art = reinterpret_cast<ImTextureID>(art.tex.get());
            }
        args.title = s.from == From::kClips ? "BURNOUT CLIPS" : s.from == From::kPause ? "PAUSED" : "ONLINE";
        if (panel_styled) {
          if (s.from == From::kDriverDetails) args.title = "DRIVER DETAILS";
          args.subtitle = s.title;
          DrawJukeboxStyled(args);
        } else {
          DrawStyledPage(args);
        }
        ImGui::End();
        return;
      }
      if (v.layout == BNX_PAGE_LAYOUT_PANEL) {
        // ---- 0.5.2: the panel layout (concepts 03 and 05): the list framed on the left, the panel on the right, the
        // prompts in a bar under both (drawn with the other pages' prompts below) ----
        if (!s.plate_tried) {
          s.plate_tried = true;
          const auto* art = burnout::menu_patch::TraxPlate();
          rex::ui::ImmediateDrawer* idraw = immediate_drawer_ ? immediate_drawer_() : nullptr;
          if (art && idraw)
            s.plate = idraw->CreateTexture(art->width, art->height, rex::ui::ImmediateTextureFilter::kLinear, false,
                                           art->rgba.data());
          REXLOG_INFO("[pages] the game's EA disc (EA TRAX plate) {}", s.plate ? "in use" : "not available: a drawn disc");
        }
        const ImTextureID plate_tex = s.plate ? reinterpret_cast<ImTextureID>(s.plate.get()) : ImTextureID{};
        // The game's own EA disc (its EA TRAX plate's), else a drawn one.
        const auto ea_disc = [&](ImVec2 a, float d) {
          if (plate_tex) {
            dl->AddImage(plate_tex, a, ImVec2(a.x + d, a.y + d), ImVec2(2 / 256.0f, 13 / 128.0f), ImVec2(104 / 256.0f, 115 / 128.0f));
            return;
          }
          const ImVec2 c(a.x + d * 0.5f, a.y + d * 0.5f);
          dl->AddCircleFilled(c, d * 0.5f, IM_COL32(222, 176, 60, 255));
          dl->AddCircle(c, d * 0.5f, kBlack, 0, std::max(1.5f, d * 0.04f));
          const float es = d * 0.42f, ew = TextW(font, es, "EA");
          ItalicText(dl, font, es, ImVec2(c.x - ew * 0.5f, c.y - es * 0.55f), kCardInk, "EA");
        };
        const auto frame = [&](ImVec2 a, ImVec2 b) {
          dl->AddRectFilled(a, b, IM_COL32(8, 8, 8, 165), 10 * u);
          dl->AddRect(a, b, kYellow, 10 * u, 0, 2.5f * u);
        };
        const float top = 150 * u, bottom = H - 130 * u;
        const float lx0 = 26 * u, lx1 = W * 0.613f, rx0 = W * 0.627f, rx1 = W - 26 * u;
        frame(ImVec2(lx0, top), ImVec2(lx1, bottom));
        frame(ImVec2(rx0, top), ImVec2(rx1, bottom));
        // Left: the headings, the list, the fixed rows, the note.
        const float cx0 = lx0 + 46 * u, cx1 = lx1 - 30 * u;
        const float val_x = cx1 - 105 * u, tag_x = val_x - 150 * u;
        const float head_y = top + 12 * u;
        ItalicText(dl, font, mid, ImVec2(cx0 + 8 * u, head_y), kYellow, v.heading_text);
        ItalicText(dl, font, mid, ImVec2(tag_x, head_y), kYellow, v.heading_tag);
        // MP-B 0.2.1 (console report: names and addresses ran out of the frame): the value column was sized for a
        // song's length. A wider value starts further left so that it ends inside the frame, is made smaller (to 60 %)
        // when it would reach what stands left of it, and is cut only then. A value that fits is drawn as before.
        const auto value_at = [&](const std::string& value, float size, float left_min, float* sz) {
          const float end = cx1 - size * kShear;
          *sz = size;
          float w = TextW(font, size, value);
          if (val_x + w <= end) return val_x;
          if (end - w < left_min) {
            *sz = std::max(size * 0.6f, size * (end - left_min) / w);
            w = TextW(font, *sz, value);
          }
          return std::max(left_min, end - w);
        };
        {
          float hsz = mid;
          const float hx = value_at(v.heading_value, mid, cx0 + 8 * u + TextW(font, mid, v.heading_text) + 20 * u, &hsz);
          ItalicText(dl, font, hsz, ImVec2(hx, head_y + (mid - hsz) * 0.6f), kYellow, v.heading_value, cx1 - hx - hsz * kShear);
        }
        ScratchedRule(dl, cx0, cx1, head_y + mid + 6 * u, 11);
        const float prow = mid * 1.36f;
        const float list_y = head_y + mid + 16 * u;
        const float foot_h = float(v.footers) * prow + (v.note.empty() ? 0.0f : small_sz * 1.5f) + 12 * u;
        const int visible = std::max(3, int((bottom - foot_h - 8 * u - list_y) / prow));
        const int chosen_song = std::min(s.row, songs - 1);
        if (chosen_song >= 0 && s.row < songs) {
          if (chosen_song < s.scroll) s.scroll = chosen_song;
          if (chosen_song >= s.scroll + visible) s.scroll = chosen_song - visible + 1;
        }
        s.scroll = std::clamp(s.scroll, 0, std::max(0, songs - visible));
        if (!songs) ItalicText(dl, font, mid, ImVec2(cx0 + 8 * u, list_y + 6 * u), kGrey, v.empty_text);
        for (int i = s.scroll; i < std::min(songs, s.scroll + visible); ++i) {
          const PluginRow& t = v.rows[size_t(i)];
          const float y = list_y + float(i - s.scroll) * prow;
          const bool chosen = i == s.row;
          if (chosen) {
            BrushStrip(dl, ImVec2(cx0 - 4 * u, y - 3 * u), ImVec2(cx1 + 6 * u, y + prow - 5 * u), IM_COL32(72, 54, 6, 235), uint32_t(i));
            ScratchedRule(dl, cx0 - 4 * u, cx1 + 6 * u, y + prow - 5 * u, uint32_t(i) + 5);
            // The chosen row's double chevron, at the frame's edge.
            for (int k = 0; k < 2; ++k) {
              const float ax = lx0 + 10 * u + float(k) * 11 * u, ay = y + mid * 0.5f;
              dl->AddTriangleFilled(ImVec2(ax, ay - mid * 0.38f), ImVec2(ax + 12 * u, ay), ImVec2(ax, ay + mid * 0.38f), kYellow);
            }
          }
          const bool dim = (t.flags & BNX_ROW_DIM) != 0;
          const ImU32 col = dim ? kGrey : chosen ? kWhite : kYellow;
          float nx = cx0 + 8 * u;
          if (t.flags & BNX_ROW_MARK) {  // the song playing: a small play mark before it
            dl->AddTriangleFilled(ImVec2(nx, y + mid * 0.2f), ImVec2(nx, y + mid * 0.85f), ImVec2(nx + mid * 0.5f, y + mid * 0.52f), kWhite);
            nx += mid * 0.75f;
          }
          // (0.2.1) the value's place first: it may not start left of the tag's end, or of the row's text (at most
          // 55 % of the row is kept for that text).
          const float left_of_value = t.tag.empty()
                                          ? std::min(nx + TextW(font, mid, t.text), cx0 + (cx1 - cx0) * 0.55f) + 14 * u
                                          : tag_x + TextW(font, small_sz, t.tag) + 12 * u;
          float vsz = mid;
          const float vx = value_at(t.value, mid, left_of_value, &vsz);
          ItalicText(dl, font, mid, ImVec2(nx, y), col, t.text, std::min(tag_x, vx) - nx - 16 * u - mid * kShear);
          ItalicText(dl, font, small_sz, ImVec2(tag_x, y + (mid - small_sz) * 0.6f), kGrey, t.tag);
          ItalicText(dl, font, vsz, ImVec2(vx, y + (mid - vsz) * 0.6f), chosen ? kWhite : kYellow, t.value, cx1 - vx - vsz * kShear);
        }
        if (songs > visible) {  // the scroll bar inside the frame's right edge
          const float bar_y0 = list_y, bar_y1 = list_y + float(visible) * prow;
          dl->AddRectFilled(ImVec2(cx1 + 12 * u, bar_y0), ImVec2(cx1 + 18 * u, bar_y1), IM_COL32(0, 0, 0, 160));
          const float t0 = float(s.scroll) / float(songs), t1 = float(s.scroll + visible) / float(songs);
          dl->AddRectFilled(ImVec2(cx1 + 12 * u, bar_y0 + (bar_y1 - bar_y0) * t0),
                            ImVec2(cx1 + 18 * u, bar_y0 + (bar_y1 - bar_y0) * t1), kYellow);
        }
        const float mid_x = (lx0 + lx1) * 0.5f, fx0 = lx0 + (lx1 - lx0) * 0.2f, fx1 = lx1 - (lx1 - lx0) * 0.2f;
        const float fy = bottom - foot_h;
        bool shortcut_drawn = false;
        for (int f = 0; f < v.footers; ++f) {
          const int r = songs + f;
          const PluginRow& t = v.rows[size_t(r)];
          const float y = fy + float(f) * prow;
          const bool chosen = s.row == r;
          if (chosen) BrushStrip(dl, ImVec2(fx0, y - 3 * u), ImVec2(fx1, y + prow - 5 * u), IM_COL32(72, 54, 6, 235), 99u + uint32_t(r));
          ScratchedRule(dl, fx0, fx1, y + prow - 4 * u, 50u + uint32_t(r));
          const float w = TextW(font, mid, t.text);
          ItalicText(dl, font, mid, ImVec2(mid_x - w * 0.5f, y), (t.flags & BNX_ROW_DIM) ? kGrey : chosen ? kWhite : kYellow, t.text);
          if (t.flags & BNX_ROW_SELECTOR) {
            if (!shortcut_drawn && !v.shortcut_button.empty()) {
              shortcut_drawn = true;
              const float ih = mid * 1.25f;
              const float iw = burnout::menu_patch::Buttons() && g_icons ? ih * 1.45f : 0.0f;
              if (!GameIcon(dl, v.shortcut_button.c_str(), ImVec2(mid_x - w * 0.5f - iw - 12 * u, y - mid * 0.15f), ih))
                ItalicText(dl, font, small_sz, ImVec2(mid_x - w * 0.5f - 50 * u, y + (mid - small_sz) * 0.5f), kGrey,
                           v.shortcut_button == "LT" ? "ZL" : v.shortcut_button == "RT" ? "ZR" : v.shortcut_button);
            }
            ItalicText(dl, font, mid, ImVec2(fx0 + 8 * u, y), kYellow, "<");
            ItalicText(dl, font, mid, ImVec2(fx1 - 20 * u, y), kYellow, ">");
          }
        }
        if (!v.note.empty())
          ItalicText(dl, font, small_sz * 0.9f, ImVec2(lx0 + 30 * u, bottom - small_sz * 1.45f - 4 * u), kWhite, v.note,
                     lx1 - lx0 - 60 * u);

        // Right: the heading strip, the picture, the source and three lines, the player, the note.
        if (v.panel_show) {
          const float hy0 = top + 8 * u, hy1 = top + 62 * u;
          dl->AddRectFilled(ImVec2(rx0 + 8 * u, hy0), ImVec2(rx1 - 8 * u, hy1), kYellow, 7 * u);
          for (float hx = rx1 - 190 * u; hx < rx1 - 30 * u; hx += 28 * u)  // the strip's hazard end
            dl->AddQuadFilled(ImVec2(hx + 14 * u, hy0 + 6 * u), ImVec2(hx + 26 * u, hy0 + 6 * u), ImVec2(hx + 12 * u, hy1 - 6 * u),
                              ImVec2(hx, hy1 - 6 * u), kCardInk);
          ItalicText(dl, font, big * 0.9f, ImVec2(rx0 + 28 * u, hy0 + (hy1 - hy0 - big * 0.9f) * 0.5f), kCardInk, v.panel_heading);
          const float cs = std::min(205 * u, (rx1 - rx0) * 0.42f);
          const ImVec2 ca(rx0 + 26 * u, hy1 + 22 * u), cb(ca.x + cs, ca.y + cs);
          ArtTexture* art = nullptr;
          if (v.art_key)
            for (auto& a : s.art)
              if (a.key == v.art_key) art = &a;
          if (art && art->tex) {
            art->used = now;
            dl->AddRectFilled(ImVec2(ca.x - 4 * u, ca.y - 4 * u), ImVec2(cb.x + 4 * u, cb.y + 4 * u), IM_COL32(235, 235, 235, 255), 6 * u);
            dl->AddImage(reinterpret_cast<ImTextureID>(art->tex.get()), ca, cb);
            if (v.art_badge) {  // the small EA badge at the cover's bottom left (the game's own songs only)
              const float bd = cs * 0.27f;
              ea_disc(ImVec2(ca.x + 5 * u, cb.y - bd - 5 * u), bd);
            }
          } else {  // no picture: the standalone EA placeholder (concept 05), not a claim that the song is the game's
            dl->AddRectFilled(ca, cb, IM_COL32(20, 18, 12, 230), 8 * u);
            dl->AddRect(ca, cb, kYellowDim, 8 * u, 0, 2.0f * u);
            const float d = cs * 0.78f;
            ea_disc(ImVec2(ca.x + (cs - d) * 0.5f, ca.y + (cs - d) * 0.5f), d);
          }
          const float tx = cb.x + 30 * u, tw = rx1 - 24 * u - tx;
          dl->AddLine(ImVec2(tx - 14 * u, ca.y + 6 * u), ImVec2(tx - 14 * u, cb.y - 6 * u), IM_COL32(246, 186, 18, 160), 2.0f * u);
          float ty = ca.y + 4 * u;
          if (!v.panel_source.empty()) {
            ItalicText(dl, font, small_sz, ImVec2(tx, ty), kWhite, v.panel_source, tw);
            dl->AddLine(ImVec2(tx, ty + small_sz + 3 * u), ImVec2(tx + TextW(font, small_sz, v.panel_source) + 6 * u, ty + small_sz + 3 * u), kWhite, 1.5f * u);
            ty += small_sz * 1.6f;
          }
          // 0.5.2 (console check): a long name is made smaller to fit, down to 62 %, then goes on to a second line
          // (at a space), and only then is cut; the lines below move down, within the cover's height.
          const float text_bottom = cb.y;
          auto fit = [&](const std::string& line, float size, ImU32 colour, float gap) {
            if (line.empty() || ty >= text_bottom) return;
            const float avail = tw - size * kShear;
            float sz = size;
            const float w = TextW(font, size, line);
            if (w > avail) sz = std::max(size * 0.62f, size * avail / w);
            if (TextW(font, sz, line) <= avail || ty + sz * 2.1f > text_bottom) {
              ItalicText(dl, font, sz, ImVec2(tx, ty), colour, line, avail);
              ty += sz * gap;
              return;
            }
            size_t cut = line.size();  // the last space that leaves a first line that fits
            for (size_t sp = line.find(' '); sp != std::string::npos; sp = line.find(' ', sp + 1))
              if (TextW(font, sz, line.substr(0, sp)) <= avail) cut = sp;
              else break;
            if (cut == line.size()) {  // one long word: cut
              ItalicText(dl, font, sz, ImVec2(tx, ty), colour, line, avail);
              ty += sz * gap;
              return;
            }
            ItalicText(dl, font, sz, ImVec2(tx, ty), colour, line.substr(0, cut), avail);
            ty += sz * 1.02f;
            ItalicText(dl, font, sz, ImVec2(tx, ty), colour, line.substr(cut + 1), avail);
            ty += sz * gap;
          };
          fit(Upper(v.panel_line[0]), mid * 1.3f, kYellow, 1.15f);
          fit(Upper(v.panel_line[1]), mid, kWhite, 1.25f);
          fit(Upper(v.panel_line[2]), mid, kYellow, 1.25f);
          // The player: play / pause mark, the bar when the length is known, the time.
          if (v.player_show) {
            const float py0 = cb.y + 26 * u, bh = 16 * u, mx0 = rx0 + 26 * u, mx1 = rx1 - 24 * u;
            uint32_t elapsed = v.elapsed_ms;
            if (!v.player_paused && v.elapsed_ms > 0) elapsed += uint32_t(std::clamp(now - v.read_time, 0.0, 1.0) * 1000.0);
            if (v.duration_ms) elapsed = std::min(elapsed, v.duration_ms);
            if (v.player_paused) {
              dl->AddRectFilled(ImVec2(mx0, py0 - 3 * u), ImVec2(mx0 + 7 * u, py0 + bh + 3 * u), kYellow);
              dl->AddRectFilled(ImVec2(mx0 + 12 * u, py0 - 3 * u), ImVec2(mx0 + 19 * u, py0 + bh + 3 * u), kYellow);
            } else {
              dl->AddTriangleFilled(ImVec2(mx0, py0 - 4 * u), ImVec2(mx0, py0 + bh + 4 * u), ImVec2(mx0 + 20 * u, py0 + bh * 0.5f), kYellow);
            }
            const std::string time = v.duration_ms ? Clock(elapsed) + " / " + Clock(v.duration_ms) : Clock(elapsed);
            const float time_w = TextW(font, small_sz, v.duration_ms ? "00:00 / 00:00" : "00:00") + 8 * u;
            const float bx0 = mx0 + 36 * u, bx1 = std::max(bx0 + 40 * u, mx1 - time_w - 14 * u);
            if (v.duration_ms) {
              dl->AddRectFilled(ImVec2(bx0, py0), ImVec2(bx1, py0 + bh), IM_COL32(0, 0, 0, 200));
              dl->AddRect(ImVec2(bx0, py0), ImVec2(bx1, py0 + bh), kYellow, 0.0f, 0, 2.0f * u);
              const float t = float(elapsed) / float(v.duration_ms);
              dl->AddRectFilled(ImVec2(bx0 + 3 * u, py0 + 3 * u), ImVec2(bx0 + 3 * u + (bx1 - bx0 - 6 * u) * t, py0 + bh - 3 * u), kYellow);
              ItalicText(dl, font, small_sz, ImVec2(bx1 + 14 * u, py0 + bh * 0.5f - small_sz * 0.55f), kWhite, time);
            } else {
              ItalicText(dl, font, small_sz, ImVec2(bx0, py0 + bh * 0.5f - small_sz * 0.55f), kWhite, time);
            }
            ItalicText(dl, font, small_sz, ImVec2(mx0, py0 + bh + 14 * u), kWhite, v.player_state, mx1 - mx0);
          }
          if (!v.panel_note.empty()) {
            // MP-B 0.1.0 (console run 2): the note goes on to further lines at spaces (six at most) instead of being
            // cut at the panel's edge, so a sentence the player must be able to read whole (the online notice) is;
            // with no player on the panel it starts right under the plate, and is white there.
            const float nsz = small_sz * 0.9f, nw = rx1 - rx0 - 52 * u;
            float ny = v.player_show ? cb.y + 26 * u + 16 * u + 14 * u + small_sz * 1.4f : cb.y + 18 * u;
            std::string rest = v.panel_note;
            for (int line = 0; line < 6 && !rest.empty(); ++line) {
              size_t cut = rest.size();
              if (line < 5 && TextW(font, nsz, rest) > nw - nsz * kShear) {
                size_t best = std::string::npos;
                for (size_t sp = rest.find(' '); sp != std::string::npos; sp = rest.find(' ', sp + 1)) {
                  if (TextW(font, nsz, rest.substr(0, sp)) > nw - nsz * kShear) break;
                  best = sp;
                }
                if (best != std::string::npos) cut = best;
              }
              ItalicText(dl, font, nsz, ImVec2(rx0 + 26 * u, ny), v.player_show ? kGrey : kWhite, rest.substr(0, cut), nw);
              rest = cut < rest.size() ? rest.substr(cut + 1) : std::string();
              ny += nsz * 1.25f;
            }
          }
          // The panel's hazard corner (bottom right), as the concept's.
          for (int k = 0; k < 5; ++k) {
            const float hx = rx1 - 40 * u - float(k) * 30 * u, hy = bottom - 10 * u;
            dl->AddQuadFilled(ImVec2(hx + 30 * u - float(4 - k) * 0 * u, hy - 60 * u + float(k) * 10 * u), ImVec2(hx + 44 * u, hy - 60 * u + float(k) * 10 * u),
                              ImVec2(hx + 14 * u, hy), ImVec2(hx, hy), IM_COL32(246, 186, 18, 120));
          }
        }
      } else {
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
      }  // (0.5.1 layout)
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
      for (auto& tab_rows : s.ach_rows) tab_rows.clear();
      s.ach_count = s.ach_unlocked = s.ach_g = s.ach_g_earned = 0;
      s.ach_loaded = manager != nullptr;
      if (manager) {
        auto list = manager->ListAchievements();
        std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
        std::string unknown;
        for (auto& a : list) {
          State::AchRow r;
          r.unlocked = manager->IsUnlocked(a.id);
#if !REX_PLATFORM_SWITCH
          if (TEST_PAGE(open) == "sample_achievements") r.unlocked = a.id % 3 != 0;  // the look of both states
#endif
          const int cat = burnout::achievements::CategoryOf(a.id);
          if (cat < 0) unknown += " " + std::to_string(a.id);
          ++s.ach_count;  // each achievement once, whatever its tab
          s.ach_g += int(a.gamerscore);
          if (r.unlocked) {
            ++s.ach_unlocked;
            s.ach_g_earned += int(a.gamerscore);
          }
          r.info = std::move(a);
          s.ach_rows[cat < 0 ? int(burnout::achievements::kEvents) : cat].push_back(std::move(r));
        }
        REXLOG_INFO("[pages] achievements: {} ({} G), {} unlocked ({} G); RANKS {}, EVENTS {}, TAKEDOWNS {}, ONLINE {}{}", s.ach_count,
                    s.ach_g, s.ach_unlocked, s.ach_g_earned, s.ach_rows[0].size(), s.ach_rows[1].size(), s.ach_rows[2].size(), s.ach_rows[3].size(),
                    unknown.empty() ? std::string() : "; ids not in the category table, shown under EVENTS:" + unknown);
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
        const int turn = Pressed(ImGuiKey_GamepadR1, ImGuiKey_PageDown, false) ? 1 : Pressed(ImGuiKey_GamepadL1, ImGuiKey_PageUp, false) ? State::kAchTabs - 1 : 0;
        if (turn) {
          s.ach_tab = (s.ach_tab + turn) % State::kAchTabs;
          REXLOG_INFO("[pages] achievements: tab {}", kAchTabNames[s.ach_tab]);
        }
        const int rows = int(s.ach_rows[s.ach_tab].size());
        int& row = s.ach_row[s.ach_tab];
        // No wrap at the ends: holding a direction stops at the first and the last row.
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp) ||
            Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow) || Pressed(ImGuiKey_GamepadLStickLeft))
          --row;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown) ||
            Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow) || Pressed(ImGuiKey_GamepadLStickRight))
          ++row;
        row = std::clamp(row, 0, std::max(0, rows - 1));
      }
    }
    const int tab = s.ach_tab;
    const auto& list = s.ach_rows[tab];
    const int rows = int(list.size());
    int& row = s.ach_row[tab];
    int& scroll = s.ach_scroll[tab];
    int got = 0, got_g = 0;
    for (const auto& r : list)
      if (r.unlocked) ++got, got_g += int(r.info.gamerscore);

    if (g_style) {  // 03: a case folder, a sticker for each achievement
      constexpr ImU32 kPaperInk = IM_COL32(0x17, 0x12, 0x0D, 255), kPaperDim = IM_COL32(0x6B, 0x61, 0x55, 255), kRed = IM_COL32(0xA9, 0x23, 0x18, 255);
      constexpr float kTilt[] = {3, -4, 2, -3, 4, -2};
      const std::vector<ms::Prompt> prompts = {{"Category", {"LB", "RB"}}, {"Scroll", {"DPad"}}, {"Back", {"B"}}};
      PluginView v;
      v.title = "ACHIEVEMENTS";
      v.subtitle = std::string("[") + kAchTabNames[tab] + "]";
      StyledArgs args{};
      args.W = W, args.H = H, args.dl = dl, args.v = &v, args.prompts = &prompts;
      const ms::Page p = BeginStyled(args, 0.35f, 652);
      p.Folder(64, 216, 1150, 412, {std::begin(kAchTabNames), std::end(kAchTabNames)}, tab);
      p.Rank(std::to_string(s.ach_unlocked) + " / " + std::to_string(s.ach_count), std::to_string(s.ach_g_earned) + "G", "OF " + std::to_string(s.ach_g) + "G", PlayerRank());
      bool made = false;  // one a frame: cutting a picture out takes some milliseconds
      const auto sticker = [&](const State::AchRow& r) -> rex::ui::ImmediateTexture* {
        const uint32_t key = r.info.id * 2 + (r.unlocked ? 1 : 0);
        const auto it = s.ach_stickers.find(key);
        if (it != s.ach_stickers.end()) return it->second.get();
        if (made || !runtime || !runtime->kernel_state()) return nullptr;
        made = true;
        const auto block = runtime->kernel_state()->title_xdbf().GetEntry(rex::system::util::XdbfSection::kImage, uint64_t(r.info.image_id));
        int w = 0, h = 0;
        std::vector<uint8_t> rgba;
        if (block) rgba = rex::ui::DecodeImageRGBA(block.buffer, block.size, w, h);
        const bool pale = r.info.image_id == 9 || r.info.image_id == 14 || r.info.image_id == 34;  // a grey symbol on a grey tile
        return (s.ach_stickers[key] = ms::MakeSticker(rgba, w, h, r.unlocked, pale)).get();
      };
      if (!rows) {
        p.Text(!s.ach_loaded ? "THE ACHIEVEMENTS ARE NOT LOADED YET" : "NO ACHIEVEMENTS IN THIS CATEGORY", 640, 400, 22, {.colour = kPaperDim, .align = ms::Align::kCentre, .outline = false});
        ImGui::End();
        return;
      }
      const State::AchRow& c = list[size_t(std::clamp(row, 0, rows - 1))];
      p.Sticker(sticker(c), 240, 356, c.unlocked ? 232.0f : 200.0f, c.unlocked ? -7.0f : 0.0f, c.unlocked);
      p.Text(Upper(c.info.label), 392, 280, 34, {.colour = kPaperInk, .max_w = 510, .outline = false});
      const float gw = p.Text(std::to_string(c.info.gamerscore) + "G", 392, 336, 30, {.colour = c.unlocked ? kRed : kPaperDim, .outline = false});
      if (c.unlocked) p.Stamp("UNLOCKED", 392 + gw + 128, 352, 22, -5, IM_COL32(0xA9, 0x23, 0x18, 224));
      else p.Text("LOCKED", 392 + gw + 30, 340, 22, {.colour = kPaperDim, .outline = false});
      // The name and the text are the game's own words (the name in capitals, as the game's menus).
      const std::string& desc = c.unlocked && !c.info.description.empty() ? c.info.description
                                : !c.info.unachieved_description.empty() ? c.info.unachieved_description : c.info.description;
      const float cap = p.Wrap(desc, 18, 510).size() > 2 ? 14.0f : 18.0f;
      p.Paragraph(desc, 392, 394, cap, 510, {.colour = kPaperInk, .outline = false}, 3);
      p.Text(kAchTabNames[tab], 1006, 284, 17, {.colour = kPaperInk, .align = ms::Align::kCentre, .outline = false});
      p.Text(std::to_string(got) + " / " + std::to_string(rows), 1006, 316, 34, {.colour = kPaperInk, .align = ms::Align::kCentre, .outline = false});
      const float sw = std::min(200.0f, float(rows) * 24 - 5);
      p.Segments(1006 - sw / 2, 368, sw, rows, got, 18);
      p.Text(std::to_string(got_g) + "G EARNED", 1006, 402, 14, {.colour = kPaperDim, .align = ms::Align::kCentre, .outline = false});
      p.Fill(96, 470, 1080, 1.6f, IM_COL32(50, 42, 34, 89));
      const int visible = 6, first = StyledScroll(&scroll, row, rows, visible);
      static ms::Glide slide;  // the row slides, as the game's row of rank badges; another tab starts anew
      static int slide_tab = -1;
      if (slide_tab != tab || s.phase == State::Phase::kOpening) slide = {}, slide_tab = tab;
      const float at = slide.Step(float(first), ImGui::GetTime());
      dl->PushClipRect(ImVec2(p.ox + 88 * p.s, p.oy + 470 * p.s), ImVec2(p.ox + 1186 * p.s, p.oy + 620 * p.s), true);
      for (int i = int(at); i < std::min(rows, int(std::ceil(at)) + visible); ++i) {
        const State::AchRow& r = list[size_t(i)];
        const float x = 186 + (float(i) - at) * 181;
        if (i == row) p.Brush(x, 594, 176, 30, IM_COL32(0xF2, 0xB4, 0x14, 255), 1);
        p.Sticker(sticker(r), x, 532, i == row ? 104.0f : 88.0f, r.unlocked ? kTilt[i % 6] : 0.0f, r.unlocked);
        p.Text(Upper(r.info.label), x, 588, 12.5f, {.colour = r.unlocked || i == row ? kPaperInk : kPaperDim, .align = ms::Align::kCentre, .max_w = 160, .outline = false});
      }
      dl->PopClipRect();
      if (first > 0) p.Chevron(86, 532, 26, true);
      if (first + visible < rows) p.Chevron(1192, 532, 26, false);
      if (tab == burnout::achievements::kOnline)
        p.Text("This port has no online service: these cannot be earned here. Unlocks already in the profile are kept.", 392, 450, 12,
               {.colour = kPaperDim, .max_w = 510, .outline = false});
      ImGui::End();
      return;
    }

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
      const char* const* names = kAchTabNames;
      for (int t = 0; t < State::kAchTabs; ++t) {
        const float tw = TextW(font, mid, names[t]);
        if (t == tab) BrushStrip(dl, ImVec2(tx - 16 * u, list_top - 5 * u), ImVec2(tx + tw + 24 * u, list_top + mid + 9 * u), kYellow, 200u + uint32_t(t));
        ItalicText(dl, font, mid, ImVec2(tx, list_top), t == tab ? kCardInk : kWhite, names[t]);
        tx += tw + 26 * u;
        if (t + 1 < State::kAchTabs) {
          ItalicText(dl, font, mid, ImVec2(tx, list_top), kGrey, "|");
          tx += 26 * u;
        }
      }
      if (GameIcon(dl, r_name, ImVec2(tx, list_top - mid * 0.12f), ih) == 0.0f) ItalicText(dl, font, mid, ImVec2(tx, list_top), kGrey, "R");
      char sub[96];
      std::snprintf(sub, sizeof(sub), "%s   %d / %d", tab == burnout::achievements::kOnline ? "ONLINE MULTIPLAYER & BURNOUT CLIPS" : "SINGLE PLAYER, NO ONLINE SERVICE NEEDED", got, rows);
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
    // The port has no online service: said under the ONLINE list, which stays whole (and keeps what was earned).
    if (tab == burnout::achievements::kOnline)
      ItalicText(dl, font, small_sz * 0.85f, ImVec2(x0, list_bottom + 6 * u), kGrey,
                 "This port has no online service: these cannot be earned here. Unlocks already in the profile are kept.",
                 x1 - x0);  // the whole list's width: the prompts are a line lower
  } else if (s.page == Page::kConfig) {
    // ---- 0.5.2: CONFIGURATION (concept 04): the game menu's Settings rows that apply here, and FPS COUNTER ----
    blur::GameMenuDialog* menu = blur::GameMenuDialog::Instance();
    std::vector<blur::GameMenuDialog::Setting>* all = menu ? menu->ConfigRows() : nullptr;
    const int settings = all ? int(s.cfg.size()) : 0;
    const int rows = settings ? settings + 1 : 0;  // 2026-12-19: the last row resets them all
    if (open && s.cfg_ask) {
      const bool side = Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow) || Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow) ||
                        Pressed(ImGuiKey_GamepadLStickLeft) || Pressed(ImGuiKey_GamepadLStickRight);
      if (Pressed(back, ImGuiKey_Escape, false)) {
        s.cfg_ask = 0;
      } else if (Pressed(confirm, ImGuiKey_Enter, false)) {
        if (s.cfg_ask == 2) {
          int changed = 0;
          for (const size_t at : s.cfg) {
            const auto& st = *menu->ConfigAt(at);
            const ConfigInfo* info = FindConfigInfo(st.key);
            if (const int def = info ? ChoiceOf(st, info->def) : st.default_choice; def >= 0 && def != st.value) {
              menu->ConfigSet(at, def);
              ++changed;
            }
          }
          s.cfg_was_reset = true;
          REXLOG_INFO("[pages] CONFIGURATION: all settings reset to default ({} changed)", changed);
        }
        s.cfg_ask = 0;
      } else if (side) {
        s.cfg_ask = 3 - s.cfg_ask;
      }
    } else if (open) {
      if (Pressed(back, ImGuiKey_Escape, false)) {
        if (menu) menu->ConfigEnd();  // the heavy ones taken, the player's file written (changed keys only)
        s.phase = State::Phase::kClosing;
        if (s.config_return) {  // MP-B 0.3.1: back to the online settings it was opened from
          s.config_return = false;
          if (HasPluginPage("multiplayer") && burnout::mp::SetPageMode(3)) OpenPlugin("multiplayer", "ONLINE", s.from);
        }
      } else if (rows) {
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp)) s.row = (s.row + rows - 1) % rows;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown)) s.row = (s.row + 1) % rows;
        s.row = std::clamp(s.row, 0, rows - 1);
        if (s.row != settings) s.cfg_was_reset = false;
        int step = 0;
        if (Pressed(ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow) || Pressed(confirm, ImGuiKey_Enter, false)) step = 1;
        else if (Pressed(ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow)) step = -1;
        if (s.row == settings) {
          if (Pressed(confirm, ImGuiKey_Enter, false)) s.cfg_ask = 1;
        } else if (step) {
          const size_t at = s.cfg[size_t(s.row)];
          menu->ConfigChange(at, step);
          const auto& st = *menu->ConfigAt(at);
          REXLOG_INFO("[pages] CONFIGURATION: {} = {}", st.key,
                      st.value >= 0 ? st.choices[size_t(st.value)].raw : st.custom);
        }
      }
    }
    if (g_style) {  // 01: the settings at the left, the chosen one at the right
      PluginView v;
      v.title = "CONFIGURATION";
      v.subtitle = "[CHOOSE A SETTING]";
      v.row_action = rows && s.row == settings ? "RESET" : "CHANGE";
      StyledArgs args{};
      args.dl = dl, args.font = font, args.size = size, args.W = W, args.H = H, args.u = u, args.v = &v, args.scroll = &s.cfg_scroll;
      if (s.cfg_ask) {
        v.style = BNX_PAGE_STYLE_NOTICE;
        v.subtitle = "[RESET ALL SETTINGS?]";
        v.help = "Every setting on this page goes back to its default.";
        v.row_action = "SELECT";
        for (const char* t : {"CANCEL", "RESET"}) v.rows.emplace_back().text = t;
        args.row = s.cfg_ask - 1;
        DrawStyledPage(args);
        ImGui::End();
        return;
      }
      const ms::Page p = BeginStyled(args, 0.45f, 645);
      const auto shown = [](const std::string& t) { return t.empty() || !std::isdigit(uint8_t(t[0])) ? Upper(t) : t; };  // "1280x720" stays as it is
      const int visible = 9, first = StyledScroll(&s.cfg_scroll, s.row, rows, visible);
      if (rows) p.Selected(370, 218 + float(s.row - first) * 44, 640, 50);
      else p.Text("THE SETTINGS ARE NOT AVAILABLE", 92, 209, 17, {.colour = ms::kGrey});
      for (int i = first; i < std::min(rows, first + visible); ++i) {
        const float y = 218 + float(i - first) * 44;
        const bool chosen = i == s.row;
        const ImU32 ink = chosen ? ms::kWhite : ms::kOrange;
        if (!chosen) p.Dark(370, y, 600, 40);
        if (i == settings) {
          p.Text("RESET ALL TO DEFAULT", 370, y - 9, 17, {.colour = ink, .align = ms::Align::kCentre});
          continue;
        }
        const auto& st = *menu->ConfigAt(s.cfg[size_t(i)]);
        p.Text(ConfigLabel(st.key, Upper(st.label)), 92, y - 9, 17, {.colour = ink, .max_w = 365});
        const bool pending = st.restart && st.value != st.running;
        std::string value = st.value >= 0 && st.value < int(st.choices.size()) ? st.choices[size_t(st.value)].label : st.custom;
        value = shown(value);
        if (pending) value += " *";
        const float vw = p.Text(value, 566, y - 9, 17, {.colour = chosen ? ms::kWhite : pending ? ms::kYellow : ms::kCream, .align = ms::Align::kCentre, .max_w = 170});
        if (chosen) {
          const float d = std::max(60.0f, vw * 0.5f + 20);
          p.Chevron(566 - d, y, 21, true);
          p.Chevron(566 + d, y, 21, false);
        }
      }
      ScrollBar(p, 700, 196, 396, first, visible, rows);
      if (rows && s.row == settings) {
        Details(p, 950, 176, 592, "RESET ALL TO DEFAULT", "Puts every setting on this page back to its default. Your controls, saves and mods stay as they are.", {}, {},
                s.cfg_was_reset ? "DONE: ALL SETTINGS ARE DEFAULT" : "");
      } else if (rows) {
        const auto& st = *menu->ConfigAt(s.cfg[size_t(s.row)]);
        const ConfigInfo* info = FindConfigInfo(st.key);
        std::vector<DetailRow> best;
        const auto add = [&](const char* name, const char* raw, ms::Art wheel) {
          if (const int at = raw[0] ? ChoiceOf(st, raw) : -1; at >= 0) best.push_back({name, shown(st.choices[size_t(at)].label), wheel});
        };
        if (info) {
          add(st.key == "renut_lsfg_mode" ? "SMOOTHEST" : "BEST LOOKING", info->best, ms::kWheelGold);
          add("DEFAULT", info->def, ms::kWheelSilver);
          add("FASTEST", info->fastest, ms::kWheelBronze);
        } else if (st.default_choice >= 0 && st.default_choice < int(st.choices.size())) {
          best.push_back({"DEFAULT", shown(st.choices[size_t(st.default_choice)].label), ms::kWheelSilver});
        }
        std::string note = info ? info->speed : "";
        if (st.restart) note += std::string(note.empty() ? "" : " ") + (st.value != st.running ? "Changed: takes effect at the next start." : "Takes effect at the next start.");
        // (the simple words are English; a menu in another language keeps its own description)
        Details(p, 950, 176, 592, ConfigLabel(st.key, Upper(st.label)), info && blur::GameMenuIsEnglish() ? std::string(info->what) : st.help, best, {}, note);
      }
      ImGui::End();
      return;
    }
    const float top = 112 * u, bottom = H - 96 * u;
    const float lx0 = 48 * u, lx1 = W * 0.655f, rx0 = W * 0.672f, rx1 = W - 48 * u;
    dl->AddRectFilled(ImVec2(lx0, top), ImVec2(lx1, bottom), IM_COL32(8, 8, 8, 170), 10 * u);
    dl->AddRect(ImVec2(lx0, top), ImVec2(lx1, bottom), IM_COL32(200, 200, 200, 120), 10 * u, 0, 2.0f * u);
    dl->AddRectFilled(ImVec2(rx0, top), ImVec2(rx1, bottom), IM_COL32(8, 8, 8, 185), 10 * u);
    dl->AddRect(ImVec2(rx0, top), ImVec2(rx1, bottom), kYellow, 10 * u, 0, 2.5f * u);
    if (!rows)
      ItalicText(dl, font, mid, ImVec2(lx0 + 30 * u, top + 20 * u), kGrey, "THE SETTINGS ARE NOT AVAILABLE");
    const float crow = std::min(mid * 1.62f, (bottom - top - 24 * u) / float(std::max(1, std::min(rows, 12))));
    const int visible = std::max(1, int((bottom - top - 24 * u) / crow));
    if (s.row < s.cfg_scroll) s.cfg_scroll = s.row;
    if (s.row >= s.cfg_scroll + visible) s.cfg_scroll = s.row - visible + 1;
    s.cfg_scroll = std::clamp(s.cfg_scroll, 0, std::max(0, rows - visible));
    const float val_c = lx0 + (lx1 - lx0) * 0.78f;  // the values' centre
    bool restart_rows = false;
    for (int i = s.cfg_scroll; i < std::min(rows, s.cfg_scroll + visible); ++i) {
      const float y = top + 12 * u + float(i - s.cfg_scroll) * crow;
      const bool chosen = i == s.row;
      if (chosen)
        dl->AddQuadFilled(ImVec2(lx0 + 10 * u, y + 2 * u), ImVec2(lx1 - 2 * u, y), ImVec2(lx1 - 14 * u, y + crow - 4 * u),
                          ImVec2(lx0 + 6 * u, y + crow - 2 * u), kYellow);
      else
        dl->AddLine(ImVec2(lx0 + 20 * u, y + crow - 2 * u), ImVec2(lx1 - 20 * u, y + crow - 2 * u), IM_COL32(246, 186, 18, 90), 1.0f * u);
      const ImU32 col = chosen ? kCardInk : kWhite;
      const float ty = y + (crow - mid) * 0.45f;
      if (i == settings) {
        ItalicText(dl, font, mid, ImVec2(lx0 + 34 * u, ty), chosen ? kCardInk : kYellow, "RESET ALL TO DEFAULT");
        continue;
      }
      const auto& st = *menu->ConfigAt(s.cfg[size_t(i)]);
      ItalicText(dl, font, mid, ImVec2(lx0 + 34 * u, ty), col, ConfigLabel(st.key, Upper(st.label)), val_c - lx0 - 160 * u);
      std::string value = st.value >= 0 && st.value < int(st.choices.size()) ? Upper(st.choices[size_t(st.value)].label)
                                                                           : Upper(st.custom);
      const bool pending = st.restart && st.value != st.running;
      restart_rows |= st.restart;
      if (pending) value += " *";
      const float vw = TextW(font, mid, value);
      ItalicText(dl, font, mid, ImVec2(val_c - vw * 0.5f, ty), chosen ? kCardInk : pending ? kYellow : kWhite, value);
      ItalicText(dl, font, mid, ImVec2(val_c - 130 * u, ty), chosen ? kCardInk : kYellow, "<");
      ItalicText(dl, font, mid, ImVec2(val_c + 116 * u, ty), chosen ? kCardInk : kYellow, ">");
    }
    if (rows > visible) {
      const float b0 = top + 12 * u, b1 = top + 12 * u + float(visible) * crow;
      dl->AddRectFilled(ImVec2(lx1 - 10 * u, b0), ImVec2(lx1 - 5 * u, b1), IM_COL32(0, 0, 0, 160));
      const float t0 = float(s.cfg_scroll) / float(rows), t1 = float(s.cfg_scroll + visible) / float(rows);
      dl->AddRectFilled(ImVec2(lx1 - 10 * u, b0 + (b1 - b0) * t0), ImVec2(lx1 - 5 * u, b0 + (b1 - b0) * t1), kYellow);
    }
    // The chosen row: its description, what it does to the speed, the best choices and the default. Laid out first; text
    // that would be taller than the panel is made smaller, never drawn past it.
    if (rows) {
      const bool reset = s.row == settings;
      const auto* st = reset ? nullptr : menu->ConfigAt(s.cfg[size_t(s.row)]);
      const ConfigInfo* info = st ? FindConfigInfo(st->key) : nullptr;
      const float hx = rx0 + 26 * u, room = rx1 - 22 * u - hx;
      auto label_of = [&](const char* raw) {
        const int at = raw && raw[0] ? ChoiceOf(*st, raw) : -1;
        return at >= 0 ? Upper(st->choices[size_t(at)].label) : std::string();
      };
      auto layout = [&](float ts, bool draw) {
        float hy = top + 20 * u;
        auto text = [&](const std::string& t, float size_, ImU32 col, bool italic, size_t max) {
          for (const auto& line : WrapLines(font, size_, t, room - 6 * u, max)) {
            if (draw && italic) ItalicText(dl, font, size_, ImVec2(hx, hy), col, line);
            else if (draw) dl->AddText(font, size_, ImVec2(hx, hy), col, line.c_str());
            hy += size_ * 1.28f;
          }
        };
        text(reset ? std::string("RESET ALL TO DEFAULT") : std::string(ConfigLabel(st->key, Upper(st->label))), ts * 1.45f, kWhite, true, 3);  // three lines: the Switch's font is wide
        if (draw)
          dl->AddQuadFilled(ImVec2(hx, hy + 2 * u), ImVec2(hx + room, hy), ImVec2(hx + room - 2 * u, hy + 4 * u), ImVec2(hx, hy + 6 * u), kYellow);
        hy += 18 * u;
        if (reset) {
          text("Puts every setting on this page back to its default. Your controls, saves and mods stay as they are.", ts, kWhite, false, 8);
          if (s.cfg_was_reset) {
            hy += ts * 0.7f;
            text("DONE: ALL SETTINGS ARE DEFAULT", ts, kYellow, true, 2);
          }
          return hy;
        }
        // (the simple words are English; a menu in another language keeps its own description)
        const bool english = blur::GameMenuIsEnglish();
        text(info && english ? std::string(info->what) : st->help, ts, kWhite, false, 12);
        if (info) {
          hy += ts * 0.6f;
          text("PERFORMANCE", ts * 0.92f, kYellow, true, 1);
          text(info->speed, ts, kWhite, false, 5);
          const std::pair<const char*, std::string> lines[] = {{"FASTEST", label_of(info->fastest)},
                                                               {st->key == "renut_lsfg_mode" ? "SMOOTHEST" : "BEST LOOKING", label_of(info->best)},
                                                               {"DEFAULT", label_of(info->def)}};
          hy += ts * 0.6f;
          for (const auto& [name, value] : lines) {
            if (value.empty()) continue;
            if (draw) {
              dl->AddLine(ImVec2(hx, hy - ts * 0.18f), ImVec2(hx + room, hy - ts * 0.18f), IM_COL32(246, 186, 18, 70), 1.0f * u);
              ItalicText(dl, font, ts, ImVec2(hx, hy), kYellow, name);
              ItalicText(dl, font, ts, ImVec2(hx + room - TextW(font, ts, value) - 6 * u, hy), kWhite, value);
            }
            hy += ts * 1.5f;
          }
        }
        if (st->restart) {
          hy += ts * 0.3f;
          text(st->value != st->running ? "CHANGED: TAKES EFFECT AT THE NEXT START" : "TAKES EFFECT AT THE NEXT START", ts * 0.92f, kYellow, true, 2);
        }
        return hy;
      };
      float ts = small_sz * 1.22f;
      while (ts > small_sz * 0.6f && layout(ts, false) > bottom - 10 * u) ts *= 0.96f;
      dl->PushClipRect(ImVec2(rx0, top), ImVec2(rx1, bottom), true);
      layout(ts, true);
      dl->PopClipRect();
    }
    if (s.cfg_ask) {  // the question, on Cancel
      dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 150));
      const float qx0 = W * 0.5f - 300 * u, qx1 = W * 0.5f + 300 * u, qy0 = H * 0.5f - 105 * u, qy1 = H * 0.5f + 105 * u;
      dl->AddRectFilled(ImVec2(qx0, qy0), ImVec2(qx1, qy1), IM_COL32(14, 14, 14, 250), 8 * u);
      dl->AddRect(ImVec2(qx0, qy0), ImVec2(qx1, qy1), kYellow, 8 * u, 0, 2.5f * u);
      ItalicText(dl, font, big * 0.9f, ImVec2(qx0 + 30 * u, qy0 + 22 * u), kWhite, "RESET ALL SETTINGS?", 540 * u);
      float qy = qy0 + 70 * u;
      for (const auto& line : WrapLines(font, small_sz, "Every setting on this page goes back to its default.", 535 * u, 2)) {
        dl->AddText(font, small_sz, ImVec2(qx0 + 30 * u, qy), kWhite, line.c_str());
        qy += small_sz * 1.3f;
      }
      for (int k = 1; k <= 2; ++k) {
        const bool on = s.cfg_ask == k;
        const float bx = k == 1 ? qx0 + 30 * u : qx1 - 250 * u, by = qy1 - 64 * u;
        dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + 220 * u, by + 40 * u), on ? kYellow : IM_COL32(45, 45, 45, 255), 4 * u);
        const char* t = k == 1 ? "CANCEL" : "RESET";
        ItalicText(dl, font, mid, ImVec2(bx + 110 * u - TextW(font, mid, t) * 0.5f, by + 20 * u - mid * 0.55f), on ? kCardInk : kWhite, t);
      }
    }
    // The footer: the restart rule, then B (the prompts below).
    if (restart_rows) {
      const float fy = bottom + 22 * u;
      dl->AddQuadFilled(ImVec2(lx0 + 12 * u, fy), ImVec2(lx0 + 32 * u, fy), ImVec2(lx0 + 20 * u, fy + small_sz), ImVec2(lx0, fy + small_sz), kYellow);
      ItalicText(dl, font, small_sz, ImVec2(lx0 + 44 * u, fy), kWhite,
                 "Language and 4-core mode require a game restart to take effect.", W * 0.62f);
    }
  } else {
    // ---- MODS (0.5.2, concept 02): the list on the left, the chosen mod's state and description on the right ----
    const int rows = int(s.mods.size());
    auto rules = [&]() {
      std::vector<rex::filesystem::ModRule> r;
      for (const auto& m : s.mods) r.push_back({m.id, m.name, m.needs, m.enabled});
      return r;
    };
    // Whether the mod has a page of options now (a plugin that runs and registered one).
    const auto has_page = [&](const std::string& id) {
      std::lock_guard<std::mutex> lock(g_pages_mutex);
      for (const auto& p : g_pages)
        if (p.plugin == id) return true;
      return false;
    };
    if (open) {
      const ImGuiKey y_key = ImGuiKey_GamepadFaceUp;  // the Xbox Y, as the game's own Y (Pressed maps the Switch's)
      if (Pressed(back, ImGuiKey_Escape, false)) {
        s.phase = State::Phase::kClosing;
      } else if (rows) {
        const int was = s.row;
        if (Pressed(ImGuiKey_GamepadDpadUp, ImGuiKey_UpArrow) || Pressed(ImGuiKey_GamepadLStickUp)) s.row = (s.row + rows - 1) % rows;
        if (Pressed(ImGuiKey_GamepadDpadDown, ImGuiKey_DownArrow) || Pressed(ImGuiKey_GamepadLStickDown)) s.row = (s.row + 1) % rows;
        s.row = std::clamp(s.row, 0, rows - 1);
        if (s.row != was) s.message.clear();  // 0.5.2: a message is about the mod it was given for
        auto& m = s.mods[size_t(s.row)];
        if (Pressed(y_key, ImGuiKey_Space, false)) {  // Y: on or off for the next start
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
        } else if (Pressed(confirm, ImGuiKey_Enter, false)) {  // A: the mod's options (never switches it on)
          if (has_page(m.id)) {
            REXLOG_INFO("[pages] MODS: {} options", m.id);
            s.mods_return_row = s.row;
            s.plugin_from_mods = true;
            s.page = Page::kPlugin;
            s.plugin = m.id;
            s.title = "[" + Upper(m.name) + "]";
            {
              std::lock_guard<std::mutex> lock(g_pages_mutex);
              for (const auto& p : g_pages)
                if (p.plugin == m.id && p.page.title) s.title = p.page.title;
            }
            s.view = {};
            s.view_time = -10.0;
            s.announce_open = true;
            s.last_highlight = -1;
            s.row = 0;
            s.scroll = 0;
            s.phase = State::Phase::kOpening;  // the A up before the page takes presses
            ImGui::End();
            return;
          }
          s.message = m.plugin && !m.running
                          ? (m.enabled ? "Not loaded at this start: its options are there after a restart."
                                       : "Switched off: press Y to enable it, then restart the game to use its options.")
                          : "This mod has no options.";
          if (m.plugin && !m.problem.empty()) s.message = "Not loaded at this start: " + m.problem;
          s.message_time = now;
        }
      }
    }
    if (g_style) {  // 02: gold loaded now, silver on at the next start, bronze off
      PluginView v;
      v.title = "MODS";
      v.subtitle = "[CHOOSE A MOD]";
      if (rows) v.alt_button = "Y", v.alt_action = "ENABLE / DISABLE", v.row_action = "MOD OPTIONS";
      StyledArgs args{};
      args.W = W, args.H = H, args.dl = dl, args.v = &v;
      static const std::vector<ms::Prompt> kOnlyBack = {{"Back", {"B"}}};
      if (!rows) args.prompts = &kOnlyBack;
      const ms::Page p = BeginStyled(args, 0.6f, 652);
      const int visible = 5, first = StyledScroll(&s.scroll, s.row, rows, visible);
      if (!rows) {
        p.Text("NO MODS INSTALLED", 92, 252, 20, {.colour = ms::kGrey});
        p.Paragraph("Put mod folders in " + rex::path_to_utf8(rex::filesystem::ModsRoot()), 92, 296, 16, 560, {.colour = ms::kCream});
        ImGui::End();
        return;
      }
      p.Selected(370, 262 + float(s.row - first) * 68, 640, 62);
      int changes = 0;
      const rex::filesystem::ModInfo* changed = nullptr;
      for (int i = 0; i < rows; ++i) {
        const auto& m = s.mods[size_t(i)];
        // a mod that is on but could not be loaded does not wait for a restart
        if (m.enabled != m.running && (m.problem.empty() || !m.enabled)) {
          ++changes;
          if (!changed || i == s.row) changed = &m;
        }
        if (i < first || i >= first + visible) continue;
        const float y = 262 + float(i - first) * 68;
        const bool chosen = i == s.row;
        if (!chosen) p.Dark(370, y, 600, 56);
        p.Wheel(m.running ? ms::kWheelGold : m.enabled ? ms::kWheelSilver : ms::kWheelBronze, 92, y - 20, 40);
        const float cap = chosen ? 19.0f : 17.0f;
        const float w = p.Text(Upper(m.name), 148, y - cap / 2, cap, {.colour = chosen ? ms::kWhite : ms::kOrange, .slant = chosen ? 0.12f : 0.0f, .max_w = 320});
        p.Text(m.version, 162 + w, y + cap / 2 - 13, 13, {.colour = chosen ? ms::kYellow : ms::kCream, .max_w = 80});
        p.Text(m.running ? "ON" : "OFF", 592, y - 10, 20, {.colour = chosen ? ms::kWhite : m.running ? ms::kCream : ms::kGrey, .align = ms::Align::kCentre});
      }
      ScrollBar(p, 700, 230, 330, first, visible, rows);
      const float my = 262 + float(std::min(rows, visible)) * 68 - 8;
      const ms::TextStyle centred{.colour = ms::kCream, .align = ms::Align::kCentre, .max_w = 600};
      if (!s.message.empty() && now - s.message_time < 6.0) {
        p.Paragraph(s.message, 370, my, 15, 580, centred, 3);
      } else if (changes) {
        p.Text("RESTART TO APPLY " + std::to_string(changes) + (changes == 1 ? " CHANGE" : " CHANGES"), 370, my, 17, {.colour = ms::kYellow, .align = ms::Align::kCentre});
        p.Text(Upper(changed->name) + (changed->enabled ? ": OFF, THEN ENABLED" : ": ON, THEN DISABLED"), 370, my + 28, 14, centred);
      }
      const auto& m = s.mods[size_t(std::clamp(s.row, 0, rows - 1))];
      Details(p, 950, 192, 604, Upper(m.name), m.description.empty() ? "No description." : m.description,
              {{"NOW", m.running ? "LOADED" : "NOT LOADED", ms::kWheelGold, m.running},
               {"NEXT BOOT", m.enabled ? "ENABLED" : "DISABLED", ms::kWheelSilver, m.enabled},
               {"MOD IS DISABLED", "", ms::kWheelBronze, !m.running && !m.enabled}},
              {}, m.problem.empty() ? "" : "Not loaded at this start: " + m.problem, {}, {}, m.version);
      ImGui::End();
      return;
    }
    const float lx0 = 90 * u, lx1 = W * 0.665f, rx0 = W * 0.69f, rx1 = W - 50 * u;
    const float mrow = mid * 1.7f;
    ItalicText(dl, font, mid, ImVec2(lx0 + 20 * u, list_top), kYellow, "MOD");
    const float list_y = list_top + mid + 14 * u;
    if (!rows) {
      ItalicText(dl, font, mid, ImVec2(lx0 + 20 * u, list_y + 6 * u), kGrey, "NO MODS INSTALLED");
      ItalicText(dl, font, small_sz, ImVec2(lx0 + 20 * u, list_y + mid + 16 * u), kWhite,
                 "Put mod folders in " + rex::path_to_utf8(rex::filesystem::ModsRoot()), lx1 - lx0 - 40 * u);
    }
    const int visible = std::max(1, int((H - 150 * u - list_y) / mrow));
    if (s.row < s.scroll) s.scroll = s.row;
    if (s.row >= s.scroll + visible) s.scroll = s.row - visible + 1;
    s.scroll = std::clamp(s.scroll, 0, std::max(0, rows - visible));
    bool pending = false;
    for (const auto& m : s.mods) pending |= m.enabled != m.running;
    for (int i = s.scroll; i < std::min(rows, s.scroll + visible); ++i) {
      const auto& m = s.mods[size_t(i)];
      const float y = list_y + float(i - s.scroll) * mrow;
      const bool chosen = i == s.row;
      if (chosen) {
        dl->AddRectFilled(ImVec2(lx0, y), ImVec2(lx1, y + mrow - 8 * u), IM_COL32(70, 52, 6, 220));
        dl->AddRect(ImVec2(lx0, y), ImVec2(lx1, y + mrow - 8 * u), kYellow, 0.0f, 0, 3.0f * u);
        dl->AddTriangleFilled(ImVec2(lx0 + 16 * u, y + mrow * 0.22f), ImVec2(lx0 + 16 * u, y + mrow * 0.68f),
                              ImVec2(lx0 + 34 * u, y + mrow * 0.45f), kYellow);
      }
      std::string name = Upper(m.name) + (m.version.empty() ? "" : "  " + m.version);
      ItalicText(dl, font, mid * 1.1f, ImVec2(lx0 + 50 * u, y + (mrow - 8 * u - mid * 1.1f) * 0.5f),
                 chosen ? kWhite : m.running ? kYellow : kGrey, name, lx1 - lx0 - 80 * u);
    }
    if (!s.message.empty() && now - s.message_time < 6.0)
      ItalicText(dl, font, small_sz, ImVec2(lx0 + 20 * u, list_y + float(std::min(rows, visible)) * mrow + 10 * u), kYellow,
                 s.message, lx1 - lx0 - 40 * u);
    // The panel: STATUS (now / next boot) and DESCRIPTION of the chosen mod.
    if (rows) {
      const auto& m = s.mods[size_t(std::clamp(s.row, 0, rows - 1))];
      const float py0 = list_top - 10 * u, py1 = H - 150 * u;
      dl->AddRectFilled(ImVec2(rx0, py0), ImVec2(rx1, py1), IM_COL32(12, 12, 12, 200), 6 * u);
      dl->AddLine(ImVec2(rx0, py0 - 10 * u), ImVec2(rx0, py1 + 20 * u), kYellow, 2.5f * u);
      const float hx = rx0 + 26 * u, hw = rx1 - hx - 20 * u;
      float hy = py0 + 14 * u;
      const auto heading = [&](const char* text) {
        ItalicText(dl, font, mid, ImVec2(hx, hy), kYellow, text);
        const float tw = TextW(font, mid, text) + 18 * u;
        dl->AddLine(ImVec2(hx + tw, hy + mid * 0.75f), ImVec2(rx1 - 18 * u, hy + mid * 0.75f), kYellow, 2.0f * u);
        hy += mid * 1.5f;
      };
      heading("STATUS");
      const std::string now_state = m.running ? "LOADED" : !m.problem.empty() ? "NOT LOADED" : "OFF";
      const float lw = std::max(TextW(font, small_sz, "NOW:"), TextW(font, small_sz, "NEXT BOOT:")) + 16 * u;
      ItalicText(dl, font, small_sz, ImVec2(hx, hy + (mid - small_sz) * 0.5f), kYellow, "NOW:");
      ItalicText(dl, font, mid, ImVec2(hx + lw, hy), m.running ? kWhite : kGrey, now_state);
      hy += mid * 1.35f;
      ItalicText(dl, font, small_sz, ImVec2(hx, hy + (mid - small_sz) * 0.5f), kYellow, "NEXT BOOT:");
      ItalicText(dl, font, mid, ImVec2(hx + lw, hy), kWhite, m.enabled ? "ENABLED" : "DISABLED");
      hy += mid * 1.4f;
      const bool this_pending = m.enabled != m.running;
      ItalicText(dl, font, small_sz * 0.9f, ImVec2(hx, hy), this_pending || pending ? kYellow : kWhite,
                 this_pending ? "Restart required: the change applies at the next start." : "Changes apply next boot.", hw);
      hy += small_sz * 1.6f;
      dl->AddLine(ImVec2(hx, hy), ImVec2(rx1 - 18 * u, hy), IM_COL32(200, 200, 200, 90), 1.0f * u);
      hy += 14 * u;
      heading("DESCRIPTION");
      std::string desc = m.description.empty() ? "No description." : m.description;
      if (!m.problem.empty()) desc = "Not loaded at this start: " + m.problem + "  " + desc;
      const float ds = small_sz;
      const size_t max_lines = size_t(std::max(1.0f, (py1 - hy - 10 * u) / (ds * 1.3f)));
      for (const auto& line : WrapLines(font, ds, desc, hw - ds * kShear, max_lines)) {
        ItalicText(dl, font, ds, ImVec2(hx, hy), kWhite, line, hw - ds * kShear);
        hy += ds * 1.3f;
      }
    }
  }

  // ---- The prompts (bottom right, as the game's): measured off screen, then drawn right-aligned ----
  const float py = H - 70 * u;
  struct P {
    const char* button;
    const char* action;
    bool dim = false;
  };
  std::vector<P> prompts;
  const bool panel_page = s.page == Page::kPlugin && s.view.layout == BNX_PAGE_LAYOUT_PANEL;
  if (s.page == Page::kAchievements) {
    prompts.push_back({IconName({"LB", "L1", "L"}), ""});
    prompts.push_back({IconName({"RB", "R1", "R"}), "CATEGORY"});
    if (const auto* atlas = burnout::menu_patch::Buttons(); atlas && g_icons)
      for (const char* n : {"DPad", "DPAD", "Dpad", "DPadUD", "UpDown"})
        if (atlas->icons.count(n)) {
          prompts.push_back({n, "SCROLL"});
          break;
        }
  } else if (s.page == Page::kMods) {
    prompts.push_back({"A", "MOD OPTIONS"});
    prompts.push_back({"Y", "ENABLE / DISABLE"});
  } else if (s.page == Page::kConfig) {
    prompts.push_back({"A", s.cfg_ask ? "SELECT" : !s.cfg.empty() && s.row == int(s.cfg.size()) ? "RESET" : "CHANGE"});
  } else if (panel_page) {
    prompts.push_back({"A", s.view.row_action.empty() ? "CHANGE" : s.view.row_action.c_str()});
    if (s.view.player_show)
      for (int k = 0; k < 3; ++k)
        if (!s.view.player_button[k].empty())
          prompts.push_back({s.view.player_button[k].c_str(), s.view.player_action[k].c_str(), s.view.player_dim[k]});
    if (!s.view.alt_button.empty()) prompts.push_back({s.view.alt_button.c_str(), s.view.alt_action.c_str()});
  } else {
    prompts.push_back({"A", "CHANGE"});
  }
  if (s.page == Page::kPlugin && !panel_page && !s.view.shortcut_button.empty() && !s.view.shortcut_action.empty())
    prompts.push_back({s.view.shortcut_button.c_str(), s.view.shortcut_action.c_str()});
  prompts.push_back({"B", "BACK"});
  float total = 0.0f;
  const float psz = panel_page ? small_sz * 1.05f : mid;
  for (const P& p : prompts) total += PromptWidth(font, psz, p.button, p.action);
  if (panel_page) {
    // 0.5.2: the bar under both frames (concept 03), the prompts centred in it.
    const float by0 = H - 112 * u, by1 = H - 44 * u, bx0 = 26 * u, bx1 = W - 26 * u;
    dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx1, by1), IM_COL32(8, 8, 8, 175), 10 * u);
    dl->AddRect(ImVec2(bx0, by0), ImVec2(bx1, by1), kYellow, 10 * u, 0, 2.5f * u);
    for (int k = 0; k < 2; ++k) {
      const float ex = k ? bx1 - 70 * u : bx0 + 14 * u;
      dl->AddQuadFilled(ImVec2(ex + 22 * u, by0 + 10 * u), ImVec2(ex + 40 * u, by0 + 10 * u), ImVec2(ex + 18 * u, by1 - 10 * u),
                        ImVec2(ex, by1 - 10 * u), kYellow);
    }
    float px = std::max(bx0 + 70 * u, (W - total) * 0.5f);
    const float pyy = (by0 + by1) * 0.5f - psz * 0.55f;
    for (const P& p : prompts) px += Prompt(dl, font, psz, ImVec2(px, pyy), p.button, p.action, p.dim ? kGrey : kWhite);
  } else {
    float px = std::max(20 * u, W - 60 * u - total);
    for (const P& p : prompts) px += Prompt(dl, font, mid, ImVec2(px, py), p.button, p.action, p.dim ? kGrey : kWhite);
  }
  ImGui::End();
}

}  // namespace burnout::mod_pages
