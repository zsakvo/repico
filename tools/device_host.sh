#!/bin/sh
# Run from pico-next. Builds a portable native binary linked to the product sources.
set -eu
mkdir -p build/device
if command -v pkg-config >/dev/null && pkg-config --exists freetype2; then
    ft="$(pkg-config --cflags --libs freetype2)"
else
    ft="$(/opt/homebrew/opt/freetype/bin/freetype-config --cflags --libs)"
fi
if [ "$(uname)" != Darwin ]; then ft="$ft -lcrypto"; fi
src="${1:-tests/device.c}"
out="${2:-build/device/test}"
js=""
if [ -e runtime/runtime.c ]; then
    json=lumi/managed_components/espressif__cjson/cJSON
    if [ ! -f "$json/cJSON.c" ]; then json=managed_components/espressif__cjson/cJSON; fi
    js="runtime/*.c runtime/vendor/*.c main/app_publish.c main/app_account.c ${TEST_HTTPS_SOURCE:-main/app_https.c} -Imain -I$json $json/cJSON.c"
fi
cc -include stddef.h -std=gnu11 -g -O1 -Iplatform -Iui -Ireader -Ifactory/components/read_pico_search/include -Ispec -Iruntime -Iruntime/vendor -I. \
    ${CFLAGS:-} "$src" platform/*.c reader/*.c ui/*.c factory/components/read_pico_search/read_pico_search.c $js $ft -lm -o "$out"
