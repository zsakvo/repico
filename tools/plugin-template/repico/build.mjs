import { readFileSync } from "node:fs"
import { relative, resolve } from "node:path"
import { validateManifest, packagePlugin } from "./package.mjs"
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
  const id = validateManifest(raw)
  const code = await bundle()
  const zip = packagePlugin(id, raw, code, check)
  console.log("main.js  " + Buffer.byteLength(code) + " / 196608 bytes")
  console.log(check ? "类型与插件包检查通过" : "已生成 " + zip + "，解压到存储卡根目录即可")
}

main().catch(error => {
  console.error(error.message)
  process.exitCode = 1
})
