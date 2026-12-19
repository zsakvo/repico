"""Run from pico-next. No live network or device access."""
from pathlib import Path
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib


def chunk(name, data):
    return struct.pack(">I",len(data))+name+data+struct.pack(">I",zlib.crc32(name+data))


with tempfile.TemporaryDirectory(dir="build") as tmp:
    root = Path(tmp)
    (root/"books").mkdir()
    for i in range(11):
        (root/f"books/标题.{i:02}.txt").write_text("章节示例\n")
    header = struct.pack(">IIBBBBB",2,2,8,0,0,0,0)
    image = root/"sample.png"
    image.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",header)
                      +chunk(b"IDAT",zlib.compress(bytes([0,128,63,0,21,184])))+chunk(b"IEND",b""))
    json = Path("lumi/managed_components/espressif__cjson/cJSON")
    sources = [p for folder in ("runtime","runtime/vendor","platform","reader","ui")
               for p in Path(folder).glob("*.c")]
    flags = (["pkg-config","--cflags","--libs","freetype2"] if shutil.which("pkg-config")
             else ["/opt/homebrew/opt/freetype/bin/freetype-config","--cflags","--libs"])
    ft = shlex.split(subprocess.check_output(flags,text=True))
    crypto = [] if sys.platform=="darwin" else ["-lcrypto"]
    out = root/"test"
    subprocess.run(["cc","-include","stddef.h","-std=gnu11","-g","-O1","-fsanitize=address,undefined",
                    "-Iplatform","-Iui","-Ireader","-Ispec","-Iruntime","-Iruntime/vendor","-Imain",
                    "-I"+str(json),"-I.","-Ifactory/components/read_pico_search/include",
                    "tests/sdk_services.c","main/app_publish.c","main/app_account.c",json/"cJSON.c",*sources,
                    "factory/components/read_pico_search/read_pico_search.c",*ft,*crypto,"-lm","-o",out],
                   check=True)
    subprocess.run([out,root,image],check=True)
    assert (root/".pico-next/trash/fonts/PicoNext/Reader.ttf").read_bytes()==Path("main/pico_core.ttf").read_bytes()
    assert not (root/"fonts/PicoNext/Reader.ttf").exists()
    assert (root/"books/PicoNext/sample.txt").read_text()=="章节示例\n"
    assert not list((root/".pico-next").glob("asset-*"))
