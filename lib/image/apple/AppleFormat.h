#ifndef APPLE_FORMAT_H
#define APPLE_FORMAT_H

#include "IndexedFormat.h"

// An Apple II hi-res screen: the pixel values as dots in the interleaved page order, one
// 8192-byte page for hi-res and two (aux, then main) for double hi-res.
class AppleFormat : public IndexedFormat
{
public:
    // patterns is 16 entries: the dots of each pixel value, dot 0 in bit 0.
    AppleFormat(const IndexedSettings &settings, int banks, int dotsPerPixel,
                const uint8_t *patterns);

    // Hi-res, black and white.
    static IMAGE_ERROR runHiRes(const IndexedSettings &settings, FormatUser &user);
    // Double hi-res, black and white.
    static IMAGE_ERROR runDoubleMono(const IndexedSettings &settings, FormatUser &user);
    // Double hi-res, the sixteen lo-res colors of four dots each.
    static IMAGE_ERROR runDoubleColor(const IndexedSettings &settings, FormatUser &user);

protected:
    size_t pixelBytes(const Canvas &canvas, const DisplayColors &colors) const override;
    IMAGE_ERROR writePixels(const Canvas &canvas, Rect content, const DisplayColors &colors,
                            uint8_t *frame) const override;

private:
    int _banks;
    int _dotsPerPixel;
    const uint8_t *_patterns;
};

#endif // APPLE_FORMAT_H
