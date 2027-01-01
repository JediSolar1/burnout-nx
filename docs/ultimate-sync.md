# Where this port stands against the base

The base is [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base). This page names the
base commit the port has taken, so the next sync knows where to start (the base's `docs/building.md`, section 7).

| Date | Base commit | Ports | Port commit | Notes |
| --- | --- | --- | --- | --- |
| (the port's start) | not recorded | up to 189 (this port's `changelog.md` ends there) | first published as `c9e620c6` | The game layer of the base was removed once (do not rerun the bootstrap). |
| 2026-11-25 | `07d61ae8` | 190 to 283 | `cf4767c9` (branch `base-sync`) | 22 base commits. `hooks/shader.cpp` (port 190) and `hooks/state.cpp` (port 264) not ported. |
| 2026-11-27 | `b724b9f6` | 284 to 393 | branch `claude/base-sync-393` | 11 base commits, 238 files. See below. |
| 2026-12-02 | `e2bded0c` | 394 to 512 | `7e1a8d2f` (branch `claude/beta-050`) | One step from the base's archive, 222 base files. See "The 2026-12-02 sync". |
| 2026-12-18 | `14672d47` | 764 to 948 | branch `claude/base-sync-948` | 17 base commits. 513 to 763 are the dated sections below. See "2026-12-18". |
| 2026-12-28 | `f06d9eab` | 949 to 2082 | branch `claude/base-sync-2082` | 14 base commits, 2,621 files. See "2026-12-28". |

## The 2026-12-02 sync (ports 394 to 512)

**Source.** The owner's local archive of the base, `renut_nx_ultimate_base-main.zip` (SHA-256 `51E2AE44...656AE7`),
whose zip comment names commit `e2bded0c4d806cd5c93efb95355c60c929cebb9e`. The sync itself was made from the archive.
Afterwards, with the owner's word, the base's history was fetched from GitHub (2026-12-02): `e2bded0c` is the tip of
its `main`, 16 commits after `b724b9f6`, and the archive's tree equals that commit's except for nine built FFmpeg
configuration files under `sdk/thirdparty/FFmpeg` that the archive leaves out and that the base did not change
between the two sync points. The base's changelog ends at port 512. The web installer archive beside it is
commit `50ee2bc062fbe439b5f3ad891225362b06e3c338` (the same check).

**Method.** The archive has no history, so the base's commits could not be taken one at a time. A local clone of
the previous sync point (`b724b9f6`) got the archive's tree as one commit on top, and `tools/ult_port_sync.py` ran
once with a `PORTS.json` of `[[512, "<that commit>"]]`: a three-way merge of each file against the base before and
after. A dry run first. Result: 129 files merged clean, 53 new files copied, 13 files with conflicts (28 blocks),
16 listed for hand work, 11 skipped (the base's docs and Katamari's files).

**Conflicts, and what was kept.**

| File | Resolution |
| --- | --- |
| `app/CMakeLists.txt` | The base's configure-time TOML check (port 394), on this port's `burnout_switch*.toml` names. |
| `app/src/cpu/banjo_hot_guest.cpp`, `cpu/hot/banjo_hand_natives.h` | This port has no hand natives (Katamari's were removed); the base's new merged-load test key (port 438) added. |
| `app/src/game_menu.h`, `app/src/renut_app.h` | Both sides: the Jukebox start and mod pages, and the base's census thread (port 395). |
| `gpu/guest/guest_records.cpp` | This port's 16 MiB record heap, now `min(renut_record_heap_mb, 16)` (port 441 made the size a key). |
| `sdk/src/system/xthread.cpp` | The base's form (port 484, `pgr3_xhostthread_fpscr_host`, on): the same FPSCR seed this port added on 2026-11-22. |
| `sdk/thirdparty/FFmpeg/config_switch_aarch64.h` | The base's WMA 2 and MP3 decoders, plus this port's WMA 1. |
| `tools/renut_shader_dump.py`, `tools/ro_constants.py` | The base's wider container magic and image-base rule; this port's 0x0E container branch and `loaded_base` kept. |
| `sdk/.../audio_system.h`, `audio_system.cpp` | The base's host client (`HostFrameCallback(void*)`, `RunClientCallback`, port 472's client workers). This port's `HostClientFill` is gone; `XmpApp::MusicFill` now takes only its argument. |
| `sdk/src/kernel/xam/apps/xmp_app.cpp`, `xmp_app.h` | **This port's files, whole.** The base now has its own title-playlist player (hexic2-nx's `WmaPlayer`, pgr3-nx's MP3) under the same key name, `xmp_title_playback`. Burnout keeps its own XMP player (EA TRAX, the Jukebox, custom songs). `audio/wma_player.cpp` is compiled and made by the audio system but nothing calls it. |

**Per-XDK files** (`d3d_native.h`, `d3d_native_state.cpp`, `hooks/device.cpp`, `draw.cpp`, `resource.cpp`,
`shader.cpp`, `state.cpp`): merged with `git merge-file` as in the last sync. Five blocks conflicted, all where this
port had removed Katamari's diagnostics or does not bind `BeginIndexedVertices`; this port's side was kept, and
`renut_declaration_guest_fields` (port 415) was added by hand. No hook binding at another game's address came in
(checked: the added lines hold no `BANJO_RENUT_HOOK(sub_...)`).

**FFmpeg generated files** (`config.h`, `codec_list.c` and the other lists under `sdk/thirdparty/FFmpeg`): the base
stopped tracking them. This port still tracks its own (the Jukebox's FLAC entries are in them), so they stay.

**Keys.** The sync adds 117 configuration keys; 80 default to on or to a size (the base's hardened defaults, each
described as exact in its `ultimate-fixes.md` row), 37 are off. None was turned on or off for this port by
assumption, and the base's `off-by-default.md` options stay off. The list is `out/sync512_new_keys.txt` when the
helper is rerun; the ones that touch memory were read one by one: `renut_record_heap_mb` (capped at 16 here),
`renut_vertices_scratch_mb` and `renut_ring_sink_mb` (4, the sizes as before), `renut_deko3d_image_pool_mb` (64, but
trimmed to 0 while the heap is short), `switch_thread_stack_pool` (4).

**Not taken.** The base's docs (as before: read the base's own `changelog.md`, `ultimate-fixes.md`,
`off-by-default.md`, `shader-variant-predictor.md`), `katamari_keys.cpp`, and the base's XMP player in `xmp_app.cpp`.

## How the 2026-11-27 sync was done

1. A fresh clone of the base beside the repository (the read-only copy under `reference\` stays at `07d61ae8`).
2. The base now names its commits "Ports A-B", which `tools/ult_port_sync.py --range` does not match (it looks for
   "Port N"). Use a `PORTS.json` instead, **one base commit per run**, and commit after each: a later base commit
   then merges onto the earlier one's result and far fewer conflicts appear than in a dry run of all at once.

   ```
   python tools/ult_port_sync.py --base <base clone> --port . out/p.json      (out/p.json: [[284, "0b55adf1"]])
   ```
3. Conflicts (8 files) were resolved in favour of this port where the base's side was Katamari's own (its DLC pack
   hiding, its packager, its emulator script, the lazy-log10 copy and the interpreter threading in
   `post_codegen.py`). `POSITION1` stays declared unconditionally in the shader translator (the base made it opt-in).
4. The per-XDK files the tool lists as "HAND" (`d3d/hooks/*.cpp`, `d3d_native.h`, `d3d_native_state.cpp`) were merged
   three ways with `git merge-file` against the base's file before and after. That works because this port runs on
   the base's device offsets: the base's edits that replace a literal offset by a name from `d3d.h` are the same
   values here. Kept from this port: every hook binding, the shadow headers and binds in `SetTexture` /
   `SetStreamSource`, the game's allocator in `AllocPhysical` / `FreePhysical` (the base's physical census is wired
   into it), and `kBurnoutInlineConstantTags` in `Device::Dirty`. Not taken: the base's unbound
   `BeginIndexedVertices` hook and the census branches of the two bind hooks.
5. The base's docs (`changelog.md`, `ultimate-fixes.md`, `off-by-default.md`, `xdk-notes.md`, the two prompts) are
   not merged here; this port's copies stop at port 189. Read the base's own for ports after that.
6. Then, as after any sync: the generator, code generation, the whole `tools/post_codegen.py`, the shader package
   (`tools/switch_shaders.ps1`: the translator changed), and every build. The results are in
   [burnout-progress.md](burnout-progress.md).

## 2026-12-09: ports 513-662 (base 4e6a2970), MP-B-0.3.0 worktree

- Taken as one squashed commit (`f7aa772c`, the tree of 4e6a2970 on e2bded0c) because `ult_port_sync.py --range`
  matches only "Port N" commits. 157 clean, 100 copied, 9 in conflict, resolved by hand; the per-XDK renderer files
  (`d3d_native.h`, `hooks/device.cpp`, `draw.cpp`, `resource.cpp`, `state.cpp`) patched by hand.
- `sdk/src/kernel/xam/xam_net.cpp` kept as this port's (the multiplayer code); the base's ports 528/605 and the
  overlapped receive there are not taken.
- `kernel_stale_stash_check` (port 534) defaults to off here: on, the game's OpenMP fork failed at the first race on
  the emulator (see [multiplayer-mp-b-030.md](multiplayer-mp-b-030.md)).
- Generator, code generation, the whole post-codegen pass, the shader package and all three builds were run after it.

## 2026-12-11: ports 663-732 (base a1c2aec3), MP-B-0.3.3 worktree

- Ports 663-731 taken as one squashed commit (`07e5eb7a`, the tree of b864801b on the last squash); port 732
  (`a1c2aec3`) by itself. 129 clean, 114 copied, 11 in conflict, resolved by hand; six per-XDK renderer files
  (`d3d_native.h`, `d3d_native_state.cpp`, `hooks/device.cpp`, `draw.cpp`, `shader.cpp`, `state.cpp`) patched by hand
  (every hunk applied; their constants are this port's named ones).
- Kept as this port's: `app/indirect_promotions.txt`, `cpu/hot/localized.txt`, `localized_bulk.txt` (the base's are
  another game's addresses), `banjo_hand_natives.h`. `game_menu.cpp`: both sides (the port's requests from the game's
  menus, the base's menu-open flag). `tools/post_codegen.py`: Burnout's liveness settings kept, the base's
  `pgo_cold_copies.py` step added. `tools/indirect_calls.py`: the base's form.
- `RENUT_DEKO3D_HAND_GLSL` (new here, OFF): port 730's hand-written GLSL for `fsr_easu_ps` needs a build-time uam with
  `dk_h2op`; this PC's `out/deko3d_tools/uam-build/uam.exe` is the upstream release without it, so the shader takes
  the HLSL chain as before. FSR 1 and the other new options of ports 728-731 are off by default and were not tried.
- `kernel_stale_stash_check` stays off for Burnout (see the 2026-12-09 entry); `xam_net.cpp` stays this port's.
- Generator, code generation, the whole post-codegen pass (direct calls: 0 still convertible), the shader package
  (128 shaders) and all three builds were run after it.

## 2026-12-14: ports 733-763 (base 6e6a3cf0), MP-B-0.3.5 worktree

- Taken as one squashed commit (the tree of 6e6a3cf0 on a1c2aec3). 56 clean, 180 copied, 5 in conflict, resolved by
  hand: `app/cmake/banjo_renut_gpu.cmake` (Burnout's hook option kept, the base's RENUT_HOOK_BISECT and
  RENUT_SUBMIT_RUN_DRAWS added), `renut_app.h` (both sides), `gpu/backend/queued.cpp` (this XDK's tag words kept, the
  base's non-const form), `tools/tail_calls.py` (the base's, which now has `--restore` itself),
  `cpu/hot/banjo_hand_natives.h` (Burnout's, as before the sync). No per-XDK renderer file was touched by the base.
- The base's `prefetch_ahead.txt` and `silent_stores.txt` (another game's addresses) were copied in by the tool and
  removed; Burnout's own were made afterwards (docs/multiplayer-mp-b-035.md).
- `g_renut_lsfg_hold_fps` (port 742) lives in the base's `katamari_keys.cpp`, which a port does not take: the
  variable and the line that reads it were added to `burnout_keys.cpp` (the Switch link failed without it).
- `RexSpecLoadSelfTest` is skipped without a loader (an emulator), see the same page.
- The generator is rebuilt by the PC build, not by `tools\build_host.bat` (that folder does not exist here). Then:
  code generation, the whole post-codegen pass, the shader packages (the release shader file came out byte for byte
  the same), guard, recording and optimised builds.

## 2026-12-18: ports 764-948 (base 14672d47), branch `claude/base-sync-948`

**Range.** `9c65be3c` to `14672d47`, 17 commits, all taken, none skipped. Made in a worktree from `origin/main`
(`1ad17ad0`). Pull requests 14 and 20 are not in it. The base's own `tools/ult_port_sync.py --range` ran once for each
commit, oldest first (one run over the whole range writes conflict blocks into files that later commits change again);
the tool's output for every commit was read.

**Conflicts (8 files, 11 blocks).**

| File | Resolution |
| --- | --- |
| `app/CMakeLists.txt` (767) | This port's author and version of the NRO. |
| `gpu/backend/queued.cpp` (796) | Both: this XDK's pending constant groups, and port 834's unmarked groups. |
| `sdk/.../xam/apps/xmp_app.cpp` (796) | This port's music player, with port 896's key `xmp_create_title_playlist_enumerator`. |
| `tools/deko3d_host_shader.py` (796) | This port's `--dxc-dll` branch beside port 837's form of `--dxc`. |
| `tools/switch_shaders.ps1` (796, 910) | Python from `PY`, then the user's 3.13, then the base's path, then `python`; `-PcBuild` (918) taken. |
| `cpu/hot/banjo_hand_natives.h` (908) | This port's own file. |
| `sdk/src/kernel/xam/xam_info.cpp` (910) | Port 935's two keys; its pause of the host threads and its code-block restore put into `ReloadNroNow`, which the in-game updater shares. |

**By hand.** The only file the tool listed is `app/src/me/banjo_d3d_native.h`, which this port does not have. No
per-XDK renderer file was changed by the base. `THIRD_PARTY_NOTICES.md`: the base's new rows added.
`RENUT_DEKO3D_HAND_GLSL` is on now, as in the base: the build-time uam is the patched one (BUILDING.md section 6).
After the merge every file the base changed was compared with the base's: the differences left are the ones this port
had before. Katamari's own data (`banjo_hot_opt.inc`, its prefetch lists, its toml) stays out; its SDK natives headers
(906, 907) came in and nothing here includes them.

**Run-ahead rules.** `tools/runahead_rules.py` found 603 candidates for this game in 371 functions. Of the first 64, the
31 with any recorded wait behind them are in `app/src/cpu/hot/prefetch_ahead.txt` (the best covers 0.39 % of the waits).
The trail's list (128 loads, made from the recordings, checked on a held-out one: -0.3 % and -2.6 % waits on the two
threads for 17 % more memory lines) is kept out of the build: the base wants a list timed on the console first.

**A fault the sync brought, fixed.** The player's car broke into large black shapes after its first hit.
`tools/ssasr_native_gen.py` did not count `REX_STACK_FWD4` as a write of its register, so `sub_8216C000` stored a stale
vector. Fixed in the tool, with a test; no base commit was taken out. Details in `burnout-notes.md` (2026-12-18). The base
has the same gap.

**Keys turned on in `app/burnout_switch_defaults.toml`.**

| Key | Evidence |
| --- | --- |
| `banjo_xma_frame_cache_mb = 128` | Console logs: 75 to 89 % answered, under the prompt's nine in ten, 377 to 10,787 thrown out. PC with 128 MB: 60.7 MB used, none thrown out. |
| `banjo_renut_smaa_after_ps = "60317FA3D40229AC"` | The last full-screen draw before the HUD in a race's draw log. SMAA ran in two PC races: smoother edges, HUD unchanged. The GPU cost on the console is not measured. |

**This port's own guest calls.** `tools/fixed_ctx_check.py` (game-code idea 267) found 97 host functions that entered the
game without setting its register, all from `app/src/mp/burnout_online.cpp`: its 107 declarations were plain `extern "C"`.
They are `REX_EXTERN` now, and one call from a hook to another hook in `burnout_menu_patch.cpp` goes through
`rex::ppc::CallGuest`. The check says 0 and 0 on the everyday Switch build. The guard build cannot show this fault
(`RENUT_FIXED_CTX` is off in it).

**Made again.**

- Code generation from the raw output, every post step once; after the generator's fix, once more.
- The build-time uam (patches to 19), the shader package (128 of 128: 62 vertex, 66 pixel), the DKSH cache (425 stage
  variants from 1290 recorded pipelines, 0 failed, 0 without GLSL; from PC and emulator lists, shipped shaders only).
- The PC build, the Switch guard build and the everyday Switch build.

**Checked.**

- Tests: the 74 Python tests the range added or changed. `resolve_clears_held_test`, `pgr3_gpu_round_test` and
  `prefetch_ab_test` fail here and fail the same way in the untouched base. `hand_b16_test`,
  `katamari_composite_hook_test`, `localize_batch1_test` and `port_natives_test` test Katamari's own data. The others
  pass. The 31 C++ and CMake tests pass. `unhooked_d3d_check`: no hook missing.
- PC, two races of 400 s after the generator's fix, with `RENUT_LATE_FORMS_CHECK=ON`, the second with the poison keys:
  pictures right to the end, no error, 2.4 billion vector addresses and 321 million lanes compared, 0 differences;
  native copies 0 differences.
- Emulator, guard build: four runs: boot, movies, menus, garage, car select, loading; the last drives a Traffic Attack to
  its end, with the crash and the replay. Pictures right, no error, 164 of 242 copies reached, 2,667,484 calls compared,
  0 differences (3.2 million calls cannot be compared, which is how the torn car got past the guard: look at pictures).
- `banjo_renut_snapshot_deltas_verify` on in the emulator: nothing reported. "ring draw runs" 10.3 draws a run, so not 0.
- Emulator, a Switch build of its own with `RENUT_FIXED_CTX_CHECK=ON`: two races, results and a replay in 520 s; the check
  stops the game at a mismatch and never did, no error. Online play was not entered, so its calls were checked in the
  program file only.
- PC once more after the register fix (345 s): race, crash and replay right, no error, 0 differences.
- The emulator is slow (about 7 frames a second) and says nothing about speed.

**Left for the console (no run was authorized).** The run-ahead rules ("[runahead] rule N" lines, A/B 660; drop what stays
under a tenth), the trail's list against `memory_trail=false`, "ring draw runs" (A/B 530) and "conversions handed to the
ring cleaner" not 0, the NRO reload and the updater after port 935, SMAA's GPU time, the 128 MB audio cache, online play
after the register fix, and the synced build against the one before it. A GPU number counts only from a log without
"blocking (prebuild waits)" lines.


## 2026-12-28: ports 949-2082 (base f06d9eab), branch `claude/base-sync-2082`

**Range.** `14672d47` to `f06d9eab`, 14 commits, 2,621 files, all taken, none skipped. What came and what it asks for is listed
in `burnout-progress.md` (2026-12-28). The base's own `tools/ult_port_sync.py`: 582 files merged clean, 40 with conflict blocks,
1,290 copied, 13 by hand, 1 deleted, 695 not this port's (other games' data, the base's own documents). Both ways were tried dry:
commit by commit 77 files and 289 blocks, one step 40 files and 122 blocks. One step was taken.

**Conflicts (40 files).**

| File | Resolution |
| --- | --- |
| `gpu/backend/queued.cpp`, `render/textures.cpp`, `guest/guest_records.cpp`, `banjo_renut_tuning.cpp` | The base's form (ports 1400-1891) with this XDK's constant groups, the 16 MiB record heap and the port's `BindTextureLockedImpl` wrapper put back. |
| `cpu/banjo_hot_guest.cpp`, `cpu/hot/banjo_hand_natives.h` | This port has no hand natives: its own files, `FixedKeysCheck` empty (port 1291). |
| `game_menu.cpp`, `game_menu.h` | The base's menu (ports 1865, 2078); the FPS counter and 360 Icons rows made with its `PutRow`. |
| `sdk/.../xam/xam_net.cpp`, `system/xsocket.cpp`, `rex/net/socket.h`, `core/socket_*.cpp` | This port's multiplayer; port 1737's `MarkExportWrite` added to its four receive calls. |
| `sdk/.../xam/apps/xmp_app.cpp`, `.h` | This port's player. |
| `sdk/.../xam/xam_info.cpp` | The base's changes put into `ReloadNroNow`, which the in-game updater shares. |
| `sdk/src/input/switch/switch_input_driver.cpp`, `input_system.cpp` | Both: this port's controls page and sideways Joy-Con, the base's rebuild of the map; the settings both had are defined once. |
| `sdk/.../filesystem/mods.*`, `CMakeLists.txt` | The base's loader (port 1950) beside this port's `burnout_mods.*`; its `mods_folder` is empty, so it does nothing. |
| `XenosRecomp/shader_recompiler.cpp` | Both; the `#endif` the merge lost is back. |
| `tools/ssasr_native_gen.py`, `ro_constants.py`, `switch_syntax_check.py` | The base's form. Its `REX_STACK_FWD4` rule (port 974) covers this port's own fix; both tests pass. |
| `tools/run_pc.ps1`, `run_ryujinx.ps1`, `pc_env.bat`, `build_switch.bat` | This port's paths and refusals, with the base's new parameters. |
| The other files | Both sides. |

**By hand.** `d3d/d3d.h`, `d3d_native*`, `d3d/hooks/*` (the port keeps its own form): the base's quick setters and direct draws with
this XDK's tables, hook lists and record positions (port 1107's switches carry this XDK's tag words now).
`katamari_keys.cpp`: the shared keys are in `burnout_keys.cpp`. `katamari_wmv_ffmpeg.cpp`: ported to `burnout_wmv_ffmpeg.cpp`.
`hooks.cpp` (1245) and `make_katamari_tomls.py`: nothing for this port.

**Faults found on the way.** Five compile faults at the seams of the merge. In the base's own files: `batch9/p.py`
(a small callee without its register helpers), `batch9/cb.py` (a function without a declaration stops the rule), `batch9/cc23.py` (a
pattern that takes 2^n tries), `copy_writeback_check.py` (does not know idea 1167's joined form), and `CopyPlane` without `Host()`
in the movie decoder (port 1477), which crashes a PC build at its first movie. And three calls that keep the caller's registers
(`batch9/p.py` idea 530, `batch9/l.py` idea 3505, `batch9/z.py` idea 2030) take the guest registers' address from x27 in every
Switch build; a guard build has `RENUT_FIXED_CTX=OFF` and anything in x27, so it stopped at its first call of that kind. The three
ask for `RENUT_FIXED_CTX` now and use their plain form without it. The details are in `burnout-progress.md`.

**Keys in `app/burnout_switch_defaults.toml`:** none turned on; `renut_direct` (1800, on in the base) is off here. Evidence:
the console (V1, docked, 1080p display, four cores), the everyday build, one crash event driven the same way three times, on / off / on:
53.5 / 60.0 / 54.2 frames a second standing still before the start (1,724 draws; 60 is the limit), 43 to 46 / 56 to 59 / 41 to 43 after
the impact. The game's own thread is this game's limit, and without a render thread it draws as well.
`kernel_stale_stash_check` stays off.

**Natives.** `natives_find.py` finds 406 functions of known libraries (317 sure, 89 to be read), 188 of them of 45 words or more.
None went in and `hand.txt` is empty as before. The console profile of a crash event finds 13 of the 406 with any time at all, 3.0 % of
the main thread together; over 0.25 %: `82567FC8` (0.8), `8259ECC0` (0.5), `8256FA20` (0.4), `8259D3A0` (0.3). Their cycles are not
counted yet; the others have nothing to win here.

**Made again.** Code generation from the raw output and all 139 post steps; the build-time uam; the shader package (128 of 128); the
DKSH cache (623 stage variants from 3,778 recorded pipelines, 0 failed, 0 without GLSL); the PC build, the everyday Switch build
and the guard build.

**Checked.**

- `copy_writeback_check` 0 of 242 copies; `direct_calls` 0 still convertible; `fixed_ctx_check` 0 and 0 on 14,530 functions;
  `duplicate_hooks_test`, `dead_way_test`, `windows_names_test`, `setting_scope_test`, `cold_callers`, `check_inlined_args`,
  `list_pop`: nothing found. `leftover_addresses`: 0 bound to a function of this game. `data_code_ptrs`: 0 candidates.
  `nonvolatile_clobber_scan` and `abi_breakers` list 2 and 110 functions; both matter only with `non_volatile_as_local` or
  `BLUR_LOCALIZE_ABI_TRUST`, which are off here.
- Python tests: of the 311 that need no generated code, 39 of the failures fail in the untouched base as well and 20 test another
  game's data or a form this port keeps. Of the 58 that read the generated code 52 pass; `asm_call_veneer`, `declined_body`,
  `hand_runs`, `list_pop`, `localize_batch1` and `peer_round_1212` look for the base's game (its addresses, its hand natives, its
  key file) or, `list_pop`, for the base's order of the restore steps: this port takes its tail calls out first of all.
  `codegen_batch9_first_bytes` needs `<cmath>` in its own program with this PC's headers. 225 C++ tests pass.
- PC (Vulkan): boot, movies, menus, garage, car select, two Traffic Attacks driven to the crash, the replay, the results; pictures like those of
  the version before, no error. `renut_direct_verify`: 7.2 million looks, 0 differ. `banjo_renut_snapshot_deltas_verify`: nothing reported.
- CONFIGURATION on the PC: all 19 rows shown; 18 changed and found in the saved file, TAA jitter stands at its highest value.
- Emulator, the guard build from the start to a Traffic Attack with its crash (8 minutes, `renut_direct` off): 177 of 242 copies reached,
  1,898,652 calls compared, 0 differences; 12.4 million stack forwards checked, 0 differ; pictures right, no error of the game.
  With `renut_direct` on, the game's own thread stopped on the way into the menus (one run; not looked into, as it is off here), where the
  same build went on in the console. One run ended when the emulator's process closed itself at the race's start, without a word; the same
  run again went through.
- `uam_exact_forms`, `uam_light_passes`, `uam_final_check` (60 shaders), `uam_lost_end`, `hot_ld_by_name`, `codegen_batch9_tiny_calls` and
  `codegen_batch9_copy_blocks` pass. `uam_pool` needs an older uam to compare with: not run.
- Console (V1, docked, CPU 1020, GPU 768, memory 1600 MHz, started from the forwarder: four cores; the owner's word of 2026-12-29), everyday build: start movie, title, save
  list, menus, car select, Road Rage, a race with its replay and results, the pause menu, a crash event: pictures right, no error of
  the game or the renderer. A race holds 58 to 60 frames a second.

**One more fault of the merge, from the console's log.** Ten lines "FontData is incorrect" at each start: the base packs its menu
fonts (port 1920) and this port's CONTROLS screens still handed the packed bytes to ImGui, so they lost their font. They unpack it now.

**Four cores and the network.** Started from the forwarder (four cores) the guard build took the console off the Wi-Fi each time an
event loaded, for one to seven minutes. The runs above had four cores; measurements after them start from sphaira, with three.

**Left.** The console: the run-ahead rules ("[runahead] rule N" lines, A/B 660; drop what stays under a tenth), the prefetch rules
and a trail list from the console's profile (`stall_loads.py`; this port has no `trail` rule yet), "ring draw runs" (A/B 530) and
"conversions handed to the ring cleaner" not 0, the NRO reload and the updater after port 935, SMAA's GPU time, the 128 MB audio
cache, online play after the register fix, the synced build against the one before it. A GPU number counts only from a log without
"blocking (prebuild waits)" lines. A new shader cache for players is release work: the console asked for 131 variants that the
recorded pipelines do not list, so it needs new recordings.
