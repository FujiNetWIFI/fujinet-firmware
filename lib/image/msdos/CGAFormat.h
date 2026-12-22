#ifndef CGA_FORMAT_H
#define CGA_FORMAT_H

#include "IndexedFormat.h"

// CGA memory for B800:0000, leftmost pixel in the high bits, even rows, 192 zero bytes, odd
// rows. Mode 4 is 4 colors, the background plus three from a palette, chosen per image: the
// palette is the value for port 3D9h (bits 0-3 background, bit 4 intensity, bit 5 palette;
// bits 6-7 clear), sent before the pixels at 2 bits each. Mode 6 is black and white at 1 bit.
class CGAFormat : public IndexedFormat
{
public:
    CGAFormat(const IndexedSettings &settings, int pixelBits);

    // Mode 4, 320 x 200.
    static IMAGE_ERROR runColor(const IndexedSettings &settings, FormatUser &user);
    // Mode 6, 640 x 200, black and white.
    static IMAGE_ERROR runMono(const IndexedSettings &settings, FormatUser &user);

protected:
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;

private:
    int _pixelBits;
};

#endif // CGA_FORMAT_H
