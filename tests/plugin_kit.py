"""End-to-end checks for a standalone Repico project. Optional native VM smoke test."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
CREATE = ROOT / "tools/create_plugin.py"
KEY = "org.example.counter"


def run(*cmd, cwd=ROOT, reject=None):
    result = subprocess.run(cmd, cwd=cwd, text=True, capture_output=True, timeout=150,
                            env=dict(os.environ, PYTHON=sys.executable, TEST_GRANT="1"))
    output = result.stdout + result.stderr
    if reject is None:
        assert result.returncode == 0, output
    else:
        assert result.returncode != 0 and reject in output, output
    return output


with tempfile.TemporaryDirectory() as tmp:
    work = Path(tmp)
    project = work / "我的 插件"
    kit = work / "create-repico.pyz"
    run(sys.executable, CREATE, "--export")
    shutil.copy(ROOT / "build/create-repico.pyz", kit)
    run(sys.executable, kit, project, "--id", KEY, "--name", "随手计数", cwd=work)
    run(sys.executable, CREATE, project, "--id", KEY, reject="不覆盖")
    run(sys.executable, CREATE, work / "bad", "--id", "org../escape", reject="反向域名")
    assert not (work / "bad").exists()
    run(sys.executable, CREATE, work / "counter", "--no-install")
    manifest = project / "manifest.json"
    original = manifest.read_bytes()
    assert json.loads(original)["name"] == "随手计数"
    assert json.loads((work / "counter/manifest.json").read_bytes())["id"] == KEY
    schema = json.loads((project / "repico/manifest.schema.json").read_bytes())
    assert schema["properties"]["icon"]["enum"] == (ROOT / "spec/assets/icon-names.txt").read_text().splitlines()
    native = (ROOT / "runtime/manifest.c").read_text().split("names[]={", 1)[1].split("};", 1)[0]
    assert schema["definitions"]["permissions"]["items"]["enum"] == sorted(re.findall('"([^"]+)"', native))
    print(run("node", ROOT / "tests/plugin_completions.mjs", cwd=project).strip())
    npm = shutil.which("npm")
    probe = project / "src/probe.ts"
    probe.write_text("""
import type { SDK, Task, Event, Stream } from "repico"
import { isResult } from "../repico/events"
declare const sdk: SDK
declare const event: Event
const request: Task<Stream> = sdk.net.request({url: "https://example.com", response: "stream"})
if (isResult(event, request) && event.ok) {
  sdk.assets.preview(event.value, { width: 200, height: 220 })
  // @ts-expect-error a stream cannot be displayed before decoding
  sdk.ui.image(event.value)
}
// @ts-expect-error unknown device capability
sdk.device.shutdown()
// @ts-expect-error unsupported style
sdk.ui.text("bad", {style: "bold"})
// @ts-expect-error no DOM
document.title = "test"
// @ts-expect-error POST requires a body
sdk.net.request({url: "https://example.com", response: "json", method: "POST"})
""", encoding="utf-8")
    run(npm, "run", "check", cwd=project)
    assert not (project / "dist").exists()
    probe.unlink()
    for doc in (project / "README.md", ROOT / "docs/plugin-development.md"):
        sample = doc.read_text(encoding="utf-8").split("```ts\n")[1].split("```")[0]
        probe.write_text(sample, encoding="utf-8")
        run(npm, "run", "check", cwd=project)
    probe.unlink()
    run(npm, "run", "build", cwd=project)
    archive = project / "dist" / (KEY + ".zip")
    first = archive.read_bytes()
    prefix = f"pico-apps/{KEY}/"
    with zipfile.ZipFile(archive) as z:
        assert sorted(z.namelist()) == [prefix + "main.js", prefix + "manifest.json"]
        assert z.read(prefix + "manifest.json") == original
        assert b"function createApp(" in z.read(prefix + "main.js")
        z.extractall(work)
    app = work / prefix
    reference = work / "reference.zip"
    run(sys.executable, ROOT / "tools/bundle_apps.py", "--package", app, "--out", reference)
    assert reference.read_bytes() == first
    probe.write_text("const invalid: number = 'x'\n")
    run(npm, "run", "build", cwd=project, reject="TS2322")
    probe.unlink()
    manifest.write_bytes(original.replace(b'"sdk": 1', b'"sdk": 1, "sdk": 1'))
    run(npm, "run", "build", cwd=project, reject="duplicate manifest key")
    manifest.write_bytes(original)
    assert archive.read_bytes() == first
    print("Type checks, manifest validation and exact firmware ZIP format passed")
    if "--vm" in sys.argv:
        cli = work / "cli"
        run(ROOT / "runtime/tests/build.sh", cli)
        log = run(cli, app, "tap:520,1120", "tap:140,1120", "key:1", "tap:520,1120", "key:2")
        assert "清空记录？" in log and "离目标还差 8 次" in log and "exit status=1" in log, log
        log = run(cli, app, "tap:140,1120", "tap:490,680", "key:2")
        assert "离目标还差 8 次" in log and "离目标还差 10 次" in log, log
        print("Micro QuickJS startup, tap, back, persistent count and reset passed")
