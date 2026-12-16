#include "Dither.h"

#include "ErrorDiffusion.h"
#include "PackedRows.h"
#include "YCC.h"

#include <cmath>
#include <cstring>

namespace
{
// chroma weight when dithering
constexpr float kChromaDither = 1.5f;

// Exact search over a small palette, judged by the colors the screen really shows.
class YCCMatcher
{
public:
    YCCMatcher(const uint8_t *colorsRGB, int count) : _count(count)
    {
        for (int idx = 0; idx < count; idx++)
        {
            for (int chan = 0; chan < 3; chan++)
                _shown[idx][chan] = colorsRGB[idx * 3 + chan];
            _ycc[idx] = to_ycc(_shown[idx][0], _shown[idx][1], _shown[idx][2]);
        }
    }

    int match(const float rgb[3]) const
    {
        YCC valYCC = to_ycc(rgb[0], rgb[1], rgb[2]);
        int best = 0;
        float bestDist = 3.4e38f;
        for (int idx = 0; idx < _count; idx++)
        {
            float dist = ycc_dist2(valYCC, _ycc[idx], kChromaDither);
            if (dist < bestDist)
            {
                best = idx;
                bestDist = dist;
            }
        }
        return best;
    }

    const float *color(int idx) const { return _shown[idx]; }

private:
    int _count;
    float _shown[Dither::kMaxColors][3];
    YCC _ycc[Dither::kMaxColors];
};
} // namespace

IMAGE_ERROR Dither::gray(const Canvas &canvas, const GrayMap &map, const uint8_t *levels, int count, int bpp,
                         uint8_t *frame)
{
    PackedRowSink sink(frame, canvas.width(), bpp, linear_rows());
    return gray(canvas, map, levels, count, sink);
}

IMAGE_ERROR Dither::gray(const Canvas &canvas, const GrayMap &map, const uint8_t *levels, int count,
                         IndexRowSink &sink)
{
    const int width = canvas.width(), height = canvas.height();
    ImageBuffer<float> errBuf = image_buffer<float>(static_cast<size_t>(width + 2) * 2);
    ImageBuffer<uint8_t> indices = image_buffer<uint8_t>(width);
    if (!errBuf || !indices)
        return IMAGE_ERROR::NO_MEMORY;
    float *cur = errBuf.get(), *next = errBuf.get() + (width + 2);
    for (int posY = 0; posY < height; posY++)
    {
        const uint8_t *pixels = canvas.row(posY);
        const int step = posY % 2 == 0 ? 1 : -1;
        for (int posX = step > 0 ? 0 : width - 1; posX >= 0 && posX < width; posX += step)
        {
            uint8_t gray = map.at(posX, posY, pixels[posX]);
            float val = static_cast<float>(gray) + cur[posX + 1];
            int best = 0;
            float bestDist = 3.4e38f;
            for (int lev = 0; lev < count; lev++)
            {
                float dist = fabsf(val - static_cast<float>(levels[lev]));
                if (dist < bestDist)
                {
                    best = lev;
                    bestDist = dist;
                }
            }
            indices[posX] = static_cast<uint8_t>(best);
            float err = val - static_cast<float>(levels[best]);
            cur[posX + 1 + step] += err * 7 / 16;
            next[posX + 1 - step] += err * 3 / 16;
            next[posX + 1] += err * 5 / 16;
            next[posX + 1 + step] += err * 1 / 16;
        }
        sink.row(posY, indices.get());
        float *tmp = cur;
        cur = next;
        next = tmp;
        memset(next, 0, sizeof(float) * (width + 2));
    }
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR Dither::palette(const Canvas &canvas, const uint8_t *hardwareRGB,
                            const uint8_t palette[9], uint8_t *frame)
{
    PackedRowSink sink(frame, canvas.width(), 4, linear_rows());
    return Dither::palette(canvas, hardwareRGB, palette, 9, sink);
}

IMAGE_ERROR Dither::palette(const Canvas &canvas, const uint8_t *hardwareRGB,
                            const uint8_t *palette, int count, IndexRowSink &sink)
{
    uint8_t colors[kMaxColors * 3];
    for (int idx = 0; idx < count; idx++)
        for (int chan = 0; chan < 3; chan++)
            colors[idx * 3 + chan] = hardwareRGB[palette[idx] * 3 + chan];
    return Dither::palette(canvas, colors, count, sink);
}

IMAGE_ERROR Dither::palette(const Canvas &canvas, const uint8_t *colorsRGB, int count,
                            IndexRowSink &sink)
{
    YCCMatcher matcher(colorsRGB, count);
    return diffuse_rgb(canvas, matcher, sink);
}
