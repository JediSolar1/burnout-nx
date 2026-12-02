// burnout-nx plugin host: the PC test harness (2026-12-02).
//
// Builds the real host code (plugins/host) into a small console program and puts it through the cases a player's SD
// card can produce: no plugin, a good one, a missing / damaged / foreign / mismatched module, a plugin whose start
// fails, two with one id. Run through plugins/test/run_pc_tests.py, which builds the proof-of-concept modules first:
//
//   plugin_harness <work folder> <poc.dll> <poc_wrong_abi.dll> <poc_fail_init.dll> [<poc.bnx>]
//
// The Switch module (when given) cannot run here; its file goes through the Switch loader's checks instead, as it is
// and then damaged in a few thousand ways (none may crash the checker or make it write outside the image).
// Exit code 0: every check passed.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "../host/bnx_module.h"
#include "../host/bnx_plugin_host.h"

namespace fs = std::filesystem;

namespace {

int g_failed = 0, g_passed = 0;
std::vector<std::string> g_log;
std::vector<std::string> g_dropped;

void Check(bool ok, const std::string& what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
  ok ? ++g_passed : ++g_failed;
}
bool Contains(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
bool Logged(const char* part) {
  for (const auto& l : g_log)
    if (Contains(l, part)) return true;
  return false;
}

void WriteText(const fs::path& p, const std::string& text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << text;
}
std::vector<uint8_t> ReadBytes(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
std::string ReadText(const fs::path& p) {
  const auto b = ReadBytes(p);
  return std::string(b.begin(), b.end());
}

std::string Ini(const std::string& id, const std::string& extra = {}, const std::string& abi = "1") {
  return "name = Test " + id + "\nid = " + id + "\nversion = 9.9.9\nkind = plugin\nplugin_abi = " + abi +
         "\nmodule_windows = module.dll\nmodule_switch = module.bnx\n" + extra;
}

// One mod folder: its mod.ini and (when given) its module.
fs::path Mod(const fs::path& mods, const std::string& folder, const std::string& ini, const fs::path& module = {}) {
  const fs::path dir = mods / folder;
  fs::remove_all(dir);
  fs::create_directories(dir);
  if (!ini.empty()) WriteText(dir / "mod.ini", ini);
  if (!module.empty()) fs::copy_file(module, dir / "module.dll");
  return dir;
}

bnx::PluginStatus LoadOne(const fs::path& dir) {
  bnx::PluginHost::Get().Load(dir, "test:/mods/" + dir.filename().string());
  return bnx::PluginHost::Get().Status(dir.filename().string());
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: plugin_harness <work folder> <poc.dll> <poc_wrong_abi.dll> <poc_fail_init.dll> [<poc.bnx>]\n");
    return 2;
  }
  const fs::path work = fs::absolute(argv[1]);
  const fs::path good = argv[2], wrong_abi = argv[3], fail_init = argv[4];
  const fs::path switch_module = argc > 5 ? fs::path(argv[5]) : fs::path();
  const fs::path mods = work / "mods";
  fs::remove_all(mods);
  fs::create_directories(mods);

  // ---- The text side ------------------------------------------------------------------------------------------------
  {
    const bnx::Manifest m = bnx::ParseManifest("# c\r\nKind = Plugin\r\nid = JukeBox\r\nplugin_abi = 1\r\nhost_min=0.5.0\r\n"
                                               "module_switch = a.bnx\r\nmodule_windows = a.dll\r\nrequires = One, two ,\r\n");
    Check(m.plugin && m.id == "jukebox" && m.abi_given && m.abi == 1 && m.host_min == "0.5.0" && m.module_switch == "a.bnx" &&
              m.module_windows == "a.dll" && m.needs.size() == 2 && m.needs[1] == "two",
          "manifest: keys are read (any case, CRLF, comments)");
    Check(!bnx::ParseManifest("kind = code\nid = x\n").plugin, "manifest: kind = code is not a plugin");
    Check(!bnx::ParseManifest("kind = plugin\nplugin_abi = one\n").abi_given, "manifest: a plugin_abi that is not a number is not taken");
    Check(bnx::CompareVersions("0.5.0", "0.5.0") == 0 && bnx::CompareVersions("0.5", "0.5.0") == 0 &&
              bnx::CompareVersions("0.4.9", "0.5.0") < 0 && bnx::CompareVersions("0.10.0", "0.9.9") > 0 &&
              bnx::CompareVersions("1.0.0-beta", "1.0.0") == 0 && bnx::CompareVersions("", "0.0.1") < 0,
          "versions compare by their numbers");
  }

  bnx::GameServices services;
  services.log = [](int level, const std::string& text) {
    g_log.push_back(text);
    std::printf("      %s%s\n", level == BNX_LOG_ERROR ? "(error) " : level == BNX_LOG_WARN ? "(warn) " : "", text.c_str());
  };
  services.drop = [](const std::string& id) { g_dropped.push_back(id); };
  services.mod_present = [](const std::string& id, std::string* version) {
    if (id != "content-pack") return false;
    *version = "1.4";
    return true;
  };
  bnx::PluginHost::Get().Configure("0.5.0", std::move(services));
  auto& host = bnx::PluginHost::Get();

  // ---- What must be refused, each leaving the program running -------------------------------------------------------
  {
    const auto s = LoadOne(mods / "no-such-folder");
    Check(!s.running && Contains(s.problem, "mod.ini"), "a folder that does not exist: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "files-mod", "name = Files\n"));
    Check(!s.running && Contains(s.problem, "kind = plugin"), "a mod that is not a plugin: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "no-abi", "kind = plugin\nid = no-abi\nmodule_windows = module.dll\n", good));
    Check(!s.running && Contains(s.problem, "plugin_abi"), "no plugin_abi in the manifest: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "future", Ini("future", "", "2"), good));
    Check(!s.running && Contains(s.problem, "update the game"), "a manifest for a newer interface: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "needs-newer", Ini("poc", "host_min = 0.6.0\n"), good));
    Check(!s.running && Contains(s.problem, "0.6.0"), "a plugin that needs a newer game: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "needs-absent", Ini("poc", "requires = content-pack, not-here\n"), good));
    Check(!s.running && Contains(s.problem, "'not-here'"), "a plugin that needs a mod that is not on: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "needs-newer-mod", Ini("poc", "requires = content-pack >= 2.0\n"), good));
    Check(!s.running && Contains(s.problem, "2.0 or newer (found 1.4)"), "a plugin that needs a newer version of a mod: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "no-module", Ini("poc")));
    Check(!s.running && Contains(s.problem, "missing"), "the module file is missing: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "no-system", "kind = plugin\nid = poc\nplugin_abi = 1\nmodule_switch = module.bnx\n", good));
    Check(!s.running && Contains(s.problem, "no module for this system"), "no module for this system: refused (" + s.problem + ")");
  }
  {
    const fs::path dir = Mod(mods, "outside", "kind = plugin\nid = poc\nplugin_abi = 1\nmodule_windows = ../good/module.dll\n");
    const auto s = LoadOne(dir);
    Check(!s.running && Contains(s.problem, "own folder"), "a module name that leaves the folder: refused (" + s.problem + ")");
  }
  {
    const fs::path dir = Mod(mods, "garbage", Ini("poc"));
    std::string junk(70000, '\0');
    std::mt19937 rng(7);
    for (char& c : junk) c = char(rng());
    WriteText(dir / "module.dll", junk);
    const auto s = LoadOne(dir);
    Check(!s.running && Contains(s.problem, "module"), "a module of random bytes: refused (" + s.problem + ")");
  }
  {
    const fs::path dir = Mod(mods, "cut-off", Ini("poc"));
    auto bytes = ReadBytes(good);
    bytes.resize(bytes.size() / 3);
    std::ofstream(dir / "module.dll", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    const auto s = LoadOne(dir);
    Check(!s.running, "a module cut off at a third: refused (" + s.problem + ")");
  }
  {
    const fs::path dir = Mod(mods, "empty-file", Ini("poc"));
    WriteText(dir / "module.dll", "");
    const auto s = LoadOne(dir);
    Check(!s.running, "an empty module file: refused (" + s.problem + ")");
  }
  {
    // A real DLL that is not a plugin (the C runtime's, from the system folder).
    const fs::path dir = Mod(mods, "foreign", Ini("poc"));
    const char* root = std::getenv("SystemRoot");
    const fs::path system_dll = fs::path(root ? root : "C:/Windows") / "System32" / "version.dll";
    std::error_code ec;
    fs::copy_file(system_dll, dir / "module.dll", ec);
    if (!ec) {
      const auto s = LoadOne(dir);
      Check(!s.running && Contains(s.problem, "bnx_plugin_main"), "a DLL that is not a plugin: refused (" + s.problem + ")");
    }
  }
  {
    const auto s = LoadOne(Mod(mods, "wrong-abi", Ini("poc"), wrong_abi));
    Check(!s.running && Contains(s.problem, "interface"), "a module built for another interface: refused (" + s.problem + ")");
  }
  {
    const auto s = LoadOne(Mod(mods, "other-id", Ini("not-poc"), good));
    Check(!s.running && Contains(s.problem, "mod.ini says"), "module and manifest disagree on the id: refused (" + s.problem + ")");
  }
  {
    g_dropped.clear();
    const auto s = LoadOne(Mod(mods, "fails", Ini("poc"), fail_init));
    Check(!s.running && Contains(s.problem, "start failed (code 5)"), "a plugin whose start fails: dropped (" + s.problem + ")");
    Check(g_dropped.size() == 1 && g_dropped[0] == "poc", "  and the game is told to forget what it registered");
  }
  Check(!host.Running("poc"), "nothing is running after all the refusals");

  // ---- The good one ---------------------------------------------------------------------------------------------------
  const fs::path good_dir = Mod(mods, "good", Ini("poc", "requires = content-pack >= 1.2\n"), good);
  WriteText(mods / "mods.ini", "good = on\n");
  {
    const auto s = LoadOne(good_dir);
    Check(s.running && s.problem.empty() && s.version == "0.0.1" && s.name == "Test poc",
          "a good plugin runs (module version " + s.version + ")");
    Check(host.Running("poc"), "  and is reported running by its id");
    const std::string report = ReadText(good_dir / "poc_result.txt");
    Check(Contains(report, "poc plugin ran") && Contains(report, "burnout-nx 0.5.0 (windows)") &&
              Contains(report, "static constructor = 42") && Contains(report, "folder = test:/mods/good"),
          "  and wrote its report through the host's file service");
    Check(Logged("outside its folder refused") && !fs::exists(mods / "poc_escaped.txt") && !fs::exists(work / "poc_escaped.txt"),
          "  and could not write or read outside its own folder");
    Check(fs::exists(good_dir / "poc_data" / "nested" / "note.txt") && !fs::exists(good_dir / "poc_result.txt.new"),
          "  and its nested file is there, with no half-written file left");
  }
  {
    const auto s = LoadOne(Mod(mods, "good-again", Ini("poc"), good));
    Check(!s.running && Contains(s.problem, "already"), "a second mod with the same id: refused (" + s.problem + ")");
  }
  Check(host.List().size() >= 16, "every folder has a status for the MODS page (" + std::to_string(host.List().size()) + ")");

  host.Shutdown();
  Check(Logged("task ran on a host thread (value 7)"), "the plugin's task ran on a host thread");
  Check(Logged("[poc] shutdown (the task ran: yes)"), "shutdown: the tasks finished first, then the plugin's shutdown ran");
  {
    const auto s = LoadOne(Mod(mods, "late", Ini("late"), good));
    Check(!s.running && Contains(s.problem, "closing"), "nothing loads after shutdown (" + s.problem + ")");
  }

  // ---- The Switch module's file ---------------------------------------------------------------------------------------
  if (!switch_module.empty()) {
    const auto image = ReadBytes(switch_module);
    size_t mapped = 0;
    std::string why;
    const bool ok = bnx::CheckSwitchImage(image.data(), image.size(), &mapped, &why);
    Check(ok && mapped >= 0x3000 && mapped % 0x1000 == 0,
          "the Switch module passes the Switch loader's checks (" + std::to_string(image.size()) + " bytes, " +
              std::to_string(mapped) + " mapped" + (ok ? "" : ": " + why) + ")");
    {
      const auto dll = ReadBytes(good);
      const bool refused = !bnx::CheckSwitchImage(dll.data(), dll.size(), nullptr, &why);
      Check(refused, "a Windows module given to the Switch loader: refused (" + why + ")");
    }
    // Damage: single bytes in the headers and tables, runs of bytes anywhere, and cuts. The checker may accept or
    // refuse; it may not crash, hang or write outside the image (it aborts if it does).
    std::mt19937 rng(20261202);
    int accepted = 0, refused = 0;
    const size_t tables = std::min<size_t>(image.size(), 0x400);
    for (int i = 0; i < 6000; ++i) {
      auto bad = image;
      const int kind = i % 4;
      if (kind == 0) {
        bad[rng() % tables] = uint8_t(rng());
      } else if (kind == 1) {
        const size_t at = rng() % bad.size(), n = 1 + rng() % 16;
        for (size_t k = 0; k < n && at + k < bad.size(); ++k) bad[at + k] = uint8_t(rng());
      } else if (kind == 2) {
        bad.resize(rng() % bad.size());
      } else {
        // The tail of the file holds the relocation and dynamic tables' neighbours: 8 bytes to an extreme value.
        const size_t at = (rng() % (bad.size() - 8)) & ~size_t(7);
        const uint64_t v = (rng() & 1) ? ~0ull : (uint64_t(rng()) << 32 | rng());
        std::memcpy(bad.data() + at, &v, 8);
      }
      bnx::CheckSwitchImage(bad.data(), bad.size(), nullptr, &why) ? ++accepted : ++refused;
    }
    Check(true, "6000 damaged copies of the Switch module: none crashed the checks (" + std::to_string(refused) + " refused, " +
                    std::to_string(accepted) + " still loadable)");
  }

  std::printf("\n%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}
