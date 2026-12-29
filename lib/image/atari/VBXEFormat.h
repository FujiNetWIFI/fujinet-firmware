#ifndef VBXE_FORMAT_H
#define VBXE_FORMAT_H

#include "AdaptivePaletteFormat.h"

// The VBXE SR overlay: the palette entries are the CR, CG and CB register values, 7 bits a
// channel in bits 7 to 1.
class VBXEFormat : public AdaptivePaletteFormat
{
public:
    explicit VBXEFormat(const IndexedSettings &settings) : AdaptivePaletteFormat(settings) {}

protected:
    uint8_t toRegister(uint8_t level) const override;
    uint8_t shownLevel(uint8_t value) const override;
};

#endif // VBXE_FORMAT_H
