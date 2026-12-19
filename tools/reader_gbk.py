"""Generate a compact, row-major two-byte GBK to Unicode BMP table."""
from pathlib import Path

rows = []
for high in range(0x81, 0xff):
    row = []
    for low in range(0x40, 0xff):
        if low != 0x7f:
            value = bytes([high, low]).decode('gbk', 'replace')[0]
            row.append(f'0x{ord(value):04x},')
    rows.append(''.join(row))
path = Path(__file__).resolve().parents[1] / 'reader' / 'gbk.inc'
path.write_text('// Generated with tools/reader_gbk.py\n' + '\n'.join(rows) + '\n')
