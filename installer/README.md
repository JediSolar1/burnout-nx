# burnout-nx web installer

**In the port's repository since 0.5.0** (`installer/`). It was developed in its own repository,
`JediSolar1/burnout-nx-installer` (last commit taken: `0e79526`), which still serves the published page. Nothing here
is published by being committed: see "Publishing" below.

A static web page, served by GitHub Pages, that makes the Nintendo Switch package of the
[burnout-nx](https://github.com/JediSolar1/burnout-nx) port of Burnout Revenge from the player's own copy of the Xbox 360
game. Everything runs in the player's browser. The game is read from their disc image or extracted folder and written
only into the package on their computer or SD card. It is never uploaded.

The page's look follows [defjam-sw-installer](https://github.com/R-drg/defjam-sw-installer) (GPL-3.0), including its
update-only package (the NRO and settings, for a card that already has `game_root`). It is adapted from [renut_nx_ultimate_installer](https://github.com/ChanseyIsTheBest/renut_nx_ultimate_installer)
(GPL-3.0). The workflow follows that project's Zuma's Revenge installer. The port's own tools decide what goes in the
package: `tools/make_release.ps1` (variants and settings), `tools/burnout_media/compress_game_root.py` (packing) and
`docs/sd-maker.md` (layout and checks).

## What a player does

1. **Select game files:** a plain `.iso` (XGD2, XGD3 or a rebuilt image, read by `lib/xiso.js`) or the extracted
   folder. The page checks `default.xex` by its SHA-256 (the port supports one edition: title `454107DC`, executable
   0.0.0.4) and every file of the disc by name and size. It explains archives, Games on Demand packages, CSO images,
   other games and other editions.
2. **Choose a variant:** General Release (default) or Tester (frame-rate counter, log files, profiler stack sampling).
3. **Choose options:** LZ4 packing or no compression; the experimental movie re-encode; **mods** (0.5.0: the Jukebox,
   the only mod offered); and the release's precompiled **shader cache**, when it has one. Under Advanced: the port
   release, where the NRO comes from (precompiled, or the player's own file), and ZIP download or direct write to a
   folder.
4. **Create Switch Package:** shows stage progress, a percentage while bytes are written, and a collapsible log with
   Copy and Save.
5. **Copy it to the Switch:** instructions. A ZIP is confirmed only after the player gives the downloaded file back to
   the page, which reads every entry's CRC. A folder write is read back before the page reports success.

The package, rooted at the SD card:

```
switch/burnout-nx/
  burnout-nx.nro                 the chosen variant's NRO (checked by SHA-256)
  renut.toml                     the variant's settings (make_release.ps1's text)
  logs/rex/stacks_profile.flag   Tester only
  mods/jukebox/                  when the Jukebox is chosen: mod.ini, jukebox.bnx (the mod's code), README.md,
                                 custom_tracks/PUT_YOUR_SONGS_HERE.txt, tools/convert_tracks.py. Never config/ or
                                 songs: those are the player's and a package must not replace them.
  game_root/                     every disc file, as it is or as NAME.lz4b
  INSTALLER_INFO.txt             release, commit, variant, NRO hash, compression, source copy
```

## The program (NRO), 0.5.0

The release list names each NRO by its SHA-256 and says where it is: a path on this site, nothing (the player gives
it), or, new in 0.5.0, an `https://` address. The port's address is
`https://github.com/JediSolar1/burnout-nx/releases/download/pre-releases/burnout-nx.nro`.

- The page downloads the file and accepts it only if its SHA-256 is the one the list names. The file at a fixed
  address can be replaced by a newer build; the page then says so, with the title and version the file itself carries
  (its NACP), and refuses it. The list must be regenerated whenever that file changes.
- A browser page is not always allowed to read a file from another site: GitHub's release downloads send no
  cross-origin permission, and a private repository answers "not found" to anyone not signed in. When the download
  fails, the page shows the address as a link for the player to download with the browser itself, switches to "Use an
  NRO file I already have", and checks the file they choose by the same SHA-256.
- So with the repository private, or until the NRO is also placed on this site, the player-supplied file is the path
  that works. Hosting the NRO on the page's own site (`--publish`) avoids all of this and is the owner's decision.

## Mods, 0.5.0

A release may offer mods (`tools/make_release.py --mod jukebox=<folder>`). Their files are copied under
`release/builds/<id>/mods/<mod>/` with size and SHA-256 in the list; the page downloads the chosen ones, checks each,
and writes them to `switch/burnout-nx/mods/<mod>/`. A mod's module (`jukebox.bnx`) is a build output of the port's
own source (`plugins/`), with no game code or data in it. Like an NRO it is not committed (`release/builds/` is
ignored) and is published only by the owner's decision.

## Shader cache

A release may carry `shader-cache.zip`: `deko3d_shaders.bin`, its index, `pipeline_list.bin` and `shader_cache.json`, which
names the one NRO (SHA-256) the cache was compiled with on a console. `tools/make_shader_cache.py` of the port makes it; the
owner attaches it to the GitHub release. At deploy `tools/latest_release.py` takes it only when it belongs to that release's
NRO, and the page then offers the option after the game is chosen, ticked. The files go next to the NRO, each checked
against the manifest's SHA-256. A release without the file, or the player's own NRO, shows "Not for this release" and
nothing is fetched. The cache is made from the game's shaders: it is never committed (docs/publication-audit.md in the port).

## Publishing

[`.github/workflows/installer-pages.yml`](../.github/workflows/installer-pages.yml) tests the page on every pull
request and deploys it to GitHub Pages on every push to `main` that touches `installer/`, `mods/` or `plugins/`, and
every time a release is published. At each deploy it:

1. takes the repository's **latest** release (GitHub's "Latest": never a draft or a prerelease, the same release the
   in-game updater offers), downloads its `burnout-nx.nro` and checks it against the SHA-256 digest GitHub records;
2. builds the Jukebox module (`jukebox.bnx`) from that release's tag with devkitA64 (`plugins/build_plugin.py`);
3. writes the release into the site's copy of `release/manifest.json` (`tools/latest_release.py`), with the NRO and
   the Jukebox served from the site itself, and checks every file against the manifest before and after the deploy.

So a new release that changes only the NRO needs nothing more than a GitHub release with the build attached as exactly
`burnout-nx.nro`. A release that changes the game files the port reads still needs its manifest change on `main`
(`tools/make_release.py`). The NRO and the module are never committed.

The Mods box offers the release's mods (today the Jukebox, on by default). Multiplayer is always shown greyed out as
"Work in progress" and is never put in a package (`WIP_MODS` in `app.js`); an entry for it in the release list would
replace that row.

One-time setup by the owner: Settings, Pages, Source "GitHub Actions". A Pages site from a private repository needs a
paid GitHub plan and is public either way, so the deploy runs only when the repository is public or the repository
variable `INSTALLER_PAGES` is `true`. `installer/ci/nro-release.yml` is the older self-hosted NRO build workflow, kept
as an inactive copy.

## Files

| Path | What it does |
|---|---|
| `index.html`, `style.css`, `app.js` | The page: choosing the game, the checks, the options, progress, logs, the ZIP check |
| `worker.js` | Makes the package off the page's thread. It streams the ZIP to `sw.js` or writes to a folder |
| `sw.js` | Serves the ZIP as a normal download while it is written (upstream's, unchanged) |
| `pack_worker.js`, `lib/packer.js`, `lib/lz4dec.js` | LZ4 HC 9 blocks (`wasm/lz4`, LZ4 1.10.0). Every block is decoded again and compared before it is written |
| `lib/burnout.js` | Everything port-specific: layout, variants, packing rules |
| `lib/package.js` | The package itself (the page and `test/full_node.mjs` run the same code) |
| `lib/outputs.js` | ZIP output and folder output (File System Access API), with read-back |
| `lib/verify_zip.js` | Checks a downloaded ZIP against what was written |
| `lib/release.js` | The release list (`release/manifest.json`) and NRO identification |
| `lib/xiso.js`, `lib/game_check.js`, `lib/lz4b.js`, `lib/zip.js`, `lib/pool.js` | Upstream's, unchanged |
| `lib/xex.js` | Title and version of a refused `default.xex`, for the message |
| `tools/make_release.py` | Adds a port release to the manifest (release preparation) |
| `tools/latest_release.py` | Writes the latest GitHub release into the site's manifest at deploy (the Pages workflow) |
| `tools/stamp_site.py` | Builds the deployed folder with per-deploy URLs |
| `tools/ci/build_nros.ps1` | Builds both NROs on the self-hosted runner |
| `test/` | Unit tests (no game data), the full Node build, an independent Python ZIP check, the headless Chrome UI test, release checks |

## Local testing

```
python serve.py 8193 .
```

Then open http://127.0.0.1:8193/ in Chrome or Edge. On this computer only, `?release=out/release_test/` points the
page at a local test release made with `tools/make_release.py --release-dir out/release_test --publish ...`. `out/` is
ignored by git.

```
node test/unit_node.mjs
node test/full_node.mjs <game folder | iso> out/zips/x.zip --release out/release_test --variant tester --compression lz4
python test/check_zip.py out/zips/x.zip <game folder> --release out/release_test --variant tester
node test/ui_cdp.mjs --url "http://127.0.0.1:8193/?release=out/release_test/" --game <iso | folder> --variant general --compression off
python test/check_release.py [URL | --dir DIR]
```

Outputs of the tests that use the game are game data. Never commit or share them.

More: [docs/releases.md](docs/releases.md) (publishing, the NRO question, the runner, updating releases),
[docs/tools.md](docs/tools.md) (each port tool: release preparation, browser or not needed),
[docs/compression.md](docs/compression.md) (what is offered and why), [docs/validation.md](docs/validation.md) (what
was checked and what was not).

## License

GPL-3.0 ([LICENSE](LICENSE)), as the upstream installer. Third-party components and attribution:
[NOTICES.md](NOTICES.md). The upstream README and notices are kept in `upstream/`.
