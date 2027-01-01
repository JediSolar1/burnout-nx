// burnout-nx plugin host (2026-12-02): finds out what a plugin mod is (its manifest), loads its module, checks it,
// hands it a BnxHost and keeps it for the run. See plugins/include/bnx_plugin.h for the contract and
// plugins/README.md for the whole picture.
//
// This file and bnx_module.* depend on the C++ library and the platform only, not on the game or the SDK, so the PC
// test harness (plugins/test/plugin_harness.cpp) builds them as they are. The game gives the host its game-specific
// services (music, pages, the game's memory) through GameServices; a service that is not given answers "no" (0).
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <bnx_plugin.h>

namespace bnx {

// A plugin mod's manifest: the plugin keys of mods/<folder>/mod.ini.
//
//   kind = plugin
//   id = jukebox                    lower case; must equal the id the module reports
//   name = Jukebox
//   version = 1.0.0                 the mod's own version (shown in the MODS page)
//   plugin_abi = 1                  the BNX_PLUGIN_ABI the module was built for
//   host_min = 0.5.0                the oldest burnout-nx the plugin works with (optional)
//   module_switch = jukebox.bnx     the module's file in the mod's folder, one key per system
//   module_windows = jukebox.dll
//   requires = other-id, third >= 1.2   mods that must be on too, each with an optional oldest version. A plugin it
//                                   needs must load before it (folders load in name order).
struct Manifest {
  bool plugin = false;  // kind = plugin
  std::string id, name, version;
  uint32_t abi = 0;
  bool abi_given = false;
  std::string host_min;
  std::string module_switch, module_windows;
  std::vector<std::string> needs;
  // The module's file name for the system this program runs on.
  const std::string& ModuleFile() const;
};
// From mod.ini's text. Never fails: what is missing stays empty and Load says what it needs.
Manifest ParseManifest(const std::string& ini_text);
// Reads <folder>/mod.ini. False when there is none.
bool ReadManifest(const std::filesystem::path& folder, Manifest* out);

// A path a plugin gave (UTF-8, '/' or '\\' between names), as a path inside `folder`. False for anything that could
// leave the folder: a drive or a root, a ".." name, an over-long text.
bool ResolveInFolder(const std::filesystem::path& folder, const std::string& relative, std::filesystem::path* out);

// "1.2.3" against "1.10": -1, 0, 1. Missing numbers count as 0; a suffix after the numbers ("-beta") is ignored.
int CompareVersions(const std::string& a, const std::string& b);

// What the game lends its plugins. Every member may be empty.
// MP-B 0.1.0: one mod folder, for mods_list.
struct ModEntry {
  std::string folder, id, name, version;
  bool enabled = false, plugin = false, running = false;
};

struct GameServices {
  // A line for the game's log (already prefixed with the plugin's id).
  std::function<void(int level, const std::string& text)> log;
  // Starts a thread that runs `body` (a plugin's task worker). Empty: std::thread. The game gives its own, because
  // a std::thread cannot be made in the Switch build (the SDK's threads are used there).
  std::function<bool(const std::string& name, std::function<void()> body)> start_thread;
  // Music. `file` is the absolute path of a file in the plugin's folder.
  std::function<bool(const std::filesystem::path& file, BnxTrackTags* tags, std::string* error)> track_probe;
  std::function<bool(const std::string& plugin_id, const std::filesystem::path& folder, const BnxMusicChooser* chooser,
                     void* user)>
      music_set_chooser;
  std::function<void()> music_reevaluate;
  std::function<int(int number)> original_enabled;
  std::function<bool(int number, bool enabled)> set_original_enabled;
  // 0.5.1: the player's state (false: no player) and its controls (BNX_MUSIC_*).
  std::function<bool(BnxMusicStatus* out)> music_status;
  std::function<bool(uint32_t action)> music_control;
  // The game's memory.
  std::function<bool(uint32_t address, void* dst, uint32_t size)> guest_read;
  std::function<bool(uint32_t address, const void* src, uint32_t size)> guest_write;
  std::function<uint32_t(uint32_t size)> guest_alloc;
  // Pages.
  std::function<bool(const std::string& plugin_id, const BnxPage* page)> page_register;
  // Is another mod (not a plugin loaded by this host) with this id on? Fills its version. For `requires`.
  std::function<bool(const std::string& mod_id, std::string* version)> mod_present;
  // A plugin's init failed after it registered things: forget its chooser and pages.
  std::function<void(const std::string& plugin_id)> drop;
  // MP-B 0.1.0. text_input: 1 accepted (out set), 0 cancelled, 2 no keyboard here.
  std::function<uint32_t(const std::string& header, const std::string& guide, const std::string& initial,
                         uint32_t max_chars, std::string* out)>
      text_input;
  // The online provider; `owner` is the plugin's BnxHost (NULL online: cleared, if this owner holds it).
  std::function<bool(const void* owner, const BnxOnline* online)> online_set;
  std::function<bool(std::string* name)> player_name;
  std::function<bool(std::vector<ModEntry>* mods)> mods_list;
  std::function<bool(const std::string& plugin_id)> page_open;
  std::function<void(const std::string& plugin_id)> page_close;
  // 2026-12-29: driven controllers and what the game shows (mods/agent).
  std::function<bool(uint32_t user, bool on)> pad_connect;
  std::function<bool(uint32_t user, const BnxPad& pad, uint32_t hold_ms)> pad_set;
  std::function<bool(BnxGameState* out)> game_state;
};

struct PluginStatus {
  std::string folder;   // the mod folder's name
  std::string id, name;
  std::string version;  // the module's own, once loaded; the manifest's before
  bool running = false;
  std::string problem;  // why it is not running (one line), empty when it is
};

class PluginHost {
 public:
  static PluginHost& Get();

  // Before the first Load. `host_version` is the program's ("0.5.0").
  void Configure(std::string host_version, GameServices services);

  // Loads the plugin of one mod folder: manifest, module, descriptor, init. `display` is the folder as the player
  // sees it. False with the reason in the status (Status(folder).problem) and in the log. Never throws; a plugin that
  // cannot be loaded leaves the game as it is without it.
  bool Load(const std::filesystem::path& folder, const std::string& display);

  // Is the plugin with this id running?
  bool Running(const std::string& id) const;
  // Every folder Load was called for, in that order.
  std::vector<PluginStatus> List() const;
  // One folder's (by the mod folder's name); empty id when Load was never called for it.
  PluginStatus Status(const std::string& folder_name) const;

  // At the game's exit: the plugins' tasks are finished, then their shutdown functions called, in reverse order.
  // Their code stays in memory.
  void Shutdown();

 private:
  PluginHost() = default;
};

}  // namespace bnx
