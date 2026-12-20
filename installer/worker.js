// burnout-nx-installer: makes the package off the page's thread (lib/package.js) and streams the zip to the download
// service worker (sw.js), or writes it into the folder the player chose. From renut_nx_ultimate_installer's worker.js
// (rr6-nx-installer, kameo-nx-installer; nfsmw-nx-installer's download stream; GPL-3.0).
import createLz4Module from './wasm/lz4.mjs';
import { NRO_NAME, ROOT, TITLE_ID } from './lib/burnout.js';
import { checkEntries, buildPackage, infoText } from './lib/package.js';
import { DirOutput, ZipOutput, prepareDir, verifyDir } from './lib/outputs.js';
import { packBlock } from './lib/packer.js';
import { workerPool } from './lib/pool.js';
import { checkManifest, modsOf, nroInfo, nroUrl, remote, shaderCacheOf } from './lib/release.js';
import { canEncodeHevc } from './lib/movies.js';
import { reencodeBurnoutMovie } from './lib/burnout_movies.js';

const post = (m) => postMessage(m);
const log = (text) => post({ type: 'log', text });

async function sha256(bytes) {
  const d = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return Array.from(d, (b) => b.toString(16).padStart(2, '0')).join('');
}

async function fetchBytes(url) {
  // no-cache: the browser asks the server whether its copy is current, so a copy it cached never meets a newer list
  const response = await fetch(url, { cache: 'no-cache' });
  if (!response.ok) throw new Error(`${url}: HTTP ${response.status}`);
  return new Uint8Array(await response.arrayBuffer());
}

// Sends every write as one chunk, and only when the download has asked for more ("pull"): memory stays bounded.
function portSink(port) {
  let credits = 0, cancelled = false, waiting = null;
  port.onmessage = ({ data }) => {
    if (data.type === 'pull') credits++;
    else if (data.type === 'cancel') cancelled = true;
    if (waiting) { const wake = waiting; waiting = null; wake(); }
  };
  return {
    async write(bytes) {
      while (!credits) {
        if (cancelled) throw new Error('the download was cancelled in the browser');
        await new Promise((resolve) => (waiting = resolve));
      }
      if (cancelled) throw new Error('the download was cancelled in the browser');
      credits--;
      const copy = bytes.slice();
      port.postMessage({ type: 'chunk', buffer: copy.buffer }, [copy.buffer]);
    },
    async close() { port.postMessage({ type: 'end' }); },
    fail(message) { port.postMessage({ type: 'error', message }); },
  };
}

function gameFiles(entries) {
  return entries.map((e) => ({
    path: e.path,
    size: e.size,
    read: async (offset, length) => {
      const at = (e.offset || 0) + offset;
      return new Uint8Array(await e.file.slice(at, at + length).arrayBuffer());
    },
  }));
}

// LZ4 on several workers (pack_worker.js); where a worker cannot start workers of its own (some browsers), on this
// worker alone: slower, the same bytes.
async function startPacking(cores) {
  try {
    if (typeof Worker === 'undefined') throw new Error('no nested workers');
    const workers = await Promise.all(Array.from({ length: cores }, () => new Promise((resolve, reject) => {
      const w = new Worker(new URL('./pack_worker.js', import.meta.url), { type: 'module' });
      const timer = setTimeout(() => reject(new Error('the packing worker did not start')), 20000);
      w.onerror = (e) => { clearTimeout(timer); reject(new Error(e.message || 'pack_worker.js failed to start')); };
      w.addEventListener('message', ({ data }) => {
        if (data.ready) {
          clearTimeout(timer);
          resolve({ w, version: data.version, post: (m, t) => w.postMessage(m, t),
                    onMessage: (cb) => w.addEventListener('message', ({ data: d }) => cb(d)) });
        }
      }, { once: true });
    })));
    const pool = workerPool(workers);
    return {
      threads: cores, version: workers[0].version,
      compress: (bytes) => pool.run({ bytes, level: 9 }, [bytes.buffer]).then((r) => {
        if (r.error) throw new Error(r.error);
        return r.bytes;
      }),
      stop: () => workers.forEach((x) => x.w.terminate()),
    };
  } catch (error) {
    const lz4 = await createLz4Module();
    log(`Packing on one thread (${error.message}).`);
    return { threads: 1, version: lz4._lz4_version(), compress: async (bytes) => packBlock(lz4, bytes, 9), stop() {} };
  }
}

const v = (n) => `${Math.floor(n / 10000)}.${Math.floor(n / 100) % 100}.${n % 100}`;

self.onmessage = async ({ data }) => {
  if (data?.type === 'zip-open') return;  // handled below
  const sink = data.output.kind === 'zip' ? portSink(data.output.port) : null;
  let packing = null;
  const began = performance.now();
  try {
    post({ type: 'stage', stage: 'program' });
    const manifest = checkManifest(JSON.parse(new TextDecoder().decode(await fetchBytes(`${data.releaseBase}manifest.json`))));
    const build = manifest.builds.find((b) => b.id === data.buildId);
    if (!build) throw new Error(`release ${data.buildId} is no longer on this site: reload the page`);
    const want = build.variants[data.variant];
    if (!want) throw new Error(`release ${build.id} has no ${data.variant} program`);
    const game = manifest.games[build.xex_sha256];

    // the program
    let nro, nroSource;
    if (data.nro.source === 'hosted') {
      if (!want.nro) throw new Error(`release ${build.id} has no precompiled ${data.variant} program on this site`);
      const url = nroUrl(data.releaseBase, build, data.variant);
      const far = remote(build, data.variant);
      log(`Downloading the precompiled ${NRO_NAME} of ${build.version} (${(want.nro_size / 1048576).toFixed(0)} MB)` +
          `${far ? ` from ${new URL(url).host}` : ''}...`);
      try {
        nro = await fetchBytes(url);
      } catch (error) {
        // Another site's file: the browser may not be allowed to read it (no cross-origin permission, or a private
        // repository). The page then offers the address as a link and takes the file from the player.
        if (far) throw Object.assign(new Error(`the program could not be downloaded by this page (${error.message || error})`), { code: 'nro-download', url });
        throw error;
      }
      nroSource = far ? `precompiled, downloaded from ${url}` : `precompiled, downloaded from this site (${want.nro})`;
    } else {
      nro = new Uint8Array(await data.nro.file.arrayBuffer());
      nroSource = `given by the player (${data.nro.file.name})`;
    }
    const got = await sha256(nro);
    if (got !== want.nro_sha256) {
      // what the file says it is (its own title and version), for the message
      const info = nroInfo(nro);
      const says = info ? ` It calls itself "${info.title || 'no title'}" version ${info.version || 'unknown'}.` : ' It is not an NRO at all.';
      throw Object.assign(new Error(`${NRO_NAME} is not the program release ${build.id} names (SHA-256 ${got}).${says} ` +
                      (data.nro.source !== 'hosted' ? 'Choose the NRO of this release, or pick the release it belongs to.'
                        : remote(build, data.variant) ? 'The file at that address is another build than the one this page was made for: this page needs updating. You can still use an NRO file you have (Advanced options).'
                          : 'The download was damaged or the site is mid-update: reload the page and try again.')),
                          { code: data.nro.source === 'hosted' && remote(build, data.variant) ? 'nro-mismatch' : undefined });
    }
    log(`Program: ${NRO_NAME}, release ${build.version}${build.commit ? ` (commit ${build.commit.slice(0, 12)})` : ''}, ` +
        `${data.variant === 'tester' ? 'Tester' : 'General Release'}, SHA-256 checked.`);

    // the mods the player chose: every file from this site, checked before anything is written
    const mods = [];
    for (const m of modsOf(build).filter((x) => (data.mods || []).includes(x.id))) {
      const files = [];
      for (const f of m.files) {
        const bytes = await fetchBytes(new URL(f.src, data.releaseBase).href);
        if (bytes.length !== f.size || (await sha256(bytes)) !== f.sha256) {
          throw new Error(`the ${m.name} file ${f.path} is not the one release ${build.id} names: reload the page and try again`);
        }
        files.push({ path: f.path, size: f.size, bytes });
      }
      mods.push({ id: m.id, name: m.name, version: m.version, files });
      log(`Mod: ${m.name}${m.version ? ` ${m.version}` : ''}: ${files.length} files downloaded, every SHA-256 checked.`);
    }
    for (const id of data.mods || []) if (!mods.some((m) => m.id === id)) throw new Error(`release ${build.id} has no mod "${id}": reload the page`);

    // the shader cache, when chosen: the same checks
    let shaders = null;
    if (data.shaders) {
      const cache = shaderCacheOf(build, data.variant);
      if (!cache) throw new Error(`release ${build.id} has no shader cache for this program: reload the page`);
      const files = [];
      for (const f of cache.files) {
        const bytes = await fetchBytes(new URL(f.src, data.releaseBase).href);
        if (bytes.length !== f.size || (await sha256(bytes)) !== f.sha256) {
          throw new Error(`the shader cache file ${f.path} is not the one release ${build.id} names: reload the page and try again`);
        }
        files.push({ path: f.path, size: f.size, bytes });
      }
      shaders = { variants: cache.variants, files };
      log(`Shader cache: ${files.length} files downloaded, every SHA-256 checked.`);
    }

    // the output
    let out;
    if (data.output.kind === 'dir') {
      await prepareDir(data.output.handle, log, { update: data.options.mode === 'update' });
      out = new DirOutput(data.output.handle);
    } else {
      out = new ZipOutput(sink);
    }

    const files = gameFiles(data.entries);
    const cores = Math.max(1, Math.min(16, (navigator.hardwareConcurrency || 4) - 1));
    if (data.options.compression === 'lz4') {
      packing = await startPacking(cores);
      log(`LZ4 ${v(packing.version)} (HC level 9, 256 KB blocks) on ${packing.threads} thread${packing.threads > 1 ? 's' : ''}; ` +
          'every block is decoded again and compared before it is written.');
    }
    let movie = null;
    if (data.options.movies && data.options.mode !== 'update') {
      if (!build.capabilities?.hevc_movies) {
        log(`Release ${build.id}'s NRO does not play H.265 movies: the movies are kept as they are.`);
      } else if (!(await canEncodeHevc())) {
        log('This browser has no H.265 encoder here: the movies are kept as they are.');
      } else {
        const wmv3 = await (await import('./wasm/wmv3.mjs')).default({ print: () => {}, printErr: () => {} });
        movie = (bytes, path, onFrame) => reencodeBurnoutMovie(bytes, wmv3, { onFrame, path });
        log('EXPERIMENTAL: the movies are re-encoded to H.265 (65 % of their bitrate) by this browser\'s video encoder; ' +
            'each new file is checked, and one that fails stays WMV3.');
      }
    }
    if (data.output.kind === 'zip') {
      const ack = new Promise((resolve) => { self.zipReady = resolve; });
      post({ type: 'start', estimate: nro.length + files.reduce((n, f) => n + f.size, 0) });
      await ack;  // the page has opened the download
    }
    const report = await buildPackage({
      release: manifest, build, variant: data.variant, nro, nroSource, options: data.options, out,
      game: { files }, compress: packing ? packing.compress : null, inFlight: Math.max(64, cores * 8), movie, mods, shaders,
      events: { log, progress: (fraction) => post({ type: 'progress', fraction }), stage: (s) => post({ type: 'stage', stage: s }) },
    });
    const info = infoText({ release: manifest, build, variant: data.variant, disc: data.disc, options: data.options,
                            nroSource, packed: report.packed, mods, shaders });
    await report.put('INSTALLER_INFO.txt', new TextEncoder().encode(info));
    packing?.stop();
    packing = null;
    const done = await out.finish();

    // the checks before "done"
    post({ type: 'stage', stage: 'verify' });
    const problems = checkEntries(done.entries, files, data.variant, data.options.mode, !!movie, mods, shaders);
    if (problems.length) throw new Error(`the package is not complete: ${problems.slice(0, 5).join('; ')}`);
    if (data.output.kind === 'dir') {
      log('Reading the written files back from the folder...');
      const wanted = { [`${ROOT}/${NRO_NAME}`]: want.nro_sha256 };
      for (const m of mods) for (const f of m.files) wanted[`${ROOT}/mods/${m.id}/${f.path}`] = await sha256(f.bytes);
      for (const f of shaders?.files || []) wanted[`${ROOT}/${f.path}`] = await sha256(f.bytes);
      const more = await verifyDir(data.output.handle, done.entries, wanted, sha256);
      if (more.length) throw new Error(`the files on the card are not right: ${more.slice(0, 5).join('; ')}`);
    }
    post({ type: 'done', seconds: Math.round((performance.now() - began) / 1000), size: done.size,
           entries: data.output.kind === 'zip' ? done.entries : null, count: done.entries.length,
           build: { id: build.id, version: build.version, commit: build.commit, edition: game?.edition || TITLE_ID },
           packed: report.packed, packedIn: report.packedIn, packedOut: report.packedOut,
           shaders: shaders ? shaders.variants || true : null,
           mods: mods.map((m) => ({ id: m.id, name: m.name, version: m.version })) });
  } catch (error) {
    packing?.stop();
    const message = error.message || String(error);
    sink?.fail(message);
    post({ type: 'error', message, code: error.code, url: error.url });
  }
};

// the page tells the worker the download is open
self.addEventListener('message', ({ data }) => { if (data?.type === 'zip-open' && self.zipReady) self.zipReady(); });
