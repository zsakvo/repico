#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "reader.h"
#include "../platform/ble.h"
#include "network.h"

typedef struct {
    const char *title, *author, *cover, *path;
    int permille;
    int64_t timestamp; // Recency rank, 0 = unread
    uint64_t size;
    bool favorite, finished, internal;
    const char *initials, *last_chapter;
    bool custom_cover, hidden;
} SharedBook;

typedef struct {
    const char *name, *path;
    bool directory, internal;
    uint64_t size;
} SharedEntry;

typedef struct { char icon[32], detail[64]; } SharedAppBadge;

typedef struct {
    const SharedBook *books;
    int book_count, current_book; // -1 if closed
    const RdPage *page;
    RdStyle style;
    const RdChapter *chapters;
    int chapter_count;
    const RdMark *marks;
    int mark_count;
    int weekday, year, month, day, hour, minute, battery; // Monday=0, battery=-1 unknown, year=0 invalid
    const char *lunar, *username, *signature, *active_font, *system_font;
    int active_font_index, preview_font_index, system_font_index;
    bool pure, pin_set, pin_readonly, history_pending, opening, epub, embedded_font;
    int week_mins[7], daily_seconds[7], streak_days;
    bool wifi, bluetooth, charging, sd_ready, internal_ready;
    int import_target; // 0 unavailable, 1 SD, 2 internal
    int sleep_minutes, refresh_pages, lock_style;
    int reader_rotation, auto_seconds; // clockwise quarter turns, auto page interval (zero disables)
    bool moving, can_restore, file_busy;
    const char *clipboard, *trash_name;
    bool transfer_available, transferring, transfer_ready, usb_available, usb_active, usb_fault;
    int received_count, transfer_mode;
    const char *transfer_ssid, *transfer_password;
    const char *transfer_url, *directory, *image, *notice;
    const SharedEntry *files, *gallery, *fonts, *apps;
    const SharedAppBadge *badges;
    int file_count, gallery_count, font_count, app_count;
    unsigned catalog_revision; // changes when book or gallery indices are reassigned
    int pending_book_plus_one; // Unverified recent file, zero when absent.
    bool onboarding, font_present;
    int font_state, font_progress;
    const char *font_error;
    BleView ble;
    NetView net;
    int keys[3];
    uint64_t sd_total, sd_free, flash_total, flash_free;
} SharedModel;

typedef enum {
    EV_TAP, EV_LONG_PRESS, EV_SWIPE_LEFT, EV_SWIPE_RIGHT, EV_SWIPE_UP,
    EV_SWIPE_DOWN, EV_BACK, EV_HOME, EV_RECENT, EV_PREV, EV_NEXT,
    EV_MENU, EV_TOC, EV_BOOKMARK, EV_QUICK
} SharedEventType;
typedef struct { SharedEventType type; int x, y; } SharedEvent;

typedef enum {
    ACT_NONE, ACT_OPEN_BOOK, ACT_CLOSE_BOOK, ACT_TURN, ACT_CHAPTER, ACT_MARK,
    ACT_TOGGLE_MARK, ACT_DELETE_MARK, ACT_STYLE, ACT_SETTING, ACT_FILE,
    ACT_IMPORT, ACT_TRANSFER, ACT_APP, ACT_FONT, ACT_WALLPAPER, ACT_RESCAN,
    ACT_FAVORITE, ACT_FINISHED, ACT_REFRESH, ACT_SLEEP, ACT_PREVIEW_FONT, ACT_SEEK, ACT_CLEAR_PROGRESS, ACT_PIN,
    ACT_COPY, ACT_MOVE, ACT_PASTE, ACT_RENAME, ACT_MKDIR, ACT_TRASH, ACT_RESTORE,
    ACT_BATCH_IMPORT, ACT_BATCH_CLEAR, ACT_TRASH_BOOK, ACT_BACKUP, ACT_RESTORE_PREFS,
    ACT_COVER, // index=book, value=gallery entry or -1 to restore automatic artwork
    ACT_NET, ACT_BLE, ACT_KEY, ACT_STORAGE, ACT_SHELF, ACT_WELCOME, ACT_DOWNLOAD
} SharedActionType;
enum {
    FONT_IDLE, FONT_WIFI, FONT_SYNC, FONT_DOWNLOADING, FONT_CANCEL,
    FONT_INSTALLED, FONT_FAILED, FONT_VERIFY
};
enum { FONT_READING, FONT_SYSTEM, FONT_BOTH };
enum { IMPORT_NONE, IMPORT_SD, IMPORT_INTERNAL };
enum { STYLE_FONT, STYLE_LINE, STYLE_PARAGRAPH, STYLE_MARGIN, STYLE_PURE, STYLE_INDENT, STYLE_BOLD, STYLE_JUSTIFY, STYLE_TITLE,
       STYLE_HEADER, STYLE_FOOTER };
enum { SET_SLEEP, SET_REFRESH, SET_WIFI, SET_BLUETOOTH, SET_PROFILE, SET_DATE, SET_SIGNATURE, SET_LOCK_STYLE,
       SET_READER_ROTATION, SET_AUTO_SECONDS, SET_EMBEDDED_FONT };
typedef struct {
    SharedActionType type;
    int index, value; // zero-based index (ACT_FILE -1 parent), absolute value except ACT_TURN signed delta in value
    char text[96];
    char ssid[33];
} SharedAction;
