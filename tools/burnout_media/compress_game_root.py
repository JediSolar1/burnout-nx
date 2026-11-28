#!/usr/bin/env python3
"""burnout-nx: a compressed copy of the game folder (game_root) for the Switch.

  python tools/burnout_media/compress_game_root.py GAME OUT [--movies hevc|keep] [--pack lz4|zxc|none]
                                                   [--jobs N] [--only REGEX] [--dry-run]

GAME is the extracted disc (read only, never changed). OUT is a new game_root: every file of GAME, either as it is,
as an H.265 movie under its own name, or as NAME.lz4b (LZ4 or ZXC blocks, sdk/include/rex/filesystem/lz4_blocks.h),
which the SDK's host device answers for NAME with NAME's size. The choices and the measurements behind them are in
docs/media-compression-burnout.md.

- Movies (ovid/*.xmv, ASF with WMV3): hevc_asf_pack.py at a bitrate ladder of 35 / 50 / 65 / 80 % of the original
  video bitrate; the first step whose PSNR against the original reaches --movie-psnr (mean) and --movie-psnr-min
  (lowest sampled frame) is kept. A movie that reaches neither, or does not get smaller, or fails, is copied as it is
  (the game's WMV3 path still plays it).
- Packing: files of the kinds in PACK_KINDS, 4 KB and up, that pack to under 95 % of their size. LZ4 HC 9 in 256 KB
  blocks by default (about 590 MB/s to decode on the console); ZXC level 7 in 512 KB blocks with --pack zxc (needs
  tools/zxcb_pack built, see its header). default.xex, .xexp and everything else stays as it is.
- Audio stays as it is: every sound is XMA (wave banks) or WMA 2 (music), already compressed, at rates the base's
  XMA-as-Opus reader does not take (32001 Hz and others).

Reruns are safe: each output is written as *.part and renamed when it is checked; a file whose manifest entry matches
the source's size and time is not redone. OUT/media_manifest.json records the settings, every file's decision, sizes
and checks, and the failures; the totals are printed at the end. A plain NAME is never left beside NAME.lz4b (the
plain file would win the lookup), and files in OUT that GAME no longer has are reported, not deleted.
Game data: never commit or share what this writes.
"""
import argparse
import concurrent.futures as cf
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import hevc_asf_pack  # noqa: E402

MANIFEST = 'media_manifest.json'
NEVER = {'default.xex'}
NEVER_EXT = {'.xex', '.xexp'}
MOVIE_EXT = {'.xmv'}
# Kinds measured to pack (docs/media-compression-burnout.md, LZ4 HC 9 on 256 KB samples): track streams and their
# graphics (tracks/*.dat, *.bgd), front-end pages (fe/*.bin), texture dictionaries (data/*.txd), language tables and
# small data. Not packed (measured 95-100 %): movies and music (ASF), wave banks (.xwb, .hwb: XMA), vehicle graphics
# (.bgv, .btv: zlib streams), .gin, .png.
PACK_KINDS = {'.dat', '.bgd', '.bin', '.txd', '.obj', '.loc', '.xbx'}
MIN_PACK = 4096
MAX_RATIO = 0.95
LADDER = (0.35, 0.50, 0.65, 0.80)

LZ4B_HEADER = struct.Struct('<8sIIQII')
LZ4B_FOOTER = struct.Struct('<Q8s')


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 22), b''):
            h.update(b)
    return h.hexdigest()


# Packing ----------------------------------------------------------------------------------------------------------

def _zxc_tool():
    for name in ('zxcb_pack.exe', 'zxcb_pack'):
        for d in (os.path.join(HERE, '..', '..', 'out'), os.path.join(HERE, '..', '..', 'out', 'tools')):
            p = os.path.join(d, name)
            if os.path.isfile(p):
                return os.path.abspath(p)
    return shutil.which('zxcb_pack')


def pack_lz4(src, dst, level=9, block=262144):
    import lz4.block
    size = os.path.getsize(src)
    count = (size + block - 1) // block
    sizes = []
    with open(src, 'rb') as f, open(dst, 'wb') as out:
        out.write(LZ4B_HEADER.pack(b'RXLZ4BLK', 1, block, size, count, 0))
        for _ in range(count):
            raw = f.read(block)
            packed = lz4.block.compress(raw, mode='high_compression', compression=level, store_size=False)
            data = packed if len(packed) < len(raw) else raw
            out.write(data)
            sizes.append(len(data))
        index = out.tell()
        out.write(struct.pack(f'<{count}I', *sizes))
        out.write(LZ4B_FOOTER.pack(index, b'RXLZ4END'))


def pack_zxc(src, dst, level=7, block_kb=512):
    tool = _zxc_tool()
    if not tool:
        raise RuntimeError('zxcb_pack not found (build tools/zxcb_pack.cpp, see its header)')
    r = subprocess.run([tool, src, dst, str(level), str(block_kb)], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError('zxcb_pack failed: ' + (r.stderr or r.stdout)[-300:])


def check_lz4b(packed, original):
    """Every block decompressed and compared with the original, and the layout's own consistency."""
    with open(packed, 'rb') as f:
        magic, version, block, size, count, zero = LZ4B_HEADER.unpack(f.read(LZ4B_HEADER.size))
        if magic != b'RXLZ4BLK' or version not in (1, 2) or zero != 0:
            raise RuntimeError('bad header')
        f.seek(-LZ4B_FOOTER.size, os.SEEK_END)
        index, end = LZ4B_FOOTER.unpack(f.read(LZ4B_FOOTER.size))
        if end != b'RXLZ4END':
            raise RuntimeError('no footer')
        f.seek(index)
        sizes = struct.unpack(f'<{count}I', f.read(4 * count))
        if LZ4B_HEADER.size + sum(sizes) != index or count != (size + block - 1) // block:
            raise RuntimeError('index does not match the blocks')
        if size != os.path.getsize(original):
            raise RuntimeError('logical size %d, original %d' % (size, os.path.getsize(original)))
        if version == 2:
            return {'blocks': count, 'version': 2, 'compared': False}  # ZXC: checked by zxcb_pack's own decode
        import lz4.block
        f.seek(LZ4B_HEADER.size)
        with open(original, 'rb') as o:
            for i, stored in enumerate(sizes):
                length = block if i + 1 < count else size - i * block
                data = f.read(stored)
                raw = data if stored == length else lz4.block.decompress(data, uncompressed_size=length)
                if raw != o.read(length):
                    raise RuntimeError('block %d differs' % i)
    return {'blocks': count, 'version': version, 'compared': True}


# Per file -----------------------------------------------------------------------------------------------------------

def decide(rel, args):
    name = os.path.basename(rel).lower()
    ext = os.path.splitext(name)[1]
    if name in NEVER or ext in NEVER_EXT or rel.lower().startswith('$systemupdate'):
        return 'copy'
    if ext in MOVIE_EXT and args.movies == 'hevc':
        return 'movie'
    if ext in PACK_KINDS and args.pack != 'none':
        return 'pack'
    return 'copy'


def copy_file(src, dst):
    part = dst + '.part'
    shutil.copyfile(src, part)
    if os.path.getsize(part) != os.path.getsize(src):
        raise RuntimeError('copy has the wrong size')
    os.replace(part, dst)


def do_file(rel, game, out, args):
    src = os.path.join(game, rel)
    size = os.path.getsize(src)
    dst = os.path.join(out, rel)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    kind = decide(rel, args)
    entry = {'path': rel.replace(os.sep, '/'), 'size': size, 'mtime': int(os.path.getmtime(src)), 'kind': kind}
    t0 = time.perf_counter()
    notes = []
    if kind == 'movie':
        tried = []
        for frac in LADDER:
            try:
                r = hevc_asf_pack.pack(src, dst + '.try', fraction=frac, encoder=args.encoder, min_psnr=0,
                                       check_every=args.check_every)
            except Exception as e:  # noqa: BLE001 - every failure falls back to the original
                tried.append({'fraction': frac, 'error': str(e)})
                break
            tried.append({k: r[k] for k in ('fraction', 'psnr_mean', 'psnr_min', 'bytes_out', 'video_kbps_out')})
            good = r['psnr_mean'] >= args.movie_psnr and r['psnr_min'] >= args.movie_psnr_min
            if good and r['bytes_out'] < size * MAX_RATIO:
                os.replace(dst + '.try', dst)
                entry.update({'result': 'hevc', 'out': entry['path'], 'out_size': r['bytes_out'], 'check': r})
                break
            os.remove(dst + '.try')
            if r['bytes_out'] >= size * MAX_RATIO:
                break
        entry['ladder'] = tried
        if entry.get('result') != 'hevc':
            notes.append('kept as WMV3 (no ladder step met the quality floor and saved 5 %)')
            copy_file(src, dst)
            entry.update({'result': 'copy', 'out': entry['path'], 'out_size': size})
    elif kind == 'pack' and size >= MIN_PACK:
        packed = dst + '.lz4b'
        part = packed + '.part'
        try:
            (pack_zxc if args.pack == 'zxc' else pack_lz4)(src, part)
            psize = os.path.getsize(part)
            if psize < size * MAX_RATIO:
                c = check_lz4b(part, src)
                os.replace(part, packed)
                entry.update({'result': args.pack, 'out': entry['path'] + '.lz4b', 'out_size': psize, 'check': c})
            else:
                os.remove(part)
                notes.append('packs to %.1f %%: copied' % (100 * psize / size))
        except Exception as e:  # noqa: BLE001
            if os.path.exists(part):
                os.remove(part)
            notes.append('pack failed: %s; copied' % e)
            entry['error'] = str(e)
        if entry.get('result') is None:
            copy_file(src, dst)
            entry.update({'result': 'copy', 'out': entry['path'], 'out_size': size})
    else:
        if kind == 'pack':
            notes.append('under 4 KB: copied')
        copy_file(src, dst)
        entry.update({'result': 'copy', 'out': entry['path'], 'out_size': size})
    # Never leave NAME beside NAME.lz4b (the plain one would win the lookup), nor an old NAME.lz4b beside a new NAME.
    plain, packed = dst, dst + '.lz4b'
    if entry['result'] in ('lz4', 'zxc') and os.path.exists(plain):
        os.remove(plain)
    if entry['result'] in ('copy', 'hevc') and os.path.exists(packed):
        os.remove(packed)
    entry['notes'] = notes
    entry['seconds'] = round(time.perf_counter() - t0, 2)
    return entry


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('game')
    ap.add_argument('out')
    ap.add_argument('--movies', choices=('hevc', 'keep'), default='hevc')
    ap.add_argument('--pack', choices=('lz4', 'zxc', 'none'), default='lz4')
    ap.add_argument('--encoder', choices=('nvenc', 'x265'), default='nvenc')
    ap.add_argument('--movie-psnr', type=float, default=37.0, help='mean PSNR floor against the original (dB)')
    ap.add_argument('--movie-psnr-min', type=float, default=30.0, help='lowest sampled frame PSNR floor (dB)')
    ap.add_argument('--check-every', type=int, default=30, help='PSNR of every Nth frame')
    ap.add_argument('--jobs', type=int, default=max(1, (os.cpu_count() or 2) // 2))
    ap.add_argument('--only', help='only paths matching this regular expression (samples)')
    ap.add_argument('--dry-run', action='store_true')
    args = ap.parse_args()
    game, out = os.path.abspath(args.game), os.path.abspath(args.out)
    if not os.path.isfile(os.path.join(game, 'default.xex')):
        sys.exit('%s has no default.xex: not the game folder' % game)
    if os.path.commonpath([game, out]) == game:
        sys.exit('OUT must not be inside GAME')
    if args.encoder == 'nvenc' and args.movies == 'hevc' and not shutil.which('ffmpeg'):
        sys.exit('ffmpeg is not on PATH: use --movies keep')
    files = []
    for dp, dn, fn in os.walk(game):
        dn.sort()
        for f in sorted(fn):
            rel = os.path.relpath(os.path.join(dp, f), game)
            if args.only and not re.search(args.only, rel.replace(os.sep, '/'), re.I):
                continue
            files.append(rel)
    os.makedirs(out, exist_ok=True)
    mpath = os.path.join(out, MANIFEST)
    old = {}
    if os.path.exists(mpath):
        old = {e['path']: e for e in json.load(open(mpath, encoding='utf-8')).get('files', [])}
    settings = {'movies': args.movies, 'pack': args.pack, 'encoder': args.encoder, 'movie_psnr': args.movie_psnr,
                'movie_psnr_min': args.movie_psnr_min, 'ladder': LADDER, 'pack_kinds': sorted(PACK_KINDS),
                'min_pack': MIN_PACK, 'max_ratio': MAX_RATIO,
                'lz4': 'LZ4 HC 9, 256 KB blocks (v1)', 'zxc': 'ZXC 7, 512 KB blocks (v2)'}
    todo, done = [], []
    for rel in files:
        key = rel.replace(os.sep, '/')
        src = os.path.join(game, rel)
        e = old.get(key)
        if (e and e.get('size') == os.path.getsize(src) and e.get('mtime') == int(os.path.getmtime(src))
                and e.get('settings_key') == json.dumps(settings, sort_keys=True)
                and os.path.exists(os.path.join(out, e['out'])) and
                os.path.getsize(os.path.join(out, e['out'])) == e['out_size']):
            done.append(e)
        else:
            todo.append(rel)
    print('%d files, %d already done, %d to do' % (len(files), len(done), len(todo)), flush=True)
    if args.dry_run:
        for rel in todo:
            print(decide(rel, args), rel)
        return
    skey = json.dumps(settings, sort_keys=True)
    failures = []
    movies = [r for r in todo if decide(r, args) == 'movie']
    rest = [r for r in todo if decide(r, args) != 'movie']

    def save():
        entries = sorted(done, key=lambda e: e['path'])
        json.dump({'settings': settings, 'files': entries, 'failures': failures}, open(mpath + '.part', 'w',
                  encoding='utf-8'), indent=1)
        os.replace(mpath + '.part', mpath)

    def finish(rel, fut):
        try:
            e = fut.result()
            e['settings_key'] = skey
            done.append(e)
            print('%-8s %-40s %10d -> %10d %s' % (e['result'], e['path'], e['size'], e['out_size'],
                                                  '; '.join(e['notes'])), flush=True)
        except Exception as ex:  # noqa: BLE001
            failures.append({'path': rel.replace(os.sep, '/'), 'error': repr(ex)})
            print('FAILED   %s: %r' % (rel, ex), flush=True)
        save()

    # Movies one at a time (one NVENC session, two ffmpeg decodes); the rest in a process pool beside them.
    with cf.ProcessPoolExecutor(max_workers=args.jobs) as pool, cf.ThreadPoolExecutor(max_workers=1) as mov:
        futs = {pool.submit(do_file, rel, game, out, args): rel for rel in rest}
        futs.update({mov.submit(do_file, rel, game, out, args): rel for rel in movies})
        for fut in cf.as_completed(futs):
            finish(futs[fut], fut)

    names = {e['out'] for e in done}
    extra = []
    for dp, dn, fn in os.walk(out):
        for f in fn:
            rel = os.path.relpath(os.path.join(dp, f), out).replace(os.sep, '/')
            if rel != MANIFEST and rel not in names and not rel.endswith('.part'):
                extra.append(rel)
    if extra:
        print('In OUT but not made by this run (not deleted): %s' % ', '.join(extra[:20]))
    totals = {}
    for e in done:
        t = totals.setdefault(e['result'], [0, 0, 0])
        t[0] += 1
        t[1] += e['size']
        t[2] += e['out_size']
    print('\nresult        files      original MB    output MB   saved MB')
    for k, (n, a, b) in sorted(totals.items()):
        print('%-10s %8d %16.1f %12.1f %10.1f' % (k, n, a / 1048576, b / 1048576, (a - b) / 1048576))
    a = sum(t[1] for t in totals.values())
    b = sum(t[2] for t in totals.values())
    print('%-10s %8d %16.1f %12.1f %10.1f (%.1f %%)' % ('total', len(done), a / 1048576, b / 1048576,
                                                       (a - b) / 1048576, 100 * (a - b) / max(a, 1)))
    if failures:
        print('%d FAILURES (see %s)' % (len(failures), mpath))
        sys.exit(1)


if __name__ == '__main__':
    main()
