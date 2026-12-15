#include "AtariGrayFormat.h"

#include "Dither.h"
#include "GrayMap.h"
#include "YAILPacket.h"

#include <cstring>

namespace
{
// The gray each pixel value displays, which is what the ditherer aims for.
// GR9: the hue 0 luminance ramp of the atari800 NTSC palette.
// GR15: the YAIL client's colors COLBK=$00, PF0=$06, PF1=$0E, PF2=$03.
const uint8_t kLevelsGR8[2] = {0, 255};
const uint8_t kLevelsGR9[16] = {0,   28,  57,  89,  121, 146, 171, 188,
                                205, 217, 230, 236, 242, 248, 255, 255};
const uint8_t kLevelsGR15[4] = {0, 171, 255, 89};

struct ModeInfo
{
    ScreenGeometry geometry;
    uint8_t gfx;
    const uint8_t *levels;
    int numLevels;
};

const ModeInfo &mode_info(ATARI_GRAY_MODE mode)
{
    static const ModeInfo kModes[] = {
        {{320, 220, 320, 220, 1, false}, 2, kLevelsGR8, 2},
        {{80, 220, 320, 220, 4, false}, 4, kLevelsGR9, 16},
        {{160, 220, 320, 220, 2, false}, 6, kLevelsGR15, 4},
    };
    return kModes[static_cast<size_t>(mode)];
}
} // namespace

ScreenGeometry AtariGrayFormat::geometry() const { return mode_info(_mode).geometry; }

IMAGE_ERROR AtariGrayFormat::setOption(std::string_view name, std::string_view value)
{
    if (name == "contrast" && value.empty())
    {
        _contrast = true;
        return IMAGE_ERROR::NONE;
    }
    return ScreenFormat::setOption(name, value);
}

IMAGE_ERROR AtariGrayFormat::render(Canvas &canvas, Rect content, ImagePacket &out)
{
    const ModeInfo &info = mode_info(_mode);
    const size_t frameBytes =
        static_cast<size_t>(canvas.width()) * canvas.height() * info.geometry.bpp / 8;
    IMAGE_ERROR error = out.allocate(sizeof(YAILPacket::GrayHeader) + frameBytes);
    if (error != IMAGE_ERROR::NONE)
        return error;

    YAILPacket::GrayHeader header;
    YAILPacket::write_gray_header(header, info.gfx, frameBytes);
    memcpy(out.data.get(), &header, sizeof(header));
    GrayMap map(canvas, content, _contrast || _mode == ATARI_GRAY_MODE::GR15);
    return Dither::gray(canvas, map, info.levels, info.numLevels, info.geometry.bpp,
                        out.data.get() + sizeof(header));
}
