// Single foreground writer. A data flush precedes each alternating checkpoint.
// The only visible write is an exclusive rename of the validated staged book.
#ifndef ESP_PLATFORM
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include "imports.h"
#include "app_install.h"
#include "app_publish.h"
#include "device.h"
#include "fs_util.h"
#include "zip.h"
#include <dirent.h>
#include <errno.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_random.h"
#include "esp_log.h"
#elif defined(__EMSCRIPTEN__)
#include "../web/crypto.h"
#endif

enum { MAGIC=0x314d4950, MAX_BOOK=128*1024*1024, CHUNK=8192 };
typedef struct {
    uint32_t magic, generation, count, next, bytes, checksum, last_crc, last_size;
    unsigned char owner[32], package[32];
    char work[128], revision[128], title[192], author[128], last[128];
    unsigned char epub;
    uint32_t crc;
} Record;
struct ImportState {
    Record record;
    char key[33], folder[RD_PATH], tx[33];
};

void import_close(ImportState *s) { free(s); }

static bool durable(FILE *f)
{
    return !fflush(f) && !fsync(fileno(f));
}

static const char *io_error(void)
{
    return errno==ENOSPC ? "NO_SPACE" : "IO";
}

static bool field(char *dst,size_t cap,const cJSON *obj,const char *key)
{
    const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,key));
    if (!s || !*s || !clean_text(s,cap)) return false;
    strcpy(dst,s);
    return true;
}

static int integer(const cJSON *obj,const char *key)
{
    const cJSON *v=cJSON_GetObjectItemCaseSensitive(obj,key);
    return cJSON_IsNumber(v) && v->valueint==v->valuedouble ? v->valueint : -1;
}

static bool part(const ImportState *s,const char *ext,char path[RD_PATH])
{
    char name[48];
    snprintf(name,sizeof(name),"%s.%s",s->key,ext);
    return path_join(path,s->folder,name);
}

static bool matches(const Record *r,const Manifest *m,const unsigned char identity[32])
{
    return r->magic==MAGIC && r->next<=r->count && r->count && r->count<=65535 &&
        r->bytes<=MAX_BOOK && r->epub<=1 && !memcmp(r->owner,identity,32) &&
        !memcmp(r->package,m->digest,32) && clean_text(r->work,sizeof(r->work)) &&
        clean_text(r->revision,sizeof(r->revision)) && clean_text(r->title,sizeof(r->title)) &&
        clean_text(r->author,sizeof(r->author)) && clean_text(r->last,sizeof(r->last)) &&
        r->crc==rd_crc(0,r,offsetof(Record,crc));
}

static bool read_slot(const ImportState *s,const char *slot,Record *r)
{
    struct stat st;
    char path[RD_PATH];
    if (!part(s,slot,path) || !fs_is_reg_single(path,&st) || st.st_size!=sizeof(*r)) return false;
    FILE *f=fopen(path,"rb");
    if (!f) return false;
    bool ok=fread(r,1,sizeof(*r),f)==sizeof(*r);
    return !fclose(f) && ok;
}

static bool recover(ImportState *s,const Manifest *m,const unsigned char identity[32])
{
    Record other;
    bool a=read_slot(s,"a",&s->record) && matches(&s->record,m,identity);
    bool b=read_slot(s,"b",&other) && matches(&other,m,identity);
    if (b && (!a || other.generation>s->record.generation)) s->record=other;
    return a || b;
}

static bool save(ImportState *s,Record *r)
{
    char path[RD_PATH];
    struct stat st;
    ++r->generation;
    r->crc=rd_crc(0,r,offsetof(Record,crc));
    if (!part(s,r->generation%2 ? "a" : "b",path) ||
        (!fs_is_reg_single(path,&st) && errno!=ENOENT)) return false;
    FILE *f=fopen(path,"wb");
    if (!f) return false;
    bool ok=fwrite(r,1,sizeof(*r),f)==sizeof(*r) && durable(f);
    if (fclose(f) || !ok) return false;
    s->record=*r;
    return true;
}

static bool target(const ImportState *s,Device *d,char out[RD_PATH])
{
    char base[RD_PATH],dir[RD_PATH],name[168];
    if (!path_join(base,d->sources.sd,"books") || !fs_ensure_dir(base,0700) ||
        !path_join(dir,base,"PicoNext") || !fs_ensure_dir(dir,0700)) return false;
    size_t n=0;
    const char *title=s->record.title;
    for (;title[n] && n<110;n++)
        name[n]=strchr("/\\:*?\"<>|~",title[n]) ? '_' : title[n];
    while (n && ((unsigned char)title[n]&0xc0)==0x80) --n;
    if (name[0]=='.') name[0]='_';
    snprintf(name+n,sizeof(name)-n," [%08x].%s",(unsigned)rd_crc(rd_crc(0,s->record.owner,32),s->key,32),s->record.epub ? "epub" : "txt");
    return path_join(out,dir,name);
}

static bool reading_key(const char *key)
{
    return key && strlen(key)==32 && strspn(key,"0123456789abcdef")==32;
}

static void new_handle(char out[33])
{
    unsigned char bytes[16];
#ifdef ESP_PLATFORM
    esp_fill_random(bytes,sizeof(bytes));
#elif defined(__EMSCRIPTEN__)
    web_random(bytes,sizeof(bytes));
#else
    arc4random_buf(bytes,sizeof(bytes));
#endif
    for (int i=0;i<16;++i) snprintf(out+2*i,3,"%02x",bytes[i]);
}

static const char *epub_error(FILE *f,uint32_t n)
{
    // Do not log server data, paths or account identifiers.
    unsigned char header[8]={0};
    if (fread(header,1,sizeof(header),f)<sizeof(header) && ferror(f)) return "IO";
    if (memcmp(header,"PK\003\004",4)) {
#ifdef ESP_PLATFORM
        const char *kind=!memcmp(header,"UEsDB",5) ? "base64-zip" :
            header[0]=='{' || header[0]=='[' ? "json" : header[0]=='<' ? "markup" :
            header[0]==31 && header[1]==139 ? "gzip" : "other";
        ESP_LOGW("imports","expected EPUB, received %s bytes=%u",kind,(unsigned)n);
#endif
        return "INVALID";
    }
    if (fseek(f,0,SEEK_SET)) return "IO";
    Zip z={0};
    int err=zip_open(&z,f,n);
    bool ok=!err && zip_lookup(&z,"META-INF/container.xml")>=0;
    bool package=false;
    for (uint32_t i=0;ok && i<z.count;i++) {
        const char *name=z.paths.pool+z.entries[i].name;
        const char *dot=strrchr(name,'.');
        if (dot && !strcasecmp(dot,".opf") && z.entries[i].size) package=true;
    }
    zip_free(&z);
    if (ok && package) return NULL;
#ifdef ESP_PLATFORM
    ESP_LOGW("imports","EPUB rejected zip=%d container=%d package=%d",err,ok,package);
#endif
    if (err==RD_MEMORY || err==RD_LIMIT) return "LIMIT";
    return err==RD_IO ? "IO" : "INVALID";
}

// Validate UTF-8 incrementally, including code points spanning two reads.
static bool text_bytes(unsigned char *data,size_t n,size_t *keep)
{
    size_t i=0;
    while (i<n) {
        unsigned char a=data[i];
        if (a<32 && a!='\n' && a!='\r' && a!='\t') return false;
        unsigned want=a<128 ? 1 : a<224 ? 2 : a<240 ? 3 : 4;
        if (n-i<want) break;
        uint32_t cp;
        size_t k=rd_decode(data+i,n-i,&cp);
        if (k!=want || (!cp && a)) return false;
        i+=k;
    }
    *keep=n-i;
    if (*keep) memmove(data,data+i,*keep);
    return true;
}

static const char *append(ImportState *s,const cJSON *chapter,const char *stream)
{
    Record next=s->record;
    char uid[128],title[256],path[RD_PATH];
    int index=integer(chapter,"index");
    const cJSON *text_item=cJSON_GetObjectItemCaseSensitive(chapter,"text");
    const char *text=cJSON_GetStringValue(text_item);
    if (stream && text_item) return "INVALID";
    if ((!stream && (!text || !*text || next.epub)) ||
        !field(uid,sizeof(uid),chapter,"uid") ||
        !field(title,sizeof(title),chapter,"title") || index<0) return "INVALID";
    bool repeat=(unsigned)(index+1)==next.next;
    if ((repeat && strcmp(uid,next.last)) || (!repeat && (unsigned)index!=next.next) ||
        (unsigned)index>=next.count) return "STALE";
    struct stat st;
    size_t size=0;
    if (stream) {
        if (!fs_is_reg_single(stream,&st) || st.st_size<=0 || st.st_size>32*1024*1024 ||
            !part(s,"part",path)) return "INVALID";
        size=(size_t)st.st_size;
    } else {
        size=strlen(text);
        if (!size || size>32*1024*1024 || !part(s,"part",path)) return "INVALID";
    }
    size_t extra=strlen(title)+8+(!index && !next.epub && next.author[0] ? strlen(next.title)+strlen(next.author)+24 : 0);
    if (!repeat && (size>MAX_BOOK-next.bytes || extra>MAX_BOOK-next.bytes-size)) return "LIMIT";
    FILE *in=stream ? fopen(stream,"rb") : NULL,*out=NULL;
    if (stream && !in) return "IO";
    unsigned char *buf=malloc(CHUNK+4);
    const char *error="IO";
    if (!buf) goto done;
    if (next.epub) {
        const char *problem=epub_error(in,size);
        if (problem) {error=problem;goto done;}
        // Create the recovery record before the first write, never for
        // a rejected response or a request that did not reach append.
        if (!next.generation && !save(s,&next)) goto done;
    }
    if (in && fseek(in,0,SEEK_SET)) goto done;
    if (!repeat) {
        bool exists=fs_is_reg_single(path,&st);
        if ((!exists && (errno!=ENOENT || next.bytes)) ||
            (exists && st.st_size<(off_t)next.bytes)) {error="STALE";goto done;}
        out=fopen(path,exists ? "r+b" : "wbx");
        if (!out || fseek(out,next.bytes,SEEK_SET)) goto done;
        if (!next.epub) {
            if (!index && next.author[0]) {
                char intro[360];
                int intro_n=snprintf(intro,sizeof(intro),"《%s》\n作者：%s\n\n",next.title,next.author);
                if (intro_n<=0 || (size_t)intro_n>=sizeof(intro) ||
                    fwrite(intro,1,(size_t)intro_n,out)!=(size_t)intro_n) goto done;
                next.checksum=rd_crc(next.checksum,intro,(size_t)intro_n);
                next.bytes+=(uint32_t)intro_n;
            }
            char heading[272];
            int n=snprintf(heading,sizeof(heading),"%s%s\n",index ? "\n\n" : "",title);
            if (fwrite(heading,1,n,out)!=(size_t)n) goto done;
            next.checksum=rd_crc(next.checksum,heading,n);
            next.bytes+=n;
        }
    }
    uint32_t crc=rd_crc(0,title,strlen(title));
    size_t keep=0,off=0;
    for (size_t left=size;left;) {
        size_t n=left>CHUNK ? CHUNK : left;
        if (!app_publish_device()) {error="MEDIA_GONE";goto done;}
        if (in) {
            if (fread(buf+keep,1,n,in)!=n) goto done;
        } else {
            memcpy(buf+keep,text+off,n);
            off+=n;
        }
        if (out && fwrite(buf+keep,1,n,out)!=n) goto done;
        crc=rd_crc(crc,buf+keep,n);
        next.checksum=rd_crc(next.checksum,buf+keep,n);
        if (!next.epub && !text_bytes(buf,n+keep,&keep)) {error="INVALID";goto done;}
        left-=n;
    }
    if (keep) {error="INVALID";goto done;}
    if (repeat) {
        error=crc==next.last_crc && size==next.last_size ? NULL : "STALE";
        goto done;
    }
    next.bytes+=size;
    if (!durable(out) || ftruncate(fileno(out),next.bytes) || !durable(out)) goto done;
    int close_status=fclose(out);
    out=NULL;
    if (close_status || !app_publish_device()) goto done;
    strcpy(next.last,uid);
    next.last_crc=crc;
    next.last_size=size;
    ++next.next;
    if (save(s,&next)) error=NULL;
done:
    if (error && errno==ENOSPC && !strcmp(error,"IO")) error="NO_SPACE";
    if (out) fclose(out);
    if (in) fclose(in);
    free(buf);
    return error;
}

static bool verify_file(const char *path,const Record *r)
{
    struct stat st;
    if (!fs_is_reg_single(path,&st) || st.st_size!=r->bytes) return false;
    FILE *f=fopen(path,"rb");
    if (!f) return false;
    unsigned char *buf=malloc(CHUNK);
    uint32_t sum=0;
    size_t bytes=0,n;
    while (buf && app_publish_device() && (n=fread(buf,1,CHUNK,f))!=0) {
        sum=rd_crc(sum,buf,n);
        bytes+=n;
    }
    free(buf);
    bool ok=bytes==r->bytes && sum==r->checksum && !ferror(f);
    return !fclose(f) && ok;
}

static const char *finish(ImportState *s,Device *d,cJSON *result)
{
    char path[RD_PATH],dst[RD_PATH],id[24];
    struct stat st;
    if (s->record.next!=s->record.count) return "STALE";
    if (!target(s,d,dst) || !part(s,"part",path)) return "IO";
    snprintf(id,sizeof(id),"%016llx",(unsigned long long)rd_path_id(dst));
    if (!cJSON_AddStringToObject(result,"bookId",id)) return "LIMIT";
    if (!lstat(dst,&st)) {
        // A retry after successful rename must never claim an unrelated file.
        if (!lstat(path,&st) || errno!=ENOENT || !verify_file(dst,&s->record)) return "STALE";
        return NULL;
    }
    if (errno!=ENOENT || !verify_file(path,&s->record)) return "STALE";
    if (!app_publish_device()) return "MEDIA_GONE";
    if (!app_move(path,dst)) return io_error();
    app_publish_changed();
    return NULL;
}

static bool discarded(const ImportState *s);

static const char *begin(ImportState *s,const Manifest *m,const unsigned char *owner,
                         const cJSON *arg,Device *d,cJSON *result)
{
    Record proposed={.magic=MAGIC};
    char fmt[8],path[RD_PATH];
    int count=integer(arg,"count");
    if (count<1 || count>65535 ||
        !field(proposed.work,sizeof(proposed.work),arg,"workId") ||
        !field(proposed.revision,sizeof(proposed.revision),arg,"revision") ||
        !field(proposed.title,sizeof(proposed.title),arg,"title") ||
        !field(fmt,sizeof(fmt),arg,"format")) return "INVALID";
    const cJSON *author_item=cJSON_GetObjectItemCaseSensitive(arg,"author");
    if (author_item && !cJSON_IsNull(author_item)) {
        const char *author=cJSON_GetStringValue(author_item);
        if (!author || !clean_text(author,sizeof(proposed.author))) return "INVALID";
        strcpy(proposed.author,author);
    }
    proposed.count=count;
    proposed.epub=!strcmp(fmt,"epub");
    if (proposed.epub ? count!=1 : strcmp(fmt,"txt")!=0) return "INVALID";
    memcpy(proposed.owner,owner,32);
    memcpy(proposed.package,m->digest,32);
    // Folder is already isolated by account. Verify all identity fields on
    // read so that a path collision cannot bind a different book.
    snprintf(s->key,sizeof(s->key),"%016llx%016llx",
        (unsigned long long)rd_path_id(proposed.work),
        (unsigned long long)rd_path_id(proposed.revision));
    s->tx[0]=0;
    if (recover(s,m,owner)) {
        Record *r=&s->record;
        if (r->count!=proposed.count || r->epub!=proposed.epub ||
            strcmp(r->work,proposed.work) || strcmp(r->revision,proposed.revision) ||
            strcmp(r->author,proposed.author)) return "STALE";
        struct stat st;
        if (!part(s,"part",path)) return "LIMIT";
        if (r->next && !fs_is_reg_single(path,&st)) {
            if (errno!=ENOENT || r->next!=r->count) return "STALE";
            if (!target(s,d,path)) return "IO";
            if (fs_is_reg_single(path,&st)) return finish(s,d,result);
            if (errno!=ENOENT || !discarded(s)) return "STALE";
            if (!save(s,&proposed)) return "IO";
        } else if (r->next && st.st_size<r->bytes) return "STALE";
    } else {
        struct stat st;
        if (!part(s,"part",path) || !lstat(path,&st) || errno!=ENOENT) return "STALE";
        if (proposed.epub) {
            proposed.crc=rd_crc(0,&proposed,offsetof(Record,crc));
            s->record=proposed;
        } else if (!save(s,&proposed)) return io_error();
    }
    new_handle(s->tx);
    if (!cJSON_AddStringToObject(result,"tx",s->tx) ||
        !cJSON_AddNumberToObject(result,"nextIndex",s->record.next)) return "LIMIT";
    return NULL;
}

static bool discarded(const ImportState *s)
{
    const char *ext[]={"part","a","b"};
    for (unsigned i=0;i<3;i++) {
        char path[RD_PATH];
        if (!app_publish_device() || !part(s,ext[i],path) || (unlink(path) && errno!=ENOENT))
            return false;
    }
    return true;
}

static const char *list_items(ImportState *s,const Manifest *m,const unsigned char *owner,cJSON *res)
{
    cJSON *items=cJSON_AddArrayToObject(res,"items");
    if (!items) return "LIMIT";
    DIR *dir=opendir(s->folder);
    if (!dir) return "IO";
    struct dirent *e;
    const char *error=NULL;
    while ((e=readdir(dir))) {
        const char *name=e->d_name;
        if (strlen(name)!=34 || name[32]!='.' || (name[33]!='a' && name[33]!='b')) continue;
        memcpy(s->key,name,32);
        s->key[32]=0;
        if (!reading_key(s->key) || !recover(s,m,owner)) continue;
        Record *r=&s->record;
        if (name[33]!=(r->generation%2 ? 'a' : 'b')) continue;
        struct stat st;
        char path[RD_PATH];
        if (r->next==r->count && part(s,"part",path) && lstat(path,&st)) continue;
        if (cJSON_GetArraySize(items)>=64) {error="LIMIT";break;}
        cJSON *entry=cJSON_CreateObject();
        if (!entry || !cJSON_AddItemToArray(items,entry)) {cJSON_Delete(entry);error="LIMIT";break;}
        if (!cJSON_AddStringToObject(entry,"checkpoint",s->key) ||
            !cJSON_AddStringToObject(entry,"workId",r->work) ||
            !cJSON_AddStringToObject(entry,"revision",r->revision) ||
            !cJSON_AddStringToObject(entry,"title",r->title) ||
            !cJSON_AddNumberToObject(entry,"nextIndex",r->next) ||
            !cJSON_AddNumberToObject(entry,"count",r->count)) {error="LIMIT";break;}
    }
    closedir(dir);
    return error;
}

const char *import_run(ImportState **state,const Manifest *m,const unsigned char identity[32],
    const char *origin,const char *method,const cJSON *args,const char *stream,cJSON **value)
{
    *value=NULL;
    Device *d=app_publish_device();
    if (!d) return "MEDIA_GONE";
    if (!(m->permissions&SDK_BOOK_IMPORT) || !(m->permissions&SDK_ACCOUNT) ||
        !manifest_allows_url(m,origin)) return "DENIED";
    const cJSON *arg=cJSON_GetArrayItem(args,0);
    const char *id=cJSON_GetStringValue(arg);
    ImportState *s=*state;
    bool start=!strcmp(method,"imports.begin");
    bool list=!strcmp(method,"imports.list");
    bool discard=!strcmp(method,"imports.discard");
    if (start || list || discard) {
        s=calloc(1,sizeof(*s));
        if (!s) return "LIMIT";
        char sub[64]="import-";
        for (int i=0;i<16;++i) snprintf(sub+7+i*2,3,"%02x",identity[i]);
        if (!path_join(s->folder,d->sources.cache,sub) || !fs_ensure_dir(s->folder,0700)) {
            free(s);
            return io_error();
        }
    } else if (!s || !id || !*s->tx || strcmp(id,s->tx) ||
               !matches(&s->record,m,identity)) return "STALE";
    const char *error=NULL;
    cJSON *res=discard ? cJSON_CreateTrue() : cJSON_CreateObject();
    if (!res) error="LIMIT";
    else if (start) error=begin(s,m,identity,arg,d,res);
    else if (list) error=list_items(s,m,identity,res);
    else if (discard) {
        if (!reading_key(id)) error="INVALID";
        else {
            strcpy(s->key,id);
            if (!recover(s,m,identity)) error="STALE";
            else if (!discarded(s)) error=io_error();
            else if (*state && !strcmp((*state)->key,id)) {
                import_close(*state);
                *state=NULL;
            }
        }
    } else if (!strcmp(method,"imports.append")) {
        error=append(s,cJSON_GetArrayItem(args,1),stream);
        if (!error && !cJSON_AddNumberToObject(res,"nextIndex",s->record.next)) error="LIMIT";
    } else if (!strcmp(method,"imports.commit")) error=finish(s,d,res);
    else error="UNSUPPORTED";
    if (start && !error) {import_close(*state); *state=s;}
    else if (s!=*state) free(s);
    if (error) cJSON_Delete(res);
    else *value=res;
    return error;
}

bool import_name(const char *name)
{
    if (!name || !*name || *name=='.' || *name==' ' || !clean_text(name,151) ||
        strpbrk(name,"/\\:<>?*\"|~")) return false;
    const char *ext=strrchr(name,'.');
    return ext && (!strcasecmp(ext,".txt") || !strcasecmp(ext,".epub"));
}

static bool valid_text(FILE *f)
{
    unsigned char *buf=malloc(CHUNK+4);
    if (!buf) return false;
    size_t n,keep=0;
    bool ok=true;
    while ((n=fread(buf+keep,1,CHUNK,f))) {
        if (!app_publish_device() || !text_bytes(buf,n+keep,&keep)) {
            ok=false;
            break;
        }
    }
    free(buf);
    return ok && !keep && !ferror(f);
}

const char *import_file(const char *stream,const char *name,cJSON **value)
{
    Device *d=app_publish_device();
    if (!d) return "MEDIA_GONE";
    if (!import_name(name) || !stream) return "INVALID";
    if (d->library->count>=UI_MAX_BOOKS) return "LIMIT";
    struct stat st;
    if (!fs_is_reg_single(stream,&st) || st.st_size<=0 || st.st_size>32*1024*1024) return "STALE";
    FILE *f=fopen(stream,"rb");
    if (!f) return "IO";
    bool epub=!strcasecmp(strrchr(name,'.'),".epub");
    const char *error=epub ? epub_error(f,st.st_size) : valid_text(f) ? NULL : "INVALID";
    if (fclose(f)) return "IO";
    if (d!=app_publish_device()) return "MEDIA_GONE";
    if (error) return error;

    char base[RD_PATH],dir[RD_PATH],dest[RD_PATH],id[24];
    if (!path_join(base,d->sources.sd,"books") || !fs_ensure_dir(base,0700) ||
        !path_join(dir,base,"PicoNext") || !fs_ensure_dir(dir,0700) || !path_join(dest,dir,name)) return "IO";
    if (!lstat(dest,&st)) return "STALE";
    if (errno!=ENOENT) return io_error();
    snprintf(id,sizeof(id),"%016llx",(unsigned long long)rd_path_id(dest));
    cJSON *v=cJSON_CreateObject();
    if (!v || !cJSON_AddStringToObject(v,"bookId",id)) {
        cJSON_Delete(v);
        return "LIMIT";
    }
    if (!app_publish_device() || !app_move(stream,dest)) {
        cJSON_Delete(v);
        return app_publish_device() ? io_error() : "MEDIA_GONE";
    }
    *value=v;
    app_publish_changed();
    return NULL;
}
