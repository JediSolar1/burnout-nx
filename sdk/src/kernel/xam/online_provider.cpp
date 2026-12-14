// burnout-nx MP-B (2026-12-06): see rex/kernel/xam/online_provider.h.
#include <rex/kernel/xam/online_provider.h>

#include <algorithm>
#include <atomic>

namespace rex::kernel::xam {

namespace {
std::atomic<const OnlineProvider*> g_provider{nullptr};
}  // namespace

void SetOnlineProvider(const OnlineProvider* provider) {
  g_provider.store(provider, std::memory_order_release);
}

const OnlineProvider* ActiveOnlineProvider() {
  const OnlineProvider* provider = g_provider.load(std::memory_order_acquire);
  if (!provider || !provider->active || !provider->active(provider->user)) {
    return nullptr;
  }
  return provider;
}

namespace {
std::atomic<FriendsUiHandler> g_friends_ui{nullptr};
std::atomic<uint32_t> g_back_presses{0}, g_x_presses{0};
std::atomic<uint16_t> g_first_buttons{0};
}  // namespace

void SetFriendsUiHandler(FriendsUiHandler handler) { g_friends_ui.store(handler, std::memory_order_release); }

bool ShowFriendsUiInstead() {
  const FriendsUiHandler handler = g_friends_ui.load(std::memory_order_acquire);
  return handler && handler();
}

void NoteFirstControllerButtons(uint16_t buttons) {
  const uint16_t was = g_first_buttons.exchange(buttons, std::memory_order_relaxed);
  if ((buttons & 0x2000) && !(was & 0x2000)) g_back_presses.fetch_add(1, std::memory_order_relaxed);
  if ((buttons & 0x4000) && !(was & 0x4000)) g_x_presses.fetch_add(1, std::memory_order_relaxed);
}

uint32_t FirstControllerBackPresses() { return g_back_presses.load(std::memory_order_relaxed); }
uint32_t FirstControllerXPresses() { return g_x_presses.load(std::memory_order_relaxed); }

namespace {
std::atomic<uint32_t> g_inject{0};          // buttons << 16 | reads left
std::atomic<uint32_t> g_inject_changes{0};
}  // namespace
void InjectFirstControllerButtons(uint16_t buttons, uint32_t reads) {
  g_inject.store((uint32_t(buttons) << 16) | std::min<uint32_t>(reads, 0xFFFFu), std::memory_order_relaxed);
  g_inject_changes.fetch_add(1, std::memory_order_relaxed);
}
uint16_t InjectedFirstControllerButtons(uint32_t* changes) {
  uint16_t buttons = 0;
  uint32_t v = g_inject.load(std::memory_order_relaxed);
  while (v & 0xFFFFu) {
    if (g_inject.compare_exchange_weak(v, v - 1, std::memory_order_relaxed)) {
      buttons = uint16_t(v >> 16);
      if ((v & 0xFFFFu) == 1) g_inject_changes.fetch_add(1, std::memory_order_relaxed);  // released after this read
      break;
    }
  }
  if (changes) *changes = g_inject_changes.load(std::memory_order_relaxed);
  return buttons;
}

}  // namespace rex::kernel::xam
