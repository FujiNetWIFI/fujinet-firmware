#include "Orientation.h"

#include <cstddef>

namespace
{
constexpr Orientation kByEXIFValue[] = {
    {false, false, false}, // 1: upright
    {false, true, false},  // 2: mirrored
    {false, true, true},   // 3: upside down
    {false, false, true},  // 4: mirrored, upside down
    {true, false, false},  // 5: mirrored, on its side
    {true, true, false},   // 6: needs a quarter turn clockwise
    {true, true, true},    // 7: mirrored, on its other side
    {true, false, true},   // 8: needs a quarter turn counterclockwise
};
constexpr size_t kEXIFValues = sizeof(kByEXIFValue) / sizeof(kByEXIFValue[0]);
} // namespace

Orientation Orientation::fromEXIF(uint16_t value)
{ return value >= 1 && value <= kEXIFValues ? kByEXIFValue[value - 1] : Orientation(); }

Rect Orientation::toStored(const Rect &upright, int canvasWidth, int canvasHeight) const
{
    Rect rect = upright;
    if (mirroredX)
    {
        rect.left = canvasWidth - upright.right;
        rect.right = canvasWidth - upright.left;
    }
    if (mirroredY)
    {
        rect.top = canvasHeight - upright.bottom;
        rect.bottom = canvasHeight - upright.top;
    }
    return transposed ? Rect{rect.top, rect.left, rect.bottom, rect.right} : rect;
}
