// burnout-nx (the in-game updater): the popup's picture, drawn into an ImGui draw list (updater_popup.cpp). The
// dialog (updater_dialog.cpp) decides when it shows and reads the pad; this only draws.
#pragma once

#include <imgui.h>

#include "updater.h"

namespace burnout::updater {

struct PopupView {
  Phase phase = Phase::kOffer;
  OfferInfo info;
  float progress = 0.0f;       // kDownloading
  std::string message;         // kFailed, kPreviewDone
  int row = 0;                 // kOffer in the game's look: the chosen line
  float seconds_shown = 1.0f;  // the dimming fades in over the first 0.18 s
};

// The whole screen is W x H pixels; the popup is centred, laid out in 720ths of H.
void DrawPopup(ImDrawList* dl, ImFont* font, float W, float H, const PopupView& view);
// The same in the game's own look (burnout_menu_style.h, the owner's picture 13), once its art is loaded: the four choices
// as lines to move over. In updater_dialog.cpp, because it needs the game's files.
void DrawPopupStyled(ImDrawList* dl, float W, float H, const PopupView& view);

}  // namespace burnout::updater
