#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/time.h>

typedef struct { int unused; } read_pico_handle_t;
enum { ESP_OK, PMU_STATUS_OK=0, PMU_CMD_TIME_GET=7, PMU_CMD_TIME_SYNC=5,
       PMU_PWR_RUNNING=2, PMU_DEVICE_ID=0x3201 };
typedef struct {
    bool identity_ok, status_ok, time_ok;
    unsigned device_id, power_state, last_op_status, time_synced;
    uint32_t unix_sec;
} pmu_snapshot_t;

static int fault, adjusted, commands;
static uint32_t target;
static pmu_snapshot_t pmu;

static int read_pico_pmu_poll(void)
{
    pmu=(pmu_snapshot_t){.identity_ok=fault!=2,.status_ok=fault!=3,.time_ok=true,
            .device_id=PMU_DEVICE_ID,.power_state=PMU_PWR_RUNNING,.unix_sec=target,.time_synced=1};
    return fault==1;
}
static const pmu_snapshot_t *read_pico_pmu_get(void) {return &pmu;}
static int read_pico_pmu_cmd(int code, const uint8_t *data, unsigned size)
{
    if (!commands++) {
        assert(code==PMU_CMD_TIME_SYNC && size==4 && data);
        for (int i=0; i<4; ++i) assert(data[i]==(uint8_t)(target>>(8*i)));
        if (fault==12) pmu.last_op_status=1;
        return fault==4;
    }
    assert(code==PMU_CMD_TIME_GET && !size && !data);
    if (fault==6) pmu.last_op_status=1;
    if (fault==7) pmu.time_synced=0;
    if (fault==8) pmu.unix_sec-=1;
    if (fault==9) pmu.unix_sec+=4;
    if (fault==10) pmu.time_ok=false;
    return fault==5;
}
static int mock_set_time(const struct timeval *tv, const void *tz)
{
    assert(!tz && tv->tv_sec==target);
    ++adjusted;
    return fault==11;
}
#define settimeofday mock_set_time
#include "../main/clock.c"

int main(void)
{
    assert(!board_set_clock(946684799u) && !board_set_clock(4102444800u) && !commands);
    target=1736092800;
    for (fault=0; fault<=12; ++fault) {
        adjusted=commands=0;
        assert(board_set_clock(target)==(fault==0));
        assert(adjusted==(fault==0 || fault==11));
    }
    puts("Synthetic RTC OK: range, command framing, stale readback, twelve faults");
    return 0;
}
