#include "Canvas.h"

IMAGE_ERROR Canvas::alloc(int width, int height, CANVAS_KIND kind)
{
    _width = width;
    _height = height;
    _kind = kind;
    _pixels = image_buffer<uint8_t>(static_cast<size_t>(width) * height * bytesPerPixel());
    return _pixels ? IMAGE_ERROR::NONE : IMAGE_ERROR::NO_MEMORY;
}
