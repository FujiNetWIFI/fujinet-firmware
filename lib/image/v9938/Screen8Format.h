#ifndef SCREEN8_FORMAT_H
#define SCREEN8_FORMAT_H

#include "IndexedFormat.h"

// An MSX2 SCREEN 8 (GRAPHIC 7) picture: 212 rows of 256 bytes, one byte a pixel, green in
// bits 7 to 5, red in 4 to 2 and blue in 1 and 0 (54272 bytes). All 256 values are colors.
class Screen8Format : public IndexedFormat
{
public:
    explicit Screen8Format(const IndexedSettings &settings) : IndexedFormat(settings) {}

protected:
    bool isGrayCanvas() const override;
    IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors) override;
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;
};

#endif // SCREEN8_FORMAT_H
