#include "app_prompt.h"
#include "manifest.h"
#include "../ui/view.h"
#include "../ui/pills.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Permissions are granted to one invocation. Removing the card or going to
// sleep also dismisses the prompt. No identity is inferred from the name.
struct AppPrompt {
    Manifest app;
    unsigned selected, page;
    bool displayed;
};

enum { FIRST=314, ROW=54, ACTION_Y=1090 };

static unsigned permission_at(const Manifest *m,unsigned row)
{
    for (unsigned bit=1;bit<=SDK_STANDBY;bit<<=1) {
        if ((m->permissions & bit) && row--==0) return bit;
    }
    return 0;
}

void app_prompt_close(Device *d)
{
    free(d->prompt);
    d->prompt=NULL;
    manifest_revoke();
}

int app_launch(Device *d,const char *path)
{
    if (d->script || d->prompt) return RD_RANGE;
    struct AppPrompt *p=calloc(1,sizeof(*p));
    if (!p) return RD_MEMORY;
    int err=manifest_prepare(path,&p->app);
    if (!err && (p->app.required & ~SDK_AVAILABLE)) err=SCRIPT_UNAVAILABLE;
    if (err || !(p->app.permissions & SDK_AVAILABLE)) {
        free(p);
        return err ? err : script_open(&d->script,path);
    }
    p->selected=p->app.required;
    d->prompt=p;
    d->dirty=true;
    return RD_OK;
}

static unsigned per_page(const struct AppPrompt *p)
{
    unsigned lines=(1010-FIRST-ROW*__builtin_popcount(p->app.permissions)-66)/86;
    return lines>4?4:lines;
}

static bool last_page(const struct AppPrompt *p)
{
    return (p->page+1)*per_page(p)>=p->app.origin_count;
}

int app_prompt_event(Device *d,SharedEvent e)
{
    struct AppPrompt *p=d->prompt;
    if ((p->displayed && e.type==EV_TAP && e.x>=32 && e.x<112 && e.y>=77 && e.y<157) ||
        e.type==EV_BACK || e.type==EV_PREV || e.type==EV_NEXT || e.type==EV_HOME) {
        app_prompt_close(d);
        if (e.type==EV_HOME) ui_home(&d->ui);
        d->dirty=true;
        return RD_OK;
    }
    if (!p->displayed || e.type!=EV_TAP || e.x<40 || e.x>=644) return RD_OK;
    if (e.y>=FIRST && e.y<FIRST+10*ROW) {
        unsigned bit=permission_at(&p->app,(e.y-FIRST)/ROW);
        if (bit & p->app.permissions & ~p->app.required) {
            p->selected^=bit;
            p->displayed=false;
            d->dirty=true;
        }
        return RD_OK;
    }
    if (e.y<ACTION_Y || e.y>=ACTION_Y+72 || (e.x>=330 && e.x<354)) return RD_OK;
    d->dirty=true;
    if (e.x<330) {
        app_prompt_close(d);
        return RD_OK;
    }
    if (!last_page(p)) {
        ++p->page;
        p->displayed=false;
        return RD_OK;
    }
    char path[RD_PATH];
    strcpy(path,p->app.dir);
    strcat(path,"/manifest.json");
    int err=manifest_grant(&p->app,p->selected);
    if (!err) err=script_open(&d->script,path);
    app_prompt_close(d);
    if (err) device_notice(d,err==RD_CANCEL ? "应用已改变，请重新确认" : "无法启动应用，请检查应用包");
    return err;
}

static int origin_line(View *v,int y,const char *s)
{
    char part[96];
    int row=0;
    for (;*s && row<3;row++) {
        strcpy(part,s);
        size_t n=strlen(part);
        while (n && measure(v,22,0,part)>596) part[--n]=0;
        label(v,44,y+row*28,596,22,0,part);
        s+=n;
    }
    return max_i(54,row*28+2);
}

void app_prompt_draw(Device *d,const UiCanvas *c)
{
    struct AppPrompt *p=d->prompt;
    const Manifest *m=&p->app;
    View v={.c=c,.m=&d->model,.u=&d->ui};
    fill(&v,0,0,W,H,15);
    heading(&v,"应用权限",-1);
    round_box(&v,40,185,86,86,24,14);
    icon(&v,83,228,48,*m->icon ? m->icon : "apps");
    label(&v,150,189,494,32,0,m->name);
    label(&v,150,237,494,22,M,m->id);
    fill(&v,40,298,604,1,12);
    static const char *const captions[]={"访问指定网站","更换所选图书封面","安装字体","读取书架列表","登录并在设备保留账号","下载图书到存储卡","移除存储卡字体","读取阅读统计和摘录","查询本地词典","更改锁屏内容"};
    static const char *const icons[]={"wifi","covers","font","book","lock","transfer","font","book","search","lock"};
    int y=FIRST;
    for (unsigned i=0;i<10;++i) {
        unsigned bit=1u<<i;
        if (!(m->permissions & bit)) continue;
        icon(&v,57,y+ROW/2,28,icons[i]);
        label(&v,94,y+14,438,26,0,captions[i]);
        if (m->required & bit) label(&v,530,y+15,114,24,M|R,"必需");
        else toggle(&v,y+3,(p->selected & bit)!=0);
        y+=ROW;
    }
    if (m->origin_count) {
        char count[32];
        unsigned first=p->page*per_page(p);
        unsigned pages=(m->origin_count+per_page(p)-1)/per_page(p);
        snprintf(count,sizeof count,"%u / %u",p->page+1,pages);
        fill(&v,40,y+10,604,1,12);
        label(&v,40,y+30,410,24,M,"允许访问的网站");
        if (pages>1) label(&v,504,y+30,140,24,M|R,count);
        int line=y+66;
        for (unsigned i=0;i<per_page(p) && first+i<m->origin_count;++i)
            line+=origin_line(&v,line,m->origins[first+i]+8);
    }
    icon(&v,55,1040,26,"info");
    label(&v,84,1028,560,24,M,"发布者未验证，授权仅本次有效");
    ui_pill(c,40,ACTION_Y,290,72,"取消",false);
    ui_pill(c,354,ACTION_Y,290,72,last_page(p) ? "确认启动" : "下一页",true);
}
void app_prompt_shown(Device *d) { d->prompt->displayed=true; }
