#include "app_account.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#ifdef ESP_PLATFORM
#include "nvs.h"
#include "psa/crypto.h"
#elif defined(__EMSCRIPTEN__)
#include "../web/crypto.h"
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

void app_erase(void *p,size_t n)
{
    volatile unsigned char *v=p;
    while (n--) *v++=0;
}

bool app_same_origin(const char *url,const char *other)
{
    if (!url || !other || strncmp(url,"https://",8) || strncmp(other,"https://",8)) return false;
    size_t n=strcspn(url+8,"/?");
    return n && n==strcspn(other+8,"/?") && !memcmp(url+8,other+8,n);
}

static bool hash(const void *data,size_t len,uint8_t out[32])
{
#ifdef ESP_PLATFORM
    size_t n=0;
    return psa_crypto_init()==PSA_SUCCESS &&
        psa_hash_compute(PSA_ALG_SHA_256,data,len,out,32,&n)==PSA_SUCCESS && n==32;
#elif defined(__EMSCRIPTEN__)
    return web_sha256(data,len,out);
#elif defined(__APPLE__)
    return CC_SHA256(data,(CC_LONG)len,out)!=NULL;
#else
    return SHA256(data,len,out)!=NULL;
#endif
}

typedef struct {
    uint8_t scope[32];
    AppCookies cookies;
} Entry;

typedef enum { READ, SAVE, CLEAR } Operation;

// NVS keys are short. Compare the entire scope before using or replacing a blob.
static bool storage(const uint8_t scope[32],AppCookies *cookies,Operation op)
{
    Entry entry={0};
    bool ok=false;
#ifdef ESP_PLATFORM
    char key[15];
    for (int i=0;i<7;++i) snprintf(key+2*i,3,"%02x",scope[i]);
    nvs_handle_t h;
    esp_err_t e=nvs_open("pico_sdk_auth",op==SAVE ? NVS_READWRITE : NVS_READONLY,&h);
    if (e==ESP_ERR_NVS_NOT_FOUND) return op!=SAVE;
    if (e!=ESP_OK) return false;
    size_t n=sizeof(entry);
    e=nvs_get_blob(h,key,&entry,&n);
    if (e==ESP_ERR_NVS_NOT_FOUND) {
        if (op!=SAVE) { ok=true; goto done; }
    } else if (e!=ESP_OK || n!=sizeof(entry) || memcmp(entry.scope,scope,32)) goto done;
    if (op==READ) {
        *cookies=entry.cookies;
        ok=true;
        goto done;
    }
    if (op==SAVE) {
        memcpy(entry.scope,scope,32);
        entry.cookies=*cookies;
        e=nvs_set_blob(h,key,&entry,sizeof(entry));
    } else {
        nvs_close(h);
        if (nvs_open("pico_sdk_auth",NVS_READWRITE,&h)!=ESP_OK) {
            app_erase(&entry,sizeof(entry));
            return false;
        }
        e=nvs_erase_key(h,key);
    }
    ok=e==ESP_OK && nvs_commit(h)==ESP_OK;
done:
    nvs_close(h);
#else
    // Host builds have no NVS. Never write test credentials to the card.
    static Entry slots[8];
    Entry *slot=NULL;
    for (size_t i=0;i<sizeof(slots)/sizeof(*slots);++i) {
        if (!*slots[i].cookies.secret) slot=slots+i;
        else if (!memcmp(slots[i].scope,scope,32)) {
            slot=slots+i;
            entry=*slot;
            break;
        }
    }
    ok=slot || op!=SAVE;
    if (op==READ) *cookies=entry.cookies;
    if (op==CLEAR && slot) app_erase(slot,sizeof(*slot));
    if (op==SAVE && slot) {
        memcpy(slot->scope,scope,32);
        slot->cookies=*cookies;
    }
#endif
    app_erase(&entry,sizeof(entry));
    return ok;
}

#define CHARS "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"
static bool name(const char *p,size_t cap)
{
    return p && *p && strnlen(p,cap)<cap && p[strspn(p,CHARS)]==0;
}

static bool valid(const AppCookies *c)
{
    if (!name(c->id_name,sizeof(c->id_name)) || !name(c->secret_name,sizeof(c->secret_name)) ||
        !strcmp(c->id_name,c->secret_name) || !name(c->id,sizeof(c->id)) ||
        !*c->secret || strnlen(c->secret,sizeof(c->secret))==sizeof(c->secret)) return false;
    return !c->secret[strspn(c->secret,CHARS ".+=%/~!:$*")];
}

static bool identify(AppAccount *a)
{
    uint8_t data[32+sizeof(a->cookies.id)]={0};
    memcpy(data,a->scope,32);
    memcpy(data+32,a->cookies.id,strlen(a->cookies.id));
    return hash(data,sizeof(data),a->identity);
}

bool app_account_open(AppAccount *a,const Manifest *m,const char *origin)
{
    app_erase(a,sizeof(*a));
    if (!(m->permissions&SDK_ACCOUNT) || !manifest_allows_url(m,origin) ||
        strlen(origin)>=sizeof(a->origin) || strpbrk(origin+8,"/?")) return false;
    struct { uint8_t digest[32]; char id[96],origin[96]; } binding={0};
    memcpy(binding.digest,m->digest,32);
    strcpy(binding.id,m->id);
    strcpy(binding.origin,origin);
    if (!hash(&binding,sizeof(binding),a->scope) || !storage(a->scope,&a->cookies,READ)) return false;
    strcpy(a->origin,origin);
    return !*a->cookies.secret || (valid(&a->cookies) && identify(a));
}

bool app_account_clear(AppAccount *a)
{
    if (!storage(a->scope,NULL,CLEAR)) return false;
    app_erase(a,sizeof(*a));
    return true;
}

#define field cJSON_GetObjectItemCaseSensitive
static bool mapping(const cJSON *obj,const char *key,char *dest,size_t cap)
{
    const char *p=cJSON_GetStringValue(field(obj,key));
    if (!name(p,cap)) return false;
    strcpy(dest,p);
    return true;
}

bool app_login_init(AppLogin *p,const cJSON *m)
{
    app_erase(p,sizeof(*p));
    AppCookies *c=&p->cookies;
    return cJSON_IsObject(m) &&
        mapping(m,"idCookie",c->id_name,sizeof(c->id_name)) &&
        mapping(m,"secretCookie",c->secret_name,sizeof(c->secret_name)) &&
        mapping(m,"idField",p->id_field,sizeof(p->id_field)) &&
        mapping(m,"secretField",p->secret_field,sizeof(p->secret_field)) &&
        strcmp(c->id_name,c->secret_name) && strcmp(p->id_field,p->secret_field);
}

void app_login_header(AppLogin *p,const char *header)
{
    AppCookies *c=&p->cookies;
    const char *eq=strchr(header,'=');
    if (!eq) return;
    size_t n=eq-header;
    bool id=n==strlen(c->id_name) && !memcmp(header,c->id_name,n);
    if (!id && (n!=strlen(c->secret_name) || memcmp(header,c->secret_name,n))) return;
    char *out=id ? c->id : c->secret;
    size_t len=strcspn(++eq,";");
    if (*out || len>=(id ? sizeof(c->id) : sizeof(c->secret))) p->invalid=true;
    else {
        memcpy(out,eq,len);
        out[len]=0;
    }
}

const char *app_account_login(AppAccount *a,AppLogin *p,const cJSON *body,bool *persisted)
{
    *persisted=false;
    if (p->invalid || (body && !cJSON_IsObject(body))) return "INVALID";
    const cJSON *data=field(body,"data");
    if (cJSON_IsFalse(field(body,"succeed")) || cJSON_IsFalse(field(data,"succeed"))) return NULL;
    AppCookies *c=&p->cookies;
    if (!*c->id || !*c->secret) {
        const cJSON *fields=field(data,p->id_field) ? data : body;
        const cJSON *id=field(fields,p->id_field);
        const char *v=cJSON_GetStringValue(id);
        const char *secret=cJSON_GetStringValue(field(fields,p->secret_field));
        if (!secret || !id) return NULL;
        if (v && strlen(v)<sizeof(c->id)) strcpy(c->id,v);
        else if (cJSON_IsNumber(id) && id->valuedouble>0 && id->valuedouble<=9007199254740991.0 &&
                 (double)(uint64_t)id->valuedouble==id->valuedouble)
            snprintf(c->id,sizeof(c->id),"%llu",(unsigned long long)id->valuedouble);
        else return "INVALID";
        if (strlen(secret)>=sizeof(c->secret)) return "LIMIT";
        strcpy(c->secret,secret);
    }
    if (!valid(c)) return "INVALID";
    a->cookies=*c;
    if (!identify(a)) {
        app_erase(&a->cookies,sizeof(a->cookies));
        return "IO";
    }
    *persisted=storage(a->scope,c,SAVE);
    return NULL;
}

// A session echo or a credential-bearing JSON document is never app data.
bool app_account_sensitive(const AppAccount *a,const char *text)
{
    if (a && *a->cookies.secret && (strstr(text,a->cookies.secret) ||
        strstr(text,a->cookies.secret_name))) return true;
    const char *fields[]={"accessToken","refreshToken","access_token","refresh_token",
                          "Set-Cookie:","Authorization: Bearer"};
    for (size_t i=0;i<sizeof(fields)/sizeof(*fields);++i)
        if (strstr(text,fields[i])) return true;
    return false;
}
