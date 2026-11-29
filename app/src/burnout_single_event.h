// burnout-nx (2026-11-26, the owner: recreate Nahelam's PS2 "Single Event Mod" as a new Singleplayer menu): starting a
// one-player event of any mode on any track, outside the World Tour. First slice: the request comes from the port's
// own game menu (its Singleplayer tab) and is carried out on the game's thread while the game's main menu is current.
// See burnout_single_event.cpp for how the game is asked, and docs/single-event.md.
#pragma once

#include <string>

namespace burnout::single_event {

// The rows of the game's own (developer) event menu, as the executable names them.
enum Mode { kRace, kRoadRage, kTrafficAttack, kBurningLap, kEliminator, kCrash, kRaceNoCrashbreaker, kModeCount };
constexpr int kLocations = 12;   // B3 Downtown, Detroit, Florida, West Coast, Montana, San Francisco, Tuscany, Rome,
                                 // Switzerland, Hong Kong, Tokyo, Tokyo Upper
constexpr int kRoutes = 6;       // Long Forwards, Long Reverse, Short Forwards, Short Reverse, Crash Forwards, Crash Reverse
constexpr int kCarClasses = 9;   // Muscle / Race / Crash x USA / European / Far East
constexpr int kCars = 36;        // 1A 1B 1C 1S1 1S2 1S3 1W1 1W2 1W3, then 2.., 3.., 4..
constexpr int kColours = 8;
constexpr int kMaxRivals = 5;

struct Request {
  int mode = kRace;
  int location = 1;
  int route = 0;
  int car_class = 0;
  int car = 0;
  int colour = 0;
  int rivals = 5;
  bool traffic = true;
};

// The mod's switch (the burnout_single_event key; the game menu's Mods tab).
bool Enabled();
// True while the game's main menu is the current menu state (its update ran within the last half second).
bool AtMainMenu();
// Queues the event (any thread). It starts at the main menu's next update; elsewhere it waits until the main menu.
void Start(const Request& request);
// Drops a queued event that has not started.
void Cancel();
bool Pending();
// What became of the last request, for the menu's footer ("" before the first).
std::string LastResult();
// True once after the player chose SINGLEPLAYER on the game's main menu (the button tools/single_event_menu_patch.py
// adds, option 5). The game menu opens its Singleplayer page on it.
bool TakeMenuEntry();
// Once a frame (any thread): logs the menu flow's state when it changes.
void Poll();

}  // namespace burnout::single_event
