#include "PercomBlock.h"

#include <algorithm>

// Taken from the data tracks: track 0 is often a different format from the
// rest, so it counts only on a single-track disk.
PercomBlock PercomBlock::fromMedia(const DiskMedia &media)
{
    PercomBlock geometry = {};
    if (media.cylinderCount() == 0)
        return geometry;

    uint16_t cylinders = media.cylinderCount();
    uint8_t sides = media.sideCount();
    uint8_t sectorsPerTrack = 0;
    uint16_t sectorSize = 0;
    bool mfm = false;
    for (uint16_t cylinder = cylinders > 1 ? 1 : 0; cylinder < cylinders; cylinder++)
    {
        for (uint8_t side = 0; side < sides; side++)
        {
            TrackGeometry track = media.trackGeometry(cylinder, side);
            sectorsPerTrack = std::max(sectorsPerTrack, track.sectorCount);
            sectorSize = std::max(sectorSize, track.sectorSize);
            mfm = mfm || track.encoding == TrackEncoding::MFM;
        }
    }

    geometry.numTracks = cylinders > UINT8_MAX ? 0 : static_cast<uint8_t>(cylinders);
    geometry.stepRate = 0x01;
    geometry.sectorsPerTrack = sectorsPerTrack;
    geometry.numSides = sides - 1;
    geometry.density = mfm ? PERCOM_DENSITY_MFM : PERCOM_DENSITY_FM;
    geometry.sectorSize = sectorSize;
    geometry.drivePresent = 0xFF;

    return geometry;
}

PercomBlock PercomBlock::singleSided(uint8_t tracks, uint16_t sectorsPerTrack, uint8_t density,
                                     uint16_t sectorSize)
{
    PercomBlock geometry = {};
    geometry.numTracks = tracks;
    geometry.stepRate = 0x01;
    geometry.sectorsPerTrack = sectorsPerTrack;
    geometry.density = density;
    geometry.sectorSize = sectorSize;
    geometry.drivePresent = 0xFF;
    return geometry;
}
