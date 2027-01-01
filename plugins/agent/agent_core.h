// The agent plugin's text rules, with no host in them (agent_pads_test.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace agent {

inline std::vector<std::string> Split(const std::string& line) {
  std::vector<std::string> out;
  std::string word;
  for (const char c : line) {
    if (c == ' ' || c == '\t' || c == '\r') {
      if (!word.empty()) out.push_back(word);
      word.clear();
    } else {
      word += c;
    }
  }
  if (!word.empty()) out.push_back(word);
  return out;
}

// "A+START"; "0" is no button.
inline bool ParseButtons(const std::string& text, uint32_t* out) {
  static const struct { const char* name; uint32_t bit; } kNames[] = {
      {"UP", 0x1}, {"DOWN", 0x2}, {"LEFT", 0x4}, {"RIGHT", 0x8}, {"START", 0x10}, {"BACK", 0x20}, {"LS", 0x40}, {"RS", 0x80},
      {"LB", 0x100}, {"RB", 0x200}, {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000}};
  *out = 0;
  if (text == "0") return true;
  size_t at = 0;
  for (;;) {
    const size_t end = text.find('+', at);
    std::string name = text.substr(at, end == std::string::npos ? end : end - at);
    for (char& c : name)
      if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    bool found = false;
    for (const auto& n : kNames)
      if (name == n.name) *out |= n.bit, found = true;
    if (!found) return false;
    if (end == std::string::npos) return true;
    at = end + 1;
  }
}

inline bool ParseInt(const std::string& s, int32_t low, int32_t high, int32_t* out) {
  size_t i = !s.empty() && s[0] == '-' ? 1 : 0;
  if (i == s.size() || s.size() > 10) return false;
  int64_t v = 0;
  for (; i < s.size(); ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    v = v * 10 + (s[i] - '0');
  }
  if (s[0] == '-') v = -v;
  if (v < low || v > high) return false;
  *out = int32_t(v);
  return true;
}

inline bool ParseHex(const std::string& s, uint32_t* out) {
  if (s.empty() || s.size() > 8) return false;
  uint32_t v = 0;
  for (const char c : s) {
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) return false;
    v = v << 4 | uint32_t(d);
  }
  *out = v;
  return true;
}

// A key under 8 characters is never right.
inline bool SameKey(const std::string& a, const std::string& b) {
  if (a.size() != b.size() || a.size() < 8) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < a.size(); ++i) diff = uint8_t(diff | uint8_t(a[i] ^ b[i]));
  return diff == 0;
}

inline std::string IniValue(const std::string& text, const std::string& key) {
  const auto trim = [](std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\r' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
  };
  size_t at = 0;
  while (at < text.size()) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(at, end - at);
    at = end + 1;
    const size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
    if (trim(line.substr(0, eq)) == key) return trim(line.substr(eq + 1));
  }
  return {};
}

// A run's steps: words, any number a line; # starts a remark.
inline std::vector<std::string> Steps(const std::string& text) {
  std::vector<std::string> out;
  size_t at = 0;
  while (at < text.size() && out.size() < 200) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(at, end - at);
    at = end + 1;
    for (auto& w : Split(line.substr(0, line.find('#')))) out.push_back(w);
  }
  return out;
}

}  // namespace agent
