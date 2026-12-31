#include "Resampler.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

namespace
{
constexpr int64_t kEnlargeLimit = int64_t{1} << 30;
} // namespace

IMAGE_ERROR Resampler::plan(int origW, int origH, int *dstW, int *dstH)
{
    const bool transposed = _orientation.transposed;
    IMAGE_ERROR error =
        _fit.place(transposed ? origH : origW, transposed ? origW : origH, _placement);
    if (error != IMAGE_ERROR::NONE)
        return error;
    error = _canvas.alloc(_placement.width, _placement.height, _kind);
    if (error != IMAGE_ERROR::NONE)
        return error;
    _destRect = _orientation.toStored(_placement.dest, _placement.width, _placement.height);
    _content = _orientation.toStored(_placement.content, _placement.width, _placement.height);
    *dstW = _destRect.right - _destRect.left;
    *dstH = _destRect.bottom - _destRect.top;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR Resampler::begin(int srcW, int srcH)
{
    _srcW = srcW;
    _srcH = srcH;
    _destW = _destRect.right - _destRect.left;
    _destH = _destRect.bottom - _destRect.top;
    _active = _destW > 0 && _destH > 0 && _content.right > _content.left &&
              _content.bottom > _content.top;
    _expectY = 0;
    if (!_active)
        return IMAGE_ERROR::NONE; // nothing visible: rows are ignored
    if (srcW > 65535 || srcH > 65535 || _destW > 65535 || _destH > 65535)
        return IMAGE_ERROR::TOO_LARGE;
    // The enlarging paths multiply a destination index by the source size in 32 bits.
    if ((srcW <= _destW && static_cast<int64_t>(srcW) * _destW >= kEnlargeLimit) ||
        (srcH <= _destH && static_cast<int64_t>(srcH) * _destH >= kEnlargeLimit))
        return IMAGE_ERROR::TOO_LARGE;
    _visW = _content.right - _content.left;
    _vx0 = _content.left - _destRect.left;
    _vy0 = _content.top - _destRect.top;
    _vy1 = _content.bottom - _destRect.top;
    size_t rowU16 = static_cast<size_t>(_visW) * 3;
    _hrow = image_buffer<uint16_t>(rowU16);
    _outRow = image_buffer<uint8_t>(rowU16);
    if (!_hrow || !_outRow)
        return IMAGE_ERROR::NO_MEMORY;
    if (_srcH > _destH)
    {
        _acc = image_buffer<uint32_t>(rowU16);
        if (!_acc)
            return IMAGE_ERROR::NO_MEMORY;
    }
    else
    {
        _prevH = image_buffer<uint16_t>(rowU16);
        _curH = image_buffer<uint16_t>(rowU16);
        if (!_prevH || !_curH)
            return IMAGE_ERROR::NO_MEMORY;
    }
    _destRow = 0;
    _pos = 0;
    return IMAGE_ERROR::NONE;
}

// Horizontal pass for one source row. out[] = value * 256 (8 fractional bits)
// for the visible destination columns only.
void Resampler::hscale(const uint8_t *rgb, uint16_t *out)
{
    const uint32_t srcW = _srcW, destW = _destW;
    if (srcW > destW)
    {
        // area average: source column c covers [c*destW,(c+1)*destW), dest column d covers
        // [d*srcW,(d+1)*srcW)
        uint32_t acc[3] = {0, 0, 0};
        uint32_t pos = 0, srcX = 0, destI = 0;
        const uint32_t half = srcW / 2;
        while (srcX < srcW && destI < destW)
        {
            uint32_t srcEnd = (srcX + 1) * destW, destEnd = (destI + 1) * srcW;
            uint32_t end = srcEnd < destEnd ? srcEnd : destEnd;
            uint32_t overlap = end - pos;
            const uint8_t *pixel = rgb + srcX * 3;
            acc[0] += overlap * pixel[0];
            acc[1] += overlap * pixel[1];
            acc[2] += overlap * pixel[2];
            pos = end;
            if (end == destEnd)
            {
                if (static_cast<int>(destI) >= _vx0 && static_cast<int>(destI) < _vx0 + _visW)
                {
                    uint16_t *dst = out + (destI - _vx0) * 3;
                    // acc <= 255*srcW; *256 fits in uint32 for srcW <= 65535
                    dst[0] = static_cast<uint16_t>((acc[0] * 256 + half) / srcW);
                    dst[1] = static_cast<uint16_t>((acc[1] * 256 + half) / srcW);
                    dst[2] = static_cast<uint16_t>((acc[2] * 256 + half) / srcW);
                }
                acc[0] = acc[1] = acc[2] = 0;
                destI++;
            }
            if (end == srcEnd)
                srcX++;
        }
    }
    else
    {
        for (int col = 0; col < _visW; col++)
        {
            uint32_t destI = _vx0 + col;
            int32_t num = static_cast<int32_t>((2 * destI + 1) * srcW) -
                          static_cast<int32_t>(destW); // 2*destW units
            uint32_t idx = 0, frac = 0;
            if (num > 0)
            {
                idx = static_cast<uint32_t>(num) / (2 * destW);
                frac = (static_cast<uint32_t>(num) % (2 * destW)) * 256 / (2 * destW);
            }
            uint32_t idx1 = idx + 1 < srcW ? idx + 1 : srcW - 1;
            if (idx > srcW - 1)
                idx = srcW - 1;
            const uint8_t *nearPixel = rgb + idx * 3, *farPixel = rgb + idx1 * 3;
            for (int chan = 0; chan < 3; chan++)
                out[col * 3 + chan] = static_cast<uint16_t>(nearPixel[chan] * (256 - frac) +
                                                            farPixel[chan] * frac);
        }
    }
}

void Resampler::put_row(int destRow, const uint8_t *rgb888)
{
    if (destRow < _vy0 || destRow >= _vy1)
        return;
    const int bytes = _canvas.bytesPerPixel();
    int destX = _content.left, destY = _destRect.top + destRow;
    int step = bytes; // from one pixel of the row to the next on the canvas
    if (_orientation.transposed)
    {
        std::swap(destX, destY);
        step = _canvas.width() * bytes;
    }
    if (_orientation.mirroredX)
        destX = _canvas.width() - 1 - destX;
    if (_orientation.mirroredY)
        destY = _canvas.height() - 1 - destY;
    if (_orientation.transposed ? _orientation.mirroredY : _orientation.mirroredX)
        step = -step;
    uint8_t *dest = _canvas.row(destY) + destX * bytes;
    if (_canvas.kind() == CANVAS_KIND::GRAY)
    {
        for (int col = 0; col < _visW; col++)
            dest[col * step] = luma_of(rgb888 + col * 3);
    }
    else if (step == bytes)
        memcpy(dest, rgb888, static_cast<size_t>(_visW) * 3);
    else
    {
        for (int col = 0; col < _visW; col++)
            memcpy(dest + col * step, rgb888 + col * 3, 3);
    }
}

// Vertical shrink: source row r covers [r*destH,(r+1)*destH), dest row d covers
// [d*srcH,(d+1)*srcH). acc <= srcH*65280 < 2^32 for srcH <= 65535.
void Resampler::shrink_row(const uint16_t *hrow)
{
    const uint32_t srcH = _srcH, destH = _destH;
    uint32_t srcEnd = (_expectY + 1) * destH;
    const size_t count = static_cast<size_t>(_visW) * 3;
    while (_pos < srcEnd && static_cast<uint32_t>(_destRow) < destH)
    {
        uint32_t destEnd = (_destRow + 1) * srcH;
        uint32_t end = srcEnd < destEnd ? srcEnd : destEnd;
        uint32_t overlap = end - _pos;
        bool visible = _destRow >= _vy0 && _destRow < _vy1;
        if (visible)
            for (size_t idx = 0; idx < count; idx++)
                _acc[idx] += overlap * hrow[idx];
        _pos = end;
        if (end == destEnd)
        {
            if (visible)
            {
                uint32_t div = srcH * 256, half = div / 2;
                for (size_t idx = 0; idx < count; idx++)
                {
                    uint32_t val = (_acc[idx] + half) / div;
                    _outRow[idx] = static_cast<uint8_t>(val > 255 ? 255 : val);
                }
                memset(_acc.get(), 0, count * 4);
                put_row(_destRow, _outRow.get());
            }
            _destRow++;
        }
    }
}

// Vertical linear enlarge: emit every dest row whose upper source row is now available.
void Resampler::grow_rows(int srcY)
{
    const uint32_t srcH = _srcH, destH = _destH;
    const size_t count = static_cast<size_t>(_visW) * 3;
    while (static_cast<uint32_t>(_destRow) < destH)
    {
        int32_t num =
            static_cast<int32_t>((2 * _destRow + 1) * srcH) - static_cast<int32_t>(destH);
        uint32_t idx = 0, frac = 0;
        if (num > 0)
        {
            idx = static_cast<uint32_t>(num) / (2 * destH);
            frac = (static_cast<uint32_t>(num) % (2 * destH)) * 256 / (2 * destH);
        }
        uint32_t upperRow = idx < srcH - 1 ? idx : srcH - 1;
        uint32_t lowerRow = idx + 1 < srcH ? idx + 1 : srcH - 1;
        if (lowerRow > static_cast<uint32_t>(srcY))
            break; // need a later row
        if (_destRow >= _vy0 && _destRow < _vy1)
        {
            const uint16_t *rowLo =
                upperRow == static_cast<uint32_t>(srcY) ? _curH.get() : _prevH.get();
            const uint16_t *rowHi = _curH.get();
            for (size_t col = 0; col < count; col++)
            {
                uint32_t val = (static_cast<uint32_t>(rowLo[col]) * (256 - frac) +
                                static_cast<uint32_t>(rowHi[col]) * frac + 32768) >>
                               16;
                _outRow[col] = static_cast<uint8_t>(val > 255 ? 255 : val);
            }
            put_row(_destRow, _outRow.get());
        }
        _destRow++;
    }
}

IMAGE_ERROR Resampler::row(int rowY, const uint8_t *rgb)
{
    if (rowY != _expectY || rowY >= _srcH)
        return IMAGE_ERROR::CORRUPT;
    if (!_active)
    {
        _expectY++;
        return IMAGE_ERROR::NONE;
    }
    if (_srcH > _destH)
    {
        hscale(rgb, _hrow.get());
        shrink_row(_hrow.get());
    }
    else
    {
        _prevH.swap(_curH);
        hscale(rgb, _curH.get());
        if (rowY == 0)
            memcpy(_prevH.get(), _curH.get(), static_cast<size_t>(_visW) * 6);
        grow_rows(rowY);
    }
    _expectY++;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR Resampler::end()
{ return _expectY == _srcH ? IMAGE_ERROR::NONE : IMAGE_ERROR::TRUNCATED; }
