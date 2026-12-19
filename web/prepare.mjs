import { createHash } from "node:crypto"
import { mkdirSync, readFileSync, existsSync, writeFileSync } from "node:fs"
import { execFileSync } from "node:child_process"
import { zipSync } from "fflate"

const out = "build/web-tools/site"
const json = "build/web-tools/cjson"
mkdirSync(json, {recursive:true})
for (const [file, hash] of Object.entries({
  "cJSON.c":"607e756460fa0de37d20a7a9181f2de29c97bfb7ce5a0e6c2f548243836cd852",
  "cJSON.h":"25b0145150d500498e4d209cec69c18c42cf818bffcc54690be3b895a2a16dee"
})) {
  const local = ["lumi/managed_components/espressif__cjson/cJSON", json].map(d=>d+"/"+file)
    .find(p=>existsSync(p) && createHash("sha256").update(readFileSync(p)).digest("hex")===hash)
  const data = local ? readFileSync(local) : execFileSync("curl",["-fsSL","https://raw.githubusercontent.com/DaveGamble/cJSON/b2890c8d76bbb64e710585ebc0a917196b9c67e7/"+file])
  if (createHash("sha256").update(data).digest("hex")!==hash) throw new Error("Unexpected cJSON revision")
  writeFileSync(json+"/"+file,data)
}
function pack(paths, target) {
  const files = {}
  for (const folder of paths) {
    const path = "pico-apps/" + folder.split("/")[1] + "/"
    for (const name of ["manifest.json","main.js"]) files[path+name]=readFileSync(folder+"/"+name)
  }
  writeFileSync(out+"/"+target+".zip",zipSync(files,{mtime:new Date(1980,0,1)}))
}
pack(["sdk-apps/org.pico.tiles","sdk-apps/org.pico.go","sdk-examples/org.pico.reading","sdk-apps/org.pico.hello"],"samples")
pack(["sdk-examples/org.example.calendar"],"org.example.calendar")
