#pragma once
#include <stdbool.h>

typedef enum { PANEL_FAULT=-1, PANEL_COLD, PANEL_REUSE } PanelStart;

// The UI is the sole scanner. Only the expiry task can shut down parked rails.
void panel_guard_init(void);
PanelStart panel_claim(bool page);
PanelStart panel_park(int vcom_mv);
bool board_release_panel(void);
