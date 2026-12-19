#pragma once
#include "ui.h"

struct Device;
typedef struct {
    char path[RD_PATH], restore[RD_PATH], resume_dir[RD_PATH], report[96];
    uint64_t size;
    int64_t modified;
    bool moving, refresh;
    struct FileJob *job;
} FileManager;

int manage_action(struct Device *d, SharedAction action);
void manage_step(struct Device *d);
void manage_cancel(struct Device *d, bool removed);
void manage_bind(struct Device *d);
void manage_resume(struct Device *d);
int manage_trash_font(struct Device *d,int index);
