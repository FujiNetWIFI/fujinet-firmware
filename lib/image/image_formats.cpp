#include "image_formats.h"

#include "SpecText.h"

namespace
{
const ImageFormatPreset kPresets[] = {
    {"atari-gr8", "size=320,192"},
    {"atari-gr9", "size=80,192;pixel=4,1;palette=atari-gray"},
    {"atari-gr10", "size=80,192;pixel=4,1;palette=atari;colors=9"},
    {"atari-gr15", "size=160,192;pixel=2,1;palette=atari;colors=4"},
    {"atari-thumb", "size=5,8;pixel=8,5;palette=atari;colors=5;planes=1;dither=none"},
};
} // namespace

const ImageFormatPreset *find_image_format(std::string_view name)
{
    for (const ImageFormatPreset &preset : kPresets)
    {
        if (matches_name(name, preset.name))
            return &preset;
    }
    return nullptr;
}
