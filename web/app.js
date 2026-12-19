const $ = id => document.getElementById(id)
const icons = {
  help:'<circle cx="12" cy="12" r="9"/><path d="M9.4 9a2.65 2.65 0 1 1 4 2.3c-1 .6-1.4 1-1.4 2.4M12 16.7h.01"/>',
  device:'<rect x="5" y="2" width="14" height="20" rx="3"/><path d="M10 18h4"/>',
  camera:'<path d="M3 7h4l2-3h6l2 3h3q2 0 2 2v9q0 2-2 2H4q-2 0-2-2V9q0-2 1-2Z"/><circle cx="12" cy="13" r="4"/>',
  restart:'<path d="M3 10a9 9 0 1 1 2 8M3 4v6h6"/>',
  left:'<path d="m15 5-7 7 7 7"/>',right:'<path d="m9 5 7 7-7 7"/>',
  home:'<circle cx="12" cy="12" r="7.5"/>',
  minus:'<path d="M5 12h14"/>',plus:'<path d="M5 12h14m-7-7v14"/>',
  fit:'<path d="M4 8V4h4m8 0h4v4m0 8v4h-4M8 20H4v-4"/><rect x="8" y="8" width="8" height="8" rx="1"/>',
  full:'<path d="M14 4h6v6m0-6-7 7M10 20H4v-6m0 6 7-7"/>',
  exit:'<path d="M20 10h-6V4m0 6 7-7M4 14h6v6m0-6-7 7"/>',
  puzzle:'<path d="M4 4h5a3 3 0 0 1 6 0h5v5a3 3 0 0 0 0 6v5h-5a3 3 0 0 0-6 0H4v-5a3 3 0 0 1 0-6Z"/>',
  book:'<path d="M12 6Q7 3 2 5v14q6-2 10 1 4-3 10-1V5q-5-2-10 1v14"/>',
  upload:'<path d="M12 16V3m-5 5 5-5 5 5M4 15v4q0 2 2 2h12q2 0 2-2v-4"/>',
  download:'<path d="M12 3v12m-5-5 5 5 5-5M4 15v4q0 2 2 2h12q2 0 2-2v-4"/>',
  storage:'<path d="M5 21V8l5-5h9v18zM11 7v3m4-3v3"/>',
  play:'<path d="M7 5q0-1.5 1.5-.6L19 11q1.5 1 0 2L8.5 19.6Q7 20.5 7 19Z"/>',
  remove:'<path d="M3 6h18M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7m4-7v7"/>',
  bookmark:'<path d="M6 3h12v18l-6-4-6 4Z" fill="currentColor" stroke-width="1"/><path d="M10 8h4" stroke="#fff"/>',
  hello:'<rect x="4" y="4" width="16" height="16" rx="5"/><path d="M4 12h4l2-4 4 8 2-4h4"/>',
  gomoku:'<path d="M5 1v22M12 1v22M19 1v22M1 5h22M1 12h22M1 19h22" opacity=".45" stroke-width=".8"/><circle cx="6" cy="6" r="4.5" fill="#37322b" stroke="none"/><circle cx="18" cy="18" r="4.5" fill="#fff" stroke="#a18761" stroke-width=".9"/><circle cx="6" cy="18" r="4.5" fill="#37322b" stroke="none"/>',
  calendar:'<rect x="3" y="5" width="18" height="16" rx="3"/><path d="M7 3v4M17 3v4M3 10h18M9 15h6"/>'
}
const icon = name => '<svg class="icon" viewBox="0 0 24 24" aria-hidden="true">'+icons[name]+'</svg>'
document.querySelectorAll("[data-icon]").forEach(el=>el.insertAdjacentHTML("afterbegin",icon(el.dataset.icon)))
const screen=$("screen"), ctx=screen.getContext("2d",{alpha:false})
const image=ctx.createImageData(684,1216), palette=Array.from({length:16},(_,i)=>0xff000000+i*0x111111)
const rgba=new Uint32Array(image.data.buffer)
function paint(pixels) {
  let j=0
  for (const byte of pixels) {
    rgba[j++]=palette[byte>>4]
    rgba[j++]=palette[byte&15]
  }
  ctx.putImageData(image,0,0)
}

let zoom=1
function resize(level=zoom) {
  const area=$("viewport"), css=getComputedStyle(area)
  const w=area.clientWidth-parseFloat(css.paddingLeft)-parseFloat(css.paddingRight)
  const h=area.clientHeight-parseFloat(css.paddingTop)-parseFloat(css.paddingBottom)
  zoom=Math.max(.6,Math.min(2.6,level))
  const size=Math.floor(Math.min(w,h*.532)*zoom)
  $("device").style.width=size+"px"
  $("percent").textContent=Math.round(size*.891/684*100)+"%"
  $("minus").disabled=zoom<=.6
  $("plus").disabled=zoom>=2.6
  area.scrollTo((area.scrollWidth-area.clientWidth)/2,(area.scrollHeight-area.clientHeight)/2)
}
new ResizeObserver(()=>resize()).observe($("viewport"))
$("plus").onclick=()=>resize(zoom+.2)
$("minus").onclick=()=>resize(zoom-.2)
$("fit").onclick=$("percent").onclick=()=>resize(1)
$("fullscreen").onclick=()=>{
  const focus=document.body.classList.toggle("focus")
  $("fullscreen").innerHTML=icon(focus?"exit":"full")
  $("fullscreen").title=focus?"退出专注模式":"专注模式"
  resize(1)
}
$("screenshot").onclick=()=>{
  const a=document.createElement("a")
  a.download="repico-"+Date.now()+".png"
  a.href=screen.toDataURL()
  a.click()
}

let worker,ready=false,busy=false,tab=false,library={plugins:[],titles:[]},newId,timer,action,cancel
const post=(type,data={})=>worker.postMessage({type,...data})
function notify(message,error=false) {
  const el=$("toast")
  clearTimeout(timer)
  el.hidden=false
  el.textContent=message
  el.classList.toggle("error",error)
  timer=setTimeout(()=>el.hidden=true,3200)
}
function modal(title,lines,label,done,abort) {
  const heading=document.createElement("h2")
  heading.textContent=title
  $("modal").replaceChildren(heading)
  for(const line of lines) {
    const p=document.createElement("p")
    p.textContent=line
    $("modal").append(p)
  }
  action=done
  cancel=abort
  $("ok").textContent=label
  $("cancel").hidden=!done
  $("dialog").showModal()
}
$("ok").onclick=()=>{ $("dialog").close(); action?.() }
$("cancel").onclick=()=>{ $("dialog").close(); cancel?.() }
$("dialog").oncancel=()=>cancel?.()
$("guide").onclick=()=>modal("操作指南",[
  "点击或滑动纸屏，长按可调出更多操作。底部左右键翻页，中键返回桌面。键盘支持 ←、→、Home 和 Esc。",
  "拖入 Repico SDK 1 的插件 ZIP，确认后点击播放按钮，也可以从设备的「全部应用 → 存储卡」启动。只安装你信任的插件。",
  "在「本地图书」里导入 TXT 或 EPUB。文件保存在本浏览器的虚拟卡上，不会写入真机。",
  "WASM 运行固件的阅读、绘制和脚本代码。电量为模拟值，硬件刷新、联网、蓝牙和 USB 不可用。"
],"知道了")

function button(symbol,title,handler) {
  const b=document.createElement("button")
  b.innerHTML=icon(symbol)
  b.title=title
  b.setAttribute("aria-label",title)
  b.onclick=handler
  return b
}
function render() {
  $("plugins").setAttribute("aria-pressed",String(!tab))
  $("books").setAttribute("aria-pressed",String(tab))
  $("dropTitle").textContent=tab?"拖放 TXT 或 EPUB 到这里":"拖放插件 ZIP 到这里"
  $("file").accept=tab?".txt,.epub":".zip"
  $("heading").textContent=tab?"本地图书":"已安装插件"
  $("example").hidden=tab
  const list=$( "list" ), entries=[...(tab?library.titles:library.plugins)]
  entries.sort((a,b)=>Number(b.id===newId)-Number(a.id===newId))
  $("count").textContent=entries.length
  list.replaceChildren()
  if (!entries.length && ready) {
    const msg=document.createElement("p")
    msg.textContent=tab?"导入一本书，在模拟器里开始阅读。":"还没有插件。下载示例插件后，拖入上方区域即可安装。"
    list.append(msg)
  }
  for(const {id,name,version,size,icon:symbol} of entries) {
    const row=document.createElement("div")
    row.className="item"+(id===newId?" new":"")
    const key=tab?"book":symbol==="tiles"?"tiles":Object.hasOwn(icons,symbol)?symbol:id==="org.example.calendar"?"calendar":"puzzle"
    row.innerHTML='<div class="tile"></div><div class="meta"><div class="name"></div><div class="desc"></div></div><div class="rowActions"></div>'
    const tile=row.firstChild
    tile.classList.add(key)
    tile.innerHTML=key==="tiles"?"2048":icon(key)
    row.querySelector(".name").textContent=tab?name.replace(/\.(txt|epub)$/i,""):name
    const bytes=size>=1048576?(size/1048576).toFixed(1)+" MB":(size/1024).toFixed(1)+" KB"
    row.querySelector(".desc").textContent=(tab?name.split(".").at(-1).toUpperCase():"v"+version)+"  ·  "+bytes
    row.title=id
    const book=tab
    row.lastChild.append(
      button("play","打开 "+name,()=>{
        post("open",{id,book})
        if(innerWidth<=760) $("stage").scrollIntoView()
      }),
      button("remove",(book?"移除 ":"卸载 ")+name,()=>{
        modal(book?"移除图书？":"卸载插件？",[name,book?"将从虚拟存储卡中删除这本书。":"仅移除插件文件，保留本地存档。"],book?"移除":"卸载",()=>post("remove",{book,id}))
      }))
    list.append(row)
  }
}
$("plugins").onclick=()=>{tab=false;render()}
$("books").onclick=()=>{tab=true;render()}

function changeBusy(value) {
  busy=value
  $("drop").disabled=!ready||busy
}
async function accept(file) {
  if (!ready || busy || !file || $("dialog").open) return
  const book=/\.(txt|epub)$/i.test(file.name)
  if(!book && !/\.zip$/i.test(file.name)) return notify("请选择插件 ZIP 或 TXT、EPUB 图书",true)
  if(file.size>(book?32:2)*1024*1024) return notify(book?"图书不能超过 32 MiB":"插件包不能超过 2 MiB",true)
  changeBusy(true)
  try {
    const data=await file.arrayBuffer()
    worker.postMessage({type:"inspect",book,id:file.name,data},[data])
  } catch {changeBusy(false);notify("读取文件失败",true)}
}
$("drop").onclick=()=>$("file").click()
$("file").onchange=()=>{accept($("file").files[0]);$("file").value=""}
document.ondragover=e=>{e.preventDefault();$("drop").classList.add("over")}
document.ondragleave=e=>{if(!e.relatedTarget)$("drop").classList.remove("over")}
document.ondrop=e=>{
  e.preventDefault()
  $("drop").classList.remove("over")
  if(e.dataTransfer.files.length!==1) return notify("请一次拖入一个文件",true)
  accept(e.dataTransfer.files[0])
}

let held
const input=(kind,x=0,y=0)=>post("input",{kind,x,y})
function touch(e) {
  const r=screen.getBoundingClientRect()
  input(1,Math.floor((e.clientX-r.left)*684/r.width),Math.floor((e.clientY-r.top)*1216/r.height))
}
function release(cancel=false) {
  if(!held)return
  if(cancel) input(6)
  input(0)
  held=null
}
for(const el of [screen,...document.querySelectorAll("[data-key]")]) {
  el.onpointerdown=e=>{
    if(!ready || held || e.button!==0) return
    el.setPointerCapture(e.pointerId)
    held=e.pointerId
    if(el===screen) touch(e)
    else input(Number(el.dataset.key))
  }
  el.onpointermove=e=>{if(el===screen && held===e.pointerId)touch(e)}
  el.onpointerup=e=>{if(held===e.pointerId)release()}
  el.onpointercancel=e=>{if(held===e.pointerId)release(true)}
  if(el!==screen)el.onclick=e=>{if(!e.detail && ready){input(Number(el.dataset.key));input(0)}}
}
window.onblur=()=>release(true)
document.onkeydown=e=>{
  if(!ready || $("dialog").open || held || e.repeat || e.metaKey || e.ctrlKey || e.altKey) return
  if(e.key==="Escape" && document.body.classList.contains("focus"))return $("fullscreen").click()
  const k={ArrowLeft:3,ArrowRight:4,Home:2,Escape:5}[e.key]
  if(k){e.preventDefault();input(k);input(0)}
}

function failed(message) {
  ready=false
  changeBusy(false)
  $("loading").hidden=false
  $("loading").textContent="加载失败，点击右上方重启"
  $("status").textContent="已暂停"
  $("status").className=""
  notify(message,true)
}
function boot() {
  ready=false
  worker?.terminate()
  const url=URL.createObjectURL(new Blob([$("runtime").textContent],{type:"text/javascript"}))
  try { worker=new Worker(url) }
  catch { URL.revokeObjectURL(url); return failed("浏览器无法启动本地模拟器") }
  const releaseURL=()=>URL.revokeObjectURL(url)
  worker.addEventListener("message",releaseURL,{once:true})
  worker.addEventListener("error",releaseURL,{once:true})
  worker.onerror=e=>failed(e.message||"加载失败")
  worker.onmessage=({data:d})=>{
    switch(d.type) {
      case "failed": failed(d.message); break
      case "frame": paint(d.pixels);break
      case "route": screen.dataset.route=d.route;break
      case "list": library=d;render();break
      case "temporary": $("storage").textContent="存储不可用 · 更改仅在本次会话有效";break
      case "ready":
        ready=true
        changeBusy(false)
        $("loading").hidden=true
        $("status").textContent="运行中"
        $("status").className="ready"
        render()
        break
      case "notice": changeBusy(false); notify(d.message,d.error); break
      case "review":{
        const replace=d.items.some(item=>item.replace)
        const lines=d.items.map(item=>item.name+(item.version?"  v"+item.version+"  ·  "+item.id:"")+(item.replace?"（覆盖）":""))
        const title=d.book?"导入图书":replace?"更新插件":"安装插件"
        modal(title,[lines.join("\n"),(replace?"同名文件会被替换。":"")+(d.book?"导入后会返回桌面。":"仅安装到虚拟卡，启动时由固件请求权限。请确认来源可信。")],
          replace?"确认覆盖":d.book?"导入":"安装",()=>post("install"),()=>{post("cancel");changeBusy(false)})
        break
      }
      case "installed":
        tab=!!d.book
        newId=d.id
        render()
        changeBusy(false)
        notify(d.message)
        break
    }
  }
}
$("restart").onclick=()=>ready ? post("restart") : boot()
boot()
