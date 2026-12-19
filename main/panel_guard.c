#include "panel_guard.h"
#include "read_pico.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

// One panel. Nonzero deadline means the guard owns the parked supply.
// The lock is never taken across rendering, media access or a running scan.
enum { IDLE_US=1200000 };
static SemaphoreHandle_t gate;
static TaskHandle_t timer_task;
static int64_t deadline;
static bool fault;

// Read the actual expander, not the BSP's last requested values. P0 wiring
// follows read_pico_board.c. MODE may be high after the BSP turns EN off.
static bool outputs_safe(bool parked,const char *phase)
{
    // Mirror the BSP startup test. Do not assume auto-increment across
    // register pairs or update the BSP direction cache with a burst read.
    fca9555_handle_t io=read_pico_fca9555();
    uint8_t in=0, out=0, cfg=0, inv=0;
    int err=fca9555_read_reg(io,FCA9555_REG_IN0,&in);
    if (!err) err=fca9555_read_reg(io,FCA9555_REG_OUT0,&out);
    if (!err) err=fca9555_read_reg(io,FCA9555_REG_CFG0,&cfg);
    if (!err) err=fca9555_read_reg(io,FCA9555_REG_INV0,&inv);
    const unsigned en=FCA9555_P03, drive=FCA9555_P01|FCA9555_P04;
    const unsigned mask=en|drive|(parked ? FCA9555_P00 : 0);
    unsigned expected=parked ? en : 0;
    bool rails=read_pico_rails_on();
    bool valid=!err && rails==parked && !(cfg&mask) && !(inv&mask) &&
               (out&mask)==expected && (in&mask)==expected;
    if (!valid)
        ESP_LOGE("panel","%s IOE err=%d IN0=%02x OUT0=%02x CFG0=%02x INV0=%02x "
                 "rails=%d mask=%02x expected=%02x",phase,err,in,out,cfg,inv,rails,mask,expected);
    return valid;
}

static void shutdown_locked(void)
{
    deadline=0;
    int64_t start=esp_timer_get_time();
    epd_poweroff(); // Includes the complete factory discharge delay.
    fault=!outputs_safe(false,"off");
    if (fault) ESP_LOGE("panel","Unable to verify parked supply shutdown");
    else ESP_LOGI("panel","Parked power_off=%lldus",esp_timer_get_time()-start);
}

static void expire(void *arg)
{
    (void)arg;
    TickType_t wait=portMAX_DELAY;
    for (;;) {
        ulTaskNotifyTake(pdTRUE,wait);
        xSemaphoreTake(gate,portMAX_DELAY);
        wait=portMAX_DELAY;
        if (deadline) {
            int64_t left=deadline-esp_timer_get_time();
            if (left<=0) shutdown_locked();
            else wait=1+pdMS_TO_TICKS(left/1000);
        }
        xSemaphoreGive(gate);
    }
}

void panel_guard_init(void)
{
    gate=xSemaphoreCreateMutex();
    if (!gate) return;
    if (xTaskCreate(expire,"panel_off",5120,NULL,5,&timer_task)!=pdPASS) {
        vSemaphoreDelete(gate);
        gate=NULL;
        timer_task=NULL;
    }
}

PanelStart panel_claim(bool page)
{
    if (!timer_task) return PANEL_COLD;
    xSemaphoreTake(gate,portMAX_DELAY);
    PanelStart state=PANEL_COLD;
    if (deadline) {
        if (page && esp_timer_get_time()<deadline) {
            // Only the scanner can use the supply until it parks or powers off.
            if (outputs_safe(true,"resume")) {
                deadline=0;
                state=PANEL_REUSE;
            } else {
                // A rejected lease may only restart via a verified cold cycle.
                shutdown_locked();
            }
        } else shutdown_locked();
    }
    if (fault) state=PANEL_FAULT;
    xSemaphoreGive(gate);
    return state;
}

bool board_release_panel(void)
{
    return panel_claim(false)!=PANEL_FAULT;
}

PanelStart panel_park(int mv)
{
    if (!timer_task) return PANEL_COLD;
    if (!outputs_safe(true,"park")) return PANEL_COLD;
    sy7636a_status_t s={0};
    int err=sy7636a_read(read_pico_sy7636a(),&s);
    if (err || !s.vcom_manual || !s.on || !s.pg ||
        s.fault!=SY7636A_FAULT_NONE || s.vcom_mv!=mv ||
        s.temperature_c<0 || s.temperature_c>50) {
        ESP_LOGE("panel","park PMIC err=%d manual=%d on=%d pg=%d fault=%02x mV=%d temp=%d",
                 err,s.vcom_manual,s.on,s.pg,s.fault_reg,s.vcom_mv,s.temperature_c);
        return PANEL_COLD;
    }
    xSemaphoreTake(gate,portMAX_DELAY);
    deadline=esp_timer_get_time()+IDLE_US;
    xTaskNotifyGive(timer_task);
    xSemaphoreGive(gate);
    return PANEL_REUSE;
}
