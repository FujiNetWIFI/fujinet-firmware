#include "Resampler.h"

#include <cmath>
#include <cstring>

IMAGE_ERROR Resampler::plan(int origW, int origH, int *dstW, int *dstH)
{
    _dr = fit_rect(origW, origH, _geometry, _crop);
    *dstW = _dr.x1 - _dr.x0;
    *dstH = _dr.y1 - _dr.y0;
    _content = {_dr.x0 > 0 ? _dr.x0 : 0, _dr.y0 > 0 ? _dr.y0 : 0, _dr.x1 < _canvas.width() ? _dr.x1 : _canvas.width(),
                _dr.y1 < _canvas.height() ? _dr.y1 : _canvas.height()};
    if (_content.x1 < _content.x0) _content.x1 = _content.x0;
    if (_content.y1 < _content.y0) _content.y1 = _content.y0;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR Resampler::begin(int srcW, int srcH)
{
    _srcW = srcW;
    _srcH = srcH;
    _dw = _dr.x1 - _dr.x0;
    _dh = _dr.y1 - _dr.y0;
    _active = _dw > 0 && _dh > 0 && _content.x1 > _content.x0 && _content.y1 > _content.y0;
    _expectY = 0;
    if (!_active) return IMAGE_ERROR::NONE;  // nothing visible: rows are ignored (Go draws nothing either)
    if (srcW > 65535 || srcH > 65535 || _dw > 65535 || _dh > 65535) return IMAGE_ERROR::TOO_LARGE;
    _visW = _content.x1 - _content.x0;
    _vx0 = _content.x0 - _dr.x0;
    _vy0 = _content.y0 - _dr.y0;
    _vy1 = _content.y1 - _dr.y0;
    size_t rowU16 = static_cast<size_t>(_visW) * 3;
    _hrow = image_buffer<uint16_t>(rowU16);
    _outRow = image_buffer<uint8_t>(rowU16);
    if (!_hrow || !_outRow) return IMAGE_ERROR::NO_MEMORY;
    if (_srcH > _dh) {
        _acc = image_buffer<uint32_t>(rowU16);
        if (!_acc) return IMAGE_ERROR::NO_MEMORY;
    } else {
        _prevH = image_buffer<uint16_t>(rowU16);
        _curH = image_buffer<uint16_t>(rowU16);
        if (!_prevH || !_curH) return IMAGE_ERROR::NO_MEMORY;
    }
    _destRow = 0;
    _pos = 0;
    return IMAGE_ERROR::NONE;
}

// Horizontal pass for one source row. out[] = value * 256 (8 fractional bits)
// for the visible destination columns only.
void Resampler::hscale(const uint8_t *rgb, uint16_t *out)
{
    const uint32_t sw = _srcW, dw = _dw;
    if (sw > dw) {
        // area average: source pixel x covers [x*dw,(x+1)*dw), dest col i covers [i*sw,(i+1)*sw)
        uint32_t acc[3] = {0, 0, 0};
        uint32_t pos = 0, srcX = 0, destI = 0;
        const uint32_t half = sw / 2;
        while (srcX < sw && destI < dw) {
            uint32_t srcEnd = (srcX + 1) * dw, destEnd = (destI + 1) * sw;
            uint32_t end = srcEnd < destEnd ? srcEnd : destEnd;
            uint32_t overlap = end - pos;
            const uint8_t *px = rgb + srcX * 3;
            acc[0] += overlap * px[0];
            acc[1] += overlap * px[1];
            acc[2] += overlap * px[2];
            pos = end;
            if (end == destEnd) {
                if (static_cast<int>(destI) >= _vx0 && static_cast<int>(destI) < _vx0 + _visW) {
                    uint16_t *dst = out + (destI - _vx0) * 3;
                    // acc <= 255*sw; *256 fits in uint32 for sw <= 65535
                    dst[0] = static_cast<uint16_t>((acc[0] * 256 + half) / sw);
                    dst[1] = static_cast<uint16_t>((acc[1] * 256 + half) / sw);
                    dst[2] = static_cast<uint16_t>((acc[2] * 256 + half) / sw);
                }
                acc[0] = acc[1] = acc[2] = 0;
                destI++;
            }
            if (end == srcEnd) srcX++;
        }
    } else {
        for (int col = 0; col < _visW; col++) {
            uint32_t destI = _vx0 + col;
            int32_t num = static_cast<int32_t>((2 * destI + 1) * sw) - static_cast<int32_t>(dw);  // 2*dw units
            uint32_t idx = 0, frac = 0;
            if (num > 0) {
                idx = static_cast<uint32_t>(num) / (2 * dw);
                frac = (static_cast<uint32_t>(num) % (2 * dw)) * 256 / (2 * dw);
            }
            uint32_t idx1 = idx + 1 < sw ? idx + 1 : sw - 1;
            if (idx > sw - 1) idx = sw - 1;
            const uint8_t *pa = rgb + idx * 3, *pb = rgb + idx1 * 3;
            for (int chan = 0; chan < 3; chan++) out[col * 3 + chan] = static_cast<uint16_t>(pa[chan] * (256 - frac) + pb[chan] * frac);
        }
    }
}

void Resampler::put_row(int destRow, const uint8_t *rgb888)
{
    if (destRow < _vy0 || destRow >= _vy1) return;
    uint8_t *dest = _canvas.row(_dr.y0 + destRow) + _content.x0 * _canvas.bytesPerPixel();
    if (_canvas.kind() == CANVAS_KIND::RGB) {
        memcpy(dest, rgb888, static_cast<size_t>(_visW) * 3);
        return;
    }
    for (int col = 0; col < _visW; col++) dest[col] = luma_of(rgb888 + col * 3);
}

// Vertical shrink: source row y covers [y*dh,(y+1)*dh), dest row j covers [j*sh,(j+1)*sh).
// acc <= sh*65280 < 2^32 for sh <= 65535.
void Resampler::shrink_row(const uint16_t *hrow)
{
    const uint32_t sh = _srcH, dh = _dh;
    uint32_t srcEnd = (_expectY + 1) * dh;
    const size_t count = static_cast<size_t>(_visW) * 3;
    while (_pos < srcEnd && static_cast<uint32_t>(_destRow) < dh) {
        uint32_t destEnd = (_destRow + 1) * sh;
        uint32_t end = srcEnd < destEnd ? srcEnd : destEnd;
        uint32_t overlap = end - _pos;
        bool visible = _destRow >= _vy0 && _destRow < _vy1;
        if (visible)
            for (size_t idx = 0; idx < count; idx++) _acc[idx] += overlap * hrow[idx];
        _pos = end;
        if (end == destEnd) {
            if (visible) {
                uint32_t div = sh * 256, half = div / 2;
                for (size_t idx = 0; idx < count; idx++) {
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
    const uint32_t sh = _srcH, dh = _dh;
    const size_t count = static_cast<size_t>(_visW) * 3;
    while (static_cast<uint32_t>(_destRow) < dh) {
        int32_t num = static_cast<int32_t>((2 * _destRow + 1) * sh) - static_cast<int32_t>(dh);
        uint32_t idx = 0, frac = 0;
        if (num > 0) {
            idx = static_cast<uint32_t>(num) / (2 * dh);
            frac = (static_cast<uint32_t>(num) % (2 * dh)) * 256 / (2 * dh);
        }
        uint32_t lo = idx < sh - 1 ? idx : sh - 1;
        uint32_t hi = idx + 1 < sh ? idx + 1 : sh - 1;
        if (hi > static_cast<uint32_t>(srcY)) break;  // need a later row
        if (_destRow >= _vy0 && _destRow < _vy1) {
            const uint16_t *rowLo = lo == static_cast<uint32_t>(srcY) ? _curH.get() : _prevH.get();
            const uint16_t *rowHi = _curH.get();
            for (size_t col = 0; col < count; col++) {
                uint32_t val = (static_cast<uint32_t>(rowLo[col]) * (256 - frac) + static_cast<uint32_t>(rowHi[col]) * frac + 32768) >> 16;
                _outRow[col] = static_cast<uint8_t>(val > 255 ? 255 : val);
            }
            put_row(_destRow, _outRow.get());
        }
        _destRow++;
    }
}

IMAGE_ERROR Resampler::row(int rowY, const uint8_t *rgb)
{
    if (rowY != _expectY || rowY >= _srcH) return IMAGE_ERROR::CORRUPT;
    if (!_active) {
        _expectY++;
        return IMAGE_ERROR::NONE;
    }
    if (_srcH > _dh) {
        hscale(rgb, _hrow.get());
        shrink_row(_hrow.get());
    } else {
        _prevH.swap(_curH);
        hscale(rgb, _curH.get());
        if (rowY == 0) memcpy(_prevH.get(), _curH.get(), static_cast<size_t>(_visW) * 6);
        grow_rows(rowY);
    }
    _expectY++;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR Resampler::end() { return _expectY == _srcH ? IMAGE_ERROR::NONE : IMAGE_ERROR::TRUNCATED; }
