import { mkdirSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs"
import { join } from "node:path"
import Ajv from "ajv"
import { zipSync } from "fflate"
import ts from "typescript"

const schema = JSON.parse(readFileSync(new URL("./manifest.schema.json", import.meta.url), "utf8"))
const validate = new Ajv({ ownProperties: true }).compile(schema)

// JSON.parse keeps only the last duplicate. Inspect decoded keys in the original syntax tree too.
function checkKeys(object, source) {
  const keys = new Set()
  for (const prop of object.properties) {
    const key = prop.name.text
    if (keys.has(key)) throw new Error("duplicate manifest key: " + key)
    keys.add(key)
    if (key === "sdk" && prop.initializer.getText(source) !== "1") throw new Error("sdk 必须为整数 1")
    if (ts.isObjectLiteralExpression(prop.initializer)) checkKeys(prop.initializer, source)
  }
}

export function validateManifest(raw) {
  if (!raw.length || raw.length > 8192) throw new Error("manifest.json 大小应为 1 至 8192 字节")
  const text = new TextDecoder("utf-8", { fatal: true, ignoreBOM: true }).decode(raw)
  const data = JSON.parse(text)
  if (!validate(data)) {
    const error = validate.errors[0]
    throw new Error("manifest.json" + error.instancePath + " " + error.message)
  }
  const source = ts.parseJsonText("manifest.json", text)
  checkKeys(source.statements[0].expression, source)
  for (const key of ["name", "detail", "version", "icon"]) {
    const value = data[key]
    if (value !== undefined && (!value.isWellFormed() || /[\x00-\x1f\x7f]/.test(value) ||
        Buffer.byteLength(value) > schema.properties[key].maxLength))
      throw new Error("manifest.json 字段非法或超过 UTF-8 字节限制 " + key)
  }
  const caps = [...data.permissions.required, ...data.permissions.optional]
  if (new Set(caps).size !== caps.length) throw new Error("权限不能同时声明为必需和可选")
  if (caps.includes("network") !== Boolean(data.origins.length))
    throw new Error("network 权限和 HTTPS 来源必须同时声明")
  for (const origin of data.origins) {
    const [host, port] = origin.slice(8).split(":")
    const labels = host.split(".")
    if (labels.length < 2 || !/^[a-z]/.test(labels.at(-1)) ||
        labels.some(s => !s || s.length > 63 || s.startsWith("-") || s.endsWith("-")) ||
        (port && (port.startsWith("0") || Number(port) > 65535))) throw new Error("非法来源 " + origin)
  }
  return data.id
}

export function packagePlugin(id, raw, code, check) {
  const script = Buffer.from(code)
  if (script.length > 192 * 1024 || script.includes(0)) throw new Error("main.js 超过 192 KiB 或含零字节")
  if (!/\bfunction\s+createApp\s*\(/.test(code)) throw new Error("缺少 createApp 入口")
  const prefix = "pico-apps/" + id + "/"
  const archive = zipSync({
    [prefix + "manifest.json"]: raw,
    [prefix + "main.js"]: script
  }, { level: 6, mtime: new Date(1980, 0, 1) })
  if (check) return
  mkdirSync("dist", { recursive: true })
  const path = join("dist", id + ".zip")
  const temp = path + "." + process.pid + ".tmp"
  try {
    writeFileSync(temp, archive, { flag: "wx" })
    renameSync(temp, path)
  } finally {
    rmSync(temp, { force: true })
  }
  return path
}
