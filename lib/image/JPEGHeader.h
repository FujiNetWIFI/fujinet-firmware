#ifndef JPEG_HEADER_H
#define JPEG_HEADER_H

#include "ImageError.h"
#include "ImageMemory.h"
#include "ImageReader.h"
#include "JPEGMarker.h"
#include "Orientation.h"

#include <cstddef>
#include <cstdint>

// The marker segments from SOI up to and including the first SOS header. APPn, COM and other
// segments nobody needs are dropped; of an EXIF segment only the orientation is kept.
class JPEGHeader
{
public:
    // Reads from reader until the first SOS header has been kept.
    IMAGE_ERROR read(ImageReader &reader);
    // Would the ROM TJpgDec accept this? Mirrors the checks in its jd_prepare.
    bool romAccepts() const;

    const uint8_t *data() const { return _buffer.get(); }
    size_t size() const { return _size; }
    Orientation orientation() const { return _orientation; }

private:
    IMAGE_ERROR append(const uint8_t *data, size_t count);
    IMAGE_ERROR keep_segment(ImageReader &reader, JPEG_MARKER marker, size_t bodyLen);

    ImageBuffer<uint8_t> _buffer;
    size_t _size = 0;
    size_t _capacity = 0;
    Orientation _orientation;
};

#endif // JPEG_HEADER_H
