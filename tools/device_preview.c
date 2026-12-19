#include "device.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool output(void *ctx, const uint8_t *frame, UiDirty dirty, bool full)
{
    FILE *f = fopen(ctx,"wb");
    if (!f) return false;
    size_t n = fwrite(frame,1,FRAME_BYTES,f);
    return !fclose(f) && n == FRAME_BYTES;
}

// Preview PIN is session-only. No credentials are saved in the mock volumes.
static bool session_only(const uint8_t *data, size_t size)
{
    return (data && size == LOCK_BYTES) || (!data && !size);
}

int main(int argc, char **argv)
{
    if (argc != 4) return 1;
    Device *d = device_create(output,argv[3]);
    if (!d || !sources_init(&d->sources,argv[1],argv[2])) return 2;
    lock_init(&d->lock,true,NULL,0,session_only);
    device_attach(d,catalog_scan(&d->sources));
    char line[96];
    while (fgets(line,sizeof(line),stdin)) {
        long long ms;
        int kind,x,y;
        if (sscanf(line,"%lld %d %d %d",&ms,&kind,&x,&y) != 4) break;
#ifdef PICO_SCREEN_FIXTURE
        d->model.battery=72;
        device_tick(d,ms,1791679260);  // 2026-10-11, 08:41 UTC+8
#else
        device_tick(d,ms,time(NULL));
#endif
        if (kind >= INPUT_UP && kind <= INPUT_CANCEL) {
            device_input(d,(Input){kind,x,y});
        }
        if (d->scan_requested) {
            d->scan_requested = false;
            device_detach(d);
            device_attach(d,catalog_scan(&d->sources));
        }
        DisplayResult result = device_draw(d);
        printf("@pico %d %d %d\n",result,d->ui.route,d->model.book_count);
        fflush(stdout);
    }
    device_destroy(d);
    return 0;
}
