"""Run packaged ES5 on Micro QuickJS. Host services are test doubles."""
import os
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
packages = Path(sys.argv[1]) if len(sys.argv) > 1 else here.parents[1] / "sdk-apps"

with tempfile.TemporaryDirectory(dir=here) as tmp:
    root = Path(tmp)
    cli = root / "cli"
    subprocess.run([here / "build.sh", cli], check=True)

    def run(name, *events, replay=None):
        package = root / ("org.pico." + name)
        if not package.exists():
            package.mkdir()
            for file in ["manifest.json", "main.js"]:
                source = packages
                if name in {"desk", "readlist"} or packages.name == "sdk-apps" and name in {
                        "dictionary", "reading", "standby", "library"}:
                    source = here.parents[1] / "sdk-examples"
                shutil.copyfile(source / package.name / file, package / file)
        env = dict(os.environ, TEST_GRANT="1")
        if replay:
            env["TEST_REPLAY"] = "".join(method + " " + json.dumps(value) + "\n"
                                         for method, value in replay)
        result = subprocess.run([cli, package, *events, "key:2"],
                                env=env, timeout=8,
                                capture_output=True, text=True)
        assert result.returncode == 0 and not result.stderr, (result.stdout, result.stderr)
        assert "status=0" in result.stdout and "exit status=1" in result.stdout, result.stdout
        assert "region=0,0,684,1216" in result.stdout
        return result.stdout

    assert "开始" in run("desk")
    assert "暂停" in run("desk", "tap:340,410")
    assert "从书架添加" in run("readlist")
    assert "已点按 2 次" in run("hello", "tap:160,610", "tap:160,610")
    assert "已点按 2 次" in run("hello")
    assert "已触及 1 / 30" in run("hello", "tap:140,408", "tap:70,272", "tap:70,272")
    lookup = run("dictionary", "tap:70,304", "tap:340,1120", "sleep:1",
                 replay=[("dictionary.lookup", "一个")])
    assert 'replay dictionary.lookup ["a"]' in lookup and "一个" in lookup, lookup
    reading = run("reading", "sleep:1", "tap:510,208", "sleep:1", replay=[
        ("reading.days", {"today": 20600, "seconds": [540] + [0]*92, "streak": 1}),
        ("reading.excerpts", {"count": 1, "chapter": 0, "title": "测试书", "text": "摘录正文"})])
    assert "9 分钟" in reading and "摘录正文" in reading, reading
    standby = run("standby", "tap:150,410", "tap:340,1120", "sleep:1",
                  replay=[("standby.apply", True)])
    assert "replay standby.apply [2]" in standby and "下次锁屏时生效" in standby, standby
    catalog = ('<feed><entry><title>样书</title><link href="/sample.epub" '
               'rel="http://opds-spec.org/acquisition" type="application/epub+zip"/></entry></feed>')
    library = run("library", "tap:180,285", "sleep:1", "tap:230,208", "sleep:1", replay=[
        ("net.connect", True), ("net.request", catalog), ("net.connect", True),
        ("net.request", "fixture-stream"), ("imports.file", True)])
    assert "样书" in library and "replay imports.file" in library and "已导入" in library, library
    moves = run("go", "tap:350,300", "tap:530,1120", "tap:88,280",
                "tap:530,1120", "tap:150,1120")
    assert moves.count("已下 1 手") == 2 and moves.count("已下 2 手") == 1, moves
    assert "已下 1 手" in run("go")
    play = run("tiles", "left:600,150,80,150", "right:80,150,600,150",
               "up:300,800,300,150", "down:300,150,300,900")
    assert play.count("draw ") >= 2, play
    picker = run("covers", "tap:350,1120", "key:1", "sleep:1")
    assert "modal" in picker and "已取消" in picker, picker
    fonts = run("fonts", "tap:540,1030", "tap:540,1030", "tap:100,1030")
    assert "字体下载" in fonts and "2 / 2" in fonts and fonts.count("1 / 2") == 2, fonts
    login = run("weread")
    assert "微信读书" in login and "设备暂不支持此操作" in login, login
    challenge = [
        ("accounts.open", {"account": "fixture", "authenticated": False}),
        ("net.connect", True),
        ("net.request", {"uid": "test-id"}),
    ]
    steps = ["sleep:1", "tap:170,1120", "sleep:1"]
    cancel = run("weread", *steps, "key:1", "sleep:1", replay=challenge)
    assert "请用微信扫码并确认" in cancel and cancel.count("扫码登录") == 2, cancel
    complete = challenge + [
        ("net.request", {"authenticated": True, "persisted": False}),
        ("net.connect", True),
        ("net.request", {"books": [{"bookId": "1001", "title": "测试书"}]}),
        ("net.request", {"chapters": [{"chapterUid": "1", "title": "第一章", "wordCount": 80}]}),
    ]
    download = [
        ("imports.begin", {"tx": "fixture", "nextIndex": 0}),
        ("net.request", "123456"),
        ("net.request", "fixture-stream"),
        ("imports.append", {"nextIndex": 1}),
        ("imports.commit", {"bookId": "fixture"}),
    ]
    shelf = run("weread", *steps, "sleep:3050", "tap:140,325", "sleep:1",
                "tap:480,1120", "sleep:1", "sleep:1", replay=complete + download)
    assert "测试书" in shelf and "第一章" in shelf, shelf
    if packages.resolve() != (here.parents[1] / "sdk-apps").resolve():
        assert "下载到本地" in shelf and "已下载至本地书架" in shelf, shelf
        requests = [json.loads(line.split(" ", 2)[2])[0] for line in shelf.splitlines()
                    if line.startswith("replay net.request ")]
        assert requests[-2]["field"] == "psvts" and requests[-2]["response"] == "field"
        assert requests[-1]["method"] == "POST" and requests[-1]["response"] == "stream"
print("Packaged app smoke tests passed with fixture services")
