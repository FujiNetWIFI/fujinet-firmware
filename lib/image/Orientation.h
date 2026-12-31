#ifndef ORIENTATION_H
#define ORIENTATION_H

#include "Rect.h"

#include <cstdint>

// How the stored picture is turned to stand upright: rows and columns change places first,
// then the upright picture is mirrored. The default leaves it as stored.
struct Orientation
{
    bool transposed = false; // stored rows are upright columns
    bool mirroredX = false;  // upright left and right change places
    bool mirroredY = false;  // upright top and bottom change places

    // The EXIF value, 1 to 8; any other is upright.
    static Orientation fromEXIF(uint16_t value);

    // A rectangle on the upright canvas, as the stored picture sees it.
    Rect toStored(const Rect &upright, int canvasWidth, int canvasHeight) const;

    bool operator==(const Orientation &) const = default;
};

#endif // ORIENTATION_H
