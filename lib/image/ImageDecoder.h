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

    // Every row reached the sink even though decode() returned an error (a damaged or
    // truncated JPEG), so the picture is as good as it will get.
    bool rowsComplete() const { return _rowsComplete; }

    // The decoder for a stream that starts with these bytes, or nullptr.
    static std::unique_ptr<ImageDecoder> forSignature(const uint8_t *head, size_t len);

protected:
    bool _rowsComplete = false;
};

#endif // IMAGE_DECODER_H
