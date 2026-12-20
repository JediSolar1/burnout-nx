#!/usr/bin/env python3
"""burnout-nx-installer: checks release/manifest.json and every release file the page fetches against the SHA-256 the
manifest names, in what is published rather than in the working copy (renut_nx_ultimate_installer's
test/check_release.py, GPL-3.0, for this page's schema, lib/release.js).

    python test/check_release.py                 as git stores them at HEAD (what GitHub Pages serves)
    python test/check_release.py URL             as URL serves them (the live page, or serve.py's)
    python test/check_release.py --dir DIR       a release folder on disk (a local test release)

Also checks the manifest itself: the schema, ids used once, every build's game in "games", both variants with a
hash, a published NRO's path inside builds/<id>/, "latest" naming a build. An empty list (no release yet) passes.
"""
import hashlib
import json
import re
import subprocess
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def from_git(name):
    r = subprocess.run(['git', '-C', str(ROOT), 'show', f'HEAD:./release/{name}'], capture_output=True)
    return r.stdout if r.returncode == 0 else RuntimeError(f'not in HEAD ({r.stderr.decode(errors="replace").strip()})')


def from_url(base):
    def read(name):
        req = urllib.request.Request(f'{base.rstrip("/")}/release/{name}', headers={'Cache-Control': 'no-cache'})
        try:
            with urllib.request.urlopen(req) as response:
                return response.read()
        except (urllib.error.HTTPError, urllib.error.URLError) as e:
            return e
    return read


def from_dir(folder):
    def read(name):
        p = Path(folder, *name.split('/'))
        return p.read_bytes() if p.is_file() else FileNotFoundError(str(p))
    return read


def check_schema(m):
    bad = []
    if m.get('schema') != 1:
        bad.append(f'schema {m.get("schema")}, the page reads 1')
    ids = [b.get('id') for b in m.get('builds', [])]
    if len(ids) != len(set(ids)):
        bad.append('a release id is used twice')
    if m.get('builds') and m.get('latest') not in ids:
        bad.append(f'"latest" ({m.get("latest")}) names no build')
    for b in m.get('builds', []):
        if b.get('xex_sha256') not in m.get('games', {}):
            bad.append(f'{b.get("id")}: its game is not in "games"')
        for v in ('general', 'tester'):
            e = b.get('variants', {}).get(v)
            if not e or not re.fullmatch(r'[0-9a-f]{64}', e.get('nro_sha256', '')):
                bad.append(f'{b.get("id")}: no {v} NRO hash')
            elif e.get('nro') and not e['nro'].startswith((f'builds/{b["id"]}/', 'https://')):
                bad.append(f'{b.get("id")}: {v} NRO outside builds/{b["id"]}/ and not an https address')
        cache = b.get('shader_cache')
        if cache is not None:
            names = [f.get('path') for f in cache.get('files', [])]
            if sorted(names) != ['deko3d_shaders.bin', 'deko3d_shaders.bin.idx', 'pipeline_list.bin']:
                bad.append(f'{b.get("id")}: its shader cache has the files {names}')
            if cache.get('nro_sha256') != b.get('variants', {}).get('general', {}).get('nro_sha256'):
                bad.append(f'{b.get("id")}: its shader cache was made with another NRO')
            for f in cache.get('files', []):
                if (not f.get('src', '').startswith(f'builds/{b["id"]}/shader-cache/') or not isinstance(f.get('size'), int)
                        or not re.fullmatch(r'[0-9a-f]{64}', f.get('sha256', ''))):
                    bad.append(f'{b.get("id")}: shader cache file {f.get("path")} is not one the page will write')
        # 0.5.0: the mods a release offers
        for mid, mod in (b.get('mods') or {}).items():
            if not re.fullmatch(r'[a-z0-9_-]{1,32}', mid) or not mod.get('files'):
                bad.append(f'{b.get("id")}: mod "{mid}" has a bad id or no files')
                continue
            for f in mod['files']:
                path, src = f.get('path', ''), f.get('src', '')
                if (not path or path.startswith('/') or '..' in path.split('/') or re.search(r'[\\:*?"<>|]', path)
                        or not src.startswith(f'builds/{b["id"]}/mods/{mid}/')
                        or not re.fullmatch(r'[0-9a-f]{64}', f.get('sha256', '')) or not isinstance(f.get('size'), int)):
                    bad.append(f'{b.get("id")}: mod "{mid}" file {path or "?"} is not one the page will write')
                elif path.lower().startswith('config/'):
                    bad.append(f'{b.get("id")}: mod "{mid}" ships {path}: settings are the player\'s and are never replaced')
    for sha, g in m.get('games', {}).items():
        if not g.get('files') or 'default.xex' not in {k.lower() for k in g['files']}:
            bad.append(f'game {sha[:12]}: no file list with default.xex')
    return bad


def main():
    args = sys.argv[1:]
    if args[:1] == ['--dir']:
        read, where = from_dir(args[1]), args[1]
    elif args:
        read, where = from_url(args[0]), args[0]
    else:
        read, where = from_git, 'git HEAD'
    raw = read('manifest.json')
    if isinstance(raw, Exception):
        sys.exit(f'release/manifest.json: {raw}')
    manifest = json.loads(raw)
    problems = check_schema(manifest)
    for p in problems:
        print(f'BAD manifest: {p}')
    wanted, remote = [], []
    for b in manifest.get('builds', []):
        for e in b.get('variants', {}).values():
            if e.get('nro', '') and e['nro'].startswith('https://'):
                # another site's file: not fetched here (a download is the owner's decision); named in the summary
                remote.append((b.get('id'), e['nro'], e['nro_sha256']))
            elif e.get('nro'):
                wanted.append((e['nro'], e['nro_sha256'], e.get('nro_size')))
        for mod in [*(b.get('mods') or {}).values(), b.get('shader_cache') or {}]:
            for f in mod.get('files', []):
                if f.get('src'):
                    wanted.append((f['src'], f.get('sha256'), f.get('size')))
    wanted = list(dict.fromkeys(wanted))
    bad = len(problems)
    for name, sha, size in wanted:
        data = read(name)
        if isinstance(data, Exception):
            bad += 1
            print(f'BAD release/{name}: {data}')
            continue
        got = hashlib.sha256(data).hexdigest()
        ok = got == sha and (size is None or size == len(data))
        bad += not ok
        print(f'{"OK " if ok else "BAD"} release/{name}' + ('' if ok else f': {got} ({len(data)} bytes), the manifest names {sha}'))
    for rid, url, sha in dict.fromkeys(remote):
        print(f'NOT CHECKED release {rid}: its NRO is at {url} (expected SHA-256 {sha}); the page checks it at download')
    builds = len(manifest.get('builds', []))
    print(f'{where}: {builds} release(s); {len(wanted)} published file(s) checked; '
          f'{"no problems" if not bad else f"{bad} problem(s)"}')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
