#include "V9938Palette.h"

namespace
{
template <size_t count>
int nearest_in(const uint8_t (&table)[count], float value)
{
    int best = 0;
    float bestDist = 3.4e38f;
    for (size_t idx = 0; idx < count; idx++)
    {
        const float dist = (value - table[idx]) * (value - table[idx]);
        if (dist < bestDist)
        {
            bestDist = dist;
            best = static_cast<int>(idx);
        }
    }
    return best;
}
} // namespace

int v9938_nearest_level(float value) { return nearest_in(kV9938Level, value); }

int v9938_nearest_blue(float value) { return nearest_in(kV9938BlueLevel, value); }

u16le_t v9938_register(int color)
{
    const int red = color >> 6, green = (color >> 3) & 7, blue = color & 7;
    u16le_t reg;
    reg = static_cast<uint16_t>(green << 8 | red << 4 | blue);
    return reg;
}
