#include "view.h"

bool ui_marked(const Ui *u, int i) {
    return (unsigned)i<UI_MAX_BOOKS && (u->selection[i/8]&(1u<<(i%8)))!=0;
}

void ui_clear_selection(Ui *u) {
    memset(u->selection,0,sizeof u->selection);
    u->selecting=false;
}

void toggle_selection(Ui *u, int i) {
    if ((unsigned)i<UI_MAX_BOOKS) u->selection[i/8]^=1u<<(i%8);
}

int selected_count(const Ui *u, int total, int *single) {
    int count=0;
    if (single) *single=-1;
    for (int i=0;i<min_i(total,UI_MAX_BOOKS);i++) {
        if (!ui_marked(u,i)) continue;
        if (single) *single=i;
        count++;
    }
    return count;
}

void checkbox(View *v, int x, int y, bool checked) {
    if (checked) {
        round_box(v,x-19,y-19,38,38,19,1);
        for (int i=0;i<8;i++) fill(v,x-10+i,y+i,3,3,15);
        for (int i=0;i<15;i++) fill(v,x-3+i,y+7-i,3,3,15);
    } else outline(v,x-19,y-19,38,38,19,9);
}

static void enter(Ui *u, UiRoute route) {
    if (u->depth>=UI_DEPTH) return;
    u->stack[u->depth++]=(UiHistory){u->route,u->panel,u->tab,u->page,
                                      u->subtab,u->sheet_page,u->selected};
    u->route=route;
    u->list_drawn=false;
    u->panel=UI_CLOSED;
    u->page=u->tab=u->subtab=u->sheet_page=0;
    u->arrange=u->selected=u->shown_count=-1;
    u->dirty=(UiDirty){0,0,W,H};
}

bool ui_open_wifi(Ui *u) {
    if (u->depth>=UI_DEPTH-1 || u->route==UI_WIFI_JOIN || u->route==UI_WIFI_INFO) return false;
    network_clear(u);
    u->panel=UI_CLOSED;
    if (u->route!=UI_WIFI) {
        enter(u,UI_WIFI);
        u->wifi_return=true;
    }
    return true;
}

void ui_home(Ui *u) {
    u->wifi_return=false;
    network_clear(u);
    ui_clear_selection(u);
    u->depth=0;
    enter(u,UI_HOME);
    u->depth=0;
}

void ui_init(Ui *u) {
    *u=(Ui){0};
    for (int i=0;i<6;i++) u->app_order[i]=i;
    ui_home(u);
}

bool ui_open_file(Ui *u, const SharedModel *m, const char *path) {
    if (!path || !*path || u->depth>=UI_DEPTH) return false;
    for (int i=0;i<m->gallery_count;i++) {
        if (!strcmp(path,str(m->gallery[i].path))) {
            enter(u,UI_PHOTO);
            u->page=i;
            return true;
        }
    }
    for (int i=0;i<m->font_count;i++) {
        if (!strcmp(path,str(m->fonts[i].path))) {
            enter(u,UI_FONTS);
            u->page=i/3;
            u->selected=i;
            return true;
        }
    }
    return false;
}

void ui_restore_files(Ui *u) {
    ui_home(u);
    enter(u,UI_FILES);
    u->tab=3;
}

void ui_open_reader(Ui *u, const SharedModel *m) {
    if (!m || !m->page || u->route==UI_READER) return;
    if (u->panel==UI_DETAILS) u->panel=UI_CLOSED;
    enter(u,UI_READER);
}

UiDirty ui_dirty(const Ui *u) { return u->dirty; }

void damage(View *v, int y) {
    UiDirty *d=&v->u->dirty;
    if (!d->h || y<d->y) *d=(UiDirty){0,y,W,H-y};
}

void emit(View *v, SharedActionType kind, int index, int value) {
    v->action=(SharedAction){.type=kind,.index=index,.value=value};
    damage(v,0);
}

void push(View *v, UiRoute route) {
    enter(v->u,route);
    if (route==UI_TRANSFER || route==UI_IMPORT) ui_clear_selection(v->u);
    if (route==UI_SHELF) {
        bool reading=false;
        for (int i=0;i<v->m->book_count;i++)
            if (v->m->books[i].timestamp && !v->m->books[i].finished && !v->m->books[i].hidden) reading=true;
        if (!reading) v->u->tab=2;
    } else if (route==UI_SEARCH) v->u->query[0]=0;
    else if (route==UI_FONTS)
        v->u->page=bound(v->m->active_font_index,0,v->m->font_count-1)/3;
    else if (route==UI_TRANSFER) v->u->tab=1;
}

int panel_top(UiPanel p) {
    switch (p) {
    case UI_MENU: return 788;
    case UI_TOC: return 199;
    case UI_STYLE: return 380;
    case UI_PREFS: return 364;
    case UI_INFO: return 278;
    case UI_ORDER: return 463;
    case UI_MANAGE: return 661;
    case UI_KEY_CHOICE: return 552;
    case UI_FOLDERS: case UI_HIDDEN: return 610;
    case UI_QUICK: return 0;
    case UI_DETAILS: return 542;
    case UI_FILE_ACTION: return 553;
    case UI_FILE_TOOLS: return 650;
    case UI_IMPORT_TARGET: return 614;
    case UI_APPLY_FONT: return 822;
    case UI_SLEEP_CHOICE: return 652;
    case UI_REFRESH_CHOICE: return 652;
    case UI_CLOSED: return H;
    default: return 844;
    }
}

void panel(View *v, UiPanel p) {
    Ui *u=v->u;
    int y=min_i(panel_top(p),panel_top(u->panel));
    // A sheet hides any line it would slice through, including its ascenders.
    if (u->route==UI_READER && v->m->page) {
        const RdPage *page=v->m->page;
        if (v->m->reader_rotation) y=0;
        for (int i=0;i<page->line_count && i<RD_LINES;i++) {
            const RdLine *line=page->lines+i;
            if (line->y+line->font_px+3>=y) {
                y=min_i(y,max_i(0,line->y-3));
                break;
            }
        }
    }
    damage(v,y);
    u->panel=p;
    u->list_drawn=false;
    if (p!=UI_DELETE_MARK) {
        u->subtab=0;
        u->sheet_page=0;
    }
    if (p==UI_TOC && v->m->page) u->sheet_page=(int)v->m->page->chapter_index/6;
}

void back(View *v) {
    Ui *u=v->u;
    if (u->route==UI_COVERS && u->cover_sources) {
        u->cover_sources=false;
        damage(v,158);
        return;
    }
    if (u->panel==UI_REFRESH_CHOICE && u->route==UI_READER) {
        panel(v,UI_PREFS);
        return;
    }
    if (u->panel==UI_DELETE_MARK) {
        u->panel=UI_TOC;
        damage(v,108);
        return;
    }
    if (u->panel!=UI_CLOSED) {
        panel(v,UI_CLOSED);
        return;
    }
    if (wireless_back(v)) return;
    if (u->route==UI_WIFI) u->wifi_return=false;
    if (u->route==UI_SHELF && u->selecting) {
        ui_clear_selection(u);
        damage(v,75);
        return;
    }
    if (u->route==UI_FILES && *str(v->m->clipboard)) {
        emit(v,ACT_PASTE,0,0);
        return;
    }
    if (u->arrange>=0) {
        u->arrange=-1;
        damage(v,75);
        return;
    }
    if (!u->depth) return;
    if (u->route==UI_TRANSFER || u->route==UI_IMPORT) ui_clear_selection(u);
    if (u->route==UI_READER) emit(v,ACT_CLOSE_BOOK,0,0);
    if ((u->route==UI_TRANSFER || u->route==UI_IMPORT) && v->m->transferring)
        emit(v,ACT_TRANSFER,v->m->transfer_mode,0);
    UiHistory state=u->stack[--u->depth];
    u->route=state.route;
    u->list_drawn=false;
    u->panel=state.panel;
    u->tab=state.tab;
    u->page=state.page;
    u->subtab=state.subtab;
    u->sheet_page=state.sheet_page;
    u->selected=state.selected;
    u->shown_count=-1;
    if (u->route==UI_SHELF) restore_shelf_page(v);
    damage(v,0);
}

bool stable_list(View *v, unsigned hash) {
    Ui *u=v->u;
    if (v->c) {
        u->list_drawn=true;
        u->shown_list=hash;
    } else if (u->list_drawn && u->shown_list!=hash) {
        damage(v,0);
        return false;
    }
    return true;
}

int direction(View *v) {
    if (v->c) return 0;
    switch (v->e.type) {
    case EV_NEXT: case EV_SWIPE_LEFT: case EV_SWIPE_UP: return 1;
    case EV_PREV: case EV_SWIPE_RIGHT: case EV_SWIPE_DOWN: return -1;
    default: return 0;
    }
}

void flip(View *v, int *page, int step, int count, int y) {
    if (!step || v->c) return;
    int dest=bound(*page+step,0,count-1);
    if (dest!=*page) {
        *page=dest;
        damage(v,y);
    }
}

static void view(View *v) {
    Ui *u=v->u;
    if (v->c || !u->panel) {
        switch (u->route) {
        case UI_HOME: case UI_DESK: case UI_APPS: shell(v); break;
        case UI_SHELF: case UI_SEARCH: shelf(v); break;
        case UI_READER: reading(v); break;
        case UI_COVERS: cover_picker(v); break;
        case UI_WIFI: case UI_WIFI_JOIN: case UI_WIFI_INFO: case UI_BLE: wireless(v); break;
        case UI_TIME: case UI_KEYS: case UI_KEYS_TEST: case UI_STORAGE: controls(v); break;
        case UI_WELCOME: case UI_GET_FONT: onboarding(v); break;
        default: apps(v); break;
        }
        if (!v->c) return; // Never pass the same tap to a new sheet.
    }
    if (!u->panel) return;
    if (u->panel==UI_QUICK) {
        control_panel(v);
        return;
    }
    int top=panel_top(u->panel);
    if (tap(v,0,0,W,top) || tap(v,0,top,W,44) ||
        ((u->route!=UI_READER || u->panel==UI_DELETE_MARK || u->panel==UI_REFRESH_CHOICE)
         && tap(v,564,top,120,120))) {
        back(v);
        return;
    }
    switch (u->panel) {
    case UI_MENU: case UI_TOC: case UI_STYLE: case UI_PREFS: case UI_INFO:
    case UI_DELETE_MARK:
        reading_panel(v);
        break;
    case UI_APPLY_FONT: case UI_IMPORT_TARGET: case UI_USB_CONFIRM:
    case UI_FILE_ACTION: case UI_FILE_TOOLS: case UI_RESTORE: case UI_TRASH: case UI_NAME_LIMIT:
        file_panel(v);
        break;
    case UI_COVER_REPLACE: case UI_COVER_RESET:
        cover_panel(v);
        break;
    case UI_DETAILS: case UI_MANAGE: case UI_ORDER: case UI_CLEAR:
    case UI_BATCH_CLEAR: case UI_BOOK_TRASH: case UI_FOLDERS: case UI_HIDDEN: case UI_HIDE:
        shelf_panel(v);
        break;
    case UI_KEY_CHOICE: case UI_SYNC_OFFLINE: control_panel(v); break;
    case UI_NET_OPEN: case UI_NET_FORGET: case UI_PAIR: case UI_UNPAIR: wireless_panel(v); break;
    default: settings_panel(v); break;
    }
}

SharedAction ui_handle(Ui *u, const SharedModel *m, SharedEvent e) {
    View v={.u=u,.m=m,.e=e,.landscape=wide_body(u,m)};
    int w=v.landscape ? H : W, h=v.landscape ? W : H;
    u->dirty=(UiDirty){0};
    if (m->opening || m->file_busy || m->usb_active) return v.action;
    if (u->route==UI_GET_FONT || u->route==UI_WELCOME) {
        bool waiting=m->font_state==FONT_SYNC || m->font_state==FONT_DOWNLOADING ||
            m->font_state==FONT_VERIFY || m->font_state==FONT_CANCEL || m->font_state==FONT_WIFI;
        if ((waiting && e.type!=EV_TAP) || e.type==EV_QUICK) return v.action;
        if (e.type==EV_HOME && (m->onboarding || u->route==UI_WELCOME)) {
            emit(&v,ACT_WELCOME,0,1);
            return v.action;
        }
    }
    if (e.type==EV_HOME) {
        bool reading=u->route==UI_READER;
        for (int i=0;i<u->depth;i++) reading|=u->stack[i].route==UI_READER;
        if (reading) emit(&v,ACT_CLOSE_BOOK,0,0);
        if ((u->route==UI_TRANSFER || u->route==UI_IMPORT) && m->transferring)
            emit(&v,ACT_TRANSFER,m->transfer_mode,0);
        if (u->route!=UI_HOME || u->panel) ui_home(u);
    } else if (e.type==EV_QUICK) {
        if (!u->wifi_return && !u->panel && !u->selecting && !m->onboarding && !m->transferring && u->route!=UI_WIFI_JOIN &&
            u->route!=UI_EDIT && u->route!=UI_BLE && u->route!=UI_KEYS_TEST)
            panel(&v,UI_QUICK);
    } else if (e.type==EV_RECENT) emit(&v,ACT_REFRESH,0,0);
    else if (e.type==EV_BACK) back(&v);
    else if (e.type<=EV_LONG_PRESS && *str(m->notice) && inside(&v,(w-620)/2,h-231,620,82)) return v.action;
    else if (e.type==EV_SWIPE_RIGHT && e.x<24 && u->route!=UI_READER && !u->panel)
        back(&v);
    else if (e.type>EV_LONG_PRESS || inside(&v,0,0,w,h)) view(&v);
    return v.action;
}

void ui_draw(Ui *u, const UiCanvas *c, const SharedModel *m) {
    if (m->usb_active) {
        ui_usb(c,m);
        return;
    }
    View v={.u=u,.m=m,.c=c,.landscape=wide_body(u,m)};
    int w=v.landscape ? H : W, h=v.landscape ? W : H;
    fill(&v,0,0,w,h,15);
    if (m->opening) {
        label(&v,40,549,604,36,C,"正在打开图书");
        label(&v,40,627,604,27,M|C,"按返回或首页键取消");
        return;
    }
    view(&v);
    if (m->file_busy) {
        round_box(&v,32,985,620,82,28,1);
        label(&v,60,1011,564,28,C|UI_WHITE,"处理中，按返回可取消");
    } else if (*str(m->notice)) {
        round_box(&v,(w-620)/2,h-231,620,82,28,1);
        label(&v,(w-564)/2,h-205,564,28,C|UI_WHITE,m->notice);
    }
}

static void dots(View *v, int selected) {
    for (int i=0;i<3;i++) {
        int width=i==selected ? 27 : 11;
        round_box(v,300+i*42-width/2,1168,width,11,6,i==selected ? 1 : 12);
    }
}

static const char *const weekdays[]={"一","二","三","四","五","六","日"};

static void statistics(View *v) {
    const SharedModel *m=v->m;
    int peak=60, sum=0, seconds[7], day=bound(m->weekday,0,6);
    char today[20], week[20], streak[20];
    for (int i=0;i<7;i++) {
        seconds[i]=reading_seconds(m,i);
        peak=max_i(peak,seconds[i]);
        sum+=seconds[i];
    }
    label(v,40,689,400,33,0,"阅读统计");
    if (!sum) {
        label(v,40,868,604,26,M|C,"本周暂无阅读记录");
        return;
    }
    snprintf(today,sizeof today,"%d",seconds[day]/60);
    if (sum<3600) snprintf(week,sizeof week,"%d",sum/60);
    else snprintf(week,sizeof week,"%d.%d",sum/3600,sum/360%10);
    snprintf(streak,sizeof streak,"%d",m->streak_days);
    const char *titles[]={"今日","本周","连续"};
    const char *values[]={seconds[day]>0 && seconds[day]<60 ? "<1" : today,
                          sum<60 ? "<1" : week,streak};
    const char *units[]={"分钟",sum<3600 ? "分钟" : "小时","天"};
    for (int i=0;i<3;i++) {
        int x=40+i*228;
        const char *s=values[i];
        int size=strlen(s)>3 ? 41 : 53;
        label(v,x,757,145,26,M,titles[i]);
        label(v,x,848-size,145,size,0,s);
        label(v,x+min_i(104,(int)strlen(s)*size*3/5)+8,822,62,25,M,units[i]);
    }
    for (int i=0;i<7;i++) {
        int height=seconds[i] ? max_i(1,94*seconds[i]/peak) : 0;
        int x=66+i*86;
        round_box(v,x,981-height,35,height,5,i==day ? 1 : 10);
        label(v,x-6,998,47,24,C|(i==day ? 0 : M),weekdays[i]);
    }
}

int ui_home_book(const SharedModel *m) {
    int latest=-1;
    for (int i=0;i<m->book_count;i++)
        if (m->books[i].timestamp>0 && !m->books[i].finished && !m->books[i].hidden &&
            (latest<0 || m->books[i].timestamp>m->books[latest].timestamp)) latest=i;
    if (latest>=0 || !m->history_pending) return latest;
    int n=m->pending_book_plus_one;
    if (n<=0 || n>m->book_count) return -1;
    const char *path=str(m->books[n-1].path);
    return m->books[n-1].hidden || m->books[n-1].finished || !*path || path[strlen(path)-1]=='/' ? -1 : n-1;
}

static void home(View *v, bool desk) {
    const SharedModel *m=v->m;
    char t[60];
    status(v,true);
    clock_text(m,t);
    if (desk) label(v,40,248,604,290,UI_CLOCK|C,t);
    else label(v,33,98,300,164,UI_CLOCK,t);
    if (m->year>0)
        snprintf(t,sizeof t,"%d月%d日 星期%s",m->month,m->day,weekdays[bound(m->weekday,0,6)]);
    else strcpy(t,"日期与时间未设置");
    label(v,desk ? 40 : 332,desk ? 598 : (m->year ? 146 : 164),
          desk ? 604 : 312,30,desk ? C : R,t);
    label(v,desk ? 40 : 332,desk ? 664 : 197,desk ? 604 : 312,25,M|(desk ? C : R),m->lunar);
    if (desk) {
        if (*str(m->image) && v->c && v->c->image)
            v->c->image(v->c->ctx,0,790,W,H-790,m->image);
        else coastline(v);
        label(v,40,734,604,28,C|M,m->signature);
        if (tap(v,0,0,W,H) || direction(v)) back(v);
        return;
    }
    int latest=ui_home_book(m);
    fill(v,40,292,604,2,13);
    if (latest>=0 && m->books[latest].timestamp>0) {
        const SharedBook *b=&m->books[latest];
        int p=bound(b->permille,0,1000);
        cover(v,40,342,180,256,b);
        label(v,254,345,356,44,0,b->title);
        label(v,254,406,388,27,M,b->author);
        icon(v,634,369,24,"chevron_right");
        if (m->page && m->current_book==latest)
            lines(v,254,467,390,27,0,m->page->title);
        else lines(v,254,467,390,27,0,b->last_chapter);
        progress(v,254,580,287,p);
        snprintf(t,sizeof t,"%d.%d%%",p/10,p%10);
        label(v,544,570,100,26,R,t);
    } else {
        round_box(v,40,342,180,256,8,14);
        icon(v,130,470,56,"book");
        if (latest>=0) {
            const char *path=m->books[latest].path, *slash=strrchr(path,'/');
            lines(v,254,400,390,36,0,slash ? slash+1 : path);
            label(v,254,504,390,26,M,"点按打开，核对进度  ›");
        } else {
            label(v,254,427,390,36,0,m->history_pending ? "正在校验阅读记录" : "暂无在读图书");
            label(v,254,483,390,26,M,"去书架选一本  ›");
        }
    }
    fill(v,40,646,604,2,13);
    statistics(v);
    button(v,40,1060,290,"",false);
    button(v,354,1060,290,"",false);
    icon(v,150,1096,28,"book");
    icon(v,437,1096,28,"apps");
    label(v,180,1081,120,28,0,"书架");
    label(v,466,1081,155,28,0,"全部应用");
    dots(v,0);
    if (tap(v,0,80,W,212)) push(v,UI_DESK);
    else if (tap(v,0,294,W,352)) {
        if (latest>=0) emit(v,ACT_OPEN_BOOK,latest,0);
        else push(v,UI_SHELF);
    } else if (tap(v,40,1050,290,92)) push(v,UI_SHELF);
    else if (tap(v,354,1050,290,92) || direction(v)>0) push(v,UI_APPS);
}

void shell(View *v) {
    Ui *u=v->u;
    if (u->route!=UI_APPS) {
        home(v,u->route==UI_DESK);
        return;
    }
    static const char *const titles[]={"图书","图库","文件","字体册","无线传输","设置"};
    static const char *const descriptions[]={"书架与阅读","图片与锁屏","文库与存储卡","字体预览","局域网传书","设备与网络"};
    static const char *const symbols[]={"book","gallery","files","font","wifi","settings"};
    static const UiRoute routes[]={UI_SHELF,UI_GALLERY,UI_FILES,UI_FONTS,UI_TRANSFER,UI_SETTINGS};
    static const char *const options[]={"内置应用","存储卡"};
    int count=u->tab ? v->m->app_count : 6;
    if (u->arrange<0) heading(v,"全部应用",count);
    else {
        status(v,false);
        label(v,40,96,440,42,0,"调整顺序");
        label(v,500,104,144,28,R,"取消");
    }
    int which=tabs(v,40,173,604,2,options,u->tab);
    if (tap(v,32,74,82,88) || (u->arrange>=0 && tap(v,500,75,144,88))) {
        back(v);
        return;
    }
    if (which>=0 || direction(v)) {
        if (which<0 && count>6 && u->page+direction(v)>=0) {
            flip(v,&u->page,direction(v),pages(count,6),245);
            return;
        }
        int dest=which>=0 ? which : u->tab+direction(v);
        if (dest<0) back(v);
        else if (dest<2 && dest!=u->tab) {
            u->tab=dest;
            u->page=0;
            u->arrange=-1;
            damage(v,75);
        }
        return;
    }
    for (int i=0;i<6 && u->page*6+i<count;i++) {
        int x=40+314*(i%2), y=284+(i/2)*251;
        int idx=u->tab ? u->page*6+i : u->app_order[i];
        const SharedEntry *app=u->tab ? &v->m->apps[idx] : NULL;
        if (u->arrange==i) outline(v,x+6,y+12,278,222,27,1);
        const char *symbol,*description;
        if (app) {
            const SharedAppBadge *badge=v->m->badges ? &v->m->badges[idx] : NULL;
            symbol=badge && *badge->icon ? badge->icon : "apps";
            description=badge && *badge->detail ? badge->detail : "存储卡应用";
        }
        else {
            symbol=symbols[idx];
            description=descriptions[idx];
        }
        icon(v,x+145,y+76,48,symbol);
        label(v,x+8,y+124,274,33,C,app ? app->name : titles[idx]);
        label(v,x+8,y+172,274,24,M|C,description);
        if (i<4) fill(v,x,y+250,290,1,12);
        if (app && hold(v,x,y,290,251)) {
            emit(v,ACT_APP,idx,1);
            return;
        }
        if (!u->tab && hold(v,x,y,290,251)) {
            u->arrange=i;
            damage(v,75);
            return;
        }
        if (!tap(v,x,y,290,251)) continue;
        if (app) emit(v,ACT_APP,idx,0);
        else if (u->arrange>=0) {
            int from=u->arrange, moved=u->app_order[from];
            int step=from<i ? 1 : -1;
            for (int j=from;j!=i;j+=step) u->app_order[j]=u->app_order[j+step];
            u->app_order[i]=moved;
            u->arrange=-1;
            damage(v,75);
        } else push(v,routes[idx]);
        return;
    }
    if (!count) label(v,40,650,604,30,C|M,v->m->sd_ready ? "未发现应用" : "未挂载存储卡");
    if (!u->tab) label(v,40,1076,604,25,C|M,u->arrange<0 ? "长按应用调整顺序" : "点目标位置移动应用");
    if (u->tab && count) label(v,40,1068,604,24,C|M,"长按应用管理权限");
    if (count>6) pager(v,197,&u->page,pages(count,6));
    else dots(v,1+u->tab);
}
