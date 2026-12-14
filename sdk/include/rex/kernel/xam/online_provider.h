// burnout-nx MP-B (2026-12-06): an optional online provider for the guest's Xbox Live and XNet calls.
//
// With no provider registered (the default, and always when the multiplayer mod is absent or disabled) every export
// answers exactly as before: no sockets (guest_network decides), loopback XNADDR, no Live sign-in, no service. A
// provider is registered by the host only after the multiplayer plugin has started and the player has chosen to go
// online; it can be cleared again (back to offline) when the player leaves.
//
// The provider is a plain table so that a plugin (static-PIE module, C interface) can fill it.
#pragma once

#include <cstddef>
#include <cstdint>

namespace rex::kernel::xam {

struct OnlineProvider {
  // Is online play active now? false: every hook below is skipped and the offline answers stand.
  bool (*active)(void* user);
  // The lobby server for XOnlineGetServiceInfo (IPv4, network byte order); 0: no service (the offline answer).
  uint32_t (*service_address)(void* user, uint32_t service_id);
  // This console's IPv4 on the LAN (network byte order), for the title's XNADDR; 0: unknown (loopback answered).
  uint32_t (*local_address)(void* user);
  // The online name for player 0 (UTF-8, NUL-terminated, at most size-1 bytes). 0: none (the profile's name stands).
  uint32_t (*online_name)(void* user, char* out, size_t size);
  void* user;
  // MP-B 0.2.0. The lobby directory's TCP port when it is not the title's own (31860); 0 or NULL: the title's.
  uint16_t (*service_port)(void* user) = nullptr;
  // A number that stays the same for this installation's online identity (never an address); 0 or NULL: none, and
  // the identity is made from the online name and the local address as in MP-B 0.1.0.
  uint64_t (*identity)(void* user) = nullptr;
};

// Registers (or, with nullptr, clears) the provider. The table must outlive its registration.
void SetOnlineProvider(const OnlineProvider* provider);

// The provider when one is registered AND active, else nullptr. Cheap; safe from any thread.
const OnlineProvider* ActiveOnlineProvider();

// MP-B 0.3.0: the title's Friends button (XamShowFriendsUI, the online menus' Y). A handler that returns true has
// shown a page of its own instead (the multiplayer mod's server configuration); without one, or when it returns
// false, the call fails as before (there is no friends list). The handler runs on the game's thread: flags only.
using FriendsUiHandler = bool (*)();
void SetFriendsUiHandler(FriendsUiHandler handler);

// MP-B 0.3.0: B and X presses on the first controller as the title reads them (GetState, scripted presses
// included), counted once each time the button goes down. Safe from any thread.
void NoteFirstControllerButtons(uint16_t buttons);
uint32_t FirstControllerBackPresses();
uint32_t FirstControllerXPresses();

// MP-B 0.3.1: a press made for the title on the first controller (the port's online main menu hands its Back to the
// game's own menu under it). `buttons` (XINPUT bits) are added to what the title reads for its next `reads` reads of
// that controller. Any thread. InjectedFirstControllerButtons is the input system's side: the buttons for this read
// (0: none) and a count that changes when a press starts or ends (for the state's packet number).
void InjectFirstControllerButtons(uint16_t buttons, uint32_t reads);
uint16_t InjectedFirstControllerButtons(uint32_t* changes);

}  // namespace rex::kernel::xam
