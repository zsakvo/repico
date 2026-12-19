# uv run --with lunar-python==1.5.0 python tools/device_lunar.py
"""Build month-length bits and leap positions from lunar-python MIT ephemeris."""
from pathlib import Path
from lunar_python import LunarYear
out = Path(__file__).resolve().parents[1] / "platform/months.inc"
with out.open("w") as f:
    f.write("// Generated from lunar-python 1.5.0, lunar years 1900..2100.\n")
    jd = 2415051
    for year in range(1900, 2101):
        months = [m for m in LunarYear.fromYear(year).getMonths() if m.getYear() == year]
        mask = 0
        leap = 0
        for i, month in enumerate(months):
            assert jd == month.getFirstJulianDay()
            length = month.getDayCount()
            jd += length
            assert length in (29, 30)
            mask |= (length - 29) << i
            if month.getMonth() < 0:
                leap = i
        assert len(months) == 12 + bool(leap)
        f.write(f"0x{mask | (leap << 13):05x},")
        if year % 10 == 9:
            f.write("\n")
