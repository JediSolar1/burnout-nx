// burnout-nx (2026-12-29): controllers driven by a plugin (mods/agent), so that a test needs no second real one.
//
// A pad exists only after Connect. Every input has an end: Set holds a state for hold_ms and then lets go by itself,
// so a client that goes away cannot leave the throttle down. A state is held until the game has read it kMinReads
// times (kMaxExtraMs more at most), so a short press is not missed while the game reads its controllers slowly.
// Standard library only: plugins/agent/agent_pads_test.cpp builds this file as it is.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace rex::input {

struct AgentPadState {
  uint16_t buttons = 0;  // XInput's bits
  uint8_t left_trigger = 0, right_trigger = 0;
  int16_t lx = 0, ly = 0, rx = 0, ry = 0;
  bool operator==(const AgentPadState&) const = default;
};

class AgentPads {
 public:
  static constexpr uint32_t kUsers = 4;
  static constexpr uint32_t kMaxHoldMs = 60000;
  static constexpr uint32_t kMinReads = 2;
  static constexpr uint64_t kMaxExtraMs = 2000;

  // Any thread, no lock: asked at every controller call of the game.
  bool Connected(uint32_t user) const { return user < kUsers && (connected_.load(std::memory_order_relaxed) >> user & 1); }

  bool Connect(uint32_t user, bool on) {
    if (user >= kUsers) return false;
    std::lock_guard lock(mutex_);
    Pad& p = pads_[user];
    p.state = {};
    p.holding = false;
    ++p.packet;
    if (!on) p.reported = 0;
    const uint32_t bit = 1u << user;
    if (on) connected_.fetch_or(bit, std::memory_order_relaxed);
    else connected_.fetch_and(~bit, std::memory_order_relaxed);
    return true;
  }

  bool Set(uint32_t user, const AgentPadState& state, uint32_t hold_ms, uint64_t now) {
    if (!Connected(user)) return false;
    std::lock_guard lock(mutex_);
    Pad& p = pads_[user];
    if (!(p.state == state)) ++p.packet;
    p.state = state;
    p.until = now + std::min(hold_ms, kMaxHoldMs);
    p.reads = 0;
    p.holding = !(state == AgentPadState{});
    return true;
  }

  // The state now. game_read: the game itself reads it (counts towards kMinReads).
  AgentPadState Read(uint32_t user, uint64_t now, bool game_read, uint32_t* packet = nullptr) {
    if (user >= kUsers) return {};
    std::lock_guard lock(mutex_);
    Pad& p = pads_[user];
    Expire(p, now);
    if (game_read && p.holding) ++p.reads;
    if (packet) *packet = p.packet;
    return p.state;
  }

  // Is a state still held? A client waits for "no" before the next press.
  bool Holding(uint32_t user, uint64_t now) {
    if (user >= kUsers) return false;
    std::lock_guard lock(mutex_);
    Expire(pads_[user], now);
    return pads_[user].holding;
  }

  // One key event for each button that changed since the last call. False: none.
  bool NextKey(uint32_t user, uint64_t now, uint16_t* bit, bool* down) {
    if (user >= kUsers) return false;
    std::lock_guard lock(mutex_);
    Pad& p = pads_[user];
    Expire(p, now);
    const uint16_t changed = uint16_t(p.state.buttons ^ p.reported);
    if (!changed) return false;
    *bit = uint16_t(changed & (~changed + 1u));
    *down = (p.state.buttons & *bit) != 0;
    p.reported = uint16_t(p.reported ^ *bit);
    if (*down) ++p.reads;  // a screen that reads key events only has seen it
    return true;
  }

 private:
  struct Pad {
    AgentPadState state;
    uint64_t until = 0;
    uint32_t reads = 0, packet = 1;
    uint16_t reported = 0;
    bool holding = false;
  };
  static void Expire(Pad& p, uint64_t now) {
    if (!p.holding || now < p.until || (p.reads < kMinReads && now < p.until + kMaxExtraMs)) return;
    p.state = {};
    p.holding = false;
    ++p.packet;
  }
  std::mutex mutex_;
  std::array<Pad, kUsers> pads_{};
  std::atomic<uint32_t> connected_{0};
};

// The program's own (input_system.cpp). Any thread.
bool ConnectAgentPad(uint32_t user, bool on);
bool SetAgentPad(uint32_t user, const AgentPadState& state, uint32_t hold_ms);
// Bits 0-3: connected; bits 4-7: a state is still held.
uint32_t AgentPadStatus();

}  // namespace rex::input
