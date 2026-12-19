#include "view.h"

void fill(View *v, int x, int y, int w, int h, int shade) {
    if (!v->c || !v->c->fill) return;
    int left=max_i(x,0), top=max_i(y,0);
    int width=min_i(x+w,v->landscape ? H : W)-left;
    int height=min_i(y+h,v->landscape ? W : H)-top;
    if (width>0 && height>0)
        v->c->fill(v->c->ctx,left,top,width,height,shade);
}

void round_box(View *v, int x, int y, int w, int h, int radius, int shade) {
    if (!v->c) return;
    int r=bound(radius,0,min_i(w,h)/2), dx=0;
    fill(v,x,y+r,w,h-2*r,shade);
    for (int i=0;i<r;i++) {
        int dy=2*(r-i)-1;
        while (dx<r && (2*dx+1)*(2*dx+1)+dy*dy<=4*r*r) dx++;
        fill(v,x+r-dx,y+i,w-2*(r-dx),1,shade);
        fill(v,x+r-dx,y+h-1-i,w-2*(r-dx),1,shade);
    }
}

void outline(View *v, int x, int y, int w, int h, int radius, int shade) {
    round_box(v,x,y,w,h,radius,shade);
    round_box(v,x+2,y+2,w-4,h-4,radius-2,15);
}

void label(View *v, int x, int y, int w, int size, int flags, const char *s) {
    if (!v->c || !v->c->text || !s || !*s || w<=0) return;
    v->c->text(v->c->ctx,x,y,w,size,flags,s);
}

int measure(View *v, int size, int flags, const char *s) {
    if (!s || !v->c) return 0;
    if (v->c->measure) return v->c->measure(v->c->ctx,size,flags,s);
    int w=0;
    while (*s) {
        if ((*s&0xc0)!=0x80)
            w+=(unsigned char)*s<128 ? (size+1)/2 : size;
        s++;
    }
    return w;
}

// Split at a UTF-8 boundary. The canvas handles truncation of the final line.
void lines(View *v, int x, int y, int w, int size, int flags, const char *s) {
    if (!v->c || !s) return;
    char first[128];
    int n=0, width=0;
    while (s[n]) {
        int end=n+1;
        while ((s[end]&0xc0)==0x80) end++;
        if (end>=(int)sizeof first || end-n>4) break;
        char glyph[5]={0};
        memcpy(glyph,s+n,end-n);
        int span=measure(v,size,flags,glyph);
        if (width+span>w) break;
        width+=span;
        n=end;
    }
    memcpy(first,s,n);
    first[n]=0;
    label(v,x,y,w,size,flags,first);
    if (s[n]) label(v,x,y+size+10,w,size,flags,s+n);
}

void icon(View *v, int cx, int cy, int size, const char *name) {
    icon_ink(v,cx,cy,size,name,0);
}

void icon_ink(View *v,int cx,int cy,int size,const char *name,int shade) {
    if (!v->c) return;
    int x=cx-size/2, y=cy-size/2;
    if (v->c->icon && v->c->icon(v->c->ctx,x,y,size,name,shade)) return;
    // Text-only host renderers and builds without the optional symbol pack.
    static const char *const names[]={
        "apps","back","battery","bluetooth","book","bookmark","check","chevron_left",
        "chevron_right","clock","display","files","font","gallery","info","list",
        "lock","more","plus","search","settings","sleep","style","transfer","wifi","refresh"
    };
    static const char *const glyphs[]={
        "田","＜","电","蓝","书","签","✓","＜","＞","时","显","夹","A","图","i",
        "三","锁","…","＋","查","设","眠","字","传","网","刷"
    };
    for (size_t i=0;i<sizeof names/sizeof *names;i++) {
        if (!strcmp(name,names[i])) {
            label(v,x,y,size,size,C|(shade==15 ? UI_WHITE : shade ? M : 0),glyphs[i]);
            return;
        }
    }
}

void avatar(View *v, int x, int y, int size) {
    if (!v->c) return;
    int r=size/2;
    round_box(v,x,y,size,size,r,9);
    round_box(v,x+1,y+1,size-2,size-2,r-1,14);
    round_box(v,x+size*55/100,y+size/7,size/4,size/4,r,4);
    // Two overlapping ridgelines clipped to the circle.
    int dy=r;
    for (int i=0;i<size;i++) {
        int dx=i-r;
        while (dy>0 && dx*dx+dy*dy>=r*r) dy--;
        while (dx*dx+(dy+1)*(dy+1)<r*r) dy++;
        int ridge=(i<r ? r-i : i-r)/2-size/6;
        int low=(i*2/5-size/12);
        fill(v,x+i,y+r+ridge,1,dy-ridge,8);
        fill(v,x+i,y+r+low,1,dy-low,1);
    }
}

// A stationary coastline for the desk clock. No timer or image asset needed.
void coastline(View *v) {
    if (!v->c) return;
    const int horizon=1058;
    round_box(v,133,910,142,142,71,5);
    for (int y=955;y<horizon;y+=9)
        fill(v,121+(y*27)%60,y,100+(y*9)%76,2,15);
    for (int i=0;i<4;i++) {
        int x=83+i*123, y=936-(i%3)*27;
        for (int j=0;j<12;j++) {
            int dy=j*j/26;
            fill(v,x-j,y-dy,2,2,2);
            fill(v,x+j,y-dy,2,2,2);
        }
    }
    fill(v,0,horizon,W,H-horizon,6);
    unsigned state=414;
    for (int y=horizon+2;y<H;y+=3) {
        state=1664525u*state+1013904223u;
        int x=200+(int)(state%54)-27, width=(int)(state%103)+38;
        fill(v,x-width/2,y,width,2,14);
        fill(v,(int)((state>>4)%384),y,38+(int)(state%90),2,1);
        fill(v,(int)((state>>8)%322),y+1,37,1,13);
    }
    for (int i=0;i<152;i++) {
        int base=horizon-20-(90-(i>90 ? i-90 : 90-i))/2;
        fill(v,i,base,1,horizon-base,11);
        fill(v,i,base+25,1,horizon-base-25,8);
    }
    for (int i=0;i<120;i++) {
        int half=12+i/12;
        fill(v,494-half,927+i,2*half,1,1);
        fill(v,497-half,927+i,half+3,1,15);
    }
    for (int i=0;i<21;i++) fill(v,494-i,888+i,2*i+1,1,1);
    fill(v,478,909,32,19,1);
    fill(v,482,911,10,13,15);
    fill(v,495,911,10,13,15);
    fill(v,472,924,44,5,1);
    fill(v,493,874,2,16,1);
    for (int y=952;y<1016;y+=26) fill(v,489,y,4,10,1);
    for (int i=116;i<W;i++) {
        int k=W-i;
        int coast=914+k*11/20+((i*17)%29-14)/3;
        fill(v,i,coast,1,H-coast,1);
        if (i%3) fill(v,i,coast+2,1,3+k%18,6);
    }
    for (int i=0;i<13;i++) {
        int x=548+12*i, height=73+(i*29)%61;
        for (int j=0;j<height;j+=2) {
            int half=j/7;
            fill(v,x-half,940-i*6+j,2*half+1,2,1);
        }
    }
}

void clock_text(const SharedModel *m, char *dst) {
    if (m->year<=0) strcpy(dst,"--:--");
    else snprintf(dst,6,"%02d:%02d",bound(m->hour,0,23),bound(m->minute,0,59));
}

void status(View *v, bool home) {
    const SharedModel *m=v->m;
    int y=home ? 34 : 25;
    char t[20];
    if (home) {
        avatar(v,40,21,52);
        label(v,107,y,318,26,0,*str(m->username) ? m->username : "小纸 Pico");
    } else {
        clock_text(m,t);
        label(v,36,y,120,24,0,t);
        label(v,142,y,276,23,C|M,m->signature);
    }
    battery(v,y);
}

void battery(View *v, int y) {
    const SharedModel *m=v->m;
    char t[20];
    int x=502;
    if (m->bluetooth || m->ble.connected) {
        icon(v,x,y+13,26,"bluetooth");
        x-=32;
    }
    if (m->wifi || m->net.connected) {
        icon(v,x,y+13,27,"wifi");
        x-=32;
    }
    if (m->charging) icon(v,x,y+13,20,"plus");
    if (m->battery>=0) {
        snprintf(t,sizeof t,"%d%%",min_i(m->battery,100));
        label(v,518,y,75,24,R,t);
    }
    outline(v,603,y,40,25,5,0);
    round_box(v,645,y+6,5,13,2,0);
    fill(v,608,y+5,30*bound(m->battery,0,100)/100,15,0);
}

void heading(View *v, const char *title, int count) {
    status(v,false);
    outline(v,40,85,64,64,32,11);
    icon(v,72,117,24,"back");
    label(v,122,96,452,42,0,title);
    if (count>=0) {
        char t[16];
        snprintf(t,sizeof t,"%d",count);
        label(v,140+measure(v,42,0,title),108,100,28,M,t);
    }
}

int tabs(View *v, int x, int y, int w, int n, const char *const *labels, int selected) {
    round_box(v,x,y,w,68,34,14);
    for (int i=0;i<n;i++) {
        int left=x+6+(w-12)*i/n, span=(w-12)/n;
        if (i==selected) outline(v,left,y+5,span,58,29,10);
        label(v,left,y+19,span,29,C|(i==selected ? 0 : M),labels[i]);
    }
    return tap(v,x,y,w,68) ? bound((v->e.x-x-6)*n/(w-12),0,n-1) : -1;
}

void layout_switch(View *v, int y, bool rows) {
    round_box(v,486,y,158,58,29,14);
    outline(v,490+rows*75,y+4,75,50,25,10);
    icon(v,527,y+29,27,"apps");
    icon(v,603,y+29,27,"list");
}

void pager(View *v, int x, int *page, int count) {
    char t[36];
    snprintf(t,sizeof t,"%d / %d",bound(*page+1,1,count),count);
    outline(v,x,1126,290,72,36,10);
    if (*page>0) icon(v,x+44,1162,26,"chevron_left");
    if (*page+1<count) icon(v,x+246,1162,26,"chevron_right");
    label(v,x+70,1147,150,29,C,t);
    if (tap(v,x,1126,290,72))
        flip(v,page,v->e.x<x+145 ? -1 : 1,count,158);
}

bool button(View *v, int x, int y, int w, const char *s, bool active) {
    if (active) round_box(v,x,y,w,72,36,1);
    else outline(v,x,y,w,72,36,10);
    label(v,x+8,y+22,w-16,27,C|(active ? UI_WHITE : 0),s);
    return tap(v,x,y,w,72);
}

// A missing action leaves only Cancel available.
bool confirm_buttons(View *v, int y, const char *action) {
    if (button(v,40,y,290,"取消",false)) back(v);
    return action && button(v,354,y,290,action,true);
}

void item(View *v, int y, const char *symbol, const char *title, const char *value) {
    int x=symbol ? 94 : 40;
    if (symbol) icon(v,58,y+49,32,symbol);
    label(v,x,y+34,350-x,30,0,title);
    label(v,350,y+34,246,29,M|R,value);
    icon(v,629,y+49,21,"chevron_right");
    fill(v,40,y+98,604,1,13);
}

void sheet(View *v, const char *title) {
    int y=panel_top(v->u->panel);
    round_box(v,0,y,W,H-y+44,44,8);
    round_box(v,2,y+2,W-4,H-y+42,42,15);
    if (title) {
        label(v,40,y+48,490,33,0,title);
        label(v,576,y+44,80,38,C,"×");
    } else round_box(v,309,y+24,66,7,4,9);
}

void toggle(View *v, int y, bool on) {
    if (on) round_box(v,550,y,88,48,24,1);
    else outline(v,550,y,88,48,24,10);
    round_box(v,555+40*on,y+5,38,38,19,on ? 15 : 8);
}

void progress(View *v, int x, int y, int w, int value) {
    round_box(v,x,y,w,6,3,12);
    round_box(v,x,y,w*bound(value,0,1000)/1000,6,3,1);
}

const char *book_type(const char *path) {
    const char *p=strrchr(str(path),'.');
    return p && (p[1]=='t' || p[1]=='T') ? "TXT" : "EPUB";
}

void cover(View *v, int x, int y, int w, int h, const SharedBook *b) {
    if (!v->c) return;
    outline(v,x,y,w,h,5,6);
    if (*str(b->cover) && (v->c->cover || v->c->image)) {
        (v->c->cover ? v->c->cover : v->c->image)(v->c->ctx,x+1,y+1,w-2,h-2,b->cover);
        return;
    }
    const char *title=str(b->title);
    unsigned seed=0;
    for (const char *p=title;*p;p++) seed=seed*31+(unsigned char)*p;
    int pattern=seed%7;
    if (pattern==3 || pattern==4 || pattern==6) {
        int tile=pattern==3 ? w/13 : pattern==4 ? w/6 : w/19;
        for (int j=2;j<h-2;j+=tile) {
            for (int i=2;i<w-2;i+=tile) {
                int dx=min_i(w-2-i,tile), dy=min_i(h-2-j,tile);
                if (pattern==6) {
                    seed=seed*1664525u+1013904223u;
                    fill(v,x+i,y+j,dx,dy,13);
                    if (seed%4==0) fill(v,x+i,y+j,min_i(3,dx),min_i(3,dy),1);
                } else if (pattern==3) {
                    int tone=2+11*i/w;
                    fill(v,x+i,y+j,dx,dy,tone);
                    fill(v,x+i+2,y+j+2,dx-4,dy-4,15-tone);
                } else fill(v,x+i,y+j,dx,dy,((i/tile+j/tile)&1) ? 7 : 12);
            }
        }
    } else {
        bool moon=pattern==5 || pattern==0;
        for (int j=2;j<h-2;j++) {
            int tone=(moon ? 4 : 9)+j*6/h;
            fill(v,x+2,y+j,w-4,1,tone);
        }
        if (moon) round_box(v,x+w/4,y+h/5,w/3,w/3,w,14);
        for (int row=0;row<3;row++) {
            for (int i=2;i<w-2;i+=2) {
                int f=(i*100/w+(seed>>row)%83)%70;
                int ridge=(f<35 ? f : 70-f)/2;
                int top=h*(54+row*12+ridge)/100;
                fill(v,x+i,y+top,min_i(2,w-2-i),h-2-top,8-row*3);
            }
        }
    }
    int size=w/6, stripe=x+w-size-2*w/10;
    int n=0;
    const char *s=title;
    while (*s && n<5) {
        do { s++; } while ((*s&0xc0)==0x80);
        n++;
    }
    outline(v,stripe,y+w/9,size+10,(size+2)*n+10,0,2);
    s=title;
    for (int i=0;i<n;i++) {
        char ch[5]={0};
        int j=0;
        do { ch[j++]=*s++; } while ((*s&0xc0)==0x80 && j<4);
        label(v,stripe+4,y+w/9+5+i*(size+2),size+2,size,C,ch);
    }
    int badge=w*36/100;
    round_box(v,x+w/14,y+h-w/4,badge,w/6,3,1);
    label(v,x+w/14,y+h-w/4+w/38,badge,w/9,C|UI_WHITE,book_type(b->path));
}
