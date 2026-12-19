#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
cjson=lumi/managed_components/espressif__cjson/cJSON
crypto=
source=${2:-runtime/tests/cli.c}
host=runtime/runtime.c
if [ "${source##*/}" = bridge32.c ]; then host=; fi
if [ "$(uname)" != Darwin ]; then crypto=-lcrypto; fi
${CC:-cc} -std=gnu11 -Wno-deprecated-declarations -include stddef.h -O2 ${CFLAGS:-} -Ireader -Iui -Ispec -Iruntime -Iruntime/vendor -I"$cjson" \
    "$source" runtime/tests/fake_services.c $host runtime/shapes.c \
    runtime/manifest.c runtime/vendor/*.c "$cjson/cJSON.c" $crypto -lm -o "${1:-runtime/tests/script-cli}"
