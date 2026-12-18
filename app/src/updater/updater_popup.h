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
  float seconds_shown = 1.0f;  // the dimming fades in over the first 0.18 s
};

// The whole screen is W x H pixels; the popup is centred, laid out in 720ths of H.
void DrawPopup(ImDrawList* dl, ImFont* font, float W, float H, const PopupView& view);

}  // namespace burnout::updater
