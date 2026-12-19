#include "CGAFormat.h"

#include "CGAPalette.h"
#include "CGARows.h"
#include "PaletteQuantizer.h"

namespace
{
constexpr int kModeColors = 4;
constexpr int kModeBits = 2;
} // namespace

CGAFormat::CGAFormat(const IndexedSettings &settings) : IndexedFormat(settings, cga_rows()) {}

int CGAFormat::pixelBits() const { return kModeBits; }

IMAGE_ERROR CGAFormat::pickColors(Canvas &canvas, Rect content, DisplayColors &colors)
{
    if (settings().contrast)
        PaletteQuantizer::enhance(canvas, content);
    const uint8_t colorSelect = cga_best_color_select(canvas);
    uint8_t shown[kModeColors];
    cga_mode4_colors(colorSelect, shown);
    for (int idx = 0; idx < kModeColors; idx++)
        colors.add(kCGARGB + shown[idx] * 3);
    colors.sent[colors.sentCount++] = colorSelect;
    return IMAGE_ERROR::NONE;
}
