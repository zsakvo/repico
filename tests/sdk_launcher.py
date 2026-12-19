"""Run the actual production app and a re-packaged copy against a disposable card."""
import base64
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

def encode_shards(plain, parts):
    encoded = bytearray(base64.urlsafe_b64encode(plain).rstrip(b"="))
    n = len(encoded)
    if n >= 11:
        tail_len = min(4, (n + 9) // 10)
        decimal = ""
        for b in reversed(encoded[n - tail_len:]):
            decimal += str(sum((1 << (2 * bit)) for bit in range(8) if (b >> bit) & 1))
        modulus = n - tail_len - 2
        step = len(str(modulus))
        pos = []
        i = 0
        while len(pos) < 10 and i + step < len(decimal):
            pos.append(int(decimal[i:i + step]) % modulus)
            pos.append(int(decimal[i + 1:i + 1 + step]) % modulus)
            i += step
        for pair in range(2, len(pos) + 1, 2):
            for delta in (0, 1):
                a, b = pos[pair - 1] + delta, pos[pair - 2] + delta
                if a < n and b < n:
                    encoded[a], encoded[b] = encoded[b], encoded[a]
    elif n >= 4:
        encoded[0], encoded[2] = encoded[2], encoded[0]
        encoded[1], encoded[3] = encoded[3], encoded[1]
    joined = b"X" + bytes(encoded)
    total = len(joined)
    shards = []
    for idx in range(parts):
        part = joined[idx * total // parts:(idx + 1) * total // parts]
        digest = hashlib.md5(part).hexdigest().upper().encode("ascii")
        shards.append((digest + part).decode("ascii"))
    return shards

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
    xhtml_sample = (
        '<?xml version="1.0" encoding="utf-8"?><html><head><title>红楼梦</title></head>'
        '<body><h2>甄士隐梦幻识通灵</h2><p>当日地陷东南，这东南一隅有处曰姑苏。</p>'
        '<p>此开卷第一回也&hellip;</p></body></html>'
    ).encode("utf-8")
    for name, shard in zip(("sdk-wr-e0.txt", "sdk-wr-e1.txt", "sdk-wr-e3.txt"), encode_shards(xhtml_sample, 3)):
        (out / name).write_text(shard, encoding="ascii")
    txt_sample = "\ufeff薄命女偏逢薄命郎\r\n　　且说黛玉自那日弃舟登岸。\r\n".encode("utf-8")
    for name, shard in zip(("sdk-wr-t0.txt", "sdk-wr-t1.txt"), encode_shards(txt_sample, 2)):
        (out / name).write_text(shard, encoding="ascii")
    with tempfile.TemporaryDirectory(dir=out) as failures:
        subprocess.run([exe,card,failures],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
    books = list((card/"books/PicoNext").glob("*.txt"))
    assert len(books) == 1, books
    saved = books[0].read_text(encoding="utf-8")
    assert saved.startswith("《红楼梦》\n作者：曹雪芹\n\n第1章 甄士隐梦幻识通灵\n"), saved[:120]
    assert "　　当日地陷东南，这东南一隅有处曰姑苏。" in saved
    assert "　　此开卷第一回也…" in saved
    assert "第3章 贾雨村夤缘复旧职\n　　却说雨村补授了应天府。" in saved
    assert "第4章 薄命女偏逢薄命郎\n　　且说黛玉自那日弃舟登岸。" in saved
    assert "<html>" not in saved and "<p>" not in saved
    assert book.read_text()=="山水之间。"
    assert [f.read_bytes() for f in (card/"pictures/PicoNext").glob("*."+suffix)]==[image]
    assert (card/"pico-apps/org.pico.covers/main.js").read_text().endswith("// new build\n")
    assert len(list((card/"pico-apps").glob("org.invalid.*")))==4
