#pragma once
#include "ui.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Script Script;
enum { SCRIPT_UNAVAILABLE = -6 };
int script_info(const char *manifest_path, char out[96]);
int script_open(Script **out, const char *manifest_path);
// Before drawing, apply script_region() as a pixel clip to the text renderer.
// Empty region means no clip on a forced redraw. Reset the clip after drawing.
int script_draw(Script *script, const UiCanvas *canvas);
void script_shown(Script *script);
bool script_capture_safe(const Script *script);
void script_status_changed(Script *script);
int script_event(Script *script, SharedEvent event);
int script_tick(Script *script);
bool script_dirty(const Script *script);
// Another screen has replaced the app's pixels. The next render must repaint all.
void script_invalidate(Script *script);
bool script_owns_keys(const Script *script);
UiDirty script_region(const Script *script, int *mode);
int script_swipe(Script *script, SharedEvent event, int start_x, int start_y);
int script_key(Script *script, int key, bool long_press);
int script_touch(Script *script, bool cancel, int x, int y);
bool script_downloading_book(const Script *script);
bool script_networked(const Script *script);
bool script_take_wifi(Script *script);
void script_abandon(Script *script);
void script_close(Script *script);

#ifdef __cplusplus
}
#endif
