#include "IndexedFormat.h"

#include "GrayMap.h"
#include "PackedRows.h"
#include "PaletteQuantizer.h"
#include "global_types.h"

#include <cstring>

namespace
{
struct __attribute__((packed)) IndexedHeader
{
    u16le_t width;
    u16le_t height;
    uint8_t bitsPerPixel;
    uint8_t paletteEntryBytes; // 0 when no palette follows
    u16le_t paletteEntries;
};
static_assert(sizeof(IndexedHeader) == 8, "the indexed header is 8 bytes");

void make_gray(Canvas &canvas)
{
    for (int posY = 0; posY < canvas.height(); posY++)
    {
        uint8_t *pixel = canvas.row(posY);
        for (int posX = 0; posX < canvas.width(); posX++, pixel += 3)
            pixel[0] = pixel[1] = pixel[2] = luma_of(pixel);
    }
}
} // namespace

void IndexedFormat::DisplayColors::add(const uint8_t *color)
{
    memcpy(rgb + count * 3, color, 3);
    levels[count] = color[0];
    count++;
}

// Pixel values are only gray when the palette is, and a chosen palette needs the color.
bool IndexedFormat::isGrayCanvas() const
{ return !_settings.isChoosingColors() && _settings.palette.isAllGray(); }

CANVAS_KIND IndexedFormat::canvasKind() const
{ return isGrayCanvas() ? CANVAS_KIND::GRAY : CANVAS_KIND::RGB; }

// Every palette color; with planes the background first and without its own plane.
void IndexedFormat::useFixedColors(DisplayColors &colors) const
{
    const uint8_t *palette = _settings.palette.rgb();
    const int skipped =
        _settings.layout == PIXEL_LAYOUT::BIT_PLANES ? *_settings.background : -1;
    if (skipped >= 0)
        colors.add(palette + skipped * 3);
    for (int idx = 0; idx < _settings.palette.count(); idx++)
    {
        if (idx != skipped)
            colors.add(palette + idx * 3);
    }
}

IMAGE_ERROR IndexedFormat::chooseColors(Canvas &canvas, Rect content,
                                        DisplayColors &colors) const
{
    const HardwarePalette &palette = _settings.palette;
    if (palette.isAllGray())
        make_gray(canvas);
    if (_settings.contrast)
        PaletteQuantizer::enhance(canvas, content);

    // The chooser offers only registers a multiple of the stride; the background's color is
    // the true register's.
    std::optional<uint8_t> excluded;
    if (_settings.background)
        excluded = static_cast<uint8_t>(*_settings.background -
                                        *_settings.background % palette.stride());
    uint8_t picks[Dither::kMaxColors];
    PaletteQuantizer quantizer(palette.rgb(), palette.count(), palette.stride());
    IMAGE_ERROR error =
        quantizer.chooseColors(canvas, content, picks, _settings.pickCount(), excluded);
    if (error != IMAGE_ERROR::NONE)
        return error;

    if (_settings.background)
    {
        colors.add(palette.rgb() + *_settings.background * 3);
        if (_settings.layout == PIXEL_LAYOUT::PACKED)
            colors.sent[colors.sentCount++] = *_settings.background;
    }
    for (int idx = 0; idx < _settings.pickCount(); idx++)
    {
        colors.add(palette.rgb() + picks[idx] * 3);
        colors.sent[colors.sentCount++] = picks[idx];
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR IndexedFormat::pickColors(Canvas &canvas, Rect content,
                                      DisplayColors &colors) const
{
    if (_settings.isChoosingColors())
        return chooseColors(canvas, content, colors);
    useFixedColors(colors);
    if (canvas.kind() == CANVAS_KIND::RGB && _settings.contrast)
        PaletteQuantizer::enhance(canvas, content);
    return IMAGE_ERROR::NONE;
}

size_t IndexedFormat::pixelBytes(const Canvas &canvas, const DisplayColors &colors) const
{
    const size_t width = static_cast<size_t>(canvas.width());
    if (_settings.layout == PIXEL_LAYOUT::BIT_PLANES)
        return ((width + 7) / 8) * canvas.height() * (colors.count - 1);
    return ((width * _settings.valueBits() + 7) / 8) * canvas.height();
}

void IndexedFormat::writeHeader(const Canvas &canvas, const DisplayColors &colors,
                                uint8_t *dest) const
{
    IndexedHeader header;
    header.width = static_cast<uint16_t>(canvas.width());
    header.height = static_cast<uint16_t>(canvas.height());
    header.bitsPerPixel = static_cast<uint8_t>(
        _settings.layout == PIXEL_LAYOUT::BIT_PLANES ? 1 : _settings.valueBits());
    header.paletteEntryBytes = colors.sentCount > 0 ? 1 : 0;
    header.paletteEntries = static_cast<uint16_t>(colors.sentCount);
    memcpy(dest, &header, sizeof(header));
}

IMAGE_ERROR IndexedFormat::diffuse(const Canvas &canvas, Rect content,
                                   const DisplayColors &colors, IndexRowSink &sink) const
{
    if (canvas.kind() == CANVAS_KIND::GRAY)
    {
        GrayMap map(canvas, content, _settings.contrast);
        return Dither::gray(canvas, map, colors.levels, colors.count, _settings.dither, sink);
    }
    return Dither::palette(canvas, colors.rgb, colors.count, _settings.dither, sink);
}

IMAGE_ERROR IndexedFormat::writePixels(const Canvas &canvas, Rect content,
                                       const DisplayColors &colors, uint8_t *frame) const
{
    if (_settings.layout == PIXEL_LAYOUT::BIT_PLANES)
    {
        PlaneRowSink sink(frame, canvas.width(), canvas.height(), colors.count - 1);
        return diffuse(canvas, content, colors, sink);
    }
    PackedRowSink sink(frame, canvas.width(), _settings.valueBits(), linear_rows());
    return diffuse(canvas, content, colors, sink);
}

IMAGE_ERROR IndexedFormat::render(Canvas &canvas, Rect content, ImagePacket &out)
{
    DisplayColors colors;
    IMAGE_ERROR error = pickColors(canvas, content, colors);
    if (error != IMAGE_ERROR::NONE)
        return error;

    const size_t headerBytes = _settings.header ? sizeof(IndexedHeader) : 0;
    error = out.allocate(headerBytes + colors.sentCount + pixelBytes(canvas, colors));
    if (error != IMAGE_ERROR::NONE)
        return error;
    uint8_t *dest = out.data.get();
    if (_settings.header)
        writeHeader(canvas, colors, dest);
    memcpy(dest + headerBytes, colors.sent, colors.sentCount);
    return writePixels(canvas, content, colors, dest + headerBytes + colors.sentCount);
}
