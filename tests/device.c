#include "device.h"
#include "lunar.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

static struct { int frames; bool fail, full; UiDirty box; } panel;

static bool present(void *ctx, const uint8_t *pixels, UiDirty region, bool full)
{
    assert(ctx == &panel && pixels && region.w && region.h);
    panel.box = region;
    panel.full = full;
    ++panel.frames;
    return !panel.fail;
}

static void check_frames(void)
{
    Display *d = calloc(1,sizeof(*d));
    uint8_t *p = calloc(1,FRAME_BYTES);
    assert(p && d && FRAME_BYTES == 415872);
    d->ctx = &panel;
    d->submit = present;
    assert(display_update(d,p,5,false) == DISPLAY_UPDATED && panel.full);
    assert(display_update(d,p,5,false) == DISPLAY_IDLE);
    p[342*11 + 12] = 0x45;
    assert(display_update(d,p,5,false) == DISPLAY_UPDATED && !panel.full);
    assert(panel.box.x == 24 && panel.box.y == 11 && panel.box.w == 2 && panel.box.h == 1);
    p[0] = 7;
    panel.fail = true;
    assert(display_update(d,p,5,false) == DISPLAY_ERROR && !d->valid && !d->previous[0]);
    panel.fail = false;
    assert(display_update(d,p,5,false) == DISPLAY_UPDATED && panel.full);
    assert(display_update(d,p,5,true) == DISPLAY_UPDATED && panel.full);
    p[0] = 8;
    assert(display_update(d,p,1,false) == DISPLAY_UPDATED && !panel.full);
    memset(p,0x98,FRAME_BYTES);
    assert(display_update(d,p,1,false) == DISPLAY_UPDATED && panel.full);
    uint8_t *physical = calloc(1,FRAME_BYTES);
    assert(physical);
    for (int i=0; i<FRAME_BYTES; ++i) p[i] = (uint8_t)(i * 37 + (i>>10));
    frame_to_factory(physical,p,(UiDirty){0,0,UI_WIDTH,UI_HEIGHT});
    for (int y=0; y<UI_HEIGHT; ++y)
        for (int x=0; x<UI_WIDTH; ++x) {
            Point q = panel_point((Point){x,y},3);
            int actual = physical[(q.y*UI_HEIGHT + q.x)/2] >> ((q.x&1)*4);
            int expected = p[(y*UI_WIDTH+x)/2] >> ((1-(x&1))*4);
            assert((actual & 15) == (expected & 15));
        }
    memset(p,255,FRAME_BYTES);
    memset(physical,0,FRAME_BYTES);
    frame_to_factory(physical,p,(UiDirty){0,1215,2,1});
    int changed = 0;
    for (int i=0; i<FRAME_BYTES; ++i) changed += !!physical[i];
    assert(changed==2 && physical[FRAME_BYTES-1]==255);
    free(physical);
    free(p);
    free(d);
    for (unsigned r = 0; r < 4; ++r)
        for (int y = 0; y < UI_HEIGHT; ++y)
            for (int x = 0; x < UI_WIDTH; ++x) {
                Point q = panel_point((Point){x,y},r);
                assert(q.x >= 0 && q.x < ((r&1) ? UI_HEIGHT : UI_WIDTH));
                assert(q.y >= 0 && q.y < ((r&1) ? UI_WIDTH : UI_HEIGHT));
                Point p2 = logical_point(q,r);
                assert(p2.x == x && p2.y == y);
            }
}

static void check_input(void)
{
    Gesture g = {0};
    SharedEvent event;
    Input home = strip_touch((Point){160,1300}), up = {0};
    assert(home.kind == INPUT_HOME && strip_touch((Point){159,1300}).kind == INPUT_PREV);
    assert(strip_touch((Point){320,1300}).kind == INPUT_NEXT);
    assert(strip_touch((Point){480,1300}).kind == INPUT_CANCEL);
    assert(!gesture(&g,home,100,&event));
    assert(gesture(&g,up,599,&event) && event.type == EV_HOME);
    assert(!gesture(&g,home,700,&event));
    assert(gesture(&g,home,1200,&event) && event.type == EV_RECENT);
    assert(!gesture(&g,up,1300,&event));
    assert(!gesture(&g,home,200,&event));
    assert(!gesture(&g,up,199,&event));
    for (int dx = -80; dx <= 80; ++dx)
        for (int dy = -80; dy <= 80; ++dy) {
            Input a = {INPUT_TOUCH,300,300}, b = {INPUT_TOUCH,300+dx,300+dy};
            assert(!gesture(&g,a,0,&event));
            assert(!gesture(&g,b,50,&event));
            bool fired = gesture(&g,up,51,&event);
            if (dx*dx + dy*dy <= 24*24) assert(fired && event.type == EV_TAP);
            else if (abs(dx) >= 64 && abs(dx) > abs(dy))
                assert(fired && event.type == (dx>0 ? EV_SWIPE_RIGHT : EV_SWIPE_LEFT));
            else if (abs(dy) >= 64 && abs(dy) > abs(dx))
                assert(fired && event.type == (dy>0 ? EV_SWIPE_DOWN : EV_SWIPE_UP));
            else assert(!fired);
        }
    Input a = {INPUT_TOUCH,10,30};
    assert(!gesture(&g,a,1,&event));
    assert(gesture(&g,a,501,&event) && event.type == EV_LONG_PRESS);
    assert(!gesture(&g,up,502,&event));
}

static void check_calendar(void)
{
    char text[96];
    assert(!lunar_date(-25538,text) && !*text);
    assert(lunar_date(-25537,text) && !strcmp(text,"庚子年 正月初一"));
    assert(lunar_date(19762,text) && !strcmp(text,"癸卯年 腊月三十"));
    assert(lunar_date(19763,text) && !strcmp(text,"甲辰年 正月初一"));
    assert(lunar_date(20294,text) && !strcmp(text,"乙巳年 闰六月初一"));
    assert(lunar_date(20500,text) && !strcmp(text,"乙巳年 腊月廿九"));
    assert(lunar_date(20501,text) && !strcmp(text,"丙午年 正月初一"));
    assert(lunar_date(20737,text) && !strcmp(text,"丙午年 九月初二")); // 2026-10-11
    assert(lunar_date(47846,text) && !strcmp(text,"庚申年 腊月初一"));
    assert(!lunar_date(47847,text) && !*text);
    for (int i = -25537; i <= 47846; ++i) assert(lunar_date(i,text) && *text);
}

static void check_midnight(void)
{
    Device *d = device_create(present,&panel);
    assert(d);
    time_t monday = 1736092800; // 2025-01-06 00:00 UTC+8
    for (int day=0; day<7; ++day) {
        time_t midnight = monday + day*86400;
        for (int before=1; before<=450; before+=17)
            for (int after=0; after<=450; after+=15) {
                d->clock = d->now = d->last_input = 0;
                d->prefs = (Preferences){0};
                d->model.sleep_minutes = 0;
                d->ui.route = UI_READER;
                device_tick(d,0,midnight-before);
                device_tick(d,(before+after)*1000,midnight+after);
                assert(d->model.weekday==day);
                assert(d->prefs.reading[day]==after*1000);
                assert(d->prefs.reading[(day+6)%7]==(day ? before*1000 : 0));
                assert(d->model.streak_days==(after ? 2 : 1));
            }
    }
    d->prefs = (Preferences){0};
    d->clock = d->now = 0;
    d->model.sleep_minutes = 1;
    device_tick(d,0,monday-30);
    device_tick(d,120000,monday+90);
    assert(d->prefs.reading[0]==30000 && d->sleeping);
    device_destroy(d);
}

static uint32_t captured;
static bool clock_ok;

static bool fake_clock(uint32_t seconds)
{
    captured = seconds;
    return clock_ok;
}

static void check_date(void)
{
    Device *d = device_create(present,&panel);
    assert(d);
    d->set_clock = fake_clock;
    const char *invalid[] = {"", "200001010759", "210001010000", "2099123123590",
                            "202302290000", "200003000000", "200002290a00",
                            "203012312460", "203001012360", "203013010001", "203004310000"};
    SharedAction a = {.type=ACT_SETTING,.index=SET_DATE};
    for (size_t j=0; j<sizeof(invalid)/sizeof(invalid[0]); ++j) {
        strcpy(a.text,invalid[j]);
        assert(device_action(d,a)==RD_RANGE && !captured);
    }
    strcpy(a.text,"200001010800");
    assert(device_action(d,a)==RD_IO && captured==946684800u);
    clock_ok = true;
    strcpy(a.text,"200002290800");
    assert(!device_action(d,a) && captured==951782400u);
    strcpy(a.text,"209912312359");
    assert(!device_action(d,a) && captured==4102415940u);
    device_destroy(d);
}

static void enter(Lock *l, const char *pin, int64_t ms)
{
    for (int i=0; i<4; ++i) {
        int index = pin[i] == '0' ? 10 : pin[i]-'1';
        lock_input(l,(SharedEvent){EV_TAP,162+180*(index%3),530+130*(index/3)},ms);
    }
}

static void regular_lock_text(void *ctx, int x, int y, int w, int size, int flags, const char *text)
{
    assert(!(flags & UI_BOLD));
}

static void check_lock(void)
{
    static const uint8_t credential[] = {
        0x31,0x4e,0x49,0x50,0x10,0x27,0,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,
        0x1c,0x67,0x69,0x15,0xf1,0x35,0xe2,0x4e,0x7c,0xb7,0x94,0x72,0x47,0x0b,0x9f,0x64,
        0xce,0x90,0x6a,0x8b,0xcb,0x6e,0xd8,0xcd,0xd5,0x9c,0x4a,0x0f,0x13,0xa9,0xc5,0xd3
    };
    Lock l;
    lock_init(&l,false,NULL,0,NULL);
    assert(l.locked && l.blocked);
    lock_init(&l,true,NULL,0,NULL);
    assert(!l.locked && !l.blocked);
    for (unsigned n=0; n<sizeof(credential); ++n) {
        lock_init(&l,true,credential,n,NULL);
        assert(l.locked && l.blocked);
    }
    lock_init(&l,true,credential,sizeof(credential),NULL);
    assert(l.locked && !l.blocked);
    enter(&l,"1122",0);
    assert(l.locked && l.retry>0);
    enter(&l,"0841",100);
    assert(l.locked);
    enter(&l,"0841",l.retry);
    assert(l.readonly && !lock_begin(&l,false) && !lock_begin(&l,true));
    assert(!l.locked && !l.n && !memcmp(l.digits,"\0\0\0",4));
    lock_arm(&l);
    assert(l.locked);
    Device *d = device_create(present,&panel);
    assert(d);
    UiCanvas canvas = raster_canvas(d->raster);
    canvas.text = regular_lock_text;
    for (int step = PIN_UNLOCK; step <= PIN_CLEAR; ++step)
        lock_draw(&(Lock){.step=step},&canvas,0);
    lock_draw(&(Lock){.blocked=true},&canvas,0);
    lock_draw(&(Lock){.mismatch=true,.retry=1},&canvas,0);
    d->lock = l;
    assert(device_action(d,(SharedAction){.type=ACT_APP}) == RD_RANGE);
    device_event(d,(SharedEvent){.type=EV_HOME});
    assert(d->lock.locked);
    assert(device_draw(d) == DISPLAY_UPDATED);
    enter(&d->lock,"0841",2000);
    assert(!d->lock.locked);
    assert(!device_event(d,(SharedEvent){EV_TAP,440,1080}) && d->ui.route == UI_APPS);
    assert(!device_action(d,(SharedAction){.type=ACT_SLEEP}));
    assert(d->lock.locked && d->sleeping);
    device_event(d,(SharedEvent){.type=EV_HOME});
    assert(!d->sleeping && d->lock.locked && d->ui.route == UI_APPS);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(d->lock.locked && d->ui.route == UI_APPS);
    enter(&d->lock,"0841",3000);
    assert(!d->lock.locked && d->ui.route == UI_APPS);
    device_destroy(d);
}

static uint8_t stored_pin[LOCK_BYTES];
static int writes;
static bool fail_writes;

static bool save_pin(const uint8_t *data, size_t size)
{
    if (fail_writes) return false;
    ++writes;
    if (data) {
        assert(size == LOCK_BYTES);
        memcpy(stored_pin,data,size);
    } else {
        assert(!size);
        memset(stored_pin,0,sizeof(stored_pin));
    }
    return true;
}

static void check_enrollment(void)
{
    Lock l;
    lock_init(&l,true,NULL,0,save_pin);
    assert(!lock_begin(&l,true) && lock_begin(&l,false));
    enter(&l,"0009",0);
    assert(l.step==PIN_CONFIRM && !l.required && !writes);
    enter(&l,"0008",5);
    assert(l.step==PIN_NEW && l.mismatch && !writes);
    enter(&l,"0009",10);
    enter(&l,"0009",20);
    assert(l.required && !l.locked && writes==1);
    uint8_t before[LOCK_BYTES];
    memcpy(before,stored_pin,LOCK_BYTES);
    lock_init(&l,true,stored_pin,sizeof(stored_pin),save_pin);
    assert(l.locked && !l.readonly && !lock_begin(&l,false));
    enter(&l,"0009",30);
    assert(!l.locked && lock_begin(&l,false));
    enter(&l,"0008",31);
    assert(l.step==PIN_CHANGE && l.retry>31);
    assert(lock_input(&l,(SharedEvent){.type=EV_HOME},32));
    assert(lock_begin(&l,false));
    enter(&l,"0009",33);
    assert(l.step==PIN_CHANGE && writes==1);
    enter(&l,"0009",2000);
    enter(&l,"2849",2010);
    assert(l.step==PIN_CONFIRM && !memcmp(before,stored_pin,LOCK_BYTES));
    lock_arm(&l);
    assert(l.locked && l.step==PIN_UNLOCK);
    enter(&l,"0009",2020);
    assert(lock_begin(&l,false));
    enter(&l,"0009",2030);
    enter(&l,"2849",2040);
    enter(&l,"2849",2050);
    assert(!l.locked && writes==2 && memcmp(before+8,stored_pin+8,16));
    lock_init(&l,true,stored_pin,sizeof(stored_pin),save_pin);
    enter(&l,"2849",3000);
    assert(lock_begin(&l,true));
    enter(&l,"0009",3010);
    assert(l.step==PIN_REMOVE && writes==2);
    enter(&l,"2849",5000);
    assert(l.step==PIN_CLEAR && writes==2);
    assert(lock_input(&l,(SharedEvent){EV_TAP,185,535},5010));
    assert(!l.locked && l.required && writes==2);
    assert(lock_begin(&l,true));
    enter(&l,"2849",5020);
    assert(lock_input(&l,(SharedEvent){EV_TAP,480,535},5030));
    assert(!l.locked && !l.required && writes==3);
    fail_writes = true;
    assert(lock_begin(&l,false));
    enter(&l,"1122",6000);
    enter(&l,"1122",7000);
    assert(l.blocked && l.locked && writes==3);
    fail_writes = false;
}

static Device *load(const char *sd, const char *flash)
{
    Device *d = device_create(present,&panel);
    assert(d && sources_init(&d->sources,sd,flash));
    Catalog *c = catalog_scan(&d->sources);
    assert(c);
    device_attach(d,c);
    device_tick(d,0,1735689600);
    return d;
}

static void snap(Device *d, const char *root, const char *name)
{
    char path[RD_PATH];
    assert(path_join(path,root,name));
    assert(device_draw(d) == DISPLAY_UPDATED);
    assert(raster_pgm(d->raster,path));
    d->dirty = true;
    assert(device_draw(d) == DISPLAY_IDLE);
}

static int transfers;
static int mock_transfer(Device *d, int mode)
{
    if (mode < 0) return RD_OK;
    ++transfers;
    assert(mode == 0 || mode == 1);
    d->model.transferring = !!mode;
    d->model.transfer_mode = mode;
    return RD_OK;
}

static void check_transfer_lifecycle(Device *d)
{
    d->transfer = mock_transfer;
    d->model.transfer_available = true;
    assert(!device_event(d,(SharedEvent){EV_TAP,440,1080}));
    assert(d->ui.route == UI_APPS);
    assert(!device_event(d,(SharedEvent){EV_TAP,145,840}));
    assert(d->ui.route == UI_TRANSFER && !transfers && !d->model.transferring);
    assert(!device_event(d,(SharedEvent){EV_TAP,340,1150}));
    assert(d->model.transferring && transfers==1);
    assert(device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}) == RD_RANGE);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!d->model.transferring && transfers==2 && d->ui.route==UI_HOME);
    assert(d->model.sleep_minutes==10 && d->model.refresh_pages==20);
    d->transfer=NULL;
    d->model.transfer_available=false;
}

static int opening_checks;
static bool stop_open(void *context)
{
    Device *d = context;
    assert(d->model.opening && !d->model.page && d->model.current_book==-1);
    if (++opening_checks<4) return false;
    d->dirty = true;
    device_draw(d);
    return true;
}

static void check_stale(const char *sd, const char *flash, int index)
{
    Device *d = load(sd,flash);
    char path[RD_PATH];
    strcpy(path,d->model.books[index].path);
    struct stat st;
    assert(!stat(path,&st));
    struct timespec stamp[2] = {{st.st_atime,0},{st.st_mtime,0}};
    device_destroy(d);
    int fd = open(path,O_RDWR);
    assert(fd>=0);
    unsigned char old;
    assert(pread(fd,&old,1,7)==1);
    unsigned char alt = old ^ 1;
    assert(pwrite(fd,&alt,1,7)==1 && !futimens(fd,stamp));
    d = load(sd,flash);
    assert(d->library->history_count==d->model.book_count && !d->model.books[index].timestamp);
    for (unsigned j=0; j<20; ++j) catalog_step(d->library,&d->sources,d->media_generation);
    assert(!d->model.books[index].timestamp && !d->model.books[index].permille);
    device_destroy(d);
    assert(pwrite(fd,&old,1,7)==1 && !futimens(fd,stamp));
    assert(!close(fd));
}

static void integration(const char *sd, const char *flash, const char *out)
{
    Device *d = load(sd,flash);
    assert(!d->model.active_font_index);
    assert(d->model.book_count == 3 && d->model.gallery_count == 1);
    assert(d->model.sd_ready && d->model.font_count == 3 && !d->model.page);
    snap(d,out,"home.pgm");
    check_transfer_lifecycle(d);
    assert(d->model.app_count == 1 && !strcmp(d->model.apps[0].name,"测试"));
    assert(!device_action(d,(SharedAction){.type=ACT_APP}) && d->script);
    snap(d,out,"script.pgm");
    device_event(d,(SharedEvent){.type=EV_BACK});
    assert(!d->script && d->ui.route == UI_HOME);
    device_notice(d,"");
    assert(device_draw(d)==DISPLAY_UPDATED);
    assert(!device_event(d,(SharedEvent){EV_TAP,100,1090}));
    assert(d->ui.route == UI_SHELF);
    snap(d,out,"shelf.pgm");
    int i = -1, epub = -1;
    for (int j = 0; j < d->model.book_count; ++j) {
        const SharedBook *b = d->model.books + j;
        if (!b->internal && strstr(b->path,".TXT")) i = j;
        if (strstr(b->path,".epub")) epub = j;
    }
    assert(i >= 0 && epub >= 0 && *d->model.books[i].cover);
    assert(!*d->model.books[epub].cover);
    assert(!catalog_step(d->library,&d->sources,d->media_generation+1));
    for (int j=0; j<10 && !*d->model.books[epub].cover; ++j)
        catalog_step(d->library,&d->sources,d->media_generation);
    assert(strstr(d->model.books[epub].cover,".pico-next/"));
    d->cancel_open = stop_open;
    assert(device_action(d,(SharedAction){ACT_OPEN_BOOK,i,0,{0}})==RD_CANCEL);
    assert(!d->model.opening && !d->book && !d->model.page && d->ui.route==UI_SHELF);
    d->cancel_open = NULL;
    device_notice(d,"");
    assert(!device_action(d,(SharedAction){ACT_OPEN_BOOK,i,0,{0}}));
    assert(d->model.page && d->ui.route == UI_READER);
    snap(d,out,"reader.pgm");
    assert(!d->model.style.bold);
    assert(!device_action(d,(SharedAction){ACT_STYLE,STYLE_BOLD,1,{0}}));
    assert(d->model.style.bold && device_draw(d)==DISPLAY_UPDATED);
    assert(!device_action(d,(SharedAction){ACT_STYLE,STYLE_BOLD,0,{0}}));
    assert(!d->model.style.bold && device_draw(d)==DISPLAY_UPDATED);
    assert(!device_event(d,(SharedEvent){.type=EV_NEXT}));
    assert(d->model.page->chapter_offset);
    assert(!device_event(d,(SharedEvent){EV_TAP,620,32}) && d->model.page->bookmarked);
    assert(!device_event(d,(SharedEvent){EV_TAP,340,450}) && d->ui.panel == UI_MENU);
    snap(d,out,"menu.pgm");
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!device_action(d,(SharedAction){ACT_STYLE,STYLE_FONT,44,{0}}));
    assert(!device_action(d,(SharedAction){ACT_SETTING,SET_SLEEP,2,{0}}));
    assert(!device_action(d,(SharedAction){ACT_STYLE,STYLE_PURE,1,{0}}));
    assert(d->model.page->lines[0].y == d->model.style.margin);
    assert(d->model.style.header && d->model.style.footer);
    assert(!device_action(d,(SharedAction){ACT_STYLE,STYLE_PURE,0,{0}}));
    int font = strstr(d->model.fonts[1].name,"valid.") ? 1 : 2;
    assert(!device_action(d,(SharedAction){ACT_FONT,font,0,{0}}));
    assert(device_action(d,(SharedAction){ACT_FONT,3-font,0,{0}}) == RD_FORMAT);
    assert(!strcmp(d->model.active_font,"valid.ttf"));
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_PROFILE,.text="山林"}));
    unsigned pos = d->model.page->chapter_offset;
    device_tick(d,120000,1735689720);
    assert(d->sleeping && d->model.week_mins[2] == 2);
    device_tick(d,190000,1735689790);
    assert(d->model.week_mins[2] == 2);
    device_event(d,(SharedEvent){.type=EV_NEXT});
    assert(!d->sleeping && d->model.page->chapter_offset == pos);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(d->ui.route == UI_SHELF && !d->book);
    device_destroy(d);
    check_stale(sd,flash,i);
    d = load(sd,flash);
    assert(!d->model.books[i].timestamp && d->library->history_count==d->model.book_count);
    assert(device_draw(d)==DISPLAY_UPDATED);
    device_tick(d,300,1735689600);
    assert(d->library->verifier && !d->model.books[i].timestamp);
    catalog_pause(d->library);
    assert(!d->library->verifier);
    for (int j=1; j<=12; ++j) device_tick(d,300+20*j,1735689600);
    assert(!strcmp(d->model.username,"山林"));
    assert(d->model.books[i].timestamp && !d->model.page);
    assert(d->model.sleep_minutes == 2 && !strcmp(d->model.active_font,"valid.ttf"));
    assert(!device_event(d,(SharedEvent){EV_TAP,100,420}));
    assert(d->model.page && d->model.page->chapter_offset == pos);
    assert(d->model.mark_count == 1 && d->model.style.font_px == 44);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!device_action(d,(SharedAction){ACT_FINISHED,i,1,{0}}));
    assert(d->model.books[i].finished);
    assert(!device_action(d,(SharedAction){ACT_CLEAR_PROGRESS,i,0,{0}}));
    assert(!device_action(d,(SharedAction){ACT_OPEN_BOOK,i,0,{0}}));
    assert(!d->model.page->chapter_offset && d->model.mark_count == 1);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!device_action(d,(SharedAction){ACT_OPEN_BOOK,epub,0,{0}}));
    assert(!strcmp(d->model.page->author,"林木"));
    snap(d,out,"epub.pgm");
    device_removed(d);
    assert(!d->library && !d->book && !d->model.page && !d->model.book_count);
    d->safe_font = true;
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.active_font_index == 0 && strstr(d->prefs.font,"valid.ttf"));
    device_detach(d);
    d->safe_font = false;
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.active_font_index > 0);
    char missing[RD_PATH];
    strcpy(missing,d->prefs.font);
    assert(!remove(missing));
    device_detach(d);
    device_attach(d,catalog_scan(&d->sources));
    assert(!d->model.active_font_index && strstr(d->prefs.font,"valid.ttf"));
    device_destroy(d);
}

static int find_file(Device *d, const char *name)
{
    for (int i=0; i<d->model.file_count; ++i)
        if (!strcmp(d->model.files[i].name,name)) return i;
    return -1;
}

static void enter_dir(Device *d, const char *name)
{
    int index = name ? find_file(d,name) : -1;
    assert(!name || index>=0);
    assert(!device_action(d,(SharedAction){.type=ACT_FILE,.index=index}));
}

static void rescan(Device *d)
{
    assert(d->scan_requested);
    device_detach(d);
    device_attach(d,catalog_scan(&d->sources));
    assert(d->ui.route==UI_FILES && d->ui.tab==3);
}

static void settle_job(Device *d)
{
    for (int i=0; d->model.file_busy && i<64; ++i) device_tick(d,d->now+20,1735689600);
    assert(!d->model.file_busy);
}

static void check_file_open(const char *sd, const char *flash)
{
    Device *d = load(sd,flash);
    ui_restore_files(&d->ui);
    enter_dir(d,"sd");
    enter_dir(d,"fonts");
    enter_dir(d,"valid.ttf");
    assert(d->ui.route==UI_FONTS && d->model.preview_font_index==d->ui.selected);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}) && d->ui.route==UI_FILES);
    enter_dir(d,NULL);
    enter_dir(d,"covers");
    enter_dir(d,"古籍");
    enter_dir(d,"山水.一.PNG");
    assert(d->ui.route==UI_PHOTO);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}) && d->ui.route==UI_FILES);
    device_destroy(d);
}

static void check_import_routes(const char *sd, const char *flash)
{
    Device *d=load(sd,flash);
    enter_dir(d,"flash");
    enter_dir(d,"books");
    int item=find_file(d,"山水.一.TXT");
    assert(item>=0 && d->model.import_target==IMPORT_SD);
    d->ui.route=UI_TRANSFER;
    d->ui.tab=0;
    d->ui.selection[item/8] |= 1u << (item%8);
    assert(!device_event(d,(SharedEvent){EV_TAP,462,1156}));
    assert(d->ui.panel==UI_IMPORT_TARGET && d->ui.sheet_page==IMPORT_SD);
    assert(!device_event(d,(SharedEvent){EV_TAP,342,955}));
    assert(d->ui.sheet_page==IMPORT_INTERNAL && !d->model.file_busy);
    assert(!device_event(d,(SharedEvent){EV_TAP,180,1080}));
    assert(!d->ui.panel && !d->model.file_busy && d->ui.route==UI_TRANSFER && !d->book);
    assert(!device_event(d,(SharedEvent){EV_TAP,462,1156}));
    assert(d->ui.sheet_page==IMPORT_SD);
    assert(!device_event(d,(SharedEvent){EV_TAP,463,1080}));
    assert(d->model.file_busy);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}) && !d->model.file_busy);
    assert(d->ui.route==UI_TRANSFER && !d->scan_requested);
    device_destroy(d);
    d=load(NULL,flash);
    assert(!d->model.sd_ready && d->model.internal_ready && d->model.import_target==IMPORT_INTERNAL);
    assert(device_action(d,(SharedAction){.type=ACT_BATCH_IMPORT,.value=IMPORT_SD})==RD_RANGE);
    device_destroy(d);
    d=device_create(present,&panel);
    device_attach(d,catalog_scan(&d->sources));
    assert(!d->model.import_target && !d->model.sd_ready && !d->model.internal_ready);
    assert(device_action(d,(SharedAction){.type=ACT_BATCH_IMPORT,.value=IMPORT_INTERNAL})==RD_RANGE);
    device_destroy(d);
}

static void check_files(const char *sd, const char *flash)
{
    Device *d = load(sd,flash);
    d->ui.route=UI_FILES;
    d->ui.tab=3;
    enter_dir(d,"sd");
    assert(find_file(d,"loop")<0 && find_file(d,".pico-next")<0);
    const char *invalid[] = {"..","/","../bad","a/b","foo.","abc:foo","x?y","x\\y"," .a",".pico-next","a*"};
    for (unsigned i=0; i<sizeof(invalid)/sizeof(invalid[0]); ++i) {
        SharedAction a = {.value=1,.type=ACT_MKDIR};
        strcpy(a.text,invalid[i]);
        assert(device_action(d,a)==RD_RANGE);
    }
    assert(!device_action(d,(SharedAction){.value=1,.type=ACT_MKDIR,.text="保存"}));
    assert(device_action(d,(SharedAction){.value=1,.type=ACT_MKDIR,.text="保存"})==RD_END);
    assert(device_action(d,(SharedAction){.type=ACT_TRASH,.index=find_file(d,"保存"),.value=1})==RD_RANGE);
    enter_dir(d,"books");
    enter_dir(d,"古籍");
    int src = find_file(d,"山水.一.TXT");
    assert(src>=0 && !device_action(d,(SharedAction){.type=ACT_COPY,.index=src}));
    assert(device_action(d,(SharedAction){.type=ACT_PASTE,.value=1})==RD_END);
    enter_dir(d,NULL);
    enter_dir(d,NULL);
    enter_dir(d,"保存");
    assert(!device_action(d,(SharedAction){.type=ACT_PASTE,.value=1}));
    assert(d->model.file_busy);
    device_tick(d,20,1735689600);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!d->model.file_busy && !d->scan_requested);
    enter_dir(d,NULL);
    enter_dir(d,"books");
    enter_dir(d,"古籍");
    assert(!device_action(d,(SharedAction){.type=ACT_COPY,.index=find_file(d,"山水.一.TXT")}));
    enter_dir(d,NULL);
    enter_dir(d,NULL);
    enter_dir(d,"保存");
    assert(!device_action(d,(SharedAction){.type=ACT_PASTE,.value=1}));
    settle_job(d);
    rescan(d);
    int copy = find_file(d,"山水.一.TXT");
    assert(copy>=0 && d->model.files[copy].size>32768);
    assert(!device_action(d,(SharedAction){.type=ACT_RENAME,.index=copy,.text="副本.txt",.value=1}));
    rescan(d);
    copy = find_file(d,"副本.txt");
    assert(copy>=0 && find_file(d,"山水.一.TXT")<0);
    assert(device_action(d,(SharedAction){.type=ACT_TRASH,.index=copy})==RD_RANGE);
    assert(!device_action(d,(SharedAction){.type=ACT_TRASH,.index=copy,.value=1}));
    rescan(d);
    assert(d->model.can_restore && !strcmp(d->model.trash_name,"副本.txt"));
    assert(find_file(d,"副本.txt")<0);
    assert(!device_action(d,(SharedAction){.type=ACT_RESTORE,.value=1}));
    rescan(d);
    copy = find_file(d,"副本.txt");
    assert(copy>=0 && !d->model.can_restore);
    assert(!device_action(d,(SharedAction){.type=ACT_MOVE,.index=copy}));
    enter_dir(d,NULL);
    assert(!device_action(d,(SharedAction){.type=ACT_PASTE,.value=1}));
    rescan(d);
    copy = find_file(d,"副本.txt");
    assert(copy>=0 && d->model.import_target==IMPORT_SD && d->model.internal_ready);
    assert(device_action(d,(SharedAction){.type=ACT_IMPORT,.index=copy})==RD_RANGE);
    assert(device_action(d,(SharedAction){.type=ACT_IMPORT,.index=copy,.value=3})==RD_RANGE);
    SharedAction submit={.type=ACT_IMPORT,.index=copy,.value=IMPORT_SD};
    d->model.sd_ready=false;
    assert(device_action(d,submit)==RD_RANGE);
    d->model.sd_ready=true;
    assert(!device_action(d,submit));
    assert(device_action(d,submit)==RD_RANGE);
    char dir[RD_PATH],target[RD_PATH];
    assert(path_join(dir,sd,"books") && path_join(target,dir,"副本.txt"));
    int race=open(target,O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(race>=0 && write(race,"racing",6)==6 && !close(race));
    settle_job(d);
    assert(!d->scan_requested && strstr(d->model.notice,"失败 1"));
    struct stat st;
    assert(!stat(target,&st) && st.st_size==6 && !remove(target));
    assert(!device_action(d,submit));
    device_tick(d,d->now+20,1735689600);
    assert(d->model.file_busy);
    const char *source=d->model.files[copy].path;
    char replacement[RD_PATH];
    assert(path_join(replacement,sd,"source-alternate.txt") && !rename(source,replacement));
    int changed=open(source,O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(changed>=0 && !ftruncate(changed,d->model.files[copy].size) && !close(changed));
    settle_job(d);
    assert(access(target,F_OK) && !d->scan_requested && strstr(d->model.notice,"失败 1"));
    assert(!unlink(source) && !rename(replacement,source));
    assert(!device_action(d,submit));
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!d->model.file_busy && d->ui.route==UI_FILES && access(target,F_OK));
    assert(!device_action(d,submit));
    settle_job(d);
    rescan(d);
    copy = find_file(d,"副本.txt");
    assert(!stat(target,&st) && st.st_size>32768 && strstr(d->model.notice,"TF 卡/books"));
    assert(device_action(d,(SharedAction){.type=ACT_IMPORT,.index=copy,.value=IMPORT_SD})==RD_END);
    assert(!device_action(d,(SharedAction){.type=ACT_MOVE,.index=copy}));
    enter_dir(d,NULL);
    enter_dir(d,"flash");
    assert(!device_action(d,(SharedAction){.type=ACT_PASTE,.value=1}));
    settle_job(d);
    rescan(d);
    assert(find_file(d,"副本.txt")>=0);
    enter_dir(d,NULL);
    enter_dir(d,"sd");
    assert(find_file(d,"副本.txt")<0 && d->model.can_restore);
    assert(!device_action(d,(SharedAction){.type=ACT_RESTORE,.value=1}));
    rescan(d);
    assert(find_file(d,"副本.txt")>=0);
    enter_dir(d,"books");
    int chapter = find_file(d,"山间.epub"), folder = find_file(d,"古籍");
    assert(chapter>=0 && folder>=0);
    assert(device_action(d,(SharedAction){.type=ACT_IMPORT,.value=IMPORT_SD,.index=chapter})==RD_END);
    d->ui.selection[chapter/8] |= 1u << (chapter%8);
    d->ui.selection[folder/8] |= 1u << (folder%8);
    assert(device_action(d,(SharedAction){.type=ACT_BATCH_IMPORT})==RD_RANGE);
    assert(!device_action(d,(SharedAction){.type=ACT_BATCH_IMPORT,.value=IMPORT_INTERNAL}));
    assert(!ui_marked(&d->ui,chapter) && !ui_marked(&d->ui,folder));
    settle_job(d);
    rescan(d);
    assert(strstr(d->model.notice,"完成 1") && strstr(d->model.notice,"失败 1"));
    assert(strstr(d->model.notice,"内置/books"));
    assert(path_join(dir,flash,"books") && path_join(target,dir,"山间.epub") && !stat(target,&st));
    int idx = catalog_find(d->library,d->model.files[find_file(d,"山间.epub")].path);
    assert(idx >= 0);
    d->ui.selection[idx/8] |= 1u << (idx%8);
    assert(!device_action(d,(SharedAction){.type=ACT_BATCH_CLEAR,.value=1}));
    settle_job(d);
    assert(!d->model.books[idx].timestamp && !d->model.books[idx].permille);
    assert(!device_action(d,(SharedAction){.type=ACT_RENAME,.index=idx,.value=2,.text="河流.epub"}));
    rescan(d);
    assert(find_file(d,"河流.epub")>=0);
    device_destroy(d);
}

static void check_full_history(const char *sd)
{
    char root[RD_PATH], path[RD_PATH];
    assert(path_join(root,sd,"isolated"));
    assert(!mkdir(root,0755));
    for (int i=0; i<40; ++i) {
        char name[32];
        snprintf(name,sizeof(name),"test-%02d.txt",i);
        assert(path_join(path,root,name));
        FILE *f=fopen(path,"wb");
        assert(f);
        for (int line=0; line<120; ++line) fprintf(f,"第%d行 测试内容 抬头见月。\n",line);
        assert(!fclose(f));
    }
    Device *d=load(root,NULL);
    assert(d->model.book_count==40);
    for (int i=0; i<40; ++i) {
        assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=i}));
        assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=1}));
        assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
        if (i%2==0) assert(!device_action(d,(SharedAction){.type=ACT_FINISHED,.index=i,.value=1}));
    }
    device_destroy(d);
    d=load(root,NULL);
    assert(d->model.history_pending && d->library->history_count==40);
    for (int i=0; i<40; ++i) assert(!d->model.books[i].timestamp && !d->model.books[i].finished);
    device_draw(d);
    device_tick(d,500,1735689600);
    assert(d->model.books[39].timestamp && !d->model.books[0].timestamp);
    for (int i=0; i<64; ++i) {
        device_draw(d);
        device_tick(d,520+i*20,1735689600);
    }
    assert(!d->model.history_pending);
    for (int i=0; i<40; ++i) {
        assert(d->model.books[i].timestamp && d->model.books[i].permille>0);
        assert(d->model.books[i].finished==(i%2==0));
    }
    device_destroy(d);
}

static void check_orientation(const char *sd, const char *out)
{
    char root[RD_PATH], path[RD_PATH];
    assert(path_join(root,sd,"directions") && !mkdir(root,0755));
    assert(path_join(path,root,"四向.txt"));
    FILE *f=fopen(path,"wb");
    assert(f);
    for (int i=0;i<400;++i) fprintf(f,"第%d行，月明风静。\n",i);
    assert(!fclose(f));
    Device *d = load(root,NULL);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    static const SharedEventType swipes[]={EV_SWIPE_LEFT,EV_SWIPE_UP,EV_SWIPE_RIGHT,EV_SWIPE_DOWN};
    for (int r=0; r<4; ++r) {
        unsigned anchor=d->model.page->chapter_offset;
        assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_READER_ROTATION,.value=r}));
        assert(d->model.page->rotation==r && d->model.page->chapter_offset<=anchor);
        assert(device_draw(d)==DISPLAY_UPDATED);
        char name[32];
        snprintf(name,sizeof(name),"rotation%d.pgm",r);
        assert(path_join(path,out,name) && raster_pgm(d->raster,path));
        int w=(r&1) ? UI_HEIGHT : UI_WIDTH, h=(r&1) ? UI_WIDTH : UI_HEIGHT;
        Point bookmark=logical_point((Point){w-30,30},4-r);
        assert(!device_event(d,(SharedEvent){EV_TAP,bookmark.x,bookmark.y}));
        assert(d->model.page->bookmarked);
        assert(!device_event(d,(SharedEvent){EV_TAP,bookmark.x,bookmark.y}));
        assert(!d->model.page->bookmarked);
        Point next=logical_point((Point){w-30,h/2},4-r);
        assert(!device_event(d,(SharedEvent){EV_TAP,next.x,next.y}));
        assert(d->model.page->chapter_offset>anchor && !d->ui.panel);
        anchor=d->model.page->chapter_offset;
        assert(!device_event(d,(SharedEvent){swipes[r],330,550}));
        assert(d->model.page->chapter_offset>anchor);
        assert(!device_event(d,(SharedEvent){EV_TAP,342,608}));
        assert(d->ui.panel==UI_MENU);
        assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    }
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_AUTO_SECONDS,.value=15}));
    assert(device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_AUTO_SECONDS,.value=1})==RD_RANGE);
    device_draw(d);
    const time_t wall=1735689600;
    device_tick(d,1000,wall+1);
    unsigned at=d->model.page->chapter_offset;
    assert(d->model.daily_seconds[2]==1 && d->model.week_mins[2]==0);
    device_tick(d,15999,wall+15);
    assert(d->model.page->chapter_offset==at);
    device_tick(d,16000,wall+16);
    assert(d->model.page->chapter_offset>at);
    at=d->model.page->chapter_offset;
    assert(!device_event(d,(SharedEvent){EV_TAP,342,608}));
    device_tick(d,50000,wall+50);
    assert(d->model.page->chapter_offset==at && !d->auto_deadline);
    assert(!device_event(d,(SharedEvent){.type=EV_BACK}));
    assert(!device_action(d,(SharedAction){.type=ACT_SLEEP}));
    device_tick(d,90000,wall+90);
    assert(d->sleeping && d->model.page->chapter_offset==at && !d->auto_deadline);
    assert(d->model.daily_seconds[2]==16 && d->model.week_mins[2]==0);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!device_action(d,(SharedAction){.type=ACT_SEEK,.value=1000}));
    device_draw(d);
    for (int i=0; i<8 && !d->auto_stopped; ++i) {
        device_tick(d,92000+i*16000,wall+92+i*16);
        device_draw(d);
    }
    assert(d->auto_stopped);
    unsigned frames=panel.frames;
    device_tick(d,d->now+18000,d->clock+18);
    device_draw(d);
    frames=panel.frames;
    for (int i=0; i<8; ++i) {
        device_tick(d,d->now+16000,d->clock+16);
        device_draw(d);
        assert(d->auto_stopped && !d->auto_deadline && panel.frames==frames);
    }
    device_destroy(d);
    d=load(root,NULL);
    assert(d->model.reader_rotation==3 && d->model.auto_seconds==15);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(d->model.page->rotation==3);
    device_destroy(d);
}

static void check_backup(const char *sd)
{
    char root[RD_PATH], path[RD_PATH];
    assert(path_join(root,sd,"backup") && !mkdir(root,0755));
    Device *d=load(root,NULL);
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_SLEEP,.value=20}));
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_PROFILE,.text="书房"}));
    d->prefs.reading[3]=655500;
    assert(device_action(d,(SharedAction){.type=ACT_BACKUP})==RD_RANGE);
    assert(!device_action(d,(SharedAction){.type=ACT_BACKUP,.value=1}));
    assert(path_join(path,d->sources.cache,"settings-backup"));
    struct { uint32_t version; Preferences values; } backup;
    uint32_t generation;
    assert(!rd_record_load(path,&backup,sizeof(backup),&generation) && generation==1);
    assert(backup.version==2 && !backup.values.reading[3] && !backup.values.streak);
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_SLEEP,.value=50}));
    d->prefs.reading[3]=1600000;
    assert(device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS})==RD_RANGE);
    assert(d->model.sleep_minutes==50);
    assert(!device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS,.value=1}));
    assert(d->model.sleep_minutes==20 && d->prefs.reading[3]==1600000);
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_SLEEP,.value=60}));
    char slot[RD_PATH+8];
    snprintf(slot,sizeof(slot),"%s.1",path);
    FILE *f=fopen(slot,"r+b");
    assert(f && !fseek(f,-1,SEEK_END));
    unsigned char old=(unsigned char)fgetc(f);
    assert(!fseek(f,-1,SEEK_END));
    fputc(old^1,f);
    assert(!fclose(f));
    assert(device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS,.value=1})==RD_FORMAT);
    assert(d->model.sleep_minutes==60);
    backup.version=3;
    assert(!rd_record_save(path,&backup,sizeof(backup),2));
    assert(device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS,.value=1})==RD_FORMAT);
    backup.version=2;
    backup.values.rotation=4;
    assert(!rd_record_save(path,&backup,sizeof(backup),3));
    assert(device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS,.value=1})==RD_FORMAT);
    assert(d->model.sleep_minutes==60);
    device_removed(d);
    assert(device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS,.value=1})==RD_RANGE);
    device_destroy(d);
    d=load(root,NULL);
    assert(d->model.sleep_minutes==60 && d->prefs.reading[3]==1600000);
    device_destroy(d);
}

static bool cancel_font(void *context)
{
    Device *d=context;
    assert(d->model.opening);
    return true;
}

static unsigned sample_hash(Raster *r, int flags)
{
    UiCanvas c = raster_canvas(r);
    c.fill(r,0,0,684,100,15);
    c.text(r,20,20,620,48,flags,"12131415");
    const uint8_t *pixels = raster_pixels(r);
    unsigned h=0;
    for (int i=0;i<34200;++i) h=h*65599u+pixels[i];
    return h;
}

static void check_split_font(const char *root)
{
    char path[RD_PATH];
    assert(path_join(path,root,"type-routing"));
    Device *d=load(path,NULL);
    assert(d->model.font_count==4 && !d->model.internal_ready);
    unsigned ui=sample_hash(d->raster,0), body=sample_hash(d->raster,UI_BODY);
    unsigned clock=sample_hash(d->raster,UI_CLOCK);
    ui_restore_files(&d->ui);
    enter_dir(d,"type-routing");
    enter_dir(d,"fonts");
    enter_dir(d,"digits.ttf");
    int digits=d->ui.selected, broken=-1, regular=-1;
    for (int i=1;i<d->model.font_count;++i) {
        const char *name=d->model.fonts[i].name;
        if (!strcmp(name,"broken.ttf")) broken=i;
        if (!strcmp(name,"body.ttf")) regular=i;
    }
    assert(broken>0 && regular>0 && digits>0);
    assert(!device_event(d,(SharedEvent){EV_TAP,468,1156}) && d->ui.panel==UI_APPLY_FONT);
    assert(!device_event(d,(SharedEvent){EV_TAP,347,982}));
    assert(d->model.system_font_index==digits && !d->model.active_font_index);
    assert(!strcmp(d->model.system_font,"digits.ttf") && sample_hash(d->raster,0)!=ui);
    assert(sample_hash(d->raster,UI_BODY)==body && sample_hash(d->raster,UI_CLOCK)==clock);
    assert(device_action(d,(SharedAction){ACT_FONT,broken,FONT_SYSTEM,{0}})==RD_FORMAT);
    assert(d->model.system_font_index==digits && d->model.preview_font_index==-1);
    assert(!device_action(d,(SharedAction){ACT_FONT,regular,FONT_READING,{0}}));
    assert(!device_action(d,(SharedAction){.type=ACT_BACKUP,.value=1}));
    assert(!device_action(d,(SharedAction){ACT_FONT,0,FONT_SYSTEM,{0}}));
    assert(sample_hash(d->raster,0)==ui && d->model.active_font_index==regular);
    assert(!device_action(d,(SharedAction){.type=ACT_RESTORE_PREFS,.value=1}));
    assert(d->model.system_font_index==digits);
    device_destroy(d);
    d=load(path,NULL);
    assert(d->model.system_font_index==digits && d->model.active_font_index==regular);
    char system[RD_PATH];
    strcpy(system,d->prefs.system_font);
    assert(!device_action(d,(SharedAction){ACT_FONT,digits,FONT_READING,{0}}));
    assert(sample_hash(d->raster,UI_BODY)!=body && sample_hash(d->raster,UI_CLOCK)==clock);
    assert(!device_action(d,(SharedAction){ACT_FONT,regular,FONT_READING,{0}}));
    device_destroy(d);
    FILE *f=fopen(system,"wb");
    assert(f && fwrite("bad",3,1,f)==1 && !fclose(f));
    d=load(path,NULL);
    assert(d->model.system_font_index==0 && d->model.active_font_index==regular && *d->model.notice);
    assert(sample_hash(d->raster,0)==ui && sample_hash(d->raster,UI_BODY)==body);
    UiCanvas c=raster_canvas(d->raster);
    c.fill(c.ctx,0,0,684,100,15);
    raster_set_clip(d->raster,(UiDirty){50,30,20,10});
    c.text(c.ctx,20,20,620,48,0,"12131415");
    raster_set_clip(d->raster,(UiDirty){0});
    for (int y=0;y<100;++y)
        for (int x=0;x<684;x+=2)
            if (x<50 || y<30 || x>=70 || y>=40) assert(raster_pixels(d->raster)[342*y+x/2]==255);
    device_destroy(d);
}

static void check_epub_font(const char *root)
{
    Device *d=load(root,NULL);
    SharedAction enable={.type=ACT_SETTING,.index=SET_EMBEDDED_FONT,.value=1};
    SharedAction manual={.type=ACT_FONT,.index=1};
    assert(d->model.book_count==2 && d->model.font_count==2);
    assert(!device_action(d,manual));
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(d->model.epub && !d->model.embedded_font);
    d->cancel_open=cancel_font;
    assert(device_action(d,enable)==RD_END && !rd_use_embedded_font(d->book));
    d->cancel_open=NULL;
    assert(!device_action(d,enable) && d->model.embedded_font && rd_use_embedded_font(d->book));
    assert(d->model.active_font_index==1);
    assert(!device_action(d,(SharedAction){ACT_FONT,1,FONT_SYSTEM,{0}}));
    assert(d->model.embedded_font && rd_use_embedded_font(d->book));
    device_draw(d);
    device_tick(d,40000,1735689640);
    assert(d->model.embedded_font && d->model.active_font_index==1);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    assert(!d->model.epub && !d->model.embedded_font);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=1}));
    assert(d->model.epub && !d->model.embedded_font);
    assert(device_action(d,enable)==RD_END);
    assert(!d->model.embedded_font && d->model.active_font_index==1 && *d->model.notice);
    assert(!device_event(d,(SharedEvent){.type=EV_HOME}));
    device_destroy(d);
    d=load(root,NULL);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    assert(d->model.embedded_font && d->model.active_font_index==1);
    assert(!device_action(d,manual));
    assert(!d->model.embedded_font && !rd_use_embedded_font(d->book));
    assert(!device_action(d,enable));
    device_removed(d);
    assert(!d->model.embedded_font && !d->model.epub && !d->book);
    device_destroy(d);
}

static void open_cover_picker(Device *d)
{
    device_notice(d,"");
    if (d->ui.route==UI_HOME) assert(!device_event(d,(SharedEvent){EV_TAP,162,1094}));
    assert(d->ui.route==UI_SHELF);
    assert(!device_event(d,(SharedEvent){EV_TAP,590,206}));
    assert(!device_event(d,(SharedEvent){EV_LONG_PRESS,135,417}));
    assert(d->ui.panel==UI_DETAILS && d->ui.selected==0);
    assert(!device_event(d,(SharedEvent){EV_TAP,483,605}));
    assert(d->ui.route==UI_COVERS && d->ui.cover_revision==d->media_generation);
    assert(device_draw(d)!=DISPLAY_ERROR);
}

static void choose_picture(Device *d, const char *name)
{
    int i=0;
    while (i<d->model.gallery_count && strcmp(d->model.gallery[i].name,name)) ++i;
    assert(i<d->model.gallery_count);
    assert(!device_event(d,(SharedEvent){EV_TAP,i%2 ? 488 : 180,i>=2 ? 828 : 424}));
    assert(d->ui.selected==i);
    assert(!device_event(d,(SharedEvent){EV_TAP,485,1164}));
    assert(d->ui.panel==UI_COVER_REPLACE);
}

static void check_cover_picker(const char *root)
{
    char folder[RD_PATH],sd[RD_PATH],flash[RD_PATH],picture[RD_PATH],backup[RD_PATH];
    assert(path_join(folder,root,".cover-tests") && path_join(sd,folder,"sd"));
    assert(path_join(flash,folder,"flash") && path_join(picture,sd,"picture.png"));
    assert(path_join(backup,sd,"picture.bak"));
    Device *d=load(sd,flash);
    assert(d->model.book_count==2 && d->model.gallery_count==3);
    const SharedBook *first=d->model.books;
    assert(first->internal && !first[1].internal && *first->cover && !*first[1].cover);
    const char *automatic=first->cover;
    SharedEvent yes={EV_TAP,461,1065};
    open_cover_picker(d);
    choose_picture(d,"picture.png");
    assert(!first->custom_cover && first->cover==automatic);
    assert(!device_event(d,(SharedEvent){EV_TAP,166,1065}));
    assert(!first->custom_cover && d->ui.route==UI_COVERS);
    choose_picture(d,"picture.png");
    assert(!device_event(d,yes));
    assert(first->custom_cover && !strcmp(first->cover,picture) && !first[1].custom_cover);
    assert(d->ui.route==UI_SHELF && *d->model.notice && !d->book);
    char slot[RD_PATH+64];
    snprintf(slot,sizeof(slot),"%s/cover-%016llx.0",d->sources.cache,
             (unsigned long long)rd_path_id(d->model.books[0].path));
    open_cover_picker(d);
    choose_picture(d,"sample.png");
    assert(!mkdir(slot,0755) && device_event(d,yes)==RD_IO);
    assert(first->custom_cover && !strcmp(first->cover,picture) && !rmdir(slot));
    device_notice(d,"");
    choose_picture(d,"broken.jpg");
    assert(device_event(d,yes)==RD_FORMAT && d->ui.route==UI_COVERS);
    assert(first->custom_cover && !strcmp(first->cover,picture));
    Ui stale=d->ui;
    device_detach(d);
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.books[0].custom_cover && !d->model.books[1].custom_cover);
    d->ui=stale;
    assert(device_action(d,(SharedAction){.type=ACT_COVER,.index=0,.value=-1})==RD_RANGE);
    assert(d->model.books[0].custom_cover);
    device_removed(d);
    assert(!d->model.books && !d->model.gallery);
    device_destroy(d);
    d=load(NULL,flash);
    assert(!d->model.books[0].custom_cover && strstr(d->model.books[0].cover,"sample.png"));
    device_destroy(d);
    d=load(sd,flash);
    assert(d->model.books[0].custom_cover);
    open_cover_picker(d);
    assert(!device_event(d,(SharedEvent){EV_TAP,533,110}));
    assert(d->ui.panel==UI_COVER_RESET && d->model.books[0].custom_cover);
    assert(!device_event(d,yes) && !d->model.books[0].custom_cover);
    assert(strstr(d->model.books[0].cover,"sample.png"));
    device_destroy(d);
    d=load(sd,flash);
    assert(!d->model.books[0].custom_cover);
    device_destroy(d);
    assert(!truncate(slot,3));
    d=load(sd,flash);
    assert(d->model.books[0].custom_cover);
    open_cover_picker(d);
    choose_picture(d,"picture.png");
    assert(!rename(picture,backup) && !symlink(backup,picture));
    assert(device_event(d,yes)==RD_FORMAT);
    device_destroy(d);
    d=load(sd,flash);
    assert(!d->model.books[0].custom_cover && !unlink(picture) && !rename(backup,picture));
    device_destroy(d);
    struct stat st;
    assert(!stat(picture,&st));
    int fd=open(picture,O_WRONLY);
    assert(fd>=0 && write(fd,"broken",6)==6 && !close(fd));
#ifdef __APPLE__
    struct timespec times[2]={st.st_atimespec,st.st_mtimespec};
#else
    struct timespec times[2]={st.st_atim,st.st_mtim};
#endif
    assert(!utimensat(AT_FDCWD,picture,times,0));
    d=load(sd,flash);
    assert(!d->model.books[0].custom_cover && strstr(d->model.books[0].cover,"sample.png"));
    device_destroy(d);
    d=device_create(present,&panel);
    d->model.history_pending=true;
    device_attach(d,catalog_scan(NULL));
    assert(!d->model.history_pending && !d->library && *d->model.notice);
    assert(device_draw(d)==DISPLAY_UPDATED);
    device_tick(d,4000,0);
    assert(!*d->model.notice && !d->model.history_pending);
    device_destroy(d);
}

static void check_pending(const char *root)
{
    char sd[RD_PATH], flash[RD_PATH], path[RD_PATH], other[RD_PATH];
    assert(path_join(sd,root,".pending-sd") && !mkdir(sd,0755));
    assert(path_join(flash,root,".pending-flash") && !mkdir(flash,0755));
    assert(path_join(path,sd,"shared.txt") && path_join(other,flash,"shared.txt"));
    FILE *f=fopen(other,"wb");
    assert(f && fputs("Other volume",f)>=0 && !fclose(f));
    f=fopen(path,"wb");
    assert(f);
    for (int line=0; line<8000; ++line) assert(fputs("A line in a large test file.\n",f)>=0);
    assert(!fclose(f));
    const SharedEvent tap={EV_TAP,100,420}, home={.type=EV_HOME};
    const Input down={INPUT_TOUCH,100,420}, up={0};
    Device *d=load(sd,flash);
    int i=catalog_find(d->library,path), j=catalog_find(d->library,other);
    assert(i>=0 && j>=0 && i!=j && !d->model.pending_book_plus_one);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=j}));
    assert(!device_event(d,home));
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=i}));
    assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=7}));
    assert(!device_action(d,(SharedAction){.type=ACT_TOGGLE_MARK}));
    unsigned anchor=d->model.page->chapter_offset;
    assert(anchor && !device_event(d,home));
    device_destroy(d);

    d=load(sd,flash);
    const SharedBook *b=d->model.books+i;
    assert(d->model.pending_book_plus_one==i+1 && ui_home_book(&d->model)==i);
    assert(!b->timestamp && !b->permille && !*b->last_chapter && !d->model.marks);
    assert(device_draw(d)==DISPLAY_UPDATED);
    device_input(d,down);
    device_tick(d,300,1735689600);
    assert(!d->library->verifier);
    device_input(d,up);
    assert(d->model.current_book==i && d->model.page->chapter_offset==anchor);
    assert(!d->model.pending_book_plus_one && d->model.mark_count==1);
    device_destroy(d);

    d=load(sd,flash);
    device_draw(d);
    opening_checks=0;
    d->cancel_open=stop_open;
    assert(device_event(d,tap)==RD_CANCEL);
    assert(!d->model.pending_book_plus_one && !d->book && !d->model.books[i].timestamp);
    device_destroy(d);

    d=load(sd,flash);
    device_draw(d);
    device_removed(d);
    assert(!d->model.pending_book_plus_one);
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.pending_book_plus_one==i+1);
    assert(!device_event(d,tap) && !d->book); // same index, different mount
    device_draw(d);
    for (int k=0; k<16 && d->model.pending_book_plus_one; ++k)
        device_tick(d,300+20*k,1735689600);
    assert(!d->model.pending_book_plus_one && d->model.books[i].timestamp);
    device_destroy(d);

    // Same-size and same-time replacement. A stale card may not open the next item.
    struct stat st;
    assert(!stat(path,&st));
#ifdef __APPLE__
    struct timespec dates[2]={st.st_atimespec,st.st_mtimespec};
#else
    struct timespec dates[2]={st.st_atim,st.st_mtim};
#endif
    int fd=open(path,O_RDWR);
    assert(fd>=0 && pwrite(fd,"B",1,0)==1 && !futimens(fd,dates));
    d=load(sd,flash);
    assert(d->model.pending_book_plus_one==i+1);
    device_draw(d);
    for (int k=0; k<16 && d->model.pending_book_plus_one; ++k)
        device_tick(d,300+20*k,1735689600);
    assert(!d->model.pending_book_plus_one && !d->model.books[i].timestamp && d->dirty);
    assert(!device_event(d,tap) && !d->book && d->ui.route==UI_HOME);
    device_input(d,down);
    device_draw(d);
    device_input(d,up);
    assert(!d->book && d->ui.route==UI_HOME);
    device_tick(d,1000,1735689600);
    assert(d->dirty && ui_home_book(&d->model)==j);
    assert(!device_event(d,tap) && !d->book);
    device_draw(d);
    assert(!device_event(d,tap) && d->model.current_book==j);
    device_destroy(d);

    // Make the original book newest again. Change a byte *already* verified.
    assert(pwrite(fd,"A",1,0)==1 && !futimens(fd,dates));
    d=load(sd,flash);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=i}));
    device_destroy(d);
    d=load(sd,flash);
    device_draw(d);
    device_tick(d,300,1735689600);
    assert(d->library->verifier && d->model.pending_book_plus_one==i+1);
    assert(pwrite(fd,"C",1,0)==1 && !futimens(fd,dates) && !close(fd));
    assert(!device_event(d,tap) && d->model.current_book==i && !d->library->verifier);
    assert(!d->model.page->chapter_offset && !d->model.mark_count);
    device_destroy(d);

    d=load(sd,flash);
    assert(d->model.pending_book_plus_one==i+1);
    assert(!device_action(d,(SharedAction){.type=ACT_FINISHED,.index=i,.value=1}));
    assert(!d->model.pending_book_plus_one);
    device_destroy(d);
    d=load(sd,flash);
    assert(!d->model.pending_book_plus_one);
    assert(!device_action(d,(SharedAction){.type=ACT_FINISHED,.index=i,.value=0}));
    device_destroy(d);
    d=load(sd,flash);
    assert(d->model.pending_book_plus_one==i+1);
    assert(!device_action(d,(SharedAction){.type=ACT_CLEAR_PROGRESS,.index=i}));
    assert(!d->model.pending_book_plus_one);
    device_destroy(d);
    d=load(sd,flash);
    assert(!d->model.pending_book_plus_one);
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK,.index=i}));
    device_destroy(d);

    d=load(sd,flash);
    assert(d->model.pending_book_plus_one==i+1 && !unlink(path));
    device_draw(d);
    assert(device_event(d,tap)==RD_IO && !d->model.pending_book_plus_one && !d->book);
    device_destroy(d);
    d=load(sd,flash);
    assert(!d->model.pending_book_plus_one); // missing recent must not fall through to its namesake
    assert(!device_action(d,(SharedAction){.type=ACT_OPEN_BOOK}));
    device_detach(d);
    Catalog *c=catalog_scan(&d->sources);
    for (int k=0;k<2;++k) {
        assert(path_join(path,d->sources.cache,k ? "recent.1" : "recent.0"));
        FILE *bad=fopen(path,"wb");
        assert(bad && fputs("bad",bad)>=0 && !fclose(bad));
    }
    device_attach(d,c);
    assert(!d->model.pending_book_plus_one);
    device_destroy(d);
}

int main(int argc, char **argv)
{
    assert(argc == 5);
    Device *failed = device_create(present,&panel);
    assert(failed);
    panel.fail = true;
    for (int i=0; i<3; ++i) {
        device_tick(failed,i*5000,0);
        assert(device_draw(failed)==DISPLAY_ERROR);
        assert(device_draw(failed)==DISPLAY_IDLE);
    }
    device_tick(failed,60000,0);
    assert(device_draw(failed)==DISPLAY_IDLE && failed->failures==3);
    panel.fail = false;
    device_destroy(failed);
    check_lock();
    check_enrollment();
    check_input();
    check_frames();
    check_calendar();
    check_midnight();
    check_date();
    check_file_open(argv[1],argv[2]);
    integration(argv[1],argv[2],argv[3]);
    check_import_routes(argv[1],argv[2]);
    check_files(argv[1],argv[2]);
    check_full_history(argv[1]);
    check_orientation(argv[1],argv[3]);
    check_backup(argv[1]);
    check_epub_font(argv[4]);
    check_split_font(argv[4]);
    check_cover_picker(argv[4]);
    check_pending(argv[4]);
    printf("device OK: 3,326,976 orientation points; 25,921 gesture vectors; "
           "73,384 calendar dates; 5,859 midnight intervals; PIN, JS, redraw recovery, TXT/EPUB, split fonts, import targets, gallery covers, pending books, empty scan, files and removal\n");
    return 0;
}
