#pragma once
#include <stdlib.h>
void *reader_test_malloc(size_t size);
void *reader_test_calloc(size_t count, size_t size);
void *reader_test_realloc(void *p, size_t size);
void reader_test_free(void *p);
#define malloc reader_test_malloc
#define calloc reader_test_calloc
#define realloc reader_test_realloc
#define free reader_test_free
