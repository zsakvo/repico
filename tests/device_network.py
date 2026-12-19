"""Run the device controller with synthetic ESP-IDF radio and time inputs."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

out = Path("build/device-network")
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    root = Path(tmp)
    for name in ("esp_event", "esp_netif", "esp_sntp", "esp_wifi", "esp_wifi_default", "nvs", "read_pico_transfer"):
        (root / (name+".h")).touch()
    books = root / "books"
    books.mkdir()
    (root/"fonts").mkdir()
    shutil.copyfile("spec/assets/ChillDuanSansVF.ttf", root/".staged")
    for name in ("a.txt", "b.txt"):
        (books / name).write_text("测试读者键和外设\n"*1000)
    flags = f"-I{root} -fsanitize=address,undefined -fno-omit-frame-pointer"
    subprocess.run(["sh", "tools/device_host.sh", "tests/device_network.c", out/"test"],
                   check=True, env={**os.environ, "CFLAGS": flags})
    subprocess.run([out/"test", root],check=True,env={**os.environ, "UBSAN_OPTIONS":"halt_on_error=1"})
