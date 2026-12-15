#include "AtariThumbFormat.h"

#include "AtariPalette.h"
#include "PaletteQuantizer.h"
#include "YCC.h"

#include <charconv>

namespace
{
constexpr int kThumbW = 5;
constexpr int kThumbH = 8;
constexpr int kSprites = 5;
// chroma weight when assigning a pixel to a sprite
constexpr float kChromaSprite = 2.0f;
} // namespace

ScreenGeometry AtariThumbFormat::geometry() const
{ return {kThumbW, kThumbH, kThumbW, kThumbH, 1, true}; }

IMAGE_ERROR AtariThumbFormat::setOption(std::string_view name, std::string_view value)
{
    if (name == "crop")
        return IMAGE_ERROR::UNSUPPORTED;
    if (name != "bg")
        return ScreenFormat::setOption(name, value);
    unsigned color = 0;
    auto [end, status] = std::from_chars(value.data(), value.data() + value.size(), color);
    if (status != std::errc() || end != value.data() + value.size() || color > 255)
        return IMAGE_ERROR::UNSUPPORTED;
    _background = static_cast<uint8_t>(color);
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR AtariThumbFormat::render(Canvas &canvas, Rect content, ImagePacket &out)
{
    PaletteQuantizer::enhance(canvas, content);
    PaletteQuantizer quantizer(kAtariRGB);

    YCC cents[kSprites];
    int counts[24];
    IMAGE_ERROR error = PaletteQuantizer::kmeans(canvas, kSprites, cents, counts);
    if (error != IMAGE_ERROR::NONE)
        return error;
    uint8_t colors[kSprites];
    int numColors = 0;
    for (int cen = 0; cen < kSprites; cen++)
    {
        if (counts[cen] == 0)
            continue;
        YCC color = cents[cen];
        color.chromaB /= 2;
        color.chromaR /= 2;
        uint8_t found = quantizer.nearest(color);
        bool duplicate = found == _background;
        for (int prev = 0; prev < numColors; prev++)
            duplicate |= colors[prev] == found;
        if (!duplicate)
            colors[numColors++] = found;
    }

    error = out.allocate(kThumbBytes);
    if (error != IMAGE_ERROR::NONE)
        return error;
    uint8_t *bytes = out.data.get();
    const YCC backgroundYCC = quantizer.hardwareYCC(_background);
    for (int pixel = 0; pixel < kThumbW * kThumbH; pixel++)
    {
        const uint8_t *rgb = canvas.data() + static_cast<size_t>(pixel) * 3;
        YCC point = to_ycc(rgb[0], rgb[1], rgb[2]);
        int best = -1;
        float bestDist = ycc_dist2(point, backgroundYCC, kChromaSprite);
        for (int sprite = 0; sprite < numColors; sprite++)
        {
            float dist =
                ycc_dist2(point, quantizer.hardwareYCC(colors[sprite]), kChromaSprite);
            if (dist < bestDist)
            {
                best = sprite;
                bestDist = dist;
            }
        }
        if (best >= 0)
            bytes[best * kThumbH + pixel / kThumbW] |= 0x80 >> (pixel % kThumbW);
    }
    for (int sprite = 0; sprite < numColors; sprite++)
        bytes[kSprites * kThumbH + sprite] = colors[sprite];
    return IMAGE_ERROR::NONE;
}
