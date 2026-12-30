# Progress log

## 2026-11-19, initial preparation

- Read the ultimate README and building instructions, fixes ledger, off-by-default policy, Katamari worked example/crash findings, XDK notes and both optimisation guides plus CC2.
- Read the method start page and entire renderer porting guide; continuing the detailed renderer, shader and codegen references. Read PGO, controls and XDK-version references. Opened the older Peggle prompt as requested; newer base/user rules take precedence (including no delegation).
- Confirmed about 113 GiB free on G: before setup.
- Copied base files (excluding Git history and Katamari PGO folders), initialized fresh Git repository.
- Inspected supplied executable: correct title, XDK 2417, entry 825B0500.
- Found existing designated emulator profile and extracted game directory; neither altered yet.
- No build, emulator run, console action, upload, download or push performed.

## Host setup and game-layer reset

- Host CMake configure completed with LLVM 23.1.1 / VS 2022 and vendored dependencies; no dependency downloads.
- Reset Katamari's function boundaries, register-diet exception lists, hand natives, copy lists, promotions, stage diagnostic, DLC hiding policy, configs and icons. Reusable renderer hook bodies have unbound identifiers pending Burnout mapping. Preserved the old hook text only under ignored out/ for matching evidence.
- Kept generic copy helpers and guard machinery. Initial generation uses conservative register-diet settings pending audits.
- Copied the supplied extracted disc tree into the external game folder; app/assets is a junction to it. No extra XEX module was found.
- First host compile found missing FFmpeg configuration entry headers in the base snapshot. Added a platform dispatcher over its existing platform configurations, common public endian/alignment configuration and a source-release version header. Host generator build passed; candidate universal handoff, other targets still unverified.
- Python xxhash is absent. Pillow and the local patched Ryujinx executable are available. Investigating an offline solution.

## First Burnout generation

- Initial analysis found two unresolved tail-only entries. Disassembled their complete bodies: 8256C6F0 increments a reference count and returns; 8256DB78 dispatches to virtual methods or returns E_INVALIDARG. Added explicit boundaries in app/config/renut_funcs.toml.
- Codegen then passed (185 output files, 20.7 seconds). Full post-codegen processing and runtime validation remain pending. Running raw calling-convention censuses first.
- Entry census passed its pointer-vector requirement. Exit census flagged 33 of 6,234 sites, including vectors; configured EXIT_ABI=0 and HOOKS_ABI=0 conservatively. Detailed site audit remains pending; no copies enabled.
- First full post-codegen attempt exposed two tool assumptions: indirect-call tagging expected LR stores to be elided, and read-only folding assumed PE preferred base equals XEX load base. Burnout retains PE 0x00400000 but loads at 0x82000000. Updated indirect matching for an intervening LR assignment and both constant-folding passes for the generated load base. Rerun in progress; candidate universal handoffs after validation.
- Removed dormant example-game ring-wait and keystroke-hook blocks from compiled generic source files. Renderer-specific allocator/current-thread imports now have deliberately unbound identifiers pending Burnout mapping.
- Located installed Windows SDK 10.0.26100 DXC executable, library and headers; no download needed for DXC. Integration pending.

## Continuation checkpoint

- Updated indirect matcher validated at 6,105 tagged bctrl sites. Both read-only folding passes completed: straight-line 8,342 float / 1,566 double / 132 integer / 137 vector; CFG 2,521 additional loads. 449 import records remain excluded.
- Shader executable census: 131 valid 0x0E occurrences (67 VS, 64 PS), 119 unique original containers. External asset scan and translation pending. Offline vendored XXH3 helper built; two known vectors passed.
- Explicitly unbound 323 unmapped renderer registrations. Still audit all other stale source mentions before enabling hooks or copies; direct-call analysis currently sees 533 named addresses, including dormant sources.
- Removed the inherited interpreter target list from future post-codegen runs and disabled the unqualified game-specific lazy-log10 copy step. Also defaulted BANJO_DEAD_DEFS_NO_ABI=1 alongside conservative machine-copy exit/hook bounds. The currently running Python parent loaded the earlier script: rerun the full pipeline with these final defaults before any build is trusted.
- Review handoffs written outside the repo under ../out/burnout-ultimate-handoff (four patches plus README, explicit test limits). Refresh using out/write_handoffs.py after changes.
- GitHub identity remains unresolved: no global identity and no noninteractive authenticated GitHub credential. Do not invent an address or reuse another project's contributor identity; no commits yet.
- Goal tracking reports usageLimited. At checkpoint the second post-codegen attempt is still running (out/post-codegen.log); no PC app/NRO/emulator/console test or package exists. Check its result, then finish conservative post-codegen, pointer/gap/switch audits and repeated calling-convention audits before building. No performance measurements were made.

## 2026-11-20 resumed goal

- Active deadline extended to November 23, 23:59 CST (November 24, 05:59 UTC). Previous turn made bootstrap progress; its post-codegen process has now completed. No compiler or emulator was running on resumption; about 108 GiB free on G:.
- Pointer fixpoint accepted 39 complete functions from 42 candidates and reached a fixpoint on pass 2. Three remaining candidates have no generated code, retained as rejected evidence under out/ptrscan/pass1. Real codegen passed again after adding the 39 evidenced boundaries.
- Found r1_local.py treated an empty explicit choice list as unrestricted. Changed the selection check to distinguish an empty set from no selection; full-pipeline verification pending. This is a candidate generic tool fix.
- Exit census can now enumerate reachable read instructions behind each flagged site with --reads, for the required complete audit after boundary discovery.
- Inspected every original exit site's reachable reads. Corrected missing estimate/cache def-use rules; direct mask assertions passed. Corrected entry census: none. Corrected exit census: four of 6,250 sites, all unconditional debug traps emitted without an r0 read. Restored EXIT_ABI=1 / HOOKS_ABI=1; kept the separate dead-definition ABI opt-in disabled.
- Gap sweep accepted 35 more complete functions and reached a fixpoint. Static switch check found no crash-risk discrepancies; manually checked the three unknown bounds (5, 21, 8 cases), documented in burnout-notes.md.
- Archived unbuilt example-game sources under ignored out/, removed obsolete shared declarations, and replaced 704 legacy-address handler identifiers with neutral unbound IDs. Mapping reference remains ignored. Removed the old photo/widescreen guest hooks and game-specific keyboard/pad layout hooks; no widened camera/pool behavior is qualified. Generic capture, input UI and renderer infrastructure remain.
- Local Windows SDK DXC supports SPIR-V. Prepared ignored binaries/library from that installed SDK with tools/setup_local_dxc.ps1. No downloads.
- Scanned every non-XEX asset (802 files / 3.84 GB) for plain containers: nine additional unique shaders in the lion logo objects, combined inventory 128. Compressed/runtime inventory and shader translation remain pending.
- Updated root README with the actual unverified port status and preserved the original base provenance and credits.
- Full post-codegen after boundary discovery completed successfully. Empty r1 selection now selects 0 functions (previous bug selected 9,249), validating the generic selection fix. No copies or hand natives selected. Source neutralisation continued during the pass; the fresh PC build's automatic codegen/full post pass must incorporate the final hook-scanner inputs before trusting that build.
- Prepared tools/run_ryujinx.ps1 for the exact own profile and SD folder: build/emulator exclusion, >=8 GiB free commit, guard-build checks, own-PID stop, preserved logs, SD TOML restoration in finally. Syntax parsed successfully; not executed. Own SD's game_root junction points to the external game folder. Both key files match the working profile; firmware manifests match at 235 files (names/sizes). Actual firmware version still to confirm in an emulator log.
- Switched local build scripts to VS 2022 / LLVM 23 / installed Python; initial PC target is Vulkan-only with the SDK GPU as a boot diagnostic. Renut D3D hook/layout mapping remains required for the requested port. Switch script explicitly disables NVK and uses six jobs. No PGO/console build or run authorized.
- First PC build configured and compiled most SDK targets, then stopped at 829/1047. Missing out/glslang tool path and Windows Device Guard blocking the newly linked rexglue.exe. Code Integrity events 3077/3033 confirm the signing-policy denial. No security settings changed and no alternate execution of the denied executable attempted.
- RenderDoc's existing plugins/spirv/glslangValidator.exe is available. Added REXGLUE_AUTO_CODEGEN (default ON) to the SDK init template and synchronised generated boilerplate. OFF explicitly consumes existing generated sources, checks their presence/PCH, and never invokes the generator; it does not resolve the OS execution block. This permits compiling the already generated tree. Future generation remains unavailable until the restriction is resolved through normal administration.
- Running full post-codegen again for the final source-scanner inputs before configuring manual-generated mode. Local configure helper is ignored out/config_pc_pregenerated.bat; source code remains the existing validated generated tree, not a claimed fresh generator run. No app boot yet.
- Browser identity lookup failed to provide a signed-in account (browser capability became unavailable). Git identity is still unresolved; no auth changes, uploads, pushes or commits.

## 2026-11-22 continuation (new session)

- Recheck before any work: no compiler, generator, application or emulator of this port running; 108.2 GiB free on G:, 36.7 GiB free RAM, 28.7 GiB free commit. Another session's short Python jobs (an unrelated project) come and go; left alone.
- `out/post-codegen-final-inputs.log` ends "optimised codegen steps done". `tools/direct_calls.py --check`: 45,912 direct calls present, 0 still convertible (exit 0).
- Ran `out/config_pc_pregenerated.bat` (log `out/pc-config-pregenerated.log`): REXGLUE_AUTO_CODEGEN=OFF in the cache, "Consuming existing generated sources", BANJO_GLSLANG_VALIDATOR = RenderDoc's glslangValidator.exe. The manual-codegen option is thereby configure-validated; the denied generator was not executed.
- Build 2 (`out/pc-build-2.log`): every SDK and game source compiled (226/228); the link of renut.exe failed on 12 symbols. Two causes, both from the reset:
  - `banjo_enhancements.cpp` still listed the four `banjo_hand_*` keys whose definitions left with the example game's hand natives. Removed the declarations and rows, and the matching `banjo_hand_natives_off.toml` entry in `tools/make_enhancement_configs.py`.
  - With BANJO_RENUT_RENDERER=OFF, `display_sync.cpp` and `perf/frame_stats.cpp` are not compiled, but `burnout_keys.cpp` and `profiler.cpp` call them. The base only ever builds with the renderer in. Decision: build with BANJO_RENUT_RENDERER=ON (the supported shape, and what the port needs anyway), keep BURNOUT_RENUT_HOOKS=OFF (no guest function overridden), and boot the diagnostic with `banjo_renderer = "emulated"` (the SDK's GPU). `tools/build_pc.bat` now defaults RENUT=ON.
- Build 3 (`out/pc-build-3.log`): Renut's XenosRecomp built and RAN (no Device Guard block on it), but 126 of 128 shaders failed "SPIR-V CodeGen not available". Correction to the earlier note: the Windows SDK's DXC (1.8.2502) has NO SPIR-V code generation, neither dxcompiler.dll nor dxc.exe. Checked every dxcompiler.dll on this PC through the API: only RenderDoc 1.46's `plugins/d3d12/dxcompiler.dll` (1.8.2407.7, validly signed) emits SPIR-V.
  - `tools/setup_local_dxc.ps1` now takes dxcompiler.dll from RenderDoc (dxc.exe, dxil.dll and the import library still from the SDK). Ignored local binaries; no download.
  - dxc.exe rejects `-spirv` in its own option parser, so the host shaders' SPIR-V headers go through the library's API: new `tools/dxc_spirv_api.py`, selected by the new cache variable RENUT_DXC_SPIRV_DLL in `app/src/renut_engine/gpu/gpu.cmake` (empty: dxc.exe as before). All 33 vertex/pixel host shaders compiled through it in a dry run.
  - One translated vertex shader fails in HLSL itself ("use of undeclared identifier 'oPosition1'", and two DXIL failures): a real translator gap for this game's shaders, to investigate.
- Code Integrity today: usermode enforcement status 0 and Smart App Control off in the read-only status query; no 3077 events in the last four days of the log. Freshly built XenosRecomp.exe executed. Whether renut.exe or the generator is still denied is decided by a normal run only; nothing was changed or bypassed.
- Build 5: with RenderDoc's DXC library and POSITION1 appended to XenosRecomp's interpolator list (`shader_recompiler.cpp`, last so earlier locations keep their place), all 128 dumped shaders translate to DXIL and SPIR-V (no `reason=` lines). Builds 5 and 6 each lost one object to a clang 23.1.1 crash (0xC0000005 inside the compiler, a different file each time: `me_native_system.cpp`, then `d3d/hooks/state.cpp`); the same files compiled on the next attempt. Not a source fault: rebuild with `-- -k 0` and retry. Build 7 linked `app/out/pc/renut.exe` (47.8 MB).
- FIRST PC BOOT (`out/pc_runs/boot1..4`). renut.exe was not blocked by the OS. `--banjo_renderer=emulated` alone leaves the GPU plugin unloaded ("no GPU emulation loaded"): the diagnostic needs `--gpu_plugin=xenos` as well.
  - boot2/boot3: the XEX loads, the function table initialises, the instruction self-check passes (44,534 of 44,534), the game creates its device, compiles its first pipelines, reads `data\stagehed.bin` and opens `ovid\EA_E_N.xmv`, then the process died 9 s in, exception 0xC000008F (float inexact) at the same address both times. The crash dump (lldb) put it in `sub_82577B48` (an `fdivs` after an `frsp`) under `sub_82565AE0`, called by `rex::audio::AudioSystem::WorkerThreadMain` through `FunctionDispatcher::Execute`.
  - Cause, in the SDK: `XHostThread::Execute` never seeded the thread context's `fpscr` (`XThread::Execute` calls `InitHost()`), so `csr` was 0 and the callback's first flush-mode switch wrote an MXCSR with every exception unmasked. A zero FPCR is harmless on AArch64, which is why no Switch build shows it. Fixed in `sdk/src/system/xthread.cpp` (the same `InitHost()` seed). Universal: handoff candidate.
  - boot4 (150 s, after the fix): stable to the end. The EA and Criterion intro videos and the attract video play inside the game's own frame composite at a steady 60 presents a second, audio submitting without missing frames, 400-530 file reads per 15 s with none failed. Seven app captures and seven window shots kept in `out/pc_runs/boot4`. This is the emulated GPU, not Renut: it proves code generation, kernel, file system, video and audio paths, nothing about the requested renderer or performance.
- New `tools/run_pc_shots.ps1`: `run_pc.ps1` plus shots of the game's own window only. (`tools/screenshot.ps1` falls back to the whole screen when the window is gone; boot3's five full-screen shots were deleted at once.)
- Scripted input (`--input_script`): menu1 (300 s) reached the Save/Load prompt "Burnout Revenge needs a player file" with the 3D background behind it; menu2's scripted Down landed elsewhere and chose Load ("There are no player files to load"). Player-file creation is NOT verified; the owner is testing by hand (while a script is set the game listens only to the scripted pad). menu1's 32-byte save content moved to `out/pc_user_menu1_stale_content`.
- Static Direct3D census (notes: "Direct3D census" and "Render-state pairing"): state tables at 0x82699330 (97) and 0x826997C0 (20), every render state paired, register packets = Katamari + 0x440, state shadows + 104, 22 entry points named in `tools/renut_hook_map_burnout.txt`. The stream table and the dirty-tag collection have another SHAPE than N&B's: Renut needs code changes there, not constants. New tools: `tools/burnout_d3d_census.py`, `tools/burnout_d3d_fingerprint.py`. Hooks remain off.
- Base handoffs refreshed: 10 patches (new: host-thread-fpscr-seed, dxc-spirv-through-api, manual-codegen-option, xenosrecomp-position1) and their README rows, in `../out/burnout-ultimate-handoff`. No absolute paths in them.
- Switch shader inputs: `out/deko3d_tools` filled from binaries already on this PC (RenderDoc's spirv-cross, devkitPro's stock uam 1.1.0; the patched uam of `tools/deko3d_build_tools.sh` cannot be built here: no MSYS2 clang64 and no SPIRV-Cross source). `tools/switch_shaders.ps1` (Python path corrected): 128 of 128 game shaders through SPIRV-Cross, the GLSL passes and uam (62 vertex, 66 pixel DKSH, largest 30 KB); package 198 KB, `app/out/renut_switch/shader_cache_switch.cpp` written. Compiles only: no picture verified.
- First Switch build started (`out/switch-build-1.log`): deko3d only (NVK off), Renut hooks off, so it can show at most a boot log in Ryujinx, not a picture.
- FIRST SWITCH NRO: `app/out/switch/renut.nro`, 41.5 MB (ELF 54.7 MB), deko3d only, hooks off, zero machine copies. All generated code compiled with devkitA64 GCC 16.1 at the first attempt. Build repairs, all for a PC without the Mesa/NVK SDK and without the switch-zstd portlib (no downloads): plume's NVK archive check only when the driver is linked; `zstd` named on the link lines only where the portlib exists (`sdk/cmake/rexglue_switch.cmake`, `app/thirdparty/plume/CMakeLists.txt`); the Switch folder configured with RenderDoc's glslangValidator and RENUT_DXC_SPIRV_DLL; `tools/deko3d_host_shader.py --dxc-dll` (the deko3d host shaders through the DXC API). A configure that fails leaves a CMakeCache.txt without build.ninja: delete the cache file and run `tools/build_switch.bat` again.
- FIRST RYUJINX RUN (`out/emu_runs/emu_boot2`, 120 s, the dedicated profile; emu_boot1 was VOID: another session ran `make` during it). `tools/run_ryujinx.ps1 -NoCopies -Build switch`: the new switch allows a build without guard forms only while the three copy lists are empty (nothing to guard); it throws once a copy is listed. Result: firmware 20.5.0 confirmed in the emulator's log; the deko3d device, swapchain (1280x720) and uam thread start; the game module loads; the AArch64 instruction self-check passes (45,134 of 45,134); the guest's video init runs (its Vd calls ignored: no renderer bound), audio output starts (audout 48 kHz, the game's render-driver callback registered), `D:\Data\Loading.txd` opens, the controller is seen. The emulator ran to the end of the 120 s without a guest crash. The port's own log stops 11 s in (buffered writer, process stopped by force): later runs set `log_file_writer = false`. No picture is expected or claimed: Renut's hooks are not registered.
- FIRST PC GAMEPLAY (`out/pc_runs/race1`, 330 s, emulated GPU, scripted pad: Start / A through the menus, then RT held from 205 s). With the player file the owner created by hand at 03:48 (a 21 KB "Player Files" save: saving works), the script loads it, enters the first Traffic Attack event and drives: HUD, timer, score, traffic, speed up to 93 mph in the captures, no crash to the end of the run. The app's own PNG capture works on this path (27 captures of the game image only): use `tools/run_pc.ps1 -Visible` and those from now on; the window shots of `run_pc_shots.ps1` can include whatever window lies over the game (one did; deleted, with the other runs' shots).
  Log notes from the run: `XMPPlayTitlePlaylist: System playback is enabled!` and five `Playlist ... not found` errors (the game's custom-soundtrack calls; music behaviour unverified, audio was muted for the run).
- `cg13_race1` (420 s, same route into the Traffic Attack event, RT held 200 s): clean to the end; the game's autosave wrote "Player Files" again (33,324 bytes in two files). But NO census line: `CodegenChecksReport` (the "[verify]" and "[census]" lines) is called only from the two renderers' 10 s reports, and with `banjo_renderer = "emulated"` neither runs. Fixed in `app/src/cpu/banjo_codegen_checks.cpp`: on the emulated path a small thread makes the same report every 10 s (PC only). Universal for any port that uses the emulated reference: handoff candidate.
- Entry points named: 45 (`tools/renut_hook_map_burnout.txt`), with each function's argument registers estimated by new `tools/burnout_d3d_args.py` (`out/d3d_census/args.txt`). New facts: the game uses PREDICATED TILING (BeginTiling `sub_823836C0` and EndTiling `sub_82383AF8` once each, SetPredication `sub_82383588` five callers), both in XDK 5632's full argument form as Katamari's notes describe; Resolve is `sub_82387920` (13 outside callers), Clear `sub_82381838`; InitializeApiState `sub_8238CF38` puts the state call tables at +0x60 / +0x1E4 / +0x234 / +0x3B8; texture format words are at +16 of the texture header.
- `cg13_race2` (420 s, census and PC profiler on, emulated GPU, the same route): clean. SELF-CHECKS over the run, all 0 differences: 2.27 billion flush-mode checks proven redundant, 254 million loads folded to read-only constants, 20.2 million critical-section owners, 27.9 million stack forwards.
- CG-13 CENSUS (the Switch build's one flush mode): 41 windows of 10 s, about 265,000 flush-mode switches a second in game code (each an `msr fpcr` the Switch build leaves out) and 132,600 FPU-mode regions a second. **23 of 41 windows met denormals** (at most 520 regions and 109 any-mode cold paths a second), in the videos and in the race. Sites outside the start-up self-check, by share of the listed switches: `sub_82357D08` 29.1 %, `sub_82576C10` 25.0 % (audio range), `sub_8234E778` 4.0 %, `sub_82564F60` / `sub_82573C50` 4.0 % each (audio, a stored single), `sub_82234200` 2.1 %, `sub_8232DE98` 1.7 %, `sub_824C77F8`, `sub_82160750`, `sub_82232D80`, `sub_82574DE0`, `sub_8216FF58`, `sub_8256D640`. NOT YET JUDGED: what each computes (a value decaying to zero is harmless; a divisor, a normalisation or a guard against zero is not) has not been read. Until then the Switch default (BLUR_FPCR_ONE_MODE ON) is unqualified for this game: an owner decision once the sites are read. `tools/census_sites.py` now also looks for this PC's llvm-symbolizer.
- PC PROFILE of the same run (`out/pc_runs/cg13_race2/pc_profile.log`, 621,454 busy samples): the main thread spends 56 % in the game's own Direct3D waits (`sub_8238CD28` 35.9 %, `sub_82382798` 20.1 %: an artefact of the emulated GPU; Renut replaces them). Next: the audio mixer (`sub_8256D640` 2.1 %, `sub_8256B018` 1.5 %), `sub_82167020`, memcpy `sub_8259D3A0`. Game CPU load looks light on the PC; nothing here is a console measurement.
- FIRST MACHINE COPIES: `app/src/cpu/hot/localized_bulk.txt` = every game function with 50 or more PC samples outside the Direct3D library: 242 listed, **241 copies made** in 12 shards by `tools/localize_native.py --list --bulk` (one refused: `sub_825674D0`, an MMIO load). Not enabled anywhere until the guard run below passes.
- Owner's request: `tools/stage_switch_latest.ps1` lays the newest Switch NRO out for the SD card under ignored `out/switch_latest/switch/burnout-nx` (NRO, renut.toml, a `game_root` junction to the extracted game, BUILD_INFO.txt with what the build can do) and writes the shortcut "Burnout NX - latest Switch build (copy to SD).lnk" in the work folder. Run it after every Switch build.
- `verify1` (420 s) is NOT a guard result: it ran with `banjo_hot_count=true`, which puts every copy in its counting form (no guard), and on the emulated path nobody called `banjo::hot::Report()`, so the log had no "[hot]" line at all. (Its 84 "DIFFERENCE" hits were a case-insensitive match of "0 differences".) The report thread of `banjo_codegen_checks.cpp` now calls `banjo::hot::Report()` too. `verify2` is the guard run: `--banjo_cpu_verify=true --banjo_hot_guard_calls=4000 --banjo_hot_guard_period=1`, no counting form.
- GUARD RUNS of the 241 copies (emulated GPU, PC). `verify2` (420 s) and `verify3` (900 s), both with `banjo_cpu_verify` (every call runs both forms): verify mode slows loading so much that the scripted route stays in the menus (car select at 390 s; the World Tour and event menus at 585-765 s). Result of verify3: 28 of 241 copies reached (video, audio, CRT, menu code), **53.8 million calls compared, 0 differences**, 707 "differed once and not when repeated", 34.2 million not comparable (stopped at an outside call, same stores before the stop). The 213 race-time copies are NOT covered by those two runs. `verify4`: the sampled guard at normal speed (`--banjo_hot_guard_calls=4000 --banjo_hot_guard_period=16`, no `banjo_cpu_verify`) so the route reaches the race.
- Handoffs: 12 patches now (added `emulated-path-reports`, `switch-build-without-nvk-sdk`; `dxc-spirv-through-api` also carries `tools/deko3d_host_shader.py --dxc-dll`).
- Why only 28 copies were ever reached (verify2-5; verify5 did race: boost, near misses, 95 mph, 0 differences in 1.7 million compared calls): the copies were made with `localize_native.py` ALONE. `tools/direct_calls.py` had turned every call of a then-unhooked function into a direct call of its original (`__imp__sub_X`) at the last full pass, when the copy lists were empty, so 213 of the 241 hooks were bypassed (the 28 reached are called through pointers or from the kernel). RULE: after any change of the copy lists run the FULL `tools/post_codegen.py`, never the copy step alone. Done (`out/post-codegen-copies1.log`, 16 minutes: 342 of 439 generated files changed; the copies now also use the register-liveness data: 1,241 register stores left out of 359 calls). The save is snapshotted to `out/pc_user_snapshot_A` (the route through the menus changes as events are completed).
- `verify6` (490 s, sampled guard: first 4,000 calls of each thread, then 1 in 16; save restored from the snapshot; the route races): **216 of 241 copies reached, 12.05 million calls compared, 0 differences** (26 registers differing only in a NaN's sign, 35 "differed once and not when repeated"); 11.56 million not comparable, of which 5 with other stores before the stop. Two warnings name them: `sub_82577B48` (the audio callback's worker, on the audio thread), one byte, copy 1 against original 0. Unexplained (a write of another thread between the two forms is likely, not shown). Decision: that copy is marked `off` in the list (the generated function runs); it can still be a closure member of its callers' copies, which stays an open point. Generated-code self-checks in the same run: 374.5 million folded loads, 0 differences. 25 copies were not reached by this route: unverified, to be covered by other events or kept out before a release.
- `poison1`: the same route with `banjo_hot_poison_dead=true` (dead-after-return registers of every copy get garbage), running; the full post-codegen pass for the changed list runs beside it (`out/post-codegen-copies2.log`).
- `poison1` (490 s, the same route, `banjo_hot_poison_dead=true` with the sampled guard): the race runs to its Results screen, no crash, **216 of 241 copies reached, 12.37 million calls compared, 0 differences**. `sub_82577B48` again gave two store warnings, the second a byte that is 0xD5 in one form and 0xD6 in the other: a counter another thread advanced between the two runs of the call, so a guard artefact of shared audio state, not a wrong copy. It stays `off` all the same (decided before this evidence; revisit with the copy's text).
- List re-made with `sub_82577B48` off (`out/post-codegen-copies2.log`: 429 of 439 files unchanged), PC rebuilt. `verify7` (490 s, sampled guard, the race): **216 reached, 215 on, 14.45 million calls compared, 0 differences**, and no stopped call with other stores (0, against 5 before): the warnings were that one copy's.
- SWITCH NRO WITH THE COPIES: `app/out/switch/renut.nro`, 43.0 MB (07:07), copies in place (the everyday folder's default). Staged behind the shortcut with its status. NOT yet run in Ryujinx: `run_ryujinx.ps1 -NoCopies` rightly refuses now that the list names copies, so the guard folder is being built (`tools/build_switch_guard.bat`, `out/switch-guard-build-1.log`; CMAKE_EXTRA carries the glslangValidator and RENUT_DXC_SPIRV_DLL paths for the new folder). Next: `tools/run_ryujinx.ps1 -Build switch-guard -Toml <guard toml>` and read the "[hot]" line.
- SWITCH GUARD BUILD (`app/out/switch-guard/renut.nro`, 47.8 MB, 07:57) in Ryujinx, `out/emu_runs/emu_guard1` (180 s, `out/emu_guard1.toml`: sampled guard 4000 / 16): no emulator error, **23 of 241 copies reached on ARM, 10,911 calls compared, 0 differences**, none differing once. The count barely moves after the first seconds: without a renderer and without input the game sits at its start-up stage, so the race-time copies cannot be reached in the emulator until Renut draws. The ARM check of the other copies waits for that.

## 2026-11-22 afternoon: binding Renut's hooks

- Recheck at 12:43: nothing of this port running, 103.5 GiB free on G:, 39.8 GiB free commit.
- What Renut is, read in its device hooks: its `Direct3D_CreateDevice` hook ALLOCATES the device itself (N&B's / Katamari's layout, in guest memory of its own) and every Direct3D function is its own. So this XDK's private layout matters only where the GAME's code reads the device or a resource without a hooked function: the state call tables (inline SetRenderState and friends), and whatever stays unhooked. Every function the game calls must therefore be hooked or shown harmless.
- `tools/renut_hook_remap_burnout.py` (new): binds / unbinds the hook lines of `d3d/hooks/*.cpp` from `tools/renut_hook_map_burnout.txt` (C and L lines) and from the game's own state tables in the image (N&B index -> Burnout index). **275 of 356 hooks bound**; report `out/d3d_census/remap_report.txt`. The 81 unbound: internals only N&B's own Direct3D code calls (KickOff, the ring, fences, XenonGpu_Initialize: unreachable once every entry point is hooked), N&B functions this XDK lacks (command buffers, exports, tessellated draws, array / line textures, HiZ and line-width states), and the helpers named "not hooked" in the map.
- Entry points found on the way (all in the map): SetBlendState `sub_8237DB88` (29 callers; the game sets blending with the packed register value), QueryBufferSpace `sub_82382A00` (9), BeginShaderConstantF4 `sub_82379F58` (4; first guessed as BeginVertices), SetVertexShaderConstantB / PixelB / VertexI / PixelI `sub_8237A318 / A370 / A3C8 / A418`, GetSurfaceLevel / GetCubeMapSurface / GetVolumeLevel `sub_8237FC48 / FD08 / FDC8`, the vertex / index buffer creators `sub_823844D0 / 82384600` with their locks and unlocks, the texture and surface lock / unlock / desc thunks and their bodies, GetTextureDimensions `sub_8237E310`, GetDevice `sub_82384468`, GetDeviceCaps, GetDisplayMode, SynchronizeToPresentationInterval, SetFVF `sub_8237ADA8` (no Renut hook; 1 caller), the typed releases.
- This XDK's resource header is NOT N&B's: the reference count is the low byte of Common (shaders and declarations keep one at +4), the type is Common bits 16-18, the lock count is in Common's 0x1000 steps, a surface's parent is at +44, texture format words start at +16. Renut's records keep N&B's layout (it makes them); what matters is that no unhooked code reads them.
- New hooks, for functions that are real functions here and inline or absent in N&B's XDK (`hooks/state.cpp`, `hooks/resource.cpp`): SetVertexShaderConstantF / SetPixelShaderConstantF (copy to m_Constants, N&B's tags in m_Pending[0] / [1]: the game's own code tags this XDK's words +16 / +24), BeginShaderConstantF4 (both returned pointers are the device's cached registers, groups tagged), SetBlendState (BlendControl0-3 and the blend tags), QueryBufferSpace (nothing used, 4 MB left), render state 57 (set: nothing, get: 0), D3DTexture_UnlockRect and D3DIndexBuffer_Unlock (they read a header field of this XDK's layout before branching to the hooked body), the three typed releases.
- State call tables: `off::SetRenderStateCall` and friends moved to +0x60 / +0x1E4 / +0x234 / +0x3B8; `InitializeStateTables` fills them from the game's table in the game's order and calls Renut's handler of the matching N&B number; N&B's states 96-100 get ASSUMED defaults (HiZ automatic, line width 1.0).
- Guest data the base still carried at KATAMARI'S addresses (not neutralised at the bootstrap; each would have read another game's address): XDK build qword -> `0x826998B8` (holds 2.0.2417.0), VdGlobalDevice import slot -> `0x820007A0` (kernel 0xFFCAE000), D3DCAPS9 -> `0x82048470`, format table -> `0x820482D0` (two places), the full-viewport constant (none in this image: a guest block of our own), XPhysicalAlloc's no-large-pages flag (not located: never read), the HiZ owner word (kept on the host). Guest imports: GetCurrentThreadId `sub_825AF9E8`, the game's free `sub_821FE818`.
- Compile test with `-DBURNOUT_RENUT_HOOKS=ON`: builds and links (`out/pc-build-33.log`). Full post-codegen pass for the new hook set, then the first Renut run on the PC.
- FIRST RENUT RUNS ON THE PC (`out/pc_runs/renut1..6`; D3D12 back end on the RTX 3070 by default). The device is created by Renut's hook, the render thread starts, the first colour target and resolve destination are made.
  - renut1 / renut2: every resource allocation failed ("BaseHeap::Alloc failed to find contiguous range" for 128 KB in the 4 KB physical range), then a call through address 0. Two causes: Renut asked the KERNEL for resource memory as N&B's XPhysicalAlloc path does, but this game's Direct3D allocates through the game's own XMemAlloc `sub_821F8968` (fixed: `AllocPhysical` / `FreePhysical` call it and `sub_821FE818`, with the attributes remembered per address); and Renut's 64 MiB record heap left the game's own allocations no room (fixed: 16 MiB first, `guest_records.cpp`).
  - renut3: 60 s without a crash, audio running, 110 copies reached, the first 1280x720 8-bit texture made (the movie's luma plane); but no frame presented. `tools/pc_thread_stacks.py` on a running process: the main thread sits in the movie player (`sub_8248E398` <- `sub_8248C890` <- `sub_823579A0`), every guest thread idle. The player draws its quad and calls D3DDevice_InsertCallback `sub_82383108` (site 0x82482A24, callback 0x82480F58), which was not yet bound, so the callback it waits for never ran.
- Second batch bound: InsertCallback; queries replaced whole with stubs (`sub_82384AF0` create, `82384BE0` release, `82384D28` issue, `82384ED0` get data: NOT EXACT, an occlusion query always answers "many pixels"); GetScissorRect `sub_8237D4F8`. 276 hooks bound by the tool plus 19 lines of this port's own. Full post-codegen pass and rebuild, then `renut7`.
- `renut7` (second batch bound, full post-codegen pass `out/post-codegen-hooks2.log`, build 44): the run ended 13 s in because its window was closed ("Window closing, shutting down"), not by a fault. Up to then: device, render thread, first video texture as before, self-checks 0 differences; whether the movie now presents is NOT yet known.
- PAUSED at the owner's word (2026-11-22 13:43). State to resume from: PC build `app/out/pc` has BURNOUT_RENUT_HOOKS=ON with 276 tool-bound hooks and this port's extra hook lines; the generated tree is post-processed for that hook set. The staged Switch NRO behind the shortcut is still the earlier one (copies, no Renut hooks). Next step: `tools/run_pc.ps1 -Seconds 90 -Name renut8 -Every 15 -Visible` (Renut is the default renderer; add `--banjo_renderer=emulated --gpu_plugin=xenos` for the reference), read the log and captures, and if the movie still does not present take `tools/pc_thread_stacks.py --name renut.exe` again. `tools/renut_hook_remap_burnout.py --unbind` plus `-DBURNOUT_RENUT_HOOKS=OFF` returns to the diagnostic-only build (then a full post-codegen pass).

## 2026-11-24: Renut plays the game on the PC (intro movie, menus, a race)

Resumed 01:09 after the pause. Runs `out/pc_runs/renut11` to `renut40`, builds `out/pc-build-52` to `84`.

- **An accident of mine, repaired.** While patching `hooks/resource.cpp` with PowerShell, `$T` (a text to insert) and `$t` (the file's content) were one variable (PowerShell names are case-insensitive) and `Set-Content` wrote a single line over the whole file. There are no commits, so no git copy. Rebuilt from `out/reference_katamari_hooks/resource.cpp` (the bootstrap's untouched copy) with the bootstrap's own renaming (`out/unbound-renderer-symbols.json`), then every edit of this session re-applied word for word from the session's transcript; the binder reported the same 276 hooks. A copy of that rebuild: `out/resource_cpp_rebuilt_2026-11-24.cpp`. Not provable: that no session before this one had hand-edited the file in a way this session never saw (the one such edit known, the `GameXMemFree` import, is covered). Since then files are edited with the editor tool or a Python script that checks every replacement before it writes.
- **RenderDoc on Renut**: `VK_LAYER_PATH` = the RenderDoc folder and `VK_INSTANCE_LAYERS=VK_LAYER_RENDERDOC_Capture` for the run only, `--renut_gpu_backend=vulkan --banjo_renderdoc_game_s=N`; the Swap hook calls `banjo::renderdoc::GameFrame()` (the key did nothing before). Read with `tools/rdc_run.ps1` (`RENDERDOC_DIR` set). Each cause below was seen there, or in a crash stack, before code changed.
- **Black picture 1: game-built headers.** Every movie draw sampled a 1x1 placeholder. The game builds texture, vertex buffer and index buffer headers itself (its statically linked XGraphics, its loader) in XDK 2.0.2417's layout; Renut's records and readers have N&B's. Each such header gets a SHADOW header of N&B's layout in Renut's memory (`hooks/resource.cpp`: `BurnoutTextureHeader` and kin), used at SetTexture / SetStreamSource / SetIndices, at the top of the lock, unlock, level, dimension hooks, and for a resolve's destination. A shadow is never destroyed, is one size for every kind (the game reuses an address for another kind), and its reference count is set once.
- **Black picture 2: the movie's two frame textures had address 0.** The game's XGOffsetResourceAddress (`sub_823991C0`) asks D3DResource_GetType where a header keeps its address; Renut's answer read N&B's layout and called a texture a vertex buffer. The GetType hook now gives a game-built header to the game's own function.
- **Black frames, about half of them: shader constants.** The full-screen quad sampled a filled texture and wrote black. This XDK's inline SetVertexShaderConstantF / SetPixelShaderConstantF (compiled into the game) set their dirty groups in device words +16 / +24, which are m_Pending[2] / [3] in N&B's layout; Renut's draw capture took constant groups from words 0 / 1 only, so the constants reached the GPU only with a frame's first whole device copy. Now (`d3d/d3d.h` `kBurnoutInlineConstantTags`): the native layer leaves words 2-4 alone (only a recording device's NewOp reads them, and this XDK has no command buffers) and a draw's capture takes word 2 as vertex groups and word 3 as pixel groups too. Measured with one capture a second for a minute: 60 of 60 with a picture (before: about half black).
- **Crash at the race's loading.** Windows names one address (`o1heapAllocate`, or a memcpy in the D3D12 run). New: `app/src/cpu/burnout_crash_stack.cpp` (Windows build only) writes the faulting thread's stack to `burnout_crash_stack.txt` next to the executable, for `llvm-symbolizer --obj=renut.exe --relative-address`. The record heap's free lists were damaged; the bad pointer held a small big-endian number, like a fence. A switch in `guest/guest_records.cpp` (`kBurnoutQuarantine`, off again) keeps freed records filled and watched: the writes were fence stamps into the intro movie's freed textures and buffers. Cause: **XDK 2.0.2417 keeps what is bound alive** (SetTexture, SetStreamSource, SetIndices, SetRenderTarget add 0x80000 to Common and destroy at the last unbind when the application's count is zero too); N&B's XDK does not, and the game releases resources that are still bound. Now a host-side count of binds per record (`BindSwap`), and the destroy waits for the last unbind. Two bugs of my own shadow code were found on the way and fixed (a shadow smaller than a later kind at the same address; a shadow's count rewritten to 1 at every bind, so an unbind destroyed it).
- **Result (run `renut38`, Vulkan backend, scripted input, save snapshot A): intro movie, menus, the Traffic Attack race with HUD, the results screen and back to the event menu; 300 s, no crash, no error line.** Captures in `out/pc_runs/renut38`.
- Also: CreateVertexDeclaration's hook ends its list at stream 255 too, the only test this XDK's own function makes.
- **Open**: (1) the D3D12 backend (the PC default) fails to build three pipelines at the race ("29 input elements") and then dies in plume's query pool; Vulkan builds them. Not looked into: use `--renut_gpu_backend=vulkan` on the PC for now. (2) No same-moment comparison with the SDK GPU yet (the menu text showed "RAFFIC ATTACK - FORWARDS" in one capture: an animation or a glyph, not checked). (3) Shadows are never freed: bounded by the distinct addresses the game uses, not measured over a long session. (4) SetPixelShader / SetVertexShader / SetVertexDeclaration of this XDK count references at +4 on bind as well; Renut's shader records are not checked for a release while bound. (5) The typed query stubs are still not exact.

## 2026-11-24, later: the Switch build with Renut, in Ryujinx and on a console

- **Switch guard build with Renut's hooks bound** (`app/out/switch-guard`, `-DBURNOUT_RENUT_HOOKS=ON`): 51.6 MB NRO, 02:57 (`out/switch-guard-build-2/3.log`; devkitA64 GCC crashed on three files with "internal compiler error: Segmentation fault", all three passed on a retry with 3 jobs). Staged behind the shortcut at once (`tools/stage_switch_latest.ps1 -Build app\out\switch-guard`), SHA-256 d857db62...8605e59. The everyday folder (`app/out/switch`) is NOT rebuilt yet: it still holds the build without hooks.
- **Ryujinx** (`out/emu_runs/emu_renut1` to `9`, scripted input, the test player file A copied into the emulator's own folder for this port): title screen, Save/Load, menus, a Traffic Attack race, pause menu. No error line. Machine copies on ARM: up to **215 of 241 reached, 0 differences** (3.6 million compared calls).
- Picture faults in Ryujinx: the intro and menu movies black; in the race the sky black and no haze; in most runs the whole 3D scene black behind the HUD (run 3 showed the scene for two minutes first: it varies).
- **New tool `tools/run_ryujinx_rdc_burnout.ps1`**: `run_ryujinx.ps1` (same checks, logs archived, toml restored) plus RenderDoc's layer in the emulator's environment and qrenderdoc taking captures at `-Times`. Captures `out/emu_runs/emu_rdc1`, `emu_rdc2` (the second not read yet: the session ended during the run).
- What `emu_rdc1` showed (frame 9551): the scene pass is right (dark, as before tone mapping, no sky); depth to R32F right; the first 320x180 pass (event 9494, shader out = 2 * texel * c50.x - c50.y) blown out, with c50 = (-1995, -167, 154, ...) = the scene's camera values, where the game writes (1.25, 0.47) inline just before (seen on the PC and on the Switch build with a probe: the guest's value is right on both). The final composite black.
- Tried in Ryujinx, none cured it: the depth shortcuts off (`emu_renut4`: black from the start), fast draws and pushed constants off (`5`), `banjo_renut_snapshot_deltas_verify` (`6`: 0 of 500,000 draws differ), no delta chain and no narrowed captures (`8`).
- One real defect found on the way and fixed: `FlushStatePackets` (every Clear and Resolve) cleared bits of m_Pending[2..4], which here are the game's inline constant tags (`d3d_native_state.cpp`; with `kBurnoutInlineConstantTags` it leaves them). It did not cure the black scene in Ryujinx (`emu_renut7`). It is in `app/out/switch-guard/renut.nro` of 04:1x (with a temporary probe line since removed from the source), NOT in the staged NRO.
- **FIRST CONSOLE RUN (owner's Switch at <console-ip> through its MCP server, run by another session; report relayed 10:38Z; artifacts `out/console_runs/hw1`)**: FW 20.1.0, Atmosphere 1.12.2, handheld, the staged guard NRO from sphaira in application mode. Boot, the intro movies WITH picture, title, Save/Load, a player file made and saved, main menu, World Tour, the location movie with picture, a full Traffic Attack race (1:17.50), replay, results, save, back to the menu. No crash, no hang, **the 3D scene never went black**. Faults: the sky black in the race (as in Ryujinx); the menu backgrounds black; the player-name keyboard is a numeric keypad; `rex_profile.log`'s per-frame renderer counters all 0. Guard build, so no speed conclusion: movies and menus 60 fps, the race 22-33 fps.
- So: the black movies and the black scene are Ryujinx's (or timing there), not the console's; **the black sky is real on the console** and is the next picture bug. The stale c50 seen in `emu_rdc1` may be the cause of both the emulator's black scene and, in a milder form, nothing on the console: not settled.
- The owner's console is <console-ip> (MCP server, port 4150), not the handoff's <earlier-console-ip>. This session could not reach it (the permission rules blocked the direct call); a new session has the `switch` tools.
- Open, in order: (1) the black sky: RenderDoc on PC Renut against the SDK GPU at the same moment first (is it there on the PC? run `renut38`'s captures show a bright hazy sky), then the console; (2) menu backgrounds black on the console: what the SDK GPU shows there; (3) the everyday Switch build with hooks, then restage; (4) the console logs `renut_001.log`, `deko3d.log` once the game is closed; (5) the numeric keypad; (6) the D3D12 backend on the PC.

## 2026-11-24/25: workspace, publication prep, builds, keyboard, emu_rdc2

- **Baseline (verified 2026-11-24 05:00 local).** Still no commits; every file untracked. `hooks/resource.cpp` is the reconstruction; not overwritten. Local snapshot of the whole source tree with the generated tree and the handoff patches, with a SHA-256 manifest of 24,110 files, in the workspace's `backups\` (outside the repository). Full workspace inventory (133,867 files, links recorded, not followed) beside it. 101 GiB free on G:, 30 GiB free commit.
- **Guard build from current source:** `app/out/switch-guard/renut.nro` 05:13, SHA-256 `1B6C5111...6850471F`; staged and the staged copy's hash checked equal. The NRO that ran on the console (`D857DB62...`) is archived as `out/builds_archive/guard_2026-11-24_0257_D857DB620E8B.nro`.
- **Everyday Switch build repaired:** folder `app/out/switch` reconfigured with `BURNOUT_RENUT_HOOKS=ON` and `REXGLUE_AUTO_CODEGEN=OFF`, rebuilt (187 steps, no compiler crash): `renut.nro` 46.7 MB, 05:29, SHA-256 `1D3C9802...88FEC910`. Not run anywhere yet.
- **Name-entry keyboard (console fault, cause found).** The game asks with flags `0x30000064` for "Enter Player File Name", 8 characters (`emu_renut3`'s log). Bit 0x20 is the numeric set, and `sdk/src/kernel/xam/xam_ui_switch.cpp` chose the number pad whenever a digit set was asked, although 0x04 (gamertag) and 0x40 (alphabet) ask for letters too. Now the number pad only when no letter set is asked. Guard NRO rebuilt with it 06:08, SHA-256 `F5E893CE...4386EC`, staged. **Not yet seen on a console.**
- **Scripts:** `tools/pc_env.bat` reads an optional ignored `tools/local_env.bat` (example committed), defaults the rest, finds RenderDoc beside the repository or in the workspace's `tools\`, and builds `BURNOUT_CMAKE_NEW_FOLDER` (`BURNOUT_RENUT_HOOKS=ON` plus RenderDoc's glslangValidator and DXC library) that `build_pc.bat` and `build_switch.bat` pass to a NEW folder. devkitPro's installer sets `DEVKITPRO=/opt/devkitpro`; `pc_env.bat` replaces an MSYS-style value with `C:/devkitPro`. `run_ryujinx*.ps1` take `RYUJINX_EXE` or find the emulator in the workspace's `tools\`. `rdc_run.ps1` and `setup_local_dxc.ps1` no longer name another PC's folders. The guard rebuild of 06:08 went through the edited scripts.
- **Workspace reorganised** (local `docs\FILE-ORGANIZATION-PLAN.md`, `docs\PATH-MIGRATION-MAP.md`, journal `docs\MOVE-JOURNAL.tsv`): inputs, reference trees, archives and documents moved into `inputs\`, `reference\`, `archives\`, `docs\`; the emulator build into `tools\`. `burnout-nx\`, `game\`, `out\`, `.mcp.json` and the shortcut stay. RenderDoc stays at the root for now: its `adb.exe` runs from that folder (not this session's process). The three build caches were re-pointed at RenderDoc's real path and reconfigured.
- **Publication prepared, not pushed.** Onboarding pages (`README.md` head, `AGENTS.md`, `BUILDING.md`, `CONTRIBUTING.md`, `docs/blueprint.md` sanitized from the local blueprint, `docs/local-inputs.md`, `docs/testing.md`, `docs/known-issues.md`, `docs/provenance.md`, `docs/publication-audit.md`), `.gitignore` extended, 23,391 files staged by reviewed group and audited (no secrets; no generated code, shaders, captures or binaries of the game; three small inherited binaries). Waiting on two owner steps: GitHub sign-in on this PC (no `gh`, no stored GitHub credential) and the commit identity (noreply address).
- **emu_rdc2 read** (`out/rdc/emu_rdc2`, frame 9080, the PAUSE menu over a race in Ryujinx). The scene pass is right except the sky, which is black (on PC Vulkan the same pass has a grey sky). The first 320x180 down-sample (event 5533) is wrong in a NEW way: its pixel constant c50 is (0.586, 0.086, 0.690, 0.184), which `emu_rdc1` shows as the c50 of the LATER composite draw (9554 there), and its three vertices come out at NDC y 0.5..1 only, so the down-sample fills the top quarter of the target. The vertex buffer is right (a rect list: 0,0 / 320,0 / 0,180 with texel-offset UVs); the vertex shader's output is not, so the vertex constants are wrong too. The composite behind the pause menu is black. **So on the deko3d path both stages of that draw read float constants that belong to another draw of the frame**, a different one in each capture: not one stale value but a draw reading constants out of order. PC Vulkan with the same source is right. Next: run Ryujinx with `banjo_deko3d_push_constants_verify` and `banjo_renut_snapshot_deltas_verify` together on this draw, then log the guest's c50 and the uploaded c50 for the down-sample on the console (the console did not show the black scene, so check there before changing anything).
- **emu_verify10** (2026-11-25, Ryujinx, guard NRO `F5E893CE...`, 420 s, `out/emu_verify10.toml` = emu_renut8 plus `banjo_deko3d_push_constants_verify`, `banjo_renut_snapshot_deltas_verify`, `banjo_renut_fast_draw_verify`). Route: save/load, World Tour, car select, a Traffic Attack race to TIME UP, pause, replay, results; no crash. The 3D scene was black for the whole run (emulator-only fault, as before). Results: **pushed-constant verify 0 draws wrong** over 139,600 draws a window (the GPU's constant buffers hold exactly what each draw's device copy says); every draw is an immediate whole device copy (deltas off), one device, one drawing thread; machine copies 215 of 241 reached, 0 differences; stack-forward self-check 0 differences. **Conclusion:** the upload side is cleared. The wrong c50 (and the wrong vertex constants of the same draw in `emu_rdc2`) are already in the device copy captured for that draw, or the copy is paired with the wrong draw. Next: a probe at capture time (`backend/queued.cpp`) that logs, for the first 320x180 down-sample's pixel shader, c50 and the vertex constants in the captured copy and in the live guest device, plus the draw's sequence number, then the same values where the render thread consumes them.
- **Black sky fixed in source (2026-11-25).** Cause and fix in the notes ("Index buffers made through CreateIndexBuffer"). Guard NRO rebuilt 04:04 CST, SHA-256 `4A2E05BB...6656B2FE`, staged (hash of the staged copy checked equal). `emu_sky11` (Ryujinx, 420 s): the route to the results screen, no error line, 215 of 241 copies reached, 0 differences; the 3D scene black throughout as before (emulator-only), so the sky cannot be judged there. PC Vulkan rebuilt (build 86); `sky2` (330 s, test save A restored, scripted race): route complete, no error line. RenderDoc `out/rdc/sky3/race.rdc` (PC, the race): each sky pixel is now written once by the dome draw at depth ~0.00009 (before: 16 to 50 overlapping fragments from the garbled dome); the scene pass shows a smooth sky with no streaks. Console check outstanding.
- Test save: `out/pc_user_snapshot_A` holds the title folder only; restore it under the profile folder: `out/pc_user/B13EBABEBABEBABE/454107DC`. Run `sky1` restored it at the wrong level and showed "no player files" (void).
- `tools/rdc_history.py` takes `RDC_TARGET` (the busiest target is the 128x128 reflection in Ryujinx captures); new `tools/rdc_vbs.py` lists a draw's vertex and index buffer bindings with sizes and its first indices.
- **Everyday Switch build** rebuilt with today's fixes (index buffers, keyboard): `app/out/switch/renut.nro` 04:48 CST, SHA-256 `B439C110...E92305C5`. Not run.
- **Emulator's black 3D scene, narrowed (emulator-only: the console shows the scene).** `emu_rdc3`/`emu_rdc4` (Ryujinx, `banjo_deko3d_push_constants = false`, RenderDoc in the race; `emu_rdc4/capture_03_frame9400.rdc`, the pause menu over the race). Every pass up to the colour grade is right: scene, depth, the four 320x180 bloom passes (with ring uploads the down-sample is the whole frame, not the top quarter seen with pushed constants in `emu_rdc2`). The black comes from the first draw of the final pass (event 3836, a full-screen triangle into target 2577): its pixel shader writes (0,0,0,0) everywhere. That shader samples four textures (bindings 128 to 131: three 2D, one 2D array, the 32x32x32 colour LUT held as a 2D array by `sasrt_renut_deko3d_volume_as_array`). Ryujinx shows only three of them bound (the 320x180 bloom, one 1280x720 scene copy, the LUT, which it types as a cube array); the PC capture of the same draw binds four (two 1280x720 copies, one RGBO and one RGBA). With the LUT as a 3D image instead (`emu_lut12`, that key off) the picture stays black, so the LUT's type is not the cause. Next: which guest texture the missing 2D binding is (the fetch constant of that slot at this draw) and why the deko3d path or Ryujinx leaves it unbound.
- `emu_rdc3`'s capture and two of `emu_rdc4`'s caught a frame of three draws (Ryujinx presenting between Renut's submissions): take several captures (`-Times "a,b,c"`).
- **The emulator's black composite, one level further.** The final draw's pixel shader (as Ryujinx translates it, `out/rdc/emu_rdc4/comp_shader`) blurs the bloom texture, then reads the colour-grading LUT twice through a 2D-array sampler (two neighbouring slices) and blends them: the 3D LUT as Renut's stacked path draws it. Ryujinx types that 32-layer LUT image as a cube array (RenderDoc), not the 2D array plume makes (`plume_deko3d.cpp` gives a cube type only with the CUBE flag and a multiple of six layers; `StackedLayers` is 32). A 2D-array read of a cube-array image returns zero, which is the black frame. The PC binds the same LUT as a 2D array of 32 layers. With the LUT as a 3D image (`emu_lut12`) the shaders still read it as an array, so that test proves nothing. Conclusion so far: Ryujinx's texture cache presents the LUT with another type (possibly an older cube texture at the same memory); the console draws the grade. Left as emulator-only; a diagnostic that skips the grade would make the emulator useful for judging the 3D picture again.
- **Freed-record detector as a key.** `kBurnoutQuarantine` (`guest/guest_records.cpp`) is now the key `burnout_diag_record_quarantine` (off), so the check needs no rebuild. `quarantine1` (PC Vulkan, 360 s, test save A, scripted): intro, Save/Load, a Traffic Attack race to TIME UP with a crash, results, the autosave, car select, a second race's start; **no write into any freed renderer record** (no "[burnout diag]" line), no error line, 215 of 241 copies reached. So on this route nothing uses a shader, vertex declaration or other record after the game released it. That covers the open question about shader and declaration bind counts for this route only; other events and split screen are untried.
- **Coverage limits found while scripting** (`menumap1` to `menumap3`, captures every 3 s): with test save A, Sunshine Keys offers one event (Traffic Attack, "0/1 events completed"); the other event types need career progress the save does not have. Multiplayer lists Race, Road Rage, Traffic Attack, Crash Battle, Crash Party and Crash Tour, but asks "Player 2 please press START", and `input_script` drives user 0 only. Main menu order: World Tour, Xbox Live, Burnout Clips, Multiplayer, Driver Details; it appears about 39 s after start on this PC.
- **Emulator menu frame** (`emu_menu5`, Ryujinx, the fixed guard NRO, RenderDoc at the World Tour menu): the frame has no 3D pass and **no movie quad at all**: the background pixels are touched only by the menu's 2D draws, which leave them black. On PC the same menu draws the movie quad (six indices, `out/rdc/menu1`). The emulator log shows `ovid\BG1_N.xmv` being read through the run, so the player runs but its quad is not drawn on the Switch path in Ryujinx. The console's black menu background may be the same missing draw; the intro movies, which the console does show, go through the same quad, so what differs is still open (looping, the background movie's size, or the player's frame callback while the menus run).
- **PC D3D12 failure, narrowed** (`d3d12a`, `d3d12b`, PC, `--renut_gpu_backend=d3d12`, the scripted race): at the race three pipelines are refused with E_INVALIDARG (0x80070057). New diagnostic in `app/thirdparty/plume/plume_d3d12.cpp` (stderr, first eight failures): the refused layouts have 29 elements, two from the real stream (POSITION0 R32G32B32_FLOAT, COLOR0 B8G8R8A8_UNORM, slot 0, stride 16) and 27 inputs the vertex shader declares that the game's declaration lacks, all fed from Renut's zero stream (slot 16, stride 0, R32G32B32A32_FLOAT at offset 0). Every count and slot is within D3D12's limits, so the layout alone does not show the reason; the debug layer (an optional Windows feature, a system change not made here) would name it. The crash that follows is a null read in `plume::D3D12QueryPool::queryResults` under `WaitSlotLocked` (symbolised `burnout_crash_stack.txt`). Vulkan has no such failure. Leaving D3D12 as is (P2); Vulkan remains the PC backend to use.
- **Emulator movies, settled as emulator-only** (`emu_intro7`, RenderDoc during the intro, `ovid\EAHD_E_N.xmv` being read): the frames have 16 draws and no indexed draw, so the movie quad is never drawn in Ryujinx, for the intro movies as for the menu background. The console shows the intro movies through the same quad, so the emulator cannot be used to judge movies or the menu background.
- **Shadow-header growth measured** (`shadow1`, PC Vulkan, 900 s, `out/race_script_long.txt`: menus, two race loads and a long race; new log line `[burnout] shadow headers: N` at each power of two from 256): 2,048 within the first minute of loading, 4,096 by minute twelve, never 8,192 in fifteen minutes. At 64 bytes each that is 256 KiB of the 16 MiB record heap. Growth follows loads (new header addresses), so a long session of many events could reach some tens of thousands (a few MiB). Not urgent; freeing a shadow when the game frees or rebuilds its header would bound it. Also logged once in this run: an XMA packet FFmpeg refused ("XMA Frame sizing incorrent", XmaContext 1), with no audible check (runs are muted).
- **Console run by the owner (2026-11-25, handheld, guard NRO `4A2E05BB...`): sky and menu backgrounds still black.** The index-buffer fix is confirmed on the PC only. Six settings files changed nothing on the console (`test_settings/test1` to `test6`; list in `known-issues.md`, issue 1). Tests 7 to 10 are written and not run. The keyboard fix was not reported on.
- **Console logs** (`out/console_runs/hw2/renut_001` to `016.log`, read 2026-11-25): no failed compile, no refused draw; formats as in the emulator's log; one `[flash]` warning a run. Nothing in them explains the black sky.
- **Emulator composite, cause of the emulator's black scene found** (`out/rdc/emu_rdc4/comp_shader/shader_3836_ps.txt`, quoted from the capture): the composite's fragment shader, as Ryujinx translates it, declares no input at all and samples with undefined coordinates. Emulator-only (issue 5); do not use the emulator's final picture to judge the console.
- **Frame alpha ruled out** (`out/rdc/sky3/pick_alpha`, PC Vulkan capture): alpha is 0 over the whole final frame, sky and road alike.
- **Base updates merged on the branch `base-sync`** (commit `cf4767c9`, pushed; not merged into `main`): the base's 22 commits since this port started (ports 190 to 283), through `tools/ult_port_sync.py`. Not ported: `hooks/shader.cpp` (port 190) and `hooks/state.cpp` (port 264). libopus made optional (`REX_NO_LIBOPUS`). Tested: PC scripted race, 0 guard differences; `emu_merge1` (Ryujinx, guard NRO of the merged tree, 290 s): race reached, 197 copies reached, 0 differences. One PC run of the merged build showed black menu backgrounds at 30 s and at the event menu: unchecked, check before merging. **The build folders (`app/out/*`) now hold the merged tree.**
- `emu_drawlog14` (Ryujinx, merged guard NRO, `out/emu_drawlog14.toml`): the reference draw log for the console's test 10.
- `cards1` (PC Vulkan, merged tree, 300 s, test save A, `out/race_script.txt`, `--banjo_renut_store_cards_verify=true`): menus, race, results. **0 copies and 0 textures changed under clean store cards** over 29 report lines (about 1 GB a 10 s of copies proven), so no writer of guest memory skips the cards on this route: a stale vertex, index or texture copy is not the console's cause, as far as a PC run can say. The menus show their backgrounds in this run (the Save/Load and event menus), so the black menu backgrounds seen once on the merged PC build were not a regression. Only error lines: 104 `Playlist ... not found` (issue 11).
- Read from the console log while looking for the cause: the colour-grading LUT is a 2D 32x32 fetch constant with 32 slices and no stacked bit, read through tfetch3D (`banjo_renut_fetch3d_on_2d` binds it stacked: `first stacked (2D array) texture: 32x32x32`). The same lines are in the emulator's log. The composite is `LUT(0.25 * c50.x * sum of 8 blur taps + 1.5 * scene)`, and the slice comes from the channel the sky is strongest in, so a LUT whose upper slices were wrong on hardware would blacken sky and leave road: **a guess, not shown**. The frame pictures of test 10 decide it (white lane lines and headlights would be black too).
- **Fresh-clone check** (2026-11-25, a local clone of `main` into a scratch folder): the first try failed because the scratch folder's path was 111 characters and the longest tracked path is 160 (Windows' 260 limit); with `-c core.longpaths=true` the clone is complete and clean (23,396 files, 465 MB). No game input, generated code or build output is in it. Not done: a build from the clone (it needs the generated tree, which this PC's generator block prevents making again).
- **Sky lead: the vertex shader's texture read** (2026-11-25; static reading of `out/deko3d_shaders/glsl_opt` and the emulator's draw log `emu_drawlog14`, frame 7028; nothing run on a console). Three vertex shaders have a texture binding (`texb=0:64:448`, fetch slot 16), all three are the sky's, and the scene's sky pixel shader `D80CD43441CAE862` outputs only `c50 * COLOR0` from it. The first console run's picture (`hw1/shot_06.jpg`) has bright walls and lane lines with a black sky, which rules out the LUT guess above. Detail and the two console tests in `known-issues.md`, issue 1. The emulator's menu frames (`emu_drawlog14`, frames 428 to 5228) have 16 or 17 draws, all 2D quads of one shader pair, and no movie quad; the console's menu looks the same as that (`hw1/shot_02.jpg`), so the menu backgrounds may be a second fault of the Switch build rather than the sky's.
- **Console runs `hw3` (2026-11-25, owner's word in the thread: deploy each settings file with sys-botbase and test it).** Console at `<console-ip>:6000`, sys-botbase fork 2.6-files-kill, handheld, guard NRO `4A2E05BB...`. A scratch client wrote each file over `renut.toml` (the original was read first and written back at the end, checked equal), started the game from sphaira (A on HOME, D-pad right, A), sent PLUS and B alternately every 4 s, took a menu picture at about 50 s and race pictures at 105 s and 117 s, and closed the game with `killGame`. Thirteen runs: test 11, the original settings, tests 12 and 1 to 10. Results in `out/console_runs/hw3` (pictures, each run's `renut` log, the profile logs). Each log's `device ready` line shows its settings were read.
- **Sky: present in all thirteen runs, the default settings included; the owner confirmed it.** Issue 1 is closed by the index-buffer fix. The vertex-shader lead of earlier today explained nothing: it was built on a report that did not hold.
- **Menu backgrounds: black in all thirteen runs.** What the logs show is in `known-issues.md`, issue 2: the game submits no movie quad in the menus on the console (0 draws before the background's resolve; the quad-list counter is 0 through the menus), while it reads `BG1_N.xmv` at playback speed.
- Notes on the console tooling: this fork's log files are numbered per run (`renut_002.log` onwards), so the newest is the highest number, not `renut_001.log`; the draw log's window keys logged only two frames on the console (`banjo_renut_diag_draw_log_until_s` had no effect there, 5 frames in the PC run with the same keys): unexplained. Another thread's `tools/sysbot.py` (branch `sysbot-tooling`) is the client to use from now on; the scratch one is not kept.
- **Known issues listed on GitHub** (owner's request, 2026-11-25): issues 1 to 12 of the repository, one per open entry of `known-issues.md`, labelled by priority.
- **Menu backgrounds, traced** (2026-11-25; PC runs `menulog1`, `menumute1`, `menuaff1`, `menuchain1`, `menuwatch2`; emulator `emu_watch15`; console profile of `hw3`). Two diagnostics added in `d3d/hooks/draw.cpp`, both off by default: `burnout_diag_quad_callers = N` (the guest call chain of the first N single-quad `DrawVerticesUP` calls) and `burnout_diag_watch = "addr,..."` (guest words logged when they change; called from the `DrawVerticesUP` hook because this game does not come through the Present hook). `DrawVerticesUP` is a raw hook now. Findings and the likely cause (the decoder cannot keep real time on the console) in `known-issues.md`, issue 2. The console stopped answering on port 6000 before the everyday build could be tried.
- **Everyday build on the console, first run** (2026-11-25, `hw3/ev_*`, `app/out/switch/renut.nro` of 04:48, SHA-256 `B439C110...`, uploaded as `burnout-nx.nro` with the guard build renamed beside it; read back equal): boot, intro movies, menus, the Traffic Attack race and the pause menu, no crash; the race at 44 to 55 fps where the menus hold 60. Menu backgrounds still black. Its profile shows the decoder thread at 96 to 97 % of a core in the intro, as in the guard build, so the build's speed is not what limits it: the game's own WMV3 decoder is. The upstream base carries a native FFmpeg WMV3 decoder for four games with the same Microsoft wrapper (`app/src/cpu/katamari_wmv_ffmpeg.cpp`, noting about 97 % of a core before it): porting it is the next step.
- **Console profile with stack samples** (2026-11-25, `hw3/prof_*`, everyday build, the flag file `logs/rex/stacks_profile.flag` put on the card and left there): intro, then 70 s in the main menu. The decoder thread holds 98.2 % of a core through the menu with no picture; `tools/profile_breakdown.py` with the build's map names the WMV9 decoder's functions (table in `known-issues.md`, issue 2). The movies' bit rates, read from their ASF headers: intro `EAHD_E_N` 8.6 Mbit/s, menu `BG1_N` 9.9, location movies about 9.3, `ATTR_N` 13.2.
- **Native WMV3 decode** (2026-11-25): `app/src/cpu/burnout_wmv_ffmpeg.cpp`, in `app/CMakeLists.txt`. The wrapper was found by the base's function spacing (status 0xD8 below GetData; flush, destroy, decode and get output 0x2C0, 0x318, 0x3C8 and 0x428 above it) at `sub_824BFF30`, and each function read. A first candidate with the same spacing, at `825C33C8`, was a row of static initialisers. The first PC run read the wrapper through plain `base + address` and got code bytes: the objects are above 0xE0000000, where the PC's host address is one page higher. Runs: `wmv_cmp1` (hooks reached, wrong addresses), `wmv_cmp3` (mode 2: 240 frames, 0 samples differ), `wmv_ff1` (mode 1, 300 s route, 170 copies reached, 0 differences), `emu_wmv16` (Switch guard NRO SHA-256 `24D27459...`, 150 s: FFmpeg decodes 25 to 28 ms a frame under the guard in Ryujinx, the Save/Load background shows).
- **Console state at the end of this step:** `burnout-nx.nro` is the guard build `24D27459...` with the native decoder; beside it `burnout-nx.everyday-B439C110.bak` and `burnout-nx.guard-4A2E05BB.bak`. The upload was made while the owner's game was running (the title query had timed out and the file step went ahead: a mistake; no button was pressed). Before any console step, a failed title query means stop.
- **Menu backgrounds confirmed on the console** (2026-11-25, `hw4/ev2_*`: everyday build `9EADCFC9...` of `base-sync` commit `80830cab`, uploaded as `burnout-nx.nro` after a title query and a screenshot showed HOME; docked, the owner's `renut.toml` with a 30 fps cap). Intro, Save/Load with its movie background, a Traffic Attack race, 30 fps held throughout; `[wmv]` lines: 16.6 to 18.4 ms a frame. The first attempt pressed buttons that did nothing: the virtual controller had dropped after the owner's own controllers connected; `detachController` and a new press brought it back. GitHub issue 1 closed.
- **Owner's multiplayer session read** (`hw4/owner_*`, guard build): numbers in `known-issues.md`, issue 14; GitHub issue 13.
- **`ShadowHeader` without a lock on its common path** (`hooks/resource.cpp`): PC `shadowfast1` (290 s route, no error, 170 copies reached, 0 differences), emulator `emu_shadow17` (guard, 230 s, race reached, 0 differences). Everyday NRO `1FB23F59...` built 17:46 and archived; not uploaded, because the console's screenshot showed the owner in System Settings. The console keeps `9EADCFC9...` as `burnout-nx.nro`, with three earlier builds beside it as `.bak`, the flag `logs/rex/stacks_profile.flag` (stack sampling on; remove or rename it to turn sampling off) and the logs up to `renut_021.log`.
- **Everyday build `1FB23F59...` on the console** (2026-11-25, `hw4/ev3_*`, the owner's word in the project chat; the console showed HOME first): intro, menus with backgrounds, the Traffic Attack race at 30.0 fps under the 30 cap, 0 error lines; now `burnout-nx.nro` on the card and the staged build. The main thread in the race reads 44 to 48 % of a core against 49 to 53 % in the run before (`ev2`, the build without the lock-free `ShadowHeader`), and `ShadowHeader` is 4.0 % of that thread: two separate runs, not an A/B, so a hint and no more. On the card beside it: `burnout-nx.everyday-9EADCFC9.bak`, `burnout-nx.everyday-B439C110.bak`, `burnout-nx.guard-24D27459.bak`, `burnout-nx.guard-4A2E05BB.bak`.
- **`base-sync` merged into `main`** (2026-11-25, the owner's word; merge commit `723760bb`). `main` is the working branch again.
- **Binds of shadow headers without the bind count** (2026-11-25, `hooks/resource.cpp` `BindSwap`; from the console profile `hw4/ev3`: the bind lock, its map and the map's allocations were about 5 % of the main thread in a single-player race). A shadow is told by its reference word (`kShadowReferences`); the slot table is atomic. Runs: PC `bindfast1` (420 s, `out/race_script_long.txt`, `burnout_diag_record_quarantine` on: 0 freed-record writes, 0 errors, 0 differences); emulator `emu_bind18` (guard, 230 s, race reached, 0 errors, 0 differences). Everyday NRO `654FEC1B...` built 19:14; not yet on a console.
- **Console, `hw5` (2026-11-25, about 19:20 CST): inconclusive.** Everyday NRO `654FEC1B...` (the bind change) was uploaded and started; its log `renut_027.log` has 40 s at 57 to 60 fps with no error line and then stops, every screenshot from that launch on came back empty, and connections to port 6000 timed out now and then, though `killGame` three minutes later answered `ok`. Either the console slept or blanked its screen (the virtual controller may not count as activity), or the build hung: not decided. `burnout-nx.nro` was therefore set back to `1FB23F59...`; `654FEC1B...` is beside it as `.bak`, untested. Lessons for the scratch client: on HOME the HOME button returns the cursor to the first tile; long `clickSeq` strings on HOME lose presses; the first connection after an idle spell times out.
- **Console, `hw6` (2026-11-25 late): the bind change is fine on hardware.** Everyday NRO `654FEC1B...` ran 3.5 minutes (menus, a race, a replay) with no error line once the console was awake: the blank screen of `hw5` was the console asleep. Docked at 1080 with the frame cap off it holds 60 fps with dips to 45 to 50, the main thread at 70 to 93 % of a core.
- **NRO author and icon** (owner's request, 2026-11-25): `AUTHOR "JediSolar"` in `app/CMakeLists.txt`; `tools/switch/icon/burnout_icon.jpg` (256x256, the owner's picture) committed on the owner's word as the one exception recorded in `publication-audit.md`.
- **PGO, first cycle** (owner's go-ahead 2026-11-25; training 2026-11-26, comparison 2026-11-27). Instrumented build: `app/out/switch-pgo-gen` (`-DBANJO_PGO=generate -DBANJO_SWITCH_LTO=ON`, copies in place). Training on the console (`hw7`): intro movies, menus, one Road Rage race of 65 s, its replay; HOME wrote `pgo/banjo_pgo_1.stream` (5.2 MB). `tools/pgo_merge.py out/pgo_streams_1 pgo-inplace --gen-build ...`: 497 `.gcda` files. Optimised build: `app/out/switch-pgo-use` (`-DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON`, without `BANJO_RENUT_RELEASE_SHADERS`, so it carries its shaders like the everyday build), NRO `228BA3FD...`, no profile mismatch line (the four `mismatch` lines of its log are LTO notes about Vulkan header types).
- **PGO against the everyday build of the same source** (`hw8`, 2026-11-27, docked 1080, frame cap off, the same scripted route back to back: `ctl1` = everyday `25B1849D...`, `pgo1` = `228BA3FD...`; both 0 error lines). In the race's 10 s reports: main thread 70 to 81 % against 59 to 69 % (about 15 % less), process CPU 166 to 190 % against 132 to 150 % (about 20 % less), audio worker 42 against 38 %; the three worst 10 s frame rates 47.6, 49.1, 50.4 against 54.5, 58.0, 58.8. One pair of runs, so no error bar; the reports line up one to one because the route is scripted. The profile was trained on one race type: train again after any change to the draw path or the copy lists, and add a split-screen session to the training when one can be scripted or played.
- **PR 14 (mod loader, single events) built for testing** at the owner's request: head `46a1ad62`, everyday NRO `EB3270FB...` (`out/builds_archive`, b009). Not run.
- **Owner's split-screen session on the first PGO build** (`hw8/mp_*`, 2026-11-27, docked 1080, cap off, two games): 29.2 fps on average over 27 reports (23.9 to 36.0), about 2,800 draws a frame; main thread 97.4 % of a core, render thread 58.9 % (22 to 26 ms a frame by its own count), audio worker 50.8 %, GPU about 9 ms. On the main thread: `CaptureDelta` 8.5 %, the three `Burnout...Header` functions 7.0 %, `QueueDraw` 3.3 %, `QueuePrefetched` 2.3 %, the SetStreamSource and SetTexture hooks 2.3 % each; the game's own draw loops `sub_82167020`, `sub_82166B50`, `sub_82166278`, `sub_820D5E48` 3.4 to 4.9 % each.
- **`ForeignHeaderFast`** (`hooks/resource.cpp`, commit `178b9556`): a header in the shadow table is answered before `ForeignHeader`'s two registry lookups. PC `ffast1` (290 s route, freed-record detector on): 0 errors, 0 freed-record writes, 0 differences.
- **PGO, second cycle** (2026-11-27). Instrumented NRO `23147D4E...` from `178b9556`; trained by the owner on the console: a short single race (`renut_034.log`, stream 1, 3.8 MB) and a session of split screen with one player driving plus a World Tour event (`renut_035.log`, stream 2, 5.1 MB; logs in `hw9`). The first cycle's profile was moved to `pgo-inplace-cycle1/`; `tools/pgo_merge.py out/pgo_streams_2b pgo-inplace --gen-build out/pgo_gen_cycle2.nro --all`: 2 sessions into 497 files. Optimised build `app/out/switch-pgo-use`: NRO `A06A4CA3...` (15:35), 0 profile mismatch lines. Not yet run on a console: the card held the mod loader thread's PR 14 build for the owner's test.
- **Releases 0.0.1** (`tools/make_release.ps1`, `docs/releases.md`): `out/releases/debug-beta-0.0.1` and `playable-beta-0.0.1` from that build, with shortcuts in the folder above the repository. Their `renut.toml` keys (`banjo_show_fps`, `log_file_writer`) have not been checked on a console yet.
- **Console, `hw10` (2026-11-27): PGO cycle 2 on split screen.** `debug-beta-0.0.1` (`A06A4CA3...`) put on the card (the Singleplayer mod set off in `mods.ini` at the owner's word; the owner's `renut.toml` kept, with `banjo_show_fps` and `log_file_writer` added). The owner's toml now has `input_xbox_layout = false`, so the scripted route confirms with Switch A; with it the route lands in a split-screen race (one car driven by the script). `pgo2` (cycle 2): 0 errors, 33 to 45 fps in the race, 700k to 930k draws per 10 s, main thread pegged. `pgo1b` (cycle 1, `228BA3FD...`, same script): 0 errors, 27 to 44 fps, 570k to 920k draws per 10 s, main thread pegged. The two runs do not line up report for report (the menus took different times), and both reach the same ceiling of about 910k to 920k draws per 10 s, so **no gain from cycle 2 or `ForeignHeaderFast` is shown for split screen**. Main thread in `pgo2`: `CaptureDelta` 8.8 %, `sub_82166B50` 7.1 %, `sub_82167020` 5.4 %, `QueueDraw` 4.9 %, the SetStreamSource hook 4.6 %, SetIndices 2.7 %, SetTexture 2.7 %, `QueuePrefetched` 2.5 %, `BurnoutTextureHeader` 1.9 %. About 11 us of main thread a draw at 1020 MHz.
- **A second write under a running game** (same run): the owner started the game while the comparison build was active, and the swap back was sent although the title query had answered with a title. No button was pressed. The scratch client now refuses every write while the newest `renut` log is open (listed with size -1); the title query does not tell sphaira from the game.
- **Base ports 284 to 393 taken** (2026-11-27, branch `claude/base-sync-393`, a separate worktree; the method and what was kept are in [ultimate-sync.md](ultimate-sync.md)). Base `07d61ae8` to `b724b9f6`, 11 commits, 238 files, with `tools/ult_port_sync.py` one base commit at a time; 8 files had conflicts; the 7 per-XDK files merged three ways by hand. Reproduced on this revision: the generator built, code generation (185 files written; the function count was not checked), the whole `post_codegen.py` (`direct_calls.py --check`: 40,245 present, 0 still convertible), the shader package made again (128 shaders), the PC build (first try, no error).
- **PC runs after the sync** (Vulkan, the reference route's script, guard `--banjo_hot_guard_calls=4000 --banjo_hot_guard_period=16`; `out/pc_runs/sync393_pc1` to `pc4`). `pc1` and `pc2` were my mistakes (the script passed as a path; a user folder without a player file) and reached only the title and the Save/Load prompt. `pc3` (110 s, into the race): 0 guard differences, the race picture as before, but one new error line: the base's layout guard of port 391 (`renut_delta_layout_guard`) reported float constant groups changed with no dirty mark and turned the marked deltas and group copies off. Cause: the base's later capture paths in `backend/queued.cpp` (the delta chain's two marked forms, `CompareAllStage`, the guard's `Note` and `Fold`) read `m_Pending[0]` and `[1]` alone, without this XDK's inline setters' tag words (`kBurnoutInlineConstantTags`, words 2 and 3). Fixed with `PendingVertexGroups` / `PendingPixelGroups` at those five places. `pc4` (200 s, the race): the guard retires after 1024 clean looks ("every change marked"), 170 copies reached, 0 differences, the self-checks 0 differences, 58 fps; the only error lines are the known `Playlist ... not found` ones (issue 11).
- **Not done yet after the sync:** the Switch guard build and its emulator run, the everyday Switch build, any console run, and the 0.1.0 releases. In those same paths words 2 to 4 are still read as the base's state, fetch and misc tags (`TagChunks`); here words 2 and 3 are constant tags, so a set bit marks more chunks than needed: safe, possibly slower. Unmeasured.
- **PGO after the sync:** the profiles in `pgo-inplace/` were trained on the draw path as it was before; the base rewrote much of `queued.cpp` and `render/draw.cpp`, so a `-DBANJO_PGO=use` build would find no profile for the hot draw functions. Releases from this branch are everyday builds until a new training cycle.
- **Switch guard build after the sync** (2026-11-27 19:49 CST, `app/out/switch-guard`, commit `ee3ba3ef`, NRO SHA-256 `68C8ED1BE649...`, archive b015): built with no error. Built only: not run in the emulator or on a console. The build was a second attempt of a helper script that started while `queued.cpp` was being edited; a final incremental pass rebuilt only the build stamp, so the objects match the committed source.

## 2026-11-27, evening: the SD card maker

- **`tools/burnout_sd_maker.bat`** (owner's request; `tools/sd_maker/`, [sd-maker.md](sd-maker.md)): a window that
  checks a disc image's `default.xex` by SHA-256, extracts the disc into `switch/burnout-nx/game_root`, takes the NRO
  from a finished build or builds it on the PC, and writes `renut.toml`. Unit tests: `tools/tests/test_sd_maker.py`,
  8 passed.
- **Reuse path, run on the real disc image** (3.85 GB, a raw XDVDFS partition) with `out/releases/playable-beta-0.0.1`:
  802 files (3.84 GB) extracted, the NRO and the settings placed. Every extracted file compared by SHA-256 with the
  existing extraction of the same disc: 0 different; the only file not copied is the disc's `$SystemUpdate`. The
  window was driven through the same path with tester settings (old NRO and `renut.toml` kept as `.bak`) and with a
  file that is not a disc image (refused with the reader's message).
- **Build path, from a fresh checkout of `main` in its own worktree** (the first from-scratch run of BUILDING.md
  section 3; not complete):
  - the generator configured and built (804 steps, about 16 minutes), and it ran: no operating-system block this time;
  - code generation from the extracted disc: 185 files written in 36 s, `renut_register.cpp` present;
  - `tools/post_codegen.py` in full: ended `post_codegen: optimised codegen steps done` after about 15 minutes;
    `direct_calls.py --check`: 40,245 direct calls present, 0 still convertible;
  - `renut_shader_dump.py` stopped the run: the PC's Python has no `xxhash` package and a fresh checkout has no
    `out/python/xxhash.dll`. The tool now runs `tools\build_python_xxhash.bat` when neither is there. By hand
    after that: 119 containers from the image, 9 more from the game files, 128 in all, as BUILDING.md section 4
    says; `setup_local_dxc.ps1` prepared DXC from RenderDoc.
  - **Not run:** the PC build, the Switch shader package and the Switch build of that checkout. The run was not
    restarted because another thread's Switch build had the PC (one build at a time). So no NRO has been built by
    the tool yet; the steps it would run are the repository's own scripts, in BUILDING.md's order.
  - Found on the way: the generator leaves `cache/vfs_index_game_root.bin` beside the game folder it reads, which
    is the SD package when `app/assets` links to it. The tool removes that file after a build when it was not there
    before. `tools/deko3d_build_tools.sh` expects a SPIRV-Cross source that this PC no longer has; the test passed
    `--deko3d-tools` with the existing `out/deko3d_tools` binaries instead.
  - Every pc_env.bat call prints "'vswhere.exe' is not recognized": harmless noise from `vcvars64.bat`.
- No console was used.
- **Emulator run after the sync** (`out/emu_runs/emu_sync19`, 2026-11-27 21:27 CST, the guard build `68C8ED1BE649...`, 240 s; the settings of `emu_bind18` without its three renderer overrides, so the delta paths run as a console runs them): the race reached, 154 copies reached, 0 differences, the layout guard retired after 1024 clean looks, error lines only the known `Playlist ... not found`. The 3D scene is black as in `emu_bind18` before the sync (the emulator fault of issue 5).
- **Everyday build after the sync** (`app/out/switch`, 21:26 CST, commit `de3f6d85`): built with no error, packed as `release-candidate-0.1.0` (the owner's name for the everyday build's release; `docs/releases.md`), archive b016. Not run by itself anywhere: the checks are the PC run and the guard build's emulator run of the same source. No console run (the owner's word: emulator only for now).
- **PGO recording build after the sync** (`app/out/switch-pgo-gen`, `-DBANJO_PGO=generate -DBANJO_SWITCH_LTO=ON`, copies in place, commit `de3f6d85`; finished 2026-11-28 00:39 CST): packed as `debug-beta-0.1.0`, archive b017. The compile took 15 minutes; the session that started it ended before the link, and the link started again took 101 minutes (one LTO part at a time, another build sharing the PC). Not run anywhere. It is the start of PGO cycle 3: train on it, fetch the streams to `out/pgo_streams_3`, move the old `.gcda` files of `pgo-inplace/` aside before the merge, then `toolsuild_switch_release.bat` with no source change in `app/` or `sdk/` in between.

## 2026-11-28 media compression (branch claude/media-compression)

- Inventory, decisions and measurements: docs/media-compression-burnout.md. Compressed game_root made with tools/burnout_media/compress_game_root.py: 3,667 MB to 2,573 MB (movies 1,422 to 599 MB as H.265 in their ASF; 194 data files 520 to 249 MB as LZ4 blocks; 541 files as they are), 0 failures, every output checked.
- PC run media_pc1 (base-sync PC build, compressed game_root): the intro movie hung without an H.265 decoder; fixed with a black-picture fallback in burnout_wmv_ffmpeg.cpp (not re-run on PC).
- devkitPro switch-ffmpeg 7.1 (nvtegra) and switch-libopus 1.3 installed (owner's OK); everyday build b018 and guard build b019 link nxvideo. Not run in Ryujinx or on a console.
- Console run by the owner (renut_029 everyday b018, renut_030 guard b019, compressed game_root): all movies on NVDEC with every frame decoded; menu movie 4.2-6.1 ms a frame (WMV3 had 16.7-22.6); first start full scan 1.8 s, second start from the index 0.18 s; races reached, no errors. Details in docs/media-compression-burnout.md section 5.

## 2026-11-28 marketplace cars (branch claude/dlc-unlock)

- Read from the generated code: the marketplace scan `sub_821114D0`, the owned table at `0x825E70B0`, its load, reset
  and save, the garage rebuild `sub_821004B0` (docs/dlc-cars.md). New `app/src/burnout_dlc_unlock.cpp`; the hook set
  changed, so `direct_calls.py --redo` for the PC runs, then the full `tools/post_codegen.py` before the Switch build.
- PC runs (Vulkan, copies of the test save in `out/pc_user_dlc*`): `dlc1`/`dlc2`/`dlc3`, owned bytes only: set, but the
  cars' garage states stayed 0 in World Tour (the rebuild's version rule). `dlc4` with `burnout_dlc_cars_now`: states
  `3 3 3 3 3 3 3 3 3 3 3`, car select showed the Alienware car with CARS WON 14 / 89 (the save had 3), the race
  started with it.


## 2026-11-29 matte cars (branch claude/project-thread-awetfw)

- Capture first: `tools/rdc_cubes_bound.py` (new) over `out/rdc/sky3/race.rdc` frames 2-3: the 30 car paint and
  glass draws of the frame sample bindless cube slot 2, the 1x1 null cube (all zero); the six reflection faces go by
  `vkCmdCopyImage` into one 2D 128x128 image (texture 4233), and no 128x128 cube exists. `rdc_bindings.py` on two
  car draws: their cube read is table index 2 (null).
- PC runs (Vulkan, `out/race_script.txt`, the test save): `cube1` (diagnostic build, cube binds only: no line, so
  no fetch constant said cube), `cube2` (cube and 128x128 binds logged): the reflection texture's fetch constant
  reads 128x128x6, dimension 2D (`dword5` 0x200). The game's `SetTextureHeader` and `GetType` read from the generated
  code: type 5 is this XDK's cube (notes, "Cube textures made through CreateTexture").
- Fix in `hooks/resource.cpp`, PC build, run `cubefix1` (240 s): log line "first texture header of resource type 5
  (128x128x6 ...): dimension 3", the cube fetch now bound as a 6-layer cube (slot 115, dimension 3); car paint
  glossy, rear window reflecting (`out/pc_runs/cubefix_ab`, the same frame of `cube1` and `cubefix1` at 180 s).
  Other resource types seen: 3 (2D) and 8 (one 32x32x32 array texture). No error lines besides the known ones.
- Switch guard build (`app/out/switch-guard`, 22:08 CST, NRO SHA-256 `2C49DBC62A92...`). Ryujinx `emu_cube20` (300 s,
  `out/emu_cube20.toml` = `emu_sync19` plus `burnout_renut_diag_cube = 8`): the race reached (its pause menu), 0 error
  lines, 0 guard differences; the type-5 header made as a cube and its fetch bound as a 6-layer cube (dimension 3).
  The 3D scene itself is black in Ryujinx as always (issue 5, emulator only), so the paint cannot be judged there.
  Packed as `debug-beta-0.3.2` for the owner's console test.
- Console (the owner, a second Switch without sys-botbase; logs in `out/console_runs/hw_cube1`): `renut_040` is
  debug-beta-0.3.2 (8.5 minutes, races, 0 error lines, the type-5 cube line); the owner: "cars look good". Then
  release-candidate-0.3.2 from the everyday build (archive b026), not itself run on a console when made.

## 2026-11-29 (evening): EA Trax rotation, release 0.3.3 (branch `claude/eatrax-033`, worktree `bnx-trax`)

- Testers of 0.3.2: "too little variety, the menu music goes on in the race". Read the game's EA Trax manager in the
  recompiled code (findings in `burnout-notes.md`, "EA Trax"): one rotation for menus and races, per-song on/off and
  shuffle only, songs change at a song's end or a skip.
- PC `xmp_trace1` (0.3.2 PC build, 900 s, `out/race_script_long.txt`, debug log): songs 04, 03, 18, 33 one after
  another at each song's end (about 3 minutes each), none at race load or start; 175 `XMPContinue` calls each
  broadcast a state change; later plays read stale handles (96000000, FFFFFFFF, 00000000) from the title's storage.
  The console log `renut_040` (0.3.2) also has a song ending at 22:23:11 and music after it.
- Changes: `sdk/include/rex/kernel/xam/apps/xmp_title_player.h` (new, the player state), `xmp_app.h/.cpp`
  (controller 1, notify on change only, missing songs end after 2-60 s, lookup by storage first, song log lines),
  host test `sdk/tests/xmp_title_player_test.cpp` in `tools/run_sdk_tests.bat` (and the compiler path quoted there).
  Host test: all passed; its `control` mode (0.3.2's behaviours) fails 3 checks, as it must.
- PC build (fresh worktree, 32 min). `trax_pc1` (900 s, same route, debug log): songs 20, 38, 23, 16 at each song's
  end across menus and the race; 364 `XMPContinue` calls and 7 state notifications (4 plays, 3 ends); 0 `[warn]`;
  one `[error]`, an FFmpeg XMA line of the game's own sounds (seen before this change). `trax_missing1` (840 s, a
  test game root with the odd-numbered songs removed and `02.wma` replaced by junk; 0 errors): 16 played, 29
  missing given up on after 2 s, 18 played, 35 missing given up on after 2 s, 00 played.
- Switch guard build (33 min) and Ryujinx `emu_trax1` (480 s, `out/emu_trax.toml` = `emu_cube20` without the cube
  log, debug log; the script presses START and A in turn): the race reached; 19.wma then 32.wma at its end; 18
  `XMPPause` calls from the race's pause menu, each followed by `XMPContinue` (0.3.2 never paused there: the
  controller read 0); `XMPRestoreBackgroundMusic` now passes controller 4; 0 warnings, 0 XMP errors. Audio is
  muted in emulator runs: nothing was listened to. Everyday build (26 min). Releases `debug-beta-0.3.3` (guard,
  b027) and `release-candidate-0.3.3` (everyday, b028), neither run on a console when made.

## 2026-11-30: the Jukebox mod and the MODS menu, release 0.4.0 (branch `claude/jukebox-040`, worktree `bnx-trax`)

- The owner's console logs of 2026-11-29 23:29 (build stamp `e4e698a9fc+changes`, the uncommitted 0.3.3 tree of
  both b027 and b028; the logs and `stacks_profile.flag` come from the debug kind, so most likely b027): assessed in
  the 0.4.0 report; the profiler's "10.0 s" intervals ran up to 25.6 s (audout samples), which inflates its fps and CPU.
- Host tests (`tools\run_sdk_tests.bat`): `jukebox_core_test`, `mod_rules_test`, `xmp_title_player_test` (with
  Park; its control mode still fails 3 checks, as it must): all passed.
- PC runs (Vulkan, test save, `app/out/pc/mods/jukebox` with the owner's test FLAC copied in, a 24-bit test tone, a
  broken FLAC, a text file named .mp3 and a WAV copy of the FLAC):
  - `jb_pc1` CUSTOM TRACKS: tone, FLAC (225 s, to its end), tone, FLAC; broken, unsupported and duplicate files
    skipped with reasons. `jb_pc2` ALL MUSIC: an EA Trax song chosen. `jb_pc3`/`jb_pc4`: tags read right after the
    ARTIST fix (twenty one pilots / The Contract / Breach - CD Edition).
  - `jb_menu1`-`jb_menu3`: the prototype patch's JUKEBOX and MODS rows under MUSIC VOLUME, in the game's style,
    taking the cursor. MUSIC VOLUME greyed out: traced to 0.3.3's controller = 1 by `cmp032_opts` (0.3.2 build,
    MUSIC VOLUME selectable); reverted to 0. `jb_pages3`: the program's own patch (5 bundles), JUKEBOX opens the page;
    test keys A U U R R B: `ea:00` off, SHUFFLE (song goes on), CUSTOM TRACKS (paused song silenced, skipped at
    continue), back; `jukebox.ini` written. `jb_mods1`/`jb_mods2`: MODS page, A A A B: off, on, off, saved at once.
    `jb_off1`: next start with the Jukebox off: not loaded, only the MODS row, the game's EA Trax. `jb_badini`: a
    damaged `mods.ini` read with what it had and rewritten.
- Converter (`mods/jukebox/tools/convert_tracks.py`): the test FLAC and a WAV copied byte for byte; an MP3 under a
  Unicode folder name to 24-bit FLAC; an ALAC clip to 16-bit FLAC with identical decoded samples (MD5); `--rate 48000`
  gives 48 kHz 16-bit; an existing output is skipped; a broken input is reported; the source's SHA-256 unchanged.
- Switch guard and everyday builds; Ryujinx (guard build, `out/emu_trax.toml`, CUSTOM TRACKS): `emu_jb1` the menu patch
  made at start (5 bundles), the library read (2 songs, 217 ms), the FLAC opened (156 ms) but no music level was logged
  in the following minute; `emu_jb2` (the WAV tone only) played and advanced; after adding decode diagnostics and a
  guard against a parser that neither takes nor gives (`5a7b6b1c`), `emu_jb3` and `emu_jb4` played the FLAC (levels
  logged every 10 s, 0 underruns, 0 decode errors). The silence of `emu_jb1` was not reproduced; cause open.
  Releases `debug-beta-0.4.0` (b029) and `release-candidate-0.4.0` (b030), with `mods/jukebox/` (no songs), neither
  run on a console when made. Audio is muted in these runs: nothing was listened to.

## 2026-11-30 (afternoon): the second-Options crash, the menus' rows, release 0.4.1 (branch `claude/jukebox-040`, `bnx-trax`)

- **The owner's logs (0.4.0 on the console).** Nine sessions of build `5a7b6b1ca0`; six end in `[bad call] target
  00000000 lr 8243D618` after a second Pause > Options, one of them with the Jukebox off (`mods.ini`, restarted) and
  one with no page ever opened. All seven abort records symbolised against the build folders' ELFs, whose code
  segments are byte for byte those of the packaged 0.4.0 NROs: `InvalidFunctionTrap` <- `__imp__sub_8243CE50`.
- **Reproduced on the PC** (`cr_pc1`, Jukebox off): Options three times, the same fatal call on a later opening.
  Root cause and fix: `docs/burnout-notes.md`, "0.4.1: the second Options crash". `tools/apt_check.py`: every package
  of the 30 shipped FE bundles keeps the loader's rule; 0.4.0's patched `pauseoptions` broke it (478 elements, 446
  constants).
- **PC runs on the fix (reproduced on this revision):** `cr_pc2` (the repro, Jukebox off: three openings, no fatal);
  `soak_on2` (Jukebox on: 22 Options openings, each followed by RETRY, the event's intro and 8 s of driving; in turn
  plain, MODS page, EXTERNAL SETTINGS, ACHIEVEMENTS, JUKEBOX page with LT pressed four times: modes stepped CUSTOM >
  ALL MUSIC > NORMAL > SHUFFLE > CUSTOM each time; 0 fatal); `cfg_off` (Jukebox off after a Jukebox-on cache: the
  stamp differed, files made again without JUKEBOX, `[jukebox] ... not loaded`; MODS and EXTERNAL SETTINGS opened; 0
  fatal); `dd_probe` (the Jukebox folder absent, `mods.ini` still `jukebox = on`: the line dropped, nothing of the
  Jukebox started); `dd_test1/2` (Driver Details > Settings: EXTERNAL SETTINGS and ACHIEVEMENTS open the game menu
  on the right tab and come back; the screen opened four times; rows moved into the hidden AUDIO OUTPUT slot after
  `dd_test1`'s capture showed a gap). Captures show the game's menus hidden while a page is up. Pages and the game
  menu are ImGui: the game's captures do not include them, so their look was not checked in a capture; their
  behaviour was, through `mod_pages_test_keys` and `game_menu_test_close`.
- **Seen on screen (PC):** the front end's EA Trax box named a custom song ("My Test Tone"), the banner patch's first
  sighting.
- **Ryujinx** (`emu_menu3`, guard build b031): menus patched on the emulated SD (version 3), the game's icons read,
  the Jukebox on with 2 custom songs, Pause > Options opened four times with all six rows shown; 0 fatal. The scripted
  MODS opening there did not land (the emulator's timing); not repeated.
- **Builds:** b031 guard `01EBDD52...`, b032 everyday `CD36A43C...` (commit `8d3e3edf`). Releases debug-beta-0.4.1 and
  release-candidate-0.4.1. Not run on a console: that needs the owner's go-ahead.

## 2026-11-30 (evening): 0.4.1 on the console used the game's own menus; release 0.4.2

- **The owner's logs (release-candidate-0.4.1, renut_011 to 013):** the Jukebox mod loaded and played, the game menu
  opened, but every start logged `[menu] cache/menu_patch could not be emptied: the game's own menus are used`, so no
  JUKEBOX, MODS, EXTERNAL SETTINGS or ACHIEVEMENTS rows. The card held 0.4.0's `cache/menu_patch`; on the Switch
  `std::filesystem::remove_all` left it (0.4.0 ignored that and overwrote its files). The PC, and Ryujinx's SD,
  removed the folder, so no test before saw it.
- **Fix (`c0693cee`):** the folder is emptied file by file, a bundle that stays is overwritten, and only an old copy
  that can be neither removed nor replaced stops the overlay. Checked on the PC (`stale_pc`) and in Ryujinx
  (`emu_stale`) starting over an old folder with stray files: 6 menus made, strays removed. That the Switch's own
  file system now gets through is still for the console to show.
- **Builds:** b033 guard, b034 everyday. Releases debug-beta-0.4.2 and release-candidate-0.4.2.

## 2026-12-02: base ports 394 to 512, plugins, the Jukebox as a module, EA TRAX switches, ACHIEVEMENTS, release 0.5.0 (branch `claude/beta-050`, worktree `bnx-050`)

Nothing here was run on a console, pushed or published. "PC" is the Windows Vulkan build; emulator results are in
their own entry below.

- **Base sync.** Base `e2bded0c` (ports 394 to 512), one step from the owner's archive, commit `7e1a8d2f`
  (`docs/ultimate-sync.md`). Afterwards the base was fetched with the owner's word: `e2bded0c` is the tip of its
  `main`, and the archive equals it except nine built FFmpeg configuration files the base did not change.
- **Faults of the sync found by building** (each in `docs/burnout-notes.md`): the code generator's look for the mods
  folder beside itself (fixed in the SDK's executable-path lookup); the tail-call pass without an undo (a second run
  of the passes broke five hot copies; `tools/tail_calls.py --restore`, run first by `post_codegen.py`);
  `renutSetPresentationInterval` called by the renderer and defined only in the base's keys file (the link failed;
  defined in `burnout_keys.cpp` to record and log the interval, `frame_cap` unchanged).
- **PC build:** `app/out/pc/renut.exe` links after the full post-codegen passes (382 of 440 generated files
  unchanged by the second run; 1,059 tail calls in 89 files).
- **Plugin harness (PC, no game):** `python plugins/test/run_pc_tests.py`: 36 of 36, with a missing, damaged,
  wrong-interface and failing plugin, a plugin writing outside its folder, dependencies, and 6,000 damaged Switch
  modules against the loader's checks. `plugins/jukebox/jukebox_core_test.cpp` passes.
- **Plugin cases in the game (PC, runs `p_*` in `out/pc_runs`, each read from its log):**

  | Run | Set-up | Result |
  | --- | --- | --- |
  | `p_enabled` | Jukebox on | `[plugins] jukebox: running (jukebox 0.5.0)`, `host 0.5.0 (interface 1): 1 of 1`; page registered; keys change the mode (SHUFFLE, CUSTOM TRACKS), rescan the folder |
  | `p_nofolder` | no `mods` folder | `0 of 0`; menus patched without JUKEBOX; MODS page opens |
  | `p_disabled` | `jukebox = off` | `[mods] off: jukebox`; `0 of 0` |
  | `p_missing` | module removed | `not loaded: its module 'jukebox.dll' is missing`; `0 of 1` |
  | `p_corrupt` | module replaced by 4 KB of noise | `not loaded: ... not a module for this system (damaged, or built for another one)` |
  | `p_abi` | `plugin_abi = 99` | `not loaded: it was made for plugin interface 99, this game has 1 (update the game)` |
  | `p_hostmin` | `host_min = 9.0.0` | `not loaded: it needs burnout-nx 9.0.0 or newer (this is 0.5.0)` |
  | `p_requires` | `requires = not_installed >= 1.0` | `[mods] not loaded: jukebox needs "not_installed", which is not on or not installed` |

  In every refusal the game went on to its menus with no fatal line, and nothing of the Jukebox was registered.
- **EA TRAX switches (PC, `p_trax`, a copy of the old test profile `pc_user_trax2`, scripted pad):** the game listed
  its 41 songs 30 s in. The game's own toggle switched songs 3 and 7 off (`trax_test_game_toggle`): the plugin logged
  `ea:03 off`, `ea:07 off` in the same millisecond. A on three song rows of the JUKEBOX page: `ea:02 off`, `ea:03
  on`, `ea:04 off`, each followed by `[trax] the game's EA TRAX switch of song N set ...`. One line each way per
  change: no loop.
- **Restart (`p_trax_restart2`, the same profile folder):** `[trax] the game's switches at the first listing: off:
  3, 7`. The profile had been saved by the game between the game-side toggles and the Jukebox-side ones (the file's
  time), and the run was stopped by force after those: so what the game saved came back, and what it had not yet
  saved did not. A Jukebox-side change surviving a restart after a save was **not** run separately (it is the same
  bytes in the same save). A profile switch inside one session was **not** run.
- **ACHIEVEMENTS page (PC, `p_ach`, a made-up unlock file in the run's own user folder):** `achievements: 36 (1000
  G), 3 unlocked (30 G); REGULAR 23, ONLINE ONLY 13`; E and Q change the tab (`tab ONLINE ONLY`, `tab REGULAR`); 30
  downs scroll past the end without a fault; B closes. `python tools/check_achievement_categories.py`: every
  achievement in one category.
- **Not seen on PC: any page's picture.** The PC build cannot show the port's pages (notes, "The port's pages cannot
  be seen in the PC build"): window shots are black while a page is open. Screenshots are the emulator's.
- **Installer (local):** unit tests 15 of 15; `check_release.py --dir` on a test release with the Jukebox mod; a whole
  package of the real game in Node and in headless Chrome (811 files, 3.37 GB) checked by `check_zip.py`; the case
  where the NRO's address cannot be read falls back to the player's file; the shader cache option is disabled and
  writes nothing. No page was published.

### 2026-12-02: 0.5.0 in the emulator (Switch guard build, correctness only)

Three runs of `tools/run_ryujinx.ps1 -Build switch-guard -Visible`, on the emulator's own test card, which held a
0.4 install (its `mods/jukebox` config and two songs were kept; the 0.5.0 `mod.ini` and `jukebox.bnx` were copied
over it and the old `mod.ini` kept beside it under a new name).

- **`emu_050_ach`, `emu_050_ach2` (ACHIEVEMENTS):** with a made-up unlock file of three achievements in the
  emulator's test profile (renamed afterwards, not the owner's save), the page is drawn in the game's style with
  3/36 and 30G/1000G; R shows ONLINE ONLY and L returns to REGULAR. Window shots of both tabs were taken. The width
  of the note on the ONLINE ONLY tab was changed after those shots and **not** photographed again.
- **`emu_050_juke` (the final guard build):** `[plugins] jukebox: running (jukebox 0.5.0)`, `host 0.5.0 (interface
  1): 1 of 1 plugin mod(s) running`; the library found the 2 kept songs; mode CUSTOM TRACKS played one when the game
  asked for a song. The game's 41 songs were listed with none off. On the JUKEBOX page, A on rows 2 and 3 gave
  `ea:02 off` and `ea:03 off`, each with `[trax] the game's EA TRAX switch of song N set off`; LT changed the mode
  to ALL MUSIC, and the next song the game asked for was played as `ea:13`.
- **Not shown in the emulator:** a change made on the game's own EA TRAX screen reaching the Jukebox (shown on PC
  only); the saved switches after a restart (PC only); the second opening of Options with patched menus
  (`tools/apt_check.py` was not rerun for 0.5.0).
- **Not run on a console.** Loading a position-independent module on hardware is unproven until a console run.

## 2026-12-02 (evening): 0.5.1, the owner's console files, the PGO recording build (branch `claude/beta-050`, worktree `bnx-050`)

Reproduced on this revision unless a line says "read". Nothing here ran on a console.

- **The owner's report** (their words, not a benchmark): debug-beta-0.5.0 handheld, no gameplay faults, the
  Jukebox in step with EA TRAX, slow at stock clocks, 50 to 60 fps with a light overclock. Their package's logs
  read on copies: `renut_028.log` is the 0.5.0 session (plugin host 0.5.0, 0 errors, 303 slow-read warnings, 70
  compiles something waited for); `renut_026/027` are 0.4.2. Figures and why they support no speed claim:
  burnout-notes.md, "What the 0.5.0 console log can and cannot say about speed".
- **Driver Details rows.** PC run `p_dd` (test save `out/pc_user_trax`): Driver Details > Settings shows JUKEBOX,
  MODS, EXTERNAL SETTINGS, ACHIEVEMENTS; "JUKEBOX chosen (Driver Details)" and "MODS chosen (Driver Details)" open
  their pages; after B the next Down + A chose the row below each time (the selection is kept). First try failed
  with "no room in the movie" (fixed by moving the package, `more_room`), and a stale stamp hid the retry
  (`kPatchVersion` 7). PC run `p_dd_off` (`jukebox = off`): the menus are patched without a JUKEBOX row in both
  places, 0 of 0 plugins running, the first row opens MODS, the background line is logged.
- **Background behind a page.** PC window pictures before and after; log "a page covers the game's menus: the
  background movie stays drawn, 7 menu(s) over it are not". Emulator run `emu_051_juke4`: the JUKEBOX page over
  the front end's movie, readable. A `VirtualQuery` version of the tree check froze a PC run for about 90 s and
  was replaced.
- **Jukebox player.** `plugins\test\run_pc_tests.py`: 36 passed, 0 failed. PC run `p_media`: PAUSE / PLAY ("XMP:
  held by the page" / "the page's hold is over"), NEXT, PREVIOUS (ea:38 then ea:22 again) by log. Emulator runs
  `emu_051_juke`, `emu_051_juke3`, `emu_051_juke4` (guard build): the game's plate in use, all three buttons with
  an EA TRAX song, a WAV and a FLAC; song length 3:17 for an EA TRAX song (from the ASF header; the first emulator
  run showed none, which is why the header is read) and 3:45 for the FLAC; 0 errors, no crash. Seen and not fixed:
  the game's song banner under the page on a song change.
- **Emulator runs that did not show what they were for:** `emu_051_dd`, `emu_051_dd2` (the test save starts in the
  first event, so the pad script never reached Driver Details) and the first three runs' window pictures (the
  emulator's window starts minimized; the helper restores it now).
- **Shader files** (copies only): docs/shader-variant-predictor-burnout.md, "The owner's console files". Emulator
  read test of `cand_merged_613` with the 0.5.1 guard NRO: 613 records from its index, 478 hits, 6 added, 0
  failures.
- **Builds of commit `269025e0`:** PC; Switch guard (`F29F4C07...` stripped ELF); Switch everyday (`8B039AC0...`);
  PGO recording build `app/out/switch-pgo-gen` (`-DBANJO_PGO=generate -DBANJO_SWITCH_LTO=ON`, a new folder: 1,119
  steps, 80 minutes with the LTO link, 0 errors, `59D0BCAD...`). The source was committed after these builds
  without a change.
- **Releases** (local): `debug-beta-0.5.1`, `beta-0.5.1`, `pgo-training-0.5.1` (docs/releases.md).
- **Not done, waiting for the owner:** any console run of 0.5.1, PGO training and the optimised build, the
  predictor's console samples, push and pull request, any publication.
## 2026-12-03 (night): 0.5.1 on the console, the frozen PGO run, a second console shader sample

Read from the owner's files (copies); nothing was deployed or driven by me.

- **Console run of debug-beta-0.5.1 (guard build), docked, stock clock, 29 minutes, a fresh folder** (`renut_002.log`
  of that folder): plugin host 0.5.1 with jukebox 0.5.1 running, the EA TRAX plate read from `data\Global.txd`,
  JUKEBOX, MODS, EXTERNAL SETTINGS and ACHIEVEMENTS opened from Pause, several times each, no crash. Error lines: 6,
  all one XMA packet at one moment. **Driver Details > Settings was not opened**, so that entry and the background
  behind a page are still not seen on a console. The owner: "jukebox mod works", "very laggy ... under 30 frames
  at times".
- **Speed of that run, and why it is no measurement:** racing windows median 33.8 fps (28 of 99 under 30), render
  thread 18.7 ms and GPU 6.9 ms a frame at about 1,310 draws. But a guard build, and an empty shader cache: 347
  variants compiled in the session, 150 log lines of compiles a draw or the prebuild waited for.
- **PGO recording run (pgo-training-0.5.1), handheld, froze the console after 6 minutes** (`renut_033.log` of the old
  folder; power cycle needed). 46 to 54 fps in a race. `pgo/banjo_pgo_2.stream` (5.3 MB) was written at the
  4-minute mark. The log ends at 23:27:53.6 with no error line and no crash file: 4 s before the third 2-minute
  profile write was due, 25 s after JUKEBOX was opened from Pause. **Cause not found.** One run cannot separate
  the two. Next: one more run without the port's pages, the time of a freeze noted; if it falls on a 2-minute
  mark again, a recording build that writes only at HOME and exit.
- **Shader samples:** docs/shader-variant-predictor-burnout.md, "Two console samples".
## 2026-12-03 (early morning): PGO cycle 3 on 0.5.1, the optimised build, machine-copy batch 1 started

- **Second recording run** (owner's OLED, docked, CPU 1785 MHz by the owner's overclock, GPU and memory stock,
  about 21 minutes: menus, two city Eliminator events, a replay, a two-lap mountain race). No freeze; 11 profile
  writes. Not covered: Road Rage, Traffic Attack, Crash, split screen, handheld, the port's pages.
- **The stream is the recording build's own and complete:** 533 objects, the same 533 the ELF registers; every
  object stamp equals the first run's stream; the profile's code size fits only the recording ELF.
- **Optimised build** `app/out/switch-pgo-use` (`BANJO_PGO=use`, LTO, copies in place, the recording build's other
  options), source `269025e0` unchanged: 65 minutes, 0 errors. Packed locally as `beta-0.5.1-pgo`
  (NRO SHA-256 `EDAD665C...`, 56,491,648 bytes). The unstripped ELF and link map of each 0.5.1 build are kept
  locally so a profile keeps its matching ELF.
- **Mismatch check.** The use build silences these warnings, so every profiled unit was compiled again into a
  scratch folder with `-Wcoverage-mismatch -Wmissing-profile`: 636 units, 1 mismatch (`banjo_pgo.cpp`, which is a
  different file in a use build by design), 0 missing-profile warnings. 104 units have no profile: they are not
  among the recording NRO's 533 objects.
- **No emulator run of the optimised NRO:** `tools/run_ryujinx.ps1` takes guard builds only, by design. **No
  console run and no speed result yet.** The comparison (regular 0.5.1 against the optimised one, stock clocks,
  one session, ABBA, the same Road Rage event) waits for the owner's go-ahead.
- **Leads from the recording build's own profile (an instrumented build at a raised clock: leads, not findings):**
  the main thread and the render thread each fill a core, the audio mixer about two thirds of one. Main thread:
  copies 43 %, the port's draw recording 33 %, generated code without a copy 25 %.
- **Where it was slow** (the owner's stock docked session of the guard build, against its video): Road Rage on the
  mountain track 19 to 36 fps at 1,100 to 1,650 draws, while a solo lap ran 55 to 60 fps at 1,100 to 1,300 draws.
  So the cars' cost on the main thread, not the draw count. A guard build: a lead only.
- **Machine-copy batch 1:** the console profile merged into `localized_bulk.txt` with the recording build's ELF
  (242 to 876 functions; 5 inside the Direct3D library kept out with `# out:` lines). Full post-codegen, guard
  and PC verification follow. A copy-list change makes the cycle 3 profile stale for those functions: a new
  recording build and training are needed before the next optimised build.
- **Console run, the first stock-clock comparison (the owner's V1 test console, driven by me over the control
  link with the owner's word; docked, CPU 1020 / GPU 768 / memory 1600 MHz in every report, stack sampling off,
  shader cache warm).** World Tour, Sunshine Keys, Traffic Attack forwards, the default car, the throttle held and
  nothing else: the event lasts 107 s and repeats almost window for window. Two passes per launch, launch order
  regular, optimised, optimised, regular. Mean frame rate over a pass: regular `beta-0.5.1` 41.3, 41.4, 41.0,
  40.5; optimised `beta-0.5.1-pgo` 49.1, 49.9, 49.0, 48.8. Slowest 10 s window 29 against 38. Regular: render
  thread about 87 % of a core, main thread about 85 %. Optimised: render 67 %, main 92 %: the main thread is now
  the limit. One event, docked, 10 s averages; handheld, Road Rage and split screen not measured.
- The game runs on three cores on the console (`process cores 0x7`): four-core mode needs a forwarder program id,
  which this title's build does not set. Read in the log and the source; not tried.
- **Console profile at stock clocks** (the same event, the optimised build with stack sampling on, 20 windows of
  the event; it ran at the same 50 fps). Main thread 94 % of a core and the limit: machine copies 44.9 %, the
  port's Direct3D hooks 15.2 % (SetStreamSource `sub_8237D790` 5.4 %, SetVertexShaderConstantF `sub_8237A088`
  3.3 %, SetIndices `sub_8237D890` 2.9 %), the port's draw recording 17.9 % (CaptureDelta 9.0 %, SetTexture and
  BurnoutTextureHeader 2.2 % each, QueueDraw 1.7 %), generated code without a copy 18.0 % (14.5 % of the thread is
  in batch 1's list). Game code is flat: no function above 4 %. Render thread 68 %: FastDrawLocked 22.7 %,
  WholeGeometryTry 9.6 %. Audio mixer 37 % of a core: `sub_8256D640` 46 % of it. In the two bind hooks the samples
  sit on three loads: the shadow table's entry, the shadow header's mark word, and the reference word read in
  BindSwap, then the slot's exclusive exchange.
- **Batch 1 checks so far.** Guard build: 0 errors, NRO 58.4 to 74.7 MB (guard forms; the in-place size is not
  known yet). Emulator, guard 4000 / 64, menus only: 223 of 875 reached, 1.6 million calls compared, 0
  differences. Emulator, the same with a scripted event (throttle held): 708 of 875 reached, 2.4 million calls
  compared, 0 differences, 19 that differed once and not when repeated. 167 copies not reached by any check yet.
- **Batch 1 on the console (guard build on the V1, guard 4000 / 64; correctness, not speed).** Traffic Attack and
  its replay: 710 of 875 reached, 3.2 million calls compared, 0 differences. Then a Crash event and a Race with
  crashes: 719 reached, 3.7 million compared, 0 differences. A run with `banjo_hot_bulk_lines` names them: 164 of
  the list were not reached in it, 78 of them entries of the old list and 86 new ones. PC verify run (every call):
  94.7 million calls compared, 0 differences, menus only (235 reached). **The copies no check has reached are
  candidates, not verified:** before a release they are reached or marked `# out:`.
- **PGO cycle 4 (batch 1's source), recording build and training.** `app/out/switch-pgo-gen` rebuilt with the 876
  copies in place: 84 minutes, 0 errors, NRO 83.6 MB (77.7 before). Training on the V1, docked, stock clocks,
  driven by me over the control link: 30 minutes, 20 of them in events (two city time trials, Traffic Attack
  twice with a replay, a Race with crashes, a Crash event). Not in it: Road Rage, Eliminator, split screen,
  handheld, the port's pages. Stream 6.6 MB, 533 objects, merged into `pgo-inplace/`; cycle 3's profile kept
  beside it as `pgo-inplace.cycle3-1203/`.
- **A race with rivals, console, one pass, sampling on** (Motor City, Race Short Reverse, the optimised build of
  cycle 3, docked, stock clocks, throttle held, crashes included): 53 to 62 fps per window, mostly 58 to 60; main
  thread 69 to 86 %, render 42 to 63 %, audio about 60 %. Not a comparison. The traffic event is the hard case.
- **PGO cycle 4, the optimised build** (6:26 AM, exit 0, NRO 60.0 MB against 56.5 MB): batch 1's 876 copies with the
  profile trained on the V1. The mismatch check read 637 units: none without a profile, one mismatch (the profile
  writer's own `Stop()`, expected, as in cycle 3).
- **Console comparison of batch 1** (V1, docked, stock clocks, sampling off, warm cache, Sunshine Keys Traffic Attack,
  throttle held, two passes a launch, order A B B A; A is the cycle 3 optimised build, B is cycle 4 with batch 1).
  Mean of the 10 s windows inside the event: A 48.7 and 49.0 fps, B 49.3 and 49.2 fps; medians 47.5 / 48.8 against
  48.3 / 48.3; slowest window 37.7 / 38.9 against 38.4 / 38.8. The difference (0.4 fps) is the size of the spread
  between two runs of one build, so **no gain is shown**. The main thread is still at about 93 % in the slow windows.
  Verdict: **batch 1 is not kept** (no measured gain, 86 copies not reached, 3.5 MB larger). The list is saved outside
  the tree for a later try; the source list goes back to 242 entries and the profile folder back to cycle 3's.
- **Thread layout, a settings key only** (`switch_thread_cores = "Main XThread=0x4,Audio Worker=0x1,XMA Decoder=0x1"`:
  the game thread alone on core 2, the render thread on core 1 as before, the audio threads on core 0). Same build
  (cycle 3 optimised), same conditions, order B A A B: with the key 50.8 and 50.9 fps (slowest window 40.6 and 42.0),
  without 49.0 and 49.0 (38.7 and 37.7). The game thread's share of its core goes from 92 to 95 %. The audio counters
  (requests without data) are the same in the four runs. **Kept** (about 1.9 fps, 3.8 %; one event, docked).
- **What the game thread sleeps for** (a diagnostic build, `switch_yield_sleep_census`, one run of the same event): the
  console profile showed one polling run a frame on the game thread (17 yields, then about nine 100 us sleeps: 4 % of
  its time). Every counted sleep came from `KeAcquireSpinLockAtRaisedIrql`, called from the XAudio library
  (0x8256xxxx to 0x8257xxxx; 62 % from `sub_82567FC8`, the rest mostly from the mixer's own functions): the game
  thread waits for the audio library's lock while the mixer thread holds it.
- **The lock's waiters woken at the release** (`switch_spinlock_wake`, off by default; timing only): a thread that
  finds a guest spin lock taken sleeps on the lock word and the release wakes it, in place of MaybeYield's 100 us
  polling sleeps. On the everyday build (no PGO; the thread layout on in both arms; order B A A B) the game thread's
  short sleeps went from 183 to 26 a second and its yields from 999 to 0, and the frame rate did not move: 43.1 and
  43.2 fps with the key, 43.1 and 43.2 without. That build is limited by the render thread (92 %), not the game
  thread (88 %), so it cannot show a game-thread gain; the comparison that counts is on the optimised build.
  One thing to watch: the audio line's "requests without data" in the first window of the event read 2 and 5 with
  the key, 1 and 1 without (0 in every run of the optimised build so far).
- **The same change on an optimised build** (PGO and LTO from cycle 3's profile, the thread layout as the build's
  default, the key on or off by toml; order B A A B): 51.0 and 51.3 fps with the key, 50.9 and 50.9 without; slowest
  window 41.1 and 42.5 against 41.2 and 42.0. The game thread's short sleeps fall from 323 to 153 a second, but the
  time it waits is the time the mixer holds the lock, which the wake does not shorten. **No gain shown; the change
  is out of the source** (kept as a local patch). The mismatch check of that build (637 units) reports stale profile
  data for the four SDK files edited today and nothing else new, so it is a test build, not a release candidate.
- **State left**: the source keeps the thread layout as the default of `switch_thread_cores` and the diagnostic
  `switch_yield_sleep_census` (off). The test console runs the cycle 3 optimised build with the layout key in its
  toml. PGO cycle 5 (recording build, training, optimised build) was started for a clean build of this source.
- **PGO cycle 5** (the retained source: the layout default and the diagnostic). Recording build 9:30 to 10:40, exit 0.
  Training on the test console 10:42 to 11:07 (docked, stock clocks; about 14 minutes inside events): Sunshine Keys
  Traffic Attack twice, Motor City Race - Short Reverse to the end with crashes and 35 s of its replay, Sunshine Keys
  Burning Lap for 95 s, the Motor City crash event once. Not trained: Road Rage, Eliminator, split screen, handheld.
  One stream (5.8 MB) merged into 533 profile files. Optimised build started 11:09.
- **A trap in the optimised build**: ninja does not track the profile files, so after a new training cycle a build in
  the old folder compiles only the units whose source changed and links the rest with the profile they were compiled
  with before (the 11:09 build had 4 steps). Stopped and restarted from scratch at 11:26 (`ninja -t clean` in the
  build folder, then the build). What this means for the earlier builds of the day: cycle 4's optimised build
  compiled 104 steps (the generated files and the new copies, which is what its comparison was about) and kept cycle
  3's profile for the unchanged units; the 8:54 build kept cycle 3's profile everywhere except the edited SDK files.
  Both comparisons hold (each was two settings or two lists on units compiled with a matching profile), but neither
  build was a full cycle of its own.
- **PGO cycle 5, built from scratch** (11:26 to 12:24, 1,119 steps) on the retained source: the thread layout as the
  default, the yield census (off), no machine-copy batch, no spin-lock wake. Profile: one 5.8 MB stream from a
  two-event Traffic Attack training run, 533 counter files. Mismatch check over every unit with the warnings on: 1
  unit with a mismatch (`banjo_pgo.cpp`, its own `Stop()`), 0 without a profile file. Kept as `beta-0.5.1-pgo5`.
- **Cycle 5 against the cycle-3 build with the layout key**, console, docked, stock clocks, same event, B A A B:
  50.6 and 50.5 fps (windows 40.3 to 58.8) against 50.6 and 51.0. Level, as expected (the same source apart from the
  layout becoming the default). Cycle 5 is the build that matches the tree, so it is the one kept.
- **Package `definitive-release`** (local, not published): the `beta-0.5.1-pgo5` playable package plus the shader
  cache from the console (the 532-variant union as it had grown, with its index and pipeline list) and, in this
  package only, the Jukebox mod's `mod.ini` with `default = off`, the name "Jukebox mod (prototype)" and the row
  label "JUKEBOX (PROTOTYPE)". Seen on the console with that file in place: the MODS page shows "JUKEBOX MOD
  (PROTOTYPE)", the Settings row shows "JUKEBOX PROTOTYPE" (the loader keeps letters, digits and spaces only, since
  the menu font has no brackets), and the Jukebox page's own heading is unchanged. The off default was read in the
  loader, not run: the console's mod list already names the mod, and a default only applies to a folder not yet
  listed. The console's own `mod.ini` was put back afterwards (renames only).
- A trap in the console scripts: after a controller detach the first d-pad press can be lost, so a "right, A" on the
  HOME row started the game's own tile instead of the launcher. Check the screen before the A.
- **Broken sound with the layout as the default** (owner's console, afternoon): the definitive package started from
  the HOME tile (four cores: `process cores 0xF, system core 3`) with custom songs playing had broken game audio in
  one run; its log shows the XMA worker falling behind (7,956 to 23,556 fallbacks of the kick thread in 10 s, 0 to 11
  in the morning's launcher runs) and 37 to 40 fps. A later run with the same settings was fine. Not reproduced on
  the test console (its use was paused). Emulator, guard build, same input script, back to back: layout on 500 to
  6,367 fallbacks in 10 s and 1 to 6 fps; `switch_thread_cores = ""` 0 to 45 and 17 to 22 fps. The emulator's
  scheduling is not the console's, and nobody listened to it: the counter is the evidence. PC run of the same
  script: 60 fps, no fallbacks (no Switch layout there).
- **The default is empty again** (`sdk/src/core/threading_switch.cpp`). Guard build, then the emulator with no key
  in the TOML: 0 to 297 fallbacks in 10 s (under 1 % of the contexts). Optimised build: one unit and the
  whole-program link (41 minutes), kept as `beta-0.5.1-pgo6`; the layout string is no longer in the binary. Package
  `definitive-release` made again from it (cache and Jukebox prototype settings as before); the earlier one kept as
  `definitive-release-pgo5-layout-1203`. **pgo6 has not run on a console yet.** What went wrong in the morning's
  test: the layout was measured only in launcher starts (three cores) with the stock soundtrack, and the HOME-tile
  start and custom songs were not covered before it became the default.

## 2026-12-04: release-candidate-0.5.2 (menus, FPS counter, Jukebox panel), PGO cycle 6

- **Commits** on `claude/rc-052` (worktree `bnx-050`, not pushed): `d9f00866` adds MODS, CONFIGURATION with the FPS
  counter, CONTROLS, the Jukebox panel page and plugin ABI 1 extended (menu patch version 8). `a15d2dcd` adds the
  console fixes: Switch Y reaches the pages as F24, names are fitted, the MODS message is cleared, and CONTROLS
  shows the P1 to P4 tabs only.
- **Console, test console, docked, the everyday 0.5.2 build** (reproduced on this revision):
  - Driver Details > Settings and Pause > Options show the new rows without clipping. There is no Jukebox row.
  - CONFIGURATION: the FPS counter goes off and on live and is saved.
  - MODS and the Jukebox panel: A plays, Y turns a song on and off, and the EA placeholder shows. B goes back to
    the row it came from.
  - ACHIEVEMENTS reads the real backend (3/36). CONTROLS opens on P1, and R goes to P2.
  - The Jukebox's X PAUSE / PLAY after the F24 fix was not checked on the console.
- **The owner's race stutter** (HOME-tile start, everyday build, log `renut_088`):
  - The deko3d command stage runs on system core 3. In the first race it was busy about 7.1 s in every 10 s, and
    the game held 60 fps.
  - From 06:17 console time it was busy about 9.4 s in 10 s. The render thread then waited 4 to 13 s per 10 s,
    and the game ran at 4 to 28 fps.
  - Two things together: the everyday build (no PGO, no LTO) replaced a PGO build, and the stage saturates the core
    the system shares with Wi-Fi and sys-botbase.
  - **Not yet changed in code:** the placement (core 3 in four-core mode) needs a stock-clock comparison of the
    HOME-tile start against the launcher start first.
- **PGO cycle 6:**
  - Recording build 2:39 to 3:48 AM.
  - sphaira's launcher returns at once with this NRO, so it was started from hbmenu (three cores).
  - In events the console's network degrades to 300 to 1,500 ms ping and then drops for 15 to 60 minutes. That
    happens in three-core starts too. Remote driving works only intermittently. Holding ZR through sys-botbase
    before the start keeps the car driving after the network drops.
  - Trained: Sunshine Keys Burning Lap (little input), a Lone Peak race and its replay, Eternal City Crashbreaker
    Road Rage Short Forwards (39 s), and about 9 minutes of Eternal City Crashbreaker Grand Prix 8. No Crash event.
- **Interim optimised build:**
  - 0.5.2 with the cycle-5 profile, 1,120 steps, 5:38 to 6:32 AM. The pgo6 outputs were copied to
    `out\rc052\pgo6_buildout_1203`, and `.ninja_log` was renamed so every unit compiled again (nothing deleted).
  - Mismatch check over 637 units: 7 with a mismatch (the 0.5.2 menu, page, FPS and input files and
    `banjo_pgo.cpp`), 3 without a profile.
  - Package `out\releases\release-candidate-0.5.2-pgo5profile` (NRO `12F0A502...`). Not yet run on a console.
  - On the console (11:10 AM CST), as the active NRO, from the HOME tile: it reached the title screen and Driver
    Details at 60 fps. No race was run.
- **The console's network** was down from about 4:50 to 11:05 AM CST while the recording build ran. Log `renut_089`
  covers about 4:43 to 11:03 AM in 9 parts. The game is running in every outage seen so far.
- **Cycle-6 optimised build:**
  - Profile: one stream (`banjo_pgo_5.stream`, the recording build's whole session) merged into a new `pgo-inplace`
    (533 files). The cycle-5 profile was renamed to `pgo-inplace.cycle5-1204`.
  - Full rebuild of 1,119 steps, 11:09 AM to 12:04 PM, exit 0. `.ninja_log` was renamed to `.ninja_log.cycle5-1204`.
  - Mismatch check over 637 units: 1 with a mismatch (`banjo_pgo.cpp`, `Stop()`), 0 without a profile.
  - Package `out\releases\release-candidate-0.5.2`, NRO SHA-256 `ED96A5CC2744...`, 56,422,016 bytes, with the
    console's shader cache. Not yet run on a console. A stock-clock ABBA against cycle 5 is still to do.

## 2026-12-09: MP-B-0.3.0 (multiplayer worktree, not committed)

- Base ports 513-662 merged (see ultimate-sync.md). Emulator: the first race stopped in the game's OpenMP runtime
  until `kernel_stale_stash_check` was turned off (runs `emu_mpb030_a`..`_e`); afterwards boot, plugins, page, race
  and guard (0 differences) on this revision (`emu_mpb030_e`, `_j`). PC: plugin checks 36/36, Clips and the X chooser
  (`x21_sync`).
- Host 0.5.7, plugin 0.3.0: ONLINE, Burnout Clips on its own clip server, servers.ini, the credits line (seen on the
  emulator, `emu_mpb030_i`). Package `out\releases\MP-B-0.3.0`, NRO SHA-256 `ca9179ffda68...`. Not run on a console.

## 2026-12-09 (later): MP-B-0.3.1 (multiplayer worktree, not committed)

- The owner's report on MP-B-0.3.0 as installed on the second Switch (hashes read over FTP: the package's). Details
  and what was tested where: [multiplayer-mp-b-031.md](multiplayer-mp-b-031.md).
- Reproduced on this revision: the Clips "gamertag has changed" popup on PC (`y01_clips`; gone in `y02_clips` and
  `y09_final_clips`); the ONLINE page taken for closed as it opened, on the emulator (`emu_mpb031_b`; gone from `_f`).
- The four online menus: PC logs `y07_flow`, `y08_flow`; emulator pictures `shots_mpb031_g`. Package
  `out\releases\MP-B-0.3.1`, NRO SHA-256 `aff405f0286b...`. Not run on a console.

## 2026-12-09 (evening): MP-B-0.3.2 (multiplayer worktree, not committed)

- The owner's eleven reports on MP-B-0.3.1: [multiplayer-mp-b-032.md](multiplayer-mp-b-032.md). Reproduced on PC on
  this revision: the online menu returning over the game's question box (`z01_tree`), the resumed lobby connection
  after a server change (`z10_switch`), Burnout Clips offline at its second opening (`z15_reconnect`). Each gone in
  `z08_items`, `z13_switch`, `z14_cycles`, `z16_reconnect`.
- Base port 524's pad-block rule let the block lapse under the port's pages once the game menu had reported a draw:
  the pages report their draws now.
- Package `out\releases\MP-B-0.3.2`, NRO SHA-256 `fadf35250937...`. Emulator pictures `shots_mpb032_a`. Not run on a
  console. Report 11 (takedown camera in a race) not done.

## 2026-12-11: MP-B-0.3.3 (multiplayer worktree, not committed): the base up to port 732

- Sync: see ultimate-sync.md. Host 0.5.10, plugin 0.3.3 (the 0.3.2 code, renamed).
- PC, this revision: plugin checks 36/36; Jukebox with two FLAC files (`s02_jukebox`: tags read, "Navigating" played,
  its page opened); every online menu item and the OPTIONS pages (`s03_items`); Burnout Clips twice (`s04_clips`).
- Emulator, guard build of this revision: both plugins, 4 custom songs, a FLAC decoded with 0 errors, ONLINE to Tally,
  the online menu, settings, OPTIONS, back (`emu_mpb033_b`); a race, guard 0 differences (`emu_mpb033_c`). The first
  run after the sync was slower to boot (`emu_mpb033_a`: the timed presses ran out on the start screen).

## 2026-12-13: MP-B-0.3.4, LTO + PGO at port 732, console fps (reproduced at this revision)

- **Builds.** Recording build (in place, LTO): the first link stopped with an internal compiler error in `lto1`,
  the retry linked (trap 10). Optimised round 1 from one session (a Lone Peak race), round 2 from three (plus an
  Angel Valley crash event and the start of a Sunshine Keys event). A second optimised build over a changed profile
  did nothing until the folder was cleaned (ninja does not track the `.gcda` files).
- **Console, with the owner's word, driven over the control link** (`<console-ip>`, 3 cores, started from the
  homebrew menu, 720p, the owner's clocks, ten-second windows of the game's log; timed presses, slow driving):
  Lone Peak race 60 fps in 26 of 28 windows (round 1); Sunshine Keys Eliminator mean 56 (round 1) and 57 (round 2),
  dips to 42; Angel Valley crash: approach 60, cars still crashing 21 to 25 then 23 to 27, pile at rest 39 to 42
  then 42 to 45.
- **Pile-up profile** (round 1, `banjo_cpu_profiler`, one 30 s block): game thread 100 % busy, render thread 93 %,
  about 2,000 draws a frame; MarkedDelta 6.8 %, `sub_8237A088` 6.8 %, `sub_8237D790` and `sub_8237D890` 3.2 % each,
  nothing else above 3 %. A lead for draw-path work, from one block.
- **My mistake, recorded:** a timed press loop kept pressing after the race had ended, left the game and started
  another homebrew program. The loop now checks the running program before every press and sends only throttle,
  brake and steering while driving.
- **Network:** started from a forwarder that grants four cores, the console's Wi-Fi link dropped as an event loaded
  (twice). With `four_core_mode = false` from the homebrew menu it held. Four-core speed was not measured.
- Package `out/releases/MP-B-0.3.4` (notes in `docs/multiplayer-mp-b-034.md`). Not committed.

- **Eternal City, Eliminator** (the same day, round 2, the same console and settings; the event is in the rank below the
  save's top rank): nine racing windows, mean 57.6 fps, lowest 52.5; render thread 5.9 to 10.6 ms, GPU 5.5 to 7.0 ms
  a frame, 560 to 920 draws a frame. The run ended after about 90 s (eliminated: slow timed-press driving).

## 2026-12-14: base ports 733-763, memory predictor, MP-B-0.3.5 (reproduced at this revision)

- Sync, rules, profile, checks and the console table: `docs/multiplayer-mp-b-035.md` and `docs/ultimate-sync.md`.
- **Memory predictor on Burnout:** recorder build `app/out/pc-census` (`-DRENUT_MISS_CENSUS=ON`, `CODEGEN=OFF`), three
  recordings in one run of a Sunshine Keys Traffic Attack. `miss_left.py`: thread 1 waits 2 %, thread 2 8 %,
  thread 6 2 %. The search left every thread out as "hardly waits" and kept 0 rules; with `--all-threads --earlier
  250` its first round (45 minutes) kept 10 rules for 0.55 % of the cycles, and was stopped there (11 rules in the
  `.part` file, used). The PC save does not reach a crash event, so no pile-up was recorded.
- **Console, optimised build of this tree against MP-B-0.3.4, 3 cores:** no measurable difference (the table in the
  notes page). One run each: not an A/B.


## 2026-12-15: the in-game updater (static work and host tests; not built into an NRO, not run)

- Code in `app/src/updater/`, guide in `docs/updater.md`. `BURNOUT_NX_VERSION` is now the NRO's version too (it was
  `0.0.1-dev`). Port 205's NRO reload is shared as `rex::kernel::xam::ReloadNroNow` (same statements, moved).
- **Run here (a Linux container, no game input, so no link of the program):** `tools/tests/updater_core_test.cpp`,
  110 checks pass with clang and with GCC's address and undefined-behaviour sanitisers; the four updater sources and
  `xam_info.cpp` pass devkitA64 GCC 15.2 `-fsyntax-only` against libnx's headers (the only error is spdlog's
  `tm_gmtoff`, in a header, with this ad-hoc command line); the popup drawn in all states at 720p and 1080p by
  `tools/tests/updater_popup_render.cpp`.
- **Read from GitHub the same day:** `releases/latest` of the repository answers 404 (every release is a prerelease,
  and the repository is private), which the updater takes as "no update" in silence.
- **Not done:** a Switch build, an emulator run, a console run. Open for the console: the TLS handshake with
  `api.github.com` and the asset host through the console's ssl service; the socket's 20 s timeouts under that
  service; renaming the running NRO on the card (exFAT and FAT32); `envSetNextLoad` from a forwarder; the Y button
  as F24 on the popup; the popup's look in the console's own font; that the main menu's screen id gates it as meant.

## 2026-12-17: base sync 9c65be3c to 14672d47 (ports 764-948), what came

Read before any file was changed. The fetched `main` (`1ad17ad0`) records ports 513 to 763 as taken (2026-12-09, 12-11 and
12-14 above). The 12-14 entry of `ultimate-sync.md` names `6e6a3cf0`, which is `9c65be3c` plus one commit of the
rebasing prompt only, so `9c65be3c` is a safe start. 17 commits, oldest first:

| Commit | What |
| --- | --- |
| `6e6a3cf0` | The rebasing prompt (already covered) |
| `a9af3967` | 764-765: game-code batch 4, polls without the wait layers |
| `225f7fa4` | 766: the LTO link after 764 |
| `67a15767` | 767-773: ReXGlue 0.15.0's fixes, game-code batch 5, the unbound Direct3D hook check |
| `a822b289` | 774-790: game code, the trail, the render thread round, fixes |
| `21f24c88` | 791: smaller trail tables |
| `82908e86` | 792-793: exact profile intervals, the trail judges itself |
| `f4ee8fea` | 794-795: the GPU round, three profile tools |
| `c9cc4171` | 796-901: tiled resolves, the trail cheaper, natives library, peer ports |
| `16a656e8` | 902: LSFG's GPU work |
| `e25bae25` | The natives library's own copies |
| `f0d4fb1a` | 903: LSFG docked copies |
| `8f48c3d5` | 904-905: shared D-form address, LSFG menu rows |
| `4b09b30e` | 906-907: game-code batch 8, Katamari's SDK natives |
| `906d6a25` | 908-909: the run-ahead helper, two fixes to 906 |
| `d800cb15` | 910-948: peer fixes, MAKO Scaler, uam patch 19 |
| `14672d47` | The sync prompt, `ult_port_sync.py --range` for every commit |

Steps they ask of this port: a full code generation from raw output (764, 768, 771, 778, 786, 789, 891, 904, 906); the uam
tool, then the shader package and DKSH cache (794, 861, 862, 890, 915, 916, 946); the `unhooked_d3d_check` line of the
code generation; a PC build with `RENUT_LATE_FORMS_CHECK=ON` and the poison run; `fixed_ctx_check.py` on every Switch
build and one `RENUT_FIXED_CTX_CHECK=ON` run; `rex::ppc::CallGuest` in this port's own guest calls; run-ahead and
trail rules made from this game's recordings; Katamari's `banjo_hot_opt.inc` and prefetch lists left out; a look at the
pictures for what is on by default. For the console, later: the trail, the run-ahead rules, the draw runs line.

## 2026-12-18: base sync to 14672d47, done and checked off the console

All 17 commits are in; the range, conflicts, keys, checks and the console list are in `ultimate-sync.md` (2026-12-18).
Two faults found by the checks and fixed:

- The car broke into black shapes after its first hit: `ssasr_native_gen.py` did not see `REX_STACK_FWD4` as a write
  (`sub_8216C000`). Found by halving the bulk copies. The guard had not reported it: that function's calls are in the
  "not comparable" count.
- 97 host functions entered the game without setting x27 (`fixed_ctx_check.py`): plain `extern "C"` declarations in
  `mp/burnout_online.cpp`. `REX_EXTERN` now. A host file of this port must never declare a game function by hand.

Traps: a fresh tree runs the post-codegen twice unless it is configured with `-DREXGLUE_AUTO_CODEGEN=OFF` (BUILDING.md);
`build_switch*.bat` leave `BUILD_DIR` set, so a `build_pc.bat` called after one in the same shell builds the Switch folder
and says it is done; in the emulator the event's Continue screen took button presses held 0.6 s, not `@6r` ones.
No console run was made, nothing was pushed, and no version was changed.

## 2026-12-18: first optimised build of 0.1.1 on the console

Profile from one console session of the recording build (a Traffic Attack with its replay, a crash event, a six-car race);
PGO + LTO build, 0 build errors. The owner played four events on it, all in handheld, 720p, 0 errors in the last log:

- Render thread 6.2 to 8.4 us a draw in the races, against about 11.3 for the everyday build (docked, other runs of the
  first event): about 40 % less. Not a same-scene A/B.
- Traffic Attack about 49 fps and a Motor City race about 57 (SMAA on); a preview lap 59.5 (lowest 10 s 56.9) and one more
  race 51.9 (lowest 40.9), render thread 8.1 ms a frame in both, GPU 13.9 and 15.5 ms.
- The GPU nearly fills the 16.7 ms in handheld. That it causes the dips is a guess: not tested. No docked run of this build
  yet.

Checked: the emulator and the console both load the player file correctly on this build. The file has three slots and the
cursor starts on the one saved last, so a lower rank on the screen can be another slot, not a lost career.

## 2026-12-19: the CONTROLS screens, per-player settings, the Options hotkey, the new icon (no NRO yet)

PC build and runs only. Seen in the running game: both ways in, both layouts, L / R, scrolling, a binding changed and
swapped, both sideways warnings (Cancel first), a two-button hotkey refused, the hotkey once per press (held 2.5 s),
players apart, settings kept over a restart, reset of one player. `player_controls_test`: all passed. The changed
sources compile for the Switch (objects only). Not tested: anything on a console or in split screen. The owner asked to
approve the pictures before any NRO is made.

Later the same day: the menus' buttons follow the bindings. PC runs ab2 (A and B swapped, LB on ZL) and ab3 (defaults):
CONTROLS, ACHIEVEMENTS, CONFIGURATION, MODS and the game's own prompts agree, accept and back as bound. Not driven: the
updater's window and the green menu. The owner approved the NRO build.

CONFIGURATION, the same day: `WrapLines` put everything left on its last line, so long descriptions ran off the screen; it
ends in "..." now and the panel's text is sized to fit. Each row has its effect on speed, the fastest and the best looking
choice and the default (`FindConfigInfo`: this game's shipped values, not the base menu's `default_choice`), and the last
row resets the page after a question. PC runs cfg1 and cfg2: five changed values reset and written. Not seen: the rows
only the Switch has (4-core mode, frame generation).

The optimised 0.1.1 NRO was built from this source (32 minutes, 0 errors) and packaged as `release-0.1.1`; the icon, the
title and the version were read back from the file. Next: the console checks, with the owner's word.

## 2026-12-19: 0.1.1 on the console (the owner's word), and CONFIGURATION > 360 ICONS

Console: V1, stock clocks, default settings. Reproduced on it: both CONTROLS routes (the owner opened the one from Pause),
the hotkey from the owner's controller (twice in a race, nothing in the menus), the page's reset (6 changed, written),
accept and back with A and B swapped, 360 ICONS on and off, the rows only the Switch has.

- **Docked, the scripted Traffic Attack, 10 s readings from the start line:** the first optimised build 49 to 60 fps, the one
  with the new menus 51 to 60; everyday builds of the day before 39 to 60. Render thread 6 to 7 us a draw, GPU about 8 ms.
- **Handheld, driven by the owner:** a Lone Peak race 23 to 51 fps, a crash event 18 to 55. The render thread took 7 to 18 ms
  and the GPU 11 to 23 ms of frames of 30 to 50 ms, and the game thread waited for neither: its own work is the limit in
  these events. That is the next place to look for speed.
- `burnout_360_icons` (default true): the prompts show the Xbox 360's buttons; false, the Switch's. The game's own menus follow
  at the next start (`kPatchVersion` 10). The CONTROLS screens always show the Switch's.
- Seen only on the console: its font is wider, and three titles on CONFIGURATION ended in "...". They may take three lines now.

## 2026-12-19: 0.1.1's shader cache for the web installer (the owner's request and word for the console)

- The console compiled the cache itself with the released NRO, from an empty file: 1,032 records, all 623 variants the list
  needs. The owner played a split screen race and a Crash Battle for it. Numbers, coverage and limits:
  docs/shader-variant-predictor-burnout.md, "The 0.1.1 cache".
- Fresh starts with only the release file's contents and the release's settings: a race and a crash event, 0 compiles.
- `tools/make_shader_cache.py` (new) packs it; the installer offers it when the release carries it for its exact NRO.
- The card had an old `deko3d_glsl.bin` that replaced the NRO's shaders. The first cache of the day was made with it and
  thrown away. The file was set aside on the card.
- The virtual pad can lose player 1 to a real controller in the middle of a run: look at a picture before trusting presses.

## 2026-12-28: base sync 14672d47 to f06d9eab (ports 949-2082), what came

Read before any file was changed. 14 commits, oldest first (2,621 files):

| Commit | What |
| --- | --- |
| `c3b6d22b` | 949-960, 971-973: uam's colour-output check, the draw thread's host code, Hydro Thunder's and Space Marine's fixes |
| `65840983` | 950 fix: `PrefetchLinesForWrite` |
| `7c023d2f` | 974: the raw rule of the machine copies and `REX_STACK_FWD4` (the fault this port reported) |
| `a362ebfb` | 975-976: game-code idea 6 off, its tool sees every call |
| `cbb77d8b` | 977-984: idea 6 on again, fixes for Ridge Racer 6, tools |
| `4618885d` | 985-987: Space Marine's pull request |
| `ed55b295`, `9cfd28dd`, `1eb9c2b5`, `bc830e30` | The profiler's clock and temperature sessions |
| `9c895ec8` | 988-2079: 28 released ports, no render thread (1800), the renderer's and the kernel's short ways, the menu's categories (1865, 2078), TAA (1866), CMAA2 (2060-2068), FSR 3.1 (1340-1346), mods folder (1950), code generation batches 9 and 10, uam |
| `1626d3d0` | 2080: the cycle counter's own call table |
| `f06d9eab` | 2081-2082: anti-aliasing of the whole picture, the profile check |

Steps they ask of this port:

- Code generation from the raw output, then the whole post-codegen pass (the generator, `post_codegen.py`, batches 8 and 9 and
  the copy tools changed); `copy_writeback_check.py` 0 (1240), `duplicate_hooks_test.py` (1244), `leftover_addresses.py` (1168),
  `data_code_ptrs.py` and `nonvolatile_clobber_scan.py` (1272, 1274), `abi_breakers.py` (1168), `list_pop.py` (2040).
- The renderer's source checks: `dead_way_test`, `windows_names_test`, `setting_scope_test`, `cold_callers.py`.
- uam, then the shader package, then the DKSH cache.
- `renut_direct` (1800): one run with `renut_direct_verify`; the console comparison is for later.
- The menu: every row still shows and saves; help texts for TAA, CMAA2 and FSR 3.1.
- Natives: `natives_find.py` and a count of each with `native_bench/cycles.py`; none goes in without the owner.
- For the optimised build, not now: `bulk_shard_map.py` before the training (1268).
- For the console, not now: `stall_loads.py --write` from a long profile (1555), `renut_direct` on and off.

What the sync's own checks found (each seen here, 2026-12-28):

- `XenosRecomp/shader_recompiler.cpp`: the merge left the `RENUT_RECOMP` block without its `#endif` (this port's own
  `POSITION1` block had stood there). `recomp_noop_jumps_test` and `translator_fetch_latch_test` found it. 1,319 sources
  were then checked for unequal `#if` and `#endif`: no other.
- `xam_net.cpp` (this port's own) did not mark the memory its receive calls write (port 1737): `export_cards_test`.
- `tools/batch9/cc23.py`, idea 5562: `_BOTH` could read each local's name in two ways, so a line that does not match took 2^n
  tries. One process ran for two hours on this game's code. `\w+` alone accepts the same text (20,000 made lines, old
  against new). For the base: any game with a long hand-over at a promoted tiny call meets it.
- The step's log is held back when it goes to a file: set `PYTHONUNBUFFERED=1` for a long run, and look at the
  processes' own time when it stands still. `RENUT_POST_FROM=N` goes on from step N on the tree that step N-1 left.
- `tools/cold_callers.py`: `Str` and `Bool` of the updater's `Json` call a `Find` that only shares a cold function's name.

**The PC build and its first runs** (reproduced on this tree).
- Five compile faults, all at the seams of the merge: the CONTROLS artwork's include folder (the base's port 1920 put the
  line inside a condition this port does not meet), `ctx.lr` in two log lines (it is a type of its own now), the FPS counter
  and 360 Icons rows (`RowChoices`; made with `PutRow` now) with the player number the default-button text needs, and the
  cube diagnostic's look-up (`PageMap::find` gives a pointer).
- `tools/batch9/p.py`, `small_callees`: a small callee was built into its callers without the register save and restore
  helpers it calls, because only members named `f_sub_...` were followed (n_8235B618, n_8235ADD0, n_8235B4A0 did not
  compile). It follows `f___save...` and `f___rest...` too now. `tools/batch9/cb.py`, idea 5422: a function without a
  declaration to put its own behind stopped the whole rule; that function is left out now (63 places in 29 copies). For the base.
- The first movie crashed the game on the PC, every time: `WriteI420` in `app/src/cpu/burnout_wmv_ffmpeg.cpp` had
  the base's `CopyPlane(base + planes[k], ...)` (port 1477) instead of `Host(base, planes[k])`. Windows maps the guest's
  0xE0000000 view one page higher, so every picture was written 4 KB too low, over the player's own objects. Found with a
  write breakpoint on the overwritten word. The Switch has no such offset. The base's `katamari_wmv_ffmpeg.cpp` has
  the fault in all four of its plane copies: for the base.
- After it: the start movies play (81, 122 and 118 frames, all decoded, as before the sync), then menus, car select and a
  Traffic Attack with a crash: no error in the log, and the pictures are those of the version before (the bright rim of
  the right mirror is in both).

**The guard build's crash (2026-12-29, reproduced and found on this tree).** The first guard build stopped in the emulator 25 to
42 s after the start, on the game's own thread, at the first frames. Without the machine copies it ran; halving the list of 242
(`banjo_cpu_native_off_ranges`) left one, `8211FA28`, the game's frame function, and with that one alone it stops. The crash
report's registers name the cause: the first argument of `sub_82103D98` was 0. The call came through `rex_call_target_kept`
(batch 9, idea 530), a stub that takes the guest registers' address from x27. x27 holds it only with `RENUT_FIXED_CTX`; the
guard build has that off, because the guard runs a copy on other registers. The everyday build has it on and is not touched by
this. Two more stubs had the same line (ideas 3505 and 2030). All three ask for `RENUT_FIXED_CTX` now. For the base.

**The console, first runs of the synced everyday build** (V1, docked, CPU 1020, GPU 768, memory 1600 MHz, the forwarder's four cores; the owner's word of 2026-12-29).
Start movie, title, save list, main menu, World Tour, car select, Road Rage, a race with crashes, its replay and results, the
pause menu and a crash event: the pictures are right and the log has no error of the game or the renderer.
`renut_direct` on / off / on, a run each, the crash event "Dock Fight" in Motor City, throttle held from the start:

| Scene | on | off | on |
| --- | --- | --- | --- |
| Standing still, 1,724 draws | 53.5 | 60.0 | 54.2 |
| After the impact, 10 s windows | 43.3 to 45.6 | 56.0 to 58.8 | 41.1 to 43.2 |

It is off by default in this port now.

**The CONTROLS screens' font.** Ten error lines at each start of the console, none before the sync: their ten sizes were made from the
base's packed Roboto (port 1920). `game_menu.cpp` unpacks it first now.

## 2026-12-29: speed on three cores, the live icons (console V1, docked, stock clocks, the owner's word of 2026-12-29)

All of it started from the launcher: three cores (`process cores 3 (mask 0x7)`), and the network stayed up. The everyday build
without PGO. Reproduced on this tree.

| Scene | Result |
| --- | --- |
| Road Rage race, one player | 60 fps |
| Crash event "Dock Fight", `renut_direct` off | 60.0 fps standing and after the impact |
| The same with `renut_direct` on | 46.8 standing, 37.9 to 42.4 after the impact |
| Split-screen Road Rage, both cars driven by the game's AI, hard rivals | 21.6 to 25.5 fps in 10 s windows, 3,200 to 4,300 draws |

- Split screen: the game's own thread is the limit (87 % of a core, 37.5 ms a frame; 6 % waiting). The render thread takes 21 ms, the
  mixer's thread 70 % of a core: `sub_8256D640` 53 % of that thread, `sub_82582E28` 18 %, `sub_8256B018` 11 %.
- `switch_thread_cores = "Main XThread=0x4,Audio Worker=0x1,XMA Decoder=0x3"` in split screen: 23.3 fps with it and without it. Dropped.
- In-run A/B in split screen, 11 and 12 windows: the run-ahead rules (660) main thread +2.8 % +-3.9, the reset guard's helper (690)
  +2.8 % +-3.7: no gain shown for either, none lost beyond the spread.
- `trail_add.py` on the split-screen samples: 109 loads on trial (6.9 % of the main thread waited at loads without a rule). In-run A/B
  688, 10 windows a run: main thread -2.7 % +-1.9 in the first run, +3.5 % +-2.9 in the second. No gain: taken out (`--settle no`).
- The generated code was then made anew from the executable, because it had been processed over and over since the sync.
- The crash event's end camera shows blocky edges round the fence and the pole. 0.1.1 shows them in the same event: not from the sync.

**Live icons.** 360 ICONS and XBOX BUTTON LAYOUT switched there and back with the game running: the prompts of the main menu, Driver
Details, World Tour, car select and the pause menu follow at once, with `renut_direct` off and (360 ICONS alone) on.
One rebound button (Crashbreaker on Y: "Back" shows Y) and RESET TO DEFAULTS (B again) show at once too.

## 2026-12-29: PR-0.2.0, the test version of 0.2.0 (PGO + LTO; reproduced on this tree unless said otherwise)

Source: `claude/speed-0.2.0` at `a0048165`, built from a frozen copy on a second PC (its build report is quoted: 33,357 functions in 94
sources, 0 without a matching profile; `fixed_ctx_check` 0 findings). NRO SHA-256 `5389140A...`.

- Guard build of the same source in the emulator, 480 s (boot, menus, a race, a crash, its replay): 2,115,542 calls compared, 2,280,912
  not comparable, 0 differences, 9 differed once and not when repeated; 176 of 242 copies reached; 14,545,995 stack forwards checked,
  0 differences. The pictures are right.
- Training on the console (V1, docked, three cores), 25 minutes with the Agent control mod: split-screen Road Rage twice, a one-player
  Road Rage and a six-car race with their replays, a crash event with its replay, the menus.
- The console with the finished build, three cores, stock clocks:

| Scene | Before (no PGO) | PR-0.2.0 |
| --- | --- | --- |
| Split-screen Road Rage, the same city, 3,650 to 3,730 draws | 23.1 and 24.4 fps, render 24.2 and 23.2 ms | 26.1 fps, render 17.8 ms |
| Crash event "Dock Fight" | 60.0 | 60.0 standing, 56.6 to 60.0 in 10 s windows after the impact |
| Race, six cars | 60 | 60 (56.8 in the window the race loads in) |

- One session of 28 minutes: a race, its replay and results, 360 ICONS off and on, split screen (Road Rage twice, a race, Traffic
  Attack). No crash; the log's one error is the placeholder `deko3d_glsl.bin`, as before.
- The save compared with the copy made before the night: only player slot 2 (the test profile) and the file's header differ.
- Not run with it: handheld, online play, custom songs, four cores.

## 2026-12-29: the new menus (branch `claude/revenge-menus`; reproduced on this tree, no console run yet)

All fifteen pages and the update popups are drawn in the game's own look by `app/src/burnout_menu_style.*`, with art decoded from the
player's files while the game runs. How the game's menus move, and where the rank is read, is in `docs/burnout-notes.md`.

- PC build, looked at in 1280x720 and 1920x1080 against the owner's designs: every page, the notices, the update popups (offer,
  downloading, failed), Controls with a setting on, a moved button, the warning, the change-a-button popup and the reset. Not looked at:
  the change-the-hotkey popup in 1920x1080, Options with a server connected, the update popup's own choices.
- No mods installed, and a page opened before a player file is loaded: right after two fixes (the prompt offered Select with nothing to
  select; the badge showed Harmless before the main menu had come up).
- Opened from the pause menu in a split-screen race and from Driver Details > Settings: Back returns to the same row. The art is freed when
  a race starts and when a pause page closes (5,168 KB and what a page adds; 74 ms to load on the PC).
- Switch guard build in the emulator: the art loads, Options, Jukebox, Mods, Configuration, Achievements, Controls and the online settings
  are drawn right. A test key A is Back there and B is Select: the build swaps them.
- `plugins` test after the interface's new fields: 33 passed, 0 failed (PC part). Both plugins also build for the Switch.
- `tools/tests/updater_popup_render.cpp` does not compile: `updater_popup.cpp` includes an SDK header since 2026-12-19. Not repaired.
- For the console only: the look on the handheld screen, the cost of the movie behind the pages, the time the art takes to load, memory.
- Switch guard build of `20f87149` in the emulator: Online Play and the mod notice are drawn right, no badge before a player file is
  loaded. A run of 430 s to a Traffic Attack (no crash in it; the car stood still for most of the event): 2,035,772 calls compared,
  0 differences, 10 differed once and not when repeated; 13,130,548 stack forwards checked, 0 differences; the pictures are right.

## 2026-12-29, afternoon: clips, LOCALHOST and the last menu points (PC build, reproduced on this tree)

- SAVE CLIP crashed the game. Fixed by naming setjmp and longjmp to the generator (`docs/burnout-notes.md`); the code was generated anew
  with the whole `post_codegen.py`. A clip is saved ("Clip Saved"). Releases built before this have the same setting missing; not tried there.
- LOCALHOST: a clip saved from a replay, shared (181,374 and 12,544 bytes), listed under My Shared Clips, downloaded and played to its end,
  and still there after a restart. A room hosted while LOCALHOST runs uses the same server; closing the room leaves LOCALHOST on (its three
  ports stay open); Stop Server closes them. `room_test`: all checks passed, with 64 clips stored. Not tried: Stop Server while a room is
  hosted, starting LOCALHOST while an ordinary room is hosted, two consoles.
- World Tour's X opens Burnout Clips. Rumble is a setting of Controls. The Elite badge follows the owner's picture; its word was seen only
  by writing rank 11 into a running game.
- `BURNOUT_TEST_PAGES` (on by default) builds the settings that open a page by themselves for tests. A player build is configured with
  `-DBURNOUT_TEST_PAGES=OFF`; `tools/make_release.ps1` refuses a `playable` package without it.
- Known: a clip's small picture is black. `f3_resolve_lock_readback = true` (PC run clip12) does not change it.
- Switch guard build of `5ecde204` in the emulator: Options, Configuration and the clip server are drawn right. A run of 480 s to a Traffic
  Attack with a crash: 1,547,023 calls compared, 0 differences, 1 differed once and not when repeated; 7,812,552 stack forwards checked,
  0 differences; the pictures are right.
- Two runs before it froze at the title screen (0x9) with `renut_direct_verify = true` in the settings file, as run `sync2082_g` had on the
  sync branch; one run with that setting passed. With `renut_direct = false`, the Switch default, none froze. The cause is not known.
- The everyday build with `-DBURNOUT_TEST_PAGES=OFF` is packed as a local test package. Not run on a console yet.

## 2026-12-29, 15:25: split screen ran too fast (owner's report, every build including 0.1.1)

- Reproduced on the PC: the game's clock ran 2.00 times real time in a split-screen race at 60 fps and 1.00 at 24 fps. Cause and fix are in
  `docs/burnout-notes.md`, "The game's time steps".
- After the fix, PC, split-screen race with the clock against real time for 25 to 30 s each: 1.00 at 60 fps (a crash included), 40 fps
  and 24 fps. In the 40 fps run the clock fell behind once, for about 2 s, while the PC held single frames for up to 0.6 s: a frame gets
  at most four steps, as in single player.
- A single player's crash has the same fault (2.00 at 60 fps). Not changed: it is the owner's choice.
- The console's own numbers explain the report: the owner's split-screen session of 14:51 (PR-0.2.0, three cores, two controllers signed in)
  ran at 58 to 60 fps for most of the race, so at almost 2 times the speed. Earlier sessions at 21 to 42 fps were up to 1.4 times too fast.
- The menus' and displays' clock (the timer at 0x8284663C) keeps real time in split screen too, at 24 and at 60 fps. The menu movies advance
  by a fixed 1/60 s a drawn frame, in single player as in split screen; the fix does not touch that.
- Switch guard build of `9fd90408` in the emulator, 480 s to a Traffic Attack: 1,714,092 calls compared, 0 differences, 5 differed once and
  not when repeated; 11,044,757 stack forwards checked, 0 differences; 0 errors; the pictures are right. Split screen was not in it.
- The fixed build is packed as a local test package.
- **Measured on the console the same afternoon** (V1, docked, CPU 1020, GPU 768, memory 1600 MHz; both cars driven by the agent mod's AI; the
  game's clock at 0x82AB6FA4 read every 3 s over the network for about 60 s of the event):

  | Build | Event | Cores | Frame rate | Game time to real time |
  | --- | --- | --- | --- | --- |
  | PR-0.2.0 (PGO), no fix | Road Rage | 3 | 28 to 39 | 1.065 (0.83 to 1.37 between readings) |
  | PR-0.2.0 (PGO), no fix | race | 3 | 31 to 35 | 1.120 (0.95 to 1.39) |
  | `9fd90408` (no PGO) | Road Rage | 3 | 20 to 29 | 1.000 |
  | `9fd90408` (no PGO), 360 lines | race | 3 | 30 to 40 | 0.997 |
  | `9fd90408` (no PGO), 360 lines | race | 4 | 29 to 42 | 1.003 |

  The two builds differ in speed, so the table says nothing about frame rates; the last column is the point. No console run with the fix
  reached 60 fps in split screen, so that case rests on the PC runs. The four-core run kept its network link this time.
- Driving trap: the console's virtual controller had stopped working (neither HOME nor B arrived) after two real controllers had been used.
  `detachController` followed by a wait of 3 s brought it back, as player 2; the agent mod's player 2 then has to lead the menus.
- LOCALHOST refuses to stop while a room is open on it, with its message, and stays up (PC).
- **The update popup showed the game's own main menu through itself** (its rows over the ticker, its prompts over the game's). It now counts as a
  page that covers the menus (`updater::Covering`), so they are not drawn under it. Seen right on the PC and,
  with the preview offer and real buttons (up, down, INSTALL + KEEP BACKUP, close), on the console.
- **The new menus on the console** (`9fd90408`, docked, 720 lines, three cores): Online Play, online settings, network diagnostics, options, Mods,
  Configuration, Achievements, Controls, Clip Server, Jukebox and the update popup are drawn right, with the Switch's button icons and the test
  profile's rank; 0 errors in the log besides the empty shader package that lies there on purpose. Not seen there: the online main menu,
  Available games and the two notices.
- Known limit, older than the menus: X CHANGE CLIP SERVER counts controller 1's presses only (`FirstControllerXPresses`), so it does nothing for
  a player who started the game with controller 2.

## 2026-12-29, evening: the reflections on the console, the last menus, and the training for 0.2.0

- **Reflections drawn in turns** (`burnout_reflection_faces`, 2 of the 6 sides a frame), on the console with an everyday build of the same change
  (V1, docked, three cores, 720 lines), 2 sides against 6 in the same run (`banjo_renut_ab_target = 100001`):

  | Where | Frame rate, 2 / 6 sides | Game thread | Render thread |
  | --- | --- | --- | --- |
  | Split-screen Road Rage, AI driving, 6 windows | 26.8 / 25.5 | -5.0 % (+-3.1) | 18.7 / 20.8 ms |
  | A race with its pause menu, single player, 4 windows | 60 / 60 | -6 to -11 % | -17 to -18 % |
  | A crash event, single player, 6 windows | 58 to 60 / 58 to 60 | -3 to -19 % | -7 to -30 % |

  The garage, the race, the crash, its replay view and both split-screen halves look right. A split-screen race was not compared.
- **A saved clip with the reflections** (PC build of `8594fea3`, code generated anew, "17169 unread and left out"): it plays to its end, right.
- **The menus not seen on the console before** (`46f9e921`): the online main menu, Available games (no game listed), Options (online), the mod
  notice, both Controls pages, and Mods, Configuration, Achievements and Controls opened from a race's pause menu, with Back returning to
  the right row. All drawn right. Still not seen there: the notice page ("XBOX LIVE", the reset question).
- Going online logs two `Unimplemented XLIVEBASE message 00050079` lines. Not examined.
- **Training** with the recording build of `8594fea3` (three cores, no A/B): split-screen Road Rage, single-player Road Rage, a full race with
  its replay, a crash event, the menus; a second recording of a split-screen race. The game's clock against real time in split screen:
  0.997 (277 s) and 0.999 (209 s).
- **Generated code differs between two PCs** for the same commit: 43 of 699 files (stamps, `banjo_hot_cold.h`, 10 bulk files, 17 copies).
  `banjo_hot_cold.h` comes from the local `pgo-inplace` profile; whether the others do too is not proven. Recording and use builds must come from
  one tree.
- **0.1.1's shader cache in this version** (counted from the files, not started on a console that way): the tag `uam110-sw8-bnx7` and the pipeline
  list's version 9 are unchanged, so it is read. Its list needs 623 variants, of which 582 are found (0.1.1 itself showed 34 as missing that
  were there, with vertex layout constants). Of those 582 only 118 have the machine code this version's uam makes: the rest is
  the older, longer code, which stays in use because the tag did not change. No game shader uses dFdy (uam patch 17).

## 2026-12-29, night: the final 0.2.0 on the console

Reproduced with the optimised NRO `FB40F98F...` of `8594fea3` (V1, docked, three cores, 720 lines). No source change after the training.

- **Speed, new shader cache, 0 compiles** (10 s windows while driving): a single-player race 60 fps; a crash event 59 to 60; split-screen Road Rage 31 to
  47; a split-screen race 39 to 60. The game's clock against real time in split screen: 0.999 and 0.999. While the cache was being made: 0.999 and 1.000.
- One split-screen race before that gave 0.980, with two readings of 0.76 and 0.67 about 3 s apart. The cause was not found; four later
  split-screen runs did not show it.
- Errors: only the line for the empty shader package that lies there on purpose.
- Mods, Configuration, Achievements and Controls from Driver Details are drawn right, and Back returns to the right row.
- The shader cache: `docs/shader-variant-predictor-burnout.md`, "The 0.2.0 cache".
- **Guard build of the final source `8594fea3`** (reflections at 2 of 6 sides) in the emulator, 480 s: start, menus, a Traffic Attack with crashes.
  1,674,806 calls compared, 0 differences (3 differed once and not when repeated), 1,732,395 not comparable; 177 of 242 copies reached;
  8,669,512 stack forwards checked, 0 differences; no error; the pictures are right. Split screen is not on that route.
- The 275 counted natives stay out of 0.2.0: the gain is too small (the coordinator's call, on the counts in `burnout-notes.md`). They can be
  taken up again if a console profile shows one of them with real time.
- Not run: a race with 0.1.1's cache.
