import { build } from "esbuild"
import { createHash } from "node:crypto"
import { execFileSync } from "node:child_process"
import { mkdirSync, readFileSync, writeFileSync } from "node:fs"
import { zipSync } from "fflate"

const out="build/web-tools/site/"
const text=file=>readFileSync(file,"utf8")
const emConfig=name=>execFileSync("em-config",[name],{encoding:"utf8"}).trim()
const ports=emConfig("CACHE")+"/ports/"
const licenses=[
  ["Repico",text("LICENSE")+"\n"+text("NOTICE")],
  ["Micro QuickJS",text("runtime/vendor/LICENSE")],
  ["Nayuki QR Code",text("runtime/vendor/qrcodegen.h").split("#pragma once")[0]],
  ["miniz",text("reader/vendor/miniz_tinfl.c").split('#include "miniz.h"')[0]],
  ["stb_image",text("platform/vendor/stb_image.h").split("ALTERNATIVE A - MIT License").at(-1).split("ALTERNATIVE B")[0]],
  ["cJSON",text("build/web-tools/cjson/cJSON.h").split("*/")[0]+"*/"],
  ["Pico Core / ChillDuanSans",text("spec/assets/OFL.txt")],
  ["Google Sans Flex",text("spec/assets/google-sans-flex-OFL.txt")],
  ["MindReset",text("factory/LICENSE")],
  ["pypinyin",text("factory/components/read_pico_search/LICENSE.pypinyin")],
  ["lunar-python",text("LICENSES/lunar-python.txt")],
  ["@noble/hashes",text("web/node_modules/@noble/hashes/LICENSE")],
  ["Emscripten",text(emConfig("EMSCRIPTEN_ROOT")+"/LICENSE")],
  ["FreeType","Portions of this software are copyright © 2024 The FreeType Project (www.freetype.org). All rights reserved.\n"+text(ports+"freetype/freetype-VER-2-13-3/docs/FTL.TXT")],
  ["zlib",text(ports+"zlib/zlib-1.3.1/LICENSE")]
]
// No module resolution, file reads or network requests are required at runtime.
async function bundle(entry) {
  const result=await build({
    entryPoints:["web/"+entry],bundle:true,write:false,format:"iife",minify:true,
    platform:"browser",target:"es2022",define:{"import.meta.url":"self.location.href"},
    loader:{".txt":"text",".wasm":"binary",".zip":"binary"},
    supported:{"inline-script":true}
  })
  return result.outputFiles[0].text
}
const [app,worker]=await Promise.all([bundle("app.js"),bundle("worker.js")])
const assets={
  APP:app, WORKER:worker, STYLE:text("web/style.css"),
  APP_HASH:createHash("sha256").update(app).digest("base64"),
  EXAMPLE:readFileSync(out+"org.example.calendar.zip").toString("base64"),
  LICENSES:Buffer.from(licenses.map(([name,body])=>name+"\n\n"+body.trim()).join("\n\n----------------\n\n")).toString("base64")
}
const html=text("web/index.html").replace(/__([A-Z_]+)__/g,(_,key)=>{
  if (!Object.hasOwn(assets,key)) throw Error("Unknown HTML asset "+key)
  return assets[key]
})
mkdirSync("build/web",{recursive:true})
writeFileSync("build/web/index.html",html)
writeFileSync("build/repico-web.html",html)
writeFileSync("build/repico-web.zip",zipSync({"repico-web.html":Buffer.from(html)},{mtime:new Date(1980,0,1)}))
