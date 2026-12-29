// Burnout Clips' store for a lobby inside the game (LOCALHOST): Xerenge's locker.h and locker.cpp
// (https://github.com/shipa-2/Xerenge, rexglue/src/ealobby; GPL-3.0-or-later, credit to its authors) over the plugin
// host's files, with limits that are kept. Written by hand: tools/mp/port_ealobby.py leaves this file alone.
//
// One HTTP request a command: cmd dir lists a persona's files, get sends one, put stores the request's body, del removes
// one. A clip is two files under one name, its body (b4replaybody) and its header (b4replayhead2).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ealobby {

class Locker {
 public:
  // The owner's limits (2026-12-29). Full: a new clip is refused, and nothing that is stored is deleted for it.
  static constexpr uint32_t kMaxClips = 64;                // a player
  static constexpr uint64_t kMaxPlayerBytes = 64ull << 20;  // a player
  static constexpr uint64_t kMaxBytes = 256ull << 20;       // everyone together
  static constexpr uint64_t kKeepFree = 500ull << 20;       // of the card
  static constexpr uint64_t kSecondHalf = 1ull << 20;       // kept for a new clip's other file, so it is not cut in half
  static constexpr size_t kMaxRequest = 8u << 20;           // one file
  static constexpr size_t kMaxListing = 0x6F00;             // the game reads 0x7000 bytes of a list

  Locker(std::string root, std::function<std::string(const std::string&)> persona_for_key,
         std::function<void(const std::string&)> log);

  // Whether the request is whole (headers and body), or too big to go on with.
  static bool Complete(const std::vector<uint8_t>& request);
  std::vector<uint8_t> Handle(const std::vector<uint8_t>& request);

  struct Clip {
    std::string persona;
    std::string name;
    uint64_t downloads = 0;
  };
  std::vector<Clip> Clips() const;  // most fetched first
  uint64_t Bytes() const;

 private:
  struct File {
    std::string pers, name, type, game, attr, desc, date, locs;
    uint64_t size = 0, downloads = 0;
  };
  std::string PathOf(const File& f) const { return root_ + "/" + f.pers + "/" + f.name + "~" + f.type; }
  File* Find(const std::string& pers, const std::string& name, const std::string& type);
  void Load();
  bool WriteMeta(const File& f) const;
  std::string List(const std::string& pers) const;
  const char* Full(const File& f, uint64_t old_size, bool new_file) const;  // why there is no room for it, or null

  std::string root_;
  std::function<std::string(const std::string&)> persona_for_key_;
  std::function<void(const std::string&)> log_;
  std::vector<File> files_;  // what is stored: read once at the start
};

}  // namespace ealobby
