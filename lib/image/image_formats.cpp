#include "image_formats.h"

#include "CellFormat.h"
#include "IndexedFormat.h"
#include "apple/AppleFormat.h"
#include "atari/VBXEFormat.h"
#include "msdos/CGAFormat.h"
#include "msdos/VGAFormat.h"
#include "tms9918/TMS9918Screen.h"
#include "v9938/Screen5Format.h"
#include "v9938/Screen8Format.h"
#include "zxspectrum/ZXSpectrumScreen.h"
#include "c64/C64Screen.h"
#include "string_view_utils.h"

namespace
{
constexpr bool kLocked = true;
constexpr bool kOpen = false;
constexpr FormatRunner kIndexed = run_with<IndexedFormat>;

// A bitmap with two colors per cell, the screen laid out by the template argument.
template <const CellScreen &(*screen)()>
IMAGE_ERROR run_cells(const IndexedSettings &settings, FormatUser &user)
{
    CellFormat format(settings, screen());
    return user.use(format);
}

const ImageFormatPreset kPresets[] = {
    {"atari-gr8", "size=320,192", kIndexed, kOpen},
    {"atari-gr9", "size=80,192;pixel=4,1;palette=atari-gray", kIndexed, kOpen},
    {"atari-gr10", "size=80,192;pixel=4,1;palette=atari;colors=9", kIndexed, kOpen},
    {"atari-gr15", "size=160,192;pixel=2,1;palette=atari;colors=4", kIndexed, kOpen},
    {"atari-thumb", "size=5,8;pixel=8,5;palette=atari;colors=5;planes=1;dither=none", kIndexed,
     kOpen},
    {"atari-vbxe", "size=320,192", run_with<VBXEFormat>, kLocked},
    {"apple2-hgr", "size=280,192;pixel=55,64", AppleFormat::runHiRes, kLocked},
    {"apple2-dhgr", "size=140,192;pixel=55,32;palette=apple2", AppleFormat::runDoubleColor,
     kLocked},
    {"apple2-dhgr-mono", "size=560,192;pixel=55,128", AppleFormat::runDoubleMono, kLocked},
    {"adam-gr2", "size=256,192;pixel=73,64", run_cells<tms9918_screen>, kLocked},
    {"msx-sc2", "size=256,192;pixel=73,64", run_cells<tms9918_screen>, kLocked},
    {"msx-sc5", "size=256,212;pixel=73,64", run_with<Screen5Format>, kLocked},
    {"msx-sc8", "size=256,212;pixel=73,64", run_with<Screen8Format>, kLocked},
    {"coco-pmode4", "size=256,192;pixel=55,64", kIndexed, kOpen},
    {"coco3-320", "size=320,200;pixel=137,160;palette=gime;colors=16", kIndexed, kOpen},
    {"zx-scr", "size=256,192;pixel=59,56", run_cells<zx_spectrum_screen>, kLocked},
    {"c64-hires", "size=320,200;pixel=15,16", run_cells<c64_hires_screen>, kLocked},
    {"cga", "size=320,200;pixel=55,64", CGAFormat::runColor, kLocked},
    {"cga-640", "size=640,200;pixel=55,128", CGAFormat::runMono, kLocked},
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
