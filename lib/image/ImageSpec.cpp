#include "ImageSpec.h"

#include "SpecSettings.h"
#include "image_formats.h"
#include "string_view_utils.h"

namespace
{
IMAGE_ERROR read_item(std::string_view item, SettingValues &values)
{
    const size_t equals = item.find('=');
    const std::string_view name = trim_blanks(item.substr(0, equals));
    ArgumentList args;
    if (equals != std::string_view::npos)
    {
        IMAGE_ERROR error = split_arguments(item.substr(equals + 1), args);
        if (error != IMAGE_ERROR::NONE)
            return error;
    }
    const SettingParser setting = find_setting(name);
    return setting != nullptr ? setting(args, values) : IMAGE_ERROR::UNSUPPORTED;
}

IMAGE_ERROR read_items(std::string_view text, SettingValues &values)
{
    std::string_view rest = text;
    while (!rest.empty())
    {
        const std::string_view item = trim_blanks(mstr::takeUntil(rest, ';'));
        if (item.empty())
            continue;
        IMAGE_ERROR error = read_item(item, values);
        if (error != IMAGE_ERROR::NONE)
            return error;
    }
    return IMAGE_ERROR::NONE;
}

// The settings of the preset, or none for a description with no format.
IMAGE_ERROR read_preset(const ImageFormatPreset *preset, SettingValues &values)
{
    if (preset == nullptr)
        return IMAGE_ERROR::NONE;
    IMAGE_ERROR error = read_items(preset->settings, values);
    // A preset has no format of its own.
    return error == IMAGE_ERROR::NONE && values.format == nullptr ? IMAGE_ERROR::NONE
                                                                  : IMAGE_ERROR::UNSUPPORTED;
}

// A locked screen's memory layout allows one size, no palette of its own and no header, which
// could not describe that layout.
IMAGE_ERROR check_locked_screen(const SettingValues &written, const SettingValues &preset)
{
    if (written.size && *written.size != *preset.size)
        return IMAGE_ERROR::UNSUPPORTED;
    const bool chooses =
        written.palette || written.colors || written.layout || written.background;
    return chooses || written.header ? IMAGE_ERROR::UNSUPPORTED : IMAGE_ERROR::NONE;
}

IndexedSettings make_output(const SettingValues &values)
{
    IndexedSettings output;
    output.palette = values.palette.value_or(HardwarePalette());
    output.colors = values.colors.value_or(0);
    output.layout = values.layout.value_or(PIXEL_LAYOUT::PACKED);
    if (values.background)
        output.background = static_cast<uint8_t>(*values.background);
    output.dither = values.dither.value_or(DITHER_MODE::FLOYD_STEINBERG);
    output.contrast = values.contrast.value_or(true);
    output.header = values.header.value_or(false);
    return output;
}
} // namespace

IMAGE_ERROR ImageSpec::parse(std::string_view text)
{
    SettingValues written;
    IMAGE_ERROR error = read_items(text, written);
    if (error != IMAGE_ERROR::NONE)
        return error;

    SettingValues presetValues;
    error = read_preset(written.format, presetValues);
    if (error != IMAGE_ERROR::NONE)
        return error;
    if (written.format != nullptr && written.format->isLockedScreen)
    {
        error = check_locked_screen(written, presetValues);
        if (error != IMAGE_ERROR::NONE)
            return error;
    }
    written.fillFrom(presetValues);

    IndexedSettings output = make_output(written);
    error = output.resolve();
    if (error != IMAGE_ERROR::NONE)
        return error;
    PictureFit fit;
    fit.size = written.size.value_or(PictureSize());
    fit.choice = written.fit.value_or(FitChoice());
    fit.pixel = written.pixel.value_or(PixelShape());
    _output = output;
    _fit = fit;
    _runner = written.format != nullptr ? written.format->runner : run_with<IndexedFormat>;
    return IMAGE_ERROR::NONE;
}
