#pragma once
#include "runtime.h"

enum { MAX_NODES=161, VIEW_BYTES=32*1024 };
typedef enum {
    TITLE, TEXT, BUTTON, CELL, IMAGE, QR_CODE, PRIMARY, ROW_LINK, INTRO, HINT,
    ART_CELL, TILE, BOARD, SUBTITLE, METRIC, LINE_ITEM, DIRECTION, BOARD_TOP,
    BOARD_BOTTOM, BOARD_STAR, TAB, PROGRESS, SWITCH_ROW, EMPTY_STATE,
    RESERVED, PALETTE, SHADE, DIALOG, SHEET, TOUCH_CELL, SECTION_TITLE,
    BOOK_ROW, BOOK_TILE, CHAPTER_ROW, BOOK_HEAD, SEGMENT, FRONTISPIECE
} NodeKind;

enum { SELECTED=1, MARKED=2, WINNING=4, DISABLED=8 };
typedef struct {
    UiDirty box;
    NodeKind kind;
    const char *label, *id, *image, *detail;
    int flags, value;
} Node;

typedef struct {
    Node nodes[MAX_NODES];
    unsigned count, used, overlay;
    char strings[VIEW_BYTES];
} View;

struct Service;
void draw_node(const Node *node, const UiCanvas *canvas, struct Service *service, const char *icon);
