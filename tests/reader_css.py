"""Generate entirely synthetic EPUB page designs and verify computed styles."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED, ZIP_STORED
import os, struct, subprocess, tempfile, zlib

ROOT=Path(__file__).resolve().parents[1]

def png(w,h,ink):
    def chunk(tag,data):
        return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
    header=struct.pack('>IIBBBBB',w,h,8,0,0,0,0)
    rows=[]
    for y in range(h):
        row=bytes(ink(x,y) for x in range(w))
        rows.append(b'\0'+row)
    return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',header)+chunk(b'IDAT',zlib.compress(b''.join(rows)))+chunk(b'IEND',b'')

def build_book(path,large=False):
    css="""
    html,body{padding:.5em;height:95%}
    p{text-align:justify;text-indent:2em;line-height:130%} div{margin:0}
    div.head{text-align:right;text-indent:0}
    p.ribbon{float:left;text-align:left;text-indent:0;background-image:url(../img/tag.png);
      background-size:2.7em 5em;padding:2em 2em 1.8em 2.4em;margin:20% 0 0 -1.6em;
      width:1.5em;line-height:100%;color:white;font-size:.8em}
    img.vignette{width:70%}
    h2.heading{text-align:center;text-indent:0;font-size:1em;width:60%;margin:-15% auto 2em 0}
    .small{color:#282523} h2.heading > span.big{font-size:1.3em;color:#696150}
    body.dark{padding:25% 10% 0;background-image:url(../img/night.png);background-size:cover}
    h1.name{text-align:center;text-indent:0;font-size:1.2em;margin:0 0 1em 0;color:#ff9}
    .box{padding:1em} p.blurb{color:#f9ddd2;margin:0}
    body.divider{background-image:url(../img/night.png);background-size:100% 100%;padding:60% 0 0 0}
    h1.number{background-image:url(../img/seal.png);background-size:10em 10em;
      padding:2.5em;text-align:center;color:white;font-size:1.4em}
    h1.number span {font-size:1.6em}
    .secret{display:none} p.right{text-align:right} .left{text-align:left!important;text-indent:0}
    """
    body='山路曲折，风吹过松林，树旁的少年望见了一行大雁。'
    pages=[
       f'<body><div class="head"><p class="ribbon">山<br/>川</p><img class="vignette" src="../img/peak.png"/></div><h2 class="heading"><span class="small">第一章</span><br/><span class="big">山水之间</span></h2>'+f'<p>{body}</p>'*60+'</body>',
       '<body class="dark"><h1 class="name">介绍</h1><div class="box">'+f'<p class="blurb">{body}</p>'*18+'</div></body>',
       '<body class="divider"><h1 class="number">卷<br/><span>三</span></h1></body>',
       '<body><p class="right">落款</p><div class="secret"><p>隐藏</p><img src="../img/peak.png"/></div><hr/><p class="left" style="text-align:center">靠左</p><p id="end">正文</p></body>'
    ]
    if large: pages.extend(['<body><p>远处</p></body>']*12)
    with ZipFile(path,'w',compression=ZIP_DEFLATED) as z:
        z.writestr('META-INF/container.xml','<rootfile full-path="p.opf"/>')
        items=[]
        spine=[]
        for i,page in enumerate(pages):
            inline='<style> #end {text-align:center} </style>' if i==3 else ''
            z.writestr(f'chap/{i}.xhtml',f'<html><head><link href="../style/main.css" rel="stylesheet"/>{inline}</head>{page}</html>')
            items.append(f'<item id="c{i}" href="chap/{i}.xhtml"/>')
            spine.append(f'<itemref idref="c{i}"/>')
        z.writestr('p.opf','<package><manifest>'+''.join(items)+'</manifest><spine>'+''.join(spine)+'</spine></package>')
        z.writestr('style/main.css',css)
        z.writestr('img/tag.png',png(54,100,lambda x,y: 32))
        z.writestr('img/night.png',png(144,216,lambda x,y: 35+(x+y)%5))
        z.writestr('img/seal.png',png(110,110,lambda x,y: 88 if 2050<(x-55)**2+(y-55)**2<2200 else 42))
        z.writestr('img/peak.png',png(288,288,lambda x,y: 92 if abs(x-144)<y//2+15 and y<263 else 245))
        if large: z.writestr('padding',bytes(4194304),compress_type=ZIP_STORED)

if __name__=='__main__':
    with tempfile.TemporaryDirectory(dir=ROOT/'tests',prefix='css-') as tmp:
        root=Path(tmp)
        cmd=[os.getenv('CC','cc'),'-std=gnu11','-Wall','-Wextra','-Werror','-g','-O1',
             '-fsanitize=address,undefined','-Ireader',*sorted((ROOT/'reader').glob('*.c')),
             'tests/reader_css.c','-o',root/'check']
        subprocess.run(cmd,cwd=ROOT,check=True)
        for large in (False,True):
            name='lazy.epub' if large else 'small.epub'
            build_book(root/name,large)
            subprocess.run([root/'check',name],cwd=root,check=True,env={**os.environ,'UBSAN_OPTIONS':'halt_on_error=1'})
