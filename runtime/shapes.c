#include "shapes.h"
#include "../ui/pills.h"
#include <stdlib.h>
#include "services.h"
#include "vendor/qrcodegen.h"
#include <math.h>
#include <string.h>

static void disc(const UiCanvas *c, int x, int y, int radius, int shade)
{
    for (int i=-radius; i<=radius; ++i) {
        int r=(int)sqrt((double)radius*radius-i*i);
        c->fill(c->ctx,x-r,y+i,2*r+1,1,shade);
    }
}

static bool symbol(const UiCanvas *c, int x, int y, const char *label)
{
    if (!strcmp(label,"＋")) {
        c->fill(c->ctx,x-15,y-1,31,2,6);
        c->fill(c->ctx,x-1,y-15,2,31,6);
    } else if (!strcmp(label,"○") || !strcmp(label,"●")) {
        disc(c,x,y,17,0);
        if (!strcmp(label,"○")) disc(c,x,y,14,15);
    } else return false;
    return true;
}

// Version 18 at medium correction fits 512 UTF-8 bytes and leaves
// four full quiet modules on every edge at a minimum of 4 pixels/module.
static void draw_qr(const UiCanvas *c, UiDirty box, const char *text)
{
    enum { VERSION=18, BYTES=qrcodegen_BUFFER_LEN_FOR_VERSION(VERSION) };
    uint8_t data[BYTES], scratch[BYTES];
    c->fill(c->ctx,box.x,box.y,box.w,box.h,15);
    if (!qrcodegen_encodeText(text,scratch,data,qrcodegen_Ecc_MEDIUM,
                              1,VERSION,qrcodegen_Mask_AUTO,true)) {
        c->text(c->ctx,box.x,box.y+180,box.w,28,UI_CENTER,"二维码生成失败");
        return;
    }
    int n=qrcodegen_getSize(data), scale=box.h/(n+8);
    int left=box.x+(box.w-n*scale)/2, top=box.y+(box.h-n*scale)/2;
    for (int y=0;y<n;++y) {
        int start=-1;
        for (int x=0;x<=n;++x) {
            if (x<n && qrcodegen_getModule(data,x,y)) {
                if (start<0) start=x;
            } else if (start>=0) {
                c->fill(c->ctx,left+start*scale,top+y*scale,(x-start)*scale,scale,0);
                start=-1;
            }
        }
    }
}

static void mark(const UiCanvas *c,int cx,int cy,int px,const char *name)
{
    if (c->icon) c->icon(c->ctx,cx-px/2,cy-px/2,px,name,0);
}

static void row_text(const UiCanvas *c,UiDirty b,const Node *node)
{
    const char *s=node->label;
    int y=b.y+b.h/2;
    if (*node->detail) {
        c->text(c->ctx,b.x,y-31,b.w-52,28,0,s);
        c->text(c->ctx,b.x,y+4,b.w-52,23,UI_MUTED,node->detail);
    } else c->text(c->ctx,b.x,y-15,b.w-52,30,0,s);
    if (*node->id) mark(c,b.x+b.w-15,y,21,"chevron_right");
    c->fill(c->ctx,b.x,b.y+b.h-1,b.w,1,13);
}

static void paint(const Node *node,const UiCanvas *c,Service *service,const char *icon)
{
    UiDirty b=node->box;
    int x=b.x,y=b.y,w=b.w,h=b.h,cx=x+w/2,cy=y+h/2;
    int flags=0,px=28;
    const char *s=node->label;
    switch (node->kind) {
    case TITLE:
        service_heading(service,c,s);
        return;
    case SECTION_TITLE:
        px=34;
        break;
    case TAB:
        ui_round(c,x+3,y+4,w-6,h-8,20,node->flags&SELECTED ? 1 : 14);
        flags=UI_CENTER|UI_INK_CENTER|(node->flags&SELECTED ? UI_WHITE : 0);
        px=26;
        break;
    case PROGRESS: {
        int advance=(w-4)*node->value/1000;
        c->text(c->ctx,x,y+6,w,26,0,s);
        ui_round(c,x,y+48,w,14,7,13);
        if (advance) ui_round(c,x+2,y+50,advance,10,5,1);
        return;
    }
    case SWITCH_ROW: {
        bool checked=(node->flags&SELECTED)!=0;
        c->text(c->ctx,x,cy-14,w-104,28,0,s);
        ui_round(c,x+w-82,cy-22,82,44,22,checked ? 1 : 11);
        disc(c,x+w-(checked ? 22 : 60),cy,17,15);
        c->fill(c->ctx,x,y+h-1,w,1,13);
        return;
    }
    case EMPTY_STATE:
        mark(c,cx,y+64,72,*icon ? icon : "apps");
        c->text(c->ctx,x,y+130,w,31,UI_CENTER,s);
        c->text(c->ctx,x,y+185,w,25,UI_CENTER|UI_MUTED,node->detail);
        return;
    case PALETTE:
        c->fill(c->ctx,x+2,y+2,w-4,h-4,node->value);
        flags=UI_CENTER|(node->value<8 ? UI_WHITE : 0);
        px=23;
        break;
    case SHADE:
        c->fill(c->ctx,x,y,w,h,11);
        return;
    case DIALOG:
    case SHEET:
        ui_round(c,x,y,w,h,32,15);
        c->text(c->ctx,x+24,y+(node->kind==DIALOG ? 42 : 26),w-48,32,UI_CENTER,s);
        if (node->kind==DIALOG)
            c->text(c->ctx,x+24,y+125,w-48,26,UI_CENTER|UI_MUTED,node->detail);
        return;
    case TOUCH_CELL:
        ui_round(c,x+3,y+3,w-6,h-6,10,node->flags&MARKED ? 2 : 13);
        flags=UI_CENTER|(node->flags&MARKED ? UI_WHITE : 0);
        px=22;
        break;
    case RESERVED:
        return;
    case INTRO:
        if (h>260) {
            const char *symbol_name=*icon ? icon : "apps";
            ui_round(c,cx-89,y+h-296,178,178,62,14);
            mark(c,cx,y+h-207,104,symbol_name);
        }
        c->text(c->ctx,x,y+h-49,w,32,UI_CENTER,s);
        return;
    case HINT:
        flags=UI_CENTER|UI_MUTED;
        px=25;
        break;
    case METRIC:
        flags=UI_CENTER;
        px=32;
        break;
    case SUBTITLE:
        flags=UI_MUTED;
        px=25;
        break;
    case TEXT:
        break;
    case ROW_LINK:
        row_text(c,b,node);
        return;
    case LINE_ITEM:
        c->fill(c->ctx,x,y+h-1,w,1,13);
        break;
    case PRIMARY:
    case BUTTON:
        if (node->flags&DISABLED) {
            c->text(c->ctx,x,cy-13,w,26,UI_CENTER|UI_MUTED,s);
            return;
        }
        ui_pill(c,x,cy-(h-4)/2,w,h-4,s,node->kind==PRIMARY);
        return;
    case TILE: {
        unsigned value=(unsigned)strtoul(s,NULL,10);
        int level=0;
        for (;value>1 && level<10;value>>=1) ++level;
        int shade=level ? 14-level*2 : 14;
        ui_round(c,x+5,y+5,w-10,h-10,18,level ? 7 : 14);
        if (level) ui_round(c,x+7,y+7,w-14,h-14,16,shade<1 ? 1 : shade);
        flags=UI_CENTER|UI_INK_CENTER|(shade<8 ? UI_WHITE : 0);
        px=strlen(s)>4 ? 26 : strlen(s)>3 ? 36 : 45;
        break;
    }
    case BOARD_TOP:
    case BOARD_BOTTOM:
    case BOARD_STAR:
    case BOARD: {
        int l=x==40 ? cx : x, r=x+w==644 ? cx+1 : x+w;
        c->fill(c->ctx,l,cy,r-l,1,7);
        int t=node->kind==BOARD_TOP ? cy : y;
        int end=node->kind==BOARD_BOTTOM ? cy+1 : y+h;
        c->fill(c->ctx,cx,t,1,end-t,7);
        if (node->kind==BOARD_STAR) disc(c,cx,cy,4,0);
        if (node->flags&(SELECTED|WINNING)) {
            int thick=node->flags&WINNING ? 4 : 2;
            ui_round(c,cx-23,cy-23,46,46,10,0);
            ui_round(c,cx-23+thick,cy-23+thick,46-2*thick,46-2*thick,9,15);
            if (!strcmp(s,"＋")) symbol(c,cx,cy,s);
        }
        if (node->flags&MARKED) disc(c,x+7,y+7,4,0);
        if (!strcmp(s,"＋")) return;
        if (symbol(c,cx,cy,s)) return;
        flags=UI_CENTER;
        px=24;
        break;
    }
    case DIRECTION:
    case CELL:
        if (!*s && !*node->id) return;
        if (*node->id) {
            int inset=w>190 ? 10 : 4;
            int bh=h>74 ? 72 : h-6;
            if (node->kind==DIRECTION) {
                ui_round(c,cx-47,cy-bh/2,94,bh,bh/2,14);
                flags=UI_CENTER|UI_INK_CENTER;
                px=25;
                break;
            }
            if (w>=130) {
                if (x==40) ui_pill(c,x,cy-bh/2,w-inset,bh,s,false);
                else if (x+w==644) ui_pill(c,x+inset,cy-bh/2,w-inset,bh,s,false);
                else ui_pill(c,x+inset/2,cy-bh/2,w-inset,bh,s,false);
                return;
            }
            ui_round(c,x+3,y+4,w-6,h-8,13,14);
        }
        flags=UI_CENTER|UI_INK_CENTER;
        px=w<100 ? 23 : 27;
        break;
    case IMAGE:
    case ART_CELL: {
        int bottom=*s ? 54 : 12;
        int height=h-bottom-12;
        if (*node->image) {
            if (!service_image(service,node->image,c,x+12,y+12,w-24,height))
                c->text(c->ctx,x,cy-12,w,24,UI_CENTER,"图片不可用");
            if (*s) c->text(c->ctx,x+6,y+h-39,w-12,24,UI_CENTER,s);
        } else {
            int wide=height*7/10;
            if (wide>w-24) wide=w-24;
            ui_round(c,cx-wide/2,y+12,wide,height,10,14);
            mark(c,cx,y+height/2,42,"gallery");
            c->text(c->ctx,x+4,y+h-39,w-8,23,UI_CENTER|UI_MUTED,s);
        }
        return;
    }
    case QR_CODE:
        draw_qr(c,b,s);
        return;
    }
    if (*s) c->text(c->ctx,x,cy-px/2,w,px,flags,s);
}

void draw_node(const Node *node,const UiCanvas *c,Service *service,const char *icon)
{
    paint(node,c,service,icon);
    if (!node->flags || node->kind==TOUCH_CELL || node->kind==SWITCH_ROW ||
        node->kind==TAB || node->kind==BOARD || node->kind==BOARD_TOP ||
        node->kind==BOARD_BOTTOM || node->kind==BOARD_STAR) return;
    UiDirty b=node->box;
    if (node->flags&(SELECTED|WINNING)) {
        int t=node->flags&WINNING ? 4 : 2;
        c->fill(c->ctx,b.x,b.y,b.w,t,0);
        c->fill(c->ctx,b.x,b.y+b.h-t,b.w,t,0);
        c->fill(c->ctx,b.x,b.y,t,b.h,0);
        c->fill(c->ctx,b.x+b.w-t,b.y,t,b.h,0);
    }
    if (node->flags&MARKED) disc(c,b.x+10,b.y+10,4,0);
}
