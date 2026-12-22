#ifndef VGA_FORMAT_H
#define VGA_FORMAT_H

#include "ImageMemory.h"
#include "IndexedFormat.h"

// VGA mode 13h: 256 colors chosen per image. The palette is 256 entries of R, G, B in the
// 6-bit DAC values 0 to 63 that port 3C9h takes, entries the picture does not use black; the
// pixels are one byte each, rows top to bottom, after the palette in the same packet.
class VGAFormat : public IndexedFormat
{
public:
    explicit VGAFormat(const IndexedSettings &settings) : IndexedFormat(settings) {}

protected:
    bool isGrayCanvas() const override { return false; }
    IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors) override;
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;

private:
    ImageBuffer<uint8_t> _dac;   // the palette as sent
    ImageBuffer<uint8_t> _shown; // the colors the DAC values show, 8 bits a channel
    int _colorCount = 0;
};

#endif // VGA_FORMAT_H
