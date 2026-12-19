// Project-local low-level decoder configuration. No ZIP writer or zlib API.
#pragma once
#define MINIZ_NO_TIME
#define MINIZ_NO_STDIO
#define MINIZ_USE_UNALIGNED_LOADS_AND_STORES 0
#define MINIZ_HAS_64BIT_REGISTERS 0
// ESP32-S3 ROM exports older tinfl symbols with a different state layout.
// Rename all exported functions before both the declarations and definitions.
#define tinfl_decompress pico_next_tinfl_decompress
#define tinfl_decompress_mem_to_heap pico_next_tinfl_decompress_mem_to_heap
#define tinfl_decompress_mem_to_mem pico_next_tinfl_decompress_mem_to_mem
#define tinfl_decompress_mem_to_callback pico_next_tinfl_decompress_mem_to_callback
#define tinfl_decompressor_alloc pico_next_tinfl_decompressor_alloc
#define tinfl_decompressor_free pico_next_tinfl_decompressor_free
#include "miniz_tinfl.h"
