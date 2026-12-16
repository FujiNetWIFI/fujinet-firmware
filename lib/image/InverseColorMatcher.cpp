#include "InverseColorMatcher.h"

namespace
{
// chroma weight when dithering
constexpr float kChromaDither = 1.5f;

inline int expand(int level) { return (level << 3) | (level >> 2); }
} // namespace

IMAGE_ERROR InverseColorMatcher::init(const uint8_t *colorsRGB, int count)
{
    _count = count;
    _shown = image_buffer<float>(static_cast<size_t>(count) * 3);
    _ycc = image_buffer<YCC>(count);
    _found = image_buffer<uint16_t>(32768);
    if (!_shown || !_ycc || !_found)
        return IMAGE_ERROR::NO_MEMORY;
    for (int idx = 0; idx < count; idx++)
    {
        for (int chan = 0; chan < 3; chan++)
            _shown[idx * 3 + chan] = colorsRGB[idx * 3 + chan];
        _ycc[idx] = to_ycc(_shown[idx * 3], _shown[idx * 3 + 1], _shown[idx * 3 + 2]);
    }
    return IMAGE_ERROR::NONE;
}

// The color nearest the middle of the bin, the lowest index winning a tie.
int InverseColorMatcher::search(int red, int grn, int blu) const
{
    const YCC target = to_ycc(static_cast<float>(expand(red)), static_cast<float>(expand(grn)),
                              static_cast<float>(expand(blu)));
    int best = 0;
    float bestDist = 3.4e38f;
    for (int idx = 0; idx < _count; idx++)
    {
        float dist = ycc_dist2(target, _ycc[idx], kChromaDither);
        if (dist < bestDist)
        {
            best = idx;
            bestDist = dist;
        }
    }
    return best;
}

int InverseColorMatcher::match(const float rgb[3])
{
    const int red = static_cast<int>(clamp_float(rgb[0], 0, 255)) >> 3;
    const int grn = static_cast<int>(clamp_float(rgb[1], 0, 255)) >> 3;
    const int blu = static_cast<int>(clamp_float(rgb[2], 0, 255)) >> 3;
    uint16_t &slot = _found[(red << 10) | (grn << 5) | blu];
    if (slot == 0)
        slot = static_cast<uint16_t>(search(red, grn, blu) + 1);
    return slot - 1;
}
