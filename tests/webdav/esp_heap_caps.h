// Stand-in for ESP-IDF's esp_heap_caps.h: one heap serves every capability.
#pragma once
#include <cstddef>
#include <cstdlib>

#define MALLOC_CAP_DMA 1
#define MALLOC_CAP_SPIRAM 2
#define MALLOC_CAP_DEFAULT 4

inline size_t heap_caps_get_largest_free_block(unsigned) { return 100000; }
inline void *heap_caps_malloc(size_t size, unsigned) { return malloc(size); }
inline void *heap_caps_malloc_prefer(size_t size, size_t, ...) { return malloc(size); }
inline void heap_caps_free(void *memory) { free(memory); }
