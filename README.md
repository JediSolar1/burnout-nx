<h1 align="center">burnout-nx</h1>

<p align="center">
  <b>Burnout Revenge</b> (Xbox 360) on the Nintendo Switch, as a static recompilation.<br>
  Built on <a href="https://github.com/ChanseyIsTheBest">ChanseyIsTheBest</a>'s RENUT Ultimate Base · ReXGlue SDK · reNut's renderer on deko3d
</p>

> [!IMPORTANT]
> **This repository holds no game files and nothing made from them.** You need your own copy of the game. The
> recompiled code, the shaders and the NRO are all made on your own computer from your own disc, and are never
> distributed here.

## About

burnout-nx runs the Xbox 360 executable of Burnout Revenge natively on the Switch's ARM CPU. The game's PowerPC
code is turned into C++ by the ReXGlue code generator, the Xbox kernel, file system, audio, video and input are
replaced by the SDK's Horizon layer, and the game's Direct3D calls are drawn by reNut's Direct3D-level renderer on
deko3d. A Windows Vulkan build of the same code is the development and reference platform.

**Status: beta.** Boot, intro movies, menus with their video backgrounds, saving and loading, races, replays and
results run on a real console. Split screen works but is below 30 fps (see [Performance](#performance)). Open
faults are tracked in [docs/known-issues.md](docs/known-issues.md).

## Switch folder layout

Copy the `switch` folder of a build to the root of your SD card. It should end up like this:

```
sdmc:/switch/burnout-nx/
├── burnout-nx.nro        the program
├── renut.toml            settings (written with defaults on first start if missing)
├── game_root/            your extracted disc, about 3.8 GB
│   ├── default.xex
│   ├── data/  fe/  ovid/  sound/  tracks/  ...
├── mods/                 one folder per mod, plus mods.ini (made on first start)
│   ├── mods.ini
│   └── <Mod Name>/files/...
└── logs/                 written by the port (renut_*.log, rex_stderr.log)
```

Start it from the homebrew menu in **application mode** (title takeover), not the album applet, which has too
little memory. The first time, create a player file in game before the menus open.

Sphaira Forwarders Address space must be 39 bit and 4 cores (RECOMMENDED) 

### Game data

The port is built and tested against one release of the game. Every address in the renderer hooks, the hook map
and the function lists belongs to this exact `default.xex`:

| | |
| --- | --- |
| Release / region | USA |
| Title ID | `454107DC` |
| Media ID | `223759FA` |
| Discs | 1 of 1 |
| Version / XDK | 0.0.0.4 / 2.0.2417.0 |
| `default.xex` | 7,385,088 bytes, SHA-1 `4e514b68dc5a80165c21b289f4f2cf1390979932` |

Another release, region or title update has different code and will not work. No title update and no DLC are
used. Extract the disc with an ISO extraction tool (for example extract-xiso, or `tools/extract_iso.py`), keep
its files as they are, and put them in `game_root/`. `python tools/xex_info.py <path>/default.xex` prints the
fields above so you can check your copy.

## Performance

Measured on a retail console, docked at 1080p with the frame cap off, using the profile-guided (PGO) build against
the everyday build of the same source over the same scripted Traffic Attack route:

| | Everyday build | PGO build |
| --- | --- | --- |
| Main thread busy | 70 to 81 % | 59 to 69 % (about 15 % less) |
| Whole process CPU | 166 to 190 % | 132 to 150 % (about 20 % less) |
| Three worst 10 s averages | 47.6 / 49.1 / 50.4 fps | 54.5 / 58.0 / 58.8 fps |
Not much testing has been done, however max OC on Handheld mode runs 60 FPS always
- **Single player** holds a steady 30 fps under the default 30 fps cap, and runs close to 60 uncapped.
- **Split screen** averages about **29 fps** (24 to 36) with roughly 2,800 draws a frame. It is **CPU-bound on the
  game's main thread** (about 97 % of a core), not on the GPU (about 9 ms a frame). Work on it is tracked in
  [docs/known-issues.md](docs/known-issues.md) (issue 14).
- The PGO profile has been retrained on single races, split screen and World Tour. One pair of runs per figure, so
  treat them as indicative.

## Features

- **In-game settings menu.** Hold **A+B+X+Y+L+R** together (F8 on PC) to open the game menu: frame cap, display,
  font and colour options and more, saved to `renut.toml`. The menu comes from
  [ChanseyIsTheBest](https://github.com/ChanseyIsTheBest)'s RENUT Ultimate Base.
- **Mod loader. (WORK-IN-PROGRESS/NOT TESTED)** Files in `mods/<Mod Name>/files/` are read in place of the same paths in `game_root/`, without
  touching the game folder. Mods are switched on and off in the game menu's **Mods** tab or in `mods/mods.ini`, and
  load in that file's order. See [docs/mods.md](docs/mods.md).
- **Plugins (0.5.0).** A mod can also be code built apart from the program and loaded from its folder at start
  (`mods/<folder>/<name>.bnx`). The **Jukebox** (custom FLAC and WAV songs, NORMAL / SHUFFLE / CUSTOM TRACKS / ALL
  MUSIC) is the first: it is an optional mod, not part of `burnout-nx.nro`. Its song switches and the game's EA TRAX
  screen are the same switches. See [plugins/README.md](plugins/README.md). Loading a module on a real console is
  recorded in [docs/burnout-progress.md](docs/burnout-progress.md) once it has been run there.
- **ACHIEVEMENTS screen (0.5.0).** Pause or Driver Details > ACHIEVEMENTS: two tabs, REGULAR and ONLINE ONLY, changed
  with L and R. See [docs/achievements-page.md](docs/achievements-page.md).
- **0.5.1.** JUKEBOX and MODS are also in Driver Details > Settings; the front end's background stays behind the
  port's pages; the Jukebox page shows the game's own EA TRAX plate and a small player (pause, next, previous, time
  played and song length). Checked on the PC build and in the emulator; not yet run on a console.
- **Web installer.** [installer/](installer/README.md) is a page that builds the SD card folder in the browser from
  your own disc image, with the Jukebox as an option. It is in this repository from 0.5.0; where it is published is
  noted in [installer/docs/releases.md](installer/docs/releases.md).
- **Single Event mod / Singleplayer menu (work in progress).** Play any one-player mode (Race, Road Rage, Traffic
  Attack, Crash, Burning Lap, Eliminator) on any track outside World Tour, from a **Singleplayer** tab in the game
  menu, with a SINGLEPLAYER button on the main menu as an optional mod. See
  [docs/single-event.md](docs/single-event.md).
- **Native movie decoding** for the intro and the menus' video backgrounds.
- **Two release flavours** built from the same binary ([docs/releases.md](docs/releases.md)):

  | Flavour | For |
  | --- | --- |
  | `debug-beta-X.Y.Z` | Testers: frame-rate counter, log files and the profiler on, so logs can be sent back |
  | `playable-beta-X.Y.Z` | Players: no logs, no counter, no profiling |

Controls map by position: the Xbox A button is the Switch's B, X is Y, Start is PLUS, the right trigger is ZR.

## Building

You need Windows 10 or 11, the Visual Studio 2022 Build Tools, LLVM clang, [devkitPro](https://devkitpro.org)
(devkitA64, libnx, deko3d, uam), Python 3.13 with Pillow, RenderDoc 1.46 (for its SPIR-V DXC) and your own
extracted disc. In outline:

```bat
rem 1. Link your extracted disc in and check it
mklink /J app\assets <path-to-your-extracted-disc>
python tools\xex_info.py app\assets\default.xex

rem 2. Build the code generator, generate the game code and run the post-codegen passes
tools\build_host.bat
powershell -ExecutionPolicy Bypass -File tools\codegen.ps1
call tools\pc_env.bat && python tools\post_codegen.py

rem 3. Find and prepare the game's shaders
python tools\renut_shader_dump.py --image out\renut_image.bin --out out\renut_shader_dump
python tools\burnout_shader_inventory.py
powershell -ExecutionPolicy Bypass -File tools\setup_local_dxc.ps1

rem 4. PC reference build (also builds the shader translator)
tools\build_pc.bat -- -k 0

rem 5. Switch shaders, then the Switch NRO
powershell -ExecutionPolicy Bypass -File tools\switch_shaders.ps1
tools\build_switch.bat -- -k 0
```

Every step, the guard and PGO builds, staging for the SD card and common failures are in
[BUILDING.md](BUILDING.md). What you have to supply and what is made locally is listed in
[docs/local-inputs.md](docs/local-inputs.md). The architecture is in [docs/blueprint.md](docs/blueprint.md).

## Credits

- **[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest)**: the RENUT Ultimate Base this port is built on, its
  game settings menu (A+B+X+Y+L+R), and the many Xbox 360 Switch ports whose fixes it carries.
- **reNut and [masterspike52](https://github.com/masterspike52/reNut)**: the Direct3D-level renderer, reused with its
  author's permission.
- **[Tom Clay](https://github.com/rexglue/rexglue-sdk)**: the ReXGlue SDK, built on the work of the
  **[Xenia](https://xenia.jp)** team.
- **[StevensND](https://github.com/StevensND/nfsmw-nx)**: the Switch layer of the SDK and much of the method.
- **[hedge-dev](https://github.com/hedge-dev/XenosRecomp)**: XenosRecomp, the Xenos shader translator.
- **[plume](https://github.com/renderbag/plume)**, **[deko3d](https://github.com/devkitPro/deko3d)** and
  **[uam](https://github.com/devkitPro/uam)** (fincs), **[devkitPro](https://devkitpro.org)** and
  **[switchbrew](https://github.com/switchbrew/libnx)**, **[SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross)**.
- **Nahelam**: the original PS2 Single Event Mod that the Singleplayer menu recreates.
- The ports whose work the base gathers, and the other libraries listed in
  [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Where each part came from is in
  [docs/provenance.md](docs/provenance.md).

## License

The source is licensed under the GPL-3.0 ([LICENSE](LICENSE)), like the ports it builds on. The ReXGlue SDK keeps
its BSD-3-Clause licence and XenosRecomp its MIT licence ([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)).

Not affiliated with or endorsed by Electronic Arts, Criterion Games, Microsoft or Nintendo. Burnout Revenge is a
trademark of its owners. You must provide your own legally obtained copy of the game. Running homebrew requires
custom firmware, which is against Nintendo's terms of service and can get a console banned: that is your decision.
