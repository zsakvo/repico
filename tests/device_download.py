"""Run the production downloader with local fixture bytes and a synthetic TLS boundary."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

out=Path("build/device")
out.mkdir(exist_ok=True,parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    d=Path(tmp)
    src=Path("main/font_download.c").read_text()
    for h in ("esp_tls","esp_timer","freertos/FreeRTOS","freertos/task","psa/crypto"):
        header=d/(h+".h")
        header.parent.mkdir(exist_ok=True)
        header.touch()
    # Substitute only resource bindings and a sandbox SD path.
    src=src.replace('"/sdcard/fonts"','"fonts"')
    begin=src.index("extern const uint8_t ca[]")
    end=src.index("static atomic_int state")
    ca=Path("main/isrg_x1.der").read_bytes()
    assert hashlib.sha256(ca).hexdigest()=="96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6"
    embedded=""
    for name,data in [("ca",ca),("ofl",Path("spec/assets/OFL.txt").read_bytes())]:
        embedded+=f"static const uint8_t {name}[]={{{','.join(map(str,data))}}};\n"
        embedded+=f"#define {name}_end ({name}+sizeof({name}))\n"
    (d/"download.inc").write_text(src[:begin]+embedded+src[end:])
    binary=d/"download"
    libs=[] if sys.platform=="darwin" else ["-lcrypto"]
    subprocess.run(["cc","-std=gnu11","-fsanitize=address,undefined","-Wno-deprecated-declarations",
        "-g","-O1","-I"+tmp,"tests/device_download.c","-o",binary,*libs],check=True)
    font=Path("spec/assets/ChillDuanSansVF.ttf").resolve()
    subprocess.run([binary.resolve(),font],cwd=d,check=True)
    assert (d/"fonts/ChillDuanSansVF-OFL.txt").read_bytes()==Path("spec/assets/OFL.txt").read_bytes()
