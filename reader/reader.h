#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { RD_OK=0, RD_END=1, RD_IO=-1, RD_FORMAT=-2, RD_LIMIT=-3, RD_MEMORY=-4, RD_RANGE=-5, RD_CANCEL=-7 };
enum { RD_MARKS=64, RD_LINES=60, RD_TITLE=128, RD_PATH=512 };

typedef struct rd_book rd_book_t;

typedef struct {
    int font_px, line_gap, paragraph_gap, margin, indent, face;
    bool justify, bold, large_title, header, footer;
} RdStyle;

enum {
    RD_LINE_BOLD=1, RD_LINE_ITALIC=2, RD_LINE_RULE=4, RD_LINE_DIM=8,
    RD_LINE_UNDERLINE=16, RD_LINE_CENTER=32, RD_LINE_RIGHT=64, RD_LINE_WHITE=128
};

typedef struct {
    char text[256];
    int x, y, font_px, width; // position and alignment box in pixels
    uint8_t flags; // RD_LINE_*; width > 0 without alignment requests full justification
    uint32_t text_start; // normalized chapter byte offset
} RdLine;

typedef struct {
    char title[RD_TITLE];                 // chapter title
    char book_title[RD_TITLE], author[RD_TITLE];
    uint32_t chapter_index, chapter_count, chapter_offset; // zero based, UTF-8 bytes
    uint32_t page_number, page_count;     // within chapter, 1 based, count=0 until known
    int progress;                         // whole book in permille
    int mark_count, line_count;
    bool bookmarked;
    RdLine lines[RD_LINES];
    char illustration[RD_PATH]; // empty when no renderable image
    int image_x, image_y, image_w, image_h;
    char illustration2[RD_PATH];
    int image2_x, image2_y, image2_w, image2_h;
    int caption_line, caption2_line; // one-based, zero when no image caption
    bool image_background; // first image fills the content area behind the text
    int rotation; // quarter turns, 0..3. Odd rotations use a 1216 x 684 viewport.
} RdPage;

typedef struct {
    char title[RD_TITLE];
    uint32_t start, length;               // UTF-8 bytes in normalized text
} RdChapter;

typedef struct {
    uint32_t chapter_index, chapter_offset;
    char title[RD_TITLE];                // page excerpt
    int progress;
} RdMark;

typedef struct {
    char path[RD_PATH], title[RD_TITLE], author[RD_TITLE];
    int progress;
    uint32_t chapter_index, chapter_offset;
    uint32_t size, checksum;
    uint64_t digest;
    int64_t modified; // Source mtime for catalog hints only. Open validates full content.
    bool finished, cleared;
    char chapter_title[RD_TITLE];
    uint8_t embedded_font; // per-edition opt-in flag
} RdHistory;

// cache_dir must exist or its parent must exist. Successful opens restore the
// latest saved location, marks and style. All returned pointers owned by book.
// Catalog worker only. Never trusts archive paths as output filenames.
int rd_epub_cover(const char *path, const char *cache_dir, char out[RD_PATH]);
// Only RD_OK yields a cache path. Face loading and release belong to the device.
bool rd_use_embedded_font(const rd_book_t *book);
int rd_set_embedded_font(rd_book_t *book, bool enable); // staged until the next save
int rd_epub_font(rd_book_t *book, char out[RD_PATH]);
int rd_epub_font_cancellable(rd_book_t *book, char out[RD_PATH],
                             bool (*cancel)(void *), void *ctx);
int rd_open(rd_book_t **out, const char *path, const char *cache_dir);
// cancel is polled while reading and indexing. It is never retained on success.
int rd_open_cancellable(rd_book_t **out, const char *path, const char *cache_dir,
                        bool (*cancel)(void *), void *ctx);
// Restore with the final viewport from the first page calculation.
int rd_open_layout(rd_book_t **out, const char *path, const char *cache_dir,
                   int rotation, bool pure, bool (*cancel)(void *), void *ctx);
// Interactive opens only. New large EPUBs may return before hashing finishes.
// Pump while idle. RD_END means pending. Save always completes verification.
int rd_open_deferred(rd_book_t **out, const char *path, const char *cache_dir,
                     int rotation, bool pure, bool (*cancel)(void *), void *ctx);
bool rd_fingerprint_pending(const rd_book_t *book);
int rd_fingerprint_step(rd_book_t *book, unsigned blocks);
void rd_close(rd_book_t *book);          // includes best effort save
void rd_abandon(rd_book_t *book);        // release after removal, never save
int rd_save(rd_book_t *book);
const RdPage *rd_page(const rd_book_t *book);
const RdChapter *rd_chapter(const rd_book_t *book, uint32_t index);
const RdMark *rd_mark(const rd_book_t *book, unsigned index);
const RdStyle *rd_style(const rd_book_t *book);
RdStyle rd_default_style(void);
int rd_set_rotation(rd_book_t *book, int quarter_turns);
int rd_set_pure(rd_book_t *book, bool pure); // temporary, preserves header/footer preferences
int rd_set_style(rd_book_t *book, const RdStyle *style);
// Same-chapter text only. Does not change the reading anchor or journal.
int rd_peek_next(rd_book_t *book, RdPage *out);
int rd_turn(rd_book_t *book, int signed_pages);
// First internal link on a visible line (zero-based). RD_END leaves the page unchanged.
int rd_follow_link(rd_book_t *book,int line);
// Cursor points to normalized chapter-local bytes. At most one 16 KiB slice
// per step. RD_OK with found=false means keep polling. RD_END means finished.
typedef struct { uint32_t chapter,offset,match; bool found; char preview[100]; } RdSearch;
int rd_search_step(rd_book_t *book,const char *query,RdSearch *cursor);
int rd_search_finish(rd_book_t *book);
int rd_jump(rd_book_t *book, uint32_t chapter, uint32_t chapter_text_offset);
int rd_seek(rd_book_t *book, int permille);
int rd_bookmark(rd_book_t *book);        // toggle mark on visible page, save
int rd_jump_mark(rd_book_t *book, unsigned index);
int rd_delete_mark(rd_book_t *book, unsigned index);
int rd_history(const char *cache_dir, RdHistory *out, int capacity); // newest first, count
// Catalog discovery reads only recent IDs up front. Resolve at most one
// independent book hint per idle slice, then verify the source before display.
uint64_t rd_path_id(const char *path);
int rd_recents(const char *cache_dir, uint64_t *ids, int capacity);
int rd_lookup(const char *cache_dir, const char *path, RdHistory *out);
bool rd_matches(const char *path, const RdHistory *entry);
// Idle validation. Each step reads at most blocks * 16 KiB. RD_END means
// pending, RD_OK confirmed, RD_FORMAT mismatch. Free at any point to cancel.
typedef struct RdVerifier RdVerifier;
int rd_verify_begin(RdVerifier **out, const RdHistory *entry);
int rd_verify_step(RdVerifier *v, unsigned blocks);
void rd_verify_free(RdVerifier *v);
int rd_clear_progress(rd_book_t *book);
bool rd_is_finished(const rd_book_t *book);
int rd_finished(rd_book_t *book, bool finished);
// Alternate base.0 and base.1. Load returns generation 0 for no valid record.
// Save with generation + 1, then advance the caller's generation on success.
int rd_record_load(const char *base, void *out, size_t size, uint32_t *generation);
int rd_record_save(const char *base, const void *data, size_t size, uint32_t generation);
int rd_advance(uint32_t codepoint, int font_px); // body type grid cell width

#ifdef __cplusplus
}
#endif
