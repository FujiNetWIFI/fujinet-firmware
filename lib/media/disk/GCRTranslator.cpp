#include "GCRTranslator.h"

#include "AppleGCRCodec.h"
#include "debug.h"

#include <algorithm>
#include <cstring>

constexpr uint8_t BLOCKS_PER_TRACK = 8;
constexpr uint16_t BLOCK_SIZE = 2 * AppleGCRCodec::DISK2_SECTOR_SIZE;
constexpr size_t TRACK_SIZE = AppleGCRCodec::DISK2_SECTORS * AppleGCRCodec::DISK2_SECTOR_SIZE;

// Where a track's ProDOS blocks keep each sector, in the order the sectors pass
// the head, counted in 256-byte halves of a block.
constexpr uint8_t PRODOS_HALF[AppleGCRCodec::DISK2_SECTORS] = {
    0, 8, 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15,
};

error_is_true GCRTranslator::close()
{
    if (_backingMedia == nullptr)
        RETURN_ERROR_AS_TRUE();
    return _backingMedia->close();
}

error_is_true GCRTranslator::translate(std::unique_ptr<BlockMedia> backingMedia)
{
    if (backingMedia == nullptr)
        RETURN_ERROR_AS_TRUE();

    _backingMedia = std::move(backingMedia);
    if (fitsDisk2().is_error() || encodeTracks().is_error())
    {
        // A refused file's handle is still the caller's
        _takeHandle(*_backingMedia);
        _backingMedia.reset();
        RETURN_ERROR_AS_TRUE();
    }
    _fileh = nullptr; // _backingMedia closes it
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true GCRTranslator::encodeTracks()
{
    for (uint8_t cylinder = 0; cylinder < _backingMedia->cylinderCount(); cylinder++)
    {
        if (allocateTrack(cylinder, AppleGCRCodec::DISK2_TRACK_BYTES).is_error()
            || encodeTrack(cylinder).is_error())
            RETURN_ERROR_AS_TRUE();

        // A Disk II head steps four track numbers to a cylinder, and reads the
        // cylinder from one step either side.
        uint8_t number = cylinder * 4;
        if (cylinder > 0)
            _trackMap[0][number - 1] = cylinder;
        _trackMap[0][number] = _trackMap[0][number + 1] = cylinder;
    }
    _cylinders = _backingMedia->cylinderCount();
    RETURN_SUCCESS_AS_FALSE();
}

// A Disk II track is 16 sectors of 256 bytes, two to each 512-byte block.
success_is_true GCRTranslator::fitsDisk2() const
{
    uint16_t cylinders = _backingMedia->cylinderCount();
    if (_backingMedia->sideCount() != 1 || cylinders == 0 || cylinders * 4 > FLUX_MAX_TRACKS
        || _backingMedia->blockCount() != cylinders * BLOCKS_PER_TRACK
        || _backingMedia->blockSize(0) != BLOCK_SIZE)
        RETURN_ERROR_AS_FALSE();

    for (uint16_t cylinder = 0; cylinder < cylinders; cylinder++)
    {
        TrackGeometry geometry = _backingMedia->trackGeometry(cylinder, 0);
        if (geometry.sectorCount != AppleGCRCodec::DISK2_SECTORS
            || geometry.sectorSize != AppleGCRCodec::DISK2_SECTOR_SIZE)
            RETURN_ERROR_AS_FALSE();
    }
    RETURN_SUCCESS_AS_TRUE();
}

error_is_true GCRTranslator::encodeTrack(uint8_t cylinder)
{
    ByteBuffer halves(TRACK_SIZE);
    ByteBuffer block;
    for (uint8_t index = 0; index < BLOCKS_PER_TRACK; index++)
    {
        if (_backingMedia->readBlock(cylinder * BLOCKS_PER_TRACK + index, block).is_error())
            RETURN_ERROR_AS_TRUE();
        std::copy(block.begin(), block.end(), halves.begin() + index * BLOCK_SIZE);
    }

    ByteBuffer sectors(TRACK_SIZE);
    for (uint8_t sector = 0; sector < AppleGCRCodec::DISK2_SECTORS; sector++)
    {
        auto half = halves.begin() + PRODOS_HALF[sector] * AppleGCRCodec::DISK2_SECTOR_SIZE;
        std::copy(half, half + AppleGCRCodec::DISK2_SECTOR_SIZE,
                  sectors.begin() + sector * AppleGCRCodec::DISK2_SECTOR_SIZE);
    }

    FluxTrack &track = _tracks[cylinder];
    memset(track.bits, 0, track.byteCount);
    track.bitCount = AppleGCRCodec::encodeDisk2Track(track.bits, sectors.data(), cylinder);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true GCRTranslator::writeBits(uint8_t trackNumber, uint8_t side, uint32_t startBit,
                                       const uint8_t *bits, uint32_t bitCount)
{
    ByteBuffer nibbles(bitCount / 8 + 1);
    size_t count = AppleGCRCodec::latchBytes(bits, bitCount, nibbles.data(), nibbles.size());
    AppleGCRCodec::Disk2WrittenSector written;
    if (track(trackNumber, side) == nullptr
        || AppleGCRCodec::decodeDisk2Write(nibbles.data(), count, startBit, written).is_error()
        || written.sector < 0 || written.sector >= AppleGCRCodec::DISK2_SECTORS)
    {
        Debug_printf("\r\nDisk II sector not found");
        RETURN_ERROR_AS_TRUE();
    }
    Debug_printf("\r\nDisk II write track/sector: %i/%i", trackNumber, written.sector);
    if (written.checksum.is_error())
        Debug_printf("\r\nDisk II checksum mismatch");

    uint8_t cylinder = _trackMap[side][trackNumber];
    uint8_t half = PRODOS_HALF[written.sector];
    uint32_t number = cylinder * BLOCKS_PER_TRACK + half / 2;
    ByteBuffer block;
    if (_backingMedia->readBlock(number, block).is_error())
        RETURN_ERROR_AS_TRUE();
    std::copy(written.data, written.data + AppleGCRCodec::DISK2_SECTOR_SIZE,
              block.begin() + half % 2 * AppleGCRCodec::DISK2_SECTOR_SIZE);
    if (_backingMedia->writeBlock(number, block).is_error())
        RETURN_ERROR_AS_TRUE();
    return encodeTrack(cylinder);
}
