"""Reproducible host C performance benchmarks with exact output hash checks."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
import os, struct, subprocess, tempfile, zlib

ROOT = Path(__file__).resolve().parents[1]


def make_png(w, h, filters=True):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    raw_rows = []
    for y in range(h):
        row = bytearray(w * 4)
        for x in range(w):
            v = (x * 7 + y * 13) & 255
            row[x * 4] = v
            row[x * 4 + 1] = (v + 40) & 255
            row[x * 4 + 2] = (v + 90) & 255
            row[x * 4 + 3] = 255
        raw_rows.append(bytes(row))

    def paeth(a, b, c):
        p = a + b - c
        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        if pa <= pb and pa <= pc:
            return a
        return b if pb <= pc else c

    encoded = bytearray()
    prev = bytes(w * 4)
    for y, row in enumerate(raw_rows):
        ftype = (y % 5) if filters else 0
        encoded.append(ftype)
        if ftype == 0:
            encoded.extend(row)
        elif ftype == 1:
            for i, b in enumerate(row):
                a = row[i - 4] if i >= 4 else 0
                encoded.append((b - a) & 255)
        elif ftype == 2:
            for i, b in enumerate(row):
                encoded.append((b - prev[i]) & 255)
        elif ftype == 3:
            for i, b in enumerate(row):
                a = row[i - 4] if i >= 4 else 0
                encoded.append((b - ((a + prev[i]) >> 1)) & 255)
        else:
            for i, b in enumerate(row):
                a = row[i - 4] if i >= 4 else 0
                c = prev[i - 4] if i >= 4 else 0
                encoded.append((b - paeth(a, prev[i], c)) & 255)
        prev = row
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(encoded), 1)) + chunk(b"IEND", b"")


def make_epub(path):
    css_rules = [
        "html,body{padding:.5em;margin:0}",
        "p{text-indent:2em;line-height:135%;text-align:justify}",
        "h2.title{text-align:center;text-indent:0;font-size:1.25em;margin:1em 0}",
        "div.sec > p.lead{text-indent:0;font-weight:bold}",
    ]
    for i in range(180):
        css_rules.append(f".s{i}{{margin-top:.2em}} div.w{i%12} p.k{i%20}{{color:#333}}")
    css = "\n".join(css_rules)
    para = "山路曲折，风吹过松林，树旁的少年望见了一行大雁飞向远山。清晨雾气未散，竹林深处传来一阵清脆的鸟鸣声，石阶上凝结着露珠。"
    with ZipFile(path, "w", compression=ZIP_DEFLATED) as z:
        z.writestr("META-INF/container.xml", '<rootfile full-path="p.opf"/>')
        z.writestr("style/main.css", css)
        items, spine = [], []
        for ch in range(10):
            body = [f'<div class="sec w{ch}"><h2 class="title">第{ch+1}章 山水之间</h2>']
            for p in range(65):
                cls = "lead" if p == 0 else f"s{p%180} k{p%20}"
                body.append(f'<p class="{cls}">{para}</p>')
            body.append("</div>")
            z.writestr(f"chap/{ch}.xhtml",
                       f'<html><head><link href="../style/main.css" rel="stylesheet"/></head><body>{"".join(body)}</body></html>')
            items.append(f'<item id="c{ch}" href="chap/{ch}.xhtml"/>')
            spine.append(f'<itemref idref="c{ch}"/>')
        z.writestr("p.opf", "<package><manifest>" + "".join(items) + "</manifest><spine>" + "".join(spine) + "</spine></package>")


def make_gbk_txt(path):
    para = ("山路曲折，风吹过松林，树旁的少年望见了一行大雁。窗外细雨绵绵，翻开书页细细品读。\n").encode("gb18030")
    out = bytearray()
    for ch in range(1, 41):
        out.extend(f"第{ch}章 远行之路\n".encode("gb18030"))
        out.extend(para * 120)
    path.write_bytes(bytes(out))


def make_catalog_dir(sd):
    (sd / "books").mkdir(parents=True)
    (sd / "covers").mkdir(parents=True)
    for i in range(200):
        (sd / "books" / f"novel_{i:03d}.txt").write_text("第一章\n内容。", encoding="utf-8")
        (sd / "covers" / f"novel_{i:03d}.png").write_bytes(b"\x89PNG\r\n\x1a\n")


def main():
    with tempfile.TemporaryDirectory(dir=ROOT / "tests", prefix="perf-") as tmp:
        work = Path(tmp)
        (work / "cache_epub").mkdir()
        (work / "cache_txt").mkdir()
        (work / ".pico-next").mkdir()
        thumb = work / ".pico-next" / "i0123456789abcdef012345678.img"
        large = work / "large.png"
        epub = work / "book.epub"
        gbk = work / "gbk.txt"
        thumb.write_bytes(make_png(164, 228, filters=False))
        large.write_bytes(make_png(1080, 1620, filters=True))
        make_epub(epub)
        make_gbk_txt(gbk)
        make_catalog_dir(work / "sd")

        # Build with -O2 using device_host-compatible flags
        ft = subprocess.check_output(
            "command -v pkg-config >/dev/null && pkg-config --cflags --libs freetype2 "
            "|| /opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs",
            shell=True, text=True).split()
        exe = work / "perf_bench"
        cjson = ROOT / "lumi/managed_components/espressif__cjson/cJSON"
        if not (cjson / "cJSON.c").exists():
            cjson = ROOT / "managed_components/espressif__cjson/cJSON"
        cmd = [
            os.getenv("CC", "cc"), "-std=gnu11", "-O2", "-include", "stddef.h",
            "-Iplatform", "-Iui", "-Ireader", "-Iruntime", "-Ispec", "-I.", f"-I{cjson}",
            "tests/perf_bench.c",
            "platform/raster.c", "platform/image.c", "platform/catalog.c",
            "runtime/manifest.c", str(cjson / "cJSON.c"),
            *map(str, sorted((ROOT / "reader").glob("*.c"))),
            *ft, "-lm", "-o", str(exe),
        ]
        subprocess.run(cmd, cwd=ROOT, check=True)
        subprocess.run([str(exe), str(thumb), str(large), str(epub), str(gbk), str(work)],
                       cwd=ROOT, check=True)


if __name__ == "__main__":
    main()
