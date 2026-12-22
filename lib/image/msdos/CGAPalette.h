#ifndef CGA_PALETTE_H
#define CGA_PALETTE_H

#include "Canvas.h"

#include <cstdint>

// The sixteen RGBI colors, as RGB triples.
extern const uint8_t kCGARGB[48];

// The value for port 3D9h that suits the canvas best, for mode 4: bits 0-3 the background
// color, bit 4 intensity, bit 5 palette 1.
uint8_t cga_best_color_select(const Canvas &canvas);

// The four colors that value shows, pixel value 0 to 3, as indexes into kCGARGB.
void cga_mode4_colors(uint8_t colorSelect, uint8_t colors[4]);

#endif // CGA_PALETTE_H
