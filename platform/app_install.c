#ifndef ESP_PLATFORM
#define _GNU_SOURCE
#endif
#include "app_install.h"
#include "vendor/miniz.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#define lstat stat
#endif
#include "manifest.h"

enum { MAX_APPS=32, MAX_BYTES=768*1024 };
typedef struct {
    char id[49];
    const uint8_t *manifest, *source;
    size_t meta, bytes;
} App;

typedef struct {
    bool (*present)(void *);
    void *context;
} Mount;

static bool active(const Mount *m)
{
    return !m->present || m->present(m->context);
}

// A single bounded zlib stream. Reject extra input and check its Adler-32
// before creating anything, including the top-level apps directory.
static uint8_t *unpack(const uint8_t *data, size_t size, size_t *length)
{
    if (!data || !size || size>1024*1024) return NULL;
    tinfl_decompressor *state=malloc(sizeof(*state));
    if (!state) return NULL;
    tinfl_init(state);
    size_t capacity=32768, used=0, offset=0;
    uint8_t *buf=NULL;
    for (;;) {
        uint8_t *next=realloc(buf,capacity);
        if (!next) break;
        buf=next;
        size_t input=size-offset, output=capacity-used;
        tinfl_status status=tinfl_decompress(state,data+offset,&input,buf,buf+used,&output,
            TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
        offset+=input;
        used+=output;
        if (status==TINFL_STATUS_DONE && offset==size) {
            free(state);
            *length=used;
            return buf;
        }
        if (status!=TINFL_STATUS_HAS_MORE_OUTPUT || capacity==MAX_BYTES) break;
        capacity=capacity>MAX_BYTES/2 ? MAX_BYTES : capacity*2;
    }
    free(state);
    free(buf);
    return NULL;
}

static int parse(App *apps,const uint8_t *p,size_t n)
{
    if (n<4 || memcmp(p,"PK1",3) || !p[3] || p[3]>MAX_APPS) return 0;
    int count=p[3];
    p+=4;
    n-=4;
    for (int i=0; i<count; ++i) {
        if (n<7) return 0;
        App *a=&apps[i];
        unsigned id=p[0];
        a->meta=p[1]+256u*p[2];
        a->bytes=p[3]+256u*p[4]+65536u*p[5]+16777216u*p[6];
        p+=7;
        n-=7;
        if (!id || id>=sizeof(a->id) || !a->meta || a->meta>8192 ||
            !a->bytes || a->bytes>192*1024 || id+a->meta+a->bytes>n) return 0;
        memcpy(a->id,p,id);
        a->id[id]=0;
        if (strlen(a->id)!=id || !manifest_id(a->id))
            return 0;
        for (int j=0; j<i; ++j) if (!strcasecmp(a->id,apps[j].id)) return 0;
        a->manifest=p+id;
        a->source=a->manifest+a->meta;
        if (memchr(a->manifest,0,a->meta+a->bytes)) return 0;
        p=a->source+a->bytes;
        n-=id+a->meta+a->bytes;
    }
    return n ? 0 : count;
}

static bool absent(const char *path)
{
    struct stat st;
    return lstat(path,&st) && errno==ENOENT;
}

static bool directory(const char *path)
{
    struct stat st;
    return !lstat(path,&st) && S_ISDIR(st.st_mode);
}

static bool matches(const Mount *m, const char *path, const uint8_t *data, size_t n)
{
    struct stat st;
    if (lstat(path,&st) || !S_ISREG(st.st_mode) || st.st_size!=(off_t)n) return false;
    int fd=open(path,O_RDONLY);
    if (fd<0) return false;
    uint8_t buf[1024];
    while (n && active(m)) {
        size_t chunk=n>sizeof(buf) ? sizeof(buf) : n;
        if (read(fd,buf,chunk)!=(ssize_t)chunk || memcmp(data,buf,chunk)) break;
        data+=chunk;
        n-=chunk;
    }
    return !close(fd) && !n;
}

bool app_move(const char *src, const char *dst)
{
#ifdef ESP_PLATFORM
    // FatFS f_rename rejects a destination that already exists.
    return !rename(src,dst);
#elif defined(__EMSCRIPTEN__)
    // Only the emulator worker can mutate this virtual filesystem.
    return absent(dst) && !rename(src,dst);
#elif defined(__APPLE__)
    return !renamex_np(src,dst,RENAME_EXCL);
#else
    return !renameat2(AT_FDCWD,src,AT_FDCWD,dst,RENAME_NOREPLACE);
#endif
}

// Only publish a complete file. Stale temporary names, including after card
// removal, are never truncated or removed. The executable is always last.
static bool put(const Mount *m, const char *dir, const char *dst, const uint8_t *data, size_t n)
{
    char temp[RD_PATH];
    int fd=-1;
    for (int i=0; i<256 && active(m); ++i) {
        char name[24];
        snprintf(name,sizeof(name),".pn-setup-%02x",i);
        if (!path_join(temp,dir,name)) return false;
        fd=open(temp,O_WRONLY|O_CREAT|O_EXCL,0600);
        if (fd>=0) break;
        if (errno!=EEXIST) return false;
    }
    if (fd<0) return false;
    size_t written=0;
    while (written<n && active(m)) {
        size_t chunk=n-written>4096 ? 4096 : n-written;
        if (write(fd,data+written,chunk)!=(ssize_t)chunk) break;
        written+=chunk;
    }
    bool ok=written==n && active(m) && !fsync(fd);
    if (close(fd)) ok=false;
    if (!active(m)) return false;
    ok=ok && matches(m,temp,data,n) && active(m);
    if (ok && active(m) && absent(dst) && app_move(temp,dst)) return true;
    if (active(m)) unlink(temp);
    return false;
}

static bool empty_stage(const char *path)
{
    DIR *dir=opendir(path);
    if (!dir) return false;
    errno=0;
    struct dirent *e;
    while ((e=readdir(dir))) {
        if (strcmp(e->d_name,".") && strcmp(e->d_name,"..") &&
            strncmp(e->d_name,".pn-setup-",10)) break;
    }
    bool ok=!e && !errno;
    return !closedir(dir) && ok;
}

static int install_one(Catalog *catalog, const Mount *m, const char *apps, const App *a, AppStats *stats)
{
    char dir[RD_PATH], meta[RD_PATH], js[RD_PATH];
    if (!path_join(dir,apps,a->id) || !path_join(meta,dir,"manifest.json") ||
        !path_join(js,dir,"main.js") || strlen(meta)>=RD_PATH-32) return RD_RANGE;
    bool existed=directory(dir);
    if (!existed && (!absent(dir) || mkdir(dir,0755))) return RD_IO;
    bool have_meta=!absent(meta), have_js=!absent(js);
    if (have_meta && have_js) {
        struct stat st;
        if (lstat(meta,&st) || !S_ISREG(st.st_mode) || lstat(js,&st) || !S_ISREG(st.st_mode)) return RD_END;
        ++stats->existing;
        return RD_OK;
    }
    if (existed && !have_meta && !have_js && !empty_stage(dir)) return RD_END;
    if ((have_meta && !matches(m,meta,a->manifest,a->meta)) ||
        (have_js && !matches(m,js,a->source,a->bytes))) return RD_END;
    if (!have_meta && !put(m,dir,meta,a->manifest,a->meta)) return RD_IO;
    if (!have_js && !put(m,dir,js,a->source,a->bytes)) return RD_IO;
    if (!active(m)) return RD_CANCEL;
    if (!catalog_app(catalog,meta,a->bytes)) return RD_IO;
    ++stats->installed;
    return RD_OK;
}

int app_install(Catalog *catalog, const char *sd, const uint8_t *packed, size_t size,
                bool (*present)(void *), void *context, AppStats *stats)
{
    *stats=(AppStats){0};
    Mount mount={present,context};
    if (!catalog || !sd || !*sd || !active(&mount) || !directory(sd)) return RD_RANGE;
    size_t n;
    uint8_t *data=unpack(packed,size,&n);
    if (!data) return RD_FORMAT;
    App *apps=calloc(MAX_APPS,sizeof(*apps));
    if (!apps) { free(data); return RD_MEMORY; }
    int count=parse(apps,data,n);
    stats->failed=count;
    int status=count ? RD_OK : RD_FORMAT;
    char path[RD_PATH];
    if (count && (!path_join(path,sd,"pico-apps") || !active(&mount) ||
        (!directory(path) && (!absent(path) || mkdir(path,0755))))) status=RD_IO;
    if (status) count=0;
    for (int i=0; i<count; ++i) {
        if (!active(&mount)) {
            status=RD_CANCEL;
            break;
        }
        int code=install_one(catalog,&mount,path,&apps[i],stats);
        if (code<0 || !status) status=code;
    }
    stats->failed-=stats->installed+stats->existing;
    free(apps);
    free(data);
    return status;
}
