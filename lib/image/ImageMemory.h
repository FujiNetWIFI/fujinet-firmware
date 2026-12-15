#ifndef IMAGE_MEMORY_H
#define IMAGE_MEMORY_H

#include <cstddef>
#include <memory>

// Zero-filled; nullptr on failure. PSRAM only on the ESP: internal DRAM is too scarce.
void *image_alloc(size_t bytes);
void image_free(void *ptr);

struct ImageFree
{
    void operator()(void *ptr) const { image_free(ptr); }
};

// Owns a block from image_alloc; empty after a failed allocation.
template <typename T> using ImageBuffer = std::unique_ptr<T[], ImageFree>;

template <typename T> ImageBuffer<T> image_buffer(size_t count)
{
    return ImageBuffer<T>(static_cast<T *>(image_alloc(count * sizeof(T))));
}

#endif // IMAGE_MEMORY_H
