#pragma once
#include "ui.h"
typedef struct Device Device;
typedef struct Study {
    enum {NORMAL,SELECT_TEXT,IMAGE,LOOKUP,SEARCH,INPUT_TEXT} mode;
    char source[384],clip[384],query[384],definition[1024];
    int from,to,line,zoom,pan_x,pan_y,picture,shift;
    bool scanning,finished,returnable,shown,saved;
    const char *message;
    uint32_t previous_chapter,previous_offset;
    RdSearch cursor;
    struct {uint32_t chapter,offset; char preview[100];} results[7];
    int count;
} Study;
bool study_event(Device *d,SharedEvent e);
bool study_active(const Device *d);
void study_draw(Device *d,const UiCanvas *canvas);
void study_tick(Device *d);
void study_close(Device *d);
