// Compile the real sleep adapter with deterministic GPIO/PMU fault injection.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../factory/components/read_pico_pmu/include/read_pico_pmu_protocol.h"
#define ESP_LOGI(tag,...) do { if (trace) { printf(__VA_ARGS__); puts(""); } } while (0)
static bool trace;
enum { ESP_OK, GPIO_INTR_LOW_LEVEL, ESP_SLEEP_WAKEUP_TIMER=2, ESP_SLEEP_WAKEUP_GPIO=4,
       READ_PICO_IOE_INT_GPIO=41, READ_PICO_TP_INT_GPIO=43 };
typedef struct { bool touch_ready; void *touch; } read_pico_handle_t;
#include "board.h"

static int fault, count, parked, sleeps, sources, pins, checks;
static int usb_checks, line_checks;
typedef struct {
    bool identity_ok, status_ok, event_ok;
    uint32_t boot_id;
    unsigned pending_events;
    pmu_event_t event;
} pmu_snapshot_t;
static pmu_snapshot_t pmu;
static pmu_event_t fifo[PMU_EVENT_FIFO_DEPTH];
static unsigned pending, boot_id = 37;
static int fail_ack, fail_poll, invalid, acks;

static void push(uint16_t id, uint8_t type, uint32_t time, uint32_t held)
{
    assert(pending < PMU_EVENT_FIFO_DEPTH);
    fifo[pending++] = (pmu_event_t){ .event_id=id, .type=type, .timestamp_ms=time, .arg0=held };
}

static int read_pico_pmu_poll(void)
{
    if (++checks == fail_poll) return 1;
    if (fault >= 12 && fault == checks + 11) push(18393,PMU_EVT_KEY_DOWN,26140,0);
    pmu = (pmu_snapshot_t){ .identity_ok=invalid!=1, .status_ok=invalid!=2, .boot_id=boot_id,
                           .pending_events=pending, .event_ok=pending && invalid!=3, .event=fifo[0] };
    return ESP_OK;
}

static const pmu_snapshot_t *read_pico_pmu_get(void) { return invalid==4 ? NULL : &pmu; }

static int read_pico_pmu_event_ack(uint16_t id)
{
    ++acks;
    assert(pending && id==fifo[0].event_id);
    if (fail_ack == 1) return 1; // NACK, head retained
    --pending;
    memmove(fifo,fifo+1,pending*sizeof(*fifo));
    memset(&pmu,0,sizeof(pmu)); // ACK can replace the driver's snapshot
    return fail_ack == 2; // ACK applied, follow-up poll failed
}
static bool usb_serial_jtag_is_connected(void)
{
    ++usb_checks;
    return fault == 6 || (fault == 7 && usb_checks == 3);
}
static bool read_pico_rails_on(void) { return fault == 8; }
static int read_pico_ioe_int_level(void)
{
    ++line_checks;
    return !pending && !(fault == 9 || (fault == 10 && line_checks == 2));
}
static bool cst836u_int_asserted(void *p) { return fault == 11; }
static int read_pico_ioe_sleep(bool off)
{
    assert(!off && !parked && checks >= 1);
    parked = 1;
    return fault == ++count;
}
static int read_pico_ioe_wake(void)
{
    assert(parked);
    parked = 0;
    return 0;
}
static int esp_sleep_enable_timer_wakeup(int64_t duration)
{
    assert(duration == 2000000);
    if (fault == ++count) return 1;
    sources |= ESP_SLEEP_WAKEUP_TIMER;
    return 0;
}
static int gpio_wakeup_enable(int pin, int state)
{
    assert(state == GPIO_INTR_LOW_LEVEL);
    if (fault == ++count) return 1;
    pins |= 1 << (pin-41);
    return 0;
}
static int esp_sleep_enable_gpio_wakeup(void)
{
    if (fault == ++count) return 1;
    sources |= ESP_SLEEP_WAKEUP_GPIO;
    return 0;
}
static int esp_light_sleep_start(void)
{
    ++sleeps;
    assert(pins == 5 && checks >= 2 && parked);
    return 0;
}
static void gpio_wakeup_disable(int pin)
{
    assert(pins & (1 << (pin-41)));
    pins &= ~(1 << (pin-41));
}
static void esp_sleep_disable_wakeup_source(int source)
{
    assert(sources & source);
    sources &= ~source;
}
#include "../main/idle.c"
static void replay(int delay, bool up_first)
{
    Board b = {0};
    push(18393,PMU_EVT_KEY_DOWN,26140,0);
    assert(board_key(&b,true,26140));
    // Device trace: panel returned at t=27345, next poll at 27446, held=136.
    push(18394,up_first ? PMU_EVT_KEY_UP : PMU_EVT_KEY_SHORT,26276,136);
    push(18395,up_first ? PMU_EVT_KEY_SHORT : PMU_EVT_KEY_UP,26276,136);
    assert(!board_key(&b,false,26140+delay) && !pending);
    push(18396,PMU_EVT_KEY_DOWN,26360,0);
    push(18397,PMU_EVT_KEY_UP,26440,80);
    push(18398,PMU_EVT_KEY_SHORT,26440,80);
    assert(board_key(&b,false,26141+delay) && !pending);
}

static void sequences(void)
{
    // Two physical presses already queued, including wrap and unrelated events.
    Board b = {0};
    push(65533,PMU_EVT_KEY_DOWN,0,0);
    push(65534,PMU_EVT_BATTERY_LOW,50,0);
    push(65535,PMU_EVT_KEY_UP,60,60);
    push(1,PMU_EVT_KEY_SHORT,60,60);
    push(2,PMU_EVT_KEY_DOWN,112,0);
    push(3,PMU_EVT_KEY_SHORT,183,71);
    assert(board_idle(&b,40) && pending==5);
    assert(board_key(&b,false,184) && !pending);
    // With raw reporting disabled each SHORT is an independent press.
    push(4,PMU_EVT_KEY_SHORT,900,120);
    push(5,PMU_EVT_KEY_SHORT,1100,100);
    assert(board_key(&b,true,1200));
    assert(board_key(&b,false,1201));
    // Failed ACK replay, stale replay and a boot reusing the same ID.
    push(5,PMU_EVT_KEY_SHORT,1100,100);
    push(4,PMU_EVT_KEY_SHORT,900,120);
    assert(!board_key(&b,true,8000) && !pending);
    ++boot_id;
    push(5,PMU_EVT_KEY_SHORT,60,60);
    assert(board_key(&b,true,8100));
    // Missing terminal event cannot mask another DOWN or survive PMU reset.
    push(6,PMU_EVT_KEY_DOWN,100,0);
    assert(board_key(&b,true,8200));
    push(8,PMU_EVT_KEY_DOWN,180,0);
    push(9,PMU_EVT_KEY_SHORT,250,70);
    assert(board_key(&b,false,8350));
    push(10,PMU_EVT_KEY_DOWN,320,0);
    assert(board_key(&b,true,8400));
    ++boot_id;
    push(1,PMU_EVT_KEY_SHORT,70,70);
    assert(board_key(&b,false,8500));
    for (int type=PMU_EVT_KEY_LONG; type<=PMU_EVT_KEY_FORCE_OFF; ++type) {
        b=(Board){0};
        push(1,PMU_EVT_KEY_DOWN,0,0);
        assert(board_key(&b,true,0));
        push(2,type,8000,8000);
        push(3,PMU_EVT_KEY_UP,8100,8100);
        assert(!board_key(&b,false,9000) && !pending);
        push(4,PMU_EVT_KEY_SHORT,9300,100);
        assert(board_key(&b,false,9500));
    }
}

static void io_faults(void)
{
    for (int fail=1; fail<=2; ++fail) {
        Board b={0};
        fail_ack=fail;
        push(1,PMU_EVT_KEY_DOWN,40,0);
        assert(board_key(&b,true,1000));
        push(2,PMU_EVT_KEY_SHORT,154,114);
        fail_ack=0;
        assert(!board_key(&b,false,3300) && !pending);
        push(3,PMU_EVT_KEY_SHORT,450,90);
        fail_ack=fail;
        assert(board_key(&b,false,3310));
        fail_ack=0;
        assert(!board_key(&b,true,5000) && !pending);
    }
    Board b={.hw.touch_ready=true};
    push(7,PMU_EVT_KEY_SHORT,500,60);
    acks=0;
    for (invalid=1; invalid<=4; ++invalid)
        assert(!board_idle(&b,invalid*1000) && !acks && pending);
    invalid=0;
    fail_poll=checks+1;
    assert(!board_key(&b,true,5000) && !acks && pending);
    assert(board_key(&b,true,5500) && acks==1 && !pending);
    for (int i=1; i<=3; ++i) {
        sleeps=checks=0;
        fail_poll=i;
        assert(!board_idle(&b,6000+i*1000));
        assert(sleeps==(i==3) && !parked && !pins && !sources);
    }
    fail_poll=0;
}

int main(void)
{
    for (fault=0; fault<=14; ++fault) {
        Board b = { .hw.touch_ready=true };
        count=checks=sleeps=line_checks=usb_checks=0;
        bool wake=board_idle(&b,1000);
        assert(!parked && !pins && !sources);
        assert(wake == (fault>=12));
        assert(sleeps == (fault == 0 || fault == 14));
        assert(!board_idle(&b,1001));
        if (wake) {
            push(18394,PMU_EVT_KEY_UP,26276,136);
            push(18395,PMU_EVT_KEY_SHORT,26276,136);
            assert(!board_key(&b,false,180000) && !pending);
        }
    }
    fault=0;
    trace=true;
    replay(1306,true);
    trace=false;
    for (int delay=300; delay<=20000; ++delay) replay(delay,delay&1);
    replay(3600000,true);
    sequences();
    io_faults();
    puts("idle OK: 15 GPIO paths, 19703 wake/scan timings, bursts, raw off, reset and PMU faults");
    return 0;
}
