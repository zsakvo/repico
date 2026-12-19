// Native comparison of unchanged frames, including CJK, bold, preview and clock.
#include "raster.h"
#include <assert.h>
#include <stdio.h>
#include <time.h>
#include <string.h>

static void sample(UiCanvas c)
{
    c.fill(c.ctx,0,0,UI_WIDTH,UI_HEIGHT,15);
    c.text(c.ctx,40,22,300,120,UI_CLOCK,"09:41");
    c.text(c.ctx,352,38,300,32,UI_BOLD|UI_RIGHT,"阅读进度 56%");
    c.text(c.ctx,32,155,620,32,UI_CENTER,"第一章　山水风光 2026");
    for (int i=0; i<20; ++i) {
        static const char *lines[]={
            "空山新雨后，天气晚来秋。明月松间照，",
            "清泉石上流。竹喧归浣女，莲动下渔舟。",
            "随意春芳歇，王孙自可留。春江花月夜。",
            "春江潮水连海平，海上明月共潮生。…",
            "滟滟随波千万里，何处春江无月明？"
        };
        c.text(c.ctx,32,210+45*i,620,35,UI_BODY|UI_JUSTIFY,lines[i%5]);
    }
    c.text(c.ctx,32,1170,620,24,UI_MUTED|UI_RIGHT,"2026-12-12 / 100%  12345");
}

int main(int argc,char **argv)
{
    assert(argc==2);
    Raster *r=raster_create();
    assert(r);
    UiCanvas c=raster_canvas(r);
    sample(c);
    uint8_t pixels[FRAME_BYTES];
    memcpy(pixels,raster_pixels(r),FRAME_BYTES);
    clock_t t=clock();
    for (int i=0; i<300; ++i) sample(c);
    double average=(clock()-t)*1000.0/CLOCKS_PER_SEC/300;
    assert(!memcmp(pixels,raster_pixels(r),FRAME_BYTES));
    assert(raster_pgm(r,argv[1]));
    for (int i=0; i<3; ++i) {
        assert(raster_font(r,"main/pico_core.ttf",false));
        sample(c);
        assert(!memcmp(pixels,raster_pixels(r),FRAME_BYTES));
        assert(raster_font(r,NULL,false));
    }
    raster_destroy(r);
    printf("300 repeated pages averaged %.3f ms render CPU per frame\n",average);
}
