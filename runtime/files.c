#include "files.h"
#include "../platform/vendor/stb_image.h"
#include <stdlib.h>

// Keep only bounded grayscale pixels. The original stays in the staging area.
const char *preview_load(Preview *p,const char *path,int w,int h)
{
    int sw,sh,channels;
    if (!stbi_info(path,&sw,&sh,&channels) || sw<=0 || sh<=0) return "INVALID";
    if (sw>4096 || sh>4096 || sw*sh>1024*1024) return "LIMIT";
    int width=sw,height=sh;
    uint8_t *data=stbi_load(path,&width,&height,&channels,2);
    if (!data || width!=sw || height!=sh) {
        stbi_image_free(data);
        return "INVALID";
    }
    if (w>sw) w=sw;
    if (h>sh) h=sh;
    if (w*sh>h*sw) w=(h*sw+sh-1)/sh;
    else h=(w*sh+sw-1)/sw;
    uint8_t *pixels=malloc((size_t)w*h);
    if (pixels) {
        for (int y=0;y<h;++y) {
            for (int x=0;x<w;++x) {
                int pos=((y*sh/h)*sw+x*sw/w)*2;
                int gray=255-(255-data[pos])*data[pos+1]/255;
                pixels[y*w+x]=(uint8_t)((gray+8)/17);
            }
        }
    }
    stbi_image_free(data);
    if (!pixels) return "LIMIT";
    free(p->pixels);
    *p=(Preview){pixels,w,h};
    return NULL;
}

bool preview_draw(const Preview *p,const UiCanvas *canvas,int x,int y,int w,int h)
{
    if (!p->pixels || !canvas || !canvas->fill || w<1 || h<1 || w>UI_WIDTH || h>UI_HEIGHT ||
        x<0 || y<0 || x>UI_WIDTH-w || y>UI_HEIGHT-h) return false;
    if (w*p->h>h*p->w) {
        int inner=(h*p->w+p->h-1)/p->h;
        x+=(w-inner)/2;
        w=inner;
    } else {
        int inner=(w*p->h+p->w-1)/p->w;
        y+=(h-inner)/2;
        h=inner;
    }
    for (int row=0;row<h;++row) {
        const uint8_t *src=p->pixels+(row*p->h/h)*p->w;
        for (int col=0;col<w;) {
            int shade=src[col*p->w/w],first=col++;
            while (col<w && src[col*p->w/w]==shade) ++col;
            canvas->fill(canvas->ctx,x+first,y+row,col-first,1,shade);
        }
    }
    return true;
}
