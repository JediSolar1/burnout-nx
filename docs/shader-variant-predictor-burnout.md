# The shader variant predictor and a shipped shader cache, for Burnout Revenge

How to use the base's variant predictor (base port 509) and compressed DKSH cache (base port 510) on this port. The
general guide is the base's `docs/shader-variant-predictor.md`; this page has this port's paths, commands and state.

## State on 2026-12-02 (beta-0.5.0)

| Thing | State |
| --- | --- |
| The tools (`tools/deko3d_variant_predict.py`, `deko3d_variant_cache.py`, `deko3d_dksh_dict.py`, `predict_curve.py`, `res_check.py`) | In the tree since the base sync (ports 394 to 512). |
| The predictor on this game's data | Run once, on a PC run's pipeline list (figures below). Not run on a console list. |
| A predicted cache | **Not built.** Only counted with `--dry-run`. No `deko3d_shaders.bin` was made from predictions. |
| Score cuts for this game | **Not calibrated.** ssasr-nx's cuts (0.0908 for 95 %, 0.0063 for 99 %) are that game's. |
| The NRO's version 2 (compressed) cache reader | In the source since the sync. **Not tested** on this port, in the emulator or on the console. |
| Version 2 caches | **Off.** Nothing writes one: no `--dksh-dict` anywhere in this port's tools or installer. |
| The web installer's shader cache option | Shown, disabled, "Coming later". It fetches and writes nothing. |

Do not ship a version 2 cache until the NRO that reads it and the cache made for it have been tested together
(the rule at the end).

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
- Until then nothing in this port passes `--dksh-dict`, and the installer's shader cache option stays disabled. When
  it is enabled, the installer must write the cache only together with that release's own NRO, never onto a card
  that keeps an older one.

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
