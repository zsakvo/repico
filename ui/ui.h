#pragma once

#include "shared.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { UI_WIDTH=684, UI_HEIGHT=1216, UI_MAX_BOOKS=1024, UI_DEPTH=12 };
enum {
    UI_CENTER=1, UI_RIGHT=2, UI_BOLD=4, UI_WHITE=8,
    UI_CLOCK=16, UI_JUSTIFY=32, UI_SAMPLE=64, UI_BODY=128, UI_MUTED=256, UI_GRID=512,
    UI_ITALIC=1024, UI_UNDERLINE=2048, UI_INK_CENTER=4096
};

typedef enum { UI_ART_FIT, UI_ART_BACKGROUND, UI_ART_DARK, UI_ART_LIGHT } UiArtMode;

typedef struct {
    void *ctx;
    // Top left, logical portrait pixels. Black=0, white=15.
    void (*fill)(void *ctx, int x, int y, int w, int h, int shade);
    void (*text)(void *ctx, int x, int y, int w, int size, int flags, const char *utf8);
    void (*image)(void *ctx, int x, int y, int w, int h, const char *path);
    int (*icon)(void *ctx, int x, int y, int size, const char *name, int shade);
    int (*measure)(void *ctx, int size, int flags, const char *utf8);
    void (*cover)(void *ctx, int x, int y, int w, int h, const char *path);
    // The reader can suppress a generated placeholder only after decoding succeeds.
    // Crop to fill CSS backgrounds only. Ordinary book art fits without cropping.
    bool (*illustration)(void *ctx, int x, int y, int w, int h, const char *path, UiArtMode mode);
} UiCanvas;

typedef enum {
    UI_HOME, UI_DESK, UI_APPS, UI_SHELF, UI_SEARCH, UI_READER,
    UI_SETTINGS, UI_PROFILE, UI_DISPLAY, UI_LOCK, UI_ABOUT, UI_DATE, UI_EDIT,
    UI_FILES, UI_GALLERY, UI_PHOTO, UI_FONTS, UI_IMPORT, UI_TRANSFER, UI_BACKUP, UI_COVERS,
    UI_WIFI, UI_WIFI_JOIN, UI_WIFI_INFO, UI_BLE, UI_TIME, UI_KEYS, UI_KEYS_TEST, UI_STORAGE,
    UI_WELCOME, UI_GET_FONT,
    UI_ROUTE_COUNT
} UiRoute;
typedef enum {
    UI_CLOSED, UI_MENU, UI_TOC, UI_STYLE, UI_PREFS, UI_INFO, UI_ORDER,
    UI_DETAILS, UI_MANAGE, UI_SLEEP_CHOICE, UI_REFRESH_CHOICE, UI_WALLPAPER,
    UI_UNAVAILABLE, UI_CLEAR, UI_DELETE_MARK, UI_LAYOUT_CHOICE, UI_PIN_READONLY,
    UI_FILE_ACTION, UI_FILE_TOOLS, UI_RESTORE, UI_TRASH, UI_BATCH_CLEAR, UI_BOOK_TRASH,
    UI_NAME_LIMIT, UI_RESTORE_CONFIRM, UI_USB_CONFIRM, UI_APPLY_FONT, UI_IMPORT_TARGET,
    UI_COVER_REPLACE, UI_COVER_RESET, UI_QUICK, UI_KEY_CHOICE, UI_SYNC_OFFLINE,
    UI_NET_OPEN, UI_NET_FORGET, UI_PAIR, UI_UNPAIR, UI_FOLDERS, UI_HIDDEN, UI_HIDE
} UiPanel;
typedef struct { int x, y, w, h; } UiDirty;
typedef struct { UiRoute route; UiPanel panel; int tab, page, subtab, sheet_page, selected; } UiHistory;
typedef struct {
    UiRoute route;
    UiPanel panel;
    int tab, page, subtab, sheet_page, selected, depth;
    UiHistory stack[UI_DEPTH];
    UiDirty dirty;
    bool rows, gallery_rows, by_name, reverse_taps, show_battery;
    int source, arrange, app_order[6];
    unsigned cover_revision;
    int cover_book;
    bool cover_sources;
    char query[65];
    char edit[96];
    bool selecting;
    uint8_t selection[UI_MAX_BOOKS/8];
    // Painted order stays stable while metadata is refreshed in the background.
    int shown_count, shown_total;
    unsigned shown_revision;
    uint16_t order[UI_MAX_BOOKS];
    int folder;
    unsigned folder_revision;
    // Persist the chosen SSID independently of scan order. Never save the input on disk.
    char ssid[33], pass[64], peer[40];
    bool secured, remember, visible, manual, attempted, wifi_return;
    unsigned shown_list;
    bool list_drawn;
} Ui;

bool ui_marked(const Ui *ui, int index);
void ui_clear_selection(Ui *ui);
void ui_init(Ui *ui);
void ui_home(Ui *ui);
int ui_home_book(const SharedModel *model);
bool ui_open_file(Ui *ui, const SharedModel *model, const char *path);
void ui_restore_files(Ui *ui);
bool ui_open_wifi(Ui *ui);
bool ui_wifi_connected(Ui *ui, const SharedModel *model);
void ui_open_reader(Ui *ui, const SharedModel *model);
void ui_usb(const UiCanvas *canvas, const SharedModel *model);
bool ui_usb_confirm(const SharedModel *model, SharedEvent event);
void ui_sleep(Ui *ui, const UiCanvas *canvas, const SharedModel *model);
void ui_reader_slice(Ui *ui,const UiCanvas *canvas,const SharedModel *model,const RdPage *page,
                     int first,int end,bool finish);
void ui_draw(Ui *ui, const UiCanvas *canvas, const SharedModel *model);
SharedAction ui_handle(Ui *ui, const SharedModel *model, SharedEvent event);
// Last input invalidation. External data changes may invalidate additional pixels.
UiDirty ui_dirty(const Ui *ui);

#ifdef __cplusplus
}
#endif
