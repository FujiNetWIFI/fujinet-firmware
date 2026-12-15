#ifndef IMAGE_DECODER_H
#define IMAGE_DECODER_H

#include "ImageError.h"
#include "ImageReader.h"
#include "RowSink.h"

#include <cstddef>
#include <cstdint>
#include <memory>

class ImageDecoder
{
public:
    virtual ~ImageDecoder() = default;

    // Pushes every row of the image to the sink.
    virtual IMAGE_ERROR decode(ImageReader &reader, RowSink &sink) = 0;

    // The decoder for a stream that starts with these bytes, or nullptr.
    static std::unique_ptr<ImageDecoder> forSignature(const uint8_t *head, size_t len);
};

#endif // IMAGE_DECODER_H
