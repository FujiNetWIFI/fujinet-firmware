#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <vector>

#include "AdamDDP.h"
#include "AdamDSK.h"
#include "fujiHost.h"

// media.cpp's sibling-file helpers go through the host; these tests never reach them.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// fnFile is std::FILE here. A name of its own so a parallel ctest run cannot
// collide with the other format tests.
#define ADAM_DISK_TEST_FILE "adamdisk_test.tmp"

// Every 512-byte sector holds different bytes, so a read from the wrong place shows.
std::vector<uint8_t> numbered_sectors(size_t count)
{
    std::vector<uint8_t> image(count * ADAM_DSK_SECTOR_SIZE);
    for (size_t idx = 0; idx < image.size(); idx++)
        image[idx] = static_cast<uint8_t>(idx / ADAM_DSK_SECTOR_SIZE * 3
                                          + idx % ADAM_DSK_SECTOR_SIZE + 1);
    return image;
}

ByteBuffer slice(const std::vector<uint8_t> &image, size_t start, size_t length)
{
    return ByteBuffer(image.begin() + start, image.begin() + start + length);
}

FILE *image_file(const std::vector<uint8_t> &image)
{
    FILE *file = std::fopen(ADAM_DISK_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(image.data(), 1, image.size(), file) == image.size());
    return file;
}

// Read through a handle of its own, so it only sees what was flushed.
std::vector<uint8_t> flushed_contents()
{
    FILE *file = std::fopen(ADAM_DISK_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    std::fseek(file, 0, SEEK_END);
    std::vector<uint8_t> contents(std::ftell(file));
    std::fseek(file, 0, SEEK_SET);
    REQUIRE(std::fread(contents.data(), 1, contents.size(), file) == contents.size());
    std::fclose(file);
    return contents;
}

template <typename Format>
std::unique_ptr<Format> open_disk(const char *path, FILE *file, bool readOnly = false)
{
    return Media::open<Format>(path, file, nullptr, readOnly);
}

void remove_image(FILE *file)
{
    std::fclose(file);
    std::remove(ADAM_DISK_TEST_FILE);
}

// A DSK block's two sectors, from the 5:1 layout of each group of eight.
ByteBuffer dsk_block(const std::vector<uint8_t> &image, uint32_t block)
{
    const size_t halves[4][2] = {{0, 5}, {2, 7}, {4, 1}, {6, 3}};
    ByteBuffer data;
    for (size_t half : halves[block % 4])
    {
        ByteBuffer sector = slice(image, (block / 4 * 8 + half) * ADAM_DSK_SECTOR_SIZE,
                                  ADAM_DSK_SECTOR_SIZE);
        data.insert(data.end(), sector.begin(), sector.end());
    }
    return data;
}

} // namespace

TEST_CASE("a DDP or DSK opens only by its own extension and with at least one block")
{
    FILE *file = image_file(numbered_sectors(8));
    CHECK(open_disk<AdamDDP>("game.DDP", file) != nullptr);
    CHECK(open_disk<AdamDDP>("game.dsk", file) == nullptr);
    CHECK(open_disk<AdamDSK>("game.dsk", file) != nullptr);
    CHECK(open_disk<AdamDSK>("game.ddp", file) == nullptr);
    remove_image(file);

    file = image_file(numbered_sectors(1));
    CHECK(open_disk<AdamDDP>("short.ddp", file) == nullptr);
    CHECK(open_disk<AdamDSK>("short.dsk", file) == nullptr);
    remove_image(file);
}

TEST_CASE("DDP block N is the 1K at N * 1024, and reads stop at the last block")
{
    auto image = numbered_sectors(8);
    FILE *file = image_file(image);
    auto media = open_disk<AdamDDP>("game.ddp", file, true);
    REQUIRE(media != nullptr);
    CHECK(media->blockCount() == 4);

    for (uint32_t block : {2u, 0u, 3u, 1u})
    {
        CAPTURE(block);
        ByteBuffer buffer;
        REQUIRE(media->readBlock(block, buffer).is_success());
        CHECK(buffer == slice(image, block * ADAM_DDP_BLOCK_SIZE, ADAM_DDP_BLOCK_SIZE));
    }

    ByteBuffer buffer;
    CHECK(media->readBlock(4, buffer).is_error());
    CHECK(media->readBlock(UINT32_MAX, buffer).is_error());
    remove_image(file);
}

TEST_CASE("a DDP write is flushed in place, and none lands past the end or on read-only")
{
    auto image = numbered_sectors(8);
    FILE *file = image_file(image);

    auto readOnly = open_disk<AdamDDP>("game.ddp", file, true);
    REQUIRE(readOnly != nullptr);
    CHECK(readOnly->writeBlock(1, ByteBuffer(ADAM_DDP_BLOCK_SIZE, 0x77)).is_error());

    auto writable = open_disk<AdamDDP>("game.ddp", file);
    REQUIRE(writable != nullptr);
    REQUIRE(writable->writeBlock(3, ByteBuffer(ADAM_DDP_BLOCK_SIZE, 0x77)).is_success());
    CHECK(writable->writeBlock(4, ByteBuffer(ADAM_DDP_BLOCK_SIZE, 0x77)).is_error());

    std::fill_n(image.begin() + 3 * ADAM_DDP_BLOCK_SIZE, ADAM_DDP_BLOCK_SIZE, 0x77);
    CHECK(flushed_contents() == image);
    remove_image(file);
}

TEST_CASE("DSK blocks come from their two interleaved sectors")
{
    auto image = numbered_sectors(16);
    FILE *file = image_file(image);
    auto media = open_disk<AdamDSK>("game.dsk", file, true);
    REQUIRE(media != nullptr);
    CHECK(media->blockCount() == 8);

    for (uint32_t block : {5u, 0u, 1u, 2u, 3u, 7u, 4u, 6u})
    {
        CAPTURE(block);
        ByteBuffer buffer;
        REQUIRE(media->readBlock(block, buffer).is_success());
        CHECK(buffer == dsk_block(image, block));
    }

    ByteBuffer buffer;
    CHECK(media->readBlock(8, buffer).is_error());
    remove_image(file);
}

TEST_CASE("a DSK write is flushed to the block's two sectors, and none lands past the end")
{
    auto image = numbered_sectors(16);
    FILE *file = image_file(image);
    auto media = open_disk<AdamDSK>("game.dsk", file);
    REQUIRE(media != nullptr);

    ByteBuffer data(ADAM_DSK_SECTOR_SIZE, 0x11);
    data.resize(ADAM_DSK_BLOCK_SIZE, 0x22);
    REQUIRE(media->writeBlock(6, data).is_success());
    CHECK(media->writeBlock(8, data).is_error());
    CHECK(media->writeBlock(5, ByteBuffer(ADAM_DSK_SECTOR_SIZE, 0x33)).is_error());

    // Block 6 is the third of the second group: sectors 12 and 9.
    std::fill_n(image.begin() + 12 * ADAM_DSK_SECTOR_SIZE, ADAM_DSK_SECTOR_SIZE, 0x11);
    std::fill_n(image.begin() + 9 * ADAM_DSK_SECTOR_SIZE, ADAM_DSK_SECTOR_SIZE, 0x22);
    CHECK(flushed_contents() == image);

    ByteBuffer buffer;
    REQUIRE(media->readBlock(6, buffer).is_success());
    CHECK(buffer == data);
    remove_image(file);
}

TEST_CASE("a read-only DSK refuses writes")
{
    auto image = numbered_sectors(16);
    FILE *file = image_file(image);
    auto media = open_disk<AdamDSK>("game.dsk", file, true);
    REQUIRE(media != nullptr);
    CHECK(media->isReadOnly());
    CHECK(media->writeBlock(0, ByteBuffer(ADAM_DSK_BLOCK_SIZE, 0x44)).is_error());
    CHECK(flushed_contents() == image);
    remove_image(file);
}

TEST_CASE("a 160K DSK is 40 tracks of 8 sectors on one side; other sizes have no tracks")
{
    FILE *file = image_file(numbered_sectors(40 * 8));
    auto media = open_disk<AdamDSK>("game.dsk", file, true);
    REQUIRE(media != nullptr);
    CHECK(media->cylinderCount() == 40);
    CHECK(media->sideCount() == 1);
    TrackGeometry track = media->trackGeometry(39, 0);
    CHECK(track.sectorCount == 8);
    CHECK(track.sectorSize == ADAM_DSK_SECTOR_SIZE);
    CHECK(media->trackGeometry(40, 0).sectorCount == 0);
    CHECK(media->trackGeometry(0, 1).sectorCount == 0);
    remove_image(file);

    file = image_file(numbered_sectors(16));
    media = open_disk<AdamDSK>("game.dsk", file, true);
    REQUIRE(media != nullptr);
    CHECK(media->cylinderCount() == 0);
    CHECK(media->sideCount() == 0);
    remove_image(file);
}
