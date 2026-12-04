// burnout-nx (2026-11-30, releases 0.4.0 and 0.4.1): the MODS page and the plugins' pages, drawn by the port over the
// game's paused screen in the game's colours (burnout_mod_pages.cpp). Opened from the game's own Pause > Options menu
// (burnout_menu_patch.cpp).
// 0.5.0: the JUKEBOX page is no longer built in. A plugin describes its page (BnxPage, plugins/include/bnx_plugin.h:
// a list, fixed rows under it, a note, a "now playing" plate) and this file draws it and hands it the pad's presses.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include <bnx_plugin.h>

#include <rex/ui/imgui_dialog.h>

namespace rex {
class Runtime;
}  // namespace rex
namespace rex::ui {
class ImmediateDrawer;
}  // namespace rex::ui

namespace burnout::mod_pages {

// Where a page was opened from: the line over its title (PAUSED, DRIVER DETAILS).
enum class From { kPause = 0, kDriverDetails = 1, kOverlay = 2 };
// 0.5.2: kConfig, the CONFIGURATION page (the game menu's Settings rows that apply to this game, and FPS COUNTER).
enum class Page { kNone = 0, kPlugin = 1, kMods = 2, kAchievements = 3, kConfig = 4 };

// Any thread: opens the MODS page at the next frame (the game's input is held for the page while it is open).
void Open(Page page, From from = From::kPause);
// Any thread: opens the page of the plugin with this id. When the plugin is not running, the page says why.
void OpenPlugin(const std::string& plugin_id, const std::string& menu_label, From from = From::kPause);
// The plugin host: a plugin's page (one per plugin; `page` and what it points to stay valid for the run).
// Any thread: opens the ACHIEVEMENTS page (0.5.0: the game's own achievements on two tabs, REGULAR and ONLINE ONLY,
// in the manner of the game's Driver Details screens; the list, the unlock state and the icons are the SDK's
// achievement manager's, as the overlay's green list used until 0.4.2).
void OpenAchievements(From from);
bool RegisterPluginPage(const std::string& plugin_id, const BnxPage* page);
// The plugin host: the plugin's start failed after it registered its page.
void DropPluginPages(const std::string& plugin_id);
// Whether a page is open (or closing): the game's menu waits for it.
bool IsOpen();
// Whether a page is drawn now: the game's menus are not drawn under it (burnout_menu_patch.cpp's draw hook).
bool Covering();
// The page that was closed last and not yet taken.
Page TakeClosed();

class ModPagesDialog : public rex::ui::ImGuiDialog {
 public:
  // The immediate drawer is asked for when first needed (the game's button icons become a texture then).
  // The runtime is asked for at each opening of the ACHIEVEMENTS page (it does not exist yet when the dialog is made).
  ModPagesDialog(rex::ui::ImGuiDrawer* drawer, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer,
                 std::function<rex::Runtime*()> runtime = {});
  ~ModPagesDialog() override;
  bool WantsFrame() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  struct State;
  std::unique_ptr<State> s_;
  std::function<rex::ui::ImmediateDrawer*()> immediate_drawer_;
  std::function<rex::Runtime*()> runtime_;
};

}  // namespace burnout::mod_pages
