"""Check the public file set and local Markdown links without opening ignored files."""
from pathlib import Path
import os
import posixpath
import re
import subprocess
from urllib.parse import unquote, urlsplit

ROOT = Path(__file__).resolve().parents[1]
LOCAL = {
    "main/apps.bin", "spec/assets/icons.bin", "spec/assets/glyphs.json",
    "spec/assets/ChillDuanSansVF.ttf", "sdkconfig", "sdkconfig.old",
}
UNWANTED = re.compile(
    r"^(?:build(?:-[^/]+)?/|spec/frames/|backups/|dist/)|"
    r"(?:^|/)(?:managed_components|node_modules|__pycache__|\.venv|\.env(?:\..*)?|\.DS_Store|sdkconfig(?:\.old)?)(?:/|$)|"
    r"\.(?:log|key|pem|p12|pyc|pgm|elf|map|zip|epub|tmp|core)$", re.I
)
PRIVATE = re.compile(
    rb"/(?:Users|home)/[^/\s]+/|[A-Za-z]:[\\/]Users[\\/]|"
    rb"-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----|"
    rb"gh[pousr]_[a-zA-Z0-9]{36,}|AKIA[A-Z0-9]{16}"
)


def main():
    os.chdir(ROOT)
    listing = subprocess.check_output(["git", "ls-files", "-z"])
    tracked = {os.fsdecode(p) for p in listing.split(b"\0") if p}
    targets = tracked | {str(parent) for p in tracked for parent in Path(p).parents}
    errors = []
    for name in sorted(tracked):
        path = Path(name)
        if (name in LOCAL or UNWANTED.search(name) or path.is_symlink() or not path.is_file()
                or (name.endswith(".bin") and name != "spec/assets/public/icons.bin")):
            errors.append(f"{name} is missing, local-only or not a regular file")
            continue
        content = path.read_bytes()
        if PRIVATE.search(content):
            errors.append(f"{name} may contain private data or a local path")
        if not name.endswith(".md") or name.startswith(("factory/", "runtime/vendor/", "reader/vendor/")):
            continue
        for link in re.findall(r'\[[^\]]*\]\(([^)\s]+)\)', content.decode()):
            url = urlsplit(link)
            if url.scheme or url.netloc or not url.path:
                continue
            target = posixpath.normpath(posixpath.join(posixpath.dirname(name), unquote(url.path)))
            if target not in targets:
                errors.append(f"{name} links to an untracked path: {target}")
    names = Path("spec/assets/icon-names.txt").read_text().splitlines()
    if len(names) != len(set(names)) or not all(names) or not names:
        errors.append("Icon names must be unique and nonempty")
    if Path("spec/assets/public/icons.bin").stat().st_size != len(names) * 48 * 48 // 2:
        errors.append("Unexpected public icon pack size")
    if errors:
        raise SystemExit("\n".join(errors))
    print(f"Checked {len(tracked)} tracked files, local documentation links and {len(names)} icons.")


if __name__ == "__main__":
    main()
