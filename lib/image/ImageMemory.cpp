#include "ImageMemory.h"

#include <cstdlib>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

void *image_alloc(size_t bytes)
{
#ifdef ESP_PLATFORM
    return heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM);
#else
    return calloc(1, bytes);
#endif
}

void image_free(void *ptr)
{
#ifdef ESP_PLATFORM
    heap_caps_free(ptr);
#else
    free(ptr);
#endif
}
