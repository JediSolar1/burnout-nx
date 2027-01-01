/**
 * burnout-nx (2026-11-27, the owner: "Make a modloader for this game to easily enable and disable mods ... store mods
 * in switch/burnout-nx/mods"): the mod loader.
 *
 * A mod is a folder under mods/ next to the executable (sdmc:/switch/burnout-nx/mods/<mod>/ on the Switch) that holds
 * replacements for the game's files, laid out as the game folder (game_root) is:
 *
 *   mods/mods.ini                        which mods are on, and their order
 *   mods/<mod>/mod.ini                   optional: name, version, author, description (shown in the game menu)
 *   mods/<mod>/files/data/...            the mod's files, as game_root/data/...
 *
 * (A mod with no files/ folder is taken as laid out from its own folder: mods/<mod>/data/... The mod.ini and any
 * readme at its top are not the game's.)
 *
 * At start, after the game folder is mounted, each mod that is on has its files laid over the game's in the VFS tree
 * (HostPathDevice::Overlay): a file of the same game path replaces the game's, any other is added. Nothing in
 * game_root is touched, so switching a mod off gives the game its own file back. Mods are laid in mods.ini's order:
 * where two change the same file, the one lower in the list wins.
 *
 * mods.ini has one line per mod folder, "<folder> = on" or "<folder> = off". A folder that is not listed is added at
 * the end, off (0.4.0; on when its mod.ini says default = on). Pause > Options > MODS writes it; it can be edited by
 * hand too. The tree is built once, so a change takes effect at the next start.
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace rex::filesystem {

class HostPathDevice;

struct ModInfo {
  std::string folder;       // the mod's folder name under mods/
  std::string name;         // mod.ini's name (the folder's when it has none)
  // 0.4.0: mod.ini's id (the folder's name in lower case when it has none), its "requires" (ids, comma separated),
  // "kind = code" (a mod built into the program: its folder holds its data and is never laid over the game's files)
  // and "default = on" (a new folder of this mod starts on; any other new folder starts off).
  std::string id;
  std::vector<std::string> needs;
  bool code = false;
  // 0.5.0: "kind = plugin" (a mod that brings its own code: a module in its folder, loaded by the program at start,
  // see plugins/README.md). Like a code mod its folder is never laid over the game's files, so `code` is true too.
  // "menu_label = JUKEBOX": the row the program adds to the game's Pause > Options for the plugin's page.
  bool plugin = false;
  std::string menu_label;
  bool default_on = false;
  std::string problem;      // why it was not loaded at this start although it was on (a missing need), else empty
  std::string version, author, description;  // mod.ini's, each may be empty
  bool enabled = true;      // mods.ini: laid over the game's files at the next start
  bool running = false;     // laid over the game's files at this start
  uint32_t replaced = 0;    // when running: the game files it replaced
  uint32_t added = 0;       // when running: the files it added that the game folder does not have
};

// The mods folder: the mods_root key, else mods/ next to the executable.
std::filesystem::path ModsRoot();

// The mods in the folder, in mods.ini's order (unlisted folders after them, by name: off unless default = on).
std::vector<ModInfo> ListMods();

// Writes mods.ini with these mods' order and states. False when the file could not be written.
bool SaveMods(const std::vector<ModInfo>& mods);

// Lays the mods that are on over the game device's tree. Once, at start (Runtime::SetupVfs), before the game runs.
// Creates the mods folder and its README.txt when missing, and brings mods.ini up to date with the folders.
void ApplyMods(HostPathDevice* game_device);

// The text side of mods.ini, with no file access.
struct ModsIniLine {
  std::string folder;
  bool enabled = true;
};
std::vector<ModsIniLine> ParseModsIni(const std::string& text);
std::string WriteModsIni(const std::vector<ModsIniLine>& lines);
// The list for these folders: mods.ini's lines whose folder exists, in its order, then the other folders, on.
// 0.4.0: default_on(folder) gives a new folder's state (none: on, the loader's first rule).
std::vector<ModsIniLine> MergeModsIni(const std::vector<ModsIniLine>& ini, std::vector<std::string> folders,
                                     const std::function<bool(const std::string&)>& default_on = {});

// 0.4.0: whether a mod (by id) was loaded at this start: on in mods.ini, its needs met, and (a files mod) laid over.
bool ModRunning(const std::string& id);
// 0.4.0: files a program makes at start from the game's own (Burnout's menu rows), laid over the game's files after
// the mods, the way a mod's are. The function returns the folder to lay (laid out as game_root), or empty for none.
using GeneratedFiles = std::filesystem::path (*)(HostPathDevice* game_device);
void SetGeneratedFiles(GeneratedFiles make);
// Runtime::SetupVfs, after ApplyMods.
void ApplyGeneratedFiles(HostPathDevice* game_device);

// 0.5.0: a mod that was on turned out not to run (a plugin whose module is missing, damaged or made for another
// version): it is listed as not loaded, with the reason, by ListMods and ModRunning from now on.
void ReportModNotRunning(const std::string& folder, const std::string& why);

// The folder of a mod (by id), empty when it is not installed.
std::filesystem::path ModFolder(const std::string& id);

}  // namespace rex::filesystem
