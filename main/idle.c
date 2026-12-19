#include "board.h"
#include "driver/usb_serial_jtag.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include "read_pico_pmu.h"

// A wake DOWN owns its SHORT even across UP, sleep and an arbitrarily slow redraw.
// 原始按键事件可关闭。单独的 SHORT 仍生效，新 DOWN 则立即开始下一次按压。
static bool key_event(Board *b, bool sleeping, uint32_t boot_id, const pmu_event_t *e)
{
    if (!e->event_id) return false;
    if (boot_id != b->key_boot) {
        b->key_boot = boot_id;
        b->key_id = 0;
        b->key_woke = false;
    }
    // Sequence numbers wrap from 65535 to 1 within each PMU boot.
    uint16_t advance = e->event_id - b->key_id;
    if (b->key_id && (!advance || advance >= 0x8000)) return false;
    b->key_id = e->event_id;
    switch (e->type) {
    case PMU_EVT_KEY_DOWN:
        b->key_woke = sleeping;
        if (!sleeping) return false;
        break;
    case PMU_EVT_KEY_SHORT:
        if (b->key_woke) {
            b->key_woke = false;
            ESP_LOGI("key","consume wake tail id=%u type=%u held=%u",
                     (unsigned)e->event_id,(unsigned)e->type,(unsigned)e->arg0);
            return false;
        }
        break;
    case PMU_EVT_KEY_LONG:
    case PMU_EVT_KEY_FORCE_OFF:
        b->key_woke = false;
        return false;
    default:
        return false;
    }
    ESP_LOGI("key","accept %s id=%u type=%u",sleeping ? "wake" : "short",
             (unsigned)e->event_id,(unsigned)e->type);
    return true;
}

// One action per dispatch. An ACK can fail after the write, so deduplicate before ACK.
// 每次只取一个动作，下一次按压留给新状态。通信失败时禁止进入浅睡。
static int take_key(Board *b, bool sleeping)
{
    for (int i = 0; i < PMU_EVENT_FIFO_DEPTH; ++i) {
        if (read_pico_pmu_poll() != ESP_OK) return -1;
        const pmu_snapshot_t *p = read_pico_pmu_get();
        if (!p || !p->identity_ok || !p->status_ok) return -1;
        if (!p->pending_events) return 0;
        if (!p->event_ok || !p->event.event_id) return -1;
        bool action = key_event(b,sleeping,p->boot_id,&p->event);
        bool ack = read_pico_pmu_event_ack(p->event.event_id) == ESP_OK;
        if (action) {
            b->next_key = 0;
            return 1;
        }
        if (!ack) return -1;
    }
    return -1;
}

bool board_key(Board *b, bool sleeping, int64_t ms)
{
    if (ms < b->next_key && read_pico_ioe_int_level() > 0) return false;
    b->next_key = ms + 500;
    return take_key(b,sleeping) > 0;
}

static bool idle_lines(const Board *b)
{
    return !usb_serial_jtag_is_connected() && !read_pico_rails_on() &&
           read_pico_ioe_int_level() > 0 &&
           (!b->hw.touch_ready || !cst836u_int_asserted(b->hw.touch));
}

// Returning true requests the normal PIN-gated wake path, never PMU shutdown.
// 睡眠前后均检查按键事件。中断卡低时不浅睡，回主循环轮询。
bool board_idle(Board *b, int64_t ms)
{
    if (b->tracking || ms < b->idle_after || usb_serial_jtag_is_connected() ||
        read_pico_rails_on()) return false;
    b->idle_after = ms + 500;
    int wake = take_key(b,true);
    if (wake) return wake > 0;
    if (!idle_lines(b)) return false;
    bool timer = false, ioe = false, touch = false, gpio = false;
    if (read_pico_ioe_sleep(false) != ESP_OK) goto restore;
    timer = esp_sleep_enable_timer_wakeup(2000000) == ESP_OK;
    if (!timer) goto restore;
    ioe = gpio_wakeup_enable(READ_PICO_IOE_INT_GPIO,GPIO_INTR_LOW_LEVEL) == ESP_OK;
    if (!ioe) goto restore;
    if (b->hw.touch_ready) {
        touch = gpio_wakeup_enable(READ_PICO_TP_INT_GPIO,GPIO_INTR_LOW_LEVEL) == ESP_OK;
        if (!touch) goto restore;
    }
    gpio = esp_sleep_enable_gpio_wakeup() == ESP_OK;
    if (!gpio) goto restore;
    wake = take_key(b,true);
    if (!wake && idle_lines(b)) esp_light_sleep_start();
restore:
    if (gpio) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    if (touch) gpio_wakeup_disable(READ_PICO_TP_INT_GPIO);
    if (ioe) gpio_wakeup_disable(READ_PICO_IOE_INT_GPIO);
    if (timer) esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
    if (wake <= 0) wake = take_key(b,true);
    if (read_pico_ioe_wake() != ESP_OK) b->idle_after = ms + 2000;
    b->next_key = b->next_probe = 0;
    return wake > 0;
}
