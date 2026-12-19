# Repico 静态官网

构建后可直接打开 `build/site/index.html`，或把整个 `build/site/` 放在 HTTPS 静态站点的任意子目录。浏览器端没有 Node.js 进程、代理接口或统计脚本。文档和全文检索由本站生成，WASM 模拟器在单独的页面运行，刷机使用浏览器本地文件和设备权限。页面不提供固件镜像下载。

## 从源码构建

在仓库根目录准备 Node.js 22 以上、Python 3、Make 和[模拟器构建环境](../docs/web.md)。

```sh
make apps plugin-kit
npm --prefix web ci
npm --prefix web run build
npm --prefix site ci
npm --prefix site run build
npm --prefix site test
```

已生成 `build/repico-web.html`、`build/create-repico.mjs` 和 `build/pico-sd-apps.zip` 时，只需执行最后三条命令。修改固件或插件后应重新构建依赖产物。测试默认使用本机 Chrome，也可用环境变量 `CHROME` 指定可执行文件。测试不申请真机权限。若事先运行过 `make firmware`，会额外读取本地镜像与分区表，完成模拟写入及回读。

## 内容与发布

- 在 [build.mjs](build.mjs) 的目录中登记新的 Markdown。仅收录已审核、可公开的资料，使用仓库相对链接。正文仅渲染 Markdown，链接到源码的文字保留源路径提示。文档站使用哈希路由，无需服务器重写。
- 首页书屏来自 [固件预览](../docs/screens/)，插件图标从公开图标包生成。山水底图为本项目生成的插画，设备外壳为 CSS 示意。网络服务的在线可用性以实际提供方为准。
- 仅部署干净构建的站点目录。不要把项目根目录、个人备份、密钥或调试产物交给静态托管服务。检查第三方声明和 `licenses.txt`。部署前在目标 HTTPS 域名复测 WASM Worker、虚拟卡存储、ZIP 导入和浏览器权限。请勿对模拟器页面自动改写或压缩内联脚本，它使用 CSP 哈希校验。

## 网页更新的验证边界

浏览器写入流程仍在实机验证前。先备份个人资料，使用可恢复的测试设备。已有命令行流程见[维护指南](../spec/maintenance.md)。此站点只支持桌面 Chrome，需安全上下文与目录读写权限。建议 HTTPS 或 localhost 顶层页面。页面不扫描端口，也不提供全片擦除、初次烧录或网页回退。

1. 仅选择 Espressif 原生 USB Serial/JTAG 的 `303a:1001` 接口。默认使用 [Web Serial](https://developer.chrome.com/docs/capabilities/serial)，可选择 [WebUSB](https://developer.chrome.com/docs/capabilities/usb) 和 [CDC 适配器](https://github.com/google/web-serial-polyfill)。系统驱动已占用时，WebUSB 可能无法声明接口。不要为此卸载驱动。
2. [esptool-js](https://github.com/espressif/esptool-js) 负责 ROM 与内存维护程序通信。[maintenance.js](maintenance.js) 校验 ESP32-S3、安全标志、Flash 容量、固定分区表摘要与设备 MAC。无法确认状态时拒绝写入。为避免误判，只接受 Flash 加密计数为零的设备。
3. 备份完整应用槽及元数据到本地新目录，回读后再核对。使用独立来源的 SHA-256 和可信构建，输入目标 MAC 确认。摘要只能检查文件一致性，不能证明发布者身份。只写入 `0x1a0000` 开始的应用镜像，随后逐字节比较，不切换启动槽。
4. 真机发布门槛包括两种传输分别验证、备份可由维护工具识别、写入和复位后启动、异常中断及回退演练。在这些验证完成前，不要承诺支持普通用户自行升级。
