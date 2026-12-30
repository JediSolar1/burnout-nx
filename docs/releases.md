# Releases

Numbered releases are local folders made from one finished Switch build by `tools/make_release.ps1`. They hold the
recompiled game code, so they are never committed, uploaded or attached anywhere; `out/` is ignored by git.

## The two kinds

| Kind | For | What differs |
| --- | --- | --- |
| `debug-beta-X.Y.Z` | Testers who play through the game and send their logs back | Frame-rate counter shown, log files written, the profiler and stack sampling on, a README that lists the files to send |
| `playable-beta-X.Y.Z` | People who only want to play | No log files, no counter, no profiling |

Both kinds of one number are packed from the **same** `renut.stripped.elf`, so a tester's profile describes exactly
the code players run. Only the version text in the NRO and the `renut.toml` beside it differ.

## Names from 0.1.0 on (the owner's word, 2026-11-27)

| Name | Made from | For |
| --- | --- | --- |
| `release-candidate-X.Y.Z` | The everyday build (`app/out/switch`), packed with `-Kind playable` | Players: no log files, no counter, no profiling |
| `debug-beta-X.Y.Z` | The PGO recording build (`app/out/switch-pgo-gen`, `-DBANJO_PGO=generate -DBANJO_SWITCH_LTO=ON`), packed with `-Kind debug` | The owner's training session: it runs slowly by design; HOME writes `pgo/banjo_pgo_<N>.stream` on the card, which feeds the next optimised build |

So from 0.1.0 the two releases of one number are **not** the same machine code: the recording build carries the
profile counters. The 0.0.x pairs below followed the older table above.

## Numbering (the owner's rule, 2026-11-27)

`X.Y.Z`, the same number for both kinds of one release:

| Part | Raised for | Example |
| --- | --- | --- |
| `Z` (0.0.**1**) | Minor changes: a fix, a speed-up, a retrained profile, a settings change | 0.0.1 to 0.0.2 |
| `Y` (0.**1**.0) | Major additions and release candidates: a new feature a player would name (the mod loader, single events), or a build proposed as final | 0.0.7 to 0.1.0 |
| `X` (**1**.0.0) | The full release | 0.9.x to 1.0.0 |

Raising a part sets the parts to its right to zero. A number is used once: `make_release.ps1` refuses a name that
exists, so a mistake is fixed by the next number, never by replacing a release. "beta" stays in the name until 1.0.0.

## Making one

1. Finish the build the release is made from. For a release meant for others that is the profile-guided build
   (`app/out/switch-pgo-use`): see `building.md` for the instrumented build, the training and the merge.
2. Check it: the guard build of the same source in the emulator (0 differences), then the release build on a console
   over the reference route (`testing.md`).
3. Both kinds, with the same number:

   ```
   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -Name debug-beta-0.0.1 -Kind debug -Build app\out\switch-pgo-use -Notes "..."
   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -Name playable-beta-0.0.1 -Kind playable -Build app\out\switch-pgo-use -Notes "..."
   ```

   Each writes `out/releases/<name>/` (`switch/burnout-nx/` to copy to the SD card, `README.txt`,
   `RELEASE_INFO.txt` with the commit and the SHA-256) and a shortcut `Burnout NX - <name>.lnk` in the folder above
   the repository.
4. Add a line to the table below and to `burnout-progress.md`.

A release holds no game files. Its README tells the user to put their own extracted copy in `game_root`.

## Releases made

| Number | Date | Source | What it is |
| --- | --- | --- | --- |
| 0.0.1 (debug-beta, playable-beta) | 2026-11-27 | `main` `178b9556`, `app/out/switch-pgo-use`, PGO cycle 2; stripped ELF SHA-256 `A06A4CA3...` | The first numbered pair: native movie decode, the sky and keyboard fixes, the bind fast paths, a profile trained on split screen and World Tour. Made before this exact code had run on a console; the console check is recorded in `burnout-progress.md` |
| 0.1.0 (release-candidate) | 2026-11-27 | branch `claude/base-sync-393` `de3f6d85`, `app/out/switch` (everyday, no PGO); NRO SHA-256 `12AFCA0A...`, stripped ELF `DE721791...`; archive b016 | The base's ports 284 to 393 on top of 0.0.1. PC race with the copy guard and the emulator run of the guard build of the same source: 0 differences. Not run on a console when made |
| 0.1.0 (debug-beta) | 2026-11-28 | the same commit `de3f6d85`, `app/out/switch-pgo-gen` (PGO recording build, LTO); NRO SHA-256 `CD44E4C4...`, stripped ELF `D5DFF49C...`; archive b017 | The recording build for PGO cycle 3. Slow by design. HOME writes the `pgo/` streams. Not run anywhere when made |
| 0.2.0 (release-candidate) | 2026-11-28 | branch `claude/dlc-unlock` `4f713c1b`, `app/out/switch` (everyday, no PGO); NRO SHA-256 `1F998BCC...`; archive b021 | The marketplace (DLC) cars: every package counts as installed and the cars are earned in play by the game's own rule (`burnout_unlock_dlc_cars` on, `burnout_dlc_cars_now` off; docs/dlc-cars.md). The hooks checked on the PC. Not run on a console when made |
| 0.2.0 (debug-beta) | 2026-11-28 | the same commit `4f713c1b`, `app/out/switch-pgo-gen` (PGO recording build, LTO); NRO SHA-256 `AFAD3DBD...`, stripped ELF `5BDD19A4...`; archive b022 | The recording build of the same source, for PGO cycle 3. Slow by design. HOME writes the `pgo/` streams. Not run anywhere when made |
| 0.3.0 (release-candidate) | 2026-11-28 | branch `claude/project-thread-3ax5bd` `6b9d1a6c` (on `claude/dlc-unlock`), `app/out/switch` (everyday, no PGO); NRO SHA-256 `F36E9E4E...`, stripped ELF `D31987F9...`; archive b023 | The EA Trax soundtrack heard: the game's XMP title playlists read, decoded (WMA 2) and played (`xmp_title_playback`, known-issues 11). 0.2.0's settings and DLC cars unchanged. Music checked on the PC race route (0 error lines). Not run on a console when made. **Withdrawn:** crashes on the Switch after choosing a player file (the music loader used `std::thread`, which libnx does not support) and had no WMA decoder there; use 0.3.1 |
| 0.3.1 (debug-beta) | 2026-11-28 | branch `claude/project-thread-3ax5bd` `feab3ed7`, `app/out/switch` (everyday, no PGO, logs on); NRO SHA-256 `131D7455...`, stripped ELF `346D6F10...`; archive b024 | 0.3.0's fixes for the Switch: the song loader on an SDK thread (`rex::thread::Thread`), FFmpeg's WMA 1/2 decoders built for the Switch. Ryujinx: no crash, music playing. Console (2026-11-28): past the player file into a race, `35.wma` loaded in 429 ms, 14 minutes, no crash |
| 0.3.1 (release-candidate) | 2026-11-28 | the same commit and build `feab3ed7` (same stripped ELF `346D6F10...`); NRO SHA-256 `C9BB6579...`; archive b024 | The everyday release of debug-beta-0.3.1's code: the EA Trax soundtrack plays on the Switch. 0.2.0's settings and DLC cars unchanged |
| 0.3.2 (debug-beta) | 2026-11-28 | branch `claude/project-thread-awetfw` `b7b7083b`, `app/out/switch-guard` (guard build, logs on); NRO SHA-256 `9917B4FD...`, stripped ELF `9CEE4794...`; archive b025 | The matte car paint and black windows fixed (known-issues 15): the reflection cube (`CreateTexture` type 5, this XDK's cube) made as a cube. PC: glossy paint, reflecting windows. Ryujinx: race reached, 0 errors. Console (2026-11-28, `renut_040`): the fix's log line, races reached, 8.5 minutes, 0 errors |
| 0.3.2 (release-candidate) | 2026-11-28 | the same commit `b7b7083b`, `app/out/switch` (everyday, no PGO); NRO SHA-256 `D9C691DF...`, stripped ELF `9554E532...`; archive b026 | The everyday release of debug-beta-0.3.2's source: glossy car paint and reflecting windows. The EA Trax soundtrack, 0.2.0's settings and DLC cars unchanged. Not itself run on a console when made |
| 0.3.3 (debug-beta) | 2026-11-29 | branch `claude/eatrax-033` `1a6ed253`, `app/out/switch-guard` (guard build, logs on); NRO SHA-256 `E483FFC6...`, stripped ELF `C09CD574...`; archive b027 | EA Trax as the game means it (known-issues 11): the title in control of the music (in-race song banner, the song paused in the pause menu), state notices only on a real change, a missing song skipped after 2 to 60 s, playlists found by storage, every song logged. Host test, PC runs `trax_pc1` / `trax_missing1`, Ryujinx `emu_trax1` (songs rotate, pause and continue paired, 0 errors). Not run on a console when made |
| 0.3.3 (release-candidate) | 2026-11-29 | the same commit `1a6ed253`, `app/out/switch` (everyday, no PGO); NRO SHA-256 `3E75BB69...`, stripped ELF `86E348FE...`; archive b028 | The everyday release of debug-beta-0.3.3's source. Car paint, 0.2.0's settings and DLC cars unchanged. Not run on a console when made. **Known fault (found 2026-11-30): MUSIC VOLUME is greyed out in Pause > Options** (its XMPGetPlaybackController 1); fixed in 0.4.0 |
| 0.4.0 (debug-beta) | 2026-11-30 | branch `claude/jukebox-040` `5a7b6b1c` (on 0.3.3 `1a6ed253`, on PR 22 `e4e698a9`), `app/out/switch-guard` (guard build, logs on); NRO SHA-256 `C7D53401...`, stripped ELF `8DC90D75...`; archive b029 | **The Jukebox mod and the MODS menu.** Pause > Options gets JUKEBOX (PLAYBACK NORMAL / SHUFFLE / CUSTOM TRACKS / ALL MUSIC, song switches, own FLAC and WAV songs from `mods/jukebox/custom_tracks`) and MODS (enable or disable mods for the next start, with dependencies). The package holds `mods/jukebox/` (manifest, README, `tools/convert_tracks.py`; no songs). MUSIC VOLUME selectable again (0.3.3's controller change reverted). Host tests, PC runs and Ryujinx (FLAC and WAV played on the Switch build). Not run on a console when made |
| 0.4.0 (release-candidate) | 2026-11-30 | the same commit `5a7b6b1c`, `app/out/switch` (everyday, no PGO); NRO SHA-256 `B80D6D16...`, stripped ELF `24342B32...`; archive b030 | The everyday release of debug-beta-0.4.0's source, with the same `mods/jukebox/` folder. Not run anywhere when made |
| 0.4.1 (debug-beta) | 2026-11-30 | branch `claude/jukebox-040` `8d3e3edf`, `app/out/switch-guard` (guard build, logs on); NRO SHA-256 `91F389E3...`, stripped ELF `5663857B...`; archive b031 | **Fixes 0.4.0's crash on the second Pause > Options** (with the Jukebox on or off). Pause > Options gets EXTERNAL SETTINGS and ACHIEVEMENTS (the game menu on that tab), Driver Details > Settings too. The JUKEBOX and MODS pages hide the game's menu under them and use the game's own A, B and LT icons; LT (ZL) steps PLAYBACK. Patched menus regenerated only when their stamp changes. PC soak (22 openings), Ryujinx. Not run on a console when made |
| 0.4.1 (release-candidate) | 2026-11-30 | the same commit `8d3e3edf`, `app/out/switch` (everyday, no PGO); NRO SHA-256 `3DB0E91E...`, stripped ELF `2F1F51F1...`; archive b032 | The everyday release of debug-beta-0.4.1's source, with the same `mods/jukebox/` folder. Not run anywhere when made. **Known fault (owner, 2026-11-30): on a card that held 0.4.0's `cache/menu_patch` the game's own menus were used (no new rows); fixed in 0.4.2** |
| 0.4.2 (debug-beta) | 2026-11-30 | branch `claude/jukebox-040` `c0693cee`, `app/out/switch-guard`; NRO SHA-256 `08B58D20...`, stripped ELF `604012EE...`; archive b033 | 0.4.1 with the patched-menu cache cleared file by file (on the console `remove_all` left 0.4.0's folder and 0.4.1 fell back to the game's menus). PC and Ryujinx checked starting over a stale cache. Not run on a console when made |
| 0.4.2 (release-candidate) | 2026-11-30 | the same commit `c0693cee`, `app/out/switch` (everyday); NRO SHA-256 `D297578B...`, stripped ELF `2569C49D...`; archive b034 | The everyday release of debug-beta-0.4.2's source, with the same `mods/jukebox/` folder. Not run anywhere when made |
| 0.5.0 (debug-beta) | 2026-12-02 | branch `claude/beta-050` `d6376df1`, `app/out/switch-guard` (guard forms, no PGO, no LTO); NRO SHA-256 `1739CBD2...`, stripped ELF `1C90D801...`; `jukebox.bnx` SHA-256 `480FCB82...` | Plugins (interface 1, host 0.5.0), the Jukebox as the separately built `mods/jukebox/jukebox.bnx`, EA TRAX switches shared with plugins, the ACHIEVEMENTS screen, base ports 394 to 512, the installer in the repository. PC: every plugin case and the switches both ways. Ryujinx: the module loads over a 0.4 install and plays, its page changes the game's switches, the ACHIEVEMENTS tabs are drawn. **Not run on a console when made** |
| 0.5.0 (beta) | 2026-12-02 | the same commit `d6376df1`, `app/out/switch` (everyday, no PGO, no LTO); NRO SHA-256 `D4C2DF91...`, stripped ELF `761F04A9...`; the same `jukebox.bnx` | The owner's name for this release is `beta-0.5.0` (it stands where `release-candidate-X.Y.Z` stood). The everyday build of debug-beta-0.5.0's source with the same `mods/jukebox/` folder. Not run anywhere when made. No shader cache shipped |
| 0.5.1 (debug-beta) | 2026-12-02 | branch `claude/beta-050` `269025e0`, `app/out/switch-guard` (guard forms, no PGO, no LTO); NRO SHA-256 `FCB212DD...`, stripped ELF `F29F4C07...`; `jukebox.bnx` SHA-256 `6421AAB4...` | JUKEBOX and MODS in Driver Details > Settings, the front end's background kept behind the port's pages, the Jukebox page with the game's EA TRAX plate and a player (pause, next, previous, time and length). Plugin interface 1 grown at its end; Jukebox mod 0.5.1 (`host_min = 0.5.1`). PC: rows, pages, return to the row, plugin on and off. Ryujinx: the page over the background, all three buttons with EA TRAX, WAV and FLAC songs, 0 errors. **Not run on a console.** No shader cache shipped |
| 0.5.1 (beta) | 2026-12-02 | the same commit `269025e0`, `app/out/switch` (everyday, no PGO, no LTO); NRO SHA-256 `9469B93F...`, stripped ELF `8B039AC0...`; the same `jukebox.bnx` | The everyday build of debug-beta-0.5.1's source with the same `mods/jukebox/` folder. Not run anywhere when made |
| 0.5.1 (pgo-training) | 2026-12-02 | the same commit `269025e0`, `app/out/switch-pgo-gen` (`-DBANJO_PGO=generate -DBANJO_SWITCH_LTO=ON`, copies in place); NRO SHA-256 `C7296F49...`, stripped ELF `59D0BCAD...`; the same `jukebox.bnx` | The recording build for PGO cycle 3 on this source, under a name of its own because `debug-beta-0.5.1` is the guard build (as in 0.5.0). Slow by design; writes `pgo/banjo_pgo_<N>.stream` beside the NRO every 2 minutes, at HOME and at exit. Not run anywhere. No source change under `app/` or `sdk/` until the optimised build is made from its profile |
| 0.5.1 (beta, PGO: `beta-0.5.1-pgo6`, the "definitive release" package) | 2026-12-03 | branch `claude/beta-050`, the commit that adds this row (0.5.1 plus an off-by-default diagnostic, `switch_yield_sleep_census`), `app/out/switch-pgo-use` (`-DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON`, copies in place, PGO cycle 5 trained on the console in two Traffic Attack events); NRO SHA-256 `DE4176E8...`, stripped ELF `2260941C...`; the same `jukebox.bnx` | The optimised build. Console, docked, stock clocks, Traffic Attack: about 49 fps mean against about 43 for the everyday build. Its predecessor of the same day (`beta-0.5.1-pgo5`: the same with a thread layout as the default, 51 fps) gave broken sound in one console run and in the emulator, so the layout is off again; **`pgo6` itself has not run on a console**. The local package `definitive-release` adds a warm shader cache from the test console and the Jukebox mod off by default and named "(prototype)". Local only, not published |
| release-0.1.1 | 2026-12-19 | branch `claude/base-sync-948`, the commit that adds this row, `app/out/switch-pgo-use` (`-DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON`, copies in place, trained on the console 2026-12-18); NRO SHA-256 `964F615C...` | Base ports 764 to 948, the CONTROLS screens, per-player settings, the Options hotkey, menus that follow the bindings, the CONFIGURATION notes and reset, the new icon. 360 ICONS. Every new screen seen on the PC; `pgo_profile_check` 0 missing, `fixed_ctx_check` only GCC's `.part` splits. Console (V1), 2026-12-19: started, its menus looked at, 0 errors in the log; the fps were measured with the builds just before it (the same but 360 ICONS and a title line). Published by the owner the same day |
| PR-0.2.0 (test version) | 2026-12-29 | branch `claude/speed-0.2.0` `a0048165`, built on a second PC (`-DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON -DBURNOUT_NX_RELEASE_VERSION=PR-0.2.0`, trained on the console the same night); NRO SHA-256 `5389140A...`, stripped ELF `CA38258D...` | The base at `f06d9eab`, live 360 ICONS and button icons, PGO on this source. Without the new menus. Console (V1, three cores): race and crash event 60 fps, split screen 26 fps, 28 minutes in one session without a crash. Not published |
| release-0.2.0 | 2026-12-29 | branch `claude/revenge-menus` `8594fea3`, built on a second PC (`-DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON -DBURNOUT_TEST_PAGES=OFF`, trained on the console the same evening); NRO SHA-256 `FB40F98F...` | The new menus, LOCALHOST, SAVE CLIP and the split-screen speed put right, reflections in turns (after Xerenge by shipa-2). Console (V1, docked, three cores): race, Road Rage and crash event 60 fps, split-screen Road Rage 31 to 45 and race 39 to 60 fps, 0 errors besides the known shader package line. Guard build of the same source in the emulator: 1,674,806 calls compared, 0 differences. Its shader cache is `release-0.2.0-cache` (828 records, zip SHA-256 `1024D474...`). Not published |
