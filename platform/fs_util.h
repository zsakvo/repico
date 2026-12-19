#pragma once
#include <errno.h>
#include <stdbool.h>
#include <sys/stat.h>

#ifdef ESP_PLATFORM
#ifndef lstat
#define lstat stat
#endif
#endif

static inline int fs_lstat(const char *path, struct stat *st)
{
    return lstat(path, st);
}

static inline bool fs_is_dir(const char *path)
{
    struct stat st;
    return !fs_lstat(path, &st) && S_ISDIR(st.st_mode);
}

static inline bool fs_ensure_dir(const char *path, mode_t mode)
{
    if (mkdir(path, mode) && errno != EEXIST) return false;
    return fs_is_dir(path);
}

static inline bool fs_is_absent(const char *path)
{
    struct stat st;
    return fs_lstat(path, &st) && errno == ENOENT;
}

static inline bool fs_is_reg_single(const char *path, struct stat *st)
{
    if (fs_lstat(path, st) || !S_ISREG(st->st_mode)) return false;
#ifndef ESP_PLATFORM
    if (st->st_nlink != 1) return false;
#endif
    return true;
}
