#ifndef DITHER_H
#define DITHER_H

#include "Canvas.h"
#include "GrayMap.h"
#include "ImageError.h"
#include "PackedRows.h"

#include <cstdint>

// Floyd-Steinberg error diffusion, packing the chosen indices into a frame.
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
};

#endif // DITHER_H
