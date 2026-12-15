#include "ScreenGeometry.h"

#include <cmath>

Rect fit_rect(int srcW, int srcH, const ScreenGeometry &geometry, bool crop)
{
    if (geometry.stretch)
        return {0, 0, geometry.physW, geometry.physH};
    float srcWidth = static_cast<float>(srcW), srcHeight = static_cast<float>(srcH);
    float logWidth = static_cast<float>(geometry.logW);
    float logHeight = static_cast<float>(geometry.logH);
    float scaleX = logWidth / srcWidth, scaleY = logHeight / srcHeight;
    float scale = crop ? fmaxf(scaleX, scaleY) : fminf(scaleX, scaleY);
    float fitWidth = srcWidth * scale, fitHeight = srcHeight * scale;
    float left = (logWidth - fitWidth) / 2, top = (logHeight - fitHeight) / 2;
    float physScaleX = static_cast<float>(geometry.physW) / logWidth;
    float physScaleY = static_cast<float>(geometry.physH) / logHeight;
    return {static_cast<int>(roundf(left * physScaleX)),
            static_cast<int>(roundf(top * physScaleY)),
            static_cast<int>(roundf((left + fitWidth) * physScaleX)),
            static_cast<int>(roundf((top + fitHeight) * physScaleY))};
}
