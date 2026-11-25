# Local inputs: what is not in this repository and how to supply it

Nothing made from the game is committed. A fresh clone therefore cannot build or run until the items below exist on
your computer. Each is either yours to supply or made locally by a tool in this repository.

## You supply

| Input | Where the port expects it | Notes |
| --- | --- | --- |
| The extracted Burnout Revenge disc (Xbox 360, title `454107DC`) | `<workspace>\game`, linked as `app\assets` | From your own disc. `tools/extract_iso.py` extracts an ISO; `tools/stfs_extract.py` extracts LIVE, PIRS or CON packages. The folder must contain `default.xex`. |
| Switch keys and firmware, for the emulator only | Your emulator profile, outside the repository | From your own console. Never copy them into the repository. |
| A Switch running custom firmware, for console tests | n/a | The NRO runs from the homebrew menu in application mode. |

### The executable this port was made for

| Field | Value |
| --- | --- |
| File | `default.xex`, 7,385,088 bytes |
| SHA-256 | `5258c75d9ae649ed4fb71d4e2fe8808545db16092cfe764ea1a2504f5aae2e2d` |
| SHA-1 | `4e514b68dc5a80165c21b289f4f2cf1390979932` |
| Title ID / media ID | `454107DC` / `223759FA` |
| Original PE name, version | `Burnout4_External.pe`, 0.0.0.4 |
| XDK | 2.0.2417.0 |
| Load address, entry point, image size | `0x82000000`, `0x825B0500`, `0x00DA0000` |

`python tools\xex_info.py app\assets\default.xex` prints these fields. If your file differs, stop: the function
boundaries, the hook map, the copy lists and every address in the renderer hooks are wrong for it. No title update
and no DLC are used.

Link the game folder (cmd, from the repository root):

```bat
mklink /J app\assets ..\game
```

## Made locally, never committed

| Output | Made by | From | Location (ignored) |
| --- | --- | --- | --- |
| Generated game code, about 120 MB | `tools\codegen.ps1`, then `tools\post_codegen.py` in full | `default.xex`, `app/renut_config.toml`, `app/config/*`, `app/overrides.toml` | `app/generated` |
| Machine copies of hot functions | `tools/localize_native.py`, run by the post-codegen pass | the generated code and `app/src/cpu/hot/*.txt` | `app/generated/hot` |
| Decrypted image | the code generator (`REXGLUE_DUMP_IMAGE`) | `default.xex` | `out/renut_image.bin` |
| Shader containers (128) | `tools/renut_shader_dump.py`, `tools/burnout_shader_inventory.py` | the image and the game's assets | `out/renut_shader_dump` |
| Translated shaders and the Switch shader package | the PC build's XenosRecomp, `tools/switch_shaders.ps1` | the containers | `app/out/renut_switch`, build folders |
| DXC with SPIR-V output, for the build | `tools/setup_local_dxc.ps1` | RenderDoc's `dxcompiler.dll` and the Windows SDK | `app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin` |
| Python xxhash fallback | `tools/build_python_xxhash.bat` | vendored xxHash | `out/python` |
| Executables, NROs, ELFs, symbols | the builds | all of the above | `app/out/*`, `sdk/out` |
| Captures, logs, profiles, saves, census reports | test runs and tools | runs | `out/` |

`out/` also holds this project's working evidence (run logs, RenderDoc captures, console screenshots). It stays on
the machine that made it because captures and screenshots contain the game's picture and data.

## Tools you install

Listed with verified versions in [BUILDING.md](../BUILDING.md). None is downloaded by the build
(`FETCHCONTENT_FULLY_DISCONNECTED=ON`).

## Limits of a fresh clone

- The code generator must run on your machine. On the development PC a Windows code-integrity policy blocked a newly
  linked generator once; the port then built from the generated tree it already had (`-DREXGLUE_AUTO_CODEGEN=OFF`).
  A clone has no such tree, so if the generator cannot run, nothing builds.
- Function discovery was done with tools in this repository and its results are committed (`app/config/renut_funcs.toml`,
  `app/overrides.toml`), so generation from a clone should reproduce the same 14,803 functions. That has not been
  re-run from a clean clone: see [docs/testing.md](testing.md).
- Three FFmpeg configuration headers (`sdk/thirdparty/FFmpeg/config.h`, `libavutil/avconfig.h`,
  `libavutil/ffversion.h`) are committed here although FFmpeg's own ignore file hides them: the build needs them and
  the base snapshot did not carry them.
