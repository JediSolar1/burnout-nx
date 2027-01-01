<p align="center">
  <img src="installer/icon.svg" alt="burnout-nx" width="200" height="200">
</p>

<h1 align="center">burnout-nx — Burnout Revenge for Nintendo Switch</h1>

<p align="center">
  <b>The Xbox 360 version of Burnout Revenge, running as native Nintendo Switch homebrew.</b><br>
  Static recompilation with ReXGlue · RENUT Ultimate Base · reNut's renderer on deko3d
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Nintendo_Switch-E60012?style=for-the-badge" alt="Nintendo Switch">
  <img src="https://img.shields.io/badge/status-beta-orange?style=for-the-badge" alt="Beta">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-blue?style=for-the-badge" alt="GPL-3.0"></a>
</p>

<p align="center">
  <a href="#web-installer">Web installer</a> · <a href="#installing">Installation</a> ·
  <a href="#mods">Mods</a> · <a href="#settings-and-controls">Settings</a> ·
  <a href="#troubleshooting">Troubleshooting</a> · <a href="BUILDING.md">Build from source</a>
</p>

---

burnout-nx is an unofficial port of **Burnout Revenge for Xbox 360** (title ID `454107DC`). The game's PowerPC code
is translated into C++ ahead of time by the ReXGlue code generator and compiled for the Switch's ARM64 CPU. The Xbox
kernel, file system, audio, video and input are replaced by the SDK's Horizon layer, and reNut's Direct3D-level
renderer draws the game through deko3d. A Windows Vulkan build of the same code is the development and reference
platform.

> [!IMPORTANT]
> **You need your own Xbox 360 copy of Burnout Revenge.** This repository contains no game files and nothing made
> from them. The web installer reads your disc image or extracted folder locally and creates the SD package in your
> browser. Your game files are never uploaded. Do not request or share game files here.

## Contents

[Status](#status) · [Web installer](#web-installer) · [Installing](#installing) · [Mods](#mods) ·
[Settings and controls](#settings-and-controls) · [Updating and saves](#updating-and-saves) ·
[Performance](#performance) · [Troubleshooting](#troubleshooting) · [Building](#building-and-development) ·
[Credits](#credits-and-license)

## Status

**Beta, with gameplay tested on a physical Switch.** Open faults are tracked in
[docs/known-issues.md](docs/known-issues.md).

| Area | Current state |
| --- | --- |
| Boot, intro movies, menus | Run on a real console, including the menus' video backgrounds (native movie decoding) |
| Races, replays, results | Run on a real console |
| Saving and loading | Works; create a player file in game before the menus open the first time |
| Split screen | Works, but below 30 fps (CPU-bound on the game's main thread; see [Performance](#performance)) |
| Jukebox mod | Optional plugin mod, offered by the web installer |
| Online play | Experimental multiplayer mod; **work in progress**, not offered by the installer yet |
| In-game updater | Offers the repository's latest release at the main menu ([docs/updater.md](docs/updater.md)) |
| Web installer | In [installer/](installer/README.md); always serves the latest GitHub release's NRO |

See the [progress notes](docs/burnout-progress.md) for the supporting evidence.

## Web installer

The installer combines the Switch program, its settings, the mods you choose and **your own game files** into one
package, ready to extract onto an SD card. It reads a plain Xbox 360 `.iso` or an extracted disc folder directly in
the browser.

**Open the installer:** [jedisolar1.github.io/burnout-nx](https://jedisolar1.github.io/burnout-nx/) (once GitHub
Pages is turned on for this repository; see [Publishing a release](#publishing-a-release)).

> [!NOTE]
> **The installer always uses the latest release.** Each deploy downloads `burnout-nx.nro` from the repository's
> latest GitHub release (today [release-0.1.0](https://github.com/JediSolar1/burnout-nx/releases/tag/release-0.1.0),
> SHA-256 `9ec70187507ab5bc53c063489dfec3c3d8258bb7b27c11bf776eb09ad041e031`), checks it against the digest GitHub
> records for the file, and serves it with the page. Publishing a new release redeploys the page by itself. No
> Switch toolchain or source build is needed to install.

The page downloads the program and the chosen mods from its host, verifies their SHA-256 hashes and writes the ZIP
(or the SD card folder) locally. It does not compile anything in your browser: the NRO carries the port's shaders.
Optional LZ4 packing makes `game_root` smaller.

## Installing

### What you need

- Your own **Xbox 360 Burnout Revenge disc**, USA release, as a plain `.iso` or an extracted folder (details below).
- A computer with desktop **Chrome, Edge or Firefox**. Open the page directly; embedded browsers can prevent its
  workers from starting. Writing straight to an SD card needs Chrome or Edge.
- A Nintendo Switch set up to run homebrew, such as with Atmosphère, and access to its SD card (about 3.9 GB free).
- The [hosted installer](https://jedisolar1.github.io/burnout-nx/) (or, for development, the
  [local installer setup](#running-the-installer-locally)).

### 1. Check your game

The port is built and tested against one release of the game. Every address in the renderer hooks, the hook map and
the function lists belongs to this exact `default.xex`:

| | |
| --- | --- |
| Release / region | USA |
| Title ID | `454107DC` |
| Media ID | `223759FA` |
| Discs | 1 of 1 |
| Version / XDK | 0.0.0.4 / 2.0.2417.0 |
| `default.xex` | 7,385,088 bytes, SHA-1 `4e514b68dc5a80165c21b289f4f2cf1390979932` |

The installer checks `default.xex` by this SHA-256:

```text
5258c75d9ae649ed4fb71d4e2fe8808545db16092cfe764ea1a2504f5aae2e2d
```

Another release, region or title update has different code and will not work. No title update and no DLC are used.
The installer takes an XGD2, XGD3 or rebuilt `.iso` as it is. If you extract the disc yourself (for example with
extract-xiso, or `tools/extract_iso.py`), keep its files as they are. `python tools/xex_info.py <path>/default.xex`
prints the fields above so you can check your copy.

### 2. Create the package

1. Open the installer in your desktop browser.
2. Click **Choose a disc image (.iso)**, or **Choose an extracted game folder** and select the folder containing
   `default.xex`.
3. Wait for the supported-game message. The page checks the executable's SHA-256 and every file of the disc by name
   and size.
4. Under **Choose optional settings**, pick the mods you want (the **Jukebox** is on by default; **Multiplayer** is
   shown greyed out as *Work in progress*) and, if you like, LZ4 packing.
5. Click **Create Switch Package**. Keep the page open until it reports completion. A ZIP is confirmed only after you
   give the downloaded file back to the page, which reads every entry's CRC.

### 3. Copy it to the SD card

Extract the ZIP to the **root of the SD card**. The ZIP already contains `switch/`; extracting it inside an existing
`switch/` directory would create the wrong nesting.

```text
sdmc:/
└── switch/
    └── burnout-nx/
        ├── burnout-nx.nro        Switch program
        ├── renut.toml            Settings
        ├── INSTALLER_INFO.txt    Release, variant, NRO hash and options of this package
        ├── mods/                 The mods you chose, plus mods.ini (made on first start)
        │   └── jukebox/          mod.ini, jukebox.bnx, custom_tracks/ ...
        ├── game_root/            Your game files, about 3.8 GB
        │   ├── default.xex
        │   └── data/  fe/  ovid/  sound/  tracks/  ...
        └── logs/                 Written by the port
```

### 4. Start the game

Hold **R** while launching an installed Switch game to open the Homebrew Menu in **full application mode** (title
takeover), then start **burnout-nx**. Album applet mode does not provide the required memory. The first time, create
a player file in game before the menus open.

Alternatively, create a forwarder in Sphaira with **Address Space** set to **39-bit** and **4 cores** (recommended),
and launch it from the HOME menu.

## Mods

Mods live in `sdmc:/switch/burnout-nx/mods/`. They are switched on and off in the game under **Pause, Options,
MODS** (or in `mods/mods.ini`), and a change takes effect at the next start.

| Mod | State | What it does |
| --- | --- | --- |
| **Jukebox** | Offered by the installer, on by default | Choose how the soundtrack plays (NORMAL, SHUFFLE, CUSTOM TRACKS, ALL MUSIC) and add your own FLAC or WAV songs in `mods/jukebox/custom_tracks/`. See [mods/jukebox/README.md](mods/jukebox/README.md) |
| **Multiplayer** | **Work in progress**, greyed out in the installer | Experimental online play through a lobby server ([docs/multiplayer-mp-b.md](docs/multiplayer-mp-b.md)) |

- **Plugins.** A mod can be code built apart from the program and loaded from its folder at start
  (`mods/<folder>/<name>.bnx`). The Jukebox is one: it is not part of `burnout-nx.nro`. See
  [plugins/README.md](plugins/README.md).
- **File mods (work in progress, not tested).** Files in `mods/<Mod Name>/files/` are read in place of the same paths
  in `game_root/`, without touching the game folder, in `mods/mods.ini`'s order. See [docs/mods.md](docs/mods.md).
- **Single Event mod / Singleplayer menu (work in progress).** Any one-player mode on any track outside World Tour,
  from a **Singleplayer** tab in the game menu.

## Settings and controls

Edit **`sdmc:/switch/burnout-nx/renut.toml`**, next to the NRO, while the game is closed, or use the in-game menus.
Restart to apply changes made in the file.

| Setting | Default | What it does |
| --- | --- | --- |
| `frame_cap` | `"Off"` | Uses the game's own frame pacing; `"30"` selects a 30 FPS cap |
| `language` | `"System"` | The game's language; `"System"` follows the console |
| `banjo_renut_render_height_handheld` | `720` | Render height in handheld mode |
| `banjo_renut_render_height_docked` | `720` | Render height when docked |
| `banjo_show_fps` | `false` | `true` shows the FPS counter |
| `log_file_writer` | `false` | `true` writes log files to `logs/` (for bug reports) |
| `updater_enabled` | `true` | Checks GitHub for a newer release at start; `false` turns the check off |

**In-game menus.** Hold **A+B+X+Y+L+R** together (F8 on PC) to open the game menu from
[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest)'s RENUT Ultimate Base: frame cap, display, font and colour
options and more, saved to `renut.toml`. The port's own MODS, CONFIGURATION (with the FPS counter), CONTROLS, JUKEBOX
and ACHIEVEMENTS pages are under **Pause, Options** and **Driver Details, Settings**.

Controls map by position: the Xbox A button is the Switch's B, X is Y, Start is PLUS, the right trigger is ZR.

## Updating and saves

### In-game updates

When the console is online, the game checks this repository's latest GitHub release in the background at start. If
that release is newer than the installed NRO, a popup at the main menu offers it: **A** installs it and restarts,
**Y** does the same but keeps the old NRO as `burnout-nx.nro.bak`, **B** asks again at the next start and **X** skips
that version. Nothing is downloaded until you choose an install option. The download is checked against GitHub's
SHA-256 before it replaces anything, and the previous NRO is restored if the install fails. Offline, or when GitHub
cannot be reached, nothing is shown. Set `updater_enabled = false` in `renut.toml` to turn the check off. See
[docs/updater.md](docs/updater.md).

To roll back after installing with **Y**, rename `burnout-nx.nro.bak` to `burnout-nx.nro`.

### Updating by hand

Replace only `burnout-nx.nro`; your `renut.toml`, saves and mods stay as they are. The installer also makes an
update-only package (the NRO, settings and chosen mods, for a card that already has `game_root`). Your songs and mod
settings are never replaced.

## Performance

Measured on a retail console, docked at 1080p with the frame cap off, using the profile-guided (PGO) build against
the everyday build of the same source over the same scripted Traffic Attack route:

| | Everyday build | PGO build |
| --- | --- | --- |
| Main thread busy | 70 to 81 % | 59 to 69 % (about 15 % less) |
| Whole process CPU | 166 to 190 % | 132 to 150 % (about 20 % less) |
| Three worst 10 s averages | 47.6 / 49.1 / 50.4 fps | 54.5 / 58.0 / 58.8 fps |

- **Single player** holds a steady 30 fps under the 30 fps cap, and runs close to 60 uncapped. Handheld mode at the
  maximum overclock has held 60 fps in the limited testing done so far.
- **Split screen** averages about **29 fps** (24 to 36) with roughly 2,800 draws a frame. It is **CPU-bound on the
  game's main thread** (about 97 % of a core), not on the GPU (about 9 ms a frame). Work on it is tracked in
  [docs/known-issues.md](docs/known-issues.md) (issue 14).
- The PGO profile has been retrained on single races, split screen and World Tour. One pair of runs per figure, so
  treat them as indicative.

## Troubleshooting

| Problem | What to check |
| --- | --- |
| Not a supported disc, or no `default.xex` found | Choose a plain `.iso` of the disc, or the folder containing `default.xex`. Archives, Games on Demand packages and CSO images are not read |
| Executable not supported | Use the USA disc's original executable with the hash above; other releases and title updates are not compatible |
| Missing files or wrong sizes | Make a new image of the disc or extract it again, keeping every file |
| Game validates, but package creation fails | Reload the page with a hard refresh (an older cached copy may not match the current release); if it persists, open an issue with the page's log |
| Workers or downloads fail to start | Open the page directly in desktop Chrome, Edge or Firefox and allow its download |
| Game fails to start from hbmenu | Use title takeover with R and check the SD layout for an extra nested `switch/` folder |
| A mod does not run | Pause, Options, MODS says why (switched off, missing, or made for another version) |
| Split screen is slow | Known: CPU-bound on the game's main thread (see [Performance](#performance)) |

For help, describe your build (`INSTALLER_INFO.txt`), docked or handheld mode, controller, track and the steps that
caused the problem. Include relevant files from `logs/` (set `log_file_writer = true`), and leave game files out of
reports.

## Building and development

Start with **[BUILDING.md](BUILDING.md)** for the Windows reference build, the Switch NRO, shader preparation and the
required tools. You need Windows 10 or 11, the Visual Studio 2022 Build Tools, LLVM clang,
[devkitPro](https://devkitpro.org) (devkitA64, libnx, deko3d, uam), Python 3.13 with Pillow, RenderDoc 1.46 (for its
SPIR-V DXC) and your own extracted disc. In outline:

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

A plugin mod builds on its own with devkitA64 only, on Windows or Linux:

```text
python plugins/build_plugin.py --target switch --out mods/jukebox/jukebox.bnx plugins/jukebox/jukebox_plugin.cpp
```

### Running the installer locally

From `installer/`, run:

```text
python serve.py 8193 .
```

Open [http://127.0.0.1:8193/](http://127.0.0.1:8193/) in a desktop browser. Use the server rather than opening
`index.html` as a file. `?release=out/release_test/` points the page at a local test release; see the
[installer documentation](installer/README.md).

### Publishing a release

[.github/workflows/installer-pages.yml](.github/workflows/installer-pages.yml) tests the installer on every pull
request and deploys it to GitHub Pages on every push to `main` that touches `installer/`, `mods/` or `plugins/`, and
every time a release is published. The NRO is never committed. The workflow always serves the NRO from the
repository's **latest** release, the one GitHub marks "Latest" (never a draft or prerelease), which is also the one the
in-game updater offers. It checks the file against the SHA-256 digest GitHub records and fails the deploy on a
mismatch or a missing `burnout-nx.nro`. It also builds the Jukebox's `jukebox.bnx` from that release's tag, then
writes the release into the page's copy of the manifest.

For a new release, publish a GitHub release (not a draft or prerelease) tagged `release-<version>` with the build
attached as exactly `burnout-nx.nro`; the page updates by itself. Raise `BURNOUT_NX_VERSION` in `app/CMakeLists.txt`
first so the in-game updater sees it as newer. A release that changes the game files the port reads still needs its
manifest change on `main` (`installer/tools/make_release.py`).

One-time setup: Settings, Pages, Source **GitHub Actions**. A Pages site from a private repository needs a paid GitHub
plan and is public either way, so the deploy runs only when the repository is public or the repository variable
`INSTALLER_PAGES` is `true`.

| Documentation | What it covers |
| --- | --- |
| [Known issues](docs/known-issues.md) | What is broken and what to work on |
| [Progress notes](docs/burnout-progress.md) | Runs, evidence and remaining work |
| [Burnout notes](docs/burnout-notes.md) | Recompilation, renderer integration and fixes |
| [Blueprint](docs/blueprint.md) | Architecture and addresses |
| [Local inputs](docs/local-inputs.md) | What you supply and what is made locally |
| [Releases](docs/releases.md) | Release flavours and numbering |
| [Installer documentation](installer/README.md) | Installer internals and tests |
| [Plugins](plugins/README.md) | The plugin interface for mods |
| [Contributing](CONTRIBUTING.md) | Development guidelines |

## Credits and license

- **Burnout Revenge's original creators**, Criterion Games and Electronic Arts, for the game.
- **[ChanseyIsTheBest](https://github.com/ChanseyIsTheBest)** for the RENUT Ultimate Base this port is built on, its
  game settings menu, and the many Xbox 360 Switch ports whose fixes it carries.
- **reNut and [masterspike52](https://github.com/masterspike52/reNut)** for the Direct3D-level renderer, reused with
  its author's permission.
- **[Tom Clay](https://github.com/rexglue/rexglue-sdk)** for the ReXGlue SDK, built on the work of the
  **[Xenia](https://xenia.jp)** team.
- **[StevensND](https://github.com/StevensND/nfsmw-nx)** for the Switch layer of the SDK and much of the method.
- **[hedge-dev](https://github.com/hedge-dev/XenosRecomp)** for XenosRecomp, the Xenos shader translator.
- **[Xerenge](https://github.com/shipa-2/Xerenge)** by shipa-2 for the lobby server and online code of the multiplayer mod, and
  for the car reflections drawn in turns (`app/src/burnout_reflections.cpp`). GPL-3.0-or-later; the reflections' code is
  used with its owner's permission.
- **Nahelam** for the original PS2 Single Event Mod that the Singleplayer menu recreates.
- **renut_nx_ultimate_installer** and **defjam-sw-installer** for the web installer's base and look. See
  [installer notices](installer/NOTICES.md).
- **[plume](https://github.com/renderbag/plume)**, **[deko3d](https://github.com/devkitPro/deko3d)** and
  **[uam](https://github.com/devkitPro/uam)** (fincs), **[devkitPro](https://devkitpro.org)**,
  **[switchbrew](https://github.com/switchbrew/libnx)** and **[SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross)**
  for the Switch graphics and homebrew foundations. Where each part came from is in
  [docs/provenance.md](docs/provenance.md).

Source is licensed under **GPL-3.0** ([LICENSE](LICENSE)), like the ports it builds on. Bundled components retain
their own licenses, including the ReXGlue SDK's BSD-3-Clause and XenosRecomp's MIT license; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Burnout Revenge is a trademark of its owners. Nintendo Switch and Xbox 360 are trademarks of Nintendo and Microsoft,
respectively. This project is not affiliated with or endorsed by Electronic Arts, Criterion Games, Nintendo or
Microsoft. You must provide your own legally obtained copy of the game. Running homebrew requires custom firmware,
which is against Nintendo's terms of service and can get a console banned: that is your decision.
