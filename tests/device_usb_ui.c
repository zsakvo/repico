#include "device.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void tap(Device *d, int x, int y)
{
    assert(!device_event(d,(SharedEvent){EV_TAP,x,y}));
}

int main(int argc, char **argv)
{
    Device *d = device_create(NULL,NULL);
    assert(d && argc==2 && sources_init(&d->sources,argv[1],NULL));
    device_attach(d,catalog_scan(&d->sources));
    assert(d->library && d->model.sd_ready && d->model.usb_available);
    assert(device_action(d,(SharedAction){.type=ACT_TRANSFER,.index=3,.value=1})==RD_RANGE);
    assert(!d->usb_requested);
    device_tick(d,6000,0);
    tap(d,462,1093);
    tap(d,132,900);
    tap(d,565,203);
    assert(d->ui.route==UI_TRANSFER && d->ui.tab==2);
    tap(d,303,1052);
    assert(d->ui.panel==UI_USB_CONFIRM && !d->usb_requested);
    tap(d,126,1148);
    assert(!d->usb_requested);
    tap(d,303,1052);
    d->model.sd_ready=false;
    tap(d,494,1148);
    assert(!d->usb_requested);
    d->model.sd_ready=true;
    d->scan_requested=true;
    assert(device_event(d,(SharedEvent){EV_TAP,494,1148})==RD_RANGE);
    assert(!d->usb_requested);
    d->scan_requested=false;
    tap(d,303,1052);
    d->pending_save=true;
    char path[RD_PATH];
    memcpy(path,d->prefs_path,sizeof(path));
    d->prefs_path[0]=0;
    assert(device_event(d,(SharedEvent){EV_TAP,494,1148})==RD_IO);
    assert(!d->usb_requested);
    memcpy(d->prefs_path,path,sizeof(path));
    tap(d,303,1052);
    tap(d,494,1148);
    assert(d->usb_requested && !d->pending_save);
    device_destroy(d);
    puts("USB routing: explicit confirmation, SD ownership, preferences barrier passed");
}
