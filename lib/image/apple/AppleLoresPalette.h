#ifndef APPLE_LORES_PALETTE_H
#define APPLE_LORES_PALETTE_H

#include <cstdint>

// The sixteen lo-res colors as an NTSC monitor shows them, in lo-res color-number order, as
// RGB triples.
extern const uint8_t kAppleLoresRGB[48];

// The four double hi-res dots that make lo-res color n, dot 0 (leftmost) in bit 0.
extern const uint8_t kAppleLoresDots[16];

#endif // APPLE_LORES_PALETTE_H
