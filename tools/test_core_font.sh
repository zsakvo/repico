#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if command -v pkg-config >/dev/null && pkg-config --exists freetype2; then
    ft="$(pkg-config --cflags --libs freetype2)"
else
    ft="$(/opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs)"
fi
"${PYTHON:-python3}" tools/device_font.py --reference "$tmp/reference.ttf" --output "$tmp/packed.ttf"
cmp main/pico_core.ttf "$tmp/packed.ttf"
cc -std=c11 -O2 -Wall -Wextra -Werror tests/font_equivalence.c $ft -o "$tmp/compare"
"$tmp/compare" "$tmp/reference.ttf" main/pico_core.ttf
