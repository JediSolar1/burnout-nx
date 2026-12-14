# MP-B-0.3.4: no-mod notice, new Configuration rows, LTO + PGO build

Experimental multiplayer build. Host 0.5.11, multiplayer plugin 0.3.3 (unchanged), base at port 732.

## What changed since MP-B-0.3.3

1. **XBOX LIVE without the multiplayer mod.** Choosing XBOX LIVE with the mod missing or switched off shows a notice,
   "Multiplayer is not currently supported for this build.", and does not start a sign-in.
2. **CONFIGURATION has the new base's options:** HANDHELD ANTI-ALIASING, DOCKED ANTI-ALIASING, UPSCALE FILTER,
   FRAME GENERATION (LSFG), FRAME GENERATION MODEL. LSFG needs its shader cache in `sdmc:/config/lsfg`; none of the
   five was switched on in a test.
3. **The NRO is an LTO + PGO build** (in-place machine copies, profile recorded on a console at this revision:
   a Lone Peak race, an Angel Valley crash event, the start of a Sunshine Keys event; three sessions merged).
   It reads its shaders from `deko3d_glsl.bin`, which must sit beside the NRO. Without that file the screen stays black.

## Measured on a console (reproduced at this revision)

One V1 console, 3 cores (`four_core_mode = false`, started from the homebrew menu), 720p, the owner's clock settings
(not recorded by me), ten-second averages from the game's own log. Driven by timed presses: slow driving, light traffic.

| Scene | Round 1 (race profile only) | This build (round 2) |
| --- | --- | --- |
| Menus, intro | 60 | 60 |
| Lone Peak, race | 60 in 26 of 28 windows, two at 52 to 53 | not rerun |
| Sunshine Keys, Eliminator | mean 56, dips to 48 and 51 | mean 57, dips to 42 and 44 |
| Angel Valley, crash: approach | 60 | 60 |
| Angel Valley, crash: cars still crashing | 21 to 25 | 23 to 27 |
| Angel Valley, crash: wreckage settling | 29 to 36 | 34 to 36 |
| Angel Valley, crash: pile at rest | 39 to 42 | 42 to 45 |

The console profile of the pile-up (round 1, 30 s block): game thread busy 100 %, render thread 93 %, about 2,000 draws
a frame, no function above 7 %. PGO does not close that gap; it needs work on the draw path for many-wreck scenes.

## Not tested

Four-core mode (it cuts this console's network link, so the control tool cannot be used with it). Handheld. Any online
session on a console with this build. Road Rage, Traffic Attack, split screen. Locations other than the three the test
save has unlocked. The new Configuration options switched on. The no-mod notice on a console (emulator only).

## Console facts met on the way

- A forwarder that lets the game use four cores drops the console's Wi-Fi link as an event loads. Started from the
  homebrew menu with `four_core_mode = false` the link held for every run.
- `ninja` does not see a changed profile: clean the `switch-pgo-use` folder before building with a new one.
- The release NRO shows a black screen with a working FPS box when `deko3d_glsl.bin` is missing.
