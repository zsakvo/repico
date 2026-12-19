#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L
#endif
#include "runtime.h"
#include "shapes.h"
#include "services.h"
#include <unistd.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include "vendor/cutils.h"
#include "vendor/mquickjs.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#endif

enum {
    SOURCE_LIMIT = 192*1024, STORE_LIMIT = 64*1024, APPEND_LIMIT = 768*1024,
    CALLBACK_MS = 400, START_MS = 2000, TASK_BASE_MS = 1500, TASK_MAX_MS = 4000
};

typedef enum { START, RENDER, STOP, BACK, ACTION, TASK, SWIPE } Callback;

struct Script {
    Manifest info;
    JSContext *ctx;
    JSGCRef dispatch;
    void *heap;
    Service *service;
    int64_t deadline;
    int last_task, delay_id;
    int64_t delay_until;
    bool delay_cancelled;
    Callback phase;
    UiDirty region;
    View *visible, *building;
    bool started, expired, fault;
    unsigned generation, drawn, shown, pressed_at;
    int pressed_index;
    bool pressing, drawn_modal, presented_modal;
};

static int64_t monotonic_ms(void)
{
#ifdef ESP_PLATFORM
    return esp_timer_get_time()/1000;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec*1000 + ts.tv_nsec/1000000;
#endif
}

static int64_t date_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec*1000 + tv.tv_usec/1000;
}

static int interrupt(JSContext *ctx, void *opaque)
{
    (void)ctx;
    Script *s = opaque;
    if (monotonic_ms() >= s->deadline) s->expired = true;
    return s->expired;
}

static JSValue js_date_constructor(JSContext *ctx, JSValue *self, int argc, JSValue *args)
{
    (void)self;
    double value = (double)date_ms();
    argc &= ~FRAME_CF_CTOR;
    if (argc && JS_ToNumber(ctx,&value,args[0])) return JS_EXCEPTION;
    return JS_NewDate(ctx,value);
}

static JSValue js_date_now(JSContext *ctx, JSValue *self, int argc, JSValue *args)
{
    (void)self;
    (void)argc;
    (void)args;
    return JS_NewInt64(ctx,date_ms());
}

static bool regular(const char *name)
{
#ifndef ESP_PLATFORM
    struct stat st;
    if (!lstat(name,&st)) return S_ISREG(st.st_mode) && st.st_nlink==1;
    return errno == ENOENT;
#else
    (void)name; // FAT has no symlink support.
    return true;
#endif
}

static int load(const char *path, char **out, size_t max)
{
    *out = NULL;
    if (!regular(path)) return RD_FORMAT;
    FILE *f = fopen(path,"rb");
    if (!f) return errno == ENOENT ? RD_END : RD_IO;
    int err = RD_IO;
    if (fseek(f,0,SEEK_END)) goto done;
    long n = ftell(f);
    if (n < 0 || fseek(f,0,SEEK_SET)) goto done;
    if ((size_t)n > max) {
        err = RD_LIMIT;
        goto done;
    }
    char *buf = malloc((size_t)n+1);
    if (!buf) {
        err = RD_MEMORY;
        goto done;
    }
    if (fread(buf,1,n,f)!=(size_t)n || memchr(buf,0,n)) {
        free(buf);
        goto done;
    }
    buf[n] = 0;
    *out = buf;
    err = RD_OK;
done:
    fclose(f);
    return err;
}

static void storage_paths(const Script *s, char current[RD_PATH], char backup[RD_PATH])
{
    size_t n = strlen(s->info.storage);
    memcpy(current,s->info.storage,n);
    memcpy(backup,s->info.storage,n);
    strcpy(current+n,"/.store.json");
    strcpy(backup+n,"/.store.bak");
}

static JSValue read_storage(JSContext *ctx, Script *s)
{
    char current[RD_PATH], backup[RD_PATH], *data;
    storage_paths(s,current,backup);
    int err = load(current,&data,STORE_LIMIT);
    if (err == RD_END) err = load(backup,&data,STORE_LIMIT);
    if (err == RD_END) return JS_NewString(ctx,"{}");
    if (err) return JS_NewString(ctx,err==RD_LIMIT ? "LIMIT" : "IO");
    JSValue val = JS_NewString(ctx,*data=='{' ? data : "IO");
    free(data);
    return val;
}

static bool save_storage(const Script *s, const char *data, size_t n)
{
    if (n<2 || n>STORE_LIMIT || *data!='{' || data[n-1]!='}' || memchr(data,0,n)) return false;
    char current[RD_PATH], backup[RD_PATH], temp[RD_PATH];
    storage_paths(s,current,backup);
    strcpy(temp,s->info.storage);
    strcat(temp,"/.store.new");
    if (!regular(current) || !regular(backup) || !regular(temp)) return false;
    FILE *f = fopen(temp,"wb");
    if (!f) return false;
    bool ok = fwrite(data,1,n,f)==n && !fflush(f) && !fsync(fileno(f));
    if (fclose(f) || !ok) return false;
    struct stat st;
    if (!stat(current,&st)) {
        if (remove(backup) && errno!=ENOENT) return false;
        if (rename(current,backup)) return false;
    } else if (errno!=ENOENT) return false;
    // An interrupted first rename leaves .store.bak as the readable copy.
    if (!rename(temp,current)) return true;
    rename(backup,current);
    return false;
}

static void extend(Script *s, UiDirty r)
{
    if (!r.w || !r.h) return;
    UiDirty *a = &s->region;
    if (!a->w) *a = r;
    else {
        int right = a->x+a->w, bottom = a->y+a->h;
        if (r.x<a->x) a->x=r.x;
        if (r.y<a->y) a->y=r.y;
        if (r.x+r.w>right) right=r.x+r.w;
        if (r.y+r.h>bottom) bottom=r.y+r.h;
        a->w = right-a->x;
        a->h = bottom-a->y;
    }
}

static JSValue local_date(JSContext *ctx)
{
    int64_t now=date_ms();
    time_t local=(time_t)(now/1000)+8*3600;
    struct tm t;
    if (!gmtime_r(&local,&t)) return JS_ThrowRangeError(ctx,"clock");
    char buf[192];
    snprintf(buf,sizeof(buf),
        "{\"year\":%d,\"month\":%d,\"day\":%d,\"hour\":%d,\"minute\":%d,"
        "\"second\":%d,\"weekday\":%d,\"timestamp\":%lld,\"synced\":%s}",
        t.tm_year+1900,t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,t.tm_sec,
        t.tm_wday,(long long)now,t.tm_year>=120 ? "true" : "false");
    return JS_NewString(ctx,buf);
}

static const char *copy_string(JSContext *ctx, View *view, JSValue value, size_t limit)
{
    size_t len;
    JSCStringBuf buf;
    if (!JS_IsString(ctx,value)) return NULL;
    const char *str=JS_ToCStringLen(ctx,&len,value,&buf);
    if (!str || len>limit || len>=VIEW_BYTES-view->used || memchr(str,0,len)) return NULL;
    char *copy=view->strings+view->used;
    memcpy(copy,str,len+1);
    view->used+=len+1;
    return copy;
}

// The native view owns its strings. No reference into a moving JS heap
// survives a callback, and drawing never executes untrusted code.
static JSValue add_node(JSContext *ctx, View *view, int argc, JSValue *argv)
{
    if (argc!=11 || view->count>=MAX_NODES) return JS_ThrowRangeError(ctx,"node limit");
    int a[5];
    for (int i=0;i<5;i++) {
        if (!JS_IsInt(argv[i])) return JS_ThrowTypeError(ctx,"node");
        a[i]=JS_VALUE_GET_INT(argv[i]);
    }
    UiDirty b={a[1],a[2],a[3],a[4]};
    if (a[0]<TITLE || a[0]>FRONTISPIECE || a[0]==RESERVED || b.x<0 || b.y<0 || b.w<50 || b.h<50 ||
        b.x>UI_WIDTH-b.w || b.y>UI_HEIGHT-b.h)
        return JS_ThrowRangeError(ctx,"page limit");
    // The status and navigation strip belongs to the device. Only the
    // first heading can paint there and it cannot carry a plugin action.
    if ((!view->count && (a[0]!=TITLE || b.x || b.y || b.w!=UI_WIDTH || b.h!=160)) ||
        (view->count && (a[0]==TITLE || b.y<160)) ||
        !JS_IsInt(argv[9]) || !JS_IsInt(argv[10]))
        return JS_ThrowRangeError(ctx,"reserved region");
    Node *n=&view->nodes[view->count++];
    if (a[0]==SHADE) view->overlay=view->count;
    n->flags=JS_VALUE_GET_INT(argv[9]);
    n->value=JS_VALUE_GET_INT(argv[10]);
    if (n->flags<0 || n->flags>15 || n->value<0 || n->value>(a[0]==PALETTE ? 15 : 1000))
        return JS_ThrowRangeError(ctx,"node state");
    n->box=b;
    n->kind=a[0];
    n->label=copy_string(ctx,view,argv[5],n->kind==QR_CODE ? 512 : 1024);
    n->id=copy_string(ctx,view,argv[6],80);
    n->image=copy_string(ctx,view,argv[7],128);
    n->detail=copy_string(ctx,view,argv[8],1024);
    if (!n->label || !n->id || !n->image || !n->detail ||
        (n->kind==TITLE && *n->id) || (n->kind==QR_CODE && !*n->label))
        return JS_ThrowRangeError(ctx,"invalid node data");
    return JS_UNDEFINED;
}

// Each C closure gets an immutable index at creation. A plugin cannot
// supply a native method name, command number, storage path or authority.
enum { DATE, MONOTONIC, READ, WRITE, CANCEL, NODE, CHECK_QR, DELAY };
static const struct { const char *key, *method; } bindings[] = {
    {"date",NULL}, {"monotonic",NULL}, {"read",NULL}, {"write",NULL},
    {"cancel",NULL}, {"node",NULL}, {"checkQr",NULL}, {"delay",NULL},
#define SDK_TASK(key, method, op, permission, count) {#key,method},
#include "sdk_tasks.def"
#undef SDK_TASK
};

static JSValue js_binding(JSContext *ctx, JSValue *self, int argc, JSValue *args, JSValue param)
{
    (void)self;
    Script *s=JS_GetContextOpaque(ctx);
    if (interrupt(ctx,s)) return JS_ThrowInternalError(ctx,"timeout");
    int index=JS_VALUE_GET_INT(param);
    switch (index) {
    case DATE: return local_date(ctx);
    case MONOTONIC: return JS_NewInt64(ctx,monotonic_ms());
    case READ: return read_storage(ctx,s);
    case CHECK_QR: {
        if (argc!=1 || !JS_IsString(ctx,args[0])) return JS_NewString(ctx,"INVALID");
        size_t size;
        JSCStringBuf tmp;
        const char *text=JS_ToCStringLen(ctx,&size,args[0],&tmp);
        if (!text || !size || memchr(text,0,size)) return JS_NewString(ctx,"INVALID");
        return size>512 ? JS_NewString(ctx,"LIMIT") : JS_UNDEFINED;
    }
    case NODE:
        if (s->phase!=RENDER) return JS_ThrowTypeError(ctx,"render required");
        return add_node(ctx,s->building,argc,args);
    }
    if (s->phase==RENDER || (s->phase==STOP && index!=WRITE))
        return JS_NewString(ctx,"DENIED");
    if (index==CANCEL) {
        if (argc!=1 || !JS_IsInt(args[0]) || JS_VALUE_GET_INT(args[0])<1)
            return JS_NewString(ctx,"INVALID");
        int id=JS_VALUE_GET_INT(args[0]);
        if (id!=s->delay_id) return JS_NewBool(service_cancel(s->service,id));
        if (s->delay_cancelled || monotonic_ms()>=s->delay_until) return JS_FALSE;
        s->delay_cancelled=true;
        return JS_TRUE;
    }
    if (index==DELAY) {
        if (argc!=1 || !JS_IsInt(args[0]) || JS_VALUE_GET_INT(args[0])<1)
            return JS_NewString(ctx,"INVALID");
        int ms=JS_VALUE_GET_INT(args[0]);
        if (ms>600000 || s->last_task>=0x3fffffff) return JS_NewString(ctx,"LIMIT");
        if (s->delay_id) return JS_NewString(ctx,"BUSY");
        s->delay_id=++s->last_task;
        s->delay_until=monotonic_ms()+ms;
        s->delay_cancelled=false;
        return JS_NewInt32(ctx,s->delay_id);
    }
    if (argc!=1 || !JS_IsString(ctx,args[0])) return JS_NewString(ctx,"INVALID");
    size_t len;
    JSCStringBuf buf;
    const char *data=JS_ToCStringLen(ctx,&len,args[0],&buf);
    if (!data || memchr(data,0,len)) return JS_NewString(ctx,"INVALID");
    size_t max_len=bindings[index].method && !strcmp(bindings[index].method,"imports.append")
        ? APPEND_LIMIT : STORE_LIMIT;
    if (len>max_len) return JS_NewString(ctx,"LIMIT");
    if (index==WRITE) {
        if (save_storage(s,data,len)) return JS_UNDEFINED;
        return JS_NewString(ctx,errno==ENOSPC ? "NO_SPACE" : "IO");
    }
    if (s->last_task>=0x3fffffff) return JS_NewString(ctx,"LIMIT");
    const char *error=service_submit(s->service,bindings[index].method,data,
                                     s->last_task+1,s->phase==ACTION);
    if (error) return JS_NewString(ctx,error);
    return JS_NewInt32(ctx,++s->last_task);
}

#include "vendor/stdlib.h.inc"

#ifdef SCRIPT_TEXT_BRIDGE
static const char bridge[] =
#include "bridge.inc"
;
enum { BRIDGE_BYTES = 0 };
#else
static const uint8_t bridge[] =
#include "bytecode.inc"
;
enum { BRIDGE_BYTES = sizeof(bridge)-1 };
_Static_assert(BRIDGE_BYTES % JSW == 0 && BRIDGE_BYTES < 64*1024, "bridge size");
#endif

static int result(Script *s, JSValue value, const char *where)
{
    if (!s->expired && !JS_IsException(value)) return RD_OK;
    s->fault=true;
    if (s->expired) {
#ifdef ESP_PLATFORM
        ESP_LOGW("script","timeout in %.20s (phase=%d)",where,(int)s->phase);
#else
        fprintf(stderr,"script %.20s: timeout (phase=%d)\n",where,(int)s->phase);
#endif
        return RD_LIMIT;
    }
    JSValue err=JS_GetException(s->ctx);
    JSCStringBuf buf;
    const char *msg=JS_ToCString(s->ctx,err,&buf);
#ifdef ESP_PLATFORM
    if (msg) ESP_LOGW("script","%.20s: %.180s",where,msg);
#else
    if (msg) fprintf(stderr,"script %.20s: %.180s\n",where,msg);
#endif
    return RD_FORMAT;
}

static int start_bridge(Script *s)
{
    JSContext *ctx=s->ctx;
    s->deadline=monotonic_ms()+START_MS;
#ifdef SCRIPT_TEXT_BRIDGE
    JSValue factory=JS_Eval(ctx,bridge,strlen(bridge),"bridge.js",
                            JS_EVAL_STRIP_COL|JS_EVAL_RETVAL);
#else
    // Only the firmware-owned bytecode reaches this unchecked loader.
    memcpy(s->heap,bridge,BRIDGE_BYTES);
    if (JS_RelocateBytecode(ctx,s->heap,BRIDGE_BYTES)) return RD_FORMAT;
    JSValue factory=JS_LoadBytecode(ctx,s->heap);
    if (!JS_IsException(factory)) factory=JS_Run(ctx,factory);
#endif
    int err=result(s,factory,"bootstrap");
    if (err) return err;
    JSValue *call=JS_AddGCRef(ctx,&s->dispatch);
    *call=factory;
    JSGCRef root;
    JSValue *host=JS_PushGCRef(ctx,&root);
    *host=JS_NewObject(ctx);
    if (JS_IsException(*host)) err=RD_MEMORY;
    for (unsigned i=0;!err && i<sizeof(bindings)/sizeof(*bindings);++i) {
        JSValue fn=JS_NewCFunctionParams(ctx,JS_CFUNCTION_USER,JS_NewInt32(ctx,i));
        if (JS_IsException(fn) || JS_IsException(JS_SetPropertyStr(ctx,*host,bindings[i].key,fn)))
            err=RD_MEMORY;
    }
    if (!err && JS_StackCheck(ctx,3)) err=RD_MEMORY;
    JSValue arg=JS_PopGCRef(ctx,&root);
    if (err) return err;
    JS_PushArg(ctx,arg);
    JS_PushArg(ctx,*call);
    JS_PushArg(ctx,JS_UNDEFINED);
    *call=JS_Call(ctx,1);
    return result(s,*call,"bootstrap");
}

static int invoke(Script *s, Callback phase, const char *payload)
{
    if (s->fault) return RD_FORMAT;
    JSContext *ctx=s->ctx;
    s->phase=phase;
    // Async task completions (large shards, directory JSON, stepped decoding)
    // get a higher ceiling than interactive UI callbacks, while staying under WDT.
    size_t budget=phase==TASK ? TASK_BASE_MS + (payload ? strlen(payload)/16 : 0) : CALLBACK_MS;
    if (budget>TASK_MAX_MS) budget=TASK_MAX_MS;
    s->deadline=monotonic_ms()+(int64_t)budget;
    if (JS_StackCheck(ctx,4)) return RD_MEMORY;
    JSValue arg=JS_UNDEFINED;
    if (phase==START) {
        arg=JS_GetPropertyStr(ctx,JS_GetGlobalObject(ctx),"createApp");
        if (!JS_IsFunction(ctx,arg)) return SCRIPT_UNAVAILABLE;
    } else if (payload) {
        arg=JS_NewString(ctx,payload);
        if (JS_IsException(arg)) return RD_MEMORY;
    }
    JS_PushArg(ctx,arg);
    JS_PushArg(ctx,JS_NewInt32(ctx,phase));
    JS_PushArg(ctx,s->dispatch.val);
    JS_PushArg(ctx,JS_UNDEFINED);
    JSValue value=JS_Call(ctx,2);
    int err=result(s,value,"callback");
    if (!err && phase==BACK && value!=JS_TRUE) return RD_END;
    return err;
}

static bool same_node(const Node *a, const Node *b)
{
    return a->kind==b->kind && a->box.x==b->box.x && a->box.y==b->box.y &&
           a->box.w==b->box.w && a->box.h==b->box.h &&
           a->flags==b->flags && a->value==b->value && !strcmp(a->detail,b->detail) &&
           !strcmp(a->id,b->id) && !strcmp(a->label,b->label) && !strcmp(a->image,b->image);
}

static int render(Script *s)
{
    View *old=s->visible, *next=s->building;
    next->count=next->used=next->overlay=0;
    int err=invoke(s,RENDER,NULL);
    if (err) return err;
    bool remap=old->overlay!=next->overlay;
    for (unsigned i=0;i<old->count || i<next->count;++i) {
        if (i<old->count && i<next->count && same_node(&old->nodes[i],&next->nodes[i])) continue;
        if (!i || (i<old->count && *old->nodes[i].id) || (i<next->count && *next->nodes[i].id))
            remap=true;
        if (i<old->count) extend(s,old->nodes[i].box);
        if (i<next->count) extend(s,next->nodes[i].box);
    }
    if (remap) ++s->generation;
    s->visible=next;
    s->building=old;
    if (service_modal(s->service)) script_invalidate(s);
    return RD_OK;
}

static int launch(Script *s, const char *source)
{
    if (s->info.kb<128 || s->info.kb>2560) return RD_LIMIT;
    size_t bytes=s->info.kb*1024;
    s->heap=malloc(bytes);
    s->visible=calloc(1,sizeof(View));
    s->building=calloc(1,sizeof(View));
    s->service=service_open(&s->info);
    if (!s->heap || !s->visible || !s->building || !s->service) return RD_MEMORY;
    s->ctx=JS_NewContext((uint8_t *)s->heap+BRIDGE_BYTES,bytes-BRIDGE_BYTES,&js_stdlib);
    if (!s->ctx) return RD_MEMORY;
    JS_SetContextOpaque(s->ctx,s);
    JS_SetInterruptHandler(s->ctx,interrupt);
    JS_SetRandomSeed(s->ctx,(uint64_t)date_ms() ^ (uint64_t)monotonic_ms());
    int err=start_bridge(s);
    if (err) return err;
    s->deadline=monotonic_ms()+START_MS;
    JSValue code=JS_Eval(s->ctx,source,strlen(source),"main.js",JS_EVAL_STRIP_COL);
    err=result(s,code,"main.js");
    if (!err) err=invoke(s,START,NULL);
    if (!err) err=render(s);
    if (!err) {
        s->started=true;
        script_invalidate(s);
    }
    return err;
}

int script_open(Script **out, const char *path)
{
    if (!out) return RD_RANGE;
    *out=NULL;
    Script *s=calloc(1,sizeof(*s));
    if (!s) return RD_MEMORY;
    char main_path[RD_PATH], *source=NULL;
    int err=manifest_read(path,&s->info);
    if (!err && snprintf(main_path,sizeof(main_path),"%s/main.js",s->info.dir)>=RD_PATH)
        err=RD_RANGE;
    if (!err) err=load(main_path,&source,SOURCE_LIMIT);
    if (!err) err=manifest_authorize(&s->info,source);
    if (!err && (!*s->info.storage || strlen(s->info.storage)>=RD_PATH-16)) err=RD_RANGE;
    if (!err) err=launch(s,source);
    free(source);
    if (err) {
        script_close(s);
        return err==RD_END ? RD_IO : err;
    }
    *out=s;
    return RD_OK;
}


typedef struct {
    const UiCanvas *target;
    UiDirty box;
} RenderArea;

// Bound all shape and image spans to the dirty rectangle.
static void area_fill(void *ctx, int x, int y, int w, int h, int shade)
{
    const RenderArea *a=ctx;
    int right=x+w, bottom=y+h;
    if (x<a->box.x) x=a->box.x;
    if (y<a->box.y) y=a->box.y;
    if (right>a->box.x+a->box.w) right=a->box.x+a->box.w;
    if (bottom>a->box.y+a->box.h) bottom=a->box.y+a->box.h;
    if (right>x && bottom>y)
        a->target->fill(a->target->ctx,x,y,right-x,bottom-y,shade);
}

static void area_text(void *ctx, int x, int y, int w, int px, int flags, const char *text)
{
    const RenderArea *a=ctx;
    if (x>=a->box.x+a->box.w || y>=a->box.y+a->box.h ||
        x+w<=a->box.x || y+px<=a->box.y) return;
    // Preserve the text origin, advances and alignment. The device clips
    // actual glyph pixels to script_region(), including partial glyphs.
    a->target->text(a->target->ctx,x,y,w,px,flags,text);
}

static int area_icon(void *ctx,int x,int y,int size,const char *name,int shade)
{
    const RenderArea *a=ctx;
    const UiCanvas *c=a->target;
    if (!c->icon || x>=a->box.x+a->box.w || y>=a->box.y+a->box.h ||
        x+size<=a->box.x || y+size<=a->box.y) return 0;
    return c->icon(c->ctx,x,y,size,name,shade);
}

int script_draw(Script *s, const UiCanvas *canvas)
{
    if (!s || !canvas || !canvas->fill || !canvas->text) return RD_RANGE;
    UiDirty box=s->region;
    s->region=(UiDirty){0};
    s->drawn=s->generation;
    s->drawn_modal=service_modal(s->service);
    if (s->drawn_modal)
        return service_draw(s->service,canvas) ? RD_OK : RD_IO;
    if (!box.w) box=(UiDirty){0,0,UI_WIDTH,UI_HEIGHT};
    RenderArea area={canvas,box};
    UiCanvas clipped={.ctx=&area,.fill=area_fill,.text=area_text,.icon=area_icon};
    canvas->fill(canvas->ctx,box.x,box.y,box.w,box.h,15);
    for (unsigned i=0;i<s->visible->count;++i) {
        if (i && i+1<s->visible->overlay) continue;
        const Node *node=&s->visible->nodes[i];
        UiDirty b=node->box;
        if (b.x<box.x+box.w && b.y<box.y+box.h && b.x+b.w>box.x && b.y+b.h>box.y)
            draw_node(node,&clipped,s->service,s->info.icon);
    }
    return RD_OK;
}

void script_shown(Script *s)
{
    if (!s) return;
    s->shown=s->drawn;
    s->presented_modal=s->drawn_modal;
    service_shown(s->service);
}

bool script_capture_safe(const Script *s)
{
    return s && s->started && !s->fault && s->generation==s->shown &&
           !s->visible->overlay && !s->presented_modal && !service_modal(s->service);
}

void script_status_changed(Script *s)
{
    if (!s) return;
    if (service_modal(s->service)) script_invalidate(s);
    else extend(s,(UiDirty){0,0,UI_WIDTH,77});
}

void script_invalidate(Script *s)
{
    if (s) s->region=(UiDirty){0,0,UI_WIDTH,UI_HEIGHT};
}

bool script_dirty(const Script *s) { return s && s->region.w; }
bool script_owns_keys(const Script *s) { return s!=NULL; }

UiDirty script_region(const Script *s, int *mode)
{
    if (mode) *mode=0;
    return s ? s->region : (UiDirty){0};
}

int script_tick(Script *s)
{
    if (!s) return RD_RANGE;
    bool changed=false, was_modal=service_modal(s->service);
    // No background callback or queue survives the Script. Release this
    // slot before delivering the terminal event so it can schedule a poll.
    if (!was_modal && s->delay_id && (s->delay_cancelled || monotonic_ms()>=s->delay_until)) {
        char event[144];
        const char *outcome=s->delay_cancelled ?
            "\"ok\":false,\"error\":{\"code\":\"CANCELLED\",\"retryable\":false}" :
            "\"ok\":true,\"value\":null";
        snprintf(event,sizeof(event),"{\"type\":\"result\",\"taskId\":%d,%s}",s->delay_id,outcome);
        s->delay_id=0;
        int err=invoke(s,TASK,event);
        if (err) return err;
        changed=true;
    }
    for (int i=0;i<4;++i) {
        char *json=service_poll(s->service);
        if (!json) break;
        int err=invoke(s,TASK,json);
        free(json);
        if (err) return err;
        changed=true;
    }
    if (was_modal && !service_modal(s->service)) script_invalidate(s);
    return changed ? render(s) : RD_OK;
}

int script_swipe(Script *s, SharedEvent event, int x, int y)
{
    static const char *const direction[]={"left","right","up","down"};
    (void)x;
    (void)y;
    if (!s || event.type<EV_SWIPE_LEFT || event.type>EV_SWIPE_DOWN) return RD_RANGE;
    s->pressing=false;
    if (!script_capture_safe(s)) return RD_OK;
    int err=invoke(s,SWIPE,direction[event.type-EV_SWIPE_LEFT]);
    return err ? err : render(s);
}

static int hit(const View *v, int x, int y)
{
    if (x>=32 && x<112 && y>=77 && y<157) return 0;
    if (y<160) return -1;
    for (unsigned i=v->overlay ? v->overlay : 1; i<v->count; ++i) {
        const Node *n=&v->nodes[i];
        UiDirty b=n->box;
        if (*n->id && x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h) return (int)i;
    }
    return -1;
}

int script_touch(Script *s, bool cancel, int x, int y)
{
    if (!s) return RD_RANGE;
    s->pressing=true;
    s->pressed_at=s->shown;
    s->pressed_index=-1;
    if (cancel || s->generation!=s->shown) return RD_OK;
    if (service_modal(s->service) && s->presented_modal) s->pressed_index=-2;
    else if (!s->presented_modal && !service_modal(s->service)) s->pressed_index=hit(s->visible,x,y);
    return RD_OK;
}

int script_key(Script *s, int key, bool long_press)
{
    if (!s || key<1 || key>3) return RD_RANGE;
    if (key==2) return RD_END;
    if (long_press) return RD_OK;
    return script_event(s,(SharedEvent){.type=EV_BACK});
}

int script_event(Script *s, SharedEvent event)
{
    if (!s) return RD_RANGE;
    if (event.type==EV_HOME || event.type==EV_RECENT) return RD_END;
    if (event.type==EV_PREV || event.type==EV_NEXT) event.type=EV_BACK;
    if (event.type>=EV_SWIPE_LEFT && event.type<=EV_SWIPE_DOWN)
        return script_swipe(s,event,event.x,event.y);
    if (event.type!=EV_TAP && event.type!=EV_BACK) return RD_OK;
    bool pressed=s->pressing;
    s->pressing=false;
    if (service_modal(s->service)) {
        if (event.type==EV_TAP && pressed && (s->pressed_index!=-2 || s->pressed_at!=s->shown))
            return RD_OK;
        if (service_event(s->service,event)) {
            ++s->generation;
            script_invalidate(s);
        }
        return RD_OK;
    }
    int index=0;
    if (event.type==EV_TAP) {
        if (s->shown!=s->generation || s->presented_modal) return RD_OK;
        index=hit(s->visible,event.x,event.y);
        if (index<0 || (pressed && (s->pressed_at!=s->shown || s->pressed_index!=index)))
            return RD_OK;
    }
    int err=index ? invoke(s,ACTION,s->visible->nodes[index].id) : invoke(s,BACK,NULL);
    return err ? err : render(s);
}

bool script_downloading_book(const Script *s)
{
    return s && service_downloading_book(s->service);
}

bool script_networked(const Script *s) { return s && service_networked(s->service); }
bool script_take_wifi(Script *s) { return s && service_take_wifi(s->service); }

static void release(Script *s, bool abandon)
{
    if (!s) return;
    if (s->ctx) {
        if (s->started && !s->fault && !abandon) invoke(s,STOP,NULL);
        JS_FreeContext(s->ctx);
    }
    if (s->service) service_close(s->service,abandon);
    free(s->visible);
    free(s->building);
    free(s->heap);
    free(s);
}

void script_close(Script *s) { release(s,false); }
void script_abandon(Script *s) { release(s,true); }
