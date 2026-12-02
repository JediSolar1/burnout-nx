// burnout-nx-installer: where the package goes.
//   ZipOutput  the zip (lib/zip.js, stored, ZIP64), streamed to `sink` (the download, or a file in the Node test);
//              it remembers each entry's size and CRC-32 so the downloaded file can be checked afterwards
//              (lib/verify_zip.js).
//   DirOutput  a folder the player chose (the File System Access API: Chrome and Edge on a computer), normally the
//              root of the SD card; files are written in place and read back by verifyDir().
import { ROOT } from './burnout.js';
import { ZipWriter } from './zip.js';

export class ZipOutput {
  constructor(sink) { this.zip = new ZipWriter(sink); }
  addBytes(path, bytes) { return this.zip.addBytes(path, bytes); }
  addFile(path, size, chunks, onChunk) { return this.zip.addFile(path, size, chunks, onChunk); }
  addStream(path, chunks, onChunk) { return this.zip.addStream(path, chunks, onChunk); }
  async finish() {
    const size = await this.zip.finish();
    const dec = new TextDecoder();
    return { size, entries: this.zip.entries.map((e) => ({ path: dec.decode(e.name), size: e.size, crc: e.crc })) };
  }
}

async function dirOf(root, parts, create) {
  let d = root;
  for (const p of parts) d = await d.getDirectoryHandle(p, { create });
  return d;
}

const split = (path) => {
  const parts = path.split('/');
  return { dirs: parts.slice(0, -1), name: parts[parts.length - 1] };
};

async function exists(dir, name, kind) {
  try {
    if (kind === 'dir') await dir.getDirectoryHandle(name);
    else await dir.getFileHandle(name);
    return true;
  } catch {
    return false;
  }
}

const stamp = () => new Date().toISOString().replace(/[-:]/g, '').replace('T', '-').slice(0, 15);

// Before anything is written to a folder: refuse a game_root that already has files (a plain copy and a packed copy
// must never mix: the console prefers a plain NAME over NAME.lz4b, so an old file would shadow a new one), and keep a
// copy of an existing NRO and renut.toml. Returns lines for the log.
export async function prepareDir(root, log, { update = false } = {}) {
  const lines = [];
  let pkg;
  try {
    pkg = await dirOf(root, ROOT.split('/'), false);
  } catch {
    return lines;  // nothing of ours there yet
  }
  if (!update && await exists(pkg, 'game_root', 'dir')) {
    const gr = await pkg.getDirectoryHandle('game_root');
    for await (const _ of gr.keys()) {  // eslint-disable-line no-unused-vars
      throw new Error(`${ROOT}/game_root already has files in this folder. Delete that game_root folder first (or ` +
                      'choose an empty folder, or use the zip download), then try again: an old copy of the game ' +
                      'left there would be read instead of the new one.');
    }
  }
  for (const name of ['burnout-nx.nro', 'renut.toml']) {
    if (!(await exists(pkg, name, 'file'))) continue;
    const bak = `${name}.${stamp()}.bak`;
    const file = await (await pkg.getFileHandle(name)).getFile();
    const w = await (await pkg.getFileHandle(bak, { create: true })).createWritable();
    await w.write(file);
    await w.close();
    lines.push(`Kept the old ${name} as ${bak}.`);
  }
  for (const l of lines) log(l);
  return lines;
}

export class DirOutput {
  constructor(root) { this.root = root; this.entries = []; }

  async open(path) {
    const { dirs, name } = split(path);
    const dir = await dirOf(this.root, dirs, true);
    return (await dir.getFileHandle(name, { create: true })).createWritable();
  }

  async addFile(path, size, chunks, onChunk = null) {
    const w = await this.open(path);
    let written = 0;
    try {
      for await (const c of chunks) {
        await w.write(c);
        written += c.length;
        if (onChunk) onChunk(c);
      }
      await w.close();
    } catch (e) {
      await w.abort().catch(() => {});
      throw e;
    }
    if (size !== null && written !== size) throw new Error(`${path}: expected ${size} bytes, read ${written}`);
    this.entries.push({ path, size: written });
    return written;
  }

  addBytes(path, bytes) { return this.addFile(path, bytes.length, [bytes]); }
  addStream(path, chunks, onChunk) { return this.addFile(path, null, chunks, onChunk); }
  async finish() { return { size: this.entries.reduce((n, e) => n + e.size, 0), entries: this.entries }; }
}

// Every file written to the folder, read back: its size, and for the small files (the NRO, the settings) their bytes'
// SHA-256 against what was meant to be written. wanted: { path: sha256 }.
export async function verifyDir(root, entries, wanted, sha256) {
  const problems = [];
  for (const e of entries) {
    const { dirs, name } = split(e.path);
    let file;
    try {
      file = await (await (await dirOf(root, dirs, false)).getFileHandle(name)).getFile();
    } catch {
      problems.push(`${e.path} cannot be read back`);
      continue;
    }
    if (file.size !== e.size) problems.push(`${e.path} has ${file.size} bytes on the card, ${e.size} were written`);
    else if (wanted[e.path] && (await sha256(new Uint8Array(await file.arrayBuffer()))) !== wanted[e.path]) {
      problems.push(`${e.path} on the card is not what was written`);
    }
  }
  return problems;
}
