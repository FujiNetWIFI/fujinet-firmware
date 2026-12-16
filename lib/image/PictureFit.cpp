#include "PictureFit.h"

#include "ImageLimits.h"
#include "string_view_utils.h"

#include <cmath>

namespace
{
constexpr float kRoundCeiling = 1.0e9f;

struct FitModeEntry
{
    const char *name;
    FIT_MODE mode;
};

struct AnchorEntry
{
    const char *name;
    ALIGN horizontal;
    ALIGN vertical;
};

const FitModeEntry kFitModes[] = {
    {"fill", FIT_MODE::FILL}, {"cover", FIT_MODE::COVER},   {"contain", FIT_MODE::CONTAIN},
    {"none", FIT_MODE::NONE}, {"shrink", FIT_MODE::SHRINK},
};

const AnchorEntry kAnchors[] = {
    {"nw", ALIGN::START, ALIGN::START},  {"n", ALIGN::CENTER, ALIGN::START},
    {"ne", ALIGN::END, ALIGN::START},    {"w", ALIGN::START, ALIGN::CENTER},
    {"c", ALIGN::CENTER, ALIGN::CENTER}, {"e", ALIGN::END, ALIGN::CENTER},
    {"sw", ALIGN::START, ALIGN::END},    {"s", ALIGN::CENTER, ALIGN::END},
    {"se", ALIGN::END, ALIGN::END},
};

float as_float(int value) { return static_cast<float>(value); }

int round_to_int(float value)
{ return static_cast<int>(fmaxf(-kRoundCeiling, fminf(kRoundCeiling, roundf(value)))); }

int rounded_side(float value)
{
    const int side = round_to_int(value);
    return side < 1 ? 1 : side;
}

// Where the picture starts along an axis, given the room left over (negative when it
// overflows).
float align_position(ALIGN align, float slack)
{
    if (align == ALIGN::START)
        return 0.0f;
    return align == ALIGN::END ? slack : slack / 2;
}

float scale_for(FIT_MODE mode, float scaleX, float scaleY)
{
    switch (mode)
    {
    case FIT_MODE::COVER:
        return fmaxf(scaleX, scaleY);
    case FIT_MODE::CONTAIN:
        return fminf(scaleX, scaleY);
    case FIT_MODE::SHRINK:
        return fminf(1.0f, fminf(scaleX, scaleY));
    default:
        return 1.0f;
    }
}

// Part of the dest rectangle that is inside a canvas of this size.
Rect clip_to_canvas(const Rect &dest, int width, int height)
{
    Rect content = dest;
    content.left = content.left > 0 ? content.left : 0;
    content.top = content.top > 0 ? content.top : 0;
    content.right = content.right < width ? content.right : width;
    content.bottom = content.bottom < height ? content.bottom : height;
    content.right = content.right > content.left ? content.right : content.left;
    content.bottom = content.bottom > content.top ? content.bottom : content.top;
    return content;
}
} // namespace

IMAGE_ERROR parse_fit_mode(std::string_view text, FIT_MODE &mode)
{
    for (const FitModeEntry &entry : kFitModes)
    {
        if (mstr::equals(text, entry.name, false))
        {
            mode = entry.mode;
            return IMAGE_ERROR::NONE;
        }
    }
    return IMAGE_ERROR::UNSUPPORTED;
}

IMAGE_ERROR parse_anchor(std::string_view text, Anchor &anchor)
{
    for (const AnchorEntry &entry : kAnchors)
    {
        if (mstr::equals(text, entry.name, false))
        {
            anchor.horizontal = entry.horizontal;
            anchor.vertical = entry.vertical;
            return IMAGE_ERROR::NONE;
        }
    }
    return IMAGE_ERROR::UNSUPPORTED;
}

IMAGE_ERROR PictureFit::place(int srcWidth, int srcHeight, Placement &placement) const
{
    if (srcWidth < 1 || srcHeight < 1)
        return IMAGE_ERROR::CORRUPT;
    const float srcW = as_float(srcWidth);
    const float srcH = as_float(srcHeight);
    const float pixelWidth = as_float(pixel.width);
    const float pixelHeight = as_float(pixel.height);

    int outWidth = size.width;
    int outHeight = size.height;
    if (outWidth == 0)
    {
        const float scale = as_float(outHeight) / srcH;
        outWidth = rounded_side(srcW * scale * pixelHeight / pixelWidth);
    }
    else if (outHeight == 0)
    {
        const float scale = as_float(outWidth) * pixelWidth / pixelHeight / srcW;
        outHeight = rounded_side(srcH * scale);
    }
    if (outWidth > kMaxImageDimension || outHeight > kMaxImageDimension)
        return IMAGE_ERROR::TOO_LARGE;

    placement.width = outWidth;
    placement.height = outHeight;
    if (choice.mode == FIT_MODE::FILL)
    {
        placement.dest = {0, 0, outWidth, outHeight};
    }
    else
    {
        const float logWidth = as_float(outWidth) * pixelWidth / pixelHeight;
        const float logHeight = as_float(outHeight);
        const float scale = scale_for(choice.mode, logWidth / srcW, logHeight / srcH);
        const float fitWidth = srcW * scale;
        const float fitHeight = srcH * scale;
        const float left = align_position(choice.anchor.horizontal, logWidth - fitWidth);
        const float top = align_position(choice.anchor.vertical, logHeight - fitHeight);
        const float physScaleX = as_float(outWidth) / logWidth;
        const float physScaleY = as_float(outHeight) / logHeight;
        placement.dest = {round_to_int(left * physScaleX), round_to_int(top * physScaleY),
                          round_to_int((left + fitWidth) * physScaleX),
                          round_to_int((top + fitHeight) * physScaleY)};
    }
    placement.content = clip_to_canvas(placement.dest, outWidth, outHeight);
    return IMAGE_ERROR::NONE;
}
