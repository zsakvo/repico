#include "device.h"
#include "notebook.h"
#include "app_publish.h"
#include "extensions.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static bool display(void *ctx,const uint8_t *p,UiDirty region,bool full) { return p && region.h && region.w; }
static bool present(void *ctx) { return ctx!=NULL; }
static void snap(Device *d,const char *name) {
    if (!getenv("SDK_FRAMES")) return;
    char path[512];
    snprintf(path,sizeof path,"%s/%s.pgm",getenv("SDK_FRAMES"),name);
    assert(raster_pgm(d->raster,path));
}
static void fire(Device *d,int type,int x,int y)
{
    assert(!device_event(d,(SharedEvent){.type=type,.x=x,.y=y}));
    assert(device_draw(d)!=DISPLAY_ERROR);
}
int main(int argc,char **argv)
{
    assert(argc==2);
    Device *d=device_create(display,NULL);
    assert(d && sources_init(&d->sources,argv[1],NULL));
    device_attach(d,catalog_scan(&d->sources));
    app_publish_owner(d,present,d);
    device_tick(d,100,1797523200);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(device_draw(d)==DISPLAY_UPDATED);
    device_tick(d,65100,1797523265);
    const RdPage *p=d->model.page;
    assert(p && p->line_count>4);
    uint32_t start=p->chapter_offset;
    char first[256];
    strcpy(first,p->lines[1].text);
    fire(d,EV_LONG_PRESS,150,p->lines[1].y+2);
    assert(d->study.mode==SELECT_TEXT && !strcmp(d->study.query,first));
    snap(d,"select");
    fire(d,EV_TAP,483,1115);
    fire(d,EV_TAP,483,1115);
    unsigned n=0;
    Excerpt note;
    assert(!notebook_read(d,0,&note,&n) && n==1 && !strcmp(note.text,first));
    fire(d,EV_TAP,160,1115);
    assert(!strcmp(d->study.clip,first));
    fire(d,EV_TAP,461,607);
    assert(!strcmp(d->study.query,first+3));
    fire(d,EV_TAP,169,611);
    assert(!strcmp(d->study.query,first));
    fire(d,EV_TAP,480,810);
    assert(d->study.scanning);
    for (int i=0;d->study.scanning && i<1000;i++) study_tick(d);
    assert(!d->study.scanning && d->study.count==7);
    assert(device_draw(d)!=DISPLAY_ERROR);
    snap(d,"results");
    fire(d,EV_TAP,172,906);
    assert(d->study.returnable && !study_active(d));
    fire(d,EV_TAP,127,46);
    assert(!d->study.returnable && p->chapter_offset==start);
    fire(d,EV_MENU,0,0);
    fire(d,EV_TAP,445,877);
    assert(d->study.mode==INPUT_TEXT);
    fire(d,EV_TAP,143,470);
    assert(!strcmp(d->study.query,first));
    snap(d,"editor");
    fire(d,EV_NEXT,0,0);
    assert(!study_active(d));
    RdSearch cursor={0};
    for (int i=0;i<100;i++) {
        int status=rd_search_step(d->book,"needle-in-a-book",&cursor);
        if (status || cursor.found) break;
    }
    assert(cursor.found && cursor.match>16000);
    assert(!rd_search_finish(d->book) && p->chapter_offset==start);
    char def[256];
    assert(!dictionary_query(d,"Tea",def,sizeof def) && !strcmp(def,"茶"));
    assert(dictionary_query(d,"coffee",def,sizeof def)==RD_END);
    Manifest m={0};
    cJSON *v=NULL,*args=cJSON_Parse("[0]");
    assert(!strcmp(extension_run(&m,"reading.excerpts",args,&v),"DENIED"));
    m.permissions=SDK_READING;
    assert(!extension_run(&m,"reading.excerpts",args,&v));
    assert(!strcmp(cJSON_GetObjectItem(v,"text")->valuestring,first));
    cJSON_Delete(v);cJSON_Delete(args);
    assert(!extension_run(&m,"reading.days",NULL,&v));
    assert(cJSON_GetArraySize(cJSON_GetObjectItem(v,"seconds"))==93);
    assert(cJSON_GetArrayItem(cJSON_GetObjectItem(v,"seconds"),0)->valueint==65);
    cJSON_Delete(v);
    assert(!standby_set(d,1));
    assert(!device_action(d,(SharedAction){.type=ACT_SLEEP}));
    assert(device_draw(d)!=DISPLAY_ERROR);
    snap(d,"month");
    d->model.pin_set=true;
    UiCanvas c=raster_canvas(d->raster);
    assert(!standby_draw(d,&c));
    device_destroy(d);
    puts("Study OK: long press, edit, excerpts, search, return, clipboard, dictionary, permissions, daily history, PIN privacy");
}
