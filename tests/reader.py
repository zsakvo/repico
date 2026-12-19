#!/usr/bin/env python3
"""Host-only fixtures, sanitizer checks and local perf probes for the reader."""
import argparse
from reader_pictures import picture_cases
from reader_fonts import font_cases
import os
from pathlib import Path
import random
import subprocess
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED

ROOT = Path(__file__).resolve().parents[1]


def epub(path, *, ncx=False, invalid=False):
    rng = random.Random(714)
    filler = ''.join(chr(rng.randrange(0x4e00, 0x8200)) for _ in range(62000))
    filename = "../outside.xhtml" if invalid else "章节 一.xhtml"
    pathref = "../../outside.xhtml" if invalid else "章节%20一.xhtml"
    with ZipFile(path, 'w', compression=ZIP_STORED if ncx else ZIP_DEFLATED) as z:
        z.writestr('mimetype', 'application/epub+zip', compress_type=ZIP_STORED)
        z.writestr('META-INF/container.xml', '<container><rootfiles><rootfile full-path="OEBPS/info.opf"/></rootfiles></container>')
        toc = ('<item id="toc" href="toc.ncx" media-type="application/x-dtbncx+xml"/>' if ncx
               else '<item id="toc" properties="nav" href="toc/nav.xhtml" media-type="application/xhtml+xml"/>')
        z.writestr('OEBPS/info.opf', f'''<package><metadata>
          <dc:title>山间 &amp; 河流</dc:title><dc:creator>林木</dc:creator>
          </metadata><manifest>
          <item id="b" href="two.xhtml" media-type="application/xhtml+xml"/>
          <item id="a" href="{pathref}" media-type="application/xhtml+xml"/>
          {toc}
          </manifest><spine><itemref idref='a'/><itemref idref="b"/></spine></package>''')
        if ncx:
            z.writestr('OEBPS/toc.ncx', f'''<ncx><navMap><navPoint>
              <navLabel><text>开头</text></navLabel><content src="{pathref}"/></navPoint>
              <navPoint><navLabel><text>插曲</text></navLabel><content src="{pathref}#part"/></navPoint>
              <navPoint><navLabel><text>结尾</text></navLabel><content src="two.xhtml"/></navPoint></navMap></ncx>''')
        else:
            z.writestr('OEBPS/toc/nav.xhtml', f'''<html><body>
              <nav epub:type="landmarks"><a href="../two.xhtml">忽略</a></nav>
              <nav epub:type="toc"><ol><li><a href="../{pathref}">开头</a>
              <a href="../{pathref}#part"><span>插曲</span></a></li>
              <li><a href="../two.xhtml">结尾</a></li></ol></nav></body></html>''')
        z.writestr('OEBPS/two.xhtml', '<html><body><h1>归去</h1><p>独行。</p></body></html>')
        z.writestr('OEBPS/' + filename, f'''<html><head><title>隐藏</title></head><body>
          <script>隐藏</script><!-- comment > works --><p>甲&amp;乙&#x3002;</p>
          <div id="part">起风了</div><p>{filler}</p><p>终了</p></body></html>''')


def fixtures(root):
    source = '第１章 启程\r\n一场雨。\r\nＣＨＡＰＴＥＲ ２\r\n两行。\r\n第三回 落幕\n结束。'
    for code in ['gbk', 'utf-16', 'utf-8-sig', 'utf-8']:
        (root / (code + '.txt')).write_bytes(source.encode(code))
    (root/'preface.txt').write_text('书前说明\r\n作者小传\r\n第一章 起点\r\n正文\r\n第二章 转折\r\n收尾')
    (root/'many.txt').write_text(''.join(f'第{i}章 小径\n晨风吹过。\n' for i in range(1, 89)))
    (root/'novel.一.txt').write_text(('景色秀丽，秋水如镜。　Data words here, 中英混排的段落“结束”！\n' * 421)
                                    + '很长的段落' * 3200 + '最后。')
    (root/'large.txt').write_text(''.join(f'第{i}章 练习\n' + '行到水穷处，坐看云起时。\n'*256 for i in range(1024)))
    (root/'long.txt').write_text('行到水穷处，坐看云起时。\n' * 262144)
    (root/'bad.txt').write_bytes(b'bad\x00txt')
    (root/'empty.txt').write_text(' \t\r\n ' + ' ' * 65540)
    (root/'edge.txt').write_text(' ' * 16381 + '\n第１章 北\r\n正文\rChapter Two\nChapter is a word\n' +
                                 'abc' * 30000 + '\rCHAPTER IX\n完。')
    (root/'edge16.txt').write_bytes(('Chapter 1\n'+'a'*8180 + '𐐀\n第七回 西风').encode('utf-16'))
    (root/'gbk-edge.txt').write_bytes(('第一章\n'+'a'*16376+'山\r第二章 风').encode('gbk'))
    picture_cases(root)
    font_cases(root)
    epub(root/'nav.epub')
    epub(root/'ncx.epub', ncx=True)
    epub(root/'escape.epub', invalid=True)
    src = (root/'nav.epub').read_bytes()
    (root/'broken.epub').write_bytes(src[:len(src)//2] + bytes(512) + src[len(src)//2+512:])
    (root/'truncated.epub').write_bytes(src[:-10])


def main():
    p = argparse.ArgumentParser()
    p.add_argument('--bench', action='store_true')
    opts = p.parse_args()
    with tempfile.TemporaryDirectory(prefix='reader-', dir=ROOT/'tests') as work:
        root = Path(work)
        fixtures(root)
        exe = root/'check'
        flags = ['-O2'] if opts.bench else ['-O1', '-g', '-fno-omit-frame-pointer', '-fsanitize=address,undefined']
        subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror', *flags,
                        '-I', ROOT/'reader', *sorted((ROOT/'reader').glob('*.c')), ROOT/'tests'/'reader_test.c',
                        '-o', exe], cwd=root, check=True)
        for mode in (['bench'] if opts.bench else ['check','populate','restart']):
            subprocess.run([exe, mode], cwd=root, check=True, timeout=120,
                           env=dict(os.environ, UBSAN_OPTIONS='halt_on_error=1'))


if __name__ == '__main__':
    main()
