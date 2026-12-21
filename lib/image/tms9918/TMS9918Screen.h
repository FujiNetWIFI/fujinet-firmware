#ifndef TMS9918_SCREEN_H
#define TMS9918_SCREEN_H

#include "CellScreen.h"

// TMS9918 Graphics II: 256 x 192, two of the fifteen colors per 8 x 1 cell. The packet is
// the VRAM the client copies in: the 6144-byte pattern table, then the 6144-byte color table
// (foreground in the high nibble, background in the low), both in Graphics II order, three
// 2 KB banks of 256 patterns of 8 bytes.
const CellScreen &tms9918_screen();

#endif // TMS9918_SCREEN_H
