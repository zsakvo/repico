# 小纸 Pico · Pico Next

面向小纸 Pico 的 ESP32-S3 电子纸固件。支持本地 TXT 和 EPUB 阅读、USB 传书、蓝牙翻页器、静态锁屏，以及通过 TF 卡安装的 JavaScript 应用。

**开发版** · ESP-IDF 6.1 · 684 × 1216 · 16 级灰度 · 16 MiB Flash · 8 MiB PSRAM

[静态官网与网页刷机](site/README.md) · [单文件离线模拟器](docs/web.md) · [使用指南](spec/development.md) · [构建与测试](docs/build.md) · [TypeScript 插件开发](docs/plugin-development.md) · [插件 SDK](spec/plugin-sdk.md) · [更新与回退](spec/maintenance.md) · [贡献指南](CONTRIBUTING.md)

| 桌面 | 书架 | 正文 | 阅读工具 |
| --- | --- | --- | --- |
| ![桌面与续读](docs/screens/home.png) | ![封面网格](docs/screens/shelf.png) | ![正文](docs/screens/reader.png) | ![阅读工具](docs/screens/menu.png) |

以上画面由[主机预览程序](tools/screens.py)调用固件渲染器生成。书目、时间和电量使用测试数据。

## 先确认设备

本仓库只构建 [Lumi 分区布局](lumi/partitions.csv)的应用镜像。固件使用 ESP-IDF 和小纸原厂板级组件，Lumi 是设备现有的分区布局名称。插件使用 Pico Next 自己的 SDK。

**请勿将应用镜像写入地址零或救援分区。** 当前版本只支持在已采用对应布局的设备上更新。请先核对设备、备份应用分区和个人数据，再按[维护指南](spec/maintenance.md)操作。单槽更新期间不要断电。固件不迁移旧设置、账号或应用存档。

## 快速开始

在已激活的 ESP-IDF 6.1 环境中，从仓库根目录运行下列命令。构建和检查均不连接设备。

```sh
make firmware
make inspect
```

| 产物 | 用途 |
| --- | --- |
| `build-lumi/pico_next_lumi.bin` | 仅应用分区镜像 |
| `build/pico-sd-apps.zip` | 十款随附插件，解压到卡根目录 |
| `build/sdk-card/pico-apps/` | 供本机测试和单个插件调试的展开目录 |

有可写 TF 卡时，首次启动会补齐缺失的随附插件。已存在的同名包不会自动替换。使用自编插件时，先备份原包再手动更新。想先在电脑上试读，可按[主机预览说明](docs/build.md#主机预览)运行 `make preview`。

## 功能与边界

- **阅读**　按书保存进度和排版，支持内嵌封面、插图缩放、书内链接、搜索、选字和摘录。EPUB 使用[有限的 CSS 子集](reader/README.md)，不支持 DRM。
- **设备**　支持 Wi-Fi、校时、蓝牙翻页、USB 整卡共享和局域网传书。完整中文字库可选，首次开机可跳过联网。
- **扩展**　[随附应用](sdk-apps/README.md)包括微信读书、获取封面、字体下载、阅读手记、离线词典、网络书库、静态锁屏、设备诊断、五子棋和 2048。外部网站可能拒绝请求。微信读书进度只读，仅能保存服务授权提供的完整文件。

## 开发第一个插件

准备 Node.js 22+ 和 npm。下面的命令会在仓库旁创建独立项目，安装固定版本的依赖并打包。开发插件无需安装 ESP-IDF。

```sh
node tools/create-repico.mjs ../counter --id org.example.counter --name 随手计数
cd ../counter
npm run build
```

用 VS Code 打开项目目录，在 `src/main.ts` 输入 `sdk.` 查看补全。将 `dist/org.example.counter.zip` 解压到卡根目录。详见[插件开发指南](docs/plugin-development.md)，包含独立脚手架、清单提示和异步任务示例。

## 参与开发

[代码与数据流](docs/architecture.md)说明阅读、显示、应用和存储的边界。提交前运行 `make test`。涉及设备适配和插件宿主时，再运行 `make test-full`。请通过[问题反馈指引](CONTRIBUTING.md#报告问题)提供可复现样本。

## 许可

项目自研代码采用 [Apache-2.0](LICENSE)。原厂组件、解释器、图像解码器、字体及其他第三方文件保留各自的许可。请查阅 [NOTICE](NOTICE)、[第三方清单](THIRD_PARTY.md)和[发布检查表](docs/release.md)。
