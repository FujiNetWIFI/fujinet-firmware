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
    for (int posY = content.y0; posY < content.y1; posY++)
    {
        const uint8_t *pixel = canvas.row(posY) + content.x0;
        for (int posX = content.x0; posX < content.x1; posX++, pixel++)
            hist[*pixel]++, count++;
    }
    if (!count)
        return;
    uint32_t cut = static_cast<uint32_t>(static_cast<float>(count) * 0.01f);
    int lo = 0, hi = 255;
    for (uint32_t acc = 0; lo < 255; lo++)
    {
        acc += hist[lo];
        if (acc > cut)
            break;
    }
    for (uint32_t acc = 0; hi > 0; hi--)
    {
        acc += hist[hi];
        if (acc > cut)
            break;
    }
    if (hi <= lo)
        return;
    for (int val = 0; val < 256; val++)
    {
        float mapped = static_cast<float>(val - lo) * 255.0f / static_cast<float>(hi - lo);
        _lut[val] = static_cast<uint8_t>(fmaxf(0.0f, fminf(255.0f, roundf(mapped))));
    }
}
