#ifndef VGA_FORMAT_H
#define VGA_FORMAT_H

#include "AdaptivePaletteFormat.h"

// VGA mode 13h: the palette entries are the 6-bit DAC values 0 to 63 that port 3C9h takes.
class VGAFormat : public AdaptivePaletteFormat
{
public:
    explicit VGAFormat(const IndexedSettings &settings) : AdaptivePaletteFormat(settings) {}

protected:
    uint8_t toRegister(uint8_t level) const override;
    uint8_t shownLevel(uint8_t value) const override;
};

#endif // VGA_FORMAT_H
