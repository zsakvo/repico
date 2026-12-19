#!/usr/bin/env python3
"""Local-only browser remote for the native C reader. Run from pico-next."""
import argparse
import json
import secrets
import struct
import subprocess
import tempfile
import time
import zlib
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

HTML = """<!doctype html><html lang="zh"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>小纸 Pico · 本机预览</title><style>
body {margin:0;background:#e6e3dd;display:grid;place-content:center;height:100dvh}
img {display:block;width:min(92vw,calc((100dvh - 70px) * .5625));aspect-ratio:9/16;
background:#fff;touch-action:none;box-shadow:0 2px 20px #0002;user-select:none}
nav {display:flex;justify-content:space-between;margin-top:12px}
button {font:16px system-ui;padding:6px 12px;border:none;background:#fcfbf8;border-radius:7px}
</style><img draggable=false alt="小纸 Pico 固件画面"><nav>
<button data-k=3>上一页</button><button data-k=2>首页</button>
<button data-k=4>下一页</button><button data-k=5>返回</button></nav>
<script>
const panel=document.querySelector("img");
let serial=Promise.resolve(), press=[-1,0,0], url='', revision=-1, live=false;
function send(data) {
  const stamp=Math.round(performance.timeOrigin+performance.now());
  serial=serial.then(async()=>{
    const res=await fetch(location.href,{method:'POST',body:JSON.stringify([...data,revision,stamp])});
    if(res.status===204) return;
    if(!res.ok) throw new Error("本机进程已停止");
    revision=Number(res.headers.get('x-frame'));
    URL.revokeObjectURL(url);
    panel.src=url=URL.createObjectURL(await res.blob());
  });
}
function sample(ev) {
  const b=panel.getBoundingClientRect();
  return [1,Math.floor(684*(ev.clientX-b.left)/b.width),Math.floor(1216*(ev.clientY-b.top)/b.height)];
}
for(const el of document.querySelectorAll("img,button")){
  el.onpointerdown=e=>{
    if(live) return;
    live=true;el.setPointerCapture(e.pointerId);
    send(press=el===panel?sample(e):[Number(el.dataset.k),0,0]);
  };
  el.onpointermove=e=>{if(live&&el===panel&&e.buttons)send(press=sample(e))};
  el.onpointerup=e=>{live=false;send([0,0,0]);press=[-1,0,0]};
  el.onpointercancel=e=>{live=false;send([6,0,0]);send([0,0,0]);press=[-1,0,0]};
}
document.onkeydown=e=>{
  const k={ArrowLeft:3,ArrowRight:4,Home:2,Escape:5}[e.key];
  if(k&&!e.repeat){send([k,0,0]);send([0,0,0])}
};
send(press);
setInterval(()=>send(press),100);
</script></html>"""

def png(raw):
    def chunk(tag, body):
        return struct.pack(">I",len(body))+tag+body+struct.pack(">I",zlib.crc32(tag+body))
    head = struct.pack(">IIBBBBB",684,1216,4,0,0,0,0)
    scan = b"".join(b"\0"+raw[i:i+342] for i in range(0,len(raw),342))
    return b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",head)+chunk(b"IDAT",zlib.compress(scan,2))+chunk(b"IEND",b"")

class Preview(BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass
    def do_GET(self):
        if self.path != token:
            return self.send_error(404)
        self.send_response(200)
        self.send_header("Content-Type","text/html; charset=utf-8")
        self.end_headers()
        self.wfile.write(HTML.encode())
    def do_POST(self):
        global revision, client_offset, last_tick
        if self.path != token or self.headers.get('Origin') not in (None,origin):
            return self.send_error(403)
        try:
            size = int(self.headers['Content-Length'])
            if not 0 < size < 120:
                raise ValueError
            kind,x,y,last,stamp = json.loads(self.rfile.read(size))
            if type(stamp) is not int or not 0<=stamp<2**53:
                raise ValueError
            if not all(type(t) is int and abs(t)<100000000 for t in (kind,x,y,last)):
                raise ValueError
        except (TypeError,ValueError):
            return self.send_error(400)
        # Queue delays must not turn a short touch into a long press.
        now = int((time.monotonic()-start)*1000)
        if client_offset is None:
            client_offset = now-stamp
        last_tick = max(last_tick,min(now,stamp+client_offset))
        status,_,_ = command(kind,x,y,last_tick)
        if status == 1:
            revision += 1
        if revision == last:
            self.send_response(204)
            self.end_headers()
            return
        self.send_response(200)
        self.send_header("Content-Type","image/png")
        self.send_header("x-frame",str(revision))
        self.end_headers()
        self.wfile.write(png(frame.read_bytes()))

def command(kind, x=0, y=0, tick=None):
    now = tick if tick is not None else int((time.monotonic()-start)*1000)
    print(now,kind,x,y,file=reader.stdin,flush=True)
    for line in reader.stdout:
        if line.startswith("@pico "):
            return tuple(map(int,line.split()[1:]))
    raise RuntimeError("native reader process exited")

if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--check",action="store_true")
    args=parser.parse_args()
    out=Path("build/device")
    subprocess.run(["sh","tools/device_host.sh","tools/device_preview.c",out/"preview"],check=True)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        root=Path(tmp) if args.check else out
        for folder in ("sd/books","sd/covers","sd/fonts","sd/pico-apps","flash"):
            (root/folder).mkdir(exist_ok=True,parents=True)
        if args.check:
            (root/"sd/books/test.txt").write_text("第一章\n"+"山中有雨。\n"*200)
        frame=Path(tmp)/"frame.gray"
        start=time.monotonic()
        reader=subprocess.Popen([out/"preview",root/"sd",root/"flash",frame],
                                stdin=subprocess.PIPE,stdout=subprocess.PIPE,text=True)
        try:
            if args.check:
                assert command(-1) == (1,0,1)
                assert len(frame.read_bytes()) == 415872
                assert png(frame.read_bytes()).startswith(b"\x89PNG")
                command(1,110,1080)
                assert command(0) == (1,3,1)
                command(1,95,400)
                assert command(0) == (1,5,1)
                command(4)
                assert command(0) == (1,5,1)
                print("Native preview OK")
            else:
                token="/"+secrets.token_urlsafe(20)
                revision=last_tick=0
                client_offset=None
                with HTTPServer(("127.0.0.1",0),Preview) as server:
                    origin=f"http://127.0.0.1:{server.server_port}"
                    print(origin+token,flush=True)
                    server.serve_forever()
        except KeyboardInterrupt:
            pass
        finally:
            reader.stdin.close()
            reader.wait()
