// burnout-nx-installer: the Switch package, from the player's game files and the chosen NRO to the files of
// switch/burnout-nx/ (lib/burnout.js has where each rule comes from in the port). The page's worker (worker.js) and the
// Node test (test/full_node.mjs) both run this, so what the test checks is what the page writes.
//
//   switch/burnout-nx/burnout-nx.nro          the NRO of the chosen variant (checked by its SHA-256 before this runs)
//   switch/burnout-nx/renut.toml              the variant's settings (tools/make_release.ps1's text)
//   switch/burnout-nx/logs/rex/stacks_profile.flag   Tester only
//   switch/burnout-nx/game_root/...           every file of the game: as it is, or NAME.lz4b when packing is chosen
//                                             and the file is one the port's compress_game_root.py packs
//   switch/burnout-nx/mods/<mod>/...          0.5.0: the mods the player chose (the Jukebox: its manifest, its module
//                                             jukebox.bnx, its notes), each file checked by its SHA-256 before this runs
//   switch/burnout-nx/deko3d_shaders.bin (.idx), pipeline_list.bin   the precompiled shader cache, when chosen: made with
//                                             this exact program, checked by SHA-256 before this runs
//   switch/burnout-nx/INSTALLER_INFO.txt      what was made, from which release and which disc
//
// out: an output (lib/outputs.js: the zip stream or a folder the player chose) with addBytes(path, bytes),
// addFile(path, size, chunks, onChunk), finish(). compress(block) -> Promise<Uint8Array> packs one LZ4 block (and has
// checked it reads back, lib/packer.js).
import { MAX_RATIO, NRO_NAME, ROOT, TITLE, VARIANTS, packable } from './burnout.js';
import { pack, SUFFIX } from './lz4b.js';
import { MOVIE } from './burnout_movies.js';

const IN_MEMORY = 256 << 20;  // a packable file up to this size is packed whole first, so the 95 % rule can be applied

async function* chunks(file, size = 8 << 20) {
  for (let at = 0; at < file.size; at += size) yield await file.read(at, Math.min(size, file.size - at));
}

export function infoText({ release, build, variant, disc, options, nroSource, packed, mods = [], shaders = null }) {
  const v = VARIANTS[variant];
  return [
    `${TITLE} for Nintendo Switch: made by the burnout-nx web installer`,
    '',
    `Port version:  ${build.version}`,
    `Port commit:   ${build.commit || 'not recorded'}`,
    `Variant:       ${v.name}`,
    `NRO:           ${NRO_NAME}, SHA-256 ${build.variants[variant].nro_sha256}`,
    `NRO source:    ${nroSource}`,
    `Package:       ${options.mode === 'update' ? 'update (program and settings only)' : 'full'}`,
    `Movies:        ${options.movies ? 'H.265 re-encode (experimental, 65 % bitrate)' : 'as on the disc (WMV3)'}`,
    `Compression:   ${options.compression === 'lz4' ? `LZ4 blocks (${packed} files as NAME.lz4b)` : 'none'}`,
    `Mods:          ${mods.length ? mods.map((m) => `${m.name}${m.version ? ` ${m.version}` : ''}`).join(', ') : 'none'}`,
    `Shader cache:  ${shaders ? `precompiled${shaders.variants ? ` (${shaders.variants} shader variants)` : ''}` : 'none (the game makes its own as you play)'}`,
    `Game:          ${disc}`,
    `Release list:  ${release.generated || ''}`.trimEnd(),
    `Made:          ${new Date().toISOString().replace('T', ' ').slice(0, 16)} UTC`,
    '',
    'This folder holds your own copy of the game. Do not share it.',
    '',
  ].join('\n');
}

// game: { files: [{ path, size, read }] (game.json-free: the port's rules), disc: a line naming the copy }
// Returns { entries: [{ path, size }] (what was written, in order), packedIn, packedOut, packed, copied }.
// movie(bytes, onFrame) -> { bytes, kbps, why }: the experimental H.265 re-encode (lib/burnout_movies.js), when chosen.
// mods: [{ id, name, version, files: [{ path, bytes }] }]: written under mods/<id>/ (the caller has checked each file).
// shaders: { variants, files: [{ path, bytes }] } or null: the shader cache, written beside the program (checked likewise).
export async function buildPackage({ release, build, variant, nro, nroSource, game, options, out, compress, inFlight = 32,
                                     movie = null, mods = [], shaders = null, events = {} }) {
  const { log = () => {}, progress = () => {}, stage = () => {} } = events;
  const v = VARIANTS[variant];
  if (!v) throw new Error(`unknown variant ${variant}`);
  const pack_ = options.compression === 'lz4';
  if (pack_ && !build.capabilities?.lz4b) throw new Error('this release\'s NRO does not read packed files: choose no compression');
  const label = `${build.version} ${v.name}`;
  const entries = [];
  const put = async (path, bytes) => { await out.addBytes(`${ROOT}/${path}`, bytes); entries.push({ path: `${ROOT}/${path}`, size: bytes.length }); };
  const text = (s) => new TextEncoder().encode(s);

  const total = game.files.reduce((n, f) => n + f.size, 0);
  let done = 0;
  const counted = (n) => { done += n; progress(done / total); };

  stage('write');
  await put(NRO_NAME, nro);
  await put('renut.toml', text(v.toml(label)));
  for (const f of v.files) await put(f.path, text(f.text));
  for (const m of mods) {
    for (const f of m.files) await put(`mods/${m.id}/${f.path}`, f.bytes);
    log(`Mod: ${m.name}${m.version ? ` ${m.version}` : ''}, ${m.files.length} files in ${ROOT}/mods/${m.id}/.`);
  }

  if (shaders) {
    for (const f of shaders.files) await put(f.path, f.bytes);
    log(`Shader cache: ${shaders.variants ? `${shaders.variants} shader variants, ` : ''}${shaders.files.length} files in ${ROOT}/.`);
  }

  let packed = 0, copied = 0, packedIn = 0, packedOut = 0, keptPlain = 0;
  const movies = { done: 0, kept: 0, in: 0, out: 0 };
  const reencode = options.mode !== 'update' && options.movies && movie;
  const started = performance.now();
  // the update package (defjam-sw-installer's): only the program and its settings, for a card that has game_root
  const gameFiles = options.mode === 'update' ? [] : game.files;
  for (const f of gameFiles) {
    const target = `game_root/${f.path}`;
    if (reencode && MOVIE.test(f.path)) {
      const t0 = performance.now();
      log(`Re-encoding ${f.path} (${(f.size / 1048576).toFixed(0)} MB) to H.265...`);
      const original = await f.read(0, f.size);
      let shown = 0;
      const r = await movie(original, f.path, (i, n) => { const now = Math.floor(f.size * 0.9 * i / n); if (now > shown) { counted(now - shown); shown = now; } });
      counted(f.size - shown);
      if (r.bytes) {
        await put(target, r.bytes);
        movies.done++; movies.in += f.size; movies.out += r.bytes.length;
        log(`  ${f.path}: ${(r.bytes.length / 1048576).toFixed(1)} MB (${(100 * r.bytes.length / f.size).toFixed(0)} %, ${r.kbps} kbit/s), ` +
            `checked, ${((performance.now() - t0) / 1000).toFixed(0)} s`);
      } else {
        await put(target, original);
        movies.kept++;
        log(`  ${f.path} kept as WMV3: ${r.why}`);
      }
      copied++;
      continue;
    }
    if (pack_ && packable(f.path, f.size)) {
      if (f.size <= IN_MEMORY) {
        const parts = [];
        let n = 0;
        for await (const c of pack(f, (raw) => compress(raw), { inFlight })) { parts.push(c); n += c.length; }
        if (n < f.size * MAX_RATIO) {
          const bytes = new Uint8Array(n);
          let at = 0;
          for (const c of parts) { bytes.set(c, at); at += c.length; }
          await put(target + SUFFIX, bytes);
          packed++; packedIn += f.size; packedOut += n;
          counted(f.size);
          continue;
        }
        keptPlain++;  // packs to 95 % or more: copied as it is (compress_game_root.py's rule)
      } else {
        const size = await out.addStream(`${ROOT}/${target}${SUFFIX}`, pack(f, (raw) => compress(raw), { inFlight, onRaw: counted }));
        entries.push({ path: `${ROOT}/${target}${SUFFIX}`, size });
        packed++; packedIn += f.size; packedOut += size;
        continue;
      }
    }
    await out.addFile(`${ROOT}/${target}`, f.size, chunks(f), (c) => counted(c.length));
    entries.push({ path: `${ROOT}/${target}`, size: f.size });
    copied++;
  }
  if (reencode) {
    log(`Movies: ${movies.done} re-encoded to H.265, ${(movies.in / 1048576).toFixed(0)} MB to ${(movies.out / 1048576).toFixed(0)} MB; ` +
        `${movies.kept} kept as WMV3.`);
  }
  if (pack_ && gameFiles.length) {
    log(`Packed ${packed} files: ${(packedIn / 1048576).toFixed(0)} MB to ${(packedOut / 1048576).toFixed(0)} MB ` +
        `(${((packedIn - packedOut) / 1048576).toFixed(0)} MB saved); ${keptPlain} more would not shrink by 5 % and were copied.`);
  }
  if (gameFiles.length) {
    log(`Game files written: ${copied + packed} (${copied} as they are) in ${((performance.now() - started) / 1000).toFixed(0)} s.`);
  } else {
    log('Update package: the program and its settings only; the game_root already on the card is kept.');
  }
  return { entries, packed, copied, packedIn, packedOut, label, put, movies };
}

// The package as it must be: every game file once, as itself or as NAME.lz4b (never both), and the program files.
// entries: [{ path, size }] as written; files: the game's [{ path, size }]. Returns a list of problems (empty: good).
// movies: the movies were re-encoded (their size is then the new file's, checked by lib/burnout_movies.js).
// mods: [{ id, files: [{ path, size }] }] as chosen: each of their files must be there with its size. shaders likewise.
export function checkEntries(entries, files, variant, mode = 'full', movies = false, mods = [], shaders = null) {
  if (mode === 'update') files = [];
  const problems = [];
  const have = new Map();
  for (const e of entries) {
    const key = e.path.toLowerCase();
    if (have.has(key)) problems.push(`${e.path} is written twice`);
    have.set(key, e);
  }
  for (const need of [NRO_NAME, 'renut.toml', 'INSTALLER_INFO.txt', ...VARIANTS[variant].files.map((f) => f.path)]) {
    if (!have.has(`${ROOT}/${need}`.toLowerCase())) problems.push(`${ROOT}/${need} is missing`);
  }
  for (const m of mods) {
    for (const f of m.files) {
      const e = have.get(`${ROOT}/mods/${m.id}/${f.path}`.toLowerCase());
      if (!e) problems.push(`${ROOT}/mods/${m.id}/${f.path} is missing`);
      else if (e.size !== f.size) problems.push(`mods/${m.id}/${f.path} has ${e.size} bytes, the release's ${f.size}`);
    }
  }
  for (const f of shaders?.files || []) {
    const e = have.get(`${ROOT}/${f.path}`.toLowerCase());
    if (!e) problems.push(`${ROOT}/${f.path} is missing`);
    else if (e.size !== f.size) problems.push(`${f.path} has ${e.size} bytes, the release's ${f.size}`);
  }
  for (const f of files) {
    const plain = have.get(`${ROOT}/game_root/${f.path}`.toLowerCase());
    const stand = have.get(`${ROOT}/game_root/${f.path}${SUFFIX}`.toLowerCase());
    if (plain && stand) problems.push(`${f.path} is there both as itself and packed`);
    else if (!plain && !stand) problems.push(`game_root/${f.path} is missing`);
    else if (plain && plain.size !== f.size && !(movies && MOVIE.test(f.path))) problems.push(`game_root/${f.path} has ${plain.size} bytes, the game's ${f.size}`);
  }
  const known = new Set(files.map((f) => `${ROOT}/game_root/${f.path}`.toLowerCase()));
  for (const e of entries) {
    const p = e.path.toLowerCase();
    if (p.startsWith(`${ROOT}/game_root/`.toLowerCase()) && !known.has(p) && !known.has(p.replace(/\.lz4b$/, ''))) {
      problems.push(`${e.path} is not one of the game's files`);
    }
  }
  return problems;
}
