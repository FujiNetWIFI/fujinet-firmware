#pragma once

#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <vector>

#include "disk.h"
#include "fsFlash.h"
#include "fujiHost.h"
#include "romMountStubs.h"

extern spError_t last_sp_error;

namespace
{

#define PO_TEST_FILE "iwm_disk_test.po"
#define DO_TEST_FILE "iwm_disk_test.do"
#define DSK_TEST_FILE "iwm_disk_test.dsk"
#define TWO_MG_TEST_FILE "iwm_disk_test.2mg"

constexpr size_t BLOCK_SIZE = 512;
constexpr size_t SECTOR_SIZE = 256;
constexpr size_t TRACK_SIZE = 4096;
constexpr uint32_t FLOPPY_BLOCKS = 280; // 35 tracks of 4K
constexpr size_t TWO_MG_HEADER_SIZE = 64;

// Reaches the handlers the bus calls, which are the only way in to a block
// read or write.
class TestDisk : public iwmDisk
{
public:
    using iwmDisk::iwm_readblock;
    using iwmDisk::iwm_writeblock;
    using iwmDisk::create_status;
};

// Every 256-byte half of every block holds different bytes, so a read from the
// wrong place, or with its halves swapped, shows.
std::vector<uint8_t> numbered_blocks(uint32_t count, size_t header = 0)
{
    std::vector<uint8_t> image(header + count * BLOCK_SIZE, 0);
    for (uint32_t block = 0; block < count; block++)
        for (size_t offset = 0; offset < BLOCK_SIZE; offset++)
            image[header + block * BLOCK_SIZE + offset] =
                (uint8_t)(block * 3 + offset + offset / SECTOR_SIZE + 1);
    return image;
}

std::vector<uint8_t> slice(const std::vector<uint8_t> &image, size_t start, size_t length)
{
    return std::vector<uint8_t>(image.begin() + start, image.begin() + start + length);
}

std::vector<uint8_t> filled(size_t length, uint8_t value)
{
    return std::vector<uint8_t>(length, value);
}

// A DOS-order image keeps each ProDOS block in two 256-byte sectors of its
// track, in this order.
const size_t DO_SECTORS[8][2] = {{0, 14}, {13, 12}, {11, 10}, {9, 8},
                                 {7, 6}, {5, 4}, {3, 2}, {1, 15}};

std::vector<uint8_t> do_block(const std::vector<uint8_t> &image, uint32_t block)
{
    size_t track = block / 8 * TRACK_SIZE;
    std::vector<uint8_t> data;
    for (size_t sector : DO_SECTORS[block % 8])
    {
        auto half = slice(image, track + sector * SECTOR_SIZE, SECTOR_SIZE);
        data.insert(data.end(), half.begin(), half.end());
    }
    return data;
}

// The header types NEW DISK takes; any other makes a plain ProDOS image.
constexpr uint8_t NEW_PO = 0;
constexpr uint8_t NEW_2MG = 1;
constexpr uint8_t NEW_DO = 2;

iwmDisk::NewDiskRequest new_disk(uint8_t type, uint32_t blocks)
{
    iwmDisk::NewDiskRequest request = {};
    request.headerType = type;
    request.numBlocks = blocks;
    return request;
}

// Holds the files write_blank() copies from flash. The host build's flash is
// data/ under the working directory, so this works from a directory of its own.
class FlashFiles
{
public:
    explicit FlashFiles(const std::vector<uint8_t> &blank,
                        const std::vector<uint8_t> &boot = {})
    {
        std::filesystem::create_directories(_root / "data");
        std::filesystem::current_path(_root);
        store("data/blank.do", blank);
        store("data/prodos_boot_block.bin", boot);
        REQUIRE(fsFlash.start().is_success());
    }

    ~FlashFiles()
    {
        std::filesystem::current_path(_previous);
        std::filesystem::remove_all(_root);
    }

private:
    static void store(const char *path, const std::vector<uint8_t> &data)
    {
        FILE *file = fopen(path, "wb");
        REQUIRE(file != nullptr);
        fwrite(data.data(), 1, data.size(), file);
        fclose(file);
    }

    const std::filesystem::path _previous = std::filesystem::current_path();
    const std::filesystem::path _root = _previous / "iwm_flash_test";
};

std::vector<uint8_t> two_mg_image(uint32_t blocks)
{
    auto image = numbered_blocks(blocks, TWO_MG_HEADER_SIZE);
    memcpy(image.data(), "2IMG", 4);
    return image;
}

void send(TestDisk &disk, bool write, uint32_t block)
{
    iwm_decoded_cmd_t cmd;
    memset(&cmd.frame, 0, sizeof(cmd.frame));
    cmd.frame.block_rw.num = block;
    if (write)
        disk.iwm_writeblock(cmd);
    else
        disk.iwm_readblock(cmd);
}

std::optional<std::vector<uint8_t>> read_block(TestDisk &disk, uint32_t block)
{
    bus.reset();
    last_sp_error = SP_ERR::NOERROR;
    send(disk, false, block);
    if (bus.outcome != Outcome::Data)
        return std::nullopt;
    return bus.answer;
}

Outcome write_block(TestDisk &disk, uint32_t block, const std::vector<uint8_t> &data)
{
    bus.reset();
    last_sp_error = SP_ERR::NOERROR;
    bus.incoming = data;
    send(disk, true, block);
    return bus.outcome;
}

void check_closed_once(TestDisk &disk, const MemFile &file)
{
    disk.unmount();
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

} // namespace
