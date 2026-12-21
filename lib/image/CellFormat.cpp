#include "CellFormat.h"

#include "ErrorDiffusion.h"
#include "ImageMemory.h"
#include "YCC.h"

#include <algorithm>
#include <cstring>

namespace
{
constexpr int kCellWidth = 8;
constexpr int kMaxColors = 16;
// chroma weight when matching and dithering
constexpr float kChromaMatch = 1.5f;

// Pixel plus the error carried to it, clamped so error cannot snowball in flat areas.
void with_error(const uint8_t *pixel, const float *carried, float rgb[3])
{
    for (int chan = 0; chan < 3; chan++)
        rgb[chan] = clamp_float(static_cast<float>(pixel[chan]) + carried[chan], -48, 303);
}

// Floyd-Steinberg: pixel posX sends its error right to this row and below to the next.
void spread(float *cur, float *next, int posX, const float err[3])
{
    for (int chan = 0; chan < 3; chan++)
    {
        cur[(posX + 2) * 3 + chan] += err[chan] * 7 / 16;
        next[posX * 3 + chan] += err[chan] * 3 / 16;
        next[(posX + 1) * 3 + chan] += err[chan] * 5 / 16;
        next[(posX + 2) * 3 + chan] += err[chan] * 1 / 16;
    }
}

class CellDitherer
{
public:
    // share is the part of an error passed on; 0 passes none, so a cell's pair is the one
    // nearest its pixels.
    CellDitherer(const CellScreen &screen, const Canvas &canvas, float *cur, float *next,
                 float share)
        : _screen(screen), _canvas(canvas), _cur(cur), _next(next), _share(share),
          _colorCount(std::min(screen.colorCount(), kMaxColors))
    {
        for (int idx = 0; idx < _colorCount; idx++)
        {
            const float *rgb = screen.color(idx);
            _ycc[idx] = to_ycc(rgb[0], rgb[1], rgb[2]);
        }
    }

    // Trial dithers a cell of the band starting at posY with every pair the screen can
    // show, error carried along each pixel row of the cell only; the first pair with the
    // lowest total wins.
    ColorPair pickPair(int posY, int cell) const
    {
        const int rows = std::min(_screen.cellHeight(), _canvas.height() - posY);
        const float zeroError[3] = {0, 0, 0};
        ColorPair best = {1, 1};
        float bestTotal = 3.4e38f;
        for (int first = 0; first < _colorCount; first++)
        {
            for (int second = first; second < _colorCount; second++)
            {
                if (!_screen.canShow({first, second}))
                    continue;
                float total = 0;
                for (int row = 0; row < rows && total < bestTotal; row++)
                {
                    const uint8_t *pixels = _canvas.row(posY + row);
                    float carry[3] = {0, 0, 0};
                    for (int idx = 0; idx < kCellWidth; idx++)
                    {
                        const int posX = cell * kCellWidth + idx;
                        const float *carried = row == 0 ? _cur + (posX + 1) * 3 : zeroError;
                        float rgb[3];
                        with_error(pixels + posX * 3, carried, rgb);
                        for (int chan = 0; chan < 3; chan++)
                            rgb[chan] += carry[chan];
                        YCC rgbYCC = to_ycc(rgb[0], rgb[1], rgb[2]);
                        float distFirst = ycc_dist2(rgbYCC, _ycc[first], kChromaMatch);
                        float distSecond = ycc_dist2(rgbYCC, _ycc[second], kChromaMatch);
                        int shown = first;
                        if (distSecond < distFirst)
                        {
                            shown = second;
                            distFirst = distSecond;
                        }
                        total += distFirst;
                        if (total >= bestTotal)
                            break;
                        const float *shownRGB = _screen.color(shown);
                        for (int chan = 0; chan < 3; chan++)
                            carry[chan] = (rgb[chan] - shownRGB[chan]) * _share * 7 / 16;
                    }
                }
                if (total < bestTotal)
                {
                    best = {first, second};
                    bestTotal = total;
                }
            }
        }
        return best;
    }

    // Dithers the 8 pixels of one cell on row posY with the pair; returns the bits, first
    // color = 1.
    uint8_t ditherCell(int posY, int cell, ColorPair pair)
    {
        const uint8_t *pixels = _canvas.row(posY);
        uint8_t bits = 0;
        for (int idx = 0; idx < kCellWidth; idx++)
        {
            const int posX = cell * kCellWidth + idx;
            float rgb[3];
            with_error(pixels + posX * 3, _cur + (posX + 1) * 3, rgb);
            YCC rgbYCC = to_ycc(rgb[0], rgb[1], rgb[2]);
            int shown = pair.second;
            const float distFirst = ycc_dist2(rgbYCC, _ycc[pair.first], kChromaMatch);
            const float distSecond = ycc_dist2(rgbYCC, _ycc[pair.second], kChromaMatch);
            if (distFirst <= distSecond)
            {
                shown = pair.first;
                bits |= 0x80 >> idx;
            }
            const float *shownRGB = _screen.color(shown);
            float err[3];
            for (int chan = 0; chan < 3; chan++)
                err[chan] = (rgb[chan] - shownRGB[chan]) * _share;
            spread(_cur, _next, posX, err);
        }
        return bits;
    }

    void endRow()
    {
        float *tmp = _cur;
        _cur = _next;
        _next = tmp;
        memset(_next, 0, sizeof(float) * 3 * (_canvas.width() + 2));
    }

private:
    const CellScreen &_screen;
    const Canvas &_canvas;
    float *_cur;
    float *_next;
    float _share;
    int _colorCount;
    YCC _ycc[kMaxColors];
};
} // namespace

size_t CellFormat::pixelBytes(const Canvas &, const DisplayColors &) const
{ return _screen.frameBytes(); }

IMAGE_ERROR CellFormat::writePixels(const Canvas &canvas, Rect, const DisplayColors &,
                                    uint8_t *frame) const
{
    const int width = canvas.width(), height = canvas.height();
    const int cells = width / kCellWidth;
    const int cellHeight = _screen.cellHeight();
    ImageBuffer<float> errBuf = image_buffer<float>(static_cast<size_t>(3) * (width + 2) * 2);
    ImageBuffer<ColorPair> bandPairs = image_buffer<ColorPair>(cells);
    if (!errBuf || !bandPairs)
        return IMAGE_ERROR::NO_MEMORY;

    const float share = settings().dither == DITHER_MODE::NONE ? 0.0f : kDiffusedShare;
    CellDitherer ditherer(_screen, canvas, errBuf.get(), errBuf.get() + 3 * (width + 2),
                          share);
    for (int bandTop = 0; bandTop < height; bandTop += cellHeight)
    {
        for (int row = bandTop; row < bandTop + cellHeight && row < height; row++)
        {
            for (int cell = 0; cell < cells; cell++)
            {
                if (row == bandTop)
                    bandPairs[cell] = ditherer.pickPair(bandTop, cell);
                const ColorPair pair = bandPairs[cell];
                frame[_screen.bitmapOffset(cell, row)] = ditherer.ditherCell(row, cell, pair);
                frame[_screen.attributeOffset(cell, row)] = _screen.attribute(pair);
            }
            ditherer.endRow();
        }
    }
    return IMAGE_ERROR::NONE;
}
