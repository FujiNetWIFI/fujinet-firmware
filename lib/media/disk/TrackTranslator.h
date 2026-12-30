#ifndef TRACKTRANSLATOR_H
#define TRACKTRANSLATOR_H

#include "TrackMedia.h"
#include "BlockMedia.h"

#include <memory>
#include <vector>

class fujiHost;

// Presents a block image as tracks, so a drive can read it like any other disk. The image
// doesn't say where its sectors are, so they're spaced evenly. If it doesn't say how many
// are on a track either, each track gets 18, and the last one gets whatever is left.
class TrackTranslator : public TrackMedia
{
public:
    TrackTranslator(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly)
        : TrackMedia(path, handle), _host(host), _readOnly(readOnly) {}

    bool isReadOnly() const override { return _backingMedia->isReadOnly(); }
    error_is_true close() override;

    uint8_t sideCount() const override;
    uint16_t cylinderCount() const override;
    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override;
    uint32_t sectorCount() const override { return _backingMedia->blockCount(); }
    bool recordsLayout() const override
    {
        return _backingMedia->trackGeometry(0, 0).sectorCount != 0;
    }
    bool recordsPositions() const override { return false; }

    std::span<const RecordedSector> trackSectors(uint16_t cylinder,
                                                 uint8_t side) const override;
    error_is_true readRecorded(uint16_t cylinder, uint8_t side, size_t index,
                               ByteBuffer &buffer) override;
    error_is_true writeRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                const ByteBuffer &buffer, DataMark mark) override;

protected:
    fujiHost *_host;
    bool _readOnly;

    error_is_true translate(std::unique_ptr<BlockMedia> backingMedia);

private:
    std::unique_ptr<BlockMedia> _backingMedia;
    // One track at a time: a big image has too many sectors to list them all.
    mutable std::vector<RecordedSector> _trackSectors;

    uint32_t blockNumber(uint16_t cylinder, uint8_t side, size_t index) const;
};

#endif /* TRACKTRANSLATOR_H */
