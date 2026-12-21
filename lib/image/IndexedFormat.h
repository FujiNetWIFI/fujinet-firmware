#ifndef INDEXED_FORMAT_H
#define INDEXED_FORMAT_H

#include "Dither.h"
#include "IndexedSettings.h"
#include "ScreenFormat.h"

// A picture of palette indices: [header][palette] pixels. The header is 8 bytes when asked
// for; the palette, one register per byte in pixel-value order, is there only when the
// converter chose the colors; the pixels are packed at 1, 2 or 4 bits, or are bit planes.
// A screen whose memory or colors are its own derives and overrides the step that differs.
class IndexedFormat : public ScreenFormat
{
public:
    explicit IndexedFormat(const IndexedSettings &settings) : _settings(settings) {}

    CANVAS_KIND canvasKind() const override;
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;

protected:
    // The colors as the ditherer sees them, and the palette bytes that go to the host.
    struct DisplayColors
    {
        uint8_t rgb[Dither::kMaxColors * 3] = {};
        uint8_t levels[Dither::kMaxColors] = {};
        uint8_t sent[Dither::kMaxColors] = {};
        int count = 0;
        int sentCount = 0;

        void add(const uint8_t *color);
    };

    const IndexedSettings &settings() const { return _settings; }

    // Pixel values are only gray when the palette is, and a chosen palette needs the color.
    virtual bool isGrayCanvas() const;
    virtual IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors);
    virtual size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const;
    IMAGE_ERROR diffuse(const Canvas &canvas, Rect content, const DisplayColors &colors,
                        IndexRowSink &sink) const;
    // The frame is zeroed and as long as pixelBytes().
    virtual IMAGE_ERROR writePixels(const Canvas &canvas, Rect content,
                                    const DisplayColors &colors, uint8_t *frame) const;

private:
    void useFixedColors(DisplayColors &colors) const;
    IMAGE_ERROR chooseColors(Canvas &canvas, Rect content, DisplayColors &colors) const;
    void writeHeader(const Canvas &canvas, const DisplayColors &colors, uint8_t *dest) const;

    IndexedSettings _settings;
};

#endif // INDEXED_FORMAT_H
