#include "shapes.h"
#include "../ui/pills.h"
#include <stdlib.h>
#include "services.h"
#include "vendor/qrcodegen.h"
#include <math.h>
#include <stdio.h>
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

// Typeset fallback jackets use the same cover area as downloaded art.
// All coordinates are local to the node so partial updates never cross hit boxes.
static void jacket(const Node *n,const UiCanvas *c,Service *svc,int x,int y,int w,int h)
{
    if (*n->image && service_image(svc,n->image,c,x,y,w,h)) return;
    unsigned seed=0;
    for (const unsigned char *s=(const unsigned char *)n->label;*s;s++) seed=seed*31+*s;
    int paper=10+seed%5,ink=2+seed%5;
    ui_round(c,x,y,w,h,4,paper);
    c->fill(c->ctx,x+4,y+1,2,h-2,ink);
    c->fill(c->ctx,x+7,y+2,1,h-4,15);
    // Sun, three layers of hills and a fine horizon, like a small woodcut.
    disc(c,x+w*(3+(seed>>4)%4)/9,y+h*3/10,w/9,15);
    for (int i=9;i<w;i++) {
        int t=i*100/w;
        int a=abs(t-(int)(seed%64+16)),b=abs(t-(int)((seed>>7)%80+12));
        int top=y+h*(36+a/2+((t+7)%13)/4)/100;
        int near=y+h*(53+b/3)/100;
        int base=y+h*83/100;
        c->fill(c->ctx,x+i,top,1,base-top,9);
        c->fill(c->ctx,x+i,near,1,base-near,ink+2);
        int shore=y+h*(76-(t-48)*(t-48)/220)/100;
        c->fill(c->ctx,x+i,shore,1,base-shore,ink);
    }
    c->fill(c->ctx,x+9,y+h*85/100,w-9,1,ink);
    // Vertical title slip on a large fallback jacket. Keep complete UTF-8 scalars.
    if (w<78 || !*n->label) return;
    int px=w/6,top=y+h/12,left=x+w-px-20;
    const unsigned char *p=(const unsigned char *)n->label;
    int count=0;
    char glyph[5][5]={{0}};
    while (*p && count<5) {
        int bytes=0;
        do { glyph[count][bytes++]=(char)*p++; } while ((*p&0xc0)==0x80 && bytes<4);
        count++;
    }
    int high=(px+2)*count+12;
    c->fill(c->ctx,left,top,px+10,high,2);
    c->fill(c->ctx,left+1,top+1,px+8,high-2,15);
    for (int i=0;i<count;i++)
        c->text(c->ctx,left+3,top+6+i*(px+2),px+4,px,UI_CENTER,glyph[i]);
}

// Open pages and a rising sun. Scan lines keep the illustration crisp at 4 bpp.
static void frontispiece(const UiCanvas *c,int x,int y)
{
    disc(c,x+30,y-49,41,2);
    for (int i=0;i<9;i++) {
        int a=11+i*9;
        c->fill(c->ctx,x-102,y-60+i*6,a,2,8);
    }
    for (int i=-138;i<=138;i++) {
        int t=abs(i);
        int curve=(t-102)*(t-102)/360;
        int top=y-9+curve;
        c->fill(c->ctx,x+i,top,1,98,15);
        c->fill(c->ctx,x+i,top,1,4,1);
        c->fill(c->ctx,x+i,top+98,1,4,1);
        c->fill(c->ctx,x+i,top+108-t/38,1,2,4);
        c->fill(c->ctx,x+i,top+117-t/20,1,2,6);
        if (t<2 || t>=135) c->fill(c->ctx,x+i,top,1,100,1);
        if (t>19 && t<116) for (int j=0;j<4;j++)
            if (t>42 || j<3) c->fill(c->ctx,x+i,top+25+15*j,1,2,10);
    }
}

static void book_node(const Node *n,const UiCanvas *c,Service *svc)
{
    UiDirty b=n->box;
    int x=b.x,y=b.y,w=b.w,h=b.h,cy=y+h/2;
    int pct=n->value-1;
    char progress[16]="";
    if (pct>=0) snprintf(progress,sizeof progress,"%d%%",pct);
    if (n->kind==BOOK_TILE) {
        int height=h-100,wide=height*7/10;
        if (wide>w-28) wide=w-28;
        jacket(n,c,svc,x+(w-wide)/2,y+15,wide,height);
        c->text(c->ctx,x+8,y+h-72,w-16,27,UI_CENTER,n->label);
        if (*n->detail) c->text(c->ctx,x+8,y+h-35,w-16,22,UI_CENTER|UI_MUTED,n->detail);
        return;
    }
    bool featured=n->kind==BOOK_HEAD;
    int height=h-26,wide=height*7/10;
    jacket(n,c,svc,x,y+13,wide,height);
    int left=x+wide+24,space=w-wide-24;
    c->text(c->ctx,left,cy-(featured?52:34),space,featured?34:30,0,n->label);
    if (*n->detail) c->text(c->ctx,left,cy+(featured?-5:9),space-(pct>=0?100:0),24,UI_MUTED,n->detail);
    if (pct>=0) {
        c->text(c->ctx,x+w-96,cy+(featured?-5:9),96,24,UI_RIGHT,progress);
        if (featured) {
            c->fill(c->ctx,left,cy+45,space,4,13);
            if (pct) c->fill(c->ctx,left,cy+45,space*pct/100,4,2);
        }
    }
    if (!featured) c->fill(c->ctx,left,y+h-1,space,1,13);
}

static void paint(const Node *node,const UiCanvas *c,Service *service,const char *icon)
{
    UiDirty b=node->box;
    int x=b.x,y=b.y,w=b.w,h=b.h,cx=x+w/2,cy=y+h/2;
    int flags=0,px=28;
    const char *s=node->label;
    switch (node->kind) {
    case FRONTISPIECE:
        frontispiece(c,cx,y+177);
        c->text(c->ctx,x,y+h-60,w,38,UI_CENTER,s);
        return;
    case BOOK_TILE:
    case BOOK_HEAD:
    case BOOK_ROW:
        book_node(node,c,service);
        return;
    case CHAPTER_ROW: {
        bool current=node->flags&MARKED;
        if (current) ui_round(c,x,cy-21,6,42,3,1);
        c->text(c->ctx,x+19,cy-14,w-19-(*node->detail?137:0),27,UI_INK_CENTER,s);
        if (*node->detail) c->text(c->ctx,x+w-132,cy-12,132,23,
            UI_INK_CENTER|UI_RIGHT|(current?0:UI_MUTED),node->detail);
        c->fill(c->ctx,x,y+h-1,w,1,13);
        return;
    }
    case SEGMENT: {
        // Adjacent halves share a track without drawing into one another.
        ui_round(c,x,y+5,w,h-10,31,14);
        c->fill(c->ctx,node->value ? x : cx,y+5,w/2,h-10,14);
        if (node->flags&SELECTED) {
            ui_round(c,x+4,y+9,w-8,h-18,27,9);
            ui_round(c,x+6,y+11,w-12,h-22,25,15);
        }
        c->text(c->ctx,x,cy-13,w,26,UI_CENTER|UI_INK_CENTER|(node->flags&SELECTED?0:UI_MUTED),s);
        return;
    }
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
        node->kind==SEGMENT || node->kind==CHAPTER_ROW || node->kind==TAB || node->kind==BOARD || node->kind==BOARD_TOP ||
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
