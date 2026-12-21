#ifndef SCREEN_FORMAT_H
#define SCREEN_FORMAT_H

#include "Canvas.h"
#include "ImageError.h"
#include "ImagePacket.h"
#include "Rect.h"

// One way of laying a picture out for a machine's screen. The canvas kind says what to
// resample into; render() turns the canvas into the bytes the host loads.
class ScreenFormat
{
public:
    virtual ~ScreenFormat() = default;

    virtual CANVAS_KIND canvasKind() const = 0;

    // content is the part of the canvas the picture covers; the rest is letterbox.
    virtual IMAGE_ERROR render(Canvas &canvas, Rect content, ImagePacket &out) = 0;
};

// What is done with a screen format, which lasts only for the call.
class FormatUser
{
public:
    virtual ~FormatUser() = default;
    virtual IMAGE_ERROR use(ScreenFormat &format) = 0;
};

#endif // SCREEN_FORMAT_H
