#ifndef CANVAS_H
#define CANVAS_H

#include "ImageError.h"
#include "ImageMemory.h"

#include <cstddef>
#include <cstdint>

enum class CANVAS_KIND : uint8_t
{
    RGB,  // 3 bytes per pixel
    GRAY, // 1 byte per pixel, the luma of the RGB the resampler produced
};

// The target-resolution image, and the only whole-image buffer besides the packet.
class Canvas
{
public:
    // Zero-filled, so black.
    IMAGE_ERROR alloc(int width, int height, CANVAS_KIND kind);

    int width() const { return _width; }
    int height() const { return _height; }
    CANVAS_KIND kind() const { return _kind; }
    int bytesPerPixel() const { return _kind == CANVAS_KIND::RGB ? 3 : 1; }
    uint8_t *data() { return _pixels.get(); }
    const uint8_t *data() const { return _pixels.get(); }
    uint8_t *row(int rowY) { return _pixels.get() + static_cast<size_t>(rowY) * _width * bytesPerPixel(); }
    const uint8_t *row(int rowY) const { return _pixels.get() + static_cast<size_t>(rowY) * _width * bytesPerPixel(); }

private:
    int _width = 0;
    int _height = 0;
    CANVAS_KIND _kind = CANVAS_KIND::RGB;
    ImageBuffer<uint8_t> _pixels;
};

// Rec. 601 luma of an RGB pixel, rounded.
inline uint8_t luma_of(const uint8_t *rgb)
{
    return static_cast<uint8_t>((19595u * rgb[0] + 38470u * rgb[1] + 7471u * rgb[2] + 32768u) >> 16);
}

#endif // CANVAS_H
