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
const float kNoError[3] = {0, 0, 0};
// weight of the noise a blend of two colors adds
constexpr float kDitherNoise = 0.15f;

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

// Where the nearest blend of two colors to a pixel lies: 0 is the first, 1 the second.
float blend_mix(const YCC &pixel, const YCC &first, const YCC &second, float chroma)
{
    const float diffLum = second.lum - first.lum;
    const float diffChromaB = second.chromaB - first.chromaB;
    const float diffChromaR = second.chromaR - first.chromaR;
    const float span =
        diffLum * diffLum + chroma * (diffChromaB * diffChromaB + diffChromaR * diffChromaR);
    if (span == 0)
        return 0;
    const float along = (pixel.lum - first.lum) * diffLum +
                        chroma * ((pixel.chromaB - first.chromaB) * diffChromaB +
                                  (pixel.chromaR - first.chromaR) * diffChromaR);
    return clamp_float(along / span, 0, 1);
}

// Cost of showing a pixel by dithering between two colors: the distance from the pixel to
// the nearest blend of them, plus a penalty for the noise that blend needs.
float blend_cost(const YCC &pixel, const YCC &first, const YCC &second, float chroma)
{
    const float diffLum = second.lum - first.lum;
    const float diffChromaB = second.chromaB - first.chromaB;
    const float diffChromaR = second.chromaR - first.chromaR;
    const float span =
        diffLum * diffLum + chroma * (diffChromaB * diffChromaB + diffChromaR * diffChromaR);
    if (span == 0)
        return ycc_dist2(pixel, first, chroma);
    const float mix = blend_mix(pixel, first, second, chroma);
    YCC blend;
    blend.lum = first.lum + mix * diffLum;
    blend.chromaB = first.chromaB + mix * diffChromaB;
    blend.chromaR = first.chromaR + mix * diffChromaR;
    return ycc_dist2(pixel, blend, chroma) + kDitherNoise * mix * (1 - mix) * span;
}

class CellDitherer
{
public:
    // share is the part of an error passed on; 0 passes none, so nothing is blended.
    // cellPixels holds one cell: kCellWidth times the screen's cell height.
    CellDitherer(const CellScreen &screen, const Canvas &canvas, float *cur, float *next,
                 YCC *cellPixels, float share)
        : _screen(screen), _canvas(canvas), _cur(cur), _next(next), _cellPixels(cellPixels),
          _share(share), _colorCount(std::min(screen.colorCount(), kMaxColors))
    {
        for (int idx = 0; idx < _colorCount; idx++)
        {
            const float *rgb = screen.color(idx);
            _ycc[idx] = to_ycc(rgb[0], rgb[1], rgb[2]);
        }
    }

    // The pair for a cell of the band starting at bandTop: the one whose blends come
    // nearest its pixels. A one-row cell counts the error carried into it, which keeps a
    // smooth gradient from switching pairs in whole runs of cells; in a taller cell that
    // error reaches only the top row and flips pairs at random. The first lowest total wins.
    ColorPair pickPair(int bandTop, int cell)
    {
        const int rows = std::min(_screen.cellHeight(), _canvas.height() - bandTop);
        const bool isOneRow = _screen.cellHeight() == 1;
        for (int row = 0; row < rows; row++)
        {
            const uint8_t *rgb = _canvas.row(bandTop + row) + cell * kCellWidth * 3;
            for (int idx = 0; idx < kCellWidth; idx++)
            {
                const uint8_t *pixel = rgb + idx * 3;
                const int posX = cell * kCellWidth + idx;
                const float *incoming = isOneRow ? _cur + (posX + 1) * 3 : kNoError;
                float carried[3];
                with_error(pixel, incoming, carried);
                _cellPixels[row * kCellWidth + idx] =
                    to_ycc(carried[0], carried[1], carried[2]);
            }
        }
        const int pixelCount = rows * kCellWidth;
        ColorPair best = {1, 1};
        float bestTotal = 3.4e38f;
        for (int first = 0; first < _colorCount; first++)
        {
            for (int second = first; second < _colorCount; second++)
            {
                if (!_screen.canShow({first, second}))
                    continue;
                float total = 0;
                for (int idx = 0; idx < pixelCount && total < bestTotal; idx++)
                    total += pixelCost(_cellPixels[idx], _ycc[first], _ycc[second]);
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
            float target[3] = {rgb[0], rgb[1], rgb[2]};
            if (_screen.cellHeight() > 1)
                onPairLine(rgbYCC, pair, target);
            float err[3];
            for (int chan = 0; chan < 3; chan++)
                err[chan] = (target[chan] - shownRGB[chan]) * _share;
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
    // The nearest blend of the pair to a pixel. Error off the pair's line is one no blend of
    // a tall cell's pair can show, so passing it on streaks the edge of the next cell; a
    // one-row cell needs it, since mixing neighbouring cells is how it shows other colors.
    void onPairLine(const YCC &pixel, ColorPair pair, float rgb[3]) const
    {
        const float mix = blend_mix(pixel, _ycc[pair.first], _ycc[pair.second], kChromaMatch);
        const float *firstRGB = _screen.color(pair.first);
        const float *secondRGB = _screen.color(pair.second);
        for (int chan = 0; chan < 3; chan++)
            rgb[chan] = firstRGB[chan] + mix * (secondRGB[chan] - firstRGB[chan]);
    }

    float pixelCost(const YCC &pixel, const YCC &first, const YCC &second) const
    {
        if (_share == 0)
        {
            return std::min(ycc_dist2(pixel, first, kChromaMatch),
                            ycc_dist2(pixel, second, kChromaMatch));
        }
        return blend_cost(pixel, first, second, kChromaMatch);
    }

    const CellScreen &_screen;
    const Canvas &_canvas;
    float *_cur;
    float *_next;
    YCC *_cellPixels;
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
    ImageBuffer<YCC> cellPixels =
        image_buffer<YCC>(static_cast<size_t>(kCellWidth) * cellHeight);
    if (!errBuf || !bandPairs || !cellPixels)
        return IMAGE_ERROR::NO_MEMORY;

    const float share = settings().dither == DITHER_MODE::NONE ? 0.0f : kDiffusedShare;
    CellDitherer ditherer(_screen, canvas, errBuf.get(), errBuf.get() + 3 * (width + 2),
                          cellPixels.get(), share);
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
