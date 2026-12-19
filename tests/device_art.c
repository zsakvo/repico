#include "device.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int draws;
static bool present(void *ctx,const uint8_t *pixels,UiDirty update,bool full)
{
    (void)ctx;
    (void)full;
    assert(pixels && update.w && update.h);
    ++draws;
    return true;
}

static int shade(const Device *d,int x,int y)
{
    int i=y*UI_WIDTH+x;
    return (raster_pixels(d->raster)[i/2]>>((i&1) ? 0 : 4))&15;
}

int main(int argc,char **argv)
{
    Device *d=device_create(present,NULL);
    assert(argc==2 && d && sources_init(&d->sources,argv[1],NULL));
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.book_count==10 && !*d->model.books[9].cover);
    d->ui.route=UI_SHELF;
    d->ui.tab=2;
    d->ui.page=1;
    assert(device_draw(d)==DISPLAY_UPDATED && d->ui.order[9]==9);
    device_tick(d,500,1700000000);
    device_draw(d);
    for (int i=1;i<=16 && !*d->model.books[9].cover;++i) {
        device_tick(d,500+i*25,1700000000);
        device_draw(d);
    }
    assert(*d->model.books[9].cover && !d->library->cover_pos);
    device_tick(d,3100,1700000000);
    assert(device_draw(d)==DISPLAY_UPDATED);
    assert(shade(d,68,390)==13);
    int frames=draws;
    assert(!device_event(d,(SharedEvent){EV_TAP,134,419}));
    assert(d->book && rd_fingerprint_pending(d->book) && draws==frames);
    const RdPage *p=d->model.page;
    assert(p && *p->illustration && p->image_w>100);
    assert(device_draw(d)==DISPLAY_UPDATED && shade(d,p->image_x+12,p->image_y+20)==13);
    assert(p->image_y==88 && p->image_h==1216-88-64 && p->caption_line==1);
    for (int y=88;y<1216-64;y++)
        for (int x=0;x<684;x++)
            if (x<p->image_x || x>=p->image_x+p->image_w) assert(shade(d,x,y)==15);
    d->gesture.first.kind=INPUT_TOUCH;
    device_tick(d,6000,1700000000);
    assert(rd_fingerprint_pending(d->book));
    d->gesture=(Gesture){0};
    int steps=0;
    while (rd_fingerprint_pending(d->book)) {
        assert(++steps<360);
        device_tick(d,6000+steps*15,1700000000);
        device_draw(d);
    }
    assert(steps>20);
    RdHistory history;
    assert(!rd_lookup(d->sources.cache,d->model.books[9].path,&history));
    for (int chapter=1;chapter<=3;++chapter) {
        assert(!device_action(d,(SharedAction){.type=ACT_CHAPTER,.index=chapter}));
        assert(*p->illustration && p->image_h<=216 && p->line_count>5);
        assert(device_draw(d)!=DISPLAY_ERROR && shade(d,p->image_x+6,p->image_y+8)==13);
    }
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!d->book);
    device_destroy(d);
    printf("EPUB pixels OK: visible thumbnail, inline title, deferred fingerprint %d slices\n",steps);
}
