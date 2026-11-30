// burnout-nx (2026-11-30, releases 0.4.0 and 0.4.1): the JUKEBOX and MODS pages, drawn by the port over the game's
// paused screen in the game's colours (burnout_mod_pages.cpp). Opened from the game's own Pause > Options menu (its
// JUKEBOX and MODS rows, burnout_menu_patch.cpp).
#pragma once

#include <functional>
#include <memory>

#include <rex/ui/imgui_dialog.h>

namespace rex::ui {
class ImmediateDrawer;
}  // namespace rex::ui

namespace burnout::mod_pages {

enum class Page { kNone = 0, kJukebox = 1, kMods = 2 };

// Any thread: opens a page at the next frame (the game's input is held for the page while it is open).
void Open(Page page);
// Whether a page is open (or closing): the game's menu waits for it.
bool IsOpen();
// Whether a page is drawn now: the game's menus are not drawn under it (burnout_menu_patch.cpp's draw hook).
bool Covering();
// The page that was closed last and not yet taken.
Page TakeClosed();

class ModPagesDialog : public rex::ui::ImGuiDialog {
 public:
  // The immediate drawer is asked for when first needed (the game's button icons become a texture then).
  ModPagesDialog(rex::ui::ImGuiDrawer* drawer, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer);
  ~ModPagesDialog() override;
  bool WantsFrame() const override;

 protected:
  void OnDraw(ImGuiIO& io) override;

 private:
  struct State;
  std::unique_ptr<State> s_;
  std::function<rex::ui::ImmediateDrawer*()> immediate_drawer_;
};

}  // namespace burnout::mod_pages
