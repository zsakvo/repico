#!/bin/sh
# Usage from pico-next: sh tools/ui_preview.sh [output directory]
set -eu
out="${1:-build/ui-preview}"
mkdir -p "$out"
if command -v pkg-config >/dev/null && pkg-config --exists freetype2; then
    ft="$(pkg-config --cflags --libs freetype2)"
else
    ft="$(/opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs)"
fi
if [ "$(uname)" != Darwin ]; then ft="$ft -lcrypto"; fi
cc -std=c11 -O2 -Iplatform -Iui -Ireader -Ispec -I. \
    -Ifactory/components/read_pico_search/include factory/components/read_pico_search/read_pico_search.c \
    ui/*.c reader/*.c tests/ui_preview.c platform/raster.c platform/image.c platform/lock.c \
    $ft -lm -lz -o "$out/render"
"$out/render" "$out"
