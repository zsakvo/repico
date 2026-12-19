"""Controlled script_open microbench, fresh JS context and source load each time."""
import os
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(dir=here) as tmp:
    app = Path(tmp) / 'apps/org.example.demo'
    app.mkdir(parents=True)
    path = app / 'manifest.json'
    path.write_text('{"id":"org.example.demo","name":"test","version":"1.0.0","sdk":1,"permissions":{"required":[],"optional":[]},"origins":[]}')
    for mode, flags in [('source','-DSCRIPT_TEXT_BRIDGE'), ('compiled','')]:
        exe = Path(tmp) / mode
        subprocess.run([here/'build.sh',exe,here/'startup.c'], check=True,
                       env=dict(os.environ, CFLAGS=flags))
        for size in (0,64,512):
            js = ''.join(f'function f{i}(x,y){{return x+y+{i};}}\n' for i in range(size))
            js += 'function createApp(s){return {render:function(){return s.ui.page({children:[]});}};}'
            (app/'main.js').write_text(js)
            data = subprocess.check_output([exe,path])
            us = sorted(map(float,data.splitlines()))
            print(f'{mode:8s} {len(js):6d} bytes   p50 {us[50]:8.2f}  p95 {us[95]:8.2f} us')
