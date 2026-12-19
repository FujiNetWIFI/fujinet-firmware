#ifndef TMS9918_FORMAT_H
#define TMS9918_FORMAT_H

#include "IndexedFormat.h"

// TMS9918 Graphics II: 256 x 192, two of the fifteen colors per 8 x 1 cell. The packet is
// the VRAM the client copies in: the 6144-byte pattern table, then the 6144-byte color table
// (foreground in the high nibble, background in the low), both in Graphics II order, three
// 2 KB banks of 256 patterns of 8 bytes.
class TMS9918Format : public IndexedFormat
{
public:
    explicit TMS9918Format(const IndexedSettings &settings) : IndexedFormat(settings) {}

protected:
    bool isGrayCanvas() const override { return false; }
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;
};

#endif // TMS9918_FORMAT_H
