// burnout-nx-installer: lists a disc image the way the page reads it (lib/xiso.js) and prints default.xex's SHA-256,
// so a release's game file list can be checked against the disc. Prints names and sizes only.
//   node test/list_disc_node.mjs <image.iso>
import { open } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { listXiso } from '../lib/xiso.js';

const path = process.argv[2];
if (!path) { console.error('usage: node test/list_disc_node.mjs <image.iso>'); process.exit(2); }
const fh = await open(path, 'r');
const { size } = await fh.stat();
const read = async (offset, length) => {
  const b = Buffer.alloc(length);
  await fh.read(b, 0, length, offset);
  return new Uint8Array(b.buffer, b.byteOffset, length);
};
const files = await listXiso(read, size);
if (!files) { console.error('not an Xbox 360 disc image'); process.exit(1); }
const xex = files.find((f) => f.path.toLowerCase() === 'default.xex');
const total = files.reduce((n, f) => n + f.size, 0);
console.log(`${files.length} files, ${total} bytes`);
if (xex) console.log(`default.xex ${xex.size} bytes, SHA-256 ${createHash('sha256').update(await read(xex.offset, xex.size)).digest('hex')}`);
if (process.argv.includes('--list')) for (const f of files) console.log(`${f.size}\t${f.path}`);
await fh.close();
