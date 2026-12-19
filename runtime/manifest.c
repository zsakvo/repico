#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L
#endif
#include "manifest.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#ifdef ESP_PLATFORM
#include "psa/crypto.h"
#define lstat stat
#elif defined(__EMSCRIPTEN__)
#include "../web/crypto.h"
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

// Only the foreground launcher issues/consumes this one-shot ticket. The catalog
// worker parses metadata but never grants access.
static struct { unsigned char digest[32]; unsigned permissions; bool active; } ticket;
static const char *const names[]={
    "network","cover.write","font.install","library.read","account","book.import","font.manage","reading.read","dictionary.read","standby.write"
};
static bool digest(const void *p,size_t n,unsigned char out[32])
{
#ifdef ESP_PLATFORM
    size_t len=0;
    return !psa_crypto_init() && !psa_hash_compute(PSA_ALG_SHA_256,p,n,out,32,&len) && len==32;
#elif defined(__EMSCRIPTEN__)
    return web_sha256(p,n,out);
#elif defined(__APPLE__)
    return CC_SHA256(p,(CC_LONG)n,out)!=NULL;
#else
    return SHA256(p,n,out)!=NULL;
#endif
}

static int read_file(const char *path,size_t max,char **data)
{
    struct stat st;
    if (lstat(path,&st) || !S_ISREG(st.st_mode) || st.st_size<=0) return RD_IO;
#ifndef ESP_PLATFORM
    if (st.st_nlink!=1) return RD_FORMAT;
#endif
    if (st.st_size>(off_t)max) return RD_LIMIT;
    size_t n=(size_t)st.st_size;
    char *p=malloc(n+1);
    if (!p) return RD_MEMORY;
    FILE *f=fopen(path,"rb");
    bool ok=f && fread(p,1,n,f)==n && fgetc(f)==EOF && !ferror(f) && !memchr(p,0,n);
    if (f && fclose(f)) ok=false;
    if (!ok) {free(p); return RD_IO;}
    p[n]=0;
    *data=p;
    return RD_OK;
}

static bool letters(char c) { return c>='a' && c<='z'; }
static bool digit(char c) { return c>='0' && c<='9'; }

static bool labels(const char *s,bool id)
{
    unsigned parts=0;
    do {
        const char *start=s;
        if (!letters(*s) && (id || !digit(*s))) return false;
        while (letters(*s) || digit(*s) || *s=='-') ++s;
        if (s-start>63 || s[-1]=='-') return false;
        ++parts;
        if (!*s) return parts>=2 && letters(*start);
    } while (*s++=='.');
    return false;
}

bool manifest_id(const char *id)
{
    return id && strlen(id)<=48 && labels(id,true);
}

static bool origin(const char *s)
{
    if (strncmp(s,"https://",8) || strlen(s)>=96) return false;
    char host[96];
    strcpy(host,s+8);
    char *port=strchr(host,':');
    if (port) {
        *port++=0;
        if (!digit(*port) || *port=='0' || strlen(port)>5 ||
            strspn(port,"0123456789")!=strlen(port) || atoi(port)>65535) return false;
    }
    return labels(host,false);
}

bool manifest_allows_url(const Manifest *m,const char *url)
{
    if (!m || !(m->permissions&SDK_NETWORK) || !url || strncmp(url,"https://",8)) return false;
    for (const unsigned char *p=(const unsigned char *)url; *p; ++p)
        if (*p<=32 || *p>=127 || *p=='\\' || *p=='#') return false;
    size_t n=8+strcspn(url+8,"/?");
    for (unsigned i=0;i<m->origin_count;++i)
        if (strlen(m->origins[i])==n && !memcmp(url,m->origins[i],n)) return true;
    return false;
}

// Bound nesting before cJSON's recursive parser runs on a small task stack.
static bool shallow(const char *p)
{
    unsigned depth=0;
    bool quoted=false;
    for (; *p; ++p) {
        if (*p=='"') quoted=!quoted;
        else if (quoted && *p=='\\') {
            if (!p[1] || !strncmp(p+1,"u0000",5)) return false;
            ++p;
        } else if (!quoted && (*p=='{' || *p=='[')) {
            if (++depth>3) return false;
        } else if (!quoted && (*p=='}' || *p==']')) {
            if (!depth--) return false;
        }
    }
    return !quoted && !depth;
}

static bool keys(const cJSON *obj,const char *const *allowed)
{
    unsigned seen=0;
    if (!cJSON_IsObject(obj)) return false;
    const cJSON *p;
    cJSON_ArrayForEach(p,obj) {
        unsigned i=0;
        while (allowed[i] && strcmp(p->string,allowed[i])) ++i;
        if (!allowed[i] || (seen & (1u<<i))) return false;
        seen|=1u<<i;
    }
    return true;
}

#define get cJSON_GetObjectItemCaseSensitive
static bool string_field(const cJSON *obj,const char *name,char *out,size_t n)
{
    const char *s=cJSON_GetStringValue(get(obj,name));
    if (!s || !*s || strlen(s)>=n) return false;
    for (const unsigned char *p=(const unsigned char *)s; *p; ++p)
        if (*p<32 || *p==127) return false;
    strcpy(out,s);
    return true;
}

static bool permissions(const cJSON *items,unsigned *bits)
{
    if (!cJSON_IsArray(items)) return false;
    const cJSON *p;
    cJSON_ArrayForEach(p,items) {
        if (!cJSON_IsString(p)) return false;
        unsigned bit=0;
        for (unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i)
            if (!strcmp(names[i],p->valuestring)) bit=1u<<i;
        if (!bit || (*bits & bit)) return false;
        *bits|=bit;
    }
    return true;
}

static bool decode(Manifest *m,const cJSON *root,const char *id)
{
    static const char *const top[]={"sdk","version","id","name","icon","detail","permissions","origins",NULL};
    static const char *const grants[]={"required","optional",NULL};
    if (!keys(root,top) || cJSON_GetNumberValue(get(root,"sdk"))!=1 ||
        !string_field(root,"id",m->id,sizeof(m->id)) || !manifest_id(m->id) || strcmp(id,m->id) ||
        !string_field(root,"name",m->name,sizeof(m->name)) ||
        !string_field(root,"version",m->version,sizeof(m->version))) return false;
    const char *v=m->version;
    for (int i=0;i<3;++i) {
        size_t n=strspn(v,"0123456789");
        if (!n || (n>1 && *v=='0')) return false;
        v+=n;
        if (*v!=(i<2 ? '.' : 0)) return false;
        ++v;
    }
    strcpy(m->icon,"apps");
    strcpy(m->detail,"存储卡应用");
    if (get(root,"icon") && (!string_field(root,"icon",m->icon,sizeof(m->icon)) ||
        strspn(m->icon,"abcdefghijklmnopqrstuvwxyz0123456789_")!=strlen(m->icon))) return false;
    if (get(root,"detail") && !string_field(root,"detail",m->detail,sizeof(m->detail))) return false;
    const cJSON *perms=get(root,"permissions");
    if (!keys(perms,grants) || !permissions(get(perms,"required"),&m->permissions)) return false;
    m->required=m->permissions;
    if (!permissions(get(perms,"optional"),&m->permissions)) return false;
    const cJSON *origins=get(root,"origins"),*p;
    if (!cJSON_IsArray(origins)) return false;
    cJSON_ArrayForEach(p,origins) {
        if (m->origin_count>=SDK_ORIGINS || !cJSON_IsString(p) || !origin(p->valuestring)) return false;
        for (unsigned i=0;i<m->origin_count;++i)
            if (!strcmp(m->origins[i],p->valuestring)) return false;
        strcpy(m->origins[m->origin_count++],p->valuestring);
    }
    m->owns_keys=true;
    m->kb=(m->permissions & SDK_ACCOUNT) ? 2560 : (m->permissions & SDK_NETWORK) ? 1536 : 512;
    return !!(m->permissions & SDK_NETWORK)==!!m->origin_count;
}
#undef get

int manifest_read(const char *path,Manifest *m)
{
    if (!path || !m || strlen(path)>=RD_PATH-90 || strchr(path,'\\') ||
        strstr(path,"/../") || !strncmp(path,"../",3) || strstr(path,"/./")) return RD_RANGE;
    const char *end=strrchr(path,'/');
    if (!end || strcmp(end+1,"manifest.json")) return RD_FORMAT;
    memset(m,0,sizeof(*m));
    memcpy(m->dir,path,(size_t)(end-path));
    const char *id=strrchr(m->dir,'/');
    id=id ? id+1 : m->dir;
    struct stat st;
    if (!manifest_id(id) || lstat(m->dir,&st) || !S_ISDIR(st.st_mode)) return RD_FORMAT;
    char *data=NULL;
    int err=read_file(path,8192,&data);
    if (err) return err;
    cJSON *root=shallow(data) ? cJSON_ParseWithOpts(data,NULL,1) : NULL;
    if (!root || !decode(m,root,id)) err=RD_FORMAT;
    else if (!digest(data,strlen(data),m->digest)) err=RD_IO;
    cJSON_Delete(root);
    free(data);
    return err;
}

int script_info(const char *path,char out[96])
{
    if (!out) return RD_RANGE;
    *out=0;
    Manifest *m=malloc(sizeof(*m));
    if (!m) return RD_MEMORY;
    int err=manifest_read(path,m);
    if (!err) strcpy(out,m->name);
    free(m);
    return err;
}

static bool bind_source(Manifest *m,const char *js)
{
    unsigned char pair[64];
    memcpy(pair,m->digest,32);
    return js && *js && digest(js,strlen(js),pair+32) && digest(pair,sizeof(pair),m->digest);
}

int manifest_prepare(const char *path,Manifest *m)
{
    int err=manifest_read(path,m);
    if (err || !m->permissions) return err;
    char entry[RD_PATH],*js=NULL;
    strcpy(entry,m->dir);
    strcat(entry,"/main.js");
    err=read_file(entry,192*1024,&js);
    if (!err && !bind_source(m,js)) err=RD_IO;
    free(js);
    return err;
}

void manifest_revoke(void) { memset(&ticket,0,sizeof(ticket)); }

int manifest_grant(const Manifest *m,unsigned bits)
{
    manifest_revoke();
    if (!m || (bits & ~SDK_AVAILABLE) || (bits & ~m->permissions) || (m->required & ~bits)) return RD_CANCEL;
    if (!m->permissions) return RD_OK; // No approval prompt or ticket for offline packages.
    memcpy(ticket.digest,m->digest,sizeof(ticket.digest));
    ticket.permissions=bits;
    ticket.active=true;
    return RD_OK;
}

int manifest_authorize(Manifest *m,const char *js)
{
    if (!bind_source(m,js)) {
        manifest_revoke();
        return RD_FORMAT;
    }
    bool changed=ticket.active && memcmp(m->digest,ticket.digest,sizeof(ticket.digest));
    unsigned granted=ticket.permissions;
    manifest_revoke();
    if (changed || (m->required & ~granted)) return RD_CANCEL;
    m->permissions &= granted;
    if (!(m->permissions & SDK_NETWORK)) m->origin_count=0;

    // An unsigned, modified package cannot inherit data from a different build.
    if (strlen(m->dir)>=RD_PATH-90) return RD_RANGE;
    strcpy(m->storage,m->dir);
    strcat(m->storage,"/.sdk-");
    size_t off=strlen(m->storage);
    for (unsigned i=0;i<16;i++) {
        static const char hex[]="0123456789abcdef";
        m->storage[off++]=hex[m->digest[i]>>4];
        m->storage[off++]=hex[m->digest[i]&15];
    }
    m->storage[off]=0;
    struct stat st;
    if (mkdir(m->storage,0700) && errno!=EEXIST) return RD_IO;
    if (lstat(m->storage,&st) || !S_ISDIR(st.st_mode)) return RD_IO;
    return RD_OK;
}
