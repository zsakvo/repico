#!/bin/sh
# Host only. No serial ports, hardware writes or external accounts.
set -eu
cd "$(dirname "$0")/.."
export UBSAN_OPTIONS=halt_on_error=1 PYTHONDONTWRITEBYTECODE=1
python_cmd="${PYTHON:-python3}"
case "${1:-}" in
    "") ;;
    --full)
        if [ ! -f lumi/managed_components/espressif__cjson/cJSON/cJSON.c ]; then
            echo "Run make firmware in ESP-IDF 6.1 before the extended tests." >&2
            exit 1
        fi
        "$python_cmd" tools/prepare_font.py
        ;;
    *) echo "Usage: tools/check.sh [--full]" >&2; exit 2 ;;
esac
run_test() {
    printf '\n== %s ==\n' "$1"
    "$python_cmd" "$@"
}
run_test tools/bundle_apps.py --check
run_test runtime/precompile.py --check
node --test sdk-apps/tests/*.test.js
for test in reader_layout reader_links reader_css reader_epub reader_epub_lazy; do
    run_test "tests/$test.py"
done
if [ "${1:-}" = --full ]; then
    run_test runtime/tests/run.py
    run_test runtime/tests/apps.py build/sdk-card/pico-apps
    for test in sdk_launcher sdk_services sdk_imports sdk_library study device device_touch \
        device_network device_art device_usb device_pages device_panel image cover_cache perf_regress; do
        run_test "tests/$test.py"
    done
    run_test tools/device_preview.py --check
fi
printf '\nHost checks passed.\n'
