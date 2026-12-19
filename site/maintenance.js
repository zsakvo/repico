// Application-only maintenance. Keep these constraints aligned with tools/maintenance.py.
import { md5 } from "@noble/hashes/legacy"
export const SIZE = 0x760000,
  OFFSET = 0x1a0000
const TABLE = "579100847bbf0d6294e51a778e1f0ea8607f3a9e17c20a167a40238a04a6986d"
const CHIP = "ESP32-S3"
const same = (a, b) => a.length === b.length && a.every((v, i) => v === b[i])
const guard = (ok, message) => {
  if (!ok) throw Error(message)
}
export async function sha(data) {
  const hash = await crypto.subtle.digest("SHA-256", data)
  return Array.from(new Uint8Array(hash), (v) => v.toString(16).padStart(2, "0")).join("")
}
export async function inspect(data, expected) {
  guard(data.length >= 112 && data.length <= SIZE, "镜像大小不符合应用分区容量")
  const u = new DataView(data.buffer, data.byteOffset, data.byteLength)
  guard(
    data[0] === 0xe9 &&
      u.getUint16(12, true) === 9 &&
      data[23] === 1 &&
      u.getUint32(32, true) === 0xabcd5432,
    "需要带摘要的 ESP32-S3 应用镜像",
  )
  const project = new TextDecoder().decode(data.subarray(80, 112)).split("\0")[0]
  guard(project === "pico_next_lumi", "仅接受 pico_next_lumi 应用镜像")
  guard(data[1] > 0 && data[1] <= 16, "镜像段数无效")
  let offset = 24,
    checksum = 0xef
  for (let i = 0; i < data[1]; i++) {
    guard(offset + 8 <= data.length, "镜像段头不完整")
    const length = u.getUint32(offset + 4, true)
    offset += 8
    guard(offset + length <= data.length && (i !== 0 || length >= 80), "镜像段长度无效")
    for (const byte of data.subarray(offset, offset + length)) checksum ^= byte
    offset += length
  }
  const end = Math.ceil((offset + 1) / 16) * 16
  guard(end + 32 === data.length && checksum === data[end - 1], "长度或校验和错误，请勿使用合并镜像")
  guard(
    same(new Uint8Array(await crypto.subtle.digest("SHA-256", data.subarray(0, end))), data.subarray(end)),
    "镜像内置摘要不匹配",
  )
  guard(/^[a-f0-9]{64}$/.test(expected) && (await sha(data)) === expected, "镜像与输入的 SHA-256 不一致")
}
export async function readRange(loader, addr, length, progress = () => {}) {
  const data = new Uint8Array(length)
  // Bound temporary allocations in esptool-js 0.7.1 and consume each stub's trailing checksum frame.
  for (let at = 0; at < length; ) {
    const size = Math.min(length - at, 128 * 1024)
    const bytes = await loader.readFlash(addr + at, size)
    const frame = await loader.transport.read(5000)
    guard(bytes.length === size && same(md5(bytes), frame), "设备回读不完整或传输校验失败")
    data.set(bytes, at)
    at += size
    progress(at / length)
  }
  return data
}
async function identify(loader) {
  const mac = (await loader.chip.readMac(loader)).toLowerCase()
  guard(
    /^(?:[a-f0-9]{2}:){5}[a-f0-9]{2}$/.test(mac) &&
      !["00:00:00:00:00:00", "ff:ff:ff:ff:ff:ff"].includes(mac),
    "设备 MAC 无效",
  )
  guard((await loader.detectFlashSize()) === "16MB", "仅支持 16 MiB Flash")
  guard((await sha(await readRange(loader, 0x8000, 0xc00))) === TABLE, "分区表不符合 Lumi 布局，已停止")
  return mac
}
export async function probe(loader) {
  await loader.detectChip()
  guard(
    loader.chip?.CHIP_NAME === CHIP && !loader.syncStubDetected,
    "请连接 ESP32-S3 并重新进入 ROM 下载模式",
  )
  const info = await loader.getSecurityInfo()
  guard(
    info.chipId === 9 &&
      !loader.secureDownloadMode &&
      info.parsedFlags.SECURE_BOOT_EN === false &&
      info.parsedFlags.SECURE_DOWNLOAD_ENABLE === false &&
      info.flashCryptCnt === 0,
    "设备安全状态不受支持，已停止",
  )
  await loader.chip.postConnect?.(loader)
  await loader.runStub()
  guard(loader.IS_STUB, "设备未启动维护程序")
  await loader.flashSpiAttach(0)
  return identify(loader)
}
async function save(dir, name, data) {
  const handle = await dir.getFileHandle(name, { create: true })
  const writable = await handle.createWritable()
  await writable.write(data)
  await writable.close()
  const saved = new Uint8Array(await (await handle.getFile()).arrayBuffer())
  guard(same(saved, data), "备份文件回读失败")
}
export async function backup(loader, mac, parent, progress) {
  guard((await identify(loader)) === mac, "设备已变更")
  const data = await readRange(loader, OFFSET, SIZE, progress)
  const meta = {
    chip: CHIP,
    mac,
    partition_sha256: TABLE,
    offset: OFFSET,
    size: SIZE,
    sha256: await sha(data),
    utc: new Date().toISOString(),
  }
  const folder = "repico-" + mac.replaceAll(":", "") + "-" + crypto.randomUUID()
  const dir = await parent.getDirectoryHandle(folder, { create: true })
  const record = new TextEncoder().encode(JSON.stringify(meta, null, 2))
  await save(dir, "ota_0.bin", data)
  await save(dir, "backup.json", record)
  return { folder, meta, dir, record }
}
export async function update(loader, backupCopy, input, expected, mac, status) {
  const { meta, dir, record } = backupCopy
  guard(mac === meta.mac && mac === (await identify(loader)), "设备 MAC 不匹配")
  const read = async (name) =>
    new Uint8Array(await (await (await dir.getFileHandle(name)).getFile()).arrayBuffer())
  guard(
    same(await read("backup.json"), record) && (await sha(await read("ota_0.bin"))) === meta.sha256,
    "备份文件已变化，已停止",
  )
  await inspect(input, expected)
  status("正在写入应用分区", 0)
  await loader.writeFlash({
    fileArray: [{ address: OFFSET, data: input }],
    flashMode: "keep",
    flashFreq: "keep",
    flashSize: "keep",
    eraseAll: false,
    compress: true,
    reportProgress: (_, done, total) => status("正在写入应用分区", done / total),
  })
  status("正在逐字节回读", 0)
  const verify = await readRange(loader, OFFSET, input.length, (n) => status("正在逐字节回读", n))
  guard(same(input, verify), "写后校验失败，请保留下载模式，按维护指南回退")
}
