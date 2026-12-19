#include "io.h"
#include <stdlib.h>
#include <string.h>

enum { W=UI_WIDTH, H=UI_HEIGHT, STRIDE=W/2 };

Point panel_point(Point p, unsigned rotation)
{
    switch (rotation & 3) {
    case 1: return (Point){ H - 1 - p.y, p.x };
    case 2: return (Point){ W - 1 - p.x, H - 1 - p.y };
    case 3: return (Point){ p.y, W - 1 - p.x };
    default: return p;
    }
}

Point logical_point(Point p, unsigned rotation)
{
    switch (rotation & 3) {
    case 1: return (Point){ p.y, H - 1 - p.x };
    case 2: return panel_point(p, 2);
    case 3: return (Point){ W - 1 - p.y, p.x };
    default: return p;
    }
}

static UiDirty changed(const uint8_t *a, const uint8_t *b, bool *broad)
{
    enum { ROWS=16, BLOCK=ROWS*STRIDE };
    _Static_assert(H%ROWS==0,"complete blocks");
    int left=STRIDE, right=0, top=H, bottom=0, active=0;
    for (int y=0;y<H;y+=ROWS,a+=BLOCK,b+=BLOCK) {
        if (!memcmp(a,b,BLOCK)) continue;
        active+=ROWS;
        for (int j=0;j<ROWS;++j) {
            const uint8_t *p=a+j*STRIDE, *q=b+j*STRIDE;
            if (!memcmp(p,q,STRIDE)) continue;
            if (top==H) top=y+j;
            bottom=y+j+1;
            if (left && memcmp(p,q,left)) {
                int i=0;
                while (p[i]==q[i]) ++i;
                left=i;
            }
            if (right<STRIDE && memcmp(p+right,q+right,STRIDE-right)) {
                int i=STRIDE;
                while (p[i-1]==q[i-1]) --i;
                right=i;
            }
        }
    }
    if (!right) return (UiDirty){0};
    *broad=active>=H/3 && right-left>=STRIDE/2;
    return (UiDirty){2*left,top,2*(right-left),bottom-top};
}

DisplayResult display_update(Display *d, const uint8_t *frame, int period, bool force)
{
    bool full=!d->valid || force;
    bool count=false;
    UiDirty box={0,0,W,H};
    if (!full) {
        bool broad=false;
        box=changed(d->previous,frame,&broad);
        if (!box.h) return DISPLAY_IDLE;
        count=d->turn || (!d->overlay && broad);
        if (count && period>0 && d->count+1>=(unsigned)period) {
            full=true;
            box=(UiDirty){0,0,W,H};
        }
    }
    if (!d->submit || !d->submit(d->ctx,frame,box,full)) {
        d->valid=false;
        return DISPLAY_ERROR;
    }
    int offset=box.y*STRIDE;
    if (box.w>W/2) memcpy(d->previous+offset,frame+offset,box.h*STRIDE);
    else for (int i=0;i<box.h;++i,offset+=STRIDE) {
        int at=offset+box.x/2;
        memcpy(d->previous+at,frame+at,box.w/2);
    }
    d->valid=true;
    if (full) d->count=0;
    else if (count) ++d->count;
    return DISPLAY_UPDATED;
}

Input strip_touch(Point p)
{
    if ((unsigned)p.x < W && (unsigned)p.y < H) return (Input){ INPUT_TOUCH,p.x,p.y };
    if (p.y >= 1300 && (unsigned)p.x < 480) {
        const InputKind keys[] = { INPUT_PREV,INPUT_HOME,INPUT_NEXT };
        return (Input){ .kind=keys[p.x / 160] };
    }
    return (Input){ .kind=INPUT_CANCEL };
}

bool gesture(Gesture *g, Input s, int64_t ms, SharedEvent *out)
{
    if (g->first.kind && ms < g->previous) g->handled = true;
    g->previous = ms;
    if (s.kind == INPUT_CANCEL || (s.kind == INPUT_TOUCH &&
        ((unsigned)s.x >= W || (unsigned)s.y >= H))) {
        g->handled = true;
        return false;
    }
    if (s.kind != INPUT_UP && !g->first.kind) {
        g->start = ms;
        g->first = s;
    }
    if (s.kind != INPUT_UP && s.kind != g->first.kind) g->handled = true;
    if (s.kind != INPUT_UP) g->last = s;
    int dx = g->last.x - g->first.x, dy = g->last.y - g->first.y;
    if (g->first.kind == INPUT_TOUCH && dx * dx + dy * dy > 24 * 24) g->moved = true;
    if (!g->handled && !g->moved && ms - g->start >= 500 &&
        (g->first.kind == INPUT_HOME || g->first.kind == INPUT_TOUCH)) {
        *out = (SharedEvent){ g->first.kind == INPUT_HOME ? EV_RECENT : EV_LONG_PRESS,
                             g->first.x, g->first.y };
        g->handled = true;
        if (s.kind == INPUT_UP) *g = (Gesture){0};
        return true;
    }
    if (s.kind != INPUT_UP) return false;
    Gesture done = *g;
    *g = (Gesture){0};
    if (!done.first.kind || done.handled) return false;
    *out = (SharedEvent){ EV_TAP, done.first.x, done.first.y };
    switch (done.first.kind) {
    case INPUT_HOME: out->type = EV_HOME; break;
    case INPUT_BACK: out->type = EV_BACK; break;
    case INPUT_PREV: out->type = EV_PREV; break;
    case INPUT_NEXT: out->type = EV_NEXT; break;
    case INPUT_TOUCH:
        if (abs(dx) == abs(dy) && abs(dx) >= 64) return false;
        if (abs(dx) >= 64 && abs(dx) > abs(dy))
            out->type = dx > 0 ? EV_SWIPE_RIGHT : EV_SWIPE_LEFT;
        else if (abs(dy) >= 64) out->type = dy > 0 ? EV_SWIPE_DOWN : EV_SWIPE_UP;
        else if (done.moved) return false;
        break;
    default: return false;
    }
    return true;
}

// Portrait, high nibble first -> epdiy inverted portrait, low nibble first.
// Align rows in pairs so partial updates never change an unrelated neighbor.
void frame_to_factory(uint8_t *restrict dst, const uint8_t *restrict src, UiDirty box)
{
    int end=box.y+box.h, right=box.x+box.w;
    for (int tile=box.y&~1;tile<end;tile+=32) {
        int stop=tile+32<end ? tile+32 : end;
        for (int x=box.x;x<right;) {
            const uint8_t *p=src+tile*STRIDE+x/2;
            uint8_t *q=dst+(W-1-x)*(H/2)+tile/2;
            if ((x&1) || x+1==right) {
                int shift=(x&1) ? 0 : 4;
                for (int j=0;tile+2*j<stop;++j) {
                    const uint8_t *row=p+2*j*STRIDE;
                    q[j]=((row[0]>>shift)&15) | ((row[STRIDE]>>shift)<<4);
                }
                ++x;
                continue;
            }
            // Both adjacent output rows share the same two input bytes.
            uint8_t *next=q-H/2;
            for (int y=tile;y<stop;y+=2) {
                unsigned a=p[0], b=p[STRIDE];
                *q++=(a>>4) | (b&0xf0);
                *next++=(a&15) | (b<<4);
                if (y+2<stop) p+=2*STRIDE;
            }
            x+=2;
        }
    }
}
