#include "ImageReader.h"

#include "ImageLimits.h"

#include <cstring>

ImageReader::ImageReader(ImageSource &source, size_t capacity)
    : _source(source), _buffer(image_buffer<uint8_t>(capacity)), _capacity(capacity)
{
}

const uint8_t *ImageReader::window(size_t *avail)
{
    if (_pos >= _len)
    {
        _pos = 0;
        _len = 0;
        if (_total < kMaxImageBytes)
        {
            size_t want = kMaxImageBytes - _total;
            if (want > _capacity)
                want = _capacity;
            _len = _source.read(_buffer.get(), want);
            _total += _len;
        }
        else if (!_overLimit)
        {
            uint8_t extra;
            _overLimit = _source.read(&extra, 1) != 0;
        }
    }
    *avail = _len - _pos;
    return _buffer.get() + _pos;
}

size_t ImageReader::readn(uint8_t *dest, size_t count)
{
    size_t done = 0;
    while (done < count)
    {
        size_t avail;
        const uint8_t *win = window(&avail);
        if (avail == 0)
            break;
        if (avail > count - done)
            avail = count - done;
        memcpy(dest + done, win, avail);
        consume(avail);
        done += avail;
    }
    return done;
}

int ImageReader::get_refilled()
{
    uint8_t byte;
    return readn(&byte, 1) == 1 ? byte : -1;
}

size_t ImageReader::skip(size_t count)
{
    size_t done = 0;
    while (done < count)
    {
        size_t avail;
        window(&avail);
        if (avail == 0)
            break;
        if (avail > count - done)
            avail = count - done;
        consume(avail);
        done += avail;
    }
    return done;
}
