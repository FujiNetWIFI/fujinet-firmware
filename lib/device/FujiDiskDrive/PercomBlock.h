#ifndef PERCOMBLOCK_H
#define PERCOMBLOCK_H

#include "disk/DiskMedia.h"
#include "global_types.h"

#include <cstdint>

constexpr uint8_t PERCOM_DENSITY_FM = 0;
constexpr uint8_t PERCOM_DENSITY_MFM = 4;

// A disk's geometry as an Atari drive's PERCOM READ sends it.
struct PercomBlock
{
    uint8_t numTracks; // 0 for more than 255
    uint8_t stepRate;
    u16be_t sectorsPerTrack;
    uint8_t numSides; // 0 single, 1 double
    uint8_t density;
    u16be_t sectorSize;
    uint8_t drivePresent;
    uint8_t reserved[3];

    static PercomBlock fromMedia(const DiskMedia &media);
    // For an image that doesn't say how its tracks are laid out.
    static PercomBlock singleSided(uint8_t tracks, uint16_t sectorsPerTrack, uint8_t density,
                                   uint16_t sectorSize);
} __attribute__((packed));
static_assert(sizeof(PercomBlock) == 12, "PercomBlock must be 12 bytes");

#endif /* PERCOMBLOCK_H */
