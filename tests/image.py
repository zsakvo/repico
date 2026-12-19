"""Exercise the product image decoder and catalog without a device."""
from pathlib import Path
import base64
import os
import struct
import subprocess
import tempfile
import random
import shutil
import zlib

ROOT = Path(__file__).resolve().parents[1]


def bitmap(w, h, bits=24, compression=0):
    width = (w*bits+31)//32*4
    size = width*h
    palette = bytes([0,0,0,0,255,255,255,0]) if bits == 1 else b''
    start = 54+len(palette)
    header = struct.pack('<2sIII', b'BM', start+size, 0, start)
    header += struct.pack('<IiiHH6I', 40, w, h, 1, bits, compression, size, 0, 0, 0, 0)
    if bits == 1:
        return header+palette+b'\xaa\0\0\0'*h
    row = bytes([0,0,0,85,85,85,170,170,170,255,255,255])
    return header+(row*(width//len(row)+1))[:width]*h


def multibit(bits, top_down, dib=40):
    """5x3 pattern checks bit order, row padding, RGB555 and palette ordering."""
    colors = [(255,0,0), (0,255,0), (0,0,255), (255,255,255)]
    count = min(1 << bits,4) if bits <= 8 else 0
    palette = b''.join(bytes((b,g,r,0)) for r,g,b in colors[:count])
    rows = []
    for y in range(3):
        row = bytearray((5*bits+31)//32*4)
        for x in range(5):
            index = (x+y)%(count or 4)
            r,g,b = colors[index]
            if bits<=8:
                row[x*bits//8] |= index << (8-bits-x*bits%8)
            elif bits==16:
                struct.pack_into('<H',row,2*x,(r>>3)<<10 | (g>>3)<<5 | b>>3)
            else:
                row[x*(bits//8):x*(bits//8)+3] = bytes((b,g,r))
        rows.append(row)
    data = b''.join(rows if top_down else reversed(rows))
    offset = 14+dib+len(palette)
    header = struct.pack('<2sIII', b'BM', offset+len(data), 0, offset)
    header += struct.pack('<IiiHH6I',dib,5,-3 if top_down else 3,1,bits,0,0,0,0,count,0)
    return header+bytes(dib-40)+palette+data


def png(w,h,alpha=False,opacity=85):
    def chunk(tag,data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    row = (bytes((170,opacity)) if alpha else b'\xaa')*w
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,4 if alpha else 0,0,0,0))
           +chunk(b'IDAT', zlib.compress((b'\x00'+row)*h))+chunk(b'IEND',b''))


def sampled_png(w,h,random_pixels):
    """Match large 8-bit RGBA EPUB pictures. Split compressed data between chunks."""
    def chunk(tag,data):
        return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))
    rng=random.Random(83)
    rows=[]
    for i in range(h):
        row=b"\x00"+b"\xaa\xaa\xaa\x55"*(w-random_pixels)+rng.randbytes(4*random_pixels)
        rows.append(row)
    rgba=struct.pack(">IIBBBBB",w,h,8,6,0,0,0)
    image=zlib.compress(b"".join(rows),1)
    chunks=(chunk(b"IDAT",image[i:i+7319]) for i in range(0,len(image),7319))
    return b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",rgba)+b"".join(chunks)+chunk(b"IEND",b"")


def fixtures(root):
    for bits in [1,4,8,16,24,32]:
        for top_down in (True,False):
            (root/f'pattern-{bits}-{int(top_down)}.bmp').write_bytes(multibit(bits,top_down,124 if top_down else 40))
    for name,offset,value in [('file-length',2,999),('offset',10,0xffffffff),('short-header',14,12),
                              ('negative-width',18,0xffffffff),('negative-height',22,0x80000000),
                              ('zero-height',22,0),('planes',26,8<<16|2),('bpp',26,12<<16|1),
                              ('pixel-length',34,0xffffffff),('palette',46,257),('truncated-palette',10,55)]:
        damaged = bytearray(multibit(8,True))
        struct.pack_into('<I',damaged,offset,value)
        (root/f'{name}.bmp').write_bytes(damaged)
    damaged = bytearray(multibit(8,True))
    damaged[-24] = 4
    (root/'color-index.bmp').write_bytes(damaged)
    (root/'wide.bmp').write_bytes(bitmap(4,2))
    (root/'small.bmp').write_bytes(bitmap(3,2))
    (root/'one-bit.bmp').write_bytes(bitmap(8,2,1))
    (root/'bad.bmp').write_bytes(bitmap(4,2)[:-1])
    (root/'compressed.bmp').write_bytes(bitmap(4,2,24,1))
    (root/'maximum.bmp').write_bytes(bitmap(2000,1000))
    (root/'large.bmp').write_bytes(bitmap(2001,1000))
    (root/'axis.bmp').write_bytes(bitmap(4097,1))
    (root/'longest.bmp').write_bytes(bitmap(4096,32,32))
    (root/'maximum.png').write_bytes(png(2000,1000))
    (root/'axis.png').write_bytes(png(1,4097))
    (root/'line.png').write_bytes(png(4096,1))
    large=sampled_png(1080,2400,480)
    assert 4*1024**2<len(large)<6*1024**2
    (root/"title.png").write_bytes(large)
    (root/"broken.png").write_bytes(large[:-12])
    (root/"cover.png").write_bytes(sampled_png(1350,1800,180))
    if shutil.which("cjpeg"):
        row=b"\x00\x00\x00"*675+b"\xff\xff\xff"*675
        sample=b"P6\n1350 1800\n255\n"+row*1800
        subprocess.run(["cjpeg","-restart","8B","-outfile",root/"cover.jpg"],input=sample,check=True)
    (root/'single.png').write_bytes(png(1,1))
    (root/'alpha.png').write_bytes(png(2,3,True))
    (root/'clear.png').write_bytes(png(2,3,True,0))
    (root/'tall.png').write_bytes(png(2,4))
    (root/'bad.png').write_bytes(png(2,4)[:40])
    # libjpeg cjpeg -grayscale -optimize -quality 95, same 4x2 test gradient.
    (root/'wide.jpg').write_bytes(base64.b64decode(
        '/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAIBAQEBAQIBAQECAgICAgQDAgICAgUEBAMEBgUGBgYFBgYGBwkIBgcJBwYGCAsICQoKCgoKBggLDAsKDAkKCgr/wAALCAACAAQBAREA/8QAFAABAAAAAAAAAAAAAAAAAAAACP/EABoQAAAHAAAAAAAAAAAAAAAAAAADBwo5grP/2gAIAQEAAD8AfrZKIRO75Ej/2Q=='))
    (root/'sd/covers').mkdir(parents=True)
    (root/'sd/books').mkdir(parents=True)
    (root/'sd/books/book.txt').write_text("第一章\n清晨。")
    (root/'sd/covers/book.BmP').write_bytes(bitmap(4,2))


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(dir=ROOT/'tests',prefix='image-') as work:
        root=Path(work)
        fixtures(root)
        for flags in (['-O1','-g','-fno-omit-frame-pointer','-fsanitize=address,undefined'],['-O2']):
            subprocess.run([os.getenv('CC','cc'),'-std=gnu11','-Wall','-Wextra','-Werror',*flags,
                '-Iplatform','-Ireader','-Iruntime','-Ispec','-Iui','tests/image.c','platform/catalog.c',
                *sorted((ROOT/'reader').glob('*.c')),'-o',root/'check'],cwd=ROOT,check=True)
            subprocess.run([root/'check'],cwd=root,env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1'},
                           check=True,timeout=60)
