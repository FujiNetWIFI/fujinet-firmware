#ifndef TRACK_MEDIA_H
#define TRACK_MEDIA_H

#include "DiskMedia.h"
#include "TrackGeometry.h"

#include <cstdint>
#include <span>

// A disk presented as the sectors on each track, the way a drive finds them. Sectors can't
// be read by block number, because some numbers can be missing and others used twice.
class TrackMedia : public DiskMedia
{
public:
    TrackMedia(const std::string &path, fnFile *handle) : DiskMedia(path, handle) {}

    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override = 0;

    // How many sectors the whole disk would have if it weren't copy-protected.
    virtual uint32_t sectorCount() const = 0;

    // False if the image doesn't say how many sectors are on a track, so the number is
    // made up.
    virtual bool recordsLayout() const { return true; }
    // False if the image doesn't say where its sectors are, so RecordedSector::position is
    // made up.
    virtual bool recordsPositions() const { return true; }

    // The track's sectors, in the order the image lists them. Empty if there's no such
    // track. The next call can replace the list.
    virtual std::span<const RecordedSector> trackSectors(uint16_t cylinder,
                                                         uint8_t side) const = 0;

    // Reads the data of trackSectors(cylinder, side)[index]. Weak bytes come back as the
    // image has them. Fails if the sector has no data.
    virtual error_is_true readRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                       ByteBuffer &buffer) = 0;

    // Replaces the sector's data and clears its data errors and weak bytes, as a
    // controller's write would. Fails unless buffer.size() equals the sector's size.
    virtual error_is_true writeRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                        const ByteBuffer &buffer, DataMark mark) = 0;
};

#endif // TRACK_MEDIA_H
