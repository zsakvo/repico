"""Exercise both firmware bytecode and source with Micro QuickJS and real card files.

Only the service implementation is a deterministic fixture. The JS engine,
manifest parser, capability bindings, storage and UI are production code.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import shutil
import tempfile

HERE = Path(__file__).resolve().parent
BASE = dict(id="org.example.test", name="test", sdk=1, version="1.0.0",
            permissions=dict(required=[], optional=[]), origins=[])
PROGRAM = r"""
function check(ok) { if (!ok) throw new Error("check failed"); }
function expect(fn, code, retryable) {
    try { fn(); } catch (e) {
        check(e.code===code && e.retryable===retryable);
        return;
    }
    throw new Error("missing exception");
}
function createApp(sdk) {
    check(typeof __dispatch==="undefined" && typeof __pico==="undefined" &&
          typeof pico==="undefined" && typeof app==="undefined" &&
          typeof storage==="undefined" && typeof console==="undefined" &&
          typeof print==="undefined" && typeof ui==="undefined" &&
          typeof sys==="undefined" && typeof net==="undefined" &&
          typeof fs==="undefined" && typeof host==="undefined" &&
          typeof setTimeout==="undefined" && typeof binding==="undefined");
    var shifts = [144364712, -1, -2147483648, 2147483647, 0, 1, -7429011];
    for (var i=0;i<shifts.length;i++) {
        for (var j=-32;j<=63;j++) {
            check((shifts[i]<<j) === ((shifts[i]*Math.pow(2,j&31))|0));
        }
    }
    var n, step=0, u=sdk.ui, t, renders=0;
    return {
        onStart:function(context) {
            check(context && sdk.clock.now().year>2020 && sdk.clock.monotonic()>0);
            n=sdk.store.get("hello",0);
            check(sdk.store.get("missing","default")==="default");
            expect(function(){u.grid({columns:0,items:[]});},"INVALID",false);
            expect(function(){u.button("", "empty");},"INVALID",false);
            expect(function(){sdk.accounts.open({});},"UNSUPPORTED",false);
            expect(function(){sdk.net.connect();},"DENIED",false);
            t=sdk.library.pick();
            check(t===1 && sdk.tasks.cancel(t));
            expect(function(){sdk.library.pick();},"BUSY",true);
        },
        onEvent:function(e) {
            if (e.type==="progress") {
                check(e.taskId===t && e.total===null && step%2===0);
                step++;
            } else if (e.type==="result") {
                check(e.taskId===t && !sdk.tasks.cancel(t));
                if (step===1) {
                    check(!e.ok && e.error.code==="CANCELLED" && renders===1);
                    t=sdk.library.pick();
                    check(t===2);
                } else check(step===3 && e.ok && e.value.bookId==="fixture");
                step++;
            } else if (e.type==="swipe") {
                check(e.direction==="left");
            } else if (e.type==="action") {
                check(e.id==="click" && step===4);
                sdk.store.set("hello",++n);
            } else if (e.type==="back") {
                if (step===4) { step++; return true; }
            } else throw new Error("unknown event");
        },
        onStop:function(reason) { check(reason==="exit"); sdk.store.set("stopped",true); },
        render:function() {
            renders++;
            expect(function(){sdk.store.set("wrong",1);},"DENIED",false);
            expect(function(){sdk.tasks.cancel(1);},"DENIED",false);
            expect(function(){sdk.library.pick();},"DENIED",false);
            return u.page({title:"测试",children:[
                u.text("counter="+n+" step="+step),u.button("click","increment"),
                u.grid({columns:4,items:[{label:"○"},{label:"●"},{label:"＋"},{label:""}]})
            ]});
        }
    };
}
"""


def exercise(root, flags):
    exe = root / "cli"
    build = [HERE / "build.sh", exe]
    environment = dict(os.environ, CFLAGS=flags, UBSAN_OPTIONS="halt_on_error=1")
    subprocess.run([*build, HERE / "bridge32.c"], check=True, env=environment)
    qr = root / "qr.raw"
    subprocess.run([exe, qr], check=True, env=environment)
    if sys.platform == "darwin" and shutil.which("swift"):
        subprocess.run(["swift", HERE / "qr.swift", qr], check=True)
    subprocess.run(build, check=True, env=environment)
    package = root / BASE["id"]
    package.mkdir()
    manifest, source = package / "manifest.json", package / "main.js"
    manifest.write_text(json.dumps(BASE))
    source.write_text(PROGRAM)

    def run(*args, success=True):
        out = subprocess.run([exe, package, *args], text=True, capture_output=True,
                             env=environment, timeout=6)
        assert out.returncode == (0 if success else 1), (out.stdout, out.stderr)
        assert "runtime error:" not in out.stderr, out.stderr
        if success:
            assert not out.stderr, out.stderr
        return out.stdout

    result = run("sleep:1", "tap:40,232", "tap:644,232", "left:0,0,30,30", "key:1", "key:3")
    assert "counter=1 step=5" in result and "exit status=1" in result, result
    assert "region=40,176,604,56" in result and result.count("draw ") == 4, result
    db, = package.glob(".sdk-*/.store.json")
    assert json.loads(db.read_text()) == {"$hello": 1, "$stopped": True}
    assert "counter=1 step=0" in run("key:2")
    db.rename(db.with_suffix(".bak"))
    assert "counter=1 step=0" in run(), "interrupted replace must recover backup"
    original = db.read_bytes()
    db.with_suffix(".new").mkdir()
    run("sleep:1", "tap:40,232", success=False)
    assert db.read_bytes() == original, "failed save must leave last value readable"
    source.write_text(PROGRAM + "\n")
    assert "counter=0 step=0" in run(), "unsigned replacement must not inherit data"
    source.write_text("""
    function createApp(s) {
        return {
            onEvent:function(e) {
                if (e.type==="action") s.library.pick();
                if (e.type==="result" && e.ok) throw new Error("cancel missed");
            },
            render:function() {
                return s.ui.page({children:[
                    s.ui.grid({columns:2,imageRows:true,items:[{label:"pending"}]})
                ],footer:[s.ui.button("pick","Select")]});
            }
        };
    }
    """)
    result = run("tap:40,1089", "tap:40,1090", "key:3", "sleep:1")
    assert result.count("modal") == 1 and result.count("region=0,0,684,1216") == 3, result
    source.write_text(PROGRAM.split("function createApp")[0] + r"""
    function createApp(s) {
        var cancelled, next, svc, step=0, url="a";
        while (url.length<512) url+=url;
        return {
            onStart:function() {
                expect(function(){s.ui.qr("");},"INVALID",false);
                expect(function(){s.ui.qr("a\x00b");},"INVALID",false);
                expect(function(){s.ui.qr(url+"山");},"LIMIT",false);
                expect(function(){s.tasks.delay(0);},"INVALID",false);
                expect(function(){s.tasks.delay(1.5);},"INVALID",false);
                expect(function(){s.tasks.delay(600001);},"LIMIT",false);
                cancelled=s.tasks.delay(600000);
                expect(function(){s.tasks.delay(1);},"BUSY",true);
                check(s.tasks.cancel(cancelled) && !s.tasks.cancel(cancelled));
                svc=s.library.pick();
                check(svc===cancelled+1);
            },
            onEvent:function(e) {
                if (e.type==="progress") return;
                check(e.type==="result" && !s.tasks.cancel(e.taskId));
                if (e.taskId===cancelled) {
                    check(!step && !e.ok && !e.error.retryable && e.error.code==="CANCELLED");
                    next=s.tasks.delay(5);
                    check(next===svc+1);
                    step++;
                } else if (e.taskId===svc) {
                    check(step===1 && e.ok);
                    step++;
                } else {
                    check(step===2 && e.taskId===next && e.ok && e.value===null);
                    step++;
                }
            },
            render:function() {
                expect(function(){s.tasks.delay(1);},"DENIED",false);
                return s.ui.page({children:[s.ui.qr(url),s.ui.text("step="+step)]});
            }
        };
    }
    """)
    result = run("sleep:0", "sleep:25", "sleep:5")
    assert "step=2" in result and "step=3" in result and "二维码生成失败" not in result, result
    assert result.count("region=40,576,604,56") == 2, result
    source.write_text((HERE / "components.js").read_text())
    # Short final page, disabled pager ends, gaps and crossing a hit boundary.
    stable = run("tap:100,1020", "tap:520,1020", "tap:520,1020", "tap:520,1020",
                 "tap:340,1120", "press:39,260", "tap:40,260", "tap:100,1020")
    assert stable.count("1 / 2")==2 and stable.count("2 / 2")==1, stable
    assert stable.count("draw ")==3 and "question" not in stable, stable
    assert stable.count("text 248,1016")==3, stable
    # The unchanged button underneath the overlay cannot consume a tap or swipe.
    modal = run("tap:140,1120", "tap:520,1120", "left:500,410,90,410", "tap:470,690",
                "tap:520,1120", "tap:500,200", "tap:280,1125", "tap:140,1120", "key:1",
                "tap:60,260", "tap:40,112")
    for label in ["question","choice=accept","options","choice=second","toggle true","back=1"]:
        assert label in modal, modal
    # An action cannot enter the title area. Reject views that collide with the pager.
    source.write_text("""
    function createApp(s) {
        var rows=[];
        for (var i=0;i<9;i++) rows.push({title:"row"});
        return {render:function(){
            return s.ui.page({layout:"list",children:[s.ui.list({items:rows})],
                pager:s.ui.pager({page:1,total:2,next:"next"})});
        }};
    }
    """)
    run(success=False)
    source.write_text("app.register({});")
    run(success=False)
    source.write_text("function createApp(s){return {render:function(){for(;;){}}};}")
    assert "status=-3" in run(success=False)
    source.write_text(PROGRAM)
    manifest.write_text('{"name":"legacy"}')
    run(success=False)
    manifest.write_text(json.dumps(dict(BASE, sdk=2)))
    run(success=False)
    manifest.write_text(json.dumps(dict(BASE, origins=["https://example.com"],
                                         permissions=dict(required=["network"], optional=[]))))
    assert "status=-7" in run(success=False)


for extra in ["", "-DSCRIPT_TEXT_BRIDGE"]:
    with tempfile.TemporaryDirectory(dir=HERE) as directory:
        exercise(Path(directory), "-fsanitize=address,undefined -g -fno-omit-frame-pointer " + extra)
print("SDK runtime checks passed")
