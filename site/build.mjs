import { build } from "esbuild"
import { Marked } from "marked"
import Slugger from "github-slugger"
import {
  readFileSync as read,
  writeFileSync as write,
  copyFileSync as copy,
  mkdirSync as mkdir,
  existsSync,
} from "node:fs"
import { posix as path } from "node:path"

const preview = process.argv.includes("--preview")
const out = preview ? "../../.artideck/artifacts/artboard/repico-web/pages" : "../build/site"
const groups = {
  使用手册: {
    "site/quickstart": "快速开始",
    "spec/development": "使用说明",
    README: "固件概览",
    "docs/web": "模拟器",
    "reader/README": "阅读与排版",
    "sdk-apps/README": "随附插件",
    "spec/maintenance": "更新与回退",
  },
  插件开发: {
    "docs/plugin-development": "创建第一个插件",
    "spec/plugin-sdk": "SDK 参考",
    "spec/plugin-sdk-ui": "界面规范",
    "spec/plugin-sdk-services": "系统服务",
    "runtime/README": "运行时",
  },
  固件开发: {
    "docs/build": "构建与测试",
    "site/README": "官网与部署",
    "docs/architecture": "架构",
    "spec/contract": "交互约定",
    "spec/device": "设备与数据",
    "docs/release": "发布检查",
  },
  项目: {
    CONTRIBUTING: "贡献指南",
    SECURITY: "安全说明",
    THIRD_PARTY: "第三方声明",
    "spec/assets/PROVENANCE": "资源来源",
    "reader/vendor/README": "阅读依赖",
    "runtime/vendor/README": "运行时依赖",
    "tools/plugin-template/README": "模板说明",
  },
}
const docs = {}
const iconNames = read("../spec/assets/icon-names.txt", "utf8").trim().split(/\s+/)
const pixels = read("../spec/assets/public/icons.bin")
const plugins = {}
for (const id of JSON.parse(read("../sdk-apps/release.json"))) {
  const dir = existsSync("../sdk-apps/" + id) ? "sdk-apps" : "sdk-examples"
  const { name, icon, permissions } = JSON.parse(read("../" + dir + "/" + id + "/manifest.json"))
  const at = iconNames.indexOf(icon) * 1152
  if (at < 0) throw Error("Unknown plugin icon " + icon)
  plugins[name] = { permissions, mask: pixels.subarray(at, at + 1152).toString("base64") }
}
const all = Object.assign({}, ...Object.values(groups))
const escape = (s) =>
  s.replaceAll("&", "&amp;").replaceAll("<", "&lt;").replaceAll(">", "&gt;").replaceAll('"', "&quot;")
for (const [id, name] of Object.entries(all)) {
  const toc = [],
    slugger = new Slugger(),
    md = new Marked()
  const relative = (s) => path.join(path.dirname(id), s)
  md.use({
    renderer: {
      html({ text }) {
        return escape(text)
      },
      heading({ tokens, depth, text }) {
        const key = slugger.slug(text.replace(/[`*]/g, ""))
        if (depth === 2) toc.push([key, text.replace(/[`*]/g, "")])
        return "<h" + depth + ' id="h-' + key + '">' + this.parser.parseInline(tokens) + "</h" + depth + ">"
      },
      link({ href, tokens }) {
        const label = this.parser.parseInline(tokens)
        if (/^https?:/.test(href))
          return (
            '<a target="_blank" rel="noopener noreferrer" href="' + escape(href) + '">' + label + "</a>"
          )
        const [file, hash] = href.split("#"),
          target = file ? relative(file).replace(/\.md$/, "") : id
        if (!Object.hasOwn(all, target)) return '<span title="' + escape(target) + '">' + label + "</span>"
        return '<a href="#docs/' + target + (hash ? "/" + hash : "") + '">' + label + "</a>"
      },
      image({ href, text }) {
        return '<img loading="lazy" alt="' + escape(text) + '" src="' + escape(path.basename(href)) + '">'
      },
    },
  })
  docs[id] = { name, html: md.parse(read("../" + id + ".md", "utf8")), toc }
}
mkdir(out, { recursive: true })
const brand = read("../web/index.html", "utf8").match(/<div class="brand">(<svg.*?<\/svg>)/)[1]
write(out + "/logo.svg", brand.replace("<svg", '<svg xmlns="http://www.w3.org/2000/svg"'))
for (const f of ["tokens.css", "site.css", "lake.png"]) copy(f, out + "/" + f)
for (const f of ["home", "menu", "reader", "shelf", "web"])
  copy("../docs/screens/" + f + ".png", out + "/" + f + ".png")
if (!preview) {
  for (const f of ["repico-web.html", "create-repico.mjs", "pico-sd-apps.zip"]) {
    if (!existsSync("../build/" + f)) throw Error("缺少 build/" + f + "，请先按 site/README.md 构建")
    if (f === "repico-web.html") {
      const html = read("../build/" + f, "utf8")
        .replace(
          /<div class="brand">(.*?)<\/div>/,
          '<a href="index.html#home" target="_parent" title="返回官网" class="brand">$1</a>',
        )
        .replace("固件模拟器</span>", '<a href="index.html#home" target="_parent">返回官网</a></span>')
      write(out + "/" + f, html)
    } else copy("../build/" + f, out + "/" + f)
  }
}
if (!preview) {
  const files = [
    "../LICENSE",
    ...["esptool-js", "web-serial-polyfill", "@noble/hashes", "pako", "atob-lite"].map(
      (pkg) => "node_modules/" + pkg + (pkg === "atob-lite" ? "/LICENSE.md" : "/LICENSE"),
    ),
  ]
  write(out + "/licenses.txt", files.map((file) => file + "\n" + read(file, "utf8")).join("\n\n"))
}
await build({
  entryPoints: ["main.js"],
  bundle: true,
  format: "iife",
  target: "es2022",
  outfile: out + "/site.js",
  minify: true,
  legalComments: "inline",
  define: { PREVIEW: String(preview) },
  banner: { js: "(()=>{const library=" + JSON.stringify({ groups, docs, plugins }) + ";" },
  footer: { js: "})();" },
})
write(
  out + "/index.html",
  read("index.html", "utf8")
    .replace("<body>", preview ? '<body class="board"><div id="viewport">' : "<body>")
    .replace("</body>", preview ? "</div></body>" : "</body>"),
)
console.log(out, Object.keys(docs).length, "篇文档")
