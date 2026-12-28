#ifndef ADAPTIVE_PALETTE_FORMAT_H
#define ADAPTIVE_PALETTE_FORMAT_H

#include "ImageMemory.h"
#include "IndexedFormat.h"

// A screen of up to 256 colors chosen per image. The packet is 256 entries of R, G, B palette
// register values, entries the picture does not use zero, then one byte a pixel, rows top to
// bottom. A screen derives it and says what its registers hold.
class AdaptivePaletteFormat : public IndexedFormat
{
public:
    explicit AdaptivePaletteFormat(const IndexedSettings &settings) : IndexedFormat(settings)
    {
    }

protected:
    // 8-bit level to the nearest register value.
    virtual uint8_t toRegister(uint8_t level) const = 0;
    // Register value to the 8-bit level it shows.
    virtual uint8_t shownLevel(uint8_t value) const = 0;

    bool isGrayCanvas() const override { return false; }
    IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors) override;
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;

private:
    ImageBuffer<uint8_t> _registers; // the palette as sent
    ImageBuffer<uint8_t> _shown;     // the colors the registers show, 8 bits a channel
    int _colorCount = 0;
};

#endif // ADAPTIVE_PALETTE_FORMAT_H
