#include "view.h"

static void update_tab(View *v, int tab, int y) {
    if (tab<0 || tab==v->u->tab) return;
    v->u->tab=tab;
    v->u->page=0;
    v->u->selected=-1;
    damage(v,y);
}

static void picture(View *v, int x, int y, int w, int h, const SharedEntry *entry) {
    round_box(v,x,y,w,h,8,14);
    if (v->c && v->c->image)
        v->c->image(v->c->ctx,x,y,w,h,entry->path);
}

static void gallery(View *v) {
    Ui *u=v->u;
    int count=v->m->gallery_count;
    const SharedEntry *images=v->m->gallery;
    if (u->route==UI_PHOTO) {
        if (u->page>=count) {
            heading(v,"图片不可用",-1);
            return;
        }
        heading(v,images[u->page].name,-1);
        picture(v,40,194,604,879,images+u->page);
        pager(v,40,&u->page,count);
        flip(v,&u->page,direction(v),count,80);
        bool chosen=!v->m->lock_style && *str(v->m->image) &&
                    !strcmp(v->m->image,str(images[u->page].path));
        if (chosen) label(v,354,1148,290,26,C|M,v->m->pin_set ? "密码保护中，已隐藏" : "当前锁屏");
        else {
            if (button(v,354,1126,290,"设为锁屏",false)) panel(v,UI_WALLPAPER);
        }
        return;
    }
    heading(v,"图库",count);
    icon(v,55,212,28,"files");
    label(v,88,197,360,28,M,"图片");
    layout_switch(v,183,u->gallery_rows);
    int per=u->gallery_rows ? 6 : 4;
    int page=bound(u->page,0,pages(count,per)-1);
    if (tap(v,480,178,170,70)) {
        u->gallery_rows=v->e.x>=565;
        u->page=page*per/(u->gallery_rows ? 6 : 4);
        damage(v,178);
        return;
    }
    if (!count) label(v,40,591,604,30,C|M,"暂无图片");
    for (int i=0;i<per && page*per+i<count;i++) {
        int idx=page*per+i;
        int x=u->gallery_rows ? 40 : 40+(i%2)*314;
        int y=u->gallery_rows ? 270+138*i : 274+(i/2)*375;
        if (u->gallery_rows) {
            picture(v,x,y,112,118,images+idx);
            label(v,174,y+42,464,29,0,images[idx].name);
        } else {
            picture(v,x,y,290,280,images+idx);
            label(v,x,y+294,290,27,0,images[idx].name);
        }
        if (tap(v,x,y,u->gallery_rows ? 604 : 290,u->gallery_rows ? 138 : 350)) {
            push(v,UI_PHOTO);
            u->page=idx;
            return;
        }
    }
    if (count>per) pager(v,197,&u->page,pages(count,per));
    flip(v,&u->page,direction(v),pages(count,per),266);
}

static void fonts(View *v) {
    Ui *u=v->u;
    int count=v->m->font_count;
    int system=v->m->system_font_index;
    bool reader=u->depth && u->stack[u->depth-1].route==UI_READER;
    int active=v->m->embedded_font ? -1 : v->m->active_font_index;
    bool pending=u->selected>=0 && u->selected<count && u->selected!=active;
    bool ready=pending && v->m->preview_font_index==u->selected;
    // On re-entry or a failed preview, render the face actually used by the reader.
    int face=ready ? UI_SAMPLE : UI_BODY;
    int shown=ready ? u->selected : active;
    heading(v,"字体册",count);
    label(v,418,103,226,28,R,"获取阅读字体");
    if (tap(v,418,75,226,90)) {
        push(v,UI_GET_FONT);
        emit(v,ACT_STORAGE,0,0);
        return;
    }
    outline(v,40,212,240,240,1,10);
    if (u->tab) {
        fill(v,159,214,2,236,13);
        fill(v,42,331,236,2,13);
    }
    label(v,50,240,220,180,C|face,"永");
    label(v,321,236,320,48,face,"明月松间照");
    label(v,321,314,320,48,face,"清泉石上流");
    label(v,321,396,320,31,face,"Aa Bb   012345");
    if (pending && !ready) label(v,40,472,604,24,M|C,"字体无法预览，仍使用当前阅读字体");
    else if (v->m->embedded_font && !ready) label(v,40,472,604,24,M|C,"书内字体（仅本书）");
    else if (shown>=0 && shown<count)
        label(v,40,472,604,24,M|C,v->m->fonts[shown].name);
    static const char *const options[]={"字体","试排"};
    int choice=tabs(v,40,520,604,2,options,u->tab);
    if (choice>=0) {
        u->tab=choice;
        damage(v,212);
        return;
    }
    if (u->tab) {
        const char *sample[]={"山居秋暝  王维","空山新雨后，天气晚来秋。","明月松间照","清泉石上流"};
        int sizes[]={28,36,44,54};
        for (int i=0;i<4;i++) {
            char t[8];
            snprintf(t,sizeof t,"%d",sizes[i]);
            label(v,40,654+103*i,66,25,M,t);
            label(v,120,650+103*i,524,sizes[i],face,sample[i]);
        }
    } else {
        if (!count) label(v,40,806,604,30,C|M,"未发现可用字体");
        for (int i=0;i<3 && u->page*3+i<count;i++) {
            int idx=u->page*3+i, y=615+i*146;
            const SharedEntry *f=v->m->fonts+idx;
            int entry_face=idx==active ? UI_BODY : idx==shown ? UI_SAMPLE : 0;
            label(v,40,y+35,80,52,C|entry_face,"字");
            label(v,146,y+30,420,29,0,f->name);
            const char *usage=idx==active && idx==system ? "系统和阅读使用中" :
                              idx==system ? "系统使用中" : idx==active ? "阅读使用中" :
                              f->internal ? "内置" : "存储卡";
            label(v,146,y+78,420,24,M,usage);
            if (idx==shown) icon(v,606,y+64,28,"check");
            fill(v,40,y+142,604,1,13);
            if (tap(v,40,y,604,144)) {
                u->selected=idx;
                emit(v,ACT_PREVIEW_FONT,idx,0);
                return;
            }
        }
        if (count>3) pager(v,40,&u->page,pages(count,3));
        flip(v,&u->page,direction(v),pages(count,3),596);
    }
    // A current reading face can still be assigned to the system.
    bool can_assign=!reader && u->selected>=0 && u->selected<count &&
                    u->selected==active && active!=system && v->m->preview_font_index==active;
    if (ready || can_assign) {
        if (button(v,354,1126,290,reader ? "应用到阅读" : "应用字体",true)) {
            if (reader) emit(v,ACT_FONT,u->selected,FONT_READING);
            else panel(v,UI_APPLY_FONT);
        }
    } else if (count>0) {
        label(v,354,1148,290,26,C|M,pending ? "预览不可用" :
              !reader && active==system && active>=0 ? "系统和阅读使用中" : "阅读使用中");
    }
}

static void apply_font(View *v) {
    const SharedModel *m=v->m;
    int i=v->u->selected;
    if (i<0 || i>=m->font_count || i!=m->preview_font_index) {
        sheet(v,"预览已失效");
        label(v,40,986,604,28,M,"请返回字体册，重新选择字体。");
        return;
    }
    char title[160];
    const char *name=str(m->fonts[i].name);
    if (strlen(name)+16<sizeof title) snprintf(title,sizeof title,"应用「%s」",name);
    else strcpy(title,"应用所选字体");
    sheet(v,title);
    for (int j=0;j<2;j++) {
        int y=934+j*96;
        bool active=i==(j ? m->active_font_index : m->system_font_index);
        label(v,98,y+31,278,30,0,j ? "阅读字体" : "系统字体");
        icon(v,58,y+48,32,j ? "book" : "settings");
        if (active) label(v,380,y+32,264,28,R|M,"使用中");
        else icon(v,629,y+48,23,"chevron_right");
        if (!j) fill(v,40,y+95,604,1,13);
        if (!active && tap(v,40,y,604,96)) {
            emit(v,ACT_FONT,i,j ? FONT_READING : FONT_SYSTEM);
            back(v);
            return;
        }
    }
}

static bool importable(const SharedEntry *e) {
    const char *p=strrchr(str(e->name),'.');
    if (e->directory || !p) return false;
    char ext[6]={0};
    if (strlen(p)>5) return false;
    for (int i=0;p[i];i++) ext[i]=(char)(p[i]|32);
    return !strcmp(ext,".epub") || !strcmp(ext,".txt");
}

static void file_glyph(View *v, int mid, const char *name) {
    outline(v,46,mid-39,60,78,7,5);
    const char *ext=strrchr(str(name),'.');
    if (ext && ext[1]) {
        char tag[5]={0};
        for (int i=0;i<4 && ext[i+1];i++) {
            unsigned char c=(unsigned char)ext[i+1];
            if (c>=128) break;
            tag[i]=(char)(c>='a' && c<='z' ? c-32 : c);
        }
        label(v,48,mid+3,56,16,C,tag);
    }
    fill(v,87,mid-39,19,19,15);
    for (int i=0;i<19;i++) fill(v,86+i,mid-39+i,3,3,5);
}

static bool target_ready(const SharedModel *m, int dest) {
    return m->import_target!=IMPORT_NONE && (dest==IMPORT_SD ? m->sd_ready :
                                              dest==IMPORT_INTERNAL && m->internal_ready);
}

static void disabled_button(View *v, int x, int y, const char *text) {
    outline(v,x,y,290,72,36,12);
    label(v,x+8,y+22,274,27,C|M,text);
}

static void import_target(View *v) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    int single;
    int n=selected_count(u,m->file_count,&single);
    int dest=u->sheet_page;
    bool ready=n>0 && target_ready(m,dest);
    for (int i=0;ready && i<m->file_count;i++) {
        if (!ui_marked(u,i)) continue;
        const SharedEntry *file=m->files+i;
        if (!importable(file) || !(file->internal ? m->internal_ready : m->sd_ready)) ready=false;
    }
    char title[48];
    snprintf(title,sizeof title,"导入 %d 本图书",n);
    sheet(v,title);
    label(v,40,737,604,26,M,ready ? "选择复制位置，同名文件将跳过。" :
          target_ready(m,dest) ? "所选文件不可用，请重新选择。" : "请重新选择可用的存储位置。");
    for (int i=0;i<2;i++) {
        int target=i ? IMPORT_INTERNAL : IMPORT_SD, y=823+i*95;
        bool available=target_ready(m,target);
        label(v,40,y+31,355,29,available ? 0 : M,i ? "内置 / books" : "TF 卡 / books");
        if (!available) label(v,399,y+33,245,26,R|M,"不可用");
        else if (target==dest) icon(v,622,y+45,32,"check");
        fill(v,40,y+94,604,1,13);
        if (available && tap(v,40,y,604,95)) {
            u->sheet_page=target;
            damage(v,737);
            return;
        }
    }
    if (!ready) disabled_button(v,354,1044,"无法导入");
    if (confirm_buttons(v,1044,ready ? "确认导入" : NULL)) {
        emit(v,n==1 ? ACT_IMPORT : ACT_BATCH_IMPORT,n==1 ? single : 0,dest);
        if (n==1) ui_clear_selection(u);
        back(v);
    }
}

static void import_footer(View *v, int count, int per) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    int n=selected_count(u,count,NULL);
    int dest=m->import_target;
    bool ready=target_ready(m,dest);
    char summary[42],start[42];
    snprintf(summary,sizeof summary,"已选 %d 本",n);
    snprintf(start,sizeof start,"导入 %d 本",n);
    label(v,40,1055,394,25,M,!ready ? "无可用存储位置" :
        dest==IMPORT_SD ? "复制到 TF 卡 / books" : "复制到内置 / books");
    label(v,434,1055,210,25,R|M,summary);
    if (count<=per) {
        if (button(v,40,1126,290,"取消",false)) back(v);
    }
    if (n && ready) {
        if (button(v,354,1126,290,start,true)) {
            panel(v,UI_IMPORT_TARGET);
            u->sheet_page=dest;
        }
    } else disabled_button(v,354,1126,"导入图书");
}

static void files(View *v, bool importing) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    bool paste=!importing && *str(m->clipboard);
    bool library=!importing && u->tab==0 && !paste;
    bool parent=!library && *str(m->directory);
    int count=library ? m->book_count : m->file_count;
    if (!importing) {
        static const char *const kinds[]={"文库","图片","字体","目录"};
        heading(v,paste ? (m->moving ? "移动到" : "复制到") : "文件",-1);
        if (paste) {
            label(v,40,184,438,28,0,m->clipboard);
            label(v,503,184,141,28,R,"取消");
            if (tap(v,500,159,146,76)) {
                emit(v,ACT_PASTE,0,0);
                return;
            }
        } else {
            outline(v,580,85,64,64,32,11);
            icon(v,612,117,31,"more");
            if (tap(v,565,79,91,80)) {
                panel(v,UI_FILE_TOOLS);
                return;
            }
            int which=tabs(v,40,173,604,4,kinds,u->tab);
            if (which==1 || which==2) {
                push(v,which==1 ? UI_GALLERY : UI_FONTS);
                return;
            }
            update_tab(v,which,173);
            if (which>=0) return;
        }
    }
    if (parent) icon(v,56,290,24,"back");
    int left=parent ? 86 : 40;
    label(v,left,276,(importing ? 486 : 644)-left,26,M,
          library ? "全部来源" : parent ? m->directory : "存储位置");
    if (parent && tap(v,40,248,importing ? 446 : 604,80)) {
        ui_clear_selection(u);
        u->page=0;
        emit(v,ACT_FILE,-1,0);
        return;
    }
    int per=importing ? 5 : 6;
    int height=importing ? 138 : 123;
    int page=bound(u->page,0,pages(count,per)-1);
    int first=page*per, end=min_i(first+per,count);
    if (!count) label(v,40,637,604,28,M|C,
        importing && !m->sd_ready && !parent ? "存储卡未挂载" : "暂无文件");
    if (importing) {
        int available=0, marked=0;
        for (int i=first;i<end;i++) if (importable(m->files+i)) {
            available++;
            if (ui_marked(u,i)) marked++;
        }
        if (available) {
            label(v,486,276,158,26,R,available==marked ? "取消本页" : "本页全选");
            if (tap(v,486,248,158,80)) {
                for (int i=first;i<end;i++) {
                    if (importable(m->files+i) && ui_marked(u,i)==(marked==available))
                        toggle_selection(u,i);
                }
                damage(v,248);
                return;
            }
        }
    }
    for (int idx=first;idx<end;idx++) {
        int y=338+(idx-first)*height;
        const SharedEntry *e=library ? NULL : m->files+idx;
        const SharedBook *b=library ? m->books+idx : NULL;
        char t[62];
        uint64_t size=library ? b->size : e->size;
        bool dir=e && e->directory;
        const char *name=library ? str(b->path) : str(e->name);
        const char *leaf=strrchr(name,'/');
        if (leaf) name=leaf+1;
        if (library && !*name) name=b->title;
        if (dir) {
            icon(v,62,y+height/2,33,"files");
            label(v,105,y+height/2-15,470,29,0,name);
            icon(v,610,y+height/2,24,"chevron_right");
        } else {
            bool internal=library ? b->internal : e->internal;
            const char *source=internal ? "内置" : "TF 卡";
            if (size>=1048576) {
                unsigned long long kib=size/1024;
                snprintf(t,sizeof t,"%s  ·  %llu.%llu MB",source,kib/1024,kib%1024*10/1024);
            } else snprintf(t,sizeof t,"%s  ·  %llu KB",source,(unsigned long long)(size/1024));
            file_glyph(v,y+height/2,name);
            label(v,140,y+height/2-38,430,29,0,name);
            label(v,140,y+height/2+9,430,24,M,t);
            if (importing && importable(e)) checkbox(v,610,y+height/2,ui_marked(u,idx));
            else if (importing) label(v,567,y+height/2-12,82,21,M|R,"不支持");
            else if (!paste) icon(v,610,y+height/2,29,"more");
        }
        fill(v,40,y+height-1,604,1,13);
        if (!importing && !paste && !dir &&
            (tap(v,568,y,76,height) || hold(v,40,y,604,height))) {
            u->selected=idx;
            panel(v,UI_FILE_ACTION);
            return;
        }
        if (!tap(v,40,y,604,height)) continue;
        if (dir) {
            ui_clear_selection(u);
            u->page=0;
            emit(v,ACT_FILE,idx,0);
        } else if (importing) {
            if (importable(e)) {
                toggle_selection(u,idx);
                damage(v,248);
            }
        } else if (!paste) emit(v,library ? ACT_OPEN_BOOK : ACT_FILE,idx,0);
        return;
    }
    if (count>per) pager(v,40,&u->page,pages(count,per));
    flip(v,&u->page,direction(v),pages(count,per),248);
    if (importing) {
        import_footer(v,count,per);
    } else if (paste) {
        if (!parent) label(v,354,1145,290,25,C|M,"请选择存储位置");
        else {
            if (button(v,354,1126,290,m->moving ? "移动到这里" : "粘贴到这里",true))
                emit(v,ACT_PASTE,0,1);
        }
    } else {
        int x=count>per ? 354 : 197;
        if (button(v,x,1126,290,"传输文件",false)) push(v,UI_TRANSFER);
    }
}

// SD belongs to the host while USB is active. Never draw a file-backed view here.
enum { USB_LEFT=100, USB_WIDTH=484, USB_Y=1022 };
bool ui_usb_confirm(const SharedModel *m, SharedEvent e) {
    return m->usb_active && e.type==EV_LONG_PRESS && e.x>=USB_LEFT &&
           e.x<USB_LEFT+USB_WIDTH && e.y>=USB_Y && e.y<USB_Y+72;
}

static void usb_devices(View *v, int y) {
    round_box(v,158,y-71,93,142,12,1);
    round_box(v,162,y-67,85,134,9,15);
    outline(v,169,y-60,71,110,3,2);
    round_box(v,200,y+54,10,10,5,2);
    fill(v,278,y-2,54,5,1);
    for (int i=0;i<24;i++) {
        fill(v,331-i,y-i-2,5,5,1);
        fill(v,331-i,y+i-2,5,5,1);
    }
    round_box(v,365,y-60,154,109,9,1);
    round_box(v,370,y-55,144,99,5,15);
    round_box(v,352,y+54,180,9,5,1);
}

void ui_usb(const UiCanvas *c, const SharedModel *m) {
    View view={.m=m,.c=c}, *v=&view;
    fill(v,0,0,W,H,15);
    if (!m->usb_active) return;
    label(v,40,107,604,40,C,"USB 传输");
    usb_devices(v,343);
    label(v,40,477,604,35,C,m->usb_fault ? "USB 传输异常中断" : "USB 存储卡共享");
    label(v,40,553,604,27,C|M,m->usb_fault ? "读写已停用，数据可能不完整。" : "本机已暂停读写，请在主机上打开存储卡。");
    fill(v,40,673,604,1,12);
    label(v,40,753,604,32,C,"完成后先在主机上安全弹出");
    label(v,40,820,604,27,C,"若未自动退出，确认读写结束后长按断开。");
    label(v,40,881,604,26,C|M,"直接拔线可能损坏文件。");
    button(v,USB_LEFT,USB_Y,USB_WIDTH,"已安全弹出，长按断开",true);
}

static bool usb_allowed(const SharedModel *m) {
    return m->usb_available && m->sd_ready && !m->transferring && !m->usb_active;
}

static void usb_setup(View *v) {
    const SharedModel *m=v->m;
    usb_devices(v,407);
    if (!usb_allowed(m)) {
        label(v,40,546,604,32,C,!m->sd_ready ? "存储卡未挂载" : "请先停止无线传书");
        if (button(v,197,1126,290,"返回",false)) back(v);
        return;
    }
    label(v,40,537,604,34,C,"通过 USB 共享存储卡");
    label(v,40,617,604,27,C|M,"请用数据线连接可信的电脑或手机。");
    label(v,40,751,604,29,C,"主机可以读写整张存储卡");
    label(v,40,815,604,26,C,"仅共享存储卡，设备内置存储不开放。");
    label(v,40,868,604,26,C,"请先备份重要文件，完成后在主机上弹出。");
    if (button(v,USB_LEFT,USB_Y,USB_WIDTH,"准备共享",true)) panel(v,UI_USB_CONFIRM);
}

static void transfer(View *v) {
    static const char *const modes[]={"本地文件","无线传书","USB 传输"};
    static const char *const links[]={"设备热点","已有 Wi-Fi"};
    Ui *u=v->u;
    const SharedModel *m=v->m;
    heading(v,u->route==UI_IMPORT ? "导入图书" : "传输文件",-1);
    int dest=tabs(v,40,173,604,3,modes,u->tab);
    if (dest>=0 && dest!=u->tab) {
        if (m->transferring) emit(v,ACT_TRANSFER,m->transfer_mode,0);
        ui_clear_selection(u);
        update_tab(v,dest,173);
        return;
    }
    if (!u->tab) {
        files(v,true);
        return;
    }
    if (u->tab==2 && m->usb_available) {
        usb_setup(v);
        return;
    }
    if (u->tab==2 || !m->transfer_available) {
        icon(v,342,484,76,u->tab==2 ? "transfer" : "wifi");
        label(v,40,604,604,32,C,u->tab==2 ? "USB 传输暂不可用" : "无线传书暂不可用");
        if (button(v,197,1126,290,"返回",false)) back(v);
        return;
    }
    int mode=m->transferring ? m->transfer_mode : u->subtab+1;
    int choice=tabs(v,84,286,516,2,links,mode-1);
    if (choice>=0 && !m->transferring) {
        u->subtab=choice;
        damage(v,286);
        return;
    }
    icon(v,342,464,72,"wifi");
    if (m->transferring) {
        char count[40];
        label(v,40,548,604,32,C,m->transfer_ready ? "传书服务已开启" : "正在连接");
        label(v,40,626,604,29,C,m->transfer_ssid);
        if (mode==1 && *str(m->transfer_password)) {
            label(v,40,689,180,25,M,"热点密码");
            label(v,227,689,417,26,R,m->transfer_password);
        }
        if (m->transfer_ready) label(v,40,759,604,28,C,m->transfer_url);
        snprintf(count,sizeof count,"已接收 %d 个文件",m->received_count);
        label(v,40,826,604,25,C|M,count);
        label(v,40,918,604,25,C|M,"切换网络前，请先停止传输。");
        if (button(v,197,1126,290,"停止传输",true)) emit(v,ACT_TRANSFER,mode,0);
    } else {
        label(v,40,548,604,32,C,mode==1 ? "开启设备热点" : "使用已有 Wi-Fi");
        label(v,40,636,604,26,C|M,mode==1 ? "开启后，手机或电脑可连接设备热点。" : "仅在信任的局域网内开启。");
        label(v,40,770,604,29,C,"开启前请确认网络可信");
        lines(v,70,838,544,26,0,"能访问传书网页的人可以上传和删除文件。离开此页将停止传输。");
        if (button(v,197,1126,290,"开启传输",true)) emit(v,ACT_TRANSFER,mode,1);
    }
}

void apps(View *v) {
    if (tap(v,28,75,88,85)) {
        back(v);
        return;
    }
    switch (v->u->route) {
    case UI_PHOTO: case UI_GALLERY: gallery(v); break;
    case UI_FONTS: fonts(v); break;
    case UI_IMPORT: case UI_TRANSFER: transfer(v); break;
    case UI_FILES: files(v,false); break;
    default: settings(v); break;
    }
}

static const char *file_name(View *v) {
    int i=v->u->selected;
    if (v->u->tab==3) return (unsigned)i<(unsigned)v->m->file_count ? v->m->files[i].name : NULL;
    if ((unsigned)i>=(unsigned)v->m->book_count) return NULL;
    const char *path=str(v->m->books[i].path);
    const char *end=strrchr(path,'/');
    return end ? end+1 : path;
}

void file_panel(View *v) {
    if (v->u->panel==UI_APPLY_FONT) {
        apply_font(v);
        return;
    }
    if (v->u->panel==UI_IMPORT_TARGET) {
        import_target(v);
        return;
    }
    if (v->u->panel==UI_USB_CONFIRM) {
        bool ready=usb_allowed(v->m) && v->u->tab==2 &&
                   (v->u->route==UI_IMPORT || v->u->route==UI_TRANSFER);
        sheet(v,ready ? "允许主机读写整张存储卡？" : "USB 传输暂不可用");
        label(v,40,969,604,27,M,"主机可查看、修改和删除卡内所有文件。");
        label(v,40,1011,604,27,M,"包括私人文件和本机保存在卡上的数据。");
        if (confirm_buttons(v,1100,ready ? "确认共享" : NULL)) {
            emit(v,ACT_TRANSFER,3,1);
            back(v);
        }
        return;
    }
    Ui *u=v->u;
    const SharedModel *m=v->m;
    bool library=u->tab==0;
    if (u->panel==UI_FILE_TOOLS) {
        bool folder=!library && *str(m->directory);
        sheet(v,"文件管理");
        item(v,779,"plus","新建文件夹",folder ? "" : "先进入目录");
        item(v,878,"transfer","恢复回收站",m->can_restore ? m->trash_name : "此处为空");
        item(v,977,"wifi","传输文件","");
        item(v,1076,"files","重新扫描","");
        if (folder && tap(v,40,779,604,99)) {
            panel(v,UI_CLOSED);
            push(v,UI_EDIT);
            u->tab=EDIT_FOLDER;
            u->edit[0]=0;
        } else if (m->can_restore && tap(v,40,878,604,99)) panel(v,UI_RESTORE);
        else if (tap(v,40,977,604,198)) {
            panel(v,UI_CLOSED);
            if (v->e.y<1076) push(v,UI_TRANSFER);
            else emit(v,ACT_RESCAN,0,0);
        }
        return;
    }
    bool restore=u->panel==UI_RESTORE;
    const char *name=restore ? m->trash_name : file_name(v);
    if (!name || u->panel==UI_NAME_LIMIT) {
        sheet(v,"无法编辑");
        lines(v,40,968,604,27,M,"文件不存在或名称超过 95 字节。");
        if (button(v,40,1092,604,"返回",false)) back(v);
        return;
    }
    if (restore || u->panel==UI_TRASH) {
        sheet(v,restore ? "恢复至原文件夹？" : "移至回收站？");
        lines(v,40,963,604,27,M,name);
        if (confirm_buttons(v,1092,restore ? "确认恢复" : "确认移入")) {
            if (restore && m->can_restore) emit(v,ACT_RESTORE,0,1);
            if (!restore) emit(v,library ? ACT_TRASH_BOOK : ACT_TRASH,u->selected,1);
            panel(v,UI_CLOSED);
        }
        return;
    }
    sheet(v,name);
    static const char *const names[]={"打开","复制到","移动到","重命名","移至回收站"};
    static const char *const icons[]={"book","files","transfer","style","more"};
    for (int i=0;i<5;i++) {
        int y=683+i*99;
        item(v,y,icons[i],names[i],"");
        if (!tap(v,40,y,604,99)) continue;
        if (i==4) {
            panel(v,UI_TRASH);
            return;
        }
        panel(v,UI_CLOSED);
        if (i==0) emit(v,library ? ACT_OPEN_BOOK : ACT_FILE,u->selected,0);
        else if (i==1 || i==2) {
            emit(v,i==1 ? ACT_COPY : ACT_MOVE,u->selected,library);
            u->page=0;
            u->tab=3;
        } else if (strlen(name)>=sizeof u->edit) panel(v,UI_NAME_LIMIT);
        else {
            int index=u->selected;
            push(v,UI_EDIT);
            u->selected=index;
            u->tab=library ? EDIT_BOOK : EDIT_FILE;
            strcpy(u->edit,name);
        }
        return;
    }
}
