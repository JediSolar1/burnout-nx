// burnout-nx (2026-12-02, release 0.5.0): the game's own EA TRAX song switches, for the plugins (burnout_trax.cpp).
//
// The game keeps one on/off switch per song (Driver Details > EA TRAX), in its options, and saves them with the
// player's profile. This is the one place that reads and changes them from outside the game: a plugin (the Jukebox)
// shows the same switch instead of keeping a second one. Changes are made on the game's own thread with the game's own
// functions, exactly as its EA TRAX menu makes them.
#pragma once

#include <functional>

namespace burnout::trax {

constexpr int kSongs = 41;

// The game's switch of its song `number` (0..40): 1 on, 0 off, -1 when the game has not made its song list yet.
int Enabled(int number);
// Asks for the switch to be set; done at the game's next music update (within a frame). False when the game has not
// made its song list yet or the number is not a song's.
bool SetEnabled(int number, bool on);
// Called on the game's thread with every switch once the song list exists, and with each one that changes after
// that, whoever changed it (the game's menu, SetEnabled, a loaded profile). One observer; empty: none.
void SetObserver(std::function<void(int number, bool on)> observer);

}  // namespace burnout::trax
