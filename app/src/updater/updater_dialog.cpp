// burnout-nx (the in-game updater): the UPDATE AVAILABLE popup (updater.h). Drawn with ImGui's draw lists in the
// game menu's font, like the port's other pages (burnout_mod_pages.cpp): an angular gunmetal panel, an orange band
// with the heading, hazard stripes, the two versions and the four button prompts in the controllers' colours.
//
// When it shows: only at the game's main menu, with no game message box up, none of the port's pages or the game menu
// open, no shader preparation running and the pad not held by any other menu, and only after that has been so for a
// second (never over a loading screen). It is laid out in 720ths of the height (handheld and docked alike).
//
// The pad. ImGui gets the Switch buttons as switch_imgui_input.h maps them: A as GamepadFaceRight, B as
// GamepadFaceDown, X as GamepadFaceUp and Y as F24 (Y is kept from ImGui's navigation; it is read through the SDK's HID
// path that way). They are read here by those keys, so the letters on the popup are the letters on the Joy-Con
// whatever input_xbox_layout says. On the PC (the preview only) the pad is read by position, Xbox letters.
// The game's input is held from the popup's first frame; the buttons count only once every button has been released
// (a held A from the menu does not install anything), and the game gets the pad back only once the closing button
// is released too.
#include "updater.h"
#include "updater_popup.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include <imgui.h>

#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>

#include "burnout_menu_patch.h"
#include "burnout_mod_pages.h"
#include "game_menu.h"
#if defined(__SWITCH__) && BANJO_RENUT_RENDERER
#include "renut_engine/gpu/banjo_renut_deko3d.h"
#endif

namespace burnout::updater {
namespace {

enum class Key { kA, kB, kX, kY };
ImGuiKey KeyFor(Key k) {
#if defined(__SWITCH__)
  switch (k) {  // switch_imgui_input.h's table: the Switch letters
    case Key::kA: return ImGuiKey_GamepadFaceRight;
    case Key::kB: return ImGuiKey_GamepadFaceDown;
    case Key::kX: return ImGuiKey_GamepadFaceUp;
    case Key::kY: return ImGuiKey_F24;
  }
#else
  switch (k) {  // SDL by position: the Xbox letters
    case Key::kA: return ImGuiKey_GamepadFaceDown;
    case Key::kB: return ImGuiKey_GamepadFaceRight;
    case Key::kX: return ImGuiKey_GamepadFaceLeft;
    case Key::kY: return ImGuiKey_GamepadFaceUp;
  }
#endif
  return ImGuiKey_None;
}
bool Pressed(Key k) { return ImGui::IsKeyPressed(KeyFor(k), false); }
bool AnyDown() {
  for (ImGuiKey k : {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,
                     ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown,
                     ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadStart, ImGuiKey_GamepadBack,
                     ImGuiKey_GamepadL1, ImGuiKey_GamepadR1, ImGuiKey_GamepadL2, ImGuiKey_GamepadR2, ImGuiKey_F24,
                     ImGuiKey_Enter, ImGuiKey_Escape})
    if (ImGui::IsKeyDown(k)) return true;
  return false;
}

// Nothing else is on screen that the popup would cover or fight for the pad.
bool QuietMainMenu() {
#if defined(__SWITCH__) && BANJO_RENUT_RENDERER
  if (banjo::renut_gpu::deko3d::ShaderPrep().active.load(std::memory_order_relaxed)) return false;
#endif
  return burnout::menu_patch::FrontEndShown() &&
         burnout::menu_patch::CurrentScreen() == burnout::menu_patch::kScreenMainMenu &&
         !burnout::menu_patch::PopupUp() && !burnout::mod_pages::IsOpen() && !blur::GameMenuShown() &&
         !rex::ui::GameInputBlocked();
}

class UpdaterDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit UpdaterDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

  bool WantsFrame() const override {
    if (ui_ != Ui::kHidden) return true;
    return CurrentPhase() == Phase::kOffer && QuietMainMenu();  // cheap reads only
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const Phase phase = CurrentPhase();
    if (ui_ == Ui::kHidden) {
      if (phase != Phase::kOffer || !QuietMainMenu()) {
        quiet_since_ = -1.0;
        return;
      }
      const double now = ImGui::GetTime();
      if (quiet_since_ < 0.0) quiet_since_ = now;
      if (now - quiet_since_ < 1.0) return;  // the main menu settled for a second
      if (!GetOffer(&info_)) return;
      ui_ = Ui::kArming;
      shown_at_ = now;
      REXLOG_INFO("[updater] popup shown: {} -> {}{}", info_.current, info_.available, info_.preview ? " (preview)" : "");
    }
    if (ui_ == Ui::kClosing) {
      if (!AnyDown()) {  // the closing button is up: the game gets its pad back
        rex::ui::SetGameInputBlocked(false);
        ui_ = Ui::kHidden;
        REXLOG_INFO("[updater] popup closed");
      }
      return;
    }
    rex::ui::SetGameInputBlocked(true);
    rex::ui::NoteGameInputBlockDrawn();
    if (ui_ == Ui::kArming && !AnyDown()) ui_ = Ui::kOpen;  // every button released since the popup came up
    if (ui_ == Ui::kOpen) {
      if (phase == Phase::kOffer) {
        if (Pressed(Key::kA)) Install(false);
        else if (Pressed(Key::kY)) Install(true);
        else if (Pressed(Key::kB)) NotNow();
        else if (Pressed(Key::kX)) SkipThisVersion();
      } else if (phase == Phase::kFailed || phase == Phase::kPreviewDone) {
        if (Pressed(Key::kB) || Pressed(Key::kA)) Dismiss();
      }
    }
    const Phase now_phase = CurrentPhase();
    if (now_phase == Phase::kClosed) {
      ui_ = Ui::kClosing;
      return;
    }
    float menu_size = 0.0f;
    ImFont* font = blur::GameMenuFont(io, &menu_size);
    if (!font) font = ImGui::GetFont();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##burnout_updater", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    PopupView view;
    view.phase = now_phase;
    view.info = info_;
    view.progress = Progress();
    if (now_phase == Phase::kFailed || now_phase == Phase::kPreviewDone) view.message = Message();
    view.seconds_shown = float(ImGui::GetTime() - shown_at_);
    DrawPopup(ImGui::GetWindowDrawList(), font, io.DisplaySize.x, io.DisplaySize.y, view);
    ImGui::End();
    if (now_phase == Phase::kRestart) {
      if (restart_frames_++ >= 2) RestartNow();  // "RESTARTING" seen for a frame or two; on the UI thread
    }
  }

 private:
  enum class Ui { kHidden, kArming, kOpen, kClosing };

  Ui ui_ = Ui::kHidden;
  OfferInfo info_;
  double quiet_since_ = -1.0, shown_at_ = 0.0;
  int restart_frames_ = 0;
};

}  // namespace

void RegisterDialog(rex::ui::ImGuiDrawer* drawer) { drawer->AddDialog(new UpdaterDialog(drawer)); }

}  // namespace burnout::updater
