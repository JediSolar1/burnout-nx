# Releases: setup, publishing and updating

## The open decision: does the site give out NROs?

An NRO holds the port's recompiled game code. The owner's rule in the port repository (`docs/releases.md`) has been
that NROs are never uploaded. A GitHub Pages site is public even when its repository is private, so a published NRO
is a public download. The upstream installer publishes its NROs this way.

The page and the tools support both answers. The choice is made per release, and it can change later without code
changes:

- **Not published (default):** `release/manifest.json` names each variant's NRO by its SHA-256 and size only. The page
  asks the player for the file under Advanced options. It accepts only that exact file, and it names the release and
  variant it belongs to. The site then contains no game code.
- **Published:** `tools/make_release.py --publish` copies the NROs to `release/builds/<id>/<variant>/burnout-nx.nro`.
  The page downloads the one for the chosen variant ("precompiled") and checks its SHA-256. The release workflow
  publishes only when the run's `publish` input is true **and** the repository variable `ALLOW_NRO_PUBLISH` is `true`.

Until the owner decides, keep `ALLOW_NRO_PUBLISH` unset.

## Setting up GitHub Pages (once)

1. Create the repository (for example `JediSolar1/burnout-nx-installer`) and push this folder's `main`.
2. Settings > Pages > Build and deployment > Source: **GitHub Actions**. The `Pages` workflow tests, stamps
   (`tools/stamp_site.py`) and deploys on every push to `main`. It then checks the deployed release files against the
   manifest (`test/check_release.py <page URL>`).
3. A Pages site from a private repository needs a paid GitHub plan, and the site is public either way.

The page needs no special headers. It uses no `SharedArrayBuffer`, so it needs no COOP or COEP, which GitHub Pages
cannot set. Every URL is relative, so it works under `https://<user>.github.io/<repo>/`. The service worker's scope is
the repository path, and it only streams downloads. It caches nothing. Each deploy gives every page file a URL of its
own (`?v=<commit>`), so a browser can never run new and old page code together. `site.json` triggers a reload prompt
when a newer page is published. Release files live under `builds/<id>/`, ids are never reused, and every file is
checked by SHA-256.

## The self-hosted runner (once, on the owner's PC)

GitHub's own machines cannot build the NRO. Code generation and the shader dump read the game's `default.xex` and disc
files, which must never go to GitHub, and the build needs about 60 GB and hours. The `NRO release` workflow therefore
runs only on a runner labelled `burnout-build`:

1. Repository Settings > Actions > Runners > New self-hosted runner (Windows). Follow GitHub's steps and add the label
   `burnout-build`. Run it as a service under the owner's account. This is a system change for the owner to make.
2. Make a **separate** checkout of `JediSolar1/burnout-nx` used only by the pipeline, prepared as the port's
   `BUILDING.md` describes (tools, `app\assets` linked to the game, `out\deko3d_tools`). `build_nros.ps1` refuses a
   checkout with uncommitted changes, so it can never touch working copies.
3. Set two environment variables for the runner service: `BURNOUT_PORT_WORKSPACE` (that checkout) and
   `BURNOUT_GAME_DIR` (the extracted disc). These are local paths, not secrets.

`build_nros.ps1` waits while another build (ninja, clang, cmake) runs, so there is one heavy build at a time. The
workflow uses no secret. Its `GITHUB_TOKEN` only pushes a branch and opens a pull request in this repository, and the
port checkout uses the PC's own git credentials. Nothing reaches the website except `release/`.

## Publishing a new port release

**Automated:** Actions > NRO release > Run workflow, with the port ref (branch, tag or commit), the number
`X.Y.Z` (the port's numbering rule; an id is used once) and whether to publish NROs. Or send a `repository_dispatch` of
type `burnout-port-release` with `{ "ref", "version", "notes" }` from the port repository. The workflow:

1. builds the everyday NRO at that commit and packs General (`-Kind playable`) and Tester (`-Kind debug`) with the
   port's `make_release.ps1`;
2. adds the release to `release/manifest.json`, with the commit, both NRO hashes, the disc's file list, and the NROs
   if publishing is allowed;
3. runs the unit tests, the release check, and a full Tester + LZ4 package of the real game checked by
   `test/check_zip.py` (on the runner; the ZIP is deleted afterwards);
4. opens a pull request `release/<version>`. Merging it deploys the release.

**By hand,** for a release already built (for example a PGO build, which needs a console training run and cannot be
automated):

```
python tools/make_release.py --version 0.2.0 --commit <sha> --general-nro <general NRO> --tester-nro <tester NRO> --general-kind pgo-use --tester-kind pgo-use --game <extracted disc> [--publish] [--hevc-movies]
python test/check_release.py --dir release
git add release/manifest.json   (and release/builds/<id> with -f, only if published)
```

Each NRO stays matched to its release. The manifest entry holds both variants' hashes, the build kind, the commit and
the capabilities (`lz4b`, `hevc_movies`). The page shows the version and commit, and `INSTALLER_INFO.txt` in the
package records them. The port's NROs carry their own shaders, so a release has no separate shader files to keep
matched.

## 0.5.0: the NRO at the port's release address, and mods

From 0.5.0 the installer lives in the port's repository (`installer/`), and a release can name its NRO by an https
address instead of hosting it on the page:

```
python tools/make_release.py --version 0.5.0 --commit <sha> --general-nro <the exact NRO> --game <extracted disc> --nro-url https://github.com/JediSolar1/burnout-nx/releases/download/pre-releases/burnout-nx.nro --mod jukebox=<the Jukebox folder with its built module>
python test/check_release.py --dir release
```

- The manifest still holds the NRO's SHA-256, taken from the file given to `--general-nro`. The page accepts only
  that exact file, from the address or from the player. **The file at the address must be replaced with the same
  build the manifest names**, or every player gets the "not this release's file" message. The page shows the title
  and version it read from a refused NRO so the player can tell which release they hold.
- A browser can read a file from another site only when that site allows it. GitHub's release downloads do not send
  that permission, and a private repository's need a sign-in. The page then stops before writing anything, shows the
  download link and takes the downloaded file from the player. This was the tested path (docs/validation.md).
- `--mod` copies the mod's folder to `release/builds/<id>/mods/<mod>/` with each file's size and SHA-256. A `config/`
  folder and the player's songs are never taken, so an install over an older one keeps the player's settings. A
  plugin's module is a build output: publishing it is the owner's decision, as for the NROs.
- The page's Mods box lists what the release offers (today: Jukebox). The shader cache option is there when the
  release carries a `shader-cache.zip` made with its exact NRO (`--shader-cache`, README.md "Shader cache").

`release/manifest.json` in the repository lists no 0.5.0 release yet: it is added when the 0.5.0 NRO exists and the
owner has decided where it is hosted.

## Precompiled compared with compiled

The page never compiles. "Precompiled" means the site's own NRO for that release. "Your own NRO" means a file the
player has, which must be byte for byte the release's (for example one the owner handed out, or one built from the
same commit with the same toolchain; a build on another PC usually differs in bytes and is refused). Compiling is the
port's `BUILDING.md`.
