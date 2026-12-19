// NimBLE callbacks and command execution share one host task. The UI owns start/stop.
// 蓝牙任务只发布快照与翻页方向，不直接执行界面操作。
#include "ble_gatt.h"
#include "ble_hid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_rom_crc.h"
#include "nvs.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

void ble_store_config_init(void);

esp_err_t pager_bt_nvs_open(const char *name, nvs_open_mode_t access, nvs_handle_t *out)
{
    return nvs_open(name && !strcmp(name,"nimble_bond") ? "pn_bond" : name,access,out);
}

typedef struct {
    uint32_t keys[2];
    uint8_t enabled, paired;
    ble_addr_t address;
    char name[40];
    uint32_t crc;
} Settings;

static Settings prefs;
static BleView view, published;
static bool loaded, running, paused, manual, securing, broken, scan_on_start, startup_failed;
static atomic_bool synced, stopping;
static ble_addr_t found[PAGER_DEVICES];
static uint8_t own;
static uint16_t connection=BLE_HS_CONN_HANDLE_NONE;
static int64_t retry, deadline, pulse;
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static struct ble_npl_event job;
static int command=-1, argument;
static struct { int dir; int64_t until; } turns[4];
static unsigned head, tail;
static bool accepting;

static int64_t millis(void) { return esp_timer_get_time()/1000; }

static void publish(const char *message)
{
    if (message) strlcpy(view.status,message,sizeof(view.status));
    view.enabled=prefs.enabled;
    view.paired=prefs.paired;
    view.paused=paused && view.enabled;
    if (!view.connecting) strlcpy(view.peer,prefs.name,sizeof(view.peer));
    for (int i=0; i<2; ++i) hid_label(view.keys[i],prefs.keys[i]);
    portENTER_CRITICAL(&mux);
    if (!view.connected || view.testing || view.learning) head=tail;
    published=view;
    portEXIT_CRITICAL(&mux);
}

static uint32_t checksum(const Settings *s)
{
    return esp_rom_crc32_le(0,(const uint8_t *)s,offsetof(Settings,crc));
}

static void load(void)
{
    if (loaded) return;
    loaded=true;
    Settings saved;
    nvs_handle_t h;
    size_t size=sizeof(saved);
    int err=nvs_open("pn_pager",NVS_READONLY,&h);
    if (!err) {
        err=nvs_get_blob(h,"hid1",&saved,&size);
        nvs_close(h);
    }
    view.available=err==ESP_ERR_NVS_NOT_FOUND;
    if (!err && size==sizeof(saved) && saved.crc==checksum(&saved) &&
        saved.enabled<=1 && saved.paired<=1 && !saved.name[sizeof(saved.name)-1]) {
        prefs=saved;
        view.available=true;
    }
    publish(view.available ? "" : "设置读取失败");
}

static bool store(Settings *next)
{
    nvs_handle_t h;
    next->crc=checksum(next);
    if (nvs_open("pn_pager",NVS_READWRITE,&h)) return false;
    bool ok=!nvs_set_blob(h,"hid1",next,sizeof(*next)) && !nvs_commit(h);
    nvs_close(h);
    if (ok) prefs=*next;
    return ok;
}

static bool same(const ble_addr_t *a,const ble_addr_t *b)
{
    return !((a->type^b->type)&1) && !memcmp(a->val,b->val,6);
}

static void received(uint32_t code)
{
    if (!code || !view.connected) return;
    Settings next=prefs;
    int dir=hid_accept(&view,next.keys,code);
    if (dir<0) publish(store(&next) ? "已保存" : "保存失败");
    else if (!dir) publish(NULL);
    else {
        int64_t until=millis()+1500;
        portENTER_CRITICAL(&mux);
        if (accepting && tail-head<4) {
            turns[tail%4].dir=dir==1 ? -1 : 1;
            turns[tail%4].until=until;
            ++tail;
        }
        portEXIT_CRITICAL(&mux);
    }
}

static void stop_link(void)
{
    pager_gatt_clear();
    hid_command(&view,prefs.keys,BLE_LEAVE,0);
    if (connection!=BLE_HS_CONN_HANDLE_NONE)
        ble_gap_terminate(connection,BLE_ERR_REM_USER_CONN_TERM);
    else if (view.connecting) ble_gap_conn_cancel();
    view.connected=view.connecting=securing=false;
    deadline=0;
}

static void fail(const char *message)
{
    stop_link();
    manual=true;
    publish(message);
}

static bool bonded(const ble_addr_t *addr,struct ble_store_value_sec *sec)
{
    struct ble_store_key_sec key={.peer_addr=*addr};
    return !ble_store_read_peer_sec(&key,sec) && sec->ltk_present;
}

void pager_secure(uint16_t handle)
{
    struct ble_gap_conn_desc d;
    struct ble_store_value_sec key;
    if (handle!=connection || !view.connecting || stopping) return;
    if (ble_gap_conn_find(handle,&d)) {
        fail("连接失败");
        return;
    }
    securing=true;
    int rc;
    if (prefs.paired) {
        // Reconnect with the original key only. Never replace a bond automatically.
        if (!same(&d.peer_id_addr,&prefs.address) || !bonded(&prefs.address,&key)) {
            fail("请取消配对后重试");
            return;
        }
        rc=d.sec_state.encrypted ? 0 : ble_gap_encryption_initiate(handle,key.key_size,
            key.ltk,key.ediv,key.rand_num,key.authenticated);
    } else rc=d.sec_state.encrypted ? 0 : ble_gap_security_initiate(handle);
    if (rc && rc!=BLE_HS_EALREADY) fail("配对失败");
    else if (d.sec_state.encrypted) {
        securing=false;
        pager_subscribe(handle);
    }
}

void pager_ready(uint16_t handle,bool success)
{
    if (handle!=connection || !view.connecting || stopping) return;
    struct ble_gap_conn_desc d;
    struct ble_store_value_sec key;
    if (!success || ble_gap_conn_find(handle,&d) || !d.sec_state.encrypted ||
        !bonded(&d.peer_id_addr,&key)) {
        fail("没有可用的翻页按键");
        return;
    }
    if (!prefs.paired) {
        Settings next=prefs;
        next.address=d.peer_id_addr;
        next.paired=1;
        strlcpy(next.name,view.peer,sizeof(next.name));
        if (!store(&next)) {
            fail("保存失败");
            return;
        }
    }
    deadline=0;
    view.connecting=false;
    view.connected=true;
    view.count=0;
    publish("已连接");
}

static void advertisement(const struct ble_gap_disc_desc *d)
{
    if (!view.scanning || d->event_type==BLE_HCI_ADV_RPT_EVTYPE_NONCONN_IND) return;
    struct ble_hs_adv_fields f;
    if (ble_hs_adv_parse_fields(&f,d->data,d->length_data)) return;
    bool hid=f.appearance_is_present && (f.appearance>>6)==15;
    for (int i=0; i<f.num_uuids16; ++i) hid|=f.uuids16[i].value==0x1812;
    int i=0;
    while (i<view.count && !same(&found[i],&d->addr)) ++i;
    if (i==view.count) {
        if (!hid || i==PAGER_DEVICES) return;
        found[i]=d->addr;
        snprintf(view.devices[i],sizeof(view.devices[i]),"HID %d",i+1);
        ++view.count;
    }
    if (f.name_len && f.name_len<sizeof(view.devices[i])) {
        char name[40]={0};
        for (unsigned j=0; j<f.name_len; ++j)
            if (f.name[j]<32 || f.name[j]==127) return;
        memcpy(name,f.name,f.name_len);
        strlcpy(view.devices[i],name,sizeof(view.devices[i]));
    }
    publish(NULL);
}

static int gap(struct ble_gap_event *event,void *arg)
{
    if (event->type==BLE_GAP_EVENT_REPEAT_PAIRING) return BLE_GAP_REPEAT_PAIRING_IGNORE;
    if (stopping) return 0;
    switch (event->type) {
    case BLE_GAP_EVENT_DISC: advertisement(&event->disc); break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        if (view.scanning) {
            view.scanning=false;
            publish(view.count ? "" : "未找到设备");
        }
        break;
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status) {
            view.connecting=false;
            retry=millis()+10000;
            publish("连接失败");
        } else if (!view.connecting) {
            ble_gap_terminate(event->connect.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
        } else {
            connection=event->connect.conn_handle;
            pager_discover(connection);
        }
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if (event->enc_change.conn_handle!=connection) break;
        if (event->enc_change.status) fail("配对失败");
        else if (securing) {
            securing=false;
            pager_subscribe(connection);
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT: {
        const struct ble_gap_conn_desc *d=&event->disconnect.conn;
        if (d->conn_handle!=connection) break;
        connection=BLE_HS_CONN_HANDLE_NONE;
        if (!prefs.paired && d->sec_state.bonded) ble_gap_unpair(&d->peer_id_addr);
        bool notify=view.connected || view.connecting;
        view.connecting=false;
        stop_link();
        retry=millis()+3000;
        publish(notify ? "已断开" : NULL);
        break;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
        if (view.connected && connection==event->notify_rx.conn_handle)
            received(pager_notify(connection,event->notify_rx.attr_handle,event->notify_rx.om,millis()));
        break;
    }
    return 0;
}

static void stop_scan(void)
{
    if (view.scanning) ble_gap_disc_cancel();
    view.scanning=false;
}

static void connect_peer(const ble_addr_t *addr,const char *name)
{
    if (connection!=BLE_HS_CONN_HANDLE_NONE || view.connecting) return;
    stop_scan();
    manual=false;
    if (ble_gap_connect(own,addr,10000,NULL,gap,NULL)) {
        retry=millis()+10000;
        publish("连接失败");
        return;
    }
    view.connecting=true;
    deadline=millis()+30000;
    strlcpy(view.peer,name,sizeof(view.peer));
    publish("连接中");
}

static void execute(int op,int value)
{
    if (op==-1) {
        if (view.connecting && millis()>=deadline) fail("连接超时");
        else if (prefs.paired && !manual && !view.connected && !view.connecting && millis()>=retry)
            connect_peer(&prefs.address,prefs.name);
    } else if (op==BLE_SCAN) {
        stop_scan();
        if (value && !prefs.paired && !view.connecting) {
            view.count=0;
            struct ble_gap_disc_params params={.filter_duplicates=1};
            view.scanning=!ble_gap_disc(own,12000,&params,gap,NULL);
            publish(view.scanning ? "搜索中" : "搜索失败");
        } else publish("");
    } else if (op==BLE_PAIR) {
        if (!prefs.paired && value>=0 && value<view.count)
            connect_peer(&found[value],view.devices[value]);
    } else if (op==BLE_CONNECT) {
        if (prefs.paired) connect_peer(&prefs.address,prefs.name);
    } else if (op==BLE_DISCONNECT || op==BLE_FORGET) {
        manual=true;
        stop_link();
        if (op==BLE_FORGET && prefs.paired) {
            int err=ble_gap_unpair(&prefs.address);
            Settings next={.enabled=prefs.enabled};
            if ((err && err!=BLE_HS_ENOENT) || !store(&next)) {
                publish("取消配对失败");
                return;
            }
        }
        publish(op==BLE_FORGET ? "已取消配对" : "已断开");
    } else {
        if (op==BLE_LEAVE) stop_scan();
        Settings next=prefs;
        int result=hid_command(&view,next.keys,op,value);
        if (result>0) publish(store(&next) ? "已保存" : "保存失败");
        else publish(result<0 ? "请先连接" : "");
    }
}

static void service(struct ble_npl_event *event)
{
    portENTER_CRITICAL(&mux);
    int op=command, value=argument;
    command=-1;
    portEXIT_CRITICAL(&mux);
    if (!stopping && synced) execute(op,value);
}

static void reset(int reason)
{
    synced=false;
    connection=BLE_HS_CONN_HANDLE_NONE;
    view.connected=view.connecting=view.scanning=securing=false;
    hid_command(&view,prefs.keys,BLE_LEAVE,0);
    pager_gatt_clear();
    publish("蓝牙连接中断");
}

static void sync_host(void)
{
    if (stopping) return;
    if (ble_hs_util_ensure_addr(0) || ble_hs_id_infer_auto(0,&own)) {
        publish("蓝牙启动失败");
        return;
    }
    synced=true;
    publish("");
    if (scan_on_start && !prefs.paired) execute(BLE_SCAN,1);
    else execute(-1,0);
    scan_on_start=false;
}

static void host(void *arg)
{
    nimble_port_run();
    vTaskDelete(NULL);
}

static bool start(void)
{
    if (nimble_port_init()!=ESP_OK) return false;
    ble_hs_cfg.sync_cb=sync_host;
    ble_hs_cfg.reset_cb=reset;
    ble_hs_cfg.sm_io_cap=BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding=1;
    ble_hs_cfg.sm_sc=1;
    ble_hs_cfg.sm_our_key_dist=ble_hs_cfg.sm_their_key_dist=
        BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    ble_npl_event_init(&job,service,NULL);
    command=-1;
    retry=0;
    stopping=false;
    synced=false;
    publish("蓝牙启动中");
    if (xTaskCreatePinnedToCore(host,"pager",CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE,
            NULL,configMAX_PRIORITIES-4,NULL,CONFIG_BT_NIMBLE_PINNED_TO_CORE)!=pdPASS) {
        ble_npl_event_deinit(&job);
        broken=nimble_port_deinit()!=ESP_OK;
        return false;
    }
    running=true;
    return true;
}

static bool stop(void)
{
    if (broken) return false;
    if (!running) return true;
    stopping=true;
    if (nimble_port_stop()) {
        stopping=false;
        return false;
    }
    ble_npl_event_deinit(&job);
    broken=nimble_port_deinit()!=ESP_OK;
    running=false;
    synced=false;
    connection=BLE_HS_CONN_HANDLE_NONE;
    pager_gatt_clear();
    view=(BleView){.available=!broken};
    return !broken;
}

static bool enabled;

bool pager_pause(bool pause)
{
    load();
    if (!running) enabled=prefs.enabled;
    if (broken) return false;
    if (paused==pause && (running || pause || !enabled || startup_failed)) return true;
    if (pause && !stop()) return false;
    paused=pause;
    if (!paused && enabled && !running) {
        if (start()) return true;
        startup_failed=true;
        publish("蓝牙启动失败");
        return false;
    }
    publish(paused && enabled ? "蓝牙已暂停" : "");
    return true;
}

static bool post(int op,int value)
{
    if (!running || !synced || stopping) return false;
    portENTER_CRITICAL(&mux);
    bool ok=command<0 || op==BLE_LEAVE;
    if (ok) {
        command=op;
        argument=value;
    }
    portEXIT_CRITICAL(&mux);
    if (ok) ble_npl_eventq_put(nimble_port_get_dflt_eventq(),&job);
    return ok;
}

int pager_action(int op,int value)
{
    load();
    if (broken) return -1;
    if (op!=BLE_ENABLE) return post(op,value) || op==BLE_LEAVE ? 0 : -1;
    if (!stop() || !view.available) return -1;
    Settings next=prefs;
    next.enabled=!!value;
    if (!store(&next)) {
        publish("保存失败");
        return -1;
    }
    manual=startup_failed=false;
    scan_on_start=value && !paused;
    publish("");
    return pager_pause(paused) ? 0 : -1;
}

int pager_poll(BleView *out,bool reading)
{
    load();
    int64_t now=millis();
    if (now>=pulse) {
        pulse=now+500;
        post(-1,0);
    }
    int dir=0;
    portENTER_CRITICAL(&mux);
    *out=published;
    accepting=reading && published.connected;
    if (!accepting) head=tail;
    while (head!=tail && !dir) {
        if (now<turns[head%4].until) dir=turns[head%4].dir;
        ++head;
    }
    portEXIT_CRITICAL(&mux);
    return dir;
}
