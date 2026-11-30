// Host test of the Mods menu's rules (sdk/include/rex/filesystem/mod_rules.h, release 0.4.0).
//   clang++ -O2 -std=c++20 -I sdk/include sdk/tests/mod_rules_test.cpp -o out/tests/mod_rules_test.exe
#include <rex/filesystem/mod_rules.h>

#include <cstdio>
#include <string>
#include <vector>

using namespace rex::filesystem;

namespace {
int g_failures = 0;
#define CHECK(cond, ...)                                             \
  do {                                                               \
    if (!(cond)) {                                                   \
      ++g_failures;                                                  \
      std::printf("  FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
      std::printf(__VA_ARGS__);                                      \
      std::printf("\n");                                             \
    }                                                                \
  } while (0)
}  // namespace

int main() {
  std::vector<ModRule> mods = {
      {"jukebox", "Jukebox mod", {}, true},
      {"radio", "Radio skin", {"jukebox"}, true},       // needs the Jukebox
      {"orphan", "Orphan", {"not-installed"}, false},   // needs a mod that is not there
      {"plain", "Plain files mod", {}, false},
  };
  std::string why;
  std::printf("switching off a mod another one needs is refused\n");
  CHECK(!CanSwitchMod(mods, 0, false, &why), "allowed");
  CHECK(why.find("Radio skin") != std::string::npos, "why: %s", why.c_str());
  std::printf("switching the dependent off first, then the dependency, is allowed\n");
  CHECK(CanSwitchMod(mods, 1, false, &why), "radio off refused: %s", why.c_str());
  mods[1].enabled = false;
  CHECK(CanSwitchMod(mods, 0, false, &why), "jukebox off refused: %s", why.c_str());
  mods[0].enabled = false;
  std::printf("switching on a mod whose need is off is refused, and says which\n");
  CHECK(!CanSwitchMod(mods, 1, true, &why) && why.find("Jukebox mod") != std::string::npos, "why: %s", why.c_str());
  std::printf("a missing need is named\n");
  CHECK(!CanSwitchMod(mods, 2, true, &why) && why.find("not-installed") != std::string::npos, "why: %s", why.c_str());
  std::printf("a mod with no needs switches freely; reversing a pending change is allowed\n");
  CHECK(CanSwitchMod(mods, 3, true, &why), "plain on refused");
  mods[3].enabled = true;
  CHECK(CanSwitchMod(mods, 3, false, &why), "plain back off refused");
  std::printf("at start: needs met only by mods that load\n");
  std::string missing;
  CHECK(ModNeedsMet(mods[1], {"jukebox", "radio"}, &missing), "met: %s", missing.c_str());
  CHECK(!ModNeedsMet(mods[1], {"radio"}, &missing) && missing == "jukebox", "missing %s", missing.c_str());
  CHECK(ModNeedsMet(mods[3], {}, &missing), "no needs");
  std::printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
  return g_failures ? 1 : 0;
}
