// burnout-nx-installer: one packing worker. LZ4 HC (wasm/lz4.mjs: LZ4 1.10.0, from renut_nx_ultimate_installer and
// rr6-nx-installer, GPL-3.0) compresses a block; the block is then decoded again here (lib/lz4dec.js) and compared with
// the original, so a block that would not read back as the original is never written.
// Answers { id, bytes, level } with { id, bytes } (the compressed block, or the block itself when that is not
// smaller) or { id, error }.
import createLz4Module from './wasm/lz4.mjs';
import { packBlock } from './lib/packer.js';

const lz4 = await createLz4Module();
self.onmessage = ({ data }) => {
  const { id, bytes, level } = data;
  try {
    const out = packBlock(lz4, bytes, level);
    self.postMessage({ id, bytes: out }, [out.buffer]);
  } catch (error) {
    self.postMessage({ id, error: error.message || String(error) });
  }
};
self.postMessage({ ready: true, version: lz4._lz4_version() });
