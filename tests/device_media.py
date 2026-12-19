"""Test the product cancellation paths and factory card snapshot on synthetic media."""
import os
from pathlib import Path
import subprocess
import tempfile

def function(source, declaration):
    start = source.index(declaration)
    return source[start:source.index("\n}", start)+2]+"\n"

out = Path("build/device")
out.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    directory = Path(tmp)
    # Compile the actual poller and snapshot logic without importing panel or SDMMC drivers.
    sd = Path("factory/components/read_pico/read_pico_sd.c").read_text()
    boot = Path("main/boot.c").read_text()
    (directory/"esp_err.h").write_text("typedef int esp_err_t;\n")
    (directory/"poll.inc").write_text(
        function(sd, "static void observe_media_locked") +
        function(sd, "esp_err_t read_pico_sd_get_info") +
        function(boot, "static bool media_changed") +
        function(boot, "static bool poll_open"))
    (directory/"hook.h").write_text("""#include <stdio.h>
FILE *test_open(const char *path, const char *mode);
#define fopen test_open
""")
    for n in range(3):
        (directory/f"book-{n}.txt").write_text("第一章 岸边\n开篇\n第二章 江畔\n" + "山中明月。\n"*3000)
    flags = f"-I{tmp} -include {tmp}/hook.h -fsanitize=address,undefined -fno-omit-frame-pointer"
    subprocess.run(["sh", "tools/device_host.sh", "tests/device_media.c", out/"media-test"],
                   check=True, env={**os.environ, "CFLAGS": flags})
    subprocess.run([out/"media-test", tmp],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
