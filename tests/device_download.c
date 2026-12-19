#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
typedef CC_SHA256_CTX psa_hash_operation_t;
#define SHA256_Init CC_SHA256_Init
#define SHA256_Update CC_SHA256_Update
#define SHA256_Final CC_SHA256_Final
#else
#include <openssl/sha.h>
typedef SHA256_CTX psa_hash_operation_t;
#endif
#define PSA_HASH_OPERATION_INIT {0}
#define psa_crypto_init() 0
#define psa_hash_setup(p,alg) (!SHA256_Init(p))
#define psa_hash_update(p,b,n) (!SHA256_Update(p,b,n))
#define psa_hash_finish(p,b,n,size) (*(size)=32,!SHA256_Final(b,p))
#define psa_hash_abort(p) ((void)0)

typedef struct { int timeout_ms; const uint8_t *cacert_buf; unsigned cacert_bytes; } esp_tls_cfg_t;
typedef FILE esp_tls_t;
static const char *fixture,*headers_text;
static int offline, position, missing, corrupt, interrupted, attempts, cuts, requests;
static char sent[512];
static esp_tls_t *esp_tls_init(void) { ++attempts; return fopen(fixture,"rb"); }
static int esp_tls_conn_new_sync(const char *name,int n,int port,const esp_tls_cfg_t *cfg,esp_tls_t *p)
{
    assert(port==443 && !strcmp(name,"raw.githubusercontent.com") && n==strlen(name));
    assert(cfg->cacert_buf && cfg->cacert_bytes==1391 && cfg->timeout_ms>0);
    position=requests=0;
    return !offline;
}
static int esp_tls_conn_write(esp_tls_t *p,const char *msg,int len)
{
    if (len>21) len=21;
    assert(requests+len<sizeof(sent));
    memcpy(sent+requests,msg,len);
    requests+=len;
    sent[requests]=0;
    return len;
}
static int board_cancel(void);
static int esp_tls_conn_read(esp_tls_t *p,void *data,size_t max)
{
    assert(strstr(sent,"GET /MindReset/read_pico_firmware/6a247cc94420b85c650b32a6b2c063a360070eee/"));
    assert(strstr(sent,"Accept-Encoding: identity\r\n"));
    int n=0;
    if (position<strlen(headers_text)) {
        if (cuts) max=cuts;
        size_t remain=strlen(headers_text)-position;
        n=remain<max ? remain : max;
        memcpy(data,headers_text+position,n);
        position+=n;
    }
    if (missing && ftell(p)>12345) return 0;
    int got=fread((unsigned char*)data+n,1,max-n,p);
    if (corrupt && got>10) ((unsigned char*)data)[n+5]^=1;
    if (interrupted && ftell(p)>50000) board_cancel();
    return got+n;
}
static void esp_tls_conn_destroy(esp_tls_t *p) { fclose(p); }
static int64_t esp_timer_get_time(void) { static int count; return ++count; }
#define xTaskCreate(fn,name,stack,arg,priority,handle) (fn(arg),1)
#define pdPASS 1
#define vTaskDelay(t) assert(!"unexpected wait")
#define vTaskDelete(t) ((void)0)
#include "download.inc"
static int board_cancel(void) { return board_font_download(2,NULL); }

int main(int argc,char **argv)
{
    fixture=argv[1];
    int progress;
    assert(argc==2 && board_font_download(3,NULL)==-1 && !attempts);
    const char *bad[]={
        "HTTP/1.1 302 Redirect\r\nContent-Length: 16320196\r\n\r\n",
        "HTTP/1.1 200 OK\r\nContent-Length: 16320195\r\n\r\n",
        "HTTP/1.1 200 OK\r\nContent-Length: 16320196\r\nContent-Length: 16320196\r\n\r\n",
        "HTTP/1.1 200 OK\r\nContent-Length: 16320196\r\nTransfer-Encoding: chunked\r\n\r\n",
        "HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Length: 16320196\r\n\r\n",
        "HTTP/1.1 200 OK\r\n\r\n"
    };
    for (unsigned i=0; i<sizeof(bad)/sizeof(*bad); ++i) {
        headers_text=bad[i];
        assert(board_font_download(1,NULL)==-1 && access(FONT,F_OK));
    }
    headers_text="HTTP/1.1 200 OK\r\nContent-Type: font/ttf\r\ncontent-length: 16320196\r\n\r\n";
    offline=1;
    assert(board_font_download(1,NULL)==-1);
    offline=0; missing=1;
    assert(board_font_download(1,NULL)==-1);
    missing=0; corrupt=1;
    assert(board_font_download(1,NULL)==-1);
    corrupt=0; interrupted=1;
    assert(board_font_download(1,NULL)==-2 && access(FONT,F_OK));
    interrupted=0;
    for (cuts=0; cuts<4; ++cuts) {
        assert(board_font_download(1,&progress)==1 && progress==100);
        int count=attempts;
        assert(board_font_download(3,&progress)==1 && progress==100);
        assert(board_font_download(1,NULL)==1 && attempts==count);
        assert(!unlink(FONT));
    }
    FILE *local=fopen(FONT,"wb");
    assert(local && fwrite("sample",1,6,local)==6 && !fclose(local));
    int count=attempts;
    assert(board_font_download(1,NULL)==-3 && board_font_download(3,NULL)==-3 && attempts==count);
    local=fopen(FONT,"rb");
    assert(local && fgetc(local)=='s' && !fclose(local));
    puts("download: fixture, TLS failure, length/status, boundaries, digest, cancel, no-overwrite OK");
}
