#include "zip.h"
#include "css.h"
#include <strings.h>
#include <errno.h>
#include <sys/stat.h>

// The XML scanner retains just one tag. No network, DTD or general entity
// expansion. The byte stream can split a tag, entity or UTF-8 sequence.
typedef enum { CONTAINER, PACKAGE, NAV, NCX, BODY, COVER, SHEET } Document;
typedef enum { NONE, TITLE, AUTHOR, LABEL, HEADING } Capture;

typedef struct {
    Document kind;
    Capture capture;
    int entry, link, quote, sheet;
    char backdrop[24];
    char fragment[ZIP_PATH];
    uint32_t link_start;
    uint16_t pending_keys[32], anchors;
    bool active;
    unsigned length, entity_len, captured;
    bool in_tag, comment, entity, nav, body, space, newline, heading, hidden, styled;
    char skip[24], tag[4096], code[32], text[RD_TITLE], pending[RD_TITLE];
} Parser;

typedef struct Epub {
    Zip zip;
    Css *css;
    char *inline_css;
    size_t inline_bytes;
    uint8_t *partial;
    size_t partial_cap;
    rd_book_t *book;
    FILE *text;
    Names items, labels;
    uint16_t *spine;
    uint32_t part_count, part_cap;
    int package, nav, ncx, cover, guide, fallback, cover_meta, first;
    uint32_t image_cap, wrapper_bytes;
    bool cover_only;
    uint8_t *media; // present only during opt-in font discovery
    bool in_head, paragraphs;
    char cover_id[128];
    Parser p;
    size_t buffered;
} Epub;

static size_t entity(const char *code, char utf[4])
{
    static const struct { const char *name; unsigned value; } named[] = {
        {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", 39},
        {"nbsp", ' '}, {"emsp", 0x3000}, {"ensp", ' '}, {"mdash", 0x2014},
        {"ndash", 0x2013}, {"hellip", 0x2026}, {"ldquo", 0x201c}, {"rdquo", 0x201d},
        {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"copy", 0xa9}
    };
    for (size_t i = 0; i < sizeof(named)/sizeof(*named); ++i) {
        if (!strcmp(code, named[i].name)) return rd_encode(named[i].value, utf);
    }
    if (*code == '#') {
        bool hex = code[1] == 'x' || code[1] == 'X';
        char *end;
        unsigned long value = strtoul(code + (hex ? 2 : 1), &end, hex ? 16 : 10);
        if (!*end && value && value <= 0x10ffff) return rd_encode(value, utf);
    }
    return rd_encode(0xfffd, utf);
}

static bool attr(const char *s, const char *key, char *out, size_t size)
{
    *out = 0;
    if (!*s) return false;
    size_t key_len = strlen(key);
    while (*s) {
        while (ascii_space((unsigned char)*s)) ++s;
        const char *start = s;
        while (*s && *s != '=' && !ascii_space((unsigned char)*s)) ++s;
        bool match = (size_t)(s-start) == key_len && !strncasecmp(start, key, key_len);
        while (ascii_space((unsigned char)*s)) ++s;
        if (*s != '=') continue;
        ++s;
        while (ascii_space((unsigned char)*s)) ++s;
        char quote = *s == 39 || *s == '"' ? *s++ : 0;
        size_t n = 0;
        while (*s && (quote ? *s != quote : !ascii_space((unsigned char)*s))) {
            if (match) {
                if (n + 1 >= size) return false;
                if (*s=='&') {
                    char code[32], bytes[4];
                    size_t k=1;
                    while (k<sizeof(code) && (ascii_alpha(s[k]) || ascii_digit(s[k]) || s[k]=='#')) ++k;
                    if (k>1 && k<sizeof(code) && s[k]==';') {
                        memcpy(code,s+1,k-1);
                        code[k-1]=0;
                        size_t count=entity(code,bytes);
                        if (n+count>=size) return false;
                        memcpy(out+n,bytes,count);
                        n+=count;
                        s+=k+1;
                        continue;
                    }
                }
                out[n++] = *s;
            }
            ++s;
        }
        if (match) {
            out[n] = 0;
            return n > 0;
        }
        if (*s) ++s;
    }
    return false;
}

static int unhex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    int v = ascii_lower((unsigned char)c) - 'a';
    return v >= 0 && v < 6 ? v + 10 : -1;
}

static bool unescape(char *ref)
{
    char *write = ref;
    for (const char *s = ref; *s; ++s) {
        if (*s == '%') {
            int hi = unhex(s[1]);
            if (hi < 0) return false;
            int lo = unhex(s[2]);
            if (lo < 0 || !(hi | lo)) return false;
            *write++ = (char)(hi*16+lo);
            s += 2;
        } else *write++ = *s;
    }
    *write = 0;
    return true;
}

// Resolve only within the archive. References never become filesystem paths.
static int resolve(Epub *e, char *ref, char *fragment)
{
    const Zip *z = &e->zip;
    const char *base = z->paths.pool + z->entries[e->p.entry].name;
    while (ascii_space(*ref)) ++ref;
    size_t len=strlen(ref);
    while (len && ascii_space(ref[len-1])) ref[--len]=0;
    char *anchor = strchr(ref, '#');
    if (anchor) *anchor++ = 0;
    if (fragment) {
        strcpy(fragment,anchor ? anchor : "");
        if (!unescape(fragment)) return -1;
    }
    char *query=strchr(ref,'?');
    if (query) *query=0;
    if (!*ref) return e->p.entry;
    if (!unescape(ref)) return -1;
    if (*ref == '/' || strchr(ref, ':') || strchr(ref, '\\')) return -1;
    char path[ZIP_PATH];
    const char *slash = strrchr(base, '/');
    size_t used = slash && e->p.kind != CONTAINER ? slash-base+1 : 0;
    memcpy(path, base, used);
    while (*ref) {
        char *sep = strchr(ref, '/');
        if (sep) *sep = 0;
        if (!strcmp(ref, "..")) {
            if (!used) return -1;
            --used;
            while (used && path[used-1] != '/') --used;
        } else if (*ref && strcmp(ref, ".")) {
            size_t n = strlen(ref);
            if (used + n + 1 >= sizeof(path)) return -1;
            memcpy(path + used, ref, n);
            used += n;
            if (sep) path[used++] = '/';
        }
        if (!sep) break;
        ref = sep+1;
    }
    path[used] = 0;
    return zip_lookup(z, path);
}

// Source and destination use the same normalized UTF-8 positions as layout.
// Eager books retain only resolved spans. Lazy books keep names for one item.
enum { MAX_LINKS=8192, MAX_KEY_BYTES=128*1024 };
typedef struct { uint32_t start, end, target; } Span;
typedef struct RdLinks {
    Names keys;
    uint32_t *offsets, key_cap;
    Span *spans;
    uint32_t count, capacity;
} RdLinks;

void rd_links_free(rd_book_t *b)
{
    RdLinks *l=b->links;
    if (!l) return;
    names_free(&l->keys);
    free(l->offsets);
    free(l->spans);
    free(l);
    b->links=NULL;
}

static int key_index(rd_book_t *b,int entry,const char *fragment)
{
    if (!b->links) b->links=calloc(1,sizeof(RdLinks));
    RdLinks *l=b->links;
    if (!l) return RD_MEMORY;
    const Name *existing=names_find(&l->keys,entry,fragment);
    if (existing) return existing->value;
    uint32_t n=l->keys.count;
    if (n>=MAX_LINKS || l->keys.used+strlen(fragment)+1>MAX_KEY_BYTES) return RD_LIMIT;
    if (n==l->key_cap) {
        uint32_t cap=n ? n*2 : 32;
        uint32_t *p=realloc(l->offsets,cap*sizeof(*p));
        if (!p) return RD_MEMORY;
        l->offsets=p;
        l->key_cap=cap;
    }
    int err=names_add(&l->keys,b,entry,fragment,n,NULL);
    if (err) return err;
    l->offsets[n]=UINT32_MAX;
    return n;
}

static int anchor(Epub *e,const char *name)
{
    Parser *p=&e->p;
    if (p->anchors>=32) return RD_OK;
    int key=key_index(e->book,p->entry,name);
    // Exceeding the optional link budget leaves the remaining text readable.
    // Allocation failures and cancellation must abort the entire transaction.
    if (key<0) return key==RD_LIMIT ? RD_OK : key;
    if (e->book->links->offsets[key]==UINT32_MAX)
        p->pending_keys[p->anchors++]=key;
    return RD_OK;
}

// Defer assignment until after collapsed whitespace and inserted newlines.
static void link_position(Epub *e)
{
    Parser *p=&e->p;
    uint32_t pos=e->book->index.text_bytes;
    while (p->anchors) e->book->links->offsets[p->pending_keys[--p->anchors]]=pos;
    if (p->active && p->link_start==UINT32_MAX) p->link_start=pos;
}

static const char *lookup_label(Epub *e, const char *fragment);

static int named_anchor(Epub *e, const char *id)
{
    const char *label=lookup_label(e,id);
    if (label) rd_copy(e->p.pending,RD_TITLE,label);
    return anchor(e,id);
}

static int hyperlink(Epub *e,const char *attrs,bool close,bool empty)
{
    Parser *p=&e->p;
    if (close && p->active) {
        RdLinks *l=e->book->links;
        p->active=false;
        if (p->link_start>=e->book->index.text_bytes || l->count>=MAX_LINKS) return RD_OK;
        if (l->count==l->capacity) {
            uint32_t cap=l->count ? l->count*2 : 16;
            Span *next=realloc(l->spans,cap*sizeof(*next));
            if (!next) return RD_MEMORY;
            l->spans=next;
            l->capacity=cap;
        }
        l->spans[l->count++]=(Span){p->link_start,e->book->index.text_bytes,p->link};
    } else if (!close) {
        char ref[ZIP_PATH];
        p->active=false;
        if (attr(attrs,"name",ref,sizeof(ref))) {
            int err=named_anchor(e,ref);
            if (err) return err;
        }
        if (empty || !attr(attrs,"href",ref,sizeof(ref))) return RD_OK;
        int entry=resolve(e,ref,p->fragment);
        if (entry<0) return RD_OK;
        p->link=key_index(e->book,entry,p->fragment);
        if (p->link<0) return p->link==RD_LIMIT ? RD_OK : p->link;
        p->active=true;
        p->link_start=UINT32_MAX;
    }
    return RD_OK;
}

static void finalize_links(rd_book_t *b)
{
    RdLinks *l=b->links;
    if (!l) return;
    uint32_t kept=0;
    for (uint32_t i=0;i<l->count;++i) {
        Span span=l->spans[i];
        span.target=l->offsets[span.target];
        if (span.target<b->index.text_bytes) l->spans[kept++]=span;
    }
    l->count=kept;
    names_free(&l->keys);
    free(l->offsets);
    l->offsets=NULL;
    if (!kept) rd_links_free(b);
}

bool rd_links_save(const rd_book_t *b, FILE *f, uint32_t *sum)
{
    uint32_t n=b->links ? b->links->count : 0;
    *sum=rd_crc(*sum,&n,sizeof(n));
    if (!fwrite(&n,sizeof(n),1,f)) return false;
    if (!n) return true;
    size_t bytes=n*sizeof(Span);
    *sum=rd_crc(*sum,b->links->spans,bytes);
    return fwrite(b->links->spans,bytes,1,f)==1;
}

bool rd_links_read(rd_book_t *b, FILE *f, uint32_t size, uint32_t *sum)
{
    uint32_t n;
    if (!fread(&n,sizeof(n),1,f) || n>MAX_LINKS) return false;
    *sum=rd_crc(*sum,&n,sizeof(n));
    if (!n) return true;
    RdLinks *l=b->links=calloc(1,sizeof(*l));
    size_t bytes=n*sizeof(Span);
    if (!l || !(l->spans=malloc(bytes)) || !fread(l->spans,bytes,1,f)) return false;
    *sum=rd_crc(*sum,l->spans,bytes);
    l->count=n;
    for (uint32_t i=0;i<n;++i) {
        Span a=l->spans[i];
        if (a.start>=a.end || a.end>size || a.target>=size ||
            (i && a.start<l->spans[i-1].end)) return false;
    }
    return true;
}

static int lazy_link(rd_book_t *b,uint32_t key)
{
    Epub *e=b->lazy;
    uint32_t chapter=b->page.chapter_index;
    const Names *keys=&b->links->keys;
    for (uint32_t i=0;i<keys->capacity;++i) {
        const Name *n=&keys->slots[i];
        if (!n->offset || (uint32_t)n->value!=key) continue;
        uint32_t part=chapter;
        if (e->spine[part]!=n->scope) {
            for (part=0;part<e->part_count && e->spine[part]!=n->scope;part++) {}
            if (part==e->part_count) return RD_END;
        }
        // The source table is released when the destination replaces it.
        char fragment[ZIP_PATH];
        rd_copy(fragment,sizeof(fragment),keys->pool+n->offset-1);
        int err=rd_epub_part(b,part);
        if (err) return err;
        RdLinks *l=b->links;
        n=l ? names_find(&l->keys,e->spine[part],fragment) : NULL;
        if (n && l->offsets[n->value]<b->chapters[part].length)
            return rd_jump(b,part,l->offsets[n->value]);
        err=rd_epub_part(b,chapter);
        return err ? err : RD_END;
    }
    return RD_END;
}

int rd_follow_link(rd_book_t *b,int line)
{
    if (!b || line<0 || line>=b->page.line_count) return RD_END;
    uint32_t chapter=b->page.chapter_index;
    if (b->lazy) {
        int err=rd_epub_part(b,chapter);
        if (err) return err;
    }
    const RdLinks *l=b->links;
    if (!l || !l->count) return RD_END;
    uint32_t base=b->lazy ? 0 : b->chapters[chapter].start;
    uint32_t start=base+b->page.lines[line].text_start;
    uint32_t end=base+(line+1<b->page.line_count ? b->page.lines[line+1].text_start : b->page_end);
    unsigned lo=0, hi=l->count;
    while (lo<hi) {
        unsigned mid=(lo+hi)/2;
        if (l->spans[mid].end<=start) lo=mid+1;
        else hi=mid;
    }
    if (lo==l->count || l->spans[lo].start>=end) return RD_END;
    uint32_t target=l->spans[lo].target;
    if (b->lazy) return lazy_link(b,target);
    lo=0;
    hi=b->index.chapters;
    while (hi-lo>1) {
        unsigned mid=(lo+hi)/2;
        if (b->chapters[mid].start<=target) lo=mid;
        else hi=mid;
    }
    return rd_jump(b,lo,target-b->chapters[lo].start);
}

static int css_url(void *ctx,int entry,char *ref)
{
    Epub *e=ctx;
    int old=e->p.entry;
    e->p.entry=entry;
    int image=resolve(e,ref,NULL);
    e->p.entry=old;
    return image;
}

static int add_image(Epub *e,int entry,uint32_t at,int background);
static char *clean_css(char *css);

static int flush(Epub *e)
{
    RdIndex *idx = &e->book->index;
    uint8_t *p = e->book->window;
    if (e->partial) {
        if (idx->text_bytes>e->partial_cap) return RD_LIMIT;
        memcpy(e->partial+idx->text_bytes-e->buffered,p,e->buffered);
        e->buffered=0;
        return RD_OK;
    }
    if (fwrite(p, 1, e->buffered, e->text) != e->buffered) return RD_IO;
    idx->text_crc = rd_crc(idx->text_crc, p, e->buffered);
    e->buffered = 0;
    return RD_OK;
}

static int emit(Epub *e, uint8_t c)
{
    if (e->book->index.text_bytes >= RD_MAX_BYTES) return RD_LIMIT;
    e->book->window[e->buffered++] = c;
    ++e->book->index.text_bytes;
    return e->buffered == RD_WINDOW ? flush(e) : RD_OK;
}

static void capture(Parser *p, Capture kind)
{
    p->capture = kind;
    p->captured = 0;
    p->text[0] = 0;
}

static int character(Epub *e, uint8_t c)
{
    Parser *p = &e->p;
    if (e->inline_css) {
        if (e->inline_bytes<16384) e->inline_css[e->inline_bytes++]=c;
        return RD_OK;
    }
    if (!c || p->skip[0] || p->hidden) return RD_OK;
    if (p->capture && p->captured < RD_TITLE - 1) {
        if (!ascii_space(c) || (p->captured && p->text[p->captured-1] != ' ')) {
            p->text[p->captured++] = ascii_space(c) ? ' ' : c;
            p->text[p->captured] = 0;
        }
    }
    if (p->kind==COVER && !ascii_space(c) && p->captured<256) ++p->captured;
    if (p->kind != BODY || !p->body) return RD_OK;
    if (ascii_space(c)) {
        p->space = true;
        return RD_OK;
    }
    int err;
    if (p->newline || p->pending[0]) {
        if (e->book->index.text_bytes && (err = emit(e, '\n'))) return err;
        if (p->pending[0]) {
            err = rd_add_chapter(e->book, e->book->index.text_bytes, p->pending);
            if (err) return err;
            p->pending[0] = 0;
        }
        if (e->css || e->book->block_count) {
            int back=-1, page=-1;
            uint32_t at=e->book->index.text_bytes;
            err=css_record(p->styled ? e->css : NULL,e->book,at,&back,&page);
            if (!err && page>=0) err=add_image(e,page,at,2);
            if (!err && back>=0) err=add_image(e,back,at,1);
            if (err) return err;
        }
    } else if (p->space && (err = emit(e, ' '))) return err;
    p->newline = p->space = false;
    if (p->anchors || p->active) link_position(e);
    return emit(e, c);
}

static int add_label(Epub *e)
{
    Parser *p=&e->p;
    if (p->link<0 || !p->text[0]) return RD_OK;
    char text[RD_TITLE];
    rd_copy(text,sizeof(text),p->text);
    return names_add(&e->labels,e->book,p->link,p->fragment,0,text);
}

static const char *lookup_label(Epub *e, const char *fragment)
{
    const Name *s=names_find(&e->labels,e->p.entry,fragment);
    // The title follows the NUL-terminated fragment in the same allocation.
    return s ? e->labels.pool+s->offset+strlen(fragment) : NULL;
}

static int add_part(Epub *e, const char *id)
{
    const Name *item=names_find(&e->items,0,id);
    if (!item || item->value<0) return RD_FORMAT;
    if (e->part_count==RD_CHAPTERS) return RD_LIMIT;
    if (e->part_count==e->part_cap) {
        uint32_t cap=e->part_cap ? 2*e->part_cap : 32;
        uint16_t *next=realloc(e->spine,cap*sizeof(*next));
        if (!next) return RD_MEMORY;
        e->spine=next;
        e->part_cap=cap;
    }
    e->spine[e->part_count++]=item->value;
    return RD_OK;
}

enum { CSS=1, TTF, OTF };

static int media_type(Epub *e, int entry, const char *mime)
{
    const char *ext=strrchr(e->zip.paths.pool+e->zip.entries[entry].name,'.');
    if (!ext) return 0;
    if (!strcasecmp(mime,"text/css") && !strcasecmp(ext,".css")) return CSS;
    bool common=!strcasecmp(mime,"application/font-sfnt") || !strcasecmp(mime,"application/vnd.ms-opentype");
    if (!strcasecmp(ext,".ttf") && (common || !strcasecmp(mime,"font/ttf")
        || !strcasecmp(mime,"application/x-font-ttf") || !strcasecmp(mime,"application/x-font-truetype"))) return TTF;
    if (!strcasecmp(ext,".otf") && (common || !strcasecmp(mime,"font/otf")
        || !strcasecmp(mime,"application/x-font-otf") || !strcasecmp(mime,"application/x-font-opentype"))) return OTF;
    return 0;
}

static int metadata(Epub *e, const char *tag, const char *attrs, bool close)
{
    Parser *p = &e->p;
    char ref[ZIP_PATH] = {0}, id[128] = {0};
    if (p->kind == CONTAINER) {
        if (!close && !strcmp(tag, "rootfile") && e->package < 0 &&
            attr(attrs, "full-path", ref, sizeof(ref))) e->package = resolve(e, ref, NULL);
        return RD_OK;
    }
    if (p->kind == PACKAGE) {
        if (!strcmp(tag, "title") || !strcmp(tag, "creator")) {
            if (!close) capture(p, !strcmp(tag, "title") ? TITLE : AUTHOR);
            else {
                RdIndex *idx = &e->book->index;
                if (p->text[0]) rd_copy(p->capture == TITLE ? idx->title : idx->author, RD_TITLE, p->text);
                p->capture = NONE;
            }
        } else if (!close && !strcmp(tag,"meta")) {
            if (attr(attrs,"name",id,sizeof(id)) && !strcasecmp(id,"cover") &&
                attr(attrs,"content",ref,sizeof(e->cover_id))) strcpy(e->cover_id,ref);
        } else if (!close && !strcmp(tag,"reference")) {
            if (attr(attrs,"type",id,sizeof(id)) && !strcasecmp(id,"cover")
                && attr(attrs,"href",ref,sizeof(ref))) e->guide=resolve(e,ref,NULL);
        } else if (!close && !strcmp(tag, "item")) {
            if (!attr(attrs, "id", id, sizeof(id)) || !attr(attrs, "href", ref, sizeof(ref))) return RD_FORMAT;
            int entry = resolve(e, ref, NULL);
            int err=names_add(&e->items,e->book,0,id,entry,NULL);
            if (err) return err;
            if (!strcasecmp(id,"cover") || !strcasecmp(id,"cover-image")) e->fallback=entry;
            if (attr(attrs, "properties", id, sizeof(id))) {
                if (strstr(id,"nav")) e->nav=entry;
                if (strstr(id,"cover-image")) e->cover=entry;
            }
            if (attr(attrs,"media-type",id,sizeof(id))) {
                if (strstr(id,"ncx")) e->ncx=entry;
                if (e->media && entry>=0) {
                    if (e->media[entry]) return RD_END;
                    e->media[entry]=media_type(e,entry,id);
                }
            }
        } else if (!close && !strcmp(tag, "itemref")) {
            if (e->cover_only) {
                if (e->first<0 && attr(attrs,"idref",id,sizeof(id))) {
                    const Name *item=names_find(&e->items,0,id);
                    if (item) e->first=item->value;
                }
                return RD_OK;
            }
            if (attr(attrs, "linear", id, sizeof(id)) && !strcasecmp(id, "no")) return RD_OK;
            if (!attr(attrs, "idref", id, sizeof(id))) return RD_FORMAT;
            return add_part(e,id);
        }
    } else if (p->kind == NAV) {
        if (!strcmp(tag, "nav")) {
            p->nav = !close && (!attr(attrs, "epub:type", id, sizeof(id)) || strstr(id, "toc"));
        } else if (p->nav && !strcmp(tag, "a")) {
            if (!close) {
                p->link = attr(attrs, "href", ref, sizeof(ref)) ? resolve(e, ref, p->fragment) : -1;
                capture(p, LABEL);
            } else {
                p->capture = NONE;
                return add_label(e);
            }
        }
    } else if (p->kind == NCX) {
        if (!strcmp(tag, "text")) {
            if (!close) capture(p, LABEL);
            else p->capture = NONE;
        } else if (!close && !strcmp(tag, "content") && attr(attrs, "src", ref, sizeof(ref))) {
            p->link = resolve(e, ref, p->fragment);
            return add_label(e);
        }
    }
    return RD_OK;
}

static bool image_tag(const char *tag)
{
    return !strcmp(tag,"img") || !strcmp(tag,"image") || !strcmp(tag,"object");
}

static int image_entry(Epub *e, const char *attrs)
{
    char ref[ZIP_PATH];
    if (!attr(attrs,"src",ref,sizeof(ref)) && !attr(attrs,"href",ref,sizeof(ref))
        && !attr(attrs,"xlink:href",ref,sizeof(ref)) && !attr(attrs,"data",ref,sizeof(ref))) return -1;
    int entry=resolve(e,ref,NULL);
    return entry==e->p.entry ? -1 : entry;
}

static bool image_candidate(const ZipEntry *item)
{
    return item->size && item->size<=RD_IMAGE_BYTES && !(item->flags&1)
           && (!item->method || item->method==8);
}

static int add_image(Epub *e, int entry, uint32_t at, int background)
{
    rd_book_t *b=e->book;
    if (entry>=0 && b->index.images<RD_IMAGES && image_candidate(e->zip.entries+entry)) {
        const ZipEntry *item=e->zip.entries+entry;
        if (b->index.images==e->image_cap) {
            uint32_t cap=e->image_cap ? e->image_cap*2 : 16;
            RdImage *next=realloc(b->images,cap*sizeof(*next));
            if (!next) return RD_MEMORY;
            b->images=next;
            e->image_cap=cap;
        }
        RdImage *image=b->images+b->index.images++;
        *image=(RdImage){at,(uint16_t)entry,background,item->crc,item->size};
    }
    return RD_OK;
}

static int illustration(Epub *e, const char *attrs, int entry)
{
    char alt[RD_TITLE];
    if (!attr(attrs,"alt",alt,sizeof(alt)) && !attr(attrs,"title",alt,sizeof(alt))) *alt=0;
    const char *prefix = "〔插图〕";
    e->p.newline=true;
    int err=character(e,(uint8_t)prefix[0]);
    if (err) return err;
    err=add_image(e,entry,e->book->index.text_bytes-1,false);
    for (const char *c=prefix+1; *c && !err; ++c) err=character(e,(uint8_t)*c);
    for (const char *c=alt; *c && !err; ++c) err=character(e,(uint8_t)*c);
    e->p.newline=true;
    return err;
}

static int style_element(Epub *e,const char *tag,const char *attrs,bool close,bool empty)
{
    Parser *p=&e->p;
    if (close) {
        bool ended=css_pop(e->css,tag);
        p->hidden=css_hidden(e->css);
        if (ended) p->newline=true;
        return RD_OK;
    }
    char style[768], classes[96], id[64];
    if (!attr(attrs,"style",style,sizeof(style))) *style=0;
    if (*style || !strcmp(tag,"hr")) p->styled=true;
    if (!p->styled) return RD_OK;
    if (!e->css) e->css=css_create(css_url,e);
    if (!e->css) return RD_MEMORY;
    if (!attr(attrs,"class",classes,sizeof(classes))) *classes=0;
    if (!attr(attrs,"id",id,sizeof(id))) *id=0;
    if (!strcmp(tag,"body")) {
        char blank[]="";
        css_push(e->css,p->entry,"html","","",blank);
    }
    bool block=css_push(e->css,p->entry,tag,classes,id,style);
    p->hidden=css_hidden(e->css);
    if (block) p->newline=true;
    int err=RD_OK;
    if (image_tag(tag) && !p->hidden) err=illustration(e,attrs,image_entry(e,attrs));
    if (!strcmp(tag,"hr") && !p->hidden) {
        const char *dash="─";
        while (*dash && !err) err=character(e,(uint8_t)*dash++);
        p->newline=true;
    }
    if (empty || !strcmp(tag,"hr") || !strcmp(tag,"img") || !strcmp(tag,"br")) {
        css_pop(e->css,tag);
        p->hidden=css_hidden(e->css);
    }
    return err;
}

static int style_head(Epub *e,bool close)
{
    if (!close && !e->inline_css) {
        e->inline_css=calloc(16385,1);
        e->inline_bytes=0;
        if (!e->inline_css) return RD_MEMORY;
    } else if (close && e->inline_css) {
        if (!e->css) e->css=css_create(css_url,e);
        if (!e->css) return RD_MEMORY;
        if (e->inline_bytes<16384 && clean_css(e->inline_css) &&
            css_sheet(e->css,e->p.entry,e->inline_css,true)) e->p.styled=true;
        else free(e->inline_css);
        e->inline_css=NULL;
    }
    return RD_OK;
}

static int handle_tag(Epub *e)
{
    Parser *p = &e->p;
    p->tag[p->length] = 0;
    char *tag = p->tag;
    bool empty=p->length && tag[p->length-1]=='/';
    if (*tag == '!' || *tag == '?') return RD_OK;
    bool close = *tag == '/';
    if (close) ++tag;
    char *attrs = tag;
    while (*attrs && !ascii_space((unsigned char)*attrs) && *attrs != '/') {
        *attrs = ascii_lower((unsigned char)*attrs);
        if (*attrs == ':') tag = attrs+1;
        ++attrs;
    }
    if (*attrs) *attrs++ = 0;
    if (p->kind==SHEET) {
        char *value=(char *)e->book->window;
        if (!strcmp(tag,"head")) e->in_head=!close;
        if (close) return RD_OK;
        if (!strcmp(tag,"p") && p->body) e->paragraphs=true;
        if (!strcmp(tag,"style") || !strcmp(tag,"script") || !strcmp(tag,"base") ||
            attr(attrs,"style",value,RD_WINDOW) || attr(attrs,"xml:base",value,RD_WINDOW)) return RD_END;
        if (!strcmp(tag,"body")) p->body=true;
        if (!strcmp(tag,"link")) {
            if (!e->in_head || p->body || p->link || attr(attrs,"disabled",value,RD_WINDOW) ||
                !attr(attrs,"rel",value,RD_WINDOW) || strcasecmp(value,"stylesheet") ||
                (attr(attrs,"media",value,RD_WINDOW) && strcasecmp(value,"all") && strcasecmp(value,"screen")) ||
                !attr(attrs,"href",value,ZIP_PATH) || strpbrk(value,"?#")) return RD_END;
            int entry=resolve(e,value,NULL);
            if (entry<0 || e->media[entry]!=CSS) return RD_END;
            p->link=entry+1;
        }
        return RD_OK;
    }
    if (p->kind==BODY && !strcmp(p->skip,"head") && !strcmp(tag,"style")) return style_head(e,close);
    if (!close && (p->kind==BODY || p->kind==COVER)) {
        if (!strcmp(tag,"link") && !strcmp(p->skip,"head")) {
            char ref[ZIP_PATH];
            if (attr(attrs,"rel",ref,sizeof(ref)) && !strcasecmp(ref,"stylesheet") &&
                attr(attrs,"href",ref,sizeof(ref))) {
                p->sheet=resolve(e,ref,NULL)+1;
                if (p->kind==BODY && e->css && p->sheet) {
                    css_link(e->css,p->sheet-1);
                    p->styled=true;
                }
            }
        }
        if (!strcmp(tag,"body") && p->sheet && !p->skip[0]) {
            char cls[24];
            if (attr(attrs,"class",cls,sizeof(cls))) strcpy(p->backdrop,cls);
        }
    }
    if (p->skip[0]) {
        if (close && !strcmp(tag, p->skip)) *p->skip = 0;
        return RD_OK;
    }
    if (!close && (!strcmp(tag, "script") || !strcmp(tag, "style") ||
        (!strcmp(tag, "head") && (p->kind==BODY || p->kind==COVER)))) {
        rd_copy(p->skip, sizeof(p->skip), tag);
        return RD_OK;
    }
    if (p->kind==COVER) {
        if (!close && image_tag(tag) && e->cover<0) e->cover=image_entry(e,attrs);
        return RD_OK;
    }
    if (p->kind != BODY) return metadata(e, tag, attrs, close);
    if (!strcmp(tag, "body")) p->body = !close;
    if (!p->body) return RD_OK;
    if (p->styled || (!close && ((*attrs && strstr(attrs,"style")) || !strcmp(tag,"hr")))) {
        int err=style_element(e,tag,attrs,close,empty);
        if (err || p->hidden || (p->styled && image_tag(tag))) return err;
    }
    if (!strcmp(tag,"a")) {
        int err=hyperlink(e,attrs,close,empty);
        if (err) return err;
    }
    char id[ZIP_PATH];
    if (!close && *attrs && (attr(attrs,"id",id,sizeof(id)) || attr(attrs,"xml:id",id,sizeof(id)))) {
        int err=named_anchor(e,id);
        if (err) return err;
    }
    if (!close && image_tag(tag)) return illustration(e,attrs,image_entry(e,attrs));
    if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && !tag[2]) {
        p->newline = true;
        if (!close && !p->heading) capture(p, HEADING);
        if (close && p->capture == HEADING) {
            uint32_t count = e->book->index.chapters;
            if (p->text[0] && count && !lookup_label(e, ""))
                rd_copy(e->book->chapters[count-1].title, RD_TITLE, p->text);
            p->capture = NONE;
            p->heading = true;
        }
    } else if (!strcmp(tag, "p") || !strcmp(tag, "br") || !strcmp(tag, "div") ||
               !strcmp(tag, "li") || !strcmp(tag, "tr") || !strcmp(tag, "hr") ||
               !strcmp(tag, "section") || !strcmp(tag, "blockquote")) p->newline = true;
    return RD_OK;
}

static int feed(void *ctx, const uint8_t *data, size_t n)
{
    Epub *e = ctx;
    Parser *p = &e->p;
    for (size_t i = 0; i < n; ++i) {
        uint8_t c = data[i];
        if (!c) return RD_FORMAT;
        if (p->in_tag) {
            if (p->comment) {
                if (c == '>' && p->length >= 2) p->comment = p->in_tag = false;
                p->length = c == '-' ? p->length + 1 : 0;
                continue;
            }
            if (c == '>' && !p->quote) {
                int err = handle_tag(e);
                if (err) return err;
                p->in_tag = false;
                continue;
            }
            if (c == '"' || c == 39) {
                if (!p->quote) p->quote = c;
                else if (p->quote == c) p->quote = 0;
            }
            if (p->length >= sizeof(p->tag)-1) return RD_LIMIT;
            p->tag[p->length++] = c;
            if (p->length == 3 && !memcmp(p->tag, "!--", 3)) {
                p->comment = true;
                p->length = 0;
            }
            continue;
        }
        if (p->entity) {
            if (c == ';') {
                char bytes[4];
                p->code[p->entity_len] = 0;
                size_t k = entity(p->code, bytes);
                p->entity = false;
                for (size_t j = 0; j < k; ++j) {
                    int err = character(e, bytes[j]);
                    if (err) return err;
                }
                continue;
            }
            if ((ascii_alpha(c) || ascii_digit(c) || c == '#') && p->entity_len < sizeof(p->code)-1) {
                p->code[p->entity_len++] = c;
                continue;
            }
            p->entity = false;
            int err = character(e, '&');
            for (size_t j = 0; j < p->entity_len && !err; ++j) err = character(e, p->code[j]);
            if (err) return err;
        }
        if (c == '<') {
            p->in_tag = true;
            p->length = 0;
        } else if (c == '&') {
            p->entity = true;
            p->entity_len = 0;
        } else if (c>' ' && p->kind==BODY && p->body && !p->hidden && !p->capture && !p->skip[0] &&
                   !p->pending[0] && !p->space && !p->newline) {
            // Copy ordinary UTF-8 runs without visiting the XML state
            // machine once per byte. Stop before all semantic delimiters.
            size_t count=1, room=RD_WINDOW-e->buffered;
            if (room>n-i) room=n-i;
            while (count<room && data[i+count]>' ' && data[i+count]!='<' && data[i+count]!='&') ++count;
            if (count>RD_MAX_BYTES-e->book->index.text_bytes) return RD_LIMIT;
            if (p->anchors || p->active) link_position(e);
            memcpy(e->book->window+e->buffered,data+i,count);
            e->book->index.text_bytes+=count;
            e->buffered+=count;
            i+=count-1;
            if (e->buffered==RD_WINDOW) {
                int err=flush(e);
                if (err) return err;
            }
        } else {
            int err = character(e, c);
            if (err) return err;
        }
    }
    return RD_OK;
}

static int background(Epub *e);

static int parse(Epub *e, int entry, Document kind)
{
    if (entry < 0) return RD_FORMAT;
    if (e->media && e->zip.entries[entry].size>(kind==SHEET ? 16u*1024*1024-e->zip.expanded : 1024u*1024))
        return RD_LIMIT;
    memset(&e->p, 0, sizeof(e->p));
    e->p.kind = kind;
    e->p.entry = entry;
    if (kind == BODY) {
        int err=anchor(e,"");
        if (err) return err;
        css_begin(e->css);
        free(e->inline_css);
        e->inline_css=NULL;
        const char *label = lookup_label(e, "");
        const char *path = e->zip.paths.pool + e->zip.entries[entry].name;
        const char *ext=strrchr(path,'.');
        if (ext && !strcasecmp(ext,".svg")) e->p.body=true;
        const char *slash = strrchr(path, '/');
        rd_copy(e->p.pending, RD_TITLE, label ? label : slash ? slash+1 : path);
    }
    uint32_t start=e->book->index.text_bytes, images=e->book->index.images;
    int err = zip_read(&e->zip, entry, feed, e);
    if (err || e->p.in_tag) return err ? err : RD_FORMAT;
    // Wait for the XHTML stream to finish before reusing its ZIP workspace.
    if (*e->p.backdrop && images==e->book->index.images && (kind==BODY || e->cover<0)) {
        int image=background(e);
        if (kind==COVER) e->cover=image;
        else if (image>=0) {
            if (start<e->book->index.text_bytes) return add_image(e,image,start+(start!=0),true);
            e->p.body=true;
            e->p.styled=false;
            return illustration(e,"",image);
        }
    }
    return RD_OK;
}

static int read_package(Epub *e, bool fonts)
{
    e->package = e->nav = e->ncx = -1;
    e->cover = e->guide = e->fallback = e->first = e->cover_meta = -1;
    e->zip.owner=e->book;
    int err = zip_open(&e->zip, e->book->file, e->book->index.size);
    if (err) return err;
    if (fonts) {
        e->media=calloc(e->zip.count,1);
        if (!e->media) return RD_MEMORY;
    }
    err = parse(e, zip_lookup(&e->zip, "META-INF/container.xml"), CONTAINER);
    if (!err) err = parse(e, e->package, PACKAGE);
    if (!err && e->cover_only && *e->cover_id) {
        const Name *item=names_find(&e->items,0,e->cover_id);
        e->cover_meta=item ? item->value : resolve(e,e->cover_id,NULL);
    }
    // Once the spine and cover are resolved, OPF IDs are no longer needed.
    names_free(&e->items);
    return err;
}

static const char *extension(Epub *e, int entry)
{
    const char *name=e->zip.paths.pool+e->zip.entries[entry].name;
    const char *ext=strrchr(name,'.');
    return ext ? ext : "";
}

// XHTML may point to an SVG which in turn references a bitmap. Do not
// recurse into an active inflater. Bound both depth and optional work.
static int unwrap(Epub *e, int entry, bool first_page)
{
    for (unsigned depth=0;entry>=0 && depth<3;++depth) {
        const char *ext=extension(e,entry);
        if (strcasecmp(ext,".svg") && strcasecmp(ext,".xhtml") &&
            strcasecmp(ext,".html") && strcasecmp(ext,".htm")) return entry;
        uint32_t size=e->zip.entries[entry].size;
        if (size>1024*1024 || e->wrapper_bytes+size>8*1024*1024) return -1;
        e->wrapper_bytes+=size;
        e->cover=-1;
        if (parse(e,entry,COVER) || (first_page && e->p.captured>96)) return -1;
        entry=e->cover;
    }
    return -1;
}

static int inline_svg(Epub *e)
{
    rd_book_t *b=e->book;
    int previous=-1, resolved=-1;
    for (uint32_t i=0;i<b->index.images;++i) {
        RdImage *image=b->images+i;
        int entry=image->entry;
        if (strcasecmp(extension(e,entry),".svg")) continue;
        if (entry!=previous) {
            previous=entry;
            resolved=unwrap(e,entry,false);
            if (rd_cancelled(b)) return RD_CANCEL;
        }
        if (resolved>=0 && image_candidate(e->zip.entries+resolved)) {
            const ZipEntry *item=e->zip.entries+resolved;
            *image=(RdImage){image->at,(uint16_t)resolved,image->background,item->crc,item->size};
        }
    }
    return RD_OK;
}

// Large books retain their bounded ZIP directory, not a full converted
// copy. Each spine item has a fixed weight for seeking, based on its
// declared, uncompressed length. Actual byte offsets are local to an item.
static int lazy_index(Epub *e)
{
    rd_book_t *b=e->book;
    if (b->index.size<RD_DEFER_BYTES || e->part_count<12 || e->zip.count>8192) return RD_END;
    uint32_t total=0;
    for (uint32_t i=0;i<e->part_count;++i) {
        const ZipEntry *item=e->zip.entries+e->spine[i];
        if (item->size>512*1024 || !item->size) return RD_END;
        if (item->size>RD_MAX_BYTES-e->zip.expanded-total) return RD_LIMIT;
        total+=item->size;
    }
    // Repeated anchors within a document require full subchapter indexing.
    const char **titles=calloc(e->zip.count,sizeof(*titles));
    if (!titles) return RD_MEMORY;
    for (uint32_t i=0;i<e->labels.capacity;++i) {
        const Name *s=e->labels.slots+i;
        if (!s->offset) continue;
        if (titles[s->scope]) {
            free(titles);
            return RD_END;
        }
        const char *fragment=e->labels.pool+s->offset-1;
        titles[s->scope]=fragment+strlen(fragment)+1;
    }
    b->chapters=calloc(e->part_count,sizeof(*b->chapters));
    if (!b->chapters) {
        free(titles);
        return RD_MEMORY;
    }
    for (uint32_t i=0;i<e->part_count;++i) {
        uint32_t entry=e->spine[i];
        const ZipEntry *item=e->zip.entries+entry;
        const char *name=e->zip.paths.pool+item->name;
        const char *slash=strrchr(name,'/');
        RdChapter *c=b->chapters+i;
        c->start=b->index.text_bytes;
        c->length=item->size;
        rd_copy(c->title,RD_TITLE,titles[entry] ? titles[entry] : slash ? slash+1 : name);
        b->index.text_bytes+=item->size;
    }
    free(titles);
    names_free(&e->labels);
    b->index.chapters=e->part_count;
    b->lazy=e;
    return RD_OK;
}

int rd_epub_part(rd_book_t *b, uint32_t chapter)
{
    Epub *e=b->lazy;
    if (!e || (b->section && b->section_id==chapter)) return RD_OK;
    if (chapter>=e->part_count) return RD_RANGE;
    uint32_t entry=e->spine[chapter];
    // Decode transactionally so a corrupt next chapter leaves the previous
    // chapter, its illustrations and the current reading anchor intact.
    rd_book_t *part=calloc(1,sizeof(*part));
    if (!part) return RD_MEMORY;
    e->partial_cap=2*e->zip.entries[entry].size+64;
    e->partial=malloc(e->partial_cap);
    e->book=part;
    e->buffered=e->image_cap=e->wrapper_bytes=0;
    uint32_t expanded=e->zip.expanded;
    int err=e->partial ? parse(e,entry,BODY) : RD_MEMORY;
    if (!err) err=flush(e);
    if (!err) err=inline_svg(e);
    if (!err && rd_cancelled(b)) err=RD_CANCEL;
    if (!err) {
        RdChapter *c=b->chapters+chapter;
        if (!part->index.text_bytes) {
            size_t n=strlen(c->title);
            if (n>e->partial_cap) n=e->partial_cap;
            memcpy(e->partial,c->title,n);
            part->index.text_bytes=n;
        }
        const char *name=e->zip.paths.pool+e->zip.entries[entry].name;
        const char *slash=strrchr(name,'/');
        if (part->index.chapters && !strcmp(c->title,slash ? slash+1 : name))
            rd_copy(c->title,RD_TITLE,part->chapters[0].title);
        c->length=part->index.text_bytes;
        for (uint32_t i=0;i<part->index.images;++i) part->images[i].at+=c->start;
        for (uint32_t i=0;i<part->block_count;++i) part->blocks[i].at+=c->start;
        free(b->blocks);
        b->blocks=part->blocks;
        b->block_count=part->block_count;
        rd_links_free(b);
        b->links=part->links;
        free(b->section);
        free(b->images);
        b->section=e->partial;
        b->section_id=chapter;
        b->index.images=part->index.images;
        b->images=part->images;
    } else {
        free(e->partial);
        rd_links_free(part);
        free(part->images);
        free(part->blocks);
    }
    free(part->chapters);
    free(part);
    e->book=b;
    e->partial=NULL;
    e->zip.expanded=expanded;
    return err;
}

void rd_epub_place(rd_book_t *b)
{
    if (!b->lazy) {
        rd_illustration(b);
        return;
    }
    Zip *z=&b->lazy->zip;
    uint32_t expanded=z->expanded;
    rd_place_page(b,z);
    z->expanded=expanded;
}

static int stylesheets(Epub *e);

static int extract(Epub *e, const char *dst)
{
    int err=read_package(e,false);
    if (!err && e->nav >= 0) err = parse(e, e->nav, NAV);
    if (!err && !e->labels.count && e->ncx >= 0) err = parse(e, e->ncx, NCX);
    if (err) return err;
    if (!e->part_count) return RD_FORMAT;
    err=stylesheets(e);
    if (err) return err;
    int lazy=lazy_index(e);
    if (lazy!=RD_END) return lazy;
    e->text = fopen(dst, "wb");
    if (!e->text) return RD_IO;
    for (uint32_t i = 0; i < e->part_count && !err; ++i) err = parse(e, e->spine[i], BODY);
    if (!err) err = flush(e);
    if (!err) err = inline_svg(e);
    if (fclose(e->text)) return RD_IO;
    if (err) return err;
    if (!e->book->index.text_bytes) return RD_FORMAT;
    fclose(e->book->file);
    e->book->file = fopen(dst, "rb");
    finalize_links(e->book);
    e->book->index.converted = 1;
    return e->book->file ? RD_OK : RD_IO;
}

static void release(Epub *e)
{
    css_free(e->css);
    free(e->inline_css);
    zip_free(&e->zip);
    names_free(&e->labels);
    free(e->spine);
    free(e->media);
    free(e);
}

void rd_epub_free(rd_book_t *b)
{
    rd_links_free(b);
    if (b->lazy) release(b->lazy);
    free(b->section);
}

int rd_epub(rd_book_t *b, const char *dst)
{
    Epub *e = calloc(1, sizeof(*e));
    if (!e) return RD_MEMORY;
    e->book = b;
    int err = extract(e, dst);
    if (!b->lazy) release(e);
    return err;
}

static int find_cover(Epub *e, const char *dir, char out[RD_PATH])
{
    int named=-1;
    for (uint32_t i=0;i<e->zip.count;++i) {
        const char *path=e->zip.paths.pool+e->zip.entries[i].name;
        const char *slash=strrchr(path,'/');
        const char *name=slash ? slash+1 : path;
        if (!strcasecmp(name,"cover.jpg") || !strcasecmp(name,"cover.jpeg") ||
            !strcasecmp(name,"cover.png") || !strcasecmp(name,"cover.xhtml") ||
            !strcasecmp(name,"titlepage.xhtml")) {
            named=i;
            break;
        }
    }
    int candidates[]={e->cover,e->cover_meta,e->guide,e->fallback,named,e->first};
    for (size_t i=0;i<sizeof(candidates)/sizeof(*candidates);++i) {
        int entry=candidates[i];
        for (size_t j=0;j<i;++j) if (entry==candidates[j]) entry=-1;
        if (entry<0) continue;
        entry=unwrap(e,entry,i==sizeof(candidates)/sizeof(*candidates)-1);
        int err=zip_image(&e->zip,entry,dir,out,NULL,NULL);
        if (err!=RD_END && err!=RD_FORMAT && err!=RD_LIMIT) return err;
    }
    return RD_END;
}

// Font selection is intentionally narrow. A linked sheet must specify a
// regular face for body text. Unclear cascade or unsupported syntax opts out.
static char *trim(char *s)
{
    while (ascii_space((unsigned char)*s)) ++s;
    char *end=s+strlen(s);
    while (end>s && ascii_space((unsigned char)end[-1])) *--end=0;
    return s;
}

static char *unquote(char *s)
{
    s=trim(s);
    if (*s==39 || *s=='"') {
        char *last=s+strlen(s)-1;
        if (last==s || *last!=*s) return NULL;
        *last=0;
        ++s;
    }
    return *s && !strpbrk(s,"'\"!(){};,") ? s : NULL;
}

static int font_source(Epub *e, char *value)
{
    if (!value || strncasecmp(value,"url(",4)) return -1;
    char *end=strchr(value+4,')');
    if (!end) return -1;
    *end++=0;
    char *ref=unquote(value+4);
    if (!ref || strlen(ref)>=ZIP_PATH || strpbrk(ref,"?#")) return -1;
    int i=resolve(e,ref,NULL);
    if (i<0 || e->media[i]<TTF) return -1;
    end=trim(end);
    if (*end) {
        if (strncasecmp(end,"format(",7) || end[strlen(end)-1]!=')') return -1;
        end[strlen(end)-1]=0;
        char *name=unquote(end+7);
        if (!name || strcasecmp(name,e->media[i]==TTF ? "truetype" : "opentype")) return -1;
    }
    return i;
}

static char *clean_css(char *css)
{
    if (!strncmp(css,"\xef\xbb\xbf",3)) css+=3;
    for (char *p=css; (p=strstr(p,"/*")); ) {
        char *end=strstr(p+2,"*/");
        if (!end) return NULL;
        memset(p,' ',end+2-p);
        p=end+2;
    }
    if (strchr(css,92)) return NULL;
    return css;
}

static int select_font(Epub *e, char *css)
{
    char *names[16], *body=NULL;
    int entries[16], n=0;
    css=clean_css(css);
    if (!css) return -1;
    while (*css) {
        while (ascii_space((unsigned char)*css)) ++css;
        if (!*css) break;
        char *rule=strchr(css,'{');
        if (!rule) return -1;
        *rule++=0;
        char *selector=trim(css);
        css=strchr(rule,'}');
        if (!css) return -1;
        *css++=0;
        bool face=!strcasecmp(selector,"@font-face");
        bool main=!strcasecmp(selector,"body") || (e->paragraphs && !strcasecmp(selector,"p"));
        if (!*selector || (!face && strpbrk(selector,"@;}")) || strchr(rule,'{')) return -1;
        char *family=NULL, *src=NULL;
        while (*rule) {
            char *next=strchr(rule,';');
            if (next) *next++=0;
            else next=rule+strlen(rule);
            char *key=trim(rule);
            rule=next;
            if (!*key) continue;
            char *val=strchr(key,':');
            if (!val) return -1;
            *val++=0;
            val=trim(val);
            key=trim(key);
            if (!strcasecmp(key,"font-family")) {
                char *comma=strchr(val,',');
                if (comma && !face) {
                    *comma++=0;
                    comma=trim(comma);
                    if (strcasecmp(comma,"serif") && strcasecmp(comma,"sans-serif")) return -1;
                }
                if (family || !(family=unquote(val))) return -1;
            } else if (face && !strcasecmp(key,"src")) {
                if (src) return -1;
                src=val;
            } else if ((face || main) && (!strcasecmp(key,"font-style") || !strcasecmp(key,"font-weight"))) {
                if (strcasecmp(val,"normal") && (strcasecmp(key,"font-weight") || strcmp(val,"400"))) return -1;
            } else if (face || !strcasecmp(key,"font")) return -1;
        }
        if (face) {
            if (n==16 || !family || (entries[n]=font_source(e,src))<0) return -1;
            names[n++]=family;
        } else if (family && main) {
            if (body && strcasecmp(body,family)) return -1;
            body=family;
        } else if (family && strcasecmp(selector,"h1") && strcasecmp(selector,"h2")) return -1;
    }
    int selected=-1;
    for (int i=0; body && i<n; ++i) {
        if (strcasecmp(body,names[i])) continue;
        if (selected>=0) return -1;
        selected=entries[i];
    }
    return selected;
}

enum { SHEET_BYTES=65536, FONT_BYTES=8*1024*1024 };
typedef struct {
    FILE *file;
    uint32_t total, crc, sum;
    char data[SHEET_BYTES+1];
} FontStream;

static int collect_font(void *ctx, const uint8_t *p, size_t n)
{
    FontStream *s=ctx;
    if (s->file && fwrite(p,1,n,s->file)!=n) return RD_IO;
    if (s->total<SHEET_BYTES) {
        size_t left=SHEET_BYTES-s->total;
        memcpy(s->data+s->total,p,n<left ? n : left);
    }
    s->crc=rd_crc(s->crc,p,n);
    for (size_t i=0; i<n; ++i) s->sum+=(uint32_t)p[i]<<(24-8*((s->total+i)%4));
    s->total+=n;
    return RD_OK;
}

// Parse bounded local sheets once, before the XHTML stream borrows the ZIP
// inflater. Rules only apply when the current document links that sheet.
static int stylesheets(Epub *e)
{
    unsigned budget=128*1024, count=0;
    for (uint32_t i=0;i<e->zip.count && count<12;++i) {
        uint32_t size=e->zip.entries[i].size;
        if (!size || size>budget || size>SHEET_BYTES || strcasecmp(extension(e,i),".css")) continue;
        if (!e->css) e->css=css_create(css_url,e);
        if (!e->css) return RD_MEMORY;
        FontStream *s=calloc(1,sizeof(*s));
        if (!s) return RD_MEMORY;
        int err=zip_read(&e->zip,i,collect_font,s);
        if (!err && !memchr(s->data,0,s->total)) {
            char *start=clean_css(s->data);
            char *copy=start ? malloc(strlen(start)+1) : NULL;
            if (start && !copy) {
                free(s);
                return RD_MEMORY;
            }
            if (copy) {
                strcpy(copy,start);
                if (!css_sheet(e->css,i,copy,false)) free(copy);
            }
        }
        free(s);
        if (err==RD_CANCEL || err==RD_IO) return err;
        budget-=size;
        ++count;
    }
    return RD_OK;
}

// Only direct full-page body rules qualify. A button, watermark, remote
// URI or unsupported cascade cannot select an illustration.
static int backdrop_url(Epub *e, char *css)
{
    for (css=clean_css(css);css && *css;) {
        char *rule=strchr(css,'{');
        if (!rule) break;
        *rule++=0;
        char *selector=trim(css);
        css=strchr(rule,'}');
        if (!css) break;
        *css++=0;
        if (strchr(rule,'{')) break;
        if (strncmp(selector,"body.",5) || strcmp(selector+5,e->p.backdrop)) continue;
        while (*rule) {
            char *decl=rule, *next=strchr(rule,';');
            if (next) *next++=0;
            rule=next ? next : rule+strlen(rule);
            char *value=strchr(decl,':');
            if (!value) continue;
            *value++=0;
            if (strcasecmp(trim(decl),"background-image")) continue;
            value=trim(value);
            if (strncasecmp(value,"url(",4) || value[strlen(value)-1]!=')') return -1;
            value[strlen(value)-1]=0;
            char *ref=unquote(value+4);
            return ref && strlen(ref)<ZIP_PATH ? resolve(e,ref,NULL) : -1;
        }
    }
    return -1;
}

static int background(Epub *e)
{
    int sheet=e->p.sheet-1, result=-1;
    if (sheet<0 || (uint32_t)sheet>=e->zip.count) return -1;
    uint32_t size=e->zip.entries[sheet].size;
    if (size>SHEET_BYTES || e->wrapper_bytes+size>8*1024*1024) return -1;
    e->wrapper_bytes+=size;
    FontStream *s=calloc(1,sizeof(*s));
    if (!s) return -1;
    if (!zip_read(&e->zip,sheet,collect_font,s) && !memchr(s->data,0,s->total)) {
        int entry=e->p.entry;
        e->p.entry=sheet;
        result=backdrop_url(e,s->data);
        e->p.entry=entry;
    }
    free(s);
    return result;
}

static bool valid_sfnt(const FontStream *s, bool otf)
{
    const uint8_t *p=(const uint8_t *)s->data;
    if (s->sum!=0xb1b0afba || rd_be32(p)!=(otf ? 0x4f54544fu : 0x10000u)) return false;
    uint32_t n=rd_be32(p+4)>>16, required=0;
    if (n>128 || 12+n*16>s->total) return false;
    const char *tags[]={"head","cmap","maxp","hhea","hmtx",otf?"CFF ":"glyf","loca"};
    for (uint32_t i=0; i<n; ++i) {
        const uint8_t *t=p+12+i*16;
        uint32_t at=rd_be32(t+8), length=rd_be32(t+12);
        if (at<12+n*16 || at%4 || at>s->total || !length || length>s->total-at) return false;
        for (uint32_t j=0; j<i; ++j) {
            const uint8_t *prev=p+12+j*16;
            uint32_t start=rd_be32(prev+8);
            if (!memcmp(t,prev,4) || (start<at+length && at<start+rd_be32(prev+12))) return false;
        }
        if (otf && !memcmp(t,"CFF2",4)) required|=32;
        for (unsigned k=0; k<7; ++k) if (!memcmp(t,tags[k],4)) required|=1u<<k;
    }
    return (required & 63)==63 && (otf || (required & 64));
}

static int cache_font(Epub *e, int i, FontStream *s, const char *base, char *out)
{
    const ZipEntry *item=e->zip.entries+i;
    if (item->size<128 || item->size>FONT_BYTES) return RD_LIMIT;
    bool otf=e->media[i]==OTF;
    char target[RD_PATH], part[RD_PATH+8];
    if (snprintf(target,sizeof(target),"%s.%s",base,otf?"otf":"ttf")>=RD_PATH) return RD_RANGE;
    FILE *f=fopen(target,"rb");
    s->sum=s->crc=s->total=0;
    if (f) {
        size_t n;
        while (s->total<=item->size && !rd_cancelled(e->book) &&
            (n=fread(e->book->window,1,RD_WINDOW,f))) collect_font(s,e->book->window,n);
        fclose(f);
        if (rd_cancelled(e->book)) return RD_CANCEL;
        if (s->total==item->size && s->crc==item->crc && valid_sfnt(s,otf)) {
            strcpy(out,target);
            return RD_OK;
        }
    }
    snprintf(part,sizeof(part),"%s.part",target);
    s->sum=s->crc=s->total=0;
    s->file=fopen(part,"wb");
    if (!s->file) return RD_IO;
    int err=zip_read(&e->zip,i,collect_font,s);
    if (fclose(s->file)) err=RD_IO;
    if (!err && !valid_sfnt(s,otf)) err=RD_FORMAT;
    if (!err && remove(target) && errno!=ENOENT) err=RD_IO;
    if (!err && rename(part,target)) err=RD_IO;
    if (err) remove(part);
    else strcpy(out,target);
    return err;
}

static int discover_font(Epub *e, const char *base, char *out)
{
    if (zip_lookup(&e->zip,"META-INF/encryption.xml")>=0 || !e->part_count) return RD_END;
    int css=-1;
    for (uint32_t i=0; i<e->part_count; ++i) {
        e->in_head=false;
        int err=parse(e,e->spine[i],SHEET);
        if (err) return err;
        if (!e->p.body || !e->p.link || (i && e->p.link!=css+1)) return RD_END;
        css=e->p.link-1;
    }
    if (e->zip.entries[css].size>SHEET_BYTES) return RD_LIMIT;
    FontStream *s=calloc(1,sizeof(*s));
    if (!s) return RD_MEMORY;
    int err=zip_read(&e->zip,css,collect_font,s);
    if (!err) {
        e->p.entry=css;
        int i=memchr(s->data,0,s->total) ? -1 : select_font(e,s->data);
        err=i<0 ? RD_END : cache_font(e,i,s,base,out);
    }
    free(s);
    return err;
}

// Resource discovery uses an independent stream and text window, so a
// font lookup cannot invalidate the current page or its read position.
static int read_asset(const char *path, uint32_t size, const char *base, char *out,
                      bool font, bool (*cancel)(void *), void *ctx)
{
    Epub *e=calloc(1,sizeof(*e));
    if (!e) return RD_MEMORY;
    rd_book_t *book=calloc(1,sizeof(*book));
    int err=RD_MEMORY;
    if (book) {
        e->book=book;
        e->cover_only=!font;
        book->cancel=cancel;
        book->cancel_ctx=ctx;
        book->index.size=size;
        book->file=fopen(path,"rb");
        err=book->file ? read_package(e,font) : RD_IO;
        if (!err) err=font ? discover_font(e,base,out) : find_cover(e,base,out);
        if (book->file) fclose(book->file);
        free(book);
    }
    release(e);
    return err;
}

int rd_epub_cover(const char *path, const char *dir, char out[RD_PATH])
{
    if (!out) return RD_RANGE;
    *out=0;
    if (!path || !dir || !*dir || strlen(path)>=RD_PATH || strlen(dir)>=RD_PATH-56
        || strstr(path,"/../") || !strncmp(path,"../",3) || strchr(path,92)) return RD_RANGE;
    struct stat st;
    if (stat(path,&st)) return RD_IO;
    if (st.st_size<=0 || st.st_size>RD_MAX_BYTES) return RD_LIMIT;
    if (mkdir(dir,0755) && errno!=EEXIST) return RD_IO;
    return read_asset(path,st.st_size,dir,out,false,NULL,NULL);
}

static bool epub_path(const rd_book_t *b)
{
    const char *ext=b ? strrchr(b->path,'.') : NULL;
    return ext && !strcasecmp(ext,".epub");
}

bool rd_use_embedded_font(const rd_book_t *b)
{
    return epub_path(b) && b->state.recent.embedded_font==1;
}

int rd_set_embedded_font(rd_book_t *b, bool enable)
{
    if (!epub_path(b)) return RD_RANGE;
    if (rd_use_embedded_font(b)!=enable) {
        b->state.recent.embedded_font=enable;
        b->dirty=true;
    }
    return RD_OK;
}

int rd_epub_font_cancellable(rd_book_t *b, char out[RD_PATH], bool (*cancel)(void *), void *ctx)
{
    if (!out) return RD_RANGE;
    *out=0;
    if (!rd_use_embedded_font(b)) return RD_END;
    while (rd_fingerprint_pending(b)) {
        if (cancel && cancel(ctx)) return RD_CANCEL;
        if (rd_fingerprint_step(b,4)<0) return RD_IO;
    }
    if (b->hash_failed || !*b->base) return RD_IO;
    return read_asset(b->path,b->index.size,b->base,out,true,cancel,ctx);
}

int rd_epub_font(rd_book_t *b, char out[RD_PATH])
{
    return rd_epub_font_cancellable(b,out,NULL,NULL);
}
