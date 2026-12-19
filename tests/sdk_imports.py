from pathlib import Path
import os,subprocess,tempfile,zipfile
out=Path("build")
out.mkdir(exist_ok=True)
exe=out/"sdk-imports"
subprocess.run(["sh","tools/device_host.sh","tests/sdk_imports.c",exe],check=True,
    env={**os.environ,"CFLAGS":"-O0 -Wno-deprecated-declarations -fsanitize=address,undefined -fno-omit-frame-pointer"})
with tempfile.TemporaryDirectory(dir=out) as root:
    d=Path(root)
    a="甲"*5000
    b="乙"*500
    (d/"a").write_text(a)
    (d/"b").write_text(b)
    (d/"bad").write_bytes(b"<html>denied</html>\0")
    # A successful HTTP status does not imply a complete book. A failed
    # append must leave the transaction available for a genuine retry.
    (d/"response").write_bytes(b'{"errCode":0,"chapter":"partial"}')
    for name in ("missing","complete"):
        with zipfile.ZipFile(d/name,"w") as z:
            z.writestr("mimetype","application/epub+zip")
            z.writestr("META-INF/container.xml",'<container><rootfiles><rootfile full-path="book.OPF"/></rootfiles></container>')
            if name=="complete":
                z.writestr("book.OPF","<package/>")
    (d/"partial").write_bytes((d/"complete").read_bytes()[:-1])
    subprocess.run([exe,d],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
    texts=sorted(p.read_text() for p in (d/"books/PicoNext").iterdir())
    assert texts==sorted(["章0\n"+a+"\n\n章1\n"+b, "《红楼梦》\n作者：曹雪芹\n\n第1章 楔子\n　　第一段正文\n\n第2章 续篇\n　　第二段正文"])
