#include "view.h"

void network_clear(Ui *u) {
    memset(u->pass,0,sizeof u->pass);
    u->visible=u->attempted=false;
}

bool wireless_back(View *v) {
    Ui *u=v->u;
    const BleView *b=&v->m->ble;
    if (u->route==UI_WIFI_JOIN) {
        network_clear(u);
        if (v->m->net.connecting) emit(v,ACT_NET,NET_DISCONNECT,0);
    }
    if (u->route==UI_WIFI_INFO && v->m->net.connecting) emit(v,ACT_NET,NET_DISCONNECT,0);
    if (u->route!=UI_BLE) return false;
    if (b->learning || b->conflict) emit(v,ACT_BLE,BLE_LEARN,0);
    else if (b->testing) emit(v,ACT_BLE,BLE_TEST,0);
    else if (u->tab) {
        u->tab=0;
        damage(v,0);
    } else return false;
    return true;
}

bool ui_wifi_connected(Ui *u, const SharedModel *m) {
    if (!m->net.connected) return false;
    View v={.u=u,.m=m};
    bool changed=false;
    if ((u->route==UI_WIFI_JOIN || u->route==UI_WIFI_INFO) && u->attempted &&
        !strcmp(m->net.ssid,u->ssid) && u->depth) {
        u->panel=UI_CLOSED;
        back(&v);
        changed=true;
    }
    if (u->route==UI_WIFI && u->depth && (u->wifi_return || u->stack[u->depth-1].route==UI_TIME ||
        u->stack[u->depth-1].route==UI_GET_FONT)) {
        u->panel=UI_CLOSED;
        back(&v);
        changed=true;
    }
    return changed;
}

static void connect_to(View *v, bool saved) {
    Ui *u=v->u;
    int flags=saved ? NET_SAVED : u->remember ? NET_REMEMBER : 0;
    emit(v,ACT_NET,NET_CONNECT,flags|(u->secured ? 0 : NET_OPEN));
    strcpy(v->action.ssid,u->ssid);
    if (u->secured && !saved) strcpy(v->action.text,u->pass);
    u->visible=false;
    u->attempted=true;
}

// Ignore a tap when the scan has changed the rows since the last paint.
static unsigned name_hash(unsigned hash, const char *name) {
    while (*name) hash=hash*33u+(unsigned char)*name++;
    return hash*33u;
}

static bool radio_header(View *v, bool bt) {
    const NetView *n=&v->m->net;
    const BleView *b=&v->m->ble;
    bool available=bt ? b->available : n->available;
    bool enabled=bt ? b->enabled : n->enabled;
    bool scanning=bt ? b->scanning : n->scanning;
    heading(v,bt ? "蓝牙翻页器" : "无线网络",-1);
    label(v,40,205,254,30,0,bt ? "蓝牙" : "Wi-Fi");
    label(v,284,207,243,26,R|M,bt ? "仅支持 BLE" : "仅支持 2.4 GHz");
    toggle(v,196,enabled);
    fill(v,40,268,604,1,13);
    if (tap(v,40,171,604,95) && available) {
        emit(v,bt ? ACT_BLE : ACT_NET,bt ? BLE_ENABLE : NET_ENABLE,!enabled);
        return false;
    }
    if (!available || !enabled || (bt && b->paused)) {
        const char *off=bt ? "蓝牙已关闭" : "Wi-Fi 已关闭";
        bool paused=bt && enabled && b->paused;
        icon(v,342,505,82,bt && !paused ? "bt_off" : bt ? "bluetooth" : "wifi");
        label(v,40,617,604,36,C,!available ? "暂不可用" : paused ? "蓝牙已暂停" : off);
        label(v,40,682,604,26,C|M,!available ? "当前设备未提供此功能" :
              paused ? "关闭 Wi-Fi 后自动恢复，已保留配对记录" :
              bt ? "开启后可连接翻页器或手柄" : "打开上方开关，查找附近的网络");
        if (paused && n->enabled && button(v,197,1126,290,"关闭 Wi-Fi",false))
            emit(v,ACT_NET,NET_ENABLE,0);
        return false;
    }
    if (!bt && !scanning) {
        outline(v,580,85,64,64,32,11);
        icon(v,612,117,32,"refresh");
        if (tap(v,565,74,107,91)) {
            emit(v,ACT_NET,NET_SCAN,1);
            v->u->page=0;
            return false;
        }
    }
    return true;
}

static void open_network(View *v, const char *ssid, bool secured, bool info, bool manual) {
    push(v,info ? UI_WIFI_INFO : UI_WIFI_JOIN);
    Ui *u=v->u;
    network_clear(u);
    strcpy(u->ssid,ssid);
    u->secured=secured;
    u->manual=manual;
    u->remember=secured;
    if (!info && !secured) panel(v,UI_NET_OPEN);
}

static void wifi_list(View *v) {
    Ui *u=v->u;
    const NetView *n=&v->m->net;
    if (!radio_header(v,false)) return;
    int list[NET_AP_LIMIT+1], count=0;
    if (n->connected) list[count++]=-1;
    int total=bound(n->count,0,NET_AP_LIMIT);
    for (int saved=1;saved>=0;saved--) {
        for (int i=0;i<total;i++) {
            const NetAP *ap=&n->ap[i];
            if (!*ap->ssid || ap->saved!=saved || (n->connected && !strcmp(n->ssid,ap->ssid))) continue;
            list[count++]=i;
        }
    }
    unsigned hash=name_hash(n->connected,n->ssid);
    for (int i=0;i<total;i++) {
        const NetAP *ap=&n->ap[i];
        hash=name_hash(hash,ap->ssid)+ap->secured+2u*ap->saved+4u*ap->supported;
    }
    if (!stable_list(v,hash)) return;
    int per=6, pages_n=pages(count,per), page=bound(u->page,0,pages_n-1);
    int y=290, group=-1;
    for (int j=page*per;j<count && j<(page+1)*per;j++) {
        bool current=list[j]<0;
        const NetAP *ap=current ? NULL : n->ap+list[j];
        bool mine=current || ap->saved;
        if (group!=mine) {
            label(v,40,y+10,603,25,M,mine ? "我的网络" : "附近网络");
            y+=54;
            group=mine;
        }
        const char *name=current ? n->ssid : ap->ssid;
        icon(v,59,y+48,32,current ? "check" : "wifi");
        label(v,97,y+32,344,30,0,name);
        const char *state=current ? "已连接" : ap->saved ? "已保存" :
            !ap->supported ? "不支持" : ap->secured ? "" : "开放";
        label(v,445,y+34,116,26,M|R,state);
        if (ap && ap->secured) icon(v,579,y+48,23,"lock");
        icon(v,627,y+48,22,"chevron_right");
        fill(v,40,y+96,604,1,13);
        if (tap(v,40,y,604,97)) {
            if (!current && !ap->supported && !ap->saved) panel(v,UI_UNAVAILABLE);
            else open_network(v,name,current || ap->secured,mine,false);
            return;
        }
        y+=97;
    }
    if (!count) {
        icon(v,342,499,76,"wifi");
        label(v,40,607,604,33,C,n->scanning ? "正在查找网络…" : "未发现附近网络");
    }
    const char *state=n->scanning ? "正在扫描…" : *n->error ? n->error :
        v->m->font_state==FONT_WIFI ? "连上网络后自动校时并下载字体" :
        v->m->ble.paused ? "已暂停蓝牙翻页器" : "连接后将暂停蓝牙翻页器";
    label(v,40,1056,604,25,M,state);
    u->page=page;
    if (pages_n>1) pager(v,40,&u->page,pages_n);
    flip(v,&u->page,direction(v),pages_n,280);
    if (button(v,pages_n>1 ? 354 : 197,1126,290,"＋ 其他网络",false))
        open_network(v,"",true,false,true);
}

static void network_info(View *v) {
    Ui *u=v->u;
    const NetView *n=&v->m->net;
    bool online=n->connected && !strcmp(n->ssid,u->ssid);
    const NetAP *ap=NULL;
    for (int i=0;i<bound(n->count,0,NET_AP_LIMIT);i++)
        if (!strcmp(u->ssid,n->ap[i].ssid)) ap=&n->ap[i];
    heading(v,"网络详情",-1);
    icon(v,60,227,36,"wifi");
    label(v,97,209,547,35,0,u->ssid);
    const char *names[]={"连接状态","安全性","频段","IP 地址","信号强度"};
    char signal[32]="—";
    int rssi=online ? n->rssi : ap ? ap->rssi : 0;
    if (rssi) snprintf(signal,sizeof signal,"%d dBm",rssi);
    const char *values[]={online ? "已连接" : "未连接",!ap ? "—" : ap->secured ? "加密" : "开放",
        "2.4 GHz",online ? n->ip : "—",signal};
    for (int i=0;i<5;i++) {
        int y=300+99*i;
        label(v,40,y+34,238,30,0,names[i]);
        label(v,281,y+34,363,28,M|R,values[i]);
        fill(v,40,y+98,604,1,13);
    }
    if (*n->error) lines(v,40,877,604,26,M,n->error);
    if (ap && ap->saved && button(v,40,1126,290,"忽略此网络",false)) panel(v,UI_NET_FORGET);
    if (online) {
        if (button(v,354,1126,290,"断开连接",false)) emit(v,ACT_NET,NET_DISCONNECT,0);
    } else if (ap && ap->saved && button(v,354,1126,290,"重新连接",true)) {
        u->secured=ap->secured;
        if (!ap->secured) panel(v,UI_NET_OPEN);
        else if (u->attempted && *n->error) {
            u->route=UI_WIFI_JOIN;
            u->remember=true;
        } else connect_to(v,true);
    }
}

static void keyboard(View *v, char *input, int limit) {
    static const char *const lower[]={"1234567890","qwertyuiop","asdfghjkl","zxcvbnm"};
    static const char *const symbols[]={"1234567890","!@#$%^&*()","-_=+[]{}|",";:'\",.?"};
    static const char *const extra[]={"1234567890","~`<>/\\:_+-","!@#$%^&*(","|)[]{}?"};
    Ui *u=v->u;
    int mode=u->subtab;
    const char *const *rows=mode==2 ? symbols : mode==3 ? extra : lower;
    int key=0;
    fill(v,0,735,W,H-735,14);
    for (int row=0;row<4;row++) {
        int offset=row==2 ? 33 : row==3 ? 99 : 0;
        for (int i=0;rows[row][i];i++) {
            int x=11+offset+66*i, y=754+88*row;
            char c=rows[row][i];
            if (mode==1 && c>='a' && c<='z') c-=32;
            round_box(v,x,y,59,80,10,15);
            label(v,x,y+24,59,30,C,(char[]){c,0});
            if (tap(v,x-3,y-4,66,88)) key=c;
        }
    }
    if (button(v,11,1022,90,mode>=2 ? "更多" : "⇧",mode==1)) {
        u->subtab=mode>=2 ? 5-mode : !mode;
        damage(v,735);
    }
    if (button(v,583,1022,90,"退格",false)) key=-1;
    if (button(v,11,1112,98,mode>=2 ? "ABC" : "符号",false)) {
        u->subtab=mode>=2 ? 0 : 2;
        damage(v,735);
    }
    if (button(v,116,1112,58,".",false)) key='.';
    if (button(v,181,1112,324,"空格",false)) key=' ';
    if (button(v,512,1112,58,"_",false)) key='_';
    if (button(v,577,1112,96,"清空",false)) key=-2;
    if (!key) return;
    int len=(int)strlen(input);
    if (key==-2) memset(input,0,(size_t)limit+1);
    else if (key==-1 && len) input[len-1]=0;
    else if (key>0 && len<limit) {
        input[len]=(char)key;
        input[len+1]=0;
    }
    damage(v,290);
}

static void join(View *v) {
    Ui *u=v->u;
    const NetView *n=&v->m->net;
    bool name=u->manual && !u->tab;
    char *input=name ? u->ssid : u->pass;
    int len=(int)strlen(input),limit=name ? 32 : 63;
    heading(v,name ? "其他网络" : "连接网络",-1);
    icon(v,60,227,36,"wifi");
    label(v,97,209,547,35,0,name ? "手动加入网络" : u->ssid);
    label(v,40,311,348,26,M,name ? "网络名称" : "密码");
    char count[24];
    snprintf(count,sizeof count,"%d / %d",len,limit);
    label(v,438,311,206,26,M|R,count);
    char masked[64];
    memset(masked,'*',len);
    masked[len]=0;
    const char *tail=name || u->visible ? input : masked;
    if (v->c) while (*tail && measure(v,30,0,tail)>510) tail++;
    label(v,40,373,519,30,0,len ? tail : name ? "输入网络名称" : "输入密码");
    fill(v,40,422,604,2,2);
    if (!name) {
        icon(v,605,385,35,u->visible ? "eye_off" : "eye");
        if (tap(v,566,346,78,76)) {
            u->visible=!u->visible;
            damage(v,346);
        }
    }
    const char *hint=name ? "点按安全性可切换为开放网络" :
        u->attempted && *n->error ? n->error :
        u->remember ? "连接成功将替换已保存的网络，供无线传书使用。" : "密码为 8 至 63 位";
    label(v,40,445,604,24,M,hint);
    label(v,40,519,318,29,0,name ? "安全性" : "记住此网络");
    if (name) {
        label(v,362,520,230,28,R,u->secured ? "加密" : "开放");
        icon(v,626,534,22,"chevron_right");
    } else toggle(v,508,u->remember);
    if (tap(v,40,488,604,94)) {
        if (name) u->secured=!u->secured;
        else u->remember=!u->remember;
        damage(v,435);
    }
    bool valid=name ? len>0 : len>=8;
    const char *go=name ? "下一步" : u->attempted ? "重新连接" : "连接";
    if (!valid) {
        round_box(v,354,623,290,72,36,14);
        label(v,354,645,290,27,C|M,go);
    }
    if (confirm_buttons(v,623,valid ? go : NULL)) {
        if (!name) connect_to(v,false);
        else if (!u->secured) panel(v,UI_NET_OPEN);
        else {
            u->tab=1;
            u->subtab=0;
            damage(v,0);
        }
        return;
    }
    if (u->route==UI_WIFI_JOIN && (name || u->secured)) keyboard(v,input,limit);
}

static void wifi(View *v) {
    const NetView *n=&v->m->net;
    if (n->connecting) {
        heading(v,"连接网络",-1);
        icon(v,342,495,81,"wifi");
        label(v,40,588,604,36,C,n->ssid);
        label(v,40,652,604,27,M|C,"正在连接…");
        if (button(v,197,1126,290,"取消连接",false)) emit(v,ACT_NET,NET_DISCONNECT,0);
    } else if (v->u->route==UI_WIFI) wifi_list(v);
    else if (v->u->route==UI_WIFI_INFO) network_info(v);
    else if (!v->u->secured && !v->u->manual) {
        heading(v,"连接网络",-1);
        label(v,40,312,604,36,C,v->u->ssid);
        label(v,40,411,604,28,M|C,v->u->attempted ? n->error : "开放网络");
        if (button(v,197,1126,290,"连接",true)) panel(v,UI_NET_OPEN);
    } else join(v);
}

static void ble_learning(View *v) {
    const BleView *b=&v->m->ble;
    const char *command=b->learning==1 ? "上一页" : "下一页";
    heading(v,b->testing ? "试按翻页" : "学习按键",-1);
    icon(v,342,350,78,"hand");
    label(v,40,432,604,28,C|M,b->peer);
    char hint[80];
    snprintf(hint,sizeof hint,"请按「%s」对应的键",command);
    label(v,40,516,604,36,C,b->testing ?
          (b->last==1 ? "上一页" : b->last==2 ? "下一页" : "请按翻页器上的按键") : hint);
    label(v,40,582,604,26,M|C,b->testing ? b->key : "收到按键后自动保存");
    if (b->conflict) {
        fill(v,0,877,W,2,8);
        label(v,40,932,604,34,0,"交换两个按键？");
        snprintf(hint,sizeof hint,"%.23s 已用于%s，交换后将用于%s。",
                 b->key,b->learning==1 ? "下一页" : "上一页",command);
        label(v,40,1016,604,27,M,hint);
        if (button(v,40,1100,290,"取消",false)) emit(v,ACT_BLE,BLE_LEARN,0);
        if (button(v,354,1100,290,"交换",true)) emit(v,ACT_BLE,BLE_SWAP,1);
    } else if (button(v,197,1126,290,b->testing ? "结束试按" : "取消学习",false))
        emit(v,ACT_BLE,b->testing ? BLE_TEST : BLE_LEARN,0);
}

static void ble_info(View *v) {
    const BleView *b=&v->m->ble;
    heading(v,"设备详情",-1);
    icon(v,60,227,36,"bluetooth");
    label(v,97,209,547,35,0,b->peer);
    const char *names[]={"连接状态","设备类型","上一页","下一页"};
    const char *values[]={b->connected ? "已连接" : "未连接","蓝牙翻页器",b->keys[0],b->keys[1]};
    for (int i=0;i<4;i++) {
        int y=304+99*i;
        label(v,40,y+34,248,30,0,names[i]);
        label(v,288,y+34,356,29,R|M,values[i]);
        fill(v,40,y+98,604,1,13);
    }
    label(v,40,784,604,26,M,b->status);
    if (button(v,40,1126,290,"取消配对",false)) panel(v,UI_UNPAIR);
    if (button(v,354,1126,290,b->connected ? "断开连接" : "重新连接",false))
        emit(v,ACT_BLE,b->connected ? BLE_DISCONNECT : BLE_CONNECT,1);
}

static void bluetooth(View *v) {
    Ui *u=v->u;
    const BleView *b=&v->m->ble;
    if (b->testing || b->learning || b->conflict) {
        ble_learning(v);
        return;
    }
    if (u->tab && b->paired && !b->paused) {
        ble_info(v);
        return;
    }
    if (!radio_header(v,true)) return;
    int count=bound(b->count,0,PAGER_DEVICES);
    unsigned hash=name_hash(b->paired,b->peer);
    for (int i=0;i<count;i++) hash=name_hash(hash,b->devices[i]);
    if (!stable_list(v,hash)) return;
    if (b->connecting) {
        icon(v,342,494,76,"bluetooth");
        label(v,40,585,604,36,C,b->peer);
        label(v,40,651,604,28,M|C,"正在连接…");
        if (button(v,197,1126,290,"取消连接",false)) emit(v,ACT_BLE,BLE_DISCONNECT,0);
        return;
    }
    if (b->paired || b->connected) {
        label(v,40,301,604,25,M,"我的设备");
        item(v,340,b->connected ? "check" : "bluetooth",b->peer,b->connected ? "已连接" : "未连接");
        if (tap(v,40,340,604,99)) {
            strcpy(u->peer,b->peer);
            u->tab=1;
            damage(v,0);
            return;
        }
        label(v,40,465,604,25,M,"按键设置");
        for (int i=0;i<2;i++) {
            int y=502+99*i;
            item(v,y,NULL,i ? "下一页" : "上一页",*b->keys[i] ? b->keys[i] : "未设置");
            if (b->connected && tap(v,40,y,604,99)) emit(v,ACT_BLE,BLE_LEARN,i+1);
        }
        label(v,40,744,604,26,M,*b->status ? b->status :
              b->connected ? "点按翻页方向，再按设备上的键。" : "连接后可学习按键。");
        if (button(v,40,1126,290,"恢复默认",false)) emit(v,ACT_BLE,BLE_RESET,1);
        if (button(v,354,1126,290,b->connected ? "试按翻页" : "重新连接",false))
            emit(v,ACT_BLE,b->connected ? BLE_TEST : BLE_CONNECT,1);
        return;
    }
    if (!count) {
        icon(v,342,491,80,"bluetooth");
        label(v,40,574,604,35,C,b->scanning ? "正在查找翻页器…" : "未发现翻页器");
        label(v,40,640,604,26,M|C,"请让设备进入配对模式并靠近小纸");
    } else {
        label(v,40,301,604,25,M,"附近设备");
        for (int i=0;i<count;i++) {
            int y=339+i*84;
            icon(v,58,y+42,31,"bluetooth");
            label(v,96,y+27,486,30,0,b->devices[i]);
            icon(v,627,y+42,21,"chevron_right");
            fill(v,40,y+83,604,1,13);
            if (tap(v,40,y,604,84)) {
                u->selected=i;
                strcpy(u->peer,b->devices[i]);
                panel(v,UI_PAIR);
                return;
            }
        }
    }
    label(v,40,1054,604,25,M,b->status);
    if (button(v,197,1126,290,b->scanning ? "停止扫描" : "重新扫描",false))
        emit(v,ACT_BLE,BLE_SCAN,!b->scanning);
}

void wireless(View *v) {
    if (tap(v,28,75,88,85)) {
        back(v);
        return;
    }
    if (v->u->route==UI_BLE) bluetooth(v);
    else wifi(v);
}

void wireless_panel(View *v) {
    Ui *u=v->u;
    const BleView *b=&v->m->ble;
    const NetView *n=&v->m->net;
    if (u->panel==UI_PAIR || u->panel==UI_UNPAIR) {
        bool remove=u->panel==UI_UNPAIR;
        bool valid=b->available && b->enabled && !b->paused && (remove ?
            b->paired && !strcmp(u->peer,b->peer) :
            !b->paired && u->selected>=0 && u->selected<min_i(b->count,PAGER_DEVICES) &&
            !strcmp(u->peer,b->devices[u->selected]));
        sheet(v,!valid ? "设备状态已更改" : remove ? "取消配对？" : "与此设备配对？");
        label(v,40,956,604,29,0,remove ? b->peer : u->peer);
        label(v,40,1018,604,26,M,remove ? "将移除此设备及其按键设置。" : "请确认这是你的设备。");
        if (confirm_buttons(v,1100,valid ? (remove ? "移除" : "配对") : NULL)) {
            emit(v,ACT_BLE,remove ? BLE_FORGET : BLE_PAIR,remove ? 1 : u->selected);
            u->tab=0;
            back(v);
        }
        return;
    }
    bool forget=u->panel==UI_NET_FORGET;
    sheet(v,forget ? "忽略此网络？" : "连接开放网络？");
    label(v,40,953,604,28,0,u->ssid);
    label(v,40,1016,604,26,M,forget ? "将断开连接并删除已保存的网络。" :
          "此网络未加密，请确认这是可信的网络。");
    if (confirm_buttons(v,1100,n->enabled && !n->connecting ? (forget ? "忽略" : "连接") : NULL)) {
        if (forget) {
            emit(v,ACT_NET,NET_FORGET,1);
            strcpy(v->action.ssid,u->ssid);
            back(v);
            back(v);
        } else {
            u->remember=false;
            connect_to(v,u->route==UI_WIFI_INFO);
            back(v);
        }
    }
}
