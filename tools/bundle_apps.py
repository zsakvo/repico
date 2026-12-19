"""Package SDK v1 directories. Combine optional library.js with main.js."""
import argparse
import io
import json
import os
from pathlib import Path
import re
import struct
import zipfile
import zlib

ROOT = Path(__file__).resolve().parents[1]
SEED = ROOT / "sdk-apps"
BUILD = ROOT / "build"
FILES = ("manifest.json", "main.js")
CAPABILITIES = {
    "network", "cover.write", "font.install", "library.read", "account",
    "book.import", "font.manage", "reading.read", "dictionary.read", "standby.write",
}


def unique(pairs):
    obj = dict(pairs)
    if len(pairs) != len(obj):
        raise ValueError("duplicate manifest key")
    return obj


def valid_id(key):
    return (isinstance(key, str) and len(key) <= 48 and re.fullmatch(r"[a-z][a-z0-9-]*(?:\.[a-z][a-z0-9-]*)+", key)
            and not key.endswith("-") and "-." not in key)


def package(path):
    key = path.name
    if not valid_id(key):
        raise ValueError("invalid reverse-domain package id")
    if path.is_symlink() or any((path / name).is_symlink() for name in FILES):
        raise ValueError("package links are not allowed")
    meta, code = [(path / name).read_bytes() for name in FILES]
    lib = path / "library.js"
    if lib.is_symlink():
        raise ValueError("library must be a regular file")
    if lib.exists():
        code = lib.read_bytes() + b"\n" + code
    if not 0 < len(meta) <= 8192 or not 0 < len(code) <= 192*1024 or b"\0" in meta+code:
        raise ValueError(f"{key}: invalid size or NUL")
    obj = json.loads(meta.decode(), object_pairs_hook=unique)
    if obj.get("id") != key or type(obj.get("sdk")) is not int or obj["sdk"] != 1:
        raise ValueError(f"{key}: invalid manifest id or SDK")
    required = {"sdk","version","id","name","origins","permissions"}
    if not required <= obj.keys() <= required | {"icon","detail"}:
        raise ValueError(f"{key}: missing or unknown fields")
    if not re.fullmatch(r"(?:0|[1-9][0-9]*)(?:\.(?:0|[1-9][0-9]*)){2}", obj["version"]):
        raise ValueError(f"{key}: use a three-part version")
    for field, size in (("version",32), ("name",96), ("detail",64), ("icon",32)):
        if field not in obj:
            continue
        value = obj[field]
        if not isinstance(value,str) or not 0 < len(value.encode()) < size or any(ord(c)<32 or ord(c)==127 for c in value):
            raise ValueError(f"{key}: invalid {field}")
    if not re.fullmatch("[a-z0-9_]+",obj.get("icon","apps")):
        raise ValueError(f"{key}: invalid icon")
    perms = obj["permissions"]
    if set(perms) != {"required","optional"} or not all(isinstance(v,list) for v in perms.values()):
        raise ValueError(f"{key}: invalid permission list")
    caps = perms["required"]+perms["optional"]
    if not set(caps) <= CAPABILITIES or len(set(caps))!=len(caps):
        raise ValueError(f"{key}: unknown or duplicate permission")
    origins = obj["origins"]
    if (not isinstance(origins,list) or len(origins)>24 or len(set(origins))!=len(origins)
            or bool(origins)!=("network" in caps)):
        raise ValueError(f"{key}: invalid origins")
    for origin in origins:
        match = re.fullmatch(r"https://([a-z0-9.-]+)(?::([1-9][0-9]{0,4}))?",origin)
        if not match or len(origin)>=96 or int(match[2] or 443)>65535:
            raise ValueError(f"{key}: invalid origin")
        parts = match[1].split(".")
        if (len(parts)<2 or not parts[-1][:1].isalpha()
                or any(not part or len(part)>63 or part.startswith("-") or part.endswith("-") for part in parts)):
            raise ValueError(f"{key}: invalid host")
    if not re.search(r"\bfunction\s+createApp\s*\(", code.decode()):
        raise ValueError(f"{key}: missing createApp")
    return key, meta, code


def assemble(folders):
    if not 1 <= len(folders) <= 32:
        raise ValueError("expected 1-32 packages")
    stream = bytearray(b'PK1'+bytes([len(folders)]))
    files = {}
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w") as archive:
        for folder in folders:
            key, meta, code = package(folder)
            stream += struct.pack("<BHI", len(key), len(meta), len(code))+key.encode()+meta+code
            for name, data in zip(FILES, (meta, code)):
                dest = f"pico-apps/{key}/{name}"
                if dest in files:
                    raise ValueError("duplicate id")
                files[dest] = data
                archive.writestr(zipfile.ZipInfo(dest), data, compress_type=zipfile.ZIP_DEFLATED)
    if len(stream) > 768*1024:
        raise ValueError("seed exceeds firmware limit")
    return zlib.compress(stream, 9), output.getvalue(), files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--package", type=Path, help="build just one SD zip, without changing the firmware seed")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if args.out and not args.package:
        parser.error("--out needs --package")
    folders = [args.package] if args.package else [
        (SEED if (SEED / name).is_dir() else ROOT / "sdk-examples") / name for name in json.loads((SEED / "release.json").read_text())]
    seed, archive, files = assemble(folders)
    if args.package:
        outputs = {args.out or BUILD / (args.package.name+".zip"): archive}
    else:
        outputs = {ROOT / "main/apps.bin": seed, BUILD / "pico-sd-apps.zip": archive}
        outputs.update({BUILD / "sdk-card" / name: data for name, data in files.items()})
    for path, data in outputs.items():
        if path.is_file() and path.read_bytes() == data:
            continue
        if args.check and not args.package and path.is_relative_to(BUILD) and not path.exists():
            continue
        if args.check:
            raise SystemExit(f"out of date: {path}")
        path.parent.mkdir(parents=True, exist_ok=True)
        temp = path.with_name(f".{path.name}.{os.getpid()}.tmp")
        temp.write_bytes(data)
        temp.replace(path)
    print(len(folders), "packages,", len(archive), "zip bytes,", "verified" if args.check else "built")


if __name__ == "__main__":
    main()
