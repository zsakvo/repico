#pragma once
#include "raster.h"

// A synchronous adapter must finish consuming the frame before returning.
// 返回前须等待扫描完成。失败时保留上帧，下次执行整刷。
typedef bool (*Present)(void *ctx, const uint8_t *pixels, UiDirty update, bool full);
typedef struct {
    Present submit;
    void *ctx;
    bool valid;
    unsigned count;
    bool turn, fast_text, overlay; // Set before synchronous submit. Full always wins.
    uint8_t previous[FRAME_BYTES];
} Display;
typedef enum { DISPLAY_ERROR=-1, DISPLAY_IDLE, DISPLAY_UPDATED } DisplayResult;
DisplayResult display_update(Display *d, const uint8_t *frame, int period, bool force);

typedef struct { int x, y; } Point;
Point panel_point(Point logical, unsigned rotation);
Point logical_point(Point physical, unsigned rotation);

typedef enum { INPUT_UP, INPUT_TOUCH, INPUT_HOME, INPUT_PREV, INPUT_NEXT, INPUT_BACK,
               INPUT_CANCEL } InputKind;
typedef struct { InputKind kind; int x, y; } Input;
typedef struct {
    Input first, last;
    int64_t start, previous;
    bool moved, handled;
} Gesture;
Input strip_touch(Point p);
bool gesture(Gesture *g, Input s, int64_t milliseconds, SharedEvent *out);
void frame_to_factory(uint8_t *dst, const uint8_t *src, UiDirty box);
