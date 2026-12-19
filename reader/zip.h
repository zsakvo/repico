#pragma once
#include "internal.h"

static inline uint32_t rd_be16(const uint8_t *p)
{
    return ((uint32_t)p[0]<<8) | p[1];
}

static inline uint32_t rd_be32(const uint8_t *p)
{
    return (rd_be16(p)<<16) | rd_be16(p+2);
}

enum { ZIP_NAMES = 32768, ZIP_PATH = 512 };
// Keys and label texts are pooled, so slot offsets survive realloc.
typedef struct {
    uint32_t offset; // 1-based, zero means vacant
    uint16_t scope;  // ZIP entry for navigation fragments
    int16_t value;   // ZIP ordinal 0..32767, -1 for unresolved OPF IDs
} Name;

typedef struct {
    Name *slots;
    char *pool;
    uint32_t count, capacity, used, allocated;
} Names;

int names_add(Names *names, rd_book_t *owner, int scope, const char *key, int value, const char *label);
const Name *names_find(const Names *names, int scope, const char *key);
void names_free(Names *names);

typedef struct {
    uint32_t crc, size, packed, local, name;
    uint16_t method, flags;
} ZipEntry;
typedef struct {
    FILE *file;
    rd_book_t *owner;
    uint32_t count, expanded, central;
    ZipEntry *entries;
    Names paths;
    struct Scratch *scratch;
} Zip;

typedef int (*ZipSink)(void *, const uint8_t *, size_t);
int zip_open(Zip *z, FILE *file, uint32_t size);
void rd_place_page(rd_book_t *b,Zip *z);
int zip_image(Zip *z, int entry, const char *dir, char out[RD_PATH], int *width, int *height);
int zip_lookup(const Zip *z, const char *path);
int zip_read(Zip *z, int index, ZipSink sink, void *context);
void zip_free(Zip *z);
