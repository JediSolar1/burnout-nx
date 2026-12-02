# Mods

The port reads mods from a `mods` folder next to the program: `sdmc:/switch/burnout-nx/mods/` on the Switch, `mods\`
beside `renut.exe` on the PC. The folder, a `README.txt` and an empty `mods.ini` are made at the first start.

## 0.5.0: plugins. The Jukebox is no longer in the program

From 0.5.0 a mod can bring its own code. The sections below this one describe 0.4.x, where the answer to "is this a
plugin system?" was no; that answer has changed. The full description is [plugins/README.md](../plugins/README.md).

| Question | Answer for 0.5.0 |
| --- | --- |
| Is the Jukebox's code compiled into the NRO? | **No.** Its sources moved to `plugins/jukebox/` and are built by themselves into `jukebox.bnx` (Switch) and `jukebox.dll` (PC). The program's own Jukebox files (`app/src/burnout_jukebox.*`, the SDK's `xmp_jukebox.*` and `jukebox_core.h`) were removed. `docs/burnout-progress.md` records the check of the build's outputs for it. |
| What does `mods/jukebox` supply? | `mod.ini` (`kind = plugin`, its id, version, the interface number, the lowest program version, the module's file names), the module, `config/jukebox.ini`, `custom_tracks/`, its README and the conversion tool. |
| What stays in the program? | The plugin host (`plugins/host`, `app/src/burnout_plugins.cpp`), the music player's FLAC / WAV decoder and its "which song next" hook (`XmpChooser`), the EA TRAX switch access (`app/src/burnout_trax.cpp`), and the pages' drawing (`burnout_mod_pages.cpp`). None of them does anything with no plugin loaded. |
| Jukebox folder absent, switched off, module missing, damaged or made for another interface | The program starts and the game's own EA TRAX soundtrack plays. No JUKEBOX row for an absent or switched-off mod. A mod that is on but could not be loaded keeps its row, and its page and the MODS page say why. The log has one `[plugins]` line per case. |
| Switching a plugin on or off | In Pause > Options > MODS as before. It takes effect at the next start: a module is never loaded or unloaded while the game runs. |
| Can a plugin be updated without a new program? | Yes, while it asks for the same interface number (`plugin_abi = 1`) and its `host_min` is not above the program's version. The program can be updated without the plugin on the same terms. A mismatch is refused with a message, never loaded. |
| Dependencies | `requires = id, other >= 1.2` in `mod.ini`. A plugin starts only when each mod it names is running at this start, with at least that version. |
| The EA TRAX switches | The Jukebox's per-song switches for the game's own songs and the game's EA TRAX screen are one set: the game's own switch bytes. See "The EA TRAX switches" in `plugins/README.md`. |

What has and has not been run is in `docs/burnout-progress.md` (2026-12-02). Loading a module on the Switch itself is
not proven until it has run on a console: an emulator run is not a console run.

## 0.4.1: what is in the program, what is in the folder

The owner asked (2026-11-30) what the mod folder actually supplies. The answers, for this release:

| Question | Answer |
| --- | --- |
| Is the Jukebox's code compiled into the NRO? | **Yes.** The player (FLAC/WAV decoding, the queue, the modes), the library scan, the JUKEBOX and MODS pages and the menu patching are all in the program, in every build. |
| Are the game's own files modified? | **No.** Nothing under the game folder is written. The menus the port changes (the in-race Pause > Options and the front end's Driver Details > Settings) are copies made from the player's own `fe/` bundles into `cache/menu_patch/` and laid over the game's at run time, the way a data mod is. |
| What does `mods/jukebox` supply? | Its `mod.ini` (the manifest: `kind = code`, `default = on`), its settings (`config/jukebox.ini`), the player's songs (`custom_tracks/`) and its README and conversion tool. No code. |
| Jukebox enabled | The Jukebox starts: its settings are read, the library scan runs, the JUKEBOX row is in Pause > Options, the soundtrack follows its PLAYBACK mode. |
| Jukebox disabled in `mods.ini`, or its folder absent | Nothing of it starts: no settings read, no scan thread, no song choice (the game's EA Trax play exactly as in 0.3.3, the corrected soundtrack), no JUKEBOX row and no JUKEBOX page. The MODS row and page stay (mod management never depends on an optional mod). EXTERNAL SETTINGS and ACHIEVEMENTS stay. |
| A stale `mods.ini` line (its folder gone) | Dropped at the next start; nothing is loaded for it. |
| Stale cached menu files | `cache/menu_patch.stamp` records the patch version, the rows (so whether the Jukebox was on) and each source bundle's size and time. Any difference empties the folder and makes the files again; a failed or cut-short write leaves no stamp, so the next start makes them again. Files made with the Jukebox on are never laid over a start with it off. |
| With every optional mod off, is anything shared still active? | Yes, and on purpose: the mod loader (reads `mods.ini` and each `mod.ini`), the menu patch (MODS, EXTERNAL SETTINGS, ACHIEVEMENTS rows; its option hook and its menu draw hook), the MODS page and the game menu. The Jukebox's player code is present but not initialised; the XMP layer answers the game exactly as without it. |
| Can a code mod be added by dropping a folder in? | **No.** A code mod's code has to be built into the program; a new one needs a new build. A folder alone can add or replace the game's **data** files (any number of them), and can carry data for a code mod that is already built in (as the Jukebox's songs). |
| So is this a plugin system? | No. It is data replacement plus compiled-in features that a folder switches on and configures. No executable code is ever loaded from the mods folder. |

Everything that matters is in the start log: `[mods] on:` / `off:` per mod, `[jukebox] the Jukebox mod is not loaded at
this start` or `[jukebox] on: mode ...`, and `[menu] patched menus up to date` or `[menu] menus patched (version 3)`.

## 0.4.1: the rows in the game's menus

- **Pause → Options** (in a race): EFFECTS VOLUME, MUSIC VOLUME, then JUKEBOX (only while the Jukebox runs), MODS,
  EXTERNAL SETTINGS, ACHIEVEMENTS. The game's two volume rows move up a little to make room above the prompts.
- **Driver Details → Settings** (front end): EXTERNAL SETTINGS and ACHIEVEMENTS under MUSIC VOLUME (in AUDIO OUTPUT's place: the screen hides that row on this platform).
- EXTERNAL SETTINGS opens the port's game menu on its Settings tab; ACHIEVEMENTS on its Achievements tab. B (or +)
  closes it and the game's menu is back with the same row chosen. The game stays paused throughout.
- While the JUKEBOX or MODS page, or the game menu opened from one of these rows, is up, the game's menus are not
  drawn under it (0.4.0 drew the pages over the Options screen).
- **0.4.0's second-Options crash** (fixed in 0.4.1): the patched pause menu broke an ordering rule of the game's
  menu loader, so the menu loaded once and crashed on its second load, whatever mods were on. See
  `docs/burnout-notes.md`, "0.4.1: the second Options crash". `tools/apt_check.py` checks a bundle for it.

## 0.4.0: the MODS page, manifests, code mods, dependencies

- **In the game:** **Pause → Options → MODS** (a row the port adds to the game's own options menu, always there,
  whatever mods are on). Each mod shows its state in this run (LOADED, OFF, NOT LOADED with the reason) and its
  setting for the next start (ENABLED / DISABLED). A changes the setting and saves `mods.ini` at once; "RESTART
  REQUIRED - CHANGES APPLY NEXT BOOT" shows while a setting differs from the run. Changing it back before a restart
  cancels the change. Nothing is loaded or unloaded while the game runs.
- **mod.ini keys (all optional):** `name`, `version`, `author`, `description` as before; `id` (a stable id, the
  folder's name in lower case when missing); `requires = id1, id2` (mods this one needs); `kind = code` (a mod built
  into the program, like the Jukebox: its folder holds its settings and data and is never laid over the game's files);
  `default = on` (see below). Unknown keys and damaged lines are ignored; a damaged `mods.ini` gives what it can and
  is rewritten.
- **Defaults:** a mod folder that `mods.ini` does not list yet starts **off**, unless its `mod.ini` says
  `default = on` (the Jukebox's does). (Before 0.4.0, PR 14's loader switched every new folder on.)
- **Dependencies:** a mod cannot be switched on while a mod it requires is missing or off, nor off while a mod that
  requires it stays on; the page says which mod stands in the way. At start, a mod whose needs are not loaded is not
  loaded either, and the log says why (`sdk/include/rex/filesystem/mod_rules.h`, host test
  `sdk/tests/mod_rules_test.cpp`).
- **Disabled mods** are read only for their `mod.ini`: no file of theirs is laid over the game's and no code of a
  code mod starts. With every optional mod off the game runs as without mods; the MODS row stays.
- **Generated files:** the port itself lays the patched menus (made from the player's own `fe/InGame*.bin` and
  `fe/FeMain.bin` into `cache/menu_patch/`; since 0.4.1 only when their stamp differs) over the game's files after the
  mods (`rex::filesystem::SetGeneratedFiles`, `app/src/burnout_menu_patch.cpp`).

## What a mod is

A folder holding replacements for the game's files, laid out as `game_root` is:

```
mods/
  mods.ini                     which mods are on, and their order
  README.txt                   this page, in short
  My Mod/
    mod.ini                    optional: name, version, author, description
    files/
      data/...                 read in place of game_root/data/...
      tracks/...               read in place of game_root/tracks/...
```

A file with the same game path as one of the game's is read in its place; any other file is added. Names are compared
without case, as the game's are. Nothing in `game_root` is written or moved, so a mod that is switched off leaves the
game exactly as it was. A mod with no `files` folder is taken as laid out from its own folder (`My Mod/data/...`); its
`mod.ini`, readme and licence at the top are not given to the game.

The re-encoded forms the game folder accepts work in a mod too: `NAME.lz4b`, `NAME.hevc`, `NAME.xmo`, `NAME.xmop` and
`NAME.opcm` answer for `NAME`.

`mod.ini`, all four lines optional:

```
name = My Mod
version = 1.0
author = Someone
description = One line on what it changes.
```

## Switching mods on and off

- **In the game:** Pause → Options → **MODS** (0.4.0 and later): choose a mod and press A. The page shows what is
  loaded now and what the next start will load.
- **By hand:** edit `mods/mods.ini`. One line per mod folder:

  ```
  My Mod = on
  Another Mod = off
  ```

Either way the change takes effect at the next start: the game's file tree is built once, when the game folder is
mounted. A folder newly copied into `mods` is added to `mods.ini` at the next start, on. A line whose folder is gone is
dropped.

**Order.** Mods are laid over the game in `mods.ini`'s order. Where two mods change the same file, the one lower in the
list wins. Reorder the lines to change it.

**Everything off at once:** `mods = false` in `renut.toml` loads the game's own files whatever `mods.ini` says.
`mods_root = "path"` reads the mods from another folder.

## What the log says

Each start writes to `logs/renut_*.log`:

```
[mods] on:  My Mod (12 game file(s) replaced, 3 added)
[mods] off: Another Mod
[mods] 1 of 2 mod(s) loaded from sdmc:/switch/burnout-nx/mods
```

## How it works

`rex::filesystem::ApplyMods` (`sdk/src/filesystem/mods.cpp`) runs in `Runtime::SetupVfs` after the game folder's
device is initialised and before it is registered. For each mod that is on it calls `HostPathDevice::Overlay`, which
walks the mod's folder and puts each file's entry into the device's in-memory tree at the same guest path, removing the
entry it replaces. The guest's opens then resolve to the mod's file with no extra lookup. The VFS index on the SD
(`cache/vfs_index_game_root.bin`) is loaded or written before this and holds the game folder alone, so it never goes
stale because of a mod. On the Switch the mods folder is registered as a read-only root, so a mod's files are read as
the game's are.

## Limits

- Whole files only. A mod that changes one asset inside one of the game's packed archives ships the whole archive.
- No code mods from a folder: the game's code and the port's features (the Jukebox among them) are compiled into the
  NRO. A `kind = code` mod's folder switches a built-in feature on and holds its data.
- The start-up read preload (`masseffect_io_preload`, off in this port) records reads by game path; made with one set
  of mods and replayed with another it would serve the wrong bytes. Record it again after changing mods if it is ever
  turned on.
- Status: built and tested as a host test on Linux (the SDK's file-system sources with a test program: replace, add,
  order, off, the `mods` key, the VFS index path, case). Not yet built into an NRO or run on the PC build or a console.
