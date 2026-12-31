#include "TrackTranslator.h"

#include <algorithm>
#include <bit>

constexpr uint8_t MADE_UP_SECTORS_PER_TRACK = 18;

error_is_true TrackTranslator::close()
{
    if (_backingMedia == nullptr)
        RETURN_ERROR_AS_TRUE();
    return _backingMedia->close();
}

error_is_true TrackTranslator::translate(std::unique_ptr<BlockMedia> backingMedia)
{
    if (backingMedia == nullptr)
        RETURN_ERROR_AS_TRUE();

    _backingMedia = std::move(backingMedia);
    _fileh = nullptr; // _backingMedia closes it
    RETURN_SUCCESS_AS_FALSE();
}

uint8_t TrackTranslator::sideCount() const
{
    return recordsLayout() ? _backingMedia->sideCount() : 1;
}

uint16_t TrackTranslator::cylinderCount() const
{
    if (recordsLayout())
        return _backingMedia->cylinderCount();
    return (_backingMedia->blockCount() + MADE_UP_SECTORS_PER_TRACK - 1)
        / MADE_UP_SECTORS_PER_TRACK;
}

TrackGeometry TrackTranslator::trackGeometry(uint16_t cylinder, uint8_t side) const
{
    if (recordsLayout())
        return _backingMedia->trackGeometry(cylinder, side);
    if (cylinder >= cylinderCount() || side != 0)
        return {0, 0};

    uint32_t blocks = _backingMedia->blockCount();
    uint32_t left = blocks - cylinder * MADE_UP_SECTORS_PER_TRACK;
    // The first sectors may be boot sectors, which can be shorter than the rest.
    return {static_cast<uint8_t>(std::min<uint32_t>(left, MADE_UP_SECTORS_PER_TRACK)),
            _backingMedia->blockSize(blocks - 1)};
}

uint32_t TrackTranslator::blockNumber(uint16_t cylinder, uint8_t side, size_t index) const
{
    return (cylinder * sideCount() + side) * trackGeometry(0, 0).sectorCount + index;
}

std::span<const RecordedSector> TrackTranslator::trackSectors(uint16_t cylinder,
                                                              uint8_t side) const
{
    TrackGeometry geometry = trackGeometry(cylinder, side);
    _trackSectors.clear();
    for (uint8_t index = 0; index < geometry.sectorCount; index++)
    {
        RecordedSector sector = {};
        sector.size = _backingMedia->blockSize(blockNumber(cylinder, side, index));
        // Boot sectors shorter than the rest are full size on the disk itself.
        sector.address = {cylinder, side, static_cast<uint8_t>(index + 1),
                          static_cast<uint8_t>(std::countr_zero(geometry.sectorSize) - 7)};
        sector.encoding = geometry.encoding;
        sector.position = index * TRACK_POSITIONS_PER_TURN / geometry.sectorCount;
        _trackSectors.push_back(sector);
    }
    return _trackSectors;
}

error_is_true TrackTranslator::readRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                            ByteBuffer &buffer)
{
    if (index >= trackGeometry(cylinder, side).sectorCount)
        RETURN_ERROR_AS_TRUE();
    return _backingMedia->readBlock(blockNumber(cylinder, side, index), buffer);
}

error_is_true TrackTranslator::writeRecorded(uint16_t cylinder, uint8_t side, size_t index,
                                             const ByteBuffer &buffer, DataMark mark)
{
    // A block image has nowhere to keep a deleted mark.
    if (mark != DataMark::NORMAL || index >= trackGeometry(cylinder, side).sectorCount)
        RETURN_ERROR_AS_TRUE();
    return _backingMedia->writeBlock(blockNumber(cylinder, side, index), buffer);
}
