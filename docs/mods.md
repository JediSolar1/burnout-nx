# Mods

The port reads mods from a `mods` folder next to the program: `sdmc:/switch/burnout-nx/mods/` on the Switch, `mods\`
beside `renut.exe` on the PC. The folder, a `README.txt` and an empty `mods.ini` are made at the first start.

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

- **In the game:** open the game menu (A+B+X+Y+L+R held together; F8 on the PC), go to the **Mods** tab with L / R,
  choose a mod and press Left / Right. The row shows On or Off, and "next start" while it differs from what is running.
  The footer shows the mod's description and how many files it replaced in this run.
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
- No code mods: the game's code is compiled into the NRO.
- The start-up read preload (`masseffect_io_preload`, off in this port) records reads by game path; made with one set
  of mods and replayed with another it would serve the wrong bytes. Record it again after changing mods if it is ever
  turned on.
- Status: built and tested as a host test on Linux (the SDK's file-system sources with a test program: replace, add,
  order, off, the `mods` key, the VFS index path, case). Not yet built into an NRO or run on the PC build or a console.
