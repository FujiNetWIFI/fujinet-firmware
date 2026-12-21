#ifndef TMS9918_PALETTE_H
#define TMS9918_PALETTE_H

// The sixteen colors as an NTSC monitor shows them (entry 0, transparent, drawn black), as
// RGB floats because the converter diffuses error in float.
extern const float kTMS9918RGB[16][3];

#endif // TMS9918_PALETTE_H
