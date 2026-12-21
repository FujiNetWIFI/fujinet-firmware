#ifndef ZX_SPECTRUM_SCREEN_H
#define ZX_SPECTRUM_SCREEN_H

#include "CellScreen.h"

// ZX Spectrum: 256 x 192, two colors per 8 x 8 cell. The packet is the 6912 bytes of screen
// memory at 4000h: the 6144-byte bitmap in the Spectrum's row order, then 768 attribute
// bytes, one per cell, row-major.
const CellScreen &zx_spectrum_screen();

#endif // ZX_SPECTRUM_SCREEN_H
