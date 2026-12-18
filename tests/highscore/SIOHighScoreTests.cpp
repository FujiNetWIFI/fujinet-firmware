#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "../SIODiskTestSupport.h"

namespace
{

// Header bytes 12 to 14 mark the writable sectors: a count plus one, then the
// first sector, little endian.
std::vector<uint8_t> high_score_atr(uint16_t sectors, size_t sectorSize, uint16_t first,
                                    uint8_t count)
{
    auto image = atr_image(sectors, sectorSize);
    image[12] = count + 1;
    image[13] = first & 0xFF;
    image[14] = first >> 8;
    return image;
}

} // namespace

TEST_CASE("an ATR without a high-score marker refuses writes on a read-only file")
{
    auto image = atr_image(10, 128);
    MemFile file(image);
    file.readOnly = true;
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(disk.isReadOnly());

    CHECK(write_sector(disk, 4, filled(128, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("a high-score ATR reads like any other ATR when mounted read-only")
{
    auto image = high_score_atr(10, 128, 4, 2);
    MemFile file(image);
    file.readOnly = true;
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK_FALSE(disk.isReadOnly());

    for (uint16_t sector : {1, 4, 5, 6, 10})
    {
        CAPTURE(sector);
        CHECK(read_sector(disk, sector) == sector_of(image, sector, 128));
    }
    check_closed_once(disk, file);
}

TEST_CASE("a high-score sector on a read-only ATR is written through the host")
{
    auto image = high_score_atr(10, 128, 4, 2);
    host_files.reset();
    host_files.files[ATR_TEST_FILE] = image;
    auto file = MemFile::sharing(host_files.files[ATR_TEST_FILE]);
    file->readOnly = true;
    fujiHost host;
    TestDisk disk;
    REQUIRE(disk.mount(file.get(), ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ, &host)
            .is_success());

    CHECK(write_sector(disk, 5, filled(128, 0x5C)) == Outcome::Success);
    CHECK(write_sector(disk, 4, filled(128, 0x5D), CMD::DISK_WRITE) == Outcome::Success);
    CHECK(read_sector(disk, 5) == filled(128, 0x5C));
    CHECK(read_sector(disk, 4) == filled(128, 0x5D));
    REQUIRE(host_files.opened.size() == 2);
    for (const auto &opened : host_files.opened)
        CHECK(opened->closes == 1);

    std::fill_n(image.begin() + sector_offset(5, 128), 128, 0x5C);
    std::fill_n(image.begin() + sector_offset(4, 128), 128, 0x5D);
    CHECK(host_files.files[ATR_TEST_FILE] == image);
    check_closed_once(disk, *file);
}

TEST_CASE("a high-score write that fails through the host keeps the mount's handle")
{
    auto image = high_score_atr(10, 128, 4, 2);
    host_files.reset();
    host_files.files[ATR_TEST_FILE] = image;
    host_files.readOnly = true;
    auto file = MemFile::sharing(host_files.files[ATR_TEST_FILE]);
    file->readOnly = true;
    fujiHost host;
    TestDisk disk;
    REQUIRE(disk.mount(file.get(), ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ, &host)
            .is_success());

    CHECK(write_sector(disk, 5, filled(128, 0x5C)) == Outcome::Error);
    REQUIRE(host_files.opened.size() == 1);
    CHECK(host_files.opened[0]->closes == 1);
    CHECK(read_sector(disk, 5) == sector_of(image, 5, 128));
    CHECK_FALSE(host_files.opened[0]->usedAfterClose);
    check_closed_once(disk, *file);
}

TEST_CASE("a high-score ATR refuses a write outside its sector range, even with a host")
{
    auto image = high_score_atr(10, 128, 4, 2);
    host_files.reset();
    host_files.files[ATR_TEST_FILE] = image;
    auto file = MemFile::sharing(host_files.files[ATR_TEST_FILE]);
    file->readOnly = true;
    fujiHost host;
    TestDisk disk;
    REQUIRE(disk.mount(file.get(), ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ, &host)
            .is_success());

    for (uint16_t sector : {1, 3, 6, 10})
    {
        CAPTURE(sector);
        CHECK(write_sector(disk, sector, filled(128, 0x77)) == Outcome::Error);
    }
    CHECK(host_files.files[ATR_TEST_FILE] == image);
    check_closed_once(disk, *file);
}

TEST_CASE("a high-score ATR refuses a write outside its sector range")
{
    auto image = high_score_atr(10, 128, 4, 2);
    MemFile file(image);
    file.readOnly = true;
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (uint16_t sector : {1, 3, 6, 10})
    {
        CAPTURE(sector);
        CHECK(write_sector(disk, sector, filled(128, 0x77)) == Outcome::Error);
    }
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("a read-write high-score ATR without a host keeps its handle across writes")
{
    auto image = high_score_atr(10, 128, 4, 2);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    CHECK(write_sector(disk, 8, filled(128, 0x31)) == Outcome::Success);
    CHECK(write_sector(disk, 9, filled(128, 0x32)) == Outcome::Success);
    CHECK(read_sector(disk, 8) == filled(128, 0x31));
    CHECK(read_sector(disk, 9) == filled(128, 0x32));
    check_closed_once(disk, file);
}
