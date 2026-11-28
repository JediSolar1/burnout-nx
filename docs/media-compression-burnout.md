# Media and asset compression for Burnout Revenge

What the port does with the base's compression formats (`docs/media-compression.md` in renut_nx_ultimate_base), what
was measured on this game's files, and how to make a compressed `game_root`. Figures marked *measured* were produced on
the disc of title `454107DC` with the tools named here; everything else is a statement of intent or a quote.

## 1. What the game's files are (measured, 2026-11-28)

803 files, 3,845,436,799 bytes. By kind (LZ4 HC 9 ratio sampled from three 256 KB blocks per file):

| Files | Count | MB | LZ4 HC 9 | What they are | Decision |
| --- | --- | --- | --- | --- | --- |
| `ovid/*.xmv` | 68 | 1421.8 | 98.3 % | ASF: WMV3 1280x720 at 59.94 fps (variable frame times), WMA 2 44.1 kHz stereo | H.265 in the same ASF |
| `tracks/**/*.dat` | 148 | 1340.3 | 67.1 % | track streams; the `static.dat` files are zlib streams (`78 DA`) | LZ4 blocks (zlib ones stay) |
| `pveh/*.bgv`, `*.btv` | 134 | 346.2 | 100 % | vehicle graphics, zlib streams | as they are |
| `eatrax/*.wma` | 41 | 183.8 | 99.8 % | music, ASF WMA 2 160 kbit/s | as they are |
| `*.xwb`, `pveh/*.hwb` | 140 | 177.2 | 95.6-99.6 % | XACT wave banks (version 34), every sound XMA | as they are |
| `tracks/**/*.bgd` | 37 | 71.8 | 28.2 % | track graphics | LZ4 blocks |
| `fe/*.bin` | 30 | 68.6 | 32.7 % | front end pages, load screens | LZ4 blocks |
| `pveh/*.gin` | 180 | 24.2 | 98.7 % | | as they are |
| `data/*.txd` | 2 | 21.5 | 33.8 % | texture dictionaries | LZ4 blocks |
| `default.xex` | 1 | 7.0 | | the executable | never packed |
| rest | 22 | 4.9 | | language tables, small data, `$systemupdate` | LZ4 when 4 KB or more and under 95 % |

Wave banks: version 34 uses the same format word as version 23 (XMA tag 1 bit, channels 3, rate 18 from bit 4). All
1,996 sounds are XMA: 95.4 MB at 44.1 kHz stereo, 31.4 MB at 32001 Hz mono, 22.8 MB at 48 kHz stereo and smaller
groups at 32004, 32768, 31993, 22050 and 8000 Hz.

## 2. What is converted and why

- **Movies: H.265 inside the original ASF.** The base's stand-in kinds (`.hevc` for SFD/USM/Bink) do not apply: these
  are ASF, the kind the guide rewrites in place. `tools/burnout_media/hevc_asf_pack.py` keeps every header object byte
  for byte (the file properties' size and packet count and the data object's size and count are the only fields
  written), keeps the video stream declared as WMV3 with its sequence header, writes one H.265 access unit per original
  video object with the original presentation time and replicated data, copies every audio object byte for byte and
  whole into one packet with the send time of the packet it started in, and rebuilds the simple index (the packet of
  the last IDR at or before each second). The game's XMedia player and its WMV9 wrapper see the same stream;
  `app/src/cpu/burnout_wmv_ffmpeg.cpp` (already in the port) tells an H.265 frame by its start code and access unit
  delimiter (`LooksHevc`) and decodes it with nxvideo: NVDEC on the console, FFmpeg's software decoder when
  `burnout_movie_nvdec = 0` (Ryujinx has no NVDEC).
- **Packing: LZ4 blocks.** The track data is read while racing, so LZ4 (the fast decoder, about 590 MB/s on the
  console per the base's guide) is used everywhere: HC level 9, 256 KB blocks, a block stored raw when it does not
  shrink, files under 4 KB and files packing to 95 % or more left as they are. ZXC (`--pack zxc`) is supported by the
  tool but not the default (see section 4).
- **Audio: none converted.** Every sound is already XMA or WMA 2. XMA as Opus (`.xmo` / `.xmop`) would need an XACT
  version 34 writer that does not exist in the base, the base's reader takes only 48/48, 24/24 and 44.1/48 kHz while
  830 of this game's sounds are at 32001, 32004, 32768 or 31993 Hz, and the whole audio set is 177 MB of 3.8 GB: too
  little to save for the risk to engine sounds and loops. WMA 2 music has no stand-in kind at all. The SDK's Opus
  support (`rexopus`) is linked once devkitPro's `switch-libopus` is installed; nothing in this game uses it yet.
- **Never touched:** `default.xex` and any `.xex`/`.xexp` (the NRO maps the module), zlib-compressed files (the
  95 % rule keeps them), files under 4 KB.

## 3. Movie quality (measured)

NVENC (RTX 3070) `hevc_nvenc -preset p7 -tune hq -multipass fullres -rc vbr -spatial-aq 1 -bf 0 -g 120 -forced-idr 1
-no-scenecut 1 -aud 1 -profile:v main`, `-maxrate 1.5x -bufsize 2x`, parameter sets before every IDR
(`dump_extra=freq=keyframe`). PSNR is Y against FFmpeg's decode of the original WMV3, every 30th frame, every 4th row.

| Movie | Source video | 35 % | 50 % | 65 % | CQ 24 | CQ 28 |
| --- | --- | --- | --- | --- | --- | --- |
| `BG1_N.xmv` (menu background, 75 s) | 9.6 Mbit/s | 34.72 dB mean / 26.12 low, 37.9 % size | 36.20 / 28.76, 52.5 % | 37.53 / 31.38, 67.1 % | 38.48 / 32.30, 84.5 % | 35.92 / 28.62, 53.5 % |
| `EA_E_N.xmv` (logo) | 0.47 Mbit/s | 71.9 / 58.0 (200 kbit/s floor) | | | | |
| `CREDS_N.xmv` | | kept at the first step that met the floor (manifest) | | | | |

The base's 35 % is not enough for this game's racing footage. The packer therefore walks a ladder of 35, 50, 65 and
80 % of the original video bitrate and keeps the first step whose mean PSNR is at least 37 dB and whose lowest sampled
frame is at least 30 dB; a movie that meets neither, or would not save 5 %, stays WMV3 (the game's own path plays it).
The settings and each movie's ladder are in `game_root/media_manifest.json`.

## 4. Runtime contracts checked

- Lookup: `host_path_device.cpp` `AnswerRank` puts a re-encoded stand-in first, then plain `NAME`, then `NAME.lz4b`;
  `host_path_entry.cpp` warns and uses the plain file when `NAME` and `NAME.lz4b` are both present. The packer never
  leaves both (it removes the other form of each file it writes). The movies keep their own names.
- Sizes: a `NAME.lz4b` answers with the size in its header (the original's). The VFS index (version 4,
  `host_path_index.cpp`) keeps the SD size and the stand-in's logical size, so later starts load from the index; an
  index made for the plain disc does not validate against the compressed folder and is rebuilt by one full scan.
- Writes and mapping: the game folder is a read-only device; `OpenMapped` is used only for the executable
  (`user_module.cpp`), which is never packed.
- Mods (PR #14, not on this branch): a mod file overlays a game name; if the loader looks names up through the same
  device, a packed game file is still answered by its `.lz4b`. To be checked when the two branches meet.

## 5. Validation so far (2026-11-28)

- Host: every `.lz4b` decompressed and compared block by block when written (194 files); the SDK's own reader
  (`tools/test_lz4_blocks.cpp` against `sdk/src/filesystem/lz4_blocks.cpp`) read 19 packed files whole and with 2,000
  random reads each (parts of blocks, runs across block boundaries, past the end): all equal. Every movie passed
  `hevc_asf_pack.py`'s check: same media objects in the same order and times, audio objects and header objects byte
  for byte, one access unit per frame with a delimiter first, IDR first, decoded frame count equal to the original's.
  66 movies met the floor at 35 %, one at 50 %, `BG1_N.xmv` at 65 %; lowest mean PSNR 37.2 dB.
- Staging: 804 files, no `NAME` beside `NAME.lz4b`, no partial files, no failures.
- PC (run `media_pc1`, the base-sync PC build, compressed game_root): mounted with a full scan in 129 ms and wrote the
  index; the `.lz4b` files opened as their originals. The PC build has no H.265 decoder and the intro movie then waited
  for ever (the game loop at about 2,500 fps on it). Fixed in `burnout_wmv_ffmpeg.cpp`: an H.265 frame without a
  picture is answered with a black picture, so the player keeps its clock. The PC was not run again with the fix (the
  owner asked to go on with the Switch).
- Switch: everyday (archive b018) and guard (b019) builds with nxvideo linked (devkitPro's `switch-ffmpeg` 7.1 with
  nvtegra, `switch-libopus` 1.3). Not run in Ryujinx (owner's call).
- Console (the owner, 2026-11-28 02:15 and 02:32 CST, OLED; the first run partly overclocked, the second at CPU 1581 /
  GPU 768 / memory 1600 MHz; logs `renut_029.log` everyday, `renut_030.log` guard, quoted here, kept locally):
  - Every movie opened on NVDEC and closed with every frame decoded: intros 81, 122, 118, 74 / 60 frames, "0 not,
    0 damaged"; no black-picture fallback line. The menu background (`BG1_N.xmv`) ran 307-308 frames in 10 s (the
    rate the game asks for, the same as with WMV3: 305-307 in the earlier hw9 logs) at 4.2-6.1 ms a frame, against
    16.7-22.6 ms a frame for FFmpeg's WMV3 decode in the hw9 and pr14_freeze logs. All pictures copied out by the VIC.
  - First start: the old index (made for the plain game_root) did not match, full scan of 873 entries in 1,824 ms, new
    index written. Second start: from the index in 182 ms.
  - Both runs reached races and the menus again (draw counts of 0.4-1.2 million per 10 s); no error lines, no crash.
    The guard build reported no differing calls. Frame rates were not compared with a control (different clocks), so
    nothing here is a speed claim. `[io] SLOW` reads of `BG1_N.xmv` and `data\Global.txd` appear as they did before.

## 6. Making a compressed game_root

```
python tools/burnout_media/compress_game_root.py <game folder> <new game_root> [--jobs 3]
python tools/burnout_media/hevc_asf_pack.py check <new game_root>/ovid/X.xmv <game folder>/ovid/X.xmv
python tools/lz4b_pack.py check <new game_root>/path/NAME.lz4b <game folder>/path/NAME
```

Needs Python 3 with `lz4` (`pip install lz4`); for movies, ffmpeg and ffprobe on PATH (NVENC, or `--encoder x265`).
The source folder is only read. Reruns redo only files whose source or settings changed. Without ffmpeg use
`--movies keep`. The SD maker does the same with `--compress` (`tools/sd_maker/sd_maker.py make ... --compress`, or
the checkbox in its window): it extracts the disc to a work folder and makes `game_root` from it.

The Switch build needs devkitPro's `switch-ffmpeg` (with nvtegra) for nxvideo, or H.265 movies show nothing (the log
says so); `switch-libopus` for the SDK's Opus.
