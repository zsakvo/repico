#pragma once
#include "catalog.h"

typedef struct { int installed, existing, failed; } AppStats;

bool app_move(const char *src, const char *dst); // exclusive, never replaces

// Firmware-owned PK1 resource only. No package loader for untrusted removable media.
int app_install(Catalog *catalog, const char *sd, const uint8_t *packed, size_t size,
                bool (*present)(void *), void *context, AppStats *stats);
