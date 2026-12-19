from pathlib import Path
import tempfile, subprocess,os,struct
with tempfile.TemporaryDirectory(dir='build') as tmp:
    card=Path(tmp)
    binary=card/'study'
    subprocess.run(['sh','tools/device_host.sh','tests/study.c',binary],check=True,
        env=dict(os.environ,CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer -Wno-deprecated-declarations'))
    text='第一章 湖畔\n'+('窗外群山环抱，远处灯火依稀。\n'*850)
    text+='x'*((16381-len(text.encode()))%16384)+'needle-in-a-book'
    (card/'sample.txt').write_text(text)
    dic=card/'dict'
    dic.mkdir()
    (dic/'test.ifo').write_text("StarDict's dict ifo file\nversion=2.4.2\nsametypesequence=m\n")
    (dic/'test.idx').write_bytes(b'tea\0'+struct.pack('>II',0,3))
    (dic/'test.dict').write_text('茶')
    subprocess.run([binary,card],check=True,env=dict(os.environ,UBSAN_OPTIONS='halt_on_error=1'))
