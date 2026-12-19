#pragma once
#include "ui.h"

typedef struct {
    uint8_t *pixels;
    int w,h;
} Preview;

const char *preview_load(Preview *preview,const char *path,int w,int h);
bool preview_draw(const Preview *preview,const UiCanvas *canvas,int x,int y,int w,int h);
