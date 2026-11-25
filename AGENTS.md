# Guidance for AI contributors

Read this before changing anything. It is short on purpose; the detail is in the linked pages.

## What this is

A static recompilation of Burnout Revenge (Xbox 360, title `454107DC`, executable 0.0.0.4, XDK 2.0.2417.0) for the
Nintendo Switch, with a Windows Vulkan build as the reference. Read, in this order:

1. [README.md](README.md) for the status.
2. [docs/blueprint.md](docs/blueprint.md), sections 3 and 4, for the architecture and the addresses.
3. [docs/burnout-notes.md](docs/burnout-notes.md) and the end of [docs/burnout-progress.md](docs/burnout-progress.md).
4. [docs/known-issues.md](docs/known-issues.md) for what to work on.

## Hard rules

- **Never add game-derived content to git.** That means the executable, anything under `app/assets`, the generated
  tree `app/generated`, machine copies (`app/generated/hot`), shader dumps and translated shaders, NROs, ELFs,
  captures, memory images, logs that quote game data, saves, keys, firmware and emulator profiles. A private
  repository changes nothing about this. `.gitignore` covers the known locations; a new kind of output is your job to
  ignore before it is staged. [docs/publication-audit.md](docs/publication-audit.md) has the boundary.
- **No machine details in committed files:** no user names, home paths, drive layouts or network addresses. Use
  `<workspace>`, `<console-ip>` and environment variables.
- **Do not rerun the bootstrap.** The game layer of the base was removed once. The one-shot scripts that did it are
  local and expect the tree as it was before.
- **Find a picture fault in a capture or a crash stack before changing code.** Every renderer fix so far came from a
  RenderDoc capture or a symbolised stack. Do not turn on an approximation, MSAA or a game-specific key to hide a fault.
- **Emulator faults are not console faults.** Movies and the 3D scene were black in Ryujinx and correct on hardware.
  Keep the two lists apart.
- **Guard builds prove correctness, never speed.** Only a console decides performance, with an in-run A/B or ABBA
  and a control from the same session.
- **Hand-written natives need console profile evidence.** A PC or emulator profile never qualifies.
- **Console runs and PGO training need the owner's explicit word each time.**
- One build at a time. No source edits while a build compiles. No build during an emulator run. One emulator at a
  time. Stop only processes you started.
- Edit source with an editor or a script that checks each replacement before writing. Never rewrite a source file
  through a shell pipe (`Get-Content ... | Set-Content`): it has already destroyed one file here.

## Commands you will need

All from the repository root on Windows. `tools\local_env.bat` (ignored; copy `tools\local_env.example.bat`) holds
this machine's tool paths.

| Task | Command |
| --- | --- |
| Identify the executable | `python tools\xex_info.py app\assets\default.xex` |
| Post-codegen passes, in full (about 16 minutes) | `call tools\pc_env.bat && python tools\post_codegen.py` |
| Check direct calls | `python tools\direct_calls.py --check` (0 still convertible) |
| PC build | `tools\build_pc.bat -- -k 0` |
| Switch guard build | `tools\build_switch_guard.bat -- -k 0` |
| Switch everyday build | `tools\build_switch.bat -- -k 0` |
| Stage the NRO for the SD card | `powershell -File tools\stage_switch_latest.ps1 -Build app\out\switch-guard -Status "..."` |
| PC run, Renut | `powershell -File tools\run_pc.ps1 -Seconds 300 -Name <run> -Visible -Extra "--renut_gpu_backend=vulkan"` |
| PC run, reference GPU | add `--banjo_renderer=emulated --gpu_plugin=xenos` (both) |
| Emulator run | `powershell -File tools\run_ryujinx.ps1 -Seconds 420 -Name <run> -Build switch-guard -Toml <toml>` |
| Rebind renderer hooks from the map | `python tools\renut_hook_remap_burnout.py`, then the full post-codegen pass |

## Traps that have cost time here

1. **Run the whole `tools/post_codegen.py` after any change to the hook set or the copy lists.** Running one pass
   alone leaves direct calls to `__imp__sub_X` that bypass the hook. A guard run that reaches few copies means this.
2. **A new build folder needs `-DBURNOUT_RENUT_HOOKS=ON`** or it shows no picture. `BANJO_RENUT_RENDERER` must stay
   ON or the app does not link.
3. **The Switch build is deko3d only:** `REXGLUE_SWITCH_NVK=OFF`, `PLUME_SWITCH_NVK_LINK=OFF`.
4. **PC runs need `--renut_gpu_backend=vulkan`** (D3D12 fails at the race). The reference GPU needs both of its keys.
5. **This XDK is not a shifted copy of the renderer's reference XDK.** Do not carry a constant across. The state
   tables, the tag words, the resource headers and the bind counts each differ in shape (blueprint section 4).
6. **`BANJO_`, `SASRT_`, `BLUR_` and `nfsmw_` names are shared infrastructure** from other ports. Do not rename them.
7. **Shader hashes are taken from the original container** before any conversion.
8. The device struct in `d3d/d3d.h` still declares the reference layout; the state call tables are written through
   raw offsets at this game's positions. Reading `m_SetRenderStateCall[i]` through the struct reads the wrong slot.
9. `hooks/resource.cpp` is a reconstruction (see the progress log, 2026-11-24). Treat an odd-looking gap there as a
   possible loss, not as intent.
10. clang and devkitA64 GCC crash at random on some machines. Build with `-- -k 0` and retry before suspecting source.
11. `tools\build_switch*.bat` pass their arguments to `cmake --build`: ninja flags go after `--`.
12. A case-insensitive search for "difference" matches "0 differences".
13. PowerShell: variable names are case-insensitive; `0x82370000` is a negative Int32; `"$var: text"` does not parse.

## Reporting

Record a finding in `docs/burnout-notes.md` and the run in `docs/burnout-progress.md` as you go. Say for each claim
whether you reproduced it on the current revision or are quoting the log. Static inspection is not a build, and a
build is not a run.
