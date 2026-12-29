// blur-nx (2026-11-18, the user: "make an imgui overlay opened up with the button combination of A+B+X+Y+L+R and
// closed with the start button the game doesn't accept input when the overlay is up ... make it look nice with green
// and black colours. any settings that can't be changed during the game running is marked with a *"): the game menu.
//
// Tabs (port 1865, game_menu_pages.h): Graphics, Controls, a game's own rows, System and Achievements, each with a list on top
// that says which of its pages is shown. Controls has a page a player (the Switch buttons that press each Xbox 360 button,
// input_p1_* ... input_p4_*), one for the sticks and one for rumble and the Joy-Cons. Achievements: the game's own list, names,
// gamerscores and images, read from its default.xex at run time: nothing of the game's is in the NRO.
//
// - Opened by A+B+X+Y+L+R held together (switch_input_driver.cpp sends F8, this dialog's bind; F8 on the PC too).
//   The six buttons still held are ignored until they are released.
// - Closed by + (Start; Escape or F8 on the PC). The game sees untouched controllers from the opening until every
//   button is released after the close (rex::ui::GameInputBlocked), so the + that closes it does not pause the game.
// - Up / Down choose, Left / Right (or the confirm button) change, L / R change tabs; the touch screen works too. On the
//   list's own row Left / Right turn the page, and the confirm button opens the list.
// - Settings the running game can take apply at once; the others (marked *) are written for the next start. The
//   player's file (blur.toml, or the test builds' renut.toml) is written when the menu closes, key by key: the rest of
//   the file is kept as it is.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <rex/ui/imgui_dialog.h>

#include "game_menu_apply_rule.h"  // port 1980
#include "game_menu_pages.h"  // port 1865

struct ImFont;
struct ImFontAtlas;
struct ImGuiIO;

namespace rex {
class Runtime;
namespace input {
class InputSystem;
}  // namespace input
namespace system {
class AchievementManager;
}  // namespace system
namespace ui {
class AchievementIconCache;
class ImmediateDrawer;
}  // namespace ui
}  // namespace rex

namespace blur {

// The menu's fonts (the console's own shared font at two sizes, on the Switch); from the app's OnConfigureFonts.
void AddGameMenuFonts(ImFontAtlas* atlas);
// burnout-nx (2026-11-30): the menu's font and its size for this display (the mod pages draw with it).
ImFont* GameMenuFont(const ImGuiIO& io, float* size);
// burnout-nx (2026-12-19): the CONTROLS screens' font (Roboto), the baked size nearest to `px` pixels.
ImFont* ControlsFont(float px);
// burnout-nx (2026-12-19): keys written to the player's file as the menu writes its own (a value as the file has it:
// true, "L, R"; empty: the key's line is taken out). False when the file could not be written.
struct ConfigKey {
  std::string key, toml;
};
bool WriteConfigKeys(const std::vector<ConfigKey>& keys);

// burnout-nx (2026-11-30, 0.4.1): the game's own menus open this one on a tab (their EXTERNAL SETTINGS and
// ACHIEVEMENTS rows). Any thread; it opens at the next frame, or changes tab when already open. Opened this way, B
// closes it too (back to the game's menu, its row still chosen) and the game's menus are not drawn under it.
// 0.5.2: kControls opens it on the P1 tab with L / R going round P1 to P4 only (Pause > Options > CONTROLS).
enum class GameMenuPage { kSettings, kAchievements, kControls };
void RequestGameMenu(GameMenuPage page);
// Whether the menu, opened from a game menu's row, covers the game's menus now (the menus' draw hook asks).
bool GameMenuCoveringGame();
// Whether the menu is open (or opening, or waiting for its buttons' release): the pad is its own then.
bool GameMenuShown();

class GameMenuDialog : public rex::ui::ImGuiDialog {
 public:
  // The runtime and the immediate drawer are asked for when drawn: the dialogs are made before the runtime (the
  // console's first test showed "not loaded" for the achievements: the runtime given then was null).
  GameMenuDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                 std::function<rex::Runtime*()> runtime, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer);
  ~GameMenuDialog() override;

  // The F8 bind (the UI thread): opens the menu, or closes it when open.
  void Toggle();
  bool WantsFrame() const override;

  // burnout-nx 0.5.2: the CONFIGURATION page (burnout_mod_pages.cpp) shows and changes the Settings tab's rows through
  // these, on the UI thread, while this menu is closed. Begin loads the values as an opening of the menu does; Change
  // is the menu's own Left / Right; End takes the heavy settings and writes the player's file, as a close does.
  struct Setting;
  std::vector<Setting>* ConfigBegin();
  std::vector<Setting>* ConfigRows();  // as they are (each frame)
  // 2026-12-29: a row by its number, for the page: the Settings rows, then the Sticks tab's (its reset row aside). Null past the end.
  Setting* ConfigAt(size_t row);
  void ConfigChange(size_t row, int step);
  void ConfigSet(size_t row, int choice);  // 2026-12-19: one choice by its number (the page's reset)
  void ConfigEnd();
  static GameMenuDialog* Instance();
  const std::filesystem::path& config_path() const { return config_path_; }  // the player's file (WriteConfigKeys)

  // One choice of a setting: its text, its value as the key takes it (SetFlagByName) and as the file writes it.
  struct Choice {
    std::string label, raw, toml;
  };
  struct Setting {
    std::string label, key, help;
    bool restart = false;          // * (read at start): written for the next start, not applied
    bool always_in_file = true;    // one of the player's file's keys; else written only when not the default
    bool apply_on_close = false;   // live, but taken when the menu closes
    bool heavy = false;            // port 1980: live, a heavy change (the render targets): at once, but of presses close together the last (HeavyChoices)
    std::vector<Choice> choices;
    int value = 0;                 // the choice shown (-1: a value of the file's that is none of them, `custom`)
    int running = 0;               // the choice the game runs with (a * setting's value at start)
    int default_choice = 0;
    std::string custom;            // the raw value when value is -1
    bool dirty = false;
    bool no_wrap = false;          // port 1247: Left at the first choice and Right at the last stay there (a long row of numbers)
    int page = -1;                 // port 1865: its page (game_menu_pages.h's MenuPage); -1: by its key. A game's hook may name one
  };

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  enum class State { kClosed, kOpening, kOpen, kClosing };

  void Open();
  void BeginClose();
  void LoadValues();
  void Change(Setting& s, int step);
  void Apply(Setting& s);
  void Save();
  bool AnyButtonDown() const;
  int UiLanguage() const;  // the player's language's row in game_menu_text.h
  void Relabel();          // the rows' texts again in the menu's language
  rex::system::AchievementManager* Achievements() const;
  rex::input::InputSystem* Input() const;  // port 1570: the game's controllers (null before the runtime)
  // Port 1865: the page shown, and its rows.
  int Page() const { return page_[tab_]; }
  bool PageShown(int page) const;      // it has rows (the achievements' three: always)
  std::vector<int> PagesOf(int tab) const;
  bool TabShown(int tab) const { return !PagesOf(tab).empty(); }
  void SettlePage();                   // the tab's first page with rows, when the one it had has none
  int FirstRow() const;                // port 2078: -1, the list's own row; 0 where the tab has one page (no list)
  void TurnPage(int step);             // the tab's next page that is shown, round its end
  void ShowRow(const Setting& s);      // its tab, its page and itself
  std::vector<Setting*> Rows();        // the page's rows (none for the achievements)
  int RowCount();
  Setting* Chosen();                   // the row chosen, or null (the list's own row, the achievements)

  void DrawTabs(float width);
  void DrawPageBar(float width);       // the list's own row
  void DrawPageList();                 // the list, open, over the page's rows
  void DrawSettingsRows(const std::vector<Setting*>& rows, bool controls);
  void DrawAchievements();
  void DrawFooter(float height);
  float FooterHeight(float width) const;
  float FooterKeysHeight() const;  // the footer with the buttons' line alone (the Achievements tab)

  std::filesystem::path config_path_;
  std::function<rex::Runtime*()> runtime_;
  std::function<rex::ui::ImmediateDrawer*()> immediate_drawer_;
  std::unique_ptr<rex::ui::AchievementIconCache> icons_;

  State state_ = State::kClosed;
  int tab_ = kTabGraphics;
  int page_[kMenuTabs] = {kPageResolution, kPagePlayer1, kPageGame, kPageSystem, kPageAll};  // each tab's page
  int row_[kMenuPages];  // each page's row chosen; -1: the list's own row (from the constructor; FirstRow)
  bool list_open_ = false;
  int list_row_ = 0;  // the page chosen in the open list (its place among the tab's)
  bool scroll_to_row_ = false;
  std::vector<Setting> settings_;
  std::vector<Setting> sticks_;  // port 1247: each stick's response
  std::vector<Setting> controls_[4];
  bool loaded_ = false;
  float row_height_ = 0.0f;
  bool from_game_ = false;   // opened by a game menu's row (RequestGameMenu): B closes it as well
  bool controls_only_ = false;  // 0.5.2: opened by CONTROLS: the P1 to P4 tabs only
  double opened_at_ = 0.0;   // ImGui time of that opening (game_menu_test_close)
  HeavyChoices heavy_;             // port 1980
  uint32_t draws_since_open_ = 0;  // port 436: the frames drawn since Open (the log's first and 120th)
};

// banjo-nx (2026-11-19, the user: "the menu ... to have all the current items in the toml exposed to the user from
// 1.0.2"; a handoff for the base): a game's own rows on the Settings tab. The hook gets the rows as the base makes them
// (each time they are made: the menu's language may have changed), the menu's language row (game_menu_text.h:
// 0 English ... 11 Chinese (Traditional)) and the player's file's name, and may change, add, remove or reorder rows.
// Set once, before the menu is first drawn (the app's OnCreateDialogs). None set: the base's rows.
using GameMenuRowsHook = void (*)(std::vector<GameMenuDialog::Setting>& settings, int language_row,
                                  const std::string& file);
void SetGameMenuRows(GameMenuRowsHook hook);
// The menu's own text (game_menu_text.h's MenuText ids: On, Off, System ...) in the menu's language.
const char* GameMenuText(int id);
bool GameMenuIsEnglish();  // the menu's own language is English
// The Settings tab's rows as the menu makes them in a language row (game hook included), for a check without the UI.
std::vector<GameMenuDialog::Setting> GameMenuSettingsRows(int language_row, const std::string& file);
// The value the menu shows for a row's key now (as the row's choices' raw values are written).
std::string GameMenuCurrentRaw(const GameMenuDialog::Setting& s);

}  // namespace blur
