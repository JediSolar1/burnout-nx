#!/usr/bin/env python3
"""Check the ACHIEVEMENTS page's category table (app/src/burnout_achievement_categories.h).

    python tools/check_achievement_categories.py
    python tools/check_achievement_categories.py --game <a local file holding the game's XDBF>

Without --game: every id once, a known category each, the counts printed.
With --game (the game's executable image or a memory image of it, never committed): also that the table's ids are
exactly the game's achievement ids, each in one category, and that the G values of the four tabs add up to the
game's total. Prints ids and numbers only, no text of the game.
"""
import argparse
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
HEADER = os.path.join(HERE, "..", "app", "src", "burnout_achievement_categories.h")


def table(path):
    text = open(path, encoding="utf-8").read()
    rows = re.findall(r"\{\s*(\d+)\s*,\s*(kRanks|kEvents|kTakedowns|kOnline)\s*\}", text)
    if not rows:
        sys.exit("no entries found in " + path)
    out = {}
    for sid, cat in rows:
        i = int(sid)
        if i in out:
            sys.exit(f"FAIL: id {i} is in the table twice")
        out[i] = cat
    return out


def game_achievements(path):
    d = open(path, "rb").read()
    at = -1
    while True:
        at = d.find(b"XDBF", at + 1)
        if at < 0:
            sys.exit("FAIL: no XDBF with achievements in " + path)
        _, ver, etl, ec, ftl, _ = struct.unpack_from(">4sIIIII", d, at)
        if ver != 0x10000 or ec > 2000 or etl > 5000:
            continue
        base = at + 24 + etl * 18 + ftl * 8
        for i in range(ec):
            ns, eid, off, ln = struct.unpack_from(">HQII", d, at + 24 + i * 18)
            if ns == 1 and eid == 0x58414348:
                xach = d[base + off: base + off + ln]
                n = struct.unpack_from(">H", xach, 12)[0]
                out = {}
                for k in range(n):
                    aid, _, _, _, _, gs = struct.unpack_from(">HHHHIH", xach, 14 + k * 0x24)
                    out[aid] = gs
                return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--header", default=HEADER)
    ap.add_argument("--game")
    args = ap.parse_args()
    t = table(args.header)
    tabs = {c: sorted(i for i, k in t.items() if k == c) for c in ("kRanks", "kEvents", "kTakedowns", "kOnline")}
    print(f"table: {len(t)} ids, " + ", ".join(f"{len(ids)} {c[1:].upper()}" for c, ids in tabs.items()) + ", no id twice")
    if args.game:
        g = game_achievements(args.game)
        missing = sorted(set(g) - set(t))
        extra = sorted(set(t) - set(g))
        if missing or extra:
            sys.exit(f"FAIL: ids of the game not in the table {missing}; ids of the table not in the game {extra}")
        gs, total = {c: sum(g[i] for i in ids) for c, ids in tabs.items()}, sum(g.values())
        if sum(gs.values()) != total:
            sys.exit(f"FAIL: the tabs' {sum(gs.values())} G is not the game's {total} G")
        print(f"game: {len(g)} achievements, {total} G; " + " + ".join(f"{c[1:].upper()} {len(tabs[c])} ({v} G)" for c, v in gs.items()) +
              ": every achievement in one category")
    print("OK")


if __name__ == "__main__":
    main()
