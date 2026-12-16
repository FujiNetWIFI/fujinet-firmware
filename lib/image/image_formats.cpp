#include "image_formats.h"

#include "IndexedFormat.h"
#include "apple/AppleFormat.h"
#include "msdos/CGAFormat.h"
#include "msdos/CGARows.h"
#include "msdos/VGAFormat.h"
#include "tms9918/TMS9918Format.h"
#include "string_view_utils.h"

namespace
{
constexpr bool kLocked = true;
constexpr bool kOpen = false;
constexpr FormatRunner kIndexed = run_with<IndexedFormat>;

// CGA mode 6: black and white, 1 bit a pixel in the memory layout of mode 4.
IMAGE_ERROR run_cga_mono(const IndexedSettings &settings, FormatUser &user)
{
    IndexedFormat format(settings, cga_rows());
    return user.use(format);
}

const ImageFormatPreset kPresets[] = {
    {"atari-gr8", "size=320,192", kIndexed, kOpen},
    {"atari-gr9", "size=80,192;pixel=4,1;palette=atari-gray", kIndexed, kOpen},
    {"atari-gr10", "size=80,192;pixel=4,1;palette=atari;colors=9", kIndexed, kOpen},
    {"atari-gr15", "size=160,192;pixel=2,1;palette=atari;colors=4", kIndexed, kOpen},
    {"atari-thumb", "size=5,8;pixel=8,5;palette=atari;colors=5;planes=1;dither=none", kIndexed,
     kOpen},
    {"apple2-hgr", "size=280,192", AppleFormat::runHiRes, kLocked},
    {"apple2-dhgr", "size=140,192;pixel=2,1;palette=apple2", AppleFormat::runDoubleColor,
     kLocked},
    {"apple2-dhgr-mono", "size=560,192;pixel=1,2", AppleFormat::runDoubleMono, kLocked},
    {"adam-gr2", "size=256,192;pixel=73,64", run_with<TMS9918Format>, kLocked},
    {"msx-sc2", "size=256,192;pixel=73,64", run_with<TMS9918Format>, kLocked},
    {"coco-pmode4", "size=256,192;pixel=55,64", kIndexed, kOpen},
    {"coco3-320", "size=320,200;pixel=137,160;palette=gime;colors=16", kIndexed, kOpen},
    {"cga", "size=320,200;pixel=5,6", run_with<CGAFormat>, kLocked},
    {"cga-640", "size=640,200;pixel=5,12", run_cga_mono, kLocked},
    {"vga", "size=320,200;pixel=5,6", run_with<VGAFormat>, kLocked},
};
} // namespace

const ImageFormatPreset *find_image_format(std::string_view name)
{
    for (const ImageFormatPreset &preset : kPresets)
    {
        if (mstr::equals(name, preset.name, false))
            return &preset;
    }
    return nullptr;
}
