# Compression on this page

The page offers only what the port's runtime is known to read and what has run on a console:

| Option | Output | Why it is safe |
|---|---|---|
| No compression | The disc's files as they are, about 3.9 GB | What every port build reads |
| Pack game data (LZ4) (default, the owner's choice 2026-11-28) | `NAME.lz4b` (RXLZ4BLK version 1, LZ4 HC 9, 256 KB blocks) for the kinds and rule of the port's `compress_game_root.py`. Saves about 271 MB | The port's SDK reads these as `NAME` (`lz4_blocks.h`). The owner's console runs of 2026-11-28 used a game_root packed this way (the port's `docs/media-compression-burnout.md`). The page's output is the same set of files at the same sizes as the port's tool |

The 95 % rule needs the packed size before the file is written. Packable files are at most 29 MB on this disc, so each
one is packed in memory first (`lib/package.js`, limit 256 MB) and written either packed or as it is. A packed file
never sits beside its plain name, because the console prefers the plain one.

The option is disabled for a release whose manifest entry says `capabilities.lz4b: false`. Every release since the
base sync can read packed files.

## Experimental: movies to H.265 (off by default, the owner asked for it 2026-11-28)

The port plays H.265 in its ASF movie files on NVDEC (`burnout_wmv_ffmpeg.cpp`). The port's own encoder
(`hevc_asf_pack.py`) walks a quality ladder (35/50/65/80 % of the bitrate, kept at mean PSNR at least 37 dB and worst
frame at least 30 dB, measured with ffmpeg). A browser cannot run that measurement, so the page's option
(`lib/burnout_movies.js`) does this instead:

- upstream's re-encoder (`lib/movies.js`, `lib/asf.js`, `wasm/wmv3`: FFmpeg's WMV3 decoder, the browser's WebCodecs
  H.265 encoder) at one fixed step, **65 %** (what the hardest movie, the menu background, needed), a keyframe every
  120 frames;
- each new file checked the way `hevc_asf_pack.py check` checks one, except for PSNR: the same media objects in the same
  order and times, the audio objects and every header object except the file properties byte for byte, every video
  frame an H.265 access unit with a delimiter first, the first frame an IDR, and parameter sets before every IDR;
- a movie that fails, or saves under 5 %, stays WMV3, which every NRO plays.

The option is off unless the browser has an H.265 encoder and the release's NRO plays H.265
(`capabilities.hevc_movies`). What was measured on the owner's PC is in [validation.md](validation.md). A package made
this way has **not** run on a console.

## Not offered, and why

- **Audio to Opus:** the port converts none. Its sounds are in XACT version 34 wave banks with rates the base's
  Opus reader does not take (32001 Hz and others), and its music is WMA 2, which has no stand-in format.
- **ZXC:** supported by the port's SDK but not its default. Nothing measured it on this game's read pattern.
- **Shader conversion:** see [tools.md](tools.md). The port's NROs carry their shaders.
