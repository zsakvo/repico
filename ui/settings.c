#include "view.h"

static void lock_preferences(View *v, const char *duration);
static void begin_edit(View *v, bool signature);
static void edit_profile(View *v);
static void date_editor(View *v);

static void setting_link(View *v, int y, const char *symbol, const char *title,
                         const char *value, UiRoute dest) {
    icon(v,58,y+44,32,symbol);
    label(v,94,y+29,297,30,0,title);
    label(v,390,y+30,206,28,M|R,value);
    icon(v,629,y+44,21,"chevron_right");
    fill(v,40,y+87,604,1,13);
    if (tap(v,40,y,604,88)) push(v,dest);
}

void settings(View *v) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    const char *name=*str(m->username) ? m->username : "小纸 Pico";
    char sleep[36], refresh[36], clock[8];
    snprintf(sleep,sizeof sleep,"%d 分钟",m->sleep_minutes);
    snprintf(refresh,sizeof refresh,"每 %d 页",m->refresh_pages);
    clock_text(m,clock);
    if (u->route==UI_EDIT) {
        edit_profile(v);
        return;
    }
    if (u->route==UI_DATE) {
        date_editor(v);
        return;
    }
    if (u->route==UI_BACKUP) {
        heading(v,"备份与恢复",-1);
        icon(v,342,263,88,"files");
        label(v,40,344,604,35,C,"仅备份本固件的偏好设置");
        label(v,40,415,604,26,M|C,"包括设备名称、签名、显示和阅读偏好。");
        label(v,40,459,604,26,M|C,"不含账号、密码、图书、阅读记录和统计。");
        fill(v,40,560,604,2,13);
        if (!m->sd_ready) {
            label(v,40,683,604,30,C,"存储卡未挂载");
            label(v,40,746,604,26,M|C,"请插入存储卡后再试。");
            return;
        }
        label(v,40,634,604,30,0,"备份到存储卡");
        label(v,40,692,604,26,M,"再次备份会覆盖卡中已有的偏好备份。");
        if (button(v,40,766,604,"备份当前设置",true)) emit(v,ACT_BACKUP,0,1);
        label(v,40,910,604,30,0,"从存储卡恢复");
        label(v,40,959,604,26,M,"恢复前请确认所用字体和壁纸仍在设备上。");
        if (button(v,40,1016,604,"恢复设置",false)) panel(v,UI_RESTORE_CONFIRM);
        return;
    }
    if (u->route==UI_PROFILE) {
        heading(v,"个人资料",-1);
        avatar(v,258,211,168);
        label(v,40,409,604,38,C,name);
        item(v,505,NULL,"设备名称",name);
        item(v,604,NULL,"状态栏签名",*str(m->signature) ? m->signature : "未设置");
        if (tap(v,40,505,604,198)) begin_edit(v,v->e.y>=604);
        return;
    }
    if (u->route==UI_ABOUT) {
        heading(v,"关于与更新",-1);
        avatar(v,258,204,168);
        label(v,40,398,604,36,C,"小纸 Pico");
        item(v,506,"files","存储空间",m->sd_ready ? "存储卡与内置" : "内置");
        if (tap(v,40,506,604,99)) {
            push(v,UI_STORAGE);
            u->tab=!m->sd_ready && m->internal_ready;
            emit(v,ACT_STORAGE,0,0);
        }
        label(v,40,638,262,29,0,"屏幕分辨率");
        label(v,318,638,326,29,R|M,"684 × 1216");
        label(v,40,738,262,29,0,"系统更新");
        label(v,318,738,326,29,R|M,"USB 更新与恢复");
        fill(v,40,812,604,1,12);
        label(v,40,866,604,27,0,"1    连接电脑，退出存储卡共享");
        label(v,40,933,604,27,0,"2    用电脑端维护工具校验设备并备份");
        label(v,40,1000,604,27,0,"3    写入并核验完成后，再断开 USB");
        label(v,40,1110,604,24,M,"恢复时请选用本机备份，保持供电。");
        return;
    }
    if (u->route==UI_DISPLAY) {
        heading(v,"显示与字体",-1);
        label(v,40,186,448,25,M,"界面");
        item(v,224,"font","字体册",*str(m->system_font) ? m->system_font : "默认字体");
        item(v,323,"book","书架样式",u->rows ? "列表" : "网格");
        label(v,40,469,448,25,M,"墨水屏");
        item(v,507,"transfer","阅读全刷",m->refresh_pages ? refresh : "关闭");
        item(v,606,"display","立即刷新","");
        label(v,40,760,604,25,M,"在阅读菜单中调整正文字号与行距。");
        label(v,40,818,186,25,M,"当前阅读字体");
        label(v,228,818,416,25,M|R,*str(m->active_font) ? m->active_font : "默认字体");
        if (tap(v,40,224,604,99)) push(v,UI_FONTS);
        else if (tap(v,40,323,604,99)) panel(v,UI_LAYOUT_CHOICE);
        else if (tap(v,40,507,604,99)) panel(v,UI_REFRESH_CHOICE);
        else if (tap(v,40,606,604,99)) emit(v,ACT_REFRESH,0,0);
        return;
    }
    if (u->route==UI_LOCK) {
        lock_preferences(v,m->sleep_minutes ? sleep : "关闭");
        return;
    }
    heading(v,"设置",-1);
    avatar(v,40,190,90);
    label(v,157,196,440,36,0,name);
    label(v,157,247,440,25,M,"个人资料");
    icon(v,628,234,24,"chevron_right");
    fill(v,40,305,604,2,13);
    const NetView *n=&m->net;
    const BleView *b=&m->ble;
    const char *wifi=n->connected ? n->ssid : !n->available ? "暂不可用" :
        n->connecting ? "正在连接" : n->enabled ? "未连接" : "已关闭";
    const char *ble=b->connected ? b->peer : !b->available ? "暂不可用" :
        b->paused ? "已暂停" : b->enabled ? "未连接" : "已关闭";
    label(v,40,327,312,25,M,"连接与时间");
    setting_link(v,360,"wifi","无线网络",wifi,UI_WIFI);
    setting_link(v,448,"bluetooth","蓝牙翻页器",ble,UI_BLE);
    setting_link(v,536,"clock","日期与时间",clock,UI_TIME);
    label(v,40,651,312,25,M,"偏好");
    setting_link(v,684,"display","显示与字体","",UI_DISPLAY);
    setting_link(v,772,"keyboard","阅读按键","",UI_KEYS);
    setting_link(v,860,"lock","锁屏与休眠",m->sleep_minutes ? sleep : "关闭",UI_LOCK);
    label(v,40,975,312,25,M,"系统");
    setting_link(v,1008,"files","备份与恢复",m->sd_ready ? "存储卡" : "未挂载",UI_BACKUP);
    setting_link(v,1096,"info","关于与更新","",UI_ABOUT);
    if (tap(v,40,175,604,130)) push(v,UI_PROFILE);
}

void settings_panel(View *v) {
    Ui *u=v->u;
    if (u->panel==UI_RESTORE_CONFIRM) {
        if (!v->m->sd_ready) {
            sheet(v,"存储卡未挂载");
            label(v,40,985,604,27,M,"无法恢复，当前设置未更改。");
            if (button(v,40,1100,604,"返回",false)) back(v);
            return;
        }
        sheet(v,"覆盖当前偏好设置？");
        label(v,40,967,604,27,M,"将用存储卡中的备份替换当前设置。");
        label(v,40,1008,604,27,M,"密码、图书、阅读记录和统计保持不变。");
        if (confirm_buttons(v,1100,"确认恢复")) {
            emit(v,ACT_RESTORE_PREFS,0,1);
            back(v);
        }
        return;
    }
    if (u->panel==UI_PIN_READONLY) {
        sheet(v,"锁屏保护");
        lines(v,40,967,604,27,M,v->m->pin_readonly ?
            "密码存储当前只读，无法修改或关闭密码。" :
            "已启用锁屏密码，休眠时不显示个人壁纸、书籍或阅读记录。");
        if (button(v,40,1100,604,"返回",false)) back(v);
        return;
    }
    if (u->panel==UI_LAYOUT_CHOICE) {
        sheet(v,"书架样式");
        for (int i=0;i<2;i++) {
            int y=976+i*97;
            label(v,40,y+30,400,30,0,i ? "列表" : "网格");
            if (u->rows==i) icon(v,625,y+43,28,"check");
            fill(v,40,y+95,604,1,13);
            if (tap(v,40,y,604,96)) {
                u->rows=i;
                panel(v,UI_CLOSED);
                damage(v,320);
                return;
            }
        }
        return;
    }
    if (u->panel==UI_UNAVAILABLE) {
        sheet(v,"暂不可用");
        label(v,40,985,604,27,M,"当前版本尚未接入此功能。");
        if (button(v,40,1100,604,"返回",false)) back(v);
        return;
    }
    if (u->panel==UI_WALLPAPER) {
        sheet(v,"设为锁屏壁纸？");
        lines(v,40,974,604,27,M,"请保留原图。移动或删除原图会使壁纸失效。");
        if (confirm_buttons(v,1100,"设为锁屏")) {
            if (u->page<v->m->gallery_count) emit(v,ACT_WALLPAPER,u->page,0);
            back(v);
        }
        return;
    }
    static const int sleep[]={1,5,10,0}, refresh[]={5,10,15,0};
    bool lock=u->panel==UI_SLEEP_CHOICE;
    int now=lock ? v->m->sleep_minutes : v->m->refresh_pages;
    sheet(v,lock ? "自动休眠" : "周期全刷");
    for (int i=0;i<4;i++) {
        int y=780+i*96, n=lock ? sleep[i] : refresh[i];
        char t[30];
        snprintf(t,sizeof t,lock ? "%d 分钟" : "每 %d 页",n);
        label(v,40,y+28,524,30,0,n ? t : "关闭");
        if (now==n) icon(v,625,y+42,30,"check");
        fill(v,40,y+95,604,1,13);
        if (tap(v,40,y,604,96)) {
            emit(v,ACT_SETTING,lock ? SET_SLEEP : SET_REFRESH,n);
            panel(v,u->route==UI_READER ? UI_PREFS : UI_CLOSED);
            return;
        }
    }
}


static int latest_book(const SharedModel *m) {
    int id=-1;
    for (int i=0;i<m->book_count;i++)
        if (!m->books[i].hidden && m->books[i].timestamp>0 && (id<0 || m->books[i].timestamp>m->books[id].timestamp))
            id=i;
    return id;
}

static void ticket(View *v, bool small) {
    const SharedModel *m=v->m;
    int idx=latest_book(m);
    int x=small ? 248 : 40, w=small ? 188 : 604;
    char t[40];
    label(v,x,small ? 241 : 106,w,small ? 23 : 42,C,"阅读票根");
    if (idx>=0) {
        const SharedBook *b=m->books+idx;
        if (small) cover(v,295,281,94,130,b);
        else cover(v,142,218,400,550,b);
        label(v,x+8,small ? 430 : 830,w-16,small ? 22 : 42,C,b->title);
        if (!small) label(v,x+8,906,w-16,32,C|M,b->author);
    } else {
        icon(v,342,small ? 345 : 460,small ? 54 : 164,"book");
        label(v,x,small ? 418 : 709,w,small ? 20 : 32,C|M,"暂无在读图书");
    }
    int seconds=reading_seconds(m,bound(m->weekday,0,6));
    if (seconds && seconds<60) strcpy(t,"今日 <1 分钟");
    else snprintf(t,sizeof t,"今日 %d 分钟",seconds/60);
    if (!small) fill(v,84,992,516,2,12);
    label(v,x,small ? 467 : 1065,w,small ? 19 : 42,C,t);
}

static void collage(View *v, bool small) {
    int w=small ? 78 : 284, h=small ? 88 : 344;
    int x=small ? 467 : 40, y=small ? 220 : 52;
    int ids[6], count=0;
    for (int i=0;i<v->m->book_count && count<6;i++)
        if (!v->m->books[i].hidden) ids[count++]=i;
    if (!count) {
        icon(v,small ? 550 : 342,small ? 354 : 555,small ? 56 : 130,"book");
        label(v,small ? 460 : 40,small ? 428 : 680,small ? 178 : 604,small ? 20 : 32,C|M,"暂无封面");
        return;
    }
    for (int i=0;i<6;i++) {
        int gap=small ? 6 : 36;
        cover(v,x+(i%2)*(w+gap),y+(i/2)*(h+gap),w,h,&v->m->books[ids[i%count]]);
    }
}

void ui_sleep(Ui *u, const UiCanvas *canvas, const SharedModel *model) {
    u->visible=false;
    View v={.u=u,.m=model,.c=canvas};
    fill(&v,0,0,W,H,15);
    if (model->pin_set) {
        static const char *const days[]={"一","二","三","四","五","六","日"};
        static const int centers[]={177,270,342,414,507};
        char clock[8], date[48];
        clock_text(model,clock);
        icon(&v,342,169,60,"lock");
        for (int i=0;i<5;i++)
            label(&v,centers[i]-56,215,112,224,C|UI_CLOCK,(char[]){clock[i],0});
        if (model->year>0)
            snprintf(date,sizeof date,"%d月%d日 星期%s",model->month,model->day,
                     days[bound(model->weekday,0,6)]);
        else strcpy(date,"日期与时间未设置");
        label(&v,40,470,604,32,C,date);
        coast_print(&v,H-356);
    } else if (model->lock_style==1) ticket(&v,false);
    else if (model->lock_style==2) collage(&v,false);
    else if (*str(model->image) && canvas->image) canvas->image(canvas->ctx,0,0,W,H,model->image);
    else {
        avatar(&v,254,425,176);
        label(&v,40,664,604,40,C,"小纸 Pico");
        label(&v,40,756,604,28,M|C,model->signature);
    }
}

static void lock_preferences(View *v, const char *duration) {
    const SharedModel *m=v->m;
    heading(v,"锁屏与休眠",-1);
    static const char *const titles[]={"壁纸","阅读票根","封面拼贴"};
    for (int i=0;i<3;i++) {
        int x=40+i*208;
        bool active=m->lock_style==i;
        outline(v,x,196,188,316,14,active ? 0 : 12);
        if (active) outline(v,x+2,198,184,312,12,0);
        if (i==0) {
            if (*str(m->image) && v->c && v->c->image)
                v->c->image(v->c->ctx,x+9,210,170,288,m->image);
            else {
                avatar(v,x+54,286,80);
                label(v,x+10,401,168,23,C,"小纸 Pico");
            }
        } else if (i==1) ticket(v,true);
        else collage(v,true);
        label(v,x,533,188,27,C|(active ? 0 : M),titles[i]);
        if (tap(v,x,196,188,378)) {
            if (m->pin_set) panel(v,UI_PIN_READONLY);
            else if (i!=m->lock_style) emit(v,ACT_SETTING,SET_LOCK_STYLE,i);
            else if (i==0) push(v,UI_GALLERY);
            return;
        }
    }
    label(v,40,594,604,24,M,m->pin_set ? "密码保护已开启，休眠时隐藏个人信息。" : "锁屏");
    const char *wall=strrchr(str(m->image),'/');
    item(v,626,"gallery","锁屏壁纸",wall ? wall+1 : "选择图片");
    item(v,725,"lock",m->pin_set ? "更改锁屏密码" : "设置锁屏密码",
         m->pin_readonly ? "只读" : m->pin_set ? "已开启" : "未设置");
    if (m->pin_set) item(v,824,"lock","关闭锁屏密码",m->pin_readonly ? "只读" : "验证密码");
    int sleep_y=m->pin_set ? 948 : 844;
    item(v,sleep_y,"clock","自动休眠",duration);
    if (tap(v,40,626,604,99)) {
        if (m->pin_set) panel(v,UI_PIN_READONLY);
        else push(v,UI_GALLERY);
    } else if (tap(v,40,725,604,m->pin_set ? 198 : 99)) {
        if (m->pin_readonly) panel(v,UI_PIN_READONLY);
        else emit(v,ACT_PIN,0,v->e.y<824);
    } else if (tap(v,40,sleep_y,604,99)) panel(v,UI_SLEEP_CHOICE);
    else if (button(v,197,1110,290,"立即休眠",false)) emit(v,ACT_SLEEP,0,0);
}

static void begin_edit(View *v, bool signature) {
    push(v,UI_EDIT);
    Ui *u=v->u;
    u->tab=signature;
    const char *s=signature ? str(v->m->signature) : str(v->m->username);
    if (!signature && !*s) s="小纸 Pico";
    size_t n=strlen(s);
    if (n>63) {
        n=63;
        while (n && (s[n]&0xc0)==0x80) n--;
    }
    memcpy(u->edit,s,n);
    u->edit[n]=0;
}

static void field_save(View *v, int key) {
    emit(v,ACT_SETTING,key,0);
    strcpy(v->action.text,v->u->edit);
    back(v);
}

static void edit_profile(View *v) {
    Ui *u=v->u;
    size_t n=strlen(u->edit);
    bool file=u->tab>=EDIT_FOLDER;
    size_t limit=file ? 95 : 63;
    bool valid=u->tab==EDIT_SIGNATURE || strspn(u->edit," ")<n;
    if (file && (u->edit[0]=='.' || u->edit[0]==' ' ||
        (n && (u->edit[n-1]==' ' || u->edit[n-1]=='.')) ||
        strpbrk(u->edit,"/\\:*?\"<>|"))) valid=false;
    const char *title=file ? (u->tab==EDIT_FOLDER ? "新建文件夹" : "重命名") :
                        u->tab ? "状态栏签名" : "设备名称";
    heading(v,title,-1);
    outline(v,40,213,604,164,24,10);
    const char *tail=u->edit;
    // Long input scrolls to keep the current insertion point visible.
    if (v->c) {
        while (*tail && measure(v,32,0,tail)>1040) {
            do { tail++; } while ((*tail&0xc0)==0x80);
        }
    }
    lines(v,66,249,552,32,0,tail);
    if (n==0) label(v,66,278,550,28,M,u->tab==EDIT_SIGNATURE ? "留空可清除签名" : "请输入名称");
    if (n>=limit) label(v,40,398,604,24,M,"已达到长度上限");
    else if (file)
        label(v,40,398,604,24,M,valid ? "请保留文件扩展名，不会覆盖同名项目。" : "请输入有效名称。");
    else label(v,40,398,604,24,M,u->tab ? "显示在状态栏和桌钟上。" : "显示在首页和桌钟上。");
    if (button(v,40,478,290,u->tab ? "撤销更改" : "恢复默认",false) ||
        button(v,354,478,290,"清空",false)) {
        if (v->e.x>=354) u->edit[0]=0;
        else if (file) {
            if (u->tab==EDIT_FOLDER) u->edit[0]=0;
            else if (u->tab==EDIT_FILE && (unsigned)u->selected<(unsigned)v->m->file_count)
                snprintf(u->edit,sizeof u->edit,"%s",str(v->m->files[u->selected].name));
            else if (u->tab==EDIT_BOOK && (unsigned)u->selected<(unsigned)v->m->book_count) {
                const char *path=str(v->m->books[u->selected].path);
                const char *name=strrchr(path,'/');
                snprintf(u->edit,sizeof u->edit,"%s",name ? name+1 : path);
            }
        } else if (u->tab) snprintf(u->edit,sizeof u->edit,"%.63s",str(v->m->signature));
        else strcpy(u->edit,"小纸 Pico");
        damage(v,192);
        return;
    }
    static const char *const keyboard[]={"1234567890","QWERTYUIOP","ASDFGHJKL","ZXCVBNM.-_"};
    for (int row=0;row<4;row++) {
        for (int i=0;keyboard[row][i];i++) {
            int x=14+i*66+(row==2 ? 33 : 0), y=603+row*91;
            char c=keyboard[row][i];
            if (c>='A' && c<='Z' && !u->subtab) c+=(char)32;
            char t[2]={c,0};
            outline(v,x,y,58,80,10,12);
            label(v,x,y+24,58,30,C,t);
            if (tap(v,x-4,y-4,66,88) && n<limit) {
                u->edit[n]=c;
                u->edit[n+1]=0;
                damage(v,192);
                return;
            }
        }
    }
    if (button(v,14,974,150,u->subtab ? "abc" : "ABC",false)) {
        u->subtab=!u->subtab;
        damage(v,600);
    } else if (button(v,178,974,320,"空格",false) && n<limit) {
        u->edit[n]=' ';
        u->edit[n+1]=0;
        damage(v,192);
    } else if (button(v,512,974,158,"退格",false) && n) {
        do { n--; } while (n && (u->edit[n]&0xc0)==0x80);
        u->edit[n]=0;
        damage(v,192);
    } else if (confirm_buttons(v,1110,valid ? "保存" : NULL)) {
        if (file) {
            // Rename confirmations identify directory entries (1) or library books (2).
            emit(v,u->tab==EDIT_FOLDER ? ACT_MKDIR : ACT_RENAME,u->selected,u->tab==EDIT_BOOK ? 2 : 1);
            strcpy(v->action.text,u->edit);
            back(v);
        } else field_save(v,u->tab ? SET_SIGNATURE : SET_PROFILE);
    }
}

void begin_date(View *v) {
    const SharedModel *m=v->m;
    push(v,UI_DATE);
    Ui *u=v->u;
    if (m->year>=2000 && m->year<=2099) {
        snprintf(u->edit,sizeof u->edit,"%04d%02d%02d%02d%02d",m->year,
                 bound(m->month,1,12),bound(m->day,1,31),bound(m->hour,0,23),bound(m->minute,0,59));
    } else u->edit[0]=0;
    u->selected=0;
}

static int pair(const char *s) { return (s[0]-'0')*10+(s[1]-'0'); }

static int month_length(const char *s) {
    static const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    int month=bound(pair(s+4),1,12);
    return days[month-1]+(month==2 && pair(s+2)%4==0);
}

static bool valid_time(const char *s) {
    if (strlen(s)!=12 || strspn(s,"0123456789")!=12 ||
        pair(s)!=20 || strcmp(s,"200001010800")<0) return false;
    int month=pair(s+4), day=pair(s+6);
    return month>=1 && month<=12 && day>=1 && day<=month_length(s) &&
           pair(s+8)<24 && pair(s+10)<60;
}

static void adjust_date(char *s, int cursor, int step) {
    int offset=bound(cursor/2,1,5)*2;
    int min=offset==4 || offset==6 ? 1 : 0;
    int high[]={0,99,12,month_length(s),23,59};
    int value=bound(pair(s+offset)+step,min,high[offset/2]);
    if (offset==2) {
        s[0]='2';
        s[1]='0';
    }
    s[offset]='0'+value/10;
    s[offset+1]='0'+value%10;
    if (offset<=4 && pair(s+6)>month_length(s)) {
        int max=month_length(s);
        s[6]='0'+max/10;
        s[7]='0'+max%10;
    }
}

static void date_editor(View *v) {
    Ui *u=v->u;
    int n=(int)strlen(u->edit);
    int cursor=bound(u->selected,0,min_i(n,12));
    bool valid=valid_time(u->edit);
    heading(v,"手动设置",-1);
    label(v,40,202,604,26,M,"本地时间  UTC+8");
    const int xpos[]={65,113,161,209,302,350,443,491,65,113,207,255};
    for (int i=0;i<12;i++) {
        int x=xpos[i], y=i<8 ? 278 : 393;
        if (i==cursor) round_box(v,x-2,y-7,51,80,12,13);
        char t[]={i<n ? u->edit[i] : '-',0};
        label(v,x,y,46,58,C,t);
        if (tap(v,x-1,y-8,48,82)) {
            u->selected=min_i(i,n);
            damage(v,259);
            return;
        }
    }
    label(v,258,300,44,29,M,"年");
    label(v,396,300,44,29,M,"月");
    label(v,537,300,44,29,M,"日");
    label(v,162,395,42,53,C,":");
    outline(v,451,389,192,78,39,10);
    fill(v,546,391,2,74,10);
    icon(v,499,428,31,"minus");
    icon(v,595,428,31,"plus");
    if (n==12 && tap(v,451,389,192,78)) {
        adjust_date(u->edit,cursor,v->e.x<547 ? -1 : 1);
        damage(v,259);
        return;
    }
    const char *hint=n<12 ? "依次输入年、月、日和 24 小时制时间" :
        valid ? "手动保存后将关闭联网自动同步" : "日期或时间无效，请检查输入。";
    label(v,40,500,604,25,C|M,hint);
    const char *keys[]={"1","2","3","4","5","6","7","8","9","清空","0","退格"};
    for (int i=0;i<12;i++) {
        int x=40+i%3*206, y=590+i/3*121;
        outline(v,x,y,192,106,28,11);
        int size=i==9 || i==11 ? 28 : 38;
        label(v,x,y+53-size/2,192,size,C,keys[i]);
        if (!tap(v,x,y,192,106)) continue;
        if (i==9) {
            u->edit[0]=0;
            u->selected=0;
        } else if (i==11) {
            if (cursor) {
                memmove(u->edit+cursor-1,u->edit+cursor,n-cursor+1);
                u->selected=cursor-1;
            }
        } else if (cursor<12) {
            u->edit[cursor]=keys[i][0];
            if (cursor==n) u->edit[cursor+1]=0;
            u->selected=cursor+1;
        }
        damage(v,259);
        return;
    }
    if (confirm_buttons(v,1110,valid ? "保存时间" : NULL)) field_save(v,SET_DATE);
}
