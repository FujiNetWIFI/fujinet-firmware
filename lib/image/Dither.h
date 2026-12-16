#ifndef DITHER_H
#define DITHER_H

#include "Canvas.h"
#include "GrayMap.h"
#include "ImageError.h"
#include "PackedRows.h"

#include <cstdint>

// Serpentine Floyd-Steinberg error diffusion, packing the chosen indices into a frame.
class Dither
{
public:
    // Gray canvas to the nearest of `count` displayed grays; bpp-bit indices, MSB first, each
    // row starting on a byte boundary. frame must be zeroed and hold
    // height * ((width * bpp + 7) / 8) bytes.
    static IMAGE_ERROR gray(const Canvas &canvas, const GrayMap &map, const uint8_t *levels, int count, int bpp,
                            uint8_t *frame);

    // As above, handing each finished row of indices to the sink instead.
    static IMAGE_ERROR gray(const Canvas &canvas, const GrayMap &map, const uint8_t *levels, int count,
                            IndexRowSink &sink);

    // The most colors a palette ditherer takes.
    static constexpr int kMaxColors = 16;

    // RGB canvas to the nearest of nine hardware colors, judged by the colors the screen
    // really shows; 4-bit indices, two per byte, high nibble first. hardwareRGB is 256 RGB
    // triples.
    static IMAGE_ERROR palette(const Canvas &canvas, const uint8_t *hardwareRGB,
                               const uint8_t palette[9], uint8_t *frame);

    // The same for `count` (at most kMaxColors) entries of hardwareRGB, picked by palette[].
    static IMAGE_ERROR palette(const Canvas &canvas, const uint8_t *hardwareRGB,
                               const uint8_t *palette, int count, IndexRowSink &sink);

    // The same against `count` RGB triples (at most kMaxColors) given directly.
    static IMAGE_ERROR palette(const Canvas &canvas, const uint8_t *colorsRGB, int count,
                               IndexRowSink &sink);
};

#endif // DITHER_H
