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

std::string_view trim(std::string_view text)
{
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    return text;
}
} // namespace

ImageConversion::ImageConversion(ImageSource &source, std::unique_ptr<ScreenFormat> format)
    : _source(source), _format(std::move(format))
{
}

IMAGE_ERROR ImageConversion::run(const std::atomic<bool> &cancel)
{
    if (!_format)
        return IMAGE_ERROR::UNSUPPORTED;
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
    const ScreenGeometry geometry = _format->geometry();
    IMAGE_ERROR error = canvas.alloc(geometry.physW, geometry.physH, _format->canvasKind());
    if (error != IMAGE_ERROR::NONE)
        return error;

    Resampler resampler(canvas, geometry, _format->crop());
    error = decoder->decode(reader, resampler);
    if (cancel.load())
        return IMAGE_ERROR::CANCELLED;
    if (reader.overLimit())
        return IMAGE_ERROR::TOO_LARGE;
    // a damaged JPEG that still gave every row is as good as it will get
    if (error != IMAGE_ERROR::NONE && !decoder->rowsComplete())
        return error;
    return _format->render(canvas, resampler.content(), _packet);
}

IMAGE_ERROR apply_image_options(ScreenFormat &format, std::string_view query)
{
    while (!query.empty())
    {
        size_t comma = query.find(',');
        std::string_view item = trim(query.substr(0, comma));
        query = comma == std::string_view::npos ? std::string_view() : query.substr(comma + 1);
        if (item.empty())
            continue;
        size_t equals = item.find('=');
        std::string_view name = equals == std::string_view::npos ? item : item.substr(0, equals);
        std::string_view value = equals == std::string_view::npos ? std::string_view() : item.substr(equals + 1);
        IMAGE_ERROR error = format.setOption(name, value);
        if (error != IMAGE_ERROR::NONE)
            return error;
    }
    return IMAGE_ERROR::NONE;
}
