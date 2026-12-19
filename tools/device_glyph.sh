#!/bin/sh
set -eu
mkdir -p build/device
if command -v pkg-config >/dev/null && pkg-config --exists freetype2; then
    ft="$(pkg-config --cflags --libs freetype2)"
else
    ft="$(/opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs)"
fi
cc -std=gnu11 -O2 -Iplatform -Iui -Ireader -Ispec -I. ${CFLAGS:-} tests/device_glyph.c \
    platform/raster.c platform/image.c reader/*.c $ft -lm -o build/device/glyph
build/device/glyph "${1:-build/device/glyph.pgm}"
