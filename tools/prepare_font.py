"""Fetch the optional full font for extended tests and subset generation."""
import hashlib
from pathlib import Path
from tempfile import NamedTemporaryFile
from urllib.request import urlopen

DEST = Path(__file__).resolve().parents[1] / "spec/assets/ChillDuanSansVF.ttf"
URL = ("https://raw.githubusercontent.com/MindReset/read_pico_firmware/"
       "6a247cc94420b85c650b32a6b2c063a360070eee/sdcard/fonts/ChillDuanSansVF.ttf")
SHA256 = "966286fc44907d4123528e1efb98c08e51fff013cd083140fdad1bf6b593555c"
SIZE = 16320196


def verify(data):
    if len(data) != SIZE or hashlib.sha256(data).hexdigest() != SHA256:
        raise SystemExit("Unexpected font size or SHA-256; no file replaced")


def main():
    if DEST.exists():
        verify(DEST.read_bytes())
    else:
        with urlopen(URL, timeout=60) as response:
            data = response.read(SIZE + 1)
        verify(data)
        with NamedTemporaryFile(dir=DEST.parent, delete=False) as f:
            f.write(data)
        Path(f.name).replace(DEST)
    print(f"{DEST.name} verified")


if __name__ == "__main__":
    main()
