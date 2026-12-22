#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "disk.h"
#include "fujiHost.h"
#include "romMountStubs.h"

namespace
{

#define DSK_TEST_FILE "drivewire_disk_test.dsk"
#define VDK_TEST_FILE "drivewire_disk_test.vdk"
#define VHD_TEST_FILE "drivewire_disk_test.vhd"
#define DMK_TEST_FILE "DRIVEWIRE_DISK_TEST.DMK"
#define MRM_TEST_FILE "drivewire_disk_test.mrm"
#define CAS_TEST_FILE "tape.cas"

constexpr size_t VDK_HEADER_SIZE = 12;
constexpr uint8_t NO_MEDIA_STATUS = 3;
constexpr uint8_t EOF_STATUS = 2;

// Every sector holds different bytes, so a read from the wrong place shows.
std::vector<uint8_t> numbered_sectors(size_t count, size_t header = 0)
{
    std::vector<uint8_t> image(header + count * DRIVEWIRE_SECTOR_SIZE, 0xEE);
    for (size_t sector = 0; sector < count; sector++)
        for (size_t offset = 0; offset < DRIVEWIRE_SECTOR_SIZE; offset++)
            image[header + sector * DRIVEWIRE_SECTOR_SIZE + offset] =
                (uint8_t)(sector * 3 + offset + 1);
    return image;
}

// A DSK with header as its JVC header.
std::vector<uint8_t> jvc_sectors(size_t count, const std::vector<uint8_t> &header)
{
    auto image = numbered_sectors(count, header.size());
    std::copy(header.begin(), header.end(), image.begin());
    return image;
}

// A two-sided JVC image with side 1 of every track filled with fill.
std::vector<uint8_t> two_sided_jvc(size_t tracks, uint8_t fill)
{
    const size_t track_bytes = 18 * DRIVEWIRE_SECTOR_SIZE;
    auto image = jvc_sectors(tracks * 2 * 18, {0x12, 0x02});
    for (size_t track = 0; track < tracks; track++)
        std::fill_n(image.begin() + 2 + (track * 2 + 1) * track_bytes, track_bytes, fill);
    return image;
}

// A VDK: the signature, a 12-byte header, and no compression.
std::vector<uint8_t> vdk_sectors(size_t count)
{
    auto image = numbered_sectors(count, VDK_HEADER_SIZE);
    image[0] = 'd';
    image[1] = 'k';
    image[2] = VDK_HEADER_SIZE;
    image[3] = 0;
    image[11] = 0;
    return image;
}

// A DMK of whole blocks and then a partial one: two single-sided tracks.
std::vector<uint8_t> dmk_image(size_t blocks, size_t tail)
{
    auto image = numbered_sectors(blocks);
    image[1] = 2;
    image[4] = 0x10;
    for (size_t idx = 0; idx < tail; idx++)
        image.push_back(static_cast<uint8_t>(0xA0 + idx));
    return image;
}

std::vector<uint8_t> slice(const std::vector<uint8_t> &image, size_t start, size_t length)
{
    return std::vector<uint8_t>(image.begin() + start, image.begin() + start + length);
}

std::vector<uint8_t> sector_of(const std::vector<uint8_t> &image, size_t sector,
                               size_t header = 0)
{
    return slice(image, header + sector * DRIVEWIRE_SECTOR_SIZE, DRIVEWIRE_SECTOR_SIZE);
}

std::optional<ByteBuffer> read_block(drivewireDisk &disk, uint32_t lsn)
{
    ByteBuffer block;
    if (disk.read(lsn, block).is_error())
        return std::nullopt;
    return block;
}

error_is_true write_filled(drivewireDisk &disk, uint32_t lsn, uint8_t value)
{
    ByteBuffer sector(DRIVEWIRE_SECTOR_SIZE, value);
    return disk.write(lsn, sector);
}

void check_closed_once(drivewireDisk &disk, const MemFile &file)
{
    disk.unmount();
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

// One cassette block: leader, sync, type, length, data, checksum, and a
// trailing leader byte.
void add_cas_block(std::vector<uint8_t> &tape, uint8_t type, const std::vector<uint8_t> &data)
{
    tape.insert(tape.end(), 16, CAS_LEADER_BYTE);
    tape.push_back(CAS_SYNC_BYTE);
    tape.push_back(type);
    tape.push_back((uint8_t)data.size());
    unsigned sum = type + data.size();
    for (uint8_t byte : data)
    {
        tape.push_back(byte);
        sum += byte;
    }
    tape.push_back((uint8_t)sum);
    tape.push_back(CAS_LEADER_BYTE);
}

// A tape holding one ASCII data file, in blocks of at most 255 bytes.
std::vector<uint8_t> cas_with_file(const char *name, const std::vector<uint8_t> &payload)
{
    std::vector<uint8_t> namefile(15, 0x00);
    memset(namefile.data(), ' ', 8);
    memcpy(namefile.data(), name, strlen(name));
    namefile[8] = 1;    // data
    namefile[9] = 0xFF; // ASCII

    std::vector<uint8_t> tape;
    add_cas_block(tape, CAS_BLOCK_HEADER, namefile);
    for (size_t start = 0; start < payload.size(); start += 255)
    {
        size_t length = std::min<size_t>(255, payload.size() - start);
        add_cas_block(tape, CAS_BLOCK_DATA, slice(payload, start, length));
    }
    add_cas_block(tape, CAS_BLOCK_EOF, {});
    return tape;
}

uint32_t granule_lsn(uint8_t granule)
{
    uint32_t track = granule / 2 + (granule >= 34 ? 1 : 0); // track 17 is the directory
    return track * DECB_SECTORS_TRACK + (granule % 2) * DECB_GRAN_SECTORS;
}

} // namespace
