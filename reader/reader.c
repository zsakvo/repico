#include "css.h"
#include <errno.h>
#include <inttypes.h>
#include <strings.h>
#include <sys/stat.h>
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#elif defined(__ARM_FEATURE_CRC32) && defined(__aarch64__)
#include <arm_acle.h>
#endif

enum { INDEX_VERSION=0x58495406, EPUB_VERSION=0x5849540b, RECORD_VERSION=0x44525201 };

uint32_t rd_crc(uint32_t crc, const void *p, size_t n)
{
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(crc, p, n);
#elif defined(__ARM_FEATURE_CRC32) && defined(__aarch64__)
    crc = ~crc;
    const uint8_t *s = p;
    while (n >= 8) {
        uint64_t word;
        memcpy(&word, s, sizeof(word));
        crc = __crc32d(crc, word);
        s += 8;
        n -= 8;
    }
    while (n--) crc = __crc32b(crc,*s++);
    return ~crc;
#else
    static const uint32_t nibble[] = {
        0, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
        0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
        0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    const uint8_t *s = p;
    crc = ~crc;
    while (n--) {
        crc ^= *s++;
        crc = (crc >> 4) ^ nibble[crc & 15];
        crc = (crc >> 4) ^ nibble[crc & 15];
    }
    return ~crc;
#endif
}

// The path uses bytewise FNV-1a. For content, mix four independent lanes of
// 64-bit words per fixed 16 KiB chunk. Neither checksum authenticates files.
static uint64_t digest_bytes(uint64_t h, const uint8_t *p, size_t n)
{
    while (n--) h = (h ^ *p++) * UINT64_C(1099511628211);
    return h;
}

uint64_t rd_digest_block(uint64_t h, const uint8_t *p, size_t n)
{
    const uint64_t prime = UINT64_C(0x9e3779b185ebca87);
    uint64_t lanes[4] = {h, h+prime, h-prime, ~h};
    while (n >= sizeof(lanes)) {
        uint64_t words[4];
        memcpy(words, p, sizeof(words));
        for (unsigned i=0; i<4; ++i) {
            uint64_t x = lanes[i] ^ words[i];
            lanes[i] = ((x << 29) | (x >> 35)) * prime;
        }
        n -= sizeof(words);
        p += sizeof(words);
    }
    for (unsigned i=0; i<4; ++i) h = (h ^ lanes[i]) * prime;
    return digest_bytes(h,p,n);
}

int rd_file_size(FILE *f, uint32_t *size)
{
    if (fseek(f,0,SEEK_END)) return RD_IO;
    long length=ftell(f);
    if (length<0 || fseek(f,0,SEEK_SET)) return RD_IO;
    if (!length) return RD_FORMAT;
    if (length>RD_MAX_BYTES) return RD_LIMIT;
    *size=(uint32_t)length;
    return RD_OK;
}

static int hash_chunk(FILE *file, uint8_t *buffer, uint32_t *remaining,
                      uint32_t *crc, uint64_t *digest)
{
    size_t n=*remaining>RD_WINDOW ? RD_WINDOW : *remaining;
    if (fread(buffer,1,n,file)!=n) return RD_IO;
    *crc=rd_crc(*crc,buffer,n);
    if (digest) *digest=rd_digest_block(*digest,buffer,n);
    *remaining-=n;
    return RD_OK;
}

static int fingerprint(FILE *f, rd_book_t *b, uint32_t *bytes, uint32_t *sum, uint64_t *digest)
{
    int err=rd_file_size(f,bytes);
    if (err) return err;
    *sum=0;
    if (digest) *digest=UINT64_C(14695981039346656037);
    uint32_t remaining=*bytes;
    while (remaining) {
        if (rd_cancelled(b)) return RD_CANCEL;
        err=hash_chunk(f,b->window,&remaining,sum,digest);
        if (err) return err;
    }
    return fseek(f,0,SEEK_SET) ? RD_IO : RD_OK;
}

struct RdVerifier {
    FILE *file;
    uint32_t remaining, crc, expected_crc;
    uint64_t digest, expected_digest;
    uint8_t buffer[RD_WINDOW];
};

void rd_verify_free(RdVerifier *v)
{
    if (!v) return;
    if (v->file) fclose(v->file);
    free(v);
}

int rd_verify_begin(RdVerifier **out, const RdHistory *entry)
{
    if (!out) return RD_RANGE;
    *out=NULL;
    if (!entry || !entry->path[0] || entry->path[RD_PATH-1]) return RD_RANGE;
    RdVerifier *v=calloc(1,sizeof(*v));
    if (!v) return RD_MEMORY;
    v->file=fopen(entry->path,"rb");
    int err=v->file ? rd_file_size(v->file,&v->remaining) : RD_IO;
    if (err || v->remaining!=entry->size) {
        rd_verify_free(v);
        return err ? err : RD_FORMAT;
    }
    v->digest=UINT64_C(14695981039346656037);
    v->expected_crc=entry->checksum;
    v->expected_digest=entry->digest;
    *out=v;
    return RD_OK;
}

static int advance_hash(RdVerifier *v, unsigned blocks)
{
    if (!v || !blocks) return RD_RANGE;
    while (v->remaining && blocks--) {
        int err=hash_chunk(v->file,v->buffer,&v->remaining,&v->crc,&v->digest);
        if (err) return err;
    }
    return v->remaining ? RD_END : RD_OK;
}

int rd_verify_step(RdVerifier *v, unsigned blocks)
{
    int err=advance_hash(v,blocks);
    if (err) return err;
    return v->crc==v->expected_crc && v->digest==v->expected_digest ? RD_OK : RD_FORMAT;
}

bool rd_matches(const char *path, const RdHistory *h)
{
    if (!path || !h || h->path[RD_PATH-1] || strcmp(path,h->path)) return false;
    RdVerifier *v;
    if (rd_verify_begin(&v,h)) return false;
    int err=rd_verify_step(v,RD_MAX_BYTES/RD_WINDOW);
    rd_verify_free(v);
    return err==RD_OK;
}

const RdPage *rd_page(const rd_book_t *b) { return b ? &b->page : NULL; }
const RdStyle *rd_style(const rd_book_t *b) { return b ? &b->state.style : NULL; }
const RdChapter *rd_chapter(const rd_book_t *b, uint32_t i)
{
    return b && i < b->index.chapters ? &b->chapters[i] : NULL;
}

const RdMark *rd_mark(const rd_book_t *b, unsigned i)
{
    return b && i < b->state.mark_count ? &b->state.marks[i] : NULL;
}

int rd_add_chapter(rd_book_t *b, uint32_t start, const char *title)
{
    uint32_t i = b->index.chapters;
    if (i == RD_CHAPTERS) return RD_LIMIT;
    if (i && b->chapters[i-1].start >= start) return RD_FORMAT;
    if (i == b->capacity) {
        uint32_t cap = i ? i * 2 : 32;
        RdChapter *p = realloc(b->chapters, cap * sizeof(*p));
        if (!p) return RD_MEMORY;
        b->chapters = p;
        b->capacity = cap;
    }
    if (i) b->chapters[i-1].length = start - b->chapters[i-1].start;
    b->chapters[i] = (RdChapter){.start=start};
    rd_copy(b->chapters[i].title, RD_TITLE, title);
    ++b->index.chapters;
    return RD_OK;
}

static bool load_index(rd_book_t *b, const char *idx, const char *txt)
{
    FILE *f = fopen(idx, "rb");
    if (!f) return false;
    RdIndex h;
    RdChapter *toc = NULL;
    RdImage *images = NULL;
    struct RdBlock *blocks=NULL;
    uint32_t count=0;
    uint32_t sum;
    bool ok = false;
    if (!fread(&h, sizeof(h), 1, f) || h.version != b->index.version ||
        h.size != b->index.size || h.crc != b->index.crc || h.digest != b->index.digest ||
        !h.chapters || h.chapters > RD_CHAPTERS || h.images > RD_IMAGES || !h.text_bytes || h.text_bytes > RD_MAX_BYTES ||
        h.title[RD_TITLE-1] || h.author[RD_TITLE-1]) goto done;
    size_t size = h.chapters * sizeof(*toc);
    toc = malloc(size);
    if (!toc || !fread(toc, size, 1, f)) goto done;
    uint32_t actual = rd_crc(rd_crc(0, &h, sizeof(h)),toc,size);
    if (h.images) {
        size_t bytes = h.images*sizeof(*images);
        images = malloc(bytes);
        if (!images || !fread(images,bytes,1,f)) goto done;
        actual = rd_crc(actual,images,bytes);
        for (uint32_t i=0; i<h.images; ++i) {
            if (images[i].at>=h.text_bytes || images[i].size>RD_IMAGE_BYTES || images[i].background>2 ||
                (i && images[i].at<images[i-1].at)) goto done;
        }
    }
    if (h.version==EPUB_VERSION) {
        if (!fread(&count,sizeof(count),1,f) || count>RD_BLOCKS) goto done;
        actual=rd_crc(actual,&count,sizeof(count));
        if (count) {
            size_t bytes=count*sizeof(*blocks);
            blocks=malloc(bytes);
            if (!blocks || !fread(blocks,bytes,1,f)) goto done;
            actual=rd_crc(actual,blocks,bytes);
            for (uint32_t i=0;i<count;++i) {
                if (blocks[i].at>=h.text_bytes || (i && blocks[i].at<=blocks[i-1].at) ||
                    blocks[i].css.scale>240 || blocks[i].css.leading>300) goto done;
            }
        }
    }
    if (h.version==EPUB_VERSION && !rd_links_read(b,f,h.text_bytes,&actual)) goto done;
    if (!fread(&sum,sizeof(sum),1,f) || actual!=sum) goto done;
    for (uint32_t i = 0; i < h.chapters; ++i) {
        uint32_t end = i+1 < h.chapters ? toc[i+1].start : h.text_bytes;
        if (toc[i].title[RD_TITLE-1] || end <= toc[i].start || toc[i].length != end - toc[i].start) goto done;
    }
    if (h.converted) {
        FILE *t = fopen(txt, "rb");
        if (!t) goto done;
        uint32_t bytes, crc;
        if (fingerprint(t, b, &bytes, &crc, NULL) || bytes != h.text_bytes || crc != h.text_crc) {
            fclose(t);
            goto done;
        }
        fclose(b->file);
        b->file = t;
    } else if (h.text_bytes != h.size || h.text_crc != h.crc) goto done;
    b->index = h;
    b->chapters = toc;
    b->images = images;
    b->blocks=blocks;
    b->block_count=count;
    ok = true;
done:
    if (!ok) {
        rd_links_free(b);
        free(toc);
        free(images);
        free(blocks);
    }
    fclose(f);
    return ok;
}

static bool fresh_path(const rd_book_t *b)
{
    char path[RD_PATH+8];
    struct stat st;
    const char *suffix[]={".idx",".ref.0",".ref.1"};
    for (size_t i=0;i<3;++i) {
        snprintf(path,sizeof(path),"%s%s",b->index_base,suffix[i]);
        if (!stat(path,&st) || errno!=ENOENT) return false;
    }
    uint64_t ids[RD_HISTORY], id=rd_path_id(b->path);
    int count=rd_recents(b->dir,ids,RD_HISTORY);
    if (count<0) return false;
    for (int i=0;i<count;++i) if (ids[i]==id) return false;
    return true;
}

static int build_index(rd_book_t *b, bool epub)
{
    char idx[RD_PATH+8], txt[RD_PATH+8];
    snprintf(idx, sizeof(idx), "%s.idx", b->index_base);
    snprintf(txt, sizeof(txt), "%s.txt", b->index_base);
    // A new UTF-8 TXT can collect headings and fingerprints in one SD pass.
    // Existing indexes still require full content validation before use.
    struct stat st;
    b->index.version = epub ? EPUB_VERSION : INDEX_VERSION;
    bool cold = !epub && stat(idx, &st) && errno == ENOENT;
    bool defer=false;
    if (epub && b->defer && fresh_path(b)) {
        int err=rd_file_size(b->file,&b->index.size);
        if (err) return err;
        defer=b->index.size>=RD_DEFER_BYTES;
    }
    if (!cold && !defer) {
        int status = fingerprint(b->file,b,&b->index.size,&b->index.crc,&b->index.digest);
        if (status) return status;
        if (load_index(b,idx,txt)) return RD_OK;
        if (b->stopped) return RD_CANCEL;
    }
    const char *name = strrchr(b->path, '/');
    rd_copy(b->index.title, RD_TITLE, name ? name + 1 : b->path);
    char *dot = strrchr(b->index.title, '.');
    if (dot && dot > b->index.title) *dot = 0;
    int err = epub ? rd_epub(b, txt) : rd_txt(b, txt, cold);
    if (err == RD_END && cold) {
        // Non-UTF-8 sources need a conversion pass before indexing.
        err = fingerprint(b->file,b,&b->index.size,&b->index.crc,&b->index.digest);
        if (!err) err = rd_txt(b,txt,false);
    }
    if (err) return err;
    if (!b->index.chapters) return RD_FORMAT;
    if (defer) {
        // Use an independent stream so foreground ZIP seeks never disturb
        // the sequential fingerprint. No state key exists until completion.
        RdHistory probe={.size=b->index.size};
        strcpy(probe.path,b->path);
        err=rd_verify_begin(&b->pending,&probe);
        if (err) return err;
        if (!b->lazy) {
            while (b->pending->remaining) {
                if (rd_cancelled(b)) return RD_CANCEL;
                err=advance_hash(b->pending,1);
                if (err<0) return err;
            }
            b->index.crc=b->pending->crc;
            b->index.digest=b->pending->digest;
            rd_verify_free(b->pending);
            b->pending=NULL;
        }
    }
    if (b->lazy) return RD_OK;
    RdChapter *last = &b->chapters[b->index.chapters-1];
    if (last->start >= b->index.text_bytes) return RD_FORMAT;
    last->length = b->index.text_bytes - last->start;
    size_t size = sizeof(*last) * b->index.chapters;
    uint32_t sum = rd_crc(rd_crc(0, &b->index, sizeof(b->index)), b->chapters, size);
    size_t image_bytes = b->index.images*sizeof(RdImage);
    if (image_bytes) sum = rd_crc(sum,b->images,image_bytes);
    size_t block_bytes=b->block_count*sizeof(*b->blocks);
    if (epub) sum=rd_crc(sum,&b->block_count,sizeof(b->block_count));
    if (block_bytes) sum=rd_crc(sum,b->blocks,block_bytes);
    if (rd_cancelled(b)) return RD_CANCEL;
    FILE *f = fopen(idx, "wb");
    if (!f) return RD_IO;
    bool ok = fwrite(&b->index, sizeof(b->index), 1, f) && fwrite(b->chapters, size, 1, f)
              && (!image_bytes || fwrite(b->images,image_bytes,1,f))
              && (!epub || fwrite(&b->block_count,sizeof(b->block_count),1,f))
              && (!block_bytes || fwrite(b->blocks,block_bytes,1,f))
              && (!epub || rd_links_save(b,f,&sum))
              && fwrite(&sum, sizeof(sum), 1, f);
    return !fclose(f) && ok ? RD_OK : RD_IO;
}

// Separate slots avoid dependence on atomic replacement of a file on FAT.
// A record is accepted only when size, sequence and body match its checksum.
typedef struct { uint32_t magic, generation, size, crc; } Record;
typedef struct { uint64_t path, digest; uint32_t size, content; } Key;
typedef struct { uint32_t count; Key keys[RD_HISTORY]; } Recents;

static int load_record(const char *base, void *out, size_t size, uint32_t *generation,
                       void **mirror)
{
    bool identical = false;
    if (!base || !out || !size || !generation || strlen(base) >= RD_PATH) return RD_RANGE;
    *generation = 0;
    void *temp = malloc(size);
    if (!temp) return RD_MEMORY;
    int error = RD_OK;
    for (int i = 0; i < 2; ++i) {
        char path[RD_PATH+8];
        snprintf(path, sizeof(path), "%s.%d", base, i);
        FILE *f = fopen(path, "rb");
        if (!f) {
            if (errno != ENOENT) error = RD_IO;
            continue;
        }
        Record r;
        if (fread(&r, sizeof(r), 1, f) && r.magic == RECORD_VERSION && r.size == size
            && r.generation && (mirror || r.generation > *generation) && (int)(r.generation & 1) == i &&
            fread(temp, size, 1, f) && r.crc == rd_crc(r.generation, temp, size)) {
            if (mirror && *generation && (*generation+1 == r.generation || r.generation+1 == *generation))
                identical = !memcmp(out,temp,size);
            if (r.generation > *generation) {
                memcpy(out, temp, size);
                *generation = r.generation;
            }
        }
        if (ferror(f)) error = RD_IO;
        fclose(f);
    }
    // Retain the existing scratch allocation only for redundant book states.
    if (mirror && identical && !error) *mirror = temp;
    else free(temp);
    return error;
}

int rd_record_load(const char *base, void *out, size_t size, uint32_t *generation)
{
    return load_record(base,out,size,generation,NULL);
}

int rd_record_save(const char *base, const void *data, size_t size, uint32_t generation)
{
    if (!base || !data || !size || !generation || strlen(base) >= RD_PATH) return RD_RANGE;
    char path[RD_PATH+8];
    snprintf(path, sizeof(path), "%s.%d", base, (int)(generation & 1));
    FILE *f = fopen(path, "wb");
    if (!f) return RD_IO;
    Record r = {RECORD_VERSION, generation, size, rd_crc(generation, data, size)};
    bool ok = fwrite(&r, sizeof(r), 1, f) && fwrite(data, size, 1, f);
    return !fclose(f) && ok ? RD_OK : RD_IO;
}

uint64_t rd_path_id(const char *path)
{
    if (!path) return 0;
    return digest_bytes(UINT64_C(14695981039346656037),(const uint8_t *)path,strlen(path));
}

static Key key_of(const rd_book_t *b)
{
    return (Key){rd_path_id(b->path), b->index.digest, b->index.size, b->index.crc};
}

static void make_base(char *base, const char *dir, Key k)
{
    snprintf(base, RD_PATH, "%.*s/%016" PRIx64 "%016" PRIx64 "%08" PRIx32 "%08" PRIx32,
             RD_PATH-56, dir, k.path, k.digest, k.size, k.content);
}

// The recent ring ranks books. A separate tiny descriptor per path points
// at that edition's journal even after the ring evicts the book. It changes
// only on first use or source replacement, never on ordinary progress saves.
static int publish_key(const rd_book_t *b)
{
    char path[RD_PATH+8];
    snprintf(path,sizeof(path),"%s.ref",b->index_base);
    Key current=key_of(b), old={0};
    uint32_t generation;
    int err=rd_record_load(path,&old,sizeof(old),&generation);
    if (err || (generation && !memcmp(&old,&current,sizeof(old)))) return err;
    return rd_record_save(path,&current,sizeof(current),generation+1);
}

int rd_recents(const char *dir, uint64_t *ids, int capacity)
{
    if (!dir || strlen(dir)>=RD_PATH-56 || !ids || capacity<0) return RD_RANGE;
    char base[RD_PATH];
    snprintf(base,sizeof(base),"%s/recent",dir);
    Recents recent={0};
    uint32_t gen;
    int err=rd_record_load(base,&recent,sizeof(recent),&gen);
    if (err) return err;
    if (recent.count>RD_HISTORY) return RD_FORMAT;
    int n=(int)recent.count<capacity ? (int)recent.count : capacity;
    for (int i=0; i<n; ++i) ids[i]=recent.keys[i].path;
    return n;
}

// Stream the journal CRC without retaining all 64 bookmark excerpts in RAM.
// The selected metadata is still a hint until rd_verify_step returns RD_OK.
static int read_hint(const char *base, const char *path, const Key *key, RdHistory *out)
{
    uint32_t newest=0;
    for (int slot=0; slot<2; ++slot) {
        char file[RD_PATH+8];
        snprintf(file,sizeof(file),"%s.%d",base,slot);
        FILE *f=fopen(file,"rb");
        if (!f) {
            if (errno!=ENOENT) return RD_IO;
            continue;
        }
        Record r;
        RdHistory h;
        if (fread(&r,sizeof(r),1,f) && r.magic==RECORD_VERSION && r.size==sizeof(RdState)
            && r.generation>newest && (int)(r.generation&1)==slot && fread(&h,sizeof(h),1,f)
            && !h.path[RD_PATH-1] && !strcmp(h.path,path) && !h.title[RD_TITLE-1]
            && !h.author[RD_TITLE-1] && !h.chapter_title[RD_TITLE-1]
            && h.checksum==key->content && h.digest==key->digest && h.size==key->size) {
            uint32_t sum=rd_crc(r.generation,&h,sizeof(h));
            size_t left=sizeof(RdState)-sizeof(h);
            uint8_t buf[1024];
            while (left) {
                size_t n=left<sizeof(buf) ? left : sizeof(buf);
                if (fread(buf,1,n,f)!=n) break;
                sum=rd_crc(sum,buf,n);
                left-=n;
            }
            if (!left && sum==r.crc) {
                newest=r.generation;
                *out=h;
            }
        }
        bool error=ferror(f);
        fclose(f);
        if (error) return RD_IO;
    }
    return newest ? RD_OK : RD_END;
}

int rd_lookup(const char *dir, const char *path, RdHistory *out)
{
    if (!dir || !path || !out || strlen(dir)>=RD_PATH-56 || strlen(path)>=RD_PATH) return RD_RANGE;
    char base[RD_PATH];
    uint64_t id=rd_path_id(path);
    snprintf(base,sizeof(base),"%s/%016" PRIx64 ".ref",dir,id);
    uint32_t gen;
    Key key={0};
    int err=rd_record_load(base,&key,sizeof(key),&gen);
    if (err) return err;
    if (!gen || key.path!=id) {
        // Index header is only a locator. A corrupt hint cannot authorize
        // state because path, complete journal and source are validated.
        snprintf(base,sizeof(base),"%s/%016" PRIx64 ".idx",dir,id);
        FILE *f=fopen(base,"rb");
        if (!f) return errno==ENOENT ? RD_END : RD_IO;
        RdIndex h;
        bool ok=fread(&h,sizeof(h),1,f) && (h.version==INDEX_VERSION || h.version==EPUB_VERSION);
        fclose(f);
        if (!ok) return RD_END;
        key=(Key){id,h.digest,h.size,h.crc};
    }
    make_base(base,dir,key);
    return read_hint(base,path,&key,out);
}

static int promote(rd_book_t *b)
{
    char path[RD_PATH+8];
    snprintf(path, sizeof(path), "%s/recent", b->dir);
    Recents r = {0};
    uint32_t gen;
    int err = rd_record_load(path, &r, sizeof(r), &gen);
    if (err) return err;
    Key k = key_of(b);
    if (r.count > RD_HISTORY) return RD_FORMAT;
    uint32_t n = 0;
    while (n < r.count && r.keys[n].path != k.path) ++n;
    if (!n && r.count && !memcmp(&k, r.keys, sizeof(k))) return RD_OK;
    if (n == r.count && n < RD_HISTORY) ++r.count;
    if (n == RD_HISTORY) --n;
    memmove(r.keys + 1, r.keys, n * sizeof(k));
    r.keys[0] = k;
    return rd_record_save(path, &r, sizeof(r), gen+1);
}

int rd_history(const char *dir, RdHistory *out, int capacity)
{
    if (!dir || strlen(dir) >= RD_PATH-56 || !out || capacity < 0) return RD_RANGE;
    char base[RD_PATH];
    snprintf(base, sizeof(base), "%s/recent", dir);
    uint32_t gen;
    Recents r = {0};
    int err = rd_record_load(base, &r, sizeof(r), &gen);
    if (err) return err;
    if (r.count > RD_HISTORY) return RD_FORMAT;
    RdState *s = malloc(sizeof(*s));
    if (!s) return RD_MEMORY;
    int count = 0;
    for (uint32_t i = 0; i < r.count && count < capacity; ++i) {
        make_base(base, dir, r.keys[i]);
        if (rd_record_load(base, s, sizeof(*s), &gen) || !gen) continue;
        if (!s->recent.chapter_title[RD_TITLE-1] && !s->recent.path[RD_PATH-1] && !s->recent.title[RD_TITLE-1] &&
            !s->recent.author[RD_TITLE-1]) out[count++] = s->recent;
    }
    free(s);
    return count;
}

bool rd_fingerprint_pending(const rd_book_t *b)
{
    return b && b->pending;
}

int rd_fingerprint_step(rd_book_t *b, unsigned blocks)
{
    if (!b || !blocks) return RD_RANGE;
    if (!b->pending) return b->hash_failed ? RD_IO : RD_OK;
    int err=advance_hash(b->pending,blocks);
    if (err==RD_END) return err;
    if (!err) {
        b->index.crc=b->pending->crc;
        b->index.digest=b->pending->digest;
        make_base(b->base,b->dir,key_of(b));
        // A removed locator must never cause an older journal to be overwritten.
        for (unsigned i=0;i<2;++i) {
            struct stat st;
            char slot[RD_PATH+8];
            snprintf(slot,sizeof(slot),"%s.%u",b->base,i);
            if (!stat(slot,&st) || errno!=ENOENT) {
                err=RD_IO;
                publish_key(b);
                break;
            }
        }
    }
    rd_verify_free(b->pending);
    b->pending=NULL;
    b->hash_failed=err!=RD_OK;
    return err;
}

int rd_save(rd_book_t *b)
{
    if (!b) return RD_RANGE;
    if (!b->dirty) return RD_OK;
    if (rd_fingerprint_step(b,RD_MAX_BYTES/RD_WINDOW)) return RD_IO;
    if (!b->listed) {
        int err = publish_key(b);
        if (!err) err = promote(b);
        if (err) return err;
        b->listed = true;
    }
    rd_checkpoints(b);
    RdHistory *h = &b->state.recent;
    rd_copy(h->path, RD_PATH, b->path);
    rd_copy(h->title, RD_TITLE, b->index.title);
    rd_copy(h->author, RD_TITLE, b->index.author);
    rd_copy(h->chapter_title, RD_TITLE, b->page.title);
    h->cleared = b->state.cleared != 0;
    h->progress = b->page.progress;
    h->chapter_index = b->state.chapter;
    h->chapter_offset = b->state.offset;
    h->size = b->index.size;
    h->checksum = b->index.crc;
    h->digest = b->index.digest;
    // Compare the final serialized state after promoting the book. An explicit
    // reset, a generation overflow or a damaged slot must never be elided.
    if (b->mirror) {
        bool unchanged = !b->state.cleared && b->generation != UINT32_MAX &&
                         !memcmp(b->mirror,&b->state,sizeof(b->state));
        free(b->mirror);
        b->mirror = NULL;
        if (unchanged) {
            b->dirty = false;
            return RD_OK;
        }
    }
    int err = rd_record_save(b->base, &b->state, sizeof(b->state), b->generation+1);
    if (err) return err;
    b->dirty = false;
    ++b->generation;
    return RD_OK;
}

void rd_close(rd_book_t *b)
{
    if (!b) return;
    if (b->dirty) rd_save(b);
    rd_verify_free(b->pending);
    rd_epub_free(b);
    if (b->file) fclose(b->file);
    free(b->mirror);
    free(b->pages);
    free(b->chapters);
    free(b->images);
    free(b->blocks);
    free(b);
}

static bool valid_state(const rd_book_t *b)
{
    const RdState *s = &b->state;
    if (s->recent.path[RD_PATH-1] || strcmp(s->recent.path, b->path)
        || s->chapter >= b->index.chapters || s->offset >= b->chapters[s->chapter].length
        || s->mark_count > RD_MARKS) return false;
    for (uint32_t i = 0; i < s->mark_count; ++i) {
        const RdMark *m = &s->marks[i];
        if (m->chapter_index >= b->index.chapters || m->title[RD_TITLE-1] ||
            m->chapter_offset >= b->chapters[m->chapter_index].length) return false;
    }
    return true;
}

static int initialize(rd_book_t *b, const char *path, const char *dir)
{
    const char *ext = strrchr(path, '.');
    if (!ext || (strcasecmp(ext, ".txt") && strcasecmp(ext, ".epub"))) return RD_FORMAT;
    if (strstr(path, "/../") || !strncmp(path, "../", 3) || strchr(path, '\\')) return RD_RANGE;
    b->file = fopen(path, "rb");
    if (!b->file) return RD_IO;
    if (mkdir(dir, 0755) && errno != EEXIST) return RD_IO;
    strcpy(b->path, path);
    strcpy(b->dir, dir);
    snprintf(b->index_base,sizeof(b->index_base),"%s/%016" PRIx64,dir,key_of(b).path);
    int err = build_index(b, !strcasecmp(ext, ".epub"));
    if (err) return err;
    if (!b->pending) {
        make_base(b->base, dir, key_of(b));
        err = load_record(b->base, &b->state, sizeof(b->state), &b->generation, &b->mirror);
        if (err) return err;
    }
    if (!b->generation || !valid_state(b)) {
        memset(&b->state, 0, sizeof(b->state));
        b->state.style = rd_default_style();
    }
    struct stat info;
    b->state.recent.modified = stat(path,&info) ? 0 : (int64_t)info.st_mtime;
    err = rd_resume(b);
    if (err == RD_RANGE) {
        RdStyle def = rd_default_style();
        err = rd_set_style(b, &def);
    }
    return err;
}

int rd_open_cancellable(rd_book_t **out, const char *path, const char *dir,
                        bool (*cancel)(void *), void *ctx)
{
    return rd_open_layout(out,path,dir,0,false,cancel,ctx);
}

static int open_layout(rd_book_t **out, const char *path, const char *dir, int rotation,
                       bool pure, bool (*cancel)(void *), void *ctx, bool defer)
{
    if (!out) return RD_RANGE;
    *out = NULL;
    if ((unsigned)rotation>3) return RD_RANGE;
    if (!path || !dir || strlen(path) >= RD_PATH || strlen(dir) >= RD_PATH-56) return RD_RANGE;
    rd_book_t *b = calloc(1, sizeof(*b));
    if (!b) return RD_MEMORY;
    b->rotation=rotation;
    b->defer=defer;
    b->pure=pure;
    b->cancel=cancel;
    b->cancel_ctx=ctx;
    int err=rd_cancelled(b) ? RD_CANCEL : initialize(b,path,dir);
    if (rd_cancelled(b)) err=RD_CANCEL;
    b->cancel=NULL;
    b->cancel_ctx=NULL;
    if (err) {
        b->dirty = false;
        rd_close(b);
        return err;
    }
    *out = b;
    return RD_OK;
}

int rd_open_layout(rd_book_t **out, const char *path, const char *dir,
                   int rotation, bool pure, bool (*cancel)(void *), void *ctx)
{
    return open_layout(out,path,dir,rotation,pure,cancel,ctx,false);
}

int rd_open_deferred(rd_book_t **out, const char *path, const char *dir,
                     int rotation, bool pure, bool (*cancel)(void *), void *ctx)
{
    return open_layout(out,path,dir,rotation,pure,cancel,ctx,true);
}

int rd_open(rd_book_t **out, const char *path, const char *dir)
{
    return rd_open_cancellable(out,path,dir,NULL,NULL);
}

bool rd_is_finished(const rd_book_t *b)
{
    return b && b->state.recent.finished;
}

int rd_finished(rd_book_t *b, bool finished)
{
    if (!b) return RD_RANGE;
    bool previous = b->state.recent.finished;
    b->state.recent.finished = finished;
    b->dirty = true;
    int err = rd_save(b);
    if (err) b->state.recent.finished = previous;
    return err;
}

void rd_abandon(rd_book_t *b)
{
    if (b) b->dirty = false;
    rd_close(b);
}
