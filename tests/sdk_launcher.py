"""Run the actual production app and a re-packaged copy against a disposable card."""
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

def chunk(tag,data):
    return struct.pack(">I",len(data))+tag+data+struct.pack(">I",zlib.crc32(tag+data))

out=Path("build")
out.mkdir(exist_ok=True)
exe=out/"sdk-launcher"
if os.environ.get("SDK_FRAMES"):
    Path(os.environ["SDK_FRAMES"]).mkdir(parents=True,exist_ok=True)
if not os.environ.get("SKIP_BUILD"):
    subprocess.run(["sh","tools/device_host.sh","tests/sdk_launcher.c",exe],check=True,
        env={**os.environ,"TEST_HTTPS_SOURCE":"tests/sdk_transport.c",
             "CFLAGS":"-O0 -DSDK_TRACE -Wno-deprecated-declarations -fsanitize=address,undefined -fno-omit-frame-pointer"})
with tempfile.TemporaryDirectory(dir=out) as td:
    card=Path(td)
    (card/"books").mkdir()
    book=card/"books/山水.txt"
    book.write_text("山水之间。")
    app=card/"pico-apps/org.example.reader"
    shutil.copytree("build/sdk-card/pico-apps/org.pico.covers",app,ignore=shutil.ignore_patterns(".*"))
    meta=app/"manifest.json"
    m=json.loads(meta.read_text())
    m.update(id=app.name,name="外部应用")
    meta.write_text(json.dumps(m))
    for i,bad in enumerate(['{"name":"legacy"}',json.dumps(dict(m,sdk=2)),
                            '{"sdk":1,'+json.dumps(m)[1:], '{"invalid":'+'['*1200+']'*1200+'}']):
        folder=card/"pico-apps"/f"org.invalid.sample{i}"
        folder.mkdir()
        (folder/"manifest.json").write_text(bad.replace(app.name,folder.name))
        (folder/"main.js").write_text('throw new Error("invalid package executed");')
    image=b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",2,2,8,0,0,0,0))
    image+=chunk(b"IDAT",zlib.compress(bytes([0,128,63,0,21,184])))+chunk(b"IEND",b"")
    # Optionally exercise the production decoder with a local, real-size JPEG.
    suffix="png"
    if os.environ.get("SDK_TEST_COVERS"):
        image=(Path(os.environ["SDK_TEST_COVERS"])/"0.png").read_bytes()
    elif os.environ.get("SDK_TEST_JPEG"):
        image=Path(os.environ["SDK_TEST_JPEG"]).read_bytes()
        assert image.startswith(b"\xff\xd8")
        suffix="jpg"
    else:
        (out/"sdk-test.png").write_bytes(image)
    from reader import epub
    epub(out/"sdk-test.epub")
    with tempfile.TemporaryDirectory(dir=out) as failures:
        subprocess.run([exe,card,failures],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
    assert [f.read_bytes() for f in (card/"books/PicoNext").glob("*.epub")]==[(out/"sdk-test.epub").read_bytes()]
    assert book.read_text()=="山水之间。"
    assert [f.read_bytes() for f in (card/"pictures/PicoNext").glob("*."+suffix)]==[image]
    assert (card/"pico-apps/org.pico.covers/main.js").read_text().endswith("// new build\n")
    assert len(list((card/"pico-apps").glob("org.invalid.*")))==4
