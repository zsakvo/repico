#include "view.h"
#include <time.h>

static const int commands[]={EV_PREV,EV_NEXT,EV_MENU,EV_BOOKMARK,EV_TOC};
static const char *const actions[]={"上一页","下一页","阅读菜单","添加或移除书签","目录"};
static const char *const key_names[]={"左键短按","中键长按","右键短按"};

static const char *command(int code) {
    for (int i=0;i<5;i++)
        if (commands[i]==code) return actions[i];
    return "未设置";
}

static void keys(View *v) {
    const int *map=v->m->keys;
    heading(v,"阅读按键",-1);
    outline(v,40,206,604,136,36,10);
    const char *names[]={"左键","中键","右键"};
    for (int i=0;i<3;i++) {
        int x=140+202*i;
        outline(v,x-(i==1 ? 36 : 56),240,i==1 ? 72 : 112,28,14,3);
        label(v,x-90,288,180,26,C|M,names[i]);
    }
    label(v,40,385,400,25,M,"短按");
    item(v,418,NULL,names[0],command(map[0]));
    label(v,40,551,240,30,0,names[1]);
    label(v,340,551,304,29,M|R,"回桌面");
    fill(v,40,615,604,1,13);
    item(v,616,NULL,names[2],command(map[2]));
    label(v,40,744,400,25,M,"长按");
    item(v,777,NULL,names[1],command(map[1]));
    label(v,40,913,604,26,M,"按键设置只在正文阅读时生效。");
    const int pos[]={418,777,616};
    for (int i=0;i<3;i++) {
        if (tap(v,40,pos[i],604,99)) {
            v->u->selected=i;
            panel(v,UI_KEY_CHOICE);
            return;
        }
    }
    if (button(v,40,1126,290,"恢复默认",false)) emit(v,ACT_KEY,3,0);
    if (button(v,354,1126,290,"试读",true)) {
        push(v,UI_KEYS_TEST);
        v->u->page=1;
    }
}

// A local sample can exercise both directions without opening or marking any book.
static void try_keys(View *v) {
    Ui *u=v->u;
    static const char *const samples[][4]={
        {"夜雨刚停，巷子里传来","一阵车铃声。店主拉开","木门，把写着今日书目","的黑板放在了门旁。"},
        {"清晨的阳光落在窗台上，","照亮一排高低不齐的书脊。","我从中抽出一本，翻到","上次折角的那一页。"},
        {"窗外的树影缓缓移动，","远处响起午钟。合上书，","我把那枚银杏叶夹在","刚刚读过的两页之间。"}
    };
    heading(v,"按键试读",-1);
    int code=v->e.type;
    if (!v->c && (code==EV_PREV || code==EV_NEXT || code==EV_MENU ||
                  code==EV_BOOKMARK || code==EV_TOC)) {
        u->selected=code;
        if (code==EV_PREV || code==EV_NEXT) u->page=bound(u->page+(code==EV_NEXT ? 1 : -1),0,2);
        if (code==EV_BOOKMARK) u->tab^=1<<u->page;
        damage(v,182);
        return;
    }
    if (u->tab&(1<<u->page)) icon(v,612,213,42,"bookmark");
    for (int i=0;i<4;i++) label(v,40,269+79*i,604,40,UI_BODY,samples[u->page][i]);
    char count[24];
    snprintf(count,sizeof count,"试读  %d / 3",u->page+1);
    label(v,40,664,604,26,M|C,count);
    fill(v,40,737,604,1,13);
    label(v,40,798,604,33,C,u->selected<0 ? "请按设备上的阅读键" : command(u->selected));
    label(v,40,887,604,26,C|M,"短按左右键或长按中键，查看对应操作。");
    label(v,40,940,604,26,C|M,"试读不会改变图书进度和书签。");
    if (button(v,197,1126,290,"结束试读",false)) back(v);
}

static void time_settings(View *v) {
    const SharedModel *m=v->m;
    const NetView *n=&m->net;
    char clock[8],date[60],line[104];
    static const char *const days[]={"一","二","三","四","五","六","日"};
    heading(v,"日期与时间",-1);
    clock_text(m,clock);
    label(v,34,184,610,164,UI_CLOCK,clock);
    if (m->year) {
        snprintf(date,sizeof date,"%d年%d月%d日",m->year,m->month,m->day);
        snprintf(line,sizeof line,"星期%s   %.72s",days[bound(m->weekday,0,6)],str(m->lunar));
    } else {
        strcpy(date,"未设置");
        strcpy(line,"日期与时间未设置");
    }
    label(v,40,378,604,30,0,line);
    fill(v,40,451,604,2,13);
    label(v,40,504,604,25,M,"本地时间");
    item(v,541,"calendar","日期",date);
    item(v,640,"clock","时间",clock);
    label(v,40,773,300,30,0,"时区");
    label(v,334,773,310,29,R|M,"UTC+8");
    label(v,40,870,604,25,M,"网络校时");
    label(v,40,943,446,30,0,"联网自动同步");
    toggle(v,934,n->auto_sync);
    if (n->last_sync>0 && n->last_sync<4102444800LL) {
        time_t t=(time_t)(n->last_sync+8*3600);
        struct tm *parts=gmtime(&t);
        if (parts && strftime(date,sizeof date,"上次同步   %Y年%m月%d日 %H:%M",parts))
            label(v,40,1012,604,24,M,date);
    }
    const char *state=n->syncing ? "正在获取网络时间…" : *n->error ? n->error :
        !n->available ? "网络校时暂不可用" : !n->connected ? "连接 Wi-Fi 后可同步" : "";
    label(v,40,1061,604,25,M,state);
    bool manual=!n->syncing && button(v,40,1126,290,"手动设置",false);
    if (!n->syncing && (manual || tap(v,40,541,604,198))) {
        begin_date(v);
        if (!manual && v->e.y>=640 && *v->u->edit) v->u->selected=8;
    } else if (tap(v,40,907,604,90)) {
        if (!n->available) panel(v,UI_UNAVAILABLE);
        else emit(v,ACT_NET,NET_AUTO,!n->auto_sync);
    } else if (button(v,354,1126,290,n->syncing ? "取消同步" : *n->error ? "重试" : "立即同步",true)) {
        if (!n->available) panel(v,UI_UNAVAILABLE);
        else if (!n->connected && !n->syncing) panel(v,UI_SYNC_OFFLINE);
        else emit(v,ACT_NET,NET_SYNC,!n->syncing);
    }
}

static void quantity(char *text, size_t capacity, uint64_t bytes) {
    if (bytes>=1000000000) snprintf(text,capacity,"%.1f GB",(double)bytes/1e9);
    else if (bytes>=1000000) snprintf(text,capacity,"%.1f MB",(double)bytes/1e6);
    else if (bytes>=1000) snprintf(text,capacity,"%.1f KB",(double)bytes/1e3);
    else snprintf(text,capacity,"%u B",(unsigned)bytes);
}

static void volume(View *v, bool internal) {
    const SharedModel *m=v->m;
    uint64_t total=internal ? m->flash_total : m->sd_total;
    uint64_t free_bytes=internal ? m->flash_free : m->sd_free;
    bool ready=internal ? m->internal_ready : m->sd_ready;
    char value[64];
    label(v,40,300,242,31,0,internal ? "内置存储" : "TF 卡");
    if (!ready || !total || free_bytes>total) {
        label(v,40,546,604,31,C,!ready ? "未挂载" : "容量未知");
        return;
    }
    quantity(value,sizeof value,total);
    label(v,279,302,362,29,R,value);

    // Clock glyphs are vertically centered. Draw the decimal point on the baseline.
    quantity(value,sizeof value,free_bytes);
    char *unit=strchr(value,' ');
    *unit++=0;
    int x=36, px=min_i(144,744/(int)strlen(value));
    for (const char *p=value;*p;p++) {
        if (*p=='.') {
            round_box(v,x+4,475-px/20,12,12,6,1);
            x+=20;
        } else {
            label(v,x,482-9*px/10,px/2,px,UI_CLOCK,(char[]){*p,0});
            x+=px/2;
        }
    }
    char suffix[24];
    snprintf(suffix,sizeof suffix,"%s 可用",unit);
    label(v,x+12,446,630-x,30,0,suffix);
    progress(v,40,530,604,(int)(1000.0*(total-free_bytes)/total));
    label(v,40,569,103,26,M,"已用");
    quantity(value,sizeof value,total-free_bytes);
    label(v,113,569,510,26,M,value);
    uint64_t sizes[3]={0};
    for (int i=0;i<m->book_count;i++)
        if (m->books[i].internal==internal) sizes[0]+=m->books[i].size;
    for (int i=0;i<m->gallery_count;i++)
        if (m->gallery[i].internal==internal) sizes[1]+=m->gallery[i].size;
    for (int i=0;i<m->font_count;i++)
        if (m->fonts[i].internal==internal) sizes[2]+=m->fonts[i].size;
    label(v,40,666,604,25,M,"已索引文件占用空间");
    const char *titles[]={"图书","图片与封面","字体"};
    for (int i=0;i<3;i++) {
        int y=714+104*i;
        label(v,40,y+35,316,30,0,titles[i]);
        quantity(value,sizeof value,sizes[i]);
        label(v,360,y+35,284,29,M|R,value);
        fill(v,40,y+103,604,1,13);
    }
}

static void storage(View *v) {
    Ui *u=v->u;
    heading(v,"存储空间",-1);
    outline(v,580,85,64,64,32,11);
    icon(v,612,117,32,"refresh");
    const char *devices[]={"TF 卡","内置存储"};
    int which=tabs(v,40,177,604,2,devices,u->tab);
    if (which>=0) {
        u->tab=which;
        damage(v,177);
    }
    volume(v,u->tab);
    if (tap(v,564,72,112,94)) emit(v,ACT_STORAGE,0,0);
    if (button(v,197,1126,290,"浏览文件",false)) {
        push(v,UI_FILES);
        u->tab=3;
    }
}

static void quick(View *v) {
    const SharedModel *m=v->m;
    const char *names[]={"Wi-Fi","蓝牙","全刷","锁屏"};
    const char *icons[]={"wifi","bluetooth","refresh","lock"};
    round_box(v,0,-48,W,456,46,8);
    round_box(v,0,-48,W,454,46,15);
    char clock[8],date[50];
    clock_text(m,clock);
    label(v,40,40,100,24,0,clock);
    if (m->year) {
        snprintf(date,sizeof date,"%d月%d日",m->month,m->day);
        label(v,150,40,380,25,0,date);
    }
    icon(v,612,55,36,"settings");
    if (tap(v,560,10,114,88)) {
        panel(v,UI_CLOSED);
        if (v->u->route!=UI_SETTINGS) push(v,UI_SETTINGS);
        return;
    }
    for (int i=0;i<4;i++) {
        int x=106+157*i;
        bool available=i==0 ? m->net.available : i==1 ? m->ble.available : true;
        bool paused=i==1 && (m->ble.paused || m->net.enabled);
        bool muted=!available || paused;
        bool on=!muted && ((i==0 && m->net.enabled) || (i==1 && m->ble.enabled));
        round_box(v,x-67,114,134,162,38,on ? 0 : muted ? 14 : 13);
        icon_ink(v,x,166,48,icons[i],on ? 15 : muted ? 6 : 0);
        label(v,x-65,216,130,27,C|(on ? UI_WHITE : muted ? M : 0),names[i]);
        if (muted) {
            const char *hint=!available ? "不可用" : m->ble.enabled ? "已暂停" : "先关 Wi-Fi";
            label(v,x-74,282,148,21,C|M,hint);
        }
        if (i<2 && hold(v,x-74,106,148,200)) {
            panel(v,UI_CLOSED);
            UiRoute dest=i ? UI_BLE : UI_WIFI;
            if (v->u->route!=dest) push(v,dest);
            return;
        }
        if (!tap(v,x-74,106,148,200)) continue;
        if (!available) panel(v,UI_UNAVAILABLE);
        else if (paused) return;
        else if (i==0) emit(v,ACT_NET,NET_ENABLE,!on);
        else if (i==1) emit(v,ACT_BLE,BLE_ENABLE,!on);
        else {
            panel(v,UI_CLOSED);
            emit(v,i==2 ? ACT_REFRESH : ACT_SLEEP,0,0);
        }
        return;
    }
    label(v,40,323,604,24,C|M,"长按 Wi-Fi 或蓝牙进入设置");
    round_box(v,297,375,90,7,3,9);
    if (tap(v,0,356,W,H-356) || (!v->c && v->e.type==EV_SWIPE_UP)) back(v);
}

void control_panel(View *v) {
    Ui *u=v->u;
    if (u->panel==UI_QUICK) {
        quick(v);
    } else if (u->panel==UI_SYNC_OFFLINE) {
        sheet(v,"连接 Wi-Fi 后同步？");
        label(v,40,977,604,27,0,"选好网络后会自动返回并校准日期与时间。");
        if (confirm_buttons(v,1100,"选择网络")) {
            panel(v,UI_CLOSED);
            if (!v->m->net.connected) push(v,UI_WIFI);
            emit(v,ACT_NET,NET_SYNC,1);
        }
    } else if ((unsigned)u->selected<3) {
        sheet(v,key_names[u->selected]);
        for (int i=0;i<5;i++) {
            int y=680+i*99;
            label(v,40,y+34,522,30,0,actions[i]);
            fill(v,40,y+98,604,1,13);
            if (commands[i]==v->m->keys[u->selected]) icon(v,626,y+49,29,"check");
            if (tap(v,40,y,604,99)) {
                emit(v,ACT_KEY,u->selected,commands[i]);
                back(v);
                return;
            }
        }
    }
}

void controls(View *v) {
    if (tap(v,28,75,88,85)) {
        back(v);
        return;
    }
    switch (v->u->route) {
    case UI_TIME: time_settings(v); break;
    case UI_STORAGE: storage(v); break;
    case UI_KEYS_TEST: try_keys(v); break;
    default: keys(v); break;
    }
}
