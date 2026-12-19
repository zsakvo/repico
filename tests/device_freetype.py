"""Run from pico-next after IDF has populated managed_components.

uv run --offline --with fonttools==4.69.1 python tests/device_freetype.py
Requires native cmake, ninja and a C compiler. No device or system font access.
"""
from pathlib import Path
from struct import pack
import subprocess
import tempfile

from fontTools.colorLib.builder import buildCOLR, buildCPAL
from fontTools.fontBuilder import FontBuilder
from fontTools.pens.t2CharStringPen import T2CharStringPen
from fontTools.ttLib import TTCollection, TTFont, newTable
from fontTools.ttLib.tables.DefaultTable import DefaultTable

core = Path("main/pico_core.ttf")
clock = Path("spec/assets/google-sans-flex-clock.ttf")
variable = Path("spec/assets/ChillDuanSansVF.ttf")


def outline(path, cff2):
    builder = FontBuilder(unitsPerEm=1000, isTTF=False)
    names = [".notdef", "A", "B"]
    builder.setupGlyphOrder(names)
    builder.setupCharacterMap({ord(n): n for n in names[1:]})
    builder.setupHorizontalMetrics({n: (610, 10) for n in names})
    builder.setupHorizontalHeader(ascent=840, descent=-160)
    builder.setupNameTable({"familyName": "Example", "styleName": "Regular", "psName": "Example-Regular"})
    builder.setupOS2(sTypoAscender=840, sTypoDescender=-160, usWinAscent=840, usWinDescent=160)
    builder.setupPost()
    chars = {}
    for i, name in enumerate(names):
        pen = T2CharStringPen(None if cff2 else 610, None, CFF2=cff2)
        pen.moveTo((10, 0))
        pen.lineTo((300+i*50, 750))
        pen.lineTo((540, 0))
        pen.closePath()
        chars[name] = pen.getCharString()
    if cff2:
        builder.setupCFF2(chars)
    else:
        builder.setupCFF("Example-Regular", {}, chars, {})
    builder.save(path)


def fixtures(folder):
    collection = TTCollection()
    collection.fonts = [TTFont(f, recalcTimestamp=False) for f in (core, clock)]
    collection.save(folder/"example.ttc")
    collection.close()
    outline(folder/"cff.otf", False)
    outline(folder/"cff2.otf", True)

    # One 8x8 monochrome strike at 13ppem. EBLC index format 1, EBDT format 1.
    with TTFont(clock, recalcTimestamp=False) as tt:
        gid = tt.getGlyphID(tt.getBestCmap()[ord("0")])
        for name in ("EBLC", "EBDT"):
            tt[name] = DefaultTable(name)
        tt["EBDT"].data = pack(">I5B", 0x20000, 8, 8, 0, 8, 9) + bytes.fromhex("7e8141414141817e")
        line = pack(">bbB9b", 9, -4, 9, 1, 0, 0, 0, 0, 8, 0, 0, 0)
        tt["EBLC"].data = (pack(">6I", 0x20000, 1, 56, 24, 1, 0) + line*2 +
                           pack(">HH4B", gid, gid, 13, 13, 1, 1) +
                           pack(">HHI", gid, gid, 8) + pack(">HHIII", 1, 1, 4, 0, 13))
        tt.save(folder/"strike.ttf")

    with TTFont(clock, recalcTimestamp=False) as tt:
        color = tt.getBestCmap()[ord("1")]
        layer = tt.getBestCmap()[ord("2")]
        tt["CPAL"] = buildCPAL([[(0., 0., 1., 1.)]])
        tt["COLR"] = buildCOLR({color: [(layer, 0)]})
        gid = tt.getGlyphID(tt.getBestCmap()[ord("3")])
        svg = f'<svg xmlns="http://www.w3.org/2000/svg"><path id="glyph{gid}" d="M0 0 L1 0 L1 1 Z"/></svg>'
        tt["SVG "] = newTable("SVG ")
        tt["SVG "].docList = [(svg, gid, gid)]
        tt.save(folder/"layer.ttf")


project = """
cmake_minimum_required(VERSION 3.22)
project(FontTest C)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
foreach(lib IN ITEMS HVF HARFBUZZ BROTLI BZIP2 PNG ZLIB)
    set(FT_DISABLE_${lib} ON CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${root}/lumi/managed_components/espressif__freetype/freetype" ft)
if(TRIM)
    target_include_directories(freetype PRIVATE "${root}/main")
    target_compile_definitions(freetype PRIVATE FT_CONFIG_MODULES_H="pico_ft_modules.h")
endif()
add_executable(formats "${root}/tests/device_freetype.c")
file(GLOB books "${root}/reader/*.c")
add_executable(page "${root}/tests/device_glyph.c" "${root}/platform/raster.c"
                    "${root}/platform/image.c" ${books})
target_include_directories(page PRIVATE "${root}" "${root}/platform" "${root}/reader"
                                        "${root}/ui" "${root}/spec")
foreach(test IN ITEMS formats page)
    target_link_libraries(${test} PRIVATE freetype m)
    target_compile_options(${test} PRIVATE -UNDEBUG)
endforeach()
"""


def compare(folder, trim):
    build = folder/("trim" if trim else "base")
    subprocess.run(["cmake", "-S", folder, "-B", build, "-G", "Ninja",
                    "-DCMAKE_BUILD_TYPE=Release", f"-DTRIM={int(trim)}"],
                   stdout=subprocess.DEVNULL, check=True)
    result = subprocess.run(["cmake", "--build", build, "-j4"], stdout=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors="replace"))
    output = subprocess.check_output([build/"formats", str(int(trim)), folder/"strike.ttf",
                                      folder/"layer.ttf", core, variable, clock, folder/"example.ttc",
                                      folder/"cff.otf", folder/"cff2.otf"])
    subprocess.run([build/"page", build/"page.pgm"], check=True)
    return output, (build/"page.pgm").read_bytes()


with tempfile.TemporaryDirectory(prefix="font-", dir="tests") as temp:
    folder = Path(temp).relative_to(Path.cwd()) if Path(temp).is_absolute() else Path(temp)
    (folder/"CMakeLists.txt").write_text(project)
    fixtures(folder)
    baseline = compare(folder, False)
    trimmed = compare(folder, True)
    if baseline != trimmed:
        raise RuntimeError("FreeType glyph results or UI pixels changed")
    print(trimmed[0].decode(), end="")
    print("FreeType registration checks passed, matching UI pixels")
