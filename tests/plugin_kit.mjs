// Standalone Node.js checks. --vm also exercises the firmware's native Micro QuickJS test host.
import assert from "node:assert/strict"
import { spawnSync } from "node:child_process"
import { copyFileSync, existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs"
import { createRequire } from "node:module"
import { tmpdir } from "node:os"
import { join } from "node:path"
import { fileURLToPath } from "node:url"

const root = fileURLToPath(new URL("../", import.meta.url))
const work = mkdtempSync(join(tmpdir(), "repico-kit-"))
const project = join(work, "我的 插件")
const kit = join(work, "create-repico.mjs")
const create = join(root, "tools/create-repico.mjs")
const key = "org.example.counter"
const text = path => readFileSync(path, "utf8")

function run(command, args, cwd = root, reject) {
  const result = spawnSync(command, args, {
    cwd, encoding: "utf8", timeout: 150000, shell: command === "npm" && process.platform === "win32",
    env: { ...process.env, PYTHON: "no-python-in-plugin-toolchain", TEST_GRANT: "1" }
  })
  if (result.error) throw result.error
  const output = result.stdout + result.stderr
  if (reject) {
    assert.notEqual(result.status, 0, output)
    assert.match(output, reject)
  } else assert.equal(result.status, 0, output)
  return output
}

function verify() {
  run(process.execPath, [create, "--export"])
  copyFileSync(join(root, "build/create-repico.mjs"), kit)
  run(process.execPath, [kit, project, "--id", key, "--name", "随手计数"], work)
  run(process.execPath, [create, project, "--id", key], work, /不覆盖/)
  run(process.execPath, [create, "bad", "--id", "org../escape"], work, /反向域名/)
  assert(!existsSync(join(work, "bad")))
  run(process.execPath, [create, "counter", "--no-install"], work)
  const manifest = join(project, "manifest.json")
  const original = text(manifest)
  assert.equal(JSON.parse(original).name, "随手计数")
  assert.equal(JSON.parse(text(join(work, "counter/manifest.json"))).id, key)
  const schema = JSON.parse(text(join(project, "repico/manifest.schema.json")))
  assert.deepEqual(schema.properties.icon.enum, text(join(root, "spec/assets/icon-names.txt")).trim().split(/\r?\n/))
  const native = text(join(root, "runtime/manifest.c")).split("names[]={")[1].split("};")[0]
  assert.deepEqual(schema.definitions.permissions.items.enum, [...native.matchAll(/"([^"]+)"/g)].map(m => m[1]).sort())
  console.log(run(process.execPath, [join(root, "tests/plugin_completions.mjs")], project).trim())

  const probe = join(project, "src/probe.ts")
  writeFileSync(probe, `
import type { SDK, Task, Event, Stream } from "repico"
import { isResult } from "../repico/events"
declare const sdk: SDK
declare const event: Event
const request: Task<Stream> = sdk.net.request({url: "https://example.com", response: "stream"})
if (isResult(event, request) && event.ok) {
  sdk.assets.preview(event.value, { width: 200, height: 220 })
  // @ts-expect-error a stream cannot be displayed before decoding
  sdk.ui.image(event.value)
}
// @ts-expect-error unknown device capability
sdk.device.shutdown()
// @ts-expect-error unsupported style
sdk.ui.text("bad", {style: "bold"})
// @ts-expect-error no DOM
document.title = "test"
// @ts-expect-error POST requires a body
sdk.net.request({url: "https://example.com", response: "json", method: "POST"})
`)
  const npm = (script, reject) => run("npm", ["run", script], project, reject)
  npm("check")
  assert(!existsSync(join(project, "dist")))
  for (const doc of [join(project, "README.md"), join(root, "docs/plugin-development.md")]) {
    writeFileSync(probe, text(doc).split("```ts\n")[1].split("```")[0])
    npm("check")
  }
  rmSync(probe)
  npm("build")
  const archive = join(project, "dist", key + ".zip")
  const first = readFileSync(archive)
  const prefix = "pico-apps/" + key + "/"
  const { unzipSync } = createRequire(join(project, "package.json"))("fflate")
  const contents = unzipSync(first)
  assert.deepEqual(Object.keys(contents).sort(), [prefix + "main.js", prefix + "manifest.json"])
  assert.equal(Buffer.from(contents[prefix + "manifest.json"]).toString(), original)
  assert.match(Buffer.from(contents[prefix + "main.js"]).toString(), /function createApp\(/)
  npm("build")
  assert.deepEqual(readFileSync(archive), first)
  writeFileSync(probe, "const invalid: number = 'x'\n")
  npm("build", /TS2322/)
  rmSync(probe)
  for (const [bad, error] of [
    [original.replace('"sdk": 1', '"sdk": 1, "s\\u0064k": 1'), /duplicate manifest key/],
    [original.replace('"optional": []', '"optional": [], "optional": []'), /duplicate manifest key/],
    [original.replace("随手计数", "字".repeat(32)), /UTF-8/],
    [original.replace('"required": []', '"required": ["network"]'), /network/],
    [original.replace('"apps"', '"unknown"'), /icon/],
    [original.replace(key, "../escape"), /id/]
  ]) {
    writeFileSync(manifest, bad)
    npm("build", error)
  }
  writeFileSync(manifest, original)
  assert.deepEqual(readFileSync(archive), first)
  console.log("Node-only initialization, type checks, manifest validation and deterministic ZIP passed")
  if (process.argv.includes("--vm")) {
    const app = join(work, "pico-apps", key)
    mkdirSync(app, { recursive: true })
    for (const [name, data] of Object.entries(contents)) writeFileSync(join(work, name), data)
    const cli = join(work, "cli")
    run(join(root, "runtime/tests/build.sh"), [cli])
    const log = run(cli, [app, "tap:520,1120", "tap:140,1120", "key:1", "tap:520,1120", "key:2"])
    assert.match(log, /清空记录？[\s\S]*离目标还差 8 次[\s\S]*exit status=1/)
    const reset = run(cli, [app, "tap:140,1120", "tap:490,680", "key:2"])
    assert.match(reset, /离目标还差 8 次[\s\S]*离目标还差 10 次/)
    console.log("Micro QuickJS startup, tap, back, persistent count and reset passed")
  }
}

try { verify() } finally { rmSync(work, { recursive: true, force: true }) }
