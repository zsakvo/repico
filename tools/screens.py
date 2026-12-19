"""Render README screens with the host firmware and a disposable card."""
import os
import subprocess
import tempfile
from pathlib import Path

from device_preview import png

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "docs/screens"
SAMPLE = """第一章 潮声
天还没有亮，灯塔的光扫过窗台，把玻璃杯里的水照得一闪。楼下传来卷帘门升起的声音。面包房开门了。
我从枕边摸出那本小小的潮汐表。昨晚睡前夹进去的车票还在，上面印着这座海边小城的名字。
沿着斜坡走到码头，晨雾刚散。几条木船并排靠着，蓝漆从船头剥落，露出底下更旧的一层白。
船主正蹲在岸边补网。他把一端的绳子递给我，朝东边指了指。
“再等一会儿，太阳就要从那里出来了。”
第二章 渡口
渡船准时离岸。回头看时，岸上的街道已经变成一条细线。
"""


def render():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        media = root / "sd"
        (media / "books").mkdir(parents=True)
        (media / "books/沿海慢行.txt").write_text(SAMPLE, encoding="utf-8")
        for name in ("潮汐表", "雾中来信", "玻璃船", "秋日笔记", "穿过群山", "远方的灯", "野外手册", "风的方向"):
            (media / "books" / (name + ".txt")).write_text(name + "\n", encoding="utf-8")
        (root / "flash").mkdir()
        frame = root / "screen.gray"
        binary = root / "preview"
        subprocess.run(["sh", "tools/device_host.sh", "tools/device_preview.c", binary],
                       cwd=ROOT, check=True, env={**os.environ, "CFLAGS": "-DPICO_SCREEN_FIXTURE"})
        with subprocess.Popen([binary, media, root / "flash", frame], cwd=ROOT,
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as proc:
            ms = 0

            def send(kind, x=0, y=0):
                nonlocal ms
                ms += 90
                proc.stdin.write(f"{ms} {kind} {x} {y}\n")
                proc.stdin.flush()
                result = proc.stdout.readline().split()
                if not result or result[0] != "@pico":
                    raise RuntimeError(result)
                return int(result[2])

            def capture(name, route, x=0, y=0):
                if x:
                    send(1, x, y)
                actual = send(0 if x else -1)
                if actual != route:
                    raise RuntimeError(f"{name}: unexpected route {actual}")
                (OUTPUT / f"{name}.png").write_bytes(png(frame.read_bytes()))

            send(-1)
            capture("shelf", 3, 110, 1080)
            capture("reader", 5, 95, 400)
            capture("menu", 5, 342, 502)
            send(2)
            send(0)
            for _ in range(6):
                send(-1)
            capture("home", 0)
            proc.stdin.close()
            if proc.wait(timeout=5):
                raise RuntimeError("Preview exited with an error")


if __name__ == "__main__":
    render()
