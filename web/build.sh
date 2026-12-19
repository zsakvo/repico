#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
out=build/web
mkdir -p "$out"
node web/prepare.mjs
json=build/web-tools/cjson
emcc -O2 -std=gnu11 -include stddef.h -Iplatform -Iui -Ireader -Ispec -Imain -Iruntime -Iruntime/vendor -I. \
    -Ifactory/components/read_pico_search/include -I"$json" -sUSE_FREETYPE=1 \
    web/host.c web/package.c platform/*.c reader/*.c ui/*.c runtime/*.c runtime/vendor/*.c \
    factory/components/read_pico_search/read_pico_search.c "$json/cJSON.c" \
    main/app_publish.c main/app_account.c main/app_https.c \
    --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=worker -sALLOW_MEMORY_GROWTH=1 \
    -sINITIAL_MEMORY=48MB -sMAXIMUM_MEMORY=256MB -sSTACK_SIZE=4MB -sEMULATE_FUNCTION_POINTER_CASTS=1 \
    -sEXPORTED_RUNTIME_METHODS=FS,IDBFS,HEAPU8,ccall,UTF8ToString -lidbfs.js \
    --embed-file main/pico_core.ttf --embed-file spec/assets/google-sans-flex-clock.ttf \
    --embed-file spec/assets/public/icons.bin --embed-file spec/assets/icon-names.txt \
    -o "$out/repico.mjs"
sh web/assets.sh
node web/distribute.mjs
