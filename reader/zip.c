#include "zip.h"
#include "vendor/miniz_tinfl.c"

static uint32_t le16(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return le16(p) | (le16(p+2) << 16);
}

typedef struct Scratch {
    tinfl_decompressor inflater;
    uint8_t input[8192], output[TINFL_LZ_DICT_SIZE];
    uint32_t size, begin, end;
} Scratch;

// The ZIP headers and compressed stream share a single read-ahead window.
// A random lookup reads at most one extra sector for a short member. Once
// sequential, keep the FILE position and fetch consecutive 8 KiB blocks.
static int window(Zip *z, uint32_t pos, uint32_t want)
{
    Scratch *s=z->scratch;
    if (pos>=s->begin && pos<s->end) return RD_OK;
    if (pos>=s->size) return RD_FORMAT;
    uint32_t n=sizeof(s->input);
    if (!s->end || pos!=s->end) {
        if (fseek(z->file,pos,SEEK_SET)) return RD_IO;
        if (want<n) n=(want+511)&~511u;
    }
    if (n>s->size-pos) n=s->size-pos;
    s->begin=s->end=0;
    if (fread(s->input,1,n,z->file)!=n) return RD_IO;
    s->begin=pos;
    s->end=pos+n;
    return RD_OK;
}

static int take(Zip *z, uint32_t pos, void *out, size_t n)
{
    Scratch *s=z->scratch;
    while (n) {
        int err=window(z,pos,n);
        if (err) return err;
        size_t part=s->end-pos;
        if (part>n) part=n;
        memcpy(out,s->input+(pos-s->begin),part);
        out=(uint8_t *)out+part;
        pos+=part;
        n-=part;
    }
    return RD_OK;
}

static int directory(Zip *z, uint32_t size)
{
    if (size<22) return RD_FORMAT;
    z->scratch=calloc(1,sizeof(Scratch));
    if (!z->scratch) return RD_MEMORY;
    z->scratch->size=size;
    uint32_t min=size>65557 ? size-65557 : 0;
    uint32_t end=size;
    for (;;) {
        // Usually the EOCD is exactly the last 22 bytes. With a comment,
        // scan backwards in blocks and overlap potential split signatures.
        uint32_t n=end-min;
        if (n>sizeof(z->scratch->input)) n=sizeof(z->scratch->input);
        if (end==size && n>512) n=512;
        uint32_t pos=end-n;
        int err=window(z,pos,n);
        if (err) return err;
        const uint8_t *data=z->scratch->input+(pos-z->scratch->begin);
        for (int i=(int)n-22;i>=0;--i) {
            const uint8_t *s=data+i;
            if (le32(s)!=0x06054b50 || pos+i+22+le16(s+20)!=size) continue;
            if (le32(s+4) || le16(s+8)!=le16(s+10)) return RD_FORMAT;
            z->count=le16(s+10);
            z->central=le32(s+16);
            if (!z->count || z->central>pos+i || le32(s+12)>pos+i-z->central) return RD_FORMAT;
            return z->count>ZIP_NAMES ? RD_LIMIT : RD_OK;
        }
        if (pos==min) return RD_FORMAT;
        end=pos+21;
    }
}

// A hash only chooses the probe sequence. Full, case-sensitive keys decide
// identity. Cap pathological collision chains even in untrusted archives.
static Name *probe(const Names *map, int scope, const char *key)
{
    uint32_t hash=rd_crc(scope,key,strlen(key));
    uint32_t step=(hash>>16)|1, mask=map->capacity-1;
    for (unsigned n=0; n<64; ++n,hash+=step) {
        Name *s=map->slots+(hash&mask);
        if (!s->offset || (s->scope==scope && !strcmp(map->pool+s->offset-1,key))) return s;
    }
    return NULL;
}

const Name *names_find(const Names *map, int scope, const char *key)
{
    const Name *s=map->count ? probe(map,scope,key) : NULL;
    return s && s->offset ? s : NULL;
}

static int grow(Names *map, rd_book_t *owner)
{
    Names next=*map;
    next.capacity=map->capacity ? 2*map->capacity : 32;
    next.slots=calloc(next.capacity,sizeof(Name));
    if (!next.slots) return RD_MEMORY;
    for (uint32_t i=0; i<map->capacity; ++i) {
        if (!(i%256) && rd_cancelled(owner)) {
            free(next.slots);
            return RD_CANCEL;
        }
        Name s=map->slots[i];
        if (!s.offset) continue;
        Name *slot=probe(&next,s.scope,map->pool+s.offset-1);
        if (!slot) {
            free(next.slots);
            return RD_LIMIT;
        }
        *slot=s;
    }
    free(map->slots);
    *map=next;
    return RD_OK;
}

int names_add(Names *map, rd_book_t *owner, int scope, const char *key, int value, const char *label)
{
    if (map->count>=(label ? RD_CHAPTERS : ZIP_NAMES)) {
        if (label && names_find(map,scope,key)) return RD_OK;
        return RD_LIMIT;
    }
    if (map->count*2==map->capacity) {
        int err=grow(map,owner);
        if (err) return err;
    }
    Name *slot=probe(map,scope,key);
    if (!slot) return RD_LIMIT;
    // Repeated navigation links are legal. The first label wins.
    if (slot->offset) return label ? RD_OK : RD_FORMAT;
    size_t len=strlen(key)+1, extra=label ? strlen(label)+1 : 0;
    size_t need=map->used+len+extra;
    if (need>map->allocated) {
        uint32_t cap=map->allocated ? 2*map->allocated : 1024;
        if (cap>2*1024*1024 || cap<need) return RD_LIMIT;
        char *data=realloc(map->pool,cap);
        if (!data) return RD_MEMORY;
        map->pool=data;
        map->allocated=cap;
    }
    *slot=(Name){map->used+1,scope,value};
    memcpy(map->pool+map->used,key,len);
    if (extra) memcpy(map->pool+map->used+len,label,extra);
    map->used=need;
    ++map->count;
    return RD_OK;
}

void names_free(Names *map)
{
    free(map->pool);
    free(map->slots);
    *map=(Names){0};
}

static int append_name(Zip *z, uint32_t index, uint32_t pos, size_t n)
{
    char s[ZIP_PATH];
    if (!n || n>=sizeof(s)) return RD_FORMAT;
    int err=take(z,pos,s,n);
    if (err) return err;
    s[n]=0;
    if (strlen(s) != n || *s == '/' || strchr(s, 92) || strchr(s, ':')
        || !strncmp(s, "../", 3) || strstr(s, "/../") || !strcmp(s, "..")
        || (n >= 3 && !strcmp(s+n-3, "/.."))) return RD_FORMAT;
    z->entries[index].name=z->paths.used;
    return names_add(&z->paths,z->owner,0,s,index,NULL);
}

int zip_open(Zip *z, FILE *file, uint32_t size)
{
    z->file = file;
    int err = directory(z, size);
    if (err) return err;
    z->entries = calloc(z->count, sizeof(*z->entries));
    if (!z->entries) return RD_MEMORY;
    uint32_t pos=z->central;
    for (uint32_t i = 0; i < z->count; ++i) {
        if (!(i%32) && rd_cancelled(z->owner)) return RD_CANCEL;
        uint8_t h[46];
        err=take(z,pos,h,sizeof(h));
        if (err) return err;
        if (le32(h) != 0x02014b50) return RD_FORMAT;
        ZipEntry *e = &z->entries[i];
        e->flags = le16(h+8);
        e->method = le16(h+10);
        e->crc = le32(h+16);
        e->packed = le32(h+20);
        e->size = le32(h+24);
        e->local = le32(h+42);
        if (e->local >= z->central || e->packed > z->central-e->local) return RD_FORMAT;
        pos+=sizeof(h);
        err = append_name(z, i, pos, le16(h+28));
        if (err) return err;
        pos+=le16(h+28)+le16(h+30)+le16(h+32);
        if (pos>size) return RD_FORMAT;
    }
    return RD_OK;
}

int zip_lookup(const Zip *z, const char *path)
{
    const Name *s=names_find(&z->paths,0,path);
    return s ? s->value : -1;
}

static int stream(Zip *z, const ZipEntry *e, uint32_t pos, ZipSink sink, void *ctx)
{
    Scratch *s=z->scratch;
    uint32_t left = e->packed, total = 0, crc = 0;
    size_t input = 0, at = 0;
    tinfl_init(&s->inflater);
    while (true) {
        if (rd_cancelled(z->owner)) return RD_CANCEL;
        if (!input && left) {
            int err=window(z,pos,left);
            if (err) return err;
            input=s->end-pos;
            if (input>left) input=left;
            at=pos-s->begin;
            pos+=input;
            left-=input;
        }
        size_t offset = total % TINFL_LZ_DICT_SIZE;
        size_t n = input, out = TINFL_LZ_DICT_SIZE - offset;
        const uint8_t *data = s->output + offset;
        tinfl_status status = TINFL_STATUS_DONE;
        if (e->method == 8) {
            unsigned flags=left ? TINFL_FLAG_HAS_MORE_INPUT : 0;
            if (e->size<TINFL_LZ_DICT_SIZE) flags|=TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF;
            status = tinfl_decompress(&s->inflater, s->input+at, &n, s->output,
                                      s->output+offset, &out, flags);
            if (status < 0) return RD_FORMAT;
        } else {
            data = s->input+at;
            out = input;
            if (left) status = TINFL_STATUS_NEEDS_MORE_INPUT;
        }
        at += n;
        input -= n;
        if (out > e->size - total) return RD_FORMAT;
        total += out;
        crc = rd_crc(crc, data, out);
        if (out) {
            int err = sink(ctx, data, out);
            if (err) return err;
        }
        if (status == TINFL_STATUS_DONE) break;
        if (!out && !n) return RD_FORMAT;
    }
    return total == e->size && !left && !input && e->crc == crc ? RD_OK : RD_FORMAT;
}

int zip_read(Zip *z, int index, ZipSink sink, void *ctx)
{
    if (index < 0 || (uint32_t)index >= z->count) return RD_FORMAT;
    const ZipEntry *e = &z->entries[index];
    if ((e->flags & 1) || (e->method && e->method != 8)) return RD_FORMAT;
    if (e->size > 32*1024*1024 || e->size > RD_MAX_BYTES - z->expanded) return RD_LIMIT;
    z->expanded += e->size;
    uint8_t h[30];
    int err=take(z,e->local,h,sizeof(h));
    if (err) return err;
    if (le32(h) != 0x04034b50 || le16(h+8) != e->method || (le16(h+6) & 1)) return RD_FORMAT;
    uint32_t start = e->local + sizeof(h) + le16(h+26) + le16(h+28);
    if (start > z->central || e->packed > z->central - start) return RD_FORMAT;
    // Match the complete local filename, including its declared length.
    const char *name=z->paths.pool+e->name;
    size_t length=le16(h+26);
    if (length!=strlen(name)) return RD_FORMAT;
    char local[ZIP_PATH];
    err=take(z,e->local+sizeof(h),local,length);
    if (err) return err;
    if (memcmp(local,name,length)) return RD_FORMAT;
    // Keep one workspace per archive. Only circular streams can refer to
    // bytes before the beginning of this entry's output dictionary.
    if (e->method && e->size>=TINFL_LZ_DICT_SIZE)
        memset(z->scratch->output,0,sizeof(z->scratch->output));
    return stream(z,e,start,sink,ctx);
}

void zip_free(Zip *z)
{
    free(z->entries);
    names_free(&z->paths);
    free(z->scratch);
}
