#ifndef ROW_SINK_H
#define ROW_SINK_H

#include "ImageError.h"
#include "Orientation.h"

#include <cstdint>

// What a decoder writes to: RGB888 rows, top to bottom.
class RowSink
{
public:
    virtual ~RowSink() = default;
    // Called before plan(), which still gets the size as stored; the rows come as stored too.
    virtual void orient(const Orientation &orientation) {}
    // Called once the original size is known; the sink says what size it wants the
    // image resampled to, which lets the JPEG decoders pick a smaller scale.
    virtual IMAGE_ERROR plan(int origW, int origH, int *dstW, int *dstH)
    {
        *dstW = origW;
        *dstH = origH;
        return IMAGE_ERROR::NONE;
    }
    virtual IMAGE_ERROR begin(int srcW, int srcH) = 0;
    virtual IMAGE_ERROR row(int rowY, const uint8_t *rgb) = 0;
    virtual IMAGE_ERROR end() { return IMAGE_ERROR::NONE; }
};

#endif // ROW_SINK_H
