#ifndef IMAGE_FORMATS_H
#define IMAGE_FORMATS_H

#include "IndexedSettings.h"
#include "ScreenFormat.h"

#include <string_view>

// Lends the user the screen format for the settings an output description came to. The format
// lives on the stack, so there is no allocation to fail.
using FormatRunner = IMAGE_ERROR (*)(const IndexedSettings &settings, FormatUser &user);

template <typename Format>
IMAGE_ERROR run_with(const IndexedSettings &settings, FormatUser &user)
{
    Format format(settings);
    return user.use(format);
}

// A named starting point for the output description: the settings that make a screen's size
// and pixel layout. Anything the description writes out beats the preset's, except on a locked
// screen, whose memory layout allows no other size, palette, colors or header.
struct ImageFormatPreset
{
    const char *name;
    const char *settings;
    FormatRunner runner;
    bool isLockedScreen;
};

// nullptr if there is no such preset.
const ImageFormatPreset *find_image_format(std::string_view name);

#endif // IMAGE_FORMATS_H
