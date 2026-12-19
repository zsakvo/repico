#!/usr/bin/env node
// The exported CLI embeds only the files listed below. No npm install is needed to run it.
import { spawnSync } from "node:child_process"
import { lstatSync, mkdirSync, readFileSync, readdirSync, writeFileSync } from "node:fs"
import { basename, dirname, join, resolve } from "node:path"
import { fileURLToPath } from "node:url"
import { parseArgs } from "node:util"

const embedded = null
const here = dirname(fileURLToPath(import.meta.url))
const json = value => JSON.stringify(value, null, 2) + "\n"

function template() {
  if (embedded) return embedded
  const files = {}
  for (const name of [
    "package.json", "package-lock.json", "tsconfig.json", "README.md",
    "src/main.ts", "src/counter.ts", "repico/build.mjs", "repico/package.mjs",
    "repico/entry.ts", "repico/sdk.d.ts", "repico/events.ts", "repico/manifest.schema.json"
  ]) files[name] = readFileSync(join(here, "plugin-template", name), "utf8")
  for (const name of ["LICENSE", "NOTICE"]) files["repico/" + name] = readFileSync(join(here, "..", name), "utf8")
  const schema = JSON.parse(files["repico/manifest.schema.json"])
  schema.properties.icon.enum = readFileSync(join(here, "../spec/assets/icon-names.txt"), "utf8").trim().split(/\r?\n/)
  files["repico/manifest.schema.json"] = json(schema)
  return files
}

function exportKit() {
  const output = join(here, "../build/create-repico.mjs")
  mkdirSync(dirname(output), { recursive: true })
  const source = readFileSync(new URL(import.meta.url), "utf8")
  writeFileSync(output, source.replace(/^const embedded = null$/m, () => "const embedded = " + JSON.stringify(template())))
  console.log(output)
}

function main() {
  const { values: opts, positionals } = parseArgs({
    allowPositionals: true,
    options: {
      id: { type: "string" }, name: { type: "string" }, "no-install": { type: "boolean" },
      help: { type: "boolean", short: "h" }, ...(!embedded && { export: { type: "boolean" } })
    }
  })
  if (opts.help) {
    console.log("node create-repico.mjs <目录> [--id org.example.counter] [--name 随手计数] [--no-install]")
    if (!embedded) console.log("node tools/create-repico.mjs --export")
    return
  }
  if (opts.export && !positionals.length) return exportKit()
  if (opts.export || positionals.length !== 1 || !positionals[0]) throw new Error("请提供一个项目目录，使用 --help 查看用法")
  if (Number(process.versions.node.split(".")[0]) < 22) throw new Error("需要 Node.js 22 或更高版本")
  const root = resolve(positionals[0])
  const slug = basename(root).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-|-$/g, "")
  const id = opts.id ?? "org.example." + slug
  const name = opts.name ?? basename(root)
  const files = template()
  const rule = JSON.parse(files["repico/manifest.schema.json"]).properties.id
  if (id.length > rule.maxLength || !new RegExp(rule.pattern).test(id))
    throw new Error("请用 --id 指定有效的小写反向域名，例如 org.example.counter")
  if (!name.trim() || Buffer.byteLength(name) > 95 || /[\x00-\x1f\x7f]/.test(name))
    throw new Error("应用名应为 1 至 95 个 UTF-8 字节，不能含控制字符")
  const current = lstatSync(root, { throwIfNoEntry: false })
  if (current && (!current.isDirectory() || readdirSync(root).length))
    throw new Error("目标必须是新目录或空目录，不覆盖已有项目")

  files[".gitignore"] = "node_modules/\ndist/\n*.log\n.DS_Store\n"
  files["manifest.json"] = json({
    id, name, version: "1.0.0", sdk: 1, icon: "apps",
    permissions: { required: [], optional: [] }, origins: []
  })
  files[".vscode/settings.json"] = json({
    "json.schemas": [{ fileMatch: ["/manifest.json"], url: "./repico/manifest.schema.json" }],
    "typescript.tsdk": "node_modules/typescript/lib"
  })
  files[".vscode/tasks.json"] = json({ version: "2.0.0", tasks: [{
    label: "Repico · 打包插件", type: "npm", script: "build",
    group: { kind: "build", isDefault: true }, problemMatcher: "$tsc"
  }] })
  for (const [path, content] of Object.entries(files)) {
    const dest = join(root, path)
    mkdirSync(dirname(dest), { recursive: true })
    writeFileSync(dest, content, { flag: "wx" })
  }
  console.log("已创建", root, "(" + id + ")")
  if (!opts["no-install"]) {
    const result = spawnSync("npm", ["ci", "--ignore-scripts", "--no-audit", "--no-fund"], {
      cwd: root, stdio: "inherit", shell: process.platform === "win32"
    })
    if (result.status !== 0) throw new Error("依赖安装失败，项目已保留。请进入项目目录后重试 npm ci")
  }
  console.log("打开项目目录，编辑 src/main.ts。")
  console.log((opts["no-install"] ? "npm ci && " : "") + "npm run build")
}

try { main() } catch (error) {
  console.error(error.message)
  process.exitCode = 1
}
