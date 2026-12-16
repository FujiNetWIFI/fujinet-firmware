#include "ImageConversion.h"

#include "Canvas.h"
#include "ImageDecoder.h"
#include "ImageReader.h"
#include "Resampler.h"

#include <cstring>
#include <utility>

namespace
{
constexpr size_t kSniffBytes = 8;

// Reads as end of stream once the cancel flag is set.
class CancelSource : public ImageSource
{
public:
    CancelSource(ImageSource &source, const std::atomic<bool> &cancel) : _source(source), _cancel(cancel) {}

    size_t read(uint8_t *buf, size_t max) override
    {
        if (_cancel.load())
            return 0;
        return _source.read(buf, max);
    }

private:
    ImageSource &_source;
    const std::atomic<bool> &_cancel;
};

// Replays the sniffed bytes, then continues with the real source.
class PrefixSource : public ImageSource
{
public:
    PrefixSource(ImageSource &source, const uint8_t *prefix, size_t count) : _source(source), _count(count)
    {
        memcpy(_prefix, prefix, count);
    }

    size_t read(uint8_t *buf, size_t max) override
    {
        if (_pos < _count)
        {
            size_t count = _count - _pos < max ? _count - _pos : max;
            memcpy(buf, _prefix + _pos, count);
            _pos += count;
            return count;
        }
        return _source.read(buf, max);
    }

private:
    ImageSource &_source;
    uint8_t _prefix[kSniffBytes];
    size_t _count;
    size_t _pos = 0;
};

} // namespace

ImageConversion::ImageConversion(ImageSource &source, const ImageSpec &spec)
    : _source(source), _spec(spec)
{
}

IMAGE_ERROR ImageConversion::run(const std::atomic<bool> &cancel)
{
    return _spec.withFormat([&](ScreenFormat &format) { return convert(format, cancel); });
}

IMAGE_ERROR ImageConversion::convert(ScreenFormat &format, const std::atomic<bool> &cancel)
{
    CancelSource cancelSource(_source, cancel);
    uint8_t head[kSniffBytes];
    size_t got = 0;
    while (got < sizeof(head))
    {
        size_t count = cancelSource.read(head + got, sizeof(head) - got);
        if (count == 0)
            break;
        got += count;
    }
    if (cancel.load())
        return IMAGE_ERROR::CANCELLED;
    std::unique_ptr<ImageDecoder> decoder = ImageDecoder::forSignature(head, got);
    if (!decoder)
        return IMAGE_ERROR::NOT_AN_IMAGE;

    PrefixSource prefixSource(cancelSource, head, got);
    ImageReader reader(prefixSource);
    if (reader.status() != IMAGE_ERROR::NONE)
        return reader.status();
    Canvas canvas;
    Resampler resampler(canvas, _spec.fit(), format.canvasKind());
    IMAGE_ERROR error = decoder->decode(reader, resampler);
    if (cancel.load())
        return IMAGE_ERROR::CANCELLED;
    if (reader.overLimit())
        return IMAGE_ERROR::TOO_LARGE;
    if (error != IMAGE_ERROR::NONE)
        return error;
    // the canvas is made once the decoder has reported the size
    if (canvas.data() == nullptr)
        return IMAGE_ERROR::CORRUPT;
    return format.render(canvas, resampler.content(), _packet);
}
