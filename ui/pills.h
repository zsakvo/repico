#pragma once
#include "ui.h"

// Shared pixel geometry for native controls and the standalone SDK renderer.
static inline void ui_round(const UiCanvas *c,int x,int y,int w,int h,int r,int shade)
{
    if (!c || !c->fill || w<=0 || h<=0) return;
    if (2*r>w) r=w/2;
    if (2*r>h) r=h/2;
    if (h>2*r) c->fill(c->ctx,x,y+r,w,h-2*r,shade);
    int dx=0;
    for (int i=0;i<r;++i) {
        int dy=2*(r-i)-1;
        while (dx<r && (2*dx+1)*(2*dx+1)+dy*dy<=4*r*r) ++dx;
        c->fill(c->ctx,x+r-dx,y+i,w-2*(r-dx),1,shade);
        c->fill(c->ctx,x+r-dx,y+h-i-1,w-2*(r-dx),1,shade);
    }
}

static inline void ui_pill(const UiCanvas *c,int x,int y,int w,int h,const char *text,bool primary)
{
    if (!c) return;
    ui_round(c,x,y,w,h,h/2,primary ? 1 : 10);
    if (!primary) ui_round(c,x+2,y+2,w-4,h-4,h/2-2,15);
    if (c->text && text && *text)
        c->text(c->ctx,x+8,y+h/2-13,w-16,27,UI_CENTER|UI_INK_CENTER|(primary ? UI_WHITE : 0),text);
}
