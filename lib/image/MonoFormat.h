#ifndef MONO_FORMAT_H
#define MONO_FORMAT_H

#include "ScreenFormat.h"

// A 1-bit bitmap of any size, the Go server's /1/<w>x<h>: no header, rows top to bottom of
// (w + 7) / 8 bytes, leftmost pixel in the high bit, 1 = white, padding bits 0.
class MonoFormat : public ScreenFormat
{
public:
    ScreenGeometry geometry() const override { return {_width, _height, _width, _height, 1, false}; }
    CANVAS_KIND canvasKind() const override { return CANVAS_KIND::GRAY; }
    // "contrast": stretch the levels (1% cutoff). "size=<w>x<h>": each 1 to 2048.
    IMAGE_ERROR setOption(std::string_view name, std::string_view value) override;
    IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) override;

private:
    int _width = 160;
    int _height = 120;
    bool _contrast = false;
};

#endif // MONO_FORMAT_H
