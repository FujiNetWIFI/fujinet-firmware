#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Apple2MG.h"
#include "fujiHost.h"

// The high-score write reopens the image through the host, so this one opens
// files for real; media.cpp's sibling helpers aren't reached.
void fujiHost::set_type(fujiHostType type) { _type = type; }
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *path, char *, int, const char *mode)
{
    return std::fopen(path, mode);
}
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// fnFile is std::FILE here. A name of its own so a parallel ctest run cannot
// collide with the other format tests.
#define APPLE2_TEST_FILE "apple2mg_test.2mg"

constexpr size_t DISK_140K = 35 * 16 * APPLE2_SECTOR_SIZE;
constexpr uint32_t BLOCKS_140K = DISK_140K / APPLE2_BLOCK_SIZE;
const uint8_t PRODOS_TO_DOS[8][2] = {{0, 14}, {13, 12}, {11, 10}, {9, 8},
                                     {7, 6},  {5, 4},   {3, 2},   {1, 15}};

// The contents of each ProDOS block differ, so a read from the wrong place shows.
std::vector<uint8_t> numbered_blocks(uint32_t count)
{
    std::vector<uint8_t> blocks(count * APPLE2_BLOCK_SIZE);
    for (size_t idx = 0; idx < blocks.size(); idx++)
        blocks[idx] = (uint8_t)(idx / APPLE2_BLOCK_SIZE * 5 + idx % APPLE2_BLOCK_SIZE + 1);
    return blocks;
}

ByteBuffer block_of(const std::vector<uint8_t> &blocks, uint32_t block)
{
    auto start = blocks.begin() + block * APPLE2_BLOCK_SIZE;
    return ByteBuffer(start, start + APPLE2_BLOCK_SIZE);
}

// ProDOS blocks laid out in DOS 3.3 sector order.
std::vector<uint8_t> dos_order(const std::vector<uint8_t> &blocks)
{
    std::vector<uint8_t> image(blocks.size());
    for (uint32_t block = 0; block < blocks.size() / APPLE2_BLOCK_SIZE; block++)
    {
        for (uint8_t half = 0; half < 2; half++)
        {
            size_t at = (block / 8 * 16 + PRODOS_TO_DOS[block % 8][half]) * APPLE2_SECTOR_SIZE;
            std::copy_n(blocks.begin() + block * APPLE2_BLOCK_SIZE + half * APPLE2_SECTOR_SIZE,
                        APPLE2_SECTOR_SIZE, image.begin() + at);
        }
    }
    return image;
}

// A ProDOS volume directory header for a volume of totalBlocks, at the start of block 2.
void put_volume_header(std::vector<uint8_t> &blocks, uint16_t totalBlocks)
{
    uint8_t *header = blocks.data() + 2 * APPLE2_BLOCK_SIZE;
    header[0] = 0;
    header[1] = 0;
    header[4] = 0xF5; // volume directory header, a 5-letter name
    header[0x29] = totalBlocks & 0xFF;
    header[0x2A] = totalBlocks >> 8;
}

struct TwoMGOptions
{
    uint16_t highScoreFirst = 0;
    uint16_t highScoreLast = 0;
};

// data behind a ProDOS-order 2MG header.
std::vector<uint8_t> two_mg(const std::vector<uint8_t> &data, const TwoMGOptions &options = {})
{
    std::vector<uint8_t> image(64, 0);
    auto put32 = [&](size_t at, uint32_t value) {
        for (int idx = 0; idx < 4; idx++)
            image[at + idx] = (uint8_t)(value >> (8 * idx));
    };
    memcpy(image.data(), "2IMGTEST", 8);
    image[8] = 64;
    image[10] = 1;
    put32(12, 1);
    put32(20, data.size() / APPLE2_BLOCK_SIZE);
    put32(24, 64);
    put32(28, data.size());
    if (options.highScoreFirst)
    {
        image[48] = 'H';
        image[49] = 'I';
        image[50] = options.highScoreFirst & 0xFF;
        image[51] = options.highScoreFirst >> 8;
        image[52] = options.highScoreLast & 0xFF;
        image[53] = options.highScoreLast >> 8;
    }
    image.insert(image.end(), data.begin(), data.end());
    return image;
}

void image_file(const std::vector<uint8_t> &image)
{
    FILE *file = std::fopen(APPLE2_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(image.data(), 1, image.size(), file) == image.size());
    std::fclose(file);
}

// Read through a handle of its own, so it only sees what was flushed.
std::vector<uint8_t> file_contents()
{
    FILE *file = std::fopen(APPLE2_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    std::fseek(file, 0, SEEK_END);
    std::vector<uint8_t> contents(std::ftell(file));
    std::fseek(file, 0, SEEK_SET);
    REQUIRE(std::fread(contents.data(), 1, contents.size(), file) == contents.size());
    std::fclose(file);
    return contents;
}

// The media owns its handle; a refused one is closed here.
std::unique_ptr<Apple2MG> open_disk(const char *name, bool readOnly = false,
                                    fujiHost *host = nullptr)
{
    FILE *file = std::fopen(APPLE2_TEST_FILE, "r+b");
    REQUIRE(file != nullptr);
    auto media = Media::open<Apple2MG>(name, file, host, readOnly);
    if (media == nullptr)
        std::fclose(file);
    return media;
}

void remove_image()
{
    std::remove(APPLE2_TEST_FILE);
}

void check_reads_back(Apple2MG &disk, const std::vector<uint8_t> &blocks)
{
    for (uint32_t block : {5u, 0u, 2u, 17u, BLOCKS_140K - 1})
    {
        CAPTURE(block);
        ByteBuffer buffer;
        REQUIRE(disk.readBlock(block, buffer).is_success());
        CHECK(buffer == block_of(blocks, block));
    }
    ByteBuffer buffer;
    CHECK(disk.readBlock(BLOCKS_140K, buffer).is_error());
}

} // namespace

TEST_CASE("a ProDOS-order image reads its blocks in place")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    image_file(blocks);
    auto disk = open_disk("game.po");
    REQUIRE(disk != nullptr);
    CHECK(disk->sectorOrder() == Apple2SectorOrder::PRODOS);
    CHECK(disk->blockCount() == BLOCKS_140K);
    check_reads_back(*disk, blocks);
    remove_image();
}

TEST_CASE("a DOS-order image reads each block from its two sectors")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    image_file(dos_order(blocks));
    auto disk = open_disk("game.do");
    REQUIRE(disk != nullptr);
    CHECK(disk->sectorOrder() == Apple2SectorOrder::DOS);
    check_reads_back(*disk, blocks);
    remove_image();
}

// A DOS 3.3 catalog on track 17, in a file of the given order.
std::vector<uint8_t> dos33_disk(Apple2SectorOrder order)
{
    std::vector<uint8_t> image(DISK_140K, 0);
    for (int sector = 15; sector > 1; sector--)
    {
        int slot = order == Apple2SectorOrder::DOS || sector == 15 ? sector : 15 - sector;
        uint8_t *link = &image[(17 * 16 + slot) * APPLE2_SECTOR_SIZE];
        link[1] = 17;
        link[2] = sector - 1;
    }
    return image;
}

Apple2SectorOrder order_of(const char *name, const std::vector<uint8_t> &image)
{
    image_file(image);
    auto disk = open_disk(name);
    REQUIRE(disk != nullptr);
    Apple2SectorOrder order = disk->sectorOrder();
    remove_image();
    return order;
}

TEST_CASE("a 140K disk with a ProDOS volume is read in the order it is in, whatever the name")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    put_volume_header(blocks, BLOCKS_140K);

    for (const char *name : {"game.do", "game.dsk", "game.po", "game.hdv"})
    {
        CAPTURE(name);
        CHECK(order_of(name, blocks) == Apple2SectorOrder::PRODOS);
        CHECK(order_of(name, dos_order(blocks)) == Apple2SectorOrder::DOS);
    }
}

TEST_CASE("a 140K disk with a DOS 3.3 catalog is read in the order it is in, whatever the name")
{
    for (const char *name : {"game.do", "game.dsk", "game.po"})
    {
        CAPTURE(name);
        for (Apple2SectorOrder order : {Apple2SectorOrder::DOS, Apple2SectorOrder::PRODOS})
            CHECK(order_of(name, dos33_disk(order)) == order);
    }
}

TEST_CASE("a 140K disk with neither file system goes by its name")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    CHECK(order_of("game.dsk", blocks) == Apple2SectorOrder::DOS);
    CHECK(order_of("game.DO", blocks) == Apple2SectorOrder::DOS);
    CHECK(order_of("game.po", blocks) == Apple2SectorOrder::PRODOS);
    CHECK(order_of("game.hdv", blocks) == Apple2SectorOrder::PRODOS);
}

TEST_CASE("36 and 40-track disks are checked the same way")
{
    for (uint32_t tracks : {36u, 40u})
    {
        CAPTURE(tracks);
        auto blocks = numbered_blocks(tracks * 8);
        CHECK(order_of("game.do", blocks) == Apple2SectorOrder::DOS);
        put_volume_header(blocks, tracks * 8);
        CHECK(order_of("game.do", blocks) == Apple2SectorOrder::PRODOS);
        CHECK(order_of("game.po", dos_order(blocks)) == Apple2SectorOrder::DOS);
    }
}

TEST_CASE("an image over 160K is ProDOS order, and one under 140K is refused")
{
    auto blocks = numbered_blocks(4000);
    image_file(blocks);
    auto disk = open_disk("big.dsk");
    REQUIRE(disk != nullptr);
    CHECK(disk->blockCount() == 4000);
    remove_image();

    // 35 tracks of 13 sectors, as DOS 3.2 has them.
    image_file(std::vector<uint8_t>(35 * 13 * APPLE2_SECTOR_SIZE, 0));
    for (const char *name : {"old.do", "old.dsk", "old.po"})
        CHECK(open_disk(name) == nullptr);
    remove_image();
}

TEST_CASE("a 5.25\" image has one side of 16-sector tracks")
{
    for (uint32_t tracks : {35u, 36u, 40u})
    {
        CAPTURE(tracks);
        image_file(numbered_blocks(tracks * 8));
        auto disk = open_disk("game.po");
        REQUIRE(disk != nullptr);
        CHECK(disk->cylinderCount() == tracks);
        CHECK(disk->sideCount() == 1);
        TrackGeometry track = disk->trackGeometry(tracks - 1, 0);
        CHECK(track.sectorCount == 16);
        CHECK(track.sectorSize == APPLE2_SECTOR_SIZE);
        CHECK(disk->trackGeometry(tracks, 0).sectorCount == 0);
        CHECK(disk->trackGeometry(0, 1).sectorCount == 0);
        remove_image();
    }
}

TEST_CASE("a 3.5\" image has 80 cylinders of five zones, on one side or two")
{
    for (uint32_t blocks : {800u, 1600u})
    {
        CAPTURE(blocks);
        image_file(numbered_blocks(blocks));
        auto disk = open_disk("disk.po");
        REQUIRE(disk != nullptr);
        CHECK(disk->cylinderCount() == 80);
        CHECK(disk->sideCount() == (blocks == 1600 ? 2 : 1));
        CHECK(disk->trackGeometry(0, 0).sectorCount == 12);
        CHECK(disk->trackGeometry(15, 0).sectorCount == 12);
        CHECK(disk->trackGeometry(16, 0).sectorCount == 11);
        CHECK(disk->trackGeometry(79, 0).sectorCount == 8);
        CHECK(disk->trackGeometry(40, 0).sectorSize == APPLE2_BLOCK_SIZE);
        CHECK(disk->trackGeometry(80, 0).sectorCount == 0);
        remove_image();
    }
}

TEST_CASE("an image no disk's size is a volume with no tracks")
{
    image_file(numbered_blocks(4000));
    auto disk = open_disk("volume.hdv");
    REQUIRE(disk != nullptr);
    CHECK(disk->cylinderCount() == 0);
    CHECK(disk->sideCount() == 0);
    CHECK(disk->trackGeometry(0, 0).sectorCount == 0);
    remove_image();
}

TEST_CASE("a write lands in its block in either order, and read-only refuses it")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    ByteBuffer data(APPLE2_BLOCK_SIZE, 0x11);
    std::fill(data.begin() + APPLE2_SECTOR_SIZE, data.end(), 0x22);
    std::vector<uint8_t> expected = blocks;
    std::copy(data.begin(), data.end(), expected.begin() + 9 * APPLE2_BLOCK_SIZE);

    image_file(blocks);
    auto disk = open_disk("game.po");
    REQUIRE(disk != nullptr);
    REQUIRE(disk->writeBlock(9, data).is_success());
    CHECK(disk->writeBlock(BLOCKS_140K, data).is_error());
    std::fflush(nullptr);
    CHECK(file_contents() == expected);
    remove_image();

    image_file(dos_order(blocks));
    disk = open_disk("game.do");
    REQUIRE(disk != nullptr);
    REQUIRE(disk->writeBlock(9, data).is_success());
    std::fflush(nullptr);
    CHECK(file_contents() == dos_order(expected));
    ByteBuffer buffer;
    REQUIRE(disk->readBlock(9, buffer).is_success());
    CHECK(buffer == data);
    remove_image();

    image_file(blocks);
    disk = open_disk("game.po", true);
    REQUIRE(disk != nullptr);
    CHECK(disk->isReadOnly());
    CHECK(disk->writeBlock(9, data).is_error());
    CHECK(file_contents() == blocks);
    remove_image();
}

TEST_CASE("sector data under a name that isn't a sector image is refused")
{
    image_file(numbered_blocks(BLOCKS_140K * 2));
    for (const char *name : {"game.woz", "game.zip", "game.2mg", "game"})
    {
        CAPTURE(name);
        CHECK(open_disk(name) == nullptr);
    }
    remove_image();
}

TEST_CASE("a 2MG's blocks start after its header, by any name")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    image_file(two_mg(blocks));
    for (const char *name : {"game.2mg", "game.po", "game.dsk", "game"})
    {
        CAPTURE(name);
        auto disk = open_disk(name);
        REQUIRE(disk != nullptr);
        CHECK(disk->sectorOrder() == Apple2SectorOrder::PRODOS);
        CHECK(disk->blockCount() == BLOCKS_140K);
        CHECK_FALSE(disk->hasHighScoreBlocks());
        check_reads_back(*disk, blocks);
    }
    remove_image();
}

TEST_CASE("a file too short for the 2MG header it starts is refused")
{
    image_file({'2', 'I', 'M', 'G'});
    CHECK(open_disk("game.2mg") == nullptr);
    remove_image();
}

TEST_CASE("a high-score block is written through the host on a read-only mount")
{
    auto blocks = numbered_blocks(BLOCKS_140K);
    TwoMGOptions scores;
    scores.highScoreFirst = 7;
    scores.highScoreLast = 8;
    image_file(two_mg(blocks, scores));
    fujiHost host;
    auto disk = open_disk(APPLE2_TEST_FILE, true, &host);
    REQUIRE(disk != nullptr);
    CHECK(disk->hasHighScoreBlocks());
    CHECK_FALSE(disk->isReadOnly());

    ByteBuffer score(APPLE2_BLOCK_SIZE, 0x5C);
    CHECK(disk->writeBlock(8, score).is_success());
    CHECK(disk->writeBlock(9, score).is_error());
    ByteBuffer buffer;
    REQUIRE(disk->readBlock(8, buffer).is_success());
    CHECK(buffer == score);
    remove_image();
}

TEST_CASE("a high-score block goes through the host on a writable mount too")
{
    TwoMGOptions scores;
    scores.highScoreFirst = 7;
    image_file(two_mg(numbered_blocks(BLOCKS_140K), scores));
    fujiHost host;
    auto disk = open_disk(APPLE2_TEST_FILE, false, &host);
    REQUIRE(disk != nullptr);

    ByteBuffer score(APPLE2_BLOCK_SIZE, 0x5C);
    CHECK(disk->writeBlock(7, score).is_success());
    CHECK(disk->writeBlock(9, score).is_success());
    ByteBuffer buffer;
    REQUIRE(disk->readBlock(7, buffer).is_success());
    CHECK(buffer == score);
    remove_image();

    image_file(two_mg(numbered_blocks(BLOCKS_140K), scores));
    disk = open_disk(APPLE2_TEST_FILE, false);
    REQUIRE(disk != nullptr);
    CHECK(disk->writeBlock(7, score).is_error());
    remove_image();
}

TEST_CASE("a high-score range with no last block is just its first")
{
    TwoMGOptions scores;
    scores.highScoreFirst = 4;
    image_file(two_mg(numbered_blocks(BLOCKS_140K), scores));
    fujiHost host;
    auto disk = open_disk(APPLE2_TEST_FILE, true, &host);
    REQUIRE(disk != nullptr);
    CHECK(disk->writeBlock(4, ByteBuffer(APPLE2_BLOCK_SIZE, 0x44)).is_success());
    CHECK(disk->writeBlock(5, ByteBuffer(APPLE2_BLOCK_SIZE, 0x44)).is_error());
    remove_image();
}

TEST_CASE("write2MGHeader lays out the 64-byte 2MG header")
{
    FILE *file = std::fopen(APPLE2_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(Apple2MG::write2MGHeader(file, 280).is_success());
    std::fclose(file);
    auto header = file_contents();

    std::vector<uint8_t> expected(64, 0);
    memcpy(expected.data(), "2IMGFUJI", 8);
    expected[0x08] = 64;           // header size
    expected[0x0A] = 1;            // version
    expected[0x0C] = 1;            // ProDOS order
    expected[0x14] = 280 & 0xFF;   // blocks
    expected[0x15] = 280 >> 8;
    expected[0x18] = 64;           // data offset
    expected[0x1D] = (280 * 512 >> 8) & 0xFF; // data length
    expected[0x1E] = 280 * 512 >> 16;
    CHECK(header == expected);
    remove_image();
}

TEST_CASE("write2MGHeader writes a header an Apple2MG reads back")
{
    FILE *file = std::fopen(APPLE2_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(Apple2MG::write2MGHeader(file, 280).is_success());
    auto blocks = numbered_blocks(280);
    REQUIRE(std::fwrite(blocks.data(), 1, blocks.size(), file) == blocks.size());
    std::fclose(file);

    auto contents = file_contents();
    CHECK(memcmp(contents.data(), "2IMGFUJI", 8) == 0);
    CHECK(contents[12] == 1); // ProDOS order
    CHECK(contents[24] == 64);

    auto disk = open_disk("new.2mg");
    REQUIRE(disk != nullptr);
    CHECK(disk->blockCount() == 280);
    ByteBuffer buffer;
    REQUIRE(disk->readBlock(279, buffer).is_success());
    CHECK(buffer == block_of(blocks, 279));
    remove_image();
}
