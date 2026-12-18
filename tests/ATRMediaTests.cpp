#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "ATRMedia.h"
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

// fnFile is std::FILE here; a name of its own so a parallel ctest run cannot collide.
#define ATR_TEST_FILE "atrmedia_test.atr"

uint16_t sector_length(uint32_t block, uint16_t sectorSize)
{
    return sectorSize == 256 && block < 3 ? 128 : sectorSize;
}

uint32_t sector_offset(uint32_t block, uint16_t sectorSize)
{
    uint32_t offset = ATR_HEADER_SIZE;
    for (uint32_t idx = 0; idx < block; idx++)
        offset += sector_length(idx, sectorSize);
    return offset;
}

uint8_t pattern(uint32_t block, uint32_t idx)
{
    return static_cast<uint8_t>(block * 3 + idx + 1);
}

struct ATROptions
{
    uint16_t magic = 0x0296;
    uint16_t highScoreFirst = 0; // one-based sector
    uint8_t highScoreCount = 0;
};

// Header bytes 12 to 14 mark the high-score sectors: a count plus one, then the
// first sector, little endian.
std::vector<uint8_t> atr_image(uint32_t sectors, uint16_t sectorSize, ATROptions options = {})
{
    uint32_t dataSize = sector_offset(sectors, sectorSize) - ATR_HEADER_SIZE;
    std::vector<uint8_t> image(ATR_HEADER_SIZE + dataSize, 0);
    uint32_t paragraphs = dataSize / 16;
    image[0] = options.magic & 0xFF;
    image[1] = options.magic >> 8;
    image[2] = paragraphs & 0xFF;
    image[3] = (paragraphs >> 8) & 0xFF;
    image[4] = sectorSize & 0xFF;
    image[5] = sectorSize >> 8;
    image[6] = (paragraphs >> 16) & 0xFF;
    if (options.highScoreFirst != 0)
    {
        image[12] = options.highScoreCount + 1;
        image[13] = options.highScoreFirst & 0xFF;
        image[14] = options.highScoreFirst >> 8;
    }

    for (uint32_t block = 0; block < sectors; block++)
    {
        uint32_t start = sector_offset(block, sectorSize);
        for (uint32_t idx = 0; idx < sector_length(block, sectorSize); idx++)
            image[start + idx] = pattern(block, idx);
    }
    return image;
}

void image_file(const std::vector<uint8_t> &image)
{
    FILE *file = std::fopen(ATR_TEST_FILE, "wb");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(image.data(), 1, image.size(), file) == image.size());
    std::fclose(file);
}

std::vector<uint8_t> file_contents()
{
    FILE *file = std::fopen(ATR_TEST_FILE, "rb");
    REQUIRE(file != nullptr);
    std::fseek(file, 0, SEEK_END);
    std::vector<uint8_t> contents(std::ftell(file));
    std::fseek(file, 0, SEEK_SET);
    REQUIRE(std::fread(contents.data(), 1, contents.size(), file) == contents.size());
    std::fclose(file);
    return contents;
}

// The media owns its handle; a refused one is closed here. The handle can
// always write, so only readOnly stops a write.
std::unique_ptr<ATRMedia> open_atr(const char *path, bool readOnly = false,
                                  fujiHost *host = nullptr)
{
    FILE *file = std::fopen(ATR_TEST_FILE, "r+b");
    REQUIRE(file != nullptr);
    // finvalidate_cache() does nothing on stdio, so a buffered read would miss
    // a write made through the host's handle.
    std::setvbuf(file, nullptr, _IONBF, 0);
    auto media = Media::open<ATRMedia>(path, file, host, readOnly);
    if (media == nullptr)
        std::fclose(file);
    return media;
}

void remove_image()
{
    std::remove(ATR_TEST_FILE);
}

void check_reads_back(ATRMedia &disk, uint32_t sectors, uint16_t sectorSize)
{
    REQUIRE(disk.blockCount() == sectors);
    ByteBuffer buffer;
    for (uint32_t block = 0; block < sectors; block++)
    {
        CAPTURE(block);
        REQUIRE(disk.readBlock(block, buffer).is_success());
        REQUIRE(buffer.size() == sector_length(block, sectorSize));
        CHECK(buffer[0] == pattern(block, 0));
        CHECK(buffer.back() == pattern(block, buffer.size() - 1));
    }
    CHECK(disk.blockSize(sectors) == 0);
    CHECK(disk.readBlock(sectors, buffer).is_error());
}

} // namespace

TEST_CASE("an ATR opens by its magic and a sector size it knows, whatever its name")
{
    image_file(atr_image(720, 128));
    CHECK(open_atr("dos.atr") != nullptr);
    CHECK(open_atr("DOS.ATR") != nullptr);
    CHECK(open_atr("dos.img") != nullptr);
    CHECK(open_atr("dos") != nullptr);
    remove_image();

    ATROptions badMagic;
    badMagic.magic = 0x1234;
    image_file(atr_image(720, 128, badMagic));
    CHECK(open_atr("dos.atr") == nullptr);
    remove_image();

    image_file(atr_image(720, 384));
    CHECK(open_atr("dos.atr") == nullptr);
    remove_image();
}

TEST_CASE("each sector reads from its place, short boot sectors included")
{
    for (uint16_t sectorSize : {128, 256, 512})
    {
        CAPTURE(sectorSize);
        image_file(atr_image(720, sectorSize));
        auto disk = open_atr("game.atr");
        REQUIRE(disk != nullptr);
        check_reads_back(*disk, 720, sectorSize);
        remove_image();
    }
}

TEST_CASE("the layout follows the drive the image's size was made for")
{
    struct Case
    {
        uint32_t sectors;
        uint16_t sectorSize;
        uint16_t cylinders;
        uint8_t sides;
        uint8_t sectorsPerTrack;
        TrackEncoding encoding;
    };
    const Case cases[] = {
        {720, 128, 40, 1, 18, TrackEncoding::FM},
        {1040, 128, 40, 1, 26, TrackEncoding::MFM},
        {720, 256, 40, 1, 18, TrackEncoding::MFM},
        {1440, 128, 40, 2, 18, TrackEncoding::FM},
        {1440, 256, 40, 2, 18, TrackEncoding::MFM},
        {2880, 128, 80, 2, 18, TrackEncoding::FM},
        {2880, 256, 80, 2, 18, TrackEncoding::MFM},
        {4004, 128, 77, 2, 26, TrackEncoding::FM},
    };
    for (const Case &expected : cases)
    {
        CAPTURE(expected.sectors);
        CAPTURE(expected.sectorSize);
        image_file(atr_image(expected.sectors, expected.sectorSize));
        auto disk = open_atr("game.atr");
        REQUIRE(disk != nullptr);
        CHECK(disk->cylinderCount() == expected.cylinders);
        CHECK(disk->sideCount() == expected.sides);
        TrackGeometry track = disk->trackGeometry(1, expected.sides - 1);
        CHECK(track.sectorCount == expected.sectorsPerTrack);
        CHECK(track.sectorSize == expected.sectorSize);
        CHECK(track.encoding == expected.encoding);
        CHECK(disk->trackGeometry(expected.cylinders, 0).sectorCount == 0);
        remove_image();
    }
}

TEST_CASE("an ATR of any other size is one flat track")
{
    image_file(atr_image(1234, 256));
    auto disk = open_atr("hard.atr");
    REQUIRE(disk != nullptr);
    CHECK(disk->cylinderCount() == 1);
    CHECK(disk->sideCount() == 1);
    CHECK(disk->trackGeometry(0, 0).sectorCount == 0);
    check_reads_back(*disk, 1234, 256);
    remove_image();
}

TEST_CASE("a write lands in its sector and reaches the file at once")
{
    auto image = atr_image(720, 256);
    image_file(image);
    auto disk = open_atr("game.atr");
    REQUIRE(disk != nullptr);
    CHECK_FALSE(disk->isReadOnly());

    ByteBuffer boot(128, 0x11);
    ByteBuffer data(256, 0x22);
    REQUIRE(disk->writeBlock(2, boot).is_success());
    REQUIRE(disk->writeBlock(3, data).is_success());
    CHECK(disk->writeBlock(4, boot).is_error());
    CHECK(disk->writeBlock(720, data).is_error());

    std::memset(&image[sector_offset(2, 256)], 0x11, 128);
    std::memset(&image[sector_offset(3, 256)], 0x22, 256);
    CHECK(file_contents() == image);
    remove_image();
}

TEST_CASE("a read-only ATR refuses every write")
{
    auto image = atr_image(720, 128);
    image_file(image);
    fujiHost host;
    auto disk = open_atr("game.atr", true, &host);
    REQUIRE(disk != nullptr);
    CHECK(disk->isReadOnly());
    CHECK(disk->writeBlock(4, ByteBuffer(128, 0x77)).is_error());
    CHECK(file_contents() == image);
    remove_image();
}

TEST_CASE("a high-score ATR takes writes to its sectors only, even read-only")
{
    ATROptions scores;
    scores.highScoreFirst = 5;
    scores.highScoreCount = 2;
    auto image = atr_image(720, 128, scores);
    image_file(image);
    fujiHost host;
    auto disk = open_atr(ATR_TEST_FILE, true, &host);
    REQUIRE(disk != nullptr);
    CHECK_FALSE(disk->isReadOnly());

    // Sectors 5 and 6 are blocks 4 and 5.
    ByteBuffer score(128, 0x5C);
    CHECK(disk->writeBlock(4, score).is_success());
    CHECK(disk->writeBlock(5, score).is_success());
    for (uint32_t block : {0u, 3u, 6u, 719u})
    {
        CAPTURE(block);
        CHECK(disk->writeBlock(block, score).is_error());
    }

    ByteBuffer buffer;
    REQUIRE(disk->readBlock(5, buffer).is_success());
    CHECK(buffer == score);
    std::memset(&image[sector_offset(4, 128)], 0x5C, 256);
    CHECK(file_contents() == image);
    remove_image();
}

TEST_CASE("a high-score sector can't be written without a host to reopen the image")
{
    ATROptions scores;
    scores.highScoreFirst = 5;
    scores.highScoreCount = 1;
    image_file(atr_image(720, 128, scores));
    auto disk = open_atr("game.atr", true);
    REQUIRE(disk != nullptr);
    CHECK(disk->writeBlock(4, ByteBuffer(128, 0x5C)).is_error());
    remove_image();
}

TEST_CASE("a created ATR opens blank at the size it was asked for")
{
    for (uint16_t sectorSize : {128, 256, 512})
    {
        CAPTURE(sectorSize);
        FILE *file = std::fopen(ATR_TEST_FILE, "w+b");
        REQUIRE(file != nullptr);
        REQUIRE(ATRMedia::create(file, sectorSize, 720).is_success());
        std::fclose(file);
        CHECK(file_contents().size() == sector_offset(720, sectorSize));

        auto disk = open_atr("blank.atr");
        REQUIRE(disk != nullptr);
        REQUIRE(disk->blockCount() == 720);
        ByteBuffer buffer;
        for (uint32_t block : {0u, 3u, 719u})
        {
            CAPTURE(block);
            REQUIRE(disk->readBlock(block, buffer).is_success());
            CHECK(buffer == ByteBuffer(sector_length(block, sectorSize), 0));
        }
        remove_image();
    }
}

// An SD card hands a new file clusters that still hold old data.
TEST_CASE("a created ATR's boot sectors are blank even where the file held old data")
{
    for (uint16_t sectorSize : {128, 256, 512})
    {
        CAPTURE(sectorSize);
        FILE *file = std::fopen(ATR_TEST_FILE, "w+b");
        REQUIRE(file != nullptr);
        std::vector<uint8_t> oldData(sector_offset(720, sectorSize), 0xA5);
        REQUIRE(std::fwrite(oldData.data(), 1, oldData.size(), file) == oldData.size());
        std::rewind(file);
        REQUIRE(ATRMedia::create(file, sectorSize, 720).is_success());
        std::fclose(file);

        auto disk = open_atr("blank.atr");
        REQUIRE(disk != nullptr);
        ByteBuffer buffer;
        for (uint32_t block : {0u, 1u, 2u})
        {
            CAPTURE(block);
            REQUIRE(disk->readBlock(block, buffer).is_success());
            CHECK(buffer == ByteBuffer(sector_length(block, sectorSize), 0));
        }
        remove_image();
    }
}

TEST_CASE("an ATR isn't created with a sector size it can't open")
{
    FILE *file = std::fopen(ATR_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    CHECK(ATRMedia::create(file, 384, 720).is_error());
    std::fclose(file);
    remove_image();
}
