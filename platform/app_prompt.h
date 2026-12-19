#pragma once
#include "device.h"

int app_launch(Device *d,const char *path,bool review);
void app_prompt_close(Device *d);
int app_prompt_event(Device *d,SharedEvent event);
void app_prompt_draw(Device *d,const UiCanvas *canvas);
void app_prompt_shown(Device *d);
