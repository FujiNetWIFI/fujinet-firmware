// Stand-in for ESP-IDF's esp_heap_caps.h: one heap serves every capability.
#pragma once
#include <cstddef>
#include <cstdlib>

#define MALLOC_CAP_DMA 1
#define MALLOC_CAP_SPIRAM 2
#define MALLOC_CAP_DEFAULT 4
#define MALLOC_CAP_INTERNAL 8
#define MALLOC_CAP_8BIT 16

inline size_t heap_free = 100000;
inline size_t heap_last_malloc = 0;

inline size_t heap_caps_get_free_size(unsigned) { return heap_free; }
inline size_t heap_caps_get_largest_free_block(unsigned) { return heap_free; }
inline void *heap_caps_malloc(size_t size, unsigned)
{
    heap_last_malloc = size;
    return malloc(size);
}
inline void *heap_caps_malloc_prefer(size_t size, size_t, ...) { return malloc(size); }
inline void heap_caps_free(void *memory) { free(memory); }
