# Where this port stands against the base

The base is [renut_nx_ultimate_base](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_base). This page names the
base commit the port has taken, so the next sync knows where to start (the base's `docs/building.md`, section 7).

| Date | Base commit | Ports | Port commit | Notes |
| --- | --- | --- | --- | --- |
| (the port's start) | not recorded | up to 189 (this port's `changelog.md` ends there) | first published as `c9e620c6` | The game layer of the base was removed once (do not rerun the bootstrap). |
| 2026-11-25 | `07d61ae8` | 190 to 283 | `cf4767c9` (branch `base-sync`) | 22 base commits. `hooks/shader.cpp` (port 190) and `hooks/state.cpp` (port 264) not ported. |
| 2026-11-27 | `b724b9f6` | 284 to 393 | branch `claude/base-sync-393` | 11 base commits, 238 files. See below. |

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
