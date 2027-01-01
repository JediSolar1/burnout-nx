// The rules of rex/input/agent_pads.h and of agent_core.h, as a plain program (plugins/test/run_pc_tests.py).
#include <rex/input/agent_pads.h>

#include <cstdio>

#include "agent_core.h"

static int failed = 0;
#define CHECK(x) do { if (!(x)) { ++failed; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

int main() {
  using namespace rex::input;
  AgentPads pads;
  const AgentPadState a{0x1000}, gas{0, 0, 255, -20000};
  CHECK(!pads.Connected(1) && !pads.Set(1, a, 100, 0) && !pads.Connect(4, true) && !pads.Connected(4));
  CHECK(pads.Connect(1, true) && pads.Connected(1) && !pads.Connected(0));
  // Held until its time AND two reads.
  CHECK(pads.Set(1, a, 100, 1000));
  CHECK(pads.Read(1, 1050, true) == a && pads.Read(1, 1101, true) == a);
  CHECK(pads.Read(1, 1102, true) == AgentPadState{} && !pads.Holding(1, 1102));
  // Never read: let go 2 s later at the latest.
  pads.Set(1, a, 100, 2000);
  CHECK(pads.Holding(1, 4099) && !pads.Holding(1, 4100));
  // Two reads early do not shorten it; the cap holds.
  pads.Set(1, gas, 9999999, 5000);
  pads.Read(1, 5001, true), pads.Read(1, 5002, true);
  CHECK(pads.Read(1, 64999, true) == gas && pads.Read(1, 65000, true) == AgentPadState{});
  // The packet number changes with the state only.
  uint32_t p0, p1, p2;
  pads.Read(1, 70000, true, &p0), pads.Read(1, 70001, true, &p1);
  pads.Set(1, a, 50, 70002), pads.Read(1, 70003, true, &p2);
  CHECK(p0 == p1 && p2 != p1);
  // Key events: one down and one up.
  AgentPads k;
  uint16_t bit = 0;
  bool down = false;
  k.Connect(1, true), k.Set(1, {0x1010}, 50, 0);
  CHECK(k.NextKey(1, 1, &bit, &down) && bit == 0x10 && down);
  CHECK(k.NextKey(1, 2, &bit, &down) && bit == 0x1000 && down && !k.NextKey(1, 3, &bit, &down));
  CHECK(k.NextKey(1, 60, &bit, &down) && !down && k.NextKey(1, 60, &bit, &down) && !down && !k.NextKey(1, 61, &bit, &down));
  // Unplugging lets go.
  k.Set(1, a, 1000, 100), k.Connect(1, false);
  CHECK(!k.Connected(1) && k.Read(1, 101, true) == AgentPadState{});

  // The text protocol.
  uint32_t buttons = 0;
  CHECK(agent::ParseButtons("A+start+Lb", &buttons) && buttons == 0x1110);
  CHECK(agent::ParseButtons("0", &buttons) && buttons == 0 && !agent::ParseButtons("A+Q", &buttons) && !agent::ParseButtons("", &buttons));
  int32_t n = 0;
  CHECK(agent::ParseInt("-32767", -32767, 32767, &n) && n == -32767);
  CHECK(!agent::ParseInt("40000", -32767, 32767, &n) && !agent::ParseInt("9x", 0, 99, &n) && !agent::ParseInt("", 0, 9, &n) &&
        !agent::ParseInt("99999999999", 0, 99, &n));
  uint32_t h = 0;
  CHECK(agent::ParseHex("82370000", &h) && h == 0x82370000u && !agent::ParseHex("823700001", &h) && !agent::ParseHex("xyz", &h));
  const auto words = agent::Split("  set 2  A 0 0 ");
  CHECK(words.size() == 5 && words[0] == "set" && words[2] == "A");
  CHECK(agent::SameKey("abcdefgh", "abcdefgh") && !agent::SameKey("abcdefgh", "abcdefgx") && !agent::SameKey("", "") && !agent::SameKey("abc", "abc"));
  CHECK(agent::IniValue("# x\nport = 31870\r\nkey=q w \n", "key") == "q w" && agent::IniValue("port = 31870\r\n", "port") == "31870" &&
        agent::IniValue("a=b", "key").empty());
  const auto steps = agent::Steps("# a run\r\nsplit=1 auto=both # both cars\r\n\nwatch=600");
  CHECK(steps.size() == 3 && steps[0] == "split=1" && steps[1] == "auto=both" && steps[2] == "watch=600");
  std::printf(failed ? "agent_pads_test: %d FAILED\n" : "agent_pads_test: all checks passed\n", failed);
  return failed != 0;
}
