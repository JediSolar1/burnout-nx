#!/usr/bin/env python3
"""burnout-nx-installer: checks a package zip the page (or test/full_node.mjs) made, against the game it was made from
and the release list, independently of the page's own code (Python's zipfile and lz4 modules, the port's rules
restated here):

  python test/check_zip.py <package.zip> <game folder> --release <release dir> [--variant general|tester]

- the layout: everything under switch/burnout-nx/; burnout-nx.nro is the release's NRO for the variant (SHA-256);
  renut.toml has the variant's settings (banjo_show_fps, log_file_writer as tools/make_release.ps1 writes them);
  Tester has logs/rex/stacks_profile.flag; INSTALLER_INFO.txt is there;
- every game file once: as itself (byte for byte, by SHA-256) or as NAME.lz4b (the port's format version 1: header,
  index, footer; every block decoded and compared), never both; only the kinds the port's compress_game_root.py packs,
  never default.xex; nothing else in game_root;
- every zip entry's CRC (zipfile.testzip).
Prints what it checked; exits 1 on the first kind of failure it finds (all failures listed).
"""
import argparse
import hashlib
import json
import os
import struct
import sys
import zipfile

ROOT = 'switch/burnout-nx/'
PACK_KINDS = {'.dat', '.bgd', '.bin', '.txd', '.obj', '.loc', '.xbx'}
HEADER = struct.Struct('<8sIIQII')
FOOTER = struct.Struct('<Q8s')


def sha256_stream(f):
    h = hashlib.sha256()
    for b in iter(lambda: f.read(1 << 22), b''):
        h.update(b)
    return h.hexdigest()


def check_lz4b(data, original_path):
    import lz4.block
    magic, version, block, size, count, zero = HEADER.unpack_from(data, 0)
    if magic != b'RXLZ4BLK' or version != 1 or zero != 0 or block != 262144:
        return 'bad header (want RXLZ4BLK version 1, 256 KB blocks)'
    index, end = FOOTER.unpack_from(data, len(data) - FOOTER.size)
    if end != b'RXLZ4END':
        return 'no footer'
    sizes = struct.unpack_from(f'<{count}I', data, index)
    if HEADER.size + sum(sizes) != index or count != (size + block - 1) // block:
        return 'index does not match the blocks'
    if size != os.path.getsize(original_path):
        return 'logical size %d, original %d' % (size, os.path.getsize(original_path))
    at = HEADER.size
    with open(original_path, 'rb') as o:
        for i, stored in enumerate(sizes):
            length = block if i + 1 < count else size - i * block
            raw = data[at:at + stored]
            if stored != length:
                raw = lz4.block.decompress(raw, uncompressed_size=length)
            if raw != o.read(length):
                return 'block %d differs' % i
            at += stored
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('zip')
    ap.add_argument('game')
    ap.add_argument('--release', required=True)
    ap.add_argument('--build')
    ap.add_argument('--variant', default='general', choices=('general', 'tester'))
    ap.add_argument('--mods', default='', help='0.5.0: the mods chosen, comma separated (none: no mods/ in the package)')
    ap.add_argument('--shaders', action='store_true', help='0.1.1: the shader cache was chosen (not given: none may be there)')
    a = ap.parse_args()
    manifest = json.load(open(os.path.join(a.release, 'manifest.json'), encoding='utf-8'))
    build = next(b for b in manifest['builds'] if b['id'] == (a.build or manifest['latest']))
    want = build['variants'][a.variant]
    problems = []
    z = zipfile.ZipFile(a.zip)
    names = {i.filename: i for i in z.infolist()}
    outside = [n for n in names if not n.startswith(ROOT)]
    if outside:
        problems.append('entries outside %s: %s' % (ROOT, outside[:5]))

    nro = names.get(ROOT + 'burnout-nx.nro')
    if not nro:
        problems.append('no burnout-nx.nro')
    else:
        with z.open(nro) as f:
            got = sha256_stream(f)
        if got != want['nro_sha256']:
            problems.append('burnout-nx.nro is not the release\'s %s NRO' % a.variant)
    toml = z.read(ROOT + 'renut.toml').decode('utf-8') if ROOT + 'renut.toml' in names else ''
    on = 'true' if a.variant == 'tester' else 'false'
    for line in ('frame_cap = "Off"', 'language = "System"', 'banjo_renut_render_height_handheld = 720',
                 'banjo_renut_render_height_docked = 720', 'banjo_show_fps = %s' % on, 'log_file_writer = %s' % on):
        if line not in toml.splitlines():
            problems.append('renut.toml has no line %r' % line)
    if '\r' in toml:
        problems.append('renut.toml has CR line ends')
    flag = ROOT + 'logs/rex/stacks_profile.flag'
    if a.variant == 'tester' and (flag not in names or z.read(flag) != b'1'):
        problems.append('Tester without logs/rex/stacks_profile.flag ("1")')
    if a.variant == 'general' and flag in names:
        problems.append('General Release with the profiler flag')
    if ROOT + 'INSTALLER_INFO.txt' not in names:
        problems.append('no INSTALLER_INFO.txt')

    # 0.5.0: the mods chosen, every file as the release names it; nothing else under mods/.
    chosen = [m for m in a.mods.split(',') if m]
    mod_names = set()
    for mod in chosen:
        info = (build.get('mods') or {}).get(mod)
        if not info:
            problems.append('the release has no mod %r' % mod)
            continue
        for f in info['files']:
            name = ROOT + 'mods/%s/%s' % (mod, f['path'])
            mod_names.add(name)
            if name not in names:
                problems.append('%s missing' % name)
            elif hashlib.sha256(z.read(name)).hexdigest() != f['sha256']:
                problems.append('%s is not the release\'s file' % name)
    stray = [n for n in names if n.startswith(ROOT + 'mods/') and n not in mod_names]
    if stray:
        problems.append('under mods/ but not a chosen mod\'s file: %s' % stray[:5])

    # 0.1.1: the shader cache, when chosen: each file as the release names it; none of them otherwise.
    for name in ('deko3d_shaders.bin', 'deko3d_shaders.bin.idx', 'pipeline_list.bin'):
        want_f = next((f for f in (build.get('shader_cache') or {}).get('files', []) if f['path'] == name), None)
        if a.shaders and (not want_f or ROOT + name not in names or hashlib.sha256(z.read(ROOT + name)).hexdigest() != want_f['sha256']):
            problems.append('%s is missing or not the release\'s file' % name)
        elif not a.shaders and ROOT + name in names:
            problems.append('%s is there but the shader cache was not chosen' % name)

    game_files = {}
    for dp, _, fn in os.walk(a.game):
        for n in fn:
            full = os.path.join(dp, n)
            game_files[os.path.relpath(full, a.game).replace(os.sep, '/')] = full
    packed = plain = 0
    seen = set()
    for rel, full in sorted(game_files.items()):
        p, s = names.get(ROOT + 'game_root/' + rel), names.get(ROOT + 'game_root/' + rel + '.lz4b')
        seen.update(x.filename for x in (p, s) if x)
        if p and s:
            problems.append('%s both plain and packed' % rel)
        elif p:
            with z.open(p) as f, open(full, 'rb') as o:
                if sha256_stream(f) != sha256_stream(o):
                    problems.append('%s differs from the game\'s' % rel)
            plain += 1
        elif s:
            ext = os.path.splitext(rel)[1].lower()
            if ext not in PACK_KINDS or rel.lower() == 'default.xex' or rel.lower().startswith('$systemupdate'):
                problems.append('%s is packed but the port never packs that kind' % rel)
            why = check_lz4b(z.read(s), full)
            if why:
                problems.append('%s.lz4b: %s' % (rel, why))
            packed += 1
        else:
            problems.append('%s missing' % rel)
    extra = [n for n in names if n.startswith(ROOT + 'game_root/') and n not in seen]
    if extra:
        problems.append('in game_root but not the game\'s: %s' % extra[:5])
    bad = z.testzip()
    if bad:
        problems.append('CRC fails for %s' % bad)
    print('%s: %d entries; game files %d as they are, %d packed; NRO %s; %s' % (
        a.zip, len(names), plain, packed, want['nro_sha256'][:12], a.variant))
    if problems:
        print('%d PROBLEMS' % len(problems))
        for p in problems[:40]:
            print('  ' + p)
        sys.exit(1)
    print('OK: layout, NRO, settings, %d mod file(s), every game file and every CRC' % len(mod_names))


if __name__ == '__main__':
    main()
