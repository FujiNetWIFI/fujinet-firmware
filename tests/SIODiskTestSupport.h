#pragma once

#include <doctest/doctest.h>

#include <cstring>
#include <optional>
#include <vector>

#include "disk.h"
#include "romMountStubs.h"
#include "sioDiskStubs.h"

namespace
{

#define ATR_TEST_FILE "sio_disk_test.atr"

constexpr size_t ATR_HEADER_SIZE = 16;
constexpr size_t BOOT_SECTOR_SIZE = 128;
constexpr uint16_t BOOT_SECTORS = 3;

// Reaches the command handler the bus calls, which is the only way in to a
// sector read or write.
class TestDisk : public sioDisk
{
public:
    using sioDisk::sio_process;
};

// ATR keeps the three boot sectors at 128 bytes on a 256-byte disk.
size_t sector_length(uint16_t sector, size_t sectorSize)
{
    return sectorSize == 256 && sector <= BOOT_SECTORS ? BOOT_SECTOR_SIZE : sectorSize;
}

size_t sector_offset(uint16_t sector, size_t sectorSize)
{
    if (sectorSize != 256)
        return ATR_HEADER_SIZE + (sector - 1) * sectorSize;
    if (sector <= BOOT_SECTORS)
        return ATR_HEADER_SIZE + (sector - 1) * BOOT_SECTOR_SIZE;
    return ATR_HEADER_SIZE + BOOT_SECTORS * BOOT_SECTOR_SIZE + (sector - 4) * sectorSize;
}

// An ATR with every sector holding different bytes, so a read from the wrong
// place shows.
std::vector<uint8_t> atr_image(uint16_t sectors, size_t sectorSize)
{
    size_t dataSize = sector_offset(sectors, sectorSize) + sectorSize - ATR_HEADER_SIZE;
    std::vector<uint8_t> image(ATR_HEADER_SIZE + dataSize, 0);

    struct __attribute__((packed))
    {
        u16le_t magic;
        u16le_t paragraphs;
        u16le_t sectorSize;
        uint8_t paragraphsHigh;
    } header;
    header.magic = 0x0296;
    uint32_t paragraphs = static_cast<uint32_t>(dataSize / 16);
    header.paragraphs = static_cast<uint16_t>(paragraphs);
    header.sectorSize = (uint16_t)sectorSize;
    header.paragraphsHigh = static_cast<uint8_t>(paragraphs >> 16);
    memcpy(image.data(), &header, sizeof(header));

    for (uint16_t sector = 1; sector <= sectors; sector++)
    {
        size_t start = sector_offset(sector, sectorSize);
        for (size_t offset = 0; offset < sector_length(sector, sectorSize); offset++)
            image[start + offset] = (uint8_t)(sector * 3 + offset + 1);
    }
    return image;
}

std::vector<uint8_t> sector_of(const std::vector<uint8_t> &image, uint16_t sector,
                               size_t sectorSize)
{
    auto start = image.begin() + sector_offset(sector, sectorSize);
    return std::vector<uint8_t>(start, start + sector_length(sector, sectorSize));
}

void send(TestDisk &disk, fujiCommandID_t command, uint16_t sector)
{
    FujiSIOPacket packet;
    packet.frame.device = FUJI_DEVICEID::DISK;
    packet.frame.comnd = command;
    packet.frame.aux12 = sector;
    disk.sio_process(packet);
}

// For a command whose outcome is all that matters.
Outcome send_command(TestDisk &disk, fujiCommandID_t command, uint16_t aux = 0)
{
    bus.reset();
    send(disk, command, aux);
    return bus.outcome;
}

std::optional<std::vector<uint8_t>> read_sector(TestDisk &disk, uint16_t sector)
{
    bus.reset();
    send(disk, CMD::DISK_READ, sector);
    if (bus.outcome != Outcome::Data)
        return std::nullopt;
    return bus.answer;
}

// PUT writes; WRITE writes with verify.
Outcome write_sector(TestDisk &disk, uint16_t sector, const std::vector<uint8_t> &data,
                     fujiCommandID_t command = CMD::DISK_PUT)
{
    bus.reset();
    bus.incoming = data;
    send(disk, command, sector);
    return bus.outcome;
}

enum class PercomDensity : uint8_t
{
    FM = 0,
    MFM = 4,
};

// The block as PERCOM READ sends it, multibyte fields big-endian.
std::vector<uint8_t> percom_block(uint8_t tracks, uint16_t sectorsPerTrack, uint8_t sides,
                                  PercomDensity density, uint16_t sectorSize)
{
    struct __attribute__((packed))
    {
        uint8_t tracks;
        uint8_t stepRate = 1;
        u16be_t sectorsPerTrack;
        uint8_t sidesMinusOne;
        PercomDensity density;
        u16be_t sectorSize;
        uint8_t drivePresent = 0xFF;
        uint8_t reserved[3] = {};
    } block;
    block.tracks = tracks;
    block.sectorsPerTrack = sectorsPerTrack;
    block.sidesMinusOne = sides - 1;
    block.density = density;
    block.sectorSize = sectorSize;
    std::vector<uint8_t> bytes(sizeof(block));
    memcpy(bytes.data(), &block, sizeof(block));
    return bytes;
}

std::vector<uint8_t> filled(size_t length, uint8_t value)
{
    return std::vector<uint8_t>(length, value);
}

void check_closed_once(TestDisk &disk, const MemFile &file)
{
    disk.unmount();
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

// An image that fails to mount is the caller's to close.
void check_left_open(TestDisk &disk, const MemFile &file)
{
    disk.unmount();
    CHECK(file.closes == 0);
}

} // namespace
