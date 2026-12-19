// Run in an initialized plugin. Use the same TypeScript service as the editor.
import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { createRequire } from "node:module"
import { resolve } from "node:path"
import { runInNewContext } from "node:vm"

const ts = createRequire(resolve("package.json"))("typescript")
const runtime = name => readFileSync(new URL("../runtime/" + name, import.meta.url), "utf8")
const config = ts.readConfigFile("tsconfig.json", ts.sys.readFile)
const { options } = ts.parseJsonConfigFileContent(config.config, ts.sys, process.cwd())
const file = resolve("src/editor.ts")
const prefix = 'import type { SDK, Event } from "repico"; declare const sdk: SDK; declare const e: Event;\n'
let source, revision = 0
const service = ts.createLanguageService({
  ...ts.sys,
  getCompilationSettings: () => options,
  getScriptFileNames: () => [file],
  getScriptVersion: name => name === file ? String(revision) : "1",
  getScriptSnapshot(name) {
    const data = name === file ? source : ts.sys.readFile(name)
    if (data !== undefined) return ts.ScriptSnapshot.fromString(data)
  },
  getDefaultLibFileName: opts => ts.getDefaultLibFilePath(opts)
})
function completions(expr) {
  source = prefix + expr
  revision++
  const result = service.getCompletionsAtPosition(file, source.length, {})
  assert(result, expr)
  return result.entries.map(x => x.name).sort()
}

// Read the firmware bridge itself, without a second handwritten API list.
let sdk
const dispatch = runInNewContext(runtime("bridge.js"))({ monotonic() {} })
dispatch(0, value => { sdk = value; return { render() {} } })
assert.deepEqual(completions("sdk."), Object.keys(sdk).sort())
const methods = new Set()
for (const [group, members] of Object.entries(sdk)) {
  assert.deepEqual(completions("sdk." + group + "."), Object.keys(members).sort())
  for (const name of Object.keys(members)) methods.add(group + "." + name)
}
const tasks = runtime("sdk_tasks.def") + runtime("extensions.def")
for (const [, name] of tasks.matchAll(/SDK_TASK\(\w+,\s*"([^"]+)"/g)) assert(methods.has(name), name)
assert.deepEqual(completions('if (e.type === "action") e.'), ["id", "type"])
assert(completions('if (e.type === "result" && !e.ok) e.error.').includes("retryable"))
assert(completions('import { isResult } from "../repico/events"; const task = sdk.device.info(); ' +
  'if (isResult(e, task) && e.ok) e.value.').includes("battery"))
console.log(Object.keys(sdk).length, "SDK groups,", methods.size, "methods and typed events verified")
