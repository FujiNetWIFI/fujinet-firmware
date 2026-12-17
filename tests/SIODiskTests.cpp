#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "SIODiskTestSupport.h"

TEST_CASE("every single-density ATR sector reads back as stored, in any order")
{
    auto image = atr_image(10, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(disk.device_active);
    CHECK(disk.mediatype() == MEDIATYPE_ATR);

    for (uint16_t sector : {5, 1, 2, 10, 10, 3})
    {
        CAPTURE(sector);
        CHECK(read_sector(disk, sector) == sector_of(image, sector, 128));
    }
    check_closed_once(disk, file);
}

TEST_CASE("a double-density ATR keeps its three boot sectors at 128 bytes")
{
    auto image = atr_image(10, 256);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (uint16_t sector : {4, 1, 3, 2, 10, 5})
    {
        CAPTURE(sector);
        auto data = read_sector(disk, sector);
        REQUIRE(data.has_value());
        CHECK(data->size() == sector_length(sector, 256));
        CHECK(*data == sector_of(image, sector, 256));
    }
    check_closed_once(disk, file);
}

TEST_CASE("sector 0 and a sector past the end are refused")
{
    auto image = atr_image(10, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (uint16_t sector : {0, 11})
    {
        CAPTURE(sector);
        CHECK_FALSE(read_sector(disk, sector).has_value());
        CHECK(bus.outcome == Outcome::Error);
    }
    check_closed_once(disk, file);
}

TEST_CASE("an ATR write lands in its sector and reads back, with or without verify")
{
    for (auto command : {CMD::DISK_PUT, CMD::DISK_WRITE})
    {
        auto image = atr_image(10, 256);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
                .is_success());

        REQUIRE(read_sector(disk, 6).has_value());
        CHECK(write_sector(disk, 6, filled(256, 0x77), command) == Outcome::Success);
        CHECK(write_sector(disk, 2, filled(128, 0x55), command) == Outcome::Success);

        std::vector<uint8_t> expected = image;
        std::fill_n(expected.begin() + sector_offset(6, 256), 256, 0x77);
        std::fill_n(expected.begin() + sector_offset(2, 256), 128, 0x55);
        CHECK(file.contents() == expected);
        CHECK(read_sector(disk, 6) == filled(256, 0x77));
        CHECK(read_sector(disk, 2) == filled(128, 0x55));
        check_closed_once(disk, file);
    }
}

TEST_CASE("an ATR write past the end, or short of a sector, is refused")
{
    auto image = atr_image(10, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    CHECK(write_sector(disk, 11, filled(128, 0x77)) == Outcome::Error);
    CHECK(write_sector(disk, 4, filled(127, 0x77)) == Outcome::Error);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("unmount closes the image once and the drive stops answering")
{
    auto image = atr_image(10, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    check_closed_once(disk, file);
    CHECK_FALSE(disk.device_active);
    CHECK(disk.mediatype() == MEDIATYPE_UNKNOWN);
    CHECK_FALSE(read_sector(disk, 1).has_value());
    CHECK(bus.outcome == Outcome::None);
    CHECK(write_sector(disk, 4, filled(128, 0x77)) == Outcome::None);
    CHECK(file.closes == 1);
    CHECK_FALSE(file.usedAfterClose);
}

TEST_CASE("mounting over a disk closes the old image once")
{
    auto first_image = atr_image(10, 128);
    auto second_image = atr_image(20, 256);
    MemFile first(first_image);
    MemFile second(second_image);
    TestDisk disk;

    REQUIRE(disk.mount(&first, ATR_TEST_FILE, first_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    REQUIRE(disk.mount(&second, ATR_TEST_FILE, second_image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(first.closes == 1);
    CHECK(second.closes == 0);
    CHECK(read_sector(disk, 15) == sector_of(second_image, 15, 256));
    check_closed_once(disk, second);
}

TEST_CASE("an image without the ATR header doesn't mount, and the drive doesn't answer")
{
    auto image = atr_image(10, 128);
    image[0] = 0;
    MemFile file(image);
    TestDisk disk;
    CHECK(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_error());
    CHECK(disk.mediatype() == MEDIATYPE_UNKNOWN);
    CHECK_FALSE(read_sector(disk, 1).has_value());
    CHECK(bus.outcome == Outcome::None);
    check_left_open(disk, file);
}

TEST_CASE("an image without the ATX header doesn't mount, and the file is left open")
{
    std::vector<uint8_t> shortImage(8, 0);
    std::vector<uint8_t> badMagic(64, 0);
    for (auto *image : {&shortImage, &badMagic})
    {
        MemFile file(*image);
        TestDisk disk;
        CHECK(disk.mount(&file, "sio_disk_test.atx", image->size(), DISK_ACCESS_MODE_READ)
                .is_error());
        CHECK(disk.mediatype() == MEDIATYPE_UNKNOWN);
        check_left_open(disk, file);
    }
}

TEST_CASE("an XEX that can't load its bootloader doesn't mount, and the file is left open")
{
    std::vector<uint8_t> image(64, 0);
    MemFile file(image);
    TestDisk disk;
    CHECK(disk.mount(&file, "sio_disk_test.xex", image.size(), DISK_ACCESS_MODE_READ)
            .is_error());
    CHECK(disk.mediatype() == MEDIATYPE_UNKNOWN);
    check_left_open(disk, file);
}

TEST_CASE("a single-density ATR's PERCOM block gives 40 tracks of 18 sectors")
{
    // The block as PERCOM READ sends it, multibyte fields big-endian.
    struct __attribute__((packed))
    {
        uint8_t tracks = 40;
        uint8_t stepRate = 1;
        u16be_t sectorsPerTrack;
        uint8_t sidesMinusOne = 0;
        uint8_t density = 0;
        u16be_t sectorSize;
        uint8_t drivePresent = 0xFF;
        uint8_t reserved[3] = {};
    } expected;
    expected.sectorsPerTrack = 18;
    expected.sectorSize = 128;

    auto image = atr_image(720, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    bus.reset();
    send(disk, CMD::DISK_PERCOM_READ, 0);
    REQUIRE(bus.outcome == Outcome::Data);
    REQUIRE(bus.answer.size() == sizeof(expected));
    CHECK(memcmp(bus.answer.data(), &expected, sizeof(expected)) == 0);
    check_closed_once(disk, file);
}
