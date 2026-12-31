#ifndef JPEG_MARKER_H
#define JPEG_MARKER_H

#include "ImageError.h"
#include "ImageReader.h"
#include "global_types.h"

#include <cstddef>
#include <cstdint>

// Every marker is an FF byte, then its code.
constexpr int kJPEGMarkerPrefix = 0xFF;

enum class JPEG_MARKER : int
{
    END_OF_STREAM = -1,
    NONE = 0, // a stuffed FF00 in entropy data, or no marker pending
    TEM = 0x01,
    SOF0 = 0xC0,
    SOF2 = 0xC2,
    SOF3 = 0xC3,
    DHT = 0xC4,
    SOF5 = 0xC5,
    SOF7 = 0xC7,
    JPG = 0xC8,
    SOF9 = 0xC9,
    DAC = 0xCC,
    SOF15 = 0xCF,
    RST0 = 0xD0,
    RST7 = 0xD7,
    SOI = 0xD8,
    EOI = 0xD9,
    SOS = 0xDA,
    DQT = 0xDB,
    DRI = 0xDD,
    APP1 = 0xE1,
};

// A segment's two length bytes; the value counts itself.
struct __attribute__((packed)) SegmentLength
{ u16be_t length; };

// A kept segment as JPEGHeader stores it: FF, the marker, then the length.
struct __attribute__((packed)) SegmentHead
{
    uint8_t prefix;
    uint8_t marker;
    SegmentLength segment;
};

inline bool is_sof(JPEG_MARKER marker)
{
    return marker >= JPEG_MARKER::SOF0 && marker <= JPEG_MARKER::SOF15 &&
           marker != JPEG_MARKER::DHT && marker != JPEG_MARKER::JPG &&
           marker != JPEG_MARKER::DAC;
}

inline bool is_rst(JPEG_MARKER marker)
{ return marker >= JPEG_MARKER::RST0 && marker <= JPEG_MARKER::RST7; }

// Markers with no length field.
inline bool is_standalone(JPEG_MARKER marker)
{ return marker == JPEG_MARKER::TEM || marker == JPEG_MARKER::SOI || is_rst(marker); }

// After an FF has been read: skips fill FFs and returns the code that follows. NONE for a
// stuffed zero, END_OF_STREAM at the end.
JPEG_MARKER read_marker_after_prefix(ImageReader &reader);

// Scans forward to the next marker, END_OF_STREAM if there is none.
JPEG_MARKER next_marker(ImageReader &reader);

// TRUNCATED on a short read, CORRUPT when the length is under 2, else *bodyLen is the
// segment's size without its length bytes.
IMAGE_ERROR read_segment_length(ImageReader &reader, size_t *bodyLen);

#endif // JPEG_MARKER_H
