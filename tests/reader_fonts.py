"""Independent two-chapter EPUB fixtures. No remote CSS or font accesses."""
from zipfile import ZipFile, ZIP_DEFLATED

CSS = '''/* first face is decoration only */
@font-face {font-family: Title; src:url(../fonts/title.ttf)}
h1 { font-family: Title }
@font-face { font-family: "书内 正文"; font-style: normal; font-weight:400;
 src: url('../fonts/reading%20face.ttf') format("truetype"); }
body {font-family: '书内 正文', serif; line-height: 1.6}'''
LINK = '<link rel="stylesheet" href="../css/main.css" />'


def font_book(path, font_bytes, *, sheet=CSS, link=LINK, encrypted=False,
              mimetype='font/ttf', extension='ttf', attrs=''):
    with ZipFile(path, 'w', compression=ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml', '<container><rootfile full-path="EPUB/package.opf"/></container>')
        if encrypted:
            z.writestr('META-INF/encryption.xml', '<encryption/>')
        z.writestr('EPUB/package.opf', f'''<package><metadata><dc:title>试读</dc:title></metadata>
        <manifest>
         <item id="a" href="text/a.xhtml" media-type="application/xhtml+xml"/>
         <item id="b" href="text/b.xhtml" media-type="application/xhtml+xml"/>
         <item id="css" href="css/main.css" media-type="text/css"/>
         <item id="first" href="fonts/title.ttf" media-type="font/ttf"/>
         <item id="chosen" href="fonts/reading%20face.{extension}" media-type="{mimetype}"/>
        </manifest><spine><itemref idref="a"/><itemref idref="b"/></spine></package>''')
        z.writestr('EPUB/css/main.css', sheet)
        z.writestr('EPUB/fonts/title.ttf', b'invalid')
        z.writestr('EPUB/fonts/reading face.'+extension, font_bytes)
        for letter, head in [('a', LINK), ('b', link)]:
            z.writestr(f'EPUB/text/{letter}.xhtml',
                       f'<html><head>{head}</head><body {attrs}><p>{letter} 清风明月。</p></body></html>')


def font_cases(root):
    project = root.parents[1]
    face = (project/'spec/assets/google-sans-flex-clock.ttf').read_bytes()
    font_book(root/'font-good.epub', face)
    core = project/'main/pico_core.ttf'
    large = core.read_bytes() if core.is_file() else face+bytes(2*1024*1024)
    font_book(root/'font-cancel.epub', large)
    font_book(root/'font-plain.epub', face, sheet=CSS.replace('body {', 'p {'))
    # The generic FreeType dependency includes a CFF2 OTF fixture after IDF setup.
    otf = project/'lumi/managed_components/espressif__freetype/freetype/tests/data/varc-static-cff2.otf'
    if otf.exists():
        font_book(root/'font-otf.epub', otf.read_bytes(), mimetype='font/otf', extension='otf',
                  sheet=CSS.replace('face.ttf', 'face.otf').replace('truetype', 'opentype'))
    for name, opts in {
        'no-link': dict(link=''),
        'foreign-link': dict(link=LINK.replace('../css/', 'https://example.invalid/')),
        'stylesheet': dict(link=LINK+'<style>body{font-family:Other}</style>'),
        'disabled': dict(link=LINK.replace('rel=', 'disabled="disabled" rel=')),
        'weight': dict(sheet=CSS+'body{font-weight:bold}'),
        'inline': dict(attrs='style="font-family: Different"'),
        'encrypted': dict(encrypted=True),
        'wrong-mime': dict(mimetype='application/octet-stream'),
        'missing': dict(sheet=CSS.split('body {')[0]),
        'other': dict(sheet=CSS.replace("'书内 正文'", "'NotDeclared'")),
        'conflict': dict(sheet=CSS+'p{font-family: Other}'),
        'duplicate': dict(sheet=CSS+CSS),
        'mixed': dict(sheet=CSS+'@media print {body{font-family: Other}}'),
        'import': dict(sheet='@import "sub.css";'+CSS),
        'bold': dict(sheet=CSS.replace('weight:400', 'weight:bold')),
        'network': dict(sheet=CSS.replace('../fonts/', 'https://example.invalid/')),
        'escape': dict(sheet=CSS.replace('../fonts/', '../../../EPUB/fonts/')),
        'encoded': dict(sheet=CSS.replace('../fonts/', '%2fEPUB/fonts/')),
        'format': dict(sheet=CSS.replace('truetype', 'woff2')),
        'large-css': dict(sheet=CSS+' '*65536),
        'bad-css': dict(sheet=CSS+'\0@import'),
    }.items():
        font_book(root/f'font-{name}.epub', face, **opts)
    font_book(root/'font-invalid.epub', b'\0'*200)
    font_book(root/'font-checksum.epub', face[:-1]+bytes([face[-1]^1]))
    font_book(root/'font-truncated.epub', face[:100])
    font_book(root/'font-huge.epub', face+bytes(8*1024*1024))
    # Keep the whole-file checksum but point a table beyond the end.
    malformed = bytearray(face)
    malformed[16:20] = ((int.from_bytes(face[16:20], 'big')-65536)&0xffffffff).to_bytes(4,'big')
    malformed[20:24] = (int.from_bytes(face[20:24], 'big')+65536).to_bytes(4,'big')
    font_book(root/'font-bounds.epub', malformed)
