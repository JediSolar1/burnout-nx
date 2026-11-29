// burnout-nx (2026-11-28, the owner: "by default unlock all DLC in game"): the Xbox Live Marketplace cars owned from the
// start (burnout_unlock_dlc_cars, on by default).
//
// How the game gates them (read from the generated code; docs/dlc-cars.md):
// - An 11-entry table at 0x825E70B0 (24 bytes each; the count, 11, is the word at 0x8201173C): +0 the package number,
//   +8 the car's 64-bit name id (HIGHASCAR2S1 and the like: the files pveh/<class>/<region>/Car?S?.*, all on the disc),
//   +16 a byte "owned".
// - sub_821114D0 enumerates the marketplace packages (XamContentCreateEnumerator, content type 2), reads the number at
//   the end of each package's file name, and for a number in the table whose byte is 0 sets it (sub_820FB130 ->
//   sub_820F7978) and shows the "new car" message. The port has no packages, so nothing is ever set.
// - The bytes are loaded from the player file (sub_820FB200: profile +4608 + i), cleared for a new player file
//   (sub_820FED78) and saved with it (sub_820FFCA0).
// - sub_821004B0 rebuilds the garage from them (for each owned entry, the car's slot in the profile's car list), and the
//   car pickers read them directly (sub_820A5D98: "is this DLC car owned", sub_822D2770: how many are owned).
//
// So the unlock is the state the game reaches once it has found every package: every byte set, after a load, after a
// reset and before each garage rebuild. The cars appear in the garage without the "new car" message. The game saves the
// bytes in the player file like any downloaded car: a player file saved with this on keeps the cars when it is turned
// off, as it would on the Xbox 360 after deleting the packages.

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc/func.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

REXCVAR_DEFINE_BOOL(burnout_unlock_dlc_cars, true, "Burnout/Game",
                    "The 11 Xbox Live Marketplace cars (Alienware, Dolby, Monster, Plantronics, Spike TV, Xbox Live, "
                    "Yellowcard and their variants) owned from the start, as if every package were installed. A player "
                    "file saved with this on keeps them when it is turned off");
REXCVAR_DEFINE_BOOL(burnout_dlc_cars_now, false, "Burnout/Game",
                    "With burnout_unlock_dlc_cars: the marketplace cars can be picked at once in every mode. false (the "
                    "owner's default from 0.2.0): the game's own rule for an installed package, the cars are earned "
                    "in play (in World Tour a marketplace car comes with the car it is a version of, once that car is "
                    "won)");

REX_EXTERN(__imp__sub_820FB200);  // load the owned bytes from the player file (r3: the profile manager)
REX_EXTERN(__imp__sub_820FED78);  // a new player file: everything cleared
REX_EXTERN(__imp__sub_821004B0);  // rebuild the garage's owned cars

namespace {

constexpr uint32_t kTable = 0x825E70B0;  // 11 x 24 bytes
constexpr uint32_t kEntry = 24;
constexpr uint32_t kOwned = 16;          // byte
constexpr uint32_t kCountWord = 0x8201173C;
constexpr uint32_t kEntries = 11;
// The package numbers of this build (title 454107DC, the disc's default.xex): a different executable is left alone.
constexpr uint32_t kPackage[kEntries] = {27, 2041, 12349, 37099, 50099, 92349, 420020, 550007, 700707, 5035985, 6046005};

// A guest address in host memory (the PC's mapping puts 0xE0000000 and above 4 KB further on).
inline const uint8_t *Host(const uint8_t *base, uint32_t va) {
#if REX_PLATFORM_WIN32
  return base + va + (va >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + va;
#endif
}

inline uint8_t *Host(uint8_t *base, uint32_t va) { return const_cast<uint8_t *>(Host(const_cast<const uint8_t *>(base), va)); }

uint32_t Ld32(const uint8_t *base, uint32_t va) {
  uint32_t v;
  std::memcpy(&v, Host(base, va), 4);
  return __builtin_bswap32(v);
}

void St32(uint8_t *base, uint32_t va, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(Host(base, va), &v, 4);
}

bool TableIsThisGames(const uint8_t *base) {
  static const bool ok = [base] {
    bool same = Ld32(base, kCountWord) == kEntries;
    for (uint32_t i = 0; same && i < kEntries; ++i)
      same = Ld32(base, kTable + i * kEntry) == kPackage[i];
    if (!same)
      REXLOG_WARN("[dlc] the marketplace car table is not where this build expects it: burnout_unlock_dlc_cars does "
                  "nothing");
    return same;
  }();
  return ok;
}

void OwnAll(uint8_t *base, const char *where) {
  if (!REXCVAR_GET(burnout_unlock_dlc_cars) || !TableIsThisGames(base))
    return;
  uint32_t newly = 0;
  for (uint32_t i = 0; i < kEntries; ++i) {
    uint8_t &owned = *Host(base, kTable + i * kEntry + kOwned);
    newly += owned == 0;
    owned = 1;
  }
  static std::atomic<bool> said{false};
  if (newly && !said.exchange(true))
    REXLOG_INFO("[dlc] the {} marketplace cars owned (burnout_unlock_dlc_cars, first at {}: {} were not)", kEntries,
                where, newly);
}

}  // namespace

REX_HOOK_RAW(sub_820FB200) {
  __imp__sub_820FB200(ctx, base);
  OwnAll(base, "the player file's load");
}

REX_HOOK_RAW(sub_820FED78) {
  __imp__sub_820FED78(ctx, base);
  OwnAll(base, "a new player file");
}

// After the rebuild, each marketplace car's state byte in the garage: manager +1039 + its slot in the player file's car
// list (profile +2992, up to 150 ids of 8 bytes, 0 ends it); bits 0 and 1 set for a car that can be picked (3, as the
// rebuild writes for a won car). The rebuild gives an owned marketplace car 3 only in two game modes (the mode object
// at 0x828465E0 + 0x73F58 is 0x828465E0 + 0x36138 or + 0x3611C); elsewhere, World Tour among them, only once the car it
// is a version of (LOWRUSCAR2S1 of LOWRUSCAR2B, and so on) is won, or the previous version of it. With
// burnout_dlc_cars_now the cars it left at 0 are given 3, and the rebuild's count of available cars (manager +1020)
// counts them. The states are logged when they change: the check that the game took the cars (-1: not in the list).
REX_HOOK_RAW(sub_821004B0) {
  const uint32_t manager = ctx.r3.u32;
  OwnAll(base, "the garage's rebuild");
  __imp__sub_821004B0(ctx, base);
  if (!REXCVAR_GET(burnout_unlock_dlc_cars) || !TableIsThisGames(base))
    return;
  const uint32_t profile = Ld32(base, manager + 1248);
  if (!profile)
    return;
  const bool now = REXCVAR_GET(burnout_dlc_cars_now);
  uint32_t given = 0;
  std::string states;
  for (uint32_t i = 0; i < kEntries; ++i) {
    uint64_t id;
    std::memcpy(&id, Host(base, kTable + i * kEntry + 8), 8);
    int state = -1;
    for (uint32_t slot = 0; slot < 150; ++slot) {
      uint64_t have;
      std::memcpy(&have, Host(base, profile + 2992 + slot * 8), 8);
      if (!have)
        break;
      if (have == id) {
        uint8_t *byte = Host(base, manager + 1039 + slot);
        if (now && !(*byte & 1)) {
          *byte |= 3;
          ++given;
        }
        state = *byte;
        break;
      }
    }
    states += (i ? " " : "") + std::to_string(state);
  }
  if (given)
    St32(base, manager + 1020, Ld32(base, manager + 1020) + given);
  static std::mutex m;
  static std::string last;
  std::lock_guard lock(m);
  if (states != last) {
    last = states;
    REXLOG_INFO("[dlc] the marketplace cars in the garage: {} ({} made available by burnout_dlc_cars_now)", states,
                given);
  }
}
