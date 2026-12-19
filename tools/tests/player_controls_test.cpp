// burnout-nx (2026-12-19): rex/input/player_controls.h, the players' controls behind the CONTROLS screens.
//  - The Options hotkey needs three different buttons, fires once, and waits until all of them are up.
//  - Player settings are each player's own; an empty one follows the key for all players.
//
// Built by the PC build's static libraries, with its include paths:
//   clang++ -std=c++23 -O1 -I sdk/include <the SDK's third-party includes> tools/tests/player_controls_test.cpp <libs>
#include <rex/input/player_controls.h>

#include <cstdio>
#include <string>

#include <rex/cvar.h>

namespace ctl = rex::input::controls;
namespace b = rex::input::controls::button;

namespace {
int failures = 0;
void Check(bool ok, const char* what) {
  if (!ok) std::printf("FAIL: %s\n", what), ++failures;
}
void Set(const char* key, const char* value) {
  if (!rex::cvar::SetFlagByName(key, value)) std::printf("FAIL: key %s\n", key), ++failures;
  ctl::Rebuild();
}
}  // namespace

int main() {
  // Names
  Check(ctl::ParseButtons("L+R+UP") == (b::kL | b::kR | b::kUp), "L+R+UP");
  Check(ctl::ParseButtons("l, r") == (b::kL | b::kR), "a list, lower case");
  Check(ctl::ParseButtons("L+NOPE") == 0, "an unknown name: nothing");
  Check(ctl::ParseButtons(ctl::ButtonsText(b::kZL | b::kMinus | b::kDown)) == (b::kZL | b::kMinus | b::kDown), "there and back");
  Check(ctl::ButtonCount(b::kSL) == 1 && ctl::ButtonCount(b::kL | b::kR) == 2, "the buttons counted");

  // Three buttons at least
  Check(ctl::OptionsComboProblem(0) && ctl::OptionsComboProblem(b::kL) && ctl::OptionsComboProblem(b::kL | b::kR),
        "none, one and two buttons are refused");
  Check(!ctl::OptionsComboProblem(b::kL | b::kR | b::kUp), "the default is accepted");
  Check(!ctl::OptionsComboProblem(b::kZL | b::kZR | b::kDown), "three others are accepted");

  // The latch: once a press, and only when allowed
  const uint64_t combo = b::kL | b::kR | b::kUp;
  ctl::HotkeyLatch latch;
  Check(!latch.Update(b::kL | b::kR, combo, true), "two of three: nothing");
  Check(latch.Update(combo, combo, true), "all three: fires");
  Check(latch.Hidden() == combo, "hidden from the game");
  for (int i = 0; i < 100; ++i) Check(!latch.Update(combo, combo, true), "held: not again");
  Check(!latch.Update(b::kL | b::kR, combo, true) && !latch.Update(combo, combo, true), "one let go and pressed: not again");
  Check(!latch.Update(0, combo, true) && latch.Hidden() == 0, "all up");
  Check(latch.Update(combo | b::kZR, combo, true), "pressed again, with the throttle held: fires");
  latch = {};
  Check(!latch.Update(combo, combo, false) && !latch.Update(combo, combo, true), "in a menu: spent, also after it closes");

  // Defaults
  ctl::Rebuild();
  for (int p = 0; p < ctl::kPlayers; ++p) {
    const ctl::Settings s = ctl::GetSettings(p);
    Check(!s.xbox_layout && !s.sideways && !s.sideways_stick && !s.stick_throttle, "every switch is off");
    Check(s.options_combo == combo, "L + R + up");
  }
  Check(ctl::GetMap(0)[size_t(ctl::Control::kA)] == b::kA, "by letter: A is A");

  // One player's own
  Set("input_p2_xbox_layout", "true");
  Check(ctl::GetSettings(1).xbox_layout && !ctl::GetSettings(0).xbox_layout, "player 2's layout alone");
  Check(ctl::GetMap(1)[size_t(ctl::Control::kA)] == b::kB && ctl::GetMap(0)[size_t(ctl::Control::kA)] == b::kA,
        "player 2's A is the bottom button");
  Set("input_p3_options_combo", "ZL+ZR+DOWN");
  Check(ctl::GetSettings(2).options_combo == (b::kZL | b::kZR | b::kDown) && ctl::GetSettings(0).options_combo == combo,
        "player 3's hotkey alone");
  Set("input_p3_options_combo", "L+R");
  Check(ctl::ButtonCount(ctl::GetSettings(2).options_combo) >= 3, "a file's two-button hotkey is not used");
  Set("input_p4_a", "NONE");
  Check(ctl::GetMap(3)[size_t(ctl::Control::kA)] == 0 && ctl::GetMap(0)[size_t(ctl::Control::kA)] != 0, "unbound, player 4 alone");

  // The menus' buttons: the bindings, never without an accept and a back
  using ctl::Control;
  auto menu = [](int player, Control control) { return ctl::MenuMap(player)[size_t(control)]; };
  Check(menu(0, Control::kA) == b::kA && menu(0, Control::kB) == b::kB, "player 1: A accepts, B goes back");
  Check(menu(1, Control::kA) == b::kB && menu(1, Control::kB) == b::kA, "player 2, the Xbox layout: B accepts, A goes back");
  Check(menu(3, Control::kA) == b::kA, "player 4's A unbound: the default still accepts");
  Set("input_p1_a", "X");
  Set("input_p1_x", "A");
  Check(menu(0, Control::kA) == b::kX && ctl::MenuButton(Control::kA) == "X", "boost on X: X accepts and is shown");
  Set("input_p1_b", "X");
  Check(menu(0, Control::kB) == b::kMinus, "one button for both: it accepts, minus goes back");
  for (const char* key : {"input_p1_a", "input_p1_x", "input_p1_b"}) Set(key, "");
  Check(ctl::ControlByXboxName("LB") == Control::kLB && ctl::ControlByXboxName("DPad") == Control::kCount, "names");
  ctl::MenuPad pad;
  const uint32_t a_bit = 1u << uint32_t(Control::kA), b_bit = 1u << uint32_t(Control::kB);
  pad.Update(0, ctl::MenuMap(0));
  Check(pad.Update(b::kA, ctl::MenuMap(0)) == a_bit, "A pressed");
  Check(pad.Update(b::kA, ctl::MenuMap(1)) == 0, "the layout changed under the held A: not a press of back");
  Check(pad.Update(0, ctl::MenuMap(1)) == 0 && pad.Update(b::kA, ctl::MenuMap(1)) == b_bit, "let go, pressed again: back");

  // The keys for all players
  Set("input_right_stick_throttle", "true");
  Check(ctl::GetSettings(0).stick_throttle, "the key for all players");
  Set("input_p1_right_stick_throttle", "false");
  Check(!ctl::GetSettings(0).stick_throttle && ctl::GetSettings(1).stick_throttle, "player 1's own over it");

  std::printf(failures ? "%d failure(s)\n" : "player_controls: all passed\n", failures);
  return failures != 0;
}
