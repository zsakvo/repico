// One foreground transfer. The UI owns job until the worker publishes its result.
#include "app_https.h"
#include "app_field.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#if defined(ESP_PLATFORM) && CONFIG_MBEDTLS_CERTIFICATE_BUNDLE && CONFIG_MBEDTLS_HAVE_TIME_DATE
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_tls_errors.h"
#include "mbedtls/x509.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>


enum { URL_MAX=4096, CHUNK=8192, WEB_STACK=12288, RADIO_MARGIN=12288 };
#define INTERNAL_RAM (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

static void *web_buffer(size_t n)
{
    return heap_caps_malloc(n,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

typedef struct {
    const Manifest *manifest;
    int status, failure;
    int64_t deadline;
    size_t limit, length, kept;
    const char *field;
    atomic_uint completed, total;
    char url[URL_MAX+1], location[URL_MAX+1];
    char *output,*post,*referer;
    const AppAccount *account;
    AppLogin *login;
    uint8_t *body;
    bool invalid, waiting, sync_attempted,propfind;
} Request;

static Request *job;
static AppClockSync sync_clock;
static void *clock_ctx;

void app_https_clock(AppClockSync sync,void *context)
{
    sync_clock=sync;
    clock_ctx=context;
}

static bool clock_valid(void)
{
    time_t utc=time(NULL);
    return utc>=1704067200 && utc<=4102444799LL;
}

static atomic_int state=-1, active_fd=-1;
static atomic_bool cancel;

static esp_err_t header(esp_http_client_event_t *event)
{
    if (event->event_id!=HTTP_EVENT_ON_HEADER) return ESP_OK;
    Request *r=event->user_data;
    const char *key=event->header_key, *value=event->header_value;
    if (!strcasecmp(key,"Set-Cookie") && r->login) {
        app_login_header(r->login,value);
    } else if (!strcasecmp(key,"Location")) {
        size_t n=strlen(value);
        size_t origin=strcspn(r->url+8,"/?")+8;
        if (r->location[0] || n>URL_MAX) r->invalid=true;
        else if (value[0]!='/') strcpy(r->location,value);
        else if (value[1]=='/' || n+origin>URL_MAX) r->invalid=true;
        else {
            memcpy(r->location,r->url,origin);
            strcpy(r->location+origin,value);
        }
    } else if (!strcasecmp(key,"Content-Encoding") && strcasecmp(value,"identity"))
        r->invalid=true;
    return ESP_OK;
}

static bool active(const Request *r)
{
    return !cancel && esp_timer_get_time()<r->deadline;
}

// Closing the socket is always the worker's responsibility. A cancelling UI can
// interrupt blocking reads via shutdown while the descriptor is pinned.
static void interrupt(void)
{
    cancel=true;
    int fd=active_fd;
    if (fd>=0 && atomic_compare_exchange_strong(&active_fd,&fd,-2)) {
        shutdown(fd,SHUT_RDWR);
        active_fd=fd;
    }
}

static bool failed(Request *r,int reason)
{
    r->failure=reason;
    return false;
}


static bool contains(const uint8_t *p,size_t n,const char *value)
{
    size_t len=strlen(value);
    if (!len) return false;
    while (n>=len) {
        const uint8_t *hit=memchr(p,*value,n-len+1);
        if (!hit) break;
        if (!memcmp(hit,value,len)) return true;
        n-=hit+1-p;
        p=hit+1;
    }
    return false;
}

// Keep an overlap between reads. A split token must not survive in an
// authenticated download that may subsequently become a public book.
static bool credential_echo(const Request *r,const uint8_t *p,size_t n)
{
    if (r->account && contains(p,n,r->account->cookies.secret)) return true;
    return contains(p,n,"\"accessToken\"") || contains(p,n,"\"access_token\"") ||
           contains(p,n,"\"refreshToken\"") || contains(p,n,"\"refresh_token\"");
}

static bool receive(Request *r,esp_http_client_handle_t client,int file,uint8_t *block)
{
    int64_t size=esp_http_client_fetch_headers(client);
    r->status=esp_http_client_get_status_code(client);
    if (size<0) return failed(r,size==-ESP_ERR_HTTP_EAGAIN ? WEB_TIMEOUT : WEB_NETWORK);
    if (r->status<200 || r->status>=300) return failed(r,WEB_STATUS);
    if (r->invalid || r->status==206) return failed(r,WEB_FORMAT);
    if ((uint64_t)size>r->limit) return failed(r,WEB_LIMIT);
    r->total=(unsigned)size;
    if (file<0) {
        if (size) r->limit=(size_t)size;
        r->body=web_buffer((r->field ? FIELD_WINDOW : r->limit)+1);
        if (!r->body) return failed(r,WEB_MEMORY);
    }
    size_t tail=0;
    while (active(r)) {
        int n=esp_http_client_read(client,(char *)block+tail,CHUNK);
        if (n<0 || !active(r)) return failed(r,n==-ESP_ERR_HTTP_EAGAIN ? WEB_TIMEOUT : WEB_NETWORK);
        if ((size_t)n>r->limit-r->length) return failed(r,WEB_LIMIT);
        if (!n) {
            if (tail && write(file,block,tail)!=(ssize_t)tail)
                return failed(r,errno==ENOSPC ? WEB_SPACE : WEB_STORAGE);
            if (r->body) r->body[r->field ? r->kept : r->length]=0;
            return (!size || r->length==(size_t)size) && esp_http_client_is_complete_data_received(client);
        }
        if (r->field) {
            if (!field_feed(r->body,&r->kept,r->field,block,n)) return failed(r,WEB_FORMAT);
        } else if (file<0) memcpy(r->body+r->length,block,n);
        else {
            if (credential_echo(r,block,tail+n)) return failed(r,WEB_DENIED);
            // Defer writing the trailing bytes until any split secret can be detected.
            size_t keep=tail+n<ACCOUNT_SECRET ? tail+n : ACCOUNT_SECRET;
            size_t ready=tail+n-keep;
            if (ready && write(file,block,ready)!=(ssize_t)ready)
                return failed(r,errno==ENOSPC ? WEB_SPACE : WEB_STORAGE);
            memmove(block,block+ready,keep);
            tail=keep;
        }
        r->length+=n;
        r->completed=(unsigned)r->length;
    }
    return false;
}

static bool connect_failed(Request *r,esp_http_client_handle_t client)
{
    int code=0,flags=0;
    esp_err_t err=esp_http_client_get_and_clear_last_tls_error(client,&code,&flags);
    if (flags && !(flags & ~(MBEDTLS_X509_BADCERT_FUTURE|MBEDTLS_X509_BADCERT_EXPIRED)))
        return failed(r,WEB_CLOCK);
    if (err==ESP_ERR_ESP_TLS_CONNECTION_TIMEOUT || code==ESP_TLS_ERR_SSL_TIMEOUT)
        return failed(r,WEB_TIMEOUT);
    return failed(r,code || flags ? WEB_TLS : WEB_NETWORK);
}

static bool fetch(Request *r,esp_http_client_handle_t client,int file,uint8_t *block)
{
    if (esp_http_client_set_header(client,"Accept-Encoding","identity") ||
        esp_http_client_set_header(client,"Connection","close")) return false;

    if (r->referer && esp_http_client_set_header(client,"Referer",r->referer)) return false;
    if (r->account && !r->login) {
        const AppCookies *c=&r->account->cookies;
        char cookies[ACCOUNT_SECRET+160];
        snprintf(cookies,sizeof(cookies),"%s=%s; %s=%s",c->id_name,c->id,c->secret_name,c->secret);
        int err=esp_http_client_set_header(client,"Cookie",cookies);
        app_erase(cookies,sizeof(cookies));
        if (err) return false;
    }
    int bytes=r->post ? strlen(r->post) : 0;
    if (r->propfind && esp_http_client_set_header(client,"Depth","1")) return false;
    const char *type=r->propfind ? "application/xml; charset=utf-8" : "application/json";
    if (bytes && (esp_http_client_set_header(client,"Content-Type",type) ||
        (r->account && esp_http_client_set_header(client,"Origin",r->account->origin)))) return false;
    if (esp_http_client_open(client,bytes)!=ESP_OK) return connect_failed(r,client);
    active_fd=esp_http_client_get_socket(client);
    for (int sent=0;sent<bytes;) {
        if (!active(r)) return false;
        int n=esp_http_client_write(client,r->post+sent,bytes-sent);
        if (n<=0) return false;
        sent+=n;
    }
    return active(r) && receive(r,client,file,block);
}

static bool transfer(Request *r,int file,uint8_t *block)
{
    for (int i=0;i<=4 && active(r);++i) {
        // Rebuild the TLS client for every hop. No cookies or auth are forwarded.
        if (!manifest_allows_url(r->manifest,r->url) ||
            (r->account && !app_same_origin(r->account->origin,r->url))) return failed(r,WEB_DENIED);
        esp_http_client_config_t config={
            .url=r->url, .user_data=r, .event_handler=header,
            .method=r->propfind ? HTTP_METHOD_PROPFIND : r->post ? HTTP_METHOD_POST : HTTP_METHOD_GET,
            .disable_auto_redirect=true, .max_authorization_retries=-1,
            .crt_bundle_attach=esp_crt_bundle_attach, .timeout_ms=12000,
            .buffer_size=CHUNK, .buffer_size_tx=URL_MAX+2048,
            .user_agent="PicoReader/1.0"
        };
        esp_http_client_handle_t client=esp_http_client_init(&config);
        if (!client) return failed(r,WEB_MEMORY);
        r->location[0]=0;
        r->status=0;
        r->failure=WEB_NETWORK;
        bool ok=fetch(r,client,file,block);
        int fd;
        do {
            fd=active_fd;
            if (fd==-2) vTaskDelay(1);
        } while (fd==-2 || !atomic_compare_exchange_strong(&active_fd,&fd,-1));
        esp_http_client_cleanup(client);
        if (ok) return true;
        if (r->invalid || (r->status!=301 && r->status!=302 && r->status!=303 &&
                           r->status!=307 && r->status!=308)) break;

        if (r->failure!=WEB_STATUS || !r->location[0]) break;
        if (r->post || r->account) return failed(r,WEB_DENIED);
        free(r->referer);
        r->referer=NULL;
        strcpy(r->url,r->location);
    }
    return false;
}

static bool absent(const char *path)
{
    struct stat st;
    return stat(path,&st)<0 && errno==ENOENT;
}

static void worker(void *arg)
{
    Request *r=arg;
    // Do not disable certificate checks or silently change the PMU clock.
    bool valid_clock=clock_valid();
    uint8_t *block=valid_clock ? web_buffer(CHUNK+ACCOUNT_SECRET) : NULL;
    r->failure=!valid_clock ? WEB_CLOCK : block ? WEB_STORAGE : WEB_MEMORY;
    char tmp[536];
    int fd=-1;
    if (block && active(r) && r->output && absent(r->output)) {
        int dir_len=strrchr(r->output,'/')-r->output;
        snprintf(tmp,sizeof(tmp),"%.*s/.app-%08x.tmp",dir_len,r->output,(unsigned)esp_timer_get_time());
        fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL,0600);
    }
    bool ok=block && (!r->output || fd>=0) && transfer(r,fd,block);
    if (fd>=0) {
        if (ok) r->failure=WEB_STORAGE;
        if (!active(r) || (ok && fsync(fd))) ok=false;
        if (close(fd)) ok=false;
        // The IDF FAT adapter rejects a destination already present at rename.
        if (!ok || !active(r) || !absent(r->output) || rename(tmp,r->output)) {
            unlink(tmp);
            ok=false;
        }

    }
    if (block) app_erase(block,CHUNK+ACCOUNT_SECRET);
    free(block);
    if (esp_timer_get_time()>=r->deadline) r->failure=WEB_TIMEOUT;
    if (!ok && !cancel)
        ESP_LOGW("app-web","request failed, reason=%d status=%d",r->failure,r->status);
    if (ok) ESP_LOGI("app-web","%s bytes=%u internal=%u low=%u",
        r->output ? "file" : "response",(unsigned)r->length,
        (unsigned)heap_caps_get_free_size(INTERNAL_RAM),
        (unsigned)heap_caps_get_minimum_free_size(INTERNAL_RAM));
    state=ok && !cancel ? 1 : r->failure;
    vTaskDelete(NULL);
}

bool app_https_online(void)
{
    // esp_netif_get_handle_from_ifkey uses lwIP IPC even before esp_netif_init.
    // Cold boot with Wi-Fi disabled must return offline without entering it.
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap)!=ESP_OK) return false;
    esp_netif_t *sta=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    return sta && esp_netif_is_netif_up(sta) && esp_netif_get_ip_info(sta,&ip)==ESP_OK && ip.ip.addr;
}

static void dispatch(Request *r)
{
    r->waiting=false;
    state=0;
    // Wi-Fi allocates internal-only timers on modem wake, even mid-request.
    if (heap_caps_get_free_size(INTERNAL_RAM)<WEB_STACK+RADIO_MARGIN ||
        xTaskCreate(worker,"app-web",WEB_STACK,r,2,NULL)!=pdPASS) state=WEB_MEMORY;
}


int app_https_request(const Manifest *manifest,const char *url,const char *output,const AppRequest *o)
{
    if (job) return WEB_BUSY;
    if (!url || strlen(url)>URL_MAX || !manifest_allows_url(manifest,url)) return WEB_DENIED;
    if (o->account && (!(manifest->permissions&SDK_ACCOUNT) ||
        !app_same_origin(o->account->origin,url) || (!o->login && !*o->account->cookies.secret)))
        return WEB_DENIED;
    if (o->login && (!o->account || output)) return WEB_DENIED;
    if (o->field && (!o->account || o->login || output || strlen(o->field)<3 ||
                     strlen(o->field)>50)) return WEB_DENIED;
    if (o->propfind && (o->login || o->body || output || o->account || o->referer)) return WEB_DENIED;
    if (o->referer) {
        if (!manifest_allows_url(manifest,o->referer) || strlen(o->referer)>1024) return WEB_DENIED;
        if (!app_same_origin(url,o->referer) && (o->account || o->body ||
            strcmp(o->referer+8+strcspn(o->referer+8,"/?"),"/"))) return WEB_DENIED;
    }
    if (!app_https_online()) return WEB_NETWORK;
    Request *r=calloc(1,sizeof(*r));
    if (!r) return WEB_MEMORY;
    r->account=o->account;
    r->field=o->field;
    r->login=o->login;
    r->propfind=o->propfind;
    const char *body=o->propfind ?
        "<d:propfind xmlns:d=\"DAV:\"><d:prop><d:displayname/><d:resourcetype/>"
        "<d:getcontenttype/><d:getcontentlength/></d:prop></d:propfind>" : o->body;
    if ((output && !(r->output=strdup(output))) ||
        (o->referer && !(r->referer=strdup(o->referer))) ||
        (body && !(r->post=strdup(body)))) {
        free(r->output);
        free(r->referer);
        free(r);
        return WEB_MEMORY;
    }
    atomic_init(&r->total,0);
    atomic_init(&r->completed,0);
    job=r;
    r->manifest=manifest;
    r->limit=output ? WEB_STREAM_LIMIT : o->login ? WEB_JSON_LIMIT :
        o->field ? FIELD_WIRE_LIMIT : o->account ? WEB_SESSION_LIMIT :
        o->json ? WEB_JSON_LIMIT : WEB_TEXT_LIMIT;
    r->deadline=esp_timer_get_time()+(output ? 300000000 : 45000000);
    strcpy(r->url,url);
    cancel=false;
    state=0;
    bool no_clock=!clock_valid();
    r->waiting=sync_clock && sync_clock(clock_ctx,no_clock);
    r->sync_attempted=r->waiting || no_clock;
    if (!r->waiting) dispatch(r);
    return 0;
}

int app_https_poll(const uint8_t **data,size_t *length,int *status)
{
    // Only the UI task owns SNTP, PMU commands and setting the system clock.
    // Retry once after a certificate date error, before any HTTP data is sent.
    int result=state;
    if (job && result==WEB_CLOCK && !job->sync_attempted && active(job) && sync_clock) {
        job->sync_attempted=true;
        job->waiting=sync_clock(clock_ctx,true);
        if (job->waiting) state=0;
    }
    if (job && job->waiting) {
        if (!active(job)) state=WEB_TIMEOUT;
        else if (!sync_clock || !sync_clock(clock_ctx,false)) dispatch(job);
        result=state;
    }
    if (data) *data=result>0 ? job->body : NULL;
    if (length) *length=result>0 ? (job->field ? job->kept : job->length) : 0;
    if (status) *status=result && job ? job->status : 0;
    if (!result && !active(job)) interrupt();
    return result;
}

size_t app_https_progress(size_t *total)
{
    // Read only published counters while the worker owns all other fields.
    size_t completed=job ? job->completed : 0;
    *total=job ? job->total : 0;
    return completed;
}

void app_https_release(void)
{
    if (!job) return;
    if (job->waiting) state=-1;
    while (!state) {
        interrupt();
        vTaskDelay(1);
    }

    if (job->body) app_erase(job->body,job->field ? FIELD_WINDOW+1 : job->length);
    if (job->post) app_erase(job->post,strlen(job->post));
    free(job->post);
    free(job->referer);
    free(job->body);
    free(job->output);
    app_erase(job,sizeof(*job));
    free(job);
    job=NULL;
    state=-1;
}
#else
// Missing radio or TLS trust configuration. Never downgrade verification.
bool app_https_online(void) { return false; }
void app_https_clock(AppClockSync sync,void *context)
{
    (void)sync;
    (void)context;
}
int app_https_request(const Manifest *manifest,const char *url,const char *output,const AppRequest *o)
{
    (void)o;
    (void)manifest;
    (void)url;
    (void)output;
    return WEB_NETWORK;
}
int app_https_poll(const uint8_t **data,size_t *length,int *status)
{
    (void)data;
    (void)length;
    (void)status;
    return WEB_NETWORK;
}
size_t app_https_progress(size_t *total)
{
    *total=0;
    return 0;
}
void app_https_release(void) {}
#endif

int app_https_start(const Manifest *manifest,const char *url,const char *output)
{
    return app_https_request(manifest,url,output,&(AppRequest){0});
}
