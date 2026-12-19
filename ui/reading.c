#include "view.h"

static void ribbon(View *v, int x) {
    fill(v,x,0,24,66,0);
    for (int i=0;i<12;i++) {
        fill(v,x,66+i,12-i,1,0);
        fill(v,x+12+i,66+i,12-i,1,0);
    }
}

static const char *book_title(const SharedModel *m) {
    if (*m->page->book_title) return m->page->book_title;
    int i=m->current_book;
    if (i>=0 && i<m->book_count && *str(m->books[i].title)) return m->books[i].title;
    return "未命名图书";
}

static void paint_page(View *v, const RdPage *p, int first, int end, bool finish);

void reading(View *v) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    const RdPage *p=m->page;
    int w=v->landscape ? H : W, h=v->landscape ? W : H;
    if (!p) {
        label(v,40,h/2-38,w-80,29,C,"无法读取当前图书");
        if (tap(v,0,0,w,h)) back(v);
        return;
    }
    if (!v->c) {
        int step=direction(v);
        if (v->e.type==EV_MENU) panel(v,UI_MENU);
        else if (v->e.type==EV_TOC) panel(v,UI_TOC);
        else if (v->e.type==EV_BOOKMARK || tap(v,w-120,0,120,110) || hold(v,0,0,w,h))
            emit(v,ACT_TOGGLE_MARK,0,0);
        else if (step) emit(v,ACT_TURN,0,step);
        else if (tap(v,0,0,w,h)) {
            int edge=208*w/W;
            if (v->e.x>=edge && v->e.x<w-edge) panel(v,UI_MENU);
            else {
                int delta=v->e.x<edge ? -1 : 1;
                emit(v,ACT_TURN,0,u->reverse_taps ? -delta : delta);
            }
        }
        return;
    }
    paint_page(v,p,0,p->line_count,true);
}

// Idle prepainting and the live page use exactly the same text geometry.
void ui_reader_slice(Ui *u,const UiCanvas *canvas,const SharedModel *m,const RdPage *p,
                     int first,int end,bool finish) {
    View v={.u=u,.m=m,.c=canvas,.landscape=wide_body(u,m)};
    if (!first) fill(&v,0,0,v.landscape ? H : W,v.landscape ? W : H,15);
    paint_page(&v,p,first,end,finish);
}

// Count characters, not UTF-8 bytes. A short title should not outweigh the body.
static UiArtMode page_art(const RdPage *p) {
    if (!p->image_background) return UI_ART_FIT;
    int balance=0;
    for (int i=0;i<p->line_count && i<RD_LINES;i++) {
        const RdLine *line=p->lines+i;
        if ((line->flags&RD_LINE_RULE) || i+1==p->caption2_line) continue;
        int weight=(line->flags&RD_LINE_WHITE) ? 1 : -1;
        for (const unsigned char *s=(const unsigned char *)line->text;*s;s++)
            if (*s>32 && (*s&0xc0)!=0x80) balance+=weight;
    }
    return balance>0 ? UI_ART_DARK : balance<0 ? UI_ART_LIGHT : UI_ART_BACKGROUND;
}

static bool draw_picture(View *v,const char *path,int x,int y,int w,int h,UiArtMode mode) {
    int width=v->landscape ? H : W, height=v->landscape ? W : H;
    if (!*path || w<=0 || h<=0 || x<0 || y<0 || w>width-x || h>height-y ||
        (v->u->panel!=UI_QUICK && y>=panel_top(v->u->panel))) return false;
    if (v->c->illustration) return v->c->illustration(v->c->ctx,x,y,w,h,path,mode);
    if (v->c->image) v->c->image(v->c->ctx,x,y,w,h,path);
    return false;
}

// A left label and a right illustration may share a baseline. Test the
// aligned text center against each decoded rectangle, never just the row.
static bool on_art(View *v,const RdPage *p,const RdLine *line,int width,bool shown,bool shown2) {
    if (!(line->flags&RD_LINE_WHITE) || !(shown || shown2)) return false;
    int x=line->x+width/2, y=line->y+line->font_px/2;
    if (!(line->flags&(RD_LINE_RULE|RD_LINE_CENTER))) {
        int ink=min_i(width,measure(v,line->font_px,UI_BODY,line->text));
        if (line->flags&RD_LINE_RIGHT) x=line->x+width-ink/2;
        else if (!line->width) x=line->x+ink/2;
    }
    return (shown && x>=p->image_x && x<p->image_x+p->image_w &&
            y>=p->image_y && y<p->image_y+p->image_h) ||
           (shown2 && x>=p->image2_x && x<p->image2_x+p->image2_w &&
            y>=p->image2_y && y<p->image2_y+p->image2_h);
}

static void paint_page(View *v,const RdPage *p,int first,int end,bool finish) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    RdStyle style=m->style;
    int w=v->landscape ? H : W, h=v->landscape ? W : H;
    const char *book=book_title(m);
    bool covered=u->panel && u->panel!=UI_QUICK;
    const char *chapter=strcmp(p->title,book) ? p->title : "";
    // Menus stay upright. Do not squeeze wide, pre-broken lines into a portrait sheet.
    if (u->panel && (m->reader_rotation&1)) {
        label(v,40,42,604,36,0,book);
        lines(v,40,104,604,26,M,chapter);
        if (u->panel==UI_MENU) {
            icon(v,342,375,84,"book");
            label(v,40,486,604,28,C|M,"关闭菜单后继续横屏阅读");
        }
        return;
    }
    if (!first && style.header && !m->pure) {
        bool chapter_above=(!style.footer || u->show_battery) && *chapter;
        label(v,40,24,w-120,26,M,chapter_above ? chapter : book);
        if (p->bookmarked) ribbon(v,w-64);
    }
    // Lay out the full image below the sheet to preserve its aspect ratio.
    bool shown=draw_picture(v,p->illustration,p->image_x,p->image_y,p->image_w,p->image_h,
                            page_art(p));
    bool shown2=draw_picture(v,p->illustration2,p->image2_x,p->image2_y,p->image2_w,p->image2_h,UI_ART_FIT);
    for (int i=first;i<end && i<RD_LINES;i++) {
        const RdLine *line=p->lines+i;
        if (covered && line->y+line->font_px+3>=panel_top(u->panel)) continue;
        int width=line->width>0 ? line->width : w-style.margin-line->x;
        bool white=on_art(v,p,line,width,shown,shown2);
        bool dim=line->flags&RD_LINE_DIM;
        if (line->flags&RD_LINE_RULE) {
            fill(v,line->x,line->y,line->width,2,white ? 15 : dim ? 8 : 0);
            continue;
        }
        int flags=UI_BODY | (style.bold ? UI_BOLD : 0);
        if (white) flags|=UI_WHITE;
        else if (dim) flags|=UI_MUTED;
        if (line->flags&RD_LINE_ITALIC) flags|=UI_ITALIC;
        if (line->flags&RD_LINE_UNDERLINE) flags|=UI_UNDERLINE;
        if (line->flags&RD_LINE_CENTER) flags|=C;
        else if (line->flags&RD_LINE_RIGHT) flags|=R;
        else if (line->width>0) flags|=UI_JUSTIFY;
        const char *text=line->text;
        static const char placeholder[]="〔插图〕";
        if (((shown && i+1==p->caption_line) || (shown2 && i+1==p->caption2_line)) &&
            !strncmp(text,placeholder,sizeof placeholder-1)) {
            text+=sizeof placeholder-1;
            flags&=~UI_JUSTIFY;
        }
        label(v,line->x,line->y,width,line->font_px,flags,text);
    }
    if (finish && style.footer && !m->pure && !covered) {
        char t[40];
        if (u->show_battery) {
            clock_text(m,t);
            label(v,40,h-50,105,25,M,t);
            if (m->battery>=0) {
                snprintf(t,sizeof t,"%d%%",m->battery);
                label(v,150,h-50,100,25,M,t);
            }
        }
        int value=bound(p->progress,0,1000);
        snprintf(t,sizeof t,"%d.%d%%",value/10,value%10);
        int width=max_i(78,measure(v,26,M,t)+3);
        int bar=w-40-width-75;
        if (!u->show_battery) label(v,40,h-52,bar-54,26,M,style.header ? chapter : p->title);
        progress(v,bar,h-40,62,value);
        label(v,w-40-width,h-52,width,26,R|M,t);
    }
}

static void page_count(const RdPage *p, char *dst, size_t cap) {
    if (p->page_count) snprintf(dst,cap,"%u / %u",(unsigned)p->page_number,(unsigned)p->page_count);
    else snprintf(dst,cap,"页数计算中");
}

static void menu(View *v) {
    const RdPage *p=v->m->page;
    char t[48];
    icon(v,64,883,34,"back");
    label(v,102,866,294,34,0,book_title(v->m));
    icon(v,447,883,34,"search");
    if (p->bookmarked) round_box(v,506,860,46,46,12,10);
    icon(v,529,883,34,"bookmark");
    icon(v,609,883,34,"info");
    outline(v,36,945,612,86,43,11);
    round_box(v,38,947,608,82,41,14);
    if (p->page_count) {
        int w=(int)(608ull*p->page_number/p->page_count);
        w=bound(w,0,608);
        round_box(v,38,947,w,82,41,12);
        if (w>=82 && w<=567) fill(v,38+w-41,947,41,82,12);
    }
    icon(v,80,988,26,"chevron_left");
    icon(v,604,988,26,"chevron_right");
    page_count(p,t,sizeof t);
    char chapter[RD_TITLE];
    size_t n=strcspn(p->title," ");
    if (n>=sizeof chapter) n=sizeof chapter-1;
    memcpy(chapter,p->title,n);
    chapter[n]=0;
    const char *name=p->title[0] && !strncmp(p->title,"第",3) && n>3 ? chapter : p->title;
    int title_width=min_i(248,measure(v,28,0,name)+2);
    int page_width=min_i(164,measure(v,28,0,t)+2);
    int start=(W-title_width-page_width-23)/2;
    label(v,start,973,title_width,28,R,name);
    label(v,start+title_width+23,973,page_width,28,0,t);
    if (tap(v,30,833,374,97)) {
        panel(v,UI_CLOSED);
        back(v);
    } else if (tap(v,490,833,78,97)) emit(v,ACT_TOGGLE_MARK,0,0);
    else if (tap(v,568,833,90,97)) panel(v,UI_INFO);
    else if (tap(v,36,945,612,86)) {
        if (v->e.x<128 || v->e.x>=556) {
            int idx=(int)p->chapter_index+(v->e.x<128 ? -1 : 1);
            if (idx>=0 && idx<v->m->chapter_count) emit(v,ACT_CHAPTER,idx,0);
        } else panel(v,UI_TOC);
    }
}

static void toc(View *v) {
    Ui *u=v->u;
    const SharedModel *m=v->m;
    const RdPage *p=m->page;
    static const char *const names[]={"目录","书签"};
    char t[72];
    int count=u->subtab ? m->mark_count : m->chapter_count;
    int per=u->subtab ? 3 : 6;
    int page=bound(u->sheet_page,0,pages(count,per)-1);
    label(v,42,260,602,35,0,book_title(m));
    snprintf(t,sizeof t,"共 %d 章 · 全书进度 %d.%d%%",m->chapter_count,p->progress/10,p->progress%10);
    label(v,42,313,602,25,M,t);
    int which=tabs(v,40,374,298,2,names,u->subtab);
    if (u->subtab)
        snprintf(t,sizeof t,"%d 枚书签",count);
    else strcpy(t,"回到当前");
    label(v,397,393,240,27,R,t);
    if (which>=0 || (!u->subtab && tap(v,394,374,250,68))) {
        u->subtab=max_i(0,which);
        u->sheet_page=u->subtab ? 0 : (int)p->chapter_index/6;
        damage(v,374);
        return;
    }
    flip(v,&u->sheet_page,direction(v),pages(count,per),470);
    if (!count) label(v,40,714,604,28,C|M,u->subtab ? "暂无书签" : "暂无目录");
    for (int i=0;i<per && page*per+i<count;i++) {
        int idx=page*per+i;
        int height=576/per, y=470+i*height;
        if (u->subtab) {
            const RdMark *mark=&m->marks[idx];
            const char *title=mark->chapter_index<(uint32_t)m->chapter_count ?
                              m->chapters[mark->chapter_index].title : "";
            icon(v,54,y+34,24,"bookmark");
            label(v,80,y+21,423,24,M,title);
            snprintf(t,sizeof t,"%d.%d%%",mark->progress/10,mark->progress%10);
            label(v,509,y+21,130,24,M|R,t);
            lines(v,42,y+68,596,28,0,mark->title);
            if (hold(v,30,y,624,height)) {
                u->selected=idx;
                panel(v,UI_DELETE_MARK);
                return;
            }
        } else {
            bool current=(unsigned)idx==p->chapter_index;
            const char *title=m->chapters[idx].title;
            int limit=595;
            if (current) {
                round_box(v,26,y+22,5,52,3,1);
                if (p->page_count) {
                    snprintf(t,sizeof t,"%u%%",(unsigned)(100ull*p->page_number/p->page_count));
                    int pct=max_i(62,measure(v,26,0,t)+3);
                    limit=594-pct-14;
                    label(v,640-pct,y+34,pct,26,R,t);
                }
            }
            bool wraps=measure(v,27,0,title)>limit;
            if (wraps) lines(v,46,y+15,limit,27,0,title);
            else label(v,46,y+34,limit,27,0,title);
        }
        fill(v,36,y+height,612,1,13);
        if (tap(v,30,y,624,height)) {
            emit(v,u->subtab ? ACT_MARK : ACT_CHAPTER,idx,0);
            panel(v,UI_CLOSED);
            return;
        }
    }
}

static void style_step(View *v, int y, const char *label_text, int key,
                       int now, int step, int low, int high) {
    char value[24];
    snprintf(value,sizeof value,"%d",now);
    label(v,44,y-15,220,29,0,label_text);
    for (int i=0;i<2;i++) {
        int x=360+i*208;
        round_box(v,x,y-28,56,56,28,14);
        fill(v,x+16,y-1,24,3,2);
        if (i) fill(v,x+27,y-12,3,24,2);
        if (tap(v,x-14,y-40,84,80)) {
            int dest=bound(now+(i ? step : -step),low,high);
            if (dest!=now) emit(v,ACT_STYLE,key,dest);
        }
    }
    label(v,432,y-14,120,28,C,value);
    fill(v,36,y+44,612,1,13);
}

static void style(View *v) {
    static const char *const modes[]={"文字","版式"};
    static const char *const indents[]={"无","一字","两字","三字"};
    static const char *const align[]={"左对齐","两端对齐"};
    Ui *u=v->u;
    RdStyle s=v->m->style;
    int which=tabs(v,40,438,298,2,modes,u->subtab);
    label(v,512,457,122,28,R,"完成");
    if (which>=0) {
        u->subtab=which;
        damage(v,438);
        return;
    }
    if (tap(v,512,438,132,68)) {
        panel(v,UI_CLOSED);
        return;
    }
    if (u->subtab) {
        style_step(v,585,"段距",STYLE_PARAGRAPH,s.paragraph_gap,4,0,80);
        style_step(v,710,"页边距",STYLE_MARGIN,s.margin,4,0,120);
        style_step(v,835,"行距",STYLE_LINE,s.line_gap,4,0,100);
        label(v,44,966,162,29,0,"首行缩进");
        which=tabs(v,208,946,432,4,indents,s.indent);
        if (which>=0) emit(v,ACT_STYLE,STYLE_INDENT,which);
    } else {
        const SharedModel *m=v->m;
        int center=m->epub ? 568 : 604, height=m->epub ? 88 : 138;
        const char *face=m->embedded_font ? "书内字体" :
            *str(m->active_font) ? m->active_font : "默认字体";
        outline(v,44,center-height/2,596,height,25,7);
        label(v,70,m->epub ? 539 : 559,102,m->epub ? 48 : 72,C|UI_BODY,"城");
        label(v,199,center-20,380,30,0,face);
        icon(v,603,center,23,"chevron_right");
        if (tap(v,44,center-height/2,596,height)) {
            push(v,UI_FONTS);
            return;
        }
        if (m->epub) {
            label(v,44,635,442,28,0,"使用内嵌字体（仅本书）");
            toggle(v,625,m->embedded_font);
            if (tap(v,40,615,604,69))
                emit(v,ACT_SETTING,SET_EMBEDDED_FONT,!m->embedded_font);
        }
        style_step(v,732,"字号",STYLE_FONT,s.font_px,2,20,80);
        style_step(v,820,"行距",STYLE_LINE,s.line_gap,4,0,100);
        label(v,44,892,204,29,0,"对齐");
        which=tabs(v,302,874,338,2,align,s.justify);
        if (which>=0) emit(v,ACT_STYLE,STYLE_JUSTIFY,which);
        fill(v,36,952,612,1,13);
        label(v,44,982,204,29,0,"正文加粗");
        toggle(v,972,s.bold);
        if (tap(v,40,953,604,88)) emit(v,ACT_STYLE,STYLE_BOLD,!s.bold);
    }
}

static void advanced_preferences(View *v) {
    static const char *const angles[]={"竖屏","右转","倒置","左转"};
    static const int seconds[]={0,15,30,60,90,120};
    label(v,40,437,348,33,0,"方向与翻页");
    label(v,412,440,123,27,R,"返回");
    label(v,40,525,604,27,0,"正文方向");
    int angle=tabs(v,40,574,604,4,angles,v->m->reader_rotation);
    label(v,40,659,604,23,M,"目录和设置始终竖屏显示。");
    label(v,40,728,604,27,0,"自动翻页间隔");
    if (angle>=0 && angle!=v->m->reader_rotation) {
        emit(v,ACT_SETTING,SET_READER_ROTATION,angle);
        return;
    }
    for (int i=0;i<6;i++) {
        int x=40+i%3*206, y=782+i/3*88;
        char text[20];
        snprintf(text,sizeof text,"%d 秒",seconds[i]);
        bool active=seconds[i]==v->m->auto_seconds;
        if (button(v,x,y,192,i ? text : "关闭",active) && !active) {
            emit(v,ACT_SETTING,SET_AUTO_SECONDS,seconds[i]);
            return;
        }
    }
    label(v,40,980,604,23,M,"打开菜单或休眠时暂停自动翻页。");
}

static void preferences(View *v) {
    const char *const labels[]={"章首大标题","显示页眉","显示页脚","电量百分比","左右点击翻页对调","周期全刷"};
    const int keys[]={STYLE_TITLE,STYLE_HEADER,STYLE_FOOTER};
    Ui *u=v->u;
    RdStyle s=v->m->style;
    bool values[]={s.large_title,s.header,s.footer,u->show_battery,u->reverse_taps};
    label(v,572,430,90,42,C,"×");
    if (tap(v,566,405,96,96)) {
        panel(v,UI_CLOSED);
        return;
    }
    if (tap(v,324,410,226,90) || direction(v)) {
        u->subtab=direction(v) ? direction(v)>0 : !u->subtab;
        damage(v,410);
        return;
    }
    if (u->subtab) {
        advanced_preferences(v);
        return;
    }
    label(v,40,437,260,33,0,"阅读设置");
    label(v,315,440,190,26,R|M,"方向与翻页");
    icon(v,530,454,21,"chevron_right");
    for (int i=0;i<6;i++) {
        int y=518+i*88;
        label(v,44,y+29,365,29,0,labels[i]);
        if (i<5) toggle(v,y+20,values[i]);
        else {
            char t[32];
            snprintf(t,sizeof t,"每 %d 页",v->m->refresh_pages);
            label(v,407,y+29,205,28,M|R,v->m->refresh_pages ? t : "关闭");
            icon(v,630,y+44,19,"chevron_right");
        }
        if (i!=5) fill(v,36,y+87,612,1,13);
        if (!tap(v,36,y,612,88)) continue;
        if (i<3) emit(v,ACT_STYLE,keys[i],!values[i]);
        else if (i==3) u->show_battery=!u->show_battery;
        else if (i==4) u->reverse_taps=!u->reverse_taps;
        else panel(v,UI_REFRESH_CHOICE);
        damage(v,0);
        return;
    }
}

static void info(View *v) {
    const SharedModel *m=v->m;
    const RdPage *p=m->page;
    const SharedBook *b=m->current_book>=0 && m->current_book<m->book_count ?
                          &m->books[m->current_book] : NULL;
    icon(v,66,370,24,"back");
    label(v,103,353,430,34,0,"书籍信息");
    if (b) cover(v,44,432,110,150,b);
    label(v,184,462,452,35,0,book_title(m));
    label(v,184,524,452,26,M,p->author);
    const char *const keys[]={"文件","当前位置","章内页码","全书进度","书签"};
    char pages_text[36], percentage[28], marks[28], source[36];
    page_count(p,pages_text,sizeof pages_text);
    snprintf(percentage,sizeof percentage,"%d.%d%%",p->progress/10,p->progress%10);
    snprintf(marks,sizeof marks,"%d 枚",m->mark_count);
    snprintf(source,sizeof source,"%s · %s",b ? book_type(b->path) : "",b && b->internal ? "内置" : "TF 卡");
    const char *const values[]={b ? source : "",p->title,pages_text,percentage,marks};
    for (int i=0;i<5;i++) {
        int y=636+i*88;
        label(v,44,y,174,29,0,keys[i]);
        label(v,228,y,408,27,M|R,values[i]);
        if (i<4) fill(v,36,y+58,612,1,13);
    }
    if (tap(v,32,320,450,96)) panel(v,UI_MENU);
}

void reading_panel(View *v) {
    Ui *u=v->u;
    if (!v->m->page) return;
    if (u->panel==UI_DELETE_MARK) {
        sheet(v,"删除这枚书签？");
        if (u->selected>=0 && u->selected<v->m->mark_count)
            lines(v,40,968,604,26,M,v->m->marks[u->selected].title);
        button(v,40,1100,290,"取消",false);
        button(v,354,1100,290,"删除",true);
        if (tap(v,40,1100,604,72)) {
            if (v->e.x>=354) emit(v,ACT_DELETE_MARK,u->selected,0);
            back(v);
        }
        return;
    }
    sheet(v,NULL);
    static const char *const symbols[]={"list","style","settings","display"};
    static const char *const labels[]={"目录","排版","设置","纯净"};
    const UiPanel panels[]={UI_TOC,UI_STYLE,UI_PREFS,UI_CLOSED};
    outline(v,36,1070,612,114,57,11);
    round_box(v,38,1072,608,110,55,14);
    for (int i=0;i<4;i++) {
        int x=44+i*149;
        bool active=panels[i]==u->panel || (i==3 && v->m->pure);
        if (active) outline(v,x,1078,149,98,49,8);
        icon(v,x+74,1109,33,symbols[i]);
        label(v,x,1136,149,25,C,labels[i]);
        if (tap(v,x,1070,149,114)) {
            if (i==3) emit(v,ACT_STYLE,STYLE_PURE,!v->m->pure);
            panel(v,panels[i]);
            return;
        }
    }
    switch (u->panel) {
    case UI_MENU: menu(v); break;
    case UI_TOC: toc(v); break;
    case UI_STYLE: style(v); break;
    case UI_PREFS: preferences(v); break;
    case UI_INFO: info(v); break;
    default: break;
    }
}
