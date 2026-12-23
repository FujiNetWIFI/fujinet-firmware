#include "Screen5Format.h"

#include "PackedRows.h"
#include "PaletteQuantizer.h"

#include <cstring>

bool Screen5Format::isGrayCanvas() const { return false; }

IMAGE_ERROR Screen5Format::pickColors(Canvas &canvas, Rect content, DisplayColors &colors)
{
    if (settings().contrast)
        PaletteQuantizer::enhance(canvas, content);
    uint16_t picks[kColors];
    PaletteQuantizer quantizer(kV9938RGB.data(), kV9938Colors, 1);
    IMAGE_ERROR error = quantizer.chooseColors(canvas, content, picks, kColors, std::nullopt);
    if (error != IMAGE_ERROR::NONE)
        return error;
    for (int idx = 0; idx < kColors; idx++)
    {
        colors.add(&kV9938RGB[picks[idx] * 3]);
        _registers[idx] = v9938_register(picks[idx]);
    }
    return IMAGE_ERROR::NONE;
}

size_t Screen5Format::pixelBytes(const Canvas &canvas, const DisplayColors &) const
{
    const size_t width = static_cast<size_t>(canvas.width());
    return sizeof(_registers) + ((width * 4 + 7) / 8) * canvas.height();
}

IMAGE_ERROR Screen5Format::writePixels(const Canvas &canvas, Rect content,
                                       const DisplayColors &colors, uint8_t *frame) const
{
    memcpy(frame, _registers, sizeof(_registers));
    PackedRowSink sink(frame + sizeof(_registers), canvas.width(), 4, linear_rows());
    return diffuse(canvas, content, colors, sink);
}
