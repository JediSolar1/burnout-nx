"""The Controls screens' artwork in one texture (app/ui/controls/controls_atlas.png) and the places in it
(controls_atlas.inc), from the sources next to them: the controller photos and Kenney's button glyphs (CC0).

Each picture is stored at the sizes it is drawn at on a 1080-line display: the renderer's textures have no smaller
copies of themselves, and a photo drawn at a fifth of its size would shimmer. Glyphs are white (the page tints them).
The buttons Kenney's set was not supplied for (minus, the D-pad, the right stick, the stick presses, SL and SR) are
drawn here in the same manner.

    python tools/make_controls_atlas.py            (needs Pillow; the results are committed)
    python tools/make_controls_atlas.py --icon     the NRO's icon from tools/switch/icon/burnout_icon_source.png
"""
import os
import re
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ART = os.path.join(ROOT, "app", "ui", "controls")
FONT = os.path.join(ROOT, "sdk", "thirdparty", "imgui", "misc", "fonts", "Roboto-Medium.ttf")
SS = 16  # samples a side
GLYPH_SIZES = (64, 42)  # the 0.66 and 0.43 scales of the 64-unit glyphs, at 1080 lines


def subpaths(d):
    """The points of an SVG path of M L H V Q Z (both cases of M L), curves flattened."""
    tokens = re.findall(r"[MLHVQZmlhvqz]|-?\d*\.?\d+", d)
    out, cur, pos, cmd, i = [], [], (0.0, 0.0), None, 0

    def num(n):
        nonlocal i
        v = [float(t) for t in tokens[i:i + n]]
        i += n
        return v

    while i < len(tokens):
        if tokens[i].isalpha():
            cmd = tokens[i]
            i += 1
            if cmd in "Zz":
                continue
        if cmd == "M":
            if cur:
                out.append(cur)
            pos = tuple(num(2))
            cur, cmd = [pos], "L"
        elif cmd == "L":
            pos = tuple(num(2))
            cur.append(pos)
        elif cmd == "H":
            pos = (num(1)[0], pos[1])
            cur.append(pos)
        elif cmd == "V":
            pos = (pos[0], num(1)[0])
            cur.append(pos)
        elif cmd == "Q":
            cx, cy, x, y = num(4)
            for k in range(1, 13):
                t = k / 12
                a, b, c = (1 - t) ** 2, 2 * t * (1 - t), t * t
                cur.append((a * pos[0] + b * cx + c * x, a * pos[1] + b * cy + c * y))
            pos = (x, y)
        else:
            raise SystemExit(f"path command {cmd!r} is not handled")
    if cur:
        out.append(cur)
    return out


def blank():
    return Image.new("1", (64 * SS, 64 * SS), 0)


def evenodd(paths):
    mask = blank()
    for pts in paths:
        one = blank()
        ImageDraw.Draw(one).polygon([(x * SS, y * SS) for x, y in pts], fill=1)
        mask = ImageChops.logical_xor(mask, one)
    return mask


def kenney(name):
    svg = open(os.path.join(ART, "kenney", name + ".svg"), encoding="utf-8").read()
    paths = []
    for d in re.findall(r'\sd="([^"]+)"', svg):
        paths += subpaths(d)
    return evenodd(paths)


def cut(mask, hole):
    return ImageChops.logical_and(mask, ImageChops.invert(hole.convert("L")).convert("1"))


def text_hole(text, size, centre):
    hole = blank()
    font = ImageFont.truetype(FONT, int(size * SS))
    ImageDraw.Draw(hole).text((centre[0] * SS, centre[1] * SS), text, font=font, fill=1, anchor="mm", stroke_width=SS // 2)
    return hole


def shape(draw):
    mask = blank()
    draw(ImageDraw.Draw(mask))
    return mask


def box(d, x0, y0, x1, y1, r=0.0, fill=1):
    d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], radius=r * SS, fill=fill)


def disc():
    return shape(lambda d: d.ellipse([8 * SS, 8 * SS, 56 * SS, 56 * SS], fill=1))


def arrow(points):
    return cut(disc(), evenodd([points]))


def stick_press(letter):
    mask = cut(shape(lambda d: d.ellipse([14 * SS, 20 * SS, 50 * SS, 56 * SS], fill=1)), text_hole(letter, 22, (32, 38.5)))
    return ImageChops.logical_or(mask, evenodd([[(22, 6), (42, 6), (32, 16)]]))


def stick_right():
    # Kenney's left stick with its letter (the one subpath of the L) changed to an R.
    svg = open(os.path.join(ART, "kenney", "switch_stick_l_horizontal.svg"), encoding="utf-8").read()
    paths = [p for d in re.findall(r'\sd="([^"]+)"', svg) for p in subpaths(d)]
    inside = [p for p in paths if min(x for x, _ in p) > 25 and max(x for x, _ in p) < 40 and len(p) < 9]
    if len(inside) != 1:
        raise SystemExit("the L of switch_stick_l_horizontal.svg was not found")
    return cut(evenodd([p for p in paths if p is not inside[0]]), text_hole("R", 19, (32.5, 26.5)))


GLYPHS = {
    "A": lambda: kenney("switch_button_a"), "B": lambda: kenney("switch_button_b"),
    "X": lambda: kenney("switch_button_x"), "Y": lambda: kenney("switch_button_y"),
    "L": lambda: kenney("switch_button_l"), "R": lambda: kenney("switch_button_r"),
    "ZL": lambda: kenney("switch_button_zl"), "ZR": lambda: kenney("switch_button_zr"),
    "PLUS": lambda: kenney("switch_button_plus"),
    "MINUS": lambda: cut(disc(), shape(lambda d: box(d, 20, 29, 44, 35))),
    "LSTICK": lambda: stick_press("L"), "RSTICK": lambda: stick_press("R"),
    "UP": lambda: arrow([(32, 20), (44, 41), (20, 41)]), "DOWN": lambda: arrow([(32, 44), (44, 23), (20, 23)]),
    "LEFT": lambda: arrow([(20, 32), (41, 20), (41, 44)]), "RIGHT": lambda: arrow([(44, 32), (23, 20), (23, 44)]),
    "SL": lambda: cut(shape(lambda d: box(d, 8, 18, 56, 46, 8)), text_hole("SL", 22, (32, 32.5))),
    "SR": lambda: cut(shape(lambda d: box(d, 8, 18, 56, 46, 8)), text_hole("SR", 22, (32, 32.5))),
    "LS": lambda: kenney("switch_stick_l_horizontal"), "RS": stick_right,
}


def glyph(mask, size):
    alpha = mask.convert("L").resize((size, size), Image.BOX)
    white = Image.new("L", (size, size), 255)
    return Image.merge("RGBA", (white, white, white, alpha))


def photo(name, width, height):
    im = Image.open(os.path.join(ART, name)).convert("RGBA")
    # Premultiplied while it is scaled: the transparent pixels' own colour must not bleed into the edge.
    return im.convert("RGBa").resize((width, height), Image.LANCZOS).convert("RGBA")


def atlas():
    items = []
    # Race Overlay (1.5 x the 1280 x 720 design), Controller Bindings' details panel.
    for name, file, big, small in (("joycon_left", "joycon-left.png", (194, 543), (64, 180)),
                                   ("joycon_right", "joycon-right.png", (195, 543), (65, 180)),
                                   ("pro", "pro-transparent.png", (635, 446), (225, 158))):
        items += [(name, photo(file, *big)), (name + "_small", photo(file, *small))]
    masks = {name: make() for name, make in GLYPHS.items()}
    for size in GLYPH_SIZES:
        items += [(f"glyph_{name}_{size}", glyph(mask, size)) for name, mask in masks.items()]
    width, pad = 1024, 2
    x = y = shelf = 0
    places = []
    for name, im in sorted(items, key=lambda it: (-it[1].height, it[0])):
        if x + im.width + pad > width:
            x, y, shelf = 0, y + shelf + pad, 0
        places.append((name, im, x, y))
        x, shelf = x + im.width + pad, max(shelf, im.height)
    height = (y + shelf + 3) // 4 * 4
    sheet = Image.new("RGBA", (width, height), (255, 255, 255, 0))
    for name, im, px, py in places:
        sheet.paste(im, (px, py))
    sheet.save(os.path.join(ART, "controls_atlas.png"), optimize=True)
    with open(os.path.join(ART, "controls_atlas.inc"), "w", encoding="utf-8", newline="\n") as out:
        out.write("// Made by tools/make_controls_atlas.py (do not edit): name, x, y, width, height in controls_atlas.png.\n")
        for name, im, px, py in sorted(places, key=lambda p: p[0]):
            out.write(f'{{"{name}", {px}, {py}, {im.width}, {im.height}}},\n')
    print("controls_atlas.png", sheet.size, len(places), "pictures")


def icon():
    folder = os.path.join(ROOT, "tools", "switch", "icon")
    im = Image.open(os.path.join(folder, "burnout_icon_source.png")).convert("RGBA")
    # An NRO's icon is a 256 x 256 JPEG without transparency: the corners outside the rounded square take its own
    # background colour, so the picture stays as supplied.
    ground = im.getpixel((im.width // 2, 4))[:3]
    big = im.convert("RGBa").resize((256, 256), Image.LANCZOS).convert("RGBA")
    flat = Image.new("RGB", (256, 256), ground)
    flat.paste(big, (0, 0), big)
    flat.save(os.path.join(folder, "burnout_icon.jpg"), quality=95, subsampling=0, optimize=True)
    print("burnout_icon.jpg 256 x 256, ground", ground, os.path.getsize(os.path.join(folder, "burnout_icon.jpg")), "bytes")


if __name__ == "__main__":
    icon() if "--icon" in sys.argv[1:] else atlas()
