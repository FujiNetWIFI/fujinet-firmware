#ifndef SCREEN_FORMAT_H
#define SCREEN_FORMAT_H

#include "Canvas.h"
#include "ImageError.h"
#include "ImagePacket.h"
#include "ScreenGeometry.h"

#include <string_view>

// One way of drawing a picture on a machine's screen. The geometry and canvas kind say what
// to resample into; render() turns the canvas into the bytes the host loads.
class ScreenFormat
{
public:
    virtual ~ScreenFormat() = default;

    virtual ScreenGeometry geometry() const = 0;
    virtual CANVAS_KIND canvasKind() const = 0;

    // One option from the query's comma list: "crop", "contrast", "bg=148". The base takes
    // "crop"; anything a format does not take is an error.
    virtual IMAGE_ERROR setOption(std::string_view name, std::string_view value);
    bool crop() const { return _crop; }

    // content is the part of the canvas the picture covers; the rest is letterbox.
    virtual IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) = 0;

private:
    bool _crop = false;
};

#endif // SCREEN_FORMAT_H
