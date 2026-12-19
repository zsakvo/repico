// Native input-to-pixels benchmark. No panel, I2C, PMIC or radio is opened.
#include "device.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { TURNS=40 };
static uint8_t physical[FRAME_BYTES];
static clock_t packed;
static bool present(void *ctx,const uint8_t *gray,UiDirty area,bool full)
{
    (void)ctx;
    (void)full;
    frame_to_factory(physical,gray,area);
    packed=clock();
    return true;
}

static double us(clock_t t) { return 1e6*t/(CLOCKS_PER_SEC*TURNS); }

static void measure(const char *path,bool warm)
{
    Device *d=device_create(present,NULL);
    assert(d && sources_init(&d->sources,path,NULL));
    device_attach(d,catalog_scan(&d->sources));
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(device_draw(d)==DISPLAY_UPDATED);
    clock_t idle=0, render=0, layout=0;
    int lines=0;
    for (int i=0;i<TURNS;++i) {
        d->now+=2000;
        clock_t t=clock();
        if (warm) while (device_prepaint(d)) {}
        idle+=clock()-t;
        t=clock();
        assert(!device_event(d,(SharedEvent){.type=EV_NEXT}));
        clock_t middle=clock();
        assert(device_draw(d)==DISPLAY_UPDATED);
        assert(d->heated_lines==(warm ? d->model.page->line_count : 0));
        layout+=middle-t;
        render+=packed-middle;
        lines+=d->heated_lines;
    }
    printf("host %s us/turn: off-path %.1f, input+layout %.1f, render+diff+pack %.1f, "
           "total on-path %.1f (%d/%d lines prepainted on average)\n",warm ? "warm" : "cold",
           us(idle),us(layout),us(render),us(layout+render),lines,TURNS);
    device_destroy(d);
}

int main(int argc,char **argv)
{
    assert(argc==3);
    measure(argv[1],false);
    measure(argv[2],true);
}
