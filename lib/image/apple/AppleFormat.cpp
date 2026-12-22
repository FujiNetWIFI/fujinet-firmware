#include "AppleFormat.h"

#include "AppleHiresSink.h"
#include "AppleLoresPalette.h"

AppleFormat::AppleFormat(const IndexedSettings &settings, int banks, int dotsPerPixel,
                         const uint8_t *patterns)
    : IndexedFormat(settings), _banks(banks), _dotsPerPixel(dotsPerPixel), _patterns(patterns)
{
}

IMAGE_ERROR AppleFormat::runHiRes(const IndexedSettings &settings, FormatUser &user)
{
    AppleFormat format(settings, 1, 1, kAppleMonoDots);
    return user.use(format);
}

IMAGE_ERROR AppleFormat::runDoubleMono(const IndexedSettings &settings, FormatUser &user)
{
    AppleFormat format(settings, 2, 1, kAppleMonoDots);
    return user.use(format);
}

IMAGE_ERROR AppleFormat::runDoubleColor(const IndexedSettings &settings, FormatUser &user)
{
    AppleFormat format(settings, 2, 4, kAppleLoresDots);
    return user.use(format);
}

size_t AppleFormat::pixelBytes(const Canvas &, const DisplayColors &) const
{ return _banks * AppleHiresSink::kPageBytes; }

IMAGE_ERROR AppleFormat::writePixels(const Canvas &canvas, Rect content,
                                     const DisplayColors &colors, uint8_t *frame) const
{
    AppleHiresSink sink(frame, canvas.width(), _dotsPerPixel, _patterns, _banks);
    return diffuse(canvas, content, colors, sink);
}
