import { spawnSync } from "node:child_process"
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { tmpdir } from "node:os"
import { join, relative, resolve } from "node:path"
import { rollup } from "rollup"
import ts from "typescript"

const check = process.argv.includes("--check")
const entry = resolve("repico/entry.ts")

function diagnose(errors) {
  if (errors.length) throw new Error(ts.formatDiagnostics(errors, {
    getCanonicalFileName: file => file,
    getCurrentDirectory: process.cwd,
    getNewLine: () => "\n"
  }))
}

function compile() {
  const config = ts.readConfigFile("tsconfig.json", ts.sys.readFile)
  if (config.error) diagnose([config.error])
  const { fileNames, options, errors } = ts.parseJsonConfigFileContent(config.config, ts.sys, process.cwd(), {
    target: ts.ScriptTarget.ES5, module: ts.ModuleKind.ESNext, noEmit: false,
    noEmitOnError: true, strict: true, lib: ["lib.es5.d.ts"], types: []
  })
  diagnose(errors)
  const program = ts.createProgram(fileNames, options)
  diagnose(ts.getPreEmitDiagnostics(program))
  const sources = new Map()
  const emitted = program.emit(undefined, (file, code, _, __, inputs) => {
    if (file.endsWith(".js")) sources.set(resolve(inputs[0].fileName), code)
  })
  diagnose(emitted.diagnostics)
  return { sources, options }
}

async function bundle() {
  const { sources, options } = compile()
  const build = await rollup({
    input: entry,
    plugins: [{
      name: "repico",
      resolveId(specifier, importer) {
        if (!importer) return entry
        if (!/^\.\.?\//.test(specifier)) this.error("仅支持本地模块。请用 import type 导入 SDK 类型。")
        const target = ts.resolveModuleName(specifier, importer, options, ts.sys).resolvedModule
        if (!target || !sources.has(resolve(target.resolvedFileName))) this.error("找不到本地 TS 模块 " + specifier)
        return resolve(target.resolvedFileName)
      },
      resolveDynamicImport() { this.error("固件不支持动态 import()") },
      load(id) {
        if (!sources.has(id)) this.error("无法加载 " + relative(process.cwd(), id))
        return sources.get(id)
      }
    }],
    onwarn(warning) { throw new Error(warning.message) }
  })
  try {
    const { output } = await build.generate({
      format: "iife", name: "repicoEntry", exports: "default", generatedCode: "es5",
      footer: "function createApp(sdk) { return repicoEntry(sdk); }"
    })
    return output[0].code
  } finally {
    await build.close()
  }
}

async function main() {
  const raw = readFileSync("manifest.json")
  const { id, icon } = JSON.parse(raw.toString())
  // The original bytes, including duplicate keys, go through the firmware packager.
  if (typeof id !== "string" || !/^[a-z][a-z0-9.-]{0,47}$/.test(id)) throw new Error("无效的应用 ID")
  const schema = JSON.parse(readFileSync("repico/manifest.schema.json", "utf8"))
  if (icon !== undefined && !schema.properties.icon.enum.includes(icon)) throw new Error("未知的内置图标 " + icon)
  const code = await bundle()
  const temp = mkdtempSync(join(tmpdir(), "repico-"))
  try {
    const dir = join(temp, id)
    mkdirSync(dir)
    writeFileSync(join(dir, "manifest.json"), raw)
    writeFileSync(join(dir, "main.js"), code)
    const zip = join(check ? temp : "dist", id + ".zip")
    const python = process.env.PYTHON || (process.platform === "win32" ? "python" : "python3")
    const out = spawnSync(python, ["repico/bundle_apps.py", "--package", dir, "--out", zip], { encoding: "utf8" })
    if (out.error) throw out.error
    if (out.status !== 0) throw new Error(out.stderr.trim().split("\n").pop() || "打包失败")
    console.log("main.js  " + Buffer.byteLength(code) + " / 196608 bytes")
    console.log(check ? "类型与插件包检查通过" : "已生成 " + zip + "，解压到存储卡根目录即可")
  } finally {
    rmSync(temp, { recursive: true, force: true })
  }
}

main().catch(error => {
  console.error(error.message)
  process.exitCode = 1
})
