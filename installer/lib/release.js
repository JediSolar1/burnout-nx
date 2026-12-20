// burnout-nx-installer: release/manifest.json (written by tools/make_release.py), and which program (NRO) a package
// gets. The manifest, schema 1:
//   { schema, package, generated, latest,
//     games:  { <default.xex SHA-256>: { edition, files: { path: size } } },      the disc copies the port is made from
//     builds: [ { id, version, commit, source, built, notes, xex_sha256,
//                 capabilities: { lz4b, hevc_movies },                            what that NRO reads
//                 variants: { general | tester: { nro_sha256, nro_size, build_kind, nro: "builds/<id>/<variant>/burnout-nx.nro",
//                                                  an https:// address, or null } },
//                 shader_cache: { name, variants, nro_sha256, files: [ { path, src, size, sha256 } ] },   (0.1.1, optional)
//                 mods: { <id>: { name, version, summary, default, files: [ { path, src, size, sha256 } ] } } } ] }  (0.5.0, optional)
// A variant whose "nro" is a path is downloaded from this site ("precompiled"); one with null is known by its hash
// only, and the player gives that NRO themself (an NRO they were given or compiled): the page checks it is that file.
// 0.5.0: "nro" may also be a whole https:// address (the port's GitHub release file). A browser is not always allowed
// to read such a file from another site, so the page then offers the address as a link and takes the downloaded
// file from the player; either way the file is accepted only with the SHA-256 this list names.
// A mod's files live under builds/<id>/mods/<mod>/ and go to switch/burnout-nx/mods/<mod>/<path> in the package.
// The shader cache's files live under builds/<id>/shader-cache/ and go to switch/burnout-nx/ beside the program. It is
// made with one program and offered with that one only: nro_sha256 must be the program's of the variant chosen.
// Release files live under builds/<id>/ and an id is never reused (the port's numbering rule), so a cached file of
// one release can never be taken for another's; every file is checked by its SHA-256 anyway.

export const SCHEMA = 1;

export function checkManifest(m) {
  if (!m || m.schema !== SCHEMA) throw new Error('the release list (release/manifest.json) is not one this page reads: reload the page');
  if (!Array.isArray(m.builds)) throw new Error('the release list has no builds');
  return m;
}

export function buildsFor(m, xexSha) { return m.builds.filter((b) => b.xex_sha256 === xexSha); }

export function latestBuild(m, xexSha) {
  const list = buildsFor(m, xexSha);
  return list.find((b) => b.id === m.latest) || list[list.length - 1] || null;
}

export const hosted = (build, variant) => !!build?.variants?.[variant]?.nro;
// The NRO's address: the variant's "nro" against the release folder (an absolute https:// address stays as it is).
export const remote = (build, variant) => /^https:\/\//i.test(build?.variants?.[variant]?.nro || '');
export function nroUrl(releaseBase, build, variant) {
  const nro = build?.variants?.[variant]?.nro;
  if (!nro) return null;
  if (/^[a-z][a-z0-9+.-]*:/i.test(nro) && !remote(build, variant)) throw new Error('the release list names an address that is not https');
  return new URL(nro, releaseBase).href;
}

// The mods a release offers: [{ id, name, version, summary, default, files }]. A mod's file paths are plain relative
// paths (no "..", no drive, no leading slash): anything else is a damaged list and is refused.
export function modsOf(build) {
  const out = [];
  for (const [id, m] of Object.entries(build?.mods || {})) {
    if (!/^[a-z0-9_-]{1,32}$/.test(id) || !Array.isArray(m.files) || !m.files.length) throw new Error(`the release list's mod "${id}" is not one this page reads`);
    for (const f of m.files) {
      const bad = (p) => typeof p !== 'string' || !p || p.startsWith('/') || /(^|\/)\.\.?(\/|$)/.test(p) || /[\\:*?"<>|]/.test(p);
      if (bad(f.path) || bad(f.src) || !/^[0-9a-f]{64}$/.test(f.sha256 || '') || !Number.isInteger(f.size)) {
        throw new Error(`the release list's mod "${id}" names a file this page will not write (${f.path})`);
      }
    }
    out.push({ id, name: m.name || id, version: m.version || '', summary: m.summary || '', default: !!m.default, files: m.files });
  }
  return out;
}

// The shader cache a release offers with a variant's program: { name, variants, files }, or null. Only the three files the
// program reads beside itself are ever written.
export const SHADER_FILES = ['deko3d_shaders.bin', 'deko3d_shaders.bin.idx', 'pipeline_list.bin'];
export function shaderCacheOf(build, variant) {
  const c = build?.shader_cache;
  if (!c || !Array.isArray(c.files)) return null;
  if (c.nro_sha256 !== build.variants?.[variant]?.nro_sha256) return null;
  const names = c.files.map((f) => f.path);
  if (new Set(names).size !== names.length || !names.includes('deko3d_shaders.bin')) throw new Error('the release list\'s shader cache is not one this page reads');
  for (const f of c.files) {
    if (!SHADER_FILES.includes(f.path) || typeof f.src !== 'string' || !/^builds\/[0-9A-Za-z._-]+\/shader-cache\/[0-9a-z_.]+$/.test(f.src) ||
        !/^[0-9a-f]{64}$/.test(f.sha256 || '') || !Number.isInteger(f.size)) {
      throw new Error(`the release list's shader cache names a file this page will not write (${f.path})`);
    }
  }
  return { name: c.name || 'Precompiled shader cache', variants: Number.isInteger(c.variants) ? c.variants : 0, files: c.files };
}

// An NRO the player gave: the build and variant whose hash it has, or null.
export function identifyNro(m, sha) {
  for (const b of m.builds) {
    for (const [variant, v] of Object.entries(b.variants || {})) if (v.nro_sha256 === sha) return { build: b, variant };
  }
  return null;
}

// The NRO header's "NRO0" magic at 0x10 (homebrew's NRO format); an NRO also carries its NACP (title, author, version)
// in its asset section, read here for the page's line about an NRO it does not know.
export function nroInfo(bytes) {
  if (bytes.length < 0x80) return null;
  const magic = String.fromCharCode(...bytes.subarray(0x10, 0x14));
  if (magic !== 'NRO0') return null;
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const size = v.getUint32(0x18, true);
  const info = { size };
  if (size + 0x38 <= bytes.length && String.fromCharCode(...bytes.subarray(size, size + 4)) === 'ASET') {
    const nacpAt = size + Number(v.getBigUint64(size + 0x18, true));
    const nacpLen = Number(v.getBigUint64(size + 0x20, true));
    if (nacpLen >= 0x3100 && nacpAt + 0x3100 <= bytes.length) {
      const str = (at, len) => new TextDecoder().decode(bytes.subarray(at, at + len)).replace(/\0[\s\S]*$/, '');
      info.title = str(nacpAt, 0x200);
      info.author = str(nacpAt + 0x200, 0x100);
      info.version = str(nacpAt + 0x3060, 0x10);
    }
  }
  return info;
}
