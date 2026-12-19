#include "raster.h"
#include <stdlib.h>
#include <stdint.h>

// Never exhaust the internal heap needed for the display and card driver.
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define STBI_MALLOC(n) heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)
#define STBI_REALLOC(p,n) heap_caps_realloc(p,n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)
#define STBI_FREE(p) heap_caps_free(p)
#endif
#define STBI_MAX_DIMENSIONS 4096
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STB_IMAGE_IMPLEMENTATION
#include "vendor/stb_image.h"
#include "scaled_image.h"

typedef struct {
    int bits, stride, colors, last;
    long offset;
    bool bottom_up;
} Bitmap;

static uint32_t le16(const uint8_t *p)
{
    return p[0]+(p[1]<<8);
}

static uint32_t le32(const uint8_t *p)
{
    return le16(p)+(le16(p+2)<<16);
}

static bool dimensions(uint32_t w, uint32_t h)
{
    return w && h && w<=4096 && h<=4096 && w*h<=2000000;
}

// Windows BI_RGB. Validate all declared spans before allocating one padded
// BGR scanline and (for indexed images) the palette immediately after it.
static uint8_t *open_bitmap(FILE *f, Bitmap *b, int *sw, int *sh)
{
    uint8_t h[54];
    if (fread(h,1,sizeof(h),f)!=sizeof(h) || fseek(f,0,SEEK_END)) return NULL;
    long bytes=ftell(f);
    uint32_t dib=le32(h+14), w=le32(h+18), height=le32(h+22);
    b->bottom_up=height<0x80000000u;
    if (!b->bottom_up) height=0u-height;
    if (!dimensions(w,height) || bytes<54 || le32(h+2)!=(uint64_t)bytes ||
        (dib!=40 && dib!=52 && dib!=56 && dib!=108 && dib!=124) ||
        le16(h+26)!=1 || le32(h+30)!=0) return NULL;
    int bits=le16(h+28);
    if (bits!=1 && bits!=4 && bits!=8 && bits!=16 && bits!=24 && bits!=32) return NULL;
    uint32_t colors=le32(h+46), maximum=bits<=8 ? 1u<<bits : 0;
    if (colors>maximum) return NULL;
    if (!colors) colors=maximum;
    uint32_t stride=((w*bits+31)/32)*4, offset=le32(h+10), size=le32(h+34);
    if (offset<14+dib+4*colors || offset>(uint32_t)bytes || stride*height>(uint32_t)bytes-offset ||
        (size && size!=stride*height)) return NULL;
    uint8_t *row=STBI_MALLOC(stride+4*colors);
    if (!row) return NULL;
    if (colors && (fseek(f,14+dib,SEEK_SET) || fread(row+stride,4,colors,f)!=colors)) {
        STBI_FREE(row);
        return NULL;
    }
    b->stride=stride;
    b->colors=colors;
    b->bits=bits;
    b->offset=offset;
    b->last=-2;
    *sw=w;
    *sh=height;
    return row;
}

// Traverse in physical order, seeking only over skipped source rows.
// A crop enlarged to fill a cover can use the same scanline many times.
static bool bitmap_row(FILE *f, Bitmap *b, uint8_t *row, int index)
{
    if (index==b->last) return true;
    if (index!=b->last+1 && fseek(f,b->offset+index*b->stride,SEEK_SET)) return false;
    if (!fread(row,b->stride,1,f) || ferror(f)) return false;
    b->last=index;
    return true;
}

static int bitmap_gray(const Bitmap *b, const uint8_t *row, int x)
{
    int bits=b->bits;
    if (bits<=8) {
        int shift=8-bits-(x*bits)%8;
        int index=(row[x*bits/8]>>shift)&((1<<bits)-1);
        if (index>=b->colors) return -1;
        row+=b->stride+4*index;
    } else if (bits==16) {
        // BI_RGB uses 5-5-5, not the bitfields encoding of 5-6-5.
        int v=le16(row+2*x);
        int value=77*((v>>10)&31)+150*((v>>5)&31)+29*(v&31);
        return (value*255+3968)/(31*256);
    } else row+=x*(bits/8);
    return (77*row[2]+150*row[1]+29*row[0]+128)>>8;
}

typedef enum { PHOTO, ILLUSTRATION, COVER, DARK_PAGE, LIGHT_PAGE, PROBE } ImageMode;

static inline void emit_image_pixel(void *ctx, int x, int y, int pos, int gray, int shade,
                                    int alpha, ImageMode mode, uint8_t *thumb, bool *opaque)
{
    if (mode==DARK_PAGE || mode==LIGHT_PAGE) {
        if (alpha<255) {
            int s=(255-gray)*alpha+127;
            gray=255-((s+1+(s>>8))>>8);
        }
        int s=gray*8+127;
        shade=((s+1+(s>>8))>>8)+(mode==LIGHT_PAGE ? 7 : 0);
        alpha=255;
    }
    if (thumb) {
        if (alpha!=255) *opaque=false;
        if (pos&1) thumb[pos/2]|=(uint8_t)shade;
        else thumb[pos/2]=(uint8_t)(shade<<4);
    }
    raster_pixel(ctx,x,y,shade,alpha);
}

static int draw_image(void *ctx,int x,int y,int w,int h,const char *path,ImageMode mode,
                       const uint8_t *data,int bytes,uint8_t *thumb)
{
    int limit=mode==ILLUSTRATION ? 2*UI_HEIGHT : UI_HEIGHT;
    if (!path || !*path || w<1 || h<1 || w>limit || h>limit ||
        x < -UI_HEIGHT || y < -UI_HEIGHT || x>=UI_HEIGHT || y>=UI_HEIGHT) return false;
    FILE *f=data ? NULL : fopen(path,"rb");
    if (!data && !f) return false;
    int valid=0;
    bool bmp=f && fgetc(f)=='B' && fgetc(f)=='M';
    uint8_t *src=NULL;
    Bitmap bitmap={0};
    int sw=0, sh=0;
    stbi_info_res info={0};
    if (f && fseek(f,0,SEEK_SET)) goto done;
    if (bmp) {
        src=open_bitmap(f,&bitmap,&sw,&sh);
        if (!src) goto done;
    } else {
        info=data ? stbi_info2_from_memory(data,bytes) : stbi_info2_from_file(f);
        sw=info.x;
        sh=info.y;
        if (!info.type || sw<=0 || sh<=0 || sw>4096 || sh>4096 || sw*sh>12000000) goto done;
    }
    if (bmp && mode==PROBE) {
        for (int j=0; bmp && j<sh; ++j) {
            if (!bitmap_row(f,&bitmap,src,j)) goto done;
            if (bitmap.bits<=8)
                for (int i=0;i<sw;++i) if (bitmap_gray(&bitmap,src,i)<0) goto done;
        }
        valid=true;
        goto done;
    }
    int cw=sw, ch=sh;
    if (mode==COVER || mode==DARK_PAGE || mode==LIGHT_PAGE) {
        if (sw*h>sh*w) cw=(sh*w+h/2)/h;
        else ch=(sw*h+w/2)/w;
        if (!cw) cw=1;
        if (!ch) ch=1;
    } else {
        int dw=sw, dh=sh;
        if (mode==ILLUSTRATION || sw>w || sh>h) {
            if (sw*h>sh*w) { dw=w; dh=(sh*w+sw/2)/sw; }
            else { dh=h; dw=(sw*h+sh/2)/sh; }
        }
        if (!dw) dw=1;
        if (!dh) dh=1;
        x+=(w-dw)/2;
        y+=(h-dh)/2;
        w=dw;
        h=dh;
    }
    bool scaled=false;
    if (!bmp && sw*sh>192*1024) {
        stbi__context in;
        if (data) stbi__start_mem(&in,data,bytes);
        else {
            if (fseek(f,0,SEEK_SET)) goto done;
            stbi__start_file(&in,f);
        }
        src=STBI_MALLOC(w*h);
        if (!src) goto done;
        Sampled out={sw,sh,cw,ch,w,h,src};
        scaled=info.type==STBI_type_jpeg ? sample_jpeg(&in,&out) : sample_png(&in,&out);
        if (!scaled) {
            STBI_FREE(src);
            src=NULL;
        }
    }
    if (!bmp && !scaled) {
        // Uncommon color spaces, progressive JPEG and Adam7 retain stb's
        // original decoder, with the same upper bound for whole-image loads.
        if (!dimensions(sw,sh) || (f && fseek(f,0,SEEK_SET))) goto done;
        src=data ? stbi_load_from_memory(data,bytes,&sw,&sh,NULL,2) :
                   stbi_load_from_file(f,&sw,&sh,NULL,2);
        if (!src || sw!=info.x || sh!=info.y) goto done;
    }
    if (f && ferror(f)) goto done;
    if (mode==PROBE) {
        valid=1;
        goto done;
    }
    bool opaque=true;
    int den=2*w, step=2*cw;
    int col0=(sw-cw)/2+cw/den, rem0=cw%den, qs=step/den, rs=step%den;
    for (int line=0; line<h; ++line) {
        int j=bitmap.bottom_up ? h-1-line : line;
        int row=(sh-ch)/2+(2*j+1)*ch/(2*h);
        if (bmp && !bitmap_row(f,&bitmap,src,bitmap.bottom_up ? sh-1-row : row)) goto done;
        if (scaled) {
            const uint8_t *srow=src+j*w;
            for (int i=0; i<w; ++i) {
                int v=srow[i], shade=v>>4, alpha=(v&15)*17;
                emit_image_pixel(ctx,x+i,y+j,j*w+i,shade*17,shade,alpha,mode,thumb,&opaque);
            }
            continue;
        }
        int col=col0, rem=rem0;
        const uint8_t *srow=bmp ? NULL : src+row*sw*2;
        for (int i=0; i<w; ++i) {
            int gray=bmp ? bitmap_gray(&bitmap,src,col) : srow[col*2];
            if (gray<0) goto done;
            int shade=((gray+8)*241)>>12, alpha=bmp ? 255 : srow[col*2+1];
            col+=qs; rem+=rs; if (rem>=den) { rem-=den; ++col; }
            emit_image_pixel(ctx,x+i,y+j,j*w+i,gray,shade,alpha,mode,thumb,&opaque);
        }
    }
    valid=thumb && !opaque ? -1 : 1;
done:
    stbi_image_free(src);
    return f && fclose(f) ? 0 : valid;
}

bool raster_valid_image(const char *path)
{
    return draw_image(NULL,0,0,1,1,path,PROBE,NULL,0,NULL);
}

void raster_image(void *ctx, int x, int y, int w, int h, const char *path)
{
    draw_image(ctx,x,y,w,h,path,PHOTO,NULL,0,NULL);
}

bool raster_illustration(void *ctx, int x, int y, int w, int h, const char *path, UiArtMode mode)
{
    ImageMode draw=mode==UI_ART_DARK ? DARK_PAGE : mode==UI_ART_LIGHT ? LIGHT_PAGE :
                   mode==UI_ART_BACKGROUND ? COVER : ILLUSTRATION;
    return draw_image(ctx,x,y,w,h,path,draw,NULL,0,NULL)==1;
}

void raster_cover(void *ctx, int x, int y, int w, int h, const char *path)
{
    draw_image(ctx,x,y,w,h,path,COVER,NULL,0,NULL);
}

// A transparent source depends on the current background. Draw it, but do not
// cache it or blend twice. A decode error leaves the frame untouched.
int raster_thumbnail(Raster *r,int x,int y,int w,int h,const char *path,
                     const uint8_t *data,int bytes,uint8_t *thumb)
{
    return draw_image(r,x,y,w,h,path,COVER,data,bytes,thumb);
}
