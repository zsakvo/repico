#pragma once
#include "ui.h"
#include <stdatomic.h>

enum { FILE_CAP=512, FONT_CAP=96, APP_CAP=96 };
typedef struct {
    char sd[RD_PATH], flash[RD_PATH], cache[RD_PATH];
    atomic_bool cancel;
} Sources;
typedef struct {
    int count, photos, fonts, apps, files;
    SharedBook book[UI_MAX_BOOKS];
    char *extracted[UI_MAX_BOOKS];
    SharedEntry photo[FILE_CAP], font[FONT_CAP], app[APP_CAP], file[FILE_CAP];
    char directory[RD_PATH], app_names[APP_CAP][96];
    SharedAppBadge badges[APP_CAP];
    int skipped_apps;
    bool partial;
    char cache[RD_PATH], volume[2][RD_PATH];
    // Jobs are owned by this catalog only. Never share an open verifier across media.
    RdHistory hint;
    uint16_t history_order[UI_MAX_BOOKS];
    int history_count, history_pos, cover_pos;
    uint8_t cover_checked[UI_MAX_BOOKS/8];
    int next_cover; // one-based, or zero for background order
    uint32_t generation;
    RdVerifier *verifier;
} Catalog;

bool clean_text(const char *text, size_t capacity);
bool path_join(char out[RD_PATH], const char *dir, const char *name);
bool sources_init(Sources *s, const char *sd, const char *flash);
Catalog *catalog_scan(const Sources *s);
void catalog_free(Catalog *c);
bool catalog_app(Catalog *c, const char *manifest, uint64_t size);
int catalog_shelf(Catalog *c, int index, bool hidden);
int catalog_cover(Catalog *c, const Sources *s, int index, int photo);
int catalog_pending(Catalog *c, const Sources *s);
void catalog_pause(Catalog *c);
void catalog_forget(Catalog *c, const char *path);
bool catalog_focus(Catalog *c,int index);
bool catalog_step(Catalog *c, const Sources *s, uint32_t generation);
void catalog_bind(const Catalog *c, SharedModel *m);
bool catalog_enter(Catalog *c, const Sources *s, int index);
int catalog_find(const Catalog *c, const char *path);
bool catalog_list(Catalog *c, const Sources *s, const char *dir);
void catalog_update(SharedBook *b, const RdPage *p);
