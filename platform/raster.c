#include "raster.h"
#include "../reader/internal.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include FT_ADVANCES_H
#include <stdio.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
extern const uint8_t _binary_pico_core_ttf_start[], _binary_pico_core_ttf_end[];
extern const uint8_t _binary_google_sans_flex_clock_ttf_start[], _binary_google_sans_flex_clock_ttf_end[];
extern const uint8_t _binary_icons_bin_start[], _binary_icons_bin_end[];
extern const char _binary_icon_names_txt_start[];
#endif

// Cache coverage, not final pixels. A different text color reuses the same glyph.
enum { BITMAP_BYTES=256*1024, GLYPH_SLOTS=1024 };
typedef struct {
    FT_Face face;
    uint32_t cp, offset;
    int size, weight, width, height, advance, left, base;
} Glyph;
typedef struct {
    FT_Face face;
    FT_Fixed units;
} Advance;
typedef struct {
    uint32_t cursor;
    Advance ascii[128];
    Glyph glyph[GLYPH_SLOTS];
    uint8_t pixels[BITMAP_BYTES];
} GlyphCache;

// Cache only finished, opaque 4-bit center crops. The ring and all metadata
// together fit in 256 KiB, and are released on unmount, transfer or rescan.
enum { THUMB_BYTES=240*1024, THUMB_SLOTS=24 };
typedef struct {
    char path[RD_PATH];
    uint64_t digest;
    uint32_t crc, offset;
    int w,h;
} Thumb;
typedef struct {
    Thumb entries[THUMB_SLOTS];
    uint32_t next,cursor;
    uint8_t data[THUMB_BYTES];
} Covers;
_Static_assert(sizeof(Covers)<=256*1024,"cover cache limit");

enum { ICON_SLOTS=128 };
typedef struct { uint16_t off; uint8_t len, idx; } IconSlot;

struct Raster {
    Covers *covers;
    GlyphCache *cache;
    int rotation;
    FT_Library library;
    FT_Face base, digits, body, preview, embedded, system;
    UiDirty clip;
    bool builtin_ui;
    bool use_embedded;
    const uint8_t *icons;
    const char *names;
    size_t icon_bytes;
    IconSlot icon_map[ICON_SLOTS];
    uint8_t *pixels, frame[FRAME_BYTES];
};

static uint32_t icon_hash(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

static void index_icons(Raster *r)
{
    if (!r->names || !r->icons) return;
    const char *p = r->names;
    size_t idx = 0;
    for (size_t i = 0; *p && i + 1152 <= r->icon_bytes && idx < 255; i += 1152, ++idx) {
        size_t len = strcspn(p, "\n");
        size_t off = (size_t)(p - r->names);
        if (len && len <= 255 && off <= UINT16_MAX) {
            uint32_t slot = icon_hash(p, len) & (ICON_SLOTS - 1);
            for (unsigned step = 0; step < ICON_SLOTS; ++step) {
                IconSlot *e = &r->icon_map[(slot + step) & (ICON_SLOTS - 1)];
                if (!e->len) {
                    *e = (IconSlot){(uint16_t)off, (uint8_t)len, (uint8_t)idx};
                    break;
                }
                if (e->len == len && !memcmp(r->names + e->off, p, len)) break;
            }
        }
        p += len;
        if (*p) ++p;
    }
}

#ifndef ESP_PLATFORM
static void *read_asset(const char *path, size_t *length)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    void *p = size > 0 ? calloc(1, size + 1) : NULL;
    if (p && fread(p, 1, size, f) != (size_t)size) {
        free(p);
        p = NULL;
    }
    if (length && p) *length = size;
    fclose(f);
    return p;
}
#endif

Raster *raster_create(void)
{
    Raster *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    if (FT_Init_FreeType(&r->library)) goto fail;
#ifdef ESP_PLATFORM
    if (FT_New_Memory_Face(r->library, _binary_pico_core_ttf_start,
            _binary_pico_core_ttf_end - _binary_pico_core_ttf_start, 0, &r->base)) goto fail;
    if (FT_New_Memory_Face(r->library, _binary_google_sans_flex_clock_ttf_start,
            _binary_google_sans_flex_clock_ttf_end - _binary_google_sans_flex_clock_ttf_start,
            0, &r->digits)) goto fail;
    r->icons = _binary_icons_bin_start;
    r->icon_bytes = _binary_icons_bin_end - _binary_icons_bin_start;
    r->names = _binary_icon_names_txt_start;
#else
    if (FT_New_Face(r->library, "main/pico_core.ttf", 0, &r->base)) goto fail;
    if (FT_New_Face(r->library, "spec/assets/google-sans-flex-clock.ttf", 0, &r->digits)) goto fail;
#ifdef PICO_LOCAL_ICONS
    r->icons = read_asset("spec/assets/icons.bin", &r->icon_bytes);
#else
    r->icons = read_asset("spec/assets/public/icons.bin", &r->icon_bytes);
#endif
    r->names = read_asset("spec/assets/icon-names.txt", NULL);
#endif
#ifndef DISABLE_GLYPH_CACHE
    r->cache = calloc(1,sizeof(GlyphCache)); // Optional on memory-constrained systems.
#endif
    index_icons(r);
    r->pixels = r->frame;
    memset(r->pixels, 255, FRAME_BYTES);
    return r;
fail:
    raster_destroy(r);
    return NULL;
}

void raster_destroy(Raster *r)
{
    if (!r) return;
    if (r->library) FT_Done_FreeType(r->library);
#ifndef ESP_PLATFORM
    free((void *)r->icons);
    free((void *)r->names);
#endif
    raster_drop_covers(r);
    free(r->cache);
    free(r);
}

static bool load_font(Raster *r, const char *path, FT_Face *slot)
{
    FT_Face face = NULL;
    if (path && *path) {
        struct stat st;
#ifdef ESP_PLATFORM
        if (stat(path,&st)) return false;
#else
        if (lstat(path,&st)) return false;
#endif
        if (!S_ISREG(st.st_mode) || st.st_size < 128 || st.st_size > 32 * 1024 * 1024)
            return false;
        if (FT_New_Face(r->library, path, 0, &face)) return false;
        if (!FT_IS_SCALABLE(face) || FT_Select_Charmap(face, FT_ENCODING_UNICODE)
            || FT_Set_Pixel_Sizes(face, 0, 32) || FT_Load_Char(face, 'A', FT_LOAD_RENDER)) {
            FT_Done_Face(face);
            return false;
        }
    }
    if (*slot) {
        if (r->cache) {
            memset(r->cache->glyph,0,sizeof(r->cache->glyph));
            memset(r->cache->ascii,0,sizeof(r->cache->ascii));
            r->cache->cursor = 0;
        }
        FT_Done_Face(*slot);
    }
    *slot = face;
    return true;
}

bool raster_book_font(Raster *r, const char *path)
{
    return load_font(r,path,&r->embedded);
}

void raster_use_book_font(Raster *r, bool enabled)
{
    r->use_embedded = enabled;
}

bool raster_valid_font(Raster *r, const char *path)
{
    FT_Face face=NULL;
    if (!path || !*path || !load_font(r,path,&face)) return false;
    FT_Done_Face(face);
    return true;
}

bool raster_font(Raster *r, const char *path, bool preview)
{
    return load_font(r,path,preview ? &r->preview : &r->body);
}

void raster_set_clip(Raster *r, UiDirty region)
{
    r->clip = region;
}

void raster_system_ui(Raster *r, bool enabled)
{
    r->builtin_ui = !enabled;
}

// Reuse the validated face. Each owner holds its own FreeType reference.
static void assign_preview(Raster *r, FT_Face *slot)
{
    if (r->preview) FT_Reference_Face(r->preview);
    load_font(r,NULL,slot);
    *slot = r->preview;
}

void raster_apply_preview(Raster *r, int target)
{
    if (target==FONT_READING || target==FONT_BOTH) assign_preview(r,&r->body);
    if (target==FONT_SYSTEM || target==FONT_BOTH) assign_preview(r,&r->system);
}

void raster_drop_covers(Raster *r)
{
    free(r->covers);
    r->covers=NULL;
}

void raster_reset_fonts(Raster *r)
{
    raster_drop_covers(r);
    load_font(r,NULL,&r->preview);
    raster_apply_preview(r,FONT_BOTH);
}

uint8_t *raster_swap(Raster *r, uint8_t *target)
{
    uint8_t *old = r->pixels;
    r->pixels = target ? target : r->frame;
    return old;
}

const uint8_t *raster_pixels(Raster *r)
{
    return r->pixels;
}

static inline int nibble(const uint8_t *src, int i)
{
    return (src[i >> 1] >> ((i & 1) ? 0 : 4)) & 15;
}

static inline int blend4(int bg, int fg, int opacity)
{
    int s = bg * (255 - opacity) + fg * opacity + 127;
    return (s + 1 + (s >> 8)) >> 8;
}

static inline void put_nibble(uint8_t *p, bool odd, int shade, int opacity)
{
    if (odd) {
        if (opacity < 255) shade = blend4(*p & 15, shade, opacity);
        *p = (uint8_t)((*p & 240) | shade);
    } else {
        if (opacity < 255) shade = blend4(*p >> 4, shade, opacity);
        *p = (uint8_t)((*p & 15) | (shade << 4));
    }
}

static inline void put_pixel(Raster *r, int x, int y, int shade, int opacity)
{
    if ((unsigned)x >= UI_WIDTH || (unsigned)y >= UI_HEIGHT || !opacity) return;
    put_nibble(r->pixels + ((y * UI_WIDTH + x) >> 1), (x & 1) != 0, shade, opacity);
}

static inline void clip_portrait(const Raster *r, int *x0, int *y0, int *x1, int *y1)
{
    int cx0 = 0, cy0 = 0, cx1 = UI_WIDTH, cy1 = UI_HEIGHT;
    if (r->clip.w > 0) {
        if (r->clip.x > cx0) cx0 = r->clip.x;
        if (r->clip.y > cy0) cy0 = r->clip.y;
        if (r->clip.x + r->clip.w < cx1) cx1 = r->clip.x + r->clip.w;
        if (r->clip.y + r->clip.h < cy1) cy1 = r->clip.y + r->clip.h;
    }
    if (*x0 < cx0) *x0 = cx0;
    if (*y0 < cy0) *y0 = cy0;
    if (*x1 > cx1) *x1 = cx1;
    if (*y1 > cy1) *y1 = cy1;
}

static inline void blend_row_portrait(uint8_t *dst_row, int px, const uint8_t *src, int n, int shade)
{
    uint8_t *p = dst_row + (px >> 1);
    int i = 0;
    if (px & 1) {
        int a = src[0];
        if (a) *p = (uint8_t)((*p & 240) | (a == 255 ? shade : blend4(*p & 15, shade, a)));
        ++p;
        i = 1;
    }
    for (; i + 1 < n; i += 2, ++p) {
        int a0 = src[i], a1 = src[i + 1];
        if (!(a0 | a1)) continue;
        uint8_t cur = *p;
        int hi = a0 ? (a0 == 255 ? shade : blend4(cur >> 4, shade, a0)) : (cur >> 4);
        int lo = a1 ? (a1 == 255 ? shade : blend4(cur & 15, shade, a1)) : (cur & 15);
        *p = (uint8_t)((hi << 4) | lo);
    }
    if (i < n) {
        int a = src[i];
        if (a) *p = (uint8_t)((*p & 15) | ((a == 255 ? shade : blend4(*p >> 4, shade, a)) << 4));
    }
}

void raster_set_rotation(Raster *r, int quarter_turns)
{
    r->rotation = quarter_turns & 3;
}

// Reader-only logical view. Rotate logical coordinates before clipping them
// against the portrait shadow frame. The physical driver always sees portrait.
void raster_pixel(Raster *r, int x, int y, int shade, int opacity)
{
    UiDirty b = r->clip;
    if (b.w>0 && (x<b.x || y<b.y || x>=b.x+b.w || y>=b.y+b.h)) return;
    switch (r->rotation) {
    case 1: put_pixel(r,UI_WIDTH-1-y,x,shade,opacity); break;
    case 2: put_pixel(r,UI_WIDTH-1-x,UI_HEIGHT-1-y,shade,opacity); break;
    case 3: put_pixel(r,y,UI_HEIGHT-1-x,shade,opacity); break;
    default: put_pixel(r,x,y,shade,opacity); break;
    }
}

static void fill_frame(Raster *r, int x, int y, int w, int h, int shade)
{
    int end = x + w > UI_WIDTH ? UI_WIDTH : x + w;
    int stop = y + h > UI_HEIGHT ? UI_HEIGHT : y + h;
    if (x < 0) x = 0;
    if (x >= end) return;
    for (int j = y < 0 ? 0 : y; j < stop; ++j) {
        int start = (x + 1) & ~1;
        if (x & 1) put_pixel(r, x, j, shade, 255);
        memset(r->pixels + (j * UI_WIDTH + start) / 2, shade * 17, (end - start) / 2);
        if (end & 1) put_pixel(r, end - 1, j, shade, 255);
    }
}

static void fill_box(void *ctx, int x, int y, int w, int h, int shade)
{
    Raster *r = ctx;
    switch (r->rotation) {
    case 1: fill_frame(r,UI_WIDTH-y-h,x,h,w,shade); break;
    case 2: fill_frame(r,UI_WIDTH-x-w,UI_HEIGHT-y-h,w,h,shade); break;
    case 3: fill_frame(r,y,UI_HEIGHT-x-w,h,w,shade); break;
    default: fill_frame(r,x,y,w,h,shade); break;
    }
}

static const uint8_t *find_icon(const Raster *r, const char *name)
{
    size_t len = strlen(name);
    if (!len || len > 255) return NULL;
    uint32_t slot = icon_hash(name, len) & (ICON_SLOTS - 1);
    for (unsigned step = 0; step < ICON_SLOTS; ++step) {
        const IconSlot *e = &r->icon_map[(slot + step) & (ICON_SLOTS - 1)];
        if (!e->len) return NULL;
        if (e->len == len && !memcmp(r->names + e->off, name, len))
            return r->icons + (size_t)e->idx * 1152;
    }
    return NULL;
}

static int draw_icon(void *ctx, int x, int y, int size, const char *name, int shade)
{
    Raster *r = ctx;
    if (!r->names || !r->icons || !name || size <= 0) return 0;
    const uint8_t *src = find_icon(r, name);
    if (!src) return 0;
    if (r->rotation == 0 && size <= 256) {
        int x0 = x, y0 = y, x1 = x + size, y1 = y + size;
        clip_portrait(r, &x0, &y0, &x1, &y1);
        if (x0 >= x1 || y0 >= y1) return 1;
        uint8_t cols[256];
        for (int k = x0 - x; k < x1 - x; ++k) cols[k] = (uint8_t)(k * 48 / size);
        for (int ry = y0; ry < y1; ++ry) {
            const uint8_t *srow = src + ((ry - y) * 48 / size) * 24;
            uint8_t *drow = r->pixels + (ry * UI_WIDTH >> 1);
            for (int px = x0, k = x0 - x; px < x1; ++px, ++k) {
                int n = nibble(srow, cols[k]);
                if (n) put_nibble(drow + (px >> 1), (px & 1) != 0, shade, n * 17);
            }
        }
        return 1;
    }
    for (int j = 0; j < size; ++j) {
        const uint8_t *srow = src + (j * 48 / size) * 24;
        for (int k = 0; k < size; ++k) {
            int n = nibble(srow, k * 48 / size);
            if (n) raster_pixel(r, x + k, y + j, shade, n * 17);
        }
    }
    return 1;
}

static uint32_t next_cp(const char **s)
{
    uint8_t b = *(*s)++;
    if (b < 128) return b;
    if (b < 0xc2 || b > 0xf4) return 0xfffd;
    int tail = b < 0xe0 ? 1 : b < 0xf0 ? 2 : 3;
    uint32_t cp = b & (63 >> tail);
    while (tail--) {
        b = (uint8_t)**s;
        if ((b & 192) != 128) return 0xfffd;
        cp = (cp << 6) | (b & 63);
        ++*s;
    }
    return cp;
}

// Ring positions are absolute. An older glyph expires when its first byte
// would have been overwritten, including unused tail bytes at wraparound.
static const uint8_t *lookup(Raster *r, Glyph *g, int *pitch)
{
    GlyphCache *cache = r->cache;
    uint32_t hash = (g->cp*31337u) ^ (g->size*59u) ^ (g->weight*17u) ^
                    (uint32_t)((uintptr_t)g->face >> 4);
    unsigned slot = ((hash * 2654435761u) >> 23) * 2;
    if (cache) {
        if (cache->cursor > UINT32_MAX - 2*BITMAP_BYTES) {
            memset(cache->glyph,0,sizeof(cache->glyph));
            cache->cursor = 0;
        }
        for (unsigned i=slot; i<slot+2; ++i) {
            Glyph *old = &cache->glyph[i];
            if (old->face == g->face && old->cp == g->cp && old->size == g->size &&
                old->weight == g->weight && (!old->width || cache->cursor-old->offset <= BITMAP_BYTES)) {
                if (!old->width) return NULL;
                *g = *old;
                *pitch = old->width;
                return cache->pixels + old->offset%BITMAP_BYTES;
            }
        }
        if (cache->glyph[slot].face && (!cache->glyph[slot+1].face ||
            cache->glyph[slot+1].offset < cache->glyph[slot].offset)) ++slot;
    }
    FT_Face face = g->face;
    if (!FT_Get_Char_Index(face,g->cp)) {
        face = face==r->embedded && r->body && FT_Get_Char_Index(r->body,g->cp)
               ? r->body : r->base;
    }
    if (face->size->metrics.y_ppem != g->size && FT_Set_Pixel_Sizes(face,0,g->size)) return NULL;
    if (FT_Load_Char(face,g->cp,FT_LOAD_NO_HINTING|FT_LOAD_NO_BITMAP)) return NULL;
    FT_GlyphSlot ft = face->glyph;
    if (g->weight) FT_GlyphSlot_Embolden(ft);
    if (FT_Render_Glyph(ft,FT_RENDER_MODE_NORMAL)) return NULL;
    FT_Bitmap *bm = &ft->bitmap;
    if (bm->pixel_mode != FT_PIXEL_MODE_GRAY) return NULL;
    if (!bm->width || !bm->rows) {
        if (cache) {
            g->width = g->height = 0;
            g->offset = cache->cursor;
            cache->glyph[slot] = *g;
        }
        return NULL;
    }
    g->left = ft->bitmap_left;
    g->base = (face->size->metrics.ascender + face->size->metrics.descender)/128 - ft->bitmap_top;
    g->advance = ft->advance.x/64;
    g->width = bm->width;
    g->height = bm->rows;
    *pitch = bm->pitch;
    if (!cache || bm->width > 128 || bm->rows > 128 || bm->pitch != g->width)
        return bm->buffer;
    unsigned bytes = bm->rows * bm->width;
    unsigned remaining = BITMAP_BYTES - cache->cursor%BITMAP_BYTES;
    if (bytes > remaining) cache->cursor += remaining;
    g->offset = cache->cursor;
    cache->cursor += bytes;
    cache->glyph[slot] = *g;
    uint8_t *p = cache->pixels + g->offset%BITMAP_BYTES;
    memcpy(p,bm->buffer,bytes);
    return p;
}

static void glyph(Raster *r, FT_Face face, uint32_t cp, int x, int y, int cell, int size,
                  int flags, int left, int right)
{
    Glyph g = {.face=face,.cp=cp,.size=size,.weight=(flags & UI_BOLD) && !(flags & UI_CLOCK)};
    int pitch;
    const uint8_t *data = lookup(r,&g,&pitch);
    if (!data) return;
    int top = y + size/2 + g.base;
    int width = g.width;
    int dx = x + (cell-g.advance)/2 + g.left;
    if ((flags & UI_CLOCK) || (cp < 128 && width > cell)) {
        if (width > cell - 1) width = cell - 1;
        dx = x + (cell - width) / 2;
        if (flags & UI_CLOCK) top = y + size/2 - g.height/2;
    }
    if ((flags & UI_GRID) && width<=cell) {
        if (dx<x) dx=x;
        if (dx>x+cell-width) dx=x+cell-width;
    }
    int shade = flags & UI_WHITE ? 15 : flags & UI_MUTED ? 5 : 0;
    bool scaled = g.width != width;
    if (r->rotation == 0 && (!scaled || (width <= 256 && g.width <= 256))) {
        int x0 = left, y0 = top, x1 = right, y1 = top + g.height;
        clip_portrait(r, &x0, &y0, &x1, &y1);
        if (x0 >= x1 || y0 >= y1) return;
        uint8_t map[256], tmp[256];
        if (scaled) for (int i = 0; i < width; ++i) map[i] = (uint8_t)(i * g.width / width);
        for (int ry = y0; ry < y1; ++ry) {
            int j = ry - top;
            int origin = dx + ((flags & UI_ITALIC) ? (g.height/2 - j)/5 : 0);
            int first = origin < x0 ? x0 - origin : 0;
            int end = origin + width > x1 ? x1 - origin : width;
            if (first >= end) continue;
            const uint8_t *src = data + j * pitch;
            int n = end - first;
            if (scaled) {
                for (int i = 0; i < n; ++i) tmp[i] = src[map[first + i]];
                src = tmp;
            } else src += first;
            blend_row_portrait(r->pixels + (ry * UI_WIDTH >> 1), origin + first, src, n, shade);
        }
        return;
    }
    if ((r->rotation == 1 || r->rotation == 3) && (!scaled || (width <= 256 && g.width <= 256))) {
        int cx0 = left, cx1 = right, cy0 = top, cy1 = top + g.height;
        if (r->clip.w > 0) {
            if (r->clip.x > cx0) cx0 = r->clip.x;
            if (r->clip.x + r->clip.w < cx1) cx1 = r->clip.x + r->clip.w;
            if (r->clip.y > cy0) cy0 = r->clip.y;
            if (r->clip.y + r->clip.h < cy1) cy1 = r->clip.y + r->clip.h;
        }
        if (cx0 < 0) cx0 = 0;
        if (cx1 > UI_HEIGHT) cx1 = UI_HEIGHT;
        uint8_t map[256];
        if (scaled) for (int i = 0; i < width; ++i) map[i] = (uint8_t)(i * g.width / width);
        int stride = r->rotation == 1 ? UI_WIDTH / 2 : -UI_WIDTH / 2;
        for (int ry = cy0; ry < cy1; ++ry) {
            int px = r->rotation == 1 ? UI_WIDTH - 1 - ry : ry;
            if ((unsigned)px >= UI_WIDTH) continue;
            int j = ry - top;
            int origin = dx + ((flags & UI_ITALIC) ? (g.height/2 - j)/5 : 0);
            int first = origin < cx0 ? cx0 - origin : 0;
            int end = origin + width > cx1 ? cx1 - origin : width;
            if (first >= end) continue;
            const uint8_t *row = data + j * pitch;
            int py0 = r->rotation == 1 ? origin + first : UI_HEIGHT - 1 - (origin + first);
            uint8_t *p = r->pixels + ((py0 * UI_WIDTH + px) >> 1);
            bool odd = (px & 1) != 0;
            for (int i = first; i < end; ++i, p += stride) {
                int a = row[scaled ? map[i] : i];
                if (a) put_nibble(p, odd, shade, a);
            }
        }
        return;
    }
    for (int j=0; j<g.height; ++j) {
        int origin = dx + ((flags & UI_ITALIC) ? (g.height/2-j)/5 : 0);
        int first = origin < left ? left-origin : 0;
        int end = origin+width > right ? right-origin : width;
        const uint8_t *row = data + j*pitch;
        for (int i=first; i<end; ++i) {
            int alpha = row[g.width == width ? i : i*g.width/width];
            if (alpha) raster_pixel(r,origin+i,top+j,shade,alpha);
        }
    }
}

static FT_Face choose(Raster *r, int flags)
{
    if ((flags&UI_BODY) && !(flags&(UI_CLOCK|UI_SAMPLE)) && r->use_embedded && r->embedded)
        return r->embedded;
    FT_Face face = flags & UI_CLOCK ? r->digits : flags & UI_SAMPLE ? r->preview :
                   flags & UI_BODY ? r->body : r->builtin_ui ? r->base : r->system;
    return face ? face : r->base;
}

static int advance_px(Raster *r, FT_Face face, uint32_t cp, int size, int flags)
{
    if (flags & UI_GRID) return rd_advance(cp,size);
    if (flags & UI_CLOCK) return cp == ':' ? size / 4 : size / 2;
    if (!(flags & UI_BODY) && cp < 128) {
        FT_Fixed advance;
        Advance *slot = r->cache ? &r->cache->ascii[cp] : NULL;
        if (slot && slot->face == face) advance = slot->units;
        else {
            FT_UInt index = FT_Get_Char_Index(face,cp);
            if (!index || FT_Get_Advance(face,index,FT_LOAD_NO_SCALE,&advance) || !face->units_per_EM)
                return rd_advance(cp,size);
            if (slot) *slot = (Advance){face,advance};
        }
        return (int)((advance * size + face->units_per_EM / 2) / face->units_per_EM);
    }
    return rd_advance(cp,size);
}

static int measure(void *ctx, int size, int flags, const char *s)
{
    int total = 0;
    FT_Face face = choose(ctx,flags);
    if (!s || size < 1 || size > 512) return 0;
    while (*s && total < 1000000) total += advance_px(ctx,face,next_cp(&s),size,flags);
    return total;
}

static void draw_text(void *ctx, int x, int y, int w, int size, int flags, const char *s)
{
    if (!s || size < 1 || size > 512 || w <= 0) return;
    Raster *r = ctx;
    FT_Face face = choose(r,flags);
    bool clipped = false;
    uint32_t cps[256];
    int cells[256], count = 0, total = 0;
    while (*s && count < 256) {
        uint32_t cp = next_cp(&s);
        int cell = advance_px(ctx,face,cp,size,flags);
        if (total + cell > w && !(flags & UI_CLOCK) &&
            (cp >= 128 || (flags & UI_BODY) || total + cell > w + w/8)) {
            clipped = true;
            break;
        }
        cps[count] = cp;
        cells[count++] = cell;
        total += cell;
    }
    if ((clipped || *s) && !(flags & (UI_BODY|UI_CLOCK)) && w >= size) {
        while (count && (total + size > w || count >= 256)) total -= cells[--count];
        cps[count] = 0x2026;
        cells[count++] = size;
        total += size;
    }
    if (!count) return;
    if (total > w) {
        int old = total;
        total = 0;
        for (int i = 0; i < count; ++i) {
            cells[i] = cells[i] * w / old;
            total += cells[i];
        }
    }
    // Align the whole caption on one baseline using the rendered ink bounds.
    // A font's ascent includes blank space and is not the visible glyph height.
    if (flags & UI_INK_CENTER) {
        int lo=size*4, hi=-lo;
        for (int i=0;i<count;++i) {
            Glyph g={.face=face,.cp=cps[i],.size=size,.weight=(flags & UI_BOLD)!=0};
            int pitch;
            if (!lookup(r,&g,&pitch)) continue;
            if (g.base<lo) lo=g.base;
            if (g.base+g.height>hi) hi=g.base+g.height;
        }
        if (lo<hi) y-=(lo+hi)/2;
    }
    int space = w - total;
    int pen = x + (flags & UI_CENTER ? space / 2 : flags & UI_RIGHT ? space : 0);
    if (flags & UI_UNDERLINE) {
        int ink = flags & UI_WHITE ? 15 : flags & UI_MUTED ? 5 : 0;
        int length = (flags & UI_JUSTIFY) && count>1 ? w : total;
        for (int i=0; i<length; ++i) raster_pixel(r,pen+i,y+size,ink,255);
    }
    for (int i = 0; i < count; ++i) {
        int extra = (flags & UI_JUSTIFY) && count > 1 ? space * i / (count - 1) : 0;
        glyph(r, face, cps[i], pen + extra, y, cells[i], size, flags, x, x + w);
        pen += cells[i];
    }
}

static void *cover_buffer(size_t bytes)
{
#ifdef DISABLE_COVER_CACHE
    (void)bytes;
    return NULL;
#elif defined(ESP_PLATFORM)
    return heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    return malloc(bytes);
#endif
}

// Extracted EPUB images use immutable, CRC- and size-qualified cache keys
// during the current mount. Avoid rereading a multi-megabyte PNG on each tap.
// The cache is discarded on media handoff. Mutable user files still use hashes.
static bool packaged_art(const char *path)
{
    const char *name=strrchr(path,'/');
    return name && name[1]=='i' && strspn(name+2,"0123456789abcdef")==24 &&
           !strcmp(name+26,".img") && strstr(path,"/.pico-next/");
}

static void cached_cover(void *ctx,int x,int y,int w,int h,const char *path)
{
    Raster *r=ctx;
    struct stat st;
    if (!path || !*path || w<1 || h<1 || x < -UI_HEIGHT || y < -UI_HEIGHT ||
        x>=UI_HEIGHT || y>=UI_HEIGHT) return;
    const char *ext=strrchr(path,'.');
    bool packaged=packaged_art(path);
    if ((ext && !strcasecmp(ext,".bmp")) || w>256 || h>320 || strlen(path)>=RD_PATH ||
        stat(path,&st) || !S_ISREG(st.st_mode) || st.st_size<4 ||
        st.st_size>(packaged ? RD_IMAGE_BYTES : 256*1024)) goto fallback;
    if (!r->covers) {
        r->covers=cover_buffer(sizeof(Covers));
        if (!r->covers) goto fallback;
        memset(r->covers,0,offsetof(Covers,data));
    }
    Covers *c=r->covers;
    // Read the compressed bytes once. Equal length and FAT timestamps cannot
    // identify a replacement. Reuse the same bytes for decoding a miss.
    int n=st.st_size;
    uint8_t *bytes=NULL;
    uint32_t crc=n;
    uint64_t digest=st.st_mtime;
    if (!packaged) {
        bytes=cover_buffer(n);
        if (!bytes) goto release;
        FILE *f=fopen(path,"rb");
        bool ok=f && fread(bytes,1,n,f)==(size_t)n && fgetc(f)==EOF && !ferror(f);
        if (f && fclose(f)) ok=false;
        if (!ok || (bytes[0]=='B' && bytes[1]=='M')) {
            free(bytes);
            goto fallback;
        }
        crc=rd_crc(0,bytes,n);
        digest=rd_digest_block(n,bytes,n);
    }
    for (unsigned i=0;i<THUMB_SLOTS;++i) {
        Thumb *t=c->entries+i;
        if (t->w!=w || t->h!=h || c->cursor-t->offset>THUMB_BYTES ||
            t->crc!=crc || t->digest!=digest || strcmp(t->path,path)) continue;
        free(bytes);
        const uint8_t *src=c->data+t->offset%THUMB_BYTES;
        if (r->rotation==0) {
            int x0=x, y0=y, x1=x+w, y1=y+h;
            clip_portrait(r,&x0,&y0,&x1,&y1);
            if (x0>=x1 || y0>=y1) return;
            for (int ry=y0; ry<y1; ++ry) {
                int sidx=(ry-y)*w+(x0-x), didx=ry*UI_WIDTH+x0, count=x1-x0;
                if (didx&1) {
                    uint8_t *dp=r->pixels+(didx>>1);
                    *dp=(uint8_t)((*dp&240)|nibble(src,sidx));
                    ++sidx; ++didx; --count;
                }
                int pairs=count>>1;
                uint8_t *dp=r->pixels+(didx>>1);
                if (pairs) {
                    if (!(sidx&1)) {
                        memcpy(dp,src+(sidx>>1),(size_t)pairs);
                    } else {
                        const uint8_t *sp=src+(sidx>>1);
                        uint8_t cur=*sp++;
                        for (int p=0; p<pairs; ++p) {
                            uint8_t next=*sp++;
                            dp[p]=(uint8_t)((cur<<4)|(next>>4));
                            cur=next;
                        }
                    }
                    sidx+=pairs*2;
                    didx+=pairs*2;
                }
                if (count&1) {
                    uint8_t *ep=r->pixels+(didx>>1);
                    *ep=(uint8_t)((*ep&15)|(nibble(src,sidx)<<4));
                }
            }
            return;
        }
        for (int j=0;j<h;++j)
            for (int k=0;k<w;++k) raster_pixel(r,x+k,y+j,nibble(src,j*w+k),255);
        return;
    }
    if (c->cursor>UINT32_MAX-2*THUMB_BYTES) memset(c,0,offsetof(Covers,data));
    uint32_t length=(w*h+1)/2, left=THUMB_BYTES-c->cursor%THUMB_BYTES;
    if (length>left) c->cursor+=left;
    uint32_t offset=c->cursor;
    c->cursor+=length;
    int saved=raster_thumbnail(r,x,y,w,h,path,bytes,n,c->data+offset%THUMB_BYTES);
    free(bytes);
    if (!saved) goto release;
    if (saved>0) {
        Thumb *t=&c->entries[c->next++%THUMB_SLOTS];
        *t=(Thumb){.w=w,.h=h,.offset=offset,.crc=crc,.digest=digest};
        strcpy(t->path,path);
    }
    return;
release:
    raster_drop_covers(r);
fallback:
    raster_cover(ctx,x,y,w,h,path);
}

UiCanvas raster_canvas(Raster *r)
{
    return (UiCanvas){ r, fill_box, draw_text, raster_image, draw_icon, measure, cached_cover, raster_illustration };
}

#ifndef ESP_PLATFORM
bool raster_pgm(Raster *r, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P5\n%d %d\n255\n", UI_WIDTH, UI_HEIGHT);
    uint8_t row[UI_WIDTH];
    for (int y = 0; y < UI_HEIGHT; ++y) {
        const uint8_t *src = r->pixels + y * (UI_WIDTH / 2);
        for (int x = 0; x < UI_WIDTH / 2; ++x) {
            row[2 * x] = (uint8_t)((src[x] >> 4) * 17);
            row[2 * x + 1] = (uint8_t)((src[x] & 15) * 17);
        }
        fwrite(row, 1, UI_WIDTH, f);
    }
    bool ok = !ferror(f);
    return fclose(f) == 0 && ok;
}
#endif
