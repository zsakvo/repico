// Standalone panel CPU benchmark and pixel-accurate regression.
// cc -std=c11 -O2 -Iplatform -Iui -Ireader -Ispec platform/io.c tests/device_display.c -o build/device/display
#include "io.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <string.h>

enum { W=UI_WIDTH, H=UI_HEIGHT, S=W/2, N=250 };
static uint8_t frame[FRAME_BYTES], blank[FRAME_BYTES], packed[FRAME_BYTES], reference[FRAME_BYTES];
static Display display;
static UiDirty submitted;
static bool full, reject;

static bool present(void *ctx,const uint8_t *data,UiDirty area,bool force)
{
    (void)ctx;
    assert(data);
    submitted=area;
    full=force;
    return !reject;
}

static unsigned state=5;
static unsigned random_below(unsigned bound)
{
    state=1664525*state+1013904223;
    return (state>>8)%bound;
}

static void check_pixels(void)
{
    for (int i=0;i<FRAME_BYTES;++i) frame[i]=random_below(256);
    for (int i=0;i<160;++i) {
        int x=random_below(W), y=random_below(H);
        UiDirty b={x,y,1+random_below(W-x),1+random_below(H-y)};
        frame_to_factory(packed,frame,b);
        for (int j=y&~1;j<y+b.h;j+=2) {
            for (int k=x;k<x+b.w;++k) {
                int at=j*S+k/2, shift=(k&1)?0:4;
                reference[(W-1-k)*H/2+j/2]=((frame[at]>>shift)&15) | ((frame[at+S]>>shift)<<4);
            }
        }
        assert(!memcmp(packed,reference,sizeof(packed)));
    }
    assert(display_update(&display,frame,0,false)==DISPLAY_UPDATED && full);
    for (int i=0;i<128;++i) {
        int x=S, y=H, right=0, bottom=0;
        for (int j=0;j<=i%11;++j) frame[random_below(FRAME_BYTES)]^=0x37;
        for (int j=0;j<FRAME_BYTES;++j) {
            if (frame[j]==display.previous[j]) continue;
            if (j%S<x) x=j%S;
            if (j%S>=right) right=j%S+1;
            if (j/S<y) y=j/S;
            if (j/S>=bottom) bottom=j/S+1;
        }
        assert(display_update(&display,frame,0,false)==DISPLAY_UPDATED && !full);
        assert(submitted.x==2*x && submitted.y==y && submitted.w==2*(right-x) && submitted.h==bottom-y);
        assert(!memcmp(frame,display.previous,FRAME_BYTES));
    }
}

static double us(clock_t start) { return 1e6*(clock()-start)/(N*CLOCKS_PER_SEC); }

int main(void)
{
    display.submit=present;
    check_pixels();
    memset(frame,0,FRAME_BYTES);
    display_update(&display,frame,0,true);
    clock_t t=clock();
    for (int i=0;i<N;++i) assert(display_update(&display,frame,0,false)==DISPLAY_IDLE);
    double idle=us(t);
    t=clock();
    for (int i=0;i<N;++i) {
        frame[600*S+165]^=0xf0;
        assert(display_update(&display,frame,0,false)==DISPLAY_UPDATED);
    }
    double small=us(t);
    for (int y=80;y<1152;++y)
        if (y%48<34) memset(frame+y*S+20,0xac,S-40);
    t=clock();
    for (int i=0;i<N;++i) assert(display_update(&display,i%2 ? blank : frame,0,false)==DISPLAY_UPDATED);
    double large=us(t);
    t=clock();
    for (int i=0;i<N;++i) frame_to_factory(packed,frame,(UiDirty){0,0,W,H});
    printf("host, us per call: idle %.2f, one pixel %.2f, text %.2f, rotate %.2f\n",idle,small,large,us(t));
}
