#pragma once
#include "ui.h"

enum { FRAME_BYTES = UI_WIDTH * UI_HEIGHT / 2 };
typedef struct Raster Raster;

Raster *raster_create(void);
void raster_destroy(Raster *r);
void raster_set_clip(Raster *r, UiDirty region);
void raster_system_ui(Raster *r, bool enabled);
void raster_apply_preview(Raster *r, int target);
void raster_reset_fonts(Raster *r);
void raster_set_rotation(Raster *r, int quarter_turns);
UiCanvas raster_canvas(Raster *r);
// Borrow a complete frame for off-screen drawing. NULL returns to owned storage.
uint8_t *raster_swap(Raster *r, uint8_t *target);
const uint8_t *raster_pixels(Raster *r);
bool raster_book_font(Raster *r, const char *path);
void raster_use_book_font(Raster *r, bool enabled);
bool raster_font(Raster *r, const char *path, bool preview);
#ifndef ESP_PLATFORM
bool raster_pgm(Raster *r, const char *path);
#endif
void raster_pixel(Raster *r, int x, int y, int shade, int opacity);
bool raster_valid_font(Raster *r, const char *path);
bool raster_valid_image(const char *path);
void raster_image(void *, int, int, int, int, const char *);
int raster_thumbnail(Raster *,int,int,int,int,const char *,const uint8_t *,int,uint8_t *);
void raster_drop_covers(Raster *);
bool raster_illustration(void *, int, int, int, int, const char *, UiArtMode);
void raster_cover(void *, int, int, int, int, const char *);
