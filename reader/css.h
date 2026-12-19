#pragma once
#include "internal.h"

// Fixed-point lengths. Em values are hundredths of the user font; percentages
// are per mille of the containing block. Never store pointers in the index.
typedef struct { int16_t em, pc; } CssDim;
enum { CSS_LEFT=1, CSS_CENTER, CSS_RIGHT, CSS_JUSTIFY };
enum { CSS_FLOW=1, CSS_FLOAT=2, CSS_BREAK=4, CSS_AUTO=8, CSS_RULE=16, CSS_END=32 };

typedef struct {
    CssDim left, right, before;
    int16_t indent, width, height, bg_w, bg_h;
    uint16_t scale, leading;
    uint8_t align, flags, mode, reserved;
} CssStyle;

struct RdBlock {
    uint32_t at;
    CssStyle css;
};

typedef struct Css Css;
typedef int (*CssUrl)(void *, int, char *);
Css *css_create(CssUrl url, void *context);
void css_free(Css *css);
void css_begin(Css *css);
bool css_sheet(Css *css, int entry, char *owned, bool local);
void css_link(Css *css, int entry);
bool css_push(Css *css, int entry, const char *tag, const char *classes, const char *id, char *inline_style);
bool css_pop(Css *css, const char *tag);
bool css_hidden(const Css *css);
int css_record(Css *css, rd_book_t *b, uint32_t at, int *back, int *page);
int css_length(int length, int px, int area);
int css_pixels(CssDim dim, int px, int area);
