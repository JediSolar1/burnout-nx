# MP-B-0.3.5: base at port 763, memory-predictor rules, new LTO + PGO profile

Experimental multiplayer build. Host 0.5.11 (the number was not raised: tell this NRO from MP-B-0.3.4's by its hash),
multiplayer plugin 0.3.3 (unchanged). Everything MP-B-0.3.4 changed is in it.

## What changed since MP-B-0.3.4

1. **Base sync, ports 733 to 763** (base `6e6a3cf0`): LSFG's shared cache path and fixes, early depth, drawn resolves,
   the game-code batch 3, the memory predictor's tools, `natives/`. See `ultimate-sync.md`.
2. **Memory predictor rules of Burnout's own** (`app/src/cpu/hot/prefetch_ahead.txt`, 11 rules; `silent_stores.txt`,
   38 stores), made from a PC recording of a Sunshine Keys Traffic Attack race (early race, a crash at time-up, after
   the event). The recorder's finding: this game's main thread waits for memory about 2 % of its time (the base's two
   example games: 43 % and 26 %), so the rules are worth about 0.6 % in the model.
3. **New PGO profile**, recorded on a console at this revision, six sessions: Eastern Bay Crashbreaker Eliminator with
   its replay, Angel Valley crash (once the approach only, once through the pile-up), Lone Peak Traffic Attack,
   Sunshine Keys Eliminator, Eternal City Eliminator.
4. **An emulator fix:** the base's first-frame self-test of the look-ahead reads (a deliberate read of unmapped
   memory) ends the process in Ryujinx, which delivers no data abort to the program. It is skipped when there is no
   loader, and the log says so. A console runs it as before.

## Measured on a console (reproduced at this revision)

The same V1 console, 3 cores (`four_core_mode = false`, started from the homebrew menu), 720p, the owner's clocks (not
recorded by me), ten-second windows of the game's log, timed presses (slow driving, eliminated early in Eliminators).
One run of each build per event: differences of 1 to 2 fps are inside the spread.

| Scene | MP-B-0.3.4 | This build |
| --- | --- | --- |
| Angel Valley crash: approach | 60 | 60 |
| Angel Valley crash: cars still crashing | 23 to 27 | 23 to 27 |
| Angel Valley crash: wreckage settling | 34 to 36 | 34 to 38 |
| Angel Valley crash: pile at rest | 42 to 45 | 41 to 45 |
| Eternal City Eliminator, racing mean | 57.6 (lowest 52.5) | 58.7 (lowest 52.9) |
| Eastern Bay Crashbreaker Eliminator, racing mean | 59.6 (lowest 57.6) | 59.4 (lowest 56.2) |
| Sunshine Keys Eliminator, racing mean | 57 (lowest 42) | 57.5 (lowest 52.6) |

No measurable gain from the sync or the rules. The crash pile-up is as before: the game thread and the render thread
are both full there, and neither PGO nor the predictor moves it.

## Checks

- PC: the synced build went through the menus into two Traffic Attack races (the recorder build, no error line).
- Emulator (guard build, 420 s): race reached, 164 of 242 copies reached, 2,096,807 calls compared, 0 differences,
  no error line.
- Console: boot, menus, the five events above.

## Not tested

Four-core mode. Handheld. Online play on this build, on any machine. The no-mod notice and the new Configuration rows
on a console. The base's new options (LSFG, FSR, early depth) switched on. The owner's report that the Eastern Bay
Crashbreaker Eliminator is "really laggy" was not reproduced on 3 cores; his run's build, clocks and core mode are
not known to me.
