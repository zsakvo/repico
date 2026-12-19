// Synthetic input only. Test the real factory decoder, power-off and product dispatch.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "device.h"
typedef int gpio_num_t, i2c_master_bus_handle_t, esp_err_t;
#include "factory/components/cst836u/include/cst836u.h"
struct cst836u_dev_t { void *dev; int mode; };
typedef struct { bool touch_ready; cst836u_handle_t touch; } read_pico_handle_t;
#include "board.h"
static Board board;
typedef uint32_t TickType_t;
#define pdMS_TO_TICKS(ms) (ms)
#define ESP_LOGI(...)
#define ESP_LOGE(...)
enum { ESP_OK, ESP_ERR_INVALID_ARG, ESP_ERR_INVALID_STATE, ESP_FAIL, ESP_ERR_INVALID_RESPONSE,
       CST836U_REG_TOUCH_DATA, REG_OPERATION };
static int64_t now, origin;
static int elapsed(void) { return now-origin; }
static int64_t esp_timer_get_time(void) { return now*1000; }
static TickType_t xTaskGetTickCount(void) { return now; }
static int phase, reads, waits, fault;
static void vTaskDelay(TickType_t n) { ++waits; now+=n; }
bool cst836u_int_asserted(cst836u_handle_t h) { return false; } // Every IRQ lost
typedef struct { int from, to, x, y; } Press;
static Press contacts[5];
static int read_regs(cst836u_handle_t h, int reg, uint8_t *data, size_t size)
{
    assert(phase==0 || phase==2);
    assert(size==CST836U_RAW_LEN && reg==CST836U_REG_TOUCH_DATA);
    ++reads;
    int t=elapsed();
    memset(data,255,size);
    data[2]=0;
    for (int i=0; i<5; ++i) {
        Press p=contacts[i];
        if (t>=p.from && t<p.to) {
            data[2]=1;
            data[3]=0x80 | (p.x>>8);
            data[4]=p.x;
            data[5]=p.y>>8;
            data[6]=p.y;
        }
    }
    if (t>=108 && t<132) {
        switch (fault) {
        case 1: return ESP_FAIL;
        case 2: data[2]=2; break;
        case 3: data[2]=1; data[3]=0x40; data[9]=0x80; data[11]=0x10; break;
        case 4: data[2]=4; break;
        case 5: data[2]=0; break; // stale first slot, no active contacts
        case 6: data[2]=1; data[3]=0x40; data[5]=0; break; // explicit UP
        case 7: now+=110; break; // delayed I2C return
        }
    }
    return ESP_OK;
}
#include "decoder.inc"
static void epd_poweroff(void);
#include "main/touch.c"

typedef struct Supply { bool en_on, rails; int poweroff_hold_ms; } *sy7636a_handle_t;
static int set_vcom_en(sy7636a_handle_t h,bool on)
{
    assert(!on && !phase);
    phase=1;
    return 0;
}
static int write_reg(sy7636a_handle_t h,int reg,int val)
{
    assert(phase==1 && !val && reg==REG_OPERATION);
    phase=2;
    return 0;
}
static int set_en(sy7636a_handle_t h,bool on)
{
    assert(!on && phase==2 && elapsed()>=h->poweroff_hold_ms);
    phase=3;
    return 0;
}
#define vTaskDelay pico_panel_delay
#include "poweroff.inc"
#undef vTaskDelay
static void epd_poweroff(void)
{
    struct Supply supply={true,true,500};
    origin=now;
    assert(!sy7636a_power_off(&supply) && !supply.en_on && !supply.rails && phase==3);
    phase=0;
}

static bool lost;
static void *worker;
typedef struct { Catalog *value; bool present, mounted; } Publication;
static Publication current;
static bool media_changed(const Publication *p) { assert(p); return lost; }
#include "factory/components/read_pico_pmu/include/read_pico_pmu_protocol.h"
#include "key.inc"
static pmu_event_t button;
bool board_key(Board *b, bool sleep, int64_t ms)
{
    bool action=key_event(b,sleep,1,&button);
    button=(pmu_event_t){0};
    return action;
}
bool board_idle(Board *b, int64_t ms) { return false; }
bool board_release_panel(void) { return true; }
#include "dispatch.inc"

static void setup(void)
{
    static struct cst836u_dev_t sensor={.dev=&board};
    board=(Board){.hw={true,&sensor},.watch=true};
    fault=waits=reads=0;
    memset(contacts,0,sizeof(contacts));
    origin=now=UINT32_MAX-195;
}
static void sample_tests(void)
{
    setup();
    pico_panel_delay(500);
    assert(!reads && waits==1);
    board.watch=false;
    board_finish_scan(&board,true);
    assert(!reads && waits==2);
    board.watch=true;
    board_finish_scan(&board,false);
    assert(!reads && waits==3);
    finishing=&board;
    pico_panel_delay(150);
    finishing=NULL;
    assert(!reads && waits==4);

    setup();
    board.held=3;
    contacts[0]=(Press){-20,150,610,530};
    board_park_scan(&board);
    assert(board.early && board.samples==1 && !board.held);
    assert(board.tail.first.kind==INPUT_TOUCH && !waits);
    now+=10;
    board_park_scan(&board); // Existing down contact cannot become a fresh tap
    assert(board.blocked && !board.tail.first.kind && !board.held);
    now+=180;
    board_park_scan(&board); // A long report gap cancels the release.
    assert(!board.blocked && !board.held && !board.tail.first.kind);
    board_park_scan(&board);
    assert(!board.early && !board.held && !board.tail.first.kind);
    for (int start=1; start<470; ++start) {
        for (int duration=25; duration<=113; duration+=7) {
            setup();
            contacts[0]=(Press){start,start+duration,66,650};
            board_finish_scan(&board,true);
            assert(reads>=40 && elapsed()==500 && board.samples==reads);
            if (start+duration<=492) {
                assert(board.held==1 && board.events[0].type==EV_TAP);
                assert(board.events[0].x==66 && board.events[0].y==650);
                assert(!board.tail.first.kind);
            } else {
                assert(!board.held && board.tail.first.kind==INPUT_TOUCH);
            }
        }
    }
    for (int x=0; x<=490; ++x) {
        setup();
        contacts[0]=(Press){12,144,x,1300};
        board_finish_scan(&board,true);
        assert(board.held==(x<480));
        if (x<480) assert(board.events[0].type==(x<160 ? EV_PREV : x<320 ? EV_HOME : EV_NEXT));
    }
    for (int f=1; f<=4; ++f) {
        setup();
        fault=f;
        contacts[0]=(Press){48,180,100,450};
        board_finish_scan(&board,true);
        assert(!board.held && !board.tail.first.kind);
        now+=25;
        contacts[0]=(Press){500,600,340,500};
        assert(board_sample(&board).kind==INPUT_TOUCH); // recovers after clean UP
    }
    setup();
    contacts[0]=(Press){48,180,100,450};
    fault=7;
    board_finish_scan(&board,true);
    assert(elapsed()>=500 && !board.held && !board.tail.first.kind);
    setup();
    contacts[0]=(Press){72,172,600,650};
    contacts[1]=(Press){172,280,200,650};
    board_finish_scan(&board,true);
    assert(board.held==1 && board.events[0].type==EV_SWIPE_LEFT);
    setup();
    contacts[0]=(Press){72,172,140,1310};
    contacts[1]=(Press){172,280,200,1310}; // crossed key regions
    board_finish_scan(&board,true);
    assert(!board.held);
    setup();
    contacts[0]=(Press){0,98,100,600}; // began before new frame was established
    contacts[1]=(Press){160,230,312,350};
    contacts[2]=(Press){400,700,120,520}; // cannot carry through another action
    board_finish_scan(&board,true);
    assert(board.held==1 && board.events[0].x==312 && !board.tail.first.kind);
    assert(board_sample(&board).kind==INPUT_CANCEL);
    setup();
    contacts[0]=(Press){20,640,160,1300};
    assert(board_sample(&board).kind==INPUT_UP);
    now+=20;
    assert(board_sample(&board).kind==INPUT_HOME);
    now+=600;
    assert(board_sample(&board).kind==INPUT_CANCEL); // do not infer a long press
    now+=60;
    assert(board_sample(&board).kind==INPUT_UP);
    setup();
    contacts[0]=(Press){20,120,210,850};
    fault=5;
    now+=110;
    assert(board_sample(&board).kind==INPUT_UP);
    fault=6;
    now+=20;
    board.next_probe=0;
    assert(board_sample(&board).kind==INPUT_UP);
}

static bool present(void *ctx,const uint8_t *pixels,UiDirty dirty,bool full)
{
    assert(!phase && !finishing);
    board.page_scan=board.display && board.display->fast_text && !full;
    board_finish_scan(ctx,true);
    memset(contacts,0,sizeof(contacts));
    return true;
}
static void draw(Device *d,Press p)
{
    origin=now+1000; // initial idle read before scan has no contact
    contacts[0]=p;
    d->now=now;
    d->dirty=d->force=true;
    interact(d,now,&current);
}
static void tail(Device *d,Press p)
{
    draw(d,p);
    assert(board.tail.first.kind && d->gesture.first.kind);
    contacts[0]=p;
    do {
        now+=20;
        if (elapsed()>=p.to) contacts[0]=(Press){0};
        d->now=now;
        interact(d,now,&current);
    } while(board.tail.first.kind);
    assert(!d->gesture.first.kind);
}
static void press(Device *d, Input key, int duration)
{
    device_input(d,key);
    d->now+=duration;
    device_input(d,(Input){.kind=INPUT_UP});
}

static void key_frame(Device *d, int delay, int id, int type)
{
    now+=delay;
    d->now=now;
    button=(pmu_event_t){.event_id=id,.type=type};
    interact(d,now,&current);
}

static void check_power(Device *d)
{
    Lock original=d->lock;
    for (int pin=0; pin<=1; ++pin) {
        setup();
        d->lock=(Lock){.required=pin};
        assert(!device_action(d,(SharedAction){.type=ACT_SLEEP}));
        key_frame(d,30,1,PMU_EVT_KEY_DOWN);
        assert(!d->sleeping && d->lock.locked==pin);
        key_frame(d,1700,2,PMU_EVT_KEY_UP);
        key_frame(d,60,3,PMU_EVT_KEY_SHORT);
        assert(!d->sleeping && d->lock.locked==pin && !board.key_woke);
        key_frame(d,80,4,PMU_EVT_KEY_DOWN);
        key_frame(d,60,5,PMU_EVT_KEY_SHORT);
        // An awake PIN prompt stays locked. A second real press otherwise sleeps.
        assert(d->lock.locked==pin && d->sleeping==!pin);
        if (pin) {
            device_tick(d,d->last_input+60001,d->clock);
            assert(d->sleeping && d->lock.locked);
        }
        Input corner={INPUT_TOUCH,15,20};
        press(d,corner,65);
        press(d,corner,70);
        assert(!d->sleeping && d->lock.locked==pin && !d->lock.n);
        assert(d->ui.route==UI_HOME && !board.key_woke);
        key_frame(d,120,6,PMU_EVT_KEY_SHORT);
        assert(d->sleeping==!pin && d->lock.locked==pin);
        if (!pin) key_frame(d,65,7,PMU_EVT_KEY_SHORT);
        assert(!d->sleeping && d->lock.locked==pin);
    }
    d->lock=original;
    setup();
}

static void check_side_keys(Device *d)
{
    Input left=strip_touch((Point){159,1300}), right=strip_touch((Point){320,1300});
    Input center=strip_touch((Point){160,1300});
    SharedEvent pair[]={{.type=EV_NEXT},{.type=EV_PREV}};
    assert(d->model.app_count==2);
    d->display->valid=true;
    for (int side=0;side<2;side++) {
        Input key=side ? right : left;
        assert(!device_event(d,(SharedEvent){EV_TAP,436,1091}));
        assert(!device_event(d,(SharedEvent){EV_TAP,490,878}));
        assert(!device_event(d,(SharedEvent){EV_TAP,182,715}));
        assert(!device_event(d,(SharedEvent){EV_TAP,152,544}));
        assert(d->ui.route==UI_DISPLAY && d->ui.panel==UI_REFRESH_CHOICE);
        unsigned period=d->model.refresh_pages;
        press(d,key,63);
        assert(d->ui.route==UI_DISPLAY && !d->ui.panel && d->model.refresh_pages==period);
        assert(device_captured(d,pair,2)==1 && d->ui.route==UI_SETTINGS);
        press(d,key,80);
        assert(d->ui.route==UI_APPS);
        press(d,key,80);
        assert(d->ui.route==UI_HOME);

        assert(!device_event(d,(SharedEvent){EV_TAP,436,1091}));
        assert(!device_event(d,(SharedEvent){EV_TAP,479,411}));
        assert(d->ui.route==UI_GALLERY);
        press(d,key,80);
        assert(d->ui.route==UI_APPS);
        assert(!device_event(d,(SharedEvent){EV_TAP,486,200}));
        for (int app=0;app<2;app++) {
            SharedAction open={.type=ACT_APP,.index=app};
            assert(!device_action(d,open) && d->script);
            bool owns=strstr(d->model.apps[app].path,"org.test.reader/")!=NULL;
            press(d,key,499);
            assert(!!d->script==owns && d->ui.route==UI_APPS && d->ui.tab==1);
            if (!owns) continue;
            // Neither an invalid report nor a crossed key can create a hold.
            for (int i=0;i<2;i++) {
                device_input(d,key);
                d->now+=550;
                device_input(d,i ? (Input){.kind=INPUT_CANCEL} : center);
                device_input(d,(Input){.kind=INPUT_UP});
                assert(d->script);
            }
            press(d,key,499); // second back callback exits the fixture
            assert(!d->script);
            assert(!device_action(d,open) && d->script);
            press(d,key,500);
            assert(!d->script && d->ui.route==UI_APPS);
            assert(!device_action(d,open) && d->script);
            device_input(d,key);
            d->now+=510;
            device_input(d,key);
            assert(!d->script && d->gesture.handled);
            device_input(d,(Input){.kind=INPUT_UP});
            assert(d->ui.route==UI_APPS && !d->gesture.first.kind);
        }
        press(d,center,83);
        assert(d->ui.route==UI_HOME);
    }
    d->display->valid=false;
}

static void check_prepaint(Device *d)
{
    board.display=d->display;
    d->model.notice="";
    d->display->valid=false;
    d->model.refresh_pages=20;
    for (int rotation=0;rotation<4;++rotation) {
        assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_READER_ROTATION,.value=rotation}));
        assert(!device_action(d,(SharedAction){.type=ACT_STYLE,.index=STYLE_PURE,.value=rotation&1}));
        d->force=true;
        assert(device_draw(d)==DISPLAY_UPDATED);
        d->last_input=d->now;
        assert(!device_prepaint(d));
        d->now+=500;
        uint32_t anchor=d->model.page->chapter_offset;
        int slices=0;
        while (device_prepaint(d)) {
            assert(++slices<=RD_LINES);
            assert(!memcmp(raster_pixels(d->raster),d->display->previous,FRAME_BYTES));
            if (rotation==1 && slices==3) break;
        }
        assert(slices && anchor==d->model.page->chapter_offset);
        assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=1}));
        assert(device_draw(d)==DISPLAY_UPDATED);
        assert(d->display->fast_text && d->heated_lines==slices);
        assert(d->model.page->chapter_offset>anchor);
        d->dirty=true;
        assert(device_draw(d)==DISPLAY_IDLE); // every pixel matches the normal paint
        assert(!d->heated_lines && d->display->count==1);
        assert(device_prepaint(d));
        assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=-1}));
        assert(device_draw(d)==DISPLAY_UPDATED && !d->heated_lines);
        assert(device_prepaint(d));
        d->ui.panel=UI_MENU;
        d->dirty=true;
        assert(device_draw(d)==DISPLAY_UPDATED && !d->warm && d->display->count==2);
        d->ui.panel=UI_CLOSED;
        d->dirty=true;
        assert(device_draw(d)==DISPLAY_UPDATED && !d->display->fast_text && d->display->count==2);
    }
    // Contact began during a continuous text scan. No other action is eligible.
    assert(!device_action(d,(SharedAction){.type=ACT_SETTING,.index=SET_READER_ROTATION}));
    assert(device_draw(d)==DISPLAY_UPDATED);
    uint32_t pos=d->model.page->chapter_offset;
    assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=1}));
    uint32_t next=d->model.page->chapter_offset;
    origin=now+1000;
    contacts[0]=(Press){-50,100,630,510};
    interact(d,now,&current);
    assert(board.early && next>pos && d->model.page->chapter_offset>next);
    pos=d->model.page->chapter_offset;
    origin=now+1000;
    contacts[0]=(Press){-50,100,340,510};
    interact(d,now,&current);
    assert(board.early && !d->ui.panel && d->model.page->chapter_offset==pos);
}

int main(int argc,char **argv)
{
    sample_tests();
    setup();
    Device *d=device_create(present,&board);
    assert(argc==2 && d && sources_init(&d->sources,argv[1],NULL));
    device_attach(d,catalog_scan(&d->sources));
    assert(d->model.book_count==1);
    check_side_keys(d);
    check_power(d);
    draw(d,(Press){100,200,100,1090});
    assert(d->ui.route==UI_SHELF);
    draw(d,(Press){100,200,135,417});
    assert(d->book && d->ui.route==UI_READER);
    contacts[1]=(Press){160,225,630,510};
    contacts[2]=(Press){260,355,40,510};
    draw(d,(Press){25,115,635,500});
    int pos=d->model.page->chapter_offset;
    assert(pos>0 && board.held==3);
    assert(!device_action(d,(SharedAction){.type=ACT_TURN,.value=-2}));
    assert(!d->model.page->chapter_offset);
    draw(d,(Press){100,200,350,1300});
    assert(d->model.page->chapter_offset>0);
    draw(d,(Press){100,200,90,1300});
    assert(!d->model.page->chapter_offset);
    tail(d,(Press){415,615,340,500});
    assert(d->ui.panel==UI_MENU);
    draw(d,(Press){100,200,350,1300});
    assert(!d->ui.panel && !d->model.page->chapter_offset);
    tail(d,(Press){415,615,630,35}); // bookmark writes not allowed
    assert(!d->model.page->bookmarked);
    tail(d,(Press){415,1020,340,500}); // long press would toggle bookmark
    assert(!d->model.page->bookmarked && !d->ui.panel);
    tail(d,(Press){415,1020,198,1310}); // middle key long press would force refresh
    assert(!d->force && d->ui.route==UI_READER);
    lost=true;
    tail(d,(Press){415,615,635,500});
    assert(!d->model.page->chapter_offset);
    lost=false;
    draw(d,(Press){100,200,630,35});
    assert(!d->model.page->bookmarked);
    SharedEvent e={EV_TAP,614,555};
    d->sleeping=true;
    assert(!device_captured(d,&e,1) && d->sleeping);
    d->sleeping=false;
    d->lock.locked=true;
    assert(!device_captured(d,&e,1) && d->lock.locked);
    d->lock.locked=false;
    d->model.transferring=true;
    assert(!device_captured(d,&e,1));
    d->model.transferring=false;
    d->ui.panel=UI_STYLE;
    assert(!device_captured(d,&e,1));
    d->ui.panel=0;
    d->display->valid=false;
    assert(!device_captured(d,&e,1));
    check_prepaint(d);
    device_destroy(d);
    puts("touch OK: scan boundaries, stale/missing reports, hold timing, rollover, dispatch, PMU matching, PIN and touch wake");
}
