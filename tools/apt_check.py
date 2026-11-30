"""Check an FE bundle's Apt movies the way the game loads and unloads them (burnout-nx 0.4.1).

Usage: python tools/apt_check.py <bundle.bin> [package ...]     (default: every package with an Apt movie)

The game's movie unload (sub_8247E790 through sub_8243CE50) writes each push (0x96) and constant pool (0x88) element's
ordinal back into its array, and the next load reads that number as the element's constant. A movie therefore loads
the same way twice only when element n names constant n. Every movie the game ships keeps that; 0.4.0's patched
pauseoptions did not, and the second Pause > Options crashed. This walks every action stream in the game's order
(characters in table order, imports skipped; sprite and movie frames; actions, init actions, clip actions) and reports
any element that does not, and any constant of a type the loader does not convert (1 and 3 to 8).

It reads the bundle only; nothing is written. Bundles are the player's game files: do not commit them or this
tool's output.
"""
import struct
import sys


def u32(b, o):
    return struct.unpack_from(">I", b, o)[0]


def cstr(b, o):
    return bytes(b[o:b.index(b"\0", o)])


SIMPLE = {**{x: 1 for x in (0xA2, 0xAE, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3, 0xB5)}, 0xA3: 2, 0xB6: 2, 0xB4: 4, 0xB7: 4}
ALIGNED = {**{x: 4 for x in (0xA1, 0xA4, 0xA5, 0xA6, 0xA7, 0x99, 0x9D, 0xB8, 0x81, 0x87, 0x9F, 0x8B, 0x8C, 0x94)},
           0x83: 8, 0x9B: 24, 0x8E: 28, 0x8F: 20, 0x88: 8, 0x96: 8}


def elements(b, apt, movie):
    out = []

    def walk(off):
        if not off:
            return
        p = apt + off
        while True:
            op = b[p]
            p += 1
            if op == 0:
                return
            if op in SIMPLE:
                p += SIMPLE[op]
            elif op in ALIGNED:
                q = apt + ((p - apt + 3) & ~3)
                if op in (0x88, 0x96):
                    n, arr = u32(b, q), u32(b, q + 4)
                    out.extend(apt + arr + 4 * k for k in range(n))
                p = q + ALIGNED[op]

    def frames(fr):
        n, ptr = u32(b, fr), u32(b, fr + 4)
        for f in range(n):
            ni, items = u32(b, apt + ptr + f * 8), u32(b, apt + ptr + f * 8 + 4)
            for i in range(ni):
                it = apt + u32(b, apt + items + 4 * i)
                t = u32(b, it)
                if t == 1:
                    walk(u32(b, it + 4))
                elif t == 8:
                    walk(u32(b, it + 8))
                elif t == 3 and u32(b, it + 60):
                    poa = apt + u32(b, it + 60)
                    for k in range(u32(b, poa)):
                        walk(u32(b, apt + u32(b, poa + 4) + 12 * k + 8))

    nchar, chars = u32(b, movie + 20), u32(b, movie + 24)
    nimp, imps = u32(b, movie + 40), u32(b, movie + 44)
    imported = {u32(b, apt + imps + 16 * i + 8) for i in range(nimp)}
    for c in range(nchar):
        p = u32(b, apt + chars + 4 * c)
        if p and c not in imported and u32(b, apt + p) in (5, 9):
            frames(apt + p + 8)
    return out


def check(b, name, pkg):
    apt, con = pkg + u32(b, pkg + 12), pkg + u32(b, pkg + 16)
    if b[apt:apt + 10] != b"Apt Data:7" or b[con:con + 17] != b"Apt constant file":
        return None
    ncon, items = u32(b, con + 0x18), u32(b, con + 0x1C)
    movie = apt + u32(b, con + 0x14)
    els = elements(b, apt, movie)
    problems = []
    if len(els) != ncon:
        problems.append(f"{len(els)} push elements, {ncon} constants")
    for n, at in enumerate(els):
        i = u32(b, at)
        if i != n:
            problems.append(f"element {n} names constant {i}")
            break
    for i in range(ncon):
        t = u32(b, con + items + 8 * i)
        if t not in (1, 3, 4, 5, 6, 7, 8):
            problems.append(f"constant {i} has type {t}")
            break
    return problems


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    b = open(sys.argv[1], "rb").read()
    want = set(sys.argv[2:])
    count, table = u32(b, 8), u32(b, 12)
    bad = 0
    for i in range(count):
        e = u32(b, table + i * 4)
        name = cstr(b, u32(b, e)).decode()
        if want and name not in want:
            continue
        try:
            problems = check(b, name, u32(b, e + 4))
        except (IndexError, struct.error, ValueError) as ex:
            problems = [f"unreadable ({ex})"]
        if problems is None:
            continue
        if problems or want:
            print(f"{name}: {'OK' if not problems else '; '.join(problems)}")
        bad += bool(problems)
    print(f"{bad} package(s) with problems")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
