// cc -std=c11 -Wall -Wextra -Werror -Iui -Ireader -Ispec -Ifactory/components/read_pico_search/include factory/components/read_pico_search/read_pico_search.c ui/*.c tests/ui_test.c -o build/ui_test
#include "ui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static Ui u;
static RdPage page={.book_title="红楼梦",.chapter_index=8,.chapter_count=16,.page_number=4,
                    .page_count=15,.progress=523,.line_count=1,.lines={{"一行",40,88,40,0,0}}};
static SharedBook books[UI_MAX_BOOKS];
static SharedEntry entries[20];
static RdChapter chapters[16];
static RdMark marks[9];
static SharedModel m;
static uint32_t seed=13598;

static uint32_t rng(void) {
    seed=seed*1664525u+1013904223u;
    return seed;
}

static void setup(void) {
    ui_init(&u);
    for (int i=0;i<UI_MAX_BOOKS;i++)
        books[i]=(SharedBook){.title=i==1 ? "红楼梦" : "西游记",.author=i==1 ? "曹雪芹" : "吴承恩",
            .path="a.b.c.txt",.timestamp=i<12 ? 20-i : 0,.internal=i%2==0};
    for (int i=0;i<20;i++)
        entries[i]=(SharedEntry){.name="样本.txt",.path="1234",.directory=i==0};
    m=(SharedModel){.books=books,.book_count=16,.current_book=1,.page=&page,
        .chapters=chapters,.chapter_count=16,.marks=marks,.mark_count=9,
        .files=entries,.file_count=20,.gallery=entries,.gallery_count=20,.fonts=entries,
        .font_count=20,.apps=entries,.app_count=20,.year=2026,.battery=56,
        .style={.font_px=40,.line_gap=24,.paragraph_gap=16,.margin=40,.header=true,.footer=true}};
}

static SharedAction event(SharedEventType type, int x, int y) {
    SharedAction a=ui_handle(&u,&m,(SharedEvent){type,x,y});
    assert(u.depth>=0 && u.depth<UI_DEPTH);
    assert(u.route>=UI_HOME && u.route<UI_ROUTE_COUNT);
    assert(u.page>=0 && u.sheet_page>=0);
    UiDirty d=ui_dirty(&u);
    assert(d.y>=0 && d.y+d.h<=UI_HEIGHT && d.w<=UI_WIDTH);
    return a;
}
static SharedAction tap(int x, int y) { return event(EV_TAP,x,y); }
static SharedAction key(SharedEventType type) { return event(type,0,0); }

static void check_shelf(void) {
    setup();
    assert(tap(125,450).type==ACT_OPEN_BOOK && u.route==UI_HOME);
    tap(122,1090);
    assert(u.route==UI_SHELF && u.tab==0);
    assert(tap(335,448).index==1);
    key(EV_NEXT);
    assert(u.page==1 && tap(125,450).index==9);
    tap(598,283);
    assert(u.rows && u.page==1);
    assert(tap(115,410).index==5);
    key(EV_NEXT);
    assert(u.page==2);
    ui_open_reader(&u,&m);
    assert(key(EV_BACK).type==ACT_CLOSE_BOOK && u.route==UI_SHELF && u.page==2);
    tap(330,195);
    assert(u.tab==1 && u.page==0 && tap(100,417).index==12);
    tap(125,285);
    assert(u.panel==UI_ORDER);
    tap(170,994);
    assert(u.source==1 && !u.panel);
    tap(142,190);
    assert(tap(110,400).index==1);
    event(EV_LONG_PRESS,110,400);
    assert(u.panel==UI_DETAILS);
    tap(200,1024);
    assert(u.panel==UI_CLEAR && tap(460,1123).type==ACT_CLEAR_PROGRESS);
    tap(600,110);
    assert(u.route==UI_SEARCH);
    tap(400,1002); // H
    tap(600,1002); // L
    tap(502,1110); // M
    assert(!strcmp(u.query,"hlm"));
    SharedAction hit=tap(125,249);
    assert(hit.type==ACT_OPEN_BOOK && hit.index==1);
    key(EV_BACK);
    assert(u.route==UI_SHELF);
    key(EV_HOME);
    assert(u.route==UI_HOME && !u.depth);
    m.book_count=0;
    tap(112,1096);
    assert(u.tab==2 && tap(100,360).type==ACT_NONE);
}

static void check_reader(void) {
    setup();
    ui_open_reader(&u,&m);
    assert(u.route==UI_READER);
    assert(key(EV_NEXT).value==1 && key(EV_PREV).value==-1);
    assert(tap(95,750).value==-1 && tap(583,400).value==1);
    assert(tap(645,32).type==ACT_TOGGLE_MARK);
    tap(342,640);
    assert(u.panel==UI_MENU && ui_dirty(&u).y==788);
    assert(tap(40,220).type==ACT_NONE && !u.panel);
    tap(342,640);
    tap(106,1120);
    assert(u.panel==UI_TOC && u.sheet_page==1);
    key(EV_NEXT);
    assert(u.sheet_page==2);
    tap(551,414);
    assert(u.sheet_page==1);
    SharedAction jump=tap(250,681);
    assert(jump.type==ACT_CHAPTER && jump.index==8);
    tap(342,640);
    tap(106,1120);
    tap(245,414);
    assert(u.subtab==1);
    key(EV_NEXT);
    event(EV_LONG_PRESS,150,529);
    assert(u.panel==UI_DELETE_MARK && u.selected==3);
    assert(tap(490,1140).type==ACT_DELETE_MARK && u.panel==UI_TOC);
    assert(tap(152,522).type==ACT_MARK && !u.panel);
    tap(342,640);
    tap(267,1120);
    assert(u.panel==UI_STYLE);
    SharedAction size=tap(599,725);
    assert(size.type==ACT_STYLE && size.index==STYLE_FONT && size.value==42);
    tap(260,580);
    assert(u.route==UI_FONTS);
    key(EV_BACK);
    assert(u.route==UI_READER && u.panel==UI_STYLE);
    tap(420,1124);
    assert(u.panel==UI_PREFS);
    tap(571,913);
    key(EV_BACK);
    assert(tap(52,562).value==1);
    assert(key(EV_RECENT).type==ACT_REFRESH && u.route==UI_READER);
    assert(key(EV_HOME).type==ACT_CLOSE_BOOK && u.route==UI_HOME);
}

static void check_apps(void) {
    setup();
    key(EV_SWIPE_LEFT);
    assert(u.route==UI_APPS);
    tap(464,195);
    assert(u.tab==1);
    key(EV_NEXT);
    assert(tap(450,450).index==7);
    tap(150,195);
    tap(530,450);
    assert(u.route==UI_GALLERY);
    key(EV_NEXT);
    tap(110,391);
    assert(u.route==UI_PHOTO && u.page==4);
    tap(464,1146);
    assert(tap(530,1148).type==ACT_WALLPAPER);
    m.image=entries[4].path;
    assert(tap(464,1146).type==ACT_NONE && !u.panel);
    m.image="";
    key(EV_BACK);
    assert(u.route==UI_GALLERY && u.page==1);
    key(EV_BACK);
    tap(477,680);
    assert(u.route==UI_FONTS);
    assert(tap(157,820).type==ACT_PREVIEW_FONT);
    assert(tap(438,1147).type==ACT_NONE); // A failed preview cannot be applied.
    m.preview_font_index=1;
    assert(tap(438,1147).type==ACT_NONE && u.panel==UI_APPLY_FONT);
    SharedAction font=tap(270,1076);
    assert(font.type==ACT_FONT && font.value==FONT_READING && font.index==1 && !u.panel);
    key(EV_BACK);
    tap(483,892);
    assert(u.route==UI_SETTINGS);
    tap(156,897);
    tap(154,879);
    assert(u.panel==UI_SLEEP_CHOICE);
    SharedAction a=tap(125,912);
    assert(a.type==ACT_SETTING && a.index==SET_SLEEP && a.value==5);
    key(EV_BACK);
    key(EV_BACK);
    event(EV_LONG_PRESS,98,317);
    tap(465,423);
    assert(u.app_order[0]==1 && u.app_order[1]==0);
    tap(465,423);
    assert(u.route==UI_SHELF);
    tap(413,1155);
    assert(u.route==UI_IMPORT);
    assert(tap(120,392).type==ACT_FILE);
    m.sd_ready=true;
    m.import_target=IMPORT_SD;
    tap(120,512);
    assert(tap(442,1137).type==ACT_NONE && u.panel==UI_IMPORT_TARGET);
    a=tap(475,1086);
    assert(a.type==ACT_IMPORT && a.index==1 && a.value==IMPORT_SD && !u.panel);
}

static void paint(void *ctx, int x, int y, int w, int h, int shade) {
    (void)ctx;
    assert(x>=0 && y>=0 && w>0 && h>0 && x+w<=UI_WIDTH && y+h<=UI_HEIGHT);
    assert(shade>=0 && shade<=15);
}
static void text(void *ctx, int x, int y, int w, int size, int flags, const char *s) {
    (void)ctx;
    assert(!(flags&UI_BOLD)); // The default theme, including selected controls, is regular.
    assert(s && x>=0 && y>=0 && x+w<=UI_WIDTH && w>0 && size>0 && y+size<=UI_HEIGHT);
}

// Metadata may arrive after this frame has reached the panel. A tap belongs to
// that frame, even if the next redraw will put an entirely different book here.
static void check_displayed_order(void) {
    UiCanvas c={.fill=paint,.text=text};
    for (int search=0;search<2;search++) {
        setup();
        m.history_pending=true;
        tap(138,1094);
        if (search) tap(600,118);
        int y=search ? 253 : 423;
        ui_draw(&u,&c,&m);
        assert(u.order[0]==0);
        books[11].timestamp=999;
        SharedAction a=tap(138,y);
        assert(a.type==ACT_OPEN_BOOK && a.index==0);
        assert(tap(138,y).index==0);
        ui_draw(&u,&c,&m);
        assert(tap(138,y).index==11);
        ui_draw(&u,&c,&m);
        m.catalog_revision++;
        for (int i=0;i<3;i++)
            assert(tap(138,y).type==ACT_NONE && ui_dirty(&u).h==UI_HEIGHT);
        ui_draw(&u,&c,&m);
        m.book_count=1;
        assert(tap(138,y).type==ACT_NONE && ui_dirty(&u).h==UI_HEIGHT);
        ui_draw(&u,&c,&m);
        a=tap(138,y);
        assert(a.type==ACT_OPEN_BOOK && !a.index);
    }
}

static void count_cover(void *ctx,int x,int y,int w,int h,const char *path) {
    assert(x>=0 && y>=0 && w>0 && h>0 && *path);
    (*(int *)ctx)++;
}

static void check_shelf_sheets(void) {
    setup();
    int covers=0;
    UiCanvas c={.ctx=&covers,.cover=count_cover};
    for (int i=0;i<m.book_count;i++) books[i].cover="book.bmp";
    tap(138,1096);
    ui_draw(&u,&c,&m);
    assert(covers==9);
    covers=0;
    tap(123,285);
    ui_draw(&u,&c,&m);
    assert(u.panel==UI_ORDER && covers==3);
    key(EV_BACK);
    ui_draw(&u,&c,&m);
    books[11].timestamp=999;
    event(EV_LONG_PRESS,130,431);
    assert(u.panel==UI_DETAILS && u.selected==0);
    covers=0;
    ui_draw(&u,&c,&m);
    assert(covers==4); // Details plus the three covers peeking out above it.
    assert(tap(130,431).type==ACT_NONE && u.panel==UI_CLOSED);
    ui_draw(&u,&c,&m);
    assert(tap(130,431).index==11);
    m.book_count=0;
    ui_draw(&u,&c,&m);
    m.book_count=16;
    assert(tap(130,431).type==ACT_NONE && ui_dirty(&u).h==UI_HEIGHT);
    ui_draw(&u,&c,&m);
    m.catalog_revision++;
    tap(343,206);
    assert(u.tab==1 && ui_dirty(&u).h==UI_HEIGHT); // Toolbar survives a changed card.
}

typedef struct { const char *name; int x,y,size; } Icon;

static int locate_icon(void *ctx,int x,int y,int size,const char *name,int shade) {
    (void)shade;
    Icon *i=ctx;
    if (y>i->y && !strcmp(i->name,name)) *i=(Icon){name,x,y,size};
    return 1;
}

// Sample the bounds emitted to the renderer, without repeating the hit rectangles.
static SharedAction tap_icon(const char *name) {
    Icon i={.name=name};
    UiCanvas c={.ctx=&i,.icon=locate_icon};
    ui_draw(&u,&c,&m);
    assert(i.size>0);
    return tap(i.x+(int)(rng()%i.size),i.y+(int)(rng()%i.size));
}

static void check_repeated_input(void) {
    setup();
    for (int i=0;i<32;i++) {
        assert(tap_icon("apps").type==ACT_NONE && u.route==UI_APPS);
        key(EV_BACK);
        assert(tap_icon("book").type==ACT_NONE && u.route==UI_SHELF);
        assert(tap_icon("chevron_right").type==ACT_NONE && u.page==1);
        assert(tap_icon("chevron_left").type==ACT_NONE && u.page==0);
        key(EV_BACK);
        assert(u.route==UI_HOME);
    }
    ui_open_reader(&u,&m);
    for (int rotation=0;rotation<4;rotation++) {
        m.reader_rotation=rotation;
        int w=rotation&1 ? UI_HEIGHT : UI_WIDTH;
        int h=rotation&1 ? UI_WIDTH : UI_HEIGHT;
        int edge=208*w/UI_WIDTH;
        for (int i=0;i<64;i++) {
            u.reverse_taps=i%2;
            int step=u.reverse_taps ? -1 : 1;
            assert(tap(edge-1,h-1).value==-step);
            assert(tap(w-edge,h-1).value==step);
            assert(tap(-1,0).type==ACT_NONE && tap(w-1,h).type==ACT_NONE);
            assert(tap(w-120,109).type==ACT_TOGGLE_MARK);
            assert(tap(w-120,110).type==ACT_TURN);
            assert(tap(w-121,109).type==ACT_TURN);
            assert(tap(i%2 ? edge : w-edge-1,h/2).type==ACT_NONE && u.panel==UI_MENU);
            assert(tap_icon("bookmark").type==ACT_TOGGLE_MARK && u.panel==UI_MENU);
            assert(tap_icon("info").type==ACT_NONE && u.panel==UI_INFO);
            assert(tap_icon("list").type==ACT_NONE && u.panel==UI_TOC);
            assert(tap_icon("style").type==ACT_NONE && u.panel==UI_STYLE);
            assert(tap_icon("settings").type==ACT_NONE && u.panel==UI_PREFS);
            SharedAction a=tap_icon("display");
            assert(a.type==ACT_STYLE && a.index==STYLE_PURE && a.value!=m.pure);
            assert(u.route==UI_READER && u.panel==UI_CLOSED);
            m.pure=a.value;
        }
    }
}

// Draw-operation signatures are a conservative upper bound for each pixel row.
// Compare transitions with a fixed model. Any changed row must be invalidated.
static uint32_t signature[UI_HEIGHT];
static void hash_box(void *ctx, int x, int y, int w, int h, int shade) {
    paint(ctx,x,y,w,h,shade);
    for (int i=y;i<y+h;i++) signature[i]=signature[i]*31u+(uint32_t)(x+w*1024+shade*1024*1024);
}

static void hash_text(void *ctx, int x, int y, int w, int size, int flags, const char *s) {
    text(ctx,x,y,w,size,flags,s);
    uint32_t word=(uint32_t)(x+w*1024+flags);
    while (*s) word=word*33u+(uint8_t)*s++;
    for (int i=y;i<y+size;i++) signature[i]=signature[i]*31u+word;
}

static void check_damage(void) {
    setup();
    UiCanvas c={.fill=hash_box,.text=hash_text};
    for (int i=0;i<2000;i++) {
        if (i%11==0) {
            ui_init(&u);
            u.route=(UiRoute)(rng()%UI_ROUTE_COUNT);
        }
        memset(signature,0,sizeof signature);
        ui_draw(&u,&c,&m);
        uint32_t before[UI_HEIGHT];
        memcpy(before,signature,sizeof before);
        int x=rng()%684, y=rng()%1216;
        UiRoute route=u.route;
        UiPanel old=u.panel;
        int kind=rng()%18;
        event(kind<=EV_NEXT ? (SharedEventType)kind : EV_TAP,x,y);
        UiDirty d=ui_dirty(&u);
        memset(signature,0,sizeof signature);
        ui_draw(&u,&c,&m);
        for (int j=0;j<UI_HEIGHT;j++) {
            if (signature[j]==before[j]) continue;
            if (j<d.y || j>=d.y+d.h) {
                fprintf(stderr,"route %d panel %d event %d x=%d y=%d changed row=%d dirty=%d..%d\n",
                        route,old,kind,x,y,j,d.y,d.y+d.h);
                assert(0);
            }
        }
    }
}

static void explore(void) {
    setup();
    UiCanvas c={.fill=paint,.text=text};
    for (int i=0;i<40000;i++) {
        if (i%29==0) {
            ui_home(&u);
            u.route=(UiRoute)(rng()%UI_ROUTE_COUNT);
            m.book_count=(int)(rng()%32);
            m.gallery_count=(int)(rng()%20);
            m.app_count=(int)(rng()%20);
            m.mark_count=(int)(rng()%9);
        }
        int x=(int)(rng()%702)-8, y=(int)(rng()%1234)-8;
        int kind=rng()%20;
        event(kind<=EV_NEXT ? (SharedEventType)kind : EV_TAP,x,y);
        ui_draw(&u,&c,&m);
        assert(!u.panel || u.route!=UI_HOME);
    }
    m.book_count=UI_MAX_BOOKS;
    u.route=UI_SHELF;
    u.tab=2;
    u.source=0;
    u.panel=UI_CLOSED;
    ui_draw(&u,&c,&m);
    bool seen[UI_MAX_BOOKS]={0};
    for (int i=0;i<UI_MAX_BOOKS;i++) {
        assert(u.order[i]<UI_MAX_BOOKS && !seen[u.order[i]]);
        seen[u.order[i]]=true;
    }
}

static int pick(int n) {
    assert(n>0);
    return (int)((rng()>>8)%(unsigned)n);
}

// Independent insertion-sort oracle, including ties across media and titles.
static int expected_books(int *ids, int source, int tab, bool by_name) {
    int n=0;
    for (int i=0;i<m.book_count;i++) {
        const SharedBook *b=&books[i];
        if ((source==1 && b->internal) || (source==2 && !b->internal)) continue;
        if (tab!=2 && (b->finished || (tab==0)!=(b->timestamp>0))) continue;
        int at=n;
        while (at) {
            const SharedBook *prior=&books[ids[at-1]];
            bool ordered=(by_name || prior->timestamp==b->timestamp) ?
                strcmp(prior->title,b->title)<=0 : prior->timestamp>b->timestamp;
            if (ordered) break;
            ids[at]=ids[at-1];
            at--;
        }
        ids[at]=i;
        n++;
    }
    return n;
}

static void check_return_property(void) {
    static const char *const titles[]={"人间词话","Gravity","红楼梦","春雨","风","GB.TXT"};
    int ids[120], collapsed=0, home_count=0, shelf_count=0;
    setup();
    for (int run=0;run<4096;run++) {
        ui_init(&u);
        m.book_count=1+pick(120);
        int latest=-1;
        for (int i=0;i<m.book_count;i++) {
            books[i].title=titles[pick(6)];
            books[i].timestamp=pick(3)==0 ? 0 : 1+pick(9);
            books[i].finished=pick(12)==0;
            books[i].internal=pick(2);
            if (books[i].timestamp && !books[i].finished &&
                (latest<0 || books[i].timestamp>books[latest].timestamp)) latest=i;
        }
        bool home=latest>=0 && pick(5)==0;
        int tab=pick(3), source=pick(3), rows=pick(2), by_name=pick(2);
        int per=rows ? 5 : 9, target=0;
        SharedAction open;
        if (home) {
            home_count++;
            open=tap(50+pick(575),342+pick(252));
            assert(open.index==latest);
        } else {
            int n=expected_books(ids,source,tab,by_name);
            if (!n) continue;
            shelf_count++;
            tap(157,1088);
            tap(135+tab*199,202);
            tap(103,282);
            tap(210,627+by_name*96);
            tap(103,282);
            tap(210,921+source*96);
            if (rows) tap(604,291);
            int slot=pick(n);
            target=slot/per;
            for (int i=0;i<target;i++) key(EV_NEXT);
            assert(u.page==target && u.tab==tab && u.rows==rows && u.source==source && u.by_name==by_name);
            int x=rows ? 52+pick(573) : 60+slot%3*214+pick(130);
            int y=rows ? 354+(slot%5)*156+pick(114) : 351+(slot%9/3)*260+pick(174);
            if (pick(3)==0) {
                assert(event(EV_LONG_PRESS,x,y).type==ACT_NONE && u.panel==UI_DETAILS);
                assert(tap(60+pick(545),340+pick(170)).type==ACT_NONE && !u.panel);
            }
            open=tap(x,y);
            assert(open.index==ids[slot]);
        }
        assert(open.type==ACT_OPEN_BOOK);
        m.current_book=open.index;
        books[open.index].timestamp=1000+run;
        ui_open_reader(&u,&m);
        assert(u.route==UI_READER && !u.panel);
        // Taps behind the menu must never turn, bookmark, select, or reopen.
        tap(342,540);
        assert(u.panel==UI_MENU && tap(pick(684),pick(787)).type==ACT_NONE && !u.panel);
        if (pick(2)) {
            tap(342,540);
            tap(140,1120);
            assert(u.panel==UI_TOC && tap(pick(684),pick(198)).type==ACT_NONE && !u.panel);
        }
        if (pick(2)) {
            tap(342,540);
            assert(tap(85,887).type==ACT_CLOSE_BOOK);
        } else assert(key(EV_BACK).type==ACT_CLOSE_BOOK);
        assert(!u.panel);
        if (home) assert(!u.depth && u.route==UI_HOME);
        else {
            int n=expected_books(ids,source,tab,by_name);
            if (target>0 && target*per>=n) {
                target--;
                collapsed++;
            }
            assert(u.route==UI_SHELF && u.page==target && u.tab==tab && u.rows==rows);
            assert(u.by_name==by_name && u.source==source);
            SharedAction first=tap(114,410);
            if (n) assert(first.type==ACT_OPEN_BOOK && first.index==ids[target*per]);
            else assert(first.type==ACT_NONE);
        }
    }
    assert(home_count>600 && shelf_count>2600 && collapsed>5);
    printf("Verified %d home returns and %d shelf returns (%d last pages removed).\n",
           home_count,shelf_count,collapsed);
}

static void check_search(void) {
    setup();
    m.book_count=3;
    books[0].title="重庆轻轨";
    books[2].title="A Tale of Two Cities.EPUB";
    tap(122,1090);
    tap(616,120);
    const char *const queries[]={"chongqing","zhongqing","honglou","hlm","caoxueqin","cxq","ATOTC","two cit","epub"};
    const int expected[]={0,0,1,1,1,1,2,2,-1};
    for (int i=0;i<9;i++) {
        strcpy(u.query,queries[i]);
        SharedAction hit=tap(120,255);
        if (expected[i]<0) assert(hit.type==ACT_NONE);
        else assert(hit.type==ACT_OPEN_BOOK && hit.index==expected[i]);
    }
}

static int sample_face, active_count;

static void inspect_font(void *ctx, int x, int y, int w, int size, int flags, const char *s) {
    (void)ctx;
    (void)x;
    (void)y;
    (void)w;
    (void)size;
    if (!strcmp(s,"永")) sample_face=flags&(UI_BODY|UI_SAMPLE);
    if (!strcmp(s,"阅读使用中") && x==146) active_count++;
}

static void check_font(void) {
    setup();
    // All entries intentionally share a visible name and differ by catalog identity.
    m.active_font_index=4;
    m.preview_font_index=2;
    ui_open_reader(&u,&m);
    tap(334,502);
    tap(244,1112);
    tap(282,596);
    assert(u.route==UI_FONTS && u.page==1);
    UiCanvas c={.text=inspect_font};
    ui_draw(&u,&c,&m);
    assert(sample_face==UI_BODY && active_count==1);
    SharedAction a=tap(440,678);
    assert(a.type==ACT_PREVIEW_FONT && a.index==3);
    ui_draw(&u,&c,&m);
    assert(sample_face==UI_BODY && tap(439,1154).type==ACT_NONE);
    m.preview_font_index=3;
    ui_draw(&u,&c,&m);
    assert(sample_face==UI_SAMPLE);
    a=tap(442,1159);
    assert(a.type==ACT_FONT && a.index==3 && a.value==FONT_READING && !u.panel);
    m.active_font_index=3;
    ui_draw(&u,&c,&m);
    assert(sample_face==UI_BODY);
    key(EV_BACK);
    assert(u.route==UI_READER && u.panel==UI_STYLE);
}

static void check_font_targets(void) {
    setup();
    tap(470,1090);
    tap(493,657);
    assert(u.route==UI_FONTS);
    assert(tap(106,821).type==ACT_PREVIEW_FONT);
    m.preview_font_index=1;
    assert(tap(468,1156).type==ACT_NONE && u.panel==UI_APPLY_FONT);
    assert(tap(468,1156).type==ACT_NONE && u.panel==UI_APPLY_FONT);
    assert(tap(105,617).type==ACT_NONE && !u.panel);
    tap(468,1156);
    m.preview_font_index=-1;
    assert(tap(347,982).type==ACT_NONE && u.panel==UI_APPLY_FONT);
    key(EV_BACK);
    m.preview_font_index=1;
    tap(468,1156);
    SharedAction a=tap(347,982);
    assert(a.type==ACT_FONT && a.index==1 && a.value==FONT_SYSTEM && !u.panel);
    m.system_font_index=1;
    tap(468,1156);
    assert(tap(347,982).type==ACT_NONE && u.panel==UI_APPLY_FONT);
    a=tap(347,1078);
    assert(a.type==ACT_FONT && a.index==1 && a.value==FONT_READING && !u.panel);
    m.active_font_index=1;
    assert(tap(468,1156).type==ACT_NONE && !u.panel);
    m.system_font_index=0;
    tap(468,1156);
    assert(tap(347,1078).type==ACT_NONE && u.panel==UI_APPLY_FONT);
    a=tap(347,982);
    assert(a.type==ACT_FONT && a.value==FONT_SYSTEM && a.index==1);
}

static void check_import_targets(void) {
    setup();
    tap(124,1097);
    tap(466,1164);
    assert(u.route==UI_IMPORT);
    tap(189,512);
    assert(ui_marked(&u,1));
    assert(tap(461,1154).type==ACT_NONE && !u.panel); // No volume
    m.sd_ready=m.internal_ready=true;
    m.import_target=IMPORT_SD;
    assert(tap(461,1154).type==ACT_NONE && u.panel==UI_IMPORT_TARGET);
    assert(tap(461,1154).type==ACT_NONE && u.panel==UI_IMPORT_TARGET);
    assert(tap(122,1081).type==ACT_NONE && !u.panel && ui_marked(&u,1));
    tap(461,1154);
    assert(tap(355,967).type==ACT_NONE && u.sheet_page==IMPORT_INTERNAL);
    m.internal_ready=false;
    assert(tap(460,1084).type==ACT_NONE && u.panel==UI_IMPORT_TARGET);
    m.internal_ready=true;
    m.sd_ready=false;
    m.import_target=IMPORT_INTERNAL;
    assert(tap(320,867).type==ACT_NONE && u.sheet_page==IMPORT_INTERNAL);
    assert(tap(460,1084).type==ACT_NONE && u.panel==UI_IMPORT_TARGET); // Source removed
    m.sd_ready=true;
    SharedAction a=tap(460,1084);
    assert(a.type==ACT_IMPORT && a.value==IMPORT_INTERNAL && a.index==1 && !ui_marked(&u,1));
    entries[1].internal=entries[2].internal=true;
    tap(340,512);
    tap(340,673);
    tap(461,1154);
    assert(u.panel==UI_IMPORT_TARGET && u.sheet_page==IMPORT_INTERNAL);
    tap(373,870);
    assert(u.sheet_page==IMPORT_SD);
    m.sd_ready=false;
    assert(tap(470,1085).type==ACT_NONE && u.panel==UI_IMPORT_TARGET);
    tap(301,969);
    a=tap(470,1085);
    assert(a.type==ACT_BATCH_IMPORT && a.value==IMPORT_INTERNAL);
    assert(ui_marked(&u,1) && ui_marked(&u,2));
}

static void check_embedded_font(void) {
    setup();
    ui_open_reader(&u,&m);
    tap(334,502);
    tap(244,1112);
    assert(u.panel==UI_STYLE);
    m.epub=true;
    for (int i=0;i<2;i++) {
        SharedAction a=tap(601,650);
        assert(a.type==ACT_SETTING && a.index==SET_EMBEDDED_FONT && a.value==1);
        assert(!m.embedded_font && u.panel==UI_STYLE); // No optimistic success.
    }
    m.embedded_font=true;
    SharedAction a=tap(601,650);
    assert(a.type==ACT_SETTING && a.index==SET_EMBEDDED_FONT && a.value==0);
    tap(281,596);
    assert(u.route==UI_FONTS);
    UiCanvas c={.text=inspect_font};
    active_count=0;
    ui_draw(&u,&c,&m);
    assert(sample_face==UI_BODY && active_count==0);
    a=tap(440,678);
    assert(a.type==ACT_PREVIEW_FONT && a.index==0);
    ui_draw(&u,&c,&m);
    assert(sample_face==UI_SAMPLE);
    a=tap(440,1158);
    assert(a.type==ACT_FONT && a.index==0 && a.value==FONT_READING && !u.panel);
}

typedef struct {
    int empty, short_values, minutes, hours, titles, bar;
} Dashboard;

static void inspect_stats(void *ctx,int x,int y,int w,int size,int flags,const char *s) {
    Dashboard *d=ctx;
    text(NULL,x,y,w,size,flags,s);
    assert(strcmp(s,"--%"));
    if (!strcmp(s,"本周暂无阅读记录")) d->empty++;
    if (!strcmp(s,"今日") || !strcmp(s,"本周") || !strcmp(s,"连续")) d->titles++;
    if (!strcmp(s,"<1")) d->short_values++;
    if (!strcmp(s,"分钟")) d->minutes++;
    if (!strcmp(s,"小时")) d->hours++;
}

static void inspect_bar(void *ctx,int x,int y,int w,int h,int shade) {
    paint(NULL,x,y,w,h,shade);
    if (x==66 && w==35 && y+h==981) ((Dashboard*)ctx)->bar=h;
}

typedef struct { int names, hints; } PendingCard;

static void inspect_candidate(void *ctx,int x,int y,int w,int size,int flags,const char *s) {
    PendingCard *card=ctx;
    text(NULL,x,y,w,size,flags,s);
    if (y<294 || y>=646 || x<254) return;
    if (!strcmp(s,"山海经.epub")) card->names++;
    else if (strstr(s,"点按打开，核对进度")) card->hints++;
    else assert(0); // No stale author, chapter, percent or path prefix.
}
static void reject_artwork(void *ctx,int x,int y,int w,int h,const char *path) {
    (void)ctx; (void)x; (void)y; (void)w; (void)h; (void)path;
    assert(0);
}

static void check_pending_book(void) {
    setup();
    PendingCard card={0};
    UiCanvas c={.text=inspect_candidate,.ctx=&card,.fill=paint,.image=reject_artwork,.cover=reject_artwork};
    m.history_pending=true;
    m.book_count=UI_MAX_BOOKS;
    for (int i=0;i<m.book_count;i++) books[i].timestamp=0;
    int choices[]={1,2,UI_MAX_BOOKS};
    for (int i=0;i<3;i++) {
        int n=choices[i];
        m.pending_book_plus_one=n;
        m.current_book=n-1;
        books[n-1]=(SharedBook){.path="/sdcard/books/山海经.epub",.title="先前书名",.author="先前作者",
                                 .last_chapter="不应出现的章节",.permille=418,.cover="stale.jpg"};
        card=(PendingCard){0};
        ui_draw(&u,&c,&m);
        assert(card.names==1 && card.hints==1 && ui_home_book(&m)==n-1);
        int points[][2]={{100,420},{0,294},{683,645},{318,516}};
        for (int j=0;j<4;j++) {
            SharedAction a=tap(points[j][0],points[j][1]);
            assert(u.route==UI_HOME && a.type==ACT_OPEN_BOOK && a.index==n-1);
        }
        assert(tap(100,293).type==ACT_NONE && tap(100,646).type==ACT_NONE);
    }
    books[1].timestamp=8;
    assert(ui_home_book(&m)==1 && tap(100,420).index==1);
    books[1].finished=true;
    assert(ui_home_book(&m)==UI_MAX_BOOKS-1);
    m.history_pending=false;
    assert(ui_home_book(&m)==-1 && tap(100,420).type==ACT_NONE && u.route==UI_SHELF);
    key(EV_BACK);
    m.history_pending=true;
    m.pending_book_plus_one=2;
    assert(ui_home_book(&m)==-1);
    m.pending_book_plus_one=1;
    books[0].path="";
    assert(ui_home_book(&m)==-1);
    books[0].path="/sdcard/";
    assert(ui_home_book(&m)==-1);
    int invalid[]={INT32_MIN,-1,0,UI_MAX_BOOKS+1,INT32_MAX};
    for (int i=0;i<5;i++) {
        m.pending_book_plus_one=invalid[i];
        assert(ui_home_book(&m)==-1 && tap(100,420).type==ACT_NONE && u.route==UI_SHELF);
        key(EV_BACK);
    }
    m.pending_book_plus_one=1;
    m.book_count=0;
    m.books=NULL;
    assert(ui_home_book(&m)==-1 && tap(100,420).type==ACT_NONE && u.route==UI_SHELF);
}

static void check_statistics(void) {
    setup();
    m.battery=-1;
    Dashboard d={0};
    UiCanvas c={.ctx=&d,.fill=inspect_bar,.text=inspect_stats};
    ui_draw(&u,&c,&m);
    assert(d.empty && !d.titles && !d.minutes && !d.hours && !d.bar);
    d=(Dashboard){0};
    m.streak_days=1;
    m.daily_seconds[0]=1;
    ui_draw(&u,&c,&m);
    assert(!d.empty && d.short_values==2 && d.minutes==2 && d.titles==3 && d.bar==1);
    d=(Dashboard){0};
    m.weekday=1;
    m.daily_seconds[1]=3598;
    ui_draw(&u,&c,&m);
    assert(!d.empty && !d.short_values && d.minutes==2 && !d.hours && d.bar==1);
    d=(Dashboard){0};
    m.daily_seconds[1]++;
    ui_draw(&u,&c,&m);
    assert(!d.empty && !d.short_values && d.minutes==1 && d.hours==1 && d.bar==1);
}

static void check_backup(void) {
    setup();
    tap(462,1093);
    tap(469,902);
    assert(tap(220,1041).type==ACT_NONE && u.route==UI_BACKUP);
    assert(tap(422,802).type==ACT_NONE && !u.panel);
    assert(tap(230,1051).type==ACT_NONE && !u.panel);
    m.sd_ready=true;
    SharedAction a=tap(301,800);
    assert(a.type==ACT_BACKUP && a.value==1);
    for (int i=0;i<4;i++) {
        assert(tap(490,1053).type==ACT_NONE && u.panel==UI_RESTORE_CONFIRM);
        if (i==0) assert(tap(111,1140).type==ACT_NONE);
        if (i==1) assert(tap(300,805).type==ACT_NONE); // no tap through into backup
        if (i==2) {
            m.sd_ready=false;
            assert(tap(485,1134).type==ACT_NONE);
            m.sd_ready=true;
        }
        if (i==3) {
            a=tap(485,1134);
            assert(a.type==ACT_RESTORE_PREFS && a.value==1);
        }
        assert(u.route==UI_BACKUP && !u.panel);
    }
    assert(key(EV_BACK).type==ACT_NONE && u.route==UI_SETTINGS);
}

static void check_usb(void) {
    setup();
    tap(462,1093);
    tap(132,900);
    tap(565,203);
    assert(u.route==UI_TRANSFER && u.tab==2);
    assert(tap(303,1052).type==ACT_NONE && !u.panel);
    m.usb_available=true;
    assert(tap(303,1052).type==ACT_NONE && !u.panel);
    m.sd_ready=true;
    assert(tap(303,1052).type==ACT_NONE && u.panel==UI_USB_CONFIRM);
    assert(tap(126,1148).type==ACT_NONE && !u.panel);
    assert(tap(303,1052).type==ACT_NONE && u.panel==UI_USB_CONFIRM);
    assert(tap(500,1052).type==ACT_NONE && u.panel==UI_USB_CONFIRM); // double tap
    m.sd_ready=false;
    assert(tap(500,1148).type==ACT_NONE && u.panel==UI_USB_CONFIRM);
    key(EV_BACK);
    m.sd_ready=true;
    assert(tap(303,1052).type==ACT_NONE && u.panel==UI_USB_CONFIRM);
    SharedAction a=tap(494,1148);
    assert(a.type==ACT_TRANSFER && a.index==3 && a.value==1 && !u.panel);
    SharedEvent hold={EV_LONG_PRESS,342,1058};
    assert(!ui_usb_confirm(&m,hold));
    m.usb_active=true;
    m.sd_ready=false;
    UiCanvas c={.fill=paint,.text=text};
    for (int fault=0;fault<2;fault++) {
        m.usb_fault=fault;
        ui_draw(&u,&c,&m);
        assert(key(EV_HOME).type==ACT_NONE && key(EV_BACK).type==ACT_NONE);
        assert(tap(124,185).type==ACT_NONE && u.route==UI_TRANSFER && u.tab==2);
        assert(!ui_usb_confirm(&m,(SharedEvent){EV_TAP,342,1058}));
        assert(!ui_usb_confirm(&m,(SharedEvent){EV_LONG_PRESS,342,1094}));
        assert(!ui_usb_confirm(&m,(SharedEvent){EV_LONG_PRESS,99,1058}));
        assert(ui_usb_confirm(&m,hold));
    }
}

static void check_unavailable(void) {
    setup();
    tap(462,1093);
    tap(469,902);
    const int positions[]={417,497};
    for (int i=0;i<2;i++) {
        assert(tap(236,positions[i]).type==ACT_NONE && u.route==(i ? UI_BLE : UI_WIFI));
        assert(tap(572,222).type==ACT_NONE);
        key(EV_BACK);
        assert(u.route==UI_SETTINGS && !u.panel);
    }
    key(EV_BACK);
    assert(tap(132,900).type==ACT_NONE && u.route==UI_TRANSFER);
    assert(tap(342,1154).type==ACT_NONE && u.route==UI_APPS);
    m.transfer_available=true;
    assert(tap(132,900).type==ACT_NONE && u.route==UI_TRANSFER);
    assert(tap(488,315).type==ACT_NONE);
    SharedAction a=tap(340,1153);
    assert(a.type==ACT_TRANSFER && a.index==2 && a.value==1);
    m.transferring=true;
    m.transfer_mode=2;
    a=key(EV_HOME);
    assert(a.type==ACT_TRANSFER && !a.value && u.route==UI_HOME);
    m.transferring=false;
    tap(462,1093);
    assert(tap(132,900).type==ACT_NONE);
    a=tap(342,1153);
    assert(a.type==ACT_TRANSFER && a.index==1 && a.value==1);
    m.transferring=true;
    m.transfer_mode=1;
    a=tap(543,205);
    assert(a.type==ACT_TRANSFER && !a.value && u.tab==2);
}

static void date_digits(const char *digits) {
    assert(u.route==UI_DATE);
    tap(120,984);
    for (const char *p=digits;*p;p++) {
        int i=*p=='0' ? 10 : *p-'1';
        tap(104+i%3*206,634+i/3*121);
    }
}

static void check_settings(void) {
    setup();
    tap(476,1087);
    tap(483,910);
    tap(313,209);
    assert(u.route==UI_PROFILE);
    tap(143,563);
    assert(u.route==UI_EDIT);
    tap(451,522);
    tap(30,724);
    SharedAction a=tap(491,1145);
    assert(a.type==ACT_SETTING && a.index==SET_PROFILE && !strcmp(a.text,"q"));
    assert(u.route==UI_PROFILE);
    m.signature="山水";
    tap(331,668);
    tap(593,1014);
    assert(!strcmp(u.edit,"山"));
    a=tap(491,1145);
    assert(a.type==ACT_SETTING && a.index==SET_SIGNATURE && !strcmp(a.text,"山"));
    key(EV_BACK);
    tap(202,580);
    assert(u.route==UI_TIME);
    tap(202,589);
    const char *invalid[]={"200001010759","210001010901","202602291130","202504310925",
                           "202405012402","202405012360","202405011","202412001000"};
    for (int i=0;i<8;i++) {
        date_digits(invalid[i]);
        assert(tap(510,1135).type==ACT_NONE && u.route==UI_DATE);
    }
    date_digits("202402291202");
    a=tap(510,1135);
    assert(a.type==ACT_SETTING && a.index==SET_DATE && !strcmp(a.text,"202402291202"));
    assert(u.route==UI_TIME);
    tap(202,1147);
    date_digits("200001010800");
    assert(tap(112,1140).type==ACT_NONE && u.route==UI_TIME);
    key(EV_BACK);
    tap(210,726);
    tap(241,360);
    assert(u.panel==UI_LAYOUT_CHOICE);
    tap(140,1108);
    assert(u.rows && !u.panel);
    key(EV_BACK);
    tap(346,910);
    assert(u.route==UI_LOCK);
    a=tap(387,324);
    assert(a.type==ACT_SETTING && a.index==SET_LOCK_STYLE && a.value==1);
    a=tap(209,766);
    assert(a.type==ACT_PIN && a.value==1);
    m.pin_set=true;
    a=tap(209,766);
    assert(a.type==ACT_PIN && a.value==1);
    a=tap(183,888);
    assert(a.type==ACT_PIN && a.value==0);
    m.pin_readonly=true;
    assert(tap(201,782).type==ACT_NONE && u.panel==UI_PIN_READONLY);
    assert(tap(184,328).type==ACT_NONE && !u.panel);
    assert(tap(201,888).type==ACT_NONE && u.panel==UI_PIN_READONLY);
}

static void check_manager(void) {
    setup();
    ui_restore_files(&u);
    assert(u.route==UI_FILES && u.tab==3);
    m.directory="/sdcard/download";
    entries[1].name="示例.txt";
    tap(608,510);
    assert(u.panel==UI_FILE_ACTION);
    SharedAction a=tap(111,820);
    assert(a.type==ACT_COPY && a.index==1 && !a.value);
    m.clipboard=entries[1].name;
    assert(tap(542,510).type==ACT_NONE);
    a=tap(445,1164);
    assert(a.type==ACT_PASTE && a.value==1);
    a=key(EV_BACK);
    assert(a.type==ACT_PASTE && a.value==0);
    m.clipboard="";
    tap(607,513);
    tap(218,1017);
    assert(u.route==UI_EDIT && !strcmp(u.edit,"示例.txt"));
    a=tap(466,1148);
    assert(a.type==ACT_RENAME && a.index==1 && a.value==1 && !strcmp(a.text,"示例.txt"));
    tap(613,119);
    tap(446,822);
    assert(u.route==UI_EDIT);
    assert(tap(455,1137).type==ACT_NONE && u.route==UI_EDIT);
    tap(29,722);
    a=tap(487,1144);
    assert(a.type==ACT_MKDIR && a.value==1 && !strcmp(a.text,"q"));
    tap(614,510);
    tap(210,1125);
    assert(u.panel==UI_TRASH);
    assert(tap(120,1124).type==ACT_NONE);
    tap(614,510);
    tap(210,1125);
    a=tap(447,1118);
    assert(a.type==ACT_TRASH && a.index==1 && a.value==1);
    m.can_restore=true;
    m.trash_name=entries[1].name;
    tap(614,111);
    tap(233,915);
    assert(u.panel==UI_RESTORE);
    a=tap(441,1111);
    assert(a.type==ACT_RESTORE && a.value==1);
    tap(136,206);
    tap(614,410);
    a=tap(111,935);
    assert(a.type==ACT_MOVE && !a.index && a.value==1);
    assert(!ui_open_file(&u,&m,"not found"));
    assert(ui_open_file(&u,&m,"1234") && u.route==UI_PHOTO);
    key(EV_BACK);
    assert(u.route==UI_FILES);
    key(EV_BACK);
    assert(u.route==UI_HOME);
    tap(136,1099);
    tap(601,1165);
    tap(176,935);
    assert(u.selecting);
    tap(132,403);
    tap(325,437);
    assert(ui_marked(&u,0) && ui_marked(&u,1));
    assert(tap(522,1155).type==ACT_NONE && !u.panel);
    tap(329,1166);
    assert(u.panel==UI_BATCH_CLEAR);
    a=tap(451,1117);
    assert(a.type==ACT_BATCH_CLEAR && a.value==1);
    ui_clear_selection(&u);
    tap(601,1165);
    tap(176,935);
    tap(132,403);
    tap(522,1155);
    assert(u.panel==UI_BOOK_TRASH);
    a=tap(483,1110);
    assert(a.type==ACT_TRASH_BOOK && a.value==1 && !a.index);
    tap(476,1162);
    assert(u.route==UI_IMPORT);
    entries[2].name="unsupported.pdf";
    tap(565,283);
    assert(!ui_marked(&u,0) && ui_marked(&u,1) && !ui_marked(&u,2));
    assert(ui_marked(&u,3) && ui_marked(&u,4));
    key(EV_NEXT);
    tap(317,398);
    assert(ui_marked(&u,5));
    m.sd_ready=true;
    m.import_target=IMPORT_SD;
    assert(tap(482,1164).type==ACT_NONE && u.panel==UI_IMPORT_TARGET);
    a=tap(471,1087);
    assert(a.type==ACT_BATCH_IMPORT && a.value==IMPORT_SD);
    ui_clear_selection(&u);
    assert(!ui_marked(&u,5) && !ui_marked(&u,-1) && !ui_marked(&u,UI_MAX_BOOKS));
}

static void open_cover_picker(int book_index) {
    assert(u.route==UI_SHELF && u.rows && u.page==1);
    assert(event(EV_LONG_PRESS,136,417).type==ACT_NONE);
    assert(u.panel==UI_DETAILS && u.selected==book_index);
    assert(tap(482,604).type==ACT_NONE && u.route==UI_COVERS);
    assert(u.cover_book==book_index && !u.panel && u.cover_revision==m.catalog_revision);
}

static void check_cover_picker(void) {
    setup();
    m.catalog_revision=5;
    m.sd_ready=m.internal_ready=true;
    m.gallery_count=9;
    for (int i=0;i<9;i++) {
        entries[i].directory=false;
        entries[i].internal=i%2;
        entries[i].name="非常长的文件名，应该由画布自动省略.png";
        entries[i].path=i%2 ? "/flash/pics/sample.png" : "/sdcard/gallery/sample.png";
    }
    tap(123,1097);
    tap(595,276);
    key(EV_NEXT);
    open_cover_picker(5);
    UiCanvas c={.fill=paint,.text=text};
    assert(tap(484,1155).type==ACT_NONE && !u.panel); // No image selected.
    tap(611,611);
    assert(u.selected==1);
    tap(272,1035);
    assert(u.selected==2);
    tap(282,1156);
    assert(u.page==1 && u.selected==-1);
    assert(tap(502,1156).type==ACT_NONE);
    key(EV_NEXT);
    assert(u.page==2);
    assert(tap(488,440).type==ACT_NONE && u.selected==-1);
    tap(84,288);
    SharedAction a=tap(516,1156);
    assert(a.type==ACT_COVER && a.index==5 && a.value==8);
    assert(!books[5].custom_cover && u.route==UI_COVERS); // A platform failure leaves the picker intact.
    key(EV_BACK);
    assert(u.route==UI_SHELF && u.page==1 && u.rows && !u.panel);
    books[5].cover="existing.jpg";
    open_cover_picker(5);
    tap(485,205);
    ui_draw(&u,&c,&m);
    assert(u.cover_sources);
    tap(128,402);
    assert(!u.cover_sources && u.selected==-1); // No tap leakage through dropdown.
    tap(443,212);
    key(EV_BACK);
    assert(u.route==UI_COVERS && !u.cover_sources);
    tap(526,209);
    tap(416,447);
    assert(!u.cover_sources && u.tab==2 && !u.page);
    tap(582,620);
    assert(u.selected==3);
    tap(538,213);
    tap(446,388);
    assert(!u.cover_sources && u.tab==1 && u.selected==-1);
    tap(501,862);
    assert(u.selected==6);
    assert(tap(513,1167).type==ACT_NONE && u.panel==UI_COVER_REPLACE);
    assert(tap(513,1167).type==ACT_NONE && u.panel==UI_COVER_REPLACE);
    assert(tap(131,1066).type==ACT_NONE && !u.panel && u.selected==6);
    tap(489,1164);
    a=tap(462,1061);
    assert(a.type==ACT_COVER && a.index==5 && a.value==6 && !u.panel);
    books[5].custom_cover=true;
    assert(tap(537,110).type==ACT_NONE && u.panel==UI_COVER_RESET);
    a=tap(459,1066);
    assert(a.type==ACT_COVER && a.index==5 && a.value==-1 && !u.panel);
    tap(477,1159);
    m.gallery_count=1;
    ui_draw(&u,&c,&m);
    assert(tap(483,1066).type==ACT_NONE);
    m.gallery_count=9;
    m.sd_ready=false;
    ui_draw(&u,&c,&m);
    assert(tap(483,1066).type==ACT_NONE);
    m.sd_ready=true;
    m.catalog_revision++;
    assert(tap(483,1066).type==ACT_NONE); // A remount can reuse both indices.
    m.gallery=NULL;
    m.gallery_count=0;
    m.books=NULL;
    m.book_count=0;
    ui_draw(&u,&c,&m);
    assert(tap(483,1066).type==ACT_NONE);
    key(EV_BACK);
    key(EV_BACK);
    assert(u.route==UI_SHELF && u.page==0);
}

static int images;
static void check_image(void *ctx,int x,int y,int w,int h,const char *name) {
    (void)ctx;
    assert(x==40 && y==160 && w==604 && h==700 && !strcmp(name,"chapter.png"));
    images++;
}

static int cover_calls, photo_calls;
static void check_cover(void *ctx,int x,int y,int w,int h,const char *path) {
    (void)ctx;
    assert(x==41 && y==343 && w==178 && h==254 && !strcmp(path,"cover.bmp"));
    cover_calls++;
}
static void check_photo(void *ctx,int x,int y,int w,int h,const char *path) {
    (void)ctx;
    assert(x==40 && y==194 && w==604 && h==879 && !strcmp(path,"cover.bmp"));
    photo_calls++;
}
static void check_cover_mode(void) {
    setup();
    books[0].cover="cover.bmp";
    UiCanvas c={.image=check_photo,.cover=check_cover};
    ui_draw(&u,&c,&m);
    assert(cover_calls==1 && !photo_calls);
    c=(UiCanvas){.image=check_cover};
    ui_draw(&u,&c,&m);
    assert(cover_calls==2);
    entries[2].path="cover.bmp";
    assert(ui_open_file(&u,&m,entries[2].path) && u.route==UI_PHOTO);
    c=(UiCanvas){.image=check_photo,.cover=check_cover};
    ui_draw(&u,&c,&m);
    assert(photo_calls==1 && cover_calls==2);
}

static bool decode_picture(void *ctx,int x,int y,int w,int h,const char *path,UiArtMode mode) {
    (void)ctx;
    assert(mode==UI_ART_FIT);
    assert(x==40 && (y==90 || y==460) && w==604 && h==288);
    return !strcmp(path,"ok.png");
}

static void record_body(void *ctx,int x,int y,int w,int size,int flags,const char *s) {
    (void)x;
    (void)w;
    (void)size;
    if (flags&UI_BODY) {
        const char **text=ctx;
        assert(y>=400 && y<=820 && !(flags&UI_JUSTIFY));
        text[(y-400)/210]=s;
    }
}

static void check_captions(void) {
    setup();
    RdPage p={.illustration="ok.png",.image_x=40,.image_y=90,.image_w=604,.image_h=288,
              .illustration2="bad.png",.image2_x=40,.image2_y=460,.image2_w=604,.image2_h=288,
              .caption_line=1,.caption2_line=3,.line_count=3,
              .lines={{"〔插图〕山水",40,400,40,604,0},{"〔插图〕正文",40,610,40,0,0},
                      {"〔插图〕",40,820,40,0,0}}};
    const char *body[3]={0};
    UiCanvas c={.illustration=decode_picture,.text=record_body,.ctx=body};
    m.page=&p;
    ui_open_reader(&u,&m);
    ui_draw(&u,&c,&m);
    assert(!strcmp(body[0],"山水") && !strcmp(body[1],"〔插图〕正文") && !strcmp(body[2],"〔插图〕"));
    strcpy(p.illustration2,"ok.png");
    body[2]=NULL;
    strcpy(p.lines[0].text,"标题");
    p.lines[0].width=0;
    ui_draw(&u,&c,&m);
    assert(!strcmp(body[0],"标题") && !body[2]);
    p.illustration2[0]=0;
    ui_draw(&u,&c,&m);
    assert(!strcmp(body[2],"〔插图〕"));
}

static void check_artwork(void) {
    setup();
    UiCanvas c={.image=check_image};
    strcpy(page.illustration,"chapter.png");
    page.image_x=40;
    page.image_y=160;
    page.image_w=604;
    page.image_h=700;
    ui_open_reader(&u,&m);
    ui_draw(&u,&c,&m);
    assert(images==1);
    tap(311,507);
    ui_draw(&u,&c,&m);
    assert(images==2);
    page.image_w=780;
    ui_draw(&u,&c,&m);
    assert(images==2);
    page.illustration[0]=0;
    m.pin_set=true;
    m.image="private.png";
    for (int i=0;i<3;i++) {
        m.lock_style=i;
        ui_sleep(&u,&c,&m);
        assert(images==2);
    }
}

static int canvas_width, canvas_height, body_drawn, opening_labels;
static void dimension_fill(void *ctx, int x, int y, int w, int h, int shade) {
    (void)ctx;
    (void)shade;
    assert(x>=0 && y>=0 && x+w<=canvas_width && y+h<=canvas_height);
}

static void dimension_label(void *ctx, int x, int y, int w, int h, int flags, const char *s) {
    dimension_fill(ctx,x,y,w,h,0);
    if (flags&UI_BODY) {
        assert(w==canvas_width-80);
        body_drawn++;
    }
    if (strstr(s,"正在打开图书")) opening_labels++;
}

typedef struct {
    char header[RD_TITLE], footer[RD_TITLE], menu[RD_TITLE];
    int height, percent, body, clock, bold;
} PageLabels;

static void page_label(void *ctx, int x,int y,int w,int size,int flags,const char *s) {
    PageLabels *l=ctx;
    if (flags&UI_BODY) ++l->body;
    if (flags&UI_BOLD) {
        assert(flags&UI_BODY);
        ++l->bold;
    }
    if (y==24) {
        assert(x==40 && x+w<=(l->height==UI_HEIGHT ? UI_WIDTH : UI_HEIGHT)-80);
        assert(size==26 && flags==UI_MUTED && !*l->header);
        snprintf(l->header,sizeof l->header,"%s",s);
    }
    if (y==866 && x==102) snprintf(l->menu,sizeof l->menu,"%s",s);
    if (y==l->height-52 && x==40) {
        assert(!*l->footer && size==26 && flags==UI_MUTED);
        snprintf(l->footer,sizeof l->footer,"%s",s);
    }
    if (y==l->height-52 && strchr(s,'%')) ++l->percent;
    if (y==l->height-50 && strchr(s,':')) ++l->clock;
}

static PageLabels read_labels(void) {
    PageLabels labels={.height=!u.panel && (m.reader_rotation&1) ? UI_WIDTH : UI_HEIGHT};
    UiCanvas canvas={.text=page_label,.ctx=&labels};
    ui_draw(&u,&canvas,&m);
    return labels;
}

static void check_reading_weight(void) {
    setup();
    RdPage local=page;
    local.line_count=2;
    local.lines[1]=local.lines[0];
    local.lines[1].y=164;
    local.lines[0].font_px=m.style.font_px+8;
    m.page=&local;
    ui_open_reader(&u,&m);
    for (int pass=0;pass<3;pass++) {
        PageLabels l=read_labels();
        assert(l.body==2 && l.bold==(pass==1 ? 2 : 0));
        if (pass==2) break;
        tap(340,554);
        tap(260,1121);
        assert(u.panel==UI_STYLE);
        SharedAction a=tap(572,994);
        assert(a.type==ACT_STYLE && a.index==STYLE_BOLD && a.value==!m.style.bold);
        m.style.bold=a.value;
        tap(570,459);
        assert(!u.panel);
    }
}

static void check_running_titles(void) {
    setup();
    RdPage local=page;
    m.page=&local;
    strcpy(local.title,"第二十七回");
    strcpy(local.lines[0].text,local.title);
    ui_open_reader(&u,&m);
    for (int rotation=0;rotation<4;rotation++) {
        m.reader_rotation=rotation;
        for (int mask=0;mask<8;mask++) {
            m.style.header=!!(mask&1);
            m.style.footer=!!(mask&2);
            m.pure=!!(mask&4);
            PageLabels l=read_labels();
            assert(l.body==1);
            const char *top=m.style.footer ? local.book_title : local.title;
            assert(!strcmp(l.header,m.style.header && !m.pure ? top : ""));
            assert(!strcmp(l.footer,m.style.footer && !m.pure ? local.title : ""));
            assert(l.percent==(m.style.footer && !m.pure));
        }
    }
    m.reader_rotation=0;
    m.pure=false;
    tap(342,590);
    PageLabels l=read_labels();
    assert(!strcmp(l.header,local.book_title) && !strcmp(l.menu,local.book_title));
    assert(!l.percent && !*l.footer && ui_dirty(&u).y==788);
    key(EV_BACK);
    assert(ui_dirty(&u).y==788);
    u.show_battery=true;
    l=read_labels();
    assert(!strcmp(l.header,local.title) && l.clock==1 && !*l.footer && l.percent==1);
    u.show_battery=false;
    strcpy(local.title,local.book_title);
    l=read_labels();
    assert(!strcmp(l.header,local.book_title) && !*l.footer && l.percent==1);
    local.title[0]=local.book_title[0]=0;
    l=read_labels();
    assert(!strcmp(l.header,books[1].title) && !*l.footer);
    m.current_book=-1;
    l=read_labels();
    assert(!strcmp(l.header,"未命名图书") && !*l.footer && l.percent==1);
    tap(342,590);
    l=read_labels();
    assert(!strcmp(l.header,"未命名图书") && !strcmp(l.menu,l.header));
}

static void check_rotations(void) {
    setup();
    ui_open_reader(&u,&m);
    UiCanvas c={.fill=dimension_fill,.text=dimension_label,.image=check_image};
    page.bookmarked=true;
    for (int i=0;i<4;i++) {
        m.reader_rotation=i;
        canvas_width=i&1 ? UI_HEIGHT : UI_WIDTH;
        canvas_height=i&1 ? UI_WIDTH : UI_HEIGHT;
        body_drawn=0;
        ui_draw(&u,&c,&m);
        assert(body_drawn==1);
        assert(tap(0,canvas_height-1).value==-1);
        assert(tap(canvas_width-1,canvas_height-1).value==1);
        assert(tap(canvas_width-1,0).type==ACT_TOGGLE_MARK);
        assert(tap(canvas_width,0).type==ACT_NONE);
        assert(tap(canvas_width/2,canvas_height/2).type==ACT_NONE);
        assert(u.panel==UI_MENU);
        if (i) assert(ui_dirty(&u).y==0);
        canvas_width=UI_WIDTH;
        canvas_height=UI_HEIGHT;
        ui_draw(&u,&c,&m);
        tap(417,1133);
        tap(398,447);
        assert(u.panel==UI_PREFS && u.subtab==1);
        ui_draw(&u,&c,&m);
        for (int j=0;j<4;j++) {
            SharedAction a=tap(118+148*j,608);
            if (i==j) assert(a.type==ACT_NONE);
            else assert(a.type==ACT_SETTING && a.index==SET_READER_ROTATION && a.value==j);
        }
        const int choices[]={0,15,30,60,90,120};
        m.auto_seconds=30;
        for (int j=0;j<6;j++) {
            SharedAction a=tap(128+206*(j%3),809+88*(j/3));
            if (choices[j]==m.auto_seconds) assert(a.type==ACT_NONE);
            else assert(a.type==ACT_SETTING && a.index==SET_AUTO_SECONDS && a.value==choices[j]);
        }
        assert(u.panel==UI_PREFS && u.subtab==1);
        assert(tap(618,445).type==ACT_NONE && !u.panel);
    }
    page.bookmarked=false;
    m.opening=true;
    body_drawn=0;
    int old=images;
    strcpy(page.illustration,"chapter.png");
    page.image_w=604;
    ui_draw(&u,&c,&m);
    assert(images==old && body_drawn==0 && opening_labels==1);
    assert(tap(551,119).type==ACT_NONE);
    page.illustration[0]=0;
}

static void check_controls(void) {
    setup();
    m.ble.available=m.net.available=true;
    m.keys[0]=EV_PREV;
    m.keys[1]=EV_MENU;
    m.keys[2]=EV_NEXT;
    assert(key(EV_QUICK).type==ACT_NONE && u.panel==UI_QUICK);
    SharedAction a=tap(106,175);
    assert(a.type==ACT_NET && a.index==NET_ENABLE && a.value==1);
    a=tap(262,175);
    assert(a.type==ACT_BLE && a.index==BLE_ENABLE && a.value==1);
    m.ble.enabled=true;
    a=tap(262,175);
    assert(a.type==ACT_BLE && a.index==BLE_ENABLE && a.value==0);
    m.net.enabled=m.ble.paused=true;
    assert(tap(262,175).type==ACT_NONE && u.panel==UI_QUICK);
    m.ble.enabled=m.ble.paused=false;
    assert(tap(262,175).type==ACT_NONE && u.panel==UI_QUICK);
    for (int i=0;i<4;i++) {
        m.net.connected=i==0;
        m.net.connecting=i==1;
        m.net.scanning=i==2;
        a=tap(106,175);
        assert(a.type==ACT_NET && a.index==NET_ENABLE && !a.value);
    }
    m.net.enabled=false;
    assert(tap(419,174).type==ACT_REFRESH && !u.panel);
    m.net.available=false;
    key(EV_QUICK);
    assert(tap(106,174).type==ACT_NONE && u.panel==UI_UNAVAILABLE);
    m.net.available=true;
    key(EV_BACK);
    key(EV_QUICK);
    assert(tap(580,174).type==ACT_SLEEP && !u.panel);
    key(EV_QUICK);
    event(EV_LONG_PRESS,270,179);
    assert(u.route==UI_BLE && !u.panel);
    key(EV_BACK);
    key(EV_QUICK);
    tap(603,53);
    tap(158,821);
    assert(u.route==UI_KEYS);
    const int positions[]={452,813,646};
    const int actions[]={EV_PREV,EV_NEXT,EV_MENU,EV_BOOKMARK,EV_TOC};
    for (int i=0;i<3;i++) {
        for (int j=0;j<5;j++) {
            tap(140,positions[i]);
            assert(u.panel==UI_KEY_CHOICE);
            a=tap(130,724+j*99);
            assert(a.type==ACT_KEY && a.index==i && a.value==actions[j] && !u.panel);
        }
    }
    assert(tap(138,572).type==ACT_NONE && !u.panel);
    a=tap(140,1150);
    assert(a.type==ACT_KEY && a.index==3);
    tap(471,1167);
    assert(u.route==UI_KEYS_TEST && u.page==1);
    assert(key(EV_NEXT).type==ACT_NONE && u.page==2);
    assert(key(EV_BOOKMARK).type==ACT_NONE && u.tab==4);
    assert(key(EV_PREV).type==ACT_NONE && u.page==1);
    assert(key(EV_TOC).type==ACT_NONE && u.selected==EV_TOC);
    key(EV_BACK);
    key(EV_BACK);
    tap(138,1143);
    assert(tap(170,545).type==ACT_STORAGE && u.route==UI_STORAGE);
    m.sd_ready=true;
    m.sd_total=UINT64_MAX;
    m.sd_free=UINT64_MAX;
    UiCanvas c={.text=text,.fill=paint};
    ui_draw(&u,&c,&m);
    tap(418,218);
    assert(u.tab==1);
    assert(tap(606,116).type==ACT_STORAGE);
    tap(302,1154);
    assert(u.route==UI_FILES && u.tab==3);
    ui_home(&u);
    ui_open_reader(&u,&m);
    key(EV_BOOKMARK);
    assert(key(EV_MENU).type==ACT_NONE && u.panel==UI_MENU);
    key(EV_BACK);
    assert(key(EV_TOC).type==ACT_NONE && u.panel==UI_TOC);
    key(EV_BACK);
    key(EV_QUICK);
    tap(610,55);
    tap(101,735);
    assert(u.route==UI_DISPLAY);
    assert(key(EV_HOME).type==ACT_CLOSE_BOOK && u.route==UI_HOME);
}

static void check_wifi(void) {
    setup();
    UiCanvas c={.text=text,.fill=paint};
    m.net.available=true;
    key(EV_QUICK);
    event(EV_LONG_PRESS,110,173);
    assert(u.route==UI_WIFI);
    SharedAction a=tap(570,214);
    assert(a.type==ACT_NET && a.index==NET_ENABLE && a.value==1);
    m.net.enabled=true;
    a=tap(612,114);
    assert(a.type==ACT_NET && a.index==NET_SCAN);
    m.net.count=NET_AP_LIMIT;
    for (int i=0;i<m.net.count;i++) {
        NetAP *ap=&m.net.ap[i];
        snprintf(ap->ssid,sizeof ap->ssid,"Room %d",i);
        ap->secured=i!=1;
        ap->supported=true;
    }
    ui_draw(&u,&c,&m);
    key(EV_NEXT);
    assert(u.page==1);
    key(EV_PREV);
    strcpy(m.net.ap[0].ssid,"Room X");
    assert(tap(142,386).type==ACT_NONE && u.route==UI_WIFI); // Results changed under finger.
    ui_draw(&u,&c,&m);
    tap(135,385);
    assert(u.route==UI_WIFI_JOIN && !u.manual && !strcmp(u.ssid,"Room X"));
    assert(tap(510,669).type==ACT_NONE && !u.visible);
    tap(31,884);  // q
    tap(31,1055);
    tap(31,884);  // Q
    tap(31,1148);
    tap(31,884);  // !
    tap(36,1055);
    tap(31,884);  // ~
    assert(!strcmp(u.pass,"qQ!~"));
    for (int i=0;i<70;i++) tap(31,777);
    assert(strlen(u.pass)==63);
    tap(615,390);
    assert(u.visible);
    tap(598,537);
    a=tap(510,654);
    assert(!u.visible && a.type==ACT_NET && a.index==NET_CONNECT && !a.value);
    assert(!strcmp(a.ssid,"Room X") && !strcmp(a.text,u.pass));
    m.net.connecting=true;
    a=tap(337,1152);
    assert(a.type==ACT_NET && a.index==NET_DISCONNECT);
    m.net.connecting=false;
    key(EV_BACK);
    for (size_t i=0;i<sizeof u.pass;i++) assert(!u.pass[i]);
    tap(155,478);
    assert(u.panel==UI_NET_OPEN);
    a=tap(485,1135);
    assert(a.type==ACT_NET && a.index==NET_CONNECT && a.value==NET_OPEN && !*a.text);
    m.net.connected=true;
    strcpy(m.net.ssid,"Room 1");
    assert(ui_wifi_connected(&u,&m) && u.route==UI_WIFI);
    m.net.ap[1].saved=true;
    ui_draw(&u,&c,&m);
    tap(145,388);
    assert(u.route==UI_WIFI_INFO && tap(154,1148).type==ACT_NONE && u.panel==UI_NET_FORGET);
    a=tap(456,1125);
    assert(a.type==ACT_NET && a.index==NET_FORGET && !strcmp(a.ssid,m.net.ssid));
    m.net.connected=false;
    m.net.count=0;
    ui_draw(&u,&c,&m);
    tap(353,1161);
    assert(u.manual && u.route==UI_WIFI_JOIN);
    for (int i=0;i<35;i++) tap(31,777);
    assert(strlen(u.ssid)==32);
    tap(590,532);
    tap(492,650);
    assert(u.panel==UI_NET_OPEN);
    key(EV_HOME);
    assert(u.route==UI_HOME && !u.panel);
}

static void check_wireless_time(void) {
    setup();
    key(EV_QUICK);
    tap(614,52);
    tap(146,577);
    assert(u.route==UI_TIME);
    m.net.available=true;
    SharedAction a=tap(490,1157);
    assert(a.type==ACT_NONE && u.panel==UI_SYNC_OFFLINE);
    a=tap(476,1141);
    assert(a.type==ACT_NET && a.index==NET_SYNC && a.value==1 && u.route==UI_WIFI);
    assert(!ui_wifi_connected(&u,&m));
    m.net.connected=true;
    assert(ui_wifi_connected(&u,&m) && u.route==UI_TIME);
    a=tap(597,962);
    assert(a.type==ACT_NET && a.index==NET_AUTO && a.value);
    m.net.syncing=true;
    a=tap(499,1153);
    assert(a.type==ACT_NET && a.index==NET_SYNC && !a.value);
    m.net.syncing=false;
    tap(240,585);
    date_digits("202402291123");
    tap(90,308);
    tap(594,430);
    assert(!strcmp(u.edit,"202502281123"));
    tap(238,420);
    tap(494,438);
    a=tap(507,1154);
    assert(a.type==ACT_SETTING && a.index==SET_DATE && !strcmp(a.text,"202502281122"));
    key(EV_BACK);
    tap(122,485);
    m.ble=(BleView){.available=true,.enabled=true,.count=2,.devices={"A","B"}};
    assert(u.route==UI_BLE);
    a=tap(330,1157);
    assert(a.type==ACT_BLE && a.index==BLE_SCAN && a.value);
    tap(153,375);
    assert(u.panel==UI_PAIR);
    strcpy(m.ble.devices[0],"X");
    assert(tap(415,1124).type==ACT_NONE && u.panel==UI_PAIR);
    key(EV_BACK);
    tap(133,461);
    a=tap(470,1124);
    assert(a.type==ACT_BLE && a.index==BLE_PAIR && a.value==1);
    m.ble.paired=m.ble.connected=true;
    strcpy(m.ble.peer,"B");
    a=tap(177,543);
    assert(a.type==ACT_BLE && a.index==BLE_LEARN && a.value==1);
    m.ble.learning=1;
    m.ble.conflict=true;
    a=tap(475,1134);
    assert(a.type==ACT_BLE && a.index==BLE_SWAP);
    m.ble.conflict=false;
    a=key(EV_BACK);
    assert(a.type==ACT_BLE && a.index==BLE_LEARN && !a.value && u.route==UI_BLE);
    m.ble.learning=0;
    a=tap(477,1163);
    assert(a.type==ACT_BLE && a.index==BLE_TEST && a.value);
    m.ble.testing=true;
    a=key(EV_BACK);
    assert(a.index==BLE_TEST && !a.value);
    m.ble.testing=false;
    tap(137,382);
    assert(u.tab==1);
    tap(175,1164);
    assert(u.panel==UI_UNPAIR);
    a=tap(480,1128);
    assert(a.type==ACT_BLE && a.index==BLE_FORGET);
}

static void check_first_boot(void) {
    setup();
    u.route=UI_WELCOME;
    m.onboarding=true;
    assert(tap(150,1152).type==ACT_WELCOME);
    assert(tap(463,1153).type==ACT_STORAGE && u.route==UI_GET_FONT);
    assert(tap(459,1164).type==ACT_STORAGE);
    m.sd_ready=true;
    m.sd_free=16999999;
    assert(tap(459,1164).type==ACT_STORAGE);
    m.font_present=true;
    SharedAction a=tap(460,1154);
    assert(a.type==ACT_DOWNLOAD && a.value==2 && u.route==UI_GET_FONT);
    m.font_present=false;
    m.sd_free=17000000;
    a=tap(460,1154);
    assert(a.type==ACT_DOWNLOAD && a.value==1 && u.route==UI_WIFI);
    m.font_state=FONT_WIFI;
    m.net.connected=true;
    assert(ui_wifi_connected(&u,&m) && u.route==UI_GET_FONT);
    const int modes[]={FONT_SYNC,FONT_DOWNLOADING,FONT_VERIFY,FONT_CANCEL};
    for (int i=0;i<4;i++) {
        m.font_state=modes[i];
        assert(key(EV_HOME).type==ACT_NONE && u.route==UI_GET_FONT);
        assert(key(EV_SWIPE_RIGHT).type==ACT_NONE && u.route==UI_GET_FONT);
        assert(key(EV_BACK).type==ACT_NONE && u.route==UI_GET_FONT);
        a=tap(346,1152);
        assert(a.type==(m.font_state==FONT_CANCEL ? ACT_NONE : ACT_DOWNLOAD) && !a.value);
    }
    m.font_state=FONT_INSTALLED;
    a=tap(480,1153);
    assert(a.type==ACT_DOWNLOAD && a.value==3);
    assert(tap(184,1153).type==ACT_WELCOME);
    m.onboarding=false;
    ui_home(&u);
    u.route=UI_FONTS;
    assert(tap(538,114).type==ACT_STORAGE && u.route==UI_GET_FONT);
    tap(160,1149);
    assert(u.route==UI_FONTS);
}

static void check_organization(void) {
    setup();
    for (int i=0;i<m.book_count;i++) {
        books[i].internal=false;
        books[i].path="/sdcard/books/C/other.txt";
    }
    books[0].path="/sdcard/books/A/first.txt";
    books[1].path="/sdcard/books/B/second.txt";
    books[2].path="/sdcard/books/A/third.txt";
    tap(120,1096);
    tap(608,1166);
    tap(133,823);
    assert(u.panel==UI_FOLDERS);
    tap(168,855);
    assert(!u.panel && u.folder==1 && u.tab==2);
    assert(tap(359,411).index==2);
    tap(262,279);
    tap(138,764);
    assert(!u.folder);
    tap(129,206);
    tap(611,1167);
    tap(133,930);
    tap(135,418);
    tap(451,118);
    assert(u.page==1);
    tap(137,396);
    assert(ui_marked(&u,0) && ui_marked(&u,9));
    assert(tap(426,1151).type==ACT_NONE && u.panel==UI_HIDE);
    m.catalog_revision++;
    assert(tap(478,1129).type==ACT_NONE);
    m.catalog_revision--;
    SharedAction a=tap(478,1129);
    assert(a.type==ACT_SHELF && a.index==-1 && a.value==1);
    books[0].hidden=books[9].hidden=true;
    ui_clear_selection(&u);
    assert(ui_home_book(&m)==1);
    tap(609,1165);
    tap(143,1037);
    assert(u.panel==UI_HIDDEN);
    a=tap(143,818);
    assert(a.type==ACT_SHELF && !a.index && a.value==1);
    books[0].hidden=false;
    assert(ui_home_book(&m)==0);
}

int main(void) {
    check_controls();
    check_wifi();
    check_wireless_time();
    check_first_boot();
    check_organization();
    check_shelf();
    check_reader();
    check_apps();
    check_return_property();
    check_search();
    check_pending_book();
    check_statistics();
    check_font_targets();
    check_import_targets();
    check_embedded_font();
    check_backup();
    check_usb();
    check_unavailable();
    check_font();
    check_settings();
    check_manager();
    check_cover_picker();
    check_cover_mode();
    check_artwork();
    check_captions();
    check_reading_weight();
    check_running_titles();
    check_rotations();
    check_displayed_order();
    check_shelf_sheets();
    check_damage();
    explore();
    check_repeated_input();
    puts("UI controls, return paths, 40,000 state transitions and 1,024-book permutation passed.");
    return 0;
}
