#!/usr/bin/env python3
"""burnout-nx-installer: the folder GitHub Pages serves, made from the repository (the Pages workflow runs this).

  python tools/stamp_site.py <out folder> --version <commit sha>

Copies the page's files (not tools/, test/, out/ or anything git ignores) and makes every page file's URL unique to
this deploy: "__SITE_VERSION__" becomes the version, and every relative import of a .js/.mjs file (static imports,
new URL('./x.js', import.meta.url)) gets "?v=<version>". GitHub Pages lets browsers keep a file for 10 minutes, so
without this a browser could run a new app.js with an old lib/package.js after a deploy. site.json (fetched with
no-store) names the deployed version; a page that finds another one asks for a reload. Release files are not
renamed: they are under release/builds/<id>/, never reused, and checked by their SHA-256 (lib/release.js).
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = ['index.html', 'app.js', 'worker.js', 'pack_worker.js', 'sw.js', 'style.css', 'icon.svg', 'LICENSE', 'NOTICES.md',
        'README.md']
DIRS = ['lib', 'wasm', 'release', 'docs', 'art', 'fonts']
IMPORT = re.compile(r"""((?:from|import)\s*\(?\s*|new URL\(\s*)(['"])(\.{1,2}/[^'"?]+\.m?js)\2""")


def tracked(path):
    """Whether git would publish this file: not ignored (release/builds/ is ignored unless the release workflow added it)."""
    r = subprocess.run(['git', '-C', HERE, 'check-ignore', '-q', path], capture_output=True)
    return r.returncode != 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--version', required=True)
    ap.add_argument('--include-ignored', action='store_true', help='also copy git-ignored files (local tests only)')
    a = ap.parse_args()
    if not re.fullmatch(r'[0-9A-Za-z._-]{1,64}', a.version):
        sys.exit('bad --version')
    if os.path.exists(a.out):
        shutil.rmtree(a.out)
    files = [p for p in PAGE if os.path.exists(os.path.join(HERE, p))]
    for d in DIRS:
        for dp, _, names in os.walk(os.path.join(HERE, d)):
            for n in names:
                files.append(os.path.relpath(os.path.join(dp, n), HERE).replace(os.sep, '/'))
    n = 0
    for rel in sorted(files):
        if not a.include_ignored and not tracked(rel):
            continue
        src, dst = os.path.join(HERE, rel), os.path.join(a.out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if rel.endswith(('.js', '.mjs', '.html', '.css')) and not rel.startswith('release/'):
            text = open(src, encoding='utf-8').read().replace('__SITE_VERSION__', a.version)
            if rel.endswith(('.js', '.mjs')):
                text = IMPORT.sub(lambda m: f'{m.group(1)}{m.group(2)}{m.group(3)}?v={a.version}{m.group(2)}', text)
            open(dst, 'w', encoding='utf-8', newline='\n').write(text)
        else:
            shutil.copyfile(src, dst)
        n += 1
    with open(os.path.join(a.out, 'site.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump({'version': a.version}, f)
        f.write('\n')
    open(os.path.join(a.out, '.nojekyll'), 'w').close()
    print(f'{n} files in {a.out}, version {a.version}')


if __name__ == '__main__':
    main()
