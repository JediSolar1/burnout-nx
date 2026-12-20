# Publication audit

What is in this repository, what was kept out, how that was checked, and what is still uncertain. The repository
is private, and privacy is not treated as permission: the rule is the same as for a public one.

## Boundary

**In:** source written for the port; the base's source, tools and documentation; vendored open-source libraries
with their licence files; facts about the executable that the port needs (addresses, offsets, table sizes, function
boundaries, call counts, profile sample counts) with the reasoning behind them.

**Out, on every route (files, history, releases, CI artifacts, LFS):**

| Category | Examples | How it is kept out |
| --- | --- | --- |
| Disc images and extracted game files | the ISO, `default.xex`, data, audio, video, fonts | outside the repository; `app/assets` is a link and is ignored |
| Code generated from the executable | `app/generated/*` | ignored |
| Machine copies of game functions | `app/generated/hot/*.inc` | ignored (the committed `banjo_hot_shard_N.cpp` files only include them) |
| Decrypted image, disassembly listings, census reports that quote code | `out/renut_image.bin`, `out/d3d_census`, `out/ptrscan` | `out/` ignored |
| Game shaders in any form | Xenos containers, HLSL, DXIL, SPIR-V, GLSL, DKSH, shader packages and caches | `out/`, `app/out/` ignored; patterns for stray copies |
| Built outputs | `.exe`, `.nro`, `.elf`, `.pdb`, objects, archives, packages | `app/out/`, `sdk/out/` and extension patterns |
| Captures and dumps | RenderDoc `.rdc`, screenshots, PNG captures, crash and memory dumps | `out/` and patterns |
| Console keys, firmware, credentials | `prod.keys`, `title.keys`, NCAs, tokens | outside the repository; patterns as a second line |
| Saves, user profiles, emulator profiles, local MCP and network configuration | `out/pc_user*`, the emulator profile, `.mcp.json` | outside the repository or ignored |
| PGO profiles | `pgo/`, `pgo-inplace/`, `.gcda` | ignored (none exists yet) |
| Local backups, build trees, archives | | outside the repository or ignored |
| Proprietary SDK files | none are present; DXC binaries come from the user's own RenderDoc and Windows SDK | `dxc-bin/bin`, `dxc-bin/lib` ignored |

## How the first publication was checked

1. **History.** The local repository had no commits, so there was no earlier history to audit. The first commit is
   the whole history.
2. **Ignore rules first.** `.gitignore` was extended before anything was staged.
3. **Candidate list.** The list of files git would track (23,376 at the time) was produced with
   `git ls-files --others --exclude-standard` and reviewed by group, not added blindly.
4. **Provenance.** Each candidate was compared with the base snapshot the port was copied from: 23,293 identical,
   63 modified, 20 new ([provenance.md](provenance.md)). The 83 changed or new files were read individually.
5. **Embedded data.** Every candidate outside the vendored trees was scanned for binary content and for long runs
   of numeric literals. Binary: three small files inherited from the base (`app/icon/app.aps`, removed 2026-11-27 because it held a machine-local path; two forwarder
   `.npdm`). Numeric arrays: the SDK's and renderer's own host shader bytecode, PowerPC estimate tables, locale
   tables and the forwarder metadata, all inherited from the base unchanged. None in a file this port changed.
   Inside the vendored trees (found by the fresh-clone check of 2026-11-25): six prebuilt third-party files that
   their upstream projects ship, `VmaSample_Release_vs2022.exe` (twice, under plume's and the SDK's copy of the
   Vulkan Memory Allocator) and four `dummy_library_*.dll` test fixtures of the Vulkan loader. Not game-derived and
   not built here; nothing uses them, so they can be deleted if the owner prefers a repository without binaries.
6. **Secrets and personal details.** All candidates were scanned for token and private-key patterns (none) and for
   user names, home paths, drive layouts and private network addresses. Hits in this port's own pages were replaced
   with placeholders. Remaining hits are in upstream third-party files (documentation examples) and in the base's
   pages, which are public already and show the base author's own example paths.
7. **Submodules and LFS.** None. The `.gitmodules` files inside four vendored libraries are upstream leftovers; no
   gitlink is recorded and nothing is fetched.
8. **Staged list.** The staged file list, sizes and diff statistics were inspected before the commit, and the
   remote listing after the push.

## Force-added files

| File | Why it is ignored upstream | Why it is committed |
| --- | --- | --- |
| `sdk/thirdparty/FFmpeg/config.h`, `libavutil/avconfig.h`, `libavutil/ffversion.h` | FFmpeg generates them at configure time | The build needs them; they are a small dispatcher over FFmpeg's existing per-platform configurations and a version header, written for this port |
| `sdk/thirdparty/libmspack/libmspack/COPYING.LIB` | the `*.lib` pattern matches it on a case-insensitive file system | It is the library's LGPL licence text |

## Unresolved or noted provenance questions

| Item | Status |
| --- | --- |
| reNut's renderer has no licence file | Reused with its author's permission, as the base and the other ports state. Kept with that attribution. |
| `sdk/thirdparty/pe/pe_image.h` (Microsoft copyright line) | Unchanged from the public upstream SDK. Kept; noted here. |
| `sdk/thirdparty/disruptorplus` has no licence text in tree | MIT upstream. Kept as the upstream SDK ships it. |
| Hook map, function boundaries, copy lists | Addresses and descriptions only, written by reading the executable. Judged to be facts about an interface, not copies of code. If the owner prefers a stricter line, these files can move to a local overlay and be regenerated with `tools/burnout_d3d_census.py`, `pointer_fixpoint.py` and `gap_sweep.py`. |
| `docs/katamari-notes.md` and other base pages | The base's public documentation about another game; kept for the method. |

## Keeping it clean

- Run `git status` and `git diff --cached --stat` before every commit. A new kind of local output gets an ignore
  rule before it can be staged.
- Do not add CI that needs the game or uploads build outputs.
- Do not attach NROs, ELFs, shader packages or captures to issues or pull requests; to a release only by the owner's decision.
- Describe a picture fault in words, with draw and shader identifiers. Do not attach the screenshot.

## The release's shader cache (owner's decision, 2026-12-19)

The owner decided to publish the shader cache made for release 0.1.1 as a file of the GitHub release, `shader-cache.zip`
(`tools/make_shader_cache.py`), for the web installer. It holds the game's shaders compiled for the Switch, which the
published NRO also carries in another form. It is an exception for release files only: no cache, index or pipeline list goes
into git, and `.gitignore` keeps covering them.

## The NRO's icon (owner's decision, 2026-11-25)

`tools/switch/icon/burnout_icon.jpg` (256x256) is the game's cover art, supplied by the owner, who decided on 2026-11-25 that it is the one such picture this private repository may hold. It is the only exception to the rule above; nothing else of the game's goes in. Remove it before the repository is ever made public.

Format (2026-11-27, regenerated from the owner's 1254x1254 upload): 256x256, baseline (non-progressive) JPEG, 4:2:0, a JFIF header only (no EXIF or other APPn segments), about 44 KB. elf2nro embeds it in the NRO's asset section with the NACP, and sphaira forwarders installed from the NRO take their HOME menu icon from it, so keep any replacement in this format.
