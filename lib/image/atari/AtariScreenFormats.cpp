#include "AtariScreenFormats.h"

#include "AtariGR10Format.h"
#include "AtariGrayFormat.h"
#include "AtariThumbFormat.h"

std::unique_ptr<ScreenFormat> make_atari_screen_format(uint8_t format)
{
    switch (static_cast<ATARI_IMAGE_FORMAT>(format))
    {
    case ATARI_IMAGE_FORMAT::GR8:
        return std::make_unique<AtariGrayFormat>(ATARI_GRAY_MODE::GR8);
    case ATARI_IMAGE_FORMAT::GR9:
        return std::make_unique<AtariGrayFormat>(ATARI_GRAY_MODE::GR9);
    case ATARI_IMAGE_FORMAT::GR10:
        return std::make_unique<AtariGR10Format>();
    case ATARI_IMAGE_FORMAT::GR15:
        return std::make_unique<AtariGrayFormat>(ATARI_GRAY_MODE::GR15);
    case ATARI_IMAGE_FORMAT::THUMB:
        return std::make_unique<AtariThumbFormat>();
    }
    return nullptr;
}
