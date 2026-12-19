// burnout-nx (2026-12-19): rex/input/player_controls.h. The keys were the Switch driver's (sa2-nx's maps, the Joy-Con
// keys, port 540's throttle); they are here so that the PC build has them too and shows the same screens.

#include <rex/input/player_controls.h>

#include <atomic>
#include <bit>
#include <cctype>
#include <mutex>

#include <rex/cvar.h>
#include <rex/logging.h>

// Face buttons, for the players whose own key (input_pN_xbox_layout) is not set. By position: the bottom button (B on
// Switch controllers) acts as A, the right one (A) as B, the left one (Y) as X and the top one (X) as Y. false, by
// letter (the Switch's A acts as A), is the default since the Controls screens (the owner, 2026-12-19); a player's file
// that has the key keeps its choice.
REXCVAR_DEFINE_BOOL(input_xbox_layout, false, "Input",
                    "Face buttons by position, as on an Xbox 360 pad (the bottom button, B, acts as A). "
                    "false = by letter: the Switch's A acts as A. input_p1_xbox_layout to input_p4_xbox_layout set it "
                    "for one player");
// Single Joy-Cons held sideways, one per player: the four buttons under the player's right thumb become the face
// buttons, SL and SR the triggers (ZL / ZR), minus or plus Start, the stick the left stick. false: held upright, as the
// system reports them. Off since the Controls screens: a single Joy-Con lacks buttons this game needs.
REXCVAR_DEFINE_BOOL(input_joycon_sideways, false, "Input",
                    "Single Joy-Cons are held sideways, one per player (face buttons, stick and SL/SR turned "
                    "accordingly). input_p1_joycon_sideways to input_p4_joycon_sideways set it for one player");
// futari-nx (2026-10-22, guwange-nx's fix): the horizontal hold type turns the buttons' meaning for the system's own
// menus, but padGetStickPos still gives the stick as the Joy-Con is built (up = towards its L / R button). The stick
// is turned a quarter with this.
REXCVAR_DEFINE_BOOL(input_joycon_sideways_stick, false, "Input",
                    "With input_joycon_sideways: a single Joy-Con's stick turned a quarter for the sideways grip (left "
                    "Joy-Con: its top points left; right Joy-Con: its top points right); false = as the Joy-Con "
                    "reports it. input_p1_joycon_sideways_stick to input_p4_joycon_sideways_stick set it for one player");
// Port 540 (pgr3-nx, its 2026-12-03 hand-off; hardened): the right stick pushed right is the right trigger, as far as it
// is pushed (the Switch's ZR is digital: full or nothing), for a racing game whose throttle is a trigger. The game then
// gets a centred right stick (its camera).
REXCVAR_DEFINE_BOOL(input_right_stick_throttle, false, "Input",
                    "The right stick pushed right is the right trigger (RT), as far as it is pushed: all the way is the "
                    "whole trigger, halfway half (a 6 % dead zone at the centre); the game then gets no right stick. ZR "
                    "still gives the whole trigger. input_p1_right_stick_throttle to input_p4_right_stick_throttle set "
                    "it for one player");

// Remapping, per player: which Switch buttons press each Xbox 360 button (renut.toml sections [input_p1] to
// [input_p4]: a = "B, ZR" there is input_p1_a). Empty = the default (the layout above for A/B/X/Y; for the rest, the
// button in the same place). A comma-separated list of: A B X Y L R ZL ZR PLUS MINUS LSTICK RSTICK UP DOWN LEFT RIGHT SL
// SR, or NONE. Single Joy-Cons held sideways name their four face buttons by the place they take there (the right one is
// A, the bottom one B, the top one X, the left one Y), as two-handed controllers do.
// The player's own settings: "true", "false", or empty (not set: the key above without a player's number).
#define REX_INPUT_MAP_CVARS(P, WHO)                                                                                 \
  REXCVAR_DEFINE_STRING(input_##P##_a, "", "Input", WHO ": Switch buttons for the Xbox A button (empty = default)"); \
  REXCVAR_DEFINE_STRING(input_##P##_b, "", "Input", WHO ": Switch buttons for the Xbox B button");                  \
  REXCVAR_DEFINE_STRING(input_##P##_x, "", "Input", WHO ": Switch buttons for the Xbox X button");                  \
  REXCVAR_DEFINE_STRING(input_##P##_y, "", "Input", WHO ": Switch buttons for the Xbox Y button");                  \
  REXCVAR_DEFINE_STRING(input_##P##_lb, "", "Input", WHO ": Switch buttons for the left bumper (default L)");       \
  REXCVAR_DEFINE_STRING(input_##P##_rb, "", "Input", WHO ": Switch buttons for the right bumper (default R)");      \
  REXCVAR_DEFINE_STRING(input_##P##_lt, "", "Input", WHO ": Switch buttons for the left trigger (default ZL)");     \
  REXCVAR_DEFINE_STRING(input_##P##_rt, "", "Input", WHO ": Switch buttons for the right trigger (default ZR)");    \
  REXCVAR_DEFINE_STRING(input_##P##_start, "", "Input", WHO ": Switch buttons for Start (default PLUS)");           \
  REXCVAR_DEFINE_STRING(input_##P##_back, "", "Input", WHO ": Switch buttons for Back (default MINUS)");            \
  REXCVAR_DEFINE_STRING(input_##P##_ls, "", "Input", WHO ": Switch buttons for the left stick click (LSTICK)");     \
  REXCVAR_DEFINE_STRING(input_##P##_rs, "", "Input", WHO ": Switch buttons for the right stick click (RSTICK)");    \
  REXCVAR_DEFINE_STRING(input_##P##_up, "", "Input", WHO ": Switch buttons for D-pad up (default UP)");             \
  REXCVAR_DEFINE_STRING(input_##P##_down, "", "Input", WHO ": Switch buttons for D-pad down (default DOWN)");       \
  REXCVAR_DEFINE_STRING(input_##P##_left, "", "Input", WHO ": Switch buttons for D-pad left (default LEFT)");       \
  REXCVAR_DEFINE_STRING(input_##P##_right, "", "Input", WHO ": Switch buttons for D-pad right (default RIGHT)");    \
  REXCVAR_DEFINE_STRING(input_##P##_xbox_layout, "", "Input", WHO ": input_xbox_layout for this player");           \
  REXCVAR_DEFINE_STRING(input_##P##_joycon_sideways, "", "Input", WHO ": input_joycon_sideways for this player");   \
  REXCVAR_DEFINE_STRING(input_##P##_joycon_sideways_stick, "", "Input",                                             \
                        WHO ": input_joycon_sideways_stick for this player");                                       \
  REXCVAR_DEFINE_STRING(input_##P##_right_stick_throttle, "", "Input",                                              \
                        WHO ": input_right_stick_throttle for this player");                                        \
  REXCVAR_DEFINE_STRING(input_##P##_options_combo, "", "Input",                                                     \
                        WHO ": the Switch buttons that open the game's Options page in a race, held together: three or " \
                            "more, joined by + (empty = L+R+UP)")
REX_INPUT_MAP_CVARS(p1, "Player 1");
REX_INPUT_MAP_CVARS(p2, "Player 2");
REX_INPUT_MAP_CVARS(p3, "Player 3");
REX_INPUT_MAP_CVARS(p4, "Player 4");
#undef REX_INPUT_MAP_CVARS

namespace rex::input::controls {
namespace {

const std::pair<const char*, uint64_t> kNames[] = {
    {"A", button::kA},           {"B", button::kB},           {"X", button::kX},         {"Y", button::kY},
    {"L", button::kL},           {"R", button::kR},           {"ZL", button::kZL},       {"ZR", button::kZR},
    {"PLUS", button::kPlus},     {"MINUS", button::kMinus},   {"LSTICK", button::kStickL}, {"RSTICK", button::kStickR},
    {"UP", button::kUp},         {"DOWN", button::kDown},     {"LEFT", button::kLeft},   {"RIGHT", button::kRight},
    {"SL", button::kSL},         {"SR", button::kSR},
};

// A player's bool key: 0 not set, 1 false, 2 true.
uint8_t ThreeState(const std::string& key) {
  const std::string v = rex::cvar::GetFlagByName(key);
  if (v.empty()) return 0;
  if (v == "true" || v == "1" || v == "on") return 2;
  if (v == "false" || v == "0" || v == "off") return 1;
  REXLOG_WARN("{} = \"{}\": not true or false; not set", key, v);
  return 0;
}

struct Player {
  std::array<std::atomic<uint8_t>, 4> flags{};  // the three-state keys: layout, sideways, its stick, throttle
  std::atomic<uint64_t> combo{button::kL | button::kR | button::kUp};
  // The player's own bindings: kUnset, or the Switch buttons.
  std::array<std::atomic<uint64_t>, kControlCount> own;
  Player() {
    for (auto& o : own) o.store(~uint64_t(0), std::memory_order_relaxed);
  }
};
constexpr uint64_t kUnset = ~uint64_t(0);
Player g_players[kPlayers];
std::mutex g_rebuild_mutex;

const Player& Of(int player) { return g_players[player >= 0 && player < kPlayers ? player : 0]; }

std::atomic<uint64_t> g_pad_held[kPads];
std::atomic<int> g_pad_player[kPads] = {0, 0, 1, 2, 3};
std::atomic<int> g_active_pad{0};
std::atomic<OptionsHotkeyHook> g_options_hook{nullptr};

}  // namespace

const char* ControlSuffix(Control control) {
  static const char* const kSuffix[kControlCount] = {"a",     "b",    "x",  "y",  "lb", "rb",   "lt",   "rt",
                                                     "start", "back", "ls", "rs", "up", "down", "left", "right"};
  return size_t(control) < kControlCount ? kSuffix[size_t(control)] : "";
}

bool ButtonByName(std::string name, uint64_t& out) {
  for (char& c : name) c = char(std::toupper(static_cast<unsigned char>(c)));
  if (name == "NONE") return out = 0, true;
  if (name == "+") return out = button::kPlus, true;
  if (name == "-") return out = button::kMinus, true;
  if (name == "L3") return out = button::kStickL, true;
  if (name == "R3") return out = button::kStickR, true;
  for (const auto& [n, mask] : kNames)
    if (name == n) return out = mask, true;
  return false;
}

uint64_t ParseButtons(std::string_view text, int* count) {
  uint64_t mask = 0;
  std::string token;
  bool bad = false;
  auto flush = [&] {
    if (token.empty()) return;
    uint64_t m = 0;
    if (!ButtonByName(token, m)) bad = true;
    mask |= m;
    token.clear();
  };
  for (char c : text) {
    if (c == '+' || c == ',' || c == ';' || c == '|' || c == ' ' || c == '\t') flush();
    else token += c;
  }
  flush();
  if (bad) mask = 0;
  if (count) *count = ButtonCount(mask);
  return mask;
}

std::string ButtonsText(uint64_t buttons, std::string_view separator) {
  std::string out;
  for (const auto& [name, mask] : kNames)
    if (buttons & mask) {
      if (!out.empty()) out += separator;
      out += name;
    }
  return out;
}

int ButtonCount(uint64_t buttons) {
  int n = 0;
  for (const auto& [name, mask] : kNames) n += (buttons & mask) != 0;
  return n;
}

const char* OptionsComboProblem(uint64_t buttons) {
  if (ButtonCount(buttons) < kOptionsComboMinimum) return "Hold at least three different buttons together.";
  const uint64_t menu = ParseButtons(rex::cvar::GetFlagByName("input_menu_combo"));
  if (menu && ((buttons & menu) == menu || (buttons & menu) == buttons))
    return "Those buttons already open the port's own menu.";
  return nullptr;
}

ButtonMap DefaultMap(bool xbox_layout) {
  ButtonMap m{};
  auto set = [&m](Control c, uint64_t b) { m[size_t(c)] = b; };
  set(Control::kA, xbox_layout ? button::kB : button::kA);
  set(Control::kB, xbox_layout ? button::kA : button::kB);
  set(Control::kX, xbox_layout ? button::kY : button::kX);
  set(Control::kY, xbox_layout ? button::kX : button::kY);
  set(Control::kLB, button::kL), set(Control::kRB, button::kR);
  set(Control::kLT, button::kZL), set(Control::kRT, button::kZR);
  set(Control::kStart, button::kPlus), set(Control::kBack, button::kMinus);
  set(Control::kLS, button::kStickL), set(Control::kRS, button::kStickR);
  set(Control::kUp, button::kUp), set(Control::kDown, button::kDown);
  set(Control::kLeft, button::kLeft), set(Control::kRight, button::kRight);
  return m;
}

Settings GetSettings(int player) {
  const Player& p = Of(player);
  auto flag = [&p](size_t i, bool shared) {
    const uint8_t own = p.flags[i].load(std::memory_order_relaxed);
    return own ? own == 2 : shared;
  };
  Settings s;
  s.xbox_layout = flag(0, REXCVAR_GET(input_xbox_layout));
  s.sideways = flag(1, REXCVAR_GET(input_joycon_sideways));
  s.sideways_stick = flag(2, REXCVAR_GET(input_joycon_sideways_stick));
  s.stick_throttle = flag(3, REXCVAR_GET(input_right_stick_throttle));
  s.options_combo = p.combo.load(std::memory_order_relaxed);
  return s;
}

ButtonMap GetMap(int player) {
  ButtonMap m = DefaultMap(GetSettings(player).xbox_layout);
  const Player& p = Of(player);
  for (size_t i = 0; i < kControlCount; ++i)
    if (const uint64_t own = p.own[i].load(std::memory_order_relaxed); own != kUnset) m[i] = own;
  return m;
}

void Rebuild() {
  std::lock_guard<std::mutex> lock(g_rebuild_mutex);
  for (int i = 0; i < kPlayers; ++i) {
    Player& p = g_players[i];
    const std::string prefix = "input_p" + std::to_string(i + 1) + "_";
    p.flags[0] = ThreeState(prefix + "xbox_layout");
    p.flags[1] = ThreeState(prefix + "joycon_sideways");
    p.flags[2] = ThreeState(prefix + "joycon_sideways_stick");
    p.flags[3] = ThreeState(prefix + "right_stick_throttle");
    const std::string combo = rex::cvar::GetFlagByName(prefix + "options_combo");
    uint64_t mask = ParseButtons(combo.empty() ? kDefaultOptionsCombo : combo);
    if (ButtonCount(mask) < kOptionsComboMinimum) {
      REXLOG_WARN("{}options_combo = \"{}\": not three or more known buttons; {}", prefix, combo, kDefaultOptionsCombo);
      mask = ParseButtons(kDefaultOptionsCombo);
    }
    p.combo = mask;
    for (size_t c = 0; c < kControlCount; ++c) {
      const std::string key = prefix + ControlSuffix(Control(c));
      const std::string list = rex::cvar::GetFlagByName(key);
      uint64_t own = kUnset;
      if (!list.empty()) {
        own = 0;
        std::string token;
        bool bad = false;
        for (size_t at = 0; at <= list.size(); ++at) {
          const char ch = at < list.size() ? list[at] : ',';
          if (ch != ',' && ch != ';' && ch != '|' && ch != ' ' && ch != '\t') {
            token += ch;
            continue;
          }
          uint64_t m = 0;
          if (!token.empty() && !ButtonByName(token, m)) {
            REXLOG_WARN("{}: unknown Switch button \"{}\" (A B X Y L R ZL ZR PLUS MINUS LSTICK RSTICK UP DOWN LEFT "
                        "RIGHT SL SR NONE); the default is kept",
                        key, token);
            bad = true;
            break;
          }
          own |= m;
          token.clear();
        }
        if (bad) own = kUnset;
        else REXLOG_INFO("{} = {}", key, list);
      }
      p.own[c] = own;
    }
  }
}

void PublishPad(int pad, uint64_t held) {
  if (pad < 0 || pad >= kPads) return;
  const uint64_t before = g_pad_held[pad].exchange(held, std::memory_order_relaxed);
  if (held & ~before) g_active_pad.store(pad, std::memory_order_relaxed);
}
void PublishPadPlayer(int pad, int player) {
  if (pad >= 0 && pad < kPads) g_pad_player[pad].store(player, std::memory_order_relaxed);
}
uint64_t PadHeld(int pad) {
  return pad >= 0 && pad < kPads ? g_pad_held[pad].load(std::memory_order_relaxed) : 0;
}
int ActivePad() { return g_active_pad.load(std::memory_order_relaxed); }
int ActivePlayer() {
  const int player = g_pad_player[ActivePad()].load(std::memory_order_relaxed);
  return player >= 0 && player < kPlayers ? player : 0;
}

ButtonMap MenuMap(int player) {
  ButtonMap m = GetMap(player);
  const ButtonMap plain = DefaultMap(GetSettings(player).xbox_layout);
  uint64_t used = 0;
  for (const uint64_t b : m) used |= b;
  for (size_t i = 0; i < kControlCount; ++i)
    if (!m[i] && !(plain[i] & used)) used |= m[i] = plain[i];
  uint64_t& accept = m[size_t(Control::kA)];
  uint64_t& back = m[size_t(Control::kB)];
  if (!accept) accept = button::kPlus;
  back &= ~accept;  // one button for both accepts
  if (!back) back = button::kMinus;
  return m;
}

std::string MenuButton(Control control) {
  if (size_t(control) >= kControlCount) return {};
  const std::string names = ButtonsText(MenuMap(ActivePlayer())[size_t(control)], " ");
  return names.substr(0, names.find(' '));
}

Control ControlByXboxName(std::string_view name) {
  static constexpr std::pair<std::string_view, Control> kXbox[] = {
      {"A", Control::kA},   {"B", Control::kB},   {"X", Control::kX},   {"Y", Control::kY},   {"LB", Control::kLB},
      {"RB", Control::kRB}, {"LT", Control::kLT}, {"RT", Control::kRT}, {"Start", Control::kStart}, {"Back", Control::kBack}};
  for (const auto& [n, control] : kXbox)
    if (name == n) return control;
  return Control::kCount;
}

void SetOptionsHotkeyHook(OptionsHotkeyHook hook) { g_options_hook.store(hook); }
void FireOptionsHotkey(int player) {
  if (const OptionsHotkeyHook hook = g_options_hook.load()) hook(player);
}

}  // namespace rex::input::controls
