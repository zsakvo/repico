#pragma once
#include "ui.h"
#include <stdio.h>
#include <string.h>

// One pass paints, a separate pass resolves an event against identical geometry.
typedef struct {
    Ui *u;
    const SharedModel *m;
    const UiCanvas *c;
    SharedEvent e;
    SharedAction action;
    bool landscape;
} View;

enum { W=UI_WIDTH, H=UI_HEIGHT, C=UI_CENTER, R=UI_RIGHT, M=UI_MUTED };
static inline bool wide_body(const Ui *u, const SharedModel *m) {
    return !m->opening && u->route==UI_READER && !u->panel && (m->reader_rotation&1);
}
static inline int min_i(int a, int b) { return a < b ? a : b; }
static inline int max_i(int a, int b) { return a > b ? a : b; }
static inline int bound(int n, int lo, int hi) { return max_i(lo, min_i(n, hi)); }
static inline int reading_seconds(const SharedModel *m, int i) {
    return max_i(bound(m->daily_seconds[i],0,86400),60*bound(m->week_mins[i],0,1440));
}
static inline int pages(int n, int per) { return n <= 0 ? 1 : 1 + (n-1)/per; }
static inline const char *str(const char *s) { return s ? s : ""; }
static inline bool inside(View *v, int x, int y, int w, int h) {
    return !v->c && v->e.x>=x && v->e.y>=y && v->e.x<x+w && v->e.y<y+h;
}
static inline bool tap(View *v, int x, int y, int w, int h) {
    return v->e.type==EV_TAP && inside(v,x,y,w,h);
}
static inline bool hold(View *v, int x, int y, int w, int h) {
    return v->e.type==EV_LONG_PRESS && inside(v,x,y,w,h);
}

void damage(View *v, int y);
void emit(View *v, SharedActionType kind, int index, int value);
void push(View *v, UiRoute route);
void back(View *v);
void panel(View *v, UiPanel kind);
int panel_top(UiPanel panel);
int direction(View *v);
bool stable_list(View *v, unsigned hash);
void flip(View *v, int *page, int step, int count, int y);
int tabs(View *v, int x, int y, int w, int n, const char *const *labels, int selected);
void layout_switch(View *v, int y, bool rows);
void pager(View *v, int x, int *page, int count);
void status(View *v, bool home);
void battery(View *v, int y);
void heading(View *v, const char *title, int count);
void sheet(View *v, const char *title);
bool button(View *v, int x, int y, int w, const char *label, bool active);
bool confirm_buttons(View *v, int y, const char *action);
void item(View *v, int y, const char *icon, const char *label, const char *value);
void toggle(View *v, int y, bool on);
void progress(View *v, int x, int y, int width, int percent);
void cover(View *v, int x, int y, int w, int h, const SharedBook *b);
void fill(View *v, int x, int y, int w, int h, int shade);
void round_box(View *v, int x, int y, int w, int h, int radius, int shade);
void outline(View *v, int x, int y, int w, int h, int radius, int shade);
void label(View *v, int x, int y, int w, int size, int flags, const char *s);
int measure(View *v, int size, int flags, const char *s);
void lines(View *v, int x, int y, int w, int size, int flags, const char *s);
void icon_ink(View *v,int cx,int cy,int size,const char *name,int shade);
void icon(View *v, int cx, int cy, int size, const char *name);
void avatar(View *v, int x, int y, int size);
void coastline(View *v);
void coast_print(View *v, int top);
void clock_text(const SharedModel *m, char *dst);
const char *book_type(const char *path);
void shell(View *v);
void shelf(View *v);
void cover_picker(View *v);
void cover_panel(View *v);
void restore_shelf_page(View *v);
void shelf_panel(View *v);
void reading(View *v);
void reading_panel(View *v);
void apps(View *v);
void settings_panel(View *v);
void settings(View *v);
void begin_date(View *v);
void controls(View *v);
void onboarding(View *v);
void control_panel(View *v);
void wireless(View *v);
void wireless_panel(View *v);
void network_clear(Ui *u);
bool wireless_back(View *v);
void file_panel(View *v);
enum { EDIT_NAME, EDIT_SIGNATURE, EDIT_FOLDER, EDIT_FILE, EDIT_BOOK };
void toggle_selection(Ui *u, int index);
int selected_count(const Ui *u, int total, int *single);
void checkbox(View *v, int x, int y, bool checked);
