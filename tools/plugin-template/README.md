# Repico 插件

使用 Node.js 22+ 和 npm。初始化、类型检查和打包均在本机的 Node.js 中运行。用 VS Code 打开本目录，编辑 `src/main.ts` 与 `manifest.json`。新检出项目先运行 `npm ci`。无需安装全局 TypeScript、ESP-IDF 或固件源码。

- `npm run check` 检查类型、模块和包内容，不写入 dist。
- 在 VS Code 运行默认构建任务（macOS 用 ⇧⌘B，Windows 和 Linux 用 Ctrl+Shift+B），或使用 `npm run build` 生成 `dist/<id>.zip`。解压到 TF 卡根目录，检查 `/pico-apps/<id>/main.js` 和同目录的清单，安全弹出并重新扫描。构建失败不会覆盖上次成功的包。
- 更换清单或脚本会切换到新的插件存储。测试前先备份旧数据。

入口默认导出一个 `CreateApp`。使用 `import type { CreateApp } from "repico"` 获取类型，运行时代码通过相对路径导入本地 TS 文件。宿主只提供 SDK 1 与 Micro QuickJS 的标准库子集，不支持浏览器、Node.js、动态导入或 Promise。异步调用返回任务编号。请勿在 render 中写存储或提交任务。

以下片段可放在 `src/main.ts` 里，演示如何获得任务结果的类型提示。

```ts
import type { CreateApp, DeviceInfo, Task } from "repico"
import { isResult } from "../repico/events"

const createApp: CreateApp = sdk => {
  let task: Task<DeviceInfo> | undefined
  let text = "读取中"
  return {
    onStart() { task = sdk.device.info() },
    onEvent(event) {
      if (isResult(event, task)) {
        text = event.ok ? event.value.battery + "%" : event.error.code
      }
    },
    render() {
      return sdk.ui.page({ title: "电量", children: [sdk.ui.text(text)] })
    }
  }
}

export default createApp
```

完整接口提示见 [SDK 声明](repico/sdk.d.ts)。清单权限、来源和图标由编辑器的 JSON Schema 提示。工具和模板采用 Apache-2.0，详见项目内的 `repico/LICENSE`。
