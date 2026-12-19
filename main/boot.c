#include "board.h"
#include "cJSON.h"
#include "app_install.h"
#include "app_publish.h"
#include "device.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "nvs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define SD_ROOT "/sdcard"
#define FLASH_ROOT "/flash"

bool mount_internal(void);
void board_credential(Lock *lock);
void board_enable_transfer(Device *d);
void board_enable_network(Device *d);
bool board_welcome(bool complete);
int board_font_download(int command, int *progress);
static bool store_grant(GrantOp op,const char *key,AppGrant *record)
{
    nvs_handle_t h;
    if (nvs_open("pn_grants",op==GRANT_READ ? NVS_READONLY : NVS_READWRITE,&h)!=ESP_OK)
        return false;
    size_t size=sizeof(*record);
    esp_err_t err;
    if (op==GRANT_READ) err=nvs_get_blob(h,key,record,&size);
    else {
        err=op==GRANT_DELETE ? nvs_erase_key(h,key) : nvs_set_blob(h,key,record,size);
        if (err==ESP_OK) err=nvs_commit(h);
    }
    nvs_close(h);
    return err==ESP_OK && size==sizeof(*record);
}

static Board board;
static QueueHandle_t catalogs;
static TaskHandle_t worker;
typedef struct { Catalog *value; bool present, mounted; } Publication;

static bool media_changed(const Publication *p)
{
    read_pico_sd_info_t current;
    read_pico_sd_get_info(&current);
    return current.present != p->present || current.mounted != p->mounted;
}

static bool same_card(void *context)
{
    return !media_changed(context);
}

static void install_apps(Device *d, Publication *media)
{
    extern const uint8_t _binary_apps_bin_start[], _binary_apps_bin_end[];
    AppStats stats;
    int result=app_install(d->library,SD_ROOT,_binary_apps_bin_start,
        _binary_apps_bin_end-_binary_apps_bin_start,same_card,media,&stats);
    ESP_LOGI("apps","installed=%d existing=%d failed=%d scanned=%d status=%d",
             stats.installed,stats.existing,stats.failed,d->library->apps,result);
    if (!same_card(media)) {
        d->scan_requested=true;
        return;
    }
    d->model.app_count=d->library->apps;
    if (!result && d->library->skipped_apps) device_notice(d,"已跳过旧版或无效的应用包");
    if (result==RD_END) device_notice(d,"已保留存储卡上的同名应用");
    if (result<0) device_notice(d,"部分应用未能安装，请检查存储卡");
}

static void scan_worker(void *arg)
{
    Sources *s = arg;
    bool flash = mount_internal();
    if (!flash) ESP_LOGW("storage","Internal FAT unavailable, left unchanged");
    read_pico_sd_info_t info;
    for (;;) {
        while (read_pico_sd_get_info(&info) == ESP_ERR_NOT_FINISHED) vTaskDelay(pdMS_TO_TICKS(20));
        bool present = info.present;
        bool sd = info.mounted;
        if (!sd) ESP_LOGW("storage","SD unavailable, retaining existing media");
        bool writable = sources_init(s,sd ? SD_ROOT : NULL,flash ? FLASH_ROOT : NULL);
        if (!writable) s->cache[0] = 0;
        Publication result = {catalog_scan(s),present,sd};
        ESP_LOGI("storage","Minimum worker stack free=%u bytes",
                 (unsigned)uxTaskGetStackHighWaterMark(NULL));
        if (media_changed(&result)) {
            catalog_free(result.value);
        } else {
            // Exactly one handoff in each direction. Only the UI polls the card
            // while it owns the library, including during transfers and rescans.
            xQueueSend(catalogs,&result,portMAX_DELAY);
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        }
        read_pico_sd_remount();
    }
}

// Cooperative I/O cancellation. Avoid launching a second I2C or storage owner.
// 仅受理取消。翻页和其他触摸不应透传到尚未显示的书页。
static bool poll_open(void *context)
{
    Device *d = context;
    if (d->open_cancelled) return true;
    int64_t now = esp_timer_get_time()/1000;
    if (now < d->next_open_poll) return false;
    d->next_open_poll = now + 15;
    d->now = now;
    d->clock = time(NULL);
    if (board_key(&board,false,now)) d->open_cancelled = true;
    SharedEvent event;
    if (gesture(&d->gesture,board_sample(&board),now,&event) &&
        (event.type==EV_HOME || event.type==EV_BACK ||
         event.type==EV_PREV || event.type==EV_NEXT)) d->open_cancelled = true;
    if (!d->open_cancelled && !d->open_overlay && now - d->open_started >= 1200) {
        d->open_overlay = d->dirty = true;
        if (device_draw(d) == DISPLAY_ERROR) d->open_cancelled = true;
    }
    if (now >= d->next_open_yield) {
        d->next_open_yield = now + 128;
        vTaskDelay(1);
    }
    if (d->model.sd_ready) {
        // get_info latches an observed removal until the scanner remounts.
        // 短时拔卡也必须作废本次挂载，避免用户操作继续写入。
        read_pico_sd_info_t card;
        read_pico_sd_get_info(&card);
        if (!card.present || !card.mounted) {
            d->open_cancelled = true;
            d->scan_requested = true;
        }
    }
    return d->open_cancelled;
}

static void interact(Device *d, int64_t ms, const Publication *media)
{
    if (board_key(&board,d->sleeping,ms)) {
        if (d->sleeping) device_event(d,(SharedEvent){.type=EV_HOME});
        else if (!d->lock.locked) device_action(d,(SharedAction){.type=ACT_SLEEP});
    }
    Input sample = board_sample(&board);
    if (board.tail.first.kind) {
        // A press that began in the hold keeps the restricted dispatch until release.
        if (!media || !d->display->valid || d->dirty || !d->gesture.first.kind) d->gesture.handled = true;
        SharedEvent e;
        if (gesture(&d->gesture,sample,ms,&e) && sample.kind==INPUT_UP && media && !media_changed(media)) {
            unsigned applied = !board.early || device_turn_hit(d,e) ? device_captured(d,&e,1) : 0;
            ESP_LOGI("pico","Hold tail applied=%u",applied);
        }
        if (!d->gesture.first.kind) board.tail = (Gesture){0};
    } else if (d->display->valid) device_input(d,sample);
    if (d->scan_requested || !media || d->sleeping || d->lock.locked ||
        d->ui.route!=UI_READER || d->ui.panel || !d->book) board_release_panel();
    if (d->scan_requested) return;
    board.watch = media && d->library && !d->gesture.first.kind && !d->sleeping &&
                  !d->lock.locked && (!d->script || (!d->ui.wifi_return && script_capture_safe(d->script))) &&
                  !d->model.file_busy && !d->model.transferring;
    if (!board.input_us) board.input_us=ms*1000;
    DisplayResult state = device_draw(d);
    board.input_us=0;
    board.watch = false;
    if (state == DISPLAY_ERROR) {
        if (d->failures >= 3) ESP_LOGE("pico","Panel retry limit reached, further scans disabled");
        if (d->model.transferring) device_action(d,(SharedAction){ .type=ACT_TRANSFER });
    } else if (state == DISPLAY_UPDATED) {
        ESP_LOGI("pico","Panel return=%lldus prepainted=%d lines, minimum UI stack free=%u bytes",
                 esp_timer_get_time()-ms*1000,d->heated_lines,(unsigned)uxTaskGetStackHighWaterMark(NULL));
        if (d->gesture.first.kind) d->gesture.handled = true;
        else if (board.tail.first.kind) {
            d->gesture = board.tail;
            if (d->script && board.tail.first.kind==INPUT_TOUCH)
                script_touch(d->script,false,board.tail.first.x,board.tail.first.y);
        }
        unsigned applied = 0, held = board.held, samples = board.samples;
        if (media && board.held) {
            int64_t now = esp_timer_get_time()/1000;
            if (media_changed(media)) d->scan_requested = true;
            else if (board_key(&board,false,now)) device_action(d,(SharedAction){.type=ACT_SLEEP});
            else if (!board.early || device_turn_hit(d,board.events[0])) {
                if (!d->book) d->now = now;
                if (d->script && board.events[0].type==EV_TAP)
                    script_touch(d->script,board.down.kind!=INPUT_TOUCH,board.down.x,board.down.y);
                applied = device_captured(d,board.events,board.held);
                if (applied) board.input_us=board.captured_us;
            }
        }
        ESP_LOGI("pico","Hold samples=%u gestures=%u applied=%u",samples,held,applied);
        ESP_LOGI("pico","Minimum free internal=%u PSRAM=%u, largest PSRAM block=%u bytes",
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    }
    if (d->sleeping && d->radio_quiet && !d->dirty && (d->library || !worker) &&
        board_release_panel() && board_idle(&board,ms))
        device_event(d,(SharedEvent){.type=EV_HOME});
}

#ifdef PICO_USB_MSC
#include "usb_sd.h"

static bool usb_screen(Device *d, bool fault)
{
    d->model.usb_active = true;
    d->model.usb_fault = fault;
    d->dirty = d->force = true;
    d->gesture = (Gesture){0};
    return device_draw(d)==DISPLAY_UPDATED;
}

static bool usb_confirm(void *ctx, bool fault)
{
    Device *d = ctx;
    int64_t ms = esp_timer_get_time()/1000;
    d->now = ms;
    if (!d->model.usb_active || d->model.usb_fault!=fault) {
        usb_screen(d,fault);
        return false;
    }
    if (!d->display->valid) {
        if (d->failures<3) device_draw(d);
        return false;
    }
    SharedEvent event;
    return gesture(&d->gesture,board_sample(&board),ms,&event) && ui_usb_confirm(&d->model,event);
}

static bool usb_finish(Device *d, UsbResult result)
{
    device_detach(d);
    d->gesture.handled = true;
    d->last_input = d->now = esp_timer_get_time()/1000;
    if (result==USB_BLOCKED) {
        device_notice(d,"无法确认存储状态，已停用。请断开后重启");
        device_draw(d);
        return false;
    }
    if (result==USB_INTERRUPTED) device_notice(d,"传输中断，请检查存储卡数据");
    if (result==USB_CANCELLED) device_notice(d,"未能启动 USB 传输");
    if (result==USB_NO_HOST) device_notice(d,"未连接主机，请检查 USB 数据线");
    if (d->lock.required) lock_arm(&d->lock);
    return true;
}
#endif

// Large API responses contain thousands of small allocations. Keep them out
// of the internal heap shared by the radio, task stacks and DMA.
static void *json_alloc(size_t size)
{
    return heap_caps_malloc(size,MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

void app_main(void)
{
    cJSON_Hooks hooks={.malloc_fn=json_alloc,.free_fn=free};
    cJSON_InitHooks(&hooks);

    if (!board_init(&board)) {
        ESP_LOGE("pico","Board initialization or panel calibration invalid. Display disabled.");
        return;
    }
    Device *d = device_create(board_panel,&board);
    if (!d) {
        ESP_LOGE("pico","Cannot allocate frame buffers or initialize fonts");
        return;
    }
    board.display=d->display;
    board_credential(&d->lock);
    board_enable_transfer(d);
    board_enable_network(d);
    d->grant_store = store_grant;
    d->pager_action = pager_action;
    d->pager_pause = pager_pause;
    d->pager_poll = pager_poll;
    d->set_clock = board_set_clock;
    d->cancel_open = poll_open;
    esp_reset_reason_t reason = esp_reset_reason();
    d->safe_font = reason == ESP_RST_PANIC || reason == ESP_RST_TASK_WDT ||
                   reason == ESP_RST_INT_WDT || reason == ESP_RST_WDT;
    while (d->lock.locked) {
        int64_t ms = esp_timer_get_time() / 1000;
        device_tick(d,ms,0);
        interact(d,ms,NULL);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
#ifdef PICO_USB_MSC
    ESP_LOGI("usb","SD sharing available after confirmation");
    if (!usb_recover(usb_confirm,d)) {
        usb_finish(d,USB_BLOCKED);
        return;
    }
    if (d->model.usb_active) usb_finish(d,USB_INTERRUPTED);
#endif
    d->welcome = board_welcome;
    d->download = board_font_download;
    d->model.history_pending = true;
    catalogs = xQueueCreate(1,sizeof(Publication));
    if (!catalogs || xTaskCreatePinnedToCore(scan_worker,"catalog",16384,&d->sources,
            2,&worker,1) != pdPASS) {
        ESP_LOGE("pico","Cannot start media worker");
        device_destroy(d);
        return;
    }
    Publication active = {0};
    app_publish_owner(d,same_card,&active);
    bool attached = false, apps_pending = true;
    int64_t next_media_check = 0;
    for (;;) {
        int64_t ms = esp_timer_get_time() / 1000;
        if (!attached && xQueueReceive(catalogs,&active,0)) {
            attached = true;
            apps_pending = true;
            next_media_check = 0;
            board.next_check = 0;
            if (!media_changed(&active)) {
                device_attach(d,active.value);
                if (active.value)
                    ESP_LOGI("pico","Scanned %d books, %d fonts",active.value->count,active.value->fonts);
            } else {
                catalog_free(active.value);
                active.value = NULL;
                d->scan_requested = true;
            }
        }
        if (attached && ms >= next_media_check) {
            next_media_check = ms + (d->font_job || d->model.file_busy || d->model.transferring ? 50 : 250);
            if (media_changed(&active)) {
                board_release_panel();
                if (active.mounted) device_removed(d);
                else device_detach(d);
                device_notice(d,"存储设备已变更");
                attached = false;
                xTaskNotifyGive(worker);
            }
        }
        // The UI owns the mounted volume after the scanner handoff. Never install
        // before PIN/USB recovery, while locked or while a transfer owns the card.
        if (!attached || !active.mounted) apps_pending = true;
        else if (apps_pending && d->library && !d->lock.locked && !d->sleeping &&
                 !d->scan_requested && !d->model.transferring && !d->model.file_busy) {
            apps_pending = false;
            install_apps(d,&active);
        }
        int battery = d->model.battery;
        board_status(&board,&d->model,ms);
        if (battery != d->model.battery) d->dirty = true;
        device_tick(d,ms,time(NULL));
        app_publish_refresh();
        if (!attached || !d->scan_requested) interact(d,ms,attached ? &active : NULL);
#ifdef PICO_USB_MSC
        if (attached && d->usb_requested) {
            d->usb_requested = false;
            if (!usb_share_ready() || !d->display->valid || media_changed(&active)) {
                device_notice(d,"请连接电脑，检查无线服务和存储卡");
                continue;
            }
            // Keep the scanner asleep until USB has stopped and ownership is certain.
            device_detach(d);
            attached = false;
            UsbResult result = d->radio_quiet && usb_screen(d,false) ?
                               usb_share(usb_confirm,d) : USB_CANCELLED;
            ESP_LOGI("usb","MSC result=%d",result);
            if (!usb_finish(d,result)) return;
            xTaskNotifyGive(worker);
            continue;
        }
#endif
        if (attached && d->scan_requested) {
            board_release_panel();
            // Recheck after slow panel I/O. Don't write back if the card vanished.
            if (active.mounted && media_changed(&active)) {
                device_removed(d);
                device_notice(d,"存储设备已变更");
            } else device_detach(d);
            attached = false;
            xTaskNotifyGive(worker);
        }
        bool hashing = d->book ? rd_fingerprint_pending(d->book) : d->model.history_pending;
        bool verifying = !d->font_job && d->library && hashing && !d->model.file_busy &&
                         !d->sleeping && !d->lock.locked && !d->model.transferring &&
                         !d->script && !d->gesture.first.kind && ms-d->last_input>=250;
        bool warming=attached && !board.tracking && !board.blocked && device_prepaint(d);
        vTaskDelay(verifying || warming || d->study.scanning ? 1 : pdMS_TO_TICKS(20));
    }
}
