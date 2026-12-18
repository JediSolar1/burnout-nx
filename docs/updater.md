# The in-game updater

Added 2026-12-15. Code: `app/src/updater/`. Tests: `tools/tests/updater_core_test.cpp`,
`tools/tests/updater_popup_render.cpp`.

At start a background thread asks GitHub for the latest release of the port's repository. When that release is
newer than the running build and carries a checked NRO, a popup offers it at the game's main menu. Nothing is
downloaded or written before the player presses A or Y.

## What is configured

| What | Value | Where it comes from |
| --- | --- | --- |
| Repository | `JediSolar1/burnout-nx` | git remote `origin`; cvar `updater_repository` |
| Endpoint | `https://api.github.com/repos/<repository>/releases/latest` | GitHub leaves drafts and prereleases out of it |
| NRO asset | `burnout-nx.nro`, matched exactly | the SD card layout (README), `REX_SWITCH_FALLBACK_EXE`, the asset of the existing releases; cvar `updater_asset_name` |
| This build's version | `BURNOUT_NX_VERSION` in `app/CMakeLists.txt`, or `-DBURNOUT_NX_RELEASE_VERSION=X.Y.Z` at configure | one variable is the NRO's version (`rexglue_switch_add_nro`) and the updater's; the plugin host version stays `BURNOUT_NX_VERSION` |
| Release version | the first `X.Y.Z` in the tag, else in the release's name | `v0.5.12`, `beta-0.5.12`, `release-candidate-0.6.0` all read |
| Integrity | the asset's `digest` (`sha256:...`) that GitHub computes at upload, and its `size` | no manifest file: the release process has none |

Cvars (`renut.toml`, group Burnout/Updater): `updater_enabled` (true), `updater_preview` (false),
`updater_repository`, `updater_asset_name`.

## What a release needs to be offered

1. Published as a full release: not a draft, not marked "pre-release". Every release made up to 2026-12-15 is a
   prerelease, so `releases/latest` answers 404 and the updater stays silent.
2. In a repository the console can read without signing in. The repository is private today: an anonymous request
   gets 404. No token is built into the NRO.
3. A tag or a name with a version above the build's `BURNOUT_NX_VERSION`.
4. An asset named exactly `burnout-nx.nro`, uploaded so that GitHub shows its SHA-256 digest (assets uploaded since
   mid 2025 have one).

`docs/releases.md` says releases hold recompiled game code and are not uploaded. Whether to publish NROs is the
owner's decision; the updater only reads what is published.

## When it stays silent

One log line (`[updater] no update offered: <reason>`) and nothing on screen when: the console is offline; GitHub
answers 403 or 429 (rate limit), 404 or anything but 200; the answer does not parse; the release is not newer, is a
draft or prerelease, or is the tag the player skipped; there is no asset of the exact name, its URL is not https,
its size is 0 or over 512 MB, or it has no SHA-256 digest; the program was not started as `sdmc:/...nro` (Ryujinx
gives no path) or the homebrew loader cannot load a next NRO; `updater_enabled` is false.

## The popup

Shown only at the game's main menu, after it has been up for a second with no game message box, none of the
port's pages or the game menu open, no shader preparation running and the pad not held by another menu.

| Button (Switch letters) | Action |
| --- | --- |
| A | INSTALL & RESTART |
| Y | INSTALL + KEEP BACKUP: the previous NRO stays as `burnout-nx.nro.bak` |
| B | NOT NOW: offered again at the next start |
| X | SKIP THIS VERSION: the tag is written to `updater_skip.txt` beside the NRO; a later release is offered |

The buttons are read by the keys `switch_imgui_input.h` gives ImGui (A FaceRight, B FaceDown, X FaceUp, Y F24), so
the letters hold whatever `input_xbox_layout` says. The game's input is blocked from the popup's first frame; the
buttons count only after all are released, and the game gets the pad back only after the closing button is released.

## Install

On the worker thread: `GET` the asset over HTTPS (the console's TLS service, its trusted authorities, host name and
dates checked; redirects followed only to https) into `burnout-nx.nro.download`, hashing as it is written. The byte
count must equal the release's `size` and the SHA-256 its digest, or the download is removed and the popup says the
update failed. Then:

1. `burnout-nx.nro` is renamed to `burnout-nx.nro.old`.
2. `burnout-nx.nro.download` is renamed to `burnout-nx.nro`. If that fails, `.old` is renamed back (the rollback).
3. `.old` becomes `.bak` (Y) or is removed (A).

The restart is on the UI thread: `rex::kernel::xam::ReloadNroNow` (the code XamLoaderLaunchTitle's relaunch already
used: `envSetNextLoad`, every guest thread paused, the log flushed, exit).

## Preview

`updater_preview = true` shows the popup at the main menu with a made-up release one patch above the build. It makes
no request, writes no file and does not restart; A and Y show what they would do, B and X close it.

## Checks without a console

```
clang++ -std=c++20 -O2 -I app/src/updater tools/tests/updater_core_test.cpp app/src/updater/updater_core.cpp -o updater_core_test
./updater_core_test
```

`tools/tests/updater_popup_render.cpp` (build line in its header) draws every state of the popup at 720p and 1080p
into PPM files with a small software rasteriser.

## Not yet checked on a console

See the entry of 2026-12-15 in `burnout-progress.md`.
