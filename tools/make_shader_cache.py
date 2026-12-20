#!/usr/bin/env python3
"""The release file shader-cache.zip: a console's own DKSH cache, for the web installer (installer/README.md).

  python tools/make_shader_cache.py --nro burnout-nx.nro --cache deko3d_shaders.bin --list pipeline_list.bin --log deko3d.log --out shader-cache.zip

--cache and --list: both fetched from the console after sessions with exactly that NRO, started on an empty cache, so every
record is one that NRO asked for and the console's own uam compiled. Nothing is compiled here: the PC's compiles are not the
console's bytes (docs/shader-variant-predictor-burnout.md). A variant the list's pipelines need and the cache lacks is
named and stops the tool. --log (more than once): the deko3d.log of those sessions, with banjo_deko3d_log_misses = true. The
predictor leaves out the vertex layout constants the program adds (LAYOUT_IDS), so such a variant counts as there when the
log names it with them and the cache has that text's key.

The zip: deko3d_shaders.bin, its index (tools/deko3d_cache_index.py), pipeline_list.bin and shader_cache.json (the NRO's
SHA-256: the installer offers the cache with that program only). It is made from the game's shaders: never commit it. It goes
on the release by the owner's decision (docs/publication-audit.md).
"""
import argparse
import collections
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import deko3d_variant_cache as dvc  # noqa: E402


def sha256(path):
    return hashlib.sha256(open(path, 'rb').read()).hexdigest()


LAYOUT_IDS = range(1430, 1480)  # vertex elements out of raw inputs, from the vertex layout (deko3d_glsl_opt.py pass_rawvin)


def cache_keys(data):
    keys, at = set(), 24
    while at + 12 <= len(data):
        key, size = struct.unpack_from('<QI', data, at)
        if at + 12 + size > len(data) or data[at + 12:at + 16] != b'DKSH':
            sys.exit(f'the cache has a broken record at {at}')
        keys.add(key)
        at += 12 + size
    return keys


def logged_variants(logs):
    """{generic text's hash: [{id: value}]} of every run-time variant the logs name."""
    found = collections.defaultdict(list)
    for path in logs:
        text = open(path, encoding='utf-8', errors='replace').read()
        for m in re.finditer(r'run-time variant \(stage \d+, \d+ bytes, base \d+ bytes ([0-9a-f]+)\): ?([^\r\n]*)', text):
            spec = {int(i): int(v.rstrip('u')) for i, v in (x.split() for x in m[2].split(';') if x.strip())}
            if spec not in found[int(m[1], 16)]:
                found[int(m[1], 16)].append(spec)
    return found


def missing(variants, keys, logged, glsl):
    out = []
    for line in variants:
        name, _, text = line.strip().partition(' ')
        spec = {int(i): int(v) for i, v in (x.split('=') for x in text.split(',') if x)}
        with open(os.path.join(glsl, name + '.glsl'), 'rb') as f:
            src = f.read().decode()

        def there(s):
            return dvc.fnv1a64(dvc.variant_text(src, dvc.variant_defines(dvc.spec_defaults(src), s)).encode()) in keys

        if not there(spec) and not any({i: v for i, v in s.items() if i not in LAYOUT_IDS} == spec and there(s)
                                       for s in logged.get(dvc.fnv1a64(src.encode()), ())):
            out.append(line.strip())
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--nro', required=True)
    ap.add_argument('--cache', required=True)
    ap.add_argument('--list', required=True)
    ap.add_argument('--log', action='append', default=[])
    ap.add_argument('--glsl', default=os.path.join(ROOT, 'out', 'deko3d_shaders', 'glsl_opt'))
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    if open(a.nro, 'rb').read(0x14)[0x10:] != b'NRO0':
        sys.exit(f'{a.nro} is not an NRO')
    raw = open(a.cache, 'rb').read()
    if raw[:4] != b'BDKC' or raw[8:24] != dvc.TAG:
        sys.exit(f'{a.cache}: not a cache of this compiler ({raw[8:24]!r}, this source writes {dvc.TAG!r})')
    with tempfile.TemporaryDirectory() as tmp:
        cache = os.path.join(tmp, 'deko3d_shaders.bin')
        shutil.copyfile(a.cache, cache)
        r = subprocess.run([sys.executable, os.path.join(HERE, 'deko3d_variant_cache.py'), '--list', a.list, '--merge', cache,
                            '--shipped-only', '--glsl', a.glsl, '--out', os.path.join(tmp, 'unused.bin'), '--dry-run',
                            '--export-variants', os.path.join(tmp, 'variants.txt')],
                           capture_output=True, text=True)
        m = re.search(r'(\d+) pipelines, (\d+) stage variants, (\d+) stages without GLSL; (\d+) of the (\d+) in the merged', r.stdout)
        if r.returncode or not m:
            sys.exit(r.stdout + r.stderr)
        pipelines, needed, unknown, there, records = map(int, m.groups())
        with open(os.path.join(tmp, 'variants.txt'), encoding='utf-8') as f:
            lacks = missing(f, cache_keys(raw), logged_variants(a.log), a.glsl)
        print(f'{pipelines} pipelines need {needed} variants; {needed - len(lacks)} of them are among the {records} in the cache '
              f'({there} as predicted, the rest with their vertex layout)')
        if lacks or unknown:
            sys.exit(f'{len(lacks)} variants missing, {unknown} stages without GLSL: let the console compile them first\n'
                     + '\n'.join(lacks[:20]))
        r = subprocess.run([sys.executable, os.path.join(HERE, 'deko3d_cache_index.py'), cache], capture_output=True, text=True)
        if r.returncode or not os.path.isfile(cache + '.idx'):
            sys.exit(r.stdout + r.stderr)
        info = {'schema': 1, 'nro_sha256': sha256(a.nro), 'compiler': dvc.TAG.rstrip(b'\0').decode(), 'variants': records,
                'pipelines': pipelines}
        with zipfile.ZipFile(a.out, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for name, path in (('deko3d_shaders.bin', cache), ('deko3d_shaders.bin.idx', cache + '.idx'), ('pipeline_list.bin', a.list)):
                z.write(path, name)
            z.writestr('shader_cache.json', json.dumps(info, indent=1) + '\n')
    print(f'{a.out}: {os.path.getsize(a.out):,} bytes, {records} variants, for the NRO {info["nro_sha256"][:16]}, SHA-256 {sha256(a.out)}')


if __name__ == '__main__':
    main()
