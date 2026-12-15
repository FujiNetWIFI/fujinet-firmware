#ifndef GRAY_MAP_H
#define GRAY_MAP_H

#include "Canvas.h"
#include "ScreenGeometry.h"

#include <cstdint>

// Luma stretch for a gray canvas: the darkest and brightest 1% of the pixels inside the
// content rectangle go to black and white, so a letterbox does not skew it.
class GrayMap
{
public:
    // Without contrast the map is the identity.
    GrayMap(const Canvas &canvas, Rect content, bool contrast);

    // Gray after the stretch; pixels outside the content rectangle are left alone.
    uint8_t at(int posX, int posY, uint8_t gray) const
    {
        if (!_contrast || posX < _content.left || posX >= _content.right ||
            posY < _content.top || posY >= _content.bottom)
            return gray;
        return _lut[gray];
    }

private:
    Rect _content;
    bool _contrast;
    uint8_t _lut[256];
};

#endif // GRAY_MAP_H
