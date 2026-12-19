"""Exercise real boot dispatch, PMIC hold and CST836U decoding without devices."""
import os
import json
from pathlib import Path
import subprocess
import tempfile


def function(file, declaration):
    source = Path(file).read_text()
    start = source.index(declaration)
    return source[start:source.index("\n}", start)+2]+"\n"


out = Path("build/device")
out.mkdir(exist_ok=True, parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    d = Path(tmp)
    for h in ("esp_err", "esp_timer", "read_pico", "driver/gpio", "driver/i2c_master",
              "freertos/FreeRTOS", "freertos/task"):
        header = d/(h+".h")
        header.parent.mkdir(exist_ok=True)
        header.touch()
    for dest, source, fn in (
        ("decoder", "factory/components/cst836u/cst836u.c", "esp_err_t cst836u_read("),
        ("poweroff", "factory/components/sy7636a/sy7636a.c", "esp_err_t sy7636a_power_off("),
        ("dispatch", "main/boot.c", "static void interact("),
        ("key", "main/idle.c", "static bool key_event("),
    ):
        (d/(dest+".inc")).write_text(function(source, fn))
    (d/"book.txt").write_text("第一章 试读\n" + "日月星辰江河湖海山川。\n"*3000)
    for owns in (False,True):
        key="org.test.reader" if owns else "org.test.normal"
        app = d/"pico-apps"/key
        app.mkdir(parents=True)
        (app/"manifest.json").write_text(json.dumps({
            "id":key,"name":"probe","sdk":1,"version":"1.0.0",
            "permissions":{"required":[],"optional":[]},"origins":[]}))
        (app/"main.js").write_text("""function createApp(sdk){
    var first=true;
    return {
        render:function(){return sdk.ui.page({title:"test",children:[]});},
        onEvent:function(e){
            if(e.type==="back" && first){first=false;return %s;}
            return false;
        }
    };
}""" % str(owns).lower())
    flags = f"-I{tmp} -Imain -fsanitize=address,undefined -fno-omit-frame-pointer"
    subprocess.run(["sh", "tools/device_host.sh", "tests/device_touch.c", out/"touch-test"],
                   check=True, env={**os.environ, "CFLAGS": flags})
    subprocess.run([out/"touch-test", tmp],check=True,env={**os.environ,"UBSAN_OPTIONS":"halt_on_error=1"})
