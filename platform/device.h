#pragma once
#include "catalog.h"
#include "study.h"
#include "io.h"
#include "lock.h"
#include "manage.h"
#include "runtime.h"
#include <time.h>

typedef struct {
    int32_t sleep, refresh, order[6], source;
    int32_t week, last, streak, reading[7];
    char font[RD_PATH], image[RD_PATH], username[64], signature[64];
    uint8_t rows, photos, sort, battery, reverse, pure, lock_style, rotation, auto_seconds;
    char system_font[RD_PATH];
    uint8_t keys[3]; // Previously tail padding. Zero keeps the default mapping.
    uint8_t standby;
    struct {int32_t day; uint32_t ms;} history[93];
} Preferences;

// Persist only in the host's private storage. Never trust a grant file from a TF card.
typedef struct { uint8_t digest[32]; uint32_t bits; } AppGrant;
typedef enum { GRANT_READ, GRANT_WRITE, GRANT_DELETE } GrantOp;
typedef struct Device {
    Sources sources;
    Catalog *library;
    rd_book_t *book;
    Ui ui;
    Raster *raster;
    Display *display;
    SharedModel model;
    Preferences prefs;
    uint32_t generation, media_generation;
    int64_t catalog_redraw;
    bool catalog_dirty;
    struct PageWarm *warm;
    bool turned, shown_text, shown_panel;
    int heated_lines;
    int home_shown; // -2 invalidated, -1 no shortcut, otherwise displayed book index
    int failures;
    int64_t retry_after, auto_deadline;
    bool auto_stopped;
    char prefs_path[RD_PATH], lunar[96];
    int64_t now, last_input, last_save, notice_until;
    time_t clock;
    bool dirty, force, sleeping, scan_requested, pending_save, safe_font, allow_body, allow_system;
#ifdef PICO_USB_MSC
    bool usb_requested;
#endif
    Lock lock;
    FileManager files;
    int (*transfer)(struct Device *d, int request);
    int (*network)(struct Device *, const SharedAction *); // NULL action polls
    int (*pager_action)(int command, int value);
    bool (*pager_pause)(bool paused);
    int (*pager_poll)(BleView *, bool reading);
    bool radio_quiet, wifi_started;
    bool (*welcome)(bool complete);
    int (*download)(int command, int *progress);
    bool welcomed, font_job;
    bool (*set_clock)(uint32_t utc);
    bool (*cancel_open)(void *context);
    int64_t open_started, next_open_poll, next_open_yield;
    bool open_overlay, open_cancelled;
    bool (*grant_store)(GrantOp op,const char *key,AppGrant *record);
    struct AppPrompt *prompt;
    Script *script;
    Gesture gesture;
    Study study;
} Device;

Device *device_create(Present present, void *context);
void device_destroy(Device *d);
void device_attach(Device *d, Catalog *c);
void device_detach(Device *d);
void device_removed(Device *d);
void device_notice(Device *d, const char *message);
int device_action(Device *d, SharedAction action);
void device_input(Device *d, Input input);
bool device_turn_hit(Device *d, SharedEvent event);
unsigned device_captured(Device *d, const SharedEvent *events, unsigned count);
int device_event(Device *d, SharedEvent event);
void device_tick(Device *d, int64_t ms, time_t clock);
bool device_prepaint(Device *d);
DisplayResult device_draw(Device *d);
int device_clear_progress(Device *d, int index);
