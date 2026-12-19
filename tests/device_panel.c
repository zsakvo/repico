// No device I/O. The real expiry loop runs independently of the caller.
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

typedef uint32_t TickType_t;
typedef pthread_mutex_t *SemaphoreHandle_t;
typedef void *TaskHandle_t;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER, signals=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake=PTHREAD_COND_INITIALIZER;
static pthread_t thread;
static bool notified, stopping, no_memory;
static void (*entry)(void *);
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(ms) (ms)
#define xSemaphoreCreateMutex() (&lock)
#define xSemaphoreTake(m,timeout) assert(!pthread_mutex_lock(m))
#define xSemaphoreGive(m) assert(!pthread_mutex_unlock(m))
#define vSemaphoreDelete(m) ((void)(m))
#define ESP_LOGI(tag,...) do { if (0) printf(__VA_ARGS__); } while (0)
#define ESP_LOGE(tag,...) ESP_LOGI(tag,__VA_ARGS__)
static long long esp_timer_get_time(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (long long)t.tv_sec*1000000+t.tv_nsec/1000;
}
static void *run(void *ctx)
{
    entry(ctx);
    return NULL;
}
static int xTaskCreate(void (*fn)(void *),const char *name,int stack,void *arg,int pri,TaskHandle_t *t)
{
    assert(name && stack>0 && pri>1);
    if (no_memory) return 0;
    entry=fn;
    *t=&thread;
    assert(!pthread_create(&thread,NULL,run,arg));
    return pdPASS;
}
static void xTaskNotifyGive(TaskHandle_t t)
{
    assert(t==&thread);
    pthread_mutex_lock(&signals);
    notified=true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&signals);
}
static void ulTaskNotifyTake(int clear,TickType_t ticks)
{
    assert(clear);
    struct timespec until;
    clock_gettime(CLOCK_REALTIME,&until);
    until.tv_nsec+=(ticks%1000)*1000000L;
    until.tv_sec+=ticks/1000+until.tv_nsec/1000000000L;
    until.tv_nsec%=1000000000L;
    pthread_mutex_lock(&signals);
    while (!notified && !stopping) {
        int rc=pthread_cond_timedwait(&wake,&signals,&until);
        if (rc==ETIMEDOUT) break;
        assert(!rc);
    }
    bool stop=stopping;
    notified=false;
    pthread_mutex_unlock(&signals);
    if (stop) pthread_exit(NULL);
}

enum { ESP_OK=0,SY7636A_FAULT_NONE=0,MODE_GC16=2,MODE_GL16=5,READ_PICO_EPD_SCAN_FULL=0 };
enum { FCA9555_P00=1,FCA9555_P01=2,FCA9555_P03=8,FCA9555_P04=16 };
enum { FCA9555_REG_IN0=0, FCA9555_REG_OUT0=2, FCA9555_REG_INV0=4, FCA9555_REG_CFG0=6 };
typedef void *fca9555_handle_t;
typedef struct { bool on,pg,vcom_manual; int vcom_mv,fault,temperature_c,fault_reg; } sy7636a_status_t;
typedef sy7636a_status_t *sy7636a_handle_t;
typedef struct { int x,y,w,h; } EpdRect;
typedef int EpdWaveform;
enum EpdDrawError { EPD_DRAW_SUCCESS, EPD_FAIL };
typedef struct { const EpdWaveform *waveform; } HL;
typedef struct { HL hl; uint8_t *framebuffer; bool touch_ready; } read_pico_handle_t;
#include "board.h"

static const EpdWaveform E0470_GRAY8_WAVEFORM=8, standard=16;
static sy7636a_status_t power={true,true,true,1280,0,23,0};
static atomic_bool rails, closing, slow_off;
static atomic_int up, down;
static int scans, parks;
static bool scan_failed;
static unsigned bad_pin, bad_output, bad_direction, bad_inversion;
static bool stuck_enable;
static int pmic_fault_after;
static sy7636a_handle_t read_pico_sy7636a(void) { return &power; }
static int sy7636a_get_vcom(sy7636a_handle_t p) { return p->vcom_mv; }
static int sy7636a_read(sy7636a_handle_t p,sy7636a_status_t *s)
{
    if (pmic_fault_after && !--pmic_fault_after) return -1;
    *s=*p;
    return 0;
}
static bool read_pico_rails_on(void) { return rails; }
static int failed_reg=-1;
static fca9555_handle_t read_pico_fca9555(void) { return &power; }
static int fca9555_read_reg(fca9555_handle_t io,uint8_t reg,uint8_t *value)
{
    assert(io==&power);
    if (rails && reg==failed_reg) return -1;
    unsigned mask=rails ? FCA9555_P03 : FCA9555_P00;
    switch (reg) {
    case FCA9555_REG_IN0: *value=mask|(rails ? bad_pin : stuck_enable ? FCA9555_P03 : 0); break;
    case FCA9555_REG_OUT0: *value=mask^(rails ? bad_output : 0); break;
    case FCA9555_REG_CFG0: *value=0x64|(rails ? bad_direction : 0); break;
    case FCA9555_REG_INV0: *value=rails ? bad_inversion : 0; break;
    default: assert(false);
    }
    return ESP_OK;
}
static void epd_poweron(void) { assert(!rails && !closing); ++up; rails=true; }
static void epd_poweroff(void)
{
    assert(!closing && rails);
    closing=true;
    if (slow_off) usleep(500000);
    rails=false;
    ++down;
    closing=false;
}
static void read_pico_epd_use_scan(int scan) { assert(!scan); }
static enum EpdDrawError epd_hl_update_area_full(HL *hl,int mode,int temp,EpdRect r)
{
    assert(rails && !closing && temp>=0 && temp<=50 && mode==MODE_GL16 && r.w>0);
    assert(hl->waveform==&E0470_GRAY8_WAVEFORM || hl->waveform==&standard);
    ++scans;
    return scan_failed ? EPD_FAIL : EPD_DRAW_SUCCESS;
}
static enum EpdDrawError epd_hl_update_screen_full(HL *hl,int mode,int temp)
{
    assert(rails && !closing && temp==23 && mode==MODE_GC16 && hl->waveform==&standard);
    ++scans;
    return EPD_DRAW_SUCCESS;
}
static void epd_hl_last_timing(int *a,int *b,int *c) { *a=*b=*c=0; }
void frame_to_factory(uint8_t *dst,const uint8_t *src,UiDirty area)
{
    (void)dst; (void)src;
    assert(area.w>0);
}
void board_finish_scan(Board *b,bool success) { (void)b; (void)success; epd_poweroff(); }
void board_park_scan(Board *b) { assert(b->watch && b->page_scan); ++parks; }
#include "main/panel_guard.c"
#include "panel.inc"

static Display display={.fast_text=true};
static Board b={.hw.hl.waveform=&standard,.display=&display,.calibrated=true,.watch=true,.vcom_mv=1280};
static bool draw(bool full)
{
    bool ok=board_panel(&b,NULL,(UiDirty){0,0,684,1216},full);
    assert(b.hw.hl.waveform==&standard);
    return ok;
}
int main(void)
{
    no_memory=true;
    panel_guard_init();
    assert(draw(false) && !rails && up==1 && down==1);
    no_memory=false;
    panel_guard_init();
    for (int i=0;i<40;++i) assert(draw(false));
    assert(rails && up==2 && down==1 && parks==40);
    assert(draw(true) && !rails && up==3 && down==3);
    assert(draw(false) && rails);
    display.fast_text=false;
    assert(draw(false) && !rails);
    display.fast_text=true;
    b.watch=false;
    assert(draw(false) && !rails);
    b.watch=true;
    assert(draw(false) && rails && board_release_panel() && !rails);
    assert(board_release_panel());
    for (unsigned i=1;i<=16;i*=2) {
        if (i==4 || i==8) continue;
        assert(draw(false) && rails);
        bad_pin=i;
        int n=up;
        assert(draw(false) && !rails && up==n+1);
        assert(draw(false) && !rails && up==n+2);
        bad_pin=0;
    }
    for (unsigned i=1;i<=16;i*=2) {
        if (i==4) continue;
        bad_output=i;
        assert(draw(false) && !rails);
        bad_output=0;
        bad_direction=i;
        assert(draw(false) && !rails);
        bad_direction=0;
        bad_inversion=i;
        assert(draw(false) && !rails);
        bad_inversion=0;
    }
    pmic_fault_after=2; // The scan succeeded. Only the optional park check failed.
    assert(draw(false) && !rails);
    for (int reg=0;reg<=6;reg+=2) {
        failed_reg=reg;
        assert(draw(false) && !rails);
        failed_reg=-1;
    }
    for (int i=0;i<6;++i) {
        assert(draw(false) && rails);
        sy7636a_status_t saved=power;
        if (i==0) power.fault=2;
        if (i==1) power.pg=false;
        if (i==2) power.vcom_manual=false;
        if (i==3) power.temperature_c=-1;
        if (i==4) power.temperature_c=51;
        if (i==5) power.vcom_mv+=10;
        int n=scans;
        assert(!draw(false) && !rails && scans==n);
        power=saved;
    }
    assert(draw(false));
    scan_failed=true;
    assert(!draw(false) && !rails);
    scan_failed=false;

    // Block the UI across the original deadline, renew, then block again.
    slow_off=true;
    assert(draw(false));
    usleep(500000);
    assert(draw(false));
    long long start=esp_timer_get_time();
    usleep(850000);
    assert(rails && !closing);
    while (!closing && esp_timer_get_time()-start<1800000) usleep(2000);
    assert(closing && esp_timer_get_time()-start>=1190000);
    // A racing next update must wait out the complete power-off delay.
    int before=up;
    assert(draw(false) && rails && !closing && up==before+1);
    assert(esp_timer_get_time()-start>=1690000);
    slow_off=false;
    assert(board_release_panel() && !rails && up==down);
    assert(draw(false) && rails);
    stuck_enable=true;
    before=up;
    assert(!board_release_panel() && !draw(false) && up==before);
    pthread_mutex_lock(&signals);
    stopping=true;
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&signals);
    assert(!pthread_join(thread,NULL));
    puts("panel OK: 40 turns, failed checks, renewal, expiry during UI stall, shutdown barrier");
}
