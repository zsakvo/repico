# Repico 网页模拟器

## 直接运行

双击 `repico-web.html`，或将它拖进桌面浏览器即可运行。拿到 `repico-web.zip` 时请先解压。无需 Node.js、服务器、浏览器扩展或网络连接。已在 Chrome 的离线模式下验证。

WASM、Worker、字体、示例插件和授权声明均嵌入 HTML。页面通过 Blob 启动 Worker，直接传入 WASM 字节，不请求外部文件。

![Repico 网页模拟器与插件安装面板](screens/web.png)

## 使用

1. 点击、长按或滑动纸屏。底部左右键在阅读中翻页，中键回桌面。键盘支持左右方向键、Home 和 Esc。相机按钮导出 684 × 1216 的屏幕 PNG。
2. 在「插件管理」下载月历示例，或使用[脚手架](plugin-development.md)的构建产物。选择 ZIP 或将其拖到页面，核对名称和版本，确认后点击播放图标。也可从设备「全部应用 → 存储卡」打开。
3. 安装包仅接受 `pico-apps/<id>/manifest.json` 和同目录的 `main.js`。ZIP 最多 2 MiB，最多 32 个插件，解压后合计最多 1 MiB。固件检查目录、CRC、清单和脚本语法。校验无法证明作者身份，请只安装可信插件。权限仍在设备画面中确认。卸载保留私有存档，修改清单或脚本会使用独立存储。
4. 「本地图书」支持导入单个 32 MiB 以内的 TXT 或 EPUB。样书《沿海慢行》是内置测试文本。
5. 虚拟卡保存在浏览器的 IndexedDB 中，HTML 本身不会被改写。建议使用同一浏览器及同一路径重新打开。不同浏览器对本地文件存储的处理可能不同。旧版 localhost 站点的数据不会自动迁移。临时模式下关闭页面会丢失改动，请保留原始 ZIP 和书籍。避免在多个标签页同时改写同一张卡。

## 从源码构建

使用 Node.js 22+、npm、POSIX shell、curl 和 Emscripten 4.0.23。用 emsdk 安装并激活该版本后，在仓库根目录运行以下命令。首次构建需联网获取依赖，cJSON 优先复用本地匹配的原厂组件。

```sh
npm --prefix web ci
npm --prefix web run build
```

主产物是 `build/repico-web.html`。另生成只含这一个文件的 `build/repico-web.zip`，以及内容相同的 `build/web/index.html`，可直接用于静态托管。只有从源码构建和运行自动化测试需要开发工具。

运行 `npm --prefix web test`，使用本机 Chrome 无头测试。可用环境变量 `CHROME` 指定 Chromium 可执行文件。测试将 HTML 单独放进临时目录，禁用网络后从 `file://` 直接打开，覆盖翻页、插件权限、安装、拒绝非法包、重启、存储恢复、卸载、TXT 和 EPUB 打开。可设置 `REPICO_ZIP` 为默认计数器脚手架示例的绝对 ZIP 路径，额外验证实际编译产物。

## 实现与限制

[构建入口](../web/build.sh)直接编译固件界面、排版、灰阶绘制、目录和 Micro QuickJS。浏览器的 [Worker](../web/worker.js) 调用 [WASM 设备适配层](../web/host.c)，显示原始四位灰度帧。插件交给固件脚本引擎执行。节点绘制、触摸命中、权限提示、阅读分章与进度沿用固件逻辑。

浏览器没有执行 ESP32-S3 指令、Bootloader、原厂屏驱或射频协议栈。Wi-Fi、联网服务、蓝牙、USB、PIN 写入与真实电量不可用。浏览器帧率不能用来推断真机翻页耗时、残影或功耗。点击侧栏底部的「许可」可下载内嵌的第三方声明。
