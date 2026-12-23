#ifndef V9938_PALETTE_H
#define V9938_PALETTE_H

#include "global_types.h"

#include <array>
#include <cstdint>

// The V9938 shows a 3-bit level of each color as the 8-bit value kV9938Level[level].
constexpr int kV9938Levels = 8;
inline constexpr uint8_t kV9938Level[kV9938Levels] = {0, 36, 73, 109, 146, 182, 219, 255};

// SCREEN 8 has two blue bits, shown at the levels 0, 2, 4 and 7.
constexpr int kV9938BlueLevels = 4;
inline constexpr uint8_t kV9938BlueLevel[kV9938BlueLevels] = {0, 73, 146, 255};

// The 512 colors of the palette registers, as RGB triples indexed by red << 6 | green << 3 |
// blue.
constexpr int kV9938Colors = 512;
constexpr std::array<uint8_t, kV9938Colors * 3> make_v9938_rgb()
{
    std::array<uint8_t, kV9938Colors * 3> rgb = {};
    for (int idx = 0; idx < kV9938Colors; idx++)
    {
        rgb[idx * 3] = kV9938Level[idx >> 6];
        rgb[idx * 3 + 1] = kV9938Level[(idx >> 3) & 7];
        rgb[idx * 3 + 2] = kV9938Level[idx & 7];
    }
    return rgb;
}

inline constexpr std::array<uint8_t, kV9938Colors * 3> kV9938RGB = make_v9938_rgb();

// The level whose shown value is nearest to a channel value of 0 to 255, outside it too.
int v9938_nearest_level(float value);
// The same for the two bits of SCREEN 8 blue.
int v9938_nearest_blue(float value);

// A color of kV9938RGB as the V9938 takes it on port 9Ah: 0RRR0BBB, then 00000GGG.
u16le_t v9938_register(int color);

#endif // V9938_PALETTE_H
