"""Reproducible EPUB-to-frame test with a synthetic, large RGBA package."""
from pathlib import Path
import os
import subprocess
import tempfile
from zipfile import ZipFile
from image import sampled_png


def fixture(root):
    for i in range(9):
        (root/f"book-{i}.txt").write_text("清晨。")
    with ZipFile(root/"z-test.epub","w") as z:
        z.writestr("META-INF/container.xml",'<container><rootfile full-path="book.opf"/></container>')
        items=[]
        spine=[]
        for i in range(1414):
            items.append(f'<item id="p{i}" href="{i}.xhtml" media-type="application/xhtml+xml"/>')
            spine.append(f'<itemref idref="p{i}"/>')
            z.writestr(f"{i}.xhtml",'<html><body><img src="start.png"/><p>'+"山海之间"*500+'</p></body></html>')
        z.writestr("book.opf",f"""<package><metadata><dc:title>山海之间</dc:title></metadata>
            <manifest><item id="front" href="cover.png" media-type="image/png" properties="cover-image"/>
            <item id="title" href="title.png" media-type="image/png"/>
            <item id="section" href="start.png" media-type="image/png"/>
            <item id="page" href="title.xhtml" media-type="application/xhtml+xml"/>
            {''.join(items)}</manifest><spine><itemref idref="page"/>{''.join(spine)}</spine></package>""")
        z.writestr("start.png",sampled_png(700,700,64))
        z.writestr("title.xhtml",'<html><body><svg><image xlink:href="title.png"/></svg></body></html>')
        z.writestr("cover.png",sampled_png(1350,1800,180))
        z.writestr("title.png",sampled_png(1080,2400,480))


os.chdir(Path(__file__).resolve().parents[1])
out=Path("build/device")
out.mkdir(exist_ok=True,parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    base=Path(tmp)
    root=base/"sd"
    root.mkdir()
    fixture(root)
    flags="-fsanitize=address,undefined -fno-omit-frame-pointer"
    subprocess.run(["sh","tools/device_host.sh","tests/device_art.c",base/"check"],
                   check=True,env={**os.environ,"CFLAGS":flags})
    subprocess.run([base/"check",root],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
