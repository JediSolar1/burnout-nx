# Building burnout-nx

This page is the Burnout Revenge build. [docs/building.md](docs/building.md) is the base's page: it explains the
method (code generation, the passes, PGO, the installer) in depth but names Beautiful Katamari's files, several of
which do not exist here.

**What has been verified.** Every step below was run on one Windows PC between 2026-11-19 and 2026-11-24, and the
build scripts are the ones used. A build from a clean clone on a second machine has not been done. Lines marked
*untested* were assembled from the scripts and from existing build caches and never executed in that exact form.

## 1. Prerequisites

| Tool | Verified version | Used for |
| --- | --- | --- |
| Windows 10 or 11, x64 | Windows 11 Pro 10.0.26200 | host |
| Visual Studio 2022 Build Tools, C++ workload | bundled CMake 3.31.6-msvc6, Ninja 1.12.1 | MSVC headers and libraries, CMake, Ninja. Do not use MSYS2's cmake: it mangles Windows paths. |
| LLVM | clang 23.1.1 | PC compiler (MSVC ABI, `lld-link`, `-march=x86-64-v2`) |
| devkitPro | devkitA64 r30 (GCC 16.1.0), libnx 4.12.0, deko3d 0.5.0, uam 1.1.0, switch-tools 1.13.1 | Switch build and shader compiler |
| Python | 3.13 with Pillow | tools. `pip install xxhash`, or run `tools\build_python_xxhash.bat` for a local fallback |
| RenderDoc | 1.46 | its `dxcompiler.dll` (1.8.2407.7) emits SPIR-V, which the Windows SDK's DXC cannot; also `glslangValidator` and `spirv-cross` from its `plugins\spirv` |
| Disk | about 60 GB free | three build folders take about 5 GB; the game 3.8 GB |

Nothing is downloaded by the build (`FETCHCONTENT_FULLY_DISCONNECTED=ON`).

Paths: keep the repository on a path without spaces. Build folders embed absolute paths, so a moved repository
needs its build folders configured again.

Cloning on Windows: the longest tracked path is 160 characters, so a clone into a folder whose own path is longer
than about 95 characters fails half way ("Filename too long", then an empty index). Clone into a short path, or
with `git clone -c core.longpaths=true <url>`. Checked 2026-11-25: with that option a fresh clone of `main` checks
out all 23,396 files (465 MB) with a clean status. A fresh clone holds no game input and no generated code: sections
2 and 3 produce them, and nothing builds before that.

### Local paths

`tools\pc_env.bat` sets the toolchain. Its defaults are the standard install locations:
`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools`, `C:\Program Files\LLVM\bin`,
`%LOCALAPPDATA%\Programs\Python\Python313`, `C:\devkitPro`. To change them, copy
`tools\local_env.example.bat` to `tools\local_env.bat` (ignored by git) and edit it; `pc_env.bat` calls it first.
`RENDERDOC_DIR` there points at your RenderDoc folder.

## 2. Inputs

See [docs/local-inputs.md](docs/local-inputs.md). In short: your extracted disc at `<workspace>\game`, linked with
`mklink /J app\assets ..\game`, and `python tools\xex_info.py app\assets\default.xex` must report title 454107DC,
XDK 2.0.2417.0, entry 0x825B0500.

## 3. Code generation and passes

All commands from the repository root in `cmd.exe` unless stated.

```bat
tools\build_host.bat
```

Builds the generator, `sdk\out\win-amd64\rexglue.exe`.

```bat
powershell -ExecutionPolicy Bypass -File tools\codegen.ps1
```

Writes `app\generated` and `out\renut_image.bin`; log in `out\codegen.log`. Expect 14,803 functions.

```bat
call tools\pc_env.bat && python tools\post_codegen.py
```

About 16 minutes. The log must end `post_codegen: optimised codegen steps done`. Then:

```bat
python tools\direct_calls.py --check
```

Expect 0 still convertible.

Run the whole `post_codegen.py` again after any change to the renderer hook set, to `tools/renut_hook_map_burnout.txt`
or to `app/src/cpu/hot/*.txt`. One pass alone is not enough.

Audits to repeat after a regeneration: `python tools\cc_entry_census.py` (must report none),
`python tools\cc_exit_census.py --reads` (four sites remain, all reaching an unconditional trap that never reads
r0), `python tools\switch_check.py`, `python tools\pointer_fixpoint.py`, `python tools\gap_sweep.py`. Each script's
header documents its arguments.

If the generator cannot run on your machine, the builds can consume an existing generated tree with
`-DREXGLUE_AUTO_CODEGEN=OFF`. Do not work around an operating-system block on the generator.

## 4. Shaders

```bat
python tools\renut_shader_dump.py --image out\renut_image.bin --out out\renut_shader_dump
python tools\burnout_shader_inventory.py
powershell -ExecutionPolicy Bypass -File tools\setup_local_dxc.ps1
```

The first finds the executable's 119 unique Xenos containers, the second 9 more in `graphics\lion*.obj` (128 in
all). The third prepares a local DXC from RenderDoc's library. Shaders are hashed in their original container form;
conversion happens after hashing.

## 5. PC build (reference and debugging)

```bat
tools\build_pc.bat -- -k 0
```

For a new folder the script configures `app\out\pc` with Vulkan, Renut and the renderer hooks on. Output
`app\out\pc\renut.exe` with `renut.pdb`: a Release build with symbols. The equivalent configure line, *untested* in
this exact form:

```bat
call tools\pc_env.bat
cmake -S app -B app\out\pc -G Ninja -DCMAKE_BUILD_TYPE=Release %REX_CMAKE_COMPILERS% -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_USE_D3D12=OFF -DREXGLUE_USE_VULKAN=ON -DREXSDK_DIR=%CD%\sdk -DBANJO_RENUT_RENDERER=ON -DBURNOUT_RENUT_HOOKS=ON -DBANJO_GLSLANG_VALIDATOR=%RENDERDOC_DIR%\plugins\spirv\glslangValidator.exe -DRENUT_DXC_SPIRV_DLL=%RENDERDOC_DIR%\plugins\d3d12\dxcompiler.dll
```

Run it:

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_pc.ps1 -Seconds 600 -Name play1 -Visible -Extra "--renut_gpu_backend=vulkan"
```

## 6. Switch shader package

```powershell
powershell -ExecutionPolicy Bypass -File tools\switch_shaders.ps1
```

Needs the PC build's XenosRecomp and `out\deko3d_tools` (spirv-cross and uam). Output `app\out\renut_switch`:
62 vertex and 66 pixel shaders compile to DKSH.

The uam is the patched one of `app/thirdparty/uam`, CMake target `uam_tool`, not devkitPro's release: the hand-written
GLSL of the host shaders (`RENUT_DEKO3D_HAND_GLSL`, on) calls `dk_h2op`, which the release does not have. Build it
again whenever a sync changes `app/thirdparty/uam`, before the shader package and the Switch builds. It compiles with
devkitPro's own MSYS2 gcc (`pacman -S gcc` there; tried 2026-12-17 with 15.3), with `<devkitPro>\msys2\usr\bin` first in
the path and the Visual Studio CMake and Ninja called by their full paths:

```bat
cmake -S app/thirdparty/uam -B out/deko3d_tools/uam-build -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=C:/devkitPro/msys2/usr/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/devkitPro/msys2/usr/bin/g++.exe ^
  "-DCMAKE_C_FLAGS=-D_GNU_SOURCE -DHAVE_POSIX_MEMALIGN" "-DCMAKE_CXX_FLAGS=-D_GNU_SOURCE -DHAVE_POSIX_MEMALIGN" ^
  "-DCMAKE_EXE_LINKER_FLAGS=-static-libgcc -static-libstdc++"
cmake --build out/deko3d_tools/uam-build --target uam_tool
```

Then copy `msys-2.0.dll` from that folder beside `out\deko3d_tools\uam-build\uam.exe`.

## 7. Switch builds

| Build | Command | Output | Use |
| --- | --- | --- | --- |
| Guard | `tools\build_switch_guard.bat -- -k 0` | `app\out\switch-guard\renut.nro` | Correctness: each machine copy runs beside its original and is compared. Never a speed measurement. |
| Everyday | `tools\build_switch.bat -- -k 0` | `app\out\switch\renut.nro` | Playing and measuring |
| Release | `tools\build_switch_release.bat` | `app\out\switch-pgo-use\renut.nro` | LTO and PGO. Never built for this game. |

All three are deko3d only: `REXGLUE_SWITCH_NVK=OFF`, `PLUME_SWITCH_NVK_LINK=OFF`. A new folder gets the renderer
hooks, RenderDoc's glslangValidator and DXC library from the script. To change one option in an existing folder:

```bat
call tools\pc_env.bat && cmake -DSOME_OPTION=VALUE app\out\switch && tools\build_switch.bat -- -k 0
```

## 8. Stage for the SD card

```powershell
powershell -ExecutionPolicy Bypass -File tools\stage_switch_latest.ps1 -Build app\out\switch-guard -Status "what this build can do"
```

Fills `out\switch_latest\switch\burnout-nx\` with the NRO, `renut.toml` and a `game_root` link, and writes
`BUILD_INFO.txt`. Copy the `switch` folder to the SD card root:

```
sdmc:/switch/burnout-nx/
    burnout-nx.nro
    renut.toml          player settings
    game_root/          the extracted disc, about 3.8 GB
```

Start it from the homebrew menu in application mode. A player file has to be created in game before the menus
open. Buttons map by position (Xbox A is the Switch's B). Logs are written to `sdmc:/switch/burnout-nx/logs/`.

`tools\burnout_sd_maker.bat` opens a window that does all of this from a disc image: it checks the image's
`default.xex`, extracts the disc into `game_root`, takes the NRO from a finished build or runs sections 3 to 7 itself,
and writes `renut.toml`. See [docs/sd-maker.md](docs/sd-maker.md).

Release packaging (`tools\package_switch.ps1`, the web installer) is not adapted to this game yet.

## 9. Common failures

| Symptom | Cause | Remedy |
| --- | --- | --- |
| clang exits 0xC0000005 on a random file | compiler instability seen with clang 23.1.1 | rebuild with `-- -k 0`, retry |
| GCC "internal compiler error: Segmentation fault" | the same, devkitA64 | retry with `set JOBS=3` |
| "SPIR-V CodeGen not available" | Windows SDK DXC | point `RENUT_DXC_SPIRV_DLL` at RenderDoc's `dxcompiler.dll` |
| glslangValidator not found | cached path to a missing tool | set `BANJO_GLSLANG_VALIDATOR` |
| The generator is blocked by the operating system | code-integrity policy | build with `REXGLUE_AUTO_CODEGEN=OFF` from an existing generated tree; change no security setting |
| Configure failed, then `build.ninja` is missing | half-written cache | delete that folder's `CMakeCache.txt`, configure again |
| Link fails on `banjo_hand_*` or `display_sync` symbols | renderer sources not compiled in | `BANJO_RENUT_RENDERER=ON` |
| No picture | `BURNOUT_RENUT_HOOKS=OFF` in that folder's cache | set it ON, rebuild |
| The first PC build runs `post_codegen.py` a second time, over a tree it already processed | `cmake` was configured before any generated source existed, so the code generation edge counts as new | discard `app\generated`, generate from raw, run the pass once, then configure with `-DREXGLUE_AUTO_CODEGEN=OFF` |
| Copies or hooks never reached | one pass run alone | run the full `tools\post_codegen.py` |
| ninja flags ignored by `build_switch*.bat` | arguments go to `cmake --build` | put `--` before ninja flags |
| PC run: "no GPU emulation loaded" | one of the two reference keys missing | `--banjo_renderer=emulated --gpu_plugin=xenos` together |
| PC run shows nothing, no captures | a minimised window has no swapchain | `run_pc.ps1 -Visible` |
| "no function with name 'dk_h2op'" | devkitPro's uam in `out\deko3d_tools` | build `uam_tool` (section 6) |
| PC run: pipelines fail at the race | D3D12 backend | `--renut_gpu_backend=vulkan` |
