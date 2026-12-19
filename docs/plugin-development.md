# 用 TypeScript 开发 Repico 插件

准备 Node.js 22 或以上和 npm。首次安装开发依赖需要访问 npm 或已填充的本地缓存。插件可以在固件仓库外独立开发，无需 Python、ESP-IDF、全局 TypeScript 或真机。Node.js 负责开发和打包。设备端由 Micro QuickJS 执行打包后的 ES5 脚本。

## 创建项目

如果你拿到的是单文件脚手架，在它所在的目录运行以下命令。

```sh
node create-repico.mjs counter --id org.example.counter --name 随手计数
cd counter
npm run build
```

如果你有固件源码，可以在仓库根目录直接运行以下命令。

```sh
node tools/create-repico.mjs ../counter --id org.example.counter --name 随手计数
cd ../counter
npm run build
```

选择其中一种方式。默认自动执行 `npm ci`，如需先创建源文件可加 `--no-install`，随后在项目中运行 `npm ci`。脚手架只写入新目录或空目录。省略参数时使用目录名作为应用名，ID 默认为 `org.example.<目录名>`。发布前请换成自己的反向域名。插件 ID 最多 48 字节，每段以小写字母开头。

## 编辑与补全

用 VS Code 打开生成的项目根目录。支持 TypeScript 语言服务的其他编辑器也可读取类型声明。

| 文件 | 用法 |
| --- | --- |
| `src/main.ts` | 默认导出 `CreateApp`。在 `sdk.`、`sdk.ui.`、`event.` 后触发补全，悬停查看参数和限制 |
| `src/counter.ts` | 示例业务逻辑。其他模块也通过相对路径导入 |
| `manifest.json` | 修改应用名、ID、版本、权限、HTTPS 来源和图标。应用名用于启动器，页面标题由 `ui.page` 指定 |
| `repico/sdk.d.ts` | [SDK 1 的类型声明](../tools/plugin-template/repico/sdk.d.ts)，包括组件、事件、任务、错误和资源句柄 |
| `repico/events.ts` | 通过 `isResult` 收窄任务结果 |
| `.vscode/` | 关联清单 JSON Schema、项目 TypeScript 和默认构建任务 |

模板提供可直接使用的计数器。点击「记一次」会保存进度。清零前显示确认框，侧键可关闭确认框。试着修改 `src/counter.ts` 的目标值，再运行构建任务。

## 处理异步任务

SDK 调用立即返回任务编号。不同操作的结果共用同一个事件通道。先匹配编号，再用 `event.ok` 区分结果和错误。以下是可以直接替换 `src/main.ts` 的示例。

```ts
import type { CreateApp, DeviceInfo, Task } from "repico"
import { isResult } from "../repico/events"

const createApp: CreateApp = sdk => {
  let task: Task<DeviceInfo> | undefined
  let text = "读取中"
  return {
    onStart() { task = sdk.device.info() },
    onEvent(event) {
      if (!isResult(event, task)) return
      text = event.ok ? event.value.battery + "%" : event.error.code
    },
    render() {
      return sdk.ui.page({ title: "电量", children: [sdk.ui.text(text)] })
    }
  }
}

export default createApp
```

宿主同时只接受一个服务任务和一个延时任务。提交失败可能同步抛错。处理网络或敏感操作前，请查阅[权限及错误处理](../spec/plugin-sdk.md)、[宿主服务](../spec/plugin-sdk-services.md)和[组件布局](../spec/plugin-sdk-ui.md)。插件用 `import type` 引用 SDK 类型，运行时只使用宿主传入的 `sdk`。

## 检查、打包与安装

- `npm run check` 进行严格类型检查、模块合并和临时试打包。不会写入 `dist`。
- `npm run build` 或 VS Code 默认构建任务（macOS 用 ⇧⌘B，Windows 和 Linux 用 Ctrl+Shift+B）生成 `dist/<id>.zip`。失败时请勿误用上次的 ZIP。
- ZIP 内只有 `pico-apps/<id>/manifest.json` 和 `pico-apps/<id>/main.js`。使用读卡器或 USB 独占共享，先备份旧包，再解压到 TF 卡根目录，安全弹出后重新扫描。更改脚本或清单后，新包会使用独立存储。

TypeScript 负责降级到 ES5，Rollup 合并本地模块，[Node.js 打包器](../tools/plugin-template/repico/package.mjs)用 Ajv 校验清单、检查重复键与 UTF-8 字节限制，再用 fflate 生成 ZIP。脚本上限 192 KiB，清单上限 8 KiB。不要使用 npm 运行时依赖、浏览器或 Node.js API、动态导入和 Promise。Micro QuickJS 只实现部分标准库。通过类型检查仍需验证实际界面高度、可用内存和设备行为。

## 在模拟器中试用

打开[网页模拟器](web.md)，把 `dist/<id>.zip` 拖到插件区，确认安装后点三角按钮启动。插件保存在浏览器内的虚拟卡上，和真实设备的数据相互独立。

## 维护脚手架

在固件仓库根目录运行 `node tools/create-repico.mjs --export`（或 `make plugin-kit`）导出 `build/create-repico.mjs`。只需把这个文件交给插件开发者。生成项目保留创建时的 SDK 快照，升级时用新脚手架生成临时项目，比对类型、配置和构建工具，再重新验证自己的源码。

```sh
node tests/plugin_kit.mjs
node tests/plugin_kit.mjs --vm
```

第一条命令验证独立初始化、真实语言服务补全、类型错误拦截、清单和打包一致性。第二条还会编译仓库内的 Micro QuickJS 主机测试程序，执行安装包中的脚本并模拟触控、侧键、重启与重置。运行第二条前请按[构建说明](build.md)准备 cJSON 和主机编译环境。主机回放不会写入设备。
