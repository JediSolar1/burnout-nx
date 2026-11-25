#!/usr/bin/env python3
"""burnout-nx (2026-11-22): static census of Burnout Revenge's Direct3D (XDK 2.0.2417) from the image dump alone.

No reference tree of another game is on this PC, so renut_sigmatch.py / renut_state_tables.py (which compare with
N&B's or Katamari's generated code) cannot run. This reads what the image itself shows:

  tables   runs of 12-byte records {code pointer, code pointer, value}: the render / sampler state tables
           ({getter, setter, default}) D3D_InitializeApiState copies into the device, wherever they are.
  funcs    the generated functions of an address range with size, callers and the imports each calls.
  callers  bl / b sites that reach an address, with the function each sits in.

  python tools/burnout_d3d_census.py tables [--min-run 12]
  python tools/burnout_d3d_census.py funcs 0x82380000 0x82392000
  python tools/burnout_d3d_census.py callers 0x82388B58 [...]
"""
import argparse
import bisect
import collections
import glob
import os
import re
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = 0x82000000
CODE_LO, CODE_HI = 0x82090000, 0x825DD7E8


def load_image(path):
    with open(path, 'rb') as f:
        return f.read()


def function_starts(gen):
    starts = set()
    names = {}
    init = glob.glob(os.path.join(gen, '*_init.cpp'))
    for path in init:
        for m in re.finditer(r'\{ 0x([0-9A-Fa-f]{8}), ([A-Za-z_][A-Za-z0-9_]*) \}', open(path, errors='replace').read()):
            a = int(m.group(1), 16)
            names[a] = m.group(2)
            if m.group(2).startswith('sub_'):
                starts.add(a)
    return sorted(starts), names


def is_code(v):
    return CODE_LO <= v < CODE_HI and not v & 3


def cmd_tables(img, starts, names, args):
    start_set = set(starts)
    off = 0
    n = len(img)
    found = []
    while off + 12 <= n:
        g, s, d = struct.unpack_from('>III', img, off)
        if g in start_set and s in start_set:
            run = 0
            p = off
            while p + 12 <= n:
                g, s, d = struct.unpack_from('>III', img, p)
                if not (g in start_set and s in start_set):
                    break
                run += 1
                p += 12
            if run >= args.min_run:
                found.append((BASE + off, run))
                off = p
                continue
        off += 4
    for addr, run in found:
        print('table 0x%08X: %d records' % (addr, run))
        for i in range(run):
            g, s, d = struct.unpack_from('>III', img, addr - BASE + 12 * i)
            print('  %3d get sub_%08X set sub_%08X default 0x%08X' % (i, g, s, d))


def branch_target(word, pc):
    op = word >> 26
    if op == 18:
        li = word & 0x03FFFFFC
        if li & 0x02000000:
            li -= 0x04000000
        return (li if word & 2 else pc + li) & 0xFFFFFFFF, bool(word & 1)
    return None, False


def scan_calls(img):
    """{target: [(site, is_call)]} over the code range."""
    out = collections.defaultdict(list)
    for pc in range(CODE_LO, CODE_HI, 4):
        word = struct.unpack_from('>I', img, pc - BASE)[0]
        t, link = branch_target(word, pc)
        if t is not None and CODE_LO <= t < CODE_HI + 0x20000:
            out[t].append((pc, link))
    return out


def owner(starts, pc):
    i = bisect.bisect_right(starts, pc) - 1
    return starts[i] if i >= 0 else 0


def cmd_funcs(img, starts, names, args):
    lo, hi = int(args.lo, 16), int(args.hi, 16)
    calls = scan_calls(img)
    start_set = set(starts)
    for i, a in enumerate(starts):
        if not lo <= a < hi:
            continue
        end = starts[i + 1] if i + 1 < len(starts) else CODE_HI
        callers = [s for s, link in calls.get(a, []) if owner(starts, s) != a]
        outer = sum(1 for s in callers if not lo <= s < hi)
        imports = []
        for pc in range(a, end, 4):
            t, link = branch_target(struct.unpack_from('>I', img, pc - BASE)[0], pc)
            if t is not None and t in names and not names[t].startswith('sub_'):
                imports.append(names[t].replace('__imp__', ''))
        print('sub_%08X size %5d callers %4d (outside range %4d) %s' % (
            a, end - a, len(callers), outer, ' '.join(sorted(set(imports)))))


def cmd_callers(img, starts, names, args):
    calls = scan_calls(img)
    for text in args.addr:
        a = int(text, 16)
        sites = calls.get(a, [])
        print('sub_%08X: %d sites' % (a, len(sites)))
        by = collections.Counter(owner(starts, s) for s, _ in sites)
        for f, c in sorted(by.items()):
            print('  in sub_%08X x%d' % (f, c))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--image', default=os.path.join(ROOT, 'out', 'renut_image.bin'))
    ap.add_argument('--gen', default=os.path.join(ROOT, 'app', 'generated'))
    sub = ap.add_subparsers(dest='cmd', required=True)
    t = sub.add_parser('tables')
    t.add_argument('--min-run', type=int, default=12)
    f = sub.add_parser('funcs')
    f.add_argument('lo')
    f.add_argument('hi')
    c = sub.add_parser('callers')
    c.add_argument('addr', nargs='+')
    args = ap.parse_args()
    img = load_image(args.image)
    starts, names = function_starts(args.gen)
    {'tables': cmd_tables, 'funcs': cmd_funcs, 'callers': cmd_callers}[args.cmd](img, starts, names, args)


if __name__ == '__main__':
    main()
