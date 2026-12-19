#include "raster.h"
#include "catalog.h"
#include "css.h"
#include "reader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int dummy_url(void *ctx, int entry, char *ref)
{
    (void)ctx;
    (void)entry;
    (void)ref;
    return 1;
}

static uint32_t bench_raster_text(Raster *r, int rot, int pages, double *ms)
{
    UiCanvas c = raster_canvas(r);
    raster_set_rotation(r, rot);
    raster_set_clip(r, (UiDirty){0});
    int w = (rot & 1) ? UI_HEIGHT : UI_WIDTH;
    int h = (rot & 1) ? UI_WIDTH : UI_HEIGHT;
    static const char *const lines[] = {
        "山路曲折，风吹过松林，树旁的少年望见了一行大雁飞向远山。",
        "The quick brown fox jumps over the lazy dog near the quiet river.",
        "清晨雾气未散，竹林深处传来一阵清脆的鸟鸣声，石阶上凝结着露珠。",
        "Chapter 12: A long journey through misty valleys and ancient stone bridges.",
        "窗外细雨绵绵，茶盏里热气袅袅升起，翻开泛黄的书页细细品读。"
    };
    c.fill(c.ctx, 0, 0, w, h, 15);
    // Warm glyph cache
    for (int i = 0; i < 5; ++i)
        c.text(c.ctx, 40, 88 + i * 56, w - 80, 36, UI_BODY | UI_JUSTIFY, lines[i]);
    double t0 = now_ms();
    int per_page = (h - 160) / 56;
    for (int p = 0; p < pages; ++p) {
        c.fill(c.ctx, 0, 0, w, h, 15);
        for (int i = 0; i < per_page; ++i) {
            c.text(c.ctx, 40, 88 + i * 56, w - 80, 36,
                   UI_BODY | UI_JUSTIFY | ((i & 3) == 0 ? UI_BOLD : 0) | ((i & 7) == 1 ? UI_ITALIC : 0),
                   lines[(p + i) % 5]);
        }
    }
    *ms = now_ms() - t0;
    raster_set_rotation(r, 0);
    return rd_crc(0, raster_pixels(r), FRAME_BYTES);
}

static uint32_t bench_raster_icons(Raster *r, int iters, double *ms)
{
    UiCanvas c = raster_canvas(r);
    raster_set_rotation(r, 0);
    raster_set_clip(r, (UiDirty){0});
    static const char *const names[] = {
        "apps", "back", "battery", "bluetooth", "book", "bookmark", "check", "chevron_left",
        "chevron_right", "clock", "display", "files", "font", "gallery", "info", "list",
        "lock", "more", "plus", "search", "settings", "sleep", "style", "transfer", "wifi", "refresh"
    };
    int n = (int)(sizeof(names) / sizeof(*names));
    c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
    double t0 = now_ms();
    for (int i = 0; i < iters; ++i) {
        int x = 20 + (i % 12) * 52;
        int y = 20 + ((i / 12) % 20) * 56;
        int sz = (i & 1) ? 28 : 44;
        c.icon(c.ctx, x, y, sz, names[i % n], (i & 3) ? 0 : 5);
    }
    *ms = now_ms() - t0;
    return rd_crc(0, raster_pixels(r), FRAME_BYTES);
}

static uint32_t bench_cover_cache(Raster *r, const char *png_path, int iters, double *ms)
{
    UiCanvas c = raster_canvas(r);
    raster_set_rotation(r, 0);
    raster_set_clip(r, (UiDirty){0});
    c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
    // Warm thumbnail cache
    c.cover(c.ctx, 41, 100, 164, 228, png_path);
    c.cover(c.ctx, 42, 360, 164, 228, png_path);
    double t0 = now_ms();
    for (int i = 0; i < iters; ++i) {
        c.cover(c.ctx, (i & 1) ? 41 : 42, 100 + (i & 3) * 240, 164, 228, png_path);
    }
    *ms = now_ms() - t0;
    return rd_crc(0, raster_pixels(r), FRAME_BYTES);
}

static uint32_t bench_png_downsample(Raster *r, const char *png_path, int iters, double *ms)
{
    UiCanvas c = raster_canvas(r);
    raster_set_rotation(r, 0);
    raster_set_clip(r, (UiDirty){0});
    c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
    double t0 = now_ms();
    for (int i = 0; i < iters; ++i) {
        c.illustration(c.ctx, 0, 0, UI_WIDTH, 1026, png_path, UI_ART_FIT);
    }
    *ms = now_ms() - t0;
    return rd_crc(0, raster_pixels(r), FRAME_BYTES);
}

static uint32_t bench_css(int elems, double *ms)
{
    Css *c = css_create(dummy_url, NULL);
    // Build a realistic 200-rule stylesheet
    size_t cap = 32768, used = 0;
    char *buf = malloc(cap);
    used += snprintf(buf + used, cap - used,
        "html,body{padding:.5em;margin:0} p{text-indent:2em;line-height:140%%;text-align:justify} "
        "div p{margin:0 0 1em 0} h1,h2,h3{text-align:center;font-weight:bold} "
        "div.chapter > p.lead{text-indent:0;font-size:1.1em} #intro{color:gray} *{font-style:normal} ");
    for (int i = 0; i < 185; ++i) {
        used += snprintf(buf + used, cap - used,
            ".cls%d{margin-top:.5em;font-size:1.05em} div.wrap%d p.sub%d{text-align:right} ",
            i, i % 20, i % 30);
    }
    css_sheet(c, 1, buf, false);
    css_begin(c);
    css_link(c, 1);

    uint32_t acc = 0;
    char cls[32], id[32], style[1] = "";
    double t0 = now_ms();
    css_push(c, 1, "html", "", "", style);
    css_push(c, 1, "body", "main", "", style);
    css_push(c, 1, "div", "chapter wrap3", "", style);
    for (int i = 0; i < elems; ++i) {
        snprintf(cls, sizeof(cls), "cls%d sub%d", i % 185, i % 30);
        if ((i & 63) == 0) strcpy(id, "intro");
        else id[0] = 0;
        bool blk = css_push(c, 1, (i & 7) == 0 ? "span" : "p", cls, id, style);
        acc = acc * 31u + (uint32_t)blk + (uint32_t)css_hidden(c);
        css_pop(c, (i & 7) == 0 ? "span" : "p");
    }
    css_pop(c, "div");
    css_pop(c, "body");
    css_pop(c, "html");
    *ms = now_ms() - t0;
    css_free(c);
    return acc;
}

static uint32_t bench_epub_and_layout(const char *epub_path, const char *cache_dir, double *open_ms, double *page_ms)
{
    rd_book_t *b = NULL;
    double t0 = now_ms();
    int err = rd_open(&b, epub_path, cache_dir);
    *open_ms = now_ms() - t0;
    if (err != RD_OK || !b) {
        fprintf(stderr, "rd_open epub failed: %d\n", err);
        exit(1);
    }
    uint32_t crc = 0;
    int pages = 0;
    t0 = now_ms();
    for (int pass = 0; pass < 20; ++pass) {
        if (pass) rd_jump(b, 0, 0);
        do {
            const RdPage *p = rd_page(b);
            for (int i = 0; i < p->line_count; ++i)
                crc = rd_crc(crc, p->lines[i].text, strlen(p->lines[i].text));
            ++pages;
        } while (rd_turn(b, 1) == RD_OK);
    }
    *page_ms = now_ms() - t0;
    rd_close(b);
    return crc ^ (uint32_t)pages;
}

static uint32_t bench_gbk_txt(const char *txt_path, const char *cache_dir, double *ms)
{
    rd_book_t *b = NULL;
    double t0 = now_ms();
    int err = rd_open(&b, txt_path, cache_dir);
    *ms = now_ms() - t0;
    if (err != RD_OK || !b) {
        fprintf(stderr, "rd_open gbk failed: %d\n", err);
        exit(1);
    }
    const RdPage *p = rd_page(b);
    uint32_t crc = rd_crc(0, p->lines[0].text, strlen(p->lines[0].text));
    crc ^= p->chapter_count;
    rd_close(b);
    return crc;
}

static uint32_t bench_catalog(const char *sd_dir, double *ms)
{
    Sources s = {0};
    sources_init(&s, sd_dir, "");
    double t0 = now_ms();
    Catalog *c = catalog_scan(&s);
    *ms = now_ms() - t0;
    uint32_t crc = c ? (uint32_t)c->count : 0;
    if (c) {
        for (int i = 0; i < c->count; ++i)
            crc = rd_crc(crc, c->book[i].cover, strlen(c->book[i].cover));
        catalog_free(c);
    }
    return crc;
}

int main(int argc, char **argv)
{
    if (argc < 6) {
        fprintf(stderr, "usage: perf_bench <thumb.png> <large.png> <book.epub> <gbk.txt> <work_dir>\n");
        return 2;
    }
    Raster *r = raster_create();
    if (!r) {
        fprintf(stderr, "raster_create failed\n");
        return 1;
    }
    char cache1[256], cache2[256], sd_dir[256];
    snprintf(cache1, sizeof(cache1), "%s/cache_epub", argv[5]);
    snprintf(cache2, sizeof(cache2), "%s/cache_txt", argv[5]);
    snprintf(sd_dir, sizeof(sd_dir), "%s/sd", argv[5]);

    double t_text0, t_text1, t_icons, t_cover, t_png, t_css, t_epub_open, t_epub_page, t_gbk, t_cat;
    uint32_t h_text0 = bench_raster_text(r, 0, 40, &t_text0);
    uint32_t h_text1 = bench_raster_text(r, 1, 40, &t_text1);
    uint32_t h_icons = bench_raster_icons(r, 6000, &t_icons);
    uint32_t h_cover = bench_cover_cache(r, argv[1], 1500, &t_cover);
    uint32_t h_png   = bench_png_downsample(r, argv[2], 12, &t_png);
    uint32_t h_css   = bench_css(15000, &t_css);
    uint32_t h_epub  = bench_epub_and_layout(argv[3], cache1, &t_epub_open, &t_epub_page);
    uint32_t h_gbk   = bench_gbk_txt(argv[4], cache2, &t_gbk);
    uint32_t h_cat   = bench_catalog(sd_dir, &t_cat);

    printf("raster_text_portrait : %8.2f ms  (40 pages)       hash=%08x\n", t_text0, h_text0);
    printf("raster_text_rotated  : %8.2f ms  (40 pages)       hash=%08x\n", t_text1, h_text1);
    printf("raster_icons         : %8.2f ms  (6000 icons)     hash=%08x\n", t_icons, h_icons);
    printf("raster_cover_cache   : %8.2f ms  (1500 blits)     hash=%08x\n", t_cover, h_cover);
    printf("png_downsample       : %8.2f ms  (12 x 1080x1620) hash=%08x\n", t_png, h_png);
    printf("css_push_pop         : %8.2f ms  (200r x 15000e)  hash=%08x\n", t_css, h_css);
    printf("epub_open            : %8.2f ms  (10ch styled)    hash=%08x\n", t_epub_open, h_epub);
    printf("layout_paginate      : %8.2f ms  (full book)      hash=%08x\n", t_epub_page, h_epub);
    printf("txt_gbk_transcode    : %8.2f ms  (512 KB GBK)     hash=%08x\n", t_gbk, h_gbk);
    printf("catalog_scan         : %8.2f ms  (200b x 200c)    hash=%08x\n", t_cat, h_cat);

    raster_destroy(r);
    return 0;
}
