#ifndef SCREEN5_FORMAT_H
#define SCREEN5_FORMAT_H

#include "IndexedFormat.h"
#include "V9938Palette.h"

// An MSX2 SCREEN 5 (GRAPHIC 4) picture: 16 palette registers of 2 bytes as port 9Ah takes
// them, darkest first, then 212 rows of 128 bytes, 2 pixels a byte, the left pixel in the
// high nibble (27136 bytes), 27168 bytes in all. The 16 colors are the picture's own, of
// the 512 the chip can show.
class Screen5Format : public IndexedFormat
{
public:
    explicit Screen5Format(const IndexedSettings &settings) : IndexedFormat(settings) {}

protected:
    bool isGrayCanvas() const override;
    IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors) override;
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;

private:
    static constexpr int kColors = 16;

    u16le_t _registers[kColors] = {};
};

#endif // SCREEN5_FORMAT_H
