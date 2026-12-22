#include "Screen8Format.h"

#include "ErrorDiffusion.h"
#include "PackedRows.h"
#include "PaletteQuantizer.h"
#include "V9938Palette.h"

namespace
{
// The shown RGB of each byte. A table of 3 KB is too much for the converter's stack.
struct ShownColors
{
    float rgb[256][3];

    constexpr ShownColors() : rgb()
    {
        for (int idx = 0; idx < 256; idx++)
        {
            rgb[idx][0] = kV9938Level[(idx >> 2) & 7];
            rgb[idx][1] = kV9938Level[idx >> 5];
            rgb[idx][2] = kV9938BlueLevel[idx & 3];
        }
    }
};

constexpr ShownColors kShown;

// The colors are a grid of levels per channel, so the nearest one is the nearest level of
// each.
class Screen8Matcher
{
public:
    int match(const float rgb[3]) const
    {
        const int red = v9938_nearest_level(rgb[0]);
        const int green = v9938_nearest_level(rgb[1]);
        const int blue = v9938_nearest_blue(rgb[2]);
        return green << 5 | red << 2 | blue;
    }

    const float *color(int index) const { return kShown.rgb[index]; }
};
} // namespace

bool Screen8Format::isGrayCanvas() const { return false; }

IMAGE_ERROR Screen8Format::pickColors(Canvas &canvas, Rect content, DisplayColors &)
{
    if (settings().contrast)
        PaletteQuantizer::enhance(canvas, content);
    return IMAGE_ERROR::NONE;
}

size_t Screen8Format::pixelBytes(const Canvas &canvas, const DisplayColors &) const
{ return static_cast<size_t>(canvas.width()) * canvas.height(); }

IMAGE_ERROR Screen8Format::writePixels(const Canvas &canvas, Rect, const DisplayColors &,
                                       uint8_t *frame) const
{
    Screen8Matcher matcher;
    const float share = settings().dither == DITHER_MODE::NONE ? 0.0f : kDiffusedShare;
    PackedRowSink sink(frame, canvas.width(), 8, linear_rows());
    return diffuse_rgb(canvas, matcher, share, sink);
}
