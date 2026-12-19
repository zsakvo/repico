// Files stay in memory until all entries pass the reader's ZIP checks.
// No JS is evaluated while inspecting a package.
#include "zip.h"
#include "vendor/mquickjs.h"
#include <emscripten.h>

extern const JSSTDLibraryDef js_stdlib;
static unsigned char member[192*1024+1];

EM_JS(void, receive_file, (const char *path, const uint8_t *data, size_t count), {
    Module['receive'](UTF8ToString(path),HEAPU8.slice(data,data+count));
});

static int collect(void *ctx, const uint8_t *bytes, size_t count)
{
    size_t *pos=ctx;
    if (count>sizeof(member)-1-*pos) return RD_LIMIT;
    memcpy(member+*pos,bytes,count);
    *pos+=count;
    return RD_OK;
}

static bool valid_script(size_t length)
{
    const size_t capacity=2560*1024;
    void *heap=malloc(capacity);
    if (!heap) return false;
    JSContext *ctx=JS_NewContext(heap,capacity,&js_stdlib);
    member[length]=0;
    bool ok=ctx && !JS_IsException(JS_Parse(ctx,(char *)member,length,"main.js",JS_EVAL_STRIP_COL));
    if (ctx) JS_FreeContext(ctx);
    free(heap);
    return ok;
}

EMSCRIPTEN_KEEPALIVE int web_unpack(int length)
{
    if (length<=0 || length>2*1024*1024) return RD_LIMIT;
    FILE *fp=fopen("/tmp/install.zip","rb");
    if (!fp) return RD_IO;
    Zip z={0};
    int err=zip_open(&z,fp,length);
    if (!err && z.count>128) err=RD_LIMIT;
    for (unsigned i=0; !err && i<z.count; ++i) {
        const ZipEntry *e=z.entries+i;
        const char *name=z.paths.pool+e->name;
        const char *base=strrchr(name,'/');
        if (base && !base[1] && !e->size) continue;
        bool script=base && !strcmp(base,"/main.js");
        if (!base || (!script && strcmp(base,"/manifest.json")) || !e->size ||
            e->size>(script ? 192*1024 : 8192) || z.expanded+e->size>1024*1024) {
            err=RD_FORMAT;
            break;
        }
        size_t size=0;
        err=zip_read(&z,i,collect,&size);
        if (!err && memchr(member,0,size)) err=RD_FORMAT;
        if (!err && script && !valid_script(size)) err=1; // Invalid script syntax
        if (!err) receive_file(name,member,size);
    }
    zip_free(&z);
    fclose(fp);
    return err;
}
