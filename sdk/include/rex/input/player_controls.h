/**
 * @file    rex/input/player_controls.h
 * @brief   burnout-nx (2026-12-19, the owner's Controls screens): each player's controller settings and button map, in
 *          one place for the Switch driver, the menus and the PC build (which shows the same screens).
 *
 * The button names are the Switch's (A B X Y L R ZL ZR PLUS MINUS LSTICK RSTICK UP DOWN LEFT RIGHT SL SR); the bits are
 * libnx's HidNpadButton (switch_input_driver.cpp checks that they match).
 */
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace rex::input::controls {

constexpr int kPlayers = 4;

namespace button {
constexpr uint64_t kA = uint64_t(1) << 0, kB = uint64_t(1) << 1, kX = uint64_t(1) << 2, kY = uint64_t(1) << 3;
constexpr uint64_t kStickL = uint64_t(1) << 4, kStickR = uint64_t(1) << 5, kL = uint64_t(1) << 6, kR = uint64_t(1) << 7;
constexpr uint64_t kZL = uint64_t(1) << 8, kZR = uint64_t(1) << 9, kPlus = uint64_t(1) << 10, kMinus = uint64_t(1) << 11;
constexpr uint64_t kLeft = uint64_t(1) << 12, kUp = uint64_t(1) << 13, kRight = uint64_t(1) << 14,
                   kDown = uint64_t(1) << 15;
constexpr uint64_t kSL = (uint64_t(1) << 24) | (uint64_t(1) << 26), kSR = (uint64_t(1) << 25) | (uint64_t(1) << 27);
}  // namespace button

// The Xbox 360 pad's digital controls, in the order of the input_pN_* keys.
enum class Control : uint8_t {
  kA, kB, kX, kY, kLB, kRB, kLT, kRT, kStart, kBack, kLS, kRS, kUp, kDown, kLeft, kRight, kCount
};
constexpr size_t kControlCount = size_t(Control::kCount);
// The key's suffix: "a" of input_p1_a.
const char* ControlSuffix(Control control);

// The Switch buttons that press each control.
using ButtonMap = std::array<uint64_t, kControlCount>;

struct Settings {
  bool xbox_layout = false;      // face buttons by position, as on an Xbox 360 pad
  bool sideways = false;         // a single Joy-Con held sideways
  bool sideways_stick = false;   // ... its stick turned with it (no effect without sideways)
  bool stick_throttle = false;   // the right stick pushed right is the right trigger
  uint64_t options_combo = 0;    // the buttons that open the game's Options page, held together
};

// Player 0 to 3 (another number: player 0's). Any thread, without a lock.
Settings GetSettings(int player);
// The map in force: the player's layout with the player's own bindings over it. Any thread.
ButtonMap GetMap(int player);
// The same for a layout without bindings.
ButtonMap DefaultMap(bool xbox_layout);

// Reads the keys again (after a change). Any thread; the keys' strings must not be written meanwhile.
void Rebuild();

// "A", "ZL" ...: its bits (0 for NONE); false when the name is unknown.
bool ButtonByName(std::string name, uint64_t& out);
// "L+R+UP" or "L, R": the bits, 0 when a name is unknown; `count`: the different buttons named.
uint64_t ParseButtons(std::string_view text, int* count = nullptr);
// The bits' names joined with `separator`, in the order of the list above. Empty for 0.
std::string ButtonsText(uint64_t buttons, std::string_view separator = "+");
// How many different buttons (SL and SR are one each, whichever Joy-Con they are on).
int ButtonCount(uint64_t buttons);

constexpr const char* kDefaultOptionsCombo = "L+R+UP";
constexpr int kOptionsComboMinimum = 3;
// Why `buttons` cannot be the Options hotkey, or null when it can: three different buttons at least, and not the
// buttons of the game menu (input_menu_combo) or a part of them or more than them (both would open).
const char* OptionsComboProblem(uint64_t buttons);

// ---- The menus' buttons (the owner, 2026-12-19) ----
// The port's menus answer to the same buttons as the game's: what presses the Xbox A there accepts here, what presses
// the Xbox B goes back, and so on for the rest, and their prompts name the Switch button. A control without a button
// keeps its default one when nothing else uses it, and accept and back always have one (Plus and Minus at the last), so
// that no binding locks a player out of the menu that would undo it.
ButtonMap MenuMap(int player);
// The first Switch button that presses a control in the menus of the player whose controller was used last: "A", "ZR".
std::string MenuButton(Control control);
// "A" "B" "X" "Y" "LB" "RB" "LT" "RT" "Start" "Back", as the pages name their prompts; kCount for any other name.
Control ControlByXboxName(std::string_view name);

// A menu's pad: the controls held, a bit each (1 << Control). When the map changes (a binding or the layout changed in
// the menu itself, another player's controller) the buttons held then count only after they were let go: the press that
// made the change is not a press of what the button means now.
struct MenuPad {
  ButtonMap map{};
  uint64_t blocked = 0;
  uint32_t Update(uint64_t held, const ButtonMap& now) {
    if (now != map) {
      blocked |= held;
      map = now;
    }
    blocked &= held;
    uint32_t controls = 0;
    for (size_t i = 0; i < kControlCount; ++i)
      if (held & ~blocked & map[i]) controls |= 1u << i;
    return controls;
  }
};

// The controllers as the menus see them: the buttons held on each (0 the handheld, 1 to 4 No1 to No4; on the PC only
// 0), written by the UI's own reading of the pads, and the player each is.
constexpr int kPads = 5;
void PublishPad(int pad, uint64_t held);
void PublishPadPlayer(int pad, int player);
// The PC: reads the test pad (input_live_file) now and publishes it as pad 0, for a menu that is up while the game does
// not read its controllers. Not on the Switch.
void PublishTestPad();
uint64_t PadHeld(int pad);
// The pad a button was last pressed on, and its player.
int ActivePad();
int ActivePlayer();

// One pad's hotkey: fires once when the buttons are all down, and not again before every one of them is up. With
// `allowed` false (a menu or a capture owns the pad) the press is spent without firing, so that it does not fire when
// the menu closes with the buttons still held.
struct HotkeyLatch {
  uint64_t spent = 0;  // the combo that fired or was spent, until its buttons are all up
  bool Update(uint64_t held, uint64_t combo, bool allowed) {
    if (spent) {
      if (held & spent) return false;
      spent = 0;
    }
    if (!combo || (held & combo) != combo) return false;
    spent = combo;
    return allowed;
  }
  // The buttons the game must not see now.
  uint64_t Hidden() const { return spent; }
};

// What the hotkey does: set by the app, called on the thread that read the pad with the player (0 to 3).
using OptionsHotkeyHook = void (*)(int player);
void SetOptionsHotkeyHook(OptionsHotkeyHook hook);
void FireOptionsHotkey(int player);

}  // namespace rex::input::controls
