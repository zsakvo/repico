// The UI task owns Wi-Fi, credentials and the clock. Driver callbacks only publish
// completion signals. Transmission mode and the BLE host never share this radio.
#include "device.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "nvs.h"
#include "read_pico_transfer.h"
#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#define WIFI_SPACE "pico_next_wifi"

static struct {
    esp_netif_t *sta;
    esp_event_handler_instance_t handler;
    bool init, started, remember, pending, automatic;
    char password[65];
    int64_t scan_limit, join_limit, sync_limit, last_sync;
    atomic_int scan_done, lost;
    atomic_uint stamp;
} radio;

static void erase(void *ptr, size_t size)
{
    volatile uint8_t *p = ptr;
    while (size--) *p++ = 0;
}

static int fail(NetView *n, const char *message)
{
    snprintf(n->error,sizeof(n->error),"%s",message);
    return RD_IO;
}

// Override lwIP's weak setter. Do not change system time before PMU readback.
void sntp_sync_time(struct timeval *tv)
{
    if (tv && tv->tv_sec >= 946684800 && tv->tv_sec <= 4102444799LL)
        atomic_store(&radio.stamp,(uint32_t)tv->tv_sec);
}

static void stop_sync(NetView *n)
{
    if (n->syncing) esp_sntp_stop();
    n->syncing = radio.pending = false;
    atomic_store(&radio.stamp,0);
}

static void begin_sync(Device *d)
{
    NetView *n = &d->model.net;
    if (n->syncing) return;
    n->sync_ok = false;
    radio.pending = !n->connected;
    if (radio.pending) return;
    radio.sync_limit = d->now + 20000;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0,"ntp.aliyun.com");
    // setservername is a synchronous TCP/IP call, fencing a prior async stop.
    atomic_store(&radio.stamp,0);
    esp_sntp_init();
    n->syncing = true;
}

static void wifi_event(void *ctx, esp_event_base_t base, int32_t event, void *data)
{
    if (event==WIFI_EVENT_SCAN_DONE)
        atomic_store(&radio.scan_done,((wifi_event_sta_scan_done_t *)data)->status ? -1 : 1);
    if (event==WIFI_EVENT_STA_DISCONNECTED)
        atomic_store(&radio.lost,((wifi_event_sta_disconnected_t *)data)->reason);
}

static int stop_station(NetView *n)
{
    bool pending = radio.pending;
    stop_sync(n);
    radio.pending = pending;
    erase(radio.password,sizeof(radio.password));
    radio.remember = false;
    n->connected = n->connecting = n->scanning = false;
    n->ssid[0] = n->ip[0] = 0;
    n->rssi = 0;
    if (radio.handler) {
        esp_event_handler_instance_unregister(WIFI_EVENT,ESP_EVENT_ANY_ID,radio.handler);
        radio.handler = NULL;
    }
    if (radio.started && esp_wifi_stop()!=ESP_OK) return fail(n,"无线网络关闭失败");
    radio.started = false;
    if (radio.init && esp_wifi_deinit()!=ESP_OK) return fail(n,"无线资源释放失败");
    radio.init = false;
    if (radio.sta) esp_netif_destroy_default_wifi(radio.sta);
    radio.sta = NULL;
    return RD_OK;
}

static int start_station(NetView *n)
{
    n->enabled = true;
    if (radio.started && radio.handler) return RD_OK;
    if ((radio.started || radio.init || radio.sta) && stop_station(n)) return RD_IO;
    if (esp_netif_init()!=ESP_OK) goto error;
    esp_err_t err = esp_event_loop_create_default();
    if (err!=ESP_OK && err!=ESP_ERR_INVALID_STATE) goto error;
    esp_netif_config_t cfg = ESP_NETIF_DEFAULT_WIFI_STA();
    radio.sta = esp_netif_new(&cfg);
    if (!radio.sta || esp_netif_attach_wifi_station(radio.sta)!=ESP_OK ||
        esp_wifi_set_default_wifi_sta_handlers()!=ESP_OK) goto error;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&init)!=ESP_OK) goto error;
    radio.init = true;
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK ||
        esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK ||
        esp_event_handler_instance_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL,&radio.handler)!=ESP_OK ||
        esp_wifi_start()!=ESP_OK) goto error;
    radio.started = true;
    return RD_OK;
error:
    if (stop_station(n)) return RD_IO;
    n->enabled = false;
    return fail(n,"无线网络启动失败");
}

static NetAP *lookup(NetView *n, const char *name)
{
    for (int i=0; i<n->count; ++i)
        if (!strcmp(n->ap[i].ssid,name)) return &n->ap[i];
    return NULL;
}

static bool supported(int auth)
{
    return auth==WIFI_AUTH_OPEN || auth==WIFI_AUTH_WPA2_PSK ||
        auth==WIFI_AUTH_WPA_WPA2_PSK || auth==WIFI_AUTH_WPA2_WPA3_PSK || auth==WIFI_AUTH_WPA3_PSK;
}

// The transfer service validates the versioned private record before use.
// No password enters SharedModel, including for previously saved networks.
static bool saved(const char *name, char password[65])
{
    char ssid[33];
    bool configured;
    if (read_pico_transfer_get_saved_wifi(ssid,&configured)!=ESP_OK || !configured ||
        strcmp(ssid,name)) return false;
    nvs_handle_t h;
    if (nvs_open(WIFI_SPACE,NVS_READONLY,&h)!=ESP_OK) return false;
    struct { uint8_t version; char ssid[33], password[65]; } record;
    size_t size = sizeof(record);
    bool valid = nvs_get_blob(h,"credentials",&record,&size)==ESP_OK && size==sizeof(record) &&
                 record.version==1 && !strncmp(record.ssid,name,sizeof(record.ssid)) && !record.password[64];
    nvs_close(h);
    if (valid) strcpy(password,record.password);
    erase(&record,sizeof(record));
    return valid;
}

static void mark_saved(NetView *n)
{
    char ssid[33];
    bool configured;
    bool valid = read_pico_transfer_get_saved_wifi(ssid,&configured)==ESP_OK && configured;
    if (valid && !lookup(n,ssid) && clean_text(ssid,sizeof(ssid))) {
        char pass[65];
        if (saved(ssid,pass)) {
            if (n->count<NET_AP_LIMIT) ++n->count;
            int i = n->count-1;
            if (n->connected && !strcmp(n->ssid,n->ap[i].ssid)) --i;
            NetAP *ap = &n->ap[i];
            *ap = (NetAP){.secured=*pass!=0,.supported=true};
            strcpy(ap->ssid,ssid);
            erase(pass,sizeof(pass));
        }
    }
    for (int i=0; i<n->count; ++i) n->ap[i].saved = valid && !strcmp(n->ap[i].ssid,ssid);
}

static void scan_result(NetView *n, bool success)
{
    n->scanning = false;
    uint16_t count;
    if (!success || esp_wifi_scan_get_ap_num(&count)!=ESP_OK) {
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        fail(n,"扫描失败，请重试");
        return;
    }
    n->count = 0;
    wifi_ap_record_t ap;
    for (unsigned i=0; i<count && n->count<NET_AP_LIMIT; ++i) {
        if (esp_wifi_scan_get_ap_record(&ap)!=ESP_OK) {
            fail(n,"无法读取扫描结果");
            break;
        }
        const char *name = (const char *)ap.ssid;
        if (!*name || !clean_text(name,sizeof(ap.ssid)) || lookup(n,name)) continue;
        NetAP *entry = &n->ap[n->count++];
        *entry = (NetAP){.rssi=ap.rssi,.secured=ap.authmode!=WIFI_AUTH_OPEN,.supported=supported(ap.authmode)};
        strcpy(entry->ssid,name);
    }
    esp_wifi_clear_ap_list();
    mark_saved(n);
}

static int join(Device *d, const SharedAction *a)
{
    NetView *n = &d->model.net;
    if (a->value & ~(NET_OPEN|NET_REMEMBER|NET_SAVED)) return RD_RANGE;
    bool open = a->value & NET_OPEN;
    NetAP *entry = lookup(n,a->ssid);
    if (n->scanning || n->connecting || (entry && (!entry->supported || entry->secured==open)))
        return fail(n,"请确认加密方式后重试");
    if (stop_station(n)) return RD_IO;
    if (a->value & NET_SAVED) {
        if (!saved(a->ssid,radio.password)) return fail(n,"没有可用的已保存密码");
    } else {
        size_t len = strnlen(a->text,sizeof(a->text));
        if (len>63) return fail(n,"密码过长");
        strcpy(radio.password,a->text);
    }
    size_t len = strlen(radio.password);
    if (open ? len!=0 : len<8) {
        erase(radio.password,sizeof(radio.password));
        return fail(n,"请确认开放网络或输入有效密码");
    }
    if (start_station(n)) return RD_IO;
    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid,a->ssid,strlen(a->ssid));
    memcpy(cfg.sta.password,radio.password,len);
    cfg.sta.threshold.authmode = open ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    cfg.sta.pmf_cfg.capable = true;
    cfg.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    atomic_store(&radio.lost,0);
    esp_err_t result = esp_wifi_set_config(WIFI_IF_STA,&cfg);
    erase(&cfg,sizeof(cfg));
    if (result!=ESP_OK || esp_wifi_connect()!=ESP_OK) {
        stop_station(n);
        return fail(n,"连接失败，请重试");
    }
    radio.remember = (a->value & NET_REMEMBER) && !(a->value & NET_SAVED);
    if (!radio.remember) erase(radio.password,sizeof(radio.password));
    radio.join_limit = d->now + 20000;
    strcpy(n->ssid,a->ssid);
    n->connecting = true;
    return RD_OK;
}

static int scan_networks(Device *d)
{
    NetView *n=&d->model.net;
    if (n->connecting || n->scanning) return RD_RANGE;
    if (start_station(n)) return RD_IO;
    atomic_store(&radio.scan_done,0);
    if (esp_wifi_scan_start(NULL,false)!=ESP_OK) return fail(n,"扫描启动失败");
    n->scanning=true;
    radio.scan_limit=d->now+15000;
    return RD_OK;
}

// A shortcut may reuse only a validated, saved, secured network. Open APs
// always go through the user's existing explicit confirmation.
static int quick_join(Device *d)
{
    NetView *n=&d->model.net;
    if (n->connecting || n->connected || n->scanning) return RD_OK;
    mark_saved(n);
    for (int i=0;i<n->count;++i) {
        NetAP *ap=&n->ap[i];
        if (!ap->supported || !ap->saved || !ap->secured) continue;
        SharedAction a={.type=ACT_NET,.index=NET_CONNECT,.value=NET_SAVED};
        strcpy(a.ssid,ap->ssid);
        if (join(d,&a)==RD_OK) return RD_OK;
        break;
    }
    return scan_networks(d);
}

static void network_poll(Device *d)
{
    NetView *n = &d->model.net;
    n->available = true;
    n->auto_sync = radio.automatic;
    n->last_sync = radio.last_sync;
    if (!n->enabled) {
        // Retry a failed shutdown after catalog detach before resuming BLE.
        if ((radio.init || radio.sta) && stop_station(n)) n->enabled = true;
        return;
    }
    int scan = atomic_exchange(&radio.scan_done,0);
    if (n->scanning && (scan || d->now>=radio.scan_limit)) {
        scan_result(n,scan>0);
        d->dirty = true;
    }
    int reason = atomic_exchange(&radio.lost,0);
    if (((n->connecting || n->connected) && reason) || (n->connecting && d->now>=radio.join_limit)) {
        bool retry=d->ui.wifi_return && d->ui.route==UI_WIFI && n->connecting;
        int stopped=stop_station(n);
        fail(n,reason==WIFI_REASON_AUTH_FAIL || reason==WIFI_REASON_HANDSHAKE_TIMEOUT ?
               "认证失败，请检查密码" : "连接中断，请检查信号或密码");
        device_notice(d,n->error);
        if (retry && !stopped) scan_networks(d);
        return;
    }
    esp_netif_ip_info_t ip;
    if (n->connecting && esp_netif_get_ip_info(radio.sta,&ip)==ESP_OK && ip.ip.addr) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap)!=ESP_OK ||
            strncmp(n->ssid,(char *)ap.ssid,sizeof(n->ssid))) return;
        n->connecting = false;
        n->connected = true;
        n->rssi = ap.rssi;
        snprintf(n->ip,sizeof(n->ip),IPSTR,IP2STR(&ip.ip));
        if (radio.remember && read_pico_transfer_save_wifi(n->ssid,radio.password)!=ESP_OK)
            fail(n,"已连接，但保存网络失败");
        erase(radio.password,sizeof(radio.password));
        radio.remember = false;
        NetAP *entry = lookup(n,n->ssid);
        if (!entry) {
            if (n->count<NET_AP_LIMIT) ++n->count;
            entry = &n->ap[n->count-1];
            strcpy(entry->ssid,n->ssid);
        }
        entry->supported = true;
        entry->secured = ap.authmode!=WIFI_AUTH_OPEN;
        entry->rssi = n->rssi;
        mark_saved(n);
        if (radio.automatic || radio.pending) begin_sync(d);
        d->dirty = true;
    }
    uint32_t utc = atomic_exchange(&radio.stamp,0);
    if (n->syncing && (utc || d->now>=radio.sync_limit)) {
        stop_sync(n);
        if (utc && d->set_clock && d->set_clock(utc)) {
            n->sync_ok = true;
            n->last_sync = radio.last_sync = utc;
            device_notice(d,"网络时间已同步");
        } else {
            fail(n,utc ? "设备未能确认时间" : "网络校时超时，请重试");
            device_notice(d,n->error);
        }
    }
}

static int command(Device *d, const SharedAction *a)
{
    NetView *n = &d->model.net;
    n->error[0] = 0;
    switch (a->index) {
    case NET_AUTO: {
        bool enable = a->value!=0;
        if (enable!=radio.automatic) {
            nvs_handle_t h;
            if (nvs_open(WIFI_SPACE,NVS_READWRITE,&h)!=ESP_OK) return fail(n,"无法保存校时设置");
            uint8_t check;
            bool ok = nvs_set_u8(h,"auto_time",enable)==ESP_OK && nvs_commit(h)==ESP_OK &&
                      nvs_get_u8(h,"auto_time",&check)==ESP_OK && check==enable;
            if (!ok && nvs_set_u8(h,"auto_time",radio.automatic)==ESP_OK) nvs_commit(h);
            nvs_close(h);
            if (!ok) return fail(n,"无法确认校时设置，请重试");
        }
        n->auto_sync = radio.automatic = enable;
        if (!enable) stop_sync(n);
        else if (n->connected) begin_sync(d);
        return RD_OK;
    }
    case NET_SYNC:
        if (!a->value) stop_sync(n);
        else begin_sync(d);
        return RD_OK;
    case NET_FORGET:
    case NET_CONNECT:
        if (!*a->ssid || !clean_text(a->ssid,sizeof(a->ssid))) return RD_RANGE;
        if (a->index==NET_CONNECT) return join(d,a);
        NetAP *item = lookup(n,a->ssid);
        if (!item || !item->saved) return RD_RANGE;
        if (!strcmp(n->ssid,a->ssid) && stop_station(n)) return RD_IO;
        if (read_pico_transfer_forget_wifi()!=ESP_OK) return fail(n,"忽略网络失败");
        mark_saved(n);
        return RD_OK;
    case NET_DISCONNECT:
        if (n->connecting && d->ui.wifi_return && d->ui.route==UI_WIFI && !n->count) {
            if (stop_station(n)) return RD_IO;
            return scan_networks(d);
        }
        return stop_station(n);
    case NET_ENABLE:
        if (!a->value) {
            radio.pending = false;
            if (stop_station(n)) return RD_IO;
            n->enabled = false;
            n->count = 0;
            return RD_OK;
        }
        if (d->ui.wifi_return) return quick_join(d);
        // fall through
    case NET_SCAN: return scan_networks(d);
    default: return RD_RANGE;
    }
}

static int network(Device *d, const SharedAction *a)
{
    int result = RD_OK;
    if (a) result = command(d,a);
    else network_poll(d);
    d->model.wifi = d->model.net.connected;
    return result;
}

#include "app_https.h"
static bool web_clock(void *context,bool request)
{
    Device *d=context;
    NetView *n=&d->model.net;
    if (request && n->connected && radio.automatic && !n->syncing) begin_sync(d);
    return n->syncing;
}

void board_enable_network(Device *d)
{
    app_https_clock(web_clock,d);
    nvs_handle_t h;
    uint8_t enabled = 0;
    if (nvs_open(WIFI_SPACE,NVS_READONLY,&h)==ESP_OK) {
        if (nvs_get_u8(h,"auto_time",&enabled)==ESP_OK) radio.automatic = enabled==1;
        nvs_close(h);
    }
    d->network = network;
    network_poll(d);
}
