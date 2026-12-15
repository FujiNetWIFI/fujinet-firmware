#ifndef IMAGE_SOURCE_H
#define IMAGE_SOURCE_H

#include <cstddef>
#include <cstdint>

// A byte stream with no seek and no length, like an HTTP body.
class ImageSource
{
public:
    virtual ~ImageSource() = default;
    // Returns 0 at end of stream.
    virtual size_t read(uint8_t *buf, size_t max) = 0;
};

#endif // IMAGE_SOURCE_H
