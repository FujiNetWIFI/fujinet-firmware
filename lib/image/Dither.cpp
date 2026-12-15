#include "Dither.h"

#include "PackedRows.h"

#include <cmath>
#include <cstring>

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
        for (int posX = 0; posX < width; posX++)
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
            cur[posX + 2] += err * 7 / 16;
            next[posX] += err * 3 / 16;
            next[posX + 1] += err * 5 / 16;
            next[posX + 2] += err * 1 / 16;
        }
        sink.row(posY, indices.get());
        float *tmp = cur;
        cur = next;
        next = tmp;
        memset(next, 0, sizeof(float) * (width + 2));
    }
    return IMAGE_ERROR::NONE;
}
