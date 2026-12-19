# 构建与测试

以下命令在仓库根目录执行，使用 POSIX Shell。固件交叉编译与 USB 维护使用 ESP-IDF 的 Python 环境，主机测试使用本机 C 编译器。

## 环境

| 场景 | 依赖 |
| --- | --- |
| 固件构建 | ESP-IDF 6.1.0 及 ESP32-S3 工具链、Python 3、GNU Make、Git |
| 快速回归 | Python 3.11 或更高、Node.js 22 或更高、支持 ASan 和 UBSan 的 Clang、64 位小端主机 |
| 完整回归或预览 | 上述环境、pkg-config、FreeType 2、IDF 下载的 cJSON 源码。非 macOS 主机另需 OpenSSL 开发文件 |
| 重建图标与字体 | [可选 Python 依赖](../tools/requirements-assets.txt)。普通固件构建无需安装 |

本项目在 macOS 上验证。已安装 ESP-IDF 时，请先运行对应安装方式提供的环境激活脚本。未安装可从 [ESP-IDF 下载页](https://github.com/espressif/esp-idf/releases/tag/v6.1)取得工具链与安装说明。用 `idf.py --version` 核对版本。

## 从源码构建

```sh
make firmware
make inspect
```

第一次配置需要网络。IDF 组件管理器按 [lumi/dependencies.lock](../lumi/dependencies.lock) 获取依赖，目标芯片已固定为 ESP32-S3。输出目录是 `build-lumi/`。应用构建包括插件打包，不需要设计文件、个人证书或设备备份。

升级已有构建目录时，ESP-IDF 会沿用本机的 `lumi/sdkconfig`。若还在使用 16 个静态收发缓冲区或默认 TLS 分配器，请先备份这个文件并将它移出 `lumi/`，再执行 `make firmware`，按需恢复本机定制项。核对 `build-lumi/config/sdkconfig.h` 中的 `CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM`、`CONFIG_ESP_WIFI_STATIC_TX_BUFFER_NUM` 和 `CONFIG_ESP_WIFI_RX_BA_WIN` 均为 8，`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC` 已启用。否则大目录同步时，即使 PSRAM 有剩余，Wi-Fi 唤醒也可能耗尽内部内存。

只打包插件可用 `make apps`。修改标准库或 JavaScript 桥后，按[运行时说明](../runtime/README.md)重新生成并提交相关源表。修改 C 文件列表时重新配置。

```sh
(cd lumi && idf.py -B ../build-lumi reconfigure build)
```

构建器可能报告镜像超过 `rescue` 的容量。这个槽保留给原有救援系统，不能用于本项目。检查应用镜像是否小于等于 `0x760000` 字节，并确认目标为 `ota_0`。刷写前请阅读[备份与回退流程](../spec/maintenance.md)。

## 主机预览

要在浏览器内运行 WASM、安装插件或导入自己的图书，请按[网页模拟器指南](web.md)操作。以下命令使用原生 C 进程提供预览。

先执行一次 `make firmware`，为主机编译准备 cJSON。在 `build/device/sd/books/` 放入公开或自有的 TXT、EPUB 测试副本，再运行以下命令。

```sh
make preview
```

在浏览器打开终端给出的 127.0.0.1 地址，按 Ctrl+C 停止。该进程会在测试卷内写入进度。左右方向键翻页，Home 回桌面，Escape 返回。预览无法模拟真实面板残影、功耗或无线设备。

用 `python3 tools/screens.py` 可重新生成首页配图。脚本单独建立临时卷，使用随代码提供的测试段落。

## 回归

```sh
make test
make test-full
python3 -B tests/maintenance.py
```

- `make test` 不需要 IDF 和设备。检查插件打包、桥接字节码、JavaScript 行为和阅读排版、链接、CSS、EPUB 解包与回退。
- `make test-full` 包含快速回归，另测原生引擎、插件安装中断、模拟账号、导入、词典、文件、输入、USB、面板和主机预览。先完成固件构建。首次运行会下载完整中文字体并核对 SHA-256。可提前运行 `python3 tools/prepare_font.py`。
- 维护工具测试需在 IDF 环境中运行，使用已构建的分区表和镜像，所有设备 IO 都由测试替身提供。以上测试不刷机。
- `python3 tests/device_pages.py` 对比同一本书空闲预排开启和关闭时的主机前台 CPU 时间。屏幕扫描和供电等待需要单独在真机上测量。

如果缺少 `cJSON.c`，先核对 `lumi/managed_components/`。如果找不到 `ft2build.h`，用 `pkg-config --cflags --libs freetype2` 检查本机依赖。不要将本机依赖缓存提交到仓库。
