import createDevice from "../build/web-tools/site/repico.mjs"
import firmware from "../build/web-tools/site/repico.wasm"
import samplePlugins from "../build/web-tools/site/samples.zip"
import { sha256 } from "@noble/hashes/sha256"
import { pbkdf2 } from "@noble/hashes/pbkdf2"
import sample from "./samples.txt"

const apps = "/card/pico-apps/", books = "/card/books/"
let wasm, fs, pending, revision = 0, route, pressed, persistent = true
let queue = Promise.resolve()
const send = (type, fields = {}) => postMessage({type,...fields})
const exists = path => fs.analyzePath(path).exists
const call = (fn, path) => wasm.ccall("web_"+fn,"number",["string"],[path])
const sync = load => new Promise((resolve,reject) =>
  fs.syncfs(load, err => err ? reject(err) : resolve()))
async function save() {
  if (!persistent) return
  try { await sync(false) }
  catch {
    persistent = false
    send("temporary")
  }
}

function tick(kind = -1, x = 0, y = 0) {
  const next = wasm._web_step(performance.now(),kind,x,y)
  if (next < 0) throw Error("固件绘制失败，请重启模拟器")
  const state = wasm._web_route()
  if (state !== route) send("route",{route:state})
  route = state
  if (revision === next) return
  revision = next
  const start = wasm._web_frame()
  const pixels = wasm.HEAPU8.slice(start,start+684*608)
  postMessage({type:"frame",pixels},[pixels.buffer])
}

function inventory() {
  const plugins = []
  for (let i=0; i<96; i++) {
    const ptr = wasm._web_path(i)
    if (!ptr) break
    const path = wasm.UTF8ToString(ptr)
    const meta = JSON.parse(fs.readFile(path,{encoding:"utf8"}))
    plugins.push({name:meta.name,id:meta.id,version:meta.version,icon:meta.icon,
      size:fs.stat(apps+meta.id+"/main.js").size})
  }
  const titles = fs.readdir(books).filter(n=>!n.startsWith(".") && /\.(txt|epub)$/i.test(n))
    .map(name=>({name,id:name,size:fs.stat(books+name).size}))
  return {plugins,titles}
}

function scan() {
  pressed = null
  if (wasm._web_scan()<0) throw Error("无法挂载模拟存储卡")
  tick()
  send("list",inventory())
}

let received
function unpack(bytes) {
  const ids = new Set()
  const files = received = Object.create(null)
  fs.writeFile("/tmp/install.zip",bytes)
  try {
    const err = wasm._web_unpack(bytes.length)
    if (err===1) throw Error("Micro QuickJS 无法解析 main.js，请检查脚本语法")
    if (err) throw Error("无效或损坏的安装包，请使用 Repico SDK 生成的 ZIP")
  } finally {
    received=null
    fs.unlink("/tmp/install.zip")
  }
  for (const name of Object.keys(files)) {
    const m = /^pico-apps\/([a-z][a-z0-9.-]{1,47})\/(manifest\.json|main\.js)$/.exec(name)
    if (!m) throw Error("不支持的插件目录")
    ids.add(m[1])
  }
  if (ids.size>32) throw Error("单个 ZIP 最多包含 32 个插件")
  if (!ids.size) throw Error("ZIP 内没有插件")
  const decoder = new TextDecoder("utf-8",{fatal:true})
  return [...ids].map(id=>{
    const prefix = "pico-apps/"+id+"/"
    const raw = files[prefix+"manifest.json"], code = files[prefix+"main.js"]
    if (!raw || !code || code.includes(0) || !/\bfunction\s+createApp\s*\(/.test(decoder.decode(code)))
      throw Error("缺少清单或 createApp 入口")
    const dir = "/tmp/"+id
    fs.mkdirTree(dir)
    try {
      fs.writeFile(dir+"/main.js",code)
      fs.writeFile(dir+"/manifest.json",raw)
      if (call("validate",dir+"/manifest.json")) throw Error("固件拒绝了插件清单 "+id)
      const meta = JSON.parse(decoder.decode(raw))
      return {id,raw,code,name:meta.name,version:meta.version,replace:exists(apps+id+"/main.js")}
    } finally {
      fs.unlink(dir+"/main.js")
      fs.unlink(dir+"/manifest.json")
      fs.rmdir(dir)
    }
  })
}

function install(items) {
  const installed = new Set(inventory().plugins.map(p=>p.id))
  for (const item of items) installed.add(item.id)
  if (installed.size>96) throw Error("模拟卡最多容纳 96 个插件")
  for (const {id,raw,code} of items) {
    const dir = apps+id
    fs.mkdirTree(dir)
    fs.writeFile(dir+"/manifest.json",raw)
    fs.writeFile(dir+"/main.js",code)
  }
}

async function boot() {
  wasm = await createDevice({
    wasmBinary:firmware, locateFile:name=>name,
    digest:sha256, receive:(name,data)=>{received[name]=data},
    derive:(pin,salt)=>pbkdf2(sha256,pin,salt,{c:10000,dkLen:32}) })
  fs = wasm.FS
  fs.mkdir("/card")
  fs.mkdir("/flash")
  fs.mkdir("/grants")
  try {
    fs.mount(wasm.IDBFS,{},"/card")
    fs.mount(wasm.IDBFS,{},"/grants")
    await sync(true)
  } catch {
    persistent = false
    send("temporary")
  }
  fs.mkdirTree(apps)
  fs.mkdirTree(books)
  const first = !exists("/card/.initialized")
  if (first) {
    install(unpack(samplePlugins))
    fs.writeFile(books+"沿海慢行.txt",sample)
    fs.writeFile("/card/.initialized","1")
  }
  scan()
  if (first) {
    call("book",books+"沿海慢行.txt")
    tick()
    wasm._web_home()
    tick()
    await save()
  }
  send("ready")
  setInterval(()=>tick(...(pressed || [])),100)
  setInterval(()=>{queue=queue.then(save)},5000)
}

async function command(msg) {
  const {type,id,kind,x,y} = msg
  if (type==="input") {
    pressed = kind>0 && kind<6 ? [kind,x,y] : null
    tick(kind,x,y)
    if (kind===0) await save()
  } else if (type==="inspect") {
    pending=null
    const bytes=new Uint8Array(msg.data)
    if (msg.book) {
      if (!/^[^.\/\\\x00-\x1f][^\/\\\x00-\x1f]*\.(txt|epub)$/i.test(id) ||
          new TextEncoder().encode(id).length>150 || !bytes.length || bytes.length>32*1024*1024)
        throw Error("请选择 32 MiB 以内的 TXT 或 EPUB，文件名不超过 150 字节")
      pending={book:true,id,bytes}
      send("review",{book:true,items:[{name:id,replace:exists(books+id)}]})
    } else {
      if (bytes.length>2*1024*1024) throw Error("插件包不能超过 2 MiB")
      try { pending={items:unpack(bytes)} }
      catch (e) { throw Error(e.message.match(/[\u4e00-\u9fa5]/)?e.message:"无法解析 ZIP，请检查安装包") }
      send("review",{items:pending.items.map(({name,id,version,replace})=>({name,id,version,replace}))})
    }
  } else if (type==="cancel") pending=null
  else if (type==="install" && pending) {
    const pack=pending
    wasm._web_home()
    pending=null
    if (pack.book) fs.writeFile(books+pack.id,pack.bytes)
    else install(pack.items)
    scan()
    await save()
    send("installed",{id:pack.book ? pack.id : pack.items[0].id,book:pack.book,
      message:pack.book?"已导入图书":"已安装 "+pack.items.length+" 个插件"})
  } else if (type==="restart") {
    pressed=null
    wasm._web_shutdown()
    scan()
    await save()
    send("notice",{message:"模拟器已重启"})
  } else if (type==="open" || type==="remove") {
    const list=inventory()
    const item=(msg.book?list.titles:list.plugins).find(v=>v.id===id)
    if (!item) throw Error("找不到文件，请刷新列表")
    const path=msg.book ? books+id : apps+id+"/manifest.json"
    if (type==="open") {
      const err=call(msg.book?"book":"launch",path)
      tick()
      if (err) throw Error("无法打开，请检查设备状态和文件内容")
    } else {
      wasm._web_home()
      if (!msg.book) fs.unlink(apps+id+"/main.js")
      fs.unlink(path)
      scan()
      await save()
      send("notice",{message:msg.book?"图书已移除":"插件已卸载"})
    }
  }
}

queue=boot().catch(e=>{console.error(e);send("failed",{message:e.message})})
onmessage = e => {
  queue=queue.then(()=>command(e.data)).catch(error=>send("notice",{message:error.message,error:true}))
}
