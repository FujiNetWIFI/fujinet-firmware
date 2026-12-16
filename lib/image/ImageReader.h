#ifndef IMAGE_READER_H
#define IMAGE_READER_H

#include "ImageError.h"
#include "ImageMemory.h"
#include "ImageSource.h"

#include <cstddef>
#include <cstdint>

// Buffered reader over an ImageSource for the decoders. Reads as end of stream
// once kMaxImageBytes have been delivered.
class ImageReader
{
public:
    explicit ImageReader(ImageSource &source, size_t capacity = 1460);
    ImageReader(const ImageReader &) = delete;
    ImageReader &operator=(const ImageReader &) = delete;

    // NO_MEMORY if the read buffer could not be allocated.
    IMAGE_ERROR status() const { return _buffer ? IMAGE_ERROR::NONE : IMAGE_ERROR::NO_MEMORY; }
    // The source had more than kMaxImageBytes.
    bool overLimit() const { return _overLimit; }
    // Fewer than count only at end of stream.
    size_t readn(uint8_t *dest, size_t count);
    // -1 at end of stream.
    int get()
    {
        if (_pos < _len)
            return _buffer[_pos++];
        return get_refilled();
    }
    size_t skip(size_t count);
    // Buffered bytes, refilling when empty; *avail is 0 at end of stream.
    const uint8_t *window(size_t *avail);
    void consume(size_t count) { _pos += count; }

private:
    int get_refilled();

    ImageSource &_source;
    ImageBuffer<uint8_t> _buffer;
    size_t _capacity;
    size_t _pos = 0;
    size_t _len = 0;
    size_t _total = 0;
    bool _overLimit = false;
};

#endif // IMAGE_READER_H
