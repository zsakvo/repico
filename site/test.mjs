import assert from "node:assert/strict"
import { existsSync, readFileSync } from "node:fs"
import { resolve } from "node:path"
import { pathToFileURL } from "node:url"
import { chromium } from "playwright-core"
import { md5 } from "@noble/hashes/legacy"
import { probe, inspect, sha, backup, update, readRange, SIZE, OFFSET } from "./maintenance.js"

const url = pathToFileURL(resolve("../build/site/index.html")).href
const browser = await chromium.launch(
  process.env.CHROME ? { executablePath: process.env.CHROME } : { channel: "chrome" },
)
try {
  const page = await browser.newPage({ offline: true })
  page.setDefaultTimeout(6500)
  const errors = []
  page.on("pageerror", (e) => errors.push(e.message))
  page.on("console", (e) => {
    if (e.type() === "error") errors.push(e.text())
  })
  const sizes = [1440, 1024, 781, 768, 390, 320]
  async function fits(width, view) {
    await page.setViewportSize({ width, height: 840 })
    await page.goto(url + "#" + view)
    await page.waitForTimeout(65)
    assert.equal(
      await page.evaluate(() => document.documentElement.scrollWidth > innerWidth),
      false,
      width + " " + view,
    )
  }
  for (const width of sizes) for (const view of ["home", "docs", "flash"]) await fits(width, view)
  await fits(1280, "home")
  await page.click(".gallery button:nth-child(2)")
  assert.equal(await page.getAttribute(".screen img", "src"), "shelf.png")
  await page.click(".screen")
  assert.equal(await page.getAttribute(".screen img", "src"), "reader.png")
  await page.click("a[href='#plugins']")
  await page.locator("#plugins details").last().locator("summary").click()
  assert.equal(await page.locator("#plugins canvas").count(), 10)
  await page.click("a[href='#docs']")
  await page.fill("input[type=search]", "StarDict")
  await page.click("aside nav a[href='#docs/spec/development']")
  await page.waitForSelector("article h1:has-text('Pico 开发版')")
  const links = await page.locator("aside nav a").evaluateAll((list) => list.map((a) => a.href))
  assert.equal(links.length, 25)
  for (const link of links) {
    await page.goto(link)
    await page.waitForFunction(
      () => document.querySelector("aside a[aria-current]")?.href === location.href,
    )
    assert(await page.locator("article").innerText())
    for (const anchor of await page.locator(".toc a").all()) {
      const slug = (await anchor.getAttribute("href")).split("/").pop()
      assert(await page.evaluate((key) => !!document.getElementById("h-" + key), slug))
    }
  }
  await page.goto(url + "#sim")
  const sim = page.frameLocator("iframe")
  await sim.locator("#status.ready").waitFor()
  await sim.locator("#screen[data-route='0']").waitFor()
  const [download] = await Promise.all([page.waitForEvent("download"), sim.locator("#example").click()])
  await sim
    .locator("#file")
    .setInputFiles({
      name: "example.zip",
      mimeType: "application/zip",
      buffer: readFileSync(await download.path()),
    })
  await sim.locator("#ok").click()
  await sim.getByRole("button", { name: "打开 月历", exact: true }).click()
  await sim.locator("#screen[data-route='-1']").waitFor()
  await sim.locator(".brand").click()
  await page.waitForSelector(".hero")
  // Never invoke either browser hardware picker in tests.
  await page.goto(url + "#flash")
  await page.evaluate(() => {
    Object.defineProperty(navigator.serial, "requestPort", {
      value: () => {
        throw new DOMException("cancel", "NotFoundError")
      },
    })
    Object.defineProperty(navigator.usb, "requestDevice", {
      value: () => {
        throw new DOMException("cancel", "NotFoundError")
      },
    })
  })
  for (const type of ["serial", "usb"]) {
    await page.selectOption(".install select", type)
    await page.click("#go")
    await page.waitForSelector("#notice.error")
    assert.match(await page.innerText("#notice"), /已取消/)
  }
  assert.deepEqual(errors, [])
  console.log(
    "Chrome offline: six widths, documentation, simulator ZIP install/launch, cancelled device pickers passed",
  )
} finally {
  await browser.close()
}

// Exercise the maintenance boundary with an in-memory stub and directory only.
const fixture = new Uint8Array(160)
fixture.set([233, 1])
fixture[12] = 9
fixture[23] = 1
fixture[28] = 80
fixture.set([0x32, 0x54, 0xcd, 0xab], 32)
fixture.set(new TextEncoder().encode("pico_next_lumi"), 80)
function sign(bytes) {
  bytes[127] = bytes.slice(32, 112).reduce((c, n) => c ^ n, 0xef)
  return crypto.subtle
    .digest("SHA-256", bytes.subarray(0, 128))
    .then((hash) => bytes.set(new Uint8Array(hash), 128))
}
const image = fixture
await sign(image)
const hash = await sha(image)
await inspect(image, hash)
for (let at = 0; at < image.length; at++) {
  const bad = image.slice()
  bad[at] ^= 1
  await assert.rejects(inspect(bad, await sha(bad)))
}
const other = image.slice()
other[80] = 0x61
await sign(other)
await assert.rejects(inspect(other, await sha(other)))
await assert.rejects(inspect(image, "0".repeat(64)))
const binary = "../build-lumi/pico_next_lumi.bin"
if (existsSync(binary)) {
  const app = readFileSync(binary)
  await inspect(app, await sha(app))
  console.log("Local ESP-IDF image validated offline")
}
const mac = "02:12:34:56:78:90"
const info = {
  chipId: 9,
  flashCryptCnt: 0,
  parsedFlags: { SECURE_BOOT_EN: false, SECURE_DOWNLOAD_ENABLE: false },
}
let writes = 0,
  frame,
  flash = new Uint8Array(SIZE)
const stub = {
  chip: { CHIP_NAME: "ESP32-S3", readMac: () => mac },
  detectChip() {},
  getSecurityInfo: () => info,
  detectFlashSize: () => "16MB",
  runStub() {
    this.IS_STUB = true
  },
  flashSpiAttach() {},
  transport: { read: () => frame },
  readFlash(addr, n) {
    const bytes = addr === 0x8000 ? new Uint8Array(0xc00) : flash.slice(addr - OFFSET, addr - OFFSET + n)
    frame = md5(bytes)
    return bytes
  },
  writeFlash(options) {
    assert.equal(options.eraseAll, false)
    assert.equal(options.fileArray.length, 1)
    assert.equal(options.fileArray[0].address, OFFSET)
    flash.set(options.fileArray[0].data)
    writes++
  },
}
await assert.rejects(probe(stub), /分区表/)
await assert.rejects(probe({ ...stub, detectFlashSize: () => "4MB" }), /容量|Flash/)
for (const bad of [
  { flashCryptCnt: 1 },
  { parsedFlags: { SECURE_BOOT_EN: true } },
  { parsedFlags: { SECURE_DOWNLOAD_ENABLE: true } },
]) {
  await assert.rejects(probe({ ...stub, getSecurityInfo: () => ({ ...info, ...bad }) }), /安全/)
}
await assert.rejects(
  readRange({ ...stub, transport: { read: () => new Uint8Array(16) } }, OFFSET, 10),
  /校验/,
)
const table = "../build-lumi/partition_table/partition-table.bin"
if (existsSync(table)) {
  const real = readFileSync(table)
  const orig = stub.readFlash
  stub.readFlash = (addr, n) => {
    if (addr !== 0x8000) return orig(addr, n)
    frame = md5(real)
    return real
  }
  assert.equal(await probe(stub), mac)
  const disk = {}
  const dir = {
    getDirectoryHandle: () => dir,
    getFileHandle: (name) => ({
      createWritable: () => ({
        write: (bytes) => {
          disk[name] = bytes.slice()
        },
        close() {},
      }),
      getFile: () => new Blob([disk[name]]),
    }),
  }
  const copy = await backup(stub, mac, dir)
  const go = (target) => update(stub, copy, image, hash, target, () => {})
  await assert.rejects(go("ff:ff:ff:ff:ff:ff"), /MAC/)
  disk["ota_0.bin"][5] = 1
  await assert.rejects(go(mac), /备份/)
  assert.equal(writes, 0)
  disk["ota_0.bin"][5] = 0
  await go(mac)
  assert.equal(writes, 1)
  console.log("Simulated full-slot backup, identity checks, fixed-address write and read-back passed")
} else console.log("No local partition table. Build firmware to enable successful simulated write test.")
console.log("Image corruption, wrong target, protected device and malformed transport checks passed")
