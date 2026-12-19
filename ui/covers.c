#include "view.h"

static const char *const sources[]={"全部图片","存储卡","内置存储"};

static const SharedBook *current_book(View *v) {
    const SharedModel *m=v->m;
    int i=v->u->cover_book;
    if (!m->books || m->catalog_revision!=v->u->cover_revision || i<0 || i>=m->book_count)
        return NULL;
    const SharedBook *b=m->books+i;
    return (b->internal ? m->internal_ready : m->sd_ready) ? b : NULL;
}

static bool usable(View *v, int i) {
    const SharedModel *m=v->m;
    if (!m->gallery || i<0 || i>=m->gallery_count) return false;
    const SharedEntry *e=m->gallery+i;
    return !e->directory && *str(e->path) && (e->internal ? m->internal_ready : m->sd_ready)
           && (!v->u->tab || v->u->tab==1+(int)e->internal);
}

void cover_panel(View *v) {
    const SharedBook *b=current_book(v);
    Ui *u=v->u;
    bool reset=u->panel==UI_COVER_RESET;
    bool valid=b && (reset ? b->custom_cover : usable(v,u->selected));
    sheet(v,!valid ? "书库已更新" : reset ? "恢复默认封面？" : "替换现有封面？");
    label(v,40,962,604,26,M,!valid ? "请返回书架重新选择。" :
          reset ? b->title : v->m->gallery[u->selected].name);
    if (confirm_buttons(v,1038,valid ? (reset ? "确认恢复" : "确认替换") : NULL)) {
        emit(v,ACT_COVER,u->cover_book,reset ? -1 : u->selected);
        back(v);
    }
}

static void dropdown(View *v) {
    Ui *u=v->u;
    int count=(int)(sizeof sources/sizeof *sources);
    outline(v,376,250,268,20+86*count,20,7);
    for (int i=0;i<count;i++) {
        int y=260+i*86;
        label(v,400,y+28,176,28,0,sources[i]);
        if (i==u->tab) icon(v,608,y+41,27,"check");
        if (tap(v,378,y,264,86) && i!=u->tab) {
            u->tab=i;
            u->page=0;
            u->selected=-1;
        }
    }
    if (!v->c && (v->e.type==EV_TAP || direction(v))) back(v);
}

static void tile(View *v, int i, int cell) {
    Ui *u=v->u;
    const SharedEntry *e=v->m->gallery+i;
    int x=40+314*(cell%2), y=263+400*(cell/2);
    bool chosen=u->selected==i;
    if (!v->c) {
        if (tap(v,x,y,290,384)) {
            u->selected=i;
            damage(v,253);
        }
        return;
    }
    if (chosen) {
        round_box(v,x+22,y,246,336,14,1);
        round_box(v,x+26,y+4,238,328,10,15);
    }
    outline(v,x+30,y+8,230,320,6,10);
    if (v->c->cover || v->c->image)
        (v->c->cover ? v->c->cover : v->c->image)(v->c->ctx,x+32,y+10,226,316,e->path);
    if (chosen) {
        round_box(v,x+225,y-9,48,48,24,15);
        checkbox(v,x+249,y+15,true);
    }
    label(v,x,y+348,290,26,C,e->name);
}

void cover_picker(View *v) {
    Ui *u=v->u;
    const SharedBook *b=current_book(v);
    heading(v,"选择封面",-1);
    if (!v->c && u->cover_sources) {
        dropdown(v);
        return;
    }
    if (tap(v,28,75,88,85)) {
        back(v);
        return;
    }
    if (!b) {
        label(v,40,596,604,28,M|C,"图书不可用，请返回书架重新选择。");
        return;
    }
    if (b->custom_cover) {
        label(v,420,102,224,28,R,"恢复默认");
        if (tap(v,425,78,222,80)) panel(v,UI_COVER_RESET);
    }
    const char *file=strrchr(str(b->path),'/');
    label(v,40,195,330,28,M,file ? file+1 : b->title);
    round_box(v,392,175,252,65,33,14);
    label(v,405,194,186,27,C,sources[u->tab]);
    for (int i=0;i<9;i++) {
        fill(v,604+i,202+i,3,3,2);
        fill(v,620-i,202+i,3,3,2);
    }
    if (tap(v,382,166,270,82)) {
        u->cover_sources=true;
        damage(v,158);
        return;
    }
    int count=0;
    bool selected=false;
    for (int i=0;i<v->m->gallery_count;i++) {
        if (!usable(v,i)) continue;
        if (count/4==u->page) {
            tile(v,i,count%4);
            if (u->selected==i) selected=true;
        }
        count++;
    }
    if (!count || u->page>=pages(count,4)) {
        icon(v,342,517,58,"gallery");
        label(v,40,606,604,30,C,"暂无可选图片");
        label(v,40,672,604,25,M|C,count ? "请返回上一页或切换来源。" : "请添加图库图片或切换来源。");
    }
    int previous=u->page;
    pager(v,40,&u->page,pages(count,4));
    flip(v,&u->page,direction(v),pages(count,4),253);
    if (previous!=u->page && !v->c) u->selected=-1;
    if (selected) {
        if (button(v,354,1126,290,"保存封面",true)) {
            if (b->custom_cover || *str(b->cover)) panel(v,UI_COVER_REPLACE);
            else emit(v,ACT_COVER,u->cover_book,u->selected);
        }
    } else {
        outline(v,354,1126,290,72,36,12);
        label(v,354,1148,290,27,M|C,"保存封面");
    }
    if (u->cover_sources) dropdown(v);
}
