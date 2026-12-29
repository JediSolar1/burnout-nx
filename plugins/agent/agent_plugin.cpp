// The Agent control mod (2026-12-29): a text socket through which a test program drives the game's controllers 1 to 4
// and asks what the game shows. Off by default; see mods/agent/README.md for the commands.
//
// Every connection must give the key from agent.ini first. With no key there the plugin makes one at its first start.
// On the PC it listens on 127.0.0.1 only. One client at a time; when it leaves, its controllers are unplugged.
//
// 0.4.0: a run. The client hands over a list of steps and the mod carries them out by itself, so a lost connection does
// not stop it (on four cores the console's Wi-Fi comes and goes). What happened is kept in run-log.txt beside agent.ini.
#include <bnx_runtime.h>

#include <cstring>
#include <string>
#include <vector>

#include "agent_core.h"

namespace {

const BnxHost* H = nullptr;
std::string g_key;
uint16_t g_port = 31870;
bool g_running = false;  // a run has the controllers

std::string Hex(uint32_t v) {
  std::string s;  // (no snprintf: a plugin's C library has no stdio on the Switch)
  do s.insert(s.begin(), "0123456789abcdef"[v & 15]); while (v >>= 4);
  return s;
}

bool Player(const std::string& s, uint32_t* user) {
  int32_t n = 0;
  if (!agent::ParseInt(s, 1, 4, &n)) return false;
  *user = uint32_t(n - 1);
  return true;
}

// The cores the process may use, a bit each (InfoType_CoreMask of the calling process); 0 on the PC.
uint32_t Cores() {
#if defined(__aarch64__)
  register uint64_t x0 __asm__("x0") = 0;
  register uint64_t x1 __asm__("x1") = 0;           // CoreMask
  register uint64_t x2 __asm__("x2") = 0xFFFF8001;  // this process
  register uint64_t x3 __asm__("x3") = 0;
  __asm__ volatile("svc 0x29" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3) : : "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12",
                   "x13", "x14", "x15", "x16", "x17", "cc", "memory");
  return uint32_t(x0) ? 0 : uint32_t(x1);
#else
  return 0;
#endif
}

std::string State() {
  BnxGameState g{};
  g.size = uint32_t(sizeof(g));
  if (!H->game_state(H, &g)) return "err the game is not up yet";
  std::string s = "ok screen=" + Hex(g.screen) + " popup=" + std::to_string(g.popup) + " blocked=" + std::to_string(g.input_blocked) + " pads=";
  for (int i = 0; i < 4; ++i) s += g.pads >> i & 1 ? '1' : '0';
  s += " holding=";
  for (int i = 4; i < 8; ++i) s += g.pads >> i & 1 ? '1' : '0';
  return s + " cores=" + Hex(Cores()) + " run=" + (g_running ? "1" : "0");
}

// The game's own AI at the wheel of a player's car (2026-12-29). Every race car of the game, a player's too, has an AI
// driver inside it, and a player's car has a byte that says which of the two drives. The game sets it itself for the
// rolling start and after the finish (sub_820ED7A0) and clears it when the race starts, so a wanted one is set again
// until the client lets go. The program is not changed for this: the byte is written as the game would write it.
constexpr uint32_t kGame = 0x82AB6F80;            // the game's globals
constexpr uint32_t kCars = kGame + 0x230000 - 28496;  // the players' cars, two of 19200 bytes
constexpr uint32_t kCarSize = 19200, kCarVtable = 0x820456D8;
constexpr uint32_t kPlayers = kGame + 0x22908C;   // how many players this event has
constexpr uint32_t kTrackAi = kGame + 0x228FF8;   // 0: no track with AI is loaded (the game's own switch asks it as well)
uint32_t g_auto = 0;                              // the players the AI is wanted for, a bit each

uint32_t Read32(uint32_t address) {
  uint8_t b[4] = {};
  if (!H->guest_read(H, address, b, 4)) return 0;
  return uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3];
}
uint8_t Read8(uint32_t address) {
  uint8_t b = 0;
  return H->guest_read(H, address, &b, 1) ? b : uint8_t(0);
}
int32_t ReadFloat(uint32_t address, float scale) {
  const uint32_t bits = Read32(address);
  float f;
  std::memcpy(&f, &bits, 4);
  f *= scale;
  return f > -1e9f && f < 1e9f ? int32_t(f) : 0;
}
void Write32(uint32_t address, uint32_t v) {
  const uint8_t b[4] = {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
  H->guest_write(H, address, b, 4);
}

// The player's car while an event is loaded, else 0 (the menus leave the last event's cars in memory).
uint32_t Car(uint32_t user) {
  const uint32_t car = kCars + user * kCarSize;
  if (user >= 2 || user >= Read32(kPlayers) || !Read32(kTrackAi) || Read32(car) != kCarVtable || !Read32(car + 18240)) return 0;
  return car;
}

void KeepAuto() {
  for (uint32_t u = 0; u < 2; ++u) {
    if (!(g_auto >> u & 1)) continue;
    const uint32_t car = Car(u);
    if (!car || Read8(car + 19176)) continue;
    const uint8_t one = 1;
    H->guest_write(H, car + 15552 + 710, &one, 1);  // the driver starts afresh (as sub_820E80E0 asks it to)
    H->guest_write(H, car + 19176, &one, 1);
  }
}

void EndAuto(uint32_t user) {
  if (!(g_auto >> user & 1)) return;
  g_auto &= ~(1u << user);
  const uint32_t car = Car(user);
  if (!car || Read32(car + 13520) == 3) return;  // (past the finish the game wants its AI there itself)
  const uint8_t zero = 0;
  const uint32_t physics = Read32(car + 18240);
  H->guest_write(H, car + 19176, &zero, 1);
  Write32(physics + 6888, 0x3F800000);  // as sub_820ED7A0 does when it gives the car back
  if (Read32(physics + 6820) == 4) Write32(physics + 6820, 0);
}

std::string CarState(uint32_t user) {
  const uint32_t car = Car(user);
  if (!car) return "err no car: no event is running";
  return "ok auto=" + std::to_string(Read8(car + 19176)) + " wanted=" + std::to_string(g_auto >> user & 1) +
         " mph=" + std::to_string(ReadFloat(Read32(car + 18240) + 188, 2.23694f)) + " x=" + std::to_string(ReadFloat(car + 64, 1)) +
         " y=" + std::to_string(ReadFloat(car + 68, 1)) + " z=" + std::to_string(ReadFloat(car + 72, 1)) +
         " crashed=" + std::to_string(Read8(car + 15219)) + " finished=" + std::to_string(Read32(car + 13520) == 3);  // 2: racing
}

// Hard rivals (2026-12-29): for recordings, where a lot should happen. The game's own rivals, at the end of their own
// scales: aggression 1, target times near zero (their speed is then the settings' top speed), and wider limits for an
// attack. And they are given the players' cars as targets: the game leaves a player's car alone while the AI drives it
// (sub_820E41E8 asks +19176), so with "auto" on hardly anybody attacks. A rival put back on the road is also marked
// immune (+18222), and no slam starts while it is: that mark is taken off. Everything is put back by "rivals normal" and
// when the client leaves. Data only, written as the game writes it.
constexpr uint32_t kCount = kGame + 0x229068, kList = kGame + 0x229074;  // the race cars: how many, their addresses
constexpr uint32_t kTime = kGame + 36;                                   // the game's clock, a float in seconds
constexpr uint32_t kDriver = 15552, kAttack = 15920;                     // in a car: its AI driver, its attack state
constexpr uint32_t kSettings = 0x8276F8E8;                               // the AI's settings (sub_820A63B8 names them)
constexpr float kNear = 100.0f;                                          // metres at which a rival is given a target
constexpr uint32_t kOne = 0x3F800000, kSoon = 0x3C23D70A;                // 1, 0.01
struct Setting { uint16_t at; float hard; };
constexpr Setting kHard[] = {
    {208, 100.0f},  // attack from this far ahead (40)
    {212, 150.0f},  // and behind (70)
    {216, 30.0f},   // a target slower than this is left alone, mph (70)
    {232, 0.05f},   // the wait at the start of an event, seconds (3)
    {264, 100.0f},  // the largest difference in speed for a slam, mph (50)
    {272, 0.3f},    // steering out before a slam, seconds (0.7)
    {276, 2.0f},    // a slam, seconds (1.5)
    {288, 0.05f},   // a rubbed rival drives blind, seconds (1)
};
constexpr uint32_t kSettingCount = sizeof(kHard) / sizeof(kHard[0]);
struct Rival {
  uint32_t car = 0, target = 0, step = 0;  // step 1: held in the game's waiting state, 2: its target is written
  uint64_t since = 0;
  bool saved = false;
  uint8_t nature[16], times[512];
};
Rival g_rivals[8];
uint32_t g_settings[kSettingCount];
bool g_hard = false;
uint32_t g_attacks = 0, g_slams = 0;

uint32_t Bits(float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  return v;
}
float Float(uint32_t address) {
  const uint32_t v = Read32(address);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

// Race car i while it is a rival on the road, else 0.
uint32_t RivalCar(uint32_t i) {
  if (!Read32(kTrackAi) || i >= Read32(kCount)) return 0;
  const uint32_t car = Read32(kList + i * 4);
  if (car < kCars || car >= kCars + 0x40000 || Read32(car + 15328) != 1 || !Read32(car + 18240)) return 0;
  return car;
}

// The nearest player's car a rival can go for; two rivals at most on one, as the game has it.
uint32_t TargetFor(uint32_t self, uint32_t car) {
  uint32_t best = 0;
  float nearest = kNear * kNear;
  for (uint32_t u = 0; u < 2; ++u) {
    const uint32_t c = Car(u);
    if (!c || !Read8(c + 19176) || Read8(c + 15219) || Read32(c + 13520) != 2) continue;  // (a human's car the game targets itself)
    uint32_t others = 0;
    for (uint32_t i = 0; i < 8; ++i)
      if (i != self && g_rivals[i].car && (g_rivals[i].step ? g_rivals[i].target : Read32(g_rivals[i].car + kAttack + 72)) == c) ++others;
    if (others >= 2) continue;
    float d = 0;
    for (uint32_t k = 64; k <= 72; k += 4) {
      const float v = Float(c + k) - Float(car + k);
      d += v * v;
    }
    if (d < nearest) nearest = d, best = c;
  }
  return best;
}

void KeepHard() {
  const uint64_t now = H->time_ms(H);
  for (uint32_t i = 0; i < 8; ++i) {
    Rival& r = g_rivals[i];
    const uint32_t car = RivalCar(i);
    if (car != r.car) r = Rival{}, r.car = car;
    if (!car) continue;
    const uint32_t nature = car + kDriver + 2604, times = car + kDriver + 2048;
    if (Read32(nature) != kOne || Read32(nature + 4) != kOne || Read32(nature + 8) != kOne || Read32(times) != kSoon) {
      // A new event's: kept for "rivals normal". (+2592 aggression now; +2604 at the start, +2608 its growth, +2612 its limit)
      r.saved = H->guest_read(H, car + kDriver + 2600, r.nature, 16) && H->guest_read(H, times, r.times, 512);
      if (!r.saved) continue;
      uint8_t soon[512];
      for (uint32_t k = 0; k < 512; ++k) soon[k] = uint8_t(kSoon >> (24 - 8 * (k & 3)));
      H->guest_write(H, times, soon, 512);
      for (uint32_t k = 0; k < 12; k += 4) Write32(nature + k, kOne);
    }
    if (Read32(car + kDriver + 2592) != kOne) Write32(car + kDriver + 2592, kOne);

    // The target. The state the game waits in between attacks (5) is the one that leaves the target alone, so a rival is
    // put there first, given its target two frames later, and sent off (state 1, as sub_820F2E48 does) after that.
    const uint32_t a = car + kAttack, state = Read32(a);
    const float time = Float(kTime);
    // Alongside: the game slams from 0.6 of a car's length; here from 8 m, by its own step from state 1 to 4.
    if (const uint32_t t = Read32(a + 72); (state == 1 || state == 7) && t && !Read8(t + 15219)) {
      if (Read8(car + 18222)) {  // set when a rival is put back on the road, and no slam while it is
        const uint8_t zero = 0;
        H->guest_write(H, car + 18222, &zero, 1);
      }
      const float beside = Float(a + 56), ahead = Float(a + 60);
      if (beside > 3.0f && beside < 8.0f && ahead > -8.0f && ahead < 8.0f && Float(Read32(t + 18240) + 188) > 13.4f) {
        Write32(a + 48, Bits(time));
        Write32(a + 44, Bits(time + Float(kSettings + 276)));
        if (Read32(a) == state && Read32(a + 72) == t) Write32(a, 4), ++g_slams;
      }
      continue;
    }
    if (r.step && (state != 5 || Read8(car + 15219))) r.step = 0;  // (the game went on by itself)
    if (r.step == 0) {
      if (state != 0 || Read32(a + 72) || Read8(car + 15219) || Read32(car + 13520) != 2) continue;
      if (!(r.target = TargetFor(i, car))) continue;
      Write32(a + 48, Bits(time));
      Write32(a + 44, Bits(time + 2.0f));
      Write32(a, 5);
      r.step = 1, r.since = now;
    } else if (r.step == 1 && now - r.since >= 100) {
      Write32(a + 72, r.target);
      r.step = 2, r.since = now;
    } else if (r.step == 2 && now - r.since >= 100) {
      r.step = 0;
      if (Read32(a + 72) != r.target || Read8(r.target + 15219)) continue;
      const uint8_t one = 1;
      H->guest_write(H, a + 33, &one, 1);
      Write32(a + 48, Bits(time));
      Write32(a + 44, Bits(time + Float(kSettings + 256)));
      if (Read32(a) == 5 && Read32(a + 72) == r.target) Write32(a, 1), ++g_attacks;
    }
  }
}

bool BeginHard() {
  if (g_hard) return true;
  if (!(Float(kSettings + 12) > 1.0f)) return false;  // (the game has not filled them in yet)
  for (uint32_t i = 0; i < kSettingCount; ++i) {
    g_settings[i] = Read32(kSettings + kHard[i].at);
    Write32(kSettings + kHard[i].at, Bits(kHard[i].hard));
  }
  for (auto& r : g_rivals) r = Rival{};
  g_attacks = g_slams = 0;
  g_hard = true;
  KeepHard();
  return true;
}

void EndHard() {
  if (!g_hard) return;
  g_hard = false;
  for (uint32_t i = 0; i < kSettingCount; ++i) Write32(kSettings + kHard[i].at, g_settings[i]);
  for (uint32_t i = 0; i < 8; ++i) {
    const Rival& r = g_rivals[i];
    if (!r.saved || RivalCar(i) != r.car) continue;
    H->guest_write(H, r.car + kDriver + 2600, r.nature, 16);
    Write32(r.car + kDriver + 2592, Read32(r.car + kDriver + 2604));
    H->guest_write(H, r.car + kDriver + 2048, r.times, 512);
  }
}

std::string RivalState() {
  std::string s = std::string("ok hard=") + (g_hard ? "1" : "0") + " sent=" + std::to_string(g_attacks) + " slams=" + std::to_string(g_slams) + " cars=";
  std::string states;
  uint32_t n = 0, crashed = 0;
  for (uint32_t i = 0; i < 8; ++i) {
    const uint32_t car = RivalCar(i);
    if (!car) continue;
    ++n, crashed += Read8(car + 15219) != 0;
    states += Read32(car + kAttack + 72) ? 'T' : '-';
  }
  return s + std::to_string(n) + " crashed=" + std::to_string(crashed) + " targets=" + (states.empty() ? "none" : states);
}

// -- The run ---------------------------------------------------------------------------------------------------------
std::vector<std::string> g_steps;  // as handed over; g_go: begin with them
bool g_go = false, g_stop = false;
std::vector<std::string> g_log;    // the run's lines; the oldest go once there are many (g_log_first: the number of the first kept)
size_t g_log_first = 0, g_written = 0, g_file_first = 0;
uint32_t g_file = 0;
uint64_t g_run_began = 0, g_saved_at = 0;

std::string LogName(uint32_t n) { return n ? "run-log-" + std::to_string(n + 1) + ".txt" : std::string("run-log.txt"); }

// The part of the log this file holds, written whole (the host only writes whole files). A full one is left for the next.
void SaveLog() {
  g_saved_at = H->time_ms(H);
  if (g_written == g_log_first + g_log.size()) return;
  std::string text;
  if (g_file_first < g_log_first) g_file_first = g_log_first;
  for (size_t i = g_file_first - g_log_first; i < g_log.size(); ++i) text += g_log[i] + "\n";
  if (H->file_write(H, LogName(g_file).c_str(), text.data(), text.size())) g_written = g_log_first + g_log.size();
  if (text.size() > 24000) ++g_file, g_file_first = g_log_first + g_log.size();
}

void Note(const std::string& text) {
  const uint64_t ms = H->time_ms(H) - g_run_began;
  g_log.push_back(std::to_string(ms / 1000) + "." + std::to_string(ms / 100 % 10) + " " + text);
  if (g_log.size() > 4000) {
    g_log.erase(g_log.begin(), g_log.begin() + 1000);
    g_log_first += 1000;
  }
}

std::string RunAnswer(const std::vector<std::string>& w) {
  int32_t n = 0;
  if (w.size() == 2 && w[1] == "state")
    return "ok running=" + std::to_string(g_running || g_go) + " steps=" + std::to_string(g_steps.size()) +
           " log=" + std::to_string(g_log_first + g_log.size());
  if (w.size() == 3 && w[1] == "log" && agent::ParseInt(w[2], 0, 100000000, &n)) {  // the line with that number, and the next one's
    size_t i = size_t(n) < g_log_first ? g_log_first : size_t(n);
    if (i >= g_log_first + g_log.size()) return "ok " + std::to_string(i);
    return "ok " + std::to_string(i + 1) + " " + g_log[i - g_log_first];
  }
  if (w.size() == 2 && w[1] == "stop") {
    g_stop = true;
    return "ok";
  }
  if (g_running || g_go) return "err a run is going on (run stop ends it)";
  if (w.size() == 2 && w[1] == "clear") {
    g_steps.clear();
    return "ok";
  }
  if (w.size() == 3 && w[1] == "add") {
    if (g_steps.size() >= 200) return "err 200 steps at most";
    g_steps.push_back(w[2]);
    return "ok";
  }
  if (w.size() == 2 && w[1] == "go") {
    if (g_steps.empty()) return "err there are no steps";
    g_go = true;
    return "ok";
  }
  return "err run state|log N|clear|add STEP|go|stop";
}

std::string Answer(const std::string& line) {
  const auto w = agent::Split(line);
  if (w.empty()) return "err empty";
  if (w[0] == "run") return RunAnswer(w);
  if ((g_running || g_go) && (w[0] == "pad" || w[0] == "press" || w[0] == "set" || w[0] == "auto" || (w[0] == "rivals" && w.size() > 1)))
    return "err a run has the controllers (run stop ends it)";
  uint32_t user = 0, buttons = 0;
  if (w[0] == "state" && w.size() == 1) return State();
  if (w[0] == "pad" && w.size() == 3 && Player(w[1], &user) && (w[2] == "on" || w[2] == "off"))
    return H->pad_connect(H, user, w[2] == "on") ? "ok" : "err refused";
  if (w[0] == "press" && w.size() == 4 && Player(w[1], &user)) {  // press P BUTTONS MS
    int32_t ms = 0;
    if (!agent::ParseButtons(w[2], &buttons)) return "err unknown button";
    if (!agent::ParseInt(w[3], 1, 60000, &ms)) return "err hold must be 1 to 60000 ms";
    BnxPad pad{};
    pad.buttons = uint16_t(buttons);
    return H->pad_set(H, user, &pad, uint32_t(ms)) ? "ok" : "err that pad is not on";
  }
  if (w[0] == "set" && w.size() == 10 && Player(w[1], &user)) {  // set P BUTTONS LX LY RX RY LT RT MS
    int32_t v[7];
    if (!agent::ParseButtons(w[2], &buttons)) return "err unknown button";
    for (int i = 0; i < 7; ++i) {
      const bool ok = i < 4 ? agent::ParseInt(w[size_t(3 + i)], -32767, 32767, &v[i])
                    : i < 6 ? agent::ParseInt(w[size_t(3 + i)], 0, 255, &v[i])
                            : agent::ParseInt(w[size_t(3 + i)], 1, 60000, &v[i]);
      if (!ok) return "err value " + std::to_string(i + 1) + " is out of range";
    }
    BnxPad pad{};
    pad.buttons = uint16_t(buttons);
    pad.lx = int16_t(v[0]), pad.ly = int16_t(v[1]), pad.rx = int16_t(v[2]), pad.ry = int16_t(v[3]);
    pad.left_trigger = uint8_t(v[4]), pad.right_trigger = uint8_t(v[5]);
    return H->pad_set(H, user, &pad, uint32_t(v[6])) ? "ok" : "err that pad is not on";
  }
  if (w[0] == "auto" && w.size() == 3 && Player(w[1], &user) && (w[2] == "on" || w[2] == "off")) {
    if (user >= 2) return "err only players 1 and 2 have a car";
    if (w[2] == "on") g_auto |= 1u << user, KeepAuto();
    else EndAuto(user);
    return "ok";
  }
  if (w[0] == "car" && w.size() == 2 && Player(w[1], &user)) return CarState(user);
  if (w[0] == "rivals" && w.size() == 1) return RivalState();
  if (w[0] == "rivals" && w.size() == 2 && (w[1] == "hard" || w[1] == "normal")) {
    if (w[1] == "hard") return BeginHard() ? "ok" : "err the game is not up yet";
    EndHard();
    return "ok";
  }
  if (w[0] == "peek" && w.size() == 3) {  // peek ADDRESS BYTES: the game's memory, read only
    uint32_t address = 0;
    int32_t size = 0;
    uint8_t data[256];
    if (!agent::ParseHex(w[1], &address) || !agent::ParseInt(w[2], 1, 256, &size)) return "err peek ADDRESS(hex) BYTES(1-256)";
    if (!H->guest_read(H, address, data, uint32_t(size))) return "err not readable";
    std::string s = "ok ";
    for (int32_t i = 0; i < size; ++i) s += "0123456789abcdef"[data[i] >> 4], s += "0123456789abcdef"[data[i] & 15];
    return s;
  }
  return "err unknown command";
}

bool Send(int32_t s, const std::string& text) {
  size_t at = 0;
  const uint64_t end = H->time_ms(H) + 2000;
  while (at < text.size()) {
    const int32_t n = H->net_send(H, s, text.data() + at, uint32_t(text.size() - at));
    if (n > 0) {
      at += size_t(n);
    } else if (n == BNX_NET_EAGAIN && H->time_ms(H) < end) {
      BnxNetPoll p = {s, BNX_NET_WRITE, 0};
      H->net_poll(H, &p, 1, 50);
    } else {
      return false;
    }
  }
  return true;
}

// Everything the mod holds is let go: the rivals, the AI at the wheel, the controllers.
void LetGo() {
  EndHard();
  for (uint32_t u = 0; u < 2; ++u) EndAuto(u);
  for (uint32_t u = 0; u < 4; ++u) H->pad_connect(H, u, 0);
}

// The listening socket, the client, and one that is still to give its key. Turned by Pump, from the idle loop and from a
// run's waits alike.
struct Client {
  int32_t s = -1;
  std::string in;
  bool known = false;
  uint64_t heard = 0;
};
Client g_client, g_next;
int32_t g_listen = -1;
uint64_t g_net_at = 0;
uint32_t g_address = 0, g_last_address = 0;  // the console's: now, and the last one it had

void Listen() {
  if (g_listen >= 0) H->net_close(H, g_listen);
  const bool pc = !std::strcmp(H->platform, "windows");
  uint32_t address = 0;
  if (pc) {
    const uint8_t local[4] = {127, 0, 0, 1};
    std::memcpy(&address, local, 4);
  }
  g_listen = H->net_open(H, BNX_NET_TCP);
  if (g_listen >= 0 && (H->net_bind(H, g_listen, address, g_port, pc ? 0 : BNX_NET_REUSE) < 0 || H->net_listen(H, g_listen, 1) < 0)) {
    H->net_close(H, g_listen);
    g_listen = -1;
  }
}

void Drop(Client& c) {
  if (c.s < 0) return;
  H->net_close(H, c.s);
  const bool known = c.known;
  c = Client{};
  if (!known) return;
  if (g_running || g_go) Note("the client is gone; the run goes on");
  else LetGo();
  bnx::Log(BNX_LOG_INFO, "the client is gone%s", g_running || g_go ? "; the run goes on" : "; its controllers are unplugged");
}

// Whether the console is on a network, every 2 s. A change is a line of the log: on four cores the link itself may go.
void WatchNetwork() {
  const uint64_t before = H->time_ms(H);
  if (before - g_net_at < 2000 || !BNX_HOST_HAS(H, net_status)) return;
  BnxNetStatus n{};
  n.size = uint32_t(sizeof(n));
  const bool up = H->net_status(H, &n) && n.link;
  g_net_at = H->time_ms(H);
  const uint32_t address = up ? n.address : 0;
  if (g_running && g_net_at - before > 300) Note("network: the console took " + std::to_string(g_net_at - before) + " ms to say how it is");
  if (address == g_address) return;
  if (g_running) Note(address ? "network: up" : "network: DOWN");
  g_address = address;
  if (!address) return;  // (the client is kept: the link may come back under it)
  if (g_last_address && address != g_last_address) Drop(g_client), Drop(g_next);
  g_last_address = address;
  Listen();
}

void Read(Client& c) {
  char buffer[512];
  const int32_t n = H->net_recv(H, c.s, buffer, sizeof(buffer));
  if (n == BNX_NET_EAGAIN) return;
  if (n <= 0) return Drop(c);
  c.in.append(buffer, size_t(n));
  size_t end;
  while ((end = c.in.find('\n')) != std::string::npos) {
    const std::string line = c.in.substr(0, end);
    c.in.erase(0, end + 1);
    c.heard = H->time_ms(H);
    if (c.known) {
      if (!Send(c.s, Answer(line) + "\n")) return Drop(c);
      continue;
    }
    const auto w = agent::Split(line);
    if (w.size() != 2 || w[0] != "hello" || !agent::SameKey(w[1], g_key)) return Send(c.s, "err wrong key\n"), Drop(c);
    // One client at a time. One that says nothing for 8 s gives way: its connection may be dead and nobody told us.
    if (g_client.s >= 0 && c.heard - g_client.heard < 8000) return Send(c.s, "err another program is connected\n"), Drop(c);
    if (!Send(c.s, "ok burnout-nx agent 1\n")) return Drop(c);
    Drop(g_client);
    g_client = c;
    g_client.known = true;
    c = Client{};
    return;  // (nothing more was sent: it waits for the answer)
  }
  if (c.in.size() > 1024) Drop(c);
}

void Nap(uint32_t ms) {
#if defined(__aarch64__)
  register uint64_t x0 __asm__("x0") = uint64_t(ms) * 1000000;  // svcSleepThread
  __asm__ volatile("svc 0x0B" : "+r"(x0) : : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14",
                   "x15", "x16", "x17", "cc", "memory");
#else
  BnxNetPoll none = {-1, 0, 0};
  H->net_poll(H, &none, 1, ms);  // (the host sleeps when there is no socket in it)
#endif
}

// One turn: what the AI and the rivals need, and the network, for timeout_ms at most.
void Pump(uint32_t timeout_ms) {
  if (g_auto) KeepAuto();
  if (g_hard) KeepHard();
  WatchNetwork();
  // 10 s to give the key; five minutes of silence afterwards end the connection.
  const uint64_t now = H->time_ms(H);
  if (g_client.s >= 0 && now - g_client.heard > 300000) Drop(g_client);
  if (g_next.s >= 0 && now - g_next.heard > 10000) Drop(g_next);
  if ((g_auto || g_hard) && timeout_ms > 20) timeout_ms = 20;
  BnxNetPoll p[2];
  uint32_t n = 0;
  if (g_client.s >= 0) p[n++] = {g_client.s, BNX_NET_READ, 0};
  const int32_t door = g_next.s >= 0 ? g_next.s : g_listen;
  if (door >= 0) p[n++] = {door, BNX_NET_READ, 0};
  const int32_t ready = n ? H->net_poll(H, p, n, timeout_ms) : -1;
  if (ready < 0) return Nap(timeout_ms ? timeout_ms : 1);  // no network at all: the run goes on without
  if (ready == 0) return;
  const bool client_ready = g_client.s >= 0 && p[0].ready, door_ready = door >= 0 && p[n - 1].ready;
  if (client_ready) Read(g_client);
  if (!door_ready) return;
  if (door == g_next.s) return Read(g_next);
  g_next.s = H->net_accept(H, g_listen, nullptr, nullptr);
  g_next.heard = H->time_ms(H);
  if (g_next.s < 0) {
    if (p[n - 1].ready & BNX_NET_HUP) Listen();
    return Nap(10);
  }
  bnx::Log(BNX_LOG_INFO, "a client connected");
}

// False: the run is to end (stopped, or the game is closing).
bool Wait(uint32_t ms) {
  const uint64_t end = H->time_ms(H) + ms;
  do {
    if (H->stopping(H) || g_stop) return false;
    if (H->time_ms(H) - g_saved_at > 30000) SaveLog();
    const uint64_t now = H->time_ms(H);
    Pump(end > now ? uint32_t(end - now < 50 ? end - now : 50) : 0);
  } while (H->time_ms(H) < end);
  return !g_stop;
}

BnxGameState Game() {
  BnxGameState g{};
  g.size = uint32_t(sizeof(g));
  if (!H->game_state(H, &g)) g.screen = 0xFFFF;
  return g;
}

bool Press(uint32_t user, uint32_t buttons, uint32_t ms = 150) {
  BnxPad pad{};
  pad.buttons = uint16_t(buttons);
  if (!H->pad_set(H, user, &pad, ms)) return Wait(100);
  while (Game().pads >> (4 + user) & 1)
    if (!Wait(20)) return false;
  return Wait(120);  // the game sees the pad at rest before the next press
}

constexpr uint32_t kDown = 2, kStart = 0x10, kA = 0x1000;
constexpr const char* kStopped = "stopped";

// A step's answer: empty when it worked.
std::string WaitScreen(uint32_t screen, uint32_t ms) {
  const uint64_t end = H->time_ms(H) + ms;
  while (Game().screen != screen) {
    if (H->time_ms(H) > end) return "screen " + Hex(screen) + " did not come (at " + Hex(Game().screen) + ")";
    if (!Wait(100)) return kStopped;
  }
  return {};
}

// In an event whose clock stands still.
bool Paused() {
  if (!Car(0)) return false;
  const uint32_t clock = Read32(kTime);
  Wait(300);
  return Read32(kTime) == clock;
}

// The pause menu a lost controller opens belongs to one player, and the other one's buttons do nothing in it.
std::string Resume() {
  for (uint32_t u = 0; u < 2; ++u)
    if (!(Game().pads >> u & 1)) H->pad_connect(H, u, 1);
  if (!Wait(800)) return kStopped;
  for (int i = 0; i < 6; ++i) {
    if (!Paused()) return {};
    if (!Press(i & 1 ? 0 : 1, kStart, 200) || !Wait(1000)) return kStopped;
  }
  return Paused() ? "the pause menu did not close" : "";
}

// The routes go by the game's screen ids: see tools/agent.py.
std::string ToMain() {
  H->pad_connect(H, 0, 1);
  const uint64_t end = H->time_ms(H) + 180000;
  for (;;) {
    const uint32_t screen = Game().screen;
    if (screen == 4) return Wait(1500) ? "" : kStopped;
    if (H->time_ms(H) > end) return "the main menu did not come (at screen " + Hex(screen) + ")";
    // The player files: the one under the cursor may be somebody's career, and the game saves to it by itself. On a
    // console it is for whoever has looked at the picture to confirm (the step "file").
    if (screen == 0x44 && std::strcmp(H->platform, "windows")) return "at the player files: look which one is chosen, then the step file";
    if ((screen >= 7 && screen <= 9 && !Press(0, kStart, 200)) || (screen == 0x44 && !Press(0, kA))) return kStopped;
    if (!Wait(800)) return kStopped;
  }
}

std::string ToSplit(uint32_t mode) {
  H->pad_connect(H, 0, 1), H->pad_connect(H, 1, 1);
  uint64_t end = H->time_ms(H) + 30000;
  while (Game().screen == 0x4e) {  // an event's results
    if (H->time_ms(H) > end) return "the results did not close";
    if (!Press(0, kA) || !Wait(1500)) return kStopped;
  }
  if (Game().screen != 0x45) {
    if (std::string e = ToMain(); !e.empty()) return e;
    for (int i = 0; i < 3; ++i)
      if (!Press(0, kDown, 120) || !Wait(350)) return kStopped;
    if (!Press(0, kA)) return kStopped;
    if (std::string e = WaitScreen(0x45, 10000); !e.empty()) return e;
  }
  if (!Wait(1500)) return kStopped;
  for (uint32_t i = 0; i < mode; ++i)
    if (!Press(0, kDown, 120) || !Wait(350)) return kStopped;
  if (!Press(0, kA) || !Wait(1500)) return kStopped;
  end = H->time_ms(H) + 180000;
  for (;;) {
    const uint32_t screen = Game().screen;
    if (screen == 0x20) break;
    if (H->time_ms(H) > end) return "the event did not come (at screen " + Hex(screen) + ")";
    bool ok = true;
    if (screen == 0x45) ok = Press(1, kStart);
    else if (screen >= 0x46 && screen <= 0x48) ok = Press(0, kA);
    else if (screen == 0xc) ok = Press(0, kA) && Wait(800) && Press(1, kA);
    if (!ok || !Wait(1200)) return kStopped;
  }
  return Wait(1000) && Press(0, kA) ? "" : kStopped;
}

bool InEvent() { const uint32_t s = Game().screen; return s == 0x20 || s == 0x21; }

std::string Quit() {
  if (!InEvent()) return {};
  if (std::string e = Resume(); !e.empty()) return e;
  if (!Press(0, kStart, 200) || !Wait(1500)) return kStopped;
  for (int i = 0; i < 3; ++i)  // RESUME, OPTIONS, RETRY, QUIT
    if (!Press(0, kDown, 120) || !Wait(350)) return kStopped;
  if (!Press(0, kA) || !Wait(1500) || !Press(0, kA)) return kStopped;
  if (std::string e = WaitScreen(0x45, 60000); !e.empty()) return e;
  return Wait(1500) ? "" : kStopped;
}

// Both cars every 10 s, until every one has finished or the time is up. A pause that comes in between is closed.
std::string Watch(uint32_t seconds) {
  const uint64_t end = H->time_ms(H) + uint64_t(seconds) * 1000;
  uint32_t clock = 0;
  while (H->time_ms(H) < end) {
    std::string line = "screen=" + Hex(Game().screen);
    uint32_t cars = 0, finished = 0;
    for (uint32_t u = 0; u < 2; ++u) {
      const uint32_t car = Car(u);
      if (!car) continue;
      ++cars, finished += Read32(car + 13520) == 3;
      line += " | " + std::to_string(u + 1) + CarState(u).substr(2);
    }
    if (g_hard) line += " |" + RivalState().substr(2);
    Note(line);
    if (cars && finished == cars) return {};
    if (cars && Read32(kTime) == clock && Paused()) {
      Note("the event stands still: closing its pause menu");
      if (std::string e = Resume(); !e.empty()) return e;
    }
    clock = Read32(kTime);
    if (!Wait(10000)) return kStopped;
  }
  return {};
}

std::string Step(const std::string& step) {
  const size_t eq = step.find('=');
  const std::string head = step.substr(0, eq), rest = eq == std::string::npos ? std::string() : step.substr(eq + 1);
  const auto players = [&](const std::string& t) { return t == "both" ? 3u : t == "1" ? 1u : t == "2" ? 2u : 0u; };
  int32_t n = 0;
  if (step == "main") return ToMain();
  if (step == "file") {  // the player file under the cursor is the right one
    H->pad_connect(H, 0, 1);
    if (Game().screen != 0x44) return "not at the player files (screen " + Hex(Game().screen) + ")";
    if (!Wait(800)) return kStopped;
    for (int i = 0; i < 6 && Game().screen == 0x44; ++i) {  // (more than one A: the file, then its messages)
      if (!Press(0, kA)) return kStopped;
      for (int k = 0; k < 50 && Game().screen == 0x44; ++k)
        if (!Wait(100)) return kStopped;
    }
    if (std::string e = WaitScreen(4, 60000); !e.empty()) return e;
    return Wait(1500) ? "" : kStopped;
  }
  if (step == "resume") return Resume();
  if (step == "quit") return Quit();
  if (step == "split") return ToSplit(0);
  if (head == "split" && agent::ParseInt(rest, 0, 2, &n)) return ToSplit(uint32_t(n));
  if (head == "watch" && agent::ParseInt(rest, 1, 86400, &n)) return Watch(uint32_t(n));
  if (head == "sleep" && agent::ParseInt(rest, 0, 86400, &n)) return Wait(uint32_t(n) * 1000) ? "" : kStopped;
  if ((head == "on" || head == "off") && agent::ParseInt(rest, 1, 4, &n))
    return H->pad_connect(H, uint32_t(n - 1), head == "on") ? "" : "refused";
  if ((head == "auto" || head == "noauto") && players(rest)) {
    for (uint32_t u = 0; u < 2; ++u) {
      if (!(players(rest) >> u & 1)) continue;
      if (head == "auto") g_auto |= 1u << u;
      else EndAuto(u);
    }
    return {};
  }
  if (step == "rivals=hard") return BeginHard() ? "" : "the game is not up yet";
  if (step == "rivals=normal") return EndHard(), "";
  if (head == "screen") {
    uint32_t screen = 0;
    const size_t colon = rest.find(':');
    n = 60;
    if (agent::ParseHex(rest.substr(0, colon), &screen) && (colon == std::string::npos || agent::ParseInt(rest.substr(colon + 1), 1, 3600, &n)))
      return WaitScreen(screen, uint32_t(n) * 1000);
  }
  const size_t c1 = step.find(':');  // P:BUTTONS[:MS]
  if (eq == std::string::npos && c1 != std::string::npos) {
    const size_t c2 = step.find(':', c1 + 1);
    uint32_t user = 0, buttons = 0;
    n = 150;
    if (Player(step.substr(0, c1), &user) && agent::ParseButtons(step.substr(c1 + 1, c2 == std::string::npos ? c2 : c2 - c1 - 1), &buttons) &&
        (c2 == std::string::npos || agent::ParseInt(step.substr(c2 + 1), 1, 60000, &n)))
      return Press(user, buttons, uint32_t(n)) ? "" : kStopped;
  }
  return "unknown step";
}

void Run() {
  const std::vector<std::string> steps = g_steps;
  g_go = false, g_stop = false, g_running = true;
  g_log.clear(), g_log_first = g_written = g_file_first = 0, g_file = 0;
  g_run_began = H->time_ms(H);
  Note("run: " + std::to_string(steps.size()) + " steps, cores " + Hex(Cores()) + ", network " + (g_address ? "up" : "down"));
  std::string error;
  int32_t again = -1;
  for (size_t i = 0; i < steps.size() && error.empty(); ++i) {
    Note("step " + std::to_string(i + 1) + " " + steps[i]);
    SaveLog();
    if (steps[i].compare(0, 6, "again=") == 0) {  // from the first step, that many times more
      if (again < 0 && !agent::ParseInt(steps[i].substr(6), 0, 100000, &again)) error = "again=TIMES";
      else if (again > 0) --again, i = size_t(-1);
      else again = -1;
    } else {
      error = Step(steps[i]);
    }
    if (error.empty() && (g_stop || H->stopping(H))) error = kStopped;
  }
  Note(error.empty() ? "done" : "FAILED: " + error);
  LetGo();
  SaveLog();
  g_running = g_stop = false;
  bnx::Log(BNX_LOG_WARN, "the run has ended: %s", error.empty() ? "done" : error.c_str());
}

void Server(void*) {
  Listen();
  if (g_listen < 0) bnx::Log(BNX_LOG_ERROR, "port %u cannot be opened yet", unsigned(g_port));
  bnx::Log(BNX_LOG_WARN, "AGENT CONTROL IS ON: port %u takes controller input from programs that have the key", unsigned(g_port));
  if (g_go) bnx::Log(BNX_LOG_WARN, "%u steps of a run begin by themselves (autorun in agent.ini)", unsigned(g_steps.size()));
  while (!H->stopping(H)) {
    if (g_go && Game().screen != 0xFFFF) Run();
    Pump(100);
  }
  Drop(g_client), Drop(g_next);
  if (g_listen >= 0) H->net_close(H, g_listen);
}

int32_t Init(const BnxHost* host) {
  H = host;
  if (!BNX_HOST_HAS(H, game_state) || !BNX_HOST_HAS(H, pad_connect) || !BNX_HOST_HAS(H, pad_set) || !BNX_HOST_HAS(H, guest_write)) return 1;
  std::string ini;
  void* data = nullptr;
  size_t size = 0;
  if (H->file_read(H, "agent.ini", &data, &size)) {
    ini.assign(static_cast<const char*>(data), size);
    H->free(H, data);
  }
  int32_t port = 0;
  if (agent::ParseInt(agent::IniValue(ini, "port"), 1024, 65535, &port)) g_port = uint16_t(port);
  g_key = agent::IniValue(ini, "key");
  if (g_key.size() < 8) {
    g_key.clear();
    for (int i = 0; i < 2; ++i) {
      const uint64_t r = H->random(H);
      for (int n = 0; n < 16; ++n) g_key += "0123456789abcdef"[r >> (n * 4) & 15];
    }
    const std::string text = "# The Agent control mod. Keep the key to yourself: it lets a program press this game's buttons.\nport = " +
                             std::to_string(g_port) + "\nkey = " + g_key + "\n";
    if (!H->file_write(H, "agent.ini", text.data(), text.size())) return 2;
  }
  // A run without any client: "autorun = FILE" names a file of steps in this folder, begun at each start of the game.
  if (const std::string file = agent::IniValue(ini, "autorun"); !file.empty() && H->file_read(H, file.c_str(), &data, &size)) {
    g_steps = agent::Steps(std::string(static_cast<const char*>(data), size));
    H->free(H, data);
    g_go = !g_steps.empty();
  }
  return H->task_run(H, &Server, nullptr) ? 0 : 3;
}

}  // namespace

BNX_PLUGIN_DEFINE("agent", "Agent control", "0.4.0", Init, nullptr)
