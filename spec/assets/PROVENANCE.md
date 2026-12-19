# 固件资源来源

默认构建所需的字库、公开图标包、内嵌图形与根证书均已入库。可选的重建工具依赖见 [requirements-assets.txt](../../tools/requirements-assets.txt)。

## 图标

[公开图标](public/icons.bin)由[几何绘制程序](../../tools/icons.py)独立生成，按照 [icon-names.txt](icon-names.txt) 排序。每项是 48 × 48、4 位透明度的 1,152 字节数据，高半字节在前。运行 `make icons` 重建，用 `python3 tools/icons.py --check` 核对。

如已在本机拥有相同格式的自用图标，可放入忽略路径 `spec/assets/icons.bin`，用单独构建目录运行 `(cd lumi && idf.py -B ../build-local -DPICO_LOCAL_ICONS=ON build)`。主机预览可用 `CFLAGS=-DPICO_LOCAL_ICONS make preview`。不要将本地资源或用其构建的镜像混入公开发布物。公开构建始终显式关闭此选项。

## 字体

- [ChillDuanSans VF v1.30](https://github.com/Warren2060/ChillDuanSans/releases/tag/v1.30) 的原始文件长 16,320,196 字节。下载工具和设备指向[固定版本](https://github.com/MindReset/read_pico_firmware/blob/6a247cc94420b85c650b32a6b2c063a360070eee/sdcard/fonts/ChillDuanSansVF.ttf)，SHA-256 为 `966286fc44907d4123528e1efb98c08e51fff013cd083140fdad1bf6b593555c`，许可见 [OFL.txt](OFL.txt)。
- Pico Core 是已改名的内置子集。先运行 `python3 tools/prepare_font.py` 核验原件，再运行 `python3 tools/device_font.py` 生成子集。生成工具根据代码中的字符选择字形。更改界面文字后请检查缺字和字库体积。
- [Google Sans Flex](https://fonts.google.com/specimen/Google+Sans+Flex) 采用时钟所需子集，保留[原始许可](google-sans-flex-OFL.txt)。

## 其他资源

- [海岸插图](coast.inc)来自本项目自行绘制的设计稿，342 × 178，四灰阶。编译不依赖设计工具。
- [ISRG Root X1](../../main/isrg_x1.der) 从 ESP-IDF 6.1 的根证书集合导出，SHA-256 为 `96bcec06264976f37460779acf28c5a7cfe8a3c0aae11a8ffcee05c0bddf08c6`。
- README 截图来自 [主机渲染脚本](../../tools/screens.py)和临时构造的书库。
