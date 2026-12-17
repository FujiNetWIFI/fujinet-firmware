#ifndef HARDWARE_PALETTE_H
#define HARDWARE_PALETTE_H

#include "ImageError.h"
#include "SpecText.h"

#include <cstdint>

struct HardwarePaletteInfo;

// The colors a screen can show: RGB triples, and the registers a chooser may offer. A chooser
// takes every stride-th entry, since a machine may ignore the low bit of a color register.
// Its own colors live in the object, so a copy never points at the original.
class HardwarePalette
{
public:
    static constexpr int kMaxOwnedColors = 16;

    // The built-in mono palette.
    HardwarePalette();

    // One built-in name, or 2 to kMaxOwnedColors hex colors.
    IMAGE_ERROR assign(const ArgumentList &args);

    const uint8_t *rgb() const;
    int count() const;
    int stride() const;
    // How many colors a chooser may pick from.
    int offered() const { return (count() + stride() - 1) / stride(); }
    bool isAllGray() const;

    bool operator==(const HardwarePalette &) const = default;

private:
    const HardwarePaletteInfo *_builtin;
    uint8_t _owned[kMaxOwnedColors * 3] = {};
    int _ownedCount = 0;
};

#endif // HARDWARE_PALETTE_H
