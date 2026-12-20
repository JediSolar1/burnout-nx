#!/usr/bin/env python3
"""burnout-nx installer: makes the site's release list name the port's latest GitHub release (the Pages workflow runs
this at every deploy, so the page always offers the latest release's NRO).

  python tools/latest_release.py --release-json latest.json --nro burnout-nx.nro --release-dir _site/release
      [--mod jukebox=<folder with mod.ini and the built jukebox.bnx>] [--shader-cache shader-cache.zip] [--commit <sha>]

--release-json: the release as GitHub's API gives it (gh api repos/<owner>/<repo>/releases/latest): GitHub's "Latest",
    never a draft or a prerelease, the same release the in-game updater offers. Its tag is the release id.
--nro: that release's burnout-nx.nro, already downloaded. It must be an NRO, and when GitHub records a SHA-256 digest
    for the asset, the file must have it.
--release-dir: the site's release folder (its manifest.json is changed in place). The NRO is copied to
    builds/<tag>/general/burnout-nx.nro there, so the page downloads it from its own site: a browser cannot read a
    file from a private repository's release, or from github.com's downloads at all (no CORS permission).
--mod: as tools/make_release.py --mod: a mod the page offers with this release, copied with every file's SHA-256.

--shader-cache: the release's shader-cache.zip (tools/make_shader_cache.py of the port): deko3d_shaders.bin, its index and
    pipeline_list.bin, and shader_cache.json, which names the NRO it was made with. Taken only when that is this NRO and
    the zip has the digest GitHub records; otherwise the page offers none, and the deploy goes on.

The rest of the build entry (the game the port is made from, its file list and the NRO's capabilities) is taken from
the newest build already in the manifest: the port supports one edition of the game, and a release that changes that
needs its manifest change on main (tools/make_release.py). A build already listed under the tag keeps its entry, but
its NRO must be this exact file.
"""
import argparse
import datetime
import json
import os
import re
import shutil
import sys
import zipfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HERE, 'tools'))
from make_release import NRO_NAME, SCHEMA, check_nro, collect_mod, sha256_file  # noqa: E402


CACHE_NAME = 'shader-cache.zip'
CACHE_FILES = ('deko3d_shaders.bin', 'deko3d_shaders.bin.idx', 'pipeline_list.bin')


def collect_shader_cache(path, rel, nro_sha, release_dir, tag):
    """The manifest's "shader_cache" entry, its files copied to builds/<tag>/shader-cache/; or (None, why)."""
    asset = next((x for x in rel.get('assets', []) if x.get('name') == CACHE_NAME), None)
    if not asset:
        return None, f'{tag} has no asset named {CACHE_NAME}'
    digest = (asset.get('digest') or '').lower()
    if digest != 'sha256:' + sha256_file(path):
        return None, f'{path} is not the file GitHub records ({digest or "no digest"})'
    try:
        with zipfile.ZipFile(path) as z:
            info = json.loads(z.read('shader_cache.json'))
            data = {n: z.read(n) for n in CACHE_FILES}
    except (zipfile.BadZipFile, KeyError, ValueError) as e:
        return None, f'{path}: {e}'
    if info.get('nro_sha256') != nro_sha:
        return None, f'it was made with another NRO ({str(info.get("nro_sha256"))[:16]})'
    if data['deko3d_shaders.bin'][:4] != b'BDKC' or data['pipeline_list.bin'][:4] != b'RNPL':
        return None, 'its files are not a shader cache and a pipeline list'
    files = []
    for name, content in data.items():
        src = f'builds/{tag}/shader-cache/{name}'
        dst = os.path.join(release_dir, *src.split('/'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst, 'wb') as f:
            f.write(content)
        files.append({'path': name, 'src': src, 'size': len(content), 'sha256': sha256_file(dst)})
    return {'name': 'Precompiled shader cache', 'variants': int(info.get('variants', 0)), 'nro_sha256': nro_sha, 'files': files}, ''


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--release-json', required=True)
    ap.add_argument('--nro', required=True)
    ap.add_argument('--release-dir', required=True)
    ap.add_argument('--mod', action='append', default=[], metavar='ID=FOLDER')
    ap.add_argument('--shader-cache', default='')
    ap.add_argument('--commit', default='')
    a = ap.parse_args()

    rel = json.load(open(a.release_json, encoding='utf-8'))
    if rel.get('draft') or rel.get('prerelease'):
        sys.exit(f'{rel.get("tag_name")} is a draft or a prerelease, not a release the page offers')
    tag = rel.get('tag_name', '')
    if not re.fullmatch(r'[0-9A-Za-z._-]{1,64}', tag):
        sys.exit(f'the release tag "{tag}" is not a simple id (letters, digits, . _ -)')
    m = re.fullmatch(r'(?:release-|v)?(\d+(?:\.\d+){0,3})', tag)
    version = m.group(1) if m else tag

    check_nro(a.nro)
    sha, size = sha256_file(a.nro), os.path.getsize(a.nro)
    asset = next((x for x in rel.get('assets', []) if x.get('name') == NRO_NAME), None)
    if not asset:
        sys.exit(f'{tag} has no asset named exactly {NRO_NAME}')
    digest = (asset.get('digest') or '').lower()
    if digest.startswith('sha256:') and digest[7:] != sha:
        sys.exit(f'{a.nro} has SHA-256 {sha}, GitHub records {digest[7:]} for {tag}/{NRO_NAME}')
    if asset.get('size') not in (None, size):
        sys.exit(f'{a.nro} is {size} bytes, GitHub records {asset["size"]} for {tag}/{NRO_NAME}')

    path = os.path.join(a.release_dir, 'manifest.json')
    manifest = json.load(open(path, encoding='utf-8'))
    if manifest.get('schema') != SCHEMA or not manifest.get('builds'):
        sys.exit(f'{path}: schema {manifest.get("schema")} or no build to take the game from')
    build = next((b for b in manifest['builds'] if b['id'] == tag), None)
    if build:
        for v in ('general', 'tester'):
            if build['variants'][v]['nro_sha256'] != sha:
                sys.exit(f'{path} lists {tag} with another {v} NRO ({build["variants"][v]["nro_sha256"][:16]}): '
                         'a release id is used once; publish the new NRO as a new release')
    else:
        base = manifest['builds'][-1]
        build = {'id': tag, 'version': version, 'commit': a.commit, 'source': base.get('source', ''),
                 'built': rel.get('published_at', ''), 'xex_sha256': base['xex_sha256'],
                 'capabilities': dict(base.get('capabilities', {})), 'variants': {}}
        manifest['builds'].append(build)
    build['notes'] = build.get('notes') or f'{rel.get("name") or tag}: the latest GitHub release.'
    if a.commit:
        build['commit'] = a.commit

    nro_rel = f'builds/{tag}/general/{NRO_NAME}'
    dst = os.path.join(a.release_dir, *nro_rel.split('/'))
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copyfile(a.nro, dst)
    if sha256_file(dst) != sha:
        sys.exit(f'{dst}: the copy is not the NRO')
    for v in ('general', 'tester'):
        old = build['variants'].get(v, {})
        build['variants'][v] = {'nro_sha256': sha, 'nro_size': size, 'build_kind': old.get('build_kind', 'release'),
                                'nro': nro_rel}

    mods = dict(collect_mod(spec, a.release_dir, tag) for spec in a.mod)
    if mods:
        build['mods'] = mods
    build.pop('shader_cache', None)
    why = 'none given'
    if a.shader_cache and os.path.isfile(a.shader_cache):
        cache, why = collect_shader_cache(a.shader_cache, rel, sha, a.release_dir, tag)
        if cache:
            build['shader_cache'] = cache
    manifest['latest'] = tag
    manifest['generated'] = datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(manifest, f, indent=1)
        f.write('\n')
    print(f'latest: {tag} (version {version}), {NRO_NAME} {sha} {size:,} bytes at release/{nro_rel}')
    if build.get('shader_cache'):
        print(f'  shader cache: {build["shader_cache"]["variants"]} variants')
    else:
        print(f'  no shader cache on the page: {why}')
    for mid, mod in mods.items():
        print(f'  mod {mid}: {mod["name"]} {mod["version"]}, {len(mod["files"])} files')


if __name__ == '__main__':
    main()
