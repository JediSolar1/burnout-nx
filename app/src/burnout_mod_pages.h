// burnout-nx (2026-11-30, release 0.4.0): the JUKEBOX and MODS pages, drawn by the port over the game's paused screen
// in the game's colours (burnout_mod_pages.cpp). Opened from the game's own Pause > Options menu (its JUKEBOX and
// MODS rows, burnout_menu_patch.cpp) or, as a fallback, from the game menu's Settings tab.
#pragma once

#include <memory>

#include <rex/ui/imgui_dialog.h>

namespace burnout::mod_pages {

enum class Page { kNone = 0, kJukebox = 1, kMods = 2 };

// Any thread: opens a page at the next frame (the game's input is held for the page while it is open).
void Open(Page page);
// Whether a page is open (or closing): the game's menu waits for it.
bool IsOpen();
// The page that was closed last and not yet taken (the menu hook gives the focus back to its row).
Page TakeClosed();

class ModPagesDialog : public rex::ui::ImGuiDialog {
 public:
  explicit ModPagesDialog(rex::ui::ImGuiDrawer* drawer);
  ~ModPagesDialog() override;
  bool WantsFrame() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  struct State;
  std::unique_ptr<State> s_;
};

}  // namespace burnout::mod_pages
