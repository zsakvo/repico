// Host-side fault injection for the exact adapter used by the USB build.
// Stubs model ownership, not USB transport, timing or real media.
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#define ESP_OK 0
#define ESP_ERR_INVALID_ARG -3
#define ESP_ERR_INVALID_STATE -5
#define ESP_ERR_NVS_NOT_FOUND -4
#define FF_VOLUMES 3
#define CTRL_SYNC 0
#define RES_OK 0
#define FR_OK 0
#define CONFIG_TINYUSB_MSC_BUFSIZE 2048
#define TUD_MSC_RET_ERROR -1
#define SCSI_CMD_START_STOP_UNIT 27
#define TUSB_DESC_DEVICE 1
#define TINYUSB_ESPRESSIF_VID 0x303a
#define TUD_CONFIG_DESCRIPTOR(...) 0
#define TUD_MSC_DESCRIPTOR(...) 0
#define NVS_READONLY 1
#define NVS_READWRITE 2
#define USB_PHY_CTRL_OTG 1
#define USB_PHY_TARGET_INT 1
#define USB_OTG_MODE_DEVICE 1
#define USB_PHY_SPEED_FULL 1
#define USB_PHY_CTRL_SERIAL_JTAG 2
#define TUSB_ROLE_DEVICE 1
#define TUSB_SPEED_FULL 1
#define pdMS_TO_TICKS(t) (t)
typedef int esp_err_t, nvs_handle_t, sdmmc_slot_config_t, sdmmc_cid_t;
typedef uint8_t BYTE;
typedef void *usb_phy_handle_t;
typedef struct { int slot; } sdmmc_host_t;
typedef struct { int idVendor, idProduct, bcdDevice, bNumConfigurations, bLength,
    bDescriptorType, bcdUSB, bMaxPacketSize0, iManufacturer, iProduct; } tusb_desc_device_t;
typedef struct { int controller,target,otg_mode,otg_speed; } usb_phy_config_t;
typedef struct { int role,speed; } tusb_rhport_init_t;
typedef struct { int host_initialized,num_of_init_slots; } sdmmc_host_state_t;
typedef struct { bool format_if_mount_failed; } esp_vfs_fat_mount_config_t;
typedef struct { int cid; struct { int sector_size; uint32_t capacity; } csd; } sdmmc_card_t;

enum Scenario {
    EJECT, MANUAL, IDLE_EJECT, NO_SOF, WAIT, SUSPEND, UNPLUG, RECONNECT, NO_CARD, RESET, WRITE,
    READ, STALL, LOST_ACK, STATUS, VOLUME, SYNC, FAT, UNMOUNT, STILL_ON,
    HOST, SLOT, INIT, REPLACE, RESIZE, PHY, USB, CONNECT_FAIL, NVS, BUS_STOP, PHY_STOP, SERIAL_FAIL,
    HOST_STOP, MARKER_CLEAR, COUNT
};

static int scenario, callbacks, recovery, raw, exports, pending, confirmations;
static int64_t us, detached_at;
static int drive, detaches, connects, restored;
typedef int (*vprintf_like_t)(const char*,va_list);
static int log_output(const char *fmt,va_list args) { return 0; }
static vprintf_like_t writer=log_output;
static vprintf_like_t esp_log_set_vprintf(vprintf_like_t next)
{
    vprintf_like_t old=writer;
    writer=next;
    return old;
}
#define ESP_LOGI(tag,fmt,arg) do { assert(writer==log_output); (void)(arg); } while(0)
static bool fs, enabled, card, up, configured;
static sdmmc_card_t sd = { 42, {512, 1024} };
static uint8_t data[2048];
typedef void *httpd_handle_t;
static int httpd_stop(httpd_handle_t h) { return !h; }
static bool usb_serial_jtag_is_connected(void) { return scenario!=NO_SOF && scenario!=WAIT; }
static bool read_pico_sd_present(void) { return card; }
static int64_t esp_timer_get_time(void) { return us; }
static void vTaskDelay(int ticks);
static int sdmmc_host_get_state(sdmmc_host_state_t *s)
{
    if (enabled) *s=(sdmmc_host_state_t){1,1};
    return 0;
}
static int esp_vfs_fat_sdmmc_mount(const char *path, const void *a, const void *b,
                                   const void *c, sdmmc_card_t **out)
{
    assert(!strcmp(path,"/sdcard") && !enabled && !fs && !up);
    enabled=fs=true;
    *out=&sd;
    return 0;
}
static int esp_vfs_fat_sdcard_unmount(const char *path, sdmmc_card_t *c)
{
    assert(!up && enabled && c==&sd && !strcmp(path,"/sdcard"));
    enabled=scenario==STILL_ON;
    return scenario==UNMOUNT;
}
static int read_pico_sd_sync(void);
static BYTE ff_diskio_get_pdrv_card(sdmmc_card_t *c) { return scenario==VOLUME ? 255 : drive; }
static int disk_ioctl(BYTE n,int cmd, void *p) { assert(n==drive && cmd==CTRL_SYNC); return scenario==SYNC; }
static int f_mount(void *p,const char *path,int option)
{
    assert(!p && !strcmp(path,drive ? "1:" : "0:") && !option && fs && !up);
    fs=scenario==FAT;
    return fs;
}
static int sdmmc_get_status(sdmmc_card_t *c) { assert(enabled); return scenario==STATUS; }
static int sdmmc_host_init(void)
{
    assert(!enabled && !fs);
    enabled=scenario!=HOST;
    return !enabled;
}
static int sdmmc_host_deinit(void)
{
    assert(enabled && !fs);
    enabled=scenario==HOST_STOP;
    return enabled;
}
static int sdmmc_host_init_slot(int slot,const sdmmc_slot_config_t *s)
{
    assert(enabled && slot==3 && *s==7);
    return scenario==SLOT;
}
static int sdmmc_card_init(sdmmc_host_t *h,sdmmc_card_t *c)
{
    *c=sd;
    if (scenario==REPLACE) c->cid++;
    if (scenario==RESIZE) c->csd.capacity--;
    return scenario==INIT;
}
static int sdmmc_read_sectors(sdmmc_card_t *c,void *b,uint32_t lba,uint32_t n)
{
    assert(!fs && enabled && up && pending && card && configured);
    assert(c!=&sd && c->cid==sd.cid && b && n>0 && n<=4 && (uint64_t)lba+n<=sd.csd.capacity);
    raw++;
    return scenario==READ;
}
static int sdmmc_write_sectors(sdmmc_card_t *c,void *b,uint32_t lba,uint32_t n)
{
    assert(!sdmmc_read_sectors(c,b,lba,n));
    return scenario==WRITE;
}
static int nvs_open(const char *ns,int mode,int *h)
{
    assert(!strcmp(ns,"pico_next_usb"));
    *h=1;
    return scenario==NVS;
}
static int nvs_get_u8(int h,const char *key,uint8_t *v) { *v=pending; return 0; }
static int nvs_set_u8(int h,const char *key,uint8_t v)
{
    if (!v && scenario==MARKER_CLEAR) return 1;
    pending=v;
    return 0;
}
static int nvs_commit(int h) { return 0; }
static void nvs_close(int h) {}
static int usb_new_phy(const usb_phy_config_t *conf,usb_phy_handle_t *p)
{
    assert(writer!=log_output);
    if (conf->controller==USB_PHY_CTRL_OTG && scenario==PHY) return 1;
    if (conf->controller==USB_PHY_CTRL_SERIAL_JTAG) {
        if (scenario==SERIAL_FAIL) return 1;
        if (exports) assert(!up && us-detached_at>=250000);
        ++restored;
    }
    *p=&card;
    return 0;
}
static int usb_del_phy(usb_phy_handle_t h) { return scenario==PHY_STOP; }
static bool tusb_rhport_init(int port,const tusb_rhport_init_t *init)
{
    assert(enabled && pending && !fs && !up);
    up=scenario!=USB;
    exports+=up;
    return up;
}
static bool tud_inited(void) { return up; }
static bool tud_mounted(void) { return configured; }
static bool tud_suspended(void) { return false; }
static bool tud_disconnect(void)
{
    assert(up && writer!=log_output);
    detached_at=us;
    ++detaches;
    return true;
}
static bool tud_connect(void)
{
    assert(up && writer!=log_output && us-detached_at>=250000);
    ++connects;
    return scenario!=CONNECT_FAIL;
}
static bool tusb_deinit(int port) { up=scenario==BUS_STOP; return !up; }
static void tud_task_ext(int ms,bool isr);
#include "../usb/components/usb_sd/usb_sd.c"

static int delayed;
static void vTaskDelay(int ticks)
{
    us += 1000*ticks;
    if (ticks==50) {
        assert(!up && !enabled && !fs && pending && !atomic_load(&mount_gate));
        if (++delayed==5) atomic_store(&mount_gate,-1);
    }
}

static int read_pico_sd_sync(void)
{
    pico_sd_unmount("/sdcard",&sd);
    return 0; // BSP deliberately masks unmount errors
}

static bool confirm(void *ctx,bool fault)
{
    if (fault) {
        assert(!up && !enabled && pending && atomic_load(&mount_gate)!=1);
        assert(tud_msc_write10_cb(0,0,0,data,512)<0);
        return ++recovery==5;
    }
    if (scenario==MANUAL) {
        confirmations++;
        return true;
    }
    return false;
}

static void tud_task_ext(int ms,bool isr)
{
    assert(up && ++callbacks<2000 && writer==quiet && connects==1);
    us+=250000;
    if (scenario==WAIT) {
        assert(tud_msc_write10_cb(0,0,0,data,512)<0);
        return;
    }
    if (scenario==IDLE_EJECT && callbacks==2) {
        us+=130000000;
        return;
    }
    if (callbacks==1) {
        assert(tud_msc_read10_cb(0,0,0,data,512)<0);
        configured=true;
        tud_mount_cb();
        return;
    }
    if (callbacks==2) {
        if (scenario==SUSPEND) tud_suspend_cb(false);
        else if (scenario==UNPLUG) tud_umount_cb();
        else if (scenario==RECONNECT) tud_mount_cb();
        else if (scenario==NO_CARD) card=false;
        else if (scenario==RESET) configured=false;
        else if (scenario==STALL) return;
        else {
            assert((tud_msc_read10_cb(0,1,0,data,512)<0)==(scenario==READ));
            if (scenario==READ) return;
            assert((tud_msc_write10_cb(0,1023,0,data,512)<0)==(scenario==WRITE));
        }
        return;
    }
    if (scenario==STALL && callbacks==530) tud_umount_cb();
    if (scenario==MANUAL || scenario==STALL) return;
    if (callbacks==3) {
        assert(tud_msc_start_stop_cb(0,0,false,true));
        assert(tud_msc_write10_cb(0,0,0,data,512)<0);
        return;
    }
    if (scenario!=LOST_ACK) {
        uint8_t cmd[16]={SCSI_CMD_START_STOP_UNIT};
        tud_msc_scsi_complete_cb(0,cmd);
    }
}

int main(void)
{
    for (scenario=0; scenario<COUNT; ++scenario) {
        serial_phy=NULL;
        writer=log_output;
        drive=scenario%2; // SD-only systems normally use drive 0.
        detaches=connects=restored=0;
        atomic_store(&mount_gate,1);
        fs=enabled=up=configured=false;
        card=true;
        callbacks=recovery=raw=exports=pending=confirmations=0;
        sdmmc_host_t h={3};
        int s=7;
        sdmmc_card_t *out;
        esp_vfs_fat_mount_config_t c={0};
        assert(pico_sd_mount("/flash",&h,&s,&c,&out));
        c.format_if_mount_failed=true;
        assert(pico_sd_mount("/sdcard",&h,&s,&c,&out));
        c.format_if_mount_failed=false;
        assert(!pico_sd_mount("/sdcard",&h,&s,&c,&out));
        UsbResult result=usb_share(confirm,NULL);
        if (scenario<=NO_SOF) assert(result==USB_OK && exports==1 && !pending);
        else if (scenario==WAIT) assert(result==USB_NO_HOST && !recovery && !raw && !pending);
        else if (scenario==CONNECT_FAIL) assert(result==USB_CANCELLED && !raw && !pending);
        else if (scenario<STATUS) assert(result==USB_INTERRUPTED && recovery==5 && !pending);
        else if (scenario>=HOST && scenario<=USB) assert(result==USB_CANCELLED && !exports);
        else assert(result==USB_BLOCKED);
        if (scenario==MANUAL) assert(confirmations>=6);
        if (scenario>=STATUS && scenario<=NVS && scenario!=CONNECT_FAIL) assert(!raw && !exports);
        if (scenario==SERIAL_FAIL || scenario==BUS_STOP || scenario==PHY_STOP)
            assert(writer==quiet && pending && !restored);
        else {
            assert(writer==log_output);
            if (exports) assert(restored==1 && connects==1 && detaches==2);
        }
        if (result!=USB_BLOCKED) assert(!up && !enabled);
        assert((atomic_load(&mount_gate)==1)==(result!=USB_BLOCKED));
    }

    scenario=EJECT;
    enabled=up=fs=false;
    recovery=0;
    pending=1;
    atomic_store(&mount_gate,0);
    sdmmc_host_t h={3};
    int slot=7;
    sdmmc_card_t *out;
    esp_vfs_fat_mount_config_t c={0};
    assert(pico_sd_mount("/sdcard",&h,&slot,&c,&out)==ESP_ERR_INVALID_STATE);
    assert(delayed==5 && !enabled && !fs);
    assert(!usb_share_ready());
    mounted=true;
    assert(!pico_http_stop(&slot) && usb_share_ready());
    assert(pico_http_stop(NULL) && !usb_share_ready());
    assert(usb_share(confirm,NULL)==USB_BLOCKED);
    atomic_store(&wireless_fault,false);
    scenario=NVS;
    assert(!usb_recover(confirm,NULL) && atomic_load(&mount_gate)<0);
    scenario=EJECT;
    pending=2;
    assert(!usb_recover(confirm,NULL) && atomic_load(&mount_gate)<0);
    pending=1;
    atomic_store(&mount_gate,0);
    assert(usb_recover(confirm,NULL) && recovery==5 && !pending);
    enabled=up=configured=card=true;
    pending=1;
    blocks=1024;
    unsigned count=0;
    for (int state=CLOSED;state<=FAULT;++state)
    for (int lun=0;lun<3;++lun)
    for (int off=0;off<=2;++off)
    for (unsigned sector=0;sector<=1026;sector+=3)
    for (unsigned n=0;n<=10;++n) {
        phase=state;
        uint32_t size=n*256;
        bool legal=state==ONLINE && lun==0 && !off && size && size<=2048 &&
                   !(size%512) && sector+size/512<=1024;
        int before=raw;
        assert((tud_msc_write10_cb(lun,sector,off,data,size)>0)==legal);
        assert(raw-before==legal);
        assert(tud_msc_write10_cb(lun,UINT32_MAX,off,data,512)<0);
        ++count;
    }
    const tusb_desc_device_t *desc=(const tusb_desc_device_t *)tud_descriptor_device_cb();
    assert(desc->iProduct==2 && desc->iManufacturer==1);
    const uint16_t *name=tud_descriptor_string_cb(desc->iProduct,0x409);
    assert(name && name[0]==0x0318 && name[1]=='P' && name[11]=='D');
    assert(!tud_descriptor_string_cb(3,0));
    printf("USB adapter: %d fault/session scenarios, %u state and range combinations passed\n",COUNT,count);
}
