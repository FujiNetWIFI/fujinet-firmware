#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "ATXMedia.h"
#include "fujiHost.h"
#include "atxImage.h"

#include <doctest/doctest.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace atxImage;

// media.cpp needs these to link, but opening an ATX never calls them.
void fujiHost::set_type(fujiHostType type) { _type = type; }
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// Each test program uses its own file name, so tests running at the same time don't
// collide.
#define ATX_TEST_FILE "atxmedia_test.atx"

constexpr int64_t ATX_UNITS_PER_TURN = 26042;

// ATXMedia closes the file itself, but only if it opened.
std::unique_ptr<ATXMedia> openATX(const std::vector<uint8_t> &contents)
{
    FILE *file = std::fopen(ATX_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    REQUIRE(std::fwrite(contents.data(), 1, contents.size(), file) == contents.size());
    auto media = Media::open<ATXMedia>(ATX_TEST_FILE, file);
    if (media == nullptr)
        std::fclose(file);
    return media;
}

void removeImage()
{
    std::remove(ATX_TEST_FILE);
}

} // namespace

TEST_CASE("an image without the ATX magic or a whole header doesn't open")
{
    std::vector<uint8_t> bytes = image(DENSITY_SINGLE, {track(0, plainSectors(18, 128))});
    bytes[3] = 'Y';
    CHECK(openATX(bytes) == nullptr);

    bytes.resize(20);
    bytes[3] = 'X';
    CHECK(openATX(bytes) == nullptr);
    removeImage();
}

TEST_CASE("the density sets the sectors per track, their size, and the encoding")
{
    auto single = openATX(image(DENSITY_SINGLE, {}));
    REQUIRE(single != nullptr);
    TrackGeometry geometry = single->trackGeometry(0, 0);
    CHECK(geometry.sectorCount == 18);
    CHECK(geometry.sectorSize == 128);
    CHECK(geometry.encoding == TrackEncoding::FM);
    CHECK(single->sideCount() == 1);
    CHECK(single->cylinderCount() == 40);
    CHECK(single->trackGeometry(40, 0).sectorCount == 0);
    CHECK(single->trackGeometry(0, 1).sectorCount == 0);
    single.reset();

    auto medium = openATX(image(DENSITY_MEDIUM, {}));
    REQUIRE(medium != nullptr);
    CHECK(medium->trackGeometry(0, 0).sectorCount == 26);
    CHECK(medium->trackGeometry(0, 0).sectorSize == 128);
    CHECK(medium->trackGeometry(0, 0).encoding == TrackEncoding::MFM);
    medium.reset();

    auto dbl = openATX(image(DENSITY_DOUBLE, {}));
    REQUIRE(dbl != nullptr);
    CHECK(dbl->trackGeometry(0, 0).sectorCount == 18);
    CHECK(dbl->trackGeometry(0, 0).sectorSize == 256);
    CHECK(dbl->trackGeometry(0, 0).encoding == TrackEncoding::MFM);
    dbl.reset();
    removeImage();
}

TEST_CASE("each sector keeps its address, position, weak offset, and data")
{
    std::vector<Sector> sectors = plainSectors(2, 128);
    sectors.push_back({1, 0, 13021, sectorBytes(9, 128), 100, 3});
    sectors.push_back({5, 0, 30000, sectorBytes(10, 128)});
    auto disk = openATX(image(DENSITY_SINGLE, {track(3, sectors)}));
    REQUIRE(disk != nullptr);

    std::span<const RecordedSector> found = disk->trackSectors(3, 0);
    REQUIRE(found.size() == 4);
    CHECK(found[0].address.cylinder == 3);
    CHECK(found[0].address.side == 0);
    CHECK(found[0].address.sector == 1);
    CHECK(found[0].address.sizeCode == 0);
    CHECK(found[0].size == 128);
    CHECK(found[0].encoding == TrackEncoding::FM);
    CHECK_FALSE(found[0].weakOffset.has_value());

    // A copy of sector 1 with a long address mark, halfway around the track.
    CHECK(found[2].address.sector == 1);
    CHECK(found[2].address.sizeCode == 3);
    CHECK(found[2].size == 128);
    CHECK(found[2].position == TRACK_POSITIONS_PER_TURN / 2);
    REQUIRE(found[2].weakOffset.has_value());
    CHECK(*found[2].weakOffset == 100);
    CHECK(found[3].position == 0); // past one rotation

    ByteBuffer buffer;
    REQUIRE(disk->readRecorded(3, 0, 2, buffer).is_success());
    CHECK(buffer == sectorBytes(9, 128));
    CHECK(disk->readRecorded(3, 0, 4, buffer).is_error());
    CHECK(disk->readRecorded(3, 1, 0, buffer).is_error());

    CHECK(disk->trackSectors(0, 0).empty());
    CHECK(disk->trackSectors(40, 0).empty());
    CHECK(disk->trackSectors(3, 1).empty());
    disk.reset();
    removeImage();
}

TEST_CASE("a sector's position is rounded to the nearest one TrackMedia can give")
{
    std::vector<Sector> sectors;
    for (uint16_t position : {1, 2, 3, 4, 5, 12345, 26040, 26041})
        sectors.push_back({1, 0, position, {}});
    auto disk = openATX(image(DENSITY_SINGLE, {track(0, sectors)}));
    REQUIRE(disk != nullptr);

    std::span<const RecordedSector> found = disk->trackSectors(0, 0);
    REQUIRE(found.size() == sectors.size());
    for (size_t idx = 0; idx < found.size(); idx++)
    {
        CAPTURE(sectors[idx].position);
        // Compares the two without dividing, so the test does no rounding of its own.
        int64_t error = found[idx].position * ATX_UNITS_PER_TURN
            - sectors[idx].position * int64_t{TRACK_POSITIONS_PER_TURN};
        CHECK(std::abs(error) <= ATX_UNITS_PER_TURN / 2);
    }
    disk.reset();
    removeImage();
}

TEST_CASE("the image's status bits become what the controller reported")
{
    std::vector<Sector> sectors = {
        {1, STATUS_CRC_ERROR, 1000, sectorBytes(1, 128)},
        {2, STATUS_MISSING_DATA, 2000, {}},
        {3, static_cast<uint8_t>(STATUS_CRC_ERROR | STATUS_MISSING_DATA), 3000, {}},
        {4, STATUS_DELETED, 4000, sectorBytes(4, 128)},
        {5, STATUS_LOST_DATA, 5000, sectorBytes(5, 128)},
    };
    auto disk = openATX(image(DENSITY_SINGLE, {track(0, sectors)}));
    REQUIRE(disk != nullptr);

    std::span<const RecordedSector> found = disk->trackSectors(0, 0);
    REQUIRE(found.size() == 5);
    CHECK(found[0].status.dataCRCError);
    CHECK_FALSE(found[0].status.addressCRCError);
    CHECK_FALSE(found[0].status.noData);
    CHECK(found[1].status.noData);
    CHECK_FALSE(found[1].status.addressCRCError);
    CHECK(found[2].status.addressCRCError);
    CHECK(found[2].status.noData);
    CHECK_FALSE(found[2].status.dataCRCError);
    CHECK(found[3].status.deleted);
    CHECK(found[4].status.lostData);

    ByteBuffer buffer;
    CHECK(disk->readRecorded(0, 0, 0, buffer).is_success());
    CHECK(disk->readRecorded(0, 0, 1, buffer).is_error());
    CHECK(disk->readRecorded(0, 0, 2, buffer).is_error());
    disk.reset();
    removeImage();
}

TEST_CASE("a sector marked as having no data doesn't read, even if the image has bytes for it")
{
    std::vector<Sector> sectors = plainSectors(2, 128);
    sectors[1].status = STATUS_MISSING_DATA;
    auto disk = openATX(image(DENSITY_SINGLE, {track(0, sectors)}));
    REQUIRE(disk != nullptr);

    ByteBuffer buffer;
    CHECK(disk->readRecorded(0, 0, 0, buffer).is_success());
    CHECK(disk->readRecorded(0, 0, 1, buffer).is_error());
    disk.reset();
    removeImage();
}

TEST_CASE("a track header longer than usual is skipped whole")
{
    auto disk = openATX(image(DENSITY_SINGLE, {track(0, plainSectors(18, 128), false, 16),
                                               track(1, plainSectors(18, 128))}));
    REQUIRE(disk != nullptr);
    REQUIRE(disk->trackSectors(0, 0).size() == 18);
    ByteBuffer buffer;
    REQUIRE(disk->readRecorded(0, 0, 17, buffer).is_success());
    CHECK(buffer == sectorBytes(18, 128));
    CHECK(disk->trackSectors(1, 0).size() == 18);
    disk.reset();
    removeImage();
}

TEST_CASE("the data chunk may come before the sector list")
{
    auto disk = openATX(image(DENSITY_SINGLE, {track(0, plainSectors(18, 128), true)}));
    REQUIRE(disk != nullptr);
    REQUIRE(disk->trackSectors(0, 0).size() == 18);
    ByteBuffer buffer;
    REQUIRE(disk->readRecorded(0, 0, 17, buffer).is_success());
    CHECK(buffer == sectorBytes(18, 128));
    disk.reset();
    removeImage();
}

TEST_CASE("a double-density sector reads short where the track's data ends")
{
    std::vector<Sector> sectors = plainSectors(2, 256);
    sectors.push_back({3, 0, 3000, sectorBytes(3, 128)});
    auto disk = openATX(image(DENSITY_DOUBLE, {track(0, sectors)}));
    REQUIRE(disk != nullptr);

    std::span<const RecordedSector> found = disk->trackSectors(0, 0);
    REQUIRE(found.size() == 3);
    CHECK(found[0].address.sizeCode == 1);
    CHECK(found[0].size == 256);

    ByteBuffer buffer;
    REQUIRE(disk->readRecorded(0, 0, 0, buffer).is_success());
    CHECK(buffer == sectorBytes(1, 256));
    REQUIRE(disk->readRecorded(0, 0, 2, buffer).is_success());
    CHECK(buffer == sectorBytes(3, 128));
    disk.reset();
    removeImage();
}

TEST_CASE("a track that won't load ends the image, keeping the tracks before it")
{
    std::vector<uint8_t> bad = track(40, plainSectors(18, 128));
    std::vector<uint8_t> repeat = track(0, plainSectors(18, 128));
    auto disk = openATX(image(DENSITY_SINGLE, {track(0, plainSectors(18, 128)), repeat, bad,
                                               track(1, plainSectors(18, 128))}));
    REQUIRE(disk != nullptr);
    CHECK(disk->trackSectors(0, 0).size() == 18);
    CHECK(disk->trackSectors(1, 0).empty());
    disk.reset();
    removeImage();
}

TEST_CASE("a record or chunk shorter than its own header ends the image")
{
    std::vector<uint8_t> shortRecord;
    put32(shortRecord, 0);
    put16(shortRecord, 0x0100); // a host record
    put16(shortRecord, 0);

    // The track's last chunk is its terminator, whose length is zero.
    std::vector<uint8_t> shortChunk = track(1, plainSectors(18, 128));
    shortChunk.resize(shortChunk.size() - CHUNK_HEADER_SIZE);
    putChunk(shortChunk, CHUNK_HEADER_SIZE - 1, 0x7F);

    std::vector<uint8_t> shortData = track(1, plainSectors(18, 128), true);
    shortData[RECORD_HEADER_SIZE + TRACK_HEADER_SIZE] = CHUNK_HEADER_SIZE - 1;
    shortData[RECORD_HEADER_SIZE + TRACK_HEADER_SIZE + 1] = 0;

    for (const std::vector<uint8_t> &bad : {shortRecord, shortChunk, shortData})
    {
        auto disk = openATX(image(DENSITY_SINGLE, {track(0, plainSectors(18, 128)), bad,
                                                   track(2, plainSectors(18, 128))}));
        REQUIRE(disk != nullptr);
        CHECK(disk->trackSectors(0, 0).size() == 18);
        CHECK(disk->trackSectors(2, 0).empty());
    }
    removeImage();
}

TEST_CASE("weak and extended chunks before the sector list apply to their sectors")
{
    std::vector<uint8_t> record = track(0, plainSectors(2, 128));
    std::vector<uint8_t> early;
    putChunk(early, CHUNK_HEADER_SIZE, 0x10, 1, 64);
    putChunk(early, CHUNK_HEADER_SIZE, 0x11, 0, 3);
    record.insert(record.begin() + RECORD_HEADER_SIZE + TRACK_HEADER_SIZE, early.begin(),
                  early.end());
    auto disk = openATX(image(DENSITY_SINGLE, {record}));
    REQUIRE(disk != nullptr);

    std::span<const RecordedSector> found = disk->trackSectors(0, 0);
    REQUIRE(found.size() == 2);
    CHECK(found[0].address.sector == 1);
    CHECK(found[0].address.sizeCode == 3);
    CHECK_FALSE(found[0].weakOffset.has_value());
    REQUIRE(found[1].weakOffset.has_value());
    CHECK(*found[1].weakOffset == 64);
    disk.reset();
    removeImage();
}

TEST_CASE("a weak or extended chunk for a sector the list lacks ends the image")
{
    std::vector<Sector> sectors = plainSectors(18, 128);
    // Point the first sector's chunk past the list, before the terminator.
    sectors[0].weakOffset = 10;
    std::vector<uint8_t> weak = track(0, sectors);
    size_t chunk = weak.size() - 2 * CHUNK_HEADER_SIZE;
    weak[chunk + 5] = 18;
    auto disk = openATX(image(DENSITY_SINGLE, {weak, track(1, plainSectors(18, 128))}));
    REQUIRE(disk != nullptr);
    CHECK(disk->trackSectors(0, 0).size() == 18);
    CHECK_FALSE(disk->trackSectors(0, 0)[0].weakOffset.has_value());
    CHECK(disk->trackSectors(1, 0).empty());
    disk.reset();
    removeImage();
}
