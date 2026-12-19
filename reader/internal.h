#pragma once
#include "reader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    RD_DEFER_BYTES = 1024 * 1024, RD_CHAPTERS = 8192, RD_MAX_BYTES = 256 * 1024 * 1024,
    RD_IMAGES = 4096, RD_IMAGE_BYTES = 6*1024*1024,
    RD_BLOCKS = 16384, RD_WINDOW = 16384, RD_HISTORY = 32, RD_HINTS = 64
};

typedef struct {
    uint32_t version, size, crc, text_bytes, text_crc, chapters, converted;
    uint64_t digest;
    uint32_t images;
    char title[RD_TITLE], author[RD_TITLE];
} RdIndex;

typedef struct {
    RdHistory recent;
    uint32_t chapter, offset, mark_count, cleared;
    uint32_t first_page, hint_count, starts[RD_HINTS];
    RdStyle style;
    RdMark marks[RD_MARKS];
} RdState;

typedef struct {
    uint32_t at;
    uint16_t entry, background;
    uint32_t crc, size;
} RdImage;

struct rd_book {
    FILE *file;
    struct Epub *lazy;
    struct RdLinks *links;
    uint8_t *section;
    uint32_t section_id;
    RdVerifier *pending;
    bool defer, hash_failed;
    char dir[RD_PATH], path[RD_PATH], base[RD_PATH], index_base[RD_PATH];
    RdIndex index;
    RdChapter *chapters;
    RdImage *images;
    struct RdBlock *blocks;
    uint32_t block_count, block_cap;
    int pending_image, pending_image2;
    char last_image[RD_PATH];
    uint32_t last_image_entry;
    RdState state;
    void *mirror; // Only until first save, when both journal slots matched at open.
    RdPage page, next;
    uint32_t capacity, window_start, window_length;
    uint32_t *pages, page_cap, page_len, paged_chapter;
    int active_mark, rotation;
    uint8_t window[RD_WINDOW];
    uint32_t prepared_end; // nonzero only while next contains the following text page
    uint32_t generation, page_end, first_page;
    bool dirty, listed, pure, stopped;
    bool (*cancel)(void *);
    void *cancel_ctx;
};

// XML and heading syntax is ASCII. Locale-dependent ctype functions may
// classify a UTF-8 continuation byte (notably 0xa0) as whitespace.
static inline bool ascii_space(unsigned char c) { return c==' ' || (c>=9 && c<=13); }
static inline bool ascii_digit(unsigned char c) { return c>='0' && c<='9'; }
static inline unsigned char ascii_lower(unsigned char c) { return c>='A' && c<='Z' ? c+32 : c; }
static inline bool ascii_alpha(unsigned char c)
{
    c=ascii_lower(c);
    return c>='a' && c<='z';
}

static inline bool rd_cancelled(rd_book_t *b)
{
    if (b && !b->stopped && b->cancel) b->stopped=b->cancel(b->cancel_ctx);
    return b && b->stopped;
}

uint32_t rd_crc(uint32_t crc, const void *p, size_t n);
int rd_add_chapter(rd_book_t *b, uint32_t start, const char *title);
int rd_txt(rd_book_t *b, const char *dst, bool cold);
uint64_t rd_digest_block(uint64_t h, const uint8_t *p, size_t n);
void rd_illustration(rd_book_t *b);
int rd_epub(rd_book_t *b, const char *dst);
int rd_epub_part(rd_book_t *b, uint32_t chapter);
void rd_epub_place(rd_book_t *b);
void rd_epub_free(rd_book_t *b);
void rd_links_free(rd_book_t *b);
bool rd_links_save(const rd_book_t *b, FILE *f, uint32_t *sum);
bool rd_links_read(rd_book_t *b, FILE *f, uint32_t size, uint32_t *sum);
int rd_resume(rd_book_t *b);
void rd_checkpoints(rd_book_t *b);
int rd_file_size(FILE *f, uint32_t *size);
size_t rd_decode(const uint8_t *p, size_t n, uint32_t *cp);
size_t rd_encode(uint32_t cp, char out[4]);
void rd_copy(char *dst, size_t size, const char *src);
