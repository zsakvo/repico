"""Real local volumes and fixtures for tests/device.c. Run from pico-next."""
from pathlib import Path
import os
import shutil
import sys
import subprocess
import tempfile
import struct
import zlib
from reader import epub
from reader_fonts import font_book
from zipfile import ZipFile, ZIP_DEFLATED

def image(path):
    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag+body))
    header = struct.pack(">IIBBBBB", 2, 2, 8, 0, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                     + chunk(b"IDAT", zlib.compress(bytes([0, 128, 63, 0, 21, 184]))) + chunk(b"IEND", b""))

out = Path("build/device")
out.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=out) as stubs:
    headers = Path(stubs)
    (headers/"driver").mkdir()
    for name in ("driver/usb_serial_jtag.h","esp_sleep.h","esp_log.h","read_pico_pmu.h","read_pico.h","nvs.h","nvs_flash.h"):
        (headers/name).touch()
    subprocess.run(["cc","-Imain","-Iplatform","-Ireader","-Iui","-Ispec","-I"+stubs,
                    "tests/device_idle.c","-o",out/"idle"],check=True)
    subprocess.run([out/"idle"],check=True)
    subprocess.run(["cc","-Imain","-Iplatform","-Ireader","-Iui","-Ispec","-I"+stubs,
                    "tests/device_clock.c","-o",out/"clock"],check=True)
    subprocess.run([out/"clock"],check=True)
    crypto = [] if sys.platform=="darwin" else ["-lcrypto"]
    subprocess.run(["cc","-Imain","-Iplatform","-Ireader","-Iui","-Ispec","-I"+stubs,
                    "tests/device_credentials.c","platform/lock.c",*crypto,"-o",out/"credentials"],check=True)
    subprocess.run([out/"credentials"],check=True)

subprocess.run(["sh","tools/device_host.sh"], check=True,
               env={**os.environ,"CFLAGS":"-fsanitize=address,undefined -fno-omit-frame-pointer"})
with tempfile.TemporaryDirectory(dir=out) as base:
    root = Path(base)
    sd, flash = root/"sd", root/"flash"
    for folder in (sd/"books/古籍", sd/"covers/古籍", sd/"fonts", flash/"books"):
        folder.mkdir(parents=True)
    app = sd/"pico-apps"/"org.test.sample"
    app.mkdir(parents=True)
    (app/"manifest.json").write_text('{"id":"org.test.sample","sdk":1,"version":"1.0.0","name":"测试","permissions":{"required":[],"optional":[]},"origins":[]}')
    (app/"main.js").write_text("function createApp(sdk){return {render:function(){return sdk.ui.page({title:'测试',children:[]});},onEvent:function(){return false;}};}")
    image(sd/"covers/古籍/山水.一.PNG")
    (sd/"books/古籍/山水.一.TXT").write_text("第一章 山中\n"+"空山新雨后，天气晚来秋。明月松间照，清泉石上流。\n"*1200)
    (flash/"books/山水.一.TXT").write_text("内置同名图书")
    (sd/"loop").symlink_to(sd.resolve(), target_is_directory=True)
    (sd/"fonts/broken.ttf").write_bytes(b"corrupt")
    shutil.copyfile("main/pico_core.ttf",sd/"fonts/valid.ttf")
    epub(root/"template.epub")
    with ZipFile(root/"template.epub") as src, ZipFile(sd/"books/山间.epub","w",compression=ZIP_DEFLATED) as dst:
        for item in src.namelist():
            data = src.read(item)
            if item.endswith("opf"):
                data = data.replace(b"<manifest>", b'<manifest><item properties="cover-image" id="cover" href="front.png" media-type="image/png"/>')
            dst.writestr(item,data)
        dst.writestr('OEBPS/front.png',(sd/"covers/古籍/山水.一.PNG").read_bytes())
    cases = root/"font-case"
    (cases/"fonts").mkdir(parents=True)
    shutil.copyfile("main/pico_core.ttf",cases/"fonts/body.ttf")
    covers = cases/".cover-tests"
    for volume in ["sd", "flash"]:
        (covers/volume/"books").mkdir(parents=True)
        (covers/volume/"books/sample.txt").write_text("sample book")
    (covers/"flash/covers").mkdir()
    image(covers/"flash/covers/sample.png")
    image(covers/"sd/picture.png")
    (covers/"sd/broken.jpg").write_bytes(b"broken"*10)
    extra=cases/"type-routing"/"fonts"
    extra.mkdir(parents=True)
    shutil.copyfile("spec/assets/google-sans-flex-clock.ttf",extra/"digits.ttf")
    shutil.copyfile("main/pico_core.ttf",extra/"body.ttf")
    (extra/"broken.ttf").write_bytes(b"invalid"*70)
    font_book(cases/"a.epub",Path("main/pico_core.ttf").read_bytes())
    font_book(cases/"b.epub",b"broken"*32)
    subprocess.run([out/"test",sd,flash,out,cases],check=True,
                   env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
