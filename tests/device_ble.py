"""Exercise production NimBLE client lifecycle and callbacks with synthetic radio events."""
from pathlib import Path
import subprocess
import tempfile

out=Path("build/device")
out.mkdir(exist_ok=True,parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    root=Path(tmp)
    for name in ("host/ble_hs","host/util/util","nimble/nimble_port","freertos/FreeRTOS",
                 "freertos/task","esp_timer","esp_rom_crc","nvs"):
        h=root/(name+".h")
        h.parent.mkdir(exist_ok=True,parents=True)
        h.touch()
    subprocess.run(["cc","-std=gnu11","-Wall","-Werror","-fsanitize=address,undefined","-g","-O1",
                    "-I"+tmp,"-Iplatform","-Imain","tests/device_ble.c","main/ble_hid.c","-o",root/"ble"],check=True)
    subprocess.run([root/"ble"],check=True)
