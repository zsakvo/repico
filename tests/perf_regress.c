#include "raster.h"
#include "css.h"
#include "internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int dummy_url(void *ctx, int entry, char *ref)
{
    (void)ctx;
    (void)entry;
    (void)ref;
    return 7;
}

static int px_at(const uint8_t *frame, int x, int y)
{
    int i = y * UI_WIDTH + x;
    return (frame[i >> 1] >> ((i & 1) ? 0 : 4)) & 15;
}

// 1. Exhaustive verification of division-free arithmetic approximations.
static void test_exact_arithmetic(void)
{
    for (int bg = 0; bg < 16; ++bg) {
        for (int fg = 0; fg < 16; ++fg) {
            for (int a = 1; a < 255; ++a) {
                int exact = (bg * (255 - a) + fg * a + 127) / 255;
                int s = bg * (255 - a) + fg * a + 127;
                int fast = (s + 1 + (s >> 8)) >> 8;
                assert(exact == fast);
            }
        }
    }
    for (int g = 0; g < 256; ++g) {
        assert((g + 8) / 17 == (((g + 8) * 241) >> 12));
        int s = g * 8 + 127;
        assert((g * 8 + 127) / 255 == ((s + 1 + (s >> 8)) >> 8));
    }
}

// 2. Rasterizer: cover parity/clipping, icon hash, empty glyph cache, 4 rotations.
static void test_raster_edge_cases(const char *even_png, const char *odd_png)
{
    Raster *r = raster_create();
    assert(r != NULL);
    UiCanvas c = raster_canvas(r);

    // Cached cover blits must match direct raster_cover pixel-for-pixel across
    // all combinations of even/odd x, even/odd w, partial clips and empty clips.
    uint8_t *ref = malloc(FRAME_BYTES);
    assert(ref != NULL);
    const char *imgs[2] = {even_png, odd_png};
    const int widths[2] = {64, 65};
    const int xs[2] = {40, 41};
    const UiDirty clips[4] = {
        {0, 0, 0, 0},
        {45, 110, 40, 50},
        {46, 111, 39, 49},
        {500, 500, 10, 10}, // completely outside -> x0 >= x1
    };
    for (int im = 0; im < 2; ++im) {
        int w = widths[im], h = 80;
        for (int xi = 0; xi < 2; ++xi) {
            for (int ci = 0; ci < 4; ++ci) {
                raster_drop_covers(r);
                raster_set_rotation(r, 0);
                raster_set_clip(r, (UiDirty){0});
                c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
                raster_set_clip(r, clips[ci]);
                raster_cover(r, xs[xi], 100, w, h, imgs[im]);
                memcpy(ref, raster_pixels(r), FRAME_BYTES);

                // Warm cache then hit cached_cover fast scanline path
                raster_set_clip(r, (UiDirty){0});
                c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
                c.cover(c.ctx, 10, 10, w, h, imgs[im]); // populate cache
                c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
                raster_set_clip(r, clips[ci]);
                c.cover(c.ctx, xs[xi], 100, w, h, imgs[im]); // cache hit!
                assert(memcmp(ref, raster_pixels(r), FRAME_BYTES) == 0);
            }
        }
    }
    free(ref);

    // Icon hash lookup: valid icons return 1, missing returns 0, clipped draws cleanly.
    raster_set_clip(r, (UiDirty){0});
    c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
    assert(c.icon(c.ctx, 20, 20, 32, "wifi", 0) == 1);
    assert(c.icon(c.ctx, 60, 20, 33, "settings", 5) == 1);
    assert(c.icon(c.ctx, -10, -10, 28, "book", 0) == 1);
    assert(c.icon(c.ctx, 20, 20, 32, "nonexistent_icon_xyz", 0) == 0);
    raster_set_clip(r, (UiDirty){100, 100, 10, 0}); // zero-height clip
    assert(c.icon(c.ctx, 100, 100, 32, "wifi", 0) == 1);

    // Empty glyphs (spaces) + scaled ASCII + CJK across all 4 rotations and tight clips.
    const char *sample = "   Hello   World!   山水之间   12345   ";
    for (int rot = 0; rot < 4; ++rot) {
        raster_set_rotation(r, rot);
        raster_set_clip(r, (UiDirty){0});
        c.fill(c.ctx, 0, 0, (rot & 1) ? UI_HEIGHT : UI_WIDTH, (rot & 1) ? UI_WIDTH : UI_HEIGHT, 15);
        // Call twice to exercise both cold FreeType miss and warm empty-glyph/bitmap hit
        for (int pass = 0; pass < 2; ++pass) {
            c.text(c.ctx, 10, 40, 500, 36, UI_BODY | UI_BOLD | UI_ITALIC, sample);
            c.text(c.ctx, 10, 100, 500, 48, UI_CLOCK, "12:34");
        }
        raster_set_clip(r, (UiDirty){25, 35, 120, 40});
        c.text(c.ctx, 10, 40, 500, 36, UI_BODY | UI_ITALIC, sample);
    }

    // Verify space-only text paints zero non-white pixels.
    raster_set_rotation(r, 0);
    raster_set_clip(r, (UiDirty){0});
    c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
    c.text(c.ctx, 20, 20, 400, 36, UI_BODY, "        ");
    c.text(c.ctx, 20, 20, 400, 36, UI_BODY, "        ");
    for (int i = 0; i < FRAME_BYTES; ++i) assert(raster_pixels(r)[i] == 255);

    raster_destroy(r);
}

// 3. CSS bucketed selector matching & local-sheet reset edge cases.
static void test_css_buckets(void)
{
    Css *c = css_create(dummy_url, NULL);
    assert(c != NULL);
    char *ext = strdup(
        "*{font-style:italic} "
        "p{text-align:justify;text-indent:2em} "
        "div > p.lead{text-align:center;text-indent:0} "
        "p.a.b{font-weight:bold} "
        "#hero{color:white} "
        "DIV #hero.a{text-decoration:underline} "
        ".imp{text-align:left!important} "
    );
    assert(css_sheet(c, 1, ext, false));

    // Pass 1: link external + add local sheet with overriding #hero and .local
    css_begin(c);
    css_link(c, 1);
    char *loc = strdup("#hero{text-align:right} .local{display:none}");
    assert(css_sheet(c, 2, loc, true));

    char empty[1] = "";
    assert(css_push(c, 1, "div", "", "", empty));
    // Duplicate class "a a" and multi-class "a b" and mixed-case parent tag matching
    assert(css_push(c, 1, "p", "a a b", "hero", empty));
    rd_book_t b = {0};
    int back = -1, page = -1;
    assert(css_record(c, &b, 0, &back, &page) == RD_OK);
    assert(b.block_count == 1);
    CssStyle s1 = b.blocks[0].css;
    assert(s1.align == CSS_RIGHT); // from local #hero
    assert((s1.flags & RD_LINE_BOLD) != 0);      // from p.a.b
    assert((s1.flags & RD_LINE_ITALIC) != 0);    // from *
    assert((s1.flags & RD_LINE_WHITE) != 0);     // from #hero
    assert((s1.flags & RD_LINE_UNDERLINE) != 0); // from DIV #hero.a
    css_pop(c, "p");

    // Local .local hides element during Pass 1
    assert(!css_push(c, 1, "span", "local", "", empty));
    assert(css_hidden(c));
    css_pop(c, "span");

    // !important beats inline style and higher specificity
    char inl[] = "text-align:right";
    assert(css_push(c, 1, "p", "lead imp", "", inl));
    assert(css_record(c, &b, 10, &back, &page) == RD_OK);
    assert(b.blocks[b.block_count - 1].css.align == CSS_LEFT);
    css_pop(c, "p");
    css_pop(c, "div");

    // Pass 2: css_begin() MUST drop local rules cleanly from all buckets
    css_begin(c);
    css_link(c, 1);
    assert(css_push(c, 1, "div", "", "", empty));
    assert(css_push(c, 1, "p", "a b", "hero", empty));
    assert(css_record(c, &b, 20, &back, &page) == RD_OK);
    // Local #hero { text-align: right } is gone -> falls back to p { text-align: justify }
    assert(b.blocks[b.block_count - 1].css.align == CSS_JUSTIFY);
    css_pop(c, "p");
    // Local .local { display: none } is gone -> element is visible now
    css_push(c, 1, "span", "local", "", empty);
    assert(!css_hidden(c));
    css_pop(c, "span");
    css_pop(c, "div");

    free(b.blocks);
    css_free(c);
}

// 4. rd_copy + layout UTF-8 direct-copy edge cases (invalid bytes, blank folding).
static void test_utf8_and_layout(const char *work_dir)
{
    // rd_copy edge cases: pure ASCII, exact boundary, multibyte truncation, invalid UTF-8
    char buf[10];
    rd_copy(buf, sizeof(buf), "hello");
    assert(strcmp(buf, "hello") == 0);
    rd_copy(buf, sizeof(buf), "1234567890123");
    assert(strcmp(buf, "123456789") == 0);
    // "山水之间" = 12 bytes, buf holds 9 bytes -> exact 3 CJK chars = 9 bytes
    rd_copy(buf, sizeof(buf), "山水之间");
    assert(strcmp(buf, "山水之") == 0);
    // Invalid byte 0xff becomes U+FFFD (3 bytes)
    rd_copy(buf, sizeof(buf), "a\xff" "b");
    assert(strcmp(buf, "a\xef\xbf\xbd" "b") == 0);
    // Truncated invalid sequence at edge doesn't overflow buf
    rd_copy(buf, 5, "ab\xff");
    assert(strcmp(buf, "ab") == 0);

    // Layout direct-copy edge cases: invalid UTF-8 + fullwidth/NBSP/BOM blank folding
    char path[256], cache[256];
    snprintf(path, sizeof(path), "%s/edge.txt", work_dir);
    snprintf(cache, sizeof(cache), "%s/cache_edge", work_dir);
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    // Chapter line + valid UTF-8 CJK prose (so charset detector keeps UTF-8)
    // + \u3000, \xa0, \ufeff blanks + invalid UTF-8 bytes 0xff and overlong 0xc0 0xaf.
    const unsigned char data[] =
        "Chapter 1\n"
        "\xe3\x80\x80\xc2\xa0" "Hi" "\xe3\x80\x80" "W" "\xef\xbb\xbf" "!" "\xff" "\xc0\xaf" "End\n"
        "山水之间松林清风明月远山竹林露珠\n";
    assert(fwrite(data, 1, sizeof(data) - 1, f) == sizeof(data) - 1);
    fclose(f);

    rd_book_t *b = NULL;
    assert(rd_open(&b, path, cache) == RD_OK);
    const RdPage *p = rd_page(b);
    assert(p->line_count >= 2);
    // Line 1 must fold \u3000/\xa0/\ufeff to ' ' and invalid bytes to U+FFFD
    const char *expected = "Hi W !""\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd""End";
    assert(strcmp(p->lines[1].text, expected) == 0);
    rd_close(b);
}

// 5. PNG filters 0..4 exact pixel decode check.
static void test_png_filters(const char *filter_png)
{
    Raster *r = raster_create();
    assert(r != NULL);
    UiCanvas c = raster_canvas(r);
    c.fill(c.ctx, 0, 0, UI_WIDTH, UI_HEIGHT, 15);
    // filter_png is 500x400 (>192K pixels -> exercises sample_png + all 5 filters)
    assert(c.illustration(c.ctx, 0, 0, 500, 400, filter_png, UI_ART_FIT));
    // Known synthetic pattern: R=G=B = ((x*7 + y*13) & 255), A=255
    for (int y = 0; y < 400; y += 17) {
        for (int x = 0; x < 500; x += 19) {
            int v = (x * 7 + y * 13) & 255;
            int expected = (v + 8) / 17;
            assert(px_at(raster_pixels(r), x, y) == expected);
        }
    }
    raster_destroy(r);
}

// 6. Buffered GBK & UTF-16LE transcoding across multiple 4 KiB output chunks.
static void test_transcode_buffers(const char *gbk_path, const char *u16_path, const char *cache_dir)
{
    rd_book_t *b = NULL;
    assert(rd_open(&b, gbk_path, cache_dir) == RD_OK);
    assert(rd_page(b)->chapter_count == 5);
    assert(strstr(rd_page(b)->lines[0].text, "第1章") != NULL);
    rd_close(b);

    b = NULL;
    assert(rd_open(&b, u16_path, cache_dir) == RD_OK);
    assert(rd_page(b)->chapter_count == 5);
    assert(strstr(rd_page(b)->lines[0].text, "第1章") != NULL);
    rd_close(b);
}

int main(int argc, char **argv)
{
    if (argc < 7) {
        fprintf(stderr, "usage: perf_regress <even.png> <odd.png> <filter.png> <gbk.txt> <u16.txt> <work_dir>\n");
        return 2;
    }
    test_exact_arithmetic();
    test_raster_edge_cases(argv[1], argv[2]);
    test_css_buckets();
    test_utf8_and_layout(argv[6]);
    test_png_filters(argv[3]);
    test_transcode_buffers(argv[4], argv[5], argv[6]);
    printf("perf_regress: all 6 regression suites passed\n");
    return 0;
}
