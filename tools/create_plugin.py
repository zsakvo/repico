#!/usr/bin/env python3
"""Create a standalone TypeScript plugin for the Repico SDK."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import zipfile

from bundle_apps import CAPABILITIES, valid_id

archive = getattr(__loader__, "archive", None)
ROOT = zipfile.Path(archive) if archive else Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"
TEMPLATE = TOOLS / "plugin-template"
FILES = ("package.json", "package-lock.json", "tsconfig.json", "README.md",
         "src/main.ts", "src/counter.ts", "repico/build.mjs", "repico/entry.ts",
         "repico/sdk.d.ts", "repico/events.ts")


def export_kit():
    """Single-file CLI. Avoid including local caches or development dependencies."""
    out = ROOT / "build/create-repico.pyz"
    out.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.write(TOOLS / "create_plugin.py", "__main__.py")
        z.write(TOOLS / "bundle_apps.py", "bundle_apps.py")
        for rel in (*FILES, "repico/manifest.schema.json"):
            z.write(TEMPLATE / rel, "tools/plugin-template/" + rel)
        for rel in ("spec/assets/icon-names.txt", "LICENSE", "NOTICE"):
            z.write(ROOT / rel, rel)
    print(out)


def write_json(path, obj):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(obj, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    if not archive:
        parser.add_argument("--export", action="store_true", help="生成单文件脚手架 build/create-repico.pyz")
    parser.add_argument("directory", type=Path, nargs="?", help="新目录或空目录")
    parser.add_argument("--id", help="反向域名，默认 org.example.<目录名>")
    parser.add_argument("--name", help="应用名称，默认使用目录名")
    parser.add_argument("--no-install", action="store_true", help="稍后自行运行 npm ci")
    args = parser.parse_args()
    if not archive and args.export:
        if args.directory:
            parser.error("--export 不需要项目目录")
        return export_kit()
    if not args.directory:
        parser.error("请提供项目目录")
    root = args.directory.absolute()
    slug = re.sub("[^a-z0-9]+", "-", root.name.lower()).strip("-")
    key = args.id or "org.example." + slug
    name = args.name or root.name
    if not valid_id(key):
        parser.error("请用 --id 指定有效的小写反向域名，例如 org.example.counter")
    if not name.strip() or len(name.encode()) > 95 or any(ord(c) < 32 or ord(c) == 127 for c in name):
        parser.error("应用名应为 1 至 95 个 UTF-8 字节，不能含控制字符")
    if root.is_symlink() or (root.exists() and (not root.is_dir() or any(root.iterdir()))):
        parser.error("目标必须是新目录或空目录，不覆盖已有项目")
    npm = shutil.which("npm")
    if not args.no_install and not npm:
        parser.error("需要 Node.js 22+ 和 npm，或使用 --no-install")
    icons = (ROOT / "spec/assets/icon-names.txt").read_text(encoding="utf-8").splitlines()
    schema = json.loads((TEMPLATE / "repico/manifest.schema.json").read_text(encoding="utf-8"))
    schema["properties"]["icon"]["enum"] = icons
    schema["definitions"]["permissions"]["items"]["enum"] = sorted(CAPABILITIES)
    root.mkdir(parents=True, exist_ok=True)
    for rel in FILES:
        (root / rel).parent.mkdir(exist_ok=True)
        (root / rel).write_bytes((TEMPLATE / rel).read_bytes())
    packager = ROOT / "bundle_apps.py" if archive else TOOLS / "bundle_apps.py"
    (root / "repico/bundle_apps.py").write_bytes(packager.read_bytes())
    for notice in ("LICENSE", "NOTICE"):
        (root / "repico" / notice).write_bytes((ROOT / notice).read_bytes())
    (root / ".gitignore").write_text("node_modules/\ndist/\n*.log\n__pycache__/\n.DS_Store\n")
    write_json(root / "manifest.json", {
        "id": key, "name": name, "version": "1.0.0", "sdk": 1, "icon": "apps",
        "permissions": {"required": [], "optional": []}, "origins": [],
    })
    write_json(root / "repico/manifest.schema.json", schema)
    write_json(root / ".vscode/settings.json", {"json.schemas": [
        {"fileMatch": ["/manifest.json"], "url": "./repico/manifest.schema.json"}
    ], "typescript.tsdk": "node_modules/typescript/lib"})
    write_json(root / ".vscode/tasks.json", {"version": "2.0.0", "tasks": [{
        "label": "Repico · 打包插件", "type": "npm", "script": "build",
        "group": {"kind": "build", "isDefault": True}, "problemMatcher": "$tsc"
    }]})
    print(f"已创建 {root}  ({key})", flush=True)
    if not args.no_install:
        result = subprocess.run([npm, "ci", "--ignore-scripts", "--no-audit", "--no-fund"], cwd=root)
        if result.returncode:
            raise SystemExit("依赖安装失败，项目已保留。请进入项目目录后重试 npm ci")
    print("打开项目目录，编辑 src/main.ts。")
    print(("npm ci && " if args.no_install else "") + "npm run build")


if __name__ == "__main__":
    main()
