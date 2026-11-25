# Testing guide

There is no automated end-to-end test. Functional testing is a scripted or hand-played run plus reading the port's
own captures and log lines. This page gives the procedures, what counts as a pass, and what has actually been
checked.

## 1. Checks and pass criteria

| Check | How | Pass |
| --- | --- | --- |
| Instruction self-check | automatic at boot, in the log | every form passes (44,534 on x86, 45,134 on AArch64) |
| Generated-code self-checks | `[verify]` log lines every 10 s | 0 differences |
| Machine-copy guard, PC | `tools\run_pc_verify.ps1`, or `run_pc.ps1` with `-Extra "--banjo_hot_guard_calls=4000 --banjo_hot_guard_period=16"` | `[hot]` line: 0 differences **and** the reached count. A copy that was not reached has not passed. |
| Dead-register poison | add `--banjo_hot_poison_dead=true` | no crash, no NaNs, 0 differences |
| Machine-copy guard, ARM | `tools\run_ryujinx.ps1 -Build switch-guard -Toml <toml with the guard keys>` | as on PC |
| Static audits | `cc_entry_census.py`, `cc_exit_census.py --reads`, `switch_check.py`, `direct_calls.py --check` | entry: none; exit: only the four known trap sites; 0 convertible |
| Denormal census | `tools\cg13_census.ps1 -Extra "--banjo_renderer=emulated --gpu_plugin=xenos"` | every site with denormals judged harmless |
| Unit tests of code forms | `tools\run_sdk_tests.bat`, `tools\build_ppc_tests.bat` | pass |
| Shader pass difftests | `tools\difftest` (its README) | each changed shader matches its old form |

A guard run that reaches only a few dozen copies means the hooks are bypassed: run the full `tools\post_codegen.py`.

## 2. The reference route

Boot, intro movies, title, load the test player file, main menu, World Tour, the first Traffic Attack event, race
to the end, results, back to the event menu. About 300 s on the PC.

The route through the menus changes as events are completed, so restore the test save before each scripted run
(keep a snapshot of the user folder taken right after creating the player file). While `--input_script` is set the
real pad is ignored.

### PC, Renut on Vulkan

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_pc.ps1 -Seconds 300 -Name <run> -Every 15 -Visible -Extra "--renut_gpu_backend=vulkan --input_script=<script>"
```

Captures (`captura_*.png`, the game image only) and the log land in `out\pc_runs\<run>`. Do not pipe the script into
`Select-Object -First 1`: that kills the script and leaves the game running.

### PC, reference GPU

The same with `--banjo_renderer=emulated --gpu_plugin=xenos` in place of the backend key. This is the second
opinion on what a frame should look like.

### Emulator

```powershell
powershell -ExecutionPolicy Bypass -File tools\run_ryujinx.ps1 -Seconds 420 -Name <run> -Build switch-guard -Toml <toml>
```

The script refuses to run beside a build or another emulator, needs 8 GiB of free commit memory, uses a profile of
its own and restores the SD folder's settings file afterwards. Output in `out\emu_runs\<run>`.

### RenderDoc

PC: for the run only, set `VK_LAYER_PATH` to the RenderDoc folder and
`VK_INSTANCE_LAYERS=VK_LAYER_RENDERDOC_Capture`, and pass `--renut_gpu_backend=vulkan --banjo_renderdoc_game_s=N`.
Emulator: `tools\run_ryujinx_rdc_burnout.ps1 -Times ...`. Read captures with `tools\rdc_run.ps1` and the
`tools\rdc_*.py` scripts, `RENDERDOC_DIR` set. Captures hold the game's picture and data: they stay local.

### Console

Only with the owner's go-ahead for that run. Check which title is running before any button press, touch only
`sdmc:/switch/burnout-nx`, delete nothing. Fetch the logs after the game is closed.

## 2a. Next console run (prepared 2026-11-25)

Build: the guard NRO staged in `out/switch_latest` (its `BUILD_INFO.txt` has the SHA-256), or for speed the everyday
build in `out/packages`. Only with the owner's go-ahead for that run.

| Check | Expected after the 2026-11-25 fixes | Was (run `hw1`) |
| --- | --- | --- |
| Sky in a Traffic Attack race | a sky (pale, hazy; compare a PC Vulkan capture of the same stretch) | black |
| Create a player file | a text keyboard with letters | numeric keypad |
| Menu backgrounds (Save/Load, World Tour) | unknown: the cause is still open | black |
| Intro and location movies | picture, as before | picture |
| Race, replay, results, autosave | no crash | no crash |

Fetch afterwards (with the game closed): `logs/renut_001.log`, `logs/deko3d.log`, `logs/rex_stderr.log`,
`logs/rex/rex_profile.log`, and screenshots of the race, a menu and the keyboard.

**Result (owner, 2026-11-25, handheld):** sky and menu backgrounds still black; settings tests 1 to 6 changed
nothing. The keyboard was not reported on.

**The run to ask for next** is the recording one: copy `test_settings/test10_record_what_is_drawn.toml` over
`renut.toml`, stay a minute on a menu with a black background, then drive a minute with the sky in view. Fetch the
newest `renut_NNN.log` and the pictures in `capturas`. The log lists every draw, clear and resolve of one frame in
600 (`[drawlog]`), to compare with the emulator's reference log (`out/emu_runs/emu_drawlog14`, same keys). The
draw log's keys are `banjo_renut_diag_draw_log_s`, `_until_s`, `_every` and `banjo_renut_diag_resolve_trace`.

## 3. Acceptance for "functional"

1. Console, everyday build: boot, intro, create and load a player file, one event of each type, results, save,
   quit and relaunch, with no crash, hang or error line.
2. The same route on the guard build: every machine copy reached or removed, 0 differences.
3. Captures at the same moments on PC Renut and on the console match the reference GPU, every difference explained.
4. No picture fault of [known-issues.md](known-issues.md) open.
5. Thirty minutes of continuous play without memory growth that ends the session.

## 4. What has been checked, and when

**Historical results** are from the progress log; nobody has repeated them on the revision you are reading unless
the second table says so.

| Environment | Result | Run | Date |
| --- | --- | --- | --- |
| PC, Renut, Vulkan (RTX 3070) | reference route, 300 s, no crash, no error line | `renut38` | 2026-11-24 |
| PC, reference GPU | route to the results screen; self-checks 0 differences | `race1`, `cg13_race2` | 2026-11-22 |
| PC, machine-copy guard | 216 of 241 reached, 14.45 million calls, 0 differences | `verify7` | 2026-11-22 |
| PC, poison | 216 reached, 0 differences | `poison1` | 2026-11-22 |
| Emulator (Ryujinx, firmware 20.5.0), guard NRO | route to the pause menu; up to 215 of 241 copies, 0 differences; emulator-only picture faults | `emu_renut1` to `9` | 2026-11-24 |
| Console (firmware 20.1.0, Atmosphere 1.12.2, handheld), guard NRO | full route with a new player file, replay, results; no crash; sky and menu backgrounds black, numeric keypad | `hw1` | 2026-11-24 |

**Reproduced on the current revision** (this table is updated with each push):

| Check | Result | Date |
| --- | --- | --- |
| Switch guard NRO builds from the current source | built and staged; hash recorded in the local `BUILD_INFO.txt` | 2026-11-24 |
| Build from a fresh clone with user-supplied inputs | **not done** | |

## 5. Gaps

- No same-moment picture comparison between any two paths along the whole route.
- Only Traffic Attack has been played: Race, Road Rage, Eliminator, Crash, Crash Tour and split screen are untried.
- 25 machine copies were never reached on PC; the unreached set on ARM is not listed.
- Long sessions, docked mode, sleep and resume and controller reconnect are untested.
- Performance has never been measured on an everyday build.
- Music has not been checked by ear (runs are muted).
