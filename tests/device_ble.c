// The radio, clock and NVS boundaries are synthetic. Run the actual client and state machine.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ble.h"
typedef int esp_err_t, nvs_handle_t, nvs_open_mode_t, portMUX_TYPE;
enum { ESP_OK, ESP_ERR_NVS_NOT_FOUND, NVS_READONLY, NVS_READWRITE, pdPASS, configMAX_PRIORITIES=25,
       CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=6144, CONFIG_BT_NIMBLE_PINNED_TO_CORE=0,
       portMUX_INITIALIZER_UNLOCKED, BLE_HS_IO_NO_INPUT_OUTPUT, BLE_SM_PAIR_KEY_DIST_ENC,
       BLE_SM_PAIR_KEY_DIST_ID=4, BLE_ERR_REM_USER_CONN_TERM, BLE_HCI_ADV_RPT_EVTYPE_NONCONN_IND,
       BLE_HS_EDONE, BLE_HS_EALREADY, BLE_HS_ENOENT, BLE_GAP_REPEAT_PAIRING_IGNORE,
       BLE_GAP_EVENT_CONNECT, BLE_GAP_EVENT_DISCONNECT, BLE_GAP_EVENT_DISC,
       BLE_GAP_EVENT_DISC_COMPLETE, BLE_GAP_EVENT_REPEAT_PAIRING, BLE_GAP_EVENT_ENC_CHANGE,
       BLE_GAP_EVENT_NOTIFY_RX, BLE_HS_CONN_HANDLE_NONE=65535, BLE_GATT_CHR_PROP_NOTIFY=16 };
#define portENTER_CRITICAL(m) assert(*(m)==portMUX_INITIALIZER_UNLOCKED)
#define portEXIT_CRITICAL(m) ((void)0)
#define vTaskDelete(arg) ((void)0)
#define strlcpy(dst,src,n) snprintf(dst,n,"%s",src)
#define BLE_UUID16_DECLARE(x) (x)
#define OS_MBUF_PKTLEN(m) ((m)->size)
#define ble_uuid_u16(u) (*(u))
typedef struct { uint8_t type,val[6]; } ble_addr_t;
typedef struct { uint16_t u; } UUID;
struct os_mbuf { int size; const uint8_t *data; };
struct ble_gap_conn_desc {
    uint16_t conn_handle;
    ble_addr_t peer_id_addr;
    struct { bool encrypted,bonded; } sec_state;
};
struct ble_gap_disc_desc { int event_type,length_data; const uint8_t *data; ble_addr_t addr; };
struct ble_gap_disc_params { int filter_duplicates; };
struct ble_gap_event {
    int type;
    struct ble_gap_disc_desc disc;
    struct { int status,conn_handle; } connect,enc_change;
    struct { struct ble_gap_conn_desc conn; } disconnect;
    struct { int conn_handle,attr_handle; struct os_mbuf *om; } notify_rx;
};
struct ble_hs_adv_fields {
    bool appearance_is_present;
    int appearance,num_uuids16;
    struct { uint16_t value; } uuids16[2];
    const uint8_t *name;
    unsigned name_len;
};
struct ble_store_key_sec { ble_addr_t peer_addr; };
struct ble_store_value_sec { int key_size,ltk,ediv,rand_num,authenticated; bool ltk_present; };
struct ble_gatt_attr { uint16_t offset; struct os_mbuf *om; };
struct ble_gatt_chr { uint16_t def_handle,val_handle,properties; UUID uuid; };
struct ble_gatt_dsc { uint16_t handle; UUID uuid; };
struct ble_gatt_error { int status; };
struct ble_gatt_svc { uint16_t start_handle,end_handle; };
struct ble_npl_event { void (*fn)(struct ble_npl_event *); };
static struct {
    void (*reset_cb)(int);
    void (*sync_cb)(void);
    int sm_io_cap,sm_bonding,sm_sc,sm_our_key_dist,sm_their_key_dist;
} ble_hs_cfg;
static int64_t now;
static int started,stopped,pairings,restores,terminations,stage,unpairs;
static bool keys_present,fault;
static struct ble_gap_conn_desc link;
static const ble_addr_t target={0,{1,2,3,4,5,6}};
static uint8_t memory[256];
static size_t length;
static int nvs_open(const char *space,int mode,int *h)
{
    assert(!strcmp(space,"pn_pager") || !strcmp(space,"pn_bond"));
    *h=1;
    return mode==NVS_READONLY && !length ? ESP_ERR_NVS_NOT_FOUND : 0;
}
static int nvs_get_blob(int h,const char *k,void *p,size_t *n)
{
    assert(!strcmp(k,"hid1") && *n==length);
    memcpy(p,memory,length);
    return 0;
}
static int nvs_set_blob(int h,const char *k,const void *p,size_t n)
{
    assert(!strcmp(k,"hid1") && n<=sizeof(memory));
    if (fault) return 1;
    length=n;
    memcpy(memory,p,n);
    return 0;
}
static uint32_t esp_rom_crc32_le(unsigned v,const uint8_t *p,size_t n)
{
    while (n--) v=(v*33)^*p++;
    return v;
}
#define nvs_commit(h) 0
#define nvs_close(h) ((void)0)
#define esp_timer_get_time() (now*1000)
#define ble_hs_util_ensure_addr(x) 0
#define ble_hs_id_infer_auto(x,out) (*(out)=0)
#define ble_npl_event_init(job,func,p) ((job)->fn=func)
#define ble_npl_eventq_put(queue,job) ((job)->fn(job))
#define ble_npl_event_deinit(job) ((job)->fn=NULL)
#define nimble_port_init() (++started,0)
#define nimble_port_stop() (++stopped,0)
#define nimble_port_deinit() 0
#define nimble_port_run() ((void)0)
#define xTaskCreatePinnedToCore(fn,...) ((void)fn,pdPASS)
void ble_store_config_init(void) {}
static int os_mbuf_copydata(struct os_mbuf *m,int offset,int n,void *dst)
{
    assert(offset>=0 && n>=0 && offset+n<=m->size);
    memcpy(dst,m->data+offset,n);
    return 0;
}
static int ble_hs_adv_parse_fields(struct ble_hs_adv_fields *f,const uint8_t *p,int n)
{
    *f=(struct ble_hs_adv_fields){.appearance_is_present=true,.appearance=p[0]<<6,
                                  .name=p+1,.name_len=n-1};
    return 0;
}
static int ble_store_read_peer_sec(const struct ble_store_key_sec *k,struct ble_store_value_sec *v)
{
    assert(!memcmp(&k->peer_addr,&target,sizeof(target)));
    *v=(struct ble_store_value_sec){.ltk_present=keys_present,.ltk=99,.key_size=16};
    return keys_present ? 0 : BLE_HS_ENOENT;
}
static int ble_gap_connect(int own,const ble_addr_t *address,int timeout,void *options,
                           int (*fn)(struct ble_gap_event*,void*),void *arg)
{
    assert(timeout>0 && !memcmp(address,&target,sizeof(target)));
    stage=1;
    return 0;
}
#define ble_gap_disc(own,ms,params,fn,arg) ((void)(params),0)
#define ble_gap_disc_cancel() ((void)0)
#define ble_gap_conn_cancel() ((void)0)
#define ble_gap_conn_find(h,out) (*(out)=link,0)
#define ble_gap_terminate(h,reason) (++terminations)
#define ble_gap_unpair(addr) (keys_present=false,++unpairs,0)
#define ble_gap_security_initiate(h) (++pairings,0)
#define ble_gap_encryption_initiate(h,n,k,...) (assert(k==99 && n==16),++restores,0)
#define ble_gattc_disc_svc_by_uuid(h,type,fn,arg) (assert(h==7 && type==0x1812),stage=2,0)
#define ble_gattc_disc_all_chrs(h,lo,hi,fn,arg) (assert(h==7 && lo==3 && hi==12),stage=3,0)
#define ble_gattc_read_long(h,attr,off,fn,arg) (assert(attr==5 && !off),stage=4,0)
#define ble_gattc_disc_all_dscs(h,lo,hi,fn,arg) (assert(lo==7 && hi==10),stage=5,0)
#define ble_gattc_read(h,attr,fn,arg) (assert(attr==9),stage=6,0)
#define ble_gattc_write_flat(h,attr,buf,n,fn,arg) (assert(attr==8 && n==2 && buf[0]==1 && !buf[1]),stage=7,0)
#include "ble_gatt.c"
#define service host_command
#include "ble.c"
#undef service

static const struct ble_gatt_error ok, done={BLE_HS_EDONE};
static BleView snapshot(bool reading,int expected)
{
    BleView v;
    assert(pager_poll(&v,reading)==expected);
    return v;
}
static void begin(void)
{
    assert(stage==1);
    link=(struct ble_gap_conn_desc){.conn_handle=7,.peer_id_addr=target};
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_CONNECT,.connect={0,7}},NULL);
    assert(stage==2 && !snapshot(false,0).connected);
    service(7,&ok,&(struct ble_gatt_svc){3,12},NULL);
    service(7,&done,NULL,NULL);
}
static void finish(bool malformed)
{
    keys_present=true;
    link.sec_state.encrypted=link.sec_state.bonded=true;
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_ENC_CHANGE,.enc_change={0,7}},NULL);
    assert(stage==3);
    characteristic(7,&ok,&(struct ble_gatt_chr){4,5,2,{0x2a4b}},NULL);
    characteristic(7,&ok,&(struct ble_gatt_chr){6,7,16,{0x2a4d}},NULL);
    characteristic(7,&ok,&(struct ble_gatt_chr){11,12,2,{0x2a4d}},NULL);
    characteristic(7,&done,NULL,NULL);
    assert(stage==4);
    uint8_t bytes[]={5,12,0x85,2,9,0xb5,9,0xb6,0x75,1,0x95,2,0x81,2};
    struct os_mbuf first={6,bytes},last={sizeof(bytes)-6,bytes+6};
    report_map(7,&ok,&(struct ble_gatt_attr){0,&first},NULL);
    report_map(7,&ok,&(struct ble_gatt_attr){malformed?9:6,&last},NULL);
    if (malformed) return;
    report_map(7,&done,NULL,NULL);
    assert(stage==5);
    descriptor(7,&ok,7,&(struct ble_gatt_dsc){8,{0x2902}},NULL);
    descriptor(7,&ok,7,&(struct ble_gatt_dsc){9,{0x2908}},NULL);
    descriptor(7,&done,7,NULL,NULL);
    assert(stage==6);
    struct os_mbuf id={2,(const uint8_t[]){2,1}};
    reference(7,&ok,&(struct ble_gatt_attr){0,&id},NULL);
    assert(stage==7 && !snapshot(false,0).connected);
    subscribed(7,&ok,NULL,NULL);
    assert(snapshot(false,0).connected && snapshot(false,0).paired);
}

static void drop(void)
{
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_DISCONNECT,.disconnect={link}},NULL);
    assert(!snapshot(false,0).connected);
}

static void key(int attr,uint8_t code)
{
    struct os_mbuf bytes={1,&code};
    now+=120;
    gap(&(struct ble_gap_event){.type=BLE_GAP_EVENT_NOTIFY_RX,.notify_rx={7,attr,&bytes}},NULL);
}

static void scan(void)
{
    struct ble_gap_event e={.type=BLE_GAP_EVENT_DISC,.disc={.addr=target}};
    uint8_t name[]={1,'P','a','g','e','r'};
    e.disc.data=name;
    e.disc.length_data=sizeof(name);
    gap(&e,NULL);
    assert(!snapshot(false,0).count);
    name[0]=15;
    gap(&e,NULL);
    gap(&e,NULL);
    BleView v=snapshot(false,0);
    assert(v.count==1 && !strcmp(v.devices[0],"Pager"));
    assert(!pager_action(BLE_PAIR,0));
}

int main(void)
{
    assert(pager_pause(false) && !started && snapshot(false,0).available);
    assert(!pager_action(BLE_ENABLE,1) && started==1);
    ble_hs_cfg.sync_cb();
    assert(snapshot(false,0).scanning);
    scan();
    begin();
    assert(pairings==1 && !restores);
    finish(true);
    assert(!snapshot(false,0).connected && terminations);
    drop();
    assert(!snapshot(false,0).paired && !keys_present);
    assert(!pager_action(BLE_SCAN,1));
    scan();
    begin();
    finish(false);
    assert(!strcmp(snapshot(true,0).peer,"Pager"));
    key(11,1);
    snapshot(true,0);
    key(7,1);
    key(7,1);
    snapshot(true,1);
    snapshot(true,0);
    key(7,0);
    key(7,2);
    snapshot(false,0);
    snapshot(true,0);
    key(7,0);
    key(7,2);
    now+=1600;
    snapshot(true,0);
    key(7,0);
    snapshot(false,0);
    assert(!pager_action(BLE_LEARN,1));
    key(7,1);
    assert(snapshot(false,0).conflict);
    assert(!pager_action(BLE_SWAP,1));
    assert(!strcmp(snapshot(false,0).keys[0],"下一曲"));
    assert(pager_pause(true) && pager_pause(true) && stopped==1 && snapshot(false,0).paused);
    assert(pager_action(BLE_SCAN,1)<0);
    loaded=false; // simulate new boot with the original NVS blob
    assert(pager_pause(false) && pager_pause(false) && started==2);
    ble_hs_cfg.sync_cb();
    begin();
    assert(restores==1 && pairings==2);
    finish(false);
    snapshot(true,0);
    key(7,1);
    snapshot(true,-1);
    drop();
    now+=4000;
    assert(snapshot(false,0).connecting);
    begin();
    finish(false);
    assert(!pager_action(BLE_DISCONNECT,0));
    drop();
    now+=30000;
    assert(!snapshot(false,0).connecting);
    assert(!pager_action(BLE_CONNECT,1));
    keys_present=false;
    begin();
    assert(!snapshot(false,0).connected && pairings==2);
    drop();
    assert(!pager_action(BLE_FORGET,1) && !snapshot(false,0).paired && !keys_present && unpairs>=2);
    assert(!pager_action(BLE_ENABLE,0) && !snapshot(false,0).enabled);
    fault=true;
    assert(pager_action(BLE_ENABLE,1)<0 && !snapshot(false,0).enabled);
    puts("BLE: scan, HID discovery, invalid offsets, bond, notifications, release, pause, reload, reconnect, disconnect, forget and NVS fault OK");
}
