# The marketplace cars (DLC), owned from the start

The owner's request (2026-11-28): unlock all DLC by default, the seven sponsor cars (Alienware, Dolby, Monster,
Plantronics, Spike TV, Xbox Live, Yellowcard). Done in `app/src/burnout_dlc_unlock.cpp`, behind two keys of
`renut.toml` (the defaults below are 0.2.0's; 2026-11-28 morning both were on):

| Key | Default | What it does |
| --- | --- | --- |
| `burnout_unlock_dlc_cars` | true | Every marketplace car owned, as if every package were installed |
| `burnout_dlc_cars_now` | false | With the first: true makes the cars pickable at once in every mode. false (the owner's choice from 0.2.0: "the DLCs will be obtainable by completing their respective challenges") keeps the game's own rule for an installed package (below): the cars are earned in play |

Turning `burnout_unlock_dlc_cars` off later does not take the cars away from a player file that was saved with it
on: the game stores "owned" in the player file, as it would after a download.

## How the game gates them (read from the generated code)

- **No car data is downloaded.** The 11 cars are on the disc: `pveh/<class>/<region>/Car?S?.*` (for example
  `pveh/high/as/Car2S1.*`). A package only tells the game a car is owned.
- **The table.** 11 entries of 24 bytes at `0x825E70B0` (the count, 11, is the word at `0x8201173C`): +0 the
  package's number, +8 the car's 64-bit name id (the game's 40-character packed names: `HIGHASCAR2S1`,
  `MEDIUSCAR1S2`, ...), +16 a byte, owned.
- **The scan.** `sub_821114D0` enumerates the signed-in player's marketplace content (`XamContentCreateEnumerator`,
  content type 2, up to 11 items), reads the number at the end of each package's file name (`sub_82104DE0`, `atoi`
  of the trailing digits) and, for a number in the table whose byte is 0, sets the byte (`sub_820FB130` ->
  `sub_820F7978`) and shows the new-car message. The port lists no packages, so the bytes stay 0.
- **The player file.** `sub_820FB200` loads the bytes (profile +4608 + i), `sub_820FED78` clears them for a new player
  file, `sub_820FFCA0` saves them.
- **The garage.** `sub_821004B0` rebuilds which cars can be picked: one state byte per car at manager +1039 + its
  slot in the player file's car list (profile +2992, up to 150 ids of 8 bytes); bits 0 and 1 set (3) for a car that
  can be picked. For an owned marketplace car it writes 3 at once only in two game modes (the mode object at
  `0x828465E0 + 0x73F58` equal to `+0x36138` or `+0x3611C`). Elsewhere, World Tour among them, a marketplace car
  becomes 3 only when the car it is a version of (`LOWRUSCAR2S1` of `LOWRUSCAR2B`, and so on) or its previous version
  is already 3. The car pickers also read the owned bytes directly (`sub_820A5D98`, `sub_822D2770`).

## What the port does

- After `sub_820FB200` and `sub_820FED78`, and before `sub_821004B0`: every owned byte set to 1 (the state the
  game reaches once it has found every package; it then shows no new-car message).
- After `sub_821004B0`, with `burnout_dlc_cars_now`: each marketplace car the rebuild left without bit 0 gets 3, and
  the rebuild's count of available cars (manager +1020) counts it.
- The package numbers are checked against the table first (27, 2041, ... 6046005): a different executable is left
  alone with a warning (`[dlc] the marketplace car table is not where this build expects it`).
- Log lines: `[dlc] the 11 marketplace cars owned (...)` once, and `[dlc] the marketplace cars in the garage: ...`
  each time their states change (3 = can be picked, -1 = not in the player file's car list).

The three hooked functions are called directly, so the hook set changed: the full `tools/post_codegen.py` was run
before the Switch build (AGENTS.md, trap 1).

## Checked

- PC (Vulkan, a copy of the test save, which had won 3 cars): `dlc1` and `dlc2` with only the owned bytes: the
  bytes were set, but every marketplace car's garage state stayed 0 in World Tour (the version rule above). `dlc4`
  with `burnout_dlc_cars_now`: states `3 3 3 3 3 3 3 3 3 3 3`, the car select screen showed the Alienware car with
  "CARS WON 14 / 89" (3 + 11) and the race started with it.
- Not checked: the other ten cars one by one on the car select screen, the two modes with the direct rule, a save and
  reload with the keys off.

Side effect to know: the cars count in "CARS WON" and in the game's own completion counts like downloaded cars do.
