// Deterministic host fixture for the async boundary. No network or media I/O.
#include "services.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Service {
    int task;
    bool cancelled, progress, modal, shown, resolved;
    const char *replay;
    char *result;
};
Service *service_open(const Manifest *m)
{
    (void)m;
    Service *s=calloc(1,sizeof(*s));
#ifndef ESP_PLATFORM
    if (s) s->replay=getenv("TEST_REPLAY");
#endif
    return s;
}
void service_close(Service *s,bool abandon) { (void)abandon; free(s->result); free(s); }
const char *service_submit(Service *s,const char *method,const char *args,int id,bool action)
{
    if (s->task) return "BUSY";
    if (s->replay) {
        printf("replay %s %s\n",method,args);
        const char *line=s->replay;
        size_t n=strlen(method);
        if (strncmp(line,method,n) || line[n]!=' ') return "UNSUPPORTED";
        const char *value=line+n+1;
        const char *end=strchr(value,'\n');
        if (!end) return "INVALID";
        size_t size=(size_t)(end-value)+96;
        s->result=malloc(size);
        if (!s->result) return "LIMIT";
        snprintf(s->result,size,"{\"type\":\"result\",\"taskId\":%d,\"ok\":true,\"value\":%.*s}",
                 id,(int)(end-value),value);
        s->replay=end+1;
        s->task=id;
        return NULL;
    }
    if (!strcmp(method,"net.connect") && !action) return "DENIED";
    if (strcmp(method,"library.pick") || strcmp(args,"[]")) return "UNSUPPORTED";
    s->task=id;
    s->progress=true;
    s->modal=action;
    s->shown=s->resolved=false;
    return NULL;
}
char *service_poll(Service *s)
{
    if (!s->task || (s->modal && !s->resolved)) return NULL;
    s->modal=false;
    if (s->result) {
        char *out=s->result;
        s->result=NULL;
        if (!s->cancelled) {
            s->task=0;
            return out;
        }
        free(out);
    }
    char *event=malloc(160);
    if (s->progress) {
        snprintf(event,160,"{\"type\":\"progress\",\"taskId\":%d,\"completed\":1,\"total\":null}",s->task);
        s->progress=false;
    } else {
        snprintf(event,160,"{\"type\":\"result\",\"taskId\":%d,%s}",s->task,s->cancelled ?
            "\"ok\":false,\"error\":{\"code\":\"CANCELLED\",\"retryable\":false}" :
            "\"ok\":true,\"value\":{\"bookId\":\"fixture\"}");
        s->task=0;
        s->cancelled=false;
    }
    return event;
}
bool service_cancel(Service *s,int id)
{
    if (id!=s->task) return false;
    s->cancelled=true;
    return true;
}
void service_shown(Service *s) { s->shown=s->modal; }
bool service_modal(const Service *s) { return s->modal; }
bool service_event(Service *s,SharedEvent event)
{
    if (event.type==EV_TAP && !s->shown) return false;
    s->resolved=true;
    s->cancelled=event.type==EV_BACK;
    return false;
}
bool service_draw(Service *s,const UiCanvas *canvas)
{
    canvas->text(canvas->ctx,0,0,600,30,0,"modal");
    return s->modal;
}
bool service_take_wifi(Service *s) { (void)s; return false; }
bool service_downloading_book(const Service *s) { (void)s; return false; }
bool service_networked(const Service *s) { (void)s; return false; }
bool service_image(Service *s,const char *h,const UiCanvas *c,int x,int y,int w,int height)
{
    (void)s; (void)h; (void)c; (void)x; (void)y; (void)w; (void)height;
    return false;
}

void service_heading(Service *s,const UiCanvas *c,const char *title)
{
    (void)s;
    c->text(c->ctx,122,96,522,42,0,title);
}
