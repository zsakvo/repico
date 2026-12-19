import { chromium } from "playwright-core"
import assert from "node:assert/strict"
import { zipSync, unzipSync, strToU8 } from "fflate"
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { tmpdir } from "node:os"
import { join } from "node:path"
import { pathToFileURL } from "node:url"

const work=mkdtempSync(join(tmpdir(),"repico-offline-"))
const file=join(work,"小纸 Pico 模拟器.html")
const url=pathToFileURL(file).href
const requests=new Set()
let browser
const errors=[]
try {
  const archive=unzipSync(readFileSync("../build/repico-web.zip"))
  assert.deepEqual(Object.keys(archive),["repico-web.html"])
  const html=readFileSync("../build/repico-web.html")
  assert(Buffer.from(archive["repico-web.html"]).equals(html))
  writeFileSync(file,html)
  browser=await chromium.launch(process.env.CHROME ? {executablePath:process.env.CHROME} : {channel:"chrome"})
  const context=await browser.newContext({viewport:{width:1360,height:840},offline:true})
  context.on("request",r=>requests.add(r.url()))
  const page=await context.newPage()
  page.setDefaultTimeout(5000)
  page.on("pageerror",err=>errors.push(String(err)))
  page.on("console",msg=>{if(msg.type()==="error") errors.push(msg.text())})
  const route=n=>page.waitForSelector('#screen[data-route="'+n+'"]')
  const tap=async(x,y)=>{
    const box=await page.locator("#screen").boundingBox()
    await page.mouse.click(box.x+x*box.width/684,box.y+y*box.height/1216)
  }
  const home=async()=>{await page.keyboard.press("Home");await route(0)}
  const play=async(name,n=-1)=>{
    await page.getByRole("button",{name:"打开 "+name,exact:true}).click()
    await route(n)
  }
  const frame=()=>page.locator("#screen").evaluate(c=>c.toDataURL())
  const choose=async(name,buffer)=>{
    await page.setInputFiles("#file",{name,mimeType:"application/zip",buffer})
    await page.waitForSelector("dialog[open]")
    await page.click("#ok")
    await page.waitForSelector("#drop:enabled")
  }
  const ready=async()=>{await page.waitForSelector("#status.ready");await route(0)}
  await page.goto(url)
  await ready()
  assert.equal(await page.locator(".item").count(),4)
  await tap(122,1084);await route(3)
  await home()
  await tap(216,419);await route(5)
  const front=await frame()
  await page.keyboard.press("ArrowRight")
  await page.waitForTimeout(200)
  assert.notEqual(await frame()===front,true)
  await home()
  console.log("WASM boot, bookshelf, reading and page turn passed")
  await play("阅读手记",-2)
  await tap(490,1120);await route(-1)
  await home()
  await play("2048")
  await home()
  // Both a new worker and a newly created Device must restore the previously granted bits.
  await page.reload()
  await ready()
  await play("阅读手记")
  await home()
  await page.click("#restart")
  await route(0)
  await play("阅读手记")
  await home()
  console.log("Built-in plugins and permission persistence across reload and restart passed")
  const [download]=await Promise.all([page.waitForEvent("download"),page.click("#example")])
  assert.equal(download.suggestedFilename(),"org.example.calendar.zip")
  const pkg=readFileSync(await download.path())
  assert(pkg.equals(readFileSync("../build/web-tools/site/org.example.calendar.zip")))
  await choose("example.zip",pkg)
  await play("月历")
  await home()
  await page.reload()
  await ready()
  assert.equal(await page.locator(".item").count(),5)
  await tap(535,1098);await route(2)
  await tap(480,205)
  await page.waitForTimeout(150)
  await tap(184,350)
  await route(-1)
  await page.click("#restart")
  await route(0)
  await home()
  const id="org.test.count", root="pico-apps/"+id+"/"
  const testZip=Buffer.from(zipSync({
    [root+"manifest.json"]:strToU8(JSON.stringify({id,name:"测试计数",version:"1.0.0",sdk:1,permissions:{required:[],optional:[]},origins:[]})),
    [root+"main.js"]:strToU8(`function createApp(sdk) {
      var n = sdk.store.get("n",0);
      return {
        onEvent:function(e) { if(e.type==="action")sdk.store.set("n",++n); },
        render:function(){return sdk.ui.page({title:"测试",children:[sdk.ui.button("add","计数 "+n)]})}
      };
    }`)
  }))
  await choose("test.zip",testZip)
  await play("测试计数")
  const before=await frame()
  await tap(330,210)
  await page.waitForTimeout(280)
  await route(-1)
  const after=await frame()
  assert.notEqual(before===after,true)
  await home()
  await page.reload()
  await ready()
  await play("测试计数")
  assert.equal(await frame()===after,true)
  await home()
  await page.getByRole("button",{name:"卸载 测试计数"}).click()
  await page.click("#ok")
  await page.waitForSelector("#toast:text('插件已卸载')")
  await page.reload()
  await ready()
  assert.equal(await page.locator(".item").count(),5)
  console.log("Install, launch, storage across reload and removal passed")
  await page.setInputFiles("#file",{name:"invalid.zip",mimeType:"application/zip",buffer:Buffer.from("bad zip")})
  await page.waitForSelector("#toast.error")
  assert.equal(await page.locator(".item").count(),5)
  const invalid=Buffer.from(zipSync({
    [root+"manifest.json"]:strToU8(JSON.stringify({id,name:"测试",version:"1.0.0",sdk:1,permissions:{required:[],optional:[]},origins:[]})),
    [root+"main.js"]:strToU8("function createApp(sdk){ ??? }")
  }))
  await page.setInputFiles("#file",{name:"syntax.zip",mimeType:"application/zip",buffer:invalid})
  await page.waitForSelector("#toast:text('Micro QuickJS')")
  assert.equal(await page.locator(".item").count(),5)
  if (process.env.REPICO_ZIP) {
    await choose("counter.zip",readFileSync(process.env.REPICO_ZIP))
    await play("随手计数")
    await tap(490,1120)
    await home()
    console.log("Standalone TypeScript scaffold package passed")
  }
  await page.click("#books")
  await choose("随笔.txt",Buffer.from("第一章 窗外\n窗外的雨停了。"))
  await play("随笔.txt",5)
  await home()
  const epub = zipSync({
    "mimetype":strToU8("application/epub+zip"),
    "META-INF/container.xml":strToU8('<container><rootfiles><rootfile full-path="book.opf"/></rootfiles></container>'),
    "book.opf":strToU8('<package><metadata><dc:title>小书</dc:title></metadata><manifest><item id="x" href="x.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="x"/></spine></package>'),
    "x.xhtml":strToU8("<html><body><h1>第一章</h1><p>早上好。</p></body></html>")
  })
  await choose("小书.epub",Buffer.from(epub))
  await play("小书.epub",5)
  await home()
  await page.setViewportSize({width:390,height:844})
  await page.click("#fullscreen")
  assert(await page.locator("body.focus").count())
  await page.keyboard.press("Escape")
  assert.deepEqual(errors,[])
  await page.close()
  const reopened=await context.newPage()
  await reopened.goto(url)
  await reopened.waitForSelector("#status.ready",{timeout:5000})
  assert(await reopened.getByRole("button",{name:"打开 月历"}).count())
  await reopened.click("#books")
  assert(await reopened.getByRole("button",{name:"打开 随笔.txt"}).count())
  assert.deepEqual([...requests].filter(u=>!u.startsWith("blob:") && !u.startsWith("data:")),[url])
  console.log("Single HTML from file:// with network disabled, offline download and reopen passed")
  console.log("Malformed ZIP rejection, book import and mobile focus passed")
} finally {
  console.log(errors)
  await browser?.close()
  rmSync(work,{recursive:true,force:true})
}
