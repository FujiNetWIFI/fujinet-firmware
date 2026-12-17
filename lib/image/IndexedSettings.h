#ifndef INDEXED_SETTINGS_H
#define INDEXED_SETTINGS_H

#include "Dither.h"
#include "HardwarePalette.h"
#include "ImageError.h"

#include <cstdint>
#include <optional>

// How the pixel values of an indexed picture are laid out.
enum class PIXEL_LAYOUT : uint8_t
{
    PACKED,     // 1, 2 or 4 bits each, row after row
    BIT_PLANES, // one 1-bit bitmap per color but the background, one after another
};

// What the output description says about the colors and the layout of the packet.
struct IndexedSettings
{
    HardwarePalette palette;
    // How many colors to choose from the palette; 0 uses every palette color as it stands.
    int colors = 0;
    PIXEL_LAYOUT layout = PIXEL_LAYOUT::PACKED;
    // The register of a color already on the screen.
    std::optional<uint8_t> background;
    DITHER_MODE dither = DITHER_MODE::FLOYD_STEINBERG;
    bool contrast = true;
    bool header = false;

    // Rejects a combination that cannot be made, and fills in what a layout implies.
    IMAGE_ERROR resolve();

    bool isChoosingColors() const { return colors > 0; }
    // The colors the converter picks itself; the background is never one of them.
    int pickCount() const;
    // The colors the ditherer sees, background first when there is one.
    int displayedCount() const;
    // The smallest of 1, 2 and 4 bits that holds a value.
    int valueBits() const;

    bool operator==(const IndexedSettings &) const = default;
};

#endif // INDEXED_SETTINGS_H
