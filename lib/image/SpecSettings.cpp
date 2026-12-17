#include "SpecSettings.h"

#include "ImageLimits.h"
#include "string_view_utils.h"

namespace
{
constexpr int kMaxPixelSide = 255;
constexpr int kMinColors = 2;
constexpr int kMaxColors = Dither::kMaxColors;
constexpr int kMaxRegister = 255;

struct SettingEntry
{
    const char *name;
    SettingParser parse;
};

IMAGE_ERROR parse_format(const ArgumentList &args, SettingValues &values)
{
    if (args.count != 1 || values.format != nullptr)
        return IMAGE_ERROR::UNSUPPORTED;
    values.format = find_image_format(args.items[0]);
    return values.format != nullptr ? IMAGE_ERROR::NONE : IMAGE_ERROR::UNSUPPORTED;
}

// One side of the size: a number, or nothing for the side that follows the picture.
IMAGE_ERROR parse_side(std::string_view text, int &side)
{
    if (text.empty())
    {
        side = 0;
        return IMAGE_ERROR::NONE;
    }
    return parse_integer(text, 1, kMaxImageDimension, side);
}

IMAGE_ERROR parse_size(const ArgumentList &args, SettingValues &values)
{
    if (args.count < 1 || args.count > 2)
        return IMAGE_ERROR::UNSUPPORTED;
    PictureSize size;
    size.height = 0;
    IMAGE_ERROR error = parse_side(args.items[0], size.width);
    if (error == IMAGE_ERROR::NONE && args.count == 2)
        error = parse_side(args.items[1], size.height);
    if (error != IMAGE_ERROR::NONE)
        return error;
    if (size.width == 0 && size.height == 0)
        return IMAGE_ERROR::UNSUPPORTED;
    values.size = size;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR parse_fit(const ArgumentList &args, SettingValues &values)
{
    if (args.count < 1 || args.count > 2)
        return IMAGE_ERROR::UNSUPPORTED;
    FitChoice choice;
    IMAGE_ERROR error = parse_fit_mode(args.items[0], choice.mode);
    if (error == IMAGE_ERROR::NONE && args.count == 2)
        error = parse_anchor(args.items[1], choice.anchor);
    if (error == IMAGE_ERROR::NONE)
        values.fit = choice;
    return error;
}

IMAGE_ERROR parse_pixel(const ArgumentList &args, SettingValues &values)
{
    if (args.count != 2)
        return IMAGE_ERROR::UNSUPPORTED;
    PixelShape shape;
    IMAGE_ERROR error = parse_integer(args.items[0], 1, kMaxPixelSide, shape.width);
    if (error == IMAGE_ERROR::NONE)
        error = parse_integer(args.items[1], 1, kMaxPixelSide, shape.height);
    if (error == IMAGE_ERROR::NONE)
        values.pixel = shape;
    return error;
}

IMAGE_ERROR parse_palette(const ArgumentList &args, SettingValues &values)
{
    HardwarePalette palette;
    IMAGE_ERROR error = palette.assign(args);
    if (error == IMAGE_ERROR::NONE)
        values.palette = palette;
    return error;
}

IMAGE_ERROR parse_colors(const ArgumentList &args, SettingValues &values)
{
    int colors = 0;
    if (args.count != 1)
        return IMAGE_ERROR::UNSUPPORTED;
    IMAGE_ERROR error = parse_integer(args.items[0], kMinColors, kMaxColors, colors);
    if (error == IMAGE_ERROR::NONE)
        values.colors = colors;
    return error;
}

IMAGE_ERROR parse_planes(const ArgumentList &args, SettingValues &values)
{
    int planes = 0;
    if (args.count != 1)
        return IMAGE_ERROR::UNSUPPORTED;
    IMAGE_ERROR error = parse_integer(args.items[0], 0, 1, planes);
    if (error == IMAGE_ERROR::NONE)
        values.layout = planes == 1 ? PIXEL_LAYOUT::BIT_PLANES : PIXEL_LAYOUT::PACKED;
    return error;
}

IMAGE_ERROR parse_background(const ArgumentList &args, SettingValues &values)
{
    int background = 0;
    if (args.count != 1)
        return IMAGE_ERROR::UNSUPPORTED;
    IMAGE_ERROR error = parse_integer(args.items[0], 0, kMaxRegister, background);
    if (error == IMAGE_ERROR::NONE)
        values.background = background;
    return error;
}

IMAGE_ERROR parse_dither(const ArgumentList &args, SettingValues &values)
{
    if (args.count != 1)
        return IMAGE_ERROR::UNSUPPORTED;
    if (mstr::equals(args.items[0], "fs", false))
        values.dither = DITHER_MODE::FLOYD_STEINBERG;
    else if (mstr::equals(args.items[0], "none", false))
        values.dither = DITHER_MODE::NONE;
    else
        return IMAGE_ERROR::UNSUPPORTED;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR parse_contrast(const ArgumentList &args, SettingValues &values)
{
    if (args.count != 1)
        return IMAGE_ERROR::UNSUPPORTED;
    if (mstr::equals(args.items[0], "on", false))
        values.contrast = true;
    else if (mstr::equals(args.items[0], "off", false))
        values.contrast = false;
    else
        return IMAGE_ERROR::UNSUPPORTED;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR parse_header(const ArgumentList &args, SettingValues &values)
{
    if (args.count != 0)
        return IMAGE_ERROR::UNSUPPORTED;
    values.header = true;
    return IMAGE_ERROR::NONE;
}

const SettingEntry kSettings[] = {
    {"format", parse_format},     {"size", parse_size},       {"fit", parse_fit},
    {"pixel", parse_pixel},       {"palette", parse_palette}, {"colors", parse_colors},
    {"planes", parse_planes},     {"bg", parse_background},   {"dither", parse_dither},
    {"contrast", parse_contrast}, {"header", parse_header},
};

template <typename Value>
void fill_unset(std::optional<Value> &value, const std::optional<Value> &base)
{
    if (!value)
        value = base;
}
} // namespace

void SettingValues::fillFrom(const SettingValues &base)
{
    fill_unset(size, base.size);
    fill_unset(fit, base.fit);
    fill_unset(pixel, base.pixel);
    fill_unset(palette, base.palette);
    fill_unset(colors, base.colors);
    fill_unset(layout, base.layout);
    fill_unset(background, base.background);
    fill_unset(dither, base.dither);
    fill_unset(contrast, base.contrast);
    fill_unset(header, base.header);
}

SettingParser find_setting(std::string_view name)
{
    for (const SettingEntry &entry : kSettings)
    {
        if (mstr::equals(name, entry.name, false))
            return entry.parse;
    }
    return nullptr;
}
