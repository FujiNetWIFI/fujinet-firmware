#include "JPEGMarker.h"

JPEG_MARKER read_marker_after_prefix(ImageReader &reader)
{
    int code;
    do
    {
        code = reader.get();
    } while (code == kJPEGMarkerPrefix);
    return static_cast<JPEG_MARKER>(code); // get() gives -1 at the end, as END_OF_STREAM
}

JPEG_MARKER next_marker(ImageReader &reader)
{
    for (;;)
    {
        int byte = reader.get();
        if (byte < 0)
            return JPEG_MARKER::END_OF_STREAM;
        if (byte != kJPEGMarkerPrefix)
            continue;
        JPEG_MARKER marker = read_marker_after_prefix(reader);
        if (marker != JPEG_MARKER::NONE)
            return marker;
    }
}

IMAGE_ERROR read_segment_length(ImageReader &reader, size_t *bodyLen)
{
    SegmentLength segment;
    if (reader.readn(reinterpret_cast<uint8_t *>(&segment), sizeof(segment)) !=
        sizeof(segment))
        return IMAGE_ERROR::TRUNCATED;
    size_t length = segment.length;
    if (length < sizeof(segment))
        return IMAGE_ERROR::CORRUPT;
    *bodyLen = length - sizeof(segment);
    return IMAGE_ERROR::NONE;
}
