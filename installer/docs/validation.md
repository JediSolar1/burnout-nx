# What was validated (2026-11-28)

All runs used the owner's disc (`default.xex` SHA-256 `5258c75d...`) and local NROs, on the owner's PC. No output was
committed.

| Check | How | Result |
|---|---|---|
| Disc image reading | `test/list_disc_node.mjs` and the page, on the `.iso` | 803 files, 3,845,436,799 bytes, `default.xex` hash right |
| Extracted folder | The page's folder input (headless Chrome), the same disc extracted | Accepted, 803 files |
| Refusals | The page: a ZIP archive, an NRO given as the disc, a folder with only `default.xex` | Each named clearly ("a ZIP archive: extract it first", "not an Xbox 360 disc image", "801 of the game's 802 files are missing: data/ (all 11 files), ...") |
| Other edition or game | Unit test of `lib/xex.js` (made-up header) | Title and version read for the message. **Not tried with a real other-region disc** (none here) |
| General Release, no compression, from the ISO | The page in headless Chrome: real file input, Create, Chrome saved the streamed ZIP, the page's own ZIP check | 806 files, 3.63 GB, "every byte matches" |
| Tester, LZ4, from the folder | The same, then `test/check_zip.py` (independent Python: layout, NRO hash, settings, flag file, every file byte for byte, every LZ4 block decoded, CRCs) | OK. 194 files packed, 271 MB saved, the same files and sizes as the port's `compress_game_root.py` |
| General, LZ4, the deployed form | `tools/stamp_site.py` output served under a subpath (`/out/pages/burnout-nx-installer/`) | OK: version-stamped imports, workers, WebAssembly, service-worker download, ZIP check |
| The player's own NRO | A release with unpublished NROs (General = release-candidate-0.1.0, Tester = debug-beta-0.1.0) | The right NRO is accepted and named. The General NRO given for Tester is refused with the reason. ZIP made and checked |
| Node build of the package | `test/full_node.mjs` and `test/check_zip.py`, General/off from the ISO, Tester/LZ4 from the folder | OK |
| Release files and manifest | `test/check_release.py --dir` on published and unpublished test releases, and on the empty `release/` | OK |
| Release 0.1.0 (both NROs named by hash, not hosted) | The page with the real `release/manifest.json`: Tester update package (debug-beta-0.1.0 NRO, 4 files) and General full package with LZ4 (release-candidate-0.1.0 NRO), both downloaded and confirmed by the page | OK |
| Experimental movie re-encode | The page in headless Chrome (General, LZ4, movies ticked) on the ISO: 68 movies re-encoded, 1,422 MB to 854 MB, ZIP 2.81 GB, confirmed by the page. Then the port's own `hevc_asf_pack.py check` (structure, decoded frame count, PSNR every 30th frame) on all 68 | 68 of 68 pass the structure and frame checks. PSNR: 67 meet the port's floor (mean 37 dB, worst 30 dB); the menu background `BG1_N.xmv` measured 36.54 / 27.75, so the page now keeps it as WMV3. **Not run on a console** |
| Unit tests | `node test/unit_node.mjs` (12 tests, no game data) | OK |

**Found on the way:** the owner's extracted folder differs from the ISO by one byte, in
`language/fonts/BigDistressed.bin` at offset 167,936. Sizes match, so the page's size check accepts both. Packages made
from the ISO hold the ISO's byte.

## 0.5.0 (2026-12-02): the installer inside the port's repository, mods, the NRO from the port's release

Run from `installer/` in the port's repository, on test releases made in an ignored folder with
`tools/make_release.py --release-dir`. The NRO used was 0.4.2's local file as a stand-in (the 0.5.0 NRO did not exist
yet), so these test the page, not the 0.5.0 program.

| What | How | Result |
| --- | --- | --- |
| Unit tests | `node test/unit_node.mjs` (15 tests: 3 new for an NRO at an https address, the mods list and its path rules) | OK |
| A release with a mod and an NRO address | `make_release.py --nro-url <the port's release file> --mod jukebox=<folder>`, then `check_release.py --dir`: the 5 mod files checked by SHA-256, the NRO reported as "not checked: at another address" | OK |
| Whole package in Node, with the mod | `test/full_node.mjs ... --compression lz4 --mods jukebox`, then `test/check_zip.py --mods jukebox`: 811 entries, 5 mod files, 803 game files (194 packed), every CRC | OK |
| The page, whole package with the mod | Headless Chrome (`test/ui_cdp.mjs --mods jukebox`, LZ4) on a release with the NRO on the test server: the Mods box offered Jukebox (ticked by default), the package was downloaded (3.37 GB, 811 files) and confirmed by the page's own check | OK |
| The page, NRO address not readable | The same with a release whose NRO address cannot be reached (`--expect-nro-fallback`): the page stopped before writing anything, showed the download link and switched to "your own NRO" | OK |
| The shader cache option | Read from the page in both runs: disabled, not ticked, "Coming later" | OK |

Not done: the page against the real file at the port's `pre-releases` address (no download was made: it needs the
owner's word, and the file there may not be 0.5.0); a wrong NRO given by hand in the browser (unit-tested only).

## Not verified

- **On the Switch:** no package made by this page has run on a console or in Ryujinx. The layout, settings text and
  packing rule are the port's own, and LZ4-packed game_roots of the same format ran on the owner's console on
  2026-11-28, but this exact output has not.
- **Writing straight to a folder or SD card:** the File System Access path cannot be driven headlessly. Its code
  (old file backups, refusing a used game_root, read-back) passed unit tests on an in-memory folder only. It needs one
  manual run in Chrome or Edge.
- **Firefox and Safari:** not run. Firefox should work with the ZIP. Safari is untested.
- **GitHub Pages itself:** not deployed yet (no repository). The post-deploy `check_release.py <URL>` step will run on
  the first deploy.
- **The NRO release workflow and `tools/ci/build_nros.ps1`:** not run. They need the self-hosted runner and a prepared
  workspace, and the build would take hours on a PC that other work was using.
- **Another region's disc:** refused by design (one `default.xex`). Its message has only been unit-tested.

## The shader cache option (2026-12-19, release 0.1.1)

| What | How | Result |
| --- | --- | --- |
| Unit tests | `node --test test/unit_node.mjs`, with the new ones for the cache's place in the list and in the package | OK |
| The deploy step | `latest_release.py --shader-cache` with the real file, then `check_release.py --dir` | OK, 3 cache files checked |
| Whole package in Node | `test/full_node.mjs --shaders`, then `check_zip.py --shaders`: 810 entries, 804 game files | OK |
| The page itself | Headless Chrome (`test/ui_cdp.mjs`, no compression): the option was offered and ticked by itself, 3 files with their SHA-256 checked, and the page's own check of the 810-file ZIP passed | OK |
