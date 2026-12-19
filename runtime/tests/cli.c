#define _POSIX_C_SOURCE 200809L
#include "manifest.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

typedef struct { unsigned spans, texts; } Probe;

static void fill(void *ctx,int x,int y,int w,int h,int shade)
{
    Probe *p=ctx;
    if (x<0 || y<0 || w<=0 || h<=0 || x+w>684 || y+h>1216 || shade<0 || shade>15) abort();
    ++p->spans;
}

static void text(void *ctx,int x,int y,int w,int px,int flags,const char *s)
{
    Probe *p=ctx;
    ++p->texts;
    printf("text %d,%d w=%d px=%d flags=%d %.200s\n",x,y,w,px,flags,s);
}

static double millis(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000.0+t.tv_nsec/1e6;
}

static int route(Script *s, const char *command)
{
    int x=0,y=0,u=0,v=0;
    if (sscanf(command,"tap:%d,%d",&x,&y)==2) return script_event(s,(SharedEvent){EV_TAP,x,y});
    if (sscanf(command,"hold:%d,%d",&x,&y)==2) return script_event(s,(SharedEvent){EV_LONG_PRESS,x,y});
    if (sscanf(command,"press:%d,%d",&x,&y)==2) return script_touch(s,false,x,y);
    if (sscanf(command,"key:%d",&x)==1) return script_key(s,x,false);
    if (sscanf(command,"longkey:%d",&x)==1) return script_key(s,x,true);
    if (sscanf(command,"sleep:%d",&x)==1 && x>=0 && x<60000) {
        struct timespec t={x/1000,(x%1000)*1000000};
        nanosleep(&t,NULL);
        return script_tick(s);
    }
    if (!strcmp(command,"home")) return script_event(s,(SharedEvent){EV_HOME,0,0});
    if (!strcmp(command,"cancel")) return script_touch(s,true,0,0);
    const char *dirs[]={"left","right","up","down"};
    for (int i=0;i<4;++i) {
        size_t n=strlen(dirs[i]);
        if (!strncmp(command,dirs[i],n)) {
            sscanf(command+n,":%d,%d,%d,%d",&x,&y,&u,&v);
            return script_swipe(s,(SharedEvent){EV_SWIPE_LEFT+i,u,v},x,y);
        }
    }
    return RD_RANGE;
}

int main(int argc,char **argv)
{
    if (argc<2) {
        fprintf(stderr,"usage: script-cli APP_DIR_OR_MANIFEST [tap:x,y hold:x,y key:n home left:x0,y0,x,y sleep:ms ...]\n");
        return 2;
    }
    char path[RD_PATH];
    struct stat st;
    if (stat(argv[1],&st)) return 2;
    if (snprintf(path,sizeof(path),"%s%s",argv[1],S_ISDIR(st.st_mode)?"/manifest.json":"")>=(int)sizeof(path)) return 2;
    char name[96];
    double start=millis();
    int status=script_info(path,name);
    Script *s=NULL;
    if (!status && getenv("TEST_GRANT")) {
        Manifest m;
        status=manifest_prepare(path,&m);
        if (!status) status=manifest_grant(&m,m.permissions);
    }
    if (!status) status=script_open(&s,path);
    printf("open %s status=%d %.3fms\n",name,status,millis()-start);
    for (int i=1;s && i<argc && !status;++i) {
        if (i>1) status=route(s,argv[i]);
        if (status || !script_dirty(s)) continue;
        int mode;
        UiDirty r=script_region(s,&mode);
        Probe p={0};
        UiCanvas c={.ctx=&p,.fill=fill,.text=text};
        start=millis();
        status=script_draw(s,&c);
        if (!status) script_shown(s);
        printf("draw %u spans %u texts region=%d,%d,%d,%d mode=%d %.3fms\n",p.spans,p.texts,r.x,r.y,r.w,r.h,mode,millis()-start);
    }
    script_close(s);
    printf("exit status=%d\n",status);
    return status<0 ? 1 : 0;
}
