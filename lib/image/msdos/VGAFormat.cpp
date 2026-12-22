#include "VGAFormat.h"

#include "ErrorDiffusion.h"
#include "InverseColorMatcher.h"
#include "MedianCut.h"
#include "PaletteQuantizer.h"

#include <cstring>

namespace
{
constexpr int kEntries = 256;
constexpr int kEntryBytes = 3;
constexpr int kPixelBits = 8;
constexpr size_t kPaletteBytes = kEntries * kEntryBytes;

// 8-bit level to the nearest 6-bit DAC value.
inline uint8_t to_dac(uint8_t level)
{ return static_cast<uint8_t>((level * 63u + 127u) / 255u); }

// 6-bit DAC value to the 8-bit level it shows.
inline uint8_t from_dac(uint8_t dac) { return static_cast<uint8_t>((dac * 255u + 31u) / 63u); }
} // namespace

IMAGE_ERROR VGAFormat::pickColors(Canvas &canvas, Rect content, DisplayColors &)
{
    if (settings().contrast)
        PaletteQuantizer::enhance(canvas, content);
    // Too big for the stack of the converter's task.
    _dac = image_buffer<uint8_t>(kPaletteBytes);
    _shown = image_buffer<uint8_t>(kPaletteBytes);
    if (!_dac || !_shown)
        return IMAGE_ERROR::NO_MEMORY;

    IMAGE_ERROR error = MedianCut::build(canvas, _shown.get(), _colorCount);
    if (error != IMAGE_ERROR::NONE)
        return error;
    for (int idx = 0; idx < _colorCount * kEntryBytes; idx++)
    {
        _dac[idx] = to_dac(_shown[idx]);
        _shown[idx] = from_dac(_dac[idx]);
    }
    return IMAGE_ERROR::NONE;
}

size_t VGAFormat::pixelBytes(const Canvas &canvas, const DisplayColors &) const
{ return kPaletteBytes + static_cast<size_t>(canvas.width()) * canvas.height(); }

IMAGE_ERROR VGAFormat::writePixels(const Canvas &canvas, Rect, const DisplayColors &,
                                   uint8_t *frame) const
{
    // The buffer is zero-filled, so entries the picture does not use are black.
    memcpy(frame, _dac.get(), kPaletteBytes);
    InverseColorMatcher matcher;
    IMAGE_ERROR error = matcher.init(_shown.get(), _colorCount);
    if (error != IMAGE_ERROR::NONE)
        return error;
    const float share = settings().dither == DITHER_MODE::NONE ? 0.0f : kDiffusedShare;
    PackedRowSink sink(frame + kPaletteBytes, canvas.width(), kPixelBits, linear_rows());
    return diffuse_rgb(canvas, matcher, share, sink);
}
