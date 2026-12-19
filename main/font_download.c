// Pinned resource only. The UI grants exclusive card access until the worker returns.
#include "esp_tls.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "psa/crypto.h"
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define HOST "raw.githubusercontent.com"
#define FILE_PATH "/MindReset/read_pico_firmware/6a247cc94420b85c650b32a6b2c063a360070eee/sdcard/fonts/ChillDuanSansVF.ttf"
#define DIR "/sdcard/fonts"
#define FONT DIR "/ChillDuanSansVF.ttf"
#define LICENSE DIR "/ChillDuanSansVF-OFL.txt"
#define PART DIR "/.pn-font-"
enum { SIZE=16320196, BLOCK=8192 };
static const uint8_t digest[32]={
    0x96,0x62,0x86,0xfc,0x44,0x90,0x7d,0x41,0x23,0x52,0x8e,0x1e,0xfb,0x98,0xc0,0x8e,
    0x51,0xff,0xf0,0x13,0xcd,0x08,0x31,0x40,0xfd,0xad,0x1b,0xf6,0xb5,0x93,0x55,0x5c
};
extern const uint8_t ca[] asm("_binary_isrg_x1_der_start");
extern const uint8_t ca_end[] asm("_binary_isrg_x1_der_end");
extern const uint8_t ofl[] asm("_binary_OFL_txt_start");
extern const uint8_t ofl_end[] asm("_binary_OFL_txt_end");

static atomic_int state=-1, percent, cancel;
static bool verify_only;

static bool headers(char *text)
{
    if (strncmp(text,"HTTP/1.1 200 ",13)) return false;
    bool length=false;
    while ((text=strstr(text,"\r\n"))) {
        text+=2;
        if (!*text) return length;
        if (!strncasecmp(text,"Content-Length:",15)) {
            const char *number=text+15;
            while (*number==' ' || *number=='\t') ++number;
            if (length || strncmp(number,"16320196\r\n",10)) return false;
            length=true;
        } else if (!strncasecmp(text,"Transfer-Encoding:",18) ||
                   !strncasecmp(text,"Content-Encoding:",17)) return false;
    }
    return false;
}

static int request(esp_tls_t *tls,uint8_t *buf)
{
    esp_tls_cfg_t cfg={.cacert_buf=ca,.cacert_bytes=ca_end-ca,.timeout_ms=8000};
    static const char msg[]="GET " FILE_PATH " HTTP/1.1\r\nHost: " HOST
        "\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    if (esp_tls_conn_new_sync(HOST,strlen(HOST),443,&cfg,tls)!=1) return -1;
    for (size_t i=0; i<sizeof(msg)-1 && !cancel;) {
        int n=esp_tls_conn_write(tls,msg+i,sizeof(msg)-1-i);
        if (n<=0) return -1;
        i+=n;
    }
    for (int used=0; used<BLOCK-1 && !cancel;) {
        int n=esp_tls_conn_read(tls,buf+used,BLOCK-1-used);
        if (n<=0) return -1;
        used+=n;
        buf[used]=0;
        char *end=strstr((char *)buf,"\r\n\r\n");
        if (end) {
            end+=4;
            int left=used-(end-(char *)buf);
            end[-2]=0;
            if (!headers((char *)buf)) return -1;
            memmove(buf,end,left);
            return left;
        }
    }
    return -1;
}

static int stream(int fd,esp_tls_t *tls,uint8_t *buf,int first)
{
    psa_hash_operation_t op=PSA_HASH_OPERATION_INIT;
    uint8_t hash[32];
    size_t written;
    if (psa_crypto_init() || psa_hash_setup(&op,PSA_ALG_SHA_256)) return -1;
    int got=0;
    int64_t start=esp_timer_get_time();
    while (!cancel && got<SIZE && esp_timer_get_time()-start<300000000) {
        int want=SIZE-got<BLOCK ? SIZE-got : BLOCK;
        int n=first ? first : tls ? esp_tls_conn_read(tls,buf,want) : read(fd,buf,want);
        first=0;
        if (n<=0 || n>want || cancel || psa_hash_update(&op,buf,n)) break;
        if (tls && write(fd,buf,n)!=n) break;
        got+=n;
        percent=got*99/SIZE;
    }
    bool ok=got==SIZE && !psa_hash_finish(&op,hash,sizeof(hash),&written) &&
            written==32 && !memcmp(hash,digest,sizeof(hash));
    psa_hash_abort(&op);
    if (ok && !cancel && tls) ok=!fsync(fd);
    return ok ? 1 : -1;
}

static int existing(const char *path,uint8_t *buf,bool license)
{
    struct stat st;
    if (stat(path,&st)) return errno==ENOENT ? 0 : -1;
    int length=license ? ofl_end-ofl : SIZE;
    if (!S_ISREG(st.st_mode) || st.st_size!=length) return -3;
    if (cancel) return -2;
    int fd=open(path,O_RDONLY);
    if (fd<0) return -1;
    bool ok=license ? length<=BLOCK && read(fd,buf,length)==length && !memcmp(buf,ofl,length)
                    : stream(fd,NULL,buf,0)==1;
    if (close(fd)) return -1;
    return ok ? 1 : -3;
}

static int install(const char *path,uint8_t *buf,bool license)
{
    int rc=existing(path,buf,license);
    if (rc || verify_only || cancel) return rc ? rc : -1;
    esp_tls_t *tls=NULL;
    int first=0;
    if (!license) {
        tls=esp_tls_init();
        if (!tls) return -1;
        first=request(tls,buf);
    }
    int fd=-1;
    char tmp[sizeof(PART)+12];
    if (first>=0 && !cancel) {
        snprintf(tmp,sizeof(tmp),PART "%08x",(unsigned)esp_timer_get_time());
        fd=open(tmp,O_CREAT|O_EXCL|O_WRONLY,0600);
    }
    rc=-1;
    if (fd>=0) {
        if (!cancel && license) {
            int n=ofl_end-ofl;
            if (write(fd,ofl,n)==n && !cancel && !fsync(fd)) rc=1;
        } else if (!cancel) rc=stream(fd,tls,buf,first);
        if (close(fd)) rc=-1;
        // The IDF FAT adapter uses f_rename, which rejects occupied names.
        if (rc==1 && !cancel && rename(tmp,path)) rc=errno==EEXIST ? -3 : -1;
        if (cancel!=4 && (rc!=1 || cancel)) unlink(tmp);
    }
    if (tls) esp_tls_conn_destroy(tls);
    return rc;
}

static void download(void *arg)
{
    uint8_t *buf=malloc(BLOCK);
    int rc=-1;
    if (buf && !cancel && (verify_only || !mkdir(DIR,0755) || errno==EEXIST)) {
        rc=verify_only ? 1 : install(LICENSE,buf,true);
        if (rc==1 && !cancel) rc=install(FONT,buf,false);
    }
    free(buf);
    if (cancel) rc=-2;
    if (rc==1) percent=100;
    state=rc;
    vTaskDelete(NULL);
}

// 0 poll, 1 install, 2 cancel, 3 verify only, 4 removal, 5 cancel and wait.
int board_font_download(int op,int *progress)
{
    if ((op==1 || op==3) && state) {
        verify_only=op==3;
        cancel=percent=state=0;
        if (xTaskCreate(download,"font",10240,NULL,2,NULL)!=pdPASS) state=-1;
    } else if ((op==2 || op==4 || op==5) && !state) {
        cancel=op;
        if (op>=4) while (!state) vTaskDelay(1);
    }
    int rc=state;
    if (progress) *progress=percent;
    return rc;
}
