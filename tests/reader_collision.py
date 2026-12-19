"""Generated conflict and locale regression cases for the reader-owned index."""
from zipfile import ZipFile, ZIP_STORED, ZIP_DEFLATED
import warnings
import zlib

CONTAINER = '<container><rootfile full-path="book.opf"/></container>'


def collisions(path, mode='normal'):
    a,b='670009b22c087272', 'a02552f76dbdf5fd'
    assert zlib.crc32(a.encode())==zlib.crc32(b.encode())
    manifest=f'''<item id="nav" href="nav.xhtml" properties="nav"/>
        <item id="{a}" href="{b}.xhtml"/>
        <item id="{a if mode=='ids' else b}" href="{a}.xhtml"/>'''
    if mode=='many':
        manifest+=''.join(f'<item id="extra{i}" href="{a}.xhtml"/>' for i in range(32766))
    with ZipFile(path,'w',compression=ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml',CONTAINER)
        z.writestr('book.opf',f'''<package><manifest>{manifest}</manifest><spine>
            <itemref idref="{a}"/><itemref idref="{b}"/></spine></package>''')
        z.writestr('nav.xhtml',f'''<nav epub:type="toc">
            <a href="{b}.xhtml#{a}">甲</a><a href="{b}.xhtml#{b}">乙</a>
            <a href="{a}.xhtml#{a}">丙</a><a href="{b}.xhtml#{a}">重复</a></nav>''')
        z.writestr(a+'.xhtml',f'<body><p id="{a}">三</p></body>')
        z.writestr(b+'.xhtml',f'<body><p id="{a}">一</p><p id="{b}">二</p></body>')
        if mode=='zip':
            with warnings.catch_warnings():
                warnings.simplefilter('ignore', UserWarning)
                z.writestr(b+'.xhtml','<body>重复路径</body>')
    if mode=='local':
        data=path.read_bytes()
        path.write_bytes(data.replace((b+'.xhtml').encode(),(a+'.xhtml').encode(),1))


def pad_before(s, prefix, boundary):
    # Place byte 0xA0 of 章 immediately after a stream boundary.
    return s+' '*(boundary-2-len((s+prefix).encode()))+prefix+'章'


def utf8(path, compression):
    with ZipFile(path,'w',compression=compression) as z:
        z.writestr('META-INF/container.xml',CONTAINER)
        opf=pad_before('<package><metadata>', '<dc:title>第1',32768)+' 访山</dc:title>'
        opf=pad_before(opf,'<dc:creator>文',65536)+'华</dc:creator></metadata>'
        opf+='<manifest><item id="nav" href="nav.xhtml" properties="nav"/>'
        opf+=''.join(f'<item id="i{i}" href="ch/{i}.xhtml"/>' for i in reversed(range(513)))
        opf+='</manifest><spine>'+''.join(f'<itemref idref="i{i}"/>' for i in range(513))
        z.writestr('book.opf',opf+'</spine></package>')
        links=pad_before('<nav epub:type="toc">','<li><a href="ch/0.xhtml">第1',32768)+' 访山</a></li>'
        links+=''.join(f'<li><a href="ch/{i}.xhtml">第{i+1}章 访山</a></li>' for i in range(1,513))
        z.writestr('nav.xhtml',links+'</nav>')
        z.writestr('ch/0.xhtml',pad_before('<html><body>','<p>第1',32768)+' 访山𠮷</p></body></html>')
        for i in range(1,513):
            z.writestr(f'ch/{i}.xhtml','<html><body>游山篇章，岁月漫长。</body></html>')


def fixtures(root):
    for mode in ['normal','ids','zip','many','local']:
        collisions(root/f'{mode}.epub',mode)
    utf8(root/'utf8-deflate.epub',ZIP_DEFLATED)
    utf8(root/'utf8-stored.epub',ZIP_STORED)
    with ZipFile(root/'oversize.epub','w') as z:
        for i in range(32769):
            z.writestr(str(i),b'x')
