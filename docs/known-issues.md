# Known issues, by priority

P0 blocks a playable build, P1 blocks a release, P2 can wait. "Hardware" means seen on a real console; "emulator
only" means seen in Ryujinx and shown absent on a console. Do not fix an emulator-only fault at the console's
expense.

| # | Issue | Priority | Where seen |
| --- | --- | --- | --- |
| 1 | Sky black in races | **Fixed**, confirmed on the console 2026-11-25 (index buffers) | was hardware and PC |
| 2 | Menu backgrounds black | **Fixed**, confirmed on the console 2026-11-25 (movies decoded by FFmpeg; on the branch `base-sync`) | was hardware, emulator |
| 3 | Name entry shows a numeric keypad | P1, fixed in source 2026-11-25; console check outstanding | hardware |
| 4 | Bloom down-sample with another draw's constants | P2: with ring uploads the bloom passes are right; pushed-constant verify reports 0 errors | emulator capture |
| 5 | Movies black; whole 3D scene black (the final colour-grade draw writes zero; no movie quad is drawn) | P2 | emulator only |
| 6 | Everyday Switch build | Ran on the console 2026-11-25 (boot to race, no crash); not yet a full route or a speed comparison | hardware |
| 7 | Inexact renderer pieces (queries, bind counts for shaders, shadow lifetime, assumed state defaults) | P1: no freed-record use on a full race; shadows reach 4,096 (256 KiB) in 15 min | none visible yet |
| 8 | Float mode: all listed denormal sites read; one (`sub_8216FF58`) tests values against zero | P1, owner decision | PC census |
| 9 | D3D12 backend fails on PC (E_INVALIDARG on three 29-element layouts, then a null query-pool read) | P2 | PC |
| 10 | Profile log's per-frame renderer counters read 0 | P2 | hardware |
| 11 | EA Trax soundtrack silent (XMP playlists never played): fixed 2026-11-29, heard on the console 2026-11-28 (release-candidate-0.3.1) | P2 | all |
| 12 | Only one event type played | P1 | all |
| 13 | Release packaging: the package script and settings files are Burnout's now; the web installer is not | P1 | n/a |
| 14 | Split-screen multiplayer drops frames (12 to 18 fps in the owner's session, on the guard build) | P1: main thread at 94.5 %; one speed-up made, not measured on a console | hardware |
| 15 | Car paint matte and windows black (reflection cube made as a 2D texture) | **Fixed**, confirmed on the console 2026-11-28 (debug-beta-0.3.2, owner: "cars look good") | was hardware, PC |

## 1. Sky black in races

- **Symptom.** No sky and no haze in the race. The PC build on Vulkan shows a bright hazy sky.
- **Reproduce.** Guard NRO, first Traffic Attack event.
- **Cause (found 2026-11-25).** The sky dome's index buffer is made through `D3DDevice_CreateIndexBuffer`, and
  Renut's hook read this XDK's format argument (0 = 16-bit, 1 = 32-bit) as the reference XDK's, so the indices
  reached the GPU without their byte swap. On deko3d most indices then fell outside the vertex buffer and the dome
  collapsed (black). On PC Vulkan they read unrelated data (the grey, streaked sky of every earlier PC capture). See
  `burnout-notes.md`, "Index buffers made through CreateIndexBuffer".
- **Fix (in source).** `hooks/resource.cpp` `D3DDevice_CreateIndexBuffer_hook`. Verified on PC Vulkan: the dome now
  draws once per sky pixel as one smooth surface (RenderDoc, 2026-11-25). Not judgeable in Ryujinx (its 3D scene is
  black, issue 5).
- **Closed 2026-11-25.** Console runs `hw3` (guard NRO `4A2E05BB...`, handheld, through sys-botbase): the sky is
  present with the default settings and with every settings file (`out/console_runs/hw3/*_race1.jpg`), and the
  owner confirmed it. The owner's earlier report of a black sky was withdrawn. Everything below this line in
  this section is the record of the search made while the sky was believed black; the vertex-shader lead and the
  settings tests are moot.
- **Settings tried on the console without effect** (`test_settings/test1` to `test6`, owner's reports): vertex
  output trimming off; pushed constants and fast draws off; the LUT as a 3D texture; all three; zcull and the depth
  features off; the upstream console fixes' keys. Tests 1 to 4 also disturbed the start of the intro.
- **Console logs read** (`out/console_runs/hw2`, 16 runs): no failed shader compile, no refused draw or pipeline,
  the same texture and resolve formats as the emulator's log. One `[flash]` warning per run (a resolve
  destination's address reused by an 8x8 texture). 305 stages drew with the generic variant while uam compiled
  (6.5 s a compile).
- **Ruled out on the PC capture** (`out/rdc/sky3/pick_alpha`): frame alpha. The final frame's alpha is 0 for sky
  and road alike, so a presentation that honoured alpha would blank the whole picture, not the sky.
- **Not usable as evidence.** The emulator: its composite's pixel shader has no input variables as Ryujinx
  translates it (the texture coordinates are undefined), which is issue 5 and says nothing about hardware.
- **Lead (2026-11-25, read from the translated shaders and the emulator's draw log; not shown on hardware).**
  Every sky draw takes its colour from a texture read in the *vertex* shader, and no other draw in the game
  reads a texture there: vertex shaders `B81D5F05636BF5D0` (the six 128x128 reflection faces), `07B6854FF1652B86`
  and `A598D6C6A6F2B213` (the scene) sample fetch slot 16, a 32x32 DXT3 gradient, three times with `textureLod`
  and pass the result as COLOR0. Pixel shader `D80CD43441CAE862` outputs `c50.xyz * c50.w * COLOR0` and nothing
  else, so a vertex-stage read that returns zero gives exactly a black sky with everything else intact, which is
  what the console shows (`out/console_runs/hw1/shot_06.jpg`: white walls and lane lines are fine, so the
  colour-grading LUT is not the cause). In Ryujinx the read works (`out/rdc/emu_sky13/sky_texvals`). The base has
  a hardware-only fix for vertex-stage reads that is off by default (`banjo_deko3d_vertex_texture_barrier`, a
  vertex shader reading a texture before its write has landed); whether it applies to a static texture is not
  known. Console tests 11 (that key) and 12 (that key and `banjo_deko3d_texture_skip = false`) are written.
- **Next action.** Tests 11 and 12 first: a sky with either names the mechanism. Then
  `test_settings/test10_record_what_is_drawn.toml` on the console: a draw log (one frame in 600)
  with the resolve trace and a frame picture every 20 s. Compare its menu frame and race frame, draw by draw,
  with the emulator's reference log of the same keys (`out/emu_runs/emu_drawlog14`). Also untested: tests 8
  (no generic shader variants) and 9 (draw caches off), and a docked run.
- **Done when.** The sky is present on a console.

## 2. Menu backgrounds black

- **Symptom.** Black behind the menus on the console and in the emulator.
- **What happens (console runs `hw3`, 2026-11-25, draw log and resolve trace of test 10 against a PC run with the
  same keys, `out/pc_runs/menulog1`).** On the PC every menu frame starts: clear, one quad list of 4 vertices
  (vertex shader `737A7BB5E428A002`, pixel shader `8B8BB602A3FD03D7`: the movie picture), then the resolve to
  texture `A63C04F0` and the 2D draws. On the console the same frame is: clear, **0 draws**, the same resolve,
  then 73 2D draws. The renderer's 10 s counter of quad lists agrees: console 111, 565, 26, 0, 0, 0 from start
  to the race (the intro movies are drawn, the menus get none), PC about 500 to 600 in every 10 s of menu. So
  the quad is never submitted in the menus; it is not a draw the renderer shows wrongly.
- **Not the cause.** None of the twelve settings files changes it (`hw3/*_menu.jpg`, all black behind the 2D
  draws). The file is read: `ovid\BG1_N.xmv` is read through at about 1 MB/s during the menus. The format is
  the intro's (WMV3 1280x720); the audio differs (BG1 and the location movies: WMA 0x161 stereo 44.1 kHz; the
  EA HD intro: 0x162, 6 channels, 48 kHz).
- **Where the quad comes from (PC, `burnout_diag_quad_callers`, run `menuchain1`).** All 2,549 movie quads of
  the intro and the menus have one call chain: the menu system's tree walk (`sub_8247BDD8`, `sub_82476CE0`,
  `sub_82477078`), its draw callback `sub_8246BD28`, the image draw `sub_8235F6E0`, `sub_8235C8B0`,
  `sub_8235AA30` and the 2D batch flush `sub_82355FD0`. The menu system is a Flash-like library (its strings
  name MovieClip, `IsVideoPlaying`, `GetRequestedMovie`); the movie is an image element of it. The video codec
  is the game's own code (the SDK's FFmpeg has no WMV3 decoder), player class `CCalMoviePlayer`.
- **Likely cause (console profile `hw3/rex_profile.log`; a reading, not a proof).** During the intro movies one
  guest thread runs at 96.2 % of a core (the decoder, guard build, handheld, 1020 MHz): it only just keeps up.
  In the menus no thread but the main, render and audio ones is above 1 %, and the total falls from 142 % to
  51 %: the decoder is not decoding. `BG1_N.xmv` is 93 MB of 1280x720 WMV3; a decoder that cannot keep real time
  skips to the next key frame, falls behind again and never delivers a picture. The emulator, slower still,
  shows no movie at all, the intros included. The PC shows it pinned to one core and with audio muted (runs
  `menuaff1`, `menumute1`): it is far faster.
- **Shown not to be it.** The word at `82A5900C` behind `IsVideoPlaying` steps the same way on the PC and in
  the emulator (`burnout_diag_watch`, runs `menuwatch2`, `emu_watch15`).
- **Cause, confirmed (console profile with stack samples, `hw3/prof_rex_profile.log`, everyday build).** In the
  main menu the decoder thread runs at 98.2 % of a core for as long as the menu is up and no frame is shown;
  94.5 % of it is in machine copies of Microsoft's WMV9 decoder (`sub_825CD5F8` 18.8 %, `sub_825D5400` 15.1 %,
  `sub_825C8AD8` 11.3 %). The menu movie is 9.9 Mbit/s against the intro's 8.6: the intro just fits one
  1020 MHz core, the menu movie does not. The everyday build changes nothing (same 96 to 98 %).
- **Fix (2026-11-25).** `app/src/cpu/burnout_wmv_ffmpeg.cpp`: the base's native WMV3 decode
  (`katamari_wmv_ffmpeg.cpp`) with this game's wrapper functions (decode `sub_824C02F8`, get output
  `sub_824C0358`, flush `sub_824C01F0`, destroy `sub_824C0248`, GetData `sub_824BFF30`, status
  `sub_824BFE58`; the same XMedia WMV9 wrapper, offsets unchanged). Key `burnout_wmv_ffmpeg`: 1 FFmpeg
  (default), 0 the game's decoder, 2 both and compared. Two changes from the base's file: guest addresses go
  through the PC's physical-window offset (the codec objects are at EFxxxxxx here), and mode 2 captures the
  frame's bytes at GetData. **Verified:** PC mode 2, 240 frames of five movies, 0 samples differ from the
  game's decoder (run `wmv_cmp3`); PC mode 1, the scripted route, 4.6 to 4.9 ms a frame, no error (`wmv_ff1`);
  emulator, the Switch guard build: the Save/Load menu shows its background and the quad-list counter is
  non-zero from the intro on, where it was 0 (`emu_wmv16`).
- **Console (2026-11-25, runs `hw4`, everyday build `9EADCFC9...`, docked, 30 fps cap).** The Save/Load menu
  shows its background (`hw4/ev2_menu2.jpg`) and the owner reports the menus working. FFmpeg takes 16.6 to
  18.4 ms a frame at 30 frames a second, about half a core; 0 frames failed or damaged.
- **Earlier plan, superseded.** Run the everyday build on a console (never run; the guard build's checks cost CPU). If the
  menus show, done. If not: measure the decoder (the profile's stack sampling on that thread), then either
  machine copies of its hot functions, or a native WMV3 decode behind `CCalMoviePlayer` (the base had one for
  another game's player, `katamari_wmv_ffmpeg.cpp`, not taken into this port). A native decoder is a
  hand-written native and needs the console profile first.
- **Done when.** The background is present on a console, or the reference is shown to have none.

## 3. Name entry shows a numeric keypad

- **Symptom.** Creating a player file on the console opens a numeric keypad; a text keyboard is expected.
- **Cause (found 2026-11-24).** The game asks with flags `0x30000064` (gamertag, numeric and alphabet sets). The
  Switch keyboard code chose the number pad whenever a digit set was asked.
- **Fix (in source, untested on hardware).** `sdk/src/kernel/xam/xam_ui_switch.cpp`: the number pad only when no
  letter set is asked.
- **Done when.** Text entry works on a console.

## 4. Stale pixel-shader constant in the first bloom pass

- **Evidence.** An emulator capture: the scene pass is right; the first 320x180 pass computes
  `2 * texel * c50.x - c50.y` with c50 holding the scene's camera values, where the game writes (1.25, 0.47) inline
  just before. A probe showed the guest holds the right value on both PC and Switch builds.
- **Tried without effect.** Depth shortcuts off; fast draws and pushed constants off; delta verification (0 of
  500,000 draws differ); no delta chain and no narrowed captures; the `FlushStatePackets` fix (a real defect, fixed,
  but not the cure).
- **Cause.** Unknown. The loss is between the guest's device image and the constants uploaded on the deko3d path.
  Candidates: the pixel tag word (device word 3) not consumed on a path specific to the Switch build; emulator timing.
- **Second capture (read 2026-11-25).** In another frame the same draw's c50 held the values the later composite
  draw uses, and its vertex shader placed the full-target rectangle in the top quarter, so the vertex constants were
  wrong as well. The draw reads float constants belonging to another draw of the frame, different each time.
- **Next action.** Then log, for that draw, the tag words
  at capture time and the constant block uploaded (`backend/queued.cpp` and the deko3d constant upload). Confirm on
  a console whether c50 is stale there at all before spending more emulator time.
- **Done when.** The uploaded c50 equals the guest's value on the Switch path, or the effect is shown to be the
  emulator's.

## 5. Movies and scene black in the emulator

Seen in Ryujinx only; the console showed both correctly. Tracked so that nobody "fixes" it blind. It may share a
cause with issue 4.

## 6. Everyday Switch build

The everyday build folder was last built before the renderer hooks were bound. It needs `BURNOUT_RENUT_HOOKS=ON`,
a rebuild, an emulator pass on the guard build for correctness and a console run for speed. **Done when** the
reference route completes on the everyday build on a console.

## 7. Inexact renderer pieces

| Piece | State | Needed |
| --- | --- | --- |
| Occlusion queries (`sub_82384AF0`, `82384BE0`, `82384D28`, `82384ED0`) | Stubs: a query always answers "many pixels" | Real queries, and a scene that shows the difference |
| Bind counts for shaders and vertex declarations | Not covered; this XDK counts them at +4 on bind | A check for release-while-bound, then the same host-side count as other resources |
| Shadow headers | Never freed; one per distinct address the game uses | Measure growth over a long session; free on a proven lifetime |
| States this XDK lacks (HiZ enable and write, last pixel, line width, buffer-2 frames) | Assumed defaults | Confirm each default against the reference GPU |
| Device struct against raw offsets for the state call tables | Two views of the same bytes | Make the struct match this game or remove struct access |

**Done when** each has a test that would fail without the fix.

## 8. Float mode

The Switch build runs all guest float code in one flush mode (`BLUR_FPCR_ONE_MODE`). A PC census met denormals in
23 of 41 ten-second windows. Sites by share: `sub_82357D08` 29 %, `sub_82576C10` 25 % (audio), `sub_8234E778`,
`sub_82564F60`, `sub_82573C50`, `sub_82234200`, `sub_8232DE98`, and six more in `burnout-notes.md`. **Next action:**
read the generated code at each site (`tools/census_sites.py --denormal`) and decide whether a denormal there can
become a divisor or a guard. **Done when** each site has a written verdict and the owner has accepted the default.

## 9. D3D12 on PC

Three pipelines fail to build at the race ("29 input elements"), then a crash in plume's query pool. Use
`--renut_gpu_backend=vulkan`. Not investigated; the Switch uses neither backend. A crash writes
`burnout_crash_stack.txt` beside the executable for `llvm-symbolizer --obj=renut.exe --relative-address`.

## 10. Profile counters

`rex_profile.log` shows "per frame: 0 draws" under Renut: those counters belong to another renderer path. Use
Renut's own 10 s lines. **Done when** the counters are fed from Renut or removed from the report.

## 11. Custom soundtrack

`Playlist ... not found` error lines from the game's XMP calls in every run. **Next action:** listen to a run
with audio on and decide whether the calls need an implementation.

**Fixed 2026-11-29 (release-candidate-0.3.0).** The EA Trax songs were never heard: the game makes 41 one-song
title playlists (`GAME:\eatrax\00.wma` to `40.wma`, ASF with WMA 2, 44.1 kHz stereo) and plays one with
`XMPPlayTitlePlaylist`, but Xenia's XMP only kept the state, and returned early because the game hands the playback
controller back to the system at start-up. Now (`xmp_title_playback`, on) the song is read through the VFS, decoded
by FFmpeg's WMA decoder (`sdk/src/audio/wma_music.cpp`: ASF reader, cubic resample to 48 kHz) and played through a
host client of the audio system (`AudioSystem::RegisterHostClient`); the title's `XMPSetVolume` applies, times
`xmp_music_volume` (1.0). At a song's end the playback behaviour picks the next one or goes idle (the game sets
in-order, no repeat). PC run `xmp_pc4` (race route, 240 s): the playlists made, `10.wma` loaded in 55 ms, music
at RMS 0.17-0.20, peak 0.52-0.55, the game's volume 0.65 (0.45 and 0 at its fades), 0 error lines. The
remaining `Playlist ... not found` lines (deletes of handles the game never had) are debug lines now.

**0.3.3 (2026-11-29): "little variety, the menu song goes on into the race".** In this version the game has one EA
Trax rotation for menus and races (per-song on/off and shuffle only) and changes songs at a song's end or a skip, so
a song carrying on into a race is the original behaviour (`burnout-notes.md`, "EA Trax"). Port faults fixed: the
playback controller read as "not in control" (no in-race song banner, the song not paused in the pause menu), a
state notification on every `XMPContinue`, a missing song left "playing" for ever, playlist lookup by a stale
handle, and the song log budget that hid the rotation.

## 12. Coverage

Play every event type, Crash mode and split screen on PC Vulkan first, then on the Switch path. Cover or remove
the machine copies no route reaches.

## 13. Packaging

`dist/switch/README.txt`, `tools/package_switch.ps1`, `tools/forwarder/*` and most of `docs/` outside the
`burnout-*` pages still describe Beautiful Katamari. The web installer's `game.json` for this game does not exist.

A local tool covers the player's side since 2026-11-27: `tools/burnout_sd_maker.bat` ([sd-maker.md](sd-maker.md))
makes `switch/burnout-nx/` (NRO, `renut.toml`, `game_root`) from a disc image, with the NRO built on the PC or taken
from a finished build. It is not the web installer: that one ships an NRO built without the game's shaders and makes
the shaders in the browser, which this port's build does not do yet.

## 14. Split-screen multiplayer drops frames

- **Report (owner, 2026-11-25).** Multiplayer drops frames on the console.
- **Measured from that session** (`out/console_runs/hw4/owner_renut.log`, `owner_rex_profile.log`; the guard build
  `24D27459...`, which is slow by design, docked at 1080, stack samples on): 12 to 18 fps for about five minutes;
  render thread busy 35 to 48 ms a frame in the log's own count, GPU 8 to 9 ms. Per thread: the game's main
  thread 94.5 % of a core, the audio worker 68 % (`sub_8256D640` half of it, `sub_82582E28` 17 %), the render
  thread 53 %, the XMA decoder 15 %. The GPU is not the limit; the main thread is.
- **On the main thread:** `ShadowHeader` 8.3 % (this port's own code: two locks and two hash lookups at every
  texture and stream bind), `CaptureDelta` 5.4 %, `SetShaderConstantsF` 2.7 %, the mutex calls 4.5 %, then the
  game's own functions at 1 to 3 % each.
- **Done (2026-11-25, in source, not measured on a console).** `ShadowHeader`'s common path without a lock: the
  header-to-shadow pair in a table of atomic words, and the kind a shadow was made for in the shadow's last word
  (`hooks/resource.cpp`). PC route clean (`shadowfast1`), emulator guard run to the race with 0 differences
  (`emu_shadow17`). Everyday NRO `1FB23F59...` kept in `out/builds_archive`, not on the console.
- **PGO (2026-11-27).** The first profile-guided build takes about 15 % off the main thread and 20 % off the
  process in a single-player race on the console (`hw8`; numbers in the progress log). Split screen not yet
  measured with it.
- **Measured on PGO builds (2026-11-27, `hw8`, `hw10`).** 24 to 45 fps depending on the track, the main thread
  pegged at about 11 us a draw and 2,800 to 3,000 draws a frame; the GPU needs about 9 ms. A second PGO cycle
  trained on split screen and a fast path for the bind header checks showed no gain. What is left is the
  per-draw work itself: `CaptureDelta`, `QueueDraw`, the three bind hooks and the game's own draw loops. Until
  that is cut, `frame_cap = "30"` is the setting for split screen.
- **Next action.** Repeat the split-screen session on an everyday build with stack samples: the guard build's
  numbers do not count for speed. Then PGO (needs the owner's word), which is the base's largest known CPU gain,
  and the audio worker's two functions.
- **Done when.** Split screen holds its frame cap on a console.

## 15. Car paint matte and windows black

- **Seen** on the Switch and on the PC (Vulkan): no reflection or shine on the paint, black windows. On an Xbox 360
  the paint is glossy and the glass reflects the scene.
- **Cause (proven in a capture, 2026-11-29).** The reflection cube (`CreateTexture` type 5, this XDK's cube) was made
  as a 2D texture with six slices, so its fetch constant said 2D and the paint and glass shaders' cube fetch read
  Renut's black null cube. Details: burnout-notes.md, "Cube textures made through CreateTexture".
- **Fixed in source** (`hooks/resource.cpp`); PC Vulkan shows the reflections (`out/pc_runs/cubefix_ab`).
- **Done:** the owner saw glossy paint and reflecting windows on the console with debug-beta-0.3.2 (2026-11-28, run
  `renut_040`, kept in `out/console_runs/hw_cube1`).
- **Related, not shown wrong:** this XDK's volume (4) and array (8) types are still read as 2D textures without the
  array bit; the game makes one type-8 texture (32x32x32). Worth a capture if a look-up table looks off.

## 16. The port's pages (JUKEBOX, MODS, ACHIEVEMENTS, EXTERNAL SETTINGS)

- **Black background behind a page in the front end: fixed in source (0.5.1).** The menu draw hook skipped every
  game menu while a page was open, and the background video is one of them. Now the video's menu is drawn and only
  the menus above it are skipped (burnout-notes.md, "0.5.1"). PC window pictures and an emulator picture show the
  movie behind the page. **Done when** the owner has seen it on the console from both entry points.
- **Open: the game's song banner slides in under the page** for a few seconds when a song starts while a page is
  open. Cosmetic. **Next action:** find the banner's node in a capture, then leave it out like the other menus.
- **Open: Driver Details > Settings rows in the emulator.** The emulator's test save starts inside the first World
  Tour event, so the front-end rows were opened only on the PC build (by log and window pictures). The pages
  themselves were seen in the emulator through `mod_pages_test_open`.
- **Return to the row:** on PC, after B from JUKEBOX the next Down + A chose MODS, and after B from MODS the next
  Down + A chose EXTERNAL SETTINGS (run `p_dd`): the game's menu is never closed, so its selection stays.
- **Jukebox switched off:** on PC (run `p_dd_off`) neither menu gets a JUKEBOX row, the first new row opens MODS,
  and the game goes on.
- **Not tested anywhere:** docked against handheld layout on a console, a profile switch with a page open.