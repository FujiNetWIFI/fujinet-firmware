// The drive's answers to the commands other than sector reads and writes, and
// what XEX programs look like through the drive.

#include "SIODiskTestSupport.h"
#include "disk/XEXMedia.h"
#include "atxImage.h"

namespace
{

struct Geometry
{
    uint16_t sectors;
    uint16_t sectorSize;
};

// Serves a bootloader to XEXMedia for as long as it lives.
class Bootloader
{
public:
    explicit Bootloader(const std::vector<uint8_t> &image) { xex_bootloader = image; }
    ~Bootloader() { xex_bootloader.reset(); }
    Bootloader(const Bootloader &) = delete;
    Bootloader &operator=(const Bootloader &) = delete;
};

std::vector<uint8_t> pattern(size_t length, uint8_t seed)
{
    std::vector<uint8_t> bytes(length);
    for (size_t idx = 0; idx < length; idx++)
        bytes[idx] = static_cast<uint8_t>(seed + idx * 5);
    return bytes;
}

} // namespace

TEST_CASE("an ATR's status gives its density and sides, and the 810's format timeout")
{
    struct Expected
    {
        Geometry geometry;
        uint8_t driveStatus;
    };
    for (Expected expected : {
             Expected{{720, 128}, 0x00},
             Expected{{1040, 128}, DISK_DRIVE_STATUS_ENHANCED_DENSITY},
             Expected{{720, 256}, DISK_DRIVE_STATUS_DOUBLE_DENSITY},
             Expected{{1040, 256}, DISK_DRIVE_STATUS_DOUBLE_DENSITY},
             Expected{{1040, 512}, DISK_DRIVE_STATUS_DOUBLE_DENSITY},
             Expected{{1440, 256},
                      DISK_DRIVE_STATUS_DOUBLE_DENSITY | DISK_DRIVE_STATUS_DOUBLE_SIDED},
         })
    {
        CAPTURE(expected.geometry.sectors);
        CAPTURE(expected.geometry.sectorSize);
        auto image = atr_image(expected.geometry.sectors, expected.geometry.sectorSize);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
                .is_success());

        // Mounted read-only, so the drive reports the disk write-protected.
        std::vector<uint8_t> status = {
            static_cast<uint8_t>(expected.driveStatus | DISK_DRIVE_STATUS_WRITE_PROTECT_ERROR),
            static_cast<uint8_t>(~DISK_CTRL_STATUS_WRITE_PROTECT_ERROR), 0xE0, 0x00};
        for (auto command : {CMD::DISK_STATUS, CMD::DISK_HSIO_STATUS})
        {
            CHECK(send_command(disk, command) == Outcome::Data);
            CHECK(bus.answer == status);
        }
        check_closed_once(disk, file);
    }
}

TEST_CASE("an ATR's PERCOM block describes the drive its size was made for")
{
    struct Expected
    {
        Geometry geometry;
        std::vector<uint8_t> block;
    };
    for (const Expected &expected : {
             Expected{{1040, 128}, percom_block(40, 26, 1, PercomDensity::MFM, 128)},
             Expected{{720, 256}, percom_block(40, 18, 1, PercomDensity::MFM, 256)},
             Expected{{1440, 256}, percom_block(40, 18, 2, PercomDensity::MFM, 256)},
             // Any other size is one long track.
             Expected{{100, 128}, percom_block(1, 100, 1, PercomDensity::FM, 128)},
             Expected{{1040, 256}, percom_block(1, 1040, 1, PercomDensity::FM, 256)},
             Expected{{1040, 512}, percom_block(1, 1040, 1, PercomDensity::FM, 512)},
         })
    {
        CAPTURE(expected.geometry.sectors);
        CAPTURE(expected.geometry.sectorSize);
        auto image = atr_image(expected.geometry.sectors, expected.geometry.sectorSize);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ)
                .is_success());

        CHECK(send_command(disk, CMD::DISK_PERCOM_READ) == Outcome::Data);
        CHECK(bus.answer == expected.block);
        check_closed_once(disk, file);
    }
}

TEST_CASE("a PERCOM block the computer writes is read back, and a short one is refused")
{
    auto image = atr_image(720, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    std::vector<uint8_t> block = percom_block(40, 18, 1, PercomDensity::MFM, 256);
    bus.reset();
    bus.incoming = block;
    send(disk, CMD::DISK_PERCOM_WRITE, 0);
    CHECK(bus.outcome == Outcome::Success);
    CHECK(send_command(disk, CMD::DISK_PERCOM_READ) == Outcome::Data);
    CHECK(bus.answer == block);

    bus.reset();
    bus.incoming.assign(block.begin(), block.end() - 1);
    send(disk, CMD::DISK_PERCOM_WRITE, 0);
    CHECK(bus.outcome == Outcome::Error);
    CHECK(file.contents() == image);
    check_closed_once(disk, file);
}

TEST_CASE("formatting an ATR answers with an empty bad-sector list a sector long")
{
    for (uint16_t sectorSize : {128, 256})
    {
        CAPTURE(sectorSize);
        auto image = atr_image(720, sectorSize);
        MemFile file(image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
                .is_success());

        std::vector<uint8_t> badSectors(sectorSize, 0);
        badSectors[0] = 0xFF;
        badSectors[1] = 0xFF;
        for (auto command : {CMD::DISK_FORMAT, CMD::DISK_FORMAT_MEDIUM, CMD::DISK_HSIO_FORMAT,
                             CMD::DISK_HSIO_FORMAT_MEDIUM})
        {
            CHECK(send_command(disk, command) == Outcome::Data);
            CHECK(bus.answer == badSectors);
        }
        check_closed_once(disk, file);
    }
}

TEST_CASE("formatting an ATX or XEX image fails, with an empty bad-sector list a sector long")
{
    Bootloader loader(pattern(200, 0x40));
    struct Expected
    {
        std::string filename;
        std::vector<uint8_t> image;
        size_t sectorSize;
    };
    for (const Expected &expected : {
             Expected{"sio_disk_test.atx", atxImage::image(atxImage::DENSITY_SINGLE, {}), 128},
             Expected{"sio_disk_test.atx", atxImage::image(atxImage::DENSITY_DOUBLE, {}), 256},
             Expected{"sio_disk_test.xex", pattern(1000, 0x11), 256},
         })
    {
        CAPTURE(expected.filename);
        CAPTURE(expected.sectorSize);
        MemFile file(expected.image);
        TestDisk disk;
        REQUIRE(disk.mount(&file, expected.filename.c_str(), expected.image.size(),
                           DISK_ACCESS_MODE_WRITE)
                .is_success());

        std::vector<uint8_t> badSectors(expected.sectorSize, 0);
        badSectors[0] = 0xFF;
        badSectors[1] = 0xFF;
        for (auto command : {CMD::DISK_FORMAT, CMD::DISK_FORMAT_MEDIUM})
        {
            CHECK(send_command(disk, command) == Outcome::DataWithError);
            CHECK(bus.answer == badSectors);
        }
        CHECK(file.contents() == expected.image);
        check_closed_once(disk, file);
    }
}

TEST_CASE("an ATR reads and writes at high speed, and switches to it on request")
{
    auto image = atr_image(10, 128);
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_WRITE)
            .is_success());

    CHECK(send_command(disk, CMD::DISK_HSIO_READ, 7) == Outcome::Data);
    CHECK(bus.answer == sector_of(image, 7, 128));
    CHECK(write_sector(disk, 7, filled(128, 0x31), CMD::DISK_HSIO_PUT) == Outcome::Success);
    CHECK(write_sector(disk, 8, filled(128, 0x32), CMD::DISK_HSIO_WRITE) == Outcome::Success);
    CHECK(read_sector(disk, 7) == filled(128, 0x31));
    CHECK(read_sector(disk, 8) == filled(128, 0x32));

    high_speed.reset();
    CHECK(send_command(disk, CMD::DISK_HSIO_INDEX) == Outcome::None);
    CHECK(high_speed.indexRequests == 1);
    CHECK(high_speed.baudToggles == 1);
    check_closed_once(disk, file);
}

TEST_CASE("an ATX never switches to high speed")
{
    using namespace atxImage;
    auto image = atxImage::image(DENSITY_SINGLE, {track(0, plainSectors(18, 128))});
    MemFile file(image);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "sio_disk_test.atx", image.size(), DISK_ACCESS_MODE_READ)
            .is_success());

    high_speed.reset();
    CHECK(send_command(disk, CMD::DISK_HSIO_INDEX) == Outcome::None);
    CHECK(high_speed.indexRequests == 0);
    CHECK(high_speed.baudToggles == 0);
    check_closed_once(disk, file);
}

TEST_CASE("every XEX sector reads through the drive as XEXMedia serves it")
{
    Bootloader loader(pattern(200, 0x40));
    auto program = pattern(1000, 0x11);
    MemFile file(program);
    TestDisk disk;
    REQUIRE(disk.mount(&file, "sio_disk_test.xex", program.size(), DISK_ACCESS_MODE_READ)
            .is_success());
    CHECK(disk.mediatype() == MEDIATYPE_XEX);

    MemFile reference(program);
    auto media = Media::open<XEXMedia>("sio_disk_test.xex", &reference);
    REQUIRE(media != nullptr);
    REQUIRE(media->blockCount() == 720);
    ByteBuffer expected;
    for (uint16_t sector = 1; sector <= 720; sector++)
    {
        CAPTURE(sector);
        if (media->readBlock(sector - 1, expected).is_success())
            CHECK(read_sector(disk, sector) == expected);
        else
            CHECK_FALSE(read_sector(disk, sector).has_value());
    }
    CHECK_FALSE(read_sector(disk, 721).has_value());

    CHECK(send_command(disk, CMD::DISK_STATUS) == Outcome::Data);
    std::vector<uint8_t> status = {
        DISK_DRIVE_STATUS_DOUBLE_DENSITY | DISK_DRIVE_STATUS_WRITE_PROTECT_ERROR,
        static_cast<uint8_t>(~DISK_CTRL_STATUS_WRITE_PROTECT_ERROR), 0xE0, 0x00};
    CHECK(bus.answer == status);
    CHECK(write_sector(disk, 4, filled(256, 0x77)) == Outcome::Error);
    CHECK(file.contents() == program);

    media.reset();
    check_closed_once(disk, file);
}
