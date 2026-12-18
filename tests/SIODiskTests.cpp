#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "SIODiskTestSupport.h"
#include "atxImage.h"
#include "sioDiskStubs.h"

namespace
{

std::vector<uint8_t> read_percom(TestDisk &disk)
{
    bus.reset();
    send(disk, CMD::DISK_PERCOM_READ, 0);
    REQUIRE(bus.outcome == Outcome::Data);
    return bus.answer;
}

success_is_true create_blank(MemFile &file, uint16_t sectorSize, uint16_t numSectors)
{
    sioDisk::NewDiskRequest request = {};
    request.sectorSize = sectorSize;
    request.numSectors = numSectors;
    TestDisk disk;
    return disk.write_blank(&file, request);
}

} // namespace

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

TEST_CASE("a 512-byte ATR keeps every sector at 512 bytes, boot sectors included")
{
    auto image = atr_image(10, 512);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    for (uint16_t sector : {4, 1, 3, 2, 10, 5})
    {
        CAPTURE(sector);
        auto data = read_sector(disk, sector);
        REQUIRE(data.has_value());
        CHECK(data->size() == 512);
        CHECK(*data == sector_of(image, sector, 512));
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

TEST_CASE("an ATX mounts under any name, and an ATR under any but a program's")
{
    struct Expected
    {
        std::vector<uint8_t> image;
        const char *filename;
        mediatype_t mediatype;
    };
    auto atr = atr_image(720, 128);
    auto atx = atxImage::image(atxImage::DENSITY_SINGLE, {});
    xex_bootloader = std::vector<uint8_t>(300, 0);
    for (const Expected &expected : {
             Expected{atx, "sio_disk_test.atx", MEDIATYPE_ATX},
             Expected{atx, "sio_disk_test.atr", MEDIATYPE_ATX},
             Expected{atx, "sio_disk_test.xex", MEDIATYPE_ATX},
             Expected{atx, "sio_disk_test", MEDIATYPE_ATX},
             Expected{atr, "sio_disk_test.atr", MEDIATYPE_ATR},
             Expected{atr, "sio_disk_test.atx", MEDIATYPE_ATR},
             Expected{atr, "sio_disk_test", MEDIATYPE_ATR},
             Expected{atr, "sio_disk_test.com", MEDIATYPE_XEX},
         })
    {
        CAPTURE(expected.filename);
        CAPTURE(expected.mediatype);
        MemFile file(expected.image);
        TestDisk disk;
        CHECK(disk.mount(&file, expected.filename, expected.image.size(),
                         DISK_ACCESS_MODE_READ)
                .is_success());
        CHECK(disk.mediatype() == expected.mediatype);
        disk.unmount();
    }
    xex_bootloader.reset();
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
    auto image = atr_image(720, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(read_percom(disk) == percom_block(40, 18, 1, PercomDensity::FM, 128));
    check_closed_once(disk, file);
}

TEST_CASE("an ATX image's PERCOM block gives 40 tracks at its density")
{
    struct Expected
    {
        uint8_t density;
        std::vector<uint8_t> block;
    };
    for (const Expected &expected : {
             Expected{atxImage::DENSITY_MEDIUM,
                      percom_block(40, 26, 1, PercomDensity::MFM, 128)},
             Expected{atxImage::DENSITY_DOUBLE,
                      percom_block(40, 18, 1, PercomDensity::MFM, 256)},
         })
    {
        CAPTURE(expected.density);
        std::vector<uint8_t> image = atxImage::image(expected.density, {});
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, "sio_disk_test.atx", image.size(), DISK_ACCESS_MODE_READ)
                .is_success());
        CHECK(read_percom(disk) == expected.block);
        check_closed_once(disk, file);
    }
}

TEST_CASE("XEX programs answer PERCOM READ with 720 sectors of 256 bytes")
{
    xex_bootloader = std::vector<uint8_t>(300, 0);
    std::vector<uint8_t> program(100, 0x60);
    MemFile file(program);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "sio_disk_test.xex", program.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(read_percom(disk) == percom_block(40, 18, 1, PercomDensity::MFM, 256));
    check_closed_once(disk, file);
    xex_bootloader.reset();
}

TEST_CASE("XEX programs are never described as a real disk with the same number of sectors")
{
    // The program starts after the boot sectors, VTOC, and directory.
    constexpr uint16_t SECTORS_BEFORE_PROGRAM = 369;
    constexpr size_t PROGRAM_BYTES_PER_SECTOR = 253;
    xex_bootloader = std::vector<uint8_t>(300, 0);
    for (uint16_t sectors : {800, 1040, 1440, 2002, 2880, 4004, 5760})
    {
        CAPTURE(sectors);
        std::vector<uint8_t> program(
            (sectors - SECTORS_BEFORE_PROGRAM) * PROGRAM_BYTES_PER_SECTOR, 0x60);
        MemFile file(program);
        TestDisk disk;
        REQUIRE(disk.mount(&file, "sio_disk_test.xex", program.size(), DISK_ACCESS_MODE_READ)
                .is_success());
        CHECK(read_sector(disk, sectors).has_value());
        CHECK_FALSE(read_sector(disk, sectors + 1).has_value());

        CHECK(read_percom(disk) == percom_block(1, sectors, 1, PercomDensity::FM, 256));
        bus.reset();
        send(disk, CMD::DISK_STATUS, 0);
        REQUIRE(bus.answer.size() == 4);
        CHECK(bus.answer[0]
              == (DISK_DRIVE_STATUS_DOUBLE_DENSITY | DISK_DRIVE_STATUS_WRITE_PROTECT_ERROR));
        check_closed_once(disk, file);
    }
    xex_bootloader.reset();
}

TEST_CASE("FORMAT answers an empty bad-sector list, with an error when the ATR is read-only")
{
    struct Expected
    {
        disk_access_flags_t access;
        Outcome outcome;
    };
    for (const Expected &expected : {
             Expected{DISK_ACCESS_MODE_WRITE, Outcome::Data},
             Expected{DISK_ACCESS_MODE_READ, Outcome::DataWithError},
         })
    {
        CAPTURE(expected.access);
        auto image = atr_image(720, 256);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), expected.access).is_success());

        bus.reset();
        send(disk, CMD::DISK_FORMAT, 0);
        CHECK(bus.outcome == expected.outcome);
        std::vector<uint8_t> badSectors(256, 0);
        badSectors[0] = 0xFF;
        badSectors[1] = 0xFF;
        CHECK(bus.answer == badSectors);
        check_closed_once(disk, file);
    }
}

namespace
{

constexpr uint8_t DRIVE_WRITE_PROTECTED = 0x08;
constexpr uint8_t CONTROLLER_NOT_WRITE_PROTECTED = 0x40;

// The drive reports write protect in two bits, the controller's one inverted.
bool reports_write_protect(TestDisk &disk)
{
    bus.reset();
    send(disk, CMD::DISK_STATUS, 0);
    REQUIRE(bus.outcome == Outcome::Data);
    REQUIRE(bus.answer.size() == 4);
    bool driveBit = (bus.answer[0] & DRIVE_WRITE_PROTECTED) != 0;
    bool controllerBit = (bus.answer[1] & CONTROLLER_NOT_WRITE_PROTECTED) == 0;
    CHECK(driveBit == controllerBit);
    return driveBit;
}

} // namespace

TEST_CASE("STATUS reports write protect only for an ATR mounted read-only")
{
    for (disk_access_flags_t access : {DISK_ACCESS_MODE_READ, DISK_ACCESS_MODE_WRITE})
    {
        CAPTURE(access);
        auto image = atr_image(720, 128);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), access).is_success());
        CHECK(reports_write_protect(disk) == (access == DISK_ACCESS_MODE_READ));
        check_closed_once(disk, file);
    }
}

TEST_CASE("STATUS doesn't report write protect for an ATX image mounted read-only")
{
    std::vector<uint8_t> image = atxImage::image(atxImage::DENSITY_SINGLE, {});
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "sio_disk_test.atx", image.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK_FALSE(reports_write_protect(disk));
    check_closed_once(disk, file);
}

TEST_CASE("STATUS reports write protect for XEX programs")
{
    xex_bootloader = std::vector<uint8_t>(300, 0);
    std::vector<uint8_t> program(100, 0x60);
    MemFile file(program);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "sio_disk_test.xex", program.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());
    CHECK(reports_write_protect(disk));
    check_closed_once(disk, file);
    xex_bootloader.reset();
}

TEST_CASE("a new ATR of each sector size mounts with the sectors asked for")
{
    for (uint16_t sectorSize : {128, 256, 512})
    {
        CAPTURE(sectorSize);
        MemFile created(std::vector<uint8_t>{});
        REQUIRE(create_blank(created, sectorSize, 720).is_success());

        MemFile file(created.contents());
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, file.contents().size(), DISK_ACCESS_MODE_READ)
                .is_success());
        CHECK(read_sector(disk, 720).has_value());
        CHECK_FALSE(read_sector(disk, 721).has_value());
        check_closed_once(disk, file);
    }
}

TEST_CASE("a new ATR isn't created with a sector size or count no ATR can have")
{
    struct Request
    {
        uint16_t sectorSize;
        uint16_t numSectors;
    };
    for (const Request &request : {Request{0, 720}, Request{100, 720}, Request{1024, 720},
                                   Request{128, 2}, Request{256, 2}, Request{512, 0}})
    {
        CAPTURE(request.sectorSize);
        CAPTURE(request.numSectors);
        MemFile created(std::vector<uint8_t>{});
        CHECK(create_blank(created, request.sectorSize, request.numSectors).is_error());
        CHECK(created.contents().empty());
    }
}

TEST_CASE("a double-sided ATR's PERCOM block is FM for 128-byte sectors and MFM for 256")
{
    struct Expected
    {
        uint16_t sectors;
        uint16_t sectorSize;
        uint8_t tracks;
        PercomDensity density;
    };
    for (const Expected &expected : {
             Expected{1440, 128, 40, PercomDensity::FM},
             Expected{1440, 256, 40, PercomDensity::MFM},
             Expected{2880, 128, 80, PercomDensity::FM},
             Expected{2880, 256, 80, PercomDensity::MFM},
         })
    {
        CAPTURE(expected.sectors);
        CAPTURE(expected.sectorSize);
        auto image = atr_image(expected.sectors, expected.sectorSize);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
                .is_success());

        CHECK(read_percom(disk) == percom_block(expected.tracks, 18, 2, expected.density,
                                                expected.sectorSize));
        check_closed_once(disk, file);
    }
}

TEST_CASE("a 5760-sector ATR's PERCOM block gives 80 tracks of 36 MFM sectors a side")
{
    auto image = atr_image(5760, 256);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    CHECK(read_percom(disk) == percom_block(80, 36, 2, PercomDensity::MFM, 256));
    check_closed_once(disk, file);
}
