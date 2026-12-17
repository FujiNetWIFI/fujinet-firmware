#ifndef PIXEL_SHAPE_H
#define PIXEL_SHAPE_H

// The shape of one output pixel: 4 by 1 is four times as wide as high.
struct PixelShape
{
    int width = 1;
    int height = 1;

    bool operator==(const PixelShape &) const = default;
};

#endif // PIXEL_SHAPE_H
