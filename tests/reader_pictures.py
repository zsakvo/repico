"""Generate EPUB 2, EPUB 3 and guide-reference illustrations for host tests."""
import struct
import zlib
from zipfile import ZipFile, ZIP_DEFLATED


def png(w=4, h=2):
    def chunk(tag, content):
        return struct.pack('>I', len(content)) + tag + content + struct.pack('>I', zlib.crc32(tag+content))
    header = struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header)
            + chunk(b'IDAT', zlib.compress(b'\x00\x11\x33\x66\x99'*2)) + chunk(b'IEND', b''))


def picture_cases(root):
    for kind in ['v2', 'v3', 'guide', 'invalid', 'oversized', 'unsafe']:
        meta = '<meta name="cover" content="front"/>' if kind == 'v2' else ''
        prop = '' if kind in ('v2', 'guide') else 'properties="cover-image"'
        guide = '<guide><reference type="cover" href="text/title.xhtml"/></guide>' if kind == 'guide' else ''
        source = "../../../other.png" if kind == 'unsafe' else 'images/portrait.png'
        image = png()
        if kind == 'invalid':
            image = b'not a valid PNG'
        if kind == 'oversized':
            image = png(4097, 4097)
        with ZipFile(root / (kind+'.epub'), 'w', compression=ZIP_DEFLATED) as z:
            z.writestr('META-INF/container.xml','<container><rootfile full-path="Book/book.opf"/></container>')
            z.writestr('Book/book.opf',f'''<package><metadata>{meta}</metadata><manifest>
                      <item id="front" href="{source}" media-type="image/png" {prop}/>
                      <item id="chapter" href="text/content.xhtml" media-type="application/xhtml+xml"/>
                      </manifest><spine><itemref idref="chapter"/></spine>{guide}</package>''')
            z.writestr('Book/text/title.xhtml','<html><body><svg><image xlink:href="../images/portrait.png"/></svg></body></html>')
            z.writestr('Book/text/content.xhtml',f'''<html><body><p>第一段</p><img src="../{source}" alt="树下"/>
                      <p>第二段</p><img src="unknown.png" alt="缺失"/>
                      <img src="../{source}" title="山间"/><p>终点</p></body></html>''')
            z.writestr('Book/images/portrait.png', image)
