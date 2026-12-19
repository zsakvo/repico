#pragma once
#include "device.h"
typedef struct {
    char text[384], title[RD_TITLE];
    uint32_t chapter,offset,day;
} Excerpt;
int notebook_append(Device *d,const char *text);
int notebook_read(Device *d,unsigned index,Excerpt *out,unsigned *count);
int dictionary_query(Device *d,const char *word,char *out,size_t size);
bool standby_draw(Device *d,const UiCanvas *canvas);
int standby_set(Device *d,unsigned mode);
