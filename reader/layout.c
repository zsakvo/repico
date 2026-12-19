#include "css.h"

RdStyle rd_default_style(void)
{
    return (RdStyle){ .font_px=40, .line_gap=24, .paragraph_gap=16, .margin=40,
                      .indent=2, .justify=true, .header=true, .footer=true };
}

int rd_advance(uint32_t cp, int px)
{
    return cp < 128 ? (px + 1) / 2 : px;
}

static bool blank(uint32_t c)
{
    return c <= ' ' || c == 0x3000 || c == 0xa0 || c == 0xfeff;
}

static bool punctuation(uint32_t c)
{
    switch (c) {
        case 0x3001: case 0x3002: case 0xff0c: case 0xff01: case 0xff1f:
        case 0x201d: case 0x2019: case 0xff1a: case 0xff1b: case 0x300b:
        case 0x300d: case 0x300f: case 0xff09: case 0x3011: return true;
        default: return false;
    }
}

// Random access within a chapter normally hits the same 16 KiB SD window.
// Keep one page of overlap behind a refill to handle word wrap and lookbehind.
static inline size_t decode_fast(const uint8_t *p, size_t avail, uint32_t *cp)
{
    uint8_t b0 = p[0];
    if (b0 < 128) {
        *cp = b0;
        return 1;
    }
    if (b0 >= 0xe0 && b0 < 0xf0 && avail >= 3 && (p[1] & 192) == 128 && (p[2] & 192) == 128) {
        uint32_t v = ((uint32_t)(b0 & 15) << 12) | ((uint32_t)(p[1] & 63) << 6) | (p[2] & 63);
        if (v >= 0x800 && (v < 0xd800 || v > 0xdfff)) {
            *cp = v;
            return 3;
        }
    }
    return rd_decode(p, avail, cp);
}

static size_t peek_refill(rd_book_t *b, uint32_t pos, uint32_t *cp, const uint8_t **raw)
{
    if (pos >= b->index.text_bytes) return 0;
    uint32_t avail = b->index.text_bytes - pos;
    if (pos < b->window_start || pos + (avail > 4 ? 4 : avail) > b->window_start + b->window_length) {
        if (rd_cancelled(b)) return 0;
        uint32_t from = pos > 4096 ? pos - 4096 : 0;
        // Preserve lookbehind in memory. Backward seeks on FAT can walk the
        // cluster chain from the beginning on every sequential window refill.
        uint32_t next = b->window_start + b->window_length;
        size_t keep = 0;
        if (b->window_length == RD_WINDOW && pos <= next && next-pos < 4) {
            keep = 4096;
            from = next-keep;
            memmove(b->window,b->window+RD_WINDOW-keep,keep);
        }
        b->window_length = 0;
        if (!keep && fseek(b->file, from, SEEK_SET)) return 0;
        size_t n = keep + fread(b->window+keep, 1, RD_WINDOW-keep, b->file);
        if (n < RD_WINDOW && from + n != b->index.text_bytes) return 0;
        b->window_start = from;
        b->window_length = n;
    }
    uint32_t offset = pos - b->window_start;
    const uint8_t *p = b->window + offset;
    *raw = p;
    return decode_fast(p, b->window_length - offset, cp);
}

static inline size_t peek_raw(rd_book_t *b, uint32_t pos, uint32_t *cp, const uint8_t **raw)
{
    if (b->section) {
        const RdChapter *c=b->chapters+b->section_id;
        uint32_t at=pos-c->start;
        if (at>=c->length) return 0;
        const uint8_t *p=b->section+at;
        *raw=p;
        return decode_fast(p,c->length-at,cp);
    }
    if (pos >= b->window_start && pos + 4 <= b->window_start + b->window_length) {
        const uint8_t *p = b->window + (pos - b->window_start);
        *raw = p;
        return decode_fast(p, (b->window_start + b->window_length) - pos, cp);
    }
    return peek_refill(b, pos, cp, raw);
}

static inline size_t peek(rd_book_t *b, uint32_t pos, uint32_t *cp)
{
    const uint8_t *raw;
    return peek_raw(b, pos, cp, &raw);
}

static int bound(int n,int lo,int hi)
{
    return n<lo ? lo : n>hi ? hi : n;
}

static uint32_t image_lower(const rd_book_t *b, uint32_t lo, uint32_t at)
{
    uint32_t hi = b->index.images;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (b->images[mid].at < at) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static uint32_t block_upper(const rd_book_t *b, uint32_t pos)
{
    uint32_t lo = 0, hi = b->block_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (b->blocks[mid].at <= pos) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static bool picture(rd_book_t *b,int index,int x,int y,int w,int h,int caption)
{
    RdPage *p=&b->next;
    if (b->pending_image<0) {
        b->pending_image=index;
        p->image_x=x;
        p->image_y=y;
        p->image_w=w;
        p->image_h=h;
        p->caption_line=caption;
    } else if (b->pending_image2<0) {
        b->pending_image2=index;
        p->image2_x=x;
        p->image2_y=y;
        p->image2_w=w;
        p->image2_h=h;
        p->caption2_line=caption;
    } else return false;
    return true;
}

static int fill_page(rd_book_t *b, const RdChapter *chapter, uint32_t *offset)
{
    b->prepared_end=0;
    const RdStyle *s = &b->state.style;
    uint32_t pos = chapter->start + *offset;
    uint32_t end = chapter->start + chapter->length;
    bool first = !*offset;
    uint32_t prev = 0;
    if (!first && !peek(b, pos-1, &prev)) return RD_IO;
    bool indent = first || prev == '\r' || prev == '\n';
    int width = b->rotation&1 ? 1216 : 684;
    int height = b->rotation&1 ? 684 : 1216;
    int y = s->header && !b->pure ? 88 : s->margin;
    int bottom = height - (s->footer && !b->pure ? 64 : s->margin);
    int top=y, area=width-2*s->margin;
    int vertical=area<bottom-top ? area : bottom-top;
    int floating=-1, float_end=0;
    RdPage *page = &b->next;
    page->caption_line=page->caption2_line=0;
    page->image_background=false;
    page->image_x=page->image_y=page->image_w=page->image_h=0;
    page->image2_x=page->image2_y=page->image2_w=page->image2_h=0;
    page->line_count = 0;
    b->pending_image = b->pending_image2 = -1;
    static const CssStyle plain = {0};
    uint32_t image = image_lower(b, 0, chapter->start);
    if (image<b->index.images && b->images[image].at==chapter->start &&
        b->images[image].background==2) {
        picture(b,image++,s->margin,top,area,bottom-top,0);
        page->image_background=true;
    }
    if (image<b->index.images && b->images[image].at<pos)
        image = image_lower(b, image, pos);
    uint32_t blk_next = block_upper(b, pos);
    while (pos < end && page->line_count < RD_LINES) {
        while (blk_next < b->block_count && b->blocks[blk_next].at <= pos) ++blk_next;
        const CssStyle *css = blk_next ? &b->blocks[blk_next - 1].css : &plain;
        bool styled=css->scale!=0;
        bool title=first && s->large_title;
        int font=styled ? bound((s->font_px*css->scale+50)/100,14,120) : s->font_px;
        if (title) font+=8;
        int left=bound(css_pixels(css->left,s->font_px,area),0,area-font);
        int right=bound(css_pixels(css->right,s->font_px,area),0,area-left-font);
        int available=area-left-right;
        int box=css->width>0 ? bound(css_length(css->width,font,available),font,available) : available;
        int x=s->margin+left;
        if (css->mode&CSS_AUTO) x+=(available-box)/2;
        else if (css->mode&CSS_END) x+=available-box;
        bool art=image<b->index.images && b->images[image].at==pos;
        if (css->mode&CSS_FLOAT) {
            if (floating<0) floating=y;
        } else if (floating>=0) {
            float_end=y;
            if (art && box<available) y=floating+left;
            floating=-1;
        }
        if (indent && styled) {
            if ((css->mode&CSS_BREAK) && page->line_count) break;
            int gap=css_pixels(css->before,s->font_px,vertical);
            if (!page->line_count && !first && gap>0) gap=0;
            if (!page->line_count && gap>(bottom-top)-font*3)
                gap=bound((bottom-top)/2-font,0,bottom-top-font);
            y=bound(y+gap,top,page->line_count ? bottom : bottom-font);
        }
        if (y+font>bottom) break;
        bool caption_only=false;
        while (image<b->index.images && b->images[image].at==pos && b->images[image].background) {
            int w=bound(css_length(css->bg_w,s->font_px,area),font,area);
            int h=bound(css_length(css->bg_h,s->font_px,area),font,bottom-top);
            int cx=x+box/2;
            int cy=y+font;
            picture(b,image++,bound(cx-w/2,s->margin,width-s->margin-w),
                    bound(cy-h/2,top,bottom-h),w,h,0);
        }
        if (image<b->index.images && b->images[image].at==pos) {
            bool single=pos==chapter->start && chapter->length<=48 &&
                (image+1==b->index.images || b->images[image+1].at>=end);
            int slot=bottom-top-s->font_px-8;
            if (!single && slot>456) slot=456;
            if (chapter->length>1024 && pos-chapter->start<256 && slot>176) slot=176;
            bool sized=styled && (css->width || css->height);
            if (sized) {
                // A floating label and its adjacent picture are one visual
                // group. Keep them together even in a short, wide viewport.
                if (float_end && !css->height && box>(bottom-top)*2/3)
                    box=bound((bottom-top)*2/3,font,box);
                if (!(css->mode&(CSS_AUTO|CSS_END))) {
                    if (css->align==CSS_RIGHT) x+=available-box;
                    if (css->align==CSS_CENTER) x+=(available-box)/2;
                }
                slot=css->height ? css_length(css->height,font,available) : box;
            }
            uint32_t cp=0, after=pos+strlen("〔插图〕");
            caption_only=sized && (after==end || (after<end && peek(b,after,&cp) && cp=='\n'));
            int room=bottom-y-(caption_only ? 0 : font);
            if (page->line_count && ((slot>room && !float_end) || b->pending_image2>=0)) break;
            slot=bound(slot,caption_only ? font : 0,room);
            int h=slot-(sized ? 0 : 16);
            if (single && (after==end || after+1==end)) h=bottom-y;
            if (h>0) picture(b,image,x,y,box,h,page->line_count+1);
            ++image;
            y+=slot;
            if (caption_only) y-=font;
        }
        RdLine *line=&page->lines[page->line_count];
        int inset=0;
        if (indent && !title && css->align!=CSS_CENTER && css->align!=CSS_RIGHT)
            inset=styled && css->indent!=INT16_MIN ? css_length(css->indent,font,box) : s->indent*font;
        inset=bound(inset,s->margin-x,box-font);
        line->x=x+inset;
        line->font_px=font;
        line->y=y;
        line->flags=css->flags;
        if (css->mode&CSS_RULE) line->flags|=RD_LINE_RULE;
        if (css->align==CSS_CENTER) line->flags|=RD_LINE_CENTER;
        if (css->align==CSS_RIGHT) line->flags|=RD_LINE_RIGHT;
        int limit=box-inset, used=0, last_width=0;
        if (caption_only) {
            limit=width-s->margin-line->x;
            if (limit<4*font) {
                line->x=s->margin;
                limit=area;
            }
        }
        size_t len = 0, last = 0, word = 0;
        uint32_t at = 0, word_pos = 0;
        bool wrap = false;
        while (pos < end) {
            uint32_t c;
            const uint8_t *raw;
            size_t n = peek_raw(b, pos, &c, &raw);
            if (!n) return RD_IO;
            if (c == '\n' || c == '\r') {
                pos += n;
                break;
            }
            if (!len && blank(c)) {
                pos += n;
                continue;
            }
            if (!len) line->text_start=pos-chapter->start;
            const char *src;
            size_t count;
            if (blank(c)) {
                c = ' ';
                src = " ";
                count = 1;
            } else if (c == 0xfffd) {
                src = "\xef\xbf\xbd";
                count = 3;
            } else {
                src = (const char *)raw;
                count = n;
            }
            int width = rd_advance(c, font);
            if (len && (used + width > limit || len + count >= sizeof(line->text))) {
                if (c > ' ' && c < 128 && word && len - word < 20) {
                    pos = word_pos;
                    len = word;
                } else if (punctuation(c) && last) {
                    pos = at;
                    len = last;
                    used -= last_width;
                }
                wrap = true;
                break;
            }
            at = pos;
            last = len;
            last_width = width;
            memcpy(line->text + len, src, count);
            len += count;
            pos += n;
            used += width;
            if (c >= 128 || c == ' ') {
                word = len;
                word_pos = pos;
            }
        }
        // Consume blank runs even after a full line. Otherwise a trailing
        // indent can become a separate, entirely empty page.
        {
            uint32_t before = pos;
            while (pos < end) {
                uint32_t c;
                size_t n = peek(b, pos, &c);
                if (!n) return RD_IO;
                if (!blank(c)) break;
                if (c == '\r' || c == '\n') wrap = false;
                pos += n;
            }
            if (pos == end) wrap = false;
            // At a hard break keep leading whitespace on the next line,
            // so restarting pagination at that byte recovers the indent.
            else if (!wrap && before < pos) {
                uint32_t c;
                size_t n = peek(b, before, &c);
                if (!n) return RD_IO;
                if (c != '\n' && c != '\r') pos = before;
            }
        }
        indent = !wrap;
        while (len && line->text[len - 1] == ' ') --len;
        if (!len) continue;
        line->text[len] = 0;
        bool justify=css->align ? css->align==CSS_JUSTIFY : s->justify;
        bool align=line->flags&(RD_LINE_CENTER|RD_LINE_RIGHT|RD_LINE_RULE);
        line->width=align || (justify && wrap && used*4>=limit*3) ? limit : 0;
        page->line_count++;
        first=false;
        if (caption_only) y+=font;
        else if (styled) y+=css->leading ? (font*css->leading+50)/100 : font+font/4;
        else y+=font+s->line_gap+(wrap ? 0 : s->paragraph_gap);
        if (float_end>y) y=float_end;
        float_end=0;
    }
    if (pos <= chapter->start + *offset) return RD_FORMAT;
    *offset = pos - chapter->start;
    return RD_OK;
}

static int page_mark(const rd_book_t *b, const RdPage *page, uint32_t end)
{
    for (uint32_t i = 0; i < b->state.mark_count; ++i) {
        const RdMark *m = &b->state.marks[i];
        if (m->chapter_index == page->chapter_index &&
            m->chapter_offset >= page->chapter_offset && m->chapter_offset < end) return (int)i;
    }
    return -1;
}

static void refresh_marks(rd_book_t *b)
{
    b->active_mark = page_mark(b,&b->page,b->page_end);
    b->page.bookmarked = b->active_mark >= 0;
    b->page.mark_count = b->state.mark_count;
    b->dirty = true;
}

static int append_page(rd_book_t *b, uint32_t offset)
{
    if (b->page_len >= b->page_cap) {
        uint32_t cap = b->page_cap ? b->page_cap * 2 : 128;
        if (cap > 262144) {
            // Keep a sliding window of boundaries even for a book with
            // millions of pages and no chapter headings.
            uint32_t drop = b->page_len / 2;
            b->first_page += drop;
            b->page_len -= drop;
            memmove(b->pages,b->pages+drop,b->page_len*sizeof(*b->pages));
            b->pages[b->page_len++] = offset;
            return RD_OK;
        }
        uint32_t *p = realloc(b->pages, cap * sizeof(*p));
        if (!p) return RD_MEMORY;
        b->pages = p;
        b->page_cap = cap;
    }
    b->pages[b->page_len++] = offset;
    return RD_OK;
}

// Preserve the journal size. Counts 1..64 are contiguous page boundaries.
// For long chapters use 32 nearby pages plus 32 evenly spaced earlier pages.
// The excess over 64 encodes their stride in pages. The same record commits
// these hints, the exact anchor and the style, so torn writes cannot mix them.
enum { NEAR = RD_HINTS / 2, PAGE_BITS = 28 };

// Even one byte per page fits the zero-based page number in 28 bits.
// Old portrait records have both flags clear.
_Static_assert(RD_MAX_BYTES <= (1u << PAGE_BITS), "page number may overlap layout flags");
static uint32_t layout_tag(const rd_book_t *b)
{
    unsigned tag=(b->rotation & 1) | (b->pure ? 2 : 0);
    // Earlier builds placed at most one illustration per page.
    if (b->lazy) tag|=12;
    else if (b->block_count) tag|=8;
    else if (b->index.images) tag|=4;
    return tag << PAGE_BITS;
}

static uint32_t stride_of(const RdState *s)
{
    return s->hint_count>RD_HINTS ? s->hint_count-RD_HINTS : 0;
}

void rd_checkpoints(rd_book_t *b)
{
    RdState *s = &b->state;
    uint32_t stride=stride_of(s);
    s->hint_count = 0;
    if (!b->page_len || b->paged_chapter != s->chapter) return;
    uint32_t local = b->page.page_number - b->first_page;
    if (!local || local >= b->page_len) return;
    if (!b->first_page && local>=RD_HINTS*2) {
        stride=(local-NEAR)/NEAR;
        for (unsigned i=1; i<=NEAR; ++i) s->starts[NEAR+i-1]=b->pages[i*stride];
    }
    if (local<NEAR || stride*NEAR>b->page.page_number-NEAR) stride=0;
    uint32_t count = stride ? NEAR : local < RD_HINTS ? local : RD_HINTS;
    memcpy(s->starts,b->pages + local - count,count*sizeof(uint32_t));
    s->first_page = layout_tag(b) | (b->page.page_number - count);
    s->hint_count = stride ? RD_HINTS+stride : count;
}

static bool usable_hints(const rd_book_t *b)
{
    const RdState *s = &b->state;
    uint32_t stride=stride_of(s);
    uint32_t count=stride ? NEAR : s->hint_count;
    if (!count || stride>s->first_page/NEAR || s->first_page > s->offset ||
        (!s->first_page && s->starts[0]) || (s->first_page && !s->starts[0])) return false;
    for (unsigned i=NEAR; stride && i<RD_HINTS; ++i) {
        if (!s->starts[i] || s->starts[i]>s->starts[0] ||
            (i>NEAR && s->starts[i]<=s->starts[i-1])) return false;
    }
    for (uint32_t i=0; i<count; ++i) {
        if (s->starts[i] > s->offset || (i && s->starts[i] <= s->starts[i-1])) return false;
    }
    return true;
}

static bool invalid_style(const RdStyle *s)
{
    return !s || s->font_px < 20 || s->font_px > 80 ||
        s->margin < 0 || s->margin > 120 || s->line_gap < 0 || s->line_gap > 100 ||
        s->indent < 0 || s->indent > 4 || s->paragraph_gap < 0 || s->paragraph_gap > 150;
}

int rd_resume(rd_book_t *b)
{
    if (invalid_style(&b->state.style)) return RD_RANGE;
    RdState *s = &b->state;
    const uint32_t page_mask = (1u << PAGE_BITS) - 1;
    if ((s->first_page & ~page_mask) != layout_tag(b)) return rd_set_style(b, &s->style);
    s->first_page &= page_mask;
    if (!usable_hints(b)) return rd_set_style(b, &s->style);
    b->first_page = s->first_page;
    b->paged_chapter = s->chapter;
    uint32_t count=stride_of(s) ? NEAR : s->hint_count;
    for (uint32_t i=0; i<count; ++i) {
        int err = append_page(b,s->starts[i]);
        if (err) return err;
    }
    return rd_jump(b, s->chapter, s->offset);
}

static uint32_t chapter_weight(const rd_book_t *b, uint32_t chapter)
{
    uint32_t end=chapter+1==b->index.chapters ? b->index.text_bytes : b->chapters[chapter+1].start;
    return end-b->chapters[chapter].start;
}

static void page_detail(const rd_book_t *b, RdPage *p, uint32_t chapter, uint32_t start,
                        uint32_t end, uint32_t ordinal)
{
    const RdChapter *c = b->chapters+chapter;
    p->chapter_count = b->index.chapters;
    p->chapter_index = chapter;
    p->chapter_offset = start;
    p->page_number = ordinal;
    p->page_count = end==c->length ? ordinal :
        b->pages[b->page_len-1]==c->length ? b->first_page + b->page_len - 1 : 0;
    uint64_t at=p->chapter_offset;
    if (b->lazy) at=at*chapter_weight(b,chapter)/c->length;
    at+=c->start;
    p->progress=(int)(at*1000/b->index.text_bytes);
    if (chapter + 1 == p->chapter_count && end == c->length) p->progress = 1000;
    rd_copy(p->title, sizeof(p->title), c->title);
    rd_copy(p->book_title, sizeof(p->book_title), b->index.title);
    rd_copy(p->author, sizeof(p->author), b->index.author);
}

int rd_peek_next(rd_book_t *b, RdPage *out)
{
    if (!b || !out || out==&b->page) return RD_RANGE;
    uint32_t chapter=b->page.chapter_index, end=b->page_end;
    const RdChapter *c=rd_chapter(b,chapter);
    if ((b->lazy && b->section_id!=chapter) || !c || end>=c->length || !b->page_len || b->paged_chapter!=chapter) return RD_END;
    int saved=b->pending_image, second=b->pending_image2;
    int result=fill_page(b,c,&end);
    bool image=b->pending_image>=0;
    b->pending_image=saved;
    b->pending_image2=second;
    if (result || image) return result ? result : RD_END;
    b->prepared_end=end;
    memcpy(out,&b->next,offsetof(RdPage,lines)+b->next.line_count*sizeof(RdLine));
    out->rotation=b->rotation;
    out->illustration[0]=out->illustration2[0]=0;
    out->caption_line=out->caption2_line=0;
    out->image_background=false;
    out->image2_x=out->image2_y=out->image2_w=out->image2_h=0;
    out->image_x=out->image_y=out->image_w=out->image_h=0;
    page_detail(b,out,chapter,b->page_end,end,b->page.page_number+1);
    out->bookmarked=page_mark(b,out,end)>=0;
    out->mark_count=b->state.mark_count;
    return RD_OK;
}

// A chapter is indexed only as far as needed. A backward step in the current
// chapter costs a binary search and one page, regardless of distance.
int rd_jump(rd_book_t *b, uint32_t chapter, uint32_t offset)
{
    const RdChapter *c = rd_chapter(b, chapter);
    if (!c) return RD_RANGE;
    if (b->lazy) {
        int status=rd_epub_part(b,chapter);
        if (status) return status;
    }
    if (offset >= c->length) return RD_RANGE;
    if (b->paged_chapter!=chapter || !b->page_len) b->state.hint_count=0;
    uint32_t stride=stride_of(&b->state), start=0, ordinal=0;
    if (stride && (offset<b->pages[0] || offset>b->pages[b->page_len-1])) {
        for (unsigned i=NEAR; i<RD_HINTS && b->state.starts[i]<=offset; ++i) {
            start=b->state.starts[i];
            ordinal=(i-NEAR+1)*stride;
        }
    }
    if (!b->page_len || b->paged_chapter != chapter || offset < b->pages[0] ||
        start>b->pages[b->page_len-1]) {
        b->first_page = ordinal;
        b->prepared_end=0;
        b->page_len = 0;
        b->paged_chapter = chapter;
        int err = append_page(b, start);
        if (err) return err;
    }
    uint32_t lo = 0, hi = b->page_len;
    while (lo + 1 < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (b->pages[mid] <= offset) lo = mid;
        else hi = mid;
    }
    uint32_t end;
    for (;;) {
        end = b->pages[lo];
        if (b->prepared_end && b->page.chapter_index==chapter && end==b->page_end &&
            b->prepared_end>end && b->prepared_end<=c->length && b->page.rotation==b->rotation) {
            end=b->prepared_end;
            b->prepared_end=0;
            b->pending_image=b->pending_image2=-1;
        } else {
            int err = fill_page(b, c, &end);
            if (err) return err;
        }
        if (++lo == b->page_len) {
            int err = append_page(b, end);
            if (err) return err;
            lo = b->page_len - 1;
        }
        if (end > offset) break;
    }
    b->state.cleared = 0;
    b->state.chapter = chapter;
    b->state.offset = offset;
    // Avoid copying unused lines on every turn, especially in landscape.
    memcpy(&b->page,&b->next,offsetof(RdPage,lines)+b->next.line_count*sizeof(RdLine));
    b->page.rotation=b->rotation;
    b->page.illustration[0]=b->page.illustration2[0]=0;
    b->page.caption_line=b->next.caption_line;
    b->page.caption2_line=b->next.caption2_line;
    b->page.image_background=b->next.image_background;
    b->page.image_x=b->next.image_x;
    b->page.image_y=b->next.image_y;
    b->page.image_w=b->next.image_w;
    b->page.image_h=b->next.image_h;
    b->page.image2_x=b->next.image2_x;
    b->page.image2_y=b->next.image2_y;
    b->page.image2_w=b->next.image2_w;
    b->page.image2_h=b->next.image2_h;
    b->page_end = end;
    if (b->pending_image>=0) rd_epub_place(b);
    page_detail(b,&b->page,chapter,b->pages[lo-1],end,b->first_page+lo);
    refresh_marks(b);
    return RD_OK;
}

int rd_seek(rd_book_t *b, int permille)
{
    if (!b || permille < 0 || permille > 1000) return RD_RANGE;
    uint32_t pos = (uint64_t)(b->index.text_bytes - 1) * permille / 1000;
    uint32_t i=0, high=b->index.chapters;
    while (i+1<high) {
        uint32_t mid=(i+high)/2;
        if (b->chapters[mid].start<=pos) i=mid;
        else high=mid;
    }
    const RdChapter *c=b->chapters+i;
    if (b->lazy) {
        int err=rd_epub_part(b,i);
        if (err) return err;
        uint32_t weight=chapter_weight(b,i);
        uint32_t offset=(uint64_t)(pos-c->start)*c->length/weight;
        return rd_jump(b,i,permille==1000 ? c->length-1 : offset);
    }
    return rd_jump(b,i,pos-c->start);
}

int rd_turn(rd_book_t *b, int delta)
{
    if (!b) return RD_RANGE;
    while (delta) {
        uint32_t i = b->page.chapter_index, pos = b->page.chapter_offset;
        int err;
        if (!b->page_len || b->paged_chapter != i) {
            err = rd_jump(b, i, b->state.offset);
            if (err) return err;
        }
        if (delta > 0) {
            pos = b->page_end;
            if (pos == b->chapters[i].length) {
                if (++i == b->index.chapters) return RD_END;
                pos = 0;
            }
            --delta;
        } else {
            if (pos) {
                uint32_t local = b->page.page_number - b->first_page;
                pos = local > 1 ? b->pages[local - 2] : pos - 1;
            }
            else {
                if (!i) return RD_END;
                --i;
                if (b->lazy && (err=rd_epub_part(b,i))) return err;
                pos = b->chapters[i].length - 1;
            }
            ++delta;
        }
        err = rd_jump(b, i, pos);
        if (err) return err;
        b->state.offset = b->page.chapter_offset;
    }
    return RD_OK;
}

static int reflow(rd_book_t *b)
{
    b->prepared_end=0;
    b->page_len = 0;
    int err = rd_jump(b, b->state.chapter, b->state.offset);
    if (err) b->page_len = 0;
    return err;
}

int rd_set_rotation(rd_book_t *b, int turns)
{
    if (!b || turns<0 || turns>3) return RD_RANGE;
    int old=b->rotation;
    b->rotation=turns;
    if (!((turns^old)&1)) {
        b->page.rotation=turns;
        return RD_OK;
    }
    int err = reflow(b);
    if (err) b->rotation = old;
    return err;
}

int rd_set_pure(rd_book_t *b, bool pure)
{
    if (!b) return RD_RANGE;
    if (b->pure == pure) return RD_OK;
    b->pure = pure;
    int err = reflow(b);
    if (err) b->pure = !pure;
    return err;
}

int rd_set_style(rd_book_t *b, const RdStyle *s)
{
    if (!b || invalid_style(s)) return RD_RANGE;
    RdStyle old = b->state.style;
    b->state.style = *s;
    int err = reflow(b);
    if (err) b->state.style = old;
    return err;
}

int rd_jump_mark(rd_book_t *b, unsigned index)
{
    const RdMark *m = rd_mark(b, index);
    return m ? rd_jump(b, m->chapter_index, m->chapter_offset) : RD_RANGE;
}

int rd_delete_mark(rd_book_t *b, unsigned index)
{
    if (!rd_mark(b, index)) return RD_RANGE;
    RdMark *m = &b->state.marks[index];
    RdMark old = *m;
    --b->state.mark_count;
    memmove(m, m+1, (b->state.mark_count - index) * sizeof(*m));
    refresh_marks(b);
    int err = rd_save(b);
    if (err) {
        memmove(m+1, m, (b->state.mark_count - index) * sizeof(*m));
        *m = old;
        b->state.mark_count++;
        refresh_marks(b);
    }
    return err;
}

int rd_bookmark(rd_book_t *b)
{
    if (!b) return RD_RANGE;
    if (b->active_mark >= 0) return rd_delete_mark(b, b->active_mark);
    if (b->state.mark_count >= RD_MARKS) return RD_LIMIT;
    RdMark *m = &b->state.marks[b->state.mark_count++];
    m->chapter_index = b->page.chapter_index;
    m->chapter_offset = b->page.chapter_offset;
    m->progress = b->page.progress;
    rd_copy(m->title, sizeof(m->title), b->page.line_count ? b->page.lines[0].text : b->page.title);
    refresh_marks(b);
    int err = rd_save(b);
    if (err) {
        b->state.mark_count--;
        refresh_marks(b);
    }
    return err;
}

int rd_clear_progress(rd_book_t *b)
{
    int err = rd_jump(b, 0, 0);
    if (err) return err;
    b->state.cleared = 1;
    b->page.progress = 0;
    return rd_save(b);
}

int rd_search_step(rd_book_t *b,const char *query,RdSearch *cursor)
{
    if (!cursor || !b || !query || !*query || strlen(query)>384) return RD_RANGE;
    b->prepared_end=0;
    cursor->found=false;
    const RdChapter *c=rd_chapter(b,cursor->chapter);
    if (!c) return RD_END;
    if (b->lazy) {
        int status=rd_epub_part(b,cursor->chapter);
        if (status) return status;
    }
    if (cursor->offset>c->length) return RD_RANGE;
    size_t len=strlen(query), remain=c->length-cursor->offset;
    size_t n=remain<RD_WINDOW ? remain : RD_WINDOW;
    const uint8_t *text;
    if (b->section) text=b->section+cursor->offset;
    else {
        b->window_length=0;
        if (fseek(b->file,c->start+cursor->offset,SEEK_SET) || fread(b->window,1,n,b->file)!=n)
            return RD_IO;
        text=b->window;
    }
    size_t pos=0;
    while (pos+len<=n) {
        const uint8_t *p=memchr(text+pos,(unsigned char)*query,n-pos-len+1);
        if (!p) break;
        pos=(size_t)(p-text);
        if (!memcmp(p,query,len)) {
            size_t begin=pos>15 ? pos-15 : 0;
            while (begin<pos && (text[begin]&192)==128) ++begin;
            size_t stop=begin+sizeof(cursor->preview)-1;
            if (stop>n) stop=n;
            if (stop==n && n<remain && stop>begin) --stop;
            while (stop<n && stop>begin && (text[stop]&192)==128) --stop;
            for (size_t k=begin;k<stop;k++) cursor->preview[k-begin]=text[k]<32 ? ' ' : text[k];
            cursor->preview[stop-begin]=0;
            cursor->match=cursor->offset+pos;
            cursor->offset=cursor->match+len;
            cursor->found=true;
            return RD_OK;
        }
        pos++;
    }
    if (n==remain) { cursor->chapter++; cursor->offset=0; }
    else cursor->offset+=n-len+1;
    return RD_OK;
}

int rd_search_finish(rd_book_t *b)
{
    return b && b->lazy ? rd_epub_part(b,b->page.chapter_index) : RD_OK;
}
