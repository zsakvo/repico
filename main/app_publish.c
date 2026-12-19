#include "app_publish.h"
#include "app_install.h"
#include "device.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#define lstat stat
#endif

// UI task only. Recheck the mount and the publication target at commit.
static Device *owner;
static bool (*mounted)(void *);
static void *media;
static bool changed;

void app_publish_owner(Device *d, bool (*present)(void *), void *context)
{
    owner=d;
    mounted=present;
    media=context;
}

void app_publish_changed(void)
{
    changed=true;
}

void app_publish_refresh(void)
{
    if (changed && owner && !owner->script) {
        changed=false;
        if (owner->library && mounted(media)) owner->scan_requested=true;
    }
}

static bool folder(const char *path)
{
    struct stat st;
    return !lstat(path,&st) && S_ISDIR(st.st_mode);
}

static bool component(const char *name)
{
    size_t n=strlen(name);
    return n && n<=180 && *name!='.' && name[n-1]!='.' && name[n-1]!=' ' &&
           !strpbrk(name,"/\\:<>?*\"|~") && clean_text(name,n+1);
}

static bool suffix(const char *name,const char *ext)
{
    const char *dot=strrchr(name,'.');
    return dot && !strcasecmp(dot,ext);
}


Device *app_publish_device(void)
{
    Device *d=owner;
    if (!d || !d->library || !d->model.sd_ready || !mounted || !mounted(media) ||
        !*d->sources.sd || d->lock.locked || d->sleeping || d->scan_requested ||
        d->model.usb_active || d->model.transferring || d->model.file_busy || d->font_job)
        return NULL;
    return d;
}

bool app_stage(char path[RD_PATH],const char *key)
{
    Device *d=app_publish_device();
    if (!d || !key || strspn(key,"0123456789abcdef")!=32 || key[32] ||
        !folder(d->sources.cache)) return false;
    char name[48];
    snprintf(name,sizeof(name),"asset-%s.tmp",key);
    return path_join(path,d->sources.cache,name);
}

static bool same_bytes(const char *src,const char *dst,size_t bytes)
{
    FILE *a=fopen(src,"rb"), *b=fopen(dst,"rb");
    uint8_t left[2048],right[2048];
    while (a && b && bytes && mounted(media)) {
        size_t n=bytes<sizeof(left) ? bytes : sizeof(left);
        if (fread(left,1,n,a)!=n || fread(right,1,n,b)!=n || memcmp(left,right,n)) break;
        bytes-=n;
    }
    if (a) fclose(a);
    if (b) fclose(b);
    return !bytes;
}

static int bind_font(Device *d,const char *path,size_t size)
{
    Catalog *c=d->library;
    for (int i=0;i<c->fonts;++i)
        if (!strcasecmp(path,c->font[i].path)) return RD_OK;
    if (c->fonts>=FONT_CAP) return RD_LIMIT;
    char *copy=strdup(path);
    if (!copy) return RD_MEMORY;
    c->font[c->fonts++]=(SharedEntry){.path=copy,.name=strrchr(copy,'/')+1,.size=size};
    d->model.font_count=c->fonts;
    d->model.fonts=c->font;
    return RD_OK;
}

static int bind_cover(Device *d,int book,const char *path,size_t size)
{
    Catalog *c=d->library;
    int i=0;
    while (i<c->photos && strcmp(c->photo[i].path,path)) ++i;
    bool add=i==c->photos;
    if (add) {
        if (i>=FILE_CAP) return RD_LIMIT;
        char *copy=strdup(path);
        if (!copy) return RD_MEMORY;
        c->photo[c->photos++]=(SharedEntry){.name=strrchr(copy,'/')+1,.path=copy,.size=size};
    }
    int code=catalog_cover(c,&d->sources,book,i);
    if (code && add) free((char *)c->photo[--c->photos].path);
    d->model.gallery_count=c->photos;
    return code;
}


int app_publish(const char *key,int book,const char *font)
{
    Device *d=app_publish_device();
    char src[RD_PATH];
    if (!d || !d->script || !app_stage(src,key)) return RD_CANCEL;
    struct stat st;
    if (lstat(src,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 ||
        st.st_size>(font ? 32 : 8)*1024*1024) return RD_RANGE;
#ifndef ESP_PLATFORM
    if (st.st_nlink!=1) return RD_RANGE;
#endif
    const char *root=d->sources.sd;
    char parent[RD_PATH], dir[RD_PATH], dst[RD_PATH];
    bool png=false;
    const char *target=font;
    if (font) {
        if (!component(font) || !suffix(font,".ttf") || !raster_valid_font(d->raster,src))
            return RD_FORMAT;
    } else {
        if ((unsigned)book>=(unsigned)d->library->count) return RD_RANGE;
        target=d->library->book[book].path;
        if (!path_join(parent,root,"books") || strncmp(parent,target,strlen(parent)) ||
            target[strlen(parent)]!='/' || (!suffix(target,".txt") && !suffix(target,".epub")) ||
            d->library->book[book].internal) return RD_FORMAT;
        FILE *file=fopen(src,"rb");
        if (!file) return RD_IO;
        int magic=fgetc(file);
        if (fclose(file) || magic==EOF) return RD_IO;
        if (magic!=0x89 && magic!=0xff) return RD_FORMAT;
        png=magic==0x89;
    }
    if (!mounted(media) || !path_join(parent,root,font ? "fonts" : "pictures") ||
        !path_join(dir,parent,"PicoNext") || (!folder(parent) && mkdir(parent,0755)) ||
        (!folder(dir) && mkdir(dir,0755))) return RD_IO;
    for (int i=0; i<256 && mounted(media); ++i) {
        char name[64];
        if (!font) snprintf(name,sizeof(name),"%016llx-%02x.%s",
            (unsigned long long)rd_path_id(target),i,png ? "png" : "jpg");
        if (!path_join(dst,dir,font ? target : name)) return RD_RANGE;
        struct stat existing;
        bool duplicate=!lstat(dst,&existing);
        if (duplicate) {
            if (!S_ISREG(existing.st_mode) || existing.st_size!=st.st_size ||
                !same_bytes(src,dst,st.st_size)) {
                if (font) return RD_END;
                continue;
            }
        } else {
            if (errno!=ENOENT || (font && d->library->fonts>=FONT_CAP) ||
                !mounted(media) || !app_move(src,dst)) return RD_IO;
        }
        if (!mounted(media)) return RD_CANCEL;
        int result=font ? bind_font(d,dst,st.st_size) : bind_cover(d,book,dst,st.st_size);
        if (result && !duplicate && mounted(media)) app_move(dst,src);
        if (!result) changed=true;
        return result;
    }
    return RD_LIMIT;
}
