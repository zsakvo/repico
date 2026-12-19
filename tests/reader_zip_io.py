"""Measure stdio requests and open time, including fingerprint and first page."""
from pathlib import Path
import argparse, os, statistics, subprocess, tempfile
from reader_epub import ROOT, make

def build(output, deferred=False):
    harness = output.parent / 'probe.c'
    header = harness.with_suffix('.h')
    header.write_text('''#include <stdio.h>
#include "reader_memory.h"
extern unsigned reads, seeks;
extern size_t bytes;
static inline size_t measured_read(void *p,size_t n,size_t c,FILE *f) {
    ++reads;
    size_t got=fread(p,n,c,f);
    bytes+=got*n;
    return got;
}
static inline int measured_seek(FILE *f,long pos,int mode) {
    ++seeks;
    return fseek(f,pos,mode);
}
#define fread measured_read
#define fseek measured_seek
''')
    code = (ROOT/'tests/reader_epub.c').read_text().replace('peak=moving=allocations=0;', '''
    reads=seeks=bytes=0;
    peak=moving=allocations=0;''').replace('printf("%.6f %zu %zu %u\\n",ms,peak,moving,allocations);',
    'printf("%.6f %zu %u %u %zu\\n",ms,peak,reads,seeks,bytes);')
    if deferred:
        code=code.replace('rd_open(&b,path,dir)', 'rd_open_deferred(&b,path,dir,0,false,NULL,NULL)')
    harness.write_text('unsigned reads,seeks; size_t bytes;\n'+code)
    subprocess.run([os.getenv('CC','cc'),'-std=gnu11','-Wall','-Wextra','-Werror','-O2',
                    '-include',header,'-Ireader','-Itests', *sorted((ROOT/'reader').glob('*.c')),
                    harness,'-o',output],check=True,cwd=ROOT)

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--baseline',type=Path)
    parser.add_argument('--large',action='store_true')
    opts=parser.parse_args()
    with tempfile.TemporaryDirectory(dir=ROOT/'tests',prefix='reader-io-') as folder:
        root=Path(folder)
        exe=root/'candidate'
        build(exe,opts.large)
        for n in ([1418] if opts.large else [8,128,2048,8192]):
            path=root/f'n{n}.epub'
            if opts.large:
                from reader_epub_lazy import sample
                sample(path)
            else:
                make(path,n,n-3)
            for prog in ([opts.baseline.resolve()] if opts.baseline else [])+[exe]:
                runs=[]
                for i in range(6):
                    cmd=[prog,path.name,f'{prog.name}-{n}-{i}',str(n-3)]
                    out=subprocess.check_output(cmd,cwd=root,text=True)
                    if i: runs.append([list(map(float,line.split())) for line in out.splitlines()])
                for j,stage in enumerate(('cold','warm')):
                    ms,peak,reads,seeks,size=(statistics.median(a) for a in zip(*(r[j] for r in runs)))
                    print(f'{prog.name} {n-3} chapters {stage} {ms:.3f}ms peak={peak:.0f} fread={reads:.0f} fseek={seeks:.0f} bytes={size:.0f}')
