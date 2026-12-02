// burnout-nx-installer: EXPERIMENTAL. One of Burnout Revenge's movies (ovid/*.xmv: ASF, WMV3 1280x720 with WMA 2 audio)
// re-encoded to H.265 inside the same ASF file, in the browser: upstream's lib/movies.js (culdcept-nx-installer:
// wasm/wmv3 decodes, the browser's WebCodecs encoder encodes) and lib/asf.js (writes the file again).
//
// The port plays such a file through app/src/cpu/burnout_wmv_ffmpeg.cpp (an H.265 frame is told by its start code and
// access unit delimiter and decoded on NVDEC). The port's own tool, tools/burnout_media/hevc_asf_pack.py, makes the
// same kind of file with ffmpeg and walks a quality ladder (35/50/65/80 % of the bitrate, kept at mean PSNR >= 37 dB and
// worst frame >= 30 dB). A browser cannot measure PSNR as that tool does, so this uses one step, 65 % (the step the
// hardest movie, the menu background, needed), and checks the file's STRUCTURE the way hevc_asf_pack.py's `check`
// does (checkMovie below). A movie that fails a check, or does not shrink by 5 %, stays WMV3, which every NRO plays.
import { Asf } from './asf.js';
import { reencodeMovie } from './movies.js';

export const MOVIE = /^ovid\/[^/]+\.xmv$/i;
// Kept as WMV3: measured below the port's quality floor at 65 % with Chrome's encoder (2026-11-28: the menu background
// BG1_N.xmv, mean 36.54 dB, worst frame 27.75 dB, against the floor of 37 / 30).
export const KEEP = new Set(['ovid/bg1_n.xmv']);
export const FRACTION = 0.65;
export const GOP = 120;
const MAX_RATIO = 0.95;

// The NAL unit types of an Annex B access unit.
function nalTypes(au) {
  const types = [];
  for (let i = 0; i + 3 < au.length; i++) {
    if (au[i] === 0 && au[i + 1] === 0 && (au[i + 2] === 1 || (au[i + 2] === 0 && au[i + 3] === 1))) {
      const at = au[i + 2] === 1 ? i + 3 : i + 4;
      if (at < au.length) types.push((au[at] >> 1) & 0x3f);
      i = at;
    }
  }
  return types;
}
const startsWithAud = (au) => (au[0] === 0 && au[1] === 0 && ((au[2] === 0 && au[3] === 1 && au[4] === 0x46 && au[5] === 0x01) ||
                                                              (au[2] === 1 && au[3] === 0x46 && au[4] === 0x01)));

// hevc_asf_pack.py check()'s structure tests, in JavaScript: the same media objects in the same order and times, every
// audio object byte for byte (data, replicated data, key flag), the video objects' replicated data but for their size,
// every header object but the file properties byte for byte, every video frame an H.265 access unit led by a
// delimiter, the first an IDR, and (the port's encoder settings) the parameter sets before every IDR. Returns the
// first problem, or null.
export function checkMovie(packed, original) {
  const pa = new Asf(packed), oa = new Asf(original);
  const po = pa.mediaObjects(), oo = oa.mediaObjects();
  if (po.length !== oo.length) return `${po.length} media objects, the original has ${oo.length}`;
  const vs = oa.videoStream;
  const eq = (a, b) => a.length === b.length && a.every((x, i) => x === b[i]);
  let idr = 0;
  for (let k = 0; k < oo.length; k++) {
    const x = po[k], y = oo[k];
    if (x.stream !== y.stream || x.number !== y.number || x.time !== y.time) return `object order or time differs at stream ${y.stream} object ${y.number}`;
    if (x.stream !== vs) {
      if (!eq(x.data, y.data) || !eq(x.rep, y.rep) || x.key !== y.key) return `audio object ${y.number} differs`;
      continue;
    }
    if (!eq(x.rep.subarray(4), y.rep.subarray(4))) return `video object ${y.number}: replicated data differs`;
    if (!startsWithAud(x.data)) return `video frame ${y.number} is not an H.265 access unit with a delimiter first`;
    const types = nalTypes(x.data);
    const isIdr = types.includes(19) || types.includes(20);
    if (k === oo.findIndex((o) => o.stream === vs) && !isIdr) return 'the first frame is not an IDR';
    if (isIdr) {
      idr++;
      if (!(types.includes(32) && types.includes(33) && types.includes(34))) return `IDR frame ${y.number} has no parameter sets before it`;
    }
  }
  const head = (a) => [a.buf.subarray(0, a.fp), a.buf.subarray(a.fp + 104, a.headerSize)];
  const [p1, p2] = head(pa), [o1, o2] = head(oa);
  if (!eq(p1, o1) || !eq(p2, o2)) return 'a header object other than the file properties differs';
  if (!idr) return 'no IDR frame';
  return null;
}

// The file written again as the port's hevc_asf_pack.py build() writes it (its asf.py PacketWriter), not as upstream's
// lib/asf.js does: every media object in its original order (upstream's writer holds an audio object back for the next
// packet, which changes the order the port's check and player were verified with); an audio object whole in one packet,
// a new packet started when it does not fit; each packet's send time the send time of the object that starts it; each
// duration the time to the next packet's, the last one's the original last packet's; video key flags from the H.265
// frames (IDR); the simple index rebuilt (the packet holding the start of the last IDR at or before each interval).
const HEAD = 3 + 2 + 2 + 6 + 1;  // EC, flags, padding, send time + duration, payload flags
const MAX_PAYLOADS = 63;
const overhead = (repLen) => 1 + 1 + 4 + 1 + repLen + 2;
const GUID_SIMPLE_INDEX = [0x90, 0x08, 0x00, 0x33, 0xb1, 0xe5, 0xcf, 0x11, 0x89, 0xf4, 0x00, 0xa0, 0xc9, 0x03, 0x49, 0xcb];

function lastPacketDuration(a) {
  const { buf, v } = a;
  let i = a.data + 50 + (a.packets - 1) * a.packetSize;
  const ec = buf[i];
  if (ec & 0x80) i += 1 + (ec & 0x0f);
  const flags = buf[i];
  i += 2;
  const skip = (kind) => (kind === 0 ? 0 : kind === 1 ? 1 : kind === 2 ? 2 : 4);
  i += skip((flags >> 5) & 3) + skip((flags >> 1) & 3) + skip((flags >> 3) & 3);
  return v.getUint16(i + 4, true);
}

export function writeLikePort(a, objs) {
  const P = a.packetSize;
  const packets = [];  // { send, payloads: [[stream, key, number, offset, rep, data]] }
  let cur = null, used = 0;
  const open = (send) => { cur = { send, payloads: [] }; packets.push(cur); used = HEAD; };
  const room = (repLen) => (!cur || cur.payloads.length >= MAX_PAYLOADS ? -1 : P - used - overhead(repLen));
  const startOf = new Map();  // video object -> [first packet, last packet]
  for (const o of objs) {
    const video = o.stream === a.videoStream;
    const rep = new Uint8Array(o.rep);
    if (video) new DataView(rep.buffer).setUint32(0, o.data.length, true);
    const key = video ? nalTypes(o.data).some((t) => t === 19 || t === 20) : o.key;
    if (!cur) open(o.send);
    const first = packets.length && room(rep.length) > 0 ? packets.length - 1 : packets.length;
    let pos = 0;
    while (pos < o.data.length || (pos === 0 && !o.data.length)) {
      const r = room(rep.length), need = o.data.length - pos;
      if (!video && pos === 0 && r < need) {
        if (HEAD + overhead(rep.length) + need > P) throw new Error(`an object of ${need} bytes does not fit in one packet`);
        open(o.send);
        continue;
      }
      if (r <= 0) { open(o.send); continue; }
      const take = Math.min(r, need);
      cur.payloads.push([o.stream, key, o.number, pos, rep, o.data.subarray(pos, pos + take)]);
      used += overhead(rep.length) + take;
      pos += take;
      if (!o.data.length) break;
    }
    if (video) startOf.set(o, [first, packets.length - 1]);
    o.key = key;
  }
  const lastDur = lastPacketDuration(a);
  const body = new Uint8Array(packets.length * P);
  const bv = new DataView(body.buffer);
  packets.forEach((p, k) => {
    const dur = k + 1 < packets.length ? Math.max(0, packets[k + 1].send - p.send) : lastDur;
    let at = k * P;
    body[at++] = 0x82; body[at++] = 0; body[at++] = 0;
    body[at++] = 0x01 | (2 << 3);                         // multiple payloads, WORD padding length
    body[at++] = 0x01 | (3 << 2) | (1 << 4) | (1 << 6);   // replicated BYTE, offset DWORD, number BYTE, stream BYTE
    const sizes = p.payloads.reduce((n, pl) => n + overhead(pl[4].length) + pl[5].length, 0);
    const padding = P - (HEAD + sizes);
    if (padding < 0) throw new Error('packet overflow');
    bv.setUint16(at, padding, true); at += 2;
    bv.setUint32(at, p.send, true); at += 4;
    bv.setUint16(at, Math.min(dur, 0xffff), true); at += 2;
    body[at++] = p.payloads.length | (2 << 6);           // WORD payload lengths
    for (const [stream, key, number, offset, rep, data] of p.payloads) {
      body[at++] = stream | (key ? 0x80 : 0);
      body[at++] = number & 0xff;
      bv.setUint32(at, offset, true); at += 4;
      body[at++] = rep.length;
      body.set(rep, at); at += rep.length;
      bv.setUint16(at, data.length, true); at += 2;
      body.set(data, at); at += data.length;
    }
  });

  // the objects after the data object: the simple index rebuilt, the rest as they were
  const { buf, v } = a;
  const tail = [];
  const sameGuid = (at, g) => g.every((b, k) => buf[at + k] === b);
  for (let i = a.after; i + 24 <= buf.length;) {
    const size = Number(v.getBigUint64(i + 16, true));
    if (sameGuid(i, GUID_SIMPLE_INDEX)) {
      const interval = Number(v.getBigUint64(i + 40, true)), count = v.getUint32(i + 52, true);
      const keys = objs.filter((o) => o.stream === a.videoStream && o.key).map((o) => [(o.time - a.preroll) * 10000, ...startOf.get(o)]);
      const obj = new Uint8Array(56 + count * 6);
      obj.set(buf.subarray(i, i + 56));
      const ov = new DataView(obj.buffer);
      let k = 0, maxCount = 1;
      for (let e = 0; e < count; e++) {
        const t = e * interval;
        while (k + 1 < keys.length && keys[k + 1][0] <= t) k++;
        const [first, last] = keys.length ? [keys[k][1], keys[k][2]] : [0, 0];
        maxCount = Math.max(maxCount, last - first + 1);
        ov.setUint32(56 + e * 6, first, true);
        ov.setUint16(56 + e * 6 + 4, last - first + 1, true);
      }
      ov.setUint32(48, maxCount, true);
      ov.setBigUint64(16, BigInt(obj.length), true);
      tail.push(obj);
    } else {
      tail.push(buf.subarray(i, i + size));
    }
    i += size;
  }
  const tailLen = tail.reduce((n, t) => n + t.length, 0);
  const total = a.headerSize + 50 + body.length + tailLen;
  const out = new Uint8Array(total);
  const w = new DataView(out.buffer);
  out.set(buf.subarray(0, a.headerSize + 50));
  w.setBigUint64(a.fp + 40, BigInt(total), true);           // file properties: file size
  w.setBigUint64(a.fp + 56, BigInt(packets.length), true);  // data packets
  w.setBigUint64(a.data + 16, BigInt(50 + body.length), true);
  w.setBigUint64(a.data + 40, BigInt(packets.length), true);
  out.set(body, a.headerSize + 50);
  let at = a.headerSize + 50 + body.length;
  for (const t of tail) { out.set(t, at); at += t.length; }
  return out;
}

// bytes: the original .xmv; wmv3: wasm/wmv3.mjs's module. -> { bytes, kbps, why } (bytes null: keep the original).
export async function reencodeBurnoutMovie(bytes, wmv3, { onFrame = null, path = '' } = {}) {
  if (KEEP.has(path.toLowerCase())) return { bytes: null, why: 'below the port\'s picture-quality floor at this bitrate when measured (kept on purpose)' };
  let r;
  try {
    r = await reencodeMovie(bytes, wmv3, { fraction: FRACTION, gop: GOP, onFrame, write: writeLikePort });
  } catch (e) {
    return { bytes: null, why: e.message || String(e) };
  }
  if (!r.bytes) return { bytes: null, why: r.why };
  if (r.bytes.length >= bytes.length * MAX_RATIO) return { bytes: null, why: `it would save under 5 % (${(100 * r.bytes.length / bytes.length).toFixed(0)} %)` };
  let problem;
  try {
    problem = checkMovie(r.bytes, bytes);
  } catch (e) {
    problem = e.message || String(e);
  }
  if (problem) return { bytes: null, why: `the new file failed its check: ${problem}` };
  return { bytes: r.bytes, kbps: r.kbps, why: null };
}
