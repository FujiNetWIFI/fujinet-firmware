#ifndef ATXMEDIA_H
#define ATXMEDIA_H

#include "TrackMedia.h"
#include "PSRAMMemoryResource.h"

#include <array>

struct ATXChunkHeader;
class fujiHost;

// Format reference: http://a8preservation.com/#/guides/atx

constexpr uint8_t ATX_TRACKS = 40;

// An Atari ATX image. It records what a drive found on each track of the original disk,
// including the errors. It can't be written yet.
class ATXMedia : public TrackMedia
{
public:
    // The header identifies an ATX, so a file with any other extension opens too.
    static constexpr const char *extensions[] = {".atx"};

    ATXMedia(const std::string &path, fnFile *handle, fujiHost * /*host*/ = nullptr,
             bool /*readOnly*/ = true)
        : TrackMedia(path, handle) {}
    ~ATXMedia() override;

    uint8_t sideCount() const override { return 1; }
    uint16_t cylinderCount() const override { return ATX_TRACKS; }
    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override;

    uint32_t sectorCount() const override;

    std::span<const RecordedSector> trackSectors(uint16_t cylinder,
                                                 uint8_t side) const override;
    // Returns fewer bytes than the sector's size if the image doesn't have them all.
    error_is_true readRecorded(uint16_t cylinder, uint8_t side, size_t index,
                               ByteBuffer &buffer) override;
    error_is_true writeRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                const ByteBuffer &buffer, DataMark mark) override;

    // Lie about it: ATX images often come from read-only servers, and protection checks
    // can fail on a write-protected disk.
    bool isReadOnly() const override { return false; }

protected:
    error_is_true attach() override;

private:
    enum class Density : uint8_t
    {
        SINGLE = 0,
        MEDIUM = 1, // the 1050's enhanced density
        DOUBLE = 2,
    };

    struct Track
    {
        bool loaded = false;
        // Set once the track's sector list has been read.
        bool listed = false;
        uint16_t sectorCount = 0;
        RecordedSector *sectors = nullptr;
        // Where each sector's data starts, as an offset into the track record.
        uint32_t *sectorStarts = nullptr;
        uint8_t *data = nullptr;
        uint32_t dataSize = 0;
        // Where data starts, as an offset into the track record.
        uint32_t dataStart = 0;
    };

    PSRAMMemoryResource _psram;
    std::array<Track, ATX_TRACKS> _tracks = {};
    Density _density = Density::SINGLE;

    void freeSectors(Track &track);
    error_is_true loadRecord();
    error_is_true loadTrack(uint32_t recordStart);
    error_is_true allocateSectors(Track &track, uint8_t trackNum, uint16_t count);
    error_is_true loadChunks(Track &track, uint32_t recordStart);
    error_is_true loadChunk(Track &track, const ATXChunkHeader &chunk, uint32_t recordStart);
    error_is_true loadSectorList(Track &track);
    error_is_true loadSectorData(Track &track, uint32_t length, uint32_t recordStart);
    error_is_true skipBytes(uint32_t count);
};

#endif /* ATXMEDIA_H */
