# Releases

Numbered releases are local folders made from one finished Switch build by `tools/make_release.ps1`. They hold the
recompiled game code, so they are never committed, uploaded or attached anywhere; `out/` is ignored by git.

## The two kinds

| Kind | For | What differs |
| --- | --- | --- |
| `debug-beta-X.Y.Z` | Testers who play through the game and send their logs back | Frame-rate counter shown, log files written, the profiler and stack sampling on, `banjo_frame_tap` on (screen streaming and recording with switch-frame-tap, see `docs/frame-tap.md`), a README that lists the files to send |
| `playable-beta-X.Y.Z` | People who only want to play | No log files, no counter, no profiling |

Both kinds of one number are packed from the **same** `renut.stripped.elf`, so a tester's profile describes exactly
the code players run. Only the version text in the NRO and the `renut.toml` beside it differ.

## Numbering (the owner's rule, 2026-11-27)

`X.Y.Z`, the same number for both kinds of one release:

| Part | Raised for | Example |
| --- | --- | --- |
| `Z` (0.0.**1**) | Minor changes: a fix, a speed-up, a retrained profile, a settings change | 0.0.1 to 0.0.2 |
| `Y` (0.**1**.0) | Major additions and release candidates: a new feature a player would name (the mod loader, single events), or a build proposed as final | 0.0.7 to 0.1.0 |
| `X` (**1**.0.0) | The full release | 0.9.x to 1.0.0 |

Raising a part sets the parts to its right to zero. A number is used once: `make_release.ps1` refuses a name that
exists, so a mistake is fixed by the next number, never by replacing a release. "beta" stays in the name until 1.0.0.

## Making one

1. Finish the build the release is made from. For a release meant for others that is the profile-guided build
   (`app/out/switch-pgo-use`): see `building.md` for the instrumented build, the training and the merge.
2. Check it: the guard build of the same source in the emulator (0 differences), then the release build on a console
   over the reference route (`testing.md`).
3. Both kinds, with the same number:

   ```
   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -Name debug-beta-0.0.1 -Kind debug -Build app\out\switch-pgo-use -Notes "..."
   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -Name playable-beta-0.0.1 -Kind playable -Build app\out\switch-pgo-use -Notes "..."
   ```

   Each writes `out/releases/<name>/` (`switch/burnout-nx/` to copy to the SD card, `README.txt`,
   `RELEASE_INFO.txt` with the commit and the SHA-256) and a shortcut `Burnout NX - <name>.lnk` in the folder above
   the repository.
4. Add a line to the table below and to `burnout-progress.md`.

A release holds no game files. Its README tells the user to put their own extracted copy in `game_root`.

## Releases made

| Number | Date | Source | What it is |
| --- | --- | --- | --- |
| 0.0.1 (debug-beta, playable-beta) | 2026-11-27 | `main` `178b9556`, `app/out/switch-pgo-use`, PGO cycle 2; stripped ELF SHA-256 `A06A4CA3...` | The first numbered pair: native movie decode, the sky and keyboard fixes, the bind fast paths, a profile trained on split screen and World Tour. Made before this exact code had run on a console; the console check is recorded in `burnout-progress.md` |
| 0.0.2 (debug-beta only) | 2026-11-27 | `claude/frame-tap-debug` `5294e38b`, `app/out/switch` (everyday build, no PGO); stripped ELF SHA-256 `030C1FCA...`, NRO `8C4A067D...` (archive b014) | switch-frame-tap support (`docs/frame-tap.md`): the fault handler survives an attached debugger, and `banjo_frame_tap = true` presents uncompressed R8G8B8A8. Not run on a console when made; the owner copies it to the card |
