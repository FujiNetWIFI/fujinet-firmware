#include "Disk35Translator.h"

#include "PSRAMMemoryResource.h"
#include "debug.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>

using Codec = AppleGCRCodec;

static_assert(Codec::DISK35_SECTOR_SIZE == MAC_BLOCK_SIZE, "a 3.5\" sector is one Mac block");
static_assert(Codec::DISK35_TAG_SIZE == MAC_TAG_SIZE,
              "a 3.5\" sector keeps a Mac block's tags");

constexpr uint32_t BLOCKS_PER_SIDE = Codec::DISK35_400K_BYTES / MAC_BLOCK_SIZE;

error_is_true Disk35Translator::close()
{
    if (_backingMedia == nullptr)
        RETURN_ERROR_AS_TRUE();
    return _backingMedia->close();
}

error_is_true Disk35Translator::translate(std::unique_ptr<HD20Media> backingMedia)
{
    if (backingMedia == nullptr)
        RETURN_ERROR_AS_TRUE();

    _backingMedia = std::move(backingMedia);
    if (encodeTracks().is_error())
    {
        // A refused file's handle is still the caller's
        _takeHandle(*_backingMedia);
        _backingMedia.reset();
        RETURN_ERROR_AS_TRUE();
    }
    _fileh = nullptr; // _backingMedia closes it
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true Disk35Translator::encodeTracks()
{
    uint32_t blocks = _backingMedia->blockCount();
    if (blocks != BLOCKS_PER_SIDE && blocks != 2 * BLOCKS_PER_SIDE)
    {
        Debug_printf("\r\nA %lu block image isn't a 3.5\" disk",
                     static_cast<unsigned long>(blocks));
        RETURN_ERROR_AS_TRUE();
    }
    _sides = blocks / BLOCKS_PER_SIDE;
    _format =
        _sides == 2 ? Codec::DISK35_FORMAT_DOUBLE_SIDED : Codec::DISK35_FORMAT_SINGLE_SIDED;
    _bitTiming = Codec::DISK35_BIT_TIMING;

    for (uint8_t cylinder = 0; cylinder < Codec::DISK35_CYLINDERS; cylinder++)
    {
        for (uint8_t side = 0; side < _sides; side++)
        {
            uint8_t index = cylinder * FLUX_MAX_SIDES + side;
            if (allocateTrack(index, Codec::disk35TrackBytes(cylinder)).is_error()
                || encodeTrack(cylinder, side).is_error())
                RETURN_ERROR_AS_TRUE();
            _trackMap[side][cylinder] = index;
        }
    }
    _cylinders = Codec::DISK35_CYLINDERS;
    RETURN_SUCCESS_AS_FALSE();
}

// The image keeps, for each cylinder, side 0's sectors and then side 1's.
uint32_t Disk35Translator::firstBlock(uint8_t cylinder, uint8_t side) const
{
    return Codec::disk35SectorsBefore(cylinder) * _sides
           + side * Codec::disk35SectorsPerTrack(cylinder);
}

error_is_true Disk35Translator::encodeTrack(uint8_t cylinder, uint8_t side)
{
    int sectorCount = Codec::disk35SectorsPerTrack(cylinder);
    ByteBuffer sectors(sectorCount * MAC_BLOCK_SIZE);
    ByteBuffer tags(sectorCount * MAC_TAG_SIZE);
    ByteBuffer block;
    ByteBuffer blockTags;
    uint32_t first = firstBlock(cylinder, side);
    for (int sector = 0; sector < sectorCount; sector++)
    {
        if (_backingMedia->readBlock(first + sector, block).is_error()
            || _backingMedia->readTags(first + sector, blockTags).is_error())
            RETURN_ERROR_AS_TRUE();
        std::copy(block.begin(), block.end(), sectors.begin() + sector * MAC_BLOCK_SIZE);
        std::copy(blockTags.begin(), blockTags.end(), tags.begin() + sector * MAC_TAG_SIZE);
    }

    FluxTrack &track = _tracks[cylinder * FLUX_MAX_SIDES + side];
    memset(track.bits, 0, track.byteCount);
    track.bitCount = Codec::encodeDisk35Track(sectors.data(), tags.data(), cylinder, side,
                                              _format, track.bits, track.byteCount);
    RETURN_ERROR_IF(track.bitCount == 0);
}

// A sector without an address field before it is on the track under the head.
success_is_true Disk35Translator::storeSector(const Codec::Disk35WrittenSector &sector,
                                              uint8_t headCylinder, uint8_t headSide)
{
    int cylinder = sector.cylinder >= 0 ? sector.cylinder : headCylinder;
    int side = sector.side >= 0 ? sector.side : headSide;
    if (_sides == 1)
        side = 0; // a 400K disk has one side whatever the head-select line says
    if (sector.checksum.is_error() || cylinder >= Codec::DISK35_CYLINDERS || side >= _sides
        || sector.sector < 0 || sector.sector >= Codec::disk35SectorsPerTrack(cylinder))
    {
        Debug_printf("\r\n3.5\" write of C%d H%d S%d not stored", cylinder, side,
                     sector.sector);
        RETURN_ERROR_AS_FALSE();
    }

    uint32_t number = firstBlock(cylinder, side) + sector.sector;
    ByteBuffer tags(sector.data, sector.data + MAC_TAG_SIZE);
    ByteBuffer block(sector.data + MAC_TAG_SIZE, sector.data + Codec::DISK35_SECTOR_TOTAL);
    if (_backingMedia->writeBlock(number, block).is_error()
        || _backingMedia->writeTags(number, tags).is_error())
        RETURN_ERROR_AS_FALSE();

    FluxTrack &track = _tracks[cylinder * FLUX_MAX_SIDES + side];
    RETURN_SUCCESS_IF(Codec::patchDisk35Sector(track.bits, track.byteCount, cylinder, _format,
                                               sector.sector, sector.data)
                          .is_success());
}

error_is_true Disk35Translator::writeBits(uint8_t trackNumber, uint8_t side,
                                          uint32_t /*startBit*/, const uint8_t *bits,
                                          uint32_t bitCount)
{
    if (isReadOnly() || track(trackNumber, side) == nullptr)
        RETURN_ERROR_AS_TRUE();

    // Each found sector is half a kilobyte, too much for internal RAM
    using Sector = Codec::Disk35WrittenSector;
    static_assert(std::is_trivially_destructible_v<Sector>,
                  "found sectors are never destroyed");
    constexpr size_t FOUND_BYTES = Codec::DISK35_MAX_SECTORS * sizeof(Sector);
    PSRAMMemoryResource psram;
    void *memory = psram.allocate(FOUND_BYTES, alignof(Sector));
    if (memory == nullptr)
        RETURN_ERROR_AS_TRUE();
    Sector *found = static_cast<Sector *>(memory);
    std::uninitialized_default_construct_n(found, Codec::DISK35_MAX_SECTORS);

    int foundCount =
        Codec::decodeDisk35Write(bits, bitCount, found, Codec::DISK35_MAX_SECTORS);
    int stored = 0;
    for (int idx = 0; idx < foundCount; idx++)
        if (storeSector(found[idx], trackNumber, side).is_success())
            stored++;
    psram.deallocate(memory, FOUND_BYTES, alignof(Sector));

    if (foundCount == 0)
        Debug_printf("\r\n3.5\" write has no sector in it");
    RETURN_ERROR_IF(foundCount == 0 || stored != foundCount);
}
