"""Regression tests for rasterizer, CSS buckets, layout UTF-8, PNG filters, and buffered transcoding."""
from pathlib import Path
import os, struct, subprocess, tempfile, zlib

ROOT = Path(__file__).resolve().parents[1]


def make_png(w, h, filters=True):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    def paeth(a, b, c):
        p = a + b - c
        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        if pa <= pb and pa <= pc:
            return a
        return b if pb <= pc else c

    raw_rows = []
    for y in range(h):
        row = bytearray(w * 4)
        for x in range(w):
            v = (x * 7 + y * 13) & 255
            row[x * 4] = v
            row[x * 4 + 1] = v
            row[x * 4 + 2] = v
            row[x * 4 + 3] = 255
        raw_rows.append(bytes(row))

    encoded = bytearray()
    prev = bytes(w * 4)
    for y, row in enumerate(raw_rows):
        ftype = (y % 5) if filters else 0
        encoded.append(ftype)
        if ftype == 0:
            encoded.extend(row)
        elif ftype == 1:
            for i, b in enumerate(row):
                encoded.append((b - (row[i - 4] if i >= 4 else 0)) & 255)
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


def main():
    with tempfile.TemporaryDirectory(dir=ROOT / "tests", prefix="reg-") as tmp:
        work = Path(tmp)
        (work / "cache_edge").mkdir()
        even_png = work / "even.png"
        odd_png = work / "odd.png"
        filter_png = work / "filter.png"
        gbk_txt = work / "gbk.txt"
        u16_txt = work / "u16.txt"

        even_png.write_bytes(make_png(64, 80, filters=False))
        odd_png.write_bytes(make_png(65, 80, filters=False))
        filter_png.write_bytes(make_png(500, 400, filters=True))

        text = "".join(
            f"第{ch}章 测试章节\n" + ("山路曲折，风吹过松林，树旁的少年望见了一行大雁。\n" * 60)
            for ch in range(1, 6)
        )
        gbk_txt.write_bytes(text.encode("gb18030"))
        u16_txt.write_bytes(b"\xff\xfe" + text.encode("utf-16-le"))

        ft = subprocess.check_output(
            "command -v pkg-config >/dev/null && pkg-config --cflags --libs freetype2 "
            "|| /opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs",
            shell=True, text=True).split()

        for flags in (["-O1", "-g", "-fsanitize=address,undefined"], ["-O2"]):
            exe = work / "perf_regress"
            cmd = [
                os.getenv("CC", "cc"), "-std=gnu11", "-Wall", "-Wextra", "-Werror", *flags,
                "-include", "stddef.h", "-Iplatform", "-Iui", "-Ireader", "-Ispec", "-I.",
                "tests/perf_regress.c", "platform/raster.c", "platform/image.c",
                *map(str, sorted((ROOT / "reader").glob("*.c"))),
                *ft, "-lm", "-o", str(exe),
            ]
            subprocess.run(cmd, cwd=ROOT, check=True)
            subprocess.run(
                [str(exe), str(even_png), str(odd_png), str(filter_png), str(gbk_txt), str(u16_txt), str(work)],
                cwd=ROOT, check=True, env={**os.environ, "UBSAN_OPTIONS": "halt_on_error=1"},
            )


if __name__ == "__main__":
    main()
