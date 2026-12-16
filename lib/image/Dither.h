#ifndef DITHER_H
#define DITHER_H

#include "Canvas.h"
#include "GrayMap.h"
#include "ImageError.h"
#include "PackedRows.h"

#include <cstdint>

enum class DITHER_MODE : uint8_t
{
    FLOYD_STEINBERG, // serpentine, the error passed on to the neighbors
    NONE,            // the nearest color, no error passed on
};

// Picks the displayed color of every pixel, handing each finished row of indices to a sink.
class Dither
{
public:
    // The most colors a palette ditherer takes.
    static constexpr int kMaxColors = 16;

    // Gray canvas to the nearest of `count` displayed grays.
    static IMAGE_ERROR gray(const Canvas &canvas, const GrayMap &map, const uint8_t *levels,
                            int count, DITHER_MODE mode, IndexRowSink &sink);

    // RGB canvas to the nearest of `count` RGB triples (at most kMaxColors), judged by the
    // colors the screen really shows.
    static IMAGE_ERROR palette(const Canvas &canvas, const uint8_t *colorsRGB, int count,
                               DITHER_MODE mode, IndexRowSink &sink);
};

#endif // DITHER_H
