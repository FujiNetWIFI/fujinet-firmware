#include "TMS9918Format.h"

#include "ErrorDiffusion.h"
#include "ImageMemory.h"
#include "TMS9918Palette.h"
#include "YCC.h"

#include <cstring>

namespace
{
constexpr int kTableBytes = 6144;
constexpr int kBankBytes = 2048;
constexpr int kCellWidth = 8;
constexpr int kColorCount = 16;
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

struct ColorPair
{
    int first;
    int second;
};

class Graphics2Cells
{
public:
    // share is the part of an error passed on; 0 passes none, so a cell's pair is the one
    // nearest its pixels.
    Graphics2Cells(const Canvas &canvas, float *cur, float *next, float share)
        : _canvas(canvas), _cur(cur), _next(next), _share(share)
    {
        for (int idx = 0; idx < kColorCount; idx++)
            _ycc[idx] = to_ycc(kTMS9918RGB[idx][0], kTMS9918RGB[idx][1], kTMS9918RGB[idx][2]);
    }

    // Dithers one 8 x 1 cell with the pair that leaves the least error in it; returns the
    // pair and the bits, foreground = 1.
    ColorPair ditherCell(int posY, int cell, uint8_t &bits)
    {
        const ColorPair pair = pickPair(posY, cell);
        const uint8_t *pixels = _canvas.row(posY);
        bits = 0;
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
            float err[3];
            for (int chan = 0; chan < 3; chan++)
                err[chan] = (rgb[chan] - kTMS9918RGB[shown][chan]) * _share;
            spread(_cur, _next, posX, err);
        }
        return pair;
    }

    void endRow()
    {
        float *tmp = _cur;
        _cur = _next;
        _next = tmp;
        memset(_next, 0, sizeof(float) * 3 * (_canvas.width() + 2));
    }

private:
    // Trial dithers with every pair of colors 1 to 15, error carried along the cell only; the
    // first pair with the lowest total wins.
    ColorPair pickPair(int posY, int cell) const
    {
        const uint8_t *pixels = _canvas.row(posY);
        ColorPair best = {1, 1};
        float bestTotal = 3.4e38f;
        for (int first = 1; first < kColorCount; first++)
        {
            for (int second = first; second < kColorCount; second++)
            {
                float carry[3] = {0, 0, 0};
                float total = 0;
                for (int idx = 0; idx < kCellWidth; idx++)
                {
                    const int posX = cell * kCellWidth + idx;
                    float rgb[3];
                    with_error(pixels + posX * 3, _cur + (posX + 1) * 3, rgb);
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
                    for (int chan = 0; chan < 3; chan++)
                        carry[chan] = (rgb[chan] - kTMS9918RGB[shown][chan]) * _share * 7 / 16;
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

    const Canvas &_canvas;
    float *_cur;
    float *_next;
    float _share;
    YCC _ycc[kColorCount];
};
} // namespace

size_t TMS9918Format::pixelBytes(const Canvas &, const DisplayColors &) const
{ return kTableBytes * 2; }

IMAGE_ERROR TMS9918Format::writePixels(const Canvas &canvas, Rect, const DisplayColors &,
                                       uint8_t *frame) const
{
    const int width = canvas.width(), height = canvas.height();
    ImageBuffer<float> errBuf = image_buffer<float>(static_cast<size_t>(3) * (width + 2) * 2);
    if (!errBuf)
        return IMAGE_ERROR::NO_MEMORY;

    const float share = settings().dither == DITHER_MODE::NONE ? 0.0f : kDiffusedShare;
    Graphics2Cells cells(canvas, errBuf.get(), errBuf.get() + 3 * (width + 2), share);
    uint8_t *patterns = frame;
    uint8_t *colors = frame + kTableBytes;
    for (int posY = 0; posY < height; posY++)
    {
        for (int cell = 0; cell < width / kCellWidth; cell++)
        {
            uint8_t bits;
            const ColorPair pair = cells.ditherCell(posY, cell, bits);
            // Pattern n of bank posY / 64 is the cell at row (posY / 8) % 8, column cell.
            const size_t offset =
                (posY / 64) * kBankBytes + ((posY / 8) % 8 * 32 + cell) * 8 + posY % 8;
            patterns[offset] = bits;
            colors[offset] = static_cast<uint8_t>(pair.first << 4 | pair.second);
        }
        cells.endRow();
    }
    return IMAGE_ERROR::NONE;
}
