#include "catalog.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdio.h>
#include <unistd.h>

// Inject allocator failures for the decoder only. Keep live-byte counts
// across resize failures to verify that no buffers outlive a draw.
typedef union { size_t n; max_align_t align; } Header;
static size_t live, peak, budget=SIZE_MAX;
static int fail_at, calls;

static void *resize_buffer(void *p, size_t n)
{
    Header *old=p ? (Header *)p-1 : NULL;
    size_t before=old ? old->n : 0;
    if (++calls==fail_at || n>budget-(live-before)) return NULL;
    Header *h=realloc(old,sizeof(*h)+n);
    if (!h) return NULL;
    h->n=n;
    live=live-before+n;
    if (peak<live) peak=live;
    return h+1;
}

static void drop_buffer(void *p)
{
    if (!p) return;
    Header *h=(Header *)p-1;
    live-=h->n;
    free(h);
}

static int reads, fail_read, seeks;

static size_t instrument_read(void *data, size_t size, size_t count, FILE *file)
{
    if (++reads==fail_read) return 0;
    return fread(data,size,count,file);
}

static int instrument_seek(FILE *file, long offset, int origin)
{
    ++seeks;
    return fseek(file,offset,origin);
}

#define fread instrument_read
#define fseek instrument_seek
#define STBI_MALLOC(n) resize_buffer(NULL,n)
#define STBI_REALLOC(p,n) resize_buffer(p,n)
#define STBI_FREE(p) drop_buffer(p)
#include "../platform/image.c"

#include "manifest.h"
int manifest_read(const char *path, Manifest *out)
{
    (void)path;
    (void)out;
    return -1;
}

static uint8_t shades[UI_HEIGHT][UI_HEIGHT], opacity[UI_HEIGHT][UI_HEIGHT];
static int pixels,x0,x1,y0,y1;
void raster_pixel(Raster *r, int x, int y, int shade, int alpha)
{
    assert(!r && x>=0 && x<UI_HEIGHT && y>=0 && y<UI_HEIGHT);
    assert(shade>=0 && shade<=15 && alpha>=0 && alpha<=255);
    shades[y][x]=shade;
    opacity[y][x]=alpha;
    if (!pixels || x<x0) x0=x;
    if (!pixels || x>x1) x1=x;
    if (!pixels || y<y0) y0=y;
    if (!pixels || y>y1) y1=y;
    ++pixels;
}

static void bounds(int x, int y, int w, int h)
{
    assert(!live && pixels==w*h && x0==x && y0==y && x1==x+w-1 && y1==y+h-1);
    pixels=0;
}

static void scanlines(void)
{
    const int depths[]={1,4,8,16,24,32};
    const int expected[]={5,9,2,15};
    for (unsigned i=0; i<6; ++i) {
        for (int top=0; top<=1; ++top) {
            char path[64];
            snprintf(path,sizeof(path),"pattern-%d-%d.bmp",depths[i],top);
            int n=depths[i]==1 ? 2 : 4;
            reads=seeks=0;
            raster_image(NULL,2,5,5,3,path);
            bounds(2,5,5,3);
            assert(reads<=5 && seeks<=4);
            for (int y=0; y<3; ++y) for (int x=0; x<5; ++x) {
                assert(shades[5+y][2+x]==expected[(x+y)%n]);
                assert(opacity[5+y][2+x]==255);
            }
            reads=seeks=0;
            raster_cover(NULL,0,0,90,90,path);
            bounds(0,0,90,90);
            assert(reads<=5 && seeks<=4);
            assert(shades[0][0]==expected[1] && shades[89][89]==expected[5%n]);
        }
    }
    const char *bad[]={"file-length","offset","short-header","negative-width","negative-height",
        "zero-height","planes","bpp","pixel-length","palette","truncated-palette","color-index"};
    for (unsigned i=0; i<sizeof(bad)/sizeof(bad[0]); ++i) {
        char path[64];
        snprintf(path,sizeof(path),"%s.bmp",bad[i]);
        raster_image(NULL,0,0,684,1216,path);
        assert(!pixels && !live);
    }
    // Simulate a card short-read at every stage. Completed rows remain visible,
    // but the failed row and all subsequent rows must be skipped.
    for (fail_read=1; fail_read<=5; ++fail_read) {
        reads=0;
        pixels=0;
        raster_image(NULL,0,0,5,3,"pattern-8-1.bmp");
        assert(reads==fail_read && !live && pixels==(fail_read<=3 ? 0 : 5*(fail_read-3)));
    }
    fail_read=pixels=0;
}

int main(void)
{
    scanlines();
    Sources s;
    assert(sources_init(&s,"sd",NULL));
    Catalog *c=catalog_scan(&s);
    assert(c && c->photos==1 && c->count==1 && !strcmp(c->book[0].cover,"sd/covers/book.BmP"));
    catalog_free(c);
    const char *paths[]={"wide.bmp","wide.jpg"};
    for (unsigned i=0;i<2;++i) {
        raster_image(NULL,0,0,684,1216,paths[i]);
        bounds(340,607,4,2);
        assert(shades[607][340]==0 && shades[607][343]==15);
        raster_image(NULL,40,194,604,879,paths[i]);
        bounds(340,632,4,2);
        raster_cover(NULL,10,20,2,2,paths[i]);
        bounds(10,20,2,2);
        assert(shades[20][10]==5 && shades[21][11]==10);
    }
    raster_image(NULL,41,60,3,2,"small.bmp");
    bounds(41,60,3,2);
    raster_image(NULL,0,0,8,2,"one-bit.bmp");
    bounds(0,0,8,2);
    assert(shades[0][0]==15 && shades[0][1]==0);
    raster_image(NULL,40,100,604,400,"alpha.png");
    bounds(341,298,2,3);
    assert(shades[298][341]==10 && opacity[298][341]==85);
    assert(raster_illustration(NULL,40,100,604,400,"alpha.png",UI_ART_FIT));
    bounds(208,100,267,400);
    assert(raster_illustration(NULL,40,100,604,400,"alpha.png",UI_ART_BACKGROUND));
    bounds(40,100,604,400);
    assert(raster_illustration(NULL,0,0,2,3,"alpha.png",UI_ART_DARK));
    bounds(0,0,2,3);
    assert(shades[1][1]==7 && opacity[1][1]==255);
    assert(raster_illustration(NULL,0,0,2,3,"alpha.png",UI_ART_LIGHT));
    bounds(0,0,2,3);
    assert(shades[1][1]==14 && opacity[1][1]==255);
    for (int mode=UI_ART_DARK;mode<=UI_ART_LIGHT;mode++) {
        assert(raster_illustration(NULL,0,0,8,2,"one-bit.bmp",mode));
        bounds(0,0,8,2);
        assert(shades[0][0]==(mode==UI_ART_DARK ? 8 : 15));
        assert(shades[0][1]==(mode==UI_ART_DARK ? 0 : 7));
        assert(raster_illustration(NULL,0,0,2,3,"clear.png",mode));
        bounds(0,0,2,3);
        assert(shades[1][1]==(mode==UI_ART_DARK ? 8 : 15) && opacity[1][1]==255);
    }
    assert(!raster_illustration(NULL,40,100,604,400,"bad.png",UI_ART_FIT));
    raster_image(NULL,0,0,6,2,"tall.png");
    bounds(2,0,1,2);
    raster_image(NULL,0,0,1216,684,"line.png");
    bounds(0,341,1216,1);
    raster_cover(NULL,5,6,2,2,"single.png");
    bounds(5,6,2,2);
    assert(shades[6][5]==10 && shades[7][6]==10);
    const char *bad[]={"bad.bmp","bad.png","compressed.bmp","large.bmp","axis.bmp","axis.png","missing"};
    for (unsigned i=0; i<sizeof(bad)/sizeof(bad[0]); ++i) {
        raster_image(NULL,0,0,684,1216,bad[i]);
        assert(!live && !pixels);
    }
    const char *valid[]={"wide.jpg","alpha.png","wide.bmp"};
    for (unsigned i=0; i<3; ++i) {
        for (fail_at=1; fail_at<=32; ++fail_at) {
            calls=pixels=0;
            raster_image(NULL,0,0,684,1216,valid[i]);
            assert(!live && (!pixels || pixels==(i==1 ? 6 : 8)));
        }
    }
    fail_at=pixels=0;
    budget=1;
    for (unsigned i=0; i<3; ++i) {
        raster_image(NULL,0,0,684,1216,valid[i]);
        assert(!pixels && !live);
    }
    budget=1024*1024;
    raster_image(NULL,0,0,684,1216,"maximum.png");
    bounds(0,437,684,342);
    assert(!live);
    peak=0;
    raster_image(NULL,0,0,684,1216,"title.png");
    bounds(68,0,547,1216);
    assert(shades[600][80]==10 && opacity[600][80]==85);
    raster_cover(NULL,0,0,144,196,"cover.png");
    bounds(0,0,144,196);
    assert(shades[0][2]==10 && opacity[0][2]==85);
    raster_image(NULL,0,0,684,1216,"broken.png");
    assert(!pixels && !live);
    if (!access("cover.jpg",F_OK)) {
        raster_cover(NULL,0,0,144,196,"cover.jpg");
        bounds(0,0,144,196);
        assert(shades[110][4]==0 && shades[110][130]==15);
    }
    printf("large EPUB checks: peak=%zu decoder bytes, limit=%zu\n",peak,budget);
    budget=5999;
    raster_image(NULL,0,0,684,1216,"maximum.bmp");
    assert(!pixels && !live);
    budget=32768;
    peak=0;
    raster_image(NULL,0,0,684,1216,"longest.bmp");
    bounds(0,605,684,5);
    assert(peak==16384);
    peak=0;
    clock_t start=clock();
    for (int i=0; i<5; ++i) {
        reads=seeks=0;
        raster_image(NULL,0,0,684,1216,"maximum.bmp");
        bounds(0,437,684,342);
        assert(peak==6000 && reads==343 && seeks<=344);
    }
    printf("image checks passed: 2MP BMP peak=%zu decoder bytes, %.2f ms/draw (host CPU)\n",
           peak,200.0*(clock()-start)/CLOCKS_PER_SEC);
    return 0;
}
