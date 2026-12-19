#include "services.h"
#include "fs_util.h"
#include "../ui/view.h"
#include "../ui/pills.h"
#ifdef ESP_PLATFORM
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#endif
#include "imports.h"
#include "extensions.h"
#include "files.h"
#include "../main/app_https.h"
#include "../main/app_publish.h"
#include "../platform/device.h"
#include "../reader/internal.h"
#include "cJSON.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_random.h"
#elif defined(__EMSCRIPTEN__)
#include "../web/crypto.h"
#elif defined(__linux__)
#include <sys/random.h>
#endif

enum { SLOTS=4, ROWS=9, TOKEN=33 };
typedef enum {
    IDLE, PICK, LIST, CONNECT, REQUEST, PREVIEW, COVER, FONT,
    EXTENSION, IMPORT_FILE, DEVICE_INFO, DEVICE_REFRESH, FONTS_LIST, FONT_PREVIEW, FONT_APPLY, FONT_REMOVE,
    ACCOUNT_OPEN, ACCOUNT_CLEAR, IMPORT_BEGIN, IMPORT_APPEND, IMPORT_COMMIT, IMPORT_LIST, IMPORT_DISCARD
} Method;
typedef struct {
    char owner[TOKEN],key[TOKEN], stream[TOKEN], image[TOKEN], name[128];
    Preview preview;
    struct stat stamp;
} Asset;

typedef struct {
    char handle[TOKEN];
    int index;
    struct stat stamp;
} BookRef;

struct Service {
    const char *task_name;
    int64_t task_start;
    Manifest manifest;
    Method method;
    int id, status, width, height, page, book, limit, next, offset;
    bool wifi, confirmed, missing, filter, drawn, shown;
    const char *error;
    char *reserve;
    unsigned generation, revision, serial;
    size_t reported;
    char cursor[TOKEN],fonts[FONT_CAP][TOKEN],filename[151];
    int listed,font,target;
    BookRef picked,books[20];
    struct stat font_stamp;
    struct stat stamp;
    Asset slots[SLOTS], *current;
    enum { TEXT, JSON, STREAM, AUTH, FIELD } response;
    AppAccount account;
    AppLogin login;
    ImportState *imports;
    cJSON *args;
    char handle[TOKEN],field_name[52],operation[32];
    bool authorized;
    int service_code;
};

static bool token(char out[TOKEN])
{
    unsigned char bytes[16];
#ifdef ESP_PLATFORM
    esp_fill_random(bytes,sizeof(bytes));
#elif defined(__EMSCRIPTEN__)
    if (!web_random(bytes,sizeof(bytes))) return false;
#elif defined(__linux__)
    if (getrandom(bytes,sizeof(bytes),0)!=sizeof(bytes)) return false;
#else
    arc4random_buf(bytes,sizeof(bytes));
#endif
    for (size_t i=0;i<sizeof(bytes);++i) snprintf(out+2*i,3,"%02x",bytes[i]);
    return true;
}

static Device *device(const Service *s)
{
    Device *d=app_publish_device();
    return d && d->media_generation==s->generation && d->model.catalog_revision==s->revision ? d : NULL;
}

static bool regular(const char *path,struct stat *st)
{
    return fs_is_reg_single(path,st) && st->st_size>0;
}

static bool unchanged(const char *path,const struct stat *stamp)
{
    struct stat st;
    return regular(path,&st) && st.st_size==stamp->st_size && st.st_mtime==stamp->st_mtime &&
           st.st_ino==stamp->st_ino;
}

static void clear_asset(Asset *a,bool abandon)
{
    char path[RD_PATH];
    if (!abandon && *a->key && app_stage(path,a->key) &&
        (!*a->stream || unchanged(path,&a->stamp))) unlink(path);
    free(a->preview.pixels);
    *a=(Asset){0};
}

Service *service_open(const Manifest *manifest)
{
    Service *s=calloc(1,sizeof(*s));
    if (!s) return NULL;
    s->manifest=*manifest;
    Device *d=app_publish_device();
    if (d) {
        s->generation=d->media_generation;
        s->revision=d->model.catalog_revision;
    }
    return s;
}

void service_close(Service *s,bool abandon)
{
    if (!s) return;
    if (s->method==REQUEST) app_https_release();
    import_close(s->imports);
    cJSON_Delete(s->args);
    app_erase(&s->account,sizeof(s->account));
    app_erase(&s->login,sizeof(s->login));
    bool skip=abandon || !device(s);
    for (int i=0;i<SLOTS;++i) clear_asset(s->slots+i,skip);
    free(s->reserve);
    free(s);
}

bool service_networked(const Service *s)
{
    return s && (s->manifest.permissions&SDK_NETWORK);
}

bool service_downloading_book(const Service *s)
{
    if (!s || !(s->manifest.permissions&SDK_BOOK_IMPORT)) return false;
    if (s->method==IMPORT_APPEND || s->method==IMPORT_COMMIT) return true;
    return s->authorized && s->method==REQUEST &&
        (s->response==STREAM || (s->imports && (s->response==TEXT || s->response==FIELD)));
}

bool service_take_wifi(Service *s)
{
    if (!s || !s->wifi || s->error) return false;
    s->wifi=false;
    return true;
}

bool service_cancel(Service *s,int id)
{
    if (!s || !s->method || s->id!=id || s->error || s->confirmed) return false;
    s->error="CANCELLED";
    return true;
}

static const char *web_error(int code)
{
    switch (code) {
    case WEB_NETWORK: return "OFFLINE";
    case WEB_STATUS: return "HTTP";
    case WEB_LIMIT: case WEB_MEMORY: return "LIMIT";
    case WEB_FORMAT: return "INVALID";
    case WEB_SPACE: return "NO_SPACE";
    case WEB_TIMEOUT: return "TIMEOUT";
    case WEB_BUSY: return "BUSY";
    case WEB_DENIED: return "DENIED";
    default: return "IO";
    }
}

// Bound recursive parsing before cJSON allocates nodes on untrusted input.
static cJSON *parse(const char *p)
{
    int depth=0;
    bool quoted=false;
    for (const char *q=p;*q;++q) {
        if (*q=='"') quoted=!quoted;
        else if (quoted && *q=='\\') {
            if (!q[1] || !strncmp(q+1,"u0000",5)) return NULL;
            ++q;
        } else if (quoted && (unsigned char)*q<32) return NULL;
        else if (!quoted && (*q=='{' || *q=='[')) {
            if (++depth>16) return NULL;
        } else if (!quoted && (*q=='}' || *q==']') && --depth<0) return NULL;
    }
    if (depth || quoted) return NULL;
    return cJSON_ParseWithOpts(p,NULL,true);
}

static Asset *lookup(Service *s,const char *handle,bool image)
{
    if (handle && *handle) for (int i=0;i<SLOTS;++i) {
        Asset *a=s->slots+i;
        if ((!*a->owner || !strcmp(s->handle,a->owner)) &&
            !strcmp(handle,image ? a->image : a->stream)) return a;
    }
    return NULL;
}

bool service_image(Service *s,const char *handle,const UiCanvas *canvas,int x,int y,int w,int h)
{
    Asset *a=s && device(s) ? lookup(s,handle,true) : NULL;
    return a && preview_draw(&a->preview,canvas,x,y,w,h);
}

static void font_name(Asset *a,const char *url)
{
    const char *end=url+strcspn(url,"?");
    const char *start=end;
    while (start>url && start[-1]!='/') --start;
    size_t len=end-start;
    if (len<=4 || len>=sizeof(a->name) || *start=='.' || strncasecmp(end-4,".ttf",4)) return;
    for (size_t i=0;i<len;++i) {
        char c=start[i];
        a->name[i]=strchr(":/\\?*\"<>|~",c) ? '_' : c;
    }
    a->name[len]=0;
}

#define field(o,k) cJSON_GetObjectItemCaseSensitive(o,k)
#define string(v) cJSON_GetStringValue(v)
static bool matches(const Service *s,const char *handle)
{
    return handle && *s->handle && !strcmp(handle,s->handle);
}

static const char *request(Service *s,const cJSON *options)
{
    const char *url=string(field(options,"url"));
    const char *response=string(field(options,"response"));
    const cJSON *method=field(options,"method");
    if (!url || !response || !cJSON_IsObject(options)) return "INVALID";
    bool post=string(method) && !strcmp(string(method),"POST");
    bool propfind=string(method) && !strcmp(string(method),"PROPFIND");
    if (propfind && (strcmp(response,"text") || field(options,"account") || field(options,"referer")))
        return "DENIED";
    if (method && !post && !propfind && (!string(method) || strcmp(string(method),"GET"))) return "UNSUPPORTED";
    const cJSON *item;
    cJSON_ArrayForEach(item,options) {
        const char *k=item->string;
        if (strcmp(k,"url") && strcmp(k,"method") && strcmp(k,"response") &&
            strcmp(k,"body") && strcmp(k,"account") && strcmp(k,"auth") &&
            strcmp(k,"referer") && strcmp(k,"field")) return "UNSUPPORTED";
    }
    if (!manifest_allows_url(&s->manifest,url)) return "DENIED";
    const cJSON *body=field(options,"body"),*account=field(options,"account");
    if (post ? !cJSON_IsObject(body) && !cJSON_IsArray(body) : body!=NULL) return "INVALID";
    AppRequest req={.propfind=propfind};
    if (account) {
        if (!(s->manifest.permissions&SDK_ACCOUNT)) return "DENIED";
        if (!matches(s,string(account))) return "STALE";
        if (!app_same_origin(url,s->account.origin)) return "DENIED";
        req.account=&s->account;
    }
    char root[100];
    if (field(options,"referer")) {
        const char *ref=string(field(options,"referer"));
        if (!ref || strlen(ref)>1024 || !manifest_allows_url(&s->manifest,ref)) return "DENIED";
        if (!app_same_origin(url,ref)) {
            const char *path=ref+8+strcspn(ref+8,"/?");
            if (account || post || strcmp(path,"/")) return "DENIED";
        }
        req.referer=ref;
    } else if (account) {
        snprintf(root,sizeof(root),"%s/",s->account.origin);
        req.referer=root;
    }
    char path[RD_PATH],key[TOKEN];
    Asset *a=NULL;
    if (!strcmp(response,"auth")) {
        if (!account || *s->account.cookies.secret) return "DENIED";
        if (!app_login_init(&s->login,field(options,"auth"))) return "INVALID";
        req.login=&s->login;
        s->response=AUTH;
    } else if (field(options,"auth")) return "INVALID";
    else if (account && !*s->account.cookies.secret) return "AUTH_REQUIRED";
    else if (!strcmp(response,"json")) {
        s->response=JSON;
        req.json=true;
    } else if (!strcmp(response,"field")) {
        const char *key_name=string(field(options,"field"));
        if (!account || !key_name || !*key_name || strlen(key_name)>48 ||
            key_name[strspn(key_name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")])
            return "INVALID";
        if (app_account_sensitive(&s->account,key_name) ||
            !strcmp(key_name,s->account.cookies.id_name)) return "DENIED";
        snprintf(s->field_name,sizeof(s->field_name),"\"%s\"",key_name);
        s->response=FIELD;
        req.field=s->field_name;
    } else if (!strcmp(response,"text")) s->response=TEXT;
    else if (!strcmp(response,"stream")) {
        if (!device(s)) return "MEDIA_GONE";
        s->response=STREAM;
        struct stat st;
        if (!token(key) || !app_stage(path,key) || !lstat(path,&st) || errno!=ENOENT) return "IO";
        a=s->slots+(s->serial%SLOTS);
    } else return "INVALID";
    char *data=post ? cJSON_PrintUnformatted(body) : NULL;
    if (post && !data) return "LIMIT";
    req.body=data;
    int code=app_https_request(&s->manifest,url,a ? path : NULL,&req);
    free(data);
    if (code) return web_error(code);
    if (a) {
        clear_asset(a,false);
        strcpy(a->key,key);
        if (account) strcpy(a->owner,s->handle);
        font_name(a,url);
        ++s->serial;
    }
    s->authorized=account!=NULL;
    s->current=a;
    s->reported=0;
    s->method=REQUEST;
    return NULL;
}

static void drop_account(Service *s)
{
    import_close(s->imports);
    s->imports=NULL;
    s->handle[0]=0;
    app_erase(&s->account,sizeof(s->account));
    for (int i=0;i<SLOTS;++i)
        if (*s->slots[i].owner) clear_asset(&s->slots[i],!device(s));
}

static const char *account_task(Service *s,Method op,const char *method,cJSON *args)
{
    if (!(s->manifest.permissions&SDK_ACCOUNT) || !(s->manifest.permissions&SDK_NETWORK))
        return "DENIED";
    const cJSON *a=cJSON_GetArrayItem(args,0);
    if (op==ACCOUNT_OPEN) {
        const char *origin=string(field(a,"origin"));
        if (!manifest_allows_url(&s->manifest,origin) || strpbrk(origin+8,"/?")) return "DENIED";
    } else if (op==ACCOUNT_CLEAR) {
        if (!matches(s,string(a))) return "STALE";
    } else {
        if (!*s->account.cookies.secret) return "AUTH_REQUIRED";
        if (!device(s)) return "MEDIA_GONE";
        if (op==IMPORT_BEGIN || op==IMPORT_LIST) {
            const char *origin=string(field(a,"origin"));
            if (!matches(s,string(field(a,"account")))) return "STALE";
            if (!origin || strcmp(origin,s->account.origin)) return "DENIED";
        }
        if (op==IMPORT_APPEND) {
            const cJSON *chapter=cJSON_GetArrayItem(args,1);
            const cJSON *content_item=field(chapter,"content");
            const cJSON *text_item=field(chapter,"text");
            if (content_item && text_item) return "INVALID";
            if (text_item) {
                const char *text=string(text_item);
                if (!text || !*text) return "INVALID";
                if (app_account_sensitive(&s->account,text)) return "DENIED";
                s->current=NULL;
            } else {
                const char *content=string(content_item);
                Asset *a=lookup(s,content,false);
                if (!a || !matches(s,a->owner)) return "STALE";
                s->current=a;
            }
        }
    }
    s->args=args;
    s->method=op;
    strcpy(s->operation,method);
    return NULL;
}

// This identifier is scoped to one package and one origin. The credential
// and the provider account identifier never leave the native session.
static bool account_id(cJSON *obj,const AppAccount *a)
{
    char id[TOKEN]={0};
    if (*a->cookies.secret)
        for (int i=0;i<16;++i) snprintf(id+2*i,3,"%02x",a->identity[i]);
    return cJSON_AddStringToObject(obj,"accountId",id)!=NULL;
}

static cJSON *account_result(Service *s)
{
    cJSON *value=NULL;
    if (s->method==ACCOUNT_OPEN) {
        const char *origin=string(field(cJSON_GetArrayItem(s->args,0),"origin"));
        drop_account(s);
        if (!app_account_open(&s->account,&s->manifest,origin) || !token(s->handle)) {
            drop_account(s);
            s->error="IO";
            return NULL;
        }
        value=cJSON_CreateObject();
        if (value && account_id(value,&s->account) && cJSON_AddStringToObject(value,"account",s->handle) &&
            cJSON_AddBoolToObject(value,"authenticated",*s->account.cookies.secret!=0)) return value;
        cJSON_Delete(value);
        return NULL;
    }
    if (s->method==ACCOUNT_CLEAR) {
        if (!app_account_clear(&s->account)) {
            s->error="IO";
            return NULL;
        }
        drop_account(s);
        return cJSON_CreateTrue();
    }
    if (!device(s)) {
        s->error="MEDIA_GONE";
        return NULL;
    }
    char path[RD_PATH];
    Asset *a=s->current;
    if (a && (!matches(s,a->owner) || !app_stage(path,a->key) || !unchanged(path,&a->stamp))) {
        s->error="STALE";
        return NULL;
    }
    s->error=import_run(&s->imports,&s->manifest,s->account.identity,s->account.origin,
        s->operation,s->args,a ? path : NULL,&value);
    return value;
}

static int positive(const cJSON *v,int max)
{
    return cJSON_IsNumber(v) && v->valueint>0 && v->valueint<=max &&
        v->valueint==v->valuedouble ? v->valueint : 0;
}

static const char *list_query(Service *s,const cJSON *query)
{
    if (!cJSON_IsObject(query) && !cJSON_IsNull(query)) return "INVALID";
    const cJSON *cursor=field(query,"cursor"),*limit=field(query,"limit");
    const cJSON *missing=field(query,"missingCover");
    if (missing && !cJSON_IsBool(missing)) return "INVALID";
    s->limit=limit ? positive(limit,20) : 10;
    if (!s->limit) return "LIMIT";
    s->filter=cJSON_IsTrue(missing);
    s->offset=0;
    if (cursor && !cJSON_IsNull(cursor)) {
        if (!string(cursor) || !*s->cursor || strcmp(string(cursor),s->cursor) ||
            s->missing!=s->filter) return "STALE";
        s->offset=s->next;
    }
    s->method=LIST;
    return NULL;
}

static bool removable(const Device *d,int index)
{
    const SharedEntry *font=d->library->font+index;
    return index>0 && !font->internal && index!=d->model.active_font_index &&
        index!=d->model.system_font_index && strcmp(font->path,d->prefs.font) &&
        strcmp(font->path,d->prefs.system_font);
}

static cJSON *font_list(Service *s,const Device *d)
{
    cJSON *obj=cJSON_CreateObject();
    cJSON *items=cJSON_AddArrayToObject(obj,"items");
    if (!items) goto fail;
    for (int i=0;i<d->library->fonts;++i) {
        const SharedEntry *font=d->library->font+i;
        if (!*s->fonts[i] && !token(s->fonts[i])) goto fail;
        cJSON *item=cJSON_CreateObject();
        if (!item || !cJSON_AddItemToArray(items,item)) {
            cJSON_Delete(item);
            goto fail;
        }
        if (!cJSON_AddStringToObject(item,"name",font->name) ||
            !cJSON_AddStringToObject(item,"fontId",s->fonts[i]) ||
            !cJSON_AddNumberToObject(item,"bytes",font->size) ||
            !cJSON_AddBoolToObject(item,"reading",i==d->model.active_font_index) ||
            !cJSON_AddBoolToObject(item,"system",i==d->model.system_font_index) ||
            !cJSON_AddBoolToObject(item,"removable",removable(d,i))) goto fail;
    }
    return obj;
fail:
    cJSON_Delete(obj);
    return NULL;
}

static const char *prepare_font(Service *s,Device *d,Method op,const char *id,const char *target)
{
    if (!id || !*id) return "INVALID";
    int i=0;
    while (i<d->library->fonts && strcmp(s->fonts[i],id)) ++i;
    if (i==d->library->fonts) return "STALE";
    const SharedEntry *f=d->library->font+i;
    if (i && (!regular(f->path,&s->font_stamp) || (uint64_t)s->font_stamp.st_size!=f->size))
        return "STALE";
    if (op==FONT_REMOVE) {
        if (!removable(d,i)) return "DENIED";
    } else {
        if (op==FONT_APPLY) {
            if (!target || (strcmp(target,"reading") && strcmp(target,"system"))) return "INVALID";
            s->target=!strcmp(target,"system") ? FONT_SYSTEM : FONT_READING;
        }
        if (!raster_font(d->raster,f->path,true)) return "INVALID";
        d->model.preview_font_index=i;
    }
    s->font=i;
    s->method=op;
    return NULL;
}

static cJSON *font_result(Service *s,Device *d)
{
    int i=s->font;
    if (i>=d->library->fonts || (i && !unchanged(d->library->font[i].path,&s->font_stamp))) {
        s->error="STALE";
        return NULL;
    }
    cJSON *value=cJSON_CreateTrue();
    if (!value) return NULL;
    int code=RD_OK;
    if (s->method==FONT_APPLY)
        code=device_action(d,(SharedAction){.type=ACT_FONT,.index=i,.value=s->target});
    else if (s->method==FONT_REMOVE) {
        code=manage_trash_font(d,i);
        if (!code) {
            memmove(s->fonts+i,s->fonts+i+1,(d->library->fonts-i)*sizeof(s->fonts[0]));
            s->fonts[d->library->fonts][0]=0;
            app_publish_changed();
        }
    }
    if (code) s->error=code==RD_END ? "STALE" : code==RD_RANGE ? "DENIED" : "IO";
    return value;
}

static cJSON *device_info(Device *d)
{
    device_action(d,(SharedAction){.type=ACT_STORAGE});
    const SharedModel *m=&d->model;
    cJSON *info=cJSON_CreateObject();
    if (!info) return NULL;
#ifdef ESP_PLATFORM
    bool heap=cJSON_AddNumberToObject(info,"heapFree",esp_get_free_heap_size())!=NULL;
#else
    bool heap=cJSON_AddNullToObject(info,"heapFree")!=NULL;
#endif
    if (heap && cJSON_AddNumberToObject(info,"battery",m->battery) &&
        cJSON_AddBoolToObject(info,"charging",m->charging) &&
        cJSON_AddBoolToObject(info,"wifi",m->wifi) &&
        cJSON_AddBoolToObject(info,"bluetooth",m->bluetooth) &&
        cJSON_AddNumberToObject(info,"sdTotal",m->sd_total) &&
        cJSON_AddNumberToObject(info,"sdFree",m->sd_free) &&
        cJSON_AddNumberToObject(info,"flashTotal",m->flash_total) &&
        cJSON_AddNumberToObject(info,"flashFree",m->flash_free) &&
        cJSON_AddNumberToObject(info,"bookCount",d->library->count) &&
        cJSON_AddNumberToObject(info,"fontCount",d->library->fonts) &&
        cJSON_AddNumberToObject(info,"appCount",d->library->apps) &&
        cJSON_AddNumberToObject(info,"uptimeMs",d->now)) return info;
    cJSON_Delete(info);
    return NULL;
}

static bool cover_target(Service *s,const char *handle)
{
    if (!handle || !*handle) return false;
    const BookRef *ref=&s->picked;
    if (strcmp(ref->handle,handle)) {
        int i=0;
        while (i<s->listed && strcmp(s->books[i].handle,handle)) ++i;
        if (i==s->listed) return false;
        ref=&s->books[i];
    }
    s->book=ref->index;
    s->stamp=ref->stamp;
    return true;
}

static const char *submit(Service *s,const char *method,cJSON *args)
{
    static const struct { const char *name; Method method; unsigned permission; int count; } calls[]={
#define SDK_TASK(key, method, op, permission, count) {method,op,permission,count},
#include "sdk_tasks.def"
#undef SDK_TASK
    };
    Method op=IDLE;
    for (size_t i=0;i<sizeof(calls)/sizeof(*calls);++i) {
        if (strcmp(method,calls[i].name)) continue;
        s->task_name=calls[i].name;
        if (calls[i].method==IDLE) return "UNSUPPORTED";
        if (calls[i].permission && !(s->manifest.permissions&calls[i].permission)) return "DENIED";
        if (!cJSON_IsArray(args) || cJSON_GetArraySize(args)!=calls[i].count) return "INVALID";
        op=calls[i].method;
        break;
    }
    if (!op) return "UNSUPPORTED";
    cJSON *a=cJSON_GetArrayItem(args,0),*b=cJSON_GetArrayItem(args,1);
    if (op==EXTENSION) {
        s->args=args;
        s->method=op;
        return NULL;
    }
    Device *d=device(s);
    if (op==CONNECT) s->wifi=!app_https_online();
    else if (op==REQUEST) return request(s,a);
    else if (op>=ACCOUNT_OPEN) return account_task(s,op,method,args);
    else if (!d) return "MEDIA_GONE";
    else if (op==DEVICE_INFO || op==DEVICE_REFRESH || op==FONTS_LIST) {
        s->method=op;
        return NULL;
    } else if (op==FONT_PREVIEW || op==FONT_APPLY || op==FONT_REMOVE)
        return prepare_font(s,d,op,string(a),string(b));
    else if (op==IMPORT_FILE) {
        const char *name=string(field(b,"name"));
        if (!import_name(name)) return "INVALID";
        s->current=lookup(s,string(a),false);
        if (!s->current) return "STALE";
        strcpy(s->filename,name);
    } else if (op==PICK) s->page=0;
    else if (op==LIST) return list_query(s,a);
    else {
        if (op==COVER && !cover_target(s,string(a))) return "STALE";
        s->current=lookup(s,string(op==COVER ? b : a),op==COVER);
        if (!s->current) return "STALE";
        if (op==PREVIEW) {
            s->width=positive(field(b,"width"),256);
            s->height=positive(field(b,"height"),256);
            if (!s->width || !s->height) return "LIMIT";
        } else if (op==FONT && !*s->current->name) return "INVALID";
    }
    s->method=op;
    return NULL;
}

const char *service_submit(Service *s,const char *method,const char *json,int id,bool user_action)
{
    // Consent comes from native picker/confirmation screens even for onStart.
    (void)user_action;
    if (!s || s->method) return "BUSY";
    size_t max_json=!strcmp(method,"imports.append") ? WEB_SESSION_LIMIT : 64*1024;
    if (!json || strlen(json)>max_json) return "LIMIT";
    cJSON *args=parse(json);
    if (!args) return "INVALID";
    // Guarantee room for a terminal error even under memory pressure.
    s->reserve=malloc(256);
    const char *error=s->reserve ? submit(s,method,args) : "LIMIT";
    if (s->args!=args) cJSON_Delete(args);
#ifdef ESP_PLATFORM
    s->task_start=esp_timer_get_time();
    if (error) ESP_LOGW("sdk","submit %s rejected %s",method,error);
#elif defined(SDK_TRACE)
    fprintf(stderr,"submit %s %s\n",method,error ? error : "ok");
#endif
    if (error) {
        free(s->reserve);
        s->reserve=NULL;
    } else {
        s->id=id;
        s->drawn=s->shown=false;
    }
    return error;
}

static cJSON *summary(const SharedBook *book,const char *handle)
{
    char id[24];
    snprintf(id,sizeof(id),"%016llx",(unsigned long long)rd_path_id(book->path));
    cJSON *obj=cJSON_CreateObject();
    bool ok=obj && cJSON_AddStringToObject(obj,"bookId",id) &&
        cJSON_AddStringToObject(obj,"title",book->title);
    if (ok && handle) ok=cJSON_AddStringToObject(obj,"book",handle)!=NULL;
    if (ok) ok=cJSON_AddStringToObject(obj,"author",book->author ? book->author : "") &&
        cJSON_AddBoolToObject(obj,"hasCover",book->cover && *book->cover);
    if (ok) return obj;
    cJSON_Delete(obj);
    return NULL;
}

static cJSON *page(Service *s,const Catalog *c)
{
    cJSON *obj=cJSON_CreateObject();
    cJSON *items=obj ? cJSON_AddArrayToObject(obj,"items") : NULL;
    int count=0;
    char cursor[TOKEN]={0};
    int i=s->offset;
    if (!items) goto fail;
    s->listed=0;
    for (;i<c->count;++i) {
        const SharedBook *book=c->book+i;
        if (book->hidden || (s->filter && book->cover && *book->cover)) continue;
        if (count==s->limit) break;
        const char *handle=NULL;
        if (!book->internal) {
            BookRef *ref=s->books+s->listed;
            if (!regular(book->path,&ref->stamp) || (uint64_t)ref->stamp.st_size!=book->size) {
                s->error="STALE";
                goto fail;
            }
            if (!token(ref->handle)) goto fail;
            ref->index=i;
            handle=ref->handle;
            ++s->listed;
        }
        if (!cJSON_AddItemToArray(items,summary(book,handle))) goto fail;
        ++count;
    }
    if (i<c->count) {
        if (!token(cursor) || !cJSON_AddStringToObject(obj,"nextCursor",cursor)) goto fail;
    } else if (!cJSON_AddNullToObject(obj,"nextCursor")) goto fail;
    strcpy(s->cursor,cursor);
    s->missing=s->filter;
    s->next=i;
    return obj;
fail:
    cJSON_Delete(obj);
    return NULL;
}

static bool private_data(const AppAccount *a,const cJSON *value)
{
    if (!value) return false;
    if (value->string && app_account_sensitive(a,value->string)) return true;
    if (string(value) && app_account_sensitive(a,string(value))) return true;
    for (const cJSON *p=value->child;p;p=p->next)
        if (private_data(a,p)) return true;
    return false;
}

static void service_failure(Service *s,const char *text)
{
    cJSON *obj=parse(text);
    const cJSON *code=field(obj,"errCode");
    if (!code) code=field(obj,"code");
    if (!code) code=field(obj,"errorCode");
    if (cJSON_IsNumber(code) && code->valueint) {
        s->error="HTTP";
        s->service_code=code->valueint;
    }
    cJSON_Delete(obj);
}

// Never send HTML or the whole bootstrap record to a script requesting one
// scalar. Accept only a bounded quoted field or a decimal integer.
static cJSON *extract_field(Service *s,const char *text)
{
    const char *p=strstr(text,s->field_name);
    if (p) {
        p+=strlen(s->field_name);
        p+=strspn(p," \r\n\t");
        if (*p==':') {
            ++p;
            p+=strspn(p," \r\n\t");
            bool quoted=*p=='"';
            if (quoted) ++p;
            size_t len=strspn(p,quoted ?
                "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-+=" : "0123456789");
            if (len && len<=128 && (quoted ? p[len]=='"' : strchr(",} \t\r\n",p[len])!=NULL)) {
                char value[129]={0};
                memcpy(value,p,len);
                if (!app_account_sensitive(&s->account,value))
                    return quoted ? cJSON_CreateString(value) : cJSON_CreateNumber(strtod(value,NULL));
            }
        }
    }
    s->error="INVALID";
    if (*text=='{') service_failure(s,text);
    return NULL;
}

static cJSON *login_reply(Service *s,const char *text)
{
    cJSON *body=*text ? parse(text) : NULL;
    if (*text && !body) {
        s->error="INVALID";
        return NULL;
    }
    bool saved=false;
    s->error=app_account_login(&s->account,&s->login,body,&saved);
    cJSON_Delete(body);
    if (s->error) return NULL;
    cJSON *value=cJSON_CreateObject();
    if (value && account_id(value,&s->account) && cJSON_AddBoolToObject(value,"authenticated",*s->account.cookies.secret!=0) &&
        cJSON_AddBoolToObject(value,"persisted",saved)) return value;
    cJSON_Delete(value);
    return NULL;
}

static void stream_status(Service *s,const char *path,size_t length)
{
    if (length>16*1024) return;
    FILE *f=fopen(path,"rb");
    char *buf=malloc(length+1);
    if (!f || !buf || fread(buf,1,length,f)!=length) s->error="IO";
    else {
        buf[length]=0;
        if (buf[strspn(buf," \r\n\t")]=='{') service_failure(s,buf);
    }
    if (f) fclose(f);
    free(buf);
}

static cJSON *download(Service *s,const uint8_t *data,size_t length)
{
    if (s->response==STREAM) {
        Asset *a=s->current;
        char path[RD_PATH];
        if (!device(s)) s->error="MEDIA_GONE";
        else if (!app_stage(path,a->key) || !regular(path,&a->stamp) ||
                 a->stamp.st_size!=(off_t)length || !token(a->stream)) s->error="IO";
        if (!s->error && s->authorized) stream_status(s,path,length);
        return s->error ? NULL : cJSON_CreateString(a->stream);
    }
    size_t limit=s->authorized && s->response!=AUTH
        ? WEB_SESSION_LIMIT : s->response==TEXT ? WEB_TEXT_LIMIT : WEB_JSON_LIMIT;
    if (length>limit) {
        s->error="LIMIT";
        return NULL;
    }
    for (size_t i=0;i<length;) {
        uint32_t cp;
        size_t n=rd_decode(data+i,length-i,&cp);
        if (!n || !cp || (cp==0xfffd && n==1)) {
            s->error="INVALID";
            return NULL;
        }
        i+=n;
    }
    const char *text=data && length ? (const char *)data : "";
    if (s->response==AUTH) return login_reply(s,text);
    if (s->response==FIELD) return extract_field(s,text);
    if (s->response==TEXT && strstr(text,"\\u")) {
        cJSON *probe=parse(text);
        bool denied=probe && private_data(&s->account,probe);
        cJSON_Delete(probe);
        if (denied) {
            s->error="DENIED";
            return NULL;
        }
    }
    if (app_account_sensitive(&s->account,text)) {
        s->error="DENIED";
        return NULL;
    }
    cJSON *value=s->response==JSON ? parse(text) : cJSON_CreateString(text);
    if (!value) s->error="INVALID";
    else if (s->response==JSON && private_data(&s->account,value)) {
        cJSON_Delete(value);
        s->error="DENIED";
        return NULL;
    }
    return value;
}

static cJSON *asset_result(Service *s,Device *d)
{
    Asset *a=s->current;
    char path[RD_PATH];
    if (!app_stage(path,a->key) || !unchanged(path,&a->stamp)) {
        s->error="STALE";
        return NULL;
    }
    if (s->method==PREVIEW) {
        if (a->stamp.st_size>8*1024*1024) s->error="LIMIT";
        else s->error=preview_load(&a->preview,path,s->width,s->height);
        if (s->error || !token(a->image)) return NULL;
        return cJSON_CreateString(a->image);
    }
    if (s->method==IMPORT_FILE) {
        cJSON *value=NULL;
        s->error=import_file(path,s->filename,&value);
        if (!s->error) clear_asset(a,false);
        return value;
    }
    bool font=s->method==FONT;
    if (!font && ((unsigned)s->book>=(unsigned)d->library->count ||
        !unchanged(d->library->book[s->book].path,&s->stamp))) {
        s->error="STALE";
        return NULL;
    }
    cJSON *value=font ? cJSON_CreateObject() : cJSON_CreateTrue();
    if (!value || (font && !cJSON_AddStringToObject(value,"fontId",a->name))) {
        cJSON_Delete(value);
        return NULL;
    }
    int result=app_publish(a->key,s->book,font ? a->name : NULL);
    if (result) {
        cJSON_Delete(value);
        s->error=result==RD_CANCEL ? "MEDIA_GONE" : result==RD_END ? "STALE" :
            result==RD_FORMAT || result==RD_RANGE ? "INVALID" :
            result==RD_LIMIT || result==RD_MEMORY ? "LIMIT" : "IO";
        return NULL;
    }
    clear_asset(a,false);
    return value;
}

static char *result(Service *s,cJSON *value)
{
    char *event=s->reserve;
    if (!s->error && value) {
        // Cover and font successes fit in the reserved buffer. A committed
        // change must still report success when no more heap is available.
        char small[160];
        char *encoded=cJSON_PrintPreallocated(value,small,sizeof(small),false)
            ? small : cJSON_PrintUnformatted(value);
        if (encoded) {
            size_t n=strlen(encoded)+96;
            if (n>256) event=malloc(n);
            if (event) {
                if (event!=s->reserve) free(s->reserve);
                snprintf(event,n,"{\"type\":\"result\",\"taskId\":%d,\"ok\":true,\"value\":%s}",
                         s->id,encoded);
            } else s->error="LIMIT";
            if (encoded!=small) free(encoded);
        } else s->error="LIMIT";
    } else if (!s->error) s->error="LIMIT";
    cJSON_Delete(value);
    if (s->error) {
        event=s->reserve;
        bool retry=!strcmp(s->error,"IO") || !strcmp(s->error,"OFFLINE") ||
            !strcmp(s->error,"TIMEOUT") || s->status==429 || s->status>=500;
        snprintf(event,256,"{\"type\":\"result\",\"taskId\":%d,\"ok\":false,"
            "\"error\":{\"code\":\"%s\",\"retryable\":%s,\"status\":%d,\"serviceCode\":%d}}",
            s->id,s->error,retry ? "true" : "false",s->status,s->service_code);
    }
#ifdef ESP_PLATFORM
    ESP_LOGI("sdk","%s %s http=%d elapsed=%lldms",s->task_name,s->error ? s->error : "ok",
             s->status,(esp_timer_get_time()-s->task_start)/1000);
#elif defined(SDK_TRACE)
    fprintf(stderr,"result %s %s http=%d\n",s->task_name,s->error ? s->error : "ok",s->status);
#endif
    s->error=NULL;
    s->reserve=NULL;
    s->method=IDLE;
    s->confirmed=s->wifi=false;
    s->current=NULL;
    s->status=s->service_code=0;
    s->authorized=false;
    cJSON_Delete(s->args);
    s->args=NULL;
    app_erase(&s->login,sizeof(s->login));
    return event;
}

bool service_modal(const Service *s)
{
    return s && (s->method==PICK || s->method==COVER || s->method==FONT ||
        s->method==IMPORT_FILE || s->method==FONT_PREVIEW ||
        s->method==FONT_APPLY || s->method==FONT_REMOVE);
}

static char *download_progress(Service *s)
{
    if (s->response!=STREAM) return NULL;
    size_t total,completed=app_https_progress(&total);
    // Cap panel updates to sixteen per transfer of known size.
    size_t step=total ? (total+15)/16 : 1024*1024;
    if (step<128*1024) step=128*1024;
    if (completed<s->reported+step || completed==total) return NULL;
    char *event=malloc(144);
    if (!event) return NULL;
    char count[24]="null";
    if (total) snprintf(count,sizeof(count),"%zu",total);
    snprintf(event,144,"{\"type\":\"progress\",\"taskId\":%d,\"completed\":%zu,\"total\":%s}",
             s->id,completed,count);
    s->reported=completed;
    return event;
}

char *service_poll(Service *s)
{
    if (!s || !s->method) return NULL;
    cJSON *value=NULL;
    if (s->method==REQUEST) {
        const uint8_t *data=NULL;
        size_t length=0;
        if (!s->error) {
            int code=app_https_poll(&data,&length,&s->status);
            if (!code) return download_progress(s);
            if (code<0) s->error=web_error(code);
            else value=download(s,data,length);
        }
        app_https_release();
        if (s->authorized && s->status==401) {
            s->error=app_account_clear(&s->account) ? "AUTH_REQUIRED" : "IO";
            drop_account(s);
        } else if (s->authorized && s->status==403) s->error="DENIED";
        if (!value && s->current) clear_asset(s->current,!device(s));
    } else if (!s->error) {
        Device *d=device(s);
        if (s->method==EXTENSION)
            s->error=extension_run(&s->manifest,s->task_name,s->args,&value);
        else if (s->method>=ACCOUNT_OPEN) value=account_result(s);
        else if (s->method==CONNECT) {
            if (s->wifi) return NULL;
            if (app_https_online()) value=cJSON_CreateTrue();
            else s->error="OFFLINE";
        } else if (!d) s->error="MEDIA_GONE";
        else if (service_modal(s) && !s->confirmed) return NULL;
        else if (s->method==LIST) value=page(s,d->library);
        else if (s->method==FONTS_LIST) value=font_list(s,d);
        else if (s->method==DEVICE_INFO) value=device_info(d);
        else if (s->method==DEVICE_REFRESH) {
            if (device_action(d,(SharedAction){.type=ACT_REFRESH})) s->error="IO";
            else value=cJSON_CreateTrue();
        } else if (s->method==FONT_PREVIEW || s->method==FONT_APPLY || s->method==FONT_REMOVE)
            value=font_result(s,d);
        else if (s->method==PICK) {
            const SharedBook *book=d->library->book+s->book;
            BookRef *ref=&s->picked;
            if (!regular(book->path,&ref->stamp) || book->size!=(uint64_t)ref->stamp.st_size ||
                !token(ref->handle)) s->error="STALE";
            else {
                ref->index=s->book;
                value=summary(book,ref->handle);
            }
        } else value=asset_result(s,d);
    }
    return result(s,value);
}

// The picker never reveals paths or grants access to unselected books.
static int choices(const Catalog *c,int page,int rows[ROWS])
{
    int count=0;
    for (int i=0;i<c->count;++i) {
        const SharedBook *book=c->book+i;
        if (book->internal || book->hidden) continue;
        int row=count++-page*ROWS;
        if (row>=0 && row<ROWS) rows[row]=i;
    }
    return count;
}

void service_heading(Service *s,const UiCanvas *c,const char *title)
{
    Device *d=device(s);
    if (d) {
        View v={.u=&d->ui,.m=&d->model,.c=c};
        heading(&v,title,-1);
    } else c->text(c->ctx,122,96,522,42,0,title);
}

// Only a successful panel submission arms the visible choices. A queued tap
// on the preceding plugin page must never authorize a write.
void service_shown(Service *s)
{
    if (s && s->drawn) {
        s->shown=true;
        s->drawn=false;
    }
}

bool service_draw(Service *s,const UiCanvas *c)
{
    Device *d=device(s);
    if (!d || !service_modal(s) || !c || !c->fill || !c->text) return false;
    const Catalog *library=d->library;
    c->fill(c->ctx,0,0,UI_WIDTH,UI_HEIGHT,15);
    View v={.u=&d->ui,.m=&d->model,.c=c};
    const char *title=s->method==PICK ? "选择图书" :
        s->method==FONT ? "安装字体" : s->method==FONT_APPLY ? "应用字体" :
        s->method==FONT_REMOVE ? "移除字体" : s->method==FONT_PREVIEW ? "字体试排" :
        s->method==IMPORT_FILE ? "导入图书" : "更换封面";
    heading(&v,title,-1);
    if (s->method==PICK) {
        int rows[ROWS],n=choices(library,s->page,rows);
        if (!n) label(&v,40,462,604,30,C,"存储卡上没有可选图书");
        for (int i=0;i<ROWS && s->page*ROWS+i<n;++i) {
            int y=172+i*96;
            icon(&v,58,y+48,30,"book");
            label(&v,94,y+33,496,30,0,library->book[rows[i]].title);
            icon(&v,629,y+48,21,"chevron_right");
            fill(&v,40,y+95,604,1,13);
        }
        char page[32];
        snprintf(page,sizeof page,"%d / %d",s->page+1,pages(n,ROWS));
        ui_pill(c,40,1090,290,72,"取消",false);
        ui_pill(c,354,1090,290,72,page,false);
        if (s->page) icon(&v,398,1126,26,"chevron_left");
        if (n>(s->page+1)*ROWS) icon(&v,600,1126,26,"chevron_right");
    } else if (s->method==FONT_PREVIEW || s->method==FONT_APPLY || s->method==FONT_REMOVE) {
        bool preview=s->method==FONT_PREVIEW;
        bool remove=s->method==FONT_REMOVE;
        label(&v,40,216,604,34,C,library->font[s->font].name);
        if (!remove) {
            label(&v,40,324,604,24,M,"标题 · 44 像素");
            label(&v,40,388,604,44,UI_SAMPLE,"山中有风，纸上有光");
            fill(&v,40,494,604,1,12);
            label(&v,40,548,604,24,M,"正文 · 32 像素");
            label(&v,40,612,604,32,UI_SAMPLE,"春眠不觉晓，处处闻啼鸟。");
            label(&v,40,668,604,32,UI_SAMPLE,"夜来风雨声，花落知多少。");
            label(&v,40,750,604,32,UI_SAMPLE,"Aa Bb Cc   0123456789");
        }
        if (preview) ui_pill(c,40,1090,604,72,"完成",false);
        else {
            const char *note=remove ? "移至回收站后，可在原文件夹恢复" :
                s->target==FONT_SYSTEM ? "确认后用于系统界面" : "确认后用于阅读正文";
            label(&v,40,920,604,26,C|M,note);
            ui_pill(c,40,1090,290,72,"取消",false);
            ui_pill(c,354,1090,290,72,remove ? "移至回收站" : "确认应用",true);
        }
    } else if (s->method==IMPORT_FILE) {
        char size[64];
        snprintf(size,sizeof(size),"%llu KB",(unsigned long long)(s->current->stamp.st_size+1023)/1024);
        icon(&v,342,392,112,"book");
        label(&v,40,512,604,32,C,s->filename);
        label(&v,40,592,604,24,C|M,size);
        label(&v,40,688,604,26,C,"保存到存储卡书库，保留已有同名文件");
        ui_pill(c,40,1090,290,72,"取消",false);
        ui_pill(c,354,1090,290,72,"确认导入",true);
    } else {
        bool font=s->method==FONT;
        const char *target=font ? s->current->name : library->book[s->book].title;
        if (font) icon(&v,342,396,124,"download_font");
        else preview_draw(&s->current->preview,c,128,224,428,590);
        label(&v,40,font ? 534 : 862,604,32,C,target);
        label(&v,40,font ? 600 : 920,604,25,C|M,font ? "安装后可在字体册中使用" : "确认后将替换这本书的封面");
        ui_pill(c,40,1090,290,72,"取消",false);
        ui_pill(c,354,1090,290,72,font ? "确认安装" : "确认更换",true);
    }
    s->drawn=true;
    return true;
}

bool service_event(Service *s,SharedEvent e)
{
    if (!service_modal(s) || s->confirmed || s->error) return false;
    if (e.type==EV_TAP && !s->shown) return false;
    if (e.type==EV_TAP && e.x>=32 && e.x<112 && e.y>=77 && e.y<157) e.type=EV_BACK;
    Device *d=device(s);
    if (!d) s->error="MEDIA_GONE";
    else if (e.type==EV_BACK) s->error="CANCELLED";
    else if (e.type!=EV_TAP || e.x<40 || e.x>=644) return false;
    else if (s->method==PICK) {
        int rows[ROWS],n=choices(d->library,s->page,rows);
        if (e.y>=172 && e.y<172+ROWS*96) {
            int row=(e.y-172)/96;
            if (s->page*ROWS+row>=n) return false;
            s->book=rows[row];
            s->confirmed=true;
        } else if (e.y<1090 || e.y>=1162) return false;
        else if (e.x<330) s->error="CANCELLED";
        else if (e.x>=354 && e.x<499 && s->page) --s->page;
        else if (e.x>=499 && n>(s->page+1)*ROWS) ++s->page;
        else return false;
    } else if (e.y<1090 || e.y>=1162) return false;
    else if (s->method==FONT_PREVIEW) s->confirmed=true;
    else if (e.x<330) s->error="DENIED";
    else if (e.x>=354) s->confirmed=true;
    else return false;
    s->shown=s->drawn=false;
    return true;
}
