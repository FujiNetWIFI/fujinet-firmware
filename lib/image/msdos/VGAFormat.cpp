#include "VGAFormat.h"

uint8_t VGAFormat::toRegister(uint8_t level) const
{ return static_cast<uint8_t>((level * 63u + 127u) / 255u); }

uint8_t VGAFormat::shownLevel(uint8_t value) const
{ return static_cast<uint8_t>((value * 255u + 31u) / 63u); }
