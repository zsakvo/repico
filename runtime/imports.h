#pragma once
#include "manifest.h"
#include "cJSON.h"
typedef struct ImportState ImportState;
const char *import_run(ImportState **state,const Manifest *m,const unsigned char identity[32],
    const char *origin,const char *method,const cJSON *args,const char *stream,cJSON **value);
void import_close(ImportState *state);

// Publish a validated, host-staged whole file. Only a plain leaf name is accepted.
bool import_name(const char *name);
const char *import_file(const char *stream,const char *name,cJSON **value);
