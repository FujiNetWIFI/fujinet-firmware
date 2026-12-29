#include "VBXEFormat.h"

uint8_t VBXEFormat::toRegister(uint8_t level) const
{ return static_cast<uint8_t>(((level * 127u + 127u) / 255u) << 1); }

// The chip ignores bit 0 and shows bit 7 in its place.
uint8_t VBXEFormat::shownLevel(uint8_t value) const
{ return static_cast<uint8_t>((value & 0xFEu) | (value >> 7)); }
