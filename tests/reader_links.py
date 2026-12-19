"""Exercise internal links against real ZIP, layout and cache paths, in a temp folder."""
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_STORED, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]


def fixture(path, mode):
    lazy = mode == "lazy"
    docs = {
        'a.xhtml': '''
          <p id="point">same</p>
          <p><a href="#local">same</a></p>
          <p>看<a href="sub/b.xhtml#%E6%B3%A8"><sup>remote</sup></a></p>
          <p><a href="sub/b.xhtml">begin</a></p>
          <p><a href="sub/b.xhtml#missing">missing</a></p>
          <p><a href="https://example.org/#point">outside</a></p>
          <p><a href="//server/b.xhtml">network</a></p>
          <p><a href="#%1">invalid</a></p>
          <p><a href="extra.xhtml">extra</a></p>
          <p><a href="../../a.xhtml">escape</a></p>
        ''' + '<p>padding</p>' * 90 + '''
          <p id="local">local target</p>
          <p><a href="#point">''' + '脚注' * 45 + '''</a></p>''',
        'sub/b.xhtml': '<p>first</p>' + '<p>padding</p>' * 90 + '''
          <p><a name="注"/><span>remote target</span></p>
          <p><a href="../a.xhtml#point">return</a></p>'''
    }
    if lazy:
        for i in range(14):
            docs[f'item{i}.xhtml'] = '<p>filler</p>'
    with ZipFile(path, 'w', ZIP_DEFLATED) as z:
        z.writestr('mimetype', 'application/epub+zip', ZIP_STORED)
        z.writestr('META-INF/container.xml', '<container><rootfiles><rootfile full-path="OPS/package.opf"/></rootfiles></container>')
        items = ''.join(f'<item id="s{i}" href="{name}" media-type="application/xhtml+xml"/>' for i, name in enumerate(docs))
        if mode == 'split':
            items += '<item id="nav" href="nav.xhtml" properties="nav" media-type="application/xhtml+xml"/>'
            z.writestr('OPS/nav.xhtml', '<nav><a href="a.xhtml#local">Local</a><a href="sub/b.xhtml#%E6%B3%A8">Remote</a></nav>')
        spine = ''.join(f'<itemref idref="s{i}"/>' for i in range(len(docs)))
        z.writestr('OPS/package.opf', f'<package><manifest>{items}</manifest><spine>{spine}</spine></package>')
        for name, text in docs.items():
            z.writestr('OPS/' + name, f'<html><body>{text}</body></html>')
        z.writestr('OPS/extra.xhtml', '<html><body>not in spine</body></html>')
        if lazy:
            z.writestr('padding', bytes(4 * 1024 * 1024), ZIP_STORED)


if __name__ == '__main__':
    with TemporaryDirectory() as directory:
        folder = Path(directory)
        binary = folder / 'links'
        run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Wno-deprecated-declarations',
             '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
             '-Ireader', 'tests/reader_links.c', *sorted(ROOT.glob('reader/*.c')),
             '-lm', '-o', binary], cwd=ROOT, check=True)
        for mode in ['small', 'split', 'lazy']:
            epub = folder / (mode + '.epub')
            fixture(epub, mode)
            cmd = [binary, epub, folder / mode, mode]
            run(cmd, check=True)
            if mode == 'small':
                index, = (folder / mode).rglob('*.idx')
                before = index.stat().st_mtime_ns
                run(cmd, check=True)
                assert index.stat().st_mtime_ns == before  # successful cache reuse
                data = bytearray(index.read_bytes())
                data[-8:-4] = b'\xff' * 4  # final destination outside book
                index.write_bytes(data)
                run(cmd, check=True)
                assert index.read_bytes() != data
        print('EPUB internal links OK (cold, warm, corrupt cache, split navigation, lazy)')
