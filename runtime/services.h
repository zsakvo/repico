#pragma once
#include "manifest.h"
#include "ui.h"

typedef struct Service Service;

Service *service_open(const Manifest *manifest);
void service_close(Service *service, bool abandon);
const char *service_submit(Service *service, const char *method, const char *args_json,
                           int task_id, bool user_action);
// A result is consumed exactly once. The caller owns the returned JSON string.
char *service_poll(Service *service);
bool service_cancel(Service *service, int task_id);
bool service_image(Service *service, const char *handle, const UiCanvas *canvas,
                   int x, int y, int w, int h);
bool service_take_wifi(Service *service);
bool service_networked(const Service *service);
bool service_downloading_book(const Service *service);
bool service_modal(const Service *service);
void service_shown(Service *service);
bool service_draw(Service *service, const UiCanvas *canvas);
bool service_event(Service *service, SharedEvent event);

void service_heading(Service *service,const UiCanvas *canvas,const char *title);
