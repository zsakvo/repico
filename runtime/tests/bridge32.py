"""Run after activating ESP-IDF. Uses only an ephemeral QEMU image."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

tests = Path(__file__).resolve().parent
root = tests.parents[1]
idf = Path(os.environ["IDF_PATH"])
python = Path(os.environ["IDF_PYTHON_ENV_PATH"]) / 'bin/python'
qemu = sys.argv[1] if len(sys.argv)>1 else "qemu-system-xtensa"
with tempfile.TemporaryDirectory(dir=tests) as temp:
    app = Path(temp)
    (app / "main").mkdir()
    (app / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 3.22)
set(COMPONENTS main)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(bridge)
""")
    (app / "sdkconfig.defaults").write_text("""CONFIG_ESP_MAIN_TASK_STACK_SIZE=32768
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_COMPILER_OPTIMIZATION_PERF=y
CONFIG_SPIRAM=y
CONFIG_SPIRAM_USE_MALLOC=y
CONFIG_SPIRAM_MODE_QUAD=y
CONFIG_ESP_SYSTEM_PANIC_PRINT_HALT=y
""")
    (app / "main/CMakeLists.txt").write_text(f"""set(ROOT "{root}")
file(GLOB ENGINE "${{ROOT}}/runtime/vendor/*.c")
idf_component_register(SRCS "${{ROOT}}/runtime/tests/bridge32.c" "${{ROOT}}/runtime/tests/fake_services.c"
    "${{ROOT}}/runtime/shapes.c" ${{ENGINE}} REQUIRES esp_timer vfs
    INCLUDE_DIRS "${{ROOT}}/runtime" "${{ROOT}}/runtime/vendor" "${{ROOT}}/ui"
                  "${{ROOT}}/spec" "${{ROOT}}/reader")
target_compile_options(${{COMPONENT_LIB}} PRIVATE -Wno-error)
""")
    subprocess.run([python, idf/'tools/idf.py', '-DIDF_TARGET=esp32s3', 'build'], cwd=app, check=True)
    build = app / "build"
    subprocess.run([python, '-m', 'esptool', '--chip', 'esp32s3', 'merge-bin', '-o', 'image.bin',
                    '--pad-to-size', '4MB', '@flash_args'], cwd=build, check=True)
    efuse = bytearray(1024)
    efuse[38] = 0x0c  # ESP32-S3 revision 0.3
    (build / 'efuse.bin').write_bytes(efuse)
    with subprocess.Popen([qemu, '-machine', 'esp32s3', '-m', '8M',
                           '-drive', 'file=efuse.bin,if=none,format=raw,id=efuse',
                           '-global', 'driver=nvram.esp32s3.efuse,property=drive,value=efuse',
                           '-global', 'driver=timer.esp32s3.timg,property=wdt_disable,value=true',
                           '-nographic', '-serial', 'mon:stdio',
                           '-drive', 'file=image.bin,if=mtd,format=raw', '-no-reboot'],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, cwd=build) as proc:
        try:
            stdout = proc.communicate(timeout=10)[0]
        except subprocess.TimeoutExpired:
            proc.terminate()
            stdout = proc.communicate()[0]
        print(stdout.decode(errors='replace'))
        assert b'BRIDGE_CLOSURE_OK' in stdout
