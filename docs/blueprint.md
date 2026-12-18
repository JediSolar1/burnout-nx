<!-- Sanitized copy of the project's local blueprint: machine paths and network addresses are placeholders. -->
# burnout-nx technical blueprint

Burnout Revenge (Xbox 360, title `454107DC`) as a static recompilation for the Nintendo Switch, with a Windows
build as the reference platform. This is a standalone handoff: it assumes no access to earlier conversations.

**Snapshot examined:** the working tree at `<workspace>\burnout-nx` on 2026-11-24, about 04:50 CST
(10:50 UTC). Git branch `master`, **no commits at all**, every file untracked, so there is no commit hash to cite.
The tree is identified here by file dates and by two build hashes (SHA-256, first 12 hex digits): staged NRO
`D857DB620E8B` (built 02:57), current guard NRO `7E110D10DA00` (built 04:11). Another session was still editing
`app/src/renut_engine/gpu/d3d/hooks/state.cpp` (04:40) while this was written.

**How this was produced:** by reading code, configuration, scripts, documentation, logs and captures. Nothing was
built, run on PC, run in the emulator or run on a console for this document, and no implementation file was
changed. Every status claim carries one of these marks:

| Mark | Meaning |
| --- | --- |
| **[seen]** | I read the file, log line or capture that shows it, today. |
| **[logged]** | The port's own notes or progress log record it; I did not repeat the run. |
| **[inferred]** | My reading of code or evidence; not demonstrated by a run. |
| **[untested]** | A procedure or proposal nobody has executed in this form. |

The two files that stay current after this page goes stale are `burnout-nx/docs/burnout-notes.md` (findings and
decisions) and `burnout-nx/docs/burnout-progress.md` (the chronological log, read it to its end).

**Changes since the snapshot (2026-11-24/25), each [seen] in a build or capture unless marked:**

- **Black sky: cause found and fixed.** XDK 2.0.2417's CreateIndexBuffer takes format 0 or 1; Renut's hook read the
  reference XDK's format and gave 16-bit buffers no byte swap. The sky dome's indices were garbled: collapsed on
  deko3d (black), garbage on PC Vulkan (grey and streaked, so the PC sky was never a correct reference). Fix in
  `hooks/resource.cpp`; verified on PC Vulkan with RenderDoc; console check outstanding [untested on hardware].
- **Name-entry keypad: cause found and fixed** in `sdk/src/kernel/xam/xam_ui_switch.cpp` (the game asks with flags
  0x30000064; letters were dropped whenever digits were asked) [untested on hardware].
- **The everyday Switch build** has the renderer hooks again and builds [not run].
- **Emulator's black 3D scene:** every pass is right up to the final colour-grading draw, which writes zero in
  Ryujinx; Ryujinx shows one of its four textures missing. The stale-constant theory (section 7.2) is withdrawn: with
  ring uploads the bloom passes are right, and the pushed-constant verifier reports 0 wrong registers.

---

## 1. Purpose and current status

### 1.1 What it is

burnout-nx turns the Xbox 360 executable of Burnout Revenge into native code and runs it on the Switch as a
homebrew NRO. The player supplies their own extracted game disc on the SD card; the NRO holds the recompiled game
code, a replacement for the Xbox system libraries, and a native renderer. The intended experience is the original
game, pixel-identical by default at 1280x720, started from the homebrew menu like any other application, with the
Xbox button layout and the game's own saves.

It is built from the "ultimate base" (`renut_nx_ultimate_base-main`), a shared code base for such ports that ships
configured for another game (Beautiful Katamari). The port is the work of moving that base to this game.

### 1.2 What works, partly works, and is missing

| Area | State | Mark |
| --- | --- | --- |
| Code generation, function discovery, calling-convention audits | Done. 14,803 functions. | [logged] |
| PC, Renut renderer, Vulkan backend | Intro movie, menus, a Traffic Attack race with HUD, results, back to the event menu; 300 s without a crash or error line (run `renut38`). | [logged] |
| PC, Renut renderer, D3D12 backend | Broken: three pipelines fail to build at the race, then a crash in plume's query pool. | [logged] |
| PC, SDK's emulated GPU (diagnostic reference) | Boots, videos, save and load, races. | [logged] |
| Switch NRO in Ryujinx | Title, Save/Load, menus, a race, pause menu, no error line. Picture faults: movies black, sky black, and in most runs the whole 3D scene black behind the HUD. | [logged]; black menu background [seen] in `out/emu_runs/emu_renut9` |
| Switch NRO on a real console | One run (`out/console_runs/hw1`): boot, intro movies with picture, a player file created and saved, menus, a full race, replay, results, back to the menu. No crash. Faults: sky black, menu backgrounds black, the name-entry keyboard is a numeric keypad, per-frame renderer counters read 0 in the profile log. | [logged]; race and menu screenshots and the profile log [seen] |
| Machine copies of hot functions | 241 made. PC: 216 reached, 0 differences. ARM in Ryujinx: up to 215 reached, 0 differences. | [logged]; 197 reached in `emu_renut9` [seen] |
| Everyday (non-guard) Switch build with the renderer | Missing. `app/out/switch` is from 2026-11-22 with the renderer hooks off. | [seen] |
| Performance work, console A/B, PGO + LTO | Not started. | [seen] |
| Release package, web installer | Missing. `dist/switch/README.txt` still describes Katamari. | [seen] |
| Git history | Missing. | [seen] |

Speed: the only hardware numbers come from the guard build, which runs every machine copy twice to compare it. They
are not a performance result. For the record, that run logged about 60 fps in movies and menus and 22 to 33 fps in
the race, handheld, CPU at 1020 MHz [seen in `rex_profile.log`].

### 1.3 How it got here, and what that changed

| Date | Change | Effect on the design |
| --- | --- | --- |
| 2026-11-19 | Fresh copy of the base, Katamari's game layer removed (addresses, hooks, copy lists, PGO, tomls). | Every renderer hook was left unbound; 704 handler identifiers neutralised (`out/unbound-renderer-symbols.json`). |
| 2026-11-20 | Windows Device Guard blocked a freshly linked code generator. | `REXGLUE_AUTO_CODEGEN` option added; the PC build consumes the existing generated tree. Regeneration is manual. |
| 2026-11-22 | First PC boot on the emulated GPU; first NRO; 241 machine copies; static Direct3D census. | Established that this XDK is not a shifted version of the renderer's reference XDK: layout work is by field, and in places by code. |
| 2026-11-22 | Renut hooks bound (276 by tool). | Renut replaces the game's Direct3D whole and owns the device. |
| 2026-11-24 | Four XDK differences found and handled; Renut plays a race on PC. | Shadow headers, the game's constant tag words, bind counts (section 4). |
| 2026-11-24 | `hooks/resource.cpp` overwritten by accident and rebuilt. | A rule against rewriting source with PowerShell pipes; a copy at `out/resource_cpp_rebuilt_2026-11-24.cpp`. |
| 2026-11-24 | Switch guard build with Renut; Ryujinx runs; first console run. | The console shows a better picture than the emulator: emulator-only faults must not drive fixes. |

---

## 2. Requirements and constraints

### 2.1 Functional requirements

1. Run the unmodified game from the player's own extracted disc, with no title update or DLC (none exists in the inputs).
2. Draw with Renut on deko3d. The Switch build must not link NVK (`REXGLUE_SWITCH_NVK=OFF`, `PLUME_SWITCH_NVK_LINK=OFF`).
3. Pixel-identical to the original by default. Anything that changes the picture is a separate config and the owner's decision.
4. Saves, audio, video playback and pad input work as on the Xbox 360.
5. Ship as a folder on the SD card: NRO, one settings file, the game folder.

### 2.2 Platform and toolchain (as installed on the build PC) [seen]

| Item | Version or location |
| --- | --- |
| Host OS | Windows 11 Pro 10.0.26200 |
| MSVC headers and libraries | Visual Studio 2022 Build Tools, `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` |
| CMake, Ninja | VS-bundled CMake 3.31.6-msvc6, Ninja 1.12.1. Not MSYS2's cmake (it mangles Windows paths). |
| PC compiler | LLVM clang 23.1.1, `C:\Program Files\LLVM\bin`, MSVC ABI, `lld-link`, `-march=x86-64-v2` |
| Switch compiler | devkitA64 GCC 16.1.0, `C:\devkitPro` with libnx and deko3d (`portlibs/switch/lib/libdeko3d.a`) |
| Python | 3.13.15 under `%LOCALAPPDATA%\Programs\Python\Python313`; Pillow present; the `xxhash` package absent (a local fallback is built from vendored source by `tools/build_python_xxhash.bat`) |
| uam (GLSL to DKSH) | the patched one of `app/thirdparty/uam` (target `uam_tool`, BUILDING.md section 6) |
| DXC with SPIR-V output | RenderDoc 1.46's `plugins/d3d12/dxcompiler.dll` (1.8.2407.7). The Windows SDK's DXC cannot emit SPIR-V. |
| glslangValidator, spirv-cross | RenderDoc 1.46's `plugins/spirv/` |
| RenderDoc | 1.46, `<workspace>\RenderDoc_1.46_64` |
| Emulator | A patched Ryujinx, `ryujinx-banjo-nx-2026-10-21\build\Ryujinx.exe`, firmware 20.5.0 in its profile, .NET 10 runtime |
| Test console | Switch at <console-ip>, FW 20.1.0, Atmosphere 1.12.2, sphaira, an MCP server on port 4150 [logged] |

Exact package versions of libnx and deko3d were not read (the files carry no version string I checked); record them
with `pacman -Q` in devkitPro's MSYS2 before a rebuild elsewhere.

### 2.3 Inputs the user must supply

| Input | Where it goes | How it is obtained |
| --- | --- | --- |
| The game: an extracted Burnout Revenge disc (Xbox 360, title 454107DC, executable 0.0.0.4) | `<workspace>\game`, linked as `burnout-nx\app\assets` | Dumped by the owner from their own disc. `tools/extract_iso.py` extracts an ISO; `tools/stfs_extract.py` extracts LIVE, PIRS or CON packages. |
| Switch keys and firmware for the emulator | The Ryujinx profile `%APPDATA%\Ryujinx\burnout` | Dumped by the owner from their own console. Never copied into the repository. |
| Method documentation | `renut-nx-master\renut-nx-master\docs` (the folder name is doubled) | Supplied with the base. Read-only. |

Nothing made from the game is committed or distributed: `app/assets`, `app/generated`, `out/`, `app/out/`, NROs,
ELFs, shader packages and captures are all in `.gitignore`. A released NRO contains recompiled game code, so the
release model is a web installer that builds the package in the player's browser from their own files (section 5.8).

### 2.4 Constraints

- **Memory.** The game fills the Xbox 360's 512 MB with its own allocations. Renut's record heap had to be cut from
  64 MiB to 16 MiB first (`guest/guest_records.cpp`) or the game's first textures found no room.
- **Storage.** The game folder is about 3.8 GB; the guard NRO 51.6 MB; the generated source about 100 MB in 192
  files; a full set of build folders tens of GB. About 101 GiB was free on `G:` [seen].
- **CPU target.** The console's A57 cores at 1020 MHz decide performance. The PC and the emulator are proxies for
  correctness only.
- **Process rules set by the owner** (still in force): no subagents; no downloads; no pushes; no system, firewall
  or security changes; one build at a time; no build during an emulator run; one Ryujinx at a time and stop only
  your own process; console runs and PGO only on the owner's explicit word; on the console touch only
  `sdmc:/switch/burnout-nx` and delete nothing; no commits until the owner gives their GitHub noreply address.
- **Shared PC.** Another session runs `python` and `make` jobs for an unrelated project. Leave them alone; an
  emulator run that overlaps one is void. Never screenshot the screen or a window on this PC.

### 2.5 Non-goals

Online play, a title update or DLC, the SDK's emulated GPU on the Switch, NVK, a PC release, and any feature the
base carried for other games that has not been qualified here (photo mode hooks, widescreen camera hooks,
game-specific keyboard layouts were removed).

---

## 3. Architecture and execution flow

### 3.1 Components

```mermaid
flowchart TD
    XEX["default.xex<br/>PowerPC, XDK 2.0.2417"] --> GEN["ReXGlue code generator<br/>sdk/ -> rexglue.exe"]
    GEN --> POST["post-codegen passes<br/>tools/post_codegen.py"]
    POST --> GENSRC["app/generated<br/>one C++ function per guest function"]
    GENSRC --> APP["renut executable / NRO"]
    COPIES["Machine copies<br/>app/src/cpu/hot + banjo_hot_*"] --> APP
    SDK["ReXGlue SDK runtime<br/>kernel, files, audio, video, input, threads<br/>Horizon layer on Switch"] --> APP
    RENUT["Renut renderer<br/>app/src/renut_engine/gpu<br/>hooks replace the game's Direct3D"] --> APP
    RENUT --> PLUME["plume<br/>app/thirdparty/plume"]
    PLUME --> DEKO["deko3d (Switch)"]
    PLUME --> VK["Vulkan (PC, works)"]
    PLUME --> D3D12["D3D12 (PC, fails)"]
    SHD["Game shaders, 128 Xenos containers"] --> XR["XenosRecomp<br/>app/thirdparty/reblue-XenosRecomp"]
    XR --> SPV["SPIR-V"] --> GLSL["SPIRV-Cross + tools/deko3d_glsl_opt.py"] --> DKSH["uam -> DKSH"]
    DKSH --> APP
```

| Component | Responsibility | Where |
| --- | --- | --- |
| Generated game code | Every guest function as a C++ function `sub_XXXXXXXX(PPCContext&, uint8_t* base)`; guest memory is a host mapping at `base`, big-endian. | `app/generated` (ignored) |
| Post-codegen passes | Source-to-source rewrites: flush-mode flow, read-only constant folding, single floats, vector forms, direct calls, stack forwarding, store cards, machine copies. | `tools/post_codegen.py` and the passes it calls |
| SDK | Xbox kernel and XAM exports, virtual file system, XAudio and XMA, video, input, threads; on the Switch a layer over libnx. | `sdk/` |
| App layer | Application class, built-in settings, this game's keys, captures, profilers, game menu overlay. | `app/src/main.cpp`, `renut_app.h`, `burnout_keys.cpp` |
| Renut | Direct3D-level renderer: owns the device, the state, resources, shaders, draws, presents. | `app/src/renut_engine/gpu` |
| plume | Graphics abstraction with deko3d, Vulkan and D3D12 backends. | `app/thirdparty/plume` |
| Machine copies | Faster forms of hot functions, each checkable against its generated original. | `app/src/cpu/banjo_hot_*.cpp/.h`, lists in `app/src/cpu/hot` |

### 3.2 Repository map

Workspace root `<workspace>`:

| Path | Contents |
| --- | --- |
| `burnout-nx\` | The port. The only folder the work may change. |
| `renut_nx_ultimate_base-main\` | The base. Read-only. |
| `renut-nx-master\renut-nx-master\docs\` | Method docs. Read-only. |
| `renut_nx_ultimate_installer-main\` | Web installer template. Read-only. |
| `game\`, `update\`, `dlc\` | Extracted disc (3.8 GB); the other two are empty. |
| `out\burnout-ultimate-handoff\` | 12 patches plus README for the base: fixes that are not this game's own. |
| `Burnout NX - latest Switch build (copy to SD).lnk` | Shortcut to `burnout-nx\out\switch_latest`. |
| `.mcp.json` | Registers the test console's MCP server under the name `switch`. |

Inside `burnout-nx`:

| Path | Contents |
| --- | --- |
| `app/CMakeLists.txt` | The project (62 KB): all `BANJO_*`, `SASRT_*`, `BLUR_*` build options. |
| `app/cmake/banjo_renut_gpu.cmake` | Renut's target; defines `BURNOUT_RENUT_HOOKS` (default OFF). |
| `app/renut_manifest.toml`, `renut_config.toml` | Code generation entry (`assets/default.xex` to `generated/`) and generator switches. |
| `app/config/renut_funcs.toml`, `app/overrides.toml` | Function boundaries with the evidence for each. |
| `app/burnout_switch_defaults.toml`, `burnout_switch.toml` | Settings compiled into the NRO; the player's default file. |
| `app/src/main.cpp` | `REX_DEFINE_APP(renut, RenutApp::Create)`. |
| `app/src/renut_app.h` | `RenutApp`: the lifecycle hooks (3.3). |
| `app/src/burnout_keys.cpp` | This game's settings keys. |
| `app/src/cpu/` | Self-checks (`banjo_codegen_checks.cpp`), the copy runtime (`banjo_hot_guest.cpp`, 12 shard files), `burnout_crash_stack.cpp`. |
| `app/src/cpu/hot/` | `localized_bulk.txt` (242 lines), `localized.txt` and `hand.txt` (empty). |
| `app/src/renut_engine/gpu/d3d/` | `d3d.h` (device image), `d3d_native.h` and `d3d_native_state.cpp` (native state, state tables), `hooks/` (`device.cpp`, `state.cpp`, `draw.cpp`, `resource.cpp`, `shader.cpp`). |
| `app/src/renut_engine/gpu/render/` | Draws, pipelines, textures, surfaces, formats, vertex formats, SMAA, shader library, upload ring. |
| `app/src/renut_engine/gpu/backend/` | Render thread, command queue (`queued.cpp`), present and capture (`present.cpp`), video. |
| `app/src/renut_engine/gpu/guest/` | Records in guest memory (`guest_records.cpp`), callbacks, command buffers. |
| `app/src/renut_engine/gpu/banjo_renut_select.h` | Renderer choice and the hook macros. |
| `app/src/profiler/`, `app/src/native/` | Switch and PC profilers; the PNG capture (`nfsmw_nativo_captura.cpp`). |
| `sdk/` | ReXGlue SDK, generator, Horizon layer, `sdk/tests`. |
| `tools/` | About 250 scripts: builds, passes, census tools, shader tools, run scripts. |
| `docs/` | `burnout-notes.md` and `burnout-progress.md` are the port's; the rest are the base's and describe Katamari. |
| `out/` | Local only: logs, runs, captures, census reports, the staged build. |

### 3.3 Startup, run, shutdown

From `app/src/renut_app.h` and `app/src/renut_engine/gpu/overlay/app_integration.cpp` [seen in code; the order
inside the SDK's `ReXApp` was not traced]:

1. `main.cpp` creates `RenutApp` with the generated image description (`PPCImageConfig`).
2. **Settings.** `BuiltInConfig()` returns the text compiled from `app/burnout_switch_defaults.toml`; then
   `renut.toml` beside the executable is read over it (`OnConfigurePaths` sets `config_path`). If `renut.toml` is
   missing, the player's default (`app/burnout_switch.toml`) is written there.
3. **Paths.** With no game path given, `game_root` beside the executable is used: on the Switch
   `sdmc:/switch/burnout-nx/game_root`.
4. **`OnPreSetup`.** Applies master switches. If `banjo::renut_gpu::Active()` (settings key `banjo_renderer =
   "renut"`), `renut::gpu::ConfigureRuntime(config)` puts the SDK in detached mode: no SDK graphics system and no
   GPU plugin. Otherwise the SDK's GPU is used (PC diagnostic).
5. **`OnFinalizePaths`** calls `StartRenutRenderer()`: the plume device and swapchain come up before the game
   starts. On the PC a path wizard may appear unless the given game folder holds `default.xex`.
6. The SDK loads the XEX, registers the function table, runs an instruction self-check (44,534 forms on x86,
   45,134 on AArch64 [logged]) and starts the guest main thread at 0x825B0500.
7. **`OnPostSetup`.** Small-block arena, DLC installer (nothing to install here), the enhancement log line,
   profilers, the PNG capture (through `renut::gpu::CaptureFrame` under Renut), the PGO writer in instrumented builds.
8. **Run.** The game calls its Direct3D; hooked functions go to Renut's handlers, which update the device image and
   queue work for the render thread. The Swap hook presents. Every 10 s the renderer logs its report lines
   (`[renut]`, `[hot]`, `[verify]`).
9. **`OnShutdown`.** `renut::gpu::ShutdownRenderer()`, profilers and capture stopped. Test runs are normally ended
   by killing the process, so logs are written unbuffered (`log_file_writer = false`).

**Errors.** A guest fault on the PC writes `app/out/pc/burnout_crash_stack.txt` (Windows build only). On the Switch,
logs go to the port's SD folder (`logs/renut_001.log`, `deko3d.log`, `rex_stderr.log`, `rex_profile.log`) [seen in
the emulator's SD folder and in `hw1`]. There is no
user-facing error screen that I found.

### 3.4 Threads and ownership [inferred from code and logs unless marked]

- **Guest threads** run generated code. The main thread is "Main XThread"; guest thread stacks are pooled, 8 MB each.
- **Audio worker** is a host thread that calls the game's XAudio render callback. It must seed its floating-point
  control word like a guest thread (`XHostThread::Execute`, `sdk/src/system/xthread.cpp`); without that the PC build
  crashed 9 s into boot [logged].
- **Render thread** (`backend/render_thread.cpp`) consumes Renut's queue (a lock-free ring) and talks to plume.
  Guest threads capture device state per draw (`backend/queued.cpp`) and never touch the GPU directly.
- **uam thread** compiles shader variants on the Switch at run time unless a DKSH cache supplies them.
- **Resource ownership.** Renut's records for device, textures, buffers, shaders live in a heap of its own inside
  guest memory, in the reference XDK's layout. Resource *data* memory is allocated through the game's own allocator
  (`sub_821F8968`, freed with `sub_821FE818`), because this game's Direct3D allocated that way. Headers the game
  builds itself are mirrored as shadow headers (4.3).
- **Lifetime.** A host-side bind count keeps bound records alive until the last unbind (4.5).

### 3.5 Formats and interfaces

| Thing | Format |
| --- | --- |
| Game shaders | Xenos microcode containers, version 0x0E only (no 0x11 found). Hashed in original form, converted after hashing. |
| Switch shader package | GLSL text package plus a generated `shader_cache_switch.cpp` in `app/out/renut_switch`; variants compiled to DKSH on the device and cached (`deko3d_shaders.bin`, `pipeline_list.bin` beside the NRO). |
| Settings | TOML, flat `key = value`. Any key can also be given on the PC command line as `--key=value`. |
| Input script | `input_script = "20:START,24:A,..."`: seconds after start and button; `input_script_sticks` for stick input. While a script is set, the real pad is ignored. |
| Copy lists | One line per function: `<address> <free text>`; a trailing `off` keeps the generated form. |
| Hook map | `tools/renut_hook_map_burnout.txt`: `<Direct3D name> <sub_ address> <C | L | ?> <evidence>` (C: bind, L: leave to the game). |

---

## 4. Critical implementation details

### 4.1 The executable [logged; from `tools/xex_info.py`]

| Field | Value |
| --- | --- |
| Title ID / media ID | 454107DC / 223759FA |
| Original PE | `Burnout4_External.pe`, version 0.0.0.4 |
| XDK | 2.0.2417.0 (statically linked libraries; kernel imports xam.xex and xboxkrnl.exe) |
| Load address | 0x82000000. The PE's preferred base stays 0x00400000: tools that assumed the two are equal were fixed (`tools/ro_constants.py`, `ro_constants_cfg.py`). |
| Entry point | 0x825B0500 |
| Image size | 0x00DA0000 |
| Code range | 0x82090000 to 0x825DD7E8 |
| Direct3D library | 0x82370258 to 0x8239FDF0; device functions 0x82379F58 to 0x82389278; 141 functions have callers outside the range |

Function discovery beyond the generator's own: two tail-only entries by hand (`0x8256C6F0` ends `0x8256C704`;
`0x8256DB78` ends `0x8256DC40`, `app/config/renut_funcs.toml`), 39 by `tools/pointer_fixpoint.py`, 35 by
`tools/gap_sweep.py` (`app/overrides.toml`, each with its evidence). Three jump tables with unknown bounds were
checked by hand: 8236B374 (5 cases), 8250BA38 (21), 825A3C28 (8). No override needed.

Generator switches that stay conservative (`app/renut_config.toml`): `non_volatile_as_local = false`,
`elide_lr_stores = false`, `non_argument_as_local = false`.

### 4.2 How Renut attaches

Renut does not patch the game's Direct3D; it replaces it. Each handler is registered with `BANJO_RENUT_HOOK(sub_X,
function)` or `BANJO_RENUT_HOOK_RAW(sub_X)` (`banjo_renut_select.h`). With `BURNOUT_RENUT_HOOKS=1` the macro defines
`sub_X` itself: it calls the handler when Renut is active and the generated original `__imp__sub_X` otherwise. With
the option off, handlers compile but override nothing.

Consequences that are easy to miss:

- Any Direct3D function the game calls must be hooked or shown harmless, because Renut's device is not the layout
  the game's unhooked Direct3D code expects.
- Direct calls are resolved at post-codegen time (`tools/direct_calls.py`). After changing the hook set or the copy
  lists, the **full** `tools/post_codegen.py` must run, or callers keep calling `__imp__sub_X` directly and bypass
  the hook. This cost five guard runs on 2026-11-22.
- Binding is done by `tools/renut_hook_remap_burnout.py` from `tools/renut_hook_map_burnout.txt` and from the game's
  own state tables. Result: 276 of 356 hooks bound, plus 19 lines the port added by hand; report in
  `out/d3d_census/remap_report.txt` [logged]. Unbound: internals unreachable once every entry point is hooked, and
  features this XDK lacks (command buffers, exports, tessellated draws, array and line textures, HiZ and line-width
  states).

### 4.3 Game-built resource headers (shadow headers)

The game builds texture, vertex buffer and index buffer headers itself (statically linked XGraphics and its
loader) in this XDK's layout:

| Field | XDK 2.0.2417 (this game) | Renut's reference layout |
| --- | --- | --- |
| Reference count | low byte of `Common` (shaders and declarations: a count at +4) | separate field |
| Resource type | `Common` bits 16 to 18 | elsewhere |
| Lock count | `Common`, steps of 0x1000 | elsewhere |
| Bind count | `Common`, steps of 0x80000 | none (this XDK only) |
| Texture format words | six words from +16 | from +28 |
| Vertex buffer fetch words | +12 | differs |
| Index buffer address, size | +12, +16 | differs |
| Surface parent | +44 | differs |

Decision: Renut's readers stay as they are. Each game-built header gets a **shadow header** in Renut's layout,
refreshed where it is used: `native::BurnoutTextureHeader`, `BurnoutVertexBufferHeader`, `BurnoutIndexBufferHeader`
(declared in `d3d/d3d_native.h`, defined in `d3d/hooks/resource.cpp`). They are applied at SetTexture,
SetStreamSource, SetIndices, at the top of the lock, unlock, level and dimension hooks, and for a resolve's
destination (`hooks/draw.cpp`). A shadow is never destroyed, is one size for every kind (the game reuses an address
for another kind), and its reference count is set once. `D3DResource_GetType` for a game-built header is answered
by the game's own function, because XGOffsetResourceAddress (`sub_823991C0`) uses it to locate a header's address.

Rejected alternative: rewriting Renut's readers for this XDK's layout. It would touch every reader and fork the
shared renderer.

Symptom when this is wrong: every movie draw sampled a 1x1 placeholder (black picture); frame textures had address 0.

### 4.4 Shader-constant dirty tags

This XDK's SetVertexShaderConstantF and SetPixelShaderConstantF exist both inline in game code and as real
functions (`sub_8237A088`, `sub_8237A1D0`). The inline forms copy registers to the same place as the reference XDK
(+0x780 vertex, +0x1780 pixel) but set their dirty groups in device words **+16 (vertex) and +24 (pixel)**. In
Renut's layout those are `m_Pending[2]` and `m_Pending[3]`.

Decision (`d3d/d3d.h`: `kBurnoutInlineConstantTags = true`, `kBurnoutVertexTagWord = 2`, `kBurnoutPixelTagWord =
3`): those words belong to the game. The native layer does not write `m_Pending[2..4]`, and a draw's capture reads
word 2 as vertex groups and word 3 as pixel groups besides words 0 and 1 (`backend/queued.cpp`). `FlushStatePackets`
(`d3d/d3d_native_state.cpp`, called at every Clear and Resolve) was clearing bits in those words and now leaves them.

Assumption this rests on: nothing reads words 2 to 4 on the immediate path. That holds while the game records no
command buffers, and this XDK has none.

Symptom when this is wrong: about half of the frames black, because constants reached the GPU only with a frame's
first whole device copy.

### 4.5 Bound resources stay alive

This XDK adds 0x80000 to `Common` on SetTexture, SetStreamSource, SetIndices and SetRenderTarget, and destroys a
resource at the last unbind once the application's count is also zero. The game relies on it and releases resources
that are still bound. Renut's reference XDK has no such count.

Decision: a host-side bind count per record, `BindSwap(slot, now)` in `hooks/resource.cpp` (slots 0 to 31 are
textures; see the comment in `d3d_native.h`), with the destroy deferred to the last unbind.

Not covered: shaders and vertex declarations, which this XDK also counts on bind (at +4).

Symptom when this is wrong: heap corruption at the race's loading. It was found with a quarantine switch
(`kBurnoutQuarantine` in `guest/guest_records.cpp`, off) that showed fence stamps written into freed records.

### 4.6 State call tables and state numbering

The game's inline SetRenderState, SetSamplerState and GetRenderState read call tables from the device.

| Table | This game (offset, entries) | Reference layout |
| --- | --- | --- |
| SetRenderStateCall | +0x60, 97 | +0x40, 101 |
| SetSamplerStateCall | +0x1E4, 20 | +0x1D4, 20 |
| GetRenderStateCall | +0x234, 97 | +0x224, 101 |
| GetSamplerStateCall | +0x3B8, 20 | +0x3B8, 20 |

Both end at 0x408, and from there the public part matches (texture fetch constants at 0x480, vertex constants at
0x780). The game's own tables are in the image: render states at **0x82699330** (97 records of 12 bytes: getter,
setter, default), sampler states at **0x826997C0** (20). `InitializeStateTables` (`d3d_native_state.cpp`, constants
`kRenderStateTable`, `kSamplerStateTable`, offsets in `d3d_native.h` namespace `off`) fills the device from the
game's table in the game's order and routes each entry to Renut's handler for the matching reference state.

Index map: states 10 to 56 match one to one. This game's state 57 is extra (its setter `sub_8237C380` only stores
a value; Renut's hook sets nothing and returns 0). Reference states 57 to 95 are this game's 58 to 96. Reference
states 96 to 100 (HiZEnable, HiZWriteEnable, LastPixel, LineWidth, Buffer2Frames) do not exist here and get
**assumed** defaults (HiZ automatic, line width 1.0).

**Fragile:** the `Device` struct in `d3d/d3d.h` still declares the reference layout, with `static_assert`s for
+0x40, +0x1D4, +0x224 and 101 entries, while the tables are written through raw `off::` offsets at this game's
positions. Both views address the same bytes. Anything that reads `m_SetRenderStateCall[i]` through the struct
would read the wrong slot [inferred; I did not search every use].

### 4.7 Other addresses the renderer depends on [seen in source comments and constants]

| What | Address | Where used |
| --- | --- | --- |
| XDK build qword (holds 2.0.2417.0) | 0x826998B8 | `hooks/device.cpp` `kGlobalQwordVa` |
| VdGlobalDevice import slot (kernel variable 0xFFCAE000) | 0x820007A0 | `hooks/device.cpp` `kVdGlobalDeviceImportSlot` |
| D3DCAPS9 that GetDeviceCaps copies (304 bytes) | 0x82048470 | `hooks/device.cpp` `kDeviceCapsVa` |
| Format table (64 words) | 0x820482D0 | `hooks/resource.cpp`, `d3d_native_state.cpp` `kFormatTable` |
| Game allocator, free | `sub_821F8968`, `sub_821FE818` | `hooks/resource.cpp` `GameXMemAlloc`, `GameXMemFree` |
| GetCurrentThreadId | `sub_825AF9E8` | `hooks/device.cpp` |
| InitializeApiState | `sub_8238CF38` | evidence for 4.6 |
| Swap (only VdSwap caller) | `sub_82388B58` | hook map |
| InsertCallback | `sub_82383108` | the movie player waits for its callback; unbound, no frame presents |
| BeginTiling / EndTiling / SetPredication | `sub_823836C0` / `sub_82383AF8` / `sub_82383588` | the game uses predicated tiling |
| Resolve / Clear | `sub_82387920` / `sub_82381838` | hook map |
| SetBlendState (packed register value) | `sub_8237DB88` | new hook in `hooks/state.cpp` |
| Queries: create, release, issue, get data | `sub_82384AF0`, `82384BE0`, `82384D28`, `82384ED0` | replaced with stubs: an occlusion query always answers "many pixels". **Not exact.** |

All of these were derived by reading this executable (version 0.0.0.4). They apply to no other build of the game.
The full list with evidence is `tools/renut_hook_map_burnout.txt`; the device-layout comparison tables are in
`docs/burnout-notes.md` ("Direct3D census", "Render-state pairing").

### 4.8 The CPU side

- **Calling convention.** Register liveness for machine copies relies on the Xbox 360 convention.
  `tools/cc_entry_census.py` reports none. `tools/cc_exit_census.py` leaves four sites of 6,250, all reaching an
  unconditional `twi 31,r0,22` at 8238C1EC or 825B6474 whose generated body never reads r0. Hence
  `SASRT_REG_LIVENESS_EXIT_ABI=1`, `SASRT_REG_LIVENESS_HOOKS_ABI=1`, and conservatively `BANJO_DEAD_DEFS_NO_ABI=1`
  (set in `tools/pc_env.bat`).
- **Machine copies.** `app/src/cpu/hot/localized_bulk.txt`: every function with 50 or more samples in a PC profile,
  outside the Direct3D library. 242 listed, 241 copied (`sub_825674D0` refused: an MMIO load). `sub_82577B48`
  (audio worker) is marked `off` after a guard warning that was later shown to be a counter another thread advanced.
- **Build forms.** PC and the guard NRO: copies hooked, with guard forms (`SASRT_HOT_GUARD_FORMS=ON`,
  `SASRT_HOT_IN_PLACE=OFF`). Everyday and release NROs: copies in place of the generated function, no guard.
- **Float mode.** The Switch build runs all guest float code in one flush mode (`BLUR_FPCR_ONE_MODE`, ON on the
  Switch). A census on the PC found denormals in 23 of 41 ten-second windows. The sites are listed in the notes
  (`sub_82357D08` 29 %, `sub_82576C10` 25 %, and others); what each computes has **not been read**, so the default is
  unqualified for this game.
- **x86-only trap.** The audio host thread's control word (3.4).

### 4.9 Decisions and what was rejected

| Decision | Why | Rejected |
| --- | --- | --- |
| Keep Renut's device and record layout; adapt at the edges | The renderer is shared by many ports; only four places meet the game's own code. | Porting the renderer to this XDK's layout. |
| Vulkan as the PC backend for now | D3D12 fails at the race; the Switch uses neither. | Fixing D3D12 first. |
| Build with `BANJO_RENUT_RENDERER=ON` always | The app does not link without Renut's sources. | A renderer-less diagnostic build. |
| Emulated GPU kept as reference | It gives a second opinion on picture and behaviour. | Removing it. |
| Query hooks as stubs | Needed to get past the movie player. | Nothing yet: this is a known inexact placeholder. |
| No hand-written natives | The method requires console profile evidence. | Hand-optimising from PC or emulator profiles. |

### 4.10 Fragile areas

1. `hooks/resource.cpp` was rebuilt from the bootstrap copy plus one session's edits. The binder reports the same
   276 hooks, but an earlier hand edit that session never saw could be missing. No history exists to check.
2. The struct and offset double view of the state tables (4.6).
3. The assumption behind the constant tag words (4.4).
4. Shadow headers are never freed: memory grows with the number of distinct addresses the game uses. Not measured.
5. The post-codegen rule (4.2).
6. The generated tree was produced before the generator was blocked; whether the generator runs on this PC today is unknown.
7. `docs/building.md`, `dist/switch/README.txt` and most of `docs/` describe Katamari. File names in them (for
   example `katamari_switch_defaults.toml`) do not exist here.

---

## 5. Setup and build

**Verification status of this section.** I ran none of these commands. Steps marked [logged] were run by the port
on this PC between 2026-11-19 and 2026-11-24. A clean-machine setup has never been done [untested]: the list below
is reconstructed from what the scripts expect.

### 5.1 Clean machine [untested]

1. Windows 10 or 11, x64. About 60 GB free.
2. Visual Studio 2022 Build Tools with the C++ workload (provides MSVC, the Windows SDK, CMake and Ninja).
3. LLVM 23.1.1 at `C:\Program Files\LLVM`.
4. devkitPro at `C:\devkitPro` with devkitA64, libnx, deko3d and the uam tool (`switch-dev` group plus `deko3d`).
5. Python 3.13 at `%LOCALAPPDATA%\Programs\Python\Python313` with Pillow. Either `pip install xxhash` or run
   `tools\build_python_xxhash.bat`.
6. RenderDoc 1.46 unpacked to `<workspace>\RenderDoc_1.46_64`.
7. The workspace folders of section 3.2, with the extracted game at `<workspace>\game` (it must contain `default.xex`).
8. Link the game into the port. PowerShell, in `burnout-nx`:

```powershell
New-Item -ItemType Junction -Path app\assets -Target ..\game
```

`tools\pc_env.bat` hard-codes the Visual Studio, LLVM and Python paths; edit it if yours differ. Paths must not
contain spaces where GCC's LTO link is used.

### 5.2 Environment the scripts set

`tools\pc_env.bat` sets `SASRT_REG_LIVENESS_EXIT_ABI=1`, `SASRT_REG_LIVENESS_HOOKS_ABI=1`, `BANJO_DEAD_DEFS_NO_ABI=1`,
`REXGLUE_DUMP_IMAGE=<port>\out\renut_image.bin`, the compiler variables in `REX_CMAKE_COMPILERS`, and
`FETCHCONTENT_FULLY_DISCONNECTED=ON` (nothing is downloaded). Optional: `RENDERDOC_DIR`, `BUILD_DIR`, `CMAKE_EXTRA`,
`JOBS`, `GUARD_FORMS`, `IN_PLACE`.

### 5.3 Code generation and passes

All commands in `cmd.exe` or PowerShell from `burnout-nx` unless stated.

```bat
tools\build_host.bat
```

Builds the generator `sdk\out\win-amd64\rexglue.exe` [logged on 2026-11-19; blocked by Device Guard on 2026-11-20].

```powershell
powershell -ExecutionPolicy Bypass -File tools\codegen.ps1
```

Writes `app\generated` (185 files at first generation; 192 now) and `out\renut_image.bin`, log `out\codegen.log` [logged].

```bat
call tools\pc_env.bat && python tools\post_codegen.py
```

About 16 minutes; the log must end `post_codegen: optimised codegen steps done` [logged]. Then confirm:

```bat
python tools\direct_calls.py --check
```

Expect 0 still convertible [logged].

Audits to repeat after any regeneration: `python tools\cc_entry_census.py` (must say none),
`python tools\cc_exit_census.py --reads`, `python tools\switch_check.py`, `python tools\pointer_fixpoint.py`,
`python tools\gap_sweep.py` [logged; exact arguments are in the scripts' help, not re-read here].

### 5.4 Shaders

```bat
python tools\renut_shader_dump.py --image out\renut_image.bin --out out\renut_shader_dump
python tools\burnout_shader_inventory.py
```

The first dumps the executable's 119 unique containers; the second scans the game's assets and found 9 more in
`graphics\lion*.obj` (total 128). The second script's arguments were not re-read: check its header [logged result].

```powershell
powershell -ExecutionPolicy Bypass -File tools\setup_local_dxc.ps1
```

Prepares local DXC files using RenderDoc's `dxcompiler.dll` [logged].

### 5.5 PC build (debugging and reference)

First configuration of a new folder, with the renderer hooks on and the generator not run:

```bat
call tools\pc_env.bat
cmake -S app -B app\out\pc -G Ninja -DCMAKE_BUILD_TYPE=Release %REX_CMAKE_COMPILERS% -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_USE_D3D12=OFF -DREXGLUE_USE_VULKAN=ON -DREXSDK_DIR=%CD%\sdk -DBANJO_RENUT_RENDERER=ON -DBURNOUT_RENUT_HOOKS=ON -DREXGLUE_AUTO_CODEGEN=OFF -DBANJO_GLSLANG_VALIDATOR=..\RenderDoc_1.46_64\plugins\spirv\glslangValidator.exe -DRENUT_DXC_SPIRV_DLL=..\RenderDoc_1.46_64\plugins\d3d12\dxcompiler.dll
```

That exact line is [untested]: it is assembled from `tools\build_pc.bat`, `out\config_pc_pregenerated.bat` and the
values in the existing `app\out\pc\CMakeCache.txt` [seen]. Prefer absolute paths for the two tool options. Then:

```bat
tools\build_pc.bat -- -k 0
```

Output `app\out\pc\renut.exe` (67.6 MB today) and `renut.pdb` [seen]. It is a Release build with symbols; there is
no separate Debug configuration in use.

### 5.6 Switch shader package

```powershell
powershell -ExecutionPolicy Bypass -File tools\switch_shaders.ps1
```

Needs the PC build's XenosRecomp and `out\deko3d_tools` (spirv-cross from RenderDoc, the patched uam). Output
`app\out\renut_switch` (package 198 KB, 62 vertex and 66 pixel DKSH compile) [logged].

### 5.7 Switch builds

| Build | Command | Output | Use |
| --- | --- | --- | --- |
| Guard | `tools\build_switch_guard.bat` | `app\out\switch-guard\renut.nro` | Correctness runs in Ryujinx and on the console. **The only current build with a picture.** |
| Everyday | `tools\build_switch.bat` | `app\out\switch\renut.nro` | Playing and measuring. Currently stale. |
| Release | `tools\build_switch_release.bat` | `app\out\switch-pgo-use\renut.nro` | LTO + PGO. Never built here. |

A **new** build folder needs these at configure time, through `CMAKE_EXTRA` (values as in the existing guard cache
[seen]; the full line is [untested]):

```bat
set CMAKE_EXTRA=-DBURNOUT_RENUT_HOOKS=ON -DBANJO_GLSLANG_VALIDATOR=<abs path to glslangValidator.exe> -DRENUT_DXC_SPIRV_DLL=<abs path to RenderDoc dxcompiler.dll>
```

For an **existing** folder, change one option and rebuild, for example the stale everyday folder:

```bat
call tools\pc_env.bat && cmake -DBURNOUT_RENUT_HOOKS=ON app\out\switch && tools\build_switch.bat -- -k 0
```

[untested]. Its cache also has `REXGLUE_AUTO_CODEGEN=ON` [seen]; if the generator is still blocked, add
`-DREXGLUE_AUTO_CODEGEN=OFF` as the PC folder has.

### 5.8 Packaging, installing, launching

After every Switch build:

```powershell
powershell -ExecutionPolicy Bypass -File tools\stage_switch_latest.ps1 -Build app\out\switch-guard -Status "what this build can do"
```

This fills `out\switch_latest\switch\burnout-nx\` (NRO, `renut.toml`, a `game_root` link) and refreshes the
shortcut [logged]. Copy that `switch` folder to the root of the SD card:

```
sdmc:/switch/burnout-nx/
    burnout-nx.nro
    renut.toml          player settings (default content: frame_cap = "Off")
    game_root/          the extracted disc, about 3.8 GB
```

Launch from the homebrew menu in application mode (the console run used sphaira) [logged]. A player file has to be
created in game before the menus open. Buttons map by position, so Xbox A is the Switch's B [logged, from the
hardware test report]. Logs are written under `sdmc:/switch/burnout-nx/logs/` and can be fetched once the game is
closed; the test console's MCP server also serves them over HTTP at port 4150, path
`/files?path=/switch/burnout-nx/logs/...` [logged, not tried by me].

Release packaging (`tools\package_switch.ps1`, the web installer and its `tools/make_release.py`, `game.json`) has
not been adapted to this game [seen: the scripts and `dist\switch\README.txt` still name Katamari].

### 5.9 Common failures

| Symptom | Cause | Remedy |
| --- | --- | --- |
| clang exits 0xC0000005 on a random file | clang 23.1.1 instability on this PC | Rebuild with `-- -k 0`, retry. |
| GCC "internal compiler error: Segmentation fault" | Same class, devkitA64 | Retry with fewer jobs (`set JOBS=3`). |
| "SPIR-V CodeGen not available" | Windows SDK DXC | Use RenderDoc's `dxcompiler.dll` (`RENUT_DXC_SPIRV_DLL`). |
| glslangValidator not found | Cached path to a missing `out\glslang` | Set `BANJO_GLSLANG_VALIDATOR`. |
| `rexglue.exe` blocked (Code Integrity events 3077, 3033) | Device Guard policy | Do not work around it. Build with `REXGLUE_AUTO_CODEGEN=OFF` from the existing generated tree. |
| Configure failed, then `build.ninja` missing | A half-written cache | Delete that folder's `CMakeCache.txt`, configure again. |
| Link fails on `banjo_hand_*` or `display_sync` symbols | Renderer sources not compiled in | `BANJO_RENUT_RENDERER=ON`. |
| Copies or hooks never reached | Copy step run alone | Run the full `tools\post_codegen.py`. |
| ninja flags ignored by `build_switch*.bat` | Arguments go to `cmake --build` | Put `--` before ninja flags. |
| PC run: "no GPU emulation loaded" | Only one of the two keys given | `--banjo_renderer=emulated --gpu_plugin=xenos` together. |
| PC run shows nothing, no captures | Minimised window has no swapchain | `run_pc.ps1 -Visible`. |

---

## 6. Testing and verification

### 6.1 What exists

| Check | Command | Pass criterion | Last result |
| --- | --- | --- | --- |
| Instruction self-check | automatic at boot | all forms pass | 44,534 of 44,534 (x86), 45,134 of 45,134 (ARM) [logged] |
| Generated-code self-checks | automatic, `[verify]` lines every 10 s | 0 differences | 0 in every run logged; 2,718,237 stack forwards, 0 differences in `emu_renut9` [seen] |
| Machine-copy guard, PC | `tools\run_pc.ps1 ... -Extra "--banjo_hot_guard_calls=4000 --banjo_hot_guard_period=16"` or `tools\run_pc_verify.ps1` | `[hot]` line: 0 differences, reached count shown | 216 of 241 reached, 14.45 million calls, 0 differences (`verify7`) [logged] |
| Dead-register poison | add `--banjo_hot_poison_dead=true` | no crash, no NaNs, 0 differences | passed (`poison1`) [logged] |
| Machine-copy guard, ARM | `tools\run_ryujinx.ps1 -Build switch-guard -Toml <toml>` | same | up to 215 of 241, 0 differences [logged] |
| Denormal census | `tools\cg13_census.ps1 -Extra "--banjo_renderer=emulated --gpu_plugin=xenos"` | 0 windows with denormals, or every site judged harmless | 23 of 41 windows; sites not judged [logged] |
| Unit tests of code forms | `tools\run_sdk_tests.bat` (`sdk\tests\*.cpp`), `tools\build_ppc_tests.bat` | pass | not run for this port [seen: no log] |
| Shader pass difftests | `tools\difftest` (see its README) | each changed shader matches its old form | not run for this port |
| Static audits | `cc_entry_census.py`, `cc_exit_census.py`, `switch_check.py`, `direct_calls.py --check` | as in 5.3 | clean [logged] |

There is no continuous integration and no automated end-to-end test. Functional testing is a scripted run plus
reading captures and logs.

### 6.2 Run procedures

PC, by hand with a pad (PowerShell, from `burnout-nx`):

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_pc.ps1 -Seconds 600 -Name play1 -Visible -Extra "--renut_gpu_backend=vulkan"
```

PC, scripted, with a capture every 15 s into `out\pc_runs\<name>`: add `--input_script=...` to `-Extra` (examples
in `out\race_script*.txt`). Restore the test save first from `out\pc_user_snapshot_A` to `out\pc_user`, because the
route through the menus changes as events are completed. Do not pipe `run_pc.ps1` into `Select-Object -First 1`: it
kills the script and leaves `renut.exe` running.

Ryujinx: `tools\run_ryujinx.ps1 -Seconds 420 -Name <new name> -Build switch-guard -Toml out\emu_renut8.toml`. It
refuses to run beside a build or another Ryujinx, requires 8 GiB of free commit, uses only the `burnout` profile,
and restores the SD's toml afterwards. Output in `out\emu_runs\<name>`.

RenderDoc: on the PC set `VK_LAYER_PATH` to the RenderDoc folder and `VK_INSTANCE_LAYERS=VK_LAYER_RENDERDOC_Capture`
for the run only, and pass `--renut_gpu_backend=vulkan --banjo_renderdoc_game_s=N`. In Ryujinx use
`tools\run_ryujinx_rdc_burnout.ps1` (`-Times`). Read captures with `tools\rdc_run.ps1` and the `tools\rdc_*.py`
scripts, `RENDERDOC_DIR` set.

Console: through the `switch` MCP tools (upload, screenshot, button presses, file read). Check which title is
running before pressing buttons. Output goes to `out\console_runs\<name>`. The older route in the base's docs
(`tools\switch_remote.py`, sys-botbase and sys-ftpd at <earlier-console-ip>) was never used by this port.

### 6.3 Known-good environments

| Environment | Last verified result |
| --- | --- |
| Windows 11, RTX 3070, Vulkan | Run `renut38`: full route, 300 s [logged] |
| Ryujinx (patched), FW 20.5.0 | Runs `emu_renut1` to `9`: full route with picture faults [logged] |
| Switch, FW 20.1.0, Atmosphere 1.12.2, handheld | Run `hw1`: full route, sky and menu backgrounds black [logged, screenshots seen] |

### 6.4 Acceptance criteria for "functional"

1. On the console, with the everyday build: boot, intro, create and load a player file, one event of each type,
   results, save, quit and relaunch, with no crash, hang or error line.
2. The same route on the guard build: every machine copy reached or removed, 0 differences.
3. Captures at the same moments on PC Renut and on the console show the same picture as the emulated GPU reference,
   with every difference explained.
4. No listed picture fault open (section 7).
5. Thirty minutes of continuous play without memory growth that ends the session.

### 6.5 Gaps

- No same-moment picture comparison has been made between any two paths.
- Only Traffic Attack has been played. Race, Crash, Road Rage, Eliminator, split screen and the Crash Tour are untried.
- 25 machine copies were never reached on PC; the unreached set on ARM is not listed.
- Long sessions, docked mode, sleep and resume, and controller reconnect are untested.
- Performance has never been measured on an everyday build.
- I could not run anything: the build and emulator were reserved for the other sessions, and my tools for the
  console were not used.

---

## 7. Current issues

Priorities: P0 blocks a playable build, P1 blocks a release, P2 can wait.

### 7.1 Black sky in races (P0)

- **Symptom.** The sky is black in the race; no haze. Expected: a bright hazy sky, as PC run `renut38` shows [logged].
- **Where.** Console [seen in `hw1/shot_06.jpg`, `shot_10.jpg`] and Ryujinx. Not on PC Vulkan.
- **Reproduce.** Staged guard NRO, start the first Traffic Attack event.
- **Root cause.** Unknown. Leading hypothesis [inferred by the port]: the same stale shader constant as 7.2 in a
  milder form, or a deko3d-path difference in the sky draw. Neither is shown.
- **Proposed next step.** Capture the same frame on PC Vulkan with RenderDoc and identify the sky draw (shader hash,
  constants, targets); then capture in Ryujinx and compare that one draw. Fix only what the capture shows. Verify on
  the console, since the emulator's picture differs from the console's.

### 7.2 Stale pixel-shader constant in the bloom pass (P0 in the emulator, impact on console unknown)

- **Symptom.** In Ryujinx the whole 3D scene is black behind the HUD in most runs (one run showed it for two minutes
  first). On the console the scene never went black [logged].
- **Evidence.** RenderDoc capture `out/emu_runs/emu_rdc1`, frame 9551: the scene pass is right; the first 320x180
  pass (event 9494, output = 2 * texel * c50.x - c50.y) is blown out because c50 holds (-1995, -167, 154, ...), the
  scene's camera values, where the game writes (1.25, 0.47) inline just before. A probe showed the guest holds the
  right value on both PC and Switch builds [logged].
- **Tried, did not cure it:** depth shortcuts off (`emu_renut4`), fast draws and pushed constants off (`5`),
  `banjo_renut_snapshot_deltas_verify` (`6`: 0 of 500,000 draws differ), no delta chain and no narrowed captures
  (`8`, keys `banjo_renut_deferred_narrow = false`, `banjo_renut_snapshot_deltas = false`), the `FlushStatePackets`
  fix (`7`).
- **Root cause.** Unknown. The loss is between the guest's device image and the constants uploaded on the deko3d
  path. Candidates [inferred]: the pixel tag word (word 3) not being consumed on a path specific to the Switch build's
  capture or upload; or emulator timing. `out/emu_runs/emu_rdc2/capture_01_frame9080.rdc` exists and has **not been
  read**.
- **Proposed next step.** Read `emu_rdc2`. Then log, for that one draw, the tag words at capture time and the
  constant block uploaded (`backend/queued.cpp` near line 937 and the deko3d constant upload). Because the console
  does not show the black scene, confirm there first whether c50 is stale at all before spending more emulator time.
- **Risk.** Fixing an emulator-only effect and regressing the console.

### 7.3 Menu backgrounds black on the console; movies black in Ryujinx (P1)

- **Symptom.** Menu backgrounds are black on the console and in Ryujinx [seen in `hw1/shot_13.jpg` and
  `emu_renut9`]. Intro and location movies play on the console but are black in Ryujinx [logged].
- **Root cause.** Unknown. It is not established what the emulated GPU reference shows behind those menus, so the
  expected picture itself is unconfirmed.
- **Proposed next step.** Capture the same menu on the PC with the emulated GPU and with Renut. If both show a
  background, capture on the Switch path and compare the background draw.

### 7.4 Everyday Switch build is stale (P0, mechanical)

- **Symptom.** `app/out/switch/renut.nro` (2026-11-22) has `BURNOUT_RENUT_HOOKS=OFF`: no picture.
- **Fix.** Section 5.7, then stage. Verify with a Ryujinx run using the guard build for correctness and the everyday
  build on the console for speed.

### 7.5 Staged build lags the build folder (P1, mechanical)

- **Symptom.** The staged NRO (`D857DB620E8B`, 02:57) is not the current guard build (`7E110D10DA00`, 04:11), which
  contains the `FlushStatePackets` fix and was built with a temporary probe line since removed. `BUILD_INFO.txt`
  still says the build never ran on a console.
- **Fix.** Rebuild the guard folder from the current source, then stage with an accurate status.

### 7.6 D3D12 backend fails on PC (P2)

- **Symptom.** Three pipelines fail to build at the race ("29 input elements"), then a crash in plume's query pool.
- **Workaround.** `--renut_gpu_backend=vulkan`. D3D12 remains the default, so every PC run needs the key.
- **Root cause.** Not investigated. Hypothesis [inferred]: a vertex input element count above D3D12's limit of 32
  after expansion, or a declaration this XDK builds differently. The crash file `app/out/pc/burnout_crash_stack.txt`
  shows a null read [seen] and can be symbolised with `llvm-symbolizer --obj=renut.exe --relative-address`.
- **Proposed.** Make Vulkan the PC default for this port in the settings, since the Switch uses neither [untested].

### 7.7 Name-entry keyboard is numeric (P1)

- **Symptom.** On the console the player-name keyboard is a numeric keypad [logged]. Expected: a text keyboard.
- **Root cause.** Unknown; presumably the software-keyboard type chosen in the SDK's XAM keyboard call on the Switch.
  Not investigated.

### 7.8 Profile log's per-frame renderer counters read 0 (P2)

- **Symptom.** `rex_profile.log` shows "per frame: 0 draws" throughout [seen]. Those counters belong to another
  renderer path; under Renut they are not fed [inferred]. Use Renut's own 10 s lines in `renut_001.log` instead.

### 7.9 Inexact or unprotected renderer pieces (P1)

Occlusion query stubs (4.7); shaders and vertex declarations not bind-counted (4.5); shadow headers never freed
(4.3); assumed defaults for the five missing states (4.6). None has a known visible symptom. Each needs a targeted
test before release.

### 7.10 Float mode unqualified (P1, owner decision)

Section 4.8. Next step: read the generated code at each listed site (`tools/census_sites.py --denormal`) and decide
whether a denormal there can become a divisor or a guard.

### 7.11 No version history (P0 for project safety)

All work since 2026-11-19 is in one untracked folder. One file has already been destroyed and rebuilt. Blocked on
the owner's GitHub noreply address.

### 7.12 Custom soundtrack calls log errors (P2)

`Playlist ... not found` error lines from the game's XMP calls appear in every run [seen in `emu_renut9`]. Music
behaviour has not been checked by ear (runs are muted).

---

## 8. Repair plan and roadmap

### 8.1 Immediate (in this order)

| # | Task | Depends on | Done when |
| --- | --- | --- | --- |
| 1 | Owner gives the noreply address; make the first commit. Force-add the three FFmpeg config headers (`sdk/thirdparty/FFmpeg/config.h`, `libavutil/avconfig.h`, `libavutil/ffversion.h`). | Owner | `git log` shows a commit; nothing game-derived is in it. |
| 2 | Rebuild guard from current source, restage with a true status. | Nothing | Staged hash equals the build folder's. |
| 3 | Fetch the console's `renut_001.log` and `deko3d.log` from `hw1`'s session. | Console access | Logs in `out/console_runs`. |
| 4 | PC: capture the race sky frame with RenderDoc on Vulkan; identify the sky draw. | Nothing | Shader hash and constants written in the notes. |
| 5 | Same frame on the Switch path (Ryujinx capture; read `emu_rdc2` first). Fix what differs. | 4 | Sky present on the console. |
| 6 | PC: menu background on emulated GPU and on Renut; then the Switch path. | Nothing | Background present on the console, or shown to be absent in the reference. |
| 7 | Rebuild the everyday Switch build with hooks; run it on the console. | 2 | Full route on the everyday build. |

### 8.2 Stabilisation

| Task | Done when |
| --- | --- |
| Same-moment comparison, PC Renut against the emulated GPU, along the whole test route | Every difference explained or fixed |
| Play every event type, split screen, Crash mode | No crash; captures reviewed |
| Bind counts for shaders and declarations; real occlusion queries; shadow lifetime | Each has a test that would fail without it |
| Name the SMAA composite shader: run gameplay with `banjo_renut_diag_draw_log_s`, take the last full-screen draw before the HUD, set `banjo_renut_smaa_after_ps` | The 10 s line no longer says "SMAA ... 0 frames" (it does today [seen]) |
| Judge the denormal sites | Each site has a written verdict |
| Cover or remove unreached machine copies; take an ARM profile and merge with `tools/switch_hot_bulk.py --merge` | Guard run: all listed copies reached, 0 differences |
| Rewrite `dist/switch/README.txt`, `docs/building.md` for this game | No Katamari names remain |
| Fix the numeric keyboard | Text entry on the console |

### 8.3 Later

Console performance work (in-run A/B on the everyday NRO with a control from the same session, frame rate from
Renut's wall-clock 10 s lines), hand-written natives only from console profiles, the enhancement checks of the
base's `off-by-default.md`, the DKSH variant cache (`tools/deko3d_variant_cache.py`), PGO + LTO (instrumented build,
the owner's training session, optimised build, with the tree frozen in between), the release package (NRO,
`renut.toml`, `renut_play.toml`, `renut_ab.toml`, ELF, source snapshot, test notes) and the web installer.

### 8.4 Owner decisions needed

1. GitHub noreply address for commits.
2. MSAA: the game's own sample count changes the picture; `msaa_level` stays 1 until decided.
3. Whether a denormal site matters, once read.
4. Console time for measurements; the go-ahead for PGO and the training race.
5. Which console address is in use: <console-ip> (MCP, used today) or the handoff's <earlier-console-ip>.
6. Whether Vulkan may become the PC default.

---

## 9. Rebuild-from-scratch specification

This is how to recreate the port from the base without copying this tree. It is the order the port actually
followed, with the dead ends removed.

### 9.1 Order of work and the proof for each stage

| Stage | Build | Proof before moving on |
| --- | --- | --- |
| 1. Inputs | Extract the disc; `tools/xex_info.py` on `default.xex`. | Title 454107DC, XDK 2.0.2417.0, entry 0x825B0500. Another version invalidates every address in this document. |
| 2. Game layer reset | Copy the base without history; remove Katamari's addresses, hooks, copy lists, PGO, tomls, icon; unbind every renderer hook. | The tree builds with `BURNOUT_RENUT_HOOKS=OFF`. |
| 3. Generation | Generator, boundaries for the two tail entries, pointer fixpoint, gap sweep, switch check, full post-codegen. | Fixpoints reached; `direct_calls.py --check` 0 convertible. |
| 4. Calling convention | Entry and exit census, inspect every flagged read. | Entry none; remaining exit sites proven value-independent. |
| 5. PC on the emulated GPU | Build with Renut compiled but hooks off; run with both emulated keys. | Videos, save, a race. Self-checks 0 differences. This proves generation, kernel, files, audio, input. |
| 6. Shaders | Dump from the executable and assets; translate. | 128 of 128 to SPIR-V and DKSH. |
| 7. Direct3D census | Find the state tables, entry points, argument registers, resource layouts by reading the image. | A complete hook map with evidence per line. |
| 8. Bind Renut on PC | Hooks on, Vulkan backend; fix what RenderDoc and crash stacks show. | Intro, menus, race, 300 s. |
| 9. Machine copies | List from a profile, copy, guard run, poison run. | Reached counts with 0 differences. |
| 10. Switch | Shader package, guard NRO, Ryujinx with the guard, then the console. | Same route; picture compared with the PC. |
| 11. Everyday build, performance, PGO, package | As section 8.3. | Section 6.4. |

### 9.2 What must be preserved exactly

- Every address and offset in section 4, for this executable version.
- The state index map (4.6) and the state-57 handling.
- The four XDK adaptations (4.3 to 4.6). Without any one of them the picture is black or the heap is corrupted.
- The game allocator for resource memory and the 16 MiB record heap.
- The FP control word seed for host threads that run guest code (x86).
- The full post-codegen pass after any hook or copy change.
- Hashing shaders in their original container form.
- The conservative generator switches until their audits are repeated.

### 9.3 What may be redesigned

How shadow headers are stored and freed; the query implementation; the PC backend; all tooling scripts; the staging
and packaging flow; which functions get machine copies.

### 9.4 Minimum viable implementation

Stages 1 to 8 give a playable PC build. The smallest Switch result adds stage 6's package and a guard NRO. Machine
copies are an optimisation and can be left out at first (empty lists; `run_ryujinx.ps1 -NoCopies -Build switch`
then accepts a non-guard build).

### 9.5 Lessons and pitfalls

1. This XDK is not a shifted copy of a later one. Constants cannot be carried over; several differences are in code shape.
2. The renderer replaces Direct3D whole, so the question is never "what is the device layout" but "which unhooked
   game code reads the device or a resource".
3. Find each picture bug in a RenderDoc capture or crash stack before changing code. Every fix of 2026-11-24 came that way.
4. The emulator's picture is not the console's. Movies and the scene were black in Ryujinx and fine on hardware.
5. A guard run that reaches few copies means the hooks are bypassed, not that the copies are fine.
6. A report line that never prints may simply not be wired on that path (the emulated path printed no `[hot]` or
   `[census]` lines until a reporting thread was added).
7. A case-insensitive search for "difference" matches "0 differences".
8. PowerShell: variable names are case-insensitive (`$T` is `$t`); hex literals such as `0x82370000` are negative
   Int32; `"$var: text"` is a parse error. Never rewrite a source file with `Get-Content | Set-Content`.
9. Commit from the first day.

---

## 10. Handoff checklist and open questions

### 10.1 Before starting

- [ ] Read `docs/burnout-notes.md` and `docs/burnout-progress.md` to their ends.
- [ ] Read the base's `docs/porting-a-360-game-prompt.md` (order of work, appendices A and B), `docs/off-by-default.md`,
      `docs/optimising-functions.md`, and the method docs' `porting-guide-renderer.md`.
- [ ] Check that nothing of this port is running (`renut.exe`, `Ryujinx`, `ninja`, `cmake`) and that `G:` has space.
- [ ] Confirm with the owner: the noreply address, which console, and whether console runs are still authorised.
- [ ] Confirm the `mcp__switch__*` tools are present if the console is needed; if not, check `.mcp.json`.
- [ ] Do not rerun the one-shot bootstrap scripts under `out/` (`bootstrap_burnout.py`, `archive_unused_game_sources.py`
      and similar): they expect the pre-bootstrap tree.

### 10.2 Facts that must not be lost

1. Title 454107DC, executable 0.0.0.4, XDK 2.0.2417.0, load 0x82000000, entry 0x825B0500.
2. State tables at 0x82699330 (97) and 0x826997C0 (20); device call tables at +0x60, +0x1E4, +0x234, +0x3B8.
3. Inline constant tags at device words +16 and +24.
4. Texture format words at +16; type in `Common` bits 16 to 18; bind count in 0x80000 steps.
5. Resource memory comes from the game's allocator `sub_821F8968` / `sub_821FE818`; record heap 16 MiB.
6. Full `post_codegen.py` after any hook or copy list change.
7. PC needs `--renut_gpu_backend=vulkan`; the reference GPU needs both `--banjo_renderer=emulated --gpu_plugin=xenos`.
8. New build folders need `-DBURNOUT_RENUT_HOOKS=ON` or they show no picture.
9. The guard build is for correctness; it is never a speed measurement.
10. The console showed movies and the 3D scene correctly where the emulator did not; the black sky is real on both.
11. There are no commits, and `hooks/resource.cpp` is a reconstruction.

### 10.3 Open questions

| Question | How to find out |
| --- | --- |
| Why is the sky black on the Switch path? | Section 7.1. |
| Is c50 stale on the console too? | A RenderDoc-free probe: log the uploaded constant for the bloom draw on hardware. |
| What should the menu background show? | Emulated GPU capture of the same menu. |
| Does the generator run on this PC now? | A normal run of `tools\codegen.ps1` into a scratch output; if blocked, read the Code Integrity log. Change nothing in system security. |
| Was anything lost in the `resource.cpp` rebuild? | Diff against `out/reference_katamari_hooks/resource.cpp` plus the renaming map, and review each `burnout-nx` comment block. |
| Which copies are unreached on ARM? | The `[hot]` report of a guard run with per-copy listing. |
| Exact libnx and deko3d versions | `pacman -Q` in devkitPro's MSYS2. |
| What do the remaining event types and split screen do? | Play them on PC Vulkan first. |

### 10.4 First actions

1. Get the noreply address and commit.
2. Rebuild and restage the guard build from current source.
3. RenderDoc the sky on PC, then on the Switch path.
4. Rebuild the everyday Switch build with the hooks on and run it on the console.

---

## Completeness audit

What is still missing that would stop someone from independently rebuilding, running or repairing the project:

| Gap | Effect | Why it is missing |
| --- | --- | --- |
| No commit, no tag, no archive of the tree | "The current code" cannot be pinned or recovered; this document describes a moving folder | Owner's noreply address not given |
| Clean-machine setup never performed | Section 5.1 and the full configure lines in 5.5 and 5.7 may miss a dependency or option | Only one PC has ever built this |
| Build and run commands not re-executed for this document | A script could have drifted since its last logged use | Builds and emulator were reserved for other sessions |
| Arguments of several audit and inventory tools not re-read | Section 5.3 and 5.4 name the tools but not every flag | Time; each script's header documents them |
| SDK start-up order inside `ReXApp` not traced | Section 3.3 gives the app's hooks, not the SDK's internal sequence | Not needed for the current faults |
| Root cause of the black sky, stale constant, black menu backgrounds, D3D12 failure, numeric keyboard | Section 7 gives evidence and next steps, not fixes | Unknown |
| Second emulator capture (`emu_rdc2`) unread; console `renut_001.log` and `deko3d.log` not fetched | The best evidence for 7.1 and 7.2 has not been examined | The port session ended mid-run |
| Exact libnx, deko3d and Atmosphere-side tool versions | A rebuild elsewhere could differ | Not recorded anywhere I read |
| Whether the code generator can run on this PC | Regeneration may be impossible here | Last attempt was blocked on 2026-11-20 |
| The game files, keys and firmware | Nothing runs without them | User-supplied by design; never in the repository |
| Release tooling for this game (package script, installer `game.json`, README) | No release can be made | Not started |
| Test coverage beyond one event type | Unknown faults elsewhere in the game | Not yet played |
