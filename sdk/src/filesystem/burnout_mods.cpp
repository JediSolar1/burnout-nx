/**
 * burnout-nx (2026-11-27): the mod loader. See rex/filesystem/burnout_mods.h for the layout and the rules.
 */

#include <rex/filesystem/burnout_mods.h>
#include <rex/filesystem/mod_rules.h>

#include <algorithm>
#include <cstdio>
#include <mutex>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/filesystem/devices/host_path_device.h>
#include <rex/logging.h>
#include <rex/string/utf8.h>

REXCVAR_DEFINE_BOOL(mods, true, "Filesystem",
                    "Lay the mods that are on in mods/mods.ini over the game's files at start (rex/filesystem/burnout_mods.h). "
                    "false: the game's own files only, whatever mods.ini says.");
REXCVAR_DEFINE_STRING(mods_root, "", "Filesystem",
                      "The mods folder. Empty: mods/ next to the executable (sdmc:/switch/<package>/mods).");

namespace rex::filesystem {

#if defined(__SWITCH__)
void SetReadOnlyGameRoot(const std::filesystem::path& root);  // core/filesystem_posix.cpp (port 203)
#endif

namespace {

constexpr const char* kIniName = "mods.ini";
constexpr const char* kModIniName = "mod.ini";
constexpr const char* kFilesName = "files";
constexpr const char* kReadmeName = "README.txt";

constexpr const char* kIniHeader =
    "# Mods: one line per folder in this mods folder, \"<folder> = on\" or \"<folder> = off\".\n"
    "# The order is the load order: where two mods change the same game file, the one lower in this list wins.\n"
    "# A folder that is not listed is added at the end, off (on when its mod.ini says default = on). A change takes\n"
    "# effect the next time the game starts. Pause > Options > MODS writes this file.\n";

constexpr const char* kReadme =
    "Mods folder\n"
    "===========\n"
    "\n"
    "Each mod is a folder here. Inside it, a \"files\" folder holds the mod's replacements for the game's files, laid\n"
    "out as game_root is:\n"
    "\n"
    "  mods/My Mod/mod.ini               optional, see below\n"
    "  mods/My Mod/files/data/...        replaces (or adds to) game_root/data/...\n"
    "  mods/My Mod/files/tracks/...      replaces (or adds to) game_root/tracks/...\n"
    "\n"
    "Nothing in game_root is changed. A mod that is on has its files read in place of the game's; switched off, the\n"
    "game reads its own again.\n"
    "\n"
    "Switching mods on and off\n"
    "-------------------------\n"
    "In the game: Pause > Options > MODS, A switches the chosen mod Enabled or Disabled. Or edit\n"
    "mods.ini in this folder: one line per mod, \"My Mod = on\" or \"My Mod = off\". Either way the change takes effect\n"
    "the next time the game starts.\n"
    "\n"
    "A new folder dropped in here is listed at the next start, off (unless its mod.ini says default = on). Where two\n"
    "mods change the same file, the one lower in mods.ini wins.\n"
    "\n"
    "mod.ini (optional)\n"
    "------------------\n"
    "  name = My Mod\n"
    "  version = 1.0\n"
    "  author = Someone\n"
    "  description = One line on what it changes.\n"
    "\n"
    "Plugin mods\n"
    "-----------\n"
    "A mod can also be a plugin: code of its own (a module file in its folder) that the game loads at start. Its\n"
    "mod.ini says \"kind = plugin\". The Jukebox is one. A plugin runs with the game's own rights: install only\n"
    "plugins you trust. A plugin that is missing its module, damaged or made for another version of the game is\n"
    "left out (the MODS page says why) and the game runs without it.\n"
    "\n"
    "The log (logs/renut_*.log) lists at each start which mods were loaded and how many files each replaced.\n";

std::string Trim(std::string_view s) {
  const auto a = s.find_first_not_of(" \t\r\n");
  if (a == std::string_view::npos) return {};
  const auto b = s.find_last_not_of(" \t\r\n");
  return std::string(s.substr(a, b - a + 1));
}

bool ReadText(const std::filesystem::path& path, std::string* text) {
  text->clear();
  FILE* f = OpenFile(path, "rb");
  if (!f) return false;
  char buffer[4096];
  size_t n;
  while ((n = std::fread(buffer, 1, sizeof(buffer), f)) > 0) {
    text->append(buffer, n);
    if (text->size() > (1u << 20)) break;  // a text of a megabyte is not one of these files
  }
  std::fclose(f);
  if (text->rfind("\xEF\xBB\xBF", 0) == 0) text->erase(0, 3);  // Notepad's byte order mark
  return true;
}

bool WriteText(const std::filesystem::path& path, const std::string& text) {
  FILE* f = OpenFile(path, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
  return std::fclose(f) == 0 && ok;
}

bool IsDirectory(const std::filesystem::path& path) {
  FileInfo info;
  return GetInfo(path, &info) && info.type == FileInfo::Type::kDirectory;
}

// The mod folders: every folder in the mods folder whose name does not start with a dot.
std::vector<std::string> ModFolders(const std::filesystem::path& root) {
  std::vector<std::string> folders;
  for (const FileInfo& info : ListFiles(root)) {
    if (info.type != FileInfo::Type::kDirectory) continue;
    std::string name = path_to_utf8(info.name);
    if (name.empty() || name[0] == '.') continue;
    folders.push_back(std::move(name));
  }
  return folders;
}

void ReadModIni(const std::filesystem::path& folder, ModInfo* mod) {
  std::string text;
  if (!ReadText(folder / kModIniName, &text)) return;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = Trim(std::string_view(text).substr(at, end - at));
    at = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = rex::string::utf8_lower_ascii(Trim(std::string_view(line).substr(0, eq)));
    std::string value = Trim(std::string_view(line).substr(eq + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
    if (value.size() > 400) value.resize(400);
    if (key == "name" && !value.empty()) mod->name = value;
    else if (key == "version") mod->version = value;
    else if (key == "author") mod->author = value;
    else if (key == "description") mod->description = value;
    else if (key == "id" && !value.empty()) mod->id = rex::string::utf8_lower_ascii(value);
    else if (key == "kind") {
      const std::string kind = rex::string::utf8_lower_ascii(value);
      mod->plugin = kind == "plugin";
      mod->code = mod->plugin || kind == "code";
    } else if (key == "menu_label") {
      // Upper case letters, digits and spaces only (the game's menu font), 18 characters at most.
      std::string label;
      for (char c : value) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ') label += c;
      }
      if (label.size() > 18) label.resize(18);
      mod->menu_label = Trim(label);
    }
    else if (key == "default") mod->default_on = rex::string::utf8_lower_ascii(value) == "on";
    else if (key == "requires") {
      size_t from = 0;
      while (from <= value.size()) {
        size_t comma = value.find(',', from);
        if (comma == std::string::npos) comma = value.size();
        // 0.5.0: "id >= 1.2" is allowed; the version part is the plugin host's to check (plugins/host), the id is
        // what this loader goes by.
        std::string_view one = std::string_view(value).substr(from, comma - from);
        one = one.substr(0, one.find(">="));
        const std::string need = rex::string::utf8_lower_ascii(Trim(one));
        if (!need.empty()) mod->needs.push_back(need);
        from = comma + 1;
      }
    }
  }
}

// A mod's manifest: mod.ini, or the folder's name for what it leaves out. A damaged file gives what it can.
ModInfo ReadMod(const std::filesystem::path& root, const std::string& folder) {
  ModInfo mod;
  mod.folder = folder;
  mod.name = folder;
  ReadModIni(root / to_path(folder), &mod);
  if (mod.id.empty()) mod.id = rex::string::utf8_lower_ascii(folder);
  return mod;
}

// What ApplyMods did at this start, for ListMods (the game menu).
struct Ran {
  std::string folder;
  uint32_t replaced = 0, added = 0;
};
std::mutex g_ran_mutex;
std::vector<Ran> g_ran;
std::vector<std::pair<std::string, std::string>> g_problems;  // folder, why it was not loaded

}  // namespace

std::vector<ModsIniLine> ParseModsIni(const std::string& text) {
  std::vector<ModsIniLine> lines;
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = Trim(std::string_view(text).substr(at, end - at));
    at = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') continue;
    // The last '=': a folder's name may hold one. A line with none is a folder that is on.
    ModsIniLine entry;
    const size_t eq = line.rfind('=');
    if (eq == std::string::npos) {
      entry.folder = line;
    } else {
      entry.folder = Trim(std::string_view(line).substr(0, eq));
      const std::string state = rex::string::utf8_lower_ascii(Trim(std::string_view(line).substr(eq + 1)));
      entry.enabled = !(state == "off" || state == "false" || state == "0" || state == "no" || state == "disabled");
    }
    if (entry.folder.empty()) continue;
    const bool again = std::any_of(lines.begin(), lines.end(), [&](const ModsIniLine& l) {
      return rex::string::utf8_equal_case(l.folder, entry.folder);
    });
    if (!again) lines.push_back(std::move(entry));  // a folder listed twice: its first line
  }
  return lines;
}

std::string WriteModsIni(const std::vector<ModsIniLine>& lines) {
  std::string text = kIniHeader;
  text += '\n';
  for (const ModsIniLine& line : lines) {
    text += line.folder;
    text += line.enabled ? " = on\n" : " = off\n";
  }
  return text;
}

std::vector<ModsIniLine> MergeModsIni(const std::vector<ModsIniLine>& ini, std::vector<std::string> folders,
                                     const std::function<bool(const std::string&)>& default_on) {
  std::vector<ModsIniLine> merged;
  for (const ModsIniLine& line : ini) {
    const auto it = std::find_if(folders.begin(), folders.end(), [&](const std::string& folder) {
      return rex::string::utf8_equal_case(folder, line.folder);
    });
    if (it == folders.end()) continue;  // listed, but its folder is gone
    merged.push_back({*it, line.enabled});  // the folder's own spelling
    folders.erase(it);
  }
  std::sort(folders.begin(), folders.end(), [](const std::string& a, const std::string& b) {
    return rex::string::utf8_lower_ascii(a) < rex::string::utf8_lower_ascii(b);
  });
  for (std::string& folder : folders) {
    const bool on = default_on ? default_on(folder) : true;
    merged.push_back({std::move(folder), on});
  }
  return merged;
}

std::filesystem::path ModsRoot() {
  const std::string given = REXCVAR_GET(mods_root);
  if (!given.empty()) return to_path(given);
  const auto folder = GetExecutableFolder();
  return folder.empty() ? std::filesystem::path() : folder / "mods";
}

std::vector<ModInfo> ListMods() {
  std::vector<ModInfo> mods;
  const auto root = ModsRoot();
  if (root.empty() || !IsDirectory(root)) return mods;
  std::string text;
  ReadText(root / kIniName, &text);
  std::vector<Ran> ran;
  std::vector<std::pair<std::string, std::string>> problems;
  {
    std::lock_guard lock(g_ran_mutex);
    ran = g_ran;
    problems = g_problems;
  }
  const auto default_on = [&](const std::string& folder) { return ReadMod(root, folder).default_on; };
  for (const ModsIniLine& line : MergeModsIni(ParseModsIni(text), ModFolders(root), default_on)) {
    ModInfo mod = ReadMod(root, line.folder);
    mod.enabled = line.enabled;
    for (const Ran& r : ran) {
      if (r.folder == mod.folder) {
        mod.running = true;
        mod.replaced = r.replaced;
        mod.added = r.added;
      }
    }
    for (const auto& [folder, why] : problems)
      if (folder == mod.folder) mod.problem = why;
    mods.push_back(std::move(mod));
  }
  return mods;
}

bool SaveMods(const std::vector<ModInfo>& mods) {
  const auto root = ModsRoot();
  if (root.empty()) return false;
  std::vector<ModsIniLine> lines;
  for (const ModInfo& mod : mods) lines.push_back({mod.folder, mod.enabled});
  return WriteText(root / kIniName, WriteModsIni(lines));
}

void ApplyMods(HostPathDevice* game_device) {
  const auto root = ModsRoot();
  if (!game_device || root.empty()) return;
  if (!IsDirectory(root)) {
    // The folder and its page, so a player finds where mods go. A failure here only means there are no mods.
    std::error_code ec;
    std::filesystem::create_directories(root, ec);
    if (ec || !IsDirectory(root)) {
      REXFS_INFO("[mods] no mods folder at {} (not created: {})", path_to_utf8(root), ec.message());
      return;
    }
    WriteText(root / kReadmeName, kReadme);
    WriteText(root / kIniName, WriteModsIni({}));
    REXFS_INFO("[mods] {} created: no mods", path_to_utf8(root));
    return;
  }

  std::string text;
  const bool had_ini = ReadText(root / kIniName, &text);
  const std::vector<ModsIniLine> listed = ParseModsIni(text);
  const auto default_on = [&](const std::string& folder) { return ReadMod(root, folder).default_on; };
  const std::vector<ModsIniLine> lines = MergeModsIni(listed, ModFolders(root), default_on);
  // mods.ini follows the folders: a new mod's line is added (on), a removed one's dropped.
  const bool same = had_ini && listed.size() == lines.size() &&
                    std::equal(listed.begin(), listed.end(), lines.begin(), [](const ModsIniLine& a, const ModsIniLine& b) {
                      return a.folder == b.folder && a.enabled == b.enabled;
                    });
  if (!same && !WriteText(root / kIniName, WriteModsIni(lines))) {
    REXFS_WARN("[mods] {} could not be written", path_to_utf8(root / kIniName));
  }
  FileInfo readme;
  if (!GetInfo(root / kReadmeName, &readme)) WriteText(root / kReadmeName, kReadme);

  if (lines.empty()) {
    REXFS_INFO("[mods] {}: no mods", path_to_utf8(root));
    return;
  }
  if (!REXCVAR_GET(mods)) {
    REXFS_INFO("[mods] {} mod folder(s), none loaded: the mods key is false", lines.size());
    return;
  }
#if defined(__SWITCH__)
  SetReadOnlyGameRoot(root);  // port 203: a mod's files are read as the game's are, a descriptor per handle
#endif

  // The top of a mod laid out from its own folder: these are the mod's, not the game's.
  const std::vector<std::string> not_game = {kModIniName, "readme.txt", "readme.md", "readme", "license.txt", "license"};
  // 0.4.0: the mods that load: on, and every mod they need loading too (repeated until nothing changes, so the
  // order of the lines does not matter for dependencies).
  std::vector<ModInfo> infos;
  for (const ModsIniLine& line : lines) {
    infos.push_back(ReadMod(root, line.folder));
    infos.back().enabled = line.enabled;
  }
  std::vector<std::string> loading;
  for (const ModInfo& m : infos)
    if (m.enabled) loading.push_back(m.id);
  std::vector<std::pair<std::string, std::string>> problems;
  for (bool changed = true; changed;) {
    changed = false;
    for (const ModInfo& m : infos) {
      if (std::find(loading.begin(), loading.end(), m.id) == loading.end()) continue;
      std::string missing;
      ModRule rule{m.id, m.name, m.needs, true};
      if (!ModNeedsMet(rule, loading, &missing)) {
        loading.erase(std::find(loading.begin(), loading.end(), m.id));
        problems.push_back({m.folder, "it needs \"" + missing + "\", which is not on or not installed"});
        REXFS_WARN("[mods] not loaded: {} needs \"{}\", which is not on or not installed", m.folder, missing);
        changed = true;
      }
    }
  }
  uint32_t loaded = 0;
  std::vector<Ran> ran;
  for (const ModInfo& info : infos) {
    const ModsIniLine line{info.folder, info.enabled};
    if (!line.enabled) {
      REXFS_INFO("[mods] off: {}", line.folder);
      continue;
    }
    if (std::find(loading.begin(), loading.end(), info.id) == loading.end()) continue;  // a need not met
    if (info.code) {  // code, not files: started by the program (see its own log lines), nothing laid over
      REXFS_INFO("[mods] on:  {} ({})", line.folder,
                 info.plugin ? "a plugin: its module is loaded next" : "kind = code; its folder holds its data");
      ran.push_back({line.folder, 0, 0});
      ++loaded;
      continue;
    }
    const auto folder = root / to_path(line.folder);
    const auto files = folder / kFilesName;
    const bool has_files = IsDirectory(files);
    const HostPathDevice::OverlayCount count =
        has_files ? game_device->Overlay(files, {}) : game_device->Overlay(folder, not_game);
    REXFS_INFO("[mods] on:  {} ({} game file(s) replaced, {} added{})", line.folder, count.replaced, count.added,
               count.replaced + count.added ? "" : has_files ? ": its files folder is empty" : ": it has no files");
    ran.push_back({line.folder, count.replaced, count.added});
    ++loaded;
  }
  REXFS_INFO("[mods] {} of {} mod(s) loaded from {}", loaded, lines.size(), path_to_utf8(root));
  std::lock_guard lock(g_ran_mutex);
  g_ran = std::move(ran);
  g_problems = std::move(problems);
}

bool ModRunning(const std::string& id) {
  const auto root = ModsRoot();
  if (root.empty()) return false;
  std::vector<Ran> ran;
  {
    std::lock_guard lock(g_ran_mutex);
    ran = g_ran;
  }
  for (const Ran& r : ran)
    if (ReadMod(root, r.folder).id == id) return true;
  return false;
}

void ReportModNotRunning(const std::string& folder, const std::string& why) {
  std::lock_guard lock(g_ran_mutex);
  std::erase_if(g_ran, [&](const Ran& r) { return r.folder == folder; });
  std::erase_if(g_problems, [&](const auto& p) { return p.first == folder; });
  g_problems.emplace_back(folder, why);
}

std::filesystem::path ModFolder(const std::string& id) {
  const auto root = ModsRoot();
  if (root.empty() || !IsDirectory(root)) return {};
  for (const std::string& folder : ModFolders(root))
    if (ReadMod(root, folder).id == id) return root / to_path(folder);
  return {};
}

}  // namespace rex::filesystem

namespace rex::filesystem {
namespace {
GeneratedFiles g_generated = nullptr;
}  // namespace

void SetGeneratedFiles(GeneratedFiles make) { g_generated = make; }

void ApplyGeneratedFiles(HostPathDevice* game_device) {
  if (!g_generated || !game_device) return;
  const std::filesystem::path folder = g_generated(game_device);
  if (folder.empty() || !IsDirectory(folder)) return;
#if defined(__SWITCH__)
  SetReadOnlyGameRoot(folder);  // read as the game's files are, a descriptor per handle
#endif
  const HostPathDevice::OverlayCount count = game_device->Overlay(folder, {});
  REXFS_INFO("[mods] generated files laid over the game's: {} replaced, {} added ({})", count.replaced, count.added,
             path_to_utf8(folder));
}

}  // namespace rex::filesystem
