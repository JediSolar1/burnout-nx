# Where this port stands against the base

The base is [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base). This page names the
base commit the port has taken, so the next sync knows where to start (the base's `docs/building.md`, section 7).

| Date | Base commit | Ports | Port commit | Notes |
| --- | --- | --- | --- | --- |
| (the port's start) | not recorded | up to 189 (this port's `changelog.md` ends there) | first published as `c9e620c6` | The game layer of the base was removed once (do not rerun the bootstrap). |
| 2026-11-25 | `07d61ae8` | 190 to 283 | `cf4767c9` (branch `base-sync`) | 22 base commits. `hooks/shader.cpp` (port 190) and `hooks/state.cpp` (port 264) not ported. |
| 2026-11-27 | `b724b9f6` | 284 to 393 | branch `claude/base-sync-393` | 11 base commits, 238 files. See below. |
| 2026-12-02 | `e2bded0c` | 394 to 512 | `7e1a8d2f` (branch `claude/beta-050`) | One step from the base's archive, 222 base files. See "The 2026-12-02 sync". |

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
