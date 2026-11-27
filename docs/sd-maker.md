# The SD card maker

`tools\burnout_sd_maker.bat` opens a window that turns a player's own Burnout Revenge disc image into the folder
they copy to the Switch's SD card:

```
<destination>\switch\burnout-nx\
    burnout-nx.nro      the port
    renut.toml          player settings
    game_root\          the extracted disc, about 3.8 GB
    sd_maker_info.txt   what was made, from which disc and which NRO
```

The destination is the SD card's root or any folder. Nothing is downloaded and nothing the tool makes belongs in
git: `game_root` and the NRO hold the game.

## What it does

1. **Checks the disc image.** It must be a plain Xbox 360 `.iso` (XDVDFS; convert CCI, GOD or ZAR first) whose
   `default.xex` is the executable the port was recompiled from: title `454107DC`, executable 0.0.0.4, SHA-256
   `5258c75d9ae649ed4fb71d4e2fe8808545db16092cfe764ea1a2504f5aae2e2d`. Any other executable is refused before a
   byte is written, because every address in the port belongs to that file.
2. **Extracts the disc** into `game_root` (the disc's `$SystemUpdate` is left out: the game never opens it). A file
   already there with the right size is kept, so a run that was stopped goes on where it was. `default.xex` is
   hashed again after the copy.
3. **Gets the NRO**, one of two ways:
   - **Use a finished build**: a build folder (`renut.nro`), a release folder of `tools\make_release.ps1`, the
     staging folder of `tools\stage_switch_latest.ps1`, or an `.nro` file. This takes seconds.
   - **Build it on this PC from the disc**: runs the pipeline of [BUILDING.md](../BUILDING.md) sections 3 to 7 in a
     checkout of this repository, with the extracted disc linked as `app\assets`: the code generator, code
     generation, the post-codegen passes, the shader containers, the PC build (its XenosRecomp translates the
     shaders), the Switch shader package and the everyday Switch build. It needs every tool of BUILDING.md section 1
     (the window's "Check tools" button lists them), about 60 GB of disk and a few hours the first time. Later runs
     skip code generation and the passes (recorded in `out\sd_maker\stamp.json`) and the builds are incremental.
     The full output of each run is in `out\sd_maker\build_<time>.log`. The PC tools read the game through
     `app\assets` and leave a file index beside it (`cache\vfs_index_game_root.bin`); the tool takes that file out
     of the destination again, so the console writes its own at the first start.
4. **Writes `renut.toml`**: player settings (no logs, no counter) or tester settings (frame-rate counter, logs,
   profile files and `logs\rex\stacks_profile.flag`), the same two kinds as [releases.md](releases.md). A
   `renut.toml` already there is kept unless you untick the box.

The tool deletes nothing in the destination. An NRO that is already there becomes `burnout-nx.old.bak` beside the
new one, and a replaced `renut.toml` becomes `renut.toml.bak`.

## Why two ways to get the NRO

The NRO is the game's own code, recompiled: it cannot be handed out, so a player's NRO has to be made from their
disc. The build on the PC does exactly that, but it is a developer's build: several toolchains and hours of
compiling. Because the port accepts only one `default.xex`, every correct build is made from the same bytes, so a
PC that already holds a finished build can pair it with any disc that passes the check. That is what "Use a
finished build" is for. The build made on the PC is the everyday build; the profile-guided release build needs a
training profile from a console ([building.md](building.md)) and is made by hand.

## Command line

```
python tools\sd_maker\sd_maker.py check <image.iso>
python tools\sd_maker\sd_maker.py prereqs
python tools\sd_maker\sd_maker.py make <image.iso> <destination> --nro-from <build folder | release folder | file.nro>
python tools\sd_maker\sd_maker.py make <image.iso> <destination> --build [--repo <checkout>] [--deko3d-tools <folder>]
```

`--settings tester` and `--replace-settings` choose the settings. `--deko3d-tools` copies `spirv-cross.exe` and
`uam.exe` from a folder laid out like `out\deko3d_tools` instead of building them with
`tools\deko3d_build_tools.sh`, which needs a SPIRV-Cross source on the PC.

## Tests

`python tools\tests\test_sd_maker.py` makes a small XDVDFS image of its own (no game data) and checks the disc
check, the refusals, the extraction, the resume, the NRO swap and the settings.
`python tools\sd_maker\sd_maker_gui.py --self-test` opens the window, checks its parts and closes it.

What was run on real data is recorded in [burnout-progress.md](burnout-progress.md), 2026-11-27.
