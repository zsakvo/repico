// Package only the static site, local HTTP runner and notices. No user storage or SDK cache.
import { execFileSync } from "node:child_process"
import { readFileSync, writeFileSync } from "node:fs"
import { zipSync } from "fflate"

const out="build/web/"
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
writeFileSync(out+"licenses.txt",licenses.map(([name,body])=>name+"\n\n"+body.trim()).join("\n\n----------------\n\n"))
const entries={}
for(const file of ["index.html","app.js","style.css","worker.js","repico.mjs","repico.wasm",
                   "samples.zip","org.example.calendar.zip","licenses.txt"])
  entries["repico-web/"+file]=readFileSync(out+file)
entries["repico-web/serve.mjs"]=readFileSync("web/serve.mjs")
entries["repico-web/README.txt"]=Buffer.from("在此目录用 Node.js 22+ 运行 node serve.mjs，再访问 http://127.0.0.1:4173/ 。请勿直接双击 index.html。\n网页仅使用此浏览器的虚拟存储卡。请只安装可信插件，关闭前备份原始文件。\n")
writeFileSync("build/repico-web.zip",zipSync(entries,{mtime:new Date(1980,0,1)}))
