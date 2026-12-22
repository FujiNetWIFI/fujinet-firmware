#ifndef V9938_PALETTE_H
#define V9938_PALETTE_H

#include "global_types.h"

#include <cstdint>

// The V9938 shows a 3-bit level of each color as the 8-bit value kV9938Level[level].
constexpr int kV9938Levels = 8;
inline constexpr uint8_t kV9938Level[kV9938Levels] = {0, 36, 73, 109, 146, 182, 219, 255};

// SCREEN 8 has two blue bits, shown at the levels 0, 2, 4 and 7.
constexpr int kV9938BlueLevels = 4;
inline constexpr uint8_t kV9938BlueLevel[kV9938BlueLevels] = {0, 73, 146, 255};

// The level whose shown value is nearest to a channel value of 0 to 255, outside it too.
int v9938_nearest_level(float value);
// The same for the two bits of SCREEN 8 blue.
int v9938_nearest_blue(float value);

// A palette register as the V9938 takes it on port 9Ah: 0RRR0BBB, then 00000GGG.
u16le_t v9938_register(int red, int green, int blue);

#endif // V9938_PALETTE_H
