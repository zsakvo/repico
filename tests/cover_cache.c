#define _POSIX_C_SOURCE 200809L
#include "raster.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <fcntl.h>
#include <sys/stat.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000.0+t.tv_nsec/1e6;
}

static Raster *r;
static UiCanvas canvas;
static uint8_t expected[FRAME_BYTES], old[FRAME_BYTES];

static void draw(const char *path,int w,int h,int background,int rotation)
{
    raster_set_rotation(r,0);
    raster_set_clip(r,(UiDirty){0});
    canvas.fill(r,0,0,684,1216,background);
    raster_set_rotation(r,rotation);
    if (rotation) raster_set_clip(r,(UiDirty){24,27,w-30,h-35});
    raster_cover(r,9,11,w,h,path);
    memcpy(expected,raster_pixels(r),FRAME_BYTES);
    raster_set_rotation(r,0);
    raster_set_clip(r,(UiDirty){0});
    canvas.fill(r,0,0,684,1216,background);
    raster_set_rotation(r,rotation);
    if (rotation) raster_set_clip(r,(UiDirty){24,27,w-30,h-35});
    canvas.cover(r,9,11,w,h,path);
    assert(!memcmp(expected,raster_pixels(r),FRAME_BYTES));
}

static void bench(char **paths,int n,int w,int h)
{
    double plain=0,cold=0,warm=0;
    raster_set_rotation(r,0);
    raster_set_clip(r,(UiDirty){0});
    enum { COUNT=6 };
    for (int j=0;j<COUNT;++j) {
        double start=now();
        for (int i=0;i<n;++i) raster_cover(r,0,0,w,h,paths[i]);
        plain+=now()-start;
        raster_drop_covers(r);
        start=now();
        for (int i=0;i<n;++i) canvas.cover(r,0,0,w,h,paths[i]);
        cold+=now()-start;
        start=now();
        for (int i=0;i<n;++i) canvas.cover(r,0,0,w,h,paths[i]);
        warm+=now()-start;
    }
    printf("%d x %dx%d covers, uncached %.3f ms, cold %.3f ms, warm %.3f ms (%.2fx)\n",
        n,w,h,plain/COUNT,cold/COUNT,warm/COUNT,plain/warm);
}

int main(int argc,char **argv)
{
    assert(argc==14);
    r=raster_create();
    assert(r);
    canvas=raster_canvas(r);
    for (int i=0;i<4;++i) {
        draw(argv[1],144,196,5,i);
        draw(argv[1],179,253,9,i);
        draw(argv[2],144,196,2+i,i);
    }
    struct stat st,next;
    assert(!stat(argv[3],&st) && !stat(argv[4],&next));
    assert(st.st_size==next.st_size);
    struct timespec stamp[2]={{st.st_atime,0},{st.st_mtime,0}};
    assert(!utimensat(AT_FDCWD,argv[3],stamp,0));
    draw(argv[3],144,196,3,0);
    memcpy(old,expected,FRAME_BYTES);
    assert(!rename(argv[4],argv[3]) && !utimensat(AT_FDCWD,argv[3],stamp,0));
    draw(argv[3],144,196,3,0);
    assert(memcmp(old,expected,FRAME_BYTES));
    assert(!remove(argv[3]));
    draw(argv[3],144,196,3,0);
    for (int i=0;i<40;++i) draw(argv[5+i%9],140+i,198,12,i%4);
    raster_reset_fonts(r);
    bench(argv+5,9,144,196);
    bench(argv+5,1,178,254);
    raster_destroy(r);
}
