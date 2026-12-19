#pragma once
#include "runtime.h"

enum {
    SDK_NETWORK=1u, SDK_COVER_WRITE=2u, SDK_FONT_INSTALL=4u,
    SDK_LIBRARY_READ=8u, SDK_ACCOUNT=16u, SDK_BOOK_IMPORT=32u,
    SDK_FONT_MANAGE=64u, SDK_READING=128u, SDK_DICTIONARY=256u, SDK_STANDBY=512u,
    SDK_AVAILABLE=1023u,
    SDK_ORIGINS=24
};

typedef struct Manifest {
    char name[96], dir[RD_PATH], id[96], storage[RD_PATH];
    unsigned kb;
    bool owns_keys;
    unsigned permissions, required, origin_count;
    char origins[SDK_ORIGINS][96];
    char icon[32], detail[64], version[32];
    unsigned char digest[32];
} Manifest;

// Read metadata only. No authority is conveyed by a card or a package name.
int manifest_read(const char *path, Manifest *out);
bool manifest_id(const char *id);
bool manifest_allows_url(const Manifest *m,const char *url);
int manifest_prepare(const char *path, Manifest *out);
int manifest_grant(const Manifest *m,unsigned permissions);
void manifest_revoke(void);
int manifest_authorize(Manifest *m,const char *source);
