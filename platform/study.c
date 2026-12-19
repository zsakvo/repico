#include "study.h"
#include "notebook.h"
#include "../ui/view.h"

bool study_active(const Device *d) { return d->study.mode!=NORMAL; }
void study_close(Device *d)
{
    Study *s=&d->study;
    if (s->mode==SEARCH && d->book && !d->scan_requested) rd_search_finish(d->book);
    s->mode=NORMAL;
    s->scanning=false;
    s->message=NULL;
    d->dirty=true;
}

static int step(const char *text,int at,int sign)
{
    if (sign>0 && text[at]) {
        do { ++at; } while ((text[at]&192)==128);
    } else if (sign<0 && at) {
        do { --at; } while (at && (text[at]&192)==128);
    }
    return at;
}

static void select_text(Study *s)
{
    s->saved=false;
    int n=s->to-s->from;
    memcpy(s->query,s->source+s->from,n);
    s->query[n]=0;
}

static void start_search(Study *s,bool reset)
{
    if (!s->query[0]) return;
    if (reset) s->cursor=(RdSearch){0};
    s->mode=SEARCH;
    s->scanning=true;
    s->finished=false;
    s->count=0;
    s->message=NULL;
}

void study_tick(Device *d)
{
    Study *s=&d->study;
    if (!s->scanning || d->gesture.first.kind || d->scan_requested || d->sleeping ||
        !d->book || d->dirty || !s->shown) return;
    int rc=rd_search_step(d->book,s->query,&s->cursor);
    if (!rc && s->cursor.found) {
        s->results[s->count].chapter=s->cursor.chapter;
        strcpy(s->results[s->count].preview,s->cursor.preview);
        s->results[s->count++].offset=s->cursor.match;
    }
    if (rc || s->count==7) {
        s->finished=rc!=0;
        s->scanning=false;
        s->message=rc<0 ? "部分章节无法读取" : !s->count ? "没有更多匹配" : NULL;
        s->shown=false;
        d->dirty=true;
    }
}

static bool open_study(Device *d,SharedEvent e)
{
    Study *s=&d->study;
    const RdPage *p=d->model.page;
    if (d->ui.panel==UI_MENU && e.type==EV_TAP && e.y>=833 && e.y<930 && e.x>=404 && e.x<490) {
        d->ui.panel=UI_CLOSED;
        s->mode=INPUT_TEXT;
        s->query[0]=0;
    } else if (d->ui.panel) return false;
    else if (s->returnable && (e.type==EV_BACK || (e.type==EV_TAP && e.x<215 && e.y<85))) {
        if (!rd_jump(d->book,s->previous_chapter,s->previous_offset)) s->returnable=false;
        else device_notice(d,"返回原文失败");
    } else if (e.type==EV_TAP) {
        if (!p->image_background && p->illustration[0] && e.x>=p->image_x && e.y>=p->image_y &&
            e.x<p->image_x+p->image_w && e.y<p->image_y+p->image_h) s->picture=1;
        else if (p->illustration2[0] && e.x>=p->image2_x && e.y>=p->image2_y &&
            e.x<p->image2_x+p->image2_w && e.y<p->image2_y+p->image2_h) s->picture=2;
        else return false;
        s->zoom=1;
        s->pan_x=s->pan_y=0;
        s->mode=IMAGE;
    } else if (e.type==EV_LONG_PRESS) {
        for (int i=0;i<p->line_count;i++) {
            const RdLine *l=p->lines+i;
            if (e.y<l->y-6 || e.y>=l->y+l->font_px+8 || !*l->text) continue;
            s->mode=SELECT_TEXT;
            s->line=i;
            size_t len=strlen(l->text),before=i ? strlen(p->lines[i-1].text) : 0;
            if (before+len>=sizeof s->source) before=0;
            if (before) memcpy(s->source,p->lines[i-1].text,before);
            strcpy(s->source+before,l->text);
            s->from=before;
            s->to=before+len;
            if (i+1<p->line_count && before+len+strlen(p->lines[i+1].text)<sizeof s->source)
                strcat(s->source,p->lines[i+1].text);
            select_text(s);
            break;
        }
        if (!s->mode) return false;
    } else return false;
    s->shown=false;
    d->dirty=true;
    return true;
}

static void jump(Device *d,int result)
{
    Study *s=&d->study;
    uint32_t chapter=d->model.page->chapter_index,offset=d->model.page->chapter_offset;
    int rc=result<0 ? rd_follow_link(d->book,s->line) :
        rd_jump(d->book,s->results[result].chapter,s->results[result].offset);
    if (rc) { s->message=rc==RD_END ? "本行没有可跳转的链接" : "未能打开目标位置"; return; }
    s->previous_chapter=chapter;
    s->previous_offset=offset;
    s->returnable=true;
    s->mode=NORMAL;
    s->scanning=false;
    s->message=NULL;
}

static void lookup(Device *d)
{
    Study *s=&d->study;
    int rc=dictionary_query(d,s->query,s->definition,sizeof s->definition);
    if (!rc) s->mode=LOOKUP;
    else s->message=rc==RD_END ? "词典中没有这个词" : rc==RD_RANGE ? "请缩短选词" : "请在存储卡 dict 目录放入 StarDict 词典";
}

static void paragraph(View *v,const char *str,int y,int rows,int size)
{
    while (*str && rows-->0) {
        char line[128]={0};
        int n=0;
        while (str[n]) {
            int next=step(str,n,1);
            if (next>=(int)sizeof line) break;
            memcpy(line+n,str+n,next-n);
            if (measure(v,size,0,line)>600) {line[n]=0;break;}
            n=next;
        }
        if (!n) return;
        label(v,42,y,600,size,0,line);
        str+=n;
        y+=size+15;
    }
}

static void editor(View *v,Device *d)
{
    Study *s=&d->study;
    heading(v,"书内搜索",-1);
    paragraph(v,*s->query?s->query:"输入关键词，或粘贴已复制的原文",212,4,32);
    if (button(v,40,443,290,"粘贴",false)) {
        if (*s->clip) strcpy(s->query,s->clip);
        else s->message="长按正文即可复制";
    }
    if (button(v,354,443,290,"清空",false)) *s->query=0;
    const char *rows[]={"1234567890","qwertyuiop","asdfghjkl","zxcvbnm.-_"};
    for (int i=0;i<4;i++) for (int j=0;rows[i][j];j++) {
        char ch=rows[i][j];
        if (s->shift && ch>='a' && ch<='z') ch-=32;
        int x=42+j*60,y=550+i*87;
        outline(v,x,y,56,75,16,11);
        label(v,x,y+22,56,29,C,(char[]){ch,0});
        size_t n=strlen(s->query);
        if (tap(v,x,y,56,75) && n<64) { s->query[n]=ch;s->query[n+1]=0; }
    }
    if (button(v,40,913,182,"大小写",s->shift)) s->shift=!s->shift;
    if (button(v,247,913,190,"空格",false) && strlen(s->query)<64) strcat(s->query," ");
    if (button(v,462,913,182,"退格",false)) s->query[step(s->query,strlen(s->query),-1)]=0;
    if (button(v,40,1090,290,"查词",false)) lookup(d);
    if (button(v,354,1090,290,"全书搜索",true)) start_search(s,true);
}

static void body(View *v,Device *d)
{
    Study *s=&d->study;
    if (s->mode==INPUT_TEXT) editor(v,d);
    else if (s->mode==IMAGE) {
        const RdPage *p=d->model.page;
        if (v->c && v->c->illustration) {
            const char *path=s->picture==1 ? p->illustration : p->illustration2;
            raster_set_clip(d->raster,(UiDirty){0,164,W,878});
            bool ok=v->c->illustration(v->c->ctx,(W-W*s->zoom)/2+s->pan_x,
                164+(878-878*s->zoom)/2+s->pan_y,W*s->zoom,878*s->zoom,path,UI_ART_FIT);
            raster_set_clip(d->raster,(UiDirty){0});
            if (!ok) label(v,40,520,604,28,C,"无法显示插图");
        }
        heading(v,"插图",-1);
        if (button(v,40,1090,290,"返回原文",false)) study_close(d);
        if (button(v,354,1090,290,s->zoom==1 ? "放大两倍" : "适合屏幕",true)) {
            s->zoom=3-s->zoom;
            s->pan_x=s->pan_y=0;
        }
        if (s->zoom==2 && !v->c) {
            int dx=(v->e.type==EV_SWIPE_RIGHT)-(v->e.type==EV_SWIPE_LEFT);
            int dy=(v->e.type==EV_SWIPE_DOWN)-(v->e.type==EV_SWIPE_UP);
            s->pan_x=bound(s->pan_x+dx*240,-342,342);
            s->pan_y=bound(s->pan_y+dy*300,-439,439);
        }
    } else if (s->mode==SEARCH) {
        heading(v,"搜索结果",-1);
        label(v,40,190,604,31,0,s->query);
        if (s->scanning) label(v,40,480,604,30,C,"正在搜索全书…");
        else for (int j=0;j<s->count;j++) {
            int y=257+j*100;
            const RdChapter *ch=rd_chapter(d->book,s->results[j].chapter);
            label(v,40,y+10,552,29,0,s->results[j].preview);
            label(v,40,y+54,552,23,M,ch ? ch->title : "");
            icon(v,620,y+46,24,"chevron_right");
            fill(v,40,y+96,604,1,12);
            if (tap(v,40,y,604,96)) { jump(d,j); return; }
        }
        if (button(v,40,1090,290,s->scanning?"取消搜索":"修改关键词",false)) {
            study_close(d);
            s->mode=INPUT_TEXT;
        }
        if (!s->scanning && !s->finished && button(v,354,1090,290,"继续查找",true)) start_search(s,false);
    } else if (s->mode==LOOKUP) {
        heading(v,"释义",-1);
        label(v,40,204,604,42,0,s->query);
        paragraph(v,s->definition,300,15,30);
        if (button(v,40,1090,290,"返回原文",false)) study_close(d);
        if (button(v,354,1090,290,"全书搜索",true)) start_search(s,true);
    } else {
        heading(v,"选取原文",-1);
        paragraph(v,s->query,211,6,34);
        label(v,40,535,604,24,M,"调整选区");
        const char *titles[]={"起点前移","起点后移","终点前移","终点后移"};
        for (int i=0;i<4;i++) {
            if (button(v,40+i%2*314,580+i/2*90,290,titles[i],false)) {
                if (!i) s->from=step(s->source,s->from,-1);
                if (i==1 && step(s->source,s->from,1)<s->to) s->from=step(s->source,s->from,1);
                if (i==2 && step(s->source,s->to,-1)>s->from) s->to=step(s->source,s->to,-1);
                if (i==3) s->to=step(s->source,s->to,1);
                select_text(s);
            }
        }
        if (button(v,40,783,290,"查词",false)) lookup(d);
        if (button(v,354,783,290,"全书搜索",false)) start_search(s,true);
        if (button(v,40,875,290,"打开链接",false)) jump(d,-1);
        if (button(v,354,875,290,"标记本页",false)) {
            if (!d->model.page->bookmarked && rd_bookmark(d->book)) s->message="书签保存失败";
            else s->message="本页已加书签";
        }
        if (button(v,40,1090,290,"复制",false)) { strcpy(s->clip,s->query); s->message="已复制，可在书内搜索中粘贴"; }
        if (button(v,354,1090,290,s->saved?"已保存":"保存摘录",true) && !s->saved) {
            int rc=notebook_append(d,s->query);
            s->saved=!rc;
            s->message=rc ? "未能保存摘录" : "已存入阅读摘录";
        }
    }
    if (s->message) label(v,40,1012,604,25,C|M,s->message);
}

bool study_event(Device *d,SharedEvent e)
{
    if (d->ui.route!=UI_READER || !d->book || !d->model.page) return false;
    Study *s=&d->study;
    if (!s->mode) return open_study(d,e);
    if (e.type==EV_HOME) { study_close(d); return false; }
    if (e.type==EV_BACK || e.type==EV_PREV || e.type==EV_NEXT || e.type==EV_MENU ||
        (e.type==EV_TAP && e.x>=30 && e.x<118 && e.y>=74 && e.y<160)) {
        study_close(d);
        return true;
    }
    if (!s->shown) return true;
    s->message=NULL;
    s->shown=false;
    View v={.u=&d->ui,.m=&d->model,.e=e};
    body(&v,d);
    d->dirty=true;
    return true;
}

void study_draw(Device *d,const UiCanvas *c)
{
    View v={.u=&d->ui,.m=&d->model,.c=c};
    fill(&v,0,0,W,H,15);
    body(&v,d);
}
