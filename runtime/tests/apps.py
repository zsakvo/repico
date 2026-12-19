"""Run packaged ES5 on Micro QuickJS. Host services are test doubles."""
import base64
import hashlib
import os
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

def encode_shards(plain, parts):
    encoded = bytearray(base64.urlsafe_b64encode(plain).rstrip(b"="))
    n = len(encoded)
    if n >= 11:
        tail_len = min(4, (n + 9) // 10)
        decimal = ""
        for b in reversed(encoded[n - tail_len:]):
            decimal += str(sum((1 << (2 * bit)) for bit in range(8) if (b >> bit) & 1))
        modulus = n - tail_len - 2
        step = len(str(modulus))
        pos = []
        i = 0
        while len(pos) < 10 and i + step < len(decimal):
            pos.append(int(decimal[i:i + step]) % modulus)
            pos.append(int(decimal[i + 1:i + 1 + step]) % modulus)
            i += step
        for pair in range(2, len(pos) + 1, 2):
            for delta in (0, 1):
                a, b = pos[pair - 1] + delta, pos[pair - 2] + delta
                if a < n and b < n:
                    encoded[a], encoded[b] = encoded[b], encoded[a]
    elif n >= 4:
        encoded[0], encoded[2] = encoded[2], encoded[0]
        encoded[1], encoded[3] = encoded[3], encoded[1]
    joined = b"X" + bytes(encoded)
    total = len(joined)
    shards = []
    for idx in range(parts):
        part = joined[idx * total // parts:(idx + 1) * total // parts]
        digest = hashlib.md5(part).hexdigest().upper().encode("ascii")
        shards.append((digest + part).decode("ascii"))
    return shards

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
    # Exercise real VM parsing and book detail rendering with a long directory.
    for count in (64, 512):
        chapters = [{"chapterUid": i+1, "title": f"测试章节{i+1}", "wordCount": 80,
                     "level": 1, "chapterIdx": i, "extra": "x"*48} for i in range(count)]
        toc = run("weread", "sleep:1", "sleep:1", "sleep:1", "tap:140,325", "sleep:1",
                  replay=[("accounts.open", {"account": "fixture", "authenticated": True, "accountId": "A"}),
                          *complete[-3:-1], ("net.request", {"data": [{"chapters": chapters}]})])
        assert "测试章节1" in toc and str(count) in toc, toc
    e0, e1, e3 = encode_shards(
        "<html><body><h2>第一章</h2><p>春风拂面&amp;细雨绵绵。</p></body></html>".encode("utf-8"), 3
    )
    download = [
        ("imports.begin", {"tx": "fixture", "nextIndex": 0}),
        ("net.request", "123456"),
        ("net.request", e0),
        ("net.request", e1),
        ("net.request", e3),
        ("imports.append", {"nextIndex": 1}),
        ("imports.commit", {"bookId": "fixture"}),
    ]
    shelf = run("weread", *steps, "sleep:3050", "tap:140,325", "sleep:1",
                "tap:480,1120", "sleep:2", "sleep:2", "sleep:2", "sleep:2", "sleep:2", replay=complete + download)
    assert "测试书" in shelf and "第一章" in shelf, shelf
    if packages.resolve() != (here.parents[1] / "sdk-apps").resolve():
        assert "下载到本地" in shelf and "已下载至本地书架" in shelf, shelf
        requests = [json.loads(line.split(" ", 2)[2])[0] for line in shelf.splitlines()
                    if line.startswith("replay net.request ")]
        assert requests[-4]["field"] == "psvts" and requests[-4]["response"] == "field"
        assert requests[-3]["url"].endswith("/e_0") and requests[-3]["response"] == "text"
        assert requests[-2]["url"].endswith("/e_1") and requests[-2]["response"] == "text"
        assert requests[-1]["url"].endswith("/e_3") and requests[-1]["response"] == "text"
        appends = [json.loads(line.split(" ", 2)[2])[1] for line in shelf.splitlines()
                   if line.startswith("replay imports.append ")]
        assert len(appends) == 1 and appends[0]["title"] == "第一章"
        assert appends[0]["text"] == "　　春风拂面&细雨绵绵。", appends[0]
        # Regression check: multi-kilobyte Chinese XHTML chapter decodes cleanly
        # within Micro QuickJS heap and timeout bounds.
        big_para = "<p>山路曲折，风吹过松林，树旁的少年望见了一行大雁&amp;远山。</p>"
        big_html = ("<html><body><h2>第一章</h2>" + big_para * 240 + "</body></html>").encode("utf-8")
        be0, be1, be3 = encode_shards(big_html, 3)
        big_dl = [
            ("imports.begin", {"tx": "fixture-big", "nextIndex": 0}),
            ("net.request", "654321"),
            ("net.request", be0),
            ("net.request", be1),
            ("net.request", be3),
            ("imports.append", {"nextIndex": 1}),
            ("imports.commit", {"bookId": "fixture-big"}),
        ]
        big_out = run("weread", *steps, "sleep:3050", "tap:140,325", "sleep:1",
                      "tap:480,1120", *(["sleep:2"] * 24), replay=complete + big_dl)
        assert "已下载至本地书架" in big_out, big_out
        big_appends = [json.loads(line.split(" ", 2)[2])[1] for line in big_out.splitlines()
                       if line.startswith("replay imports.append ")]
        assert len(big_appends) == 1 and big_appends[0]["text"].count("一行大雁&远山。") == 240
print("Packaged app smoke tests passed with fixture services")
