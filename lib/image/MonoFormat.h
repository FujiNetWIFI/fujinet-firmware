#ifndef MONO_FORMAT_H
#define MONO_FORMAT_H

#include "GrayScreenFormat.h"

// A 1-bit bitmap of any size: no header, rows top to bottom of (w + 7) / 8 bytes, leftmost
// pixel in the high bit, 1 = white, padding bits 0.
class MonoFormat : public GrayScreenFormat
{
public:
    ScreenGeometry geometry() const override { return {_width, _height, _width, _height, 1, false}; }
    // "size=<w>x<h>": each 1 to 2048.
    IMAGE_ERROR setOption(std::string_view name, std::string_view value) override;
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;

private:
    int _width = 160;
    int _height = 120;
};

#endif // MONO_FORMAT_H
