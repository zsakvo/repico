#include "usb_sd.h"
#include "driver/sdmmc_host.h"
#include "driver/usb_serial_jtag.h"
#include "esp_private/usb_phy.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <stdarg.h>
#include "esp_http_server.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "diskio.h"
#include "diskio_sdmmc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "read_pico_sd.h"
#include "read_pico_board.h"
#include "sdmmc_cmd.h"
#include "tinyusb.h"
#include <string.h>
#include <stdatomic.h>

// One synchronous owner, from successful FatFS release through USB shutdown.
// 原厂挂载参数按值保留，绝不复用卸载时已释放的卡指针。
static sdmmc_host_t host;
static sdmmc_slot_config_t slot;
static sdmmc_card_t media;
static sdmmc_cid_t cid;
static uint32_t blocks;
static bool mounted, requested, released;
// Factory startup uses a separate probe task. Hold it before any FAT or SDMMC call.
static atomic_int mount_gate; // 0 boot barrier, 1 local, -1 prohibited
static int64_t last_io;
static usb_phy_handle_t serial_phy;
static enum { CLOSED, WAITING, ONLINE, EJECTING, EJECTED, FAULT } phase;

// The wireless BSP discards httpd_stop errors. Never export after a failed stop.
static atomic_bool wireless_fault;
esp_err_t pico_http_stop(httpd_handle_t handle)
{
    esp_err_t result = httpd_stop(handle);
    if (result) atomic_store(&wireless_fault,true);
    return result;
}

bool usb_share_ready(void)
{
    // A host may suspend Serial/JTAG. Only SET_CONFIGURATION grants MSC access.
    return !atomic_load(&wireless_fault) && mounted && read_pico_sd_present();
}

esp_err_t pico_sd_mount(const char *path, const sdmmc_host_t *h, const void *s,
                        const esp_vfs_fat_mount_config_t *config, sdmmc_card_t **out)
{
    if (strcmp(path,"/sdcard") || config->format_if_mount_failed || !s || !out)
        return ESP_ERR_INVALID_ARG;
    while (!atomic_load(&mount_gate)) vTaskDelay(pdMS_TO_TICKS(50));
    if (atomic_load(&mount_gate)!=1) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_vfs_fat_sdmmc_mount(path,h,s,config,out);
    mounted = err == ESP_OK;
    if (mounted) {
        host = *h;
        slot = *(const sdmmc_slot_config_t *)s;
        cid = (*out)->cid;
        blocks = (*out)->csd.capacity;
    }
    return err;
}

static bool bus_free(void)
{
    sdmmc_host_state_t state = {0};
    return sdmmc_host_get_state(&state)==ESP_OK && !state.host_initialized && !state.num_of_init_slots;
}

// The BSP's sync return value alone does not report VFS unmount failures.
esp_err_t pico_sd_unmount(const char *path, sdmmc_card_t *card)
{
    bool clean = false;
    if (requested && mounted && card && !strcmp(path,"/sdcard")) {
        BYTE volume = ff_diskio_get_pdrv_card(card);
        char drive[] = { (char)('0'+volume), ':', 0 };
        clean = volume < FF_VOLUMES && volume < 10 && card->csd.sector_size==512 &&
                blocks && read_pico_sd_present() && !sdmmc_get_status(card) &&
                disk_ioctl(volume,CTRL_SYNC,NULL)==RES_OK && f_mount(NULL,drive,0)==FR_OK;
    }
    // IDF 6.1 ff.c clears FatFs[vol] on the first detach. The VFS helper's
    // subsequent f_mount(NULL) sees no object and only VFS frees its allocation.
    mounted = false;
    esp_err_t err = esp_vfs_fat_sdcard_unmount(path,card);
    released = clean && !err && bus_free();
    return err;
}

static bool ready(void)
{
    if (phase != ONLINE) return false;
    if (tud_mounted() && !tud_suspended() && read_pico_sd_present()) return true;
    phase = FAULT;
    return false;
}

static bool sync_media(void)
{
    if (!ready()) return false;
    if (sdmmc_get_status(&media)==ESP_OK) return true;
    phase = FAULT;
    return false;
}

// TinyUSB dispatches these callbacks in our polling task. No deferred writes.
static int32_t sectors(uint8_t lun, uint32_t lba, uint32_t offset, void *buf, uint32_t size, bool write)
{
    uint32_t n = size/512;
    if (lun || offset || !buf || !n || size%512 || size>CONFIG_TINYUSB_MSC_BUFSIZE ||
        lba>=blocks || n>blocks-lba || !ready()) return TUD_MSC_RET_ERROR;
    esp_err_t err = write ? sdmmc_write_sectors(&media,buf,lba,n) : sdmmc_read_sectors(&media,buf,lba,n);
    last_io = esp_timer_get_time();
    if (!err && (!write || sync_media())) return size;
    phase = FAULT;
    return TUD_MSC_RET_ERROR;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t off, void *buf, uint32_t size)
{
    return sectors(lun,lba,off,buf,size,false);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t off, uint8_t *buf, uint32_t size)
{
    return sectors(lun,lba,off,buf,size,true);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
    return !lun && ready();
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *count, uint16_t *size)
{
    *count = !lun && ready() ? blocks : 0;
    *size = *count ? 512 : 0;
}

int32_t tud_msc_scsi_cb(uint8_t lun, const uint8_t cmd[16], void *buffer, uint16_t size)
{
    // SYNCHRONIZE CACHE (10). Other optional commands are unsupported.
    return !lun && cmd[0]==0x35 && !size && sync_media() ? 0 : TUD_MSC_RET_ERROR;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power, bool start, bool load_eject)
{
    if (lun || !sync_media()) return false;
    if (!start && load_eject) phase = EJECTING;
    return true;
}

void tud_msc_scsi_complete_cb(uint8_t lun, const uint8_t cmd[16])
{
    if (!lun && phase==EJECTING && cmd[0]==SCSI_CMD_START_STOP_UNIT) phase = EJECTED;
}

void tud_mount_cb(void)
{
    if (phase==WAITING) {
        last_io = esp_timer_get_time();
        phase = ONLINE;
    }
    else if (phase==ONLINE || phase==EJECTING) phase = FAULT;
}

void tud_umount_cb(void)
{
    if (phase==ONLINE || phase==EJECTING) phase = FAULT;
}

void tud_suspend_cb(bool remote)
{
    tud_umount_cb(); // No independent VBUS GPIO. Suspend is never evidence of eject.
}

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4])
{
    memcpy(vendor,"PicoNext",8);
    memcpy(product,"SD Card         ",16);
    memcpy(revision,"0.01",4);
}

const uint8_t *tud_descriptor_device_cb(void)
{
    static const tusb_desc_device_t descriptor = {
        .bLength=sizeof(descriptor), .bDescriptorType=TUSB_DESC_DEVICE, .bcdUSB=0x0200,
        .bMaxPacketSize0=64, .idVendor=TINYUSB_ESPRESSIF_VID, .idProduct=0x4002,
        .bcdDevice=0x0100, .iManufacturer=1, .iProduct=2, .bNumConfigurations=1
    };
    return (const uint8_t *)&descriptor;
}

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    static const uint8_t descriptor[] = {
        TUD_CONFIG_DESCRIPTOR(1,1,0,TUD_CONFIG_DESC_LEN+TUD_MSC_DESC_LEN,TUSB_DESC_CONFIG_ATT_SELF_POWERED,100),
        TUD_MSC_DESCRIPTOR(0,0,1,0x81,64)
    };
    return index ? NULL : descriptor;
}

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    static const uint16_t english[] = {0x0304,0x0409};
    static const uint16_t maker[] = {0x0312,'P','i','c','o','N','e','x','t'};
    static const uint16_t product[] = {0x0318,'P','i','c','o','N','e','x','t',' ','S','D'};
    return index==0 ? english : index==1 ? maker : index==2 ? product : NULL;
}

// Reboot during an uncertain session requires the same explicit recovery gesture.
static int marker(int value)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("pico_next_usb",value<0 ? NVS_READONLY : NVS_READWRITE,&h);
    if (err) return value<0 && err==ESP_ERR_NVS_NOT_FOUND ? 0 : -1;
    uint8_t pending = 1;
    if (value>=0) {
        err = nvs_set_u8(h,"pending",value);
        if (!err) err = nvs_commit(h);
    }
    if (!err) err = nvs_get_u8(h,"pending",&pending);
    nvs_close(h);
    if (value<0 && err==ESP_ERR_NVS_NOT_FOUND) return 0;
    return err || pending>1 ? -1 : pending;
}

bool usb_recover(UsbConfirm confirm, void *ctx)
{
    int pending = marker(-1);
    if (pending==1) {
        while (!confirm(ctx,true)) vTaskDelay(pdMS_TO_TICKS(20));
        pending = marker(0);
    }
    atomic_store(&mount_gate,pending==0 ? 1 : -1);
    return pending==0;
}

static bool start_bus(usb_phy_handle_t *phy)
{
    const usb_phy_config_t conf = {
        .controller=USB_PHY_CTRL_OTG, .target=USB_PHY_TARGET_INT,
        .otg_mode=USB_OTG_MODE_DEVICE, .otg_speed=USB_PHY_SPEED_FULL
    };
    if (serial_phy && usb_del_phy(serial_phy)) return false;
    serial_phy = NULL;
    return usb_new_phy(&conf,phy)==ESP_OK;
}

// The shared D+/D- pair needs a visible detach between the two device identities.
static bool detach_bus(void)
{
    if (!tud_disconnect()) return false;
    vTaskDelay(pdMS_TO_TICKS(250));
    return true;
}

static bool stop_bus(usb_phy_handle_t phy)
{
    if (tud_inited() && (!detach_bus() || !tusb_deinit(0))) return false;
    if (phy && usb_del_phy(phy)) return false;
    const usb_phy_config_t serial = {
        .controller=USB_PHY_CTRL_SERIAL_JTAG, .target=USB_PHY_TARGET_INT
    };
    return !usb_new_phy(&serial,&serial_phy);
}

static void poll_bus(UsbConfirm confirm, void *ctx)
{
    int64_t started = esp_timer_get_time();
    int64_t next_check = 0;
    int64_t eject_deadline = 0;
    while (phase!=FAULT && phase!=EJECTED) {
        tud_task_ext(5,false);
        int64_t now = esp_timer_get_time();
        if (phase==EJECTING && !eject_deadline) eject_deadline = now+2000000;
        if (now<next_check || phase==EJECTED || phase==FAULT) continue;
        next_check = now+20000;
        // Until configuration no sector callbacks can succeed. After it even a
        // brief disconnect is uncertain, while an idle configured host is normal.
        if (phase==WAITING) {
            if (now-started>=15000000 || !read_pico_sd_present() || confirm(ctx,false)) return;
        } else if (!read_pico_sd_present() || !tud_mounted() || tud_suspended() ||
                   (eject_deadline && now>eject_deadline)) phase = FAULT;
        else if (phase==ONLINE && confirm(ctx,false) && now-last_io>=1500000 && sync_media())
            phase = EJECTED;
        vTaskDelay(1);
    }
}

static int quiet(const char *fmt, va_list args)
{
    return 0;
}

static UsbResult share_session(UsbConfirm confirm, void *ctx)
{
    requested = true;
    released = false;
    esp_err_t err = read_pico_sd_sync();
    requested = false;
    if (err || !released) return USB_BLOCKED;
    if (!read_pico_sd_present() || sdmmc_host_init()!=ESP_OK)
        return bus_free() ? USB_CANCELLED : USB_BLOCKED;
    UsbResult result = USB_CANCELLED;
    bool marked = false;
    memset(&media,0,sizeof(media));
    if (sdmmc_host_init_slot(host.slot,&slot) || sdmmc_card_init(&host,&media) ||
        media.csd.sector_size!=512 || media.csd.capacity!=blocks ||
        memcmp(&media.cid,&cid,sizeof(cid)) || !read_pico_sd_present()) goto finish;
    if (marker(1)!=1) {
        result = USB_BLOCKED;
        goto finish;
    }
    marked = true;
    usb_phy_handle_t phy = NULL;
    const tusb_rhport_init_t init = {.role=TUSB_ROLE_DEVICE,.speed=TUSB_SPEED_FULL};
    ESP_LOGI("usb","Switching to MSC, Serial/JTAG SOF=%d",usb_serial_jtag_is_connected());
    vprintf_like_t logger = esp_log_set_vprintf(quiet);
    phase = WAITING;
    if (start_bus(&phy) && tusb_rhport_init(0,&init) && detach_bus() && tud_connect()) {
        poll_bus(confirm,ctx);
        if (phase==WAITING) result = USB_NO_HOST;
        else result = phase==EJECTED && read_pico_sd_present() ? USB_OK : USB_INTERRUPTED;
    }
    phase = CLOSED;
    // Never restore a Serial/JTAG writer before its PHY has been recovered.
    if (!stop_bus(phy)) result = USB_BLOCKED;
    else esp_log_set_vprintf(logger);
finish:
    if (sdmmc_host_deinit() || !bus_free()) return USB_BLOCKED;
    if (result==USB_INTERRUPTED) {
        while (!confirm(ctx,true)) vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (result==USB_BLOCKED || (marked && marker(0)!=0)) return USB_BLOCKED;
    return result;
}

UsbResult usb_share(UsbConfirm confirm, void *ctx)
{
    if (atomic_load(&wireless_fault) || atomic_exchange(&mount_gate,-1)!=1) return USB_BLOCKED;
    UsbResult result = share_session(confirm,ctx);
    if (result!=USB_BLOCKED) atomic_store(&mount_gate,1);
    return result;
}
