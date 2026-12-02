# The port's tools and where each one runs

The burnout-nx repository has about 300 tools. Most are for porting work: profiling, census and analysis scripts,
RenderDoc helpers, emulator and console drivers, code-generation passes. A player never needs those. This table covers
every tool that touches what ends up on the SD card, and where it runs for this installer.

| Port tool | What it does | Where it runs here |
|---|---|---|
| `tools/extract_iso.py` | Reads the disc image | **Browser:** `lib/xiso.js` (upstream's XDVDFS reader). Checked on the owner's disc: 803 files, 3,845,436,799 bytes, the same list and sizes as the extracted folder |
| SD maker's disc check (`tools/sd_maker`) | `default.xex` SHA-256 `5258c75d...`, title `454107DC`, executable 0.0.0.4 | **Browser:** `app.js` plus `lib/game_check.js`. The manifest's `games` list adds every file's size, so an incomplete copy is refused with the missing files named |
| `tools/make_release.ps1` | Repacks the build's stripped ELF as an NRO with its NACP, then writes `renut.toml` for `playable` / `debug`, plus the Tester flag file | **Release preparation** (`tools/ci/build_nros.ps1` calls it): `nacptool` and `elf2nro` are devkitPro tools. **Browser:** the `renut.toml` text and the flag file (`lib/burnout.js`, line for line) |
| `tools/burnout_media/compress_game_root.py` (packing) | LZ4 HC 9, 256 KB blocks, format version 1; the kinds `.dat .bgd .bin .txd .obj .loc .xbx`, 4 KB and up, kept only under 95 % | **Browser:** `lib/package.js` with `lib/lz4b.js` and LZ4 1.10.0 in WebAssembly. On the owner's disc it packed the same 194 files to exactly the same total size as the port's tool (545,509,428 to 261,026,974 bytes) |
| `tools/lz4b_pack.py check`, `tools/test_lz4_blocks.cpp` | Read packed files back | **Browser:** every block is decoded again (`lib/lz4dec.js`) and compared before it is written. **Tests:** `test/check_zip.py` decodes every block with Python's `lz4` |
| `tools/burnout_media/hevc_asf_pack.py` | Movies to H.265 inside their ASF, with a PSNR quality ladder through ffmpeg | **Not offered.** See [compression.md](compression.md) |
| Code generation, `post_codegen.py`, shader dump, `switch_shaders.ps1`, `build_switch*.bat`, PGO tools | Build the NRO from the game's executable | **Release preparation only**, on the self-hosted runner. A static page cannot run the toolchain (clang, devkitA64, CMake, hours of CPU, about 60 GB) |
| `tools/renut_release_shaders.py`, `BANJO_RENUT_RELEASE_SHADERS` | A shaderless NRO plus `deko3d_glsl.bin` beside it, which upstream's page makes in the browser | **Not used.** The port's everyday and PGO builds carry their shaders inside the NRO, and that is what has run on the console. The shaderless build has not been run for Burnout. Upstream's in-browser shader chain (translator, DXC, SPIRV-Cross, uam, Pyodide) is built from the base's tool versions, not the port's, so it would need rebuilding with Emscripten and checking on a console first |
| `tools/archive_switch_build.ps1`, `stage_switch_latest.ps1` | The owner's local build archive and staging | Not needed (`NO_ARCHIVE=1` in the pipeline) |
| `tools/stfs_extract.py`, DLC work | DLC packages | Not on `main` yet (the DLC-unlock work is in progress). The page takes no DLC |
| VFS index (`cache/vfs_index_game_root.bin`, upstream's `lib/vfs_index.js`) | Lets the first start skip the folder scan | **Left out.** The port rebuilds it on the first start: 1.8 s for 873 entries on the console, measured. Writing it here would mean matching the port's version 4 format byte for byte, with nothing to gain |

## Release preparation compared with the browser

- **In the player's browser:** reading the disc or folder, the edition and completeness checks, the NRO hash check,
  the settings files, LZ4 packing with read-back, the ZIP stream or folder write, and the package checks.
- **In release preparation (the owner's PC):** building the NROs (`tools/ci/build_nros.ps1`), the release list
  (`tools/make_release.py`), the release checks (`test/check_release.py`), and a full package test with the game
  (`test/full_node.mjs` plus `test/check_zip.py`).
- **In GitHub's cloud (no game data):** unit tests, the release-file hash check, stamping and deploying the site.
