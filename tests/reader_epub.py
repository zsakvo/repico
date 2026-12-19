"""Cold and indexed EPUB opens. Fixtures and caches stay inside a temporary directory."""
import argparse
from pathlib import Path
from reader_collision import fixtures
import os
import statistics
import subprocess
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED

ROOT=Path(__file__).resolve().parents[1]


def build(exe, sanitize=False):
    flags=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'] if sanitize else ['-O2']
    subprocess.run([os.getenv('CC','cc'),'-std=gnu11','-Wall','-Wextra','-Werror',*flags,
                    '-include','tests/reader_memory.h','-Ireader',*sorted((ROOT/'reader').glob('*.c')),
                    'tests/reader_epub.c','-o',exe],check=True,cwd=ROOT)


def make(path, entries, chapters):
    assets=entries-3-chapters
    assert assets>=0
    with ZipFile(path,'w',compression=ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml','<container><rootfile full-path="content.opf"/></container>')
        items=['<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>']
        nav=[]
        spine=[]
        for i in range(chapters):
            name=f'text/part-{i:05d}.xhtml'
            key=f'id{i:05d}'
            items.append(f'<item id="{key}" href="{name}" media-type="application/xhtml+xml"/>')
            nav.append(f'<a href="{name}#{key}">第{i:05d}章</a>')
            spine.append(f'<itemref idref="{key}"/>')
            data=f'<html><body><p id="{key}">{i:05d} '+('月明山路远，花影入溪流。'*13)+'</p></body></html>'
            if entries==32768 and i==chapters-1:
                last=(name,data)
            else:
                z.writestr(name,data)
        for i in range(assets):
            name=f'assets/p-{i:05d}.bin'
            items.append(f'<item id="asset{i}" href="{name}" media-type="application/octet-stream"/>')
            z.writestr(name,b'x',compress_type=ZIP_STORED)
        if entries==32768:
            # Max out the manifest independently. Verify that the final ZIP
            # ordinal 32767 is a usable spine entry, not an invalid sentinel.
            nav.append(nav[0].replace('第00000章','重复标签'))
            items.extend(f'<item id="alias{i}" href="assets/p-00000.bin"/>' for i in (1,2))
            assert len(items)==32768
        z.writestr('nav.xhtml','<html><body><nav epub:type="toc">'+''.join(nav)+'</nav></body></html>')
        z.writestr('content.opf','<package><manifest>'+''.join(reversed(items))+
                   '</manifest><spine>'+''.join(spine)+'</spine></package>')
        if entries==32768:
            z.writestr(*last)


def sample(exe, path, chapters, repeats):
    runs=[]
    for i in range(-1 if repeats>1 else 0,repeats):
        cmd=[exe,path.name,f'{exe.name}-{path.stem}-{i}',str(chapters)]
        pair=subprocess.check_output(cmd,cwd=path.parent,text=True,timeout=90,
                                     env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1'})
        if i>=0:
            runs.append([list(map(float,r.split())) for r in pair.splitlines()])
    for stage,label in enumerate(['cold','warm']):
        ms,peak,moving,allocations=[statistics.median(a) for a in zip(*(r[stage] for r in runs))]
        print(f'{exe.name} {path.stem} {label} {ms:.3f}ms peak={peak:.0f} moving={moving:.0f} allocs={allocations:.0f}',flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--bench',action='store_true')
    p.add_argument('--baseline',type=Path,help='Optional locally built earlier reader_epub.c probe')
    options=p.parse_args()
    with tempfile.TemporaryDirectory(dir=ROOT/'tests',prefix='reader-zip-') as tmp:
        root=Path(tmp)
        exe=root/'candidate'
        build(exe, not options.bench)
        for n in [8,128,2048,2051,8192,32768]:
            chapters=min(8192,n-3)
            path=root/f'n{n}.epub'
            make(path,n,chapters)
            if options.baseline and n<=8192:
                sample(options.baseline.resolve(),path,chapters,5)
            sample(exe,path,chapters,5 if options.bench else 1)

        if not options.bench:
            fixtures(root)
            subprocess.run([exe,'verify'],cwd=root,check=True,timeout=90,
                           env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1'})
