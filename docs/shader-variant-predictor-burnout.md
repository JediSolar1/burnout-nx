# The shader variant predictor and a shipped shader cache, for Burnout Revenge

How to use the base's variant predictor (base port 509) and compressed DKSH cache (base port 510) on this port. The
general guide is the base's `docs/shader-variant-predictor.md`; this page has this port's paths, commands and state.

## State on 2026-12-02 (beta-0.5.0)

| Thing | State |
| --- | --- |
| The tools (`tools/deko3d_variant_predict.py`, `deko3d_variant_cache.py`, `deko3d_dksh_dict.py`, `predict_curve.py`, `res_check.py`) | In the tree since the base sync (ports 394 to 512). |
| The predictor on this game's data | Run on a PC list (figures below) and, 2026-12-02, on the owner's console list (next section). |
| A predicted cache | **Not built.** On the console list the predictions added about 2 points of coverage (next section). |
| A cache from the owner's list | Three local candidates (next section). None shipped, none run on a console. |
| Score cuts for this game | **Not calibrated.** One console list is not enough; ssasr-nx's cuts (0.0908 for 95 %, 0.0063 for 99 %) are that game's. |
| The NRO's version 2 (compressed) cache reader | In the source since the sync. **Not tested** on this port, in the emulator or on the console. |
| Version 2 caches | **Off.** Nothing writes one: no `--dksh-dict` anywhere in this port's tools or installer. |
| The web installer's shader cache option | Offered when the release has a `shader-cache.zip` for its exact NRO (2026-12-19, "The 0.1.1 cache" below). |

Do not ship a version 2 cache until the NRO that reads it and the cache made for it have been tested together
(the rule at the end).

## The owner's console files, 2026-12-02 (0.5.1 work)

The owner sent the card's `pipeline_list.bin`, `deko3d_shaders.bin` and its `.idx` after a handheld session of
debug-beta-0.5.0. All work was done on copies (`out/shader_work_1202`, `out/predict_1202`, both ignored); the
originals were not changed and nothing went to the console.

| Question | Answer |
| --- | --- |
| Cache tag | `uam110-sw8-bnx4`: the tag of the 0.5.0 and 0.5.1 NROs. Format version 1 (uncompressed). |
| Records in the console cache | 1,037. The index agrees with a walk of the file. |
| Records the 0.5.0 shaders can still ask for | **515.** The first 669 records were written by older builds and only 147 of them have a key the current GLSL makes; the last 368 are the 0.5.0 session's and all are explained. 522 records are dead weight (never read again; harmless but about half the file). |
| Pipeline list | 817 pipelines. Every specialised and generic stage variant they need: **613**. 98 of those are not in the console cache (the session had not built them when the game was closed). |
| The session's blocking compiles | 70 `uam` compiles in `renut_028.log` that a draw or the prebuild waited for. |

### Predictor calibration on this evidence

Sample: the first 223 pipeline records (the part of the list carried over from the earlier list format). Truth: the
whole 817-record list (340 stage variants beyond the generics the sample shares).

- The sample alone already covers 74.1 % of the truth variants.
- The predictor's 1,931 new variants raise that to **76.2 %**.

So on this one console list the predictor buys about 2 points for 1,931 extra compiles: not worth shipping. Limits:
it is one session of one player, handheld only, no split screen, and the 223 sample records were migrated from list
version 7 with generic values in the newer key fields, which may understate what a real short sample predicts. A
proper calibration needs the two samples of step 1 below (a console run: the owner's word first). No score cut was
chosen. ssasr-nx's cuts and coverage figures remain that game's and are not quoted as Burnout's.

### Candidate caches (local, not shipped)

| File (`out/predict_1202/`) | Records | Bytes | Made of |
| --- | --- | --- | --- |
| `cand_console_515.bin` + `.idx` | 515 | 1,532,732 | The console's own compiles, the 522 dead records dropped. |
| `cand_merged_613.bin` + `.idx` | 613 | 2,184,660 | Those 515 plus the 98 missing ones compiled by the PC `uam.exe`. |
| `cand_pc_only.bin` | 613 | | All 613 compiled on the PC, for comparison only. |

Two findings decide what may be used:

- **PC-compiled DKSH is not byte-identical to console-compiled DKSH.** Of the 515 keys both have, 511 differ (same
  sizes, a few to a few hundred bytes apart). The emulator's compiles match the console's in 707 of 709. The PC
  `uam.exe` is therefore not yet shown to be equivalent to the console's compiler for this port; the differing
  bytes have not been explained (a constant-pool or float-formatting difference is the guess, unverified). Until a
  PC-compiled variant has been drawn on the console and compared with the console's own picture, a cache holding PC
  compiles is a test object only.
- **Reader test in the emulator (0.5.1 guard NRO, the matching shader package, `cand_merged_613`):** "613 records
  from its index, 0 walked", 478 cache hits, 6 variants added by the session, 0 compile failures, 3 compiles the
  prebuild waited for, 0 a draw waited for. The front end, a race and the pages drew. This tests the version 1
  reader against this file in the emulator; it is not a console test and says nothing about the 98 PC-compiled
  records on real hardware beyond "the emulator accepted them".

What can honestly be said about coverage: for the owner's one session, `cand_console_515` holds every variant that
session compiled and still needs, and `cand_merged_613` every variant its pipeline list names. Neither is
"comprehensive": tracks, event types, docked mode and split screen that the session did not visit are not in it.

A cache is compiled from the game's shaders. It is game-derived: local only, never committed, hosted or attached
without the owner's word, and the installer's option stays disabled.

### Two console samples (2026-12-03)

The owner's old card folder (`pipeline_list.bin` 856 pipelines, cache 1,049 records, handheld sessions up to
0.5.0) and the fresh folder of the 0.5.1 run (299 pipelines, 347 records, one docked session). Copies in
`out/shader_work_1203`.

- Key set of both lists, shipped configuration plus generics: 632 variants (the old list alone: 629).
- **One session against the other, measured:** of the 347 variants the 0.5.1 session compiled, 344 were already in
  the old card's cache (99.1 %); 341 of those 344 are byte-identical between the two console compiles.
- **Predictor, second calibration:** sample the new list, truth the old one: the sample alone has 71.7 % of the
  truth's variants, with 1,951 predicted variants 77.3 %; 80 % is not reached. Same answer as the first try: on
  this game a cache from real play covers far more than the predictions do.
- `cand_console_union.bin`: 532 console-compiled variants (529 usable ones of the old cache, 3 more from the new),
  1,602,568 bytes; 100 of the key set's variants are in neither cache. With its index in
  `out/shader_work_1203/for_console/`. Emulator read test with the 0.5.1 guard NRO: 532 records from its index,
  446 hits, 2 added, 0 failures. Given to the owner to copy to their own card; not yet reported back.
- What it covers: those sessions (handheld and one docked session, single player). Not split screen, not unvisited
  tracks. It is not a shipped cache and the installer's option stays disabled.

## This port's files

| What | Where |
| --- | --- |
| Game shaders | 128 Xenos containers (66 pixel shaders among them), dumped to `out/renut_shader_dump` (ignored). |
| Translated GLSL | `out/deko3d_shaders/glsl_opt` (`vs_HASH.glsl`, `ps_HASH.glsl`), made by `tools\switch_shaders.ps1`. |
| Shader table | `app/out/renut_switch/shader_cache_switch.cpp`. The base's guide names `out/deko3d_shaders/shader_cache_deko3d.cpp`; this port's file is the one here. |
| Pipeline list | `pipeline_list.bin` beside the program (`sdmc:/switch/burnout-nx/` on the console, `app/out/pc/` for a PC run). Key `renut_pipeline_list`. |
| DKSH cache | `deko3d_shaders.bin` beside the NRO, with its index `deko3d_shaders.bin.idx`. Cache tag `uam110-sw8-bnx4`. |
| PC uam (the console's compiler, built for the PC) | `out/deko3d_tools/uam-build/uam.exe`, from `tools/deko3d_build_tools.sh`. |
| Python | 3.14 for `compression.zstd` (only needed for version 2 caches and the dictionary tool). |

All of these are made from the game and stay out of git.

## What was measured here

On the PC run's list of the 0.4 tree (216 pipeline records; a menu and race session of the Vulkan build):

```
python tools\deko3d_variant_predict.py --sample <list> --table app\out\renut_switch\shader_cache_switch.cpp --glsl out\deko3d_shaders\glsl_opt --out out\predict\predicted.txt
  sample 216 records (44 pixel shaders drawn of 66); 2094 pipelines predicted

python tools\deko3d_variant_cache.py --list <list> --shipped-only --glsl out\deko3d_shaders\glsl_opt --out <unused> --dry-run
  216 pipelines, 180 stage variants

python tools\deko3d_variant_cache.py --list <list> --predicted out\predict\predicted.txt --shipped-only --code-copy 4:6 --res-copies --res-odd-heights --glsl out\deko3d_shaders\glsl_opt --out <unused> --dry-run
  --code-copy 4:6: 0 pipelines with a fetch at scale code 4 also at code 6
  --res-copies: 2310 pipelines as other internal heights draw them
  4620 pipelines, 2060 stage variants, 0 stages without GLSL
```

What this does and does not show:

- The tools read this port's list, table and GLSL without changes. The base's review note holds: the constant ids
  (926, 934 to 936, 950 to 973, 1300 to 1409) are the base's own, which this port took with the sync.
- 22 of the 66 pixel shaders were never drawn in that sample, so most of the predicted set is guesses for unseen
  shaders. Nothing says yet how many of them the game really asks for.
- The sample is a PC run. `--code-copy 4:6` found nothing because a PC run draws at 1x: the scale codes 4 and 6 are
  the console's handheld and docked codes. A console list is needed for a real figure.
- 2,060 stage variants at ssasr-nx's mean of 13,645 bytes would be about 28 MB raw. That is an estimate from another
  game's mean, not a measurement.

## Making a cache for this port

Each step that needs the console needs the owner's word first (a console run is never started without it).

1. **Record samples on the console**, with a list of their own so the card's list is untouched. In `renut.toml` for
   that run only:

   ```
   renut_pipeline_list = "pipeline_list_sample.bin"
   ```

   Record at least two: a short one (one race) and a wide one (several tracks, a crash event, split screen, the
   menus, both docked and handheld). Fetch the files from `sdmc:/switch/burnout-nx/`. Split screen matters here: it
   draws the scene through viewports the single-player list never uses.

2. **Predict from the short sample:**

   ```
   python tools\deko3d_variant_predict.py --sample pipeline_list_sample.bin --table app\out\renut_switch\shader_cache_switch.cpp --glsl out\deko3d_shaders\glsl_opt --out out\predict\predicted.txt
   ```

3. **Calibrate the score cuts** against the wide sample (this port's table is not at the tools' default path, so
   name it):

   ```
   set PREDICT_TABLE=app\out\renut_switch\shader_cache_switch.cpp
   python tools\predict_curve.py --sample <short list> --truth <wide list>
   ```

   It prints the variants and MB needed for 80 to 99 % of the wide list and the score at each. Use those scores, not
   ssasr-nx's. For another internal height (`banjo_renut_render_height_*` other than 720):

   ```
   set RES_CHECK_LIST=<the recorded list>
   set RES_CHECK_PREDICTED=out\predict\predicted.txt
   python tools\res_check.py <a list recorded at that height>
   ```

4. **Count, then compile on the PC** (version 1, uncompressed):

   ```
   python tools\deko3d_variant_cache.py --list <recorded list> --predicted out\predict\predicted.txt --predicted-min-score <S> --shipped-only --code-copy 4:6 --res-copies --res-odd-heights --glsl out\deko3d_shaders\glsl_opt --out out\predict\deko3d_shaders.bin --dry-run
   ```

   Remove `--dry-run` to compile. The PC cache's keys are made from the exact GLSL text, so the cache goes only with
   the NRO whose shader package was made from the same `glsl_opt` (the same `switch_shaders.ps1` run).

5. **Check `--shipped-only` on this port.** It leaves out the generic pipelines a specialised key draws with until
   its own pipeline is built. After a console session with the cache in place, look at what the console still
   compiled (`deko3d.log`, the "run-time variant" lines, with `banjo_deko3d_log_misses = true` for that run). If
   those are generics, make the cache without `--shipped-only`; `deko3d_variant_cache.py --runtime-log deko3d.log`
   adds the logged ones.

6. **Test on the console**: the NRO and the cache from the same build, a first start (it walks the cache and writes
   its `.idx`, so the title takes longer to come up), then the recorded sessions again. The measure is the count of
   variants the console still compiled, from `deko3d.log`. Keep the previous `deko3d_shaders.bin` under a new
   `.bak` name; nothing on the card is deleted.

## Version 2 (compressed) caches: not yet

`--dksh-dict FILE` makes `deko3d_variant_cache.py` write a version 2 cache: each variant one zstd frame against a
dictionary trained on DKSH (`python tools\deko3d_dksh_dict.py <a DKSH cache> out\deko3d_shaders.dict`). The base
measured about 6x smaller files.

The rule for this port:

- An NRO without the version 2 reader does not check the cache's version word. Given a version 2 file it finds no
  whole record and cuts the file to its head: the cache is lost and everything compiles on the console again.
  Releases up to 0.4.2 are such NROs.
- So a version 2 cache may only ever be written beside an NRO that has the reader, and only after that pair has been
  tested: the reader on a version 2 cache in the emulator, then on the console, with the unpack count and failures
  read from the deko3d stats line ("N unpacked (X MB in Y ms)").
- Until then nothing in this port passes `--dksh-dict`, and the installer's shader cache is version 1. The
  installer writes a cache only together with that release's own NRO, never onto a card that keeps an older one.

## The 0.1.1 cache (2026-12-19)

Made by the console itself with release 0.1.1's own NRO (`964F615C...`), started on an empty cache, and packed by
`tools/make_shader_cache.py` as the release file `shader-cache.zip` (760,804 bytes).

| Thing | Value |
| --- | --- |
| Pipeline list | 3,787 records: every list of this port so far, the same pipelines at the other render heights, and PC recordings of all six split screen modes (those added 20 variants, none of them in any earlier list). |
| Stage variants the list needs | 623, all in the cache. The cache has 1,032 records (3,514,744 bytes): the rest are what the program asked for besides. |
| Fresh start, only these files, the release's settings | A race and a crash event from a new start each: 0 compiles, 0 misses, the cache file unchanged, the pictures right. |
| Not covered | Shaders no run has reached, and settings that change the shaders away from the defaults. The program compiles those itself, as before, and adds them to the cache. Split screen was not repeated on the finished cache. |

Two traps met on the way:

- A `deko3d_glsl.bin` left next to the NRO replaces the NRO's own shaders (105 of 128 differed). A cache made there fits no
  other card. Look for the file first.
- `deko3d_variant_cache.py` leaves out the vertex layout constants (1430 and up) that the program adds, so 34 variants
  looked missing that were there. `make_shader_cache.py --log` finds them through the console's `deko3d.log`.

## The 0.2.0 cache (2026-12-29)

Made the same way with release 0.2.0's own NRO (`FB40F98F...`); `shader-cache.zip`, 611,313 bytes. Not published.

| Thing | Value |
| --- | --- |
| Pipeline list | 3,860 records: 0.1.1's, the console's own, two PC recordings, and what the runs added. |
| Stage variants the list needs | 631, all in the cache (597 as predicted, the rest with their vertex layout). The cache has 828 records (2,769,640 bytes). |
| Fresh starts, only these files | Four: two races; split-screen Road Rage; a split-screen race; the menus and a crash event. 0 compiles in each, the cache file unchanged after the first three. |
| 0.1.1's cache with this NRO | One start: read (1,032 records), 10 compiled up to car select, pictures right. No race was driven with it. |

Trap: background compiles use at most 10 % of a core (`banjo_deko3d_background_compile_share`). After three sessions 67 variants were still
waiting, drawn with the generic shaders meanwhile. A start with the share at 100 and 150 s in the menus finished them (67 compiles).

## For the web installer, later

The base's installer compiles the variants in the page (uam in WebAssembly) from the player's own game, with
`--coverage` levels. This port's installer does not translate or compile shaders: its NROs carry their shaders. Two
ways to offer a cache, for a later release:

- Ship a cache made on the PC with the release. A cache is compiled from the game's shaders, so it is game-derived
  and cannot be hosted. This way is closed.
- Take the base installer's in-page compile (its `lib/variants.js`, `uam_worker.js`, `lib/build.js`), so the cache
  is made from the player's own files. That needs a release NRO built with `-DBANJO_RENUT_RELEASE_SHADERS=ON`
  (shaders beside the NRO, not inside it), the page's GLSL package and the cache written together (their keys depend
  on the page's translator), and the calibration above. This is the way that fits the port's publication rule.
