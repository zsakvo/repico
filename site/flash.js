import { ESPLoader, Transport, ESPRESSIF_VID, USB_JTAG_SERIAL_PID } from "esptool-js"
import { serial as usb } from "web-serial-polyfill"
import { probe, backup, update, inspect, SIZE } from "./maintenance.js"

const titles = ["连接设备", "备份应用", "核对固件", "写入与校验"]
const filters = [{ usbVendorId: ESPRESSIF_VID, usbProductId: USB_JTAG_SERIAL_PID }]
export function mountFlash(root, icon, confirm) {
  const state = { busy: false, dispose: () => close(false) }
  const $ = (sel) => root.querySelector(sel)
  let loader,
    mac,
    copy,
    step = PREVIEW && confirm ? 2 : 0,
    writing = false
  if (PREVIEW) mac = "02:00:00:00:00:01"
  const unsupported =
    !PREVIEW && (!isSecureContext || !window.showDirectoryPicker || (!navigator.serial && !navigator.usb))
  function draw() {
    root.innerHTML = `<section class="install wrap">
      <div class="row"><h1>在线刷机</h1><a class="link" href="#docs/spec/maintenance">${icon("book")}维护指南</a></div>
      <p>${PREVIEW ? "画布演示 · 使用示例设备，不会访问 USB 或写入固件。" : "开发版 · 使用桌面 Chrome 和 USB 数据线，仅更新小纸 Pico 的应用分区。"}</p>
      <ol>${titles.map((title, i) => `<li class="${step === i ? "active" : step > i ? "done" : ""}"><span>${i < step ? icon("check") : i + 1}</span>${title}</li>`).join("")}</ol>
      <div class="stage">
      <div class="panel"></div>
      <div class="facts">
        <h3>${icon("device")}小纸 Pico</h3>
        <dl><dt>芯片</dt><dd>ESP32-S3</dd><dt>Flash</dt><dd>16 MiB</dd><dt>分区布局</dt><dd>Lumi</dd><dt>目标分区</dt><dd>ota_0</dd>${step ? `<dt>MAC</dt><dd>${mac}</dd>` : ""}</dl>
        <p>保留引导器、救援程序和 TF 卡。开发版不迁移旧设置和存档。</p>
      </div></div>
      <div role="status" id="notice"></div>
      <div id="meter" hidden><progress max="1"></progress></div>
    </section>`
    const panel = $(".panel")
    if (step === 0) {
      panel.innerHTML = `<h2>用 USB 连接小纸 Pico</h2>
      <p>退出传书模式，关闭串口监视器。让设备进入下载模式，在 Chrome 弹窗中选择 Espressif USB JTAG/Serial。连接会重启设备，暂不写入。</p>
      ${
        unsupported
          ? '<p class="error">当前环境无法访问串口或保存备份。请使用桌面 Chrome，从 HTTPS 或 localhost 打开。</p>'
          : `
      <label>连接方式<select><option value="serial" ${!PREVIEW && !navigator.serial ? "disabled" : ""}>Web Serial · USB 串口</option><option value="usb" ${!PREVIEW && !navigator.usb ? "disabled" : ""}>WebUSB · 直连</option></select></label>
      <small>如果系统驱动已占用 USB 接口，请选 Web Serial。</small>
      <button id="go" class="btn orange">${icon("usb")}连接并检查</button>`
      }`
      if (!unsupported) {
        if (!PREVIEW && !navigator.serial) $("select").value = "usb"
        $("#go").onclick = () =>
          perform(async () => {
            if (!PREVIEW) {
              const api = $("select").value === "usb" ? usb : navigator.serial
              const port = await api.requestPort({ filters })
              message("正在核对芯片、安全状态、容量和分区表…")
              loader = new ESPLoader({
                transport: new Transport(port),
                baudrate: 115200,
                serialOptions: { bufferSize: 131072 },
                debugLogging: false,
              })
              mac = await probe(loader)
            }
            step = 1
            draw()
          })
      }
    } else if (step === 1) {
      panel.innerHTML = `<h2>保存当前应用</h2><p>请选一个本地文件夹。浏览器会新建子目录，保存整个 7.375 MiB 应用分区和设备记录，随后回读核对。个人图书和设置需另行备份。</p>
      <button class="btn orange" id="go">${icon("download")}选择目录并备份</button>`
      $("#go").onclick = () =>
        perform(async () => {
          if (!PREVIEW) {
            const folder = await window.showDirectoryPicker({ mode: "readwrite" })
            copy = await backup(loader, mac, folder, (n) => message("正在备份应用", n))
          }
          step = 2
          draw()
        })
    } else if (step === 2) {
      panel.innerHTML = `<h2>核对应用镜像</h2>
        <details><summary>备份已保存并校验</summary><small></small></details>
        ${
          PREVIEW
            ? "<p>示例文件 · pico_next_lumi.bin<br>SHA-256 已核对</p>"
            : `<label>可信构建的应用文件<input type="file" accept=".bin"></label>
        <label>从可信渠道独立取得的 SHA-256<input id="hash" maxlength="64" autocomplete="off" placeholder="64 位十六进制摘要"></label>
        <label>输入设备信息中的 MAC 确认目标<input id="mac" autocomplete="off" placeholder="xx:xx:xx:xx:xx:xx"></label>`
        }
        <label class="accept"><input type="checkbox">已核对设备和备份。单槽写入期间不能断电或关闭页面。</label>
        <button class="btn orange" id="go" disabled>${PREVIEW ? "演示写入" : "确认写入应用分区"}</button>`
      $("details small").textContent = PREVIEW
        ? "示例备份 · ota_0.bin"
        : copy.folder + " · SHA-256 " + copy.meta.sha256
      const check = $("input[type=checkbox]")
      panel.oninput = () =>
        ($("#go").disabled =
          !check.checked ||
          (!PREVIEW &&
            (!$("input[type=file]").files.length ||
              !/^[a-f0-9]{64}$/i.test($("#hash").value) ||
              $("#mac").value.toLowerCase() !== mac)))
      $("#go").onclick = () =>
        perform(async () => {
          if (!PREVIEW) {
            const file = $("input[type=file]").files[0],
              hash = $("#hash").value.toLowerCase(),
              target = $("#mac").value.toLowerCase()
            if (!file || file.size > SIZE || !check.checked || target !== mac)
              throw Error("请核对文件、设备和确认选项")
            const data = new Uint8Array(await file.arrayBuffer())
            await inspect(data, hash)
            step = 3
            draw()
            message("正在复核设备和备份…")
            await update(loader, copy, data, hash, target, (label, n) => {
              writing = true
              message(label, n)
            })
            await close(true)
          }
          step = 4
          draw()
        })
    } else if (step === 3) {
      panel.innerHTML =
        "<h2>请保持设备连接</h2><p>不要关闭此页、拔出数据线或切断电源。写入后会逐字节回读。</p>"
    } else {
      panel.innerHTML = `<h2>${PREVIEW ? "演示结束" : "写入和回读校验通过"}</h2><p>${PREVIEW ? "画布未连接真实设备。" : "请检查设备是否启动。更新不会切换启动槽，如仍在救援界面，请查阅维护指南。"}</p><a class="btn dark" href="#docs">阅读使用指南</a>`
    }
    if (step === 1 || step === 2) {
      panel.insertAdjacentHTML("beforeend", '<button id="stop">断开连接</button>')
      $("#stop").onclick = () =>
        perform(async () => {
          await close(true)
          step = 0
          draw()
        })
    }
  }
  function message(text, n) {
    $("#notice").textContent = text + (n == null ? "" : " " + Math.round(n * 100) + "%")
    $("#meter").hidden = n == null
    if (n != null) $("progress").value = n
  }
  async function close(reset) {
    const client = loader
    loader = null
    if (!client) return
    try {
      if (reset) await client.after("hard_reset")
    } finally {
      await client.transport.disconnect().catch(() => {})
    }
  }
  async function perform(fn) {
    if (state.busy) return
    state.busy = true
    const panel = $(".panel")
    panel.inert = true
    try {
      await fn()
    } catch (e) {
      const cancelled = ["NotFoundError", "AbortError"].includes(e.name)
      if (step === 0 || step === 3) {
        await close(false)
        step = 0
        draw()
      }
      $("#notice").className = "error"
      message(
        writing
          ? "写入或复位未能确认。请保留备份，按维护指南检查设备后再操作。 " + e.message
          : cancelled
            ? "已取消选择，未写入固件。"
            : "已停止，未写入固件。 " + e.message,
      )
      writing = false
    } finally {
      panel.inert = false
      state.busy = false
    }
  }
  draw()
  return state
}
