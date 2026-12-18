// The drive's answers to the commands other than sector reads and writes, and
// what the XEX and high-score images look like through the drive.

#include "SIODiskTestSupport.h"
#include "disk/XEXMedia.h"
#include "atxImage.h"
#include "fujiHost.h"
#include "hostStubs.h"

namespace
{

struct Geometry
{
    uint16_t sectors;
    uint16_t sectorSize;
};

// The PERCOM block as the drive sends it.
std::vector<uint8_t> percom(uint8_t tracks, uint16_t sectorsPerTrack, uint8_t sides,
                            uint8_t density, uint16_t sectorSize)
{
    struct __attribute__((packed))
    {
        uint8_t tracks;
        uint8_t stepRate = 1;
        u16be_t sectorsPerTrack;
        uint8_t sidesMinusOne;
        uint8_t density;
        u16be_t sectorSize;
        uint8_t drivePresent = 0xFF;
        uint8_t reserved[3] = {};
    } block;
    block.tracks = tracks;
    block.sectorsPerTrack = sectorsPerTrack;
    block.sidesMinusOne = sides - 1;
    block.density = density;
    block.sectorSize = sectorSize;
    std::vector<uint8_t> bytes(sizeof(block));
    memcpy(bytes.data(), &block, sizeof(block));
    return bytes;
}

constexpr uint8_t PERCOM_FM = 0;
constexpr uint8_t PERCOM_MFM = 4;

// Marks sectors first to first + count - 1 as high-score sectors in the ATR
// header, which stores the count plus one.
void mark_high_score(std::vector<uint8_t> &image, uint16_t first, uint8_t count)
{
    struct __attribute__((packed))
    {
        uint8_t countPlusOne;
        u16le_t first;
    } marker;
    marker.countPlusOne = count + 1;
    marker.first = first;
    memcpy(&image[12], &marker, sizeof(marker));
}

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
             Expected{{1040, 128}, percom(40, 26, 1, PERCOM_MFM, 128)},
             Expected{{720, 256}, percom(40, 18, 1, PERCOM_MFM, 256)},
             Expected{{1440, 256}, percom(40, 18, 2, PERCOM_MFM, 256)},
             // Any other size is one long track.
             Expected{{100, 128}, percom(1, 100, 1, PERCOM_FM, 128)},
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

    std::vector<uint8_t> block = percom(40, 18, 1, PERCOM_MFM, 256);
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

TEST_CASE("a read-only high-score ATR takes writes to its high-score sectors only")
{
    auto image = atr_image(20, 128);
    mark_high_score(image, 5, 2);
    host_files.reset();
    host_files.files[ATR_TEST_FILE] = image;
    auto file = MemFile::sharing(host_files.files[ATR_TEST_FILE]);
    fujiHost host;
    TestDisk disk;
    REQUIRE(disk.mount(file.get(), ATR_TEST_FILE, image.size(), DISK_ACCESS_MODE_READ, &host)
            .is_success());

    CHECK(write_sector(disk, 5, filled(128, 0x5C)) == Outcome::Success);
    CHECK(write_sector(disk, 6, filled(128, 0x5D), CMD::DISK_WRITE) == Outcome::Success);
    for (uint16_t sector : {1, 4, 7, 20})
    {
        CAPTURE(sector);
        CHECK(write_sector(disk, sector, filled(128, 0x77)) == Outcome::Error);
    }
    CHECK(read_sector(disk, 5) == filled(128, 0x5C));
    CHECK(read_sector(disk, 6) == filled(128, 0x5D));

    std::fill_n(image.begin() + sector_offset(5, 128), 128, 0x5C);
    std::fill_n(image.begin() + sector_offset(6, 128), 128, 0x5D);
    CHECK(host_files.files[ATR_TEST_FILE] == image);
    check_closed_once(disk, *file);
    host_files.reset();
}
