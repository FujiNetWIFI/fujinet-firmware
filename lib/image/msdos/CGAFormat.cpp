#include "CGAFormat.h"

#include "CGAPalette.h"
#include "CGARows.h"
#include "PaletteQuantizer.h"

namespace
{
constexpr int kModeColors = 4;
constexpr int kModeBits = 2;
constexpr int kMonoBits = 1;

// Mode 4: the palette is the best of the 3D9h values for the picture.
class CGAColorFormat : public CGAFormat
{
public:
    explicit CGAColorFormat(const IndexedSettings &settings) : CGAFormat(settings, kModeBits)
    {
    }

protected:
    bool isGrayCanvas() const override { return false; }

    IMAGE_ERROR pickColors(Canvas &canvas, Rect content, DisplayColors &colors) override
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
};
} // namespace

CGAFormat::CGAFormat(const IndexedSettings &settings, int pixelBits)
    : IndexedFormat(settings), _pixelBits(pixelBits)
{
}

IMAGE_ERROR CGAFormat::runColor(const IndexedSettings &settings, FormatUser &user)
{
    CGAColorFormat format(settings);
    return user.use(format);
}

IMAGE_ERROR CGAFormat::runMono(const IndexedSettings &settings, FormatUser &user)
{
    CGAFormat format(settings, kMonoBits);
    return user.use(format);
}

size_t CGAFormat::pixelBytes(const Canvas &canvas, const DisplayColors &) const
{
    const size_t width = static_cast<size_t>(canvas.width());
    return cga_rows().frameBytes(canvas.height(), (width * _pixelBits + 7) / 8);
}

IMAGE_ERROR CGAFormat::writePixels(const Canvas &canvas, Rect content,
                                   const DisplayColors &colors, uint8_t *frame) const
{
    PackedRowSink sink(frame, canvas.width(), _pixelBits, cga_rows());
    return diffuse(canvas, content, colors, sink);
}
