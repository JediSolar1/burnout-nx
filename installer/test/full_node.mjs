// burnout-nx-installer: the whole package as the page makes it (lib/package.js, the same code), from a game folder or
// a disc image to a zip on disk, in Node. Then check it with test/check_zip.py. The zip holds the game: keep it out
// of the repository (out/ and *.zip are ignored) and never share it.
//   node test/full_node.mjs <game folder | image.iso> <out.zip> --release <release dir> [--build <id>]
//        [--variant general|tester] [--compression off|lz4] [--nro <file>] [--mods <id>[,<id>]]
// --nro gives the NRO when the release does not publish it (the player's choice on the page).
// --mods (0.5.0): the release's mods to put in, as the page's Mods boxes (each file checked against the manifest).
import { createWriteStream } from 'node:fs';
import { open, readFile, readdir, stat, writeFile } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import path from 'node:path';
import createLz4Module from '../wasm/lz4.mjs';
import { listXiso } from '../lib/xiso.js';
import { checkGameFiles, describeProblems, optionalPaths } from '../lib/game_check.js';
import { buildPackage, checkEntries, infoText } from '../lib/package.js';
import { ZipOutput } from '../lib/outputs.js';
import { packBlock } from '../lib/packer.js';
import { checkManifest, latestBuild, modsOf, shaderCacheOf } from '../lib/release.js';

const args = process.argv.slice(2);
const opt = (name, dflt) => { const i = args.indexOf(`--${name}`); return i >= 0 ? args[i + 1] : dflt; };
const [src, outZip] = args.filter((a, i) => !a.startsWith('--') && !(i > 0 && args[i - 1].startsWith('--') && args[i - 1] !== '--shaders'));
if (!src || !outZip || !opt('release')) {
  console.error('usage: node test/full_node.mjs <game folder | image.iso> <out.zip> --release <dir> [--variant general|tester] [--compression off|lz4] [--nro file]');
  process.exit(2);
}
const releaseDir = opt('release');
const variant = opt('variant', 'general');
const compression = opt('compression', 'off');
const sha = (b) => createHash('sha256').update(b).digest('hex');

async function folderFiles(root) {
  const out = [];
  async function walk(dir) {
    for (const d of await readdir(dir, { withFileTypes: true })) {
      const full = path.join(dir, d.name);
      if (d.isDirectory()) await walk(full);
      else out.push({ path: path.relative(root, full).split(path.sep).join('/'), size: (await stat(full)).size, full });
    }
  }
  await walk(root);
  out.sort((a, b) => (a.path < b.path ? -1 : 1));
  const handles = new Map();
  return out.map((f) => ({
    path: f.path, size: f.size,
    read: async (offset, length) => {
      if (!handles.has(f.full)) handles.set(f.full, await open(f.full, 'r'));
      const b = Buffer.alloc(length);
      await handles.get(f.full).read(b, 0, length, offset);
      return new Uint8Array(b.buffer, b.byteOffset, length);
    },
  }));
}

async function isoFiles(file) {
  const fh = await open(file, 'r');
  const { size } = await fh.stat();
  const read = async (offset, length) => {
    const b = Buffer.alloc(length);
    await fh.read(b, 0, length, offset);
    return new Uint8Array(b.buffer, b.byteOffset, length);
  };
  const list = await listXiso(read, size);
  if (!list) throw new Error(`${file} is not an Xbox 360 disc image`);
  return list.map((f) => ({ path: f.path, size: f.size, read: (o, n) => read(f.offset + o, n) }));
}

const manifest = checkManifest(JSON.parse(await readFile(path.join(releaseDir, 'manifest.json'), 'utf8')));
const files = (await stat(src)).isDirectory() ? await folderFiles(src) : await isoFiles(src);
const xex = files.find((f) => f.path.toLowerCase() === 'default.xex');
const xsha = sha(await xex.read(0, xex.size));
const build = opt('build') ? manifest.builds.find((b) => b.id === opt('build')) : latestBuild(manifest, xsha);
if (!build || build.xex_sha256 !== xsha) throw new Error(`no release for this default.xex (${xsha})`);
const game = manifest.games[xsha];
const problems = describeProblems(checkGameFiles(files, game.files, optionalPaths({})));
if (problems) throw new Error(problems);
const want = build.variants[variant];
const nro = new Uint8Array(await readFile(opt('nro') || path.join(releaseDir, ...want.nro.split('/'))));
if (sha(nro) !== want.nro_sha256) throw new Error('the NRO is not the one the release names');

const wantMods = (opt('mods', '') || '').split(',').filter(Boolean);
const mods = [];
for (const m of modsOf(build).filter((x) => wantMods.includes(x.id))) {
  const mfiles = [];
  for (const f of m.files) {
    const bytes = new Uint8Array(await readFile(path.join(releaseDir, ...f.src.split('/'))));
    if (bytes.length !== f.size || sha(bytes) !== f.sha256) throw new Error(`the ${m.name} file ${f.path} is not the one the release names`);
    mfiles.push({ path: f.path, size: f.size, bytes });
  }
  mods.push({ id: m.id, name: m.name, version: m.version, files: mfiles });
}
for (const id of wantMods) if (!mods.some((m) => m.id === id)) throw new Error(`release ${build.id} has no mod "${id}"`);

let shaders = null;
if (args.includes('--shaders')) {  // 0.1.1: the release's shader cache, as the page's box
  const cache = shaderCacheOf(build, variant);
  if (!cache) throw new Error(`release ${build.id} has no shader cache for this program`);
  shaders = { variants: cache.variants, files: [] };
  for (const f of cache.files) {
    const bytes = new Uint8Array(await readFile(path.join(releaseDir, ...f.src.split('/'))));
    if (bytes.length !== f.size || sha(bytes) !== f.sha256) throw new Error(`${f.path} is not the one the release names`);
    shaders.files.push({ path: f.path, size: f.size, bytes });
  }
}

const ws = createWriteStream(outZip);
const sink = {
  write: (bytes) => new Promise((resolve, reject) => (ws.write(bytes, (e) => (e ? reject(e) : resolve())))),
  close: () => new Promise((resolve) => ws.end(resolve)),
};
const lz4 = await createLz4Module();
const out = new ZipOutput(sink);
const t0 = Date.now();
let last = 0;
const report = await buildPackage({
  release: manifest, build, variant, nro, nroSource: 'test', options: { compression }, out, game: { files },
  compress: async (bytes) => packBlock(lz4, bytes, 9), mods, shaders,
  events: {
    log: (t) => console.log(t),
    progress: (f) => { if (f - last >= 0.1) { last = f; console.log(`  ${Math.round(f * 100)} %`); } },
  },
});
await report.put('INSTALLER_INFO.txt', new TextEncoder().encode(infoText({
  release: manifest, build, variant, disc: path.basename(src), options: { compression }, nroSource: 'test', packed: report.packed, mods, shaders,
})));
const done = await out.finish();
const bad = checkEntries(done.entries, files, variant, 'full', false, mods, shaders);
if (bad.length) { console.error(bad.slice(0, 10).join('\n')); process.exit(1); }
await writeFile(`${outZip}.entries.json`, JSON.stringify(done.entries));
console.log(`${outZip}: ${done.entries.length} entries, ${done.size} bytes, ${Math.round((Date.now() - t0) / 1000)} s; ` +
            `packed ${report.packed}, ${report.packedIn} -> ${report.packedOut}`);
process.exit(0);
