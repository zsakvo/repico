#include "device.h"
#include "read_pico_transfer.h"
#include "esp_vfs_fat.h"
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

static read_pico_transfer_status_t status;
static int64_t next_poll;
static int mode;

static uint64_t space(void *root)
{
    uint64_t total, available;
    return esp_vfs_fat_info(root,&total,&available) == ESP_OK ? available : 0;
}

static void publish(SharedModel *m)
{
    read_pico_transfer_get_status(&status);
    m->transfer_mode = mode;
    m->wifi = m->transfer_ready = status.network_ready;
    m->transfer_ssid = mode == 1 ? status.ssid : status.wifi_ssid;
    m->transfer_password = mode == 1 ? READ_PICO_TRANSFER_PASSWORD : "";
    m->transfer_url = status.url;
    m->received_count = status.done_count;
}

// Isolate the vendor upload cleanup and overwrite policy from public files.
static bool inbox(char path[RD_PATH], const char *root, const char *kind)
{
    char dir[RD_PATH];
    if (!path_join(dir,root,kind) || (mkdir(dir,0755) && errno != EEXIST)) return false;
    return path_join(path,dir,"PicoNext") && (!mkdir(path,0755) || errno==EEXIST);
}

static int wireless(Device *d, int request)
{
    SharedModel *m = &d->model;
    if (!request) {
        if (!mode) return RD_OK;
        read_pico_transfer_stop();
        publish(m);
        if (status.changed_count) d->scan_requested = true;
        m->transferring = false;
        m->transfer_password = m->transfer_url = m->transfer_ssid = "";
        m->transfer_mode = mode = 0;
        memset(&status,0,sizeof(status));
        return RD_OK;
    }
    if (request < 0) {
        if (!mode || d->now < next_poll) return RD_OK;
        next_poll = d->now + 500;
        read_pico_transfer_service_poll();
        read_pico_transfer_status_t before = status;
        publish(m);
        if (status.state == READ_PICO_TRANSFER_UPLOADING) d->last_input = d->now;
        if (status.state != before.state || status.done_count != before.done_count ||
            strcmp(status.url,before.url)) {
            d->dirty = true;
            if (status.state == READ_PICO_TRANSFER_ERROR) device_notice(d,"传输失败，请检查网络和存储");
        }
        return RD_OK;
    }
    if (mode || !d->library || request > 2 || d->book || d->script) return RD_RANGE;
    bool sd = m->sd_ready;
    char *root = sd ? d->sources.sd : d->sources.flash;
    if (!*root) return RD_IO;
    char books[RD_PATH], fonts[RD_PATH];
    if (!inbox(books,root,"books") || (sd && !inbox(fonts,root,"fonts"))) return RD_IO;
    read_pico_transfer_cfg_t cfg = {
        .mode=request == 1 ? READ_PICO_TRANSFER_MODE_AP : READ_PICO_TRANSFER_MODE_STA,
        .root_dir=books, .font_dir=sd ? fonts : NULL, .is_flash=!sd,
        .file_limit=256u * 1024 * 1024, .free_bytes_cb=space, .free_bytes_ctx=root
    };
    if (read_pico_transfer_start(&cfg) != ESP_OK) {
        memset(&status,0,sizeof(status));
        m->transfer_password = m->transfer_url = m->transfer_ssid = "";
        m->wifi = m->transfer_ready = false;
        return RD_IO;
    }
    mode = request;
    m->transferring = true;
    publish(m);
    return RD_OK;
}

void board_enable_transfer(Device *d)
{
    d->transfer = wireless;
}

// Scope the factory credential service to this firmware's private namespace.
#include "nvs.h"
esp_err_t pico_next_transfer_nvs_open(const char *name, nvs_open_mode_t access, nvs_handle_t *out)
{
    if (!name || strcmp(name,"rp_wifi")) return ESP_ERR_INVALID_ARG;
    return nvs_open("pico_next_wifi",access,out);
}
