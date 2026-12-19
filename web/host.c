#include "device.h"
#include "manifest.h"
#include "app_publish.h"
#include "crypto.h"
#include <emscripten.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

EM_JS(int, web_sha256, (const void *data, size_t length, uint8_t *out), {
    HEAPU8.set(Module['digest'](HEAPU8.subarray(data,data+length)),out);
    return 1;
});
EM_JS(int, web_random, (uint8_t *out, size_t length), {
    crypto.getRandomValues(HEAPU8.subarray(out,out+length));
    return 1;
});
EM_JS(int, web_derive, (const uint8_t *digits, const uint8_t *salt, uint8_t *out), {
    HEAPU8.set(Module['derive'](HEAPU8.subarray(digits,digits+4), HEAPU8.subarray(salt,salt+16)),out);
    return 1;
});

static bool store_grant(GrantOp op,const char *key,AppGrant *record)
{
    char path[40];
    snprintf(path,sizeof path,"/grants/%s",key);
    if (op==GRANT_DELETE) return remove(path)==0;
    FILE *f=fopen(path,op==GRANT_READ ? "rb" : "wb");
    if (!f) return false;
    bool ok=op==GRANT_READ ? fread(record,sizeof(*record),1,f)==1 && fgetc(f)==EOF
                           : fwrite(record,sizeof(*record),1,f)==1;
    return fclose(f)==0 && ok;
}

static Device *dev;
static int revision;
static bool present(void *ctx, const uint8_t *frame, UiDirty dirty, bool full)
{
    revision++;
    return true;
}
static bool mounted(void *ctx) { return dev && dev->library; }

EMSCRIPTEN_KEEPALIVE int web_scan(void)
{
    if (!dev) {
        dev = device_create(present,NULL);
        if (!dev || !sources_init(&dev->sources,"/card","/flash")) return -1;
        dev->grant_store=store_grant;
        lock_init(&dev->lock,true,NULL,0,NULL);
        app_publish_owner(dev,mounted,NULL);
    } else device_detach(dev);
    device_attach(dev,catalog_scan(&dev->sources));
    dev->model.battery=86;
    return dev->library ? dev->model.app_count : -1;
}

EMSCRIPTEN_KEEPALIVE int web_step(double ms, int kind, int x, int y)
{
    device_tick(dev,(int64_t)ms,time(NULL));
    if (kind>=INPUT_UP && kind<=INPUT_CANCEL) device_input(dev,(Input){kind,x,y});
    app_publish_refresh();
    if (dev->scan_requested) web_scan();
    if (device_draw(dev)==DISPLAY_ERROR) return -1;
    return revision;
}
EMSCRIPTEN_KEEPALIVE const uint8_t *web_frame(void) { return dev->display->previous; }
EMSCRIPTEN_KEEPALIVE int web_route(void)
{
    return dev->sleeping ? -3 : dev->prompt ? -2 : dev->script ? -1 : (int)dev->ui.route;
}
EMSCRIPTEN_KEEPALIVE int web_validate(const char *path)
{
    Manifest m;
    return manifest_prepare(path,&m);
}
EMSCRIPTEN_KEEPALIVE const char *web_path(int index)
{
    return index>=0 && index<dev->model.app_count ? dev->model.apps[index].path : NULL;
}
EMSCRIPTEN_KEEPALIVE int web_launch(const char *path)
{
    if (dev->sleeping || dev->lock.locked) return RD_RANGE;
    device_event(dev,(SharedEvent){.type=EV_HOME});
    for (int i=0;i<dev->model.app_count;++i) {
        if (!strcmp(web_path(i),path))
            return device_action(dev,(SharedAction){.type=ACT_APP,.index=i});
    }
    return RD_RANGE;
}
EMSCRIPTEN_KEEPALIVE int web_book(const char *path)
{
    if (dev->sleeping || dev->lock.locked) return RD_RANGE;
    device_event(dev,(SharedEvent){.type=EV_HOME});
    int index=catalog_find(dev->library,path);
    return index<0 ? RD_RANGE : device_action(dev,(SharedAction){.type=ACT_OPEN_BOOK,.index=index});
}
EMSCRIPTEN_KEEPALIVE void web_home(void)
{
    device_event(dev,(SharedEvent){.type=EV_HOME});
}
EMSCRIPTEN_KEEPALIVE void web_shutdown(void)
{
    app_publish_owner(NULL,NULL,NULL);
    device_destroy(dev);
    dev=NULL;
}
