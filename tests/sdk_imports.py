from pathlib import Path
import os,subprocess,tempfile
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
    subprocess.run([exe,d],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
    assert [p.read_text() for p in (d/"books/PicoNext").iterdir()]==["章0\n"+a+"\n\n章1\n"+b]
