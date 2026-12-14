# MP-B-0.3.3: MP-B-0.3.2 on the base up to port 732

Host 0.5.10, plugin `multiplayer` 0.3.3. The multiplayer code is MP-B-0.3.2's ([multiplayer-mp-b-032.md](multiplayer-mp-b-032.md));
what is new is the base: `renut_nx_ultimate_base` from port 662 to `a1c2aec3` (ports 663 to 732). How the merge was
done and what was kept as this port's is in [ultimate-sync.md](ultimate-sync.md), the entry of 2026-12-11.

## What the base's ports mean here

- Ports 663-732 are mostly code-generation ideas ("game-code batch 1"), renderer work from other games' ports and
  kernel fixes. Their per-game data (function lists, indirect-call promotions) is another game's and was not taken;
  Burnout's own lists stand.
- New options of ports 728-731 (FXAA, FSR 1, frame generation) are off by default and were not tried on this game.
- One new host shader's hand-written form needs a newer build-time shader tool than this PC has; it is built the
  older way (`RENUT_DEKO3D_HAND_GLSL` off). It belongs to FSR 1, which is off.
- The game menu's code changed in the base. The port's own pages (MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS, the
  plugins' pages, the online menus) were merged with it and retested below.

## Tested (this revision)

**PC** (log only: the PC build does not draw the port's pages):
- the plugin checks, 36 of 36;
- the Jukebox with the owner's two FLAC files in `custom_tracks`: both listed, their tags read (twenty one pilots /
  Navigating / Clancy), "Navigating" played in CUSTOM TRACKS mode with a real signal for 60 s, its page opened
  (run `s02_jukebox`);
- every online menu item with a 6 s stay, the OPTIONS menu's MODS, CONFIGURATION and ACHIEVEMENTS each returning to
  it, INFORMATION and the game's online options (run `s03_items`);
- Burnout Clips opened twice in a row, online both times, no "gamertag has changed" (run `s04_clips`).

**Emulator** (Ryujinx, the Switch guard build):
- both plugins run (jukebox 0.5.2, multiplayer 0.3.3); four custom songs listed; "At the Risk of Feeling Dumb"
  (FLAC) decoded for 80 s with 0 errors and 0 underruns; ONLINE, CONNECT to Tally, the game's login, the online
  main menu, Online Settings, OPTIONS, back to the main menu (run `emu_mpb033_b`);
- a race started with the port's page opened before it; the guard compared 1.5 million calls, 0 differences
  (run `emu_mpb033_c`).

**Not tested:** a console; a race on PC; the base's new options; anything in MP-B-0.3.2's "not tested" lists.
TAKEDOWN CAMERA in a race is still not in the build.
