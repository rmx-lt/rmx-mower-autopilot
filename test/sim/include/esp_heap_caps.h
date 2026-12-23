#pragma once
#include <stddef.h>
#include <stdint.h>
#define MALLOC_CAP_8BIT 4
#define MALLOC_CAP_SPIRAM 1024
#define MALLOC_CAP_INTERNAL 2048
#define MALLOC_CAP_RETENTION 16384
#define MALLOC_CAP_RTCRAM 32768
typedef struct { size_t total_free_bytes, largest_free_block, minimum_free_bytes; } multi_heap_info_t;
void heap_caps_get_info(multi_heap_info_t *out, uint32_t kind);
size_t heap_caps_get_total_size(uint32_t kind);
void *heap_caps_malloc(size_t size, uint32_t kind);
size_t heap_caps_get_free_size(uint32_t kind);
