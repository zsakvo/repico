#pragma once
#include "io.h"
#include "read_pico.h"
#include "panel_guard.h"

typedef struct {
    read_pico_handle_t hw;
    const Display *display;
    int64_t input_us, captured_us;
    bool early, page_scan;
    int vcom_mv;
    int64_t next_check, next_key, next_probe, idle_after;
    uint32_t key_boot;
    uint16_t key_id;
    bool key_woke;
    bool tracking, calibrated, blocked, watch;
    Gesture tail;
    unsigned samples, held;
    SharedEvent events[3];
    Input down;
} Board;

bool board_init(Board *b);
Input board_sample(Board *b);
void board_finish_scan(Board *b, bool success);
void board_park_scan(Board *b);
bool board_idle(Board *b, int64_t ms);
void board_status(Board *b, SharedModel *m, int64_t ms);
bool board_key(Board *b, bool sleeping, int64_t ms);
bool board_panel(void *ctx, const uint8_t *gray, UiDirty update, bool full);
bool board_set_clock(uint32_t utc);
