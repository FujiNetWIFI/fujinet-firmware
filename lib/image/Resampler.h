#ifndef RESAMPLER_H
#define RESAMPLER_H

#include "Canvas.h"
#include "ImageMemory.h"
#include "RowSink.h"
#include "PictureFit.h"
#include "Rect.h"

// Streaming separable resampler that places the picture once the source size is known, then
// writes it into a Canvas of the output size, inside the part of the canvas it covers.
// A turned picture is placed upright and each pixel is written where it belongs.
// Shrinking axis: exact area average with integer overlap weights; enlarging axis: linear
// interpolation (8-bit fraction). All integer arithmetic: weights are overlaps of
// integer-scaled source and destination intervals (exact, no rounding drift), accumulators are
// uint32 (the horizontal result is kept at 8 fractional bits in uint16), so it needs no FPU
// and is deterministic.
class Resampler : public RowSink
{
public:
    Resampler(Canvas &canvas, const PictureFit &fit, CANVAS_KIND kind)
        : _canvas(canvas), _fit(fit), _kind(kind)
    {
    }

    void orient(const Orientation &orientation) override { _orientation = orientation; }
    IMAGE_ERROR plan(int origW, int origH, int *dstW, int *dstH) override;
    IMAGE_ERROR begin(int srcW, int srcH) override;
    IMAGE_ERROR row(int rowY, const uint8_t *rgb) override;
    IMAGE_ERROR end() override;

    // The whole picture; may extend past the canvas.
    Rect destRect() const { return _placement.dest; }
    // The part of destRect that is drawn, inside the canvas.
    Rect content() const { return _placement.content; }

private:
    void hscale(const uint8_t *rgb, uint16_t *out);
    void put_row(int destRow, const uint8_t *rgb888);
    void shrink_row(const uint16_t *hrow);
    void grow_rows(int srcY);

    Canvas &_canvas;
    const PictureFit &_fit;
    CANVAS_KIND _kind;
    Orientation _orientation;
    Placement _placement; // upright
    // the same rectangles as the rows see them, not turned
    Rect _destRect = {0, 0, 0, 0}, _content = {0, 0, 0, 0};
    int _srcW = 0, _srcH = 0, _destW = 0, _destH = 0, _visW = 0;
    int _vx0 = 0, _vy0 = 0, _vy1 = 0;
    bool _active = false;
    int _expectY = 0;
    // shrinking
    ImageBuffer<uint32_t> _acc; // 3*visW
    int _destRow = 0;           // current dest row (destRect coordinates)
    uint32_t _pos = 0;          // position within the vertical walk
    // enlarging
    ImageBuffer<uint16_t> _prevH, _curH;
    ImageBuffer<uint16_t> _hrow;
    ImageBuffer<uint8_t> _outRow; // visW*3 output scratch
};

#endif // RESAMPLER_H
