# The SD card maker

`tools\burnout_sd_maker.bat` opens a window that turns a player's own Burnout Revenge disc image into the folder
the Switch port runs from:

```
<location>\switch\burnout-nx\
    burnout-nx.nro      the game program
    renut.toml          settings
    game_root\          the disc's files, as they are (about 3.8 GB) or compressed
    sd_maker_info.txt   what was made, from which disc and which NRO
```

On the console that is `sdmc:/switch/burnout-nx/`. The NRO is started from the homebrew menu opened in application
mode (hold R while starting any game); it looks for `renut.toml` and `game_root` beside itself. Nothing is
downloaded and nothing the tool makes belongs in git: `game_root` and the NRO hold the game.

## The window

| Step | What you choose | What the tool does with it |
| --- | --- | --- |
| 1. Disc image | A plain Xbox 360 `.iso` (XGD2, XGD3 or a game partition image; convert CCI, GOD or ZAR first) | Reads it as soon as it is chosen and says whether it is the right disc. It must hold the `default.xex` the port was recompiled from: title `454107DC`, executable 0.0.0.4, SHA-256 `5258c75d9ae649ed4fb71d4e2fe8808545db16092cfe764ea1a2504f5aae2e2d`. Every address in the port belongs to that file, so anything else is refused |
| 2. Output location | An SD card in a reader ("Find SD cards" lists removable drives) or any folder | Shows the three paths that will be made. With a folder, its `switch` folder is copied to the card's root afterwards |
| 3. Build mode | **General Release** (recommended) or **Tester** | See below |
| 4. Compression | Off, Smaller or Smallest | See below |
| 5. Build | | Runs every check, then the work, then checks what was written |

**Advanced options** holds what most people leave alone: where the NRO comes from, the movie encoder, the work
folder and whether an existing `renut.toml` is kept.

### Build modes and what they map to

Both modes use the same game program. This follows [releases.md](releases.md): a release's two kinds are packed
from one build and differ only in settings. The tool passes no build flag for the mode.

| Mode | `renut.toml` | Extra file |
| --- | --- | --- |
| General Release | `banjo_show_fps = false`, `log_file_writer = false` | none |
| Tester | `banjo_show_fps = true`, `log_file_writer = true` | `logs\rex\stacks_profile.flag` (stack sampling for the profiler) |

Both also set `frame_cap = "Off"`, `language = "System"` and a render height of 720 in handheld and docked mode,
the same as `tools\make_release.ps1`. A `renut.toml` already at the location is kept unless the box under Advanced
is unticked; a replaced one becomes `renut.toml.bak`.

When the tool builds the NRO itself, it is the **everyday build** (`tools\build_switch.bat`) in both modes. The
profile-guided release build needs a training run on a console and is made by hand ([building.md](building.md)).

### Compression

The settings are the arguments of `tools\burnout_media\compress_game_root.py`
([media-compression-burnout.md](media-compression-burnout.md)); nothing else is passed.

| Setting | Arguments | Time | Size | Needs |
| --- | --- | --- | --- | --- |
| Off (default) | not run | fastest | about 3.9 GB | nothing; works with every build |
| Smaller | `--movies keep` | longer (not timed) | track, menu and texture data packed as LZ4 blocks | Python's `lz4` module |
| Smallest | `--movies hevc --encoder nvenc` or `x265` | much the longest: every movie is encoded and checked | about 1.1 GB less in all | `lz4`, ffmpeg and ffprobe on PATH, and an NRO built with the movie decoder (source of 2026-11-28 or later, with devkitPro's `switch-ffmpeg`); an older NRO shows no movies |

With compression the disc is first extracted to a work folder (inside the checkout's `out\sd_maker\extracted`, or
`%LOCALAPPDATA%\burnout-nx-sd-maker\extracted` when the tool runs outside a checkout), then compressed onto the
card. The work folder is kept for the next run unless "Delete it when done" is ticked, and the tool deletes only a
folder it marked as its own (`.sd_maker_work`). A plain copy and a compressed copy are never mixed in one
`game_root`: the tool stops and says so.

### Where the NRO comes from

The NRO is the game's own code, recompiled: it is made from a disc and is never shipped with the tool.

- **Use a finished NRO.** A build folder (`renut.nro`), a release folder of `tools\make_release.ps1`, the staging
  folder of `tools\stage_switch_latest.ps1`, or an `.nro` file. The window finds the ones the checkout has, and a
  `burnout-nx.nro` put in the folder `nro` beside the tool. This takes seconds. Because only one `default.xex` is
  accepted, every correct build comes from the same bytes.
- **Build it on this PC from the disc.** Runs [BUILDING.md](../BUILDING.md) sections 3 to 7 in a checkout, with the
  extracted disc linked as `app\assets`: the code generator, code generation, the post-codegen passes, the shader
  containers, the PC build (its XenosRecomp translates the shaders), the Switch shader package and the everyday
  Switch build. It needs every tool of BUILDING.md section 1 ("Check tools" lists them), a checkout on a path
  without spaces, about 60 GB of disk and a few hours the first time. Later runs skip code generation and the passes
  (`out\sd_maker\stamp.json`); the builds are incremental. Each run's full output is in
  `out\sd_maker\build_<time>.log`. The file index the PC tools leave beside the game folder is removed again.

### Checks before and after

Before anything is written, Build checks: the disc image; that the location exists and can be written; free space
there (and in the work folder) for what is still missing; that the NRO source is an NRO, or that the source folder
and its tools are there; the compression tools; that no other run is writing the same folder
(`sd_maker.lock`). Each failed check says what to do. Warnings do not stop the run.

After the work, the result is checked before "Done" is shown: the NRO is an NRO, `renut.toml` is there,
`game_root\default.xex` has the right hash, every file of the disc is there (with its size for a plain copy; as
itself or as `NAME.lz4b` for a compressed one), no unfinished `.part` file is left. A failed check is reported as a
failure, and running Build again redoes only what is missing.

The tool deletes nothing at the location. A replaced NRO becomes `burnout-nx.old.bak`.

### Logs and progress

The panel shows the stage ("Stage 2 of 4: Extracting the disc"), a stopwatch, the current operation and the log.
The bar shows a percentage only while bytes are being copied from the disc; compression and the build have no
honest percentage, so the bar only moves. "Copy log" and "Save log..." give the whole log; "Open Output Folder"
appears after a run that passed its check. While a run works every choice is locked and a second Build is ignored.
Cancel stops at the next file or kills the running build step; what was written stays and the next Build goes on
from there.

## Command line

```
python tools\sd_maker\sd_maker.py check <image.iso>
python tools\sd_maker\sd_maker.py prereqs
python tools\sd_maker\sd_maker.py preflight <image.iso> <location> --nro-from <build | release | file.nro>
python tools\sd_maker\sd_maker.py make <image.iso> <location> --nro-from <build | release | file.nro>
python tools\sd_maker\sd_maker.py make <image.iso> <location> --build [--repo <checkout>] [--deko3d-tools <folder>]
```

`--mode release|tester`, `--compression off|pack|full`, `--encoder nvenc|x265`, `--work <folder>`, `--clean-work`
and `--replace-settings` are the window's choices. `--deko3d-tools` copies `spirv-cross.exe` and `uam.exe` from a
folder laid out like `out\deko3d_tools` instead of building them with `tools\deko3d_build_tools.sh`, which needs a
SPIRV-Cross source on the PC.

## Releasing the tool

`python tools\sd_maker\make_bundle.py` writes `out\sd_maker\bundle\burnout-nx-sd-maker.zip`: the window, the disc
reader, the compression scripts, a launcher, a README and an empty `nro` folder. It holds no game file, no NRO and
no compiled code; the script packs a fixed list and nothing else. A player extracts it anywhere (spaces and special
characters in the path are fine) and double-clicks `Burnout SD Maker.bat`.

### What a player still has to have

| Thing | In the bundle? | Why |
| --- | --- | --- |
| The disc image | never | the player's own |
| `burnout-nx.nro` | never | it is the game's code. The owner's rule is that no NRO is uploaded ([releases.md](releases.md)) |
| Python 3.10 or newer with tkinter | no, installed from python.org | The small "embeddable" Python has no tkinter. A frozen `.exe` (PyInstaller) would remove this step: Python's licence allows it; it needs a build and a virus-scanner check per release |
| Python's `lz4` module (compression) | no, `py -m pip install lz4` | BSD licence, could be vendored in a frozen build |
| ffmpeg and ffprobe ("Smallest") | no | LGPL/GPL builds may be redistributed with their licence and source offer, but they are large and the NVIDIA encoder needs the player's driver; left as an optional install |
| For "Build it on this PC": Visual Studio Build Tools, LLVM, devkitPro, RenderDoc, the source | no | Visual Studio and devkitPro may not be redistributed (their own installers must be used); together they are tens of GB |

### What remains before a public release

1. **How a player gets an NRO.** This is the open decision. Today the choices are a multi-hour developer build or
   an NRO someone already built. The base project's answer is a web installer that ships an NRO built without the
   game's shaders (`BANJO_RENUT_RELEASE_SHADERS`) and makes the shaders in the browser from the player's files;
   that NRO still holds the recompiled game code, which this project does not upload. Until that is decided the
   public tool is complete only for people who can build.
2. **The build path has not produced an NRO from start to finish.** On 2026-11-27 it ran from a fresh checkout
   through the generator, code generation, the passes and the shader containers; the PC build, the shader package
   and the Switch build under the tool have not been run ([burnout-progress.md](burnout-progress.md)).
3. **`tools\deko3d_build_tools.sh` needs a SPIRV-Cross source** that a fresh PC does not have; the two tools it
   makes (`spirv-cross.exe`, `uam.exe`) are open source and could be shipped prebuilt.
4. **A frozen executable**, so that Python is not a requirement, and a check of it on a PC that has never had the
   development tools.
5. **The window has not been looked at on a small or high-DPI screen.** Its steps scroll when they do not fit, and
   that was exercised only by its self-test.
6. **"Smallest" under the window** was exercised with the script's own run on the real disc by the compression
   work; the window's own run of it on the real disc has not been done.
7. Only the North America disc is known. Other regions have another `default.xex` and are refused.

## Tests

`python tools\tests\test_sd_maker.py` makes a small XDVDFS image of its own (no game data) and checks the disc
check, the refusals, every pre-flight failure and its advice, the stages, paths with spaces and accents, the
output check, the folder lock, the packed `game_root`, the work folder's cleanup and the older entry point.
`python tools\sd_maker\sd_maker_gui.py --self-test` opens the window, checks its parts and closes it.

What was run on real data is recorded in [burnout-progress.md](burnout-progress.md), 2026-11-27 and 2026-11-28.
