#include "AtariGR10Format.h"

#include "AtariPalette.h"
#include "Dither.h"
#include "PaletteQuantizer.h"
#include "YAILPacket.h"

#include <cstring>

ScreenGeometry AtariGR10Format::geometry() const { return {80, 220, 320, 220, 4, false}; }

IMAGE_ERROR AtariGR10Format::render(Canvas &canvas, Rect content, ImagePacket &out)
{
    PaletteQuantizer::enhance(canvas, content);
    uint8_t palette[9];
    PaletteQuantizer quantizer(kAtariRGB);
    IMAGE_ERROR error = quantizer.choose(canvas, content, palette);
    if (error != IMAGE_ERROR::NONE)
        return error;

    const size_t frameBytes = static_cast<size_t>(canvas.width()) * canvas.height() / 2;
    error = out.allocate(sizeof(YAILPacket::GR10Header) + frameBytes);
    if (error != IMAGE_ERROR::NONE)
        return error;
    YAILPacket::GR10Header header;
    YAILPacket::write_gr10_header(header, palette, frameBytes);
    memcpy(out.data.get(), &header, sizeof(header));
    return Dither::palette(canvas, kAtariRGB, palette, out.data.get() + sizeof(header));
}
