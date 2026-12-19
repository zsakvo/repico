"""Lumi application-only USB maintenance. Offline image inspection is the default safe check."""
import argparse
from datetime import datetime, timezone
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import sys

TABLE_OFFSET, TABLE_BYTES = 0x8000, 0xC00
APP_OFFSET, APP_BYTES = 0x1A0000, 0x760000
# Exact ESP-IDF table generated from lumi/partitions.csv, including its check record.
TABLE_SHA = "579100847bbf0d6294e51a778e1f0ea8607f3a9e17c20a167a40238a04a6986d"
CHIP = "ESP32-S3"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(data):
    return sha256(data).hexdigest()


def image_check(data, update=True):
    from esptool.bin_image import LoadFirmwareImage
    require(112 <= len(data) <= APP_BYTES, "应用镜像长度不符合 ota_0 容量")
    require(data[0] == 0xE9 and data[12:14] == b"\x09\x00" and data[23] == 1,
            "需要带 SHA-256 校验的 ESP32-S3 应用镜像")
    require(data[32:36] == b"\x32\x54\xcd\xab", "缺少 ESP-IDF 应用描述，拒绝引导程序或合并镜像")
    project = data[80:112].split(b"\0", 1)[0].decode("utf-8")
    require(project and (not update or project == "pico_next_lumi"), "应用项目不匹配")
    image = LoadFirmwareImage("esp32s3", data)
    require(image.chip_id == 9 and image.checksum == image.calculate_checksum() and
            image.stored_digest == image.calc_digest, "应用镜像校验失败")
    require(not update or image.data_length + 32 == len(data), "更新文件含额外数据")
    return project


def read_local(path, limit):
    require(path.is_file() and not path.is_symlink(), f"需要普通文件 {path}")
    with path.open("rb") as f:
        data = f.read(limit + 1)
    require(0 < len(data) <= limit, f"文件大小错误 {path}")
    return data


def save(path, data):
    with path.open("xb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    require(read_local(path, len(data)) == data, f"备份回读失败 {path}")


def snapshot(folder, mac, data):
    folder.mkdir(mode=0o700, exist_ok=False)
    meta = {"chip": CHIP, "mac": mac, "partition_sha256": TABLE_SHA,
            "offset": APP_OFFSET, "size": APP_BYTES, "sha256": digest(data),
            "utc": datetime.now(timezone.utc).isoformat()}
    save(folder / "ota_0.bin", data)
    save(folder / "backup.json", (json.dumps(meta, indent=2) + "\n").encode())
    if os.name == "posix":
        for path in (folder,folder.parent):
            fd = os.open(path,os.O_RDONLY)
            try:
                os.fsync(fd)
            finally:
                os.close(fd)
    print(f"已备份 {folder}  MAC {mac}  SHA-256 {meta['sha256']}", flush=True)


def candidate(args):
    if args.action == "rollback":
        folder = args.input
        meta = json.loads(read_local(folder / "backup.json", 4096))
        data = read_local(folder / "ota_0.bin", APP_BYTES)
        require(len(data) == APP_BYTES and meta["size"] == APP_BYTES and
                meta["chip"] == CHIP and meta["mac"] == args.mac and
                meta["partition_sha256"] == TABLE_SHA and meta["offset"] == APP_OFFSET
                and meta["sha256"] == digest(data), "备份损坏或不属于这台设备")
    else:
        data = read_local(args.input, APP_BYTES)
    require(digest(data) == args.sha256, "输入文件的 SHA-256 与指定值不符")
    image_check(data, args.action == "update")
    return data


def read_exact(api, esp, offset, size):
    data = api.read_flash(esp, offset, size)
    require(isinstance(data, bytes) and len(data) == size, "设备回读不完整")
    return data


def run(args, api=None):
    if args.action == "inspect":
        data = read_local(args.input, APP_BYTES)
        print(f"{image_check(data)}  {len(data)} 字节  SHA-256 {digest(data)}")
        return
    require(re.fullmatch(r"(?:/dev/(?:cu\.|tty)[A-Za-z0-9._-]+|COM[1-9][0-9]*)",args.port),
            "必须明确指定本地 USB 串口，禁止自动扫描或远程串口")
    writing = args.action in ("update","rollback")
    if writing:
        require(args.write, "写入需显式提供 --write")
        require(re.fullmatch(r"(?:[0-9a-f]{2}:){5}[0-9a-f]{2}",args.mac), "无效的设备 MAC")
        require(re.fullmatch(r"[0-9a-f]{64}",args.sha256), "无效的 SHA-256")
        data = candidate(args)
    if args.action != "probe":
        require(args.backup.parent.is_dir() and not args.backup.exists(),
                "备份目录的父目录必须存在，备份目录本身必须是新目录")
    if api is None:
        from esptool import cmds as api

    with api.detect_chip(port=args.port) as rom:
        require(rom.CHIP_NAME == CHIP, "芯片不匹配")
        require(not rom.secure_download_mode and not rom.get_secure_boot_enabled() and
                not rom.get_flash_encryption_enabled(), "设备已启用当前流程不支持的安全保护")
        raw = bytes(rom.read_mac())
        require(len(raw) == 6 and raw not in (b"\0"*6, b"\xff"*6), "未读到有效的基础 MAC")
        mac = raw.hex(":")
        require(not writing or mac == args.mac, "设备 MAC 不匹配")
        esp = api.run_stub(rom)
        api.attach_flash(esp)
        require(api.detect_flash_size(esp) == "16MB", "Flash 容量不匹配")
        table = read_exact(api,esp,TABLE_OFFSET,TABLE_BYTES)
        require(digest(table) == TABLE_SHA, "设备分区表与 Lumi 布局不一致")
        print(f"{CHIP}  MAC {mac}  Lumi 分区表已核对",flush=True)
        if args.action != "probe":
            previous = read_exact(api,esp,APP_OFFSET,APP_BYTES)
            snapshot(args.backup,mac,previous)
        if writing:
            # One port session, one fixed target. No erase-all or override flags.
            print(f"写入 ota_0  {len(data)} 字节",flush=True)
            api.write_flash(esp,[(APP_OFFSET,data)])
            verify = read_exact(api,esp,APP_OFFSET,len(data))
            require(verify == data, "写后校验失败，保留下载模式。请使用已备份的应用回退")
            print(f"写后回读通过  SHA-256 {digest(verify)}",flush=True)
        api.reset_chip(esp,"hard-reset")


def parse(argv=None):
    parser = argparse.ArgumentParser(description="Lumi 单应用分区维护",allow_abbrev=False)
    actions = parser.add_subparsers(dest="action",required=True)
    for name in ("inspect","probe","backup","update","rollback"):
        sub = actions.add_parser(name,allow_abbrev=False)
        if name not in ("probe","backup"):
            sub.add_argument("input",type=Path,help="应用 .bin 或回退备份目录")
        if name != "inspect":
            sub.add_argument("--port",required=True)
        if name not in ("inspect","probe"):
            sub.add_argument("--backup",type=Path,required=True,help="新建备份目录")
        if name in ("update","rollback"):
            sub.add_argument("--mac",type=str.lower,required=True)
            sub.add_argument("--sha256",type=str.lower,required=True)
            sub.add_argument("--write",action="store_true",required=True)
    return parser.parse_args(argv)


def main():
    try:
        run(parse())
    except Exception as error:
        print(f"维护已停止，{error}",file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
