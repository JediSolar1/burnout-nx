#!/usr/bin/env python3
"""Adds a SINGLEPLAYER button to Burnout Revenge's main menu (fe/FeMain.bin, Xbox 360).

The file is the game's own data: the output goes into a mod folder on the SD card
(mods/<name>/files/fe/FeMain.bin), never into the repository.

usage: single_event_menu_patch.py <FeMain.bin> <output FeMain.bin>

What it changes, all inside the "mainmenu" package of the bundle:
  * a sixth button instance "btnOptions" (the game's script already knows that name) between
    MULTIPLAYER and DRIVER DETAILS, which moves down one row;
  * one more frame script that makes the button report option 5 to the game
    (MenuScreenManager.SelectedOption(5)) and sets its help text;
  * three constants nobody reads (debug trace strings) become the label, the help text and the number 5.
"""
import struct, sys

LABEL = b"SINGLEPLAYER"
HELP = b"Create a single event: Race, Road Rage, Traffic Attack and more."
BUTTON = b"btnOptions"
OPTION = 5
ROW = 40.0

def u32(b, o): return struct.unpack_from(">I", b, o)[0]
def p32(b, o, v): struct.pack_into(">I", b, o, v & 0xFFFFFFFF)
def cstr(b, o): return bytes(b[o:b.index(b"\0", o)])

def find_package(b, name):
    if u32(b, 0) != 0x9592E537: raise SystemExit("not an FE bundle")
    count, table = u32(b, 8), u32(b, 12)
    for i in range(count):
        e = u32(b, table + i * 4)
        if cstr(b, u32(b, e)) == name: return u32(b, e + 4)
    raise SystemExit("no package " + name.decode())

class Asm:
    """ActionScript for Apt: operands sit on 4-byte boundaries, pushes go through index arrays."""
    def __init__(self, base): self.base, self.b, self.fix = base, bytearray(), []
    def here(self): return self.base + len(self.b)
    def align(self):
        while len(self.b) % 4: self.b.append(0)
    def op(self, c): self.b.append(c)
    def word(self, v): self.b += struct.pack(">I", v & 0xFFFFFFFF)
    def push(self, *consts):          # the array of constant indices is laid out after the code
        self.op(0x96); self.align(); self.word(len(consts)); self.fix.append((len(self.b), consts)); self.word(0)
    def function(self, body, empty):  # DefineFunction2, no name, no arguments, register 1 = _global
        self.op(0x8E); self.align(); self.word(empty); self.word(0)
        self.b += bytes([2, 0x01, 0x2A, 0]); self.word(empty); size_at = len(self.b)
        self.word(0); self.word(0x98765432); self.word(0x12345678)
        start = len(self.b); body(self); p32(self.b, size_at, len(self.b) - start)
    def finish(self):
        # One array per push, never shared: the game's loader turns each array's indices into pointers in place,
        # so an array reached from two pushes would be converted twice (the crash of the first console test).
        self.align()
        for at, consts in self.fix:
            p32(self.b, at, self.here())
            for c in consts: self.word(c)
        return bytes(self.b)

GETVAR, GETMEMBER, SETVAR, CALLMETHOD, POP, END = 0x1C, 0x4E, 0x1D, 0x52, 0x17, 0x00

def patch(data):
    b = bytearray(data)
    pkg = find_package(b, b"mainmenu")
    apt, con, con_end = pkg + u32(b, pkg + 12), pkg + u32(b, pkg + 16), pkg + u32(b, pkg + 20)
    if b[apt:apt + 10] != b"Apt Data:7" or b[con:con + 17] != b"Apt constant file": raise SystemExit("unexpected package layout")
    entry, ncon = u32(b, con + 0x14), u32(b, con + 0x18)
    def citem(i): return u32(b, con + 0x20 + i * 8), u32(b, con + 0x24 + i * 8)
    def cval(i):
        t, v = citem(i); return cstr(b, con + v) if t == 1 else (t, v)
    def find(value, after=0):
        for i in range(after, ncon):
            if cval(i) == value: return i
        raise SystemExit("constant not found: %r" % (value,))
    # the movie: frame 0 and its items
    movie = apt + entry
    if u32(b, movie) != 9 or u32(b, movie + 8) != 1: raise SystemExit("unexpected movie")
    frame = apt + u32(b, movie + 12); nitems, items = u32(b, frame), apt + u32(b, frame + 4)
    places = {}
    for i in range(nitems):
        it = apt + u32(b, items + i * 4)
        if u32(b, it) == 3 and u32(b, it + 52): places[cstr(b, apt + u32(b, it + 52))] = (i, it)
    if BUTTON in places: raise SystemExit("already patched")
    for n in (b"btnMulti", b"btnProfile"):
        if n not in places: raise SystemExit("button missing: " + n.decode())
    multi_i, multi = places[b"btnMulti"]; prof_i, prof = places[b"btnProfile"]
    used = len(bytes(b[apt:con]).rstrip(b"\0")); free = (used + 15) & ~15
    # constants: three of the control base class's trace strings become ours
    spare = sorted((i for i in range(ncon) if isinstance(cval(i), bytes) and cval(i).startswith((b"WARNING: Cafe2_Imp_BaseControl", b"Cafe2_Imp_BaseControl::"))),
                   key=lambda i: -len(cval(i)))
    if len(spare) < 3: raise SystemExit("no spare constants")
    def restring(i, s):
        t, v = citem(i); old = cval(i)
        if len(s) > len(old): raise SystemExit("text too long: %r" % s)
        b[con + v:con + v + len(old)] = s + b"\0" * (len(old) - len(s))
    help_c, label_c, five_c = spare[0], spare[1], spare[-1]
    restring(help_c, HELP); restring(label_c, LABEL)
    p32(b, con + 0x20 + five_c * 8, 7); p32(b, con + 0x24 + five_c * 8, OPTION)
    C = lambda s: find(s)
    one, two, four = find((7, 1)), find((7, 2)), find((7, 4))
    out = bytearray(); base = free
    def put(blob):
        nonlocal out
        while len(out) % 4: out.append(0)
        at = base + len(out); out += blob; return at
    name_at = put(BUTTON + b"\0"); empty_at = put(b"\0\0\0\0")
    # the button's own setup, as the other buttons have it
    a = Asm(base + ((len(out) + 3) & ~3))
    for k, v in ((b"m_focusDirs", C(b"Up/Down")), (b"m_label", label_c), (b"m_bEnabled", find((5, 1))), (b"m_refFM", C(b"_root.gFM")),
                 (b"m_initiallySelected", find((5, 0))), (b"m_tabIndex", four), (b"m_bVisible", find((5, 1)))):
        a.push(C(k), v); a.op(SETVAR)
    a.op(END); init_at = put(a.finish())
    # the frame script
    a = Asm(base + ((len(out) + 3) & ~3))
    def select(f):
        f.push(five_c, one, C(b"_global")); f.op(GETVAR); f.push(C(b"MenuScreenManager")); f.op(GETMEMBER)
        f.push(C(b"SelectedOption")); f.op(CALLMETHOD); f.op(POP)
    def focus(f):
        f.push(help_c, one, C(b"MainMenu")); f.op(GETVAR); f.push(C(b"m_screen")); f.op(GETMEMBER)
        f.push(C(b"HelpText")); f.op(GETMEMBER); f.push(C(b"SetText")); f.op(CALLMETHOD); f.op(POP)
    for code in (b"MENUPAGEFORWARD", b"MENUPAGEFORWARD2"):
        a.function(select, empty_at)
        a.push(C(b"_global")); a.op(GETVAR); a.push(C(b"INPUTCODE")); a.op(GETMEMBER); a.push(C(code)); a.op(GETMEMBER)
        a.push(two, C(b"this")); a.op(GETVAR); a.push(C(BUTTON)); a.op(GETMEMBER); a.push(C(b"setOnInput")); a.op(CALLMETHOD); a.op(POP)
    a.function(focus, empty_at)
    a.push(one, C(b"this")); a.op(GETVAR); a.push(C(BUTTON)); a.op(GETMEMBER); a.push(C(b"setOnFocus")); a.op(CALLMETHOD); a.op(POP)
    a.op(END); script_at = put(a.finish())
    # clip actions, the instance, the script item, the new item list
    ca = bytes(b[apt + u32(b, apt + u32(b, multi + 60) + 4):][:12]); ca = ca[:8] + struct.pack(">I", init_at)
    ca_at = put(ca); poa_at = put(struct.pack(">II", 1, ca_at))
    place = bytearray(b[multi:multi + 64]); depths = {u32(b, apt + u32(b, items + i * 4) + 8) for i in range(nitems) if u32(b, apt + u32(b, items + i * 4)) == 3}
    depth = next(x for x in range(u32(place, 8) - 1, 0, -1) if x not in depths)
    p32(place, 8, depth); p32(place, 52, name_at); p32(place, 60, poa_at)
    multi_y = struct.unpack_from(">f", b, multi + 36)[0]; prof_y = struct.unpack_from(">f", b, prof + 36)[0]
    struct.pack_into(">f", place, 36, prof_y); struct.pack_into(">f", b, prof + 36, prof_y + (prof_y - multi_y))
    place_at = put(place); act_at = put(struct.pack(">II", 1, script_at))
    order = [u32(b, items + i * 4) for i in range(nitems)]; order.insert(multi_i + 1, place_at); order.append(act_at)
    list_at = put(b"".join(struct.pack(">I", x) for x in order))
    if base + len(out) > con - apt: raise SystemExit("no room in the menu package (%d bytes over)" % (base + len(out) - (con - apt)))
    b[apt + base:apt + base + len(out)] = out
    p32(b, frame, len(order)); p32(b, frame + 4, list_at)
    # DRIVER DETAILS goes one place down the focus order
    t = apt + u32(b, apt + u32(b, prof + 60) + 4); acts = apt + u32(b, t + 8)
    o = acts; done = False
    while b[o] == 0x96 and not done:
        arr = apt + u32(b, ((o + 4) & ~3) + 4)
        if cval(u32(b, arr)) == b"m_tabIndex": p32(b, arr + 4, five_c); done = True
        o = ((o + 4) & ~3) + 9
    if not done: raise SystemExit("tab index of DRIVER DETAILS not found")
    return bytes(b), dict(package=pkg, free_before=con - apt - used, used_now=len(out), depth=depth)

if __name__ == "__main__":
    if len(sys.argv) != 3: raise SystemExit(__doc__)
    out, info = patch(open(sys.argv[1], "rb").read())
    open(sys.argv[2], "wb").write(out)
    print("patched:", info)
