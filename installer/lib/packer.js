// burnout-nx-installer: one LZ4 block packed and checked. Used by pack_worker.js, by worker.js when this browser cannot
// start workers inside a worker, and by the Node tests, so all three do exactly the same.
import { lz4DecodeBlock, sameBytes } from './lz4dec.js';

const rooms = new WeakMap();

function room(m, size) {
  let r = rooms.get(m);
  if (!r || r.size < size) {
    if (r) { m._lz4_free(r.src); m._lz4_free(r.dst); }
    r = { size, src: m._lz4_malloc(size), dst: m._lz4_malloc(size) };
    rooms.set(m, r);
  }
  return r;
}

// lz4: the Emscripten module of wasm/lz4.mjs. Returns a new Uint8Array: the compressed block, or a copy of the block
// when compression does not make it smaller (lib/lz4b.js stores such a block as it is).
export function packBlock(lz4, bytes, level = 9) {
  const r = room(lz4, Math.max(bytes.length, 16));
  lz4.HEAPU8.set(bytes, r.src);
  // room for one byte less than the block: 0 back means it does not get smaller
  const n = bytes.length > 1 ? lz4._lz4_compress(r.src, bytes.length, r.dst, bytes.length - 1, level) : 0;
  if (n <= 0) return bytes.slice();
  const out = lz4.HEAPU8.slice(r.dst, r.dst + n);
  const back = new Uint8Array(bytes.length);
  if (lz4DecodeBlock(out, back) !== bytes.length || !sameBytes(back, bytes)) {
    throw new Error('a packed block did not read back as the original');
  }
  return out;
}
