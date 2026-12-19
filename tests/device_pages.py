"""Native CPU comparison, with the same deterministic book and settings in both arms."""
from pathlib import Path
import os
import subprocess
import tempfile

os.chdir(Path(__file__).resolve().parents[1])
out=Path("build/device")
out.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(dir=out) as directory:
    base=Path(directory)
    binary=base/"pages"
    subprocess.run(["sh","tools/device_host.sh","tests/device_pages.c",binary],check=True)
    samples=[base/"cold",base/"warm"]
    for path in samples:
        path.mkdir()
        rows=["沿着海岸慢慢往前走，日出前的潮水轻轻拍打礁石。"+str(i)+"。\n" for i in range(2000)]
        (path/"sample.txt").write_text("第一章 远行\n"+"".join(rows))
    subprocess.run([binary,*samples],check=True)
