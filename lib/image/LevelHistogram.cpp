#include "LevelHistogram.h"

LevelRange LevelHistogram::clipped() const
{
    const uint32_t cutoff = static_cast<uint32_t>(static_cast<float>(_count) * 0.01f);
    LevelRange range;
    for (uint32_t acc = 0; range.low < 255; range.low++)
    {
        acc += _bins[range.low];
        if (acc > cutoff)
            break;
    }
    for (uint32_t acc = 0; range.high > 0; range.high--)
    {
        acc += _bins[range.high];
        if (acc > cutoff)
            break;
    }
    return range;
}
