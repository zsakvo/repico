# Lumi 应用更新与回退

`tools/maintenance.py` 在本机通过 [Espressif esptool 的 Python 接口](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/scripting.html) 操作指定串口。以下命令在 `pico-next` 下执行。已用 esptool 5.4.0 验证本机 Lumi 布局的整应用槽备份、开发版写入、逐字节回读、复位和启动。回退路径仅验证过模拟设备。

## 先核实适用范围

- 只能操作 ESP32-S3、16 MiB Flash、分区表与 [Lumi 布局](../lumi/partitions.csv) 完全相同的设备。读取 `0x8000` 起的 `0xC00` 字节比对固定摘要。安全下载模式、安全启动或 Flash 加密开启时停止。
- 写入地址固定为 `ota_0` 起点 `0x1a0000`，分区长度 `0x760000`，终点不含 `0x900000`。工具不改引导器、分区表、救援程序、NVS、启动选择、字体或 TF 卡。若设备原先未选择该应用启动，写入也不会切换启动槽。
- 单槽原地写入中断可能导致应用无法启动。确保供电稳定，退出文件传输，关闭串口监视器。先独立保存可用备份。摘要可以检测文件变化，不能证明发布者身份。只接受来自可信构建的应用文件，核对独立取得的 SHA-256。

## 离线检查

```sh
PY=python3  # 使用已激活的 ESP-IDF 6.1 环境
IMAGE=build-lumi/pico_next_lumi.bin
"$PY" tools/maintenance.py inspect "$IMAGE"
"$PY" -B tests/maintenance.py
```

`inspect` 校验芯片标识、应用描述、项目名、长度、校验和及镜像内 SHA-256。禁止使用合并镜像。测试依赖本地 Lumi 构建产物和分区表，所有设备操作均由模拟接口接管。

## 识别和备份

下列操作需要实机。将示例端口替换为已确认的 USB 串口，工具不会扫描端口。`probe` 和 `backup` 会让设备进入下载模式并在成功后复位，均不写 Flash。

```sh
PORT=/dev/cu.usbmodemEXAMPLE
"$PY" tools/maintenance.py probe --port "$PORT"
"$PY" tools/maintenance.py backup --port "$PORT" --backup ./baseline
```

每次备份请指定一个尚不存在的目录，父目录须已存在。保管整分区文件 `ota_0.bin` 和记录芯片、MAC、分区表摘要、地址、大小、UTC 时间及整分区 SHA-256 的 `backup.json`。另存终端打印的 MAC 和备份摘要，用于回退校验。备份会保留整分区原始字节，损坏镜像的备份不一定能回退。

## 明确执行写入

以下两条写入命令按需选用。先将占位文本替换为核对过的值。每次写入必须显式指定 `--write`、设备 MAC、输入摘要和新的写前备份目录。

```sh
MAC='替换为目标设备的基础 MAC'
APP_SHA='替换为可信更新文件的 64 位十六进制 SHA-256'
"$PY" tools/maintenance.py update "$IMAGE" --port "$PORT" --mac "$MAC" \
  --sha256 "$APP_SHA" --backup ./before-update --write
```

回退时选用同一设备的完整备份目录，摘要使用该次备份记录的整分区值，包含应用末尾的剩余空间。

```sh
BACKUP_SHA='替换为 baseline 的整分区 SHA-256'
"$PY" tools/maintenance.py rollback ./baseline --port "$PORT" --mac "$MAC" \
  --sha256 "$BACKUP_SHA" --backup ./before-rollback --write
```

写前先备份当前整分区并落盘回读。写后从设备读出写入范围逐字节比对，成功再请求复位。非零退出时先查看报错。若已经开始写入且校验失败，工具不会主动请求启动应用。保持供电，保留原备份，排除连接问题后从可用备份回退。回读成功只能说明 Flash 内容吻合，还需核实应用正常启动。
