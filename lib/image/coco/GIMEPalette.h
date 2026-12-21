#ifndef GIME_PALETTE_H
#define GIME_PALETTE_H

#include <array>
#include <cstdint>

// The 64 colors of the GIME palette registers on an RGB monitor, as RGB triples indexed by
// register value: bit 5 R1, bit 4 G1, bit 3 B1, bit 2 R0, bit 1 G0, bit 0 B0; a channel is
// 2 * high + low, which shows as 0, 85, 170 or 255.
constexpr std::array<uint8_t, 192> make_gime_rgb()
{
    std::array<uint8_t, 192> rgb = {};
    for (int reg = 0; reg < 64; reg++)
    {
        rgb[reg * 3] = static_cast<uint8_t>(85 * (((reg >> 4) & 2) | ((reg >> 2) & 1)));
        rgb[reg * 3 + 1] = static_cast<uint8_t>(85 * (((reg >> 3) & 2) | ((reg >> 1) & 1)));
        rgb[reg * 3 + 2] = static_cast<uint8_t>(85 * (((reg >> 2) & 2) | (reg & 1)));
    }
    return rgb;
}

inline constexpr std::array<uint8_t, 192> kGIMERGB = make_gime_rgb();

#endif // GIME_PALETTE_H
