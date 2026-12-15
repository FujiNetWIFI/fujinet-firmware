#include "ScreenGeometry.h"

#include <cmath>

Rect fit_rect(int srcW, int srcH, const ScreenGeometry &geometry, bool crop)
{
    if (geometry.stretch)
        return {0, 0, geometry.physW, geometry.physH};
    float sw = static_cast<float>(srcW), sh = static_cast<float>(srcH);
    float lw = static_cast<float>(geometry.logW), lh = static_cast<float>(geometry.logH);
    float sx = lw / sw, sy = lh / sh;
    float scale = crop ? fmaxf(sx, sy) : fminf(sx, sy);
    float cw = sw * scale, ch = sh * scale;
    float x0 = (lw - cw) / 2, y0 = (lh - ch) / 2;
    float kx = static_cast<float>(geometry.physW) / lw;
    float ky = static_cast<float>(geometry.physH) / lh;
    return {static_cast<int>(roundf(x0 * kx)), static_cast<int>(roundf(y0 * ky)),
            static_cast<int>(roundf((x0 + cw) * kx)), static_cast<int>(roundf((y0 + ch) * ky))};
}
