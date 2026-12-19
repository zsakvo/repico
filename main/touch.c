#include "board.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static _Thread_local Board *finishing;

Input board_sample(Board *b)
{
    if (!b->hw.touch_ready) return (Input){0};
    int64_t now = esp_timer_get_time()/1000;
    if (!b->tracking && !b->blocked && b!=finishing && now<b->next_probe &&
        !cst836u_int_asserted(b->hw.touch))
        return (Input){0};
    cst836u_touch_t tp;
    if (cst836u_read(b->hw.touch,&tp)) {
        b->tracking = false;
        b->blocked = true;
        return (Input){.kind=INPUT_CANCEL};
    }
    bool gap = b->tracking && esp_timer_get_time()/1000-b->next_probe>75;
    b->next_probe = now+20;
    // A zero count is an up report even if unused point slots contain old coordinates.
    const cst836u_point_t *p = tp.points;
    b->tracking = tp.count && (tp.count!=1 || p->event!=1 || tp.touched);
    if (!b->tracking) {
        b->blocked = false;
        return (Input){.kind=gap ? INPUT_CANCEL : INPUT_UP};
    }
    if (gap || tp.count!=1 || !p->active) b->blocked = true;
    if (b->blocked) return (Input){.kind=INPUT_CANCEL};
    return strip_touch((Point){p->x,p->y});
}

static void capture(Board *b)
{
    Input s = board_sample(b);
    if (!b->samples && s.kind!=INPUT_UP) b->early=true;
    ++b->samples;
    int64_t us=esp_timer_get_time();
    if (!b->held && !b->tail.first.kind) b->down=s;
    if (b->held<3 && gesture(&b->tail,s,us/1000,&b->events[b->held])) {
        if (!b->held) b->captured_us=us;
        ++b->held;
    }
}

// The first post-scan contact is restricted to another text turn, as in the
// regular power-off path. No key or tap is dispatched from the panel driver.
void board_park_scan(Board *b)
{
    b->early=false;
    b->held=b->samples=0;
    b->tail=(Gesture){0};
    if (b->tracking) b->blocked=true;
    b->next_probe=0;
    if (b->hw.touch_ready) capture(b);
}

// Only this task, after scan completion and inside the factory power-off call.
// 只在原厂关电等待期间采样。所有界面操作都留到关电返回后。
void pico_panel_delay(TickType_t ticks)
{
    Board *b = finishing;
    if (!b || ticks!=pdMS_TO_TICKS(500)) {
        vTaskDelay(ticks);
        return;
    }
    TickType_t start = xTaskGetTickCount();
    while ((TickType_t)(xTaskGetTickCount()-start)<ticks) {
        capture(b);
        TickType_t elapsed = xTaskGetTickCount()-start;
        if (elapsed<ticks) {
            TickType_t left = ticks-elapsed;
            vTaskDelay(left<pdMS_TO_TICKS(12) ? left : pdMS_TO_TICKS(12));
        }
    }
}

void board_finish_scan(Board *b, bool success)
{
    // A fresh press already held at scan completion may only turn another
    // text page. Other transitions still require a witnessed all-up report.
    if (!(success && b->watch && b->page_scan && !b->tracking))
        b->blocked=true;
    b->early=false;
    b->held = b->samples = 0;
    b->tail = (Gesture){0};
    if (success && b->watch && b->hw.touch_ready) finishing = b;
    epd_poweroff();
    finishing = NULL;
    if (b->held || b->tail.handled) b->tail = (Gesture){0};
    if (b->tracking && !b->tail.first.kind) b->blocked = true;
}
