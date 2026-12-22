#ifndef MEDIAN_CUT_H
#define MEDIAN_CUT_H

#include "Canvas.h"
#include "ImageError.h"

#include <cstdint>

// Picks up to 256 colors for an RGB canvas by median cut over a 5-5-5 histogram.
class MedianCut
{
public:
    static constexpr int kMaxColors = 256;

    // Writes count RGB triples (8 bits a channel) to rgb, which holds kMaxColors; at least
    // one. The same canvas always gives the same colors in the same order.
    static IMAGE_ERROR build(const Canvas &canvas, uint8_t *rgb, int &count);
};

#endif // MEDIAN_CUT_H
