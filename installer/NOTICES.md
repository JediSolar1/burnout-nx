# Third-party notices

burnout-nx-installer is adapted from
[renut_nx_ultimate_installer](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_installer) by ChanseyIsTheBest
(GPL-3.0), itself built from kameo-nx-installer, rr6-nx-installer, katamari-nx-installer, bejeweled3-nx-installer,
sa2-nx-installer, vivapinata-nx-installer and nfsmw-nx-installer. That project's full notices are kept unchanged in
[upstream/NOTICES.upstream.md](upstream/NOTICES.upstream.md), and its README in
[upstream/README.upstream.md](upstream/README.upstream.md).

The parts of it this page uses:

| Component | Where | License |
|---|---|---|
| renut_nx_ultimate_installer and the installers it credits (ChanseyIsTheBest): the page's flow, the worker, the disc image reader, the game file check, the LZ4 block files, the worker pool, the test server | `app.js`, `worker.js`, `lib/xiso.js`, `lib/game_check.js`, `lib/lz4b.js`, `lib/pool.js`, `serve.py`, `tools/game_files.py`, `test/check_release.py`, `tools/make_release.py` (adapted) | GPL-3.0 |
| [nfsmw-nx-installer](https://github.com/StevensND/nfsmw-nx-installer) by StevensND: the download service worker, the worker's download stream, the zip writer | `sw.js`, `worker.js`, `lib/zip.js` | GPL-3.0 |
| [defjam-sw-installer](https://github.com/R-drg/defjam-sw-installer) by R-drg (from the-simpsons-game-nx-installer and nfsmw-nx-installer): the page's look (red-edged panels, marker headings) and the update-only package | `style.css`, `index.html`, `lib/package.js` (adapted) | GPL-3.0 |
| Permanent Marker by Font Diner, through defjam-sw-installer | `fonts/PermanentMarker-Regular.ttf` | Apache-2.0 (`fonts/PermanentMarker-LICENSE.txt`) |
| The background art at the page's sides, supplied by the owner of burnout-nx (no game or console logo) | `art/side-left.webp`, `art/side-right.webp` | Not covered by this repository's licence |
| [LZ4](https://github.com/lz4/lz4) 1.10.0 by Yann Collet, unmodified, with rr6-nx-installer's exports | `wasm/src/lz4/`, `wasm/lz4.*` | BSD 2-Clause (`wasm/src/lz4/LICENSE`) |
| culdcept-nx-installer and vivapinata-nx-installer (ChanseyIsTheBest), through renut_nx_ultimate_installer: the ASF reader and writer and the movie re-encoder (the experimental movie option; `lib/burnout_movies.js` adds the port's packet layout and checks) | `lib/asf.js`, `lib/movies.js` (one progress hook and a writer hook added) | GPL-3.0 |
| [FFmpeg](https://ffmpeg.org) (culdcept-nx-installer's build): libavcodec's WMV3 decoder and libavutil, built with that decoder only | `wasm/wmv3.*`, `wasm/src/wmv3/` | LGPL-2.1-or-later |
| [Emscripten](https://emscripten.org) runtime | `wasm/lz4.mjs`, `wasm/wmv3.mjs` | MIT and NCSA |

`wasm/lz4.*` is upstream's build of `wasm/src/lz4/build.sh` (Emscripten 6.0.11), copied unchanged.

Upstream's shader chain (Pyodide, DXC, SPIRV-Cross, uam, the translator), its title-update and DLC readers, its ZXC
packer and its movie and sound re-encoders are not part of this page. The reasons are in
[docs/tools.md](docs/tools.md) and [docs/compression.md](docs/compression.md).

New in this project (GPL-3.0): `lib/burnout.js`, `lib/package.js`, `lib/outputs.js`, `lib/verify_zip.js`,
`lib/release.js`, `lib/xex.js`, `lib/lz4dec.js`, `lib/packer.js`, `pack_worker.js` (rewritten), `index.html`,
`style.css`, `icon.svg` (an original emblem, not game artwork), `tools/stamp_site.py`, `tools/ci/`, the tests and
the workflows.

The NRO is the burnout-nx port's. Its source code and the licenses of everything in it are in that repository.

Burnout is a trademark of Electronic Arts. This project is not affiliated with or endorsed by Electronic Arts,
Criterion Games, Microsoft or Nintendo.
