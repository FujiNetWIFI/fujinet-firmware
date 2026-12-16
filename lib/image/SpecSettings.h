#ifndef SPEC_SETTINGS_H
#define SPEC_SETTINGS_H

#include "Dither.h"
#include "HardwarePalette.h"
#include "ImageError.h"
#include "IndexedSettings.h"
#include "PictureFit.h"
#include "PixelShape.h"
#include "SpecText.h"
#include "image_formats.h"

#include <optional>
#include <string_view>

// The settings an output description wrote out; a missing one is not set, so a preset's can
// stand in for it.
struct SettingValues
{
    const ImageFormatPreset *format = nullptr;
    std::optional<PictureSize> size;
    std::optional<FitChoice> fit;
    std::optional<PixelShape> pixel;
    std::optional<HardwarePalette> palette;
    std::optional<int> colors;
    std::optional<PIXEL_LAYOUT> layout;
    std::optional<int> background;
    std::optional<DITHER_MODE> dither;
    std::optional<bool> contrast;
    std::optional<bool> header;

    // Fills in whatever this leaves unset from `base`.
    void fillFrom(const SettingValues &base);
};

using SettingParser = IMAGE_ERROR (*)(const ArgumentList &args, SettingValues &values);

// The parser of the setting with this name, or nullptr if it is not a setting.
SettingParser find_setting(std::string_view name);

#endif // SPEC_SETTINGS_H
