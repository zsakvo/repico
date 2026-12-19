"""Independent assets and a 1,415-chapter, 28 MB generated spine."""
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile
import argparse, os, random, shutil, struct, subprocess, tempfile, zlib
from reader_epub import ROOT
from reader_pictures import png

def artwork(root):
    styles='<link rel="stylesheet" href="../styles/book.css"/>'
    part=f'<html><head>{styles}</head><body class="part"></body></html>'
    ref='../art/%E5%B1%B1%20&#38;%20水.png?size=1#v'
    for kind in ['hidden','meta','svg','named','body','unsafe']:
        with ZipFile(root/(kind+'.epub'),'w',compression=ZIP_DEFLATED) as z:
            z.comment=b'!'*65535 if kind=='hidden' else b'x'*491
            z.writestr('META-INF/container.xml','<rootfile full-path="EPUB/content.opf"/>')
            meta='<meta name="cover" content="art/山%20&amp;%20水.png"/>' if kind=='meta' else ''
            guide='<reference type="cover" href="ch/front.xhtml"/>' if kind=='svg' else ''
            z.writestr('EPUB/content.opf',f'''<package><metadata>{meta}</metadata><manifest>
             <item id="v" href="ch/front.xhtml"/><item id="d" href="ch/part.xhtml"/>
             <item id="e" href="ch/end.xhtml"/>
             </manifest><spine><itemref idref="v"/><itemref idref="d"/><itemref idref="e"/></spine>
             <guide>{guide}</guide></package>''')
            z.writestr('EPUB/art/山 & 水.png',png())
            z.writestr('EPUB/art/sheet.png',png(2,4))
            z.writestr('EPUB/art/p.svg',f'<svg:svg><svg:image xlink:href="{ref}"/></svg:svg>')
            z.writestr('EPUB/art/w.svg','<svg><image href="p.svg"/></svg>')
            z.writestr('EPUB/styles/book.css','''/*body.part{background-image:url(no.png)}*/
                .button{background-image:url(missing.png)}
                body.part { background-image : url('../art/sheet.png'); }''')
            doc=f'<body><img src="{ref}"/></body>'
            if kind=='body': doc=part
            if kind in ('meta','named'): doc='<body>text</body>'
            if kind=='named': z.writestr('EPUB/art/cover.png',png())
            if kind=='svg':
                doc='''<body><object data="../art/p.svg" alt="石 &amp; 水"/>
                    <img src="../art/w.svg"/></body>'''
            if kind=='unsafe':
                doc='<body><img src="https://example.org/p.png"/><img src="../../../art/sheet.png"/></body>'
            z.writestr('EPUB/ch/front.xhtml',doc)
            z.writestr('EPUB/ch/part.xhtml',part)
            z.writestr('EPUB/ch/end.xhtml',f'<html><head>{styles}</head><body class="button">终</body></html>')

def sample(path):
    rnd=random.Random(341)
    phrase=''.join(chr(0x4e00+rnd.randrange(80)) for _ in range(3650))
    with ZipFile(path,'w',compression=ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml','<rootfile full-path="Book/content.opf"/>')
        items=['<item id="toc" href="nav.xhtml" properties="nav"/>']
        spine=[]
        nav=[]
        for i in range(1415):
            name=f'ch/{i}.xhtml'
            items.append(f'<item id="i{i}" href="{name}"/>')
            spine.append(f'<itemref idref="i{i}"/>')
            nav.append(f'<a href="{name}">第{i:05d}章</a>')
            text=phrase
            art='<p>章<br/>节</p><img src="../art/head.png"/>' if i<1408 else ''
            if i==0:
                text=''
                art='<svg><image xlink:href="../art/head.png"/></svg>'
            if i in (22,23):
                css='<link rel="stylesheet" href="../styles/book.css"/>'
                doc=f'<html><head>{css}</head><body class="{"part" if i==22 else "button"}">卷二</body></html>'
            else:
                if i==24: art='<img src="../art/large.png"/>'
                doc=f'<html><body>{art}<p>{text}</p></body></html>'
            z.writestr('Book/'+name,doc)
        z.writestr('Book/nav.xhtml','<nav epub:type="toc">'+''.join(nav)+'</nav>')
        z.writestr('Book/content.opf','<package><manifest>'+''.join(items)+'</manifest><spine>'+
                   ''.join(spine)+'</spine></package>')
        z.writestr('Book/styles/book.css','body.part { background-image:url(../art/head.png) }')
        z.writestr('Book/art/head.png',png())
        data=b'raNd'+rnd.randbytes(4599000)
        large=png()[:-12]+struct.pack('>I',len(data)-4)+data+struct.pack('>I',zlib.crc32(data))+png()[-12:]
        z.writestr('Book/art/large.png',large,compress_type=ZIP_STORED)
        remain=28013276-z.fp.tell()-sum(46+len(i.filename) for i in z.filelist)-22-76-2*len('padding')
        z.writestr('padding',bytes(remain),compress_type=ZIP_STORED)
    assert path.stat().st_size==28013276

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--baseline',type=Path)
    opts=parser.parse_args()
    with tempfile.TemporaryDirectory(dir=ROOT/'tests',prefix='assets-') as tmp:
        root=Path(tmp)
        path=root/'sample.epub'
        artwork(root)
        sample(path)
        bad=root/'bad.epub'
        shutil.copy(path,bad)
        with ZipFile(bad) as z, bad.open('r+b') as f:
            f.seek(z.getinfo("Book/ch/123.xhtml").header_offset+100)
            f.write(b'x'*30)
        cmd=[os.getenv('CC','cc'),'-std=gnu11','-Wall','-Wextra','-Werror','-g','-O1',
             '-fsanitize=address,undefined','-Ireader',*sorted((ROOT/'reader').glob('*.c')),
             'tests/reader_epub_lazy.c','-o',root/'check']
        subprocess.run(cmd,cwd=ROOT,check=True)
        def check(mode):
            subprocess.run([root/'check',mode],cwd=root,check=True,env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1'})
        if opts.baseline:
            subprocess.run([opts.baseline.resolve(),path.name,'history','1415'],check=True,cwd=root)
            check('restore')
        check('test')
        before=path.stat()
        with ZipFile(path) as z, path.open('r+b') as f:
            f.seek(z.getinfo('padding').header_offset+200)
            f.write(b'M')
        os.utime(path,ns=(before.st_atime_ns,before.st_mtime_ns))
        check('replace')
        print('Lazy EPUB assets, progress, fingerprint and replacement passed')
