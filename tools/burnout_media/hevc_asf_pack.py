#!/usr/bin/env python3
"""burnout-nx: a movie (ovid/*.xmv: ASF, WMV3 video, WMA 2 audio) with its video re-encoded as H.265.

  python tools/burnout_media/hevc_asf_pack.py pack IN.xmv OUT.xmv [--fraction 0.35] [--encoder nvenc|x265]
  python tools/burnout_media/hevc_asf_pack.py check PACKED.xmv ORIGINAL.xmv [--every 1]

What changes and what does not (docs/media-compression-burnout.md has the reasons):
- Every header object is kept byte for byte except the file properties' file size and packet count, and the data
  object's size and packet count. The video stream still declares WMV3 with its sequence header: the game's XMedia
  player and the WMV9 wrapper see the movie as before, and burnout_wmv_ffmpeg.cpp decodes each frame whose bytes are an
  H.265 access unit with nxvideo (NVDEC) instead.
- One H.265 access unit per original video frame, in the same order, with the same presentation time and the same
  replicated data (the object size updated): frame order, frame times and audio sync stay the original's. No B frames,
  an access unit delimiter in front of each frame, parameter sets in front of each IDR, an IDR every 120 frames.
- The audio objects are copied byte for byte and each stays whole in one packet (split audio objects made other games'
  intros play slowly and silently). Each object keeps the send time of the packet it started in.
- The simple index is rebuilt for the new packets (the packet of the last IDR at or before each second).

The H.265 bitrate is a fraction of the original video bitrate (35 % by default, the base's figure for WMV3). check
decodes both videos and reports the PSNR of every Nth frame; pack runs it on every 30th frame and refuses an output
whose mean PSNR is below --min-psnr. Needs ffmpeg and ffprobe on PATH. Game data: never commit or share what it writes.
"""
import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import asf  # noqa: E402

AUD = 35


def nal_units(es):
    """(type, start) of each NAL unit in an Annex B stream (start = its start code's first byte)."""
    out = []
    i, n = 0, len(es)
    while True:
        j = es.find(b'\x00\x00\x01', i)
        if j < 0 or j + 3 >= n:
            break
        start = j - 1 if j > 0 and es[j - 1] == 0 else j
        out.append(((es[j + 3] >> 1) & 0x3F, start))
        i = j + 3
    return out


def split_access_units(es):
    """The stream cut in front of each access unit delimiter."""
    starts = [s for t, s in nal_units(es) if t == AUD]
    if not starts or starts[0] != 0:
        raise asf.AsfError('the H.265 stream does not start with an access unit delimiter')
    return [es[a:b] for a, b in zip(starts, starts[1:] + [len(es)])]


def is_idr(au):
    return any(t in (19, 20) for t, _ in nal_units(au))


def decode_cmd(src):
    return ['ffmpeg', '-v', 'error', '-nostdin', '-i', src, '-map', '0:v:0', '-fps_mode', 'passthrough',
            '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-']


def encode_cmd(w, h, rate, kbps, encoder, out, cq=None):
    common = ['ffmpeg', '-v', 'error', '-nostdin', '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-s', f'{w}x{h}',
              '-r', f'{rate:.6f}', '-i', '-']
    if encoder == 'nvenc':
        rc = (['-cq', str(cq), '-b:v', '0', '-maxrate', f'{int(kbps * 1.5)}k', '-bufsize', f'{kbps * 2}k'] if cq else
              ['-b:v', f'{kbps}k', '-maxrate', f'{int(kbps * 1.5)}k', '-bufsize', f'{kbps * 2}k'])
        enc = ['-c:v', 'hevc_nvenc', '-preset', 'p7', '-tune', 'hq', '-multipass', 'fullres', '-rc', 'vbr'] + rc + [
               '-spatial-aq', '1', '-bf', '0',
               '-g', '120', '-forced-idr', '1', '-no-scenecut', '1', '-aud', '1', '-profile:v', 'main']
    else:
        enc = ['-c:v', 'libx265', '-preset', 'slow', '-b:v', f'{kbps}k', '-x265-params',
               'bframes=0:keyint=120:min-keyint=120:scenecut=0:open-gop=0:repeat-headers=1:aud=1:log-level=error']
    return common + enc + ['-pix_fmt', 'yuv420p', '-bsf:v', 'dump_extra=freq=keyframe', '-f', 'hevc', out]


def pump(src_proc, dst_proc, counter):
    frame = counter['frame']
    while True:
        b = src_proc.stdout.read(1 << 20)
        if not b:
            break
        counter['bytes'] += len(b)
        dst_proc.stdin.write(b)
    dst_proc.stdin.close()
    counter['frames'] = counter['bytes'] // frame


def encode_video(src, w, h, rate, kbps, encoder, out, cq=None):
    frame = w * h * 3 // 2
    dec = subprocess.Popen(decode_cmd(src), stdout=subprocess.PIPE)
    enc = subprocess.Popen(encode_cmd(w, h, rate, kbps, encoder, out, cq), stdin=subprocess.PIPE)
    counter = {'bytes': 0, 'frame': frame}
    t = threading.Thread(target=pump, args=(dec, enc, counter))
    t.start()
    t.join()
    if dec.wait() != 0 or enc.wait() != 0:
        raise asf.AsfError('ffmpeg failed (decode %s, encode %s)' % (dec.returncode, enc.returncode))
    if counter['bytes'] % frame:
        raise asf.AsfError('the decoded video is not a whole number of frames')
    return counter['frames']


def build(a, video_aus):
    """The new file's bytes: header (patched), data object with new packets, rebuilt simple index."""
    objs = a.media_objects()
    vstream = [n for n, k in a.streams.items() if k == 'video']
    if len(vstream) != 1:
        raise asf.AsfError('not one video stream')
    vstream = vstream[0]
    video = [m for m in objs if m.stream == vstream]
    if len(video) != len(video_aus):
        raise asf.AsfError('%d video frames in the file, %d H.265 access units' % (len(video), len(video_aus)))
    w = asf.PacketWriter(a.packet_size)
    vi = 0
    start_packet = {}  # video frame index -> (first packet, last packet)
    for m in objs:
        if m.stream == vstream:
            au = video_aus[vi]
            repl = struct.pack('<I', len(au)) + m.repl[4:]
            first = len(w.packets) - 1 if w.packets and w.room(len(repl)) > 0 else len(w.packets)
            w.add_object(m.stream, is_idr(au), m.number, repl, au, m.send_time)
            start_packet[vi] = (first, len(w.packets) - 1)
            vi += 1
        else:
            w.add_object(m.stream, m.key, m.number, m.repl, bytes(m.data), m.send_time, whole=True)
    times = [p[0] for p in w.packets]
    durations = [max(0, b - t) for t, b in zip(times, times[1:])] + [a._parse_packet_head(
        a.packet_bytes(a.data_packets - 1))[2]]
    packets = w.bytes(durations)
    count = len(w.packets)

    # Simple index: for each interval, the packet holding the start of the last IDR at or before it.
    idx = a.simple_index()
    tail = b''
    if idx is not None:
        interval, _max, entries = idx
        keys = [(video[i].pres_time - a.preroll) * 10000 for i in range(len(video)) if is_idr(video_aus[i])]
        key_frames = [i for i in range(len(video)) if is_idr(video_aus[i])]
        new_entries = []
        k = 0
        for e in range(len(entries)):
            t = e * interval
            while k + 1 < len(keys) and keys[k + 1] <= t:
                k += 1
            first, last = start_packet[key_frames[k]]
            new_entries.append((first, last - first + 1))
        max_count = max(c for _, c in new_entries)
        g, off, size = [x for x in a.trailing if x[0] == asf.GUID_SIMPLE_INDEX][0]
        body = bytearray(a.raw[off:off + 56])
        struct.pack_into('<QII', body, 40, interval, max_count, len(new_entries))
        for p, c in new_entries:
            body += struct.pack('<IH', p, c)
        struct.pack_into('<Q', body, 16, len(body))
        tail = bytes(body)
    for g, off, size in a.trailing:
        if g != asf.GUID_SIMPLE_INDEX:
            tail += a.raw[off:off + size]

    header = bytearray(a.raw[:a.header_size])
    data_head = bytearray(a.raw[a.data_offset:a.packets_offset])
    struct.pack_into('<Q', data_head, 16, 50 + len(packets))
    struct.pack_into('<Q', data_head, 40, count)
    total = len(header) + len(data_head) + len(packets) + len(tail)
    fp = a.fp_offset + 24
    struct.pack_into('<Q', header, fp + 16, total)
    struct.pack_into('<Q', header, fp + 32, count)
    return bytes(header) + bytes(data_head) + packets + tail


def psnr(original, packed_es, w, h, every):
    """Mean and lowest PSNR (Y) of every Nth frame: the original's decode against the H.265 stream's."""
    frame = w * h * 3 // 2
    a = subprocess.Popen(decode_cmd(original), stdout=subprocess.PIPE)
    b = subprocess.Popen(['ffmpeg', '-v', 'error', '-nostdin', '-f', 'hevc', '-i', packed_es, '-fps_mode',
                          'passthrough', '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-'], stdout=subprocess.PIPE)
    import math
    n, total, worst, frames = 0, 0.0, 99.0, 0
    ysz = w * h
    while True:
        fa = a.stdout.read(frame)
        fb = b.stdout.read(frame)
        if len(fa) < frame or len(fb) < frame:
            if len(fa) != len(fb):
                frames = -1
            break
        if frames % every == 0:
            # mean squared error of Y without numpy: through bytes.translate is not possible; sample rows
            se = 0
            for row in range(0, h, 4):
                ra = fa[row * w:(row + 1) * w]
                rb = fb[row * w:(row + 1) * w]
                se += sum((x - y) * (x - y) for x, y in zip(ra, rb))
            mse = se / (w * ((h + 3) // 4))
            p = 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse)
            total += p
            worst = min(worst, p)
            n += 1
        frames += 1
    a.stdout.close()
    b.stdout.close()
    a.wait()
    b.wait()
    return (total / n if n else 0.0), worst, frames, n


def video_aus_of(path):
    a = asf.Asf(open(path, 'rb').read())
    vs = [n for n, k in a.streams.items() if k == 'video'][0]
    return a, [bytes(m.data) for m in a.media_objects() if m.stream == vs]


def check(packed, original, every=1, report=None):
    """Structure (every byte outside the video frames, times, order) and picture (PSNR)."""
    pa, pv = video_aus_of(packed)
    oa, ov = video_aus_of(original)
    po, oo = pa.media_objects(), oa.media_objects()
    if len(po) != len(oo):
        raise asf.AsfError('%d media objects, the original has %d' % (len(po), len(oo)))
    vs = [n for n, k in oa.streams.items() if k == 'video'][0]
    for x, y in zip(po, oo):
        if (x.stream, x.number, x.pres_time) != (y.stream, y.number, y.pres_time):
            raise asf.AsfError('object order or time differs at stream %d object %d' % (y.stream, y.number))
        if x.stream != vs and (bytes(x.data) != bytes(y.data) or x.repl != y.repl or x.key != y.key):
            raise asf.AsfError('audio object %d differs' % y.number)
        if x.stream == vs and x.repl[4:] != y.repl[4:]:
            raise asf.AsfError('video object %d: replicated data differs' % y.number)
    if pa.raw[:pa.fp_offset] != oa.raw[:oa.fp_offset] or \
            pa.raw[pa.fp_offset + 104:pa.header_size] != oa.raw[oa.fp_offset + 104:oa.header_size]:
        raise asf.AsfError('a header object other than the file properties differs')
    if not all(au.startswith(b'\x00\x00\x00\x01\x46\x01') or au.startswith(b'\x00\x00\x01\x46\x01') for au in pv):
        raise asf.AsfError('a video frame is not an H.265 access unit with a delimiter first')
    if not is_idr(pv[0]):
        raise asf.AsfError('the first frame is not an IDR')
    w, h = oa.video_size
    with tempfile.TemporaryDirectory() as tmp:
        es = os.path.join(tmp, 'v.hevc')
        with open(es, 'wb') as f:
            for au in pv:
                f.write(au)
        mean, worst, frames, n = psnr(original, es, w, h, every)
    if frames != len(ov):
        raise asf.AsfError('decoded %d frames of %d' % (frames, len(ov)))
    r = {'frames': len(ov), 'idr': sum(is_idr(x) for x in pv), 'psnr_mean': round(mean, 2),
         'psnr_min': round(worst, 2), 'psnr_frames': n, 'audio_objects': sum(1 for m in oo if m.stream != vs)}
    if report is None:
        print(json.dumps(r))
    return r


def pack(src, dst, fraction=0.35, encoder='nvenc', min_psnr=36.0, check_every=30, cq=None):
    started = time.perf_counter()
    raw = open(src, 'rb').read()
    a = asf.Asf(raw)
    vs = [n for n, k in a.streams.items() if k == 'video']
    if len(vs) != 1 or a.video_fourcc != b'WMV3':
        raise asf.AsfError('not one WMV3 video stream')
    objs = a.media_objects()
    video = [m for m in objs if m.stream == vs[0]]
    w, h = a.video_size
    seconds = max(0.001, (a.play_duration / 1e7) - a.preroll / 1000.0)
    vbytes = sum(len(m.data) for m in video)
    src_kbps = vbytes * 8 / seconds / 1000
    kbps = max(200, int(src_kbps * fraction))
    rate = len(video) / seconds
    tmp = dst + '.part.hevc'
    frames = encode_video(src, w, h, rate, kbps, encoder, tmp, cq)
    if frames != len(video):
        os.remove(tmp)
        raise asf.AsfError('ffmpeg decoded %d frames, the file has %d video objects' % (frames, len(video)))
    es = open(tmp, 'rb').read()
    aus = split_access_units(es)
    if len(aus) != len(video):
        os.remove(tmp)
        raise asf.AsfError('%d access units for %d frames' % (len(aus), len(video)))
    out = build(a, aus)
    part = dst + '.part'
    with open(part, 'wb') as f:
        f.write(out)
    os.remove(tmp)
    r = check(part, src, every=check_every, report=True)
    if r['psnr_mean'] < min_psnr:
        os.remove(part)
        raise asf.AsfError('mean PSNR %.2f dB below %.1f' % (r['psnr_mean'], min_psnr))
    os.replace(part, dst)
    r.update({'source': os.path.basename(src), 'bytes_in': len(raw), 'bytes_out': len(out),
              'video_kbps_in': round(src_kbps), 'video_kbps_out': kbps, 'encoder': encoder,
              'fraction': fraction, 'cq': cq, 'seconds': round(time.perf_counter() - started, 1)})
    return r


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('pack')
    p.add_argument('src')
    p.add_argument('dst')
    p.add_argument('--fraction', type=float, default=0.35)
    p.add_argument('--encoder', choices=('nvenc', 'x265'), default='nvenc')
    p.add_argument('--min-psnr', type=float, default=36.0)
    p.add_argument('--cq', type=int, default=None, help='NVENC constant quality (the bitrate then only caps it)')
    c = sub.add_parser('check')
    c.add_argument('packed')
    c.add_argument('original')
    c.add_argument('--every', type=int, default=1)
    a = ap.parse_args()
    try:
        if a.cmd == 'pack':
            print(json.dumps(pack(a.src, a.dst, a.fraction, a.encoder, a.min_psnr, cq=a.cq)))
        else:
            check(a.packed, a.original, a.every)
    except asf.AsfError as e:
        sys.exit('%s: %s' % (a.src if a.cmd == 'pack' else a.packed, e))


if __name__ == '__main__':
    main()
