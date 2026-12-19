import { existsSync } from "node:fs"
import { createServer } from "node:http"
import { readFile } from "node:fs/promises"
import { extname } from "node:path"
const root = new URL(existsSync(new URL("repico.wasm",import.meta.url)) ? "./" : "../build/web/",import.meta.url)
const mime={".html":"text/html; charset=utf-8",".css":"text/css",".js":"text/javascript",".mjs":"text/javascript",".wasm":"application/wasm",".zip":"application/zip",".txt":"text/plain; charset=utf-8",".svg":"image/svg+xml"}
const port = Number(process.env.PORT || 4173)
const server=createServer(async(req,res)=>{
  const file = new URL(req.url,"http://localhost").pathname.slice(1) || "index.html"
  try {
    if(!/^[\w.-]+$/.test(file) || !mime[extname(file)]) throw Error()
    const data=await readFile(new URL(file,root))
    res.writeHead(200,{"Content-Type":mime[extname(file)],"Cache-Control":"no-store","X-Content-Type-Options":"nosniff"})
    res.end(data)
  } catch {res.writeHead(404).end()}
}).listen(port,"127.0.0.1",()=>console.log("http://127.0.0.1:"+server.address().port))
