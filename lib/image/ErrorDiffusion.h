#ifndef ERROR_DIFFUSION_H
#define ERROR_DIFFUSION_H

#include "Canvas.h"
#include "ImageError.h"
#include "ImageMemory.h"
#include "PackedRows.h"
#include "YCC.h"

#include <cstring>

// The share of a color error passed on. With few colors, the full error builds up until it
// picks one far from the picture's, which shows as a stray dot.
constexpr float kDiffusedShare = 0.8f;

// Serpentine Floyd-Steinberg over an RGB canvas: odd rows run right to left, so the error does
// not drift one way and leave diagonal trails. The matcher picks the displayed color for a
// pixel:
//   int match(const float rgb[3])        index of the color to show
//   const float *color(int index) const  its displayed RGB, 0 to 255
// The error is carried in float, clamped so it cannot snowball in flat saturated areas; share
// of it goes to the neighbors, 0 for none.
template <typename Matcher>
IMAGE_ERROR diffuse_rgb(const Canvas &canvas, Matcher &matcher, float share,
                        IndexRowSink &sink)
{
    const int width = canvas.width(), height = canvas.height();
    ImageBuffer<float> errBuf = image_buffer<float>(static_cast<size_t>(3) * (width + 2) * 2);
    ImageBuffer<uint8_t> indices = image_buffer<uint8_t>(width);
    if (!errBuf || !indices)
        return IMAGE_ERROR::NO_MEMORY;
    float *cur = errBuf.get(), *next = errBuf.get() + 3 * (width + 2);
    for (int posY = 0; posY < height; posY++)
    {
        const uint8_t *pixels = canvas.row(posY);
        const int step = posY % 2 == 0 ? 1 : -1;
        for (int posX = step > 0 ? 0 : width - 1; posX >= 0 && posX < width; posX += step)
        {
            float val[3];
            for (int chan = 0; chan < 3; chan++)
            {
                const float raw = static_cast<float>(pixels[posX * 3 + chan]);
                val[chan] = clamp_float(raw + cur[(posX + 1) * 3 + chan], -48, 303);
            }
            const int best = matcher.match(val);
            indices[posX] = static_cast<uint8_t>(best);
            const float *shown = matcher.color(best);
            for (int chan = 0; chan < 3; chan++)
            {
                float err = (val[chan] - shown[chan]) * share;
                cur[(posX + 1 + step) * 3 + chan] += err * 7 / 16;
                next[(posX + 1 - step) * 3 + chan] += err * 3 / 16;
                next[(posX + 1) * 3 + chan] += err * 5 / 16;
                next[(posX + 1 + step) * 3 + chan] += err * 1 / 16;
            }
        }
        sink.row(posY, indices.get());
        float *tmp = cur;
        cur = next;
        next = tmp;
        memset(next, 0, sizeof(float) * 3 * (width + 2));
    }
    return IMAGE_ERROR::NONE;
}

#endif // ERROR_DIFFUSION_H
