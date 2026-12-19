#!/usr/bin/env python3
"""Count stdio reads and layout work on temporary instrumented reader sources."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser()
parser.add_argument('--bench',action='store_true')
bench=parser.parse_args().bench
with tempfile.TemporaryDirectory(dir=root/'tests',prefix='reader-layout-') as tmp:
    work=Path(tmp)
    paragraph='行到水穷处，坐看云起时。\n'
    (work/'chapter.txt').write_text(paragraph*(262144 if bench else 16384))
    src=[]
    for path in sorted((root/'reader').glob('*.c')):
        code=path.read_text()
        if path.name=='layout.c':
            for name,field in [('fill_page','pages'), ('rd_jump','layouts')]:
                pos=code.index('\n{',code.index('int '+name+'('))+2
                code=code[:pos]+'\n    ++probe_'+field+';'+code[pos:]
        dest=work/path.name
        dest.write_text('#include <stdio.h>\nextern unsigned probe_pages,probe_layouts;\n'
                        'size_t probe_read(void *,size_t,size_t,FILE *);\n#define fread probe_read\n'
                        'size_t probe_write(const void *,size_t,size_t,FILE *);\n#define fwrite probe_write\n'
                        'int probe_seek(FILE *,long,int);\n#define fseek probe_seek\n'+code)
        src.append(dest)
    flags=['-O2'] if bench else ['-g','-O1','-fsanitize=address,undefined','-fno-omit-frame-pointer']
    subprocess.run([os.getenv('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',*flags,
                    '-I',root/'reader',*src,root/'tests/reader_layout.c','-o',work/'test'],check=True)
    for mode in ['save','bench' if bench else 'check']:
        subprocess.run([work/'test',mode],cwd=work,check=True,timeout=120,
                       env=dict(os.environ,UBSAN_OPTIONS='halt_on_error=1'))
