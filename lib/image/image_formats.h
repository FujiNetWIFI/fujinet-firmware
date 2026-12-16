#ifndef IMAGE_FORMATS_H
#define IMAGE_FORMATS_H

#include <string_view>

// A named starting point for the output description: the settings that make a screen's size
// and pixel layout. Anything the description writes out beats the preset's.
struct ImageFormatPreset
{
    const char *name;
    const char *settings;
};

// nullptr if there is no such preset.
const ImageFormatPreset *find_image_format(std::string_view name);

#endif // IMAGE_FORMATS_H
