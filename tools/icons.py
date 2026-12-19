"""Build the original Pico line symbols as packed 48x48 alpha masks."""
import argparse
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1] / "spec/assets"
PACK = ROOT / "public/icons.bin"
S = 8


def symbol(name):
    mask = Image.new("L", (24 * S, 24 * S))
    pen = ImageDraw.Draw(mask)
    width = 13

    def pt(x, y):
        return (round(x * S), round(y * S))

    def rect(x, y, end_x, end_y, radius=1, solid=False):
        pen.rounded_rectangle([pt(x, y), pt(end_x, end_y)], radius * S,
                              fill=255 if solid else None, outline=255, width=width)

    def dot(x, y, r=1, solid=True):
        pen.ellipse([pt(x-r, y-r), pt(x+r, y+r)], outline=255,
                    fill=255 if solid else None, width=width)

    def line(*points):
        pen.line([pt(*p) for p in points], 255, width, joint="curve")
        for x, y in points:
            dot(x, y, .75)

    def arc(x, y, r, start, end):
        pen.arc([pt(x-r, y-r), pt(x+r, y+r)], start, end, 255, width)

    def letter():
        line((5, 19), (11, 4), (13, 4), (19, 19))
        line((7, 14), (17, 14))

    if name in ("apps", "tiles"):
        for x, y in ((3, 3), (14, 3), (3, 14), (14, 14)):
            rect(x, y, x+7, y+7, 2, name == "tiles" and x == y)
    elif name in ("back", "chevron_left", "chevron_right"):
        tip, end = (15, 9) if name == "chevron_right" else (9, 15)
        height = 8 if name == "back" else 6
        line((end, 12-height), (tip, 12), (end, 12+height))
    elif name == "battery":
        rect(2, 6, 20, 18, 3)
        rect(5, 9, 14, 15, 1, True)
        line((22, 10), (22, 14))
    elif name in ("bluetooth", "bt_off"):
        line((5, 6), (18, 16), (11, 22), (11, 2), (18, 8), (5, 18))
        if name == "bt_off":
            line((3, 2), (21, 22))
    elif name in ("book", "weread"):
        line((12, 6), (7, 4), (2, 4), (2, 18), (7, 18), (12, 20),
             (17, 18), (22, 18), (22, 4), (17, 4), (12, 6), (12, 20))
        if name == "weread":
            line((6, 9), (8, 10))
            line((16, 10), (18, 9))
    elif name == "bookmark":
        line((5, 3), (19, 3), (19, 21), (12, 16), (5, 21), (5, 3))
    elif name == "check":
        line((3, 12), (9, 18), (21, 5))
    elif name in ("clock", "info"):
        dot(12, 12, 10, False)
        if name == "clock":
            line((12, 6), (12, 12), (17, 15))
        else:
            dot(12, 8)
            line((12, 12), (12, 17))
    elif name == "display":
        rect(2, 4, 22, 17, 3)
        line((12, 17), (12, 21))
        line((7, 21), (17, 21))
    elif name == "files":
        line((2, 8), (2, 4), (9, 4), (12, 7), (22, 7), (22, 20), (2, 20), (2, 8))
        line((2, 10), (22, 10))
    elif name in ("font", "download_font"):
        letter()
        if name == "download_font":
            line((20, 3), (20, 9))
            line((18, 7), (20, 9), (22, 7))
    elif name in ("gallery", "covers"):
        rect(3, 3, 21, 21, 3)
        dot(8, 8, 1.8)
        line((4, 18), (9, 13), (12, 16), (17, 10), (20, 13))
        if name == "covers":
            line((6, 4), (6, 20))
    elif name == "list":
        for y in (5, 12, 19):
            dot(4, y)
            line((9, y), (21, y))
    elif name == "lock":
        rect(4, 9, 20, 21, 3)
        arc(12, 8, 5, 180, 360)
        line((12, 14), (12, 16))
    elif name == "more":
        for x in (5, 12, 19):
            dot(x, 12, 1.5)
    elif name in ("plus", "minus"):
        line((4, 12), (20, 12))
        if name == "plus":
            line((12, 4), (12, 20))
    elif name == "search":
        dot(10, 10, 8, False)
        line((16, 16), (21, 21))
    elif name in ("settings", "style"):
        for y, x in ((5, 9), (12, 16), (19, 8)):
            line((3, y), (x-2, y))
            line((x+2, y), (21, y))
            dot(x, y, 2.6, name == "style")
    elif name == "sleep":
        arc(12, 12, 10, 12, 261)
        arc(19, 5, 10, 73, 196)
    elif name == "transfer":
        line((3, 8), (20, 8), (16, 4))
        line((21, 16), (4, 16), (8, 20))
    elif name == "wifi":
        for r in (15, 10, 5):
            arc(12, 20, r, 226, 314)
        dot(12, 20, 1.3)
    elif name == "refresh":
        arc(12, 12, 9, 18, 170)
        arc(12, 12, 9, 198, 350)
        line((4, 18), (3, 13), (8, 14))
        line((20, 6), (21, 11), (16, 10))
    elif name == "keyboard":
        rect(2, 5, 22, 19, 2)
        for x in (6, 10, 14, 18):
            dot(x, 9, .8)
            dot(x, 12, .8)
        line((9, 16), (15, 16))
    elif name in ("eye", "eye_off"):
        line((2, 12), (6, 7), (12, 5), (18, 7), (22, 12),
             (18, 17), (12, 19), (6, 17), (2, 12))
        dot(12, 12, 3.5, False)
        if name == "eye_off":
            line((3, 3), (21, 21))
    elif name == "calendar":
        rect(3, 5, 21, 21, 3)
        line((3, 10), (21, 10))
        for x in (8, 16):
            line((x, 3), (x, 7))
        dot(9, 15, 1.5)
    elif name == "erase":
        line((2, 12), (8, 5), (22, 5), (22, 19), (8, 19), (2, 12))
        line((12, 9), (18, 15))
        line((12, 15), (18, 9))
    elif name == "hand":
        line((9, 13), (9, 4), (11, 3), (12, 4), (12, 10), (18, 10),
             (21, 12), (20, 19), (17, 22), (10, 22), (3, 14), (5, 12), (9, 15))
    elif name == "gomoku":
        for x in (6, 12, 18):
            line((x, 3), (x, 21))
            line((3, x), (21, x))
        dot(6, 6, 3.3)
        dot(18, 18, 3.3)
    elif name == "hello":
        line((2, 12), (6, 12), (9, 5), (13, 19), (16, 12), (22, 12))
    else:
        raise ValueError(f"Unknown symbol {name}")
    return mask.resize((48, 48), Image.Resampling.LANCZOS)


def build():
    names = (ROOT / "icon-names.txt").read_text().splitlines()
    if not names or len(set(names)) != len(names):
        raise ValueError("Expected unique symbol names")
    out = bytearray()
    for name in names:
        pixels = symbol(name).tobytes()
        if max(pixels) < 240:
            raise ValueError(f"Empty symbol {name}")
        out.extend((a & 240) | (b >> 4) for a, b in zip(pixels[::2], pixels[1::2]))
    return out


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    options = parser.parse_args()
    data = build()
    if options.check:
        if PACK.read_bytes() != data:
            raise SystemExit("Public symbols need regeneration")
    else:
        PACK.parent.mkdir(exist_ok=True)
        PACK.write_bytes(data)
    print(f"{len(data) // 1152} symbols, {len(data)} bytes")
