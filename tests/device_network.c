// Exercise the actual ESP network adapter + platform controller with deterministic drivers.
#include "device.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

enum { ESP_OK, ESP_ERR_INVALID_STATE, WIFI_EVENT, ESP_EVENT_ANY_ID, WIFI_STORAGE_RAM,
       WIFI_EVENT_SCAN_DONE, WIFI_EVENT_STA_DISCONNECTED, WIFI_MODE_STA, WIFI_IF_STA,
       WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_PSK, WIFI_AUTH_WPA_WPA2_PSK, WIFI_AUTH_WPA3_PSK,
       WIFI_AUTH_WPA2_WPA3_PSK, WIFI_REASON_AUTH_FAIL, WIFI_REASON_HANDSHAKE_TIMEOUT,
       WPA3_SAE_PWE_BOTH, ESP_SNTP_OPMODE_POLL, NVS_READONLY, NVS_READWRITE };
typedef int esp_err_t, esp_event_base_t, esp_netif_t, esp_netif_config_t, nvs_handle_t, wifi_init_config_t;
typedef void *esp_event_handler_instance_t;
typedef struct { int status; } wifi_event_sta_scan_done_t;
typedef struct { int reason; } wifi_event_sta_disconnected_t;
typedef struct { unsigned char ssid[33]; int rssi,authmode; } wifi_ap_record_t;
typedef struct { struct { int addr; } ip; } esp_netif_ip_info_t;
typedef struct {
    struct {
        char ssid[32], password[64];
        struct { int authmode; } threshold;
        struct { int capable; } pmf_cfg;
        int sae_pwe_h2e;
    } sta;
} wifi_config_t;

static bool fail_commit, paused, block_pause, bad_clock, bad_save, fail_start, ntp, has_ip, started;
static uint32_t clock_value;
static int marker, automatic, saved_count, forgotten, netif, scan_step, turn, leaves, applied;
static struct { uint8_t version; char ssid[33], password[65]; } saved_blob;
static wifi_ap_record_t scan[] = {
    {"Alpha",-40,WIFI_AUTH_WPA2_PSK},{"Alpha",-75,WIFI_AUTH_OPEN},{"Guest",-44,WIFI_AUTH_OPEN},
    {"\xff",-50,WIFI_AUTH_OPEN},{"",-50,WIFI_AUTH_OPEN},{"Enterprise",-55,-1}
};
static wifi_ap_record_t actual;

static int nvs_open(const char *space,int mode,int *p)
{
    assert(!strcmp(space,"pico_next_wifi") || !strcmp(space,"pn_setup"));
    *p=!strcmp(space,"pn_setup") ? 2 : 1;
    return 0;
}
static int nvs_commit(int h) { return fail_commit ? -1 : 0; }
#define nvs_close(h) ((void)0)
#define nvs_set_u8(h,k,x) ((h)==2 ? (marker=(x)) : (automatic=(x)),0)
#define nvs_get_u8(h,k,x) (*(x)=(h)==2 ? marker : automatic,0)
#define nvs_get_blob(h,k,x,s) (assert(*(s)==sizeof(saved_blob)),memcpy(x,&saved_blob,*s),0)
static int read_pico_transfer_get_saved_wifi(char *name,bool *ok)
{
    strcpy(name,saved_blob.ssid);
    *ok=saved_blob.version;
    return 0;
}
static int read_pico_transfer_save_wifi(const char *name,const char *password)
{
    if (bad_save) return -1;
    saved_blob.version=1;
    strcpy(saved_blob.ssid,name);
    strcpy(saved_blob.password,password);
    saved_count++;
    return 0;
}
static int read_pico_transfer_forget_wifi(void)
{
    memset(&saved_blob,0,sizeof(saved_blob));
    forgotten++;
    return 0;
}
#define esp_netif_init() 0
#define esp_event_loop_create_default() ESP_ERR_INVALID_STATE
#define ESP_NETIF_DEFAULT_WIFI_STA() 1
#define esp_netif_new(cfg) (&netif)
#define esp_netif_attach_wifi_station(x) 0
#define esp_wifi_set_default_wifi_sta_handlers() 0
#define WIFI_INIT_CONFIG_DEFAULT() 1
#define esp_wifi_init(cfg) (assert(paused),0)
#define esp_wifi_set_storage(mode) (assert(mode==WIFI_STORAGE_RAM),0)
#define esp_wifi_set_mode(mode) 0
#define esp_event_handler_instance_register(a,b,f,d,h) (*(h)=&netif,0)
#define esp_event_handler_instance_unregister(a,b,h) ((void)0)
#define esp_wifi_start() (started=!fail_start,fail_start)
#define esp_wifi_stop() (has_ip=started=false,0)
#define esp_wifi_deinit() 0
#define esp_netif_destroy_default_wifi(x) ((void)0)
#define esp_wifi_clear_ap_list() ((void)0)
#define esp_wifi_scan_stop() ((void)0)
#define esp_wifi_scan_start(cfg,blocking) (assert(started && !blocking),scan_step=0,0)
#define esp_wifi_scan_get_ap_num(out) (*(out)=sizeof(scan)/sizeof(scan[0]),0)
#define esp_wifi_scan_get_ap_record(out) (*(out)=scan[scan_step++],0)
#define esp_wifi_sta_get_ap_info(out) (*(out)=actual,0)
#define esp_netif_get_ip_info(s,x) ((x)->ip.addr=has_ip,0)
#define esp_wifi_connect() (assert(started),0)
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(ignored) 10,0,0,42
#define esp_sntp_stop() (ntp=false)
#define esp_sntp_setoperatingmode(m) ((void)0)
#define esp_sntp_setservername(i,x) ((void)0)
#define esp_sntp_init() (assert(started && !ntp),ntp=true)
static int esp_wifi_set_config(int iface,wifi_config_t *cfg)
{
    assert(iface==WIFI_IF_STA && started);
    memcpy(actual.ssid,cfg->sta.ssid,32);
    actual.rssi=-42;
    actual.authmode=cfg->sta.threshold.authmode;
    assert((actual.authmode==WIFI_AUTH_OPEN)==!*cfg->sta.password);
    return 0;
}

#include "../main/network.c"
#include "../main/welcome.c"

static bool check_clock(uint32_t utc)
{
    if (bad_clock) return false;
    clock_value=utc;
    return true;
}

static bool pause_pager(bool off)
{
    if (off && block_pause) return false;
    if (!off) assert(!started);
    paused=off;
    return true;
}

static int check_pager(BleView *b,bool reading)
{
    b->available=true;
    b->paused=paused;
    if (reading) ++applied;
    int result=turn;
    turn=0;
    return result; // Deliberately misbehave outside the reader to test second gate.
}

static int ble(int cmd,int value)
{
    if (cmd==BLE_LEAVE) ++leaves;
    return 0;
}

static void tick(Device *d)
{
    device_tick(d,d->now+25,1735689600);
}

static void done(Device *d)
{
    wifi_event(NULL,WIFI_EVENT,WIFI_EVENT_SCAN_DONE,&(wifi_event_sta_scan_done_t){0});
    tick(d);
}

static int net(Device *d,int index,int value)
{
    return device_action(d,(SharedAction){.type=ACT_NET,.index=index,.value=value});
}

static void wifi(Device *d)
{
    NetView *n=&d->model.net;
    board_enable_network(d);
    d->pager_pause=pause_pager;
    d->pager_poll=check_pager;
    d->pager_action=ble;
    d->set_clock=check_clock;
    block_pause=true;
    assert(net(d,NET_ENABLE,1)==RD_RANGE && !started);
    block_pause=false;
    fail_start=true;
    assert(net(d,NET_ENABLE,1)==RD_IO && !started);
    fail_start=false;
    assert(!net(d,NET_ENABLE,1) && started && paused && n->scanning);
    done(d);
    assert(!n->scanning && n->count==3 && n->ap[0].secured && !n->ap[1].secured && !n->ap[2].supported);
    SharedAction a={.type=ACT_NET,.index=NET_CONNECT,.ssid="Guest"};
    assert(device_action(d,a)==RD_IO && !n->connecting);
    a.value=NET_OPEN;
    assert(!device_action(d,a) && n->connecting);
    has_ip=true;
    tick(d);
    assert(n->connected && !strcmp(n->ip,"10.0.0.42") && !ntp && !saved_count);
    assert(!net(d,NET_DISCONNECT,0) && !started);
    strcpy(a.ssid,"Alpha");
    assert(device_action(d,a)==RD_IO && !n->connected);
    a.value=NET_REMEMBER;
    strcpy(a.text,"short");
    assert(device_action(d,a)==RD_IO);
    strcpy(a.text,"abcd1234");
    assert(!device_action(d,a));
    wifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,
        &(wifi_event_sta_disconnected_t){WIFI_REASON_AUTH_FAIL});
    tick(d);
    assert(!started && !saved_count && !*radio.password && *n->error);
    assert(!net(d,NET_SYNC,1) && !ntp && radio.pending);
    ui_init(&d->ui);
    d->ui.route=UI_WIFI;
    d->ui.stack[0].route=UI_TIME;
    d->ui.depth=1;
    assert(!device_action(d,a) && !saved_count);
    has_ip=true;
    tick(d);
    assert(ntp && n->syncing && d->ui.route==UI_TIME && saved_count==1 && n->ap[0].saved);
    sntp_sync_time(&(struct timeval){.tv_sec=1735689600});
    assert(!clock_value);
    tick(d);
    assert(!ntp && clock_value==1735689600 && n->last_sync==clock_value);
    fail_commit=true;
    assert(net(d,NET_AUTO,1)==RD_IO && !n->auto_sync && !automatic && !ntp);
    fail_commit=false;
    assert(!net(d,NET_AUTO,1) && ntp && automatic);
    bad_clock=true;
    sntp_sync_time(&(struct timeval){.tv_sec=1735689601});
    tick(d);
    assert(*n->error && clock_value==1735689600 && !ntp);
    bad_clock=false;
    assert(!net(d,NET_SYNC,1) && ntp);
    device_tick(d,d->now+21000,1735689621);
    assert(*n->error && clock_value==1735689600 && !ntp);
    assert(!net(d,NET_SYNC,1) && !net(d,NET_SYNC,0));
    sntp_sync_time(&(struct timeval){.tv_sec=1735689602});
    tick(d);
    assert(clock_value==1735689600 && !ntp);
    assert(!net(d,NET_DISCONNECT,0));
    a.value=NET_SAVED;
    a.text[0]=0;
    assert(!device_action(d,a));
    has_ip=true;
    tick(d);
    assert(saved_count==1 && ntp && n->connected);
    fail_commit=true;
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_DATE,.text="202501010802"}));
    assert(!ntp && n->auto_sync && automatic && strstr(d->model.notice,"自动校时未关闭"));
    fail_commit=false;
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_DATE,.text="202501010801"}));
    assert(clock_value==1735689660 && !ntp && !automatic);
    a.index=NET_FORGET;
    assert(!device_action(d,a) && forgotten==1 && !n->connected && !n->ap[0].saved);
    a.index=NET_CONNECT;
    a.value=NET_REMEMBER;
    strcpy(a.ssid,"Hidden");
    strcpy(a.text,"abcd1234");
    bad_save=true;
    assert(!device_action(d,a));
    has_ip=true;
    tick(d);
    assert(n->connected && *n->error && !saved_blob.version);
    assert(!net(d,NET_ENABLE,0) && !started);
    tick(d);
    assert(!paused && !n->enabled);
    assert(!net(d,NET_SCAN,1));
    device_tick(d,d->now+16000,1735689637);
    assert(!n->scanning && *n->error);
    assert(!net(d,NET_ENABLE,0));
    d->ui.route=UI_BLE;
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}) && leaves==1);
}

static void shortcut(Device *d)
{
    NetView *n=&d->model.net;
    ui_home(&d->ui);
    assert(!device_event(d,(SharedEvent){.type=EV_QUICK}));
    assert(!device_event(d,(SharedEvent){EV_TAP,106,175}));
    assert(d->ui.route==UI_WIFI && d->ui.wifi_return && n->scanning && paused);
    done(d);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}) && !d->ui.wifi_return);
    assert(!net(d,NET_ENABLE,0));
    bad_save=false;
    assert(!read_pico_transfer_save_wifi("Alpha","xyz12345"));
    for (int fail=1;fail>=0;--fail) {
        assert(!device_event(d,(SharedEvent){.type=EV_QUICK}));
        assert(!device_event(d,(SharedEvent){EV_TAP,106,175}));
        assert(n->connecting && d->ui.route==UI_WIFI && d->ui.wifi_return);
        assert(!*d->ui.pass && !*radio.password && started && paused);
        if (fail) {
            wifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,
                &(wifi_event_sta_disconnected_t){WIFI_REASON_AUTH_FAIL});
            tick(d);
            assert(n->scanning && !n->connecting && d->ui.route==UI_WIFI);
            done(d);
            assert(!device_event(d,(SharedEvent){.type=EV_BACK}) && !d->ui.wifi_return);
            assert(!net(d,NET_ENABLE,0));
        } else {
            has_ip=true;
            tick(d);
            assert(n->connected && !d->ui.wifi_return && d->ui.route==UI_HOME && !d->ui.panel);
            assert(!device_event(d,(SharedEvent){.type=EV_QUICK}));
            assert(!device_event(d,(SharedEvent){EV_TAP,106,175}) && !started && !n->enabled);
            assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
        }
    }
    assert(!read_pico_transfer_save_wifi("Guest",""));
    assert(!device_event(d,(SharedEvent){.type=EV_QUICK}));
    assert(!device_event(d,(SharedEvent){EV_TAP,106,175}));
    assert(n->scanning && !n->connecting);
    done(d);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!net(d,NET_ENABLE,0));
    assert(!read_pico_transfer_forget_wifi());
    tick(d);
}

static void reader_controls(Device *d)
{
    tick(d);
    assert(!device_action(d,(SharedAction){.type=ACT_STORAGE}));
    assert(d->model.sd_total && d->model.sd_free<=d->model.sd_total);
    assert(!device_event(d,(SharedEvent){EV_SWIPE_DOWN,250,18}) && d->ui.panel==UI_QUICK);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(d->ui.route==UI_READER && !d->ui.panel);
    assert(!device_event(d,(SharedEvent){.type=EV_RECENT}) && d->ui.panel==UI_MENU);
    turn=1;
    tick(d);
    assert(!applied);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}) && !d->ui.panel);
    turn=1;
    tick(d);
    assert(applied==1 && d->model.page->page_number==2);
    assert(!device_action(d,(SharedAction){.type=ACT_KEY,.index=0,.value=EV_TOC}));
    assert(!device_event(d,(SharedEvent){.type=EV_PREV}) && d->ui.panel==UI_TOC);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}) && !d->book);
    assert(!device_action(d,(SharedAction){.type=ACT_SLEEP}) && paused);
    turn=1;
    tick(d);
    assert(!turn && d->sleeping && applied==1);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    d->lock.locked=true;
    turn=-1;
    tick(d);
    assert(!turn && paused && applied==1 && d->lock.locked);
    d->lock.locked=false;
    d->ui.selecting=true;
    d->ui.selection[0]=3;
    assert(!device_action(d,(SharedAction){.type=ACT_SHELF,.index=-1,.value=1}));
    assert(d->model.file_busy && !d->ui.selecting);
    while (d->model.file_busy) tick(d);
    assert(d->model.books[0].hidden && d->model.books[1].hidden);
    device_detach(d);
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.book_count==2 && d->model.books[0].hidden && d->model.books[1].hidden);
    assert(d->model.keys[0]==EV_TOC && !access(d->model.books[0].path,F_OK));
    assert(!device_action(d,(SharedAction){.type=ACT_SHELF,.index=0,.value=1}));
    assert(!d->model.books[0].hidden && d->model.books[1].hidden);
    assert(!device_action(d,(SharedAction){.type=ACT_KEY,.index=3}) && d->model.keys[0]==EV_PREV);
}

static int op, status, stops;
static int font_task(int command,int *progress)
{
    if (command==4 || command==5) ++stops;
    if (command>=2 && command!=3) return -2;
    if (command) {
        op=command;
        status=0;
    }
    *progress=status==1 ? 100 : 25;
    return status;
}

static int tap(Device *d,int x,int y)
{
    return device_event(d,(SharedEvent){EV_TAP,x,y});
}

static void onboarding(Device *d,const char *dir)
{
    d->welcome=board_welcome;
    d->download=font_task;
    device_detach(d);
    device_attach(d,catalog_scan(&d->sources));
    tick(d);
    assert(!marker && d->model.onboarding && d->ui.route==UI_WELCOME);
    assert(!tap(d,519,1155) && d->ui.route==UI_GET_FONT && !d->model.font_present);
    assert(!tap(d,519,1155) && d->ui.route==UI_WIFI && d->model.font_state==FONT_WIFI);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!op && !marker && !started && d->ui.route==UI_GET_FONT && d->model.font_state==FONT_IDLE);
    assert(!tap(d,519,1155));
    assert(!net(d,NET_ENABLE,1));
    done(d);
    assert(!device_action(d,(SharedAction){.type=ACT_NET,.index=NET_CONNECT,.ssid="Guest",.value=NET_OPEN}));
    has_ip=true;
    tick(d);
    assert(!op && ntp && d->model.font_state==FONT_SYNC && d->ui.route==UI_GET_FONT);
    bad_clock=true;
    sntp_sync_time(&(struct timeval){.tv_sec=1735689800});
    tick(d);
    assert(!op && !ntp && !marker && d->model.font_state==FONT_FAILED);
    bad_clock=false;
    assert(!tap(d,519,1155));
    tick(d);
    sntp_sync_time(&(struct timeval){.tv_sec=1735689800});
    tick(d);
    assert(op==1 && d->font_job && d->model.font_state==FONT_DOWNLOADING);
    assert(net(d,NET_ENABLE,0)==RD_RANGE && started);
    assert(!tap(d,350,1155) && !d->font_job && d->model.font_state==FONT_IDLE);
    assert(!tap(d,519,1155));
    tick(d);
    sntp_sync_time(&(struct timeval){.tv_sec=1735689800});
    tick(d);
    assert(d->font_job);
    status=-3;
    tick(d);
    assert(d->model.font_state==FONT_FAILED && !d->model.active_font_index && !marker);
    assert(!tap(d,519,1155));
    tick(d);
    sntp_sync_time(&(struct timeval){.tv_sec=1735689800});
    tick(d);
    char src[RD_PATH],dst[RD_PATH];
    assert(path_join(src,dir,".staged") && path_join(dst,dir,"fonts/ChillDuanSansVF.ttf"));
    assert(!rename(src,dst));
    status=1;
    tick(d);
    assert(d->model.font_state==FONT_INSTALLED && d->model.font_present && !d->font_job);
    assert(!d->model.active_font_index && d->model.preview_font_index>0 && !marker);
    assert(!tap(d,519,1155));
    assert(marker && !d->model.onboarding && d->ui.route==UI_HOME);
    assert(d->model.active_font_index>0 && !d->model.system_font_index);
    device_detach(d);
    d->welcomed=false;
    device_attach(d,catalog_scan(&d->sources));
    assert(d->ui.route==UI_HOME && !d->model.onboarding && d->model.active_font_index>0);
    d->ui.route=UI_GET_FONT;
    d->ui.depth=1;
    d->ui.stack[0].route=UI_FONTS;
    assert(!device_action(d,(SharedAction){.type=ACT_STORAGE}) && d->model.font_present);
    assert(!tap(d,519,1155) && op==3 && d->font_job && !started);
    status=1;
    tick(d);
    assert(d->ui.route==UI_FONTS && !d->font_job && !started);
    d->ui.route=UI_GET_FONT;
    assert(!tap(d,519,1155) && d->font_job);
    device_removed(d);
    assert(stops==1 && !d->font_job && !d->library);
    marker=0;
    d->welcomed=false;
    device_attach(d,catalog_scan(&d->sources));
    assert(d->ui.route==UI_WELCOME);
    assert(!tap(d,118,1155) && marker && d->ui.route==UI_HOME && !d->font_job);
}

int main(int argc,char **argv)
{
    assert(argc==2);
    Device *d=device_create(NULL,NULL);
    assert(d && sources_init(&d->sources,argv[1],NULL));
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.book_count==2);
    wifi(d);
    shortcut(d);
    reader_controls(d);
    onboarding(d,argv[1]);
    device_destroy(d);
    puts("Network adapter OK: quick join, STA, credentials, SNTP/PMU, radio exclusion, shelf, keys, lock, setup, cancellation and font activation");
    return 0;
}
