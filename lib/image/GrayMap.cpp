#include "GrayMap.h"

#include <cmath>

GrayMap::GrayMap(const Canvas &canvas, Rect content, bool contrast) : _content(content), _contrast(contrast)
{
    for (int idx = 0; idx < 256; idx++)
        _lut[idx] = static_cast<uint8_t>(idx);
    if (!contrast)
        return;

    uint32_t hist[256] = {0};
    uint32_t count = 0;
    for (int posY = content.top; posY < content.bottom; posY++)
    {
        const uint8_t *pixel = canvas.row(posY) + content.left;
        for (int posX = content.left; posX < content.right; posX++, pixel++)
            hist[*pixel]++, count++;
    }
    if (!count)
        return;
    uint32_t cut = static_cast<uint32_t>(static_cast<float>(count) * 0.01f);
    int lowGray = 0, highGray = 255;
    for (uint32_t acc = 0; lowGray < 255; lowGray++)
    {
        acc += hist[lowGray];
        if (acc > cut)
            break;
    }
    for (uint32_t acc = 0; highGray > 0; highGray--)
    {
        acc += hist[highGray];
        if (acc > cut)
            break;
    }
    if (highGray <= lowGray)
        return;
    for (int val = 0; val < 256; val++)
    {
        float mapped = static_cast<float>(val - lowGray) * 255.0f /
                       static_cast<float>(highGray - lowGray);
        _lut[val] = static_cast<uint8_t>(fmaxf(0.0f, fminf(255.0f, roundf(mapped))));
    }
}
