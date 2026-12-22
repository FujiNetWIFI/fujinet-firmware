#include "Screen5Format.h"

#include "PackedRows.h"
#include "PaletteQuantizer.h"
#include "YCC.h"

#include <cstring>

namespace
{
struct Level3
{ int red, green, blue; };

void shown_rgb(const Level3 &color, uint8_t *rgb)
{
    rgb[0] = kV9938Level[color.red];
    rgb[1] = kV9938Level[color.green];
    rgb[2] = kV9938Level[color.blue];
}

float shown_luma(const Level3 &color)
{
    uint8_t rgb[3];
    shown_rgb(color, rgb);
    return to_ycc(rgb[0], rgb[1], rgb[2]).lum;
}

// The 3-bit color for a k-means center, whose chroma is doubled.
Level3 snap_center(const YCC &center)
{
    const float chromaB = center.chromaB / 2, chromaR = center.chromaR / 2;
    const float red = center.lum + chromaR / 0.713f;
    const float blue = center.lum + chromaB / 0.564f;
    const float green = (center.lum - 0.299f * red - 0.114f * blue) / 0.587f;
    return {v9938_nearest_level(red), v9938_nearest_level(green), v9938_nearest_level(blue)};
}

bool is_same(const Level3 &lhs, const Level3 &rhs)
{ return lhs.red == rhs.red && lhs.green == rhs.green && lhs.blue == rhs.blue; }

// The cluster with the most pixels, the first of a tie.
int most_used(const int *counts, int numClusters)
{
    int best = 0;
    for (int idx = 1; idx < numClusters; idx++)
    {
        if (counts[idx] > counts[best])
            best = idx;
    }
    return best;
}
} // namespace

bool Screen5Format::isGrayCanvas() const { return false; }

IMAGE_ERROR Screen5Format::pickColors(Canvas &canvas, Rect content, DisplayColors &colors)
{
    if (settings().contrast)
        PaletteQuantizer::enhance(canvas, content);
    const bool letterboxed = content.left > 0 || content.top > 0 ||
                             content.right < canvas.width() ||
                             content.bottom < canvas.height();
    Level3 chosen[kColors];
    int numChosen = 0;
    // Centers can snap to the same color; more clusters fill the gaps, most used first.
    for (int numClusters = letterboxed ? kColors - 1 : kColors;
         numClusters <= PaletteQuantizer::kMaxClusters && numChosen < kColors;
         numClusters += 3)
    {
        YCC cents[PaletteQuantizer::kMaxClusters];
        int counts[PaletteQuantizer::kMaxClusters];
        IMAGE_ERROR error =
            PaletteQuantizer::kmeans(canvas, content, numClusters, cents, counts);
        if (error != IMAGE_ERROR::NONE)
            return error;
        numChosen = 0;
        if (letterboxed)
            chosen[numChosen++] = {0, 0, 0};
        for (int rank = 0; rank < numClusters && numChosen < kColors; rank++)
        {
            const int cen = most_used(counts, numClusters);
            if (counts[cen] == 0)
                break;
            counts[cen] = 0;
            const Level3 color = snap_center(cents[cen]);
            bool isDuplicate = false;
            for (int other = 0; other < numChosen; other++)
                isDuplicate = isDuplicate || is_same(chosen[other], color);
            if (!isDuplicate)
                chosen[numChosen++] = color;
        }
    }
    while (numChosen < kColors)
        chosen[numChosen++] = {0, 0, 0};

    for (int outer = 1; outer < kColors; outer++)
    { // stable sort by luma, darkest first
        const Level3 key = chosen[outer];
        const float lumaKey = shown_luma(key);
        int inner = outer - 1;
        while (inner >= 0 && shown_luma(chosen[inner]) > lumaKey)
        {
            chosen[inner + 1] = chosen[inner];
            inner--;
        }
        chosen[inner + 1] = key;
    }
    for (int idx = 0; idx < kColors; idx++)
    {
        uint8_t rgb[3];
        shown_rgb(chosen[idx], rgb);
        colors.add(rgb);
        _registers[idx] = v9938_register(chosen[idx].red, chosen[idx].green, chosen[idx].blue);
    }
    return IMAGE_ERROR::NONE;
}

size_t Screen5Format::pixelBytes(const Canvas &canvas, const DisplayColors &) const
{
    const size_t width = static_cast<size_t>(canvas.width());
    return sizeof(_registers) + ((width * 4 + 7) / 8) * canvas.height();
}

IMAGE_ERROR Screen5Format::writePixels(const Canvas &canvas, Rect content,
                                       const DisplayColors &colors, uint8_t *frame) const
{
    memcpy(frame, _registers, sizeof(_registers));
    PackedRowSink sink(frame + sizeof(_registers), canvas.width(), 4, linear_rows());
    return diffuse(canvas, content, colors, sink);
}
