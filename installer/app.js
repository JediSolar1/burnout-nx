// burnout-nx-installer: the page. The player chooses their disc image (lib/xiso.js) or extracted folder, a variant and
// the options; worker.js makes the package (lib/package.js) and sw.js serves the zip as a download, or the worker writes
// it to a folder. Everything about the port comes from lib/burnout.js and release/manifest.json (tools/make_release.py).
// From renut_nx_ultimate_installer's app.js (rr6-nx-installer, kameo-nx-installer, bejeweled3-nx-installer,
// ChanseyIsTheBest; nfsmw-nx-installer's download flow, StevensND; GPL-3.0).
import { listXiso } from './lib/xiso.js';
import { checkGameFiles, describeProblems, optionalPaths } from './lib/game_check.js';
import { NRO_NAME, ROOT, STAND_IN, TITLE_ID, VARIANTS } from './lib/burnout.js';
import { checkManifest, buildsFor, hosted, identifyNro, latestBuild, modsOf, nroInfo, nroUrl, remote, shaderCacheOf } from './lib/release.js';
import { xexInfo } from './lib/xex.js';
import { verifyZip } from './lib/verify_zip.js';
import { canEncodeHevc } from './lib/movies.js';

const SITE_VERSION = '__SITE_VERSION__';  // tools/stamp_site.py writes the deployed commit here
const $ = (id) => document.getElementById(id);
const radios = (name) => [...document.querySelectorAll(`input[name=${name}]`)];
const picked = (name) => radios(name).find((r) => r.checked)?.value;

// A test page on this computer may name another release folder (?release=out/release_test/); never another site.
const local = ['localhost', '127.0.0.1', '[::1]'].includes(location.hostname);
const asked = new URLSearchParams(location.search).get('release');
const RELEASE_BASE = local && asked && /^[\w/.-]+\/$/.test(asked) && !asked.includes('..') ? `./${asked}` : './release/';

const state = { manifest: null, game: null, xexSha: null, disc: '', build: null, nroFile: null, nroBuild: null,
                busy: false, expected: null, zipName: null, lastResult: null, modsFor: undefined };

// ---------- the log ----------
const logLines = [];
function log(text, error = false) {
  const stamp = new Date().toTimeString().slice(0, 8);
  logLines.push(`${stamp} ${error ? 'ERROR ' : ''}${text}`);
  const line = document.createElement('div');
  line.textContent = `${stamp} ${text}`;
  if (error) line.className = 'error';
  $('log').appendChild(line);
  $('log').scrollTop = $('log').scrollHeight;
}
$('copy-log').addEventListener('click', async () => {
  try {
    await navigator.clipboard.writeText(logLines.join('\n'));
    $('copy-log').textContent = 'Copied';
  } catch {
    $('copy-log').textContent = 'Copy failed: use Save';
  }
  setTimeout(() => { $('copy-log').textContent = 'Copy logs'; }, 2000);
});
$('save-log').addEventListener('click', () => {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(new Blob([logLines.join('\n') + '\n'], { type: 'text/plain' }));
  a.download = `burnout-nx-installer-log-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, '-')}.txt`;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 5000);
});

const size = (n) => (n >= 1 << 30 ? `${(n / (1 << 30)).toFixed(2)} GB` : `${(n / (1 << 20)).toFixed(0)} MB`);
async function sha256(blob) {
  const d = new Uint8Array(await crypto.subtle.digest('SHA-256', blob instanceof Uint8Array ? blob : await blob.arrayBuffer()));
  return Array.from(d, (b) => b.toString(16).padStart(2, '0')).join('');
}
function show(box, cls, text) {
  box.hidden = false;
  box.className = `detected ${cls}`;
  box.textContent = text;
}

// ---------- the browser ----------
const can = {
  worker: typeof Worker !== 'undefined',
  serviceWorker: 'serviceWorker' in navigator && window.isSecureContext,
  dir: typeof window.showDirectoryPicker === 'function',
  subtle: !!window.crypto?.subtle,
};
(function compat() {
  const issues = [];
  if (!can.subtle) issues.push('this page must be opened over https (or from this computer) to check files');
  if (!can.worker) issues.push('this browser cannot run background workers');
  if (!can.serviceWorker) issues.push('this browser cannot stream the ZIP download (no service workers here: a private window, or an old browser)');
  if (/Android|iPhone|iPad|Mobile/i.test(navigator.userAgent)) issues.push('phones and tablets are not suitable for a 4 GB package: use a computer');
  if (!can.dir) {
    $('dir-row').classList.add('disabled');
    $('dir-row').querySelector('input').disabled = true;
    $('dir-note').textContent = '(not available in this browser: use Chrome or Edge on a computer, or the ZIP)';
  }
  if (issues.length) {
    $('compat').hidden = false;
    $('compat').textContent = `Browser check: ${issues.join('; ')}. Chrome or Edge on a computer is recommended.`;
  }
})();

// ---------- the page's own version (no mixing of old and new files after a deploy) ----------
fetch('./site.json', { cache: 'no-store' }).then((r) => (r.ok ? r.json() : null)).then((s) => {
  if (s?.version) $('site-version').textContent = `Page ${s.version.slice(0, 12)}.`;
  if (s?.version && !SITE_VERSION.startsWith('__') && s.version !== SITE_VERSION) $('reload').hidden = false;
}).catch(() => {});
$('reload-button').addEventListener('click', () => location.reload());

// ---------- the release list ----------
const manifestReady = fetch(`${RELEASE_BASE}manifest.json`, { cache: 'no-cache' })
  .then((r) => { if (!r.ok) throw new Error(`HTTP ${r.status}`); return r.json(); })
  .then((m) => {
    state.manifest = checkManifest(m);
    const latest = m.builds.find((b) => b.id === m.latest) || m.builds[m.builds.length - 1];
    if (latest) {
      $('version').textContent = `Port release ${latest.version}`;
      if (latest.commit) { $('commit').hidden = false; $('commit').textContent = `commit ${latest.commit.slice(0, 12)}`; }
    } else {
      $('version').textContent = 'No port release published yet';
    }
    refresh();
    return m;
  })
  .catch((e) => {
    $('version').textContent = 'Release list unavailable';
    log(`The release list could not be loaded (${e.message}). Reload the page; if it stays, the site is being updated.`, true);
    throw e;
  });
manifestReady.catch(() => {});

// ---------- step 1: the game ----------
const MAGIC_HINTS = [
  [[0x50, 0x4b, 0x03, 0x04], 'a ZIP archive: extract it first, then choose the .iso or the extracted folder'],
  [[0x37, 0x7a, 0xbc, 0xaf], 'a 7z archive: extract it first, then choose the .iso or the extracted folder'],
  [[0x52, 0x61, 0x72, 0x21], 'a RAR archive: extract it first, then choose the .iso or the extracted folder'],
  [[0x4c, 0x49, 0x56, 0x45], 'an Xbox Live package (LIVE): Games on Demand and other packages are not supported. Use the disc image'],
  [[0x43, 0x4f, 0x4e, 0x20], 'an Xbox 360 package (CON): Games on Demand and other packages are not supported. Use the disc image'],
  [[0x50, 0x49, 0x52, 0x53], 'an Xbox Live package (PIRS): not supported. Use the disc image'],
  [[0x58, 0x45, 0x58, 0x32], 'the game\'s program alone: choose the whole extracted folder instead'],
  [[0x43, 0x49, 0x53, 0x4f], 'a compressed CSO/CISO image: decompress it to a plain .iso first'],
];

async function describeFile(file) {
  const head = new Uint8Array(await file.slice(0, 4).arrayBuffer());
  const hit = MAGIC_HINTS.find(([m]) => m.every((b, i) => head[i] === b));
  if (hit) return `${file.name} is ${hit[1]}.`;
  if (/\.(cci|cso|god|xex|zar)$/i.test(file.name)) return `${file.name}: this format is not supported. Use a plain .iso or the extracted folder.`;
  return `${file.name} is not an Xbox 360 disc image. Choose a plain .iso of the Burnout Revenge disc, or the extracted folder.`;
}

function resetGame() {
  state.game = null;
  state.partial = false;
  state.build = null;
  refresh();
}

// list: [{ path, size, file, offset? }]
async function chooseGame(list, what) {
  resetGame();
  const total = list.reduce((n, e) => n + e.size, 0);
  $('chosen').textContent = `${what}: ${list.length} files, ${size(total)}`;
  log(`Chosen: ${what} (${list.length} files, ${size(total)}).`);
  const xex = list.find((e) => e.path.toLowerCase() === 'default.xex');
  if (!xex) {
    show($('detected'), 'bad', 'There is no default.xex here. Choose the folder the disc was extracted to (the one with default.xex in it), or the disc image.');
    return;
  }
  if (list.some((e) => STAND_IN.test(e.path))) {
    show($('detected'), 'bad', 'This folder holds packed files (.lz4b): it is a game_root a tool already made for the Switch, not the disc. ' +
         'Choose the original disc image or the folder the disc was extracted to.');
    return;
  }
  show($('detected'), '', 'Checking default.xex...');
  const blob = xex.offset === undefined ? xex.file : xex.file.slice(xex.offset, xex.offset + xex.size);
  let bytes;
  try {
    bytes = new Uint8Array(await blob.arrayBuffer());
  } catch (e) {
    show($('detected'), 'bad', `default.xex could not be read (${e.message}). Keep the files where they were and choose them again.`);
    return;
  }
  const hash = await sha256(bytes);
  let m;
  try { m = await manifestReady; } catch {
    show($('detected'), 'bad', 'The release list could not be loaded, so the game cannot be checked. Reload the page.');
    return;
  }
  const builds = buildsFor(m, hash);
  if (!builds.length) {
    const info = xexInfo(bytes);
    let why;
    if (info?.titleId && info.titleId !== TITLE_ID) why = `This is not Burnout Revenge for Xbox 360: its default.xex is title ${info.titleId}, the port needs ${TITLE_ID}.`;
    else if (info?.titleId) why = `This is Burnout Revenge (title ${TITLE_ID}), but another edition or region (executable ${info.version}). The port supports only the edition it was made from (executable 0.0.0.4, the North American disc), because every address in it belongs to that file.`;
    else why = 'This default.xex is not an Xbox 360 executable the port knows.';
    show($('detected'), 'bad', `${why}\nIts SHA-256: ${hash}`);
    log(`Refused: default.xex SHA-256 ${hash}${info?.titleId ? `, title ${info.titleId} ${info.version}` : ''}.`, true);
    return;
  }
  const game = m.games[hash];
  const problems = describeProblems(checkGameFiles(list, game.files, optionalPaths({})));
  state.game = list;
  state.xexSha = hash;
  state.disc = `${what} (${game.edition})`;
  state.partial = !!problems;
  if (problems) {
    show($('detected'), 'bad', `${problems}\nThe update package (step 4) can still be made from this default.xex.`);
    log(problems, true);
    fillReleases();
    refresh();
    return;
  }
  show($('detected'), 'good', `Burnout Revenge, ${game.edition}: supported. All ${Object.keys(game.files).length} game files are there.`);
  log(`Supported: ${game.edition}; every game file there with the right size.`);
  fillReleases();
  refresh();
}

$('iso').addEventListener('change', async (event) => {
  const [file] = event.target.files;
  event.target.value = '';
  if (!file) return;
  const read = async (offset, length) => new Uint8Array(await file.slice(offset, offset + length).arrayBuffer());
  try {
    const files = await listXiso(read, file.size);
    if (!files) {
      resetGame();
      $('chosen').textContent = file.name;
      show($('detected'), 'bad', await describeFile(file));
      return;
    }
    await chooseGame(files.map((f) => ({ path: f.path, size: f.size, file, offset: f.offset })), file.name);
  } catch (error) {
    resetGame();
    show($('detected'), 'bad', `${file.name}: ${error.message}. The image may be incomplete: check its size against the original dump.`);
  }
});

$('folder').addEventListener('change', async (event) => {
  const files = [...event.target.files];
  event.target.value = '';
  if (!files.length) return;
  const top = files[0].webkitRelativePath.split('/')[0];
  // the folder that holds default.xex: the chosen one, or the shallowest one inside it
  const xexes = files.filter((f) => /(^|\/)default\.xex$/i.test(f.webkitRelativePath))
    .sort((a, b) => a.webkitRelativePath.split('/').length - b.webkitRelativePath.split('/').length);
  if (!xexes.length) {
    resetGame();
    $('chosen').textContent = `${top}: ${files.length} files`;
    const iso = files.find((f) => /\.iso$/i.test(f.name));
    show($('detected'), 'bad', iso ? `There is no extracted game here, but there is a disc image (${iso.name}): use "Choose a disc image" for it.`
      : 'There is no default.xex in this folder. Choose the folder the disc was extracted to.');
    return;
  }
  const base = xexes[0].webkitRelativePath.slice(0, -'default.xex'.length);
  const inside = files.filter((f) => f.webkitRelativePath.startsWith(base));
  await chooseGame(inside.map((file) => ({ path: file.webkitRelativePath.slice(base.length), size: file.size, file })),
                   base.replace(/\/$/, '') || top);
});

// ---------- the release and the program ----------
function fillReleases() {
  const m = state.manifest;
  const sel = $('release-select');
  sel.textContent = '';
  const list = buildsFor(m, state.xexSha);
  for (const b of [...list].reverse()) {
    const o = document.createElement('option');
    o.value = b.id;
    o.textContent = `${b.version}${b.id === m.latest ? ' (latest)' : ''}${b.commit ? `, commit ${b.commit.slice(0, 8)}` : ''}`;
    sel.appendChild(o);
  }
  $('release-row').hidden = list.length < 2;
  const latest = latestBuild(m, state.xexSha);
  sel.value = latest?.id || '';
  state.build = latest;
}
$('release-select').addEventListener('change', () => {
  state.build = state.manifest.builds.find((b) => b.id === $('release-select').value) || null;
  refresh();
});

$('nro-file').addEventListener('change', async (event) => {
  const [file] = event.target.files;
  event.target.value = '';
  state.nroFile = null;
  state.nroBuild = null;
  if (!file) return refresh();
  const box = $('nro-detected');
  show(box, '', `Checking ${file.name}...`);
  const bytes = new Uint8Array(await file.arrayBuffer());
  const info = nroInfo(bytes);
  if (!info) { show(box, 'bad', `${file.name} is not a Switch homebrew program (NRO).`); return refresh(); }
  const hash = await sha256(bytes);
  const m = await manifestReady;
  const hit = identifyNro(m, hash);
  if (!hit) {
    show(box, 'bad', `${file.name} (${info.title || 'no title'} ${info.version || ''}) is not an NRO of any release on this page.\n` +
         `Its SHA-256: ${hash}\nOnly a release's exact NRO is accepted, so the package is one that release was tested as.`);
    return refresh();
  }
  state.nroFile = file;
  state.nroBuild = hit;
  if (hit.build.xex_sha256 === state.xexSha || !state.xexSha) {
    state.build = hit.build;
    if (!$('release-row').hidden) $('release-select').value = hit.build.id;
  }
  show(box, 'good', `${file.name}: release ${hit.build.version}${hit.build.commit ? ` (commit ${hit.build.commit.slice(0, 12)})` : ''}, ` +
       `${hit.build.variants.general?.nro_sha256 === hit.build.variants.tester?.nro_sha256 ? 'the NRO of both variants (General Release and Tester)' : `${VARIANTS[hit.variant].name} NRO`}.`);
  refresh();
});

// ---------- the mods a release offers (0.5.0) ----------
// Shown in the Mods box, greyed out, until the mod is ready to be offered (an entry in the release list with the same
// id replaces it).
const WIP_MODS = [
  { id: 'multiplayer', name: 'Multiplayer',
    summary: 'Online play through a lobby server. Not offered by the installer yet: it is still being tested.' },
];
function fillMods(b) {
  state.modsFor = b?.id || null;
  const box = $('mods-list');
  box.textContent = '';
  let mods = [];
  try { mods = b ? modsOf(b) : []; } catch (e) { log(e.message, true); }
  for (const m of mods) {
    const label = document.createElement('label');
    label.className = 'option';
    const input = document.createElement('input');
    input.type = 'checkbox';
    input.name = 'mod';
    input.value = m.id;
    input.checked = m.default;
    const span = document.createElement('span');
    const name = document.createElement('strong');
    name.textContent = `${m.name}${m.version ? ` ${m.version}` : ''}`;
    const text = document.createElement('span');
    text.className = 'muted';
    const bytes = m.files.reduce((n, f) => n + f.size, 0);
    text.textContent = `${m.summary} (${m.files.length} files, ${Math.max(1, Math.round(bytes / 1024))} KB, in ${ROOT}/mods/${m.id}/)`;
    span.append(name, document.createElement('br'), text);
    label.append(input, span);
    box.appendChild(label);
  }
  // Mods that are shown but cannot be chosen yet: always listed, greyed out, never put in a package.
  for (const w of WIP_MODS) {
    if (mods.some((m) => m.id === w.id)) continue;
    const label = document.createElement('label');
    label.className = 'option disabled';
    const input = document.createElement('input');
    input.type = 'checkbox';
    input.disabled = true;
    const span = document.createElement('span');
    const name = document.createElement('strong');
    name.textContent = w.name;
    const tag = document.createElement('em');
    tag.className = 'tag';
    tag.textContent = 'Work in progress';
    const text = document.createElement('span');
    text.className = 'muted';
    text.textContent = w.summary;
    span.append(name, ' ', tag, document.createElement('br'), text);
    label.append(input, span);
    box.appendChild(label);
  }
  $('mods-note').textContent = !b ? 'Choose your game files to see the mods this release offers.'
    : mods.length ? 'A mod can be switched off later in the game (Pause, Options, MODS). Your songs and mod settings on the card are never replaced.'
      : `Release ${b.version} offers no mods on this page.`;
}
// ---------- the shader cache a release offers (0.1.1) ----------
// Offered only with the exact program it was made with (lib/release.js shaderCacheOf); ticked until the player unticks it.
function fillShaders(b, variant) {
  let cache = null;
  try { cache = b ? shaderCacheOf(b, variant) : null; } catch (e) { if (state.shadersFor !== b.id) log(e.message, true); }
  state.shadersFor = b?.id || null;
  const box = $('shader-cache');
  const offered = !!cache;
  if (offered && box.disabled) box.checked = state.shadersChoice !== false;
  if (!offered) box.checked = false;
  box.disabled = !offered;
  $('shader-cache-row').classList.toggle('disabled', !offered);
  $('shader-cache-tag').hidden = offered || !b;
  const bytes = cache ? cache.files.reduce((n, f) => n + f.size, 0) : 0;
  $('shader-cache-text').textContent = offered
    ? `Adds ${cache.variants ? `${cache.variants} ` : ''}shaders already compiled on a Switch with this exact program (${size(bytes)}), so the game has ` +
      'far fewer short pauses the first time you see something new. Anything it does not hold, the game still makes as you play. ' +
      'On a card that already has a shader cache, this one takes its place.'
    : 'Lets the game start with its shaders already compiled. This release has none on this page: the game makes its own cache as you play.';
}
$('shader-cache').addEventListener('change', (event) => { state.shadersChoice = event.target.checked; });
const chosenMods = () => [...document.querySelectorAll('input[name=mod]')].filter((i) => i.checked).map((i) => i.value);

for (const r of [...radios('variant'), ...radios('compression'), ...radios('nro'), ...radios('output')]) r.addEventListener('change', refresh);
for (const r of radios('nro')) r.addEventListener('change', () => { state.nroPickedByPlayer = true; });

// What can be made with the choices as they are. Returns a reason when "Create" must stay off.
function blocker(mode = 'full') {
  const b = state.build;
  const variant = picked('variant');
  if (!state.manifest) return 'Waiting for the release list...';
  if (!state.manifest.builds.length) return 'No port release has been published on this page yet.';
  if (!state.game) return 'Choose your game files first.';
  if (!b) return 'No release on this page is made from this copy of the game.';
  if (mode === 'full' && state.partial) return 'This copy of the game is not whole (see step 1): only the update package can be made.';
  if (!b.variants[variant]) return `Release ${b.version} has no ${VARIANTS[variant].name} program.`;
  if (mode === 'full' && picked('compression') === 'lz4' && !b.capabilities?.lz4b) return `Release ${b.version} cannot read packed files: choose No compression.`;
  if (picked('nro') === 'hosted' && !hosted(b, variant)) {
    return `This site does not offer a precompiled program for release ${b.version}. Open Advanced options and choose the NRO file you have.`;
  }
  if (picked('nro') === 'file') {
    if (!state.nroFile) return 'Choose your burnout-nx.nro under Advanced options.';
    const want = b.variants[variant].nro_sha256;
    if (state.nroBuild.build.id !== b.id || b.variants[state.nroBuild.variant].nro_sha256 !== want) {
      return `The NRO you chose is release ${state.nroBuild.build.version}'s ${VARIANTS[state.nroBuild.variant].name} program, ` +
             `not release ${b.version}'s ${VARIANTS[variant].name} program.`;
    }
  }
  if (picked('output') === 'zip' && !can.serviceWorker) return 'This browser cannot stream the ZIP: use Chrome, Edge or Firefox in a normal window.';
  return '';
}

const KINDS = {
  everyday: 'the everyday build',
  'pgo-use': 'the profile-optimised build',
  'pgo-generate': 'the profile-recording build: it runs slower on purpose, and pressing HOME saves profile data to pgo/ on the card for the port\'s next optimised build',
};
const kindText = (k) => KINDS[k] || `the ${k} build`;

function refresh() {
  const b = state.build;
  const variant = picked('variant');
  // Before the game is chosen, the latest release's mods are shown so the player can see what is offered.
  const modsBuild = b || state.manifest?.builds.find((x) => x.id === state.manifest.latest) || null;
  if (state.modsFor !== (modsBuild?.id || null)) fillMods(modsBuild);
  fillShaders(modsBuild, variant);
  const anyHosted = state.manifest?.builds.some((x) => Object.values(x.variants || {}).some((v) => v.nro));
  const hostedHere = b ? hosted(b, variant) : anyHosted;
  $('nro-hosted-row').classList.toggle('disabled', !hostedHere);
  $('nro-hosted-row').querySelector('input').disabled = !hostedHere;
  const far = b && remote(b, variant);
  $('nro-hosted-note').textContent = hostedHere
    ? `(release ${b ? b.version : 'latest'}${far ? `, from ${new URL(nroUrl(location.href, b, variant)).host}` : ', from this site'}, checked by its SHA-256)`
    : '(not offered for this release)';
  // the program's source follows what the release offers, unless the player picked one themself
  if (state.manifest && !state.nroPickedByPlayer) {
    radios('nro').find((r) => r.value === (hostedHere ? 'hosted' : 'file')).checked = true;
    if (!hostedHere && state.game) $('advanced').open = true;
  }
  $('nro-file-row').hidden = picked('nro') !== 'file';
  const moviesOk = state.hevc && (!b || b.capabilities?.hevc_movies);
  $('movies-row').classList.toggle('disabled', !moviesOk);
  $('movies').disabled = !moviesOk;
  if (!moviesOk) $('movies').checked = false;
  const lz4ok = !b || b.capabilities?.lz4b;
  $('lz4-row').classList.toggle('disabled', !lz4ok);
  $('lz4-row').querySelector('input').disabled = !lz4ok;
  if (!lz4ok && picked('compression') === 'lz4') radios('compression').find((r) => r.value === 'off').checked = true;
  if (b?.variants?.[variant]) {
    const v = b.variants[variant];
    const same = b.variants.general?.nro_sha256 === b.variants.tester?.nro_sha256;
    $('variant-note').textContent = same ? `Release ${b.version}: both variants use the same program (${kindText(v.build_kind)}); only the settings differ.`
      : `Release ${b.version}: the ${VARIANTS[variant].name} program is ${kindText(v.build_kind)}.`;
  } else {
    $('variant-note').textContent = '';
  }
  const why = state.busy ? '' : blocker('full');
  const whyUpdate = state.busy ? '' : blocker('update');
  $('create').disabled = state.busy || !!why;
  $('update').disabled = state.busy || !!whyUpdate;
  $('create-note').textContent = state.busy ? 'Working. Keep this tab open.'
    : (why ? (whyUpdate ? why : `${why} The update package is ready.`) : 'Ready. A full package takes a few minutes.');
}

// ---------- step 4: the package ----------
async function downloadHelper() {
  await navigator.serviceWorker.register('./sw.js', { updateViaCache: 'none' });
  const registration = await navigator.serviceWorker.ready;
  if (!navigator.serviceWorker.controller) {
    const claimed = new Promise((resolve) => navigator.serviceWorker.addEventListener('controllerchange', resolve, { once: true }));
    registration.active.postMessage({ type: 'claim' });
    await claimed;
  }
  return navigator.serviceWorker.controller;
}
const helper = can.serviceWorker ? downloadHelper() : Promise.reject(new Error('no service worker'));
helper.catch(() => {});

function setStage(name, cls = 'active') {
  let reached = false;
  for (const li of $('stages').children) {
    li.classList.remove('active', 'failed');
    if (li.dataset.stage === name) { li.classList.add(cls); reached = true; } else if (!reached) li.classList.add('done');
  }
}

function setProgress(fraction) {
  $('progress-row').hidden = false;
  if (fraction === null) {
    $('bar').removeAttribute('value');
    $('percent').textContent = '';
  } else {
    $('bar').value = fraction;
    $('percent').textContent = `${Math.floor(fraction * 100)} %`;
  }
}

// Plain advice for the errors a player can fix.
function advice(message) {
  if (/NotAllowedError|permission/i.test(message)) return 'The browser was not allowed to write there. Choose the folder again and allow editing, or use the ZIP.';
  if (/Quota|space|NoModificationAllowed|disk full/i.test(message)) return 'The destination is full or read-only. Free about 4 GB (or unlock the SD card) and try again.';
  if (/cancelled/i.test(message)) return 'The download was stopped in the browser. Click Create Switch Package again.';
  if (/NotReadable|NotFound|could not be read/i.test(message)) return 'Your game files could not be read any more. Keep the disc image or folder where it was, choose it again, and try again.';
  if (/HTTP|fetch|network/i.test(message)) return 'A release file could not be downloaded. Check your connection and reload the page.';
  return 'Save the logs (in the Logs panel) and try again. If it happens again, send the saved logs to the port\'s testers.';
}

async function start(mode) {
  if (state.busy || blocker(mode)) return;
  const variant = picked('variant');
  const output = picked('output');
  const b = state.build;
  let dirHandle = null;
  let controller = null;
  try {
    if (output === 'dir') {
      dirHandle = await window.showDirectoryPicker({ id: 'burnout-nx-sd', mode: 'readwrite' });
      if ((await dirHandle.requestPermission({ mode: 'readwrite' })) !== 'granted') throw new Error('NotAllowedError: no permission to write there');
    } else {
      controller = await helper;
    }
  } catch (error) {
    if (error.name === 'AbortError') return;  // the player closed the folder picker
    $('status').className = 'status bad';
    $('status').textContent = `${error.message}\n${advice(error.message)}`;
    return;
  }
  state.busy = true;
  state.expected = null;
  state.zipName = `burnout-nx-${b.version}-${VARIANTS[variant].short}${mode === 'update' ? '-update' : ''}.zip`;
  refresh();
  $('stages').hidden = false;
  $('result').hidden = true;
  $('verify-zip').hidden = true;
  $('zip-result').hidden = true;
  $('tester-li').hidden = variant !== 'tester';
  $('status').className = 'status';
  $('status').textContent = '';
  setStage('program');
  setProgress(null);
  const options = { compression: mode === 'update' ? 'off' : picked('compression'), mode, movies: mode !== 'update' && $('movies').checked };
  const mods = chosenMods();
  $('mods-li').hidden = !mods.length;
  const shaders = !$('shader-cache').disabled && $('shader-cache').checked;
  $('nro-link').hidden = true;
  log(`Creating the ${mode === 'update' ? 'update' : 'full'} package: release ${b.version}, ${VARIANTS[variant].name}, ` +
      `${mode === 'update' ? 'program and settings only' : options.compression === 'lz4' ? 'LZ4 packing' : 'no compression'}, ` +
      `${mods.length ? `mods: ${mods.join(', ')}` : 'no mods'}, ${shaders ? 'precompiled shader cache' : 'no shader cache'}, ` +
      `${output === 'dir' ? `written to the folder "${dirHandle.name}"` : `downloaded as ${state.zipName}`}.`);
  const worker = new Worker(new URL('./worker.js', import.meta.url), { type: 'module' });
  const channel = output === 'zip' ? new MessageChannel() : null;
  const keepAlive = controller ? setInterval(() => controller.postMessage({ type: 'ping' }), 10000) : null;
  let wakeLock = null;
  try { wakeLock = await navigator.wakeLock?.request('screen'); } catch { /* not offered */ }
  const finish = () => {
    clearInterval(keepAlive);
    worker.terminate();
    wakeLock?.release().catch(() => {});
    state.busy = false;
    refresh();
  };
  worker.onmessage = async ({ data }) => {
    if (data.type === 'log') log(data.text);
    else if (data.type === 'stage') { setStage(data.stage); setProgress(data.stage === 'write' ? 0 : null); }
    else if (data.type === 'progress') setProgress(data.fraction);
    else if (data.type === 'start') {
      const id = `${Date.now()}-${Math.random().toString(36).slice(2)}`;
      const ack = new MessageChannel();
      const registered = new Promise((resolve) => (ack.port1.onmessage = resolve));
      controller.postMessage({ type: 'download', id, filename: state.zipName, size: null }, [channel.port2, ack.port2]);
      await registered;
      const frame = document.createElement('iframe');
      frame.hidden = true;
      frame.src = `./download/${id}/${state.zipName}`;
      document.body.appendChild(frame);
      log(`Download started: ${state.zipName}, up to ${size(data.estimate)}. Keep this page open until it finishes.`);
      worker.postMessage({ type: 'zip-open' });
    } else if (data.type === 'done') {
      setStage('verify', 'done');
      for (const li of $('stages').children) li.classList.add('done');
      setProgress(1);
      const what = `Release ${data.build.version}${data.build.commit ? ` (commit ${data.build.commit.slice(0, 12)})` : ''}, ${VARIANTS[variant].name}`;
      const packedLine = (data.packed ? ` ${data.packed} files packed, ${size(data.packedIn - data.packedOut)} saved.` : '') +
        (data.mods?.length ? ` Mods: ${data.mods.map((m) => `${m.name}${m.version ? ` ${m.version}` : ''}`).join(', ')}.` : '') +
        (data.shaders ? ' Precompiled shader cache included.' : '');
      if (output === 'zip') {
        state.expected = data.entries;
        log(`Written in ${data.seconds} s: ${state.zipName}, ${size(data.size)}, ${data.count} files, every one checked as it was written.`);
        $('status').className = 'status';
        $('status').textContent = `The ZIP has been written (${size(data.size)}). Now check it in step 5.`;
        show($('result'), 'warn', `${what}.${packedLine}\nThe ZIP is not confirmed yet: when your browser shows the download as finished, ` +
             'check it below.');
        $('verify-zip').hidden = false;
        $('step-done').scrollIntoView({ behavior: 'smooth' });
      } else {
        log(`Done in ${data.seconds} s: ${data.count} files written to "${dirHandle.name}" and read back.`);
        $('status').className = 'status good';
        $('status').textContent = 'The package is on the card and checked.';
        show($('result'), 'good', `Success. ${what}, written to "${dirHandle.name}/${ROOT}/" and read back: every file is there ` +
             `with the right size, and ${NRO_NAME} is the release's.${packedLine}`);
        $('step-done').scrollIntoView({ behavior: 'smooth' });
      }
      finish();
    } else if (data.type === 'error') {
      log(`Error: ${data.message}`, true);
      const active = [...$('stages').children].find((li) => li.classList.contains('active'));
      if (active) { active.classList.remove('active'); active.classList.add('failed'); }
      $('status').className = 'status bad';
      if (data.code === 'nro-download' || data.code === 'nro-mismatch') {
        // The program is on another site and this page could not use it from there: the player downloads it with the
        // browser itself and gives the file, which is checked by the same SHA-256.
        $('status').textContent = data.code === 'nro-download'
          ? 'This page could not download the program itself. Download it with the link below, then choose that file and click Create again.'
          : `Failed: ${data.message}`;
        const box = $('nro-link');
        box.hidden = false;
        box.textContent = '';
        if (data.code === 'nro-download' && data.url) {
          const a = document.createElement('a');
          a.href = data.url;
          a.target = '_blank';
          a.rel = 'noopener';
          a.textContent = `Download ${NRO_NAME} (release ${b.version})`;
          box.append('1. ', a, '. If the link asks you to sign in or says "not found", the file is not public yet: use an NRO you were given.',
                     document.createElement('br'), '2. Choose the downloaded file with "Choose burnout-nx.nro" above. It is accepted only if it is this release\'s exact file.');
        } else {
          box.append('Use an NRO file you have: choose it with "Choose burnout-nx.nro" above.');
        }
        state.nroPickedByPlayer = true;
        radios('nro').find((r) => r.value === 'file').checked = true;
        $('advanced').open = true;
      } else {
        $('status').textContent = `Failed: ${data.message}\n${advice(data.message)}`;
      }
      $('logs').open = true;
      finish();
    }
  };
  worker.onerror = (event) => {
    log(`Error: ${event.message || 'the background worker could not start'}`, true);
    $('status').className = 'status bad';
    $('status').textContent = `Failed: ${event.message || 'the background worker could not start'}\n` +
      'This browser may not run module workers: use a current Chrome, Edge or Firefox.';
    finish();
  };
  const transfer = channel ? [channel.port1] : [];
  worker.postMessage({
    releaseBase: new URL(RELEASE_BASE, location.href).href,
    buildId: b.id, variant, options, disc: state.disc, mods, shaders,
    nro: picked('nro') === 'file' ? { source: 'file', file: state.nroFile } : { source: 'hosted' },
    entries: state.game,
    output: output === 'dir' ? { kind: 'dir', handle: dirHandle } : { kind: 'zip', port: channel.port1 },
  }, transfer);
}
$('create').addEventListener('click', () => start('full'));
$('update').addEventListener('click', () => start('update'));

// ---------- step 5: the downloaded zip, checked ----------
$('zip-file').addEventListener('change', async (event) => {
  const [file] = event.target.files;
  event.target.value = '';
  if (!file || !state.expected) return;
  const box = $('zip-result');
  show(box, '', `Reading ${file.name}...`);
  $('vprogress-row').hidden = false;
  log(`Checking the downloaded ${file.name} (${size(file.size)})...`);
  const read = async (offset, length) => new Uint8Array(await file.slice(offset, offset + length).arrayBuffer());
  const problems = await verifyZip(read, file.size, state.expected, (f) => {
    $('vbar').value = f;
    $('vpercent').textContent = `${Math.floor(f * 100)} %`;
  });
  if (problems.length) {
    show(box, 'bad', `This ZIP is not the package that was made: ${problems.slice(0, 4).join('; ')}.\n` +
         'If the download had not finished, wait for it and check again. Otherwise create the package again.');
    log(`ZIP check failed: ${problems.slice(0, 10).join('; ')}`, true);
    return;
  }
  show(box, 'good', `Success. ${file.name} is complete: all ${state.expected.length} files are there and every byte matches.`);
  $('result').className = 'detected good';
  $('result').textContent = $('result').textContent.replace(/\nThe ZIP is not confirmed yet[\s\S]*$/, '\nThe ZIP is checked and ready to copy.');
  log(`ZIP checked: ${state.expected.length} files, every CRC-32 matches.`);
});

canEncodeHevc().then((yes) => {
  state.hevc = yes;
  if (!yes) $('movies-text').textContent = 'Not available: this browser has no H.265 encoder. Chrome or Edge with a recent graphics card has one.';
  refresh();
});
refresh();
