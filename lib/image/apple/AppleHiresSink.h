#ifndef APPLE_HIRES_SINK_H
#define APPLE_HIRES_SINK_H

#include "PackedRows.h"

#include <cstddef>
#include <cstdint>

// The dots of a mono pixel: 0 is dark, 1 is lit.
extern const uint8_t kAppleMonoDots[16];

// Writes rows of palette indices as Apple hi-res dots: 7 a byte, leftmost in bit 0, bit 7
// clear, the lines in the interleaved page order. Each index gives dotsPerPixel dots, dot k
// being bit k of patterns[index]. One bank is a hi-res page; two are double hi-res, the
// packet being the 8192-byte aux page then the main one, bytes alternating aux, main. The
// frame must be zeroed.
class AppleHiresSink : public IndexRowSink
{
public:
    static constexpr size_t kPageBytes = 8192;

    // patterns is 16 entries.
    AppleHiresSink(uint8_t *frame, int width, int dotsPerPixel, const uint8_t *patterns,
                   int banks);

    void row(int posY, const uint8_t *indices) override;

private:
    uint8_t *_frame;
    int _width;
    int _dotsPerPixel;
    const uint8_t *_patterns;
    int _banks;
};

#endif // APPLE_HIRES_SINK_H
