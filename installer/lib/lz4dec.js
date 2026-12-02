// burnout-nx-installer: an LZ4 block decoder (the LZ4 block format, as lz4.c's LZ4_decompress_safe reads it), used
// only to check each packed block against the original before it is written: the page never writes a block it has
// not read back. Returns the number of bytes written to `out`, or throws on a malformed block.
export function lz4DecodeBlock(src, out) {
  let s = 0, d = 0;
  const end = src.length;
  while (s < end) {
    const token = src[s++];
    let lit = token >>> 4;
    if (lit === 15) {
      let b;
      do { if (s >= end) throw new Error('lz4: literal length past the end'); b = src[s++]; lit += b; } while (b === 255);
    }
    if (s + lit > end || d + lit > out.length) throw new Error('lz4: literals past the end');
    out.set(src.subarray(s, s + lit), d);
    s += lit;
    d += lit;
    if (s >= end) break;  // the last sequence has literals only
    if (s + 2 > end) throw new Error('lz4: offset past the end');
    const offset = src[s] | (src[s + 1] << 8);
    s += 2;
    if (offset === 0 || offset > d) throw new Error('lz4: bad offset');
    let len = token & 15;
    if (len === 15) {
      let b;
      do { if (s >= end) throw new Error('lz4: match length past the end'); b = src[s++]; len += b; } while (b === 255);
    }
    len += 4;
    if (d + len > out.length) throw new Error('lz4: match past the end');
    let from = d - offset;
    if (offset >= len) {
      out.copyWithin(d, from, from + len);
      d += len;
    } else {
      for (let i = 0; i < len; i++) out[d++] = out[from++];
    }
  }
  return d;
}

export function sameBytes(a, b) {
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}
