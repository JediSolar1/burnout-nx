#pragma once
/**
 * burnout-nx (2026-11-30, release 0.4.0): the Mods menu's rules, without any file access, so a host test can check
 * them (sdk/tests/mod_rules_test.cpp). See mods.h for the folders and files.
 *
 * - A mod's switch takes effect at the next start. `running` is what this start loaded; `enabled` the next start's.
 * - Dependencies (mod.ini `requires = a, b`, by mod id): a mod cannot be switched on for the next start while a mod it
 *   needs is missing or off for it; a mod cannot be switched off while a mod that needs it stays on. At start, a mod
 *   whose needs are not on is not loaded (and the log says why).
 */

#include <string>
#include <vector>

namespace rex::filesystem {

struct ModRule {
  std::string id;                     // mod.ini's id (the folder's name, lower case, when it gives none)
  std::string name;                   // for the messages
  std::vector<std::string> needs;  // ids (mod.ini `requires`)
  bool enabled = false;               // the next start's switch
};

inline const ModRule* FindModRule(const std::vector<ModRule>& mods, const std::string& id) {
  for (const auto& m : mods)
    if (m.id == id) return &m;
  return nullptr;
}

// May mods[index] be switched to `on` for the next start? When not, *why says what stands in the way, for the page.
inline bool CanSwitchMod(const std::vector<ModRule>& mods, size_t index, bool on, std::string* why) {
  if (index >= mods.size()) return false;
  const ModRule& m = mods[index];
  if (on) {
    for (const auto& need : m.needs) {
      const ModRule* dep = FindModRule(mods, need);
      if (!dep) {
        *why = m.name + " needs \"" + need + "\", which is not installed.";
        return false;
      }
      if (!dep->enabled) {
        *why = m.name + " needs " + dep->name + ": switch " + dep->name + " on first.";
        return false;
      }
    }
    return true;
  }
  for (const auto& other : mods) {
    if (!other.enabled || other.id == m.id) continue;
    for (const auto& need : other.needs) {
      if (need == m.id) {
        *why = other.name + " needs " + m.name + ": switch " + other.name + " off first.";
        return false;
      }
    }
  }
  return true;
}

// At start: may this mod load (every mod it needs is on and loading)? `loading` is filled in load order.
inline bool ModNeedsMet(const ModRule& m, const std::vector<std::string>& loading, std::string* missing) {
  for (const auto& need : m.needs) {
    bool found = false;
    for (const auto& id : loading) found |= id == need;
    if (!found) {
      *missing = need;
      return false;
    }
  }
  return true;
}

}  // namespace rex::filesystem
