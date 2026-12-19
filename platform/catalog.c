#include "catalog.h"
#include "fs_util.h"
#include "manifest.h"
#include "raster.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

bool clean_text(const char *text, size_t capacity)
{
    size_t n = strnlen(text,capacity);
    if (n == capacity) return false;
    for (size_t i=0; i<n; ++i) {
        unsigned char ch = text[i];
        if (ch<32 || ch==127) return false;
        if (ch<128) continue;
        if (ch<194 || ch>244) return false;
        unsigned char b = text[i+1];
        if ((ch==224 && b<160) || (ch==237 && b>=160) ||
            (ch==240 && b<144) || (ch==244 && b>=144)) return false;
        int extra = ch<224 ? 1 : ch<240 ? 2 : 3;
        while (extra--) if (((unsigned char)text[++i] & 192) != 128) return false;
    }
    return true;
}

bool path_join(char out[RD_PATH], const char *dir, const char *name)
{
    size_t d = strlen(dir), n = strlen(name);
    if (!d || !n || d + n + 2 > RD_PATH) return false;
    memcpy(out, dir, d);
    out[d] = '/';
    memcpy(out + d + 1, name, n + 1);
    return true;
}

bool sources_init(Sources *s, const char *sd, const char *flash)
{
    memset(s, 0, sizeof(*s));
    atomic_init(&s->cancel, false);
    if (sd && strlen(sd) < RD_PATH && fs_is_dir(sd)) strcpy(s->sd, sd);
    if (flash && strlen(flash) < RD_PATH && fs_is_dir(flash)) strcpy(s->flash, flash);
    const char *root = *s->sd ? s->sd : s->flash;
    if (!path_join(s->cache, root, ".pico-next")) return false;
    return fs_ensure_dir(s->cache, 0755);
}

static const char *base(const char *path)
{
    const char *p = strrchr(path, '/');
    return p ? p + 1 : path;
}

static bool ext(const char *path, const char *extension)
{
    const char *p = strrchr(base(path), '.');
    return p && !strcasecmp(p + 1, extension);
}

static bool is_book(const char *path)
{
    return ext(path, "txt") || ext(path, "epub");
}

static bool is_image(const char *path)
{
    return ext(path, "jpg") || ext(path, "jpeg") || ext(path, "png") || ext(path, "bmp");
}

static bool entry(SharedEntry *items, int *n, int cap, const char *path,
                  bool dir, bool internal, uint64_t size)
{
    if (*n >= cap) return false;
    char *p = strdup(path);
    if (!p) return false;
    items[(*n)++] = (SharedEntry){ .name=base(p), .path=p, .directory=dir,
                                    .internal=internal, .size=size };
    return true;
}

static int add_book(Catalog *c, const char *path, bool internal, uint64_t size)
{
    if (c->count >= UI_MAX_BOOKS) return -1;
    const char *name = base(path);
    char *p = strdup(path);
    char *title = strndup(name, strrchr(name, '.') - name);
    char *author = strdup(""), *chapter = strdup("");
    if (!title || !p || !author || !chapter) {
        free(author);
        free(chapter);
        free(title);
        free(p);
        return -1;
    }
    c->book[c->count] = (SharedBook){ .path=p, .title=title, .author=author, .last_chapter=chapter,
        .cover="", .initials="", .size=size, .internal=internal };
    return c->count++;
}

bool catalog_app(Catalog *c, const char *manifest, uint64_t size)
{
    Manifest *m=malloc(sizeof(*m));
    if (!m) return false;
    if (manifest_read(manifest,m)) {
        ++c->skipped_apps;
        free(m);
        return false;
    }
    int i=0;
    while (i<c->apps && strcmp(c->app[i].path,manifest)) ++i;
    if (i==c->apps && !entry(c->app,&c->apps,APP_CAP,manifest,false,false,size)) {
        free(m);
        return false;
    }
    strcpy(c->app_names[i],m->name);
    strcpy(c->badges[i].icon,m->icon);
    strcpy(c->badges[i].detail,m->detail);
    c->app[i].name=c->app_names[i];
    free(m);
    return true;
}

static __attribute__((noinline)) void classify(Catalog *c, const char *path, const char *relative, bool internal, uint64_t size)
{
    bool ok = true;
    if (is_book(path)) ok = add_book(c, path, internal, size) >= 0;
    else if (is_image(path))
        ok = entry(c->photo, &c->photos, FILE_CAP, path, false, internal, size);
    else if (!strncasecmp(relative, "fonts/", 6) && (ext(path,"ttf") || ext(path,"otf")))
        ok = entry(c->font, &c->fonts, FONT_CAP, path, false, internal, size);
    else if (!internal && !strncasecmp(relative, "pico-apps/", 10) && !strcmp(base(path),"main.js") &&
             strchr(relative+10,'/') == base(path)-1) {
        char manifest[RD_PATH];
        size_t prefix = base(path)-path;
        if (prefix + sizeof("manifest.json") > RD_PATH || c->apps == APP_CAP) {
            c->partial = true;
            return;
        }
        memcpy(manifest,path,prefix);
        strcpy(manifest+prefix,"manifest.json");
        int before=c->skipped_apps;
        ok = catalog_app(c,manifest,size) || before!=c->skipped_apps;
    }
    if (!ok) c->partial = true;
}

static bool visible(const char *name)
{
    return *name && *name != '.' && !strpbrk(name, "/\\:") &&
           strcasecmp(name, "System Volume Information");
}

// One mutable path for the entire recursion. 不跟随主机上的符号链接。
static void walk(Catalog *c, const Sources *s, char *path, size_t root, bool internal, int depth)
{
    DIR *dir = depth <= 12 ? opendir(path) : NULL;
    if (!dir) {
        c->partial = true;
        return;
    }
    size_t n = strlen(path);
    struct dirent *e;
    while (!atomic_load(&s->cancel) && (e = readdir(dir))) {
        if (!visible(e->d_name)) continue;
        if (n + strlen(e->d_name) + 2 > RD_PATH) {
            c->partial = true;
            continue;
        }
        path[n] = '/';
        strcpy(path + n + 1, e->d_name);
        struct stat st;
        if (lstat(path, &st)) c->partial = true;
        else if (S_ISDIR(st.st_mode)) walk(c, s, path, root, internal, depth + 1);
        else if (S_ISREG(st.st_mode)) classify(c, path, path + root + 1, internal, st.st_size);
        path[n] = 0;
#ifdef ESP_PLATFORM
        vTaskDelay(1);
#endif
    }
    closedir(dir);
}

static const char *cover(Catalog *c, const Sources *s, const SharedBook *b)
{
    const char *root = b->internal ? s->flash : s->sd;
    size_t root_len = strlen(root) + 1;
    const char *rel = b->path + root_len;
    if (!strncasecmp(rel, "books/", 6)) rel += 6;
    const char *bname = base(rel);
    size_t rel_n = (size_t)(strrchr(rel, '.') - rel);
    size_t base_n = (size_t)(strrchr(bname, '.') - bname);
    int rel_c = (unsigned char)rel[0] | 32, base_c = (unsigned char)bname[0] | 32;
    const char *alt = "";
    for (int i = 0; i < c->photos; ++i) {
        const SharedEntry *p = c->photo + i;
        if (p->internal != b->internal) continue;
        const char *r = p->path + root_len;
        if (strncasecmp(r, "covers/", 7)) continue;
        r += 7;
        int rc = (unsigned char)r[0] | 32;
        if (rc != rel_c && rc != base_c) continue;
        size_t n = (size_t)(strrchr(r, '.') - r);
        if (n == rel_n && !strncasecmp(r, rel, n)) return p->path;
        if (n == base_n && !strncasecmp(r, bname, n)) alt = p->path;
    }
    return alt;
}

int catalog_find(const Catalog *c, const char *path)
{
    for (int i = 0; i < c->count; ++i)
        if (!strcmp(c->book[i].path, path)) return i;
    return -1;
}

static void change(const char **field, const char *text)
{
    if (!text || (*field && !strcmp(*field, text))) return;
    if (!*text && *field) {
        // All catalog metadata strings are privately owned, including empty labels.
        *(char *)*field = 0;
        return;
    }
    char *copy = strdup(text);
    if (copy) {
        free((void *)*field);
        *field = copy;
    }
}

void catalog_update(SharedBook *b, const RdPage *p)
{
    change(&b->title, p->book_title);
    change(&b->author, p->author);
    change(&b->last_chapter,p->title);
    b->permille = p->progress;
}

static void load_cover(Catalog *c, const Sources *s, int i)
{
    SharedBook *book = &c->book[i];
    book->cover = cover(c,s,book);
    if (*book->cover || !*s->cache || !ext(book->path,"epub")) return;
    char path[RD_PATH];
    if (rd_epub_cover(book->path,s->cache,path) == RD_OK && *path) {
        c->extracted[i] = strdup(path);
        if (c->extracted[i]) book->cover = c->extracted[i];
    }
}

// Only persist references. Never open a path supplied by a stored record.
typedef struct {
    char book[RD_PATH], picture[RD_PATH];
    uint64_t bytes, image_bytes;
    int64_t modified, image_modified;
} CoverRef;

static bool file_stamp(const char *root, const char *path, uint64_t bytes, int64_t *modified)
{
    char parent[RD_PATH];
    struct stat st;
    size_t n=strlen(root);
    if (!n || !clean_text(path,RD_PATH) || strncmp(root,path,n) || path[n]!='/') return false;
    strcpy(parent,path);
    for (char *p=parent+n; *p; ++p) {
        if (*p!='/') continue;
        *p=0;
        if (!fs_is_dir(parent)) return false;
        *p='/';
    }
    if (lstat(path,&st) || !S_ISREG(st.st_mode) || (uint64_t)st.st_size!=bytes) return false;
    *modified = st.st_mtime;
    return true;
}

static bool book_record(const char *base_path, void *ref, size_t size, uint32_t *generation)
{
    for (int i=0;i<2;++i) {
        char slot[RD_PATH+4];
        struct stat st;
        snprintf(slot,sizeof(slot),"%s.%d",base_path,i);
        if (lstat(slot,&st) ? errno!=ENOENT : !S_ISREG(st.st_mode)) return false;
    }
    return !rd_record_load(base_path,ref,size,generation);
}

static void cover_key(const SharedBook *b, char key[32])
{
    snprintf(key,32,"cover-%016llx",(unsigned long long)rd_path_id(b->path));
}

typedef struct {
    char book[RD_PATH];
    uint64_t bytes;
    int64_t modified;
    uint8_t hidden;
} ShelfRef;

int catalog_shelf(Catalog *c, int index, bool hidden)
{
    if (!c || (unsigned)index>=(unsigned)c->count) return RD_RANGE;
    SharedBook *b=c->book+index;
    if (b->hidden==hidden) return RD_OK;
    char path[RD_PATH], key[32];
    snprintf(key,sizeof(key),"shelf-%016llx",(unsigned long long)rd_path_id(b->path));
    ShelfRef ref;
    uint32_t generation;
    if (!fs_is_dir(*c->volume[0] ? c->volume[0] : c->volume[1]) || !fs_is_dir(c->cache) ||
        !path_join(path,c->cache,key) || !book_record(path,&ref,sizeof(ref),&generation)) return RD_IO;
    if (generation && (!clean_text(ref.book,RD_PATH) || strcmp(ref.book,b->path))) return RD_FORMAT;
    memset(&ref,0,sizeof(ref));
    if (!file_stamp(c->volume[b->internal],b->path,b->size,&ref.modified)) return RD_IO;
    strcpy(ref.book,b->path);
    ref.bytes=b->size;
    ref.hidden=hidden;
    if (rd_record_save(path,&ref,sizeof(ref),generation+1)) return RD_IO;
    b->hidden=hidden;
    return RD_OK;
}

static void read_shelf(Catalog *c, const char *path, const char *key)
{
    ShelfRef ref;
    uint32_t gen;
    if (!book_record(path,&ref,sizeof(ref),&gen) || !gen || ref.hidden!=1 ||
        !clean_text(ref.book,RD_PATH)) return;
    int i=catalog_find(c,ref.book);
    if (i<0) return;
    SharedBook *b=&c->book[i];
    int64_t modified;
    if (b->size==ref.bytes && rd_path_id(b->path)==strtoull(key+6,NULL,16) &&
        file_stamp(c->volume[b->internal],b->path,b->size,&modified) && modified==ref.modified)
        b->hidden=true;
}

static void read_references(Catalog *c, const Sources *s)
{
    if (!fs_is_dir(*s->sd ? s->sd : s->flash)) return;
    DIR *dir = fs_is_dir(s->cache) ? opendir(s->cache) : NULL;
    if (!dir) return;
    struct dirent *item;
    bool checked[FILE_CAP]={0};
    while (!atomic_load(&s->cancel) && (item=readdir(dir))) {
        const char *name=item->d_name;
        if (strlen(name)!=24 || name[22]!='.' ||
            strspn(name+6,"0123456789abcdef")!=16 || (name[23]!='0' && name[23]!='1')) continue;
        char key[32], path[RD_PATH];
        snprintf(key,sizeof(key),"%.22s",name);
        if (!path_join(path,s->cache,key)) continue;
        if (!strncmp(key,"shelf-",6)) {
            read_shelf(c,path,key);
            continue;
        }
        if (strncmp(key,"cover-",6)) continue;
        CoverRef ref;
        uint32_t gen;
        if (!book_record(path,&ref,sizeof(ref),&gen) || !gen ||
            !clean_text(ref.book,RD_PATH) || !*ref.picture || !clean_text(ref.picture,RD_PATH)) continue;
        int i=catalog_find(c,ref.book);
        if (i<0 || c->book[i].custom_cover) continue;
        SharedBook *b=c->book+i;
        int64_t mtime;
        cover_key(b,key);
        if (strncmp(key,name,22) || ref.bytes!=b->size ||
            !file_stamp(b->internal ? s->flash : s->sd,b->path,b->size,&mtime) || mtime!=ref.modified) continue;
        for (int j=0;j<c->photos;++j) {
            const SharedEntry *e=c->photo+j;
            if (strcmp(e->path,ref.picture) || e->size!=ref.image_bytes ||
                !file_stamp(e->internal ? s->flash : s->sd,e->path,e->size,&mtime) || mtime!=ref.image_modified ||
                (!checked[j] && !raster_valid_image(e->path))) continue;
            checked[j]=b->custom_cover=true;
            b->cover=e->path;
            break;
        }
    }
    closedir(dir);
}

int catalog_cover(Catalog *c, const Sources *s, int index, int photo)
{
    if ((unsigned)index>=(unsigned)c->count || photo < -1 || photo>=c->photos) return RD_RANGE;
    SharedBook *b=c->book+index;
    char key[32],path[RD_PATH];
    cover_key(b,key);
    CoverRef ref;
    uint32_t generation;
    if (!*s->cache || !fs_is_dir(*s->sd ? s->sd : s->flash) || !fs_is_dir(s->cache) ||
        !path_join(path,s->cache,key) ||
        !book_record(path,&ref,sizeof(ref),&generation)) return RD_IO;
    if (generation && (!clean_text(ref.book,RD_PATH) || strcmp(ref.book,b->path))) return RD_FORMAT;
    memset(&ref,0,sizeof(ref));
    strcpy(ref.book,b->path);
    ref.bytes=b->size;
    if (!file_stamp(b->internal ? s->flash : s->sd,b->path,b->size,&ref.modified)) return RD_IO;
    if (photo>=0) {
        const SharedEntry *e=c->photo+photo;
        if (e->directory || !is_image(e->path) ||
            !file_stamp(e->internal ? s->flash : s->sd,e->path,e->size,&ref.image_modified) ||
            !raster_valid_image(e->path)) return RD_FORMAT;
        strcpy(ref.picture,e->path);
        ref.image_bytes=e->size;
    } else if (!b->custom_cover) return RD_RANGE;
    if (rd_record_save(path,&ref,sizeof(ref),generation+1)) return RD_IO;
    b->custom_cover=photo>=0;
    b->cover=photo>=0 ? c->photo[photo].path : c->extracted[index] ? c->extracted[index] : cover(c,s,b);
    if (!*b->cover) {
        if (c->cover_pos>index) c->cover_pos=index;
        c->cover_checked[index/8]&=~(1u<<(index%8));
    }
    return RD_OK;
}

static int compare_paths(const void *left, const void *right)
{
    const SharedBook *a = left, *b = right;
    return strcmp(a->path, b->path);
}

Catalog *catalog_scan(const Sources *s)
{
    if (!s) return NULL;
    Catalog *c = calloc(1, sizeof(*c));
    if (!c) return NULL;
    char path[RD_PATH];
    char *builtin = strdup("");
    if (!builtin) { free(c); return NULL; }
    c->font[c->fonts++] = (SharedEntry){ .name="内置字体", .internal=true, .path=builtin };
    if (*s->sd) walk(c, s, strcpy(path, s->sd), strlen(s->sd), false, 0);
    if (*s->flash) walk(c, s, strcpy(path, s->flash), strlen(s->flash), true, 0);
    qsort(c->book, c->count, sizeof(*c->book), compare_paths);
    for (int i = 0; i < c->count; ++i) c->book[i].cover = cover(c,s,&c->book[i]);
    if (*s->cache) {
        strcpy(c->cache,s->cache);
        strcpy(c->volume[0],s->sd);
        strcpy(c->volume[1],s->flash);
        read_references(c,s);
        // Recent IDs are a priority hint, never a limit on discoverable history.
        uint64_t ids[32];
        uint16_t priority[32];
        int count = rd_recents(s->cache,ids,32);
        for (int j=0; j<count; ++j) priority[j] = UINT16_MAX;
        for (int i=0; i<c->count; ++i) {
            uint64_t id = rd_path_id(c->book[i].path);
            int j=0;
            while (j<count && (ids[j]!=id || priority[j]!=UINT16_MAX)) ++j;
            if (j<count) priority[j] = i;
            else c->history_order[c->history_count++] = i;
        }
        int n=0;
        for (int j=0; j<count; ++j) if (priority[j]!=UINT16_MAX) priority[n++] = priority[j];
        memmove(c->history_order+n,c->history_order,c->history_count*sizeof(uint16_t));
        memcpy(c->history_order,priority,n*sizeof(uint16_t));
        c->history_count += n;
    }
    catalog_enter(c, s, -1);
    return c;
}

// Offer only the file at the head of the recent list. Do not publish saved metadata.
int catalog_pending(Catalog *c, const Sources *s)
{
    if (!c->history_count || c->history_pos || c->history_order[0]>=c->count) return 0;
    int index = c->history_order[0];
    const SharedBook *b = &c->book[index];
    uint64_t latest;
    if (rd_recents(s->cache,&latest,1)!=1 || latest!=rd_path_id(b->path)) return 0;
    RdHistory *h = &c->hint;
    struct stat st;
    if (rd_lookup(s->cache,b->path,h) || strcmp(h->path,b->path) || h->cleared || h->finished ||
        h->size!=b->size || lstat(b->path,&st) || !S_ISREG(st.st_mode) ||
        st.st_size!=h->size || st.st_mtime!=h->modified) return 0;
    return index+1;
}

void catalog_pause(Catalog *c)
{
    if (!c) return;
    rd_verify_free(c->verifier);
    c->verifier = NULL;
}

void catalog_forget(Catalog *c, const char *path)
{
    // A direct open has already authenticated the file and supersedes the queued hint.
    for (int i=c->history_pos; i<c->history_count; ++i) {
        unsigned index = c->history_order[i];
        if (index<(unsigned)c->count && !strcmp(path,c->book[index].path)) {
            if (i == c->history_pos) catalog_pause(c);
            c->history_order[i] = UINT16_MAX;
        }
    }
}

static bool needs_cover(const Catalog *c,int i)
{
    return (unsigned)i<(unsigned)c->count && !*c->book[i].cover &&
           !(c->cover_checked[i/8]&(1u<<(i%8))) && ext(c->book[i].path,"epub");
}

// Prefer the visible page over unrelated files. Keep at most one ZIP per slice.
bool catalog_focus(Catalog *c,int index)
{
    if (c->verifier || c->cover_pos>=c->count || !needs_cover(c,index)) return false;
    c->next_cover=index+1;
    return true;
}

bool catalog_step(Catalog *c, const Sources *s, uint32_t generation)
{
    if (!c || c->generation != generation || atomic_load(&s->cancel)) return false;
    int focus=c->next_cover-1;
    c->next_cover=0;
    if (needs_cover(c,focus)) {
        c->cover_checked[focus/8]|=1u<<(focus%8);
        load_cover(c,s,focus);
        return *c->book[focus].cover!=0;
    }
    while (c->history_pos < c->history_count) {
        unsigned index = c->history_order[c->history_pos];
        if (index >= (unsigned)c->count) {
            ++c->history_pos;
            continue;
        }
        SharedBook *b = &c->book[index];
        RdHistory *h = &c->hint;
        int err = RD_OK;
        if (!c->verifier) {
            struct stat st;
            err = rd_lookup(s->cache,b->path,h);
            if (err || strcmp(h->path,b->path) || b->size != h->size ||
                lstat(b->path,&st) || !S_ISREG(st.st_mode) || st.st_size != h->size) {
                ++c->history_pos;
                return false;
            }
            err = rd_verify_begin(&c->verifier,h);
        }
        if (!err) err = rd_verify_step(c->verifier,2);
        if (err == RD_END) return false;
        catalog_pause(c);
        int rank = c->history_count - c->history_pos++;
        if (err || strcmp(h->path,b->path) || c->generation != generation ||
            atomic_load(&s->cancel)) return false;
        change(&b->title,h->title);
        change(&b->author,h->author);
        change(&b->last_chapter,h->chapter_title);
        b->permille = h->progress;
        b->finished = h->finished;
        b->timestamp = h->cleared ? 0 : rank;
        return true;
    }
    // At most one archive per idle slice. Public sidecars always take precedence.
    while (c->cover_pos < c->count) {
        int i = c->cover_pos++;
        if (!needs_cover(c,i)) continue;
        load_cover(c,s,i);
        return *c->book[i].cover != 0;
    }
    return false;
}

static void clear(SharedEntry *items, int *n)
{
    while (*n > 0) free((void *)items[--*n].path);
}

void catalog_free(Catalog *c)
{
    if (!c) return;
    catalog_pause(c);
    clear(c->file, &c->files);
    clear(c->photo, &c->photos);
    clear(c->font, &c->fonts);
    clear(c->app, &c->apps);
    for (int i = 0; i < c->count; ++i) {
        free(c->extracted[i]);
        free((void *)c->book[i].path);
        free((void *)c->book[i].title);
        free((void *)c->book[i].author);
        free((void *)c->book[i].last_chapter);
    }
    free(c);
}

void catalog_bind(const Catalog *c, SharedModel *m)
{
    m->catalog_revision = c->generation;
    m->history_pending = c->history_pos < c->history_count;
    m->books = c->book;
    m->book_count = c->count;
    m->gallery = c->photo;
    m->gallery_count = c->photos;
    m->fonts = c->font;
    m->font_count = c->fonts;
    m->apps = c->app;
    m->badges = c->badges;
    m->app_count = c->apps;
    m->files = c->file;
    m->file_count = c->files;
    m->directory = c->directory;
}

bool catalog_enter(Catalog *c, const Sources *s, int index)
{
    char dir[RD_PATH] = "";
    if (index >= 0) {
        if (index >= c->files || !c->file[index].directory) return false;
        strcpy(dir, c->file[index].path);
    } else if (*c->directory && strcmp(c->directory,s->sd) && strcmp(c->directory,s->flash)) {
        strcpy(dir, c->directory);
        *strrchr(dir,'/') = 0;
    }
    return catalog_list(c,s,dir);
}

bool catalog_list(Catalog *c, const Sources *s, const char *dir)
{
    DIR *d = *dir ? opendir(dir) : NULL;
    if (*dir && !d) return false;
    clear(c->file, &c->files);
    if (dir != c->directory) strcpy(c->directory, dir);
    if (!d) {
        if (*s->sd) entry(c->file, &c->files, FILE_CAP, s->sd, true, false, 0);
        if (*s->flash) entry(c->file, &c->files, FILE_CAP, s->flash, true, true, 0);
        return true;
    }
    struct dirent *e;
    bool internal = *s->flash && !strncmp(dir, s->flash, strlen(s->flash));
    while ((e = readdir(d))) {
        struct stat st;
        char name[RD_PATH];
        if (!visible(e->d_name) || !path_join(name, dir, e->d_name) || lstat(name,&st)) continue;
        if (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode)) continue;
        if (!entry(c->file,&c->files,FILE_CAP,name,S_ISDIR(st.st_mode),internal,st.st_size)) {
            c->partial = true;
            break;
        }
    }
    closedir(d);
    return true;
}
