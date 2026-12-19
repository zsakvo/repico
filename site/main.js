import { mountFlash } from "./flash.js"
const paths = {
  wifi: "M2 8q10-9 20 0M5 12q7-6 14 0M8 16q4-4 8 0M11.8 20h.4",
  usb: "M12 21V4m-3 2 3-4 3 4M12 16 6 12V9m6 4 6-4V7M7 8a1 1 0 1 1-2 0 1 1 0 1 1 2 0M17 5h2v2h-2zM14 20a2 2 0 1 1-4 0 2 2 0 1 1 4 0",
  play: "M7 5q0-2 2-1l11 7q1 1 0 2L9 20q-2 1-2-1z",
  book: "M12 6Q7 3 2 5v14q5-2 10 1 5-3 10-1V5q-5-2-10 1v14",
  home: "M3 10 12 2l9 8v9q0 2-2 2H5q-2 0-2-2zM10 16h4",
  shelf: "M3 4h4v16H3zM10 4v16m3-15 4-1 4 15-4 1z",
  menu: "M4 7h8m4 0h4M4 17h3m4 0h9M16 7a2 2 0 1 1-4 0 2 2 0 1 1 4 0M11 17a2 2 0 1 1-4 0 2 2 0 1 1 4 0",
  left: "m15 5-7 7 7 7",
  right: "m9 5 7 7-7 7",
  next: "M4 12h16m-6-6 6 6-6 6",
  bar: "M3 8h18M3 16h18",
  close: "M5 5l14 14M5 19 19 5",
  search: "M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0m-2 5 6 6",
  download: "M12 3v12m-5-5 5 5 5-5M3 15v5h18v-5",
  check: "m4 12 5 5L20 6",
  device: "M7 2h10q2 0 2 2v16q0 2-2 2H7q-2 0-2-2V4q0-2 2-2M11 18h2",
}
function icon(key) {
  return `<svg aria-hidden="true" viewBox="0 0 24 24" stroke="currentColor" stroke-width="1.65" stroke-linecap="round" stroke-linejoin="round" fill="${key === "play" ? "currentColor" : "none"}"><path d="${paths[key]}"/></svg>`
}
const $ = (s) => document.querySelector(s)
const logo = '<a class="logo" href="#home"><img src="logo.svg" alt="">Repico</a>'
const screens = [
  ["home", "桌面", "从上次读到的那一页继续"],
  ["shelf", "书架", "在封面和列表之间切换"],
  ["reader", "正文", "每本书都有自己的排版"],
  ["menu", "阅读工具", "查目录、做摘录、调字号"],
]
const apps = [
  ["微信读书", "扫码查看个人书架，下载服务允许保存的完整 EPUB。云端进度只读。"],
  ["获取封面", "按书名检索封面，从多个来源挑选合适的版本。"],
  ["字体下载", "先预览，再为系统和正文分别设置字体。"],
  ["阅读手记", "回顾最近 93 天的阅读时间和保存的原文摘录。"],
  ["离线词典", "将 StarDict 词典放在卡上，阅读时选词就能查。"],
  ["网络书库", "从古登堡计划找书，也可连接匿名 HTTPS WebDAV。"],
  ["静态锁屏", "放下阅读器时，显示当日月历或本周阅读时间。"],
  ["设备诊断", "检查触控、按键和屏幕灰阶。"],
  ["五子棋", "在 11 × 11 的棋盘上与朋友或电脑对弈。"],
  ["2048", "滑动合并数字，退出后保留棋盘和得分。"],
]
const chapters = [
  [
    "读书",
    "一本书，一种排版。",
    "TXT 和 EPUB 都能离线读。调好字号和行距，下次打开这本书时，排版和进度一起保留。点插图放大，读完脚注再跳回原文。",
    "reader",
    "reader/README",
  ],
  [
    "找书",
    "挑封面，或看书名。",
    "用 USB 或局域网传书，EPUB 的内嵌封面会出现在书架。习惯看书名，就切换到列表，用「在读」和「未读」缩小范围。",
    "shelf",
    "spec/development",
  ],
  [
    "摘录",
    "把读到的好句留下来。",
    "长按正文选字，移动起点和终点，保存摘录。想找回那句话，可以翻阅读手记，也可以直接在书里搜索。",
    "menu",
    "spec/development",
  ],
  [
    "续读",
    "中键回家，轻点续读。",
    "桌面保留最近读过的书。拿起小纸，轻点封面就回到上次停下的地方。连上蓝牙翻页器，放在桌上也能读。",
    "home",
    "spec/development",
  ],
]
function download(file, text) {
  return PREVIEW
    ? `<a class="link" href="#docs/${file.endsWith("zip") ? "sdk-apps/README" : "docs/plugin-development"}">查看使用说明 ${icon("next")}</a>`
    : `<a class="link" href="${file}" download>${icon("download")}${text}</a>`
}
function home(section) {
  $("main").innerHTML = `
  <section class="hero" id="home">
    <div class="wrap">
      <div class="intro">
        <h1>Repico</h1>
        <h2>小纸 Pico 阅读固件</h2>
        <p>离线读 TXT 和 EPUB，随手摘录、查词。<br>用插件扩展你手里的这块纸屏。</p>
        <div class="actions"><a class="btn orange" href="#sim">${icon("play")}体验模拟器</a><a class="btn outline" href="#docs">${icon("book")}阅读文档</a></div>
      </div>
      <div class="device">
        <button class="screen" aria-label="切换下一张固件画面"><img src="home.png" alt="桌面"></button>
        <div>${["left", "home", "right"].map((key, i) => `<button aria-label="${["上一张", "显示桌面", "下一张"][i]}">${icon(key)}</button>`).join("")}</div>
      </div>
    </div>
  </section>
  <div class="gallery wrap">
    ${screens.map(([key, name, cap]) => `<button>${icon(key === "reader" ? "book" : key)}<span>${name}<small>${cap}</small></span></button>`).join("")}
  </div>
  <section id="features" class="chapter wrap block">
    <div><nav class="switch">${chapters.map(([title]) => `<button>${title}</button>`).join("")}</nav><div id="selection" aria-live="polite"></div></div>
    <div class="detail"><img alt="" loading="lazy"></div>
  </section>
  <section class="specs"><div class="wrap">
  ${[
    ["684 × 1216", "屏幕分辨率"],
    ["16 级", "电子纸灰度"],
    ["ESP32-S3", "主控芯片"],
    ["8 MiB", "PSRAM"],
  ]
    .map(([val, key]) => `<div>${val}<small>${key}</small></div>`)
    .join("")}</div></section>
  <section class="wrap block transfer">
    <h2>把书送到小纸上</h2>
    <div class="methods"><div><h3>${icon("usb")}USB 整卡共享</h3><p>用数据线连接可信电脑，在设备端确认后，整张 TF 卡都能读写。复制完成，先在电脑上安全弹出。</p></div>
    <div><h3>${icon("wifi")}无线传书</h3><p>在可信网络里打开局域网传书，或连接设备热点。网页只开放图书和字体目录，离开传输页就停止服务。</p></div></div>
    <a href="#docs/spec/device" class="link">查看传输范围与限制 ${icon("next")}</a>
  </section>
  <section id="plugins" class="wrap block split">
    <div><h2>随卡安装的十款插件</h2><p>首次开机插入可写的 TF 卡，固件会补齐缺少的插件。联网功能取决于第三方服务。</p>${download("pico-sd-apps.zip", "下载插件包")}</div>
    <div class="list">${apps.map(([name, desc], i) => `<details ${i === 0 ? "open" : ""}><summary><canvas width="48" height="48" aria-hidden="true"></canvas>${name}</summary><p>${desc}<small>所需权限 · ${library.plugins[name].permissions.required.join("、") || "无"}</small></p></details>`).join("")}</div>
  </section>
  <section class="code"><div class="wrap block split"><div><h2>用 TypeScript 写插件</h2><p>下载脚手架，用 Node.js 22 或更新版本创建项目。编辑器里有 SDK 补全，构建出的 ZIP 可以直接拖进模拟器。</p>${download("create-repico.mjs", "下载脚手架")}</div>
  <div><pre><code>node create-repico.mjs counter
cd counter
npm run build</code></pre><a class="link" href="#docs/docs/plugin-development">从第一个插件开始 ${icon("next")}</a></div></div></section>
  <section class="try wrap block split"><div><h2>带一本自己的书来试读</h2><p>模拟器在浏览器本地运行。导入一本 32 MiB 以内的 TXT 或 EPUB，试试翻页、搜索和排版。电子纸的刷新速度请以真机为准。</p><a class="btn dark" href="#sim">${icon("play")}打开模拟器</a></div><a href="#sim"><img src="web.png" loading="lazy" alt="模拟器和插件管理"></a></section>
  <section class="wrap block split faq"><h2>刷机前，先看这里</h2><div class="list">
  ${[
    [
      "哪些设备能安装？",
      "仅支持采用 Lumi 分区布局的 16 MiB 小纸 Pico。连接后会检查芯片、容量、安全状态和分区表。",
    ],
    [
      "会覆盖原来的数据吗？",
      "仅写应用分区，保留救援程序和 TF 卡。开发版不会迁移旧设置和存档，请先另存个人数据。",
    ],
    ["能读所有 EPUB 吗？", "支持无 DRM 的 EPUB 和部分 CSS 样式。复杂排版、外部链接和受保护图书存在限制。"],
  ]
    .map(([q, a]) => `<details><summary>${q}</summary><p>${a}</p></details>`)
    .join("")}
  <a href="#flash" class="btn orange">${icon("usb")}在线刷机</a></div></section>`
  document.querySelectorAll("#plugins canvas").forEach((canvas, i) => {
    const ctx = canvas.getContext("2d"),
      image = ctx.createImageData(48, 48)
    const mask = atob(library.plugins[apps[i][0]].mask)
    for (let p = 0; p < 48 * 48; p++)
      image.data[p * 4 + 3] = ((mask.charCodeAt(p >> 1) >> (p % 2 ? 0 : 4)) & 15) * 17
    ctx.putImageData(image, 0, 0)
  })
  let current = 0
  const tabs = (sel, index) =>
    document
      .querySelectorAll(sel + " button")
      .forEach((el, i) => el.setAttribute("aria-pressed", i === index))
  function show(i) {
    current = (i + screens.length) % screens.length
    const [key, name] = screens[current]
    $(".screen img").src = key + ".png"
    $(".screen img").alt = name
    tabs(".gallery", current)
  }
  $(".screen").onclick = () => show(current + 1)
  document
    .querySelectorAll(".device div button")
    .forEach((b, i) => (b.onclick = () => show(i === 1 ? 0 : current + i - 1)))
  document.querySelectorAll(".gallery button").forEach((b, i) => (b.onclick = () => show(i)))
  show(0)
  function choose(i) {
    const [, title, copy, screen, doc] = chapters[i]
    tabs(".switch", i)
    $("#selection").innerHTML =
      `<h2>${title}</h2><p>${copy}</p><a class="link" href="#docs/${doc}">查阅说明 ${icon("next")}</a>`
    $(".detail img").src = screen + ".png"
    $(".detail img").alt = title
  }
  document.querySelectorAll(".switch button").forEach((b, i) => (b.onclick = () => choose(i)))
  choose(0)
  if (section !== "home") $("#" + section)?.scrollIntoView()
}

function docs(id, anchor) {
  if (!Object.hasOwn(library.docs, id)) id = "site/quickstart"
  const { toc, html, name } = library.docs[id]
  const item = ([key, label]) =>
    `<a href="#docs/${key}" ${key === id ? 'aria-current="page"' : ""}>${label}</a>`
  const menu = Object.entries(library.groups)
    .map(([title, group]) => `<h3>${title}</h3>${Object.entries(group).map(item).join("")}`)
    .join("")
  $("main").innerHTML = `<div class="wrap manual">
  <aside><label>${icon("search")}<input type="search" placeholder="搜索文档" aria-label="搜索文档"></label>
  <button id="idx">文档目录 ${icon("bar")}</button><nav>${menu}</nav></aside>
  <article>${html}</article><aside class="toc">${toc.length ? "<h3>本页目录</h3>" : ""}${toc.map(([key, label]) => `<a href="#docs/${id}/${key}">${label}</a>`).join("")}</aside></div>`
  if (id === "site/quickstart")
    $("article h1").insertAdjacentHTML(
      "afterend",
      '<div class="row start-links"><a href="#sim">打开模拟器</a><a href="#flash">在线刷机</a></div>',
    )
  document.title = name + " · Repico 文档"
  const nav = $("aside nav")
  $("#idx").onclick = () => nav.classList.toggle("open")
  $("aside input").oninput = (e) => {
    const q = e.target.value.trim().toLowerCase()
    nav.classList.add("open")
    nav.innerHTML = !q
      ? menu
      : Object.entries(library.docs)
          .filter(([, v]) => (v.name + v.html.replace(/<[^>]*>/g, "")).toLowerCase().includes(q))
          .map(([key, v]) => item([key, v.name]))
          .join("") || "<p>没有匹配的文档</p>"
  }
  document.querySelectorAll("article table").forEach((el) => {
    const wrap = document.createElement("div")
    wrap.className = "scroll"
    el.replaceWith(wrap)
    wrap.append(el)
  })
  if (anchor) document.getElementById("h-" + anchor)?.scrollIntoView()
  const active = $("aside [aria-current]")
  if (active) active.closest("aside").scrollTop = Math.max(0, active.offsetTop - 230)
}

function decodeAnchor(anchor) {
  try {
    return decodeURIComponent(anchor)
  } catch {
    return null
  }
}
let flash
function route() {
  const initial = PREVIEW ? window.ryugiProps?.view : null
  const [view, ...parts] = (
    (location.hash.startsWith("#ryugi-props=") ? "" : location.hash.slice(1)) ||
    initial ||
    "home"
  ).split("/")
  if (flash?.busy) {
    history.replaceState(null, "", "#flash")
    return
  }
  flash?.dispose()
  flash = null
  ;($("#viewport") || window).scrollTo(0, 0)
  const isFlash = view === "flash" || view === "confirm"
  document.title =
    ({ docs: "文档", sim: "模拟器", confirm: "在线刷机", flash: "在线刷机" }[view] ||
      "小纸 Pico 阅读固件") + " · Repico"
  $("header .wrap").innerHTML = `${logo}<nav>${[
    ["home", "概览"],
    ["features", "阅读体验"],
    ["plugins", "插件"],
    ["docs", "文档"],
    ["sim", "模拟器"],
  ]
    .map(([k, v]) => `<a href="#${k}" ${view === k ? 'aria-current="page"' : ""}>${v}</a>`)
    .join(
      "",
    )}</nav><a class="btn dark" href="#flash">${icon("usb")}在线刷机</a><button class="toggle" aria-expanded="false" aria-label="导航菜单">${icon("bar")}</button>`
  $(".toggle").onclick = (e) => {
    const open = $("header nav").classList.toggle("open")
    e.currentTarget.setAttribute("aria-expanded", open)
    e.currentTarget.innerHTML = icon(open ? "close" : "bar")
  }
  $("footer").innerHTML =
    `${logo}<a href="#docs/CONTRIBUTING">参与贡献</a><a href="#docs/SECURITY">安全说明</a><a href="#docs/THIRD_PARTY">第三方声明</a>${PREVIEW ? "" : '<a href="licenses.txt">网站许可</a>'}<span>Apache-2.0</span>`
  $("footer").hidden = view === "sim"
  if (view === "docs") {
    const full = parts.join("/")
    const anchor = Object.hasOwn(library.docs, full) ? null : parts.pop()
    docs(parts.join("/"), anchor ? decodeAnchor(anchor) : null)
  } else if (view === "sim")
    $("main").innerHTML = PREVIEW
      ? '<div class="mock"><img src="web.png" alt="模拟器实图"><a class="link" href="#docs/docs/web">画布为静态预览，前往模拟器指南</a></div>'
      : '<iframe allowfullscreen title="Repico 在线模拟器" src="repico-web.html"></iframe>'
  else if (isFlash) flash = mountFlash($("main"), icon, view === "confirm")
  else home(["plugins", "features"].includes(view) ? view : "home")
}
window.addEventListener("hashchange", route)
window.addEventListener("beforeunload", (e) => {
  if (flash?.busy) {
    e.preventDefault()
    e.returnValue = true
  }
})
document.addEventListener("click", (e) => {
  const link = e.target.closest('a[href^="#"]')
  if (!link) return
  if (flash?.busy) {
    e.preventDefault()
    return
  }
  if (link.hash === location.hash) {
    e.preventDefault()
    if (flash) return
    route()
  }
})
route()
