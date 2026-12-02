// burnout-nx-installer: the page driven as a player uses it, in a headless Chrome over the DevTools protocol (no extra
// packages: Node's own WebSocket). It chooses the game through the page's real file input, picks the options, clicks
// Create Switch Package, lets Chrome save the streamed ZIP, then gives that ZIP to the page's own check (step 5).
//   node test/ui_cdp.mjs --url http://127.0.0.1:8193/?release=out/release_test/ --game <image.iso | folder>
//        --downloads <folder> [--variant general|tester] [--compression off|lz4] [--chrome <chrome.exe>]
//        [--mods <id>[,<id>] | --mods none] [--expect-nro-fallback]
// A folder is given to the folder input (webkitdirectory). Prints the page's log; exits 1 if the page fails.
// --mods (0.5.0): tick exactly these of the release's mods (not given: the page's defaults). The mods offered and the
//   shader cache option's state are printed either way.
// --expect-nro-fallback: the release's NRO address cannot be read (the usual case for a file of another site): the
//   run passes when the page stops with its link and the "choose the downloaded file" box, and writes no package.
// Start the server first: python serve.py 8193 .
import { spawn } from 'node:child_process';
import { mkdirSync, readdirSync, statSync } from 'node:fs';
import path from 'node:path';

const args = process.argv.slice(2);
const opt = (n, d) => { const i = args.indexOf(`--${n}`); return i >= 0 ? args[i + 1] : d; };
const url = opt('url'), game = opt('game'), downloads = path.resolve(opt('downloads', 'out/ui_downloads'));
const variant = opt('variant', 'general'), compression = opt('compression', 'off');
const chrome = opt('chrome', 'C:/Program Files/Google/Chrome/Application/chrome.exe');
const extra = opt('chrome-flags', '').split(' ').filter(Boolean);
const port = 9333 + Math.floor(Math.random() * 500);
const profile = path.resolve(opt('profile', `out/chrome_profile_${port}`));
mkdirSync(downloads, { recursive: true });
const before = new Set(readdirSync(downloads));

const proc = spawn(chrome, ['--headless=new', `--remote-debugging-port=${port}`, `--user-data-dir=${profile}`, '--no-first-run',
                            '--disable-extensions', '--no-default-browser-check', ...extra, 'about:blank'], { stdio: 'ignore' });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let targets;
for (let i = 0; i < 50; i++) {
  try { targets = await (await fetch(`http://127.0.0.1:${port}/json`)).json(); break; } catch { await sleep(200); }
}
const pageTarget = targets.find((t) => t.type === 'page');
const version = await (await fetch(`http://127.0.0.1:${port}/json/version`)).json();

function connect(wsUrl) {
  const ws = new WebSocket(wsUrl);
  let id = 0;
  const pending = new Map();
  const listeners = [];
  ws.onmessage = ({ data }) => {
    const m = JSON.parse(data);
    if (m.id && pending.has(m.id)) { const p = pending.get(m.id); pending.delete(m.id); m.error ? p.reject(new Error(m.error.message)) : p.resolve(m.result); }
    else for (const l of listeners) l(m);
  };
  return new Promise((resolve) => (ws.onopen = () => resolve({
    send: (method, params = {}) => new Promise((res, rej) => { pending.set(++id, { resolve: res, reject: rej }); ws.send(JSON.stringify({ id, method, params })); }),
    on: (l) => listeners.push(l),
    close: () => ws.close(),
  })));
}

const browser = await connect(version.webSocketDebuggerUrl);
const page = await connect(pageTarget.webSocketDebuggerUrl);
let downloaded = null;
browser.on((m) => {
  if (m.method === 'Browser.downloadProgress' && m.params.state === 'completed') downloaded = m.params.filePath || true;
});
await browser.send('Browser.setDownloadBehavior', { behavior: 'allow', downloadPath: downloads, eventsEnabled: true });
page.on((m) => { if (m.method === 'Runtime.exceptionThrown') console.log('page exception:', m.params.exceptionDetails.exception?.description || m.params.exceptionDetails.text); });
await page.send('Runtime.enable');
await page.send('Page.enable');
await page.send('Page.navigate', { url });
const evaluate = async (expression) => (await page.send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true })).result.value;
const waitFor = async (expression, what, ms = 30 * 60 * 1000) => {
  const end = Date.now() + ms;
  let next = Date.now() + 15000;
  while (Date.now() < end) {
    const v = await evaluate(expression).catch(() => null);
    if (v) return v;
    if (Date.now() > next) {
      next = Date.now() + 15000;
      const snap = await evaluate(`[document.getElementById('create-note').textContent, document.getElementById('status').textContent,
        document.getElementById('percent').textContent, [...document.getElementById('log').children].slice(-2).map((d) => d.textContent).join(' | ')].join(' / ')`).catch((e) => e.message);
      console.log(`  waiting for ${what}: ${snap}`);
    }
    await sleep(500);
  }
  throw new Error(`timed out waiting for ${what}`);
};
await waitFor(`document.readyState === 'complete' && !document.getElementById('version').textContent.startsWith('Loading')`, 'the page');
async function setFiles(selector, files) {
  const { root } = await page.send('DOM.getDocument', { depth: 1 });
  const { nodeId } = await page.send('DOM.querySelector', { nodeId: root.nodeId, selector });
  await page.send('DOM.setFileInputFiles', { nodeId, files });
}
const isDir = statSync(game).isDirectory();
await setFiles(isDir ? '#folder' : '#iso', [path.resolve(game)]);
const detected = await waitFor(`(() => { const d = document.getElementById('detected'); return !d.hidden && /good|bad/.test(d.className) ? d.className + ': ' + d.textContent : ''; })()`, 'the game check', 5 * 60 * 1000);
console.log('game check:', detected);
if (!detected.includes('good')) process.exit(1);
await evaluate(`document.querySelector('input[name=variant][value=${variant}]').click(); document.querySelector('input[name=compression][value=${compression}]').click(); true`);
if (opt('nro')) {  // the player's own NRO (Advanced options)
  await evaluate(`document.getElementById('advanced').open = true; document.querySelector('input[name=nro][value=file]').click(); true`);
  await setFiles('#nro-file', [path.resolve(opt('nro'))]);
  console.log('nro check:', await waitFor(`(() => { const d = document.getElementById('nro-detected'); return !d.hidden && /good|bad/.test(d.className) ? d.className + ': ' + d.textContent : ''; })()`, 'the NRO check', 60000));
}
if (args.includes('--movies')) {
  console.log('hevc encoder:', await evaluate(`import('./lib/movies.js').then((m) => m.canEncodeHevc())`));
  console.log('movies option:', await evaluate(`(() => { const b = document.getElementById('movies'); if (!b.disabled) b.click(); return b.disabled ? 'disabled: ' + document.getElementById('movies-text').textContent : 'ticked'; })()`));
}
console.log('mods offered:', await evaluate(`[...document.querySelectorAll('input[name=mod]')].map((i) => i.value + (i.checked ? ' (ticked)' : '')).join(', ') || 'none'`),
            '/', await evaluate(`document.getElementById('mods-note').textContent`));
if (opt('mods')) {
  const want = opt('mods') === 'none' ? [] : opt('mods').split(',');
  const missing = await evaluate(`(() => { const want = ${JSON.stringify(want)}; const boxes = [...document.querySelectorAll('input[name=mod]')];
    for (const b of boxes) if (b.checked !== want.includes(b.value)) b.click();
    return want.filter((w) => !boxes.some((b) => b.value === w)).join(','); })()`);
  if (missing) { console.log('the page does not offer the mod(s):', missing); proc.kill(); process.exit(1); }
  console.log('mods chosen:', await evaluate(`[...document.querySelectorAll('input[name=mod]')].filter((i) => i.checked).map((i) => i.value).join(', ') || 'none'`));
}
console.log('shader cache option:', await evaluate(`(() => { const b = document.getElementById('shader-cache'); return (b.disabled ? 'disabled' : 'ENABLED') + (b.checked ? ', ticked' : ', not ticked') + ': ' + document.getElementById('shader-cache-row').textContent.replace(/\\s+/g, ' ').trim(); })()`));
const note = await evaluate(`document.getElementById('create-note').textContent`);
console.log('before create:', note);
const button = opt('mode', 'full') === 'update' ? 'update' : 'create';
if (await evaluate(`document.getElementById('${button}').disabled`)) { console.log(`${button} is disabled`); proc.kill(); process.exit(1); }
await evaluate(`document.getElementById('${button}').click(); true`);
const t0 = Date.now();
const outcome = await waitFor(`(() => { const r = document.getElementById('result'); const s = document.getElementById('status');
  if (/bad/.test(s.className)) return 'FAILED: ' + s.textContent; return !r.hidden ? r.className + ': ' + r.textContent : ''; })()`, 'the package');
console.log('package:', outcome, `(${Math.round((Date.now() - t0) / 1000)} s)`);
const logText = await evaluate(`[...document.getElementById('log').children].map((d) => d.textContent).join('\\n')`);
console.log(logText);
if (args.includes('--expect-nro-fallback')) {
  const link = await evaluate(`(() => { const b = document.getElementById('nro-link'); return b.hidden ? '' : b.textContent.replace(/\\s+/g, ' ').trim(); })()`);
  const fileRow = await evaluate(`!document.getElementById('nro-file-row').hidden && document.querySelector('input[name=nro][value=file]').checked`);
  console.log('nro fallback box:', link || '(hidden)', '/ own-file row shown and chosen:', fileRow);
  const fresh0 = readdirSync(downloads).filter((n) => !before.has(n) && n.endsWith('.zip'));
  browser.close(); page.close(); proc.kill();
  process.exit(outcome.startsWith('FAILED') && link && fileRow && !fresh0.length ? 0 : 1);
}
if (outcome.startsWith('FAILED')) process.exit(1);
await waitFor('true', 'download');  // no-op tick
for (let i = 0; i < 600 && !downloaded; i++) await sleep(500);
const fresh = readdirSync(downloads).filter((n) => !before.has(n) && n.endsWith('.zip'));
if (!fresh.length) { console.log('no zip was downloaded'); process.exit(1); }
const zip = path.join(downloads, fresh[0]);
console.log('downloaded:', zip, statSync(zip).size, 'bytes');
await setFiles('#zip-file', [zip]);
const zipCheck = await waitFor(`(() => { const d = document.getElementById('zip-result'); return !d.hidden && /good|bad/.test(d.className) ? d.className + ': ' + d.textContent : ''; })()`, 'the zip check', 10 * 60 * 1000);
console.log('zip check:', zipCheck);
browser.close(); page.close();
proc.kill();
process.exit(zipCheck.includes('good') ? 0 : 1);
