#!/usr/bin/env python3
"""burnout-nx (2026-11-22): a one-line fingerprint of each function of a range of the image, for naming Burnout
Revenge's Direct3D functions by reading (docs/burnout-notes.md, "Direct3D census"): size, callers (and how many from
outside the range), the large D-form displacements it loads (L) and stores (S) (device fields), the li / lis / ori
constants above 0xFFF, and the functions it calls.

  python tools/burnout_d3d_fingerprint.py 0x82379F58 0x82389278 [--min-outside 1] [--image out/renut_image.bin]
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
LOADS = {32: 'lwz', 34: 'lbz', 40: 'lhz', 42: 'lha', 48: 'lfs', 50: 'lfd', 58: 'ld'}
STORES = {36: 'stw', 38: 'stb', 44: 'sth', 52: 'stfs', 54: 'stfd', 62: 'std'}


def starts_and_names(gen):
    starts, names = set(), {}
    for path in glob.glob(os.path.join(gen, '*_init.cpp')):
        for m in re.finditer(r'\{ 0x([0-9A-Fa-f]{8}), ([A-Za-z_][A-Za-z0-9_]*) \}', open(path, errors='replace').read()):
            a = int(m.group(1), 16)
            names[a] = m.group(2)
            if m.group(2).startswith('sub_'):
                starts.add(a)
    return sorted(starts), names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('lo')
    ap.add_argument('hi')
    ap.add_argument('--min-outside', type=int, default=0)
    ap.add_argument('--image', default=os.path.join(ROOT, 'out', 'renut_image.bin'))
    ap.add_argument('--gen', default=os.path.join(ROOT, 'app', 'generated'))
    a = ap.parse_args()
    lo, hi = int(a.lo, 16), int(a.hi, 16)
    img = open(a.image, 'rb').read()
    starts, names = starts_and_names(a.gen)

    def word(pc):
        return struct.unpack_from('>I', img, pc - BASE)[0]

    def owner(pc):
        i = bisect.bisect_right(starts, pc) - 1
        return starts[i]

    callers = collections.defaultdict(list)
    for pc in range(CODE_LO, CODE_HI, 4):
        w = word(pc)
        if w >> 26 == 18:
            li = w & 0x03FFFFFC
            if li & 0x02000000:
                li -= 0x04000000
            callers[(li if w & 2 else pc + li) & 0xFFFFFFFF].append(pc)
    for i, f in enumerate(starts):
        if not lo <= f < hi:
            continue
        end = starts[i + 1] if i + 1 < len(starts) else CODE_HI
        sites = [s for s in callers.get(f, []) if owner(s) != f]
        outside = sum(1 for s in sites if not lo <= s < hi)
        if outside < a.min_outside:
            continue
        loads, stores, consts, calls = set(), set(), set(), []
        for pc in range(f, end, 4):
            w = word(pc)
            op = w >> 26
            ra = (w >> 16) & 31
            d = w & 0xFFFF
            if d & 0x8000:
                d -= 0x10000
            if op in (58, 62):
                d &= ~3
            if op in LOADS and ra != 1 and d >= 0x400:
                loads.add(d)
            elif op in STORES and ra != 1 and d >= 0x400:
                stores.add(d)
            elif op == 14 and ra != 1 and (w & 0xFFFF) >= 0x1000 and d > 0:  # addi: an address of a field
                consts.add('+%d' % d)
            elif op == 15 and ra == 0:
                consts.add('lis %04X' % (w & 0xFFFF))
            elif op == 18:
                li = w & 0x03FFFFFC
                if li & 0x02000000:
                    li -= 0x04000000
                t = (li if w & 2 else pc + li) & 0xFFFFFFFF
                if t in names and not (f <= t < end):
                    n = names[t].replace('__imp__', '')
                    if not n.startswith(('__savegpr', '__restgpr', '__savefpr', '__restfpr', '__savevmx', '__restvmx')):
                        calls.append(n)
        print('sub_%08X size %4d callers %3d/%3d out | L %s | S %s | K %s | C %s' % (
            f, end - f, len(sites), outside, ' '.join(str(x) for x in sorted(loads)),
            ' '.join(str(x) for x in sorted(stores)), ' '.join(sorted(consts)),
            ' '.join(sorted(set(calls)))))


if __name__ == '__main__':
    main()
