# Burnout Revenge port

Target: title 454107DC, Windows Vulkan reference followed by native deko3d on Nintendo Switch. This is work in progress; no boot or gameplay has been verified yet.

## Decisions and constraints

- Started from a filesystem copy of the ultimate base, with a new Git repository and no inherited history. The base, installer template and method documentation remain read-only.
- Keep the internal CMake/codegen project name `renut`; the public app and SD folder will be `burnout-nx`.
- Game files, image dumps, generated code, shader packages, build products and profiles are local inputs/outputs, excluded from Git.
- No console contact or runs without the owner's explicit word. Switch PGO is also deferred until explicitly requested. No subagents, downloads, pushes or system changes.
- Deadline extended by the active goal: 2026-11-23 23:59 CST (2026-11-24 05:59 UTC).
- Katamari's hooks, function lists, register-diet exception lists and game-specific settings require removal before Burnout generation. No hand natives without qualifying console samples.
- Preserve base defaults except where Burnout evidence justifies a change. Picture-changing alternatives are separate configurations. Console-slower paths remain off.
- The supplied method directory is nested one extra level on disk: `renut-nx-master/renut-nx-master/docs`.
- Existing `burnout` emulator data directory must be inspected and preserved before setup. The working parent profile must remain unchanged.
- No global Git identity is configured. An unrelated project's identity is insufficient evidence for the owner's GitHub noreply address; defer commits until a trustworthy local identity is found, while continuing implementation.

## Executable inspection

The supplied directory is an extracted disc tree, not an STFS package. `tools/xex_info.py` reports:

| Field | Value |
|---|---|
| Title ID | 454107DC |
| Media ID | 223759FA |
| Executable version | 0.0.0.4 |
| Original PE | Burnout4_External.pe |
| Load address | 0x82000000 |
| Entry point | 0x825B0500 |
| Image size | 0x00DA0000 |
| Static XDK libraries | 2.0.2417.0 |
| Kernel imports | xam.xex and xboxkrnl.exe 2.0.2417.0 |
| Updates / DLC supplied | None |

This XDK predates Katamari's 5632. Its hook addresses and device offsets cannot be carried across. No performance claims have been made.

## Validation

Pending: generation, calling-convention entry/exit census, static gap and switch audits, PC boot, gameplay, renderer census, shader inventory, Switch builds, Ryujinx guards and captures, console validation.

## Credits

Renut's renderer (reNut/masterspike52, reused with permission), ReXGlue and Xenia, the ultimate base and every source port listed in its README, THIRD_PARTY_NOTICES.md and ultimate-fixes.md, renut-nx, sa2-nx, NetherSX2_nx, battd_nx, bejeweled3-nx and the Zuma ports. Existing licences remain in place; port source uses GPL-3.0 where applicable.
## Calling-convention audit, first raw generation

Entry census: 14,730 functions, 4,460 pointer-reached; no pointer-reached
entry reads of v0 or v32-v63. Exit census: 6,234 indirect-call sites,
33 flagged; vector hits present. Full per-site inspection is pending.
Use SASRT_REG_LIVENESS_EXIT_ABI=0 and SASRT_REG_LIVENESS_HOOKS_ABI=0
for post-codegen/copies; tools/post_codegen.py defaults both conservatively
and pc_env.bat sets both explicitly. No machine copies enabled yet.
Raw reports are retained under ignored out/cc-*-raw.log.

The audit above is superseded by the corrected post-discovery audit:
14,803 functions; entry requirement still none (4,462 pointer-reached).
All 33 original exit sites and their reachable reads were inspected. The
analysis lacked fres/frsqrte def-use, non-128 vlogefp's pure destination,
and hinted dcbt's zero-RA rule. Corrected masks were checked directly.
The rerun leaves four sites of 6,250, all reaching twi 31,r0,22 at
8238C1EC or 825B6474. Both generated bodies call ppc_trap(ctx,base,22)
unconditionally and never read r0. Therefore EXIT_ABI=1 and HOOKS_ABI=1
are now permitted for machine-copy analysis. BANJO_DEAD_DEFS_NO_ABI=1
remains conservative for the separate dead-definition pass. Runtime guard
and poison validation are still required before copies are enabled.

## Initial shader census

The decrypted executable contains 131 valid version-0x0E containers
(67 vertex, 64 pixel occurrences), deduplicated to 119 original containers.
No version-0x11 magic was found. The dump tool now mirrors the translator's
existing IsContainer0E bounds check and retains the original bytes/hash;
conversion belongs to XenosRecomp after hashing. External asset and runtime
inventories remain pending. These counts establish neither complete coverage
nor successful shader compilation.

The subsequent bounded-memory scan covered 802 non-XEX files, 3,838,051,711
bytes. Ten occurrences (nine unique) were found in graphics/lion*.obj,
bringing the combined original-container set to 128. The report is ignored
out/burnout-shader-assets.csv. This detects plain containers at arbitrary
alignment; compressed containers or run-time compilation still require
loader analysis and runtime capture. No shader translation is validated yet.

Python xxhash is absent on this host. tools/build_python_xxhash.bat builds
the vendored xxHash into ignored out/python; xxhash_compat supplies the two
XXH3 APIs needed by dump/number tools. Empty-string and abc known vectors passed.

## Static discovery and jump tables

Pointer fixpoint added 39 complete functions; gap sweep added 35, each with
listing and reference evidence in app/overrides.toml and ignored out/ reports.
Both reached a fixpoint. switch_check reports 0 truncated, wrong-target,
missed or odd-shape tables. Its three unknown bounds were inspected in PPC:

- 8236B374: cmplwi r10,4 / bgt at B358/B35C bounds the five-entry table.
- 8250BA38: r19 is r6-11, bounded unsigned <=20 at 8250B694/B698 before
  the first dispatch at B6B0; the second dispatch uses the unchanged r19.
  Twenty-one entries are generated for each dispatch.
- 825A3C28: cmplwi r11,7 / bgt at 3BF4/3BFC bounds the eight-entry
  halfword table. r11 is copied through a full-width mask before indexing.

No switch override was needed. Runtime coverage remains unverified.


## First PC boot (2026-11-22, the SDK's emulated GPU as the diagnostic)

Run as `tools/run_pc_shots.ps1` (or `run_pc.ps1 -Visible`) with `--banjo_renderer=emulated --gpu_plugin=xenos`; both
keys are needed. BANJO_RENUT_RENDERER=ON, BURNOUT_RENUT_HOOKS=OFF: Renut's sources are compiled, no guest function is
overridden. Verified so far: intro videos, the attract video inside the game's frame composite, audio, the Save/Load
prompt with a 3D background, scripted pad input (`--input_script`). Not verified: gameplay, Renut, anything on Switch.

Fixes this needed, each recorded in burnout-progress.md: stale `banjo_hand_*` rows; the renderer sources the app
needs to link; a SPIR-V capable DXC library (RenderDoc's, `tools/setup_local_dxc.ps1`, `tools/dxc_spirv_api.py`);
POSITION1 as an interpolator in XenosRecomp; `XHostThread::Execute` seeding the FP control word (the audio callback
crash, x86 only).

## Direct3D census, static part (2026-11-22, `tools/burnout_d3d_census.py`, reports under ignored `out/d3d_census`)

No reference tree (N&B's or Katamari's generated code and image) is on this PC, so the signature and state-table
matchers of the base cannot run. What the image itself shows:

- **State tables** ({getter, setter, default}, 12 bytes each): render states at **0x82699330, 97 records**; sampler
  states at **0x826997C0, 20 records**. Renut's tables are N&B's 101 / 20. By defaults and order: records 0-9 are the
  generic stubs in both; 10-56 pair one to one (ZEnable .. ColorWriteEnable3); Burnout has ONE EXTRA record among
  57-60 (defaults 0, 1, 1.0, 1.0 against N&B's TessellationMode 0, Min / MaxTessellationLevel 1.0, 1.0: which one is
  extra needs its setter read); from there Burnout's index is N&B's + 1 through PresentImmediateThreshold (N&B 95,
  Burnout 96); N&B's HiZEnable, HiZWriteEnable, LastPixel, LineWidth and Buffer2Frames (96-100) do not exist in XDK
  2.0.2417. The setters have no direct callers outside the library: the game reaches them through the device's call
  tables.
- **Entry points**: 141 functions between 0x82370258 and 0x8239FDF0 are called from outside that range; the Direct3D
  device functions sit in 0x82379F58-0x82389278. Identified by reading: SetTexture `sub_82380388` (153 callers; r4
  sampler, r5 texture), SetIndices `sub_8237D890`, SetStreamSource `sub_8237D790` (r4 stream, r5 buffer, r6 offset,
  r7 stride), CreateVertexDeclaration `sub_8237A9B0`, CreatePixelShader `sub_8237AB60`, CreateVertexShader
  `sub_8237AC50` (a 592-byte object), Swap `sub_82388B58` (the only VdSwap caller).
- **Device layout**, Katamari's offset (what the base's Renut is written at) against Burnout's, from those functions:

  | Field | Katamari | Burnout | Delta |
  |---|---|---|---|
  | m_Constants.TextureFetch | 0x480 | 0x480 | 0 |
  | fence tag | 0x2A9C | 0x289C | -0x200 |
  | DepthControl (control packet) | 0x2934 | 0x2D74 | +0x440 |
  | ModeControl | 0x2948 | 0x2D88 | +0x440 |
  | ZEnable shadow | 0x2E5C | 0x2EC4 | +104 |
  | sampler max / min mip bytes | 0x2EA6 / 0x2EC0 | 0x2F0E / 0x2F28 | +104 |
  | IndexBuffer | 0x308C | 0x30F4 | +104 |
  | DepthStencil | 0x30A0 | 0x3108 | +104 |
  | StreamSources | 0x30A4, 4 bytes each | 0x310C, EIGHT bytes each {offset, buffer} | +104, other shape |
  | StreamStrides | 0x30E8 | 0x3190 | +168 |
  | Textures | 0x30F8 | 0x31A0 | +168 |
  | dirty tags (D3DTAGCOLLECTION) | words at +16 / +24 / +32 | fetch constants at +32, states at +40 and +48, other bit numbers | other shape |

  So this XDK is not a shifted N&B: the packets and the fences are in another order, the stream table has another
  record, and the dirty-tag collection has other words and bits. Renut's setters, its tag (mark) code and its
  device-image compare all carry N&B's shape. Mapping it is field by field and, for the tags and streams, code, not
  constants. Nothing of Katamari's layout is carried over. BURNOUT_RENUT_HOOKS stays OFF until this is complete.

### Render-state pairing and the layout it gives (2026-11-22, `out/d3d_census/state_setters.txt`)

Each setter's device loads and stores, read from the image and set beside Renut's native setter for the same state
(`d3d/d3d_native_state.cpp`, at Katamari's offsets):

- **Index map**: N&B states 10-56 are Burnout's 10-56; **Burnout's 57 is the extra state** (its setter
  `sub_8237C380` only stores the value into four words at +12124..+12136; default 0; no Renut counterpart, leave the
  game's own function); N&B 57-95 are Burnout's 58-96 (58 TessellationMode: a two-bit field of +11704; 59 / 60 the
  two tessellation levels at +11712 / +11708; 61-76 Wrap0-15 in +11628 / +11632; 77 ViewportEnable; 78-81
  HighPrecisionBlendEnable0-3; 82 HalfPixelOffset; 83 PrimitiveResetEnable; 84 PrimitiveResetIndex; 85 / 86
  AlphaToMask; 87-90 guard and discard bands; 91-94 HiStencil; 95 PresentInterval at +13788; 96
  PresentImmediateThreshold).
- **Register packets: Katamari + 0x440, uniformly.** ColorMask 0x28DC -> 0x2D1C, BlendFactor 0x28E0.. -> 0x2D20..,
  DepthControl 0x2934 -> 0x2D74, BlendControl0 0x2938 -> 0x2D78, ColorControl 0x293C -> 0x2D7C, HiControl 0x2940 ->
  0x2D80, ClipControl 0x2944 -> 0x2D84, ModeControl 0x2948 -> 0x2D88, BlendControl1-3 0x2958.. -> 0x2D98.. Twenty-odd
  setters agree, none disagrees. What fills the 0x400 bytes in front of them is not read yet (the state call tables
  are a candidate: 2 x 97 + 2 x 20 pointers are 936 bytes; N&B keeps its tables at 0x40-0x408).
- **Private render-state shadows: Katamari + 104.** ScissorTestEnable 0x2E48 -> 0x2EB0, ColorWriteEnable[4] 0x2E4C
  -> 0x2EB4, ZEnable 0x2E5C -> 0x2EC4, StencilEnable 0x2E60 -> 0x2EC8, PointSpriteEnable 0x2E64 -> 0x2ECC, PointSize /
  Min / Max 0x2E6C.. -> 0x2ED4.., the sampler byte arrays, IndexBuffer, RenderTargets[4] 0x3090 -> 0x30F8, DepthStencil.
  After the extra state's four words: ViewportEnable shadow +12140, HighPrecisionBlend[4] 0x2EF4 -> 0x2F70 (+124).
- **Exceptions, each its own place**: the blend state and flags 0x2E40 / 0x2E44 -> 0x2CB8 / 0x2CBC (in front of the
  packets); PresentInterval 0x3504 -> 0x35DC; the fences 0x2A9C -> 0x289C.

Sampler setters 4, 5, 8-13 touch +12020, +12046, +12072, +12098 (the per-sampler byte arrays, 26 bytes each); the
rest write only the fetch constants at 0x480 + 24 * sampler, as N&B's do.

### What Renut needs from this game, restated after reading its hook list (2026-11-22)

Renut does not patch the game's Direct3D: it REPLACES it (CreateDevice, InitializeApiState, the ring, every setter,
draw, resource and shader function are its own, 361 hooks), and keeps its own device image in guest memory. So the
XDK's private layout matters only where code that is NOT replaced reads the device or a resource:

1. **The entry points and their arguments**: every Direct3D function the game calls must be hooked or proven
   harmless. 141 functions of 0x82370258-0x8239FDF0 have callers outside; 31 are named so far
   (`tools/renut_hook_map_burnout.txt`). SetVertexShaderConstantF / SetPixelShaderConstantF are real functions in this
   XDK (`sub_8237A088`, 38 callers; `sub_8237A1D0`), not header inlines: hookable.
2. **The state call tables, which the game's inline SetRenderState / SetSamplerState / GetRenderState read**:
   D3D_InitializeApiState is `sub_8238CF38`. It fills SetRenderStateCall at device **+0x60** [97], SetSamplerStateCall
   at +0x1E4 [20], GetRenderStateCall at +0x234 [97], GetSamplerStateCall at +0x3B8 [20], ending at 0x408. N&B's are
   +0x40 [101], +0x1D4, +0x224, +0x3B8, ending at the same 0x408 (four states fewer, eight tag words more). **From
   0x408 on the public part is where N&B's is** (TextureFetch 0x480, vertex constants 0x780). Renut's device image
   must carry the tables at Burnout's offsets and in Burnout's index order.
3. **Resource headers the game or the statically linked XGraphics build themselves**: SetTexture reads the texture's
   six format words from **+16** of the D3DBaseTexture (N&B: +28, after Identifier, BaseFlush and MipFlush, which
   this XDK does not have). Reference count at +4, fence at +8 as N&B. A vertex shader object is 592 bytes of header
   before its function (`sub_8237AC50`), a pixel shader 52. Each resource type's layout needs the same check before
   its hooks are bound.
4. Everything else (packets, private shadows, the dirty tags, the ring fields) is Renut's own once every function
   that touches it is replaced. The tables above record where Burnout keeps them only as evidence for pairing the
   functions.

Order of work that follows: finish naming the 141 entry points; write `tools/renut_hook_map_burnout.txt` in full;
check each hooked function's argument registers against Renut's handler; move Renut's call-table offsets and state
index map to this game's; adapt the resource-header readers; then bind hooks group by group on the PC (Vulkan),
comparing with the emulated GPU's capture of the same moment.

## CPU side on the PC (2026-11-22, emulated GPU; none of this is a console measurement)

- **Self-checks of the generated code** in a 420 s run through the menus and a Traffic Attack event: 2.27 billion
  flush-mode checks proven redundant, 254 million loads folded to read-only constants, 20 million critical-section
  owners, 28 million stack forwards: 0 differences. On the emulated path the report needs the thread added to
  `banjo_codegen_checks.cpp` (the renderers' 10 s reports do not run there).
- **CG-13 census** (`tools/cg13_census.ps1 -Extra "--banjo_renderer=emulated --gpu_plugin=xenos"`): 23 of 41 windows
  met denormals, up to 520 FPU-mode regions and 109 cold paths a second. Sites (function, share of the listed
  switches): sub_82357D08 29 %, sub_82576C10 25 % (audio), sub_8234E778 4 %, sub_82564F60 and sub_82573C50 4 % each
  (audio), sub_82234200 2 %, sub_8232DE98 1.7 %, sub_824C77F8, sub_82160750, sub_82232D80, sub_82574DE0 (audio),
  sub_8216FF58, sub_8256D640 (audio). **Open**: read what the game-code sites compute before the Switch's
  BLUR_FPCR_ONE_MODE default is accepted for this game (owner's decision if one matters). The audio sites are the
  usual decaying filter state.
- **PC profile**: 56 % of the main thread is the game's own Direct3D wait loops under the emulated GPU
  (sub_8238CD28, sub_82382798); the rest is flat (audio mixer 3.6 %, sub_82167020 0.7 %, memcpy 0.6 %).
- **Machine copies**: `app/src/cpu/hot/localized_bulk.txt`, 242 functions with 50 or more PC samples outside the
  Direct3D library; 241 copies (one refused: MMIO). Guard run `verify2` (every call compared, 420 s, menus only:
  verify mode slows loading and the script did not reach the race): 28 of 241 reached, 30.2 million calls compared,
  **0 differences**, 448 "differed once and not when repeated" (another thread wrote between the two runs of a call),
  15.7 million not comparable (stopped at a call outside the closure, same stores before the stop). The race-length
  guard run and the poison run decide whether the Switch build may carry them.

## Where the port stands and what is next (2026-11-22, end of the session)

Verified:
- PC (Windows, clang 23, Vulkan): the game boots, plays its videos, loads and saves a player file, runs the menus
  and Traffic Attack events to the Results screen on the SDK's emulated GPU. Generated-code self-checks 0 differences.
- Switch (devkitA64 GCC 16.1, deko3d only, no NVK): the NRO builds; in Ryujinx (firmware 20.5.0) the module loads, the
  ARM instruction self-check passes, audio starts, the first data file opens, 120 s without a guest crash. No picture.
- Machine copies: 241 made from the PC profile, 216 reached in a race under the sampled guard with 0 differences,
  and again with poisoned dead registers; one (sub_82577B48) is `off`.
- 128 of 128 dumped shaders translate (DXIL, SPIR-V) and compile to DKSH with stock uam.

Not done, in the order to take it:
1. **Renut on this XDK** (the whole of "the requested renderer"): finish the entry-point map (67 lines so far in
   `tools/renut_hook_map_burnout.txt`; about 30 device functions with outside callers are still unnamed), check each
   handler's arguments, move the state call tables and index map, adapt the resource-header readers (format words at
   +16, type in Common bits 16-18), handle the 8-byte stream records, then bind hooks group by group on the PC and
   compare with the emulated GPU's capture. The game tiles (BeginTiling / EndTiling / SetPredication), so Renut's
   tiling path is on the critical route. Only then: SMAA's composite hash, the MSAA decision, the section 2 census.
2. Read the CG-13 denormal sites before accepting the Switch's one flush mode for this game.
3. The 25 copies the route did not reach; the closure question of sub_82577B48; an ARM profile (Ryujinx sampling)
   once there is a picture to play by, then `switch_hot_bulk.py --merge`.
4. Console validation and PGO only on the owner's word. Git commits wait for the owner's GitHub noreply address.

Owner decisions pending: the noreply address for commits; native MSAA count (msaa_level stays 1); whether a CG-13
site matters; console time.

## Renut on this XDK: what differs from N&B's Direct3D (2026-11-24)

Renut replaces the whole Direct3D runtime with N&B's layout and behaviour. XDK 2.0.2417's differs in four ways that the game's own code depends on; each was found on the PC with RenderDoc or a crash stack (docs/burnout-progress.md, 2026-11-24) and each is a decision recorded here.

1. **Headers the game builds itself.** The game makes texture, vertex buffer and index buffer headers with its statically linked XGraphics and its loader, in this XDK's layout (Common: type in bits 16-18, the application's count in the low byte, the bind count in 0x80000 steps; a texture's format words at +16; a vertex buffer's fetch words at +12; an index buffer's address and size at +12 / +16). Decision: Renut's readers stay N&B's; every such header gets a shadow header of N&B's layout in Renut's memory, refreshed where it is used (`hooks/resource.cpp`, `Burnout*Header`). A hook that takes a resource translates it first. Questions about a game-built header that only this XDK can answer (its type) go to the game's own function.
2. **Shader constant dirty tags.** The inline constant setters tag device words +16 / +24. Decision: those two words belong to the game; the native layer does not write m_Pending[2..4] and a draw's capture reads words 2 / 3 as constant groups (`d3d/d3d.h`, `kBurnoutInlineConstantTags`). This relies on nothing reading words 2-4 on the immediate path, true while the game records no command buffers (this XDK has none).
3. **Bound resources stay alive.** This XDK counts binds and destroys at the last unbind; the game releases resources while bound. Decision: a host-side bind count for Renut's own records (`BindSwap`), the destroy put off to the last unbind. Not yet covered: shaders and vertex declarations, which this XDK also counts at bind (+4).
4. **State call tables and state numbering**: see "Render-state pairing" above.

PC backend: Vulkan is the one that works for the race today (`--renut_gpu_backend=vulkan`); D3D12, the base's PC default, fails three pipelines there. Left as the default until it is understood, since the Switch uses neither.

Diagnostics kept in the tree, all inert unless used: the crash stack writer (Windows build), `kBurnoutQuarantine` (off), RenderDoc's game-frame key.

## Index buffers made through CreateIndexBuffer (2026-11-25): the black sky

- **Finding.** The race's sky dome is two draws of 1,086 indices into a 528-vertex buffer (on PC Vulkan events 8209 and 8214 of `out/rdc/renut41/race.rdc`; on the Switch path 3748 and 3759 of `emu_rdc2`). Its index buffer reached the GPU without its byte swap: the first indices read 0, 4096, 256, 4352, ... where the guest means 0, 16, 1, 17, ... (a strip between two rings of 16). On deko3d the vertex buffer is bound at its size (8,448 bytes), so every index past 527 fetched zeros: the dome collapsed to a point, no sky pixel was drawn and the clear stayed black (pixel history: the dome's fragments never cover the sky). On PC Vulkan the buffer is bound unbounded, so the same indices read other data: the washed-out grey sky of every Renut PC capture, where the reference GPU shows a blue sky with clouds (`race1`). So the sky was wrong on both Renut paths; the PC was never a correct reference for it.
- **Cause.** XDK 2.0.2417's `D3DDevice_CreateIndexBuffer` (`sub_82384600`) takes format 0 for 16-bit and 1 for 32-bit indices (`cmpwi r28,1` sets Common bit 31; the header holds no endian field: the data is big-endian). Renut's hook took N&B's format, whose bits already carry the endian mode, and wrote `format << 29`: endian 0 for every 16-bit buffer the game makes this way (and a 32-bit buffer marked 16-bit with endian 1). Index buffers the game builds itself go through `BurnoutIndexBufferHeader` and were right.
- **Fix.** `hooks/resource.cpp` `D3DDevice_CreateIndexBuffer_hook`: Common's index bits 1 (16-bit, 8in16) or 6 (32-bit, 8in32), as the shadow headers write them. The game calls it from three places (lengths 2 x count, 12, 0x18000).

## Denormal sites: the two largest read (2026-11-25)

The Switch build runs guest float code in one flush mode (`BLUR_FPCR_ONE_MODE`), so denormals become zero. The PC census put 54 % of the denormal-mode switches in two functions. Read from the generated code:

- **`sub_82357D08` (29.1 %): a dequantiser.** It reads three signed bytes, converts them to floats and scales them by one constant, then loops over 24-byte records: each record's packed values are spread into vectors (`vperm`), offset (`vsubfp`), scaled and biased (`vmaddfp`) and stored as four `vec4`s. No division, no comparison of a result, no branch on a value. A denormal here is a product below 1.2e-38 that flushes to 0: a change of at most 1.2e-38 in a stored position or weight. **Verdict: harmless.**
- **`sub_8234E778` (4.0 %, the largest game site after the audio range): a fade or timer.** A remaining time (field +28) is compared with a threshold, decreased by the frame time and divided by a stored duration (field +32) into a fraction that scales a value (`fdivs f13,f0,f1`, `fmuls f28,f13,f28`). The divisor is a stored duration, not a computed small value; denormals come from the fraction and the scaled value near the end of a fade. Flushing them gives 0 where the original gives a value below 1.2e-38. **Verdict: harmless**, unless a duration of a denormal size is ever stored, which nothing suggests.
- `sub_82576C10` (25.0 %) and the other audio-range sites are decaying filter state, as noted earlier. Still unread: `sub_82234200`, `sub_8232DE98`, `sub_824C77F8`, `sub_82160750`, `sub_82232D80`, `sub_8216FF58` (about 6 % together). The one-mode default stays an owner decision until those are read.
- Later the same day, the rest read at the same depth (instruction mix, every division, reciprocal and float comparison):
  - `sub_82234200` (2.1 %): vector dot products (`vmsum3fp128`) with `vmaxfp` and two float comparisons against loaded constants: a clamp. Harmless.
  - `sub_8232DE98` (1.7 %): loads, adds, stores; no division or comparison. Harmless.
  - `sub_824C77F8`: builds a ring of points: an integer count converted to double, a constant divided by it (the angle step), then `sin` and `cos` (`sub_8259C400`, `sub_8259C328`). The divisor is a count, never a denormal; denormals come from sine and cosine near zero. Harmless.
  - `sub_82160750`: matrix and vector products (`vmsum4fp128`, `vmrghw`); no division or comparison. Harmless.
  - `sub_82232D80`: adds, multiplies, `vminfp`; no division or comparison. Harmless.
  - **`sub_8216FF58` (1,174 instructions): not settled.** Many single-precision multiplies and adds, eight divisions, four `vrsqrtefp` and about twenty comparisons, several right before a division (`fcmpu f15,f13`, then `fdivs f17,f13,f15`). If any guard compares a value with exactly zero, a denormal that flushes to zero changes the branch. Its guard constants (f17, f18, f21) need reading before this site can be called harmless.
  - `sub_8216FF58`, further: its two pool constants are 0.0 (`0x82000B30`, f21) and 1.0 (`0x82000B34`, f18), read from the image dump. Several comparisons are against 0.0 (`fcmpu f13,f21`, `fcmpu f1,f21`): sign tests. A positive denormal that flushes to zero turns a "greater than zero" test from true to false, so this function can branch differently under the one flush mode. Divisions by f18 (1.0) and by integer counts are safe. The flush mode is one CMake switch for all guest code (`BLUR_FPCR_ONE_MODE`); there is no per-function exemption. **Owner decision needed**, with this evidence: keep the one mode (faster, and a branch flip needs a value under 1.2e-38 reaching a sign test), or build with `-DBLUR_FPCR_ONE_MODE=OFF`. A console A/B would show whether the mode is worth its speed for this game.

## Occlusion queries: what the game uses them for (2026-11-25)

The game issues its queries in one function, `sub_82161F80` (683 instructions, one caller): it sets four textures (`SetTexture` `sub_82380388` four times) and a blend state (`SetBlendState` `sub_8237DB88`), issues a query around its draws (`D3DQuery_Issue` twice, begin and end) and reads it back once (`D3DQuery_GetData`). Queries are made once (`sub_821483F8`). That shape, a few textured blended draws whose visibility is counted, is a light glare or sun flare test [inferred, not seen in a capture]. With the stub (every occlusion query answers 0x10000 samples) the game always sees it unoccluded, so such a glare would show through buildings and tunnels. The base's own answer (`blur_renut_occlusion_queries`, Blur's) is also a fixed count. An exact answer needs real GPU queries, which Renut does not have on any backend. Next: capture a race frame with the sun behind a building on PC and compare with the reference GPU, to see whether the stub shows at all.
- **Possible link to the black menu backgrounds (console).** The menu backgrounds are a looping movie (`ovid\BG1_N.xmv`, 93 MB), not a 3D scene. One of the game's three `CreateIndexBuffer` calls is in the movie player (`sub_82481078`, beside the player's callback `0x82480F58`): a 12-byte index buffer filled with 0 to 5 and a 120-byte vertex buffer, the movie's quad. Before the fix those six indices reached the GPU as 0, 256, 512, ..., all past the 6-vertex buffer: on deko3d, where vertex buffers are bound at their size, the quad fetched zeros and drew nothing. That fits a black movie on the Switch path. It does not explain why the intro movies showed on the console (they may take another route), so it is a lead, not a cause: the console run of the fixed build decides it.
  - Checked the same day on PC (RenderDoc `out/rdc/menu1/menu.rdc`, the Save/Load menu over the background movie, and `out/rdc/renut17/movie_frame.rdc`, an intro movie, both through the new `tools/rdc_indexed.py`): the menu's movie quad and the intro's are the same six-index draw [0, 1, 2, 0, 2, 3], from an index buffer that was already right. So the menu background takes the intro movies' route, which works on the console, and the 0-to-5 buffer of `sub_82481078` belongs to some other movie path. **The lead is weak**: the black menu background on the console is still unexplained.
- **Audit of the other creation hooks against this XDK's arguments** (2026-11-25, from the game's own functions and their callers): `D3DDevice_CreateTexture` (`sub_8237FE78`) takes width, height, depth, levels, usage, format, pool and type in r3 to r10 (callers pass 1, 1, 0, a format, 0 and type 3), the order the hook reads. `D3DDevice_CreateSurface` (`sub_8237FF98`) is called with width, height, format, multisample and 0 in r3 to r7, as the hook reads. `D3DDevice_CreateVertexBuffer` (`sub_823844D0`) takes length and usage and builds the same fetch words (endian 8in32) as the hook. Only CreateIndexBuffer gave a format argument another meaning, now fixed. The shader and declaration creators were checked when they were bound (2026-11-22).

## The marketplace cars owned from the start (2026-11-28)

- **Finding.** The 11 Xbox Live Marketplace cars (the owner's seven sponsor cars and their versions) are all on the
  disc (`pveh/<class>/<region>/Car?S?.*`). A package only sets an owned byte in an 11-entry table (`0x825E70B0`),
  which the player file stores; the garage rebuild (`sub_821004B0`) then offers an owned car in World Tour only once
  the car it is a version of is won. Details and addresses: [dlc-cars.md](dlc-cars.md).
- **Decision (the owner: "by default unlock all DLC in game").** `burnout_unlock_dlc_cars` (owned bytes set after
  the player file's load or reset and before each garage rebuild) and `burnout_dlc_cars_now` (the cars can be picked
  at once in every mode), both on by default. A player file saved with them on keeps the cars.


## Cube textures made through CreateTexture (2026-11-29): the matte cars

- **Finding.** On the PC (Vulkan) and the Switch the car paint had no reflection and no shine and the windows were
  black. A RenderDoc capture of a race (`out/rdc/sky3/race.rdc`, read with the new `tools/rdc_cubes_bound.py`;
  results in `out/rdc/refl1`, `out/rdc/refl2`) showed every car paint and glass draw of the frame (30 draws, pixel
  shaders 471, 371, 484, 360 and 434 of that capture) reading Renut's null cube (the 1x1 black cube in bindless slot 2),
  while the six 128x128 reflection faces were rendered and resolved six times a frame into a plain 2D 128x128 image.
  No 128x128 cube existed in the capture at all.
- **Cause.** The game makes its reflection cube with `D3DDevice_CreateTexture(128, 128, 6, 1, ..., type 5)`
  (`sub_8237FE78`). XDK 2.0.2417 numbers its resource types the older way: its own `D3D::SetTextureHeader`
  (`sub_8237F968`) takes 3 and 8 as 2D (8 sets the array bit: `addi r29,r19,-8; cntlzw`), 4 as a volume and 5 as a
  cube, and its `D3DResource_GetType` (`sub_82383ED0`) answers 5 for a cube, 4 for a volume, 3 or 8 for 2D. Renut's
  `SetTextureHeader` knew only the later numbers (0x11 volume, 0x12 cube, 0x13 array, 0x14 line), so the cube got
  dimension 1 (2D) with six slices. Its fetch constant said 2D (`dword5` 0x200, logged by `burnout_renut_diag_cube`
  in run `cube2`), the resolves made a 2D destination, and the shaders' cube fetch, which reads the cube table, found
  the null cube. The audit of 2026-11-25 (above) saw only the type-3 callers of `CreateTexture`.
- **Fix.** `hooks/resource.cpp`: `SetTextureHeader` takes type 5 as a cube (dimension 3), and
  `D3DResource_GetType_hook` answers 5, not 0x12, for a cube header the hooks made (the number the game's own
  `GetType` gives; before the fix such a header answered 3). Volumes (4) and arrays (8) keep the 2D reading: the game makes one
  32x32x32 type-8 texture (a lookup table, sampled through the stacked path today) and no volume was seen in a race;
  neither was shown wrong in a capture. A one-line log names the first texture of each resource type
  (`[burnout] first texture header of resource type ...`). `burnout_renut_diag_cube = N` (off by default) logs N cube
  binds: fetch words, header, the resolve destination at its page and the binding (null cube or host texture).
- **Checked.** PC Vulkan run `cubefix1`: the cube is a 6-layer 128x128 cube resolved into face by face and bound in
  the cube table; the race's car paint has its highlights and reflection and the rear window reflects the sky (same
  frame of the scripted route before and after: `out/pc_runs/cubefix_ab`). Console (2026-11-28, debug-beta-0.3.2,
  `renut_040`): the owner reports the cars look right; the log has the fix's line and no error.

## EA Trax: how the game chooses its songs (2026-11-29, release 0.3.3)

Testers of 0.3.2 heard "too little variety" and "the menu music going on into the race". Read from the executable
(recompiled code; addresses of this `default.xex`) and checked in a PC trace of 0.3.2 (`xmp_trace1`, 15 minutes,
debug log, menus and two race loads):

- **One rotation for menus and races.** The game's music manager (object at `0x8268748C`; update `sub_822CB4F0`,
  play next `sub_822BF560`, list rebuild `sub_822BF618`) makes 41 one-song title playlists (`eatrax\00.wma` to
  `40.wma`) and plays one at a time. Nothing in it starts a song at race load, race start, results or the return to
  the menus; in `xmp_trace1` every play came at a song's end (04, 03, 18, 33, about 3 minutes apart), the race
  started in the middle of one. A song carrying on from the menus into a race is the original behaviour.
- **Settings: per song on/off and shuffle, nothing else.** Bit 0 of a byte per song in the options at `0x828465E0`
  (the EA Trax menu's toggle, `sub_822AD828`) and a shuffle byte at `+53` (`sub_822CB620`). No menu-only or
  race-only setting exists in this version, so there are no context pools to restore. The game keeps them with its
  profile; the port does not touch them.
- **The game shuffles itself.** It lists the songs that are on, shuffles that list when shuffle is on (and again at
  each wrap, swapping the first entry away if it was the song next in line), and plays it in order. It sets XMP to
  in order / no repeat (`XMPSetPlaybackBehavior(0, 1, 0)`), so XMP's own shuffle is never used.
- **How it learns a song ended.** One `XNotifyGetNext` a frame on its XMP listener; only `XN_XMP_STATECHANGED`
  makes it call `XMPGetStatus` (`sub_822AD638`). At idle it plays its next song; playing clears its paused flag.
  A skip (`sub_822AD778`, a pad button or the EA Trax menu) is `XMPStop` and then the idle notification.
- **"In control".** `XMPGetPlaybackController` = 1 means the title's music is in control: the EA Trax menu asks it as
  `IsInControl`, the in-race song banner (`sub_822ADBA8`) shows only then, and the pause menu (`sub_822ADD90`,
  `sub_822ADEE8`) pauses the song and raises the game's own pause-menu sound from 0.0 to 1.0 only then. Xenia
  always answered 0 (the user's own music in control).

**Port faults fixed in 0.3.3** (`sdk/src/kernel/xam/apps/xmp_app.cpp`, state in
`sdk/include/rex/kernel/xam/apps/xmp_title_player.h`, host test `sdk/tests/xmp_title_player_test.cpp`):
1. The playback controller reads 1 while `xmp_title_playback` is on (a Switch has no user music).
2. `XMPContinue` / `XMPPause` notify only on a real change. The game calls `XMPContinue` every frame on some screens
   (175 calls in `xmp_trace1`); each one broadcast the state, and an idle broadcast makes the game skip to its next
   song.
3. A song that does not load counts as ended after 2 s, doubling per failure in a row up to 60 s (it stayed
   "playing" in silence for ever, and the game never asked for another).
4. Playlists are found by the title's storage address first: the handle word in that storage is overwritten
   (`xmp_trace1` read 96000000, FFFFFFFF and 00000000 there).
5. Each song's start, load and end is logged at info level (the 48-line budget used to run out at start-up, which
   hid the rotation in every console log).

Not in this version as far as the code shows: dedicated frontend themes in the EA Trax rotation (the game's own
sounds, `sound\*.xwb`, go through its XAudio/XMA path, untouched here), music processing on boost or crash (no XMP
call for it; `XMPSetVolume` fades are the game's and are applied).

**Correction (2026-11-30, 0.4.0): "In control" is the other way round.** 0.3.3 answered
`XMPGetPlaybackController` with 1. On the PC, the same route into Pause > Options shows MUSIC VOLUME selectable
with 0 (0.3.2, run `cmp032_opts`) and greyed out, skipped by the cursor, with 1 (the 0.3.3 code, `jb_menu3`,
`jb_pages2`): the game reads 1 as "the player's own music is in control" and hands the music volume to the system.
So 1 is right only while a user's own soundtrack plays, which a Switch never has, and 0.4.0 answers 0 again
(Xenia's value). What 0.3.3 said follows from 1 (the in-race banner of `sub_822ADBA8`, pausing the song in
the pause menu) was never seen on a screen; with 0 the menus' TRAX box shows (0.3.2 capture of `xmp_trace1`) and the
game pauses the song on its pausing screens (`sub_822ADD90` with +776 = 2, an XMPPause in `xmp_trace1` and
`emu_trax1`). The other 0.3.3 fixes stand. 0.3.3's releases (b027, b028) carry the greyed MUSIC VOLUME.

## The Jukebox mod and the MODS menu (2026-11-30, release 0.4.0)

- **One music system.** The game keeps deciding when a song starts (its rotation, skips, pauses, fades); at each
  `XMPPlayTitlePlaylist` XmpApp asks the Jukebox (`sdk/src/kernel/xam/apps/xmp_jukebox.cpp`, rules in
  `jukebox_core.h`) which file to play. NORMAL answers "as asked" (0.3.3 exactly), SHUFFLE / CUSTOM TRACKS / ALL MUSIC
  answer from a shuffled round of eligible songs. With nothing eligible the player parks: idle without a notice (the
  game would ask again at once), and the notice is sent when songs come back (`XmpApp::JukeboxChanged`). A mode or
  switch change that makes the playing song ineligible stops it (the game's next song is then the Jukebox's); while
  paused, the song is silenced and skipped at XMPContinue, so a page never resumes a paused game's music.
- **Own songs** (`sdk/src/audio/custom_music.cpp`): FLAC through FFmpeg's FLAC decoder and parser (turned on in
  `sdk/thirdparty`), WAV parsed directly; the loader thread reads the file 1 MiB ahead, the audio worker decodes from
  memory only (an underrun plays silence and is counted, it never blocks); the same cubic resampler as the game's
  songs. The test FLAC (16-bit 44.1 kHz) played its 225.52 s to the end on the PC (`jb_pc1`).
- **The banner and the TRAX box** read the game's song table (manager `0x8268748C`, `+236 + 12 n`: title, artist,
  album pointers); for a Jukebox song the asked song's three pointers are pointed at our guest strings and put back at
  the next song (`app/src/burnout_jukebox.cpp`). The strings live at `0xFB...` on the PC, so the check takes any
  pointer from `0x40000000` up. Not yet seen on a screen (the box appears for seconds at a song's start).
- **Pause > Options rows** (`app/src/burnout_menu_patch.cpp`): the package `pauseoptions` of `fe/InGame{SP,CR,GP,M2,MP}.bin`
  gets an import of `b4Components/B4GameMenuOption` (the pause menu's own button), two placed buttons below MUSIC
  VOLUME (JUKEBOX only while the Jukebox runs; MODS always), their init (label, tab index 2 and 3, focus manager) and
  a frame script whose A handler calls `MenuScreenManager.SelectedOption(19010 / 19011)`. The constant table grows
  in place (the strings after it move into the 3 KiB of padding before the next package, the 16-byte package trailer
  moves to the new end); the movie's additions use its own free tail. Made at each start into `cache/menu_patch/fe/`
  and laid over the game's files after the mods. The option dispatch `sub_821EC580` (both `SelectedOption`
  bindings call it) is hooked for the two numbers (a full post-codegen pass made its callers call the hook). Crash
  Tour (`InGameCT`, no B4GameMenuOption) and online pause menus are unchanged.
- **The pages** (`app/src/burnout_mod_pages.cpp`) are the port's, drawn with ImGui shapes over the paused game. The
  game's frame captures do not include them, so their look has not been checked in a capture; their behaviour has
  (`mod_pages_test_keys`, below).
- **Test aid:** `mod_pages_test_keys = "AUURRB"` presses keys on an open page, one every 0.8 s (a scripted pad
  reaches the game, not the pages).

## 0.4.1: the second Options crash, and the menus' rows (2026-11-30)

- **What the owner saw (0.4.0, b029 guard and b030 everyday, build `5a7b6b1ca0`).** The game ended with
  `[bad call] target 00000000 lr 8243D618` on the main thread the second time Pause > Options was opened, with the
  Jukebox on or off (session 008: the Jukebox off in `mods.ini`, a full restart, MODS opened once, then the fatal
  call), and with no page opened at all (session 004). The owner's nine sessions: six end this way, every one after a
  second Options; the others never opened Options twice.
- **Symbolised against the exact binaries.** The NROs still in `app/out/switch-guard` and `app/out/switch` hash the
  same as the archived b029 (`6BBC6E36...`) and b030 (`43A33BEC...`), and their text, rodata and data segments are
  byte for byte those of the packaged debug-beta-0.4.0 (`C7D53401...`) and release-candidate-0.4.0 (`B80D6D16...`)
  NROs (the packages differ in the NRO's assets only); their ELFs give, for all seven abort records
  (two at `image+0x421134` from b030, five at `image+0x4299b4` from b029): `rex::runtime::InvalidFunctionTrap` (the
  host's trap for a call to guest 0, the abort wrapper) called from `__imp__sub_8243CE50` (the game's code) on the
  game's main XThread. `lr 8243D618` is inside it: after converting one pushed constant into a value object it calls
  that object's first virtual method, and the object was null.
- **sub_8243CE50 is the Apt action pass.** One function, two directions. Loading a movie (`sub_82460C00` ->
  `sub_8247F028` -> `sub_8243D9E8`) it reads each push (0x96) and constant pool (0x88) element as an index into the
  movie's constant table and replaces it with a value object (strings, numbers, booleans, registers); a constant of a
  type it does not convert (anything but 1 and 3 to 8) leaves the null that was called. Unloading (`sub_82461060` ->
  `sub_8247E790` -> `sub_8243D9D8`, r5 = 0) it releases the objects and writes back, not the element's old index, but
  a counter that runs over every element of the movie in walk order (`movie + 48`, reset to 0 at each unload).
- **So a movie can be loaded twice only if element n names constant n.** All of the game's movies do: every package
  of every bundle in `fe/` (30 bundles) passes `tools/apt_check.py`. 0.4.0's patched `pauseoptions` did not: it kept
  the game's 440 constants, reused them for its rows and added 6 (446), while its rows put 38 elements in the middle
  of the walk (478 in all). The first load read the right constants; the unload renumbered every element by its
  ordinal; the second load gave the elements after the rows the constants of earlier ones and the last 32 entries
  past the table's end, whose bytes are no constant type: null, called. The Jukebox had no part in it.
- **Hypotheses checked and set aside:** the option hook (the crash comes with no page opened, from the Apt loader,
  not the dispatch); entry counts and menu bounds (the frame's display list and the focus indices load correctly the
  first time); repeated initialisation (the first load is always right); a stale cached bundle (0.4.0 rewrote them at
  every start); the Jukebox's code (off in session 008).
- **The fix (0.4.1, `app/src/burnout_menu_patch.cpp`).** After the rows are added the patch walks the movie exactly as
  the game does (characters in table order without imports; each movie or sprite frame's actions, init actions and
  clip actions; every opcode's operand size taken from the loader's own jump table at `0x8243CF30`) and rebuilds the
  constant table with one entry per element in that order, then checks the result as the game will load it (element n
  names constant n, every type one the loader converts) and refuses to write a bundle that fails. The table grows in
  place as before; the strings it grows over move to the padding after the package. `tools/apt_check.py` reports
  0 problems for the patched bundles.
- **Generated files by stamp.** `cache/menu_patch.stamp`: patch version, the rows (the Jukebox's state among
  them) and each source bundle's size and time. A different stamp empties the folder and makes the files again; the
  stamp is written last. Equal: the files are used as they are (0.4.0 rewrote 15 MB at each start).
- **The rows.** Pause > Options: EFFECTS and MUSIC VOLUME move from y 256 / 298 to 196 / 236, then JUKEBOX (Jukebox
  running only), MODS, EXTERNAL SETTINGS, ACHIEVEMENTS every 40 units (the movie is 640 x 480; the prompts sit at
  432). Driver Details > Settings (`fe/FeMain.bin`, `driverdetailssettings`): an import of
  `b4Components/B4LongMenuOption` (the button of the front end's Options screen) and EXTERNAL SETTINGS and ACHIEVEMENTS
  under MUSIC VOLUME, in the place of AUDIO OUTPUT (the screen's script hides that row when `gPlatform` is XBOX
  or XENON, as it is here; tab indices 4 and 5, the hidden row keeps 3). Options 19012 and 19013 open the game menu on its Settings or
  Achievements tab (`blur::RequestGameMenu`); opened that way B closes it too.
- **The game's menus are not drawn under the port's pages.** `sub_82426FC0` (from `sub_821FF308`, once a frame) draws
  the Apt root: `sub_8245E0A0` (draw depth +1 at `0x82D3A538` and a per-frame pass), the tree draw `sub_82477078`,
  then depth -1. While a JUKEBOX or MODS page, or the game menu opened from a row, is up, the hook does all of that
  but the tree draw. The menus keep their state and are drawn again at the next frame.
- **The game's own button icons.** `b4buttontextures` (in every InGame bundle and FeMain) is one 128 x 256
  8_8_8_8 tiled texture ("Buttons.tif": fetch constant at the texture header + 0x44, texels a page later) and 22
  exports (A, B, X, Y, LB, RB, LT, RT, Start ...), each a sprite placing one shape; the shape's geometry record after
  the constant file holds its six vertices and the matrix that maps them into the texture. Read at start from the
  player's bundle, untiled with the SDK's `GetTiledOffset2D`, made a texture by the pages: LT beside PLAYBACK and in
  the prompts, A and B in the prompts. Nothing of the texture is in the repository or the NRO.

## Guaranteed tail calls need an undo before the passes run twice (2026-12-02, base sync)

- **Seen:** the first PC build after the base sync (ports 394 to 512) stopped in five `banjo_hot_shard_N.cpp` files:
  `REX_MUSTTAIL return { REX_CARD_FLUSH(); f_sub_X(...); if (s.Stopped()) return; }` in `app/generated/hot/*.h`, which
  is not C++.
- **Cause:** `tools/tail_calls.py` (base port 469) is the last post-codegen step and rewrites a call in tail position
  to `REX_MUSTTAIL return sub_X(ctx, base);`. The code generator leaves a module's files alone when its inputs did not
  change ("Codegen summary: 0 written ... 1 module(s) up to date"), but `tools/post_codegen.py` still runs. On that
  second run every earlier step saw the tail-call text, and `localize_native.py` replaced the call inside it as if it
  were a plain statement. Every other late rewrite had a `--restore` that `post_codegen.py` runs first; this one had
  none.
- **Fix:** `tail_calls.py --restore` (the exact reverse: the call and `return;` on two lines), run first of all in
  `post_codegen.py`. Checked: restore then rewrite gives byte-identical files (10 generated files, 109 tail calls);
  the full pass then reported 1059 tail calls taken out and put back. `tools/tests/tail_calls_test.py` passes.
- **When it bites:** any second full post-codegen run on a tree whose generator inputs did not change, for example
  after adding a hook (a new `app/src` file) or after a stopped build. A fresh checkout's first build does not show it.

## The base's presentation-interval call needs a definition in the port's keys file (2026-12-02)

Base ports 484 to 504 made the renderer's CreateDevice and Reset hooks call `renutSetPresentationInterval`, which the
base defines in its game keys file (`katamari_keys.cpp`) for a new `frame_cap = "Game"`. This port's keys file is its
own (`app/src/burnout_keys.cpp`), so the merge brought the calls and not the definition: every file compiled and the
link failed on that one symbol. The port now defines it to record and log the interval only. `frame_cap` keeps its
0.4.2 meaning ("Off" or a number); taking "Game" as a setting changes pacing and is for a console comparison to
decide. After a base sync, link before assuming the merge is whole: a missing definition shows only there.

## The port's pages cannot be seen in the PC build (2026-12-02)

On PC the program is built with a Dear ImGui of its own for reNut's overlay (`app/src/renut_engine/gpu/gpu.cmake`:
the copy compiled into the executable takes precedence over the SDK's). The game menu and the port's pages
(`game_menu.cpp`, `burnout_mod_pages.cpp`) are app sources, so their `ImGui::` calls reach that copy, while the
SDK's drawer records the frame of the SDK's copy. Measured with the base's overlay counters, now also logged by the
pages (`[pages] frame N of this opening ... overlay:`): 1,408 frames recorded, 0 with draws, 0 presented, while
the MODS page was open and answering keys. With the game's own menus hidden under a page, the window is black.
The Switch build has one copy and is not affected. So on PC a page's behaviour is tested by its log lines
(`mod_pages_test_open`, `mod_pages_test_open_at`, `mod_pages_test_keys`), and its look only in the emulator or
on the console.

## 0.5.1: rows in Driver Details, the background under a page, the Jukebox's player (2026-12-02)

**Driver Details > Settings had no room for four rows.** The front end's settings menu is a package inside the
menu bundle with 1,888 bytes free at its tail and 1,680 after it; JUKEBOX and MODS beside EXTERNAL SETTINGS and
ACHIEVEMENTS need about 4,400. A package with no textures (its word at +4 is 0) can be moved: `MenuSpec::more_room`
copies it to the bundle's end (aligned to 0x1000), moves its constant file up by that room and repoints the bundle's
table entry. The patched files are still written only to the port's own `cache/menu_patch`; the game's files are
read, never changed. `kPatchVersion` is 7, so a card's older patched menus are made again. The front rows use
option numbers 19016 (MODS) and 19030 (JUKEBOX); the JUKEBOX row is added only when the plugin is on (running or
on but failed, as in Pause > Options), MODS always.

**Why the background went black behind a page.** Not an emulator fault and not a missing movie: the port's hook
on the menu draw (`sub_82426FC0`) returned without drawing anything while a page covered the screen, and the front
end's background video is itself one of the game's menus (a movie whose sprite carries the string `lsVideoName`).
Skipping all menus skipped the video. Now, while a page covers, the hook walks the game's menu tree (root at
`0x82D397E0`, list at +24; a node's flags at +4 with the shown bit `0x08000000`, its data at +72, the next at +80,
children through data +36), finds the menu that holds the video, clears the shown bit on the menus after it, lets
the game draw, and puts the bits back. The game draws its own background, at its own cost, once: nothing is copied
or drawn twice. In a race there is no such menu and the old path stays (the paused scene is the background, as
before). Every read is checked against the guest heap first. Evidence: PC window pictures before (black) and after
(the movie), and the log line "a page covers the game's menus: the background movie stays drawn, 7 menu(s) over it
are not", and an emulator window picture of the JUKEBOX page over the movie (the page's dark panel over it, the
text readable on the frames seen). Not seen on a console.

A first try at reading the tree with `VirtualQuery` froze the PC run for about 90 s; the check is the portable heap
lookup now, and the tree dump is behind `burnout_diag_apt_tree` (off).

**The music system has no seek, and "previous" is not a call.** What the XMP player here can do: start a song,
end it (the game then starts its next), and report how far it has played. So the page's player has PAUSE / PLAY
(a hold of the port's own output: the title's player state is not touched, so the game still thinks what it
thought, and a page cannot start music the game has paused; the hold ends when a new song starts), NEXT (the
song-ended path), and PREVIOUS done by the plugin (it remembers the songs played and names the earlier one at the
game's next request). Elapsed time is counted from the samples played; the total comes from the title playlist's
duration when the game gives one (for EA TRAX it gives 0), else from the song file's own ASF header (play duration
less the preroll), and from the decoder for FLAC and WAV; when none is known the page shows the
elapsed time alone with no bar. There is no scrubbing. Nothing is read from the card per frame: the status is a
few atomics, read by the page about four times a second.

**The EA TRAX plate is the game's own texture**, read at start from the game's `data\Global.txd` on the player's
card (texture `EATrax`, 256 x 128 DXT3) and drawn in three slices so the gold band stretches and the ends do not.
No game picture is in the repository or the plugin. When the file or the texture is not found the page draws its
plain plate as before.
**The game's song banner under a page.** When a song starts while a page is open (NEXT, PREVIOUS, a mode change,
or a song's natural end) the game's own "now playing" banner slides in at the lower left, under the page's plate,
for a few seconds (emulator pictures, front end and race). It is not one of the menus the hook leaves out. Left as
it is: hiding it needs the banner's node found in a capture first, not a guess.

## What the 0.5.0 console log can and cannot say about speed (2026-12-02)

The owner's handheld session of debug-beta-0.5.0 (`renut_028.log`, 73 minutes, read on a copy): 0 errors, 303
warnings, all slow SD reads. In its 233 ten-second windows the median was 52.8 fps; in the 180 windows with more
than 1,000 draws a frame (racing) the median was 48 fps, 33 of them under 30, and the 1 % low's median 27.8 fps.
The session of 0.4.2 before it (`renut_026.log`, docked) had a racing median of 50.6. These two cannot be compared:
different mode, different events, and the log does not record the CPU clock, so stock and overclocked stretches of
one session cannot be told apart either. Both 0.5.0 NROs carry the same source stamp, so the stamp in a log names
the source, not which of the two packages ran. No speed claim follows from this, in either direction. A claim
needs one session with a control in it (the same event, A/B inside the run or ABBA across restarts), at a clock
the owner states.

## Where the time goes in a traffic-heavy event at stock clocks (console, 2026-12-03)

Measured on a V1 console, docked, CPU 1020 / GPU 768 / memory 1600 MHz, with the PGO and LTO build of 0.5.1
(cycle 3) and stack sampling on; World Tour, Sunshine Keys, Traffic Attack forwards, the throttle held (the event
then repeats almost window for window, which makes it a usable benchmark: 107 s, two passes a launch).

- **The game's main thread is the limit**: 92 to 94 % of a core at 49 to 50 fps, while the render thread is at
  about 68 % and the audio mixer thread at 37 %. On the build without PGO the render thread (87 %) and the main
  thread (85 %) were both near a full core at 41 fps.
- Main thread, by kind: machine copies 44.9 %, generated code without a copy 18.0 %, the port's Direct3D hooks
  15.2 %, the port's draw recording 17.9 %, other host code 4.0 %. So a third of the limiting thread is the
  port's own per-draw work, and the game's code is flat (no function above 4 %).
- In the bind hooks (SetStreamSource, SetIndices) the samples sit on three loads and one exchange: the shadow
  table's entry (`g_shadow_cache`, 64 KB, hashed), the shadow header's mark word (+60), the reference word (+4)
  read by BindSwap, and the bind slot's `ldaxr` / `stlxr` pair. These are cache misses and an exclusive pair, not
  instruction count. CaptureDelta's samples are spread over 177 addresses of its compare loop.
- The process has three cores (`process cores 0x7`): four-core mode needs `banjo_forwarder_program_id`, empty in
  this title's build. The three busy threads add up to about two cores, so a fourth core is not the first lever.
- A race with rivals (Motor City, Short Reverse) ran 53 to 62 fps on the same build: the traffic events are the
  hard case, not every race.

What follows for the work (leads, each needs its own console comparison):

| Candidate | Evidence | State |
| --- | --- | --- |
| PGO and LTO build of 0.5.1 (cycle 3) | console ABBA, stock clocks: 41.0 to 49.2 fps mean, slowest window 29 to 38 | kept as the baseline |
| Machine copies, batch 1 (242 to 876 functions) | the profile above: 14.5 % of the main thread is generated code now in the list | console ABBA with its own PGO profile (cycle 4): 48.9 against 49.3 fps mean, inside the run-to-run spread; **reverted**, no gain shown. Moving generated code into copies does not help when PGO and LTO already optimise it |
| Thread layout (`switch_thread_cores`: the game thread alone on core 2, audio threads on core 0) | the profile: the game thread at 0x3B moved between cores by the audio threads at 0x2B | console B A A B: 50.8 and 50.9 against 49.0 and 49.0 fps, slowest window 41 against 38; audio counters the same (a launcher start: three cores, stock soundtrack). **Reverted as the default the same day**: a console run from the HOME tile (four cores, custom songs) had the XMA decoder falling behind 8,000 to 23,000 times in 10 s with broken sound, a second run with the same settings was fine, and the emulator showed it in every run with the layout (500 to 6,367 fallbacks in 10 s against 0 to 45 without). The key stays for tests |
| Waiters of a guest spin lock woken at the release | `switch_yield_sleep_census`: every backoff sleep of the game thread is `KeAcquireSpinLockAtRaisedIrql` from the XAudio library (62 % from `sub_82567FC8`), the mixer holding the lock | console B A A B on an optimised build: 51.0 and 51.3 against 50.9 and 50.9 fps. **Reverted**: the wait is the mixer's hold time, not the polling |
| The bind hooks' shadow lookups | the three loads above, 8.3 % of the main thread for the two hooks | not started; needs a design that keeps the fence and reference semantics |
| Draw recording (CaptureDelta, QueueDraw) | 9.0 % and 1.7 % of the main thread | not started; already tuned twice from console profiles |
| The audio mixer `sub_8256D640` | 46 % of the mixer thread, which is 37 % of a core | not started; the mixer thread does not limit the frame rate here, so no gain is expected from it alone |

What this says about the target: in the hard case (the traffic event) the optimised build runs about 49 fps mean
without the thread layout (38 to 57 in 10 s windows) and 51 with it (41 to 57; not shipped, see the table), with the game thread at 95 to 97 % of its core. Nothing measured so far moves
that thread by more than a few percent, because its time is spread thin: about half is the game's own code in
machine copies, a third is the port's per-draw work (2,900 draws a frame), and the rest is generated code. Reaching
55 to 60 fps in the slowest windows needs about a third less work on that thread per frame, which is a design change
(the per-draw recording done with less work per draw, or part of it moved to another core), not a tuning pass. The
audio library's lock is the one place where the game thread waits on another thread (up to 4 % of its time); the
wait ends only when the mixer's hold gets shorter, so the mixer function `sub_8256D640` is a candidate for that
reason and not for its own CPU share.

## The car torn into black shapes after its first hit: a stale vector in one copy (2026-12-18)

Seen on the PC in the first run of the sync to base `14672d47`: from the player's first hit large black and red shapes
covered the picture. The build before the sync was right on the same route. Reproduced in every run of the synced
build, and found as follows:

- The renderer's new keys off: still wrong. `banjo_cpu_native_bulk=false`: right. So a machine copy was wrong.
- The copies halved by their keys (`banjo_cpu_native_sub_<address>=false`): `sub_8216C000`, the car's deformation.
- In that copy `tools/ssasr_native_gen.py` keeps a loaded vector's raw bytes (`rraw_l_v9`) for a later store of the same
  register. `REX_STACK_FWD4(l_v9, ...)` (`tools/stack_forward.py`, port 199) writes the register in between, and the
  tool did not know that macro as a write. The store put the older load's bytes on the stack. The sync's new passes
  made this pattern appear; it is the only such store in this game's tree, and there was none before the sync.
- Fixed in `writes_vector` (the macro ends the span), with two cases in `tools/tests/ssasr_vec_views_test.py`. The base has
  the same gap: it is worth telling it.

The guard did not see it (0 differences): the function makes real calls, so most of its calls are "not comparable". A
clean guard report is not a look at the pictures.

## The final composite shader, and the audio frame cache (2026-12-18)

- The last full-screen draw of a race frame before the HUD is pixel shader `60317FA3D40229AC` (vertex shader
  `87F3DFC014EA4CCC`, 1280x720; it samples the scene's colour, the depth, the LUT and the bloom). The HUD uses
  `8B8BB602A3FD03D7`. With `banjo_renut_smaa_after_ps` set to the first, SMAA ran on every frame of two PC races, the car's
  edges are smoother and the HUD text is unchanged. Its GPU cost on the console is not measured.
- XMA frame cache: this game's console logs show 75 to 89 % of the frames answered, 377 to 10,787 thrown out, and up to
  1.0 to 1.6 s of decoding in 10 s. On the PC 24 MB filled up (2,555 thrown out, 83.4 % answered); with 128 MB a race used
  60.7 MB and threw none out. `banjo_xma_frame_cache_mb = 128` in `app/burnout_switch_defaults.toml`.

## The CONTROLS screens and the Options menu hotkey (2026-12-19, PC runs ui5 to ui7, reproduced)

Pages: `app/src/burnout_controls_page.cpp`, opened by `burnout_mod_pages.cpp` (Page::kControls) from Driver Details >
Settings and Pause > Options. Data: `sdk/include/rex/input/player_controls.h`, one set per player, read by the Switch
driver and by the page. Artwork: `app/ui/controls`, made by `tools/make_controls_atlas.py`. Test:
`tools/tests/player_controls_test.cpp`.

**Is the race paused?** The screen's number (manager + 0xE0) is 0x1f in a race, 0x21 in the pause menu and 0x24 in its
Options, but it stays 0x21 after RESUME. The byte at `0x829242D4` is 0 from the pause to the resume, Options included,
and 1 in the race, on the start card, in the replay, the results and the front end (every pause of three runs). The
pause menu's OPTIONS is option 2.

**The menus' draw hook (`sub_82426FC0`) does not run in a race while no menu is up.** A request left for it was acted on
only at the replay. The hotkey presses Start where the pad is read and the hook goes on once the pause menu draws.

**The port's pages are visible in the PC build now** (replaces the 2026-12-02 note): the program's own Dear ImGui takes
the SDK's context for the length of a page's draw (`overlay/sdk_context_scope.h`), its current context being per thread.
`input_live_file` drives the pages too.

**Every menu uses the player's bindings (the owner's request).** The port's pages knew the layout switch only, not the
bindings. `controls::MenuMap` is now the one rule: the Switch button that presses the Xbox A accepts, the one that presses
the Xbox B goes back, and so on; accept and back always have a button. `switch_imgui_input.h` feeds it to every dialog
(`MenuPad` ignores buttons held while the map changes), and the prompts draw the Switch's symbol. The game's own prompts
are painted in our copies of its bundles (`PaintButtons`, package `b4buttontextures`), for player 1 and at start only.

**The menus' button sheet, live (2026-12-29; replaces the last sentences above).** All eight menu bundles hold the same sheet (128 x 256,
8_8_8_8, tiled, the same bytes). The renderer calls `g_before_upload` (`render/texture_notes.h`) before it uploads a texture;
`burnout_menu_patch.cpp` compares the bytes with the player's own sheet and paints only on an exact match, so no other texture can be
hit. A change paints the known sheets again if they still hold what was painted last, and `NoteTextureWritten` makes the renderer
look at the whole texture. The files made at start hold the game's icons (`kPatchVersion` 11).

## The player's World Tour rank (2026-12-29)

The word at `0x8281FA7C` is the rank, counted from 1 (Harmless) to 10 (Dominator); the word before it is the number of
stars. The game's own menu script reads it: `GetRank` is `sub_821AF680`, which returns `sub_820FBE68(0x8281FA78)`. In
the table of script functions the handler stands before its name, not after it. The stars missing to the next rank are
`sub_820FBE70` on the same struct, and the colours the game gives a rank are at `0x825F628C`, three bytes each.

Confirmed on the current revision in the PC build with two player files: one read 10 with 409 stars while the game
showed DOMINATOR, the other 1 with 10 stars while it showed HARMLESS. Before a player file is loaded the word is 1, so the
menus show no badge until the main menu has come up.
Rank 11 is Elite: with 11 written into the word in a running PC game the game's own menus show ELITE and its badge, the one
in the owner's picture. No player file with that rank was read. The badge lies in the sheet at `fe/FeMain.bin` `0xCF5000`
(512 x 256) in two halves turned by 45 degrees; `Page::Rank` puts them together. The game writes ELITE nearly black; the
port's pages use the star's gold, which can be read on the dark band.

## How the game's own menus move (2026-12-29, measured)

Reproduced on the PC build (Renut, Vulkan) by filming the game's window at about 57 pictures a second: main menu, Driver
Details, Settings and World Tour.

- A new row is chosen from one frame to the next: the yellow lines do not slide and the text does not grow.
- A new screen replaces the old one from one frame to the next, its title and tread strip with it. The prompts' icons
  follow one or two frames later.
- A sideways row of pictures slides (World Tour's rank badges): about 0.25 s, slowing down.
- Help longer than its strip stands for about a second, then scrolls at about 67 units a second (of 1280), leaves at the
  left and comes in again from the right edge.
- The top star of the rank badge glints every 6.6 s: about 0.9 s up, 1.2 s down.

The port's pages do the same (`burnout_menu_style.cpp`). A page's art is read before the page covers the game's menu:
read after it, 74 ms of the bare background movie showed on the PC. The art is freed once a race is up and read again
when a page is opened from the pause menu.

## The base's natives that fit this game, counted (2026-12-29)

`tools/natives_find.py` finds 406 natives (317 exact, 89 to check by hand). 325 have a loop or 45 guest instructions and more. For 275 of
those both sides were counted: this port's Switch code of the function, and the native compiled with the same flags, through llvm-mca for
the Cortex-A57. Every instruction counts once, a loop's body once, callees not at all: good for comparing, not for a real call's cost.
117 natives need 80 % of the cycles or less, 89 between 80 and 100 %, 69 more than the game's code. The other 50 do not compile outside the
game they were written for.

In the crash event's profile (console, 2026-12-29) only 13 of the found functions appear, 3.0 % of the samples together. The four counted
of the five largest need 83 to 87 %: `82567FC8` 74 to 64 cycles, `8259ECC0` (tan) 187 to 155, `8256FA20` 39 to 34, `8259C1F8` (atan2)
135 to 118. None went in. The mixer's `sub_8256D640`, 53 % of the audio thread in split screen, has no counterpart among them.

## Burnout Clips: what the port has to do for it (2026-12-29)

- **setjmp and longjmp.** The game's picture code (JPEG and PNG) leaves an error with longjmp. `app/renut_config.toml` names both
  (`setjmp_address`, `longjmp_address`); without them the error path returns into itself and calls a null pointer. Saving a clip takes that
  path every time, because its PNG picture is tried as a JPEG first.
- **Files.** A shared clip is two files, `b4replaybody` and `b4replayhead2`, together about 190 KB for six seconds. A limit on clips counts
  pairs, not files.
- **Screens.** 0x19 is Burnout Clips, 0x1A a list, 0x1B the viewer. The viewer's exit is option 19, and the game logs in again after it:
  `burnout_online.cpp` takes it as Burnout Clips, not as leaving.
- **LOCALHOST** is this machine's own address, so the clip server's address may equal the console's.
- **World Tour's X** is option 0xFFFFFFFC.
- **The small picture** is a 144x192 texture that the game renders and then reads with the CPU. The CPU finds zeros there, so the PNG is
  black (350 bytes). Probably the resolve is not written back to the game's memory; not proven.
- **Names.** `sub_82090850` writes a character of 0x100 and above as `\x` and four digits, into a buffer sized for one byte each. A clip name
  with many such characters can overflow it. This is the game's own code, seen with a byte-swapped test name; not changed.

## The game's time steps (2026-12-29; read in the code, measured on the PC)

- The game moves in steps of 1/60 s. `sub_82363E68` answers how many the next frame gets, from real time, between a least and a most.
  `sub_8211FA28`, the main loop, passes 1 and 4, or 2 and 8 while the byte at 0x828BA558 ("two steps") is set.
- `sub_821152D0` copies that byte once a frame from the wanted one (0x828BA557) and sets the device's presentation interval to 2 or 1 with
  it: the Xbox 360 then shows 30 frames a second. The port paces nothing there, so two steps at more than 30 fps is too fast: frames / 30.
- The word at 0x828BA55C is the mode: 1 follows real time (within least and most), 0 gives exactly the least, whatever the time.
- Two steps are asked for all through split screen, and in a single player's event from the car's crash until it drives again. The crash
  also sets mode 0. Both are asked for again after each of the game's steps.
- The clock is a float in seconds at 0x82AB6FA4. PC, clock against real time: single player 1.00 at any rate, 2.00 during a crash at
  60 fps; split screen 2.00 at 60 fps and 1.00 at 24 fps.
- Split screen now follows single player's timing (`SplitScreenRealTime` in `burnout_menu_patch.cpp`). A single player's crash is as before.
- The count of players at 0x82CE000C is of those on this console: `sub_8232D168` counts online rivals and AI drivers apart.

## The cars' reflections in turns (2026-12-29; after Xerenge by shipa-2, measured on the PC)

- `burnout_reflection_faces` (default 2; 6 is as the Xbox 360): how many of the reflection cube's six sides are drawn a frame, for each player.
  2 keeps a side for up to two more frames, 1 for up to five. `app/src/burnout_reflections.cpp`; three hooks in `renut_hooks.toml`.
- The game draws the cube before each player's picture: `sub_8216A448` in an event, `sub_8216A7B8` in the garage. Split screen
  (`sub_820F2DC8`) does it twice a frame into the one texture, so with sides left out player 2 needs a cube of its own.
- In-run A/B 100001 against all six, 4 s halves, the game's AI driving. Main thread a frame, driving / paused: 2 sides: split-screen road rage
  -11 / -14 %, split-screen race -7 / -15 %, single-player race -3 / -13 %. 1 side: road rage -16 / -22 %, single-player race -18 / -19 %.
  Draws: -19 to -24 % with 2 sides while driving, -25 to -31 % with 1. The control (6 against 6): +2.5 / +0.6 %. Not measured on a Switch.
- Paused, the car's picture is the same to the pixel with 6 and with 2 sides (player 2 in split screen, and single player).
- A mid-asm hook is an "unknown call" to `tools/dead_lr_stores.py`: three of them made it keep 10,441 more stores of lr in the whole game. A
  hook whose function never looks at lr is named in its `HOOKS_WITHOUT_LR`.
- A PC measurement of thread time needs `QueryThreadCycleTime`: `GetThreadTimes` counts whole 15.6 ms ticks.
