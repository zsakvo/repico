from pathlib import Path
import subprocess
import tempfile

out = Path("build/device")
out.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    target = Path(tmp)/"hid"
    subprocess.run(["cc","-std=c11","-fsanitize=address,undefined","-g","-O1",
        "-Wall","-Wextra","-Werror","-Iplatform","-Imain","tests/device_hid.c",
        "main/ble_hid.c","-o",target],check=True)
    subprocess.run([target],check=True)
