#pragma once
#include <stdbool.h>
#include "reader.h"

struct Device;
void app_publish_owner(struct Device *d, bool (*present)(void *), void *context);
void app_publish_refresh(void);
void app_publish_changed(void);
struct Device *app_publish_device(void);
// Only the host creates staging keys. They never contain app-supplied path data.
bool app_stage(char path[RD_PATH],const char *key);
int app_publish(const char *key,int book,const char *font);
