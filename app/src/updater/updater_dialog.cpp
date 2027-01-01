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
#include <atomic>
#include <cmath>
#include <cstdio>
#include <string>

#include <imgui.h>

#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>

#include "burnout_controls_page.h"
#include "burnout_menu_patch.h"
#include "burnout_menu_style.h"
#include "burnout_mod_pages.h"
#include "game_menu.h"
#include "renut_engine/gpu/overlay/sdk_context_scope.h"
#if defined(__SWITCH__) && BANJO_RENUT_RENDERER
#include "renut_engine/gpu/banjo_renut_deko3d.h"
#endif

namespace burnout::updater {
namespace {

std::atomic<bool> g_covering{false};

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
  UpdaterDialog(rex::ui::ImGuiDrawer* drawer, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer)
      : ImGuiDialog(drawer), immediate_drawer_(std::move(immediate_drawer)) {}

  bool WantsFrame() const override {
    if (ui_ != Ui::kHidden) return true;
    return CurrentPhase() == Phase::kOffer && QuietMainMenu();  // cheap reads only
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    const SdkContextScope context;  // the PC build shows the popup too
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
      g_covering = true;
      shown_at_ = now;
      row_ = 0;
      burnout::controls_page::LoadArt(immediate_drawer_ ? immediate_drawer_() : nullptr);  // the prompts' symbols
      styled_ = burnout::menu_style::Load(immediate_drawer_ ? immediate_drawer_() : nullptr);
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
        if (styled_) {  // the choices are lines: A takes the chosen one, B is NOT NOW
          if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickUp) || ImGui::IsKeyPressed(ImGuiKey_UpArrow)) row_ = (row_ + 3) % 4;
          if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown) || ImGui::IsKeyPressed(ImGuiKey_GamepadLStickDown) || ImGui::IsKeyPressed(ImGuiKey_DownArrow)) row_ = (row_ + 1) % 4;
          if (Pressed(Key::kB)) NotNow();
          else if (Pressed(Key::kA)) row_ == 0 ? Install(false) : row_ == 1 ? Install(true) : row_ == 2 ? NotNow() : SkipThisVersion();
        } else if (Pressed(Key::kA)) Install(false);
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
      g_covering = false;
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
    view.row = row_;
    if (styled_) DrawPopupStyled(ImGui::GetWindowDrawList(), io.DisplaySize.x, io.DisplaySize.y, view);
    else DrawPopup(ImGui::GetWindowDrawList(), font, io.DisplaySize.x, io.DisplaySize.y, view);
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
  int restart_frames_ = 0, row_ = 0;
  bool styled_ = false;
  std::function<rex::ui::ImmediateDrawer*()> immediate_drawer_;
};

}  // namespace

bool Covering() { return g_covering.load(std::memory_order_relaxed); }

void RegisterDialog(rex::ui::ImGuiDrawer* drawer, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer) {
  drawer->AddDialog(new UpdaterDialog(drawer, std::move(immediate_drawer)));
}

void DrawPopupStyled(ImDrawList* dl, float W, float H, const PopupView& v) {
  namespace ms = burnout::menu_style;
  const Phase phase = v.phase;
  const bool offer = phase == Phase::kOffer, busy = phase == Phase::kDownloading || phase == Phase::kRestart, failed = phase == Phase::kFailed;
  ms::Page p(dl, ImVec2(W, H));
  p.Backdrop(0.38f);
  p.Title("BURNOUT REVENGE", failed ? "UPDATE FAILED" : phase == Phase::kDownloading ? "UPDATING" : phase == Phase::kRestart ? "RESTARTING" : "UPDATE AVAILABLE");
  const ms::Page::Tilted board{270, 186, 740, offer ? 218.0f : 288.0f, -1.6f};
  p.Board(board.x, board.y, board.w, board.h, board.degrees);
  const ms::TextStyle centred{.align = ms::Align::kCentre, .max_w = 660};
  const auto coloured = [&](ImU32 c) { ms::TextStyle o = centred; o.colour = c; return o; };
  p.BoardText(board, offer ? "A newer build of the port is ready to install." : phase == Phase::kDownloading ? "Downloading and checking the update..."
                     : phase == Phase::kRestart ? "Installed. Starting the new version..." : failed ? "The update was not installed." : "This was only a preview.", 370, 28, 19, centred);
  p.BoardLine(board, 66, 640);
  const auto version = [&](ms::Art wheel, const char* name, const std::string& number, float x, ImU32 ink) {
    const ImVec2 at = board.At(x + 36, 124);
    p.Wheel(wheel, at.x - 36, at.y - 36, 72);
    p.BoardText(board, name, x + 88, 92, 16, {.colour = ms::kOrange});
    p.BoardText(board, number, x + 88, 118, 32, {.colour = ink, .max_w = 190});
  };
  version(ms::kWheelSilver, "CURRENT", v.info.current, 96, ms::kWhite);
  version(failed ? ms::kWheelBronze : ms::kWheelGold, "AVAILABLE", v.info.available, 424, ms::kYellow);
  const ImVec2 arrow = board.At(376, 124);
  p.Chevron(arrow.x, arrow.y, 40, false);
  p.BoardLine(board, 178, 640);
  if (offer) {
    p.BoardText(board, v.info.preview ? "Preview only: nothing will be downloaded or changed." : "Download begins only after you choose an install option.", 370, 190, 13.5f, coloured(ms::kCream));
    float y = 454;
    const char* const choices[] = {"INSTALL & RESTART", "INSTALL + KEEP BACKUP", "NOT NOW", "SKIP THIS VERSION"};
    for (int i = 0; i < 4; ++i) {
      const bool on = i == v.row;
      if (i && (on || i - 1 == v.row)) y += 4;  // the chosen line is the taller one
      if (on) p.Selected(640, y, 560, 54), p.Text(choices[i], 640, y - 13, 26, {.align = ms::Align::kCentre, .slant = 0.12f});
      else p.Dark(640, y, 420, 38, 0.85f), p.Text(choices[i], 640, y - 9, 18, {.colour = ms::kOrange, .align = ms::Align::kCentre});
      y += 44;
    }
    p.Prompts({{"Not Now", {"B"}}, {"Select", {"A"}}}, 650, 1100);
    return;
  }
  if (busy) {
    const float part = phase == Phase::kRestart ? 1.0f : std::clamp(v.progress, 0.0f, 1.0f);
    for (int i = 0; i < 24; ++i) {  // the segments, one by one along the board
      const ImVec2 at = board.At(60 + float(i) * 22.67f, 200);
      p.Segments(at.x, at.y, 18.7f, 1, float(i) < part * 24 - 0.01f ? 1 : 0, 24);
    }
    p.BoardText(board, std::to_string(int(part * 100.0f + 0.5f)) + "%", 676, 202, 22, {.align = ms::Align::kRight});
    p.BoardText(board, "Do not turn off the console or remove the SD card.", 370, 246, 15, coloured(ms::kYellow));
    return;
  }
  const std::vector<std::string> why = p.Wrap(v.message, 16, 660);
  for (size_t i = 0; i < why.size() && i < 2; ++i) p.BoardText(board, i == 1 && why.size() > 2 ? why[i] + "..." : why[i], 370, (why.size() > 1 ? 192.0f : 202.0f) + float(i) * 24, 16, centred);
  if (failed) p.BoardText(board, "Nothing was changed.", 370, 246, 18, coloured(ms::kYellow));
  p.Brush(640, 540, 420, 50, IM_COL32(0xB8, 0x92, 0x1A, 255), 0.95f);
  p.Text("CLOSE", 640, 527, 27, {.align = ms::Align::kCentre, .slant = 0.2f});
  p.Prompts({{"Close", {"B"}}}, 645, 1100);
}

}  // namespace burnout::updater
