#!/usr/bin/env python3
"""burnout-nx (2026-11-22): binds Renut's Direct3D hooks (app/src/renut_engine/gpu/d3d/hooks/*.cpp) to Burnout
Revenge's functions (XDK 2.0.2417.0), or unbinds them all.

Sources of the addresses:
  - tools/renut_hook_map_burnout.txt: lines "<D3D name> sub_<address> <C|L> <evidence>" (C confirmed by reading the
    whole function, L likely); a line with any other status, or a name that is not one identifier, is not used;
  - the game's own state tables in the image dump (out/renut_image.bin): render states at 0x82699330 (97 records
    {getter, setter, default}), sampler states at 0x826997C0 (20). Renut's handlers are numbered as N&B's states:
    N&B 10-56 are Burnout's 10-56, N&B 57-95 are Burnout's 58-96 (Burnout's 57 is an extra state without a Renut
    handler), N&B 96-100 do not exist in this XDK (docs/burnout-notes.md, "Render-state pairing").

A hook line in the sources is one of
    BANJO_RENUT_UNHOOKED_HOOK[_SHARED](burnout_unbound_handler_N, handler);  // D3DName ...
    BANJO_RENUT_UNHOOKED_HOOK_RAW[_SHARED](burnout_unbound_handler_N) {
Binding rewrites it to BANJO_RENUT_HOOK / BANJO_RENUT_HOOK_RAW with sub_<address> and appends
"  // burnout-nx: was burnout_unbound_handler_N" so --unbind can put the neutral name back. A function two hooks
would take (the generic stubs several table records share) is bound to none of them. RAW hooks are bound by the
table RAW_NAMES below (their line has no name comment).

  python tools/renut_hook_remap_burnout.py [--dry-run] [--unbind] [--only NAME[,NAME...]]
"""
import argparse
import collections
import glob
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOOKS = os.path.join(ROOT, 'app', 'src', 'renut_engine', 'gpu', 'd3d', 'hooks')
MAP = os.path.join(ROOT, 'tools', 'renut_hook_map_burnout.txt')
IMAGE = os.path.join(ROOT, 'out', 'renut_image.bin')
BASE = 0x82000000
RENDER_TABLE, RENDER_COUNT = 0x82699330, 97
SAMPLER_TABLE, SAMPLER_COUNT = 0x826997C0, 20
D3D_LO, D3D_HI = 0x82379F58, 0x823908B0
# The raw hooks (no name comment on their line): the neutral id of the base -> the D3D name of the map.
RAW_NAMES = {'burnout_unbound_handler_417': 'D3DDevice_BeginTiling', 'burnout_unbound_handler_418': 'D3DDevice_EndTiling'}
# Named hooks that must stay unbound although the map names their function: N&B's update forms of the tiling calls
# (this XDK has the full forms, which the two raw hooks take).
NEVER = {'burnout_unbound_handler_063', 'burnout_unbound_handler_024'}

LINE = re.compile(r'^(\s*)BANJO_RENUT_(UNHOOKED_)?HOOK(_RAW)?(_SHARED)?\((\w+)(?:,\s*([^)]*?))?\)(.*)$')
WAS = re.compile(r'\s*// burnout-nx: was (burnout_unbound_handler_\d+)\b.*$')
TEMPLATE = re.compile(r'^(Set|Get)(RenderState|SamplerState)Hook<(\d+)>$')


def nb_to_burnout(n):
    if n <= 56:
        return n
    if n <= 95:
        return n + 1
    return None


def load_map():
    out = {}
    for line in open(MAP, encoding='utf-8'):
        m = re.match(r'^([A-Za-z_][A-Za-z0-9_]*)\s+sub_([0-9A-Fa-f]{8})\s+([CL])\s', line)
        if m:
            out[m.group(1)] = int(m.group(2), 16)
    return out


def table(img, addr, count):
    return [struct.unpack_from('>III', img, addr - BASE + 12 * i) for i in range(count)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dry-run', action='store_true')
    ap.add_argument('--unbind', action='store_true')
    ap.add_argument('--only', default='')
    a = ap.parse_args()
    only = set(x for x in a.only.split(',') if x)
    names = load_map()
    img = open(IMAGE, 'rb').read()
    render = table(img, RENDER_TABLE, RENDER_COUNT)
    sampler = table(img, SAMPLER_TABLE, SAMPLER_COUNT)

    def target(handler, comment_name, hook_id):
        """(address, what) for a hook line, or (None, reason)."""
        m = TEMPLATE.match(handler or '')
        if m:
            setter, kind, n = m.group(1) == 'Set', m.group(2), int(m.group(3))
            if kind == 'RenderState':
                b = nb_to_burnout(n)
                if b is None or b >= RENDER_COUNT:
                    return None, 'no such state in XDK 2417'
                rec = render[b]
            else:
                if n >= SAMPLER_COUNT:
                    return None, 'no such sampler state'
                b, rec = n, sampler[n]
            addr = rec[1] if setter else rec[0]
            if not D3D_LO <= addr < D3D_HI:
                return None, 'a generic stub outside the Direct3D library'
            return addr, '%s table record %d' % ('render' if kind == 'RenderState' else 'sampler', b)
        name = RAW_NAMES.get(hook_id, comment_name)
        if name in names:
            return names[name], 'tools/renut_hook_map_burnout.txt'
        return None, 'not in the map'

    # First pass: every candidate, to find addresses two hooks want.
    files = sorted(glob.glob(os.path.join(HOOKS, '*.cpp')))
    plans = []  # (path, line index, match, hook id, address, what)
    for path in files:
        lines = open(path, encoding='utf-8').read().split('\n')
        for i, line in enumerate(lines):
            m = LINE.match(line)
            if not m or line.lstrip().startswith('//'):
                continue
            rest = m.group(7)
            was = WAS.search(rest)
            hook_id = was.group(1) if was else m.group(5)
            if not hook_id.startswith('burnout_unbound_handler_'):
                continue
            comment = re.search(r'//\s*([A-Za-z_][A-Za-z0-9_]*)', WAS.sub('', rest))
            comment_name = comment.group(1) if comment else ''
            addr, what = (None, 'kept unbound by rule') if hook_id in NEVER else target(m.group(6), comment_name, hook_id)
            key = RAW_NAMES.get(hook_id, comment_name) or (m.group(6) or '')
            if only and key not in only and not TEMPLATE.match(m.group(6) or ''):
                addr, what = None, 'not selected (--only)'
            plans.append([path, i, hook_id, addr, what, key])
    counts = collections.Counter(p[3] for p in plans if p[3])
    bound = unbound = 0
    report = []
    by_path = collections.defaultdict(list)
    for p in plans:
        by_path[p[0]].append(p)
    for path in files:
        lines = open(path, encoding='utf-8').read().split('\n')
        changed = False
        for _, i, hook_id, addr, what, key in by_path[path]:
            m = LINE.match(lines[i])
            indent, raw, shared, args, rest = m.group(1), m.group(3) or '', m.group(4) or '', m.group(6), m.group(7)
            rest = WAS.sub('', rest)
            if addr and counts[addr] > 1:
                addr, what = None, 'two hooks want sub_%08X' % addr
            if a.unbind or not addr:
                new = '%sBANJO_RENUT_UNHOOKED_HOOK%s%s(%s%s)%s' % (indent, raw, shared, hook_id,
                                                                   (', ' + args) if args is not None else '', rest)
                unbound += 1
                report.append('unbound %-44s %s' % (key, what if not a.unbind else '--unbind'))
            else:
                # A bound hook registers itself: the _SHARED forms only define Renut's side for another hook to call.
                new = '%sBANJO_RENUT_HOOK%s(sub_%08X%s)%s  // burnout-nx: was %s (%s)' % (
                    indent, raw, addr, (', ' + args) if args is not None else '', rest, hook_id, what)
                bound += 1
                report.append('bound   %-44s sub_%08X %s' % (key, addr, what))
            if new != lines[i]:
                lines[i] = new
                changed = True
        if changed and not a.dry_run:
            with open(path, 'w', encoding='utf-8', newline='\n') as f:
                f.write('\n'.join(lines))
    out = os.path.join(ROOT, 'out', 'd3d_census', 'remap_report.txt')
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'w', encoding='utf-8') as f:
        f.write('\n'.join(report) + '\n')
    print('renut_hook_remap_burnout: %d hooks bound, %d unbound (%s); report %s' % (
        bound, unbound, 'dry run' if a.dry_run else 'written', os.path.relpath(out, ROOT)))


if __name__ == '__main__':
    sys.exit(main())
