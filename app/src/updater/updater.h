// burnout-nx (the in-game updater): the check at boot, the download, the swap and the restart (updater.cpp), and the
// popup that offers it (updater_dialog.cpp). The portable rules are in updater_core.h.
//
// At boot a background thread asks GitHub for the latest release of the configured repository (releases/latest: no
// drafts, no prereleases). Only a newer version with an NRO asset of the exact name and a SHA-256 digest is offered;
// every other outcome (offline, rate limited, up to date, skipped, no asset, no digest, not started from the SD card)
// is one log line and nothing on screen. Nothing is downloaded or written until the player presses A or Y.
#pragma once

#include <functional>
#include <string>

namespace rex::ui {
class ImGuiDrawer;
class ImmediateDrawer;
}

namespace burnout::updater {

// From the app's start (any thread): the check thread (Switch), or the preview's fabricated offer (updater_preview).
void StartAtBoot();

// What the popup shows.
enum class Phase {
  kNone,         // nothing to offer (yet, or at all)
  kOffer,        // waiting for the player
  kDownloading,  // A or Y: downloading, checking, installing (the worker thread)
  kRestart,      // installed: the UI thread restarts the NRO
  kFailed,       // the download or the install failed: nothing changed (Message() says why)
  kPreviewDone,  // the preview's A or Y: nothing was done
  kClosed,       // B or X, or the failure was read
};
struct OfferInfo {
  std::string current, available, tag;
  bool preview = false;
};
Phase CurrentPhase();
bool GetOffer(OfferInfo* out);
float Progress();         // 0..1 while downloading
bool Covering();          // the popup is up: the game's menus under it are not drawn (burnout_menu_patch.cpp)
std::string Message();    // the failure's reason, or the preview's note
// The player's choices (UI thread).
void Install(bool keep_backup);  // A (false), Y (true)
void NotNow();                   // B: offered again at the next start
void SkipThisVersion();          // X: this tag is not offered again; a later one is
void Dismiss();                  // B on the failure or the preview's note
// The UI thread, once the popup has released the pad: the homebrew loader loads the new NRO. Does not return on the
// Switch; elsewhere it closes the popup.
void RestartNow();

// From RenutApp::OnCreateDialogs.
void RegisterDialog(rex::ui::ImGuiDrawer* drawer, std::function<rex::ui::ImmediateDrawer*()> immediate_drawer);

}  // namespace burnout::updater
