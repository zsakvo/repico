"""Native guard and panel integration with a synthetic PMIC and pthread timer."""
from pathlib import Path
import subprocess
import tempfile

root=Path("build/device")
root.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(dir=root) as work:
    d=Path(work)
    for h in ("esp_timer","esp_log","read_pico","freertos/FreeRTOS","freertos/semphr","freertos/task"):
        header=d/(h+".h")
        header.parent.mkdir(exist_ok=True,parents=True)
        header.touch()
    source=Path("main/board.c").read_text()
    start=source.index("bool board_panel(")
    (d/"panel.inc").write_text(source[start:source.index("\n}",start)+2]+"\n")
    subprocess.run(["cc","-std=gnu11","-g","-O1","-Wall","-Wextra","-Werror","-pthread",
                    "-fsanitize=address,undefined","-I.","-I"+work,"-Imain","-Iplatform",
                    "-Iui","-Ireader","-Ispec","tests/device_panel.c","-o",d/"test"],check=True)
    subprocess.run([d/"test"],check=True,timeout=10)
