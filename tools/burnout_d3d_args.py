#!/usr/bin/env python3
"""burnout-nx (2026-11-22): which argument registers (r3-r10, f1-f4) each function of a range reads before it writes
them, by a linear scan of the first instructions up to the first call or return: a cheap estimate of a Direct3D
function's parameter list, to set beside Renut's handler for it (tools/renut_hook_map_burnout.txt).

  python tools/burnout_d3d_args.py 0x82379F58 0x823908B0 [--min-outside 1]
"""
import argparse, bisect, collections, glob, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BASE = 0x82000000
CODE_LO, CODE_HI = 0x82090000, 0x825DD7E8


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('lo'); ap.add_argument('hi')
    ap.add_argument('--min-outside', type=int, default=1)
    a = ap.parse_args()
    lo, hi = int(a.lo, 16), int(a.hi, 16)
    img = open(os.path.join(ROOT, 'out', 'renut_image.bin'), 'rb').read()
    starts = set()
    for path in glob.glob(os.path.join(ROOT, 'app', 'generated', '*_init.cpp')):
        for m in re.finditer(r'\{ 0x([0-9A-Fa-f]{8}), sub_', open(path, errors='replace').read()):
            starts.add(int(m.group(1), 16))
    starts = sorted(starts)
    w = lambda pc: struct.unpack_from('>I', img, pc - BASE)[0]
    callers = collections.defaultdict(list)
    for pc in range(CODE_LO, CODE_HI, 4):
        x = w(pc)
        if x >> 26 == 18:
            li = x & 0x03FFFFFC
            if li & 0x02000000: li -= 0x04000000
            callers[(li if x & 2 else pc + li) & 0xFFFFFFFF].append(pc)
    own = lambda pc: starts[bisect.bisect_right(starts, pc) - 1]
    for i, f in enumerate(starts):
        if not lo <= f < hi: continue
        end = starts[i + 1] if i + 1 < len(starts) else CODE_HI
        outside = sum(1 for s in callers.get(f, []) if own(s) != f and not lo <= s < hi)
        if outside < a.min_outside: continue
        written, args, fargs, fwritten = set(), [], [], set()
        def rd(r):
            if 3 <= r <= 10 and r not in written and r not in args: args.append(r)
        def frd(r):
            if 1 <= r <= 4 and r not in fwritten and r not in fargs: fargs.append(r)
        for pc in range(f, min(end, f + 4 * 80), 4):
            x = w(pc); op = x >> 26
            rt, ra, rb = (x >> 21) & 31, (x >> 16) & 31, (x >> 11) & 31
            if op == 18:
                if x & 1:
                    li = x & 0x03FFFFFC
                    if li & 0x02000000: li -= 0x04000000
                    t = (pc + li) & 0xFFFFFFFF
                    if not (0x8259BA00 <= t < 0x8259BC00): break   # a real call (not the register save helpers)
                    continue
                break
            if op == 19 and ((x >> 1) & 0x3FF) in (16, 528): break  # blr / bctr
            if op == 16: continue
            if op in (32, 33, 34, 35, 40, 41, 42, 43, 58):      # loads
                rd(ra); written.add(rt)
            elif op in (48, 49, 50, 51):
                rd(ra); fwritten.add(rt)
            elif op in (36, 37, 38, 39, 44, 45, 62):            # stores
                rd(rt); rd(ra)
            elif op in (52, 53, 54, 55):
                frd(rt); rd(ra)
            elif op in (14, 15, 12, 13, 8, 7):                  # addi family: rt = ra op imm
                if not (op in (14, 15) and ra == 0): rd(ra)
                written.add(rt)
            elif op in (24, 25, 26, 27, 28, 29, 20, 21, 23, 30): # logical imm / rotates: ra = rt op ...
                rd(rt)
                if op == 23: rd(rb)
                written.add(ra)
            elif op in (10, 11): rd(ra)
            elif op == 31:
                xo = (x >> 1) & 0x3FF
                if xo in (0, 32): rd(ra); rd(rb)                # cmp
                elif xo in (444, 28, 316, 124, 60, 476, 284, 412, 24, 536, 792, 824, 922, 954, 986, 26, 58, 27, 539, 794):
                    rd(rt)
                    if xo not in (824, 922, 954, 986, 26, 58): rd(rb)
                    written.add(ra)
                elif xo in (339, 19): written.add(rt)
                elif xo == 467: rd(rt)
                elif xo in (23, 87, 279, 343, 21, 55, 119, 311, 375, 534, 790):
                    if ra: rd(ra)
                    rd(rb); written.add(rt)
                elif xo in (151, 215, 407, 149, 662, 918, 150, 183, 247, 439):
                    rd(rt)
                    if ra: rd(ra)
                    rd(rb)
                else:
                    rd(ra); rd(rb); written.add(rt)
            elif op in (59, 63):
                xo = (x >> 1) & 0x3FF
                if xo in (72, 40, 264, 136, 12, 14, 15, 846, 814, 815): frd(rb)
                else: frd(ra); frd(rb); frd((x >> 6) & 31)
                fwritten.add(rt)
        print('sub_%08X size %4d out %3d args %s %s' % (f, end - f, outside,
              ' '.join('r%d' % r for r in sorted(args)), ' '.join('f%d' % r for r in sorted(fargs))))


if __name__ == '__main__':
    main()
