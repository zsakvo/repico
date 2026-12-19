"""Run the example in the production VM with deterministic transport replies."""
from pathlib import Path
import json
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)


def replay(app, replies, *events):
    transcript = "".join(k + " " + json.dumps(v, ensure_ascii=False) + "\n" for k, v in replies)
    r = subprocess.run([cli,app,*events],capture_output=True,text=True,
                       env={**os.environ,"TEST_REPLAY":transcript,"TEST_GRANT":"1"})
    assert r.returncode==0, r.stdout + r.stderr
    calls=[line.split(" ",2) for line in r.stdout.splitlines() if line.startswith("replay ")]
    assert [x[1] for x in calls]==[x[0] for x in replies], r.stdout
    return r.stdout,[json.loads(x[2]) for x in calls]


def load(value):
    return [("net.connect",True),("net.request",value)]


with tempfile.TemporaryDirectory() as tmp:
    cli=Path(tmp)/"vm"
    subprocess.run(["sh","runtime/tests/build.sh",cli],check=True)
    app=Path(tmp)/"org.pico.library"
    shutil.copytree("sdk-examples/org.pico.library",app)
    page="<feed>"+"".join(
        f'<entry><title>第{i}本</title><link type="application/atom+xml" rel="subsection" href="/book/{i}"/></entry>'
        for i in range(9))+"</feed>"
    book=('<feed><entry><title>云与水</title><link rel="http://opds-spec.org/acquisition" '
          'href="download.epub" type="application/epub+zip"/></entry></feed>')
    saved=load("asset")+[("imports.file",{"bookId":"b1"})]
    output,calls=replay(app,load(page)+load(book)+saved,
        "tap:80,280","sleep:1","left","tap:80,220","sleep:1","tap:80,220","sleep:1","key:1")
    assert "已导入" in output and "2 / 2" in output
    assert calls[3][0]["url"]=="https://www.gutenberg.org/book/7"
    assert calls[5][0]["url"]=="https://www.gutenberg.org/book/download.epub"
    assert calls[6]==["asset",{"name":"云与水.epub"}]
    output,_=replay(app,load(book.replace("download.epub","https://evil.example/file")),
                    "tap:80,280","sleep:1")
    assert "没有可导入的图书" in output
    output,_=replay(app,[],"tap:550,210")
    assert "尚未配置 WebDAV" in output

    main=app/"main.js"
    main.write_text(main.read_text().replace('var dav = "";','var dav = "https://library.example/books";'))
    manifest=app/"manifest.json"
    meta=json.loads(manifest.read_text())
    meta["origins"].append("https://library.example")
    manifest.write_text(json.dumps(meta,ensure_ascii=False))
    dav='''<d:multistatus xmlns:d="DAV:">
        <d:response><d:href>/books/</d:href><d:collection/></d:response>
        <d:response><d:href>/books/../bad.txt</d:href></d:response>
        <d:response><d:href>/books/first/</d:href><d:collection/></d:response>
        </d:multistatus>'''
    files='''<D:multistatus xmlns:D="DAV:">
        <D:response><D:href>/books/first/a.txt</D:href>
        <D:displayname>山海.txt</D:displayname></D:response></D:multistatus>'''
    output,calls=replay(app,load(dav)+load(files)+saved,
        "tap:550,210","tap:90,280","sleep:1","tap:90,220","sleep:1","tap:90,220","sleep:1")
    assert calls[1][0]["method"]==calls[3][0]["method"]=="PROPFIND"
    assert calls[5][0]=={"url":"https://library.example/books/first/a.txt","method":"GET","response":"stream"}
    assert calls[6]==["asset",{"name":"山海.txt"}] and "已导入" in output
print("OPDS and WebDAV VM replay passed")
