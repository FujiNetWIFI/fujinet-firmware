#ifndef CGA_FORMAT_H
#define CGA_FORMAT_H

#include "IndexedFormat.h"

// CGA mode 4: 4 colors, the background plus three from a palette, chosen per image. The
// palette is the value for port 3D9h (bits 0-3 background, bit 4 intensity, bit 5 palette;
// bits 6-7 clear); the pixels are CGA memory for B800:0000, 2 bits a pixel, leftmost in the
// high bits, even rows, 192 zero bytes, odd rows.
class CGAFormat : public IndexedFormat
{
public:
    explicit CGAFormat(const IndexedSettings &settings);

protected:
    bool isGrayCanvas() const override { return false; }
    IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors) override;
    int pixelBits() const override;
};

#endif // CGA_FORMAT_H
