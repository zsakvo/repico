#include "internal.h"
#include <strings.h>

static const uint16_t gbk[126 * 190] = {
#include "gbk.inc"
};

// Malformed input consumes just one byte, so a damaged sequence cannot hide
// the following newline or ASCII character.
size_t rd_decode(const uint8_t *p, size_t n, uint32_t *cp)
{
    *cp = 0xfffd;
    if (!n) return 0;
    uint8_t a = *p;
    if (a < 128) {
        *cp = a;
        return 1;
    }
    size_t len = a < 0xc2 || a > 0xf4 ? 0 : a < 0xe0 ? 2 : a < 0xf0 ? 3 : 4;
    if (!len || n < len) return 1;
    uint32_t v = a & (127 >> len);
    for (size_t i = 1; i < len; ++i) {
        if ((p[i] & 192) != 128) return 1;
        v = (v << 6) | (p[i] & 63);
    }
    if ((len == 3 && v < 0x800) || (len == 4 && v < 0x10000)
        || (v >= 0xd800 && v <= 0xdfff) || v > 0x10ffff) return 1;
    *cp = v;
    return len;
}

size_t rd_encode(uint32_t cp, char out[4])
{
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
    if (cp < 128) {
        out[0] = (char)cp;
        return 1;
    }
    size_t len = cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    for (size_t i = len - 1; i; --i) {
        out[i] = (char)(128 | (cp & 63));
        cp >>= 6;
    }
    out[0] = (char)((len == 2 ? 192 : len == 3 ? 224 : 240) | cp);
    return len;
}

void rd_copy(char *dst, size_t size, const char *src)
{
    if (!size) return;
    size_t used = 0, lim = size - 1;
    while (used < lim) {
        unsigned char ch = (unsigned char)src[used];
        if (!ch) {
            dst[used] = 0;
            return;
        }
        if (ch >= 128) break;
        dst[used++] = (char)ch;
    }
    if (used == lim) {
        dst[used] = 0;
        return;
    }
    src += used;
    size_t left = strlen(src);
    while (left) {
        uint32_t cp;
        size_t n = rd_decode((const uint8_t *)src, left, &cp);
        if (cp != 0xfffd) {
            if (used + n > lim) break;
            memcpy(dst + used, src, n);
            used += n;
        } else {
            if (used + 3 > lim) break;
            memcpy(dst + used, "\xef\xbf\xbd", 3);
            used += 3;
        }
        left -= n;
        src += n;
    }
    dst[used] = 0;
}

static bool number(uint32_t c)
{
    if (c >= '0' && c <= '9') return true;
    switch (c) {
        case ' ': case 0x3007: case 0x96f6: case 0x4e00: case 0x4e8c:
        case 0x4e09: case 0x56db: case 0x4e94: case 0x516d: case 0x4e03:
        case 0x516b: case 0x4e5d: case 0x5341: case 0x767e: case 0x5343:
        case 0x4e07: case 0x842c: case 0x4e24: case 0x5169: case 0x58f9:
        case 0x8d30: case 0x53c1: case 0x8086: case 0x4f0d: case 0x9646:
        case 0x67d2: case 0x634c: case 0x7396: case 0x62fe: return true;
        default: return false;
    }
}

// Ordinary prose dominates TXT indexing. Only normalize potential headings.
// Chinese full-width punctuation, spaces and Roman numerals still take the
// normalizer path. Leading ASCII whitespace can be skipped without decoding.
static bool could_be_heading(char *line)
{
    const unsigned char *p = (const unsigned char *)line;
    while (*p && ascii_space(*p)) ++p;
    if (!*p) {
        line[0] = 0;
        return false;
    }
    if (*p < 128) return strchr("#[(pPcCvVbBeE", *p) != NULL;
    if (*p == 0xef || *p == 0xe3) return true;
    if (!p[1] || !p[2]) return false;
    switch ((p[0] << 16) | (p[1] << 8) | p[2]) {
        case 0xe7acac: // 第
        case 0xe5ba8f: // 序
        case 0xe5898d: // 前
        case 0xe6a594: // 楔
        case 0xe5bc95: // 引
        case 0xe5b0be: // 尾
        case 0xe5908e: // 后
        case 0xe5be8c: // 後
        case 0xe795aa: // 番
        case 0xe7bb88: // 终
        case 0xe7b582: // 終
            return true;
        default: return false;
    }
}

static bool heading(char *line)
{
    if (!could_be_heading(line)) return false;
    char folded[RD_TITLE];
    size_t len = strlen(line), pos = 0, k = 0;
    while (pos < len && k + 4 < sizeof(folded)) {
        uint32_t c;
        pos += rd_decode((const uint8_t *)line + pos, len - pos, &c);
        if (c >= 0xff01 && c <= 0xff5e) c -= 0xfee0;
        if (c == 0x3000 || c == '\t') c = ' ';
        if (c == ' ' && (!k || folded[k - 1] == ' ')) continue;
        k += rd_encode(c, folded + k);
    }
    if (k && folded[k - 1] == ' ') --k;
    folded[k] = 0;
    rd_copy(line, RD_TITLE, folded);
    char *s = folded;
    while (*s && strchr("#[ (", *s)) ++s;
    const char *const special[] = {
        "序", "前言", "楔子", "序言", "序章", "引子", "尾声", "尾聲", "后记", "後記",
        "番外", "终章", "終章", "prologue", "epilogue", "preface"
    };
    for (size_t i = 0; i < sizeof(special)/sizeof(*special); ++i) {
        size_t n = strlen(special[i]);
        if (!strncasecmp(s, special[i], n) && (!s[n] || strchr(" :.-", s[n]))) return true;
    }
    const char *const english[] = {"chapter", "part", "volume", "book"};
    for (size_t i = 0; i < sizeof(english)/sizeof(*english); ++i) {
        size_t n = strlen(english[i]);
        if (strncasecmp(s, english[i], n)) continue;
        s += n;
        while (*s == ' ') ++s;
        if (ascii_digit((unsigned char)*s)) return true;
        size_t roman = strspn(s,"IVXLCDMivxlcdm");
        if (roman && !ascii_alpha((unsigned char)s[roman])) return true;
        const char *const words[] = {"one","two","three","four","five","six","seven",
                                     "eight","nine","ten","eleven","twelve","thirteen",
                                     "fourteen","fifteen","sixteen","seventeen","eighteen",
                                     "nineteen","twenty","thirty","forty","fifty","sixty",
                                     "seventy","eighty","ninety"};
        for (size_t k=0; k<sizeof(words)/sizeof(*words); ++k) {
            size_t m = strlen(words[k]);
            if (!strncasecmp(s,words[k],m) && !ascii_alpha((unsigned char)s[m])) return true;
        }
        return false;
    }
    if (strncmp(s, "第", 3)) return false;
    s += 3;
    bool seen = false;
    for (size_t rem = strlen(s); rem;) {
        uint32_t c;
        size_t n = rd_decode((const uint8_t *)s, rem, &c);
        if (!number(c)) {
            // 章、回、节、節、卷、篇、部、集、幕
            return seen && (c == 0x7ae0 || c == 0x56de || c == 0x8282 || c == 0x7bc0
                   || c == 0x5377 || c == 0x7bc7 || c == 0x90e8 || c == 0x96c6 || c == 0x5e55);
        }
        seen |= c != ' ';
        s += n;
        rem -= n;
    }
    return false;
}

typedef enum { UTF8, GBK, UTF16LE, UTF16BE } Charset;
static Charset detect(const uint8_t *s, size_t n, unsigned *skip)
{
    if (n >= 2 && ((s[0] == 255 && s[1] == 254) || (s[0] == 254 && s[1] == 255))) {
        *skip = 2;
        return s[0] == 255 ? UTF16LE : UTF16BE;
    }
    if (n >= 3 && !memcmp(s, "\xef\xbb\xbf", 3)) {
        *skip = 3;
        return UTF8;
    }
    size_t bad = 0, valid = 0;
    for (size_t i = 0; i < n;) {
        uint32_t c;
        // A split UTF-8 code point at the sample boundary is not evidence
        // of a different encoding. Ignore that incomplete suffix only.
        if (n == RD_WINDOW && n-i < 4 && s[i] >= 0xc2 && s[i] <= 0xf4) {
            size_t need = s[i] < 0xe0 ? 2 : s[i] < 0xf0 ? 3 : 4;
            if (need > n-i) {
                size_t j = i+1;
                while (j<n && (s[j] & 192)==128) ++j;
                if (j==n) break;
            }
        }
        size_t k = rd_decode(s+i, n-i, &c);
        if (s[i] >= 128) {
            if (k == 1) ++bad;
            else ++valid;
        }
        i += k;
    }
    return bad >= 2 && bad > valid / 3 ? GBK : UTF8;
}

static size_t convert(Charset enc, const uint8_t *s, size_t n, uint32_t *cp)
{
    *cp = 0xfffd;
    if (enc == GBK) {
        if (s[0] < 128) *cp = s[0];
        else if (s[0] == 128) *cp = 0x20ac;
        else if (n >= 2 && s[0] < 255 && s[1] >= 64 && s[1] < 255 && s[1] != 127) {
            *cp = gbk[(s[0]-129)*190 + s[1]-64 - (s[1] > 127)];
            return 2;
        }
        return 1;
    }
    if (n < 2) return 1;
    unsigned lo = enc == UTF16BE, hi = 1 - lo;
    *cp = s[lo] | (s[hi] << 8);
    if (*cp >= 0xd800 && *cp < 0xdc00 && n >= 4) {
        uint32_t trail = s[2+lo] | (s[2+hi] << 8);
        if (trail >= 0xdc00 && trail < 0xe000) {
            *cp = 0x10000 + ((*cp - 0xd800) << 10) + (trail - 0xdc00);
            return 4;
        }
    }
    return 2;
}

static int transcode(rd_book_t *b, const char *dst, Charset enc, unsigned skip)
{
    FILE *out = fopen(dst, "wb");
    if (!out) return RD_IO;
    uint8_t *buffer = b->window;
    char stack_out[512];
    char *heap_out = malloc(4096);
    char *outbuf = heap_out ? heap_out : stack_out;
    size_t out_cap = heap_out ? 4096 : sizeof(stack_out), out_used = 0;
    size_t len = 0;
    int result = fseek(b->file, skip, SEEK_SET) ? RD_IO : RD_OK;
    while (!result) {
        if (rd_cancelled(b)) {
            result=RD_CANCEL;
            break;
        }
        len += fread(buffer + len, 1, RD_WINDOW - len, b->file);
        bool last = len < RD_WINDOW;
        size_t i = 0;
        while (i < len && (last || i + 4 <= len)) {
            uint32_t cp;
            i += convert(enc, buffer+i, len-i, &cp);
            if (out_used + 4 > out_cap) {
                if (fwrite(outbuf, 1, out_used, out) != out_used) {
                    result = RD_IO;
                    break;
                }
                out_used = 0;
            }
            size_t k = rd_encode(cp, outbuf + out_used);
            if (b->index.text_bytes + k > RD_MAX_BYTES) {
                result = RD_LIMIT;
                break;
            }
            out_used += k;
            b->index.text_bytes += k;
        }
        if (last) break;
        len -= i;
        memmove(buffer, buffer+i, len);
    }
    if (!result && out_used && fwrite(outbuf, 1, out_used, out) != out_used) result = RD_IO;
    free(heap_out);
    if (fclose(out) || ferror(b->file)) return RD_IO;
    if (result) return result;
    fclose(b->file);
    b->file = fopen(dst, "rb");
    b->index.converted = 1;
    return b->file ? RD_OK : RD_IO;
}

static int inspect_line(rd_book_t *b, char line[RD_TITLE], size_t len,
                        uint32_t start, uint32_t skip, bool *seen_heading)
{
    if (!len) return RD_OK;
    if (len < RD_TITLE) {
        line[len] = 0;
        if (heading(line)) {
            bool first = !*seen_heading;
            *seen_heading = true;
            // Front matter is part of chapter zero. A separate synthetic
            // entry here would shift every numbered chapter by one.
            if (first && b->index.chapters) {
                rd_copy(b->chapters[0].title,RD_TITLE,line);
                return RD_OK;
            }
            return rd_add_chapter(b,start,line);
        }
        if (!line[0]) return RD_OK;
    }
    return b->index.chapters ? RD_OK : rd_add_chapter(b,skip,b->index.title);
}

int rd_txt(rd_book_t *b, const char *dst, bool cold)
{
    if (cold) {
        int err = rd_file_size(b->file, &b->index.size);
        if (err) return err;
        b->index.digest = UINT64_C(14695981039346656037);
    }
    unsigned skip = 0;
    size_t n = fread(b->window, 1, RD_WINDOW, b->file);
    if (n != (b->index.size < RD_WINDOW ? b->index.size : RD_WINDOW)) return RD_IO;
    Charset enc = detect(b->window, n, &skip);
    if (enc != UTF8) {
        if (cold) return RD_END;
        int err = transcode(b, dst, enc, skip);
        if (err) return err;
        skip = 0;
        n = 0;
    } else b->index.text_bytes = b->index.size;
    char line[RD_TITLE];
    uint32_t start = skip, pos = 0;
    size_t len = 0;
    bool nonblank = false, seen_heading = false;
    while (pos < b->index.text_bytes) {
        if (rd_cancelled(b)) return RD_CANCEL;
        if (!n) {
            uint32_t remain = b->index.text_bytes - pos;
            n = remain > RD_WINDOW ? RD_WINDOW : remain;
            if (fread(b->window,1,n,b->file) != n) return RD_IO;
        }
        if (cold) {
            b->index.crc = rd_crc(b->index.crc,b->window,n);
            b->index.digest = rd_digest_block(b->index.digest,b->window,n);
        }
        if (b->index.converted) b->index.text_crc = rd_crc(b->index.text_crc, b->window, n);
        else b->index.text_crc = b->index.crc;
        if (memchr(b->window,0,n)) return RD_FORMAT;
        // Search for each delimiter only once, including CR-only files and
        // CRLF pairs split across blocks. Bound temporary title storage.
        const uint8_t *p = b->window + (pos ? 0 : skip);
        const uint8_t *end = b->window+n;
        const uint8_t *cr = memchr(p,'\r',end-p), *lf = memchr(p,'\n',end-p);
        while (p<end) {
            const uint8_t *stop = cr && (!lf || cr<lf) ? cr : lf ? lf : end;
            size_t count = stop-p;
            if (!nonblank && !b->index.chapters) {
                const uint8_t *q = p;
                while (q < stop && ascii_space(*q)) ++q;
                nonblank = q < stop;
            }
            if (len+count < sizeof(line)) memcpy(line+len,p,count);
            len += count;
            if (stop == end) break;
            int err = inspect_line(b,line,nonblank || b->index.chapters ? len : 0,start,skip,&seen_heading);
            if (err) return err;
            p = stop+1;
            start = pos+(uint32_t)(p-b->window);
            len = 0;
            nonblank = false;
            if (stop==cr) cr = memchr(p,'\r',end-p);
            else lf = memchr(p,'\n',end-p);
        }
        pos += n;
        n = 0;
    }
    int err = inspect_line(b,line,nonblank || b->index.chapters ? len : 0,start,skip,&seen_heading);
    if (err) return err;
    return b->index.chapters && !ferror(b->file) ? RD_OK : RD_FORMAT;
}
