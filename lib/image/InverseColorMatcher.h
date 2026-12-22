#ifndef INVERSE_COLOR_MATCHER_H
#define INVERSE_COLOR_MATCHER_H

#include "ImageError.h"
#include "ImageMemory.h"
#include "YCC.h"

#include <cstdint>

// Nearest of up to 256 displayed colors for the error diffuser (see ErrorDiffusion.h). The
// answer is keyed by the pixel's 5-5-5 value and found on first use by an exact search, so a
// pixel costs a lookup.
class InverseColorMatcher
{
public:
    static constexpr int kMaxColors = 256;

    // colorsRGB is count (1 to kMaxColors) displayed RGB triples.
    IMAGE_ERROR init(const uint8_t *colorsRGB, int count);

    int match(const float rgb[3]);
    const float *color(int idx) const { return &_shown[idx * 3]; }

private:
    int search(int red, int grn, int blu) const;

    int _count = 0;
    ImageBuffer<float> _shown; // count RGB triples
    ImageBuffer<YCC> _ycc;
    ImageBuffer<uint16_t> _found; // 5-5-5 bin to index + 1; 0 until first asked
};

#endif // INVERSE_COLOR_MATCHER_H
