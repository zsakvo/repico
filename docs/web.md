# Repico 网页模拟器

## 直接运行

解压 `repico-web.zip`，进入解压后的 `repico-web`，使用 Node.js 22 或以上运行 `node serve.mjs`。访问 [本机模拟器](http://127.0.0.1:4173/)。无需安装 npm 依赖或 ESP-IDF。服务器只读取站点静态文件，插件、书籍与存档留在浏览器内。直接双击 HTML 无法加载 Worker 和 WebAssembly。

![Repico 网页模拟器与插件安装面板](screens/web.png)

## 使用

1. 点击、长按或滑动纸屏。底部左右键在阅读中翻页，中键回桌面。键盘支持左右方向键、Home 和 Esc。相机按钮导出 684 × 1216 的屏幕 PNG。
2. 在「插件管理」下载月历示例，或使用[脚手架](plugin-development.md)的构建产物。选择 ZIP 或将其拖到页面，核对名称和版本，确认后点击播放图标。也可从设备「全部应用 → 存储卡」打开。
3. 安装包仅接受 `pico-apps/<id>/manifest.json` 和同目录的 `main.js`。ZIP 最多 2 MiB，最多 32 个插件，解压后合计最多 1 MiB。固件检查目录、CRC、清单和脚本语法。校验无法证明作者身份，请只安装可信插件。权限仍在设备画面中确认。卸载保留私有存档，修改清单或脚本会使用独立存储。
4. 「本地图书」支持导入单个 32 MiB 以内的 TXT 或 EPUB。样书《沿海慢行》是内置测试文本。
5. 虚拟卡使用当前站点的 IndexedDB，使用同一浏览器和端口可继续上次的会话。清除站点数据会清空模拟卡。存储不可用时页面会显示临时状态。请保留原文件，避免多个标签页同时改写同一张卡。

## 从源码构建

使用 Node.js 22+、npm、POSIX shell、curl 和 Emscripten 4.0.23。用 emsdk 安装并激活该版本后，在仓库根目录运行以下命令。首次构建需联网获取依赖，cJSON 优先复用本地匹配的原厂组件。

```sh
npm --prefix web ci
npm --prefix web run build
npm --prefix web start
```

输出 `build/web/` 为静态站点，`build/repico-web.zip` 另附本机服务器和使用说明。也可将站点放在独立的 HTTPS 来源，配置 .wasm 为 application/wasm，.mjs 为 text/javascript。不要将整个仓库暴露为静态目录。

运行 `npm --prefix web test`，使用本机 Chrome 无头测试。可用环境变量 `CHROME` 指定 Chromium 可执行文件。测试临时启动独立服务器，覆盖翻页、插件权限、安装、拒绝非法包、重启、存储恢复、卸载、TXT 和 EPUB 打开。可设置 `REPICO_ZIP` 为默认计数器脚手架示例的绝对 ZIP 路径，额外验证实际编译产物。

## 实现与限制

[构建入口](../web/build.sh)直接编译固件界面、排版、灰阶绘制、目录和 Micro QuickJS。浏览器的 [Worker](../web/worker.js) 调用 [WASM 设备适配层](../web/host.c)，显示原始四位灰度帧。插件交给固件脚本引擎执行。节点绘制、触摸命中、权限提示、阅读分章与进度沿用固件逻辑。

浏览器没有执行 ESP32-S3 指令、Bootloader、原厂屏驱或射频协议栈。Wi-Fi、联网服务、蓝牙、USB、PIN 写入与真实电量不可用。浏览器帧率不能用来推断真机翻页耗时、残影或功耗。站点依赖与字体许可随包保存在 `licenses.txt`。
