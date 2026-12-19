#pragma once
#include "manifest.h"
#include "cJSON.h"
const char *extension_run(const Manifest *m,const char *method,const cJSON *args,cJSON **value);
