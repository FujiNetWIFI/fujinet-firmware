#ifndef C64_SCREEN_H
#define C64_SCREEN_H

#include "CellScreen.h"

// Commodore 64 hires bitmap: 320 x 200, two colors per 8 x 8 cell. The packet is the 8000-byte
// bitmap in the VIC-II's cell order, then 1000 screen RAM bytes, one per cell, row-major.
const CellScreen &c64_hires_screen();

#endif // C64_SCREEN_H
