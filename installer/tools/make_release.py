#!/usr/bin/env python3
"""burnout-nx-installer: adds one port release to release/manifest.json, the list the page reads (lib/release.js has
the schema). From renut_nx_ultimate_installer's tools/make_release.py (GPL-3.0), for this port: no shader files (the
port's NROs carry their shaders), two variants per release, and the NROs published or not.

  python tools/make_release.py --version 0.1.0 --general-nro <NRO> [--tester-nro <NRO>] --game <extracted disc>
      [--commit <sha>] [--publish | --nro-url <https address>] [--mod <id>=<folder>] [--notes "..."]
      [--release-dir release] [--no-lz4b] [--hevc-movies]

--general-nro / --tester-nro: the two programs. The port's two kinds of one release are usually the same NRO
    with other settings (docs/releases.md), so --tester-nro defaults to --general-nro. Each is checked to be an NRO.
--game: the extracted disc the port was made from: default.xex's SHA-256 names the build, and every file with its
    size is the list the page checks a player's copy against (tools/game_files.py). Only names and sizes are
    written, never game data.
--publish: copy the NROs to release/builds/<id>/<variant>/burnout-nx.nro so the page downloads them ("precompiled").
    Without it the manifest names each NRO by its SHA-256 only, and the player gives the NRO (the page checks it).
    An NRO holds the recompiled game code: publish only with the owner's decision recorded in docs/releases.md.
--nro-url: the NRO is downloaded from this https address (the port's GitHub release file) instead of this site. The
    manifest still names the NRO given here by its SHA-256, so the file at the address must be that exact file: the
    page refuses any other. A browser cannot always read a file from another site; the page then gives the player
    the link and takes the downloaded file from them.
--mod: a mod the page offers with this release (repeatable): its folder as it goes on the SD card
    (switch/burnout-nx/mods/<id>/), with mod.ini and, for a plugin, its built module. Copied to
    release/builds/<id>/mods/<mod>/ with every file's size and SHA-256 in the manifest. A config/ folder and
    the player's songs are never taken (they are the player's). A mod's module is a build output: like the NROs it
    is published only with the owner's decision.
--commit: the port commit the NROs were built from (shown on the page and in INSTALLER_INFO.txt).

A release id is used once: this refuses an id the manifest already has (the port's numbering rule; fix a mistake
with the next number). Then run python test/check_release.py.
"""
import argparse
import datetime
import hashlib
import json
import os
import shutil
import struct
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HERE, 'tools'))
from game_files import game_files  # noqa: E402

SCHEMA = 1
NRO_NAME = 'burnout-nx.nro'
TITLE_ID = '454107DC'


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 22), b''):
            h.update(b)
    return h.hexdigest()


def check_nro(path):
    with open(path, 'rb') as f:
        head = f.read(0x20)
    if len(head) < 0x20 or head[0x10:0x14] != b'NRO0':
        sys.exit(f'{path} is not an NRO')


def xex_info(path):
    data = open(path, 'rb').read(0x4000)
    if data[:4] != b'XEX2':
        sys.exit(f'{path} is not an Xbox 360 executable')
    count = struct.unpack_from('>I', data, 20)[0]
    for i in range(count):
        key, value = struct.unpack_from('>II', data, 24 + i * 8)
        if key == 0x00040006:
            version, _, title = struct.unpack_from('>III', data, value + 4)
            return '%08X' % title, '%d.%d.%d.%d' % (version >> 28, (version >> 24) & 15, (version >> 8) & 0xffff,
                                                     version & 0xff)
    return None, None


def collect_mod(spec, release_dir, rid):
    """--mod <id>=<folder>: copies the mod's files to release_dir/builds/<rid>/mods/<id>/ and returns (id, entry), the
    entry as the manifest's "mods" holds it. Also used by tools/latest_release.py."""
    mid, _, folder = spec.partition('=')
    if not mid or not folder or not all(c.islower() or c.isdigit() or c in '_-' for c in mid):
        sys.exit(f'--mod {spec}: give <id>=<folder> (id: lower case letters, digits, _ and -)')
    ini_path = os.path.join(folder, 'mod.ini')
    if not os.path.isfile(ini_path):
        sys.exit(f'{folder} has no mod.ini')
    ini = {}
    for line in open(ini_path, encoding='utf-8-sig'):
        line = line.strip()
        if line and line[0] not in '#;[' and '=' in line:
            k, _, v = line.partition('=')
            ini[k.strip().lower()] = v.strip()
    if ini.get('id', mid).lower() != mid:
        sys.exit(f'{ini_path} says id = {ini.get("id")}, not {mid}')
    if ini.get('kind', '').lower() == 'plugin':
        module = ini.get('module_switch', '')
        if not module or not os.path.isfile(os.path.join(folder, module)):
            sys.exit(f'{folder}: the plugin\'s Switch module ({module or "module_switch"}) is not there: build it first '
                     '(plugins/build_plugin.py)')
    entries = []
    for root, dirs, names in os.walk(folder):
        rel_dir = os.path.relpath(root, folder).replace(os.sep, '/')
        if rel_dir == '.':
            # the player's own: settings and songs (only the songs folder's note is taken); PC-only modules
            dirs[:] = sorted(d for d in dirs if d.lower() not in ('config', '__pycache__'))
        else:
            dirs.sort()
        for name in sorted(names):
            rel = name if rel_dir == '.' else f'{rel_dir}/{name}'
            low = rel.lower()
            if low.endswith(('.dll', '.lib', '.pdb', '.map', '.elf')):
                continue
            if low.startswith('custom_tracks/') and low != 'custom_tracks/put_your_songs_here.txt':
                continue
            src = os.path.join(root, name)
            dst_rel = f'builds/{rid}/mods/{mid}/{rel}'
            dst = os.path.join(release_dir, *dst_rel.split('/'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(src, dst)
            entries.append({'path': rel, 'src': dst_rel, 'size': os.path.getsize(dst), 'sha256': sha256_file(dst)})
    return mid, {'name': ini.get('name', mid), 'version': ini.get('version', ''),
                 'summary': ini.get('description', ''), 'default': ini.get('default', '').lower() == 'on',
                 'files': entries}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--version', required=True)
    ap.add_argument('--id', help='default: the version')
    ap.add_argument('--general-nro', required=True)
    ap.add_argument('--tester-nro')
    ap.add_argument('--general-kind', default='everyday', help='the build the General NRO is (everyday, pgo-use...)')
    ap.add_argument('--tester-kind', help='default: the same as --general-kind when the NRO is the same file')
    ap.add_argument('--game', required=True)
    ap.add_argument('--edition', help='default: from default.xex')
    ap.add_argument('--commit', default='')
    ap.add_argument('--source', default='JediSolar1/burnout-nx')
    ap.add_argument('--notes', default='')
    ap.add_argument('--publish', action='store_true')
    ap.add_argument('--nro-url', help='the https address the General NRO is downloaded from (both variants when they are one file)')
    ap.add_argument('--mod', action='append', default=[], metavar='ID=FOLDER')
    ap.add_argument('--no-lz4b', action='store_true', help='the NRO cannot read NAME.lz4b (older than the base sync)')
    ap.add_argument('--hevc-movies', action='store_true', help='the NRO plays H.265 movies (nxvideo linked)')
    ap.add_argument('--release-dir', default=os.path.join(HERE, 'release'))
    ap.add_argument('--not-latest', action='store_true')
    a = ap.parse_args()

    rid = a.id or a.version
    if a.nro_url and a.publish:
        sys.exit('--publish and --nro-url are two places for the same NRO: give one')
    if a.nro_url and not a.nro_url.startswith('https://'):
        sys.exit('--nro-url must be an https:// address')
    if not all(c.isalnum() or c in '._-' for c in rid):
        sys.exit('use a simple release id (letters, digits, . _ -)')
    xex = os.path.join(a.game, 'default.xex')
    if not os.path.isfile(xex):
        sys.exit(f'no default.xex in {a.game}: give the extracted disc')
    title, xver = xex_info(xex)
    if title != TITLE_ID:
        sys.exit(f'{xex} is title {title}, not Burnout Revenge ({TITLE_ID})')
    xsha = sha256_file(xex)

    os.makedirs(a.release_dir, exist_ok=True)
    path = os.path.join(a.release_dir, 'manifest.json')
    manifest = {'schema': SCHEMA, 'package': 'burnout-nx', 'generated': '', 'latest': '', 'games': {}, 'builds': []}
    if os.path.exists(path):
        manifest = json.load(open(path, encoding='utf-8'))
        if manifest.get('schema') != SCHEMA:
            sys.exit(f'{path} is schema {manifest.get("schema")}, this tool writes {SCHEMA}')
    if any(b['id'] == rid for b in manifest['builds']):
        sys.exit(f'release {rid} is already in the manifest: a release id is used once (pick the next number)')

    files = game_files(a.game)
    manifest['games'][xsha] = {
        'edition': a.edition or f'Xbox 360 disc (title {title}, executable {xver})',
        'files': files,
    }
    nros = {'general': (a.general_nro, a.general_kind),
            'tester': (a.tester_nro or a.general_nro, a.tester_kind or a.general_kind)}
    variants = {}
    for variant, (nro, kind) in nros.items():
        check_nro(nro)
        entry = {'nro_sha256': sha256_file(nro), 'nro_size': os.path.getsize(nro), 'build_kind': kind, 'nro': None}
        same = next((v for v in variants.values() if v['nro_sha256'] == entry['nro_sha256']), None)
        if a.nro_url:
            if variant != 'general' and not same:
                sys.exit('--nro-url names one file: the Tester NRO must be the same file as the General NRO')
            entry['nro'] = a.nro_url
        elif a.publish and same:
            entry['nro'] = same['nro']  # one file for both variants when they are the same NRO
        elif a.publish:
            rel = f'builds/{rid}/{variant}/{NRO_NAME}'
            dst = os.path.join(a.release_dir, *rel.split('/'))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            shutil.copyfile(nro, dst)
            if sha256_file(dst) != entry['nro_sha256']:
                sys.exit(f'{dst}: the copy is not the NRO')
            entry['nro'] = rel
        variants[variant] = entry
    mods = dict(collect_mod(spec, a.release_dir, rid) for spec in a.mod)
    now = datetime.datetime.now(datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%SZ')
    build = {
        'id': rid, 'version': a.version, 'commit': a.commit, 'source': a.source, 'built': now, 'notes': a.notes,
        'xex_sha256': xsha,
        'capabilities': {'lz4b': not a.no_lz4b, 'hevc_movies': a.hevc_movies},
        'variants': variants,
    }
    if mods:
        build['mods'] = mods
    manifest['builds'].append(build)
    manifest['generated'] = now
    if not a.not_latest:
        manifest['latest'] = rid
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(manifest, f, indent=1)
        f.write('\n')
    print(f'release {rid}: {len(files)} game files ({sum(files.values()):,} bytes), default.xex {xsha[:16]}')
    for variant, e in variants.items():
        print(f'  {variant:8} {e["nro_sha256"][:16]} {e["nro_size"]:>11,} bytes ' +
              (f'published at {e["nro"]}' if e['nro'] else 'not published (the player gives it)'))
    for mid, m in mods.items():
        print(f'  mod {mid}: {m["name"]} {m["version"]}, {len(m["files"])} files, '
              f'{sum(f["size"] for f in m["files"]):,} bytes')


if __name__ == '__main__':
    main()
