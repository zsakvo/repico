#include "board.h"
#include "read_pico_pmu.h"
#include <sys/time.h>

// Both manual and network requests must pass the same PMU readback checks.
bool board_set_clock(uint32_t utc)
{
    if (utc < 946684800u || utc > 4102444799u || read_pico_pmu_poll() != ESP_OK) return false;
    const pmu_snapshot_t *s = read_pico_pmu_get();
    if (!s || !s->identity_ok || !s->status_ok || s->device_id != PMU_DEVICE_ID ||
        s->power_state != PMU_PWR_RUNNING) return false;
    uint8_t payload[] = {utc,utc>>8,utc>>16,utc>>24};
    if (read_pico_pmu_cmd(PMU_CMD_TIME_SYNC,payload,sizeof(payload)) != ESP_OK ||
        s->last_op_status != PMU_STATUS_OK ||
        read_pico_pmu_cmd(PMU_CMD_TIME_GET,NULL,0) != ESP_OK) return false;
    s = read_pico_pmu_get();
    if (!s || s->last_op_status != PMU_STATUS_OK || !s->time_ok || s->time_synced != 1 ||
        s->unix_sec < utc || s->unix_sec - utc > 3) return false;
    struct timeval value = {.tv_sec=s->unix_sec};
    return settimeofday(&value,NULL) == 0;
}
