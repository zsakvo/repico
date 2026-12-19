#include "board.h"
#include "e0470_epaper_waveform.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "read_pico_pmu.h"
#include <sys/time.h>

bool board_init(Board *b)
{
    if (read_pico_init(&b->hw) != ESP_OK || read_pico_rails_on()) return false;
    if (epd_get_rotation() != EPD_ROT_INVERTED_PORTRAIT || epd_width() != UI_HEIGHT ||
        epd_height() != UI_WIDTH || !b->hw.pmu_ready) return false;
    const pmu_snapshot_t *p = read_pico_pmu_get();
    if (!p || !p->identity_ok || p->device_id != PMU_DEVICE_ID ||
        p->proto_major != PMU_PROTOCOL_MAJOR || p->proto_minor != PMU_PROTOCOL_MINOR ||
        p->power_state != PMU_PWR_RUNNING) return false;
    // BSP startup caches a board default while rails are off. Never drive with it.
    // 只读取出厂值，缺失或越界时停止。绝不改写 PMU 的 VCOM。
    int mv;
    if (read_pico_pmu_vcom_get(&mv) || mv < 500 || mv > 2500 || mv % 10) return false;
    epd_set_vcom(mv);
    if (sy7636a_get_vcom(read_pico_sy7636a()) != mv) return false;
    b->vcom_mv = mv;
    b->calibrated = true;
    panel_guard_init();
    return true;
}

bool board_panel(void *ctx, const uint8_t *gray, UiDirty update, bool full)
{
    Board *b = ctx;
    bool page = !full && b->display && b->display->fast_text;
    int64_t start = esp_timer_get_time();
    frame_to_factory(b->hw.framebuffer,gray,update);
    int64_t packed = esp_timer_get_time();
    PanelStart state = panel_claim(page && b->watch);
    bool reuse = state == PANEL_REUSE;
    sy7636a_handle_t supply = read_pico_sy7636a();
    if (state == PANEL_FAULT || !b->calibrated || !supply ||
        sy7636a_get_vcom(supply) != b->vcom_mv || read_pico_rails_on()!=reuse) {
        ESP_LOGE("panel","claim=%d calibrated=%d supply=%d rails=%d",
                 state,b->calibrated,supply!=NULL,read_pico_rails_on());
        if (reuse) board_finish_scan(b,false);
        return false;
    }
    read_pico_epd_use_scan(READ_PICO_EPD_SCAN_FULL);
    if (!reuse) epd_poweron();
    sy7636a_status_t s={0};
    int err = read_pico_rails_on() ? sy7636a_read(supply,&s) : -1;
    bool ready = !err && s.on && s.pg &&
                 s.fault == SY7636A_FAULT_NONE && s.vcom_mv == b->vcom_mv &&
                 (!reuse || s.vcom_manual) &&
                 s.temperature_c >= 0 && s.temperature_c <= 50;
    if (!ready)
        ESP_LOGE("panel","start PMIC err=%d manual=%d on=%d pg=%d fault=%02x mV=%d temp=%d",
                 err,s.vcom_manual,s.on,s.pg,s.fault_reg,s.vcom_mv,s.temperature_c);
    bool success = false;
    int64_t scanning = esp_timer_get_time();
    if (ready) {
        EpdRect area = { update.x,update.y,update.w,update.h };
        // Factory optional 30-phase page table. Keep FULL timing and the
        // white-to-white GL16 push inside the exact changed rectangle.
        const EpdWaveform *original = b->hw.hl.waveform;
        if (page) b->hw.hl.waveform = &E0470_GRAY8_WAVEFORM;
        enum EpdDrawError result = full ?
            epd_hl_update_screen_full(&b->hw.hl,MODE_GC16,s.temperature_c) :
            epd_hl_update_area_full(&b->hw.hl,MODE_GL16,s.temperature_c,area);
        b->hw.hl.waveform = original;
        success = result == EPD_DRAW_SUCCESS;
        if (!success) ESP_LOGE("panel","EPD scan error=%x",(unsigned)result);
    }
    int64_t stopping = esp_timer_get_time();
    b->page_scan = page;
    PanelStart next = success && page && b->watch && s.vcom_manual ?
                      panel_park(b->vcom_mv) : PANEL_COLD;
    bool parked = next == PANEL_REUSE;
    if (parked) board_park_scan(b);
    else board_finish_scan(b,success);
    int64_t finished = esp_timer_get_time();
    if (!success || (!parked && read_pico_rails_on())) {
        ESP_LOGE("panel","Power, temperature, or scan check failed");
        return false;
    }
    int diff,scan,copy;
    epd_hl_last_timing(&diff,&scan,&copy);
    ESP_LOGI("panel","%s %dx%d input_to_hl=%lldus pack=%lldus power_on=%lldus "
             "diff=%dms scan=%dms copy=%dms power_off=%lldus total=%lldus reuse=%d parked=%d",
             full ? "GC16" : page ? "GL16/8" : "GL16",update.w,update.h,
             b->input_us ? scanning-b->input_us : -1LL,packed-start,scanning-packed,
             diff,scan,copy,parked ? 0LL : finished-stopping,finished-start,reuse,parked);
    return true;
}

void board_status(Board *b, SharedModel *m, int64_t ms)
{
    if (ms < b->next_check) return;
    b->next_check = ms + 60000;
    m->battery = -1;
    m->charging = false;
    if (read_pico_pmu_poll() != ESP_OK) return;
    const pmu_snapshot_t *p = read_pico_pmu_get();
    if (!p || !p->identity_ok || !p->status_ok) return;
    if ((p->qb_flags & 3) == 3 && p->qb_soc <= 1000) {
        m->battery = (p->qb_soc + 5) / 10;
        m->charging = p->qb_flags & 4;
    }
    if (read_pico_pmu_cmd(PMU_CMD_TIME_GET,NULL,0) == ESP_OK &&
        p->last_op_status == PMU_STATUS_OK && p->time_ok && p->time_synced == 1 &&
        p->unix_sec >= 946684800 && p->unix_sec <= 4102444799u) {
        struct timeval tv = { .tv_sec=p->unix_sec };
        settimeofday(&tv,NULL);
    }
}
