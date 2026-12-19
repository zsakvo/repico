"""Actual raster cache test. No external images or packages required."""
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile
import zlib
from image import png

out=Path("build/cover-cache")
out.mkdir(parents=True,exist_ok=True)
def chunk(tag,data):
    return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))

def sample(seed):
    w,h=640,960
    base=bytes((x*seed+x//3)%256 for x in range(2*w))
    pixels=b"".join(b"\x00"+base[y%w:y%w+w] for y in range(h))
    return (b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,0,0,0,0))
            +chunk(b"IDAT",zlib.compress(pixels,3))+chunk(b"IEND",b""))

with tempfile.TemporaryDirectory(dir=out) as tmp:
    root=Path(tmp)
    paths=[]
    for i, data in enumerate([sample(3),png(20,10,True),png(1,1),png(1,1),
                              *[sample(i+1) for i in range(9)]]):
        path=root/f"{i}.png"
        if i==3:
            data=data[:33]+chunk(b"IDAT",zlib.compress(b"\x00\x01"))+chunk(b"IEND",b"")
        path.write_bytes(data)
        paths.append(path)
    print("Source sizes", [p.stat().st_size for p in paths[4:]],flush=True)
    ft=shlex.split(subprocess.check_output(
        "command -v pkg-config >/dev/null && pkg-config --cflags --libs freetype2 || /opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs",
        shell=True,text=True))
    for flags in (["-fsanitize=address,undefined","-g","-O1"],["-O2","-DDISABLE_COVER_CACHE"],["-O2"]):
        print("Flags",*flags,flush=True)
        subprocess.run(["cc","-std=gnu11",*flags,"-Iplatform","-Iui","-Ireader","-Ispec","-I.",
                        "tests/cover_cache.c","platform/raster.c","platform/image.c",
                        *Path("reader").glob("*.c"), *ft,"-lm","-o",root/"test"],check=True)
        paths[2].write_bytes(png(1,1))
        paths[3].write_bytes(png(1,1)[:33]+chunk(b"IDAT",zlib.compress(b"\x00\x01"))+chunk(b"IEND",b""))
        subprocess.run([root/"test",*paths],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
