// Standalone rendering fixtures. This data never enters device builds.
#include "raster.h"
#include "lock.h"
#include "ui_art.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static Ui ui;
static SharedModel m;
static Raster *r;
static UiCanvas canvas;
static const char *out_dir;

static void save(const char *name) {
    char path[1024];
    snprintf(path,sizeof path,"%s/%s.pgm",out_dir,name);
    assert(raster_pgm(r,path));
}

static int gray(const uint8_t *pixels, int at) {
    return pixels[at/2]>>(at&1 ? 0 : 4)&15;
}

// A half-turn should preserve every grayscale level and text advance.
static void verify_opposites(int rotation) {
    static uint8_t reference[2][FRAME_BYTES];
    const uint8_t *pixels=raster_pixels(r);
    if (rotation<2) memcpy(reference[rotation],pixels,FRAME_BYTES);
    else for (int i=0;i<FRAME_BYTES*2;i++)
        assert(gray(reference[rotation-2],i)==gray(pixels,FRAME_BYTES*2-i-1));
}

static void capture(const char *name) {
    ui_draw(&ui,&canvas,&m);
    save(name);
}

static SharedAction tap(int x, int y) {
    return ui_handle(&ui,&m,(SharedEvent){EV_TAP,x,y});
}

// Compare the real clipped rendering against an explicitly ellipsized reference.
// Use fixed-width Han glyphs so the expectation is independent of ASCII metrics.
static void verify_running_titles(void) {
    static uint8_t reference[FRAME_BYTES];
    const RdPage *saved=m.page;
    RdPage local=*saved;
    m.page=&local;
    for (int i=0;i<36;i++) {
        strcpy(local.book_title+3*i,"书");
        strcpy(local.title+3*i,"章");
    }
    local.bookmarked=true;
    local.progress=1000;
    ui_draw(&ui,&canvas,&m);
    memcpy(reference,raster_pixels(r),sizeof reference);
    int progress=canvas.measure(canvas.ctx,26,UI_MUTED,"100.0%")+3;
    int footer=UI_WIDTH-40-(progress<78 ? 78 : progress)-75-54;
    strcpy(local.book_title+3*((UI_WIDTH-120)/26-1),"…");
    strcpy(local.title+3*(footer/26-1),"…");
    ui_draw(&ui,&canvas,&m);
    assert(!memcmp(reference,raster_pixels(r),sizeof reference));
    m.page=saved;
    for (int config=0;config<3;config++) {
        ui.show_battery=config==1;
        m.style.footer=config!=2;
        ui_draw(&ui,&canvas,&m);
        size_t head_bytes=UI_WIDTH*80/2;
        memcpy(reference,raster_pixels(r),head_bytes);
        tap(330,586);
        assert(ui.panel==UI_MENU && ui_dirty(&ui).y>=80);
        ui_draw(&ui,&canvas,&m);
        assert(!memcmp(reference,raster_pixels(r),head_bytes));
        tap(173,250);
        assert(!ui.panel && ui_dirty(&ui).y>=80);
    }
    m.style.footer=true;
}

static void apps_and_assets(void) {
    SharedModel orig=m;
    SharedEntry apps[]={
        {.name="2048",.path="/sdcard/apps/pn-tiles/manifest.json"},
        {.name="五子棋",.path="/sdcard/apps/pn-go/manifest.json"},
        {.name="你好",.path="/sdcard/apps/pn-hello/manifest.json"},
        {.name="字体下载",.path="/sdcard/apps/pn-fonts/manifest.json"},
        {.name="封面获取",.path="/sdcard/apps/pn-covers/manifest.json"},
        {.name="微信读书",.path="/sdcard/apps/pn-weread/manifest.json"}
    };
    ui_handle(&ui,&m,(SharedEvent){EV_LONG_PRESS,134,353});
    assert(ui.arrange==0);
    capture("pico-arrange");
    tap(578,127);
    tap(492,198);
    capture("pico-no-sd");
    m.sd_ready=true;
    m.apps=apps;
    m.app_count=6;
    capture("pico-external");
    assert(tap(145,347).type==ACT_APP);
    tap(165,203);
    SharedEntry images[]={{.name="朝晖.png"},{.name="月下孤帆.png"},
                          {.name="山居.png"},{.name="夜色.png"}};
    char paths[4][1024];
    for (int i=0;i<4;i++) {
        int length=snprintf(paths[i],sizeof paths[i],"%s/scene-%d.png",out_dir,i);
        assert(length>0 && length<(int)sizeof paths[i]);
        landscape(paths[i],i);
        images[i].path=paths[i];
    }
    m.gallery=images;
    m.gallery_count=4;
    tap(479,373);
    assert(ui.route==UI_GALLERY);
    capture("gal-grid");
    tap(599,215);
    capture("gal-list");
    tap(520,215);
    tap(503,425);
    assert(ui.route==UI_PHOTO && ui.page==1);
    capture("gal-view");
    tap(526,1160);
    assert(ui.panel==UI_WALLPAPER);
    capture("gal-confirm");
    SharedAction a=tap(502,1141);
    assert(a.type==ACT_WALLPAPER && a.index==1);
    m.image=images[a.index].path;
    capture("gal-done");
    ui_sleep(&ui,&canvas,&m);
    save("sleep-picture");
    tap(72,113);
    tap(72,113);
    SharedEntry fonts[]={{.name="默认字体",.path="",.internal=true},
                         {.name="寒蝉端黑体",.path="spec/assets/ChillDuanSansVF.ttf"}};
    m.fonts=fonts;
    m.font_count=2;
    tap(473,640);
    assert(ui.route==UI_FONTS);
    capture("type-main");
    a=tap(211,817);
    assert(a.type==ACT_PREVIEW_FONT && a.index==1);
    assert(raster_font(r,fonts[a.index].path,true));
    m.preview_font_index=a.index;
    capture("type-kai"); // Design state name. The preview uses the licensed VF input.
    tap(508,557);
    capture("type-test");
    assert(tap(462,1161).type==ACT_NONE && ui.panel==UI_APPLY_FONT);
    capture("type-apply");
    a=tap(347,1078);
    assert(a.type==ACT_FONT && a.index==1 && a.value==FONT_READING);
    raster_apply_preview(r,a.value);
    m.active_font_index=a.index;
    m.active_font=fonts[a.index].name;
    tap(192,553);
    capture("type-applied");
    assert(tap(462,1161).type==ACT_NONE && ui.panel==UI_APPLY_FONT);
    a=tap(347,982);
    assert(a.type==ACT_FONT && a.index==1 && a.value==FONT_SYSTEM);
    raster_apply_preview(r,a.value);
    raster_system_ui(r,true);
    m.system_font_index=a.index;
    m.system_font=fonts[a.index].name;
    capture("type-system");
    raster_reset_fonts(r);
    m.system_font_index=0;
    m.system_font=fonts[0].name;
    assert(raster_font(r,fonts[1].path,true));
    raster_apply_preview(r,FONT_READING);
    tap(72,113);
    tap(175,637);
    assert(ui.route==UI_FILES);
    capture("sys-documents");
    tap(263,207);
    assert(ui.route==UI_GALLERY);
    capture("sys-gallery");
    tap(72,113);
    tap(423,207);
    assert(ui.route==UI_FONTS);
    capture("sys-fonts");
    tap(72,113);
    tap(72,113);
    tap(501,892);
    assert(ui.route==UI_SETTINGS);
    m.transfer_available=true;
    capture("set-main");
    tap(72,113);
    SharedBook covers[9];
    memcpy(covers,m.books,sizeof covers);
    for (int i=0;i<4;i++) covers[2*i].cover=paths[i];
    m.books=covers;
    tap(169,400);
    assert(ui.route==UI_SHELF && !ui.rows && ui.tab==0);
    capture("tiles");
    SharedEntry gallery[5];
    memcpy(gallery,images,sizeof images);
    char last[1024];
    int len=snprintf(last,sizeof last,"%s/scene-4.png",out_dir);
    assert(len>0 && len<(int)sizeof last);
    landscape(last,4);
    gallery[4]=(SharedEntry){.path=last,.name="晨光.png",.internal=true};
    m.gallery=gallery;
    m.gallery_count=5;
    m.internal_ready=true;
    ui_handle(&ui,&m,(SharedEvent){EV_LONG_PRESS,130,420});
    assert(ui.panel==UI_DETAILS);
    tap(483,602);
    assert(ui.route==UI_COVERS && ui.cover_book==0);
    tap(478,468);
    assert(ui.selected==1);
    capture("card-covers-2");
    tap(543,206);
    capture("cover-sources");
    tap(533,483);
    assert(ui.tab==2 && !ui.cover_sources);
    capture("cover-internal");
    tap(543,206);
    tap(455,288);
    tap(274,1163);
    assert(ui.page==1);
    capture("cover-next");
    tap(115,1156);
    tap(460,468);
    assert(tap(506,1161).type==ACT_NONE && ui.panel==UI_COVER_REPLACE);
    capture("cover-confirm");
    SharedAction cover=tap(474,1069);
    assert(cover.type==ACT_COVER && cover.index==0 && cover.value==1);
    covers[0].cover=gallery[cover.value].path;
    covers[0].custom_cover=true;
    ui_handle(&ui,&m,(SharedEvent){.type=EV_BACK});
    assert(ui.route==UI_SHELF && !ui.panel);
    capture("cover-saved");
    ui_handle(&ui,&m,(SharedEvent){EV_LONG_PRESS,126,405});
    tap(461,616);
    assert(tap(511,108).type==ACT_NONE && ui.panel==UI_COVER_RESET);
    capture("cover-default");
    tap(147,1063);
    m.gallery_count=0;
    capture("cover-empty");
    ui_handle(&ui,&m,(SharedEvent){.type=EV_BACK});
    ui_handle(&ui,&m,(SharedEvent){.type=EV_BACK});
    assert(raster_font(r,NULL,false) && raster_font(r,NULL,true));
    assert(ui.route==UI_APPS);
    m=orig;
}

static void shelf_filters(void) {
    SharedModel orig=m;
    SharedBook titles[15];
    memcpy(titles,m.books,9*sizeof *titles);
    static const char *const extra[]={"山海经","人间词话","镜花缘续","唐诗三百首","世说新语","东坡志林"};
    for (int i=0;i<6;i++) titles[9+i]=(SharedBook){
        .title=extra[i],.author=i==1 ? "王国维" : "",.path="reader.epub",.internal=i%2};
    m.books=titles;
    m.book_count=15;
    tap(344,205);
    capture("newbooks");
    titles[9].internal=true;
    titles[9].path="/flash/books/山海经.epub";
    tap(604,286);
    assert(ui.rows);
    capture("import-saved");
    tap(600,284);
    tap(544,196);
    assert(ui.tab==2 && ui.rows);
    capture("allbooks");
    ui_handle(&ui,&m,(SharedEvent){EV_LONG_PRESS,162,415});
    assert(ui.panel==UI_DETAILS);
    capture("details");
    tap(110,208);
    tap(151,193);
    ui_handle(&ui,&m,(SharedEvent){EV_NEXT,0,0});
    assert(ui.page==1);
    capture("browse");
    ui_handle(&ui,&m,(SharedEvent){EV_PREV,0,0});
    tap(120,280);
    capture("ordering");
    tap(152,1017);
    assert(ui.source==1);
    m.book_count=1;
    capture("shelf-solo");
    tap(120,280);
    tap(152,909);
    tap(532,284);
    assert(!ui.rows && !ui.tab && !ui.page && !ui.source);
    m=orig;
}

static void transfer_states(void) {
    assert(ui.route==UI_IMPORT && ui.tab==1);
    SharedModel orig=m;
    SharedAction a=tap(338,1162);
    assert(a.type==ACT_TRANSFER && a.index==1 && a.value==1);
    m.transferring=true;
    m.transfer_mode=1;
    m.transfer_ready=true;
    m.transfer_ssid="Pico-demo";
    m.transfer_password="demo-only";
    m.transfer_url="http://192.0.2.1/";
    capture("import-hotspot");
    assert(tap(338,1162).type==ACT_TRANSFER);
    m=orig;
    tap(464,320);
    a=tap(338,1162);
    assert(a.type==ACT_TRANSFER && a.index==2 && a.value==1);
    m.transferring=true;
    m.transfer_mode=2;
    m.transfer_ssid="Pico-local";
    capture("import-connecting");
    m.wifi=m.transfer_ready=true;
    m.received_count=2;
    m.transfer_url="http://192.0.2.42/";
    capture("import-wifi");
    assert(tap(338,1162).type==ACT_TRANSFER);
    m=orig;
    tap(550,203);
    capture("import-usb-unavailable");
    m.usb_available=true;
    capture("import-usb-ready");
    assert(tap(342,1058).type==ACT_NONE && ui.panel==UI_USB_CONFIRM);
    capture("import-usb-confirm");
    a=tap(525,1140);
    assert(a.type==ACT_TRANSFER && a.index==3 && a.value==1);
    m.usb_active=true;
    m.sd_ready=false;
    capture("import-usb");
    m.usb_fault=true;
    capture("import-usb-fault");
    assert(ui_usb_confirm(&m,(SharedEvent){EV_LONG_PRESS,342,1058}));
    m=orig;
    tap(172,203);
    m.sd_ready=m.internal_ready=false;
    m.import_target=IMPORT_NONE;
    m.directory="";
    m.file_count=0;
    capture("import-missing");
    m.sd_ready=true;
    m.import_target=IMPORT_SD;
    m.directory="/sdcard/笔记";
    capture("import-empty");
    m.directory="/sdcard";
    SharedEntry folders[]={{.name="下载",.directory=true},{.name="藏书",.directory=true},
                           {.name="笔记",.directory=true}};
    m.files=folders;
    m.file_count=3;
    capture("import-folder");
    m=orig;
}

static int shade_count(int x,int y,int w,int h,int shade) {
    int count=0;
    const uint8_t *pixels=raster_pixels(r);
    for (int j=y;j<y+h;j++) for (int i=x;i<x+w;i++)
        if (gray(pixels,j*UI_WIDTH+i)==shade) ++count;
    return count;
}

static void verify_active(int x) {
    assert(shade_count(x-45,132,90,116,0)>8000);
    assert(shade_count(x-24,142,48,48,15)>70);
    assert(shade_count(x-50,214,100,34,15)>70);
}

// A real portrait image and real glyphs. Exercise white text compositing,
// centered and right-aligned ink, and the fallback after a decoding failure.
static void chapter_art(void) {
    const RdPage *saved=m.page;
    RdPage p={.book_title="月下",.title="夜色",.image_x=43,.image_y=88,
              .image_w=598,.image_h=1064,.line_count=4,.lines={
        {"静夜思",142,511,52,400,RD_LINE_CENTER|RD_LINE_WHITE},
        {"",272,592,0,140,RD_LINE_RULE|RD_LINE_WHITE},
        {"举头望明月",142,638,36,400,RD_LINE_CENTER|RD_LINE_WHITE},
        {"李白",142,725,30,400,RD_LINE_RIGHT|RD_LINE_WHITE|RD_LINE_UNDERLINE}}};
    int n=snprintf(p.illustration,sizeof p.illustration,"%s/scene-1.png",out_dir);
    assert(n>0 && n<(int)sizeof p.illustration);
    m.page=&p;
    capture("read-background");
    int white=shade_count(264,510,156,54,15);
    assert(white>200 && white<3000 && !shade_count(264,510,156,54,0));
    assert(shade_count(272,592,140,2,15)==280);
    assert(shade_count(482,755,60,1,15)==60);
    static uint8_t reference[FRAME_BYTES];
    memcpy(reference,raster_pixels(r),sizeof reference);
    p.lines[0].flags|=RD_LINE_BOLD;
    ui_draw(&ui,&canvas,&m);
    assert(!memcmp(reference,raster_pixels(r),sizeof reference));
    ui_handle(&ui,&m,(SharedEvent){.type=EV_QUICK});
    ui_draw(&ui,&canvas,&m);
    assert(!memcmp(reference+410*342,raster_pixels(r)+410*342,FRAME_BYTES-410*342));
    ui_handle(&ui,&m,(SharedEvent){.type=EV_BACK});

    // Portrait art must cover both edges of a wide page only when the EPUB
    // requests a background. The same illustration by itself must stay whole.
    for (int background=0;background<2;background++) {
        p.image_background=background;
        for (int rotation=0;rotation<4;rotation++) {
            m.reader_rotation=p.rotation=rotation;
            raster_set_rotation(r,rotation);
            p.image_x=40;
            p.image_w=(rotation&1) ? 1136 : 604;
            p.image_h=(rotation&1) ? 532 : 1064;
            p.line_count=(rotation&1) ? 1 : 4;
            p.lines[0].x=(rotation&1) ? 408 : 142;
            p.lines[0].y=(rotation&1) ? 278 : 511;
            ui_draw(&ui,&canvas,&m);
            verify_opposites(rotation);
            if (rotation==1) {
                assert((shade_count(561,41,20,15,15)<100)==background);
                assert((shade_count(561,1150,20,15,15)<100)==background);
                if (background) save("read-background-landscape");
            }
        }
    }
    raster_set_rotation(r,0);
    m.reader_rotation=p.rotation=0;
    p.image_w=604;
    p.image_h=1064;
    p.lines[0].x=142;
    p.lines[0].y=511;
    // The same sky contains moonlight and shadow. The majority of visible
    // glyphs, not the first heading, decides which end of the scale to reserve.
    p.line_count=3;
    for (int pass=0;pass<2;pass++) {
        p.lines[2].flags=RD_LINE_CENTER|(pass ? 0 : RD_LINE_WHITE);
        ui_draw(&ui,&canvas,&m);
        int low=15,high=0;
        for (int y=100;y<500;y++) for (int x=40;x<644;x++) {
            int value=gray(raster_pixels(r),y*UI_WIDTH+x);
            if (value<low) low=value;
            if (value>high) high=value;
        }
        assert(high>low+4 && (pass ? low>=7 : high<=8));
    }
    p.lines[2].flags=RD_LINE_CENTER|RD_LINE_WHITE;
    p.line_count=4;
    p.illustration[0]=0;
    capture("read-background-missing");
    assert(shade_count(264,510,156,54,0)>200);
    for (int y=510;y<564;y++) for (int x=264;x<420;x++) {
        int at=y*UI_WIDTH+x;
        if (!gray(raster_pixels(r),at)) assert(gray(reference,at)==15);
    }
    assert(shade_count(272,592,140,2,0)==280);
    assert(shade_count(482,755,60,1,0)==60);
    memcpy(reference,raster_pixels(r),sizeof reference);
    p.lines[0].flags=RD_LINE_CENTER|RD_LINE_ITALIC;
    ui_draw(&ui,&canvas,&m);
    assert(memcmp(reference+511*342,raster_pixels(r)+511*342,52*342));
    p.lines[0].flags=RD_LINE_CENTER|RD_LINE_DIM;
    ui_draw(&ui,&canvas,&m);
    assert(!shade_count(264,510,156,54,0) && shade_count(264,510,156,54,5)>200);

    // A failed image in the left column must not borrow the right column's
    // white ink. Right-aligned text uses its ink position, not the box origin.
    p.image_background=false;
    p.image_w=p.image2_w=260;
    p.image_h=p.image2_h=462;
    p.image_y=p.image2_y=110;
    p.image_x=56;
    p.image2_x=368;
    strcpy(p.illustration,"missing.png");
    snprintf(p.illustration2,sizeof p.illustration2,"%s/scene-1.png",out_dir);
    p.lines[0]=(RdLine){"山",78,156,40,0,RD_LINE_WHITE};
    p.lines[1]=(RdLine){"水",78,156,40,520,RD_LINE_WHITE|RD_LINE_RIGHT};
    p.line_count=2;
    ui_draw(&ui,&canvas,&m);
    assert(shade_count(78,156,40,40,0)>50);
    assert(shade_count(558,156,40,40,15)>50);
    for (int rotation=0;rotation<4;rotation++) {
        m.reader_rotation=p.rotation=rotation;
        raster_set_rotation(r,rotation);
        p.image2_x=(rotation&1) ? 900 : 368;
        p.lines[1].width=p.image2_x+230-78;
        ui_draw(&ui,&canvas,&m);
        verify_opposites(rotation);
    }
    m.reader_rotation=0;
    raster_set_rotation(r,0);
    m.page=saved;
}

static void settings_frames(void) {
    SharedModel saved=m;
    m.net.available=m.ble.available=true;
    m.keys[0]=EV_PREV;
    m.keys[1]=EV_MENU;
    m.keys[2]=EV_NEXT;
    capture("ctrl-home");
    ui_handle(&ui,&m,(SharedEvent){.type=EV_QUICK});
    capture("ctrl-panel");
    m.ble.enabled=true;
    capture("ctrl-panel-ble");
    verify_active(263);
    m.net.enabled=m.net.connected=m.ble.paused=true;
    capture("ctrl-panel-wifi");
    verify_active(106);
    assert(!shade_count(213,142,100,104,0));
    m.ble.enabled=m.net.connected=m.ble.paused=false;
    capture("ctrl-panel-scan");
    verify_active(106);
    m.net.enabled=m.net.available=m.ble.available=false;
    capture("ctrl-panel-unavailable");
    assert(!shade_count(56,142,257,104,0));
    m.net.available=m.ble.available=true;
    tap(611,54);
    assert(ui.route==UI_SETTINGS);
    capture("ctrl-settings");
    tap(208,817);
    capture("ctrl-keys-page");
    tap(138,462);
    capture("ctrl-choose");
    tap(148,776);
    tap(442,1160);
    assert(ui.route==UI_KEYS_TEST);
    capture("ctrl-try");
    ui_handle(&ui,&m,(SharedEvent){.type=EV_BACK});
    tap(69,111);
    tap(226,1137);
    capture("ctrl-device");
    assert(tap(240,538).type==ACT_STORAGE);
    m.sd_ready=m.internal_ready=true;
    m.sd_total=32000000000ULL;
    m.sd_free=23400000000ULL;
    m.flash_total=6000000;
    m.flash_free=3500000;
    SharedEntry pictures[]={{.size=1832609091}};
    SharedEntry fonts[]={{.size=16320196}};
    m.gallery=pictures;
    m.gallery_count=1;
    m.fonts=fonts;
    m.font_count=1;
    capture("ctrl-storage");
    tap(72,115);
    tap(72,115);
    capture("dt-start");
    tap(282,574);
    m.net.auto_sync=true;
    capture("dt-main");
    SharedModel dated=m;
    m.year=0;
    capture("dt-unset");
    m=dated;
    m.day=12;
    m.weekday=0;
    m.lunar="丙午年 九月初三";
    m.hour=9;
    m.minute=30;
    m.net.auto_sync=false;
    m.notice="日期与时间已更新";
    capture("dt-saved");
    m=dated;
    tap(116,584);
    capture("dt-date");
    tap(73,114);
    tap(144,697);
    capture("dt-clock");
    tap(73,114);
    tap(481,1156);
    assert(ui.panel==UI_SYNC_OFFLINE);
    capture("dt-offline");
    assert(tap(466,1121).type==ACT_NET);
    capture("wifi-off");
    assert(tap(586,215).type==ACT_NET);
    NetView net={.available=true,.enabled=true,.count=7,.auto_sync=true};
    const char *names[]={"Pico Studio","Pico Home","林间书房","Library Guest","Maple_2G","拾光咖啡","Book Room"};
    for (int i=0;i<7;i++) {
        net.ap[i]=(NetAP){.rssi=-62,.secured=i!=3,.supported=true,.saved=i==1};
        strcpy(net.ap[i].ssid,names[i]);
    }
    m.net=net;
    capture("dt-wifi");
    capture("wifi-near");
    tap(460,1159);
    assert(ui.route==UI_WIFI_JOIN && ui.manual);
    capture("wifi-manual");
    tap(73,114);
    tap(139,726);
    assert(ui.panel==UI_NET_OPEN);
    capture("wifi-open");
    tap(130,1131);
    tap(73,114);
    tap(160,543);
    assert(!strcmp(ui.ssid,"Pico Studio"));
    strcpy(ui.pass,"demo-only");
    capture("wifi-pass");
    assert(tap(508,657).type==ACT_NET);
    strcpy(m.net.ssid,ui.ssid);
    m.net.connecting=true;
    capture("wifi-busy");
    m.net.connecting=false;
    strcpy(m.net.error,"密码有误，请修改后重试。");
    capture("wifi-error");
    m.net.error[0]=0;
    m.net.connected=true;
    strcpy(m.net.ip,"192.0.2.1");
    m.net.rssi=-45;
    m.net.ap[0].saved=true;
    m.net.ap[1].saved=false;
    assert(ui_wifi_connected(&ui,&m) && ui.route==UI_TIME);
    m.net.syncing=true;
    capture("dt-progress");
    m.net.syncing=false;
    m.net.last_sync=1791679260;
    capture("dt-synced");
    strcpy(m.net.error,"同步超时，已保留原时间");
    capture("dt-error");
    m.net.error[0]=0;
    tap(73,114);
    capture("wifi-start");
    tap(132,403);
    capture("wifi-online");
    tap(143,385);
    assert(ui.route==UI_WIFI_INFO);
    capture("wifi-detail");
    tap(198,1160);
    capture("wifi-forget");
    tap(133,1132);
    tap(73,114);
    tap(73,114);
    m.net=net;
    m.net.enabled=false;
    capture("bt-start");
    tap(131,487);
    capture("bt-off");
    m.ble.enabled=m.ble.paused=true;
    m.net.connected=m.net.enabled=true;
    capture("bt-wait");
    m.net.connected=m.net.enabled=m.ble.paused=false;
    capture("bt-missing");
    strcpy(m.ble.status,"连接失败");
    capture("bt-fail");
    m.ble.status[0]=0;
    m.ble.count=3;
    strcpy(m.ble.devices[0],"Pico Remote");
    strcpy(m.ble.devices[1],"Pocket Pad");
    strcpy(m.ble.devices[2],"Page Mini");
    capture("bt-scan");
    tap(134,380);
    capture("bt-pair");
    assert(tap(514,1130).type==ACT_BLE);
    m.ble.paired=m.ble.connected=true;
    strcpy(m.ble.peer,"Pico Remote");
    strcpy(m.ble.keys[0],"左方向键");
    strcpy(m.ble.keys[1],"右方向键");
    capture("bt-linked");
    BleView paired=m.ble;
    strcpy(m.ble.peer,"Pocket Pad");
    strcpy(m.ble.keys[0],"按键 B");
    strcpy(m.ble.keys[1],"按键 A");
    capture("bt-game");
    m.ble=paired;
    strcpy(m.ble.keys[0],"音量减");
    strcpy(m.ble.status,"已保存");
    capture("bt-done");
    m.ble=paired;
    assert(tap(216,554).type==ACT_BLE);
    m.ble.learning=1;
    capture("bt-learn");
    m.ble.conflict=true;
    strcpy(m.ble.key,"右方向键");
    capture("bt-conflict");
    m.ble.learning=0;
    m.ble.conflict=false;
    m.ble.testing=true;
    m.ble.last=2;
    capture("bt-test");
    m.ble.testing=false;
    tap(192,386);
    capture("bt-info");
    tap(169,1164);
    capture("bt-remove");
    ui_home(&ui);
    m=saved;
    m.onboarding=true;
    m.sd_ready=true;
    m.sd_free=34000000;
    ui.route=UI_WELCOME;
    capture("first-welcome");
    assert(tap(150,1162).type==ACT_WELCOME);
    SharedModel initial=m;
    ui_home(&ui);
    m=(SharedModel){.current_book=-1,.battery=-1};
    capture("first-home");
    m=initial;
    m.onboarding=false;
    m.current_book=-1;
    m.books=NULL;
    m.book_count=0;
    m.net.connected=m.net.enabled=true;
    m.minute=43;
    m.battery=-1;
    memset(m.week_mins,0,sizeof m.week_mins);
    m.streak_days=0;
    capture("first-online");
    m=initial;
    ui.route=UI_WELCOME;
    assert(tap(471,1162).type==ACT_STORAGE);
    capture("first-fonts");
    m.font_present=true;
    capture("first-local");
    m.font_present=false;
    m.sd_ready=false;
    capture("first-nocard");
    m.sd_ready=true;
    m.sd_free=8200000;
    capture("first-space");
    m.sd_free=48000000;
    m.net=net;
    m.net.ap[1].saved=false;
    assert(tap(456,1149).type==ACT_DOWNLOAD && ui.route==UI_WIFI);
    m.font_state=FONT_WIFI;
    capture("first-wifi");
    tap(155,381);
    capture("first-pass");
    m.net.connected=true;
    strcpy(m.net.ssid,ui.ssid);
    ui.attempted=true;
    assert(ui_wifi_connected(&ui,&m) && ui.route==UI_GET_FONT);
    m.font_state=FONT_DOWNLOADING;
    m.font_progress=42;
    capture("first-progress");
    m.font_state=FONT_FAILED;
    m.font_error="下载或校验失败，请检查网络与存储卡";
    capture("first-error");
    m.font_state=FONT_INSTALLED;
    m.font_progress=100;
    m.font_error="";
    m.font_present=true;
    assert(raster_font(r,"spec/assets/ChillDuanSansVF.ttf",true));
    capture("first-ready");
    SharedAction apply=tap(476,1164);
    assert(apply.type==ACT_DOWNLOAD && apply.value==3);
    ui_init(&ui);
    m=saved;
}

static void organization_frames(void) {
    SharedModel saved=m;
    SharedBook books[9];
    memcpy(books,m.books,sizeof books);
    m.books=books;
    for (int i=0;i<9;i++)
        books[i].path=i%3==0 ? "/sdcard/books/古典小说/甲.epub" :
            i%3==1 ? "/sdcard/books/随笔/乙.epub" : "/sdcard/丙.txt";
    ui.rows=true;
    tap(151,1089);
    tap(546,209);
    capture("org-main");
    tap(602,1161);
    capture("org-ops");
    tap(169,821);
    assert(ui.panel==UI_FOLDERS);
    capture("org-folders");
    tap(147,946);
    capture("org-books");
    tap(267,286);
    tap(138,768);
    tap(604,1157);
    tap(157,932);
    tap(138,419);
    tap(186,691);
    capture("org-bulk");
    tap(418,1160);
    assert(ui.panel==UI_HIDE);
    capture("org-remove");
    assert(tap(495,1134).type==ACT_SHELF);
    for (int i=0;i<9;i++) books[i].hidden=ui_marked(&ui,i);
    ui_clear_selection(&ui);
    tap(605,1164);
    tap(145,1012);
    capture("org-hidden");
    SharedAction restore=tap(136,821);
    assert(restore.type==ACT_SHELF && restore.index>=0 && restore.index<9);
    assert(books[restore.index].hidden && restore.value==1);
    books[restore.index].hidden=false;
    capture("org-back");
    ui_init(&ui);
    m=saved;
}

int main(int argc, char **argv) {
    if (argc!=2) return 2;
    out_dir=argv[1];
    r=raster_create();
    assert(r);
    canvas=raster_canvas(r);
    SharedBook books[9]={0};
    const char *titles[]={"红楼梦","浮生六记","西游记","聊斋志异","水浒传","儒林外史","陶庵梦忆","老残游记","镜花缘"};
    const char *authors[]={"曹雪芹","沈复","吴承恩","蒲松龄","施耐庵","吴敬梓","张岱","刘鹗","李汝珍"};
    char paths[9][96];
    for (int i=0;i<9;i++) {
        snprintf(paths[i],sizeof paths[i],"/sdcard/books/%s.%s",titles[i],i%2 ? "TXT" : "EPUB");
        books[i]=(SharedBook){.title=titles[i],.author=authors[i],
            .timestamp=20-i,.permille=234+i*32,.size=1431822-i*96338,.path=paths[i]};
    }
    RdChapter chapters[]={
        {.title="第一回 甄士隐梦幻识通灵 贾雨村风尘怀闺秀"},
        {.title="第三回 托内兄如海荐西宾 接外孙贾母惜孤女"},
        {.title="第五回 游幻境指迷十二钗 饮仙醪曲演红楼梦"},
        {.title="第二十七回 滴翠亭杨妃戏彩蝶 埋香冢飞燕泣残红"},
        {.title="第二十八回 蒋玉函情赠茜香罗 薛宝钗羞笼红麝串"},
        {.title="第四十回 史太君两宴大观园 金鸳鸯三宣牙牌令"}
    };
    RdPage p={.chapter_index=3,.page_number=2,.page_count=4,.progress=234,.book_title="红楼梦",
              .author="曹雪芹",.line_count=16};
    strcpy(p.title,chapters[3].title);
    const char *lines[]={
        "话说林黛玉正自悲泣，忽听院","门响处，只见宝钗出来了，宝玉袭",
        "人一群人送了出来。待要上前问着","宝玉，又恐当着众人问羞了宝玉不",
        "便，因而闪过一旁，让宝钗去了，","宝玉等进去关了门，方转过来，尚",
        "望着门洒了几点泪。","自觉无味，方转身回来，无精",
        "打采的卸了残妆。紫鹃雪雁素日知","道林黛玉的情性：无事闷坐，不是",
        "愁眉，便是长叹，且好端端的不知","为了什么，常常的便自泪道道",
        "不干的。","先时还有人解劝，怕他思父",
        "母，想望家乡，受了委屈，用话宽慰","解劝。谁知后来一年一月的竟常常"
    };
    int y=88;
    for (int i=0;i<16;i++) {
        RdLine *line=&p.lines[i];
        int start=!i || i==7 || i==13;
        if (i && start) y+=16;
        line->x=start ? 120 : 40;
        line->y=y;
        line->font_px=40;
        strcpy(line->text,lines[i]);
        y+=64;
    }
    ui_init(&ui);
    m=(SharedModel){.battery=-1,.current_book=-1};
    capture("pico-unset");
    m.streak_days=1;
    m.daily_seconds[0]=4;
    capture("pico-seconds");
    m.weekday=1;
    m.daily_seconds[1]=601;
    m.streak_days=2;
    capture("pico-minutes");
    m.daily_seconds[0]=m.daily_seconds[1]=m.streak_days=0;
    m.history_pending=true;
    capture("pico-history");
    m.opening=true;
    capture("read-opening");
    m=(SharedModel){.books=books,.book_count=9,.current_book=0,.page=&p,
        .style=rd_default_style(),.chapters=chapters,.chapter_count=6,
        .year=2026,.month=10,.day=11,.weekday=6,.hour=8,.minute=41,.battery=72,
        .week_mins={26,40,15,33,47,26,42},.streak_days=7,.lunar="丙午年 九月初二",
        .sleep_minutes=5,.refresh_pages=15};
    capture("pico-start");
    settings_frames();
    organization_frames();
    SharedModel verified=m;
    SharedBook pending=books[0];
    pending.timestamp=0;
    pending.path="/sdcard/books/山海经.epub";
    pending.cover="unverified.jpg";
    m.books=&pending;
    m.book_count=1;
    m.history_pending=true;
    m.pending_book_plus_one=1;
    capture("pico-pending");
    SharedAction open_pending=tap(100,420);
    assert(open_pending.type==ACT_OPEN_BOOK && open_pending.index==0);
    pending.path="/sdcard/books/中国古代文学史（修订版）上下册合订本.epub";
    capture("pico-pending-long");
    m=verified;
    tap(222,188);
    capture("pico-clock");
    tap(223,199);
    tap(485,1095);
    capture("pico-launch");
    apps_and_assets();
    tap(500,865);
    capture("sys-settings");
    tap(222,1040);
    capture("backup-empty");
    m.sd_ready=true;
    capture("backup-main");
    tap(319,1050);
    capture("backup-confirm");
    tap(135,1130);
    tap(72,115);
    m.sd_ready=false;
    tap(302,218);
    capture("set-detail");
    tap(355,554);
    capture("set-username");
    tap(77,113);
    tap(77,113);
    tap(148,582);
    tap(150,581);
    capture("set-date");
    tap(77,115);
    tap(77,115);
    tap(133,730);
    capture("set-display");
    tap(213,555);
    capture("set-refresh");
    tap(66,500);
    tap(77,115);
    tap(136,906);
    capture("set-lock");
    tap(210,896);
    capture("set-sleep");
    tap(120,150);
    m.pin_set=true;
    capture("set-protected");
    // Exercise device-rendered secure entry screens with empty synthetic state.
    const PinStep steps[]={PIN_NEW,PIN_CONFIRM,PIN_CHANGE,PIN_CLEAR};
    const char *pin_names[]={"pin-new","pin-confirm","pin-change","pin-remove"};
    for (int i=0;i<4;i++) {
        Lock lock={.locked=true,.step=steps[i]};
        lock_draw(&lock,&canvas,0);
        save(pin_names[i]);
    }
    ui_sleep(&ui,&canvas,&m);
    save("sleep-protected");
    save("ctrl-lock");
    // A protected standby image must not leak library or personal data.
    static uint8_t locked[FRAME_BYTES];
    memcpy(locked,raster_pixels(r),FRAME_BYTES);
    SharedModel private_state=m;
    m.books=NULL;
    m.book_count=0;
    m.current_book=-1;
    m.signature="PRIVATE";
    m.lock_style=2;
    ui_sleep(&ui,&canvas,&m);
    assert(memcmp(locked,raster_pixels(r),FRAME_BYTES)==0);
    m.year=0;
    ui_sleep(&ui,&canvas,&m);
    save("ctrl-unset");
    m=private_state;
    m.pin_set=false;
    for (int i=0;i<3;i++) {
        m.lock_style=i;
        ui_sleep(&ui,&canvas,&m);
        save(i==0 ? "sleep-default" : i==1 ? "sleep-ticket" : "sleep-collage");
    }
    m.lock_style=0;
    ui_home(&ui);
    tap(165,1095);
    capture("shelf-grid");
    shelf_filters();
    SharedEntry files[]={
        {.name="下载",.directory=true},
        {.name="山海经.修订版.epub",.size=442414},
        {.name="中国古代文学史.上册.txt",.size=168351},
        {.name="人间词话.txt",.size=25035},
        {.name="三国演义.epub",.size=1234513}
    };
    m.sd_ready=m.internal_ready=true;
    m.import_target=IMPORT_SD;
    m.files=files;
    m.file_count=5;
    m.directory="/sdcard";
    tap(304,1151);
    capture("import-pick");
    tap(611,563);
    tap(611,702);
    capture("import-chosen");
    assert(tap(475,1154).type==ACT_NONE && ui.panel==UI_IMPORT_TARGET);
    capture("import-destination");
    tap(362,967);
    assert(ui.sheet_page==IMPORT_INTERNAL);
    capture("import-internal");
    m.internal_ready=false;
    capture("import-removed");
    assert(tap(451,1081).type==ACT_NONE && ui.panel==UI_IMPORT_TARGET);
    m.internal_ready=true;
    tap(153,1081);
    assert(ui_marked(&ui,1) && ui_marked(&ui,2));
    m.transfer_available=true;
    tap(333,203);
    capture("transfer-inactive");
    transfer_states();
    tap(72,113);
    tap(605,280);
    capture("shelf-rows");
    tap(602,1160);
    capture("bookOps");
    tap(184,933);
    tap(119,429);
    tap(445,716);
    capture("selection");
    tap(605,113);
    ui_home(&ui);
    tap(482,1084);
    tap(181,630);
    capture("doc-root");
    tap(607,404);
    capture("doc-act");
    tap(170,149);
    tap(573,200);
    capture("doc-folder");
    tap(612,119);
    capture("doc-tools");
    tap(120,820);
    capture("doc-new");
    tap(77,112);
    tap(608,521);
    tap(142,825);
    m.clipboard=files[1].name;
    capture("doc-copy");
    m.clipboard="";
    ui_home(&ui);
    tap(165,1095);
    tap(604,116);
    capture("lookup");
    ui_open_reader(&ui,&m);
    capture("read-text");
    assert(!m.style.bold);
    chapter_art();
    verify_running_titles();
    ui.show_battery=true;
    capture("read-run");
    assert(tap(638,53).type==ACT_TOGGLE_MARK);
    p.bookmarked=true;
    RdMark notes[]={
        {.chapter_index=3,.progress=234,.title="话说林黛玉正自悲泣，忽听院门响处，只见宝钗出来了。"},
        {.chapter_index=2,.progress=95,.title="一个是阆苑仙葩，一个是美玉无瑕。若说没奇缘，今生偏又遇着他。"},
        {.chapter_index=1,.progress=46,.title="这林黛玉常听得母亲说过，他外祖母家与别家不同。"}};
    m.marks=notes;
    m.mark_count=3;
    capture("read-tag");
    tap(342,550);
    p.page_count=0;
    capture("read-wait");
    p.page_count=4;
    tap(605,878);
    assert(ui.panel==UI_INFO);
    capture("read-info");
    tap(64,372);
    tap(124,1120);
    tap(254,401);
    assert(ui.panel==UI_TOC && ui.subtab==1);
    capture("read-marks");
    ui_handle(&ui,&m,(SharedEvent){EV_LONG_PRESS,131,553});
    assert(ui.panel==UI_DELETE_MARK);
    capture("read-unmark");
    tap(120,1130);
    tap(315,113);
    assert(!ui.panel);
    assert(tap(638,53).type==ACT_TOGGLE_MARK);
    p.bookmarked=false;
    ui.show_battery=false;
    tap(342,550);
    capture("read-menu");
    tap(124,1120);
    capture("read-toc");
    tap(263,1120);
    capture("read-style");
    m.epub=true;
    capture("read-epub");
    m.embedded_font=true;
    capture("read-embedded");
    SharedEntry fallback[]={{.name="默认字体",.internal=true}};
    m.font_count=1;
    m.fonts=fallback;
    tap(299,561);
    capture("read-embedded-picker");
    tap(72,115);
    m.epub=m.embedded_font=false;
    m.font_count=0;
    m.fonts=NULL;
    tap(417,1120);
    capture("read-prefs");
    tap(417,451);
    capture("read-direction");
    tap(267,1120);
    tap(267,466);
    capture("read-face");
    tap(590,460);
    strcpy(chapters[3].title,"第二十七回 滴翠亭杨妃戏彩蝶 埋香冢飞燕泣残红  附录：大观园中四时景物与诗社人物考");
    strcpy(p.title,chapters[3].title);
    p.progress=1000;
    p.page_number=p.page_count;
    capture("read-long-title");
    tap(342,585);
    tap(125,1130);
    capture("read-long-toc");
    // Exercise the real layout engine and UI style actions on a generated TXT.
    char source[512];
    int len=snprintf(source,sizeof source,"%s/preview.txt",out_dir);
    assert(len>0 && len<(int)sizeof source);
    FILE *book=fopen(source,"wb");
    assert(book);
    fprintf(book,"第二十七回 滴翠亭杨妃戏彩蝶 埋香冢飞燕泣残红\n");
    for (int i=0;i<16;i++) {
        if (i==7 || i==13) fputc('\n',book);
        fputs(lines[i],book);
    }
    fclose(book);
    rd_book_t *rd=NULL;
    assert(rd_open(&rd,source,out_dir)==RD_OK);
    m.page=rd_page(rd);
    m.style=rd_default_style();
    assert(rd_set_style(rd,&m.style)==RD_OK);
    assert(rd_seek(rd,0)==RD_OK);
    ui_home(&ui);
    ui_open_reader(&ui,&m);
    capture("read-before-layout");
    tap(342,557);
    tap(265,1125);
    for (int step=0;step<4;step++) {
        SharedAction size=ui_handle(&ui,&m,(SharedEvent){EV_TAP,597,731});
        assert(size.type==ACT_STYLE && size.index==STYLE_FONT);
        m.style.font_px=size.value;
        assert(rd_set_style(rd,&m.style)==RD_OK);
        m.page=rd_page(rd);
    }
    assert(m.style.font_px==48);
    tap(593,473);
    capture("read-after-layout");
    for (int pass=0;pass<2;pass++) {
        tap(342,557);
        SharedAction mode=ui_handle(&ui,&m,(SharedEvent){EV_TAP,558,1124});
        assert(mode.type==ACT_STYLE && mode.index==STYLE_PURE && mode.value==!m.pure);
        assert(rd_set_pure(rd,mode.value)==RD_OK);
        m.pure=mode.value;
        m.page=rd_page(rd);
        assert(m.page->lines[0].y==(pass ? 88 : m.style.margin));
        assert(rd_style(rd)->header && rd_style(rd)->footer);
        capture(pass ? "read-restored" : "read-bare");
    }
    const char *rotated[]={"read-upright","read-right","read-inverted","read-left"};
    int normal_length=(int)strlen(m.page->lines[0].text);
    for (int i=0;i<4;i++) {
        assert(rd_set_rotation(rd,i)==RD_OK);
        m.reader_rotation=i;
        m.page=rd_page(rd);
        assert(m.page->rotation==i);
        assert((int)strlen(m.page->lines[0].text)>=normal_length+(i&1));
        raster_set_rotation(r,i);
        capture(rotated[i]);
        verify_opposites(i);
        if (i==1) {
            tap(608,342);
            assert(ui.panel==UI_MENU);
            raster_set_rotation(r,0);
            capture("read-wide-menu");
            tap(160,142);
        }
    }
    raster_set_rotation(r,0);
    assert(rd_set_rotation(rd,0)==RD_OK);
    m.reader_rotation=0;
    for (int mask=0;mask<4;mask++) {
        m.style.header=!!(mask&1);
        m.style.footer=!!(mask&2);
        assert(rd_set_style(rd,&m.style)==RD_OK);
        assert(rd_seek(rd,927)==RD_OK);
        uint32_t offset=rd_page(rd)->chapter_offset;
        assert(offset>0);
        for (int i=0;i<4;i++) assert(rd_set_rotation(rd,i)==RD_OK);
        assert(rd_set_rotation(rd,0)==RD_OK);
        assert(rd_page(rd)->chapter_offset==offset);
        assert(rd_set_pure(rd,true)==RD_OK);
        assert(rd_set_pure(rd,false)==RD_OK);
        assert(rd_page(rd)->chapter_offset==offset);
        assert(rd_style(rd)->header==m.style.header && rd_style(rd)->footer==m.style.footer);
    }
    rd_close(rd);
    raster_destroy(r);
    return 0;
}
