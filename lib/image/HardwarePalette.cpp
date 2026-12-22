#include "HardwarePalette.h"

#include "apple/AppleLoresPalette.h"
#include "atari/AtariPalette.h"
#include "coco/GIMEPalette.h"
#include "string_view_utils.h"

struct HardwarePaletteInfo
{
    const char *name;
    const uint8_t *rgb;
    int count;
    int stride;
};

namespace
{
const uint8_t kMonoRGB[6] = {0, 0, 0, 255, 255, 255};
constexpr int kAtariGrayEntries = 16; // hue 0, the luminance ramp
constexpr int kGIMEEntries = 64;
constexpr int kAppleLoresEntries = 16;

// Outside GTIA mode 9 the Atari hardware ignores the low bit of a color register.
const HardwarePaletteInfo kBuiltins[] = {
    {"mono", kMonoRGB, 2, 1},
    {"atari", kAtariRGB, 256, 2},
    {"atari-gray", kAtariRGB, kAtariGrayEntries, 2},
    {"gime", kGIMERGB.data(), kGIMEEntries, 1},
    {"apple2", kAppleLoresRGB, kAppleLoresEntries, 1},
};
} // namespace

HardwarePalette::HardwarePalette() : _builtin(&kBuiltins[0]) {}

IMAGE_ERROR HardwarePalette::assign(const ArgumentList &args)
{
    if (args.count == 1)
    {
        for (const HardwarePaletteInfo &entry : kBuiltins)
        {
            if (mstr::equals(args.items[0], entry.name, false))
            {
                _builtin = &entry;
                return IMAGE_ERROR::NONE;
            }
        }
        return IMAGE_ERROR::UNSUPPORTED;
    }
    if (args.count < 2 || args.count > kMaxOwnedColors)
        return IMAGE_ERROR::UNSUPPORTED;

    uint8_t parsed[kMaxOwnedColors * 3] = {};
    for (int idx = 0; idx < args.count; idx++)
    {
        IMAGE_ERROR error = parse_hex_color(args.items[idx], parsed + idx * 3);
        if (error != IMAGE_ERROR::NONE)
            return error;
    }
    _builtin = nullptr;
    for (int idx = 0; idx < kMaxOwnedColors * 3; idx++)
        _owned[idx] = parsed[idx];
    _ownedCount = args.count;
    return IMAGE_ERROR::NONE;
}

const uint8_t *HardwarePalette::rgb() const
{ return _builtin != nullptr ? _builtin->rgb : _owned; }

int HardwarePalette::count() const
{ return _builtin != nullptr ? _builtin->count : _ownedCount; }

int HardwarePalette::stride() const { return _builtin != nullptr ? _builtin->stride : 1; }

bool HardwarePalette::isAllGray() const
{
    const uint8_t *colors = rgb();
    for (int idx = 0; idx < count(); idx++)
    {
        if (colors[idx * 3] != colors[idx * 3 + 1] || colors[idx * 3] != colors[idx * 3 + 2])
            return false;
    }
    return true;
}
