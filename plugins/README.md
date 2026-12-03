# Plugins (burnout-nx 0.5.1, plugin ABI 1)

A plugin is native code built apart from the main program and loaded at the game's start from a mod's folder. The
Jukebox is the first one: from 0.5.0 its code is `mods/jukebox/jukebox.bnx`, not part of `burnout-nx.nro`.

What has been tested, and what has not, is recorded in `docs/burnout-progress.md`. Until a console run is recorded
there, loading a module on the Switch is designed and built but not proven.

## Folders

```
plugins/
  include/bnx_plugin.h     the whole contract between the game and a plugin (C, ABI 1)
  runtime/                 what a plugin is built with: bnx_runtime.h/.cpp, the Switch link script
  host/                    the game's side: manifest checks, the module loader, the services
  poc/                     the proof-of-concept plugin (used by the tests; not shipped)
  jukebox/                 the Jukebox plugin and its song-choice rules
  test/                    the PC harness and its runner
  build_plugin.py          builds one plugin for one platform
```

## A plugin mod on the SD card

```
switch/burnout-nx/mods/<folder>/
  mod.ini           the manifest
  <module>.bnx      the Switch module named by the manifest
  ...               whatever the plugin keeps (settings, songs)
```

`mods/mods.ini` switches a mod on or off, as for content mods (`jukebox = on`). The game reads it once at start:
a change needs a restart.

### Manifest

```
name = Jukebox mod
id = jukebox                  lower case letters, digits, _ and -; must equal the id the module reports
version = 0.5.0               the mod's own version
kind = plugin
plugin_abi = 1                the interface the module was built for; must equal the game's
host_min = 0.5.0              the oldest game version the module works with
module_switch = jukebox.bnx   a plain file name in the mod's folder
module_windows = jukebox.dll  the PC build's module (optional)
menu_label = JUKEBOX          the row in Pause > Options, 14 characters at most (optional)
requires = other-id, third >= 1.2   mods that must be on too, each with an optional oldest version (optional).
                              A plugin it needs must load before it: folders load in name order.
default = on
description = ...
```

### What the game checks, in order

1. The folder has a `mod.ini` it can parse, with `kind = plugin` and an id.
2. `plugin_abi` equals the game's; `host_min` is not newer than the game; every `requires` is on and new enough.
3. The module name is a plain file name and the file exists.
4. Switch: the file is a position-independent AArch64 image the loader accepts (page-aligned parts, none both
   writable and executable, relative relocations only, no imports, no thread-local storage, entry inside its code).
5. The module's `bnx_plugin_main` returns a descriptor with the same ABI, a plausible size, the manifest's id, and
   a host size it can work with.
6. `init` returns 0.

Any failure is logged with its reason (`[plugins]` lines), shown on the MODS page beside the mod, and the game goes
on without the plugin. Everything the plugin had registered by then is dropped. For the Jukebox that means the
game's EA TRAX play exactly as without the mod.

A mod made for 0.4.x with `kind = code` is reported as "this version has no built-in mod of that name": install the
mod's 0.5.0 files.

## The interface

`include/bnx_plugin.h` is the reference; its comments are the rules. In short:

- One export, `bnx_plugin_main(host_abi)`, returning a `BnxPluginInfo` (id, name, version, `init`, `shutdown`).
- `init` receives a `BnxHost`: a table of functions, each taking that same `BnxHost` as its first argument. Each
  plugin gets its own, which is how the game knows who is calling.
- Services in ABI 1: logging, memory, a clock, random bits, mutexes, a worker (`task_run`), files confined to the
  plugin's own folder, music (probe a file, become the song chooser, ask for a re-evaluation, read and set the
  game's own song switches), the game's memory (checked reads and writes), and one page in the pause menu.
- Added in 0.5.1, at the table's end (check with `BNX_HOST_HAS`): `music_status` (playing, paused by a page, the
  milliseconds played, the song's length or 0 when unknown) and `music_control` (`BNX_MUSIC_NEXT`, `BNX_MUSIC_PAUSE`,
  `BNX_MUSIC_RESUME`). There is no seek and no "previous": a chooser plugin names the earlier song itself. A page's
  view gained a player block (`BnxPagePlayer`: state text, times, three buttons) and `card_art` (`BNX_CARD_ART_TRAX`:
  the game's EA TRAX plate); a press arrives as the page event `BNX_PAGE_BUTTON` with the button's number. A 0.5.0
  module still loads in 0.5.1; a 0.5.1 module asks for `host_min = 0.5.1`.
- Ownership: whoever allocates frees. A pointer crossing the interface is valid for that call only, unless the
  header says otherwise. `file_read`'s buffer is the one host buffer a plugin frees, with `host->free`.
- Threads: a plugin makes none. It uses `task_run` and the host's mutexes, and protects its own state.
- Nothing is unloaded while the game runs.
- Within ABI 1 the `BnxHost` table only grows at its end; a plugin checks `BNX_HOST_HAS(host, member)` before using
  a later function. A change that breaks an existing member raises the ABI number, and older modules are refused.

A plugin is not sandboxed. It runs inside the game with the game's rights. Install only plugins you trust.

### What a Switch module may use

It is linked alone, with `runtime/bnx_runtime.cpp`: no C++ exceptions, no RTTI, no threads, no thread-local
storage, no `printf` family, no file or socket calls of its own. `new`/`malloc` go to the host. The header-only
parts of the C++ standard library (`std::string`, `std::vector`, algorithms) work.

## Building a plugin

From the repository root. The Switch target needs devkitA64 (`DEVKITPRO` set), the Windows target LLVM and the
Visual Studio environment (`tools\pc_env.bat`).

```
python plugins/build_plugin.py --target switch  --out out/plugins/jukebox/jukebox.bnx plugins/jukebox/jukebox_plugin.cpp
python plugins/build_plugin.py --target windows --out out/plugins/jukebox/jukebox.dll plugins/jukebox/jukebox_plugin.cpp
```

The Switch build ends with a check of the image against the loader's rules. Copy the module beside the mod's
`mod.ini`. Built modules are never committed.

A plugin can be rebuilt and replaced without rebuilding the game, and the game without the plugin, as long as the
ABI number is the same and the game is not older than the plugin's `host_min`.

## The EA TRAX switches

The game has a switch per song of its own soundtrack (its EA TRAX screen); the Jukebox has a switch per song on its
page. For the game's 41 songs these are the same switch:

- **One authority:** the game's own switch bytes, which the game saves with its options in the profile. The Jukebox
  keeps no copy of them in `jukebox.ini`, so the save format is unchanged and the two can never disagree after a
  restart.
- **Jukebox to game:** the plugin calls `set_original_enabled(number, on)`. The program queues it and makes the change
  on the game's thread, at the music manager's update, by calling the game's own toggle and then the game's own
  "make the rotation again" function, as the EA TRAX screen does (`app/src/burnout_trax.cpp`).
- **Game to Jukebox:** the same update compares the 41 switches with what it saw last and tells the plugin of each
  change (`on_original_enabled`), so a change made on the game's screen shows on the Jukebox's page.
- **No loop:** a queued change that already matches the switch is dropped, and the plugin is told of a switch only
  when it differs from the last look. A change therefore travels once in each direction and stops.
- The Jukebox's own songs (`custom_tracks/`) are not the game's and keep their switches in `jukebox.ini`.
- Before the game has listed its songs (early in the start) both calls answer "not ready" and nothing is written.

## Tests

```
call tools\pc_env.bat
python plugins/test/run_pc_tests.py
```

Builds the proof-of-concept plugin three ways (good, wrong ABI, failing init) for Windows and once for the Switch,
the Jukebox module for both, the Jukebox rules test, and the harness, then runs the harness: manifest parsing and
refusals, a missing module, a module that is not one, the wrong ABI, a failing init, a wrong id, every host service
of the proof of concept (including that it cannot reach outside its folder), and several thousand damaged copies of
the Switch image, each of which must be refused or mapped inside its bounds.

The harness cannot run AArch64 code. Running a module on the Switch is tested in the emulator and on the console.
