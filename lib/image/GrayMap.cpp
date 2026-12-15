#include "GrayMap.h"

#include "LevelHistogram.h"

#include <cmath>

GrayMap::GrayMap(const Canvas &canvas, Rect content, bool contrast) : _content(content), _contrast(contrast)
{
    for (int idx = 0; idx < 256; idx++)
        _lut[idx] = static_cast<uint8_t>(idx);
    if (!contrast)
        return;

    LevelHistogram hist;
    for (int posY = content.top; posY < content.bottom; posY++)
    {
        const uint8_t *pixel = canvas.row(posY) + content.left;
        for (int posX = content.left; posX < content.right; posX++, pixel++)
            hist.add(*pixel);
    }
    if (!hist.count())
        return;
    const LevelRange range = hist.clipped();
    const int lowGray = range.low;
    const int highGray = range.high;
    if (highGray <= lowGray)
        return;
    for (int val = 0; val < 256; val++)
    {
        float mapped = static_cast<float>(val - lowGray) * 255.0f /
                       static_cast<float>(highGray - lowGray);
        _lut[val] = static_cast<uint8_t>(fmaxf(0.0f, fminf(255.0f, roundf(mapped))));
    }
}
