/* Host-only compiler, using the exact atom table linked by the firmware.
   Compilation never runs JS or invokes native callbacks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mquickjs.h"
#define js_date_constructor NULL
#define js_date_now NULL
#define js_binding NULL
#include "stdlib.h.inc"

static const char source[] =
#include "bridge.inc"
;

int main(int argc, char **argv)
{
    if (argc != 2 || JSW != 8) return 1;
    size_t size = 1024 * 1024;
    void *heap = calloc(1, size);
    if (!heap) return 1;
    JSContext *ctx = JS_NewContext2(heap, size, &js_stdlib, 1);
    JSValue code = JS_Parse(ctx, source, strlen(source), "bridge.js", JS_EVAL_STRIP_COL | JS_EVAL_RETVAL);
    if (JS_IsException(code)) return 1;
    const uint8_t *data;
    uint32_t len;
    if (!strcmp(argv[1], "32")) {
        JSBytecodeHeader32 hdr = {0};
        if (JS_PrepareBytecode64to32(ctx, &hdr, &data, &len, code)) return 1;
        if (!fwrite(&hdr, sizeof(hdr), 1, stdout)) return 1;
    } else {
        JSBytecodeHeader hdr;
        memset(&hdr, 0, sizeof(hdr));
        JS_PrepareBytecode(ctx, &hdr, &data, &len, code);
        if (JS_RelocateBytecode2(ctx, &hdr, (uint8_t *)data, len, 0, 0)) return 1;
        if (!fwrite(&hdr, sizeof(hdr), 1, stdout)) return 1;
    }
    if (!fwrite(data, len, 1, stdout)) return 1;
    free(heap);
    return 0;
}
