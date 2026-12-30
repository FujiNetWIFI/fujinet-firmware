#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "TrackXlate.h"
#include "ATRMedia.h"
#include "fujiHost.h"

#include <doctest/doctest.h>
#include <cstdio>
#include <memory>
#include <vector>

// A name of its own, so a parallel ctest run can't collide.
#define TRACK_TEST_FILE "tracktranslator_test.atr"

// ATRMedia and media.cpp link against these, but no test here gives them a host.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// Every sector is filled with bytes only it has.
ByteBuffer sector_bytes(uint32_t block, size_t size)
{
    ByteBuffer bytes(size);
    for (size_t idx = 0; idx < size; idx++)
        bytes[idx] = block * 7 + (block >> 8) + idx;
    return bytes;
}

void write_image(uint16_t sectors, uint16_t sectorSize)
{
    FILE *file = std::fopen(TRACK_TEST_FILE, "wb");
    REQUIRE(file != nullptr);
    REQUIRE(ATRMedia::create(file, sectorSize, sectors).is_success());
    std::fclose(file);

    file = std::fopen(TRACK_TEST_FILE, "r+b");
    REQUIRE(file != nullptr);
    std::fseek(file, ATR_HEADER_SIZE, SEEK_SET);
    for (uint16_t block = 0; block < sectors; block++)
    {
        size_t size = sectorSize == 256 && block < ATR_BOOT_SECTORS ? ATR_BOOT_SECTOR_SIZE
                                                                    : sectorSize;
        ByteBuffer bytes = sector_bytes(block, size);
        REQUIRE(std::fwrite(bytes.data(), 1, size, file) == size);
    }
    std::fclose(file);
}

std::unique_ptr<TrackMedia> open_tracks(bool readOnly = false)
{
    FILE *file = std::fopen(TRACK_TEST_FILE, "r+b");
    REQUIRE(file != nullptr);
    std::unique_ptr<TrackMedia> disk =
        Media::open<TrackXlate<ATRMedia>>(TRACK_TEST_FILE, file, nullptr, readOnly);
    if (disk == nullptr)
        std::fclose(file);
    return disk;
}

} // namespace

TEST_CASE("every sector is on one track, in order, with its own data")
{
    struct Shape
    {
        uint16_t sectors;
        uint16_t sectorSize;
        uint16_t cylinders;
        uint8_t sides;
        uint8_t sectorsPerTrack;
    };
    // The last three have no layout of their own.
    for (const Shape &shape : {Shape{720, 128, 40, 1, 18}, Shape{1040, 128, 40, 1, 26},
                               Shape{1440, 256, 40, 2, 18}, Shape{5760, 512, 80, 2, 36},
                               Shape{721, 256, 41, 1, 18}, Shape{36, 128, 2, 1, 18},
                               Shape{4, 256, 1, 1, 4}})
    {
        CAPTURE(shape.sectors);
        write_image(shape.sectors, shape.sectorSize);
        std::unique_ptr<TrackMedia> disk = open_tracks();
        REQUIRE(disk != nullptr);

        CHECK(disk->cylinderCount() == shape.cylinders);
        CHECK(disk->sideCount() == shape.sides);
        CHECK(disk->sectorCount() == shape.sectors);
        CHECK(disk->trackGeometry(0, 0).sectorCount == shape.sectorsPerTrack);
        CHECK(disk->trackGeometry(0, 0).sectorSize == shape.sectorSize);

        uint32_t block = 0;
        uint32_t wrong = 0;
        for (uint16_t cylinder = 0; cylinder < shape.cylinders; cylinder++)
        {
            for (uint8_t side = 0; side < shape.sides; side++)
            {
                size_t count = disk->trackSectors(cylinder, side).size();
                CHECK(count == disk->trackGeometry(cylinder, side).sectorCount);
                for (size_t idx = 0; idx < count; idx++, block++)
                {
                    RecordedSector sector = disk->trackSectors(cylinder, side)[idx];
                    ByteBuffer data;
                    if (sector.address.sector != idx + 1
                        || disk->readRecorded(cylinder, side, idx, data).is_error()
                        || data.size() != sector.size
                        || data != sector_bytes(block, sector.size))
                        wrong++;
                }
            }
        }
        CHECK(block == shape.sectors);
        CHECK(wrong == 0);
    }
    std::remove(TRACK_TEST_FILE);
}

TEST_CASE("sectors are spaced evenly around the track")
{
    write_image(720, 128);
    std::unique_ptr<TrackMedia> disk = open_tracks();
    REQUIRE(disk != nullptr);

    std::span<const RecordedSector> sectors = disk->trackSectors(3, 0);
    REQUIRE(sectors.size() == 18);
    CHECK(sectors[0].position == 0);
    CHECK(sectors[9].position == TRACK_POSITIONS_PER_TURN / 2);
    std::remove(TRACK_TEST_FILE);
}

TEST_CASE("a written sector goes to its own block")
{
    write_image(1440, 256);
    ByteBuffer written(256, 0xA5);
    {
        std::unique_ptr<TrackMedia> disk = open_tracks();
        REQUIRE(disk != nullptr);
        // Cylinder 2, side 1, the fifth sector
        REQUIRE(disk->writeRecorded(2, 1, 4, written, DataMark::NORMAL).is_success());
    }

    std::unique_ptr<TrackMedia> disk = open_tracks(true);
    REQUIRE(disk != nullptr);
    constexpr uint32_t BLOCK = (2 * 2 + 1) * 18 + 4;
    ByteBuffer data;
    REQUIRE(disk->readRecorded(2, 1, 4, data).is_success());
    CHECK(data == written);
    REQUIRE(disk->readRecorded(2, 1, 3, data).is_success());
    CHECK(data == sector_bytes(BLOCK - 1, 256));
    REQUIRE(disk->readRecorded(2, 1, 5, data).is_success());
    CHECK(data == sector_bytes(BLOCK + 1, 256));

    CHECK(disk->isReadOnly());
    CHECK(disk->writeRecorded(2, 1, 4, written, DataMark::NORMAL).is_error());
    std::remove(TRACK_TEST_FILE);
}

TEST_CASE("a track or sector that isn't there is refused")
{
    write_image(721, 128);
    std::unique_ptr<TrackMedia> disk = open_tracks();
    REQUIRE(disk != nullptr);

    CHECK(disk->trackSectors(40, 0).size() == 1);
    CHECK(disk->trackSectors(41, 0).empty());
    CHECK(disk->trackSectors(0, 1).empty());
    ByteBuffer data(128);
    CHECK(disk->readRecorded(40, 0, 1, data).is_error());
    CHECK(disk->writeRecorded(40, 0, 1, data, DataMark::NORMAL).is_error());
    CHECK(disk->readRecorded(41, 0, 0, data).is_error());
    std::remove(TRACK_TEST_FILE);
}

TEST_CASE("a file the format refuses stays the caller's to close")
{
    FILE *file = std::fopen(TRACK_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    std::fputs("not an ATR", file);
    CHECK(Media::open<TrackXlate<ATRMedia>>(TRACK_TEST_FILE, file, nullptr, false) == nullptr);
    CHECK(std::fclose(file) == 0);
    std::remove(TRACK_TEST_FILE);
}
