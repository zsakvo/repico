# uv run --with fonttools==4.69.1 python tools/device_font.py
"""Rebuild the OFL internal recovery font from the approved source."""
import argparse
from pathlib import Path
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables._g_l_y_f import GlyphCoordinates
from fontTools.subset import Subsetter, Options
from fontTools.varLib.instancer import instantiateVariableFont


def delta_cost(a, b):
    """TrueType stores coordinate differences in zero, one or two bytes per axis."""
    x, y = abs(a[0] - b[0]), abs(a[1] - b[1])
    return (x != 0) + (x > 255) + (y != 0) + (y > 255)


def pack_contours(glyph):
    # Simple, unhinted contours are cyclic. Choose their start points jointly:
    # each implicitly closed edge replaces a delta from the previous contour.
    # Leave point order within each cycle, direction, and all coordinates intact.
    states = [(0, (0, 0), [])]
    start = 0
    for end in glyph.endPtsOfContours:
        points = glyph.coordinates[start:end+1]
        choices = []
        for i, point in enumerate(points):
            if not glyph.flags[start+i] & 1:
                continue
            cost, path = min((s + delta_cost(prev, point), path) for s, prev, path in states)
            choices.append((cost - delta_cost(points[i-1], point), points[i-1], path + [i]))
        if not choices:
            return
        states = choices
        start = end + 1
    order = []
    start = 0
    for end, i in zip(glyph.endPtsOfContours, min(states)[2]):
        order.extend(range(start+i, end+1))
        order.extend(range(start, start+i))
        start = end + 1
    glyph.coordinates = GlyphCoordinates(glyph.coordinates[i] for i in order)
    # OVERLAP_SIMPLE applies to the whole glyph and must stay on its first flag.
    overlap = glyph.flags[0] & 0x40
    glyph.flags[0] &= ~0x40
    glyph.flags = bytearray(glyph.flags[i] for i in order)
    glyph.flags[0] |= overlap


def compact(font):
    glyf = font['glyf']
    for name in glyf.keys():
        if glyf[name].numberOfContours > 0:
            pack_contours(glyf[name])
    # Trailing equal-width glyphs share a single advance width in hmtx.
    code = {name: cp for cp, name in font.getBestCmap().items()}
    metrics = font['hmtx'].metrics
    font.reorderGlyphs(sorted(font.getGlyphOrder(), key=lambda k:
                              (k != '.notdef', metrics[k][0] == 1000, code.get(k, 0))))


root = Path(__file__).resolve().parents[1]
chars = set(range(32, 127))
for a in range(161, 248):
    for b in range(161, 255):
        chars.update(map(ord, bytes((a, b)).decode("gb2312", errors="ignore")))
# Include reader labels and runtime messages, excluding vendor trees and generated tables.
for folder in ("main", "ui", "platform", "reader", "runtime"):
    for path in sorted((root / folder).iterdir()):
        if path.suffix in {".c", ".h", ".js"} and path.is_file():
            chars.update(map(ord, path.read_text(encoding="utf-8")))
font = TTFont(root / "spec/assets/ChillDuanSansVF.ttf", recalcTimestamp=False)
options = Options()
options.hinting = False
options.layout_features = []
options.name_IDs = [0, 13, 14]
subset = Subsetter(options=options)
subset.populate(unicodes=chars)
subset.subset(font)
instantiateVariableFont(font, {"wght": 450}, inplace=True)
for name_id, name in {1: "Pico Core", 2: "Regular", 3: "PicoCore-Regular-1",
                      4: "Pico Core Regular", 6: "PicoCore-Regular"}.items():
    font["name"].setName(name, name_id, 3, 1, 0x409)
parser = argparse.ArgumentParser()
parser.add_argument('--output', type=Path, default=root / 'main/pico_core.ttf')
parser.add_argument('--reference', type=Path, help='also save the original uncompressed outline ordering for tests')
args = parser.parse_args()
if args.reference:
    font.save(args.reference)
compact(font)
target = args.output
temp = target.with_suffix('.tmp')
font.save(temp)
temp.replace(target)
