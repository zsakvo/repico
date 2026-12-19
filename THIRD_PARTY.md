# 第三方组件和资源

[Apache-2.0](LICENSE) 适用于 Pico Next 自研部分。下列路径有各自的来源及许可。清单随源码维护，具体版权声明以对应文件为准。

| 路径 | 来源与用途 | 许可和保留文件 |
| --- | --- | --- |
| [factory/](factory/) | [MindReset 小纸原厂固件](https://github.com/MindReset/read_pico_firmware)的板级支持、触摸、电源管理、波形、存储与传输组件 | [原厂许可](factory/LICENSE)及各组件文件头，例外见下两项 |
| [epdiy](factory/components/epdiy/) | 原厂裁剪的 [epdiy](https://github.com/vroland/epdiy)，并行电子纸驱动 | [组件修改说明](factory/components/epdiy/LICENSE)及 [LGPL-3.0-or-later](LICENSES/LGPL-3.0-only.txt)。另附 [GPL v3 文本](LICENSES/GPL-3.0-only.txt) |
| [拼音检索表](factory/components/read_pico_search/search_table.h) | 原厂生成的搜索数据 | MIT，见 [pypinyin 声明](factory/components/read_pico_search/LICENSE.pypinyin) |
| [runtime/vendor/](runtime/vendor/README.md) | Micro QuickJS 解释器与本地修改 | [MIT](runtime/vendor/LICENSE)，提交版本和改动见该目录说明 |
| [qrcodegen.c](runtime/vendor/qrcodegen.c) 和 [头文件](runtime/vendor/qrcodegen.h) | Project Nayuki 二维码生成器 | MIT，内嵌于两份源文件 |
| [reader/vendor/](reader/vendor/README.md) | miniz 3.0.2 的 DEFLATE 解码部分 | MIT，见 [miniz_tinfl.c](reader/vendor/miniz_tinfl.c) |
| [stb_image.h](platform/vendor/stb_image.h) | 图片解码 | 文件尾包含 MIT 和 Public Domain 两种声明 |
| [微信读书协议适配](sdk-apps/org.pico.weread/library.js) | 来自 CrossMux 等项目的 ES5 协议实现 | MIT，来源和原作者列表保留在文件头 |
| [Pico Core](main/pico_core.ttf) | ChillDuanSans VF 的改名子集 | [SIL OFL 1.1](spec/assets/OFL.txt) |
| [Google Sans Flex 时钟子集](spec/assets/google-sans-flex-clock.ttf) | 时钟数字与标点 | [SIL OFL 1.1](spec/assets/google-sans-flex-OFL.txt) |
| [农历数据](platform/months.inc) | 由 lunar-python 1.5.0 生成 | [MIT](LICENSES/lunar-python.txt) |
| [ISRG Root X1](main/isrg_x1.der) | 从 ESP-IDF 根证书包导出的公开根证书，供字体下载使用 | [证书来源和摘要](spec/assets/PROVENANCE.md) |

ESP-IDF 及组件管理器下载的 FreeType、TinyUSB、esp_tinyusb 和 cJSON 不存放在本仓库。固定版本见 [lumi/dependencies.lock](lumi/dependencies.lock)。构建可分发的二进制包前，应单独核查实际链接的组件、第三方声明、对应源码及重新链接材料，尤其是 epdiy。请勿仅凭顶层许可证标注整个固件镜像。

公开构建随附的图标由 [tools/icons.py](tools/icons.py) 生成。完整中文字体按需下载。联网插件引用外部服务，示例不随附账号、商业书籍或下载得到的图书封面。

## 网页模拟器

[网页构建](web/build.sh)使用 Emscripten 4.0.23、FreeType 2.13.3 和 zlib 1.3.1，与固件使用同一份 cJSON 源文件。浏览器侧的摘要与密钥派生由 [@noble/hashes](web/package.json) 提供。打包工具使用 esbuild 和 fflate，浏览器回归使用 Playwright。依赖版本与完整性信息见[锁文件](web/package-lock.json)。[站点打包脚本](web/distribute.mjs)会将运行所需的第三方声明嵌入 HTML，可在侧栏底部下载 `licenses.txt`。
