// burnout-nx-installer: checks a downloaded package zip against what the page wrote into it. The download is streamed
// as it is made, so the page cannot see the file it became; the player chooses it afterwards and this reads it:
// the central directory (ZIP64 end record, as lib/zip.js writes it), every entry's name and size against the list the
// writer kept, and every byte again for its CRC-32. A zip cut short, renamed files, or a damaged download fail here.
//   read(offset, length) -> Promise<Uint8Array>; size: the file's size; expected: [{ path, size, crc }].
//   onProgress(fraction). Returns a list of problems (empty: the zip is the one that was made).
import { crc32Update } from './zip.js';

export async function readDirectory(read, size) {
  const tailLen = Math.min(size, 98 + 65536);
  const tail = await read(size - tailLen, tailLen);
  const tv = new DataView(tail.buffer, tail.byteOffset, tail.byteLength);
  let eocd = -1;
  for (let i = tail.length - 22; i >= 0; i--) if (tv.getUint32(i, true) === 0x06054b50) { eocd = i; break; }
  if (eocd < 0) throw new Error('this is not a zip, or it is cut short (no end record): download it again');
  let count = tv.getUint16(eocd + 10, true), dirSize = tv.getUint32(eocd + 12, true), dirStart = tv.getUint32(eocd + 16, true);
  if (eocd >= 20 && tv.getUint32(eocd - 20, true) === 0x07064b50) {
    const z64at = Number(tv.getBigUint64(eocd - 12, true));
    const z = await read(z64at, 56);
    const zv = new DataView(z.buffer, z.byteOffset, z.byteLength);
    if (zv.getUint32(0, true) !== 0x06064b50) throw new Error('the zip\'s ZIP64 end record is damaged');
    count = Number(zv.getBigUint64(32, true));
    dirSize = Number(zv.getBigUint64(40, true));
    dirStart = Number(zv.getBigUint64(48, true));
  }
  if (dirStart + dirSize > size) throw new Error('the zip is cut short: download it again');
  const dir = await read(dirStart, dirSize);
  const dv = new DataView(dir.buffer, dir.byteOffset, dir.byteLength);
  const dec = new TextDecoder();
  const entries = [];
  let at = 0;
  for (let i = 0; i < count; i++) {
    if (at + 46 > dir.length || dv.getUint32(at, true) !== 0x02014b50) throw new Error('the zip\'s directory is damaged');
    const crc = dv.getUint32(at + 16, true);
    let compressed = dv.getUint32(at + 20, true), plain = dv.getUint32(at + 24, true);
    const method = dv.getUint16(at + 10, true);
    const nameLen = dv.getUint16(at + 28, true), extraLen = dv.getUint16(at + 30, true), commentLen = dv.getUint16(at + 32, true);
    let offset = dv.getUint32(at + 42, true);
    const path = dec.decode(dir.subarray(at + 46, at + 46 + nameLen));
    let x = at + 46 + nameLen;
    const xEnd = x + extraLen;
    while (x + 4 <= xEnd) {
      const id = dv.getUint16(x, true), len = dv.getUint16(x + 2, true);
      if (id === 1) {
        let p = x + 4;
        if (plain === 0xffffffff) { plain = Number(dv.getBigUint64(p, true)); p += 8; }
        if (compressed === 0xffffffff) { compressed = Number(dv.getBigUint64(p, true)); p += 8; }
        if (offset === 0xffffffff) { offset = Number(dv.getBigUint64(p, true)); }
      }
      x += 4 + len;
    }
    entries.push({ path, crc, size: plain, compressed, method, offset });
    at = xEnd + commentLen;
  }
  return entries;
}

export async function verifyZip(read, size, expected, onProgress = () => {}) {
  const problems = [];
  let entries;
  try {
    entries = await readDirectory(read, size);
  } catch (e) {
    return [e.message];
  }
  const byPath = new Map(entries.map((e) => [e.path, e]));
  for (const want of expected) {
    const got = byPath.get(want.path);
    if (!got) problems.push(`${want.path} is not in the zip`);
    else if (got.size !== want.size || got.crc !== want.crc) problems.push(`${want.path} in the zip is not the one written`);
  }
  if (entries.length !== expected.length) problems.push(`the zip has ${entries.length} files, ${expected.length} were written`);
  if (problems.length) return problems;
  const total = entries.reduce((n, e) => n + e.size, 0) || 1;
  let done = 0;
  for (const e of entries) {
    if (e.method !== 0 || e.compressed !== e.size) { problems.push(`${e.path}: not stored as this page writes`); continue; }
    const head = await read(e.offset, 30);
    const hv = new DataView(head.buffer, head.byteOffset, head.byteLength);
    if (hv.getUint32(0, true) !== 0x04034b50) { problems.push(`${e.path}: its local header is damaged`); continue; }
    let at = e.offset + 30 + hv.getUint16(26, true) + hv.getUint16(28, true);
    const end = at + e.size;
    let crc = 0;
    while (at < end) {
      const n = Math.min(8 << 20, end - at);
      crc = crc32Update(crc, await read(at, n));
      at += n;
      done += n;
      onProgress(done / total);
    }
    if (crc !== e.crc) problems.push(`${e.path} is damaged in the downloaded zip`);
  }
  return problems;
}
