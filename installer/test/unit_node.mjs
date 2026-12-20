// burnout-nx-installer: unit tests with made-up data only (no game file, no NRO), run by the Pages workflow.
//   node test/unit_node.mjs
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import createLz4Module from '../wasm/lz4.mjs';
import { MAX_RATIO, ROOT, VARIANTS, packable } from '../lib/burnout.js';
import { checkGameFiles, describeProblems, optionalPaths } from '../lib/game_check.js';
import { lz4DecodeBlock } from '../lib/lz4dec.js';
import { pack, SUFFIX } from '../lib/lz4b.js';
import { DirOutput, ZipOutput, prepareDir, verifyDir } from '../lib/outputs.js';
import { buildPackage, checkEntries, infoText } from '../lib/package.js';
import { packBlock } from '../lib/packer.js';
import { checkManifest, hosted, identifyNro, latestBuild, modsOf, nroInfo, nroUrl, remote, shaderCacheOf } from '../lib/release.js';
import { verifyZip } from '../lib/verify_zip.js';
import { xexInfo } from '../lib/xex.js';

let passed = 0;
const test = async (name, fn) => { await fn(); passed++; console.log(`ok  ${name}`); };
const sha = (b) => createHash('sha256').update(b).digest('hex');
const lz4 = await createLz4Module();

function rand(n, seed = 1) {
  // incompressible bytes, the same every run: SHA-256 of a counter
  const b = new Uint8Array(n);
  for (let i = 0; i * 32 < n; i++) b.set(createHash('sha256').update(`${seed}:${i}`).digest().subarray(0, Math.min(32, n - i * 32)), i * 32);
  return b;
}
function compressible(n) {
  const b = new Uint8Array(n);
  const words = new TextEncoder().encode('track_segment_ crash_junction takedown boost ');
  for (let i = 0; i < n; i++) b[i] = words[(i * 7 + (i >> 9)) % words.length];
  return b;
}
const fileOf = (path, bytes) => ({ path, size: bytes.length, read: async (o, n) => bytes.slice(o, o + n), bytes });

await test('LZ4 blocks pack and read back (lib/packer.js, lib/lz4dec.js)', () => {
  for (const data of [compressible(262144), compressible(1000), rand(262144), new Uint8Array(70000)]) {
    const out = packBlock(lz4, data, 9);
    const back = new Uint8Array(data.length);
    if (out.length < data.length) assert.equal(lz4DecodeBlock(out, back), data.length);
    else back.set(out);
    assert.deepEqual(back, data);
  }
});

await test('the .lz4b file layout (version 1, 256 KB blocks, index, footer)', async () => {
  const data = compressible(600000);
  const parts = [];
  for await (const c of pack(fileOf('x.dat', data), async (b) => packBlock(lz4, b, 9))) parts.push(c);
  const all = Buffer.concat(parts);
  assert.equal(all.subarray(0, 8).toString(), 'RXLZ4BLK');
  assert.equal(all.readUInt32LE(8), 1);
  assert.equal(all.readUInt32LE(12), 262144);
  assert.equal(Number(all.readBigUInt64LE(16)), data.length);
  assert.equal(all.readUInt32LE(24), 3);
  assert.equal(all.subarray(all.length - 8).toString(), 'RXLZ4END');
  const index = Number(all.readBigUInt64LE(all.length - 16));
  let at = 32;
  const back = [];
  for (let i = 0; i < 3; i++) {
    const stored = all.readUInt32LE(index + i * 4);
    const length = Math.min(262144, data.length - i * 262144);
    const block = all.subarray(at, at + stored);
    const out = new Uint8Array(length);
    if (stored === length) out.set(block); else lz4DecodeBlock(block, out);
    back.push(out);
    at += stored;
  }
  assert.equal(at, index);
  assert.deepEqual(Buffer.concat(back), Buffer.from(data));
});

await test('which files are packed (compress_game_root.py decide())', () => {
  assert.equal(packable('tracks/a/b.dat', 5000), true);
  assert.equal(packable('fe/x.BIN', 5000), true);
  assert.equal(packable('fe/x.bin', 4095), false);
  assert.equal(packable('default.xex', 1e7), false);
  assert.equal(packable('ovid/BG1_N.xmv', 1e7), false);
  assert.equal(packable('pveh/car.bgv', 1e7), false);
  assert.equal(packable('$systemupdate/su.dat', 1e7), false);
  assert.equal(packable('eatrax/song.wma', 1e7), false);
});

await test('the variants\' settings (tools/make_release.ps1)', () => {
  const g = VARIANTS.general.toml('0.1.0 General Release').split('\n');
  const t = VARIANTS.tester.toml('0.1.0 Tester').split('\n');
  for (const l of ['frame_cap = "Off"', 'language = "System"', 'banjo_renut_render_height_handheld = 720', 'banjo_renut_render_height_docked = 720']) {
    assert.ok(g.includes(l)); assert.ok(t.includes(l));
  }
  assert.ok(g.includes('banjo_show_fps = false') && g.includes('log_file_writer = false'));
  assert.ok(t.includes('banjo_show_fps = true') && t.includes('log_file_writer = true'));
  assert.deepEqual(VARIANTS.general.files, []);
  assert.deepEqual(VARIANTS.tester.files, [{ path: 'logs/rex/stacks_profile.flag', text: '1' }]);
});

await test('default.xex title and version (lib/xex.js)', () => {
  const b = new Uint8Array(0x200);
  const v = new DataView(b.buffer);
  b.set([0x58, 0x45, 0x58, 0x32]);
  v.setUint32(20, 1);
  v.setUint32(24, 0x00040006); v.setUint32(28, 0x100);
  v.setUint32(0x104, 0x00000004);  // 0.0.0.4
  v.setUint32(0x10c, 0x454107dc);
  b[0x112] = 1; b[0x113] = 1;
  assert.deepEqual(xexInfo(b), { magic: 'XEX2', titleId: '454107DC', version: '0.0.0.4', disc: '1 of 1' });
  assert.equal(xexInfo(new Uint8Array(32)).titleId, undefined);
});

await test('the copy of the game is whole (lib/game_check.js)', () => {
  const want = { 'default.xex': 10, 'data/a.txd': 5, 'data/b.txd': 6, '$systemupdate/su': 3 };
  const ok = checkGameFiles([{ path: 'default.xex', size: 10 }, { path: 'DATA/A.TXD', size: 5 }, { path: 'data/b.txd', size: 6 }], want, optionalPaths({}));
  assert.equal(describeProblems(ok), '');
  const bad = describeProblems(checkGameFiles([{ path: 'default.xex', size: 10 }, { path: 'data/a.txd', size: 4 }], want, optionalPaths({})));
  assert.match(bad, /missing: data\/ \(1 of 2 files: b.txd\)/);
  assert.match(bad, /not the size/);
});

const manifest = checkManifest({
  schema: 1, latest: '0.2.0', games: { X: { edition: 'test', files: {} } },
  builds: [
    { id: '0.1.0', version: '0.1.0', xex_sha256: 'X', capabilities: { lz4b: true }, variants: { general: { nro_sha256: 'a' }, tester: { nro_sha256: 'a' } } },
    { id: '0.2.0', version: '0.2.0', xex_sha256: 'X', capabilities: { lz4b: true }, variants: { general: { nro_sha256: 'b' }, tester: { nro_sha256: 'c' } } },
  ],
});

await test('the release list: latest, an NRO named by its hash (lib/release.js)', () => {
  assert.equal(latestBuild(manifest, 'X').id, '0.2.0');
  assert.equal(latestBuild(manifest, 'Y'), null);
  assert.deepEqual([identifyNro(manifest, 'c').build.id, identifyNro(manifest, 'c').variant], ['0.2.0', 'tester']);
  assert.equal(identifyNro(manifest, 'z'), null);
  assert.throws(() => checkManifest({ schema: 2, builds: [] }));
});

await test('an NRO header and its title (lib/release.js nroInfo)', () => {
  const asetAt = 0x100, nacp = 0x40;
  const b = new Uint8Array(asetAt + nacp + 0x4000);
  const v = new DataView(b.buffer);
  b.set(new TextEncoder().encode('NRO0'), 0x10);
  v.setUint32(0x18, asetAt, true);
  b.set(new TextEncoder().encode('ASET'), asetAt);
  v.setBigUint64(asetAt + 0x18, BigInt(nacp), true);
  v.setBigUint64(asetAt + 0x20, 0x4000n, true);
  b.set(new TextEncoder().encode('Burnout Revenge'), asetAt + nacp);
  b.set(new TextEncoder().encode('JediSolar'), asetAt + nacp + 0x200);
  b.set(new TextEncoder().encode('0.1.0'), asetAt + nacp + 0x3060);
  assert.deepEqual(nroInfo(b), { size: asetAt, title: 'Burnout Revenge', author: 'JediSolar', version: '0.1.0' });
  assert.equal(nroInfo(new Uint8Array(0x100)), null);
});

function memorySink() {
  const parts = [];
  return { parts, write: async (b) => { parts.push(b.slice()); }, close: async () => {}, bytes: () => new Uint8Array(Buffer.concat(parts)) };
}
const gameFiles = [
  fileOf('default.xex', rand(9000, 3)),
  fileOf('tracks/city/stream.dat', compressible(700000)),
  fileOf('tracks/city/static.dat', rand(300000, 5)),  // does not shrink: copied (the 95 % rule)
  fileOf('fe/small.bin', compressible(1000)),          // under 4 KB: copied
  fileOf('ovid/intro.xmv', compressible(50000)),       // a movie: never packed here
];
const release = { builds: [], games: {} };
const build = { id: 't', version: '9.9.9', capabilities: { lz4b: true }, variants: { general: { nro_sha256: 'n' }, tester: { nro_sha256: 'n' } } };

for (const [variant, compression] of [['general', 'off'], ['tester', 'lz4']]) {
  await test(`a whole package in a zip, read back by verify_zip.js (${variant}, ${compression})`, async () => {
    const sink = memorySink();
    const out = new ZipOutput(sink);
    const r = await buildPackage({ release, build, variant, nro: rand(5000, 9), nroSource: 'test', game: { files: gameFiles },
                                   options: { compression }, out, compress: async (b) => packBlock(lz4, b, 9) });
    await r.put('INSTALLER_INFO.txt', new TextEncoder().encode('info'));
    const done = await out.finish();
    assert.deepEqual(checkEntries(done.entries, gameFiles, variant), []);
    const paths = done.entries.map((e) => e.path);
    assert.ok(paths.every((p) => p.startsWith(`${ROOT}/`)));
    assert.equal(paths.includes(`${ROOT}/logs/rex/stacks_profile.flag`), variant === 'tester');
    if (compression === 'lz4') {
      assert.ok(paths.includes(`${ROOT}/game_root/tracks/city/stream.dat${SUFFIX}`));
      assert.ok(!paths.includes(`${ROOT}/game_root/tracks/city/stream.dat`));
      assert.ok(paths.includes(`${ROOT}/game_root/tracks/city/static.dat`));
      assert.ok(paths.includes(`${ROOT}/game_root/fe/small.bin`));
      assert.ok(paths.includes(`${ROOT}/game_root/ovid/intro.xmv`));
      const packedEntry = done.entries.find((e) => e.path.endsWith('stream.dat.lz4b'));
      assert.ok(packedEntry.size < 700000 * MAX_RATIO);
    } else {
      assert.ok(!paths.some((p) => p.endsWith(SUFFIX)));
    }
    const zip = sink.bytes();
    const read = async (o, n) => zip.slice(o, o + n);
    assert.deepEqual(await verifyZip(read, zip.length, done.entries), []);
    const damaged = zip.slice();
    damaged[200] ^= 0xff;
    assert.ok((await verifyZip(async (o, n) => damaged.slice(o, o + n), damaged.length, done.entries)).length > 0);
    assert.ok((await verifyZip(async (o, n) => zip.slice(o, o + n), zip.length - 100, done.entries)).length > 0);
  });
}

await test('checkEntries refuses a file both plain and packed, a missing one, a stranger', () => {
  const e = (path, size) => ({ path: `${ROOT}/${path}`, size });
  const base = [e('burnout-nx.nro', 1), e('renut.toml', 1), e('INSTALLER_INFO.txt', 1)];
  const files = [{ path: 'a.dat', size: 10 }, { path: 'b.dat', size: 10 }];
  const p = checkEntries([...base, e('game_root/a.dat', 10), e('game_root/a.dat.lz4b', 5), e('game_root/zzz', 1)], files, 'general');
  assert.ok(p.some((x) => /both/.test(x)) && p.some((x) => /b.dat is missing/.test(x)) && p.some((x) => /zzz/.test(x)));
  assert.ok(checkEntries(base, [], 'tester').some((x) => /stacks_profile/.test(x)));
});

// A folder as the File System Access API gives it, in memory.
class MemFile { constructor() { this.data = new Uint8Array(0); } }
class MemDir {
  constructor() { this.dirs = new Map(); this.files = new Map(); }
  async getDirectoryHandle(n, o = {}) { if (!this.dirs.has(n)) { if (!o.create) throw new Error('NotFoundError'); this.dirs.set(n, new MemDir()); } return this.dirs.get(n); }
  async getFileHandle(n, o = {}) {
    if (!this.files.has(n)) { if (!o.create) throw new Error('NotFoundError'); this.files.set(n, new MemFile()); }
    const f = this.files.get(n);
    return {
      getFile: async () => ({ size: f.data.length, arrayBuffer: async () => f.data.slice().buffer }),
      createWritable: async () => {
        const parts = [];
        return { write: async (c) => { parts.push(c instanceof Uint8Array ? c : new Uint8Array(await c.arrayBuffer())); },
                 close: async () => { f.data = new Uint8Array(Buffer.concat(parts)); }, abort: async () => {} };
      },
    };
  }
  async *keys() { yield* this.dirs.keys(); yield* this.files.keys(); }
}

await test('writing to a folder: old files kept, a used game_root refused, everything read back (lib/outputs.js)', async () => {
  const root = new MemDir();
  const pkg = await (await root.getDirectoryHandle('switch', { create: true })).getDirectoryHandle('burnout-nx', { create: true });
  const old = await (await pkg.getFileHandle('renut.toml', { create: true })).createWritable();
  await old.write(new TextEncoder().encode('frame_cap = "30"\n')); await old.close();
  const lines = [];
  await prepareDir(root, (l) => lines.push(l));
  assert.ok(lines.some((l) => /renut\.toml\..*\.bak/.test(l)));
  const out = new DirOutput(root);
  const nro = rand(3000, 11);
  const r = await buildPackage({ release, build, variant: 'general', nro, nroSource: 'test', game: { files: gameFiles },
                                 options: { compression: 'lz4' }, out, compress: async (b) => packBlock(lz4, b, 9) });
  await r.put('INSTALLER_INFO.txt', new TextEncoder().encode('info'));
  const done = await out.finish();
  assert.deepEqual(checkEntries(done.entries, gameFiles, 'general'), []);
  const hash = async (b) => sha(b);
  assert.deepEqual(await verifyDir(root, done.entries, { [`${ROOT}/burnout-nx.nro`]: sha(nro) }, hash), []);
  assert.ok((await verifyDir(root, done.entries, { [`${ROOT}/burnout-nx.nro`]: 'f'.repeat(64) }, hash)).length === 1);
  await assert.rejects(prepareDir(root, () => {}), /game_root already has files/);
});

// ---------- 0.5.0: the program at another address, and mods ----------
await test('the NRO address: this site, or an https address elsewhere (lib/release.js)', () => {
  const base = 'https://example.test/site/release/';
  const here = { variants: { general: { nro: 'builds/0.5.0/general/burnout-nx.nro' } } };
  const far = { variants: { general: { nro: 'https://github.test/o/r/releases/download/pre-releases/burnout-nx.nro' } } };
  const none = { variants: { general: { nro: null } } };
  assert.equal(nroUrl(base, here, 'general'), 'https://example.test/site/release/builds/0.5.0/general/burnout-nx.nro');
  assert.equal(nroUrl(base, far, 'general'), 'https://github.test/o/r/releases/download/pre-releases/burnout-nx.nro');
  assert.equal(nroUrl(base, none, 'general'), null);
  assert.deepEqual([remote(here, 'general'), remote(far, 'general'), remote(none, 'general')], [false, true, false]);
  assert.deepEqual([hosted(here, 'general'), hosted(far, 'general'), hosted(none, 'general')], [true, true, false]);
  for (const bad of ['http://plain.test/x.nro', 'javascript:alert(1)', 'file:///c:/x.nro', 'data:text/plain,x']) {
    assert.throws(() => nroUrl(base, { variants: { general: { nro: bad } } }, 'general'), /not https/);
  }
});

const H = 'a'.repeat(64);
await test('the mods of a release, and the lists this page refuses (lib/release.js modsOf)', () => {
  const ok = { mods: { jukebox: { name: 'Jukebox mod', version: '0.5.0', summary: 's', default: true,
                                  files: [{ path: 'mod.ini', src: 'builds/t/mods/jukebox/mod.ini', size: 3, sha256: H }] } } };
  assert.deepEqual(modsOf(ok).map((m) => [m.id, m.name, m.version, m.default, m.files.length]), [['jukebox', 'Jukebox mod', '0.5.0', true, 1]]);
  assert.deepEqual(modsOf({}), []);
  const withPath = (path, src = 'builds/t/mods/jukebox/x') => ({ mods: { jukebox: { files: [{ path, src, size: 1, sha256: H }] } } });
  for (const bad of ['../renut.toml', 'a/../../b', '/abs', 'c:\\x', 'a\\b', '', './x', 'a/./b']) assert.throws(() => modsOf(withPath(bad)), /will not write/, bad);
  assert.throws(() => modsOf(withPath('ok.txt', '../../elsewhere')), /will not write/);
  assert.throws(() => modsOf({ mods: { 'Bad Id': { files: [{ path: 'a', src: 'a', size: 1, sha256: H }] } } }), /not one this page reads/);
  assert.throws(() => modsOf({ mods: { jukebox: { files: [] } } }), /not one this page reads/);
  assert.throws(() => modsOf({ mods: { jukebox: { files: [{ path: 'a', src: 'a', size: 1, sha256: 'short' }] } } }), /will not write/);
});

await test('a package with a mod: its files under mods/<id>/, checked; an update package carries it too', async () => {
  const modFiles = [fileOf('mod.ini', new TextEncoder().encode('kind = plugin\n')), fileOf('jukebox.bnx', rand(4000, 21)),
                    fileOf('custom_tracks/PUT_YOUR_SONGS_HERE.txt', new TextEncoder().encode('songs here\n'))];
  const mods = [{ id: 'jukebox', name: 'Jukebox mod', version: '0.5.0', files: modFiles.map((f) => ({ path: f.path, size: f.size, bytes: f.bytes })) }];
  for (const mode of ['full', 'update']) {
    const sink = memorySink();
    const out = new ZipOutput(sink);
    const r = await buildPackage({ release, build, variant: 'general', nro: rand(5000, 9), nroSource: 'test', game: { files: gameFiles },
                                   options: { compression: 'off', mode }, out, mods, compress: null });
    await r.put('INSTALLER_INFO.txt', new TextEncoder().encode('info'));
    const done = await out.finish();
    assert.deepEqual(checkEntries(done.entries, gameFiles, 'general', mode, false, mods), []);
    const paths = done.entries.map((e) => e.path);
    for (const f of modFiles) assert.ok(paths.includes(`${ROOT}/mods/jukebox/${f.path}`), f.path);
    assert.ok(!paths.some((p) => /\/mods\/jukebox\/config\//.test(p)), 'the player\'s settings are never in a package');
    assert.equal(paths.some((p) => p.includes('/game_root/')), mode === 'full');
    const zip = sink.bytes();
    assert.deepEqual(await verifyZip(async (o, n) => zip.slice(o, o + n), zip.length, done.entries), []);
    // a chosen mod whose file did not arrive, or arrived with another size, is a failed package
    const missing = done.entries.filter((e) => !e.path.endsWith('jukebox.bnx'));
    assert.ok(checkEntries(missing, gameFiles, 'general', mode, false, mods).some((x) => /jukebox\.bnx is missing/.test(x)));
    const short = done.entries.map((e) => (e.path.endsWith('jukebox.bnx') ? { ...e, size: 1 } : e));
    assert.ok(checkEntries(short, gameFiles, 'general', mode, false, mods).some((x) => /jukebox\.bnx has 1 bytes/.test(x)));
  }
  // no mod chosen: no mods folder
  const sink = memorySink();
  const out = new ZipOutput(sink);
  await buildPackage({ release, build, variant: 'general', nro: rand(5000, 9), nroSource: 'test', game: { files: gameFiles },
                       options: { compression: 'off' }, out, compress: null });
  assert.ok(!(await out.finish()).entries.some((e) => e.path.includes('/mods/')));
});

// ---------- 0.1.1: the shader cache ----------
const cacheFiles = (id = 'release-1') => ['deko3d_shaders.bin', 'deko3d_shaders.bin.idx', 'pipeline_list.bin']
  .map((p, i) => ({ path: p, src: `builds/${id}/shader-cache/${p}`, size: 10 + i, sha256: H }));
await test('the shader cache is offered with its own program only, and writes only its three files (shaderCacheOf)', () => {
  const build = { variants: { general: { nro_sha256: H }, tester: { nro_sha256: 'b'.repeat(64) } },
                  shader_cache: { variants: 603, nro_sha256: H, files: cacheFiles() } };
  assert.equal(shaderCacheOf(build, 'general').variants, 603);
  assert.equal(shaderCacheOf(build, 'tester'), null);  // another program
  assert.equal(shaderCacheOf({ variants: build.variants }, 'general'), null);
  assert.equal(shaderCacheOf(null, 'general'), null);
  for (const bad of [{ path: 'renut.toml' }, { path: '../x' }, { src: 'https://elsewhere/x' }, { src: 'builds/a/../x' }, { sha256: 'short' }, { size: '1' }]) {
    const files = cacheFiles(); files[2] = { ...files[2], ...bad };
    assert.throws(() => shaderCacheOf({ ...build, shader_cache: { ...build.shader_cache, files } }, 'general'), /shader cache/, JSON.stringify(bad));
  }
});

async function cachePackage(mode, shaders) {
  const out = new ZipOutput(memorySink());
  const report = await buildPackage({ release, build, variant: 'general', nro: rand(5000, 9), nroSource: 'test', game: { files: gameFiles },
                                      options: { compression: 'off', mode }, out, shaders, compress: null });
  await report.put('INSTALLER_INFO.txt', new TextEncoder().encode('info'));
  return { out, report };
}
await test('a package with the shader cache: its files beside the program, checked; none without it', async () => {
  const files = cacheFiles().map((f, i) => { const bytes = rand(3000 + i, 40 + i); return { path: f.path, size: bytes.length, bytes }; });
  const shaders = { variants: 603, files };
  for (const mode of ['full', 'update']) {
    for (const chosen of [shaders, null]) {
      const { out, report } = await cachePackage(mode, chosen);
      const done = await out.finish();
      const paths = done.entries.map((e) => e.path);
      assert.deepEqual(checkEntries(done.entries, gameFiles, 'general', mode, false, [], chosen), [], mode);
      for (const f of files) assert.equal(paths.includes(`${ROOT}/${f.path}`), !!chosen, f.path);
      assert.ok(report);
      if (chosen) {
        const missing = done.entries.filter((e) => !e.path.endsWith('/deko3d_shaders.bin'));
        assert.ok(checkEntries(missing, gameFiles, 'general', mode, false, [], chosen).some((x) => /deko3d_shaders\.bin is missing/.test(x)));
      }
    }
  }
  assert.match(infoText({ release: {}, build: build, variant: 'general', disc: 'd', options: {}, nroSource: 't', packed: 0, shaders }), /precompiled \(603 shader variants\)/);
  assert.match(infoText({ release: {}, build: build, variant: 'general', disc: 'd', options: {}, nroSource: 't', packed: 0 }), /Shader cache:  none/);
});

console.log(`${passed} tests passed`);
