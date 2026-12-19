#include "CGAPalette.h"

#include "YCC.h"

namespace
{
constexpr int kNumColors = 16;
constexpr int kNumSelects = 64;
// chroma weight when judging a color, as for dithering
constexpr float kChromaMatch = 1.5f;
constexpr uint8_t kIntensityBit = 0x10;
constexpr uint8_t kPaletteBit = 0x20;
} // namespace

const uint8_t kCGARGB[48] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0xAA, 0x00, 0xAA, 0x00, 0x00, 0xAA, 0xAA,
    0xAA, 0x00, 0x00, 0xAA, 0x00, 0xAA, 0xAA, 0x55, 0x00, 0xAA, 0xAA, 0xAA,
    0x55, 0x55, 0x55, 0x55, 0x55, 0xFF, 0x55, 0xFF, 0x55, 0x55, 0xFF, 0xFF,
    0xFF, 0x55, 0x55, 0xFF, 0x55, 0xFF, 0xFF, 0xFF, 0x55, 0xFF, 0xFF, 0xFF,
};

void cga_mode4_colors(uint8_t colorSelect, uint8_t colors[4])
{
    const int palette = colorSelect & kPaletteBit ? 3 : 2;
    const int intensity = colorSelect & kIntensityBit ? 8 : 0;
    const uint8_t first = static_cast<uint8_t>(palette + intensity);
    colors[0] = colorSelect & 0x0F;
    colors[1] = first;
    colors[2] = first + 2;
    colors[3] = first + 4;
}

// The sum, over every second pixel each way, of the distance to the nearest of the four
// colors; lowest wins, the lowest value breaking a tie.
uint8_t cga_best_color_select(const Canvas &canvas)
{
    YCC shown[kNumColors];
    for (int idx = 0; idx < kNumColors; idx++)
        shown[idx] = to_ycc(kCGARGB[idx * 3], kCGARGB[idx * 3 + 1], kCGARGB[idx * 3 + 2]);

    float totals[kNumSelects] = {};
    for (int posY = 0; posY < canvas.height(); posY += 2)
    {
        const uint8_t *pixel = canvas.row(posY);
        for (int posX = 0; posX < canvas.width(); posX += 2)
        {
            const uint8_t *rgb = pixel + posX * 3;
            const YCC point = to_ycc(rgb[0], rgb[1], rgb[2]);
            float dist[kNumColors];
            for (int idx = 0; idx < kNumColors; idx++)
                dist[idx] = ycc_dist2(point, shown[idx], kChromaMatch);
            // nearest of the three the color-select bits 4 and 5 give, for each of the four
            float nearestThree[4];
            for (int bits = 0; bits < 4; bits++)
            {
                uint8_t colors[4];
                cga_mode4_colors(static_cast<uint8_t>(bits << 4), colors);
                float best = dist[colors[1]];
                for (int slot = 2; slot < 4; slot++)
                    if (dist[colors[slot]] < best)
                        best = dist[colors[slot]];
                nearestThree[bits] = best;
            }
            for (int select = 0; select < kNumSelects; select++)
            {
                float best = nearestThree[select >> 4];
                if (dist[select & 0x0F] < best)
                    best = dist[select & 0x0F];
                totals[select] += best;
            }
        }
    }
    int best = 0;
    for (int select = 1; select < kNumSelects; select++)
        if (totals[select] < totals[best])
            best = select;
    return static_cast<uint8_t>(best);
}
