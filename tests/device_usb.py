"""Compile the production USB adapter against a synthetic host, no hardware or IDF needed."""
from pathlib import Path
import re
import tempfile
import subprocess

out = Path("build/device")
out.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=out) as directory:
    header_root = Path(directory)
    source = Path("usb/components/usb_sd/usb_sd.c").read_text()
    for name in re.findall(r'^#include "([^"]+)"',source,re.MULTILINE):
        if name=="usb_sd.h":
            continue
        header = header_root/name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.touch()
    subprocess.run(["cc","-std=c11","-g","-O1","-fsanitize=address,undefined",
        "-I"+directory,"tests/device_usb.c","-o",out/"usb"],check=True)
    subprocess.run([out/"usb"],check=True)

import os
subprocess.run(["sh","tools/device_host.sh","tests/device_usb_ui.c",out/"usb-ui"],
    env={**os.environ,"CFLAGS":"-DPICO_USB_MSC=1 -fsanitize=address,undefined"},check=True)
with tempfile.TemporaryDirectory(dir=out) as sd:
    subprocess.run([out/"usb-ui",sd],check=True)
